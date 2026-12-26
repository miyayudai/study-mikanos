// Chapter 14.1: Task Sleep and Run Queue (osbook_day14a)
// Self-contained C++20 host verification for:
//   1. Error::Code::kNoSuchTask addition & static_assert(kLastOfCode == code_names_.size())
//   2. TaskContext (704B, alignas(16)) & Task::ID()/Sleep()/Wakeup() fluent interface (Task&)
//   3. TaskManager separation of ownership pool (tasks_) and run queue (running_ deque)
//   4. Constructor auto-enqueue of Task #1 (Main) vs explicit Wakeup() for newly created tasks
//   5. SwitchTask(bool current_sleep = false) rotation vs exclusion from running_
//   6. Sleep(Task*) 3 branches (front/self, middle-or-back, not-running) & Sleep(uint64_t)
//   7. Wakeup(Task*) idempotency & Wakeup(uint64_t) error handling (kNoSuchTask)
//   8. TaskB counter state preservation across sleep/wakeup & CPU slot redistribution
//   9. Fault Injection:
//        F1: e790ec9 double-pop bug on front-task self-sleep vs 4a22c5f SwitchTask(true) fix
//        F2: Missing cli/sti around running_ mutation causing iterator invalidation / race
//        F3: Sleeping the last remaining runnable task -> empty running_ UB
//        F4: Hardcoded Sleep(2) bug when task creation order changes vs dynamic taskb_id
//        F5: Forgetting .Wakeup() leaves task forever unscheduled

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace mikan_ch14_1 {

// ---- Error class mirroring osbook_day14a kernel/error.hpp ----
class Error {
 public:
  enum Code {
    kSuccess,
    kFull,
    kEmpty,
    kNoEnoughMemory,
    kIndexOutOfRange,
    kHostControllerNotHalted,
    kInvalidSlotID,
    kPortNotConnected,
    kInvalidEndpointNumber,
    kTransferRingNotSet,
    kAlreadyAllocated,
    kNotImplemented,
    kInvalidDescriptor,
    kBufferTooSmall,
    kUnknownDevice,
    kNoCorrespondingSetupStage,
    kTransferFailed,
    kInvalidPhase,
    kUnknownXHCISpeedID,
    kNoWaiter,
    kNoPCIMSI,
    kUnknownPixelFormat,
    kNoSuchTask,
    kLastOfCode,
  };

 private:
  static constexpr std::array<const char*, 23> code_names_{
      "kSuccess",
      "kFull",
      "kEmpty",
      "kNoEnoughMemory",
      "kIndexOutOfRange",
      "kHostControllerNotHalted",
      "kInvalidSlotID",
      "kPortNotConnected",
      "kInvalidEndpointNumber",
      "kTransferRingNotSet",
      "kAlreadyAllocated",
      "kNotImplemented",
      "kInvalidDescriptor",
      "kBufferTooSmall",
      "kUnknownDevice",
      "kNoCorrespondingSetupStage",
      "kTransferFailed",
      "kInvalidPhase",
      "kUnknownXHCISpeedID",
      "kNoWaiter",
      "kNoPCIMSI",
      "kUnknownPixelFormat",
      "kNoSuchTask",
  };
  static_assert(Error::Code::kLastOfCode == code_names_.size());

 public:
  Error(Code code, const char* file, int line) : code_{code}, line_{line}, file_{file} {}

  Code Cause() const { return code_; }
  explicit operator bool() const { return code_ != kSuccess; }
  const char* Name() const { return code_names_[static_cast<size_t>(code_)]; }
  const char* File() const { return file_; }
  int Line() const { return line_; }

 private:
  Code code_;
  int line_;
  const char* file_;
};

#define MAKE_ERROR(code) Error((code), __FILE__, __LINE__)

static_assert(Error::kNoSuchTask == 22);
static_assert(Error::kLastOfCode == 23);

// ---- Constants matching osbook_day14a kernel/task.hpp, timer.hpp, segment.hpp ----
constexpr int kTimerFreq = 100;
constexpr int kTaskTimerPeriod = static_cast<int>(kTimerFreq * 0.02);  // 2 ticks = 20 ms
constexpr int kQuantumMs = 20;
constexpr uint16_t kKernelCS = 1u << 3;
constexpr uint16_t kKernelSS = 2u << 3;
constexpr uint64_t kInitialRflags = 0x202;
constexpr uint32_t kInitialMxcsr = 0x1f80;
constexpr uint64_t kHostFakeCR3 = 0x0000'0000'0010'2000ULL;

static_assert(kTaskTimerPeriod == 2);

struct TaskContext {
  uint64_t cr3, rip, rflags, reserved1;            // offset 0x00
  uint64_t cs, ss, fs, gs;                         // offset 0x20
  uint64_t rax, rbx, rcx, rdx, rdi, rsi, rsp, rbp; // offset 0x40
  uint64_t r8, r9, r10, r11, r12, r13, r14, r15;   // offset 0x80
  std::array<uint8_t, 512> fxsave_area;            // offset 0xc0
} __attribute__((packed));

static_assert(sizeof(TaskContext) == 704);
static_assert(sizeof(TaskContext) == 0x2c0);
static_assert(offsetof(TaskContext, fxsave_area) == 0xc0);

using TaskFunc = void(uint64_t, int64_t);

void FakeTaskB(uint64_t, int64_t) {}
void FakeTaskIdle(uint64_t, int64_t) {}
void FakeExtraTask(uint64_t, int64_t) {}

struct SwitchRecord {
  uint64_t next_id;
  uint64_t current_id;
  uint64_t saved_into_id;
  bool current_sleep;
  std::vector<uint64_t> queue_after;
};

class TaskManager;

class Task {
 public:
  static constexpr size_t kDefaultStackBytes = 4096;

  Task(uint64_t id, TaskManager* mgr) : id_{id}, mgr_{mgr} {}

  Task& InitContext(TaskFunc* f, int64_t data) {
    const size_t stack_size = kDefaultStackBytes / sizeof(stack_[0]);
    stack_.resize(stack_size);
    const uint64_t stack_end = reinterpret_cast<uint64_t>(stack_.data() + stack_size);

    std::memset(&context_, 0, sizeof(context_));
    context_.cr3 = kHostFakeCR3;
    context_.rflags = kInitialRflags;
    context_.cs = kKernelCS;
    context_.ss = kKernelSS;
    context_.rsp = (stack_end & ~0xfull) - 8;
    context_.rip = reinterpret_cast<uint64_t>(f);
    context_.rdi = id_;
    context_.rsi = static_cast<uint64_t>(data);

    std::memcpy(&context_.fxsave_area[24], &kInitialMxcsr, sizeof(kInitialMxcsr));
    initialized_ = true;
    return *this;
  }

  TaskContext& Context() { return context_; }
  const TaskContext& Context() const { return context_; }
  uint64_t ID() const { return id_; }
  bool IsInitialized() const { return initialized_; }

  Task& Sleep();
  Task& Wakeup();

  // Host simulation metadata for verifying TaskB resume & Idle HLT tracking
  std::string name;
  bool is_idle = false;
  uint64_t work_counter = 0;

 private:
  uint64_t id_;
  TaskManager* mgr_;
  std::vector<uint64_t> stack_;
  alignas(16) TaskContext context_{};
  bool initialized_ = false;
};

// Mirror of osbook_day14a TaskManager (fixed 4a22c5f behavior)
class TaskManager {
 public:
  TaskManager() {
    auto& main_task = NewTask();
    main_task.name = "Main";
    running_.push_back(&main_task);
  }

  Task& NewTask() {
    ++latest_id_;
    return *tasks_.emplace_back(std::make_unique<Task>(latest_id_, this));
  }

  size_t TasksCount() const { return tasks_.size(); }
  size_t RunningCount() const { return running_.size(); }
  Task* CurrentTask() const { return running_.empty() ? nullptr : running_.front(); }

  std::vector<uint64_t> RunningIDs() const {
    std::vector<uint64_t> ids;
    ids.reserve(running_.size());
    for (const Task* t : running_) {
      ids.push_back(t->ID());
    }
    return ids;
  }

  const std::vector<SwitchRecord>& SwitchLog() const { return switch_log_; }

  // Safe guard wrapper detects empty running_ (osbook_day14a kernel lacks this guard!)
  bool SwitchTask(bool current_sleep = false) {
    if (running_.empty()) {
      return false;
    }
    Task* current_task = running_.front();
    running_.pop_front();
    if (!current_sleep) {
      running_.push_back(current_task);
    }
    if (running_.empty()) {
      // Host guard catches F3: sleeping the last runnable task causes UB in day14a
      empty_queue_faults_++;
      return false;
    }
    Task* next_task = running_.front();

    // Host simulation of SwitchContext(&next_task->Context(), &current_task->Context())
    current_task->Context().rip = fake_rip_;
    current_task->Context().rflags = kInitialRflags;
    fake_rip_ += 0x10;
    switch_log_.push_back(
        {next_task->ID(), current_task->ID(), current_task->ID(), current_sleep, RunningIDs()});
    return true;
  }

  void Sleep(Task* task) {
    auto it = std::find(running_.begin(), running_.end(), task);

    if (it == running_.begin()) {
      if (it == running_.end()) {
        return;
      }
      SwitchTask(true);
      return;
    }

    if (it == running_.end()) {
      return;
    }

    running_.erase(it);
  }

  Error Sleep(uint64_t id) {
    auto it = std::find_if(tasks_.begin(), tasks_.end(),
                           [id](const auto& t) { return t->ID() == id; });
    if (it == tasks_.end()) {
      return MAKE_ERROR(Error::kNoSuchTask);
    }
    Sleep(it->get());
    return MAKE_ERROR(Error::kSuccess);
  }

  void Wakeup(Task* task) {
    auto it = std::find(running_.begin(), running_.end(), task);
    if (it == running_.end()) {
      running_.push_back(task);
    }
  }

  Error Wakeup(uint64_t id) {
    auto it = std::find_if(tasks_.begin(), tasks_.end(),
                           [id](const auto& t) { return t->ID() == id; });
    if (it == tasks_.end()) {
      return MAKE_ERROR(Error::kNoSuchTask);
    }
    Wakeup(it->get());
    return MAKE_ERROR(Error::kSuccess);
  }

  size_t EmptyQueueFaults() const { return empty_queue_faults_; }

  Task* FindTask(uint64_t id) const {
    auto it = std::find_if(tasks_.begin(), tasks_.end(),
                           [id](const auto& t) { return t->ID() == id; });
    return (it == tasks_.end()) ? nullptr : it->get();
  }

  void ResetFaults() { empty_queue_faults_ = 0; }

 private:
  std::vector<std::unique_ptr<Task>> tasks_{};
  uint64_t latest_id_{0};
  std::deque<Task*> running_{};
  uint64_t fake_rip_ = 0x2000;
  std::vector<SwitchRecord> switch_log_{};
  size_t empty_queue_faults_ = 0;
};

Task& Task::Sleep() {
  mgr_->Sleep(this);
  return *this;
}

Task& Task::Wakeup() {
  mgr_->Wakeup(this);
  return *this;
}

// ---- Fault Injection F1: e790ec9 double-pop bug simulator ----
struct DoublePopOutcome {
  size_t initial_size;
  uint64_t real_caller_id;
  uint64_t saved_into_id;
  uint64_t chosen_next_id;
  bool empty_ub;
  bool context_corrupted;
  bool skipped_neighbor;
};

DoublePopOutcome SimulateE790ec9DoublePopBug(size_t n) {
  assert(n >= 1);
  std::deque<uint64_t> q;
  for (uint64_t i = 1; i <= n; ++i) {
    q.push_back(i);
  }
  const uint64_t real_caller = q.front();

  // Buggy Sleep(running_.front()) from commit e790ec9:
  //   running_.pop_front();
  //   SwitchTask();  // pops AGAIN!
  q.pop_front();
  if (q.empty()) {
    return {n, real_caller, 0, 0, true, true, false};
  }
  const uint64_t wrongly_saved_into = q.front();
  q.pop_front();
  q.push_back(wrongly_saved_into);
  const uint64_t chosen_next = q.front();

  return {
      n,
      real_caller,
      wrongly_saved_into,
      chosen_next,
      false,
      wrongly_saved_into != real_caller,
      (n >= 3 && chosen_next != 2),
  };
}

// ---- Fault Injection F2: Missing cli/sti around running_ erase ----
struct RaceOutcome {
  bool erased_wrong_task;
  bool double_pop_or_invalid_it;
  size_t final_size;
  std::vector<uint64_t> final_ids;
};

RaceOutcome SimulateMissingCliStiRace() {
  // Suppose Main calls Sleep(taskb_id=2) with running_ = [1, 2, 3, 4].
  // Step 1: it = std::find(...) finds index 1 (Task 2).
  // Step 2: Timer IRQ fires BEFORE running_.erase(it)!
  //         SwitchTask() pops 1 and pushes 1 to back -> [2, 3, 4, 1].
  // Step 3: Returning from IRQ, stale position index 1 now points to Task 3!
  std::deque<uint64_t> q{1, 2, 3, 4};
  const size_t stale_index = 1;  // Task 2 before IRQ
  // Preemptive SwitchTask() during unlocked window:
  const uint64_t popped = q.front();
  q.pop_front();
  q.push_back(popped);
  // Stale erase position now hits Task 3 (and in libstdc++/libc++ deque it's UB!)
  const uint64_t victim = q[stale_index];
  q.erase(q.begin() + static_cast<std::ptrdiff_t>(stale_index));
  return {victim != 2, true, q.size(), {q.begin(), q.end()}};
}

// ---- CPU utilization & latency verification ----
struct PerfSummary {
  size_t runnable;
  int cycle_ms;
  int worst_latency_ms;
  double taskb_busy_pct;
  double idle_hlt_pct;
};

PerfSummary SimulateSlots(bool taskb_sleeping, size_t total_slots = 120) {
  TaskManager mgr;
  auto& taskb = mgr.NewTask();
  taskb.name = "TaskB";
  taskb.InitContext(FakeTaskB, 45).Wakeup();
  auto& idle1 = mgr.NewTask();
  idle1.name = "TaskIdle1";
  idle1.is_idle = true;
  idle1.InitContext(FakeTaskIdle, 0xdeadbeef).Wakeup();
  auto& idle2 = mgr.NewTask();
  idle2.name = "TaskIdle2";
  idle2.is_idle = true;
  idle2.InitContext(FakeTaskIdle, 0xcafebabe).Wakeup();

  if (taskb_sleeping) {
    const Error err = mgr.Sleep(taskb.ID());
    assert(!err);
  }

  size_t taskb_slots = 0;
  size_t idle_slots = 0;
  for (size_t s = 0; s < total_slots; ++s) {
    Task* cur = mgr.CurrentTask();
    assert(cur != nullptr);
    if (cur->ID() == taskb.ID()) {
      ++taskb_slots;
      cur->work_counter += 100;
    } else if (cur->is_idle) {
      ++idle_slots;
    }
    assert(mgr.SwitchTask());
  }

  const size_t n = mgr.RunningCount();
  return {
      n,
      static_cast<int>(n) * kQuantumMs,
      static_cast<int>(n - 1) * kQuantumMs,
      100.0 * static_cast<double>(taskb_slots) / static_cast<double>(total_slots),
      100.0 * static_cast<double>(idle_slots) / static_cast<double>(total_slots),
  };
}

}  // namespace mikan_ch14_1

int main() {
  using namespace mikan_ch14_1;

  std::cout << "=== Chapter 14.1: Task Sleep and Run Queue (osbook_day14a) ===\n";

  // 1. Error::kNoSuchTask & code_names_ check
  const Error e_ok = MAKE_ERROR(Error::kSuccess);
  const Error e_missing = MAKE_ERROR(Error::kNoSuchTask);
  assert(!e_ok && std::string_view(e_ok.Name()) == "kSuccess");
  assert(static_cast<bool>(e_missing) && std::string_view(e_missing.Name()) == "kNoSuchTask");
  std::cout << "[PASS] Error::kNoSuchTask=" << Error::kNoSuchTask
            << ", name=" << e_missing.Name() << "\n";

  // 2. TaskManager constructor auto-enqueues Main (ID=1); new tasks require explicit Wakeup()
  TaskManager mgr;
  assert(mgr.TasksCount() == 1);
  assert(mgr.RunningCount() == 1);
  assert(mgr.RunningIDs() == (std::vector<uint64_t>{1}));

  // F5 check: without Wakeup(), task stays in tasks_ only (never scheduled)
  Task& sleepy_new = mgr.NewTask().InitContext(FakeTaskB, 45);
  const uint64_t taskb_id = sleepy_new.ID();
  assert(taskb_id == 2);
  assert(mgr.TasksCount() == 2);
  assert(mgr.RunningCount() == 1);
  assert(mgr.SwitchTask());
  assert(mgr.CurrentTask()->ID() == 1);  // Only Main runs!

  // Fluent interface check (commit fae3c5d: Sleep/Wakeup return Task&)
  const uint64_t chained_id = sleepy_new.Wakeup().Sleep().Wakeup().ID();
  assert(chained_id == taskb_id);
  assert(mgr.RunningIDs() == (std::vector<uint64_t>{1, 2}));
  assert(reinterpret_cast<uintptr_t>(&sleepy_new.Context()) % 16 == 0);
  assert(sleepy_new.Context().rsp % 16 == 8);

  const uint64_t idle1_id = mgr.NewTask().InitContext(FakeTaskIdle, 0xdeadbeef).Wakeup().ID();
  const uint64_t idle2_id = mgr.NewTask().InitContext(FakeTaskIdle, 0xcafebabe).Wakeup().ID();
  assert(mgr.RunningIDs() == (std::vector<uint64_t>{1, 2, 3, 4}));
  std::cout << "[PASS] TasksCount=" << mgr.TasksCount()
            << ", RunningIDs=[1,2,3,4], Fluent ID=" << taskb_id << "\n";

  // 3. Sleep/Wakeup error handling (kNoSuchTask) & Wakeup idempotency
  assert(mgr.Sleep(999).Cause() == Error::kNoSuchTask);
  assert(mgr.Wakeup(999).Cause() == Error::kNoSuchTask);
  assert(!mgr.Wakeup(taskb_id));  // Already running -> no duplicate
  assert(mgr.RunningIDs() == (std::vector<uint64_t>{1, 2, 3, 4}));

  // 4. Non-front Sleep(taskb_id), idempotent re-Sleep, counter freeze & resume
  assert(mgr.SwitchTask());  // 1 -> 2
  assert(mgr.CurrentTask()->ID() == taskb_id);
  sleepy_new.work_counter = 12345;
  assert(mgr.SwitchTask());  // 2 -> 3
  assert(mgr.SwitchTask());  // 3 -> 4
  assert(mgr.SwitchTask());  // 4 -> 1
  assert(mgr.RunningIDs() == (std::vector<uint64_t>{1, 2, 3, 4}));

  assert(!mgr.Sleep(taskb_id));
  assert(mgr.RunningIDs() == (std::vector<uint64_t>{1, 3, 4}));
  assert(!mgr.Sleep(taskb_id));  // Already sleeping -> no-op
  assert(mgr.RunningIDs() == (std::vector<uint64_t>{1, 3, 4}));
  for (int i = 0; i < 6; ++i) {
    assert(mgr.CurrentTask()->ID() != taskb_id);
    assert(mgr.SwitchTask());
  }
  assert(sleepy_new.work_counter == 12345);  // Frozen while sleeping

  assert(!mgr.Wakeup(taskb_id));  // Appended to tail
  assert(mgr.RunningIDs() == (std::vector<uint64_t>{1, 3, 4, 2}));
  assert(mgr.SwitchTask());  // 1 -> 3
  assert(mgr.SwitchTask());  // 3 -> 4
  assert(mgr.SwitchTask());  // 4 -> 2
  assert(mgr.CurrentTask()->ID() == taskb_id);
  sleepy_new.work_counter += 100;
  assert(sleepy_new.work_counter == 12445);
  std::cout << "[PASS] Sleep(non-front)/Wakeup(tail) counter preserved: 12345 -> 12445\n";

  // 5. Front (self) Sleep via fixed SwitchTask(true) (commit 4a22c5f)
  const uint64_t rip_before = sleepy_new.Context().rip;
  const size_t log_before = mgr.SwitchLog().size();
  assert(!mgr.Sleep(taskb_id));  // TaskB is currently front!
  assert(mgr.RunningIDs() == (std::vector<uint64_t>{1, 3, 4}));
  assert(mgr.SwitchLog().size() == log_before + 1);
  const auto& rec = mgr.SwitchLog().back();
  assert(rec.current_sleep == true);
  assert(rec.current_id == taskb_id);
  assert(rec.saved_into_id == taskb_id);  // Saved into TaskB's own context!
  assert(rec.next_id == 1);
  assert(sleepy_new.Context().rip != rip_before);
  std::cout << "[PASS] Self-sleep fixed (4a22c5f): saved_into=" << rec.saved_into_id
            << ", next=" << rec.next_id << ", queue=[1,3,4]\n";

  // 6. Fault Injection F1: e790ec9 double-pop bug for N=1..4
  for (size_t n = 1; n <= 4; ++n) {
    const auto out = SimulateE790ec9DoublePopBug(n);
    assert(out.context_corrupted);
    if (n == 1) {
      assert(out.empty_ub);
    } else if (n == 2) {
      assert(out.saved_into_id == 2 && out.chosen_next_id == 2);
    } else {
      assert(out.saved_into_id == 2 && out.skipped_neighbor && out.chosen_next_id == 3);
    }
  }
  std::cout << "[PASS] Fault F1 (e790ec9 double-pop) reproduced for N=1..4\n";

  // 7. Fault Injection F2: Missing cli/sti race on running_
  const auto race = SimulateMissingCliStiRace();
  assert(race.erased_wrong_task && race.double_pop_or_invalid_it && race.final_size == 3);
  assert(race.final_ids == (std::vector<uint64_t>{2, 4, 1}));
  std::cout << "[PASS] Fault F2 (missing cli/sti race): erased Task 3 instead of Task 2\n";

  // 8. Fault Injection F3: Sleeping the last runnable task -> empty running_ UB
  TaskManager solo_mgr;
  solo_mgr.Sleep(1);
  assert(solo_mgr.EmptyQueueFaults() == 1);
  assert(solo_mgr.RunningCount() == 0);
  std::cout << "[PASS] Fault F3 (empty running_ guard): caught empty queue on last-task sleep\n";

  // 9. Fault Injection F4: Magic number Sleep(2) vs dynamic taskb_id (commit fae3c5d)
  TaskManager reorder_mgr;
  const uint64_t accidental_extra_id = reorder_mgr.NewTask().InitContext(FakeExtraTask, 0).Wakeup().ID();
  const uint64_t real_taskb_id = reorder_mgr.NewTask().InitContext(FakeTaskB, 45).Wakeup().ID();
  assert(accidental_extra_id == 2 && real_taskb_id == 3);
  assert(!reorder_mgr.Sleep(2));  // Hardcoded '2' wrongly puts ExtraTask to sleep!
  assert(reorder_mgr.RunningIDs() == (std::vector<uint64_t>{1, 3}));
  assert(!reorder_mgr.Wakeup(2));
  assert(!reorder_mgr.Sleep(real_taskb_id));  // Dynamic ID sleeps the intended TaskB
  assert(reorder_mgr.RunningIDs() == (std::vector<uint64_t>{1, 2}));
  std::cout << "[PASS] Fault F4 (magic number Sleep(2)): dynamic ID=" << real_taskb_id
            << " avoids wrong target\n";

  // 10. Performance & CPU utilization comparison (Active 4 tasks vs TaskB sleeping 3 tasks)
  const auto active = SimulateSlots(false, 120);
  const auto sleeping = SimulateSlots(true, 120);
  assert(active.runnable == 4 && active.cycle_ms == 80 && active.worst_latency_ms == 60);
  assert(active.taskb_busy_pct == 25.0 && active.idle_hlt_pct == 50.0);
  assert(sleeping.runnable == 3 && sleeping.cycle_ms == 60 && sleeping.worst_latency_ms == 40);
  assert(sleeping.taskb_busy_pct == 0.0 && std::abs(sleeping.idle_hlt_pct - (200.0 / 3.0)) < 1e-9);
  assert(idle1_id == 3 && idle2_id == 4);
  std::cout << std::fixed << std::setprecision(1)
            << "[PASS] Perf Active(4): cycle=" << active.cycle_ms << "ms, max_lat="
            << active.worst_latency_ms << "ms, TaskB_busy=" << active.taskb_busy_pct
            << "%, HLT=" << active.idle_hlt_pct << "%\n"
            << "[PASS] Perf Sleep(3) : cycle=" << sleeping.cycle_ms << "ms, max_lat="
            << sleeping.worst_latency_ms << "ms, TaskB_busy=" << sleeping.taskb_busy_pct
            << "%, HLT=" << sleeping.idle_hlt_pct << "%\n";

  std::cout << "ALL CHAPTER 14.1 C++20 VERIFICATION TESTS PASSED!\n";
  return 0;
}

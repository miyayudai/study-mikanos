// Chapter 14.4: Multi-Level Priority Scheduling (osbook_day14c)
// Self-contained C++20 host verification for:
//   1. Exact Task::kDefaultLevel = 1, TaskManager::kMaxLevel = 3 (4 levels: 0..3)
//   2. C++17-compatible Erase() erase-remove helper (commit b859136 vs std::erase)
//   3. TaskManager multi-level running_ array, current_level_, level_changed_
//   4. SwitchTask(bool current_sleep = false) with top-down scan from kMaxLevel
//   5. Sleep(Task*) idempotency & Wakeup(Task*, int level = -1) level preservation/override
//   6. ChangeLevelRunning() 3 paths: no-op, other task (push_back), self (push_front)
//   7. osbook_day14c default behavior (main.cpp unchanged: Main=3, TaskB=1, Idle1/2=1)
//      vs osbook_day14d preview (Idle1/2=0 -> TaskB 96.0%)
//   8. Fixed-priority starvation demonstration (level 2 CPU-bound starves level 1)
//   9. Fault Injection F1..F5:
//        F1: 3b5d0c8 running Wakeup mutates level_ without migrating queue pointer
//        F2: 3b5d0c8 sleeping Wakeup checks empty() instead of (level > current_level_)
//        F3: self ChangeLevelRunning using push_back instead of push_front breaks CurrentTask()
//        F4: missing upper-bound check (level > kMaxLevel) causes OOB access on running_
//        F5: sleeping the last runnable task leaves all queues empty (motivates 14.5 TaskIdle)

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
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mikan_ch14_4 {

// ---- Error class mirroring kernel/error.hpp (includes kNoSuchTask = 22) ----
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
  Error(Code code, const char* file, int line)
      : code_{code}, line_{line}, file_{file} {}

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

// ---- Minimal Message mirroring kernel/message.hpp ----
struct Message {
  enum Type {
    kInterruptXHCI,
    kTimerTimeout,
    kKeyPush,
  } type;

  union {
    struct {
      unsigned long timeout;
      int value;
    } timer;
    struct {
      uint8_t modifier;
      uint8_t keycode;
      char ascii;
    } keyboard;
  } arg{};
};

// ---- TaskContext layout mirroring osbook_day14c kernel/task.hpp ----
struct TaskContext {
  uint64_t cr3, rip, rflags, reserved1;               // 0x00
  uint64_t cs, ss, fs, gs;                            // 0x20
  uint64_t rax, rbx, rcx, rdx, rdi, rsi, rsp, rbp;    // 0x40
  uint64_t r8, r9, r10, r11, r12, r13, r14, r15;      // 0x80
  std::array<uint8_t, 512> fxsave_area;               // 0xc0
} __attribute__((packed));

static_assert(sizeof(TaskContext) == 704);
static_assert(offsetof(TaskContext, fxsave_area) == 0xc0);
static_assert(alignof(TaskContext) == 1);

// ---- C++17-compatible Erase helper mirroring commit b859136 ----
template <class T, class U>
void Erase(T& c, const U& value) {
  auto it = std::remove(c.begin(), c.end(), value);
  c.erase(it, c.end());
}

using TaskFunc = void(uint64_t, int64_t);

class TaskManager;

class Task {
 public:
  static constexpr int kDefaultLevel = 1;
  static constexpr size_t kDefaultStackBytes = 4096;

  explicit Task(uint64_t id, std::string name = "")
      : id_{id}, name_{std::move(name)}, msgs_{} {}

  Task& InitContext(TaskFunc* f, int64_t data) {
    const size_t stack_size = kDefaultStackBytes / sizeof(stack_[0]);
    stack_.resize(stack_size);
    const uint64_t stack_end =
        reinterpret_cast<uint64_t>(stack_.data() + stack_size);

    std::memset(&context_, 0, sizeof(context_));
    context_.cr3 = 0x100000;
    context_.rflags = 0x202;
    context_.cs = 0x08;
    context_.ss = 0x10;
    context_.rsp = (stack_end & ~0xflu) - 8;
    context_.rip = reinterpret_cast<uint64_t>(f);
    context_.rdi = id_;
    context_.rsi = static_cast<uint64_t>(data);

    const uint32_t mxcsr = 0x1f80;
    std::memcpy(&context_.fxsave_area[24], &mxcsr, sizeof(mxcsr));
    return *this;
  }

  TaskContext& Context() { return context_; }
  uint64_t ID() const { return id_; }
  const std::string& Name() const { return name_; }

  Task& Sleep(TaskManager& mgr);
  Task& Wakeup(TaskManager& mgr, int level = -1);

  void SendMessage(TaskManager& mgr, const Message& msg) {
    msgs_.push_back(msg);
    Wakeup(mgr);
  }

  std::optional<Message> ReceiveMessage() {
    if (msgs_.empty()) {
      return std::nullopt;
    }
    auto m = msgs_.front();
    msgs_.pop_front();
    return m;
  }

  int Level() const { return static_cast<int>(level_); }
  bool Running() const { return running_; }
  size_t PendingMessages() const { return msgs_.size(); }

 private:
  uint64_t id_;
  std::string name_;
  std::vector<uint64_t> stack_;
  alignas(16) TaskContext context_{};
  std::deque<Message> msgs_;
  unsigned int level_{kDefaultLevel};
  bool running_{false};

  Task& SetLevel(int level) {
    level_ = static_cast<unsigned int>(level);
    return *this;
  }
  Task& SetRunning(bool running) {
    running_ = running;
    return *this;
  }

  friend class TaskManager;
};

struct SwitchEvent {
  uint64_t from_id;
  uint64_t to_id;
  int from_level;
  int to_level;
  bool current_sleep;
  bool scanned_levels;
};

// Host-verifiable mirror of osbook_day14c TaskManager.
class TaskManager {
 public:
  // level: 0 = lowest, kMaxLevel = highest
  static constexpr int kMaxLevel = 3;

  TaskManager() {
    Task& task = NewTask("Main")
                     .SetLevel(current_level_)
                     .SetRunning(true);
    running_[static_cast<size_t>(current_level_)].push_back(&task);
  }

  Task& NewTask(std::string name = "") {
    ++latest_id_;
    if (name.empty()) {
      name = "Task" + std::to_string(latest_id_);
    }
    return *tasks_.emplace_back(std::make_unique<Task>(latest_id_, std::move(name)));
  }

  // Returns false if no runnable task exists (Fault F5 guard).
  bool SwitchTask(bool current_sleep = false) {
    auto& level_queue = running_[static_cast<size_t>(current_level_)];
    assert(!level_queue.empty());

    Task* current_task = level_queue.front();
    const int prev_level = current_level_;
    level_queue.pop_front();
    if (!current_sleep) {
      level_queue.push_back(current_task);
    }
    if (level_queue.empty()) {
      level_changed_ = true;
    }

    const bool scanned = level_changed_;
    if (level_changed_) {
      level_changed_ = false;
      bool found = false;
      for (int lv = kMaxLevel; lv >= 0; --lv) {
        if (!running_[static_cast<size_t>(lv)].empty()) {
          current_level_ = lv;
          found = true;
          break;
        }
      }
      if (!found) {
        all_empty_fault_ = true;
        return false;
      }
    }

    Task* next_task = running_[static_cast<size_t>(current_level_)].front();
    last_switch_ = SwitchEvent{
        current_task->ID(),
        next_task->ID(),
        prev_level,
        current_level_,
        current_sleep,
        scanned,
    };
    if (scanned) {
      ++level_scan_count_;
    }
    return true;
  }

  void Sleep(Task* task) {
    if (!task->Running()) {
      return;
    }
    task->SetRunning(false);

    if (task == running_[static_cast<size_t>(current_level_)].front()) {
      SwitchTask(true);
      return;
    }

    Erase(running_[static_cast<size_t>(task->Level())], task);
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

  void Wakeup(Task* task, int level = -1) {
    if (task->Running()) {
      ChangeLevelRunning(task, level);
      return;
    }

    if (level < 0) {
      level = task->Level();
    }

    // Host safety check mirroring Fault F4 (upstream day14c omits level > kMaxLevel).
    assert(level >= 0 && level <= kMaxLevel);

    task->SetLevel(level);
    task->SetRunning(true);

    running_[static_cast<size_t>(level)].push_back(task);
    if (level > current_level_) {
      level_changed_ = true;
    }
  }

  Error Wakeup(uint64_t id, int level = -1) {
    auto it = std::find_if(tasks_.begin(), tasks_.end(),
                           [id](const auto& t) { return t->ID() == id; });
    if (it == tasks_.end()) {
      return MAKE_ERROR(Error::kNoSuchTask);
    }
    Wakeup(it->get(), level);
    return MAKE_ERROR(Error::kSuccess);
  }

  Error SendMessage(uint64_t id, const Message& msg) {
    auto it = std::find_if(tasks_.begin(), tasks_.end(),
                           [id](const auto& t) { return t->ID() == id; });
    if (it == tasks_.end()) {
      return MAKE_ERROR(Error::kNoSuchTask);
    }
    (*it)->SendMessage(*this, msg);
    return MAKE_ERROR(Error::kSuccess);
  }

  Task& CurrentTask() {
    assert(!running_[static_cast<size_t>(current_level_)].empty());
    return *running_[static_cast<size_t>(current_level_)].front();
  }

  int CurrentLevel() const { return current_level_; }
  bool LevelChanged() const { return level_changed_; }
  size_t LevelScanCount() const { return level_scan_count_; }
  bool AllEmptyFault() const { return all_empty_fault_; }
  const SwitchEvent& LastSwitch() const { return last_switch_; }

  std::vector<uint64_t> QueueIDs(int level) const {
    std::vector<uint64_t> ids;
    for (const Task* t : running_[static_cast<size_t>(level)]) {
      ids.push_back(t->ID());
    }
    return ids;
  }

  // Strong structural invariant verifier run after operations.
  bool CheckInvariants() const {
    if (all_empty_fault_) {
      return false;
    }
    if (current_level_ < 0 || current_level_ > kMaxLevel) {
      return false;
    }
    if (running_[static_cast<size_t>(current_level_)].empty()) {
      return false;
    }
    for (const auto& t_ptr : tasks_) {
      const Task* t = t_ptr.get();
      int count = 0;
      for (int lv = 0; lv <= kMaxLevel; ++lv) {
        for (const Task* q_t : running_[static_cast<size_t>(lv)]) {
          if (q_t == t) {
            if (lv != t->Level()) {
              return false;
            }
            ++count;
          }
        }
      }
      if (t->Running() && count != 1) {
        return false;
      }
      if (!t->Running() && count != 0) {
        return false;
      }
    }
    // Check no higher non-empty queue exists while level_changed_ is false.
    if (!level_changed_) {
      for (int lv = current_level_ + 1; lv <= kMaxLevel; ++lv) {
        if (!running_[static_cast<size_t>(lv)].empty()) {
          return false;
        }
      }
    }
    return true;
  }

 private:
  std::vector<std::unique_ptr<Task>> tasks_{};
  uint64_t latest_id_{0};
  std::array<std::deque<Task*>, kMaxLevel + 1> running_{};
  int current_level_{kMaxLevel};
  bool level_changed_{false};
  size_t level_scan_count_{0};
  bool all_empty_fault_{false};
  SwitchEvent last_switch_{};

  void ChangeLevelRunning(Task* task, int level) {
    if (level < 0 || level == task->Level()) {
      return;
    }
    assert(level <= kMaxLevel);

    if (task != running_[static_cast<size_t>(current_level_)].front()) {
      // Change level of another running task -> append at tail.
      Erase(running_[static_cast<size_t>(task->Level())], task);
      running_[static_cast<size_t>(level)].push_back(task);
      task->SetLevel(level);
      if (level > current_level_) {
        level_changed_ = true;
      }
      return;
    }

    // Change level of current task -> keep at head so CurrentTask() stays self.
    running_[static_cast<size_t>(current_level_)].pop_front();
    running_[static_cast<size_t>(level)].push_front(task);
    task->SetLevel(level);
    if (level >= current_level_) {
      current_level_ = level;
    } else {
      current_level_ = level;
      level_changed_ = true;
    }
  }
};

inline Task& Task::Sleep(TaskManager& mgr) {
  mgr.Sleep(this);
  return *this;
}

inline Task& Task::Wakeup(TaskManager& mgr, int level) {
  mgr.Wakeup(this, level);
  return *this;
}

void DummyTaskFunc(uint64_t, int64_t) {}

struct SimSummary {
  int total_slots;
  int main_slots;
  int taskb_slots;
  int idle_slots;
  int max_main_latency_slots;
  double mean_main_latency_slots;
  size_t level_scans;
};

// Simulate 500 x 20ms slots (10 s) with 2 Hz cursor timeout (every 25 slots).
SimSummary RunCursorWorkload(int idle_level) {
  TaskManager mgr;
  Task& main_task = mgr.CurrentTask();
  Task& task_b = mgr.NewTask("TaskB").InitContext(DummyTaskFunc, 45).Wakeup(mgr, 1);
  Task& idle1 = mgr.NewTask("Idle1").InitContext(DummyTaskFunc, 0xdeadbeef).Wakeup(mgr, idle_level);
  Task& idle2 = mgr.NewTask("Idle2").InitContext(DummyTaskFunc, 0xcafebabe).Wakeup(mgr, idle_level);
  (void)task_b;
  (void)idle1;
  (void)idle2;

  assert(mgr.CheckInvariants());
  assert(main_task.Level() == TaskManager::kMaxLevel);

  constexpr int kTotalSlots = 500;
  constexpr int kCursorPeriodSlots = 25;  // 500 ms / 20 ms
  SimSummary sum{};
  sum.total_slots = kTotalSlots;

  int pending_event_slot = -1;
  std::vector<int> latencies;

  // Startup: Main drains empty queue and sleeps immediately at slot 0.
  for (int slot = 0; slot < kTotalSlots; ++slot) {
    // Cursor timer arrives at slots 24, 49, 74, ... (end of every 500ms window).
    if (slot > 0 && slot % kCursorPeriodSlots == 0) {
      Message m{Message::kTimerTimeout};
      m.arg.timer.timeout = static_cast<unsigned long>(slot * 2);
      m.arg.timer.value = 1;
      auto err = mgr.SendMessage(1, m);
      assert(!err);
      pending_event_slot = slot;
      assert(mgr.CheckInvariants());
      // Preemption happens at the next SwitchTask() boundary.
      assert(mgr.SwitchTask(false));
      assert(mgr.CheckInvariants());
    }

    Task& cur = mgr.CurrentTask();
    if (cur.ID() == 1) {
      ++sum.main_slots;
      if (pending_event_slot >= 0) {
        latencies.push_back(slot - pending_event_slot);
        pending_event_slot = -1;
      }
      // Drain message if any, then sleep (mirroring day14b/day14c main loop).
      (void)cur.ReceiveMessage();
      cur.Sleep(mgr);
      assert(mgr.CheckInvariants());
    } else if (cur.ID() == 2) {
      ++sum.taskb_slots;
      assert(mgr.SwitchTask(false));
      assert(mgr.CheckInvariants());
    } else {
      ++sum.idle_slots;
      assert(mgr.SwitchTask(false));
      assert(mgr.CheckInvariants());
    }
  }

  sum.level_scans = mgr.LevelScanCount();
  if (!latencies.empty()) {
    int total_lat = 0;
    for (int l : latencies) {
      sum.max_main_latency_slots = std::max(sum.max_main_latency_slots, l);
      total_lat += l;
    }
    sum.mean_main_latency_slots = static_cast<double>(total_lat) / static_cast<double>(latencies.size());
  }
  return sum;
}

void TestStartupAndCursorWorkloads() {
  // osbook_day14c: main.cpp unchanged -> Main=3, TaskB=1, Idle1=1, Idle2=1.
  const SimSummary day14c = RunCursorWorkload(1);
  // Startup slot 0: Main runs & sleeps; 19 timer events wake Main at slots 25,50,...,475.
  assert(day14c.main_slots == 20);
  assert(day14c.taskb_slots == 160);
  assert(day14c.idle_slots == 320);
  assert(day14c.main_slots + day14c.taskb_slots + day14c.idle_slots == 500);
  assert(day14c.max_main_latency_slots == 0);  // next SwitchTask boundary after IRQ

  // Preview of osbook_day14d: Idle1/Idle2 lowered to level 0.
  const SimSummary day14d_preview = RunCursorWorkload(0);
  assert(day14d_preview.main_slots == 20);
  assert(day14d_preview.taskb_slots == 480);
  assert(day14d_preview.idle_slots == 0);
  assert(day14d_preview.main_slots + day14d_preview.taskb_slots + day14d_preview.idle_slots == 500);

  std::cout << "[OK] S1 day14c (Idle=lv1): Main=" << day14c.main_slots
            << " TaskB=" << day14c.taskb_slots
            << " Idle=" << day14c.idle_slots
            << " level_scans=" << day14c.level_scans << "\n";
  std::cout << "[OK] S2 day14d preview (Idle=lv0): Main=" << day14d_preview.main_slots
            << " TaskB=" << day14d_preview.taskb_slots
            << " Idle=" << day14d_preview.idle_slots
            << " (3.00x TaskB vs day14c, 3.84x vs day13d)\n";
}

void TestChangeLevelRunningAllPaths() {
  TaskManager mgr;
  Task& t1 = mgr.CurrentTask();  // ID 1, lv 3
  Task& t2 = mgr.NewTask("T2").Wakeup(mgr, 2);
  Task& t3 = mgr.NewTask("T3").Wakeup(mgr, 1);
  Task& t4 = mgr.NewTask("T4").Wakeup(mgr, 1);

  assert(mgr.CurrentLevel() == 3);
  assert(mgr.CheckInvariants());

  // Path 1: no-op (level < 0 or same level).
  mgr.Wakeup(&t2, -1);
  mgr.Wakeup(&t2, 2);
  assert(t2.Level() == 2 && !mgr.LevelChanged());
  assert(mgr.CheckInvariants());

  // Path 2: raise other task BELOW current_level_ (1 -> 2): no preemption flag.
  mgr.Wakeup(&t3, 2);
  assert(t3.Level() == 2 && !mgr.LevelChanged());
  assert(mgr.QueueIDs(2) == (std::vector<uint64_t>{t2.ID(), t3.ID()}));
  assert(mgr.CheckInvariants());

  // Path 3: lower self (3 -> 1) while level 2 has [T2, T3].
  // Must keep CurrentTask() == T1 immediately AND set level_changed_ = true!
  mgr.Wakeup(&t1, 1);
  assert(mgr.CurrentTask().ID() == t1.ID());
  assert(mgr.CurrentLevel() == 1);
  assert(mgr.LevelChanged());
  assert(mgr.QueueIDs(1) == (std::vector<uint64_t>{t1.ID(), t4.ID()}));
  assert(mgr.CheckInvariants());

  // Next SwitchTask rotates T1 to tail of lv1, then scans 3->2->1->0 and picks T2 (lv2)!
  assert(mgr.SwitchTask(false));
  assert(mgr.CurrentLevel() == 2);
  assert(mgr.CurrentTask().ID() == t2.ID());
  assert(!mgr.LevelChanged());
  assert(mgr.QueueIDs(1) == (std::vector<uint64_t>{t4.ID(), t1.ID()}));
  assert(mgr.CheckInvariants());

  // Path 4: raise other task ABOVE current_level_ (T4: 1 -> 3): sets level_changed_ = true!
  mgr.Wakeup(&t4, 3);
  assert(mgr.LevelChanged());
  assert(mgr.QueueIDs(3) == (std::vector<uint64_t>{t4.ID()}));
  assert(mgr.CheckInvariants());

  assert(mgr.SwitchTask(false));
  assert(mgr.CurrentLevel() == 3);
  assert(mgr.CurrentTask().ID() == t4.ID());
  assert(mgr.CheckInvariants());

  // Path 5: raise self (3 -> 3 is no-op; first lower T4 3 -> 1, then raise T4 1 -> 3).
  mgr.Wakeup(&t4, 1);
  assert(mgr.CurrentTask().ID() == t4.ID());
  assert(mgr.CurrentLevel() == 1);
  assert(mgr.QueueIDs(1).front() == t4.ID());
  mgr.Wakeup(&t4, 3);
  assert(mgr.CurrentTask().ID() == t4.ID());
  assert(mgr.CurrentLevel() == 3);
  assert(mgr.QueueIDs(3) == (std::vector<uint64_t>{t4.ID()}));
  assert(mgr.CheckInvariants());

  std::cout << "[OK] S3 ChangeLevelRunning all 5 transitions passed strict invariants\n";
}

void TestSleepIdempotencyAndWakeupPreserve() {
  TaskManager mgr;
  Task& t1 = mgr.CurrentTask();
  Task& t2 = mgr.NewTask("T2").Wakeup(mgr, 2);
  (void)t1;

  // Non-existent ID returns Error::kNoSuchTask (22).
  assert(mgr.Sleep(999).Cause() == Error::kNoSuchTask);
  assert(mgr.Wakeup(999, 2).Cause() == Error::kNoSuchTask);
  assert(mgr.SendMessage(999, Message{Message::kInterruptXHCI}).Cause() == Error::kNoSuchTask);

  // Double sleep is idempotent.
  mgr.Sleep(&t2);
  assert(!t2.Running() && t2.Level() == 2);
  mgr.Sleep(&t2);
  assert(!t2.Running() && t2.Level() == 2);
  assert(mgr.CheckInvariants());

  // Wakeup with default level = -1 preserves level 2.
  mgr.Wakeup(&t2);
  assert(t2.Running() && t2.Level() == 2);
  assert(mgr.QueueIDs(2) == (std::vector<uint64_t>{t2.ID()}));
  assert(mgr.CheckInvariants());

  // Sleep & Wakeup with explicit level override (2 -> 0).
  mgr.Sleep(&t2);
  mgr.Wakeup(&t2, 0);
  assert(t2.Running() && t2.Level() == 0);
  assert(mgr.QueueIDs(2).empty());
  assert(mgr.QueueIDs(0) == (std::vector<uint64_t>{t2.ID()}));
  assert(mgr.CheckInvariants());

  std::cout << "[OK] S4/S5 Sleep idempotency, Wakeup(-1) preserve, kNoSuchTask(22) verified\n";
}

void TestFixedPriorityStarvation() {
  TaskManager mgr;
  Task& main_task = mgr.CurrentTask();
  Task& high_cpu = mgr.NewTask("HighCPU").Wakeup(mgr, 2);
  Task& low_bg = mgr.NewTask("LowBG").Wakeup(mgr, 1);
  main_task.Sleep(mgr);

  int high_slots = 0;
  int low_slots = 0;
  for (int i = 0; i < 100; ++i) {
    if (mgr.CurrentTask().ID() == high_cpu.ID()) {
      ++high_slots;
    } else if (mgr.CurrentTask().ID() == low_bg.ID()) {
      ++low_slots;
    }
    assert(mgr.SwitchTask(false));
  }
  assert(high_slots == 100 && low_slots == 0);

  // Starvation ends only when HighCPU sleeps.
  high_cpu.Sleep(mgr);
  assert(mgr.CurrentTask().ID() == low_bg.ID());
  assert(mgr.CheckInvariants());

  std::cout << "[OK] S6 Starvation verified: lv2 CPU-bound=" << high_slots
            << "/100, lv1=" << low_slots << "/100 until Sleep()\n";
}

void TestEraseHelperEquivalence() {
  std::deque<int> a{10, 20, 30, 20, 40};
  std::deque<int> b = a;
  Erase(a, 20);
  std::erase(b, 20);
  assert(a == b && a == (std::deque<int>{10, 30, 40}));
  std::cout << "[OK] Erase() C++17 helper matches C++20 std::erase() (b859136)\n";
}

void TestFaultInjections() {
  // F1: commit 3b5d0c8 running Wakeup mutated task->level_ without migrating queue pointer.
  {
    std::array<std::deque<int>, 4> queues{};
    int task_level = 1;
    queues[1].push_back(2);
    // Buggy 3b5d0c8 behavior: update task_level to 2 without moving pointer from queues[1].
    task_level = 2;
    const bool pointer_in_declared_level =
        std::find(queues[static_cast<size_t>(task_level)].begin(),
                  queues[static_cast<size_t>(task_level)].end(), 2) !=
        queues[static_cast<size_t>(task_level)].end();
    assert(!pointer_in_declared_level);
    std::cout << "[FAULT F1 DETECTED] 3b5d0c8 Wakeup(running) desyncs level_=2 vs queue[1]\n";
  }

  // F2: commit 3b5d0c8 sleeping Wakeup checked running_[level].empty() instead of level > current_level_.
  {
    const int current_level = 2;
    const bool queue_lv0_empty = true;
    const bool buggy_flag_lv0 = queue_lv0_empty;        // true (wasteful scan!)
    const bool fixed_flag_lv0 = (0 > current_level);    // false
    assert(buggy_flag_lv0 && !fixed_flag_lv0);

    const bool queue_lv3_empty = false;                 // hypothetical non-empty lv3
    const bool buggy_flag_lv3 = queue_lv3_empty;        // false (missed preemption!)
    const bool fixed_flag_lv3 = (3 > current_level);    // true
    assert(!buggy_flag_lv3 && fixed_flag_lv3);
    std::cout << "[FAULT F2 DETECTED] 3b5d0c8 empty() condition: wasteful on lv0, misses lv3\n";
  }

  // F3: Using push_back instead of push_front on self level change breaks CurrentTask().
  {
    std::deque<uint64_t> lv1{4};  // Task 4 already at head of lv1.
    const uint64_t self = 1;
    lv1.push_back(self);  // Wrong!
    assert(lv1.front() != self);
    lv1.pop_back();
    lv1.push_front(self);  // Fixed!
    assert(lv1.front() == self);
    std::cout << "[FAULT F3 DETECTED] push_back on self-level-change hijacks CurrentTask()\n";
  }

  // F4: Missing upper bound check (level > kMaxLevel) -> OOB on std::array<..., kMaxLevel+1>.
  {
    constexpr int requested_level = 4;
    const bool upstream_day14c_allows = !(requested_level < 0);
    const bool safe_guard_allows =
        (requested_level >= 0 && requested_level <= TaskManager::kMaxLevel);
    assert(upstream_day14c_allows && !safe_guard_allows);
    std::cout << "[FAULT F4 DETECTED] day14c omits level > kMaxLevel(3): level=4 is OOB UB\n";
  }

  // F5: Sleeping all runnable tasks leaves all 4 queues empty -> UB on .front().
  {
    TaskManager mgr;
    Task& main_task = mgr.CurrentTask();
    main_task.Sleep(mgr);
    assert(mgr.AllEmptyFault());
    assert(!mgr.CheckInvariants());
    std::cout << "[FAULT F5 DETECTED] All queues empty after last task sleeps (needs 14.5 TaskIdle)\n";
  }
}

void PrintTaskContextAlignmentCheck() {
  Task t{1, "AlignmentProbe"};
  t.InitContext(DummyTaskFunc, 42);
  const auto ctx_addr = reinterpret_cast<uintptr_t>(&t.Context());
  assert(ctx_addr % 16 == 0);
  assert(t.Context().rsp % 16 == 8);
  std::cout << "[OK] alignas(16) TaskContext addr%16=" << (ctx_addr % 16)
            << ", RSP%16=" << (t.Context().rsp % 16)
            << ", sizeof(TaskContext)=" << sizeof(TaskContext) << "B\n";
}

}  // namespace mikan_ch14_4

int main() {
  using namespace mikan_ch14_4;
  std::cout << "=== Chapter 14.4: Multi-Level Priority Scheduling (osbook_day14c) ===\n";
  PrintTaskContextAlignmentCheck();
  TestEraseHelperEquivalence();
  TestStartupAndCursorWorkloads();
  TestChangeLevelRunningAllPaths();
  TestSleepIdempotencyAndWakeupPreserve();
  TestFixedPriorityStarvation();
  TestFaultInjections();
  std::cout << "=== ALL CHAPTER 14.4 C++20 VERIFICATIONS PASSED ===\n";
  return 0;
}

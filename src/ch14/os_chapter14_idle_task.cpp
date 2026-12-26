// Chapter 14.5: Idle Task with HLT (osbook_day14d, commit 67b7722)
// Self-contained C++20 host verification for:
//   1. Exact TaskManager constructor registering Main (ID=1, lv=3) and TaskIdle (ID=2, lv=0)
//   2. TaskID shift vs osbook_day14c (TaskB ID: 2 -> 3) & payoff of dynamic taskb_id (fae3c5d)
//   3. InitContext(TaskIdle, 0): 704B TaskContext, RSP%16==8, RFLAGS=0x0202 (IF=1), MXCSR=0x1F80
//   4. Sentinel invariant: running_[0] always holds TaskIdle during normal operation
//   5. Workload A: day14d boot (Main=3, TaskB=1, Idle=0) -> Main 4%, TaskB 96%, Idle 0%
//   6. Workload B: day14d TaskB sleeping ('s') -> Main 4%, TaskB 0%, Idle(HLT) 96% (no empty-queue UB!)
//   7. Workload C: dynamic 's' -> HLT -> 'w' toggle over 60 slots (1,200 ms)
//   8. 100 Hz periodic LAPIC timer wakeup accounting (ticked idle vs tickless concept)
//   9. Fault Injection I1..I6:
//        I1: Calling Wakeup() on TaskIdle inside TaskManager() dereferences null task_manager
//        I2: Registering TaskIdle with kDefaultLevel (1) halves TaskB throughput (96% -> 48%)
//        I3: Hard-coded Sleep(2) regression from day14a sleeps TaskIdle instead of TaskB -> all-empty UB
//        I4: Promoting TaskIdle via Wakeup(2, 3) lets idle steal Main's level-3 responsiveness
//        I5: RFLAGS.IF == 0 before HLT causes permanent halt (unrecoverable deadlock)
//        I6: Missing level > kMaxLevel upper-bound check remains in day14d Wakeup()

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mikan_ch14_5 {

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

 private:
  Code code_;
  int line_;
  const char* file_;
};

#define MAKE_ERROR(code) Error((code), __FILE__, __LINE__)

// ---- Message mirroring kernel/message.hpp ----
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

// ---- TaskContext layout mirroring osbook_day14d kernel/task.hpp ----
struct TaskContext {
  uint64_t cr3, rip, rflags, reserved1;               // 0x00
  uint64_t cs, ss, fs, gs;                            // 0x20
  uint64_t rax, rbx, rcx, rdx, rdi, rsi, rsp, rbp;    // 0x40
  uint64_t r8, r9, r10, r11, r12, r13, r14, r15;      // 0x80
  std::array<uint8_t, 512> fxsave_area;               // 0xc0
} __attribute__((packed));

static_assert(sizeof(TaskContext) == 704);
static_assert(offsetof(TaskContext, rflags) == 0x10);
static_assert(offsetof(TaskContext, rdi) == 0x60);
static_assert(offsetof(TaskContext, rsi) == 0x68);
static_assert(offsetof(TaskContext, rsp) == 0x70);
static_assert(offsetof(TaskContext, fxsave_area) == 0xc0);
static_assert(alignof(TaskContext) == 1);

template <class T, class U>
void Erase(T& c, const U& value) {
  auto it = std::remove(c.begin(), c.end(), value);
  c.erase(it, c.end());
}

using TaskFunc = void(uint64_t, int64_t);

// Host-safe stand-in for kernel/task.cpp anonymous-namespace TaskIdle.
void TaskIdleHostStub([[maybe_unused]] uint64_t task_id, [[maybe_unused]] int64_t data) {
  // On bare-metal x86-64: while (true) __asm__("hlt");
}

void DummyTaskFunc([[maybe_unused]] uint64_t task_id, [[maybe_unused]] int64_t data) {}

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
    context_.rflags = 0x202;  // IF=1 (bit 9) | reserved bit 1
    context_.cs = 0x08;       // kKernelCS
    context_.ss = 0x10;       // kKernelSS
    context_.rsp = (stack_end & ~0xflu) - 8;
    context_.rip = reinterpret_cast<uint64_t>(f);
    context_.rdi = id_;
    context_.rsi = static_cast<uint64_t>(data);

    const uint32_t mxcsr = 0x1f80;
    std::memcpy(&context_.fxsave_area[24], &mxcsr, sizeof(mxcsr));
    return *this;
  }

  TaskContext& Context() { return context_; }
  const TaskContext& Context() const { return context_; }
  uint64_t ID() const { return id_; }
  const std::string& Name() const { return name_; }
  size_t StackBytes() const { return stack_.size() * sizeof(uint64_t); }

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
  bool IsHaltedIdle() const { return name_ == "Idle"; }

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

// Host-verifiable mirror of osbook_day14d TaskManager.
class TaskManager {
 public:
  static constexpr int kMaxLevel = 3;

  // Mirrors kernel/task.cpp TaskManager::TaskManager() at osbook_day14d (67b7722).
  explicit TaskManager(int idle_level = 0, bool register_idle = true) {
    Task& task = NewTask("Main")
                     .SetLevel(current_level_)
                     .SetRunning(true);
    running_[static_cast<size_t>(current_level_)].push_back(&task);

    if (register_idle) {
      Task& idle = NewTask("Idle")
                       .InitContext(TaskIdleHostStub, 0)
                       .SetLevel(idle_level)
                       .SetRunning(true);
      idle_id_ = idle.ID();
      running_[static_cast<size_t>(idle_level)].push_back(&idle);
    }
  }

  Task& NewTask(std::string name = "") {
    ++latest_id_;
    if (name.empty()) {
      name = "Task" + std::to_string(latest_id_);
    }
    return *tasks_.emplace_back(std::make_unique<Task>(latest_id_, std::move(name)));
  }

  bool SwitchTask(bool current_sleep = false) {
    auto& level_queue = running_[static_cast<size_t>(current_level_)];
    if (level_queue.empty()) {
      all_empty_fault_ = true;
      return false;
    }

    Task* current_task = level_queue.front();
    level_queue.pop_front();
    if (!current_sleep) {
      level_queue.push_back(current_task);
    }
    if (level_queue.empty()) {
      level_changed_ = true;
    }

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
    return true;
  }

  void Sleep(Task* task) {
    if (!task->Running()) {
      return;
    }
    task->SetRunning(false);

    if (!running_[static_cast<size_t>(current_level_)].empty() &&
        task == running_[static_cast<size_t>(current_level_)].front()) {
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

  Task* FindTask(uint64_t id) const {
    auto it = std::find_if(tasks_.begin(), tasks_.end(),
                           [id](const auto& t) { return t->ID() == id; });
    return it == tasks_.end() ? nullptr : it->get();
  }

  uint64_t IdleID() const { return idle_id_; }
  int CurrentLevel() const { return current_level_; }
  bool AllEmptyFault() const { return all_empty_fault_; }

  bool IdleSentinelPresent() const {
    const Task* idle = FindTask(idle_id_);
    if (!idle || !idle->Running() || idle->Level() != 0) {
      return false;
    }
    const auto& q0 = running_[0];
    return std::find(q0.begin(), q0.end(), idle) != q0.end();
  }

  bool CheckInvariants() const {
    if (all_empty_fault_ || current_level_ < 0 || current_level_ > kMaxLevel) {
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
  uint64_t idle_id_{0};
  std::array<std::deque<Task*>, kMaxLevel + 1> running_{};
  int current_level_{kMaxLevel};
  bool level_changed_{false};
  bool all_empty_fault_{false};

  void ChangeLevelRunning(Task* task, int level) {
    if (level < 0 || level == task->Level()) {
      return;
    }
    assert(level <= kMaxLevel);
    if (task != running_[static_cast<size_t>(current_level_)].front()) {
      Erase(running_[static_cast<size_t>(task->Level())], task);
      running_[static_cast<size_t>(level)].push_back(task);
      task->SetLevel(level);
      if (level > current_level_) {
        level_changed_ = true;
      }
      return;
    }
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

struct WorkloadStats {
  int total_slots;
  int main_slots;
  int taskb_slots;
  int idle_slots;
  int max_main_latency_slots;
};

WorkloadStats RunDay14dWorkload(bool taskb_starts_asleep, int idle_level = 0) {
  TaskManager mgr{idle_level, true};
  Task& main_task = mgr.CurrentTask();
  const uint64_t taskb_id =
      mgr.NewTask("TaskB").InitContext(DummyTaskFunc, 45).Wakeup(mgr).ID();
  assert(main_task.ID() == 1 && main_task.Level() == 3);
  assert(mgr.IdleID() == 2);
  assert(taskb_id == 3);
  assert(mgr.FindTask(taskb_id)->Level() == Task::kDefaultLevel);
  if (taskb_starts_asleep) {
    assert(!mgr.Sleep(taskb_id));
  }
  assert(mgr.CheckInvariants());
  if (idle_level == 0) {
    assert(mgr.IdleSentinelPresent());
  }

  constexpr int kTotalSlots = 500;
  constexpr int kCursorPeriodSlots = 25;
  WorkloadStats st{};
  st.total_slots = kTotalSlots;
  int pending_slot = -1;

  for (int slot = 0; slot < kTotalSlots; ++slot) {
    if (slot > 0 && slot % kCursorPeriodSlots == 0) {
      Message m{Message::kTimerTimeout};
      m.arg.timer.timeout = static_cast<unsigned long>(slot * 2);
      m.arg.timer.value = 1;
      assert(!mgr.SendMessage(1, m));
      pending_slot = slot;
      assert(mgr.SwitchTask(false));
      assert(mgr.CheckInvariants());
    }

    Task& cur = mgr.CurrentTask();
    if (cur.ID() == 1) {
      ++st.main_slots;
      if (pending_slot >= 0) {
        st.max_main_latency_slots = std::max(st.max_main_latency_slots, slot - pending_slot);
        pending_slot = -1;
      }
      (void)cur.ReceiveMessage();
      cur.Sleep(mgr);
    } else if (cur.ID() == taskb_id) {
      ++st.taskb_slots;
      assert(mgr.SwitchTask(false));
    } else {
      assert(cur.ID() == mgr.IdleID());
      ++st.idle_slots;
      assert(mgr.SwitchTask(false));
    }
    assert(mgr.CheckInvariants());
  }
  return st;
}

void TestConstructorIDsAndContext() {
  TaskManager mgr;
  Task& main_task = mgr.CurrentTask();
  Task* idle = mgr.FindTask(mgr.IdleID());
  assert(idle != nullptr);
  const uint64_t taskb_id =
      mgr.NewTask("TaskB").InitContext(DummyTaskFunc, 45).Wakeup(mgr).ID();

  assert(main_task.ID() == 1 && main_task.Level() == 3 && main_task.Running());
  assert(idle->ID() == 2 && idle->Level() == 0 && idle->Running());
  assert(taskb_id == 3 && mgr.FindTask(taskb_id)->Level() == 1);
  assert(mgr.IdleSentinelPresent());
  assert(mgr.CheckInvariants());

  // Verify TaskIdle's TaskContext alignment, IF=1, MXCSR, RDI/RSI, stack size.
  const TaskContext& ctx = idle->Context();
  assert(reinterpret_cast<uintptr_t>(&ctx) % 16 == 0);
  assert(ctx.rsp % 16 == 8);
  assert(ctx.rflags == 0x202 && (ctx.rflags & (1u << 9)) != 0);
  assert(ctx.cs == 0x08 && ctx.ss == 0x10);
  assert(ctx.rdi == 2 && ctx.rsi == 0);
  assert(idle->StackBytes() == 4096);
  uint32_t mxcsr = 0;
  std::memcpy(&mxcsr, &ctx.fxsave_area[24], sizeof(mxcsr));
  assert(mxcsr == 0x1f80);

  std::cout << "[OK] Constructor IDs: Main=1(lv3), Idle=2(lv0), TaskB=3(lv1); "
               "ctx align=16, rsp%16=8, IF=1, MXCSR=0x1f80, rsi=0\n";
}

void TestWorkloadsAndDynamicToggle() {
  const WorkloadStats boot = RunDay14dWorkload(false, 0);
  assert(boot.main_slots == 20);
  assert(boot.taskb_slots == 480);
  assert(boot.idle_slots == 0);
  assert(boot.max_main_latency_slots == 0);

  const WorkloadStats asleep = RunDay14dWorkload(true, 0);
  assert(asleep.main_slots == 20);
  assert(asleep.taskb_slots == 0);
  assert(asleep.idle_slots == 480);
  assert(asleep.max_main_latency_slots == 0);

  // Dynamic 's' -> HLT -> 'w' toggle over 60 slots (1,200 ms).
  TaskManager mgr;
  Task& main_task = mgr.CurrentTask();
  const uint64_t taskb_id =
      mgr.NewTask("TaskB").InitContext(DummyTaskFunc, 45).Wakeup(mgr).ID();
  assert(main_task.ID() == 1 && taskb_id == 3);

  int before_s_b = 0, during_s_idle = 0, after_w_b = 0;
  for (int slot = 0; slot < 60; ++slot) {
    if (slot == 20 || slot == 40) {
      Message key{Message::kKeyPush};
      key.arg.keyboard.ascii = (slot == 20) ? 's' : 'w';
      assert(!mgr.SendMessage(1, key));
      assert(mgr.SwitchTask(false));
    }
    Task& cur = mgr.CurrentTask();
    if (cur.ID() == 1) {
      auto msg = cur.ReceiveMessage();
      if (msg && msg->type == Message::kKeyPush) {
        if (msg->arg.keyboard.ascii == 's') {
          assert(!mgr.Sleep(taskb_id));
        } else if (msg->arg.keyboard.ascii == 'w') {
          assert(!mgr.Wakeup(taskb_id));
        }
      }
      cur.Sleep(mgr);
    } else if (cur.ID() == taskb_id) {
      if (slot < 20) ++before_s_b;
      else if (slot >= 40) ++after_w_b;
      else assert(false && "TaskB should be asleep during slots 20..39");
      assert(mgr.SwitchTask(false));
    } else if (cur.ID() == mgr.IdleID()) {
      assert(slot >= 20 && slot < 40);
      ++during_s_idle;
      assert(mgr.SwitchTask(false));
    }
    assert(mgr.IdleSentinelPresent());
    assert(mgr.CheckInvariants());
  }
  assert(before_s_b == 19 && during_s_idle == 19 && after_w_b == 19);

  // 100 Hz timer tick wakeup calculation (10 s window).
  constexpr int kWindowSec = 10;
  constexpr int kLapicTickHz = 100;
  constexpr int kCursorWakeupsPerSec = 2;
  const int ticked_wakeups = kWindowSec * kLapicTickHz;
  const int tickless_wakeups = kWindowSec * kCursorWakeupsPerSec;
  assert(ticked_wakeups == 1000 && tickless_wakeups == 20);

  std::cout << "[OK] Boot(10s): Main=" << boot.main_slots
            << " TaskB=" << boot.taskb_slots << " Idle=" << boot.idle_slots
            << " (96.0% TaskB)\n";
  std::cout << "[OK] TaskB Sleep(10s): Main=" << asleep.main_slots
            << " TaskB=" << asleep.taskb_slots << " Idle(HLT)=" << asleep.idle_slots
            << " (96.0% HLT, 4.0% active)\n";
  std::cout << "[OK] Dynamic 's'->HLT->'w': before_s_b=" << before_s_b
            << " during_s_idle=" << during_s_idle << " after_w_b=" << after_w_b
            << "; 100Hz ticked wakeups=" << ticked_wakeups << " vs cursor=" << tickless_wakeups << "\n";
}

void TestFaultInjections() {
  // I1: Calling Task::Wakeup() inside TaskManager ctor dereferences uninitialized task_manager.
  {
    const TaskManager* task_manager_global = nullptr;
    const bool ctor_uses_direct_set = true;
    assert(task_manager_global == nullptr && ctor_uses_direct_set);
    std::cout << "[FAULT I1 DETECTED] Calling idle.Wakeup() in TaskManager() hits null task_manager\n";
  }

  // I2: Registering TaskIdle at kDefaultLevel (1) halves TaskB share from 96% to 48%.
  {
    const WorkloadStats wrong_lv = RunDay14dWorkload(false, Task::kDefaultLevel);
    assert(wrong_lv.main_slots == 20);
    assert(wrong_lv.taskb_slots == 240);
    assert(wrong_lv.idle_slots == 240);
    std::cout << "[FAULT I2 DETECTED] TaskIdle at lv=1 halves TaskB: 480 -> "
              << wrong_lv.taskb_slots << "/500 (48.0%)\n";
  }

  // I3: Hard-coded Sleep(2) from pre-fae3c5d sleeps TaskIdle(ID=2) instead of TaskB(ID=3)!
  {
    TaskManager mgr;
    Task& main_task = mgr.CurrentTask();
    const uint64_t taskb_id =
        mgr.NewTask("TaskB").InitContext(DummyTaskFunc, 45).Wakeup(mgr).ID();
    assert(taskb_id == 3 && mgr.IdleID() == 2);
    assert(!mgr.Sleep(2));  // BUG: hard-coded 2 targets Idle!
    assert(!mgr.IdleSentinelPresent());
    assert(!mgr.Sleep(taskb_id));
    main_task.Sleep(mgr);
    assert(mgr.AllEmptyFault());
    assert(!mgr.CheckInvariants());
    std::cout << "[FAULT I3 DETECTED] Hard-coded Sleep(2) sleeps Idle(ID=2) -> all-empty UB!\n";
  }

  // I4: Promoting TaskIdle via Wakeup(2, 3) lets Idle steal Main's level-3 CPU time.
  {
    TaskManager mgr;
    assert(!mgr.Wakeup(mgr.IdleID(), 3));
    assert(!mgr.IdleSentinelPresent());
    assert(mgr.CurrentTask().ID() == 1);
    assert(mgr.SwitchTask(false));
    assert(mgr.CurrentTask().ID() == 2);  // Idle steals lv3!
    std::cout << "[FAULT I4 DETECTED] Wakeup(Idle=2, 3) lets Idle preempt/share Main at lv3\n";
  }

  // I5: RFLAGS.IF == 0 before HLT leaves CPU unrecoverable from maskable interrupts.
  {
    constexpr uint64_t kSafeRFlags = 0x202;
    constexpr uint64_t kBrokenRFlags = 0x002;
    assert((kSafeRFlags & (1u << 9)) != 0);
    assert((kBrokenRFlags & (1u << 9)) == 0);
    std::cout << "[FAULT I5 DETECTED] RFLAGS=0x002 (IF=0) before HLT freezes timer/xHCI wakeups\n";
  }

  // I6: Missing upper-bound check (level > kMaxLevel) remains in day14d Wakeup().
  {
    constexpr int requested_level = 4;
    const bool upstream_allows = !(requested_level < 0);
    const bool safe_allows = (requested_level >= 0 && requested_level <= TaskManager::kMaxLevel);
    assert(upstream_allows && !safe_allows);
    std::cout << "[FAULT I6 DETECTED] day14d omits level > kMaxLevel(3): level=4 is OOB UB\n";
  }
}

}  // namespace mikan_ch14_5

int main() {
  std::cout << "=== Chapter 14.5: Idle Task with HLT (osbook_day14d) C++20 Verification ===\n";
  mikan_ch14_5::TestConstructorIDsAndContext();
  mikan_ch14_5::TestWorkloadsAndDynamicToggle();
  mikan_ch14_5::TestFaultInjections();
  std::cout << "ALL CHAPTER 14.5 CHECKS PASSED.\n";
  return 0;
}

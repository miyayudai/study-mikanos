// Chapter 14.2: Per-Task Event Queue and Automatic Wakeup (osbook_day14b)
// Self-contained C++20 host verification for:
//   1. Message (24B, alignas(8)) & TaskContext (704B, alignas(16)) ABI invariants
//   2. Error::Code::kNoSuchTask (22) & kLastOfCode (23) synchronization
//   3. Task::msgs_ (empty std::deque<Message>{}) replacing global new std::deque<Message>(32)
//   4. Task::SendMessage(msg) (push_back + Wakeup) & Task::ReceiveMessage() (std::optional<Message>)
//   5. TaskManager::SendMessage(id, msg) (Error::kNoSuchTask) & TaskManager::CurrentTask()
//   6. Unified 3 event producers: IntHandlerXHCI, HIDKeyboardDriver observer, TimerManager::Tick
//   7. Event-driven sleep loop: ReceiveMessage() -> Sleep() -> sti -> continue (no hlt needed)
//   8. Fault Injection (F1-F6):
//        F1: xHCI IRQ before InitializeTask() (task_manager == nullptr) vs f43c13b reorder
//        F2: Lost Wakeup when ReceiveMessage() and Sleep() are not protected by cli
//        F3: day14a std::deque<Message>(32) fill-constructor phantom messages vs msgs_{}
//        F4: SendMessage(999, msg) -> Error::kNoSuchTask
//        F5: Burst SendMessage while sleeping -> FIFO preserved & running_ idempotent (count == 1)
//        F6: CurrentTask() empty running_ guard & InitializeTask() trailing sti (69c48c9)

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
#include <queue>
#include <string>
#include <vector>

namespace mikan_ch14_2 {

// ---- Error class mirroring osbook_day14b kernel/error.hpp ----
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

// ---- Message mirroring osbook_day14b kernel/message.hpp ----
struct Message {
  enum Type {
    kInterruptXHCI,
    kTimerTimeout,
    kKeyPush,
  } type;

  union {
    struct {
      uint64_t timeout;  // LP64 unsigned long (8B on MikanOS x86-64 System V ABI)
      int value;
    } timer;

    struct {
      uint8_t modifier;
      uint8_t keycode;
      char ascii;
    } keyboard;
  } arg;
};

static_assert(sizeof(Message) == 24);
static_assert(alignof(Message) == 8);
static_assert(offsetof(Message, type) == 0);
static_assert(offsetof(Message, arg) == 8);

// ---- Constants matching osbook_day14b ----
constexpr int kTimerFreq = 100;
constexpr int kTaskTimerPeriod = static_cast<int>(kTimerFreq * 0.02);  // 2 ticks = 20 ms
constexpr int kTaskTimerValue = std::numeric_limits<int>::min();
constexpr int kTextboxCursorTimer = 1;
constexpr int kTimer05Sec = static_cast<int>(kTimerFreq * 0.5);  // 50 ticks = 500 ms
constexpr uint64_t kInitialRflags = 0x202;
constexpr uint32_t kInitialMxcsr = 0x1f80;
constexpr uint16_t kKernelCS = 1u << 3;
constexpr uint16_t kKernelSS = 2u << 3;

// ---- TaskContext (704 bytes, 16-byte aligned) ----
struct TaskContext {
  uint64_t cr3, rip, rflags, reserved1;            // 0x00
  uint64_t cs, ss, fs, gs;                         // 0x20
  uint64_t rax, rbx, rcx, rdx, rdi, rsi, rsp, rbp; // 0x40
  uint64_t r8, r9, r10, r11, r12, r13, r14, r15;   // 0x80
  std::array<uint8_t, 512> fxsave_area;            // 0xC0
} __attribute__((packed));

static_assert(sizeof(TaskContext) == 704);
static_assert(offsetof(TaskContext, fxsave_area) == 0xC0);

class TaskManager;

// ---- Task mirroring osbook_day14b kernel/task.hpp/cpp ----
class Task {
 public:
  static constexpr int kDefaultStackBytes = 4096;

  explicit Task(uint64_t id, TaskManager* mgr) : id_{id}, manager_{mgr}, msgs_{} {}

  Task& InitContext(const char* name, int64_t data) {
    const size_t stack_size = kDefaultStackBytes / sizeof(stack_[0]);
    stack_.resize(stack_size);
    const uint64_t stack_end = reinterpret_cast<uint64_t>(&stack_[0]) + kDefaultStackBytes;

    std::memset(&context_, 0, sizeof(context_));
    context_.cr3 = 0x0010'0000ULL;
    context_.rflags = kInitialRflags;
    context_.cs = kKernelCS;
    context_.ss = kKernelSS;
    context_.rsp = (stack_end & ~0xflu) - 8;
    context_.rip = 0x0010'4000ULL + id_ * 0x100ULL;
    context_.rdi = id_;
    context_.rsi = static_cast<uint64_t>(data);

    std::memcpy(&context_.fxsave_area[24], &kInitialMxcsr, sizeof(kInitialMxcsr));
    name_ = name;
    return *this;
  }

  TaskContext& Context() { return context_; }
  uint64_t ID() const { return id_; }
  const std::string& Name() const { return name_; }
  size_t QueueSize() const { return msgs_.size(); }

  Task& Sleep();
  Task& Wakeup();

  void SendMessage(const Message& msg) {
    msgs_.push_back(msg);
    Wakeup();
  }

  std::optional<Message> ReceiveMessage() {
    if (msgs_.empty()) {
      return std::nullopt;
    }
    auto m = msgs_.front();
    msgs_.pop_front();
    return m;
  }

  void SetName(const char* name) { name_ = name; }

 private:
  uint64_t id_;
  TaskManager* manager_;
  std::string name_{"Main"};
  std::vector<uint64_t> stack_;
  alignas(16) TaskContext context_{};
  std::deque<Message> msgs_;
};

static_assert(alignof(Task) >= 16);

// ---- TaskManager mirroring osbook_day14b kernel/task.hpp/cpp ----
class TaskManager {
 public:
  TaskManager() {
    Task& main_task = NewTask();
    main_task.SetName("Main");
    running_.push_back(&main_task);
  }

  Task& NewTask() {
    ++latest_id_;
    return *tasks_.emplace_back(std::make_unique<Task>(latest_id_, this));
  }

  void SwitchTask(bool current_sleep = false) {
    if (running_.empty()) {
      ++empty_queue_faults_;
      return;
    }
    Task* current_task = running_.front();
    running_.pop_front();
    if (!current_sleep) {
      running_.push_back(current_task);
    }
    if (running_.empty()) {
      ++empty_queue_faults_;
      return;
    }
    Task* next_task = running_.front();
    last_switch_ = {current_task->ID(), next_task->ID()};
    ++switch_count_;
  }

  void Sleep(Task* task) {
    auto it = std::find(running_.begin(), running_.end(), task);
    if (it == running_.begin()) {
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

  Error SendMessage(uint64_t id, const Message& msg) {
    auto it = std::find_if(tasks_.begin(), tasks_.end(),
                           [id](const auto& t) { return t->ID() == id; });
    if (it == tasks_.end()) {
      return MAKE_ERROR(Error::kNoSuchTask);
    }
    (*it)->SendMessage(msg);
    return MAKE_ERROR(Error::kSuccess);
  }

  Task& CurrentTask() {
    assert(!running_.empty() && "CurrentTask() requires non-empty running_ queue");
    return *running_.front();
  }

  bool IsRunning(uint64_t id) const {
    return std::any_of(running_.begin(), running_.end(),
                       [id](const Task* t) { return t->ID() == id; });
  }

  size_t CountInRunning(uint64_t id) const {
    return static_cast<size_t>(std::count_if(running_.begin(), running_.end(),
                                             [id](const Task* t) { return t->ID() == id; }));
  }

  std::vector<uint64_t> RunningIDs() const {
    std::vector<uint64_t> ids;
    ids.reserve(running_.size());
    for (const Task* t : running_) {
      ids.push_back(t->ID());
    }
    return ids;
  }

  uint64_t SwitchCount() const { return switch_count_; }
  uint64_t EmptyQueueFaults() const { return empty_queue_faults_; }
  std::pair<uint64_t, uint64_t> LastSwitch() const { return last_switch_; }

 private:
  std::vector<std::unique_ptr<Task>> tasks_{};
  uint64_t latest_id_{0};
  std::deque<Task*> running_{};
  uint64_t switch_count_{0};
  uint64_t empty_queue_faults_{0};
  std::pair<uint64_t, uint64_t> last_switch_{0, 0};
};

Task& Task::Sleep() {
  manager_->Sleep(this);
  return *this;
}

Task& Task::Wakeup() {
  manager_->Wakeup(this);
  return *this;
}

// ---- Timer / TimerManager mirroring osbook_day14b kernel/timer.hpp/cpp ----
class Timer {
 public:
  Timer(uint64_t timeout, int value) : timeout_{timeout}, value_{value} {}
  uint64_t Timeout() const { return timeout_; }
  int Value() const { return value_; }

 private:
  uint64_t timeout_;
  int value_;
};

inline bool operator<(const Timer& lhs, const Timer& rhs) {
  return lhs.Timeout() > rhs.Timeout();
}

class TimerManager {
 public:
  explicit TimerManager(TaskManager*& mgr_slot) : mgr_slot_{mgr_slot} {
    timers_.push(Timer{std::numeric_limits<uint64_t>::max(), -1});
  }

  void AddTimer(const Timer& timer) { timers_.push(timer); }

  bool Tick() {
    tick_ = tick_ + 1;  // avoid C++20 deprecated ++ on volatile
    bool task_timer_timeout = false;
    while (true) {
      const auto& t = timers_.top();
      if (t.Timeout() > tick_) {
        break;
      }
      if (t.Value() == kTaskTimerValue) {
        task_timer_timeout = true;
        timers_.pop();
        timers_.push(Timer{tick_ + kTaskTimerPeriod, kTaskTimerValue});
        continue;
      }

      Message m{Message::kTimerTimeout, {}};
      m.arg.timer.timeout = t.Timeout();
      m.arg.timer.value = t.Value();
      if (mgr_slot_ != nullptr) {
        mgr_slot_->SendMessage(1, m);
      }
      timers_.pop();
    }
    return task_timer_timeout;
  }

  uint64_t CurrentTick() const { return tick_; }

 private:
  volatile uint64_t tick_{0};
  std::priority_queue<Timer> timers_{};
  TaskManager*& mgr_slot_;
};

// ---- Keyboard keycode map subset mirroring osbook_day14b kernel/keyboard.cpp ----
constexpr uint8_t kLShiftBitMask = 0b00000010u;
constexpr uint8_t kRShiftBitMask = 0b00100000u;

char TranslateKey(uint8_t modifier, uint8_t keycode) {
  const bool shift = (modifier & (kLShiftBitMask | kRShiftBitMask)) != 0;
  switch (keycode) {
    case 0x04: return shift ? 'A' : 'a';
    case 0x16: return shift ? 'S' : 's';
    case 0x1a: return shift ? 'W' : 'w';
    default: return 0;
  }
}

// ---- Simulated host kernel state mirroring boot & event flow ----
struct HostKernel {
  bool if_enabled{false};
  bool task_initialized{false};
  int null_task_mgr_faults{0};
  TaskManager* task_manager_ptr{nullptr};
  std::unique_ptr<TaskManager> task_manager_owned{};
  std::unique_ptr<TimerManager> timer_manager{};

  HostKernel() {
    timer_manager = std::make_unique<TimerManager>(task_manager_ptr);
  }

  void InitializeTask() {
    task_manager_owned = std::make_unique<TaskManager>();
    task_manager_ptr = task_manager_owned.get();
    // cli
    if_enabled = false;
    timer_manager->AddTimer(Timer{timer_manager->CurrentTick() + kTaskTimerPeriod, kTaskTimerValue});
    // sti (explains why commit 69c48c9 dropped redundant sti in main.cpp)
    if_enabled = true;
    task_initialized = true;
  }

  Error IntHandlerXHCI() {
    if (task_manager_ptr == nullptr) {
      ++null_task_mgr_faults;
      return MAKE_ERROR(Error::kNoSuchTask);
    }
    Message m{Message::kInterruptXHCI, {}};
    return task_manager_ptr->SendMessage(1, m);
  }

  Error KeyboardObserver(uint8_t modifier, uint8_t keycode) {
    if (task_manager_ptr == nullptr) {
      ++null_task_mgr_faults;
      return MAKE_ERROR(Error::kNoSuchTask);
    }
    Message m{Message::kKeyPush, {}};
    m.arg.keyboard.modifier = modifier;
    m.arg.keyboard.keycode = keycode;
    m.arg.keyboard.ascii = TranslateKey(modifier, keycode);
    return task_manager_ptr->SendMessage(1, m);
  }
};

// ---- Test helpers ----
void TestMessageAndTaskLayout() {
  TaskManager tm;
  Task& main_task = tm.CurrentTask();
  assert(main_task.ID() == 1);
  assert(main_task.ID() == 1);
  assert(main_task.QueueSize() == 0);
  assert(!main_task.ReceiveMessage().has_value());

  // Contrast with day14a fill-constructor trap: std::deque<Message>(32)
  std::deque<Message> buggy_main_queue(32);
  assert(buggy_main_queue.size() == 32);
  assert(buggy_main_queue.front().type == Message::kInterruptXHCI);
  assert(buggy_main_queue.back().type == Message::kInterruptXHCI);
  std::cout << "[PASS] TestMessageAndTaskLayout: Message=24B, TaskContext=704B, "
            << "msgs_{}=0 vs buggy deque(32)=" << buggy_main_queue.size() << "\n";
}

void TestSendReceiveAndWakeupIdempotency() {
  TaskManager tm;
  Task& main_task = tm.CurrentTask();
  assert(main_task.ID() == 1);
  const uint64_t taskb_id = tm.NewTask().InitContext("TaskB", 45).Wakeup().ID();
  const uint64_t idle1_id = tm.NewTask().InitContext("TaskIdle1", 0xdeadbeef).Wakeup().ID();
  const uint64_t idle2_id = tm.NewTask().InitContext("TaskIdle2", 0xcafebabe).Wakeup().ID();
  assert(tm.RunningIDs() == (std::vector<uint64_t>{1, taskb_id, idle1_id, idle2_id}));

  // Unknown task ID returns Error::kNoSuchTask
  Message dummy{Message::kInterruptXHCI, {}};
  const Error err = tm.SendMessage(999, dummy);
  assert(bool(err));
  assert(err.Cause() == Error::kNoSuchTask);
  assert(std::string(err.Name()) == "kNoSuchTask");

  // Main task finds no message -> Sleep() removes Main from running_ and switches to TaskB
  assert(!main_task.ReceiveMessage().has_value());
  main_task.Sleep();
  assert(!tm.IsRunning(1));
  assert(tm.RunningIDs() == (std::vector<uint64_t>{taskb_id, idle1_id, idle2_id}));
  assert(tm.LastSwitch().first == 1 && tm.LastSwitch().second == taskb_id);

  // Burst of 3 messages while Main is sleeping: FIFO preserved, running_ contains Main ONCE
  Message m1{Message::kInterruptXHCI, {}};
  Message m2{Message::kKeyPush, {}};
  m2.arg.keyboard.modifier = 0;
  m2.arg.keyboard.keycode = 0x16;
  m2.arg.keyboard.ascii = 's';
  Message m3{Message::kTimerTimeout, {}};
  m3.arg.timer.timeout = 50;
  m3.arg.timer.value = kTextboxCursorTimer;

  assert(!bool(tm.SendMessage(1, m1)));
  assert(!bool(tm.SendMessage(1, m2)));
  assert(!bool(tm.SendMessage(1, m3)));

  assert(main_task.QueueSize() == 3);
  assert(tm.CountInRunning(1) == 1);
  assert(tm.RunningIDs() == (std::vector<uint64_t>{taskb_id, idle1_id, idle2_id, 1}));

  auto r1 = main_task.ReceiveMessage();
  auto r2 = main_task.ReceiveMessage();
  auto r3 = main_task.ReceiveMessage();
  auto r4 = main_task.ReceiveMessage();
  assert(r1 && r1->type == Message::kInterruptXHCI);
  assert(r2 && r2->type == Message::kKeyPush && r2->arg.keyboard.ascii == 's');
  assert(r3 && r3->type == Message::kTimerTimeout && r3->arg.timer.timeout == 50 &&
         r3->arg.timer.value == kTextboxCursorTimer);
  assert(!r4.has_value());

  std::cout << "[PASS] TestSendReceiveAndWakeupIdempotency: FIFO=3/3, "
            << "running_ count(Main)=1, kNoSuchTask verified\n";
}

void TestUnifiedEventProducersAndInitOrder() {
  // F1: pre-f43c13b order (xHCI IRQ before InitializeTask) -> null task_manager fault
  HostKernel buggy_boot;
  const Error pre_err = buggy_boot.IntHandlerXHCI();
  assert(bool(pre_err));
  assert(buggy_boot.null_task_mgr_faults == 1);
  assert(!buggy_boot.if_enabled);

  // Fixed f43c13b -> 9a850e6 -> 69c48c9 boot sequence
  HostKernel kernel;
  kernel.timer_manager->AddTimer(Timer{kTimer05Sec, kTextboxCursorTimer});
  kernel.InitializeTask();
  assert(kernel.task_initialized);
  assert(kernel.if_enabled);  // trailing sti inside InitializeTask() (commit 69c48c9)

  Task& main_task = kernel.task_manager_ptr->CurrentTask();
  const uint64_t taskb_id =
      kernel.task_manager_ptr->NewTask().InitContext("TaskB", 45).Wakeup().ID();
  kernel.task_manager_ptr->NewTask().InitContext("TaskIdle1", 0xdeadbeef).Wakeup();
  kernel.task_manager_ptr->NewTask().InitContext("TaskIdle2", 0xcafebabe).Wakeup();

  // Now xHCI / Keyboard / Mouse initialize safely with task_manager != nullptr
  assert(!bool(kernel.IntHandlerXHCI()));
  assert(!bool(kernel.KeyboardObserver(kLShiftBitMask, 0x16)));  // Shift+'s' -> 'S'
  assert(kernel.null_task_mgr_faults == 0);

  auto ev1 = main_task.ReceiveMessage();
  auto ev2 = main_task.ReceiveMessage();
  assert(ev1 && ev1->type == Message::kInterruptXHCI);
  assert(ev2 && ev2->type == Message::kKeyPush && ev2->arg.keyboard.ascii == 'S');

  // Main goes to sleep until tick 50 fires kTextboxCursorTimer
  assert(!main_task.ReceiveMessage().has_value());
  main_task.Sleep();
  assert(!kernel.task_manager_ptr->IsRunning(1));

  int task_timer_switches = 0;
  for (int t = 1; t <= 49; ++t) {
    if (kernel.timer_manager->Tick()) {
      ++task_timer_switches;
    }
    assert(!kernel.task_manager_ptr->IsRunning(1));
  }
  assert(task_timer_switches == 24);  // ticks 2,4,...,48

  // Tick 50 fires both kTaskTimerValue and kTextboxCursorTimer -> auto-wakeup Main!
  const bool sw50 = kernel.timer_manager->Tick();
  assert(sw50);
  assert(kernel.task_manager_ptr->IsRunning(1));
  assert(main_task.QueueSize() == 1);
  auto ev50 = main_task.ReceiveMessage();
  assert(ev50 && ev50->type == Message::kTimerTimeout &&
         ev50->arg.timer.timeout == 50 && ev50->arg.timer.value == kTextboxCursorTimer);

  // Key 's' sleeps TaskB, key 'w' wakes TaskB (still uses TaskB dynamic ID)
  assert(!bool(kernel.KeyboardObserver(0, 0x16)));
  auto ks = main_task.ReceiveMessage();
  assert(ks && ks->arg.keyboard.ascii == 's');
  assert(!bool(kernel.task_manager_ptr->Sleep(taskb_id)));
  assert(!kernel.task_manager_ptr->IsRunning(taskb_id));

  assert(!bool(kernel.KeyboardObserver(0, 0x1a)));
  auto kw = main_task.ReceiveMessage();
  assert(kw && kw->arg.keyboard.ascii == 'w');
  assert(!bool(kernel.task_manager_ptr->Wakeup(taskb_id)));
  assert(kernel.task_manager_ptr->IsRunning(taskb_id));

  std::cout << "[PASS] TestUnifiedEventProducersAndInitOrder: F1 trapped, IF=1 after InitializeTask, "
            << "ticks 1..49 slept, tick 50 auto-woke Main\n";
}

void TestLostWakeupFaultVsCliProtection() {
  // F2: Buggy path WITHOUT cli between ReceiveMessage() and Sleep()
  TaskManager tm_buggy;
  Task& main_buggy = tm_buggy.CurrentTask();
  tm_buggy.NewTask().InitContext("TaskB", 45).Wakeup();
  tm_buggy.NewTask().InitContext("TaskIdle1", 0xdeadbeef).Wakeup();

  // Step 1: ReceiveMessage() returns nullopt
  const auto m_buggy = main_buggy.ReceiveMessage();
  assert(!m_buggy.has_value());
  // Step 2: Async interrupt arrives RIGHT HERE (IF=1)!
  //         Wakeup() sees Main is STILL in running_, so it is a no-op!
  assert(!bool(tm_buggy.SendMessage(1, Message{Message::kInterruptXHCI, {}})));
  assert(main_buggy.QueueSize() == 1);
  assert(tm_buggy.IsRunning(1));
  // Step 3: Main continues and calls Sleep() -> REMOVES Main despite pending msg!
  main_buggy.Sleep();
  const bool lost_wakeup_occurred = !tm_buggy.IsRunning(1) && main_buggy.QueueSize() == 1;
  assert(lost_wakeup_occurred);

  // Fixed path WITH cli: interrupt is deferred until after Sleep() + sti
  TaskManager tm_fixed;
  Task& main_fixed = tm_fixed.CurrentTask();
  tm_fixed.NewTask().InitContext("TaskB", 45).Wakeup();
  tm_fixed.NewTask().InitContext("TaskIdle1", 0xdeadbeef).Wakeup();

  // cli region: ReceiveMessage() -> Sleep() executes atomically w.r.t. IRQ
  const auto m_fixed = main_fixed.ReceiveMessage();
  assert(!m_fixed.has_value());
  main_fixed.Sleep();
  // sti: pending interrupt is now delivered AFTER Main is removed from running_
  assert(!bool(tm_fixed.SendMessage(1, Message{Message::kInterruptXHCI, {}})));
  const bool safe_wakeup_occurred = tm_fixed.IsRunning(1) && main_fixed.QueueSize() == 1;
  assert(safe_wakeup_occurred);

  std::cout << "[PASS] TestLostWakeupFaultVsCliProtection: buggy lost_wakeup="
            << lost_wakeup_occurred << ", cli-protected safe_wakeup=" << safe_wakeup_occurred << "\n";
}

void TestMainSleepCpuSavings() {
  // Simulate 50 ticks (500 ms = 25 quanta of 20 ms) while Main has 0 events until tick 50
  TaskManager tm;
  Task& main_task = tm.CurrentTask();
  assert(main_task.ID() == 1);
  const uint64_t taskb_id = tm.NewTask().InitContext("TaskB", 45).Wakeup().ID();
  const uint64_t idle1_id = tm.NewTask().InitContext("TaskIdle1", 0xdeadbeef).Wakeup().ID();
  const uint64_t idle2_id = tm.NewTask().InitContext("TaskIdle2", 0xcafebabe).Wakeup().ID();

  // Day14a (always runnable): 25 slots round-robin among 4 tasks
  int day14a_main_slots = 0;
  for (int slot = 0; slot < 25; ++slot) {
    if (tm.RunningIDs().front() == 1) ++day14a_main_slots;
    tm.SwitchTask(false);
  }
  assert(day14a_main_slots == 7);  // ceil(25/4) = 7 wasted polling slots

  // Day14b (event-driven Sleep on slot 0): Main sleeps until tick 50 (slot 24)
  TaskManager tm2;
  Task& m2 = tm2.CurrentTask();
  tm2.NewTask().InitContext("TaskB", 45).Wakeup();
  tm2.NewTask().InitContext("TaskIdle1", 0xdeadbeef).Wakeup();
  tm2.NewTask().InitContext("TaskIdle2", 0xcafebabe).Wakeup();

  int day14b_main_slots = 0;
  int day14b_taskb_slots = 0;
  int day14b_idle_slots = 0;
  // Main checks queue on boot slot 0, sees empty -> Sleep() immediately yields slot 0 to TaskB
  if (!m2.ReceiveMessage().has_value()) {
    m2.Sleep();
  }
  for (int slot = 0; slot < 24; ++slot) {
    const uint64_t cur = tm2.RunningIDs().front();
    if (cur == 1) ++day14b_main_slots;
    else if (cur == taskb_id) ++day14b_taskb_slots;
    else if (cur == idle1_id || cur == idle2_id) ++day14b_idle_slots;
    tm2.SwitchTask(false);
  }
  // Tick 50 wakes Main
  tm2.SendMessage(1, Message{Message::kTimerTimeout, {}});
  assert(tm2.IsRunning(1));
  assert(day14b_main_slots == 0);
  assert(day14b_taskb_slots == 8);
  assert(day14b_idle_slots == 16);

  std::cout << "[PASS] TestMainSleepCpuSavings: 500ms idle Main slots day14a="
            << day14a_main_slots << " -> day14b=" << day14b_main_slots
            << " (TaskB=" << day14b_taskb_slots << ", HLT=" << day14b_idle_slots << ")\n";
}

}  // namespace mikan_ch14_2

int main() {
  using namespace mikan_ch14_2;
  std::cout << "=== Chapter 14.2 Host Verification (osbook_day14b) ===\n";
  TestMessageAndTaskLayout();
  TestSendReceiveAndWakeupIdempotency();
  TestUnifiedEventProducersAndInitOrder();
  TestLostWakeupFaultVsCliProtection();
  TestMainSleepCpuSavings();
  std::cout << "=== ALL CHAPTER 14.2 CHECKS PASSED ===\n";
  return 0;
}

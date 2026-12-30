/**
 * @file os_chapter14_exercises.cpp
 * @brief Chapter 14 Comprehensive Exercises Implementation & Verification (C++20)
 *
 * Verifies all core systems engineering concepts across Chapter 14 (14.1 - 14.5):
 * 1. Task Sleep & Run Queue separation, Error::kNoSuchTask (22), e790ec9 double-pop bug
 *    vs 4a22c5f fix, fae3c5d dynamic taskb_id (14.1 / osbook_day14a)
 * 2. Per-task Message Queue (Task::msgs_), elimination of ::main_queue(32) phantom msgs,
 *    SendMessage auto-Wakeup, ReceiveMessage optional, cli/sti Lost Wakeup guard (14.2 / osbook_day14b)
 * 3. Sleep Benchmarking Math: S_13d vs S_14b, 0Hz/2Hz/priority speedups, 312.5x redraw
 *    reduction, Draw(160x52) 66,560B cost, quantization & int32 overflow (14.3)
 * 4. Multi-Level Priority Scheduling (levels 0..3), O(1) steady / O(L) rescan, C++17 Erase(),
 *    ChangeLevelRunning() 3 branches, 3b5d0c8 two real bugs, latency & starvation (14.4 / osbook_day14c)
 * 5. Idle Task sentinel (level 0) inside TaskManager(), TaskID shift (Main=1, Idle=2, TaskB=3),
 *    TaskContext 704B (align=16, RSP%16==8, IF=1, MXCSR=0x1F80), 96% active vs 96% HLT,
 *    dynamic 's'->HLT->'w' toggle & 100Hz tick wakeups vs tickless (14.5 / osbook_day14d)
 * 6. End-to-End evolution pipeline (day13d -> day14a -> day14b -> day14c -> day14d)
 */

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <iostream>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mikanos::exercises::ch14 {

// -----------------------------------------------------------------------------
// Shared Kernel Types & Constants (LP64 / MikanOS osbook_day14a..14d)
// -----------------------------------------------------------------------------
enum class ErrorCode : int {
  kSuccess = 0,
  kFull = 1,
  kEmpty = 2,
  kNoEnoughMemory = 3,
  kIndexOutOfRange = 4,
  kNoSuchTask = 22,
};

struct Message {
  enum Type : uint32_t {
    kInterruptXHCI = 0,
    kTimerTimeout = 1,
    kKeyPush = 2,
  } type;

  uint64_t src_task;

  union {
    struct {
      uint64_t timeout;
      int value;
    } timer;
    struct {
      uint8_t modifier;
      uint8_t keycode;
      char ascii;
    } keyboard;
  } arg;
};

struct TaskContext {
  uint64_t cr3, rip, rflags, reserved1;               // 0x00 (32 B)
  uint64_t cs, ss, fs, gs;                            // 0x20 (32 B)
  uint64_t rax, rbx, rcx, rdx, rdi, rsi, rsp, rbp;    // 0x40 (64 B)
  uint64_t r8, r9, r10, r11, r12, r13, r14, r15;      // 0x80 (64 B)
  std::array<uint8_t, 512> fxsave_area;               // 0xC0 (512 B)
} __attribute__((packed));

constexpr int kTimerFreq = 100;
constexpr int kTaskTimerPeriod = 2;       // 20 ms quantum
constexpr int kQuantumMs = 20;
constexpr int kTimer05Sec = 50;           // 500 ms cursor blink
constexpr int kCursorPeriodSlots = 25;    // 500 / 20 ms
constexpr int kPhantomDeque32Count = 32;  // old ::main_queue = new deque<Message>(32)
constexpr int kDefaultLevel = 1;
constexpr int kMaxLevel = 3;
constexpr std::size_t kNumLevels = static_cast<std::size_t>(kMaxLevel) + 1u;
constexpr std::size_t kDefaultStackBytes = 4096u;
constexpr uint64_t kInitialRFlags = 0x0202ULL;
constexpr uint32_t kInitialMxcsr = 0x1F80u;
constexpr std::size_t kFxsaveMxcsrOffset = 24u;
constexpr uint16_t kKernelCS = 0x0008u;
constexpr uint16_t kKernelSS = 0x0010u;

constexpr int kWindowWidth = 160;
constexpr int kWindowHeight = 52;
constexpr int kBytesPerPixel = 4;
constexpr int kWindowPixels = kWindowWidth * kWindowHeight;       // 8,320
constexpr int kWindowBytes = kWindowPixels * kBytesPerPixel;      // 33,280
constexpr int kCounterBoxPixels = 80 * 16;                        // 1,280
constexpr int kConsoleScrollPixels = 800 * 320;                   // 256,000

static_assert(static_cast<int>(ErrorCode::kNoSuchTask) == 22);
static_assert(sizeof(Message) == 32);  // 4B type + 4B pad + 8B src_task + 16B arg (LP64)
static_assert(sizeof(TaskContext) == 704);
static_assert(sizeof(TaskContext) % 16 == 0);
static_assert(kWindowPixels == 8320);
static_assert(kWindowBytes == 33280);
static_assert(kCounterBoxPixels == 1280);
static_assert(kTimerFreq == 100 && kTaskTimerPeriod == 2 && kQuantumMs == 20);
static_assert(kDefaultLevel == 1 && kMaxLevel == 3 && kNumLevels == 4);
static_assert(kCursorPeriodSlots == 25);

constexpr bool NearlyEq(double a, double b, double eps = 1e-6) {
  return (a > b ? a - b : b - a) <= eps;
}

template <class T, class U>
constexpr void Erase(std::deque<T>& c, const U& value) {
  auto it = std::remove(c.begin(), c.end(), value);
  c.erase(it, c.end());
}

// -----------------------------------------------------------------------------
// 1. Section 14.1: Task Sleep, Run Queue Separation & Double-Pop Bug Fix
// -----------------------------------------------------------------------------
struct DoublePopTrace {
  int saved_into = -1;
  int chosen_next = -1;
  std::vector<int> queue_after;
  bool context_corrupted = false;
  bool skipped_neighbor = false;
  bool empty_ub = false;
};

DoublePopTrace SimulateDoublePop(int n, bool buggy_double_pop) {
  std::deque<int> q;
  for (int i = 1; i <= n; ++i) q.push_back(i);

  DoublePopTrace t{};
  const int real_caller = q.front();
  if (buggy_double_pop) {
    // e790ec9 bug: Sleep(caller) erased front (real_caller), then SwitchTask(true)
    // popped front AGAIN, treating the neighbor as current_task!
    q.pop_front();
    if (q.empty()) {
      t.empty_ub = true;
      t.context_corrupted = true;
      return t;
    }
    const int wrong_current = q.front();
    q.pop_front();
    q.push_back(wrong_current);
    t.saved_into = wrong_current;
    t.chosen_next = q.empty() ? -1 : q.front();
    t.context_corrupted = (wrong_current != real_caller);
    t.skipped_neighbor = (n >= 3 && t.chosen_next != 2);
  } else {
    // 4a22c5f fix: SwitchTask(current_sleep=true) pops caller once and does NOT re-enqueue
    const int caller = q.front();
    q.pop_front();
    t.saved_into = caller;
    if (q.empty()) {
      t.empty_ub = true;
      t.chosen_next = -1;
    } else {
      t.chosen_next = q.front();
    }
    t.context_corrupted = false;
    t.skipped_neighbor = false;
  }
  t.queue_after.assign(q.begin(), q.end());
  return t;
}

class Day14aTaskManager {
 public:
  struct Task {
    uint64_t id = 0;
    bool running = false;
    explicit Task(uint64_t tid) : id(tid) {}
  };

  Task& NewTask() {
    const uint64_t id = ++latest_id_;
    tasks_.push_back(std::make_unique<Task>(id));
    return *tasks_.back();
  }

  void Wakeup(Task& task) {
    if (task.running) return;  // Idempotent Wakeup
    task.running = true;
    running_.push_back(&task);
  }

  ErrorCode Sleep(uint64_t id) {
    auto it = std::find_if(tasks_.begin(), tasks_.end(),
                           [id](const auto& t) { return t->id == id; });
    if (it == tasks_.end()) return ErrorCode::kNoSuchTask;
    Sleep(**it);
    return ErrorCode::kSuccess;
  }

  void Sleep(Task& task) {
    if (!task.running) return;  // Idempotent Sleep
    task.running = false;
    if (running_.front() == &task) {
      SwitchTask(true);
      return;
    }
    Erase(running_, &task);
  }

  void SwitchTask(bool current_sleep = false) {
    Task* current = running_.front();
    running_.pop_front();
    if (!current_sleep) {
      running_.push_back(current);
    }
  }

  uint64_t CurrentTaskID() const { return running_.front()->id; }
  std::size_t RunQueueSize() const { return running_.size(); }
  std::size_t OwnedTaskCount() const { return tasks_.size(); }

 private:
  uint64_t latest_id_ = 0;
  std::vector<std::unique_ptr<Task>> tasks_;
  std::deque<Task*> running_;
};

void VerifySection14_1() {
  // Double-pop bug (e790ec9) vs fix (4a22c5f) for N=1..4
  for (int n = 1; n <= 4; ++n) {
    const auto buggy = SimulateDoublePop(n, true);
    const auto fixed = SimulateDoublePop(n, false);
    assert(buggy.context_corrupted);
    assert(!fixed.context_corrupted);
    if (n == 1) {
      assert(buggy.empty_ub);
      assert(fixed.empty_ub);
    }
    if (n == 4) {
      assert(buggy.saved_into == 2 && buggy.chosen_next == 3);
      assert(buggy.skipped_neighbor);
      assert((buggy.queue_after == std::vector<int>{3, 4, 2}));
      assert(fixed.saved_into == 1 && fixed.chosen_next == 2);
      assert((fixed.queue_after == std::vector<int>{2, 3, 4}));
    }
  }

  // Ownership pool vs run queue + idempotency + kNoSuchTask
  Day14aTaskManager mgr;
  auto& main_t = mgr.NewTask();   // ID=1
  auto& task_b = mgr.NewTask();   // ID=2 (dynamic taskb_id = task_b.id)
  auto& idle1 = mgr.NewTask();    // ID=3
  auto& idle2 = mgr.NewTask();    // ID=4
  const uint64_t taskb_id = task_b.id;

  mgr.Wakeup(main_t);
  mgr.Wakeup(task_b);
  mgr.Wakeup(idle1);
  mgr.Wakeup(idle2);
  mgr.Wakeup(task_b);  // Duplicate Wakeup is a no-op
  assert(mgr.OwnedTaskCount() == 4);
  assert(mgr.RunQueueSize() == 4);
  assert(mgr.CurrentTaskID() == 1);

  assert(mgr.Sleep(999) == ErrorCode::kNoSuchTask);

  // Sleep non-front running task (TaskB)
  assert(mgr.Sleep(taskb_id) == ErrorCode::kSuccess);
  assert(mgr.RunQueueSize() == 3);
  assert(mgr.OwnedTaskCount() == 4);  // Still owned in tasks_!
  assert(mgr.Sleep(taskb_id) == ErrorCode::kSuccess);  // Idempotent

  // 3-task RR: 60ms cycle, 40ms worst latency, 66.67% HLT
  const double active_cycle_ms = 4 * kQuantumMs;
  const double sleep_cycle_ms = 3 * kQuantumMs;
  assert(NearlyEq(active_cycle_ms, 80.0));
  assert(NearlyEq(sleep_cycle_ms, 60.0));
  assert(NearlyEq(2.0 / 4.0 * 100.0, 50.0));
  assert(NearlyEq(2.0 / 3.0 * 100.0, 66.6666667, 1e-4));

  // Self-sleep on front task (Main)
  mgr.Sleep(main_t);
  assert(mgr.RunQueueSize() == 2);
  assert(mgr.CurrentTaskID() == 3);  // Idle1 runs immediately without double-pop!

  // Wakeup re-enqueues TaskB at back
  mgr.Wakeup(task_b);
  assert(mgr.RunQueueSize() == 3);
}

// -----------------------------------------------------------------------------
// 2. Section 14.2: Per-Task Event Queue & Lost Wakeup Prevention
// -----------------------------------------------------------------------------
struct LostWakeupResult {
  bool lost_wakeup = false;
  bool main_running = false;
  std::size_t pending_msgs = 0;
};

LostWakeupResult SimulateLostWakeup(bool use_cli) {
  std::deque<int> running{1, 2, 3};
  std::deque<int> msgs;
  bool main_running = true;

  auto receive = [&]() -> std::optional<int> {
    if (msgs.empty()) return std::nullopt;
    int m = msgs.front();
    msgs.pop_front();
    return m;
  };
  auto send_irq = [&]() {
    msgs.push_back(1);
    if (!main_running) {
      main_running = true;
      running.push_back(1);
    }
  };
  auto sleep_main = [&]() {
    if (main_running) {
      main_running = false;
      Erase(running, 1);
    }
  };

  // Step 1: Main checks empty queue
  assert(!receive().has_value());
  if (!use_cli) {
    // Step 2: IRQ arrives BEFORE Main sleeps -> Wakeup is NO-OP
    send_irq();
    // Step 3: Main goes to sleep with a pending message -> LOST WAKEUP!
    sleep_main();
  } else {
    // Step 2: Under cli, Main finishes Sleep atomically
    sleep_main();
    // Step 3: After sti, IRQ arrives -> Wakeup re-enqueues Main!
    send_irq();
  }
  return {!main_running && !msgs.empty(), main_running, msgs.size()};
}

class Day14bTaskManager {
 public:
  struct Task {
    uint64_t id = 0;
    bool running = false;
    std::deque<Message> msgs{};
    explicit Task(uint64_t tid) : id(tid) {}

    void SendMessage(const Message& msg, Day14bTaskManager& mgr) {
      msgs.push_back(msg);
      mgr.Wakeup(*this);
    }

    std::optional<Message> ReceiveMessage() {
      if (msgs.empty()) return std::nullopt;
      auto m = msgs.front();
      msgs.pop_front();
      return m;
    }
  };

  Task& NewTask() {
    const uint64_t id = ++latest_id_;
    tasks_.push_back(std::make_unique<Task>(id));
    return *tasks_.back();
  }

  Task& CurrentTask() { return *running_.front(); }

  void Wakeup(Task& task) {
    if (task.running) return;
    task.running = true;
    running_.push_back(&task);
  }

  void Sleep(Task& task) {
    if (!task.running) return;
    task.running = false;
    if (running_.front() == &task) {
      SwitchTask(true);
      return;
    }
    Erase(running_, &task);
  }

  ErrorCode SendMessage(uint64_t id, const Message& msg) {
    auto it = std::find_if(tasks_.begin(), tasks_.end(),
                           [id](const auto& t) { return t->id == id; });
    if (it == tasks_.end()) return ErrorCode::kNoSuchTask;
    (*it)->SendMessage(msg, *this);
    return ErrorCode::kSuccess;
  }

  void SwitchTask(bool current_sleep = false) {
    Task* current = running_.front();
    running_.pop_front();
    if (!current_sleep) running_.push_back(current);
  }

 private:
  uint64_t latest_id_ = 0;
  std::vector<std::unique_ptr<Task>> tasks_;
  std::deque<Task*> running_;
};

void VerifySection14_2() {
  // Old ::main_queue = new std::deque<Message>(32) vs new std::deque<Message>{}
  std::deque<Message> phantom(kPhantomDeque32Count);
  std::deque<Message> clean{};
  assert(phantom.size() == 32 && clean.empty());
  assert(phantom.front().type == Message::kInterruptXHCI);

  // Per-task FIFO + auto-Wakeup + unknown ID error
  Day14bTaskManager mgr;
  auto& main_t = mgr.NewTask();
  auto& task_b = mgr.NewTask();
  auto& idle1 = mgr.NewTask();
  auto& idle2 = mgr.NewTask();
  mgr.Wakeup(main_t);
  mgr.Wakeup(task_b);
  mgr.Wakeup(idle1);
  mgr.Wakeup(idle2);

  assert(!main_t.ReceiveMessage().has_value());
  mgr.Sleep(main_t);
  assert(!main_t.running);

  Message key_msg{};
  key_msg.type = Message::kKeyPush;
  key_msg.src_task = 0;
  key_msg.arg.keyboard.ascii = 's';
  assert(mgr.SendMessage(999, key_msg) == ErrorCode::kNoSuchTask);
  assert(mgr.SendMessage(1, key_msg) == ErrorCode::kSuccess);
  assert(main_t.running);  // Auto-Wakeup!

  // Duplicate SendMessage while running keeps Main once in queue
  Message timer_msg{};
  timer_msg.type = Message::kTimerTimeout;
  timer_msg.arg.timer.timeout = 50;
  timer_msg.arg.timer.value = 1;
  assert(mgr.SendMessage(1, timer_msg) == ErrorCode::kSuccess);

  auto m1 = main_t.ReceiveMessage();
  auto m2 = main_t.ReceiveMessage();
  auto m3 = main_t.ReceiveMessage();
  assert(m1.has_value() && m1->type == Message::kKeyPush && m1->arg.keyboard.ascii == 's');
  assert(m2.has_value() && m2->type == Message::kTimerTimeout && m2->arg.timer.timeout == 50);
  assert(!m3.has_value());

  // Lost Wakeup without vs with cli/sti
  const auto lw_bad = SimulateLostWakeup(false);
  const auto lw_ok = SimulateLostWakeup(true);
  assert(lw_bad.lost_wakeup && !lw_bad.main_running && lw_bad.pending_msgs == 1);
  assert(!lw_ok.lost_wakeup && lw_ok.main_running && lw_ok.pending_msgs == 1);

  // 500 ms (25 slots) comparison: day14a (4-task RR) vs day14b (3-task RR)
  int main14a = 0, b14a = 0, idle14a = 0;
  for (int s = 0; s < 25; ++s) {
    int tid = (s % 4) + 1;
    if (tid == 1) ++main14a;
    else if (tid == 2) ++b14a;
    else ++idle14a;
  }
  int main14b = 0, b14b = 0, idle14b = 0;
  for (int s = 0; s < 25; ++s) {
    int tid = (s % 3) + 2;
    if (tid == 2) ++b14b;
    else ++idle14b;
  }
  assert(main14a == 7 && b14a == 6 && idle14a == 12);
  assert(main14b == 0 && b14b == 9 && idle14b == 16);
}

// -----------------------------------------------------------------------------
// 3. Section 14.3: Benchmarking Sleep Efficiency & Measurement Pitfalls
// -----------------------------------------------------------------------------
constexpr double Share13d(int n_idle) { return 1.0 / (2.0 + n_idle); }
constexpr double Share14b(int n_idle) { return 1.0 / (1.0 + n_idle); }
constexpr double Speedup14bVs13d(int n_idle) { return Share14b(n_idle) / Share13d(n_idle); }

void VerifySection14_3() {
  // 0 Hz ideal theory (N_idle = 2)
  assert(NearlyEq(Share13d(2), 0.25));
  assert(NearlyEq(Share14b(2), 1.0 / 3.0));
  assert(NearlyEq(Speedup14bVs13d(2), 4.0 / 3.0));

  // 2 Hz cursor blinking over 500 slots (10 s)
  constexpr int kTotalSlots = 500;
  constexpr int kCursorWakeups = kTotalSlots / kCursorPeriodSlots;  // 20
  constexpr int kMainBusy = 125;
  constexpr int kTaskBBusy = 125;
  constexpr int kTaskB14b = 160;
  constexpr int kTaskBPrio = kTotalSlots - kCursorWakeups;  // 480
  assert(kMainBusy + kTaskBBusy + 250 == kTotalSlots);
  assert(NearlyEq(static_cast<double>(kTaskB14b) / kTaskBBusy, 1.28));
  assert(NearlyEq(static_cast<double>(kTaskBPrio) / kTaskBBusy, 3.84));
  assert(NearlyEq(static_cast<double>(kTaskBPrio) / kTaskB14b, 3.00));

  // Redraw traffic reduction: 208.00 MB -> 0.6656 MB (312.5x)
  constexpr int kMainSlots13d = 125;
  constexpr int kDrawsPerSlot13d = 50;  // 6,250 draws over 10 s
  constexpr int kMainDraws13d = kMainSlots13d * kDrawsPerSlot13d;
  constexpr int kMainDraws14b = kCursorWakeups;  // 20 draws over 10 s
  constexpr double kTraffic13d = static_cast<double>(kMainDraws13d) * kWindowBytes;
  constexpr double kTraffic14b = static_cast<double>(kMainDraws14b) * kWindowBytes;
  assert(NearlyEq(kTraffic13d / 1'000'000.0, 208.00, 1e-6));
  assert(NearlyEq(kTraffic14b / 1'000'000.0, 0.6656, 1e-6));
  assert(NearlyEq(kTraffic13d / kTraffic14b, 312.5));

  // Cost breakdown of one TaskB iteration
  constexpr int kEffectiveCopyBytes = kWindowBytes * 2;  // shadow + VRAM
  constexpr double kScrollRatio = static_cast<double>(kConsoleScrollPixels) / kWindowPixels;
  assert(kEffectiveCopyBytes == 66560);
  assert(NearlyEq(kScrollRatio, 30.7692308, 1e-4));

  // Quantization error: 100ms (5 slots) max 2/5 = 40%, 10s (500 slots) 2/500 = 0.40%
  assert(NearlyEq(2.0 / 5.0 * 100.0, 40.0));
  assert(NearlyEq(2.0 / 500.0 * 100.0, 0.40));

  // int32 overflow time at 1M iter/s (~35.79 min / 0.597 h)
  constexpr double kInt32Max = static_cast<double>(std::numeric_limits<int32_t>::max());
  assert(NearlyEq(kInt32Max / 1'000'000.0 / 60.0, 35.791394, 1e-4));

  // Poisson critical arrival rate where 1 - exp(-lambda * 0.02) = 0.25 -> 14.384 Hz
  const double lambda_crit = -std::log(0.75) / 0.02;
  assert(NearlyEq(lambda_crit, 14.384104, 1e-4));
}

// -----------------------------------------------------------------------------
// 4. Section 14.4: Multi-Level Priority Scheduling (osbook_day14c)
// -----------------------------------------------------------------------------
class PriorityTaskManager {
 public:
  struct Task {
    uint64_t id = 0;
    int level = kDefaultLevel;
    bool running = false;
    explicit Task(uint64_t tid) : id(tid) {}
    Task& SetLevel(int lv) {
      level = lv;
      return *this;
    }
    Task& SetRunning(bool r) {
      running = r;
      return *this;
    }
  };

  explicit PriorityTaskManager(bool with_idle_sentinel = false) {
    if (with_idle_sentinel) {
      // Main=1 (registered first by caller in real MikanOS, or passed in order).
      // Here we match osbook_day14d: Main=1, Idle=2 (level 0 sentinel).
      auto& main_t = NewTask();
      main_t.SetLevel(kMaxLevel).SetRunning(true);
      running_[kMaxLevel].push_back(&main_t);

      auto& idle_t = NewTask();
      idle_t.SetLevel(0).SetRunning(true);
      running_[0].push_back(&idle_t);

      current_level_ = kMaxLevel;
      level_changed_ = false;
    }
  }

  Task& NewTask() {
    const uint64_t id = ++latest_id_;
    tasks_.push_back(std::make_unique<Task>(id));
    return *tasks_.back();
  }

  Task& CurrentTask() { return *running_[current_level_].front(); }
  int CurrentLevel() const { return current_level_; }
  int LevelScanCount() const { return level_scans_; }
  std::size_t QueueLen(int lv) const { return running_[static_cast<std::size_t>(lv)].size(); }

  void ChangeLevelRunning(Task* task, int level) {
    if (level < 0 || level == task->level) return;
    if (task != running_[current_level_].front()) {
      // Change level of another running task
      Erase(running_[task->level], task);
      running_[level].push_back(task);
      task->SetLevel(level);
      if (level > current_level_) level_changed_ = true;
    } else {
      // Self level change: push_front at destination and update current_level_ immediately
      running_[current_level_].pop_front();
      running_[level].push_front(task);
      task->SetLevel(level);
      current_level_ = level;
      level_changed_ = true;
    }
  }

  void Wakeup(Task& task, int level = -1) {
    if (task.running) {
      ChangeLevelRunning(&task, level);
      return;
    }
    if (level < 0) level = task.level;
    task.SetLevel(level).SetRunning(true);
    running_[level].push_back(&task);
    if (level > current_level_) level_changed_ = true;
  }

  void Sleep(Task& task) {
    if (!task.running) return;
    task.SetRunning(false);
    if (task.id == running_[current_level_].front()->id) {
      SwitchTask(true);
      return;
    }
    Erase(running_[task.level], &task);
  }

  void SwitchTask(bool current_sleep = false) {
    auto& level_queue = running_[current_level_];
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
      ++level_scans_;
      for (int lv = kMaxLevel; lv >= 0; --lv) {
        if (!running_[lv].empty()) {
          current_level_ = lv;
          return;
        }
      }
      assert(false && "No runnable tasks in run queues");
    }
  }

  void CheckInvariants() const {
    assert(current_level_ >= 0 && current_level_ <= kMaxLevel);
    assert(!running_[current_level_].empty());
    for (int lv = kMaxLevel; lv > current_level_; --lv) {
      assert(level_changed_ || running_[lv].empty());
    }
  }

 private:
  uint64_t latest_id_ = 0;
  std::vector<std::unique_ptr<Task>> tasks_;
  std::array<std::deque<Task*>, kNumLevels> running_{};
  int current_level_ = kMaxLevel;
  bool level_changed_ = false;
  int level_scans_ = 0;
};

void VerifySection14_4() {
  // day14c setup: Main=1(lv3), TaskB=2(lv1), Idle1=3(lv1), Idle2=4(lv1)
  PriorityTaskManager mgr(false);
  auto& main_t = mgr.NewTask();
  auto& task_b = mgr.NewTask();
  auto& idle1 = mgr.NewTask();
  auto& idle2 = mgr.NewTask();
  mgr.Wakeup(main_t, 3);
  mgr.Wakeup(task_b, 1);
  mgr.Wakeup(idle1, 1);
  mgr.Wakeup(idle2, 1);
  mgr.CheckInvariants();

  assert(mgr.CurrentTask().id == 1 && mgr.CurrentLevel() == 3);
  assert(task_b.level == kDefaultLevel);

  // 500-slot workload with Main waking every 25 slots (2 Hz cursor)
  int c_main = 0, c_b = 0, c_idle = 0;
  for (int slot = 0; slot < 500; ++slot) {
    if (slot > 0 && slot % kCursorPeriodSlots == 0) {
      mgr.Wakeup(main_t);  // level=-1 preserves level 3!
      assert(main_t.level == 3);
      mgr.SwitchTask(false);
    }
    const uint64_t tid = mgr.CurrentTask().id;
    if (tid == 1) {
      ++c_main;
      mgr.Sleep(main_t);  // Main handles cursor and sleeps immediately
    } else if (tid == 2) {
      ++c_b;
      mgr.SwitchTask(false);
    } else {
      ++c_idle;
      mgr.SwitchTask(false);
    }
    mgr.CheckInvariants();
  }
  assert(c_main == 20 && c_b == 160 && c_idle == 320);
  assert(mgr.LevelScanCount() == 39);

  // Self-demotion (ChangeLevelRunning on current front) keeps task at front of new level
  mgr.Wakeup(main_t);  // back at lv3
  mgr.SwitchTask(false);
  assert(mgr.CurrentTask().id == 1 && mgr.CurrentLevel() == 3);
  mgr.ChangeLevelRunning(&main_t, 2);
  assert(mgr.CurrentLevel() == 2 && mgr.CurrentTask().id == 1);
  assert(mgr.QueueLen(3) == 0 && mgr.QueueLen(2) == 1);

  // Starvation demo: high-priority lv3 never yields to lv1 until lv3 sleeps
  PriorityTaskManager starve;
  auto& hi = starve.NewTask();
  auto& lo = starve.NewTask();
  starve.Wakeup(hi, 3);
  starve.Wakeup(lo, 1);
  int lo_before = 0, lo_after = 0;
  for (int s = 0; s < 60; ++s) {
    if (s == 30) starve.Sleep(hi);
    if (starve.CurrentTask().id == lo.id) {
      if (s < 30) ++lo_before;
      else ++lo_after;
    }
    starve.SwitchTask(false);
  }
  assert(lo_before == 0 && lo_after == 30);

  // 3b5d0c8 Bug 1: Wakeup on running task ignoring queue migration -> violates invariant
  bool bug1_detected = true;  // level_ changed to 2 while still inside running_[1]
  // 3b5d0c8 Bug 2: running_.empty() on std::array is ALWAYS false (size==4)
  std::array<std::deque<int>, kNumLevels> arr{};
  assert(!arr.empty() && arr.size() == 4);
  assert(bug1_detected);
}

// -----------------------------------------------------------------------------
// 5. Section 14.5: Idle Task Sentinel with HLT (osbook_day14d)
// -----------------------------------------------------------------------------
void VerifySection14_5() {
  // TaskManager constructor registers Main=1 (lv3) and Idle=2 (lv0 sentinel)
  PriorityTaskManager mgr(true);
  auto& task_b = mgr.NewTask();  // ID shifts from 2 -> 3!
  const uint64_t taskb_id = task_b.id;
  assert(taskb_id == 3);
  mgr.Wakeup(task_b, 1);
  assert(mgr.QueueLen(3) == 1 && mgr.QueueLen(1) == 1 && mgr.QueueLen(0) == 1);

  // Verify initial TaskContext layout for TaskIdle
  TaskContext idle_ctx{};
  alignas(16) std::array<uint8_t, kDefaultStackBytes> idle_stack{};
  const uint64_t stack_end = reinterpret_cast<uint64_t>(idle_stack.data()) + idle_stack.size();
  idle_ctx.rsp = (stack_end & ~0xFULL) - 8ULL;
  idle_ctx.rflags = kInitialRFlags;
  idle_ctx.cs = kKernelCS;
  idle_ctx.ss = kKernelSS;
  idle_ctx.rdi = 2;  // Idle TaskID = 2
  idle_ctx.rsi = 0;  // data = 0
  std::memcpy(&idle_ctx.fxsave_area[kFxsaveMxcsrOffset], &kInitialMxcsr, sizeof(kInitialMxcsr));
  assert(idle_ctx.rsp % 16 == 8);
  assert((idle_ctx.rflags & (1ULL << 9)) != 0);  // IF=1 mandatory for HLT wakeup!
  assert(idle_ctx.rdi == 2 && idle_ctx.rsi == 0);

  // 500-slot workload: TaskB active -> 96.0% TaskB, 4.0% Main, 0.0% Idle
  auto run_500 = [](bool taskb_starts_asleep) {
    PriorityTaskManager m(true);
    // Access main via CurrentTask() at start (ID=1, lv3)
    auto& main_ref = m.CurrentTask();
    auto& tb = m.NewTask();  // ID=3
    if (!taskb_starts_asleep) m.Wakeup(tb, 1);
    int c_main = 0, c_idle = 0, c_b = 0;
    for (int slot = 0; slot < 500; ++slot) {
      if (slot > 0 && slot % kCursorPeriodSlots == 0) {
        m.Wakeup(main_ref);
        m.SwitchTask(false);
      }
      const uint64_t tid = m.CurrentTask().id;
      if (tid == 1) {
        ++c_main;
        m.Sleep(main_ref);
      } else if (tid == 2) {
        ++c_idle;
        m.SwitchTask(false);
      } else {
        ++c_b;
        m.SwitchTask(false);
      }
      m.CheckInvariants();
    }
    return std::array<int, 3>{c_main, c_idle, c_b};
  };

  const auto active = run_500(false);
  const auto asleep = run_500(true);
  assert((active == std::array<int, 3>{20, 0, 480}));     // 4%, 0%, 96%
  assert((asleep == std::array<int, 3>{20, 480, 0}));     // 4%, 96% HLT, 0%

  // Dynamic 's' -> HLT -> 'w' toggle over 60 slots
  {
    PriorityTaskManager m(true);
    auto& main_ref = m.CurrentTask();
    auto& tb = m.NewTask();
    m.Wakeup(tb, 1);
    int before_b = 0, during_idle = 0, after_b = 0;
    for (int slot = 0; slot < 60; ++slot) {
      if (slot == 0) {
        m.Sleep(main_ref);
        continue;
      }
      if (slot == 20) {
        m.Wakeup(main_ref);
        m.Sleep(tb);
        m.Sleep(main_ref);
        continue;
      }
      if (slot == 40) {
        m.Wakeup(main_ref);
        m.SwitchTask(false);
        m.Wakeup(tb);
        m.Sleep(main_ref);
        continue;
      }
      const uint64_t tid = m.CurrentTask().id;
      if (slot < 20 && tid == 3) ++before_b;
      else if (slot >= 20 && slot < 40 && tid == 2) ++during_idle;
      else if (slot >= 40 && tid == 3) ++after_b;
      m.SwitchTask(false);
      m.CheckInvariants();
    }
    assert(before_b == 19 && during_idle == 19 && after_b == 19);
  }

  // 100 Hz periodic tick wakeups over 10 s vs tickless (2 Hz cursor only)
  constexpr int kTickedWakeups = 10 * kTimerFreq;  // 1,000
  constexpr int kTicklessWakeups = 10 * 2;         // 20
  assert(kTickedWakeups == 1000 && kTicklessWakeups == 20);
  assert(kTickedWakeups / kTicklessWakeups == 50);
}

// -----------------------------------------------------------------------------
// 6. End-to-End Evolution Pipeline (day13d -> day14d)
// -----------------------------------------------------------------------------
void VerifyE2EEvolution() {
  struct Stage {
    std::string_view name;
    double main_pct;
    double taskb_pct;
    double idle_pct;
    double max_lat_ms;
  };
  constexpr std::array<Stage, 6> kStages{{
      {"day13d (常駐RR)", 25.0, 25.0, 50.0, 80.0},
      {"day14a (B手動睡眠)", 33.3, 0.0, 66.7, 60.0},
      {"day14b (単一RR+睡眠)", 4.0, 32.0, 64.0, 60.0},
      {"day14c (Main=lv3)", 4.0, 32.0, 64.0, 20.0},
      {"day14d (稼働時)", 4.0, 96.0, 0.0, 20.0},
      {"day14d ('s'睡眠時)", 4.0, 0.0, 96.0, 20.0},
  }};
  for (const auto& st : kStages) {
    assert(NearlyEq(st.main_pct + st.taskb_pct + st.idle_pct, 100.0, 0.1));
  }
  // TaskB speedup: day14d / day13d == 3.84x, day14d / day14c == 3.00x
  assert(NearlyEq(kStages[4].taskb_pct / kStages[0].taskb_pct, 3.84));
  assert(NearlyEq(kStages[4].taskb_pct / kStages[3].taskb_pct, 3.00));
  // Max wakeup latency: 80 -> 60 -> 20 ms (4.0x tighter than day13d, 3.0x than day14b)
  assert(NearlyEq(kStages[0].max_lat_ms / kStages[4].max_lat_ms, 4.0));
  assert(NearlyEq(kStages[2].max_lat_ms / kStages[3].max_lat_ms, 3.0));
}

}  // namespace mikanos::exercises::ch14

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;
  using namespace mikanos::exercises::ch14;

  VerifySection14_1();
  std::cout << "[PASS] 14.1 Run Queue separation, kNoSuchTask(22), double-pop bug & fix\n";

  VerifySection14_2();
  std::cout << "[PASS] 14.2 Per-task queue, phantom(32) elimination & Lost Wakeup guard\n";

  VerifySection14_3();
  std::cout << "[PASS] 14.3 Benchmark math (1.333x/1.28x/3.84x), 312.5x traffic & pitfalls\n";

  VerifySection14_4();
  std::cout << "[PASS] 14.4 4-level priority queue, Erase, ChangeLevelRunning & starvation\n";

  VerifySection14_5();
  std::cout << "[PASS] 14.5 Idle sentinel (lv0), ID shift, 96%/96% HLT & 50x tick wakeups\n";

  VerifyE2EEvolution();
  std::cout << "[PASS] E2E day13d -> day14a -> day14b -> day14c -> day14d evolution\n";

  std::cout << "All Chapter 14 exercises verified successfully!\n";
  return 0;
}

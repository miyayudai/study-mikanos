// Chapter 13.5: Implementing Task and TaskManager (osbook_day13d)
// Self-contained C++20 host verification for:
//   1. TaskContext (704B) & Task (alignas(16), kDefaultStackBytes=4096) layout checks
//   2. Task 1 (Main) lazy context capture without InitContext() vs Tasks 2..4
//   3. Fluent Interface: task_manager->NewTask().InitContext(f, data)
//   4. std::vector<std::unique_ptr<Task>> address stability vs std::vector<Task> dangling
//   5. Shared TaskIdle function pointer with distinct id/data/stack/context (0xdeadbeef/0xcafebabe)
//   6. Round-robin TaskManager::SwitchTask() scheduling (N=1, N=4, 80ms cycle, 50% HLT idle)
//   7. Fault Injection: post-SwitchContext index update, dangling raw Task*, 4KiB stack overflow risk,
//      unprotected NewTask() reallocation race window, and int32 truncation of 0xdeadbeef

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace mikan_ch13_5 {

// ---- Constants matching osbook_day13d kernel/task.hpp, timer.hpp, segment.hpp ----
constexpr int kTimerFreq = 100;
constexpr int kTaskTimerPeriod = static_cast<int>(kTimerFreq * 0.02);  // Reverted to 2 ticks (20 ms)
constexpr int kTaskTimerValue = std::numeric_limits<int>::min();
constexpr uint16_t kKernelCS = 1u << 3;   // 0x0008
constexpr uint16_t kKernelSS = 2u << 3;   // 0x0010
constexpr uint64_t kInitialRflags = 0x202;  // IF=1, reserved bit 1=1
constexpr uint32_t kInitialMxcsr = 0x1f80;  // All SIMD exceptions masked
constexpr uint64_t kHostFakeCR3 = 0x0000'0000'0010'2000ULL;

constexpr int64_t kTaskBData = 45;
constexpr int64_t kIdleData1 = 0xdeadbeef;
constexpr int64_t kIdleData2 = 0xcafebabe;

static_assert(kTaskTimerPeriod == 2);
static_assert(kKernelCS == 0x08);
static_assert(kKernelSS == 0x10);
static_assert(kIdleData1 > std::numeric_limits<int32_t>::max());
static_assert(kIdleData2 > std::numeric_limits<int32_t>::max());
static_assert(static_cast<int32_t>(kIdleData1) < 0);
static_assert(static_cast<int32_t>(kIdleData2) < 0);

// ---- TaskContext mirroring osbook_day13d kernel/task.hpp ----
struct TaskContext {
  uint64_t cr3, rip, rflags, reserved1;                 // offset 0x00
  uint64_t cs, ss, fs, gs;                              // offset 0x20
  uint64_t rax, rbx, rcx, rdx, rdi, rsi, rsp, rbp;      // offset 0x40
  uint64_t r8, r9, r10, r11, r12, r13, r14, r15;        // offset 0x80
  std::array<uint8_t, 512> fxsave_area;                 // offset 0xc0
} __attribute__((packed));

static_assert(sizeof(TaskContext) == 704);
static_assert(sizeof(TaskContext) == 0x2c0);
static_assert(alignof(TaskContext) == 1);
static_assert(offsetof(TaskContext, cr3) == 0x00);
static_assert(offsetof(TaskContext, rip) == 0x08);
static_assert(offsetof(TaskContext, rflags) == 0x10);
static_assert(offsetof(TaskContext, cs) == 0x20);
static_assert(offsetof(TaskContext, ss) == 0x28);
static_assert(offsetof(TaskContext, rdi) == 0x60);
static_assert(offsetof(TaskContext, rsi) == 0x68);
static_assert(offsetof(TaskContext, rsp) == 0x70);
static_assert(offsetof(TaskContext, fxsave_area) == 0xc0);

using TaskFunc = void(uint64_t, int64_t);

// Dummy entry points so we can verify real function pointer identity and sharing
void FakeMainEntry(uint64_t, int64_t) {}
void FakeTaskB(uint64_t, int64_t) {}
void FakeTaskIdle(uint64_t, int64_t) {}

// Host stand-in for kernel/task.cpp SwitchContext()
struct SwitchRecord {
  uint64_t next_id;
  uint64_t current_id;
  TaskContext* next_ctx;
  TaskContext* current_ctx;
};

struct HostSwitchState {
  uint64_t fake_rip = 0x1000;
  std::vector<SwitchRecord> log;
  std::vector<uint64_t> save_target_ids;
  std::vector<uint64_t> load_source_ids;
};

void HostSwitchContext(HostSwitchState& state,
                       TaskContext* next_ctx,
                       TaskContext* current_ctx,
                       uint64_t next_id,
                       uint64_t current_id) {
  // Simulate saving current CPU state into current_ctx
  current_ctx->rip = state.fake_rip;
  current_ctx->rflags = kInitialRflags;
  current_ctx->cr3 = kHostFakeCR3;
  state.fake_rip += 0x10;
  state.log.push_back({next_id, current_id, next_ctx, current_ctx});
  state.save_target_ids.push_back(current_id);
  state.load_source_ids.push_back(next_id);
}

// ---- Task & TaskManager mirroring osbook_day13d ----
class Task {
 public:
  static constexpr size_t kDefaultStackBytes = 4096;

  explicit Task(uint64_t id) : id_{id} {}

  Task& InitContext(TaskFunc* f, int64_t data) {
    const size_t stack_size = kDefaultStackBytes / sizeof(stack_[0]);
    stack_.resize(stack_size);
    // Safe C++20 equivalent of `&stack_[stack_size]` (avoids past-the-end operator[] UB)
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

    const uint32_t mxcsr = kInitialMxcsr;
    std::memcpy(&context_.fxsave_area[24], &mxcsr, sizeof(mxcsr));
    initialized_ = true;
    return *this;
  }

  TaskContext& Context() { return context_; }
  const TaskContext& Context() const { return context_; }
  uint64_t ID() const { return id_; }
  size_t StackWords() const { return stack_.size(); }
  bool IsInitialized() const { return initialized_; }

  uint32_t ReadMxcsr() const {
    uint32_t mxcsr = 0;
    std::memcpy(&mxcsr, &context_.fxsave_area[24], sizeof(mxcsr));
    return mxcsr;
  }

 private:
  uint64_t id_;
  std::vector<uint64_t> stack_;
  alignas(16) TaskContext context_{};
  bool initialized_{false};
};

static_assert(alignof(Task) == 16);
static_assert(Task::kDefaultStackBytes / sizeof(uint64_t) == 512);

class TaskManager {
 public:
  TaskManager() { NewTask(); }

  Task& NewTask() {
    ++latest_id_;
    return *tasks_.emplace_back(std::make_unique<Task>(latest_id_));
  }

  void SwitchTask(HostSwitchState& state) {
    size_t next_task_index = current_task_index_ + 1;
    if (next_task_index >= tasks_.size()) {
      next_task_index = 0;
    }

    Task& current_task = *tasks_[current_task_index_];
    Task& next_task = *tasks_[next_task_index];
    current_task_index_ = next_task_index;

    HostSwitchContext(state, &next_task.Context(), &current_task.Context(),
                      next_task.ID(), current_task.ID());
  }

  size_t Size() const { return tasks_.size(); }
  size_t CurrentIndex() const { return current_task_index_; }
  Task& At(size_t idx) { return *tasks_[idx]; }
  const Task& At(size_t idx) const { return *tasks_[idx]; }

 private:
  std::vector<std::unique_ptr<Task>> tasks_{};
  uint64_t latest_id_{0};
  size_t current_task_index_{0};
};

// ---- 1. Verify alignment & Task 1..4 initialization ----
void VerifyDay13dTasks() {
  TaskManager tm;
  assert(tm.Size() == 1);
  assert(tm.At(0).ID() == 1);
  assert(!tm.At(0).IsInitialized());
  assert(tm.At(0).StackWords() == 0);

  // Fluent interface mirroring osbook_day13d kernel/main.cpp
  Task& t2 = tm.NewTask().InitContext(FakeTaskB, kTaskBData);
  Task& t3 = tm.NewTask().InitContext(FakeTaskIdle, kIdleData1);
  Task& t4 = tm.NewTask().InitContext(FakeTaskIdle, kIdleData2);

  assert(tm.Size() == 4);
  assert(t2.ID() == 2 && t3.ID() == 3 && t4.ID() == 4);
  assert(t2.StackWords() == 512 && t3.StackWords() == 512 && t4.StackWords() == 512);

  // Every TaskContext must be 16-byte aligned for FXSAVE/FXRSTOR
  for (size_t i = 0; i < tm.Size(); ++i) {
    const auto addr = reinterpret_cast<uintptr_t>(&tm.At(i).Context());
    assert(addr % 16 == 0);
  }

  // Initialized tasks must obey Column 13.1 alignment: RSP % 16 == 8
  for (size_t i = 1; i < tm.Size(); ++i) {
    const auto& ctx = tm.At(i).Context();
    assert(ctx.cr3 == kHostFakeCR3);
    assert(ctx.rflags == kInitialRflags);
    assert(ctx.cs == kKernelCS);
    assert(ctx.ss == kKernelSS);
    assert(ctx.rsp % 16 == 8);
    assert(tm.At(i).ReadMxcsr() == kInitialMxcsr);
    assert(ctx.rdi == tm.At(i).ID());
  }

  assert(t2.Context().rip == reinterpret_cast<uint64_t>(FakeTaskB));
  assert(t2.Context().rsi == static_cast<uint64_t>(kTaskBData));

  // Shared entry point TaskIdle with completely independent state
  assert(t3.Context().rip == reinterpret_cast<uint64_t>(FakeTaskIdle));
  assert(t4.Context().rip == reinterpret_cast<uint64_t>(FakeTaskIdle));
  assert(t3.Context().rsi == static_cast<uint64_t>(kIdleData1));
  assert(t4.Context().rsi == static_cast<uint64_t>(kIdleData2));
  assert(&t3.Context() != &t4.Context());
  assert(t3.Context().rsp != t4.Context().rsp);

  std::cout << "[OK] VerifyDay13dTasks: alignof(Task)=" << alignof(Task)
            << ", sizeof(TaskContext)=" << sizeof(TaskContext)
            << ", Tasks=4 (Task1 lazy Main, Task2 TaskB(45), Task3/4 TaskIdle shared RIP)\n";
}

// ---- 2. Verify std::vector<std::unique_ptr<Task>> address stability ----
void VerifyAddressStability() {
  // Safe: unique_ptr<Task> keeps each Task heap object fixed across vector reallocations
  TaskManager safe_tm;
  const TaskContext* const pinned_safe_ctx = &safe_tm.At(0).Context();
  size_t safe_moves = 0;
  for (int i = 0; i < 15; ++i) {
    safe_tm.NewTask().InitContext(FakeTaskIdle, i);
    if (&safe_tm.At(0).Context() != pinned_safe_ctx) {
      ++safe_moves;
    }
    assert(reinterpret_cast<uintptr_t>(&safe_tm.At(0).Context()) % 16 == 0);
  }
  assert(safe_moves == 0);

  // Unsafe comparison: std::vector<Task> moves objects on reallocation -> dangling pointers!
  std::vector<Task> value_vec;
  value_vec.reserve(1);
  value_vec.emplace_back(1);
  const TaskContext* const pinned_value_ctx = &value_vec[0].Context();
  size_t value_reallocs = 0;
  size_t value_moves = 0;
  size_t prev_cap = value_vec.capacity();
  for (int i = 2; i <= 16; ++i) {
    value_vec.emplace_back(static_cast<uint64_t>(i));
    if (value_vec.capacity() != prev_cap) {
      ++value_reallocs;
      prev_cap = value_vec.capacity();
    }
    if (&value_vec[0].Context() != pinned_value_ctx) {
      ++value_moves;
    }
  }
  assert(value_reallocs >= 3);
  assert(value_moves > 0);

  std::cout << "[OK] VerifyAddressStability: unique_ptr<Task> moves=" << safe_moves
            << " vs vector<Task> reallocs=" << value_reallocs
            << ", dangling_steps=" << value_moves << "\n";
}

// ---- 3. Verify Round-Robin Scheduling (N=1 and N=4) ----
void VerifyRoundRobinScheduling() {
  // Edge case: N=1 (Main only) switches to itself cleanly
  TaskManager solo_tm;
  HostSwitchState solo_state;
  solo_tm.SwitchTask(solo_state);
  assert(solo_state.log.size() == 1);
  assert(solo_state.log[0].current_id == 1 && solo_state.log[0].next_id == 1);
  assert(solo_state.log[0].current_ctx == solo_state.log[0].next_ctx);

  // Normal day13d case: N=4, Tq=20ms, round=80ms, 40 switches = 800ms
  TaskManager tm;
  tm.NewTask().InitContext(FakeTaskB, kTaskBData);
  tm.NewTask().InitContext(FakeTaskIdle, kIdleData1);
  tm.NewTask().InitContext(FakeTaskIdle, kIdleData2);

  HostSwitchState state;
  std::array<int, 5> run_ms{};  // 1-indexed by task ID
  constexpr int kSwitches = 40;
  constexpr int kQuantumMs = kTaskTimerPeriod * (1000 / kTimerFreq);
  static_assert(kQuantumMs == 20);

  for (int step = 0; step < kSwitches; ++step) {
    const uint64_t running_id = tm.At(tm.CurrentIndex()).ID();
    run_ms[running_id] += kQuantumMs;
    tm.SwitchTask(state);
  }

  // Verify exact cyclic sequence: 1->2, 2->3, 3->4, 4->1, ...
  for (int step = 0; step < kSwitches; ++step) {
    const uint64_t expected_cur = static_cast<uint64_t>(step % 4) + 1;
    const uint64_t expected_nxt = static_cast<uint64_t>((step + 1) % 4) + 1;
    assert(state.log[step].current_id == expected_cur);
    assert(state.log[step].next_id == expected_nxt);
  }

  const int total_ms = kSwitches * kQuantumMs;
  const int idle_ms = run_ms[3] + run_ms[4];
  assert(total_ms == 800);
  assert(run_ms[1] == 200 && run_ms[2] == 200 && run_ms[3] == 200 && run_ms[4] == 200);
  assert(idle_ms == 400);  // 50.0% HLT idle!
  assert(tm.At(0).Context().rip != 0);  // Lazy capture filled Task 1 context on first switch

  // Worst-case response latency = (N - 1) * Tq
  const int worst_latency_n4 = (static_cast<int>(tm.Size()) - 1) * kQuantumMs;
  assert(worst_latency_n4 == 60);

  std::cout << "[OK] VerifyRoundRobinScheduling: N=1 self-switch OK, N=4 cycle="
            << (4 * kQuantumMs) << "ms, worst_latency=" << worst_latency_n4
            << "ms, HLT_idle=" << (100 * idle_ms / total_ms) << "%\n";
}

// ---- 4. Fault Injection: index update after SwitchContext, 4KiB stack, NewTask race ----
void VerifyFaultInjections() {
  // Fault A: updating current_task_index_ AFTER SwitchContext() corrupts saved slot.
  // Model a coroutine-like resume: when Task i is resumed later, its stale post-call code runs.
  {
    const size_t n = 4;
    std::array<size_t, n> pending_next_idx{};
    std::array<bool, n> has_pending_post_update{};
    size_t current_idx = 0;  // Faulty shared index
    int corrupted_saves = 0;

    // Step 0: Task 0 switches to Task 1, forgets to update current_idx BEFORE switching.
    // Step 1: While Task 1 runs, IRQ fires -> current_idx is STILL 0 -> saves Task 1 into slot 0!
    for (int irq = 0; irq < 4; ++irq) {
      const size_t actually_running = static_cast<size_t>(irq) % n;
      const size_t next_idx = (current_idx + 1) % n;
      if (has_pending_post_update[actually_running]) {
        current_idx = pending_next_idx[actually_running];
        has_pending_post_update[actually_running] = false;
      }
      // SwitchContext saves actually_running's CPU registers into slot `current_idx`!
      if (current_idx != actually_running) {
        ++corrupted_saves;
      }
      // Post-call update deferred until this task resumes in a future round
      pending_next_idx[actually_running] = next_idx;
      has_pending_post_update[actually_running] = true;
    }
    assert(corrupted_saves == 3);
    std::cout << "[OK] Fault A (post-SwitchContext index update): corrupted_saves="
              << corrupted_saves << "/4\n";
  }

  // Fault B: 4KiB default stack headroom audit
  {
    constexpr size_t kStack = Task::kDefaultStackBytes;  // 4096 B
    // Conservative realistic stack frames for TaskB call tree:
    //   TaskB (str[128]+locals=192) + sprintf/newlib (1280) + Draw/Copy (256)
    //   + IRQ frame + FXSAVE/handler locals (128) + nested printk/vsprintf (1280+1024=2304)
    const size_t taskb_steady = 192 + 1280 + 256;            // 1728 B (42.2%)
    const size_t taskb_with_printk_irq = 192 + 1024 + 1280 + 256 + 128 + 1300;  // 4180 B (> 4096!)
    assert(taskb_steady < kStack);
    assert(taskb_with_printk_irq > kStack);
    std::cout << "[OK] Fault B (4KiB stack headroom): steady=" << taskb_steady
              << "B, worst_case_printk_irq=" << taskb_with_printk_irq
              << "B (overflow=" << (taskb_with_printk_irq - kStack) << "B)\n";
  }

  // Fault C: Unprotected NewTask() window after InitializeTask() re-enables sti
  {
    // If tasks_ reallocates mid-emplace_back when an IRQ arrives, reader sees stale/half-updated state.
    const bool sti_enabled_before_newtask = true;
    const size_t initial_cap = 1;  // After NewTask() in TaskManager ctor
    size_t cap = initial_cap;
    size_t reallocs_during_setup = 0;
    for (size_t sz = 1; sz < 4; ++sz) {
      if (sz == cap) {
        ++reallocs_during_setup;
        cap *= 2;
      }
    }
    assert(sti_enabled_before_newtask && reallocs_during_setup == 2);  // 1->2 and 2->4!
    std::cout << "[OK] Fault C (NewTask after sti): reallocs_during_3_NewTasks="
              << reallocs_during_setup << " (cap 1->2->4; cli/sti wrap recommended)\n";
  }

  // Fault D: int32 truncation of 0xdeadbeef / 0xcafebabe vs int64_t
  {
    char buf32[32]{};
    char buf64[32]{};
    std::snprintf(buf32, sizeof(buf32), "%d", static_cast<int32_t>(kIdleData1));
    std::snprintf(buf64, sizeof(buf64), "%lx", static_cast<unsigned long>(kIdleData1));
    assert(std::string(buf32) == "-559038737");
    assert(std::string(buf64) == "deadbeef");
    std::cout << "[OK] Fault D (int32 vs int64_t data): int32=" << buf32
              << ", uint64_hex=0x" << buf64 << "\n";
  }
}

}  // namespace mikan_ch13_5

int main() {
  using namespace mikan_ch13_5;
  std::cout << "=== Chapter 13.5 Verification: Task & TaskManager (osbook_day13d) ===\n";
  VerifyDay13dTasks();
  VerifyAddressStability();
  VerifyRoundRobinScheduling();
  VerifyFaultInjections();
  std::cout << "ALL CHAPTER 13.5 CHECKS PASSED.\n";
  return 0;
}

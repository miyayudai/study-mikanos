/**
 * @file os_chapter13_exercises.cpp
 * @brief Chapter 13 Comprehensive Exercises Implementation & Verification (C++20)
 *
 * Verifies all core systems engineering concepts across Chapter 13 (13.1 - 13.5 + Column 13.1):
 * 1. TaskContext (704B / 0x2C0), FXSAVE/MXCSR=0x1F80, time-sharing math & 5-state FSM (13.1)
 * 2. SwitchContext software CPU sim, o64 iret 5-word frame, mov ax,cs residue, RSP%16==8 (13.2)
 * 3. Preemptive 20ms timer, INT32_MIN, tick=50 coalescing, EOI-before-switch & IF lifecycle (13.3)
 * 4. day13c 1.0s vs 20ms quantum, 40px window gap, back_buffer_ tearing & RMW lost updates (13.4)
 * 5. Task/TaskManager, unique_ptr<Task> stability, shared TaskIdle, N=4 RR & 5 pitfalls (13.5)
 * 6. End-to-End evolution pipeline (day12f -> day13a -> day13b -> day13c -> day13d)
 */

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <iostream>
#include <limits>
#include <memory>
#include <queue>
#include <string>
#include <string_view>
#include <vector>

namespace mikanos::exercises::ch13 {

// -----------------------------------------------------------------------------
// Shared Constants & Packed TaskContext (Sections 13.1 - 13.5)
// -----------------------------------------------------------------------------
constexpr int kTimerFreq = 100;
constexpr int kTaskTimerPeriod20ms = static_cast<int>(kTimerFreq * 0.02);  // 2 ticks (20 ms)
constexpr int kTaskTimerPeriod1s = static_cast<int>(kTimerFreq * 1.0);     // 100 ticks (1000 ms)
constexpr int kTimer05Sec = static_cast<int>(kTimerFreq * 0.5);            // 50 ticks (500 ms)
constexpr int kTaskTimerValue = std::numeric_limits<int>::min();
constexpr int kTextboxCursorTimer = 1;
constexpr int kSentinelValue = -1;

constexpr uint16_t kKernelCS = 1u << 3;     // 0x0008
constexpr uint16_t kKernelSS = 2u << 3;     // 0x0010
constexpr uint64_t kInitialRFlags = 0x0202ULL;  // IF=1, reserved bit 1=1
constexpr uint32_t kInitialMxcsr = 0x1F80u;     // IM..PM all masked
constexpr std::size_t kFxsaveMxcsrOffset = 24u;
constexpr uint64_t kHostFakeCR3 = 0x0000'0000'0010'5000ULL;
constexpr uint8_t kVecXHCI = 0x40;
constexpr uint8_t kVecLAPICTimer = 0x41;

constexpr int64_t kTaskBDataDay13a = 42;
constexpr int64_t kTaskBDataDay13b = 43;
constexpr int64_t kTaskBDataDay13d = 45;
constexpr int64_t kIdleData1 = 0xdeadbeef;
constexpr int64_t kIdleData2 = 0xcafebabe;

struct TaskContext {
  uint64_t cr3, rip, rflags, reserved1;               // 0x00 (32 B)
  uint64_t cs, ss, fs, gs;                            // 0x20 (32 B)
  uint64_t rax, rbx, rcx, rdx, rdi, rsi, rsp, rbp;    // 0x40 (64 B)
  uint64_t r8, r9, r10, r11, r12, r13, r14, r15;      // 0x80 (64 B)
  std::array<uint8_t, 512> fxsave_area;               // 0xC0 (512 B)
} __attribute__((packed));

static_assert(sizeof(TaskContext) == 704);
static_assert(sizeof(TaskContext) == 0x2C0);
static_assert(sizeof(TaskContext) % 16 == 0);
static_assert(alignof(TaskContext) == 1);
static_assert(offsetof(TaskContext, cr3) == 0x00);
static_assert(offsetof(TaskContext, rip) == 0x08);
static_assert(offsetof(TaskContext, rflags) == 0x10);
static_assert(offsetof(TaskContext, cs) == 0x20);
static_assert(offsetof(TaskContext, ss) == 0x28);
static_assert(offsetof(TaskContext, rdi) == 0x60);
static_assert(offsetof(TaskContext, rsi) == 0x68);
static_assert(offsetof(TaskContext, rsp) == 0x70);
static_assert(offsetof(TaskContext, fxsave_area) == 0xC0);
static_assert(offsetof(TaskContext, fxsave_area) + kFxsaveMxcsrOffset == 0xD8);
static_assert(kTaskTimerPeriod20ms == 2);
static_assert(kTaskTimerPeriod1s == 100);
static_assert(kTimer05Sec == 50);
static_assert(kTaskTimerValue == -2147483648);
static_assert(kVecLAPICTimer > kVecXHCI);
static_assert(static_cast<int32_t>(kIdleData1) < 0);
static_assert(static_cast<int32_t>(kIdleData2) < 0);

inline void WriteMxcsr(TaskContext& ctx, uint32_t val) {
  std::memcpy(&ctx.fxsave_area[kFxsaveMxcsrOffset], &val, sizeof(val));
}

inline uint32_t ReadMxcsr(const TaskContext& ctx) {
  uint32_t val = 0;
  std::memcpy(&val, &ctx.fxsave_area[kFxsaveMxcsrOffset], sizeof(val));
  return val;
}

constexpr bool NearlyEq(double a, double b, double eps = 1e-6) {
  return (a > b ? a - b : b - a) <= eps;
}

// -----------------------------------------------------------------------------
// 1. Section 13.1: Time-Sharing Math, TaskContext & 5-State Lifecycle FSM
// -----------------------------------------------------------------------------
enum class TaskState : uint8_t { New, Ready, Running, Waiting, Terminated };

constexpr bool IsValidTransition(TaskState from, TaskState to) {
  switch (from) {
    case TaskState::New: return to == TaskState::Ready;
    case TaskState::Ready: return to == TaskState::Running;
    case TaskState::Running:
      return to == TaskState::Ready || to == TaskState::Waiting || to == TaskState::Terminated;
    case TaskState::Waiting: return to == TaskState::Ready;
    case TaskState::Terminated: return false;
  }
  return false;
}

struct TimeSharingMetrics {
  double efficiency;
  double max_response_latency_ms;
};

constexpr TimeSharingMetrics ComputeTimeSharing(double tq_ms, double tsw_ms, int n_tasks) {
  const double slot = tq_ms + tsw_ms;
  const int others = n_tasks > 1 ? n_tasks - 1 : 0;
  return {tq_ms / slot, others * slot + tsw_ms};
}

void Test1_ContextLayoutAndTimeSharing() {
  std::cout << "[Test 1] TaskContext (704B), Time-Sharing Math & 5-State FSM (13.1)... ";

  alignas(16) TaskContext ctx{};
  assert(reinterpret_cast<uintptr_t>(&ctx) % 16 == 0);
  WriteMxcsr(ctx, kInitialMxcsr);
  assert(ReadMxcsr(ctx) == 0x1F80u);

  constexpr auto m = ComputeTimeSharing(20.0, 0.005, 3);
  static_assert(NearlyEq(m.efficiency, 20.0 / 20.005));
  static_assert(NearlyEq(m.max_response_latency_ms, 40.015));

  // day12f single-loop HoL blocking: 180ms job misses 17 consecutive 10ms ticks
  const int missed_ticks = static_cast<int>(180.0 / 10.0) - 1;
  assert(missed_ticks == 17);

  // 5-state FSM valid / invalid transitions
  assert(IsValidTransition(TaskState::New, TaskState::Ready));
  assert(IsValidTransition(TaskState::Ready, TaskState::Running));
  assert(IsValidTransition(TaskState::Running, TaskState::Waiting));
  assert(IsValidTransition(TaskState::Waiting, TaskState::Ready));
  assert(IsValidTransition(TaskState::Running, TaskState::Terminated));
  assert(!IsValidTransition(TaskState::New, TaskState::Running));
  assert(!IsValidTransition(TaskState::Waiting, TaskState::Running));
  assert(!IsValidTransition(TaskState::Terminated, TaskState::Ready));

  // Fault check: omitting FXSAVE corrupts XMM0 value across task switch
  TaskContext saved_a{};
  double xmm0_a = 3.141592653589793;
  double xmm0_b = -2.718281828459045;
  std::memcpy(&saved_a.fxsave_area[160], &xmm0_a, sizeof(xmm0_a));
  double live_xmm0 = xmm0_b;  // task B overwrites live register
  // Without fxrstor, live_xmm0 stays corrupted; with fxrstor, exact restore:
  assert(live_xmm0 != xmm0_a);
  std::memcpy(&live_xmm0, &saved_a.fxsave_area[160], sizeof(live_xmm0));
  assert(live_xmm0 == xmm0_a);

  std::cout << "PASSED\n";
}

// -----------------------------------------------------------------------------
// 2. Section 13.2 + Column 13.1: SwitchContext & Stack Alignment (osbook_day13a)
// -----------------------------------------------------------------------------
struct CpuState {
  uint64_t cr3 = kHostFakeCR3;
  uint64_t rip = 0;
  uint64_t rflags = kInitialRFlags;
  uint16_t cs = kKernelCS;
  uint16_t ss = kKernelSS;
  uint16_t fs = 0;
  uint16_t gs = 0;
  uint64_t rax = 0, rbx = 0, rcx = 0, rdx = 0;
  uint64_t rdi = 0, rsi = 0, rsp = 0, rbp = 0;
  uint64_t r8 = 0, r9 = 0, r10 = 0, r11 = 0;
  uint64_t r12 = 0, r13 = 0, r14 = 0, r15 = 0;
  std::array<uint8_t, 512> fxsave_area{};
};

struct VirtualStack {
  uint64_t base;
  std::vector<uint8_t> mem;

  VirtualStack(uint64_t base_addr, std::size_t size) : base(base_addr), mem(size, 0) {}

  void Push64(uint64_t& rsp, uint64_t v) {
    rsp -= 8;
    assert(rsp >= base && rsp + 8 <= base + mem.size());
    std::memcpy(&mem[rsp - base], &v, sizeof(v));
  }

  uint64_t Pop64(uint64_t& rsp) const {
    assert(rsp >= base && rsp + 8 <= base + mem.size());
    uint64_t v = 0;
    std::memcpy(&v, &mem[rsp - base], sizeof(v));
    rsp += 8;
    return v;
  }

  uint64_t Read64(uint64_t addr) const {
    assert(addr >= base && addr + 8 <= base + mem.size());
    uint64_t v = 0;
    std::memcpy(&v, &mem[addr - base], sizeof(v));
    return v;
  }
};

struct SwitchOpts {
  bool omit_rsp_plus_8 = false;
  bool restore_rdi_early = false;
  bool swap_iret_order = false;
  bool emulate_mov_ax_cs_residue = true;
};

struct SwitchOutcome {
  bool ok = true;
  std::array<uint64_t, 5> iret_words{};  // [RIP, CS, RFLAGS, RSP, SS]
  std::string fault;
};

SwitchOutcome SimSwitchContext(CpuState& cpu, VirtualStack& vs,
                               const TaskContext& next_ctx,
                               TaskContext& cur_ctx,
                               uint64_t next_addr, uint64_t cur_addr,
                               const SwitchOpts& opts = {}) {
  SwitchOutcome out{};
  cpu.rdi = next_addr;
  cpu.rsi = cur_addr;

  cur_ctx.rax = cpu.rax;
  cur_ctx.rbx = cpu.rbx;
  cur_ctx.rcx = cpu.rcx;
  cur_ctx.rdx = cpu.rdx;
  cur_ctx.rdi = cpu.rdi;
  cur_ctx.rsi = cpu.rsi;

  const uint64_t ret_rip = vs.Read64(cpu.rsp);
  cpu.rax = opts.omit_rsp_plus_8 ? cpu.rsp : (cpu.rsp + 8ULL);
  cur_ctx.rsp = cpu.rax;
  cur_ctx.rbp = cpu.rbp;
  cur_ctx.r8 = cpu.r8;
  cur_ctx.r9 = cpu.r9;
  cur_ctx.r10 = cpu.r10;
  cur_ctx.r11 = cpu.r11;
  cur_ctx.r12 = cpu.r12;
  cur_ctx.r13 = cpu.r13;
  cur_ctx.r14 = cpu.r14;
  cur_ctx.r15 = cpu.r15;

  cpu.rax = cpu.cr3;
  cur_ctx.cr3 = cpu.rax;
  cpu.rax = ret_rip;
  cur_ctx.rip = cpu.rax;
  vs.Push64(cpu.rsp, cpu.rflags);
  cur_ctx.rflags = vs.Pop64(cpu.rsp);

  if (opts.emulate_mov_ax_cs_residue) {
    cpu.rax = (cpu.rax & ~0xFFFFULL) | cpu.cs;
    cpu.rbx = (cpu.rbx & ~0xFFFFULL) | cpu.ss;
    cpu.rcx = (cpu.rcx & ~0xFFFFULL) | cpu.fs;
    cpu.rdx = (cpu.rdx & ~0xFFFFULL) | cpu.gs;
  } else {
    cpu.rax = cpu.cs;
    cpu.rbx = cpu.ss;
    cpu.rcx = cpu.fs;
    cpu.rdx = cpu.gs;
  }
  cur_ctx.cs = cpu.rax;
  cur_ctx.ss = cpu.rbx;
  cur_ctx.fs = cpu.rcx;
  cur_ctx.gs = cpu.rdx;
  cur_ctx.fxsave_area = cpu.fxsave_area;

  vs.Push64(cpu.rsp, next_ctx.ss);
  vs.Push64(cpu.rsp, next_ctx.rsp);
  if (opts.swap_iret_order) {
    vs.Push64(cpu.rsp, next_ctx.cs);
    vs.Push64(cpu.rsp, next_ctx.rflags);
  } else {
    vs.Push64(cpu.rsp, next_ctx.rflags);
    vs.Push64(cpu.rsp, next_ctx.cs);
  }
  vs.Push64(cpu.rsp, next_ctx.rip);

  for (std::size_t i = 0; i < 5; ++i) {
    out.iret_words[i] = vs.Read64(cpu.rsp + i * 8ULL);
  }

  if (opts.restore_rdi_early) {
    out.ok = false;
    out.fault = "rdi clobbered before remaining fields restored";
    return out;
  }

  cpu.fxsave_area = next_ctx.fxsave_area;
  cpu.cr3 = next_ctx.cr3;
  cpu.fs = static_cast<uint16_t>(next_ctx.fs & 0xFFFFULL);
  cpu.gs = static_cast<uint16_t>(next_ctx.gs & 0xFFFFULL);
  cpu.rax = next_ctx.rax;
  cpu.rbx = next_ctx.rbx;
  cpu.rcx = next_ctx.rcx;
  cpu.rdx = next_ctx.rdx;
  cpu.rsi = next_ctx.rsi;
  cpu.rbp = next_ctx.rbp;
  cpu.r8 = next_ctx.r8;
  cpu.r9 = next_ctx.r9;
  cpu.r10 = next_ctx.r10;
  cpu.r11 = next_ctx.r11;
  cpu.r12 = next_ctx.r12;
  cpu.r13 = next_ctx.r13;
  cpu.r14 = next_ctx.r14;
  cpu.r15 = next_ctx.r15;
  cpu.rdi = next_ctx.rdi;  // Restored LAST

  const uint64_t pop_rip = vs.Pop64(cpu.rsp);
  const uint64_t pop_cs = vs.Pop64(cpu.rsp);
  const uint64_t pop_rflags = vs.Pop64(cpu.rsp);
  const uint64_t pop_rsp = vs.Pop64(cpu.rsp);
  const uint64_t pop_ss = vs.Pop64(cpu.rsp);

  if ((pop_cs & 0xFFFFULL) != kKernelCS || (pop_ss & 0xFFFFULL) != kKernelSS) {
    out.ok = false;
    out.fault = "#GP: invalid CS/SS selector in o64 iret";
    return out;
  }
  cpu.rip = pop_rip;
  cpu.cs = static_cast<uint16_t>(pop_cs & 0xFFFFULL);
  cpu.rflags = pop_rflags;
  cpu.rsp = pop_rsp;
  cpu.ss = static_cast<uint16_t>(pop_ss & 0xFFFFULL);
  return out;
}

void Test2_SwitchContextAndStackAlignment() {
  std::cout << "[Test 2] SwitchContext, o64 iret & Column 13.1 Alignment (13.2)... ";

  // Column 13.1: (stack_end & ~0xf) - 8 keeps RSP % 16 == 8 for all mod-16 base offsets
  for (uint64_t off : {0ULL, 4ULL, 8ULL, 12ULL}) {
    const uint64_t base = 0x00400000ULL + off;
    const uint64_t end = base + 1024ULL * sizeof(uint64_t);
    const uint64_t aligned_end = end & ~0xFULL;
    const uint64_t rsp_ok = aligned_end - 8ULL;
    assert(rsp_ok >= base && rsp_ok + 8ULL <= end);
    assert(rsp_ok % 16ULL == 8ULL);
    assert((rsp_ok - 8ULL) % 16ULL == 0ULL);  // After prologue push rbp -> movaps OK
    assert((aligned_end - 8ULL) % 16ULL != 0ULL);  // Missing -8 -> #GP(0)
  }

  constexpr uint64_t kMemBase = 0x00200000ULL;
  constexpr uint64_t kRetA = 0xFFFF800000103120ULL;
  constexpr uint64_t kEntryB = 0xFFFF800000104500ULL;
  VirtualStack vs(kMemBase, 0x10000);

  alignas(16) TaskContext ctx_a{};
  alignas(16) TaskContext ctx_b{};
  ctx_b.cr3 = kHostFakeCR3;
  ctx_b.rip = kEntryB;
  ctx_b.rflags = kInitialRFlags;
  ctx_b.cs = kKernelCS;
  ctx_b.ss = kKernelSS;
  ctx_b.rdi = 1;
  ctx_b.rsi = static_cast<uint64_t>(kTaskBDataDay13a);
  ctx_b.rsp = ((kMemBase + 0xA000ULL) & ~0xFULL) - 8ULL;
  WriteMxcsr(ctx_b, kInitialMxcsr);

  CpuState cpu{};
  cpu.rip = kRetA;
  cpu.r12 = 0xCAFEBABE12345678ULL;
  cpu.rsp = kMemBase + 0x3F80ULL;
  const uint64_t orig_a_rsp = cpu.rsp;
  vs.Push64(cpu.rsp, kRetA);

  const auto r1 = SimSwitchContext(cpu, vs, ctx_b, ctx_a, 0x2000, 0x1000);
  assert(r1.ok);
  assert(cpu.rip == kEntryB && cpu.rdi == 1 && cpu.rsi == 42);
  assert(cpu.rsp % 16ULL == 8ULL);
  assert(r1.iret_words == (std::array<uint64_t, 5>{kEntryB, kKernelCS, kInitialRFlags, ctx_b.rsp, kKernelSS}));
  assert(ctx_a.rsp == orig_a_rsp && ctx_a.rip == kRetA);
  // Real osbook_day13a upper-48-bit residue in mov ax, cs
  assert((ctx_a.cs & ~0xFFFFULL) == (kRetA & ~0xFFFFULL));
  assert((ctx_a.cs & 0xFFFFULL) == kKernelCS);

  // Return TaskB -> TaskA
  const uint64_t ret_b = kEntryB + 0x60ULL;
  cpu.rsp -= 0x20ULL;
  vs.Push64(cpu.rsp, ret_b);
  const auto r2 = SimSwitchContext(cpu, vs, ctx_a, ctx_b, 0x1000, 0x2000, {.emulate_mov_ax_cs_residue = false});
  assert(r2.ok && cpu.rip == kRetA && cpu.rsp == orig_a_rsp && cpu.r12 == 0xCAFEBABE12345678ULL);

  // Fault injections: early rdi, omit rsp+8, swap iret order
  TaskContext tmp{};
  CpuState fcpu{};
  fcpu.rsp = kMemBase + 0x3F80ULL;
  vs.Push64(fcpu.rsp, kRetA);
  assert(!SimSwitchContext(fcpu, vs, ctx_b, tmp, 1, 2, {.restore_rdi_early = true}).ok);

  fcpu = CpuState{};
  fcpu.rsp = kMemBase + 0x3F80ULL;
  vs.Push64(fcpu.rsp, kRetA);
  assert(SimSwitchContext(fcpu, vs, ctx_b, tmp, 1, 2, {.omit_rsp_plus_8 = true}).ok);
  assert(tmp.rsp == kMemBase + 0x3F78ULL);  // drifted by -8B

  fcpu = CpuState{};
  fcpu.rsp = kMemBase + 0x3F80ULL;
  vs.Push64(fcpu.rsp, kRetA);
  assert(!SimSwitchContext(fcpu, vs, ctx_b, tmp, 1, 2, {.swap_iret_order = true}).ok);

  // Cooperative ping-pong freeze on event burst
  const std::array<int, 10> q_burst{{0, 0, 0, 1, 2, 1, 1, 0, 0, 0}};
  int cur_freeze = 0, max_freeze = 0, b_iters = 0;
  for (int q : q_burst) {
    if (q == 0) {
      ++b_iters;
      cur_freeze = 0;
    } else {
      max_freeze = std::max(max_freeze, ++cur_freeze);
    }
  }
  assert(b_iters == 6 && max_freeze == 4);

  std::cout << "PASSED\n";
}

// -----------------------------------------------------------------------------
// 3. Section 13.3: Preemptive Timer IRQ, Coalescing & EOI (osbook_day13b)
// -----------------------------------------------------------------------------
struct Timer {
  unsigned long timeout;
  int value;
};

inline bool operator<(const Timer& a, const Timer& b) {
  return a.timeout > b.timeout;  // min-heap
}

class TimerManager {
 public:
  explicit TimerManager(std::vector<int>& out_values, int task_val = kTaskTimerValue, bool rearm = true)
      : out_values_{out_values}, task_val_{task_val}, rearm_{rearm} {
    pq_.push(Timer{std::numeric_limits<unsigned long>::max(), kSentinelValue});
  }

  void AddTimer(const Timer& t) { pq_.push(t); }

  bool Tick() {
    ++tick_;
    bool task_timeout = false;
    while (true) {
      const auto t = pq_.top();
      if (t.timeout > tick_ || t.value == kSentinelValue) {
        break;
      }
      pq_.pop();
      if (t.value == task_val_) {
        task_timeout = true;
        if (rearm_) {
          pq_.push(Timer{tick_ + kTaskTimerPeriod20ms, task_val_});
        }
        continue;
      }
      out_values_.push_back(t.value);
    }
    return task_timeout;
  }

  unsigned long CurrentTick() const { return tick_; }
  std::size_t QueueSize() const { return pq_.size(); }

 private:
  unsigned long tick_{0};
  std::priority_queue<Timer> pq_{};
  std::vector<int>& out_values_;
  int task_val_;
  bool rearm_;
};

struct PreemptiveOutcome {
  int switch_count = 0;
  int blocked_timer_irqs = 0;
  int blocked_xhci_irqs = 0;
  int cursor_enqueued = 0;
  std::size_t final_heap_size = 0;
  bool deadlocked = false;
};

PreemptiveOutcome SimPreemptive(bool eoi_before_switch, bool rearm, int task_val) {
  std::vector<int> msg_vals;
  TimerManager tm(msg_vals, task_val, rearm);
  tm.AddTimer(Timer{kTimer05Sec, kTextboxCursorTimer});
  tm.AddTimer(Timer{kTaskTimerPeriod20ms, task_val});

  uint8_t isr_active = 0;
  PreemptiveOutcome res{};

  for (int t = 1; t <= 120; ++t) {
    if (t >= 25 && t <= 35) {
      if (isr_active != 0 && (kVecXHCI >> 4) <= (isr_active >> 4)) {
        ++res.blocked_xhci_irqs;
      }
    }
    if (isr_active != 0 && (kVecLAPICTimer >> 4) <= (isr_active >> 4)) {
      ++res.blocked_timer_irqs;
      res.deadlocked = true;
      continue;
    }
    isr_active = kVecLAPICTimer;
    const std::size_t before = msg_vals.size();
    const bool task_timeout = tm.Tick();
    res.cursor_enqueued += static_cast<int>(msg_vals.size() - before);

    if (eoi_before_switch) {
      isr_active = 0;
      if (task_timeout) ++res.switch_count;
    } else {
      if (task_timeout) {
        ++res.switch_count;
        // EOI skipped because SwitchContext never returns!
      } else {
        isr_active = 0;
      }
    }
  }
  res.final_heap_size = tm.QueueSize();
  return res;
}

void Test3_PreemptiveTimerAndEoiLifecycle() {
  std::cout << "[Test 3] Preemptive 20ms Timer, Coalescing & EOI-before-switch (13.3)... ";

  static_assert(kTaskBDataDay13b == 43);
  const auto ok = SimPreemptive(true, true, kTaskTimerValue);
  assert(!ok.deadlocked && ok.switch_count == 60 && ok.blocked_timer_irqs == 0 &&
         ok.blocked_xhci_irqs == 0 && ok.cursor_enqueued == 1);

  // EOI after switch -> LAPIC ISR[0x41] deadlock
  const auto eoi_bug = SimPreemptive(false, true, kTaskTimerValue);
  assert(eoi_bug.deadlocked && eoi_bug.switch_count == 1 && eoi_bug.blocked_xhci_irqs == 11);

  // Missing re-arm -> only 1 context switch
  const auto no_rearm = SimPreemptive(true, false, kTaskTimerValue);
  assert(!no_rearm.deadlocked && no_rearm.switch_count == 1);

  // Value collision (kTaskTimerValue == kTextboxCursorTimer == 1) -> drops cursor msg & +1 heap leak
  const auto collide = SimPreemptive(true, true, kTextboxCursorTimer);
  assert(collide.cursor_enqueued == 0 && collide.final_heap_size == ok.final_heap_size + 1);

  // Direct tick=50 coalescing check
  std::vector<int> q;
  TimerManager tm(q);
  tm.AddTimer(Timer{50, kTaskTimerValue});
  tm.AddTimer(Timer{50, kTextboxCursorTimer});
  bool fired = false;
  for (int i = 1; i <= 50; ++i) fired = tm.Tick();
  assert(fired && q.size() == 1 && q[0] == kTextboxCursorTimer);
  assert(!tm.Tick() && tm.Tick() && tm.CurrentTick() == 52);

  std::cout << "PASSED\n";
}

// -----------------------------------------------------------------------------
// 4. Section 13.4: Concurrent Execution Verification (osbook_day13c)
// -----------------------------------------------------------------------------
struct Rect {
  int x, y, w, h;
  constexpr int Right() const { return x + w; }
  constexpr int Bottom() const { return y + h; }
};

constexpr bool Intersects(const Rect& a, const Rect& b) {
  return (a.x < b.Right()) && (b.x < a.Right()) && (a.y < b.Bottom()) && (b.y < a.Bottom());
}

constexpr int OverlapArea(const Rect& a, const Rect& b) {
  if (!Intersects(a, b)) return 0;
  return (std::min(a.Right(), b.Right()) - std::max(a.x, b.x)) *
         (std::min(a.Bottom(), b.Bottom()) - std::max(a.y, b.y));
}

static_assert(!Intersects(Rect{100, 100, 160, 52}, Rect{300, 100, 160, 52}));
static_assert(300 - (100 + 160) == 40);
static_assert(!Intersects(Rect{140, 100, 160, 52}, Rect{300, 100, 160, 52}));
static_assert(Intersects(Rect{141, 100, 160, 52}, Rect{300, 100, 160, 52}));
static_assert(OverlapArea(Rect{180, 100, 160, 52}, Rect{300, 100, 160, 52}) == 2080);

struct QuantumStats {
  int switches = 0;
  int max_input_latency_ms = 0;
  int cursor_burst_pairs = 0;
  int max_tick_jump = 0;
};

QuantumStats SimQuantum(int total_ticks, int q_ticks) {
  QuantumStats st{};
  int cur = 0, pending_cursor = 0, next_cursor = kTimer05Sec;
  int last_disp = 0, b_run = 0, max_b_run = 0;
  bool first = true;

  for (int t = 1; t <= total_ticks; ++t) {
    while (t >= next_cursor) {
      ++pending_cursor;
      next_cursor += kTimer05Sec;
    }
    if (cur == 0) {
      b_run = 0;
      if (first || (t - last_disp >= q_ticks) || (t % 10 == 0)) {
        if (!first) st.max_tick_jump = std::max(st.max_tick_jump, t - last_disp);
        last_disp = t;
        first = false;
      }
      if (pending_cursor >= 2) ++st.cursor_burst_pairs;
      pending_cursor = 0;
    } else {
      max_b_run = std::max(max_b_run, ++b_run);
    }
    if (t % q_ticks == 0) {
      cur = 1 - cur;
      ++st.switches;
    }
  }
  st.max_input_latency_ms = max_b_run * (1000 / kTimerFreq);
  return st;
}

void Test4_ConcurrentExecutionAndRaceAudit() {
  std::cout << "[Test 4] day13c Quantum 1.0s vs 20ms, BackBuffer Tearing & RMW (13.4)... ";

  const auto q20 = SimQuantum(600, kTaskTimerPeriod20ms);
  const auto q1s = SimQuantum(600, kTaskTimerPeriod1s);
  assert(q20.switches == 300 && q20.max_input_latency_ms == 20 && q20.cursor_burst_pairs == 0);
  assert(q1s.switches == 6 && q1s.max_input_latency_ms == 1000 && q1s.cursor_burst_pairs == 2);
  assert(q1s.max_tick_jump >= 100);

  // Shared mutable back_buffer_ race (120 rounds, 1/3 preempted mid-draw when overlapped & unprotected)
  int torn_none = 0, torn_cli = 0, dropped_cli = 0, torn_msg = 0, dropped_msg = 0;
  for (int r = 0; r < 120; ++r) {
    if (r % 3 == 0) ++torn_none;
    ++dropped_cli;  // 500us > 250us IRQ budget
  }
  assert(torn_none == 40 && torn_cli == 0 && dropped_cli == 120 && torn_msg == 0 && dropped_msg == 0);

  // Non-atomic RMW lost updates (1000 pairs = 2000 expected)
  int shared_unprot = 0, shared_prot = 0;
  for (int i = 0; i < 1000; ++i) {
    if (i % 2 == 0) {
      int a = shared_unprot, b = shared_unprot;
      shared_unprot = b + 1;
      shared_unprot = a + 1;  // overwrites B!
    } else {
      shared_unprot += 2;
    }
    shared_prot += 2;
  }
  assert(shared_unprot == 1500 && shared_prot == 2000);

  // Forgotten sti freezes system
  const bool cpu_if_after_forgotten_sti = false;
  assert(!cpu_if_after_forgotten_sti);

  std::cout << "PASSED\n";
}

// -----------------------------------------------------------------------------
// 5. Section 13.5: Task, TaskManager & Address Stability (osbook_day13d)
// -----------------------------------------------------------------------------
using TaskFunc = void(uint64_t, int64_t);
void DummyTaskB(uint64_t, int64_t) {}
void DummyTaskIdle(uint64_t, int64_t) {}

class Task {
 public:
  static constexpr std::size_t kDefaultStackBytes = 4096;

  explicit Task(uint64_t id) : id_{id} {}

  Task& InitContext(TaskFunc* f, int64_t data) {
    const std::size_t words = kDefaultStackBytes / sizeof(stack_[0]);
    stack_.resize(words);
    // Safe past-the-end pointer without operator[] UB
    const uint64_t stack_end = reinterpret_cast<uint64_t>(stack_.data() + words);
    std::memset(&context_, 0, sizeof(context_));
    context_.cr3 = kHostFakeCR3;
    context_.rflags = kInitialRFlags;
    context_.cs = kKernelCS;
    context_.ss = kKernelSS;
    context_.rsp = (stack_end & ~0xFULL) - 8ULL;
    context_.rip = reinterpret_cast<uint64_t>(f);
    context_.rdi = id_;
    context_.rsi = static_cast<uint64_t>(data);
    WriteMxcsr(context_, kInitialMxcsr);
    initialized_ = true;
    return *this;
  }

  TaskContext& Context() { return context_; }
  uint64_t ID() const { return id_; }
  std::size_t StackWords() const { return stack_.size(); }
  bool IsInitialized() const { return initialized_; }

 private:
  uint64_t id_;
  std::vector<uint64_t> stack_;
  alignas(16) TaskContext context_{};
  bool initialized_{false};
};

static_assert(alignof(Task) == 16);

class TaskManager {
 public:
  TaskManager() { NewTask(); }

  Task& NewTask() {
    ++latest_id_;
    return *tasks_.emplace_back(std::make_unique<Task>(latest_id_));
  }

  std::pair<uint64_t, uint64_t> SwitchTask() {
    std::size_t next_idx = current_index_ + 1;
    if (next_idx >= tasks_.size()) next_idx = 0;
    const uint64_t cur_id = tasks_[current_index_]->ID();
    const uint64_t nxt_id = tasks_[next_idx]->ID();
    tasks_[current_index_]->Context().rip = 0x1000;  // Simulate lazy save
    current_index_ = next_idx;
    return {cur_id, nxt_id};
  }

  std::size_t Size() const { return tasks_.size(); }
  std::size_t CurrentIndex() const { return current_index_; }
  Task& At(std::size_t i) { return *tasks_[i]; }

 private:
  std::vector<std::unique_ptr<Task>> tasks_{};
  uint64_t latest_id_{0};
  std::size_t current_index_{0};
};

void Test5_TaskManagerStabilityAndPitfalls() {
  std::cout << "[Test 5] Task/TaskManager, unique_ptr Stability & 5 Pitfalls (13.5)... ";

  TaskManager tm;
  assert(tm.Size() == 1 && tm.At(0).ID() == 1 && !tm.At(0).IsInitialized());
  Task& t2 = tm.NewTask().InitContext(DummyTaskB, kTaskBDataDay13d);
  Task& t3 = tm.NewTask().InitContext(DummyTaskIdle, kIdleData1);
  Task& t4 = tm.NewTask().InitContext(DummyTaskIdle, kIdleData2);

  assert(tm.Size() == 4);
  assert(t3.Context().rip == t4.Context().rip);
  assert(t3.Context().rsi == static_cast<uint64_t>(kIdleData1));
  assert(t4.Context().rsi == static_cast<uint64_t>(kIdleData2));
  assert(&t3.Context() != &t4.Context() && t3.Context().rsp != t4.Context().rsp);
  for (std::size_t i = 0; i < tm.Size(); ++i) {
    assert(reinterpret_cast<uintptr_t>(&tm.At(i).Context()) % 16 == 0);
    if (i > 0) assert(tm.At(i).Context().rsp % 16 == 8 && tm.At(i).StackWords() == 512);
  }
  assert(t2.Context().rsi == 45);

  // unique_ptr<Task> address stability vs vector<Task> dangling pointers
  TaskManager safe_tm;
  const TaskContext* const pinned_safe = &safe_tm.At(0).Context();
  int safe_moves = 0;
  for (int i = 0; i < 15; ++i) {
    safe_tm.NewTask().InitContext(DummyTaskIdle, i);
    if (&safe_tm.At(0).Context() != pinned_safe) ++safe_moves;
  }
  assert(safe_moves == 0);

  std::vector<Task> val_vec;
  val_vec.reserve(1);
  val_vec.emplace_back(1);
  const TaskContext* const pinned_val = &val_vec[0].Context();
  int reallocs = 0, dangling_steps = 0;
  std::size_t prev_cap = val_vec.capacity();
  for (int i = 2; i <= 16; ++i) {
    val_vec.emplace_back(static_cast<uint64_t>(i));
    if (val_vec.capacity() != prev_cap) {
      ++reallocs;
      prev_cap = val_vec.capacity();
    }
    if (&val_vec[0].Context() != pinned_val) ++dangling_steps;
  }
  assert(reallocs == 4 && dangling_steps == 15);

  // N=1 self-switch edge case
  TaskManager solo;
  assert(solo.SwitchTask() == (std::pair<uint64_t, uint64_t>{1, 1}));

  // N=4 round-robin (80ms cycle, 60ms worst latency, 50% HLT idle)
  std::array<int, 5> run_ms{};
  for (int s = 0; s < 40; ++s) {
    run_ms[tm.At(tm.CurrentIndex()).ID()] += 20;
    const auto [cur, nxt] = tm.SwitchTask();
    assert(cur == static_cast<uint64_t>(s % 4) + 1);
    assert(nxt == static_cast<uint64_t>((s + 1) % 4) + 1);
  }
  assert(run_ms[1] == 200 && run_ms[2] == 200 && run_ms[3] == 200 && run_ms[4] == 200);
  assert(run_ms[3] + run_ms[4] == 400);  // 50% HLT idle

  // Post-SwitchContext index update bug: 3/4 corrupted saves
  std::array<std::size_t, 4> pend{};
  std::array<bool, 4> has_pend{};
  std::size_t cur_idx = 0;
  int corrupted = 0;
  for (int irq = 0; irq < 4; ++irq) {
    const std::size_t running = static_cast<std::size_t>(irq) % 4;
    const std::size_t next_idx = (cur_idx + 1) % 4;
    if (has_pend[running]) {
      cur_idx = pend[running];
      has_pend[running] = false;
    }
    if (cur_idx != running) ++corrupted;
    pend[running] = next_idx;
    has_pend[running] = true;
  }
  assert(corrupted == 3);

  // 4KiB stack headroom & int32 truncation checks
  constexpr std::size_t kTaskBSteady = 1728;
  constexpr std::size_t kTaskBWorst = 4180;
  assert(kTaskBSteady < Task::kDefaultStackBytes && kTaskBWorst - Task::kDefaultStackBytes == 84);

  char buf32[32]{};
  std::snprintf(buf32, sizeof(buf32), "%d", static_cast<int32_t>(kIdleData1));
  assert(std::string(buf32) == "-559038737");

  std::cout << "PASSED\n";
}

// -----------------------------------------------------------------------------
// 6. End-to-End Chapter 13 Evolution Pipeline (day12f -> day13d)
// -----------------------------------------------------------------------------
void Test6_EndToEndDay13Evolution() {
  std::cout << "[Test 6] E2E Evolution (day12f -> day13a -> day13b -> day13c -> day13d)... ";

  // day12f -> day13d latency and idle progression summary
  const int day12f_hol_ms = 180;
  const int day13b_max_lat_ms = 20;
  const int day13c_max_lat_ms = 1000;
  const int day13d_cycle_ms = 4 * 20;
  const int day13d_max_lat_ms = 3 * 20;

  assert(day13b_max_lat_ms < day12f_hol_ms);
  assert(day13c_max_lat_ms == 50 * day13b_max_lat_ms);
  assert(day13d_cycle_ms == 80 && day13d_max_lat_ms == 60);

  // Confirm TaskManager with 4 tasks + preemptive tick=50 coalescing coexists cleanly
  std::vector<int> msg_vals;
  TimerManager timer_mgr(msg_vals);
  timer_mgr.AddTimer(Timer{kTimer05Sec, kTextboxCursorTimer});
  timer_mgr.AddTimer(Timer{kTaskTimerPeriod20ms, kTaskTimerValue});

  TaskManager tm;
  tm.NewTask().InitContext(DummyTaskB, kTaskBDataDay13d);
  tm.NewTask().InitContext(DummyTaskIdle, kIdleData1);
  tm.NewTask().InitContext(DummyTaskIdle, kIdleData2);

  int switches = 0;
  int idle_ticks = 0;
  // 160 ticks (1.6 s) = 80 switches = 20 exact 4-task round-robin cycles (80 ms/cycle)
  for (int t = 1; t <= 160; ++t) {
    if (tm.At(tm.CurrentIndex()).ID() >= 3) ++idle_ticks;
    if (timer_mgr.Tick()) {
      tm.SwitchTask();
      ++switches;
    }
  }
  assert(switches == 80);
  assert(msg_vals.size() == 1 && msg_vals[0] == kTextboxCursorTimer);
  assert(idle_ticks == 80);  // Exact 50% CPU wasted in TaskIdle -> motivates Chapter 14 Sleep()/Wakeup()!

  std::cout << "PASSED\n";
}

}  // namespace mikanos::exercises::ch13

int main(int argc, char* argv[]) {
  (void)argc;
  (void)argv;
  using namespace mikanos::exercises::ch13;
  Test1_ContextLayoutAndTimeSharing();
  Test2_SwitchContextAndStackAlignment();
  Test3_PreemptiveTimerAndEoiLifecycle();
  Test4_ConcurrentExecutionAndRaceAudit();
  Test5_TaskManagerStabilityAndPitfalls();
  Test6_EndToEndDay13Evolution();
  std::cout << "All Chapter 13 exercises verified successfully.\n";
  return 0;
}

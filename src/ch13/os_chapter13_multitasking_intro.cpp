// Chapter 13.1: Multitasking and CPU Context Verification (C++20)
// Host-side standalone model verifying:
//   1. Single-loop (osbook_day12f) Head-of-Line blocking latency math
//   2. Time-sharing efficiency (eta) and worst-case response latency (L_max)
//   3. Exact MikanOS TaskContext 704-byte (0x2C0) packed layout and FXSAVE/MXCSR bits
//   4. 5-state Task lifecycle FSM (valid transitions and invalid-transition rejection)
//   5. Five context-switch Fault Injection scenarios (RFLAGS, caller-saved, FXSAVE/MXCSR,
//      shared stack corruption, CR3 address-space mixup)
//
// Build & run:
//   g++ -std=c++20 -O2 -Wall -Wextra -fsanitize=address,undefined \
//       src/ch13/os_chapter13_multitasking_intro.cpp -o /tmp/ch13_intro && /tmp/ch13_intro

#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string_view>
#include <vector>

namespace ch13_intro {

// ---------------------------------------------------------------------------
// 1. Exact MikanOS TaskContext Layout (matching osbook_day13a kernel/main.cpp)
// ---------------------------------------------------------------------------
struct TaskContext {
  uint64_t cr3, rip, rflags, reserved1;               // offset 0x00 (32 B)
  uint64_t cs, ss, fs, gs;                            // offset 0x20 (32 B)
  uint64_t rax, rbx, rcx, rdx, rdi, rsi, rsp, rbp;    // offset 0x40 (64 B)
  uint64_t r8, r9, r10, r11, r12, r13, r14, r15;      // offset 0x80 (64 B)
  std::array<uint8_t, 512> fxsave_area;               // offset 0xC0 (512 B)
} __attribute__((packed));

// Compile-time structural invariants
static_assert(sizeof(TaskContext) == 704, "TaskContext must be 704 bytes (0x2C0)");
static_assert(sizeof(TaskContext) == 0x2C0, "TaskContext hex size mismatch");
static_assert(sizeof(TaskContext) % 16 == 0, "TaskContext size must be 16-byte multiple");

static_assert(offsetof(TaskContext, cr3) == 0x00);
static_assert(offsetof(TaskContext, rip) == 0x08);
static_assert(offsetof(TaskContext, rflags) == 0x10);
static_assert(offsetof(TaskContext, reserved1) == 0x18);

static_assert(offsetof(TaskContext, cs) == 0x20);
static_assert(offsetof(TaskContext, ss) == 0x28);
static_assert(offsetof(TaskContext, fs) == 0x30);
static_assert(offsetof(TaskContext, gs) == 0x38);

static_assert(offsetof(TaskContext, rax) == 0x40);
static_assert(offsetof(TaskContext, rbx) == 0x48);
static_assert(offsetof(TaskContext, rcx) == 0x50);
static_assert(offsetof(TaskContext, rdx) == 0x58);
static_assert(offsetof(TaskContext, rdi) == 0x60);
static_assert(offsetof(TaskContext, rsi) == 0x68);
static_assert(offsetof(TaskContext, rsp) == 0x70);
static_assert(offsetof(TaskContext, rbp) == 0x78);

static_assert(offsetof(TaskContext, r8) == 0x80);
static_assert(offsetof(TaskContext, r9) == 0x88);
static_assert(offsetof(TaskContext, r10) == 0x90);
static_assert(offsetof(TaskContext, r11) == 0x98);
static_assert(offsetof(TaskContext, r12) == 0xA0);
static_assert(offsetof(TaskContext, r13) == 0xA8);
static_assert(offsetof(TaskContext, r14) == 0xB0);
static_assert(offsetof(TaskContext, r15) == 0xB8);

static_assert(offsetof(TaskContext, fxsave_area) == 0xC0);

constexpr std::size_t kFxsaveMxcsrOffset = 24;          // 0x18 inside FXSAVE area
constexpr std::size_t kTaskContextMxcsrOffset = 0xC0 + kFxsaveMxcsrOffset;  // 0xD8 = 216
static_assert(kTaskContextMxcsrOffset == 0xD8);
static_assert(kTaskContextMxcsrOffset == 216);

// RFLAGS & MXCSR constants
constexpr uint64_t kRFlagsReserved1 = 1ULL << 1;        // always 1 on x86-64
constexpr uint64_t kRFlagsIF = 1ULL << 9;               // Interrupt Enable Flag
constexpr uint64_t kInitialRFlags = kRFlagsReserved1 | kRFlagsIF;
static_assert(kInitialRFlags == 0x202);

constexpr uint32_t kMxcsrIM = 1U << 7;                  // Invalid Operation Mask
constexpr uint32_t kMxcsrDM = 1U << 8;                  // Denormal Mask
constexpr uint32_t kMxcsrZM = 1U << 9;                  // Divide-by-Zero Mask
constexpr uint32_t kMxcsrOM = 1U << 10;                 // Overflow Mask
constexpr uint32_t kMxcsrUM = 1U << 11;                 // Underflow Mask
constexpr uint32_t kMxcsrPM = 1U << 12;                 // Precision Mask
constexpr uint32_t kInitialMxcsr =
    kMxcsrIM | kMxcsrDM | kMxcsrZM | kMxcsrOM | kMxcsrUM | kMxcsrPM;
static_assert(kInitialMxcsr == 0x1F80);

inline void WriteInitialMxcsr(TaskContext& ctx, uint32_t value = kInitialMxcsr) {
  std::memcpy(&ctx.fxsave_area[kFxsaveMxcsrOffset], &value, sizeof(value));
}

inline uint32_t ReadMxcsr(const TaskContext& ctx) {
  uint32_t value = 0;
  std::memcpy(&value, &ctx.fxsave_area[kFxsaveMxcsrOffset], sizeof(value));
  return value;
}

// ---------------------------------------------------------------------------
// 2. Time-Sharing Scheduling & Overhead Math
// ---------------------------------------------------------------------------
struct TimeSharingMetrics {
  double efficiency;            // T_q / (T_q + T_sw)
  double overhead_ratio;        // T_sw / (T_q + T_sw)
  double switches_per_sec;      // 1 / (T_q + T_sw)  (T in seconds)
  double max_response_latency_ms;  // (N - 1) * (T_q + T_sw) + T_sw
};

constexpr TimeSharingMetrics ComputeTimeSharingMetrics(
    double quantum_ms,
    double switch_overhead_ms,
    int num_tasks) {
  const double slot = quantum_ms + switch_overhead_ms;
  const double eta = quantum_ms / slot;
  const double ov = switch_overhead_ms / slot;
  const double sps = 1000.0 / slot;
  const int others = (num_tasks > 1) ? (num_tasks - 1) : 0;
  const double worst_latency = others * slot + switch_overhead_ms;
  return {eta, ov, sps, worst_latency};
}

constexpr bool NearlyEq(double a, double b, double eps = 1e-6) {
  return (a > b ? a - b : b - a) <= eps;
}

// ---------------------------------------------------------------------------
// 3. Five-State Task Lifecycle FSM
// ---------------------------------------------------------------------------
enum class TaskState : uint8_t {
  New = 0,
  Ready = 1,
  Running = 2,
  Waiting = 3,
  Terminated = 4,
};

constexpr std::string_view StateName(TaskState s) {
  switch (s) {
    case TaskState::New: return "New";
    case TaskState::Ready: return "Ready";
    case TaskState::Running: return "Running";
    case TaskState::Waiting: return "Waiting";
    case TaskState::Terminated: return "Terminated";
  }
  return "Unknown";
}

constexpr bool IsValidTransition(TaskState from, TaskState to) {
  switch (from) {
    case TaskState::New:
      return to == TaskState::Ready;
    case TaskState::Ready:
      return to == TaskState::Running;
    case TaskState::Running:
      return to == TaskState::Ready ||
             to == TaskState::Waiting ||
             to == TaskState::Terminated;
    case TaskState::Waiting:
      return to == TaskState::Ready;
    case TaskState::Terminated:
      return false;
  }
  return false;
}

// ---------------------------------------------------------------------------
// 4. Context Save / Restore & Fault Injection Models
// ---------------------------------------------------------------------------
struct SimulatedCpu {
  uint64_t cr3 = 0;
  uint64_t rip = 0;
  uint64_t rflags = kInitialRFlags;
  uint64_t cs = 0x08, ss = 0x10, fs = 0, gs = 0;
  uint64_t rax = 0, rbx = 0, rcx = 0, rdx = 0;
  uint64_t rdi = 0, rsi = 0, rsp = 0, rbp = 0;
  uint64_t r8 = 0, r9 = 0, r10 = 0, r11 = 0;
  uint64_t r12 = 0, r13 = 0, r14 = 0, r15 = 0;
  std::array<uint8_t, 512> fxsave_area{};
};

struct SwitchFaultFlags {
  bool omit_rflags = false;
  bool omit_caller_saved = false;
  bool omit_fxsave = false;
  bool share_stack = false;
  bool omit_cr3 = false;
};

void SaveContext(const SimulatedCpu& cpu, TaskContext& dst, SwitchFaultFlags faults) {
  if (!faults.omit_cr3) dst.cr3 = cpu.cr3;
  dst.rip = cpu.rip;
  if (!faults.omit_rflags) dst.rflags = cpu.rflags;
  dst.cs = cpu.cs;
  dst.ss = cpu.ss;
  dst.fs = cpu.fs;
  dst.gs = cpu.gs;
  if (!faults.omit_caller_saved) {
    dst.rax = cpu.rax;
    dst.rcx = cpu.rcx;
    dst.rdx = cpu.rdx;
    dst.rdi = cpu.rdi;
    dst.rsi = cpu.rsi;
    dst.r8 = cpu.r8;
    dst.r9 = cpu.r9;
    dst.r10 = cpu.r10;
    dst.r11 = cpu.r11;
  }
  dst.rbx = cpu.rbx;
  dst.rbp = cpu.rbp;
  if (!faults.share_stack) dst.rsp = cpu.rsp;
  dst.r12 = cpu.r12;
  dst.r13 = cpu.r13;
  dst.r14 = cpu.r14;
  dst.r15 = cpu.r15;
  if (!faults.omit_fxsave) dst.fxsave_area = cpu.fxsave_area;
}

void LoadContext(const TaskContext& src, SimulatedCpu& cpu, SwitchFaultFlags faults) {
  if (!faults.omit_cr3) cpu.cr3 = src.cr3;
  cpu.rip = src.rip;
  if (!faults.omit_rflags) cpu.rflags = src.rflags;
  cpu.cs = src.cs;
  cpu.ss = src.ss;
  cpu.fs = src.fs;
  cpu.gs = src.gs;
  if (!faults.omit_caller_saved) {
    cpu.rax = src.rax;
    cpu.rcx = src.rcx;
    cpu.rdx = src.rdx;
    cpu.rdi = src.rdi;
    cpu.rsi = src.rsi;
    cpu.r8 = src.r8;
    cpu.r9 = src.r9;
    cpu.r10 = src.r10;
    cpu.r11 = src.r11;
  }
  cpu.rbx = src.rbx;
  cpu.rbp = src.rbp;
  if (!faults.share_stack) cpu.rsp = src.rsp;
  cpu.r12 = src.r12;
  cpu.r13 = src.r13;
  cpu.r14 = src.r14;
  cpu.r15 = src.r15;
  if (!faults.omit_fxsave) cpu.fxsave_area = src.fxsave_area;
}

void RunFaultInjectionSuite() {
  // Task A initial state (calculating integer sum + SSE vector value)
  SimulatedCpu cpu{};
  cpu.cr3 = 0x0010'0000ULL;
  cpu.rip = 0x0010'4020ULL;
  cpu.rflags = 0x0246ULL;  // ZF=1, PF=1, IF=1
  cpu.rax = 0x1234'5678'9ABC'DEF0ULL;
  cpu.rcx = 42;
  cpu.rbx = 0xCAFE'BABE'0000'0001ULL;
  cpu.rsp = 0x0020'FFF8ULL;
  uint32_t mxcsr_a = kInitialMxcsr;
  std::memcpy(&cpu.fxsave_area[kFxsaveMxcsrOffset], &mxcsr_a, sizeof(mxcsr_a));
  double xmm0_a = 3.141592653589793;
  std::memcpy(&cpu.fxsave_area[160], &xmm0_a, sizeof(xmm0_a));

  // Task B initial context (different CR3, RFLAGS with IF=0, different RAX/XMM0/RSP)
  TaskContext ctx_b{};
  ctx_b.cr3 = 0x0040'0000ULL;
  ctx_b.rip = 0x0010'8000ULL;
  ctx_b.rflags = 0x0002ULL;  // IF=0, ZF=0
  ctx_b.cs = 0x08;
  ctx_b.ss = 0x10;
  ctx_b.rax = 0xDEAD'BEEF'0000'0099ULL;
  ctx_b.rcx = 999;
  ctx_b.rbx = 0xFEED'FACE'0000'0002ULL;
  ctx_b.rsp = 0x0030'FFF8ULL;
  WriteInitialMxcsr(ctx_b, kInitialMxcsr | (1U << 13));  // different rounding mode
  double xmm0_b = -2.718281828459045;
  std::memcpy(&ctx_b.fxsave_area[160], &xmm0_b, sizeof(xmm0_b));

  const auto round_trip = [&](SwitchFaultFlags faults) -> SimulatedCpu {
    SimulatedCpu sim = cpu;
    TaskContext ctx_a{};
    SaveContext(sim, ctx_a, faults);
    LoadContext(ctx_b, sim, faults);
    // Simulate Task B clobbering caller-saved, RFLAGS, XMM0, and stack pointer
    if (faults.omit_caller_saved) { sim.rax = 0xDEAD'BEEF'0000'0099ULL; sim.rcx = 999; }
    if (faults.omit_rflags) { sim.rflags = 0x0002ULL; }
    if (faults.omit_fxsave) {
      std::memcpy(&sim.fxsave_area[160], &xmm0_b, sizeof(xmm0_b));
    }
    if (faults.share_stack) { sim.rsp = 0x0020'FFE0ULL; }
    if (faults.omit_cr3) { sim.cr3 = 0x0040'0000ULL; }
    TaskContext ctx_b_after{};
    SaveContext(sim, ctx_b_after, faults);
    LoadContext(ctx_a, sim, faults);
    return sim;
  };

  // Baseline: zero faults -> bit-exact restoration of Task A
  {
    SimulatedCpu restored = round_trip({});
    assert(restored.cr3 == cpu.cr3);
    assert(restored.rip == cpu.rip);
    assert(restored.rflags == cpu.rflags);
    assert(restored.rax == cpu.rax);
    assert(restored.rcx == cpu.rcx);
    assert(restored.rbx == cpu.rbx);
    assert(restored.rsp == cpu.rsp);
    double xmm0_restored = 0.0;
    std::memcpy(&xmm0_restored, &restored.fxsave_area[160], sizeof(xmm0_restored));
    assert(xmm0_restored == xmm0_a);
    std::cout << "[PASS] Baseline full context round-trip: bit-exact restoration\n";
  }

  // Fault 1: RFLAGS omitted -> ZF/IF lost
  {
    SwitchFaultFlags f; f.omit_rflags = true;
    SimulatedCpu r = round_trip(f);
    assert(r.rflags != cpu.rflags);
    assert((r.rflags & kRFlagsIF) == 0);
    std::cout << "[PASS] Fault 1 (omit RFLAGS): IF/ZF corrupted (0x" << std::hex << r.rflags << std::dec << ")\n";
  }

  // Fault 2: Caller-saved omitted -> RAX/RCX corrupted
  {
    SwitchFaultFlags f; f.omit_caller_saved = true;
    SimulatedCpu r = round_trip(f);
    assert(r.rax != cpu.rax && r.rcx != cpu.rcx);
    std::cout << "[PASS] Fault 2 (omit caller-saved): RAX/RCX clobbered across preemption\n";
  }

  // Fault 3: FXSAVE omitted -> XMM0 corrupted
  {
    SwitchFaultFlags f; f.omit_fxsave = true;
    SimulatedCpu r = round_trip(f);
    double xmm0_r = 0.0;
    std::memcpy(&xmm0_r, &r.fxsave_area[160], sizeof(xmm0_r));
    assert(xmm0_r != xmm0_a);
    std::cout << "[PASS] Fault 3 (omit FXSAVE): XMM0 corrupted (" << xmm0_a << " -> " << xmm0_r << ")\n";
  }

  // Fault 4: Shared stack (RSP not isolated) -> frame pointer / return slot clobbered
  {
    std::vector<uint64_t> shared_stack(32, 0);
    shared_stack[31] = 0x1111'1111'AAAA'AAAAULL;  // Task A return address / local
    // Task B pushes into same stack region
    shared_stack[31] = 0x2222'2222'BBBB'BBBBULL;
    assert(shared_stack[31] != 0x1111'1111'AAAA'AAAAULL);

    SwitchFaultFlags f; f.share_stack = true;
    SimulatedCpu r = round_trip(f);
    assert(r.rsp != cpu.rsp);
    std::cout << "[PASS] Fault 4 (shared stack): Task A RSP/slot clobbered by Task B\n";
  }

  // Fault 5: CR3 omitted -> wrong virtual address space active
  {
    SwitchFaultFlags f; f.omit_cr3 = true;
    SimulatedCpu r = round_trip(f);
    assert(r.cr3 != cpu.cr3);
    std::cout << "[PASS] Fault 5 (omit CR3): PML4 base leaked (0x" << std::hex << r.cr3 << std::dec << ")\n";
  }
}

}  // namespace ch13_intro

int main() {
  using namespace ch13_intro;

  std::cout << "=== Chapter 13.1: Multitasking and CPU Context Verification ===\n";

  // 1. TaskContext alignment & size report
  alignas(16) TaskContext ctx{};
  assert(reinterpret_cast<uintptr_t>(&ctx) % 16 == 0);
  WriteInitialMxcsr(ctx);
  assert(ReadMxcsr(ctx) == 0x1F80);
  std::cout << "[PASS] TaskContext size=" << sizeof(TaskContext)
            << " B (0x" << std::hex << sizeof(TaskContext) << std::dec << ")"
            << ", FXSAVE offset=0x" << std::hex << offsetof(TaskContext, fxsave_area)
            << ", MXCSR offset=0x" << kTaskContextMxcsrOffset
            << ", init MXCSR=0x" << ReadMxcsr(ctx) << std::dec << "\n";

  // 2. Time-sharing math checks (MikanOS Ch13: T_q = 20 ms, T_sw ~ 0.005 ms, N = 3)
  constexpr auto m_mikan = ComputeTimeSharingMetrics(20.0, 0.005, 3);
  static_assert(NearlyEq(m_mikan.efficiency, 20.0 / 20.005));
  static_assert(NearlyEq(m_mikan.max_response_latency_ms, 2 * 20.005 + 0.005));
  assert(m_mikan.efficiency > 0.9997);

  constexpr auto m_tiny = ComputeTimeSharingMetrics(0.02, 0.005, 3);
  static_assert(NearlyEq(m_tiny.efficiency, 0.8));  // 20% lost to switching!
  assert(m_tiny.efficiency < m_mikan.efficiency);
  assert(m_tiny.max_response_latency_ms < m_mikan.max_response_latency_ms);

  // Single-loop Head-of-Line blocking model (day12f: 180 ms heavy job blocks 500 ms cursor blink / 10 ms tick)
  const double heavy_job_ms = 180.0;
  const double timer_tick_ms = 10.0;
  const int missed_ticks = static_cast<int>(heavy_job_ms / timer_tick_ms) - 1;
  assert(missed_ticks == 17);
  std::cout << "[PASS] Time-sharing math: T_q=20ms eta=" << (m_mikan.efficiency * 100.0)
            << "%, L_max(N=3)=" << m_mikan.max_response_latency_ms
            << "ms; T_q=0.02ms eta=" << (m_tiny.efficiency * 100.0) << "%\n";
  std::cout << "[PASS] day12f HoL blocking: 180ms job delays 17 consecutive 10ms ticks\n";

  // 3. 5-state Task lifecycle FSM checks
  assert(IsValidTransition(TaskState::New, TaskState::Ready));
  assert(IsValidTransition(TaskState::Ready, TaskState::Running));
  assert(IsValidTransition(TaskState::Running, TaskState::Ready));
  assert(IsValidTransition(TaskState::Running, TaskState::Waiting));
  assert(IsValidTransition(TaskState::Waiting, TaskState::Ready));
  assert(IsValidTransition(TaskState::Running, TaskState::Terminated));
  // Invalid transitions rejected
  assert(!IsValidTransition(TaskState::New, TaskState::Running));
  assert(!IsValidTransition(TaskState::Waiting, TaskState::Running));
  assert(!IsValidTransition(TaskState::Terminated, TaskState::Ready));
  assert(!IsValidTransition(TaskState::Ready, TaskState::Waiting));
  std::cout << "[PASS] Task 5-state lifecycle FSM: 6 valid & 4 invalid transitions verified\n";

  // 4. Context round-trip & 5 Fault Injections
  RunFaultInjectionSuite();

  std::cout << "=== ALL CHAPTER 13.1 C++20 VERIFICATIONS PASSED ===\n";
  return 0;
}

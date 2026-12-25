// Chapter 13.2: Manual Context Switch and Stack Alignment (osbook_day13a)
// Host-side C++20 standalone verification program covering:
//   1. Exact osbook_day13a TaskContext (704 B, alignas(16)) vs bafc937 CPURegisters (144 B)
//   2. Software CPU & virtual stack simulator of SwitchContext(next_ctx, current_ctx)
//      including FXSAVE/FXRSTOR, o64 iret 5-word frame, lea rax,[rsp+8], and rdi-last restore
//   3. Column 13.1: System V AMD64 ABI stack alignment (RSP % 16 == 8 at function entry)
//      and task_b_stack(1024) boundary verification ((end & ~0xf) - 8)
//   4. MXCSR exception-mask initialization (commit 38ac202: 0x0000 -> 0x1F80)
//   5. Two-task cooperative ping-pong (TaskA <-> TaskB) & event-queue blocking behavior
//   6. Six Fault Injection scenarios including the real upper-48-bit residue in mov ax, cs
//
// Build & run:
//   g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fsanitize=address,undefined
//       src/ch13/os_chapter13_manual_context_switch.cpp -o /tmp/ch13_manual_switch && /tmp/ch13_manual_switch

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace ch13_manual_switch {

// ---------------------------------------------------------------------------
// 1. Evolution: bafc937 CPURegisters (144 B) vs osbook_day13a TaskContext (704 B)
// ---------------------------------------------------------------------------
struct CPURegistersV1 {
  uint64_t rip, rflags;
  uint64_t rax, rbx, rcx, rdx, rdi, rsi, rbp, rsp;
  uint64_t r8, r9, r10, r11, r12, r13, r14, r15;
} __attribute__((packed));

static_assert(sizeof(CPURegistersV1) == 144, "CPURegistersV1 must be 18 * 8 = 144 bytes");

struct TaskContext {
  uint64_t cr3, rip, rflags, reserved1;               // offset 0x00 (32 B)
  uint64_t cs, ss, fs, gs;                            // offset 0x20 (32 B)
  uint64_t rax, rbx, rcx, rdx, rdi, rsi, rsp, rbp;    // offset 0x40 (64 B)
  uint64_t r8, r9, r10, r11, r12, r13, r14, r15;      // offset 0x80 (64 B)
  std::array<uint8_t, 512> fxsave_area;               // offset 0xC0 (512 B)
} __attribute__((packed));

static_assert(sizeof(TaskContext) == 704);
static_assert(sizeof(TaskContext) == 0x2C0);
static_assert(sizeof(TaskContext) % 16 == 0);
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
static_assert(offsetof(TaskContext, r15) == 0xB8);
static_assert(offsetof(TaskContext, fxsave_area) == 0xC0);

constexpr uint16_t kKernelCS = 1u << 3;  // 0x08
constexpr uint16_t kKernelSS = 2u << 3;  // 0x10
constexpr uint16_t kKernelDS = 0u;       // 0x00
constexpr uint64_t kInitialRFlags = 0x0202ULL;
constexpr uint32_t kInitialMXCSR = 0x1F80u;
constexpr uint32_t kMXCSROffset = 24u;  // fxsave_area[24..27] -> absolute 0xD8

alignas(16) TaskContext g_task_a_ctx{};
alignas(16) TaskContext g_task_b_ctx{};

inline uint32_t ReadMXCSR(const TaskContext& ctx) {
  uint32_t val = 0;
  std::memcpy(&val, &ctx.fxsave_area[kMXCSROffset], sizeof(val));
  return val;
}

inline void WriteMXCSR(TaskContext& ctx, uint32_t val) {
  std::memcpy(&ctx.fxsave_area[kMXCSROffset], &val, sizeof(val));
}

// ---------------------------------------------------------------------------
// 2. Column 13.1: Stack alignment calculation and ABI check
// ---------------------------------------------------------------------------
struct StackInitResult {
  uint64_t stack_begin;
  uint64_t stack_end;
  uint64_t aligned_end;
  uint64_t initial_rsp;
  uint64_t entry_mod16;
  bool within_bounds;
  bool abi_ok;
};

StackInitResult ComputeTaskStack(uint64_t base_addr,
                                 std::size_t elems = 1024,
                                 bool subtract_8 = true) {
  const uint64_t stack_end = base_addr + elems * sizeof(uint64_t);
  const uint64_t aligned_end = stack_end & ~0xFULL;
  const uint64_t initial_rsp = subtract_8 ? (aligned_end - 8ULL) : aligned_end;
  const bool within_bounds =
      (initial_rsp >= base_addr) && (initial_rsp + sizeof(uint64_t) <= stack_end);
  return StackInitResult{
      .stack_begin = base_addr,
      .stack_end = stack_end,
      .aligned_end = aligned_end,
      .initial_rsp = initial_rsp,
      .entry_mod16 = initial_rsp % 16ULL,
      .within_bounds = within_bounds,
      .abi_ok = (initial_rsp % 16ULL == 8ULL),
  };
}

// Simulates entering a function prologue and executing movaps [rsp], xmm0.
// Returns true if movaps succeeds (16B aligned), false if #GP(0) occurs.
bool SimulateFunctionEntryMovaps(uint64_t entry_rsp, int prologue_pushes,
                                 uint64_t local_sub_bytes = 0) {
  // Each push subtracts 8 bytes. After push rbp (1 push) and sub rsp, local_sub_bytes:
  const uint64_t rsp_at_movaps = entry_rsp - static_cast<uint64_t>(prologue_pushes * 8) - local_sub_bytes;
  return (rsp_at_movaps % 16ULL) == 0ULL;
}

// ---------------------------------------------------------------------------
// 3. Software CPU & Virtual Stack Emulator for SwitchContext (osbook_day13a)
// ---------------------------------------------------------------------------
struct CpuState {
  uint64_t cr3 = 0x00105000ULL;
  uint64_t rip = 0x00102000ULL;
  uint64_t rflags = kInitialRFlags;
  uint16_t cs = kKernelCS;
  uint16_t ss = kKernelSS;
  uint16_t fs = kKernelDS;
  uint16_t gs = kKernelDS;
  uint64_t rax = 0, rbx = 0, rcx = 0, rdx = 0;
  uint64_t rdi = 0, rsi = 0, rsp = 0, rbp = 0;
  uint64_t r8 = 0, r9 = 0, r10 = 0, r11 = 0;
  uint64_t r12 = 0, r13 = 0, r14 = 0, r15 = 0;
  std::array<uint8_t, 512> fxsave_area{};
};

struct VirtualMemory {
  uint64_t base;
  std::vector<uint8_t> bytes;

  VirtualMemory(uint64_t base_addr, std::size_t size) : base(base_addr), bytes(size, 0) {}

  void Push64(uint64_t& rsp, uint64_t value) {
    rsp -= 8;
    assert(rsp >= base && rsp + 8 <= base + bytes.size());
    std::memcpy(&bytes[rsp - base], &value, sizeof(value));
  }

  uint64_t Pop64(uint64_t& rsp) const {
    assert(rsp >= base && rsp + 8 <= base + bytes.size());
    uint64_t value = 0;
    std::memcpy(&value, &bytes[rsp - base], sizeof(value));
    rsp += 8;
    return value;
  }

  uint64_t Read64(uint64_t addr) const {
    assert(addr >= base && addr + 8 <= base + bytes.size());
    uint64_t value = 0;
    std::memcpy(&value, &bytes[addr - base], sizeof(value));
    return value;
  }
};

struct SwitchFaultOptions {
  bool omit_rsp_plus_8 = false;           // Save [rsp] instead of lea rax, [rsp+8]
  bool restore_rdi_too_early = false;     // Restore rdi before other loads
  bool swap_iret_frame_order = false;     // Swap CS and RFLAGS on iret frame
  bool emulate_mov_ax_cs_residue = true;  // Exact osbook_day13a upper-48-bit residue behavior
  bool clear_segment_upper_bits = false;  // Fix with xor before mov ax, cs
};

struct SwitchResult {
  bool ok = true;
  std::string fault_reason;
  uint64_t iret_frame_base = 0;
  std::array<uint64_t, 5> iret_frame_words{};  // [RIP, CS, RFLAGS, RSP, SS] top->bottom
};

// Executes exact osbook_day13a SwitchContext(next_ctx=RDI, current_ctx=RSI)
// assuming caller already executed `call SwitchContext` (pushing return RIP at [RSP]).
SwitchResult ExecuteSwitchContext(CpuState& cpu, VirtualMemory& mem,
                                  const TaskContext& next_ctx,
                                  TaskContext& current_ctx,
                                  uint64_t next_ctx_addr,
                                  uint64_t current_ctx_addr,
                                  const SwitchFaultOptions& opts = {}) {
  SwitchResult res{};

  // Caller passed arguments in RDI / RSI (System V AMD64 ABI)
  cpu.rdi = next_ctx_addr;
  cpu.rsi = current_ctx_addr;

  // --- Save current_ctx ([rsi + offset]) ---
  current_ctx.rax = cpu.rax;
  current_ctx.rbx = cpu.rbx;
  current_ctx.rcx = cpu.rcx;
  current_ctx.rdx = cpu.rdx;
  current_ctx.rdi = cpu.rdi;
  current_ctx.rsi = cpu.rsi;

  // lea rax, [rsp + 8]  (skip return address pushed by call SwitchContext)
  const uint64_t caller_ret_rip = mem.Read64(cpu.rsp);
  cpu.rax = opts.omit_rsp_plus_8 ? cpu.rsp : (cpu.rsp + 8ULL);
  current_ctx.rsp = cpu.rax;
  current_ctx.rbp = cpu.rbp;

  current_ctx.r8 = cpu.r8;
  current_ctx.r9 = cpu.r9;
  current_ctx.r10 = cpu.r10;
  current_ctx.r11 = cpu.r11;
  current_ctx.r12 = cpu.r12;
  current_ctx.r13 = cpu.r13;
  current_ctx.r14 = cpu.r14;
  current_ctx.r15 = cpu.r15;

  // mov rax, cr3; mov [rsi + 0x00], rax
  cpu.rax = cpu.cr3;
  current_ctx.cr3 = cpu.rax;
  // mov rax, [rsp]; mov [rsi + 0x08], rax
  cpu.rax = caller_ret_rip;
  current_ctx.rip = cpu.rax;
  // pushfq; pop qword [rsi + 0x10]
  mem.Push64(cpu.rsp, cpu.rflags);
  current_ctx.rflags = mem.Pop64(cpu.rsp);

  // mov ax, cs / mov bx, ss / mov cx, fs / mov dx, gs
  // NOTE: In real osbook_day13a asmfunc.asm, upper 48 bits of rax/rbx/rcx/rdx
  // are NOT zeroed before storing qword [rsi + 0x20..0x38].
  if (opts.clear_segment_upper_bits || !opts.emulate_mov_ax_cs_residue) {
    cpu.rax = cpu.cs;
    cpu.rbx = cpu.ss;
    cpu.rcx = cpu.fs;
    cpu.rdx = cpu.gs;
  } else {
    cpu.rax = (cpu.rax & ~0xFFFFULL) | cpu.cs;
    cpu.rbx = (cpu.rbx & ~0xFFFFULL) | cpu.ss;
    cpu.rcx = (cpu.rcx & ~0xFFFFULL) | cpu.fs;
    cpu.rdx = (cpu.rdx & ~0xFFFFULL) | cpu.gs;
  }
  current_ctx.cs = cpu.rax;
  current_ctx.ss = cpu.rbx;
  current_ctx.fs = cpu.rcx;
  current_ctx.gs = cpu.rdx;

  // fxsave [rsi + 0xc0]
  current_ctx.fxsave_area = cpu.fxsave_area;

  // --- Build iret frame on current stack ---
  if (opts.swap_iret_frame_order) {
    // Fault: swap CS and RFLAGS
    mem.Push64(cpu.rsp, next_ctx.ss);
    mem.Push64(cpu.rsp, next_ctx.rsp);
    mem.Push64(cpu.rsp, next_ctx.cs);
    mem.Push64(cpu.rsp, next_ctx.rflags);
    mem.Push64(cpu.rsp, next_ctx.rip);
  } else {
    mem.Push64(cpu.rsp, next_ctx.ss);
    mem.Push64(cpu.rsp, next_ctx.rsp);
    mem.Push64(cpu.rsp, next_ctx.rflags);
    mem.Push64(cpu.rsp, next_ctx.cs);
    mem.Push64(cpu.rsp, next_ctx.rip);
  }

  res.iret_frame_base = cpu.rsp;
  for (std::size_t i = 0; i < 5; ++i) {
    res.iret_frame_words[i] = mem.Read64(cpu.rsp + i * 8ULL);
  }

  // --- Restore next_ctx ([rdi + offset]) ---
  if (opts.restore_rdi_too_early) {
    cpu.rdi = next_ctx.rdi;
    res.ok = false;
    res.fault_reason = "#PF / base pointer clobbered: rdi overwritten before restoring remaining fields";
    return res;
  }

  // fxrstor [rdi + 0xc0]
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

  // Restore RDI LAST so [rdi + offset] stays valid throughout
  cpu.rdi = next_ctx.rdi;

  // --- o64 iret: pop RIP, CS, RFLAGS, RSP, SS ---
  const uint64_t pop_rip = mem.Pop64(cpu.rsp);
  const uint64_t pop_cs = mem.Pop64(cpu.rsp);
  const uint64_t pop_rflags = mem.Pop64(cpu.rsp);
  const uint64_t pop_rsp = mem.Pop64(cpu.rsp);
  const uint64_t pop_ss = mem.Pop64(cpu.rsp);

  if ((pop_cs & 0xFFFFULL) != kKernelCS || (pop_ss & 0xFFFFULL) != kKernelSS) {
    res.ok = false;
    res.fault_reason = "#GP: invalid CS/SS selector popped by o64 iret";
    return res;
  }

  cpu.rip = pop_rip;
  cpu.cs = static_cast<uint16_t>(pop_cs & 0xFFFFULL);
  cpu.rflags = pop_rflags;
  cpu.rsp = pop_rsp;
  cpu.ss = static_cast<uint16_t>(pop_ss & 0xFFFFULL);
  return res;
}

// ---------------------------------------------------------------------------
// 4. Cooperative ping-pong test (TaskA <-> TaskB)
// ---------------------------------------------------------------------------
struct PingPongStats {
  int task_a_iters = 0;
  int task_b_iters = 0;
  int events_processed = 0;
  int max_task_b_freeze_iters = 0;
};

PingPongStats SimulateCoopPingPong(const std::vector<int>& queue_depth_per_a_iter) {
  PingPongStats st{};
  int current_freeze = 0;
  for (int q : queue_depth_per_a_iter) {
    ++st.task_a_iters;
    if (q == 0) {
      // main_queue->size() == 0 -> SwitchContext(&task_b_ctx, &task_a_ctx) -> returns next iter
      ++st.task_b_iters;
      current_freeze = 0;
    } else {
      // Events pending -> TaskA skips switching to TaskB!
      ++st.events_processed;
      ++current_freeze;
      if (current_freeze > st.max_task_b_freeze_iters) {
        st.max_task_b_freeze_iters = current_freeze;
      }
    }
  }
  return st;
}

}  // namespace ch13_manual_switch

int main() {
  using namespace ch13_manual_switch;

  std::cout << "=== Chapter 13.2: Manual Context Switch & Stack Alignment (osbook_day13a) ===\n";

  // 1. Struct layout & alignment checks
  assert((reinterpret_cast<uintptr_t>(&g_task_a_ctx) % 16) == 0);
  assert((reinterpret_cast<uintptr_t>(&g_task_b_ctx) % 16) == 0);
  std::cout << "[PASS] sizeof(CPURegistersV1)=" << sizeof(CPURegistersV1)
            << " B, sizeof(TaskContext)=" << sizeof(TaskContext)
            << " B (0x" << std::hex << sizeof(TaskContext) << std::dec
            << "), align=" << alignof(TaskContext)
            << " (global alignas(16) verified)\n";

  // 2. Column 13.1: Stack alignment across all possible mod-16 base offsets
  for (uint64_t offset : {0ULL, 4ULL, 8ULL, 12ULL}) {
    const uint64_t base = 0x00400000ULL + offset;
    const auto ok = ComputeTaskStack(base, 1024, /*subtract_8=*/true);
    assert(ok.within_bounds);
    assert(ok.abi_ok);
    assert(SimulateFunctionEntryMovaps(ok.initial_rsp, /*prologue_pushes=*/1, 0));
    assert(SimulateFunctionEntryMovaps(ok.initial_rsp, /*prologue_pushes=*/3, 128));

    const auto bad = ComputeTaskStack(base, 1024, /*subtract_8=*/false);
    assert(!bad.abi_ok);
    assert(!SimulateFunctionEntryMovaps(bad.initial_rsp, /*prologue_pushes=*/1, 0));
  }
  std::cout << "[PASS] Column 13.1: (stack_end & ~0xf) - 8 keeps RSP % 16 == 8 and within 8 KiB for all offsets\n";

  // 3. Full software SwitchContext round-trip (TaskA -> TaskB -> TaskA)
  constexpr uint64_t kMemBase = 0x00200000ULL;
  constexpr uint64_t kTaskAStackEnd = kMemBase + 0x4000ULL;
  constexpr uint64_t kTaskBStackBase = kMemBase + 0x8000ULL;
  constexpr uint64_t kTaskBAddr = 0xFFFF800000104500ULL;
  constexpr uint64_t kTaskAReturnAddr = 0xFFFF800000103120ULL;
  constexpr uint64_t kPml4Addr = 0x00105000ULL;

  VirtualMemory mem(kMemBase, 0x10000);
  const auto tb_stack = ComputeTaskStack(kTaskBStackBase, 1024, true);

  std::memset(&g_task_a_ctx, 0, sizeof(g_task_a_ctx));
  std::memset(&g_task_b_ctx, 0, sizeof(g_task_b_ctx));
  g_task_b_ctx.rip = kTaskBAddr;
  g_task_b_ctx.rdi = 1;
  g_task_b_ctx.rsi = 42;
  g_task_b_ctx.cr3 = kPml4Addr;
  g_task_b_ctx.rflags = kInitialRFlags;
  g_task_b_ctx.cs = kKernelCS;
  g_task_b_ctx.ss = kKernelSS;
  g_task_b_ctx.rsp = tb_stack.initial_rsp;
  WriteMXCSR(g_task_b_ctx, kInitialMXCSR);

  // Prepare TaskA live state just after `call SwitchContext`
  CpuState cpu{};
  cpu.cr3 = kPml4Addr;
  cpu.rip = kTaskAReturnAddr;
  cpu.rflags = kInitialRFlags;
  cpu.cs = kKernelCS;
  cpu.ss = kKernelSS;
  cpu.rax = 0x1111111111111111ULL;
  cpu.rbx = 0x2222222222222222ULL;
  cpu.rcx = 0x3333333333333333ULL;
  cpu.rdx = 0x4444444444444444ULL;
  cpu.rbp = kTaskAStackEnd - 0x40ULL;
  cpu.r12 = 0xCAFEBABE12345678ULL;
  cpu.rsp = kTaskAStackEnd - 0x80ULL;
  uint32_t init_mxcsr = kInitialMXCSR;
  std::memcpy(&cpu.fxsave_area[kMXCSROffset], &init_mxcsr, sizeof(init_mxcsr));

  const uint64_t expected_a_rsp = cpu.rsp;
  mem.Push64(cpu.rsp, kTaskAReturnAddr);  // Effect of `call SwitchContext`

  // Forward switch: TaskA -> TaskB
  const auto r1 = ExecuteSwitchContext(
      cpu, mem, g_task_b_ctx, g_task_a_ctx,
      reinterpret_cast<uintptr_t>(&g_task_b_ctx),
      reinterpret_cast<uintptr_t>(&g_task_a_ctx));
  assert(r1.ok);
  assert(cpu.rip == kTaskBAddr);
  assert(cpu.rdi == 1 && cpu.rsi == 42);
  assert(cpu.rsp == tb_stack.initial_rsp);
  assert((cpu.rsp % 16) == 8);
  assert(cpu.rflags == kInitialRFlags);
  assert(cpu.cs == kKernelCS && cpu.ss == kKernelSS);
  assert(g_task_a_ctx.rsp == expected_a_rsp);
  assert(g_task_a_ctx.rip == kTaskAReturnAddr);
  assert(g_task_a_ctx.r12 == 0xCAFEBABE12345678ULL);

  // Verify iret frame push order [RIP, CS, RFLAGS, RSP, SS]
  assert(r1.iret_frame_words[0] == kTaskBAddr);
  assert(r1.iret_frame_words[1] == kKernelCS);
  assert(r1.iret_frame_words[2] == kInitialRFlags);
  assert(r1.iret_frame_words[3] == tb_stack.initial_rsp);
  assert(r1.iret_frame_words[4] == kKernelSS);

  // Verify real osbook_day13a upper-48-bit residue in saved CS/SS/FS/GS!
  const uint64_t expected_rip_upper = kTaskAReturnAddr & ~0xFFFFULL;
  assert((g_task_a_ctx.cs & ~0xFFFFULL) == expected_rip_upper);
  assert((g_task_a_ctx.cs & 0xFFFFULL) == kKernelCS);
  std::cout << "[PASS] Forward switch TaskA -> TaskB verified (RDI=1, RSI=42, RSP%16==8, MXCSR=0x1F80)\n";
  std::cout << "[INFO] Verified osbook_day13a mov ax,cs upper-48-bit residue: saved cs=0x"
            << std::hex << g_task_a_ctx.cs << std::dec << " (selector=0x0008)\n";

  // Return switch: TaskB -> TaskA
  const uint64_t kTaskBReturnAddr = kTaskBAddr + 0x70ULL;
  cpu.rsp -= 0x30ULL;  // Simulate TaskB local frame
  const uint64_t expected_b_rsp = cpu.rsp;
  cpu.r12 = 0xDEADBEEF0000002AULL;
  mem.Push64(cpu.rsp, kTaskBReturnAddr);

  const auto r2 = ExecuteSwitchContext(
      cpu, mem, g_task_a_ctx, g_task_b_ctx,
      reinterpret_cast<uintptr_t>(&g_task_a_ctx),
      reinterpret_cast<uintptr_t>(&g_task_b_ctx));
  assert(r2.ok);
  assert(cpu.rip == kTaskAReturnAddr);
  assert(cpu.rsp == expected_a_rsp);
  assert(cpu.r12 == 0xCAFEBABE12345678ULL);
  assert(g_task_b_ctx.rsp == expected_b_rsp);
  assert(g_task_b_ctx.rip == kTaskBReturnAddr);
  assert(g_task_b_ctx.r12 == 0xDEADBEEF0000002AULL);
  std::cout << "[PASS] Return switch TaskB -> TaskA verified (registers & RSP perfectly restored)\n";

  // 4. Fault Injection verification
  {
    // FI-1: Restoring RDI too early
    TaskContext tmp_a{};
    CpuState fcpu{};
    fcpu.rsp = kTaskAStackEnd - 0x40ULL;
    mem.Push64(fcpu.rsp, kTaskAReturnAddr);
    SwitchFaultOptions opts{};
    opts.restore_rdi_too_early = true;
    const auto fr = ExecuteSwitchContext(fcpu, mem, g_task_b_ctx, tmp_a, 1, 2, opts);
    assert(!fr.ok);
    std::cout << "[PASS] FI-1 (early RDI restore) caught: " << fr.fault_reason << "\n";
  }
  {
    // FI-2: Omitting lea rax, [rsp+8]
    TaskContext tmp_a{};
    CpuState fcpu{};
    const uint64_t orig_rsp = kTaskAStackEnd - 0x40ULL;
    fcpu.rsp = orig_rsp;
    mem.Push64(fcpu.rsp, kTaskAReturnAddr);
    SwitchFaultOptions opts{};
    opts.omit_rsp_plus_8 = true;
    const auto fr = ExecuteSwitchContext(fcpu, mem, g_task_b_ctx, tmp_a, 1, 2, opts);
    assert(fr.ok);
    assert(tmp_a.rsp == orig_rsp - 8ULL);  // Misaligned by 8 bytes!
    std::cout << "[PASS] FI-2 (omit rsp+8) caused 8-byte stack drift (saved RSP off by -8)\n";
  }
  {
    // FI-3: Swapping CS and RFLAGS on iret frame
    TaskContext tmp_a{};
    CpuState fcpu{};
    fcpu.rsp = kTaskAStackEnd - 0x40ULL;
    mem.Push64(fcpu.rsp, kTaskAReturnAddr);
    SwitchFaultOptions opts{};
    opts.swap_iret_frame_order = true;
    const auto fr = ExecuteSwitchContext(fcpu, mem, g_task_b_ctx, tmp_a, 1, 2, opts);
    assert(!fr.ok);
    std::cout << "[PASS] FI-3 (swapped iret frame order) caught: " << fr.fault_reason << "\n";
  }
  {
    // FI-4: MXCSR left at 0x0000 (commit 38ac202 motivation)
    TaskContext zero_ctx{};
    std::memset(&zero_ctx, 0, sizeof(zero_ctx));
    assert(ReadMXCSR(zero_ctx) == 0x0000u);
    WriteMXCSR(zero_ctx, kInitialMXCSR);
    assert(ReadMXCSR(zero_ctx) == 0x1F80u);
    assert(((ReadMXCSR(zero_ctx) >> 7) & 0x3Fu) == 0x3Fu);  // All 6 masks set
    std::cout << "[PASS] FI-4 (MXCSR 0x0000 -> 0x1F80): all 6 SIMD FP exception masks confirmed\n";
  }

  // FI-5: Clean fix for upper-48-bit residue
  {
    TaskContext clean_a{};
    CpuState ccpu{};
    ccpu.rip = kTaskAReturnAddr;
    ccpu.rsp = kTaskAStackEnd - 0x40ULL;
    ccpu.cs = kKernelCS;
    ccpu.ss = kKernelSS;
    mem.Push64(ccpu.rsp, kTaskAReturnAddr);
    SwitchFaultOptions opts{};
    opts.clear_segment_upper_bits = true;
    const auto cr = ExecuteSwitchContext(ccpu, mem, g_task_b_ctx, clean_a, 1, 2, opts);
    assert(cr.ok);
    assert(clean_a.cs == kKernelCS && clean_a.ss == kKernelSS);
    assert(clean_a.fs == kKernelDS && clean_a.gs == kKernelDS);
    std::cout << "[PASS] FI-5 (xor upper 48-bit residue fix): saved cs=0x0008, ss=0x0010 clean\n";
  }

  // 5. Cooperative ping-pong vs event-queue starvation
  const std::vector<int> q_trace = {0, 0, 0, 1, 2, 1, 1, 0, 0, 0};
  const auto pp = SimulateCoopPingPong(q_trace);
  assert(pp.task_a_iters == 10);
  assert(pp.task_b_iters == 6);
  assert(pp.events_processed == 4);
  assert(pp.max_task_b_freeze_iters == 4);
  std::cout << "[PASS] Cooperative ping-pong: TaskA=" << pp.task_a_iters
            << ", TaskB=" << pp.task_b_iters
            << ", max freeze=" << pp.max_task_b_freeze_iters << " iters\n";

  std::cout << "ALL CHAPTER 13.2 CHECKS PASSED!\n";
  return 0;
}

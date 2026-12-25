// Chapter 13.3: Preemptive Multitasking with Timer Interrupt (osbook_day13b)
// Host-side C++20 standalone verification program covering:
//   1. Exact osbook_day13b constants & layout (kTimerFreq=100, kTaskTimerPeriod=2,
//      kTaskTimerValue=INT_MIN, TaskContext 704 B, task_b_ctx.rsi=43)
//   2. TimerManager::Tick() min-heap simulation with kTaskTimerValue self-rearm
//      and same-tick coalescing alongside normal user timers (kTextboxCursorTimer)
//   3. Local APIC ISR/EOI priority arbitration & two-stage RFLAGS.IF lifecycle
//      across Interrupt Gate (0x8E00) -> SwitchContext -> o64 iret -> IRETQ unwind
//   4. Nested interrupt stack-frame preservation on independent TaskA/TaskB stacks
//   5. Preemptive (day13b) vs Cooperative (day13a) timeline under burst events
//      and HLT idle wakeup behavior
//   6. Six Fault Injection scenarios (EOI-after-switch deadlock, immediate switch
//      inside Tick(), sentinel/timer value collision, init-order #GP(0), missing
//      re-arm, and unmasked reentrant IRQ stack growth)
//   7. Preview of Chapter 13.4 data-race hazard (mid-Draw preemption detection)
//
// Build & run:
//   g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fsanitize=address,undefined
//       src/ch13/os_chapter13_preemptive_multitasking.cpp -o /tmp/ch13_preemptive && /tmp/ch13_preemptive

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <queue>
#include <string>
#include <vector>

namespace ch13_preemptive {

// ---------------------------------------------------------------------------
// 1. Exact osbook_day13b types & constants
// ---------------------------------------------------------------------------
struct TaskContext {
  uint64_t cr3, rip, rflags, reserved1;               // offset 0x00 (32 B)
  uint64_t cs, ss, fs, gs;                            // offset 0x20 (32 B)
  uint64_t rax, rbx, rcx, rdx, rdi, rsi, rsp, rbp;    // offset 0x40 (64 B)
  uint64_t r8, r9, r10, r11, r12, r13, r14, r15;      // offset 0x80 (64 B)
  std::array<uint8_t, 512> fxsave_area;               // offset 0xC0 (512 B)
} __attribute__((packed));

static_assert(sizeof(TaskContext) == 704);
static_assert(sizeof(TaskContext) == 0x2C0);
static_assert(offsetof(TaskContext, rflags) == 0x10);
static_assert(offsetof(TaskContext, rsi) == 0x68);
static_assert(offsetof(TaskContext, rsp) == 0x70);
static_assert(offsetof(TaskContext, fxsave_area) == 0xC0);

constexpr int kTimerFreq = 100;  // 100 Hz -> 10 ms/tick
constexpr int kTaskTimerPeriod = static_cast<int>(kTimerFreq * 0.02);
constexpr int kTaskTimerValue = std::numeric_limits<int>::min();
constexpr int kTextboxCursorTimer = 1;
constexpr int kTimer05Sec = static_cast<int>(kTimerFreq * 0.5);
constexpr int kSentinelValue = -1;
constexpr uint64_t kTaskBInitRdi = 1;
constexpr uint64_t kTaskBInitRsi = 43;  // commit 9475ec7 (42 -> 43)
constexpr uint64_t kInitialRFlags = 0x0202ULL;  // IF=1, bit1=1
constexpr uint8_t kVecXHCI = 0x40;
constexpr uint8_t kVecLAPICTimer = 0x41;

static_assert(kTaskTimerPeriod == 2, "20 ms period at 100 Hz must be 2 ticks");
static_assert(kTaskTimerValue == -2147483648, "kTaskTimerValue must be INT32_MIN");
static_assert(kTimer05Sec == 50, "0.5 s at 100 Hz must be 50 ticks");
static_assert(kTaskTimerValue != kSentinelValue);
static_assert(kTaskTimerValue != kTextboxCursorTimer);
static_assert(kVecLAPICTimer > kVecXHCI, "LAPIC timer vector outranks xHCI");
static_assert(alignof(TaskContext) == 1, "packed TaskContext needs alignas(16) on instances");

// ---------------------------------------------------------------------------
// 2. Timer / Message / TimerManager (faithful to osbook_day13b kernel/timer.*)
// ---------------------------------------------------------------------------
struct Message {
  enum Type { kInterruptXHCI, kTimerTimeout, kKeyPush };
  Type type;
  unsigned long timeout = 0;
  int value = 0;
};

class Timer {
 public:
  Timer(unsigned long timeout, int value) : timeout_{timeout}, value_{value} {}
  unsigned long Timeout() const { return timeout_; }
  int Value() const { return value_; }

 private:
  unsigned long timeout_;
  int value_;
};

inline bool operator<(const Timer& lhs, const Timer& rhs) {
  return lhs.Timeout() > rhs.Timeout();  // min-heap ordering
}

class TimerManager {
 public:
  explicit TimerManager(std::vector<Message>& msg_queue,
                        int task_timer_value = kTaskTimerValue,
                        bool rearm_task_timer = true)
      : msg_queue_{msg_queue},
        task_timer_value_{task_timer_value},
        rearm_task_timer_{rearm_task_timer} {
    timers_.push(Timer{std::numeric_limits<unsigned long>::max(), kSentinelValue});
  }

  void AddTimer(const Timer& timer) { timers_.push(timer); }

  bool Tick() {
    ++tick_;
    bool task_timer_timeout = false;
    while (true) {
      const auto& t = timers_.top();
      if (t.Timeout() > tick_) {
        break;
      }
      if (t.Value() == kSentinelValue) {
        break;  // defensive guard for Fault Injection FI-3
      }
      if (t.Value() == task_timer_value_) {
        task_timer_timeout = true;
        timers_.pop();
        if (rearm_task_timer_) {
          timers_.push(Timer{tick_ + kTaskTimerPeriod, task_timer_value_});
        }
        continue;
      }
      Message m{Message::kTimerTimeout, t.Timeout(), t.Value()};
      msg_queue_.push_back(m);
      timers_.pop();
    }
    return task_timer_timeout;
  }

  unsigned long CurrentTick() const { return tick_; }
  std::size_t QueueSize() const { return timers_.size(); }

 private:
  unsigned long tick_{0};
  std::priority_queue<Timer> timers_{};
  std::vector<Message>& msg_queue_;
  int task_timer_value_;
  bool rearm_task_timer_;
};

// ---------------------------------------------------------------------------
// 3. LAPIC ISR & Preemptive Dual-Task Kernel Simulator
// ---------------------------------------------------------------------------
struct LapicState {
  uint8_t isr_active_vec = 0;  // 0 = none in service; highest active vector otherwise

  bool CanDeliver(uint8_t vec) const {
    if (isr_active_vec == 0) {
      return true;
    }
    // Priority class is upper nibble (vec >> 4); equal or lower is blocked by ISR.
    return (vec >> 4) > (isr_active_vec >> 4);
  }

  void AcceptInterrupt(uint8_t vec) {
    assert(CanDeliver(vec));
    isr_active_vec = vec;
  }

  void NotifyEndOfInterrupt() { isr_active_vec = 0; }
};

struct KernelSimResult {
  unsigned long final_tick = 0;
  int switch_count = 0;
  int task_a_iters = 0;
  int task_b_iters = 0;
  int delivered_timer_irqs = 0;
  int blocked_timer_irqs = 0;
  int blocked_xhci_irqs = 0;
  int cursor_timeouts_enqueued = 0;
  int max_stack_depth_a = 0;
  int max_stack_depth_b = 0;
  int draw_race_hits = 0;
  std::size_t final_timer_heap_size = 0;
  bool deadlocked = false;
  std::string fault_reason;
  std::vector<std::string> events;
};

struct SimConfig {
  int total_ticks = 120;
  bool eoi_before_switch = true;
  bool immediate_switch_in_tick = false;
  bool init_task_before_ctx_ready = false;
  bool rearm_task_timer = true;
  bool interrupt_gate_clears_if = true;
  int task_timer_value_override = kTaskTimerValue;
  bool enqueue_cursor_timer_at_50 = true;
  bool simulate_xhci_burst = true;
  bool task_a_halts_when_idle = true;
};

KernelSimResult RunPreemptiveSim(const SimConfig& cfg) {
  KernelSimResult res;
  std::vector<Message> main_queue;
  TimerManager tm(main_queue, cfg.task_timer_value_override, cfg.rearm_task_timer);
  LapicState lapic;

  alignas(16) TaskContext task_a_ctx{};
  alignas(16) TaskContext task_b_ctx{};
  TaskContext* current_task = nullptr;

  bool task_b_started = false;
  bool task_b_ctx_ready = false;
  bool cpu_if = true;
  int stack_depth_a = 0;
  int stack_depth_b = 0;
  bool task_a_in_draw = false;
  bool task_b_in_draw = false;
  bool task_a_halted = false;

  auto prepare_task_b_ctx = [&]() {
    task_b_ctx = TaskContext{};
    task_b_ctx.rip = 0xFFFF800000104500ULL;
    task_b_ctx.rdi = kTaskBInitRdi;
    task_b_ctx.rsi = kTaskBInitRsi;
    task_b_ctx.cr3 = 0x00105000ULL;
    task_b_ctx.rflags = kInitialRFlags;
    task_b_ctx.cs = 0x08;
    task_b_ctx.ss = 0x10;
    task_b_ctx.rsp = 0x00209FF8ULL;  // (0x20A000 & ~0xf) - 8
    uint32_t mxcsr = 0x1F80u;
    std::memcpy(&task_b_ctx.fxsave_area[24], &mxcsr, sizeof(mxcsr));
    task_b_ctx_ready = true;
  };

  auto initialize_task = [&]() {
    current_task = &task_a_ctx;
    tm.AddTimer(Timer{tm.CurrentTick() + kTaskTimerPeriod, cfg.task_timer_value_override});
  };

  if (cfg.enqueue_cursor_timer_at_50) {
    tm.AddTimer(Timer{kTimer05Sec, kTextboxCursorTimer});
  }

  if (cfg.init_task_before_ctx_ready) {
    initialize_task();  // FI-4: task_b_ctx still zeroed!
  } else {
    prepare_task_b_ctx();
    initialize_task();
  }

  auto do_switch_task = [&](bool from_irq) -> bool {
    TaskContext* old_ctx = current_task;
    TaskContext* next_ctx = (current_task == &task_a_ctx) ? &task_b_ctx : &task_a_ctx;

    // Save current IF into old_ctx->rflags (matching pushfq in SwitchContext).
    old_ctx->rflags = cpu_if ? kInitialRFlags : 0x0002ULL;
    if (old_ctx == &task_a_ctx && from_irq) {
      stack_depth_a += 1;  // IRQ frame + handler frame frozen on TaskA's stack
      res.max_stack_depth_a = std::max(res.max_stack_depth_a, stack_depth_a);
    } else if (old_ctx == &task_b_ctx && from_irq) {
      stack_depth_b += 1;  // IRQ frame + handler frame frozen on TaskB's stack
      res.max_stack_depth_b = std::max(res.max_stack_depth_b, stack_depth_b);
    }

    if (next_ctx == &task_b_ctx && !task_b_ctx_ready) {
      res.deadlocked = true;
      res.fault_reason = "GP(0): o64 iret to uninitialized task_b_ctx (rip=0, rsp=0)";
      return false;
    }

    // Track data-race hazard preview for Chapter 13.4.
    if (old_ctx == &task_a_ctx && task_a_in_draw && task_b_started) {
      res.draw_race_hits += 1;
    }
    if (old_ctx == &task_b_ctx && task_b_in_draw) {
      res.draw_race_hits += 1;
    }

    current_task = next_ctx;
    res.switch_count += 1;

    // o64 iret loads next_ctx->rflags
    cpu_if = (next_ctx->rflags & (1ULL << 9)) != 0;

    if (next_ctx == &task_b_ctx && !task_b_started) {
      task_b_started = true;
      assert(cpu_if == true);  // initial task_b_ctx.rflags == 0x202
    } else {
      // Unwind suspended SwitchTask -> LAPICTimerOnInterrupt -> IRETQ
      if (next_ctx == &task_a_ctx && stack_depth_a > 0) {
        stack_depth_a -= 1;
      } else if (next_ctx == &task_b_ctx && stack_depth_b > 0) {
        stack_depth_b -= 1;
      }
      if (!cfg.interrupt_gate_clears_if) {
        // Reentrant IRQ already grew stack unconditionally.
      } else {
        // Upon IRETQ returning to interrupted task body, original IF=1 resumes.
        cpu_if = true;
      }
    }
    return true;
  };

  for (int t = 1; t <= cfg.total_ticks; ++t) {
    // Periodic work in whichever task owns the CPU before the tick interrupt fires.
    if (current_task == &task_a_ctx) {
      if (!task_a_halted || !main_queue.empty()) {
        task_a_halted = false;
        task_a_in_draw = (t % 3 == 0);
        res.task_a_iters += 1;
        if (!main_queue.empty()) {
          main_queue.erase(main_queue.begin());
        } else if (cfg.task_a_halts_when_idle) {
          task_a_halted = true;
        }
      }
    } else {
      task_b_in_draw = (t % 2 == 0);
      res.task_b_iters += 1;
    }

    // Attempt xHCI mouse IRQ during burst window (ticks 25..35)
    if (cfg.simulate_xhci_burst && t >= 25 && t <= 35) {
      if (lapic.CanDeliver(kVecXHCI)) {
        main_queue.push_back(Message{Message::kInterruptXHCI, 0, 0});
        lapic.AcceptInterrupt(kVecXHCI);
        lapic.NotifyEndOfInterrupt();
      } else {
        res.blocked_xhci_irqs += 1;
      }
    }

    // Check if CPU accepts LAPIC timer interrupt (vector 0x41)
    if (!lapic.CanDeliver(kVecLAPICTimer)) {
      res.blocked_timer_irqs += 1;
      res.deadlocked = true;
      if (res.fault_reason.empty()) {
        res.fault_reason = "LAPIC ISR[0x41] stuck: EOI omitted before SwitchTask()";
      }
      continue;
    }

    if (!cpu_if && cfg.interrupt_gate_clears_if) {
      res.blocked_timer_irqs += 1;
      continue;
    }

    // Hardware enters Interrupt Gate: push frame, clear IF if configured, set ISR.
    lapic.AcceptInterrupt(kVecLAPICTimer);
    if (cfg.interrupt_gate_clears_if) {
      cpu_if = false;
    }
    res.delivered_timer_irqs += 1;

    // Wake halted CPU on timer interrupt (even when TaskA was in sti;hlt).
    if (current_task == &task_a_ctx) {
      task_a_halted = false;
    }

    // Simulate nested IRQ fault (FI-6) when IF is not cleared by Interrupt Gate.
    if (!cfg.interrupt_gate_clears_if) {
      stack_depth_a += 1;
      res.max_stack_depth_a = std::max(res.max_stack_depth_a, stack_depth_a);
      if (stack_depth_a >= 8) {
        res.deadlocked = true;
        res.fault_reason = "Reentrant IRQ storm: stack depth exploded with IF=1";
        break;
      }
    }

    if (cfg.immediate_switch_in_tick) {
      // FI-2: Calling SwitchTask() immediately inside Tick() skips same-tick timers & EOI.
      bool is_task_tick = (t % kTaskTimerPeriod == 0);
      if (is_task_tick) {
        if (!do_switch_task(true)) {
          break;
        }
        // EOI was never reached before switching out!
        res.fault_reason = "Same-tick user timer starved & EOI skipped (immediate SwitchTask)";
        res.deadlocked = true;
        continue;
      }
      tm.Tick();
      lapic.NotifyEndOfInterrupt();
      cpu_if = true;  // IRETQ restores IF=1
      continue;
    }

    const std::size_t q_before = main_queue.size();
    const bool task_timeout = tm.Tick();
    res.cursor_timeouts_enqueued += static_cast<int>(main_queue.size() - q_before);

    if (cfg.eoi_before_switch) {
      lapic.NotifyEndOfInterrupt();
      if (task_timeout) {
        if (!do_switch_task(true)) {
          break;
        }
      } else {
        cpu_if = true;  // IRETQ restores IF=1
      }
    } else {
      // FI-1: EOI placed after SwitchTask() -> stuck inside SwitchContext!
      if (task_timeout) {
        if (!do_switch_task(true)) {
          break;
        }
        // Never reaches NotifyEndOfInterrupt() until switched back (which never happens).
      } else {
        lapic.NotifyEndOfInterrupt();
        cpu_if = true;
      }
    }
  }

  res.final_tick = tm.CurrentTick();
  res.final_timer_heap_size = tm.QueueSize();
  return res;
}

// ---------------------------------------------------------------------------
// 4. IEEE 754 check for static_cast<int>(kTimerFreq * 0.02)
// ---------------------------------------------------------------------------
struct PeriodRoundingCheck {
  int freq;
  int actual_truncated;
  int exact_expected;
  bool mismatch;
};

std::vector<PeriodRoundingCheck> CheckTimerPeriodRounding() {
  std::vector<PeriodRoundingCheck> out;
  const int freqs[] = {50, 100, 150, 200, 250, 300, 350, 500, 1000};
  for (int f : freqs) {
    int trunc_val = static_cast<int>(f * 0.02);
    int exact = (f * 2) / 100;
    out.push_back({f, trunc_val, exact, trunc_val != exact});
  }
  return out;
}

// ---------------------------------------------------------------------------
// 5. Verification suite
// ---------------------------------------------------------------------------
void RunAllTests() {
  // (1) Normal osbook_day13b execution (120 ticks = 1.2 s)
  SimConfig normal;
  KernelSimResult ok = RunPreemptiveSim(normal);
  assert(!ok.deadlocked);
  assert(ok.final_tick == 120);
  assert(ok.delivered_timer_irqs == 120);
  assert(ok.switch_count == 60);  // every 2 ticks (20 ms)
  assert(ok.blocked_timer_irqs == 0);
  assert(ok.blocked_xhci_irqs == 0);
  assert(ok.cursor_timeouts_enqueued == 1);  // tick 50 coalesced with task timer!
  assert(ok.task_a_iters > 0 && ok.task_b_iters > 0);
  assert(ok.max_stack_depth_a <= 1 && ok.max_stack_depth_b <= 1);
  assert(ok.draw_race_hits > 0);  // motivates Chapter 13.4!

  // (2) FI-1: EOI after SwitchTask() -> LAPIC ISR[0x41] deadlock
  SimConfig fi1;
  fi1.eoi_before_switch = false;
  KernelSimResult r1 = RunPreemptiveSim(fi1);
  assert(r1.deadlocked);
  assert(r1.switch_count == 1);  // switched to TaskB once, then frozen forever
  assert(r1.blocked_timer_irqs > 100);
  assert(r1.blocked_xhci_irqs == 11);  // ticks 25..35 all blocked!

  // (3) FI-2: Immediate SwitchTask inside Tick()
  SimConfig fi2;
  fi2.immediate_switch_in_tick = true;
  KernelSimResult r2 = RunPreemptiveSim(fi2);
  assert(r2.deadlocked);
  assert(r2.cursor_timeouts_enqueued == 0);

  // (4) FI-3: kTaskTimerValue collision with kTextboxCursorTimer (1) at even tick 50
  //     Cursor timeout vanishes AND duplicate task timers accumulate in min-heap!
  SimConfig fi3;
  fi3.task_timer_value_override = kTextboxCursorTimer;
  KernelSimResult r3 = RunPreemptiveSim(fi3);
  assert(r3.cursor_timeouts_enqueued == 0);
  assert(r3.final_timer_heap_size == ok.final_timer_heap_size + 1);
  assert(r3.switch_count == ok.switch_count);

  // (5) FI-4: InitializeTask() before task_b_ctx setup -> #GP(0)
  SimConfig fi4;
  fi4.init_task_before_ctx_ready = true;
  KernelSimResult r4 = RunPreemptiveSim(fi4);
  assert(r4.deadlocked);
  assert(r4.fault_reason.find("GP(0)") != std::string::npos);

  // (6) FI-5: Missing task-timer re-arm -> single context switch only
  SimConfig fi5;
  fi5.rearm_task_timer = false;
  KernelSimResult r5 = RunPreemptiveSim(fi5);
  assert(!r5.deadlocked);
  assert(r5.switch_count == 1);
  assert(r5.task_a_iters == 2);  // stuck in TaskB forever after tick 2

  // (7) FI-6: IF not cleared by Interrupt Gate -> reentrant stack explosion
  SimConfig fi6;
  fi6.interrupt_gate_clears_if = false;
  KernelSimResult r6 = RunPreemptiveSim(fi6);
  assert(r6.deadlocked);
  assert(r6.max_stack_depth_a >= 8);

  // (8) Direct TimerManager same-tick coalescing verification
  std::vector<Message> q;
  TimerManager tm(q);
  tm.AddTimer(Timer{50, kTaskTimerValue});
  tm.AddTimer(Timer{50, kTextboxCursorTimer});
  bool fired = false;
  for (int i = 1; i <= 50; ++i) {
    fired = tm.Tick();
    if (i < 50) {
      assert(!fired);
      assert(q.empty());
    }
  }
  assert(fired == true);
  assert(q.size() == 1);
  assert(q[0].value == kTextboxCursorTimer);
  assert(q[0].timeout == 50);
  // Confirm next task timer was re-armed at tick 50 + 2 = 52
  assert(tm.Tick() == false);
  assert(tm.Tick() == true);
  assert(tm.CurrentTick() == 52);

  // (9) Print concise report
  std::cout << "=== Chapter 13.3 Preemptive Multitasking (osbook_day13b) C++20 Verification ===\n";
  std::cout << "TaskContext: sizeof=" << sizeof(TaskContext)
            << " B (0x" << std::hex << sizeof(TaskContext) << std::dec << ")"
            << ", alignof(packed)=" << alignof(TaskContext) << "\n";
  std::cout << "Constants: kTimerFreq=" << kTimerFreq
            << " Hz, kTaskTimerPeriod=" << kTaskTimerPeriod
            << " ticks (" << (kTaskTimerPeriod * 1000 / kTimerFreq) << " ms)"
            << ", kTaskTimerValue=" << kTaskTimerValue
            << ", task_b_ctx.rsi=" << kTaskBInitRsi << "\n";
  std::cout << "[OK] Normal day13b (120 ticks): switches=" << ok.switch_count
            << ", task_a_iters=" << ok.task_a_iters
            << ", task_b_iters=" << ok.task_b_iters
            << ", cursor_timeouts=" << ok.cursor_timeouts_enqueued
            << ", max_stack_depth=(A:" << ok.max_stack_depth_a
            << ", B:" << ok.max_stack_depth_b << ")"
            << ", draw_race_hits=" << ok.draw_race_hits << "\n";
  std::cout << "[FI-1] EOI after SwitchTask: deadlocked=" << r1.deadlocked
            << ", switches=" << r1.switch_count
            << ", blocked_timer=" << r1.blocked_timer_irqs
            << ", blocked_xhci=" << r1.blocked_xhci_irqs << "\n";
  std::cout << "[FI-2] Immediate Switch in Tick: deadlocked=" << r2.deadlocked
            << ", cursor_timeouts=" << r2.cursor_timeouts_enqueued << "\n";
  std::cout << "[FI-3] Timer value collision (1): switches=" << r3.switch_count
            << ", cursor_timeouts=" << r3.cursor_timeouts_enqueued
            << ", heap_size=" << r3.final_timer_heap_size
            << " (normal=" << ok.final_timer_heap_size << ")\n";
  std::cout << "[FI-4] Init before ctx ready: " << r4.fault_reason << "\n";
  std::cout << "[FI-5] Missing re-arm: switches=" << r5.switch_count
            << ", task_a_iters=" << r5.task_a_iters << "\n";
  std::cout << "[FI-6] Reentrant IRQ (IF=1): max_stack_depth_a=" << r6.max_stack_depth_a
            << ", reason=" << r6.fault_reason << "\n";

  const auto checks = CheckTimerPeriodRounding();
  std::cout << "IEEE754 check static_cast<int>(freq * 0.02):";
  for (const auto& c : checks) {
    if (c.mismatch) {
      std::cout << " [MISMATCH freq=" << c.freq
                << " got=" << c.actual_truncated
                << " exp=" << c.exact_expected << "]";
    }
  }
  std::cout << " (freq=100 -> " << static_cast<int>(100 * 0.02) << ", exact)\n";
  std::cout << "ALL CHECKS PASSED!\n";
}

}  // namespace ch13_preemptive

int main() {
  ch13_preemptive::RunAllTests();
  return 0;
}

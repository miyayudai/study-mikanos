// Chapter 13.4: Verifying Concurrent Execution (osbook_day13c)
// Self-contained C++20 host verification for:
//   1. osbook_day13c timer period switch (0.02s -> 1.0s) and tick quantization
//   2. 0.5s cursor timer aliasing (double-toggle burst) under 1.0s quantum
//   3. Window geometry & default 40px gap vs drag-induced overlap
//   4. Shared mutable back_buffer_ tearing simulation (unprotected vs cli/sti vs message queue)
//   5. Non-atomic Read-Modify-Write lost update & torn 10-digit counter string
//   6. cli/sti critical section discipline, forgotten sti freeze, and Draw() IF=0 latency
//   7. Static & runtime invariant checks reflecting kernel/timer.hpp, task.cpp, layer.cpp, main.cpp

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace mikan_ch13_4 {

// ---- Constants matching osbook_day13c kernel/timer.hpp & kernel/main.cpp ----
constexpr int kTimerFreq = 100;
constexpr int kTaskTimerPeriodDay13b = static_cast<int>(kTimerFreq * 0.02);  // 2 ticks (20 ms)
constexpr int kTaskTimerPeriodDay13c = static_cast<int>(kTimerFreq * 1.0);   // 100 ticks (1000 ms)
constexpr int kTaskTimerValue = std::numeric_limits<int>::min();
constexpr int kTextboxCursorTimer = 1;
constexpr int kTimer05Sec = static_cast<int>(kTimerFreq * 0.5);              // 50 ticks (500 ms)

static_assert(kTaskTimerPeriodDay13b == 2);
static_assert(kTaskTimerPeriodDay13c == 100);
static_assert(kTaskTimerPeriodDay13c == 50 * kTaskTimerPeriodDay13b);
static_assert(kTimer05Sec == 50);
static_assert(kTaskTimerPeriodDay13c / kTimer05Sec == 2);
static_assert(kTaskTimerValue == -2147483648);
static_assert(kTaskTimerValue != kTextboxCursorTimer);

// ---- Window Geometry matching osbook_day13c kernel/main.cpp ----
struct Rect {
  int x;
  int y;
  int w;
  int h;

  constexpr int Right() const { return x + w; }
  constexpr int Bottom() const { return y + h; }
};

constexpr bool Intersects(const Rect& a, const Rect& b) {
  return (a.x < b.Right()) && (b.x < a.Right()) &&
         (a.y < b.Bottom()) && (b.y < a.Bottom());
}

constexpr int OverlapArea(const Rect& a, const Rect& b) {
  if (!Intersects(a, b)) return 0;
  const int ox = std::min(a.Right(), b.Right()) - std::max(a.x, b.x);
  const int oy = std::min(a.Bottom(), b.Bottom()) - std::max(a.y, b.y);
  return ox * oy;
}

constexpr Rect kTaskBWindow{100, 100, 160, 52};
constexpr Rect kMainWindow{300, 100, 160, 52};
constexpr Rect kTextWindow{350, 200, 160, 52};

static_assert(!Intersects(kTaskBWindow, kMainWindow));
static_assert(kMainWindow.x - kTaskBWindow.Right() == 40);
static_assert(!Intersects(kTaskBWindow, kTextWindow));
static_assert(!Intersects(kMainWindow, kTextWindow));
// Moving TaskB Window right by +40 px still only touches edge (half-open); +41 px overlaps!
static_assert(!Intersects(Rect{140, 100, 160, 52}, kMainWindow));
static_assert(Intersects(Rect{141, 100, 160, 52}, kMainWindow));
static_assert(OverlapArea(Rect{180, 100, 160, 52}, kMainWindow) == 40 * 52);

// ---- 1. Quantum comparison & 0.5s cursor timer aliasing ----
struct QuantumSimResult {
  int quantum_ticks;
  int total_switches;
  int task_a_displayed_updates;
  int cursor_fire_total;
  int cursor_burst_pairs;
  int max_input_latency_ms;
  int max_tick_jump;
  std::vector<int> main_window_ticks;
};

QuantumSimResult SimulateQuantum(int total_ticks, int quantum_ticks) {
  QuantumSimResult res{};
  res.quantum_ticks = quantum_ticks;

  int current_task = 0;  // 0: TaskA, 1: TaskB
  int pending_cursor_msgs = 0;
  int next_cursor_tick = kTimer05Sec;
  int last_displayed_tick = 0;
  bool first_display = true;
  int consecutive_task_b_ticks = 0;

  // Model periodic key events arriving every 17 ticks
  int max_wait_ticks = 0;

  for (int tick = 1; tick <= total_ticks; ++tick) {
    // Hardware timer fires cursor event every 50 ticks
    while (tick >= next_cursor_tick) {
      ++pending_cursor_msgs;
      ++res.cursor_fire_total;
      next_cursor_tick += kTimer05Sec;
    }

    if (current_task == 0) {
      consecutive_task_b_ticks = 0;
      if (first_display || (tick - last_displayed_tick >= quantum_ticks) || (tick % 10 == 0)) {
        res.main_window_ticks.push_back(tick);
        if (!first_display) {
          res.max_tick_jump = std::max(res.max_tick_jump, tick - last_displayed_tick);
        }
        last_displayed_tick = tick;
        first_display = false;
        ++res.task_a_displayed_updates;
      }
      // Consume queued cursor timeouts immediately when TaskA runs
      if (pending_cursor_msgs >= 2) {
        ++res.cursor_burst_pairs;
      }
      pending_cursor_msgs = 0;
    } else {
      ++consecutive_task_b_ticks;
      max_wait_ticks = std::max(max_wait_ticks, consecutive_task_b_ticks);
    }

    // Preemptive task switch at quantum boundary
    if (tick % quantum_ticks == 0) {
      current_task = 1 - current_task;
      ++res.total_switches;
    }
  }

  res.max_input_latency_ms = max_wait_ticks * (1000 / kTimerFreq);
  return res;
}

// ---- 2. Shared mutable back_buffer_ tearing simulation ----
struct FrameBuffer2D {
  int w;
  int h;
  std::vector<uint32_t> pixels;

  FrameBuffer2D(int width, int height)
      : w(width), h(height), pixels(static_cast<size_t>(width * height), 0x000000u) {}

  void WriteRow(int y, uint32_t color) {
    for (int x = 0; x < w; ++x) {
      pixels[static_cast<size_t>(y * w + x)] = color;
    }
  }

  bool IsUniform() const {
    if (pixels.empty()) return true;
    const uint32_t first = pixels[0];
    return std::all_of(pixels.begin(), pixels.end(), [first](uint32_t c) { return c == first; });
  }
};

enum class ProtectionMode {
  kNone,          // osbook_day13c actual behavior
  kCliStiDraw,    // wrap entire Draw() with cli/sti (blocks IRQs during render)
  kLayerMsgQueue, // Chapter 15 approach: delegate all Draw() to TaskA via queue
};

struct BackBufferRaceStats {
  int frames_presented;
  int torn_frames;
  int max_if_off_us;
  int dropped_xhci_irqs;
};

BackBufferRaceStats SimulateBackBufferRace(int rounds, bool overlapped, ProtectionMode mode) {
  constexpr int kWidth = 40;
  constexpr int kHeight = 20;
  constexpr int kDrawRowUs = 25;         // 20 rows * 25 us = 500 us draw critical section
  constexpr int kXhciBudgetUs = 250;     // simulated tight IRQ deadline
  constexpr uint32_t kTaskAColor = 0x1565C0u;
  constexpr uint32_t kTaskBColor = 0x2E7D32u;

  FrameBuffer2D back_buffer(kWidth, kHeight);
  FrameBuffer2D screen(kWidth, kHeight);
  BackBufferRaceStats stats{};

  for (int r = 0; r < rounds; ++r) {
    // TaskB starts drawing into shared back_buffer_
    const bool preempt_mid_draw = (mode == ProtectionMode::kNone) && overlapped && (r % 3 == 0);
    const int split_row = kHeight / 2;

    if (mode == ProtectionMode::kLayerMsgQueue) {
      // Only TaskA touches back_buffer_ & screen_; short queue push under cli/sti (~1 us)
      stats.max_if_off_us = std::max(stats.max_if_off_us, 1);
      for (int y = 0; y < kHeight; ++y) back_buffer.WriteRow(y, kTaskBColor);
      screen.pixels = back_buffer.pixels;
      ++stats.frames_presented;
      if (!screen.IsUniform()) ++stats.torn_frames;
      continue;
    }

    if (mode == ProtectionMode::kCliStiDraw) {
      const int hold_us = kHeight * kDrawRowUs;
      stats.max_if_off_us = std::max(stats.max_if_off_us, hold_us);
      if (hold_us > kXhciBudgetUs) {
        ++stats.dropped_xhci_irqs;
      }
      for (int y = 0; y < kHeight; ++y) back_buffer.WriteRow(y, kTaskBColor);
      screen.pixels = back_buffer.pixels;
      ++stats.frames_presented;
      if (!screen.IsUniform()) ++stats.torn_frames;
      continue;
    }

    // mode == ProtectionMode::kNone (osbook_day13c)
    stats.max_if_off_us = std::max(stats.max_if_off_us, 2);  // cli/sti only around tick/queue
    for (int y = 0; y < (preempt_mid_draw ? split_row : kHeight); ++y) {
      back_buffer.WriteRow(y, kTaskBColor);
    }

    if (preempt_mid_draw) {
      // Preempted mid-Draw(): TaskA overwrites entire shared back_buffer_ with TaskA's region
      for (int y = 0; y < kHeight; ++y) {
        back_buffer.WriteRow(y, kTaskAColor);
      }
      // Resume TaskB: finishes bottom half into already-clobbered back_buffer_!
      for (int y = split_row; y < kHeight; ++y) {
        back_buffer.WriteRow(y, kTaskBColor);
      }
    }

    // TaskB copies mixed back_buffer_ onto screen_
    screen.pixels = back_buffer.pixels;
    ++stats.frames_presented;
    if (!screen.IsUniform()) ++stats.torn_frames;
  }

  return stats;
}

// ---- 3. Non-atomic Read-Modify-Write lost update & torn 10-digit counter ----
struct RmwResult {
  int expected_total;
  int unprotected_total;
  int lost_updates;
  int protected_total;
};

RmwResult SimulateLostUpdates(int pairs) {
  int shared_unprotected = 0;
  int shared_protected = 0;
  int reg_a = 0;
  int reg_b = 0;

  for (int i = 0; i < pairs; ++i) {
    if (i % 2 == 0) {
      // Classic interleaving: A loads -> preempt -> B loads, adds, stores -> A adds, stores
      reg_a = shared_unprotected;
      reg_b = shared_unprotected;
      reg_b += 1;
      shared_unprotected = reg_b;
      reg_a += 1;
      shared_unprotected = reg_a;  // overwrites B's increment!
    } else {
      // Non-overlapping schedule
      reg_a = shared_unprotected + 1;
      shared_unprotected = reg_a;
      reg_b = shared_unprotected + 1;
      shared_unprotected = reg_b;
    }

    // cli/sti atomic critical section (uniprocessor)
    shared_protected += 1;
    shared_protected += 1;
  }

  return RmwResult{
      pairs * 2,
      shared_unprotected,
      pairs * 2 - shared_unprotected,
      shared_protected,
  };
}

// Torn counter string when reader observes buffer mid-write
std::string SimulateTornCounterString(bool preempt_mid_write) {
  char buf[11];
  std::memcpy(buf, "0000099999", 10);
  buf[10] = '\0';

  const char* next = "0000100000";
  if (!preempt_mid_write) {
    std::memcpy(buf, next, 10);
    return std::string(buf);
  }
  // Suppose Fill/Write loop updated first 5 chars before timer IRQ switched task
  std::memcpy(buf, next, 5);
  return std::string(buf);  // "0000199999" -> jump of +100,000!
}

// ---- 4. cli/sti discipline & forgotten sti deadlock ----
struct CliStiCheck {
  bool system_frozen;
  bool timer_irq_delivered;
  bool task_b_reached;
};

CliStiCheck SimulateForgottenSti(bool restore_sti) {
  bool cpu_if = true;
  // Enter critical section in TaskA
  cpu_if = false;  // cli
  // ... manipulate timer_manager or main_queue ...
  if (restore_sti) {
    cpu_if = true;  // sti
  }
  // Next LAPIC timer tick can only fire if IF == 1
  const bool timer_fired = cpu_if;
  const bool task_b_ran = timer_fired;
  return CliStiCheck{!timer_fired, timer_fired, task_b_ran};
}

// ---- 5. Same-value console interleaving check (TaskB initial printk vs Log) ----
std::string SimulateConsoleInterleave(bool protect_console) {
  const std::string msg_b = "TaskB: task_id=1, data=43\n";
  const std::string msg_a = "Log(kError): xHCI timeout\n";
  if (protect_console) {
    return msg_b + msg_a;
  }
  // Interleave mid-string at char 15 (cursor_column_ corrupted across tasks)
  return msg_b.substr(0, 15) + msg_a + msg_b.substr(15);
}

// ---- 6. Verify timer queue stays protected under cli/sti ----
bool VerifyProtectedTimerAndQueue() {
  std::deque<int> main_queue;
  // Producer (IRQ handler under IF=0) pushes events
  main_queue.push_back(1);
  main_queue.push_back(1);  // two 0.5s cursor events accumulated during 1.0s TaskB slice
  int popped = 0;
  bool cursor_visible = false;
  while (!main_queue.empty()) {
    main_queue.pop_front();
    cursor_visible = !cursor_visible;
    ++popped;
  }
  // Double toggle cancels out visually (aliasing / lost visible blink)!
  return (popped == 2) && (cursor_visible == false);
}

}  // namespace mikan_ch13_4

int main() {
  using namespace mikan_ch13_4;

  // Test 1: Quantum comparison (2 ticks / 20ms vs 100 ticks / 1.0s)
  const auto fast = SimulateQuantum(600, kTaskTimerPeriodDay13b);
  const auto slow = SimulateQuantum(600, kTaskTimerPeriodDay13c);
  assert(fast.total_switches == 300);
  assert(slow.total_switches == 6);
  assert(fast.cursor_fire_total == 12);
  assert(slow.cursor_fire_total == 12);
  assert(fast.cursor_burst_pairs == 0);
  assert(slow.cursor_burst_pairs == 2);  // tick=201 & 401 consume 2 queued timeouts (tick=600 awaits tick=601)
  assert(fast.max_input_latency_ms == 20);
  assert(slow.max_input_latency_ms == 1000);
  assert(slow.max_tick_jump >= 100);
  assert(fast.max_tick_jump < 20);

  // Test 2: Shared back_buffer_ tearing
  const auto non_overlap = SimulateBackBufferRace(120, false, ProtectionMode::kNone);
  const auto overlap_none = SimulateBackBufferRace(120, true, ProtectionMode::kNone);
  const auto overlap_cli = SimulateBackBufferRace(120, true, ProtectionMode::kCliStiDraw);
  const auto overlap_msg = SimulateBackBufferRace(120, true, ProtectionMode::kLayerMsgQueue);

  assert(non_overlap.torn_frames == 0);
  assert(overlap_none.torn_frames == 40);
  assert(overlap_cli.torn_frames == 0);
  assert(overlap_cli.max_if_off_us == 500);
  assert(overlap_cli.dropped_xhci_irqs == 120);
  assert(overlap_msg.torn_frames == 0);
  assert(overlap_msg.max_if_off_us == 1);
  assert(overlap_msg.dropped_xhci_irqs == 0);

  // Test 3: Read-Modify-Write lost update & torn counter string
  const auto rmw = SimulateLostUpdates(1000);
  assert(rmw.expected_total == 2000);
  assert(rmw.unprotected_total == 1500);
  assert(rmw.lost_updates == 500);
  assert(rmw.protected_total == 2000);

  const auto clean_str = SimulateTornCounterString(false);
  const auto torn_str = SimulateTornCounterString(true);
  assert(clean_str == "0000100000");
  assert(torn_str == "0000199999");

  // Test 4: Forgotten sti freezes entire system
  const auto ok_sti = SimulateForgottenSti(true);
  const auto bug_sti = SimulateForgottenSti(false);
  assert(!ok_sti.system_frozen && ok_sti.timer_irq_delivered && ok_sti.task_b_reached);
  assert(bug_sti.system_frozen && !bug_sti.timer_irq_delivered && !bug_sti.task_b_reached);

  // Test 5: Console printk interleaving
  const auto ok_con = SimulateConsoleInterleave(true);
  const auto bad_con = SimulateConsoleInterleave(false);
  assert(ok_con.find("TaskB: task_id=1, data=43\n") == 0);
  assert(bad_con.find("TaskB: task_id=Log(kError)") == 0);

  // Test 6: Cursor blink double-toggle aliasing
  assert(VerifyProtectedTimerAndQueue());

  std::cout << "[PASS] Ch13.4 osbook_day13c verification\n"
            << "  Quantum 20ms  : switches=" << fast.total_switches
            << ", max_lat=" << fast.max_input_latency_ms << "ms"
            << ", cursor_bursts=" << fast.cursor_burst_pairs << "\n"
            << "  Quantum 1000ms: switches=" << slow.total_switches
            << ", max_lat=" << slow.max_input_latency_ms << "ms"
            << ", cursor_bursts=" << slow.cursor_burst_pairs
            << ", max_tick_jump=" << slow.max_tick_jump << "\n"
            << "  BackBuffer    : non_overlap_torn=" << non_overlap.torn_frames
            << ", overlap_none_torn=" << overlap_none.torn_frames
            << ", overlap_cli_dropped_irq=" << overlap_cli.dropped_xhci_irqs
            << ", overlap_msg_torn=" << overlap_msg.torn_frames << "\n"
            << "  RMW lost      : " << rmw.lost_updates << " / " << rmw.expected_total
            << " (torn_str=" << torn_str << ")\n"
            << "  Forgotten sti : frozen=" << (bug_sti.system_frozen ? "true" : "false") << "\n"
            << "  Console race  : " << bad_con.substr(0, 32) << "...\n";
  return 0;
}

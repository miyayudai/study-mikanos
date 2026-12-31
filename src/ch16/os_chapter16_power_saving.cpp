/**
 * @file os_chapter16_power_saving.cpp
 * @brief Standalone C++20 verification for MikanOS Section 16.6 (osbook_day16f).
 *
 * Models the exact osbook_day16e -> osbook_day16f changes:
 *   - 87a4bad (2019-10-02): remove review tags in terminal.cpp (-8), terminal.hpp (-2)
 *   - 68e88c0 (2019-10-02): remove TaskB and task_b_window in main.cpp (-65)
 *
 * Quantifies:
 *   1. Exact diff stats, line counts, and TaskID shift (TaskTerminal: 4 -> 3).
 *   2. Exact window geometry & pixel redraw areas (8,320 px vs 105 px).
 *   3. Multi-level scheduler & HLT idle residency (day16e vs day16f vs bonus gated).
 *   4. S1-S6 audit: TASK.md note discrepancy, S2 IF=0 leak, S3 unconditional
 *      main_window redraw + spurious kLayerFinish wakeup, S5 100 Hz LAPIC wakeup.
 */

#include <array>
#include <cassert>
#include <cstdint>
#include <deque>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string_view>
#include <vector>

namespace mikan16f {

// ---- Exact repository diff constants (osbook_day16e -> osbook_day16f) ----
constexpr int kCommitCount = 2;
constexpr int kUniqueFileCount = 3;
constexpr int kTotalAdditions = 0;
constexpr int kTotalDeletions = 75;

constexpr int kMainCppBefore = 300;
constexpr int kMainCppAfter = 235;
constexpr int kTerminalCppBefore = 249;
constexpr int kTerminalCppAfter = 241;
constexpr int kTerminalHppBefore = 48;
constexpr int kTerminalHppAfter = 46;

static_assert(kMainCppBefore - kMainCppAfter == 65);
static_assert(kTerminalCppBefore - kTerminalCppAfter == 8);
static_assert(kTerminalHppBefore - kTerminalHppAfter == 2);
static_assert((kMainCppBefore - kMainCppAfter) +
                  (kTerminalCppBefore - kTerminalCppAfter) +
                  (kTerminalHppBefore - kTerminalHppAfter) ==
              kTotalDeletions);

// ---- Timer & Window geometry constants (osbook_day16f) ----
constexpr int kTimerFreqHz = 100;             // 10 ms per tick
constexpr int kTaskTimerPeriodTicks = 2;      // 20 ms quantum (50 Hz)
constexpr int kTimer05SecTicks = 50;          // 500 ms cursor blink (2 Hz)
constexpr int kMaxTaskLevel = 3;

struct Rect {
  int x;
  int y;
  int w;
  int h;
  constexpr int Area() const { return w * h; }
};

constexpr Rect kMainWindowRect{300, 100, 160, 52};      // "Hello Window"
constexpr Rect kTextWindowRect{500, 100, 160, 52};      // "Text Box Test"
constexpr Rect kTaskBWindowRect{100, 100, 160, 52};     // "TaskB Window" (removed)
constexpr Rect kTerminalWindowRect{100, 200, 496, 276}; // "MikanTerm"
constexpr Rect kTerminalInnerRect{4, 24, 488, 248};
constexpr Rect kTerminalCursorRect{0, 0, 7, 15};

static_assert(kMainWindowRect.Area() == 8320);
static_assert(kTextWindowRect.Area() == 8320);
static_assert(kTaskBWindowRect.Area() == 8320);
static_assert(kTerminalWindowRect.Area() == 136896);
static_assert(kTerminalInnerRect.Area() == 121024);
static_assert(kTerminalCursorRect.Area() == 105);
static_assert(kTimerFreqHz / kTimer05SecTicks == 2);
static_assert(kTimerFreqHz / kTaskTimerPeriodTicks == 50);

// ---- Simulation modes ----
enum class SimMode {
  kDay16eWithTaskB,       // TaskB active (infinite loop redrawing TaskB Window)
  kDay16fNoTaskB,         // Actual osbook_day16f (TaskB removed, 2 Hz cursor active)
  kBonusInactiveGated,    // Hypothetical: inactive cursor stopped + dirty main_window
};

enum class MsgType {
  kTimerTimeout,
  kLayerDraw,
  kLayerDrawArea,
  kLayerFinish,
};

struct Message {
  MsgType type;
  uint64_t src_task;
  int value;
  int area_px;
};

struct SimTask {
  uint64_t id;
  std::string_view name;
  int level;
  bool running;
  std::deque<Message> msgs;
  uint64_t run_ticks = 0;
  uint64_t wakeups = 0;
};

struct SimMetrics {
  int total_ticks = 0;
  int idle_hlt_ticks = 0;
  int main_active_ticks = 0;
  int task_b_active_ticks = 0;
  int terminal_active_ticks = 0;
  uint64_t lapic_irqs = 0;
  uint64_t cursor_timer_events = 0;
  uint64_t layer_draw_calls = 0;
  uint64_t main_window_redraws = 0;
  uint64_t spurious_layer_finish_wakeups = 0;
  uint64_t total_pixels_drawn = 0;
  uint64_t context_switches = 0;
  uint64_t if0_leak_hits = 0;
  uint64_t terminal_task_id = 0;
  std::string_view boot_active_window;
  double hlt_ratio() const {
    return total_ticks > 0 ? static_cast<double>(idle_hlt_ticks) / total_ticks : 0.0;
  }
};

struct TaskTopology {
  std::vector<std::pair<uint64_t, std::string_view>> tasks;
  uint64_t terminal_id;
  std::string_view initial_active_before_term;
  std::string_view active_after_term;
};

TaskTopology BuildTopology(SimMode mode) {
  if (mode == SimMode::kDay16eWithTaskB) {
    return {
        {{1, "Main"}, {2, "TaskIdle"}, {3, "TaskB"}, {4, "TaskTerminal"}},
        4,
        "TaskB Window",
        "MikanTerm",
    };
  }
  return {
      {{1, "Main"}, {2, "TaskIdle"}, {3, "TaskTerminal"}},
      3,
      "(none)",
      "MikanTerm",
  };
}

// Runs a deterministic tick-level simulation of MikanOS scheduler + GUI traffic.
// In day16e, TaskB spins continuously at level 1 (only preempted by Main at lv 3).
// In day16f, Main & Terminal wake only on timer/layer messages, letting TaskIdle
// execute HLT during all quiet ticks (though LAPIC IRQ still fires at 100 Hz).
SimMetrics Simulate(SimMode mode, int duration_ticks, bool active_is_terminal = true) {
  assert(duration_ticks > 0);
  SimMetrics m{};
  m.total_ticks = duration_ticks;
  const TaskTopology topo = BuildTopology(mode);
  m.terminal_task_id = topo.terminal_id;
  m.boot_active_window = topo.active_after_term;

  const bool has_task_b = (mode == SimMode::kDay16eWithTaskB);
  const bool bonus_gated = (mode == SimMode::kBonusInactiveGated);

  // Per-tick discrete accounting aligned to 10 ms tick boundary
  // (Real active work in day16f completes in < 1 ms per 500 ms cycle, modeled
  // as occupying the tick slice in which the message burst occurs.)
  bool main_slept = true;
  bool term_slept = true;

  for (int t = 1; t <= duration_ticks; ++t) {
    // Hardware LAPIC timer fires at 100 Hz regardless of TaskIdle HLT
    ++m.lapic_irqs;

    const bool cursor_timeout = (t % kTimer05SecTicks == 0);
    if (cursor_timeout) {
      ++m.cursor_timer_events;
    }

    if (has_task_b) {
      // Every tick, TaskB increments counter, draws TaskB Window (8,320 px),
      // sends kLayer(Draw) to Main (lv 3), Main draws TaskB Window + main_window
      // (8,320 + 8,320 = 16,640 px), replies kLayerFinish, TaskB resumes.
      // TaskB never yields to TaskIdle (lv 0)!
      ++m.task_b_active_ticks;
      ++m.layer_draw_calls;
      m.total_pixels_drawn += kTaskBWindowRect.Area();
      ++m.main_window_redraws;
      m.total_pixels_drawn += kMainWindowRect.Area();
      m.context_switches += 2; // TaskB -> Main -> TaskB

      if (cursor_timeout) {
        // Main also draws TextWindow + sends kTimerTimeout to TaskTerminal
        ++m.layer_draw_calls;
        m.total_pixels_drawn += kTextWindowRect.Area();
        ++m.main_window_redraws;
        m.total_pixels_drawn += kMainWindowRect.Area();

        // TaskTerminal runs BlinkCursor() with IF=0 leak (S2)
        ++m.if0_leak_hits;
        ++m.layer_draw_calls;
        m.total_pixels_drawn += kTerminalCursorRect.Area();
        ++m.spurious_layer_finish_wakeups;
        m.context_switches += 3; // TaskB -> Term -> Main -> Term
      }
      // Note: TaskIdle gets 0 ticks in day16e!
      continue;
    }

    if (cursor_timeout) {
      // Timer burst wakes Main (and optionally TaskTerminal)
      ++m.main_active_ticks;
      if (main_slept) {
        ++m.context_switches; // TaskIdle -> Main
      }

      if (!bonus_gated || !active_is_terminal) {
        // text_window cursor blink (8,320 px in day16f, 105 px if gated/partial)
        ++m.layer_draw_calls;
        m.total_pixels_drawn +=
            bonus_gated ? kTerminalCursorRect.Area() : kTextWindowRect.Area();
      }

      // Main unconditionally redraws main_window on wakeup in day16f (S3)
      if (!bonus_gated) {
        ++m.main_window_redraws;
        m.total_pixels_drawn += kMainWindowRect.Area();
      } else if (t % kTimerFreqHz == 0) {
        // Hypothetical dirty-aware redraw (e.g. 1 Hz clock update)
        ++m.main_window_redraws;
        m.total_pixels_drawn += kMainWindowRect.Area();
      }

      if (!bonus_gated || active_is_terminal) {
        // TaskTerminal receives kTimerTimeout and executes BlinkCursor()
        ++m.terminal_active_ticks;
        if (term_slept) {
          ++m.context_switches; // Main -> Terminal
        }
        if (!bonus_gated) {
          // Real osbook_day16f omits `sti` before switch (S2)
          ++m.if0_leak_hits;
        }
        ++m.layer_draw_calls;
        m.total_pixels_drawn += kTerminalCursorRect.Area(); // 7x15 = 105 px

        if (!bonus_gated) {
          // Main wakes again for kLayer(DrawArea), redraws main_window a SECOND time!
          ++m.main_window_redraws;
          m.total_pixels_drawn += kMainWindowRect.Area();
          // Main sends kLayerFinish -> TaskTerminal wakes only to hit default: break;
          ++m.spurious_layer_finish_wakeups;
          m.context_switches += 2; // Term -> Main -> Term
        }
      }

      // Return to TaskIdle HLT after finishing burst
      ++m.context_switches;
      main_slept = true;
      term_slept = true;
    } else {
      // Quiet tick: both Main and TaskTerminal are asleep -> TaskIdle executes HLT!
      ++m.idle_hlt_ticks;
    }
  }

  return m;
}

// Pitfall audit table matching common/os_sim.py
struct Pitfall {
  std::string_view id;
  std::string_view severity;
  std::string_view title;
};

constexpr std::array<Pitfall, 6> kPitfalls{{
    {"S1", "中", "TASK.md事前記述との乖離(実体はTaskB削除)"},
    {"S2", "高", "TaskTerminalのswitch前sti漏れ(IF=0リーク継続)"},
    {"S3", "中", "main_window常時全再描画とkLayerFinish無駄起床"},
    {"S4", "中", "TaskB削除によるtask_terminal_idシフト(4->3)"},
    {"S5", "低", "100 Hz定期LAPIC割り込みによるHLT解除"},
    {"S6", "低", "非アクティブカーソル2 Hz継続と起動フォーカス変化"},
}};

static_assert(kPitfalls.size() == 6);

void RunAllChecks() {
  // 1. Topology & TaskID shift (S4)
  const auto topo_e = BuildTopology(SimMode::kDay16eWithTaskB);
  const auto topo_f = BuildTopology(SimMode::kDay16fNoTaskB);
  assert(topo_e.tasks.size() == 4);
  assert(topo_e.terminal_id == 4);
  assert(topo_f.tasks.size() == 3);
  assert(topo_f.terminal_id == 3);
  assert(topo_e.initial_active_before_term == "TaskB Window");
  assert(topo_f.initial_active_before_term == "(none)");
  assert(topo_f.active_after_term == "MikanTerm");

  // 2. 60-second (6,000 ticks) deterministic comparison
  constexpr int k60Sec = 60 * kTimerFreqHz;
  const SimMetrics m16e = Simulate(SimMode::kDay16eWithTaskB, k60Sec);
  const SimMetrics m16f = Simulate(SimMode::kDay16fNoTaskB, k60Sec);
  const SimMetrics m_bonus = Simulate(SimMode::kBonusInactiveGated, k60Sec);

  // day16e: 0 HLT ticks because TaskB spins continuously
  assert(m16e.idle_hlt_ticks == 0);
  assert(m16e.hlt_ratio() == 0.0);
  assert(m16e.cursor_timer_events == 120);
  assert(m16e.if0_leak_hits == 120);
  assert(m16e.spurious_layer_finish_wakeups == 120);
  assert(m16e.main_window_redraws == 6120); // 6,000 TaskB + 120 timer
  assert(m16e.total_pixels_drawn ==
         6000ULL * 16640ULL + 120ULL * (8320ULL + 8320ULL + 105ULL));

  // day16f: 5,880 / 6,000 ticks = 98.0% HLT residency in tick-quantized model
  assert(m16f.idle_hlt_ticks == 5880);
  assert(m16f.main_active_ticks == 120);
  assert(m16f.terminal_active_ticks == 120);
  assert(m16f.task_b_active_ticks == 0);
  assert(m16f.main_window_redraws == 240); // 2x per cursor blink (S3)!
  assert(m16f.spurious_layer_finish_wakeups == 120);
  assert(m16f.if0_leak_hits == 120); // S2 still present in terminal.cpp
  assert(m16f.lapic_irqs == 6000);   // S5: 100 Hz still fires
  assert(m16f.total_pixels_drawn ==
         120ULL * (8320ULL + 8320ULL + 105ULL + 8320ULL)); // 3,007,800 px

  // Bonus gated: eliminates spurious redraws and IF=0 leak
  assert(m_bonus.if0_leak_hits == 0);
  assert(m_bonus.spurious_layer_finish_wakeups == 0);
  assert(m_bonus.main_window_redraws == 60);
  assert(m_bonus.total_pixels_drawn == 120ULL * 105ULL + 60ULL * 8320ULL);

  // Pixel reduction ratios
  const double ratio_16e_to_16f =
      static_cast<double>(m16e.total_pixels_drawn) /
      static_cast<double>(m16f.total_pixels_drawn);
  const double ratio_16f_to_bonus =
      static_cast<double>(m16f.total_pixels_drawn) /
      static_cast<double>(m_bonus.total_pixels_drawn);
  assert(ratio_16e_to_16f > 33.8 && ratio_16e_to_16f < 34.0);
  assert(ratio_16f_to_bonus > 5.8 && ratio_16f_to_bonus < 5.9);

  // Verify 100% of static diff checks and print concise report
  std::cout << "=== MikanOS 16.6 (osbook_day16f) Power Saving Verification ===\n";
  std::cout << "Commits: " << kCommitCount << " (87a4bad, 68e88c0), files: "
            << kUniqueFileCount << ", diff: +" << kTotalAdditions << "/-"
            << kTotalDeletions << "\n";
  std::cout << "Line counts: main.cpp " << kMainCppBefore << "->" << kMainCppAfter
            << ", terminal.cpp " << kTerminalCppBefore << "->" << kTerminalCppAfter
            << ", terminal.hpp " << kTerminalHppBefore << "->" << kTerminalHppAfter
            << "\n";
  std::cout << "TaskID shift: day16e TaskTerminal=" << topo_e.terminal_id
            << " -> day16f TaskTerminal=" << topo_f.terminal_id << "\n";
  std::cout << std::fixed << std::setprecision(2);
  std::cout << "[60s day16e] HLT=" << (m16e.hlt_ratio() * 100.0)
            << "%, main_redraws=" << m16e.main_window_redraws
            << ", px=" << m16e.total_pixels_drawn
            << ", IF=0_hits=" << m16e.if0_leak_hits << "\n";
  std::cout << "[60s day16f] HLT=" << (m16f.hlt_ratio() * 100.0)
            << "%, main_redraws=" << m16f.main_window_redraws
            << ", px=" << m16f.total_pixels_drawn
            << ", IF=0_hits=" << m16f.if0_leak_hits
            << ", spurious_finish=" << m16f.spurious_layer_finish_wakeups << "\n";
  std::cout << "[60s bonus ] HLT=" << (m_bonus.hlt_ratio() * 100.0)
            << "%, main_redraws=" << m_bonus.main_window_redraws
            << ", px=" << m_bonus.total_pixels_drawn
            << ", IF=0_hits=" << m_bonus.if0_leak_hits << "\n";
  std::cout << "Pixel reduction: day16e -> day16f = " << ratio_16e_to_16f
            << "x, day16f -> bonus = " << ratio_16f_to_bonus << "x\n";
  std::cout << "Pitfall audit (" << kPitfalls.size() << " items): ";
  for (std::size_t i = 0; i < kPitfalls.size(); ++i) {
    if (i > 0) std::cout << ", ";
    std::cout << kPitfalls[i].id;
  }
  std::cout << "\nALL CHECKS PASSED\n";
}

} // namespace mikan16f

int main() {
  mikan16f::RunAllChecks();
  return 0;
}

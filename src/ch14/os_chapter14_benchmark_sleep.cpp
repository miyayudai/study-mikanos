// Chapter 14.3: Benchmarking Task Sleep Efficiency (osbook_day13d vs osbook_day14b)
// Self-contained C++20 host verification & microbenchmark for:
//   1. Exact MikanOS timing & geometry constants (kTimerFreq=100Hz, kTaskTimerPeriod=2,
//      kTimer05Sec=50, 160x52 BGRA window = 8,320 px / 33,280 B)
//   2. Deterministic scheduler slot accounting across 5 modes over 10,000 ms (500 x 20 ms slots):
//        - day13d_busy:        [Main, TaskB, Idle1, Idle2] permanent round-robin
//        - day14a_taskb_sleep: [Main, Idle1, Idle2] (TaskB slept via 's')
//        - day14b_main_sleep:  Main sleeps on empty msgs_, wakes every 500 ms cursor timer
//        - day14b_both_sleep:  Main sleeps + TaskB slept via 's' -> [Idle1, Idle2]
//        - priority_preview:   TaskIdle excluded from TaskB level (14.4/14.5 theoretical ceiling)
//   3. Exact analytical proofs:
//        - TaskB slot fraction S_13d(N_idle) = 1/(2+N_idle) vs S_14b(N_idle) = 1/(1+N_idle)
//        - Speedup at N_idle=2: (1/3) / (1/4) = 4/3 = 1.3333x (vs 4.0x priority ceiling)
//        - 10 ms tick wakeups inside each 20 ms TaskIdle quantum
//        - Main event wakeup latency (0 ms best, 30 ms mean, 60 ms worst behind 3 tasks)
//   4. Real host C++20 microbenchmark (std::chrono::steady_clock) simulating TaskB's
//      snprintf("%010d") + FillRectangle(80x16) + 8x16 glyph WriteString(10ch) + Draw(160x52)
//      row-wise memcpy against a host BGRA shadow/VRAM buffer, under day13d vs day14b vs
//      priority_preview slot schedules (clearly distinguished from QEMU/bare-metal timings)
//   5. Measurement validity & fault-injection audit (M1-M6)

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numeric>
#include <string>
#include <vector>

namespace mikan_ch14_3 {

// ---- Exact MikanOS constants (osbook_day13d / osbook_day14b) ----
constexpr int kTimerFreq = 100;                        // Hz (10 ms / tick)
constexpr int kTickPeriodMs = 1000 / kTimerFreq;       // 10 ms
constexpr int kTaskTimerPeriod = static_cast<int>(kTimerFreq * 0.02);  // 2 ticks = 20 ms
constexpr int kQuantumMs = kTaskTimerPeriod * kTickPeriodMs;           // 20 ms
constexpr int kTimer05Sec = static_cast<int>(kTimerFreq * 0.5);        // 50 ticks = 500 ms
constexpr int kTaskTimerValue = std::numeric_limits<int>::min();

constexpr int kWindowWidth = 160;
constexpr int kWindowHeight = 52;
constexpr int kBytesPerPixel = 4;
constexpr int kWindowPixels = kWindowWidth * kWindowHeight;            // 8,320 px
constexpr int kWindowBytes = kWindowPixels * kBytesPerPixel;           // 33,280 B
constexpr int kCounterBoxX = 24;
constexpr int kCounterBoxY = 28;
constexpr int kCounterDigits = 10;
constexpr int kCounterBoxW = 8 * kCounterDigits;                       // 80 px
constexpr int kCounterBoxH = 16;
constexpr int kCounterBoxPixels = kCounterBoxW * kCounterBoxH;         // 1,280 px

static_assert(kTimerFreq == 100);
static_assert(kTickPeriodMs == 10);
static_assert(kTaskTimerPeriod == 2);
static_assert(kQuantumMs == 20);
static_assert(kTimer05Sec == 50);
static_assert(kTaskTimerValue == -2147483648);
static_assert(kWindowPixels == 8320);
static_assert(kWindowBytes == 33280);
static_assert(kCounterBoxPixels == 1280);
static_assert(kCounterBoxX + kCounterBoxW <= kWindowWidth);
static_assert(kCounterBoxY + kCounterBoxH <= kWindowHeight);

// ---- Simple 8x16 digit glyphs (MSB-left, 0..9) for realistic TaskB host render ----
constexpr std::array<std::array<uint8_t, 16>, 10> kDigitGlyphs{{
    {0x00, 0x00, 0x3c, 0x66, 0x66, 0x6e, 0x76, 0x66, 0x66, 0x66, 0x66, 0x3c, 0x00, 0x00, 0x00, 0x00},  // 0
    {0x00, 0x00, 0x18, 0x38, 0x78, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x7e, 0x00, 0x00, 0x00, 0x00},  // 1
    {0x00, 0x00, 0x3c, 0x66, 0x06, 0x0c, 0x18, 0x30, 0x60, 0x60, 0x66, 0x7e, 0x00, 0x00, 0x00, 0x00},  // 2
    {0x00, 0x00, 0x3c, 0x66, 0x06, 0x06, 0x1c, 0x06, 0x06, 0x06, 0x66, 0x3c, 0x00, 0x00, 0x00, 0x00},  // 3
    {0x00, 0x00, 0x0c, 0x1c, 0x3c, 0x6c, 0x6c, 0x7e, 0x0c, 0x0c, 0x0c, 0x1e, 0x00, 0x00, 0x00, 0x00},  // 4
    {0x00, 0x00, 0x7e, 0x60, 0x60, 0x7c, 0x06, 0x06, 0x06, 0x06, 0x66, 0x3c, 0x00, 0x00, 0x00, 0x00},  // 5
    {0x00, 0x00, 0x1c, 0x30, 0x60, 0x7c, 0x66, 0x66, 0x66, 0x66, 0x66, 0x3c, 0x00, 0x00, 0x00, 0x00},  // 6
    {0x00, 0x00, 0x7e, 0x66, 0x06, 0x0c, 0x18, 0x18, 0x30, 0x30, 0x30, 0x30, 0x00, 0x00, 0x00, 0x00},  // 7
    {0x00, 0x00, 0x3c, 0x66, 0x66, 0x66, 0x3c, 0x66, 0x66, 0x66, 0x66, 0x3c, 0x00, 0x00, 0x00, 0x00},  // 8
    {0x00, 0x00, 0x3c, 0x66, 0x66, 0x66, 0x3e, 0x06, 0x06, 0x0c, 0x18, 0x70, 0x00, 0x00, 0x00, 0x00},  // 9
}};

struct HostWindowBuffer {
  int width;
  int height;
  std::vector<uint32_t> pixels;

  HostWindowBuffer(int w, int h)
      : width{w}, height{h}, pixels(static_cast<size_t>(w * h), 0x00c6c6c6u) {}

  void FillRectangle(int x, int y, int w, int h, uint32_t color) {
    for (int dy = 0; dy < h; ++dy) {
      uint32_t* row = pixels.data() + static_cast<size_t>((y + dy) * width + x);
      std::fill_n(row, w, color);
    }
  }

  void WriteDigits(int x, int y, const char* s, uint32_t fg) {
    for (int i = 0; s[i] != '\0'; ++i) {
      if (s[i] < '0' || s[i] > '9') {
        continue;
      }
      const auto& glyph = kDigitGlyphs[static_cast<size_t>(s[i] - '0')];
      for (int dy = 0; dy < 16; ++dy) {
        uint8_t bits = glyph[static_cast<size_t>(dy)];
        uint32_t* row = pixels.data() + static_cast<size_t>((y + dy) * width + x + i * 8);
        for (int dx = 0; dx < 8; ++dx) {
          if ((bits << dx) & 0x80u) {
            row[dx] = fg;
          }
        }
      }
    }
  }

  void DrawTo(HostWindowBuffer& dst, int dst_x, int dst_y) const {
    for (int dy = 0; dy < height; ++dy) {
      const uint32_t* src_row = pixels.data() + static_cast<size_t>(dy * width);
      uint32_t* dst_row = dst.pixels.data() + static_cast<size_t>((dst_y + dy) * dst.width + dst_x);
      std::memcpy(dst_row, src_row, static_cast<size_t>(width) * sizeof(uint32_t));
    }
  }
};

// ---- Exact analytical helpers ----
constexpr double TheoreticalTaskBShareDay13d(int num_idle) {
  return 1.0 / static_cast<double>(2 + num_idle);
}

constexpr double TheoreticalTaskBShareDay14bNoEvents(int num_idle) {
  return 1.0 / static_cast<double>(1 + num_idle);
}

constexpr double TheoreticalSpeedupDay14bOver13d(int num_idle) {
  return TheoreticalTaskBShareDay14bNoEvents(num_idle) / TheoreticalTaskBShareDay13d(num_idle);
}

struct ModeResult {
  std::string name;
  int total_slots = 0;
  int main_slots = 0;
  int taskb_slots = 0;
  int idle_slots = 0;
  int hw_active_slots = 0;
  int main_event_wakeups = 0;
  int idle_tick_wakeups = 0;
  double main_pct = 0.0;
  double taskb_pct = 0.0;
  double idle_pct = 0.0;
  double hw_active_pct = 0.0;
};

enum class SchedMode {
  kDay13dBusy,
  kDay14aTaskBSleep,
  kDay14bMainSleep,
  kDay14bBothSleep,
  kPriorityPreview,
};

// Deterministic 20 ms slot scheduler matching MikanOS TaskManager::SwitchTask
// (Main=1, TaskB=2, Idle1=3, Idle2=4) with kTimer05Sec=50 (every 25 slots = 500 ms).
ModeResult SimulateSchedule(SchedMode mode, int total_slots = 500, int cursor_period_slots = 25) {
  // Initial queue mirrors osbook_day14b / day13d initialization order
  std::vector<int> running;
  switch (mode) {
    case SchedMode::kDay13dBusy:
      running = {1, 2, 3, 4};
      break;
    case SchedMode::kDay14aTaskBSleep:
      running = {1, 3, 4};
      break;
    case SchedMode::kDay14bMainSleep:
      running = {1, 2, 3, 4};
      break;
    case SchedMode::kDay14bBothSleep:
      running = {1, 3, 4};
      break;
    case SchedMode::kPriorityPreview:
      // Preview of 14.4/14.5: Main (prio 2) > TaskB (prio 1) > TaskIdle (prio 0)
      running = {1, 2};
      break;
  }

  ModeResult r;
  r.total_slots = total_slots;
  switch (mode) {
    case SchedMode::kDay13dBusy:
      r.name = "day13d_busy";
      break;
    case SchedMode::kDay14aTaskBSleep:
      r.name = "day14a_taskb_sleep";
      break;
    case SchedMode::kDay14bMainSleep:
      r.name = "day14b_main_sleep";
      break;
    case SchedMode::kDay14bBothSleep:
      r.name = "day14b_both_sleep";
      break;
    case SchedMode::kPriorityPreview:
      r.name = "priority_preview";
      break;
  }

  bool main_has_msg = true;  // Initial wakeup at t=0
  for (int slot = 0; slot < total_slots; ++slot) {
    // Cursor timer fires every 500 ms (50 ticks = 25 slots), waking Main in sleeping modes.
    if (slot > 0 && (slot % cursor_period_slots == 0)) {
      main_has_msg = true;
      if (mode == SchedMode::kDay14bMainSleep || mode == SchedMode::kDay14bBothSleep ||
          mode == SchedMode::kPriorityPreview) {
        if (std::find(running.begin(), running.end(), 1) == running.end()) {
          if (mode == SchedMode::kPriorityPreview) {
            running.insert(running.begin(), 1);
          } else {
            running.push_back(1);
          }
          ++r.main_event_wakeups;
        }
      }
    }

    int cur = running.front();
    running.erase(running.begin());

    if (cur == 1) {
      ++r.main_slots;
      ++r.hw_active_slots;
      const bool should_sleep =
          (mode == SchedMode::kDay14bMainSleep || mode == SchedMode::kDay14bBothSleep ||
           mode == SchedMode::kPriorityPreview) &&
          !main_has_msg;
      if (mode == SchedMode::kDay14bMainSleep || mode == SchedMode::kDay14bBothSleep ||
          mode == SchedMode::kPriorityPreview) {
        if (main_has_msg) {
          // Process cursor event, redraw once, re-enter loop, see empty queue, and sleep.
          main_has_msg = false;
          // In day14b Main runs its iteration, sees empty msgs_, and sleeps immediately
          // without pushing itself back onto running_.
          (void)should_sleep;
        }
      } else {
        running.push_back(cur);
      }
    } else if (cur == 2) {
      ++r.taskb_slots;
      ++r.hw_active_slots;
      running.push_back(cur);
    } else {
      ++r.idle_slots;
      // Inside one 20 ms quantum (2 x 10 ms ticks), HLT wakes at +10 ms tick IRQ
      // and again at +20 ms task switch IRQ.
      r.idle_tick_wakeups += kTaskTimerPeriod;
      running.push_back(cur);
    }
  }

  const double denom = static_cast<double>(total_slots);
  r.main_pct = 100.0 * static_cast<double>(r.main_slots) / denom;
  r.taskb_pct = 100.0 * static_cast<double>(r.taskb_slots) / denom;
  r.idle_pct = 100.0 * static_cast<double>(r.idle_slots) / denom;
  r.hw_active_pct = 100.0 * static_cast<double>(r.hw_active_slots) / denom;
  return r;
}

// ---- Host C++20 microbenchmark mimicking TaskB + Main rendering work ----
struct MicrobenchResult {
  std::string label;
  uint64_t taskb_iters = 0;
  uint64_t main_iters = 0;
  double elapsed_ms = 0.0;
  double iters_per_sec = 0.0;
};

MicrobenchResult RunHostMicrobenchmark(
    const std::string& label,
    int total_slots,
    int taskb_iters_per_slot,
    bool main_busy_loop,
    int num_idle,
    bool priority_no_idle) {
  HostWindowBuffer screen(640, 480);
  HostWindowBuffer taskb_win(kWindowWidth, kWindowHeight);
  HostWindowBuffer main_win(kWindowWidth, kWindowHeight);
  char buf[32]{};

  uint64_t taskb_count = 0;
  uint64_t main_count = 0;
  volatile uint32_t sink = 0;

  const auto t0 = std::chrono::steady_clock::now();
  const int rr_len_busy = 2 + num_idle;
  const int rr_len_sleep = 1 + num_idle;

  for (int slot = 0; slot < total_slots; ++slot) {
    int cur_task = 3;  // Idle default
    if (priority_no_idle) {
      cur_task = (slot % 25 == 0) ? 1 : 2;
    } else if (main_busy_loop) {
      int pos = slot % rr_len_busy;
      cur_task = (pos == 0) ? 1 : ((pos == 1) ? 2 : 3);
    } else {
      if (slot % 25 == 0) {
        cur_task = 1;  // Cursor event wakes Main once per 500 ms
      } else {
        int pos = slot % rr_len_sleep;
        cur_task = (pos == 0) ? 2 : 3;
      }
    }

    if (cur_task == 2) {
      for (int i = 0; i < taskb_iters_per_slot; ++i) {
        ++taskb_count;
        std::snprintf(buf, sizeof(buf), "%010llu", static_cast<unsigned long long>(taskb_count));
        taskb_win.FillRectangle(kCounterBoxX, kCounterBoxY, kCounterBoxW, kCounterBoxH, 0x00c6c6c6u);
        taskb_win.WriteDigits(kCounterBoxX, kCounterBoxY, buf, 0x00000000u);
        taskb_win.DrawTo(screen, 100, 100);
      }
      sink ^= screen.pixels[100 * 640 + 100];
    } else if (cur_task == 1) {
      const int reps = main_busy_loop ? taskb_iters_per_slot : 1;
      for (int i = 0; i < reps; ++i) {
        ++main_count;
        std::snprintf(buf, sizeof(buf), "%010llu", static_cast<unsigned long long>(main_count));
        main_win.FillRectangle(kCounterBoxX, kCounterBoxY, kCounterBoxW, kCounterBoxH, 0x00c6c6c6u);
        main_win.WriteDigits(kCounterBoxX, kCounterBoxY, buf, 0x00000000u);
        main_win.DrawTo(screen, 300, 100);
      }
      sink ^= screen.pixels[100 * 640 + 300];
    }
  }
  const auto t1 = std::chrono::steady_clock::now();
  (void)sink;

  const double elapsed_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
  return MicrobenchResult{
      label,
      taskb_count,
      main_count,
      elapsed_ms,
      (elapsed_ms > 0.0) ? (static_cast<double>(taskb_count) / (elapsed_ms / 1000.0)) : 0.0,
  };
}

// ---- Measurement pitfall checks (M1-M6) ----
void VerifyMeasurementPitfalls() {
  // M1: Quantum boundary quantization error shrinks as measurement window grows
  auto rel_err = [](int total_slots) -> double {
    // Compare integer ceil/floor slot count against exact 1/3 share
    const int min_s = total_slots / 3;
    const int max_s = (total_slots + 2) / 3;
    const double exact = static_cast<double>(total_slots) / 3.0;
    return std::max(std::abs(min_s - exact), std::abs(max_s - exact)) / exact;
  };
  const double err_100ms = rel_err(5);     // 5 slots = 100 ms
  const double err_10s = rel_err(500);     // 500 slots = 10 s
  assert(err_100ms > 0.19);
  assert(err_10s < 0.005);

  // M2: Observer effect (printk console scroll cost >> TaskB render cost)
  constexpr int kConsoleScrollPixels = 640 * 400;  // 256,000 px (from Ch9.6)
  static_assert(kConsoleScrollPixels > 30 * kWindowPixels);

  // M3: Signed 32-bit int overflow in TaskB (`int count = 0; ++count;`)
  constexpr uint64_t kIntMax = static_cast<uint64_t>(std::numeric_limits<int>::max());
  static_assert(kIntMax == 2147483647ULL);
  const double hours_at_1mhz = static_cast<double>(kIntMax) / 1'000'000.0 / 3600.0;
  assert(hours_at_1mhz > 0.59 && hours_at_1mhz < 0.60);

  // M4: Slot accounting vs hardware active % (day14b_both_sleep)
  const auto both_sleep = SimulateSchedule(SchedMode::kDay14bBothSleep, 500, 25);
  assert(both_sleep.taskb_slots == 0);
  assert(both_sleep.main_slots == 20);      // 1 startup + 19 cursor wakes
  assert(both_sleep.idle_slots == 480);     // 96.0% HLT!
  assert(both_sleep.hw_active_pct == 4.0);

  // M5: Main redraw traffic (day13d busy vs day14b event-driven)
  const auto busy = SimulateSchedule(SchedMode::kDay13dBusy, 500, 25);
  const auto sleep = SimulateSchedule(SchedMode::kDay14bMainSleep, 500, 25);
  assert(busy.main_slots == 125);
  assert(sleep.main_slots == 20);
  // Assuming 50 TaskB-like iterations per 20 ms slot vs 1 redraw per wake event:
  const uint64_t main_bytes_busy = static_cast<uint64_t>(busy.main_slots) * 50ULL * kWindowBytes;
  const uint64_t main_bytes_sleep = static_cast<uint64_t>(sleep.main_slots) * 1ULL * kWindowBytes;
  assert(main_bytes_busy == 208'000'000ULL);  // ~208 MB / 10 s
  assert(main_bytes_sleep == 665'600ULL);     // ~0.67 MB / 10 s (312.5x less!)
  assert(main_bytes_busy / main_bytes_sleep > 300ULL);

  // M6: 10 ms tick IRQ wakeups inside 20 ms TaskIdle quanta
  assert(sleep.idle_tick_wakeups == sleep.idle_slots * 2);

  std::cout << "[M1-M6] All measurement pitfall invariants verified.\n"
            << "  M1 quantization err: 100ms=" << std::fixed << std::setprecision(2)
            << (err_100ms * 100.0) << "% vs 10s=" << (err_10s * 100.0) << "%\n"
            << "  M3 int32 overflow @ 1M iter/s: " << hours_at_1mhz << " h\n"
            << "  M5 Main redraw traffic (50 iter/slot est.): busy="
            << (main_bytes_busy / 1e6) << " MB vs sleep="
            << (main_bytes_sleep / 1e6) << " MB ("
            << (static_cast<double>(main_bytes_busy) / static_cast<double>(main_bytes_sleep))
            << "x reduction)\n";
}

}  // namespace mikan_ch14_3

int main() {
  using namespace mikan_ch14_3;

  std::cout << "=== Chapter 14.3: Benchmarking Task Sleep Efficiency (C++20) ===\n";

  // 1. Exact analytical checks
  constexpr double s13 = TheoreticalTaskBShareDay13d(2);
  constexpr double s14 = TheoreticalTaskBShareDay14bNoEvents(2);
  constexpr double sp = TheoreticalSpeedupDay14bOver13d(2);
  assert(std::abs(s13 - 0.25) < 1e-12);
  assert(std::abs(s14 - (1.0 / 3.0)) < 1e-12);
  assert(std::abs(sp - (4.0 / 3.0)) < 1e-12);
  assert(std::abs(TheoreticalSpeedupDay14bOver13d(0) - 2.0) < 1e-12);
  assert(std::abs(TheoreticalTaskBShareDay14bNoEvents(0) - 1.0) < 1e-12);

  // 2. Simulate 5 scheduling modes over 10,000 ms (500 x 20 ms slots)
  const std::array<ModeResult, 5> results{{
      SimulateSchedule(SchedMode::kDay13dBusy, 500, 25),
      SimulateSchedule(SchedMode::kDay14aTaskBSleep, 500, 25),
      SimulateSchedule(SchedMode::kDay14bMainSleep, 500, 25),
      SimulateSchedule(SchedMode::kDay14bBothSleep, 500, 25),
      SimulateSchedule(SchedMode::kPriorityPreview, 500, 25),
  }};

  std::cout << "\n[1] 10s (500 x 20 ms slots) Scheduler Accounting:\n";
  for (const auto& r : results) {
    assert(r.main_slots + r.taskb_slots + r.idle_slots == r.total_slots);
    std::cout << "  " << std::setw(20) << std::left << r.name
              << " Main=" << std::setw(3) << std::right << r.main_slots
              << " (" << std::fixed << std::setprecision(1) << std::setw(4) << r.main_pct << "%)"
              << " TaskB=" << std::setw(3) << r.taskb_slots
              << " (" << std::setw(5) << r.taskb_pct << "%)"
              << " Idle=" << std::setw(3) << r.idle_slots
              << " (" << std::setw(4) << r.idle_pct << "%)"
              << " HwActive=" << std::setw(5) << r.hw_active_pct << "%\n";
  }

  // Exact slot assertions
  assert(results[0].main_slots == 125 && results[0].taskb_slots == 125 && results[0].idle_slots == 250);
  assert(results[1].main_slots == 167 && results[1].taskb_slots == 0 && results[1].idle_slots == 333);
  assert(results[2].main_slots == 20 && results[2].taskb_slots == 160 && results[2].idle_slots == 320);
  assert(results[3].main_slots == 20 && results[3].taskb_slots == 0 && results[3].idle_slots == 480);
  assert(results[4].main_slots == 20 && results[4].taskb_slots == 480 && results[4].idle_slots == 0);

  const double sim_speedup_14b =
      static_cast<double>(results[2].taskb_slots) / static_cast<double>(results[0].taskb_slots);
  const double sim_speedup_prio =
      static_cast<double>(results[4].taskb_slots) / static_cast<double>(results[0].taskb_slots);
  assert(std::abs(sim_speedup_14b - 1.28) < 1e-12);  // 160/125 with 2 Hz cursor timer
  assert(std::abs(sim_speedup_prio - 3.84) < 1e-12); // 480/125 with 2 Hz cursor timer

  std::cout << "\n[2] TaskB Speedup vs day13d_busy:\n"
            << "  Theoretical (0 Hz events, N_idle=2): " << std::setprecision(4) << sp << "x (4/3)\n"
            << "  Simulated 10s (2 Hz cursor timer):   " << sim_speedup_14b << "x (160/125)\n"
            << "  Priority preview (14.4/14.5, 2 Hz):  " << sim_speedup_prio << "x (480/125)\n";

  // 3. Host C++20 microbenchmark (real CPU work mimicking TaskB 160x52 window render)
  std::cout << "\n[3] Host C++20 Microbenchmark (500 slots x 20 iters/slot, 160x52 BGRA):\n";
  const auto mb_13d = RunHostMicrobenchmark("day13d_busy", 500, 20, true, 2, false);
  const auto mb_14b = RunHostMicrobenchmark("day14b_main_sleep", 500, 20, false, 2, false);
  const auto mb_prio = RunHostMicrobenchmark("priority_preview", 500, 20, false, 2, true);
  assert(mb_14b.taskb_iters > mb_13d.taskb_iters);
  assert(mb_prio.taskb_iters > mb_14b.taskb_iters);
  assert(mb_14b.main_iters < mb_13d.main_iters / 10);

  for (const auto& mb : {mb_13d, mb_14b, mb_prio}) {
    std::cout << "  " << std::setw(20) << std::left << mb.label
              << " taskb_iters=" << std::setw(5) << std::right << mb.taskb_iters
              << " main_iters=" << std::setw(4) << mb.main_iters
              << " elapsed=" << std::fixed << std::setprecision(2) << mb.elapsed_ms << " ms"
              << " ratio_iters=" << std::setprecision(2)
              << (static_cast<double>(mb.taskb_iters) / static_cast<double>(mb_13d.taskb_iters))
              << "x\n";
  }

  // 4. Measurement pitfalls M1-M6
  std::cout << "\n[4] Measurement Validity Audit:\n";
  VerifyMeasurementPitfalls();

  std::cout << "\nALL C++20 CHECKS PASSED (Chapter 14.3).\n";
  return 0;
}

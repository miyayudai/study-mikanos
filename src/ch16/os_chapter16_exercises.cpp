// Chapter 16 Comprehensive Exercises: Terminal Commands, History & Power Saving
// Scope: 16.1 (osbook_day16a), 16.2 (osbook_day16b), 16.3 (osbook_day16c),
//        16.4 (osbook_day16d), 16.5 (osbook_day16e), 16.6 (osbook_day16f)
//
// Compile & verify (zero warnings, ASan + UBSan):
//   g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined
//       src/ch16/os_chapter16_exercises.cpp -o build/bin/ch16_os_chapter16_exercises_asan

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <iomanip>
#include <iostream>
#include <map>
#include <string>
#include <vector>

namespace mikan_ch16_ex {

constexpr int kRows = 15;
constexpr int kColumns = 60;
constexpr int kLineMax = 128;
constexpr int kMarginX = 8;
constexpr int kMarginY = 28;
constexpr int kInnerW = 8 * kColumns + 8;  // 488
constexpr int kInnerH = 16 * kRows + 8;    // 248
constexpr int kOuterW = kInnerW + kMarginX;  // 496
constexpr int kOuterH = kInnerH + kMarginY;  // 276
constexpr int kHistorySize = 8;
constexpr uint8_t kKeyDownArrow = 0x51;
constexpr uint8_t kKeyUpArrow = 0x52;

static_assert(kInnerW == 488 && kInnerH == 248);
static_assert(kOuterW == 496 && kOuterH == 276);
static_assert(kOuterW * kOuterH == 136896);
static_assert(kInnerW * kInnerH == 121024);
static_assert((8 * kColumns) * (16 * kRows) == 115200);
static_assert(16 * 16 == 256);
static_assert(472 * 16 == 7552);
static_assert(sizeof(std::array<char, kLineMax>) == 128);
static_assert(kHistorySize * sizeof(std::array<char, kLineMax>) == 1024);

struct Rect {
  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;
  constexpr int Area() const { return w * h; }
};

constexpr int Overlap1D(int a0, int a1, int b0, int b1) {
  const int lo = a0 > b0 ? a0 : b0;
  const int hi = a1 < b1 ? a1 : b1;
  return hi > lo ? hi - lo : 0;
}

constexpr int OverlapArea(const Rect& a, const Rect& b) {
  return Overlap1D(a.x, a.x + a.w, b.x, b.x + b.w) *
         Overlap1D(a.y, a.y + a.h, b.y, b.y + b.h);
}

// ============================================================================
// 16.1: layer_task_map key routing & CalcCursorPos & DrawArea (osbook_day16a)
// ============================================================================

struct Vector2D {
  int x = 0;
  int y = 0;
  constexpr bool operator==(const Vector2D&) const = default;
};

constexpr Vector2D CalcCursorPos(int col, int row) {
  return {4 + 8 * col, 4 + 16 * row};
}

static_assert(CalcCursorPos(0, 0) == Vector2D{4, 4});
static_assert(CalcCursorPos(59, 14) == Vector2D{476, 228});

void VerifySection16_1() {
  std::map<unsigned int, uint64_t> layer_task_map;
  layer_task_map.insert({4u, 3u});  // MikanTerm -> TaskTerminal (ID 3 in day16f)

  auto route = [&](unsigned int active_layer) -> uint64_t {
    if (auto it = layer_task_map.find(active_layer); it != layer_task_map.end()) {
      return it->second;
    }
    return 0;  // unhandled (e.g. desktop / main_window)
  };
  assert(route(4u) == 3u);
  assert(route(2u) == 0u);

  const double speedup_key = static_cast<double>(kOuterW * kOuterH) / (16 * 16);
  assert(speedup_key == 534.75);
  const int enter_px = kInnerW * kInnerH;
  assert(enter_px == 121024);

  // b79354a bug (61 vs 126) vs 2d6e7fc fix (kLineMax = 128)
  std::array<char, kLineMax> linebuf{};
  for (int i = 0; i < 126; ++i) {
    linebuf[static_cast<size_t>(i)] = 'a';
  }
  linebuf[126] = '\0';
  assert(std::strlen(linebuf.data()) == 126);

  std::cout << "[16.1] OK: layer_task_map, CalcCursorPos, DrawArea 256 px (534.75x), linebuf 128 B\n";
}

// ============================================================================
// 16.2: echo command & strchr in-place line splitting (osbook_day16b)
// ============================================================================

struct SplitResult {
  std::string command;
  bool has_arg = false;
  std::string first_arg;
  ptrdiff_t split_offset = -1;
};

SplitResult SplitLineInPlace(const char* raw) {
  std::array<char, kLineMax> buf{};
  std::strncpy(buf.data(), raw, buf.size() - 1);
  char* command = buf.data();
  char* first_arg = std::strchr(buf.data(), ' ');
  ptrdiff_t offset = -1;
  if (first_arg != nullptr) {
    offset = first_arg - buf.data();
    *first_arg = '\0';
    ++first_arg;
  }
  return {
      std::string(command),
      first_arg != nullptr,
      first_arg != nullptr ? std::string(first_arg) : std::string{},
      offset,
  };
}

void VerifySection16_2() {
  const auto r1 = SplitLineInPlace("echo hello world");
  assert(r1.command == "echo");
  assert(r1.has_arg && r1.first_arg == "hello world");
  assert(r1.split_offset == 4);

  const auto r2 = SplitLineInPlace("echo");
  assert(r2.command == "echo");
  assert(!r2.has_arg);  // 1c63f62 guards if (first_arg) before Print(first_arg)
  assert(r2.split_offset == -1);

  const auto r3 = SplitLineInPlace("");
  assert(r3.command.empty());  // 342393c suppresses "no such command"

  const int max_typed_after_prompt = kColumns - 2;  // '>' + right cursor margin
  assert(max_typed_after_prompt == 58);

  std::cout << "[16.2] OK: strchr in-place split, echo NULL-guard (1c63f62), blank line suppress, max=58\n";
}

// ============================================================================
// 16.3: clear command & InnerWriter 4-partition & C5 geometry (osbook_day16c)
// ============================================================================

void VerifySection16_3() {
  constexpr int inner_total = kInnerW * kInnerH;
  constexpr int clear_grid = (8 * kColumns) * (16 * kRows);
  constexpr int black_padding = 4356;
  constexpr int dark_border = 735;
  constexpr int unpainted_edge = 733;
  static_assert(clear_grid + black_padding + dark_border + unpainted_edge == inner_total);

  // C5 pitfall: calling Writer() instead of InnerWriter() with {4, 4}, {480, 240}
  constexpr Rect wrong_fill{4, 4, 480, 240};
  constexpr Rect title_bar{4, 4, 480, 17};   // 8,160 px
  constexpr Rect close_btn{468, 5, 16, 14};
  constexpr Rect text_grid_outer{8, 28, 480, 240};

  // Match TerminalClearSimulator::wrong_writer_overlap geometry:
  constexpr int title_destroyed_px = OverlapArea(wrong_fill, title_bar);
  // In MikanOS, close button is at {width - 21, 5}, size {16, 14} -> {475, 5, 16, 14}
  constexpr Rect close_btn_real{kOuterW - 21, 5, 16, 14};
  constexpr int close_overlap_px = OverlapArea(wrong_fill, close_btn_real);
  constexpr int text_cleared_px = OverlapArea(wrong_fill, text_grid_outer);
  constexpr int dirty_px = text_grid_outer.Area() - text_cleared_px;
  static_assert(title_destroyed_px == 8160);
  static_assert(close_overlap_px == 126);
  static_assert(text_cleared_px == 102816);
  static_assert(dirty_px == 12384);
  (void)close_btn;

  std::cout << "[16.3] OK: InnerSize 4-partition (121,024 px), C5 wrong Writer() (8,160/126/12,384 px)\n";
}

// ============================================================================
// 16.4: lspci command & pci::MakeAddress & format buffer (osbook_day16d)
// ============================================================================

struct ClassCode {
  uint8_t base = 0;
  uint8_t sub = 0;
  uint8_t interface = 0;
};

struct PciDevice {
  uint8_t bus = 0;
  uint8_t device = 0;
  uint8_t function = 0;
  uint8_t header_type = 0;
  ClassCode class_code{};
};

static_assert(sizeof(ClassCode) == 3);
static_assert(sizeof(PciDevice) == 7);
static_assert(alignof(PciDevice) == 1);

constexpr uint32_t MakeAddress(uint8_t bus, uint8_t device, uint8_t function, uint8_t reg_addr) {
  auto shl = [](uint32_t x, unsigned int bits) -> uint32_t { return x << bits; };
  return shl(1, 31) | shl(bus, 16) | shl(device, 11) | shl(function, 8) | (reg_addr & 0xfcu);
}

constexpr uint32_t ClassCodeLeU32(const ClassCode& cc) {
  return static_cast<uint32_t>(cc.base) |
         (static_cast<uint32_t>(cc.sub) << 8) |
         (static_cast<uint32_t>(cc.interface) << 16);
}

static_assert(MakeAddress(0, 1, 0, 0) == 0x80000800u);
static_assert(ClassCodeLeU32({0x0c, 0x03, 0x30}) == 0x0030030cu);

void VerifySection16_4() {
  char s[64]{};
  const PciDevice xhci{0, 4, 0, 0, {0x0c, 0x03, 0x30}};
  const uint16_t vendor_id = 0x1b36;

  // Exact ab7ee99 format: "%02x:%02x.%d header=%02x class=%02x.%02x.%02x\n" -> 33 chars (34 B)
  const int n1 = std::snprintf(
      s, sizeof(s), "%02x:%02x.%d header=%02x class=%02x.%02x.%02x\n",
      xhci.bus, xhci.device, xhci.function, xhci.header_type,
      xhci.class_code.base, xhci.class_code.sub, xhci.class_code.interface);
  assert(n1 == 33);
  assert(std::strlen(s) == 33);

  // Exact c68deff format: "%02x:%02x.%d vend=%04x head=%02x class=%02x.%02x.%02x\n" -> 41 chars (42 B)
  const int n2 = std::snprintf(
      s, sizeof(s), "%02x:%02x.%d vend=%04x head=%02x class=%02x.%02x.%02x\n",
      xhci.bus, xhci.device, xhci.function, vendor_id, xhci.header_type,
      xhci.class_code.base, xhci.class_code.sub, xhci.class_code.interface);
  assert(n2 == 41);
  assert(std::strlen(s) == 41);

  // Worst case with 8-bit bus/dev/header/class and 16-bit vendor
  const int n_worst = std::snprintf(
      s, sizeof(s), "%02x:%02x.%d vend=%04x head=%02x class=%02x.%02x.%02x\n",
      0xff, 0x1f, 7, 0xffff, 0xff, 0xff, 0xff, 0xff);
  assert(n_worst == 41);
  // Signed/expanded defensive margin (TerminalLspciSimulator assumes 43 chars -> 20 B margin)
  assert(sizeof(s) - static_cast<size_t>(43 + 1) == 20);

  std::cout << "[16.4] OK: MakeAddress=0x80000800, LE=0x0030030c, PciDevice=7B, fmt="
            << n1 << "->" << n2 << " chars\n";
}

// ============================================================================
// 16.5: Command history deque & HID 0x52/0x51 & H1 fix (osbook_day16e)
// ============================================================================

struct MiniHistoryTerminal {
  std::array<char, kLineMax> linebuf{};
  int linebuf_index = 0;
  std::deque<std::array<char, kLineMax>> cmd_history{};
  int cmd_history_index = -1;

  MiniHistoryTerminal() { cmd_history.resize(kHistorySize); }

  void Type(const char* s) {
    for (size_t i = 0; s[i] != '\0'; ++i) {
      if (linebuf_index < kLineMax - 1) {
        linebuf[static_cast<size_t>(linebuf_index++)] = s[i];
      }
    }
    linebuf[static_cast<size_t>(linebuf_index)] = '\0';
  }

  void ExecuteLine(bool buggy_1dfc4f3 = false) {
    if (buggy_1dfc4f3) {
      linebuf_index = 0;
      linebuf[0] = '\0';
    }
    if (linebuf[0] != '\0') {
      cmd_history.pop_back();
      cmd_history.push_front(linebuf);
    }
    linebuf_index = 0;
    linebuf[0] = '\0';
    cmd_history_index = -1;
  }

  Rect HistoryUpDown(int direction) {
    if (direction == -1 && cmd_history_index >= 0) {
      --cmd_history_index;
    } else if (direction == 1 && cmd_history_index + 1 < static_cast<int>(cmd_history.size())) {
      ++cmd_history_index;
    }
    if (cmd_history_index >= 0) {
      linebuf = cmd_history[static_cast<size_t>(cmd_history_index)];
      linebuf_index = static_cast<int>(std::strlen(linebuf.data()));
    } else {
      linebuf[0] = '\0';
      linebuf_index = 0;
    }
    return {16, 28, 472, 16};  // protects '>' prompt
  }
};

void VerifySection16_5() {
  MiniHistoryTerminal buggy;
  buggy.Type("echo abc");
  buggy.ExecuteLine(true);
  assert(std::string(buggy.cmd_history[0].data()).empty());  // H1 bug: saved 0 entries

  MiniHistoryTerminal fixed;
  fixed.Type("echo one");
  fixed.ExecuteLine(false);
  fixed.Type("lspci");
  fixed.ExecuteLine(false);
  assert(fixed.cmd_history.size() == kHistorySize);

  const Rect area = fixed.HistoryUpDown(+1);  // HID 0x52 Up
  assert(area.Area() == 7552);
  assert(std::string(fixed.linebuf.data()) == "lspci");
  fixed.HistoryUpDown(+1);
  assert(std::string(fixed.linebuf.data()) == "echo one");
  fixed.HistoryUpDown(-1);  // HID 0x51 Down
  assert(std::string(fixed.linebuf.data()) == "lspci");
  fixed.HistoryUpDown(-1);
  assert(std::string(fixed.linebuf.data()).empty());

  const double ratio = static_cast<double>(kInnerW * kInnerH) / area.Area();
  assert(ratio > 16.0 && ratio < 16.05);

  std::cout << "[16.5] OK: deque 8x128B=1,024B, H1 bug vs fix, HID 0x"
            << std::hex << int{kKeyUpArrow} << "/0x" << int{kKeyDownArrow} << std::dec
            << ", draw_area=7,552 px\n";
}

// ============================================================================
// 16.6: Power saving via TaskB removal & 60s (6,000 ticks) sim (osbook_day16f)
// ============================================================================

struct PowerMetrics {
  int terminal_id = 0;
  int idle_hlt_ticks = 0;
  int if0_leaks = 0;
  int64_t total_pixels = 0;
};

PowerMetrics Simulate60s(const std::string& mode) {
  constexpr int kTotalTicks = 6000;
  constexpr int kTimerFreqHz = 100;
  constexpr int kTimer05SecTicks = 50;
  constexpr int64_t kMainWinPx = 160 * 52;
  constexpr int64_t kTextWinPx = 160 * 52;
  constexpr int64_t kTaskBWinPx = 160 * 52;
  constexpr int64_t kCursorPx = 7 * 15;

  PowerMetrics m{};
  m.terminal_id = (mode == "day16e") ? 4 : 3;
  for (int t = 1; t <= kTotalTicks; ++t) {
    const bool cursor_to = (t % kTimer05SecTicks == 0);
    if (mode == "day16e") {
      m.total_pixels += kTaskBWinPx + kMainWinPx;
      if (cursor_to) {
        m.total_pixels += kTextWinPx + kMainWinPx + kCursorPx;
        ++m.if0_leaks;
      }
    } else if (mode == "day16f") {
      if (cursor_to) {
        // S3: main_window drawn twice per 0.5 s burst; S2: TaskTerminal IF=0 leak
        m.total_pixels += kTextWinPx + kMainWinPx + kCursorPx + kMainWinPx;
        ++m.if0_leaks;
      } else {
        ++m.idle_hlt_ticks;
      }
    } else {
      if (cursor_to) {
        if (t % kTimerFreqHz == 0) {
          m.total_pixels += kMainWinPx;
        }
        m.total_pixels += kCursorPx;
      } else {
        ++m.idle_hlt_ticks;
      }
    }
  }
  return m;
}

void VerifySection16_6() {
  const auto e = Simulate60s("day16e");
  const auto f = Simulate60s("day16f");
  const auto b = Simulate60s("bonus");

  assert(e.terminal_id == 4 && f.terminal_id == 3 && b.terminal_id == 3);
  assert(e.idle_hlt_ticks == 0 && f.idle_hlt_ticks == 5880 && b.idle_hlt_ticks == 5880);
  assert(e.total_pixels == 101849400);
  assert(f.total_pixels == 3007800);
  assert(b.total_pixels == 511800);
  assert(f.if0_leaks == 120 && b.if0_leaks == 0);

  const double sp_f = static_cast<double>(e.total_pixels) / static_cast<double>(f.total_pixels);
  const double sp_b = static_cast<double>(f.total_pixels) / static_cast<double>(b.total_pixels);
  assert(sp_f > 33.8 && sp_f < 33.9);
  assert(sp_b > 5.8 && sp_b < 5.9);

  std::cout << "[16.6] OK: TaskB removed (ID 4->3), HLT 0%->98%, pixels "
            << e.total_pixels << " -> " << f.total_pixels << " -> " << b.total_pixels
            << " (" << std::fixed << std::setprecision(2) << sp_f << "x / " << sp_b << "x)\n";
}

}  // namespace mikan_ch16_ex

int main() {
  std::cout << "=== Chapter 16 Comprehensive Exercises (C++20 Verification) ===\n";
  mikan_ch16_ex::VerifySection16_1();
  mikan_ch16_ex::VerifySection16_2();
  mikan_ch16_ex::VerifySection16_3();
  mikan_ch16_ex::VerifySection16_4();
  mikan_ch16_ex::VerifySection16_5();
  mikan_ch16_ex::VerifySection16_6();
  std::cout << "All Chapter 16 exercises verified successfully!\n";
  return 0;
}

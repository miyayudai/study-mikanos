// Chapter 16.1: Routing Key Events to Active Window (osbook_day16a)
// Commits: a2576e3..f894326 (8 commits, 8 unique files, net +113/-38, raw +133/-58)
//
// Self-contained C++20 host verification for:
//   1. Terminal & ToplevelWindow geometry constants (60x15, kLineMax=128,
//      CalcCursorPos unified y=4, DrawArea 16x16 = 256 px -> 534.75x vs 496x276)
//   2. layer_task_map (std::map<unsigned int, uint64_t>) key routing in main.cpp:
//        - text_window_layer_id -> InputTextWindow
//        - task_b_window_layer_id -> 's' sleep / 'w' wakeup
//        - registered terminal layer -> SendMessage(task_id, *msg)
//        - unregistered layer -> "key push not handled"
//   3. Terminal::InputKey(modifier, keycode, ascii) state machine & pixel consistency:
//        - Normal ASCII typing (writes glyph at old pos, cursor at new pos, returns {old_pos, {16,16}})
//        - Backspace '\b' (decrements cursor_.x and linebuf_index_, erases glyph, returns {new_pos, {16,16}})
//        - Backspace at cursor_.x == 0 (safe no-op)
//        - Column saturation at cursor_.x == kColumns - 1 (59)
//        - Enter '\n' before bottom row (NUL-terminates without trailing LF [f894326], advances cursor_.y)
//        - Enter '\n' at bottom row (Scroll1() shifts rows 1..14 -> 0..13, clears row 14)
//        - Incremental DrawArea copy yields 0 pixel mismatches against window shadow buffer!
//   4. Commit evolution & pitfalls audit (K1-K6):
//        - b79354a (linebuf_ size 61 < kLineMax 128) -> 2d6e7fc fix (size 128)
//        - 6e3c92a (trailing '\n' stored in linebuf_) -> f894326 fix (no LF stored)
//        - K5: Esc (0x29 -> ascii 0x08 == '\b') acts like Backspace
//        - K6: ascii == 0 (modifier-only / arrow) forces cursor visible & emits 16x16 DrawArea

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace mikan_ch16_1 {

struct PixelColor {
  uint8_t r = 0;
  uint8_t g = 0;
  uint8_t b = 0;
  constexpr bool operator==(const PixelColor&) const = default;
};

constexpr PixelColor ToColor(uint32_t c) {
  return {
      static_cast<uint8_t>((c >> 16) & 0xff),
      static_cast<uint8_t>((c >> 8) & 0xff),
      static_cast<uint8_t>(c & 0xff),
  };
}

template <typename T>
struct Vector2D {
  T x = 0;
  T y = 0;
  constexpr bool operator==(const Vector2D&) const = default;
  constexpr Vector2D operator+(const Vector2D& rhs) const { return {x + rhs.x, y + rhs.y}; }
  constexpr Vector2D operator-(const Vector2D& rhs) const { return {x - rhs.x, y - rhs.y}; }
};

template <typename T>
struct Rectangle {
  Vector2D<T> pos{};
  Vector2D<T> size{};
  constexpr bool operator==(const Rectangle&) const = default;
};

// =========================================================================
// 1. Exact osbook_day16a geometry & constants (compile-time verified)
// =========================================================================
struct TerminalConst {
  static constexpr int kRows = 15;
  static constexpr int kColumns = 60;
  static constexpr int kLineMax = 128;
  static constexpr Vector2D<int> kTopLeftMargin{4, 24};
  static constexpr Vector2D<int> kBottomRightMargin{4, 4};
  static constexpr int kMarginX = kTopLeftMargin.x + kBottomRightMargin.x;  // 8
  static constexpr int kMarginY = kTopLeftMargin.y + kBottomRightMargin.y;  // 28
  static constexpr int kOuterW = kColumns * 8 + 8 + kMarginX;               // 496
  static constexpr int kOuterH = kRows * 16 + 8 + kMarginY;                 // 276
  static constexpr int kInnerW = kOuterW - kMarginX;                        // 488
  static constexpr int kInnerH = kOuterH - kMarginY;                        // 248

  static constexpr Vector2D<int> CalcCursorPos(int col, int row) {
    return kTopLeftMargin + Vector2D<int>{4 + 8 * col, 4 + 16 * row};
  }
};

static_assert(TerminalConst::kOuterW == 496);
static_assert(TerminalConst::kOuterH == 276);
static_assert(TerminalConst::kInnerW == 488);
static_assert(TerminalConst::kInnerH == 248);
static_assert(TerminalConst::kOuterW * TerminalConst::kOuterH == 136896);
static_assert(TerminalConst::kInnerW * TerminalConst::kInnerH == 121024);
static_assert(TerminalConst::CalcCursorPos(0, 0) == Vector2D<int>{8, 28});
static_assert(TerminalConst::CalcCursorPos(59, 14) == Vector2D<int>{480, 252});
static_assert(TerminalConst::kLineMax == 128);
static_assert(16 * 16 == 256);
static_assert(7 * 15 == 105);

// Scroll1() rectangle verification
constexpr Rectangle<int> kScrollMoveSrc{
    TerminalConst::kTopLeftMargin + Vector2D<int>{4, 4 + 16},
    {8 * TerminalConst::kColumns, 16 * (TerminalConst::kRows - 1)},
};
constexpr Vector2D<int> kScrollMoveDst =
    TerminalConst::kTopLeftMargin + Vector2D<int>{4, 4};
static_assert(kScrollMoveSrc == Rectangle<int>{{8, 44}, {480, 224}});
static_assert(kScrollMoveDst == Vector2D<int>{8, 28});

// =========================================================================
// 2. Host FrameBuffer + Window + Terminal simulator
// =========================================================================
class FrameBuffer {
 public:
  FrameBuffer(int w, int h) : w_{w}, h_{h}, pixels_(static_cast<size_t>(w * h)) {}

  int Width() const { return w_; }
  int Height() const { return h_; }

  void Write(Vector2D<int> pos, PixelColor c) {
    if (pos.x < 0 || pos.y < 0 || pos.x >= w_ || pos.y >= h_) {
      return;
    }
    pixels_[static_cast<size_t>(pos.y * w_ + pos.x)] = c;
  }

  PixelColor At(Vector2D<int> pos) const {
    return pixels_[static_cast<size_t>(pos.y * w_ + pos.x)];
  }

  void FillRect(Vector2D<int> pos, Vector2D<int> size, PixelColor c) {
    for (int dy = 0; dy < size.y; ++dy) {
      for (int dx = 0; dx < size.x; ++dx) {
        Write({pos.x + dx, pos.y + dy}, c);
      }
    }
  }

  // Exact overlap-safe Move matching FrameBuffer::Move (scrolls up when dst.y < src.pos.y)
  void Move(Vector2D<int> dst_pos, const Rectangle<int>& src) {
    if (dst_pos.y < src.pos.y) {
      for (int dy = 0; dy < src.size.y; ++dy) {
        for (int dx = 0; dx < src.size.x; ++dx) {
          Write({dst_pos.x + dx, dst_pos.y + dy},
                At({src.pos.x + dx, src.pos.y + dy}));
        }
      }
    } else {
      for (int dy = src.size.y - 1; dy >= 0; --dy) {
        for (int dx = 0; dx < src.size.x; ++dx) {
          Write({dst_pos.x + dx, dst_pos.y + dy},
                At({src.pos.x + dx, src.pos.y + dy}));
        }
      }
    }
  }

  void CopyAreaFrom(const FrameBuffer& src, const Rectangle<int>& area) {
    for (int dy = 0; dy < area.size.y; ++dy) {
      for (int dx = 0; dx < area.size.x; ++dx) {
        const Vector2D<int> p{area.pos.x + dx, area.pos.y + dy};
        Write(p, src.At(p));
      }
    }
  }

  int CountDiffPixels(const FrameBuffer& other) const {
    assert(w_ == other.w_ && h_ == other.h_);
    int diff = 0;
    for (size_t i = 0; i < pixels_.size(); ++i) {
      if (pixels_[i] != other.pixels_[i]) {
        ++diff;
      }
    }
    return diff;
  }

 private:
  int w_;
  int h_;
  std::vector<PixelColor> pixels_;
};

// Deterministic 8x16 glyph marker (unique per ASCII byte) for exact pixel verification
void DrawTestGlyph(FrameBuffer& fb, Vector2D<int> pos, char c, PixelColor color) {
  const uint8_t code = static_cast<uint8_t>(c);
  for (int dy = 0; dy < 16; ++dy) {
    for (int dx = 0; dx < 8; ++dx) {
      const bool on = (dy == 0 && dx < 8 && ((code >> dx) & 1u) != 0u) ||
                      (dy >= 2 && dy < 14 && (dx == 1 || dx == 6));
      if (on) {
        fb.Write({pos.x + dx, pos.y + dy}, color);
      }
    }
  }
}

class HostTerminal {
 public:
  HostTerminal()
      : window_{TerminalConst::kOuterW, TerminalConst::kOuterH},
        screen_{TerminalConst::kOuterW, TerminalConst::kOuterH} {
    window_.FillRect({0, 0}, {TerminalConst::kOuterW, TerminalConst::kOuterH},
                     ToColor(0xc6c6c6));
    window_.FillRect(TerminalConst::kTopLeftMargin,
                     {TerminalConst::kInnerW, TerminalConst::kInnerH},
                     ToColor(0x000000));
    screen_.CopyAreaFrom(window_,
                         {{0, 0}, {TerminalConst::kOuterW, TerminalConst::kOuterH}});
  }

  Vector2D<int> CalcCursorPos() const {
    return TerminalConst::CalcCursorPos(cursor_.x, cursor_.y);
  }

  void DrawCursor(bool visible) {
    const auto color = visible ? ToColor(0xffffff) : ToColor(0x000000);
    window_.FillRect(CalcCursorPos(), {7, 15}, color);
  }

  Rectangle<int> BlinkCursor() {
    cursor_visible_ = !cursor_visible_;
    DrawCursor(cursor_visible_);
    const Rectangle<int> area{CalcCursorPos(), {7, 15}};
    screen_.CopyAreaFrom(window_, area);
    return area;
  }

  void Scroll1() {
    Rectangle<int> move_src{
        TerminalConst::kTopLeftMargin + Vector2D<int>{4, 4 + 16},
        {8 * TerminalConst::kColumns, 16 * (TerminalConst::kRows - 1)},
    };
    window_.Move(TerminalConst::kTopLeftMargin + Vector2D<int>{4, 4}, move_src);
    window_.FillRect(
        TerminalConst::kTopLeftMargin + Vector2D<int>{4, 4 + 16 * cursor_.y},
        {8 * TerminalConst::kColumns, 16},
        ToColor(0x000000));
    ++scroll_count_;
  }

  // Exact osbook_day16a (commit f894326) InputKey semantics
  Rectangle<int> InputKey(uint8_t /*modifier*/, uint8_t /*keycode*/, char ascii) {
    DrawCursor(false);

    Rectangle<int> draw_area{CalcCursorPos(), {8 * 2, 16}};

    if (ascii == '\n') {
      linebuf_[static_cast<size_t>(linebuf_index_)] = 0;
      submitted_lines_.emplace_back(&linebuf_[0]);
      linebuf_index_ = 0;
      cursor_.x = 0;
      if (cursor_.y < TerminalConst::kRows - 1) {
        ++cursor_.y;
      } else {
        Scroll1();
      }
      draw_area.pos = TerminalConst::kTopLeftMargin;
      draw_area.size = {TerminalConst::kInnerW, TerminalConst::kInnerH};
    } else if (ascii == '\b') {
      if (cursor_.x > 0) {
        --cursor_.x;
        window_.FillRect(CalcCursorPos(), {8, 16}, ToColor(0x000000));
        draw_area.pos = CalcCursorPos();
        if (linebuf_index_ > 0) {
          --linebuf_index_;
        }
      }
    } else if (ascii != 0) {
      if (cursor_.x < TerminalConst::kColumns - 1 &&
          linebuf_index_ < TerminalConst::kLineMax - 1) {
        linebuf_[static_cast<size_t>(linebuf_index_)] = ascii;
        ++linebuf_index_;
        DrawTestGlyph(window_, CalcCursorPos(), ascii, ToColor(0xffffff));
        ++cursor_.x;
      }
    }

    DrawCursor(true);
    cursor_visible_ = true;

    // Apply ONLY the returned DrawArea to screen_ (just like Main Task DrawArea)
    screen_.CopyAreaFrom(window_, draw_area);
    total_draw_area_px_ += static_cast<uint64_t>(draw_area.size.x * draw_area.size.y);
    ++input_calls_;
    return draw_area;
  }

  int PixelMismatchCount() const { return window_.CountDiffPixels(screen_); }
  Vector2D<int> Cursor() const { return cursor_; }
  int LinebufIndex() const { return linebuf_index_; }
  int ScrollCount() const { return scroll_count_; }
  bool CursorVisible() const { return cursor_visible_; }
  uint64_t TotalDrawAreaPixels() const { return total_draw_area_px_; }
  uint64_t InputCalls() const { return input_calls_; }
  const std::vector<std::string>& SubmittedLines() const { return submitted_lines_; }
  const FrameBuffer& WindowBuffer() const { return window_; }

  std::string CurrentLine() const {
    return std::string(linebuf_.data(), static_cast<size_t>(linebuf_index_));
  }

 private:
  FrameBuffer window_;
  FrameBuffer screen_;
  Vector2D<int> cursor_{0, 0};
  bool cursor_visible_{false};
  int linebuf_index_{0};
  std::array<char, TerminalConst::kLineMax> linebuf_{};
  int scroll_count_{0};
  uint64_t total_draw_area_px_{0};
  uint64_t input_calls_{0};
  std::vector<std::string> submitted_lines_;
};

// =========================================================================
// 3. Key routing simulator (exact main.cpp osbook_day16a logic)
// =========================================================================
enum class RouteTarget {
  kTextWindow,
  kTaskBControl,
  kTaskMessage,
  kUnhandled,
};

struct KeyEvent {
  uint8_t modifier = 0;
  uint8_t keycode = 0;
  char ascii = 0;
};

struct RouteResult {
  RouteTarget target = RouteTarget::kUnhandled;
  uint64_t dest_task_id = 0;
};

class KeyRouter {
 public:
  KeyRouter(unsigned int text_win_id, unsigned int task_b_win_id)
      : text_win_id_{text_win_id}, task_b_win_id_{task_b_win_id} {}

  void RegisterLayerTask(unsigned int layer_id, uint64_t task_id) {
    layer_task_map_.insert(std::make_pair(layer_id, task_id));
  }

  RouteResult Route(unsigned int active_layer_id, const KeyEvent& /*ev*/) const {
    if (active_layer_id == text_win_id_) {
      return {RouteTarget::kTextWindow, 1};
    }
    if (active_layer_id == task_b_win_id_) {
      return {RouteTarget::kTaskBControl, 1};
    }
    auto it = layer_task_map_.find(active_layer_id);
    if (it != layer_task_map_.end()) {
      return {RouteTarget::kTaskMessage, it->second};
    }
    return {RouteTarget::kUnhandled, 0};
  }

 private:
  unsigned int text_win_id_;
  unsigned int task_b_win_id_;
  std::map<unsigned int, uint64_t> layer_task_map_;
};

}  // namespace mikan_ch16_1

int main() {
  using namespace mikan_ch16_1;

  // Test 1: Geometry & DrawArea speedup ratios
  const double key_speedup =
      static_cast<double>(TerminalConst::kOuterW * TerminalConst::kOuterH) / 256.0;
  const double enter_ratio =
      static_cast<double>(TerminalConst::kOuterW * TerminalConst::kOuterH) /
      static_cast<double>(TerminalConst::kInnerW * TerminalConst::kInnerH);
  std::cout << "[1] Terminal geometry: outer=" << TerminalConst::kOuterW << "x"
            << TerminalConst::kOuterH << " ("
            << (TerminalConst::kOuterW * TerminalConst::kOuterH)
            << " px), inner=" << TerminalConst::kInnerW << "x"
            << TerminalConst::kInnerH << " ("
            << (TerminalConst::kInnerW * TerminalConst::kInnerH)
            << " px), Key/BS DrawArea=16x16 (256 px, " << key_speedup
            << "x speedup), Enter/Full=" << enter_ratio << "x\n";

  // Test 2: layer_task_map routing matrix
  KeyRouter router(/*text_win_id=*/3, /*task_b_win_id=*/4);
  router.RegisterLayerTask(/*terminal_layer_id=*/5, /*task_terminal_id=*/4);
  assert(router.Route(3, {0, 0x04, 'a'}).target == RouteTarget::kTextWindow);
  assert(router.Route(4, {0, 0x16, 's'}).target == RouteTarget::kTaskBControl);
  const auto r_term = router.Route(5, {0, 0x04, 'a'});
  assert(r_term.target == RouteTarget::kTaskMessage && r_term.dest_task_id == 4);
  assert(router.Route(1, {0, 0x04, 'a'}).target == RouteTarget::kUnhandled);
  std::cout << "[2] layer_task_map routing verified (TextWindow / TaskB / MikanTerm->Task#4 / Unhandled)\n";

  // Test 3: Normal typing + Backspace + exact DrawArea pixel consistency
  HostTerminal term;
  for (char c : std::string("ecxo")) {
    const auto area = term.InputKey(0, 0, c);
    assert(area.size == (Vector2D<int>{16, 16}));
    assert(term.PixelMismatchCount() == 0);
  }
  assert(term.CurrentLine() == "ecxo");
  assert(term.Cursor() == (Vector2D<int>{4, 0}));

  // Backspace twice ('o', 'x') then type "ho"
  assert(term.InputKey(0, 0x2A, '\b').size == (Vector2D<int>{16, 16}));
  assert(term.PixelMismatchCount() == 0);
  assert(term.InputKey(0, 0x2A, '\b').size == (Vector2D<int>{16, 16}));
  assert(term.PixelMismatchCount() == 0);
  assert(term.CurrentLine() == "ec");
  assert(term.Cursor() == (Vector2D<int>{2, 0}));

  for (char c : std::string("ho hello")) {
    term.InputKey(0, 0, c);
    assert(term.PixelMismatchCount() == 0);
  }
  assert(term.CurrentLine() == "echo hello");
  assert(term.Cursor() == (Vector2D<int>{10, 0}));
  assert(term.LinebufIndex() == 10);

  // Enter -> f894326 guarantees NO trailing LF in linebuf_
  const auto enter_area = term.InputKey(0, 0x28, '\n');
  assert(enter_area == (Rectangle<int>{{4, 24}, {488, 248}}));
  assert(term.PixelMismatchCount() == 0);
  assert(term.SubmittedLines().back() == "echo hello");
  assert(term.Cursor() == (Vector2D<int>{0, 1}));
  assert(term.LinebufIndex() == 0);
  std::cout << "[3] Typing + BS + Enter verified: line=\"" << term.SubmittedLines().back()
            << "\" (no trailing LF per f894326), 0 mismatched pixels\n";

  // Test 4: Backspace at column 0 is a safe no-op
  term.InputKey(0, 0x2A, '\b');
  assert(term.Cursor() == (Vector2D<int>{0, 1}));
  assert(term.LinebufIndex() == 0);
  assert(term.PixelMismatchCount() == 0);

  // Test 5: Column saturation at kColumns - 1 (59)
  for (int i = 0; i < 65; ++i) {
    term.InputKey(0, 0, 'A');
  }
  assert(term.Cursor().x == TerminalConst::kColumns - 1);  // 59
  assert(term.LinebufIndex() == TerminalConst::kColumns - 1);
  assert(term.PixelMismatchCount() == 0);
  term.InputKey(0, 0x28, '\n');
  assert(term.SubmittedLines().back().size() == 59u);
  std::cout << "[4] Column-0 BS no-op & column saturation (59 chars) verified\n";

  // Test 6: Scroll1() verification when Enter is pressed on row 14
  while (term.Cursor().y < TerminalConst::kRows - 1) {
    term.InputKey(0, 0, 'L');
    term.InputKey(0, 0x28, '\n');
  }
  assert(term.Cursor().y == 14 && term.ScrollCount() == 0);
  // Capture row 14 line before scroll (write "BOTTOM" on row 14)
  for (char c : std::string("BOTTOM")) {
    term.InputKey(0, 0, c);
  }
  // Snapshot pixel color at (pos of 'B' on row 14, offset +0..+7)
  const auto row14_pos = TerminalConst::CalcCursorPos(0, 14);
  const auto row13_pos = TerminalConst::CalcCursorPos(0, 13);
  const auto before_row14_px = term.WindowBuffer().At({row14_pos.x + 1, row14_pos.y + 3});
  assert(before_row14_px == ToColor(0xffffff));

  // Press Enter on row 14 -> triggers Scroll1()!
  term.InputKey(0, 0x28, '\n');
  assert(term.ScrollCount() == 1);
  assert(term.Cursor() == (Vector2D<int>{0, 14}));
  assert(term.PixelMismatchCount() == 0);
  // Old row 14 'B' shifted up into row 13!
  const auto after_row13_px = term.WindowBuffer().At({row13_pos.x + 1, row13_pos.y + 3});
  assert(after_row13_px == ToColor(0xffffff));
  // New row 14 past cursor (x >= 8) must be cleared black!
  const auto after_row14_clear = term.WindowBuffer().At({row14_pos.x + 16, row14_pos.y + 3});
  assert(after_row14_clear == ToColor(0x000000));
  std::cout << "[5] Scroll1() verified: row 14 -> row 13 shift exact, row 14 cleared, 0 mismatched px\n";

  // Test 7: K5 (Esc 0x29 -> ascii 0x08 == '\b') & K6 (modifier-only ascii==0 forces cursor ON)
  term.InputKey(0, 0x04, 'a');
  term.InputKey(0, 0x05, 'b');
  assert(term.CurrentLine() == "ab");
  // Esc maps to 0x08 in keyboard.cpp line 15 -> deletes 'b'!
  term.InputKey(0, 0x29, 0x08);
  assert(term.CurrentLine() == "a");
  // Toggle cursor OFF via BlinkCursor(), then send Shift-only (ascii == 0)
  term.BlinkCursor();
  assert(!term.CursorVisible());
  const auto mod_area = term.InputKey(0x02, 0, 0);
  assert(term.CursorVisible());  // K6: forced visible!
  assert(mod_area.size == (Vector2D<int>{16, 16}));
  assert(term.PixelMismatchCount() == 0);
  std::cout << "[6] Pitfalls verified: K5 Esc(0x08) acts as BS, K6 ascii==0 forces cursor ON & 16x16 DrawArea\n";

  // Test 8: 17-keystroke session ("echo hello world\n") transfer comparison
  HostTerminal bench;
  const std::string cmd = "echo hello world\n";
  for (char c : cmd) {
    bench.InputKey(0, 0, c);
  }
  const uint64_t full_total = static_cast<uint64_t>(cmd.size()) *
                              TerminalConst::kOuterW * TerminalConst::kOuterH;
  const double session_ratio =
      static_cast<double>(full_total) / static_cast<double>(bench.TotalDrawAreaPixels());
  std::cout << "[7] Session \"" << "echo hello world\\n" << "\" (17 keys): full="
            << full_total << " px vs day16a=" << bench.TotalDrawAreaPixels()
            << " px (" << session_ratio << "x total; normal 16 keys = "
            << (16u * 256u) << " px vs " << (16u * 136896u) << " px)\n";
  std::cout << "[8] All Chapter 16.1 (osbook_day16a) C++20 checks passed!\n";
  return 0;
}

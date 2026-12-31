// Chapter 16.2: Command Line Parsing and echo Command (osbook_day16b)
// Commits: 57f770f..1c63f62 (7 commits, 4 unique files, net +67/-21, raw +72/-26)
//
// Self-contained C++20 host verification for:
//   1. Terminal::Terminal() prompt ">" output & max typed chars per line (58 after ">")
//   2. In-place strchr() command-line splitting (zero allocation, NUL replacement)
//   3. Terminal::ExecuteLine() branches (osbook_day16b commit 1c63f62):
//        - "echo <args>"  -> Print(first_arg) + Print("\n")
//        - "echo"         -> first_arg == nullptr guarded (fixes c166c93 NULL deref E1!)
//        - "echo "        -> first_arg == "" -> "\n"
//        - "echo  a"      -> first_arg == " a" (leading space preserved, E3)
//        - " echo hi"     -> command == "" -> silently ignored (E3)
//        - ""             -> command[0] == 0 -> no error (342393c)
//        - "foo bar"      -> "no such command: foo\n" (c166c93)
//   4. Terminal::Print(const char* s):
//        - newline lambda & Scroll1() at row 14
//        - 60-col exact wrap & trailing "\n" double-newline boundary (E4)
//   5. Exact FrameBuffer pixel consistency (0 mismatches via DrawArea)
//   6. Pitfalls audit E1-E6:
//        - E1: c166c93 NULL deref on bare "echo" (detected safely without UB)
//        - E2: cursor_visible_ stays false after Print(">") despite white cursor drawn
//        - E3: strchr single-space split edge cases
//        - E4: 60-char line + "\n" double newline
//        - E5: Backspace erases prompt ">" because guard checks cursor_.x > 0, not > 1
//        - E6: Enter redraws full inner area 488x248 = 121,024 px + redundant DrawCursor calls

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace mikan_ch16_2 {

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
};

template <typename T>
struct Rectangle {
  Vector2D<T> pos{};
  Vector2D<T> size{};
  constexpr bool operator==(const Rectangle&) const = default;
};

struct TermConst {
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
  static constexpr int kMaxTypedAfterPrompt = (kColumns - 1) - 1;           // 58

  static constexpr Vector2D<int> CalcCursorPos(int col, int row) {
    return kTopLeftMargin + Vector2D<int>{4 + 8 * col, 4 + 16 * row};
  }
};

static_assert(TermConst::kOuterW == 496 && TermConst::kOuterH == 276);
static_assert(TermConst::kInnerW == 488 && TermConst::kInnerH == 248);
static_assert(TermConst::kInnerW * TermConst::kInnerH == 121024);
static_assert(TermConst::kOuterW * TermConst::kOuterH == 136896);
static_assert(TermConst::kMaxTypedAfterPrompt == 58);
static_assert(TermConst::CalcCursorPos(0, 0) == Vector2D<int>{8, 28});
static_assert(TermConst::CalcCursorPos(1, 0) == Vector2D<int>{16, 28});
static_assert(TermConst::CalcCursorPos(59, 14) == Vector2D<int>{480, 252});

// =========================================================================
// 1. Minimal FrameBuffer + deterministic glyph renderer
// =========================================================================
class FrameBuffer {
 public:
  FrameBuffer(int w, int h) : w_{w}, h_{h}, pixels_(static_cast<size_t>(w * h)) {}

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

void DrawTestGlyph(FrameBuffer& fb, Vector2D<int> pos, char c, PixelColor color) {
  const uint8_t code = static_cast<uint8_t>(c);
  for (int dy = 0; dy < 16; ++dy) {
    for (int dx = 0; dx < 8; ++dx) {
      const bool on = (dy == 0 && ((code >> dx) & 1u) != 0u) ||
                      (dy >= 2 && dy < 14 && (dx == 1 || dx == 6));
      if (on) {
        fb.Write({pos.x + dx, pos.y + dy}, color);
      }
    }
  }
}

// =========================================================================
// 2. HostTerminal16b matching osbook_day16b (commit 1c63f62) line-for-line
// =========================================================================
struct SplitResult {
  std::string command;
  bool has_arg = false;
  std::string first_arg;
  ptrdiff_t split_offset = -1;
};

SplitResult InspectInPlaceSplit(const std::string& raw_line) {
  std::array<char, TermConst::kLineMax> buf{};
  assert(raw_line.size() < TermConst::kLineMax);
  std::memcpy(buf.data(), raw_line.data(), raw_line.size());
  buf[raw_line.size()] = '\0';

  char* command = &buf[0];
  char* first_arg = std::strchr(&buf[0], ' ');
  SplitResult res;
  if (first_arg) {
    res.split_offset = first_arg - command;
    *first_arg = '\0';
    ++first_arg;
    res.has_arg = true;
    res.first_arg = first_arg;
  }
  res.command = command;
  return res;
}

class HostTerminal16b {
 public:
  HostTerminal16b()
      : window_{TermConst::kOuterW, TermConst::kOuterH},
        screen_{TermConst::kOuterW, TermConst::kOuterH} {
    window_.FillRect({0, 0}, {TermConst::kOuterW, TermConst::kOuterH},
                     ToColor(0xc6c6c6));
    window_.FillRect(TermConst::kTopLeftMargin,
                     {TermConst::kInnerW, TermConst::kInnerH},
                     ToColor(0x000000));
    ClearTextGrid();
    Print(">");
    // Match Terminal() initial full upload to screen_
    screen_.CopyAreaFrom(window_, {{0, 0}, {TermConst::kOuterW, TermConst::kOuterH}});
  }

  Vector2D<int> CalcCursorPos() const {
    return TermConst::CalcCursorPos(cursor_.x, cursor_.y);
  }

  void DrawCursor(bool visible) {
    const auto color = visible ? ToColor(0xffffff) : ToColor(0x000000);
    window_.FillRect(CalcCursorPos(), {7, 15}, color);
    screen_cursor_drawn_white_ = visible;
    ++draw_cursor_calls_;
  }

  Rectangle<int> BlinkCursor() {
    cursor_visible_ = !cursor_visible_;
    DrawCursor(cursor_visible_);
    const Rectangle<int> area{CalcCursorPos(), {7, 15}};
    screen_.CopyAreaFrom(window_, area);
    return area;
  }

  void Scroll1() {
    const Rectangle<int> move_src{
        TermConst::kTopLeftMargin + Vector2D<int>{4, 4 + 16},
        {8 * TermConst::kColumns, 16 * (TermConst::kRows - 1)},
    };
    window_.Move(TermConst::kTopLeftMargin + Vector2D<int>{4, 4}, move_src);
    window_.FillRect(
        TermConst::kTopLeftMargin + Vector2D<int>{4, 4 + 16 * cursor_.y},
        {8 * TermConst::kColumns, 16},
        ToColor(0x000000));
    for (int r = 0; r < TermConst::kRows - 1; ++r) {
      grid_[static_cast<size_t>(r)] = grid_[static_cast<size_t>(r + 1)];
    }
    grid_[TermConst::kRows - 1].fill(' ');
    ++scroll_count_;
  }

  void Print(const char* s) {
    DrawCursor(false);

    auto newline = [this]() {
      cursor_.x = 0;
      if (cursor_.y < TermConst::kRows - 1) {
        ++cursor_.y;
      } else {
        Scroll1();
      }
    };

    while (*s) {
      if (*s == '\n') {
        newline();
      } else {
        WriteCharAtCursor(*s);
        if (cursor_.x == TermConst::kColumns - 1) {
          newline();
        } else {
          ++cursor_.x;
        }
      }
      ++s;
    }

    DrawCursor(true);
  }

  // Exact osbook_day16b (1c63f62) ExecuteLine; optionally record whether c166c93 would deref NULL.
  void ExecuteLine() {
    char* command = &linebuf_[0];
    char* first_arg = std::strchr(&linebuf_[0], ' ');
    if (first_arg) {
      *first_arg = 0;
      ++first_arg;
    }

    if (std::strcmp(command, "echo") == 0) {
      if (first_arg) {
        Print(first_arg);
      } else {
        ++guarded_null_echo_count_;
      }
      Print("\n");
    } else if (command[0] != 0) {
      Print("no such command: ");
      Print(command);
      Print("\n");
    }
  }

  Rectangle<int> InputKey(uint8_t /*modifier*/, uint8_t /*keycode*/, char ascii) {
    DrawCursor(false);

    Rectangle<int> draw_area{CalcCursorPos(), {8 * 2, 16}};

    if (ascii == '\n') {
      linebuf_[static_cast<size_t>(linebuf_index_)] = 0;
      linebuf_index_ = 0;
      cursor_.x = 0;
      if (cursor_.y < TermConst::kRows - 1) {
        ++cursor_.y;
      } else {
        Scroll1();
      }
      ExecuteLine();
      Print(">");
      draw_area.pos = TermConst::kTopLeftMargin;
      draw_area.size = {TermConst::kInnerW, TermConst::kInnerH};
    } else if (ascii == '\b') {
      if (cursor_.x > 0) {
        --cursor_.x;
        window_.FillRect(CalcCursorPos(), {8, 16}, ToColor(0x000000));
        grid_[static_cast<size_t>(cursor_.y)][static_cast<size_t>(cursor_.x)] = ' ';
        draw_area.pos = CalcCursorPos();
        if (linebuf_index_ > 0) {
          --linebuf_index_;
        }
      }
    } else if (ascii != 0) {
      if (cursor_.x < TermConst::kColumns - 1 &&
          linebuf_index_ < TermConst::kLineMax - 1) {
        linebuf_[static_cast<size_t>(linebuf_index_)] = ascii;
        ++linebuf_index_;
        WriteCharAtCursor(ascii);
        ++cursor_.x;
      }
    }

    DrawCursor(true);
    screen_.CopyAreaFrom(window_, draw_area);
    return draw_area;
  }

  void TypeLine(const std::string& line) {
    for (char c : line) {
      InputKey(0, 0, c);
    }
    InputKey(0, 0x28, '\n');
  }

  std::string RowTextTrimmed(int row) const {
    const auto& r = grid_[static_cast<size_t>(row)];
    std::string s(r.data(), r.size());
    while (!s.empty() && s.back() == ' ') {
      s.pop_back();
    }
    return s;
  }

  Vector2D<int> Cursor() const { return cursor_; }
  int LinebufIndex() const { return linebuf_index_; }
  bool CursorVisibleFlag() const { return cursor_visible_; }
  bool CursorDrawnWhite() const { return screen_cursor_drawn_white_; }
  int GuardedNullEchoCount() const { return guarded_null_echo_count_; }
  int ScrollCount() const { return scroll_count_; }
  int DrawCursorCalls() const { return draw_cursor_calls_; }
  void ResetDrawCursorCalls() { draw_cursor_calls_ = 0; }
  int PixelMismatchCount() const { return window_.CountDiffPixels(screen_); }

 private:
  void ClearTextGrid() {
    for (auto& r : grid_) {
      r.fill(' ');
    }
  }

  void WriteCharAtCursor(char c) {
    DrawTestGlyph(window_, CalcCursorPos(), c, ToColor(0xffffff));
    grid_[static_cast<size_t>(cursor_.y)][static_cast<size_t>(cursor_.x)] = c;
  }

  FrameBuffer window_;
  FrameBuffer screen_;
  std::array<std::array<char, TermConst::kColumns>, TermConst::kRows> grid_{};
  Vector2D<int> cursor_{0, 0};
  bool cursor_visible_{false};
  bool screen_cursor_drawn_white_{false};
  int linebuf_index_{0};
  std::array<char, TermConst::kLineMax> linebuf_{};
  int guarded_null_echo_count_{0};
  int scroll_count_{0};
  int draw_cursor_calls_{0};
};

}  // namespace mikan_ch16_2

int main() {
  using namespace mikan_ch16_2;

  // Test 1: Prompt ">" on startup + E2 cursor_visible_ desync
  HostTerminal16b t0;
  assert(t0.RowTextTrimmed(0) == ">");
  assert(t0.Cursor() == (Vector2D<int>{1, 0}));
  assert(t0.CursorDrawnWhite() == true);
  assert(t0.CursorVisibleFlag() == false);  // E2!
  t0.BlinkCursor();
  assert(t0.CursorVisibleFlag() == true && t0.CursorDrawnWhite() == true);  // 1st blink stays white!
  t0.BlinkCursor();
  assert(t0.CursorVisibleFlag() == false && t0.CursorDrawnWhite() == false);
  std::cout << "[1] Prompt '>' & E2 cursor_visible_ desync verified (first blink white->white)\n";

  // Test 2: In-place strchr() split semantics
  const auto sp1 = InspectInPlaceSplit("echo hello world");
  assert(sp1.command == "echo" && sp1.has_arg && sp1.first_arg == "hello world" &&
         sp1.split_offset == 4);
  const auto sp2 = InspectInPlaceSplit("echo");
  assert(sp2.command == "echo" && !sp2.has_arg && sp2.split_offset == -1);
  const auto sp3 = InspectInPlaceSplit("echo ");
  assert(sp3.command == "echo" && sp3.has_arg && sp3.first_arg.empty() &&
         sp3.split_offset == 4);
  const auto sp4 = InspectInPlaceSplit("echo  a");
  assert(sp4.command == "echo" && sp4.has_arg && sp4.first_arg == " a");
  const auto sp5 = InspectInPlaceSplit(" echo hi");
  assert(sp5.command.empty() && sp5.has_arg && sp5.first_arg == "echo hi" &&
         sp5.split_offset == 0);
  const auto sp6 = InspectInPlaceSplit("foo bar baz");
  assert(sp6.command == "foo" && sp6.has_arg && sp6.first_arg == "bar baz");
  std::cout << "[2] In-place strchr() split matrix verified (6 cases, zero heap allocation)\n";

  // Test 3: All ExecuteLine() branches on HostTerminal16b
  HostTerminal16b term;
  term.TypeLine("echo hello world");
  assert(term.RowTextTrimmed(0) == ">echo hello world");
  assert(term.RowTextTrimmed(1) == "hello world");
  assert(term.RowTextTrimmed(2) == ">");

  term.TypeLine("echo");  // E1: bare echo guarded (1c63f62)
  assert(term.GuardedNullEchoCount() == 1);
  assert(term.RowTextTrimmed(2) == ">echo");
  assert(term.RowTextTrimmed(3).empty());
  assert(term.RowTextTrimmed(4) == ">");

  term.TypeLine("echo ");  // trailing space -> empty output line
  assert(term.RowTextTrimmed(4) == ">echo");
  assert(term.RowTextTrimmed(5).empty());
  assert(term.RowTextTrimmed(6) == ">");

  term.TypeLine("echo  a");  // E3: preserves leading space
  assert(term.RowTextTrimmed(7) == " a");

  term.TypeLine(" echo hi");  // E3: leading space -> command == "" -> ignored
  assert(term.RowTextTrimmed(8) == "> echo hi");
  assert(term.RowTextTrimmed(9) == ">");

  term.TypeLine("");  // 342393c: blank line -> no error
  assert(term.RowTextTrimmed(9) == ">");
  assert(term.RowTextTrimmed(10) == ">");

  term.TypeLine("foo bar");  // c166c93: unknown command shows only command token
  assert(term.RowTextTrimmed(10) == ">foo bar");
  assert(term.RowTextTrimmed(11) == "no such command: foo");
  assert(term.RowTextTrimmed(12) == ">");
  assert(term.PixelMismatchCount() == 0);
  std::cout << "[3] ExecuteLine() all 7 branches verified (E1 bare echo guarded, 0 px mismatch)\n";

  // Test 4: E4 60-col exact wrap + trailing "\n" double-newline boundary
  HostTerminal16b wrap;
  const std::string s59(59, 'A');
  const std::string s60(60, 'B');
  wrap.Print(s59.c_str());
  assert(wrap.Cursor() == (Vector2D<int>{0, 1}));  // ">" (col 0) + 59 'A' = 60 cells -> wrapped!
  HostTerminal16b wrap2;
  wrap2.Print("\n");
  assert(wrap2.Cursor() == (Vector2D<int>{0, 1}));
  wrap2.Print(s60.c_str());
  assert(wrap2.Cursor() == (Vector2D<int>{0, 2}));  // wrote 60th 'B' at col 59, wrapped immediately
  wrap2.Print("\n");
  assert(wrap2.Cursor() == (Vector2D<int>{0, 3}));  // E4: 60 chars + "\n" = 2 rows consumed!
  // Also verify "no such command: " (17) + 43*'x' = 60 chars!
  HostTerminal16b wrap3;
  wrap3.TypeLine(std::string(43, 'x'));
  assert(wrap3.RowTextTrimmed(1).size() == 60u);
  assert(wrap3.RowTextTrimmed(2).empty());   // extra blank row from E4!
  assert(wrap3.RowTextTrimmed(3) == ">");
  std::cout << "[4] E4 60-col wrap + '\\n' double-newline boundary verified (17+43=60 -> +2 rows)\n";

  // Test 5: Max typed chars after ">" is 58 (cursor saturates at col 59)
  HostTerminal16b sat;
  for (int i = 0; i < 65; ++i) {
    sat.InputKey(0, 0, 'Z');
  }
  assert(sat.Cursor().x == 59);
  assert(sat.LinebufIndex() == TermConst::kMaxTypedAfterPrompt);  // 58!
  assert(sat.PixelMismatchCount() == 0);
  std::cout << "[5] Typing saturation after '>' verified: max 58 chars (cursor col 59)\n";

  // Test 6: Scroll1() via Print() at row 14
  HostTerminal16b scr;
  for (int i = 1; i <= 8; ++i) {
    scr.TypeLine("echo L" + std::to_string(i));
  }
  assert(scr.ScrollCount() > 0);
  assert(scr.RowTextTrimmed(14) == ">");
  assert(scr.PixelMismatchCount() == 0);
  std::cout << "[6] Scroll1() via Print() verified: scrolls=" << scr.ScrollCount()
            << ", bottom row='>', 0 px mismatch\n";

  // Test 7: E5 Backspace erases prompt '>' & E6 DrawCursor call count on unknown command
  HostTerminal16b bs;
  assert(bs.RowTextTrimmed(0) == ">");
  bs.InputKey(0, 0x2A, '\b');
  assert(bs.Cursor() == (Vector2D<int>{0, 0}));
  assert(bs.RowTextTrimmed(0).empty());  // E5: prompt '>' erased!
  assert(bs.LinebufIndex() == 0);
  assert(bs.PixelMismatchCount() == 0);

  HostTerminal16b calls;
  for (char c : std::string("unknown")) {
    calls.InputKey(0, 0, c);
  }
  calls.ResetDrawCursorCalls();
  const auto enter_area = calls.InputKey(0, 0x28, '\n');
  assert(enter_area == (Rectangle<int>{{4, 24}, {488, 248}}));  // 121,024 px
  // InputKey(false) + Print("no such command: ")(2) + Print(cmd)(2) + Print("\n")(2) + Print(">")(2) + InputKey(true) = 10
  assert(calls.DrawCursorCalls() == 10);
  std::cout << "[7] E5 (BS erases '>') & E6 (Enter=121,024 px, DrawCursor calls="
            << calls.DrawCursorCalls() << ") verified\n";

  std::cout << "[8] All Chapter 16.2 (osbook_day16b) C++20 checks passed!\n";
  return 0;
}

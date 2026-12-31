// Chapter 16.3: Implementing the clear Command (osbook_day16c)
// Commits: 8f31848 (remove review tags, +0/-8), 240c745 (implement clear command, +6/-0)
// Unique file changed: kernel/terminal.cpp (net +6/-8, raw +6/-8, 195 lines total)
//
// Self-contained C++20 host verification for:
//   1. Exact ToplevelWindow / InnerWriter() / DrawTerminal() pixel partition (121,024 px):
//        - Cleared text grid:        {4, 4} size {480, 240} = 115,200 px (450.0 KiB @ 4B/px)
//        - Black inner padding:      3 px each side         =   4,356 px
//        - Dark bevel border:        0x848484 (x=0 or y=0)  =     735 px
//        - Unpainted bg edge (clip): 0xc6c6c6 (x=487,y=247) =     733 px
//   2. HostTerminal16c matching osbook_day16c (kernel/terminal.cpp) line-for-line:
//        - FillRectangle(*window_->InnerWriter(), {4, 4}, {8*kColumns, 16*kRows}, {0, 0, 0});
//        - cursor_.y = 0;  (relies on InputKey('\n') having reset cursor_.x = 0)
//        - FrameBuffer sync check (0 pixel mismatches across scroll, echo, clear, unknown)
//   3. Pitfalls audit C1-C6:
//        - C1: Direct ExecuteLine("clear") without cursor_.x reset leaves prompt at (old_x, 0)
//        - C2: Extra arguments ("clear foo bar", "clear ") silently ignored; " clear" ignored
//        - C3: Destructive overwrite (0 scrollback retained) & 115,200 vs 121,024 px sync gap
//        - C4: cursor_visible_ desync persists if false before clear (white-on-white blink)
//        - C5: Writer() vs InnerWriter() mix-up destroys 8,160 px title bar & 126 px close btn,
//              leaving 12,384 px dirty (bottom 480x24 = 11,520 px + right 4x216 = 864 px)
//        - C6: O(K) linear strcmp dispatch comparison count (echo=1, clear=2, unknown=2)

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace mikan_ch16_3 {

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

constexpr int Overlap1D(int a0, int a1, int b0, int b1) {
  const int lo = a0 > b0 ? a0 : b0;
  const int hi = a1 < b1 ? a1 : b1;
  return hi > lo ? hi - lo : 0;
}

struct TermGeom {
  static constexpr int kRows = 15;
  static constexpr int kColumns = 60;
  static constexpr int kLineMax = 128;
  static constexpr int kBytesPerPixel = 4;

  static constexpr Vector2D<int> kTopLeftMargin{4, 24};
  static constexpr Vector2D<int> kBottomRightMargin{4, 4};
  static constexpr int kMarginX = kTopLeftMargin.x + kBottomRightMargin.x;  // 8
  static constexpr int kMarginY = kTopLeftMargin.y + kBottomRightMargin.y;  // 28

  static constexpr int kOuterW = kColumns * 8 + 8 + kMarginX;  // 496
  static constexpr int kOuterH = kRows * 16 + 8 + kMarginY;    // 276
  static constexpr int kInnerW = kOuterW - kMarginX;           // 488
  static constexpr int kInnerH = kOuterH - kMarginY;           // 248

  // Clear rectangle in InnerWriter() local coordinates
  static constexpr Vector2D<int> kClearPosInner{4, 4};
  static constexpr Vector2D<int> kClearSize{8 * kColumns, 16 * kRows};  // {480, 240}
  // Equivalent in Writer() outer window coordinates
  static constexpr Vector2D<int> kClearPosOuter = kTopLeftMargin + kClearPosInner;  // {8, 28}

  // Exact pixel partition of InnerSize() (488 x 248 = 121,024 px)
  static constexpr int kInnerPixels = kInnerW * kInnerH;                          // 121,024
  static constexpr int kClearPixels = kClearSize.x * kClearSize.y;                // 115,200
  static constexpr int kBlackPaddingPixels = (kInnerW - 2) * (kInnerH - 2) - kClearPixels;  // 4,356
  static constexpr int kDarkBorderPixels = kInnerW + kInnerH - 1;                 // 735
  static constexpr int kUnpaintedEdgePixels = (kInnerW - 1) + (kInnerH - 1) - 1;  // 733
  static constexpr int kSyncExtraPixels = kInnerPixels - kClearPixels;            // 5,824

  // Byte traffic assuming 32-bit BGRR/RGBR framebuffer
  static constexpr int kClearBytes = kClearPixels * kBytesPerPixel;      // 460,800 B (450.0 KiB)
  static constexpr int kInnerCopyBytes = kInnerPixels * kBytesPerPixel;  // 484,096 B (472.75 KiB)
  static constexpr int kInnerRWTraffic = kInnerCopyBytes * 2;            // 968,192 B (945.5 KiB)

  // Title bar & close button geometry in outer window coordinates
  static constexpr int kTitleX0 = 3, kTitleY0 = 3, kTitleW = kOuterW - 6, kTitleH = 18;  // x=3..492, y=3..20
  static constexpr int kCloseW = 16, kCloseH = 14;
  static constexpr int kCloseX0 = kOuterW - 5 - kCloseW;  // 475 (x=475..490)
  static constexpr int kCloseY0 = 5;                      // y=5..18

  // Pitfall C5: Writer() called with InnerWriter()'s {4, 4}, {480, 240}
  static constexpr int kWrongTitleOverlapPx =
      Overlap1D(4, 4 + 480, kTitleX0, kTitleX0 + kTitleW) *
      Overlap1D(4, 4 + 240, kTitleY0, kTitleY0 + kTitleH);  // 480 * 17 = 8,160
  static constexpr int kWrongCloseOverlapPx =
      Overlap1D(4, 4 + 480, kCloseX0, kCloseX0 + kCloseW) *
      Overlap1D(4, 4 + 240, kCloseY0, kCloseY0 + kCloseH);  // 9 * 14 = 126
  static constexpr int kWrongClearedTextPx =
      Overlap1D(4, 4 + 480, kClearPosOuter.x, kClearPosOuter.x + kClearSize.x) *
      Overlap1D(4, 4 + 240, kClearPosOuter.y, kClearPosOuter.y + kClearSize.y);  // 476 * 216 = 102,816
  static constexpr int kWrongUnclearedTextPx = kClearPixels - kWrongClearedTextPx;  // 12,384 (11,520 bottom + 864 right)

  static constexpr Vector2D<int> CalcCursorPos(int col, int row) {
    return kTopLeftMargin + Vector2D<int>{4 + 8 * col, 4 + 16 * row};
  }
};

// Compile-time invariants
static_assert(TermGeom::kOuterW == 496 && TermGeom::kOuterH == 276);
static_assert(TermGeom::kInnerW == 488 && TermGeom::kInnerH == 248);
static_assert(TermGeom::kClearPosOuter == Vector2D<int>{8, 28});
static_assert(TermGeom::kClearPixels == 115200);
static_assert(TermGeom::kBlackPaddingPixels == 4356);
static_assert(TermGeom::kDarkBorderPixels == 735);
static_assert(TermGeom::kUnpaintedEdgePixels == 733);
static_assert(TermGeom::kClearPixels + TermGeom::kBlackPaddingPixels +
                  TermGeom::kDarkBorderPixels + TermGeom::kUnpaintedEdgePixels ==
              TermGeom::kInnerPixels);
static_assert(TermGeom::kSyncExtraPixels == 5824);
static_assert(TermGeom::kClearBytes == 460800);
static_assert(TermGeom::kInnerCopyBytes == 484096);
static_assert(TermGeom::kInnerRWTraffic == 968192);
static_assert(TermGeom::kWrongTitleOverlapPx == 8160);
static_assert(TermGeom::kWrongCloseOverlapPx == 126);
static_assert(TermGeom::kWrongUnclearedTextPx == 12384);
static_assert(TermGeom::CalcCursorPos(0, 0) == Vector2D<int>{8, 28});
static_assert(TermGeom::CalcCursorPos(1, 0) == Vector2D<int>{16, 28});
static_assert(TermGeom::CalcCursorPos(59, 14) == Vector2D<int>{480, 252});

// =========================================================================
// 1. Minimal FrameBuffer + PixelWriter / InnerAreaWriter abstraction
// =========================================================================
class PixelWriter {
 public:
  virtual ~PixelWriter() = default;
  virtual void Write(Vector2D<int> pos, PixelColor c) = 0;
  virtual int Width() const = 0;
  virtual int Height() const = 0;
};

void FillRectangle(PixelWriter& writer, Vector2D<int> pos,
                   Vector2D<int> size, PixelColor c) {
  for (int dy = 0; dy < size.y; ++dy) {
    for (int dx = 0; dx < size.x; ++dx) {
      writer.Write({pos.x + dx, pos.y + dy}, c);
    }
  }
}

class FrameBuffer : public PixelWriter {
 public:
  FrameBuffer(int w, int h) : w_{w}, h_{h}, pixels_(static_cast<size_t>(w * h)) {}

  void Write(Vector2D<int> pos, PixelColor c) override {
    if (pos.x < 0 || pos.y < 0 || pos.x >= w_ || pos.y >= h_) {
      return;
    }
    pixels_[static_cast<size_t>(pos.y * w_ + pos.x)] = c;
  }

  int Width() const override { return w_; }
  int Height() const override { return h_; }

  PixelColor At(Vector2D<int> pos) const {
    return pixels_[static_cast<size_t>(pos.y * w_ + pos.x)];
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

class InnerAreaWriter : public PixelWriter {
 public:
  explicit InnerAreaWriter(FrameBuffer& outer) : outer_{outer} {}

  void Write(Vector2D<int> pos, PixelColor c) override {
    if (pos.x < 0 || pos.y < 0 || pos.x >= Width() || pos.y >= Height()) {
      return;
    }
    outer_.Write(pos + TermGeom::kTopLeftMargin, c);
  }

  int Width() const override { return TermGeom::kInnerW; }
  int Height() const override { return TermGeom::kInnerH; }

 private:
  FrameBuffer& outer_;
};

void DrawTerminalFrame(PixelWriter& inner_writer) {
  const Vector2D<int> size{inner_writer.Width(), inner_writer.Height()};
  // Match kernel/window.cpp: DrawTextbox(writer, {0, 0}, size, 0x000000, 0xc6c6c6, 0x848484)
  FillRectangle(inner_writer, {1, 1}, {size.x - 2, size.y - 2}, ToColor(0x000000));
  FillRectangle(inner_writer, {0, 0}, {size.x, 1}, ToColor(0x848484));
  FillRectangle(inner_writer, {0, 0}, {1, size.y}, ToColor(0x848484));
  FillRectangle(inner_writer, {0, size.y}, {size.x, 1}, ToColor(0xc6c6c6));  // clipped
  FillRectangle(inner_writer, {size.x, 0}, {1, size.y}, ToColor(0xc6c6c6));  // clipped
}

void DrawTestGlyph(PixelWriter& writer, Vector2D<int> pos, char c, PixelColor color) {
  const uint8_t code = static_cast<uint8_t>(c);
  for (int dy = 0; dy < 16; ++dy) {
    for (int dx = 0; dx < 8; ++dx) {
      const bool on = (dy == 0 && ((code >> dx) & 1u) != 0u) ||
                      (dy >= 2 && dy < 14 && (dx == 1 || dx == 6));
      if (on) {
        writer.Write({pos.x + dx, pos.y + dy}, color);
      }
    }
  }
}

// =========================================================================
// 2. HostTerminal16c matching osbook_day16c (kernel/terminal.cpp)
// =========================================================================
class HostTerminal16c {
 public:
  explicit HostTerminal16c(bool buggy_outer_writer = false)
      : window_{TermGeom::kOuterW, TermGeom::kOuterH},
        screen_{TermGeom::kOuterW, TermGeom::kOuterH},
        inner_writer_{window_},
        buggy_outer_writer_{buggy_outer_writer} {
    // Window background & active title bar + close button
    FillRectangle(window_, {0, 0}, {TermGeom::kOuterW, TermGeom::kOuterH},
                  ToColor(0xc6c6c6));
    FillRectangle(window_, {TermGeom::kTitleX0, TermGeom::kTitleY0},
                  {TermGeom::kTitleW, TermGeom::kTitleH}, ToColor(0x000084));
    FillRectangle(window_, {TermGeom::kCloseX0, TermGeom::kCloseY0},
                  {TermGeom::kCloseW, TermGeom::kCloseH}, ToColor(0xc6c6c6));
    // Terminal inner frame
    DrawTerminalFrame(inner_writer_);
    ClearTextGrid();
    Print(">");
    screen_.CopyAreaFrom(window_, {{0, 0}, {TermGeom::kOuterW, TermGeom::kOuterH}});
  }

  Vector2D<int> CalcCursorPos() const {
    return TermGeom::CalcCursorPos(cursor_.x, cursor_.y);
  }

  void DrawCursor(bool visible) {
    const auto color = visible ? ToColor(0xffffff) : ToColor(0x000000);
    FillRectangle(window_, CalcCursorPos(), {7, 15}, color);
    screen_cursor_drawn_white_ = visible;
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
        TermGeom::kTopLeftMargin + Vector2D<int>{4, 4 + 16},
        {8 * TermGeom::kColumns, 16 * (TermGeom::kRows - 1)},
    };
    window_.Move(TermGeom::kTopLeftMargin + Vector2D<int>{4, 4}, move_src);
    FillRectangle(inner_writer_, {4, 4 + 16 * cursor_.y}, {8 * TermGeom::kColumns, 16},
                  ToColor(0x000000));
    for (int r = 0; r < TermGeom::kRows - 1; ++r) {
      grid_[static_cast<size_t>(r)] = grid_[static_cast<size_t>(r + 1)];
    }
    grid_[static_cast<size_t>(TermGeom::kRows - 1)].fill(' ');
    ++scroll_count_;
  }

  // Exact osbook_day16c ExecuteLine() logic (with optional C5 bug injection)
  int ExecuteLine() {
    char* command = &linebuf_[0];
    char* first_arg = std::strchr(&linebuf_[0], ' ');
    if (first_arg) {
      *first_arg = '\0';
      ++first_arg;
    }

    int strcmp_calls = 1;
    if (std::strcmp(command, "echo") == 0) {
      if (first_arg) {
        Print(first_arg);
      }
      Print("\n");
    } else if ((++strcmp_calls, std::strcmp(command, "clear") == 0)) {
      if (buggy_outer_writer_) {
        // C5: accidentally using window_->Writer() instead of window_->InnerWriter()
        FillRectangle(window_, TermGeom::kClearPosInner, TermGeom::kClearSize,
                      ToColor(0x000000));
      } else {
        FillRectangle(inner_writer_, TermGeom::kClearPosInner, TermGeom::kClearSize,
                      ToColor(0x000000));
      }
      cursor_.y = 0;
      ClearTextGrid();
      ++clear_count_;
    } else if (command[0] != 0) {
      Print("no such command: ");
      Print(command);
      Print("\n");
    }
    return strcmp_calls;
  }

  // Helper to reproduce C1 (calling ExecuteLine directly without InputKey('\n'))
  int ExecuteLineDirectly(const std::string& raw) {
    assert(raw.size() < TermGeom::kLineMax);
    std::memcpy(linebuf_.data(), raw.data(), raw.size());
    linebuf_[raw.size()] = '\0';
    return ExecuteLine();
  }

  void Print(const char* s) {
    DrawCursor(false);

    auto newline = [this]() {
      cursor_.x = 0;
      if (cursor_.y < TermGeom::kRows - 1) {
        ++cursor_.y;
      } else {
        Scroll1();
      }
    };

    while (*s) {
      if (*s == '\n') {
        newline();
      } else {
        DrawTestGlyph(window_, CalcCursorPos(), *s, ToColor(0xffffff));
        grid_[static_cast<size_t>(cursor_.y)][static_cast<size_t>(cursor_.x)] = *s;
        if (cursor_.x == TermGeom::kColumns - 1) {
          newline();
        } else {
          ++cursor_.x;
        }
      }
      ++s;
    }

    DrawCursor(true);
  }

  Rectangle<int> InputKey(char ascii) {
    DrawCursor(false);
    Rectangle<int> draw_area{CalcCursorPos(), {16, 16}};

    if (ascii == '\n') {
      linebuf_[static_cast<size_t>(linebuf_index_)] = '\0';
      linebuf_index_ = 0;
      cursor_.x = 0;
      if (cursor_.y < TermGeom::kRows - 1) {
        ++cursor_.y;
      } else {
        Scroll1();
      }
      last_strcmp_calls_ = ExecuteLine();
      Print(">");
      draw_area.pos = TermGeom::kTopLeftMargin;
      draw_area.size = {TermGeom::kInnerW, TermGeom::kInnerH};
    } else if (ascii == '\b') {
      if (cursor_.x > 0) {
        --cursor_.x;
        FillRectangle(window_, CalcCursorPos(), {8, 16}, ToColor(0x000000));
        grid_[static_cast<size_t>(cursor_.y)][static_cast<size_t>(cursor_.x)] = ' ';
        draw_area.pos = CalcCursorPos();
        if (linebuf_index_ > 0) {
          --linebuf_index_;
        }
      }
    } else if (ascii != 0) {
      if (cursor_.x < TermGeom::kColumns - 1 &&
          linebuf_index_ < TermGeom::kLineMax - 1) {
        linebuf_[static_cast<size_t>(linebuf_index_)] = ascii;
        ++linebuf_index_;
        DrawTestGlyph(window_, CalcCursorPos(), ascii, ToColor(0xffffff));
        grid_[static_cast<size_t>(cursor_.y)][static_cast<size_t>(cursor_.x)] = ascii;
        ++cursor_.x;
      }
    }

    DrawCursor(true);
    screen_.CopyAreaFrom(window_, draw_area);
    return draw_area;
  }

  Rectangle<int> TypeLine(const std::string& line) {
    for (char c : line) {
      InputKey(c);
    }
    return InputKey('\n');
  }

  std::string RowText(int row) const {
    const auto& r = grid_[static_cast<size_t>(row)];
    std::string s(r.begin(), r.end());
    while (!s.empty() && s.back() == ' ') {
      s.pop_back();
    }
    return s;
  }

  int CountNonBlackInRect(Vector2D<int> pos, Vector2D<int> size) const {
    int count = 0;
    for (int dy = 0; dy < size.y; ++dy) {
      for (int dx = 0; dx < size.x; ++dx) {
        if (window_.At({pos.x + dx, pos.y + dy}) != ToColor(0x000000)) {
          ++count;
        }
      }
    }
    return count;
  }

  int CountBlackInRect(Vector2D<int> pos, Vector2D<int> size) const {
    int count = 0;
    for (int dy = 0; dy < size.y; ++dy) {
      for (int dx = 0; dx < size.x; ++dx) {
        if (window_.At({pos.x + dx, pos.y + dy}) == ToColor(0x000000)) {
          ++count;
        }
      }
    }
    return count;
  }

  int CountColorInInner(PixelColor target) const {
    int count = 0;
    for (int y = 0; y < TermGeom::kInnerH; ++y) {
      for (int x = 0; x < TermGeom::kInnerW; ++x) {
        if (window_.At(TermGeom::kTopLeftMargin + Vector2D<int>{x, y}) == target) {
          ++count;
        }
      }
    }
    return count;
  }

  Vector2D<int> Cursor() const { return cursor_; }
  bool CursorVisibleFlag() const { return cursor_visible_; }
  bool CursorDrawnWhite() const { return screen_cursor_drawn_white_; }
  int ScrollCount() const { return scroll_count_; }
  int ClearCount() const { return clear_count_; }
  int LastStrcmpCalls() const { return last_strcmp_calls_; }
  int ScreenDiffPixels() const { return window_.CountDiffPixels(screen_); }
  const FrameBuffer& WindowFB() const { return window_; }

 private:
  void ClearTextGrid() {
    for (auto& r : grid_) {
      r.fill(' ');
    }
  }

  FrameBuffer window_;
  FrameBuffer screen_;
  InnerAreaWriter inner_writer_;
  bool buggy_outer_writer_;
  std::array<std::array<char, TermGeom::kColumns>, TermGeom::kRows> grid_{};
  std::array<char, TermGeom::kLineMax> linebuf_{};
  int linebuf_index_ = 0;
  Vector2D<int> cursor_{0, 0};
  bool cursor_visible_ = false;
  bool screen_cursor_drawn_white_ = false;
  int scroll_count_ = 0;
  int clear_count_ = 0;
  int last_strcmp_calls_ = 0;
};

}  // namespace mikan_ch16_3

int main() {
  using namespace mikan_ch16_3;

  // Test 1: Exact initial pixel partition inside InnerSize() (488 x 248 = 121,024 px)
  {
    HostTerminal16c term;
    assert(term.ScreenDiffPixels() == 0);
    assert(term.CountColorInInner(ToColor(0x848484)) == TermGeom::kDarkBorderPixels);
    assert(term.CountColorInInner(ToColor(0xc6c6c6)) == TermGeom::kUnpaintedEdgePixels);
  }

  // Test 2: Fill screen past row 14 (trigger Scroll1), run clear, verify full wipe & prompt
  {
    HostTerminal16c term;
    for (int i = 1; i <= 10; ++i) {
      term.TypeLine("echo line_" + std::to_string(i));
    }
    assert(term.ScrollCount() > 0);
    assert(term.ScreenDiffPixels() == 0);

    const auto area = term.TypeLine("clear");
    assert(area == (Rectangle<int>{{4, 24}, {488, 248}}));
    assert(term.ClearCount() == 1);
    assert(term.LastStrcmpCalls() == 2);
    assert(term.Cursor() == (Vector2D<int>{1, 0}));
    assert(term.RowText(0) == ">");
    for (int r = 1; r < TermGeom::kRows; ++r) {
      assert(term.RowText(r).empty());
    }
    // Every row 1..14 in the FrameBuffer must be strictly 0x000000
    assert(term.CountNonBlackInRect({8, 28 + 16}, {480, 224}) == 0);
    // Dark bevel border & unpainted edge untouched
    assert(term.CountColorInInner(ToColor(0x848484)) == TermGeom::kDarkBorderPixels);
    assert(term.CountColorInInner(ToColor(0xc6c6c6)) == TermGeom::kUnpaintedEdgePixels);
    assert(term.ScreenDiffPixels() == 0);
    // Also verify echo works cleanly right after clear
    term.TypeLine("echo after_clear");
    assert(term.LastStrcmpCalls() == 1);
    assert(term.RowText(1) == "after_clear");
    assert(term.RowText(2) == ">");
  }

  // Test 3 (C1): Direct ExecuteLine("clear") without InputKey('\n') keeps old cursor_.x
  {
    HostTerminal16c term;
    term.InputKey('a');
    term.InputKey('b');
    term.InputKey('c');
    assert(term.Cursor() == (Vector2D<int>{4, 0}));
    const int calls = term.ExecuteLineDirectly("clear");
    assert(calls == 2);
    assert(term.Cursor() == (Vector2D<int>{4, 0}));  // x NOT reset!
  }

  // Test 4 (C2): Extra args ignored ("clear foo bar", "clear "), leading space ignored (" clear")
  {
    HostTerminal16c term;
    term.TypeLine("echo hello");
    term.TypeLine("clear foo bar");
    assert(term.ClearCount() == 1);
    assert(term.RowText(0) == ">");
    term.TypeLine("clear ");
    assert(term.ClearCount() == 2);
    term.TypeLine("echo stay");
    term.TypeLine(" clear");
    assert(term.ClearCount() == 2);  // ignored (command == "")
    assert(term.RowText(1) == "stay");
  }

  // Test 5 (C4): cursor_visible_ desync persists across clear when flag was false
  {
    HostTerminal16c term;
    assert(term.CursorVisibleFlag() == false);
    assert(term.CursorDrawnWhite() == true);
    term.TypeLine("clear");
    assert(term.CursorVisibleFlag() == false);
    assert(term.CursorDrawnWhite() == true);
    term.BlinkCursor();  // false -> true (white on white!)
    assert(term.CursorVisibleFlag() == true && term.CursorDrawnWhite() == true);
    term.BlinkCursor();  // true -> false
    assert(term.CursorVisibleFlag() == false && term.CursorDrawnWhite() == false);
    // When flag is already true before clear, it remains in sync
    term.BlinkCursor();  // false -> true
    term.TypeLine("clear");
    assert(term.CursorVisibleFlag() == true && term.CursorDrawnWhite() == true);
  }

  // Test 6 (C5): Writer() vs InnerWriter() mix-up reproduces exact overlap counts
  {
    HostTerminal16c buggy(true);
    buggy.TypeLine("clear");
    // Title bar region x=3..492, y=3..20 initially had 0 black pixels; now 8,160 are black!
    assert(buggy.CountBlackInRect({TermGeom::kTitleX0, TermGeom::kTitleY0},
                                  {TermGeom::kTitleW, TermGeom::kTitleH}) ==
           TermGeom::kWrongTitleOverlapPx);
    // Close button x=475..490, y=5..18 initially 0 black pixels; now 126 are black!
    assert(buggy.CountBlackInRect({TermGeom::kCloseX0, TermGeom::kCloseY0},
                                  {TermGeom::kCloseW, TermGeom::kCloseH}) ==
           TermGeom::kWrongCloseOverlapPx);
    // Bottom 24 px of text area (y=244..267) missed by FillRectangle; row 14 still dirty
    HostTerminal16c clean(false);
    clean.TypeLine("echo DIRTY_ROW_CHECK");
    HostTerminal16c buggy2(true);
    buggy2.TypeLine("echo DIRTY_ROW_CHECK");
    // Move dirty text onto row 14 (y=252..267) and verify bottom 24 px strip (y=244..267) stays dirty
    for (int i = 0; i < 6; ++i) {
      buggy2.TypeLine("echo line_" + std::to_string(i));
    }
    buggy2.TypeLine("echo KEEP_ON_ROW14");
    buggy2.TypeLine("clear");
    // After TypeLine("clear") scrolls, ">clear" sits on row 13 (y=236..251): bottom half y=244..251 stays dirty!
    assert(buggy2.CountNonBlackInRect({8, 244}, {480, 24}) > 0);
    // Also verify row 14 (y=252..267) stays dirty when clear executes while cursor is on row 14
    buggy2.Print("\n\n\n\n\n\n\n\n\n\n\n\n\n\nROW14_STILL_DIRTY");
    buggy2.ExecuteLineDirectly("clear");
    assert(buggy2.CountNonBlackInRect({8, 252}, {480, 16}) > 0);
  }

  std::cout << "[PASS] Chapter 16.3 (osbook_day16c) clear command verification\n";
  std::cout << "  Diff: 2 commits (8f31848 -8, 240c745 +6), 1 file (kernel/terminal.cpp), net +6/-8\n";
  std::cout << "  InnerSize partition: 121,024 = 115,200 clear + 4,356 pad + 735 dark + 733 bg_edge\n";
  std::cout << "  Traffic: clear=460,800 B (450.0 KiB), copy=484,096 B (472.75 KiB), R+W=968,192 B\n";
  std::cout << "  C5 Writer() bug: title_destroyed=" << TermGeom::kWrongTitleOverlapPx
            << " px, close_btn=" << TermGeom::kWrongCloseOverlapPx
            << " px, uncleared_text=" << TermGeom::kWrongUnclearedTextPx << " px (11,520 bottom + 864 right)\n";
  return 0;
}

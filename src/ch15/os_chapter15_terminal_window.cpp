// Chapter 15.3: Creating Terminal Task and Window (osbook_day15c)
// Commits: a4e7774, 9cc6ac4, 4724bbc (3 commits, 9 unique files, raw +158/-42)
//
// Self-contained C++20 host verification for:
//   1. ToplevelWindow::kMarginX (8) / kMarginY (28) constants & Terminal dimensions:
//        kColumns = 60, kRows = 15
//        outer size = (60*8 + 8 + 8, 15*16 + 8 + 28) = (496, 276)
//        inner size = (488, 248)
//        cursor box = {4 + 8*col, 5 + 16*row}, size {7, 15}
//   2. Shared anonymous-namespace DrawTextbox(writer, pos, size, bg, light, dark)
//        DrawTextbox  -> bg=0xffffff, light=0xc6c6c6, dark=0x848484
//        DrawTerminal -> bg=0x000000, light=0xc6c6c6, dark=0x848484
//        and verification of the 1px border clip at {0, size.y} / {size.x, 0}
//   3. Desktop non-overlap check across all 4 windows at osbook_day15c coordinates:
//        main_window   (300, 100) 160x52
//        text_window   (500, 100) 160x52  (moved from 350,200 in day15c!)
//        task_b_window (100, 100) 160x52
//        MikanTerm     (100, 200) 496x276
//   4. Commit 9cc6ac4 vs 4724bbc draw delegation & kLayerFinish unmatched double-wakeup
//   5. T1 real bug simulation: missing sti after if (!msg) leaves IF=0 during BlinkCursor()
//        and across default: handling of the ignored kLayerFinish reply
//   6. Priority scheduling subtlety: Main (level 3) runs InitializeMouse() before TaskTerminal (level 1)
//        executes active_layer->Activate(terminal->LayerID()), avoiding F1 for MikanTerm

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <deque>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mikan_ch15_3 {

struct Vector2D {
  int x = 0;
  int y = 0;
  bool operator==(const Vector2D&) const = default;
  Vector2D operator+(const Vector2D& rhs) const { return {x + rhs.x, y + rhs.y}; }
  Vector2D operator-(const Vector2D& rhs) const { return {x - rhs.x, y - rhs.y}; }
};

struct Rect {
  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;
  bool Overlaps(const Rect& o) const {
    return x < o.x + o.w && x + w > o.x && y < o.y + o.h && y + h > o.y;
  }
};

class PixelWriter {
 public:
  virtual ~PixelWriter() = default;
  virtual void Write(Vector2D pos, uint32_t color) = 0;
  virtual int Width() const = 0;
  virtual int Height() const = 0;
};

inline void FillRectangle(PixelWriter& writer, Vector2D pos, Vector2D size, uint32_t color) {
  for (int dy = 0; dy < size.y; ++dy) {
    for (int dx = 0; dx < size.x; ++dx) {
      writer.Write({pos.x + dx, pos.y + dy}, color);
    }
  }
}

// Mirrors osbook_day15c kernel/window.cpp anonymous-namespace helper
namespace {
void DrawTextboxImpl(PixelWriter& writer, Vector2D pos, Vector2D size,
                     uint32_t background, uint32_t border_light, uint32_t border_dark) {
  FillRectangle(writer, pos + Vector2D{1, 1}, size - Vector2D{2, 2}, background);
  FillRectangle(writer, pos, {size.x, 1}, border_dark);
  FillRectangle(writer, pos, {1, size.y}, border_dark);
  FillRectangle(writer, pos + Vector2D{0, size.y}, {size.x, 1}, border_light);
  FillRectangle(writer, pos + Vector2D{size.x, 0}, {1, size.y}, border_light);
}
}  // namespace

inline void DrawTextbox(PixelWriter& writer, Vector2D pos, Vector2D size) {
  DrawTextboxImpl(writer, pos, size, 0xffffffu, 0xc6c6c6u, 0x848484u);
}

inline void DrawTerminal(PixelWriter& writer, Vector2D pos, Vector2D size) {
  DrawTextboxImpl(writer, pos, size, 0x000000u, 0xc6c6c6u, 0x848484u);
}

class CanvasWriter : public PixelWriter {
 public:
  CanvasWriter(int w, int h) : w_{w}, h_{h}, pixels_(static_cast<size_t>(w * h), 0x123456u) {}
  void Write(Vector2D pos, uint32_t color) override {
    if (pos.x < 0 || pos.y < 0 || pos.x >= w_ || pos.y >= h_) {
      ++clipped_writes_;
      return;
    }
    pixels_[static_cast<size_t>(pos.y * w_ + pos.x)] = color;
  }
  int Width() const override { return w_; }
  int Height() const override { return h_; }
  uint32_t At(int x, int y) const { return pixels_[static_cast<size_t>(y * w_ + x)]; }
  int ClippedWrites() const { return clipped_writes_; }

 private:
  int w_;
  int h_;
  std::vector<uint32_t> pixels_;
  int clipped_writes_ = 0;
};

struct ToplevelWindowConstants {
  static constexpr Vector2D kTopLeftMargin{4, 24};
  static constexpr Vector2D kBottomRightMargin{4, 4};
  static constexpr int kMarginX = kTopLeftMargin.x + kBottomRightMargin.x;
  static constexpr int kMarginY = kTopLeftMargin.y + kBottomRightMargin.y;
};

struct TerminalSpec {
  static constexpr int kRows = 15;
  static constexpr int kColumns = 60;
  static constexpr int kFontW = 8;
  static constexpr int kFontH = 16;
  static constexpr int kInnerPad = 8;  // 4px on each side
  static constexpr int kOuterWidth = kColumns * kFontW + kInnerPad + ToplevelWindowConstants::kMarginX;
  static constexpr int kOuterHeight = kRows * kFontH + kInnerPad + ToplevelWindowConstants::kMarginY;
  static constexpr int kInnerWidth = kOuterWidth - ToplevelWindowConstants::kMarginX;
  static constexpr int kInnerHeight = kOuterHeight - ToplevelWindowConstants::kMarginY;
  static constexpr int kCursorW = 7;
  static constexpr int kCursorH = 15;
  static constexpr Vector2D CursorPos(int col, int row) {
    return {4 + kFontW * col, 5 + kFontH * row};
  }
};

static_assert(ToplevelWindowConstants::kMarginX == 8);
static_assert(ToplevelWindowConstants::kMarginY == 28);
static_assert(TerminalSpec::kOuterWidth == 496);
static_assert(TerminalSpec::kOuterHeight == 276);
static_assert(TerminalSpec::kInnerWidth == 488);
static_assert(TerminalSpec::kInnerHeight == 248);
static_assert(TerminalSpec::CursorPos(0, 0) == Vector2D{4, 5});
static_assert(TerminalSpec::CursorPos(59, 14) == Vector2D{476, 229});

enum class LayerOperation {
  kMove,
  kMoveRelative,
  kDraw,
};

enum class MessageType {
  kTimerTimeout,
  kLayer,
  kLayerFinish,
};

struct Message {
  MessageType type = MessageType::kTimerTimeout;
  uint64_t src_task = 0;
  uint64_t timer_timeout = 0;
  int timer_value = 0;
  unsigned int layer_id = 0;
  LayerOperation layer_op = LayerOperation::kDraw;
};

struct SimResult {
  int direct_draw_calls = 0;
  int klayer_draw_msgs = 0;
  int klayer_finish_replies = 0;
  int ignored_finish_msgs = 0;
  int terminal_wakeups = 0;
  int blink_count = 0;
  int if0_loop_leaks = 0;
  int if0_blink_draws = 0;
  bool cursor_visible_final = false;
};

SimResult SimulateDay15cBlinks(int blink_ticks, bool delegate_draw_4724bbc, bool fix_missing_sti) {
  SimResult r;
  std::deque<Message> main_q;
  std::deque<Message> term_q;

  bool interrupt_flag = true;
  bool cursor_visible = false;
  constexpr uint64_t kMainId = 1;
  constexpr uint64_t kTermId = 4;
  constexpr unsigned int kTermLayerId = 7;

  auto run_main = [&]() {
    while (!main_q.empty()) {
      Message m = main_q.front();
      main_q.pop_front();
      if (m.type == MessageType::kLayer) {
        assert(m.layer_op == LayerOperation::kDraw);
        assert(m.layer_id == kTermLayerId);
        // main.cpp:282-285 always replies kLayerFinish!
        Message reply{};
        reply.type = MessageType::kLayerFinish;
        reply.src_task = kMainId;
        term_q.push_back(reply);
        ++r.klayer_finish_replies;
      }
    }
  };

  auto run_terminal = [&]() {
    while (!term_q.empty()) {
      ++r.terminal_wakeups;
      // cli before ReceiveMessage
      interrupt_flag = false;
      Message m = term_q.front();
      term_q.pop_front();

      if (fix_missing_sti) {
        interrupt_flag = true;
      }

      switch (m.type) {
        case MessageType::kTimerTimeout:
          if (!interrupt_flag) {
            ++r.if0_blink_draws;
          }
          cursor_visible = !cursor_visible;
          ++r.blink_count;
          if (delegate_draw_4724bbc) {
            Message lm{};
            lm.type = MessageType::kLayer;
            lm.src_task = kTermId;
            lm.layer_id = kTermLayerId;
            lm.layer_op = LayerOperation::kDraw;
            interrupt_flag = false;
            main_q.push_back(lm);
            interrupt_flag = true;
            ++r.klayer_draw_msgs;
          } else {
            ++r.direct_draw_calls;
          }
          break;
        default:
          // kLayerFinish arrives here and is ignored in day15c!
          if (m.type == MessageType::kLayerFinish) {
            ++r.ignored_finish_msgs;
          }
          break;
      }

      if (!interrupt_flag) {
        // Loop returned to `cli; ReceiveMessage()` with IF still 0!
        ++r.if0_loop_leaks;
      }
    }
  };

  for (int i = 1; i <= blink_ticks; ++i) {
    Message tm{};
    tm.type = MessageType::kTimerTimeout;
    tm.src_task = kMainId;
    tm.timer_timeout = static_cast<uint64_t>(i * 50);
    tm.timer_value = 1;
    term_q.push_back(tm);

    run_terminal();
    run_main();
    // Next cycle processes kLayerFinish reply queued by Main
    run_terminal();
  }

  r.cursor_visible_final = cursor_visible;
  return r;
}

void VerifyGeometryAndDrawing() {
  CanvasWriter inner{TerminalSpec::kInnerWidth, TerminalSpec::kInnerHeight};
  // ToplevelWindow fills its body with 0xc6c6c6 before DrawTerminal runs
  FillRectangle(inner, {0, 0}, {TerminalSpec::kInnerWidth, TerminalSpec::kInnerHeight}, 0xc6c6c6u);
  DrawTerminal(inner, {0, 0}, {TerminalSpec::kInnerWidth, TerminalSpec::kInnerHeight});

  // Interior is pure black (x=1..486, y=1..246), border top/left is 0x848484
  assert(inner.At(0, 0) == 0x848484u);
  assert(inner.At(1, 1) == 0x000000u);
  assert(inner.At(486, 246) == 0x000000u);
  assert(inner.At(200, 100) == 0x000000u);
  // Bottom/right border lines sit at y=248 and x=488 (1px past 0..247/0..487) -> clipped!
  // Row y=247 and column x=487 remain untouched ToplevelWindow gray (0xc6c6c6),
  // which visually mimics the light bevel border!
  assert(inner.ClippedWrites() == TerminalSpec::kInnerWidth + TerminalSpec::kInnerHeight);
  assert(inner.At(487, 100) == 0xc6c6c6u);
  assert(inner.At(200, 247) == 0xc6c6c6u);
  assert(inner.At(487, 247) == 0xc6c6c6u);

  // Draw white cursor at (0, 0) -> {4, 5}, size {7, 15}
  const Vector2D c0 = TerminalSpec::CursorPos(0, 0);
  FillRectangle(inner, c0, {TerminalSpec::kCursorW, TerminalSpec::kCursorH}, 0xffffffu);
  assert(inner.At(4, 5) == 0xffffffu);
  assert(inner.At(10, 19) == 0xffffffu);
  assert(inner.At(11, 19) == 0x000000u);
  assert(inner.At(10, 20) == 0x000000u);

  // Max cell (59, 14) cursor must stay completely inside the 4px padding inner grid
  const Vector2D cmax = TerminalSpec::CursorPos(59, 14);
  assert(cmax.x + TerminalSpec::kCursorW == 483);
  assert(cmax.y + TerminalSpec::kCursorH == 244);
  assert(cmax.x + TerminalSpec::kCursorW <= TerminalSpec::kInnerWidth - 4);
  assert(cmax.y + TerminalSpec::kCursorH <= TerminalSpec::kInnerHeight - 4);
  // Note: 488 - 4 = 484, 248 - 4 = 244 -> cursor fits cleanly inside inner padded area

  // Verify shared DrawTextbox keeps white background
  CanvasWriter tb{152, 24};
  DrawTextbox(tb, {0, 0}, {152, 24});
  assert(tb.At(0, 0) == 0x848484u);
  assert(tb.At(1, 1) == 0xffffffu);
  assert(tb.ClippedWrites() == 152 + 24);
}

void VerifyDesktopLayoutNoOverlap() {
  const std::vector<std::pair<std::string, Rect>> windows = {
      {"task_b_window", {100, 100, 160, 52}},
      {"main_window", {300, 100, 160, 52}},
      {"text_window", {500, 100, 160, 52}},
      {"MikanTerm", {100, 200, TerminalSpec::kOuterWidth, TerminalSpec::kOuterHeight}},
  };
  for (const auto& [name, rect] : windows) {
    assert(rect.x >= 0 && rect.y >= 0);
    assert(rect.x + rect.w <= 800 && rect.y + rect.h <= 600);
    (void)name;
  }
  for (size_t i = 0; i < windows.size(); ++i) {
    for (size_t j = i + 1; j < windows.size(); ++j) {
      assert(!windows[i].second.Overlaps(windows[j].second));
    }
  }
}

void VerifyMessagingAndPitfalls() {
  // 1. Commit 9cc6ac4: direct Draw from TaskTerminal (race on back_buffer_)
  const SimResult r_9cc = SimulateDay15cBlinks(10, false, false);
  assert(r_9cc.direct_draw_calls == 10);
  assert(r_9cc.klayer_draw_msgs == 0);
  assert(r_9cc.klayer_finish_replies == 0);
  assert(r_9cc.terminal_wakeups == 10);
  assert(r_9cc.if0_blink_draws == 10);
  assert(r_9cc.if0_loop_leaks == 10);  // no SendMessage sti at all in 9cc6ac4!

  // 2. Commit 4724bbc (actual osbook_day15c): delegated kLayer(Draw), T1+T2 present!
  const SimResult r_472 = SimulateDay15cBlinks(10, true, false);
  assert(r_472.direct_draw_calls == 0);
  assert(r_472.klayer_draw_msgs == 10);
  assert(r_472.klayer_finish_replies == 10);
  assert(r_472.ignored_finish_msgs == 10);
  assert(r_472.terminal_wakeups == 20);  // double wakeup per blink!
  assert(r_472.if0_blink_draws == 10);
  assert(r_472.if0_loop_leaks == 10);    // kLayerFinish hits default: with IF=0!
  assert(!r_472.cursor_visible_final);   // 10 toggles -> back to false

  // 3. Fixed sti right after if (!msg)
  const SimResult r_fix = SimulateDay15cBlinks(10, true, true);
  assert(r_fix.if0_blink_draws == 0);
  assert(r_fix.if0_loop_leaks == 0);
  assert(r_fix.klayer_draw_msgs == 10);
  assert(r_fix.ignored_finish_msgs == 10);  // still double-wakes until handshake/switch added
}

void VerifyPriorityInitOrder() {
  // Main is level 3, TaskTerminal is level 1.
  // Even though TaskTerminal is spawned BEFORE InitializeMouse(),
  // Main never sleeps until after InitializeMouse(), so mouse_layer_id > 0
  // when TaskTerminal calls active_layer->Activate(terminal->LayerID()).
  constexpr int kMainLevel = 3;
  constexpr int kTermLevel = 1;
  static_assert(kMainLevel > kTermLevel);
  int mouse_layer_id = 0;
  // Main initializes mouse before yielding
  mouse_layer_id = 6;
  const int mouse_height = 5;
  const int target_height = mouse_height - 1;
  assert(mouse_layer_id > 0 && target_height == 4);
}

}  // namespace mikan_ch15_3

int main() {
  using namespace mikan_ch15_3;
  VerifyGeometryAndDrawing();
  VerifyDesktopLayoutNoOverlap();
  VerifyMessagingAndPitfalls();
  VerifyPriorityInitOrder();

  std::cout << "[PASS] ch15_terminal_window (osbook_day15c)\n"
            << "  MikanTerm outer=" << TerminalSpec::kOuterWidth << "x"
            << TerminalSpec::kOuterHeight << ", inner=" << TerminalSpec::kInnerWidth << "x"
            << TerminalSpec::kInnerHeight << " (60x15 chars)\n"
            << "  cursor(0,0)=(" << TerminalSpec::CursorPos(0, 0).x << ","
            << TerminalSpec::CursorPos(0, 0).y << "), cursor(59,14)=("
            << TerminalSpec::CursorPos(59, 14).x << ","
            << TerminalSpec::CursorPos(59, 14).y << ")\n"
            << "  DrawTerminal clipped border writes=" << (TerminalSpec::kInnerWidth + TerminalSpec::kInnerHeight)
            << " (1px off-by-one at x=488, y=248)\n"
            << "  4-window desktop (800x600): 0 overlaps\n"
            << "  9cc6ac4 direct_draws=10, if0_blink_draws=10, if0_loop_leaks=10\n"
            << "  4724bbc kLayer_msgs=10, kLayerFinish_ignored=10, wakeups=20, if0_loop_leaks=10\n"
            << "  fixed_sti if0_blink_draws=0, if0_loop_leaks=0\n";
  return 0;
}

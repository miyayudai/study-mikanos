/**
 * @file os_chapter12_cursor.cpp
 * @brief Chapter 12.6 (osbook_day12f): Blinking Text Cursor with Timer verification.
 *
 * Host-side C++20 verification mirror of the upstream diff:
 *   uchan-nos/mikanos  osbook_day12e -> osbook_day12f
 *     - cb8a4b2: remove review tags (-12 lines across 3 files)
 *     - 7c1d20c: draw blinking cursor in textbox (main.cpp +32/-1)
 *     - d4cc19f: protect timer manager using cli/sti (main.cpp +4/-0)
 *
 * Verifies:
 *   1. Exact diff accounting (3 files, +36/-13, functional +28/-1).
 *   2. Timer constants (kTimerFreq=100, kTextboxCursorTimer=1, kTimer05Sec=50).
 *   3. Zero-drift re-registration (msg.arg.timer.timeout + kTimer05Sec) vs naive drift.
 *   4. DrawTextCursor geometry ({8+8*idx, 24+5}, {7, 15}) vs WriteAscii ({8+8*idx, 24+6}, {8, 16}).
 *   5. max_chars = (160 - 16)/8 - 1 = 17 boundary & overflow border-corruption fault injection.
 *   6. InputTextWindow cursor erase/redraw sequencing & ghosting fault injection.
 *   7. Non-XOR visibility desync safety when typing occurs while cursor_visible == false.
 *   8. cli/sti critical section race-condition model for TimerManager::AddTimer.
 */

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <queue>
#include <string>
#include <string_view>
#include <vector>

namespace mikan::ch12_6 {

// ---------------------------------------------------------------------------
// 1. Upstream Diff Catalog (osbook_day12e -> osbook_day12f)
// ---------------------------------------------------------------------------
struct FileDelta {
  std::string_view path;
  int added;
  int deleted;
  int tag_added;
  int tag_deleted;
};

constexpr std::array<FileDelta, 3> kDay12fFileDeltas{{
    {"kernel/graphics.hpp", 0, 2, 0, 2},
    {"kernel/main.cpp", 36, 9, 8, 8},
    {"kernel/window.cpp", 0, 2, 0, 2},
}};

constexpr int SumAdded() {
  int s = 0;
  for (const auto& d : kDay12fFileDeltas) s += d.added;
  return s;
}
constexpr int SumDeleted() {
  int s = 0;
  for (const auto& d : kDay12fFileDeltas) s += d.deleted;
  return s;
}
constexpr int SumTagAdded() {
  int s = 0;
  for (const auto& d : kDay12fFileDeltas) s += d.tag_added;
  return s;
}
constexpr int SumTagDeleted() {
  int s = 0;
  for (const auto& d : kDay12fFileDeltas) s += d.tag_deleted;
  return s;
}

static_assert(kDay12fFileDeltas.size() == 3);
static_assert(SumAdded() == 36);
static_assert(SumDeleted() == 13);
static_assert(SumAdded() - SumDeleted() == 23);
static_assert(SumTagAdded() == 8);
static_assert(SumTagDeleted() == 12);
static_assert(SumAdded() - SumTagAdded() == 28);
static_assert(SumDeleted() - SumTagDeleted() == 1);
static_assert((SumAdded() - SumTagAdded()) - (SumDeleted() - SumTagDeleted()) == 27);

// ---------------------------------------------------------------------------
// 2. Graphics Primitives & Geometry Constants
// ---------------------------------------------------------------------------
struct PixelColor {
  uint8_t r;
  uint8_t g;
  uint8_t b;
  constexpr bool operator==(const PixelColor& rhs) const = default;
};

constexpr PixelColor ToColor(uint32_t c) {
  return {
      static_cast<uint8_t>((c >> 16) & 0xffu),
      static_cast<uint8_t>((c >> 8) & 0xffu),
      static_cast<uint8_t>(c & 0xffu),
  };
}

static_assert(ToColor(0x000000u) == PixelColor{0, 0, 0});
static_assert(ToColor(0xffffffu) == PixelColor{255, 255, 255});
static_assert(ToColor(0x848484u) == PixelColor{132, 132, 132});
static_assert(ToColor(0xc6c6c6u) == PixelColor{198, 198, 198});

constexpr int kWinW = 160;
constexpr int kWinH = 52;
constexpr int kTextboxX = 4;
constexpr int kTextboxY = 24;
constexpr int kTextboxW = kWinW - 8;       // 152
constexpr int kTextboxH = kWinH - 24 - 4;  // 24
constexpr int kInnerX0 = kTextboxX + 1;    // 5
constexpr int kInnerX1 = kTextboxX + kTextboxW - 2;  // 154 (inclusive)
constexpr int kInnerY0 = kTextboxY + 1;    // 25
constexpr int kInnerY1 = kTextboxY + kTextboxH - 2;  // 46 (inclusive)
constexpr int kRightGapX = kTextboxX + kTextboxW - 1;  // 155
constexpr int kRightBevelX = kTextboxX + kTextboxW;    // 156

constexpr int kTextOriginX = 8;
constexpr int kCursorOriginY = 24 + 5;  // 29
constexpr int kGlyphOriginY = 24 + 6;   // 30
constexpr int kCursorW = 7;
constexpr int kCursorH = 15;
constexpr int kGlyphW = 8;
constexpr int kGlyphH = 16;

constexpr int kMaxCharsDay12e = (kWinW - 16) / 8;      // 18
constexpr int kMaxCharsDay12f = (kWinW - 16) / 8 - 1;  // 17

constexpr int CursorLeftX(int idx) { return kTextOriginX + kGlyphW * idx; }
constexpr int CursorRightX(int idx) { return CursorLeftX(idx) + kCursorW - 1; }
constexpr int CursorBottomY() { return kCursorOriginY + kCursorH - 1; }
constexpr int GlyphBottomY() { return kGlyphOriginY + kGlyphH - 1; }

static_assert(kTextboxW == 152 && kTextboxH == 24);
static_assert(kInnerX0 == 5 && kInnerX1 == 154);
static_assert(kInnerY0 == 25 && kInnerY1 == 46);
static_assert(kMaxCharsDay12e == 18);
static_assert(kMaxCharsDay12f == 17);
static_assert(CursorLeftX(0) == 8 && CursorRightX(0) == 14);
static_assert(CursorLeftX(17) == 144 && CursorRightX(17) == 150);
static_assert(CursorRightX(17) <= kInnerX1);            // fits cleanly inside white area
static_assert(kInnerX1 - CursorRightX(17) == 4);        // 4px right white padding at slot 17
static_assert(CursorLeftX(18) == 152 && CursorRightX(18) == 158);
static_assert(CursorRightX(18) > kRightBevelX);         // overflows bevel & window border!
static_assert(kCursorOriginY == 29 && CursorBottomY() == 43);
static_assert(kGlyphOriginY == 30 && GlyphBottomY() == 45);
static_assert(kCursorOriginY - kInnerY0 == 4);          // 4px top margin
static_assert(kInnerY1 - CursorBottomY() == 3);         // 3px bottom margin
static_assert(kCursorOriginY < kGlyphOriginY);          // 1px overhang at y=29!

// ---------------------------------------------------------------------------
// 3. Timer Constants & Zero-Drift Arithmetic
// ---------------------------------------------------------------------------
constexpr int kTimerFreq = 100;  // 100 Hz (10 ms / tick)
constexpr int kTextboxCursorTimer = 1;
constexpr int kTimer05Sec = static_cast<int>(kTimerFreq * 0.5);

static_assert(kTimerFreq == 100);
static_assert(kTextboxCursorTimer == 1);
static_assert(kTimer05Sec == 50);
static_assert(kTimer05Sec * 10 == 500);       // 500 ms half-period
static_assert(2 * kTimer05Sec * 10 == 1000);  // 1.0 Hz full blink cycle

// ---------------------------------------------------------------------------
// 4. Mirror of Window + DrawTextCursor + InputTextWindow (osbook_day12f)
// ---------------------------------------------------------------------------
class MikanDay12fTextWindowMirror {
 public:
  MikanDay12fTextWindowMirror() {
    pixels_.fill(ToColor(0xc6c6c6u));
    DrawWindowBase();
    DrawTextbox(kTextboxX, kTextboxY, kTextboxW, kTextboxH);
  }

  void FillRectangle(int px, int py, int w, int h, PixelColor color) {
    for (int dy = 0; dy < h; ++dy) {
      const int y = py + dy;
      if (y < 0 || y >= kWinH) continue;
      for (int dx = 0; dx < w; ++dx) {
        const int x = px + dx;
        if (x < 0 || x >= kWinW) continue;
        pixels_[static_cast<size_t>(y * kWinW + x)] = color;
      }
    }
  }

  PixelColor At(int x, int y) const {
    assert(x >= 0 && x < kWinW && y >= 0 && y < kWinH);
    return pixels_[static_cast<size_t>(y * kWinW + x)];
  }

  void DrawTextCursor(bool visible) {
    const PixelColor color = visible ? ToColor(0u) : ToColor(0xffffffu);
    FillRectangle(CursorLeftX(text_window_index_), kCursorOriginY, kCursorW, kCursorH, color);
  }

  void DrawGlyphStub(int idx, char /*c*/) {
    // Deterministic dark glyph pattern inside [8+8*idx..15+8*idx] x [30..45]
    // Leaves (0,0) white? No, draw a crisp 6x10 ink box centered inside 8x16 cell.
    FillRectangle(kTextOriginX + kGlyphW * idx + 1, kGlyphOriginY + 3, 6, 10, ToColor(0u));
  }

  bool InputTextWindow(char c, bool omit_cursor_erase_bug = false, int max_chars_override = -1) {
    if (c == 0) {
      return false;
    }
    const int max_chars = (max_chars_override > 0) ? max_chars_override : kMaxCharsDay12f;
    if (c == '\b' && text_window_index_ > 0) {
      if (!omit_cursor_erase_bug) DrawTextCursor(false);
      --text_window_index_;
      FillRectangle(kTextOriginX + kGlyphW * text_window_index_, kGlyphOriginY,
                    kGlyphW, kGlyphH, ToColor(0xffffffu));
      if (!text_.empty()) text_.pop_back();
      DrawTextCursor(true);
    } else if (c >= ' ' && text_window_index_ < max_chars) {
      if (!omit_cursor_erase_bug) DrawTextCursor(false);
      DrawGlyphStub(text_window_index_, c);
      text_.push_back(c);
      ++text_window_index_;
      DrawTextCursor(true);
    }
    ++draw_calls_;
    return true;
  }

  bool IsCursorRectAllColor(int idx, PixelColor color) const {
    const int x0 = CursorLeftX(idx);
    for (int y = kCursorOriginY; y < kCursorOriginY + kCursorH; ++y) {
      for (int x = x0; x < x0 + kCursorW; ++x) {
        if (At(x, y) != color) return false;
      }
    }
    return true;
  }

  bool IsSlotCleanWhite(int idx) const {
    const int x0 = kTextOriginX + kGlyphW * idx;
    for (int y = kCursorOriginY; y <= GlyphBottomY(); ++y) {
      for (int x = x0; x < x0 + kGlyphW; ++x) {
        if (At(x, y) != ToColor(0xffffffu)) return false;
      }
    }
    return true;
  }

  int Index() const { return text_window_index_; }
  int DrawCalls() const { return draw_calls_; }
  const std::string& Text() const { return text_; }

 private:
  void DrawWindowBase() {
    FillRectangle(0, 0, kWinW, kWinH, ToColor(0xc6c6c6u));
    FillRectangle(1, 1, kWinW - 2, 1, ToColor(0xffffffu));
    FillRectangle(1, 1, 1, kWinH - 2, ToColor(0xffffffu));
    FillRectangle(0, 0, kWinW, 1, ToColor(0x000000u));
    FillRectangle(0, 0, 1, kWinH, ToColor(0x000000u));
    FillRectangle(0, kWinH - 1, kWinW, 1, ToColor(0x000000u));
    FillRectangle(kWinW - 1, 0, 1, kWinH, ToColor(0x000000u));
    FillRectangle(2, 2, kWinW - 4, 20, ToColor(0x000084u));
  }

  void DrawTextbox(int x, int y, int w, int h) {
    FillRectangle(x + 1, y + 1, w - 2, h - 2, ToColor(0xffffffu));
    FillRectangle(x, y, w, 1, ToColor(0x848484u));
    FillRectangle(x, y, 1, h, ToColor(0x848484u));
    FillRectangle(x, y + h, w, 1, ToColor(0xc6c6c6u));
    FillRectangle(x + w, y, 1, h, ToColor(0xc6c6c6u));
  }

  std::array<PixelColor, kWinW * kWinH> pixels_{};
  int text_window_index_{0};
  int draw_calls_{0};
  std::string text_{};
};

// ---------------------------------------------------------------------------
// 5. TimerManager + cli/sti Critical Section Mirror (commit d4cc19f)
// ---------------------------------------------------------------------------
struct Timer {
  unsigned long timeout;
  int value;
};

constexpr bool operator<(const Timer& lhs, const Timer& rhs) {
  return lhs.timeout > rhs.timeout;  // Min-Heap ordering
}

struct TimerMessage {
  unsigned long timeout;
  int value;
};

class ProtectedTimerManagerSim {
 public:
  explicit ProtectedTimerManagerSim(bool use_cli_sti) : use_cli_sti_(use_cli_sti) {
    timers_.push(Timer{std::numeric_limits<unsigned long>::max(), -1});
  }

  void AddTimer(const Timer& t, bool inject_irq_mid_push = false) {
    if (use_cli_sti_) {
      if_enabled_ = false;  // __asm__("cli")
    }
    in_add_timer_ = true;
    if (inject_irq_mid_push) {
      // Simulate LAPIC timer interrupt firing mid-AddTimer()
      OnInterrupt();
    }
    timers_.push(t);
    in_add_timer_ = false;
    if (use_cli_sti_) {
      if_enabled_ = true;  // __asm__("sti")
      if (pending_irq_) {
        pending_irq_ = false;
        OnInterrupt();
      }
    }
  }

  void OnInterrupt() {
    if (!if_enabled_) {
      pending_irq_ = true;
      return;
    }
    if (in_add_timer_) {
      race_detected_ = true;
      return;  // Abort tick to avoid reading torn heap state
    }
    ++tick_;
    while (true) {
      const auto& t = timers_.top();
      if (t.timeout > tick_) break;
      msg_queue_.push_back(TimerMessage{t.timeout, t.value});
      timers_.pop();
    }
  }

  bool PopMessage(TimerMessage& out) {
    if (msg_queue_.empty()) return false;
    out = msg_queue_.front();
    msg_queue_.erase(msg_queue_.begin());
    return true;
  }

  unsigned long CurrentTick() const { return tick_; }
  bool RaceDetected() const { return race_detected_; }

 private:
  bool use_cli_sti_;
  bool if_enabled_{true};
  bool in_add_timer_{false};
  bool pending_irq_{false};
  bool race_detected_{false};
  unsigned long tick_{0};
  std::priority_queue<Timer> timers_{};
  std::vector<TimerMessage> msg_queue_{};
};

// ---------------------------------------------------------------------------
// 6. Test Cases
// ---------------------------------------------------------------------------
void TestGeometryAndBounds() {
  MikanDay12fTextWindowMirror tw;

  // Initial cursor draw ON & OFF
  tw.DrawTextCursor(true);
  assert(tw.IsCursorRectAllColor(0, ToColor(0u)));
  assert(tw.At(8, 29) == ToColor(0u));  // top overhang pixel y=29 is black
  assert(tw.At(8, 44) == ToColor(0xffffffu));

  tw.DrawTextCursor(false);
  assert(tw.IsSlotCleanWhite(0));

  // Null char returns early without Draw()
  assert(!tw.InputTextWindow(0));
  assert(tw.DrawCalls() == 0);

  // BackSpace at index 0 is safe no-op
  assert(tw.InputTextWindow('\b'));
  assert(tw.Index() == 0);
  assert(tw.DrawCalls() == 1);

  // Control characters < ' ' ignored
  assert(tw.InputTextWindow('\n'));
  assert(tw.InputTextWindow('\t'));
  assert(tw.InputTextWindow(0x1f));
  assert(tw.Index() == 0);
  assert(tw.Text().empty());

  // Type 18 chars -> saturated at 17; cursor sits cleanly in slot 17
  const std::string input = "0123456789ABCDEFGH";
  for (char ch : input) {
    tw.InputTextWindow(ch);
  }
  assert(tw.Index() == 17);
  assert(tw.Text() == "0123456789ABCDEFG");
  assert(tw.IsCursorRectAllColor(17, ToColor(0u)));

  // Verify 4px right white padding (x=151..154), gap (x=155), bevel (x=156), frame (x=159)
  for (int x = 151; x <= 154; ++x) {
    assert(tw.At(x, 35) == ToColor(0xffffffu));
  }
  assert(tw.At(kRightGapX, 35) == ToColor(0xc6c6c6u));
  assert(tw.At(kRightBevelX, 35) == ToColor(0xc6c6c6u));
  assert(tw.At(kWinW - 1, 35) == ToColor(0x000000u));

  // BackSpace erases index 16 cleanly (including y=29 overhang at old index 17!)
  tw.InputTextWindow('\b');
  assert(tw.Index() == 16);
  assert(tw.Text() == "0123456789ABCDEF");
  assert(tw.IsCursorRectAllColor(16, ToColor(0u)));
  assert(tw.IsSlotCleanWhite(17));
}

void TestFaultInjections() {
  // Fault 1: Omitting "- 1" from max_chars overflows the textbox border!
  {
    MikanDay12fTextWindowMirror buggy;
    for (int i = 0; i < 18; ++i) {
      buggy.InputTextWindow(static_cast<char>('A' + i), /*omit_cursor_erase_bug=*/false,
                            /*max_chars_override=*/18);
    }
    assert(buggy.Index() == 18);
    // Right white padding (152..154), gray gap (155), bevel (156), gray frame (157..158) corrupted!
    assert(buggy.At(152, 35) == ToColor(0u));
    assert(buggy.At(kRightGapX, 35) == ToColor(0u));
    assert(buggy.At(kRightBevelX, 35) == ToColor(0u));
    assert(buggy.At(158, 35) == ToColor(0u));
    // Outer black window edge x=159 remains black (cursor ends at x=158)
    assert(buggy.At(159, 35) == ToColor(0u));
  }

  // Fault 2: Omitting DrawTextCursor(false) leaves y=29 cursor ghost pixels after BackSpace!
  {
    MikanDay12fTextWindowMirror buggy;
    buggy.InputTextWindow('A', /*omit_cursor_erase_bug=*/true);
    buggy.InputTextWindow('B', /*omit_cursor_erase_bug=*/true);
    buggy.InputTextWindow('\b', /*omit_cursor_erase_bug=*/true);
    assert(buggy.Index() == 1);
    // Old cursor at slot 2 left ghost pixel at (8+8*2, 29) = (24, 29)!
    assert(buggy.At(CursorLeftX(2), kCursorOriginY) == ToColor(0u));
  }
}

void TestZeroDriftAndCliStiProtection() {
  // 1. Zero-drift vs naive drift over 60 blink cycles (30.00 s) with jitter
  unsigned long zero_drift_timeout = 50;
  unsigned long naive_timeout = 50;
  for (int cycle = 0; cycle < 60; ++cycle) {
    const unsigned long jitter = static_cast<unsigned long>((cycle % 3) + 1);  // 1..3 tick dispatch delay
    const unsigned long handled_zero_tick = zero_drift_timeout + jitter;
    const unsigned long handled_naive_tick = naive_timeout + jitter;
    (void)handled_zero_tick;
    zero_drift_timeout += kTimer05Sec;             // day12f: msg.arg.timer.timeout + kTimer05Sec
    naive_timeout = handled_naive_tick + kTimer05Sec;  // naive: CurrentTick() + kTimer05Sec
  }
  assert(zero_drift_timeout == 50 + 60 * 50);  // exact 3050 ticks
  assert(naive_timeout == 50 + 60 * 50 + 120); // +120 ticks (+1.20 s) drift!

  // 2. Unprotected AddTimer hits race condition when IRQ fires mid-push
  {
    ProtectedTimerManagerSim unprotected(/*use_cli_sti=*/false);
    unprotected.AddTimer(Timer{kTimer05Sec, kTextboxCursorTimer}, /*inject_irq_mid_push=*/true);
    assert(unprotected.RaceDetected());
  }

  // 3. cli/sti protected AddTimer (commit d4cc19f) defers IRQ safely
  {
    ProtectedTimerManagerSim protected_tm(/*use_cli_sti=*/true);
    protected_tm.AddTimer(Timer{kTimer05Sec, kTextboxCursorTimer}, /*inject_irq_mid_push=*/true);
    assert(!protected_tm.RaceDetected());
    assert(protected_tm.CurrentTick() == 1);  // deferred IRQ executed cleanly right after sti

    // Run 6 half-second cycles and confirm exact toggles at t=50,100,150,200,250,300
    bool visible = false;
    MikanDay12fTextWindowMirror tw;
    std::vector<std::pair<unsigned long, bool>> toggles;
    for (int t = 2; t <= 300; ++t) {
      protected_tm.OnInterrupt();
      TimerMessage msg{};
      while (protected_tm.PopMessage(msg)) {
        if (msg.value == kTextboxCursorTimer) {
          protected_tm.AddTimer(Timer{msg.timeout + kTimer05Sec, kTextboxCursorTimer});
          visible = !visible;
          tw.DrawTextCursor(visible);
          toggles.emplace_back(msg.timeout, visible);
        }
      }
    }
    assert(toggles.size() == 6);
    assert(toggles[0].first == 50 && toggles[0].second == true);
    assert(toggles[1].first == 100 && toggles[1].second == false);
    assert(toggles[5].first == 300 && toggles[5].second == false);

    // Non-XOR desync check: cursor_visible == false, user types 'X', cursor drawn ON;
    // next timer toggle turns visible false -> true and keeps cursor solidly ON (no ghost XOR!).
    tw.InputTextWindow('X');
    assert(tw.IsCursorRectAllColor(1, ToColor(0u)));
    for (int t = 301; t <= 350; ++t) protected_tm.OnInterrupt();
    TimerMessage msg{};
    assert(protected_tm.PopMessage(msg));
    assert(msg.timeout == 350 && msg.value == kTextboxCursorTimer);
    visible = !visible;  // false -> true
    tw.DrawTextCursor(visible);
    assert(visible == true);
    assert(tw.IsCursorRectAllColor(1, ToColor(0u)));  // still cleanly black!
  }
}

}  // namespace mikan::ch12_6

int main() {
  mikan::ch12_6::TestGeometryAndBounds();
  mikan::ch12_6::TestFaultInjections();
  mikan::ch12_6::TestZeroDriftAndCliStiProtection();

  std::cout << "[ch12_cursor] osbook_day12e -> osbook_day12f: 3 files (+36/-13, func +28/-1)\n";
  std::cout << "[ch12_cursor] Timer: kTimerFreq=" << mikan::ch12_6::kTimerFreq
            << "Hz, kTimer05Sec=" << mikan::ch12_6::kTimer05Sec
            << " ticks, kTextboxCursorTimer=" << mikan::ch12_6::kTextboxCursorTimer << "\n";
  std::cout << "[ch12_cursor] Cursor: {8+8*i, 29} size {7, 15}, max_chars="
            << mikan::ch12_6::kMaxCharsDay12f << " (right padding 4px)\n";
  std::cout << "All C++20 Chapter 12.6 Assertions PASSED Successfully!\n";
  return 0;
}

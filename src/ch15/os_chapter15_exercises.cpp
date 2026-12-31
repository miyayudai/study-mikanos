// Chapter 15 Comprehensive Exercises: Terminal, LayerMessage, ActiveLayer & Partial Redraw
// Scope: 15.1 (osbook_day15a), 15.2 + Column 15.1 (osbook_day15b),
//        15.3 (osbook_day15c), 15.4 (osbook_day15d)
//
// Compile & verify (zero warnings, ASan + UBSan):
//   g++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -Werror -fsanitize=address,undefined
//       src/ch15/os_chapter15_exercises.cpp -o build/bin/ch15_ex_asan

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace mikan_ch15_ex {

struct PixelColor {
  uint8_t r = 0;
  uint8_t g = 0;
  uint8_t b = 0;
  constexpr bool operator==(const PixelColor&) const = default;
};

constexpr PixelColor ToColor(uint32_t c) {
  return {
      static_cast<uint8_t>((c >> 16) & 0xffu),
      static_cast<uint8_t>((c >> 8) & 0xffu),
      static_cast<uint8_t>(c & 0xffu),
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
constexpr Vector2D<T> ElementMax(const Vector2D<T>& lhs, const Vector2D<T>& rhs) {
  return {std::max(lhs.x, rhs.x), std::max(lhs.y, rhs.y)};
}

template <typename T>
constexpr Vector2D<T> ElementMin(const Vector2D<T>& lhs, const Vector2D<T>& rhs) {
  return {std::min(lhs.x, rhs.x), std::min(lhs.y, rhs.y)};
}

template <typename T>
struct Rectangle {
  Vector2D<T> pos{};
  Vector2D<T> size{};
  constexpr bool operator==(const Rectangle&) const = default;
};

template <typename T, typename U>
constexpr Rectangle<T> operator&(const Rectangle<T>& lhs, const Rectangle<U>& rhs) {
  const auto lhs_end = lhs.pos + lhs.size;
  const auto rhs_end = rhs.pos + rhs.size;
  if (lhs_end.x < rhs.pos.x || lhs_end.y < rhs.pos.y ||
      rhs_end.x < lhs.pos.x || rhs_end.y < lhs.pos.y) {
    return {{0, 0}, {0, 0}};
  }
  const auto new_pos = ElementMax(lhs.pos, rhs.pos);
  const auto new_size = ElementMin(lhs_end, rhs_end) - new_pos;
  return {new_pos, new_size};
}

// =========================================================================
// Exercise 1 (15.1 / 15.4): LP64 Message Struct Evolution (24B -> 32B -> 40B)
// =========================================================================
enum class LayerOperation {
  Move,
  MoveRelative,
  Draw,
  DrawArea,
};

struct MessageDay14d {
  enum Type { kInterruptXHCI, kTimerTimeout, kKeyPush } type;
  union {
    struct {
      unsigned long timeout;
      int value;
    } timer;
    struct {
      uint8_t modifier;
      uint8_t keycode;
      char ascii;
    } keyboard;
  } arg;
};

struct MessageDay15a {
  enum Type { kInterruptXHCI, kTimerTimeout, kKeyPush, kLayer, kLayerFinish } type;
  uint64_t src_task;
  union {
    struct {
      unsigned long timeout;
      int value;
    } timer;
    struct {
      uint8_t modifier;
      uint8_t keycode;
      char ascii;
    } keyboard;
    struct {
      LayerOperation op;
      unsigned int layer_id;
      int x, y;
    } layer;
  } arg;
};

struct MessageDay15d {
  enum Type { kInterruptXHCI, kTimerTimeout, kKeyPush, kLayer, kLayerFinish } type;
  uint64_t src_task;
  union {
    struct {
      unsigned long timeout;
      int value;
    } timer;
    struct {
      uint8_t modifier;
      uint8_t keycode;
      char ascii;
    } keyboard;
    struct {
      LayerOperation op;
      unsigned int layer_id;
      int x, y;
      int w, h;
    } layer;
  } arg;
};

constexpr MessageDay15d MakeLayerMessage(
    uint64_t task_id, unsigned int layer_id,
    LayerOperation op, const Rectangle<int>& area) {
  MessageDay15d msg{MessageDay15d::kLayer, task_id, {}};
  msg.arg.layer.layer_id = layer_id;
  msg.arg.layer.op = op;
  msg.arg.layer.x = area.pos.x;
  msg.arg.layer.y = area.pos.y;
  msg.arg.layer.w = area.size.x;
  msg.arg.layer.h = area.size.y;
  return msg;
}

// Strict LP64 compile-time checks (verified against runtime sizeof/offsetof below)
static_assert(sizeof(unsigned long) == 8, "Expected LP64 ABI");
static_assert(sizeof(LayerOperation) == 4);

static_assert(sizeof(MessageDay14d) == 24);
static_assert(alignof(MessageDay14d) == 8);
static_assert(offsetof(MessageDay14d, arg) == 8);
static_assert(sizeof(MessageDay14d::arg) == 16);

static_assert(sizeof(MessageDay15a) == 32);
static_assert(alignof(MessageDay15a) == 8);
static_assert(offsetof(MessageDay15a, src_task) == 8);
static_assert(offsetof(MessageDay15a, arg) == 16);
static_assert(sizeof(MessageDay15a::arg) == 16);
static_assert(sizeof(MessageDay15a::arg.layer) == 16);
static_assert(sizeof(MessageDay15a::arg.timer) == 16);
static_assert(sizeof(MessageDay15a::arg.keyboard) == 3);

static_assert(sizeof(MessageDay15d) == 40);
static_assert(alignof(MessageDay15d) == 8);
static_assert(offsetof(MessageDay15d, src_task) == 8);
static_assert(offsetof(MessageDay15d, arg) == 16);
static_assert(sizeof(MessageDay15d::arg) == 24);
static_assert(sizeof(MessageDay15d::arg.layer) == 24);

static_assert(512 / sizeof(MessageDay14d) == 21);
static_assert(512 / sizeof(MessageDay15a) == 16);
static_assert(512 / sizeof(MessageDay15d) == 12);

// Compile-time MakeLayerMessage & clipping verification
constexpr Vector2D<int> kTopLeftMargin{4, 24};
constexpr Vector2D<int> kBottomRightMargin{4, 4};
constexpr Rectangle<int> kCursorAreaFixed{
    kTopLeftMargin + Vector2D<int>{4, 5}, {7, 15}};
constexpr MessageDay15d kCursorMsg =
    MakeLayerMessage(4, 5, LayerOperation::DrawArea, kCursorAreaFixed);
static_assert(kCursorMsg.type == MessageDay15d::kLayer);
static_assert(kCursorMsg.src_task == 4);
static_assert(kCursorMsg.arg.layer.layer_id == 5);
static_assert(kCursorMsg.arg.layer.op == LayerOperation::DrawArea);
static_assert(kCursorMsg.arg.layer.x == 8 && kCursorMsg.arg.layer.y == 29);
static_assert(kCursorMsg.arg.layer.w == 7 && kCursorMsg.arg.layer.h == 15);

constexpr Rectangle<int> kHalfSentinelClip =
    Rectangle<int>{{100, 200}, {496, 276}} & Rectangle<int>{{110, 210}, {20, -1}};
static_assert(kHalfSentinelClip.size.y == -1);

void TestExercise1_LayerMessageAndLP64() {
  // Confirm runtime sizeof/offsetof match static_assert verbatim
  assert(sizeof(MessageDay14d) == 24 && offsetof(MessageDay14d, arg) == 8);
  assert(sizeof(MessageDay15a) == 32 && offsetof(MessageDay15a, src_task) == 8 &&
         offsetof(MessageDay15a, arg) == 16 && sizeof(MessageDay15a::arg.layer) == 16);
  assert(sizeof(MessageDay15d) == 40 && offsetof(MessageDay15d, src_task) == 8 &&
         offsetof(MessageDay15d, arg) == 16 && sizeof(MessageDay15d::arg.layer) == 24);

  // Simulate 10 iterations of TaskB kLayer -> Main -> kLayerFinish handshake (with L1 IF=0 leak)
  Vector2D<int> layer4_pos{100, 100};
  int frames_completed = 0;
  int back_buffer_corruptions = 0;
  int ctx_switches = 0;
  int if0_leak_iterations = 0;
  bool interrupt_flag = true;
  bool taskb_sleeping = false;

  auto dispatch_layer = [&](const MessageDay15d& msg, uint64_t executor, int& draws_out) -> bool {
    assert(executor == 1);  // Only Main (ID=1) mutates LayerManager
    draws_out = 0;
    if (msg.arg.layer.layer_id != 4) {
      return false;  // L5 null_layer_deref guard
    }
    switch (msg.arg.layer.op) {
      case LayerOperation::Move:
        draws_out = 2;
        layer4_pos = {msg.arg.layer.x, msg.arg.layer.y};
        return true;
      case LayerOperation::MoveRelative:
        draws_out = 2;
        layer4_pos = layer4_pos + Vector2D<int>{msg.arg.layer.x, msg.arg.layer.y};
        return true;
      case LayerOperation::Draw:
      case LayerOperation::DrawArea:
        draws_out = 1;
        return true;
    }
    return false;
  };

  for (int i = 0; i < 10; ++i) {
    if (i > 0 && !interrupt_flag) {
      ++if0_leak_iterations;
    }
    // TaskB disables IF before sending & sleeping
    interrupt_flag = false;
    MessageDay15d req = MakeLayerMessage(3, 4, LayerOperation::Draw, {{0, 0}, {-1, -1}});
    taskb_sleeping = true;
    ++ctx_switches;  // TaskB -> Main
    int draws = 0;
    const bool ok = dispatch_layer(req, 1, draws);
    assert(ok && draws == 1);
    ++frames_completed;
    // Main replies kLayerFinish and wakes TaskB (without re-enabling TaskB IF in day15a)
    taskb_sleeping = false;
    ++ctx_switches;  // Main -> TaskB
  }

  assert(frames_completed == 10);
  assert(back_buffer_corruptions == 0);
  assert(ctx_switches == 20);
  assert(if0_leak_iterations == 9);
  assert(!taskb_sleeping);

  int move_draws = 0;
  assert(dispatch_layer(MakeLayerMessage(3, 4, LayerOperation::Move, {{180, 145}, {0, 0}}), 1, move_draws));
  assert(move_draws == 2 && layer4_pos == (Vector2D<int>{180, 145}));
  assert(dispatch_layer(MakeLayerMessage(3, 4, LayerOperation::MoveRelative, {{-30, 25}, {0, 0}}), 1, move_draws));
  assert(move_draws == 2 && layer4_pos == (Vector2D<int>{150, 170}));
  assert(!dispatch_layer(MakeLayerMessage(3, 999, LayerOperation::Move, {{10, 10}, {0, 0}}), 1, move_draws));
  assert(move_draws == 0);

  std::cout << "[Ex1 / 15.1] LP64 sizeof(Message): day14d=" << sizeof(MessageDay14d)
            << "B, day15a=" << sizeof(MessageDay15a)
            << "B, day15d=" << sizeof(MessageDay15d)
            << "B | deque chunks=" << (512 / sizeof(MessageDay14d)) << "/"
            << (512 / sizeof(MessageDay15a)) << "/"
            << (512 / sizeof(MessageDay15d))
            << " | IF=0 leaks=" << if0_leak_iterations << "/10\n";
}

// =========================================================================
// Exercise 2 (15.2 + Column 15.1): ToplevelWindow, ActiveLayer & SSO
// =========================================================================
struct SimLayer {
  unsigned int id = 0;
  Rectangle<int> rect{};
  bool draggable = true;
  bool active = false;
  int height = -1;
};

class SimActiveLayer {
 public:
  explicit SimActiveLayer(bool init_mouse_first)
      : mouse_layer_id_{init_mouse_first ? 6u : 0u} {
    layers_ = {
        SimLayer{1, {{0, 0}, {800, 600}}, false, false, 0},      // desktop
        SimLayer{2, {{0, 560}, {800, 40}}, false, false, 1},     // taskbar
        SimLayer{3, {{300, 100}, {160, 52}}, true, false, 2},    // main_window
        SimLayer{4, {{350, 200}, {160, 52}}, true, false, 3},    // text_window
        SimLayer{5, {{100, 100}, {160, 52}}, true, false, 4},    // task_b_window
        SimLayer{6, {{200, 200}, {15, 24}}, false, false, 5},    // mouse
    };
    stack_ = {1, 2, 3, 4, 5, 6};
  }

  int GetHeight(unsigned int id) const {
    for (size_t i = 0; i < stack_.size(); ++i) {
      if (stack_[i] == id) {
        return static_cast<int>(i);
      }
    }
    return -1;
  }

  unsigned int GetActive() const { return active_layer_id_; }

  bool IsActive(unsigned int id) const {
    for (const auto& l : layers_) {
      if (l.id == id) return l.active;
    }
    return false;
  }

  const std::vector<unsigned int>& Stack() const { return stack_; }
  const std::vector<unsigned int>& DrawLog() const { return draw_log_; }
  void ClearDrawLog() { draw_log_.clear(); }
  int HiddenEvents() const { return hidden_events_; }

  void UpDown(unsigned int id, int new_height) {
    if (new_height < 0) {
      // Hide layer
      auto it = std::find(stack_.begin(), stack_.end(), id);
      if (it != stack_.end()) {
        stack_.erase(it);
      }
      ++hidden_events_;
      return;
    }
    auto it = std::find(stack_.begin(), stack_.end(), id);
    if (it != stack_.end()) {
      stack_.erase(it);
    }
    const size_t clamped = std::min(static_cast<size_t>(new_height), stack_.size());
    stack_.insert(stack_.begin() + static_cast<std::ptrdiff_t>(clamped), id);
  }

  void Activate(unsigned int id) {
    if (active_layer_id_ == id) {
      return;
    }
    if (active_layer_id_ > 0) {
      SetActiveFlag(active_layer_id_, false);
      draw_log_.push_back(active_layer_id_);
    }
    active_layer_id_ = id;
    if (active_layer_id_ > 0) {
      SetActiveFlag(active_layer_id_, true);
      UpDown(active_layer_id_, GetHeight(mouse_layer_id_) - 1);
      draw_log_.push_back(active_layer_id_);
    }
  }

  unsigned int Click(int x, int y) {
    for (auto it = stack_.rbegin(); it != stack_.rend(); ++it) {
      const unsigned int id = *it;
      if (id == mouse_layer_id_) continue;
      const auto& l = Find(id);
      if (x >= l.rect.pos.x && x < l.rect.pos.x + l.rect.size.x &&
          y >= l.rect.pos.y && y < l.rect.pos.y + l.rect.size.y) {
        const unsigned int target = l.draggable ? id : 0u;
        Activate(target);
        return target;
      }
    }
    Activate(0);
    return 0;
  }

  std::string RouteKey(char c) const {
    if (active_layer_id_ == 4) {
      return std::string("InputTextWindow('") + c + "')";
    }
    if (active_layer_id_ == 5) {
      if (c == 's') return "Sleep(taskb_id)";
      if (c == 'w') return "Wakeup(taskb_id)";
      return "TaskB(ignored)";
    }
    return "Unhandled";
  }

 private:
  SimLayer& Find(unsigned int id) {
    for (auto& l : layers_) {
      if (l.id == id) return l;
    }
    assert(false);
    return layers_[0];
  }

  void SetActiveFlag(unsigned int id, bool active) {
    Find(id).active = active;
  }

  unsigned int mouse_layer_id_ = 0;
  unsigned int active_layer_id_ = 0;
  int hidden_events_ = 0;
  std::vector<SimLayer> layers_;
  std::vector<unsigned int> stack_;
  std::vector<unsigned int> draw_log_;
};

void TestExercise2_ActiveWindowAndColumn15_1() {
  // ToplevelWindow / InnerAreaWriter geometry
  constexpr Vector2D<int> kOuter{160, 52};
  constexpr Vector2D<int> kInner = kOuter - kTopLeftMargin - kBottomRightMargin;
  static_assert(kInner == (Vector2D<int>{152, 24}));
  static_assert(kTopLeftMargin + Vector2D<int>{4, 5} == (Vector2D<int>{8, 29}));
  static_assert(kTopLeftMargin + Vector2D<int>{4, 6} == (Vector2D<int>{8, 30}));
  static_assert(kTopLeftMargin + Vector2D<int>{20, 4} == (Vector2D<int>{24, 28}));
  constexpr int kMaxChars = (kOuter.x - 16) / 8 - 1;
  static_assert(kMaxChars == 17);

  // Column 15.1: std::string SSO 15-byte threshold (libstdc++)
  const std::array<std::pair<std::string, bool>, 4> sso_cases{{
      {"Hello Window", true},
      {"Text Box Test", true},
      {"TaskB Window", true},
      {"Very Long Terminal Title", false},
  }};
  for (const auto& [title, expected_sso] : sso_cases) {
    assert((title.size() <= 15) == expected_sso);
  }

  // F1 real bug reproduction: Activate(5) before InitializeMouse() hides TaskB window
  SimActiveLayer bug_sim(false);
  bug_sim.Activate(5);
  assert(bug_sim.GetHeight(5) == -1);
  assert(bug_sim.HiddenEvents() == 1);
  assert(bug_sim.IsActive(5));

  // Fixed boot order: InitializeMouse() first
  SimActiveLayer ok_sim(true);
  ok_sim.Activate(5);
  assert(ok_sim.GetHeight(5) == ok_sim.GetHeight(6) - 1);
  assert(ok_sim.Stack() == (std::vector<unsigned int>{1, 2, 3, 4, 5, 6}));
  assert(ok_sim.HiddenEvents() == 0);

  // Same-layer click early return
  ok_sim.ClearDrawLog();
  ok_sim.Activate(5);
  assert(ok_sim.DrawLog().empty());

  // Click main_window (3)
  assert(ok_sim.Click(320, 120) == 3);
  assert(ok_sim.GetActive() == 3 && !ok_sim.IsActive(5) && ok_sim.IsActive(3));
  assert(ok_sim.Stack() == (std::vector<unsigned int>{1, 2, 4, 5, 3, 6}));
  assert(ok_sim.DrawLog() == (std::vector<unsigned int>{5, 3}));
  assert(ok_sim.RouteKey('s') == "Unhandled");

  // Click desktop (700, 500) -> Activate(0)
  ok_sim.ClearDrawLog();
  assert(ok_sim.Click(700, 500) == 0);
  assert(ok_sim.GetActive() == 0 && !ok_sim.IsActive(3));
  assert(ok_sim.DrawLog() == (std::vector<unsigned int>{3}));

  // Focus text_window (4) and TaskB (5)
  assert(ok_sim.Click(370, 220) == 4);
  assert(ok_sim.RouteKey('a') == "InputTextWindow('a')");
  assert(ok_sim.Click(120, 120) == 5);
  assert(ok_sim.RouteKey('s') == "Sleep(taskb_id)");
  assert(ok_sim.RouteKey('w') == "Wakeup(taskb_id)");

  std::cout << "[Ex2 / 15.2+Col15.1] InnerSize=(" << kInner.x << "," << kInner.y
            << ") max_chars=" << kMaxChars
            << " | F1 bug h=" << bug_sim.GetHeight(5)
            << " | fixed h=" << ok_sim.GetHeight(5) << "\n";
}

// =========================================================================
// Exercise 3 (15.3): Terminal Geometry, Overlap Audit & T1/T2 Behavior
// =========================================================================
void TestExercise3_TerminalWindow() {
  constexpr int kCols = 60;
  constexpr int kRows = 15;
  constexpr int kMarginX = 8;
  constexpr int kMarginY = 28;
  constexpr int kInnerW = kCols * 8 + 8;   // 488
  constexpr int kInnerH = kRows * 16 + 8;  // 248
  constexpr int kOuterW = kInnerW + kMarginX;
  constexpr int kOuterH = kInnerH + kMarginY;
  static_assert(kInnerW == 488 && kInnerH == 248);
  static_assert(kOuterW == 496 && kOuterH == 276);
  static_assert(kInnerW + kInnerH == 736);  // DrawTerminal 1px clipped pixels

  constexpr Vector2D<int> kCur00{4 + 8 * 0, 5 + 16 * 0};
  constexpr Vector2D<int> kCurLast{4 + 8 * 59, 5 + 16 * 14};
  static_assert(kCur00 == (Vector2D<int>{4, 5}));
  static_assert(kCurLast == (Vector2D<int>{476, 229}));
  static_assert(kCurLast.x + 7 == 483 && 483 <= kInnerW - 4);
  static_assert(kCurLast.y + 15 == 244 && 244 <= kInnerH - 4);

  // Desktop 4 windows in 800x600 with zero overlap
  const std::array<Rectangle<int>, 4> wins{{
      {{100, 100}, {160, 52}},  // TaskB Window
      {{300, 100}, {160, 52}},  // Hello Window
      {{500, 100}, {160, 52}},  // text_window (moved from {350,200})
      {{100, 200}, {496, 276}}, // MikanTerm
  }};
  for (size_t i = 0; i < wins.size(); ++i) {
    assert(wins[i].pos.x >= 0 && wins[i].pos.y >= 0);
    assert(wins[i].pos.x + wins[i].size.x <= 800);
    assert(wins[i].pos.y + wins[i].size.y <= 600);
    for (size_t j = i + 1; j < wins.size(); ++j) {
      const auto inter = wins[i] & wins[j];
      assert(inter.size.x == 0 || inter.size.y == 0);
    }
  }

  // Simulate 4724bbc kLayer(Draw) delegation with T1 (missing sti) & T2 (ignored kLayerFinish)
  int terminal_wakeups = 0;
  int ignored_finish = 0;
  int if0_loop_leaks = 0;
  bool cursor_visible = false;
  for (int tick = 0; tick < 10; ++tick) {
    // kTimerTimeout
    ++terminal_wakeups;
    cursor_visible = !cursor_visible;
    // sends kLayer(Draw) -> Main replies kLayerFinish (ignored in day15c)
    ++terminal_wakeups;
    ++ignored_finish;
    ++if0_loop_leaks;
  }
  assert(terminal_wakeups == 20);
  assert(ignored_finish == 10);
  assert(if0_loop_leaks == 10);
  assert(!cursor_visible);

  std::cout << "[Ex3 / 15.3] MikanTerm=" << kOuterW << "x" << kOuterH
            << " (inner " << kInnerW << "x" << kInnerH << ")"
            << " | clipped=" << (kInnerW + kInnerH) << "px"
            << " | overlaps=0 | wakeups=" << terminal_wakeups << "\n";
}

// =========================================================================
// Exercise 4 (15.4): Partial Redraw, b588db9->e48f900 Bug & 1,303.77x Speedup
// =========================================================================
class FrameBuffer {
 public:
  FrameBuffer(int w, int h) : w_{w}, h_{h}, pixels_(static_cast<size_t>(w * h)) {}
  int Width() const { return w_; }
  int Height() const { return h_; }

  void Write(Vector2D<int> pos, PixelColor c) {
    if (pos.x < 0 || pos.y < 0 || pos.x >= w_ || pos.y >= h_) return;
    pixels_[static_cast<size_t>(pos.y * w_ + pos.x)] = c;
  }

  PixelColor At(Vector2D<int> pos) const {
    return pixels_[static_cast<size_t>(pos.y * w_ + pos.x)];
  }

  void Copy(Vector2D<int> dst_pos, const FrameBuffer& src,
            const Rectangle<int>& src_area, uint64_t* px_written = nullptr) {
    const Rectangle<int> src_area_shifted{dst_pos, src_area.size};
    const Rectangle<int> src_outline{dst_pos - src_area.pos, {src.w_, src.h_}};
    const Rectangle<int> dst_outline{{0, 0}, {w_, h_}};
    const auto copy_area = dst_outline & src_outline & src_area_shifted;
    const auto src_start = copy_area.pos - (dst_pos - src_area.pos);
    for (int dy = 0; dy < copy_area.size.y; ++dy) {
      for (int dx = 0; dx < copy_area.size.x; ++dx) {
        pixels_[static_cast<size_t>((copy_area.pos.y + dy) * w_ + (copy_area.pos.x + dx))] =
            src.pixels_[static_cast<size_t>((src_start.y + dy) * src.w_ + (src_start.x + dx))];
      }
      if (px_written) *px_written += static_cast<uint64_t>(copy_area.size.x);
    }
  }

 private:
  int w_ = 0;
  int h_ = 0;
  std::vector<PixelColor> pixels_;
};

void DrawCursor(FrameBuffer& win, int col, int row, bool visible) {
  const PixelColor c = visible ? ToColor(0xffffff) : ToColor(0x000000);
  for (int dy = 0; dy < 15; ++dy) {
    for (int dx = 0; dx < 7; ++dx) {
      win.Write({4 + 4 + 8 * col + dx, 24 + 5 + 16 * row + dy}, c);
    }
  }
}

int CountGhostPixels(const FrameBuffer& expected, const FrameBuffer& screen,
                     Vector2D<int> win_pos) {
  int diff = 0;
  for (int y = 0; y < expected.Height(); ++y) {
    for (int x = 0; x < expected.Width(); ++x) {
      if (!(expected.At({x, y}) == screen.At({win_pos.x + x, win_pos.y + y}))) {
        ++diff;
      }
    }
  }
  return diff;
}

void TestExercise4_PartialRedrawAndBugFix() {
  constexpr int kTermW = 496;
  constexpr int kTermH = 276;
  const Vector2D<int> kTermPos{100, 200};
  const Vector2D<int> kWinSize{kTermW, kTermH};
  const Rectangle<int> kWinRect{kTermPos, kWinSize};

  // Sentinel & clipping checks
  auto compute_draw_area = [&](const Rectangle<int>& area) -> Rectangle<int> {
    if (area.size.x < 0 && area.size.y < 0) {
      return kWinRect;
    }
    return kWinRect & Rectangle<int>{kWinRect.pos + area.pos, area.size};
  };
  assert(compute_draw_area({{0, 0}, {-1, -1}}) == kWinRect);
  assert(compute_draw_area({{8, 29}, {7, 15}}) == (Rectangle<int>{{108, 229}, {7, 15}}));
  assert(compute_draw_area({{490, 50}, {20, 10}}) == (Rectangle<int>{{590, 250}, {6, 10}}));
  assert(compute_draw_area({{900, 900}, {7, 15}}) == (Rectangle<int>{{0, 0}, {0, 0}}));
  // D3 half-sentinel trap: size.y stays -1
  assert(compute_draw_area({{10, 10}, {20, -1}}).size.y == -1);

  // Full vs partial transfer pixels
  FrameBuffer win(kTermW, kTermH);
  FrameBuffer back(800, 600);
  FrameBuffer screen(800, 600);
  DrawCursor(win, 0, 0, true);

  uint64_t full_px = 0;
  back.Copy(kTermPos, win, {{0, 0}, kWinSize}, &full_px);
  screen.Copy(kTermPos, back, {kTermPos, kWinSize}, &full_px);
  assert(full_px == 2u * kTermW * kTermH);  // 273,792 R+W px -> 136,896 px/buffer

  uint64_t part_px = 0;
  back.Copy(kTermPos + kCursorAreaFixed.pos, win, kCursorAreaFixed, &part_px);
  screen.Copy(kTermPos + kCursorAreaFixed.pos, back,
              {kTermPos + kCursorAreaFixed.pos, kCursorAreaFixed.size}, &part_px);
  assert(part_px == 2u * 7 * 15);  // 210 R+W px -> 105 px/buffer

  const double ratio = static_cast<double>(full_px) / static_cast<double>(part_px);
  assert(ratio > 1303.77 && ratio < 1303.78);

  // D1 bug reproduction: b588db9 y_inner=4 leaves 7 white ghost pixels
  DrawCursor(win, 0, 0, false);
  const Rectangle<int> kBuggyArea{{8, 28}, {7, 15}};
  back.Copy(kTermPos + kBuggyArea.pos, win, kBuggyArea);
  screen.Copy(kTermPos + kBuggyArea.pos, back, {kTermPos + kBuggyArea.pos, kBuggyArea.size});
  const int ghost_b588 = CountGhostPixels(win, screen, kTermPos);
  assert(ghost_b588 == 7);

  // e48f900 fix: y_inner=5 erases all 7 pixels
  back.Copy(kTermPos + kCursorAreaFixed.pos, win, kCursorAreaFixed);
  screen.Copy(kTermPos + kCursorAreaFixed.pos, back,
              {kTermPos + kCursorAreaFixed.pos, kCursorAreaFixed.size});
  const int ghost_e48f = CountGhostPixels(win, screen, kTermPos);
  assert(ghost_e48f == 0);

  // D6 transparent mouse layer overhead (15x24=360 px checked even when non-overlapping)
  const int mouse_transparent_checks = 15 * 24;
  assert(mouse_transparent_checks == 360);

  std::cout << std::fixed << std::setprecision(2)
            << "[Ex4 / 15.4] Full=" << (full_px / 2) << "px vs Cursor=" << (part_px / 2)
            << "px (" << ratio << "x) | D1 ghost: b588db9=" << ghost_b588
            << "px -> e48f900=" << ghost_e48f << "px\n";
}

}  // namespace mikan_ch15_ex

int main(int argc, char** argv) {
  bool test_mode = false;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--test") == 0) {
      test_mode = true;
    }
  }
  mikan_ch15_ex::TestExercise1_LayerMessageAndLP64();
  mikan_ch15_ex::TestExercise2_ActiveWindowAndColumn15_1();
  mikan_ch15_ex::TestExercise3_TerminalWindow();
  mikan_ch15_ex::TestExercise4_PartialRedrawAndBugFix();
  if (test_mode) {
    std::cout << "All Chapter 15 exercises verified successfully!\n";
  }
  return 0;
}

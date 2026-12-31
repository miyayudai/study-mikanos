// Chapter 15.4: Partial Area Redraw in LayerMessage (osbook_day15d)
// Commits: b588db9, c13501c, cff2059, e48f900 (4 commits, 5 unique files, net +50/-9)
//
// Self-contained C++20 host verification for:
//   1. LP64 struct Message layout growth: day14d (24B) -> day15a-c (32B) -> day15d (40B)
//        arg.layer adds int w, h (+8B), making arg.layer = 24B and union arg = 24B.
//        std::deque<Message> 512B chunk capacity: 21 -> 16 -> 12 elements/chunk.
//   2. constexpr MakeLayerMessage(task_id, layer_id, op, area) helper in kernel/layer.hpp
//        verified at compile time via static_assert.
//   3. Rectangle<int>::operator& clipping semantics & LayerManager::Draw(id, area)
//        - Full-window sentinel {{0, 0}, {-1, -1}} skips intersection
//        - Partial area is shifted by window_area.pos and intersected with window_area
//        - Half-sentinel D3 bug: (size.x >= 0 || size.y >= 0) with {10, -1} yields negative height
//        - Non-overlapping area yields {{0, 0}, {0, 0}} (0 rows copied)
//        - Missing layer ID D2 audit: guarded in host sim (raw kernel leaves window_area uninitialized)
//   4. Terminal::BlinkCursor() 1px off-by-one bug reproduction:
//        - b588db9 returned y_inner = 4 + 16*cursor_.y (bottom row y_local=19 stale -> 7 ghost px!)
//        - e48f900 fixed to y_inner = 5 + 16*cursor_.y (0 ghost px, 105/105 exact match)
//   5. Quantitative transfer reduction:
//        - Full MikanTerm (496x276) = 136,896 px (547,584 B/buffer, ~2.09 MiB R+W traffic)
//        - Cursor DrawArea (7x15)   =     105 px (    420 B/buffer,   1,680 B R+W traffic)
//        - Ratio = 1,303.77x (99.923% reduction)
//   6. Transparent mouse layer redraw overhead (Window::DrawTo ignores area when transparent_color_ set)

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <optional>
#include <vector>

namespace mikan_ch15_4 {

struct PixelColor {
  uint8_t r = 0;
  uint8_t g = 0;
  uint8_t b = 0;
  bool operator==(const PixelColor&) const = default;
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
// 1. Message struct evolution (LP64)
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

struct Message {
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

constexpr Message MakeLayerMessage(
    uint64_t task_id, unsigned int layer_id,
    LayerOperation op, const Rectangle<int>& area) {
  Message msg{Message::kLayer, task_id, {}};
  msg.arg.layer.layer_id = layer_id;
  msg.arg.layer.op = op;
  msg.arg.layer.x = area.pos.x;
  msg.arg.layer.y = area.pos.y;
  msg.arg.layer.w = area.size.x;
  msg.arg.layer.h = area.size.y;
  return msg;
}

// Compile-time layout assertions (LP64)
static_assert(sizeof(unsigned long) == 8, "Expected LP64");
static_assert(sizeof(LayerOperation) == 4);
static_assert(sizeof(MessageDay14d) == 24);
static_assert(sizeof(MessageDay15a) == 32);
static_assert(sizeof(Message) == 40);
static_assert(alignof(Message) == 8);
static_assert(offsetof(Message, type) == 0);
static_assert(offsetof(Message, src_task) == 8);
static_assert(offsetof(Message, arg) == 16);
static_assert(sizeof(Message::arg) == 24);
static_assert(sizeof(Message::arg.layer) == 24);

// Compile-time std::deque<Message> 512B chunk capacity (libstdc++ formula)
static_assert(512 / sizeof(MessageDay14d) == 21);
static_assert(512 / sizeof(MessageDay15a) == 16);
static_assert(512 / sizeof(Message) == 12);

// Compile-time MakeLayerMessage verification
constexpr Vector2D<int> kTopLeftMargin{4, 24};
constexpr Vector2D<int> kBottomRightMargin{4, 4};
constexpr Rectangle<int> kCursorAreaDay15d{
    kTopLeftMargin + Vector2D<int>{4 + 8 * 0, 5 + 16 * 0},
    {7, 15},
};
constexpr Message kSampleMsg =
    MakeLayerMessage(4, 5, LayerOperation::DrawArea, kCursorAreaDay15d);
static_assert(kSampleMsg.type == Message::kLayer);
static_assert(kSampleMsg.src_task == 4);
static_assert(kSampleMsg.arg.layer.layer_id == 5);
static_assert(kSampleMsg.arg.layer.op == LayerOperation::DrawArea);
static_assert(kSampleMsg.arg.layer.x == 8);
static_assert(kSampleMsg.arg.layer.y == 29);
static_assert(kSampleMsg.arg.layer.w == 7);
static_assert(kSampleMsg.arg.layer.h == 15);

// Compile-time sentinel / clipping verification
constexpr Rectangle<int> kWinRect{{100, 200}, {496, 276}};
constexpr Rectangle<int> kClipInside =
    kWinRect & Rectangle<int>{{108, 229}, {7, 15}};
static_assert(kClipInside == Rectangle<int>{{108, 229}, {7, 15}});
constexpr Rectangle<int> kClipOutside =
    kWinRect & Rectangle<int>{{700, 500}, {7, 15}};
static_assert(kClipOutside == Rectangle<int>{{0, 0}, {0, 0}});
constexpr Rectangle<int> kClipHalfSentinel =
    kWinRect & Rectangle<int>{{110, 210}, {20, -1}};
static_assert(kClipHalfSentinel.size.y == -1);

// =========================================================================
// 2. Host FrameBuffer / Window / LayerManager simulator
// =========================================================================
struct DrawMetrics {
  uint64_t pixels_written = 0;
  uint64_t bytes_copied = 0;
  uint64_t copy_calls = 0;
  uint64_t transparent_pixel_checks = 0;
  Rectangle<int> last_screen_area{};
};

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

  void Copy(Vector2D<int> dst_pos, const FrameBuffer& src,
            const Rectangle<int>& src_area, DrawMetrics* metrics = nullptr) {
    const Rectangle<int> src_area_shifted{dst_pos, src_area.size};
    const Rectangle<int> src_outline{dst_pos - src_area.pos, {src.w_, src.h_}};
    const Rectangle<int> dst_outline{{0, 0}, {w_, h_}};
    const auto copy_area = dst_outline & src_outline & src_area_shifted;
    const auto src_start = copy_area.pos - (dst_pos - src_area.pos);

    if (metrics) {
      ++metrics->copy_calls;
      metrics->last_screen_area = copy_area;
    }
    for (int y = 0; y < copy_area.size.y; ++y) {
      for (int x = 0; x < copy_area.size.x; ++x) {
        Write({copy_area.pos.x + x, copy_area.pos.y + y},
              src.At({src_start.x + x, src_start.y + y}));
      }
      if (metrics && copy_area.size.x > 0) {
        metrics->pixels_written += static_cast<uint64_t>(copy_area.size.x);
        metrics->bytes_copied += static_cast<uint64_t>(copy_area.size.x) * 4u;
      }
    }
  }

 private:
  int w_;
  int h_;
  std::vector<PixelColor> pixels_;
};

class Window {
 public:
  Window(int w, int h, PixelColor fill) : fb_{w, h} {
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        fb_.Write({x, y}, fill);
      }
    }
  }

  Vector2D<int> Size() const { return {fb_.Width(), fb_.Height()}; }
  void SetTransparentColor(std::optional<PixelColor> c) { transparent_color_ = c; }
  void Write(Vector2D<int> pos, PixelColor c) { fb_.Write(pos, c); }
  PixelColor At(Vector2D<int> pos) const { return fb_.At(pos); }

  void DrawTo(FrameBuffer& dst, Vector2D<int> pos, const Rectangle<int>& area,
              DrawMetrics* metrics) const {
    if (!transparent_color_) {
      const Rectangle<int> window_area{pos, Size()};
      const Rectangle<int> intersection = area & window_area;
      dst.Copy(intersection.pos, fb_, {intersection.pos - pos, intersection.size}, metrics);
      return;
    }
    const auto tc = *transparent_color_;
    for (int y = std::max(0, -pos.y); y < std::min(fb_.Height(), dst.Height() - pos.y); ++y) {
      for (int x = std::max(0, -pos.x); x < std::min(fb_.Width(), dst.Width() - pos.x); ++x) {
        if (metrics) {
          ++metrics->transparent_pixel_checks;
        }
        const auto c = fb_.At({x, y});
        if (c != tc) {
          dst.Write(pos + Vector2D<int>{x, y}, c);
          if (metrics) {
            ++metrics->pixels_written;
          }
        }
      }
    }
  }

 private:
  FrameBuffer fb_;
  std::optional<PixelColor> transparent_color_;
};

class Layer {
 public:
  Layer(unsigned int id, std::shared_ptr<Window> win, Vector2D<int> pos)
      : id_{id}, window_{std::move(win)}, pos_{pos} {}
  unsigned int ID() const { return id_; }
  std::shared_ptr<Window> GetWindow() const { return window_; }
  Vector2D<int> GetPosition() const { return pos_; }
  void DrawTo(FrameBuffer& screen, const Rectangle<int>& area, DrawMetrics* metrics) const {
    if (window_) {
      window_->DrawTo(screen, pos_, area, metrics);
    }
  }

 private:
  unsigned int id_;
  std::shared_ptr<Window> window_;
  Vector2D<int> pos_;
};

class LayerManager {
 public:
  LayerManager(int w, int h) : screen_{w, h}, back_buffer_{w, h} {}

  void PushLayer(std::shared_ptr<Layer> layer) {
    layer_stack_.push_back(std::move(layer));
  }

  void Draw(unsigned int id, DrawMetrics* metrics = nullptr) const {
    Draw(id, {{0, 0}, {-1, -1}}, metrics);
  }

  // Exact osbook_day15d Draw(id, area) logic (guarded against uninitialized window_area UB)
  bool Draw(unsigned int id, Rectangle<int> area, DrawMetrics* metrics = nullptr) const {
    bool draw = false;
    Rectangle<int> window_area{};
    for (const auto& layer : layer_stack_) {
      if (layer->ID() == id) {
        window_area.size = layer->GetWindow()->Size();
        window_area.pos = layer->GetPosition();
        if (area.size.x >= 0 || area.size.y >= 0) {
          area.pos = area.pos + window_area.pos;
          window_area = window_area & area;
        }
        draw = true;
      }
      if (draw) {
        layer->DrawTo(back_buffer_, window_area, metrics);
      }
    }
    if (!draw) {
      // D2 audit: upstream kernel lacks this guard and copies uninitialized window_area!
      return false;
    }
    screen_.Copy(window_area.pos, back_buffer_, window_area, metrics);
    return true;
  }

  const FrameBuffer& Screen() const { return screen_; }

 private:
  mutable FrameBuffer screen_;
  mutable FrameBuffer back_buffer_;
  std::vector<std::shared_ptr<Layer>> layer_stack_;
};

// Helper matching Terminal::DrawCursor in kernel/terminal.cpp
void DrawCursorOnTerminal(Window& term_win, Vector2D<int> cursor, bool visible) {
  const auto color = visible ? ToColor(0xffffff) : ToColor(0x000000);
  const auto inner_pos = Vector2D<int>{4 + 8 * cursor.x, 5 + 16 * cursor.y};
  for (int dy = 0; dy < 15; ++dy) {
    for (int dx = 0; dx < 7; ++dx) {
      term_win.Write(kTopLeftMargin + inner_pos + Vector2D<int>{dx, dy}, color);
    }
  }
}

int CountMismatchedCursorPixels(const Window& term_win, const FrameBuffer& screen,
                                Vector2D<int> win_pos) {
  int mismatches = 0;
  for (int y = 0; y < term_win.Size().y; ++y) {
    for (int x = 0; x < term_win.Size().x; ++x) {
      if (term_win.At({x, y}) != screen.At(win_pos + Vector2D<int>{x, y})) {
        ++mismatches;
      }
    }
  }
  return mismatches;
}

}  // namespace mikan_ch15_4

int main() {
  using namespace mikan_ch15_4;

  // Test 1: Message struct sizes & chunk capacities
  std::cout << "[1] Message LP64 layout: day14d=" << sizeof(MessageDay14d)
            << "B, day15a-c=" << sizeof(MessageDay15a)
            << "B, day15d=" << sizeof(Message)
            << "B (deque 512B chunk: 21 -> 16 -> 12)\n";

  // Test 2: Full redraw vs DrawArea cursor redraw pixel/byte savings
  constexpr Vector2D<int> kTermPos{100, 200};
  constexpr int kTermW = 60 * 8 + 8 + 8;   // 496
  constexpr int kTermH = 15 * 16 + 8 + 28; // 276
  auto term_win = std::make_shared<Window>(kTermW, kTermH, ToColor(0x000000));
  auto term_layer = std::make_shared<Layer>(5, term_win, kTermPos);

  LayerManager lm_full(800, 600);
  lm_full.PushLayer(term_layer);
  DrawMetrics m_full{};
  DrawCursorOnTerminal(*term_win, {0, 0}, true);
  lm_full.Draw(5, &m_full);

  LayerManager lm_part(800, 600);
  lm_part.PushLayer(term_layer);
  DrawMetrics m_part{};
  lm_part.Draw(5, kCursorAreaDay15d, &m_part);

  assert(m_full.pixels_written == 2u * kTermW * kTermH);  // back_buffer + screen
  assert(m_part.pixels_written == 2u * 7 * 15);
  assert(m_full.bytes_copied == 2u * 547584u);
  assert(m_part.bytes_copied == 2u * 420u);
  assert(m_full.last_screen_area == (Rectangle<int>{{100, 200}, {496, 276}}));
  assert(m_part.last_screen_area == (Rectangle<int>{{108, 229}, {7, 15}}));
  assert(CountMismatchedCursorPixels(*term_win, lm_part.Screen(), kTermPos) == 0);

  const double ratio = static_cast<double>(m_full.pixels_written) /
                       static_cast<double>(m_part.pixels_written);
  std::cout << "[2] Redraw ratio: full=" << (m_full.pixels_written / 2)
            << " px vs cursor=" << (m_part.pixels_written / 2)
            << " px (" << ratio << "x speedup, "
            << (100.0 * (1.0 - 1.0 / ratio)) << "% reduction)\n";

  // Test 3: D1 real bug reproduction (b588db9 y=4 off-by-one vs e48f900 y=5 fix)
  auto term_bug = std::make_shared<Window>(kTermW, kTermH, ToColor(0x000000));
  LayerManager lm_bug(800, 600);
  lm_bug.PushLayer(std::make_shared<Layer>(5, term_bug, kTermPos));
  // Turn cursor ON and draw full window first
  DrawCursorOnTerminal(*term_bug, {0, 0}, true);
  lm_bug.Draw(5);
  // Turn cursor OFF and redraw with b588db9 buggy area (y_inner = 4 instead of 5)
  DrawCursorOnTerminal(*term_bug, {0, 0}, false);
  const Rectangle<int> kBuggyAreaDay15dB588{{4 + 4, 24 + 4}, {7, 15}};
  lm_bug.Draw(5, kBuggyAreaDay15dB588);
  const int ghost_b588 = CountMismatchedCursorPixels(*term_bug, lm_bug.Screen(), kTermPos);
  assert(ghost_b588 == 7);  // Bottom row (7 px at y_local = 43) remains white on screen!

  // Now redraw with e48f900 fixed area (y_inner = 5)
  lm_bug.Draw(5, kCursorAreaDay15d);
  const int ghost_e48f = CountMismatchedCursorPixels(*term_bug, lm_bug.Screen(), kTermPos);
  assert(ghost_e48f == 0);
  std::cout << "[3] D1 b588db9 y=4 bug: ghost_pixels=" << ghost_b588
            << " -> e48f900 y=5 fix: ghost_pixels=" << ghost_e48f << "\n";

  // Test 4: D2 missing layer ID guard & D3 half-sentinel (|| vs &&)
  DrawMetrics m_missing{};
  assert(!lm_part.Draw(999, kCursorAreaDay15d, &m_missing));
  assert(m_missing.copy_calls == 0);

  DrawMetrics m_half{};
  lm_part.Draw(5, {{10, 10}, {20, -1}}, &m_half);
  assert(m_half.last_screen_area.size.y == -1);
  assert(m_half.pixels_written == 0);
  std::cout << "[4] D2 missing layer guarded; D3 half-sentinel {20, -1} -> size.y="
            << m_half.last_screen_area.size.y << " (0 px drawn)\n";

  // Test 5: Outside-window DrawArea clipping
  DrawMetrics m_out{};
  lm_part.Draw(5, {{900, 900}, {7, 15}}, &m_out);
  assert(m_out.last_screen_area == (Rectangle<int>{{0, 0}, {0, 0}}));
  assert(m_out.pixels_written == 0);
  std::cout << "[5] Outside DrawArea clipped to {{0,0},{0,0}} (0 px copied)\n";

  // Test 6: Transparent mouse layer overhead audit (D6)
  auto mouse_win = std::make_shared<Window>(15, 24, ToColor(0x010203));
  mouse_win->SetTransparentColor(ToColor(0x010203));
  mouse_win->Write({0, 0}, ToColor(0xffffff));
  mouse_win->Write({1, 1}, ToColor(0x000000));
  LayerManager lm_mouse(800, 600);
  lm_mouse.PushLayer(term_layer);
  lm_mouse.PushLayer(std::make_shared<Layer>(6, mouse_win, Vector2D<int>{650, 500}));
  DrawMetrics m_with_mouse{};
  lm_mouse.Draw(5, kCursorAreaDay15d, &m_with_mouse);
  assert(m_with_mouse.transparent_pixel_checks == 15u * 24u);  // D6: mouse scanned even far away!
  std::cout << "[6] D6 transparent mouse layer checks=" << m_with_mouse.transparent_pixel_checks
            << " px even when non-overlapping\n";

  // Test 7: ProcessLayerMessage dispatch check
  Message m_draw = MakeLayerMessage(4, 5, LayerOperation::DrawArea, kCursorAreaDay15d);
  assert(m_draw.arg.layer.op == LayerOperation::DrawArea);
  assert(m_draw.arg.layer.x == 8 && m_draw.arg.layer.y == 29);
  assert(m_draw.arg.layer.w == 7 && m_draw.arg.layer.h == 15);
  std::cout << "[7] All Chapter 15.4 (osbook_day15d) C++20 checks passed!\n";
  return 0;
}

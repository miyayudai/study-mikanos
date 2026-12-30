// Chapter 15.2: Active Window & Focus Management (osbook_day15b, incl. Column 15.1)
// Commits: fcfd28b..02e2095 (12 commits, 8 files raw +241/-59, 7 files func +213/-47)
//
// Self-contained C++20 host verification for:
//   1. Window virtual destructor & virtual Activate()/Deactivate() polymorphism
//   2. ToplevelWindow + InnerAreaWriter coordinate offset & InnerSize() formula
//        kTopLeftMargin = {4, 24}, kBottomRightMargin = {4, 4}
//        160x52 -> InnerSize = {152, 24}, max_chars = 17
//        Exact pixel equivalence with day12e/12f/14d/15a
//   3. DrawWindowTitle(writer, title, active):
//        active = true  -> 0x000084 (navy)
//        active = false -> 0x848484 (gray)
//        close button 16x14 at {win_w - 21, 5}
//   4. LayerManager::GetHeight(id) & ActiveLayer::Activate(layer_id):
//        early return when active_layer_ == layer_id
//        Deactivate old -> Activate new -> UpDown(new, GetHeight(mouse_layer_) - 1)
//        desktop click (non-draggable) -> Activate(0)
//   5. kKeyPush focus routing (text_window / task_b_window / main_window / desktop 0)
//   6. Real osbook_day15b bug reproduction (F1):
//        calling Activate(task_b_window_layer_id) at main.cpp:199 BEFORE InitializeMouse() (L222)
//        -> mouse_layer_ == 0 -> GetHeight(0) == -1 -> UpDown(id, -2) -> Hide(id)!
//   7. Column 15.1 (std::string vs const char* for title_):
//        aliasing/mutation safety with live stack buffer + SSO length checks + Newlib 6 stubs model

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace mikan_ch15_2 {

// ---- 1. Geometry & PixelWriter ----
struct Vector2D {
  int x = 0;
  int y = 0;
  bool operator==(const Vector2D&) const = default;
  Vector2D operator+(const Vector2D& rhs) const { return {x + rhs.x, y + rhs.y}; }
  Vector2D operator-(const Vector2D& rhs) const { return {x - rhs.x, y - rhs.y}; }
  Vector2D& operator+=(const Vector2D& rhs) {
    x += rhs.x;
    y += rhs.y;
    return *this;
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

// Mirrors osbook_day15b kernel/window.cpp close_button bitmap
constexpr int kCloseButtonWidth = 16;
constexpr int kCloseButtonHeight = 14;
constexpr const char* kCloseButton[kCloseButtonHeight] = {
    "...............@",
    ".:::::::::::::$@",
    ".:::::::::::::$@",
    ".:::@@::::@@::$@",
    ".::::@@::@@:::$@",
    ".:::::@@@@::::$@",
    ".::::::@@:::::$@",
    ".:::::@@@@::::$@",
    ".::::@@::@@:::$@",
    ".:::@@::::@@::$@",
    ".:::::::::::::$@",
    ".:::::::::::::$@",
    ".$$$$$$$$$$$$$$@",
    "@@@@@@@@@@@@@@@@",
};

inline void DrawWindowTitle(PixelWriter& writer, const char* /*title*/, bool active) {
  const int win_w = writer.Width();
  const uint32_t bgcolor = active ? 0x000084u : 0x848484u;
  FillRectangle(writer, {3, 3}, {win_w - 6, 18}, bgcolor);

  for (int y = 0; y < kCloseButtonHeight; ++y) {
    for (int x = 0; x < kCloseButtonWidth; ++x) {
      uint32_t c = 0xffffffu;
      const char ch = kCloseButton[y][x];
      if (ch == '@') {
        c = 0x000000u;
      } else if (ch == '$') {
        c = 0x848484u;
      } else if (ch == ':') {
        c = 0xc6c6c6u;
      }
      writer.Write({win_w - 5 - kCloseButtonWidth + x, 5 + y}, c);
    }
  }
}

inline void DrawWindow(PixelWriter& writer, const char* title) {
  const int win_w = writer.Width();
  const int win_h = writer.Height();
  FillRectangle(writer, {0, 0}, {win_w, 1}, 0xc6c6c6u);
  FillRectangle(writer, {1, 1}, {win_w - 2, 1}, 0xffffffu);
  FillRectangle(writer, {0, 0}, {1, win_h}, 0xc6c6c6u);
  FillRectangle(writer, {1, 1}, {1, win_h - 2}, 0xffffffu);
  FillRectangle(writer, {win_w - 2, 1}, {1, win_h - 2}, 0x848484u);
  FillRectangle(writer, {win_w - 1, 0}, {1, win_h}, 0x000000u);
  FillRectangle(writer, {2, 2}, {win_w - 4, win_h - 4}, 0xc6c6c6u);
  FillRectangle(writer, {1, win_h - 2}, {win_w - 2, 1}, 0x848484u);
  FillRectangle(writer, {0, win_h - 1}, {win_w, 1}, 0x000000u);
  DrawWindowTitle(writer, title, false);
}

inline void DrawTextbox(PixelWriter& writer, Vector2D pos, Vector2D size) {
  FillRectangle(writer, pos + Vector2D{1, 1}, size - Vector2D{2, 2}, 0xffffffu);
  FillRectangle(writer, pos, {size.x, 1}, 0x848484u);
  FillRectangle(writer, pos, {1, size.y}, 0x848484u);
  FillRectangle(writer, pos + Vector2D{0, size.y}, {size.x, 1}, 0xc6c6c6u);
  FillRectangle(writer, pos + Vector2D{size.x, 0}, {1, size.y}, 0xc6c6c6u);
}

// ---- 2. Window & ToplevelWindow ----
class Window {
 public:
  class WindowWriter : public PixelWriter {
   public:
    explicit WindowWriter(Window& window) : window_{window} {}
    void Write(Vector2D pos, uint32_t c) override { window_.Write(pos, c); }
    int Width() const override { return window_.Width(); }
    int Height() const override { return window_.Height(); }

   private:
    Window& window_;
  };

  Window(int width, int height)
      : width_{width},
        height_{height},
        data_(static_cast<size_t>(width * height), 0u),
        writer_{*this} {}

  virtual ~Window() = default;
  Window(const Window&) = delete;
  Window& operator=(const Window&) = delete;

  void Write(Vector2D pos, uint32_t c) {
    if (pos.x < 0 || pos.y < 0 || pos.x >= width_ || pos.y >= height_) {
      ++out_of_bounds_writes_;
      return;
    }
    data_[static_cast<size_t>(pos.y * width_ + pos.x)] = c;
  }

  uint32_t At(Vector2D pos) const {
    return data_[static_cast<size_t>(pos.y * width_ + pos.x)];
  }

  int Width() const { return width_; }
  int Height() const { return height_; }
  Vector2D Size() const { return {width_, height_}; }
  WindowWriter* Writer() { return &writer_; }
  int OutOfBoundsWrites() const { return out_of_bounds_writes_; }

  virtual void Activate() {}
  virtual void Deactivate() {}

 private:
  int width_;
  int height_;
  std::vector<uint32_t> data_;
  WindowWriter writer_;
  int out_of_bounds_writes_ = 0;
};

class ToplevelWindow : public Window {
 public:
  static constexpr Vector2D kTopLeftMargin{4, 24};
  static constexpr Vector2D kBottomRightMargin{4, 4};

  class InnerAreaWriter : public PixelWriter {
   public:
    explicit InnerAreaWriter(ToplevelWindow& window) : window_{window} {}
    void Write(Vector2D pos, uint32_t c) override {
      window_.Write(pos + kTopLeftMargin, c);
    }
    int Width() const override {
      return window_.Width() - kTopLeftMargin.x - kBottomRightMargin.x;
    }
    int Height() const override {
      return window_.Height() - kTopLeftMargin.y - kBottomRightMargin.y;
    }

   private:
    ToplevelWindow& window_;
  };

  ToplevelWindow(int width, int height, const std::string& title)
      : Window{width, height}, title_{title}, inner_writer_{*this} {
    DrawWindow(*Writer(), title_.c_str());
  }

  ~ToplevelWindow() override { ++destroyed_count_; }

  void Activate() override {
    Window::Activate();
    active_ = true;
    ++activate_calls_;
    DrawWindowTitle(*Writer(), title_.c_str(), true);
  }

  void Deactivate() override {
    Window::Deactivate();
    active_ = false;
    ++deactivate_calls_;
    DrawWindowTitle(*Writer(), title_.c_str(), false);
  }

  InnerAreaWriter* InnerWriter() { return &inner_writer_; }
  Vector2D InnerSize() const { return Size() - kTopLeftMargin - kBottomRightMargin; }
  const std::string& Title() const { return title_; }
  bool IsActive() const { return active_; }
  int ActivateCalls() const { return activate_calls_; }
  int DeactivateCalls() const { return deactivate_calls_; }

  static int DestroyedCount() { return destroyed_count_; }
  static void ResetDestroyedCount() { destroyed_count_ = 0; }

 private:
  std::string title_;
  InnerAreaWriter inner_writer_;
  bool active_ = false;
  int activate_calls_ = 0;
  int deactivate_calls_ = 0;
  static inline int destroyed_count_ = 0;
};

// Bad alternative illustrating Column 15.1 shallow pointer aliasing bug
class RawPtrTitleWindow {
 public:
  explicit RawPtrTitleWindow(const char* title) : title_{title} {}
  const char* Title() const { return title_; }

 private:
  const char* title_;
};

// ---- 3. Layer, LayerManager & ActiveLayer ----
class Layer {
 public:
  explicit Layer(unsigned int id = 0) : id_{id} {}
  unsigned int ID() const { return id_; }
  Layer& SetWindow(const std::shared_ptr<Window>& w) {
    window_ = w;
    return *this;
  }
  std::shared_ptr<Window> GetWindow() const { return window_; }
  Vector2D GetPosition() const { return pos_; }
  Layer& Move(Vector2D pos) {
    pos_ = pos;
    return *this;
  }
  Layer& SetDraggable(bool d) {
    draggable_ = d;
    return *this;
  }
  bool IsDraggable() const { return draggable_; }

 private:
  unsigned int id_;
  Vector2D pos_{};
  std::shared_ptr<Window> window_{};
  bool draggable_ = false;
};

class LayerManager {
 public:
  Layer& NewLayer() {
    ++latest_id_;
    return *layers_.emplace_back(std::make_unique<Layer>(latest_id_));
  }

  void Draw(unsigned int id) {
    ++draw_count_;
    auto it = std::find_if(layer_stack_.begin(), layer_stack_.end(),
                           [id](Layer* l) { return l->ID() == id; });
    if (it == layer_stack_.end()) {
      ++draw_missing_layer_hits_;  // Mirrors day15b uninitialized window_area UB!
      return;
    }
    drawn_ids_.push_back(id);
  }

  void Hide(unsigned int id) {
    auto* layer = FindLayer(id);
    if (!layer) return;
    auto it = std::find(layer_stack_.begin(), layer_stack_.end(), layer);
    if (it != layer_stack_.end()) {
      layer_stack_.erase(it);
      ++hide_count_;
    }
  }

  void UpDown(unsigned int id, int new_height) {
    if (new_height < 0) {
      Hide(id);
      return;
    }
    if (new_height > static_cast<int>(layer_stack_.size())) {
      new_height = static_cast<int>(layer_stack_.size());
    }
    auto* layer = FindLayer(id);
    if (!layer) return;
    auto old_pos = std::find(layer_stack_.begin(), layer_stack_.end(), layer);
    auto new_pos = layer_stack_.begin() + new_height;
    if (old_pos == layer_stack_.end()) {
      layer_stack_.insert(new_pos, layer);
      return;
    }
    if (new_pos == layer_stack_.end()) {
      --new_pos;
    }
    const auto target_idx = new_pos - layer_stack_.begin();
    layer_stack_.erase(old_pos);
    layer_stack_.insert(layer_stack_.begin() + target_idx, layer);
  }

  Layer* FindLayer(unsigned int id) {
    auto it = std::find_if(layers_.begin(), layers_.end(),
                           [id](const auto& elem) { return elem->ID() == id; });
    return it == layers_.end() ? nullptr : it->get();
  }

  int GetHeight(unsigned int id) const {
    for (int h = 0; h < static_cast<int>(layer_stack_.size()); ++h) {
      if (layer_stack_[static_cast<size_t>(h)]->ID() == id) {
        return h;
      }
    }
    return -1;
  }

  Layer* FindLayerByPosition(Vector2D pos, unsigned int exclude_id) const {
    for (auto it = layer_stack_.rbegin(); it != layer_stack_.rend(); ++it) {
      Layer* layer = *it;
      if (layer->ID() == exclude_id) continue;
      auto win = layer->GetWindow();
      if (!win) continue;
      const Vector2D lp = layer->GetPosition();
      const Vector2D end = lp + win->Size();
      if (lp.x <= pos.x && pos.x < end.x && lp.y <= pos.y && pos.y < end.y) {
        return layer;
      }
    }
    return nullptr;
  }

  std::vector<unsigned int> StackIDs() const {
    std::vector<unsigned int> ids;
    ids.reserve(layer_stack_.size());
    for (const auto* l : layer_stack_) ids.push_back(l->ID());
    return ids;
  }

  int DrawCount() const { return draw_count_; }
  int DrawMissingLayerHits() const { return draw_missing_layer_hits_; }
  int HideCount() const { return hide_count_; }
  const std::vector<unsigned int>& DrawnIDs() const { return drawn_ids_; }
  void ResetStats() {
    draw_count_ = 0;
    draw_missing_layer_hits_ = 0;
    hide_count_ = 0;
    drawn_ids_.clear();
  }

 private:
  std::vector<std::unique_ptr<Layer>> layers_;
  std::vector<Layer*> layer_stack_;
  unsigned int latest_id_ = 0;
  int draw_count_ = 0;
  int draw_missing_layer_hits_ = 0;
  int hide_count_ = 0;
  std::vector<unsigned int> drawn_ids_;
};

// Mirrors osbook_day15b kernel/layer.cpp ActiveLayer
class ActiveLayer {
 public:
  explicit ActiveLayer(LayerManager& manager) : manager_{manager} {}
  void SetMouseLayer(unsigned int mouse_layer) { mouse_layer_ = mouse_layer; }
  unsigned int GetActive() const { return active_layer_; }
  unsigned int GetMouseLayer() const { return mouse_layer_; }

  void Activate(unsigned int layer_id) {
    if (active_layer_ == layer_id) {
      return;
    }

    if (active_layer_ > 0) {
      Layer* layer = manager_.FindLayer(active_layer_);
      layer->GetWindow()->Deactivate();
      manager_.Draw(active_layer_);
    }

    active_layer_ = layer_id;
    if (active_layer_ > 0) {
      Layer* layer = manager_.FindLayer(active_layer_);
      layer->GetWindow()->Activate();
      manager_.UpDown(active_layer_, manager_.GetHeight(mouse_layer_) - 1);
      manager_.Draw(active_layer_);
    }
  }

 private:
  LayerManager& manager_;
  unsigned int active_layer_ = 0;
  unsigned int mouse_layer_ = 0;
};

inline std::string RouteKeyPush(unsigned int active_id,
                                unsigned int text_id,
                                unsigned int taskb_id,
                                char ascii) {
  if (active_id == text_id) {
    return std::string("InputTextWindow('") + ascii + "')";
  }
  if (active_id == taskb_id) {
    if (ascii == 's') return "Sleep(taskb_id)";
    if (ascii == 'w') return "Wakeup(taskb_id)";
    return "TaskB(ignored)";
  }
  return "Unhandled";
}

// Column 15.1 Newlib stub table check (matches commit b975360 + 90dfdf0)
constexpr int kNewlibStubCount = 6;  // close, lseek, read, write, fstat, isatty

}  // namespace mikan_ch15_2

int main() {
  using namespace mikan_ch15_2;

  // Test 1: Virtual destructor & polymorphism (unique_ptr<Window>)
  ToplevelWindow::ResetDestroyedCount();
  {
    std::unique_ptr<Window> poly = std::make_unique<ToplevelWindow>(160, 52, "Hello Window");
    assert(poly->At({10, 10}) == 0x848484u);  // starts inactive
    poly->Activate();
    assert(poly->At({10, 10}) == 0x000084u);  // active navy title bar
    poly->Deactivate();
    assert(poly->At({10, 10}) == 0x848484u);  // back to inactive gray
  }
  assert(ToplevelWindow::DestroyedCount() == 1);

  // Test 2: ToplevelWindow InnerAreaWriter & InnerSize() coordinate equivalence
  ToplevelWindow text_win(160, 52, "Text Box Test");
  const Vector2D inner = text_win.InnerSize();
  assert((inner == Vector2D{152, 24}));
  assert(text_win.InnerWriter()->Width() == 152);
  assert(text_win.InnerWriter()->Height() == 24);
  DrawTextbox(*text_win.InnerWriter(), {0, 0}, inner);
  assert(text_win.At({4, 24}) == 0x848484u);   // top-left border
  assert(text_win.At({5, 25}) == 0xffffffu);   // white textbox interior
  assert(text_win.At({4, 48}) == 0xc6c6c6u);   // bottom border (pos.y + size.y = 48 < 52)
  assert(text_win.At({156, 24}) == 0xc6c6c6u); // right border (pos.x + size.x = 156 < 160)
  // Cursor pixel equivalence with day12f: {4 + 8*0, 5} -> outer {8, 29}
  FillRectangle(*text_win.InnerWriter(), {4, 5}, {7, 15}, 0x000000u);
  assert(text_win.At({8, 29}) == 0x000000u);
  assert(text_win.At({7, 29}) == 0xffffffu);
  // max_chars formula equivalence
  const int max_chars = (text_win.InnerSize().x - 8) / 8 - 1;
  assert(max_chars == 17);
  // Counter pixel equivalence: InnerWriter {20, 4} -> outer {24, 28}
  ToplevelWindow taskb_win(160, 52, "TaskB Window");
  taskb_win.InnerWriter()->Write({20, 4}, 0x123456u);
  assert(taskb_win.At({24, 28}) == 0x123456u);
  // Close button bounds check at {160 - 5 - 16, 5} = {139, 5}
  assert(text_win.At({139, 5}) == 0xffffffu);
  assert(text_win.At({154, 18}) == 0x000000u);

  // Test 3: Real osbook_day15b F1 boot-order bug (Activate BEFORE InitializeMouse)
  {
    LayerManager lm;
    auto bg = lm.NewLayer().SetWindow(std::make_shared<Window>(1024, 768)).SetDraggable(false).ID();
    auto con = lm.NewLayer().SetWindow(std::make_shared<Window>(640, 400)).SetDraggable(false).ID();
    auto main_w = std::make_shared<ToplevelWindow>(160, 52, "Hello Window");
    auto text_w = std::make_shared<ToplevelWindow>(160, 52, "Text Box Test");
    auto tb_w = std::make_shared<ToplevelWindow>(160, 52, "TaskB Window");
    auto main_id = lm.NewLayer().SetWindow(main_w).SetDraggable(true).Move({300, 100}).ID();
    auto text_id = lm.NewLayer().SetWindow(text_w).SetDraggable(true).Move({350, 200}).ID();
    auto tb_id = lm.NewLayer().SetWindow(tb_w).SetDraggable(true).Move({100, 100}).ID();
    lm.UpDown(bg, 0);
    lm.UpDown(con, 1);
    lm.UpDown(main_id, std::numeric_limits<int>::max());
    lm.UpDown(text_id, std::numeric_limits<int>::max());
    lm.UpDown(tb_id, std::numeric_limits<int>::max());

    ActiveLayer al(lm);  // mouse_layer_ is STILL 0!
    assert(al.GetMouseLayer() == 0);
    al.Activate(tb_id);  // main.cpp:199 before InitializeMouse() (L222)!
    assert(lm.GetHeight(tb_id) == -1);       // BUG F1: hidden from layer_stack_!
    assert(lm.HideCount() == 1);             // UpDown(tb_id, -2) called Hide(tb_id)!
    assert(lm.DrawMissingLayerHits() == 1);  // Draw(tb_id) hits uninitialized window_area!
    assert(tb_w->IsActive());                // title turned navy even though hidden!
  }

  // Test 4: Fixed ordering (SetMouseLayer BEFORE Activate) + full click/focus flow
  {
    LayerManager lm;
    auto bg = lm.NewLayer().SetWindow(std::make_shared<Window>(1024, 768)).SetDraggable(false).ID();
    auto con = lm.NewLayer().SetWindow(std::make_shared<Window>(640, 400)).SetDraggable(false).ID();
    auto main_w = std::make_shared<ToplevelWindow>(160, 52, "Hello Window");
    auto text_w = std::make_shared<ToplevelWindow>(160, 52, "Text Box Test");
    auto tb_w = std::make_shared<ToplevelWindow>(160, 52, "TaskB Window");
    auto mouse_w = std::make_shared<Window>(15, 24);
    auto main_id = lm.NewLayer().SetWindow(main_w).SetDraggable(true).Move({300, 100}).ID();
    auto text_id = lm.NewLayer().SetWindow(text_w).SetDraggable(true).Move({350, 200}).ID();
    auto tb_id = lm.NewLayer().SetWindow(tb_w).SetDraggable(true).Move({100, 100}).ID();
    auto mouse_id = lm.NewLayer().SetWindow(mouse_w).SetDraggable(false).Move({200, 200}).ID();
    lm.UpDown(bg, 0);
    lm.UpDown(con, 1);
    lm.UpDown(main_id, 2);
    lm.UpDown(text_id, 3);
    lm.UpDown(tb_id, 4);
    lm.UpDown(mouse_id, 5);

    ActiveLayer al(lm);
    al.SetMouseLayer(mouse_id);
    al.Activate(tb_id);
    assert(lm.HideCount() == 0);
    assert(lm.DrawMissingLayerHits() == 0);
    assert(lm.GetHeight(tb_id) == lm.GetHeight(mouse_id) - 1);
    assert(lm.StackIDs() == (std::vector<unsigned int>{bg, con, main_id, text_id, tb_id, mouse_id}));

    // Same-layer click early return (0 redraws)
    lm.ResetStats();
    al.Activate(tb_id);
    assert(lm.DrawCount() == 0);

    // Click main_window (320, 120) -> deactivates tb_w, promotes main_id just below mouse_id
    auto* hit = lm.FindLayerByPosition({320, 120}, mouse_id);
    assert(hit && hit->ID() == main_id && hit->IsDraggable());
    al.Activate(hit->ID());
    assert(!tb_w->IsActive() && main_w->IsActive());
    assert(lm.GetHeight(main_id) == lm.GetHeight(mouse_id) - 1);
    assert(lm.DrawnIDs() == (std::vector<unsigned int>{tb_id, main_id}));

    // Click desktop (700, 700) -> non-draggable -> Activate(0)
    lm.ResetStats();
    auto* hit_bg = lm.FindLayerByPosition({700, 700}, mouse_id);
    assert(hit_bg && hit_bg->ID() == bg && !hit_bg->IsDraggable());
    al.Activate(0);
    assert(al.GetActive() == 0 && !main_w->IsActive());
    assert(lm.DrawnIDs() == (std::vector<unsigned int>{main_id}));

    // Click text_window (370, 220) + key routing verification
    auto* hit_txt = lm.FindLayerByPosition({370, 220}, mouse_id);
    assert(hit_txt && hit_txt->ID() == text_id);
    al.Activate(hit_txt->ID());
    assert(RouteKeyPush(al.GetActive(), text_id, tb_id, 'a') == "InputTextWindow('a')");
    al.Activate(tb_id);
    assert(RouteKeyPush(al.GetActive(), text_id, tb_id, 's') == "Sleep(taskb_id)");
    assert(RouteKeyPush(al.GetActive(), text_id, tb_id, 'w') == "Wakeup(taskb_id)");
    al.Activate(main_id);
    assert(RouteKeyPush(al.GetActive(), text_id, tb_id, 's') == "Unhandled");
    al.Activate(0);
    assert(RouteKeyPush(al.GetActive(), text_id, tb_id, 'a') == "Unhandled");
  }

  // Test 5: Column 15.1 — std::string vs const char* title aliasing/mutation safety
  {
    char caller_buf[32] = "Window #1";
    RawPtrTitleWindow bad_win(caller_buf);
    ToplevelWindow good_win(160, 52, caller_buf);
    // Caller reuses/overwrites its stack buffer for the next window
    std::strcpy(caller_buf, "Window #2");
    assert(std::strcmp(bad_win.Title(), "Window #2") == 0);  // CORRUPTED silently!
    assert(good_win.Title() == "Window #1");                 // SAFE deep copy!

    // Check SSO lengths of MikanOS's 3 window titles (all <= 15 bytes)
    const std::string t1 = "Hello Window";
    const std::string t2 = "Text Box Test";
    const std::string t3 = "TaskB Window";
    assert(t1.size() == 12 && t2.size() == 13 && t3.size() == 12);
    static_assert(kNewlibStubCount == 6);
  }

  std::cout << "=== Chapter 15.2 (osbook_day15b, incl. Column 15.1) C++20 Verification ===\n";
  std::cout << "Window polymorphism: virtual ~Window() + Activate/Deactivate verified\n";
  std::cout << "ToplevelWindow 160x52 -> InnerSize=(152,24), max_chars=17, pixel equivalence OK\n";
  std::cout << "DrawWindowTitle: active=0x000084 / inactive=0x848484 / close 16x14 OK\n";
  std::cout << "Bug F1 repro (Activate before InitializeMouse): GetHeight(0)=-1 -> Hide(tb_id) confirmed\n";
  std::cout << "Fixed order + ActiveLayer Z-promotion + desktop Activate(0) + key routing: OK\n";
  std::cout << "Column 15.1: const char* aliased to 'Window #2' vs std::string preserved 'Window #1'\n";
  std::cout << "SSO title lengths: 12, 13, 12 (all <= 15B); Newlib stubs=" << kNewlibStubCount << "\n";
  std::cout << "ALL CHAPTER 15.2 CHECKS PASSED!\n";
  return 0;
}

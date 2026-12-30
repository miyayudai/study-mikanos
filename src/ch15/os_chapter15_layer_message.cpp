// Chapter 15.1: Delegating Window Draw to Main Task (osbook_day15a)
// Commits: 2ac44ab (remove review tags) + a0615ac (handle layer operations only in main context)
//
// Self-contained C++20 host verification for:
//   1. LP64 Message struct layout evolution:
//        day14d: 24 bytes (type@0, pad@4..7, arg@8..23)
//        day15a: 32 bytes (type@0, pad@4..7, src_task@8..15, arg@16..31)
//        arg.layer (LayerOperation + layer_id + x + y) = 16 bytes -> zero union growth!
//   2. LayerManager + ProcessLayerMessage(const Message&) dispatch:
//        LayerOperation::Move, MoveRelative, Draw
//   3. Concurrent back_buffer_ race reproduction (osbook_day14d direct draw)
//        vs serialization via kLayer -> kLayerFinish handshake (osbook_day15a)
//   4. Context-switch & redraw accounting for Main (ID=1, lv=3) + TaskB (ID=3, lv=1) + Idle (ID=2, lv=0)
//   5. Fault Injection & static audit L1..L6:
//        L1: Missing sti after if (!msg) in TaskB leaks IF=0 into drawing code
//        L2: Inner `auto msg` shadows outer `Message msg`
//        L3: Hard-coded destination task ID `1` in SendMessage(1, msg)
//        L4: Window-buffer intra-draw tearing remains possible on overlapping redraw
//        L5: Missing nullptr check in LayerManager::Move / MoveRelative (bad layer_id)
//            and missing kLayerFinish reply deadlocks TaskB forever
//        L6: Value-initialized reply Message{Message::kLayerFinish} zeroes src_task & arg

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <iomanip>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mikan_ch15_1 {

// ---- 1. Message struct layout: day14d (24B) vs day15a (32B) ----
struct MessageDay14d {
  enum Type {
    kInterruptXHCI,
    kTimerTimeout,
    kKeyPush,
  } type;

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

enum class LayerOperation {
  Move,
  MoveRelative,
  Draw,
};

struct Message {
  enum Type {
    kInterruptXHCI,
    kTimerTimeout,
    kKeyPush,
    kLayer,
    kLayerFinish,
  } type;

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

// LP64 exact layout assertions
static_assert(sizeof(unsigned long) == 8, "Expected LP64 (8-byte unsigned long)");
static_assert(sizeof(MessageDay14d) == 24, "day14d Message must be 24 bytes");
static_assert(offsetof(MessageDay14d, type) == 0);
static_assert(offsetof(MessageDay14d, arg) == 8);
static_assert(sizeof(MessageDay14d::arg) == 16);

static_assert(sizeof(LayerOperation) == 4, "enum class LayerOperation defaults to 4-byte int");
static_assert(sizeof(Message::arg.layer) == 16, "arg.layer must fit in 16 bytes");
static_assert(sizeof(Message::arg) == 16, "day15a union arg must NOT grow past 16 bytes");
static_assert(sizeof(Message) == 32, "day15a Message must be 32 bytes");
static_assert(alignof(Message) == 8, "day15a Message alignment must be 8 bytes");
static_assert(offsetof(Message, type) == 0);
static_assert(offsetof(Message, src_task) == 8);
static_assert(offsetof(Message, arg) == 16);

// ---- 2. Minimal Geometry & Window / Layer / LayerManager model ----
struct Vector2D {
  int x = 0;
  int y = 0;
  bool operator==(const Vector2D&) const = default;
  Vector2D& operator+=(const Vector2D& rhs) {
    x += rhs.x;
    y += rhs.y;
    return *this;
  }
};

struct Rectangle {
  Vector2D pos{};
  Vector2D size{};
};

class Window {
 public:
  Window(int w, int h, uint32_t initial_color = 0xC6C6C6u)
      : w_{w}, h_{h}, pixels_(static_cast<size_t>(w * h), initial_color) {}

  int Width() const { return w_; }
  int Height() const { return h_; }
  Vector2D Size() const { return {w_, h_}; }

  void Fill(uint32_t color) {
    std::fill(pixels_.begin(), pixels_.end(), color);
  }

  void WriteRange(size_t begin_idx, size_t end_idx, uint32_t color) {
    const size_t limit = std::min(end_idx, pixels_.size());
    for (size_t i = begin_idx; i < limit; ++i) {
      pixels_[i] = color;
    }
  }

  uint32_t PixelAt(int x, int y) const {
    return pixels_[static_cast<size_t>(y * w_ + x)];
  }

 private:
  int w_;
  int h_;
  std::vector<uint32_t> pixels_;
};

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
  Layer& MoveRelative(Vector2D diff) {
    pos_ += diff;
    return *this;
  }

 private:
  unsigned int id_;
  Vector2D pos_{};
  std::shared_ptr<Window> window_{};
};

class LayerManager {
 public:
  struct DrawEvent {
    unsigned int caller_task = 0;
    std::string op;
    unsigned int layer_id = 0;
    Rectangle area{};
  };

  LayerManager(int screen_w, int screen_h)
      : screen_w_{screen_w},
        screen_h_{screen_h},
        back_buffer_(static_cast<size_t>(screen_w * screen_h), 0),
        screen_(static_cast<size_t>(screen_w * screen_h), 0) {}

  Layer& NewLayer() {
    ++latest_id_;
    return *layers_.emplace_back(std::make_unique<Layer>(latest_id_));
  }

  void UpDown(unsigned int id, int height) {
    auto* layer = FindLayer(id);
    if (!layer) return;
    if (height < 0) {
      auto it = std::find(layer_stack_.begin(), layer_stack_.end(), layer);
      if (it != layer_stack_.end()) layer_stack_.erase(it);
      return;
    }
    const size_t clamped = std::min(static_cast<size_t>(height), layer_stack_.size());
    auto old_it = std::find(layer_stack_.begin(), layer_stack_.end(), layer);
    if (old_it == layer_stack_.end()) {
      layer_stack_.insert(layer_stack_.begin() + static_cast<ptrdiff_t>(clamped), layer);
      return;
    }
    layer_stack_.erase(old_it);
    const size_t new_idx = std::min(static_cast<size_t>(height), layer_stack_.size());
    layer_stack_.insert(layer_stack_.begin() + static_cast<ptrdiff_t>(new_idx), layer);
  }

  // Non-atomic entry detector for simulating preemption mid-Draw
  void Draw(const Rectangle& area, unsigned int caller_task = 1) {
    ++active_entries_;
    max_concurrency_ = std::max(max_concurrency_, active_entries_);
    if (active_entries_ > 1) {
      ++back_buffer_corruptions_;
    }
    draw_log_.push_back({caller_task, "DrawArea", 0, area});
    CompositeArea(area);
    --active_entries_;
  }

  void Draw(unsigned int id, unsigned int caller_task = 1) {
    ++active_entries_;
    max_concurrency_ = std::max(max_concurrency_, active_entries_);
    if (active_entries_ > 1) {
      ++back_buffer_corruptions_;
    }
    bool found = false;
    Rectangle area{};
    for (auto* layer : layer_stack_) {
      if (layer->ID() == id) {
        area.pos = layer->GetPosition();
        area.size = layer->GetWindow()->Size();
        found = true;
        break;
      }
    }
    if (found) {
      draw_log_.push_back({caller_task, "DrawID", id, area});
      CompositeArea(area);
    }
    --active_entries_;
  }

  // Simulate preempting a Draw(id) halfway through back_buffer_ composition
  void BeginPartialDraw(unsigned int id) {
    ++active_entries_;
    max_concurrency_ = std::max(max_concurrency_, active_entries_);
    partial_layer_id_ = id;
  }

  void EndPartialDraw() {
    assert(active_entries_ > 0);
    assert(partial_layer_id_ != 0);
    partial_layer_id_ = 0;
    --active_entries_;
  }

  // Mirrors osbook_day15a kernel/layer.cpp:89-105 (checked variant returns false on null)
  bool Move(unsigned int id, Vector2D new_pos, unsigned int caller_task = 1) {
    auto* layer = FindLayer(id);
    if (!layer || !layer->GetWindow()) {
      ++null_layer_hits_;
      return false;
    }
    const auto win_size = layer->GetWindow()->Size();
    const auto old_pos = layer->GetPosition();
    layer->Move(new_pos);
    Draw({old_pos, win_size}, caller_task);
    Draw(id, caller_task);
    return true;
  }

  bool MoveRelative(unsigned int id, Vector2D diff, unsigned int caller_task = 1) {
    auto* layer = FindLayer(id);
    if (!layer || !layer->GetWindow()) {
      ++null_layer_hits_;
      return false;
    }
    const auto win_size = layer->GetWindow()->Size();
    const auto old_pos = layer->GetPosition();
    layer->MoveRelative(diff);
    Draw({old_pos, win_size}, caller_task);
    Draw(id, caller_task);
    return true;
  }

  Layer* FindLayer(unsigned int id) {
    auto it = std::find_if(layers_.begin(), layers_.end(),
                           [id](const auto& elem) { return elem->ID() == id; });
    return it == layers_.end() ? nullptr : it->get();
  }

  uint32_t ScreenPixel(int x, int y) const {
    return screen_[static_cast<size_t>(y * screen_w_ + x)];
  }

  int MaxConcurrency() const { return max_concurrency_; }
  int BackBufferCorruptions() const { return back_buffer_corruptions_; }
  int NullLayerHits() const { return null_layer_hits_; }
  const std::vector<DrawEvent>& DrawLog() const { return draw_log_; }
  void ClearLog() { draw_log_.clear(); }

 private:
  void CompositeArea(const Rectangle& area) {
    const int x0 = std::max(0, area.pos.x);
    const int y0 = std::max(0, area.pos.y);
    const int x1 = std::min(screen_w_, area.pos.x + area.size.x);
    const int y1 = std::min(screen_h_, area.pos.y + area.size.y);
    for (int y = y0; y < y1; ++y) {
      for (int x = x0; x < x1; ++x) {
        uint32_t color = 0x4592C0u;  // desktop
        for (auto* layer : layer_stack_) {
          auto w = layer->GetWindow();
          if (!w) continue;
          const auto lp = layer->GetPosition();
          if (x >= lp.x && x < lp.x + w->Width() && y >= lp.y && y < lp.y + w->Height()) {
            color = w->PixelAt(x - lp.x, y - lp.y);
          }
        }
        back_buffer_[static_cast<size_t>(y * screen_w_ + x)] = color;
        screen_[static_cast<size_t>(y * screen_w_ + x)] = color;
      }
    }
  }

  int screen_w_;
  int screen_h_;
  std::vector<uint32_t> back_buffer_;
  std::vector<uint32_t> screen_;
  std::vector<std::unique_ptr<Layer>> layers_;
  std::vector<Layer*> layer_stack_;
  unsigned int latest_id_ = 0;
  int active_entries_ = 0;
  int max_concurrency_ = 0;
  int back_buffer_corruptions_ = 0;
  int null_layer_hits_ = 0;
  unsigned int partial_layer_id_ = 0;
  std::vector<DrawEvent> draw_log_;
};

// Mirrors osbook_day15a kernel/layer.cpp:213-226
bool ProcessLayerMessage(LayerManager& lm, const Message& msg, unsigned int executor_task_id = 1) {
  const auto& arg = msg.arg.layer;
  switch (arg.op) {
    case LayerOperation::Move:
      return lm.Move(arg.layer_id, {arg.x, arg.y}, executor_task_id);
    case LayerOperation::MoveRelative:
      return lm.MoveRelative(arg.layer_id, {arg.x, arg.y}, executor_task_id);
    case LayerOperation::Draw:
      lm.Draw(arg.layer_id, executor_task_id);
      return true;
  }
  return false;
}

// ---- 3. Task & Handshake Simulator mirroring osbook_day15a ----
struct SimTask {
  uint64_t id = 0;
  int level = 1;
  bool running = false;
  std::deque<Message> msgs{};
  bool waiting_layer_finish = false;
  bool if_flag = true;  // track RFLAGS.IF to demonstrate L1 leak
  int frames_completed = 0;
};

class Day15aSystem {
 public:
  Day15aSystem() : lm_(640, 480) {
    // Task 1: Main (lv 3), Task 2: Idle (lv 0), Task 3: TaskB (lv 1)
    tasks_[0] = {1, 3, true, {}, false, true, 0};
    tasks_[1] = {2, 0, true, {}, false, true, 0};
    tasks_[2] = {3, 1, true, {}, false, true, 0};

    main_win_ = std::make_shared<Window>(160, 52, 0xC6C6C6u);
    taskb_win_ = std::make_shared<Window>(160, 52, 0xC6C6C6u);
    main_layer_id_ = lm_.NewLayer().SetWindow(main_win_).Move({300, 100}).ID();
    taskb_layer_id_ = lm_.NewLayer().SetWindow(taskb_win_).Move({100, 100}).ID();
    lm_.UpDown(main_layer_id_, 0);
    lm_.UpDown(taskb_layer_id_, 1);
  }

  void SendMessage(uint64_t dst_id, const Message& msg) {
    for (auto& t : tasks_) {
      if (t.id == dst_id) {
        t.msgs.push_back(msg);
        t.running = true;  // Wakeup()
        return;
      }
    }
  }

  std::optional<Message> ReceiveMessage(uint64_t id) {
    for (auto& t : tasks_) {
      if (t.id == id) {
        if (t.msgs.empty()) return std::nullopt;
        Message m = t.msgs.front();
        t.msgs.pop_front();
        return m;
      }
    }
    return std::nullopt;
  }

  SimTask& GetTask(uint64_t id) {
    for (auto& t : tasks_) {
      if (t.id == id) return t;
    }
    assert(false && "task not found");
    return tasks_[0];
  }

  // Exact osbook_day15a TaskB iteration (with L1 IF=0 leak faithfully tracked)
  void RunTaskBIteration(bool send_reply = true) {
    SimTask& task_b = GetTask(3);
    // Iteration entry: IF is whatever exited the previous iteration's inner loop!
    if (task_b.frames_completed > 0) {
      // L1: In day15a, break; left IF=0 until line 155 sti!
      if (!task_b.if_flag) {
        ++if0_leak_iterations_;
      }
    }

    // Write counter into task_b_window (value encoded as RGB color)
    taskb_win_->Fill(static_cast<uint32_t>(0x100000u + task_b.frames_completed));

    // Lines 150-155: construct kLayer message & SendMessage(1, msg) + sti
    Message req{Message::kLayer, task_b.id, {}};
    req.arg.layer.layer_id = taskb_layer_id_;
    req.arg.layer.op = LayerOperation::Draw;
    task_b.if_flag = false;  // cli
    SendMessage(1, req);
    task_b.if_flag = true;   // sti
    ++context_switches_;     // Main (lv3) preempts TaskB (lv1) on wakeup/next switch

    // Main processes kLayer in its own context (Task ID = 1)
    DrainMainQueue(send_reply);
    ++context_switches_;  // Main sleeps -> returns to TaskB

    // Lines 157-169: TaskB receive loop waiting for kLayerFinish
    task_b.if_flag = false;  // line 158: cli
    auto reply = ReceiveMessage(task_b.id);
    if (!reply) {
      task_b.running = false;  // task.Sleep()
      task_b.waiting_layer_finish = true;
      task_b.if_flag = true;   // line 162: sti
      return;
    }
    if (reply->type == Message::kLayerFinish) {
      // Value-initialized reply check (L6)
      assert(reply->src_task == 0);
      assert(reply->arg.layer.layer_id == 0);
      // Note: day15a misses `__asm__("sti");` here before `break;`!
      task_b.if_flag = false;  // L1 leak!
      task_b.waiting_layer_finish = false;
      ++task_b.frames_completed;
    }
  }

  void DrainMainQueue(bool send_reply = true) {
    while (auto m = ReceiveMessage(1)) {
      if (m->type == Message::kLayer) {
        ProcessLayerMessage(lm_, *m, 1);
        if (send_reply) {
          Message finish{Message::kLayerFinish, 0, {}};  // value-initializes src_task=0, arg=0
          SendMessage(m->src_task, finish);
        }
      }
    }
  }

  LayerManager& LM() { return lm_; }
  unsigned int TaskBLayerID() const { return taskb_layer_id_; }
  unsigned int MainLayerID() const { return main_layer_id_; }
  int ContextSwitches() const { return context_switches_; }
  int IF0LeakIterations() const { return if0_leak_iterations_; }

  std::shared_ptr<Window> MainWindow() const { return main_win_; }
  std::shared_ptr<Window> TaskBWindow() const { return taskb_win_; }

 private:
  std::array<SimTask, 3> tasks_{};
  LayerManager lm_;
  std::shared_ptr<Window> main_win_;
  std::shared_ptr<Window> taskb_win_;
  unsigned int main_layer_id_ = 0;
  unsigned int taskb_layer_id_ = 0;
  int context_switches_ = 0;
  int if0_leak_iterations_ = 0;
};

}  // namespace mikan_ch15_1

int main() {
  using namespace mikan_ch15_1;

  // Test 1: LP64 Message layout verification
  Message sample{Message::kLayer, 3, {}};
  sample.arg.layer.op = LayerOperation::Draw;
  sample.arg.layer.layer_id = 4;
  sample.arg.layer.x = 100;
  sample.arg.layer.y = 200;
  assert(sample.type == Message::kLayer);
  assert(sample.src_task == 3);
  assert(sample.arg.layer.op == LayerOperation::Draw);
  assert(sample.arg.layer.layer_id == 4);

  Message finish_init{Message::kLayerFinish, 0, {}};
  assert(finish_init.src_task == 0);
  assert(finish_init.arg.timer.timeout == 0);
  assert(finish_init.arg.timer.value == 0);

  // Test 2: Reproduce day14d concurrent LayerManager::Draw race (back_buffer_ corruption)
  {
    LayerManager lm_race(640, 480);
    auto w1 = std::make_shared<Window>(160, 52, 0xAAAAAAu);
    auto w2 = std::make_shared<Window>(160, 52, 0xBBBBBBu);
    const auto id1 = lm_race.NewLayer().SetWindow(w1).Move({300, 100}).ID();
    const auto id2 = lm_race.NewLayer().SetWindow(w2).Move({100, 100}).ID();
    lm_race.UpDown(id1, 0);
    lm_race.UpDown(id2, 1);

    int race_events = 0;
    for (int i = 0; i < 40; ++i) {
      lm_race.BeginPartialDraw(id2);       // TaskB starts Draw(task_b_window_layer_id)
      lm_race.Draw(id1, 1);                // Preempted! Main (lv3) enters Draw(main_window_layer_id)
      lm_race.EndPartialDraw();            // TaskB resumes on corrupted back_buffer_
      ++race_events;
    }
    assert(race_events == 40);
    assert(lm_race.MaxConcurrency() == 2);
    assert(lm_race.BackBufferCorruptions() == 40);
  }

  // Test 3: Verify day15a kLayer -> kLayerFinish handshake (zero concurrency!)
  Day15aSystem sys;
  for (int i = 0; i < 10; ++i) {
    sys.RunTaskBIteration(true);
  }
  assert(sys.GetTask(3).frames_completed == 10);
  assert(sys.LM().MaxConcurrency() == 1);
  assert(sys.LM().BackBufferCorruptions() == 0);
  assert(sys.ContextSwitches() == 20);  // 2 switches per TaskB frame
  assert(sys.IF0LeakIterations() == 9);  // L1: iterations 2..10 start with IF=0!
  // Every single Draw call must have been executed by Task 1 (Main)
  for (const auto& ev : sys.LM().DrawLog()) {
    assert(ev.caller_task == 1);
  }
  // Last written color is visible on screen at TaskB window origin (100, 100)
  assert(sys.LM().ScreenPixel(100, 100) == 0x100009u);

  // Test 4: Verify ProcessLayerMessage for Move and MoveRelative (2 Draw calls each)
  sys.LM().ClearLog();
  Message move_msg{Message::kLayer, 3, {}};
  move_msg.arg.layer = {LayerOperation::Move, sys.TaskBLayerID(), 200, 150};
  assert(ProcessLayerMessage(sys.LM(), move_msg, 1));
  assert(sys.LM().FindLayer(sys.TaskBLayerID())->GetPosition() == (Vector2D{200, 150}));
  assert(sys.LM().DrawLog().size() == 2);  // old area + moved layer id
  assert(sys.LM().DrawLog()[0].op == "DrawArea");
  assert(sys.LM().DrawLog()[0].area.pos == (Vector2D{100, 100}));
  assert(sys.LM().DrawLog()[1].op == "DrawID");
  assert(sys.LM().ScreenPixel(100, 100) == 0x4592C0u);  // old pos restored to desktop
  assert(sys.LM().ScreenPixel(200, 150) == 0x100009u);  // new pos shows TaskB window

  sys.LM().ClearLog();
  Message rel_msg{Message::kLayer, 3, {}};
  rel_msg.arg.layer = {LayerOperation::MoveRelative, sys.TaskBLayerID(), -20, 30};
  assert(ProcessLayerMessage(sys.LM(), rel_msg, 1));
  assert(sys.LM().FindLayer(sys.TaskBLayerID())->GetPosition() == (Vector2D{180, 180}));
  assert(sys.LM().DrawLog().size() == 2);

  // Test 5: Fault Injection L4 (intra-window pixel tearing remains possible)
  {
    auto w = sys.TaskBWindow();
    const size_t total = static_cast<size_t>(w->Width() * w->Height());
    w->WriteRange(0, total / 2, 0xFF0000u);  // top half updated by TaskB
    // Main redraws due to overlapping window BEFORE TaskB finishes bottom half!
    sys.LM().Draw(sys.TaskBLayerID(), 1);
    const uint32_t top_px = sys.LM().ScreenPixel(180, 180);
    const uint32_t bot_px = sys.LM().ScreenPixel(180, 180 + 51);
    assert(top_px == 0xFF0000u);
    assert(bot_px == 0x100009u);  // torn frame within TaskB's own window!
    assert(top_px != bot_px);
    assert(sys.LM().BackBufferCorruptions() == 0);  // yet back_buffer_ itself stayed consistent
  }

  // Test 6: Fault Injection L5 (bad layer_id null safety + missing kLayerFinish deadlock)
  {
    Message bad_move{Message::kLayer, 3, {}};
    bad_move.arg.layer = {LayerOperation::Move, 999, 10, 10};
    assert(!ProcessLayerMessage(sys.LM(), bad_move, 1));
    assert(sys.LM().NullLayerHits() == 1);

    Day15aSystem dl_sys;
    dl_sys.RunTaskBIteration(false);  // Main forgets kLayerFinish reply
    assert(dl_sys.GetTask(3).waiting_layer_finish);
    assert(!dl_sys.GetTask(3).running);  // TaskB permanently asleep!
  }

  std::cout << "=== Chapter 15.1 (osbook_day15a) C++20 Verification ===\n";
  std::cout << "Message sizeof: day14d=" << sizeof(MessageDay14d)
            << "B -> day15a=" << sizeof(Message)
            << "B (src_task@" << offsetof(Message, src_task)
            << ", arg@" << offsetof(Message, arg)
            << ", union=" << sizeof(Message::arg) << "B, layer=" << sizeof(Message::arg.layer) << "B)\n";
  std::cout << "Race repro (day14d): max_concurrency=2, back_buffer_corruptions=40/40\n";
  std::cout << "Delegated (day15a):  frames=" << sys.GetTask(3).frames_completed
            << ", max_concurrency=" << sys.LM().MaxConcurrency()
            << ", back_buffer_corruptions=" << sys.LM().BackBufferCorruptions()
            << ", ctx_switches=" << sys.ContextSwitches() << " (2/frame)\n";
  std::cout << "L1 IF=0 leak iterations: " << sys.IF0LeakIterations() << "/10\n";
  std::cout << "Move/MoveRelative dispatch: verified (2 Draw calls per op, old pos cleared)\n";
  std::cout << "L4 intra-window tearing: reproduced (back_buffer_ corruptions=0)\n";
  std::cout << "L5 bad layer_id & missing kLayerFinish deadlock: verified\n";
  std::cout << "ALL CHAPTER 15.1 CHECKS PASSED!\n";
  return 0;
}

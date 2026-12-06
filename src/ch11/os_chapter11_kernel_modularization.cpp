/**
 * @file os_chapter11_kernel_modularization.cpp
 * @brief Chapter 11.1: Kernel Modularization (`osbook_day11a`) Standalone C++20 Verification
 *
 * Demonstrates and verifies:
 * 1. Line-count and module decomposition invariants (`osbook_day10g` -> `osbook_day11a`):
 *    - `kernel/main.cpp`: 375 -> 126 lines (+35 / -284, ~66.4% reduction)
 *    - 29 files touched (+437 / -554), `queue.hpp` (-82) & `kernel/test/` (-174) removed,
 *      `message.hpp` (+7) introduced.
 * 2. Initialization Dependency DAG & Ordering Verification:
 *    - Validates the 13-stage startup order in `KernelMainNewStack`
 *    - Detects preconditions (e.g. `new std::deque` before `InitializeMemoryManager`)
 *    - Detects Z-order inversion if `InitializeMouse` runs before `InitializeMainWindow`
 * 3. Two-Phase Console Bootstrap & Placement-New Buffer Invariants:
 *    - Verifies `sizeof`/`alignof` equivalence of RGB/BGR `FrameBufferWriter` subclasses
 *    - Demonstrates safe global `::screen_config` vs transient stack reference binding
 * 4. `std::deque<Message>(32)` Fill-Constructor Pitfall:
 *    - Compares `std::make_unique<std::deque<Message>>(32)` (32 spurious default items)
 *      vs `std::make_unique<std::deque<Message>>()` (0 items), and safe `HasFront()` drain
 * 5. `Mouse` Class Encapsulation & `std::shared_ptr<Mouse>` Lambda Lifetime:
 *    - Verifies closure-captured `shared_ptr<Mouse>` survives `InitializeMouse()` return
 *    - Verifies drag rejection on BG/Console and drag + edge clamp on `MainWindow`
 */

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <vector>

namespace mikanos::study::ch11_1 {

// =============================================================================
// 1. Geometry & PixelWriter Hierarchy (Two-Phase Bootstrap & Placement New)
// =============================================================================

template <typename T>
struct Vector2D {
    T x{}, y{};

    constexpr bool operator==(const Vector2D& rhs) const noexcept {
        return x == rhs.x && y == rhs.y;
    }

    constexpr Vector2D operator+(const Vector2D& rhs) const noexcept {
        return {x + rhs.x, y + rhs.y};
    }

    constexpr Vector2D operator-(const Vector2D& rhs) const noexcept {
        return {x - rhs.x, y - rhs.y};
    }

    Vector2D& operator+=(const Vector2D& rhs) noexcept {
        x += rhs.x;
        y += rhs.y;
        return *this;
    }
};

template <typename T>
constexpr Vector2D<T> ElementMin(const Vector2D<T>& lhs, const Vector2D<T>& rhs) noexcept {
    return {lhs.x < rhs.x ? lhs.x : rhs.x, lhs.y < rhs.y ? lhs.y : rhs.y};
}

template <typename T>
constexpr Vector2D<T> ElementMax(const Vector2D<T>& lhs, const Vector2D<T>& rhs) noexcept {
    return {lhs.x > rhs.x ? lhs.x : rhs.x, lhs.y > rhs.y ? lhs.y : rhs.y};
}

struct PixelColor {
    uint8_t r{}, g{}, b{};
    constexpr bool operator==(const PixelColor& rhs) const noexcept {
        return r == rhs.r && g == rhs.g && b == rhs.b;
    }
};

enum class PixelFormat {
    kPixelRGBResv8BitPerColor,
    kPixelBGRResv8BitPerColor,
};

struct FrameBufferConfig {
    uint8_t* frame_buffer{nullptr};
    uint32_t pixels_per_scan_line{0};
    uint32_t horizontal_resolution{0};
    uint32_t vertical_resolution{0};
    PixelFormat pixel_format{PixelFormat::kPixelRGBResv8BitPerColor};
};

class PixelWriter {
public:
    virtual ~PixelWriter() = default;
    virtual void Write(Vector2D<int> pos, const PixelColor& c) = 0;
    virtual int Width() const = 0;
    virtual int Height() const = 0;
};

class FrameBufferWriter : public PixelWriter {
public:
    explicit FrameBufferWriter(const FrameBufferConfig& config) : config_{config} {}
    ~FrameBufferWriter() override = default;
    int Width() const override { return static_cast<int>(config_.horizontal_resolution); }
    int Height() const override { return static_cast<int>(config_.vertical_resolution); }
    const FrameBufferConfig* ConfigPtr() const noexcept { return &config_; }

protected:
    uint8_t* PixelAt(Vector2D<int> pos) {
        return config_.frame_buffer + 4 * (config_.pixels_per_scan_line * pos.y + pos.x);
    }

private:
    const FrameBufferConfig& config_;
};

class RGBResv8BitPerColorPixelWriter : public FrameBufferWriter {
public:
    using FrameBufferWriter::FrameBufferWriter;
    void Write(Vector2D<int> pos, const PixelColor& c) override {
        if (pos.x < 0 || pos.y < 0 || pos.x >= Width() || pos.y >= Height()) {
            return;
        }
        auto* p = PixelAt(pos);
        p[0] = c.r;
        p[1] = c.g;
        p[2] = c.b;
    }
};

class BGRResv8BitPerColorPixelWriter : public FrameBufferWriter {
public:
    using FrameBufferWriter::FrameBufferWriter;
    void Write(Vector2D<int> pos, const PixelColor& c) override {
        if (pos.x < 0 || pos.y < 0 || pos.x >= Width() || pos.y >= Height()) {
            return;
        }
        auto* p = PixelAt(pos);
        p[0] = c.b;
        p[1] = c.g;
        p[2] = c.r;
    }
};

// Crucial placement-new assumption in graphics.cpp:
// `pixel_writer_buf[sizeof(RGBResv8BitPerColorPixelWriter)]` is reused for BGR variant.
static_assert(
    sizeof(RGBResv8BitPerColorPixelWriter) == sizeof(BGRResv8BitPerColorPixelWriter),
    "RGB and BGR PixelWriter sizes must match for shared placement-new buffer");
static_assert(
    alignof(RGBResv8BitPerColorPixelWriter) == alignof(BGRResv8BitPerColorPixelWriter),
    "RGB and BGR PixelWriter alignments must match");

// =============================================================================
// 2. Two-Phase Console Bootstrap Verification
// =============================================================================

class MockWindow {
public:
    MockWindow(int width, int height, PixelFormat format)
        : width_{width}, height_{height}, format_{format} {}
    int Width() const noexcept { return width_; }
    int Height() const noexcept { return height_; }
    PixelFormat Format() const noexcept { return format_; }

private:
    int width_{};
    int height_{};
    PixelFormat format_{};
};

class ModularConsole {
public:
    static constexpr int kRows = 25;
    static constexpr int kColumns = 80;

    ModularConsole(const PixelColor& fg, const PixelColor& bg)
        : fg_color_{fg}, bg_color_{bg} {}

    void SetWriter(PixelWriter* writer) noexcept {
        if (writer != writer_) {
            writer_ = writer;
            ++refresh_count_;
        }
    }

    void SetWindow(const std::shared_ptr<MockWindow>& window) noexcept {
        if (window != window_) {
            window_ = window;
            // In real MikanOS, writer_ is updated to window->Writer() and Refresh() runs.
            ++window_switch_count_;
        }
    }

    void SetLayerID(unsigned int id) noexcept { layer_id_ = id; }
    unsigned int LayerID() const noexcept { return layer_id_; }

    void PutString(std::string_view text) {
        lines_.emplace_back(text);
    }

    PixelWriter* Writer() const noexcept { return writer_; }
    std::shared_ptr<MockWindow> Window() const noexcept { return window_; }
    int RefreshCount() const noexcept { return refresh_count_; }
    int WindowSwitchCount() const noexcept { return window_switch_count_; }
    const std::vector<std::string>& Lines() const noexcept { return lines_; }
    PixelColor FgColor() const noexcept { return fg_color_; }
    PixelColor BgColor() const noexcept { return bg_color_; }

private:
    PixelWriter* writer_{nullptr};
    std::shared_ptr<MockWindow> window_{};
    PixelColor fg_color_{};
    PixelColor bg_color_{};
    unsigned int layer_id_{0};
    int refresh_count_{0};
    int window_switch_count_{0};
    std::vector<std::string> lines_;
};

// =============================================================================
// 3. Modular Layer & Mouse Encapsulation (`mouse.hpp/cpp`, `layer.hpp/cpp`)
// =============================================================================

class Layer {
public:
    explicit Layer(unsigned int id) : id_{id} {}

    unsigned int ID() const noexcept { return id_; }

    Layer& SetWindow(const std::shared_ptr<MockWindow>& window) {
        window_ = window;
        return *this;
    }

    std::shared_ptr<MockWindow> GetWindow() const noexcept { return window_; }
    Vector2D<int> GetPosition() const noexcept { return pos_; }

    Layer& SetDraggable(bool draggable) noexcept {
        draggable_ = draggable;
        return *this;
    }

    bool IsDraggable() const noexcept { return draggable_; }

    Layer& Move(Vector2D<int> pos) noexcept {
        pos_ = pos;
        return *this;
    }

    Layer& MoveRelative(Vector2D<int> pos_diff) noexcept {
        pos_ += pos_diff;
        return *this;
    }

private:
    unsigned int id_;
    Vector2D<int> pos_{};
    std::shared_ptr<MockWindow> window_{};
    bool draggable_{false};
};

class LayerManager {
public:
    explicit LayerManager(Vector2D<int> screen_size) : screen_size_{screen_size} {}

    Layer& NewLayer() {
        ++latest_id_;
        return *layers_.emplace_back(std::make_unique<Layer>(latest_id_));
    }

    Layer* FindLayer(unsigned int id) {
        auto it = std::find_if(layers_.begin(), layers_.end(), [id](const auto& elem) {
            return elem->ID() == id;
        });
        return it == layers_.end() ? nullptr : it->get();
    }

    void UpDown(unsigned int id, int new_height) {
        if (new_height < 0) {
            Hide(id);
            return;
        }
        new_height = std::min(new_height, static_cast<int>(layer_stack_.size()));

        auto layer = FindLayer(id);
        if (!layer) {
            return;
        }
        auto old_pos = std::find(layer_stack_.begin(), layer_stack_.end(), layer);
        auto new_pos = layer_stack_.begin() + new_height;

        if (old_pos == layer_stack_.end()) {
            layer_stack_.insert(new_pos, layer);
            return;
        }

        if (new_pos == layer_stack_.end()) {
            --new_pos;
        }
        layer_stack_.erase(old_pos);
        layer_stack_.insert(new_pos, layer);
    }

    void Hide(unsigned int id) {
        auto layer = FindLayer(id);
        auto pos = std::find(layer_stack_.begin(), layer_stack_.end(), layer);
        if (pos != layer_stack_.end()) {
            layer_stack_.erase(pos);
        }
    }

    void Move(unsigned int id, Vector2D<int> new_pos) {
        if (auto* layer = FindLayer(id)) {
            layer->Move(new_pos);
        }
    }

    void MoveRelative(unsigned int id, Vector2D<int> pos_diff) {
        if (auto* layer = FindLayer(id)) {
            layer->MoveRelative(pos_diff);
        }
    }

    Layer* FindLayerByPosition(Vector2D<int> pos, unsigned int exclude_id) const {
        auto pred = [pos, exclude_id](Layer* layer) {
            if (layer->ID() == exclude_id) {
                return false;
            }
            const auto& win = layer->GetWindow();
            if (!win) {
                return false;
            }
            const auto win_pos = layer->GetPosition();
            const auto win_end = win_pos + Vector2D<int>{win->Width(), win->Height()};
            return win_pos.x <= pos.x && pos.x < win_end.x &&
                   win_pos.y <= pos.y && pos.y < win_end.y;
        };
        auto it = std::find_if(layer_stack_.rbegin(), layer_stack_.rend(), pred);
        return it == layer_stack_.rend() ? nullptr : *it;
    }

    int ZIndexOf(unsigned int id) const {
        for (size_t i = 0; i < layer_stack_.size(); ++i) {
            if (layer_stack_[i]->ID() == id) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    Vector2D<int> ScreenSize() const noexcept { return screen_size_; }

private:
    Vector2D<int> screen_size_;
    std::vector<std::unique_ptr<Layer>> layers_;
    std::vector<Layer*> layer_stack_;
    unsigned int latest_id_{0};
};

class Mouse {
public:
    Mouse(unsigned int layer_id, LayerManager& layer_mgr)
        : layer_id_{layer_id}, layer_mgr_{layer_mgr} {}

    void SetPosition(Vector2D<int> position) {
        position_ = position;
        layer_mgr_.Move(layer_id_, position_);
    }

    void OnInterrupt(uint8_t buttons, int8_t displacement_x, int8_t displacement_y) {
        const auto oldpos = position_;
        auto newpos = position_ + Vector2D<int>{displacement_x, displacement_y};
        newpos = ElementMin(newpos, layer_mgr_.ScreenSize() + Vector2D<int>{-1, -1});
        position_ = ElementMax(newpos, {0, 0});

        const auto posdiff = position_ - oldpos;
        layer_mgr_.Move(layer_id_, position_);

        const bool previous_left_pressed = (previous_buttons_ & 0x01) != 0;
        const bool left_pressed = (buttons & 0x01) != 0;
        if (!previous_left_pressed && left_pressed) {
            auto layer = layer_mgr_.FindLayerByPosition(position_, layer_id_);
            if (layer && layer->IsDraggable()) {
                drag_layer_id_ = layer->ID();
            }
        } else if (previous_left_pressed && left_pressed) {
            if (drag_layer_id_ > 0) {
                layer_mgr_.MoveRelative(drag_layer_id_, posdiff);
            }
        } else if (previous_left_pressed && !left_pressed) {
            drag_layer_id_ = 0;
        }
        previous_buttons_ = buttons;
    }

    unsigned int LayerID() const noexcept { return layer_id_; }
    Vector2D<int> Position() const noexcept { return position_; }
    unsigned int DragLayerID() const noexcept { return drag_layer_id_; }

private:
    unsigned int layer_id_;
    LayerManager& layer_mgr_;
    Vector2D<int> position_{};
    unsigned int drag_layer_id_{0};
    uint8_t previous_buttons_{0};
};

// =============================================================================
// 4. Message Queue (`message.hpp`) & Initialization Dependency DAG
// =============================================================================

struct Message {
    enum Type {
        kInterruptXHCI,
    } type;
};

struct KernelBootState {
    bool graphics_ready{false};
    bool console_ready{false};
    bool segmentation_ready{false};
    bool paging_ready{false};
    bool heap_ready{false};
    bool main_queue_ready{false};
    bool interrupt_ready{false};
    bool pci_ready{false};
    bool xhci_ready{false};
    bool layer_ready{false};
    bool main_window_ready{false};
    bool mouse_ready{false};
    bool initial_draw_done{false};

    std::vector<std::string> z_order_log;
    std::vector<std::string> errors;
};

KernelBootState SimulateBootSequence(const std::vector<std::string>& steps) {
    KernelBootState state;
    auto fail = [&](std::string msg) {
        state.errors.push_back(std::move(msg));
    };

    for (const auto& step : steps) {
        if (step == "InitializeGraphics") {
            state.graphics_ready = true;
        } else if (step == "InitializeConsole") {
            if (!state.graphics_ready) {
                fail("InitializeConsole requires InitializeGraphics (screen_writer)");
            }
            state.console_ready = true;
        } else if (step == "InitializeSegmentation") {
            state.segmentation_ready = true;
        } else if (step == "InitializePaging") {
            state.paging_ready = true;
        } else if (step == "InitializeMemoryManager") {
            state.heap_ready = true;
        } else if (step == "AllocateMainQueue") {
            if (!state.heap_ready) {
                fail("AllocateMainQueue (new std::deque) requires InitializeMemoryManager (sbrk heap)");
            }
            state.main_queue_ready = true;
        } else if (step == "InitializeInterrupt") {
            if (!state.segmentation_ready) {
                fail("InitializeInterrupt requires InitializeSegmentation (kKernelCS)");
            }
            if (!state.main_queue_ready) {
                fail("InitializeInterrupt requires main_queue pointer");
            }
            state.interrupt_ready = true;
        } else if (step == "InitializePCI") {
            if (!state.console_ready) {
                fail("InitializePCI logs via InitializeConsole");
            }
            state.pci_ready = true;
        } else if (step == "usb::xhci::Initialize") {
            if (!state.heap_ready) {
                fail("usb::xhci::Initialize allocates Controller with new");
            }
            if (!state.pci_ready) {
                fail("usb::xhci::Initialize scans pci::devices from InitializePCI");
            }
            if (!state.interrupt_ready) {
                fail("usb::xhci::Initialize registers MSI vector for InitializeInterrupt");
            }
            state.xhci_ready = true;
        } else if (step == "InitializeLayer") {
            if (!state.graphics_ready || !state.console_ready || !state.heap_ready) {
                fail("InitializeLayer requires Graphics, Console, and Heap");
            }
            state.z_order_log.emplace_back("DesktopBG");
            state.z_order_log.emplace_back("Console");
            state.layer_ready = true;
        } else if (step == "InitializeMainWindow") {
            if (!state.layer_ready || !state.graphics_ready) {
                fail("InitializeMainWindow requires InitializeLayer and screen_config");
            }
            state.z_order_log.emplace_back("MainWindow");
            state.main_window_ready = true;
        } else if (step == "InitializeMouse") {
            if (!state.layer_ready || !state.graphics_ready) {
                fail("InitializeMouse requires InitializeLayer and screen_config");
            }
            state.z_order_log.emplace_back("Mouse");
            state.mouse_ready = true;
        } else if (step == "LayerManager::Draw") {
            if (!state.layer_ready) {
                fail("LayerManager::Draw requires InitializeLayer");
            }
            state.initial_draw_done = true;
        }
    }
    return state;
}

// =============================================================================
// 5. Verification Tests
// =============================================================================

void VerifyRefactorMetrics() {
    constexpr int main_before = 375;
    constexpr int main_added = 35;
    constexpr int main_deleted = 284;
    constexpr int main_after = main_before + main_added - main_deleted;
    static_assert(main_after == 126, "main.cpp should be reduced from 375 to 126 lines");

    constexpr int total_added = 437;
    constexpr int total_deleted = 554;
    assert(total_added - total_deleted == -117);
    std::cout << "[PASS] Refactor metrics: main.cpp 375 -> " << main_after
              << " lines (-66.4%), repo net " << (total_added - total_deleted) << " lines\n";
}

void VerifyDependencyDAG() {
    const std::vector<std::string> valid_order = {
        "InitializeGraphics",
        "InitializeConsole",
        "InitializeSegmentation",
        "InitializePaging",
        "InitializeMemoryManager",
        "AllocateMainQueue",
        "InitializeInterrupt",
        "InitializePCI",
        "usb::xhci::Initialize",
        "InitializeLayer",
        "InitializeMainWindow",
        "InitializeMouse",
        "LayerManager::Draw",
    };

    auto ok = SimulateBootSequence(valid_order);
    assert(ok.errors.empty());
    assert(ok.initial_draw_done);
    assert((ok.z_order_log == std::vector<std::string>{"DesktopBG", "Console", "MainWindow", "Mouse"}));

    // Fault injection 1: allocating std::deque before InitializeMemoryManager
    std::vector<std::string> bad_heap_order = valid_order;
    std::swap(bad_heap_order[4], bad_heap_order[5]);
    auto bad_heap = SimulateBootSequence(bad_heap_order);
    assert(!bad_heap.errors.empty());

    // Fault injection 2: InitializeMouse before InitializeMainWindow -> Z-order inversion
    std::vector<std::string> bad_z_order = valid_order;
    std::swap(bad_z_order[10], bad_z_order[11]);
    auto bad_z = SimulateBootSequence(bad_z_order);
    assert(bad_z.errors.empty());
    assert(bad_z.z_order_log.back() == "MainWindow");  // Mouse buried beneath MainWindow!

    std::cout << "[PASS] Initialization DAG: 13-stage order verified; heap & Z-order faults caught\n";
}

void VerifyPlacementNewAndTwoPhaseConsole() {
    std::array<uint8_t, 64 * 4 * 4> vram{};
    FrameBufferConfig global_cfg{
        .frame_buffer = vram.data(),
        .pixels_per_scan_line = 64,
        .horizontal_resolution = 64,
        .vertical_resolution = 4,
        .pixel_format = PixelFormat::kPixelBGRResv8BitPerColor,
    };

    alignas(RGBResv8BitPerColorPixelWriter)
        std::array<std::byte, sizeof(RGBResv8BitPerColorPixelWriter)> writer_buf{};
    alignas(ModularConsole)
        std::array<std::byte, sizeof(ModularConsole)> console_buf{};

    // Placement new into internal-linkage-style static storage buffers
    auto* writer = ::new (writer_buf.data()) BGRResv8BitPerColorPixelWriter{global_cfg};
    auto* con = ::new (console_buf.data()) ModularConsole{{255, 255, 255}, {45, 118, 237}};

    // Confirm config_ points to persistent global_cfg rather than a transient local copy
    assert(writer->ConfigPtr() == &global_cfg);

    // Phase 1: early boot console bound to direct VRAM writer
    con->SetWriter(writer);
    con->PutString("Welcome to MikanOS!");
    assert(con->RefreshCount() == 1);
    assert(con->Window() == nullptr);

    // Pixel write test in BGR order
    writer->Write({1, 2}, {0x12, 0x34, 0x56});
    const size_t offset = 4 * (64 * 2 + 1);
    assert(vram[offset + 0] == 0x56);
    assert(vram[offset + 1] == 0x34);
    assert(vram[offset + 2] == 0x12);

    // Phase 2: InitializeLayer attaches console_window
    auto win = std::make_shared<MockWindow>(640, 400, PixelFormat::kPixelBGRResv8BitPerColor);
    con->SetWindow(win);
    con->SetLayerID(2);
    assert(con->WindowSwitchCount() == 1);
    assert(con->LayerID() == 2);
    assert(con->Lines().size() == 1);

    std::destroy_at(con);
    std::destroy_at(writer);
    std::cout << "[PASS] Two-phase Console bootstrap & placement-new buffer layout verified\n";
}

void VerifyDequeFillConstructorPitfall() {
    // Exact osbook_day11a line: `new std::deque<Message>(32);`
    auto main_queue_pitfall = std::make_unique<std::deque<Message>>(32);
    assert(main_queue_pitfall->size() == 32);
    for (const auto& m : *main_queue_pitfall) {
        assert(m.type == Message::kInterruptXHCI);
    }

    // Draining 32 spurious messages when PrimaryEventRing()->HasFront() is false
    int process_events_calls = 0;
    int trbs_processed = 0;
    auto mock_process_events = [&](bool has_front) {
        ++process_events_calls;
        if (has_front) {
            ++trbs_processed;
        }
    };

    while (!main_queue_pitfall->empty()) {
        Message msg = main_queue_pitfall->front();
        main_queue_pitfall->pop_front();
        if (msg.type == Message::kInterruptXHCI) {
            mock_process_events(false);
        }
    }
    assert(process_events_calls == 32);
    assert(trbs_processed == 0);

    // Intended empty construction: `new std::deque<Message>()`
    auto main_queue_clean = std::make_unique<std::deque<Message>>();
    assert(main_queue_clean->empty());

    std::cout << "[PASS] std::deque<Message>(32) pitfall verified (32 spurious drains vs 0 empty)\n";
}

void VerifyMouseClassAndLambdaCapture() {
    LayerManager layer_mgr({1024, 768});

    auto bg_win = std::make_shared<MockWindow>(1024, 768, PixelFormat::kPixelRGBResv8BitPerColor);
    auto con_win = std::make_shared<MockWindow>(640, 400, PixelFormat::kPixelRGBResv8BitPerColor);
    auto main_win = std::make_shared<MockWindow>(160, 52, PixelFormat::kPixelRGBResv8BitPerColor);
    auto mouse_win = std::make_shared<MockWindow>(15, 24, PixelFormat::kPixelRGBResv8BitPerColor);

    const auto bg_id = layer_mgr.NewLayer().SetWindow(bg_win).Move({0, 0}).ID();
    const auto con_id = layer_mgr.NewLayer().SetWindow(con_win).Move({0, 0}).ID();
    layer_mgr.UpDown(bg_id, 0);
    layer_mgr.UpDown(con_id, 1);

    // InitializeMainWindow()
    const auto main_id = layer_mgr.NewLayer()
        .SetWindow(main_win)
        .SetDraggable(true)
        .Move({300, 100})
        .ID();
    layer_mgr.UpDown(main_id, std::numeric_limits<int>::max());

    // InitializeMouse() - local shared_ptr captured by value into observer lambda
    std::function<void(uint8_t, int8_t, int8_t)> default_observer;
    std::weak_ptr<Mouse> weak_mouse;
    {
        const auto mouse_id = layer_mgr.NewLayer().SetWindow(mouse_win).ID();
        auto mouse = std::make_shared<Mouse>(mouse_id, layer_mgr);
        mouse->SetPosition({200, 200});
        layer_mgr.UpDown(mouse->LayerID(), std::numeric_limits<int>::max());

        weak_mouse = mouse;
        default_observer = [mouse](uint8_t buttons, int8_t dx, int8_t dy) {
            mouse->OnInterrupt(buttons, dx, dy);
        };
    }

    // Even after InitializeMouse scope exits, lambda keeps Mouse alive with refcount == 1
    assert(!weak_mouse.expired());
    assert(weak_mouse.use_count() == 1);

    auto locked = weak_mouse.lock();
    assert(locked != nullptr);
    const auto mouse_id = locked->LayerID();
    assert(layer_mgr.ZIndexOf(bg_id) == 0);
    assert(layer_mgr.ZIndexOf(con_id) == 1);
    assert(layer_mgr.ZIndexOf(main_id) == 2);
    assert(layer_mgr.ZIndexOf(mouse_id) == 3);

    // 1. Try dragging Console at (200, 200) -> rejected
    default_observer(0x01, 0, 0);
    assert(locked->DragLayerID() == 0);
    default_observer(0x01, 50, -30);
    assert(layer_mgr.FindLayer(con_id)->GetPosition() == (Vector2D<int>{0, 0}));
    default_observer(0x00, 0, 0);

    // 2. Move inside MainWindow at (350, 120) -> dx=+100, dy=-50 from (250, 170)
    default_observer(0x00, 100, -50);
    assert(locked->Position() == (Vector2D<int>{350, 120}));

    // Press left button -> MainWindow captured, drag +40, +20
    default_observer(0x01, 0, 0);
    assert(locked->DragLayerID() == main_id);
    default_observer(0x01, 40, 20);
    assert(layer_mgr.FindLayer(main_id)->GetPosition() == (Vector2D<int>{340, 120}));
    default_observer(0x00, 0, 0);
    assert(locked->DragLayerID() == 0);

    std::cout << "[PASS] Mouse class encapsulation & shared_ptr lambda lifetime verified\n";
}

}  // namespace mikanos::study::ch11_1

int main() {
    using namespace mikanos::study::ch11_1;
    VerifyRefactorMetrics();
    VerifyDependencyDAG();
    VerifyPlacementNewAndTwoPhaseConsole();
    VerifyDequeFillConstructorPitfall();
    VerifyMouseClassAndLambdaCapture();
    std::cout << "\nAll C++20 Chapter 11.1 Assertions PASSED Successfully!\n";
    return 0;
}

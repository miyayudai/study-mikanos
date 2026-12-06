/**
 * @file os_chapter10_exercises.cpp
 * @brief Chapter 10 Comprehensive Exercises Implementation & Verification (C++20)
 *
 * Verifies all core systems engineering concepts across Chapter 10 (10.1 - 10.7):
 * 1. Mouse absolute coordinate clamping & Window::DrawTo transparent clipping (Section 10.1)
 * 2. GUI Window 3D Bevel light-source model & 16x14 close button bitmap (Section 10.2)
 * 3. High-speed counter geometry & full-redraw vs localized diff bandwidth math (Section 10.3)
 * 4. LayerManager::Draw(id) z-order skipping, Move() & 3-way Rectangle::operator& clipping (Section 10.4)
 * 5. Double buffering (back_buffer_), stride normalization & atomic VRAM Copy (Section 10.5)
 * 6. USB HID mouse button report, FindLayerByPosition & 4-state drag FSM sync (Section 10.6)
 * 7. Layer::draggable_{false} whitelist, Fluent Interface & SRP occlusion checks (Section 10.7)
 */

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace mikanos::exercises::ch10 {

// =============================================================================
// 1. Common Geometry, Colors & Operator Overloads (Section 10.1, 10.4)
// =============================================================================

template <typename T>
struct Vector2D {
    T x{0};
    T y{0};

    constexpr Vector2D() = default;
    constexpr Vector2D(T x_val, T y_val) : x{x_val}, y{y_val} {}

    constexpr bool operator==(const Vector2D& rhs) const noexcept = default;

    template <typename U>
    Vector2D<T>& operator+=(const Vector2D<U>& rhs) noexcept {
        x += static_cast<T>(rhs.x);
        y += static_cast<T>(rhs.y);
        return *this;
    }

    template <typename U>
    constexpr Vector2D<T> operator+(const Vector2D<U>& rhs) const noexcept {
        return {x + static_cast<T>(rhs.x), y + static_cast<T>(rhs.y)};
    }

    template <typename U>
    Vector2D<T>& operator-=(const Vector2D<U>& rhs) noexcept {
        x -= static_cast<T>(rhs.x);
        y -= static_cast<T>(rhs.y);
        return *this;
    }

    template <typename U>
    constexpr Vector2D<T> operator-(const Vector2D<U>& rhs) const noexcept {
        return {x - static_cast<T>(rhs.x), y - static_cast<T>(rhs.y)};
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

template <typename T>
struct Rectangle {
    Vector2D<T> pos{};
    Vector2D<T> size{};

    constexpr T Area() const noexcept {
        return (size.x > 0 && size.y > 0) ? (size.x * size.y) : 0;
    }
};

/** @brief 2D Rectangle intersection operator (`lhs & rhs`) matching MikanOS graphics.hpp. */
template <typename T, typename U>
constexpr Rectangle<T> operator&(const Rectangle<T>& lhs, const Rectangle<U>& rhs) noexcept {
    const auto lhs_end = lhs.pos + lhs.size;
    const auto rhs_end = rhs.pos + rhs.size;
    if (lhs_end.x <= rhs.pos.x || lhs_end.y <= rhs.pos.y ||
        rhs_end.x <= lhs.pos.x || rhs_end.y <= lhs.pos.y) {
        return {{0, 0}, {0, 0}};
    }
    const auto new_pos = ElementMax(lhs.pos, rhs.pos);
    const auto new_size = ElementMin(lhs_end, rhs_end) - new_pos;
    return {new_pos, new_size};
}

struct PixelColor {
    uint8_t r{0};
    uint8_t g{0};
    uint8_t b{0};

    constexpr bool operator==(const PixelColor& rhs) const noexcept = default;
};

constexpr PixelColor ToColor(uint32_t c) noexcept {
    return {
        static_cast<uint8_t>((c >> 16) & 0xffU),
        static_cast<uint8_t>((c >> 8) & 0xffU),
        static_cast<uint8_t>(c & 0xffU),
    };
}

// =============================================================================
// 2. FrameBuffer (Dual Mode: External VRAM vs RAM Back Buffer) (Section 10.4, 10.5)
// =============================================================================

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

class FrameBuffer {
public:
    bool Initialize(const FrameBufferConfig& config) {
        config_ = config;
        if (config_.frame_buffer == nullptr) {
            // Normalize scanline stride in RAM back buffer to eliminate VRAM padding
            config_.pixels_per_scan_line = config_.horizontal_resolution;
            const size_t total_bytes =
                static_cast<size_t>(config_.pixels_per_scan_line) *
                config_.vertical_resolution * 4;
            buffer_.assign(total_bytes, 0);
            config_.frame_buffer = buffer_.data();
        } else {
            buffer_.clear();
        }
        return true;
    }

    const FrameBufferConfig& Config() const noexcept { return config_; }
    bool OwnsBuffer() const noexcept { return !buffer_.empty(); }

    void WritePixel(int x, int y, const PixelColor& c) {
        if (x < 0 || y < 0 ||
            x >= static_cast<int>(config_.horizontal_resolution) ||
            y >= static_cast<int>(config_.vertical_resolution)) {
            ++out_of_bounds_writes_;
            return;
        }
        uint8_t* p = FrameAddrAt(x, y);
        if (config_.pixel_format == PixelFormat::kPixelRGBResv8BitPerColor) {
            p[0] = c.r;
            p[1] = c.g;
            p[2] = c.b;
        } else {
            p[0] = c.b;
            p[1] = c.g;
            p[2] = c.r;
        }
        ++pixel_write_count_;
    }

    PixelColor ReadPixel(int x, int y) const {
        const uint8_t* p = FrameAddrAt(x, y);
        if (config_.pixel_format == PixelFormat::kPixelRGBResv8BitPerColor) {
            return {p[0], p[1], p[2]};
        }
        return {p[2], p[1], p[0]};
    }

    /** @brief 3-way clipped scanline memcpy matching MikanOS FrameBuffer::Copy. */
    size_t Copy(Vector2D<int> dst_pos, const FrameBuffer& src, const Rectangle<int>& src_area) {
        const Rectangle<int> dst_outline{
            {0, 0},
            {static_cast<int>(config_.horizontal_resolution),
             static_cast<int>(config_.vertical_resolution)}
        };
        const Rectangle<int> src_outline{
            dst_pos - src_area.pos,
            {static_cast<int>(src.config_.horizontal_resolution),
             static_cast<int>(src.config_.vertical_resolution)}
        };
        const Rectangle<int> src_area_shifted{dst_pos, src_area.size};
        const auto copy_area = dst_outline & src_outline & src_area_shifted;
        if (copy_area.size.x <= 0 || copy_area.size.y <= 0) {
            return 0;
        }

        const auto src_start_pos = copy_area.pos - (dst_pos - src_area.pos);
        for (int dy = 0; dy < copy_area.size.y; ++dy) {
            const uint8_t* s = src.FrameAddrAt(src_start_pos.x, src_start_pos.y + dy);
            uint8_t* d = FrameAddrAt(copy_area.pos.x, copy_area.pos.y + dy);
            std::memcpy(d, s, static_cast<size_t>(copy_area.size.x) * 4);
        }
        const auto copied_pixels = static_cast<size_t>(copy_area.size.x) * copy_area.size.y;
        pixel_write_count_ += copied_pixels;
        return copied_pixels;
    }

    size_t PixelWriteCount() const noexcept { return pixel_write_count_; }
    size_t OutOfBoundsWrites() const noexcept { return out_of_bounds_writes_; }
    void ResetCounters() noexcept {
        pixel_write_count_ = 0;
        out_of_bounds_writes_ = 0;
    }

private:
    uint8_t* FrameAddrAt(int x, int y) {
        return config_.frame_buffer +
               4 * (static_cast<size_t>(config_.pixels_per_scan_line) * y + x);
    }

    const uint8_t* FrameAddrAt(int x, int y) const {
        return config_.frame_buffer +
               4 * (static_cast<size_t>(config_.pixels_per_scan_line) * y + x);
    }

    FrameBufferConfig config_{};
    std::vector<uint8_t> buffer_{};
    size_t pixel_write_count_{0};
    size_t out_of_bounds_writes_{0};
};

// =============================================================================
// 3. Window & DrawWindow Decoration (Section 10.1, 10.2, 10.3)
// =============================================================================

constexpr int kCloseButtonWidth = 16;
constexpr int kCloseButtonHeight = 14;
constexpr std::array<const char*, kCloseButtonHeight> kCloseButtonPattern = {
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

class Window {
public:
    Window(int width, int height, PixelFormat shadow_format)
        : width_{width}, height_{height},
          data_(static_cast<size_t>(width) * height) {
        FrameBufferConfig config{};
        config.frame_buffer = nullptr;
        config.horizontal_resolution = static_cast<uint32_t>(width);
        config.vertical_resolution = static_cast<uint32_t>(height);
        config.pixel_format = shadow_format;
        shadow_buffer_.Initialize(config);
    }

    int Width() const noexcept { return width_; }
    int Height() const noexcept { return height_; }
    Vector2D<int> Size() const noexcept { return {width_, height_}; }

    void SetTransparentColor(std::optional<PixelColor> c) noexcept {
        transparent_color_ = c;
    }

    PixelColor At(int x, int y) const {
        return data_[static_cast<size_t>(y) * width_ + x];
    }

    void Write(Vector2D<int> pos, const PixelColor& c) {
        if (pos.x < 0 || pos.y < 0 || pos.x >= width_ || pos.y >= height_) {
            return;
        }
        data_[static_cast<size_t>(pos.y) * width_ + pos.x] = c;
        shadow_buffer_.WritePixel(pos.x, pos.y, c);
    }

    void FillRectangle(Vector2D<int> pos, Vector2D<int> size, const PixelColor& c) {
        for (int dy = 0; dy < size.y; ++dy) {
            for (int dx = 0; dx < size.x; ++dx) {
                Write({pos.x + dx, pos.y + dy}, c);
            }
        }
    }

    /** @brief Draw Window to dst with area clipping & transparent-mode bounds safety. */
    size_t DrawTo(FrameBuffer& dst, Vector2D<int> pos, const Rectangle<int>& area) const {
        if (!transparent_color_) {
            const Rectangle<int> window_area{pos, Size()};
            const Rectangle<int> intersection = area & window_area;
            if (intersection.size.x <= 0 || intersection.size.y <= 0) {
                return 0;
            }
            return dst.Copy(intersection.pos, shadow_buffer_,
                            {intersection.pos - pos, intersection.size});
        }

        const PixelColor tc = *transparent_color_;
        const int dst_w = static_cast<int>(dst.Config().horizontal_resolution);
        const int dst_h = static_cast<int>(dst.Config().vertical_resolution);

        // Exact MikanOS osbook_day10a transparent loop bounds clipped against dst & area
        const int area_x0 = std::max(0, area.pos.x);
        const int area_y0 = std::max(0, area.pos.y);
        const int area_x1 = std::min(dst_w, area.pos.x + area.size.x);
        const int area_y1 = std::min(dst_h, area.pos.y + area.size.y);

        const int start_y = std::max(0, area_y0 - pos.y);
        const int end_y = std::min(height_, area_y1 - pos.y);
        const int start_x = std::max(0, area_x0 - pos.x);
        const int end_x = std::min(width_, area_x1 - pos.x);

        size_t drawn = 0;
        for (int y = start_y; y < end_y; ++y) {
            for (int x = start_x; x < end_x; ++x) {
                const PixelColor c = At(x, y);
                if (!(c == tc)) {
                    dst.WritePixel(pos.x + x, pos.y + y, c);
                    ++drawn;
                }
            }
        }
        return drawn;
    }

    void DrawWindowDecoration() {
        auto fill_rect = [this](Vector2D<int> pos, Vector2D<int> size, uint32_t hex) {
            FillRectangle(pos, size, ToColor(hex));
        };

        // 3D Bevel Borders (Top-Left Light Source Model)
        fill_rect({0, 0}, {width_, 1}, 0xc6c6c6);
        fill_rect({1, 1}, {width_ - 2, 1}, 0xffffff);
        fill_rect({0, 0}, {1, height_}, 0xc6c6c6);
        fill_rect({1, 1}, {1, height_ - 2}, 0xffffff);
        fill_rect({width_ - 2, 1}, {1, height_ - 2}, 0x848484);
        fill_rect({width_ - 1, 0}, {1, height_}, 0x000000);
        fill_rect({2, 2}, {width_ - 4, height_ - 4}, 0xc6c6c6);
        fill_rect({3, 3}, {width_ - 6, 18}, 0x000084);
        fill_rect({1, height_ - 2}, {width_ - 2, 1}, 0x848484);
        fill_rect({0, height_ - 1}, {width_, 1}, 0x000000);

        // Close button placed at (win_w - 5 - 16, 5)
        for (int y = 0; y < kCloseButtonHeight; ++y) {
            for (int x = 0; x < kCloseButtonWidth; ++x) {
                PixelColor c = ToColor(0xffffff);
                const char ch = kCloseButtonPattern[static_cast<size_t>(y)][static_cast<size_t>(x)];
                if (ch == '@') {
                    c = ToColor(0x000000);
                } else if (ch == '$') {
                    c = ToColor(0x848484);
                } else if (ch == ':') {
                    c = ToColor(0xc6c6c6);
                }
                Write({width_ - 5 - kCloseButtonWidth + x, 5 + y}, c);
            }
        }
    }

private:
    int width_;
    int height_;
    std::vector<PixelColor> data_;
    std::optional<PixelColor> transparent_color_{std::nullopt};
    FrameBuffer shadow_buffer_{};
};

// =============================================================================
// 4. Layer & Double-Buffered LayerManager (Section 10.4, 10.5, 10.6, 10.7)
// =============================================================================

class Layer {
public:
    explicit Layer(unsigned int id = 0) : id_{id} {}

    unsigned int ID() const noexcept { return id_; }

    Layer& SetWindow(const std::shared_ptr<Window>& window) {
        window_ = window;
        return *this;
    }

    std::shared_ptr<Window> GetWindow() const noexcept { return window_; }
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

    size_t DrawTo(FrameBuffer& screen, const Rectangle<int>& area) const {
        if (window_) {
            return window_->DrawTo(screen, pos_, area);
        }
        return 0;
    }

private:
    unsigned int id_;
    Vector2D<int> pos_{};
    std::shared_ptr<Window> window_{};
    bool draggable_{false};
};

class LayerManager {
public:
    void SetWriter(FrameBuffer* screen) {
        screen_ = screen;
        FrameBufferConfig back_config = screen->Config();
        back_config.frame_buffer = nullptr;
        back_buffer_.Initialize(back_config);
    }

    Layer& NewLayer() {
        ++latest_id_;
        return *layers_.emplace_back(std::make_unique<Layer>(latest_id_));
    }

    void Draw(const Rectangle<int>& area) const {
        for (auto* layer : layer_stack_) {
            layer->DrawTo(back_buffer_, area);
        }
        screen_->Copy(area.pos, back_buffer_, area);
    }

    /** @brief Draw from target layer id upwards; returns count of layers actually drawn. */
    size_t Draw(unsigned int id) const {
        bool draw = false;
        Rectangle<int> window_area{};
        size_t layers_drawn = 0;
        for (auto* layer : layer_stack_) {
            if (layer->ID() == id) {
                if (const auto& win = layer->GetWindow()) {
                    window_area.size = win->Size();
                }
                window_area.pos = layer->GetPosition();
                draw = true;
            }
            if (draw) {
                layer->DrawTo(back_buffer_, window_area);
                ++layers_drawn;
            }
        }
        if (draw) {
            screen_->Copy(window_area.pos, back_buffer_, window_area);
        }
        return layers_drawn;
    }

    void Move(unsigned int id, Vector2D<int> new_pos) {
        auto* layer = FindLayer(id);
        const auto window_size = layer->GetWindow()->Size();
        const auto old_pos = layer->GetPosition();
        layer->Move(new_pos);
        Draw({old_pos, window_size});
        Draw(id);
    }

    void MoveRelative(unsigned int id, Vector2D<int> pos_diff) {
        auto* layer = FindLayer(id);
        const auto window_size = layer->GetWindow()->Size();
        const auto old_pos = layer->GetPosition();
        layer->MoveRelative(pos_diff);
        Draw({old_pos, window_size});
        Draw(id);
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
        auto* layer = FindLayer(id);
        auto pos = std::find(layer_stack_.begin(), layer_stack_.end(), layer);
        if (pos != layer_stack_.end()) {
            layer_stack_.erase(pos);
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
            const auto win_end_pos = win_pos + win->Size();
            return win_pos.x <= pos.x && pos.x < win_end_pos.x &&
                   win_pos.y <= pos.y && pos.y < win_end_pos.y;
        };
        auto it = std::find_if(layer_stack_.rbegin(), layer_stack_.rend(), pred);
        return (it == layer_stack_.rend()) ? nullptr : *it;
    }

    Layer* FindLayer(unsigned int id) const {
        auto it = std::find_if(layers_.begin(), layers_.end(), [id](const auto& elem) {
            return elem->ID() == id;
        });
        return (it == layers_.end()) ? nullptr : it->get();
    }

    const FrameBuffer& BackBuffer() const noexcept { return back_buffer_; }

private:
    FrameBuffer* screen_{nullptr};
    mutable FrameBuffer back_buffer_{};
    std::vector<std::unique_ptr<Layer>> layers_{};
    std::vector<Layer*> layer_stack_{};
    unsigned int latest_id_{0};
};

// =============================================================================
// 5. MouseObserver FSM Controller (Section 10.6, 10.7)
// =============================================================================

struct DesktopController {
    LayerManager* layer_manager{nullptr};
    unsigned int mouse_layer_id{0};
    Vector2D<int> screen_size{};
    Vector2D<int> mouse_position{};
    unsigned int mouse_drag_layer_id{0};
    uint8_t previous_buttons{0};

    void MouseObserver(uint8_t buttons, int8_t displacement_x, int8_t displacement_y) {
        const auto oldpos = mouse_position;
        auto newpos = mouse_position + Vector2D<int>{displacement_x, displacement_y};
        newpos = ElementMin(newpos, screen_size + Vector2D<int>{-1, -1});
        mouse_position = ElementMax(newpos, {0, 0});

        const auto posdiff = mouse_position - oldpos;
        layer_manager->Move(mouse_layer_id, mouse_position);

        const bool previous_left_pressed = (previous_buttons & 0x01) != 0;
        const bool left_pressed = (buttons & 0x01) != 0;
        if (!previous_left_pressed && left_pressed) {
            auto* layer = layer_manager->FindLayerByPosition(mouse_position, mouse_layer_id);
            if (layer && layer->IsDraggable()) {
                mouse_drag_layer_id = layer->ID();
            }
        } else if (previous_left_pressed && left_pressed) {
            if (mouse_drag_layer_id > 0) {
                layer_manager->MoveRelative(mouse_drag_layer_id, posdiff);
            }
        } else if (previous_left_pressed && !left_pressed) {
            mouse_drag_layer_id = 0;
        }
        previous_buttons = buttons;
    }
};

// =============================================================================
// 6. Seven Verification Tests (Covering Sections 10.1 through 10.7)
// =============================================================================

void Test1_MouseClampingAndWindowClipping() {
    std::cout << "[Test 1] Mouse Clamping & Window::DrawTo Clipping (10.1)... ";

    constexpr int kScreenW = 100;
    constexpr int kScreenH = 80;
    std::vector<uint8_t> vram(static_cast<size_t>(kScreenW) * kScreenH * 4, 0);
    FrameBuffer fb{};
    fb.Initialize({vram.data(), kScreenW, kScreenW, kScreenH, PixelFormat::kPixelRGBResv8BitPerColor});

    // Mouse clamping test
    auto clamp_pos = [&](Vector2D<int> pos, Vector2D<int> delta) {
        auto next = pos + delta;
        next = ElementMin(next, Vector2D<int>{kScreenW - 1, kScreenH - 1});
        return ElementMax(next, Vector2D<int>{0, 0});
    };
    assert((clamp_pos({10, 10}, {-50, -50}) == Vector2D<int>{0, 0}));
    assert((clamp_pos({90, 70}, {50, 50}) == Vector2D<int>{99, 79}));

    // Transparent window clipping off top-left (-6, -8)
    Window cursor(16, 24, PixelFormat::kPixelRGBResv8BitPerColor);
    const PixelColor kTrans{1, 1, 1};
    cursor.SetTransparentColor(kTrans);
    cursor.FillRectangle({0, 0}, {16, 24}, PixelColor{255, 255, 255});
    cursor.Write({0, 0}, kTrans);

    fb.ResetCounters();
    const size_t drawn = cursor.DrawTo(fb, {-6, -8}, {{0, 0}, {kScreenW, kScreenH}});
    assert(drawn == 10 * 16); // visible [6, 16) x [8, 24) = 10 * 16 = 160 px
    assert(fb.OutOfBoundsWrites() == 0);
    assert(fb.ReadPixel(0, 0) == PixelColor(255, 255, 255));

    std::cout << "PASSED\n";
}

void Test2_WindowBevelDecorationAndCloseButton() {
    std::cout << "[Test 2] 3D Bevel Window Decoration & Close Button (10.2)... ";

    Window win(160, 68, PixelFormat::kPixelRGBResv8BitPerColor);
    win.DrawWindowDecoration();

    // Check 3D Bevel light-source colors (Top-left bright, bottom-right dark)
    assert(win.At(0, 0) == ToColor(0xc6c6c6));
    assert(win.At(1, 1) == ToColor(0xffffff));
    assert(win.At(158, 66) == ToColor(0x848484));
    assert(win.At(159, 67) == ToColor(0x000000));
    assert(win.At(3, 3) == ToColor(0x000084));
    assert(win.At(2, 2) == ToColor(0xc6c6c6));

    // Close button placed at (160 - 5 - 16, 5) = (139, 5)
    constexpr int btn_x = 160 - 5 - kCloseButtonWidth;
    constexpr int btn_y = 5;
    assert(btn_x == 139 && btn_y == 5);
    assert(win.At(btn_x, btn_y) == ToColor(0xffffff));          // '.' highlight
    assert(win.At(btn_x + 15, btn_y) == ToColor(0x000000));     // '@' shadow
    assert(win.At(btn_x + 1, btn_y + 12) == ToColor(0x848484)); // '$' inner shadow
    assert(win.At(btn_x + 7, btn_y + 6) == ToColor(0x000000));  // 'X' glyph center

    std::cout << "PASSED\n";
}

void Test3_HighSpeedCounterAndBandwidthMath() {
    std::cout << "[Test 3] High-Speed Counter & Bandwidth Waste Math (10.3)... ";

    constexpr uint32_t kFullW = 1024;
    constexpr uint32_t kFullH = 768;
    constexpr uint32_t kBpp = 4;
    constexpr uint32_t kCounterW = 80;
    constexpr uint32_t kCounterH = 16;

    const uint64_t full_bytes = static_cast<uint64_t>(kFullW) * kFullH * kBpp;       // 3,145,728 B
    const uint64_t diff_bytes = static_cast<uint64_t>(kCounterW) * kCounterH * kBpp; // 5,120 B
    const double waste_factor = static_cast<double>(full_bytes) / static_cast<double>(diff_bytes);

    assert(full_bytes == 3145728ULL);
    assert(diff_bytes == 5120ULL);
    assert(std::abs(waste_factor - 614.4) < 1e-6);

    // 60Hz V-Sync frame period = 16.6667 ms
    constexpr double frame_period_ms = 1000.0 / 60.0;
    assert(std::abs(frame_period_ms - 16.6666667) < 1e-4);

    std::cout << "PASSED\n";
}

void Test4_PartialDrawAnd3WayClipping() {
    std::cout << "[Test 4] LayerManager::Draw(id) & 3-Way Clipping (10.4)... ";

    // 3-way intersection test: dst(320x200), src(160x120), dst_pos(150, 80), src_area(20, 20, 120, 80)
    const Rectangle<int> dst_outline{{0, 0}, {320, 200}};
    const Vector2D<int> dst_pos{150, 80};
    const Rectangle<int> src_area{{20, 20}, {120, 80}};
    const Rectangle<int> src_outline{dst_pos - src_area.pos, {160, 120}};
    const Rectangle<int> src_area_shifted{dst_pos, src_area.size};

    const auto copy_area = dst_outline & src_outline & src_area_shifted;
    const auto src_start_pos = copy_area.pos - (dst_pos - src_area.pos);
    assert((copy_area.pos == Vector2D<int>{150, 80}));
    assert((copy_area.size == Vector2D<int>{120, 80}));
    assert((src_start_pos == Vector2D<int>{20, 20}));

    // Layer skip verification in Draw(id)
    constexpr int kW = 1024;
    constexpr int kH = 768;
    std::vector<uint8_t> vram(static_cast<size_t>(kW) * kH * 4, 0);
    FrameBuffer screen{};
    screen.Initialize({vram.data(), kW, kW, kH, PixelFormat::kPixelRGBResv8BitPerColor});

    LayerManager mgr{};
    mgr.SetWriter(&screen);

    auto bg_win = std::make_shared<Window>(kW, kH, PixelFormat::kPixelRGBResv8BitPerColor);
    auto con_win = std::make_shared<Window>(640, 400, PixelFormat::kPixelRGBResv8BitPerColor);
    auto main_win = std::make_shared<Window>(160, 52, PixelFormat::kPixelRGBResv8BitPerColor);
    auto mouse_win = std::make_shared<Window>(15, 24, PixelFormat::kPixelRGBResv8BitPerColor);
    mouse_win->SetTransparentColor(PixelColor{1, 1, 1});

    const auto bg_id = mgr.NewLayer().SetWindow(bg_win).Move({0, 0}).ID();
    const auto con_id = mgr.NewLayer().SetWindow(con_win).Move({0, 0}).ID();
    const auto main_id = mgr.NewLayer().SetWindow(main_win).Move({300, 100}).ID();
    const auto mouse_id = mgr.NewLayer().SetWindow(mouse_win).Move({350, 110}).ID();

    mgr.UpDown(bg_id, 0);
    mgr.UpDown(con_id, 1);
    mgr.UpDown(main_id, 2);
    mgr.UpDown(mouse_id, 3);

    screen.ResetCounters();
    const size_t drawn_layers = mgr.Draw(main_id);
    // Only MainWindow and MouseCursor are evaluated (DesktopBG and Console skipped)
    assert(drawn_layers == 2);
    // Atomic single Copy of main_window area = 160 * 52 = 8,320 pixels (>120x less than 1,051,112!)
    assert(screen.PixelWriteCount() == 160 * 52);

    std::cout << "PASSED\n";
}

void Test5_DoubleBufferingAndStrideNormalization() {
    std::cout << "[Test 5] Double Buffering & Stride Normalization (10.5)... ";

    constexpr uint32_t kW = 320;
    constexpr uint32_t kH = 200;
    constexpr uint32_t kVramStride = 384; // Padded VRAM scanline stride (384 > 320)
    std::vector<uint8_t> vram(static_cast<size_t>(kVramStride) * kH * 4, 0);

    FrameBuffer screen{};
    screen.Initialize({vram.data(), kVramStride, kW, kH, PixelFormat::kPixelRGBResv8BitPerColor});
    assert(!screen.OwnsBuffer());
    assert(screen.Config().pixels_per_scan_line == kVramStride);

    LayerManager mgr{};
    mgr.SetWriter(&screen);

    // back_buffer_ owns RAM buffer and normalizes pixels_per_scan_line to kW
    assert(mgr.BackBuffer().OwnsBuffer());
    assert(mgr.BackBuffer().Config().pixels_per_scan_line == kW);

    auto bg = std::make_shared<Window>(kW, kH, PixelFormat::kPixelRGBResv8BitPerColor);
    bg->FillRectangle({0, 0}, {static_cast<int>(kW), static_cast<int>(kH)}, PixelColor{45, 110, 142});
    auto win = std::make_shared<Window>(100, 50, PixelFormat::kPixelRGBResv8BitPerColor);
    win->FillRectangle({0, 0}, {100, 50}, PixelColor{198, 198, 198});

    const auto bg_id = mgr.NewLayer().SetWindow(bg).Move({0, 0}).ID();
    const auto win_id = mgr.NewLayer().SetWindow(win).Move({80, 60}).ID();
    mgr.UpDown(bg_id, 0);
    mgr.UpDown(win_id, 1);

    mgr.Draw({{0, 0}, {static_cast<int>(kW), static_cast<int>(kH)}});

    // Every pixel in padded VRAM must match normalized RAM back_buffer_
    for (int y = 0; y < static_cast<int>(kH); ++y) {
        for (int x = 0; x < static_cast<int>(kW); ++x) {
            assert(screen.ReadPixel(x, y) == mgr.BackBuffer().ReadPixel(x, y));
        }
    }

    std::cout << "PASSED\n";
}

void Test6_FindLayerByPositionAndDragFSM() {
    std::cout << "[Test 6] FindLayerByPosition & MouseObserver Drag FSM (10.6)... ";

    constexpr int kW = 320;
    constexpr int kH = 200;
    std::vector<uint8_t> vram(static_cast<size_t>(kW) * kH * 4, 0);
    FrameBuffer screen{};
    screen.Initialize({vram.data(), kW, kW, kH, PixelFormat::kPixelRGBResv8BitPerColor});

    LayerManager mgr{};
    mgr.SetWriter(&screen);

    auto bg_win = std::make_shared<Window>(kW, kH, PixelFormat::kPixelRGBResv8BitPerColor);
    auto main_win = std::make_shared<Window>(100, 40, PixelFormat::kPixelRGBResv8BitPerColor);
    auto mouse_win = std::make_shared<Window>(10, 10, PixelFormat::kPixelRGBResv8BitPerColor);
    mouse_win->SetTransparentColor(PixelColor{1, 1, 1});

    const auto bg_id = mgr.NewLayer().SetWindow(bg_win).Move({0, 0}).ID();
    const auto main_id = mgr.NewLayer().SetWindow(main_win).SetDraggable(true).Move({100, 50}).ID();
    const auto hidden_id = mgr.NewLayer().SetWindow(main_win).Move({100, 50}).ID();
    const auto nowin_id = mgr.NewLayer().Move({100, 50}).ID();
    const auto mouse_id = mgr.NewLayer().SetWindow(mouse_win).Move({120, 60}).ID();

    mgr.UpDown(bg_id, 0);
    mgr.UpDown(main_id, 1);
    mgr.UpDown(nowin_id, 2);
    mgr.UpDown(mouse_id, 3);
    mgr.UpDown(hidden_id, -1); // Hidden

    // Half-open [100, 200) x [50, 90) checks & exclusion of mouse_id / windowless / hidden
    assert(mgr.FindLayerByPosition({100, 50}, mouse_id)->ID() == main_id);
    assert(mgr.FindLayerByPosition({199, 89}, mouse_id)->ID() == main_id);
    assert(mgr.FindLayerByPosition({200, 70}, mouse_id)->ID() == bg_id);
    assert(mgr.FindLayerByPosition({150, 90}, mouse_id)->ID() == bg_id);
    assert(mgr.FindLayerByPosition({320, 100}, mouse_id) == nullptr);

    // Drag FSM & clamped posdiff sync
    DesktopController ctrl{&mgr, mouse_id, {kW, kH}, {120, 60}, 0, 0};
    ctrl.MouseObserver(0x01, 0, 0); // Rising edge -> pick main_id
    assert(ctrl.mouse_drag_layer_id == main_id);

    // Move by +127 (raw x=247), then +100 -> clamped x=319 -> posdiff = 319 - 247 = 72
    ctrl.MouseObserver(0x01, 127, 10);
    ctrl.MouseObserver(0x01, 100, 0);
    assert((ctrl.mouse_position == Vector2D<int>{319, 70}));
    assert((mgr.FindLayer(main_id)->GetPosition() == Vector2D<int>{299, 60}));
    // Offset between cursor and window origin stays invariant: 319 - 299 == 120 - 100 == 20
    assert(ctrl.mouse_position.x - mgr.FindLayer(main_id)->GetPosition().x == 20);

    ctrl.MouseObserver(0x00, -10, 0); // Falling edge -> release
    assert(ctrl.mouse_drag_layer_id == 0);

    std::cout << "PASSED\n";
}

void Test7_DraggableFlagsAndSRPOcclusion() {
    std::cout << "[Test 7] Layer::draggable_ & SRP Occlusion (10.7)... ";

    constexpr int kW = 320;
    constexpr int kH = 200;
    std::vector<uint8_t> vram(static_cast<size_t>(kW) * kH * 4, 0);
    FrameBuffer screen{};
    screen.Initialize({vram.data(), kW, kW, kH, PixelFormat::kPixelRGBResv8BitPerColor});

    LayerManager mgr{};
    mgr.SetWriter(&screen);

    auto bg_win = std::make_shared<Window>(kW, kH, PixelFormat::kPixelRGBResv8BitPerColor);
    auto con_win = std::make_shared<Window>(160, 100, PixelFormat::kPixelRGBResv8BitPerColor);
    auto main_win = std::make_shared<Window>(100, 48, PixelFormat::kPixelRGBResv8BitPerColor);
    auto mouse_win = std::make_shared<Window>(12, 16, PixelFormat::kPixelRGBResv8BitPerColor);

    const auto bg_id = mgr.NewLayer().SetWindow(bg_win).Move({0, 0}).ID();
    const auto main_id = mgr.NewLayer().SetWindow(main_win).SetDraggable(true).Move({120, 50}).ID();
    const auto con_id = mgr.NewLayer().SetWindow(con_win).Move({0, 0}).ID();
    const auto mouse_id = mgr.NewLayer().SetWindow(mouse_win).Move({250, 150}).ID();

    // Default fail-safe whitelist check
    assert(!mgr.FindLayer(bg_id)->IsDraggable());
    assert(!mgr.FindLayer(con_id)->IsDraggable());
    assert(mgr.FindLayer(main_id)->IsDraggable());
    assert(!mgr.FindLayer(mouse_id)->IsDraggable());

    // Stack: bg(0) < main(1) < con(2) < mouse(3)
    mgr.UpDown(bg_id, 0);
    mgr.UpDown(main_id, 1);
    mgr.UpDown(con_id, 2);
    mgr.UpDown(mouse_id, 3);

    // Click empty BG -> drag rejected
    DesktopController ctrl{&mgr, mouse_id, {kW, kH}, {250, 150}, 0, 0};
    ctrl.MouseObserver(0x01, 0, 0);
    assert(ctrl.mouse_drag_layer_id == 0);
    ctrl.MouseObserver(0x01, -20, -20);
    assert((mgr.FindLayer(bg_id)->GetPosition() == Vector2D<int>{0, 0}));
    ctrl.MouseObserver(0x00, 0, 0);

    // Click overlap point (140, 70) where non-draggable Console occludes draggable MainWindow:
    // FindLayerByPosition returns Console (SRP visual hit-test), MouseObserver rejects drag (no Click-Through!)
    ctrl.mouse_position = {140, 70};
    ctrl.MouseObserver(0x01, 0, 0);
    assert(mgr.FindLayerByPosition({140, 70}, mouse_id)->ID() == con_id);
    assert(ctrl.mouse_drag_layer_id == 0);

    std::cout << "PASSED\n";
}

void RunAllExercises() {
    std::cout << "========================================================\n";
    std::cout << " MikanOS Chapter 10 Comprehensive Exercises (C++20)\n";
    std::cout << "========================================================\n\n";

    Test1_MouseClampingAndWindowClipping();
    Test2_WindowBevelDecorationAndCloseButton();
    Test3_HighSpeedCounterAndBandwidthMath();
    Test4_PartialDrawAnd3WayClipping();
    Test5_DoubleBufferingAndStrideNormalization();
    Test6_FindLayerByPositionAndDragFSM();
    Test7_DraggableFlagsAndSRPOcclusion();

    std::cout << "\n>> All Chapter 10 exercises verified successfully!\n";
}

} // namespace mikanos::exercises::ch10

int main(int argc, char** argv) {
    bool test_mode = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--test") {
            test_mode = true;
        }
    }

    mikanos::exercises::ch10::RunAllExercises();

    if (test_mode) {
        std::cout << "[CTest] All Chapter 10 exercises verified successfully.\n";
    }
    return 0;
}

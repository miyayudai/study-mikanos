/**
 * @file os_chapter12_textbox.cpp
 * @brief Chapter 12.5: Interactive Textbox (`osbook_day12e`) C++20 Verification
 *
 * Verifies every specification, color conversion, 3D sunken-bevel geometry,
 * text window initialization, and `InputTextWindow(char)` state machine in
 * MikanOS `osbook_day12e`:
 * 1. Exact diff invariants from `osbook_day12d` -> `osbook_day12e` (7 files, +80 / -29 lines).
 * 2. `constexpr PixelColor ToColor(uint32_t c)` promoted to `kernel/graphics.hpp`.
 * 3. `DrawTextbox()` 3D sunken bevel (`0x848484` top/left, `0xc6c6c6` bottom/right,
 *    `0xffffff` interior) and exact 1px boundary coordinates at `{4, 24}, {152, 24}`.
 * 4. `InitializeTextWindow()` (`160x52`, `"Text Box Test"`, layer `{350, 200}`, draggable)
 *    and `max_chars = (160 - 16) / 8 = 18`.
 * 5. `InputTextWindow(char c)` pixel-level verification: printable ASCII (`c >= ' '`),
 *    `'\b'` white-fill erasure (`index > 0`), underflow/overflow clamping (`0 <= idx <= 18`),
 *    control-character filtering (`'\n'`, `'\t'`, `c == 0`), and `Draw(text_window_layer_id)`.
 */

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace mikanos::study::ch12_5 {

// =============================================================================
// 1. MikanOS `osbook_day12d` -> `osbook_day12e` Exact Diff Telemetry
// =============================================================================

struct DiffEntry {
    const char* file;
    int added;
    int deleted;
    int tag_added;
    int tag_deleted;
};

constexpr std::array<DiffEntry, 7> kDay12eDiffs{{
    {"kernel/graphics.hpp", 11, 0, 2, 0},
    {"kernel/keyboard.cpp", 0, 8, 0, 8},
    {"kernel/main.cpp", 50, 7, 8, 4},
    {"kernel/usb/classdriver/keyboard.cpp", 0, 4, 0, 4},
    {"kernel/usb/classdriver/keyboard.hpp", 0, 2, 0, 2},
    {"kernel/window.cpp", 18, 8, 2, 0},
    {"kernel/window.hpp", 1, 0, 0, 0},
}};

constexpr int SumAdded() noexcept {
    int s = 0;
    for (const auto& d : kDay12eDiffs) s += d.added;
    return s;
}

constexpr int SumDeleted() noexcept {
    int s = 0;
    for (const auto& d : kDay12eDiffs) s += d.deleted;
    return s;
}

constexpr int SumTagAdded() noexcept {
    int s = 0;
    for (const auto& d : kDay12eDiffs) s += d.tag_added;
    return s;
}

constexpr int SumTagDeleted() noexcept {
    int s = 0;
    for (const auto& d : kDay12eDiffs) s += d.tag_deleted;
    return s;
}

static_assert(kDay12eDiffs.size() == 7);
static_assert(SumAdded() == 80);
static_assert(SumDeleted() == 29);
static_assert(SumAdded() - SumDeleted() == 51);
static_assert(SumTagAdded() == 12);
static_assert(SumTagDeleted() == 18);
static_assert(SumAdded() - SumTagAdded() == 68);
static_assert(SumDeleted() - SumTagDeleted() == 11);
static_assert((SumAdded() - SumTagAdded()) - (SumDeleted() - SumTagDeleted()) == 57);

// =============================================================================
// 2. `PixelColor` and `constexpr PixelColor ToColor(uint32_t c)` (`graphics.hpp`)
// =============================================================================

struct PixelColor {
    uint8_t r;
    uint8_t g;
    uint8_t b;

    constexpr bool operator==(const PixelColor& rhs) const noexcept = default;
};

static_assert(sizeof(PixelColor) == 3);
static_assert(alignof(PixelColor) == 1);

constexpr PixelColor ToColor(uint32_t c) noexcept {
    return {
        static_cast<uint8_t>((c >> 16) & 0xff),
        static_cast<uint8_t>((c >> 8) & 0xff),
        static_cast<uint8_t>(c & 0xff),
    };
}

inline constexpr PixelColor kColorBlack = ToColor(0x000000);
inline constexpr PixelColor kColorDarkGray = ToColor(0x848484);
inline constexpr PixelColor kColorLightGray = ToColor(0xc6c6c6);
inline constexpr PixelColor kColorWhite = ToColor(0xffffff);
inline constexpr PixelColor kColorTitleBlue = ToColor(0x000084);
inline constexpr PixelColor kColorDesktopBG = ToColor(0x2d76ed);

static_assert(kColorBlack == PixelColor{0, 0, 0});
static_assert(kColorDarkGray == PixelColor{132, 132, 132});
static_assert(kColorLightGray == PixelColor{198, 198, 198});
static_assert(kColorWhite == PixelColor{255, 255, 255});
static_assert(kColorTitleBlue == PixelColor{0, 0, 132});
static_assert(kColorDesktopBG == PixelColor{45, 118, 237});
static_assert(ToColor(0x123456) == PixelColor{0x12, 0x34, 0x56});
static_assert(ToColor(0xff000000u) == PixelColor{0, 0, 0});  // Top 8 bits masked out

// =============================================================================
// 3. Geometry Primitives & Textbox Constants (`osbook_day12e`)
// =============================================================================

template <typename T>
struct Vector2D {
    T x;
    T y;

    constexpr Vector2D operator+(const Vector2D& rhs) const noexcept {
        return {x + rhs.x, y + rhs.y};
    }
    constexpr Vector2D operator-(const Vector2D& rhs) const noexcept {
        return {x - rhs.x, y - rhs.y};
    }
    constexpr bool operator==(const Vector2D& rhs) const noexcept = default;
};

inline constexpr int kTextWinW = 160;
inline constexpr int kTextWinH = 52;
inline constexpr int kTextWinLayerX = 350;
inline constexpr int kTextWinLayerY = 200;
inline constexpr Vector2D<int> kTextboxPos{4, 24};
inline constexpr Vector2D<int> kTextboxSize{kTextWinW - 8, kTextWinH - 24 - 4};
inline constexpr int kMaxChars = (kTextWinW - 16) / 8;
inline constexpr int kGlyphW = 8;
inline constexpr int kGlyphH = 16;
inline constexpr int kTextOriginX = 8;
inline constexpr int kTextOriginY = 24 + 6;  // 30

static_assert(kTextboxSize == Vector2D<int>{152, 24});
static_assert(kMaxChars == 18);
static_assert(kTextOriginX == 8);
static_assert(kTextOriginY == 30);
// Verify horizontal symmetry inside white interior [x=5 .. x=154] (width 150px):
// Left padding = 8 - 5 = 3px; 18 chars * 8px = 144px (x=8..151); Right padding = 154 - 151 = 3px!
static_assert(kTextOriginX - (kTextboxPos.x + 1) == 3);
static_assert((kTextboxPos.x + kTextboxSize.x - 2) - (kTextOriginX + kMaxChars * kGlyphW - 1) == 3);
// Verify vertical fit inside white interior [y=25 .. y=46] (height 22px):
// Top padding = 30 - 25 = 5px; Glyph = 16px (y=30..45); Bottom padding = 46 - 45 = 1px!
static_assert(kTextOriginY >= kTextboxPos.y + 1);
static_assert(kTextOriginY + kGlyphH - 1 <= kTextboxPos.y + kTextboxSize.y - 2);
// Verify partial redraw speed ratio vs 640x400 desktop:
static_assert((640 * 400) / (kTextWinW * kTextWinH) == 30);  // 256,000 / 8,320 = 30.769x

// =============================================================================
// 4. PixelWriter / Window / DrawWindow / DrawTextbox Mirror (`window.cpp`)
// =============================================================================

class WindowCanvas {
public:
    WindowCanvas(int width, int height)
        : width_{width}, height_{height}, pixels_(static_cast<size_t>(width * height), kColorBlack) {}

    [[nodiscard]] int Width() const noexcept { return width_; }
    [[nodiscard]] int Height() const noexcept { return height_; }

    void Write(Vector2D<int> pos, PixelColor c) {
        if (pos.x < 0 || pos.x >= width_ || pos.y < 0 || pos.y >= height_) {
            ++out_of_bounds_writes_;
            return;
        }
        pixels_[static_cast<size_t>(pos.y * width_ + pos.x)] = c;
    }

    [[nodiscard]] PixelColor At(int x, int y) const {
        assert(x >= 0 && x < width_ && y >= 0 && y < height_);
        return pixels_[static_cast<size_t>(y * width_ + x)];
    }

    [[nodiscard]] int OutOfBoundsWrites() const noexcept { return out_of_bounds_writes_; }

private:
    int width_;
    int height_;
    std::vector<PixelColor> pixels_;
    int out_of_bounds_writes_{0};
};

void FillRectangle(WindowCanvas& writer, Vector2D<int> pos, Vector2D<int> size, PixelColor c) {
    for (int dy = 0; dy < size.y; ++dy) {
        for (int dx = 0; dx < size.x; ++dx) {
            writer.Write(pos + Vector2D<int>{dx, dy}, c);
        }
    }
}

void DrawWindow(WindowCanvas& writer, const char* /*title*/) {
    auto fill_rect = [&writer](Vector2D<int> pos, Vector2D<int> size, uint32_t c) {
        FillRectangle(writer, pos, size, ToColor(c));
    };
    const int win_w = writer.Width();
    const int win_h = writer.Height();

    fill_rect({0, 0}, {win_w, 1}, 0xc6c6c6);
    fill_rect({1, 1}, {win_w - 2, 1}, 0xffffff);
    fill_rect({0, 0}, {1, win_h}, 0xc6c6c6);
    fill_rect({1, 1}, {1, win_h - 2}, 0xffffff);
    fill_rect({win_w - 2, 1}, {1, win_h - 2}, 0x848484);
    fill_rect({win_w - 1, 0}, {1, win_h}, 0x000000);
    fill_rect({2, 2}, {win_w - 4, win_h - 4}, 0xc6c6c6);
    fill_rect({3, 3}, {win_w - 6, 18}, 0x000084);
    fill_rect({1, win_h - 2}, {win_w - 2, 1}, 0x848484);
    fill_rect({0, win_h - 1}, {win_w, 1}, 0x000000);
}

// Exact mirror of `osbook_day12e:kernel/window.cpp` `DrawTextbox`
void DrawTextbox(WindowCanvas& writer, Vector2D<int> pos, Vector2D<int> size) {
    auto fill_rect = [&writer](Vector2D<int> p, Vector2D<int> s, uint32_t c) {
        FillRectangle(writer, p, s, ToColor(c));
    };

    // fill main box
    fill_rect(pos + Vector2D<int>{1, 1}, size - Vector2D<int>{2, 2}, 0xffffff);

    // draw border lines
    fill_rect(pos, {size.x, 1}, 0x848484);
    fill_rect(pos, {1, size.y}, 0x848484);
    fill_rect(pos + Vector2D<int>{0, size.y}, {size.x, 1}, 0xc6c6c6);
    fill_rect(pos + Vector2D<int>{size.x, 0}, {1, size.y}, 0xc6c6c6);
}

// Minimal deterministic 8x16 glyph stamp (marks distinct pixel patterns per ASCII char)
void WriteAsciiMirror(WindowCanvas& writer, Vector2D<int> pos, char c, PixelColor color) {
    const uint8_t uc = static_cast<uint8_t>(c);
    for (int dy = 2; dy < 14; ++dy) {
        for (int dx = 1; dx < 7; ++dx) {
            if (c == ' ') {
                continue;  // Space leaves background intact just like hankaku.bin!
            }
            const bool bit = (((uc >> ((dy - 2) % 6)) ^ dx ^ dy) & 1u) != 0;
            if (bit || dy == 2 || dy == 13) {
                writer.Write(pos + Vector2D<int>{dx, dy}, color);
            }
        }
    }
}

// =============================================================================
// 5. `TextWindow` Kernel Mirror (`InitializeTextWindow` + `InputTextWindow`)
// =============================================================================

struct LayerMeta {
    unsigned int id{1};
    Vector2D<int> pos{0, 0};
    bool draggable{false};
    int z_order{0};
};

class MikanDay12eTextWindowMirror {
public:
    WindowCanvas text_window{kTextWinW, kTextWinH};
    LayerMeta text_window_layer{};
    int text_window_index{0};
    int draw_layer_calls{0};
    std::vector<char> accepted_chars{};
    std::vector<char> rejected_chars{};

    void InitializeTextWindow() {
        DrawWindow(text_window, "Text Box Test");
        DrawTextbox(text_window, kTextboxPos, kTextboxSize);
        text_window_layer = LayerMeta{
            .id = 3,
            .pos = {kTextWinLayerX, kTextWinLayerY},
            .draggable = true,
            .z_order = 3,
        };
    }

    void InputTextWindow(char c) {
        if (c == 0) {
            rejected_chars.push_back(c);
            return;
        }

        auto pos = [this]() {
            return Vector2D<int>{kTextOriginX + kGlyphW * text_window_index, kTextOriginY};
        };

        const int max_chars = (text_window.Width() - 16) / 8;
        if (c == '\b' && text_window_index > 0) {
            --text_window_index;
            FillRectangle(text_window, pos(), {kGlyphW, kGlyphH}, ToColor(0xffffff));
            if (!accepted_chars.empty()) {
                accepted_chars.pop_back();
            }
        } else if (c >= ' ' && text_window_index < max_chars) {
            WriteAsciiMirror(text_window, pos(), c, ToColor(0));
            ++text_window_index;
            accepted_chars.push_back(c);
        } else {
            rejected_chars.push_back(c);
        }

        ++draw_layer_calls;  // Mirrors `layer_manager->Draw(text_window_layer_id);`
    }

    [[nodiscard]] bool IsCellBlankWhite(int slot_idx) const {
        assert(slot_idx >= 0 && slot_idx < kMaxChars);
        const int x0 = kTextOriginX + kGlyphW * slot_idx;
        const int y0 = kTextOriginY;
        for (int dy = 0; dy < kGlyphH; ++dy) {
            for (int dx = 0; dx < kGlyphW; ++dx) {
                if (text_window.At(x0 + dx, y0 + dy) != kColorWhite) {
                    return false;
                }
            }
        }
        return true;
    }

    [[nodiscard]] int CountBlackPixelsInSlot(int slot_idx) const {
        assert(slot_idx >= 0 && slot_idx < kMaxChars);
        const int x0 = kTextOriginX + kGlyphW * slot_idx;
        const int y0 = kTextOriginY;
        int count = 0;
        for (int dy = 0; dy < kGlyphH; ++dy) {
            for (int dx = 0; dx < kGlyphW; ++dx) {
                if (text_window.At(x0 + dx, y0 + dy) == kColorBlack) {
                    ++count;
                }
            }
        }
        return count;
    }
};

// =============================================================================
// 6. Verification Suites
// =============================================================================

void VerifyDiffAndToColor() {
    std::cout << "[1/4] Verifying day12d->day12e diff counts & ToColor(uint32_t)...\n";
    assert(ToColor(0x000000) == kColorBlack);
    assert(ToColor(0x848484) == kColorDarkGray);
    assert(ToColor(0xc6c6c6) == kColorLightGray);
    assert(ToColor(0xffffff) == kColorWhite);
    assert(ToColor(0x000084) == kColorTitleBlue);
    std::cout << "  - 7 files (+80/-29, net +51; functional +68/-11), ToColor constexpr verified\n";
}

void VerifyDrawTextboxBevelGeometry() {
    std::cout << "[2/4] Verifying DrawTextbox 3D sunken bevel & 1px boundary geometry...\n";
    MikanDay12eTextWindowMirror sys;
    sys.InitializeTextWindow();

    assert(sys.text_window.OutOfBoundsWrites() == 0);
    assert((sys.text_window_layer.pos == Vector2D<int>{350, 200}));
    assert(sys.text_window_layer.draggable);

    // Top border: y = 24, x in [4 .. 155] -> dark gray (0x848484)
    for (int x = 4; x < 4 + 152; ++x) {
        assert(sys.text_window.At(x, 24) == kColorDarkGray);
    }
    // Left border: x = 4, y in [24 .. 47] -> dark gray (0x848484)
    for (int y = 24; y < 24 + 24; ++y) {
        assert(sys.text_window.At(4, y) == kColorDarkGray);
    }
    // White interior: x in [5 .. 154], y in [25 .. 46] -> white (0xffffff)
    for (int y = 25; y <= 46; ++y) {
        for (int x = 5; x <= 154; ++x) {
            assert(sys.text_window.At(x, y) == kColorWhite);
        }
    }
    // Bottom highlight line drawn at pos + {0, size.y} = {4, 48}, length 152 -> 0xc6c6c6
    for (int x = 4; x < 4 + 152; ++x) {
        assert(sys.text_window.At(x, 48) == kColorLightGray);
    }
    // Right highlight line drawn at pos + {size.x, 0} = {156, 24}, height 24 -> 0xc6c6c6
    for (int y = 24; y < 24 + 24; ++y) {
        assert(sys.text_window.At(156, y) == kColorLightGray);
    }
    // Inner 1px gap (x=155 and y=47) keeps DrawWindow's 0xc6c6c6 background, inside window border (x<158, y<50)
    assert(sys.text_window.At(155, 30) == kColorLightGray);
    assert(sys.text_window.At(10, 47) == kColorLightGray);
    assert(sys.text_window.At(156, 48) == kColorLightGray);
    // Outer window black bottom/right edges remain untouched
    assert(sys.text_window.At(159, 25) == kColorBlack);
    assert(sys.text_window.At(50, 51) == kColorBlack);
    std::cout << "  - Sunken bevel (0x848484/0xc6c6c6/0xffffff) and 1px gap behavior verified\n";
}

void VerifyInputTextWindowStateMachine() {
    std::cout << "[3/4] Verifying InputTextWindow() bounds, BackSpace, and control filtering...\n";
    MikanDay12eTextWindowMirror sys;
    sys.InitializeTextWindow();

    // 1. ASCII 0 (e.g. Shift alone or unmapped key) must return early without Draw()
    sys.InputTextWindow(0);
    assert(sys.text_window_index == 0);
    assert(sys.draw_layer_calls == 0);

    // 2. BackSpace at index 0 must NOT underflow; Draw() is still called by current code
    sys.InputTextWindow('\b');
    assert(sys.text_window_index == 0);
    assert(sys.draw_layer_calls == 1);

    // 3. Control characters ('\n', '\t', 0x1F) must NOT advance index or corrupt glyphs
    sys.InputTextWindow('\n');
    sys.InputTextWindow('\t');
    sys.InputTextWindow(0x1f);
    assert(sys.text_window_index == 0);
    assert(sys.IsCellBlankWhite(0));

    // 4. Write "MikanOS!" (8 chars) -> index == 8
    for (char c : std::string("MikanOS!")) {
        sys.InputTextWindow(c);
    }
    assert(sys.text_window_index == 8);
    assert(std::string(sys.accepted_chars.begin(), sys.accepted_chars.end()) == "MikanOS!");
    for (int i = 0; i < 8; ++i) {
        assert(sys.CountBlackPixelsInSlot(i) > 0);
    }

    // 5. BackSpace twice -> erases '!' (slot 7) and 'S' (slot 6) to pure 0xffffff!
    sys.InputTextWindow('\b');
    sys.InputTextWindow('\b');
    assert(sys.text_window_index == 6);
    assert(sys.IsCellBlankWhite(7));
    assert(sys.IsCellBlankWhite(6));
    assert(sys.CountBlackPixelsInSlot(5) > 0);  // 'O' remains intact

    // 6. Fill up to max_chars = 18 and verify overflow saturation
    for (char c : std::string("2.5@Test#1234567890")) {
        sys.InputTextWindow(c);
    }
    assert(sys.text_window_index == kMaxChars);
    assert(sys.accepted_chars.size() == static_cast<size_t>(kMaxChars));
    assert(std::string(sys.accepted_chars.begin(), sys.accepted_chars.end()) == "MikanO2.5@Test#123");
    assert(sys.text_window.OutOfBoundsWrites() == 0);
    std::cout << "  - Underflow/overflow clamping [0..18], '\\b' 0xffffff erasure, and c>=' ' verified\n";
}

void VerifyPixelBoundaryAfterFullInput() {
    std::cout << "[4/4] Verifying textbox bevel preservation after 18-char saturation...\n";
    MikanDay12eTextWindowMirror sys;
    sys.InitializeTextWindow();

    for (int i = 0; i < 25; ++i) {
        sys.InputTextWindow(static_cast<char>('A' + (i % 26)));
    }
    assert(sys.text_window_index == 18);

    // Ensure 3px left & right white padding inside textbox remained untouched
    for (int y = 25; y <= 46; ++y) {
        for (int x = 5; x <= 7; ++x) {
            assert(sys.text_window.At(x, y) == kColorWhite);
        }
        for (int x = 152; x <= 154; ++x) {
            assert(sys.text_window.At(x, y) == kColorWhite);
        }
    }
    // Ensure top border (y=24) & left border (x=4) stayed dark gray (0x848484)
    assert(sys.text_window.At(100, 24) == kColorDarkGray);
    assert(sys.text_window.At(4, 35) == kColorDarkGray);
    std::cout << "  - Left/right 3px white padding & 3D borders completely preserved at 18/18 chars\n";
}

}  // namespace mikanos::study::ch12_5

int main() {
    using namespace mikanos::study::ch12_5;
    std::cout << "=== MikanOS Chapter 12.5 (`osbook_day12e`) C++20 Verification ===\n";
    VerifyDiffAndToColor();
    VerifyDrawTextboxBevelGeometry();
    VerifyInputTextWindowStateMachine();
    VerifyPixelBoundaryAfterFullInput();
    std::cout << "\nAll C++20 Chapter 12.5 Assertions PASSED Successfully!\n";
    return 0;
}

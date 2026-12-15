/**
 * @file os_chapter12_modifier_keys.cpp
 * @brief Chapter 12.4: Modifier Keys (`osbook_day12d`) C++20 Verification
 *
 * Verifies every specification, ABI/struct layout, bitmask rule, keymap table,
 * `prev_buf.begin() + 2` bug fix, and fault-injection case in MikanOS `osbook_day12d`:
 * 1. Exact diff invariants from `osbook_day12c` -> `osbook_day12d` (4 files, +51 / -9 lines).
 * 2. `struct Message` 24-byte LP64 layout stability after adding `uint8_t modifier` to `arg.keyboard`.
 * 3. USB HID Boot Byte 0 modifier masks (`kLControlBitMask` .. `kRGUIBitMask`) and Shift detection.
 * 4. `keycode_map[256]` vs `keycode_map_shifted[256]` (71 mapped keys each; 48 shifted diffs, 23 invariant).
 * 5. `HIDKeyboardDriver::OnDataReceived()` with `prev_buf.begin() + 2` fixing `RShift + '3' ('#')`,
 *    `LAlt + 'a'`, `LGUI + 'e'`, `RCtrl + 'm'`, and `LShift|RShift + '5' ('%')`, plus modifier-only
 *    silence and hold-suppression invariants.
 */

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <iostream>
#include <string>
#include <type_traits>
#include <vector>

namespace mikanos::study::ch12_4 {

// =============================================================================
// 1. MikanOS `osbook_day12c` -> `osbook_day12d` Diff & `Message` Layout
// =============================================================================

struct DiffEntry {
    const char* file;
    int added;
    int deleted;
    int tag_added;
};

constexpr std::array<DiffEntry, 4> kDay12dDiffs{{
    {"kernel/keyboard.cpp", 37, 2, 4},
    {"kernel/message.hpp", 1, 0, 0},
    {"kernel/usb/classdriver/keyboard.cpp", 9, 5, 4},
    {"kernel/usb/classdriver/keyboard.hpp", 4, 2, 2},
}};

constexpr int TotalAdded() noexcept {
    int sum = 0;
    for (const auto& d : kDay12dDiffs) sum += d.added;
    return sum;
}

constexpr int TotalDeleted() noexcept {
    int sum = 0;
    for (const auto& d : kDay12dDiffs) sum += d.deleted;
    return sum;
}

constexpr int TotalTagAdded() noexcept {
    int sum = 0;
    for (const auto& d : kDay12dDiffs) sum += d.tag_added;
    return sum;
}

static_assert(kDay12dDiffs.size() == 4);
static_assert(TotalAdded() == 51);
static_assert(TotalDeleted() == 9);
static_assert(TotalAdded() - TotalDeleted() == 42);
static_assert(TotalTagAdded() == 10);
static_assert(TotalAdded() - TotalTagAdded() == 41);

// Exact mirror of `kernel/message.hpp` in `osbook_day12d`
struct Message {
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

static_assert(sizeof(Message) == 24, "Adding uint8_t modifier must preserve 24-byte Message size");
static_assert(alignof(Message) == 8);
static_assert(std::is_trivially_copyable_v<Message>);
static_assert(offsetof(Message, type) == 0);
static_assert(offsetof(Message, arg) == 8);
static_assert(sizeof(Message::arg) == 16);
static_assert(sizeof(Message::arg.keyboard) == 3);
static_assert(alignof(decltype(Message::arg.keyboard)) == 1);

// =============================================================================
// 2. USB HID Boot Protocol Byte 0 Modifier Bitmasks (`kernel/keyboard.cpp`)
// =============================================================================

inline constexpr int kLControlBitMask = 0b00000001u;
inline constexpr int kLShiftBitMask   = 0b00000010u;
inline constexpr int kLAltBitMask     = 0b00000100u;
inline constexpr int kLGUIBitMask     = 0b00001000u;
inline constexpr int kRControlBitMask = 0b00010000u;
inline constexpr int kRShiftBitMask   = 0b00100000u;
inline constexpr int kRAltBitMask     = 0b01000000u;
inline constexpr int kRGUIBitMask     = 0b10000000u;

inline constexpr int kAllModifierMask =
    kLControlBitMask | kLShiftBitMask | kLAltBitMask | kLGUIBitMask |
    kRControlBitMask | kRShiftBitMask | kRAltBitMask | kRGUIBitMask;

static_assert(kLControlBitMask == 0x01 && kLShiftBitMask == 0x02);
static_assert(kLAltBitMask == 0x04 && kLGUIBitMask == 0x08);
static_assert(kRControlBitMask == 0x10 && kRShiftBitMask == 0x20);
static_assert(kRAltBitMask == 0x40 && kRGUIBitMask == 0x80);
static_assert((kLShiftBitMask | kRShiftBitMask) == 0x22);
static_assert((kLControlBitMask | kRControlBitMask) == 0x11);
static_assert((kLAltBitMask | kRAltBitMask) == 0x44);
static_assert((kLGUIBitMask | kRGUIBitMask) == 0x88);
static_assert(kAllModifierMask == 0xFF);

// =============================================================================
// 3. Exact `keycode_map[256]` and `keycode_map_shifted[256]` (`osbook_day12d`)
// =============================================================================

constexpr std::array<char, 256> kKeycodeMap = {
    0,    0,    0,    0,    'a',  'b',  'c',  'd',   // 0
    'e',  'f',  'g',  'h',  'i',  'j',  'k',  'l',   // 8
    'm',  'n',  'o',  'p',  'q',  'r',  's',  't',   // 16
    'u',  'v',  'w',  'x',  'y',  'z',  '1',  '2',   // 24
    '3',  '4',  '5',  '6',  '7',  '8',  '9',  '0',   // 32
    '\n', '\b', 0x08, '\t', ' ',  '-',  '=',  '[',   // 40
    ']',  '\\', '#',  ';',  '\'', '`',  ',',  '.',   // 48
    '/',  0,    0,    0,    0,    0,    0,    0,     // 56
    0,    0,    0,    0,    0,    0,    0,    0,     // 64
    0,    0,    0,    0,    0,    0,    0,    0,     // 72
    0,    0,    0,    0,    '/',  '*',  '-',  '+',   // 80
    '\n', '1',  '2',  '3',  '4',  '5',  '6',  '7',   // 88
    '8',  '9',  '0',  '.',  '\\', 0,    0,    '=',   // 96
};

constexpr std::array<char, 256> kKeycodeMapShifted = {
    0,    0,    0,    0,    'A',  'B',  'C',  'D',   // 0
    'E',  'F',  'G',  'H',  'I',  'J',  'K',  'L',   // 8
    'M',  'N',  'O',  'P',  'Q',  'R',  'S',  'T',   // 16
    'U',  'V',  'W',  'X',  'Y',  'Z',  '!',  '@',   // 24
    '#',  '$',  '%',  '^',  '&',  '*',  '(',  ')',   // 32
    '\n', '\b', 0x08, '\t', ' ',  '_',  '+',  '{',   // 40
    '}',  '|',  '~',  ':',  '"',  '~',  '<',  '>',   // 48
    '?',  0,    0,    0,    0,    0,    0,    0,     // 56
    0,    0,    0,    0,    0,    0,    0,    0,     // 64
    0,    0,    0,    0,    0,    0,    0,    0,     // 72
    0,    0,    0,    0,    '/',  '*',  '-',  '+',   // 80
    '\n', '1',  '2',  '3',  '4',  '5',  '6',  '7',   // 88
    '8',  '9',  '0',  '.',  '\\', 0,    0,    '=',   // 96
};

constexpr int CountNonZero(const std::array<char, 256>& table) noexcept {
    int cnt = 0;
    for (char c : table) {
        if (c != 0) ++cnt;
    }
    return cnt;
}

constexpr int CountShiftedDiffs() noexcept {
    int cnt = 0;
    for (size_t i = 0; i < 256; ++i) {
        if (kKeycodeMap[i] != kKeycodeMapShifted[i]) ++cnt;
    }
    return cnt;
}

constexpr int CountSharedNonZero() noexcept {
    int cnt = 0;
    for (size_t i = 0; i < 256; ++i) {
        if (kKeycodeMap[i] != 0 && kKeycodeMap[i] == kKeycodeMapShifted[i]) ++cnt;
    }
    return cnt;
}

constexpr bool VerifyLettersBit5Rule() noexcept {
    for (size_t i = 0x04; i <= 0x1D; ++i) {
        if ((kKeycodeMap[i] & ~0x20) != kKeycodeMapShifted[i]) return false;
    }
    return true;
}

static_assert(CountNonZero(kKeycodeMap) == 71);
static_assert(CountNonZero(kKeycodeMapShifted) == 71);
static_assert(CountShiftedDiffs() == 48, "26 letters + 10 digits + 12 symbols = 48");
static_assert(CountSharedNonZero() == 23, "5 main control/space + 18 keypad/Non-US = 23");
static_assert(VerifyLettersBit5Rule(), "ASCII lowercase - 0x20 == uppercase");
static_assert(kKeycodeMapShifted[0x1E] == '!' && kKeycodeMapShifted[0x27] == ')');
static_assert(kKeycodeMapShifted[0x2D] == '_' && kKeycodeMapShifted[0x2E] == '+');
static_assert(kKeycodeMapShifted[0x32] == '~' && kKeycodeMapShifted[0x35] == '~');
static_assert(kKeycodeMapShifted[0x59] == '1' && kKeycodeMapShifted[0x64] == '\\');
static_assert(kKeycodeMapShifted[0x67] == '=');

// =============================================================================
// 4. `HIDKeyboardDriver` (`osbook_day12d`) & Fault-Injection Comparison
// =============================================================================

struct BootKeyboardReport {
    uint8_t modifier{0};
    uint8_t reserved{0};
    std::array<uint8_t, 6> keycodes{};

    [[nodiscard]] std::array<uint8_t, 8> ToBytes() const noexcept {
        return {
            modifier, reserved,
            keycodes[0], keycodes[1], keycodes[2],
            keycodes[3], keycodes[4], keycodes[5],
        };
    }

    [[nodiscard]] static constexpr BootKeyboardReport FromKeys(
        std::initializer_list<uint8_t> keys,
        uint8_t mod = 0) noexcept {
        BootKeyboardReport rep{};
        rep.modifier = mod;
        if (keys.size() > 6) {
            rep.keycodes.fill(0x01);
            return rep;
        }
        size_t idx = 0;
        for (uint8_t k : keys) {
            rep.keycodes[idx++] = k;
        }
        return rep;
    }
};

class HIDKeyboardDriverDay12dMirror {
public:
    static constexpr size_t kBufferSize = 1024;
    static constexpr int kInPacketSize = 8;
    using ObserverType = void(uint8_t modifier, uint8_t keycode);

    void SubscribeKeyPush(std::function<ObserverType> observer) {
        assert(num_observers_ < static_cast<int>(observers_.size()));
        observers_[static_cast<size_t>(num_observers_++)] = std::move(observer);
    }

    std::vector<std::pair<uint8_t, uint8_t>> OnInterruptCompleted(
        const BootKeyboardReport& report,
        bool use_begin_plus_2 = true) {
        const auto wire = report.ToBytes();
        std::copy(wire.begin(), wire.end(), buf_.begin());

        std::vector<std::pair<uint8_t, uint8_t>> notified;
        const auto scan_begin =
            use_begin_plus_2 ? (previous_buf_.begin() + 2) : previous_buf_.begin();

        for (int i = 2; i < 8; ++i) {
            const uint8_t key = buf_[static_cast<size_t>(i)];
            if (key == 0) {
                continue;
            }
            if (std::find(scan_begin, previous_buf_.end(), key) != previous_buf_.end()) {
                continue;
            }
            notified.emplace_back(buf_[0], key);
            NotifyKeyPush(buf_[0], key);
        }

        std::copy_n(buf_.begin(), kInPacketSize, previous_buf_.begin());
        return notified;
    }

    [[nodiscard]] int NumObservers() const noexcept { return num_observers_; }

private:
    void NotifyKeyPush(uint8_t modifier, uint8_t keycode) {
        for (int i = 0; i < num_observers_; ++i) {
            observers_[static_cast<size_t>(i)](modifier, keycode);
        }
    }

    std::array<uint8_t, kBufferSize> buf_{};
    std::array<uint8_t, kBufferSize> previous_buf_{};
    std::array<std::function<ObserverType>, 4> observers_{};
    int num_observers_{0};
};

class MikanDay12dKernelMirror {
public:
    std::function<HIDKeyboardDriverDay12dMirror::ObserverType> default_observer{};
    std::deque<Message> main_queue{};
    std::vector<Message> delivered_messages{};
    std::string console_stream{"Welcome to MikanOS!\n"};

    void InitializeKeyboard() {
        default_observer = [this](uint8_t modifier, uint8_t keycode) {
            const bool shift = (modifier & (kLShiftBitMask | kRShiftBitMask)) != 0;
            char ascii = kKeycodeMap[keycode];
            if (shift) {
                ascii = kKeycodeMapShifted[keycode];
            }
            Message msg{Message::kKeyPush, {}};
            msg.arg.keyboard.modifier = modifier;
            msg.arg.keyboard.keycode = keycode;
            msg.arg.keyboard.ascii = ascii;
            main_queue.push_back(msg);
        };
    }

    void AttachDriver(HIDKeyboardDriverDay12dMirror& drv) {
        if (default_observer) {
            drv.SubscribeKeyPush(default_observer);
        }
    }

    void DrainQueue() {
        while (!main_queue.empty()) {
            Message msg = main_queue.front();
            main_queue.pop_front();
            if (msg.type == Message::kKeyPush) {
                delivered_messages.push_back(msg);
                if (msg.arg.keyboard.ascii != 0) {
                    console_stream.push_back(msg.arg.keyboard.ascii);
                }
            }
        }
    }
};

// Conceptual helper showing how upper layers (Ch. 26 Ctrl+D etc.) use `msg.arg.keyboard.modifier`
[[nodiscard]] constexpr uint8_t TranslateCtrlCombo(uint8_t modifier, uint8_t keycode) noexcept {
    const bool ctrl = (modifier & (kLControlBitMask | kRControlBitMask)) != 0;
    if (!ctrl || keycode < 0x04 || keycode > 0x1D) {
        return 0;
    }
    return static_cast<uint8_t>(keycode - 0x03);  // 'a'(0x04)->0x01 (^A), 'd'(0x07)->0x04 (^D)
}

static_assert(TranslateCtrlCombo(kLControlBitMask, 0x04) == 0x01);  // Ctrl+A
static_assert(TranslateCtrlCombo(kLControlBitMask, 0x06) == 0x03);  // Ctrl+C
static_assert(TranslateCtrlCombo(kRControlBitMask, 0x07) == 0x04);  // Ctrl+D (EOT)
static_assert(TranslateCtrlCombo(0, 0x07) == 0);

// =============================================================================
// 5. Verification Suites
// =============================================================================

void VerifyDiffAndMessageLayout() {
    std::cout << "[1/5] Verifying day12c->day12d diff & 24B Message layout with modifier...\n";
    Message msg{Message::kKeyPush, {}};
    msg.arg.keyboard.modifier = static_cast<uint8_t>(kLShiftBitMask | kLControlBitMask);
    msg.arg.keyboard.keycode = 0x04;
    msg.arg.keyboard.ascii = kKeycodeMapShifted[0x04];
    assert(msg.arg.keyboard.modifier == 0x03);
    assert(msg.arg.keyboard.keycode == 0x04);
    assert(msg.arg.keyboard.ascii == 'A');
    std::cout << "  - 4 files (+51/-9, net +42), sizeof(Message)=24, sizeof(arg.keyboard)=3\n";
}

void VerifyShiftedKeymapTable() {
    std::cout << "[2/5] Verifying keycode_map_shifted[256] against US ANSI layout...\n";
    const std::string unshifted_digits = "1234567890";
    const std::string shifted_digits   = "!@#$%^&*()";
    for (size_t i = 0; i < 10; ++i) {
        const uint8_t kc = static_cast<uint8_t>(0x1E + i);
        assert(kKeycodeMap[kc] == unshifted_digits[i]);
        assert(kKeycodeMapShifted[kc] == shifted_digits[i]);
    }
    // Punctuation pairs (0x2D..0x38)
    assert(kKeycodeMapShifted[0x2D] == '_' && kKeycodeMapShifted[0x2E] == '+');
    assert(kKeycodeMapShifted[0x2F] == '{' && kKeycodeMapShifted[0x30] == '}');
    assert(kKeycodeMapShifted[0x31] == '|' && kKeycodeMapShifted[0x32] == '~');
    assert(kKeycodeMapShifted[0x33] == ':' && kKeycodeMapShifted[0x34] == '"');
    assert(kKeycodeMapShifted[0x35] == '~' && kKeycodeMapShifted[0x36] == '<');
    assert(kKeycodeMapShifted[0x37] == '>' && kKeycodeMapShifted[0x38] == '?');
    std::cout << "  - 71 mapped entries, 48 shifted changes, 23 Shift-invariant keys verified\n";
}

void VerifyBeginPlus2FixAndCollisions() {
    std::cout << "[3/5] Verifying prev_buf.begin()+2 fix for RShift+'3'('#'), LAlt+'a', LGUI+'e', RCtrl+'m'...\n";

    struct CollisionCase {
        const char* label;
        uint8_t modifier;
        uint8_t keycode;
        char expected_ascii;
    };
    const std::array<CollisionCase, 5> cases{{
        {"LAlt (0x04) + 'a' (0x04)", kLAltBitMask, 0x04, 'a'},
        {"LGUI (0x08) + 'e' (0x08)", kLGUIBitMask, 0x08, 'e'},
        {"RCtrl (0x10) + 'm' (0x10)", kRControlBitMask, 0x10, 'm'},
        {"RShift (0x20) + '3' (0x20 -> '#')", kRShiftBitMask, 0x20, '#'},
        {"LShift|RShift (0x22) + '5' (0x22 -> '%')", static_cast<uint8_t>(kLShiftBitMask | kRShiftBitMask), 0x22, '%'},
    }};

    for (const auto& tc : cases) {
        HIDKeyboardDriverDay12dMirror drv_bug;
        HIDKeyboardDriverDay12dMirror drv_fix;
        // Frame 1: user holds modifier first (all key slots = 0)
        drv_bug.OnInterruptCompleted(BootKeyboardReport::FromKeys({}, tc.modifier), false);
        drv_fix.OnInterruptCompleted(BootKeyboardReport::FromKeys({}, tc.modifier), true);
        // Frame 2: user presses keycode == modifier while holding modifier
        const auto res_bug = drv_bug.OnInterruptCompleted(BootKeyboardReport::FromKeys({tc.keycode}, tc.modifier), false);
        const auto res_fix = drv_fix.OnInterruptCompleted(BootKeyboardReport::FromKeys({tc.keycode}, tc.modifier), true);

        assert(res_bug.empty() && "Buggy begin()+0 drops key colliding with prev_buf[0]!");
        assert(res_fix.size() == 1 && res_fix[0].first == tc.modifier && res_fix[0].second == tc.keycode);

        const bool shift = (res_fix[0].first & (kLShiftBitMask | kRShiftBitMask)) != 0;
        const char ch = shift ? kKeycodeMapShifted[res_fix[0].second] : kKeycodeMap[res_fix[0].second];
        assert(ch == tc.expected_ascii);
    }

    // Also prove all 71 mapped keycodes have a colliding 8-bit modifier value (4..103)
    int collisions = 0;
    for (uint16_t m = 0; m <= 0xFF; ++m) {
        if (kKeycodeMap[m] != 0) ++collisions;
    }
    assert(collisions == 71);
    std::cout << "  - All 5 critical single/dual-modifier collisions (incl. RShift+'3'->'#') fixed by begin()+2\n";
}

void VerifyModifierEdgeAndHoldSemantics() {
    std::cout << "[4/5] Verifying modifier-only silence, late-Shift hold, and slot-shift invariance...\n";
    MikanDay12dKernelMirror kernel;
    HIDKeyboardDriverDay12dMirror drv;
    kernel.InitializeKeyboard();
    kernel.AttachDriver(drv);

    // 1. Pressing LShift alone must emit 0 messages
    drv.OnInterruptCompleted(BootKeyboardReport::FromKeys({}, kLShiftBitMask), true);
    kernel.DrainQueue();
    assert(kernel.delivered_messages.empty());

    // 2. Pressing 'a' without Shift, then pressing LShift while holding 'a' -> only lowercase 'a'
    drv.OnInterruptCompleted(BootKeyboardReport::FromKeys({}), true);
    drv.OnInterruptCompleted(BootKeyboardReport::FromKeys({0x04}, 0), true);
    drv.OnInterruptCompleted(BootKeyboardReport::FromKeys({0x04}, kLShiftBitMask), true);
    kernel.DrainQueue();
    assert(kernel.delivered_messages.size() == 1);
    assert(kernel.delivered_messages[0].arg.keyboard.ascii == 'a');

    // 3. While LShift still held, press 'b' (slot shift when 'a' released) -> emits 'B' once
    drv.OnInterruptCompleted(BootKeyboardReport::FromKeys({0x04, 0x05}, kLShiftBitMask), true);
    drv.OnInterruptCompleted(BootKeyboardReport::FromKeys({0x05}, kLShiftBitMask), true);
    drv.OnInterruptCompleted(BootKeyboardReport::FromKeys({}, 0), true);
    kernel.DrainQueue();
    assert(kernel.delivered_messages.size() == 2);
    assert(kernel.delivered_messages[1].arg.keyboard.ascii == 'B');
    assert(kernel.delivered_messages[1].arg.keyboard.modifier == kLShiftBitMask);
    std::cout << "  - Modifier-only silence and hold/slot-shift invariants confirmed\n";
}

void VerifyEndToEndShiftedTyping() {
    std::cout << "[5/5] Verifying E2E day12d mixed-case & symbol typing...\n";
    MikanDay12dKernelMirror kernel;
    HIDKeyboardDriverDay12dMirror drv;
    kernel.InitializeKeyboard();
    kernel.AttachDriver(drv);

    // Build clean explicit typing sequence: "Hello, MikanOS! #1\n[C++20] @KP1" + Ctrl+'a'
    const std::vector<BootKeyboardReport> typing{
        BootKeyboardReport::FromKeys({}, kLShiftBitMask),          // hold LShift
        BootKeyboardReport::FromKeys({0x0B}, kLShiftBitMask),      // 'H'
        BootKeyboardReport::FromKeys({0x08}, 0),                   // 'e'
        BootKeyboardReport::FromKeys({0x0F}, 0),                   // 'l'
        BootKeyboardReport::FromKeys({}, 0),                       // release 'l'
        BootKeyboardReport::FromKeys({0x0F}, 0),                   // 'l'
        BootKeyboardReport::FromKeys({0x12}, 0),                   // 'o'
        BootKeyboardReport::FromKeys({0x36}, 0),                   // ','
        BootKeyboardReport::FromKeys({0x2C}, 0),                   // ' '
        BootKeyboardReport::FromKeys({0x10}, kRShiftBitMask),      // 'M'
        BootKeyboardReport::FromKeys({0x0C}, 0),                   // 'i'
        BootKeyboardReport::FromKeys({0x0E}, 0),                   // 'k'
        BootKeyboardReport::FromKeys({0x04}, 0),                   // 'a'
        BootKeyboardReport::FromKeys({0x11}, 0),                   // 'n'
        BootKeyboardReport::FromKeys({0x12, 0x16}, kLShiftBitMask),// 'O', 'S'
        BootKeyboardReport::FromKeys({0x1E}, kLShiftBitMask),      // '!'
        BootKeyboardReport::FromKeys({0x2C}, 0),                   // ' '
        BootKeyboardReport::FromKeys({}, kRShiftBitMask),          // hold RShift first!
        BootKeyboardReport::FromKeys({0x20}, kRShiftBitMask),      // '#' (0x20 == RShift!)
        BootKeyboardReport::FromKeys({0x1E}, 0),                   // '1'
        BootKeyboardReport::FromKeys({0x28}, 0),                   // '\n'
        BootKeyboardReport::FromKeys({0x2F}, 0),                   // '['
        BootKeyboardReport::FromKeys({0x06}, kLShiftBitMask),      // 'C'
        BootKeyboardReport::FromKeys({0x2E}, kLShiftBitMask),      // '+'
        BootKeyboardReport::FromKeys({}, kLShiftBitMask),          // release '+'
        BootKeyboardReport::FromKeys({0x2E}, kLShiftBitMask),      // '+'
        BootKeyboardReport::FromKeys({0x1F, 0x27}, 0),             // '2', '0'
        BootKeyboardReport::FromKeys({0x30, 0x2C}, 0),             // ']', ' '
        BootKeyboardReport::FromKeys({0x1F}, kLShiftBitMask),      // '@'
        BootKeyboardReport::FromKeys({0x59}, kLShiftBitMask),      // Keypad '1' (Shift-invariant!)
        BootKeyboardReport::FromKeys({0x04}, kLControlBitMask),    // Ctrl+'a' -> ascii='a', modifier=0x01
        BootKeyboardReport::FromKeys({}, 0),
    };
    for (const auto& rep : typing) {
        drv.OnInterruptCompleted(rep, true);
        kernel.DrainQueue();
    }

    assert(kernel.console_stream == "Welcome to MikanOS!\nHello, MikanOS! #1\n[C++20] @1a");
    assert(kernel.delivered_messages.back().arg.keyboard.modifier == kLControlBitMask);
    assert(kernel.delivered_messages.back().arg.keyboard.keycode == 0x04);
    assert(kernel.delivered_messages.back().arg.keyboard.ascii == 'a');
    assert(TranslateCtrlCombo(
               kernel.delivered_messages.back().arg.keyboard.modifier,
               kernel.delivered_messages.back().arg.keyboard.keycode) == 0x01);

    std::cout << "  - Console output verified: \"Hello, MikanOS! #1\\n[C++20] @1a\"\n";
}

}  // namespace mikanos::study::ch12_4

int main() {
    using namespace mikanos::study::ch12_4;
    std::cout << "=== MikanOS Chapter 12.4 (`osbook_day12d`) C++20 Verification ===\n";
    VerifyDiffAndMessageLayout();
    VerifyShiftedKeymapTable();
    VerifyBeginPlus2FixAndCollisions();
    VerifyModifierEdgeAndHoldSemantics();
    VerifyEndToEndShiftedTyping();
    std::cout << "\nAll C++20 Chapter 12.4 Assertions PASSED Successfully!\n";
    return 0;
}

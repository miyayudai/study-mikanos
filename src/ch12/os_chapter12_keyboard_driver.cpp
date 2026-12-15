/**
 * @file os_chapter12_keyboard_driver.cpp
 * @brief Chapter 12.3: USB HID Keyboard Driver (`osbook_day12c`) C++20 Verification
 *
 * Verifies every specification, ABI/struct layout, HID Boot Protocol state machine,
 * `keycode_map[256]` lookup, edge-detection invariant, and fault-injection case
 * in MikanOS `osbook_day12c`:
 * 1. Exact diff invariants from `osbook_day12b` -> `osbook_day12c` (9 files, +67 / -16 lines).
 * 2. `struct Message` 24-byte LP64 layout stability after adding `kKeyPush` and `arg.keyboard`.
 * 3. `keycode_map[256]` (USB HID Usage Page 0x07 -> ASCII, 71 mapped entries incl. keypad & 0x29/0x2A->0x08).
 * 4. `HIDBaseDriver` (`SET_PROTOCOL(0=Boot)`, `kBufferSize=1024`, `in_packet_size_=8`) +
 *    `HIDKeyboardDriver::OnDataReceived()` edge detection, hold suppression, slot shifting,
 *    and `prev_buf.begin()` Fault Injection (`LAlt + 'a'` / `LGUI + 'e'` dropped in `day12c`).
 * 5. `InitializeKeyboard(*main_queue)` lifecycle ordering invariant and E2E console typing trace.
 */

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <iomanip>
#include <iostream>
#include <string>
#include <type_traits>
#include <vector>

namespace mikanos::study::ch12_3 {

// =============================================================================
// 1. MikanOS `osbook_day12b` -> `osbook_day12c` Diff & `Message` Layout
// =============================================================================

struct DiffEntry {
    const char* file;
    int added;
    int deleted;
};

constexpr std::array<DiffEntry, 9> kDay12cDiffs{{
    {"kernel/Makefile", 1, 1},
    {"kernel/acpi.cpp", 0, 2},
    {"kernel/acpi.hpp", 0, 2},
    {"kernel/keyboard.cpp", 38, 0},
    {"kernel/keyboard.hpp", 12, 0},
    {"kernel/main.cpp", 10, 7},
    {"kernel/message.hpp", 6, 0},
    {"kernel/timer.cpp", 0, 2},
    {"kernel/timer.hpp", 0, 2},
}};

constexpr int TotalAdded() noexcept {
    int s = 0;
    for (const auto& d : kDay12cDiffs) s += d.added;
    return s;
}

constexpr int TotalDeleted() noexcept {
    int s = 0;
    for (const auto& d : kDay12cDiffs) s += d.deleted;
    return s;
}

static_assert(kDay12cDiffs.size() == 9);
static_assert(TotalAdded() == 67);
static_assert(TotalDeleted() == 16);
static_assert(TotalAdded() - TotalDeleted() == 51);
static_assert(kDay12cDiffs[3].added == 38 && kDay12cDiffs[4].added == 12);
static_assert(kDay12cDiffs[5].added == 10 && kDay12cDiffs[5].deleted == 7);
static_assert(kDay12cDiffs[6].added == 6 && kDay12cDiffs[6].deleted == 0);

// Exact mirror of `kernel/message.hpp` in `osbook_day12c`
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
            uint8_t keycode;
            char ascii;
        } keyboard;
    } arg;
};

static_assert(sizeof(Message) == 24, "Adding kKeyPush must not increase 24-byte Message size");
static_assert(alignof(Message) == 8);
static_assert(std::is_trivially_copyable_v<Message>);
static_assert(offsetof(Message, type) == 0);
static_assert(offsetof(Message, arg) == 8);
static_assert(sizeof(Message::arg) == 16);
static_assert(Message::kInterruptXHCI == 0);
static_assert(Message::kTimerTimeout == 1);
static_assert(Message::kKeyPush == 2);

// =============================================================================
// 2. Exact `keycode_map[256]` from `osbook_day12c:kernel/keyboard.cpp`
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

constexpr int CountMappedKeys() noexcept {
    int cnt = 0;
    for (char c : kKeycodeMap) {
        if (c != 0) ++cnt;
    }
    return cnt;
}

static_assert(kKeycodeMap[0x00] == 0 && kKeycodeMap[0x01] == 0 && kKeycodeMap[0x03] == 0);
static_assert(kKeycodeMap[0x04] == 'a' && kKeycodeMap[0x1D] == 'z');
static_assert(kKeycodeMap[0x1E] == '1' && kKeycodeMap[0x26] == '9' && kKeycodeMap[0x27] == '0');
static_assert(kKeycodeMap[0x28] == '\n');
static_assert(kKeycodeMap[0x29] == '\b' && kKeycodeMap[0x2A] == 0x08);
static_assert(kKeycodeMap[0x2B] == '\t' && kKeycodeMap[0x2C] == ' ');
static_assert(kKeycodeMap[0x31] == '\\' && kKeycodeMap[0x32] == '#' && kKeycodeMap[0x38] == '/');
static_assert(kKeycodeMap[0x39] == 0 && kKeycodeMap[0x3A] == 0);
static_assert(kKeycodeMap[0x54] == '/' && kKeycodeMap[0x58] == '\n' && kKeycodeMap[0x67] == '=');
static_assert(kKeycodeMap[0x68] == 0 && kKeycodeMap[0xFF] == 0);
static_assert(CountMappedKeys() == 71, "day12c maps exactly 71 HID Usage IDs to non-zero chars");

// =============================================================================
// 3. USB HID Boot Protocol Keyboard Driver Simulator
// =============================================================================

struct BootKeyboardReport {
    uint8_t modifier{0};
    uint8_t reserved{0};
    std::array<uint8_t, 6> keycodes{};

    [[nodiscard]] std::array<uint8_t, 8> ToBytes() const noexcept {
        return {
            modifier,
            reserved,
            keycodes[0],
            keycodes[1],
            keycodes[2],
            keycodes[3],
            keycodes[4],
            keycodes[5],
        };
    }

    [[nodiscard]] static constexpr BootKeyboardReport FromKeys(
        std::initializer_list<uint8_t> keys,
        uint8_t mod = 0) noexcept {
        BootKeyboardReport rep{};
        rep.modifier = mod;
        if (keys.size() > 6) {
            rep.keycodes.fill(0x01);  // ErrorRollOver phantom state
            return rep;
        }
        size_t idx = 0;
        for (uint8_t k : keys) {
            rep.keycodes[idx++] = k;
        }
        return rep;
    }

    [[nodiscard]] bool HasErrorRollOver() const noexcept {
        return std::find(keycodes.begin(), keycodes.end(), uint8_t{0x01}) != keycodes.end();
    }
};

struct SetupDataSim {
    uint8_t bmRequestType{0};
    uint8_t bRequest{0};
    uint16_t wValue{0};
    uint16_t wIndex{0};
    uint16_t wLength{0};
};

class HIDKeyboardDriverMirror {
public:
    static constexpr size_t kBufferSize = 1024;
    static constexpr int kInPacketSize = 8;
    using ObserverType = void(uint8_t keycode);

    explicit HIDKeyboardDriverMirror(int interface_index = 0) noexcept
        : interface_index_{interface_index} {}

    SetupDataSim OnEndpointsConfigured() noexcept {
        initialize_phase_ = 1;
        return SetupDataSim{
            .bmRequestType = 0x21,  // Direction=Out(0), Type=Class(1), Recipient=Interface(1)
            .bRequest = 0x0B,       // kSetProtocol
            .wValue = 0,            // Boot Protocol
            .wIndex = static_cast<uint16_t>(interface_index_),
            .wLength = 0,
        };
    }

    bool OnControlCompleted() noexcept {
        if (initialize_phase_ == 1) {
            initialize_phase_ = 2;
            ++interrupt_in_armed_;
            return true;
        }
        return false;
    }

    void SubscribeKeyPush(std::function<ObserverType> observer) {
        assert(num_observers_ < static_cast<int>(observers_.size()));
        observers_[static_cast<size_t>(num_observers_++)] = std::move(observer);
    }

    std::vector<uint8_t> OnInterruptCompleted(
        const BootKeyboardReport& report,
        bool use_day12c_begin_zero_scan = true) {
        const auto wire = report.ToBytes();
        std::copy(wire.begin(), wire.end(), buf_.begin());

        std::vector<uint8_t> notified;
        const auto scan_begin =
            use_day12c_begin_zero_scan ? previous_buf_.begin() : (previous_buf_.begin() + 2);

        for (int i = 2; i < 8; ++i) {
            const uint8_t key = buf_[static_cast<size_t>(i)];
            if (key == 0) {
                continue;
            }
            if (std::find(scan_begin, previous_buf_.end(), key) != previous_buf_.end()) {
                continue;
            }
            notified.push_back(key);
            NotifyKeyPush(key);
        }

        // Mirror `HIDBaseDriver::OnInterruptCompleted`: copy buf_ -> previous_buf_ & re-arm
        std::copy_n(buf_.begin(), kInPacketSize, previous_buf_.begin());
        ++interrupt_in_armed_;
        return notified;
    }

    [[nodiscard]] int InitializePhase() const noexcept { return initialize_phase_; }
    [[nodiscard]] int NumObservers() const noexcept { return num_observers_; }
    [[nodiscard]] int InterruptInCount() const noexcept { return interrupt_in_armed_; }

private:
    void NotifyKeyPush(uint8_t keycode) {
        for (int i = 0; i < num_observers_; ++i) {
            observers_[static_cast<size_t>(i)](keycode);
        }
    }

    int interface_index_{0};
    int initialize_phase_{0};
    int interrupt_in_armed_{0};
    std::array<uint8_t, kBufferSize> buf_{};
    std::array<uint8_t, kBufferSize> previous_buf_{};
    std::array<std::function<ObserverType>, 4> observers_{};
    int num_observers_{0};
};

// =============================================================================
// 4. `InitializeKeyboard(*main_queue)` & Kernel Console Mirror
// =============================================================================

class MikanDay12cKernelMirror {
public:
    std::function<HIDKeyboardDriverMirror::ObserverType> default_observer{};
    std::deque<Message> main_queue{};
    std::string console_stream{"Welcome to MikanOS!\n"};

    void InitializeKeyboard() {
        default_observer = [this](uint8_t keycode) {
            Message msg{Message::kKeyPush, {}};
            msg.arg.keyboard.keycode = keycode;
            msg.arg.keyboard.ascii = kKeycodeMap[keycode];
            main_queue.push_back(msg);
        };
    }

    void EnumerateUsbKeyboard(HIDKeyboardDriverMirror& drv) {
        if (default_observer) {
            drv.SubscribeKeyPush(default_observer);
        }
        const auto setup = drv.OnEndpointsConfigured();
        assert(setup.bmRequestType == 0x21 && setup.bRequest == 0x0B && setup.wValue == 0);
        assert(drv.OnControlCompleted());
    }

    void DrainQueue() {
        while (!main_queue.empty()) {
            Message msg = main_queue.front();
            main_queue.pop_front();
            if (msg.type == Message::kKeyPush) {
                if (msg.arg.keyboard.ascii != 0) {
                    console_stream.push_back(msg.arg.keyboard.ascii);
                }
            }
        }
    }
};

// =============================================================================
// 5. Verification Suites
// =============================================================================

void VerifyDiffLayoutAndKeycodeMap() {
    std::cout << "[1/5] Verifying day12b->day12c diff, 24B Message layout, and keycode_map[256]...\n";
    Message msg{Message::kKeyPush, {}};
    msg.arg.keyboard.keycode = 0x04;
    msg.arg.keyboard.ascii = kKeycodeMap[0x04];
    assert(msg.type == Message::kKeyPush);
    assert(msg.arg.keyboard.keycode == 0x04);
    assert(msg.arg.keyboard.ascii == 'a');

    for (uint8_t i = 0; i < 26; ++i) {
        assert(kKeycodeMap[0x04u + i] == static_cast<char>('a' + i));
    }
    for (uint8_t i = 0; i < 9; ++i) {
        assert(kKeycodeMap[0x1Eu + i] == static_cast<char>('1' + i));
    }
    assert(kKeycodeMap[0x27] == '0');
    assert(kKeycodeMap[0x29] == '\b' && kKeycodeMap[0x2A] == 0x08);
    std::cout << "  - 9 files (+67/-16), sizeof(Message)=24, mapped keys=" << CountMappedKeys() << "\n";
}

void VerifyBootProtocolAndRollover() {
    std::cout << "[2/5] Verifying USB HID Boot Protocol 8-byte packets & 6KRO phantom state...\n";
    const auto rep6 = BootKeyboardReport::FromKeys({0x04, 0x05, 0x06, 0x07, 0x08, 0x09}, 0x22);
    assert(!rep6.HasErrorRollOver());
    const auto wire = rep6.ToBytes();
    assert(wire[0] == 0x22 && wire[1] == 0x00 && wire[2] == 0x04 && wire[7] == 0x09);

    const auto rep7 = BootKeyboardReport::FromKeys({0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A});
    assert(rep7.HasErrorRollOver());
    assert(rep7.keycodes == (std::array<uint8_t, 6>{1, 1, 1, 1, 1, 1}));

    HIDKeyboardDriverMirror drv(1);
    const auto setup = drv.OnEndpointsConfigured();
    assert(setup.bmRequestType == 0x21 && setup.bRequest == 0x0B && setup.wValue == 0 && setup.wIndex == 1);
    assert(drv.InitializePhase() == 1);
    assert(drv.OnControlCompleted());
    assert(drv.InitializePhase() == 2 && drv.InterruptInCount() == 1);
}

void VerifyEdgeDetectionAndByte0Bug() {
    std::cout << "[3/5] Verifying OnDataReceived edge detection, slot shift & prev_buf[0] fault...\n";
    HIDKeyboardDriverMirror drv_day12c;
    HIDKeyboardDriverMirror drv_fixed;
    std::vector<uint8_t> keys_12c;
    std::vector<uint8_t> keys_fix;
    drv_day12c.SubscribeKeyPush([&keys_12c](uint8_t k) { keys_12c.push_back(k); });
    drv_fixed.SubscribeKeyPush([&keys_fix](uint8_t k) { keys_fix.push_back(k); });

    // Step 1: Press 'a' (0x04)
    drv_day12c.OnInterruptCompleted(BootKeyboardReport::FromKeys({0x04}), true);
    drv_fixed.OnInterruptCompleted(BootKeyboardReport::FromKeys({0x04}), false);
    // Step 2: Hold 'a' + Press 'b' (0x05)
    drv_day12c.OnInterruptCompleted(BootKeyboardReport::FromKeys({0x04, 0x05}), true);
    drv_fixed.OnInterruptCompleted(BootKeyboardReport::FromKeys({0x04, 0x05}), false);
    // Step 3: Release 'a' while holding 'b' -> 'b' shifts from slot 3 to slot 2! Must NOT re-trigger!
    drv_day12c.OnInterruptCompleted(BootKeyboardReport::FromKeys({0x05}), true);
    drv_fixed.OnInterruptCompleted(BootKeyboardReport::FromKeys({0x05}), false);
    // Step 4: Release all
    drv_day12c.OnInterruptCompleted(BootKeyboardReport::FromKeys({}), true);
    drv_fixed.OnInterruptCompleted(BootKeyboardReport::FromKeys({}), false);

    assert((keys_12c == std::vector<uint8_t>{0x04, 0x05}));
    assert((keys_fix == std::vector<uint8_t>{0x04, 0x05}));

    // Fault Injection: Hold LAlt (modifier=0x04), then press 'a' (keycode=0x04)
    keys_12c.clear();
    keys_fix.clear();
    drv_day12c.OnInterruptCompleted(BootKeyboardReport::FromKeys({}, 0x04), true);
    drv_fixed.OnInterruptCompleted(BootKeyboardReport::FromKeys({}, 0x04), false);
    drv_day12c.OnInterruptCompleted(BootKeyboardReport::FromKeys({0x04}, 0x04), true);
    drv_fixed.OnInterruptCompleted(BootKeyboardReport::FromKeys({0x04}, 0x04), false);

    assert(keys_12c.empty() && "day12c prev_buf.begin() scans Byte 0 and drops LAlt+'a'!");
    assert((keys_fix == std::vector<uint8_t>{0x04}) && "begin()+2 fix preserves LAlt+'a'");

    // Same for LGUI (modifier=0x08) + 'e' (keycode=0x08)
    keys_12c.clear();
    keys_fix.clear();
    drv_day12c.OnInterruptCompleted(BootKeyboardReport::FromKeys({}, 0x08), true);
    drv_fixed.OnInterruptCompleted(BootKeyboardReport::FromKeys({}, 0x08), false);
    drv_day12c.OnInterruptCompleted(BootKeyboardReport::FromKeys({0x08}, 0x08), true);
    drv_fixed.OnInterruptCompleted(BootKeyboardReport::FromKeys({0x08}, 0x08), false);
    assert(keys_12c.empty() && "day12c prev_buf.begin() also drops LGUI+'e'!");
    assert((keys_fix == std::vector<uint8_t>{0x08}));

    std::cout << "  - Slot-shift invariance verified; prev_buf[0] bug proved (LAlt+'a', LGUI+'e' dropped)\n";
}

void VerifyInitOrderInvariant() {
    std::cout << "[4/5] Verifying InitializeKeyboard(*main_queue) initialization ordering invariant...\n";

    // Safe order: InitializeKeyboard() BEFORE ProcessEvents() -> NewClassDriver()
    MikanDay12cKernelMirror ok_kernel;
    HIDKeyboardDriverMirror ok_drv;
    ok_kernel.InitializeKeyboard();
    ok_kernel.EnumerateUsbKeyboard(ok_drv);
    assert(ok_drv.NumObservers() == 1);
    ok_drv.OnInterruptCompleted(BootKeyboardReport::FromKeys({0x04}), true);
    ok_kernel.DrainQueue();
    assert(ok_kernel.console_stream == "Welcome to MikanOS!\na");

    // Fault order: ProcessEvents() -> NewClassDriver() BEFORE InitializeKeyboard()
    MikanDay12cKernelMirror bug_kernel;
    HIDKeyboardDriverMirror bug_drv;
    bug_kernel.EnumerateUsbKeyboard(bug_drv);
    bug_kernel.InitializeKeyboard();  // Too late for already-created HIDKeyboardDriver!
    assert(bug_drv.NumObservers() == 0);
    bug_drv.OnInterruptCompleted(BootKeyboardReport::FromKeys({0x04}), true);
    bug_kernel.DrainQueue();
    assert(bug_kernel.console_stream == "Welcome to MikanOS!\n");
    std::cout << "  - Safe order observers=1 vs reversed order observers=0 confirmed!\n";
}

void VerifyEndToEndConsoleEcho() {
    std::cout << "[5/5] Verifying E2E day12c typing echo (`mikan 123\\nabc`, F1 ignored, BS->0x08)...\n";
    MikanDay12cKernelMirror kernel;
    HIDKeyboardDriverMirror drv;
    kernel.InitializeKeyboard();
    kernel.EnumerateUsbKeyboard(drv);

    const std::vector<BootKeyboardReport> seq{
        BootKeyboardReport::FromKeys({0x10}),              // 'm'
        BootKeyboardReport::FromKeys({0x0C}),              // 'i'
        BootKeyboardReport::FromKeys({0x0E}),              // 'k'
        BootKeyboardReport::FromKeys({0x04}),              // 'a'
        BootKeyboardReport::FromKeys({0x11}),              // 'n'
        BootKeyboardReport::FromKeys({0x2C}),              // ' '
        BootKeyboardReport::FromKeys({0x1E, 0x1F, 0x20}),  // '1', '2', '3'
        BootKeyboardReport::FromKeys({0x20}),              // hold '3' -> suppressed
        BootKeyboardReport::FromKeys({0x3A}),              // F1 -> ascii == 0 -> ignored
        BootKeyboardReport::FromKeys({0x28}),              // Enter -> '\n'
        BootKeyboardReport::FromKeys({0x04, 0x05, 0x06}),  // 'a', 'b', 'c'
        BootKeyboardReport::FromKeys({0x2A}),              // Backspace -> 0x08 (day12c quirk)
        BootKeyboardReport::FromKeys({}),                  // release all
    };
    for (const auto& rep : seq) {
        drv.OnInterruptCompleted(rep, true);
        kernel.DrainQueue();
    }

    assert(kernel.console_stream == "Welcome to MikanOS!\nmikan 123\nabc\b");
    std::cout << "  - Final console stream length=" << kernel.console_stream.size()
              << " bytes (matches osbook_day12c Console::PutString)\n";
}

}  // namespace mikanos::study::ch12_3

int main() {
    using namespace mikanos::study::ch12_3;
    std::cout << "=== MikanOS Chapter 12.3 (`osbook_day12c`) C++20 Verification ===\n";
    VerifyDiffLayoutAndKeycodeMap();
    VerifyBootProtocolAndRollover();
    VerifyEdgeDetectionAndByte0Bug();
    VerifyInitOrderInvariant();
    VerifyEndToEndConsoleEcho();
    std::cout << "\nAll C++20 Chapter 12.3 Assertions PASSED Successfully!\n";
    return 0;
}

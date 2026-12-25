/**
 * @file os_chapter12_exercises.cpp
 * @brief Chapter 12 Comprehensive Exercises Implementation & Verification (C++20)
 *
 * Verifies all core systems engineering concepts across Chapter 12 (12.1 - 12.6):
 * 1. ACPI DescriptionHeader (36B), XSDT +36B unaligned memcpy scan & 276B FADT 'FACP' (12.1)
 * 2. ACPI PM Timer 3.579545MHz, 24/32bit wrap wait & 100Hz LAPIC normalization (12.2)
 * 3. USB HID Boot Protocol 8B 6KRO, slot-shift diff, 71-key map & 24B Message (12.3)
 * 4. prev_buf.begin()+2 collision fix, 8-bit modifier masks & shifted map (12.4)
 * 5. constexpr ToColor, DrawTextbox concave 3D bevel & InputTextWindow FSM (12.5)
 * 6. DrawTextCursor {8+8*i,29}/{7,15}, max_chars=17, 0.5s zero-drift & cli/sti (12.6)
 * 7. End-to-End integration pipeline (RSDP -> FADT -> PM Calib -> HID -> Textbox Cursor)
 */

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <queue>
#include <string>
#include <string_view>
#include <vector>

namespace mikanos::exercises::ch12 {

// -----------------------------------------------------------------------------
// 1. ACPI Structures & Validation (Section 12.1)
// -----------------------------------------------------------------------------
struct DescriptionHeader {
  char signature[4];
  uint32_t length;
  uint8_t revision;
  uint8_t checksum;
  char oem_id[6];
  char oem_table_id[8];
  uint32_t oem_revision;
  uint32_t creator_id;
  uint32_t creator_revision;

  bool IsValid(const char* expected_signature) const {
    if (std::strncmp(signature, expected_signature, 4) != 0) {
      return false;
    }
    if (length < sizeof(DescriptionHeader)) {
      return false;
    }
    const auto* bytes = reinterpret_cast<const uint8_t*>(this);
    uint8_t sum = 0;
    for (uint32_t i = 0; i < length; ++i) {
      sum = static_cast<uint8_t>(sum + bytes[i]);
    }
    return sum == 0;
  }
} __attribute__((packed));

struct FADT {
  DescriptionHeader header;
  char reserved1[76 - sizeof(DescriptionHeader)];
  uint32_t pm_tmr_blk;
  char reserved2[112 - 80];
  uint32_t flags;
  char reserved3[276 - 116];
} __attribute__((packed));

static_assert(sizeof(DescriptionHeader) == 36);
static_assert(sizeof(FADT) == 276);
static_assert(offsetof(FADT, pm_tmr_blk) == 76);
static_assert(offsetof(FADT, flags) == 112);

constexpr uint32_t kTmrValExtBit = 1u << 8;

inline void FinalizeChecksum(uint8_t* table, uint32_t length) {
  table[9] = 0;
  uint8_t sum = 0;
  for (uint32_t i = 0; i < length; ++i) {
    sum = static_cast<uint8_t>(sum + table[i]);
  }
  table[9] = static_cast<uint8_t>(0u - sum);
}

inline uint64_t ReadXsdtEntryUnaligned(const uint8_t* xsdt, std::size_t index) {
  const std::size_t offset = sizeof(DescriptionHeader) + index * sizeof(uint64_t);
  uint64_t value = 0;
  std::memcpy(&value, xsdt + offset, sizeof(value));
  return value;
}

void Test1_AcpiFadtAndXsdt() {
  std::cout << "[Test 1] ACPI DescriptionHeader (36B), XSDT +36B & FADT (276B) (12.1)... ";

  // Build valid 276-byte FADT ("FACP")
  std::array<uint8_t, sizeof(FADT)> fadt_buf{};
  DescriptionHeader fadt_hdr{};
  std::memcpy(fadt_hdr.signature, "FACP", 4);
  fadt_hdr.length = sizeof(FADT);
  fadt_hdr.revision = 5;
  std::memcpy(fadt_hdr.oem_id, "BOCHS ", 6);
  std::memcpy(fadt_hdr.oem_table_id, "BXPC    ", 8);
  std::memcpy(fadt_buf.data(), &fadt_hdr, sizeof(fadt_hdr));

  const uint32_t pm_tmr_blk = 0x0608u;
  const uint32_t flags = 0x00000001u;  // Bit 8 = 0 => 24-bit PM timer
  std::memcpy(fadt_buf.data() + 76, &pm_tmr_blk, sizeof(pm_tmr_blk));
  std::memcpy(fadt_buf.data() + 112, &flags, sizeof(flags));
  FinalizeChecksum(fadt_buf.data(), sizeof(FADT));

  const auto* fadt = reinterpret_cast<const FADT*>(fadt_buf.data());
  assert(fadt->header.IsValid("FACP"));
  assert(!fadt->header.IsValid("FADT"));
  assert(fadt->pm_tmr_blk == 0x0608u);
  assert((fadt->flags & kTmrValExtBit) == 0u);

  // Build valid XSDT referencing MADT ("APIC") and FADT ("FACP")
  const uint64_t addr_fadt = reinterpret_cast<uintptr_t>(fadt_buf.data());
  const uint64_t addr_dummy = 0x00000000BFE01000ull;
  std::array<uint8_t, sizeof(DescriptionHeader) + 2 * sizeof(uint64_t)> xsdt_buf{};
  DescriptionHeader xsdt_hdr{};
  std::memcpy(xsdt_hdr.signature, "XSDT", 4);
  xsdt_hdr.length = static_cast<uint32_t>(xsdt_buf.size());
  xsdt_hdr.revision = 1;
  std::memcpy(xsdt_buf.data(), &xsdt_hdr, sizeof(xsdt_hdr));
  std::memcpy(xsdt_buf.data() + 36, &addr_dummy, sizeof(addr_dummy));
  std::memcpy(xsdt_buf.data() + 44, &addr_fadt, sizeof(addr_fadt));
  FinalizeChecksum(xsdt_buf.data(), static_cast<uint32_t>(xsdt_buf.size()));

  const auto* xsdt_desc = reinterpret_cast<const DescriptionHeader*>(xsdt_buf.data());
  assert(xsdt_desc->IsValid("XSDT"));
  assert((xsdt_desc->length - sizeof(DescriptionHeader)) / sizeof(uint64_t) == 2);
  static_assert((sizeof(DescriptionHeader) % 8) == 4);

  assert(ReadXsdtEntryUnaligned(xsdt_buf.data(), 0) == addr_dummy);
  assert(ReadXsdtEntryUnaligned(xsdt_buf.data(), 1) == addr_fadt);

  // Corrupt one byte -> checksum fails
  auto corrupted = fadt_buf;
  corrupted[100] ^= 0x01u;
  assert(!reinterpret_cast<const DescriptionHeader*>(corrupted.data())->IsValid("FACP"));

  std::cout << "PASSED\n";
}

// -----------------------------------------------------------------------------
// 2. ACPI PM Timer Calibration & Wrap-Around Wait (Section 12.2)
// -----------------------------------------------------------------------------
constexpr uint64_t kPMTimerFreq = 3579545ull;
constexpr uint64_t kTimerFreq = 100ull;

struct PmWaitResult {
  uint64_t start;
  uint64_t end;
  bool wrapped;
  uint64_t elapsed_ticks;
};

inline PmWaitResult SimulateWaitMs(uint64_t start_raw, uint64_t msec, bool is_32bit) {
  const uint64_t mask = is_32bit ? 0xffffffffull : 0x00ffffffull;
  const uint64_t start = start_raw & mask;
  uint64_t end = (start + (kPMTimerFreq * msec) / 1000ull) & mask;
  const bool wrapped = (end < start);
  const uint64_t modulus = is_32bit ? (1ull << 32) : (1ull << 24);
  const uint64_t elapsed = wrapped ? (modulus - start + end) : (end - start);
  return {start, end, wrapped, elapsed};
}

void Test2_PmTimerAndLapicCalibration() {
  std::cout << "[Test 2] ACPI PM Timer 3.579545MHz, Wrap-Around & 100Hz Calibration (12.2)... ";

  static_assert((kPMTimerFreq * 100ull) / 1000ull == 357954ull);
  const double wrap24_s = static_cast<double>(1ull << 24) / static_cast<double>(kPMTimerFreq);
  const double wrap32_s = static_cast<double>(1ull << 32) / static_cast<double>(kPMTimerFreq);
  assert(std::abs(wrap24_s - 4.686969) < 1e-4);
  assert(std::abs(wrap32_s - 1199.864) < 1e-2);

  // 24-bit wrap-around test starting near 0x00FFFFFF
  const auto w24 = SimulateWaitMs(0x00fc0000ull, 100, false);
  assert(w24.wrapped);
  assert(w24.elapsed_ticks == 357954ull);

  // 32-bit large msec multiplication test (no 32-bit overflow!)
  const auto w32 = SimulateWaitMs(0xffff0000ull, 1200, true);
  assert(w32.wrapped);
  assert(w32.elapsed_ticks == (kPMTimerFreq * 1200ull) / 1000ull);

  // Normalize 4 environments (24 MHz .. 1.0 GHz, 41.7x spread) to 100 Hz (10 ms/tick)
  constexpr std::array<uint64_t, 4> kBusFreqs{{
      24'000'000ull, 100'000'000ull, 250'000'000ull, 1'000'000'000ull
  }};
  const double actual_window_s = static_cast<double>(357954ull) / static_cast<double>(kPMTimerFreq);
  for (uint64_t bus_hz : kBusFreqs) {
    const uint64_t elapsed_counts =
        static_cast<uint64_t>(std::floor(static_cast<double>(bus_hz) * actual_window_s));
    const uint64_t lapic_timer_freq = elapsed_counts * 10ull;
    const uint64_t initial_count = lapic_timer_freq / kTimerFreq;
    const double tick_ms = (static_cast<double>(initial_count) / static_cast<double>(bus_hz)) * 1000.0;
    assert(std::abs(tick_ms - 10.0) < 0.01);
  }
  const double spread = static_cast<double>(kBusFreqs.back()) / static_cast<double>(kBusFreqs.front());
  assert(std::abs(spread - (1000.0 / 24.0)) < 0.01);

  std::cout << "PASSED\n";
}

// -----------------------------------------------------------------------------
// 3 & 4. USB HID Keyboard Driver, Modifiers & Message 24B (Sections 12.3 & 12.4)
// -----------------------------------------------------------------------------
constexpr uint8_t kLControlBitMask = 0x01u;
constexpr uint8_t kLShiftBitMask   = 0x02u;
constexpr uint8_t kLAltBitMask     = 0x04u;
constexpr uint8_t kLGUIBitMask     = 0x08u;
constexpr uint8_t kRControlBitMask = 0x10u;
constexpr uint8_t kRShiftBitMask   = 0x20u;
constexpr uint8_t kRAltBitMask     = 0x40u;
constexpr uint8_t kRGUIBitMask     = 0x80u;
constexpr uint8_t kShiftBitMask    = kLShiftBitMask | kRShiftBitMask;

static_assert(kShiftBitMask == 0x22u);

constexpr std::array<char, 256> MakeKeycodeMap() {
  std::array<char, 256> m{};
  // Letters a..z (0x04..0x1D)
  for (int i = 0; i < 26; ++i) m[0x04 + i] = static_cast<char>('a' + i);
  // Digits 1..9, 0 (0x1E..0x27)
  for (int i = 0; i < 9; ++i) m[0x1E + i] = static_cast<char>('1' + i);
  m[0x27] = '0';
  // Controls & punctuation
  m[0x28] = '\n';
  m[0x29] = '\b';  // day12c/d assigns Escape to '\b'
  m[0x2A] = '\b';  // Backspace
  m[0x2B] = '\t';
  m[0x2C] = ' ';
  m[0x2D] = '-'; m[0x2E] = '='; m[0x2F] = '['; m[0x30] = ']';
  m[0x31] = '\\'; m[0x32] = '#'; m[0x33] = ';'; m[0x34] = '\'';
  m[0x35] = '`'; m[0x36] = ','; m[0x37] = '.'; m[0x38] = '/';
  // Keypad & Non-US
  m[0x54] = '/'; m[0x55] = '*'; m[0x56] = '-'; m[0x57] = '+'; m[0x58] = '\n';
  for (int i = 0; i < 9; ++i) m[0x59 + i] = static_cast<char>('1' + i);
  m[0x62] = '0'; m[0x63] = '.'; m[0x64] = '\\'; m[0x67] = '=';
  return m;
}

constexpr std::array<char, 256> MakeKeycodeMapShifted() {
  std::array<char, 256> m = MakeKeycodeMap();
  for (int i = 0; i < 26; ++i) m[0x04 + i] = static_cast<char>('A' + i);
  constexpr char kShiftedDigits[] = "!@#$%^&*()";
  for (int i = 0; i < 10; ++i) m[0x1E + i] = kShiftedDigits[i];
  m[0x2D] = '_'; m[0x2E] = '+'; m[0x2F] = '{'; m[0x30] = '}';
  m[0x31] = '|'; m[0x32] = '~'; m[0x33] = ':'; m[0x34] = '"';
  m[0x35] = '~'; m[0x36] = '<'; m[0x37] = '>'; m[0x38] = '?';
  return m;
}

constexpr auto kKeycodeMap = MakeKeycodeMap();
constexpr auto kKeycodeMapShifted = MakeKeycodeMapShifted();

constexpr int CountNonZero(const std::array<char, 256>& arr) {
  int c = 0;
  for (char ch : arr) {
    if (ch != '\0') ++c;
  }
  return c;
}
constexpr int CountDiff(const std::array<char, 256>& a, const std::array<char, 256>& b) {
  int c = 0;
  for (std::size_t i = 0; i < 256; ++i) {
    if (a[i] != b[i]) ++c;
  }
  return c;
}

static_assert(CountNonZero(kKeycodeMap) == 71);
static_assert(CountNonZero(kKeycodeMapShifted) == 71);
static_assert(CountDiff(kKeycodeMap, kKeycodeMapShifted) == 48);
static_assert(CountNonZero(kKeycodeMap) - CountDiff(kKeycodeMap, kKeycodeMapShifted) == 23);

struct Message {
  enum Type {
    kInterruptXHCI = 0,
    kTimerTimeout = 1,
    kKeyPush = 2,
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

static_assert(sizeof(Message) == 24);
static_assert(alignof(Message) == 8);
static_assert(offsetof(Message, arg) == 8);

struct KeyEvent {
  uint8_t modifier;
  uint8_t keycode;
  char ascii;
};

inline std::vector<KeyEvent> ProcessHidReport(
    const std::array<uint8_t, 8>& prev_buf,
    const std::array<uint8_t, 8>& cur_buf,
    bool bug_scan_from_byte0) {
  std::vector<KeyEvent> events;
  // Detect ErrorRollOver (0x01)
  if (cur_buf[2] == 0x01u) {
    return events;
  }
  const auto scan_begin = bug_scan_from_byte0 ? prev_buf.begin() : (prev_buf.begin() + 2);
  const uint8_t modifier = cur_buf[0];
  const bool shift = (modifier & kShiftBitMask) != 0;
  for (std::size_t i = 2; i < 8; ++i) {
    const uint8_t key = cur_buf[i];
    if (key == 0) continue;
    if (std::find(scan_begin, prev_buf.end(), key) == prev_buf.end()) {
      const char ch = shift ? kKeycodeMapShifted[key] : kKeycodeMap[key];
      events.push_back({modifier, key, ch});
    }
  }
  return events;
}

void Test3_UsbHidKeyboardAndMessage() {
  std::cout << "[Test 3] USB HID Boot 8B (6KRO), Slot-Shift & 24B Message (12.3)... ";

  // Press 'a' (0x04) and 'b' (0x05)
  std::array<uint8_t, 8> r0{0, 0, 0, 0, 0, 0, 0, 0};
  std::array<uint8_t, 8> r1{0, 0, 0x04, 0x05, 0, 0, 0, 0};
  auto ev1 = ProcessHidReport(r0, r1, false);
  assert(ev1.size() == 2 && ev1[0].ascii == 'a' && ev1[1].ascii == 'b');

  // Release 'a'; 'b' shifts left from slot 3 -> slot 2 (must NOT emit duplicate 'b'!)
  std::array<uint8_t, 8> r2{0, 0, 0x05, 0, 0, 0, 0, 0};
  auto ev2 = ProcessHidReport(r1, r2, false);
  assert(ev2.empty());

  // 7-key rollover ErrorRollOver (0x01)
  std::array<uint8_t, 8> rollover{0, 0, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01};
  auto ev_ro = ProcessHidReport(r2, rollover, false);
  assert(ev_ro.empty());

  // Escape (0x29) and Backspace (0x2A) mapping
  assert(kKeycodeMap[0x29] == '\b' && kKeycodeMap[0x2A] == '\b');

  std::cout << "PASSED\n";
}

void Test4_ModifierKeysAndCollisionFix() {
  std::cout << "[Test 4] prev_buf.begin()+2 Fix & Shifted Keymap (12.4)... ";

  // The 4 Byte-0 modifier collisions: LAlt+'a', LGUI+'e', RCtrl+'m', RShift+'3'
  struct CollisionCase {
    uint8_t mod;
    uint8_t key;
    char expected_fixed;
  };
  constexpr std::array<CollisionCase, 4> kCases{{
      {kLAltBitMask, 0x04, 'a'},
      {kLGUIBitMask, 0x08, 'e'},
      {kRControlBitMask, 0x10, 'm'},
      {kRShiftBitMask, 0x20, '#'},
  }};

  int buggy_drops = 0;
  int fixed_drops = 0;
  for (const auto& c : kCases) {
    std::array<uint8_t, 8> mod_only{c.mod, 0, 0, 0, 0, 0, 0, 0};
    std::array<uint8_t, 8> mod_plus_key{c.mod, 0, c.key, 0, 0, 0, 0, 0};

    auto ev_bug = ProcessHidReport(mod_only, mod_plus_key, true);
    if (ev_bug.empty()) ++buggy_drops;

    auto ev_fix = ProcessHidReport(mod_only, mod_plus_key, false);
    if (ev_fix.empty()) {
      ++fixed_drops;
    } else {
      assert(ev_fix[0].ascii == c.expected_fixed);
    }
  }
  assert(buggy_drops == 4);
  assert(fixed_drops == 0);

  // Verify 0x32 and 0x35 both map to '~' under Shift
  assert(kKeycodeMapShifted[0x32] == '~' && kKeycodeMapShifted[0x35] == '~');

  std::cout << "PASSED\n";
}

// -----------------------------------------------------------------------------
// 5 & 6. Textbox Bevel, Blinking Cursor, Zero-Drift & cli/sti (12.5 & 12.6)
// -----------------------------------------------------------------------------
struct PixelColor {
  uint8_t r;
  uint8_t g;
  uint8_t b;
  constexpr bool operator==(const PixelColor&) const = default;
};

constexpr PixelColor ToColor(uint32_t c) {
  return {
      static_cast<uint8_t>((c >> 16) & 0xffu),
      static_cast<uint8_t>((c >> 8) & 0xffu),
      static_cast<uint8_t>(c & 0xffu),
  };
}

static_assert(ToColor(0x848484u) == PixelColor{0x84, 0x84, 0x84});
static_assert(ToColor(0xc6c6c6u) == PixelColor{0xc6, 0xc6, 0xc6});
static_assert(ToColor(0xffffffu) == PixelColor{0xff, 0xff, 0xff});

class MiniWindow {
 public:
  static constexpr int kWidth = 160;
  static constexpr int kHeight = 52;
  static constexpr int kTbX = 4;
  static constexpr int kTbY = 24;
  static constexpr int kTbW = 152;
  static constexpr int kTbH = 24;
  static constexpr int kMaxCharsDay12e = (kWidth - 16) / 8;
  static constexpr int kMaxCharsDay12f = (kWidth - 16) / 8 - 1;

  MiniWindow() : pixels_(kWidth * kHeight, ToColor(0xc6c6c6u)) {
    DrawTextbox(kTbX, kTbY, kTbW, kTbH);
  }

  void WritePixel(int x, int y, PixelColor c) {
    if (x >= 0 && x < kWidth && y >= 0 && y < kHeight) {
      pixels_[static_cast<std::size_t>(y * kWidth + x)] = c;
    }
  }

  PixelColor ReadPixel(int x, int y) const {
    return pixels_[static_cast<std::size_t>(y * kWidth + x)];
  }

  void FillRect(int x, int y, int w, int h, PixelColor c) {
    for (int dy = 0; dy < h; ++dy) {
      for (int dx = 0; dx < w; ++dx) {
        WritePixel(x + dx, y + dy, c);
      }
    }
  }

  void DrawTextbox(int px, int py, int sx, int sy) {
    // Exact mirror of osbook_day12e:kernel/window.cpp DrawTextbox
    FillRect(px + 1, py + 1, sx - 2, sy - 2, ToColor(0xffffffu));
    FillRect(px, py, sx, 1, ToColor(0x848484u));
    FillRect(px, py, 1, sy, ToColor(0x848484u));
    FillRect(px, py + sy, sx, 1, ToColor(0xc6c6c6u));
    FillRect(px + sx, py, 1, sy, ToColor(0xc6c6c6u));
  }

  void DrawTextCursor(int slot_idx, bool visible) {
    const PixelColor c = visible ? ToColor(0x000000u) : ToColor(0xffffffu);
    FillRect(8 + 8 * slot_idx, 29, 7, 15, c);
  }

  void InputChar(char c, bool with_cursor, bool omit_erase_bug = false) {
    const int max_chars = with_cursor ? kMaxCharsDay12f : kMaxCharsDay12e;
    if (c == '\b' && index_ > 0) {
      if (with_cursor && !omit_erase_bug) DrawTextCursor(index_, false);
      --index_;
      FillRect(8 + 8 * index_, 30, 8, 16, ToColor(0xffffffu));
      text_.pop_back();
      if (with_cursor) DrawTextCursor(index_, true);
    } else if (c >= ' ' && index_ < max_chars) {
      if (with_cursor && !omit_erase_bug) DrawTextCursor(index_, false);
      // Paint a simplified glyph block so slot pixels differ from white
      FillRect(8 + 8 * index_ + 1, 32, 6, 12, ToColor(0x111111u));
      text_.push_back(c);
      ++index_;
      if (with_cursor) DrawTextCursor(index_, true);
    }
  }

  int Index() const { return index_; }
  const std::string& Text() const { return text_; }

 private:
  std::vector<PixelColor> pixels_;
  int index_{0};
  std::string text_;
};

static_assert(MiniWindow::kMaxCharsDay12e == 18);
static_assert(MiniWindow::kMaxCharsDay12f == 17);

void Test5_TextboxBevelAndInputFsm() {
  std::cout << "[Test 5] constexpr ToColor, Concave Bevel & InputTextWindow FSM (12.5)... ";

  MiniWindow win;
  assert(win.ReadPixel(4, 24) == ToColor(0x848484u));   // top-left outer dark
  assert(win.ReadPixel(4, 48) == ToColor(0xc6c6c6u));   // bottom border (pos+{0,size.y})
  assert(win.ReadPixel(156, 24) == ToColor(0xc6c6c6u)); // right border (pos+{size.x,0})
  assert(win.ReadPixel(10, 32) == ToColor(0xffffffu));  // white inner background

  // Input "Hi!X", ignore control chars, backspace 'X' -> "Hi!"
  win.InputChar('\x01', false);  // ignored (< ' ')
  win.InputChar('\t', false);    // ignored (< ' ')
  win.InputChar('H', false);
  win.InputChar('i', false);
  win.InputChar('!', false);
  win.InputChar('X', false);
  win.InputChar('\b', false);
  assert(win.Text() == "Hi!");
  assert(win.Index() == 3);
  // Slot 3 must be completely blank white after backspace
  assert(win.ReadPixel(8 + 8 * 3 + 2, 34) == ToColor(0xffffffu));

  // Saturation at max_chars = 18 (day12e)
  for (int i = 0; i < 20; ++i) win.InputChar('a', false);
  assert(win.Index() == 18);

  std::cout << "PASSED\n";
}

void Test6_CursorGeometryBlinkAndCliSti() {
  std::cout << "[Test 6] Cursor {8+8*i,29}/{7,15}, max_chars=17, 0.5s Blink & cli/sti (12.6)... ";

  MiniWindow win;
  win.DrawTextCursor(0, true);
  assert(win.ReadPixel(8, 29) == ToColor(0x000000u));
  assert(win.ReadPixel(14, 43) == ToColor(0x000000u));
  assert(win.ReadPixel(15, 29) == ToColor(0xffffffu));  // width=7px (x=8..14)

  // Typing 18 chars saturates at 17; right border at x=156 remains intact!
  for (int i = 0; i < 20; ++i) win.InputChar('Z', true);
  assert(win.Index() == 17);
  assert(win.ReadPixel(156, 35) == ToColor(0xc6c6c6u));

  // Ghosting fault check: omit DrawTextCursor(false) before typing
  MiniWindow ghost_win;
  ghost_win.DrawTextCursor(0, true);
  ghost_win.InputChar('A', true, /*omit_erase_bug=*/true);
  // Top row y=29 at slot 0 still black because glyph starts at y=30
  assert(ghost_win.ReadPixel(8, 29) == ToColor(0x000000u));

  // Clean input clears y=29
  MiniWindow clean_win;
  clean_win.DrawTextCursor(0, true);
  clean_win.InputChar('A', true, /*omit_erase_bug=*/false);
  assert(clean_win.ReadPixel(8, 29) == ToColor(0xffffffu));

  // 0.5s zero-drift vs naive drift over 20 cycles (19 re-registrations) with jitter {1,2,3}
  constexpr std::array<int, 3> kJitter{{1, 2, 3}};
  constexpr int kPeriod = 50;
  int scheduled_zero = kPeriod;
  int scheduled_naive = kPeriod;
  for (int c = 0; c < 19; ++c) {
    const int j = kJitter[static_cast<std::size_t>(c % 3)];
    const int actual_naive = scheduled_naive + j;
    scheduled_zero += kPeriod;                 // msg.arg.timer.timeout + kTimer05Sec
    scheduled_naive = actual_naive + kPeriod;  // CurrentTick() + kTimer05Sec
  }
  assert(scheduled_zero == 20 * kPeriod);
  assert(scheduled_naive - scheduled_zero == 37);

  // cli/sti critical section check for TimerManager::AddTimer
  struct TimerEntry {
    uint64_t timeout;
    int value;
    bool operator<(const TimerEntry& rhs) const { return timeout > rhs.timeout; }
  };
  bool in_cli = false;
  bool race_detected = false;
  std::priority_queue<TimerEntry> pq;
  pq.push({std::numeric_limits<uint64_t>::max(), -1});

  auto add_timer_safe = [&](uint64_t timeout, int value) {
    in_cli = true;
    pq.push({timeout, value});
    in_cli = false;
  };
  auto try_irq_tick = [&]() {
    if (in_cli) {
      race_detected = true;
    }
  };
  add_timer_safe(50, 1);
  try_irq_tick();
  assert(!race_detected);
  assert(pq.top().timeout == 50 && pq.top().value == 1);

  std::cout << "PASSED\n";
}

// -----------------------------------------------------------------------------
// 7. End-to-End Integration Pipeline (12.1 -> 12.6)
// -----------------------------------------------------------------------------
void Test7_EndToEndDay12fPipeline() {
  std::cout << "[Test 7] E2E Integration (FADT -> PM Calib -> HID+Shift -> Cursor) ... ";

  // 1) PM timer calibrates 1 GHz LAPIC to 100 Hz (10ms/tick)
  const auto w = SimulateWaitMs(0x00100000ull, 100, false);
  const uint64_t elapsed_lapic =
      static_cast<uint64_t>(std::floor(1'000'000'000.0 * (static_cast<double>(w.elapsed_ticks) / kPMTimerFreq)));
  const uint64_t init_count = (elapsed_lapic * 10ull) / kTimerFreq;
  assert(init_count == 9'999'986ull);

  // 2) HID sequence typing "Os!" with Shift + 'o', 's', Shift + '1', 'x', Backspace
  const std::vector<std::array<uint8_t, 8>> reports = {
      {0, 0, 0, 0, 0, 0, 0, 0},
      {kLShiftBitMask, 0, 0, 0, 0, 0, 0, 0},
      {kLShiftBitMask, 0, 0x12, 0, 0, 0, 0, 0},  // 'O'
      {0, 0, 0x16, 0, 0, 0, 0, 0},               // 's'
      {kRShiftBitMask, 0, 0x1E, 0, 0, 0, 0, 0},  // '!'
      {0, 0, 0x1B, 0, 0, 0, 0, 0},               // 'x'
      {0, 0, 0x2A, 0, 0, 0, 0, 0},               // '\b'
  };

  MiniWindow tb;
  tb.DrawTextCursor(0, true);
  for (std::size_t i = 1; i < reports.size(); ++i) {
    for (const auto& ev : ProcessHidReport(reports[i - 1], reports[i], false)) {
      tb.InputChar(ev.ascii, true);
    }
  }
  assert(tb.Text() == "Os!");
  assert(tb.Index() == 3);

  std::cout << "PASSED\n";
}

}  // namespace mikanos::exercises::ch12

int main(int argc, char* argv[]) {
  (void)argc;
  (void)argv;
  using namespace mikanos::exercises::ch12;
  Test1_AcpiFadtAndXsdt();
  Test2_PmTimerAndLapicCalibration();
  Test3_UsbHidKeyboardAndMessage();
  Test4_ModifierKeysAndCollisionFix();
  Test5_TextboxBevelAndInputFsm();
  Test6_CursorGeometryBlinkAndCliSti();
  Test7_EndToEndDay12fPipeline();
  std::cout << "All Chapter 12 exercises verified successfully.\n";
  return 0;
}

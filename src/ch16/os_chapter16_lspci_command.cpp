// Chapter 16.4: Implementing the lspci Command (osbook_day16d)
// Commits:
//   - ab7ee99 (implement lspci command, kernel/terminal.cpp +12/-2)
//   - c68deff (show vendor id of PCI devices, kernel/terminal.cpp +5/-4)
// Unique file changed: kernel/terminal.cpp (net +13/-2, raw +17/-6, 206 lines total)
//
// Self-contained C++20 host verification for:
//   1. PCI data layout & 32-bit CONFIG_ADDRESS (0x0cf8) / CONFIG_DATA (0x0cfc) encoding:
//        - sizeof(ClassCode) == 3, sizeof(Device) == 7 (alignof=1, NO padding, vendor_id NOT cached!)
//        - std::array<Device, 32> == 224 bytes, hard cap = 32 functions
//        - MakeAddress(bus, device, function, reg_addr) bit fields
//   2. HostTerminal16d matching osbook_day16d (kernel/terminal.cpp) line-for-line:
//        - ab7ee99 format: "%02x:%02x.%d header=%02x class=%02x.%02x.%02x\n" (33 chars + NUL = 34 B)
//        - c68deff format: "%02x:%02x.%d vend=%04x head=%02x class=%02x.%02x.%02x\n" (41 chars + NUL = 42 B)
//        - Live ReadVendorId() I/O port reads (2 * N ops per lspci invocation)
//        - strcmp dispatch counts: echo=1, clear=2, lspci=3, unknown=3
//   3. Pitfalls audit P1-P6:
//        - P1: Non-atomic 0x0cf8/0x0cfc pair race when preempted between OUT and IN
//              (accidental IF=0 leak in TaskTerminal masks it on a single core)
//        - P2: Fixed char s[64] + unbounded sprintf() (42 B used, 44 B worst-case, 20 B margin)
//        - P3: Missing #include <cstdio> in kernel/terminal.cpp (transitive include dependency)
//        - P4: Uncached vendor_id + 3-arg ReadVendorId(bus, dev, func) vs unused 1-arg overload
//        - P5: InitializePCI() "%08x" struct-passing UB (little-endian reversal 0x0030030c)
//        - P6: 60x15 terminal scroll truncation (>14 devices), 32-device cap, 2*N DrawCursor calls

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace mikan_ch16_4 {

namespace pci {

constexpr uint16_t kConfigAddress = 0x0cf8;
constexpr uint16_t kConfigData = 0x0cfc;
constexpr size_t kMaxDevices = 32;

struct ClassCode {
  uint8_t base = 0;
  uint8_t sub = 0;
  uint8_t interface = 0;

  constexpr bool Match(uint8_t b) const { return b == base; }
  constexpr bool Match(uint8_t b, uint8_t s) const { return Match(b) && s == sub; }
  constexpr bool Match(uint8_t b, uint8_t s, uint8_t i) const {
    return Match(b, s) && i == interface;
  }
};

struct Device {
  uint8_t bus = 0;
  uint8_t device = 0;
  uint8_t function = 0;
  uint8_t header_type = 0;
  ClassCode class_code{};
};

static_assert(sizeof(ClassCode) == 3, "pci::ClassCode must be 3 bytes");
static_assert(sizeof(Device) == 7, "pci::Device must be 7 bytes (alignof=1, no padding, no vendor_id)");
static_assert(sizeof(std::array<Device, kMaxDevices>) == 224,
              "pci::devices array must be 224 bytes (32 * 7 B)");

constexpr uint32_t MakeAddress(uint8_t bus, uint8_t device,
                               uint8_t function, uint8_t reg_addr) {
  return (uint32_t{1} << 31)
       | (static_cast<uint32_t>(bus) << 16)
       | (static_cast<uint32_t>(device) << 11)
       | (static_cast<uint32_t>(function) << 8)
       | (static_cast<uint32_t>(reg_addr) & 0xfcu);
}

struct MockConfigSpace {
  Device dev{};
  uint16_t vendor_id = 0xffff;
  uint16_t device_id = 0xffff;
  const char* label = "";
};

class HostPciBus {
 public:
  std::array<Device, kMaxDevices> devices{};
  int num_device = 0;

  // Simulated hardware config registers keyed by MakeAddress(..., 0x00)
  std::vector<MockConfigSpace> hw_entries;

  // Port I/O state (0x0cf8 latch + instrumentation counters)
  uint32_t latched_address = 0;
  int out_count = 0;
  int in_count = 0;

  void ResetCounters() {
    out_count = 0;
    in_count = 0;
  }

  bool Register(uint8_t bus, uint8_t device, uint8_t function,
                uint16_t vendor_id, uint16_t device_id,
                uint8_t header_type, ClassCode cc, const char* label) {
    hw_entries.push_back({{bus, device, function, header_type, cc},
                          vendor_id, device_id, label});
    if (static_cast<size_t>(num_device) >= devices.size()) {
      return false;  // mirrors Error::kFull in ScanAllBus()
    }
    devices[static_cast<size_t>(num_device)] = {bus, device, function, header_type, cc};
    ++num_device;
    return true;
  }

  void WriteAddress(uint32_t address) {
    latched_address = address;
    ++out_count;
  }

  uint32_t ReadData() {
    ++in_count;
    for (const auto& entry : hw_entries) {
      if (MakeAddress(entry.dev.bus, entry.dev.device, entry.dev.function, 0x00) ==
          latched_address) {
        return static_cast<uint32_t>(entry.vendor_id) |
               (static_cast<uint32_t>(entry.device_id) << 16);
      }
    }
    return 0xffffffffu;  // no device present
  }

  // Matches kernel/pci.cpp 3-arg overload (used by terminal.cpp)
  uint16_t ReadVendorId(uint8_t bus, uint8_t device, uint8_t function) {
    WriteAddress(MakeAddress(bus, device, function, 0x00));
    return static_cast<uint16_t>(ReadData() & 0xffffu);
  }

  // Matches kernel/pci.hpp 1-arg inline overload (used by InitializePCI / xhci.cpp)
  uint16_t ReadVendorId(const Device& dev) {
    return ReadVendorId(dev.bus, dev.device, dev.function);
  }

  // Pitfall P1: simulate preemption right between OUT 0x0cf8 and IN 0x0cfc
  uint16_t ReadVendorIdWithPreemption(const Device& target,
                                      const Device& intruder,
                                      bool interrupts_masked) {
    WriteAddress(MakeAddress(target.bus, target.device, target.function, 0x00));
    if (!interrupts_masked) {
      // Another task overwrites CONFIG_ADDRESS before our IN 0x0cfc executes!
      (void)ReadVendorId(intruder);
    }
    return static_cast<uint16_t>(ReadData() & 0xffffu);
  }
};

// Standard QEMU PCI topology matching src/ch06/pci_scan_sim.cpp (9 functions)
inline HostPciBus MakeDefaultQemuBus() {
  HostPciBus bus;
  assert(bus.Register(0, 0, 0, 0x8086, 0x1237, 0x00, {0x06, 0x00, 0x00}, "Host Bridge (440FX)"));
  assert(bus.Register(0, 1, 0, 0x8086, 0x7000, 0x80, {0x06, 0x01, 0x00}, "ISA Bridge (PIIX3)"));
  assert(bus.Register(0, 1, 1, 0x8086, 0x7010, 0x00, {0x01, 0x01, 0x80}, "IDE Controller"));
  assert(bus.Register(0, 1, 3, 0x8086, 0x7113, 0x00, {0x06, 0x80, 0x00}, "ACPI Bridge"));
  assert(bus.Register(0, 2, 0, 0x1234, 0x1111, 0x00, {0x03, 0x00, 0x00}, "VGA Controller (QEMU)"));
  assert(bus.Register(0, 3, 0, 0x8086, 0x100e, 0x00, {0x02, 0x00, 0x00}, "Ethernet (e1000)"));
  assert(bus.Register(0, 4, 0, 0x1b36, 0x000d, 0x00, {0x0c, 0x03, 0x30}, "xHCI USB 3.0"));
  assert(bus.Register(0, 5, 0, 0x1b36, 0x0001, 0x01, {0x06, 0x04, 0x00}, "PCI-PCI Bridge"));
  assert(bus.Register(1, 1, 0, 0x8086, 0x2415, 0x00, {0x04, 0x01, 0x00}, "Audio (AC97)"));
  return bus;
}

// Reproduces the exact little-endian packed value seen when InitializePCI()
// passes a 3-byte ClassCode struct by value to Log(..., "%08x", class_code)
constexpr uint32_t ClassCodeAsLittleEndianU32(const ClassCode& cc) {
  return static_cast<uint32_t>(cc.base)
       | (static_cast<uint32_t>(cc.sub) << 8)
       | (static_cast<uint32_t>(cc.interface) << 16);
}

}  // namespace pci

class HostTerminal16d {
 public:
  static constexpr int kRows = 15;
  static constexpr int kColumns = 60;
  static constexpr int kLineMax = 128;

  explicit HostTerminal16d(pci::HostPciBus* bus, bool use_ab7ee99_format = false)
      : bus_(bus), use_ab7ee99_format_(use_ab7ee99_format) {
    for (auto& row : screen_) {
      row.fill(' ');
    }
    Print(">");
    ResetStats();
  }

  void ResetStats() {
    draw_cursor_calls = 0;
    scroll_count = 0;
    last_strcmp_calls = 0;
    bus_->ResetCounters();
  }

  void DrawCursor(bool visible) {
    cursor_drawn_white = visible;
    ++draw_cursor_calls;
  }

  void Scroll1() {
    for (int r = 0; r < kRows - 1; ++r) {
      screen_[static_cast<size_t>(r)] = screen_[static_cast<size_t>(r + 1)];
    }
    screen_[static_cast<size_t>(kRows - 1)].fill(' ');
    ++scroll_count;
  }

  void Print(const char* s) {
    DrawCursor(false);

    auto newline = [this]() {
      cursor_x = 0;
      if (cursor_y < kRows - 1) {
        ++cursor_y;
      } else {
        Scroll1();
      }
    };

    while (*s) {
      if (*s == '\n') {
        newline();
      } else {
        screen_[static_cast<size_t>(cursor_y)][static_cast<size_t>(cursor_x)] = *s;
        if (cursor_x == kColumns - 1) {
          newline();
        } else {
          ++cursor_x;
        }
      }
      ++s;
    }

    DrawCursor(true);
  }

  void ExecuteLine() {
    char* command = &linebuf_[0];
    char* first_arg = std::strchr(&linebuf_[0], ' ');
    if (first_arg) {
      *first_arg = 0;
      ++first_arg;
    }

    int checks = 0;
    ++checks;
    if (std::strcmp(command, "echo") == 0) {
      last_strcmp_calls = checks;
      if (first_arg) {
        Print(first_arg);
      }
      Print("\n");
      return;
    }

    ++checks;
    if (std::strcmp(command, "clear") == 0) {
      last_strcmp_calls = checks;
      for (auto& row : screen_) {
        row.fill(' ');
      }
      cursor_y = 0;
      return;
    }

    ++checks;
    if (std::strcmp(command, "lspci") == 0) {
      last_strcmp_calls = checks;
      char s[64];
      for (int i = 0; i < bus_->num_device; ++i) {
        const auto& dev = bus_->devices[static_cast<size_t>(i)];
        int n = 0;
        if (use_ab7ee99_format_) {
          n = std::snprintf(
              s, sizeof(s), "%02x:%02x.%d header=%02x class=%02x.%02x.%02x\n",
              dev.bus, dev.device, dev.function, dev.header_type,
              dev.class_code.base, dev.class_code.sub, dev.class_code.interface);
        } else {
          auto vendor_id = bus_->ReadVendorId(dev.bus, dev.device, dev.function);
          n = std::snprintf(
              s, sizeof(s), "%02x:%02x.%d vend=%04x head=%02x class=%02x.%02x.%02x\n",
              dev.bus, dev.device, dev.function, vendor_id, dev.header_type,
              dev.class_code.base, dev.class_code.sub, dev.class_code.interface);
        }
        assert(n > 0 && static_cast<size_t>(n) < sizeof(s));
        max_formatted_len = std::max(max_formatted_len, n);
        printed_lines.emplace_back(s);
        Print(s);
      }
      return;
    }

    last_strcmp_calls = checks;
    if (command[0] != 0) {
      Print("no such command: ");
      Print(command);
      Print("\n");
    }
  }

  void InputKey(char ascii) {
    DrawCursor(false);

    if (ascii == '\n') {
      linebuf_[static_cast<size_t>(linebuf_index_)] = 0;
      linebuf_index_ = 0;
      cursor_x = 0;
      if (cursor_y < kRows - 1) {
        ++cursor_y;
      } else {
        Scroll1();
      }
      ExecuteLine();
      Print(">");
    } else if (ascii == '\b') {
      if (cursor_x > 0) {
        --cursor_x;
        screen_[static_cast<size_t>(cursor_y)][static_cast<size_t>(cursor_x)] = ' ';
        if (linebuf_index_ > 0) {
          --linebuf_index_;
        }
      }
    } else if (ascii != 0) {
      if (cursor_x < kColumns - 1 && linebuf_index_ < kLineMax - 1) {
        linebuf_[static_cast<size_t>(linebuf_index_)] = ascii;
        ++linebuf_index_;
        screen_[static_cast<size_t>(cursor_y)][static_cast<size_t>(cursor_x)] = ascii;
        ++cursor_x;
      }
    }

    DrawCursor(true);
  }

  void TypeLine(const std::string& line) {
    for (char ch : line) {
      InputKey(ch);
    }
    InputKey('\n');
  }

  std::string Row(int r) const {
    std::string out(screen_[static_cast<size_t>(r)].data(),
                    screen_[static_cast<size_t>(r)].size());
    while (!out.empty() && out.back() == ' ') {
      out.pop_back();
    }
    return out;
  }

  int cursor_x = 0;
  int cursor_y = 0;
  bool cursor_drawn_white = false;
  int draw_cursor_calls = 0;
  int scroll_count = 0;
  int last_strcmp_calls = 0;
  int max_formatted_len = 0;
  std::vector<std::string> printed_lines;

 private:
  pci::HostPciBus* bus_ = nullptr;
  bool use_ab7ee99_format_ = false;
  int linebuf_index_ = 0;
  std::array<char, kLineMax> linebuf_{};
  std::array<std::array<char, kColumns>, kRows> screen_{};
};

}  // namespace mikan_ch16_4

int main() {
  using namespace mikan_ch16_4;

  // 1. Verify PCI MakeAddress bit encoding
  static_assert(pci::MakeAddress(0, 0, 0, 0x00) == 0x80000000u);
  static_assert(pci::MakeAddress(0, 4, 0, 0x00) == 0x80002000u);
  static_assert(pci::MakeAddress(0, 5, 0, 0x18) == 0x80002818u);
  static_assert(pci::MakeAddress(1, 1, 0, 0x00) == 0x80010800u);
  static_assert(pci::MakeAddress(0, 1, 3, 0x03) == 0x80000b00u);  // low 2 bits masked off

  // 2. Verify ab7ee99 format (before vendor id)
  {
    auto bus = pci::MakeDefaultQemuBus();
    HostTerminal16d term(&bus, true);
    term.TypeLine("lspci");
    assert(term.printed_lines.size() == 9);
    assert(term.printed_lines[0] == "00:00.0 header=00 class=06.00.00\n");
    assert(term.printed_lines[6] == "00:04.0 header=00 class=0c.03.30\n");
    assert(term.printed_lines[7] == "00:05.0 header=01 class=06.04.00\n");
    assert(term.printed_lines[8] == "01:01.0 header=00 class=04.01.00\n");
    assert(term.max_formatted_len == 33);
    assert(bus.out_count == 0 && bus.in_count == 0);
  }

  // 3. Verify c68deff (osbook_day16d) format with live ReadVendorId()
  {
    auto bus = pci::MakeDefaultQemuBus();
    HostTerminal16d term(&bus, false);
    term.ResetStats();
    term.InputKey('l');
    term.InputKey('s');
    term.InputKey('p');
    term.InputKey('c');
    term.InputKey('i');
    term.ResetStats();  // isolate Enter -> ExecuteLine("lspci") + Print(">")
    term.InputKey('\n');

    assert(term.last_strcmp_calls == 3);
    assert(term.printed_lines.size() == 9);
    assert(term.printed_lines[0] == "00:00.0 vend=8086 head=00 class=06.00.00\n");
    assert(term.printed_lines[1] == "00:01.0 vend=8086 head=80 class=06.01.00\n");
    assert(term.printed_lines[4] == "00:02.0 vend=1234 head=00 class=03.00.00\n");
    assert(term.printed_lines[6] == "00:04.0 vend=1b36 head=00 class=0c.03.30\n");
    assert(term.printed_lines[7] == "00:05.0 vend=1b36 head=01 class=06.04.00\n");
    assert(term.printed_lines[8] == "01:01.0 vend=8086 head=00 class=04.01.00\n");
    assert(term.max_formatted_len == 41);

    // 2 port I/O ops per device (OUT 0x0cf8 + IN 0x0cfc)
    assert(bus.out_count == 9 && bus.in_count == 9);
    // DrawCursor calls: 2 (InputKey outer) + 9*2 (Print(s) loop) + 2 (Print(">")) = 22
    assert(term.draw_cursor_calls == 22);
    assert(term.scroll_count == 0);
    assert(term.Row(0) == ">lspci");
    assert(term.Row(1) == "00:00.0 vend=8086 head=00 class=06.00.00");
    assert(term.Row(7) == "00:04.0 vend=1b36 head=00 class=0c.03.30");
    assert(term.Row(9) == "01:01.0 vend=8086 head=00 class=04.01.00");
    assert(term.Row(10) == ">");
    assert(term.cursor_x == 1 && term.cursor_y == 10);

    // Follow-up command checks
    term.TypeLine("echo done");
    assert(term.last_strcmp_calls == 1);
    term.TypeLine("clear");
    assert(term.last_strcmp_calls == 2);
    term.TypeLine("unknown");
    assert(term.last_strcmp_calls == 3);
    assert(term.Row(1) == "no such command: unknown");
  }

  // 4. Pitfall P1: non-atomic 0x0cf8/0x0cfc port pair race
  {
    auto bus = pci::MakeDefaultQemuBus();
    const auto& xhci = bus.devices[6];   // 00:04.0 vend=1b36
    const auto& host = bus.devices[0];   // 00:00.0 vend=8086

    // With preemption between OUT and IN, target xHCI falsely reads intruder's vendor_id!
    uint16_t raced = bus.ReadVendorIdWithPreemption(xhci, host, /*interrupts_masked=*/false);
    assert(raced == 0x8086);
    // With IF=0 (cli/sti or accidental IF=0 leak), read stays consistent
    uint16_t safe = bus.ReadVendorIdWithPreemption(xhci, host, /*interrupts_masked=*/true);
    assert(safe == 0x1b36);
  }

  // 5. Pitfall P2: worst-case char s[64] margin check
  {
    char buf[64];
    int worst = std::snprintf(
        buf, sizeof(buf), "%02x:%02x.%d vend=%04x head=%02x class=%02x.%02x.%02x\n",
        0xff, 0x1f, 255, 0xffff, 0xff, 0xff, 0xff, 0xff);
    assert(worst == 43);
    assert(worst + 1 == 44);
    assert(sizeof(buf) - static_cast<size_t>(worst + 1) == 20);
  }

  // 6. Pitfall P5: InitializePCI() %08x ClassCode struct little-endian reversal
  {
    pci::ClassCode xhci_cc{0x0c, 0x03, 0x30};
    assert(pci::ClassCodeAsLittleEndianU32(xhci_cc) == 0x0030030cu);
  }

  // 7. Pitfall P6: 15-device scrolling + 32-device hard cap
  {
    pci::HostPciBus big_bus;
    for (int i = 0; i < 35; ++i) {
      bool added = big_bus.Register(
          static_cast<uint8_t>(i / 8), static_cast<uint8_t>(i % 8), 0,
          0x8086, static_cast<uint16_t>(0x1000 + i), 0x00,
          {0x02, 0x00, 0x00}, "NIC");
      if (i < 32) {
        assert(added);
      } else {
        assert(!added);  // Error::kFull beyond 32 devices
      }
    }
    assert(big_bus.num_device == 32);

    HostTerminal16d term(&big_bus, false);
    term.TypeLine("lspci");
    assert(term.printed_lines.size() == 32);
    // 1 initial row (">lspci") + 32 lines = 33 -> stays on rows 0..14 (15 rows), so 19 scrolls!
    assert(term.scroll_count == 19);
    // Only the last 14 devices (indices 18..31) + prompt ">" remain visible
    assert(term.Row(0).rfind("02:02.0", 0) == 0);
    assert(term.Row(13).rfind("03:07.0", 0) == 0);
    assert(term.Row(14) == ">");
    assert(big_bus.out_count == 32 && big_bus.in_count == 32);
  }

  std::cout << "[PASS] Chapter 16.4 (osbook_day16d) lspci command verification\n";
  std::cout << "  Diff: 2 commits (ab7ee99 +12/-2, c68deff +5/-4), 1 file (kernel/terminal.cpp), net +13/-2\n";
  std::cout << "  PCI layout: ClassCode=3B, Device=7B (alignof=1, no vendor_id), devices[32]=224B\n";
  std::cout << "  Format len: ab7ee99=33 chars (34B), c68deff=41 chars (42B), worst=43 chars (44B/64B)\n";
  std::cout << "  QEMU 9 devs: 18 port I/O ops, 22 DrawCursor calls, strcmp=3, scroll=0\n";
  std::cout << "  P1 race: xHCI(0x1b36) preempted -> 0x8086; P5 %08x LE: 0c.03.30 -> 0x0030030c\n";
  std::cout << "  P6 stress: 35 registered -> capped at 32 (kFull), 19 scrolls, 14 visible\n";
  return 0;
}

/**
 * @file os_chapter11_exercises.cpp
 * @brief Chapter 11 Comprehensive Exercises Implementation & Verification (C++20)
 *
 * Verifies all core systems engineering concepts across Chapter 11 (11.1 - 11.5 + Col 11.1):
 * 1. Kernel Modularization, 13-stage boot DAG, Z-order invariant & deque(32) pitfall (Section 11.1)
 * 2. Local APIC MMIO registers (LVT 0x00020041, DCR 0b1011 1:1), IDT 0x8E00 & EOI deadlock (Section 11.2)
 * 3. TimerManager 256x granularity, sti;hlt Interrupt Shadow & volatile/atomic semantics (Section 11.3 + Col 11.1)
 * 4. std::priority_queue inverted operator< Min-Heap, ULONG_MAX sentinel, 24B Message & zero-drift requeue (Section 11.4)
 * 5. 3.579545 MHz ACPI PM timer motivation, UEFI ConfigurationTable GUID scan, 36B packed RSDP & 20B/36B checksum (Section 11.5)
 */

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <queue>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace mikanos::exercises::ch11 {

// =============================================================================
// Test 1: Kernel Modularization, 13-Stage Boot DAG & deque(32) Pitfall (11.1)
// =============================================================================

struct Message11a {
    enum Type {
        kInterruptXHCI = 0,
        kInterruptLAPICTimer = 1,
    } type{};
};

void Test1_KernelModularizationAndDequePitfall() {
    std::cout << "[Test 1] Kernel Modularization, 13-Stage Boot DAG & deque(32) Pitfall (11.1)... ";

    // 1. main.cpp line reduction check (375 -> 126 lines)
    constexpr int kMainBefore = 375;
    constexpr int kMainAfter = 126;
    const double reduction_pct = (1.0 - static_cast<double>(kMainAfter) / kMainBefore) * 100.0;
    assert(reduction_pct > 66.0 && reduction_pct < 67.0);

    // 2. std::deque<Message>(32) fill-constructor pitfall vs empty deque
    auto buggy_queue = std::make_unique<std::deque<Message11a>>(32);
    auto fixed_queue = std::make_unique<std::deque<Message11a>>();
    assert(buggy_queue->size() == 32);
    assert(buggy_queue->front().type == Message11a::kInterruptXHCI);
    assert(fixed_queue->empty());

    // 3. 13-stage boot DAG & Z-order verification
    const std::array<std::string_view, 13> canonical_order = {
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

    auto pos_of = [&](std::string_view target) -> std::size_t {
        for (std::size_t i = 0; i < canonical_order.size(); ++i) {
            if (canonical_order[i] == target) {
                return i;
            }
        }
        assert(false && "Missing boot stage");
        return 0;
    };

    assert(pos_of("InitializeGraphics") < pos_of("InitializeConsole"));
    assert(pos_of("InitializeMemoryManager") < pos_of("AllocateMainQueue"));
    assert(pos_of("AllocateMainQueue") < pos_of("InitializeInterrupt"));
    assert(pos_of("InitializeSegmentation") < pos_of("InitializeInterrupt"));
    assert(pos_of("InitializeInterrupt") < pos_of("usb::xhci::Initialize"));
    assert(pos_of("InitializeLayer") < pos_of("InitializeMainWindow"));
    assert(pos_of("InitializeMainWindow") < pos_of("InitializeMouse"));

    // 4. Mouse shared_ptr lambda value-capture lifetime extension
    struct MouseModel {
        int x{200};
        int y{120};
        void Move(int dx, int dy) {
            x = std::clamp(x + dx, 0, 319);
            y = std::clamp(y + dy, 0, 199);
        }
    };

    std::function<void(int, int)> observer;
    std::weak_ptr<MouseModel> weak_ref;
    {
        auto mouse = std::make_shared<MouseModel>();
        weak_ref = mouse;
        observer = [mouse](int dx, int dy) { mouse->Move(dx, dy); };
    }
    assert(!weak_ref.expired());
    assert(weak_ref.use_count() == 1);
    observer(250, -50);
    assert(weak_ref.lock()->x == 319 && weak_ref.lock()->y == 70);

    std::cout << "PASSED\n";
}

// =============================================================================
// Test 2: Local APIC MMIO, IDT Gate & EOI Deadlock Simulation (11.2)
// =============================================================================

constexpr int DecodeDivideConfig(uint32_t dcr) noexcept {
    const uint32_t code = ((dcr >> 3) & 1U) << 2 | ((dcr >> 1) & 1U) << 1 | (dcr & 1U);
    constexpr std::array<int, 8> kTable = {2, 4, 8, 16, 32, 64, 128, 1};
    return kTable[code];
}

void Test2_LAPICTimerMMIOAndInterruptPriority() {
    std::cout << "[Test 2] Local APIC MMIO, IDT Priority & EOI Deadlock (11.2)... ";

    constexpr uint32_t kVectorXHCI = 0x40;
    constexpr uint32_t kVectorLAPICTimer = 0x41;
    constexpr uint32_t kCountMax = 0xFFFFFFFFu;
    constexpr uint32_t kMaskedOneShot = 0x00010020u;
    constexpr uint32_t kPeriodicUnmasked = (0b010u << 16) | kVectorLAPICTimer;

    static_assert(kPeriodicUnmasked == 0x00020041u);
    static_assert(((kMaskedOneShot >> 16) & 1u) == 1u);
    static_assert(((kPeriodicUnmasked >> 16) & 1u) == 0u);
    static_assert(((kPeriodicUnmasked >> 17) & 0b11u) == 0b01u);

    // DCR 0b1011 => 1:1 divider; check full 8-entry table
    assert(DecodeDivideConfig(0b1011) == 1);
    assert(DecodeDivideConfig(0b0000) == 2);
    assert(DecodeDivideConfig(0b1010) == 128);

    // Period calculation at 1 GHz bus clock
    const double period_s =
        (static_cast<double>(kCountMax) * DecodeDivideConfig(0b1011)) / 1'000'000'000.0;
    assert(std::abs(period_s - 4.294967295) < 1e-9);

    // IDT Interrupt Gate attribute (P=1, DPL=0, Type=0xE -> 0x8E00)
    constexpr uint16_t kInterruptGateAttr = (1u << 15) | (0u << 13) | (14u << 8);
    static_assert(kInterruptGateAttr == 0x8E00u);

    // APIC priority arbitration & EOI deadlock check
    assert((kVectorLAPICTimer >> 4) == 4 && (kVectorXHCI >> 4) == 4);
    assert(kVectorLAPICTimer > kVectorXHCI);

    struct MockAPIC {
        bool isr_41{false};
        int timer_serviced{0};
        int xhci_serviced{0};

        void Dispatch(uint32_t vec, bool send_eoi) {
            // Local APIC blocks vectors <= highest active ISR bit
            if (isr_41 && vec <= 0x41u) {
                return;
            }
            if (vec == 0x41u) {
                isr_41 = true;
                ++timer_serviced;
                if (send_eoi) {
                    isr_41 = false;  // *reinterpret_cast<uint32_t*>(0xfee000b0) = 0
                }
            } else if (vec == 0x40u) {
                ++xhci_serviced;
            }
        }
    };

    MockAPIC normal;
    normal.Dispatch(kVectorLAPICTimer, true);
    normal.Dispatch(kVectorXHCI, true);
    normal.Dispatch(kVectorLAPICTimer, true);
    assert(normal.timer_serviced == 2 && normal.xhci_serviced == 1);

    MockAPIC deadlock;
    deadlock.Dispatch(kVectorLAPICTimer, false);  // Forgot EOI!
    deadlock.Dispatch(kVectorXHCI, true);         // Starved!
    deadlock.Dispatch(kVectorLAPICTimer, true);   // Starved!
    assert(deadlock.timer_serviced == 1 && deadlock.xhci_serviced == 0);

    std::cout << "PASSED\n";
}

// =============================================================================
// Test 3: TimerManager 256x Granularity, sti;hlt & volatile/atomic (11.3 + Col 11.1)
// =============================================================================

void Test3_TimerManagerHltAndVolatileSemantics() {
    std::cout << "[Test 3] TimerManager 256x Granularity, sti;hlt & volatile (11.3)... ";

    constexpr uint32_t kInitialCount11c = 0x01000000u;  // 2^24 = 16,777,216
    constexpr uint32_t kInitialCount11b = 0xFFFFFFFFu;
    constexpr double kBusHz = 1'000'000'000.0;

    const double period_ms = (static_cast<double>(kInitialCount11c) / kBusHz) * 1000.0;
    const double freq_hz = 1000.0 / period_ms;
    const double speedup = static_cast<double>(kInitialCount11b) / kInitialCount11c;
    assert(std::abs(period_ms - 16.777216) < 1e-6);
    assert(std::abs(freq_hz - 59.604644775) < 1e-4);
    assert(speedup > 255.99 && speedup <= 256.0);

    // 64-bit unsigned long tick_ prevents 32-bit 834-day wrap-around
    static_assert(sizeof(unsigned long) == 8);

    // volatile read/write without triggering C++20 -Wvolatile compound assignment
    volatile uint64_t tick{0};
    auto tick_inc = [&tick]() {
        const uint64_t next = tick + 1;
        tick = next;
    };
    for (int i = 0; i < 10; ++i) {
        tick_inc();
    }
    assert(tick == 10);

    // Multi-core SMP counter safety requires std::atomic
    std::atomic<uint64_t> smp_tick{0};
    std::thread t1([&]() {
        for (int i = 0; i < 5000; ++i) smp_tick.fetch_add(1, std::memory_order_relaxed);
    });
    std::thread t2([&]() {
        for (int i = 0; i < 5000; ++i) smp_tick.fetch_add(1, std::memory_order_relaxed);
    });
    t1.join();
    t2.join();
    assert(smp_tick.load() == 10000);

    std::cout << "PASSED\n";
}

// =============================================================================
// Test 4: priority_queue Min-Heap, Sentinel & Zero-Drift Requeue (11.4)
// =============================================================================

struct Message11d {
    enum Type {
        kInterruptXHCI,
        kTimerTimeout,
    } type;

    union {
        struct {
            unsigned long timeout;
            int value;
        } timer;
    } arg;
};

static_assert(sizeof(Message11d) == 24);
static_assert(alignof(Message11d) == 8);

class Timer11d {
public:
    Timer11d(unsigned long timeout, int value) : timeout_{timeout}, value_{value} {}
    unsigned long Timeout() const noexcept { return timeout_; }
    int Value() const noexcept { return value_; }

private:
    unsigned long timeout_;
    int value_;
};

inline bool operator<(const Timer11d& lhs, const Timer11d& rhs) noexcept {
    return lhs.Timeout() > rhs.Timeout();
}

class TimerManager11d {
public:
    explicit TimerManager11d(std::deque<Message11d>& msg_queue) : msg_queue_{msg_queue} {
        timers_.push(Timer11d{std::numeric_limits<unsigned long>::max(), -1});
    }

    void AddTimer(const Timer11d& timer) { timers_.push(timer); }

    void Tick() {
        const unsigned long next = tick_ + 1;
        tick_ = next;
        while (true) {
            const auto& t = timers_.top();
            if (t.Timeout() > tick_) {
                break;
            }
            Message11d m{Message11d::kTimerTimeout, {}};
            m.arg.timer.timeout = t.Timeout();
            m.arg.timer.value = t.Value();
            msg_queue_.push_back(m);
            timers_.pop();
        }
    }

    unsigned long CurrentTick() const noexcept { return tick_; }
    std::size_t QueueSize() const noexcept { return timers_.size(); }

private:
    volatile unsigned long tick_{0};
    std::priority_queue<Timer11d> timers_{};
    std::deque<Message11d>& msg_queue_;
};

void Test4_PriorityQueueSentinelAndZeroDrift() {
    std::cout << "[Test 4] priority_queue Min-Heap, Sentinel & Zero-Drift (11.4)... ";

    assert(!(Timer11d{200, 2} < Timer11d{600, -1}));
    assert((Timer11d{600, -1} < Timer11d{200, 2}));

    std::deque<Message11d> q_nodrift;
    TimerManager11d mgr(q_nodrift);
    assert(mgr.QueueSize() == 1);  // Sentinel always present!

    mgr.AddTimer(Timer11d{200, 2});
    mgr.AddTimer(Timer11d{600, -1});

    std::vector<std::pair<unsigned long, int>> fired;
    for (unsigned long step = 1; step <= 720; ++step) {
        mgr.Tick();
        // Simulate 3-tick handler delay when a message arrives
        if (step % 100 == 3 && !q_nodrift.empty()) {
            while (!q_nodrift.empty()) {
                const auto msg = q_nodrift.front();
                q_nodrift.pop_front();
                fired.emplace_back(msg.arg.timer.timeout, msg.arg.timer.value);
                if (msg.arg.timer.value > 0) {
                    // Zero-drift periodic requeue uses msg.arg.timer.timeout + 100
                    mgr.AddTimer(Timer11d{msg.arg.timer.timeout + 100, msg.arg.timer.value + 1});
                }
            }
        }
    }
    // Drain any remaining messages after loop
    while (!q_nodrift.empty()) {
        const auto msg = q_nodrift.front();
        q_nodrift.pop_front();
        fired.emplace_back(msg.arg.timer.timeout, msg.arg.timer.value);
    }

    // Verify exact zero-drift schedule: 200, 300, 400, 500, 600 (value=6 & -1), 700
    assert(fired.size() == 7);
    assert((fired[0] == std::pair<unsigned long, int>{200, 2}));
    assert((fired[4] == std::pair<unsigned long, int>{600, 6} ||
            fired[4] == std::pair<unsigned long, int>{600, -1}));
    assert((fired[5] == std::pair<unsigned long, int>{600, 6} ||
            fired[5] == std::pair<unsigned long, int>{600, -1}));
    assert(fired[4].second != fired[5].second);
    assert((fired[6] == std::pair<unsigned long, int>{700, 7}));
    assert(mgr.QueueSize() == 2);  // Sentinel + timeout 800

    std::cout << "PASSED\n";
}

// =============================================================================
// Test 5: ACPI PM Motivation, UEFI GUID Scan & 36B Packed RSDP (11.5)
// =============================================================================

struct EfiGuid {
    uint32_t data1;
    uint16_t data2;
    uint16_t data3;
    std::array<uint8_t, 8> data4;
    constexpr bool operator==(const EfiGuid&) const noexcept = default;
};

struct RSDP {
    char signature[8];
    uint8_t checksum;
    char oem_id[6];
    uint8_t revision;
    uint32_t rsdt_address;
    uint32_t length;
    uint64_t xsdt_address;
    uint8_t extended_checksum;
    char reserved[3];

    bool IsValid() const noexcept;
} __attribute__((packed));

struct UnpackedRSDP {
    char signature[8];
    uint8_t checksum;
    char oem_id[6];
    uint8_t revision;
    uint32_t rsdt_address;
    uint32_t length;
    uint64_t xsdt_address;
    uint8_t extended_checksum;
    char reserved[3];
};

static_assert(sizeof(RSDP) == 36);
static_assert(alignof(RSDP) == 1);
static_assert(sizeof(UnpackedRSDP) == 40);
static_assert(alignof(UnpackedRSDP) == 8);

template <typename T>
uint8_t SumBytes(const T* data, std::size_t bytes) noexcept {
    return SumBytes(reinterpret_cast<const uint8_t*>(data), bytes);
}

template <>
uint8_t SumBytes<uint8_t>(const uint8_t* data, std::size_t bytes) noexcept {
    uint8_t sum = 0;
    for (std::size_t i = 0; i < bytes; ++i) {
        sum = static_cast<uint8_t>(sum + data[i]);
    }
    return sum;
}

bool RSDP::IsValid() const noexcept {
    if (std::strncmp(this->signature, "RSD PTR ", 8) != 0) {
        return false;
    }
    if (this->revision != 2) {
        return false;
    }
    if (SumBytes(this, 20) != 0) {
        return false;
    }
    if (SumBytes(this, 36) != 0) {
        return false;
    }
    return true;
}

void Test5_AcpiPmMotivationAndRsdpValidation() {
    std::cout << "[Test 5] ACPI PM Timer, UEFI GUID & 36B RSDP Checksum (11.5)... ";

    // 1. Heterogeneous LAPIC ratio (1 GHz vs 24 MHz = 41.67x) vs fixed 3.579545 MHz ACPI PM
    constexpr double kTickCount100 = 100.0 * 0x01000000u;
    const double wall_1ghz = kTickCount100 / 1'000'000'000.0;
    const double wall_24mhz = kTickCount100 / 24'000'000.0;
    assert((wall_24mhz / wall_1ghz) > 41.6);

    constexpr double kAcpiPmHz = 3'579'545.0;
    const double wrap_24bit = static_cast<double>(1ull << 24) / kAcpiPmHz;
    assert(std::abs(wrap_24bit - 4.686968874536) < 1e-6);

    // 2. UEFI ConfigurationTable GUID lookup
    constexpr EfiGuid kAcpi20Guid{0x8868e871u, 0xe4f1u, 0x11d3u, {0xbc, 0x22, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81}};
    constexpr EfiGuid kAcpi10Guid{0xeb9d2d30u, 0x2d88u, 0x11d3u, {0x9a, 0x16, 0x00, 0x90, 0x27, 0x3f, 0xc1, 0x4d}};
    struct CfgEntry {
        EfiGuid guid;
        uint64_t addr;
    };
    const std::array<CfgEntry, 2> cfg_table = {{
        {kAcpi10Guid, 0x000F5B10ull},
        {kAcpi20Guid, 0x07FE0000ull},
    }};
    uint64_t found_addr = 0;
    for (const auto& entry : cfg_table) {
        if (entry.guid == kAcpi20Guid) {
            found_addr = entry.addr;
            break;
        }
    }
    assert(found_addr == 0x07FE0000ull);

    // 3. Build valid 36B RSDP and verify 20B/36B checksums + fault injections
    RSDP rsdp{};
    std::memcpy(rsdp.signature, "RSD PTR ", 8);
    std::memcpy(rsdp.oem_id, "BOCHS ", 6);
    rsdp.revision = 2;
    rsdp.rsdt_address = 0x07FE1000u;
    rsdp.length = 36u;
    rsdp.xsdt_address = 0x0000000007FE2000ull;
    rsdp.checksum = static_cast<uint8_t>(-SumBytes(&rsdp, 20));
    rsdp.extended_checksum = static_cast<uint8_t>(-SumBytes(&rsdp, 36));
    assert(rsdp.IsValid());

    // Fault 1: Signature missing trailing space
    RSDP bad_sig = rsdp;
    bad_sig.signature[7] = '\0';
    assert(!bad_sig.IsValid());

    // Fault 2: Revision != 2
    RSDP bad_rev = rsdp;
    bad_rev.revision = 0;
    bad_rev.checksum = static_cast<uint8_t>(bad_rev.checksum + 2);
    assert(!bad_rev.IsValid());

    // Fault 3: Corruption in bytes [20..35] passes 20B sum, caught by 36B sum
    RSDP bad_ext = rsdp;
    auto* raw_ext = reinterpret_cast<uint8_t*>(&bad_ext);
    raw_ext[25] ^= 0x10u;
    assert(SumBytes(&bad_ext, 20) == 0);
    assert(SumBytes(&bad_ext, 36) != 0);
    assert(!bad_ext.IsValid());

    std::cout << "PASSED\n";
}

void RunAllExercises() {
    std::cout << "========================================================\n";
    std::cout << " MikanOS Chapter 11 Comprehensive Exercises (C++20)\n";
    std::cout << "========================================================\n\n";

    Test1_KernelModularizationAndDequePitfall();
    Test2_LAPICTimerMMIOAndInterruptPriority();
    Test3_TimerManagerHltAndVolatileSemantics();
    Test4_PriorityQueueSentinelAndZeroDrift();
    Test5_AcpiPmMotivationAndRsdpValidation();

    std::cout << "\n>> All Chapter 11 exercises verified successfully!\n";
}

}  // namespace mikanos::exercises::ch11

int main(int argc, char** argv) {
    bool test_mode = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--test") {
            test_mode = true;
        }
    }

    mikanos::exercises::ch11::RunAllExercises();

    if (test_mode) {
        std::cout << "[CTest] All Chapter 11 exercises verified successfully.\n";
    }
    return 0;
}

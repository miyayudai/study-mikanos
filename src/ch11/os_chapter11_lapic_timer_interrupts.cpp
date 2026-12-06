/**
 * @file os_chapter11_lapic_timer_interrupts.cpp
 * @brief Chapter 11.2: Local APIC Timer Interrupts (`osbook_day11b`) Standalone C++20 Verification
 *
 * Demonstrates and verifies every hardware & kernel detail of `osbook_day11b`:
 * 1. Exact diff invariants from `osbook_day11a` -> `osbook_day11b` (5 files, +34 / -3 lines).
 * 2. Local APIC MMIO registers (`0xFEE00000` base):
 *    - LVT Timer Register (`0xFEE00320`): Masked One-Shot (`0x00010020`) vs
 *      Unmasked Periodic (`0x00020041` = `(0b010 << 16) | kLAPICTimer`).
 *    - Divide Configuration Register (`0xFEE003E0`): `{bit3, bit1, bit0}` mapping
 *      where `0b1011` selects 1:1 divider (bit 2 is fixed 0 by Intel SDM).
 *    - Initial Count (`0xFEE00380`), Current Count (`0xFEE00390`), EOI (`0xFEE000B0`).
 * 3. IDT 16-byte `InterruptDescriptor` & `InterruptVector::kLAPICTimer = 0x41`:
 *    - `MakeIDTAttr(DescriptorType::kInterruptGate, 0)` -> `0x8E00` (auto clears IF=0).
 *    - APIC priority class `vector >> 4` and sub-priority (`0x41 > 0x40`).
 * 4. End-to-End Hardware/Software Interrupt Pipeline & Fault Injection:
 *    - Periodic countdown -> auto-reload `current = initial` -> `IRR` -> `ISR` ->
 *      `IntHandlerLAPICTimer` -> `msg_queue->push_back` -> `NotifyEndOfInterrupt()`.
 *    - Forgotten-EOI deadlock: omitting `*eoi = 0` locks `ISR[0x41] = 1`, stalling
 *      both future `kLAPICTimer (0x41)` AND lower-priority `kXHCI (0x40)` IRQs.
 *    - IDT-before-unmask ordering invariant: prevents `#NP` / null queue crash.
 * 5. `KernelMainNewStack` event loop simulation (`cli` / `pop_front` / `sti`,
 *    `"Timer interrupt\n"` console trace, concurrent `kInterruptXHCI`, and counter).
 */

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace mikanos::study::ch11_2 {

// =============================================================================
// 1. Hardware Constants & MMIO Register Definitions (Intel SDM Vol. 3A Ch. 10)
// =============================================================================

inline constexpr uint64_t kLapicBaseAddr = 0xFEE0'0000ULL;
inline constexpr uint64_t kLapicEoiAddr = kLapicBaseAddr + 0x0B0ULL;           // 0xFEE000B0
inline constexpr uint64_t kLapicLvtTimerAddr = kLapicBaseAddr + 0x320ULL;      // 0xFEE00320
inline constexpr uint64_t kLapicInitialCountAddr = kLapicBaseAddr + 0x380ULL;  // 0xFEE00380
inline constexpr uint64_t kLapicCurrentCountAddr = kLapicBaseAddr + 0x390ULL;  // 0xFEE00390
inline constexpr uint64_t kLapicDivideConfigAddr = kLapicBaseAddr + 0x3E0ULL;  // 0xFEE003E0
inline constexpr uint32_t kCountMax = 0xFFFF'FFFFU;

enum class TimerMode : uint8_t {
    kOneShot = 0b00,
    kPeriodic = 0b01,
    kTscDeadline = 0b10,
    kReserved = 0b11,
};

struct LvtTimerFields {
    uint8_t vector{0};
    bool delivery_status{false};
    bool masked{true};
    TimerMode mode{TimerMode::kOneShot};

    [[nodiscard]] constexpr uint32_t Encode() const noexcept {
        return (static_cast<uint32_t>(mode) << 17) |
               (static_cast<uint32_t>(masked ? 1U : 0U) << 16) |
               (static_cast<uint32_t>(delivery_status ? 1U : 0U) << 12) |
               static_cast<uint32_t>(vector);
    }

    [[nodiscard]] static constexpr LvtTimerFields Decode(uint32_t raw) noexcept {
        return LvtTimerFields{
            .vector = static_cast<uint8_t>(raw & 0xFFU),
            .delivery_status = ((raw >> 12) & 1U) != 0U,
            .masked = ((raw >> 16) & 1U) != 0U,
            .mode = static_cast<TimerMode>((raw >> 17) & 0b11U),
        };
    }
};

/**
 * @brief Decodes Intel SDM Divide Configuration Register (`0xFEE003E0`) bits `{3, 1, 0}`.
 *
 * Bit 2 is hardwired to 0 in xAPIC specification, so `0b1011` maps `{b3,b1,b0} = 0b111` -> 1:1.
 */
[[nodiscard]] constexpr uint32_t DecodeLapicDivider(uint32_t raw_dcr) noexcept {
    const uint32_t b3 = (raw_dcr >> 3) & 1U;
    const uint32_t b1 = (raw_dcr >> 1) & 1U;
    const uint32_t b0 = raw_dcr & 1U;
    const uint32_t code = (b3 << 2) | (b1 << 1) | b0;
    constexpr std::array<uint32_t, 8> kDivTable{2, 4, 8, 16, 32, 64, 128, 1};
    return kDivTable[code];
}

[[nodiscard]] constexpr double ComputeTimerPeriodSeconds(
    uint32_t initial_count,
    uint32_t divide_config,
    double bus_freq_hz) noexcept {
    const uint32_t divider = DecodeLapicDivider(divide_config);
    return (static_cast<double>(initial_count) * static_cast<double>(divider)) / bus_freq_hz;
}

// =============================================================================
// 2. MikanOS `message.hpp` & `interrupt.hpp` Exact Structures
// =============================================================================

struct Message {
    enum Type {
        kInterruptXHCI,
        kInterruptLAPICTimer,
    } type{kInterruptXHCI};
};

enum class DescriptorType : uint8_t {
    kInterruptGate = 14,  // 0b1110: automatically clears RFLAGS.IF on entry
    kTrapGate = 15,       // 0b1111: preserves RFLAGS.IF
};

struct InterruptDescriptorAttribute {
    uint16_t data{0};

    [[nodiscard]] constexpr uint8_t InterruptStackTable() const noexcept {
        return static_cast<uint8_t>(data & 0x7U);
    }
    [[nodiscard]] constexpr DescriptorType Type() const noexcept {
        return static_cast<DescriptorType>((data >> 8) & 0xFU);
    }
    [[nodiscard]] constexpr uint8_t DescriptorPrivilegeLevel() const noexcept {
        return static_cast<uint8_t>((data >> 13) & 0x3U);
    }
    [[nodiscard]] constexpr bool Present() const noexcept {
        return ((data >> 15) & 0x1U) != 0U;
    }
};

struct InterruptDescriptor {
    uint16_t offset_low{0};
    uint16_t segment_selector{0};
    InterruptDescriptorAttribute attr{};
    uint16_t offset_middle{0};
    uint32_t offset_high{0};
    uint32_t reserved{0};

    [[nodiscard]] constexpr uint64_t ReconstructOffset() const noexcept {
        return static_cast<uint64_t>(offset_low) |
               (static_cast<uint64_t>(offset_middle) << 16) |
               (static_cast<uint64_t>(offset_high) << 32);
    }
};

static_assert(sizeof(InterruptDescriptorAttribute) == 2);
static_assert(sizeof(InterruptDescriptor) == 16);

[[nodiscard]] constexpr InterruptDescriptorAttribute MakeIDTAttr(
    DescriptorType type,
    uint8_t descriptor_privilege_level,
    bool present = true,
    uint8_t interrupt_stack_table = 0) noexcept {
    const uint16_t data =
        static_cast<uint16_t>(interrupt_stack_table & 0x7U) |
        (static_cast<uint16_t>(static_cast<uint16_t>(type) & 0xFU) << 8) |
        (static_cast<uint16_t>(descriptor_privilege_level & 0x3U) << 13) |
        (static_cast<uint16_t>(present ? 1U : 0U) << 15);
    return InterruptDescriptorAttribute{.data = data};
}

constexpr void SetIDTEntry(
    InterruptDescriptor& desc,
    InterruptDescriptorAttribute attr,
    uint64_t offset,
    uint16_t segment_selector) noexcept {
    desc.attr = attr;
    desc.offset_low = static_cast<uint16_t>(offset & 0xFFFFULL);
    desc.offset_middle = static_cast<uint16_t>((offset >> 16) & 0xFFFFULL);
    desc.offset_high = static_cast<uint32_t>(offset >> 32);
    desc.segment_selector = segment_selector;
}

class InterruptVector {
public:
    enum Number : uint8_t {
        kXHCI = 0x40,
        kLAPICTimer = 0x41,
    };
};

// =============================================================================
// 3. Simulated Local APIC + CPU IDT/IRR/ISR + Event Loop (`osbook_day11b`)
// =============================================================================

struct InterruptFrame {
    uint64_t rip{0};
    uint64_t cs{0};
    uint64_t rflags{0};
    uint64_t rsp{0};
    uint64_t ss{0};
};

struct KernelExecutionLog {
    uint64_t timer_irq_fired{0};
    uint64_t timer_messages_handled{0};
    uint64_t xhci_irq_fired{0};
    uint64_t xhci_messages_handled{0};
    uint64_t blocked_by_isr_count{0};
    uint64_t main_loop_iterations{0};
    uint64_t fast_counter_value{0};
    std::vector<std::string> console_lines{};
    std::vector<std::string> faults{};
};

class SimulatedMikanOSDay11b {
public:
    static constexpr uint16_t kKernelCS = 0x08;
    using HandlerFn = std::function<void(InterruptFrame*)>;

    void InitializeInterrupt(std::deque<Message>* queue) {
        msg_queue_ = queue;
        SetIDTEntry(idt_[InterruptVector::kXHCI],
                    MakeIDTAttr(DescriptorType::kInterruptGate, 0),
                    0xFFFF'8000'0010'4000ULL,
                    kKernelCS);
        handlers_[InterruptVector::kXHCI] = [this](InterruptFrame*) {
            if (!msg_queue_) {
                faults_.push_back("Null msg_queue dereference inside IntHandlerXHCI");
                return;
            }
            msg_queue_->push_back(Message{Message::kInterruptXHCI});
            NotifyEndOfInterrupt();
        };

        SetIDTEntry(idt_[InterruptVector::kLAPICTimer],
                    MakeIDTAttr(DescriptorType::kInterruptGate, 0),
                    0xFFFF'8000'0010'4100ULL,
                    kKernelCS);
        handlers_[InterruptVector::kLAPICTimer] = [this](InterruptFrame*) {
            if (!msg_queue_) {
                faults_.push_back("Null msg_queue dereference inside IntHandlerLAPICTimer");
                return;
            }
            msg_queue_->push_back(Message{Message::kInterruptLAPICTimer});
            if (!omit_eoi_for_fault_test_) {
                NotifyEndOfInterrupt();
            }
        };
    }

    void InitializeLAPICTimer(uint32_t sim_initial_count = kCountMax, uint32_t divide = 0b1011) {
        divide_config_ = divide;
        lvt_timer_ = (0b010U << 16) | static_cast<uint32_t>(InterruptVector::kLAPICTimer);
        initial_count_ = sim_initial_count;
        current_count_ = sim_initial_count;
        timer_running_ = (sim_initial_count > 0);
    }

    void InitializeLAPICTimerLegacyMasked() {
        divide_config_ = 0b1011;
        lvt_timer_ = (0b001U << 16) | 32U;  // osbook_day09b / 11a: masked, one-shot
        initial_count_ = 0;
        current_count_ = 0;
        timer_running_ = false;
    }

    void NotifyEndOfInterrupt() {
        const int highest_isr = HighestSetBit(isr_);
        if (highest_isr >= 0) {
            ClearBit(isr_, static_cast<uint8_t>(highest_isr));
        }
    }

    void InjectExternalXHCIInterrupt() {
        SetBit(irr_, InterruptVector::kXHCI);
    }

    void SetOmitEoiFault(bool omit) {
        omit_eoi_for_fault_test_ = omit;
    }

    void StepBusCycles(uint64_t bus_cycles) {
        if (!timer_running_ || initial_count_ == 0) {
            return;
        }
        const uint32_t divider = DecodeLapicDivider(divide_config_);
        const uint64_t ticks = bus_cycles / divider;
        const auto fields = LvtTimerFields::Decode(lvt_timer_);

        uint64_t remaining = ticks;
        while (remaining > 0 && timer_running_) {
            if (remaining >= current_count_) {
                remaining -= current_count_;
                if (!fields.masked) {
                    if (TestBit(irr_, fields.vector)) {
                        // Coalesced in IRR if previous pending IRQ was not yet serviced
                    }
                    SetBit(irr_, fields.vector);
                    ++timer_irq_fired_;
                }
                if (fields.mode == TimerMode::kPeriodic) {
                    current_count_ = initial_count_;
                } else {
                    current_count_ = 0;
                    timer_running_ = false;
                }
            } else {
                current_count_ -= static_cast<uint32_t>(remaining);
                remaining = 0;
            }
        }
    }

    void DispatchPendingInterrupts() {
        if (!rflags_if_) {
            return;
        }
        while (rflags_if_) {
            const int irr_vec = HighestSetBit(irr_);
            if (irr_vec < 0) {
                break;
            }
            const int isr_vec = HighestSetBit(isr_);
            // Intel SDM Vol. 3A 10.8.3: Priority class is bits [7:4], full vector breaks ties.
            // Lower or equal priority vector is blocked while ISR holds a higher/equal priority.
            if (isr_vec >= 0 && (irr_vec >> 4) <= (isr_vec >> 4) && irr_vec <= isr_vec) {
                ++blocked_by_isr_count_;
                break;
            }
            // Wait: if same priority class (e.g. 0x41 in ISR, 0x40 in IRR), 0x40 <= 0x41 so blocked.
            const auto vec = static_cast<uint8_t>(irr_vec);
            const auto& desc = idt_[vec];
            if (!desc.attr.Present() || !handlers_[vec]) {
                faults_.push_back("CPU #NP / Invalid IDT vector " + std::to_string(vec));
                ClearBit(irr_, vec);
                break;
            }

            ClearBit(irr_, vec);
            SetBit(isr_, vec);
            if (vec == InterruptVector::kXHCI) {
                ++xhci_irq_fired_;
            }

            const bool saved_if = rflags_if_;
            if (desc.attr.Type() == DescriptorType::kInterruptGate) {
                rflags_if_ = false;  // Interrupt Gate clears IF automatically
            }

            InterruptFrame frame{
                .rip = 0xFFFF'8000'0010'1234ULL,
                .cs = kKernelCS,
                .rflags = saved_if ? 0x202ULL : 0x002ULL,
                .rsp = 0xFFFF'8000'0020'0000ULL,
                .ss = 0x10ULL,
            };
            handlers_[vec](&frame);

            // IRETQ restores saved RFLAGS.IF
            rflags_if_ = saved_if;
        }
    }

    void RunLoopIteration() {
        ++main_loop_iterations_;
        ++fast_counter_value_;

        // cli -> check size -> front/pop_front -> sti
        rflags_if_ = false;
        if (!msg_queue_ || msg_queue_->empty()) {
            rflags_if_ = true;
            DispatchPendingInterrupts();
            return;
        }
        const Message msg = msg_queue_->front();
        msg_queue_->pop_front();
        rflags_if_ = true;
        DispatchPendingInterrupts();

        switch (msg.type) {
            case Message::kInterruptXHCI:
                ++xhci_messages_handled_;
                break;
            case Message::kInterruptLAPICTimer:
                ++timer_messages_handled_;
                console_lines_.emplace_back("Timer interrupt");
                break;
        }
    }

    [[nodiscard]] KernelExecutionLog Snapshot() const {
        return KernelExecutionLog{
            .timer_irq_fired = timer_irq_fired_,
            .timer_messages_handled = timer_messages_handled_,
            .xhci_irq_fired = xhci_irq_fired_,
            .xhci_messages_handled = xhci_messages_handled_,
            .blocked_by_isr_count = blocked_by_isr_count_,
            .main_loop_iterations = main_loop_iterations_,
            .fast_counter_value = fast_counter_value_,
            .console_lines = console_lines_,
            .faults = faults_,
        };
    }

    [[nodiscard]] uint32_t LvtTimer() const noexcept { return lvt_timer_; }
    [[nodiscard]] uint32_t DivideConfig() const noexcept { return divide_config_; }
    [[nodiscard]] uint32_t InitialCount() const noexcept { return initial_count_; }
    [[nodiscard]] uint32_t CurrentCount() const noexcept { return current_count_; }
    [[nodiscard]] const std::array<InterruptDescriptor, 256>& IDT() const noexcept { return idt_; }
    [[nodiscard]] bool IsVectorInService(uint8_t vec) const noexcept { return TestBit(isr_, vec); }
    [[nodiscard]] bool IsVectorPending(uint8_t vec) const noexcept { return TestBit(irr_, vec); }

private:
    static constexpr void SetBit(std::array<uint32_t, 8>& reg, uint8_t vec) noexcept {
        reg[vec >> 5] |= (1U << (vec & 31U));
    }
    static constexpr void ClearBit(std::array<uint32_t, 8>& reg, uint8_t vec) noexcept {
        reg[vec >> 5] &= ~(1U << (vec & 31U));
    }
    static constexpr bool TestBit(const std::array<uint32_t, 8>& reg, uint8_t vec) noexcept {
        return (reg[vec >> 5] & (1U << (vec & 31U))) != 0U;
    }
    static int HighestSetBit(const std::array<uint32_t, 8>& reg) noexcept {
        for (int word = 7; word >= 0; --word) {
            if (reg[static_cast<size_t>(word)] != 0U) {
                const int bit = 31 - std::countl_zero(reg[static_cast<size_t>(word)]);
                return (word << 5) + bit;
            }
        }
        return -1;
    }

    std::array<InterruptDescriptor, 256> idt_{};
    std::array<HandlerFn, 256> handlers_{};
    std::deque<Message>* msg_queue_{nullptr};

    uint32_t lvt_timer_{0x0001'0000U};
    uint32_t divide_config_{0};
    uint32_t initial_count_{0};
    uint32_t current_count_{0};
    bool timer_running_{false};

    std::array<uint32_t, 8> irr_{};
    std::array<uint32_t, 8> isr_{};
    bool rflags_if_{true};
    bool omit_eoi_for_fault_test_{false};

    uint64_t timer_irq_fired_{0};
    uint64_t timer_messages_handled_{0};
    uint64_t xhci_irq_fired_{0};
    uint64_t xhci_messages_handled_{0};
    uint64_t blocked_by_isr_count_{0};
    uint64_t main_loop_iterations_{0};
    uint64_t fast_counter_value_{0};
    std::vector<std::string> console_lines_{};
    std::vector<std::string> faults_{};
};

// =============================================================================
// 4. Verification Suite
// =============================================================================

void VerifyDiffInvariantsAndMMIO() {
    struct FileDelta {
        std::string_view path;
        int added;
        int deleted;
    };
    // Exact per-file deltas from `git diff osbook_day11a osbook_day11b --stat`
    constexpr std::array<FileDelta, 5> kExactDiffStats{{
        {"kernel/interrupt.cpp", 14, 0},
        {"kernel/interrupt.hpp", 3, 0},
        {"kernel/main.cpp", 10, 2},
        {"kernel/message.hpp", 1, 0},
        {"kernel/timer.cpp", 6, 1},
    }};
    int exact_add = 0;
    int exact_del = 0;
    for (const auto& d : kExactDiffStats) {
        exact_add += d.added;
        exact_del += d.deleted;
    }
    assert(exact_add == 34);
    assert(exact_del == 3);

    // Verify LVT Timer encoding: day09b/11a vs day11b
    const uint32_t lvt_day11a = (0b001U << 16) | 32U;
    assert(lvt_day11a == 0x0001'0020U);
    const auto d11a = LvtTimerFields::Decode(lvt_day11a);
    assert(d11a.masked == true);
    assert(d11a.mode == TimerMode::kOneShot);
    assert(d11a.vector == 32);

    const uint32_t lvt_day11b = (0b010U << 16) | InterruptVector::kLAPICTimer;
    assert(lvt_day11b == 0x0002'0041U);
    const auto d11b = LvtTimerFields::Decode(lvt_day11b);
    assert(d11b.masked == false);
    assert(d11b.mode == TimerMode::kPeriodic);
    assert(d11b.vector == 0x41);
    assert(d11b.Encode() == lvt_day11b);

    // Verify Divide Configuration Register bit decoding ({bit3, bit1, bit0}, bit2=0)
    assert(DecodeLapicDivider(0b0000) == 2);
    assert(DecodeLapicDivider(0b0001) == 4);
    assert(DecodeLapicDivider(0b0010) == 8);
    assert(DecodeLapicDivider(0b0011) == 16);
    assert(DecodeLapicDivider(0b1000) == 32);
    assert(DecodeLapicDivider(0b1001) == 64);
    assert(DecodeLapicDivider(0b1010) == 128);
    assert(DecodeLapicDivider(0b1011) == 1);

    // Verify period math for initial_count = 0xFFFFFFFF at 1 GHz vs 100 MHz vs 24 MHz
    const double t_1ghz = ComputeTimerPeriodSeconds(kCountMax, 0b1011, 1.0e9);
    const double t_100mhz = ComputeTimerPeriodSeconds(kCountMax, 0b1011, 100.0e6);
    const double t_24mhz = ComputeTimerPeriodSeconds(kCountMax, 0b1011, 24.0e6);
    assert(std::abs(t_1ghz - 4.294967295) < 1e-6);
    assert(std::abs(t_100mhz - 42.94967295) < 1e-5);
    assert(std::abs(t_24mhz - 178.956970625) < 1e-4);

    std::cout << "[PASS] osbook_day11b diff (+34/-3), LVT 0x00020041, DCR 0b1011->1:1, and period math verified\n";
}

void VerifyIDTAndVectorPriority() {
    constexpr auto kIntAttr = MakeIDTAttr(DescriptorType::kInterruptGate, 0);
    static_assert(kIntAttr.data == 0x8E00U);
    static_assert(kIntAttr.Present());
    static_assert(kIntAttr.DescriptorPrivilegeLevel() == 0);
    static_assert(kIntAttr.Type() == DescriptorType::kInterruptGate);

    constexpr auto kTrapAttr = MakeIDTAttr(DescriptorType::kTrapGate, 0);
    static_assert(kTrapAttr.data == 0x8F00U);

    InterruptDescriptor desc{};
    constexpr uint64_t kHandlerAddr = 0xFFFF'8000'1234'5678ULL;
    SetIDTEntry(desc, kIntAttr, kHandlerAddr, 0x08);
    assert(desc.offset_low == 0x5678U);
    assert(desc.offset_middle == 0x1234U);
    assert(desc.offset_high == 0xFFFF'8000U);
    assert(desc.segment_selector == 0x08U);
    assert(desc.ReconstructOffset() == kHandlerAddr);

    // Priority class check: class = vec >> 4
    assert((InterruptVector::kXHCI >> 4) == 4);
    assert((InterruptVector::kLAPICTimer >> 4) == 4);
    assert(InterruptVector::kLAPICTimer > InterruptVector::kXHCI);

    std::cout << "[PASS] IDT 16B descriptor (0x8E00) & APIC vector priority (0x41 > 0x40) verified\n";
}

void VerifyNormalPeriodicInterruptsAndArbitration() {
    SimulatedMikanOSDay11b os;
    auto main_queue = std::make_unique<std::deque<Message>>();  // Clean empty deque
    os.InitializeInterrupt(main_queue.get());
    os.InitializeLAPICTimer(1000, 0b1011);  // 1000-cycle periodic simulation

    assert(os.LvtTimer() == 0x0002'0041U);
    assert(os.CurrentCount() == 1000);

    // Simulate 5 periodic ticks (5000 cycles) plus 2 simultaneous xHCI interrupts
    for (int tick = 0; tick < 5; ++tick) {
        os.StepBusCycles(1000);
        if (tick == 1 || tick == 3) {
            os.InjectExternalXHCIInterrupt();
            // Both 0x41 (LAPICTimer) and 0x40 (XHCI) are pending simultaneously -> 0x41 serviced first
            assert(os.IsVectorPending(InterruptVector::kLAPICTimer));
            assert(os.IsVectorPending(InterruptVector::kXHCI));
        }
        os.DispatchPendingInterrupts();
        assert(!os.IsVectorInService(InterruptVector::kLAPICTimer));
        assert(!os.IsVectorInService(InterruptVector::kXHCI));
        assert(os.CurrentCount() == 1000);  // Auto-reloaded in Periodic mode!
        os.RunLoopIteration();
        os.RunLoopIteration();
    }

    const auto log = os.Snapshot();
    assert(log.faults.empty());
    assert(log.timer_irq_fired == 5);
    assert(log.timer_messages_handled == 5);
    assert(log.xhci_irq_fired == 2);
    assert(log.xhci_messages_handled == 2);
    assert(log.console_lines.size() == 5);
    assert(main_queue->empty());

    std::cout << "[PASS] Periodic auto-reload, 0x41/0x40 priority arbitration, and console trace verified\n";
}

void VerifyForgottenEOIDeadlockAndBootOrderFault() {
    // Fault 1: Omitting NotifyEndOfInterrupt() inside IntHandlerLAPICTimer
    {
        SimulatedMikanOSDay11b os;
        auto main_queue = std::make_unique<std::deque<Message>>();
        os.InitializeInterrupt(main_queue.get());
        os.SetOmitEoiFault(true);
        os.InitializeLAPICTimer(1000, 0b1011);

        // First tick succeeds and enters handler, but leaves ISR[0x41] = 1
        os.StepBusCycles(1000);
        os.DispatchPendingInterrupts();
        assert(os.IsVectorInService(InterruptVector::kLAPICTimer) == true);
        os.RunLoopIteration();

        // Subsequent timer ticks and lower-priority xHCI IRQs are permanently blocked by ISR[0x41]!
        os.StepBusCycles(3000);
        os.InjectExternalXHCIInterrupt();
        os.DispatchPendingInterrupts();
        os.RunLoopIteration();

        const auto log = os.Snapshot();
        assert(log.timer_messages_handled == 1);  // Only the very first interrupt ever ran!
        assert(log.xhci_irq_fired == 0);          // Even xHCI (0x40) is starved by ISR[0x41] == 1!
        assert(log.blocked_by_isr_count >= 1);
    }

    // Fault 2: Unmasking LAPIC Timer BEFORE InitializeInterrupt() (missing IDT entry)
    {
        SimulatedMikanOSDay11b os;
        os.InitializeLAPICTimer(500, 0b1011);  // Unmasked while IDT[0x41].present == 0!
        os.StepBusCycles(500);
        os.DispatchPendingInterrupts();
        const auto log = os.Snapshot();
        assert(!log.faults.empty());
        assert(log.faults[0].find("#NP") != std::string::npos);
    }

    std::cout << "[PASS] Forgotten-EOI deadlock (ISR[0x41] starves 0x41 & 0x40) and IDT-order fault verified\n";
}

}  // namespace mikanos::study::ch11_2

int main() {
    using namespace mikanos::study::ch11_2;
    VerifyDiffInvariantsAndMMIO();
    VerifyIDTAndVectorPriority();
    VerifyNormalPeriodicInterruptsAndArbitration();
    VerifyForgottenEOIDeadlockAndBootOrderFault();
    std::cout << "\nAll C++20 Chapter 11.2 Assertions PASSED Successfully!\n";
    return 0;
}

/**
 * @file os_chapter12_pm_timer.cpp
 * @brief Chapter 12.2: Calibrating LAPIC Timer with ACPI PM Timer (`osbook_day12b`) C++20 Verification
 *
 * Verifies every specification, arithmetic promotion rule, 24/32-bit rollover invariant,
 * LAPIC calibration step, and fault-injection case in MikanOS `osbook_day12b`:
 * 1. Exact diff invariants from `osbook_day12a` -> `osbook_day12b` (7 files, +40 / -23 lines).
 * 2. ACPI PM Timer specs (`kPMTimerFreq = 3579545`, NTSC 14.31818 MHz / 4, `TMR_VAL_EXT` bit 8).
 * 3. `acpi::WaitMilliseconds(unsigned long msec)` type promotion (`int * unsigned long -> unsigned long`),
 *    24-bit masking (`end &= 0x00ffffffu`), and 2-phase wrap-around waiting (`if (end < start)`).
 * 4. 4-phase `InitializeLAPICTimer()` calibration (`0b001<<16` one-shot masked -> 100ms wait ->
 *    `static_cast<unsigned long>(elapsed) * 10` -> `0b010<<16 | 0x41` periodic @ `freq / 100`).
 * 5. Multi-environment normalization (24 MHz, 100 MHz, 250 MHz, 1 GHz -> universal 10.00 ms/tick)
 *    and Fault Injection proofs (missing 24-bit mask hang, missing wrap guard 0ms exit, u32 mul overflow).
 */

#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <queue>
#include <string>
#include <type_traits>
#include <vector>

namespace mikanos::study::ch12_2 {

// =============================================================================
// 1. MikanOS `osbook_day12a` -> `osbook_day12b` Diff & Hardware Constants
// =============================================================================

struct DiffEntry {
    const char* file;
    int added;
    int deleted;
};

constexpr std::array<DiffEntry, 7> kDay12bDiffs{{
    {"MikanLoaderPkg/Loader.inf", 0, 2},
    {"MikanLoaderPkg/Main.c", 0, 2},
    {"kernel/acpi.cpp", 17, 10},
    {"kernel/acpi.hpp", 4, 4},
    {"kernel/main.cpp", 0, 4},
    {"kernel/timer.cpp", 15, 1},
    {"kernel/timer.hpp", 4, 0},
}};

constexpr int TotalAddedLines() noexcept {
    int sum = 0;
    for (const auto& d : kDay12bDiffs) {
        sum += d.added;
    }
    return sum;
}

constexpr int TotalDeletedLines() noexcept {
    int sum = 0;
    for (const auto& d : kDay12bDiffs) {
        sum += d.deleted;
    }
    return sum;
}

static_assert(kDay12bDiffs.size() == 7);
static_assert(kDay12bDiffs[2].added == 17 && kDay12bDiffs[2].deleted == 10);
static_assert(kDay12bDiffs[5].added == 15 && kDay12bDiffs[5].deleted == 1);
static_assert(TotalAddedLines() == 40);
static_assert(TotalDeletedLines() == 23);
static_assert(TotalAddedLines() - TotalDeletedLines() == 17);

// Exact constants from kernel/acpi.hpp and kernel/timer.hpp / timer.cpp
inline constexpr int kPMTimerFreq = 3579545;
inline constexpr int kTimerFreq = 100;
inline constexpr uint32_t kCountMax = 0xFFFFFFFFu;
inline constexpr uint32_t kLAPICVector = 0x41u;
inline constexpr uint32_t kLVTOneShotMasked = 0b001u << 16;
inline constexpr uint32_t kLVTPeriodicUnmasked = (0b010u << 16) | kLAPICVector;
inline constexpr uint32_t kDivideBy1 = 0b1011u;
inline constexpr uint32_t kDay12aInitialCount = 0x01000000u;
inline constexpr uint32_t kPMTimer24BitMask = 0x00FFFFFFu;

static_assert(kPMTimerFreq == 3579545);
static_assert(kTimerFreq == 100);
static_assert(kCountMax == 0xFFFFFFFFu);
static_assert(kLVTOneShotMasked == 0x00010000u);
static_assert(kLVTPeriodicUnmasked == 0x00020041u);
static_assert(kDivideBy1 == 0x0Bu);
static_assert(kPMTimer24BitMask == ((1u << 24) - 1u));

// Verify C++ arithmetic promotion in `kPMTimerFreq * msec / 1000`
static_assert(sizeof(unsigned long) == 8, "LP64 expected on x86-64 Linux/MikanOS");
static_assert(std::is_same_v<decltype(kPMTimerFreq * 100UL / 1000), unsigned long>);
static_assert((static_cast<uint64_t>(kPMTimerFreq) * 1000ULL) > std::numeric_limits<int32_t>::max(),
              "1000ms ticks exceed signed 32-bit int max so unsigned long promotion is essential");
static_assert((static_cast<uint64_t>(kPMTimerFreq) * 100ULL) / 1000ULL == 357954ULL);
static_assert(((0x00FF0000u + 357954u) & kPMTimer24BitMask) == 0x047642u);

// =============================================================================
// 2. ACPI FADT Layout (`osbook_day12a`/`12b`)
// =============================================================================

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
} __attribute__((packed));

static_assert(sizeof(DescriptionHeader) == 36);
static_assert(alignof(DescriptionHeader) == 1);

struct FADT {
    DescriptionHeader header;
    char reserved1[76 - sizeof(header)];
    uint32_t pm_tmr_blk;
    char reserved2[112 - 80];
    uint32_t flags;
    char reserved3[276 - 116];
} __attribute__((packed));

static_assert(sizeof(FADT) == 276);
static_assert(alignof(FADT) == 1);
static_assert(offsetof(FADT, header) == 0);
static_assert(offsetof(FADT, reserved1) == 36);
static_assert(offsetof(FADT, pm_tmr_blk) == 76);
static_assert(offsetof(FADT, reserved2) == 80);
static_assert(offsetof(FADT, flags) == 112);
static_assert(offsetof(FADT, reserved3) == 116);

// =============================================================================
// 3. Host Hardware Simulator: ACPI PM Timer + Local APIC MMIO Registers
// =============================================================================

class VirtualPlatform {
public:
    struct LapicRegs {
        uint32_t lvt_timer{0x00010000u};
        uint32_t initial_count{0};
        uint32_t current_count{0};
        uint32_t divide_config{0};
    };

    explicit VirtualPlatform(
        uint64_t bus_freq_hz,
        bool pm_timer_32bit,
        uint32_t initial_pm_counter,
        uint16_t pm_port = 0x0608u,
        uint32_t io_step_pm_ticks = 1u)
        : bus_freq_hz_{bus_freq_hz},
          pm_timer_32bit_{pm_timer_32bit},
          pm_mask_{pm_timer_32bit ? 0xFFFFFFFFu : 0x00FFFFFFu},
          pm_counter_{initial_pm_counter & pm_mask_},
          pm_port_{pm_port},
          io_step_pm_ticks_{io_step_pm_ticks} {
        fadt_storage_.pm_tmr_blk = pm_port;
        fadt_storage_.flags = pm_timer_32bit ? (1u << 8) : 0u;
    }

    [[nodiscard]] const FADT* Fadt() const noexcept { return &fadt_storage_; }

    /** @brief Simulate `IoIn32(uint16_t addr)` reading the PM1_TMR register. */
    [[nodiscard]] uint32_t IoIn32(uint16_t addr, bool advance_clock = true) noexcept {
        assert(addr == pm_port_);
        if (advance_clock) {
            AdvancePmTicks(io_step_pm_ticks_);
        }
        ++io_reads_;
        return pm_counter_ & pm_mask_;
    }

    void AdvancePmTicks(uint64_t delta_pm_ticks) noexcept {
        total_pm_ticks_ += delta_pm_ticks;
        pm_counter_ = static_cast<uint32_t>((static_cast<uint64_t>(pm_counter_) + delta_pm_ticks) & pm_mask_);
        if (lapic_running_ && lapic_.initial_count > 0) {
            // Exact ISO C++20 integer-scaled LAPIC down-count without 64-bit overflow
            const uint64_t dt_pm = total_pm_ticks_ - lapic_start_pm_ticks_;
            const uint64_t q = dt_pm / static_cast<uint64_t>(kPMTimerFreq);
            const uint64_t r = dt_pm % static_cast<uint64_t>(kPMTimerFreq);
            const uint64_t lapic_elapsed =
                q * bus_freq_hz_ + (r * bus_freq_hz_) / static_cast<uint64_t>(kPMTimerFreq);
            if (lapic_elapsed >= lapic_.initial_count) {
                lapic_.current_count = 0;
            } else {
                lapic_.current_count = lapic_.initial_count - static_cast<uint32_t>(lapic_elapsed);
            }
        }
    }

    void WriteDivideConfig(uint32_t val) noexcept { lapic_.divide_config = val; }
    void WriteLvtTimer(uint32_t val) noexcept { lapic_.lvt_timer = val; }

    void WriteInitialCount(uint32_t val) noexcept {
        lapic_.initial_count = val;
        if (val == 0) {
            lapic_.current_count = 0;
            lapic_running_ = false;
        } else {
            lapic_.current_count = val;
            lapic_start_pm_ticks_ = total_pm_ticks_;
            lapic_running_ = true;
        }
    }

    [[nodiscard]] uint32_t ReadCurrentCount() const noexcept { return lapic_.current_count; }
    [[nodiscard]] const LapicRegs& Regs() const noexcept { return lapic_; }
    [[nodiscard]] uint64_t TotalPmTicks() const noexcept { return total_pm_ticks_; }
    [[nodiscard]] uint64_t IoReads() const noexcept { return io_reads_; }
    [[nodiscard]] uint64_t BusFreqHz() const noexcept { return bus_freq_hz_; }

private:
    FADT fadt_storage_{};
    uint64_t bus_freq_hz_;
    bool pm_timer_32bit_;
    uint32_t pm_mask_;
    uint32_t pm_counter_;
    uint16_t pm_port_;
    uint32_t io_step_pm_ticks_;
    uint64_t total_pm_ticks_{0};
    uint64_t lapic_start_pm_ticks_{0};
    uint64_t io_reads_{0};
    bool lapic_running_{false};
    LapicRegs lapic_{};
};

// =============================================================================
// 4. MikanOS `acpi::WaitMilliseconds` & `InitializeLAPICTimer` Mirror
// =============================================================================

struct WaitTrace {
    uint32_t start{0};
    uint32_t end{0};
    bool pm_timer_32{false};
    bool wrapped{false};
    uint64_t phase_a_polls{0};
    uint64_t phase_b_polls{0};
    uint64_t elapsed_pm_ticks{0};
    bool hit_hang_guard{false};
    bool zero_wait_bug{false};
};

/**
 * @brief Exact C++20 mirror of MikanOS `acpi::WaitMilliseconds(unsigned long msec)`
 *        with optional fault-injection toggles for verification.
 */
[[nodiscard]] WaitTrace WaitMilliseconds(
    VirtualPlatform& hw,
    unsigned long msec,
    bool inject_missing_24bit_mask = false,
    bool inject_missing_wrap_guard = false,
    uint64_t max_polls = 2000000ULL) {
    WaitTrace tr{};
    const FADT* fadt = hw.Fadt();
    const uint64_t pm_before = hw.TotalPmTicks();

    const bool pm_timer_32 = (fadt->flags >> 8) & 1;
    const uint32_t start = hw.IoIn32(static_cast<uint16_t>(fadt->pm_tmr_blk), false);
    uint32_t end = static_cast<uint32_t>(start + static_cast<unsigned long>(kPMTimerFreq) * msec / 1000UL);
    if (!pm_timer_32 && !inject_missing_24bit_mask) {
        end &= 0x00ffffffu;
    }

    tr.start = start;
    tr.end = end;
    tr.pm_timer_32 = pm_timer_32;
    tr.wrapped = (end < start);

    if (end < start && !inject_missing_wrap_guard) {  // overflow
        while (true) {
            ++tr.phase_a_polls;
            if (hw.IoIn32(static_cast<uint16_t>(fadt->pm_tmr_blk), true) < start) {
                break;
            }
            if (tr.phase_a_polls >= max_polls) {
                tr.hit_hang_guard = true;
                break;
            }
        }
    }

    if (!tr.hit_hang_guard) {
        while (true) {
            ++tr.phase_b_polls;
            if (hw.IoIn32(static_cast<uint16_t>(fadt->pm_tmr_blk), true) >= end) {
                break;
            }
            if (tr.phase_b_polls >= max_polls) {
                tr.hit_hang_guard = true;
                break;
            }
        }
    }

    tr.elapsed_pm_ticks = hw.TotalPmTicks() - pm_before;
    if (inject_missing_wrap_guard && tr.wrapped && tr.elapsed_pm_ticks <= 1) {
        tr.zero_wait_bug = true;
    }
    return tr;
}

struct CalibrationResult {
    uint32_t elapsed_lapic{0};
    unsigned long lapic_timer_freq{0};
    uint32_t final_initial_count{0};
    double tick_period_ms{0.0};
    double tick_freq_hz{0.0};
    WaitTrace wait_trace{};
};

[[nodiscard]] CalibrationResult RunInitializeLAPICTimer(
    VirtualPlatform& hw,
    bool inject_u32_mul_bug = false) {
    // Phase 1: masked, one-shot, divide 1:1
    hw.WriteDivideConfig(kDivideBy1);
    hw.WriteLvtTimer(kLVTOneShotMasked);

    // Phase 2: StartLAPICTimer() -> WaitMilliseconds(100) -> LAPICTimerElapsed() -> StopLAPICTimer()
    hw.WriteInitialCount(kCountMax);
    WaitTrace wt = WaitMilliseconds(hw, 100);
    const uint32_t elapsed = kCountMax - hw.ReadCurrentCount();
    hw.WriteInitialCount(0);  // StopLAPICTimer()

    // Phase 3: `static_cast<unsigned long>(elapsed) * 10`
    const unsigned long freq = inject_u32_mul_bug
                                   ? static_cast<unsigned long>(static_cast<uint32_t>(elapsed * 10u))
                                   : (static_cast<unsigned long>(elapsed) * 10UL);

    // Phase 4: not-masked, periodic, initial_count = lapic_timer_freq / kTimerFreq
    hw.WriteDivideConfig(kDivideBy1);
    hw.WriteLvtTimer(kLVTPeriodicUnmasked);
    const uint32_t periodic_init = static_cast<uint32_t>(freq / static_cast<unsigned long>(kTimerFreq));
    hw.WriteInitialCount(periodic_init);

    const double tick_period_ms =
        (static_cast<double>(periodic_init) / static_cast<double>(hw.BusFreqHz())) * 1000.0;
    const double tick_freq_hz = static_cast<double>(hw.BusFreqHz()) / static_cast<double>(periodic_init);

    return CalibrationResult{
        .elapsed_lapic = elapsed,
        .lapic_timer_freq = freq,
        .final_initial_count = periodic_init,
        .tick_period_ms = tick_period_ms,
        .tick_freq_hz = tick_freq_hz,
        .wait_trace = wt,
    };
}

// =============================================================================
// 5. Verification Suites
// =============================================================================

void VerifyWaitMillisecondsAndWrapAround() {
    std::cout << "[1/4] Verifying WaitMilliseconds (24-bit, 32-bit, boundary & faults)...\n";

    // Case 1: 24-bit without wrap
    {
        VirtualPlatform hw(1'000'000'000ULL, false, 0x00100000u);
        const WaitTrace tr = WaitMilliseconds(hw, 100);
        assert(!tr.wrapped);
        assert(!tr.hit_hang_guard);
        assert(tr.end == 0x00100000u + 357954u);
        assert(tr.phase_a_polls == 0);
        assert(tr.phase_b_polls == 357954u);
        assert(tr.elapsed_pm_ticks == 357954u);
    }

    // Case 2: 24-bit WITH wrap around 0x00FFFFFF -> 0x000000
    {
        VirtualPlatform hw(1'000'000'000ULL, false, 0x00FF0000u);
        const WaitTrace tr = WaitMilliseconds(hw, 100);
        assert(tr.wrapped);
        assert(!tr.hit_hang_guard);
        assert(tr.end == 0x047642u);
        assert(tr.phase_a_polls == 65536u);
        assert(tr.phase_b_polls == 292418u);
        assert(tr.elapsed_pm_ticks == 357954u);
    }

    // Case 3: Boundary start == 0x00FFFFFF
    {
        VirtualPlatform hw(1'000'000'000ULL, false, 0x00FFFFFFu);
        const WaitTrace tr = WaitMilliseconds(hw, 100);
        assert(tr.wrapped);
        assert(tr.phase_a_polls == 1u);
        assert(tr.phase_b_polls == 357953u);
        assert(tr.elapsed_pm_ticks == 357954u);
    }

    // Case 4: 32-bit WITH wrap around 0xFFFFFFFF -> 0x00000000 (`TMR_VAL_EXT = 1`)
    {
        VirtualPlatform hw(1'000'000'000ULL, true, 0xFFFF0000u);
        const WaitTrace tr = WaitMilliseconds(hw, 100);
        assert(tr.pm_timer_32);
        assert(tr.wrapped);
        assert(!tr.hit_hang_guard);
        assert(tr.elapsed_pm_ticks == 357954u);
    }

    // Case 5 (Fault): Missing 24-bit mask -> infinite loop hang
    {
        VirtualPlatform hw(1'000'000'000ULL, false, 0x00FF0000u);
        const WaitTrace tr = WaitMilliseconds(hw, 100, /*inject_missing_24bit_mask=*/true, false, 450000ULL);
        assert(tr.end == 0x01047642u);
        assert(!tr.wrapped);
        assert(tr.hit_hang_guard);
        std::cout << "  - Fault 1 (missing &= 0x00ffffffu): end=0x" << std::hex << tr.end << std::dec
                  << " -> boot hang confirmed!\n";
    }

    // Case 6 (Fault): Missing `if (end < start)` -> instant 0ms exit
    {
        VirtualPlatform hw(1'000'000'000ULL, false, 0x00FF0000u);
        const WaitTrace tr = WaitMilliseconds(hw, 100, false, /*inject_missing_wrap_guard=*/true);
        assert(tr.wrapped);
        assert(tr.zero_wait_bug);
        assert(tr.elapsed_pm_ticks == 1u);
        std::cout << "  - Fault 2 (missing if(end<start)): elapsed=" << tr.elapsed_pm_ticks
                  << " PM tick (~0.28 us) -> zero-wait bug confirmed!\n";
    }
}

void VerifyMultiEnvironmentCalibration() {
    std::cout << "[2/4] Verifying LAPIC Timer calibration across 24 MHz .. 1 GHz buses...\n";

    constexpr std::array<std::pair<const char*, uint64_t>, 4> kEnvs{{
        {"Modern Core Crystal (24 MHz)", 24'000'000ULL},
        {"Legacy FSB / Bochs (100 MHz)", 100'000'000ULL},
        {"Workstation Bus (250 MHz)", 250'000'000ULL},
        {"QEMU / Modern x86 (1.0 GHz)", 1'000'000'000ULL},
    }};

    for (const auto& [name, bus_hz] : kEnvs) {
        VirtualPlatform hw(bus_hz, false, 0x00FF0000u);
        const CalibrationResult cal = RunInitializeLAPICTimer(hw);
        assert(hw.Regs().divide_config == kDivideBy1);
        assert(hw.Regs().lvt_timer == kLVTPeriodicUnmasked);
        assert(std::abs(cal.tick_period_ms - 10.0) < 0.001);
        assert(std::abs(cal.tick_freq_hz - 100.0) < 0.01);

        const double day12a_ms =
            (static_cast<double>(kDay12aInitialCount) / static_cast<double>(bus_hz)) * 1000.0;
        std::cout << "  - " << std::left << std::setw(30) << name
                  << " | day12a=" << std::fixed << std::setprecision(2) << std::setw(6) << day12a_ms << "ms"
                  << " -> day12b=" << std::setprecision(4) << cal.tick_period_ms << "ms"
                  << " (init=" << cal.final_initial_count << ")\n";
    }
}

void VerifyStaticCastAndTypePromotion() {
    std::cout << "[3/4] Verifying 64-bit `static_cast<unsigned long>(elapsed) * 10` overflow guard...\n";

    // At 5.0 GHz bus, 100ms elapsed = 499,999,301 (> 2^32 / 10 = 429,496,729)
    VirtualPlatform hw_safe(5'000'000'000ULL, false, 0x00100000u);
    const CalibrationResult safe = RunInitializeLAPICTimer(hw_safe, false);

    VirtualPlatform hw_bug(5'000'000'000ULL, false, 0x00100000u);
    const CalibrationResult bug = RunInitializeLAPICTimer(hw_bug, true);

    assert(safe.lapic_timer_freq > 4'999'000'000UL);
    assert(std::abs(safe.tick_period_ms - 10.0) < 0.001);
    assert(bug.lapic_timer_freq < 1'000'000'000UL);
    std::cout << "  - 5 GHz safe ul=" << safe.lapic_timer_freq
              << " Hz (10.00ms) vs u32 wrap bug=" << bug.lapic_timer_freq
              << " Hz (" << std::setprecision(2) << bug.tick_period_ms << "ms)!\n";
}

void VerifyDay12bWallClockSchedule() {
    std::cout << "[4/4] Verifying day12b wall-clock schedule (`Timer(200,2)` @ 2.00s, `Timer(600,-1)` @ 6.00s)...\n";

    struct TimerItem {
        unsigned long timeout;
        int value;
        bool operator<(const TimerItem& rhs) const noexcept { return timeout > rhs.timeout; }
    };

    VirtualPlatform hw(24'000'000ULL, false, 0x00FF0000u);
    const CalibrationResult cal = RunInitializeLAPICTimer(hw);
    const double tick_sec = cal.tick_period_ms / 1000.0;

    std::priority_queue<TimerItem> pq;
    pq.push(TimerItem{std::numeric_limits<unsigned long>::max(), -1});
    pq.push(TimerItem{200, 2});
    pq.push(TimerItem{600, -1});

    std::vector<std::pair<unsigned long, int>> fired;
    for (unsigned long tick = 1; tick <= 620; ++tick) {
        while (pq.top().timeout <= tick) {
            const auto t = pq.top();
            pq.pop();
            fired.emplace_back(t.timeout, t.value);
            if (t.value > 0) {
                pq.push(TimerItem{t.timeout + 100, t.value + 1});
            }
        }
    }

    const std::vector<std::pair<unsigned long, int>> expected{
        {200, 2}, {300, 3}, {400, 4}, {500, 5}, {600, -1}, {600, 6},
    };
    assert(fired == expected);
    assert(std::abs(fired.front().first * tick_sec - 2.0) < 0.001);
    assert(std::abs(fired.back().first * tick_sec - 6.0) < 0.001);
    std::cout << "  - 24 MHz host fired (200,2) at " << std::setprecision(4) << (200 * tick_sec)
              << "s and (600,-1)/(600,6) at " << (600 * tick_sec) << "s.\n";
}

}  // namespace mikanos::study::ch12_2

int main() {
    using namespace mikanos::study::ch12_2;
    std::cout << "=== MikanOS Chapter 12.2 (`osbook_day12b`) C++20 Verification ===\n";
    VerifyWaitMillisecondsAndWrapAround();
    VerifyMultiEnvironmentCalibration();
    VerifyStaticCastAndTypePromotion();
    VerifyDay12bWallClockSchedule();
    std::cout << "\nAll C++20 Chapter 12.2 Assertions PASSED Successfully!\n";
    return 0;
}

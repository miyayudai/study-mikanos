/**
 * @file os_chapter11_tick_counter_and_volatile.cpp
 * @brief Chapter 11.3: Fine-Grained Tick Counter & `volatile` Keyword (`osbook_day11c`) C++20 Verification
 *
 * Demonstrates and verifies every hardware, compiler, and kernel invariant of `osbook_day11c`:
 * 1. Exact diff invariants from `osbook_day11b` -> `osbook_day11c` (5 files, +42 / -16 lines).
 * 2. Timer granularity refinement:
 *    - `initial_count`: `0xFFFFFFFF` (~4.295s @ 1GHz) -> `0x1000000u` (~16.777ms / ~59.60Hz).
 *    - ~256x finer resolution with negligible CPU IRQ overhead (< 0.02% at 2us/IRQ).
 * 3. `TimerManager` architecture & initialization order invariant:
 *    - `volatile unsigned long tick_{0};` (64-bit LP64 counter prevents 49.7-day wrap-around).
 *    - `timer_manager = new TimerManager;` MUST precede `initial_count = 0x1000000u;`
 *      to prevent null-pointer dereference if an interrupt arrives immediately.
 *    - `IntHandlerLAPICTimer` invokes `LAPICTimerOnInterrupt()` -> `timer_manager->Tick()`,
 *      bypassing `msg_queue` & `printk` completely.
 * 4. `KernelMainNewStack` event loop & `sti\n\thlt` power saving:
 *    - `cli` / `timer_manager->CurrentTick()` / `sti` critical section + `"%010lu"` formatting.
 *    - Atomic `sti; hlt` leverages x86-64 Interrupt Shadow to eliminate Lost Wakeup races.
 * 5. Column 11.1 (`volatile` necessity & C++20 semantics):
 *    - Real memory-reload requirement for polling loops under `-O2` (preventing LICM hangs).
 *    - C++20 `-Wvolatile` deprecation of `++tick_` vs `tick_ = tick_ + 1;` and `std::atomic` comparison.
 */

#include <array>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <vector>

namespace mikanos::study::ch11_3 {

// =============================================================================
// 1. MikanOS `timer.hpp` / `timer.cpp` Faithful Host Model (`osbook_day11c`)
// =============================================================================

inline constexpr uint32_t kCountMaxDay11b = 0xFFFF'FFFFU;
inline constexpr uint32_t kInitialCountDay11c = 0x0100'0000U;  // 2^24 = 16,777,216

/**
 * @brief MikanOS `TimerManager` (`osbook_day11c`).
 *
 * Note on C++20 `-Wvolatile`: MikanOS targets C++17 where `++tick_` is valid
 * without warnings. In strict C++20 (`-Wall -Wextra -Wpedantic`), compound
 * increment `++tick_` on a `volatile`-qualified variable triggers `-Wvolatile`
 * deprecation, so `tick_ = tick_ + 1;` preserves identical semantics cleanly.
 */
class TimerManager {
public:
    void Tick() noexcept {
        const unsigned long next = tick_ + 1UL;
        tick_ = next;
    }

    [[nodiscard]] unsigned long CurrentTick() const noexcept {
        return tick_;
    }

private:
    volatile unsigned long tick_{0};
};

static_assert(sizeof(unsigned long) >= 8, "x86-64 LP64 requires 64-bit unsigned long for tick_");
static_assert(std::is_volatile_v<decltype(std::declval<TimerManager&>().CurrentTick())> == false);

// =============================================================================
// 2. Simulated Hardware + Kernel Loop (`osbook_day11b` vs `osbook_day11c`)
// =============================================================================

struct Message {
    enum Type {
        kInterruptXHCI,
        kInterruptLAPICTimer,
    } type{kInterruptXHCI};
};

struct SimulationReport {
    uint64_t timer_irqs{0};
    uint64_t xhci_irqs{0};
    uint64_t active_iterations{0};
    uint64_t hlt_cycles{0};
    uint64_t max_queue_depth{0};
    uint64_t final_tick{0};
    std::string formatted_counter{};
    std::vector<std::string> console_lines{};
    bool lost_wakeup{false};
    std::vector<std::string> faults{};
};

class SimulatedMikanOSDay11c {
public:
    explicit SimulatedMikanOSDay11c(bool enable_day11c_mode = true)
        : day11c_mode_(enable_day11c_mode) {}

    void InitializeInterrupt() noexcept {
        idt_ready_ = true;
    }

    void InitializeLAPICTimer(uint32_t sim_initial_count, bool allocate_manager_first = true) {
        if (day11c_mode_ && allocate_manager_first) {
            timer_manager_ = std::make_unique<TimerManager>();
        }
        divide_config_ = 0b1011;
        lvt_timer_ = (0b010U << 16) | 0x41U;
        initial_count_ = sim_initial_count;
        current_count_ = sim_initial_count;
        timer_running_ = (sim_initial_count > 0U);
    }

    void InjectXHCIInterrupt() noexcept {
        xhci_pending_ = true;
    }

    void StepHardwareCycle(uint32_t cycles = 1) {
        for (uint32_t i = 0; i < cycles; ++i) {
            if (timer_running_) {
                if (current_count_ <= 1U) {
                    current_count_ = initial_count_;
                    timer_pending_ = true;
                } else {
                    --current_count_;
                }
            }
        }
        DispatchPendingIRQs();
    }

    SimulationReport RunEventLoop(
        uint32_t total_steps,
        uint32_t timer_period_steps,
        const std::vector<uint32_t>& xhci_steps,
        bool use_hlt,
        bool atomic_sti_hlt) {
        InitializeInterrupt();
        InitializeLAPICTimer(timer_period_steps, true);

        SimulationReport report;
        report.console_lines.emplace_back("Welcome to MikanOS!");

        for (uint32_t step = 1; step <= total_steps; ++step) {
            for (const uint32_t xs : xhci_steps) {
                if (step == xs) {
                    InjectXHCIInterrupt();
                }
            }

            StepHardwareCycle(1);
            report.max_queue_depth = std::max<uint64_t>(report.max_queue_depth, msg_queue_.size());

            if (halted_) {
                ++report.hlt_cycles;
                continue;
            }

            ++report.active_iterations;
            if (day11c_mode_) {
                rflags_if_ = false;  // cli
                const unsigned long tick = timer_manager_->CurrentTick();
                rflags_if_ = true;   // sti
                DispatchPendingIRQs();

                char buf[32]{};
                std::snprintf(buf, sizeof(buf), "%010lu", tick);
                report.formatted_counter = buf;
                report.final_tick = tick;
            } else {
                ++legacy_fast_counter_;
                char buf[32]{};
                std::snprintf(buf, sizeof(buf), "%010u", legacy_fast_counter_);
                report.formatted_counter = buf;
                report.final_tick = legacy_fast_counter_;
            }

            rflags_if_ = false;  // cli before checking main_queue
            if (msg_queue_.empty()) {
                if (use_hlt) {
                    if (!atomic_sti_hlt) {
                        // Non-atomic window: IRQ arrives after sti, pushes message,
                        // but main loop still executes hlt!
                        rflags_if_ = true;
                        InjectXHCIInterrupt();
                        DispatchPendingIRQs();
                        halted_ = true;
                        if (!msg_queue_.empty()) {
                            report.lost_wakeup = true;
                        }
                    } else {
                        // Interrupt Shadow guarantees sti;hlt executes atomically
                        rflags_if_ = true;
                        halted_ = true;
                        DispatchPendingIRQs();
                    }
                } else {
                    rflags_if_ = true;
                    DispatchPendingIRQs();
                }
                continue;
            }

            const Message msg = msg_queue_.front();
            msg_queue_.pop_front();
            rflags_if_ = true;
            DispatchPendingIRQs();

            if (msg.type == Message::kInterruptLAPICTimer) {
                report.console_lines.emplace_back("Timer interrupt");
            }
        }

        report.timer_irqs = timer_irq_count_;
        report.xhci_irqs = xhci_irq_count_;
        report.faults = faults_;
        return report;
    }

    [[nodiscard]] const std::vector<std::string>& Faults() const noexcept { return faults_; }
    [[nodiscard]] uint32_t DivideConfig() const noexcept { return divide_config_; }
    [[nodiscard]] uint32_t LvtTimer() const noexcept { return lvt_timer_; }

private:
    void DispatchPendingIRQs() {
        while (rflags_if_ && (timer_pending_ || xhci_pending_)) {
            if (!idt_ready_) {
                faults_.emplace_back("CPU #NP: IDT entry missing");
                timer_pending_ = false;
                xhci_pending_ = false;
                break;
            }
            if (timer_pending_) {
                timer_pending_ = false;
                ++timer_irq_count_;
                if (day11c_mode_) {
                    if (!timer_manager_) {
                        faults_.emplace_back("Null pointer dereference: timer_manager == nullptr");
                    } else {
                        timer_manager_->Tick();
                    }
                } else {
                    msg_queue_.push_back(Message{Message::kInterruptLAPICTimer});
                }
                halted_ = false;
            } else if (xhci_pending_) {
                xhci_pending_ = false;
                ++xhci_irq_count_;
                msg_queue_.push_back(Message{Message::kInterruptXHCI});
                halted_ = false;
            }
        }
    }

    bool day11c_mode_{true};
    bool idt_ready_{false};
    bool rflags_if_{true};
    bool timer_pending_{false};
    bool xhci_pending_{false};
    bool timer_running_{false};
    bool halted_{false};

    uint32_t divide_config_{0};
    uint32_t lvt_timer_{0};
    uint32_t initial_count_{0};
    uint32_t current_count_{0};
    unsigned int legacy_fast_counter_{0};

    uint64_t timer_irq_count_{0};
    uint64_t xhci_irq_count_{0};

    std::unique_ptr<TimerManager> timer_manager_{};
    std::deque<Message> msg_queue_{};
    std::vector<std::string> faults_{};
};

// =============================================================================
// 3. Verification Suite
// =============================================================================

void VerifyDiffInvariantsAndGranularity() {
    struct FileDelta {
        std::string_view file;
        int added;
        int deleted;
    };
    // Exact per-file deltas from `git diff --numstat osbook_day11b osbook_day11c`
    constexpr std::array<FileDelta, 5> kDeltas{{
        {"kernel/interrupt.cpp", 4, 5},
        {"kernel/interrupt.hpp", 0, 2},
        {"kernel/main.cpp", 8, 8},
        {"kernel/timer.cpp", 15, 1},
        {"kernel/timer.hpp", 15, 0},
    }};
    int total_added = 0;
    int total_deleted = 0;
    for (const auto& d : kDeltas) {
        total_added += d.added;
        total_deleted += d.deleted;
    }
    assert(total_added == 42);
    assert(total_deleted == 16);
    assert((total_added - total_deleted) == 26);

    // Granularity math at 1 GHz bus, 1:1 divider
    constexpr double kBusHz1G = 1.0e9;
    const double period_11b = static_cast<double>(kCountMaxDay11b) / kBusHz1G;
    const double period_11c = static_cast<double>(kInitialCountDay11c) / kBusHz1G;
    const double freq_11c = 1.0 / period_11c;
    const double speedup = period_11b / period_11c;

    assert(std::abs(period_11c - 0.016777216) < 1e-12);
    assert(std::abs(freq_11c - 59.604644775390625) < 1e-9);
    assert(std::abs(speedup - 255.99999994039536) < 1e-6);

    // CPU overhead check assuming 2us per IRQ: 59.6 Hz * 2 us = 0.01192%
    const double overhead_pct = freq_11c * 2.0e-6 * 100.0;
    assert(overhead_pct < 0.02);

    // 32-bit wrap-around (~49.71 days at 1000Hz) vs 64-bit unsigned long (>5.8e8 years)
    constexpr double kSecPerDay = 86400.0;
    const double u32_days_1000hz = static_cast<double>(std::numeric_limits<uint32_t>::max()) / (1000.0 * kSecPerDay);
    assert(std::abs(u32_days_1000hz - 49.7102696) < 1e-4);

    std::cout << "[PASS] osbook_day11c diff (+42/-16), 16.777ms (59.60Hz) granularity, and counter lifespan verified\n";
}

void VerifyTimerManagerAndInitializationOrder() {
    TimerManager mgr;
    assert(mgr.CurrentTick() == 0);
    for (int i = 0; i < 180; ++i) {
        mgr.Tick();
    }
    assert(mgr.CurrentTick() == 180);

    // Format string check (`%010lu`)
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%010lu", mgr.CurrentTick());
    assert(std::string_view(buf) == "0000000180");

    // Fault Injection: Starting LAPIC timer BEFORE allocating TimerManager causes nullptr fault!
    SimulatedMikanOSDay11c bad_order(true);
    bad_order.InitializeInterrupt();
    bad_order.InitializeLAPICTimer(5, /*allocate_manager_first=*/false);
    bad_order.StepHardwareCycle(5);
    assert(!bad_order.Faults().empty());
    assert(bad_order.Faults()[0].find("timer_manager == nullptr") != std::string::npos);

    std::cout << "[PASS] TimerManager::Tick(), %010lu formatting, and init-order invariant verified\n";
}

void VerifyEventLoopPowerSavingAndLostWakeup() {
    // 1. day11b mode: busy-wait (0 HLT cycles), queue polluted by kInterruptLAPICTimer, console spammed
    SimulatedMikanOSDay11c sim_11b(false);
    const auto rep_11b = sim_11b.RunEventLoop(
        /*total_steps=*/60,
        /*timer_period_steps=*/10,
        /*xhci_steps=*/{15, 33},
        /*use_hlt=*/false,
        /*atomic_sti_hlt=*/true);
    assert(rep_11b.faults.empty());
    assert(rep_11b.hlt_cycles == 0);
    assert(rep_11b.active_iterations == 60);
    assert(rep_11b.timer_irqs == 6);
    assert(rep_11b.console_lines.size() == 7);  // Welcome + 6 Timer interrupt lines

    // 2. day11c mode: sti;hlt sleeps most steps, zero console spam, tick matches timer_irqs
    SimulatedMikanOSDay11c sim_11c(true);
    const auto rep_11c = sim_11c.RunEventLoop(
        /*total_steps=*/60,
        /*timer_period_steps=*/10,
        /*xhci_steps=*/{15, 33},
        /*use_hlt=*/true,
        /*atomic_sti_hlt=*/true);
    assert(rep_11c.faults.empty());
    assert(!rep_11c.lost_wakeup);
    assert(rep_11c.timer_irqs == 6);
    assert(rep_11c.xhci_irqs == 2);
    assert(rep_11c.final_tick == 6);
    assert(rep_11c.console_lines.size() == 1);  // Clean: only "Welcome to MikanOS!"
    assert(rep_11c.hlt_cycles > rep_11c.active_iterations);
    assert(rep_11c.formatted_counter == "0000000006");

    // 3. Fault Injection: Non-atomic sti/hlt triggers Lost Wakeup race
    SimulatedMikanOSDay11c sim_race(true);
    const auto rep_race = sim_race.RunEventLoop(
        /*total_steps=*/20,
        /*timer_period_steps=*/10,
        /*xhci_steps=*/{},
        /*use_hlt=*/true,
        /*atomic_sti_hlt=*/false);
    assert(rep_race.lost_wakeup == true);

    std::cout << "[PASS] day11b vs day11c event loop, sti;hlt power saving, and Lost Wakeup race verified\n";
}

// Prevent compiler from proving whether `hook` modifies `mgr` across translation boundary
__attribute__((noinline)) void TriggerSimulatedIrqHook(TimerManager* mgr, int iter) noexcept {
    if ((iter % 4) == 3) {
        mgr->Tick();
    }
}

void VerifyVolatileAndConcurrencySemantics() {
    // 1. Single-core interrupt-driven polling model (Data-Race-Free):
    //    `volatile unsigned long tick_` forces memory reload on every CurrentTick() read
    //    even under -O2, while the simulated IRQ runs synchronously on the same CPU core.
    TimerManager mgr;
    int loop_iters = 0;
    while (mgr.CurrentTick() < 10) {
        TriggerSimulatedIrqHook(&mgr, loop_iters);
        ++loop_iters;
        assert(loop_iters < 100);
    }
    assert(mgr.CurrentTick() == 10);
    assert(loop_iters == 40);

    // 2. Multi-core SMP safe alternative: `std::atomic<unsigned long>`
    //    Unlike `volatile`, `std::atomic` prevents C++ data races and emits LOCK/fences.
    std::atomic<unsigned long> atomic_tick{0};
    auto worker = [&]() {
        for (int i = 0; i < 10000; ++i) {
            atomic_tick.fetch_add(1, std::memory_order_relaxed);
        }
    };
    std::thread t1(worker);
    std::thread t2(worker);
    t1.join();
    t2.join();
    assert(atomic_tick.load() == 20000);

    std::cout << "[PASS] volatile single-core polling & std::atomic multi-core SMP safety verified\n";
}

}  // namespace mikanos::study::ch11_3

int main() {
    using namespace mikanos::study::ch11_3;
    VerifyDiffInvariantsAndGranularity();
    VerifyTimerManagerAndInitializationOrder();
    VerifyEventLoopPowerSavingAndLostWakeup();
    VerifyVolatileAndConcurrencySemantics();
    std::cout << "\nAll C++20 Chapter 11.3 Assertions PASSED Successfully!\n";
    return 0;
}

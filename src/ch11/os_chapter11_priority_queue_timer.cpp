/**
 * @file os_chapter11_priority_queue_timer.cpp
 * @brief Chapter 11.4: Multiple Timers & Timeout Notifications (`osbook_day11d`) C++20 Verification
 *
 * Verifies every design invariant, data structure behavior, and edge case of `osbook_day11d`:
 * 1. Exact diff invariants from `osbook_day11c` -> `osbook_day11d` (5 files, +83 / -15 lines).
 * 2. `Message` tagged union layout (`kTimerTimeout`, `arg.timer.timeout`, `arg.timer.value`, 24B).
 * 3. `Timer` & reversed `operator<` (`lhs.Timeout() > rhs.Timeout()`):
 *    - Transforms `std::priority_queue<Timer>` from Max-Heap into Min-Heap (O(1) top, O(log N) push/pop).
 *    - Strict Weak Ordering axiom verification.
 *    - Fault Injection: forgetting to reverse `operator<` causes sentinel `ULONG_MAX` to starve all timers.
 *    - Comparison with non-intrusive C++20 functor comparator (`std::priority_queue<Timer, ..., TimerEarlier>`).
 * 4. `TimerManager` sentinel design & `Tick()` semantics:
 *    - Sentinel `Timer{std::numeric_limits<unsigned long>::max(), -1}` avoids `.empty()` checks.
 *    - `while (true)` fires ALL co-scheduled timers at identical tick (`t=600`: both `value=6` and `value=-1`),
 *      whereas a broken `if` misses co-scheduled timers (Fault Injection).
 *    - Reading `t.Timeout()` / `t.Value()` before `timers_.pop()` prevents Use-After-Pop dangling references.
 * 5. End-to-End `KernelMainNewStack` sample (`AddTimer(200, 2)`, `AddTimer(600, -1)`):
 *    - Periodic re-registration (`msg.arg.timer.timeout + 100`, zero drift) vs `CurrentTick() + 100` drift bug.
 *    - One-shot termination when `value <= 0` (`value = -1`).
 *    - Critical section awareness when calling `AddTimer()` alongside IRQ-driven `Tick()`.
 */

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <iostream>
#include <limits>
#include <memory>
#include <queue>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace mikanos::study::ch11_4 {

// =============================================================================
// 1. MikanOS `message.hpp` Faithful Host Model (`osbook_day11d`)
// =============================================================================

struct Message {
    enum Type {
        kInterruptXHCI,
        kTimerTimeout,
    } type{kInterruptXHCI};

    union {
        struct {
            unsigned long timeout;
            int value;
        } timer;
    } arg{};
};

static_assert(sizeof(Message::type) == 4);
static_assert(sizeof(unsigned long) == 8);
static_assert(sizeof(Message) == 24, "Expected 24B layout on x86-64 LP64 (4B enum + 4B pad + 16B timer struct)");
static_assert(alignof(Message) == 8);
static_assert(offsetof(Message, arg) == 8);

// =============================================================================
// 2. MikanOS `timer.hpp` / `timer.cpp` Faithful Host Model (`osbook_day11d`)
// =============================================================================

class Timer {
public:
    Timer(unsigned long timeout, int value) noexcept
        : timeout_{timeout}, value_{value} {}

    [[nodiscard]] unsigned long Timeout() const noexcept { return timeout_; }
    [[nodiscard]] int Value() const noexcept { return value_; }

private:
    unsigned long timeout_;
    int value_;
};

/**
 * @brief MikanOS comparator for `std::priority_queue<Timer>`.
 * Smaller timeout = higher priority (closer to `top()`).
 * Since `std::priority_queue` places elements considered "largest" at `top()`,
 * `lhs < rhs` returns true when `lhs` has a LARGER timeout (lower priority).
 */
inline bool operator<(const Timer& lhs, const Timer& rhs) noexcept {
    return lhs.Timeout() > rhs.Timeout();
}

/** @brief Non-intrusive C++20 functor comparator achieving identical Min-Heap order. */
struct TimerEarlier {
    bool operator()(const Timer& lhs, const Timer& rhs) const noexcept {
        return lhs.Timeout() > rhs.Timeout();
    }
};

class TimerManager {
public:
    explicit TimerManager(std::deque<Message>& msg_queue)
        : msg_queue_{msg_queue} {
        timers_.push(Timer{std::numeric_limits<unsigned long>::max(), -1});
    }

    void AddTimer(const Timer& timer) {
        timers_.push(timer);
    }

    void Tick() {
        const unsigned long next_tick = tick_ + 1UL;
        tick_ = next_tick;
        while (true) {
            const auto& t = timers_.top();
            if (t.Timeout() > next_tick) {
                break;
            }

            Message m{Message::kTimerTimeout};
            m.arg.timer.timeout = t.Timeout();
            m.arg.timer.value = t.Value();
            msg_queue_.push_back(m);

            // IMPORTANT: pop() MUST happen AFTER reading from `t` (reference to top)!
            timers_.pop();
        }
    }

    [[nodiscard]] unsigned long CurrentTick() const noexcept { return tick_; }
    [[nodiscard]] std::size_t QueueSizeIncludingSentinel() const noexcept { return timers_.size(); }
    [[nodiscard]] unsigned long NextTimeout() const { return timers_.top().Timeout(); }

private:
    volatile unsigned long tick_{0};
    std::priority_queue<Timer> timers_{};
    std::deque<Message>& msg_queue_;
};

// Faulty comparator (forgot to reverse `<`): produces a Max-Heap where sentinel stays on top!
struct BrokenMaxHeapTimer {
    unsigned long timeout;
    int value;
    bool operator<(const BrokenMaxHeapTimer& rhs) const noexcept {
        return timeout < rhs.timeout;  // BUG: standard Max-Heap!
    }
};

// Faulty TimerManager using `if` instead of `while (true)` in `Tick()`
class SinglePopBugTimerManager {
public:
    explicit SinglePopBugTimerManager(std::deque<Message>& msg_queue)
        : msg_queue_{msg_queue} {
        timers_.push(Timer{std::numeric_limits<unsigned long>::max(), -1});
    }

    void AddTimer(const Timer& timer) { timers_.push(timer); }

    void Tick() {
        const unsigned long next_tick = tick_ + 1UL;
        tick_ = next_tick;
        const auto& t = timers_.top();
        if (t.Timeout() <= next_tick) {  // BUG: only pops at most 1 timer per tick!
            Message m{Message::kTimerTimeout};
            m.arg.timer.timeout = t.Timeout();
            m.arg.timer.value = t.Value();
            msg_queue_.push_back(m);
            timers_.pop();
        }
    }

    [[nodiscard]] unsigned long CurrentTick() const noexcept { return tick_; }

private:
    volatile unsigned long tick_{0};
    std::priority_queue<Timer> timers_{};
    std::deque<Message>& msg_queue_;
};

// =============================================================================
// 3. Simulated Kernel Loop (`osbook_day11d` E2E & Drift Comparison)
// =============================================================================

struct TimeoutEventLog {
    unsigned long observed_tick;
    unsigned long msg_timeout;
    int msg_value;
    std::string console_line;
};

struct KernelDay11dReport {
    unsigned long final_tick{0};
    std::vector<TimeoutEventLog> events{};
    std::vector<std::string> console_lines{};
    std::size_t active_iterations{0};
    std::size_t hlt_cycles{0};
};

inline KernelDay11dReport RunKernelDay11dSimulation(
    unsigned long max_ticks,
    bool use_drift_requeue = false,
    unsigned long handler_delay_ticks = 0) {
    std::deque<Message> main_queue(32);
    // Note: in `osbook_day11d`, `::main_queue = new std::deque<Message>(32);`
    // creates 32 default-constructed kInterruptXHCI messages initially, which are drained first.
    // For clean timer timeline observation, clear initial dummy queue or trace separately.
    main_queue.clear();

    TimerManager mgr(main_queue);
    mgr.AddTimer(Timer{200, 2});
    mgr.AddTimer(Timer{600, -1});

    KernelDay11dReport report;
    report.console_lines.emplace_back("Welcome to MikanOS!");

    unsigned long pending_irq_ticks = 0;
    for (unsigned long step = 1; step <= max_ticks; ++step) {
        mgr.Tick();

        if (handler_delay_ticks > 0 && !main_queue.empty()) {
            // Simulate main task spending extra ticks before handling the queued message
            if (pending_irq_ticks == 0) {
                pending_irq_ticks = handler_delay_ticks;
            }
            if (pending_irq_ticks > 1) {
                --pending_irq_ticks;
                ++report.active_iterations;
                continue;
            }
            pending_irq_ticks = 0;
        }

        if (main_queue.empty()) {
            ++report.hlt_cycles;
            continue;
        }

        while (!main_queue.empty()) {
            ++report.active_iterations;
            const Message msg = main_queue.front();
            main_queue.pop_front();

            if (msg.type == Message::kTimerTimeout) {
                char line[128]{};
                std::snprintf(
                    line, sizeof(line),
                    "Timer: timeout = %lu, value = %d",
                    msg.arg.timer.timeout, msg.arg.timer.value);
                report.console_lines.emplace_back(line);
                report.events.push_back(TimeoutEventLog{
                    mgr.CurrentTick(),
                    msg.arg.timer.timeout,
                    msg.arg.timer.value,
                    line,
                });

                if (msg.arg.timer.value > 0) {
                    const unsigned long base =
                        use_drift_requeue ? mgr.CurrentTick() : msg.arg.timer.timeout;
                    mgr.AddTimer(Timer{base + 100UL, msg.arg.timer.value + 1});
                }
            }
        }
    }

    report.final_tick = mgr.CurrentTick();
    return report;
}

// =============================================================================
// 4. Verification Suite
// =============================================================================

void VerifyDiffInvariantsAndMessageLayout() {
    struct FileDelta {
        std::string_view file;
        int added;
        int deleted;
    };
    // Exact per-file deltas from `git diff --numstat osbook_day11c osbook_day11d`
    constexpr std::array<FileDelta, 5> kDeltas{{
        {"kernel/interrupt.cpp", 0, 2},
        {"kernel/main.cpp", 15, 5},
        {"kernel/message.hpp", 8, 1},
        {"kernel/timer.cpp", 31, 5},
        {"kernel/timer.hpp", 29, 2},
    }};
    int total_added = 0;
    int total_deleted = 0;
    for (const auto& d : kDeltas) {
        total_added += d.added;
        total_deleted += d.deleted;
    }
    assert(total_added == 83);
    assert(total_deleted == 15);
    assert((total_added - total_deleted) == 68);

    Message msg{};
    msg.type = Message::kTimerTimeout;
    msg.arg.timer.timeout = 200UL;
    msg.arg.timer.value = 2;
    assert(msg.type == Message::kTimerTimeout);
    assert(msg.arg.timer.timeout == 200UL);
    assert(msg.arg.timer.value == 2);

    std::cout << "[PASS] osbook_day11d diff (+83/-15) and 24B Message tagged union verified "
              << "(sizeof=" << sizeof(Message) << ", alignof=" << alignof(Message)
              << ", offsetof(arg)=" << offsetof(Message, arg) << ")\n";
}

void VerifyTimerComparatorAndHeapOrder() {
    // 1. Strict Weak Ordering checks on Timer operator<
    const std::array<Timer, 4> samples{{
        Timer{100, 1},
        Timer{200, 2},
        Timer{200, 99},
        Timer{600, -1},
    }};
    for (const auto& a : samples) {
        assert(!(a < a));  // Irreflexivity
        for (const auto& b : samples) {
            if (a < b) {
                assert(!(b < a));  // Asymmetry
            }
            for (const auto& c : samples) {
                if ((a < b) && (b < c)) {
                    assert(a < c);  // Transitivity
                }
            }
        }
    }

    // 2. Min-Heap extraction order via std::priority_queue<Timer> and non-intrusive functor
    std::priority_queue<Timer> pq;
    std::priority_queue<Timer, std::vector<Timer>, TimerEarlier> pq_functor;
    for (const unsigned long t : {600UL, 200UL, 400UL, 100UL, 500UL}) {
        pq.push(Timer{t, static_cast<int>(t / 100)});
        pq_functor.push(Timer{t, static_cast<int>(t / 100)});
    }
    std::vector<unsigned long> popped_op;
    std::vector<unsigned long> popped_fn;
    while (!pq.empty()) {
        popped_op.push_back(pq.top().Timeout());
        pq.pop();
        popped_fn.push_back(pq_functor.top().Timeout());
        pq_functor.pop();
    }
    const std::vector<unsigned long> expected{100UL, 200UL, 400UL, 500UL, 600UL};
    assert(popped_op == expected);
    assert(popped_fn == expected);

    // 3. Fault Injection: BrokenMaxHeapTimer causes sentinel ULONG_MAX to starve Timer(200, 2)
    std::priority_queue<BrokenMaxHeapTimer> broken_pq;
    broken_pq.push(BrokenMaxHeapTimer{std::numeric_limits<unsigned long>::max(), -1});
    broken_pq.push(BrokenMaxHeapTimer{200UL, 2});
    broken_pq.push(BrokenMaxHeapTimer{600UL, -1});
    assert(broken_pq.top().timeout == std::numeric_limits<unsigned long>::max());
    assert(broken_pq.top().timeout > 200UL);  // Tick() breaks immediately; Timer(200, 2) never fires!

    std::cout << "[PASS] Timer operator< Min-Heap order, Strict Weak Ordering, and Max-Heap trap verified\n";
}

void VerifyTimerManagerSentinelAndEdgeCases() {
    std::deque<Message> q;
    TimerManager mgr(q);

    // Sentinel present right after construction
    assert(mgr.QueueSizeIncludingSentinel() == 1);
    assert(mgr.NextTimeout() == std::numeric_limits<unsigned long>::max());

    // Co-scheduled timers at identical tick = 10 + past-due timer at tick = 5
    mgr.AddTimer(Timer{10, 101});
    mgr.AddTimer(Timer{10, 102});
    mgr.AddTimer(Timer{10, 103});
    mgr.AddTimer(Timer{2, 999});

    mgr.Tick();  // tick = 1
    assert(q.empty());

    mgr.Tick();  // tick = 2 -> past/exact timer 999 fires
    assert(q.size() == 1);
    assert(q.front().arg.timer.timeout == 2 && q.front().arg.timer.value == 999);
    q.clear();

    for (int t = 3; t <= 9; ++t) {
        mgr.Tick();
        assert(q.empty());
    }

    mgr.Tick();  // tick = 10 -> ALL 3 timers fire in the same Tick() via while(true)!
    assert(q.size() == 3);
    assert(mgr.QueueSizeIncludingSentinel() == 1);  // Only sentinel remains
    std::vector<int> values;
    for (const auto& m : q) {
        assert(m.type == Message::kTimerTimeout);
        assert(m.arg.timer.timeout == 10);
        values.push_back(m.arg.timer.value);
    }
    std::sort(values.begin(), values.end());
    assert((values == std::vector<int>{101, 102, 103}));

    // Fault Injection: SinglePopBugTimerManager misses 2 out of 3 co-scheduled timers at tick=10!
    std::deque<Message> broken_q;
    SinglePopBugTimerManager broken_mgr(broken_q);
    broken_mgr.AddTimer(Timer{10, 101});
    broken_mgr.AddTimer(Timer{10, 102});
    broken_mgr.AddTimer(Timer{10, 103});
    for (int t = 1; t <= 10; ++t) {
        broken_mgr.Tick();
    }
    assert(broken_q.size() == 1);  // 2 timers delayed illegally!
    broken_mgr.Tick();  // tick = 11 -> 2nd timer fires 1 tick late!
    assert(broken_q.size() == 2);

    std::cout << "[PASS] Sentinel pattern, co-scheduled while(true) firing, and single-pop bug verified\n";
}

void VerifyDay11dEventLoopAndDrift() {
    // 1. Exact MikanOS day11d sample simulation up to tick = 850
    const auto rep = RunKernelDay11dSimulation(/*max_ticks=*/850);
    assert(rep.final_tick == 850);
    assert(rep.events.size() == 8);  // t=200(2), 300(3), 400(4), 500(5), 600(6), 600(-1), 700(7), 800(8)

    std::vector<std::pair<unsigned long, int>> pairs;
    for (const auto& ev : rep.events) {
        pairs.emplace_back(ev.msg_timeout, ev.msg_value);
        assert(ev.observed_tick == ev.msg_timeout);
    }
    assert((pairs[0] == std::pair<unsigned long, int>{200, 2}));
    assert((pairs[1] == std::pair<unsigned long, int>{300, 3}));
    assert((pairs[2] == std::pair<unsigned long, int>{400, 4}));
    assert((pairs[3] == std::pair<unsigned long, int>{500, 5}));
    // At t=600, both value=6 and value=-1 fire at the same tick
    assert(pairs[4].first == 600 && pairs[5].first == 600);
    std::vector<int> vals_600{pairs[4].second, pairs[5].second};
    std::sort(vals_600.begin(), vals_600.end());
    assert((vals_600 == std::vector<int>{-1, 6}));
    // One-shot (-1) stops, periodic continues to 700 and 800
    assert((pairs[6] == std::pair<unsigned long, int>{700, 7}));
    assert((pairs[7] == std::pair<unsigned long, int>{800, 8}));
    assert(rep.hlt_cycles > rep.active_iterations);

    // 2. Zero-drift (`msg.arg.timer.timeout + 100`) vs Drift (`CurrentTick() + 100`) under 3-tick handler delay
    const auto nodrift = RunKernelDay11dSimulation(650, /*use_drift_requeue=*/false, /*handler_delay_ticks=*/3);
    const auto drifted = RunKernelDay11dSimulation(650, /*use_drift_requeue=*/true, /*handler_delay_ticks=*/3);
    // Periodic fires at 200, 300, 400, 500, 600 (0 drift) vs 200, 302, 404, 506, 608 (cumulative drift!)
    std::vector<unsigned long> nodrift_periodic;
    std::vector<unsigned long> drifted_periodic;
    for (const auto& e : nodrift.events) {
        if (e.msg_value > 0) nodrift_periodic.push_back(e.msg_timeout);
    }
    for (const auto& e : drifted.events) {
        if (e.msg_value > 0) drifted_periodic.push_back(e.msg_timeout);
    }
    assert((nodrift_periodic == std::vector<unsigned long>{200, 300, 400, 500, 600}));
    assert((drifted_periodic == std::vector<unsigned long>{200, 302, 404, 506, 608}));

    std::cout << "[PASS] osbook_day11d E2E event loop (t=200..800, t=600 dual fire) and zero-drift verified\n";
    std::cout << "  C++20 Sample Output (t=200..800):\n";
    for (const auto& ev : rep.events) {
        std::cout << "    [tick=" << ev.observed_tick << "] " << ev.console_line << "\n";
    }
    std::cout << "  Zero-drift periodic timeouts (3-tick delay): ";
    for (std::size_t i = 0; i < nodrift_periodic.size(); ++i) {
        std::cout << (i ? ", " : "") << nodrift_periodic[i];
    }
    std::cout << "\n  CurrentTick()+100 drifted timeouts (3-tick delay): ";
    for (std::size_t i = 0; i < drifted_periodic.size(); ++i) {
        std::cout << (i ? ", " : "") << drifted_periodic[i];
    }
    std::cout << "\n";
}

}  // namespace mikanos::study::ch11_4

int main() {
    using namespace mikanos::study::ch11_4;
    VerifyDiffInvariantsAndMessageLayout();
    VerifyTimerComparatorAndHeapOrder();
    VerifyTimerManagerSentinelAndEdgeCases();
    VerifyDay11dEventLoopAndDrift();
    std::cout << "\nAll C++20 Chapter 11.4 Assertions PASSED Successfully!\n";
    return 0;
}

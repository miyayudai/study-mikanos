"""Unit tests for Chapter 13.3: Preemptive Multitasking with Timer (osbook_day13b)."""

from pathlib import Path

import pytest

from common import (
    Day13bDiffCatalog,
    PreemptiveTimerSchedulerSim,
    generate_ch13_07_preemptive_timer_irq_architecture,
    generate_ch13_08_nested_interrupt_stack_and_if_lifecycle,
    generate_ch13_09_day13b_preemptive_timeline_and_framebuffer,
)


def test_day13b_diff_catalog() -> None:
    """Verify exact osbook_day13a -> osbook_day13b commit and file diff totals."""
    assert Day13bDiffCatalog.TAG_FROM == "osbook_day13a"
    assert Day13bDiffCatalog.TAG_TO == "osbook_day13b"
    assert len(Day13bDiffCatalog.COMMITS) == 4
    totals = Day13bDiffCatalog.totals()
    assert totals == {"files": 8, "added": 100, "deleted": 35, "net": 65}
    hashes = {c["hash"] for c in Day13bDiffCatalog.COMMITS}
    assert {"fa927da", "e244e8f", "264c83b", "9475ec7"} == hashes


def test_day13b_constants_and_ieee754_rounding() -> None:
    """Verify kTaskTimerPeriod, kTaskTimerValue, and IEEE 754 truncation check."""
    assert PreemptiveTimerSchedulerSim.TIMER_FREQ == 100
    assert PreemptiveTimerSchedulerSim.TASK_TIMER_PERIOD == 2
    assert PreemptiveTimerSchedulerSim.TASK_TIMER_PERIOD_MS == 20
    assert PreemptiveTimerSchedulerSim.TASK_TIMER_VALUE == -2147483648
    assert PreemptiveTimerSchedulerSim.TASK_B_INIT_RDI == 1
    assert PreemptiveTimerSchedulerSim.TASK_B_INIT_RSI == 43

    rows = PreemptiveTimerSchedulerSim.check_period_rounding([50, 100, 150, 200, 300, 500, 1000])
    by_freq = {r["freq"]: r for r in rows}
    assert by_freq[100]["actual"] == 2
    assert by_freq[100]["mismatch"] is False
    assert by_freq[1000]["actual"] == 20
    assert by_freq[1000]["mismatch"] is False


def test_preemptive_normal_execution_and_same_tick_coalescing() -> None:
    """Verify normal osbook_day13b run, HLT wakeup, and tick-50 timer coalescing."""
    res = PreemptiveTimerSchedulerSim.simulate(total_ticks=120)
    assert res["deadlocked"] is False
    assert res["final_tick"] == 120
    assert res["delivered_timer_irqs"] == 120
    assert res["switch_count"] == 60
    assert res["blocked_timer_irqs"] == 0
    assert res["blocked_xhci_irqs"] == 0
    assert res["cursor_timeouts_enqueued"] == 1
    assert res["task_a_iters"] > 0 and res["task_b_iters"] > 0
    assert res["max_stack_depth_a"] <= 1
    assert res["max_stack_depth_b"] <= 1
    assert res["draw_race_hits"] > 0  # motivates Chapter 13.4
    assert res["hlt_wakeups"] > 0

    # Verify same-tick coalescing directly
    coalesced = PreemptiveTimerSchedulerSim.test_same_tick_coalescing(target_tick=50)
    assert coalesced["task_timer_timeout"] is True
    assert coalesced["enqueued_values"] == [1]
    assert coalesced["rearmed_timeout"] == 52


def test_preemptive_fault_injections() -> None:
    """Verify all 6 fault injection scenarios for osbook_day13b."""
    # FI-1: EOI after SwitchTask() -> LAPIC ISR[0x41] deadlock
    r1 = PreemptiveTimerSchedulerSim.simulate(total_ticks=120, eoi_before_switch=False)
    assert r1["deadlocked"] is True
    assert r1["switch_count"] == 1
    assert r1["blocked_timer_irqs"] > 100
    assert r1["blocked_xhci_irqs"] == 11

    # FI-2: Immediate SwitchTask() inside Tick()
    r2 = PreemptiveTimerSchedulerSim.simulate(total_ticks=120, immediate_switch_in_tick=True)
    assert r2["deadlocked"] is True
    assert r2["cursor_timeouts_enqueued"] == 0

    # FI-3: kTaskTimerValue collision with kTextboxCursorTimer (1) at even tick 50
    #       Cursor timeout vanishes AND duplicate task timers accumulate in min-heap.
    ok = PreemptiveTimerSchedulerSim.simulate(total_ticks=120)
    r3 = PreemptiveTimerSchedulerSim.simulate(total_ticks=120, task_timer_value=1)
    assert r3["cursor_timeouts_enqueued"] == 0
    assert r3["final_timer_heap_size"] == ok["final_timer_heap_size"] + 1
    assert r3["switch_count"] == 60

    # FI-4: InitializeTask() before task_b_ctx initialization -> #GP(0)
    r4 = PreemptiveTimerSchedulerSim.simulate(total_ticks=120, init_task_before_ctx_ready=True)
    assert r4["deadlocked"] is True
    assert "GP(0)" in r4["fault_reason"]

    # FI-5: Missing task-timer re-arm -> single context switch only
    r5 = PreemptiveTimerSchedulerSim.simulate(total_ticks=120, rearm_task_timer=False)
    assert r5["deadlocked"] is False
    assert r5["switch_count"] == 1
    assert r5["task_a_iters"] == 2

    # FI-6: Interrupt gate fails to clear IF -> reentrant IRQ stack storm
    r6 = PreemptiveTimerSchedulerSim.simulate(total_ticks=120, interrupt_gate_clears_if=False)
    assert r6["deadlocked"] is True
    assert r6["max_stack_depth_a"] >= 8


def test_two_stage_if_lifecycle_trace() -> None:
    """Verify RFLAGS.IF transitions across Interrupt Gate, SwitchContext, o64 iret, and IRETQ."""
    steps = PreemptiveTimerSchedulerSim.trace_two_stage_if_lifecycle()
    assert len(steps) >= 8
    assert steps[0]["cpu_if"] == 1  # TaskA running with IF=1
    assert any(s["stage"].startswith("Interrupt Gate") and s["cpu_if"] == 0 for s in steps)
    assert any("TaskA saved" in s["stage"] and s["saved_rflags_if"] == 0 for s in steps)
    assert any("o64 iret -> TaskB" in s["stage"] and s["cpu_if"] == 1 for s in steps)
    assert steps[-1]["stage"].startswith("IRETQ -> TaskA")
    assert steps[-1]["cpu_if"] == 1


def test_coop_vs_preemptive_comparison() -> None:
    """Verify TaskB makes steady progress under event burst in day13b vs freezing in day13a."""
    cmp_res = PreemptiveTimerSchedulerSim.compare_day13a_vs_day13b(total_ticks=120, burst_start=20, burst_end=80)
    assert cmp_res["day13a"]["task_b_burst_iters"] == 0
    assert cmp_res["day13b"]["task_b_burst_iters"] > 0
    assert cmp_res["day13b"]["task_a_burst_iters"] > 0
    assert cmp_res["day13b"]["switch_count"] == 60


def test_ch13_3_figure_generators(tmp_path: Path) -> None:
    """Verify all three Chapter 13.3 300-DPI figures generate non-empty PNGs."""
    f7 = generate_ch13_07_preemptive_timer_irq_architecture(tmp_path / "fig13_07.png")
    f8 = generate_ch13_08_nested_interrupt_stack_and_if_lifecycle(tmp_path / "fig13_08.png")
    f9 = generate_ch13_09_day13b_preemptive_timeline_and_framebuffer(tmp_path / "fig13_09.png")
    for p in (f7, f8, f9):
        assert p.exists()
        assert p.stat().st_size > 20_000

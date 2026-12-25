"""Unit tests for Chapter 13.1: Multitasking and CPU Context."""

from pathlib import Path

import pytest

from common import (
    Day12fSingleLoopBottleneckAnalyzer,
    TaskContextLayoutAnalyzer,
    TaskStateMachineSim,
    TimeSharingSchedulerMath,
    generate_ch13_01_single_loop_vs_multitasking,
    generate_ch13_02_task_context_704b_layout,
    generate_ch13_03_task_lifecycle_and_stack_isolation,
)


def test_day12f_single_loop_hol_blocking() -> None:
    """Verify Head-of-Line blocking math for the osbook_day12f single event loop."""
    res = Day12fSingleLoopBottleneckAnalyzer.analyze_hol_blocking(180.0)
    assert res["missed_ticks"] == 17
    assert res["worst_key_latency_ms"] == pytest.approx(180.0)
    assert res["cursor_jitter_ratio"] == pytest.approx(0.36)
    assert res["exceeds_60hz_frame_budget"] is True
    assert res["exceeds_ui_lag_50ms"] is True

    fast = Day12fSingleLoopBottleneckAnalyzer.analyze_hol_blocking(5.0)
    assert fast["missed_ticks"] == 0
    assert fast["exceeds_60hz_frame_budget"] is False
    assert fast["exceeds_ui_lag_50ms"] is False

    with pytest.raises(ValueError):
        Day12fSingleLoopBottleneckAnalyzer.analyze_hol_blocking(-1.0)


def test_time_sharing_scheduler_math_and_timeline() -> None:
    """Verify CPU efficiency, worst-case latency, and timeline simulation modes."""
    m = TimeSharingSchedulerMath.compute_metrics(20.0, 0.005, num_tasks=3)
    assert m["efficiency"] == pytest.approx(20.0 / 20.005, rel=1e-9)
    assert m["overhead_ratio"] == pytest.approx(0.005 / 20.005, rel=1e-9)
    assert m["efficiency"] + m["overhead_ratio"] == pytest.approx(1.0)
    assert m["max_response_latency_ms"] == pytest.approx(2 * 20.005 + 0.005)
    assert m["efficiency"] > 0.9997

    tiny = TimeSharingSchedulerMath.compute_metrics(0.02, 0.005, num_tasks=3)
    assert tiny["efficiency"] == pytest.approx(0.8)
    assert tiny["max_response_latency_ms"] < m["max_response_latency_ms"]

    sweep = TimeSharingSchedulerMath.sweep_quantum()
    assert len(sweep) >= 10
    assert sweep[0]["efficiency"] < sweep[-1]["efficiency"]

    for mode in ("single_loop", "cooperative", "preemptive"):
        segs = TimeSharingSchedulerMath.simulate_timeline(mode, total_ms=120.0, quantum_ms=19.0, switch_overhead_ms=1.0)
        assert len(segs) >= 2
        assert segs[0]["start"] == pytest.approx(0.0)
        total = sum(s["duration"] for s in segs)
        assert total == pytest.approx(120.0)

    with pytest.raises(ValueError):
        TimeSharingSchedulerMath.compute_metrics(0.0)
    with pytest.raises(ValueError):
        TimeSharingSchedulerMath.simulate_timeline("unknown_mode")


def test_task_context_704b_layout_and_decoders() -> None:
    """Verify exact osbook_day13a TaskContext offsets, alignment, RFLAGS, and MXCSR."""
    assert TaskContextLayoutAnalyzer.TOTAL_SIZE == 704
    assert TaskContextLayoutAnalyzer.TOTAL_SIZE == 0x2C0
    assert TaskContextLayoutAnalyzer.TOTAL_SIZE % 16 == 0
    assert TaskContextLayoutAnalyzer.FXSAVE_OFFSET == 0xC0
    assert TaskContextLayoutAnalyzer.MXCSR_ABS_OFFSET == 0xD8

    fmap = TaskContextLayoutAnalyzer.field_map()
    assert fmap["cr3"]["offset"] == 0x00
    assert fmap["rip"]["offset"] == 0x08
    assert fmap["rflags"]["offset"] == 0x10
    assert fmap["cs"]["offset"] == 0x20
    assert fmap["ss"]["offset"] == 0x28
    assert fmap["rax"]["offset"] == 0x40
    assert fmap["rsp"]["offset"] == 0x70
    assert fmap["r8"]["offset"] == 0x80
    assert fmap["r15"]["offset"] == 0xB8
    assert fmap["fxsave_area"]["offset"] == 0xC0
    assert fmap["fxsave_area"]["size"] == 512

    totals = TaskContextLayoutAnalyzer.category_byte_totals()
    assert sum(totals.values()) == 704
    assert totals["simd"] == 512
    assert totals["caller_saved"] == 72  # 9 * 8 B
    assert totals["callee_saved"] == 48  # 6 * 8 B
    assert totals["stack"] == 8          # rsp

    sub_total = sum(r["size"] for r in TaskContextLayoutAnalyzer.FXSAVE_SUBREGIONS)
    assert sub_total == 512

    mx = TaskContextLayoutAnalyzer.decode_mxcsr(0x1F80)
    assert mx["all_masked"] is True
    assert mx["rounding_mode"] == "NearestEven"
    assert mx["ftz"] is False

    rf = TaskContextLayoutAnalyzer.decode_rflags(0x202)
    assert rf["IF"] is True
    assert rf["RESERVED1"] is True
    assert rf["ZF"] is False


def test_task_context_fault_injections() -> None:
    """Verify baseline exact round-trip and all five context omission faults."""
    ok = TaskContextLayoutAnalyzer.simulate_round_trip_fault("none")
    assert ok["passed"] is True
    assert ok["corrupted_fields"] == []

    expected_faults = {
        "omit_rflags": "rflags",
        "omit_caller_saved": "rax",
        "omit_fxsave": "xmm0",
        "share_stack": "stack_slot",
        "omit_cr3": "cr3",
    }
    for fault_key, expected_field in expected_faults.items():
        res = TaskContextLayoutAnalyzer.simulate_round_trip_fault(fault_key)
        assert res["passed"] is False
        assert expected_field in res["corrupted_fields"]

    with pytest.raises(ValueError):
        TaskContextLayoutAnalyzer.simulate_round_trip_fault("not_a_fault")


def test_task_state_machine_transitions() -> None:
    """Verify 5-state task lifecycle FSM valid and invalid transitions."""
    fsm = TaskStateMachineSim("New")
    assert fsm.transition("Ready") == "Ready"
    assert fsm.transition("Running") == "Running"
    assert fsm.transition("Ready") == "Ready"
    assert fsm.transition("Running") == "Running"
    assert fsm.transition("Waiting") == "Waiting"
    assert fsm.transition("Ready") == "Ready"
    assert fsm.transition("Running") == "Running"
    assert fsm.transition("Terminated") == "Terminated"
    assert fsm.history == ["New", "Ready", "Running", "Ready", "Running", "Waiting", "Ready", "Running", "Terminated"]

    with pytest.raises(ValueError):
        fsm.transition("Ready")
    bad = TaskStateMachineSim("New")
    with pytest.raises(ValueError):
        bad.transition("Running")


def test_generate_ch13_01_to_03_figures(tmp_path: Path) -> None:
    """Verify all three Chapter 13.1 300-DPI figures generate cleanly."""
    p1 = generate_ch13_01_single_loop_vs_multitasking(tmp_path / "fig13_01.png")
    p2 = generate_ch13_02_task_context_704b_layout(tmp_path / "fig13_02.png")
    p3 = generate_ch13_03_task_lifecycle_and_stack_isolation(tmp_path / "fig13_03.png")
    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 80_000

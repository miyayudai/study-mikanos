"""Unit tests for Chapter 14.5: Idle Task with HLT (osbook_day14d, commit 67b7722)."""

from pathlib import Path

import pytest

from common import (
    Day14dDiffCatalog,
    IdleTaskSchedulerSimulator,
    generate_ch14_13_idle_task_sentinel_architecture,
    generate_ch14_14_idle_task_hlt_lifecycle_and_faults,
    generate_ch14_15_day14d_timeline_cpu_and_power,
)


def test_day14d_diff_catalog_and_pitfalls() -> None:
    """Verify exact osbook_day14c -> osbook_day14d diff stats and 6 pitfalls."""
    assert Day14dDiffCatalog.TAG_FROM == "osbook_day14c"
    assert Day14dDiffCatalog.TAG_TO == "osbook_day14d"
    stats = Day14dDiffCatalog.total_diff_stats()
    assert stats == {
        "commit_count": 1,
        "file_count": 3,
        "additions": 14,
        "deletions": 21,
        "net": -7,
        "func_additions": 10,
        "func_deletions": 7,
        "func_net": 3,
    }
    assert [c["hash"] for c in Day14dDiffCatalog.COMMITS] == ["67b7722"]
    pitfalls = Day14dDiffCatalog.audit_pitfalls()
    assert [p["id"] for p in pitfalls] == ["I1", "I2", "I3", "I4", "I5", "I6"]


def test_day14d_constructor_ids_and_boot_vs_sleep_workloads() -> None:
    """Verify Main=1(lv3), Idle=2(lv0), TaskB=3(lv1) and 96% TaskB vs 96% HLT."""
    boot = IdleTaskSchedulerSimulator.simulate_day14d_workload(
        total_slots=500, cursor_period_slots=25, taskb_starts_asleep=False
    )
    assert boot["counts"] == {"Main": 20, "Idle": 0, "TaskB": 480}
    assert boot["taskb_pct"] == pytest.approx(96.0)
    assert boot["idle_hlt_pct"] == pytest.approx(0.0)
    assert boot["hw_active_pct"] == pytest.approx(100.0)
    assert boot["max_latency_ms"] <= 20.0

    asleep = IdleTaskSchedulerSimulator.simulate_day14d_workload(
        total_slots=500, cursor_period_slots=25, taskb_starts_asleep=True
    )
    assert asleep["counts"] == {"Main": 20, "Idle": 480, "TaskB": 0}
    assert asleep["taskb_pct"] == pytest.approx(0.0)
    assert asleep["idle_hlt_pct"] == pytest.approx(96.0)
    assert asleep["hw_active_pct"] == pytest.approx(4.0)
    assert asleep["max_latency_ms"] <= 20.0


def test_day14d_dynamic_toggle_and_tick_metrics() -> None:
    """Verify 's' -> HLT -> 'w' toggle keeps Idle sentinel invariant intact."""
    dyn = IdleTaskSchedulerSimulator.simulate_dynamic_toggle(
        total_slots=60, sleep_slot=20, wake_slot=40
    )
    assert dyn["before_s_taskb"] == 19
    assert dyn["during_s_idle"] == 19
    assert dyn["after_w_taskb"] == 19

    tick = IdleTaskSchedulerSimulator.tick_wakeup_metrics(
        window_sec=10, tick_hz=100, cursor_hz=2
    )
    assert tick["ticked_wakeups"] == 1000
    assert tick["tickless_wakeups"] == 20
    assert tick["wakeup_ratio"] == pytest.approx(50.0)

    evo = IdleTaskSchedulerSimulator.chapter14_evolution_table()
    assert len(evo) == 6
    for row in evo:
        assert row["main_pct"] + row["taskb_pct"] + row["idle_pct"] == pytest.approx(100.0)


def test_day14d_fault_regressions() -> None:
    """Verify idle at lv1 halves TaskB, Sleep(2) breaks sentinel, Wakeup(2,3) steals lv3."""
    wrong_lv = IdleTaskSchedulerSimulator.simulate_day14d_workload(
        total_slots=500, cursor_period_slots=25, taskb_starts_asleep=False, idle_level=1
    )
    assert wrong_lv["counts"] == {"Main": 20, "Idle": 240, "TaskB": 240}
    assert wrong_lv["taskb_pct"] == pytest.approx(48.0)

    # Hard-coded Sleep(2) targets Idle instead of TaskB -> all-empty UB when Main & TaskB sleep
    mgr = IdleTaskSchedulerSimulator()
    main_t = mgr.current_task()
    task_b = mgr.new_task("TaskB")
    mgr.wakeup(task_b)
    assert mgr.idle_id == 2 and task_b.task_id == 3
    assert mgr.sleep(2) == "kSuccess"
    assert not mgr.idle_sentinel_present()
    mgr.sleep(task_b)
    mgr.sleep(main_t)
    assert mgr.all_empty_fault
    assert not mgr.check_invariants()

    # Promoting Idle to level 3 lets Idle steal Main's slot
    mgr2 = IdleTaskSchedulerSimulator()
    assert mgr2.wakeup(2, 3) == "kSuccess"
    assert not mgr2.idle_sentinel_present()
    assert mgr2.switch_task()
    assert mgr2.current_task().task_id == 2


def test_ch14_5_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 14.5 render non-empty PNG files."""
    p13 = generate_ch14_13_idle_task_sentinel_architecture(tmp_path / "fig14_13.png")
    p14 = generate_ch14_14_idle_task_hlt_lifecycle_and_faults(tmp_path / "fig14_14.png")
    p15 = generate_ch14_15_day14d_timeline_cpu_and_power(tmp_path / "fig14_15.png")

    for p in (p13, p14, p15):
        assert p.exists()
        assert p.stat().st_size > 50_000

"""Unit tests for Chapter 14.4: Multi-Level Priority Scheduling (osbook_day14c)."""

from pathlib import Path

import pytest

from common import (
    Day14cDiffCatalog,
    PrioritySchedulerSimulator,
    generate_ch14_10_multilevel_run_queue_architecture,
    generate_ch14_11_change_level_and_bug_fixes,
    generate_ch14_12_priority_timeline_latency_and_starvation,
)


def test_day14c_diff_catalog_and_pitfalls() -> None:
    """Verify exact osbook_day14b -> osbook_day14c commit/file diff stats and 6 pitfalls."""
    assert Day14cDiffCatalog.TAG_FROM == "osbook_day14b"
    assert Day14cDiffCatalog.TAG_TO == "osbook_day14c"
    stats = Day14cDiffCatalog.total_diff_stats()
    assert stats == {
        "commit_count": 5,
        "file_count": 5,
        "additions": 122,
        "deletions": 41,
        "net": 81,
    }
    commit_hashes = [c["hash"] for c in Day14cDiffCatalog.COMMITS]
    assert commit_hashes == ["a6d2e58", "3b5d0c8", "bd8f004", "b859136", "60cbd9a"]

    pitfalls = Day14cDiffCatalog.audit_pitfalls()
    assert len(pitfalls) == 6
    assert [p["id"] for p in pitfalls] == ["P1", "P2", "P3", "P4", "P5", "P6"]


def test_priority_scheduler_workloads_day14c_and_day14d_preview() -> None:
    """Verify day14c default (Idle=lv1 -> TaskB 32%) and day14d preview (Idle=lv0 -> TaskB 96%)."""
    res_14c = PrioritySchedulerSimulator.simulate_priority_workload(
        total_slots=500, cursor_period_slots=25, idle_level=1
    )
    assert res_14c["counts"]["Main"] == 20
    assert res_14c["counts"]["TaskB"] == 160
    assert res_14c["counts"]["Idle1"] == 160
    assert res_14c["counts"]["Idle2"] == 160
    assert res_14c["taskb_pct"] == pytest.approx(32.0)
    assert res_14c["idle_pct"] == pytest.approx(64.0)
    assert res_14c["max_latency_ms"] <= 20.0

    res_14d = PrioritySchedulerSimulator.simulate_priority_workload(
        total_slots=500, cursor_period_slots=25, idle_level=0
    )
    assert res_14d["counts"]["Main"] == 20
    assert res_14d["counts"]["TaskB"] == 480
    assert res_14d["counts"]["Idle1"] == 0
    assert res_14d["counts"]["Idle2"] == 0
    assert res_14d["taskb_pct"] == pytest.approx(96.0)
    assert res_14d["counts"]["TaskB"] == 3 * res_14c["counts"]["TaskB"]


def test_change_level_running_and_invariants() -> None:
    """Verify all ChangeLevelRunning paths, Sleep idempotency, Wakeup(-1), and bounds guard."""
    mgr = PrioritySchedulerSimulator()
    t1 = mgr.current_task()
    t2 = mgr.new_task("T2")
    t3 = mgr.new_task("T3")
    t4 = mgr.new_task("T4")
    assert mgr.wakeup(t2, 2) == "kSuccess"
    assert mgr.wakeup(t3, 1) == "kSuccess"
    assert mgr.wakeup(t4, 1) == "kSuccess"
    assert mgr.check_invariants()

    # Non-existent ID returns kNoSuchTask
    assert mgr.sleep(999) == "kNoSuchTask"
    assert mgr.wakeup(999, 2) == "kNoSuchTask"
    assert mgr.send_message(999, "x") == "kNoSuchTask"

    # Raising other task below current_level_ does not set level_changed_
    mgr.wakeup(t3, 2)
    assert not mgr.level_changed
    assert mgr.snapshot()["queues"][2] == ["T2", "T3"]
    assert mgr.check_invariants()

    # Lowering self (3 -> 1) keeps CurrentTask()==T1 via push_front and triggers scan
    mgr.wakeup(t1, 1)
    assert mgr.current_task() is t1
    assert mgr.current_level == 1
    assert mgr.level_changed
    assert mgr.snapshot()["queues"][1] == ["Main", "T4"]
    assert mgr.check_invariants()

    # Next SwitchTask scans 3->2->1->0 and runs T2 (lv2)
    assert mgr.switch_task()
    assert mgr.current_level == 2
    assert mgr.current_task() is t2
    assert mgr.check_invariants()

    # Raising other task above current_level_ sets level_changed_
    mgr.wakeup(t4, 3)
    assert mgr.level_changed
    assert mgr.switch_task()
    assert mgr.current_task() is t4
    assert mgr.current_level == 3
    assert mgr.check_invariants()

    # Sleep idempotency & Wakeup(-1) preserving level
    assert mgr.sleep(t2) == "kSuccess"
    assert mgr.sleep(t2) == "kSuccess"
    assert not t2.running and t2.level == 2
    assert mgr.wakeup(t2) == "kSuccess"
    assert t2.running and t2.level == 2
    assert mgr.check_invariants()

    # Upper-bound safety guard (Pitfall P4)
    with pytest.raises(IndexError):
        mgr.wakeup(t2, 4)


def test_starvation_and_all_empty_fault() -> None:
    """Verify fixed-priority starvation and empty-queue fault detection."""
    st = PrioritySchedulerSimulator.simulate_starvation_demo(total_slots=60, sleep_at_slot=30)
    assert st["high_slots_before_sleep"] == 30
    assert st["low_slots_before_sleep"] == 0
    assert st["low_slots_after_sleep"] == 30

    mgr = PrioritySchedulerSimulator()
    mgr.sleep(mgr.current_task())
    assert mgr.all_empty_fault
    assert not mgr.check_invariants()


def test_ch14_4_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 14.4 render non-empty PNG files."""
    p10 = generate_ch14_10_multilevel_run_queue_architecture(tmp_path / "fig14_10.png")
    p11 = generate_ch14_11_change_level_and_bug_fixes(tmp_path / "fig14_11.png")
    p12 = generate_ch14_12_priority_timeline_latency_and_starvation(tmp_path / "fig14_12.png")

    for p in (p10, p11, p12):
        assert p.exists()
        assert p.stat().st_size > 50_000

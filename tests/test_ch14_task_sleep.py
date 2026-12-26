"""Unit tests for Chapter 14.1: Task Sleep and Run Queue (osbook_day14a)."""

from pathlib import Path

import pytest

from common import (
    Day14aDiffCatalog,
    TaskSleepSimulator,
    generate_ch14_01_run_queue_and_sleep_wakeup,
    generate_ch14_02_double_pop_bug_vs_fix,
    generate_ch14_03_sleep_timeline_cpu_and_fb,
)


def test_day14a_diff_catalog() -> None:
    """Verify exact osbook_day13d -> osbook_day14a 5-commit, 4-file diff metadata."""
    assert Day14aDiffCatalog.TAG_FROM == "osbook_day13d"
    assert Day14aDiffCatalog.TAG_TO == "osbook_day14a"
    assert len(Day14aDiffCatalog.COMMITS) == 5
    hashes = {c["hash"] for c in Day14aDiffCatalog.COMMITS}
    assert hashes == {"216e3e2", "e790ec9", "4a22c5f", "fae3c5d", "591b74c"}
    assert Day14aDiffCatalog.totals() == {"files": 4, "added": 108, "deleted": 33, "net": 75}
    paths = {f["path"] for f in Day14aDiffCatalog.FILES}
    assert paths == {
        "kernel/error.hpp",
        "kernel/main.cpp",
        "kernel/task.cpp",
        "kernel/task.hpp",
    }


def test_task_sleep_and_wakeup_semantics() -> None:
    """Verify NewTask requires Wakeup, idempotency, kNoSuchTask, and self-sleep."""
    sim = TaskSleepSimulator()
    assert sim.running == [1]

    # New task is NOT scheduled until Wakeup()
    t2 = sim.new_task(name="TaskB", func="TaskB", data=45)
    assert t2["id"] == 2
    assert sim.running == [1]

    # Error handling for unknown task ID
    assert sim.sleep(999) == "kNoSuchTask"
    assert sim.wakeup(999) == "kNoSuchTask"

    # Wakeup & idempotency
    assert sim.wakeup(2) == "kSuccess"
    assert sim.wakeup(2) == "kSuccess"
    assert sim.running == [1, 2]

    t3 = sim.new_task(name="TaskIdle1", func="TaskIdle", data=0xDEADBEEF, is_idle=True)
    sim.wakeup(t3["id"])
    t4 = sim.new_task(name="TaskIdle2", func="TaskIdle", data=0xCAFEBABE, is_idle=True)
    sim.wakeup(t4["id"])
    assert sim.running == [1, 2, 3, 4]

    # Non-front Sleep removes task & repeated Sleep is no-op
    assert sim.sleep(2) == "kSuccess"
    assert sim.sleep(2) == "kSuccess"
    assert sim.running == [1, 3, 4]

    # Wakeup appends to back
    assert sim.wakeup(2) == "kSuccess"
    assert sim.running == [1, 3, 4, 2]

    # Rotate so TaskB is front, then self-sleep via SwitchTask(True)
    sim.switch_task()  # [3, 4, 2, 1]
    sim.switch_task()  # [4, 2, 1, 3]
    sim.switch_task()  # [2, 1, 3, 4]
    assert sim.running[0] == 2
    assert sim.sleep(2) == "kSuccess"
    assert sim.running == [1, 3, 4]

    # Sleeping last remaining task triggers empty queue fault guard
    solo = TaskSleepSimulator()
    assert solo.sleep(1) == "kSuccess"
    assert solo.empty_queue_faults == 1
    assert solo.running == []


def test_double_pop_bug_vs_fix() -> None:
    """Verify commit e790ec9 double-pop bug vs commit 4a22c5f fix for N=1..4."""
    for n in range(1, 5):
        res = TaskSleepSimulator.simulate_double_pop_bug(n)
        b, f = res["buggy"], res["fixed"]
        assert b["context_corrupted"] is True
        assert f["context_corrupted"] is False
        assert f["saved_into"] == 1
        if n == 1:
            assert b["empty_ub"] is True
            assert f["empty_ub"] is True
        elif n == 2:
            assert b["saved_into"] == 2
            assert b["chosen_next"] == 2
            assert f["chosen_next"] == 2
        else:
            assert b["saved_into"] == 2
            assert b["skipped_neighbor"] is True
            assert b["chosen_next"] == 3
            assert f["chosen_next"] == 2


def test_sleep_wakeup_timeline_and_efficiency() -> None:
    """Verify TaskB counter freezes during sleep, resumes on wakeup, and textbox echoes 's'/'w'."""
    tl = TaskSleepSimulator.simulate_sleep_wakeup_timeline(
        num_slots=20, sleep_at_slot=7, wakeup_at_slot=14, taskb_count_per_slot=1200
    )
    records = tl["records"]
    assert len(records) == 20
    assert tl["sleep_error"] == "kSuccess"
    assert tl["wakeup_error"] == "kSuccess"
    assert tl["textbox_text"] == "sw"

    # During sleep slots [7..13], TaskB never executes and counter stays frozen
    sleep_slice = records[7:14]
    assert all(r["task_id"] != 2 for r in sleep_slice)
    counters_during_sleep = {r["taskb_counter"] for r in sleep_slice}
    assert len(counters_during_sleep) == 1
    frozen_val = next(iter(counters_during_sleep))
    assert frozen_val > 0
    assert tl["final_counter"] > frozen_val

    metrics = TaskSleepSimulator.compute_cpu_efficiency_metrics()
    assert metrics["active_4tasks"]["cycle_ms"] == 80
    assert metrics["taskb_sleeping_3tasks"]["cycle_ms"] == 60
    assert metrics["active_4tasks"]["taskb_busy_pct"] == pytest.approx(25.0)
    assert metrics["taskb_sleeping_3tasks"]["taskb_busy_pct"] == pytest.approx(0.0)
    assert metrics["taskb_sleeping_3tasks"]["idle_hlt_pct"] == pytest.approx(200.0 / 3.0)

    pitfalls = TaskSleepSimulator.audit_day14a_pitfalls()
    assert len(pitfalls) == 6
    assert any("ダブルポップ" in p["pitfall"] for p in pitfalls)


def test_ch14_1_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 14.1 render non-empty PNG files."""
    p1 = generate_ch14_01_run_queue_and_sleep_wakeup(tmp_path / "fig14_1.png")
    p2 = generate_ch14_02_double_pop_bug_vs_fix(tmp_path / "fig14_2.png")
    p3 = generate_ch14_03_sleep_timeline_cpu_and_fb(tmp_path / "fig14_3.png")

    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 50_000

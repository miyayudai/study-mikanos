"""Unit tests for Chapter 14.2: Per-Task Event Queue and Automatic Wakeup (osbook_day14b)."""

from pathlib import Path

import pytest

from common import (
    Day14bDiffCatalog,
    PerTaskEventQueueSimulator,
    generate_ch14_04_per_task_event_queue_arch,
    generate_ch14_05_lost_wakeup_and_init_order,
    generate_ch14_06_event_driven_sleep_timeline,
)


def test_day14b_diff_catalog() -> None:
    """Verify exact osbook_day14a -> osbook_day14b 6-commit, 9-file diff metadata."""
    assert Day14bDiffCatalog.TAG_FROM == "osbook_day14a"
    assert Day14bDiffCatalog.TAG_TO == "osbook_day14b"
    assert len(Day14bDiffCatalog.COMMITS) == 6
    hashes = {c["hash"] for c in Day14bDiffCatalog.COMMITS}
    assert hashes == {"fb32b7a", "cc6d2fd", "ffe05c3", "f43c13b", "9a850e6", "69c48c9"}
    assert Day14bDiffCatalog.totals() == {"files": 9, "added": 93, "deleted": 62, "net": 31}
    paths = {f["path"] for f in Day14bDiffCatalog.FILES}
    assert paths == {
        "kernel/interrupt.cpp",
        "kernel/interrupt.hpp",
        "kernel/keyboard.cpp",
        "kernel/keyboard.hpp",
        "kernel/main.cpp",
        "kernel/task.cpp",
        "kernel/task.hpp",
        "kernel/timer.cpp",
        "kernel/timer.hpp",
    }


def test_send_receive_and_wakeup_idempotency() -> None:
    """Verify empty msgs_, kNoSuchTask, FIFO order, and single-entry Wakeup idempotency."""
    sim = PerTaskEventQueueSimulator()
    assert sim.current_task()["id"] == 1
    assert sim.tasks[1]["msgs"] == []
    assert sim.receive_message(1) is None

    sim.new_task(name="TaskB", func="TaskB", data=45)
    sim.wakeup(2)
    sim.new_task(name="TaskIdle1", func="TaskIdle", data=0xDEADBEEF, is_idle=True)
    sim.wakeup(3)
    assert sim.running == [1, 2, 3]

    # Unknown task ID returns kNoSuchTask
    assert sim.send_message(999, {"type": "kInterruptXHCI"}) == "kNoSuchTask"

    # Main sleeps when no message is waiting
    assert sim.sleep(1) == "kSuccess"
    assert sim.running == [2, 3]

    # Burst of 3 messages wakes Main ONCE while preserving FIFO order
    assert sim.send_message(1, {"type": "kInterruptXHCI"}) == "kSuccess"
    assert sim.send_message(1, {"type": "kKeyPush", "ascii": "s"}) == "kSuccess"
    assert sim.send_message(1, {"type": "kTimerTimeout", "timeout": 50, "value": 1}) == "kSuccess"
    assert sim.running.count(1) == 1
    assert sim.running == [2, 3, 1]
    assert len(sim.tasks[1]["msgs"]) == 3

    assert sim.receive_message(1) == {"type": "kInterruptXHCI"}
    assert sim.receive_message(1) == {"type": "kKeyPush", "ascii": "s"}
    assert sim.receive_message(1) == {"type": "kTimerTimeout", "timeout": 50, "value": 1}
    assert sim.receive_message(1) is None

    # Empty running_ raises fault guard on CurrentTask()
    solo = PerTaskEventQueueSimulator()
    solo.sleep(1)
    with pytest.raises(RuntimeError):
        solo.current_task()
    assert solo.empty_queue_faults >= 1


def test_lost_wakeup_vs_cli_protection() -> None:
    """Verify unprotected ReceiveMessage->Sleep loses wakeup while cli-protected path succeeds."""
    buggy = PerTaskEventQueueSimulator.simulate_lost_wakeup(use_cli=False)
    assert buggy["lost_wakeup"] is True
    assert buggy["main_running"] is False
    assert buggy["pending_msgs"] == 1

    safe = PerTaskEventQueueSimulator.simulate_lost_wakeup(use_cli=True)
    assert safe["lost_wakeup"] is False
    assert safe["main_running"] is True
    assert safe["pending_msgs"] == 1


def test_init_order_evolution_and_500ms_comparison() -> None:
    """Verify 4-commit init order evolution, 500ms CPU savings, burst trace, and 6 pitfalls."""
    evo = PerTaskEventQueueSimulator.simulate_init_order_evolution()
    assert [e["commit"] for e in evo] == ["cc6d2fd", "f43c13b", "9a850e6", "69c48c9"]
    assert "Buggy" in evo[0]["status"]
    assert "Final" in evo[3]["status"]

    cmp_data = PerTaskEventQueueSimulator.simulate_500ms_sleep_comparison()
    assert cmp_data["day14a_counts"] == {"Main": 7, "TaskB": 6, "Idle": 12}
    assert cmp_data["day14b_counts"] == {"Main": 0, "TaskB": 9, "Idle": 16}
    assert cmp_data["day14b_woke_at_tick50"] is True
    assert cmp_data["phantom_msgs_day14a"] == 32
    assert cmp_data["phantom_msgs_day14b"] == 0

    trace = cmp_data["burst_trace"]
    assert len(trace) == 11
    assert trace[0]["action"] == "sleep"
    assert trace[0]["main_count"] == 0
    assert trace[2]["qlen_after"] == 1 and trace[2]["main_count"] == 1
    assert trace[4]["qlen_after"] == 2 and trace[4]["main_count"] == 1
    assert trace[10]["qlen_after"] == 0
    assert all(r["main_count"] <= 1 for r in trace)

    pitfalls = PerTaskEventQueueSimulator.audit_day14b_pitfalls()
    assert len(pitfalls) == 6
    assert any("Lost Wakeup" in p["pitfall"] for p in pitfalls)
    assert any("SendMessage(1" in p["pitfall"] for p in pitfalls)


def test_ch14_2_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 14.2 render non-empty PNG files."""
    p4 = generate_ch14_04_per_task_event_queue_arch(tmp_path / "fig14_4.png")
    p5 = generate_ch14_05_lost_wakeup_and_init_order(tmp_path / "fig14_5.png")
    p6 = generate_ch14_06_event_driven_sleep_timeline(tmp_path / "fig14_6.png")

    for p in (p4, p5, p6):
        assert p.exists()
        assert p.stat().st_size > 50_000

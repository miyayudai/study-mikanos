"""Unit tests for Chapter 13.5: Implementing Task and TaskManager (osbook_day13d)."""

from pathlib import Path

import pytest

from common import (
    Day13dDiffCatalog,
    TaskManagerSimulator,
    generate_ch13_13_task_manager_heap_architecture,
    generate_ch13_14_round_robin_4tasks_and_scaling,
    generate_ch13_15_day13d_framebuffer_and_pitfalls,
)


def test_day13d_diff_catalog() -> None:
    """Verify exact osbook_day13c -> osbook_day13d 4-commit, 5-file diff metadata."""
    assert Day13dDiffCatalog.TAG_FROM == "osbook_day13c"
    assert Day13dDiffCatalog.TAG_TO == "osbook_day13d"
    assert len(Day13dDiffCatalog.COMMITS) == 4
    hashes = {c["hash"] for c in Day13dDiffCatalog.COMMITS}
    assert hashes == {"6bf6757", "7347cb1", "e371ed6", "0ce101b"}
    assert Day13dDiffCatalog.totals() == {"files": 5, "added": 110, "deleted": 48, "net": 62}
    paths = {f["path"] for f in Day13dDiffCatalog.FILES}
    assert paths == {
        "kernel/main.cpp",
        "kernel/task.cpp",
        "kernel/task.hpp",
        "kernel/timer.cpp",
        "kernel/timer.hpp",
    }


def test_day13d_tasks_and_alignment() -> None:
    """Verify Task 1 lazy Main capture, TaskB(45), and shared TaskIdle instances."""
    tasks = TaskManagerSimulator.init_day13d_tasks()
    assert len(tasks) == 4
    assert [t["id"] for t in tasks] == [1, 2, 3, 4]
    assert tasks[0]["init_context_called"] is False
    assert tasks[0]["heap_stack_bytes"] == 0
    for t in tasks[1:]:
        assert t["init_context_called"] is True
        assert t["heap_stack_bytes"] == 4096
        assert t["ctx_addr"] % 16 == 0
        assert t["rsp_init"] % 16 == 8
    assert tasks[1]["data"] == 45
    assert tasks[2]["func"] == "TaskIdle" and tasks[3]["func"] == "TaskIdle"
    assert tasks[2]["data"] == 0xDEADBEEF
    assert tasks[3]["data"] == 0xCAFEBABE
    assert tasks[2]["ctx_addr"] != tasks[3]["ctx_addr"]
    assert tasks[2]["rsp_init"] != tasks[3]["rsp_init"]


def test_container_address_stability() -> None:
    """Verify unique_ptr<Task> keeps Task addresses stable across vector reallocations."""
    stab = TaskManagerSimulator.compare_container_address_stability(max_tasks=16)
    assert stab["realloc_count"] == 4
    assert stab["realloc_capacities"] == [2, 4, 8, 16]
    assert stab["unique_ptr_moves"] == 0
    assert stab["value_vec_dangling_steps"] == 15
    assert stab["newtask_setup_reallocs"] == 2


def test_round_robin_and_scaling() -> None:
    """Verify N=1 self-switch, N=4 80ms round-robin with 50% HLT idle, and scaling."""
    solo = TaskManagerSimulator.simulate_round_robin(
        tasks=[TaskManagerSimulator.init_day13d_tasks()[0]], num_switches=3, quantum_ms=20
    )
    assert solo["transitions"] == [(1, 1), (1, 1), (1, 1)]
    assert solo["worst_response_latency_ms"] == 0

    rr4 = TaskManagerSimulator.simulate_round_robin(num_switches=40, quantum_ms=20)
    assert rr4["num_tasks"] == 4
    assert rr4["round_cycle_ms"] == 80
    assert rr4["worst_response_latency_ms"] == 60
    assert rr4["run_ms"] == {1: 200, 2: 200, 3: 200, 4: 200}
    assert rr4["idle_ms"] == 400
    assert rr4["idle_pct"] == pytest.approx(50.0)
    assert rr4["transitions"][:4] == [(1, 2), (2, 3), (3, 4), (4, 1)]

    sweep = TaskManagerSimulator.sweep_task_count()
    assert len(sweep) == 8
    assert sweep[0]["cpu_share_pct"] == pytest.approx(100.0)
    assert sweep[3]["num_tasks"] == 4 and sweep[3]["worst_latency_ms"] == 60
    assert sweep[-1]["num_tasks"] == 16 and sweep[-1]["worst_latency_ms"] == 300


def test_index_update_bug_and_pitfall_audit() -> None:
    """Verify pre- vs post-SwitchContext index update and 5-pitfall audit."""
    cmp_res = TaskManagerSimulator.simulate_pre_vs_post_index_update(num_tasks=4, num_irqs=4)
    assert cmp_res["pre_corrupted"] == 0
    assert cmp_res["post_corrupted"] == 3

    pitfalls = TaskManagerSimulator.audit_day13d_pitfalls()
    assert len(pitfalls) == 5
    titles = {p["pitfall"] for p in pitfalls}
    assert "#include <memory> 欠落" in titles
    assert "4 KiB スタック余裕不足" in titles


def test_ch13_5_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 13.5 render non-empty PNG files."""
    p13 = generate_ch13_13_task_manager_heap_architecture(tmp_path / "fig13_13.png")
    p14 = generate_ch13_14_round_robin_4tasks_and_scaling(tmp_path / "fig13_14.png")
    p15 = generate_ch13_15_day13d_framebuffer_and_pitfalls(tmp_path / "fig13_15.png")

    for p in (p13, p14, p15):
        assert p.exists()
        assert p.stat().st_size > 50_000

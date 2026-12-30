"""Unit tests for Chapter 15.1: Delegating Window Draw to Main Task (osbook_day15a)."""

from pathlib import Path

import pytest

from common import (
    Day15aDiffCatalog,
    LayerMessageSimulator,
    generate_ch15_01_message_layout_and_layer_delegation,
    generate_ch15_02_handshake_sequence_and_race_elimination,
    generate_ch15_03_taskb_if0_leak_and_pitfalls,
)


def test_day15a_diff_catalog_and_pitfalls() -> None:
    """Verify exact osbook_day14d -> osbook_day15a diff stats and 6 pitfalls."""
    assert Day15aDiffCatalog.TAG_FROM == "osbook_day14d"
    assert Day15aDiffCatalog.TAG_TO == "osbook_day15a"
    stats = Day15aDiffCatalog.total_diff_stats()
    assert stats == {
        "commit_count": 2,
        "unique_file_count": 5,
        "raw_additions": 75,
        "raw_deletions": 7,
        "raw_net": 68,
        "func_file_count": 4,
        "func_additions": 75,
        "func_deletions": 1,
        "func_net": 74,
    }
    assert [c["hash"] for c in Day15aDiffCatalog.COMMITS] == ["2ac44ab", "a0615ac"]
    pitfalls = Day15aDiffCatalog.audit_pitfalls()
    assert [p["id"] for p in pitfalls] == ["L1", "L2", "L3", "L4", "L5", "L6"]


def test_day15a_lp64_message_layout() -> None:
    """Verify LP64 Message layout grows from 24B to 32B without expanding union arg."""
    sz = LayerMessageSimulator.message_sizes_lp64()
    assert sz["day14d_sizeof"] == 24
    assert sz["day14d_arg_offset"] == 8
    assert sz["day15a_sizeof"] == 32
    assert sz["day15a_src_task_offset"] == 8
    assert sz["day15a_arg_offset"] == 16
    assert sz["union_sizeof"] == 16
    assert sz["layer_sizeof"] == 16
    assert sz["timer_sizeof"] == 16
    assert sz["keyboard_sizeof"] == 3
    assert sz["alignof"] == 8


def test_day15a_handshake_serializes_draw_and_tracks_if0_leak() -> None:
    """Verify kLayer -> kLayerFinish runs only on Main (ID=1), 2 ctx switches/frame, and L1 leak."""
    sim = LayerMessageSimulator()
    for _ in range(10):
        sim.run_taskb_iteration(send_reply=True)

    assert sim.frames_completed == 10
    assert sim.max_concurrency == 1
    assert sim.back_buffer_corruptions == 0
    assert sim.context_switches == 20
    assert sim.if0_leak_iterations == 9
    assert not sim.taskb_sleeping
    assert len(sim.draw_events) == 10
    assert all(ev["executor"] == 1 for ev in sim.draw_events)


def test_day15a_move_moverelative_and_faults() -> None:
    """Verify Move / MoveRelative trigger 2 draws and fault injections match L5."""
    sim = LayerMessageSimulator()
    res_move = sim.process_layer_message(
        {"op": "Move", "layer_id": 4, "x": 180, "y": 145}, executor_task_id=1
    )
    assert res_move == {"ok": True, "draws": 2, "old_pos": (100, 100), "new_pos": (180, 145)}
    assert sim.layers[4]["pos"] == (180, 145)

    res_rel = sim.process_layer_message(
        {"op": "MoveRelative", "layer_id": 4, "x": -30, "y": 25}, executor_task_id=1
    )
    assert res_rel == {"ok": True, "draws": 2, "old_pos": (180, 145), "new_pos": (150, 170)}
    assert sim.layers[4]["pos"] == (150, 170)

    # L5: invalid layer_id triggers null_layer_deref guard
    res_bad = sim.process_layer_message(
        {"op": "Move", "layer_id": 999, "x": 10, "y": 10}, executor_task_id=1
    )
    assert res_bad == {"ok": False, "error": "null_layer_deref", "draws": 0}

    # L5: missing kLayerFinish reply leaves TaskB permanently asleep
    sim_dl = LayerMessageSimulator()
    sim_dl.run_taskb_iteration(send_reply=False)
    assert sim_dl.taskb_sleeping
    assert sim_dl.frames_completed == 0

    cmp_data = LayerMessageSimulator.compare_strategies(frames=40)
    assert cmp_data["day14d_direct"]["back_buffer_corruptions"] == 40.0
    assert cmp_data["cli_sti_lock"]["back_buffer_corruptions"] == 0.0
    assert cmp_data["cli_sti_lock"]["irq_disabled_us"] == 500.0
    assert cmp_data["day15a_klayer"]["back_buffer_corruptions"] == 0.0
    assert cmp_data["day15a_klayer"]["ctx_switches_per_frame"] == 2.0


def test_ch15_1_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 15.1 render non-empty PNG files."""
    p1 = generate_ch15_01_message_layout_and_layer_delegation(tmp_path / "fig15_1.png")
    p2 = generate_ch15_02_handshake_sequence_and_race_elimination(tmp_path / "fig15_2.png")
    p3 = generate_ch15_03_taskb_if0_leak_and_pitfalls(tmp_path / "fig15_3.png")

    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 50_000

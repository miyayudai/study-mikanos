"""Unit tests for Chapter 13.4: Verifying Concurrent Execution (osbook_day13c)."""

from pathlib import Path

import pytest

from common import (
    ConcurrentExecutionVerifier,
    Day13cDiffCatalog,
    generate_ch13_10_day13c_quantum_1s_vs_20ms,
    generate_ch13_11_shared_backbuffer_tearing_and_cli_sti,
    generate_ch13_12_day13c_resource_audit_and_framebuffer,
)


def test_day13c_diff_catalog() -> None:
    """Verify exact osbook_day13b -> osbook_day13c single-line commit metadata."""
    assert Day13cDiffCatalog.TAG_FROM == "osbook_day13b"
    assert Day13cDiffCatalog.TAG_TO == "osbook_day13c"
    assert Day13cDiffCatalog.REVERTED_BY_COMMIT == "6bf6757"
    assert len(Day13cDiffCatalog.COMMITS) == 1
    assert Day13cDiffCatalog.COMMITS[0]["hash"] == "3744ab7"
    assert Day13cDiffCatalog.totals() == {"files": 1, "added": 1, "deleted": 1, "net": 0}
    entry = Day13cDiffCatalog.FILES[0]
    assert entry["path"] == "kernel/timer.hpp"
    assert entry["old_ticks"] == 2
    assert entry["new_ticks"] == 100
    assert entry["new_ms"] == 1000


def test_window_geometry_and_overlap() -> None:
    """Verify exact osbook_day13c window coordinates and 40px default horizontal gap."""
    geom = ConcurrentExecutionVerifier.inspect_window_geometry(task_b_dx=0)
    assert geom["task_b_main_gap_x"] == 40
    assert geom["task_b_overlaps_main"] is False
    assert geom["overlap_area_px"] == 0

    edge = ConcurrentExecutionVerifier.inspect_window_geometry(task_b_dx=40)
    assert edge["task_b_overlaps_main"] is False

    ov = ConcurrentExecutionVerifier.inspect_window_geometry(task_b_dx=80)
    assert ov["task_b_overlaps_main"] is True
    assert ov["overlap_area_px"] == 40 * 52


def test_quantum_comparison_and_cursor_aliasing() -> None:
    """Verify 20ms vs 1.0s quantum trade-offs and 0.5s cursor blink aliasing."""
    fast = ConcurrentExecutionVerifier.simulate_quantum_comparison(total_ticks=600, quantum_ticks=2)
    slow = ConcurrentExecutionVerifier.simulate_quantum_comparison(total_ticks=600, quantum_ticks=100)

    assert fast["total_switches"] == 300
    assert slow["total_switches"] == 6
    assert fast["cursor_fire_total"] == 12
    assert slow["cursor_fire_total"] == 12
    assert fast["cursor_burst_pairs"] == 0
    assert slow["cursor_burst_pairs"] == 2
    assert fast["max_input_latency_ms"] == 20
    assert slow["max_input_latency_ms"] == 1000
    assert slow["max_tick_jump"] >= 100
    assert fast["max_tick_jump"] < 20

    sweep = ConcurrentExecutionVerifier.quantum_sweep()
    assert len(sweep) == 6
    assert sweep[0]["quantum_ms"] == 20
    assert sweep[-1]["quantum_ms"] == 1000
    assert sweep[-1]["max_latency_ms"] == 1000
    assert sweep[0]["switches_per_sec"] == pytest.approx(50.0)
    assert sweep[-1]["switches_per_sec"] == pytest.approx(1.0)


def test_shared_backbuffer_race_and_protection_modes() -> None:
    """Verify shared mutable back_buffer_ tearing vs cli/sti vs layer message queue."""
    non_ov = ConcurrentExecutionVerifier.simulate_shared_backbuffer_race(
        num_rounds=120, overlapped=False, protect_mode="none"
    )
    ov_none = ConcurrentExecutionVerifier.simulate_shared_backbuffer_race(
        num_rounds=120, overlapped=True, protect_mode="none"
    )
    ov_cli = ConcurrentExecutionVerifier.simulate_shared_backbuffer_race(
        num_rounds=120, overlapped=True, protect_mode="cli_sti_draw"
    )
    ov_msg = ConcurrentExecutionVerifier.simulate_shared_backbuffer_race(
        num_rounds=120, overlapped=True, protect_mode="layer_msg_queue"
    )

    assert non_ov["torn_frames"] == 0
    assert ov_none["torn_frames"] == 40
    assert ov_none["torn_rate_pct"] == pytest.approx(100.0 * 40 / 120)
    assert ov_none["sample_torn_frame"] is not None
    assert ov_none["sample_torn_frame"].shape == (20, 40, 3)

    assert ov_cli["torn_frames"] == 0
    assert ov_cli["max_if_off_us"] == 500
    assert ov_cli["dropped_xhci_irqs"] == 120

    assert ov_msg["torn_frames"] == 0
    assert ov_msg["max_if_off_us"] == 1
    assert ov_msg["dropped_xhci_irqs"] == 0


def test_resource_audit_and_rmw_cli_sti_scenarios() -> None:
    """Verify shared resource matrix, RMW lost updates, and forgotten-sti freeze."""
    audit = ConcurrentExecutionVerifier.get_shared_resource_audit()
    assert len(audit) == 6
    names = {row["resource"] for row in audit}
    assert "LayerManager::back_buffer_" in names
    assert "timer_manager (timers_, tick_)" in names
    assert "main_queue (std::deque)" in names

    rmw = ConcurrentExecutionVerifier.simulate_rmw_lost_updates(pairs=1000)
    assert rmw["expected_total"] == 2000
    assert rmw["unprotected_total"] == 1500
    assert rmw["lost_updates"] == 500
    assert rmw["protected_total"] == 2000

    cli_cases = ConcurrentExecutionVerifier.simulate_cli_sti_scenarios()
    assert len(cli_cases) == 4
    by_id = {c["id"]: c for c in cli_cases}
    assert by_id["forgotten_sti"]["system_frozen"] is True
    assert by_id["short_cli_sti"]["system_frozen"] is False


def test_ch13_4_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 13.4 render non-empty PNG files."""
    p10 = generate_ch13_10_day13c_quantum_1s_vs_20ms(tmp_path / "fig13_10.png")
    p11 = generate_ch13_11_shared_backbuffer_tearing_and_cli_sti(tmp_path / "fig13_11.png")
    p12 = generate_ch13_12_day13c_resource_audit_and_framebuffer(tmp_path / "fig13_12.png")

    for p in (p10, p11, p12):
        assert p.exists()
        assert p.stat().st_size > 50_000

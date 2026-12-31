"""Unit tests for Chapter 16.6: Power Saving / Removing TaskB (osbook_day16f)."""

from pathlib import Path

from common import (
    Day16fDiffCatalog,
    PowerSavingSchedulerSimulator,
    generate_ch16_16_day16f_task_topology_and_id_shift,
    generate_ch16_17_power_saving_timeline_and_metrics,
    generate_ch16_18_day16f_commits_and_pitfalls,
)


def test_day16f_diff_catalog_and_pitfalls() -> None:
    """Verify exact osbook_day16e -> osbook_day16f commits, diff stats, and S1-S6 audit."""
    assert Day16fDiffCatalog.TAG_FROM == "osbook_day16e"
    assert Day16fDiffCatalog.TAG_TO == "osbook_day16f"
    assert Day16fDiffCatalog.UNIQUE_FILES == [
        "kernel/main.cpp",
        "kernel/terminal.cpp",
        "kernel/terminal.hpp",
    ]
    assert Day16fDiffCatalog.total_diff_stats() == {
        "commit_count": 2,
        "unique_file_count": 3,
        "net_additions": 0,
        "net_deletions": 75,
        "net_delta": -75,
        "raw_commit_additions": 0,
        "raw_commit_deletions": 75,
        "main_cpp_before": 300,
        "main_cpp_after": 235,
        "terminal_cpp_before": 249,
        "terminal_cpp_after": 241,
        "terminal_hpp_before": 48,
        "terminal_hpp_after": 46,
    }
    assert [c["hash"] for c in Day16fDiffCatalog.COMMITS] == ["87a4bad", "68e88c0"]
    assert [p["id"] for p in Day16fDiffCatalog.audit_pitfalls()] == [
        "S1",
        "S2",
        "S3",
        "S4",
        "S5",
        "S6",
    ]


def test_task_topology_and_id_shift() -> None:
    """Verify TaskB removal shifts TaskTerminal ID from 4 to 3 and changes boot focus."""
    topo_e = PowerSavingSchedulerSimulator.topology("day16e")
    topo_f = PowerSavingSchedulerSimulator.topology("day16f")

    assert len(topo_e["tasks"]) == 4
    assert topo_e["terminal_id"] == 4
    assert topo_e["initial_active_before_term"] == "TaskB Window"

    assert len(topo_f["tasks"]) == 3
    assert topo_f["terminal_id"] == 3
    assert topo_f["initial_active_before_term"] == "(none)"
    assert topo_f["active_after_term"] == "MikanTerm"


def test_60s_day16e_vs_day16f_metrics() -> None:
    """Verify HLT residency jumps from 0% to 98% (tick-quantized) and pixels drop 33.86x."""
    m_e = PowerSavingSchedulerSimulator.simulate("day16e", 6000)
    m_f = PowerSavingSchedulerSimulator.simulate("day16f", 6000)

    assert m_e["idle_hlt_ticks"] == 0
    assert m_e["hlt_ratio"] == 0.0
    assert m_e["main_window_redraws"] == 6120
    assert m_e["total_pixels_drawn"] == 101_849_400
    assert m_e["if0_leak_hits"] == 120
    assert m_e["spurious_layer_finish_wakeups"] == 120

    assert m_f["idle_hlt_ticks"] == 5880
    assert abs(m_f["hlt_ratio"] - 0.98) < 1e-9
    assert m_f["task_b_active_ticks"] == 0
    assert m_f["main_window_redraws"] == 240  # S3: 2x per 0.5 s blink burst
    assert m_f["spurious_layer_finish_wakeups"] == 120
    assert m_f["if0_leak_hits"] == 120  # S2 still present
    assert m_f["lapic_irqs"] == 6000  # S5: 100 Hz still fires
    assert m_f["total_pixels_drawn"] == 3_007_800

    ratio = m_e["total_pixels_drawn"] / m_f["total_pixels_drawn"]
    assert 33.8 < ratio < 33.9


def test_bonus_inactive_gated_and_dirty_main_window() -> None:
    """Verify hypothetical gated cursor + dirty main_window drops redraws further."""
    m_f = PowerSavingSchedulerSimulator.simulate("day16f", 6000)
    m_b = PowerSavingSchedulerSimulator.simulate("bonus", 6000, active_is_terminal=True)

    assert m_b["if0_leak_hits"] == 0
    assert m_b["spurious_layer_finish_wakeups"] == 0
    assert m_b["main_window_redraws"] == 60
    assert m_b["total_pixels_drawn"] == 511_800
    ratio = m_f["total_pixels_drawn"] / m_b["total_pixels_drawn"]
    assert 5.8 < ratio < 5.9


def test_ch16_6_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 16.6 render non-empty PNG files."""
    p1 = generate_ch16_16_day16f_task_topology_and_id_shift(tmp_path / "fig16_16.png")
    p2 = generate_ch16_17_power_saving_timeline_and_metrics(tmp_path / "fig16_17.png")
    p3 = generate_ch16_18_day16f_commits_and_pitfalls(tmp_path / "fig16_18.png")

    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 50_000

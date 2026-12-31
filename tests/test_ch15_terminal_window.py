"""Unit tests for Chapter 15.3: Creating Terminal Task and Window (osbook_day15c)."""

from pathlib import Path

from common import (
    Day15cDiffCatalog,
    TerminalWindowSimulator,
    generate_ch15_07_terminal_geometry_and_desktop,
    generate_ch15_08_task_terminal_message_flow,
    generate_ch15_09_day15c_if0_leak_and_pitfalls,
)


def test_day15c_diff_catalog_and_pitfalls() -> None:
    """Verify exact osbook_day15b -> osbook_day15c commit history, diff stats, and T1-T6 audit."""
    assert Day15cDiffCatalog.TAG_FROM == "osbook_day15b"
    assert Day15cDiffCatalog.TAG_TO == "osbook_day15c"
    stats = Day15cDiffCatalog.total_diff_stats()
    assert stats == {
        "commit_count": 3,
        "unique_file_count": 9,
        "raw_additions": 158,
        "raw_deletions": 42,
        "raw_net": 116,
    }
    assert [c["hash"] for c in Day15cDiffCatalog.COMMITS] == [
        "a4e7774",
        "9cc6ac4",
        "4724bbc",
    ]
    assert [p["id"] for p in Day15cDiffCatalog.audit_pitfalls()] == [
        "T1",
        "T2",
        "T3",
        "T4",
        "T5",
        "T6",
    ]


def test_terminal_geometry_and_border_clip() -> None:
    """Verify MikanTerm dimensions, cursor bounds, and DrawTextbox 1px clip count."""
    assert TerminalWindowSimulator.MARGIN_X == 8
    assert TerminalWindowSimulator.MARGIN_Y == 28
    assert TerminalWindowSimulator.outer_size() == (496, 276)
    assert TerminalWindowSimulator.inner_size() == (488, 248)
    assert TerminalWindowSimulator.cursor_pos(0, 0) == (4, 5)
    assert TerminalWindowSimulator.cursor_pos(59, 14) == (476, 229)
    cx, cy = TerminalWindowSimulator.cursor_pos(59, 14)
    assert cx + TerminalWindowSimulator.CURSOR_W == 483 <= 488 - 4
    assert cy + TerminalWindowSimulator.CURSOR_H == 244 <= 248 - 4
    assert TerminalWindowSimulator.clipped_border_writes() == 488 + 248


def test_day15c_desktop_layout_no_overlap() -> None:
    """Verify all 4 windows fit inside 800x600 with zero overlap after moving text_window."""
    assert TerminalWindowSimulator.check_desktop_overlaps() == []
    text_win = next(w for w in TerminalWindowSimulator.WINDOWS_DAY15C if w["name"] == "text_window")
    assert (text_win["x"], text_win["y"]) == (500, 100)
    term_win = next(w for w in TerminalWindowSimulator.WINDOWS_DAY15C if w["name"] == "MikanTerm")
    assert (term_win["x"], term_win["y"], term_win["w"], term_win["h"]) == (100, 200, 496, 276)
    assert term_win["active"] is True
    for w in TerminalWindowSimulator.WINDOWS_DAY15C:
        assert w["x"] >= 0 and w["y"] >= 0
        assert w["x"] + w["w"] <= 800 and w["y"] + w["h"] <= 600


def test_day15c_9cc6ac4_vs_4724bbc_and_if0_leak() -> None:
    """Verify 9cc6ac4 direct draw, 4724bbc kLayer delegation, T1 IF=0 leak, and T2 double wakeup."""
    r_9cc = TerminalWindowSimulator.simulate_blinks(10, delegate_draw_4724bbc=False, fix_missing_sti=False)
    assert r_9cc["direct_draw_calls"] == 10
    assert r_9cc["klayer_draw_msgs"] == 0
    assert r_9cc["klayer_finish_replies"] == 0
    assert r_9cc["terminal_wakeups"] == 10
    assert r_9cc["if0_blink_draws"] == 10
    assert r_9cc["if0_loop_leaks"] == 10

    r_472 = TerminalWindowSimulator.simulate_blinks(10, delegate_draw_4724bbc=True, fix_missing_sti=False)
    assert r_472["direct_draw_calls"] == 0
    assert r_472["klayer_draw_msgs"] == 10
    assert r_472["klayer_finish_replies"] == 10
    assert r_472["ignored_finish_msgs"] == 10
    assert r_472["terminal_wakeups"] == 20
    assert r_472["if0_blink_draws"] == 10
    assert r_472["if0_loop_leaks"] == 10
    assert r_472["cursor_visible_final"] is False

    r_fix = TerminalWindowSimulator.simulate_blinks(10, delegate_draw_4724bbc=True, fix_missing_sti=True)
    assert r_fix["if0_blink_draws"] == 0
    assert r_fix["if0_loop_leaks"] == 0
    assert r_fix["klayer_draw_msgs"] == 10
    assert r_fix["ignored_finish_msgs"] == 10


def test_ch15_3_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 15.3 render non-empty PNG files."""
    p1 = generate_ch15_07_terminal_geometry_and_desktop(tmp_path / "fig15_7.png")
    p2 = generate_ch15_08_task_terminal_message_flow(tmp_path / "fig15_8.png")
    p3 = generate_ch15_09_day15c_if0_leak_and_pitfalls(tmp_path / "fig15_9.png")

    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 50_000

"""Unit tests for Chapter 16.3: Implementing the clear Command (osbook_day16c)."""

from pathlib import Path

from common import (
    Day16cDiffCatalog,
    TerminalClearSimulator,
    generate_ch16_07_inner_writer_and_clear_rect,
    generate_ch16_08_cursor_reset_and_clear_flow,
    generate_ch16_09_day16c_commits_and_pitfalls,
)


def test_day16c_diff_catalog_and_pitfalls() -> None:
    """Verify exact osbook_day16b -> osbook_day16c commits, diff stats, and C1-C6 audit."""
    assert Day16cDiffCatalog.TAG_FROM == "osbook_day16b"
    assert Day16cDiffCatalog.TAG_TO == "osbook_day16c"
    assert Day16cDiffCatalog.UNIQUE_FILES == ["kernel/terminal.cpp"]
    assert Day16cDiffCatalog.total_diff_stats() == {
        "commit_count": 2,
        "unique_file_count": 1,
        "net_additions": 6,
        "net_deletions": 8,
        "net_delta": -2,
        "raw_commit_additions": 6,
        "raw_commit_deletions": 8,
    }
    assert [c["hash"] for c in Day16cDiffCatalog.COMMITS] == ["8f31848", "240c745"]
    assert Day16cDiffCatalog.TERMINAL_CPP_LINES == [
        ("day16a", 146, "InputKey / Scroll1"),
        ("day16b", 197, "+ExecuteLine / echo / Print"),
        ("day16c", 195, "+clear / -8 review tags"),
    ]
    assert [p["id"] for p in Day16cDiffCatalog.audit_pitfalls()] == [
        "C1",
        "C2",
        "C3",
        "C4",
        "C5",
        "C6",
    ]


def test_pixel_partition_and_writer_mixup_math() -> None:
    """Verify exact 121,024 px InnerSize partition and C5 Writer() overlap math."""
    part = TerminalClearSimulator.pixel_partition()
    assert part == {
        "inner_total": 121_024,
        "clear_grid": 115_200,
        "black_padding": 4_356,
        "dark_border": 735,
        "unpainted_edge": 733,
        "sync_extra": 5_824,
    }
    assert (
        part["clear_grid"]
        + part["black_padding"]
        + part["dark_border"]
        + part["unpainted_edge"]
        == part["inner_total"]
    )
    assert TerminalClearSimulator.CLEAR_POS_OUTER == (8, 28)

    ov = TerminalClearSimulator.wrong_writer_overlap()
    assert ov["title_destroyed_px"] == 8_160
    assert ov["close_overlap_px"] == 126
    assert ov["text_cleared_px"] == 102_816
    assert ov["bottom_dirty_px"] == 12_384
    assert ov["bottom_strip_px"] + ov["right_strip_px"] == ov["bottom_dirty_px"]
    assert ov["bottom_strip_px"] == 11_520
    assert ov["right_strip_px"] == 864


def test_clear_command_execution_and_strcmp_counts() -> None:
    """Verify clear wipes full screen, resets cursor to (1, 0) after prompt, and tracks strcmp."""
    sim = TerminalClearSimulator()
    for i in range(1, 9):
        sim.type_line(f"echo line_{i}")
    assert sim.scroll_count > 0

    area = sim.type_line("clear")
    assert area == (4, 24, 488, 248)
    assert sim.clear_count == 1
    assert sim.last_strcmp_calls == 2
    assert (sim.cursor_x, sim.cursor_y) == (1, 0)
    assert sim.screen_lines[0] == ">"
    assert all(line == "" for line in sim.screen_lines[1:])
    # Scroll1() ran on Enter right before ExecuteLine(), leaving rows 0..13 non-empty (14 lines)
    assert sim.history_lost_lines == 14

    # Follow-up echo works cleanly
    sim.type_line("echo after")
    assert sim.last_strcmp_calls == 1
    assert sim.screen_lines[1] == "after"
    assert sim.screen_lines[2] == ">"


def test_pitfalls_c1_c2_c4_c5() -> None:
    """Verify C1 implicit cursor_.x, C2 extra args, C4 blink desync, and C5 Writer() bug."""
    # C1: Direct execute_line("clear") leaves cursor_.x untouched
    c1 = TerminalClearSimulator()
    for ch in "abc":
        c1.input_key(ch)
    assert (c1.cursor_x, c1.cursor_y) == (4, 0)
    rec = c1.execute_line("clear")
    assert rec["outcome"] == "clear"
    assert rec["strcmp_calls"] == 2
    assert (c1.cursor_x, c1.cursor_y) == (4, 0)

    # C2: Extra args silently ignored; leading space ignored
    c2 = TerminalClearSimulator()
    c2.type_line("echo hi")
    c2.type_line("clear foo bar")
    assert c2.clear_count == 1
    assert c2.screen_lines[0] == ">"
    c2.type_line("clear ")
    assert c2.clear_count == 2
    c2.type_line("echo keep")
    c2.type_line(" clear")
    assert c2.clear_count == 2
    assert c2.screen_lines[1] == "keep"

    # C4: cursor_visible_ desync persists if flag was false before clear
    c4 = TerminalClearSimulator()
    assert c4.cursor_visible is False and c4.cursor_drawn_white is True
    c4.type_line("clear")
    assert c4.cursor_visible is False and c4.cursor_drawn_white is True
    c4.blink_cursor()
    assert c4.cursor_visible is True and c4.cursor_drawn_white is True
    # When flag is true before clear, phase stays in sync
    c4.type_line("clear")
    assert c4.cursor_visible is True and c4.cursor_drawn_white is True
    c4.blink_cursor()
    assert c4.cursor_visible is False and c4.cursor_drawn_white is False

    # C5: buggy_outer_writer leaves row 13 (bottom half y=244..251) untouched after scroll+clear,
    #     and row 14 untouched when clear executes directly while text is on row 14
    c5 = TerminalClearSimulator(buggy_outer_writer=True)
    for i in range(1, 9):
        c5.type_line(f"echo line_{i}")
    c5.type_line("clear")
    assert c5.screen_lines[13] == ">clear"
    c5.print_str("\n" * 14 + "ROW14_DIRTY")
    c5.execute_line("clear")
    assert c5.screen_lines[14] == "ROW14_DIRTY"


def test_ch16_3_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 16.3 render non-empty PNG files."""
    p1 = generate_ch16_07_inner_writer_and_clear_rect(tmp_path / "fig16_7.png")
    p2 = generate_ch16_08_cursor_reset_and_clear_flow(tmp_path / "fig16_8.png")
    p3 = generate_ch16_09_day16c_commits_and_pitfalls(tmp_path / "fig16_9.png")

    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 50_000

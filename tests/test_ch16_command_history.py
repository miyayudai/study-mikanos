"""Unit tests for Chapter 16.5: Command History with Up/Down Keys (osbook_day16e)."""

from pathlib import Path

from common import (
    Day16eDiffCatalog,
    TerminalHistorySimulator,
    generate_ch16_13_history_deque_and_keycodes,
    generate_ch16_14_history_navigation_and_draw_area,
    generate_ch16_15_day16e_commits_and_pitfalls,
)


def test_day16e_diff_catalog_and_pitfalls() -> None:
    """Verify exact osbook_day16d -> osbook_day16e commits, diff stats, and H1-H6 audit."""
    assert Day16eDiffCatalog.TAG_FROM == "osbook_day16d"
    assert Day16eDiffCatalog.TAG_TO == "osbook_day16e"
    assert Day16eDiffCatalog.UNIQUE_FILES == ["kernel/terminal.cpp", "kernel/terminal.hpp"]
    assert Day16eDiffCatalog.total_diff_stats() == {
        "commit_count": 3,
        "unique_file_count": 2,
        "net_additions": 51,
        "net_deletions": 2,
        "net_delta": 49,
        "raw_commit_additions": 52,
        "raw_commit_deletions": 3,
        "terminal_hpp_before": 42,
        "terminal_hpp_after": 48,
        "terminal_cpp_before": 206,
        "terminal_cpp_after": 249,
    }
    assert [c["hash"] for c in Day16eDiffCatalog.COMMITS] == [
        "cfdeb11",
        "1dfc4f3",
        "ab695ed",
    ]
    assert [p["id"] for p in Day16eDiffCatalog.audit_pitfalls()] == [
        "H1",
        "H2",
        "H3",
        "H4",
        "H5",
        "H6",
    ]


def test_h1_buggy_1dfc4f3_vs_fixed_ab695ed() -> None:
    """Reproduce H1 bug in 1dfc4f3 (0 saved) and verify fix in ab695ed."""
    buggy = TerminalHistorySimulator(buggy_1dfc4f3_order=True)
    buggy.type_line("echo hello")
    buggy.type_line("lspci")
    assert buggy.history_saves == 0
    buggy.input_key(buggy.KEY_UP_ARROW, "")
    assert buggy.cmd_history_index == 0
    assert buggy.current_linebuf == ""
    assert list(buggy.cmd_history) == [""] * 8

    fixed = TerminalHistorySimulator(buggy_1dfc4f3_order=False)
    fixed.type_line("echo first")
    fixed.type_line("echo second")
    fixed.type_line("lspci")
    assert fixed.history_saves == 3
    assert list(fixed.cmd_history)[:4] == ["lspci", "echo second", "echo first", ""]
    assert fixed.cmd_history_index == -1


def test_up_down_clamping_draw_area_and_edit_reenter() -> None:
    """Verify Up(0x52)/Down(0x51) clamping, draw_area=472x16 (7,552 px), and edit-and-reenter."""
    sim = TerminalHistorySimulator()
    sim.type_line("echo first")
    sim.type_line("echo second")
    sim.type_line("lspci")

    # Empty Enter skips saving
    sim.input_key(0, "\n")
    assert list(sim.cmd_history)[:3] == ["lspci", "echo second", "echo first"]

    sim.reset_stats()
    row_y = sim.cursor_y
    area = sim.input_key(sim.KEY_UP_ARROW, "")
    assert area == (16, 28 + 16 * row_y, 472, 16)
    assert area[2] * area[3] == 7552
    assert sim.cmd_history_index == 0
    assert sim.current_linebuf == "lspci"
    assert (sim.cursor_x, sim.cursor_y) == (6, row_y)
    assert sim.screen_lines[row_y] == ">lspci"
    assert sim.draw_cursor_calls == 2
    assert sim.write_string_calls == 1

    # Clamping at oldest index 7 and newest sentinel -1
    for _ in range(12):
        sim.input_key(sim.KEY_UP_ARROW, "")
    assert sim.cmd_history_index == 7
    assert sim.current_linebuf == ""
    assert sim.cursor_x == 1

    for _ in range(12):
        sim.input_key(sim.KEY_DOWN_ARROW, "")
    assert sim.cmd_history_index == -1
    assert sim.current_linebuf == ""
    assert sim.cursor_x == 1
    assert sim.screen_lines[row_y] == ">"

    # Recall "echo second", edit to "echo edited", press Enter -> old entry preserved
    sim.input_key(sim.KEY_UP_ARROW, "")
    sim.input_key(sim.KEY_UP_ARROW, "")
    for _ in range(6):
        sim.input_key(0, "\b")
    sim.type_line("edited")
    assert list(sim.cmd_history)[:3] == ["echo edited", "lspci", "echo second"]


def test_fifo_eviction_duplicates_draft_loss_and_pixel_stats() -> None:
    """Verify capacity-8 FIFO eviction, H3 duplicate push, H6 draft loss, and pixel ratios."""
    sim = TerminalHistorySimulator()
    for i in range(1, 11):
        sim.type_line(f"echo cmd{i}")
    assert len(sim.cmd_history) == 8
    assert sim.cmd_history[0] == "echo cmd10"
    assert sim.cmd_history[7] == "echo cmd3"

    # Recall + Enter duplicates newest entry (H3)
    sim.input_key(sim.KEY_UP_ARROW, "")
    sim.input_key(0, "\n")
    assert sim.cmd_history[0] == "echo cmd10"
    assert sim.cmd_history[1] == "echo cmd10"

    # Draft "ech" lost on Up -> Down (H6)
    for ch in "ech":
        sim.input_key(0, ch)
    assert sim.linebuf_index == 3
    sim.input_key(sim.KEY_UP_ARROW, "")
    sim.input_key(sim.KEY_DOWN_ARROW, "")
    assert sim.current_linebuf == ""
    assert sim.linebuf_index == 0

    # H5 stale byte observation after shorter command
    stale = TerminalHistorySimulator()
    stale.type_line("echo very_long_command")
    stale.type_line("clear")
    assert stale.cmd_history_raw[0][5] == "\0"
    assert stale.cmd_history_raw[0][6] == "e"

    assert TerminalHistorySimulator.draw_area_comparison() == {
        "blink_cursor_px": 105,
        "input_char_px": 256,
        "history_updown_px": 7552,
        "enter_full_inner_px": 121024,
    }


def test_ch16_5_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 16.5 render non-empty PNG files."""
    p1 = generate_ch16_13_history_deque_and_keycodes(tmp_path / "fig16_13.png")
    p2 = generate_ch16_14_history_navigation_and_draw_area(tmp_path / "fig16_14.png")
    p3 = generate_ch16_15_day16e_commits_and_pitfalls(tmp_path / "fig16_15.png")

    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 50_000

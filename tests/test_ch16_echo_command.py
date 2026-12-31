"""Unit tests for Chapter 16.2: Command Line Parsing and echo Command (osbook_day16b)."""

from pathlib import Path

import pytest

from common import (
    Day16bDiffCatalog,
    TerminalEchoSimulator,
    generate_ch16_04_strchr_split_and_execute_line,
    generate_ch16_05_print_wrap_scroll_and_boundaries,
    generate_ch16_06_day16b_commits_and_pitfalls,
)


def test_day16b_diff_catalog_and_pitfalls() -> None:
    """Verify exact osbook_day16a -> osbook_day16b commits, diff stats, and E1-E6 audit."""
    assert Day16bDiffCatalog.TAG_FROM == "osbook_day16a"
    assert Day16bDiffCatalog.TAG_TO == "osbook_day16b"
    stats = Day16bDiffCatalog.total_diff_stats()
    assert stats == {
        "commit_count": 7,
        "unique_file_count": 4,
        "net_additions": 67,
        "net_deletions": 21,
        "net_delta": 46,
        "raw_commit_additions": 72,
        "raw_commit_deletions": 26,
    }
    assert [c["hash"] for c in Day16bDiffCatalog.COMMITS] == [
        "57f770f",
        "6db1abe",
        "c166c93",
        "5994be2",
        "342393c",
        "ade9b4f",
        "1c63f62",
    ]
    assert [p["id"] for p in Day16bDiffCatalog.audit_pitfalls()] == [
        "E1",
        "E2",
        "E3",
        "E4",
        "E5",
        "E6",
    ]


def test_strchr_inplace_split_cases() -> None:
    """Verify exact in-place strchr() command-line splitting across edge cases."""
    assert TerminalEchoSimulator.split_line("echo hello world")["command"] == "echo"
    assert TerminalEchoSimulator.split_line("echo hello world")["first_arg"] == "hello world"
    assert TerminalEchoSimulator.split_line("echo hello world")["split_offset"] == 4

    bare = TerminalEchoSimulator.split_line("echo")
    assert bare["command"] == "echo"
    assert bare["has_arg"] is False
    assert bare["first_arg"] is None
    assert bare["split_offset"] == -1

    assert TerminalEchoSimulator.split_line("echo ")["first_arg"] == ""
    assert TerminalEchoSimulator.split_line("echo  a")["first_arg"] == " a"
    lead = TerminalEchoSimulator.split_line(" echo hi")
    assert lead["command"] == ""
    assert lead["first_arg"] == "echo hi"
    assert lead["split_offset"] == 0


def test_execute_line_branches_and_null_guard() -> None:
    """Verify echo/blank/unknown branches and E1 bare-echo NULL guard (c166c93 -> 1c63f62)."""
    sim = TerminalEchoSimulator(guard_null_echo=True)
    assert sim.screen_lines[0] == ">"
    assert (sim.cursor_x, sim.cursor_y) == (1, 0)

    sim.type_line("echo hello world")
    sim.type_line("echo")
    sim.type_line("echo ")
    sim.type_line("echo  a")
    sim.type_line(" echo hi")
    sim.type_line("")
    sim.type_line("foo bar")

    assert sim.screen_lines[0] == ">echo hello world"
    assert sim.screen_lines[1] == "hello world"
    assert sim.screen_lines[2] == ">echo"
    assert sim.screen_lines[3] == ""
    assert sim.screen_lines[4] == ">echo"
    assert sim.screen_lines[5] == ""
    assert sim.screen_lines[6] == ">echo  a"
    assert sim.screen_lines[7] == " a"
    assert sim.screen_lines[8] == "> echo hi"
    assert sim.screen_lines[9] == ">"
    assert sim.screen_lines[10] == ">foo bar"
    assert sim.screen_lines[11] == "no such command: foo"
    assert sim.screen_lines[12] == ">"
    assert sim.guarded_null_echo_events == 1

    # Simulate pre-1c63f62 (c166c93) bug safely without crashing
    buggy = TerminalEchoSimulator(guard_null_echo=False)
    rec = buggy.execute_line("echo")
    assert rec["outcome"] == "echo_no_arg_null_deref"
    assert buggy.null_deref_events == 1


def test_print_wrap_scroll_and_pitfalls_e2_e4_e5_e6() -> None:
    """Verify E2 blink desync, E4 60-col double newline, E5 BS prompt erase, E6 DrawCursor count."""
    # E2: cursor_visible_ starts false after Print(">") despite white cursor drawn
    e2 = TerminalEchoSimulator()
    assert e2.cursor_drawn_white is True
    assert e2.cursor_visible is False
    e2.blink_cursor()
    assert e2.cursor_visible is True and e2.cursor_drawn_white is True
    e2.blink_cursor()
    assert e2.cursor_visible is False and e2.cursor_drawn_white is False

    # E4: "no such command: " (17) + "x"*43 = 60 chars -> extra blank row
    e4 = TerminalEchoSimulator()
    e4.type_line("x" * 43)
    assert len(e4.screen_lines[1]) == 60
    assert e4.screen_lines[2] == ""
    assert e4.screen_lines[3] == ">"

    # Typing saturation after '>' = 58 chars
    sat = TerminalEchoSimulator()
    for _ in range(65):
        sat.input_key("Z")
    assert sat.cursor_x == 59
    assert len(sat.linebuf) == 58

    # Scroll1() triggered by Print()
    scr = TerminalEchoSimulator()
    for i in range(1, 9):
        scr.type_line(f"echo L{i}")
    assert scr.scroll_count == 2
    assert scr.screen_lines[14] == ">"

    # E5: Backspace erases prompt '>'
    e5 = TerminalEchoSimulator()
    e5.input_key("\b")
    assert e5.cursor_x == 0
    assert e5.screen_lines[0] == ""
    assert e5.linebuf == []

    # E6: DrawCursor call count on unknown command Enter == 10 and area == 488x248
    e6 = TerminalEchoSimulator()
    for ch in "unknown":
        e6.input_key(ch)
    e6.draw_cursor_calls = 0
    area = e6.input_key("\n")
    assert e6.draw_cursor_calls == 10
    assert area == (4, 24, 488, 248)


def test_ch16_2_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 16.2 render non-empty PNG files."""
    p1 = generate_ch16_04_strchr_split_and_execute_line(tmp_path / "fig16_4.png")
    p2 = generate_ch16_05_print_wrap_scroll_and_boundaries(tmp_path / "fig16_5.png")
    p3 = generate_ch16_06_day16b_commits_and_pitfalls(tmp_path / "fig16_6.png")

    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 50_000

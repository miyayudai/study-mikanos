"""Unit tests for Chapter 16.1: Routing Key Events to Active Window (osbook_day16a)."""

from pathlib import Path

import pytest

from common import (
    Day16aDiffCatalog,
    TerminalKeyRoutingSimulator,
    generate_ch16_01_layer_task_map_and_key_routing,
    generate_ch16_02_input_key_scroll_and_draw_area,
    generate_ch16_03_day16a_commits_linebuf_and_pitfalls,
)


def test_day16a_diff_catalog_and_pitfalls() -> None:
    """Verify exact osbook_day15d -> osbook_day16a commits, diff stats, and K1-K6 audit."""
    assert Day16aDiffCatalog.TAG_FROM == "osbook_day15d"
    assert Day16aDiffCatalog.TAG_TO == "osbook_day16a"
    stats = Day16aDiffCatalog.total_diff_stats()
    assert stats == {
        "commit_count": 8,
        "unique_file_count": 8,
        "net_additions": 113,
        "net_deletions": 38,
        "net_delta": 75,
        "raw_commit_additions": 133,
        "raw_commit_deletions": 58,
    }
    assert [c["hash"] for c in Day16aDiffCatalog.COMMITS] == [
        "a2576e3",
        "6e3c92a",
        "a796a15",
        "800d507",
        "c4db544",
        "b79354a",
        "2d6e7fc",
        "f894326",
    ]
    assert [p["id"] for p in Day16aDiffCatalog.audit_pitfalls()] == [
        "K1",
        "K2",
        "K3",
        "K4",
        "K5",
        "K6",
    ]


def test_layer_task_map_routing_branches() -> None:
    """Verify all four Main Task kKeyPush routing branches in osbook_day16a."""
    sim = TerminalKeyRoutingSimulator(text_window_layer_id=3, task_b_window_layer_id=4)
    sim.register_layer_task(layer_id=5, task_id=4)

    assert sim.route_key(3, "a") == ("text_window", 1)
    assert sim.route_key(4, "s") == ("task_b_control", 1)
    assert sim.route_key(5, "e") == ("task_message", 4)
    assert sim.route_key(1, "z") == ("unhandled", 0)
    assert sim.route_key(0, "z") == ("unhandled", 0)


def test_input_key_typing_backspace_and_lf_fix() -> None:
    """Verify CalcCursorPos (y=4), Backspace sync, col-0 no-op, and f894326 no-LF linebuf."""
    sim = TerminalKeyRoutingSimulator()
    assert sim.calc_cursor_pos(0, 0) == (8, 28)
    assert sim.calc_cursor_pos(59, 14) == (480, 252)

    areas = sim.type_text("ecxo\b\bho hello\n")
    assert all(a[2:] == (16, 16) for a in areas[:-1])
    assert areas[-1] == (4, 24, 488, 248)
    assert sim.submitted_lines == ["echo hello"]
    assert (sim.cursor_x, sim.cursor_y) == (0, 1)
    assert sim.linebuf == []

    # Backspace at column 0 is a safe no-op
    sim.input_key("\b")
    assert (sim.cursor_x, sim.cursor_y) == (0, 1)

    # Compare 6e3c92a trailing LF behavior vs f894326 fix
    sim_old = TerminalKeyRoutingSimulator()
    sim_old.type_text("echo\n", keep_lf_6e3c92a=True)
    assert sim_old.submitted_lines == ["echo\n"]


def test_column_saturation_scroll1_and_speedup() -> None:
    """Verify 59-char column limit, Scroll1() row shift at row 14, and DrawArea speedup."""
    sim = TerminalKeyRoutingSimulator()
    sim.type_text("A" * 65 + "\n")
    assert sim.submitted_lines[0] == "A" * 59
    assert sim.cursor_y == 1

    for i in range(1, 15):
        sim.type_text(f"L{i:02d}\n")
    assert sim.scroll_count == 1
    assert sim.cursor_y == 14
    assert sim.screen_lines[0] == "L01"
    assert sim.screen_lines[13] == "L14"
    assert sim.screen_lines[14] == ""

    comp = {r["w"]: r for r in TerminalKeyRoutingSimulator.redraw_comparison()}
    assert comp[496]["pixels"] == 136_896
    assert comp[488]["pixels"] == 121_024
    assert comp[16]["pixels"] == 256
    assert comp[16]["speedup"] == pytest.approx(136_896 / 256, rel=1e-9)
    assert comp[7]["pixels"] == 105
    assert comp[7]["speedup"] == pytest.approx(136_896 / 105, rel=1e-9)


def test_ch16_1_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 16.1 render non-empty PNG files."""
    p1 = generate_ch16_01_layer_task_map_and_key_routing(tmp_path / "fig16_1.png")
    p2 = generate_ch16_02_input_key_scroll_and_draw_area(tmp_path / "fig16_2.png")
    p3 = generate_ch16_03_day16a_commits_linebuf_and_pitfalls(tmp_path / "fig16_3.png")

    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 50_000

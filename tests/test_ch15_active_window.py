"""Unit tests for Chapter 15.2: Active Window & Focus Management (osbook_day15b, incl. Column 15.1)."""

from pathlib import Path

from common import (
    ActiveWindowSimulator,
    Day15bDiffCatalog,
    generate_ch15_04_toplevel_window_and_inner_writer,
    generate_ch15_05_active_layer_zorder_and_routing,
    generate_ch15_06_day15b_bugs_and_column15_1,
)


def test_day15b_diff_catalog_and_pitfalls() -> None:
    """Verify exact osbook_day15a -> osbook_day15b diff stats, Newlib stubs, and F1-F6 audit."""
    assert Day15bDiffCatalog.TAG_FROM == "osbook_day15a"
    assert Day15bDiffCatalog.TAG_TO == "osbook_day15b"
    stats = Day15bDiffCatalog.total_diff_stats()
    assert stats == {
        "commit_count": 12,
        "unique_file_count": 8,
        "raw_additions": 241,
        "raw_deletions": 59,
        "raw_net": 182,
        "func_file_count": 7,
        "func_additions": 213,
        "func_deletions": 47,
        "func_net": 166,
    }
    assert [c["hash"] for c in Day15bDiffCatalog.COMMITS] == [
        "fcfd28b",
        "57c56e1",
        "2edd414",
        "ce0e4e7",
        "2e4ce60",
        "7ac87d5",
        "42b60ec",
        "aa5cc06",
        "b975360",
        "90dfdf0",
        "a9073ae",
        "02e2095",
    ]
    assert [s["name"] for s in Day15bDiffCatalog.NEWLIB_STUBS] == [
        "close",
        "lseek",
        "read",
        "write",
        "fstat",
        "isatty",
    ]
    assert all(s["errno"] == "EBADF" and s["ret"] == -1 for s in Day15bDiffCatalog.NEWLIB_STUBS)
    assert [p["id"] for p in Day15bDiffCatalog.audit_pitfalls()] == ["F1", "F2", "F3", "F4", "F5", "F6"]


def test_toplevel_window_inner_geometry_and_sso() -> None:
    """Verify InnerAreaWriter offset math, max_chars=17, and Column 15.1 SSO thresholds."""
    assert ActiveWindowSimulator.inner_size((160, 52)) == (152, 24)
    assert ActiveWindowSimulator.inner_to_outer((0, 0)) == (4, 24)
    assert ActiveWindowSimulator.inner_to_outer((4, 5)) == (8, 29)  # cursor matches day12f
    assert ActiveWindowSimulator.inner_to_outer((4, 6)) == (8, 30)  # char matches day12e
    assert ActiveWindowSimulator.inner_to_outer((20, 4)) == (24, 28)  # counter matches day14d/15a
    assert ActiveWindowSimulator.max_textbox_chars((160, 52)) == 17

    report = ActiveWindowSimulator.sso_title_report()
    assert [(r["title"], r["length"], r["fits_sso"]) for r in report] == [
        ("Hello Window", 12, True),
        ("Text Box Test", 13, True),
        ("TaskB Window", 12, True),
        ("Very Long Terminal Title", 24, False),
    ]


def test_active_layer_f1_boot_order_bug_reproduction() -> None:
    """Reproduce real osbook_day15b F1 bug: Activate before InitializeMouse hides TaskB window."""
    sim_bug = ActiveWindowSimulator(initialize_mouse_first=False)
    assert sim_bug.mouse_layer_id == 0
    sim_bug.activate(5)  # task_b_window_layer_id
    assert sim_bug.get_height(5) == -1
    assert sim_bug.hidden_events == [(5, -2)]
    assert sim_bug.missing_draw_hits == 1
    assert sim_bug.layers[5]["active"] is True  # title turned navy even though hidden!


def test_active_layer_zorder_promotion_and_key_routing() -> None:
    """Verify Z-order promotion below mouse, same-layer early return, desktop Activate(0), and keys."""
    sim = ActiveWindowSimulator(initialize_mouse_first=True)
    sim.activate(5)  # TaskB active on boot
    assert sim.layer_stack == [1, 2, 3, 4, 5, 6]
    assert sim.get_height(5) == sim.get_height(6) - 1 == 4
    assert sim.hidden_events == []
    assert sim.missing_draw_hits == 0

    # Clicking the already active layer does zero extra redraws
    sim.draw_log.clear()
    sim.activate(5)
    assert sim.draw_log == []

    # Click main_window (320, 120) -> deactivates 5, promotes 3 below mouse (h=4)
    assert sim.click(320, 120) == 3
    assert sim.active_layer_id == 3
    assert not sim.layers[5]["active"] and sim.layers[3]["active"]
    assert sim.layer_stack == [1, 2, 4, 5, 3, 6]
    assert sim.draw_log == [5, 3]
    assert sim.route_key("s") == "Unhandled"

    # Click desktop (700, 700) -> Activate(0), only deactivates 3
    sim.draw_log.clear()
    assert sim.click(700, 700) == 0
    assert sim.active_layer_id == 0
    assert not sim.layers[3]["active"]
    assert sim.draw_log == [3]
    assert sim.route_key("a") == "Unhandled"

    # Click text_window (370, 220) -> routes keys to InputTextWindow
    assert sim.click(370, 220) == 4
    assert sim.layer_stack == [1, 2, 5, 3, 4, 6]
    assert sim.route_key("a") == "InputTextWindow('a')"

    # Activate TaskB -> routes 's'/'w' to Sleep/Wakeup
    assert sim.click(120, 120) == 5
    assert sim.route_key("s") == "Sleep(taskb_id)"
    assert sim.route_key("w") == "Wakeup(taskb_id)"
    assert sim.route_key("x") == "TaskB(ignored)"


def test_ch15_2_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 15.2 render non-empty PNG files."""
    p1 = generate_ch15_04_toplevel_window_and_inner_writer(tmp_path / "fig15_4.png")
    p2 = generate_ch15_05_active_layer_zorder_and_routing(tmp_path / "fig15_5.png")
    p3 = generate_ch15_06_day15b_bugs_and_column15_1(tmp_path / "fig15_6.png")

    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 50_000

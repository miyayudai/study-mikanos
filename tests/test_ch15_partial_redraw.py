"""Unit tests for Chapter 15.4: Partial Area Redraw in LayerMessage (osbook_day15d)."""

from pathlib import Path

import pytest

from common import (
    Day15dDiffCatalog,
    PartialRedrawSimulator,
    generate_ch15_10_message_40b_and_draw_area_clip,
    generate_ch15_11_partial_redraw_speedup_and_coords,
    generate_ch15_12_day15d_commits_bug_and_pitfalls,
)


def test_day15d_diff_catalog_and_pitfalls() -> None:
    """Verify exact osbook_day15c -> osbook_day15d commits, diff stats, and D1-D6 audit."""
    assert Day15dDiffCatalog.TAG_FROM == "osbook_day15c"
    assert Day15dDiffCatalog.TAG_TO == "osbook_day15d"
    stats = Day15dDiffCatalog.total_diff_stats()
    assert stats == {
        "commit_count": 4,
        "unique_file_count": 5,
        "net_additions": 50,
        "net_deletions": 9,
        "net_delta": 41,
        "raw_commit_additions": 57,
        "raw_commit_deletions": 16,
    }
    assert [c["hash"] for c in Day15dDiffCatalog.COMMITS] == [
        "b588db9",
        "c13501c",
        "cff2059",
        "e48f900",
    ]
    assert [p["id"] for p in Day15dDiffCatalog.audit_pitfalls()] == [
        "D1",
        "D2",
        "D3",
        "D4",
        "D5",
        "D6",
    ]


def test_message_layout_evolution_and_deque_chunks() -> None:
    """Verify LP64 sizeof(Message) growth 24B->32B->40B and libstdc++ deque chunk count."""
    layouts = {row["tag"]: row for row in PartialRedrawSimulator.MESSAGE_LAYOUTS}
    assert layouts["day14d"]["total_bytes"] == 24
    assert layouts["day14d"]["deque_chunk_elems"] == 21
    assert layouts["day15a–15c"]["total_bytes"] == 32
    assert layouts["day15a–15c"]["deque_chunk_elems"] == 16
    assert layouts["day15d"]["total_bytes"] == 40
    assert layouts["day15d"]["arg_bytes"] == 24
    assert layouts["day15d"]["deque_chunk_elems"] == 12


def test_draw_area_clipping_and_sentinel_semantics() -> None:
    """Verify full-window sentinel, partial clip, boundary clip, outside clip, and D3 || bug."""
    win_pos = (100, 200)
    win_size = (496, 276)

    # Full-window sentinel {-1, -1}
    assert PartialRedrawSimulator.simulate_draw_area(win_pos, win_size, (0, 0, -1, -1)) == (100, 200, 496, 276)
    # Normal cursor rect inside window
    assert PartialRedrawSimulator.simulate_draw_area(win_pos, win_size, (8, 29, 7, 15)) == (108, 229, 7, 15)
    # Right-edge overflow gets clipped to window right boundary (x=596)
    assert PartialRedrawSimulator.simulate_draw_area(win_pos, win_size, (490, 50, 20, 10)) == (590, 250, 6, 10)
    # Completely outside window -> {{0,0},{0,0}}
    assert PartialRedrawSimulator.simulate_draw_area(win_pos, win_size, (900, 900, 7, 15)) == (0, 0, 0, 0)
    # D3 half-sentinel trap: (size.x >= 0 || size.y >= 0) yields negative height
    half = PartialRedrawSimulator.simulate_draw_area(win_pos, win_size, (10, 10, 20, -1))
    assert half[3] == -1


def test_blink_cursor_off_by_one_bug_and_speedup() -> None:
    """Verify b588db9 y=4 ghost pixels (7 px) vs e48f900 y=5 fix (0 px) and 1,303.77x speedup."""
    assert PartialRedrawSimulator.cursor_window_area(0, 0, buggy_b588db9=True) == (8, 28, 7, 15)
    assert PartialRedrawSimulator.cursor_window_area(0, 0, buggy_b588db9=False) == (8, 29, 7, 15)
    assert PartialRedrawSimulator.simulate_ghost_pixels(0, 0, buggy_b588db9=True) == 7
    assert PartialRedrawSimulator.simulate_ghost_pixels(0, 0, buggy_b588db9=False) == 0

    summary = PartialRedrawSimulator.speedup_summary()
    assert summary["full_pixels"] == 136_896.0
    assert summary["cursor_pixels"] == 105.0
    assert summary["ratio"] == pytest.approx(136_896 / 105, rel=1e-9)
    assert summary["reduction_pct"] == pytest.approx(99.92329943899018, rel=1e-6)


def test_ch15_4_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 15.4 render non-empty PNG files."""
    p1 = generate_ch15_10_message_40b_and_draw_area_clip(tmp_path / "fig15_10.png")
    p2 = generate_ch15_11_partial_redraw_speedup_and_coords(tmp_path / "fig15_11.png")
    p3 = generate_ch15_12_day15d_commits_bug_and_pitfalls(tmp_path / "fig15_12.png")

    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 50_000

"""Unit tests for Chapter 17.5: ls Command (osbook_day17b)."""

from pathlib import Path
import warnings

import pytest

from common import (
    Day17bLsCatalog,
    LsCommandSimulator,
    generate_ch17_13_day17b_diff_and_fat_pipeline,
    generate_ch17_14_ls_cluster_scan_and_mikan_term,
    generate_ch17_15_ls_pitfalls_and_single_cluster_limit,
)


def test_day17b_catalog_commits_and_pitfalls() -> None:
    """Verify exact vendor/mikanos osbook_day17a..osbook_day17b commit stats and L1-L6."""
    commits = Day17bLsCatalog.COMMITS
    assert [c["sha"] for c in commits] == ["c48f58f", "befe970", "58face1"]
    assert sum(int(c["add"]) for c in commits) == 187
    assert sum(int(c["del"]) for c in commits) == 42

    files = Day17bLsCatalog.DIFF_FILES
    assert len(files) == 7
    assert sum(int(f["add"]) for f in files) == 179
    assert sum(int(f["del"]) for f in files) == 34

    assert [p["id"] for p in Day17bLsCatalog.audit_pitfalls()] == [
        "L1", "L2", "L3", "L4", "L5", "L6"
    ]


def test_cluster_address_math_and_underflow() -> None:
    """Verify GetClusterAddr formula against Ch 17.2 MikanOS FAT32 geometry and L1."""
    c2 = LsCommandSimulator.cluster_sector_and_offset(2)
    assert c2 == {"first_data_sector": 3208, "sector_num": 3208, "byte_offset": 0x191000}
    c3 = LsCommandSimulator.cluster_sector_and_offset(3)
    assert c3["sector_num"] == 3210
    assert c3["byte_offset"] == 0x191400
    c5 = LsCommandSimulator.cluster_sector_and_offset(5)
    assert c5["sector_num"] == 3214
    assert c5["byte_offset"] == 0x191C00
    c100 = LsCommandSimulator.cluster_sector_and_offset(100)
    assert c100["sector_num"] == 3404
    assert c100["byte_offset"] == 0x1A9800

    with pytest.raises(ValueError):
        LsCommandSimulator.cluster_sector_and_offset(1)

    assert LsCommandSimulator.buggy_unsigned_underflow(0) == (1 << 64) - 2
    assert LsCommandSimulator.buggy_unsigned_underflow(1) == (1 << 64) - 1


def test_read_name_and_ls_command_filters() -> None:
    """Verify ReadName 8.3 trimming, exact day17b ls output, L2, and L4."""
    assert LsCommandSimulator.read_name(b"KERNEL  ELF") == ("KERNEL", "ELF")
    assert LsCommandSimulator.read_name(b"MAKEFILE   ") == ("MAKEFILE", "")
    assert LsCommandSimulator.read_name(b"MIKAN OS   ") == ("MIKAN OS", "")
    with pytest.raises(ValueError):
        LsCommandSimulator.read_name(b"SHORT")

    entries = LsCommandSimulator.build_demo_root_entries()
    assert len(entries) == 32

    res = LsCommandSimulator.simulate_ls(entries)
    assert res["entries_per_cluster"] == 32
    assert res["hit_end_marker"] is True
    assert res["scanned"] == 12
    assert res["skipped_deleted"] == 1
    assert res["skipped_lfn"] == 2
    assert res["lines"] == [
        "MIKAN OS",
        "HELLOW~1.TXT",
        "KERNEL.ELF",
        "EFI",
        "APPS",
        "MAKEFILE",
        "README.TXT",
        "RPN",
    ]

    # L2: filter kVolumeID and mark kDirectory with '/'
    clean = LsCommandSimulator.simulate_ls(entries, filter_volume_id=True, mark_dirs=True)
    assert clean["skipped_volume_id"] == 1
    assert "MIKAN OS" not in clean["lines"]
    assert "EFI/" in clean["lines"]
    assert "APPS/" in clean["lines"]

    # L4: signed char 0xE5 promotion bug leaks deleted entry
    buggy = LsCommandSimulator.simulate_ls(entries, buggy_signed_e5=True)
    assert buggy["skipped_deleted"] == 0
    assert len(buggy["lines"]) == len(res["lines"]) + 1


def test_single_cluster_cap_and_mikan_term_scrolls() -> None:
    """Verify L3 single-cluster truncation (32 vs 36 entries) and MikanTerm scroll count."""
    c2 = [
        {"raw": f"FILE{i:02d}  TXT".encode("ascii"), "attr": 0x20, "cluster": 100 + i, "size": 64, "kind": "file"}
        for i in range(32)
    ]
    c3 = [
        {"raw": f"OVER{i:02d}  TXT".encode("ascii"), "attr": 0x20, "cluster": 200 + i, "size": 64, "kind": "file"}
        for i in range(4)
    ]

    single = LsCommandSimulator.simulate_ls(c2, follow_chain=False, chain_entries=[c3])
    assert single["hit_end_marker"] is False
    assert single["scanned"] == 32
    assert len(single["lines"]) == 32
    assert single["lines"][-1] == "FILE31.TXT"

    chained = LsCommandSimulator.simulate_ls(c2, follow_chain=True, chain_entries=[c3])
    assert len(chained["lines"]) == 36
    assert chained["lines"][-1] == "OVER03.TXT"

    t8 = LsCommandSimulator.simulate_mikan_term_screen(single["lines"][:8])
    assert t8["scrolls_during_output"] == 0
    assert t8["draw_cursor_calls"] == 16
    assert t8["visible_lines"][0] == ">ls"
    assert t8["visible_lines"][-1] == ">"

    t14 = LsCommandSimulator.simulate_mikan_term_screen(single["lines"][:14])
    assert t14["scrolls_during_output"] == 0
    assert t14["total_scrolls_with_prompt"] == 1

    t32 = LsCommandSimulator.simulate_mikan_term_screen(single["lines"])
    assert t32["scrolls_during_output"] == 18
    assert t32["total_scrolls_with_prompt"] == 19


def test_ch17_5_figures_generated_without_warnings(tmp_path: Path) -> None:
    """Generate all three 17.5 300-DPI figures with zero matplotlib UserWarnings."""
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        p13 = generate_ch17_13_day17b_diff_and_fat_pipeline(
            tmp_path / "fig17_13_day17b_diff_and_fat_pipeline.png"
        )
        p14 = generate_ch17_14_ls_cluster_scan_and_mikan_term(
            tmp_path / "fig17_14_ls_cluster_scan_and_mikan_term.png"
        )
        p15 = generate_ch17_15_ls_pitfalls_and_single_cluster_limit(
            tmp_path / "fig17_15_ls_pitfalls_and_single_cluster_limit.png"
        )
    for p in (p13, p14, p15):
        assert p.exists()
        assert p.stat().st_size > 100_000

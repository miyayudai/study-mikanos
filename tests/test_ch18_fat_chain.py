"""Unit tests for Chapter 18.1: FAT Cluster Chains & cat Command (osbook_day18a)."""

from pathlib import Path
import warnings

import pytest

from common import (
    Day18aFatChainCatalog,
    FatChainSimulator,
    generate_ch18_01_day18a_diff_and_fat32_entry_bits,
    generate_ch18_02_cluster_chain_and_find_file,
    generate_ch18_03_cat_pitfalls_and_name_is_equal,
)


def test_day18a_catalog_commits_and_pitfalls() -> None:
    """Verify exact vendor/mikanos osbook_day17b..osbook_day18a stats and C1-C6."""
    commits = Day18aFatChainCatalog.COMMITS
    assert [c["sha"] for c in commits] == ["1e60d0b", "6c0262f", "6cdcc1b"]
    assert sum(int(c["add"]) for c in commits) == 133
    assert sum(int(c["del"]) for c in commits) == 25

    files = Day18aFatChainCatalog.DIFF_FILES
    assert len(files) == 5
    assert sum(int(f["add"]) for f in files) == 131
    assert sum(int(f["del"]) for f in files) == 23

    assert [p["id"] for p in Day18aFatChainCatalog.audit_pitfalls()] == [
        "C1", "C2", "C3", "C4", "C5", "C6"
    ]


def test_fat32_entry_classification_and_28bit_mask() -> None:
    """Verify FAT32 28-bit masking, EOC detection, and C1 false EOC reproduction."""
    assert FatChainSimulator.classify_entry(0x0000_0000) == "free"
    assert FatChainSimulator.classify_entry(0x0000_0001) == "reserved"
    assert FatChainSimulator.classify_entry(0x0000_0005) == "next"
    assert FatChainSimulator.classify_entry(0x1000_000B, mask_upper_4bits=True) == "next"
    assert FatChainSimulator.classify_entry(0x1000_000B, mask_upper_4bits=False) == "eoc"
    assert FatChainSimulator.classify_entry(0x0FFF_FFF7) == "bad"
    assert FatChainSimulator.classify_entry(0x0FFF_FFF8) == "eoc"
    assert FatChainSimulator.classify_entry(0x2FFF_FFFF, mask_upper_4bits=True) == "eoc"

    vol = FatChainSimulator.build_demo_volume()
    fat_table = vol["fat_table"]
    assert isinstance(fat_table, list)

    # C1: raw 0x1000000B triggers false EOC without 28-bit mask
    assert FatChainSimulator.next_cluster(fat_table, 10, mask_upper_4bits=False) == 0x0FFF_FFFF
    assert FatChainSimulator.next_cluster(fat_table, 10, mask_upper_4bits=True) == 11

    bug_chain = FatChainSimulator.trace_chain(fat_table, 10, mask_upper_4bits=False)
    assert bug_chain["chain"] == [10]
    assert bug_chain["terminated_by"] == "false_eoc"

    ok_chain = FatChainSimulator.trace_chain(fat_table, 10, mask_upper_4bits=True)
    assert ok_chain["chain"] == [10, 11]
    assert ok_chain["terminated_by"] == "eoc_masked"

    loop_chain = FatChainSimulator.trace_chain(fat_table, 13, mask_upper_4bits=True)
    assert loop_chain["cycle_detected"] is True
    assert loop_chain["chain"] == [13, 14]


def test_find_file_multicluster_and_cat_simulation() -> None:
    """Verify multi-cluster FindFile (#2->#3) and fragmented cat (#5->#8->#6)."""
    vol = FatChainSimulator.build_demo_volume()
    dir_clusters = vol["dir_clusters"]
    fat_table = vol["fat_table"]
    assert isinstance(dir_clusters, dict) and isinstance(fat_table, list)

    found = FatChainSimulator.simulate_find_file(dir_clusters, fat_table, "readme.txt", safe_mode=True)
    assert found["entry"] is not None
    assert found["clusters_visited"] == 2
    assert found["slots_scanned"] == 33

    cat_ok = FatChainSimulator.simulate_cat(vol, "readme.txt", safe_mode=True)
    assert cat_ok["chain"] == [5, 8, 6]
    assert cat_ok["bytes_read"] == 2075
    assert cat_ok["draw_cursor_calls"] == 2
    assert cat_ok["unbatched_cursor_calls"] == 4150
    assert str(cat_ok["output"]).endswith("END-OF-MULTI-CLUSTER-FILE!\n")

    cat_masked_bug = FatChainSimulator.simulate_cat(vol, "masked.txt", safe_mode=False)
    cat_masked_ok = FatChainSimulator.simulate_cat(vol, "masked.txt", safe_mode=True)
    assert cat_masked_bug["bytes_read"] == 1024
    assert cat_masked_ok["bytes_read"] == 1030
    assert str(cat_masked_ok["output"]).endswith("FAT32!")

    cat_empty = FatChainSimulator.simulate_cat(vol, "empty.txt", safe_mode=True)
    assert cat_empty["chain"] == []
    assert cat_empty["bytes_read"] == 0

    cat_miss = FatChainSimulator.simulate_cat(vol, "nope.txt", safe_mode=True)
    assert cat_miss["output"] == "no such file: nope.txt\n"
    assert cat_miss["error"] == "not_found"

    cat_null = FatChainSimulator.simulate_cat(vol, None, safe_mode=True)
    assert cat_null["error"] == "null_ptr"


def test_name_is_equal_edge_cases() -> None:
    """Verify case-insensitive 8.3 match and C4 multi-dot / >8-char edge cases."""
    assert FatChainSimulator.name_is_equal_day18a(b"README  TXT", "readme.txt")
    assert FatChainSimulator.name_is_equal_day18a(b"MAKEFILE   ", "makefile")
    assert not FatChainSimulator.name_is_equal_day18a(b"README  TXT", "readme.tx")

    # C4: multi-dot resets i83=7 twice
    assert FatChainSimulator.name_to_83_trace("A.B.C")["name83"] == b"A       C  "
    assert FatChainSimulator.name_to_83_trace("A.B.C")["dot_resets"] == 2

    # C4: >8-char base edge cases (10 chars drops "90"; 11 chars overwrites ext & ignores ".TXT")
    ov10 = FatChainSimulator.name_to_83_trace("1234567890.TXT")
    assert ov10["name83"] == b"12345678TXT"
    assert ov10["overflow_ext"] is True
    ov11 = FatChainSimulator.name_to_83_trace("12345678901.TXT")
    assert ov11["name83"] == b"12345678901"
    assert ov11["overflow_ext"] is True

    with pytest.raises(ValueError):
        FatChainSimulator.name_is_equal_day18a(b"SHORT", "a.txt")


def test_ch18_1_figures_generated_without_warnings(tmp_path: Path) -> None:
    """Generate all three 18.1 300-DPI figures with zero matplotlib UserWarnings."""
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        p1 = generate_ch18_01_day18a_diff_and_fat32_entry_bits(
            tmp_path / "fig18_1_day18a_diff_and_fat32_entry_bits.png"
        )
        p2 = generate_ch18_02_cluster_chain_and_find_file(
            tmp_path / "fig18_2_cluster_chain_and_find_file.png"
        )
        p3 = generate_ch18_03_cat_pitfalls_and_name_is_equal(
            tmp_path / "fig18_3_cat_pitfalls_and_name_is_equal.png"
        )
    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 100_000

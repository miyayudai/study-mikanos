"""Unit tests for Chapter 17.1: Introduction to File Systems and FAT."""

from pathlib import Path

import pytest

from common import (
    FatBasicsSimulator,
    FatIntroCatalog,
    generate_ch17_01_storage_abstraction_and_fat_layout,
    generate_ch17_02_sector_cluster_slack_math,
    generate_ch17_03_fat_table_chain_and_variants_comparison,
)


def test_fat_intro_catalog_and_pitfalls() -> None:
    """Verify FAT specification table, chapter 17 roadmap, and F1-F6 pitfalls."""
    variants = {v["name"]: v for v in FatIntroCatalog.FAT_VARIANTS}
    assert set(variants.keys()) == {"FAT12", "FAT16", "FAT32"}
    assert variants["FAT12"]["entry_bits"] == 12
    assert variants["FAT16"]["entry_bits"] == 16
    assert variants["FAT32"]["entry_bits"] == 28
    assert variants["FAT32"]["storage_bits"] == 32
    assert variants["FAT32"]["root_dir_location"] == "Data Region (Cluster Chain)"

    assert len(FatIntroCatalog.CHAPTER17_ROADMAP) == 5
    assert [p["id"] for p in FatIntroCatalog.audit_pitfalls()] == [
        "F1",
        "F2",
        "F3",
        "F4",
        "F5",
        "F6",
    ]


def test_fat_classification_and_table_size_math() -> None:
    """Verify fatgen103 CountOfClusters thresholds and FAT table byte sizes."""
    assert FatBasicsSimulator.classify_fat_type(0) == "FAT12"
    assert FatBasicsSimulator.classify_fat_type(4084) == "FAT12"
    assert FatBasicsSimulator.classify_fat_type(4085) == "FAT16"
    assert FatBasicsSimulator.classify_fat_type(65524) == "FAT16"
    assert FatBasicsSimulator.classify_fat_type(65525) == "FAT32"
    assert FatBasicsSimulator.classify_fat_type(100_000) == "FAT32"

    assert FatBasicsSimulator.fat_table_bytes("FAT12", 4096) == 6_144
    assert FatBasicsSimulator.fat_table_bytes("FAT16", 65536) == 131_072
    assert FatBasicsSimulator.fat_table_bytes("FAT32", 65536) == 262_144


def test_sector_cluster_slack_and_geometry_math() -> None:
    """Verify slack space, storage efficiency, and cluster->sector/offset conversions."""
    assert FatBasicsSimulator.required_clusters(0, 4096) == 0
    assert FatBasicsSimulator.required_clusters(1, 4096) == 1
    assert FatBasicsSimulator.required_clusters(4096, 4096) == 1
    assert FatBasicsSimulator.required_clusters(4097, 4096) == 2

    assert FatBasicsSimulator.slack_bytes(0, 4096) == 0
    assert FatBasicsSimulator.slack_bytes(100, 4096) == 3_996
    assert FatBasicsSimulator.slack_bytes(4096, 4096) == 0
    assert FatBasicsSimulator.slack_bytes(5000, 4096) == 3_192

    summary = FatBasicsSimulator.small_file_experiment(1000, 100, 32_768)
    assert summary["logical_bytes"] == 100_000
    assert summary["allocated_bytes"] == 32_768_000
    assert summary["slack_bytes"] == 32_668_000
    assert summary["efficiency_pct"] == pytest.approx(100_000 / 32_768_000 * 100.0, rel=1e-9)

    sim = FatBasicsSimulator(
        bytes_per_sector=512,
        sectors_per_cluster=8,
        reserved_sector_count=32,
        num_fats=2,
        fat_size_32=520,
        total_sectors_32=525_392,
    )
    assert sim.first_data_sector() == 1072
    assert sim.count_of_clusters() == 65_540
    assert sim.volume_fat_type() == "FAT32"
    assert sim.cluster_to_sector(2) == 1072
    assert sim.cluster_to_sector(5) == 1096
    assert sim.cluster_to_byte_offset(5) == 1096 * 512

    with pytest.raises(ValueError):
        sim.cluster_to_sector(1)


def test_fat32_chain_masking_and_cycle_detection() -> None:
    """Verify FAT32 28-bit mask, EOC range (>= 0x0FFFFFF8), bad cluster, and cycle safety."""
    sample_fat = [
        0x0FFFFFF8,  # 0: media
        0x0FFFFFFF,  # 1: reserved
        0x0FFFFFF8,  # 2: root dir (valid EOC != 0x0FFFFFFF)
        0xF0000005,  # 3 -> 5 (upper 4 reserved bits set)
        0x00000000,  # 4: free
        0x30000008,  # 5 -> 8 (upper 4 reserved bits set)
        0x0FFFFFF7,  # 6: bad
        0x00000009,  # 7 -> 9 (cycle)
        0xAFFFFFFE,  # 8 -> EOC (masked 0x0FFFFFFE)
        0x00000007,  # 9 -> 7 (cycle)
    ]
    r_root = FatBasicsSimulator.trace_fat32_chain(sample_fat, 2)
    assert r_root["clusters"] == [2]
    assert r_root["status"] == "eoc"

    r_file = FatBasicsSimulator.trace_fat32_chain(sample_fat, 3)
    assert r_file["clusters"] == [3, 5, 8]
    assert r_file["status"] == "eoc"

    r_bad = FatBasicsSimulator.trace_fat32_chain(sample_fat, 6)
    assert r_bad["status"] == "bad"

    r_cycle = FatBasicsSimulator.trace_fat32_chain(sample_fat, 7)
    assert r_cycle["clusters"] == [7, 9]
    assert r_cycle["status"] == "cycle"

    r_free = FatBasicsSimulator.trace_fat32_chain(sample_fat, 4)
    assert r_free["status"] == "unexpected_free"


def test_ch17_1_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 17.1 render non-empty PNG files."""
    p1 = generate_ch17_01_storage_abstraction_and_fat_layout(tmp_path / "fig17_1.png")
    p2 = generate_ch17_02_sector_cluster_slack_math(tmp_path / "fig17_2.png")
    p3 = generate_ch17_03_fat_table_chain_and_variants_comparison(tmp_path / "fig17_3.png")

    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 50_000

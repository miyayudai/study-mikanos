"""Unit tests for Chapter 17.2: FAT BIOS Parameter Block (BPB)."""

from pathlib import Path
import struct

import pytest

from common import (
    FatBpbCatalog,
    FatBpbParser,
    generate_ch17_04_bpb_memory_map_and_packed_diff,
    generate_ch17_05_mikanos_boot_sector_hex_anatomy,
    generate_ch17_06_fat32_region_offsets_and_cluster_calc,
)


def test_bpb_catalog_fields_and_pitfalls() -> None:
    """Verify exact 27-field 90-byte BPB layout and B1-B6 pitfalls."""
    assert len(FatBpbCatalog.FIELDS) == 27
    cursor = 0
    for f in FatBpbCatalog.FIELDS:
        assert f["offset"] == cursor
        cursor += int(f["size"])
    assert cursor == 90
    assert struct.calcsize(FatBpbParser.BPB_STRUCT_FMT) == 90

    assert [p["id"] for p in FatBpbCatalog.audit_pitfalls()] == [
        "B1",
        "B2",
        "B3",
        "B4",
        "B5",
        "B6",
    ]


def test_unpacked_padding_drift_matches_gcc() -> None:
    """Verify B1 natural-alignment drift matches GCC x86-64 sizeof=96 / alignof=4."""
    u = FatBpbCatalog.compute_unpacked_layout()
    assert u["packed_size"] == 90
    assert u["unpacked_size"] == 96
    assert u["max_align"] == 4
    assert u["tail_padding"] == 1
    by_name = {r["name"]: r for r in u["rows"]}
    assert by_name["bytes_per_sector"]["packed_offset"] == 11
    assert by_name["bytes_per_sector"]["unpacked_offset"] == 12
    assert by_name["fat_size_32"]["packed_offset"] == 36
    assert by_name["fat_size_32"]["unpacked_offset"] == 40
    assert by_name["volume_id"]["packed_offset"] == 67
    assert by_name["volume_id"]["unpacked_offset"] == 72
    assert by_name["fs_type"]["packed_offset"] == 82
    assert by_name["fs_type"]["unpacked_offset"] == 87


def test_mikanos_demo_boot_sector_decode_and_region_map() -> None:
    """Verify authentic 200 MiB mkfs.fat -n 'MIKAN OS' -s 2 -f 2 -R 32 -F 32 BPB."""
    sec = FatBpbParser.build_mikanos_demo_boot_sector()
    assert len(sec) == 512
    bpb = FatBpbParser.parse_sector(sec)
    assert bpb["oem_name"] == b"mkfs.fat"
    assert bpb["bytes_per_sector"] == 512
    assert bpb["sectors_per_cluster"] == 2
    assert bpb["reserved_sector_count"] == 32
    assert bpb["num_fats"] == 2
    assert bpb["root_entry_count"] == 0
    assert bpb["total_sectors_16"] == 0
    assert bpb["fat_size_16"] == 0
    assert bpb["total_sectors_32"] == 409_600
    assert bpb["fat_size_32"] == 1_588
    assert bpb["root_cluster"] == 2
    assert bpb["fs_info"] == 1
    assert bpb["backup_boot_sector"] == 6
    assert bpb["boot_signature"] == 0x29
    assert bpb["volume_label"] == b"MIKAN OS   "
    assert bpb["fs_type"] == b"FAT32   "
    assert bpb["boot_sector_signature"] == 0xAA55

    assert FatBpbParser.validate_fat32(sec)["ok"] is True

    reg = FatBpbParser.compute_region_map(sec)
    assert reg["bytes_per_cluster"] == 1024
    assert reg["fat1_start_sector"] == 32
    assert reg["fat1_byte_offset"] == 0x4000
    assert reg["fat2_start_sector"] == 1620
    assert reg["fat2_byte_offset"] == 0xCA800
    assert reg["root_dir_sectors"] == 0
    assert reg["first_data_sector"] == 3208
    assert reg["first_data_byte_offset"] == 0x191000
    assert reg["data_sectors"] == 406_392
    assert reg["count_of_clusters"] == 203_196
    assert reg["fat_type"] == "FAT32"
    # Verify ceil((203196 + 2) * 4 / 512) == 1588
    assert ((reg["count_of_clusters"] + 2) * 4 + 511) // 512 == reg["fat_size_sectors"]

    assert FatBpbParser.cluster_to_sector(reg, 2) == 3208
    assert FatBpbParser.cluster_to_byte_offset(reg, 2) == 0x191000
    assert FatBpbParser.cluster_to_sector(reg, 5) == 3214
    assert FatBpbParser.fat_entry_location(reg, 2, 0)["byte_offset"] == 0x4008
    assert FatBpbParser.fat_entry_location(reg, 2, 1)["byte_offset"] == 0xCA808

    with pytest.raises(ValueError):
        FatBpbParser.cluster_to_sector(reg, 1)


def test_bpb_validation_fault_injections_and_fat16_layout() -> None:
    """Verify B2/B3/B5/B6 validation errors and FAT16 fixed Root Dir formula."""
    sec = bytearray(FatBpbParser.build_mikanos_demo_boot_sector())

    # -s 8 on 200 MiB yields FAT16 (50,799 < 65,525)
    s8 = bytearray(sec)
    s8[0x0D] = 8
    assert FatBpbParser.validate_fat32(bytes(s8))["ok"] is False
    assert FatBpbParser.compute_region_map(bytes(s8))["fat_type"] == "FAT16"
    assert FatBpbParser.compute_region_map(bytes(s8))["count_of_clusters"] == 50_799

    # Swapped 0x55 0xAA trailer
    bad_sig = bytearray(sec)
    bad_sig[0x1FE], bad_sig[0x1FF] = 0xAA, 0x55
    assert FatBpbParser.validate_fat32(bytes(bad_sig))["ok"] is False

    # Invalid bytes_per_sector (768)
    bad_bps = bytearray(sec)
    struct.pack_into("<H", bad_bps, 0x0B, 768)
    assert FatBpbParser.validate_fat32(bytes(bad_bps))["ok"] is False

    # Non-power-of-two sectors_per_cluster
    bad_spc = bytearray(sec)
    bad_spc[0x0D] = 3
    assert FatBpbParser.validate_fat32(bytes(bad_spc))["ok"] is False

    # root_cluster < 2
    bad_root = bytearray(sec)
    struct.pack_into("<I", bad_root, 0x2C, 1)
    assert FatBpbParser.validate_fat32(bytes(bad_root))["ok"] is False

    # FAT16 fixed Root Dir layout
    fat16 = bytearray(512)
    struct.pack_into("<H", fat16, 0x0B, 512)
    fat16[0x0D] = 4
    struct.pack_into("<H", fat16, 0x0E, 1)
    fat16[0x10] = 2
    struct.pack_into("<H", fat16, 0x11, 512)
    struct.pack_into("<H", fat16, 0x13, 32768)
    struct.pack_into("<H", fat16, 0x16, 32)
    r16 = FatBpbParser.compute_region_map(bytes(fat16))
    assert r16["root_dir_start_sector"] == 65
    assert r16["root_dir_sectors"] == 32
    assert r16["first_data_sector"] == 97
    assert r16["fat_type"] == "FAT16"


def test_ch17_2_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 17.2 render non-empty PNG files."""
    p4 = generate_ch17_04_bpb_memory_map_and_packed_diff(tmp_path / "fig17_4.png")
    p5 = generate_ch17_05_mikanos_boot_sector_hex_anatomy(tmp_path / "fig17_5.png")
    p6 = generate_ch17_06_fat32_region_offsets_and_cluster_calc(tmp_path / "fig17_6.png")

    for p in (p4, p5, p6):
        assert p.exists()
        assert p.stat().st_size > 50_000

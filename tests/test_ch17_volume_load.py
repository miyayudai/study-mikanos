"""Unit tests for Chapter 17.4: Loading FAT Volume into Memory (osbook_day17a + Column 17.1)."""

from pathlib import Path
import warnings

import pytest

from common import (
    Day17aVolumeCatalog,
    VolumeLoaderSimulator,
    generate_ch17_10_day17a_protocol_chain_and_dual_load,
    generate_ch17_11_column17_1_16mib_cap_and_fat32_coverage,
    generate_ch17_12_abi_rcx_efiloaderdata_and_hexdump_pitfalls,
)


def test_day17a_catalog_commits_and_pitfalls() -> None:
    """Verify exact vendor/mikanos osbook_day16f..osbook_day17a commit metadata and V1-V6."""
    commits = Day17aVolumeCatalog.COMMITS
    assert [c["sha"] for c in commits] == ["85f34e7", "5b6c38c"]
    assert sum(int(c["add"]) for c in commits) == 147
    assert sum(int(c["del"]) for c in commits) == 22

    files = Day17aVolumeCatalog.DIFF_FILES
    assert [f["path"] for f in files] == [
        "MikanLoaderPkg/Loader.inf",
        "MikanLoaderPkg/Main.c",
        "kernel/main.cpp",
    ]
    assert sum(int(f["add"]) for f in files) == 147
    assert sum(int(f["del"]) for f in files) == 22

    assert [p["id"] for p in Day17aVolumeCatalog.audit_pitfalls()] == [
        "V1", "V2", "V3", "V4", "V5", "V6"
    ]
    assert Day17aVolumeCatalog.CAP_BYTES == 16 * 1024 * 1024


def test_dual_path_volume_loader_and_media_math() -> None:
    """Verify Path A (\\fat_disk), Path B (BlockIo 16 MiB cap), overflow, and FileInfo buffer."""
    # Path A: \fat_disk (no 16 MiB cap)
    res_a = VolumeLoaderSimulator.simulate_load(
        has_fat_disk=True, fat_disk_size=20 * 1024 * 1024, block_size=512, last_block=409599
    )
    assert res_a["status"] == "EFI_SUCCESS"
    assert res_a["path"] == "fat_disk"
    assert res_a["loaded_bytes"] == 20 * 1024 * 1024
    assert res_a["truncated"] is False

    # Path B: 200 MiB disk capped to 16 MiB
    res_b = VolumeLoaderSimulator.simulate_load(
        has_fat_disk=False, fat_disk_size=0, block_size=512, last_block=409599
    )
    assert res_b["status"] == "EFI_SUCCESS"
    assert res_b["path"] == "block_io"
    assert res_b["raw_bytes"] == 200 * 1024 * 1024
    assert res_b["loaded_bytes"] == 16 * 1024 * 1024
    assert res_b["truncated"] is True

    # Small 4 MiB media fits completely
    res_s = VolumeLoaderSimulator.simulate_load(
        has_fat_disk=False, fat_disk_size=0, block_size=512, last_block=8191
    )
    assert res_s["loaded_bytes"] == 4 * 1024 * 1024
    assert res_s["truncated"] is False

    # Error branches
    assert VolumeLoaderSimulator.simulate_load(
        has_fat_disk=False, fat_disk_size=0, block_size=0, last_block=100
    )["status"] == "EFI_BAD_BUFFER_SIZE"
    assert VolumeLoaderSimulator.simulate_load(
        has_fat_disk=False, fat_disk_size=0, block_size=512, last_block=409599,
        available_pool_bytes=1024,
    )["status"] == "EFI_OUT_OF_RESOURCES"

    # LastBlock 0-origin + 32-bit wrap
    assert VolumeLoaderSimulator.compute_media_bytes_safe(512, 8_388_608) == 4_294_967_808
    assert VolumeLoaderSimulator.compute_media_bytes_buggy32(512, 8_388_608) == 512

    # EFI_FILE_INFO buffer check (12 extra CHAR16s + 1 built-in = 13 slots)
    assert VolumeLoaderSimulator.check_file_info_buffer("kernel.elf") is True
    assert VolumeLoaderSimulator.check_file_info_buffer("fat_disk") is True
    assert VolumeLoaderSimulator.check_file_info_buffer("123456789012") is True
    assert VolumeLoaderSimulator.check_file_info_buffer("very_long_img") is False


def test_column17_1_16mib_coverage_and_fat32_min() -> None:
    """Verify Column 17.1 exact coverage numbers for Ch 17.2 200 MiB FAT32 volume."""
    cov = VolumeLoaderSimulator.compute_fat32_coverage(
        total_sectors=409_600,
        reserved_sectors=32,
        num_fats=2,
        fat_size_32=1_588,
        sectors_per_cluster=2,
        bytes_per_sector=512,
        cap_bytes=16 * 1024 * 1024,
    )
    assert cov["first_data_sector"] == 3_208
    assert cov["total_clusters"] == 203_196
    assert cov["cap_sectors"] == 32_768
    assert cov["loaded_data_sectors"] == 29_560
    assert cov["loaded_clusters"] == 14_780
    assert pytest.approx(cov["coverage_pct"], rel=1e-3) == 7.2738

    # Minimum FAT32 data area (65,525 clusters @ 512 B/sec) > 16 MiB!
    assert VolumeLoaderSimulator.fat32_min_data_bytes(512, 1) == 65_525 * 512
    assert VolumeLoaderSimulator.fat32_min_data_bytes(512, 1) > 16 * 1024 * 1024

    scenarios = VolumeLoaderSimulator.column17_1_scenarios()
    assert len(scenarios) == 5
    assert scenarios[0]["coverage_pct"] == 100.0
    assert scenarios[1]["coverage_pct"] == 100.0
    assert scenarios[2]["coverage_pct"] < 10.0


def test_abi_efiloaderdata_and_hexdump() -> None:
    """Verify System V 4th-arg RCX, EfiLoaderData protection, and 5b6c38c hex dump."""
    abi = Day17aVolumeCatalog.SYSV_ARGS_4
    assert [a["reg"] for a in abi] == ["RDI", "RSI", "RDX", "RCX"]
    assert abi[3]["name"] == "volume_image"

    assert VolumeLoaderSimulator.is_memory_available("kEfiLoaderData") is False
    assert VolumeLoaderSimulator.is_memory_available("kEfiBootServicesCode") is True
    assert VolumeLoaderSimulator.is_memory_available("kEfiBootServicesData") is True
    assert VolumeLoaderSimulator.is_memory_available("kEfiConventionalMemory") is True

    prefix = VolumeLoaderSimulator.build_demo_boot_sector_prefix()
    assert len(prefix) == 256
    assert prefix[0:3] == b"\xEB\x58\x90"
    assert prefix[3:11] == b"mkfs.fat"
    assert prefix[0x47:0x52] == b"MIKAN OS   "
    assert prefix[0x52:0x5A] == b"FAT32   "

    lines = VolumeLoaderSimulator.format_day17a_hexdump(prefix)
    assert len(lines) == 16
    assert lines[0] == "0000: eb 58 90 6d 6b 66 73 2e  66 61 74 00 02 02 20 00"
    assert lines[4] == "0040: 80 00 29 b3 ed 23 23 4d  49 4b 41 4e 20 4f 53 20"


def test_ch17_4_figures_generated_without_warnings(tmp_path: Path) -> None:
    """Generate all three 17.4 300-DPI figures with zero matplotlib UserWarnings."""
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        p10 = generate_ch17_10_day17a_protocol_chain_and_dual_load(
            tmp_path / "fig17_10_day17a_protocol_chain_and_dual_load.png"
        )
        p11 = generate_ch17_11_column17_1_16mib_cap_and_fat32_coverage(
            tmp_path / "fig17_11_column17_1_16mib_cap_and_fat32_coverage.png"
        )
        p12 = generate_ch17_12_abi_rcx_efiloaderdata_and_hexdump_pitfalls(
            tmp_path / "fig17_12_abi_rcx_efiloaderdata_and_hexdump_pitfalls.png"
        )
    for p in (p10, p11, p12):
        assert p.exists()
        assert p.stat().st_size > 100_000

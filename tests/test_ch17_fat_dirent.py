"""Unit tests for Chapter 17.3: FAT Directory Entry Structure."""

from pathlib import Path
import struct

import pytest

from common import (
    FatDirEntryCatalog,
    FatDirEntryParser,
    generate_ch17_07_directory_entry_32b_and_attr_bits,
    generate_ch17_08_sfn_readname_lfn_and_datetime_bits,
    generate_ch17_09_root_dir_cluster2_walk_and_pitfalls,
)


def test_dirent_catalog_fields_and_pitfalls() -> None:
    """Verify exact 12-field 32-byte DirectoryEntry layout and D1-D6 pitfalls."""
    assert len(FatDirEntryCatalog.FIELDS) == 12
    cursor = 0
    for f in FatDirEntryCatalog.FIELDS:
        assert f["offset"] == cursor
        cursor += int(f["size"])
    assert cursor == 32
    assert struct.calcsize(FatDirEntryParser.DIRENT_STRUCT_FMT) == 32

    assert [b["mask"] for b in FatDirEntryCatalog.ATTR_BITS] == [
        0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80
    ]
    assert [p["id"] for p in FatDirEntryCatalog.audit_pitfalls()] == [
        "D1", "D2", "D3", "D4", "D5", "D6"
    ]


def test_unpacked_contrast_with_bpb() -> None:
    """DirectoryEntry has zero internal padding, but alignof jumps 1 -> 4."""
    info = FatDirEntryCatalog.compute_unpacked_layout()
    assert info["packed_size"] == 32
    assert info["unpacked_size"] == 32
    assert info["padding_bytes"] == 0
    assert info["packed_align"] == 1
    assert info["unpacked_align"] == 4


def test_read_name_special_bytes_and_dos_datetime() -> None:
    """Verify ReadName(), 0x05/0xE5/0x00, split FirstCluster(), and DOS Date/Time."""
    raw = FatDirEntryParser.make_raw_sfn(b"KERNEL  ELF", 0x20, 5, 294_912)
    e = FatDirEntryParser.parse_entry(raw)
    assert e["first_cluster"] == 5
    assert e["file_size"] == 294_912
    assert FatDirEntryParser.read_name(raw) == ("KERNEL", "ELF")
    assert FatDirEntryParser.format_name("KERNEL", "ELF") == "KERNEL.ELF"

    # Directory without extension
    efi = FatDirEntryParser.make_raw_sfn(b"EFI        ", 0x10, 3, 0)
    assert FatDirEntryParser.read_name(efi) == ("EFI", "")
    assert FatDirEntryParser.format_name("EFI", "") == "EFI"

    # 0x05 lead-byte decoding (D5)
    jis = bytearray(FatDirEntryParser.make_raw_sfn(b"\x05ABC    TXT", 0x20, 9, 10))
    b_raw, e_raw = FatDirEntryParser.read_name(bytes(jis), decode_0x05=False)
    b_dec, e_dec = FatDirEntryParser.read_name(bytes(jis), decode_0x05=True)
    assert b_raw.encode("latin-1")[0] == 0x05
    assert b_dec.encode("latin-1")[0] == 0xE5
    assert e_raw == "TXT" and e_dec == "TXT"

    # Split 32-bit cluster reconstruction (high bit set / > 65535)
    high = FatDirEntryParser.make_raw_sfn(b"BIG     BIN", 0x20, 0x80012345, 4096)
    pe = FatDirEntryParser.parse_entry(high)
    assert pe["first_cluster_high"] == 0x8001
    assert pe["first_cluster_low"] == 0x2345
    assert pe["first_cluster"] == 0x80012345
    assert pe["first_cluster_28bit"] == 0x00012345

    # DOS Date/Time roundtrip with create_time_tenth
    cdate = FatDirEntryParser.encode_dos_date(2026, 12, 31)
    ctime = FatDirEntryParser.encode_dos_time(14, 25, 44)
    dec = FatDirEntryParser.decode_dos_datetime(cdate, ctime, 150)
    assert dec == (2026, 12, 31, 14, 25, 45, 500)

    with pytest.raises(ValueError):
        FatDirEntryParser.make_raw_sfn(b"SHORT", 0x20, 2, 0)


def test_lfn_checksum_and_root_dir_ls_simulation() -> None:
    """Verify VFAT LFN rolling checksum, reverse reconstruction, and day17b ls."""
    sfn = b"HELLOW~1TXT"
    chk = FatDirEntryParser.lfn_checksum(sfn)
    assert 0 <= chk <= 255

    lfn2 = FatDirEntryParser.make_raw_lfn(0x42, "g.txt", chk)
    lfn1 = FatDirEntryParser.make_raw_lfn(0x01, "HelloWorldLon", chk)
    assert lfn2[0x0B] == 0x0F
    assert lfn2[0x1A:0x1C] == b"\x00\x00"
    assert FatDirEntryParser.decode_lfn_text(lfn1) + FatDirEntryParser.decode_lfn_text(lfn2) == "HelloWorldLong.txt"

    entries = FatDirEntryParser.build_mikanos_demo_root_dir()
    sim = FatDirEntryParser.simulate_ls(entries)
    assert sim["stopped_index"] == 8
    assert sim["skipped_deleted"] == 1
    assert sim["skipped_lfn"] == 2
    assert sim["skipped_volume"] == 1
    assert sim["printed_day17b"] == [
        "MIKAN OS",
        "EFI",
        "KERNEL.ELF",
        "HELLOW~1.TXT",
        "README.TXT",
    ]
    assert sim["printed_skip_vol"] == [
        "EFI",
        "KERNEL.ELF",
        "HELLOW~1.TXT",
        "README.TXT",
    ]

    # Verify attr & kLongName bug trap (D3)
    k_ro = 0x01
    k_lfn = 0x0F
    assert (k_ro & k_lfn) != 0  # Buggy mask catches ReadOnly!
    assert k_ro != k_lfn        # Correct equality check


def test_ch17_3_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 17.3 render non-empty PNG files."""
    p7 = generate_ch17_07_directory_entry_32b_and_attr_bits(tmp_path / "fig17_7.png")
    p8 = generate_ch17_08_sfn_readname_lfn_and_datetime_bits(tmp_path / "fig17_8.png")
    p9 = generate_ch17_09_root_dir_cluster2_walk_and_pitfalls(tmp_path / "fig17_9.png")

    for p in (p7, p8, p9):
        assert p.exists()
        assert p.stat().st_size > 50_000

"""Unit tests for Chapter 19.4: Virtual Addresses & 4-Level Paging Bit Structure."""

from pathlib import Path
import warnings

from common import (
    FourLevelPagingBitSimulator,
    Section19_4PagingBitCatalog,
    generate_ch19_10_linear_address_4level_bits,
    generate_ch19_11_pagemap_entry_and_4level_walk,
    generate_ch19_12_permissions_errors_and_audit_matrix,
)


def test_catalog_constants_and_audit_pitfalls() -> None:
    """Verify Section 19.4 bitfield catalogs and B1-B6 pitfalls."""
    c = Section19_4PagingBitCatalog.CONSTANTS
    assert c["kPageSize4K"] == 4096
    assert c["kPageSize2M"] == 2 * 1024 * 1024
    assert c["kPageSize1G"] == 1024 * 1024 * 1024
    assert c["kPageSize512G"] == 512 * 1024 * 1024 * 1024
    assert c["kTotal48BitSpace"] == 256 * 1024 * 1024 * 1024 * 1024

    assert sum(f["width"] for f in Section19_4PagingBitCatalog.LINEAR_FIELDS) == 64
    assert sum(f["width"] for f in Section19_4PagingBitCatalog.ENTRY_FIELDS) == 64
    assert [p["id"] for p in Section19_4PagingBitCatalog.audit_pitfalls()] == [
        "B1", "B2", "B3", "B4", "B5", "B6"
    ]


def test_linear_address_split_compose_and_canonical() -> None:
    """Verify 9+9+9+9+12 split/compose round-trip and canonical sign extension."""
    demo = 0xFFFF_8000_FFFF_0000
    sp = FourLevelPagingBitSimulator.split_address(demo)
    assert sp == {"upper": 0xFFFF, "pml4": 256, "pdp": 3, "pd": 511, "pt": 496, "offset": 0}
    assert FourLevelPagingBitSimulator.compose_address(256, 3, 511, 496, 0, True) == demo
    assert FourLevelPagingBitSimulator.is_canonical48(demo) is True

    # Non-canonical trap when bits[63:48] sign extension is omitted (Audit B3)
    bad = FourLevelPagingBitSimulator.compose_address(256, 0, 0, 0, 0, False)
    assert bad == 0x0000_8000_0000_0000
    assert FourLevelPagingBitSimulator.is_canonical48(bad) is False
    assert FourLevelPagingBitSimulator.sign_extend48(bad) == 0xFFFF_8000_0000_0000

    large_probe = 0xFFFF_8000_0030_1ABC
    sp_l = FourLevelPagingBitSimulator.split_address(large_probe)
    assert (sp_l["pml4"], sp_l["pdp"], sp_l["pd"], sp_l["pt"], sp_l["offset"]) == (256, 0, 1, 257, 0xABC)


def test_pagemap_entry_encode_decode_roundtrip() -> None:
    """Verify PageMapEntry 64-bit encoding/decoding including ch8 0x083."""
    ch8 = FourLevelPagingBitSimulator.decode_entry(0x083)
    assert ch8["present"] is True and ch8["writable"] is True and ch8["huge_page"] is True
    assert ch8["user"] is False and ch8["phys_base"] == 0

    raw = FourLevelPagingBitSimulator.encode_entry(
        0x0023_4000, present=True, writable=True, user=False, global_bit=True, xd=True
    )
    dec = FourLevelPagingBitSimulator.decode_entry(raw)
    assert dec["phys_base"] == 0x0023_4000
    assert dec["addr_field"] == 0x00234
    assert dec["global"] is True and dec["xd"] is True and dec["user"] is False


def test_4level_page_walk_and_fault_decoding() -> None:
    """Verify 4 KiB / 2 MiB / 1 GiB walks, permissions, #GP, and #PF error codes."""
    pml4, tables = FourLevelPagingBitSimulator.build_demo_tables()
    cr3_pcid = pml4 | 0x005

    w_2m = FourLevelPagingBitSimulator.walk_tables(tables, cr3_pcid, 0x0010_0000)
    assert w_2m["fault"] is None and w_2m["leaf_level"] == 2 and w_2m["phys_addr"] == 0x0010_0000

    w_4k = FourLevelPagingBitSimulator.walk_tables(tables, cr3_pcid, 0xFFFF_8000_0030_1ABC, access="write")
    assert w_4k["fault"] is None and w_4k["leaf_level"] == 1 and w_4k["phys_addr"] == 0x0023_4ABC

    w_1g = FourLevelPagingBitSimulator.walk_tables(tables, cr3_pcid, 0xFFFF_8000_C001_2345)
    assert w_1g["fault"] is None and w_1g["leaf_level"] == 3 and w_1g["phys_addr"] == 0x4001_2345

    # Faults: #GP, P=0, U/S, RO write, XD exec, PML4 PS=1 RSVD
    assert FourLevelPagingBitSimulator.walk_tables(tables, cr3_pcid, 0x0000_8000_0000_0000)["fault"] == "GP"
    assert FourLevelPagingBitSimulator.walk_tables(tables, cr3_pcid, 0xFFFF_8000_0000_0000)["pf_error"] == 0x00
    assert FourLevelPagingBitSimulator.walk_tables(tables, cr3_pcid, 0xFFFF_8000_0030_1ABC, is_user=True)["pf_error"] == 0x05
    va_ro = 0xFFFF_8000_0020_0000 + (258 << 12) + 0x10
    assert FourLevelPagingBitSimulator.walk_tables(tables, cr3_pcid, va_ro, access="write", is_user=True)["pf_error"] == 0x07
    assert FourLevelPagingBitSimulator.walk_tables(tables, cr3_pcid, 0xFFFF_8000_0030_1ABC, access="exec")["pf_error"] == 0x11
    va_rsvd = FourLevelPagingBitSimulator.sign_extend48(257 << 39)
    assert FourLevelPagingBitSimulator.walk_tables(tables, cr3_pcid, va_rsvd)["pf_error"] == 0x09


def test_generate_ch19_4_figures_without_warnings(tmp_path: Path) -> None:
    """Verify all 3 Section 19.4 figures render cleanly with zero UserWarnings."""
    f10 = tmp_path / "fig19_10.png"
    f11 = tmp_path / "fig19_11.png"
    f12 = tmp_path / "fig19_12.png"
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        generate_ch19_10_linear_address_4level_bits(f10)
        generate_ch19_11_pagemap_entry_and_4level_walk(f11)
        generate_ch19_12_permissions_errors_and_audit_matrix(f12)
    for f in (f10, f11, f12):
        assert f.exists() and f.stat().st_size > 20_000

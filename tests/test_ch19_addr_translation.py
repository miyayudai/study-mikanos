"""Unit tests for Chapter 19.2: Virtual-to-Physical Address Translation (incl. Column 19.1)."""

from pathlib import Path
import warnings

import pytest

from common import (
    AddrTranslationSimulator,
    Section19_2AddrTranslationCatalog,
    generate_ch19_04_mmu_translation_and_isolation,
    generate_ch19_05_column19_1_address_layers_and_canonical,
    generate_ch19_06_tlb_eat_crosspage_and_audit_matrix,
)


def test_catalog_constants_layers_and_pitfalls() -> None:
    """Verify Section 19.2 catalog metadata, Column 19.1 layers, and T1-T6 pitfalls."""
    c = Section19_2AddrTranslationCatalog.CONSTANTS
    assert c["kPageSize4K"] == 4096
    assert c["kOffsetBits"] == 12
    assert c["kOffsetMask"] == 0xFFF
    assert c["kVirtualBits"] == 48
    assert c["kCanonicalSignBit"] == 47
    assert c["kVecGP"] == 13
    assert c["kVecPF"] == 14
    assert c["kHigherHalfMin"] == 0xFFFF_8000_0000_0000

    assert len(Section19_2AddrTranslationCatalog.ADDRESS_LAYERS) == 4
    assert len(Section19_2AddrTranslationCatalog.CANONICAL_EXAMPLES) == 7
    assert len(Section19_2AddrTranslationCatalog.PTE_FLAG_BITS) == 9
    assert [p["id"] for p in Section19_2AddrTranslationCatalog.audit_pitfalls()] == [
        "T1", "T2", "T3", "T4", "T5", "T6"
    ]


def test_canonical_address_classification() -> None:
    """Verify 48-bit sign-extension canonical checks across all boundary cases."""
    for item in Section19_2AddrTranslationCatalog.CANONICAL_EXAMPLES:
        addr = int(item["addr"])
        assert AddrTranslationSimulator.is_canonical(addr) is bool(item["canonical"])

    assert AddrTranslationSimulator.classify_canonical(0x0000_0000_0010_0000) == "LowerHalf"
    assert AddrTranslationSimulator.classify_canonical(0x0000_7FFF_FFFF_FFFF) == "LowerHalf"
    assert AddrTranslationSimulator.classify_canonical(0x0000_8000_0000_0000) == "NonCanonicalHole"
    assert AddrTranslationSimulator.classify_canonical(0xFFFF_7FFF_FFFF_FFFF) == "NonCanonicalHole"
    assert AddrTranslationSimulator.classify_canonical(0xFFFF_8000_0000_0000) == "HigherHalf"
    assert AddrTranslationSimulator.classify_canonical(0xFFFF_FFFF_FFFF_FFFF) == "HigherHalf"


def test_translation_isolation_and_faults() -> None:
    """Verify VPN->PFN translation, same-VA isolation, #GP, and #PF error codes."""
    app_va = 0xFFFF_8000_0000_0000
    kern_va = 0x0000_0000_0010_0000
    app_vpn, _ = AddrTranslationSimulator.split_vpn_offset(app_va)
    kern_vpn, _ = AddrTranslationSimulator.split_vpn_offset(kern_va)

    pt_a = {
        app_vpn: {"pfn": 0x01200, "present": True, "writable": True, "user": True},
        kern_vpn: {"pfn": 0x00100, "present": True, "writable": True, "user": False},
    }
    pt_b = {
        app_vpn: {"pfn": 0x01800, "present": True, "writable": True, "user": True},
    }

    res_a = AddrTranslationSimulator.translate(pt_a, app_va + 0x234, write=True, user=True)
    res_b = AddrTranslationSimulator.translate(pt_b, app_va + 0x234, write=True, user=True)
    assert res_a["ok"] is True and res_a["phys_addr"] == 0x0120_0234
    assert res_b["ok"] is True and res_b["phys_addr"] == 0x0180_0234

    # T1: non-canonical -> #GP (13)
    res_gp = AddrTranslationSimulator.translate(pt_a, 0x0000_8000_0000_0000)
    assert res_gp["ok"] is False and res_gp["fault_vector"] == 13

    # T2: unmapped -> #PF (14) with P=0, W=1, U=1 -> 0b110 = 6
    res_np = AddrTranslationSimulator.translate(pt_a, app_va + 0x2000, write=True, user=True)
    assert res_np["ok"] is False and res_np["fault_vector"] == 14 and res_np["pf_error_code"] == 0b110

    # User accessing supervisor kernel page -> #PF (14) with P=1, W=0, U=1 -> 0b101 = 5
    res_us = AddrTranslationSimulator.translate(pt_a, kern_va, write=False, user=True)
    assert res_us["ok"] is False and res_us["fault_vector"] == 14 and res_us["pf_error_code"] == 0b101


def test_cross_page_eat_and_tlb_stale_demo() -> None:
    """Verify T3 cross-page split, TLB EAT formula, and T6 stale TLB flush."""
    cross = AddrTranslationSimulator.audit_cross_page_access(0x0040_1FF8, 16)
    assert cross["crosses"] is True
    assert cross["first_vpn"] == 0x401
    assert cross["second_vpn"] == 0x402
    assert cross["first_bytes"] == 8
    assert cross["second_bytes"] == 8

    no_cross = AddrTranslationSimulator.audit_cross_page_access(0x0040_1FF0, 16)
    assert no_cross["crosses"] is False

    eat_99 = AddrTranslationSimulator.effective_access_time_ns(0.99, 1.0, 80.0, 4)
    no_tlb = AddrTranslationSimulator.effective_access_time_ns(0.0, 0.0, 80.0, 4)
    assert eat_99 == pytest.approx(84.2, abs=1e-9)
    assert no_tlb == pytest.approx(400.0, abs=1e-9)

    tlb_demo = AddrTranslationSimulator.simulate_tlb_stale_demo()
    assert tlb_demo["stale_mismatch"] is True
    assert tlb_demo["app_evicted_on_cr3"] is True
    assert tlb_demo["kern_global_retained"] is True


def test_generate_ch19_2_figures_without_warnings(tmp_path: Path) -> None:
    """Verify all 3 Section 19.2 figures render cleanly with zero UserWarnings."""
    f4 = tmp_path / "fig19_4.png"
    f5 = tmp_path / "fig19_5.png"
    f6 = tmp_path / "fig19_6.png"
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        generate_ch19_04_mmu_translation_and_isolation(f4)
        generate_ch19_05_column19_1_address_layers_and_canonical(f5)
        generate_ch19_06_tlb_eat_crosspage_and_audit_matrix(f6)
    for f in (f4, f5, f6):
        assert f.exists() and f.stat().st_size > 20_000

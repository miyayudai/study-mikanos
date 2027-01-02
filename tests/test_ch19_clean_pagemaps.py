"""Unit tests for Chapter 19.8: Cleaning Up Page Tables & Column 19.2 Structured Bindings."""

from pathlib import Path
import warnings

from common import (
    Section19_8CleanPageMapsCatalog,
    CleanPageMapsSimulator,
    generate_ch19_22_clean_pagemaps_postorder,
    generate_ch19_23_structured_bindings_and_evolution,
    generate_ch19_24_cleanup_guards_and_audit_matrix,
)


def test_catalog_constants_commits_column_and_audits() -> None:
    """Verify Section 19.8 constants, 4 commits, Column 19.2 targets, and C1-C6 audits."""
    c = Section19_8CleanPageMapsCatalog.CONSTANTS
    assert c["kPageSize4K"] == 4096
    assert c["kEntriesPerTable"] == 512
    assert c["kAppImageBase"] == 0xFFFF_8000_0000_0000
    assert c["kPml4AppIndex"] == 256
    assert c["kTopCleanLevel"] == 3
    assert [m["commit"] for m in Section19_8CleanPageMapsCatalog.EVOLUTION_COMMITS] == [
        "4c78f4c", "4702a59", "d8ad9fd", "89b6e0c"
    ]
    assert len(Section19_8CleanPageMapsCatalog.STRUCTURED_BINDINGS_TARGETS) == 3
    assert [p["id"] for p in Section19_8CleanPageMapsCatalog.audit_pitfalls()] == [
        "C1", "C2", "C3", "C4", "C5", "C6"
    ]


def test_workloads_postorder_and_idempotence() -> None:
    """Verify full post-order teardown for rpn, large, 16 MiB, cross-PD, cross-PDPT, and 2MiB-gap."""
    sim = CleanPageMapsSimulator
    base = 0xFFFF_8000_0000_0000
    cases = [
        (base, 2, 5),
        (base, 768, 772),
        (base, 4096, 4106),
        (base + 0x001F_E000, 4, 8),
        (base + 0x3FFF_F000, 3, 8),
    ]
    for vaddr, pages, expected_frames in cases:
        s = sim.setup_pagemaps(vaddr, pages)
        assert s["error"] == "kSuccess"
        assert s["app_frames"] == expected_frames
        res = sim.clean_pagemaps(vaddr, s["arena"])
        assert res["error"] == "kSuccess"
        assert res["app_frames_after"] == 0
        assert res["stale_tlb"] == 0
        assert res["freed_count"] == expected_frames
        assert res["last_level"] == 4
        # Strict idempotence on second clean
        res2 = sim.clean_pagemaps(vaddr, s["arena"], check_pml4_present=True)
        assert res2["error"] == "kSuccess"
        assert res2["app_frames_after"] == 0

    # Multi-segment with 2 MiB gap
    arena = sim.new_arena()
    assert sim.setup_pagemaps(base, 1, arena=arena)["error"] == "kSuccess"
    assert sim.setup_pagemaps(base + 0x0020_0000, 2, arena=arena)["error"] == "kSuccess"
    assert len(arena["used"]) - 1 == 7
    res_gap = sim.clean_pagemaps(base, arena)
    assert res_gap["error"] == "kSuccess"
    assert res_gap["app_frames_after"] == 0
    assert res_gap["freed_count"] == 7


def test_audit_pitfalls_c1_to_c4() -> None:
    """Verify day19a hazards vs strict guards for C1-C4."""
    sim = CleanPageMapsSimulator
    base = 0xFFFF_8000_0000_0000

    # C1: Missing PML4 present guard
    s1 = sim.setup_pagemaps(base, 2)
    assert sim.clean_pagemaps(base, s1["arena"])["error"] == "kSuccess"
    assert sim.clean_pagemaps(base, s1["arena"], check_pml4_present=False)["error"] == "kNullPdpDeref"
    assert sim.clean_pagemaps(base, s1["arena"], check_pml4_present=True)["error"] == "kSuccess"

    # C2: Missing TLB flush
    s2 = sim.setup_pagemaps(base, 2)
    r_no_flush = sim.clean_pagemaps(base, s2["arena"], flush_tlb=False)
    assert r_no_flush["stale_tlb"] == 2
    s2b = sim.setup_pagemaps(base, 2)
    assert sim.clean_pagemaps(base, s2b["arena"], flush_tlb=True)["stale_tlb"] == 0

    # C3: Pre-order vs post-order
    s3 = sim.setup_pagemaps(base, 2)
    r_pre = sim.clean_pagemaps(base, s3["arena"], post_order=False)
    assert s3["arena"]["uaf_reads"] == 1
    assert r_pre["app_frames_after"] == 3

    # C4: OOM leak + retry double-free prevention via data=0
    a_oom = sim.new_arena(max_frames=5)
    s4 = sim.setup_pagemaps(base, 2, arena=a_oom)
    assert s4["error"] == "kNoEnoughMemory" and s4["app_frames"] == 4
    assert sim.clean_pagemaps(base, a_oom)["app_frames_after"] == 0

    s4_retry = sim.setup_pagemaps(base, 2)
    s4_retry["arena"]["fail_free_after"] = 1
    assert sim.clean_pagemaps(base, s4_retry["arena"], defer_pml4_clear=True, clear_entry_data=True)["error"] == "kSimulatedFreeFailure"
    s4_retry["arena"]["fail_free_after"] = -1
    assert sim.clean_pagemaps(base, s4_retry["arena"], defer_pml4_clear=True, clear_entry_data=True)["error"] == "kSuccess"
    assert s4_retry["arena"]["double_free_count"] == 0

    s4_df = sim.setup_pagemaps(base, 2)
    s4_df["arena"]["fail_free_after"] = 1
    assert sim.clean_pagemaps(base, s4_df["arena"], defer_pml4_clear=True, clear_entry_data=False)["error"] == "kSimulatedFreeFailure"
    s4_df["arena"]["fail_free_after"] = -1
    assert sim.clean_pagemaps(base, s4_df["arena"], defer_pml4_clear=True, clear_entry_data=False)["error"] == "kDoubleFree"
    assert s4_df["arena"]["double_free_count"] == 1


def test_audit_pitfalls_c5_c6() -> None:
    """Verify NX division trap, huge-page guard (C5), and CR3 low-12-bit mask (C6)."""
    sim = CleanPageMapsSimulator
    base = 0xFFFF_8000_0000_0000

    nx = sim.nx_div_trap(0x100000)
    assert nx["buggy_frame_id"] == 0x0008_0000_0000_0100
    assert nx["safe_frame_id"] == 0x100

    # Synthetic huge-page entry at PD level (level 2)
    arena = sim.new_arena()
    arena["tables"][0][256] = {"fid": 1, "present": 1, "huge_page": 0}
    arena["tables"][1] = {0: {"fid": 2, "present": 1, "huge_page": 0}}
    arena["tables"][2] = {0: {"fid": 3, "present": 1, "huge_page": 1}}
    arena["used"].update({1, 2, 3})
    r_bad = sim.clean_pagemaps(base, arena, handle_huge_page=False, defer_pml4_clear=True)
    assert r_bad["error"] == "kHugePageUnexpected" and arena["huge_page_misrec"] == 1
    r_ok = sim.clean_pagemaps(base, arena, handle_huge_page=True)
    assert r_ok["error"] == "kSuccess" and r_ok["app_frames_after"] == 0

    # C6: CR3 low-12-bit flags
    s6 = sim.setup_pagemaps(base, 1)
    assert sim.clean_pagemaps(base, s6["arena"], mask_cr3_low12=False, cr3_flags=0x005)["error"] == "kUnalignedCR3"
    assert sim.clean_pagemaps(base, s6["arena"], mask_cr3_low12=True, cr3_flags=0x005)["error"] == "kSuccess"


def test_generate_ch19_8_figures_without_warnings(tmp_path: Path) -> None:
    """Verify all 3 Section 19.8 figures render cleanly with zero UserWarnings."""
    f22 = tmp_path / "fig19_22.png"
    f23 = tmp_path / "fig19_23.png"
    f24 = tmp_path / "fig19_24.png"
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        generate_ch19_22_clean_pagemaps_postorder(f22)
        generate_ch19_23_structured_bindings_and_evolution(f23)
        generate_ch19_24_cleanup_guards_and_audit_matrix(f24)
    for f in (f22, f23, f24):
        assert f.exists() and f.stat().st_size > 20_000

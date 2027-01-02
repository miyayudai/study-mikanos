"""Unit tests for Chapter 19.7: Implementing SetupPageMaps."""

from pathlib import Path
import warnings

from common import (
    Section19_7SetupPageMapsCatalog,
    SetupPageMapsSimulator,
    generate_ch19_19_setup_pagemaps_recursion,
    generate_ch19_20_boundary_crossing_and_frame_overhead,
    generate_ch19_21_evolution_guards_and_audit_matrix,
)


def test_catalog_constants_commits_and_audits() -> None:
    """Verify Section 19.7 constants, commit evolution, and S1-S6 audit pitfalls."""
    c = Section19_7SetupPageMapsCatalog.CONSTANTS
    assert c["kPageSize4K"] == 4096
    assert c["kEntriesPerTable"] == 512
    assert c["kAppImageBase"] == 0xFFFF_8000_0000_0000
    assert c["kMaxLevel"] == 4
    assert len(Section19_7SetupPageMapsCatalog.EVOLUTION_COMMITS) == 3
    assert [p["id"] for p in Section19_7SetupPageMapsCatalog.audit_pitfalls()] == [
        "S1", "S2", "S3", "S4", "S5", "S6"
    ]


def test_frame_counts_and_boundary_crossings() -> None:
    """Verify exact frame breakdown for rpn, large, 16 MiB, cross-PD, and cross-PDPT."""
    sim = SetupPageMapsSimulator
    base = 0xFFFF_8000_0000_0000

    cases = [
        (base, 2, {"data": 2, "pt": 1, "pd": 1, "pdpt": 1, "total": 5}),
        (base, 768, {"data": 768, "pt": 2, "pd": 1, "pdpt": 1, "total": 772}),
        (base, 4096, {"data": 4096, "pt": 8, "pd": 1, "pdpt": 1, "total": 4106}),
        (base + 0x001F_E000, 4, {"data": 4, "pt": 2, "pd": 1, "pdpt": 1, "total": 8}),
        (base + 0x3FFF_F000, 3, {"data": 3, "pt": 2, "pd": 2, "pdpt": 1, "total": 8}),
    ]
    for vaddr, pages, expected in cases:
        cf = sim.closed_form_frames(vaddr, pages)
        assert cf == expected
        tr = sim.simulate_setup(vaddr, pages)
        assert tr["error"] == "kSuccess"
        assert tr["remain_pages"] == 0
        assert tr["allocated_frames"] == expected["total"]
        assert len(tr["mapped_vaddrs"]) == pages


def test_idempotent_reuse_and_recursion_trace() -> None:
    """Verify overlapping SetupPageMaps call allocates 0 frames and records recursion steps."""
    sim = SetupPageMapsSimulator
    base = 0xFFFF_8000_0000_0000
    arena = sim.new_arena()
    r1 = sim.simulate_setup(base, 2, arena=arena)
    assert r1["allocated_frames"] == 5
    r2 = sim.simulate_setup(base, 2, arena=arena)
    assert r2["allocated_frames"] == 0
    assert r2["reused_entries"] > 0
    assert any(ev["level"] == 4 for ev in r1["trace"])
    assert any(ev["level"] == 1 for ev in r1["trace"])


def test_audit_pitfalls_s2_s3_s4_s5_s6() -> None:
    """Verify day19a behaviors vs strict guards for S2-S6."""
    sim = SetupPageMapsSimulator
    base = 0xFFFF_8000_0000_0000

    # S2: PML4[511] wrap
    last_page = 0xFFFF_FFFF_FFFF_F000
    d_s2 = sim.simulate_setup(last_page, 2)
    assert d_s2["error"] == "kSuccess" and d_s2["remain_pages"] == 1
    s_s2 = sim.simulate_setup(last_page, 2, check_pml4_overflow=True, rollback_on_error=True)
    assert s_s2["error"] == "kAddressSpaceOverflow" and s_s2["leaked_frames"] == 0

    # S3: Missing SetPart(level, 0) creates staircase gap across PD boundary
    cross_pd = base + 0x001F_E000
    buggy = sim.simulate_setup(cross_pd, 4, reset_lower_parts=False)
    assert (cross_pd + 0x2000) not in buggy["mapped_vaddrs"]
    assert (base + 0x0020_0000 + 510 * 4096) in buggy["mapped_vaddrs"]

    # S4: OOM rollback
    d_s4 = sim.simulate_setup(base, 2, max_app_frames=4)
    assert d_s4["error"] == "kNoEnoughMemory" and d_s4["leaked_frames"] == 4
    s_s4 = sim.simulate_setup(base, 2, max_app_frames=4, rollback_on_error=True)
    assert s_s4["error"] == "kNoEnoughMemory" and s_s4["leaked_frames"] == 0

    # S5: CR3 low-12-bit flags
    d_s5 = sim.simulate_setup(base, 1, cr3_flags=0x005)
    assert d_s5["error"] == "kUnalignedCR3"
    s_s5 = sim.simulate_setup(base, 1, cr3_flags=0x005, mask_cr3_low12=True)
    assert s_s5["error"] == "kSuccess" and s_s5["allocated_frames"] == 4

    # S6: Overwrite writable=1 on existing read-only entry
    res_d = sim.test_rw_overwrite(preserve_existing_rw=False)
    res_s = sim.test_rw_overwrite(preserve_existing_rw=True)
    assert res_d["final_writable"] == 1
    assert res_s["final_writable"] == 0


def test_generate_ch19_7_figures_without_warnings(tmp_path: Path) -> None:
    """Verify all 3 Section 19.7 figures render cleanly with zero UserWarnings."""
    f19 = tmp_path / "fig19_19.png"
    f20 = tmp_path / "fig19_20.png"
    f21 = tmp_path / "fig19_21.png"
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        generate_ch19_19_setup_pagemaps_recursion(f19)
        generate_ch19_20_boundary_crossing_and_frame_overhead(f20)
        generate_ch19_21_evolution_guards_and_audit_matrix(f21)
    for f in (f19, f20, f21):
        assert f.exists() and f.stat().st_size > 20_000

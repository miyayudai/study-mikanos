"""Unit tests for Chapter 19.6: Loading ELF with Dynamic Page Allocation."""

from pathlib import Path
import warnings

from common import (
    ElfLoadSimulator,
    Section19_6ElfLoadCatalog,
    generate_ch19_16_elf_load_segment_mapping,
    generate_ch19_17_page_count_math_and_gap_savings,
    generate_ch19_18_elf_loader_guards_and_audit_matrix,
)


def test_catalog_constants_commits_and_audits() -> None:
    """Verify Section 19.6 constants, commit history, and L1-L6 audit pitfalls."""
    c = Section19_6ElfLoadCatalog.CONSTANTS
    assert c["kPageSize4K"] == 4096
    assert c["kEhdrSize"] == 64
    assert c["kPhdrSize"] == 56
    assert c["kAppImageBase"] == 0xFFFF_8000_0000_0000
    assert c["kEtExec"] == 2
    assert c["kPtLoad"] == 1
    assert len(Section19_6ElfLoadCatalog.COMMITS) == 4
    assert [p["id"] for p in Section19_6ElfLoadCatalog.audit_pitfalls()] == [
        "L1", "L2", "L3", "L4", "L5", "L6"
    ]


def test_page_count_math_aligned_and_unaligned() -> None:
    """Verify Audit L1: unaligned p_vaddr spans an extra 4 KiB page."""
    sim = ElfLoadSimulator
    base = 0xFFFF_8000_0000_0000
    assert sim.num_pages_day19a(4096) == 1
    assert sim.num_pages_exact(base, 4096) == 1
    assert sim.num_pages_day19a(3 * 1024 * 1024) == 768
    assert sim.num_pages_exact(base, 3 * 1024 * 1024) == 768

    # Unaligned +0x800, 4096 B spans 2 pages
    assert sim.num_pages_day19a(4096) == 1
    assert sim.num_pages_exact(base + 0x800, 4096) == 2
    assert sim.num_pages_exact(base + 0x800, 0) == 0


def test_bulk_vs_per_segment_gap_savings_and_shared_page() -> None:
    """Verify 2 MiB virtual gap savings (513 vs 3 pages) and shared-page dedup."""
    sim = ElfLoadSimulator
    base = 0xFFFF_8000_0000_0000
    gapped = [
        {"p_type": 1, "p_vaddr": base, "p_memsz": 8192},
        {"p_type": 1, "p_vaddr": base + 0x0020_0000, "p_memsz": 4096},
    ]
    res = sim.compare_bulk_vs_per_segment(gapped)
    assert res == {"bulk_pages": 513, "per_seg_pages": 3, "saved_pages": 510}

    shared = [
        {"p_type": 1, "p_vaddr": base, "p_memsz": 256},
        {"p_type": 1, "p_vaddr": base + 0x200, "p_memsz": 256},
    ]
    assert sim.compare_bulk_vs_per_segment(shared)["per_seg_pages"] == 1


def test_elf_loader_guards_and_rollback() -> None:
    """Verify day19a gaps (L1-L5) and strict loader rejection/rollback."""
    sim = ElfLoadSimulator
    base = 0xFFFF_8000_0000_0000

    ok_segs = [{"p_type": 1, "p_offset": 0x1000, "p_vaddr": base, "p_filesz": 512, "p_memsz": 4096}]
    assert sim.validate_elf_day19a(2, ok_segs, 0x2000) == "accepted"
    assert sim.validate_elf_strict(2, ok_segs, 0x2000) == {"status": "accepted", "allocated": 1, "leaked": 0}

    # ET_DYN rejected by both
    assert sim.validate_elf_day19a(3, ok_segs, 0x2000) == "reject_invalid_format"
    assert sim.validate_elf_strict(3, ok_segs, 0x2000)["status"] == "reject_invalid_format"

    # L1: Unaligned p_vaddr
    unaligned = [{"p_type": 1, "p_offset": 0x1000, "p_vaddr": base + 0x800, "p_filesz": 4096, "p_memsz": 4096}]
    assert sim.validate_elf_day19a(2, unaligned, 0x3000) == "runtime_page_fault_unaligned"
    assert sim.validate_elf_strict(2, unaligned, 0x3000) == {"status": "accepted", "allocated": 2, "leaked": 0}

    # L2: p_memsz < p_filesz
    bad_memsz = [{"p_type": 1, "p_offset": 0x1000, "p_vaddr": base, "p_filesz": 512, "p_memsz": 256}]
    assert sim.validate_elf_day19a(2, bad_memsz, 0x2000) == "runtime_underflow_memset"
    assert sim.validate_elf_strict(2, bad_memsz, 0x2000)["status"] == "reject_invalid_memsz"

    # L3: file bounds exceeded
    oob = [{"p_type": 1, "p_offset": 0x1000, "p_vaddr": base, "p_filesz": 0x2000, "p_memsz": 0x2000}]
    assert sim.validate_elf_day19a(2, oob, 0x1800) == "runtime_oob_read"
    assert sim.validate_elf_strict(2, oob, 0x1800)["status"] == "reject_bad_file_bounds"

    # L4: 2nd PT_LOAD lower-half bypass
    bypass = [
        {"p_type": 1, "p_offset": 0x1000, "p_vaddr": base, "p_filesz": 256, "p_memsz": 256},
        {"p_type": 1, "p_offset": 0x1100, "p_vaddr": 0x0010_0000, "p_filesz": 256, "p_memsz": 256},
    ]
    assert sim.validate_elf_day19a(2, bypass, 0x2000) == "accepted"
    assert sim.validate_elf_strict(2, bypass, 0x2000)["status"] == "reject_lower_half_bypass"

    # L5: OOM rollback
    oom = [
        {"p_type": 1, "p_offset": 0x1000, "p_vaddr": base, "p_filesz": 256, "p_memsz": 4096},
        {"p_type": 1, "p_offset": 0x2000, "p_vaddr": base + 0x10000, "p_filesz": 256, "p_memsz": 16384},
    ]
    assert sim.validate_elf_strict(2, oom, 0x3000, max_frames=3) == {
        "status": "reject_frame_too_small_rollback",
        "allocated": 0,
        "leaked": 0,
    }


def test_generate_ch19_6_figures_without_warnings(tmp_path: Path) -> None:
    """Verify all 3 Section 19.6 figures render cleanly with zero UserWarnings."""
    f16 = tmp_path / "fig19_16.png"
    f17 = tmp_path / "fig19_17.png"
    f18 = tmp_path / "fig19_18.png"
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        generate_ch19_16_elf_load_segment_mapping(f16)
        generate_ch19_17_page_count_math_and_gap_savings(f17)
        generate_ch19_18_elf_loader_guards_and_audit_matrix(f18)
    for f in (f16, f17, f18):
        assert f.exists() and f.stat().st_size > 20_000

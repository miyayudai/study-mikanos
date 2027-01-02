"""Unit tests for Chapter 19.1: Executable Files & Memory Addresses (No Paging)."""

from pathlib import Path
import warnings

import pytest

from common import (
    AddrCollisionSimulator,
    Section19_1AddrCollisionCatalog,
    generate_ch19_01_day18d_memory_map_and_collision,
    generate_ch19_02_addressing_modes_and_execute_file,
    generate_ch19_03_fragmentation_oob_and_audit_matrix,
)


def test_day18d_constants_and_pitfalls() -> None:
    """Verify osbook_day18d constants, day19a preview commits, and P1-P6 pitfalls."""
    c = Section19_1AddrCollisionCatalog.DAY18D_CONSTANTS
    assert c["kPageSize4K"] == 4096
    assert c["kPageSize2M"] == 2 * 1024 * 1024
    assert c["kPageSize1G"] == 1024 * 1024 * 1024
    assert c["kPageDirectoryCount"] == 64
    assert c["identity_mapped_gib"] == 64
    assert c["kernel_image_base"] == 0x0010_0000
    assert c["rpn_day18d_image_base"] == 0x0000_0000
    assert c["app_day19a_image_base"] == 0xFFFF_8000_0000_0000
    assert c["large_bss_bytes"] == 3 * 1024 * 1024
    assert c["large_bss_frames_4k"] == 768

    assert len(Section19_1AddrCollisionCatalog.DAY19A_PREVIEW_COMMITS) == 11
    assert [p["id"] for p in Section19_1AddrCollisionCatalog.audit_pitfalls()] == [
        "P1", "P2", "P3", "P4", "P5", "P6"
    ]
    assert len(Section19_1AddrCollisionCatalog.ADDRESSING_MODES) == 4


def test_overlap_math_and_collision_matrix() -> None:
    """Verify half-open interval overlap calculation and default segment matrix."""
    assert AddrCollisionSimulator.overlap_bytes(0x40_0000, 0x2_0000, 0x40_0000, 0x2_0000) == 0x2_0000
    assert AddrCollisionSimulator.overlap_bytes(0x40_0000, 0x2_0000, 0x41_0000, 0x2_0000) == 0x1_0000
    assert AddrCollisionSimulator.overlap_bytes(0x40_0000, 0x2_0000, 0x42_0000, 0x2_0000) == 0
    assert AddrCollisionSimulator.overlap_bytes(0x10_0000, 0x8_0000, 0x40_0000, 0x2_0000) == 0

    mat = AddrCollisionSimulator.collision_matrix()
    assert mat.shape == (6, 6)
    assert (mat == mat.T).all()
    assert (mat.diagonal() == 0).all()
    # Count upper-triangular overlapping pairs (should match C++20 verifier = 6)
    upper_nonzero = sum(
        1 for i in range(6) for j in range(i + 1, 6) if mat[i, j] > 0
    )
    assert upper_nonzero == 6


def test_raw_elf_execution_mismatch() -> None:
    """Verify P1: file_buf + e_entry misalignment and missing .bss calculation."""
    res = AddrCollisionSimulator.audit_raw_elf_execution(
        p_offset=0x1000,
        p_vaddr=0x0000,
        p_filesz=0x0800,
        p_memsz=0x0B24,
        e_entry=0x0020,
    )
    assert res["entry_misaligned"] is True
    assert res["raw_entry_off"] == 0x0020
    assert res["expected_entry_off"] == 0x1020
    assert res["bss_missing"] is True
    assert res["bss_missing_bytes"] == 0x0324


def test_addressing_modes_resolution() -> None:
    """Verify absolute, relocation-patched, and RIP-relative resolution behavior."""
    m_abs = AddrCollisionSimulator.resolve_reference("abs", 0x0, 0x0123_4000, 0x2000)
    assert m_abs["ok"] is False
    assert m_abs["resolved"] == 0x2000
    assert m_abs["expected"] == 0x0123_6000

    m_rel = AddrCollisionSimulator.resolve_reference("reloc", 0x0, 0x0123_4000, 0x2000)
    assert m_rel["ok"] is True
    assert m_rel["code_modified"] is True
    assert m_rel["isolates_other_apps"] is False

    m_pic = AddrCollisionSimulator.resolve_reference("pic", 0x0, 0x0123_4000, 0x2000)
    assert m_pic["ok"] is True
    assert m_pic["code_modified"] is False
    assert m_pic["isolates_other_apps"] is False

    with pytest.raises(ValueError):
        AddrCollisionSimulator.resolve_reference("invalid", 0, 0, 0)


def test_fragmentation_and_rpn_oob() -> None:
    """Verify P4 external fragmentation and P5 rpn stack out-of-bounds checks."""
    frames = [False] * 1280
    for idx in (256, 512, 768, 1024):
        frames[idx] = True
    frag = AddrCollisionSimulator.analyze_fragmentation(frames, 768)
    assert frag["total_free_frames"] == 1276
    assert frag["max_contiguous_free"] == 256
    assert frag["contiguous_alloc_ok"] is False
    assert frag["paged_alloc_ok"] is True

    assert AddrCollisionSimulator.check_rpn_stack_oob(-1)["oob"] is True
    assert AddrCollisionSimulator.check_rpn_stack_oob(100)["oob"] is True
    assert AddrCollisionSimulator.check_rpn_stack_oob(0)["oob"] is False
    assert AddrCollisionSimulator.check_rpn_stack_oob(99)["oob"] is False


def test_generate_ch19_1_figures_without_warnings(tmp_path: Path) -> None:
    """Verify all 3 Section 19.1 figures render cleanly with zero UserWarnings."""
    f1 = tmp_path / "fig19_1.png"
    f2 = tmp_path / "fig19_2.png"
    f3 = tmp_path / "fig19_3.png"
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        generate_ch19_01_day18d_memory_map_and_collision(f1)
        generate_ch19_02_addressing_modes_and_execute_file(f2)
        generate_ch19_03_fragmentation_oob_and_audit_matrix(f3)
    for f in (f1, f2, f3):
        assert f.exists() and f.stat().st_size > 20_000

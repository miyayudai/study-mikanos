"""Unit tests for Chapter 19.5: Canonical Higher-Half Address Space."""

from pathlib import Path
import warnings

from common import (
    HigherHalfSpaceSimulator,
    Section19_5HigherHalfCatalog,
    generate_ch19_13_canonical_split_and_layout,
    generate_ch19_14_mcmodel_and_relocation_range,
    generate_ch19_15_higher_half_guards_and_audit_matrix,
)


def test_catalog_constants_and_audit_pitfalls() -> None:
    """Verify Section 19.5 constants, code models, and H1-H6 audit pitfalls."""
    c = Section19_5HigherHalfCatalog.CONSTANTS
    assert c["kKernelIdentityEnd"] == 0x0000_000F_FFFF_FFFF
    assert c["kCanonicalLowerEnd"] == 0x0000_7FFF_FFFF_FFFF
    assert c["kNonCanonicalStart"] == 0x0000_8000_0000_0000
    assert c["kNonCanonicalEnd"] == 0xFFFF_7FFF_FFFF_FFFF
    assert c["kAppImageBase"] == 0xFFFF_8000_0000_0000
    assert c["kBookExampleBase"] == 0xFFFF_8000_FFFF_0000
    assert c["kKernelCodeModelStart"] == 0xFFFF_FFFF_8000_0000

    assert len(Section19_5HigherHalfCatalog.CODE_MODELS) == 4
    assert [p["id"] for p in Section19_5HigherHalfCatalog.audit_pitfalls()] == [
        "H1", "H2", "H3", "H4", "H5", "H6"
    ]


def test_canonical_classification_and_slot_disjointness() -> None:
    """Verify Lower/Hole/Higher classification and PML4[0] vs PML4[256] separation."""
    sim = HigherHalfSpaceSimulator
    assert sim.classify_address(0x0000_0000_0010_0000) == "lower_half"
    assert sim.classify_address(0x0000_7FFF_FFFF_FFFF) == "lower_half"
    assert sim.classify_address(0x0000_8000_0000_0000) == "non_canonical"
    assert sim.classify_address(0xFFFF_7FFF_FFFF_FFFF) == "non_canonical"
    assert sim.classify_address(0xFFFF_8000_0000_0000) == "higher_half"
    assert sim.classify_address(0xFFFF_8000_FFFF_0000) == "higher_half"
    assert sim.classify_address(0xFFFF_FFFF_FFFF_FFFF) == "higher_half"

    # Non-canonical hole size = 2^64 - 2^48
    assert sim.non_canonical_hole_bytes() == (1 << 64) - (1 << 48)
    assert sim.pml4_index(0x0000_000F_FFFF_FFFF) == 0
    assert sim.pml4_index(0xFFFF_8000_0000_0000) == 256
    assert sim.pml4_index(0xFFFF_8000_FFFF_0000) == 256


def test_relocation_and_code_model_checks() -> None:
    """Verify R_X86_64_32S failure for small/kernel and success for large at 0xffff800000000000."""
    sim = HigherHalfSpaceSimulator
    base_app = 0xFFFF_8000_0000_0000
    base_linux = 0xFFFF_FFFF_8000_0000

    assert sim.fits_signed32(base_app) is False
    assert sim.fits_signed32(base_linux) is True

    assert sim.check_code_model("small", base_app)["link_ok"] is False
    assert sim.check_code_model("medium", base_app)["link_ok"] is False
    assert sim.check_code_model("kernel", base_app)["link_ok"] is False
    assert sim.check_code_model("large", base_app)["link_ok"] is True
    assert sim.check_code_model("kernel", base_linux)["link_ok"] is True
    assert sim.code_size_overhead(100) == 300


def test_pt_load_higher_half_guards() -> None:
    """Verify naive day19a guard gap (Audit H3) and strict validator checks (H2/H3)."""
    sim = HigherHalfSpaceSimulator
    base = 0xFFFF_8000_0000_0000

    ok_segs = [{"vaddr": base, "memsz": 8192, "name": "rpn"}]
    assert sim.validate_day19a_naive(ok_segs, base + 0x100) == "accepted"
    assert sim.validate_strict(ok_segs, base + 0x100) == "accepted"

    # Second PT_LOAD targeting kernel space bypasses naive check (H3)
    bypass_segs = [
        {"vaddr": base, "memsz": 4096, "name": ".text"},
        {"vaddr": 0x0000_0000_0010_0000, "memsz": 4096, "name": "evil"},
    ]
    assert sim.validate_day19a_naive(bypass_segs, base + 0x20) == "accepted"
    assert sim.validate_strict(bypass_segs, base + 0x20) == "reject_lower_half_bypass"

    # Wrap-around past 0xFFFF_FFFF_FFFF_FFFF rejected (H2)
    wrap_segs = [{"vaddr": 0xFFFF_FFFF_FFFF_FEFF, "memsz": 0x1000, "name": "wrap"}]
    assert sim.validate_strict(wrap_segs, 0xFFFF_FFFF_FFFF_FEFF) == "reject_overflow"

    # Non-canonical entry point rejected
    assert sim.validate_strict(ok_segs, 0x0000_8000_0000_0000) == "reject_non_canonical"


def test_generate_ch19_5_figures_without_warnings(tmp_path: Path) -> None:
    """Verify all 3 Section 19.5 figures render cleanly with zero UserWarnings."""
    f13 = tmp_path / "fig19_13.png"
    f14 = tmp_path / "fig19_14.png"
    f15 = tmp_path / "fig19_15.png"
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        generate_ch19_13_canonical_split_and_layout(f13)
        generate_ch19_14_mcmodel_and_relocation_range(f14)
        generate_ch19_15_higher_half_guards_and_audit_matrix(f15)
    for f in (f13, f14, f15):
        assert f.exists() and f.stat().st_size > 20_000

"""Unit tests for Chapter 18.4: Linking Standard Library to Apps (osbook_day18d)."""

from pathlib import Path
import warnings

from common import (
    Day18dStdlibLinkCatalog,
    RpnAppSimulator,
    StdlibLinkerSimulator,
    generate_ch18_10_day18d_diff_and_archive_resolution,
    generate_ch18_11_strcmp_atol_behavior_and_link_order,
    generate_ch18_12_stub_dependency_and_audit_matrix,
)


def test_day18d_catalog_commits_and_audits() -> None:
    """Verify exact vendor/mikanos osbook_day18c..osbook_day18d stats and S1-S6."""
    commits = Day18dStdlibLinkCatalog.COMMITS
    assert [c["sha"] for c in commits] == ["eeac256", "88322d2", "1e9c636"]
    assert sum(int(c["add"]) for c in commits) == 10
    assert sum(int(c["del"]) for c in commits) == 24

    files = Day18dStdlibLinkCatalog.DIFF_FILES
    assert len(files) == 3
    assert sum(int(f["add"]) for f in files) == 10
    assert sum(int(f["del"]) for f in files) == 24

    assert [p["id"] for p in Day18dStdlibLinkCatalog.audit_pitfalls()] == [
        "S1", "S2", "S3", "S4", "S5", "S6"
    ]
    assert len(Day18dStdlibLinkCatalog.KERNEL_STUBS) == 12


def test_strcmp_signed_vs_unsigned_and_atol_evolution() -> None:
    """Verify ISO C unsigned strcmp and atol/strtol parsing improvements."""
    assert StdlibLinkerSimulator.strcmp_signed(b"\x80", b"\x7f") == -255
    assert StdlibLinkerSimulator.strcmp_unsigned(b"\x80", b"\x7f") == 1
    assert StdlibLinkerSimulator.strcmp_unsigned(b"\xff", b"\x01") == 254

    assert StdlibLinkerSimulator.atol_raw("-5") == -25
    assert StdlibLinkerSimulator.atol_standard("-5") == -5
    assert StdlibLinkerSimulator.atol_standard("  42") == 42
    assert StdlibLinkerSimulator.atol_standard("12abc") == 12
    assert StdlibLinkerSimulator.atol_standard("abc") == 0

    assert StdlibLinkerSimulator.parse_long_strict("-5")["ok"] is True
    assert StdlibLinkerSimulator.parse_long_strict("12abc")["status"] == "trailing_garbage"
    assert StdlibLinkerSimulator.parse_long_strict("abc")["status"] == "no_digits"
    assert StdlibLinkerSimulator.parse_long_strict("9" * 30)["status"] == "overflow"


def test_static_archive_resolution_and_os_stub_boundary() -> None:
    """Verify why rpn links without OS stubs while malloc/printf/exit fail."""
    rpn_rep = StdlibLinkerSimulator.simulate_link(
        ["strcmp", "atol"], ["-lc", "-lc++", "-lc++abi"], set(), single_pass=False
    )
    assert rpn_rep["ok"] is True
    assert rpn_rep["undefined"] == []
    assert rpn_rep["abs_ptr_hazard"] is True
    assert len(rpn_rep["pulled"]) == 5

    malloc_rep = StdlibLinkerSimulator.simulate_link(["malloc"], ["-lc", "-lc++", "-lc++abi"], set())
    assert malloc_rep["ok"] is False
    assert "sbrk" in malloc_rep["undefined"]

    printf_rep = StdlibLinkerSimulator.simulate_link(["printf"], ["-lc", "-lc++", "-lc++abi"], set())
    assert printf_rep["ok"] is False
    assert set(printf_rep["undefined"]) == {"fstat", "isatty", "sbrk", "write"}

    cxa_rep = StdlibLinkerSimulator.simulate_link(["__cxa_pure_virtual"], ["-lc", "-lc++", "-lc++abi"], set())
    assert cxa_rep["ok"] is False
    assert set(cxa_rep["undefined"]) == {"_exit", "getpid", "kill"}


def test_link_order_single_pass_vs_multipass_and_eeac256() -> None:
    """Verify GNU ld single-pass order sensitivity vs ld.lld and R1 fix."""
    stubs = StdlibLinkerSimulator.KERNEL_STUBS
    bad_gnu = StdlibLinkerSimulator.simulate_link(
        ["_Znwm"], ["-lc", "-lc++", "-lc++abi"], stubs, single_pass=True
    )
    assert bad_gnu["ok"] is False
    assert bad_gnu["undefined"] == ["free", "malloc"]

    good_gnu = StdlibLinkerSimulator.simulate_link(
        ["_Znwm"], ["-lc++abi", "-lc++", "-lc"], stubs, single_pass=True
    )
    assert good_gnu["ok"] is True
    assert good_gnu["passes"] == 1

    lld = StdlibLinkerSimulator.simulate_link(
        ["_Znwm"], ["-lc", "-lc++", "-lc++abi"], stubs, single_pass=False
    )
    assert lld["ok"] is True
    assert int(lld["passes"]) >= 2

    # eeac256 resolves R1: no-arg rpn returns ["rpn"] safely
    no_arg = RpnAppSimulator.make_arg_vector("rpn", safe_mode=True)
    assert no_arg["ok"] is True
    assert no_arg["argv"] == ["rpn"]


def test_ch18_4_figures_generated_without_warnings(tmp_path: Path) -> None:
    """Generate all three 18.4 300-DPI figures with zero matplotlib UserWarnings."""
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        p1 = generate_ch18_10_day18d_diff_and_archive_resolution(
            tmp_path / "fig18_10_day18d_diff_and_archive_resolution.png"
        )
        p2 = generate_ch18_11_strcmp_atol_behavior_and_link_order(
            tmp_path / "fig18_11_strcmp_atol_behavior_and_link_order.png"
        )
        p3 = generate_ch18_12_stub_dependency_and_audit_matrix(
            tmp_path / "fig18_12_stub_dependency_and_audit_matrix.png"
        )
    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 100_000

"""Unit tests for Chapter 18.3: RPN Calculator App in C++ (osbook_day18c)."""

from pathlib import Path
import warnings

import pytest

from common import (
    Day18cRpnAppCatalog,
    RpnAppSimulator,
    generate_ch18_07_day18c_diff_and_elf64_ehdr,
    generate_ch18_08_make_arg_vector_and_rpn_stack,
    generate_ch18_09_raw_vs_ptload_and_audit_matrix,
)


def test_day18c_catalog_commits_and_audits() -> None:
    """Verify exact vendor/mikanos osbook_day18b..osbook_day18c stats and R1-R6."""
    commits = Day18cRpnAppCatalog.COMMITS
    assert [c["sha"] for c in commits] == ["3a83b01", "44746cd", "85ddd34"]
    assert sum(int(c["add"]) for c in commits) == 132
    assert sum(int(c["del"]) for c in commits) == 12

    files = Day18cRpnAppCatalog.DIFF_FILES
    assert len(files) == 5
    assert sum(int(f["add"]) for f in files) == 132
    assert sum(int(f["del"]) for f in files) == 12

    assert [p["id"] for p in Day18cRpnAppCatalog.audit_pitfalls()] == [
        "R1", "R2", "R3", "R4", "R5", "R6"
    ]


def test_make_arg_vector_and_r1_r2_guards() -> None:
    """Verify in-place MakeArgVector splitting, R1 null deref, and R2 sentinel."""
    r = RpnAppSimulator.make_arg_vector("rpn 3 4 + 2 -", safe_mode=False)
    assert r["ok"] is True
    assert r["argv"] == ["rpn", "3", "4", "+", "2", "-"]
    assert r["null_terminated"] is False
    assert r["nul_writes"] == [3, 5, 7, 9, 11]

    r_multi = RpnAppSimulator.make_arg_vector("rpn   10   3  -   ", safe_mode=True)
    assert r_multi["ok"] is True
    assert r_multi["argv"] == ["rpn", "10", "3", "-"]
    assert r_multi["null_terminated"] is True

    # R1: no-argument rpn crashes raw MakeArgVector
    assert RpnAppSimulator.make_arg_vector("rpn", safe_mode=False)["status"] == "null_deref_first_arg"
    r_safe = RpnAppSimulator.make_arg_vector("rpn", safe_mode=True)
    assert r_safe["ok"] is True
    assert r_safe["argv"] == ["rpn"]


def test_rpn_eval_and_r6_edge_cases() -> None:
    """Verify RPN evaluation, operand ordering, empty stack, and R6 traps."""
    res = RpnAppSimulator.eval_rpn(["rpn", "3", "4", "+", "2", "-", "1", "+"])
    assert res["ok"] is True
    assert res["ret"] == 6
    assert res["printed"] == "app exited. ret = 6\n"

    # Operand order: 10 - 3 = 7
    assert RpnAppSimulator.eval_rpn(["rpn", "10", "3", "-"])["ret"] == 7
    # Empty args returns 0
    assert RpnAppSimulator.eval_rpn(["rpn"])["ret"] == 0

    # R6: raw atol("-5") == -25 bug vs safe signed parsing
    assert RpnAppSimulator.atol_raw("-5") == -25
    assert RpnAppSimulator.eval_rpn(["rpn", "-5", "8", "+"], safe_mode=True)["ret"] == 3
    assert RpnAppSimulator.eval_rpn(["rpn", "1", "+"], safe_mode=True)["status"] == "stack_underflow"
    assert RpnAppSimulator.eval_rpn(["rpn"] + ["1"] * 101, safe_mode=True)["status"] == "stack_overflow"
    assert RpnAppSimulator.eval_rpn(["rpn", "xyz"], safe_mode=True)["status"] == "invalid_token"

    # 64-bit -> 32-bit int return truncation
    trunc = RpnAppSimulator.eval_rpn(["rpn", "2147483647", "1", "+"])
    assert trunc["raw_long"] == 2147483648
    assert trunc["ret"] == -2147483648


def test_elf64_dispatch_and_onlyhlt_compat() -> None:
    """Verify Elf64_Ehdr validation, --image-base 0 requirement, and onlyhlt fallback."""
    elf_ok = RpnAppSimulator.build_synthetic_elf64(e_entry=0x1000)
    res = RpnAppSimulator.simulate_execute_file(elf_ok, "rpn 3 4 + 2 -", buf_base=0x0100_0000)
    assert res["ok"] is True
    assert res["kind"] == "elf64"
    assert res["addr"] == 0x0100_1000
    assert res["ret"] == 5
    assert res["printed"] == "app exited. ret = 5\n"

    # Missing --image-base 0 (lld default 0x200000)
    elf_bad_base = RpnAppSimulator.build_synthetic_elf64(e_entry=0x201000)
    assert RpnAppSimulator.simulate_execute_file(elf_bad_base, "rpn 1 2 +")["status"] == "entry_out_of_bounds"

    # Wrong machine architecture
    elf_arm = RpnAppSimulator.build_synthetic_elf64(e_entry=0x1000, e_machine=183)
    assert RpnAppSimulator.simulate_execute_file(elf_arm, "rpn 1 2 +")["status"] == "unsupported_elf_machine"

    # Backward compatibility with 3-byte onlyhlt
    hlt = RpnAppSimulator.simulate_execute_file(b"\xf4\xeb\xfd", "onlyhlt", safe_mode=True)
    assert hlt["ok"] is True
    assert hlt["kind"] == "raw_binary"

    # R4: 3-byte '\x7fEL' triggers memcmp4 OOB read in raw mode
    assert RpnAppSimulator.simulate_execute_file(b"\x7fEL", "bad", safe_mode=False)["status"] == "oob_read_in_memcmp4"
    assert RpnAppSimulator.simulate_execute_file(b"\x7fEL", "bad", safe_mode=True)["status"] == "short_file_buffer"

    # Truncated ELF header
    assert RpnAppSimulator.simulate_execute_file(b"\x7fELF" + b"\x00" * 16, "rpn 1")["status"] == "truncated_elf_header"


def test_ch18_3_figures_generated_without_warnings(tmp_path: Path) -> None:
    """Generate all three 18.3 300-DPI figures with zero matplotlib UserWarnings."""
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        p1 = generate_ch18_07_day18c_diff_and_elf64_ehdr(
            tmp_path / "fig18_7_day18c_diff_and_elf64_ehdr.png"
        )
        p2 = generate_ch18_08_make_arg_vector_and_rpn_stack(
            tmp_path / "fig18_8_make_arg_vector_and_rpn_stack.png"
        )
        p3 = generate_ch18_09_raw_vs_ptload_and_audit_matrix(
            tmp_path / "fig18_9_raw_vs_ptload_and_audit_matrix.png"
        )
    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 100_000

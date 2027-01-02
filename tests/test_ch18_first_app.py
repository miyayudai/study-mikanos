"""Unit tests for Chapter 18.2: First App onlyhlt & ExecuteFile (osbook_day18b)."""

from pathlib import Path
import warnings

import pytest

from common import (
    Day18bFirstAppCatalog,
    FirstAppSimulator,
    generate_ch18_04_day18b_diff_and_onlyhlt_encoding,
    generate_ch18_05_execute_file_and_sti_deadlock,
    generate_ch18_06_wx_violation_and_audit_matrix,
)


def test_day18b_catalog_commits_and_audits() -> None:
    """Verify exact vendor/mikanos osbook_day18a..osbook_day18b stats and A1-A6."""
    commits = Day18bFirstAppCatalog.COMMITS
    assert [c["sha"] for c in commits] == ["fd787fa", "5fe9176", "703790e", "c47c6e3", "ebac74a"]
    assert sum(int(c["add"]) for c in commits) == 69
    assert sum(int(c["del"]) for c in commits) == 22

    files = Day18bFirstAppCatalog.DIFF_FILES
    assert len(files) == 8
    assert sum(int(f["add"]) for f in files) == 69
    assert sum(int(f["del"]) for f in files) == 22

    assert [p["id"] for p in Day18bFirstAppCatalog.audit_pitfalls()] == [
        "A1", "A2", "A3", "A4", "A5", "A6"
    ]


def test_onlyhlt_encoding_and_pic_relocation() -> None:
    """Verify 3-byte PIC machine code (F4 EB FD) for onlyhlt."""
    assert FirstAppSimulator.ONLYHLT_BYTES == b"\xf4\xeb\xfd"
    dec = FirstAppSimulator.decode_onlyhlt()
    assert len(dec) == 2
    assert dec[0]["mnemonic"] == "hlt"
    assert dec[0]["offset"] == 0
    assert dec[1]["bytes"] == "EB FD"
    assert dec[1]["rel8"] == -3
    assert dec[1]["target"] == 0

    for addr in (0x0010_0000, 0x0123_4500, 0xFFFF_8000_FFFF_0000):
        assert FirstAppSimulator.simulate_relocation(addr, is_pic=True)["ok"] is True
    assert FirstAppSimulator.simulate_relocation(0x0123_4500, is_pic=False, compiled_base=0x0010_0000)["ok"] is False

    with pytest.raises(ValueError):
        FirstAppSimulator.decode_onlyhlt(b"\x90")


def test_execute_file_and_audit_guards() -> None:
    """Verify ExecuteFile cluster loading and A2-A5 audit guards."""
    ok = FirstAppSimulator.simulate_execute_file(b"\xf4\xeb\xfd", bytes_per_cluster=1024, first_cluster=7)
    assert ok["ok"] is True
    assert ok["bytes_copied"] == 3
    assert ok["clusters"] == [7]
    assert ok["buffer"] == b"\xf4\xeb\xfd"

    multi_data = bytes((i * 37 + 13) & 0xFF for i in range(2075))
    multi = FirstAppSimulator.simulate_execute_file(
        multi_data, bytes_per_cluster=1024, chain=[5, 8, 6]
    )
    assert multi["ok"] is True
    assert multi["bytes_copied"] == 2075
    assert multi["clusters"] == [5, 8, 6]
    assert multi["buffer"] == multi_data

    # A2: ELF magic rejected in safe mode, blindly accepted in raw day18b
    elf_sample = b"\x7fELF\x02\x01\x01\x00"
    assert FirstAppSimulator.simulate_execute_file(elf_sample, safe_mode=True)["status"] == "rejected_elf_in_raw_loader"
    assert FirstAppSimulator.simulate_execute_file(elf_sample, safe_mode=False)["ok"] is True

    # A3: file_size == 0
    assert FirstAppSimulator.simulate_execute_file(b"", safe_mode=True)["status"] == "rejected_empty_file"

    # A4: directory & truncated FAT chain
    assert FirstAppSimulator.simulate_execute_file(b"\xf4\xeb\xfd", attr=0x10, safe_mode=True)["status"] == "rejected_directory"
    trunc = FirstAppSimulator.simulate_execute_file(b"\x90" * 1024, file_size=2048, chain=[10], safe_mode=True)
    assert trunc["ok"] is False
    assert trunc["status"] == "truncated_chain"
    assert trunc["remaining_bytes"] == 1024

    # Cycle detection
    cyc = FirstAppSimulator.simulate_execute_file(b"\x90" * 2048, file_size=2048, chain=[13, 14, 13], safe_mode=True)
    assert cyc["status"] == "cycle_detected"

    # A5: ExecuteLine dispatch drops first_arg when invoking ExecuteFile
    d = FirstAppSimulator.simulate_execute_line("onlyhlt arg1", {"ONLYHLT"})
    assert d["route"] == "execute_file"
    assert d["passed_first_arg"] is False
    assert FirstAppSimulator.simulate_execute_line("nope", {"ONLYHLT"})["route"] == "no_such_command"


def test_sti_after_getmsg_and_paging_wx() -> None:
    """Verify A1 (IF=0 deadlock vs IF=1 preemption) and A2 (paging W^X flags)."""
    bug = FirstAppSimulator.simulate_hlt_scheduling(if_enabled=False, total_ticks=5)
    assert bug["deadlocked"] is True
    assert bug["timer_interrupts"] == 0
    assert bug["main_task_runs"] == 0

    ok = FirstAppSimulator.simulate_hlt_scheduling(if_enabled=True, total_ticks=5)
    assert ok["deadlocked"] is False
    assert ok["timer_interrupts"] == 5
    assert ok["main_task_runs"] == 5
    assert ok["final_ip"] == 0

    wx = FirstAppSimulator.check_paging_wx()
    assert wx["present"] is True
    assert wx["writable"] is True
    assert wx["executable"] is True
    assert wx["wx_violated"] is True
    assert wx["user_accessible"] is False
    assert wx["ring_level"] == 0
    assert wx["page_2mib"] is True

    hardened = FirstAppSimulator.check_paging_wx(
        pml4_flags=0x007,
        pdp_flags=0x007,
        pd_flags=(1 << 63) | 0x087,
    )
    assert hardened["wx_violated"] is False
    assert hardened["executable"] is False
    assert hardened["ring_level"] == 3


def test_ch18_2_figures_generated_without_warnings(tmp_path: Path) -> None:
    """Generate all three 18.2 300-DPI figures with zero matplotlib UserWarnings."""
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        p1 = generate_ch18_04_day18b_diff_and_onlyhlt_encoding(
            tmp_path / "fig18_4_day18b_diff_and_onlyhlt_encoding.png"
        )
        p2 = generate_ch18_05_execute_file_and_sti_deadlock(
            tmp_path / "fig18_5_execute_file_and_sti_deadlock.png"
        )
        p3 = generate_ch18_06_wx_violation_and_audit_matrix(
            tmp_path / "fig18_6_wx_violation_and_audit_matrix.png"
        )
    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 100_000

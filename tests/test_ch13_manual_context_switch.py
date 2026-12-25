"""Unit tests for Chapter 13.2: Manual Context Switch & Stack Alignment (osbook_day13a)."""

from pathlib import Path

import pytest

from common import (
    Day13aDiffCatalog,
    SwitchContextCpuSim,
    TaskContextLayoutAnalyzer,
    generate_ch13_04_switch_context_assembly_flow,
    generate_ch13_05_stack_alignment_column13_1,
    generate_ch13_06_day13a_coop_pingpong_framebuffer,
)


def test_day13a_diff_catalog() -> None:
    """Verify exact osbook_day12f -> osbook_day13a file and commit counts."""
    assert Day13aDiffCatalog.TAG_FROM == "osbook_day12f"
    assert Day13aDiffCatalog.TAG_TO == "osbook_day13a"
    assert len(Day13aDiffCatalog.COMMITS) == 9
    totals = Day13aDiffCatalog.totals()
    assert totals == {"files": 3, "added": 161, "deleted": 11, "net": 150}


def test_column13_1_stack_alignment() -> None:
    """Verify (stack_end & ~0xf) - 8 keeps RSP % 16 == 8 and within 8 KiB buffer."""
    for offset in (0, 4, 8, 12):
        base = 0x00400000 + offset
        ok = SwitchContextCpuSim.analyze_stack_alignment(base, elems=1024, apply_sub8=True, prologue_pushes=1)
        assert ok["within_bounds"] is True
        assert ok["entry_mod16"] == 8
        assert ok["abi_ok"] is True
        assert ok["movaps_mod16"] == 0
        assert ok["movaps_ok"] is True

        bad = SwitchContextCpuSim.analyze_stack_alignment(base, elems=1024, apply_sub8=False, prologue_pushes=1)
        assert bad["entry_mod16"] == 0
        assert bad["abi_ok"] is False
        assert bad["movaps_mod16"] == 8
        assert bad["movaps_ok"] is False


def test_switch_context_roundtrip_and_residue() -> None:
    """Verify SwitchContext round-trip, o64 iret order, and mov ax,cs upper-48-bit residue."""
    k_ret_a = 0xFFFF800000103120
    k_entry_b = 0xFFFF800000104500
    k_cr3 = 0x00105000

    task_a_ctx = TaskContextLayoutAnalyzer.decode_mxcsr  # reference check below
    assert task_a_ctx(0x1F80)["all_masked"] is True

    ctx_a = {}
    ctx_b = SwitchContextCpuSim.init_task_b_context(
        stack_base=0x00208000,
        entry_rip=k_entry_b,
        cr3=k_cr3,
        rdi=1,
        rsi=42,
        mxcsr=0x1F80,
    )
    assert ctx_b["rsp"] % 16 == 8
    assert ctx_b["rflags"] == 0x0202
    assert ctx_b["cs"] == 0x08
    assert ctx_b["ss"] == 0x10
    assert ctx_b["mxcsr"] == 0x1F80

    fx = bytearray(512)
    fx[24:28] = (0x1F80).to_bytes(4, "little")
    cpu = {
        "cr3": k_cr3, "rip": k_ret_a, "rflags": 0x0202,
        "cs": 0x08, "ss": 0x10, "fs": 0x00, "gs": 0x00,
        "rax": 0x11, "rbx": 0x22220000, "rcx": 0x33330000, "rdx": 0x44440000,
        "rdi": 0, "rsi": 0, "rsp": 0x00203F80, "rbp": 0x00203FC0,
        "r8": 8, "r9": 9, "r10": 10, "r11": 11,
        "r12": 0xCAFEBABE, "r13": 13, "r14": 14, "r15": 15,
        "fxsave_area": bytes(fx),
    }
    orig_a_rsp = cpu["rsp"]
    stack_mem = {}
    # Simulate `call SwitchContext`
    cpu["rsp"] -= 8
    stack_mem[cpu["rsp"]] = k_ret_a

    r1 = SwitchContextCpuSim.execute_switch(cpu, stack_mem, ctx_b, ctx_a, emulate_mov_ax_cs_residue=True)
    assert r1["ok"] is True
    assert cpu["rip"] == k_entry_b
    assert cpu["rdi"] == 1 and cpu["rsi"] == 42
    assert cpu["rsp"] == ctx_b["rsp"]
    assert r1["iret_words"] == [k_entry_b, 0x08, 0x0202, ctx_b["rsp"], 0x10]
    assert ctx_a["rsp"] == orig_a_rsp
    assert ctx_a["rip"] == k_ret_a
    # Real osbook_day13a residue: mov ax,cs leaves upper 48 bits of RIP in rax
    assert (ctx_a["cs"] & ~0xFFFF) == (k_ret_a & ~0xFFFF)
    assert (ctx_a["cs"] & 0xFFFF) == 0x08
    assert (ctx_a["ss"] & ~0xFFFF) == 0x22220000
    assert (ctx_a["ss"] & 0xFFFF) == 0x10

    # Return switch: TaskB -> TaskA
    k_ret_b = k_entry_b + 0x70
    cpu["rsp"] -= 0x30
    saved_b_rsp = cpu["rsp"]
    cpu["r12"] = 0xDEADBEEF
    cpu["rsp"] -= 8
    stack_mem[cpu["rsp"]] = k_ret_b

    r2 = SwitchContextCpuSim.execute_switch(cpu, stack_mem, ctx_a, ctx_b, emulate_mov_ax_cs_residue=False)
    assert r2["ok"] is True
    assert cpu["rip"] == k_ret_a
    assert cpu["rsp"] == orig_a_rsp
    assert cpu["r12"] == 0xCAFEBABE
    assert ctx_b["rsp"] == saved_b_rsp
    assert ctx_b["r12"] == 0xDEADBEEF


def test_switch_context_fault_injections() -> None:
    """Verify fault injection detection for RDI order, RSP+8 omission, and iret frame swap."""
    ctx_b = SwitchContextCpuSim.init_task_b_context(stack_base=0x00208000, entry_rip=0x104500)
    base_cpu = {
        "cr3": 0x105000, "rip": 0x103120, "rflags": 0x0202,
        "cs": 0x08, "ss": 0x10, "fs": 0x00, "gs": 0x00,
        "rax": 0, "rbx": 0, "rcx": 0, "rdx": 0,
        "rdi": 0, "rsi": 0, "rsp": 0x00203F78, "rbp": 0,
        "r8": 0, "r9": 0, "r10": 0, "r11": 0,
        "r12": 0, "r13": 0, "r14": 0, "r15": 0,
        "fxsave_area": bytes(512),
    }

    # FI-1: Early RDI restore
    mem1 = {0x00203F78: 0x103120}
    res1 = SwitchContextCpuSim.execute_switch(dict(base_cpu), mem1, ctx_b, {}, restore_rdi_too_early=True)
    assert res1["ok"] is False
    assert "rdi" in res1["fault"].lower()

    # FI-2: Omit lea rax, [rsp+8]
    mem2 = {0x00203F78: 0x103120}
    saved2 = {}
    res2 = SwitchContextCpuSim.execute_switch(dict(base_cpu), mem2, ctx_b, saved2, omit_rsp_plus_8=True)
    assert res2["ok"] is True
    assert saved2["rsp"] == 0x00203F78  # Off by -8 bytes!

    # FI-3: Swapped iret frame order
    mem3 = {0x00203F78: 0x103120}
    res3 = SwitchContextCpuSim.execute_switch(dict(base_cpu), mem3, ctx_b, {}, swap_iret_order=True)
    assert res3["ok"] is False
    assert "#GP" in res3["fault"]


def test_cooperative_pingpong_freeze() -> None:
    """Verify TaskB freezes while TaskA processes a burst of queued events."""
    sim = SwitchContextCpuSim.simulate_coop_pingpong([0, 0, 1, 1, 1, 0, 0])
    assert sim["task_a_final"] == 7
    assert sim["task_b_final"] == 4
    assert sim["max_task_b_freeze_iters"] == 3
    assert sim["total_time_ms"] == pytest.approx(7 * 2.0 + 3 * 4.0 + 4 * 2.0)


def test_ch13_2_figure_generators(tmp_path: Path) -> None:
    """Verify all three Chapter 13.2 300-DPI figures are generated successfully."""
    f4 = generate_ch13_04_switch_context_assembly_flow(tmp_path / "fig13_04.png")
    f5 = generate_ch13_05_stack_alignment_column13_1(tmp_path / "fig13_05.png")
    f6 = generate_ch13_06_day13a_coop_pingpong_framebuffer(tmp_path / "fig13_06.png")
    for p in (f4, f5, f6):
        assert p.exists()
        assert p.stat().st_size > 20_000

"""Unit tests for Chapter 12.1: Locating ACPI FADT via XSDT (osbook_day12a)."""

import json
import re
import subprocess
from pathlib import Path

import numpy as np
import pytest

from common import (
    AcpiSignatureCatalog,
    AcpiTableArenaSim,
    Chapter12_1DiffCatalog,
    DescriptionHeaderLayoutAnalyzer,
    DescriptionHeaderSim,
    FADTLayoutAnalyzer,
    FADTSim,
    MikanOSDay12aSim,
    XSDTSim,
    generate_ch12_01_acpi_pointer_chain_and_xsdt_layout,
    generate_ch12_02_fadt_276byte_layout_and_flags,
    generate_ch12_03_xsdt_scan_trace_and_day12a_faults,
)


def test_osbook_day12a_diff_and_signature_catalog() -> None:
    """Verify exact osbook_day11e -> osbook_day12a diff counts and signature gaps."""
    summary = Chapter12_1DiffCatalog.summary()
    assert summary == {
        "files_changed": 2,
        "total_added": 85,
        "total_deleted": 0,
        "net_delta": 85,
    }
    deltas = {d["file"]: d for d in Chapter12_1DiffCatalog.FILE_DELTAS}
    assert deltas["kernel/acpi.hpp"]["added"] == 38
    assert deltas["kernel/acpi.cpp"]["added"] == 47

    sig_by_struct = {t["struct_name"]: t["signature"] for t in AcpiSignatureCatalog.TABLES}
    assert sig_by_struct["FADT"] == "FACP"
    assert sig_by_struct["MADT"] == "APIC"
    assert sig_by_struct["XSDT"] == "XSDT"


def test_description_header_36byte_layout_and_validation() -> None:
    """Verify 36B DescriptionHeader layout, variable-length checksum, and fault cases."""
    layout = DescriptionHeaderLayoutAnalyzer.summary()
    assert layout["header_size"] == 36
    assert layout["packed_align"] == 1
    assert layout["xsdt_first_entry_offset"] == 36
    assert layout["xsdt_offset_mod_8"] == 4
    assert layout["unpacked_xsdt_first_entry_offset"] == 40
    assert layout["unpacked_padding_bytes"] == 4
    assert sum(f["size"] for f in layout["fields"]) == 36

    raw = DescriptionHeaderSim.build_table(b"MCFG", payload=b"\x01\x02\x03\x04", revision=1)
    assert len(raw) == 40
    res_ok = DescriptionHeaderSim.is_valid(raw, b"MCFG")
    assert res_ok["valid"] is True
    assert res_ok["sum"] == 0
    assert res_ok["length"] == 40

    # Wrong signature
    res_wrong = DescriptionHeaderSim.is_valid(raw, b"FACP")
    assert res_wrong["valid"] is False
    assert res_wrong["sig_ok"] is False

    # NUL-terminated truncated signature check
    bad_sig = bytearray(raw)
    bad_sig[3] = 0
    assert DescriptionHeaderSim.is_valid(bad_sig, b"MCFG")["sig_ok"] is False

    # Corrupted payload byte breaks variable-length checksum
    bad_sum = bytearray(raw)
    bad_sum[38] ^= 0x01
    res_bad_sum = DescriptionHeaderSim.is_valid(bad_sum, b"MCFG")
    assert res_bad_sum["valid"] is False
    assert res_bad_sum["sig_ok"] is True
    assert res_bad_sum["sum_ok"] is False
    assert res_bad_sum["sum"] != 0

    with pytest.raises(ValueError, match="4 bytes"):
        DescriptionHeaderSim.build_table(b"BAD")


def test_xsdt_count_and_unaligned_offset_math() -> None:
    """Verify XSDT::Count() = (length - 36)/8 and offset 36 + 8*i unaligned indexing."""
    addrs = [0x07FE_3000, 0x07FE_4000, 0x07FE_5000, 0x07FE_6000]
    xsdt = XSDTSim.build_valid(addrs)
    assert xsdt.header_fields()["length"] == 36 + 4 * 8
    assert xsdt.count() == 4
    assert xsdt.entries() == addrs
    assert xsdt.is_valid()["valid"] is True

    for i, expected in enumerate(addrs):
        off = XSDTSim.entry_offset(i)
        assert off == 36 + i * 8
        assert off % 8 == 4  # Never 8-byte aligned!
        assert xsdt.entry_address(i) == expected

    empty_xsdt = XSDTSim.build_valid([])
    assert empty_xsdt.count() == 0
    assert empty_xsdt.is_valid()["valid"] is True

    with pytest.raises(IndexError):
        xsdt.entry_address(4)


def test_fadt_276byte_layout_and_tmr_val_ext_flag() -> None:
    """Verify 276B FADT offsets (pm_tmr_blk @ 76, flags @ 112) and Bit 8 decoding."""
    f_summary = FADTLayoutAnalyzer.summary()
    assert f_summary["total_size"] == 276
    assert f_summary["offset_pm_tmr_blk"] == 76
    assert f_summary["offset_flags"] == 112
    assert f_summary["tmr_val_ext_bit"] == 8
    assert sum(b["size"] for b in f_summary["blocks"]) == 276

    f24 = FADTSim.build_valid(pm_tmr_blk=0x0608, pm_timer_32bit=False)
    assert len(f24.raw) == 276
    assert f24.pm_tmr_blk == 0x0608
    assert f24.is_pm_timer_32bit() is False
    assert f24.pm_timer_bits() == 24
    assert 4.68 < f24.wrap_around_seconds() < 4.69
    assert f24.is_valid(b"FACP")["valid"] is True
    assert f24.is_valid(b"FADT")["valid"] is False

    f32 = FADTSim.build_valid(pm_tmr_blk=0x1808, pm_timer_32bit=True)
    assert f32.pm_tmr_blk == 0x1808
    assert f32.is_pm_timer_32bit() is True
    assert f32.pm_timer_bits() == 32
    assert 1199.0 < f32.wrap_around_seconds() < 1201.0

    with pytest.raises(ValueError, match="276 bytes"):
        FADTSim(bytearray(100))


def test_day12a_end_to_end_scan_and_fault_injections() -> None:
    """Verify acpi::Initialize(rsdp) normal scan, early break, and all 6 fault cases."""
    # 0. Normal boot: [APIC, MCFG, FACP, HPET] -> breaks at index 2 (HPET not scanned)
    arena_ok = AcpiTableArenaSim(pm_tmr_blk=0x0608, pm_timer_32bit=False)
    rep_ok = MikanOSDay12aSim(arena_ok).run()
    assert rep_ok["boot_ok"] is True
    assert rep_ok["fadt_addr"] == arena_ok.addrs["FACP"]
    assert rep_ok["pm_tmr_blk"] == 0x0608
    assert rep_ok["pm_timer_bits"] == 24
    assert len(rep_ok["scan_trace"]) == 3
    assert [s["signature"] for s in rep_ok["scan_trace"]] == ["APIC", "MCFG", "FACP"]
    assert rep_ok["debug_logs"] == ["invalid signature: APIC", "invalid signature: MCFG"]

    # 1. Fault: RSDP checksum corrupted
    a_rsdp = AcpiTableArenaSim()
    a_rsdp.rsdp.raw[25] ^= 0x10
    r_rsdp = MikanOSDay12aSim(a_rsdp).run()
    assert r_rsdp["boot_ok"] is False and r_rsdp["error_log"] == "RSDP is not valid"

    # 2. Fault: XSDT wrong signature ("RSDT")
    a_xsig = AcpiTableArenaSim()
    xsdt_buf = a_xsig.tables[a_xsig.addrs["XSDT"]]
    xsdt_buf[0:4] = b"RSDT"
    s = int(np.sum(np.frombuffer(xsdt_buf, dtype=np.uint8))) & 0xFF
    xsdt_buf[9] = (xsdt_buf[9] - s) & 0xFF
    r_xsig = MikanOSDay12aSim(a_xsig).run()
    assert r_xsig["boot_ok"] is False and r_xsig["error_log"] == "XSDT is not valid"

    # 3. Fault: XSDT checksum corrupted
    a_xsum = AcpiTableArenaSim()
    a_xsum.tables[a_xsum.addrs["XSDT"]][40] ^= 0x01
    r_xsum = MikanOSDay12aSim(a_xsum).run()
    assert r_xsum["boot_ok"] is False and r_xsum["error_log"] == "XSDT is not valid"

    # 4. Fault: Mistaken signature "FADT" instead of "FACP"
    r_fadt_sig = MikanOSDay12aSim(AcpiTableArenaSim(fadt_signature=b"FADT")).run()
    assert r_fadt_sig["boot_ok"] is False
    assert r_fadt_sig["error_log"] == "FADT is not found"
    assert len(r_fadt_sig["scan_trace"]) == 4

    # 5. Fault: "FACP" table checksum corrupted
    a_fsum = AcpiTableArenaSim()
    a_fsum.tables[a_fsum.addrs["FACP"]][76] ^= 0x04
    r_fsum = MikanOSDay12aSim(a_fsum).run()
    assert r_fsum["boot_ok"] is False
    assert r_fsum["error_log"] == "FADT is not found"
    assert len(r_fsum["scan_trace"]) == 4


def test_ch12_1_figure_generation() -> None:
    """Verify all three Chapter 12.1 high-DPI figures are generated cleanly."""
    paths = [
        generate_ch12_01_acpi_pointer_chain_and_xsdt_layout(),
        generate_ch12_02_fadt_276byte_layout_and_flags(),
        generate_ch12_03_xsdt_scan_trace_and_day12a_faults(),
    ]
    for p in paths:
        path = Path(p)
        assert path.exists(), f"Missing generated figure: {path}"
        assert path.stat().st_size > 50_000, f"Figure unexpectedly small: {path}"


def test_ch12_1_cpp_source_and_cmake_registration() -> None:
    """Verify Chapter 12.1 C++20 verification source and CMakeLists.txt target registration."""
    cpp_path = Path("src/ch12/os_chapter12_fadt.cpp")
    cmake_path = Path("CMakeLists.txt")
    assert cpp_path.is_file()
    assert cmake_path.is_file()

    cpp_text = cpp_path.read_text(encoding="utf-8")
    cmake_text = cmake_path.read_text(encoding="utf-8")
    assert "ch12_locating_acpi_fadt" in cmake_text
    assert "src/ch12/os_chapter12_fadt.cpp" in cmake_text

    static_asserts = re.findall(r"static_assert\([^;]+\);", cpp_text)
    assert len(static_asserts) >= 20
    assert "LoadUnalignedU64" in cpp_text
    assert "VerifyInitializeAcpiAndFaultInjections" in cpp_text


def test_ch12_1_cpp_executable() -> None:
    """Verify C++20 standalone executable runs and passes all assertions."""
    exe_path = Path("build/bin/ch12_locating_acpi_fadt")
    if not exe_path.exists():
        subprocess.run(
            ["cmake", "--build", "build", "--target", "ch12_locating_acpi_fadt"],
            check=True,
        )
    result = subprocess.run([str(exe_path)], capture_output=True, text=True, check=True)
    assert result.returncode == 0
    assert "All C++20 Chapter 12.1 Assertions PASSED Successfully!" in result.stdout


def test_ch12_1_notebook_structure_and_error_free() -> None:
    """Verify Section 12.1 notebook exists, is valid JSON, and has zero execution errors."""
    nb_path = Path("12/12.1_Locating_ACPI_FADT.ipynb")
    assert nb_path.is_file(), f"Notebook {nb_path} does not exist yet"

    with open(nb_path, "r", encoding="utf-8") as f:
        nb_data = json.load(f)

    assert len(nb_data["cells"]) >= 12
    for idx, cell in enumerate(nb_data["cells"]):
        if cell["cell_type"] == "code":
            assert cell.get("execution_count") is not None, f"Cell {idx} has not been executed"
            for output in cell.get("outputs", []):
                assert output.get("output_type") != "error", (
                    f"Execution error in cell {idx}: {output.get('ename')}: {output.get('evalue')}"
                )

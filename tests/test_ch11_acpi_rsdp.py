"""Unit tests for Chapter 11.5: ACPI PM Timer & RSDP Validation (osbook_day11e)."""

import json
import subprocess
from pathlib import Path

import pytest

from common import (
    Chapter11_5DiffCatalog,
    EFI_ACPI_10_TABLE_GUID,
    EFI_ACPI_20_TABLE_GUID,
    HardwareTimerCatalog,
    MikanOSDay11eSim,
    RSDPLayoutAnalyzer,
    RSDPSim,
    UefiConfigTableSim,
    generate_ch11_13_acpi_motivation_and_uefi_config_table,
    generate_ch11_14_rsdp_36byte_layout_and_packed_diff,
    generate_ch11_15_rsdp_checksum_validation_and_faults,
)


def test_osbook_day11e_diff_catalog() -> None:
    """Verify exact osbook_day11d -> osbook_day11e diff line counts across 8 files."""
    summary = Chapter11_5DiffCatalog.summary()
    assert summary["files_changed"] == 8
    assert summary["total_added"] == 115
    assert summary["total_deleted"] == 18
    assert summary["net_delta"] == 97
    files = {d["file"]: d for d in Chapter11_5DiffCatalog.FILE_DELTAS}
    assert files["MikanLoaderPkg/Loader.inf"]["added"] == 3
    assert files["MikanLoaderPkg/Main.c"]["added"] == 14
    assert files["MikanLoaderPkg/Main.c"]["deleted"] == 2
    assert files["kernel/acpi.hpp"]["added"] == 29
    assert files["kernel/acpi.cpp"]["added"] == 60
    assert files["kernel/main.cpp"]["added"] == 8
    assert files["kernel/main.cpp"]["deleted"] == 5


def test_hardware_timer_catalog_and_pm_metrics() -> None:
    """Verify heterogeneous LAPIC duration math and 3.579545 MHz ACPI PM Timer metrics."""
    rows = HardwareTimerCatalog.lapic_100_ticks_wall_seconds()
    assert len(rows) == 3
    qemu_row, legacy_row, crystal_row = rows
    assert 1.67 < qemu_row["ticks_100_seconds"] < 1.68
    assert 16.77 < legacy_row["ticks_100_seconds"] < 16.78
    assert 69.90 < crystal_row["ticks_100_seconds"] < 69.91
    assert crystal_row["ticks_100_seconds"] / qemu_row["ticks_100_seconds"] > 41.6

    pm = HardwareTimerCatalog.acpi_pm_timing_metrics()
    assert pm["freq_hz"] == 3_579_545.0
    assert 357_954.0 < pm["ticks_per_100ms"] < 357_955.0
    assert 4.68 < pm["wrap_24bit_seconds"] < 4.69

    with pytest.raises(ValueError, match="positive"):
        HardwareTimerCatalog.lapic_100_ticks_wall_seconds(initial_count=0)
    with pytest.raises(ValueError, match="positive"):
        HardwareTimerCatalog.lapic_100_ticks_wall_seconds((("Bad", 0),))


def test_uefi_configuration_table_guid_scan() -> None:
    """Verify gEfiAcpiTableGuid matching and isolation from gEfiAcpi10TableGuid."""
    assert EFI_ACPI_20_TABLE_GUID.to_uuid_str() == "8868e871-e4f1-11d3-bc22-0080c73c8881"
    assert EFI_ACPI_10_TABLE_GUID.to_uuid_str() == "eb9d2d30-2d88-11d3-9a16-0090273fc14d"

    cfg = UefiConfigTableSim()
    found = cfg.find_acpi_table(EFI_ACPI_20_TABLE_GUID)
    assert found["found"] is True
    assert found["acpi_table_addr"] == 0x07FE_0000
    assert found["steps_checked"] == 3

    cfg_v1_only = UefiConfigTableSim([(EFI_ACPI_10_TABLE_GUID, 0x000F_5B10)])
    missing = cfg_v1_only.find_acpi_table(EFI_ACPI_20_TABLE_GUID)
    assert missing["found"] is False
    assert missing["acpi_table_addr"] is None


def test_rsdp_36byte_layout_and_packed_analysis() -> None:
    """Verify 36B packed RSDP fields vs 40B unpacked padding and XSDT offset-36 trap."""
    summary = RSDPLayoutAnalyzer.summary()
    assert summary["packed_size"] == 36
    assert summary["packed_align"] == 1
    assert summary["unpacked_size"] == 40
    assert summary["unpacked_align"] == 8
    assert summary["tail_padding_if_unpacked"] == 4
    assert summary["xsdt_first_entry_offset"] == 36
    assert sum(f["size"] for f in summary["fields"]) == 36

    with pytest.raises(ValueError, match="36 bytes"):
        RSDPSim(bytearray(35))
    with pytest.raises(ValueError, match="6 bytes"):
        RSDPSim.build_valid(oem_id=b"SHORT")


def test_rsdp_checksum_math_and_fault_injections() -> None:
    """Verify 20B/36B mod-256 checksums, cumulative trace, and all fault injections."""
    rsdp = RSDPSim.build_valid(
        oem_id=b"BOCHS ",
        rsdt_address=0x07FE_1000,
        xsdt_address=0x0000_0000_07FE_2000,
    )
    res = rsdp.is_valid()
    assert res["valid"] is True
    assert res["sum20"] == 0
    assert res["sum36"] == 0
    assert (sum(rsdp.raw[20:36]) & 0xFF) == 0

    trace = rsdp.cumulative_mod256_trace()
    assert len(trace) == 36
    assert int(trace[19]) == 0
    assert int(trace[35]) == 0

    # Fault 1: NUL instead of trailing space in "RSD PTR "
    c_sig = rsdp.clone()
    c_sig.raw[7] = 0
    r_sig = c_sig.is_valid()
    assert r_sig["valid"] is False and r_sig["sig_ok"] is False

    # Fault 2: ACPI 1.0 revision == 0
    c_rev = RSDPSim.build_valid(revision=0)
    r_rev = c_rev.is_valid()
    assert r_rev["valid"] is False and r_rev["rev_ok"] is False

    # Fault 3: Corruption in bytes [0..19]
    c_20 = rsdp.clone()
    c_20.raw[11] ^= 0x01
    r_20 = c_20.is_valid()
    assert r_20["valid"] is False and r_20["sum20_ok"] is False

    # Fault 4: Corruption in bytes [20..35] -> passes 20B, caught by 36B
    c_36 = rsdp.clone()
    c_36.raw[25] ^= 0x10
    r_36 = c_36.is_valid()
    assert r_36["valid"] is False and r_36["sum20_ok"] is True and r_36["sum36_ok"] is False

    # Fault 5: Compensating +1/-1 collision evades additive checksum
    c_comp = rsdp.clone()
    c_comp.raw[9] = (c_comp.raw[9] + 1) & 0xFF
    c_comp.raw[16] = (c_comp.raw[16] - 1) & 0xFF
    assert c_comp.is_valid()["valid"] is True


def test_day11e_end_to_end_boot_simulation() -> None:
    """Verify MikanOSDay11eSim success and failure halt branches."""
    ok_rep = MikanOSDay11eSim().run(total_ticks=720)
    assert ok_rep["boot_ok"] is True
    assert ok_rep["day11d_sim"]["final_tick"] == 720

    bad = RSDPSim.build_valid()
    bad.raw[25] ^= 0x10
    ng_rep = MikanOSDay11eSim(rsdp=bad).run(total_ticks=720)
    assert ng_rep["boot_ok"] is False
    assert ng_rep["halted_at"] == "acpi::Initialize -> exit(1)"

    missing_cfg = UefiConfigTableSim([(EFI_ACPI_10_TABLE_GUID, 0x000F_5B10)])
    miss_rep = MikanOSDay11eSim(config_table=missing_cfg).run(total_ticks=720)
    assert miss_rep["boot_ok"] is False
    assert miss_rep["halted_at"] == "UEFI_LOOKUP_MISSING"

    with pytest.raises(ValueError, match="positive"):
        MikanOSDay11eSim().run(total_ticks=0)


def test_ch11_5_figure_generation() -> None:
    """Verify all three Chapter 11.5 high-DPI figures are generated cleanly."""
    paths = [
        generate_ch11_13_acpi_motivation_and_uefi_config_table(),
        generate_ch11_14_rsdp_36byte_layout_and_packed_diff(),
        generate_ch11_15_rsdp_checksum_validation_and_faults(),
    ]
    for p in paths:
        path = Path(p)
        assert path.exists(), f"Missing generated figure: {path}"
        assert path.stat().st_size > 50_000, f"Figure unexpectedly small: {path}"


def test_ch11_5_cpp_executable() -> None:
    """Verify C++20 standalone executable builds and passes all assertions."""
    exe_path = Path("build/bin/ch11_acpi_rsdp")
    if not exe_path.exists():
        subprocess.run(
            ["cmake", "--build", "build", "--target", "ch11_acpi_rsdp"], check=True
        )
    result = subprocess.run([str(exe_path)], capture_output=True, text=True, check=True)
    assert result.returncode == 0
    assert "All C++20 Chapter 11.5 Assertions PASSED Successfully!" in result.stdout


def test_ch11_5_notebook_structure_and_error_free() -> None:
    """Verify Section 11.5 notebook exists, is valid JSON, and has zero execution errors."""
    nb_path = Path("11/11.5_ACPI_Tables_and_RSDP_Validation.ipynb")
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

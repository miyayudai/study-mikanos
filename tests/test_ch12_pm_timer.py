"""Unit tests for Chapter 12.2: Calibrating LAPIC Timer with ACPI PM Timer (osbook_day12b)."""

import json
import math
import re
import subprocess
from pathlib import Path

import pytest

from common import (
    Chapter12_2DiffCatalog,
    LAPICCalibratorSim,
    MikanOSDay12bSim,
    PMTimerHardwareSim,
    WaitMillisecondsSim,
    generate_ch12_04_pm_timer_architecture_and_24bit_wrap,
    generate_ch12_05_lapic_calibration_and_freq_normalization,
    generate_ch12_06_day12b_wallclock_boot_and_console_sim,
)


def test_osbook_day12b_diff_catalog() -> None:
    """Verify exact osbook_day12a -> osbook_day12b diff counts across all 7 files."""
    summary = Chapter12_2DiffCatalog.summary()
    assert summary == {
        "files_changed": 7,
        "kernel_files_changed": 5,
        "total_added": 40,
        "total_deleted": 23,
        "net_delta": 17,
    }
    deltas = {d["file"]: d for d in Chapter12_2DiffCatalog.FILE_DELTAS}
    assert deltas["kernel/acpi.hpp"]["added"] == 4
    assert deltas["kernel/acpi.hpp"]["deleted"] == 4
    assert deltas["kernel/acpi.cpp"]["added"] == 17
    assert deltas["kernel/acpi.cpp"]["deleted"] == 10
    assert deltas["kernel/timer.hpp"]["added"] == 4
    assert deltas["kernel/timer.cpp"]["added"] == 15
    assert deltas["kernel/timer.cpp"]["deleted"] == 1


def test_pm_timer_hardware_specs_and_quantization() -> None:
    """Verify 3.579545 MHz NTSC clock origin, 24/32-bit wrap periods, and 100ms quantization."""
    hw24 = PMTimerHardwareSim(pm_timer_32bit=False)
    hw32 = PMTimerHardwareSim(pm_timer_32bit=True)

    assert hw24.ACPI_PM_FREQ_HZ == 3_579_545
    assert abs((hw24.NTSC_NUMERATOR_HZ / hw24.NTSC_DENOMINATOR) - hw24.ACPI_PM_FREQ_HZ) < 1.0
    assert hw24.bit_width == 24 and hw24.counter_mask == 0x00FF_FFFF
    assert hw32.bit_width == 32 and hw32.counter_mask == 0xFFFF_FFFF
    assert 4.686 < hw24.wrap_period_seconds() < 4.688
    assert 1199.0 < hw32.wrap_period_seconds() < 1200.5

    q100 = PMTimerHardwareSim.quantization_metrics(100)
    assert q100["int_ticks"] == 357_954
    assert math.isclose(float(q100["exact_ticks"]), 357_954.5, rel_tol=1e-12)
    assert -0.2 < float(q100["error_us"]) < -0.1
    assert abs(float(q100["relative_error_ppm"])) < 2.0


def test_wait_milliseconds_normal_wrap_and_faults() -> None:
    """Verify WaitMilliseconds normal, 24b wrap, 32b wrap, boundary, and fault modes."""
    # 1. 24-bit without wrap
    res_no_wrap = WaitMillisecondsSim.run(
        PMTimerHardwareSim(pm_timer_32bit=False, initial_counter=0x0010_0000),
        msec=100,
    )
    assert res_no_wrap["fault_mode"] == "OK"
    assert res_no_wrap["wrapped"] is False
    assert res_no_wrap["phase_a_polls"] == 0
    assert res_no_wrap["elapsed_pm_ticks"] == 357_954
    assert res_no_wrap["end"] == 0x0010_0000 + 357_954

    # 2. 24-bit WITH wrap around 0x00FFFFFF -> 0x000000
    res_wrap24 = WaitMillisecondsSim.run(
        PMTimerHardwareSim(pm_timer_32bit=False, initial_counter=0x00FF_0000),
        msec=100,
    )
    assert res_wrap24["fault_mode"] == "OK"
    assert res_wrap24["wrapped"] is True
    assert res_wrap24["end"] == ((0x00FF_0000 + 357_954) & 0x00FF_FFFF)
    assert res_wrap24["phase_a_polls"] == 65_536
    assert res_wrap24["phase_b_polls"] == 292_418
    assert res_wrap24["elapsed_pm_ticks"] == 357_954

    # 3. 24-bit boundary start == 0x00FFFFFF
    res_edge = WaitMillisecondsSim.run(
        PMTimerHardwareSim(pm_timer_32bit=False, initial_counter=0x00FF_FFFF),
        msec=100,
    )
    assert res_edge["fault_mode"] == "OK"
    assert res_edge["wrapped"] is True
    assert res_edge["phase_a_polls"] == 1
    assert res_edge["elapsed_pm_ticks"] == 357_954

    # 4. 32-bit WITH wrap around 0xFFFFFFFF -> 0x00000000
    res_wrap32 = WaitMillisecondsSim.run(
        PMTimerHardwareSim(pm_timer_32bit=True, initial_counter=0xFFFF_0000),
        msec=100,
    )
    assert res_wrap32["fault_mode"] == "OK"
    assert res_wrap32["wrapped"] is True
    assert res_wrap32["elapsed_pm_ticks"] == 357_954

    # 5. Fault injection: missing 24-bit mask -> infinite loop hang
    res_hang = WaitMillisecondsSim.run(
        PMTimerHardwareSim(pm_timer_32bit=False, initial_counter=0x00FF_0000),
        msec=100,
        simulate_bug_no_24bit_mask=True,
        max_polls=450_000,
    )
    assert res_hang["fault_mode"] == "HANG_MISSING_24BIT_MASK"
    assert res_hang["end"] == 0x0104_7642

    # 6. Fault injection: missing wrap guard -> instant 0-tick exit
    res_zero = WaitMillisecondsSim.run(
        PMTimerHardwareSim(pm_timer_32bit=False, initial_counter=0x00FF_0000),
        msec=100,
        simulate_bug_no_wrap_guard=True,
    )
    assert res_zero["fault_mode"] == "ZERO_WAIT_MISSING_WRAP_GUARD"
    assert res_zero["elapsed_pm_ticks"] == 1  # single Phase-B check exits immediately

    # 7. Edge case: msec > 4686ms exceeds 24-bit single wrap period (waits only ~313ms!)
    res_over = WaitMillisecondsSim.run(
        PMTimerHardwareSim(pm_timer_32bit=False, initial_counter=0x0010_0000),
        msec=5000,
        max_polls=2_000_000,
    )
    assert res_over["fault_mode"] == "EXCEEDED_MAX_PERIOD"
    assert 312.5 < res_over["actual_wait_ms"] < 313.5


def test_lapic_calibration_multi_environment_normalization() -> None:
    """Verify LAPIC calibration normalizes 24MHz..1GHz buses to exact 10.00ms/tick (100Hz)."""
    envs = MikanOSDay12bSim.compare_environments()
    assert len(envs) == 4

    # day12a drifted by 41.67x between 24MHz (699.05ms) and 1GHz (16.78ms)
    ratio_12a = envs[0]["day12a_tick_ms"] / envs[-1]["day12a_tick_ms"]
    assert 41.6 < ratio_12a < 41.7

    for row in envs:
        assert abs(row["day12b_tick_ms"] - 10.0) < 1e-3
        assert abs(row["day12b_timer200_s"] - 2.0) < 1e-3
        assert abs(row["day12b_timer600_s"] - 6.0) < 1e-3
        assert row["initial_count_day12b"] == row["lapic_timer_freq"] // 100

    # Fault: 32-bit multiplication overflow when elapsed * 10 > 2^32 (hypothetical 5 GHz bus)
    cal_safe = LAPICCalibratorSim.calibrate(bus_freq_hz=5_000_000_000, simulate_32bit_mul_overflow=False)
    cal_wrap = LAPICCalibratorSim.calibrate(bus_freq_hz=5_000_000_000, simulate_32bit_mul_overflow=True)
    assert abs(cal_safe["tick_period_ms_day12b"] - 10.0) < 1e-3
    assert cal_wrap["lapic_timer_freq"] < 1_000_000_000  # corrupted by 32-bit wrap


def test_day12b_end_to_end_boot_simulation() -> None:
    """Verify day12b end-to-end simulation synchronizes Timer(200,2) and Timer(600,-1) to wall clock."""
    sim_ok = MikanOSDay12bSim(bus_freq_hz=1_000_000_000, pm_timer_32bit=False).run(total_ticks=620)
    assert sim_ok["acpi_ok"] is True
    assert sim_ok["pm_tmr_blk"] == 0x0608
    assert sim_ok["pm_timer_bits"] == 24
    assert sim_ok["displayed_str"] == "0000000620"
    assert abs(sim_ok["total_wall_seconds"] - 6.2) < 1e-3

    events = sim_ok["events"]
    assert [(e["msg_timeout"], e["msg_value"]) for e in events] == [
        (200, 2),
        (300, 3),
        (400, 4),
        (500, 5),
        (600, -1),
        (600, 6),
    ]
    assert abs(events[0]["wall_seconds"] - 2.0) < 1e-3
    assert abs(events[-1]["wall_seconds"] - 6.0) < 1e-3


def test_ch12_2_figure_generation() -> None:
    """Verify all three Chapter 12.2 high-DPI figures are generated cleanly."""
    paths = [
        generate_ch12_04_pm_timer_architecture_and_24bit_wrap(),
        generate_ch12_05_lapic_calibration_and_freq_normalization(),
        generate_ch12_06_day12b_wallclock_boot_and_console_sim(),
    ]
    for p in paths:
        path = Path(p)
        assert path.exists(), f"Missing generated figure: {path}"
        assert path.stat().st_size > 50_000, f"Figure unexpectedly small: {path}"


def test_ch12_2_cpp_source_and_cmake_registration() -> None:
    """Verify Chapter 12.2 C++20 verification source and CMakeLists.txt target registration."""
    cpp_path = Path("src/ch12/os_chapter12_pm_timer.cpp")
    cmake_path = Path("CMakeLists.txt")
    assert cpp_path.is_file()
    assert cmake_path.is_file()

    cpp_text = cpp_path.read_text(encoding="utf-8")
    cmake_text = cmake_path.read_text(encoding="utf-8")
    assert "ch12_calibrating_lapic_timer" in cmake_text
    assert "src/ch12/os_chapter12_pm_timer.cpp" in cmake_text

    static_asserts = re.findall(r"static_assert\([^;]+\);", cpp_text)
    assert len(static_asserts) >= 20
    assert "WaitMilliseconds" in cpp_text
    assert "InitializeLAPICTimer" in cpp_text


def test_ch12_2_cpp_executable() -> None:
    """Verify C++20 standalone executable runs and passes all assertions."""
    exe_path = Path("build/bin/ch12_calibrating_lapic_timer")
    if not exe_path.exists():
        subprocess.run(
            ["cmake", "--build", "build", "--target", "ch12_calibrating_lapic_timer"],
            check=True,
        )
    result = subprocess.run([str(exe_path)], capture_output=True, text=True, check=True)
    assert result.returncode == 0
    assert "All C++20 Chapter 12.2 Assertions PASSED Successfully!" in result.stdout


def test_ch12_2_notebook_structure_and_error_free() -> None:
    """Verify Section 12.2 notebook exists, is valid JSON, and has zero execution errors."""
    nb_path = Path("12/12.2_Calibrating_LAPIC_Timer_with_ACPI_PM.ipynb")
    assert nb_path.is_file(), f"Notebook {nb_path} does not exist yet"

    with open(nb_path, "r", encoding="utf-8") as f:
        nb_data = json.load(f)

    assert len(nb_data["cells"]) >= 11
    for idx, cell in enumerate(nb_data["cells"]):
        if cell["cell_type"] == "code":
            assert cell.get("execution_count") is not None, f"Cell {idx} has not been executed"
            for output in cell.get("outputs", []):
                assert output.get("output_type") != "error", (
                    f"Execution error in cell {idx}: {output.get('ename')}: {output.get('evalue')}"
                )

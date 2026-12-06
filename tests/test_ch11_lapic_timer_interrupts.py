"""Unit tests for Chapter 11.2: Local APIC Timer Interrupts (osbook_day11b)."""

import json
import subprocess
from pathlib import Path

import pytest

from common import (
    Chapter11_2DiffCatalog,
    LAPICInterruptControllerSim,
    LVTTimerConfig,
    generate_ch11_04_lapic_lvt_periodic_and_divider_bits,
    generate_ch11_05_lapic_timer_interrupt_e2e_pipeline,
    generate_ch11_06_lapic_periodic_execution_and_console_timeline,
)


def test_osbook_day11b_diff_catalog():
    """Verify exact osbook_day11a -> osbook_day11b diff line counts across 5 files."""
    summary = Chapter11_2DiffCatalog.summary()
    assert summary["files_changed"] == 5
    assert summary["total_added"] == 34
    assert summary["total_deleted"] == 3
    assert summary["net_delta"] == 31
    files = {d["file"]: d for d in Chapter11_2DiffCatalog.FILE_DELTAS}
    assert files["kernel/interrupt.cpp"]["added"] == 14
    assert files["kernel/interrupt.hpp"]["added"] == 3
    assert files["kernel/message.hpp"]["added"] == 1
    assert files["kernel/timer.cpp"]["added"] == 6
    assert files["kernel/timer.cpp"]["deleted"] == 1


def test_lvt_timer_bitfield_and_period_math():
    """Verify LVT Timer bitfields (day11a vs day11b) and countdown period math."""
    cfg_day11a = LVTTimerConfig.from_raw((0b001 << 16) | 32)
    assert cfg_day11a.encode() == 0x00010020
    assert cfg_day11a.masked is True
    assert cfg_day11a.timer_mode == "One-shot"
    assert cfg_day11a.vector == 32

    cfg_day11b = LVTTimerConfig(vector=0x41, masked=False, timer_mode="Periodic")
    assert cfg_day11b.encode() == 0x00020041
    decoded = LVTTimerConfig.from_raw(0x00020041)
    assert decoded == cfg_day11b

    t_1ghz = LVTTimerConfig.period_seconds(0xFFFFFFFF, 0b1011, 1.0e9)
    t_100mhz = LVTTimerConfig.period_seconds(0xFFFFFFFF, 0b1011, 100.0e6)
    t_24mhz = LVTTimerConfig.period_seconds(0xFFFFFFFF, 0b1011, 24.0e6)
    t_div8 = LVTTimerConfig.period_seconds(0xFFFFFFFF, 0b0010, 1.0e9)
    assert t_1ghz == pytest.approx(4.294967295, rel=1e-9)
    assert t_100mhz == pytest.approx(42.94967295, rel=1e-9)
    assert t_24mhz == pytest.approx(178.956970625, rel=1e-9)
    assert t_div8 == pytest.approx(4.294967295 * 8.0, rel=1e-9)

    with pytest.raises(ValueError, match="Invalid timer_mode"):
        LVTTimerConfig(timer_mode="BadMode").encode()
    with pytest.raises(ValueError, match="Vector out of range"):
        LVTTimerConfig(vector=300).encode()
    with pytest.raises(ValueError, match="bus_freq_hz"):
        LVTTimerConfig.period_seconds(100, 0b1011, 0.0)


def test_periodic_interrupt_and_priority_arbitration():
    """Verify periodic auto-reload, 0x41 > 0x40 APIC arbitration, and console output."""
    sim = LAPICInterruptControllerSim()
    sim.initialize_interrupt(bind_queue=True)
    sim.initialize_lapic_timer(initial_count=10, divide_config=0b1011, mode="Periodic")

    # Simultaneous arrival at tick 10: 0x41 (LAPICTimer) must run before 0x40 (XHCI)
    sim.inject_xhci_irq()
    serviced = sim.step_cycles(10)
    assert serviced == ["kLAPICTimer(0x41)", "kXHCI(0x40)"]
    assert sim.current_count == 10  # Automatically reloaded in Periodic mode
    assert sim.isr == set()  # Cleared by EOI

    # Full timeline over 50 steps with 5 periodic ticks and 4 xHCI IRQs
    res = LAPICInterruptControllerSim.simulate_timeline(
        total_steps=50, timer_period_steps=10, xhci_steps=(10, 23, 30, 44), omit_eoi=False
    )
    assert res["timer_msgs"][-1] == 5
    assert res["xhci_msgs"][-1] == 4
    assert res["blocked_by_isr_events"] == 0
    assert res["console_lines"] == ["Welcome to MikanOS!"] + ["Timer interrupt"] * 5


def test_forgotten_eoi_deadlock_and_idt_order_fault():
    """Verify omitting EOI locks ISR[0x41] and unmasking before IDT raises #NP."""
    bad_eoi = LAPICInterruptControllerSim.simulate_timeline(
        total_steps=50, timer_period_steps=10, xhci_steps=(10, 23, 30, 44), omit_eoi=True
    )
    assert bad_eoi["timer_msgs"][-1] == 1  # Freezes after 1st interrupt
    assert bad_eoi["xhci_msgs"][-1] == 0  # Lower-priority xHCI (0x40) is also starved
    assert bad_eoi["isr_locked"][-1] == 1
    assert bad_eoi["blocked_by_isr_events"] >= 1

    # Fault: unmasking timer before InitializeInterrupt
    early_timer = LAPICInterruptControllerSim()
    early_timer.initialize_lapic_timer(initial_count=5, divide_config=0b1011, mode="Periodic")
    early_timer.step_cycles(5)
    assert any("#NP" in f for f in early_timer.faults)

    # Fault: InitializeInterrupt without bound msg_queue
    null_q = LAPICInterruptControllerSim()
    null_q.initialize_interrupt(bind_queue=False)
    null_q.initialize_lapic_timer(initial_count=5, divide_config=0b1011, mode="Periodic")
    null_q.step_cycles(5)
    assert any("Null pointer" in f for f in null_q.faults)


def test_ch11_2_figure_generation():
    """Verify all three Chapter 11.2 high-DPI figures are generated cleanly."""
    paths = [
        generate_ch11_04_lapic_lvt_periodic_and_divider_bits(),
        generate_ch11_05_lapic_timer_interrupt_e2e_pipeline(),
        generate_ch11_06_lapic_periodic_execution_and_console_timeline(),
    ]
    for p in paths:
        path = Path(p)
        assert path.exists(), f"Missing generated figure: {path}"
        assert path.stat().st_size > 50_000, f"Figure unexpectedly small: {path}"


def test_ch11_2_cpp_executable():
    """Verify C++20 standalone executable builds and passes all assertions."""
    exe_path = Path("build/bin/ch11_lapic_timer_interrupts")
    if not exe_path.exists():
        subprocess.run(
            ["cmake", "--build", "build", "--target", "ch11_lapic_timer_interrupts"], check=True
        )
    result = subprocess.run([str(exe_path)], capture_output=True, text=True, check=True)
    assert result.returncode == 0
    assert "All C++20 Chapter 11.2 Assertions PASSED Successfully!" in result.stdout


def test_ch11_2_notebook_structure_and_error_free():
    """Verify Section 11.2 notebook exists, is valid JSON, and has zero execution errors."""
    nb_path = Path("11/11.2_Local_APIC_Timer_Interrupts.ipynb")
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

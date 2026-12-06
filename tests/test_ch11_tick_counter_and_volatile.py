"""Unit tests for Chapter 11.3: Tick Counter & Volatile Keyword (osbook_day11c)."""

import json
import subprocess
from pathlib import Path

import pytest

from common import (
    Chapter11_3DiffCatalog,
    MikanOSDay11cSim,
    TimerManagerSim,
    VolatileOptimizationAnalyzer,
    generate_ch11_07_timer_granularity_and_manager_arch,
    generate_ch11_08_hlt_power_saving_and_tick_timeline,
    generate_ch11_09_volatile_compiler_optimization_and_asm,
)


def test_osbook_day11c_diff_catalog():
    """Verify exact osbook_day11b -> osbook_day11c diff line counts across 5 files."""
    summary = Chapter11_3DiffCatalog.summary()
    assert summary["files_changed"] == 5
    assert summary["total_added"] == 42
    assert summary["total_deleted"] == 16
    assert summary["net_delta"] == 26
    files = {d["file"]: d for d in Chapter11_3DiffCatalog.FILE_DELTAS}
    assert files["kernel/interrupt.cpp"] == {
        "file": "kernel/interrupt.cpp",
        "added": 4,
        "deleted": 5,
        "role": files["kernel/interrupt.cpp"]["role"],
    }
    assert files["kernel/interrupt.hpp"]["added"] == 0
    assert files["kernel/interrupt.hpp"]["deleted"] == 2
    assert files["kernel/main.cpp"]["added"] == 8
    assert files["kernel/main.cpp"]["deleted"] == 8
    assert files["kernel/timer.cpp"]["added"] == 15
    assert files["kernel/timer.cpp"]["deleted"] == 1
    assert files["kernel/timer.hpp"]["added"] == 15
    assert files["kernel/timer.hpp"]["deleted"] == 0


def test_timer_manager_granularity_and_lifespan_math():
    """Verify 0x1000000 granularity (~16.777ms / ~59.6Hz), 256x speedup, and overflow math."""
    tm = TimerManagerSim()
    assert tm.current_tick() == 0
    for _ in range(180):
        tm.lapic_timer_on_interrupt()
    assert tm.current_tick() == 180

    metrics = TimerManagerSim.compute_granularity_metrics(
        initial_count=TimerManagerSim.INITIAL_COUNT_DAY11C,
        divide_config=0b1011,
        bus_freq_hz=1_000_000_000.0,
        irq_overhead_us=2.0,
    )
    assert metrics["period_s"] == pytest.approx(0.016777216, rel=1e-9)
    assert metrics["period_ms"] == pytest.approx(16.777216, rel=1e-9)
    assert metrics["freq_hz"] == pytest.approx(59.604644775390625, rel=1e-9)
    assert metrics["speedup_vs_day11b"] == pytest.approx(255.99999994039536, rel=1e-7)
    assert metrics["cpu_overhead_pct"] < 0.02
    assert metrics["u64_overflow_years"] > 1.0e9

    sweep = TimerManagerSim.sweep_initial_counts()
    assert len(sweep) == 9
    assert sweep[0]["period_ms"] > sweep[-1]["period_ms"]

    with pytest.raises(ValueError, match="initial_count"):
        TimerManagerSim.compute_granularity_metrics(initial_count=0)
    with pytest.raises(ValueError, match="bus_freq_hz"):
        TimerManagerSim.compute_granularity_metrics(bus_freq_hz=0.0)
    with pytest.raises(ValueError, match="irq_overhead_us"):
        TimerManagerSim.compute_granularity_metrics(irq_overhead_us=-1.0)


def test_day11c_event_loop_hlt_and_fault_injection():
    """Verify day11b vs day11c behavior, sti;hlt duty cycle reduction, Lost Wakeup, and null ptr fault."""
    res_11b = MikanOSDay11cSim(use_day11c=False).run_timeline(
        total_steps=60, timer_period_steps=10, xhci_steps=(15, 33), use_hlt=False
    )
    assert res_11b["cpu_duty_cycle_pct"] == pytest.approx(100.0)
    assert res_11b["cpu_hlt_steps"] == 0
    assert len(res_11b["console_lines"]) == 7  # Welcome + 6 Timer interrupt lines

    res_11c = MikanOSDay11cSim(use_day11c=True).run_timeline(
        total_steps=60, timer_period_steps=10, xhci_steps=(15, 33), use_hlt=True, atomic_sti_hlt=True
    )
    assert res_11c["faults"] == []
    assert res_11c["lost_wakeup_occurred"] is False
    assert res_11c["timer_irqs"] == 6
    assert res_11c["xhci_irqs"] == 2
    assert res_11c["tick_series"][-1] == 6
    assert res_11c["displayed_str"] == "0000000006"
    assert res_11c["console_lines"] == ["Welcome to MikanOS!"]
    assert res_11c["cpu_duty_cycle_pct"] < 30.0
    assert res_11c["cpu_hlt_steps"] > res_11c["cpu_active_steps"]

    # Fault 1: Non-atomic sti/hlt triggers Lost Wakeup race
    res_race = MikanOSDay11cSim(use_day11c=True).run_timeline(
        total_steps=20, timer_period_steps=10, xhci_steps=(), use_hlt=True, atomic_sti_hlt=False
    )
    assert res_race["lost_wakeup_occurred"] is True

    # Fault 2: Starting LAPIC timer before allocating TimerManager triggers null dereference
    bad_init = MikanOSDay11cSim(use_day11c=True)
    bad_init.initialize_interrupt()
    bad_init.initialize_lapic_timer(initial_count=5, init_manager_first=False)
    bad_init.step_hardware_tick(5)
    assert any("timer_manager == nullptr" in f for f in bad_init.faults)


def test_volatile_optimization_analyzer():
    """Verify LICM hang vs elided empty loop vs volatile memory reload semantics."""
    # Empty non-volatile loop under -O2 is elided by forward-progress assumption
    elided = VolatileOptimizationAnalyzer.simulate_wait_loop(
        target_tick=5, use_volatile=False, opt_level="-O2", has_side_effect=False
    )
    assert elided["status"] == "elided_zero_wait"
    assert elided["iterations"] == 0

    # Non-volatile loop with side effect under -O2 hoists tick_ read -> infinite loop hang
    hung = VolatileOptimizationAnalyzer.simulate_wait_loop(
        target_tick=5, use_volatile=False, opt_level="-O2", has_side_effect=True, max_iters=30
    )
    assert hung["status"] == "infinite_loop_hang"
    assert hung["escaped"] is False
    assert hung["memory_reads"] == 1
    assert all(v == 0 for v in hung["observed_ticks"])

    # Volatile loop under -O2 reloads from RAM on every iteration and exits cleanly
    ok_o2 = VolatileOptimizationAnalyzer.simulate_wait_loop(
        target_tick=5, use_volatile=True, opt_level="-O2", has_side_effect=True, max_iters=30
    )
    assert ok_o2["status"] == "exited"
    assert ok_o2["escaped"] is True
    assert ok_o2["iterations"] == 20
    assert ok_o2["memory_reads"] == 21

    # Non-volatile under -O0 reloads from RAM (works in debug, breaks in release!)
    ok_o0 = VolatileOptimizationAnalyzer.simulate_wait_loop(
        target_tick=5, use_volatile=False, opt_level="-O0", has_side_effect=True, max_iters=30
    )
    assert ok_o0["status"] == "exited"
    assert ok_o0["escaped"] is True

    matrix = VolatileOptimizationAnalyzer.comparison_matrix()
    assert len(matrix) == 3

    with pytest.raises(ValueError, match="Unsupported opt_level"):
        VolatileOptimizationAnalyzer.simulate_wait_loop(opt_level="-O3")
    with pytest.raises(ValueError, match="target_tick"):
        VolatileOptimizationAnalyzer.simulate_wait_loop(target_tick=0)


def test_ch11_3_figure_generation():
    """Verify all three Chapter 11.3 high-DPI figures are generated cleanly."""
    paths = [
        generate_ch11_07_timer_granularity_and_manager_arch(),
        generate_ch11_08_hlt_power_saving_and_tick_timeline(),
        generate_ch11_09_volatile_compiler_optimization_and_asm(),
    ]
    for p in paths:
        path = Path(p)
        assert path.exists(), f"Missing generated figure: {path}"
        assert path.stat().st_size > 50_000, f"Figure unexpectedly small: {path}"


def test_ch11_3_cpp_executable():
    """Verify C++20 standalone executable builds and passes all assertions."""
    exe_path = Path("build/bin/ch11_tick_counter_and_volatile")
    if not exe_path.exists():
        subprocess.run(
            ["cmake", "--build", "build", "--target", "ch11_tick_counter_and_volatile"], check=True
        )
    result = subprocess.run([str(exe_path)], capture_output=True, text=True, check=True)
    assert result.returncode == 0
    assert "All C++20 Chapter 11.3 Assertions PASSED Successfully!" in result.stdout


def test_ch11_3_notebook_structure_and_error_free():
    """Verify Section 11.3 notebook exists, is valid JSON, and has zero execution errors."""
    nb_path = Path("11/11.3_Tick_Counter_and_Volatile_Keyword.ipynb")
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

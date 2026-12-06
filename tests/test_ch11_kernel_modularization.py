"""Unit tests for Chapter 11.1: Kernel Modularization (osbook_day11a)."""

import json
import subprocess
from pathlib import Path

import pytest

from common import (
    DequeInitPitfallSim,
    KernelModularizationSim,
    RefactoredMouseDesktopSim,
    generate_ch11_01_main_cpp_decomposition_and_metrics,
    generate_ch11_02_initialization_dag_and_memory_lifecycle,
    generate_ch11_03_deque_pitfall_and_mouse_encapsulation,
)


def test_refactor_metrics_and_file_catalog():
    """Verify exact osbook_day10g -> osbook_day11a refactoring line metrics."""
    summary = KernelModularizationSim.total_diff_summary()
    assert summary["files_changed"] == 29
    assert summary["total_added"] == 437
    assert summary["total_deleted"] == 554
    assert summary["net_delta"] == -117
    assert summary["main_before"] == 375
    assert summary["main_after"] == 126
    assert summary["main_reduction_pct"] == 66.4

    by_path = {s.file_path: s for s in KernelModularizationSim.FILE_STATS}
    assert by_path["kernel/queue.hpp"].after_lines == 0
    assert by_path["kernel/queue.hpp"].deleted == 82
    assert by_path["kernel/message.hpp"].before_lines == 0
    assert by_path["kernel/message.hpp"].after_lines == 7
    assert "memory_manager" in by_path["kernel/memory_manager.cpp"].internal_symbols


def test_initialization_dag_canonical_and_fault_injection():
    """Verify 13-stage startup DAG succeeds cleanly and detects dependency violations."""
    ok = KernelModularizationSim.simulate_boot_sequence()
    assert ok.succeeded is True
    assert ok.errors == []
    assert ok.z_order_stack == [
        "DesktopBG (Z=0)",
        "Console (Z=1)",
        "MainWindow (Z=2)",
        "Mouse (Z=3)",
    ]
    assert len(ok.console_writer_history) == 2

    # Fault 1: AllocateMainQueue before InitializeMemoryManager (no sbrk heap yet)
    bad_heap = list(KernelModularizationSim.CANONICAL_BOOT_ORDER)
    bad_heap[4], bad_heap[5] = bad_heap[5], bad_heap[4]
    res_heap = KernelModularizationSim.simulate_boot_sequence(bad_heap)
    assert res_heap.succeeded is False
    assert any("InitializeMemoryManager" in err for err in res_heap.errors)

    # Fault 2: InitializeMouse before InitializeMainWindow -> Z-order inversion warning
    bad_z = list(KernelModularizationSim.CANONICAL_BOOT_ORDER)
    bad_z[10], bad_z[11] = bad_z[11], bad_z[10]
    res_z = KernelModularizationSim.simulate_boot_sequence(bad_z)
    assert res_z.succeeded is True
    assert res_z.z_order_stack == [
        "DesktopBG (Z=0)",
        "Console (Z=1)",
        "Mouse (Z=2)",
        "MainWindow (Z=3)",
    ]
    assert any("Z-order inversion" in w for w in res_z.warnings)

    # Fault 3: Unknown step detection
    bad_step = KernelModularizationSim.simulate_boot_sequence(["UnknownInit"])
    assert bad_step.succeeded is False
    assert any("Unknown initialization step" in err for err in bad_step.errors)


def test_deque_fill_constructor_pitfall():
    """Verify std::deque<Message>(32) creates 32 spurious elements vs empty deque."""
    res_pitfall = DequeInitPitfallSim.simulate(
        "deque_32_pitfall", total_iters=38, real_xhci_irq_iters=(35,)
    )
    assert res_pitfall["initial_size"] == 32
    assert res_pitfall["spurious_process_events_calls"] == 32
    assert res_pitfall["real_trbs_processed"] == 1
    assert res_pitfall["final_size"] == 0
    assert res_pitfall["size_trace"][0] == 32
    assert res_pitfall["size_trace"][32] == 0

    res_empty = DequeInitPitfallSim.simulate(
        "deque_empty", total_iters=38, real_xhci_irq_iters=(35,)
    )
    assert res_empty["initial_size"] == 0
    assert res_empty["spurious_process_events_calls"] == 0
    assert res_empty["real_trbs_processed"] == 1

    res_aq = DequeInitPitfallSim.simulate(
        "array_queue", total_iters=38, real_xhci_irq_iters=(35,)
    )
    assert res_aq["initial_size"] == 0
    assert res_aq["spurious_process_events_calls"] == 0

    with pytest.raises(ValueError, match="Unsupported mode"):
        DequeInitPitfallSim.simulate("invalid_mode")


def test_refactored_mouse_class_and_z_order():
    """Verify refactored Mouse class Z-order and draggable window behavior."""
    sim = RefactoredMouseDesktopSim(320, 200)
    assert sim.shared_refcount_after_init == 1
    assert sim.observer_alive is True
    assert sim.z_order_names() == ["DesktopBG", "Console", "HelloWindow", "MouseCursor"]

    # Click at initial (200, 120) -> hits DesktopBG (non-draggable)
    e_bg = sim.on_interrupt(0x01, 0, 0)
    assert e_bg.hit_layer_name == "DesktopBG"
    assert e_bg.drag_accepted is False
    sim.on_interrupt(0x00, 0, 0)

    # Move onto HelloWindow at (180, 80) and drag (+30, +15)
    sim.on_interrupt(0x00, -20, -40)
    e_press = sim.on_interrupt(0x01, 0, 0)
    assert e_press.hit_layer_name == "HelloWindow"
    assert e_press.drag_accepted is True
    e_drag = sim.on_interrupt(0x01, 30, 15)
    assert e_drag.drag_layer_pos == (160, 71)
    sim.on_interrupt(0x00, 0, 0)


def test_figure_generation_outputs():
    """Verify all three Chapter 11.1 high-DPI PNG figures are generated cleanly."""
    p1 = generate_ch11_01_main_cpp_decomposition_and_metrics()
    p2 = generate_ch11_02_initialization_dag_and_memory_lifecycle()
    p3 = generate_ch11_03_deque_pitfall_and_mouse_encapsulation()

    for p in [p1, p2, p3]:
        path = Path(p)
        assert path.exists(), f"Missing generated figure: {path}"
        assert path.stat().st_size > 50_000, f"Figure too small: {path}"


def test_cpp_executable_execution():
    """Verify C++20 standalone executable builds and passes all assertions."""
    exe_path = Path("build/bin/ch11_kernel_modularization")
    if not exe_path.exists():
        subprocess.run(
            ["cmake", "--build", "build", "--target", "ch11_kernel_modularization"], check=True
        )

    result = subprocess.run([str(exe_path)], capture_output=True, text=True, check=True)
    assert result.returncode == 0
    assert "All C++20 Chapter 11.1 Assertions PASSED Successfully!" in result.stdout
    assert "std::deque<Message>(32) pitfall verified" in result.stdout


def test_notebook_structure_and_error_free_execution():
    """Verify Section 11.1 notebook exists, is valid JSON, and has zero execution errors."""
    nb_path = Path("11/11.1_Kernel_Modularization.ipynb")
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

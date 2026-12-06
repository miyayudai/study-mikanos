"""Tests for Chapter 11 Comprehensive Exercises (Theory, C++20 Verification & Quiz)."""

import json
import subprocess
from pathlib import Path

from common import (
    Chapter11Quiz,
    Chapter11TheoryValidator,
    HardwareTimerCatalog,
    KernelModularizationSim,
    LVTTimerConfig,
    MikanOSDay11cSim,
    MikanOSDay11dSim,
    PriorityQueueTimerManagerSim,
    TimerManagerSim,
    VolatileOptimizationAnalyzer,
    plot_chapter11_exercises_summary,
    plot_chapter11_mastery_radar,
)


def test_chapter11_quiz_structure_and_scoring() -> None:
    """Verify Chapter11Quiz has 10 questions (2 per section 11.1..11.5) and scores accurately."""
    quiz = Chapter11Quiz()
    assert len(quiz.questions) == 10

    section_counts: dict[str, int] = {}
    for q in quiz.questions:
        section_counts[q.section] = section_counts.get(q.section, 0) + 1
    assert section_counts == {f"11.{i}": 2 for i in range(1, 6)}

    perfect = {q.question_id: q.correct_index for q in quiz.questions}
    res_ok = quiz.evaluate(perfect)
    assert res_ok["total_questions"] == 10
    assert res_ok["correct_count"] == 10
    assert res_ok["percentage"] == 100.0
    assert res_ok["passed"] is True
    assert all(rate == 100.0 for rate in res_ok["mastery_rates"].values())

    failing = {q.question_id: (q.correct_index + 1) % len(q.options) for q in quiz.questions}
    res_ng = quiz.evaluate(failing)
    assert res_ng["correct_count"] == 0
    assert res_ng["percentage"] == 0.0
    assert res_ng["passed"] is False


def test_chapter11_validator_modularization_and_deque() -> None:
    """Verify Chapter11TheoryValidator for Section 11.1 modularization, DAG, and deque(32)."""
    summary = KernelModularizationSim.total_diff_summary()
    boot = KernelModularizationSim.simulate_boot_sequence()
    valid = {
        "main_before": summary["main_before"],
        "main_after": summary["main_after"],
        "spurious_with_32": 32,
        "spurious_empty": 0,
        "boot_succeeded": boot.succeeded,
        "z_order_stack": boot.z_order_stack,
    }
    ok, msg = Chapter11TheoryValidator.validate_modularization_and_deque(valid)
    assert ok is True
    assert "正解" in msg

    bad = valid.copy()
    bad["spurious_with_32"] = 0
    ok_bad, msg_bad = Chapter11TheoryValidator.validate_modularization_and_deque(bad)
    assert ok_bad is False
    assert "deque(32)" in msg_bad


def test_chapter11_validator_lapic_timer_mmio() -> None:
    """Verify Chapter11TheoryValidator for Section 11.2 LVT Timer, DCR, IDT, and EOI."""
    valid = {
        "divide_config": 0b1011,
        "initial_count": 0xFFFF_FFFF,
        "bus_freq_hz": 1_000_000_000.0,
        "lvt_timer_raw": LVTTimerConfig(vector=0x41, masked=False, timer_mode="Periodic").encode(),
        "divider_ratio": 1,
        "idt_attr": 0x8E00,
        "priority_class": 4,
        "eoi_addr": 0xFEE0_00B0,
        "period_s": 4.294967295,
    }
    ok, msg = Chapter11TheoryValidator.validate_lapic_timer_mmio(valid)
    assert ok is True
    assert "正解" in msg

    bad = valid.copy()
    bad["lvt_timer_raw"] = 0x00010020
    ok_bad, msg_bad = Chapter11TheoryValidator.validate_lapic_timer_mmio(bad)
    assert ok_bad is False
    assert "lvt_timer" in msg_bad


def test_chapter11_validator_tick_granularity_and_volatile() -> None:
    """Verify Chapter11TheoryValidator for Section 11.3 & Col 11.1 (256x, sti;hlt, volatile)."""
    gran = TimerManagerSim.compute_granularity_metrics()
    hlt_res = MikanOSDay11cSim(use_day11c=True).run_timeline(total_steps=60, use_hlt=True, atomic_sti_hlt=True)
    vol_ok = VolatileOptimizationAnalyzer.simulate_wait_loop(target_tick=5, use_volatile=True, opt_level="-O2")
    nonvol = VolatileOptimizationAnalyzer.simulate_wait_loop(target_tick=5, use_volatile=False, opt_level="-O2")

    valid = {
        "initial_count": TimerManagerSim.INITIAL_COUNT_DAY11C,
        "bus_freq_hz": 1_000_000_000.0,
        "period_ms": gran["period_ms"],
        "freq_hz": gran["freq_hz"],
        "speedup_vs_day11b": gran["speedup_vs_day11b"],
        "init_manager_before_timer": True,
        "volatile_loop_escaped": vol_ok["escaped"],
        "non_volatile_o2_escaped": nonvol["escaped"],
        "hlt_duty_cycle_pct": hlt_res["cpu_duty_cycle_pct"],
    }
    ok, msg = Chapter11TheoryValidator.validate_tick_granularity_and_volatile(valid)
    assert ok is True
    assert "正解" in msg

    bad = valid.copy()
    bad["non_volatile_o2_escaped"] = True
    ok_bad, msg_bad = Chapter11TheoryValidator.validate_tick_granularity_and_volatile(bad)
    assert ok_bad is False
    assert "LICM" in msg_bad


def test_chapter11_validator_priority_queue_and_drift() -> None:
    """Verify Chapter11TheoryValidator for Section 11.4 Min-Heap, sentinel, and zero-drift."""
    sim_nd = MikanOSDay11dSim(use_drift_requeue=False, handler_delay_ticks=3).run(total_ticks=720)
    sim_dr = MikanOSDay11dSim(use_drift_requeue=True, handler_delay_ticks=3).run(total_ticks=720)
    nd_seq = [e["msg_timeout"] for e in sim_nd["events"] if e["msg_value"] > 0]
    dr_seq = [e["msg_timeout"] for e in sim_dr["events"] if e["msg_value"] > 0]

    valid = {
        "sizeof_message": 24,
        "alignof_message": 8,
        "early_less_than_late": False,
        "sentinel_timeout": PriorityQueueTimerManagerSim.SENTINEL_TIMEOUT,
        "requeue_period": 100,
        "start_timeout": 200,
        "n_requeues": 5,
        "handler_delay_ticks": 3,
        "nodrift_last_timeout": nd_seq[5],
        "drifted_last_timeout": dr_seq[5],
        "accumulated_drift_ticks": dr_seq[5] - nd_seq[5],
    }
    ok, msg = Chapter11TheoryValidator.validate_priority_queue_and_drift(valid)
    assert ok is True
    assert "正解" in msg

    bad = valid.copy()
    bad["early_less_than_late"] = True
    ok_bad, msg_bad = Chapter11TheoryValidator.validate_priority_queue_and_drift(bad)
    assert ok_bad is False
    assert "Timer(200) < Timer(600)" in msg_bad


def test_chapter11_validator_acpi_rsdp_and_checksum() -> None:
    """Verify Chapter11TheoryValidator for Section 11.5 ACPI PM timer, RSDP layout, and checksums."""
    pm = HardwareTimerCatalog.acpi_pm_timing_metrics()
    rows = HardwareTimerCatalog.lapic_100_ticks_wall_seconds()
    ratio = rows[2]["ticks_100_seconds"] / rows[0]["ticks_100_seconds"]

    valid = {
        "acpi_pm_freq_hz": pm["freq_hz"],
        "wrap_24bit_seconds": pm["wrap_24bit_seconds"],
        "lapic_env_ratio": ratio,
        "packed_size": 36,
        "unpacked_size": 40,
        "abi_arg_regs": ("RDI", "RSI", "RDX"),
        "valid_sum20": 0,
        "valid_sum36": 0,
    }
    ok, msg = Chapter11TheoryValidator.validate_acpi_rsdp_and_checksum(valid)
    assert ok is True
    assert "正解" in msg

    bad = valid.copy()
    bad["unpacked_size"] = 36
    ok_bad, msg_bad = Chapter11TheoryValidator.validate_acpi_rsdp_and_checksum(bad)
    assert ok_bad is False
    assert "RSDP サイズ" in msg_bad


def test_chapter11_figures_generation(tmp_path: Path) -> None:
    """Verify generation of Chapter 11 exercise summary and 5-axis radar charts."""
    summary_path = tmp_path / "fig11_ex1_exercises_summary.png"
    radar_path = tmp_path / "fig11_ex2_ch11_mastery_radar.png"

    res_sum = plot_chapter11_exercises_summary(summary_path)
    assert res_sum.exists()
    assert res_sum.stat().st_size > 50_000

    quiz = Chapter11Quiz()
    eval_result = quiz.evaluate({q.question_id: q.correct_index for q in quiz.questions})
    res_radar = plot_chapter11_mastery_radar(radar_path, eval_result["mastery_rates"])
    assert res_radar.exists()
    assert res_radar.stat().st_size > 50_000


def test_cpp20_ch11_exercises_binary() -> None:
    """Verify standalone C++20 Chapter 11 exercises binary builds and passes all assertions."""
    repo_root = Path(__file__).resolve().parent.parent
    bin_path = repo_root / "build" / "bin" / "ch11_os_chapter11_exercises"
    if not bin_path.exists():
        subprocess.run(
            ["cmake", "--build", "build", "--target", "ch11_os_chapter11_exercises"],
            check=True,
        )

    res = subprocess.run([str(bin_path), "--test"], capture_output=True, text=True)
    assert res.returncode == 0
    assert "All Chapter 11 exercises verified successfully" in res.stdout


def test_chapter11_notebook_structure_and_error_free_execution() -> None:
    """Verify Chapter 11 Exercises Notebook exists, is valid JSON, and has zero execution errors."""
    nb_path = Path("11/11_Exercises.ipynb")
    assert nb_path.exists(), f"Notebook {nb_path} must exist"

    with open(nb_path, "r", encoding="utf-8") as f:
        nb_data = json.load(f)

    cells = nb_data.get("cells", [])
    assert len(cells) >= 16, f"Notebook should have at least 16 detailed cells, got {len(cells)}"

    first_cell_src = "".join(cells[0].get("source", []))
    assert "google.colab" in first_cell_src.lower()

    for idx, cell in enumerate(cells):
        if cell.get("cell_type") == "code":
            assert cell.get("execution_count") is not None, f"Code cell {idx} must be executed"
            for out in cell.get("outputs", []):
                assert out.get("output_type") != "error", (
                    f"Code cell {idx} failed with error: {out.get('evalue')}"
                )

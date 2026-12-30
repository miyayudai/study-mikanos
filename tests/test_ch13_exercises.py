"""Tests for Chapter 13 Comprehensive Exercises (Theory, C++20 Verification & Quiz)."""

import json
import os
import subprocess
from pathlib import Path

from common import (
    Chapter13Quiz,
    Chapter13TheoryValidator,
    ConcurrentExecutionVerifier,
    Day12fSingleLoopBottleneckAnalyzer,
    Day13aDiffCatalog,
    PreemptiveTimerSchedulerSim,
    SwitchContextCpuSim,
    TaskContextLayoutAnalyzer,
    TaskManagerSimulator,
    TaskStateMachineSim,
    TimeSharingSchedulerMath,
    plot_chapter13_exercises_summary,
    plot_chapter13_mastery_radar,
)


def test_chapter13_quiz_structure_and_scoring() -> None:
    """Verify Chapter13Quiz has 10 questions (2 per section 13.1..13.5) and scores accurately."""
    quiz = Chapter13Quiz()
    assert len(quiz.questions) == 10

    section_counts: dict[str, int] = {}
    correct_indices: set[int] = set()
    for q in quiz.questions:
        section_counts[q.section] = section_counts.get(q.section, 0) + 1
        correct_indices.add(q.correct_index)
    assert section_counts == {f"13.{i}": 2 for i in range(1, 6)}
    assert len(correct_indices) == 4, "Correct answer positions should be balanced across 0..3"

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


def test_chapter13_validator_context_layout_and_timesharing() -> None:
    """Verify Chapter13TheoryValidator for Section 13.1 TaskContext & time-sharing math."""
    hol = Day12fSingleLoopBottleneckAnalyzer.analyze_hol_blocking()
    ts = TimeSharingSchedulerMath.compute_metrics(20.0, 0.005, 3)
    fsm = TaskStateMachineSim()
    invalid_rejected = not fsm.can_transition("Running")

    valid = {
        "sizeof_task_context": TaskContextLayoutAnalyzer.TOTAL_SIZE,
        "fxsave_offset": TaskContextLayoutAnalyzer.FXSAVE_OFFSET,
        "mxcsr_abs_offset": TaskContextLayoutAnalyzer.MXCSR_ABS_OFFSET,
        "init_mxcsr": 0x1F80,
        "init_rflags": 0x0202,
        "efficiency_20ms": ts["efficiency"],
        "max_latency_n3_ms": ts["max_response_latency_ms"],
        "hol_missed_ticks": hol["missed_ticks"],
        "fsm_invalid_rejected": invalid_rejected,
    }
    ok, msg = Chapter13TheoryValidator.validate_context_layout_and_timesharing(valid)
    assert ok is True
    assert "正解" in msg

    bad = valid.copy()
    bad["sizeof_task_context"] = 512
    ok_bad, msg_bad = Chapter13TheoryValidator.validate_context_layout_and_timesharing(bad)
    assert ok_bad is False
    assert "TaskContext" in msg_bad


def test_chapter13_validator_switch_context_and_alignment() -> None:
    """Verify Chapter13TheoryValidator for Section 13.2 + Column 13.1."""
    all_aligned = all(
        SwitchContextCpuSim.analyze_stack_alignment(0x00400000 + off, apply_sub8=True)["movaps_ok"]
        and SwitchContextCpuSim.analyze_stack_alignment(0x00400000 + off, apply_sub8=True)["entry_mod16"] == 8
        for off in (0, 4, 8, 12)
    )

    k_ret_a = 0xFFFF800000103120
    k_entry_b = 0xFFFF800000104500
    k_cr3 = 0x00105000
    ctx_a: dict[str, int] = {}
    ctx_b = SwitchContextCpuSim.init_task_b_context(
        stack_base=0x00208000, entry_rip=k_entry_b, cr3=k_cr3, rdi=1, rsi=42, mxcsr=0x1F80
    )
    fx = bytearray(512)
    fx[24:28] = (0x1F80).to_bytes(4, "little")
    cpu = {
        "cr3": k_cr3, "rip": k_ret_a, "rflags": 0x0202,
        "cs": 0x08, "ss": 0x10, "fs": 0x00, "gs": 0x00,
        "rax": 0x11, "rbx": 0x22, "rcx": 0x33, "rdx": 0x44,
        "rdi": 0, "rsi": 0, "rsp": 0x00203F80 - 8, "rbp": 0x00203FC0,
        "r8": 8, "r9": 9, "r10": 10, "r11": 11,
        "r12": 12, "r13": 13, "r14": 14, "r15": 15,
        "fxsave_area": bytes(fx),
    }
    stack_mem = {cpu["rsp"]: k_ret_a}
    r1 = SwitchContextCpuSim.execute_switch(cpu, stack_mem, ctx_b, ctx_a, emulate_mov_ax_cs_residue=True)

    cpu_fault = dict(cpu)
    cpu_fault["rsp"] = 0x00203F80 - 8
    r_early = SwitchContextCpuSim.execute_switch(
        cpu_fault, {cpu_fault["rsp"]: k_ret_a}, ctx_b, {}, restore_rdi_too_early=True
    )
    coop = SwitchContextCpuSim.simulate_coop_pingpong([0, 0, 0, 1, 2, 1, 1, 0, 0, 0])

    valid = {
        "day13a_commits": len(Day13aDiffCatalog.COMMITS),
        "all_offsets_aligned_ok": all_aligned,
        "iret_words_ok": r1["ok"] and r1["iret_words"] == [k_entry_b, 0x08, 0x0202, ctx_b["rsp"], 0x10],
        "mov_ax_cs_residue_detected": (ctx_a["cs"] & ~0xFFFF) == (k_ret_a & ~0xFFFF),
        "early_rdi_caught": not r_early["ok"],
        "coop_max_freeze_iters": coop["max_task_b_freeze_iters"],
    }
    ok, msg = Chapter13TheoryValidator.validate_switch_context_and_alignment(valid)
    assert ok is True
    assert "正解" in msg

    bad = valid.copy()
    bad["day13a_commits"] = 3
    ok_bad, msg_bad = Chapter13TheoryValidator.validate_switch_context_and_alignment(bad)
    assert ok_bad is False
    assert "コミット数" in msg_bad


def test_chapter13_validator_preemptive_timer_and_eoi() -> None:
    """Verify Chapter13TheoryValidator for Section 13.3."""
    sim_ok = PreemptiveTimerSchedulerSim.simulate(total_ticks=120, eoi_before_switch=True)
    sim_eoi = PreemptiveTimerSchedulerSim.simulate(total_ticks=120, eoi_before_switch=False)
    sim_col = PreemptiveTimerSchedulerSim.simulate(total_ticks=120, task_timer_value=1)
    coal = PreemptiveTimerSchedulerSim.test_same_tick_coalescing(50)

    valid = {
        "task_timer_period_ticks": PreemptiveTimerSchedulerSim.TASK_TIMER_PERIOD,
        "task_timer_value": PreemptiveTimerSchedulerSim.TASK_TIMER_VALUE,
        "task_b_init_rsi": PreemptiveTimerSchedulerSim.TASK_B_INIT_RSI,
        "normal_switch_count": sim_ok["switch_count"],
        "coalesced_tick50_ok": (
            coal["task_timer_timeout"]
            and coal["enqueued_values"] == [1]
            and coal["rearmed_timeout"] == 52
        ),
        "eoi_after_deadlocked": sim_eoi["deadlocked"],
        "eoi_after_blocked_xhci": sim_eoi["blocked_xhci_irqs"],
        "collision_heap_delta": sim_col["final_timer_heap_size"] - sim_ok["final_timer_heap_size"],
    }
    ok, msg = Chapter13TheoryValidator.validate_preemptive_timer_and_eoi(valid)
    assert ok is True
    assert "正解" in msg

    bad = valid.copy()
    bad["eoi_after_deadlocked"] = False
    ok_bad, msg_bad = Chapter13TheoryValidator.validate_preemptive_timer_and_eoi(bad)
    assert ok_bad is False
    assert "EOI" in msg_bad


def test_chapter13_validator_concurrent_execution_and_races() -> None:
    """Verify Chapter13TheoryValidator for Section 13.4."""
    g0 = ConcurrentExecutionVerifier.inspect_window_geometry(task_b_dx=0)
    q20 = ConcurrentExecutionVerifier.simulate_quantum_comparison(total_ticks=600, quantum_ticks=2)
    q1s = ConcurrentExecutionVerifier.simulate_quantum_comparison(total_ticks=600, quantum_ticks=100)
    r_non_ov = ConcurrentExecutionVerifier.simulate_shared_backbuffer_race(120, False, "none")
    r_none = ConcurrentExecutionVerifier.simulate_shared_backbuffer_race(120, True, "none")
    r_cli = ConcurrentExecutionVerifier.simulate_shared_backbuffer_race(120, True, "cli_sti_draw")
    r_msg = ConcurrentExecutionVerifier.simulate_shared_backbuffer_race(120, True, "layer_msg_queue")
    rmw = ConcurrentExecutionVerifier.simulate_rmw_lost_updates(1000)

    valid = {
        "latency_20ms": q20["max_input_latency_ms"],
        "latency_1s": q1s["max_input_latency_ms"],
        "cursor_bursts_1s": q1s["cursor_burst_pairs"],
        "default_window_gap_px": g0["task_b_main_gap_x"],
        "torn_non_overlap": r_non_ov["torn_frames"],
        "torn_overlap_none": r_none["torn_frames"],
        "cli_sti_dropped_xhci": r_cli["dropped_xhci_irqs"],
        "msg_queue_dropped_xhci": r_msg["dropped_xhci_irqs"],
        "rmw_lost_updates": rmw["lost_updates"],
    }
    ok, msg = Chapter13TheoryValidator.validate_concurrent_execution_and_races(valid)
    assert ok is True
    assert "正解" in msg

    bad = valid.copy()
    bad["rmw_lost_updates"] = 0
    ok_bad, msg_bad = Chapter13TheoryValidator.validate_concurrent_execution_and_races(bad)
    assert ok_bad is False
    assert "RMW" in msg_bad


def test_chapter13_validator_task_manager_and_pitfalls() -> None:
    """Verify Chapter13TheoryValidator for Section 13.5."""
    tasks = TaskManagerSimulator.init_day13d_tasks()
    stab = TaskManagerSimulator.compare_container_address_stability(max_tasks=16)
    rr4 = TaskManagerSimulator.simulate_round_robin(num_switches=40, quantum_ms=20)
    idx_cmp = TaskManagerSimulator.simulate_pre_vs_post_index_update(num_tasks=4, num_irqs=4)
    pitfalls = TaskManagerSimulator.audit_day13d_pitfalls()

    valid = {
        "num_tasks": len(tasks),
        "unique_ptr_moves": stab["unique_ptr_moves"],
        "value_vec_reallocs": stab["realloc_count"],
        "value_vec_dangling_steps": stab["value_vec_dangling_steps"],
        "round_cycle_ms": rr4["round_cycle_ms"],
        "worst_latency_ms": rr4["worst_response_latency_ms"],
        "idle_pct": rr4["idle_pct"],
        "post_update_corrupted": idx_cmp["post_corrupted"],
        "pitfall_count": len(pitfalls),
    }
    ok, msg = Chapter13TheoryValidator.validate_task_manager_and_pitfalls(valid)
    assert ok is True
    assert "正解" in msg

    bad = valid.copy()
    bad["unique_ptr_moves"] = 2
    ok_bad, msg_bad = Chapter13TheoryValidator.validate_task_manager_and_pitfalls(bad)
    assert ok_bad is False
    assert "アドレス安定性" in msg_bad


def test_chapter13_figures_generation(tmp_path: Path) -> None:
    """Verify generation of Chapter 13 exercise summary and 5-axis radar charts."""
    summary_path = tmp_path / "fig13_ex1_exercises_summary.png"
    radar_path = tmp_path / "fig13_ex2_ch13_mastery_radar.png"

    res_sum = plot_chapter13_exercises_summary(summary_path)
    assert res_sum.exists()
    assert res_sum.stat().st_size > 50_000

    quiz = Chapter13Quiz()
    eval_result = quiz.evaluate({q.question_id: q.correct_index for q in quiz.questions})
    res_radar = plot_chapter13_mastery_radar(radar_path, eval_result["mastery_rates"])
    assert res_radar.exists()
    assert res_radar.stat().st_size > 50_000


def test_cpp20_ch13_exercises_binary() -> None:
    """Verify standalone C++20 Chapter 13 exercises binary builds and passes all assertions."""
    repo_root = Path(__file__).resolve().parent.parent
    bin_candidates = [
        repo_root / "build" / "bin" / "ch13_os_chapter13_exercises.exe",
        repo_root / "build" / "bin" / "ch13_os_chapter13_exercises",
    ]
    bin_path = next((p for p in bin_candidates if p.exists()), None)
    if bin_path is None:
        if not (repo_root / "build" / "CMakeCache.txt").exists():
            subprocess.run(["cmake", "-B", "build", "-S", "."], cwd=repo_root, check=True)
        res_build = subprocess.run(
            ["cmake", "--build", "build", "--target", "ch13_os_chapter13_exercises"],
            cwd=repo_root,
        )
        if res_build.returncode != 0:
            subprocess.run(["cmake", "-B", "build", "-S", "."], cwd=repo_root, check=True)
            subprocess.run(
                ["cmake", "--build", "build", "--target", "ch13_os_chapter13_exercises"],
                cwd=repo_root,
                check=True,
            )
        bin_path = next(p for p in bin_candidates if p.exists())

    env = os.environ.copy()
    if os.name == "nt":
        msys_bin = Path(r"C:\msys64\ucrt64\bin")
        if msys_bin.exists():
            env["PATH"] = f"{msys_bin};{env.get('PATH', '')}"

    res = subprocess.run([str(bin_path), "--test"], capture_output=True, text=True, env=env)
    assert res.returncode == 0
    assert "All Chapter 13 exercises verified successfully" in res.stdout


def test_chapter13_notebook_structure_and_error_free_execution() -> None:
    """Verify Chapter 13 Exercises Notebook exists, is valid JSON, and has zero execution errors."""
    nb_path = Path("13/13_Exercises.ipynb")
    assert nb_path.exists(), f"Notebook {nb_path} must exist"

    with open(nb_path, "r", encoding="utf-8") as f:
        nb_data = json.load(f)

    cells = nb_data.get("cells", [])
    assert len(cells) >= 20, f"Notebook should have at least 20 detailed cells, got {len(cells)}"

    first_cell_src = "".join(cells[0].get("source", []))
    assert "google.colab" in first_cell_src.lower()

    for idx, cell in enumerate(cells):
        if cell.get("cell_type") == "code":
            assert cell.get("execution_count") is not None, f"Code cell {idx} must be executed"
            for out in cell.get("outputs", []):
                assert out.get("output_type") != "error", (
                    f"Code cell {idx} failed with error: {out.get('evalue')}"
                )

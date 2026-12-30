"""Tests for Chapter 14 Comprehensive Exercises (Theory, Figures, Notebook & C++20)."""

import json
import os
import subprocess
import warnings
from pathlib import Path

import pytest

from common import (
    Chapter14Quiz,
    Chapter14TheoryValidator,
    Day14aDiffCatalog,
    Day14bDiffCatalog,
    Day14cDiffCatalog,
    Day14dDiffCatalog,
    IdleTaskSchedulerSimulator,
    PerTaskEventQueueSimulator,
    PrioritySchedulerSimulator,
    SleepBenchmarkCatalog,
    SleepBenchmarkSimulator,
    TaskSleepSimulator,
    plot_chapter14_exercises_summary,
    plot_chapter14_mastery_radar,
)


def test_chapter14_quiz_structure_and_scoring() -> None:
    """Verify Chapter14Quiz has 10 questions (2 per section 14.1..14.5) and balanced keys."""
    quiz = Chapter14Quiz()
    assert len(quiz.questions) == 10

    section_counts: dict[str, int] = {}
    correct_indices: set[int] = set()
    for q in quiz.questions:
        section_counts[q.section] = section_counts.get(q.section, 0) + 1
        correct_indices.add(q.correct_index)
    assert section_counts == {f"14.{i}": 2 for i in range(1, 6)}
    assert len(correct_indices) == 4, "Correct answer positions should span all 4 choices"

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


def test_chapter14_validator_sleep_and_run_queue() -> None:
    """Verify Chapter14TheoryValidator for Section 14.1 (osbook_day14a)."""
    dp4 = TaskSleepSimulator.simulate_double_pop_bug(4)
    eff = TaskSleepSimulator.compute_cpu_efficiency_metrics()
    valid = {
        "day14a_commits": len(Day14aDiffCatalog.COMMITS),
        "buggy_saved_into_n4": dp4["buggy"]["saved_into"],
        "buggy_chosen_next_n4": dp4["buggy"]["chosen_next"],
        "fixed_saved_into_n4": dp4["fixed"]["saved_into"],
        "fixed_chosen_next_n4": dp4["fixed"]["chosen_next"],
        "sleep_3task_cycle_ms": eff["taskb_sleeping_3tasks"]["cycle_ms"],
        "sleep_3task_hlt_pct": eff["taskb_sleeping_3tasks"]["idle_hlt_pct"],
        "pitfall_count": len(TaskSleepSimulator.audit_day14a_pitfalls()),
    }
    ok, msg = Chapter14TheoryValidator.validate_sleep_and_run_queue(valid)
    assert ok is True and "正解" in msg

    bad = dict(valid, buggy_saved_into_n4=1)
    ok_bad, msg_bad = Chapter14TheoryValidator.validate_sleep_and_run_queue(bad)
    assert ok_bad is False and "ダブルポップ" in msg_bad


def test_chapter14_validator_per_task_event_queue() -> None:
    """Verify Chapter14TheoryValidator for Section 14.2 (osbook_day14b)."""
    c500 = PerTaskEventQueueSimulator.simulate_500ms_sleep_comparison()
    lw_bad = PerTaskEventQueueSimulator.simulate_lost_wakeup(False)
    lw_ok = PerTaskEventQueueSimulator.simulate_lost_wakeup(True)
    valid = {
        "day14b_commits": len(Day14bDiffCatalog.COMMITS),
        "phantom_msgs_day14a": c500["phantom_msgs_day14a"],
        "phantom_msgs_day14b": c500["phantom_msgs_day14b"],
        "lost_wakeup_without_cli": lw_bad["lost_wakeup"],
        "lost_wakeup_with_cli": lw_ok["lost_wakeup"],
        "main_slots_14a": c500["day14a_counts"]["Main"],
        "main_slots_14b": c500["day14b_counts"]["Main"],
        "taskb_slots_14b": c500["day14b_counts"]["TaskB"],
        "idle_slots_14b": c500["day14b_counts"]["Idle"],
    }
    ok, msg = Chapter14TheoryValidator.validate_per_task_event_queue(valid)
    assert ok is True and "正解" in msg

    bad = dict(valid, phantom_msgs_day14b=32)
    ok_bad, msg_bad = Chapter14TheoryValidator.validate_per_task_event_queue(bad)
    assert ok_bad is False and "偽" in msg_bad


def test_chapter14_validator_benchmark_math() -> None:
    """Verify Chapter14TheoryValidator for Section 14.3 (benchmarking math)."""
    modes = SleepBenchmarkSimulator.compare_all_modes(total_slots=500)
    cost = SleepBenchmarkSimulator.taskb_iteration_cost_breakdown()
    valid = {
        "speedup_0hz_theory": SleepBenchmarkSimulator.theoretical_speedup(2),
        "speedup_2hz_14b": modes["day14b_main_sleep"]["speedup_vs_13d"],
        "speedup_priority_upper": modes["priority_preview"]["speedup_vs_13d"],
        "redraw_traffic_reduction": (125 * 50) / 20.0,
        "effective_copy_bytes_per_iter": cost["effective_copy_bytes_per_iter"],
        "pitfall_count": len(SleepBenchmarkCatalog.audit_measurement_pitfalls()),
    }
    ok, msg = Chapter14TheoryValidator.validate_benchmark_math(valid)
    assert ok is True and "正解" in msg

    bad = dict(valid, redraw_traffic_reduction=10.0)
    ok_bad, msg_bad = Chapter14TheoryValidator.validate_benchmark_math(bad)
    assert ok_bad is False and "転送量" in msg_bad


def test_chapter14_validator_priority_and_idle() -> None:
    """Verify Chapter14TheoryValidator for Sections 14.4 and 14.5."""
    diff_14c = Day14cDiffCatalog.total_diff_stats()
    wl_14c = PrioritySchedulerSimulator.simulate_priority_workload()
    lat = PrioritySchedulerSimulator.wakeup_latency_comparison()
    starve = PrioritySchedulerSimulator.simulate_starvation_demo()
    v14_4 = {
        "day14c_commits": diff_14c["commit_count"],
        "taskb_pct_14c": wl_14c["taskb_pct"],
        "idle_pct_14c": wl_14c["idle_pct"],
        "level_scans_14c": wl_14c["level_scans"],
        "mean_latency_14b_ms": lat["day14b_sleep_rr"]["mean_ms"],
        "mean_latency_14c_ms": lat["day14c_lv3"]["mean_ms"],
        "starve_low_before": starve["low_slots_before_sleep"],
        "starve_low_after": starve["low_slots_after_sleep"],
    }
    ok4, msg4 = Chapter14TheoryValidator.validate_priority_scheduling(v14_4)
    assert ok4 is True and "正解" in msg4

    bad4 = dict(v14_4, starve_low_before=10)
    assert Chapter14TheoryValidator.validate_priority_scheduling(bad4)[0] is False

    diff_14d = Day14dDiffCatalog.total_diff_stats()
    wl_act = IdleTaskSchedulerSimulator.simulate_day14d_workload(taskb_starts_asleep=False)
    wl_slp = IdleTaskSchedulerSimulator.simulate_day14d_workload(taskb_starts_asleep=True)
    dyn = IdleTaskSchedulerSimulator.simulate_dynamic_toggle(60, 20, 40)
    tick_m = IdleTaskSchedulerSimulator.tick_wakeup_metrics(10, 100, 2)
    v14_5 = {
        "day14d_commits": diff_14d["commit_count"],
        "taskb_active_pct": wl_act["taskb_pct"],
        "idle_hlt_sleep_pct": wl_slp["idle_hlt_pct"],
        "dyn_before_during_after": (dyn["before_s_taskb"], dyn["during_s_idle"], dyn["after_w_taskb"]),
        "ticked_wakeups_10s": tick_m["ticked_wakeups"],
        "tickless_wakeups_10s": tick_m["tickless_wakeups"],
        "pitfall_count": len(Day14dDiffCatalog.audit_pitfalls()),
    }
    ok5, msg5 = Chapter14TheoryValidator.validate_idle_task_sentinel(v14_5)
    assert ok5 is True and "正解" in msg5

    bad5 = dict(v14_5, taskb_active_pct=48.0)
    assert Chapter14TheoryValidator.validate_idle_task_sentinel(bad5)[0] is False


def test_chapter14_figures_generation_no_font_warnings(tmp_path: Path) -> None:
    """Verify both 300 DPI figures generate cleanly with zero findfont/glyph warnings."""
    with warnings.catch_warnings(record=True) as captured:
        warnings.simplefilter("always")
        summary_path = plot_chapter14_exercises_summary(tmp_path / "fig14_ex1_exercises_summary.png")
        quiz = Chapter14Quiz()
        ev = quiz.evaluate({q.question_id: q.correct_index for q in quiz.questions})
        radar_path = plot_chapter14_mastery_radar(
            tmp_path / "fig14_ex2_ch14_mastery_radar.png", ev["mastery_rates"]
        )

    assert summary_path.exists() and summary_path.stat().st_size > 50_000
    assert radar_path.exists() and radar_path.stat().st_size > 50_000
    font_warnings = [
        str(w.message)
        for w in captured
        if "font" in str(w.message).lower() or "glyph" in str(w.message).lower()
    ]
    assert font_warnings == [], f"Unexpected font/glyph warnings: {font_warnings}"


def test_cpp20_ch14_exercises_source_and_binary() -> None:
    """Verify C++20 source is registered in CMakeLists.txt; execute binary when built."""
    repo_root = Path(__file__).resolve().parent.parent
    cpp_src = repo_root / "src" / "ch14" / "os_chapter14_exercises.cpp"
    cmake_txt = (repo_root / "CMakeLists.txt").read_text(encoding="utf-8")
    assert cpp_src.exists()
    assert "ch14_os_chapter14_exercises" in cmake_txt

    bin_candidates = [
        repo_root / "build" / "bin" / "ch14_os_chapter14_exercises.exe",
        repo_root / "build" / "bin" / "ch14_os_chapter14_exercises",
    ]
    bin_path = next((p for p in bin_candidates if p.exists()), None)
    if bin_path is None:
        pytest.skip("ch14_os_chapter14_exercises binary is not built yet in this environment")

    env = os.environ.copy()
    if os.name == "nt":
        msys_bin = Path(r"C:\msys64\ucrt64\bin")
        if msys_bin.exists():
            env["PATH"] = f"{msys_bin};{env.get('PATH', '')}"

    res = subprocess.run([str(bin_path), "--test"], capture_output=True, text=True, env=env)
    assert res.returncode == 0
    assert "All Chapter 14 exercises verified successfully" in res.stdout


def test_chapter14_notebook_structure_and_error_free_execution() -> None:
    """Verify 14/14_Exercises.ipynb exists, has Colab Cell 0, and executed cleanly."""
    nb_path = Path("14/14_Exercises.ipynb")
    assert nb_path.exists(), f"Notebook {nb_path} must exist"

    nb_data = json.loads(nb_path.read_text(encoding="utf-8"))
    cells = nb_data.get("cells", [])
    assert len(cells) >= 20, f"Expected >= 20 cells, got {len(cells)}"

    first_cell_src = "".join(cells[0].get("source", []))
    assert "google.colab" in first_cell_src.lower()

    for idx, cell in enumerate(cells):
        if cell.get("cell_type") == "code":
            assert cell.get("execution_count") is not None, f"Code cell {idx} must be executed"
            for out in cell.get("outputs", []):
                assert out.get("output_type") != "error", (
                    f"Code cell {idx} failed with error: {out.get('evalue')}"
                )

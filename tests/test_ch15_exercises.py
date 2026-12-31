"""Tests for Chapter 15 Comprehensive Exercises (Theory, Figures, Notebook & C++20)."""

import json
import os
import subprocess
import warnings
from pathlib import Path

import pytest

from common import (
    ActiveWindowSimulator,
    Chapter15Quiz,
    Chapter15TheoryValidator,
    Day15aDiffCatalog,
    Day15bDiffCatalog,
    Day15cDiffCatalog,
    Day15dDiffCatalog,
    LayerMessageSimulator,
    PartialRedrawSimulator,
    TerminalWindowSimulator,
    plot_chapter15_exercises_summary,
    plot_chapter15_mastery_radar,
)


def test_chapter15_quiz_structure_and_scoring() -> None:
    """Verify Chapter15Quiz has 10 questions (2 per topic) and balanced answer keys."""
    quiz = Chapter15Quiz()
    assert len(quiz.questions) == 10

    section_counts: dict[str, int] = {}
    correct_indices: set[int] = set()
    for q in quiz.questions:
        section_counts[q.section] = section_counts.get(q.section, 0) + 1
        correct_indices.add(q.correct_index)
    assert section_counts == {"15.1": 2, "15.2": 2, "Col15.1": 2, "15.3": 2, "15.4": 2}
    assert correct_indices == {0, 1, 2, 3}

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


def test_chapter15_validator_layer_message() -> None:
    """Verify Chapter15TheoryValidator for Section 15.1 (osbook_day15a)."""
    sz = LayerMessageSimulator.message_sizes_lp64()
    cmp_data = LayerMessageSimulator.compare_strategies(frames=40)
    sim = LayerMessageSimulator()
    for _ in range(10):
        sim.run_taskb_iteration(send_reply=True)

    valid = {
        "day15a_commits": Day15aDiffCatalog.total_diff_stats()["commit_count"],
        "day14d_sizeof": sz["day14d_sizeof"],
        "day15a_sizeof": sz["day15a_sizeof"],
        "day15a_src_task_offset": sz["day15a_src_task_offset"],
        "day15a_arg_offset": sz["day15a_arg_offset"],
        "union_sizeof": sz["union_sizeof"],
        "corruptions_day14d": int(cmp_data["day14d_direct"]["back_buffer_corruptions"]),
        "corruptions_day15a": int(cmp_data["day15a_klayer"]["back_buffer_corruptions"]),
        "ctx_switches_per_frame": int(cmp_data["day15a_klayer"]["ctx_switches_per_frame"]),
        "if0_leak_iterations": sim.if0_leak_iterations,
        "pitfall_count": len(Day15aDiffCatalog.audit_pitfalls()),
    }
    ok, msg = Chapter15TheoryValidator.validate_layer_message(valid)
    assert ok is True and "正解" in msg

    bad = dict(valid, day15a_sizeof=24)
    ok_bad, msg_bad = Chapter15TheoryValidator.validate_layer_message(bad)
    assert ok_bad is False and "day15a_sizeof" in msg_bad


def test_chapter15_validator_active_window_and_col15_1() -> None:
    """Verify Chapter15TheoryValidator for Section 15.2 + Column 15.1 (osbook_day15b)."""
    sim_bug = ActiveWindowSimulator(initialize_mouse_first=False)
    sim_bug.activate(5)
    sso = ActiveWindowSimulator.sso_title_report()
    valid = {
        "day15b_commits": Day15bDiffCatalog.total_diff_stats()["commit_count"],
        "inner_size": ActiveWindowSimulator.inner_size((160, 52)),
        "cursor_outer": ActiveWindowSimulator.inner_to_outer((4, 5)),
        "max_chars": ActiveWindowSimulator.max_textbox_chars((160, 52)),
        "f1_bug_height": sim_bug.get_height(5),
        "fixed_active_height": 4,
        "sso_fits_count": sum(1 for r in sso if r["fits_sso"]),
        "newlib_stub_count": len(Day15bDiffCatalog.NEWLIB_STUBS),
        "pitfall_count": len(Day15bDiffCatalog.audit_pitfalls()),
    }
    ok, msg = Chapter15TheoryValidator.validate_active_window_and_col15_1(valid)
    assert ok is True and "正解" in msg

    bad = dict(valid, sso_fits_count=4)
    ok_bad, msg_bad = Chapter15TheoryValidator.validate_active_window_and_col15_1(bad)
    assert ok_bad is False and "sso_fits_count" in msg_bad


def test_chapter15_validator_terminal_and_partial_redraw() -> None:
    """Verify Chapter15TheoryValidator for Sections 15.3 and 15.4."""
    r_472 = TerminalWindowSimulator.simulate_blinks(10, delegate_draw_4724bbc=True, fix_missing_sti=False)
    v15_3 = {
        "day15c_commits": Day15cDiffCatalog.total_diff_stats()["commit_count"],
        "outer_size": TerminalWindowSimulator.outer_size(),
        "inner_size": TerminalWindowSimulator.inner_size(),
        "cursor_last": TerminalWindowSimulator.cursor_pos(59, 14),
        "clipped_border_px": TerminalWindowSimulator.clipped_border_writes(),
        "desktop_overlaps": len(TerminalWindowSimulator.check_desktop_overlaps()),
        "wakeups_4724bbc": r_472["terminal_wakeups"],
        "ignored_finish_4724bbc": r_472["ignored_finish_msgs"],
        "if0_loop_leaks": r_472["if0_loop_leaks"],
        "pitfall_count": len(Day15cDiffCatalog.audit_pitfalls()),
    }
    ok3, msg3 = Chapter15TheoryValidator.validate_terminal_window(v15_3)
    assert ok3 is True and "正解" in msg3
    assert Chapter15TheoryValidator.validate_terminal_window(dict(v15_3, wakeups_4724bbc=10))[0] is False

    layouts = {row["tag"]: row for row in PartialRedrawSimulator.MESSAGE_LAYOUTS}
    speedup = PartialRedrawSimulator.speedup_summary()
    half = PartialRedrawSimulator.simulate_draw_area((100, 200), (496, 276), (10, 10, 20, -1))
    v15_4 = {
        "day15d_commits": Day15dDiffCatalog.total_diff_stats()["commit_count"],
        "day15d_sizeof": layouts["day15d"]["total_bytes"],
        "day15d_arg_bytes": layouts["day15d"]["arg_bytes"],
        "deque_chunks": (
            layouts["day14d"]["deque_chunk_elems"],
            layouts["day15a–15c"]["deque_chunk_elems"],
            layouts["day15d"]["deque_chunk_elems"],
        ),
        "ghost_b588db9": PartialRedrawSimulator.simulate_ghost_pixels(0, 0, buggy_b588db9=True),
        "ghost_e48f900": PartialRedrawSimulator.simulate_ghost_pixels(0, 0, buggy_b588db9=False),
        "full_pixels": int(speedup["full_pixels"]),
        "cursor_pixels": int(speedup["cursor_pixels"]),
        "half_sentinel_h": half[3],
        "speedup_ratio": speedup["ratio"],
        "pitfall_count": len(Day15dDiffCatalog.audit_pitfalls()),
    }
    ok4, msg4 = Chapter15TheoryValidator.validate_partial_redraw(v15_4)
    assert ok4 is True and "正解" in msg4
    assert Chapter15TheoryValidator.validate_partial_redraw(dict(v15_4, ghost_b588db9=0))[0] is False


def test_chapter15_figures_generation_no_font_warnings(tmp_path: Path) -> None:
    """Verify both 300 DPI figures generate cleanly with zero font/glyph warnings."""
    with warnings.catch_warnings(record=True) as captured:
        warnings.simplefilter("always")
        summary_path = plot_chapter15_exercises_summary(tmp_path / "fig15_ex1_exercises_summary.png")
        quiz = Chapter15Quiz()
        ev = quiz.evaluate({q.question_id: q.correct_index for q in quiz.questions})
        radar_path = plot_chapter15_mastery_radar(
            tmp_path / "fig15_ex2_ch15_mastery_radar.png", ev["mastery_rates"]
        )

    assert summary_path.exists() and summary_path.stat().st_size > 50_000
    assert radar_path.exists() and radar_path.stat().st_size > 50_000
    font_warnings = [
        str(w.message)
        for w in captured
        if "font" in str(w.message).lower() or "glyph" in str(w.message).lower()
    ]
    assert font_warnings == [], f"Unexpected font/glyph warnings: {font_warnings}"


def test_cpp20_ch15_exercises_source_and_binary() -> None:
    """Verify C++20 source is registered in CMakeLists.txt and execute binary when built."""
    repo_root = Path(__file__).resolve().parent.parent
    cpp_src = repo_root / "src" / "ch15" / "os_chapter15_exercises.cpp"
    cmake_txt = (repo_root / "CMakeLists.txt").read_text(encoding="utf-8")
    assert cpp_src.exists()
    assert "ch15_os_chapter15_exercises" in cmake_txt

    bin_candidates = [
        repo_root / "build" / "bin" / "ch15_os_chapter15_exercises.exe",
        repo_root / "build" / "bin" / "ch15_os_chapter15_exercises",
    ]
    bin_path = next((p for p in bin_candidates if p.exists()), None)
    if bin_path is None:
        pytest.skip("ch15_os_chapter15_exercises binary is not built yet in this environment")

    env = os.environ.copy()
    if os.name == "nt":
        msys_bin = Path(r"C:\msys64\ucrt64\bin")
        if msys_bin.exists():
            env["PATH"] = f"{msys_bin};{env.get('PATH', '')}"

    res = subprocess.run([str(bin_path), "--test"], capture_output=True, text=True, env=env)
    assert res.returncode == 0
    assert "All Chapter 15 exercises verified successfully!" in res.stdout


def test_chapter15_notebook_structure_and_error_free_execution() -> None:
    """Verify 15/15_Exercises.ipynb exists, has Colab Cell 0, and executed cleanly."""
    nb_path = Path("15/15_Exercises.ipynb")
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

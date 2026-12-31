"""Tests for Chapter 16 Comprehensive Exercises (Theory, Figures, Notebook & C++20)."""

import json
import os
import subprocess
import warnings
from pathlib import Path

import pytest

from common import (
    Chapter16Quiz,
    Chapter16TheoryValidator,
    Day16aDiffCatalog,
    Day16bDiffCatalog,
    Day16cDiffCatalog,
    Day16dDiffCatalog,
    Day16eDiffCatalog,
    Day16fDiffCatalog,
    PowerSavingSchedulerSimulator,
    TerminalClearSimulator,
    TerminalEchoSimulator,
    TerminalHistorySimulator,
    TerminalKeyRoutingSimulator,
    TerminalLspciSimulator,
    plot_chapter16_exercises_summary,
    plot_chapter16_mastery_radar,
)


def test_chapter16_quiz_structure_and_scoring() -> None:
    """Verify Chapter16Quiz has 12 questions (2 per section) and balanced answer keys."""
    quiz = Chapter16Quiz()
    assert len(quiz.questions) == 12

    section_counts: dict[str, int] = {}
    correct_indices: set[int] = set()
    for q in quiz.questions:
        section_counts[q.section] = section_counts.get(q.section, 0) + 1
        correct_indices.add(q.correct_index)
    assert section_counts == {"16.1": 2, "16.2": 2, "16.3": 2, "16.4": 2, "16.5": 2, "16.6": 2}
    assert correct_indices == {0, 1, 2, 3}

    perfect = {q.question_id: q.correct_index for q in quiz.questions}
    res_ok = quiz.evaluate(perfect)
    assert res_ok["total_questions"] == 12
    assert res_ok["correct_count"] == 12
    assert res_ok["percentage"] == 100.0
    assert res_ok["passed"] is True
    assert all(rate == 100.0 for rate in res_ok["mastery_rates"].values())

    failing = {q.question_id: (q.correct_index + 1) % len(q.options) for q in quiz.questions}
    res_ng = quiz.evaluate(failing)
    assert res_ng["correct_count"] == 0
    assert res_ng["percentage"] == 0.0
    assert res_ng["passed"] is False


def test_chapter16_validators_16_1_to_16_3() -> None:
    """Verify Chapter16TheoryValidator for 16.1, 16.2, and 16.3."""
    r16a = {row["w"]: row for row in TerminalKeyRoutingSimulator.redraw_comparison()}
    v1 = {
        "day16a_commits": Day16aDiffCatalog.total_diff_stats()["commit_count"],
        "linebuf_size": TerminalKeyRoutingSimulator.LINE_MAX,
        "bug_61_size": 61,
        "key_draw_px": r16a[16]["pixels"],
        "enter_draw_px": r16a[488]["pixels"],
        "full_draw_px": r16a[496]["pixels"],
        "key_speedup": r16a[16]["speedup"],
        "pitfall_count": len(Day16aDiffCatalog.audit_pitfalls()),
    }
    ok1, msg1 = Chapter16TheoryValidator.validate_key_routing(v1)
    assert ok1 is True and "正解" in msg1
    assert Chapter16TheoryValidator.validate_key_routing(dict(v1, linebuf_size=61))[0] is False

    sp_hello = TerminalEchoSimulator.split_line("echo hello world")
    sp_empty = TerminalEchoSimulator.split_line("echo")
    v2 = {
        "day16b_commits": Day16bDiffCatalog.total_diff_stats()["commit_count"],
        "prompt_char": ">",
        "max_typed_after_prompt": TerminalEchoSimulator.MAX_TYPED_AFTER_PROMPT,
        "split_offset_hello": sp_hello["split_offset"],
        "split_offset_echo_only": sp_empty["split_offset"],
        "pitfall_count": len(Day16bDiffCatalog.audit_pitfalls()),
    }
    ok2, msg2 = Chapter16TheoryValidator.validate_echo_command(v2)
    assert ok2 is True and "正解" in msg2
    assert Chapter16TheoryValidator.validate_echo_command(dict(v2, max_typed_after_prompt=60))[0] is False

    part = TerminalClearSimulator.pixel_partition()
    wrong = TerminalClearSimulator.wrong_writer_overlap()
    v3 = {
        "day16c_commits": Day16cDiffCatalog.total_diff_stats()["commit_count"],
        "net_delta": Day16cDiffCatalog.total_diff_stats()["net_delta"],
        "inner_total": part["inner_total"],
        "clear_grid": part["clear_grid"],
        "black_padding": part["black_padding"],
        "dark_border": part["dark_border"],
        "unpainted_edge": part["unpainted_edge"],
        "wrong_title_destroyed_px": wrong["title_destroyed_px"],
        "wrong_close_overlap_px": wrong["close_overlap_px"],
        "wrong_bottom_dirty_px": wrong["bottom_dirty_px"],
        "pitfall_count": len(Day16cDiffCatalog.audit_pitfalls()),
    }
    ok3, msg3 = Chapter16TheoryValidator.validate_clear_command(v3)
    assert ok3 is True and "正解" in msg3
    assert Chapter16TheoryValidator.validate_clear_command(dict(v3, wrong_close_overlap_px=64))[0] is False


def test_chapter16_validators_16_4_to_16_6() -> None:
    """Verify Chapter16TheoryValidator for 16.4, 16.5, and 16.6."""
    buf = TerminalLspciSimulator.buffer_margin_stats()
    race_u = TerminalLspciSimulator.simulate_io_race(False)
    race_m = TerminalLspciSimulator.simulate_io_race(True)
    v4 = {
        "day16d_commits": Day16dDiffCatalog.total_diff_stats()["commit_count"],
        "make_addr_0_1_0_0": TerminalLspciSimulator.make_address(0, 1, 0, 0),
        "le_u32_xhci": TerminalLspciSimulator.class_code_le_u32(0x0C, 0x03, 0x30),
        "buf_size": buf["buf_size"],
        "ab7ee99_chars": buf["ab7ee99_chars"],
        "c68deff_chars": buf["c68deff_chars"],
        "worst_chars": buf["worst_chars"],
        "worst_margin": buf["worst_margin"],
        "race_unmasked_corrupted": race_u["corrupted"],
        "race_masked_corrupted": race_m["corrupted"],
        "pitfall_count": len(Day16dDiffCatalog.audit_pitfalls()),
    }
    ok4, msg4 = Chapter16TheoryValidator.validate_lspci_command(v4)
    assert ok4 is True and "正解" in msg4
    assert Chapter16TheoryValidator.validate_lspci_command(dict(v4, buf_size=32))[0] is False

    da = TerminalHistorySimulator.draw_area_comparison()
    v5 = {
        "day16e_commits": Day16eDiffCatalog.total_diff_stats()["commit_count"],
        "history_size": TerminalHistorySimulator.K_HISTORY_SIZE,
        "history_total_bytes": TerminalHistorySimulator.K_HISTORY_SIZE * TerminalHistorySimulator.K_LINE_MAX,
        "key_up": TerminalHistorySimulator.KEY_UP_ARROW,
        "key_down": TerminalHistorySimulator.KEY_DOWN_ARROW,
        "history_updown_px": da["history_updown_px"],
        "enter_full_inner_px": da["enter_full_inner_px"],
        "history_vs_enter_ratio": da["enter_full_inner_px"] / da["history_updown_px"],
        "pitfall_count": len(Day16eDiffCatalog.audit_pitfalls()),
    }
    ok5, msg5 = Chapter16TheoryValidator.validate_command_history(v5)
    assert ok5 is True and "正解" in msg5
    assert Chapter16TheoryValidator.validate_command_history(dict(v5, key_up=0x51))[0] is False

    se = PowerSavingSchedulerSimulator.simulate("day16e", 6000)
    sf = PowerSavingSchedulerSimulator.simulate("day16f", 6000)
    sb = PowerSavingSchedulerSimulator.simulate("bonus", 6000)
    v6 = {
        "day16f_commits": Day16fDiffCatalog.total_diff_stats()["commit_count"],
        "net_deletions": Day16fDiffCatalog.total_diff_stats()["net_deletions"],
        "terminal_id_before": se["terminal_task_id"],
        "terminal_id_after": sf["terminal_task_id"],
        "hlt_ratio_before": se["hlt_ratio"],
        "hlt_ratio_after": sf["hlt_ratio"],
        "pixels_day16e": se["total_pixels_drawn"],
        "pixels_day16f": sf["total_pixels_drawn"],
        "pixels_bonus": sb["total_pixels_drawn"],
        "if0_leaks_day16f": sf["if0_leak_hits"],
        "speedup_day16f": se["total_pixels_drawn"] / sf["total_pixels_drawn"],
        "speedup_bonus_vs_f": sf["total_pixels_drawn"] / sb["total_pixels_drawn"],
        "pitfall_count": len(Day16fDiffCatalog.audit_pitfalls()),
    }
    ok6, msg6 = Chapter16TheoryValidator.validate_power_saving(v6)
    assert ok6 is True and "正解" in msg6
    assert Chapter16TheoryValidator.validate_power_saving(dict(v6, terminal_id_after=4))[0] is False


def test_chapter16_figures_generation_no_font_warnings(tmp_path: Path) -> None:
    """Verify both 300 DPI figures generate cleanly with zero font/glyph warnings."""
    with warnings.catch_warnings(record=True) as captured:
        warnings.simplefilter("always")
        summary_path = plot_chapter16_exercises_summary(tmp_path / "fig16_ex1_exercises_summary.png")
        quiz = Chapter16Quiz()
        ev = quiz.evaluate({q.question_id: q.correct_index for q in quiz.questions})
        radar_path = plot_chapter16_mastery_radar(
            tmp_path / "fig16_ex2_ch16_mastery_radar.png", ev["mastery_rates"]
        )

    assert summary_path.exists() and summary_path.stat().st_size > 50_000
    assert radar_path.exists() and radar_path.stat().st_size > 50_000
    font_warnings = [
        str(w.message)
        for w in captured
        if "font" in str(w.message).lower() or "glyph" in str(w.message).lower()
    ]
    assert font_warnings == [], f"Unexpected font/glyph warnings: {font_warnings}"


def test_cpp20_ch16_exercises_source_and_binary() -> None:
    """Verify C++20 source is registered in CMakeLists.txt and execute binary when built."""
    repo_root = Path(__file__).resolve().parent.parent
    cpp_src = repo_root / "src" / "ch16" / "os_chapter16_exercises.cpp"
    cmake_txt = (repo_root / "CMakeLists.txt").read_text(encoding="utf-8")
    assert cpp_src.exists()
    assert "ch16_os_chapter16_exercises" in cmake_txt

    bin_path = repo_root / "build" / "bin" / "ch16_os_chapter16_exercises"
    if not bin_path.exists():
        pytest.skip("ch16_os_chapter16_exercises binary is not built yet in this environment")

    res = subprocess.run([str(bin_path)], capture_output=True, text=True, env=os.environ.copy())
    assert res.returncode == 0
    assert "All Chapter 16 exercises verified successfully!" in res.stdout


def test_chapter16_notebook_structure_and_error_free_execution() -> None:
    """Verify 16/16_Exercises.ipynb exists, has Colab Cell 0, and executed cleanly."""
    nb_path = Path("16/16_Exercises.ipynb")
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

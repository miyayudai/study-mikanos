"""Tests for Chapter 10 Comprehensive Exercises (Theory, Verification & Simulation)."""

import json
import subprocess
from pathlib import Path
import pytest

from common import (
    Chapter10Quiz,
    Chapter10TheoryValidator,
    plot_chapter10_exercises_summary,
    plot_chapter10_mastery_radar,
)


def test_chapter10_quiz_structure_and_perfect_score():
    """Verify Chapter10Quiz has 10 questions covering Sections 10.1 to 10.7 and evaluates accurately."""
    quiz = Chapter10Quiz()
    assert len(quiz.questions) == 10

    sections = {q.section for q in quiz.questions}
    expected_sections = {f"10.{i}" for i in range(1, 8)}
    assert sections == expected_sections

    perfect_answers = {q.question_id: q.correct_index for q in quiz.questions}
    result = quiz.evaluate(perfect_answers)
    assert result["total_questions"] == 10
    assert result["correct_count"] == 10
    assert result["percentage"] == 100.0
    assert result["passed"] is True
    assert all(rate == 100.0 for rate in result["mastery_rates"].values())


def test_chapter10_quiz_partial_score_and_failure():
    """Verify quiz scoring for incorrect answers and pass/fail threshold."""
    quiz = Chapter10Quiz()
    failing_answers = {q.question_id: (q.correct_index + 1) % len(q.options) for q in quiz.questions}
    result = quiz.evaluate(failing_answers)
    assert result["correct_count"] == 0
    assert result["percentage"] == 0.0
    assert result["passed"] is False


def test_chapter10_theory_validator_mouse_clipping():
    """Test Chapter10TheoryValidator for mouse clamping and Window::DrawTo clipping (10.1)."""
    valid_data = {
        "screen_w": 640,
        "screen_h": 400,
        "start_pos": (10, 10),
        "delta": (-50, 450),
        "clamped_pos": (0, 399),
        "window_pos": (-6, -8),
        "window_size": (16, 24),
        "x_range": (6, 16),
        "y_range": (8, 24),
        "drawn_pixels": 160,
    }
    ok, msg = Chapter10TheoryValidator.validate_mouse_clipping_bounds(valid_data)
    assert ok is True
    assert "正解" in msg

    bad_data = valid_data.copy()
    bad_data["clamped_pos"] = (-40, 460)
    ok_bad, msg_bad = Chapter10TheoryValidator.validate_mouse_clipping_bounds(bad_data)
    assert ok_bad is False
    assert "クランプ後マウス座標" in msg_bad


def test_chapter10_theory_validator_window_decoration():
    """Test Chapter10TheoryValidator for 3D bevel colors, close button, and client area (10.2)."""
    valid_data = {
        "win_w": 160,
        "win_h": 68,
        "top_outer_color": 0xC6C6C6,
        "top_inner_color": 0xFFFFFF,
        "bottom_inner_color": 0x848484,
        "bottom_outer_color": 0x000000,
        "title_bar_color": 0x000084,
        "close_btn_pos": (139, 5),
        "client_area": (4, 25, 152, 39),
    }
    ok, msg = Chapter10TheoryValidator.validate_window_decoration_geometry(valid_data)
    assert ok is True
    assert "正解" in msg

    bad_data = valid_data.copy()
    bad_data["close_btn_pos"] = (144, 5)
    ok_bad, msg_bad = Chapter10TheoryValidator.validate_window_decoration_geometry(bad_data)
    assert ok_bad is False
    assert "閉じるボタン座標" in msg_bad


def test_chapter10_theory_validator_flicker_bandwidth():
    """Test Chapter10TheoryValidator for full-redraw bandwidth waste and 60Hz raster period (10.3)."""
    valid_data = {
        "screen_w": 1024,
        "screen_h": 768,
        "bpp": 4,
        "counter_w": 80,
        "counter_h": 16,
        "refresh_hz": 60.0,
        "full_redraw_bytes": 1024 * 768 * 4,
        "diff_redraw_bytes": 80 * 16 * 4,
        "waste_factor": 614.4,
        "frame_period_ms": 1000.0 / 60.0,
    }
    ok, msg = Chapter10TheoryValidator.validate_flicker_bandwidth_math(valid_data)
    assert ok is True
    assert "正解" in msg

    bad_data = valid_data.copy()
    bad_data["waste_factor"] = 100.0
    ok_bad, msg_bad = Chapter10TheoryValidator.validate_flicker_bandwidth_math(bad_data)
    assert ok_bad is False
    assert "帯域浪費倍率" in msg_bad


def test_chapter10_theory_validator_3way_copy_clipping():
    """Test Chapter10TheoryValidator for FrameBuffer::Copy 3-way rectangle clipping (10.4)."""
    valid_data = {
        "dst_size": (320, 200),
        "src_size": (160, 120),
        "dst_pos": (-20, 80),
        "src_area": (10, 20, 100, 80),
        "copy_area": (0, 80, 80, 80),
        "src_start_pos": (30, 20),
        "pixels_copied": 80 * 80,
    }
    ok, msg = Chapter10TheoryValidator.validate_3way_copy_clipping(valid_data)
    assert ok is True
    assert "正解" in msg

    bad_data = valid_data.copy()
    bad_data["src_start_pos"] = (10, 20)
    ok_bad, msg_bad = Chapter10TheoryValidator.validate_3way_copy_clipping(bad_data)
    assert ok_bad is False
    assert "src_start_pos" in msg_bad


def test_chapter10_theory_validator_back_buffer_stride():
    """Test Chapter10TheoryValidator for back_buffer_ RAM allocation and stride normalization (10.5)."""
    valid_data = {
        "screen_w": 1024,
        "screen_h": 768,
        "vram_stride": 1088,
        "bpp": 4,
        "ram_back_buffer_bytes": 1024 * 768 * 4,
        "back_buffer_stride": 1024,
        "vram_scanline_bytes": 1088 * 4,
        "ram_scanline_bytes": 1024 * 4,
    }
    ok, msg = Chapter10TheoryValidator.validate_back_buffer_stride_math(valid_data)
    assert ok is True
    assert "正解" in msg

    bad_data = valid_data.copy()
    bad_data["back_buffer_stride"] = 1088
    ok_bad, msg_bad = Chapter10TheoryValidator.validate_back_buffer_stride_math(bad_data)
    assert ok_bad is False
    assert "正規化後 pixels_per_scan_line" in msg_bad


def test_chapter10_theory_validator_drag_fsm_and_posdiff():
    """Test Chapter10TheoryValidator for MouseObserver drag FSM and posdiff edge sync (10.6, 10.7)."""
    # Draggable window clamped at right edge
    valid_drag = {
        "screen_w": 320,
        "screen_h": 200,
        "mouse_pos": (250, 116),
        "delta": (100, 0),
        "win_pos": (200, 106),
        "prev_left": True,
        "curr_left": True,
        "hit_draggable": True,
        "clamped_mouse_pos": (319, 116),
        "posdiff": (69, 0),
        "new_win_pos": (269, 106),
        "drag_accepted": True,
    }
    ok, msg = Chapter10TheoryValidator.validate_drag_fsm_and_posdiff(valid_drag)
    assert ok is True
    assert "正解" in msg

    # Non-draggable layer (e.g., DesktopBG or Console) rejected
    non_drag = {
        "screen_w": 320,
        "screen_h": 200,
        "mouse_pos": (50, 50),
        "delta": (25, 15),
        "win_pos": (0, 0),
        "prev_left": True,
        "curr_left": True,
        "hit_draggable": False,
        "clamped_mouse_pos": (75, 65),
        "posdiff": (25, 15),
        "new_win_pos": (0, 0),
        "drag_accepted": False,
    }
    ok_nd, _ = Chapter10TheoryValidator.validate_drag_fsm_and_posdiff(non_drag)
    assert ok_nd is True

    bad_drag = valid_drag.copy()
    bad_drag["new_win_pos"] = (300, 106)
    ok_bad, msg_bad = Chapter10TheoryValidator.validate_drag_fsm_and_posdiff(bad_drag)
    assert ok_bad is False
    assert "移動後ウィンドウ位置" in msg_bad


def test_chapter10_figures_generation(tmp_path: Path):
    """Verify generation of Chapter 10 exercise summary and radar charts."""
    summary_path = tmp_path / "fig10_ex1_exercises_summary.png"
    radar_path = tmp_path / "fig10_ex2_ch10_mastery_radar.png"

    res_sum = plot_chapter10_exercises_summary(summary_path)
    assert res_sum.exists()
    assert res_sum.stat().st_size > 50_000

    quiz = Chapter10Quiz()
    answers = {q.question_id: q.correct_index for q in quiz.questions}
    eval_result = quiz.evaluate(answers)

    res_radar = plot_chapter10_mastery_radar(radar_path, eval_result["mastery_rates"])
    assert res_radar.exists()
    assert res_radar.stat().st_size > 50_000


def test_cpp20_ch10_exercises_binary():
    """Verify standalone C++20 Chapter 10 exercises binary builds and passes all assertions."""
    repo_root = Path(__file__).resolve().parent.parent
    bin_path = repo_root / "build" / "bin" / "ch10_os_chapter10_exercises"
    if not bin_path.exists():
        subprocess.run(
            ["cmake", "--build", "build", "--target", "ch10_os_chapter10_exercises"],
            check=True,
        )

    res = subprocess.run([str(bin_path), "--test"], capture_output=True, text=True)
    assert res.returncode == 0
    assert "All Chapter 10 exercises verified successfully" in res.stdout


def test_chapter10_notebook_structure_and_error_free_execution():
    """Verify Chapter 10 Exercises Notebook exists, is valid JSON, and has zero execution errors."""
    nb_path = Path("10/10_Exercises.ipynb")
    assert nb_path.exists(), f"Notebook {nb_path} must exist"

    with open(nb_path, "r", encoding="utf-8") as f:
        nb_data = json.load(f)

    cells = nb_data.get("cells", [])
    assert len(cells) >= 16, f"Notebook should have at least 16 detailed cells, got {len(cells)}"

    first_cell_src = "".join(cells[0].get("source", []))
    assert "colab" in first_cell_src.lower() or "google colab" in first_cell_src.lower()

    for idx, cell in enumerate(cells):
        if cell.get("cell_type") == "code":
            assert cell.get("execution_count") is not None, f"Code cell {idx} must be executed"
            for out in cell.get("outputs", []):
                assert out.get("output_type") != "error", (
                    f"Code cell {idx} failed with error: {out.get('evalue')}"
                )

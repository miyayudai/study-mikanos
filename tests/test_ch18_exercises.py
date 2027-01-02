"""Tests for Chapter 18 Comprehensive Exercises (Theory, Figures, Notebook & C++20)."""

import json
import os
import subprocess
import warnings
from pathlib import Path

import pytest

from common import (
    Chapter18Quiz,
    Chapter18TheoryValidator,
    Day18aFatChainCatalog,
    Day18bFirstAppCatalog,
    Day18cRpnAppCatalog,
    Day18dStdlibLinkCatalog,
    FatChainSimulator,
    FirstAppSimulator,
    RpnAppSimulator,
    StdlibLinkerSimulator,
    plot_chapter18_exercises_summary,
    plot_chapter18_mastery_radar,
)


def test_chapter18_quiz_structure_and_scoring() -> None:
    """Verify Chapter18Quiz has 12 questions (3 per section) and balanced keys."""
    quiz = Chapter18Quiz()
    assert len(quiz.questions) == 12

    section_counts: dict[str, int] = {}
    key_counts: dict[int, int] = {}
    for q in quiz.questions:
        section_counts[q.section] = section_counts.get(q.section, 0) + 1
        key_counts[q.correct_index] = key_counts.get(q.correct_index, 0) + 1
    assert section_counts == {"18.1": 3, "18.2": 3, "18.3": 3, "18.4": 3}
    assert key_counts == {0: 3, 1: 3, 2: 3, 3: 3}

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


def test_chapter18_validators_18_1_and_18_2() -> None:
    """Verify Chapter18TheoryValidator for 18.1 (day18a) and 18.2 (day18b)."""
    vol = FatChainSimulator.build_demo_volume()
    fat_table = vol["fat_table"]
    assert isinstance(fat_table, list)
    dir_clusters = vol["dir_clusters"]
    assert isinstance(dir_clusters, dict)
    found = FatChainSimulator.simulate_find_file(dir_clusters, fat_table, "readme.txt", safe_mode=True)
    cat_ok = FatChainSimulator.simulate_cat(vol, "readme.txt", safe_mode=True)
    v1 = {
        "day18a_commits": len(Day18aFatChainCatalog.COMMITS),
        "day18a_add": sum(int(f["add"]) for f in Day18aFatChainCatalog.DIFF_FILES),
        "day18a_del": sum(int(f["del"]) for f in Day18aFatChainCatalog.DIFF_FILES),
        "raw_next_c10": FatChainSimulator.next_cluster(fat_table, 10, mask_upper_4bits=False),
        "masked_next_c10": FatChainSimulator.next_cluster(fat_table, 10, mask_upper_4bits=True),
        "readme_clusters_visited": found["clusters_visited"],
        "readme_bytes": cat_ok["bytes_read"],
        "batched_cursor_calls": cat_ok["draw_cursor_calls"],
        "unbatched_cursor_calls": cat_ok["unbatched_cursor_calls"],
        "pitfall_count": len(Day18aFatChainCatalog.audit_pitfalls()),
    }
    ok1, msg1 = Chapter18TheoryValidator.validate_fat_chain(v1)
    assert ok1 is True and "正解" in msg1
    assert Chapter18TheoryValidator.validate_fat_chain(dict(v1, masked_next_c10=0x0FFFFFFF))[0] is False

    dec = FirstAppSimulator.decode_onlyhlt()
    if0 = FirstAppSimulator.simulate_hlt_scheduling(if_enabled=False, total_ticks=5)
    if1 = FirstAppSimulator.simulate_hlt_scheduling(if_enabled=True, total_ticks=5)
    wx = FirstAppSimulator.check_paging_wx()
    v2 = {
        "day18b_commits": len(Day18bFirstAppCatalog.COMMITS),
        "day18b_add": sum(int(f["add"]) for f in Day18bFirstAppCatalog.DIFF_FILES),
        "day18b_del": sum(int(f["del"]) for f in Day18bFirstAppCatalog.DIFF_FILES),
        "onlyhlt_size": len(FirstAppSimulator.ONLYHLT_BYTES),
        "onlyhlt_hex": " ".join(f"{b:02X}" for b in FirstAppSimulator.ONLYHLT_BYTES),
        "rel8": dec[1]["rel8"],
        "if0_deadlocked": if0["deadlocked"],
        "if1_main_runs": if1["main_task_runs"],
        "wx_violated": wx["wx_violated"],
        "ring_level": wx["ring_level"],
        "pitfall_count": len(Day18bFirstAppCatalog.audit_pitfalls()),
    }
    ok2, msg2 = Chapter18TheoryValidator.validate_first_app(v2)
    assert ok2 is True and "正解" in msg2
    assert Chapter18TheoryValidator.validate_first_app(dict(v2, wx_violated=False))[0] is False


def test_chapter18_validators_18_3_and_18_4() -> None:
    """Verify Chapter18TheoryValidator for 18.3 (day18c) and 18.4 (day18d)."""
    elf_bad = RpnAppSimulator.build_synthetic_elf64(e_entry=0x201000)
    v3 = {
        "day18c_commits": len(Day18cRpnAppCatalog.COMMITS),
        "day18c_add": sum(int(f["add"]) for f in Day18cRpnAppCatalog.DIFF_FILES),
        "day18c_del": sum(int(f["del"]) for f in Day18cRpnAppCatalog.DIFF_FILES),
        "elf_ehdr_size": 64,
        "rpn_sample_ret": RpnAppSimulator.eval_rpn(["rpn", "3", "4", "+", "2", "-", "1", "+"])["ret"],
        "raw_atol_neg5": RpnAppSimulator.atol_raw("-5"),
        "safe_neg5_plus_8": RpnAppSimulator.eval_rpn(["rpn", "-5", "8", "+"], safe_mode=True)["ret"],
        "bad_base_status": RpnAppSimulator.simulate_execute_file(elf_bad, "rpn 1 2 +")["status"],
        "raw_r1_status": RpnAppSimulator.make_arg_vector("rpn", safe_mode=False)["status"],
        "raw_r4_status": RpnAppSimulator.simulate_execute_file(b"\x7fEL", "bad", safe_mode=False)["status"],
        "pitfall_count": len(Day18cRpnAppCatalog.audit_pitfalls()),
    }
    ok3, msg3 = Chapter18TheoryValidator.validate_rpn_app(v3)
    assert ok3 is True and "正解" in msg3
    assert Chapter18TheoryValidator.validate_rpn_app(dict(v3, raw_atol_neg5=-5))[0] is False

    rpn_link = StdlibLinkerSimulator.simulate_link(["strcmp", "atol"], ["-lc", "-lc++", "-lc++abi"], set(), single_pass=False)
    stubs = StdlibLinkerSimulator.KERNEL_STUBS
    gnu_bad = StdlibLinkerSimulator.simulate_link(["_Znwm"], ["-lc", "-lc++", "-lc++abi"], stubs, single_pass=True)
    gnu_good = StdlibLinkerSimulator.simulate_link(["_Znwm"], ["-lc++abi", "-lc++", "-lc"], stubs, single_pass=True)
    lld_ok = StdlibLinkerSimulator.simulate_link(["_Znwm"], ["-lc", "-lc++", "-lc++abi"], stubs, single_pass=False)
    v4 = {
        "day18d_commits": len(Day18dStdlibLinkCatalog.COMMITS),
        "day18d_add": sum(int(f["add"]) for f in Day18dStdlibLinkCatalog.DIFF_FILES),
        "day18d_del": sum(int(f["del"]) for f in Day18dStdlibLinkCatalog.DIFF_FILES),
        "strcmp_signed": StdlibLinkerSimulator.strcmp_signed(b"\x80", b"\x7f"),
        "strcmp_unsigned": StdlibLinkerSimulator.strcmp_unsigned(b"\x80", b"\x7f"),
        "std_atol_neg5": StdlibLinkerSimulator.atol_standard("-5"),
        "rpn_pulled_objs": len(rpn_link["pulled"]),
        "gnu_bad_undef": gnu_bad["undefined"],
        "gnu_good_passes": gnu_good["passes"],
        "lld_min_passes": lld_ok["passes"],
        "kernel_stub_count": len(stubs),
        "safe_no_arg_argv": RpnAppSimulator.make_arg_vector("rpn", safe_mode=True)["argv"],
        "pitfall_count": len(Day18dStdlibLinkCatalog.audit_pitfalls()),
    }
    ok4, msg4 = Chapter18TheoryValidator.validate_stdlib_link(v4)
    assert ok4 is True and "正解" in msg4
    assert Chapter18TheoryValidator.validate_stdlib_link(dict(v4, strcmp_unsigned=-255))[0] is False


def test_chapter18_figures_generation_no_font_warnings(tmp_path: Path) -> None:
    """Verify both 300 DPI figures generate cleanly with zero UserWarnings."""
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        summary_path = plot_chapter18_exercises_summary(tmp_path / "fig18_ex1_exercises_summary.png")
        quiz = Chapter18Quiz()
        ev = quiz.evaluate({q.question_id: q.correct_index for q in quiz.questions})
        radar_path = plot_chapter18_mastery_radar(
            tmp_path / "fig18_ex2_ch18_mastery_radar.png", ev["mastery_rates"]
        )

    assert summary_path.exists() and summary_path.stat().st_size > 80_000
    assert radar_path.exists() and radar_path.stat().st_size > 80_000


def test_cpp20_ch18_exercises_source_and_binary() -> None:
    """Verify C++20 source is registered in CMakeLists.txt and execute binary when built."""
    repo_root = Path(__file__).resolve().parent.parent
    cpp_src = repo_root / "src" / "ch18" / "os_chapter18_exercises.cpp"
    cmake_txt = (repo_root / "CMakeLists.txt").read_text(encoding="utf-8")
    assert cpp_src.exists()
    assert "ch18_os_chapter18_exercises" in cmake_txt

    bin_path = repo_root / "build" / "bin" / "ch18_os_chapter18_exercises"
    if not bin_path.exists():
        pytest.skip("ch18_os_chapter18_exercises binary is not built yet in this environment")

    res = subprocess.run([str(bin_path)], capture_output=True, text=True, env=os.environ.copy())
    assert res.returncode == 0
    assert "All Chapter 18 exercises verified successfully!" in res.stdout


def test_chapter18_notebook_structure_and_error_free_execution() -> None:
    """Verify 18/18_Exercises.ipynb exists, has Colab Cell 0, and executed cleanly."""
    nb_path = Path("18/18_Exercises.ipynb")
    assert nb_path.exists(), f"Notebook {nb_path} must exist"

    nb_data = json.loads(nb_path.read_text(encoding="utf-8"))
    cells = nb_data.get("cells", [])
    assert len(cells) >= 18, f"Expected >= 18 cells, got {len(cells)}"

    first_cell_src = "".join(cells[0].get("source", []))
    assert "google.colab" in first_cell_src.lower()

    for idx, cell in enumerate(cells):
        if cell.get("cell_type") == "code":
            assert cell.get("execution_count") is not None, f"Code cell {idx} must be executed"
            for out in cell.get("outputs", []):
                assert out.get("output_type") != "error", (
                    f"Code cell {idx} failed with error: {out.get('evalue')}"
                )

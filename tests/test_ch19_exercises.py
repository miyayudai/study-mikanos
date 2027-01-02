"""Tests for Chapter 19 Comprehensive Exercises (Theory, Figures, Notebook & C++20)."""

import json
import os
import subprocess
import warnings
from pathlib import Path

import pytest

from common import (
    AddrCollisionSimulator,
    AddrTranslationSimulator,
    AppLoadingOverviewSimulator,
    Chapter19Quiz,
    Chapter19TheoryValidator,
    CleanPageMapsSimulator,
    ElfLoadSimulator,
    FourLevelPagingBitSimulator,
    HigherHalfSpaceSimulator,
    Section19_1AddrCollisionCatalog,
    Section19_2AddrTranslationCatalog,
    Section19_3AppLoadingCatalog,
    Section19_4PagingBitCatalog,
    Section19_5HigherHalfCatalog,
    Section19_6ElfLoadCatalog,
    Section19_7SetupPageMapsCatalog,
    Section19_8CleanPageMapsCatalog,
    SetupPageMapsSimulator,
    plot_chapter19_exercises_summary,
    plot_chapter19_mastery_radar,
)


def test_chapter19_quiz_structure_and_scoring() -> None:
    """Verify Chapter19Quiz has 16 questions (2 per section) and balanced keys."""
    quiz = Chapter19Quiz()
    assert len(quiz.questions) == 16

    sec_counts: dict[str, int] = {}
    key_counts: dict[int, int] = {}
    for q in quiz.questions:
        sec_counts[q.section] = sec_counts.get(q.section, 0) + 1
        key_counts[q.correct_index] = key_counts.get(q.correct_index, 0) + 1

    assert sec_counts == {f"19.{i}": 2 for i in range(1, 9)}
    assert key_counts == {0: 4, 1: 4, 2: 4, 3: 4}

    perfect = {q.question_id: q.correct_index for q in quiz.questions}
    res_ok = quiz.evaluate(perfect)
    assert res_ok["total_questions"] == 16
    assert res_ok["correct_count"] == 16
    assert res_ok["percentage"] == 100.0
    assert res_ok["passed"] is True
    assert all(rate == 100.0 for rate in res_ok["mastery_rates"].values())

    wrong = {q.question_id: (q.correct_index + 1) % 4 for q in quiz.questions}
    res_ng = quiz.evaluate(wrong)
    assert res_ng["correct_count"] == 0
    assert res_ng["percentage"] == 0.0
    assert res_ng["passed"] is False


def test_chapter19_validators_all_sections() -> None:
    """Verify Chapter19TheoryValidator covers 19.1〜19.8 + Columns 19.1/19.2."""
    # Group 1: 19.1 & 19.2
    mat = AddrCollisionSimulator.collision_matrix()
    upper_nonzero = sum(1 for i in range(6) for j in range(i + 1, 6) if mat[i, j] > 0)
    raw_elf = AddrCollisionSimulator.audit_raw_elf_execution(0x1000, 0x0, 0x1040, 0x1040 + 804, 0x40)
    cross = AddrTranslationSimulator.audit_cross_page_access(0x1FFE, 8)
    g1 = {
        "collision_pairs": upper_nonzero,
        "raw_entry_misaligned": raw_elf["entry_misaligned"],
        "raw_bss_missing_bytes": raw_elf["bss_missing_bytes"],
        "pitfalls_19_1": len(Section19_1AddrCollisionCatalog.audit_pitfalls()),
        "eat_98_ns": AddrTranslationSimulator.effective_access_time_ns(0.98),
        "eat_00_ns": AddrTranslationSimulator.effective_access_time_ns(0.00),
        "cross_page_crosses": cross["crosses"],
        "canonical_examples": len(Section19_2AddrTranslationCatalog.CANONICAL_EXAMPLES),
        "pitfalls_19_2": len(Section19_2AddrTranslationCatalog.audit_pitfalls()),
    }
    ok1, msg1 = Chapter19TheoryValidator.validate_foundations(g1)
    assert ok1 is True and "正解" in msg1
    assert Chapter19TheoryValidator.validate_foundations(dict(g1, eat_98_ns=99.0))[0] is False

    # Group 2: 19.3〜19.5
    base = 0xFFFF_8000_0000_0000
    est_rpn = AppLoadingOverviewSimulator.estimate_app_page_tables(base, 8192)
    est_large = AppLoadingOverviewSimulator.estimate_app_page_tables(base, 3 * 1024 * 1024)
    sp = FourLevelPagingBitSimulator.split_address(0xFFFF_8000_FFFF_0123)
    huge = FourLevelPagingBitSimulator.encode_entry(0x200000, present=True, writable=True, huge_page=True)
    g2 = {
        "day19a_commits": len(Section19_3AppLoadingCatalog.COMMITS),
        "rpn_total_frames": est_rpn["total_frames"],
        "large_total_frames": est_large["total_frames"],
        "pitfalls_19_3": len(Section19_3AppLoadingCatalog.audit_pitfalls()),
        "split_pml4": sp["pml4"],
        "split_pdp": sp["pdp"],
        "split_pd": sp["pd"],
        "split_pt": sp["pt"],
        "split_offset": sp["offset"],
        "huge_2m_entry": huge,
        "pitfalls_19_4": len(Section19_4PagingBitCatalog.audit_pitfalls()),
        "non_canonical_hole_bytes": HigherHalfSpaceSimulator.non_canonical_hole_bytes(),
        "small_model_ok": HigherHalfSpaceSimulator.check_code_model("small", base)["link_ok"],
        "large_model_ok": HigherHalfSpaceSimulator.check_code_model("large", base)["link_ok"],
        "pitfalls_19_5": len(Section19_5HigherHalfCatalog.audit_pitfalls()),
    }
    ok2, msg2 = Chapter19TheoryValidator.validate_bits_and_higher_half(g2)
    assert ok2 is True and "正解" in msg2
    assert Chapter19TheoryValidator.validate_bits_and_higher_half(dict(g2, huge_2m_entry=0x83))[0] is False

    # Group 3: 19.6〜19.8
    gapped = [
        {"p_type": 1, "p_vaddr": base, "p_memsz": 8192},
        {"p_type": 1, "p_vaddr": base + 0x0020_0000, "p_memsz": 4096},
    ]
    gap_res = ElfLoadSimulator.compare_bulk_vs_per_segment(gapped)
    arena = SetupPageMapsSimulator.new_arena()
    SetupPageMapsSimulator.simulate_setup(base, 2, arena=arena)
    reuse = SetupPageMapsSimulator.simulate_setup(base, 2, arena=arena)
    s_cln = CleanPageMapsSimulator.setup_pagemaps(base, 768)
    cln = CleanPageMapsSimulator.clean_pagemaps(base, s_cln["arena"])
    nx = CleanPageMapsSimulator.nx_div_trap(0x100000)
    g3 = {
        "unaligned_day19a_pages": ElfLoadSimulator.num_pages_day19a(4096),
        "unaligned_exact_pages": ElfLoadSimulator.num_pages_exact(base + 0x800, 4096),
        "gap_bulk_pages": gap_res["bulk_pages"],
        "gap_per_seg_pages": gap_res["per_seg_pages"],
        "gap_saved_pages": gap_res["saved_pages"],
        "pitfalls_19_6": len(Section19_6ElfLoadCatalog.audit_pitfalls()),
        "frames_16mib": SetupPageMapsSimulator.closed_form_frames(base, 4096)["total"],
        "frames_cross_pd": SetupPageMapsSimulator.closed_form_frames(base + 0x001F_E000, 4)["total"],
        "frames_cross_pdpt": SetupPageMapsSimulator.closed_form_frames(base + 0x3FFF_F000, 3)["total"],
        "idempotent_reuse_alloc": reuse["allocated_frames"],
        "pitfalls_19_7": len(Section19_7SetupPageMapsCatalog.audit_pitfalls()),
        "clean_active_after": cln["app_frames_after"],
        "clean_stale_tlb": cln["stale_tlb"],
        "nx_buggy_frame_id": nx["buggy_frame_id"],
        "nx_safe_frame_id": nx["safe_frame_id"],
        "col19_2_targets": len(Section19_8CleanPageMapsCatalog.STRUCTURED_BINDINGS_TARGETS),
        "pitfalls_19_8": len(Section19_8CleanPageMapsCatalog.audit_pitfalls()),
    }
    ok3, msg3 = Chapter19TheoryValidator.validate_load_setup_clean(g3)
    assert ok3 is True and "正解" in msg3
    assert Chapter19TheoryValidator.validate_load_setup_clean(dict(g3, clean_stale_tlb=1))[0] is False


def test_chapter19_figures_generation_no_font_warnings(tmp_path: Path) -> None:
    """Verify both 300 DPI figures generate cleanly with zero UserWarnings."""
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        summary_path = plot_chapter19_exercises_summary(tmp_path / "fig19_ex1_exercises_summary.png")
        quiz = Chapter19Quiz()
        ev = quiz.evaluate({q.question_id: q.correct_index for q in quiz.questions})
        radar_path = plot_chapter19_mastery_radar(
            tmp_path / "fig19_ex2_ch19_mastery_radar.png", ev["mastery_rates"]
        )

    assert summary_path.exists() and summary_path.stat().st_size > 80_000
    assert radar_path.exists() and radar_path.stat().st_size > 80_000


def test_cpp20_ch19_exercises_source_and_binary() -> None:
    """Verify C++20 source is registered in CMakeLists.txt and execute binary when built."""
    repo_root = Path(__file__).resolve().parent.parent
    cpp_src = repo_root / "src" / "ch19" / "os_chapter19_exercises.cpp"
    cmake_txt = (repo_root / "CMakeLists.txt").read_text(encoding="utf-8")
    assert cpp_src.exists()
    assert "ch19_os_chapter19_exercises" in cmake_txt

    bin_path = repo_root / "build" / "bin" / "ch19_os_chapter19_exercises"
    if not bin_path.exists():
        pytest.skip("ch19_os_chapter19_exercises binary is not built yet in this environment")

    res = subprocess.run([str(bin_path)], capture_output=True, text=True, env=os.environ.copy())
    assert res.returncode == 0
    assert "All Chapter 19 exercises verified successfully!" in res.stdout


def test_chapter19_notebook_structure_and_error_free_execution() -> None:
    """Verify 19/19_Exercises.ipynb exists, has Colab Cell 0, and executed cleanly."""
    nb_path = Path("19/19_Exercises.ipynb")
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

"""Tests for Chapter 17 Comprehensive Exercises (Theory, Figures, Notebook & C++20)."""

import json
import os
import subprocess
import warnings
from pathlib import Path

import pytest

from common import (
    Chapter17Quiz,
    Chapter17TheoryValidator,
    Day17aVolumeCatalog,
    Day17bLsCatalog,
    FatBasicsSimulator,
    FatBpbCatalog,
    FatBpbParser,
    FatDirEntryCatalog,
    FatDirEntryParser,
    FatIntroCatalog,
    LsCommandSimulator,
    VolumeLoaderSimulator,
    plot_chapter17_exercises_summary,
    plot_chapter17_mastery_radar,
)


def test_chapter17_quiz_structure_and_scoring() -> None:
    """Verify Chapter17Quiz has 10 questions (2 per section) and balanced answer keys."""
    quiz = Chapter17Quiz()
    assert len(quiz.questions) == 10

    section_counts: dict[str, int] = {}
    correct_indices: set[int] = set()
    for q in quiz.questions:
        section_counts[q.section] = section_counts.get(q.section, 0) + 1
        correct_indices.add(q.correct_index)
    assert section_counts == {"17.1": 2, "17.2": 2, "17.3": 2, "17.4": 2, "17.5": 2}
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


def test_chapter17_validators_17_1_to_17_3() -> None:
    """Verify Chapter17TheoryValidator for 17.1, 17.2, and 17.3."""
    slack = FatBasicsSimulator.small_file_experiment(1000, 100, 32768)
    v1 = {
        "allocated_bytes_1000x100": slack["allocated_bytes"],
        "slack_bytes_1000x100": slack["slack_bytes"],
        "efficiency_pct": slack["efficiency_pct"],
        "fat12_max_exclusive": 4085,
        "fat16_max_exclusive": 65525,
        "fat32_mask": FatBasicsSimulator.FAT32_MASK,
        "fat32_eoc_min": FatBasicsSimulator.FAT32_EOC_MIN,
        "pitfall_count": len(FatIntroCatalog.audit_pitfalls()),
    }
    ok1, msg1 = Chapter17TheoryValidator.validate_fat_intro(v1)
    assert ok1 is True and "正解" in msg1
    assert Chapter17TheoryValidator.validate_fat_intro(dict(v1, fat32_mask=0xFFFFFFFF))[0] is False

    unpacked_bpb = FatBpbCatalog.compute_unpacked_layout()
    sec = FatBpbParser.build_mikanos_demo_boot_sector()
    reg = FatBpbParser.compute_region_map(sec)
    v2 = {
        "packed_size": unpacked_bpb["packed_size"],
        "unpacked_size": unpacked_bpb["unpacked_size"],
        "padding_total": unpacked_bpb["unpacked_size"] - unpacked_bpb["packed_size"],
        "fat1_sector": reg["fat1_start_sector"],
        "fat1_offset": reg["fat1_byte_offset"],
        "fat2_sector": reg["fat2_start_sector"],
        "fat2_offset": reg["fat2_byte_offset"],
        "first_data_sector": reg["first_data_sector"],
        "first_data_offset": reg["first_data_byte_offset"],
        "count_of_clusters": reg["count_of_clusters"],
        "fat_size_32": reg["fat_size_sectors"],
        "pitfall_count": len(FatBpbCatalog.audit_pitfalls()),
    }
    ok2, msg2 = Chapter17TheoryValidator.validate_fat_bpb(v2)
    assert ok2 is True and "正解" in msg2
    assert Chapter17TheoryValidator.validate_fat_bpb(dict(v2, unpacked_size=90))[0] is False

    unpacked_de = FatDirEntryCatalog.compute_unpacked_layout()
    cdate = FatDirEntryParser.encode_dos_date(2026, 12, 31)
    ctime = FatDirEntryParser.encode_dos_time(14, 25, 44)
    v3 = {
        "dirent_size": unpacked_de["packed_size"],
        "packed_align": unpacked_de["packed_align"],
        "unpacked_align": unpacked_de["unpacked_align"],
        "attr_long_name": FatDirEntryParser.ATTR_LONG_NAME,
        "lfn_checksum_hello": FatDirEntryParser.lfn_checksum(b"HELLOW~1TXT"),
        "decoded_datetime": FatDirEntryParser.decode_dos_datetime(cdate, ctime, 150),
        "pitfall_count": len(FatDirEntryCatalog.audit_pitfalls()),
    }
    ok3, msg3 = Chapter17TheoryValidator.validate_fat_dirent(v3)
    assert ok3 is True and "正解" in msg3
    assert Chapter17TheoryValidator.validate_fat_dirent(dict(v3, lfn_checksum_hello=0x00))[0] is False


def test_chapter17_validators_17_4_to_17_5() -> None:
    """Verify Chapter17TheoryValidator for 17.4 (+ Column 17.1) and 17.5."""
    scenarios = {s["label"]: s for s in VolumeLoaderSimulator.column17_1_scenarios()}
    s200 = scenarios["200 MiB MikanOS disk.img (s=2)"]
    v4 = {
        "day17a_commits": len(Day17aVolumeCatalog.COMMITS),
        "day17a_add": sum(int(f["add"]) for f in Day17aVolumeCatalog.DIFF_FILES),
        "day17a_del": sum(int(f["del"]) for f in Day17aVolumeCatalog.DIFF_FILES),
        "cap_bytes": VolumeLoaderSimulator.CAP_BYTES,
        "mikanos_200mib_coverage_pct": s200["coverage_pct"],
        "fat32_min_clusters": VolumeLoaderSimulator.FAT32_MIN_CLUSTERS,
        "abi_arg_reg": "RCX",
        "loader_data_available": VolumeLoaderSimulator.is_memory_available("EfiLoaderData"),
        "pitfall_count": len(Day17aVolumeCatalog.audit_pitfalls()),
    }
    ok4, msg4 = Chapter17TheoryValidator.validate_volume_load(v4)
    assert ok4 is True and "正解" in msg4
    assert Chapter17TheoryValidator.validate_volume_load(dict(v4, loader_data_available=True))[0] is False

    c2 = LsCommandSimulator.cluster_sector_and_offset(2)
    c5 = LsCommandSimulator.cluster_sector_and_offset(5)
    entries = LsCommandSimulator.build_demo_root_entries()
    res_norm = LsCommandSimulator.simulate_ls(entries)
    res_bug = LsCommandSimulator.simulate_ls(entries, buggy_signed_e5=True)
    full_c2 = [
        {"raw": f"FILE{i:02d}  TXT".encode("ascii"), "attr": 0x20, "cluster": 100 + i, "size": 64, "kind": "file"}
        for i in range(32)
    ]
    extra_c3 = [
        {"raw": f"OVER{i:02d}  TXT".encode("ascii"), "attr": 0x20, "cluster": 200 + i, "size": 64, "kind": "file"}
        for i in range(4)
    ]
    res_single = LsCommandSimulator.simulate_ls(full_c2, follow_chain=False, chain_entries=[extra_c3])
    res_chain = LsCommandSimulator.simulate_ls(full_c2, follow_chain=True, chain_entries=[extra_c3])
    v5 = {
        "day17b_commits": len(Day17bLsCatalog.COMMITS),
        "day17b_add": sum(int(f["add"]) for f in Day17bLsCatalog.DIFF_FILES),
        "day17b_del": sum(int(f["del"]) for f in Day17bLsCatalog.DIFF_FILES),
        "cluster2_sector": c2["sector_num"],
        "cluster2_offset": c2["byte_offset"],
        "cluster5_sector": c5["sector_num"],
        "cluster5_offset": c5["byte_offset"],
        "entries_per_cluster": res_norm["entries_per_cluster"],
        "demo_ls_count": len(res_norm["lines"]),
        "buggy_e5_ls_count": len(res_bug["lines"]),
        "single_cluster_cap": len(res_single["lines"]),
        "chained_ls_count": len(res_chain["lines"]),
        "pitfall_count": len(Day17bLsCatalog.audit_pitfalls()),
    }
    ok5, msg5 = Chapter17TheoryValidator.validate_ls_command(v5)
    assert ok5 is True and "正解" in msg5
    assert Chapter17TheoryValidator.validate_ls_command(dict(v5, buggy_e5_ls_count=8))[0] is False


def test_chapter17_figures_generation_no_font_warnings(tmp_path: Path) -> None:
    """Verify both 300 DPI figures generate cleanly with zero UserWarnings."""
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        summary_path = plot_chapter17_exercises_summary(tmp_path / "fig17_ex1_exercises_summary.png")
        quiz = Chapter17Quiz()
        ev = quiz.evaluate({q.question_id: q.correct_index for q in quiz.questions})
        radar_path = plot_chapter17_mastery_radar(
            tmp_path / "fig17_ex2_ch17_mastery_radar.png", ev["mastery_rates"]
        )

    assert summary_path.exists() and summary_path.stat().st_size > 50_000
    assert radar_path.exists() and radar_path.stat().st_size > 50_000


def test_cpp20_ch17_exercises_source_and_binary() -> None:
    """Verify C++20 source is registered in CMakeLists.txt and execute binary when built."""
    repo_root = Path(__file__).resolve().parent.parent
    cpp_src = repo_root / "src" / "ch17" / "os_chapter17_exercises.cpp"
    cmake_txt = (repo_root / "CMakeLists.txt").read_text(encoding="utf-8")
    assert cpp_src.exists()
    assert "ch17_os_chapter17_exercises" in cmake_txt

    bin_path = repo_root / "build" / "bin" / "ch17_os_chapter17_exercises"
    if not bin_path.exists():
        pytest.skip("ch17_os_chapter17_exercises binary is not built yet in this environment")

    res = subprocess.run([str(bin_path)], capture_output=True, text=True, env=os.environ.copy())
    assert res.returncode == 0
    assert "All Chapter 17 exercises verified successfully!" in res.stdout


def test_chapter17_notebook_structure_and_error_free_execution() -> None:
    """Verify 17/17_Exercises.ipynb exists, has Colab Cell 0, and executed cleanly."""
    nb_path = Path("17/17_Exercises.ipynb")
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

"""Unit tests for Chapter 19.3: Overview of App Paging Execution (osbook_day19a)."""

from pathlib import Path
import warnings

import pytest

from common import (
    AppLoadingOverviewSimulator,
    Section19_3AppLoadingCatalog,
    generate_ch19_07_day19a_diff_and_address_space,
    generate_ch19_08_execute_file_e2e_pipeline,
    generate_ch19_09_page_overhead_and_audit_matrix,
)


def test_catalog_diff_and_audit_metadata() -> None:
    """Verify Section 19.3 grounded diff totals, constants, and E1-E6 pitfalls."""
    c = Section19_3AppLoadingCatalog.CONSTANTS
    assert c["kAppImageBase"] == 0xFFFF_8000_0000_0000
    assert c["kBookExampleAddr"] == 0xFFFF_8000_FFFF_0000
    assert c["kLargeBssBytes"] == 3 * 1024 * 1024
    assert c["kLargePages4K"] == 768
    assert c["kErrorInvalidFormat"] == 23
    assert c["kErrorFrameTooSmall"] == 24
    assert c["kErrorLastOfCode"] == 25

    assert len(Section19_3AppLoadingCatalog.COMMITS) == 11
    assert len(Section19_3AppLoadingCatalog.FILE_DIFF_SUMMARY) == 15
    assert sum(f["add"] for f in Section19_3AppLoadingCatalog.FILE_DIFF_SUMMARY) == 346
    assert sum(f["del"] for f in Section19_3AppLoadingCatalog.FILE_DIFF_SUMMARY) == 41
    assert len(Section19_3AppLoadingCatalog.PIPELINE_STAGES) == 7
    assert [p["id"] for p in Section19_3AppLoadingCatalog.audit_pitfalls()] == [
        "E1", "E2", "E3", "E4", "E5", "E6"
    ]


def test_split_indices_and_segment_page_count() -> None:
    """Verify 9+9+9+9+12 decomposition and 4 KiB page rounding."""
    base = AppLoadingOverviewSimulator.split_4level_indices(0xFFFF_8000_0000_0000)
    assert base == {"pml4": 256, "pdp": 0, "pd": 0, "pt": 0, "offset": 0}

    demo = AppLoadingOverviewSimulator.split_4level_indices(0xFFFF_8000_FFFF_0000)
    assert demo == {"pml4": 256, "pdp": 3, "pd": 511, "pt": 496, "offset": 0}

    assert AppLoadingOverviewSimulator.calc_segment_pages(0) == 0
    assert AppLoadingOverviewSimulator.calc_segment_pages(1) == 1
    assert AppLoadingOverviewSimulator.calc_segment_pages(4096) == 1
    assert AppLoadingOverviewSimulator.calc_segment_pages(4097) == 2
    assert AppLoadingOverviewSimulator.calc_segment_pages(3 * 1024 * 1024) == 768


def test_load_file_and_page_table_footprint() -> None:
    """Verify fat::LoadFile() exact/truncated reads and PDP/PD/PT counts."""
    ok = AppLoadingOverviewSimulator.simulate_load_file(2500, 1024, [5, 8, 6])
    assert ok["truncated"] is False and ok["loaded"] == 2500 and len(ok["steps"]) == 3

    short = AppLoadingOverviewSimulator.simulate_load_file(4096, 1024, [5, 8, 0x0FFF_FFFF])
    assert short["truncated"] is True and short["loaded"] == 2048

    rpn = AppLoadingOverviewSimulator.estimate_app_page_tables(0xFFFF_8000_0000_0000, 8192)
    assert rpn["data_pages"] == 2 and rpn["table_frames"] == 3 and rpn["total_frames"] == 5

    large = AppLoadingOverviewSimulator.estimate_app_page_tables(0xFFFF_8000_0000_0000, 3 * 1024 * 1024)
    assert large["data_pages"] == 768 and large["pt_tables"] == 2 and large["total_frames"] == 772


def test_execute_file_guards_and_audits() -> None:
    """Verify ET_EXEC / base guard, raw fallback, E2 leak, and E4 bypass."""
    raw = AppLoadingOverviewSimulator.simulate_execute_file("onlyhlt", False, 0, [], 0)
    assert raw["ok"] is True and raw["mode"] == "raw_binary"

    rel = AppLoadingOverviewSimulator.simulate_execute_file(
        "rel", True, 1, [{"p_type": 1, "p_vaddr": 0xFFFF_8000_0000_0000, "p_memsz": 4096}], 0
    )
    assert rel["ok"] is False and rel["error"] == "kInvalidFormat"

    low = AppLoadingOverviewSimulator.simulate_execute_file(
        "low", True, 2, [{"p_type": 1, "p_vaddr": 0x0010_0000, "p_memsz": 4096}], 0x0010_0000
    )
    assert low["ok"] is False and low["error"] == "kInvalidFormat"

    e2 = AppLoadingOverviewSimulator.simulate_execute_file(
        "e2", True, 2,
        [
            {"p_type": 1, "p_vaddr": 0xFFFF_8000_0000_0000, "p_memsz": 512 * 1024},
            {"p_type": 1, "p_vaddr": 0xFFFF_8000_0020_0000, "p_memsz": 512 * 1024},
        ],
        0xFFFF_8000_0000_0000,
        fail_on_seg_idx=1,
    )
    assert e2["ok"] is False and e2["error"] == "kNoEnoughMemory" and e2["leaked_frames"] == 131

    e4 = AppLoadingOverviewSimulator.simulate_execute_file(
        "e4", True, 2,
        [
            {"p_type": 1, "p_vaddr": 0xFFFF_8000_0000_0000, "p_memsz": 4096},
            {"p_type": 1, "p_vaddr": 0x0010_0000, "p_memsz": 4096},
        ],
        0xFFFF_8000_0000_0000,
    )
    assert e4["ok"] is True and e4["second_seg_low_addr"] is True


def test_generate_ch19_3_figures_without_warnings(tmp_path: Path) -> None:
    """Verify all 3 Section 19.3 figures render cleanly with zero UserWarnings."""
    f7 = tmp_path / "fig19_7.png"
    f8 = tmp_path / "fig19_8.png"
    f9 = tmp_path / "fig19_9.png"
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        generate_ch19_07_day19a_diff_and_address_space(f7)
        generate_ch19_08_execute_file_e2e_pipeline(f8)
        generate_ch19_09_page_overhead_and_audit_matrix(f9)
    for f in (f7, f8, f9):
        assert f.exists() and f.stat().st_size > 20_000

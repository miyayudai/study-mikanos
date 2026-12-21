"""Unit tests for Chapter 12.6: Blinking Text Cursor with Timer (osbook_day12f)."""

import json
import re
from pathlib import Path

import numpy as np
import pytest

from common import (
    Chapter12_6DiffCatalog,
    CursorTimerDriftAnalyzer,
    HidBootKeyboardReport,
    MikanOSDay12fSim,
    TextboxCursorWindowSim,
    generate_ch12_16_cursor_geometry_and_max_chars_17,
    generate_ch12_17_timer_blink_drift_and_cli_sti,
    generate_ch12_18_day12f_cursor_framebuffer_sim,
)


def test_osbook_day12f_diff_catalog() -> None:
    """Verify exact osbook_day12e -> osbook_day12f diff counts across all 3 files."""
    summary = Chapter12_6DiffCatalog.summary()
    assert summary == {
        "files_changed": 3,
        "total_added": 36,
        "total_deleted": 13,
        "net_delta": 23,
        "tag_added": 8,
        "tag_deleted": 12,
        "functional_added": 28,
        "functional_deleted": 1,
        "functional_net_delta": 27,
    }
    deltas = {d["file"]: d for d in Chapter12_6DiffCatalog.FILE_DELTAS}
    assert deltas["kernel/graphics.hpp"]["added"] == 0 and deltas["kernel/graphics.hpp"]["deleted"] == 2
    assert deltas["kernel/main.cpp"]["added"] == 36 and deltas["kernel/main.cpp"]["deleted"] == 9
    assert deltas["kernel/window.cpp"]["added"] == 0 and deltas["kernel/window.cpp"]["deleted"] == 2
    assert [c["sha"] for c in Chapter12_6DiffCatalog.COMMITS] == ["cb8a4b2", "7c1d20c", "d4cc19f"]


def test_draw_text_cursor_geometry_and_max_chars_17() -> None:
    """Verify cursor {7,15} at y=29, max_chars=17 padding, and max_chars=18 border corruption."""
    tw = TextboxCursorWindowSim()
    assert tw.max_chars == 17
    assert tw.cursor_rect(0) == (8, 29, 7, 15)
    assert tw.cursor_rect(17) == (144, 29, 7, 15)

    # Toggle cursor ON and OFF
    tw.draw_text_cursor(True)
    assert tw.is_cursor_rect_color(0, (0, 0, 0))
    assert tuple(int(v) for v in tw.fb.buffer[29, 8]) == (0, 0, 0)
    assert tuple(int(v) for v in tw.fb.buffer[44, 8]) == (255, 255, 255)
    tw.draw_text_cursor(False)
    assert tw.is_slot_clean_white(0)

    # Fill 18 chars -> saturated at 17, right padding/gap/bevel untouched
    for ch in "0123456789ABCDEFGH":
        tw.input_char(ch)
    assert tw.text_window_index == 17
    assert tw.current_text() == "0123456789ABCDEFG"
    assert tw.is_cursor_rect_color(17, (0, 0, 0))
    assert np.all(tw.fb.buffer[25:47, 151:155] == np.array([255, 255, 255], dtype=np.uint8))
    assert tuple(int(v) for v in tw.fb.buffer[35, 155]) == (198, 198, 198)
    assert tuple(int(v) for v in tw.fb.buffer[35, 156]) == (198, 198, 198)

    # Fault injection: omitting '- 1' lets index reach 18 and overwrites border x=152..158
    bad = TextboxCursorWindowSim(max_chars_override=18)
    for ch in "0123456789ABCDEFGH":
        bad.input_char(ch)
    assert bad.text_window_index == 18
    assert tuple(int(v) for v in bad.fb.buffer[35, 152]) == (0, 0, 0)
    assert tuple(int(v) for v in bad.fb.buffer[35, 155]) == (0, 0, 0)
    assert tuple(int(v) for v in bad.fb.buffer[35, 156]) == (0, 0, 0)
    assert tuple(int(v) for v in bad.fb.buffer[35, 158]) == (0, 0, 0)


def test_input_text_window_cursor_erase_and_ghosting_fault() -> None:
    """Verify DrawTextCursor(false) prevents y=29 ghost pixels on BackSpace."""
    ok = TextboxCursorWindowSim()
    ghost = TextboxCursorWindowSim()

    # Null char returns early without Draw()
    ev0 = ok.input_char(0)
    assert ev0["action"] == "ignore_null" and ev0["draw_called"] is False
    assert ok.draw_calls == 0

    for ch in ("A", "B", "\b"):
        ok.input_char(ch)
        ghost.input_char(ch, omit_cursor_erase_bug=True)

    assert ok.current_text() == "A" and ok.text_window_index == 1
    assert ok.is_cursor_rect_color(1, (0, 0, 0))
    assert ok.is_slot_clean_white(2)

    # Ghost fault leaves black cursor pixels at old slot 2 including y=29 overhang
    assert tuple(int(v) for v in ghost.fb.buffer[29, 24]) == (0, 0, 0)


def test_zero_drift_timer_rescheduling() -> None:
    """Verify timeout + kTimer05Sec stays drift-free vs naive CurrentTick() + kTimer05Sec."""
    res = CursorTimerDriftAnalyzer.compare_schedules(cycles=60, jitter_pattern=(1, 2, 3))
    assert res["cycles"] == 60
    assert all(err == 0 for err in res["zero_drift_error"])
    assert res["final_naive_drift_ticks"] == 117
    assert res["final_naive_drift_ms"] == 1170

    with pytest.raises(ValueError):
        CursorTimerDriftAnalyzer.compare_schedules(cycles=0)
    with pytest.raises(ValueError):
        CursorTimerDriftAnalyzer.compare_schedules(cycles=5, jitter_pattern=())


def test_day12f_e2e_blinking_cursor_desync_and_cli_sti() -> None:
    """Verify E2E schedule, non-XOR desync safety, cli/sti race guard, and GOP render."""
    # 1. cli/sti race check
    sim_unprot = MikanOSDay12fSim(use_cli_sti=False, start_tick=0)
    sim_unprot.advance_ticks(50, inject_irq_mid_push=True)
    assert sim_unprot.race_events == 1

    sim_prot = MikanOSDay12fSim(use_cli_sti=True, start_tick=0)
    sim_prot.advance_ticks(50, inject_irq_mid_push=True)
    assert sim_prot.race_events == 0

    # 2. E2E schedule with typing during cursor_visible == false (desync test)
    sim = MikanOSDay12fSim(start_tick=0)
    res = sim.run_schedule(
        [
            (50, "Timer#1 ON", None),
            (100, "Timer#2 OFF", None),
            (120, "Type 'a' while var=false", HidBootKeyboardReport.from_keys(0x04)),
            (150, "Timer#3 false->true", None),
            (200, "Timer#4 true->false", None),
        ]
    )
    assert res["textbox_text"] == "a"
    assert res["text_window_index"] == 1
    assert res["timer_toggles"] == 4
    assert res["trace"][2]["cursor_visible_var"] is False
    assert res["trace"][2]["cursor_drawn"] is True
    assert res["trace"][3]["cursor_visible_var"] is True
    assert res["trace"][3]["cursor_drawn"] is True
    assert res["trace"][4]["cursor_visible_var"] is False
    assert res["trace"][4]["cursor_drawn"] is False

    # 3. Full GOP desktop render check
    fb = sim.render_framebuffer()
    assert fb.buffer.shape == (400, 640, 3)
    assert tuple(int(v) for v in fb.buffer[224, 354]) == (132, 132, 132)
    assert tuple(int(v) for v in fb.buffer[110, 310]) == (0, 0, 132)


def test_ch12_6_figure_generation() -> None:
    """Verify all three Chapter 12.6 high-DPI figures are generated cleanly."""
    for fn in (
        generate_ch12_16_cursor_geometry_and_max_chars_17,
        generate_ch12_17_timer_blink_drift_and_cli_sti,
        generate_ch12_18_day12f_cursor_framebuffer_sim,
    ):
        path = Path(fn())
        assert path.exists(), f"Missing generated figure: {path}"
        assert path.stat().st_size > 50_000, f"Figure unexpectedly small: {path}"


def test_ch12_6_cpp_source_and_cmake_registration() -> None:
    """Verify Chapter 12.6 C++20 verification source and CMakeLists.txt target registration."""
    cpp_path = Path("src/ch12/os_chapter12_cursor.cpp")
    cmake_path = Path("CMakeLists.txt")
    assert cpp_path.is_file()
    assert cmake_path.is_file()

    cpp_text = cpp_path.read_text(encoding="utf-8")
    cmake_text = cmake_path.read_text(encoding="utf-8")
    assert "ch12_cursor" in cmake_text
    assert "src/ch12/os_chapter12_cursor.cpp" in cmake_text

    static_asserts = re.findall(r"static_assert\([^;]+\);", cpp_text)
    assert len(static_asserts) >= 25
    assert "MikanDay12fTextWindowMirror" in cpp_text
    assert "DrawTextCursor" in cpp_text
    assert "ProtectedTimerManagerSim" in cpp_text


def test_ch12_6_notebook_structure_and_error_free() -> None:
    """Verify Section 12.6 notebook exists, is valid JSON, and has zero execution errors."""
    nb_path = Path("12/12.6_Blinking_Text_Cursor_with_Timer.ipynb")
    assert nb_path.is_file(), f"Notebook {nb_path} does not exist yet"

    with open(nb_path, "r", encoding="utf-8") as f:
        nb_data = json.load(f)

    assert len(nb_data["cells"]) >= 11
    cell0_src = "".join(nb_data["cells"][0]["source"])
    assert "google.colab" in cell0_src and "ch12_cursor" in cell0_src

    for idx, cell in enumerate(nb_data["cells"]):
        if cell["cell_type"] == "code":
            assert cell.get("execution_count") is not None, f"Cell {idx} has not been executed"
            for output in cell.get("outputs", []):
                assert output.get("output_type") != "error", (
                    f"Execution error in cell {idx}: {output.get('ename')}: {output.get('evalue')}"
                )

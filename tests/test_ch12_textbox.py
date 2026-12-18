"""Unit tests for Chapter 12.5: Interactive Textbox (osbook_day12e)."""

import json
import re
import subprocess
from pathlib import Path

import numpy as np
import pytest

from common import (
    Chapter12_5DiffCatalog,
    HidBootKeyboardReport,
    MikanOSDay12eSim,
    TextboxWindowSim,
    generate_ch12_13_textbox_bevel_geometry_and_tocolor,
    generate_ch12_14_input_text_window_fsm_and_bounds,
    generate_ch12_15_day12e_textbox_framebuffer_sim,
    to_color_rgb,
)


def test_osbook_day12e_diff_catalog() -> None:
    """Verify exact osbook_day12d -> osbook_day12e diff counts across all 7 files."""
    summary = Chapter12_5DiffCatalog.summary()
    assert summary == {
        "files_changed": 7,
        "total_added": 80,
        "total_deleted": 29,
        "net_delta": 51,
        "tag_added": 12,
        "tag_deleted": 18,
        "functional_added": 68,
        "functional_deleted": 11,
        "functional_net_delta": 57,
    }
    deltas = {d["file"]: d for d in Chapter12_5DiffCatalog.FILE_DELTAS}
    assert deltas["kernel/graphics.hpp"]["added"] == 11 and deltas["kernel/graphics.hpp"]["deleted"] == 0
    assert deltas["kernel/window.hpp"]["added"] == 1 and deltas["kernel/window.hpp"]["deleted"] == 0
    assert deltas["kernel/window.cpp"]["added"] == 18 and deltas["kernel/window.cpp"]["deleted"] == 8
    assert deltas["kernel/main.cpp"]["added"] == 50 and deltas["kernel/main.cpp"]["deleted"] == 7
    assert deltas["kernel/keyboard.cpp"]["deleted"] == 8
    assert deltas["kernel/usb/classdriver/keyboard.cpp"]["deleted"] == 4
    assert deltas["kernel/usb/classdriver/keyboard.hpp"]["deleted"] == 2


def test_to_color_rgb_extraction_and_validation() -> None:
    """Verify constexpr ToColor(uint32_t) RGB channel extraction and bounds validation."""
    assert to_color_rgb(0x000000) == (0, 0, 0)
    assert to_color_rgb(0x848484) == (132, 132, 132)
    assert to_color_rgb(0xC6C6C6) == (198, 198, 198)
    assert to_color_rgb(0xFFFFFF) == (255, 255, 255)
    assert to_color_rgb(0x000084) == (0, 0, 132)
    assert to_color_rgb(0x2D76ED) == (45, 118, 237)
    assert to_color_rgb(0xFF123456) == (0x12, 0x34, 0x56)

    for bad in (-1, 0x1_0000_0000):
        with pytest.raises(ValueError):
            to_color_rgb(bad)


def test_draw_textbox_bevel_geometry_and_1px_border_behavior() -> None:
    """Verify Text Box Test 160x52 window layout, sunken 3D bevel, and 1px border coordinates."""
    tb = TextboxWindowSim()
    buf = tb.fb.buffer

    assert tb.WIN_W == 160 and tb.WIN_H == 52
    assert tb.TEXTBOX_POS == (4, 24) and tb.TEXTBOX_SIZE == (152, 24)
    assert tb.max_chars == 18

    # Top dark gray border: y=24, x in [4..155]
    assert np.all(buf[24, 4:156] == np.array([132, 132, 132], dtype=np.uint8))
    # Left dark gray border: x=4, y in [24..47]
    assert np.all(buf[24:48, 4] == np.array([132, 132, 132], dtype=np.uint8))
    # White interior: x in [5..154], y in [25..46]
    assert np.all(buf[25:47, 5:155] == np.array([255, 255, 255], dtype=np.uint8))
    # Bottom highlight border at pos + {0, 24} = y=48, x in [4..155]
    assert np.all(buf[48, 4:156] == np.array([198, 198, 198], dtype=np.uint8))
    # Right highlight border at pos + {152, 0} = x=156, y in [24..47]
    assert np.all(buf[24:48, 156] == np.array([198, 198, 198], dtype=np.uint8))
    # 1px gap (x=155 and y=47) retains DrawWindow 0xc6c6c6 background; outer black frame intact
    assert np.all(buf[25:48, 155] == np.array([198, 198, 198], dtype=np.uint8))
    assert np.all(buf[47, 5:156] == np.array([198, 198, 198], dtype=np.uint8))
    assert tuple(int(v) for v in buf[30, 159]) == (0, 0, 0)
    assert tuple(int(v) for v in buf[51, 50]) == (0, 0, 0)


def test_input_text_window_state_machine_and_bounds() -> None:
    """Verify InputTextWindow(char): c==0 noop, '\\b' white erasure, control filter, and 18-char cap."""
    tb = TextboxWindowSim()

    # 1. c == 0 must return early without calling Draw()
    ev_null = tb.input_char(0)
    assert ev_null["action"] == "ignore_null"
    assert ev_null["draw_called"] is False
    assert tb.draw_calls == 0

    # 2. BackSpace at index 0 must not underflow
    ev_bs0 = tb.input_char("\b")
    assert ev_bs0["action"] == "ignore_backspace_at_zero"
    assert tb.text_window_index == 0
    assert tb.draw_calls == 1

    # 3. Control characters < ' ' (0x20) must be rejected
    for ctrl in ("\n", "\t", chr(0x1F)):
        ev = tb.input_char(ctrl)
        assert ev["action"] == "ignore_control_char"
        assert tb.text_window_index == 0
        assert tb.is_slot_blank_white(0)

    # 4. Append characters and erase with BackSpace -> slot becomes pure 0xffffff
    for ch in "Hello!":
        tb.input_char(ch)
    assert tb.current_text() == "Hello!"
    assert tb.text_window_index == 6
    assert not tb.is_slot_blank_white(5)

    tb.input_char("\b")
    assert tb.current_text() == "Hello"
    assert tb.text_window_index == 5
    assert tb.is_slot_blank_white(5)

    # 5. Saturate at max_chars = 18 and confirm 3px white padding remains untouched
    for ch in "_0123456789ABCDEFGH":
        tb.input_char(ch)
    assert tb.text_window_index == 18
    assert len(tb.current_text()) == 18
    assert tb.current_text() == "Hello_0123456789AB"
    assert np.all(tb.fb.buffer[25:47, 5:8] == np.array([255, 255, 255], dtype=np.uint8))
    assert np.all(tb.fb.buffer[25:47, 152:155] == np.array([255, 255, 255], dtype=np.uint8))


def test_day12e_e2e_hid_to_textbox_and_framebuffer() -> None:
    """Verify E2E HID keyboard reports route through Message::kKeyPush into Text Box Test."""
    reports = [
        HidBootKeyboardReport.from_keys(modifier=0x02),                   # LShift hold
        HidBootKeyboardReport.from_keys(0x10, modifier=0x02),             # 'M'
        HidBootKeyboardReport.from_keys(0x0C, 0x0E, 0x04, 0x11),          # 'i','k','a','n'
        HidBootKeyboardReport.from_keys(0x12, 0x16, 0x1E, modifier=0x02), # 'O','S','!'
        HidBootKeyboardReport.from_keys(0x2A),                            # BackSpace ('!')
        HidBootKeyboardReport.from_keys(0x2C, 0x19, 0x1F),                # ' ','v','2'
        HidBootKeyboardReport.from_keys(),                                # Release
        HidBootKeyboardReport.from_keys(modifier=0x20),                   # RShift hold
        HidBootKeyboardReport.from_keys(0x20, modifier=0x20),             # RShift + '3' -> '#'
        HidBootKeyboardReport.from_keys(0x1E, 0x1F, 0x08),                # '1','2','e'
        HidBootKeyboardReport.from_keys(0x28),                            # Enter (ignored)
        HidBootKeyboardReport.from_keys(0x2F, 0x30),                      # '[',']'
        HidBootKeyboardReport.from_keys(0x04, 0x05, 0x06, modifier=0x02), # 'A','B','C' ('C' saturated)
    ]
    sim = MikanOSDay12eSim(start_tick=342)
    res = sim.run_reports(reports)

    assert res["observer_count"] == 1
    assert res["console_lines"] == ["Welcome to MikanOS!"]
    assert res["textbox_text"] == "MikanOS v2#12e[]AB"
    assert res["text_window_index"] == 18
    assert res["draw_layer_calls"] == 22

    fb = sim.render_framebuffer()
    assert fb.buffer.shape == (400, 640, 3)
    # Text Box Test is composited at (350, 200) -> dark border at (350+4, 200+24) = (354, 224)
    assert tuple(int(v) for v in fb.buffer[224, 354]) == (132, 132, 132)
    # Hello Window at (300, 100) -> title bar blue at (310, 110)
    assert tuple(int(v) for v in fb.buffer[110, 310]) == (0, 0, 132)


def test_ch12_5_figure_generation() -> None:
    """Verify all three Chapter 12.5 high-DPI figures are generated cleanly."""
    paths = [
        generate_ch12_13_textbox_bevel_geometry_and_tocolor(),
        generate_ch12_14_input_text_window_fsm_and_bounds(),
        generate_ch12_15_day12e_textbox_framebuffer_sim(),
    ]
    for p in paths:
        path = Path(p)
        assert path.exists(), f"Missing generated figure: {path}"
        assert path.stat().st_size > 50_000, f"Figure unexpectedly small: {path}"


def test_ch12_5_cpp_source_and_cmake_registration() -> None:
    """Verify Chapter 12.5 C++20 verification source and CMakeLists.txt target registration."""
    cpp_path = Path("src/ch12/os_chapter12_textbox.cpp")
    cmake_path = Path("CMakeLists.txt")
    assert cpp_path.is_file()
    assert cmake_path.is_file()

    cpp_text = cpp_path.read_text(encoding="utf-8")
    cmake_text = cmake_path.read_text(encoding="utf-8")
    assert "ch12_textbox" in cmake_text
    assert "src/ch12/os_chapter12_textbox.cpp" in cmake_text

    static_asserts = re.findall(r"static_assert\([^;]+\);", cpp_text)
    assert len(static_asserts) >= 20
    assert "MikanDay12eTextWindowMirror" in cpp_text
    assert "DrawTextbox" in cpp_text


def test_ch12_5_cpp_executable() -> None:
    """Verify C++20 standalone executable runs and passes all assertions."""
    exe_path = Path("build/bin/ch12_textbox")
    if not exe_path.exists():
        subprocess.run(
            ["cmake", "--build", "build", "--target", "ch12_textbox"],
            check=True,
        )
    result = subprocess.run([str(exe_path)], capture_output=True, text=True, check=True)
    assert result.returncode == 0
    assert "All C++20 Chapter 12.5 Assertions PASSED Successfully!" in result.stdout


def test_ch12_5_notebook_structure_and_error_free() -> None:
    """Verify Section 12.5 notebook exists, is valid JSON, and has zero execution errors."""
    nb_path = Path("12/12.5_Drawing_Interactive_Textbox.ipynb")
    assert nb_path.is_file(), f"Notebook {nb_path} does not exist yet"

    with open(nb_path, "r", encoding="utf-8") as f:
        nb_data = json.load(f)

    assert len(nb_data["cells"]) >= 11
    cell0_src = "".join(nb_data["cells"][0]["source"])
    assert "google.colab" in cell0_src and "ch12_textbox" in cell0_src

    for idx, cell in enumerate(nb_data["cells"]):
        if cell["cell_type"] == "code":
            assert cell.get("execution_count") is not None, f"Cell {idx} has not been executed"
            for output in cell.get("outputs", []):
                assert output.get("output_type") != "error", (
                    f"Execution error in cell {idx}: {output.get('ename')}: {output.get('evalue')}"
                )

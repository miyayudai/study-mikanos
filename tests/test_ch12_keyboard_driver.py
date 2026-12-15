"""Unit tests for Chapter 12.3: USB HID Keyboard Driver (osbook_day12c)."""

import json
import re
import subprocess
from pathlib import Path

import pytest

from common import (
    Chapter12_3DiffCatalog,
    HIDKeyboardDriverSim,
    HidBootKeyboardReport,
    HidKeycodeMapper,
    KEYCODE_MAP_DAY12C,
    KeyMessageLayoutAnalyzer,
    MikanOSDay12cSim,
    generate_ch12_07_usb_hid_boot_report_and_diff_detection,
    generate_ch12_08_hid_usage_table_and_message_layout,
    generate_ch12_09_day12c_typing_console_framebuffer_sim,
)


def test_osbook_day12c_diff_catalog() -> None:
    """Verify exact osbook_day12b -> osbook_day12c diff counts across all 9 files."""
    summary = Chapter12_3DiffCatalog.summary()
    assert summary == {
        "files_changed": 9,
        "functional_files_changed": 5,
        "tag_cleanup_files": 4,
        "total_added": 67,
        "total_deleted": 16,
        "net_delta": 51,
    }
    deltas = {d["file"]: d for d in Chapter12_3DiffCatalog.FILE_DELTAS}
    assert deltas["kernel/Makefile"]["added"] == 1 and deltas["kernel/Makefile"]["deleted"] == 1
    assert deltas["kernel/keyboard.hpp"]["added"] == 12
    assert deltas["kernel/keyboard.cpp"]["added"] == 38
    assert deltas["kernel/message.hpp"]["added"] == 6
    assert deltas["kernel/main.cpp"]["added"] == 10 and deltas["kernel/main.cpp"]["deleted"] == 7


def test_hid_boot_keyboard_report_and_6kro() -> None:
    """Verify 8-byte Boot Protocol report encoding, modifier bitmask, and 6KRO rollover error."""
    rep = HidBootKeyboardReport.from_keys(0x04, 0x05, 0x1E, modifier=0b0010_0101)
    raw = rep.to_bytes()
    assert len(raw) == 8
    assert raw == bytes([0x25, 0x00, 0x04, 0x05, 0x1E, 0x00, 0x00, 0x00])
    assert HidBootKeyboardReport.from_bytes(raw) == rep
    assert rep.active_modifiers() == ["LCtrl", "LAlt", "RShift"]
    assert rep.has_rollover_error() is False

    rep_over = HidBootKeyboardReport.from_keys(0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A)
    assert rep_over.has_rollover_error() is True
    assert rep_over.keycodes == (1, 1, 1, 1, 1, 1)

    with pytest.raises(ValueError):
        HidBootKeyboardReport.from_bytes(b"\x00\x00\x04")


def test_keycode_map_day12c_exact_table() -> None:
    """Verify all 256 entries of `keycode_map[256]` match `osbook_day12c:kernel/keyboard.cpp`."""
    assert len(KEYCODE_MAP_DAY12C) == 256
    assert HidKeycodeMapper.mapped_count() == 71

    for i in range(26):
        assert KEYCODE_MAP_DAY12C[0x04 + i] == ord("a") + i
    for i in range(9):
        assert KEYCODE_MAP_DAY12C[0x1E + i] == ord("1") + i
    assert KEYCODE_MAP_DAY12C[0x27] == ord("0")

    assert KEYCODE_MAP_DAY12C[0x28] == ord("\n")
    assert KEYCODE_MAP_DAY12C[0x29] == 0x08  # Esc quirk in day12c
    assert KEYCODE_MAP_DAY12C[0x2A] == 0x08  # Backspace
    assert KEYCODE_MAP_DAY12C[0x2B] == ord("\t")
    assert KEYCODE_MAP_DAY12C[0x2C] == ord(" ")
    assert KEYCODE_MAP_DAY12C[0x32] == ord("#")
    assert KEYCODE_MAP_DAY12C[0x38] == ord("/")

    assert KEYCODE_MAP_DAY12C[0x54] == ord("/")
    assert KEYCODE_MAP_DAY12C[0x58] == ord("\n")
    assert KEYCODE_MAP_DAY12C[0x62] == ord("0")
    assert KEYCODE_MAP_DAY12C[0x64] == ord("\\")
    assert KEYCODE_MAP_DAY12C[0x67] == ord("=")

    # Unmapped / control / function / modifier IDs must be 0
    for zero_kc in [0x00, 0x01, 0x02, 0x03, 0x39, 0x3A, 0x4F, 0x65, 0x66, *range(0x68, 256)]:
        assert KEYCODE_MAP_DAY12C[zero_kc] == 0


def test_hid_keyboard_driver_edge_detection_and_byte0_bug() -> None:
    """Verify OnDataReceived edge detection, slot shifting, max observers, and prev_buf[0] bug."""
    drv_12c = HIDKeyboardDriverSim(interface_index=1)
    setup = drv_12c.on_endpoints_configured()
    assert setup == {
        "bmRequestType": 0x21,
        "bRequest": 0x0B,
        "wValue": 0,
        "wIndex": 1,
        "wLength": 0,
    }
    assert drv_12c.initialize_phase == 1
    assert drv_12c.on_control_completed() is True
    assert drv_12c.initialize_phase == 2
    assert drv_12c.interrupt_in_requests == 1

    seen_12c: list[int] = []
    drv_12c.subscribe_key_push(seen_12c.append)

    # Hold suppression & slot shift invariance ([A, B] -> [B, 0])
    drv_12c.on_interrupt_completed(HidBootKeyboardReport.from_keys(0x04), bug_scan_from_byte0=True)
    drv_12c.on_interrupt_completed(HidBootKeyboardReport.from_keys(0x04, 0x05), bug_scan_from_byte0=True)
    r_shift = drv_12c.on_interrupt_completed(HidBootKeyboardReport.from_keys(0x05), bug_scan_from_byte0=True)
    assert r_shift["notified_keycodes"] == []
    assert r_shift["skipped_held"] == [0x05]
    assert seen_12c == [0x04, 0x05]

    # Fault: day12c scans prev_buf from Byte 0 -> LAlt (0x04) drops 'a' (0x04), LGUI (0x08) drops 'e' (0x08)
    drv_12c.on_interrupt_completed(HidBootKeyboardReport.from_keys(modifier=0x04), bug_scan_from_byte0=True)
    r_lalt_a = drv_12c.on_interrupt_completed(
        HidBootKeyboardReport.from_keys(0x04, modifier=0x04), bug_scan_from_byte0=True
    )
    assert r_lalt_a["notified_keycodes"] == []
    assert r_lalt_a["suppressed_by_byte01_bug"] == [0x04]

    # Fixed scan starting at prev_buf.begin() + 2 preserves LAlt + 'a'
    drv_fix = HIDKeyboardDriverSim()
    drv_fix.on_endpoints_configured()
    drv_fix.on_control_completed()
    drv_fix.on_interrupt_completed(HidBootKeyboardReport.from_keys(modifier=0x04), bug_scan_from_byte0=False)
    r_fixed = drv_fix.on_interrupt_completed(
        HidBootKeyboardReport.from_keys(0x04, modifier=0x04), bug_scan_from_byte0=False
    )
    assert r_fixed["notified_keycodes"] == [0x04]
    assert r_fixed["suppressed_by_byte01_bug"] == []

    # Max 4 observers limit
    for _ in range(3):
        drv_12c.subscribe_key_push(lambda _k: None)
    with pytest.raises(OverflowError):
        drv_12c.subscribe_key_push(lambda _k: None)


def test_key_message_layout_and_init_order_invariant() -> None:
    """Verify 24B Message layout, safe init ordering, F1 ignore, and Backspace 0x08 quirk."""
    layout = KeyMessageLayoutAnalyzer.layout_summary()
    assert layout["sizeof"] == 24
    assert layout["alignof"] == 8
    assert layout["enum_values"] == {"kInterruptXHCI": 0, "kTimerTimeout": 1, "kKeyPush": 2}

    seq = [
        HidBootKeyboardReport.from_keys(0x10),  # m
        HidBootKeyboardReport.from_keys(0x0C),  # i
        HidBootKeyboardReport.from_keys(0x0E),  # k
        HidBootKeyboardReport.from_keys(0x04),  # a
        HidBootKeyboardReport.from_keys(0x11),  # n
        HidBootKeyboardReport.from_keys(0x2C),  # space
        HidBootKeyboardReport.from_keys(0x1E, 0x1F, 0x20),  # 1,2,3
        HidBootKeyboardReport.from_keys(0x3A),  # F1 -> ascii=0 ignored
        HidBootKeyboardReport.from_keys(0x28),  # Enter -> '\n'
        HidBootKeyboardReport.from_keys(0x04, 0x05, 0x06),  # a,b,c
    ]
    sim_ok = MikanOSDay12cSim(init_order_bug=False, start_tick=165)
    res_ok = sim_ok.run_reports(seq)
    assert res_ok["observer_count"] == 1
    assert res_ok["console_lines"] == ["Welcome to MikanOS!", "mikan 123", "abc"]
    assert res_ok["ignored_unmapped"] == [0x3A]
    assert res_ok["displayed_str"] == "0000000185"

    # Reversed order bug: ProcessEvents runs before InitializeKeyboard
    sim_bug = MikanOSDay12cSim(init_order_bug=True, start_tick=165)
    res_bug = sim_bug.run_reports(seq)
    assert res_bug["observer_count"] == 0
    assert res_bug["console_lines"] == ["Welcome to MikanOS!", ""]

    # Backspace 0x2A emits 0x08 into Console::PutString
    sim_bs = MikanOSDay12cSim()
    res_bs = sim_bs.run_reports([HidBootKeyboardReport.from_keys(0x2A)])
    assert res_bs["printed_chars"] == ["\b"]


def test_ch12_3_figure_generation() -> None:
    """Verify all three Chapter 12.3 high-DPI figures are generated cleanly."""
    paths = [
        generate_ch12_07_usb_hid_boot_report_and_diff_detection(),
        generate_ch12_08_hid_usage_table_and_message_layout(),
        generate_ch12_09_day12c_typing_console_framebuffer_sim(),
    ]
    for p in paths:
        path = Path(p)
        assert path.exists(), f"Missing generated figure: {path}"
        assert path.stat().st_size > 50_000, f"Figure unexpectedly small: {path}"


def test_ch12_3_cpp_source_and_cmake_registration() -> None:
    """Verify Chapter 12.3 C++20 verification source and CMakeLists.txt target registration."""
    cpp_path = Path("src/ch12/os_chapter12_keyboard_driver.cpp")
    cmake_path = Path("CMakeLists.txt")
    assert cpp_path.is_file()
    assert cmake_path.is_file()

    cpp_text = cpp_path.read_text(encoding="utf-8")
    cmake_text = cmake_path.read_text(encoding="utf-8")
    assert "ch12_usb_keyboard_driver" in cmake_text
    assert "src/ch12/os_chapter12_keyboard_driver.cpp" in cmake_text

    static_asserts = re.findall(r"static_assert\([^;]+\);", cpp_text)
    assert len(static_asserts) >= 20
    assert "HIDKeyboardDriverMirror" in cpp_text
    assert "kKeyPush" in cpp_text


def test_ch12_3_cpp_executable() -> None:
    """Verify C++20 standalone executable runs and passes all assertions."""
    exe_path = Path("build/bin/ch12_usb_keyboard_driver")
    if not exe_path.exists():
        subprocess.run(
            ["cmake", "--build", "build", "--target", "ch12_usb_keyboard_driver"],
            check=True,
        )
    result = subprocess.run([str(exe_path)], capture_output=True, text=True, check=True)
    assert result.returncode == 0
    assert "All C++20 Chapter 12.3 Assertions PASSED Successfully!" in result.stdout


def test_ch12_3_notebook_structure_and_error_free() -> None:
    """Verify Section 12.3 notebook exists, is valid JSON, and has zero execution errors."""
    nb_path = Path("12/12.3_USB_HID_Keyboard_Driver.ipynb")
    assert nb_path.is_file(), f"Notebook {nb_path} does not exist yet"

    with open(nb_path, "r", encoding="utf-8") as f:
        nb_data = json.load(f)

    assert len(nb_data["cells"]) >= 11
    for idx, cell in enumerate(nb_data["cells"]):
        if cell["cell_type"] == "code":
            assert cell.get("execution_count") is not None, f"Cell {idx} has not been executed"
            for output in cell.get("outputs", []):
                assert output.get("output_type") != "error", (
                    f"Execution error in cell {idx}: {output.get('ename')}: {output.get('evalue')}"
                )

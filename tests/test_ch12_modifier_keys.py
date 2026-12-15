"""Unit tests for Chapter 12.4: Modifier Keys (osbook_day12d)."""

import json
import re
import subprocess
from pathlib import Path

import pytest

from common import (
    Chapter12_4DiffCatalog,
    HIDKeyboardDriverDay12dSim,
    HidBootKeyboardReport,
    KEYCODE_MAP_DAY12C,
    KEYCODE_MAP_SHIFTED_DAY12D,
    MikanOSDay12cSim,
    MikanOSDay12dSim,
    ModifierBitMaskCatalog,
    ModifierMessageLayoutAnalyzer,
    ShiftedKeycodeMapper,
    generate_ch12_10_modifier_bitmask_and_begin_plus2_fix,
    generate_ch12_11_keycode_map_shifted_and_message_24b,
    generate_ch12_12_day12d_shifted_typing_framebuffer_sim,
)


def test_osbook_day12d_diff_catalog() -> None:
    """Verify exact osbook_day12c -> osbook_day12d diff counts across all 4 files."""
    summary = Chapter12_4DiffCatalog.summary()
    assert summary == {
        "files_changed": 4,
        "total_added": 51,
        "total_deleted": 9,
        "net_delta": 42,
        "tag_added": 10,
        "functional_added": 41,
    }
    deltas = {d["file"]: d for d in Chapter12_4DiffCatalog.FILE_DELTAS}
    assert deltas["kernel/keyboard.cpp"]["added"] == 37 and deltas["kernel/keyboard.cpp"]["deleted"] == 2
    assert deltas["kernel/message.hpp"]["added"] == 1 and deltas["kernel/message.hpp"]["deleted"] == 0
    assert deltas["kernel/usb/classdriver/keyboard.cpp"]["added"] == 9
    assert deltas["kernel/usb/classdriver/keyboard.cpp"]["deleted"] == 5
    assert deltas["kernel/usb/classdriver/keyboard.hpp"]["added"] == 4
    assert deltas["kernel/usb/classdriver/keyboard.hpp"]["deleted"] == 2


def test_modifier_bitmask_catalog_and_validation() -> None:
    """Verify all 8 Byte-0 bitmasks, Shift/Ctrl/Alt/GUI decoding, and collision detection."""
    masks = [spec["mask"] for spec in ModifierBitMaskCatalog.BIT_SPECS]
    assert masks == [0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80]
    assert sum(masks) == 0xFF

    assert ModifierBitMaskCatalog.is_shift(0x02) is True
    assert ModifierBitMaskCatalog.is_shift(0x20) is True
    assert ModifierBitMaskCatalog.is_shift(0x22) is True
    assert ModifierBitMaskCatalog.is_shift(0x03) is True
    assert ModifierBitMaskCatalog.is_shift(0x01 | 0x04 | 0x08 | 0x10 | 0x40 | 0x80) is False

    assert ModifierBitMaskCatalog.is_ctrl(0x11) is True
    assert ModifierBitMaskCatalog.is_alt(0x44) is True
    assert ModifierBitMaskCatalog.is_gui(0x88) is True

    decoded = ModifierBitMaskCatalog.decode_flags(0x25)
    assert decoded["binary"] == "0b00100101"
    assert decoded["active"] == ["LCtrl", "LAlt", "RShift"]
    assert decoded["shift"] is True and decoded["ctrl"] is True and decoded["alt"] is True and decoded["gui"] is False

    col_rshift = ModifierBitMaskCatalog.colliding_usage_id(0x20)
    assert col_rshift is not None and col_rshift["unshifted_char"] == "3" and col_rshift["shifted_char"] == "#"
    assert ModifierBitMaskCatalog.colliding_usage_id(0x04)["unshifted_char"] == "a"  # type: ignore[index]
    assert ModifierBitMaskCatalog.colliding_usage_id(0x01) is None

    for bad in (-1, 256):
        with pytest.raises(ValueError):
            ModifierBitMaskCatalog.is_shift(bad)


def test_keycode_map_shifted_exact_table_and_diff() -> None:
    """Verify all 256 entries of `keycode_map_shifted[256]` match `osbook_day12d:kernel/keyboard.cpp`."""
    assert len(KEYCODE_MAP_SHIFTED_DAY12D) == 256
    assert ShiftedKeycodeMapper.diff_summary() == {
        "mapped_unshifted": 71,
        "mapped_shifted": 71,
        "changed_count": 48,
        "changed_letters": 26,
        "changed_digits": 10,
        "changed_symbols": 12,
        "invariant_nonzero_count": 23,
        "invariant_main_ctrl": 5,
        "invariant_keypad_and_nonus": 18,
    }

    for i in range(26):
        assert KEYCODE_MAP_SHIFTED_DAY12D[0x04 + i] == ord("A") + i
    for kc, ch in zip(range(0x1E, 0x28), "!@#$%^&*()"):
        assert KEYCODE_MAP_SHIFTED_DAY12D[kc] == ord(ch)

    symbol_pairs = {
        0x2D: "_",
        0x2E: "+",
        0x2F: "{",
        0x30: "}",
        0x31: "|",
        0x32: "~",
        0x33: ":",
        0x34: '"',
        0x35: "~",
        0x36: "<",
        0x37: ">",
        0x38: "?",
    }
    for kc, sym in symbol_pairs.items():
        assert KEYCODE_MAP_SHIFTED_DAY12D[kc] == ord(sym)

    # Control/Space & Keypad/Non-US remain Shift-invariant
    for kc in [0x28, 0x29, 0x2A, 0x2B, 0x2C, *range(0x54, 0x65), 0x67]:
        assert KEYCODE_MAP_SHIFTED_DAY12D[kc] == KEYCODE_MAP_DAY12C[kc] != 0

    for kc in [0x00, 0x01, 0x02, 0x03, 0x39, 0x3A, 0x65, 0x66, *range(0x68, 256)]:
        assert KEYCODE_MAP_SHIFTED_DAY12D[kc] == 0

    tr_ctrl = ShiftedKeycodeMapper.translate(ModifierBitMaskCatalog.K_LCONTROL, 0x07)
    assert tr_ctrl["ascii_code"] == ord("d")
    assert tr_ctrl["ctrl_code"] == 0x04

    with pytest.raises(ValueError):
        ShiftedKeycodeMapper.translate(0x00, 256)


def test_hid_keyboard_driver_day12d_begin_plus_2_and_observer_signature() -> None:
    """Verify `(modifier, keycode)` callback, max observers, and begin()+2 fix across collisions."""
    collision_cases = [
        (0x04, 0x04, "a"),  # LAlt + 'a'
        (0x08, 0x08, "e"),  # LGUI + 'e'
        (0x10, 0x10, "m"),  # RCtrl + 'm'
        (0x20, 0x20, "#"),  # RShift + '3' -> '#'
        (0x22, 0x22, "%"),  # LShift|RShift + '5' -> '%'
    ]
    for mod, kc, expected_ch in collision_cases:
        drv_bug = HIDKeyboardDriverDay12dSim()
        drv_fix = HIDKeyboardDriverDay12dSim()
        seen_fix: list[tuple[int, int]] = []
        drv_fix.subscribe_key_push(lambda m, k: seen_fix.append((m, k)))

        drv_bug.on_interrupt_completed(HidBootKeyboardReport.from_keys(modifier=mod), bug_scan_from_byte0=True)
        drv_fix.on_interrupt_completed(HidBootKeyboardReport.from_keys(modifier=mod), bug_scan_from_byte0=False)

        r_bug = drv_bug.on_interrupt_completed(
            HidBootKeyboardReport.from_keys(kc, modifier=mod), bug_scan_from_byte0=True
        )
        r_fix = drv_fix.on_interrupt_completed(
            HidBootKeyboardReport.from_keys(kc, modifier=mod), bug_scan_from_byte0=False
        )

        assert r_bug["notified_events"] == []
        assert r_bug["suppressed_by_byte01_bug"] == [kc]
        assert r_fix["notified_events"] == [(mod, kc)]
        assert seen_fix == [(mod, kc)]
        assert ShiftedKeycodeMapper.translate(mod, kc)["char"] == expected_ch

    # Modifier-only silence, late-Shift hold, and slot shift under Shift
    drv = HIDKeyboardDriverDay12dSim()
    events: list[tuple[int, int]] = []
    drv.subscribe_key_push(lambda m, k: events.append((m, k)))
    drv.on_interrupt_completed(HidBootKeyboardReport.from_keys(modifier=0x02))  # LShift alone
    assert events == []

    drv.on_interrupt_completed(HidBootKeyboardReport.from_keys())
    drv.on_interrupt_completed(HidBootKeyboardReport.from_keys(0x04, modifier=0x00))  # 'a'
    drv.on_interrupt_completed(HidBootKeyboardReport.from_keys(0x04, modifier=0x02))  # add LShift while holding 'a'
    assert events == [(0x00, 0x04)]

    drv.on_interrupt_completed(HidBootKeyboardReport.from_keys(0x04, 0x05, modifier=0x02))  # +'b' -> 'B'
    drv.on_interrupt_completed(HidBootKeyboardReport.from_keys(0x05, modifier=0x02))        # release 'a', 'b' shifts slot
    assert events == [(0x00, 0x04), (0x02, 0x05)]

    for _ in range(3):
        drv.subscribe_key_push(lambda _m, _k: None)
    with pytest.raises(OverflowError):
        drv.subscribe_key_push(lambda _m, _k: None)


def test_modifier_message_layout_and_e2e_typing() -> None:
    """Verify 24B Message invariance and E2E mixed-case/symbol typing (`day12d` vs `day12c`)."""
    layout = ModifierMessageLayoutAnalyzer.layout_summary()
    assert layout["sizeof"] == 24
    assert layout["alignof"] == 8
    assert layout["keyboard_struct_size"] == 3
    assert [f["offset"] for f in layout["keyboard_fields"]] == [0, 4, 8, 9, 10, 11]

    seq = [
        HidBootKeyboardReport.from_keys(modifier=0x02),
        HidBootKeyboardReport.from_keys(0x0B, modifier=0x02),             # H
        HidBootKeyboardReport.from_keys(0x08, 0x0F),                      # e, l
        HidBootKeyboardReport.from_keys(),
        HidBootKeyboardReport.from_keys(0x0F, 0x12, 0x36, 0x2C),          # l, o, ',', ' '
        HidBootKeyboardReport.from_keys(0x10, modifier=0x20),             # M
        HidBootKeyboardReport.from_keys(0x0C, 0x0E, 0x04, 0x11),          # i, k, a, n
        HidBootKeyboardReport.from_keys(0x12, 0x16, 0x1E, modifier=0x02), # O, S, !
        HidBootKeyboardReport.from_keys(0x2C),                            # ' '
        HidBootKeyboardReport.from_keys(modifier=0x20),                   # hold RShift
        HidBootKeyboardReport.from_keys(0x20, modifier=0x20),             # #
        HidBootKeyboardReport.from_keys(0x1E, 0x28),                      # 1, \n
        HidBootKeyboardReport.from_keys(0x2F),                            # [
        HidBootKeyboardReport.from_keys(0x06, 0x2E, modifier=0x02),       # C, +
        HidBootKeyboardReport.from_keys(modifier=0x02),
        HidBootKeyboardReport.from_keys(0x2E, modifier=0x02),             # +
        HidBootKeyboardReport.from_keys(0x1F, 0x27, 0x30, 0x2C),          # 2, 0, ], ' '
        HidBootKeyboardReport.from_keys(modifier=0x02),
        HidBootKeyboardReport.from_keys(0x1F, modifier=0x02),             # @
        HidBootKeyboardReport.from_keys(0x59, modifier=0x02),             # KP1 -> '1'
        HidBootKeyboardReport.from_keys(0x04, modifier=0x01),             # Ctrl+'a'
    ]
    sim_12d = MikanOSDay12dSim(fix_begin_plus_2=True, start_tick=168)
    res_12d = sim_12d.run_reports(seq)
    assert res_12d["observer_count"] == 1
    assert res_12d["console_lines"] == ["Welcome to MikanOS!", "Hello, MikanOS! #1", "[C++20] @1a"]
    assert res_12d["delivered_messages"][-1]["modifier"] == 0x01
    assert res_12d["delivered_messages"][-1]["keycode"] == 0x04
    assert res_12d["delivered_messages"][-1]["ascii"] == ord("a")

    sim_12c = MikanOSDay12cSim(bug_scan_from_byte0=True, start_tick=168)
    res_12c = sim_12c.run_reports(seq)
    assert res_12c["console_lines"] == ["Welcome to MikanOS!", "hello, mikanos1 1", "[c==20] 21a"]
    assert res_12c["suppressed_by_byte01_bug"] == [0x20]


def test_ch12_4_figure_generation() -> None:
    """Verify all three Chapter 12.4 high-DPI figures are generated cleanly."""
    paths = [
        generate_ch12_10_modifier_bitmask_and_begin_plus2_fix(),
        generate_ch12_11_keycode_map_shifted_and_message_24b(),
        generate_ch12_12_day12d_shifted_typing_framebuffer_sim(),
    ]
    for p in paths:
        path = Path(p)
        assert path.exists(), f"Missing generated figure: {path}"
        assert path.stat().st_size > 50_000, f"Figure unexpectedly small: {path}"


def test_ch12_4_cpp_source_and_cmake_registration() -> None:
    """Verify Chapter 12.4 C++20 verification source and CMakeLists.txt target registration."""
    cpp_path = Path("src/ch12/os_chapter12_modifier_keys.cpp")
    cmake_path = Path("CMakeLists.txt")
    assert cpp_path.is_file()
    assert cmake_path.is_file()

    cpp_text = cpp_path.read_text(encoding="utf-8")
    cmake_text = cmake_path.read_text(encoding="utf-8")
    assert "ch12_modifier_keys" in cmake_text
    assert "src/ch12/os_chapter12_modifier_keys.cpp" in cmake_text

    static_asserts = re.findall(r"static_assert\([^;]+\);", cpp_text)
    assert len(static_asserts) >= 25
    assert "HIDKeyboardDriverDay12dMirror" in cpp_text
    assert "kKeycodeMapShifted" in cpp_text


def test_ch12_4_cpp_executable() -> None:
    """Verify C++20 standalone executable runs and passes all assertions."""
    exe_path = Path("build/bin/ch12_modifier_keys")
    if not exe_path.exists():
        subprocess.run(
            ["cmake", "--build", "build", "--target", "ch12_modifier_keys"],
            check=True,
        )
    result = subprocess.run([str(exe_path)], capture_output=True, text=True, check=True)
    assert result.returncode == 0
    assert "All C++20 Chapter 12.4 Assertions PASSED Successfully!" in result.stdout


def test_ch12_4_notebook_structure_and_error_free() -> None:
    """Verify Section 12.4 notebook exists, is valid JSON, and has zero execution errors."""
    nb_path = Path("12/12.4_Handling_Modifier_Keys_Shift_Ctrl.ipynb")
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

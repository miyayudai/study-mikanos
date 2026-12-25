"""Tests for Chapter 12 Comprehensive Exercises (Theory, C++20 Verification & Quiz)."""

import json
import subprocess
from pathlib import Path

from common import (
    Chapter12Quiz,
    Chapter12TheoryValidator,
    CursorTimerDriftAnalyzer,
    DescriptionHeaderLayoutAnalyzer,
    FADTLayoutAnalyzer,
    HidBootKeyboardReport,
    HidKeycodeMapper,
    HIDKeyboardDriverDay12dSim,
    HIDKeyboardDriverSim,
    KeyMessageLayoutAnalyzer,
    LAPICCalibratorSim,
    MikanOSDay12aSim,
    MikanOSDay12bSim,
    MikanOSDay12fSim,
    ModifierBitMaskCatalog,
    ModifierMessageLayoutAnalyzer,
    PMTimerHardwareSim,
    ShiftedKeycodeMapper,
    TextboxCursorWindowSim,
    TextboxWindowSim,
    plot_chapter12_exercises_summary,
    plot_chapter12_mastery_radar,
)


def test_chapter12_quiz_structure_and_scoring() -> None:
    """Verify Chapter12Quiz has 12 questions (2 per section 12.1..12.6) and scores accurately."""
    quiz = Chapter12Quiz()
    assert len(quiz.questions) == 12

    section_counts: dict[str, int] = {}
    for q in quiz.questions:
        section_counts[q.section] = section_counts.get(q.section, 0) + 1
    assert section_counts == {f"12.{i}": 2 for i in range(1, 7)}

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


def test_chapter12_validator_acpi_fadt_and_xsdt() -> None:
    """Verify Chapter12TheoryValidator for Section 12.1 DescriptionHeader, XSDT & FADT."""
    day12a = MikanOSDay12aSim().run()
    valid = {
        "header_size": DescriptionHeaderLayoutAnalyzer.HEADER_SIZE,
        "fadt_size": FADTLayoutAnalyzer.TOTAL_SIZE,
        "fadt_signature": b"FACP",
        "pm_tmr_blk_offset": FADTLayoutAnalyzer.OFFSET_PM_TMR_BLK,
        "flags_offset": FADTLayoutAnalyzer.OFFSET_FLAGS,
        "tmr_val_ext_bit": FADTLayoutAnalyzer.TMR_VAL_EXT_BIT,
        "xsdt_first_entry_offset": DescriptionHeaderLayoutAnalyzer.XSDT_FIRST_ENTRY_OFFSET,
        "xsdt_unaligned_mod8": DescriptionHeaderLayoutAnalyzer.XSDT_FIRST_ENTRY_OFFSET % 8,
        "day12a_boot_ok": day12a["boot_ok"],
    }
    ok, msg = Chapter12TheoryValidator.validate_acpi_fadt_and_xsdt(valid)
    assert ok is True
    assert "正解" in msg

    bad = valid.copy()
    bad["fadt_signature"] = b"FADT"
    ok_bad, msg_bad = Chapter12TheoryValidator.validate_acpi_fadt_and_xsdt(bad)
    assert ok_bad is False
    assert "FACP" in msg_bad


def test_chapter12_validator_pm_timer_and_lapic_calibration() -> None:
    """Verify Chapter12TheoryValidator for Section 12.2 PM Timer wrap & 100 Hz calibration."""
    from common import WaitMillisecondsSim

    q100 = PMTimerHardwareSim.quantization_metrics(100)
    hw24 = PMTimerHardwareSim(pm_timer_32bit=False, initial_counter=0x00FC_0000)
    wrap_res = WaitMillisecondsSim.run(hw24, 100)
    envs = MikanOSDay12bSim.compare_environments()
    max_err = max(abs(e["day12b_tick_ms"] - 10.0) for e in envs)

    valid = {
        "pm_timer_freq_hz": PMTimerHardwareSim.ACPI_PM_FREQ_HZ,
        "ticks_100ms": q100["int_ticks"],
        "wrap_24bit_s": hw24.wrap_period_seconds(),
        "wrap_test_passed": wrap_res["wrapped"] and wrap_res["elapsed_pm_ticks"] == q100["int_ticks"],
        "k_timer_freq": LAPICCalibratorSim.K_TIMER_FREQ,
        "env_ratio_before": envs[0]["day12a_tick_ms"] / envs[-1]["day12a_tick_ms"],
        "max_tick_ms_after_error": max_err,
    }
    ok, msg = Chapter12TheoryValidator.validate_pm_timer_and_lapic_calibration(valid)
    assert ok is True
    assert "正解" in msg

    bad = valid.copy()
    bad["wrap_test_passed"] = False
    ok_bad, msg_bad = Chapter12TheoryValidator.validate_pm_timer_and_lapic_calibration(bad)
    assert ok_bad is False
    assert "wrapped=True" in msg_bad


def test_chapter12_validator_hid_keyboard_and_message() -> None:
    """Verify Chapter12TheoryValidator for Section 12.3 HID Boot report, 71 keys & slot-shift."""
    drv = HIDKeyboardDriverSim()
    seen: list[int] = []
    drv.subscribe_key_push(seen.append)
    drv.on_interrupt_completed(HidBootKeyboardReport.from_keys(0x04, 0x05))
    seen.clear()
    drv.on_interrupt_completed(HidBootKeyboardReport.from_keys(0x05))
    rollover = HidBootKeyboardReport.from_keys(0x01, 0x01, 0x01, 0x01, 0x01, 0x01)

    valid = {
        "boot_report_bytes": HidBootKeyboardReport.PACKET_SIZE,
        "mapped_count": HidKeycodeMapper.mapped_count(),
        "esc_ascii": HidKeycodeMapper.lookup(0x29)["ascii_code"],
        "bs_ascii": HidKeycodeMapper.lookup(0x2A)["ascii_code"],
        "sizeof_message": KeyMessageLayoutAnalyzer.SIZEOF_MESSAGE,
        "alignof_message": KeyMessageLayoutAnalyzer.ALIGNOF_MESSAGE,
        "slot_shift_false_presses": len(seen),
        "rollover_error_detected": rollover.has_rollover_error(),
    }
    ok, msg = Chapter12TheoryValidator.validate_hid_keyboard_and_message(valid)
    assert ok is True
    assert "正解" in msg

    bad = valid.copy()
    bad["sizeof_message"] = 32
    ok_bad, msg_bad = Chapter12TheoryValidator.validate_hid_keyboard_and_message(bad)
    assert ok_bad is False
    assert "sizeof(Message)" in msg_bad


def test_chapter12_validator_modifier_keys_and_collision_fix() -> None:
    """Verify Chapter12TheoryValidator for Section 12.4 begin()+2 collision fix & shifted map."""
    diff = ShiftedKeycodeMapper.diff_summary()
    collisions = [(0x04, 0x04), (0x08, 0x08), (0x10, 0x10), (0x20, 0x20)]
    buggy_drops = 0
    fixed_drops = 0
    for mod, key in collisions:
        db = HIDKeyboardDriverDay12dSim()
        ev_b: list[tuple[int, int]] = []
        db.subscribe_key_push(lambda m, k, e=ev_b: e.append((m, k)))
        db.on_interrupt_completed(HidBootKeyboardReport.from_keys(modifier=mod), bug_scan_from_byte0=True)
        db.on_interrupt_completed(HidBootKeyboardReport.from_keys(key, modifier=mod), bug_scan_from_byte0=True)
        if not ev_b:
            buggy_drops += 1

        df = HIDKeyboardDriverDay12dSim()
        ev_f: list[tuple[int, int]] = []
        df.subscribe_key_push(lambda m, k, e=ev_f: e.append((m, k)))
        df.on_interrupt_completed(HidBootKeyboardReport.from_keys(modifier=mod), bug_scan_from_byte0=False)
        df.on_interrupt_completed(HidBootKeyboardReport.from_keys(key, modifier=mod), bug_scan_from_byte0=False)
        if not ev_f:
            fixed_drops += 1

    valid = {
        "shift_mask": ModifierBitMaskCatalog.SHIFT_MASK,
        "changed_count": diff["changed_count"],
        "invariant_count": diff["invariant_nonzero_count"],
        "buggy_dropped_collisions": buggy_drops,
        "fixed_dropped_collisions": fixed_drops,
        "sizeof_message": ModifierMessageLayoutAnalyzer.SIZEOF_MESSAGE,
        "rshift_3_char": ShiftedKeycodeMapper.translate(0x20, 0x20)["char"],
    }
    ok, msg = Chapter12TheoryValidator.validate_modifier_keys_and_collision_fix(valid)
    assert ok is True
    assert "正解" in msg

    bad = valid.copy()
    bad["fixed_dropped_collisions"] = 1
    ok_bad, msg_bad = Chapter12TheoryValidator.validate_modifier_keys_and_collision_fix(bad)
    assert ok_bad is False
    assert "begin()+2" in msg_bad


def test_chapter12_validator_textbox_bevel_and_input_fsm() -> None:
    """Verify Chapter12TheoryValidator for Section 12.5 Textbox bevel and FSM."""
    from common import to_color_rgb

    tb = TextboxWindowSim()
    ctrl = tb.input_char("\t")
    for ch in "Hi!X":
        tb.input_char(ch)
    tb.input_char("\b")

    valid = {
        "to_color_848484": to_color_rgb(0x848484),
        "window_size": (tb.WIN_W, tb.WIN_H),
        "textbox_pos": tb.TEXTBOX_POS,
        "textbox_size": tb.TEXTBOX_SIZE,
        "max_chars_day12e": tb.max_chars,
        "ctrl_char_ignored": ctrl["action"] == "ignore_control_char",
        "bs_erased_white": tb.is_slot_blank_white(3),
        "final_text": tb.current_text(),
    }
    ok, msg = Chapter12TheoryValidator.validate_textbox_bevel_and_input_fsm(valid)
    assert ok is True
    assert "正解" in msg

    bad = valid.copy()
    bad["final_text"] = "Hi!X"
    ok_bad, msg_bad = Chapter12TheoryValidator.validate_textbox_bevel_and_input_fsm(bad)
    assert ok_bad is False
    assert "Hi!" in msg_bad


def test_chapter12_validator_cursor_geometry_blink_and_cli_sti() -> None:
    """Verify Chapter12TheoryValidator for Section 12.6 cursor, zero-drift & cli/sti."""
    tbc = TextboxCursorWindowSim()
    drift = CursorTimerDriftAnalyzer.compare_schedules(cycles=20, jitter_pattern=(1, 2, 3))

    ghost = TextboxCursorWindowSim()
    ghost.draw_text_cursor(True)
    ghost.input_char("A", omit_cursor_erase_bug=True)
    clean = TextboxCursorWindowSim()
    clean.draw_text_cursor(True)
    clean.input_char("A", omit_cursor_erase_bug=False)
    ghosted = bool(
        (ghost.fb.buffer[29, 8:15] == 0).all()
        and (clean.fb.buffer[29, 8:15] == 255).all()
    )

    sim_safe = MikanOSDay12fSim(use_cli_sti=True)
    sim_safe.advance_ticks(60, inject_irq_mid_push=True)
    sim_unsafe = MikanOSDay12fSim(use_cli_sti=False)
    sim_unsafe.advance_ticks(60, inject_irq_mid_push=True)

    valid = {
        "cursor_rect_0": tbc.cursor_rect(0),
        "max_chars_day12f": tbc.max_chars,
        "cursor_timer_id": MikanOSDay12fSim.K_TEXTBOX_CURSOR_TIMER,
        "half_period_ticks": MikanOSDay12fSim.K_TIMER_05SEC,
        "zero_drift_ticks": 0,
        "naive_drift_ticks": drift["final_naive_drift_ticks"],
        "cli_sti_protected": (sim_safe.race_events == 0 and sim_unsafe.race_events > 0),
        "ghosting_detected_when_omitted": ghosted,
    }
    ok, msg = Chapter12TheoryValidator.validate_cursor_geometry_blink_and_cli_sti(valid)
    assert ok is True
    assert "正解" in msg

    bad = valid.copy()
    bad["max_chars_day12f"] = 18
    ok_bad, msg_bad = Chapter12TheoryValidator.validate_cursor_geometry_blink_and_cli_sti(bad)
    assert ok_bad is False
    assert "max_chars" in msg_bad


def test_chapter12_figures_generation(tmp_path: Path) -> None:
    """Verify generation of Chapter 12 exercise summary and 6-axis radar charts."""
    summary_path = tmp_path / "fig12_ex1_exercises_summary.png"
    radar_path = tmp_path / "fig12_ex2_ch12_mastery_radar.png"

    res_sum = plot_chapter12_exercises_summary(summary_path)
    assert res_sum.exists()
    assert res_sum.stat().st_size > 50_000

    quiz = Chapter12Quiz()
    eval_result = quiz.evaluate({q.question_id: q.correct_index for q in quiz.questions})
    res_radar = plot_chapter12_mastery_radar(radar_path, eval_result["mastery_rates"])
    assert res_radar.exists()
    assert res_radar.stat().st_size > 50_000


def test_cpp20_ch12_exercises_binary() -> None:
    """Verify standalone C++20 Chapter 12 exercises binary builds and passes all assertions."""
    repo_root = Path(__file__).resolve().parent.parent
    bin_path = repo_root / "build" / "bin" / "ch12_os_chapter12_exercises"
    if not bin_path.exists():
        subprocess.run(
            ["cmake", "--build", "build", "--target", "ch12_os_chapter12_exercises"],
            check=True,
        )

    res = subprocess.run([str(bin_path), "--test"], capture_output=True, text=True)
    assert res.returncode == 0
    assert "All Chapter 12 exercises verified successfully" in res.stdout


def test_chapter12_notebook_structure_and_error_free_execution() -> None:
    """Verify Chapter 12 Exercises Notebook exists, is valid JSON, and has zero execution errors."""
    nb_path = Path("12/12_Exercises.ipynb")
    assert nb_path.exists(), f"Notebook {nb_path} must exist"

    with open(nb_path, "r", encoding="utf-8") as f:
        nb_data = json.load(f)

    cells = nb_data.get("cells", [])
    assert len(cells) >= 20, f"Notebook should have at least 20 detailed cells, got {len(cells)}"

    first_cell_src = "".join(cells[0].get("source", []))
    assert "google.colab" in first_cell_src.lower()

    for idx, cell in enumerate(cells):
        if cell.get("cell_type") == "code":
            assert cell.get("execution_count") is not None, f"Code cell {idx} must be executed"
            for out in cell.get("outputs", []):
                assert out.get("output_type") != "error", (
                    f"Code cell {idx} failed with error: {out.get('evalue')}"
                )

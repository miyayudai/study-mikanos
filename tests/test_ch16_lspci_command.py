"""Unit tests for Chapter 16.4: Implementing the lspci Command (osbook_day16d)."""

from pathlib import Path

from common import (
    Day16dDiffCatalog,
    TerminalLspciSimulator,
    generate_ch16_10_pci_make_address_and_lspci_format,
    generate_ch16_11_lspci_terminal_output_and_scroll,
    generate_ch16_12_day16d_commits_and_pitfalls,
)


def test_day16d_diff_catalog_and_pitfalls() -> None:
    """Verify exact osbook_day16c -> osbook_day16d commits, diff stats, and P1-P6 audit."""
    assert Day16dDiffCatalog.TAG_FROM == "osbook_day16c"
    assert Day16dDiffCatalog.TAG_TO == "osbook_day16d"
    assert Day16dDiffCatalog.UNIQUE_FILES == ["kernel/terminal.cpp"]
    assert Day16dDiffCatalog.total_diff_stats() == {
        "commit_count": 2,
        "unique_file_count": 1,
        "net_additions": 13,
        "net_deletions": 2,
        "net_delta": 11,
        "raw_commit_additions": 17,
        "raw_commit_deletions": 6,
    }
    assert [c["hash"] for c in Day16dDiffCatalog.COMMITS] == ["ab7ee99", "c68deff"]
    assert Day16dDiffCatalog.TERMINAL_CPP_LINES == [
        ("day16a", 146, "InputKey / Scroll1"),
        ("day16b", 197, "+ExecuteLine / echo / Print"),
        ("day16c", 195, "+clear / -8 review tags"),
        ("day16d", 206, "+lspci / +pci.hpp"),
    ]
    assert [p["id"] for p in Day16dDiffCatalog.audit_pitfalls()] == [
        "P1",
        "P2",
        "P3",
        "P4",
        "P5",
        "P6",
    ]


def test_make_address_and_buffer_margins() -> None:
    """Verify CONFIG_ADDRESS 32-bit encoding and ab7ee99 vs c68deff buffer sizes."""
    assert TerminalLspciSimulator.make_address(0, 0, 0, 0x00) == 0x80000000
    assert TerminalLspciSimulator.make_address(0, 4, 0, 0x00) == 0x80002000
    assert TerminalLspciSimulator.make_address(0, 5, 0, 0x18) == 0x80002818
    assert TerminalLspciSimulator.make_address(1, 1, 0, 0x00) == 0x80010800
    assert TerminalLspciSimulator.make_address(0, 1, 3, 0x03) == 0x80000B00

    stats = TerminalLspciSimulator.buffer_margin_stats()
    assert stats == {
        "buf_size": 64,
        "ab7ee99_chars": 33,
        "ab7ee99_bytes": 34,
        "c68deff_chars": 41,
        "c68deff_bytes": 42,
        "c68deff_margin": 22,
        "worst_chars": 43,
        "worst_bytes": 44,
        "worst_margin": 20,
    }


def test_lspci_execution_ab7ee99_and_c68deff() -> None:
    """Verify both ab7ee99 and c68deff lspci output formatting, I/O ops, and strcmp count."""
    sim_ab = TerminalLspciSimulator(use_ab7ee99_format=True)
    sim_ab.type_line("lspci")
    assert len(sim_ab.printed_lines) == 9
    assert sim_ab.printed_lines[0] == "00:00.0 header=00 class=06.00.00\n"
    assert sim_ab.printed_lines[6] == "00:04.0 header=00 class=0c.03.30\n"
    assert sim_ab.io_out_count == 0 and sim_ab.io_in_count == 0

    sim = TerminalLspciSimulator()
    for ch in "lspci":
        sim.input_key(ch)
    sim.reset_stats()
    sim.input_key("\n")

    assert sim.last_strcmp_calls == 3
    assert len(sim.printed_lines) == 9
    assert sim.printed_lines[0] == "00:00.0 vend=8086 head=00 class=06.00.00\n"
    assert sim.printed_lines[1] == "00:01.0 vend=8086 head=80 class=06.01.00\n"
    assert sim.printed_lines[4] == "00:02.0 vend=1234 head=00 class=03.00.00\n"
    assert sim.printed_lines[6] == "00:04.0 vend=1b36 head=00 class=0c.03.30\n"
    assert sim.printed_lines[7] == "00:05.0 vend=1b36 head=01 class=06.04.00\n"
    assert sim.printed_lines[8] == "01:01.0 vend=8086 head=00 class=04.01.00\n"
    assert sim.io_out_count == 9 and sim.io_in_count == 9
    assert sim.draw_cursor_calls == 22
    assert sim.scroll_count == 0
    assert sim.screen_lines[0] == ">lspci"
    assert sim.screen_lines[10] == ">"
    assert (sim.cursor_x, sim.cursor_y) == (1, 10)


def test_pitfalls_p1_p5_p6_and_32_device_cap() -> None:
    """Verify P1 non-atomic I/O race, P5 LE class code reversal, and P6 scroll/cap limits."""
    race_bad = TerminalLspciSimulator.simulate_io_race(interrupts_masked=False)
    assert race_bad["corrupted"] is True
    assert race_bad["expected_vendor"] == 0x1B36
    assert race_bad["observed_vendor"] == 0x8086

    race_ok = TerminalLspciSimulator.simulate_io_race(interrupts_masked=True)
    assert race_ok["corrupted"] is False
    assert race_ok["observed_vendor"] == 0x1B36

    # P5: InitializePCI() %08x LE reversal on xHCI {0x0c, 0x03, 0x30}
    assert TerminalLspciSimulator.class_code_le_u32(0x0C, 0x03, 0x30) == 0x0030030C

    # P6: 35 devices capped to 32; 19 scrolls; 14 devices visible
    many = [
        {
            "bus": i // 8,
            "device": i % 8,
            "function": 0,
            "vendor_id": 0x8086,
            "device_id": 0x1000 + i,
            "header_type": 0x00,
            "base": 0x02,
            "sub": 0x00,
            "interface": 0x00,
            "name": f"NIC_{i}",
        }
        for i in range(35)
    ]
    sim = TerminalLspciSimulator(devices=many)
    assert len(sim.devices) == 32
    assert sim.dropped_devices == 3
    sim.type_line("lspci")
    assert sim.scroll_count == 19
    assert sim.screen_lines[0].startswith("02:02.0")
    assert sim.screen_lines[13].startswith("03:07.0")
    assert sim.screen_lines[14] == ">"
    assert TerminalLspciSimulator.scaling_metrics(32) == {
        "n_devices": 32,
        "io_ops": 64,
        "draw_cursor_calls": 68,
        "scrolls": 19,
        "visible_devices": 14,
        "lost_devices": 18,
    }


def test_ch16_4_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 16.4 render non-empty PNG files."""
    p1 = generate_ch16_10_pci_make_address_and_lspci_format(tmp_path / "fig16_10.png")
    p2 = generate_ch16_11_lspci_terminal_output_and_scroll(tmp_path / "fig16_11.png")
    p3 = generate_ch16_12_day16d_commits_and_pitfalls(tmp_path / "fig16_12.png")

    for p in (p1, p2, p3):
        assert p.exists()
        assert p.stat().st_size > 50_000

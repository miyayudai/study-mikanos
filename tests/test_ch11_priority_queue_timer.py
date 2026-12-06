"""Unit tests for Chapter 11.4: Multiple Timers & Timeout Notifications (osbook_day11d)."""

import json
import subprocess
from pathlib import Path

import pytest

from common import (
    Chapter11_4DiffCatalog,
    MessageLayoutAnalyzer,
    MikanOSDay11dSim,
    PriorityQueueTimerManagerSim,
    TimerSpec,
    generate_ch11_10_timer_priority_queue_heap_and_sentinel,
    generate_ch11_11_timeout_message_and_requeue_timeline,
    generate_ch11_12_day11d_console_and_window_simulation,
)


def test_osbook_day11d_diff_catalog() -> None:
    """Verify exact osbook_day11c -> osbook_day11d diff line counts across 5 files."""
    summary = Chapter11_4DiffCatalog.summary()
    assert summary["files_changed"] == 5
    assert summary["total_added"] == 83
    assert summary["total_deleted"] == 15
    assert summary["net_delta"] == 68
    files = {d["file"]: d for d in Chapter11_4DiffCatalog.FILE_DELTAS}
    assert files["kernel/interrupt.cpp"]["added"] == 0
    assert files["kernel/interrupt.cpp"]["deleted"] == 2
    assert files["kernel/main.cpp"]["added"] == 15
    assert files["kernel/main.cpp"]["deleted"] == 5
    assert files["kernel/message.hpp"]["added"] == 8
    assert files["kernel/message.hpp"]["deleted"] == 1
    assert files["kernel/timer.cpp"]["added"] == 31
    assert files["kernel/timer.cpp"]["deleted"] == 5
    assert files["kernel/timer.hpp"]["added"] == 29
    assert files["kernel/timer.hpp"]["deleted"] == 2


def test_message_layout_and_complexity_scaling() -> None:
    """Verify 24B Message tagged union layout and priority_queue complexity scaling."""
    layout = MessageLayoutAnalyzer.struct_layout_summary()
    assert layout["sizeof"] == 24
    assert layout["alignof"] == 8
    assert layout["useful_bytes"] == 16
    assert layout["padding_bytes"] == 8
    assert sum(f["size"] for f in layout["fields"]) == 24

    rows = MessageLayoutAnalyzer.complexity_comparison()
    assert len(rows) == 7
    assert rows[-1]["heap_tick_peek"] == 1.0
    assert rows[-1]["heap_add"] < rows[-1]["unsorted_tick"]
    assert rows[-1]["heap_add"] < rows[-1]["sorted_add"]

    with pytest.raises(ValueError, match="positive"):
        MessageLayoutAnalyzer.complexity_comparison((0,))


def test_priority_queue_timer_manager_min_heap_and_faults() -> None:
    """Verify reversed operator<, sentinel timer, co-scheduled while(true), and bug modes."""
    # 1. Reversed operator< comparator produces Min-Heap order
    t_early = TimerSpec(timeout=200, value=2)
    t_late = TimerSpec(timeout=600, value=-1)
    assert (t_late.cpp_less_than(t_early)) is True
    assert (t_early.cpp_less_than(t_late)) is False
    assert (t_early.cpp_less_than(t_early)) is False

    # 2. Sentinel present on init & co-scheduled timers all fire in the same tick
    tm = PriorityQueueTimerManagerSim(use_sentinel=True)
    assert tm.queue_size() == 1
    assert tm.next_timeout() == PriorityQueueTimerManagerSim.SENTINEL_TIMEOUT

    tm.add_timer(10, 101)
    tm.add_timer(10, 102)
    tm.add_timer(10, 103)
    tm.add_timer(2, 999)
    assert tm.next_timeout() == 2

    assert tm.tick() == []
    fired_2 = tm.tick()
    assert len(fired_2) == 1 and fired_2[0]["value"] == 999
    for _ in range(3, 10):
        assert tm.tick() == []
    fired_10 = tm.tick()
    assert len(fired_10) == 3
    assert sorted(m["value"] for m in fired_10) == [101, 102, 103]
    assert tm.queue_size() == 1  # only sentinel remains

    # 3. Fault Injection A: Wrong Max-Heap comparator keeps sentinel on top and starves timers
    broken_heap = PriorityQueueTimerManagerSim(use_sentinel=True, wrong_max_heap=True)
    broken_heap.add_timer(5, 1)
    assert broken_heap.next_timeout() == PriorityQueueTimerManagerSim.SENTINEL_TIMEOUT
    for _ in range(20):
        assert broken_heap.tick() == []
    assert len(broken_heap.msg_queue) == 0

    # 4. Fault Injection B: Single-pop `if` instead of `while(true)` delays co-scheduled timers
    broken_pop = PriorityQueueTimerManagerSim(use_sentinel=True, single_pop_bug=True)
    broken_pop.add_timer(10, 1)
    broken_pop.add_timer(10, 2)
    broken_pop.add_timer(10, 3)
    for _ in range(9):
        broken_pop.tick()
    assert len(broken_pop.tick()) == 1  # t=10: only 1 of 3 fired!
    assert len(broken_pop.tick()) == 1  # t=11: 1 tick late!
    assert len(broken_pop.tick()) == 1  # t=12: 2 ticks late!

    with pytest.raises(ValueError, match="non-negative"):
        tm.add_timer(-1, 0)


def test_day11d_end_to_end_requeue_and_zero_drift() -> None:
    """Verify osbook_day11d E2E sample (200..800, dual fire at 600) and zero-drift requeue."""
    rep = MikanOSDay11dSim().run(total_ticks=850)
    assert rep["final_tick"] == 850
    assert rep["displayed_str"] == "0000000850"
    assert len(rep["events"]) == 8

    timeouts = [(e["msg_timeout"], e["msg_value"]) for e in rep["events"]]
    assert timeouts[:4] == [(200, 2), (300, 3), (400, 4), (500, 5)]
    assert {timeouts[4], timeouts[5]} == {(600, 6), (600, -1)}
    assert timeouts[6:] == [(700, 7), (800, 8)]
    assert rep["cpu_duty_cycle_pct"] < 2.0
    assert rep["console_lines"][0] == "Welcome to MikanOS!"
    assert "Timer: timeout = 200, value = 2" in rep["console_lines"]
    assert "Timer: timeout = 600, value = -1" in rep["console_lines"]

    # Zero-drift vs CurrentTick()+100 cumulative drift under 3-tick handler delay
    nodrift = MikanOSDay11dSim(use_drift_requeue=False, handler_delay_ticks=3).run(total_ticks=650)
    drifted = MikanOSDay11dSim(use_drift_requeue=True, handler_delay_ticks=3).run(total_ticks=650)
    assert [e["msg_timeout"] for e in nodrift["events"] if e["msg_value"] > 0] == [200, 300, 400, 500, 600]
    assert [e["msg_timeout"] for e in drifted["events"] if e["msg_value"] > 0] == [200, 302, 404, 506, 608]

    with pytest.raises(ValueError, match="non-negative"):
        MikanOSDay11dSim(handler_delay_ticks=-1)
    with pytest.raises(ValueError, match="positive"):
        MikanOSDay11dSim().run(total_ticks=0)


def test_ch11_4_figure_generation() -> None:
    """Verify all three Chapter 11.4 high-DPI figures are generated cleanly."""
    paths = [
        generate_ch11_10_timer_priority_queue_heap_and_sentinel(),
        generate_ch11_11_timeout_message_and_requeue_timeline(),
        generate_ch11_12_day11d_console_and_window_simulation(),
    ]
    for p in paths:
        path = Path(p)
        assert path.exists(), f"Missing generated figure: {path}"
        assert path.stat().st_size > 50_000, f"Figure unexpectedly small: {path}"


def test_ch11_4_cpp_executable() -> None:
    """Verify C++20 standalone executable builds and passes all assertions."""
    exe_path = Path("build/bin/ch11_priority_queue_timer")
    if not exe_path.exists():
        subprocess.run(
            ["cmake", "--build", "build", "--target", "ch11_priority_queue_timer"], check=True
        )
    result = subprocess.run([str(exe_path)], capture_output=True, text=True, check=True)
    assert result.returncode == 0
    assert "All C++20 Chapter 11.4 Assertions PASSED Successfully!" in result.stdout


def test_ch11_4_notebook_structure_and_error_free() -> None:
    """Verify Section 11.4 notebook exists, is valid JSON, and has zero execution errors."""
    nb_path = Path("11/11.4_Priority_Queue_TimerManager.ipynb")
    assert nb_path.is_file(), f"Notebook {nb_path} does not exist yet"

    with open(nb_path, "r", encoding="utf-8") as f:
        nb_data = json.load(f)

    assert len(nb_data["cells"]) >= 12
    for idx, cell in enumerate(nb_data["cells"]):
        if cell["cell_type"] == "code":
            assert cell.get("execution_count") is not None, f"Cell {idx} has not been executed"
            for output in cell.get("outputs", []):
                assert output.get("output_type") != "error", (
                    f"Execution error in cell {idx}: {output.get('ename')}: {output.get('evalue')}"
                )

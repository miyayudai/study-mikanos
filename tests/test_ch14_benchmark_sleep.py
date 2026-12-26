"""Unit tests for Chapter 14.3: Benchmarking Task Sleep Efficiency (day13d vs day14b)."""

from pathlib import Path

import pytest

from common import (
    SleepBenchmarkCatalog,
    SleepBenchmarkSimulator,
    generate_ch14_07_busy_vs_sleep_counter_benchmark,
    generate_ch14_08_cpu_accounting_and_event_rate_sweep,
    generate_ch14_09_idle_overhead_and_measurement_pitfalls,
)


def test_sleep_benchmark_catalog_and_pitfalls() -> None:
    """Verify constants, diff comparison facts, and 6 measurement pitfalls (M1-M6)."""
    c = SleepBenchmarkCatalog.CONSTANTS
    assert c["kTimerFreq"] == 100
    assert c["kTickPeriodMs"] == 10
    assert c["kTaskTimerPeriod"] == 2
    assert c["kQuantumMs"] == 20
    assert c["kTimer05Sec"] == 50
    assert c["kWindowPixels"] == 8320
    assert c["kWindowBytes"] == 33280
    assert len(SleepBenchmarkCatalog.COMPARISON_DIFF_FACTS) == 5

    pitfalls = SleepBenchmarkCatalog.audit_measurement_pitfalls()
    assert len(pitfalls) == 6
    assert [p["id"] for p in pitfalls] == ["M1", "M2", "M3", "M4", "M5", "M6"]
    assert any(p["severity"] == "Critical" for p in pitfalls)


def test_theoretical_shares_and_idle_scaling() -> None:
    """Verify exact analytical shares S_13d(N)=1/(2+N), S_14b(N)=1/(1+N) and speedup."""
    assert SleepBenchmarkSimulator.theoretical_taskb_share(2, main_sleeping=False) == pytest.approx(0.25)
    assert SleepBenchmarkSimulator.theoretical_taskb_share(2, main_sleeping=True) == pytest.approx(1.0 / 3.0)
    assert SleepBenchmarkSimulator.theoretical_speedup(2) == pytest.approx(4.0 / 3.0)
    assert SleepBenchmarkSimulator.theoretical_taskb_share(0, main_sleeping=True) == pytest.approx(1.0)
    assert SleepBenchmarkSimulator.theoretical_speedup(0) == pytest.approx(2.0)

    with pytest.raises(ValueError):
        SleepBenchmarkSimulator.theoretical_taskb_share(-1, main_sleeping=True)

    rows = SleepBenchmarkSimulator.idle_scaling_curve(max_idle=8)
    assert len(rows) == 9
    assert rows[2]["day13d_pct"] == pytest.approx(25.0)
    assert rows[2]["day14b_pct"] == pytest.approx(100.0 / 3.0)
    assert rows[2]["idle_waste_14b_pct"] == pytest.approx(200.0 / 3.0)
    # Monotonically decreasing as N_idle grows
    for i in range(len(rows) - 1):
        assert rows[i]["day14b_pct"] > rows[i + 1]["day14b_pct"]
        assert rows[i]["day13d_pct"] > rows[i + 1]["day13d_pct"]


def test_500_slot_mode_comparison_conservation() -> None:
    """Verify slot conservation, exact counts, and speedups across all 5 scheduling modes."""
    res = SleepBenchmarkSimulator.compare_all_modes(total_slots=500)
    assert set(res.keys()) == {
        "day13d_busy",
        "day14a_taskb_sleep",
        "day14b_main_sleep",
        "day14b_both_sleep",
        "priority_preview",
    }

    for r in res.values():
        assert r["main_slots"] + r["taskb_slots"] + r["idle_slots"] == 500
        assert r["hw_active_slots"] == r["main_slots"] + r["taskb_slots"]
        assert r["idle_tick_wakeups"] == r["idle_slots"] * 2
        assert len(r["timeline"]) == 500
        assert len(r["cum_taskb_slots"]) == 500

    assert res["day13d_busy"]["main_slots"] == 125
    assert res["day13d_busy"]["taskb_slots"] == 125
    assert res["day13d_busy"]["idle_slots"] == 250
    assert res["day13d_busy"]["speedup_vs_13d"] == pytest.approx(1.0)

    assert res["day14a_taskb_sleep"]["taskb_slots"] == 0
    assert res["day14a_taskb_sleep"]["main_slots"] == 167
    assert res["day14a_taskb_sleep"]["idle_slots"] == 333

    assert res["day14b_main_sleep"]["main_slots"] == 20
    assert res["day14b_main_sleep"]["taskb_slots"] == 160
    assert res["day14b_main_sleep"]["idle_slots"] == 320
    assert res["day14b_main_sleep"]["speedup_vs_13d"] == pytest.approx(160 / 125)

    assert res["day14b_both_sleep"]["main_slots"] == 20
    assert res["day14b_both_sleep"]["taskb_slots"] == 0
    assert res["day14b_both_sleep"]["idle_slots"] == 480
    assert res["day14b_both_sleep"]["hw_active_pct"] == pytest.approx(4.0)

    assert res["priority_preview"]["main_slots"] == 20
    assert res["priority_preview"]["taskb_slots"] == 480
    assert res["priority_preview"]["idle_slots"] == 0
    assert res["priority_preview"]["speedup_vs_13d"] == pytest.approx(480 / 125)

    with pytest.raises(ValueError):
        SleepBenchmarkSimulator.simulate_mode("invalid_mode")


def test_event_sweep_quantization_latency_and_cost() -> None:
    """Verify event-rate sweep monotonicity, quantization error decay, latency, and byte cost."""
    sweep = SleepBenchmarkSimulator.event_rate_sweep()
    assert sweep[0]["rate_hz"] == 0.0
    assert sweep[0]["taskb_14b_pct"] == pytest.approx(100.0 / 3.0)
    assert sweep[-1]["main_14b_pct"] == pytest.approx(25.0)
    assert sweep[-1]["taskb_14b_pct"] == pytest.approx(25.0)
    for row in sweep:
        assert row["main_14b_pct"] + row["taskb_14b_pct"] + row["idle_14b_pct"] == pytest.approx(100.0)
    for i in range(len(sweep) - 1):
        assert sweep[i]["taskb_14b_pct"] >= sweep[i + 1]["taskb_14b_pct"]

    q = SleepBenchmarkSimulator.quantization_error_curve()
    assert q[0]["duration_s"] == 0.1
    assert q[0]["rel_err_pct"] > 19.0
    assert q[-2]["duration_s"] == 10.0
    assert q[-2]["rel_err_pct"] < 0.5

    lat = SleepBenchmarkSimulator.main_wakeup_latency_distribution()
    assert lat["day14b_min_ms"] == 40.0
    assert lat["day14b_mean_ms"] == 50.0
    assert lat["day14b_max_ms"] == 60.0
    assert lat["day13d_max_ms"] == 80.0

    cost = SleepBenchmarkSimulator.taskb_iteration_cost_breakdown()
    assert cost["draw_window_bytes"] == 33280
    assert cost["effective_copy_bytes_per_iter"] == 66560
    assert cost["console_scroll_pixels"] > 30 * cost["draw_window_pixels"]


def test_ch14_3_figures_generated(tmp_path: Path) -> None:
    """Verify all three 300 DPI figures for Section 14.3 render non-empty PNG files."""
    p7 = generate_ch14_07_busy_vs_sleep_counter_benchmark(tmp_path / "fig14_7.png")
    p8 = generate_ch14_08_cpu_accounting_and_event_rate_sweep(tmp_path / "fig14_8.png")
    p9 = generate_ch14_09_idle_overhead_and_measurement_pitfalls(tmp_path / "fig14_9.png")

    for p in (p7, p8, p9):
        assert p.exists()
        assert p.stat().st_size > 50_000

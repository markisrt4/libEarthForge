"""Acceptance runner regression tests, without graphics or external tools."""

import importlib.util
import subprocess
import sys
from pathlib import Path

import pytest

SPEC = importlib.util.spec_from_file_location(
    "acceptance", Path(__file__).resolve().parents[1] / "scripts/acceptance.py"
)
acceptance = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(acceptance)


def test_discovery(tmp_path):
    (tmp_path / "CMakeCache.txt").write_text(
        "EARTHFORGE_ENABLE_MAPLIBRE:BOOL=ON\n"
        "EARTHFORGE_ENABLE_OSGEARTH:BOOL=OFF\n"
    )
    assert acceptance.backends(tmp_path) == {
        "maplibre": True, "osgearth": False, "cesium": None
    }


@pytest.mark.parametrize("code", [0, 3])
def test_exit_status(code):
    result = acceptance.run_step(
        "child", [sys.executable, "-c", f"raise SystemExit({code})"], 10
    )
    assert result["exit_code"] == code
    assert result["status"] == ("passed" if code == 0 else "failed")


def test_timeout(monkeypatch):
    def timeout(*args, **kwargs):
        raise subprocess.TimeoutExpired(args[0], 1)

    monkeypatch.setattr(acceptance.subprocess, "run", timeout)
    assert acceptance.run_step("child", ["child"], 1)["reason"] == "timeout"


def test_benchmark():
    output = (
        "frames=999\n===== EarthForge benchmark =====\n"
        "frames=60 elapsed_s=1 loop_fps=60 interrupted=0\n"
        "process_cpu_s=0.5 process_peak_rss_kib=100\n"
    )
    metrics = acceptance.benchmark_metrics(output)
    assert metrics["frames"] == 60
    assert metrics["process_peak_rss_kib"] == 100
    assert acceptance.valid_benchmark(metrics)
    assert not acceptance.valid_benchmark(metrics | {"interrupted": 1})
    assert not acceptance.valid_benchmark(metrics | {"frames": 0})
    assert not acceptance.valid_benchmark(acceptance.benchmark_metrics("frames=60"))


def test_missing_benchmark():
    result = acceptance.run_step(
        "viewer", [sys.executable, "-c", "print('nothing')"], 10, benchmark=True
    )
    assert result["status"] == "failed"
    assert result["exit_code"] == 0


def test_missing_build(tmp_path):
    result = subprocess.run(
        [sys.executable, str(acceptance.ROOT / "scripts/acceptance.py"),
         "discover", "--build", str(tmp_path)],
        capture_output=True, text=True, check=False,
    )
    assert result.returncode == 1
    assert "missing CMakeCache.txt" in result.stdout


def test_thresholds():
    from types import SimpleNamespace

    args = SimpleNamespace(min_fps=50, max_p99_ms=20, max_rss_mib=256)
    metrics = {"warm_presentation_fps": 50, "warm_processing_p99_ms": 20,
               "process_peak_rss_kib": 256 * 1024}
    assert not acceptance.threshold_failures(metrics, args)
    assert len(acceptance.threshold_failures({}, args)) == 3
    assert len(acceptance.threshold_failures({
        "warm_presentation_fps": 49, "warm_processing_p99_ms": 21,
        "process_peak_rss_kib": 257 * 1024,
    }, args)) == 3


def test_geographic_metrics():
    metrics = acceptance.benchmark_metrics(
        "===== EarthForge benchmark =====\n"
        "frames=60 elapsed_s=1 loop_fps=60 interrupted=0\n"
        "first_geography_s=0.2 requests=1 superseded=0\n"
        "regional hits=2 misses=3 failures=0 retries=0\n"
        "warm_processing p99_ms=17\n"
    )
    assert metrics["first_geography_s"] == 0.2
    assert metrics["regional_misses"] == 3
    assert metrics["warm_processing_p99_ms"] == 17


def test_browser_sdk_probe(tmp_path):
    sdk = tmp_path / "sdk"
    sdk.mkdir()
    (sdk / "Cesium.js").write_text("// synthetic SDK transport fixture")
    result = subprocess.run(
        [sys.executable, str(acceptance.ROOT / "scripts/acceptance.py"),
         "browser", "--cesium", str(sdk), "--require-all", "--timeout", "30"],
        capture_output=True, text=True, check=False,
    )
    import json

    assert result.returncode == 0, result.stderr
    report = json.loads(result.stdout)
    assert report["steps"][-1]["status"] == "passed"
    assert report["webgl_verified"] is False

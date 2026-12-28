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
        "EARTHFORGE_ENABLE_MAPLIBRE:BOOL=ON\nEARTHFORGE_ENABLE_OSGEARTH:BOOL=OFF\n"
    )
    assert acceptance.backends(tmp_path) == {"maplibre": True, "osgearth": False, "cesium": None}


@pytest.mark.parametrize("code", [0, 3])
def test_exit_status(code):
    result = acceptance.run_step("child", [sys.executable, "-c", f"raise SystemExit({code})"], 10)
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
        [
            sys.executable,
            str(acceptance.ROOT / "scripts/acceptance.py"),
            "discover",
            "--build",
            str(tmp_path),
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    assert result.returncode == 1
    assert "missing CMakeCache.txt" in result.stdout


def test_thresholds():
    from types import SimpleNamespace

    args = SimpleNamespace(min_fps=50, max_p99_ms=20, max_rss_mib=256)
    metrics = {
        "warm_presentation_fps": 50,
        "warm_processing_p99_ms": 20,
        "process_peak_rss_kib": 256 * 1024,
    }
    assert not acceptance.threshold_failures(metrics, args)
    assert len(acceptance.threshold_failures({}, args)) == 3
    assert (
        len(
            acceptance.threshold_failures(
                {
                    "warm_presentation_fps": 49,
                    "warm_processing_p99_ms": 21,
                    "process_peak_rss_kib": 257 * 1024,
                },
                args,
            )
        )
        == 3
    )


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
        [
            sys.executable,
            str(acceptance.ROOT / "scripts/acceptance.py"),
            "browser",
            "--cesium",
            str(sdk),
            "--require-all",
            "--timeout",
            "30",
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    import json

    assert result.returncode == 0, result.stderr
    report = json.loads(result.stdout)
    assert report["steps"][-1]["status"] == "passed"
    assert report["webgl_verified"] is False


@pytest.mark.parametrize(
    "body, expected",
    [
        (
            'connect(3, {sa_family=AF_INET, sin_addr=inet_addr("127.0.0.1")}, 16) = 0',
            "no_external_observed",
        ),
        (
            'connect(3, {sa_family=AF_INET, sin_addr=inet_addr("192.0.2.1")}, 16) = -1 ENETUNREACH',
            "external_observed",
        ),
        (
            'connect(3, {sa_family=AF_INET6, sin6_addr=inet_pton(AF_INET6, "::1")}, 28) = 0',
            "no_external_observed",
        ),
        (
            'connect(3, {sa_family=AF_INET6, sin6_addr=inet_pton(AF_INET6, "::ffff:192.0.2.1")}, 28) = 0',
            "external_observed",
        ),
        ("connect(3, {sa_family=AF_INET}, 16) = 0", "inconclusive"),
        ("connect(3, NULL, 0) = 0", "inconclusive"),
        ("connect(3, <unfinished ...>", "inconclusive"),
    ],
)
def test_network_classification(body, expected):
    from scripts.network_audit import classify

    result = classify("123 " + body + "\n123 +++ exited with 0 +++\n")
    assert result["status"] == expected
    assert result["enforced"] is False


def test_network_split_call():
    from scripts.network_audit import classify

    result = classify(
        '123 connect(3, {sa_family=AF_INET, sin_addr=inet_addr("192.0.2.1")}, 16 <unfinished ...>\n'
        "123 <... connect resumed>) = -1 ENETUNREACH\n"
        "123 +++ exited with 0 +++\n"
    )
    assert result["status"] == "external_observed"


def test_network_missing_evidence():
    from scripts.network_audit import classify

    assert classify("")["status"] == "inconclusive"
    assert classify("123 socket(AF_INET, SOCK_STREAM, 0) = 3")["status"] == "inconclusive"

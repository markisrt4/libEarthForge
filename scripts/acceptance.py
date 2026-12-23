"""Run existing EarthForge acceptance suites without provisioning dependencies."""

import argparse
import json
import math
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def backends(build):
    cache = build / "CMakeCache.txt"
    values = {}
    if cache.is_file():
        for line in cache.read_text().splitlines():
            if line.startswith("EARTHFORGE_ENABLE_") and ":BOOL=" in line:
                key, value = line.split(":BOOL=", 1)
                values[key] = value == "ON"
    return {
        name: values.get("EARTHFORGE_ENABLE_" + name.upper())
        for name in ("maplibre", "osgearth", "cesium")
    }


def run_step(name, command, timeout, benchmark=False):
    start = time.monotonic()
    result = {"name": name, "command": command}
    try:
        completed = subprocess.run(
            command, cwd=ROOT, timeout=timeout, check=False,
            stdout=subprocess.PIPE if benchmark else sys.stderr,
            stderr=subprocess.STDOUT if benchmark else None,
            text=True,
        )
        result.update(
            status="passed" if completed.returncode == 0 else "failed",
            exit_code=completed.returncode,
        )
        if benchmark:
            print(completed.stdout, file=sys.stderr, end="")
            metrics = benchmark_metrics(completed.stdout)
            result["metrics"] = metrics
            if not valid_benchmark(metrics):
                result.update(status="failed", reason="missing or invalid benchmark")
    except subprocess.TimeoutExpired:
        result.update(status="failed", reason="timeout")
    except OSError as error:
        result.update(status="failed", reason=str(error))
    result["seconds"] = round(time.monotonic() - start, 3)
    return result


def offline(build, timeout):
    steps = [
        ("native", ["ctest", "--test-dir", str(build), "--output-on-failure",
                    "--no-tests=error"]),
        ("python", [sys.executable, "-m", "pytest", "-q", "-rs",
                    "tools/asset_builder/tests", "browser"]),
    ]
    results = [run_step(name, command, timeout) for name, command in steps]
    if shutil.which("node"):
        files = sorted((ROOT / "browser/js/unit_test").glob("*.js"))
        results.append(run_step(
            "javascript",
            ["node", "--test", "tests/fixtures/locations.test.mjs",
             *(str(path) for path in files)],
            timeout,
        ))
    else:
        results.append({"name": "javascript", "status": "skipped",
                        "reason": "Node.js unavailable"})
    return results


def benchmark_metrics(output):
    marker = "===== EarthForge benchmark ====="
    if marker not in output:
        return {}
    lines = output.rsplit(marker, 1)[1].splitlines()
    metrics = {}
    for line in lines:
        if not line.startswith(("frames=", "process_cpu_s=", "warm_presentation_fps=")):
            continue
        for key, value in re.findall(r"([a-z_]+)=([^\s]+)", line):
            try:
                number = float(value)
                if math.isfinite(number):
                    metrics[key] = number
            except ValueError:
                continue
    return metrics


def valid_benchmark(metrics):
    return (
        metrics.get("frames", 0) > 0
        and metrics.get("elapsed_s", 0) > 0
        and metrics.get("loop_fps", 0) > 0
        and metrics.get("interrupted") == 0
    )


def rendering(args, build, configured):
    if configured.get(args.backend) is not True:
        return {"name": "rendering", "status": "failed",
                "reason": "requested backend not enabled in CMake"}
    viewer = build / "earthforge-viewer"
    command = [
        str(viewer), "--backend", args.backend, "--benchmark",
        "--seconds", str(args.seconds), "--width", str(args.width),
        "--height", str(args.height), "--longitude", str(args.longitude),
        "--latitude", str(args.latitude), "--zoom", str(args.zoom),
    ]
    if args.scenario:
        command.extend(["--scenario", str(args.scenario.resolve())])
    else:
        command.append("--explore")
    return run_step("rendering", command, args.timeout, benchmark=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", choices=("discover", "offline", "rendering"))
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--timeout", type=float, default=120)
    parser.add_argument("--require-all", action="store_true")
    parser.add_argument("--backend", choices=("maplibre", "osgearth", "cesium"))
    parser.add_argument("--seconds", type=int, default=10)
    parser.add_argument("--width", type=int, default=1280)
    parser.add_argument("--height", type=int, default=720)
    parser.add_argument("--longitude", type=float, default=0)
    parser.add_argument("--latitude", type=float, default=0)
    parser.add_argument("--zoom", type=float, default=2)
    parser.add_argument("--scenario", type=Path)
    args = parser.parse_args()
    if args.profile == "rendering":
        if not args.backend:
            parser.error("rendering requires --backend")
        if not (0 < args.seconds < args.timeout and
                1 <= args.width <= 8192 and 1 <= args.height <= 8192 and
                -180 <= args.longitude <= 180 and -90 <= args.latitude <= 90 and
                0 <= args.zoom <= 24):
            parser.error("invalid rendering duration, dimensions or camera")
        if args.scenario and not args.scenario.is_file():
            parser.error("scenario file does not exist")
    if not 0 < args.timeout <= 3600:
        parser.error("timeout must be between zero and 3600 seconds")
    build = args.build.resolve()
    report = {
        "schema": 1,
        "profile": args.profile,
        "build": str(build),
        "configured_backends": backends(build),
        "steps": [],
    }
    if not (build / "CMakeCache.txt").is_file():
        report["steps"] = [{"name": "configuration", "status": "failed",
                            "reason": "missing CMakeCache.txt"}]
    elif args.profile == "offline":
        report["steps"] = offline(build, args.timeout)
    elif args.profile == "rendering":
        report["steps"] = [rendering(args, build, report["configured_backends"])]
    failed = any(
        step["status"] == "failed"
        or (args.require_all and step["status"] == "skipped")
        for step in report["steps"]
    )
    report["status"] = "failed" if failed else "passed"
    print(json.dumps(report, indent=2))
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())

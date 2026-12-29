"""Run existing EarthForge acceptance suites without provisioning dependencies."""

import argparse
import json
import math
import os
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import time
from collections import Counter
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
            command,
            cwd=ROOT,
            timeout=timeout,
            check=False,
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
        ("native", ["ctest", "--test-dir", str(build), "--output-on-failure", "--no-tests=error"]),
        (
            "python",
            [
                sys.executable,
                "-m",
                "pytest",
                "-q",
                "-rs",
                "tools/asset_builder/tests",
                "browser",
                "tests/test_acceptance.py",
                "tests/test_viewer_launcher.py",
                "tests/python/test_launcher_location.py",
            ],
        ),
    ]
    results = [run_step(name, command, timeout) for name, command in steps]
    if shutil.which("node"):
        files = sorted((ROOT / "browser/js/unit_test").glob("*.js"))
        results.append(
            run_step(
                "javascript",
                [
                    "node",
                    "--test",
                    "tests/fixtures/locations.test.mjs",
                    *(str(path) for path in files),
                ],
                timeout,
            )
        )
    else:
        results.append({"name": "javascript", "status": "skipped", "reason": "Node.js unavailable"})
    return results


def benchmark_metrics(output):
    marker = "===== EarthForge benchmark ====="
    if marker not in output:
        return {}
    lines = output.splitlines()
    metrics = {}
    in_report = False
    for line in lines:
        if line == marker:
            in_report = True
            continue
        prefix = ""
        if line.startswith("EarthForge startup "):
            prefix = "startup_"
        elif in_report and line.startswith(
            ("stage_mean_ms ", "warm_processing ", "presentation_interval ")
        ):
            prefix = line.split()[0] + "_"
        elif in_report and line.startswith("regional "):
            prefix = "regional_"
        elif not in_report or not line.startswith(
            ("frames=", "process_cpu_s=", "warm_presentation_fps=", "first_geography_s=")
        ):
            continue
        for key, value in re.findall(r"([a-z_0-9]+)=([^\s]+)", line):
            try:
                number = float(value)
                if math.isfinite(number):
                    metrics[prefix + key] = number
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
        return {
            "name": "rendering",
            "status": "failed",
            "reason": "requested backend not enabled in CMake",
        }
    viewer = build / "earthforge-viewer"
    command = [
        str(viewer),
        "--backend",
        args.backend,
        "--benchmark",
        "--seconds",
        str(args.seconds),
        "--width",
        str(args.width),
        "--height",
        str(args.height),
        "--longitude",
        str(args.longitude),
        "--latitude",
        str(args.latitude),
        "--zoom",
        str(args.zoom),
    ]
    if args.scenario:
        command.extend(["--scenario", str(args.scenario.resolve())])
    else:
        command.append("--explore")
    for option, value in (("--map-pack", args.map_pack), ("--asset-root", args.asset_root)):
        if value:
            command.extend([option, str(value.resolve())])
    if args.shared_geography:
        command.append("--shared-geography")
    result = run_step("rendering", command, args.timeout, benchmark=True)
    if result["status"] == "passed":
        failures = threshold_failures(result["metrics"], args)
        if failures:
            result.update(status="failed", threshold_failures=failures)
    return result


def threshold_failures(metrics, args):
    failures = []
    for key, limit, minimum in (
        ("warm_presentation_fps", args.min_fps, True),
        ("warm_processing_p99_ms", args.max_p99_ms, False),
        (
            "process_peak_rss_kib",
            None if args.max_rss_mib is None else args.max_rss_mib * 1024,
            False,
        ),
    ):
        if limit is None:
            continue
        value = metrics.get(key)
        if value is None or (value < limit if minimum else value > limit):
            failures.append(
                {
                    "metric": key,
                    "actual": value,
                    "limit": limit,
                    "comparison": "minimum" if minimum else "maximum",
                }
            )
    return failures


def validate_assets(args):
    sys.path.insert(0, str(ROOT / "tools/asset_builder"))
    try:
        from builder.catalog import inventory

        assets = {}
        for path in (args.map_pack, args.asset_root):
            if path:
                found = inventory(path.resolve(), check=args.full_asset_check)
                if not found:
                    raise ValueError("No recognized assets")
                assets[str(path.resolve())] = {
                    "counts": dict(Counter(found.values())),
                    "hidden_path_count": sum(
                        any(part.startswith(".") for part in Path(name).parts) for name in found
                    ),
                }
                if args.detailed_inventory:
                    assets[str(path.resolve())]["files"] = found
        return {
            "name": "assets",
            "status": "passed",
            "inventory": assets,
            "full_check": args.full_asset_check,
        }
    except Exception as error:
        return {"name": "assets", "status": "failed", "reason": str(error)}


def revision():
    try:
        return subprocess.check_output(
            ["git", "rev-parse", "HEAD"],
            cwd=ROOT,
            text=True,
            stderr=subprocess.DEVNULL,
            timeout=5,
        ).strip()
    except (OSError, subprocess.SubprocessError):
        return None


def audited(args):
    from network_audit import classify

    report = {
        "schema": 1,
        "revision": revision(),
        "profile": args.profile,
        "network_isolation": "not_verified",
        "steps": [],
    }
    tracer = shutil.which("strace")
    if not tracer:
        report["network_audit"] = {"status": "inconclusive", "reason": "strace unavailable"}
    else:
        with tempfile.TemporaryDirectory(prefix="earthforge-audit-") as directory:
            trace = Path(directory) / "network.trace"
            command = [
                tracer,
                "-f",
                "-e",
                "trace=network",
                "-o",
                str(trace),
                sys.executable,
                str(Path(__file__).resolve()),
                *(
                    arg
                    for arg in sys.argv[1:]
                    if arg not in ("--audit-network", "--require-no-external-network")
                ),
            ]
            try:
                completed = subprocess.run(
                    command, cwd=ROOT, stdout=subprocess.PIPE, text=True, check=False
                )
                report = json.loads(completed.stdout)
                report["network_audit"] = classify(trace.read_text())
                if completed.returncode != 0:
                    report["status"] = "failed"
            except (OSError, ValueError) as error:
                report["network_audit"] = {"status": "inconclusive", "reason": str(error)}
                report["status"] = "failed"
    if (
        args.require_no_external_network
        and report["network_audit"]["status"] != "no_external_observed"
    ):
        report["status"] = "failed"
    report.setdefault("status", "failed")
    report["network_audit"]["enforced"] = False
    print(json.dumps(report, indent=2))
    return int(report["status"] != "passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", choices=("discover", "offline", "rendering", "browser"))
    parser.add_argument("--build", type=Path)
    parser.add_argument("--timeout", type=float, default=120)
    parser.add_argument("--require-all", action="store_true")
    parser.add_argument("--backend", choices=("maplibre", "osgearth", "cesium"))
    parser.add_argument("--seconds", type=int, default=10)
    parser.add_argument("--width", type=int, default=os.getenv("EARTHFORGE_WIDTH", "1280"))
    parser.add_argument("--height", type=int, default=os.getenv("EARTHFORGE_HEIGHT", "720"))
    parser.add_argument("--longitude", type=float, default=0)
    parser.add_argument("--latitude", type=float, default=0)
    parser.add_argument("--zoom", type=float, default=2)
    parser.add_argument("--scenario", type=Path)
    parser.add_argument("--map-pack", type=Path)
    parser.add_argument("--asset-root", type=Path)
    parser.add_argument("--shared-geography", action="store_true")
    parser.add_argument("--full-asset-check", action="store_true")
    parser.add_argument("--min-fps", type=float)
    parser.add_argument("--max-p99-ms", type=float)
    parser.add_argument("--max-rss-mib", type=float)
    parser.add_argument("--detailed-inventory", action="store_true")
    parser.add_argument("--require-network-isolation", action="store_true")
    parser.add_argument("--cesium", type=Path)
    parser.add_argument("--pack", type=Path, action="append", default=[])
    parser.add_argument("--audit-network", action="store_true")
    parser.add_argument("--require-no-external-network", action="store_true")
    args = parser.parse_args()
    if args.pack and (args.profile != "browser" or not args.cesium):
        parser.error("--pack requires browser --cesium")
    if args.cesium and args.profile != "browser":
        parser.error("--cesium requires browser profile")
    if args.profile != "browser" and args.build is None:
        parser.error("--build is required for native profiles")
    for limit in (args.min_fps, args.max_p99_ms, args.max_rss_mib):
        if limit is not None and (not math.isfinite(limit) or limit <= 0):
            parser.error("performance thresholds must be finite and positive")
    if args.shared_geography and not args.map_pack:
        parser.error("shared geography requires --map-pack")
    if args.asset_root and args.backend not in ("maplibre", "osgearth"):
        parser.error("--asset-root requires osgearth or maplibre")
    if args.profile == "rendering":
        use_assets = args.backend == "osgearth" or (args.backend == "maplibre" and not args.map_pack)
        if use_assets and args.asset_root is None and "EARTHFORGE_ASSET_ROOT" in os.environ:
            configured_root = os.environ["EARTHFORGE_ASSET_ROOT"]
            if not configured_root or not Path(configured_root).is_dir():
                parser.error("EARTHFORGE_ASSET_ROOT requires an existing asset directory")
            args.asset_root = Path(configured_root)
        if not args.backend:
            parser.error("rendering requires --backend")
        if not (
            0 < args.seconds <= 300
            and args.seconds < args.timeout
            and 1 <= args.width <= 8192
            and 1 <= args.height <= 8192
            and -180 <= args.longitude <= 180
            and -85 <= args.latitude <= 85
            and 0 <= args.zoom <= 22
        ):
            parser.error("invalid rendering duration, dimensions or camera")
        if args.scenario and not args.scenario.is_file():
            parser.error("scenario file does not exist")
    if not 0 < args.timeout <= 3600:
        parser.error("timeout must be between zero and 3600 seconds")
    if args.audit_network or args.require_no_external_network:
        if args.profile == "discover":
            parser.error("network auditing requires a workload profile")
        return audited(args)
    build = args.build.resolve() if args.build else None
    report = {
        "schema": 1,
        "revision": revision(),
        "platform": {
            "system": platform.system(),
            "machine": platform.machine(),
            "python": platform.python_version(),
        },
        "profile": args.profile,
        "build": str(build) if build else None,
        "network_isolation": "not_verified",
        "network_capabilities": {
            "unshare_present": shutil.which("unshare") is not None,
            "strace_present": shutil.which("strace") is not None,
            "enforcement_supported": False,
        },
        "configured_backends": backends(build) if build else {},
        "steps": [],
    }
    if args.require_network_isolation:
        report["steps"] = [
            {
                "name": "network_isolation",
                "status": "failed",
                "reason": "enforced isolation not implemented",
            }
        ]
    elif args.profile == "browser":
        report["steps"] = [
            run_step(
                "browser_http",
                [sys.executable, "-m", "pytest", "-q", "browser/test_serve.py"],
                args.timeout,
            )
        ]
        report["webgl_verified"] = False
        if args.cesium:
            from browser_acceptance import probe

            report["steps"].append(probe(args.cesium, args.pack, args.timeout))
        else:
            report["steps"].append(
                {
                    "name": "browser_sdk_http",
                    "status": "skipped",
                    "reason": "local Cesium SDK not specified",
                }
            )
    elif not (build / "CMakeCache.txt").is_file():
        report["steps"] = [
            {"name": "configuration", "status": "failed", "reason": "missing CMakeCache.txt"}
        ]
    elif args.profile == "offline":
        report["steps"] = offline(build, args.timeout)
    elif args.profile == "rendering":
        if args.map_pack or args.asset_root:
            report["steps"].append(validate_assets(args))
        if not any(step["status"] == "failed" for step in report["steps"]):
            report["steps"].append(rendering(args, build, report["configured_backends"]))
    failed = any(
        step["status"] == "failed" or (args.require_all and step["status"] == "skipped")
        for step in report["steps"]
    )
    report["status"] = "failed" if failed else "passed"
    print(json.dumps(report, indent=2))
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())

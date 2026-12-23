"""Run existing EarthForge acceptance suites without provisioning dependencies."""

import argparse
import json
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


def run_step(name, command, timeout):
    start = time.monotonic()
    result = {"name": name, "command": command}
    try:
        completed = subprocess.run(
            command, cwd=ROOT, timeout=timeout, check=False, stdout=sys.stderr
        )
        result.update(
            status="passed" if completed.returncode == 0 else "failed",
            exit_code=completed.returncode,
        )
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("profile", choices=("discover", "offline"))
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--timeout", type=float, default=120)
    parser.add_argument("--require-all", action="store_true")
    args = parser.parse_args()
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
    if args.profile == "offline":
        report["steps"] = offline(build, args.timeout)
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

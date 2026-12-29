#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Launch the managed viewer and foreground Termux:X11 after startup stabilizes."""

import json
import math
import os
import shutil
import signal
import subprocess
import sys
from pathlib import Path


def resolve_location(args: list[str]) -> list[str]:
    """Resolve optional device positioning before starting the native viewer."""
    if "--auto-location" not in args:
        return args
    args = [arg for arg in args if arg != "--auto-location"]
    latitude_set = "--latitude" in args
    longitude_set = "--longitude" in args
    if latitude_set != longitude_set:
        raise ValueError("Automatic location requires both coordinate overrides or neither")
    if not latitude_set:
        try:
            result = subprocess.run(
                ["forge-platform", "location", "acquire", "--json", "--include-coordinates"],
                capture_output=True, text=True, check=True, timeout=8,
            )
            fix = json.loads(result.stdout)
            if not isinstance(fix, dict) or fix.get("status") != "qualified":
                raise ValueError("Unqualified location")
            latitude, longitude = fix["latitude_deg"], fix["longitude_deg"]
            if any(isinstance(v, bool) or not isinstance(v, (int, float))
                   for v in (latitude, longitude)):
                raise ValueError("Invalid location")
            if not (math.isfinite(latitude) and math.isfinite(longitude)
                    and abs(latitude) <= 85 and abs(longitude) <= 180):
                raise ValueError("Location outside viewer limits")
        except (OSError, subprocess.SubprocessError, ValueError, KeyError, OverflowError):
            raise ValueError("Qualified device location unavailable or outside viewer limits") from None
        args.extend(["--latitude", str(latitude), "--longitude", str(longitude)])
    if not any(flag in args for flag in ("--scenario", "--explore", "--relative-scenario")):
        args.append("--relative-scenario")
    return args


def viewer_arguments(args: list[str], env: dict[str, str]) -> list[str]:
    """Keep input paths relative to the caller when the viewer starts in the repository."""
    args = args.copy()
    if args[:1] == ["--maplibre"] and env.get("EARTHFORGE_SCENARIO"):
        if not any(flag in args for flag in ("--scenario", "--explore", "--relative-scenario")):
            args.extend(["--scenario", env["EARTHFORGE_SCENARIO"]])
    paths = {
        "--asset-root", "--map-pack", "--road-archive", "--boundaries", "--scenario", "--earth-scene"
    }
    for index, option in enumerate(args[:-1]):
        if option in paths and args[index + 1]:
            args[index + 1] = str(Path(args[index + 1]).absolute())
    for key in ("EARTHFORGE_ASSET_ROOT", "EARTHFORGE_MAP_PACK", "EARTHFORGE_ROAD_ARCHIVE",
                "EARTHFORGE_SDK_ROOT"):
        if env.get(key):
            env[key] = str(Path(env[key]).absolute())
    return resolve_location(args)


def main() -> int:
    root = Path(__file__).resolve().parents[1]
    env = os.environ.copy()
    termux = bool(env.get("TERMUX_VERSION")) or env.get("PREFIX", "").endswith("/com.termux/files/usr")
    if termux:
        env.setdefault("DISPLAY", ":1")
        env.setdefault("SDL_VIDEODRIVER", "x11")
        if shutil.which("xdpyinfo"):
            try:
                subprocess.run(
                    ["xdpyinfo"], env=env, stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL, check=True, timeout=5,
                )
            except (subprocess.SubprocessError, OSError):
                print("EarthForge: existing X11 display is not reachable", file=sys.stderr)
                return 1
    try:
        args = viewer_arguments(sys.argv[1:], env)
    except ValueError as error:
        print(f"EarthForge: {error}", file=sys.stderr)
        return 2
    maplibre = args[:1] == ["--maplibre"]
    if maplibre:
        args = args[1:]
        preset = "viewer-termux" if termux else "viewer-maplibre"
        if termux:
            env.pop("LIBGL_ALWAYS_SOFTWARE", None)
            env.update(EGL_PLATFORM="surfaceless", MESA_LOADER_DRIVER_OVERRIDE="zink",
                       GALLIUM_DRIVER="zink")
        command = [str(root / "build" / preset / "earthforge-viewer"), "--backend", "maplibre",
                   "--fit-display"]
        if not any(flag in args for flag in ("--explore", "--scenario", "--relative-scenario")):
            command.extend(["--scenario", str(root / "data/detroit.scenario")])
        command.extend(["--installed-map-pack", *args])
    else:
        profile = env.get("EARTHFORGE_CPU_PROFILE", "portable")
        command = [
            "bash", str(root / "scripts/earthforge-sdk"), "--osgearth",
            "--profile", profile, "--run",
            str(root / "build/viewer-osgearth/earthforge-viewer"),
            "--backend", "osgearth", *args,
        ]
    child = None
    stopping = 0

    def terminate_group(signum: int) -> None:
        if child is not None and child.returncode is None:
            try:
                os.killpg(child.pid, signum)
            except ProcessLookupError:
                pass

    def forward(signum: int, _frame: object) -> None:
        nonlocal stopping
        if stopping:
            terminate_group(signal.SIGKILL)
            return
        stopping = signum
        terminate_group(signum)
        # Bound shutdown even when the viewer stops producing output.
        signal.alarm(5)

    previous = {sig: signal.signal(sig, forward)
                for sig in (signal.SIGALRM, signal.SIGINT, signal.SIGTERM, signal.SIGHUP)}
    try:
        child = subprocess.Popen(
            command, cwd=root, env=env, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, text=True, errors="replace",
            start_new_session=True,
        )
        if stopping:
            terminate_group(stopping)
        # Slow audit cases may never meet the 30-frame stability threshold.
        ready = ("EarthForge startup first_present_ms="
                 if "--native-roads" in args or maplibre
                 else "EarthForge startup timing_stable_ms=")
        switched = False
        assert child.stdout is not None
        for line in child.stdout:
            print(line, end="", flush=True)
            if (
                termux and env.get("EARTHFORGE_FOREGROUND_X11") != "0"
                and not switched and not stopping
                and line.startswith(ready)
                and child.poll() is None
            ):
                switched = True
                try:
                    subprocess.run(
                        ["am", "start", "-n", "com.termux.x11/.MainActivity"],
                        env=env, check=True, timeout=10,
                    )
                except (OSError, subprocess.SubprocessError) as error:
                    print(f"EarthForge: X11 foreground switch failed: {error}", file=sys.stderr)
        status = child.wait()
        # SDL may handle SIGINT with a normal exit. Stop the benchmark loop anyway.
        if stopping:
            return 128 + stopping
        return status if status >= 0 else 128 - status
    finally:
        signal.alarm(0)
        if child is not None:
            terminate_group(signal.SIGKILL)
            child.wait()
            if child.stdout is not None:
                child.stdout.close()
        for sig, handler in previous.items():
            signal.signal(sig, handler)


if __name__ == "__main__":
    sys.exit(main())

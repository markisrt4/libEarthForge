#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Launch the managed viewer and foreground Termux:X11 after startup stabilizes."""

import os
import shutil
import signal
import subprocess
import sys
from pathlib import Path


def main() -> int:
    root = Path(__file__).resolve().parents[1]
    env = os.environ.copy()
    termux = bool(env.get("TERMUX_VERSION")) or "/com.termux/" in env.get("PREFIX", "")
    if termux:
        env.setdefault("DISPLAY", ":1")
        env.setdefault("SDL_VIDEODRIVER", "x11")
        if shutil.which("xdpyinfo"):
            try:
                subprocess.run(
                    ["xdpyinfo"],
                    env=env,
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                    check=True,
                    timeout=5,
                )
            except (subprocess.SubprocessError, OSError):
                print("EarthForge: existing X11 display is not reachable", file=sys.stderr)
                return 1
    profile = env.get("EARTHFORGE_CPU_PROFILE", "portable")
    command = [
        "bash",
        str(root / "scripts/earthforge-sdk"),
        "--osgearth",
        "--profile",
        profile,
        "--run",
        str(root / "build/viewer-osgearth/earthforge-viewer"),
        "--backend",
        "osgearth",
        *sys.argv[1:],
    ]
    with subprocess.Popen(
        command,
        cwd=root,
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        errors="replace",
        start_new_session=True,
    ) as child:
        stopping = False

        def forward(signum: int, _frame: object) -> None:
            nonlocal stopping
            try:
                os.killpg(child.pid, signal.SIGKILL if stopping else signum)
            except ProcessLookupError:
                pass
            stopping = True

        previous = {sig: signal.signal(sig, forward) for sig in (signal.SIGINT, signal.SIGTERM)}
        switched = False
        try:
            assert child.stdout is not None
            for line in child.stdout:
                print(line, end="", flush=True)
                if (
                    termux
                    and not switched
                    and not stopping
                    and line.startswith("EarthForge startup timing_stable_ms=")
                    and child.poll() is None
                ):
                    switched = True
                    try:
                        subprocess.run(
                            ["am", "start", "-n", "com.termux.x11/.MainActivity"],
                            env=env,
                            check=True,
                            timeout=10,
                        )
                    except (OSError, subprocess.SubprocessError) as error:
                        print(f"EarthForge: X11 foreground switch failed: {error}", file=sys.stderr)
            status = child.wait()
            return status if status >= 0 else 128 - status
        finally:
            if child.poll() is None:
                try:
                    os.killpg(child.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
            for sig, handler in previous.items():
                signal.signal(sig, handler)


if __name__ == "__main__":
    sys.exit(main())

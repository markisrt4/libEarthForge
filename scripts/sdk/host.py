# SPDX-License-Identifier: MIT
"""Native host information. Diagnostics must work before provisioning."""
import os
from pathlib import Path
import platform
import shutil
import subprocess

PREFIX = os.getenv("PREFIX", "")
TERMUX = bool(PREFIX and (os.getenv("TERMUX_VERSION") or PREFIX.endswith("/com.termux/files/usr")))
ARCH = {"x86_64": "amd64", "aarch64": "arm64", "arm64": "arm64"}.get(platform.machine(), platform.machine())
CXX = os.getenv("CXX") or ("clang++" if TERMUX else "c++")
CC = os.getenv("CC") or ("clang" if TERMUX else "cc")


def query(*args):
    try:
        return subprocess.check_output(args, stderr=subprocess.DEVNULL, text=True).strip()
    except (OSError, subprocess.CalledProcessError):
        return ""


def resources(root):
    memory = {}
    try:
        for line in Path("/proc/meminfo").read_text().splitlines():
            key, value = line.split(":", 1)
            memory[key] = int(value.split()[0]) * 1024
    except OSError:
        pass
    available = memory.get("MemAvailable")
    group = Path("/sys/fs/cgroup")
    try:
        free = int((group / "memory.max").read_text()) - int((group / "memory.current").read_text())
        available = max(0, min(available or free, free))
    except (ValueError, OSError):
        pass
    try:
        cores = len(os.sched_getaffinity(0))
    except (AttributeError, OSError):
        cores = os.cpu_count() or 1
    while not root.exists():
        root = root.parent
    return dict(cores=cores, available_bytes=available, swap_free_bytes=memory.get("SwapFree"),
                storage_free_bytes=shutil.disk_usage(root).free,
                recommended_jobs=max(1, min(cores, (available or 0) // (2 << 30))))


def report(root, abi):
    try:
        distro = platform.freedesktop_os_release()["PRETTY_NAME"]
    except (AttributeError, OSError, KeyError):
        distro = None
    try:
        runtime = abi(CXX)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        runtime = str(error)
    modules = "gl egl glesv2 x11 xinerama xrandr sdl2 zlib libpng libjpeg libtiff-4 libwebp freetype2 fontconfig libcurl gdal proj geos sqlite3 protobuf icu-uc libuv"
    return dict(system="android" if TERMUX else platform.system(), termux=TERMUX, arch=ARCH,
                distribution="Termux" if TERMUX else distro, **resources(root),
                compiler=query(CXX, "--version").partition("\n")[0], abi=runtime,
                tools={tool: query(tool, "--version").partition("\n")[0] or None
                       for tool in ("cmake", "ninja", "git", "ccache", "docker", "podman", "pkg-config")},
                display=bool(os.getenv("DISPLAY")), graphics=query("glxinfo", "-B") if os.getenv("DISPLAY") else None,
                libraries={lib: query("pkg-config", "--modversion", lib) or None for lib in modules.split()})

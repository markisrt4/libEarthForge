# SPDX-License-Identifier: MIT
"""Offline native consumer probes. All loader settings are child-local."""

import gzip
import json
import os
import re
import struct
import subprocess
import threading
import zipfile
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

from globe import COMPONENTS, output, run
from host import ARCH, CXX, PREFIX, TERMUX, query, select_cpu_profile

PROBES = Path(__file__).resolve().parents[2] / "cmake/sdk-probe"
PLUGINS = {
    "openscenegraph": "png jpeg tiff gif gdal freetype curl gz zip".split(),
    "osgearth": "earth osgearth_engine_rex webp gltf".split(),
}
LINKS = {
    "libosg.so": ("GL",),
    "libosgViewer.so": ("X11", "Xinerama", "Xrandr"),
    **{
        f"osgdb_{plugin}.so": (lib,)
        for plugin, lib in zip(
            "png jpeg tiff gif gdal freetype curl gz webp".split(),
            "png jpeg tiff gif gdal freetype curl z webp".split(),
            strict=True,
        )
    },
}


def plugins(name, prefix):
    return [prefix / "lib/osgPlugins-3.6.5" / f"osgdb_{part}.so" for part in PLUGINS[name]]


def normalize_termux_runpaths(prefix):
    """Remove only the known toolchain path from freshly staged ELF files."""
    if not TERMUX:
        return
    system_lib = (Path(PREFIX) / "lib").resolve()
    for lib in sorted(prefix.rglob("*.so*")):
        if lib.is_symlink() or not lib.is_file():
            continue
        with lib.open("rb") as stream:
            if stream.read(4) != b"\x7fELF":
                continue
        dynamic = output("readelf", "-d", lib)
        for _field, value in re.findall(r"\((RUNPATH|RPATH)\).*?\[(.*?)\]", dynamic):
            entries = value.split(":")
            retained = [
                entry
                for entry in entries
                if not (entry.startswith("/") and Path(entry).resolve() == system_lib)
            ]
            if retained == entries:
                continue
            if not retained or any(entry not in ("$ORIGIN", "$ORIGIN/..") for entry in retained):
                raise ValueError(f"Unexpected runtime paths in {lib}: {value}")
            run("patchelf", "--set-rpath", ":".join(retained), lib)


def integrity(name, prefix, arch):
    libs = COMPONENTS if name == "openscenegraph" else ["osgEarth"]
    headers = (
        ["osg/Group", "osgDB/ReadFile", "osgViewer/Viewer"]
        if name == "openscenegraph"
        else ["osgEarth/MapNode"]
    )
    for header in headers:
        if not (prefix / "include" / header).is_file():
            raise ValueError(f"Missing header {header}")
    required = [prefix / "lib" / f"lib{part}.so" for part in libs] + plugins(name, prefix)
    for lib in required:
        with lib.open("rb") as stream:
            header = stream.read(20)
        if (
            header[:6] != b"\x7fELF\x02\x01"
            or int.from_bytes(header[18:20], "little") != {"arm64": 183, "amd64": 62}[arch]
        ):
            raise ValueError(f"Wrong ELF architecture: {lib}")
        dynamic = output("readelf", "-d", lib)
        if lib.name.startswith("lib") and "(SONAME)" not in dynamic:
            raise ValueError(f"Missing library SONAME in {lib}")
        for needed in LINKS.get(lib.name, ()):
            if not re.search(r"NEEDED.*\[lib" + needed + r"\d*\.so", dynamic):
                raise ValueError(f"{lib.name} lacks direct lib{needed} linkage")
        for field, value in re.findall(r"\((RUNPATH|RPATH|SONAME)\).*?\[(.*?)\]", dynamic):
            if field == "SONAME":
                if "/" in value or (lib.parent / value).resolve() != lib.resolve():
                    raise ValueError(f"Broken SONAME {value}")
            elif any(path not in ("$ORIGIN", "$ORIGIN/..") for path in value.split(":")):
                raise ValueError(f"Non-relocatable {field} in {lib}")
    for file in prefix.rglob("*"):
        if file.suffix in (".pc", ".cmake") and file.is_file():
            data = file.read_text()
            if any(
                marker in data for marker in (str(prefix), "/forge-sdk/", "/work/", "/payload/")
            ):
                raise ValueError(f"Stale build or staging path in {file}")


def tile_model(directory, filename, color, vertices=None):
    """Write a deterministic colored GLB triangle."""
    vertices = vertices or (0, -30000, -30000, 0, -30000, 30000, 0, 30000, 0)
    positions = struct.pack("<9f", *vertices)
    model = {
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0}],
        "buffers": [{"byteLength": len(positions)}],
        "bufferViews": [{"buffer": 0, "byteLength": len(positions), "target": 34962}],
        "accessors": [
            {
                "bufferView": 0,
                "componentType": 5126,
                "count": 3,
                "type": "VEC3",
                "min": [min(vertices[i::3]) for i in range(3)],
                "max": [max(vertices[i::3]) for i in range(3)],
            }
        ],
        "materials": [
            {
                "doubleSided": True,
                "emissiveFactor": color,
                "pbrMetallicRoughness": {
                    "baseColorFactor": [*color, 1],
                    "metallicFactor": 0,
                    "roughnessFactor": 1,
                },
            }
        ],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "material": 0}]}],
    }
    data = json.dumps(model).encode()
    data += b" " * (-len(data) % 4)
    chunks = (
        struct.pack("<I4s", len(data), b"JSON")
        + data
        + struct.pack("<I4s", len(positions), b"BIN\0")
        + positions
    )
    (directory / filename).write_bytes(struct.pack("<4sII", b"glTF", 2, 12 + len(chunks)) + chunks)


def tiles_fixture(directory):
    tile_model(directory, "root.glb", [1, 0, 1])
    root = {
        "boundingVolume": {"sphere": [0, 0, 0, 45000]},
        "geometricError": 0,
        "transform": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 6388137, 0, 0, 1],
        "refine": "REPLACE",
        "content": {"uri": "root.glb"},
    }
    (directory / "tileset.json").write_text(
        json.dumps({"asset": {"version": "1.1"}, "geometricError": 0, "root": root})
    )
    scene = (directory / "local.earth").read_text()
    layer = '<ThreeDTiles name="tiles"><url>tileset.json</url></ThreeDTiles>'
    (directory / "tiles.earth").write_text(scene.replace("</map>", layer + "\n</map>"))
    tile_model(directory, "child.glb", [1, 1, 0])
    root["geometricError"] = 20000
    root["children"] = [
        {
            "boundingVolume": {"sphere": [0, 0, 0, 45000]},
            "geometricError": 0,
            "content": {"uri": "child.glb"},
        }
    ]
    (directory / "hierarchy.json").write_text(
        json.dumps({"asset": {"version": "1.1"}, "geometricError": 20000, "root": root})
    )
    (directory / "hierarchy.earth").write_text(
        scene.replace("</map>", layer.replace("tileset.json", "hierarchy.json") + "\n</map>")
    )


def streaming_fixture(directory, base_url):
    """Three levels, two independently colored branches, served over loopback."""
    import copy

    root = copy.deepcopy(json.loads((directory / "hierarchy.json").read_text())["root"])
    root["geometricError"] = 20000
    root["children"] = []
    for name, sign, color, leaf_color in (
        ("left", -1, [1, 1, 0], [1, 0, 0]),
        ("right", 1, [0, 1, 1], [0, 0, 1]),
    ):
        vertices = (0, sign * 3000, -22000, 0, sign * 3000, 22000, 0, sign * 28000, 0)
        tile_model(directory, name + ".glb", color, vertices)
        tile_model(directory, name + "-leaf.glb", leaf_color, vertices)
        bound = {"sphere": [0, sign * 15000, 0, 30000]}
        root["children"].append(
            {
                "boundingVolume": bound,
                "geometricError": 1000,
                "content": {"uri": name + ".glb"},
                "children": [
                    {
                        "boundingVolume": bound,
                        "geometricError": 0,
                        "content": {"uri": name + "-leaf.glb"},
                    }
                ],
            }
        )
    (directory / "stream.json").write_text(
        json.dumps({"asset": {"version": "1.1"}, "geometricError": 20000, "root": root})
    )
    scene = (directory / "local.earth").read_text()
    (directory / "stream.earth").write_text(
        scene.replace(
            "</map>",
            f'<ThreeDTiles name="tiles"><url>{base_url}/stream.json</url></ThreeDTiles></map>',
        )
    )


class StreamingHandler(SimpleHTTPRequestHandler):
    """Record every GET/HEAD and completed response body writes."""

    def do_GET(self):
        import time

        self.request_started = time.monotonic()
        with self.server.transfer_lock:
            self.server.requests.append((self.path, self.request_started))
        super().do_GET()

    def do_HEAD(self):
        import time

        with self.server.transfer_lock:
            self.server.requests.append(("HEAD " + self.path, time.monotonic()))
        super().do_HEAD()

    def copyfile(self, source, outputfile):
        import time

        count = 0
        while chunk := source.read(65536):
            outputfile.write(chunk)
            count += len(chunk)
        with self.server.transfer_lock:
            self.server.transfers.append((self.path, count, self.request_started, time.monotonic()))


def validate_streaming(log, requests, transfers, sizes, max_growth_kib):
    phases = {
        int(p): float(t) for p, t in re.findall(r"STREAM phase=(\d+) monotonic_s=([\d.]+)", log)
    }
    if set(phases) != set(range(9)) or any(phases[i] >= phases[i + 1] for i in range(8)):
        raise ValueError("Missing or unordered streaming phases")
    levels = {
        "/stream.json": 0,
        "/root.glb": 0,
        "/left.glb": 1,
        "/right.glb": 1,
        "/left-leaf.glb": 2,
        "/right-leaf.glb": 2,
    }
    if len(requests) != len(levels) or {p for p, _ in requests} != set(levels):
        raise ValueError("Unexpected, repeated or missing HTTP requests")
    if len(transfers) != len(levels) or {t[0] for t in transfers} != set(levels):
        raise ValueError("Missing or repeated completed transfers")
    for path, began in requests:
        level = levels[path]
        if (level and began < phases[level]) or began >= phases[level + 1]:
            raise ValueError(f"Premature or late HTTP request: {path}")
    for path, count, began, ended in transfers:
        if count != sizes[path] or ended < began or ended >= phases[levels[path] + 1]:
            raise ValueError(f"Incomplete or late HTTP transfer: {path}")
    latency = {
        int(p): float(t)
        for p, t in re.findall(r"PASS hierarchy phase=(\d+)[^\n]*refinement_ms=([\d.]+)", log)
    }
    rss = {int(p): int(k) for p, k in re.findall(r"phase_end=(\d+) VmRSS:\s+(\d+) kB", log)}
    if set(latency) != set(range(9)) or set(rss) != set(range(9)):
        raise ValueError("Missing visibility or RSS samples")
    growth = max(rss[i + 4] - rss[i] for i in range(1, 5))
    if growth > max_growth_kib:
        raise ValueError(f"Warm-cycle RSS growth {growth} KiB exceeds {max_growth_kib} KiB")
    print(f"PASS demand ordering and warm reuse; growth_kib={growth} limit_kib={max_growth_kib}")
    for cold, warm in ((1, 5), (2, 6)):
        print(f"CACHE level={cold} cold_ms={latency[cold]} warm_ms={latency[warm]}")
    return growth


def streaming_graphics(binary, args, env, directory, server):
    import time

    limit = int(os.getenv("EARTHFORGE_STREAM_MAX_GROWTH_KIB", "16384"))
    if limit < 0:
        raise ValueError("Streaming memory limit must be nonnegative")
    sizes = {
        "/" + name: (directory / name).stat().st_size
        for name in (
            "stream.json",
            "root.glb",
            "left.glb",
            "right.glb",
            "left-leaf.glb",
            "right-leaf.glb",
        )
    }
    for attempt in range(args.repeat):
        with server.transfer_lock:
            server.transfers.clear()
            server.requests.clear()
        start = time.monotonic()
        # Fresh process and isolated disk cache; warm visits occur within that process.
        cache = directory / f"stream-cache-{attempt}"
        cache.mkdir()
        trial_env = dict(env, OSGEARTH_CACHE_PATH=str(cache))
        result = subprocess.run(
            [binary, "--stream", str(max(54, args.seconds))],
            cwd=directory,
            env=trial_env,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            errors="replace",
            timeout=max(54, args.seconds) + 90,
        )
        print(result.stdout, flush=True)
        with server.transfer_lock:
            transfers = list(server.transfers)
            requests = list(server.requests)
        for path, count, began, ended in transfers:
            print(
                f"HTTP transfer path={path} bytes={count} start_s={began - start:.3f} duration_ms={(ended - began) * 1000:.2f}"
            )
        print(
            f"HTTP trial={attempt + 1} requests={len(requests)} bytes={sum(t[1] for t in transfers)}"
        )
        if result.returncode or re.search(
            r"gl(?:CompileShader|LinkProgram).*FAILED|Program will not link|ASSERTION FAILURE",
            result.stdout,
            re.IGNORECASE,
        ):
            raise ValueError(f"HTTP streaming qualification failed: exit={result.returncode}")
        validate_streaming(result.stdout, requests, transfers, sizes, limit)
        print("PASS HTTP streaming content transfers", flush=True)


def check_image_dependencies():
    import sys

    try:
        from PIL import features
    except ImportError as exc:
        raise ValueError(
            f"Pillow unavailable in {sys.executable}; use the host Python or install matching Pillow"
        ) from exc
    missing = [codec for codec in ("libtiff", "webp") if not features.check(codec)]
    if missing:
        raise ValueError("Pillow missing codecs: " + ", ".join(missing))


def fixtures(directory, earth):
    check_image_dependencies()
    try:
        from PIL import Image, TiffImagePlugin
    except ImportError as exc:
        raise ValueError("Offline qualification requires Python Pillow with TIFF and WebP") from exc
    image = Image.new("RGB", (16, 8), (225, 40, 15))
    for suffix in ["png", "jpeg", "tiff", "gif"] + (["webp"] if earth else []):
        image.save(directory / ("sample." + suffix))
    png = (directory / "sample.png").read_bytes()
    (directory / "sample.png.gz").write_bytes(gzip.compress(png, mtime=0))
    with zipfile.ZipFile(directory / "sample.zip", "w", zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("sample.png", png)
    if earth:
        # Pixel-is-area geographic grid, EPSG:4326, covering the globe.
        tags = TiffImagePlugin.ImageFileDirectory_v2()
        for tag, values in [
            (33550, (0.25, 0.25, 0.0)),
            (33922, (0.0, 0.0, 0.0, -180.0, 90.0, 0.0)),
            (34735, (1, 1, 0, 3, 1024, 0, 1, 2, 1025, 0, 1, 1, 2048, 0, 1, 4326)),
        ]:
            tags.tagtype[tag] = 3 if tag == 34735 else 12
            tags[tag] = values
        world = Image.new("RGB", (1440, 720), (35, 100, 140))
        world.paste((70, 160, 75), (360, 180, 1080, 540))
        world.save(directory / "world.tif", tiffinfo=tags)
        Image.new("F", world.size, 120.0).save(directory / "height.tif", tiffinfo=tags)
        (directory / "local.earth").write_text("""<map version="2">
  <GDALImage name="local"><url>world.tif</url></GDALImage>
  <GDALElevation name="height"><url>height.tif</url></GDALElevation>
</map>
""")
        tiles_fixture(directory)


def graphics(command, args, env, cwd):
    failures = []
    cases = [command]
    if command[-1] == "--graphics" and (cwd / "tiles.earth").exists():
        cases.append([command[0], "--tiles"])
        if (cwd / "hierarchy.earth").exists():
            cases.append([command[0], "--hierarchy"])
    for attempt in range(args.repeat):
        for case in cases:
            print(f"Graphics run {attempt + 1} case={case[-1]}", flush=True)
            try:
                result = subprocess.run(
                    [*case, str(args.seconds)],
                    cwd=cwd,
                    env=env,
                    timeout=args.seconds + 90,
                    stdout=subprocess.PIPE,
                    stderr=subprocess.STDOUT,
                    text=True,
                    errors="replace",
                )
                log = result.stdout or ""
                print(log, end="", flush=True)
                status = result.returncode
                if re.search(
                    r"gl(?:CompileShader|LinkProgram).*FAILED|Program will not link|ASSERTION FAILURE",
                    log,
                    re.IGNORECASE,
                ):
                    status = status or "shader/state failure"
            except subprocess.TimeoutExpired:
                status = "timeout"
            print(f"Graphics run {attempt + 1} exit={status}", flush=True)
            if status:
                failures.append((str(case[-1]), status))
    if failures:
        raise ValueError(f"Graphics unavailable or failed: {failures}")


def map_graphics(build, args, env):
    run("cmake", "--build", build, "--target", "map_probe", env=env)
    graphics([build / "map_probe"], args, env, build)


def runtime_env(prefixes):
    libs = [str(path / "lib") for path in prefixes]
    env = dict(os.environ, OSG_LIBRARY_PATH=os.pathsep.join(libs), LD_BIND_NOW="1")
    if TERMUX:
        libs.append(str(Path(PREFIX) / "lib"))
    env["LD_LIBRARY_PATH"] = os.pathsep.join(libs)
    env.pop("LD_PRELOAD", None)
    return env


def probe(name, folder, osg, build, args):
    profile = select_cpu_profile()
    flags = ["-DCMAKE_CXX_FLAGS=-march=armv8-a+lse"] if profile == "arm64-lse" else []
    earth = name == "osgearth"
    prefix = folder / "prefix"
    integrity(name, prefix, ARCH)
    prefixes = [osg / "prefix"] + ([prefix] if earth else [])
    env = runtime_env(prefixes)
    env.update(NO_PROXY="127.0.0.1", no_proxy="127.0.0.1", PROJ_NETWORK="OFF")
    run(
        "cmake",
        "-S",
        PROBES / "openscenegraph",
        "-B",
        build,
        "-G",
        "Ninja",
        "-DCMAKE_CXX_COMPILER=" + CXX,
        "-DOSG_DIR=" + str(prefixes[0]),
        "-DEARTH_PREFIX=" + (str(prefix) if earth else ""),
        *flags,
        env=env,
    )
    run("cmake", "--build", build, "--parallel", "1", env=env)
    binary = build / "osg_probe"
    run(build / "plane_probe", env=env, timeout=30)
    run(build / "atomic_probe", env=env, timeout=180)
    print("PASS C++20 consumer link", flush=True)
    backends = ["openscenegraph"] + (["osgearth"] if earth else [])
    for backend, path in zip(backends, prefixes, strict=True):
        for plugin in plugins(backend, path):
            run(build / "load_plugin", plugin, *prefixes, env=env, timeout=30)
            print(f"PASS immediate load {plugin.name}", flush=True)
    if args.probe:
        return
    directory = build / "fixtures"
    directory.mkdir()
    fixtures(directory, earth)
    font = (
        os.getenv("EARTHFORGE_TEST_FONT")
        or query("fc-match", "-f", "%{file}", "sans")
        or "/system/fonts/Roboto-Regular.ttf"
    )
    if not Path(font).is_file():
        raise ValueError("Set EARTHFORGE_TEST_FONT to a local TrueType file")
    handler = partial(StreamingHandler, directory=str(directory))
    with ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
        server.transfers = []
        server.requests = []
        server.transfer_lock = threading.Lock()
        if earth:
            streaming_fixture(directory, f"http://127.0.0.1:{server.server_port}")
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            run(
                binary,
                "--offline",
                font,
                f"http://127.0.0.1:{server.server_port}/sample.png",
                env=env,
                cwd=directory,
                timeout=90,
            )
            if args.graphics and earth:
                streaming_graphics(binary, args, env, directory, server)
        finally:
            server.shutdown()
            worker.join()
    if args.graphics:
        graphics([binary, "--graphics"], args, env, directory)
    else:
        print("SKIP graphics (requires --qualify --graphics)")

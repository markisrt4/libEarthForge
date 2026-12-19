# SPDX-License-Identifier: MIT
"""Offline native consumer probes. All loader settings are child-local."""
from functools import partial
import gzip
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
import re
import subprocess
import threading
import zipfile

from globe import COMPONENTS, output, run
from host import ARCH, CXX, PREFIX, TERMUX, query

PROBES = Path(__file__).resolve().parents[2] / "cmake/sdk-probe"
PLUGINS = {"openscenegraph": "png jpeg tiff gif gdal freetype curl gz zip".split(),
           "osgearth": "earth osgearth_engine_rex webp".split()}
LINKS = {"libosg.so": ("GL",), "libosgViewer.so": ("X11", "Xinerama", "Xrandr"),
         **{f"osgdb_{plugin}.so": (lib,) for plugin, lib in
            zip("png jpeg tiff gif gdal freetype curl gz webp".split(),
                "png jpeg tiff gif gdal freetype curl z webp".split())}}


def plugins(name, prefix):
    return [prefix / "lib/osgPlugins-3.6.5" / f"osgdb_{part}.so" for part in PLUGINS[name]]


def integrity(name, prefix, arch):
    libs = COMPONENTS if name == "openscenegraph" else ["osgEarth"]
    headers = ["osg/Group", "osgDB/ReadFile", "osgViewer/Viewer"] if name == "openscenegraph" else ["osgEarth/MapNode"]
    for header in headers:
        if not (prefix / "include" / header).is_file():
            raise ValueError(f"Missing header {header}")
    required = [prefix / "lib" / f"lib{part}.so" for part in libs] + plugins(name, prefix)
    for lib in required:
        with lib.open("rb") as stream:
            header = stream.read(20)
        if header[:6] != b"\x7fELF\x02\x01" or int.from_bytes(header[18:20], "little") != {"arm64": 183, "amd64": 62}[arch]:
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
            if any(marker in data for marker in (str(prefix), "/forge-sdk/", "/work/", "/payload/")):
                raise ValueError(f"Stale build or staging path in {file}")


def fixtures(directory, earth):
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
        for tag, values in [(33550, (.25, .25, 0.)), (33922, (0., 0., 0., -180., 90., 0.)),
                            (34735, (1, 1, 0, 3, 1024, 0, 1, 2, 1025, 0, 1, 1, 2048, 0, 1, 4326))]:
            tags.tagtype[tag] = 3 if tag == 34735 else 12
            tags[tag] = values
        world = Image.new("RGB", (1440, 720), (35, 100, 140))
        world.paste((70, 160, 75), (360, 180, 1080, 540))
        world.save(directory / "world.tif", tiffinfo=tags)
        Image.new("F", world.size, 120.).save(directory / "height.tif", tiffinfo=tags)
        (directory / "local.earth").write_text("""<map version="2">
  <GDALImage name="local"><url>world.tif</url></GDALImage>
  <GDALElevation name="height"><url>height.tif</url></GDALElevation>
</map>
""")


def graphics(command, args, env, cwd):
    failures = []
    for attempt in range(args.repeat):
        try:
            result = subprocess.run([*command, str(args.seconds)], cwd=cwd, env=env,
                                    timeout=args.seconds + 90)
            status = result.returncode
        except subprocess.TimeoutExpired:
            status = "timeout"
        print(f"Graphics run {attempt + 1} exit={status}", flush=True)
        if status:
            failures.append(status)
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
    earth = name == "osgearth"
    prefix = folder / "prefix"
    integrity(name, prefix, ARCH)
    prefixes = [osg / "prefix"] + ([prefix] if earth else [])
    env = runtime_env(prefixes)
    env.update(NO_PROXY="127.0.0.1", no_proxy="127.0.0.1", PROJ_NETWORK="OFF")
    run("cmake", "-S", PROBES / "openscenegraph", "-B", build, "-G", "Ninja",
        "-DCMAKE_CXX_COMPILER=" + CXX, "-DOSG_DIR=" + str(prefixes[0]),
        "-DEARTH_PREFIX=" + (str(prefix) if earth else ""), env=env)
    run("cmake", "--build", build, "--parallel", "1", env=env)
    binary = build / "osg_probe"
    run(build / "atomic_probe", env=env, timeout=180)
    print("PASS C++20 consumer link", flush=True)
    for backend, path in zip(("openscenegraph", "osgearth"), prefixes):
        for plugin in plugins(backend, path):
            run(build / "load_plugin", plugin, *prefixes, env=env, timeout=30)
            print(f"PASS immediate load {plugin.name}", flush=True)
    if args.probe:
        return
    directory = build / "fixtures"
    directory.mkdir()
    fixtures(directory, earth)
    font = os.getenv("EARTHFORGE_TEST_FONT") or query("fc-match", "-f", "%{file}", "sans") or "/system/fonts/Roboto-Regular.ttf"
    if not Path(font).is_file():
        raise ValueError("Set EARTHFORGE_TEST_FONT to a local TrueType file")
    handler = partial(SimpleHTTPRequestHandler, directory=str(directory))
    with ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            run(binary, "--offline", font, f"http://127.0.0.1:{server.server_port}/sample.png",
                env=env, cwd=directory, timeout=90)
        finally:
            server.shutdown()
            worker.join()
    if args.graphics:
        graphics([binary, "--graphics"], args, env, directory)
    else:
        print("SKIP graphics (requires --qualify --graphics)")

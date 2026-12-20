"""Generate an external osgEarth scene referencing installed imagery in place."""

import json
import math
import os
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory
from xml.etree import ElementTree as ET

from . import catalog
from .local_imagery_pack import LocalImageryPack
from .local_imagery_pyramid import LocalImageryPyramidPack


def discover_images(root: Path):
    """Discover published imagery only, without validating unrelated assets."""
    paths = [root / "manifest.json"]
    for directory in (root, root / "map-packs", root / "maps/3d/packs"):
        if directory.is_dir():
            paths.extend(sorted(directory.glob("*/manifest.json")))
    images = []
    for path in dict.fromkeys(paths):
        if not path.is_file() or not path.resolve().is_relative_to(root):
            continue
        if path.parent != root and (
            path.parent.name.startswith(".")
            or path.parent.name.endswith((".download", ".artifacts"))
        ):
            continue
        pack = catalog.read(path)
        if pack.get("kind") == "imagery-pyramid":
            LocalImageryPyramidPack.load(path.parent)
            kind = "imagery-pyramid"
        elif "image" in pack:
            LocalImageryPack.load(path.parent)
            kind = "imagery"
        else:
            continue
        w, s, e, n = pack["bounds_deg"]
        if not all(math.isfinite(v) for v in (w, s, e, n)) or not (
            -180 <= w < e <= 180 and -90 <= s < n <= 90
        ):
            raise ValueError(f"Invalid imagery coverage: {path}")
        images.append((path, kind))

    def order(item):
        path, _ = item
        pack = catalog.read(path)
        w, s, e, n = pack["bounds_deg"]
        return (-((e - w) * (n - s)), str(path))

    return sorted(images, key=order)


def scene(root: Path, destination: Path, dry_run: bool):
    root = root.resolve()
    destination = destination.absolute()
    if (
        destination.resolve().is_relative_to(root)
        or destination.exists()
        or destination.is_symlink()
    ):
        raise ValueError("Choose a new scene directory outside the installed dataset")
    images = discover_images(root)
    if not images:
        raise ValueError("No imagery found")
    credits = list(dict.fromkeys(catalog.read(p)["attribution"] for p, _ in images))
    result = {"scene": str(destination / "local.earth"), "attribution": credits}
    if dry_run:
        return result
    destination.parent.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, GDAL_PAM_ENABLED="NO")
    with TemporaryDirectory(dir=destination.parent) as tmp:
        output = Path(tmp) / "scene"
        output.mkdir()
        doc = ET.Element("map", name="EarthForge local imagery", type="geocentric")
        for i, (path, kind) in enumerate(images):
            pack = catalog.read(path)
            node = ET.SubElement(
                doc, "GDALImage", name=pack["title"] + " · " + pack["attribution"]
            )
            if kind == "imagery-pyramid":
                source = (path.parent / pack["database"]).resolve()
                url = str(source)
            else:
                w, s, e, n = pack["bounds_deg"]
                source = output / f"image-{i}.vrt"
                subprocess.run(
                    [
                        "gdal_translate",
                        "-q",
                        "-of",
                        "VRT",
                        "-a_srs",
                        "EPSG:4326",
                        "-a_ullr",
                        str(w),
                        str(n),
                        str(e),
                        str(s),
                        (path.parent / pack["image"]).resolve(),
                        source,
                    ],
                    env=env,
                    check=True,
                )
                # GDAL may emit a relative source path. Resolve it before moving the VRT.
                tree = ET.parse(source)
                for filename in tree.iter("SourceFilename"):
                    if filename.get("relativeToVRT") == "1":
                        filename.text = str((output / filename.text).resolve())
                        filename.set("relativeToVRT", "0")
                tree.write(source, encoding="utf-8")
                url = source.name
            data = json.loads(
                subprocess.check_output(["gdalinfo", "-json", source], env=env)
            )
            if "coordinateSystem" not in data or not data.get("bands"):
                raise ValueError("GDAL cannot locate imagery")
            ET.SubElement(node, "url").text = url
        ET.indent(doc)
        ET.ElementTree(doc).write(output / "local.earth", encoding="utf-8")
        output.rename(destination)
    return result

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
            kind = "imagery-pyramid"
        elif "image" in pack:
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


def select_images(images, center=None, budget_mib=256, max_layers=1):
    """Bound startup selection by estimated decoded RGBA bytes, not file size."""
    if budget_mib <= 0 or max_layers < 1 or max_layers > 4:
        raise ValueError("Invalid imagery budget or layer limit")
    candidates = []
    for path, kind in images:
        pack = catalog.read(path)
        w, s, e, n = pack["bounds_deg"]
        if center is not None:
            lat, lon = center
            if not (s <= lat <= n and w <= lon <= e):
                continue
        # Pyramids are tiled; reserve a conservative working-set allowance.
        cost = 64 * 2**20 if kind == "imagery-pyramid" else (
            int(pack["width"]) * int(pack["height"]) * 4
        )
        if cost <= 0:
            raise ValueError("Invalid imagery dimensions")
        candidates.append((path, kind, cost))
    selected = []
    remaining = budget_mib * 2**20
    for path, kind, cost in candidates:
        if cost <= remaining:
            selected.append((path, kind))
            remaining -= cost
        if len(selected) == max_layers:
            break
    if not selected:
        raise ValueError("No imagery fits requested coverage and decoded budget")
    return selected, budget_mib * 2**20 - remaining


def scene(root: Path, destination: Path, dry_run: bool, *,
          center=None, budget_mib=256, max_layers=1):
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
    discovered = len(images)
    images, estimated = select_images(images, center, budget_mib, max_layers)
    for path, kind in images:
        loader = LocalImageryPyramidPack if kind == "imagery-pyramid" else LocalImageryPack
        loader.load(path.parent)
    credits = list(dict.fromkeys(catalog.read(p)["attribution"] for p, _ in images))
    result = {
        "scene": str(destination / "local.earth"), "attribution": credits,
        "discovered": discovered, "selected": len(images),
        "estimated_decoded_bytes": estimated,
        "selected_manifests": [str(p) for p, _ in images],
    }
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

"""Generate an external osgEarth scene referencing installed imagery in place."""

import json
import os
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory
from xml.etree import ElementTree as ET

from . import catalog


def scene(root: Path, destination: Path, dry_run: bool):
    root = root.resolve()
    destination = destination.absolute()
    if (
        destination.resolve().is_relative_to(root)
        or destination.exists()
        or destination.is_symlink()
    ):
        raise ValueError("Choose a new scene directory outside the installed dataset")
    assets = catalog.inventory(root, True)
    images = [
        (root / name, kind)
        for name, kind in assets.items()
        if kind in {"imagery", "imagery-pyramid"}
    ]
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

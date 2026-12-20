"""ORC-compatible relief and imagery packs from georeferenced rasters."""

import math
import sqlite3
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from contextlib import closing
from pathlib import Path

from . import terrain
from .catalog import write
from .local_imagery_pyramid import LocalImageryPyramidPack
from .local_terrain_pack import load_terrain
from .validate import sha256


def command(*args):
    subprocess.run(list(map(str, args)), stdout=sys.stderr, check=True)


def terrain_tiles(bounds, divisions=4):
    west, south, east, north = bounds
    for row in range(divisions):
        for column in range(divisions):
            yield (
                f"r{row}-c{column}",
                (
                    west + (east - west) * column / divisions,
                    south + (north - south) * row / divisions,
                    west + (east - west) * (column + 1) / divisions,
                    south + (north - south) * (row + 1) / divisions,
                ),
            )


def grid(tile, spec, bounds, size, sources):
    west, south, east, north = bounds
    dx = (east - west) / (size - 1)
    dy = (north - south) / (size - 1)
    with tempfile.TemporaryDirectory() as tmp:
        tif = Path(tmp) / "grid.tif"
        xyz = Path(tmp) / "grid.xyz"
        command(
            "gdalwarp",
            "-wm",
            128,
            "-t_srs",
            "EPSG:4326",
            "-te",
            west - dx / 2,
            south - dy / 2,
            east + dx / 2,
            north + dy / 2,
            "-ts",
            size,
            size,
            "-r",
            "bilinear",
            "-ot",
            "Float32",
            "-dstnodata",
            -9999,
            *sources,
            tif,
        )
        command("gdal_translate", "-of", "XYZ", tif, xyz)
        heights = [float(line.split()[2]) for line in xyz.read_text().splitlines()]
    if len(heights) != size * size or any(not -500 <= v <= 9000 for v in heights):
        raise ValueError("Incomplete or invalid elevation coverage")
    with tempfile.TemporaryDirectory(dir=tile.parent) as tmp:
        stage = Path(tmp)
        write(
            stage / "terrain.json",
            {
                "width": size,
                "height": size,
                "heights_m": heights,
                "reference_height_m": heights[len(heights) // 2],
                "vertical_datum": spec["vertical_datum"],
            },
        )
        write(
            stage / "manifest.json",
            {
                "schema": 1,
                "layers": ["terrain"],
                "tiles": [],
                "title": spec["dataset"],
                "bounds_deg": bounds,
                "source": spec["provider"],
                "rights_reference": spec["license"],
                "attribution": spec["attribution"],
                "sha256": sha256(stage / "terrain.json"),
            },
        )
        load_terrain(stage)
        stage.rename(tile)


def detail_levels(bounds, spacing_m):
    if not math.isfinite(spacing_m) or spacing_m <= 0:
        raise ValueError("Expected positive spacing in metres")
    w, s, e, n = bounds
    width = (e - w) * 111320 * math.cos(math.radians((s + n) / 2))
    height = (n - s) * 111320
    return [[max(1, math.ceil(max(width, height) / (128 * spacing_m))), 129, 0]]


def definitions(spec):
    levels = spec.get("levels", [[1, 65, 0]])
    definitions = []
    for level, (divisions, size, zoom) in enumerate(levels):
        if not all(type(v) is int for v in (divisions, size, zoom)) or not (
            1 <= divisions <= 8 and 2 <= size <= 129 and 0 <= zoom <= 18
        ):
            raise ValueError("Invalid terrain LOD")
        for name, bounds in terrain_tiles(spec["bounds_deg"], divisions):
            definitions.append((f"l{level}-{name}", bounds, size, level, zoom))
    if not 1 <= len(definitions) <= 64 or len(levels) > 9:
        raise ValueError("Terrain pack exceeds LOD limits")
    maximum = spec["maximum_zoom"]
    if (
        type(maximum) is not int
        or not 1 <= maximum <= 18
        or any(z > maximum for _, _, z in levels)
    ):
        raise ValueError("Invalid terrain zoom limits")
    return definitions


def mosaic(pack, spec, sources, jobs):
    tiles = definitions(spec)
    pack.mkdir(parents=True, exist_ok=True)

    def process(definition):
        name, bounds, size, level, zoom = definition
        tile = pack / name
        if not tile.exists():
            if sources:
                grid(tile, spec, bounds, size, sources)
            else:
                terrain.download_bounds(tile, spec["dataset"], bounds, size=size)
        state = load_terrain(tile)
        if (
            state.width != size
            or state.height != size
            or (sources and state.vertical_datum != spec["vertical_datum"])
        ):
            raise ValueError("Incompatible cached tile")
        return {
            "id": name,
            "path": name,
            "bounds_deg": bounds,
            "detail_level": level,
            "minimum_zoom": zoom,
            "sha256": sha256(tile / "terrain.json"),
        }

    with ThreadPoolExecutor(max_workers=jobs) as pool:
        records = list(pool.map(process, tiles))
    write(
        pack / "manifest.json",
        {
            "schema": 3,
            "layers": ["terrain"],
            "title": spec["dataset"],
            "bounds_deg": spec["bounds_deg"],
            "attribution": spec["attribution"],
            "tiles": records,
            "maximum_zoom": spec.get("maximum_zoom", 18),
        },
    )
    states = load_terrain(pack)
    if len({s.vertical_datum for s in states.tiles}) != 1:
        raise ValueError("Mixed vertical datums")


def check_imagery(spec):
    maximum_zoom = spec["maximum_zoom"]
    minimum_zoom = spec["minimum_zoom"]
    bounds = spec["bounds_deg"]
    if (
        type(minimum_zoom) is not int
        or type(maximum_zoom) is not int
        or not 0 <= minimum_zoom <= maximum_zoom <= 18
        or min(bounds[1], -bounds[3]) < -85.05112878
    ):
        raise ValueError("Invalid Web Mercator coverage or zoom")
    w, s, e, n = bounds

    def mercator(lat):
        return math.asinh(math.tan(math.radians(lat))) / (2 * math.pi)

    estimate = sum(
        (math.ceil((e - w) * 2**z / 360) + 1)
        * (math.ceil((mercator(n) - mercator(s)) * 2**z) + 1)
        for z in range(minimum_zoom, maximum_zoom + 1)
    )
    if estimate > min(spec.get("max_tiles", 100000), 100000):
        raise ValueError("Imagery exceeds offline tile budget")


def imagery(pack, spec, sources):
    check_imagery(spec)
    minimum_zoom, maximum_zoom = spec["minimum_zoom"], spec["maximum_zoom"]
    bounds = spec["bounds_deg"]
    pack.mkdir(parents=True, exist_ok=True)
    database = pack / "imagery.mbtiles"
    database.unlink(missing_ok=True)
    cutline = []
    if "polygon" in spec:
        region = pack / "region.geojson"
        write(
            region,
            {
                "type": "FeatureCollection",
                "features": [
                    {"type": "Feature", "geometry": spec["polygon"], "properties": {}}
                ],
            },
        )
        cutline = ["-cutline", region]
    resolution = 2 * math.pi * 6378137 / (256 * 2**maximum_zoom)
    command(
        "gdalwarp",
        "-wm",
        128,
        "-te_srs",
        "EPSG:4326",
        "-te",
        *bounds,
        "-t_srs",
        "EPSG:3857",
        "-tr",
        resolution,
        resolution,
        "-tap",
        "-r",
        "bilinear",
        "-dstalpha",
        "-of",
        "MBTiles",
        "-co",
        "TILE_FORMAT=WEBP",
        "-co",
        "QUALITY=88",
        *cutline,
        *sources,
        database,
    )
    factors = [2**i for i in range(1, maximum_zoom - minimum_zoom + 1)]
    if factors:
        command("gdaladdo", "-r", "average", database, *factors)
    with closing(sqlite3.connect(database)) as connection:
        low, high = connection.execute(
            "SELECT min(zoom_level),max(zoom_level) FROM tiles"
        ).fetchone()
        if (low, high) != (minimum_zoom, maximum_zoom):
            raise ValueError(f"Unexpected zoom coverage {low}–{high}")
        for key, value in (("minzoom", low), ("maxzoom", high)):
            connection.execute("DELETE FROM metadata WHERE name=?", (key,))
            connection.execute(
                "INSERT INTO metadata(name,value) VALUES(?,?)", (key, str(value))
            )
        connection.commit()
    write(
        pack / "manifest.json",
        {
            "schema": 1,
            "kind": "imagery-pyramid",
            "coverage": spec["dataset"],
            "database": database.name,
            "sha256": sha256(database),
            "bounds_deg": bounds,
            "title": spec["dataset"],
            "attribution": spec["attribution"],
            "rights": spec["license"],
            "native_zoom": high,
            "ground_pixel_spacing_m_at_center": resolution
            * math.cos(math.radians((bounds[1] + bounds[3]) / 2)),
        },
    )
    LocalImageryPyramidPack.load(pack)


def paged(root, spec, sources, jobs):
    """Assemble coarse coverage as bounded mosaics with a lazy catalog."""
    from .catalog import read

    records = []
    for name, bounds in terrain_tiles(spec["bounds_deg"], spec["partitions"]):
        path = root / "maps/3d/packs" / name
        mosaic(path, spec | {"bounds_deg": bounds}, sources, jobs)
        tiles = read(path / "manifest.json")["tiles"]
        for i, (tile, state) in enumerate(
            zip(tiles, load_terrain(path).tiles, strict=True)
        ):
            records.append(
                {
                    "id": f"{name}--{i}",
                    "path": str((path / tile["path"]).relative_to(root)),
                    "sha256": tile["sha256"],
                    "bounds_deg": tile["bounds_deg"],
                    "width": state.width,
                    "height": state.height,
                    "datum": state.vertical_datum,
                    "minimum_zoom": state.minimum_zoom,
                }
            )
    if len({r["datum"] for r in records}) != 1:
        raise ValueError("Mixed vertical datums")
    (root / "active").mkdir(exist_ok=True)
    write(
        root / "active/catalog.json",
        {
            "schema": 1,
            "kind": "terrain-index",
            "tiles": records,
            "title": spec["dataset"],
            "attribution": spec["attribution"],
        },
    )

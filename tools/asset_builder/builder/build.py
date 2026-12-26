# SPDX-FileCopyrightText: 2026 Mark G. Russell
# SPDX-License-Identifier: MIT

"""Acquire and process geographic sources."""

from __future__ import annotations

import hashlib
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path
from urllib.request import Request, urlopen

from . import cache
from .geofabrik import Region

CACHE_ROOT = cache.default_root()

TILEMAKER_CONFIG = Path("/opt/tilemaker/resources/config-openmaptiles.json")
TILEMAKER_PROCESS = Path("/opt/tilemaker/resources/process-openmaptiles.lua")
CENSUS_PRIMARY_ROADS_VINTAGE = 2026
CENSUS_PRIMARY_ROADS_URL = f"https://www2.census.gov/geo/tiger/TIGER{CENSUS_PRIMARY_ROADS_VINTAGE}/PRIMARYROADS/tl_{CENSUS_PRIMARY_ROADS_VINTAGE}_us_primaryroads.zip"
NATIONAL_FREEWAYS_PROCESS = (
    Path(__file__).resolve().parents[1] / "templates/process-census-primary-roads.lua"
)


class BuildError(RuntimeError):
    pass


def run(cmd: list[str], *, cwd: Path | None = None) -> None:
    print("+", " ".join(str(x) for x in cmd), flush=True)
    subprocess.run(cmd, cwd=cwd, stdout=sys.stderr, check=True)


def _download(url: str, destination: Path) -> None:
    destination.parent.mkdir(parents=True, exist_ok=True)
    if destination.exists() and destination.stat().st_size > 0:
        print(f"Using cached {destination.name}")
        return
    tmp = destination.with_suffix(destination.suffix + ".part")
    action = "Resuming" if tmp.exists() and tmp.stat().st_size else "Downloading"
    print(f"{action} {url}", flush=True)
    run(
        [
            "curl",
            "--fail",
            "--location",
            "--retry",
            "8",
            "--retry-delay",
            "5",
            "--retry-all-errors",
            "--connect-timeout",
            "30",
            "--speed-limit",
            "1024",
            "--speed-time",
            "120",
            "--continue-at",
            "-",
            "--user-agent",
            "EarthForge/1.0",
            "--output",
            str(tmp),
            url,
        ]
    )
    if not tmp.is_file() or tmp.stat().st_size <= 0:
        raise BuildError(f"Download produced no data: {url}")
    tmp.replace(destination)


def _md5_file(path: Path) -> str:
    digest = hashlib.md5()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest().lower()


def _sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest().lower()


def _download_and_verify(region: Region, *, cache_root: Path | None = None) -> Path:
    root = cache_root if cache_root is not None else CACHE_ROOT
    (root / "pbf").mkdir(parents=True, exist_ok=True)
    with cache.directory_lock(root / "pbf"):
        return _refresh_pbf(region, root)


def _refresh_pbf(region: Region, root: Path) -> Path:
    if not region.pbf_url.startswith("https://download.geofabrik.de/"):
        raise BuildError("Expected a Geofabrik HTTPS source")
    cached = root / "pbf" / f"{region.safe_id}.osm.pbf"
    try:
        with urlopen(
            Request(region.pbf_url + ".md5", headers={"User-Agent": "EarthForge/1.0"}),
            timeout=30,
        ) as response:
            expected = (
                response.read().decode("utf-8", errors="replace").split()[0].lower()
            )
    except (IndexError, OSError) as exc:
        raise BuildError(f"Cannot verify {region.id}") from exc
    if not re.fullmatch("[0-9a-f]{32}", expected):
        raise BuildError("Invalid Geofabrik checksum")
    if not cached.exists() or _md5_file(cached) != expected:
        pending = cached.with_suffix("." + expected + ".pbf")
        _download(region.pbf_url, pending)
        if _md5_file(pending) != expected:
            pending.unlink()
            raise BuildError(f"MD5 mismatch for {region.id}")
        run(["osmium", "fileinfo", "-e", str(pending)])
        pending.replace(cached)
    run(["osmium", "fileinfo", "-e", str(cached)])
    return cached


def _parse_bbox(value: str) -> str:
    numbers = [float(match) for match in BBOX_NUMBER.findall(value)]
    if len(numbers) != 4:
        raise BuildError(f"Could not parse merged map bounding box: {value!r}")
    west, south, east, north = numbers
    if not (-180 <= west <= east <= 180 and -90 <= south <= north <= 90):
        raise BuildError(f"Invalid merged map bounding box: {value!r}")
    return ",".join(format(number, ".12g") for number in numbers)


def _pbf_bbox(pbf: Path) -> str:
    result = subprocess.run(
        ["osmium", "fileinfo", "-e", "-g", "data.bbox", str(pbf)],
        check=True,
        capture_output=True,
        text=True,
    )
    return _parse_bbox(result.stdout.strip())


def _merge_for_build(pbfs, scratch):
    if len(pbfs) == 1:
        return pbfs[0], None
    history = scratch / "selected-regions-history.osh.pbf"
    merged = scratch / "selected-regions.osm.pbf"
    history.unlink(missing_ok=True)
    merged.unlink(missing_ok=True)
    # Adjacent Geofabrik extracts overlap at their boundaries and can contain
    # different versions of the same OSM object. Preserve those versions while
    # merging, then collapse the history to the newest object state before any
    # consumer (osmium export, tilemaker, Valhalla) sees the combined dataset.
    run(
        [
            "osmium",
            "merge",
            "--with-history",
            "--overwrite",
            "-f",
            "pbf,history=true",
            "-o",
            str(history),
            *(str(p) for p in pbfs),
        ]
    )
    run(["osmium", "time-filter", "--overwrite", "-o", str(merged), str(history)])
    run(["osmium", "fileinfo", "-e", str(merged)])
    return merged, _pbf_bbox(merged)


def _build_vector_tiles(
    tilemaker_input: Path, output: Path, store_name: str, scratch, bbox=None
) -> None:
    output.unlink(missing_ok=True)
    store = scratch / store_name
    if store.exists():
        shutil.rmtree(store)
    store.mkdir(parents=True)
    command = [
        "tilemaker",
        "--input",
        str(tilemaker_input),
        "--output",
        str(output),
        "--config",
        str(TILEMAKER_CONFIG),
        "--process",
        str(TILEMAKER_PROCESS),
        "--store",
        str(store),
    ]
    if bbox:
        command.extend(["--bbox", bbox])
    run(command)


def _national_freeway_archive() -> Path:
    archive = (
        CACHE_ROOT / "census" / f"tl_{CENSUS_PRIMARY_ROADS_VINTAGE}_us_primaryroads.zip"
    )
    _download(CENSUS_PRIMARY_ROADS_URL, archive)
    return archive


def _national_freeway_source_record(archive: Path | None = None) -> dict:
    record = {
        "dataset": "U.S. Census Bureau TIGER/Line Primary Roads",
        "vintage": CENSUS_PRIMARY_ROADS_VINTAGE,
        "url": CENSUS_PRIMARY_ROADS_URL,
        "path": "maps/vector/us-freeways.mbtiles",
    }
    if archive is not None and archive.is_file():
        record["archive_sha256"] = _sha256_file(archive)
    return record


def _build_national_freeways(output_root, scratch, archive: Path | None = None) -> dict:
    archive = archive or _national_freeway_archive()
    source_name = f"tl_{CENSUS_PRIMARY_ROADS_VINTAGE}_us_primaryroads.shp"
    source = f"/vsizip/{archive}/{source_name}"
    converted = scratch / "us-primary-roads"
    shapefile = converted / source_name
    if converted.exists():
        shutil.rmtree(converted)
    converted.mkdir(parents=True)
    run(
        [
            "ogr2ogr",
            "-f",
            "ESRI Shapefile",
            "-t_srs",
            "EPSG:4326",
            str(shapefile),
            source,
        ]
    )
    config = scratch / "census-primary-roads.json"
    config.write_text(
        json.dumps(
            {
                "layers": {
                    "transportation": {
                        "minzoom": 4,
                        "maxzoom": 14,
                        "source": str(shapefile),
                        "source_columns": ["FULLNAME", "RTTYP", "MTFCC"],
                        "simplify_below": 12,
                        "simplify_level": 0.0001,
                        "combine_lines_below": 10,
                    },
                    "transportation_name": {
                        "minzoom": 7,
                        "maxzoom": 14,
                        "source": str(shapefile),
                        "source_columns": ["FULLNAME", "RTTYP", "MTFCC"],
                        "simplify_below": 12,
                        "simplify_level": 0.0001,
                    },
                },
                "settings": {
                    "minzoom": 4,
                    "maxzoom": 14,
                    "basezoom": 14,
                    "include_ids": False,
                    "compress": "gzip",
                    "name": "EarthForge US primary roads",
                    "version": str(CENSUS_PRIMARY_ROADS_VINTAGE),
                    "description": "Nationwide freeway overview from U.S. Census Bureau TIGER/Line Primary Roads",
                    "bounding_box": [-180, -90, 180, 90],
                },
            },
            indent=2,
        )
        + "\n",
        encoding="utf-8",
    )
    output = output_root / "maps/vector/us-freeways.mbtiles"
    output.unlink(missing_ok=True)
    store = scratch / "tilemaker-freeways-store"
    if store.exists():
        shutil.rmtree(store)
    store.mkdir(parents=True)
    run(
        [
            "tilemaker",
            "--output",
            str(output),
            "--config",
            str(config),
            "--process",
            str(NATIONAL_FREEWAYS_PROCESS),
            "--store",
            str(store),
        ]
    )
    return _national_freeway_source_record(archive)


BBOX_NUMBER = re.compile(r"[-+]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][-+]?\d+)?")

"""Build immutable versions with an input-addressed recovery directory."""

import math
import os
import re
import shutil
import tempfile
from pathlib import Path

from . import build, catalog, formats, map_3d, poi_index, raster, validate
from .local_imagery_state import LocalImageryState


def plan(path):
    spec = catalog.read(path)
    if not isinstance(spec, dict):
        raise TypeError("Expected a specification object")
    names = spec.pop("sources", [])
    if not isinstance(names, list) or not all(isinstance(n, str) for n in names):
        raise ValueError("Expected source paths")
    sources = [(path.parent / name).resolve(strict=True) for name in names]
    kind = spec["type"]
    for key in ("dataset", "provider", "revision", "attribution", "license"):
        if not isinstance(spec[key], str) or not spec[key].strip():
            raise ValueError(f"Missing {key}")
    if not re.fullmatch("[A-Za-z0-9][A-Za-z0-9._-]*", spec["dataset"]):
        raise ValueError("Invalid dataset name")
    if kind not in (
        "terrain",
        "imagery",
        "vector",
        "search",
        "buildings",
        "boundaries",
        "roads",
    ):
        raise ValueError("Unsupported asset type")
    if "polygon" in spec:
        if kind != "imagery" or not sources:
            raise ValueError("Polygon clipping requires local imagery")
        polygon = catalog.read(path.parent / spec["polygon"])
        if polygon.get("type") != "Polygon" or not polygon.get("coordinates"):
            raise ValueError("Expected a GeoJSON Polygon")
        x, y = zip(*polygon["coordinates"][0], strict=True)
        spec["bounds_deg"] = [min(x), min(y), max(x), max(y)]
        spec["polygon"] = polygon
    if kind in ("terrain", "imagery", "buildings"):
        LocalImageryState(
            spec["dataset"],
            spec["attribution"],
            *(math.radians(v) for v in spec["bounds_deg"]),
        )
    if not sources and (kind, spec["provider"]) not in {
        ("terrain", "usgs-3dep"),
        ("terrain", "usgs-dem"),
        ("imagery", "usda-naip"),
        ("imagery", "usgs-naip-export"),
    }:
        raise ValueError("Local sources required")
    overview = (
        kind == "imagery" and not sources and spec["provider"] == "usgs-naip-export"
    )
    if overview:
        size = spec["image_size"]
        if len(size) != 2 or any(
            type(n) is not int or not 4 <= n <= 8192 or n % 4 for n in size
        ):
            raise ValueError(
                "Expected two image dimensions divisible by four, up to 8192"
            )
    elif kind == "imagery":
        raster.check_imagery(spec)
    if kind == "terrain":
        if "spacing_m" in spec:
            if "levels" in spec:
                raise ValueError("Specify levels or spacing_m")
            spec["levels"] = raster.detail_levels(spec["bounds_deg"], spec["spacing_m"])
        spec.setdefault("levels", [[1, 65, 0]])
        spec.setdefault("maximum_zoom", 18)
        tiles = raster.definitions(spec)
        if "partitions" in spec:
            n = spec["partitions"]
            if (
                type(n) is not int
                or n < 1
                or n * n * len(tiles) > 4096
                or len(spec["levels"]) != 1
                or "spacing_m" in spec
            ):
                raise ValueError(
                    "Paged terrain requires one explicit LOD and at most 4096 grids"
                )
        if (sources or spec["provider"] == "usgs-dem") and (
            not spec.get("vertical_datum") or spec.get("units") != "m"
        ):
            raise ValueError("Specify vertical_datum and metre units")
        if not sources and spec["provider"] == "usgs-3dep":
            w, s, e, n = spec["bounds_deg"]
            if not (-125 <= w < e <= -66 and 24 <= s < n <= 50):
                raise ValueError("Online adapter limited to contiguous US envelope")
    if kind == "roads" and len(sources) != 1:
        raise ValueError("Expected one TIGER archive")
    if kind == "boundaries" and len({p.name for p in sources}) != len(sources):
        raise ValueError("Duplicate boundary filename")
    representation = formats.OUTPUTS[kind]
    if kind == "terrain" and "partitions" in spec:
        representation = formats.TERRAIN_INDEX
    if overview:
        representation = formats.OVERVIEW
    metadata = {"format": representation, "crs": formats.output_crs(representation)}
    if not overview and kind in ("vector", "roads", "imagery"):
        metadata["tile_scheme"] = "TMS"
    if kind == "terrain":
        metadata.update(units="m", order="north-first")
    inputs = {
        "algorithm": 1,
        "output": metadata,
        "config": spec,
        "sources": [{"name": p.name, "sha256": validate.sha256(p)} for p in sources],
    }
    if kind in ("vector", "search", "roads"):
        inputs["output"]["artifact_layout"] = 2
    if kind == "vector" and "style" in spec:
        if not isinstance(spec["style"], str) or not spec["style"].endswith(".json"):
            raise ValueError("Expected a JSON style")
        if Path(spec["style"]).parent != Path("maps/styles"):
            raise ValueError("Expected style under maps/styles")
        files = catalog.style_files(path.parent, spec["style"], "maps/vector/vector.mbtiles")
        if any(Path(n).parent != Path("maps/boundaries") for n in files if n != spec["style"]):
            raise ValueError("Expected GeoJSON under maps/boundaries")
        inputs["style_files"] = {name: validate.sha256(p) for name, p in files.items()}
    return inputs, sources


def process(root, spec, sources, jobs, *, overview_cache=None):
    maps = root / "maps"
    name = spec["dataset"]
    pack = maps / "3d/packs" / name
    kind = spec["type"]
    if kind == "terrain":
        if "partitions" in spec:
            raster.paged(root, spec, sources, jobs)
        else:
            raster.mosaic(pack, spec, sources, jobs)
    elif kind == "imagery" and not sources:
        from .regional_imagery import download

        download(
            pack,
            bounds=spec["bounds_deg"],
            title=name,
            cache_directory=overview_cache or root.parent / (".naip-" + catalog.identity(spec)),
            image_size=tuple(spec["image_size"]),
        )
    elif kind == "imagery":
        raster.imagery(pack, spec, sources)
    elif kind == "boundaries":
        dest = maps / "boundaries"
        dest.mkdir(parents=True, exist_ok=True)
        for p in sources:
            if p.suffix != ".geojson":
                raise ValueError("Expected GeoJSON boundaries")
            shutil.copyfile(p, dest / p.name)
    elif kind == "buildings":
        source = maps / "source"
        source.mkdir(parents=True, exist_ok=True)
        for i, p in enumerate(sources):
            (source / f"{i}.osm.pbf").symlink_to(p)
        try:
            map_3d.build_pack(root, name, {name: (name, spec["bounds_deg"])})
        finally:
            shutil.rmtree(source)
    else:
        with tempfile.TemporaryDirectory() as scratch:
            scratch = Path(scratch)
            (maps / "vector").mkdir(parents=True, exist_ok=True)
            if kind == "roads":
                build._build_national_freeways(root, scratch, sources[0])
                (maps / "vector/us-freeways.mbtiles").rename(
                    maps / "vector/major-roads.mbtiles"
                )
                return
            pbf, bbox = build._merge_for_build(sources, scratch)
            if kind == "vector":
                output = maps / "vector/vector.mbtiles"
                build._build_vector_tiles(pbf, output, "store", scratch, bbox)
                validate.validate_mbtiles(output)
            else:
                output = maps / "search/search.sqlite"
                output.parent.mkdir(exist_ok=True)
                output.unlink(missing_ok=True)
                poi_index.build_search_index(pbf, output)


def needs_receipts(inputs):
    """Static regional crops become content-addressable after acquisition."""
    return (not inputs["sources"] and not inputs.get("receipts")
            and inputs["config"]["provider"] in ("usgs-dem", "usda-naip"))


def generate(path, output, jobs=1, force=False, dry_run=False, *, cache_root=None):
    inputs, sources = plan(path)
    key = catalog.identity(inputs)
    if not 1 <= jobs <= min(16, os.cpu_count() or 1):
        raise ValueError("Invalid worker count")
    spec = inputs["config"]
    staged = needs_receipts(inputs)
    if dry_run:
        return {"id": None if staged else key, "inputs": inputs}
    if output.exists():
        previous = formats.comparable(catalog.read(output / "earthforge.json")["inputs"])
        if force or any(previous.get(k) != v for k, v in inputs.items()):
            raise ValueError(
                "Choose a new output path to preserve the installed dataset"
            )
        return catalog.inventory(output, True)
    if cache_root is not None and not force:
        from .cached_generation import publish

        return publish(cache_root, path, output, inputs, sources, jobs)
    if staged:
        from .static_region_sources import acquire

        sources, inputs["receipts"] = acquire(
            spec, output.parent / ".earthforge-crops", jobs
        )
        key = catalog.identity(inputs)
    output.parent.mkdir(parents=True, exist_ok=True)
    stage = output.with_name(f".{output.name}.{key}.partial")
    if force or inputs["config"]["type"] != "terrain":
        stage = Path(tempfile.mkdtemp(dir=output.parent, prefix=".build-"))
    stage.mkdir(exist_ok=True)
    if stage.is_symlink() or any(p.is_symlink() for p in stage.rglob("*")):
        raise ValueError("Unexpected staging link")
    copy_style(path, stage, inputs)
    process(stage, inputs["config"], sources, jobs)
    result = seal(stage, inputs, key)
    stage.rename(output)
    return result


def copy_style(path, stage, inputs):
    for name, digest in inputs.get("style_files", {}).items():
        target = stage / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path.parent / name, target)
        if validate.sha256(target) != digest:
            raise ValueError("Style input changed during generation")


def seal(stage, inputs, key):
    catalog.write(
        stage / "earthforge.json",
        {
            "schema": 1,
            "id": key,
            "inputs": inputs,
            "artifacts": catalog.artifacts(stage),
        },
    )
    return catalog.inventory(stage, True)

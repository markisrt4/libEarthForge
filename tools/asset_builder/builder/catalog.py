"""Read-only discovery, content identity, and validation of installed packs."""

import hashlib
import json
from pathlib import Path
from tempfile import NamedTemporaryFile

from . import formats, map_3d, validate
from .local_imagery_pack import LocalImageryPack
from .local_imagery_pyramid import LocalImageryPyramidPack
from .local_terrain_pack import load_terrain


def read(path):
    return json.loads(path.read_text(encoding="utf-8"))


def write(path, data):
    data = json.dumps(data, indent=2, allow_nan=False) + "\n"
    with NamedTemporaryFile(
        "w", encoding="utf-8", dir=path.parent, delete=False
    ) as target:
        target.write(data)

    pending = Path(target.name)
    try:
        pending.replace(path)
    finally:
        pending.unlink(missing_ok=True)


def identity(inputs):
    return hashlib.sha256(
        json.dumps(
            inputs, sort_keys=True, separators=(",", ":"), allow_nan=False
        ).encode()
    ).hexdigest()


def files(root):
    for p in sorted(root.rglob("*")):
        if p.is_symlink():
            raise ValueError(f"Unexpected link in generated dataset: {p}")
        if p.is_file() and p != root / "earthforge.json":
            yield p


def artifacts(root):
    return {
        str(p.relative_to(root)): {
            "size": p.stat().st_size,
            "sha256": validate.sha256(p),
        }
        for p in files(root)
    }


def style_files(root, name, archive):
    """Resolve local style inputs relative to the pack or specification directory."""
    def local(value):
        if not isinstance(value, str) or any(c in value for c in (":", "\\", "\0")):
            raise ValueError("Expected a local style path")
        path = Path(value)
        if path.is_absolute() or ".." in path.parts or path.as_posix() != value:
            raise ValueError("Expected a normalized style path")
        source = (root / path).resolve(strict=True)
        if not source.is_relative_to(root.resolve()) or not source.is_file():
            raise ValueError("Style asset outside dataset")
        return source

    files = {name: local(name)}
    style = read(files[name])
    sources = style.get("sources")
    if (
        style.get("version") != 8
        or not isinstance(sources, dict)
        or not isinstance(style.get("layers"), list)
        or {"sprite", "imports", "glyphs"}.intersection(style)
    ):
        raise ValueError("Unsupported offline style")
    for key, source in sources.items():
        if not key or not isinstance(source, dict) or len(source) != 2:
            raise ValueError("Invalid style source")
        if source.get("type") == "vector" and source.get("url") == archive:
            continue
        data = source.get("data")
        if source.get("type") != "geojson" or not isinstance(data, str) or not data.endswith(".geojson"):
            raise ValueError("Unsupported offline source")
        files[data] = local(data)
        validate.validate_reference_maps(files[data].parent, [files[data].name])
    for layer in style["layers"]:
        if layer.get("type") != "background" and layer.get("source") not in sources:
            raise ValueError("Unknown layer source")
    return files


def inventory(root, check=False):
    root = root.resolve(strict=True)
    found = {}

    def record(p, kind):
        if not p.exists():
            raise ValueError("Missing asset")
        if not p.resolve().is_relative_to(root):
            raise ValueError(f"Asset outside dataset: {p}")
        found[str(p.relative_to(root))] = kind

    manifest = root / "earthforge.json"
    if manifest.is_file():
        record(manifest, "earthforge")
        m = read(manifest)
        if m["schema"] != 1 or identity(m["inputs"]) != m["id"]:
            raise ValueError("Invalid dataset identity")
        if not isinstance(m["artifacts"], dict) or not m["artifacts"]:
            raise ValueError("Missing dataset artifacts")
        m_output = formats.canonical(m["inputs"]["output"]["format"])
        if m["inputs"]["algorithm"] != 1:
            raise ValueError("Unsupported algorithm revision")
        config = m["inputs"]["config"]
        for key in (
            "dataset",
            "type",
            "provider",
            "revision",
            "license",
            "attribution",
        ):
            if not isinstance(config[key], str) or not config[key].strip():
                raise ValueError(f"Missing {key}")
        if check and config["type"] == "vector" and "style" in config:
            archives = [p for p in m["artifacts"] if p.endswith(".mbtiles")]
            if len(archives) != 1:
                raise ValueError("Expected one vector archive")
            style_files(root, config["style"], archives[0])
        if check and artifacts(root) != m["artifacts"]:
            raise ValueError("Dataset contents differ from manifest")
    national = root / "active/catalog.json"
    if national.is_file():
        from .local_us_terrain import NationalTerrainIndex

        record(national, "terrain-index")
        document = read(national)
        index = NationalTerrainIndex(root, document)
        record(national, document["kind"])
        if check:
            for key in index.rows:
                index.chunk(key)
    for descriptor in sorted(root.glob("*.zip.json")):
        from .archive import read_local_archive, validate_descriptor

        record(descriptor, "descriptor")
        if descriptor.stat().st_size > 65536:
            raise ValueError("Oversized descriptor")
        coverage = read(descriptor)["coverage"]
        meta = validate_descriptor(descriptor.read_bytes(), coverage)
        archive = descriptor.with_suffix("")
        if archive.name != meta["archive"]:
            raise ValueError("Mismatched archive name")
        record(archive, "archive")
        if check:
            read_local_archive(archive, coverage)
    legacy = root / "build-manifest.json"
    if legacy.is_file():
        record(legacy, "orc")
        m = read(legacy)
        if (
            m.get("schema") != 2
            or not m.get("regions")
            or not isinstance(m.get("validation"), dict)
        ):
            raise ValueError("Expected an ORC schema-2 dataset")
    maps = root / "maps"
    for kind, pattern in (
        ("source", "source/*.osm.pbf"),
        ("vector", "vector/*.mbtiles"),
        ("search", "search/*.sqlite"),
        ("boundaries", "boundaries/*.geojson"),
        ("style", "styles/*.json"),
        ("glyphs", "glyphs/*"),
        ("descriptor", "3d/*.json"),
    ):
        for p in sorted(maps.glob(pattern)):
            record(p, kind)
            if check:
                if kind == "vector":
                    validate.validate_mbtiles(p, ())
                if kind == "search":
                    validate.validate_search_index(p)
                if kind == "boundaries":
                    validate.validate_reference_maps(p.parent, [p.name])
                if kind == "source" and not p.stat().st_size:
                    raise ValueError("Empty source")
    for p in [
        root / "manifest.json",
        *sorted(maps.glob("3d/packs/*/manifest.json")),
        *sorted(root.glob("map-packs/*/manifest.json")),
    ]:
        if not p.is_file():
            continue
        record(p, "unknown")
        m = read(p)
        if m.get("kind") == "imagery-pyramid":
            kind, loader = "imagery-pyramid", LocalImageryPyramidPack.load
        elif "image" in m:
            kind, loader = "imagery", LocalImageryPack.load
        elif m.get("layers") == ["terrain"] or (p.parent / "terrain.json").exists():
            kind, loader = "terrain", load_terrain
        elif "tiles" in m:
            kind, loader = "buildings", map_3d.validate_pack
        else:
            if check:
                raise ValueError(f"Unsupported pack: {p}")
            continue
        record(p, kind)
        if check:
            loader(p.parent)
    if manifest.is_file():
        category = config["type"]
        kinds = {
            "roads": "vector",
            "imagery": "imagery-pyramid"
            if m_output == formats.PYRAMID
            else "imagery",
        }
        if kinds.get(category, category) not in found.values():
            raise ValueError("Dataset type does not match artifacts")
    if not found or set(found.values()) <= {"earthforge", "orc"}:
        raise ValueError("No geographic assets discovered")
    return found

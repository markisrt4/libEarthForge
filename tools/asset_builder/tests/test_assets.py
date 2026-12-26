import json
import os
import shutil
import subprocess
from pathlib import Path

import pytest

from tools.asset_builder.builder import catalog, generate, raster
from tools.asset_builder.builder.local_imagery_pyramid import LocalImageryPyramidPack
from tools.asset_builder.builder.local_terrain_pack import load_terrain

CLI = Path(__file__).resolve().parents[1] / "earthforge-assets"


def cli(*args):
    return json.loads(subprocess.check_output([CLI, *args]))


def spec(tmp_path, kind, **overrides):
    path = tmp_path / "spec.json"
    settings = {
        "dataset": "sample",
        "type": kind,
        "provider": "synthetic",
        "revision": "1",
        "license": "CC0",
        "attribution": "Test",
        "bounds_deg": [0, 0, 1, 1],
        "sources": ["source.tif"],
    }
    catalog.write(path, settings | overrides)
    return path


@pytest.fixture
def raster_source(tmp_path):
    if not shutil.which("gdal_create"):
        pytest.skip("GDAL not installed")

    def create(bands):
        subprocess.run(
            [
                "gdal_create",
                "-of",
                "GTiff",
                "-outsize",
                "256",
                "256",
                "-bands",
                str(bands),
                "-burn",
                "25",
                "-a_srs",
                "EPSG:4326",
                "-a_ullr",
                "-1",
                "2",
                "2",
                "-1",
                tmp_path / "source.tif",
            ],
            check=True,
        )

    return create


def test_resume(tmp_path, monkeypatch, raster_source):
    raster_source(1)
    path = spec(
        tmp_path,
        "terrain",
        units="m",
        vertical_datum="orthometric",
        levels=[[1, 5, 0], [2, 9, 8]],
    )
    out = tmp_path / "output"
    key = cli("generate", path, out, "--dry-run")["id"]
    assert not out.exists()
    grid = raster.grid

    def interrupted(tile, *args):
        if tile.name.startswith("l1"):
            raise KeyboardInterrupt
        grid(tile, *args)

    with monkeypatch.context() as m:
        m.setattr(raster, "grid", interrupted)
        with pytest.raises(KeyboardInterrupt):
            generate.generate(path, out)
    first = next(tmp_path.rglob("terrain.json"))
    stamp = first.stat().st_mtime_ns
    cli("generate", path, out)
    pack = out / "maps/3d/packs/sample"
    assert (pack / "l0-r0-c0/terrain.json").stat().st_mtime_ns == stamp
    layers = load_terrain(pack).tiles
    from tools.asset_builder.builder.terrain_mesh_sampler import TerrainMeshSampler

    sampler = TerrainMeshSampler.from_pack(pack)
    assert sampler.vertical_datum == "orthometric" and sampler.value(
        0.005, 0.005
    ) == pytest.approx(25)
    assert len(layers) == 5 and layers[1].minimum_zoom == 8
    assert all(
        t.vertical_datum == "orthometric" and set(t.heights_m) == {25} for t in layers
    )
    assert catalog.read(out / "earthforge.json")["id"] == key
    assert cli("generate", path, out) == cli("validate", out)
    (pack / "l0-r0-c0/terrain.json").write_text("{}")
    with pytest.raises(ValueError):
        catalog.inventory(out, True)


def test_imagery(tmp_path, raster_source):
    raster_source(3)
    path = spec(tmp_path, "imagery", minimum_zoom=8, maximum_zoom=10)
    out = tmp_path / "image"
    cli("generate", path, out)
    manifest = out / "earthforge.json"
    data = catalog.read(manifest)
    output = data["inputs"]["output"]
    assert output["format"] == "earthforge-imagery-pyramid-1"
    output["format"] = "orc-imagery-pyramid-1"
    catalog.write(manifest, data)
    with pytest.raises(ValueError, match="identity"):
        catalog.inventory(out, True)
    data["id"] = catalog.identity(data["inputs"])
    catalog.write(manifest, data)
    original = manifest.read_bytes()
    generate.generate(path, out)
    assert manifest.read_bytes() == original
    pyramid = LocalImageryPyramidPack.load(out / "maps/3d/packs/sample")
    assert pyramid.tile(10, 512, 511)
    assert pyramid.tile(7, 64, 63) is None
    scene = cli("scene", out, tmp_path / "scene")
    assert "imagery.mbtiles" in Path(scene["scene"]).read_text()
    cli("validate", out)


def test_registration(tmp_path):
    root = tmp_path / "installed dataset"
    file = root / "maps/boundaries/test.geojson"
    file.parent.mkdir(parents=True)
    catalog.write(
        file,
        {
            "type": "FeatureCollection",
            "features": [{"type": "Feature", "geometry": None}],
        },
    )
    catalog.write(
        root / "build-manifest.json", {"schema": 2, "regions": [{}], "validation": {}}
    )
    before = catalog.artifacts(root)
    registry = tmp_path / "registry"
    result = cli("import", root, "--catalog", registry)
    assert cli("status", "--catalog", registry) == {str(root): result}
    assert cli("validate", root) == result
    assert catalog.artifacts(root) == before


def test_provider_restriction(tmp_path):
    path = spec(tmp_path, "terrain", sources=[], provider="usgs-3dep")
    with pytest.raises(ValueError, match="contiguous"):
        generate.plan(path)


def test_identity(tmp_path):
    base = {"algorithm": 1, "inputs": [1, 2]}
    assert catalog.identity(base) == catalog.identity(
        dict(reversed(list(base.items())))
    )
    assert catalog.identity(base) != catalog.identity(base | {"algorithm": 2})


def test_archive(tmp_path):
    boundary = tmp_path / "sample.geojson"
    catalog.write(
        boundary,
        {
            "type": "FeatureCollection",
            "features": [{"type": "Feature", "geometry": None}],
        },
    )
    path = spec(tmp_path, "boundaries", sources=[boundary.name])
    root = tmp_path / "original"
    cli("generate", path, root)
    archive = tmp_path / "dataset.zip"
    descriptor = cli("export", root, archive)
    copy = tmp_path / "new"
    assert cli("install", archive, copy, "--coverage", "sample") == descriptor
    assert catalog.artifacts(root) == catalog.artifacts(copy)


@pytest.mark.skipif(not shutil.which("osmium"), reason="Osmium unavailable")
def test_osm_pipeline(tmp_path):
    osm = tmp_path / "sample.osm"
    osm.write_text("""<osm version="0.6">
<node id="1" version="1" lat="0.5" lon="0.5"><tag k="amenity" v="cafe"/><tag k="name" v="Fixture"/></node>
<node id="2" version="1" lat="0.5" lon="0.5002"/>
<node id="3" version="1" lat="0.5002" lon="0.5002"/>
<way id="4" version="1"><nd ref="1"/><nd ref="2"/><nd ref="3"/><nd ref="1"/>
<tag k="building" v="yes"/><tag k="height" v="20"/></way></osm>""")
    pbf = tmp_path / "fixture.osm.pbf"
    subprocess.run(["osmium", "cat", osm, "-o", pbf], check=True)
    for kind in ("search", "buildings"):
        path = spec(tmp_path, kind, sources=[pbf.name])
        output = tmp_path / kind
        assert kind in cli("generate", path, output).values()
        assert cli("validate", output)


def test_naip_overview(tmp_path, monkeypatch):
    Image = pytest.importorskip("PIL.Image")
    from tools.asset_builder.builder import regional_imagery
    from tools.asset_builder.builder.validate import sha256

    requested = []

    def fetch(tile, *, bounds, image_size, **kwargs):
        if tile.exists():
            return
        tile.mkdir()
        requested.append(tile)
        image = tile / "imagery.jpg"
        Image.new("RGB", image_size, (40, 100, 90)).save(image)
        catalog.write(
            tile / "manifest.json",
            {
                "schema": 1,
                "image": image.name,
                "bounds_deg": bounds,
                "width": image_size[0],
                "height": image_size[1],
                "source_records": [],
                "title": "Fixture",
                "attribution": "Fixture",
                "sha256": sha256(image),
            },
        )

    monkeypatch.setattr(regional_imagery, "download_image", fetch)
    path = spec(
        tmp_path,
        "imagery",
        provider="usgs-naip-export",
        sources=[],
        image_size=[64, 64],
    )
    for destination in ("one", "two"):
        generate.generate(path, tmp_path / destination)
        assert len(requested) == 16
    assert (
        catalog.read(tmp_path / "two/maps/3d/packs/sample/manifest.json")[
            "usable_pixel_fraction"
        ]
        == 1
    )


def test_oversize_jobs_rejected_during_planning(tmp_path):
    for kind, kwargs in (
        ("terrain", {"spacing_m": 1}),
        ("imagery", {"minimum_zoom": 1, "maximum_zoom": 18}),
    ):
        (tmp_path / "source.tif").write_bytes(b"fixture")
        with pytest.raises(ValueError):
            generate.plan(spec(tmp_path, kind, **kwargs))


def test_reject_cycle():
    from tools.asset_builder.builder.geofabrik import parse_index

    with pytest.raises(ValueError, match="Cyclic"):
        parse_index(
            {
                "features": [
                    {
                        "properties": {
                            "id": "a",
                            "name": "a",
                            "parent": "a",
                            "urls": {"pbf": "https://example.org"},
                        }
                    }
                ]
            }
        )


def test_coarse_catalog(tmp_path, raster_source):
    from tools.asset_builder.builder.local_us_terrain import NationalTerrainIndex

    raster_source(1)
    path = spec(
        tmp_path,
        "terrain",
        units="m",
        vertical_datum="orthometric",
        levels=[[1, 5, 0]],
        partitions=2,
    )
    root = tmp_path / "coarse"
    assert "terrain-index" in cli("generate", path, root).values()
    index = NationalTerrainIndex(root, catalog.read(root / "active/catalog.json"))
    assert len(index.rows) == 4 and not index.cache
    assert len(index.page(0, 1, 0, 25)["tiles"]) == 4
    assert index.state("r0-c0--0").vertical_datum == "orthometric"


def test_polygon(tmp_path, raster_source):
    raster_source(3)
    catalog.write(
        tmp_path / "region.json",
        {"type": "Polygon", "coordinates": [[[0, 0], [1, 0], [1, 1], [0, 0]]]},
    )
    path = spec(
        tmp_path, "imagery", polygon="region.json", minimum_zoom=9, maximum_zoom=10
    )
    result = cli("generate", path, tmp_path / "image")
    assert "imagery-pyramid" in result.values()


def test_update_reuses_prior_version(tmp_path):
    boundary = tmp_path / "test.geojson"
    catalog.write(
        boundary,
        {
            "type": "FeatureCollection",
            "features": [{"type": "Feature", "geometry": None}],
        },
    )
    path = spec(tmp_path, "boundaries", sources=[boundary.name])
    root = tmp_path / "first"
    fresh = tmp_path / "second"
    cli("generate", path, root)
    assert cli("update", root, path, fresh)["reused"] == str(root)
    assert not fresh.exists()
    catalog.write(path, catalog.read(path) | {"revision": "2"})
    cli("update", root, path, fresh)
    assert (
        catalog.read(root / "earthforge.json")["id"]
        != catalog.read(fresh / "earthforge.json")["id"]
    )


def test_safe_unpack(tmp_path):
    import zipfile

    from tools.asset_builder.builder import archive

    package = tmp_path / "bad.zip"
    with zipfile.ZipFile(package, "w") as z:
        z.writestr("../escaped", "data")
    with pytest.raises(ValueError, match="Unsafe"):
        archive.unpack(package, tmp_path / "new", None)
    assert not (tmp_path / "new").exists() and not (tmp_path / "escaped").exists()


def test_tui_accept_and_cancel(tmp_path, monkeypatch):
    from types import SimpleNamespace
    from unittest.mock import Mock

    from tools.asset_builder.builder import cli, tui

    screen = Mock()
    screen.getmaxyx.return_value = (25, 80)
    for method in ("echo", "noecho", "curs_set"):
        monkeypatch.setattr(tui.curses, method, Mock())
    monkeypatch.setattr(tui.curses, "wrapper", lambda fn: fn(screen))
    screen.get_wch.side_effect = ["/", "c", " ", "\n", "q"]
    screen.getstr.return_value = b"no-match"
    options = SimpleNamespace(
        action="tui",
        index=CLI.parent / "tests/fixtures/geofabrik-index.json",
        selection=tmp_path / "selection.json",
    )
    assert cli.execute(options) == ["europe"]
    saved = options.selection.read_bytes()
    assert cli.execute(options) is None and options.selection.read_bytes() == saved
    assert cli.execute(
        SimpleNamespace(
            action="download",
            index=options.index,
            regions=[],
            selection=options.selection,
            dry_run=True,
        )
    ) == ["https://example/europe.osm.pbf"]


def test_pbf_refresh_preserves_prior_version(tmp_path, monkeypatch):
    from io import BytesIO

    from tools.asset_builder.builder import build, geofabrik

    cached = tmp_path / "pbf/test.osm.pbf"
    cached.parent.mkdir()
    cached.write_bytes(b"known")
    region = geofabrik.Region(
        "test", "Test", None, "https://download.geofabrik.de/test.osm.pbf"
    )
    monkeypatch.setattr(build, "urlopen", lambda *args, **kw: BytesIO(b"0" * 32))
    monkeypatch.setattr(
        build, "_download", lambda url, path: path.write_bytes(b"invalid")
    )
    with pytest.raises(build.BuildError, match="mismatch"):
        build._download_and_verify(region, cache_root=tmp_path)
    assert cached.read_bytes() == b"known"


def test_mbtiles_sample_and_invalid_coordinates(tmp_path, monkeypatch):
    import sqlite3

    from tools.asset_builder.builder import validate

    db = tmp_path / "tiles.mbtiles"
    with sqlite3.connect(db) as connection:
        connection.executescript(
            "CREATE TABLE metadata(name,value);CREATE TABLE tiles(zoom_level,tile_column,tile_row,tile_data);INSERT INTO tiles VALUES(0,0,0,X''),(1,0,1,X'');"
        )
        monkeypatch.setenv("EARTHFORGE_VECTOR_TILE_SCAN_LIMIT", "1")
        assert validate.validate_mbtiles(db, ())["vector_tiles"]["checked"] == 1
        monkeypatch.setenv("EARTHFORGE_VECTOR_TILE_FULL_SCAN", "1")
        assert validate.validate_mbtiles(db, ())["vector_tiles"]["checked"] == 2
        connection.execute("UPDATE tiles SET zoom_level=99")
    with pytest.raises(validate.ValidationError, match="coordinates"):
        validate.validate_mbtiles(db, ())


def test_descriptor_directory(tmp_path):
    import zipfile

    from tools.asset_builder.builder.validate import sha256

    package = tmp_path / "legacy.zip"
    with zipfile.ZipFile(package, "w") as archive:
        archive.writestr("manifest.json", "{}")
    catalog.write(
        tmp_path / "legacy.zip.json",
        {
            "schema": 1,
            "archive": package.name,
            "coverage": "legacy",
            "bytes": package.stat().st_size,
            "sha256": sha256(package),
        },
    )
    assert cli("validate", tmp_path)["legacy.zip"] == "archive"
    package.write_bytes(b"bad")
    with pytest.raises(ValueError):
        catalog.inventory(tmp_path, True)


@pytest.mark.parametrize(
    ("kind", "relative"),
    [
        ("vector", "maps/vector/vector.mbtiles"),
        ("search", "maps/search/search.sqlite"),
        ("roads", "maps/vector/major-roads.mbtiles"),
    ],
)
def test_standalone_artifact_layout(tmp_path, monkeypatch, kind, relative):
    source = tmp_path / "source.tif"
    source.write_bytes(b"synthetic")
    inputs, sources = generate.plan(spec(tmp_path, kind))
    assert inputs["output"]["artifact_layout"] == 2
    root = tmp_path / "output"
    root.mkdir()
    monkeypatch.setattr(
        generate.build, "_merge_for_build", lambda *args: (source, None)
    )
    monkeypatch.setattr(
        generate.build,
        "_build_vector_tiles",
        lambda pbf, output, *args: output.write_bytes(b"vector"),
    )
    monkeypatch.setattr(generate.validate, "validate_mbtiles", lambda *args: None)
    monkeypatch.setattr(
        generate.poi_index,
        "build_search_index",
        lambda pbf, output: output.write_bytes(b"search"),
    )
    monkeypatch.setattr(
        generate.build,
        "_build_national_freeways",
        lambda root, *args: (root / "maps/vector/us-freeways.mbtiles").write_bytes(
            b"roads"
        ),
    )
    generate.process(root, inputs["config"], sources, 1)
    assert set(catalog.artifacts(root)) == {relative}


# Adapted from ORC tools/map_builder/tests/test_style.py, see docs/OpenRoadCode-LICENSE.
def test_generated_style(tmp_path, monkeypatch):
    import sqlite3

    def tiles(pbf, output, *args):
        with sqlite3.connect(output) as db:
            db.executescript(
                "CREATE TABLE metadata(name,value);"
                "CREATE TABLE tiles(zoom_level,tile_column,tile_row,tile_data);"
                "INSERT INTO tiles VALUES(0,0,0,X'');"
            )
            layers = [{"id": name} for name in ("transportation", "transportation_name")]
            db.execute("INSERT INTO metadata VALUES('json',?)", (json.dumps({"vector_layers": layers}),))

    source = tmp_path / "source.tif"
    source.write_bytes(b"synthetic")
    monkeypatch.setattr(generate.build, "_merge_for_build", lambda *args: (source, None))
    monkeypatch.setattr(generate.build, "_build_vector_tiles", tiles)
    style = "maps/styles/local.json"
    edge = "maps/boundaries/edge.geojson"
    for name in (style, edge):
        (tmp_path / name).parent.mkdir(parents=True)
    feature = {"type": "Feature", "properties": {}, "geometry": {
        "type": "LineString", "coordinates": [[0, 0], [1, 1]]
    }}
    catalog.write(tmp_path / edge, {"type": "FeatureCollection", "features": [feature]})
    document = {
        "version": 8,
        "sources": {
            "base": {"type": "vector", "url": "maps/vector/vector.mbtiles"},
            "edge": {"type": "geojson", "data": edge},
        },
        "layers": [
            {"id": "blocks", "source": "base", "source-layer": "building",
             "type": "fill-extrusion", "paint": {
                 "fill-extrusion-height": ["get", "render_height"],
                 "fill-extrusion-base": ["get", "render_min_height"],
             }},
            {"id": "border", "source": "edge", "type": "line"},
        ],
    }
    catalog.write(tmp_path / style, document)
    path = spec(tmp_path, "vector", style=style)
    output = tmp_path / "pack"
    generate.generate(path, output)
    assert catalog.read(output / style) == document
    assert cli("validate", output)[edge] == "boundaries"
    if reader := os.getenv("EARTHFORGE_MAP_PACK_TEST"):
        subprocess.run([reader, output], check=True)
    document["layers"].reverse()
    catalog.write(tmp_path / style, document)
    with pytest.raises(ValueError, match="new output"):
        generate.generate(path, output)
    document["sources"]["base"]["url"] = "https://example.org"
    catalog.write(tmp_path / style, document)
    with pytest.raises(ValueError, match="offline source"):
        generate.plan(path)

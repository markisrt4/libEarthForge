"""Offline browser routes with shared manifest and geometry fixtures."""

import hashlib
import json
import math
import sqlite3
from contextlib import closing

import pytest

from .serve import EMPTY, SQUARE, Assets, catalog, resolve_file


def test_allowlist_and_symlink_escape(tmp_path):
    root = tmp_path / "pack"
    root.mkdir()
    (root / "link").symlink_to(SQUARE)
    with pytest.raises(ValueError):
        Assets().mount(root)
    for path in ["link", "../secret", "/etc/passwd", "a\\b", "%2e%2e/test", "C:/file"]:
        with pytest.raises(ValueError):
            resolve_file(root, path)
    for url in ["/../secret", "/%2e%2e/secret", "/data/%5csecret", "/data/roads/9/-1/2"]:
        with pytest.raises(KeyError):
            Assets().get(url)


def test_versioned_boundaries(tmp_path):
    folder = tmp_path / "maps/boundaries"
    folder.mkdir(parents=True)
    (folder / SQUARE.name).write_bytes(SQUARE.read_bytes())
    config = dict(
        dataset="square",
        type="boundaries",
        attribution="Synthetic",
        license="MIT",
        revision="1",
        provider="EarthForge",
    )
    inputs = dict(algorithm=1, config=config, sources=[], output={"format": "geojson"})
    catalog.write(
        tmp_path / "earthforge.json",
        dict(
            schema=1,
            inputs=inputs,
            id=catalog.identity(inputs),
            artifacts=catalog.artifacts(tmp_path),
        ),
    )
    assets = Assets()
    assets.mount(tmp_path)
    _, payload = assets.get("/scene.json")
    assert str(tmp_path).encode() not in payload
    (layer,) = json.loads(payload)["boundaries"]
    assert layer["attribution"] == "Synthetic"
    assert assets.get(layer["url"])[1] == SQUARE.read_bytes()
    with pytest.raises(KeyError):
        assets.get("/earthforge.json")


def test_pyramid_xyz_and_missing_tile(tmp_path):
    db = tmp_path / "images.mbtiles"
    with closing(sqlite3.connect(db)) as connection:
        connection.executescript("""
            CREATE TABLE metadata(name,value);
            INSERT INTO metadata VALUES ('minzoom','1'),('maxzoom','1'),('format','png');
            CREATE TABLE tiles(zoom_level,tile_column,tile_row,tile_data);
            INSERT INTO tiles VALUES(1,0,1,X'010203');
        """)
    catalog.write(
        tmp_path / "manifest.json",
        dict(
            schema=1,
            kind="imagery-pyramid",
            title="Synthetic",
            attribution="Fixture",
            bounds_deg=[-90, 0, 0, 45],
            database=db.name,
            sha256=hashlib.sha256(db.read_bytes()).hexdigest(),
        ),
    )
    assets = Assets()
    assets.mount(tmp_path)
    (layer,) = assets.scene["imagery_pyramids"]
    assert layer["west_rad"] == -math.pi / 2
    url = layer["url"]
    assert assets.get(url.format(z=1, x=0, y=0)) == ("image/png", bytes([1, 2, 3]))
    assert assets.get(url.format(z=1, x=0, y=1))[1] == EMPTY
    with pytest.raises(ValueError):
        assets.get(url.format(z=1, x=2, y=1))


def test_building_routes_use_shared_tile_documents(tmp_path):
    tile = tmp_path / "block"
    tile.mkdir()
    geometry = tile / "buildings.json"
    catalog.write(geometry, {"attribution": "Fixture", "buildings": []})
    bounds = [0, 0, 1, 1]
    catalog.write(
        tmp_path / "manifest.json",
        {
            "schema": 3,
            "title": "Block",
            "attribution": "Fixture",
            "bounds_deg": bounds,
            "tiles": [
                {
                    "id": "block",
                    "bounds_deg": bounds,
                    "buildings_count": 0,
                    "sha256": {"buildings.json": hashlib.sha256(geometry.read_bytes()).hexdigest()},
                }
            ],
        },
    )
    assets = Assets()
    assets.mount(tmp_path)
    (item,) = assets.scene["map_tiles"]["tiles"]
    assert item["imagery_url"] is None
    assert assets.get(item["buildings_url"]) == ("application/json", geometry.read_bytes())
    geometry.unlink()
    geometry.symlink_to(SQUARE)
    with pytest.raises(ValueError):
        assets.get(item["buildings_url"])


def test_paged_terrain_uses_checked_chunk_keys(tmp_path):
    grid = tmp_path / "grid"
    grid.mkdir()
    payload = grid / "terrain.json"
    catalog.write(
        payload,
        dict(
            width=2,
            height=2,
            reference_height_m=100,
            vertical_datum="fixture",
            heights_m=[100, 101, 102, 103],
        ),
    )
    digest = hashlib.sha256(payload.read_bytes()).hexdigest()
    bounds = [0, 0, 1, 1]
    catalog.write(
        grid / "manifest.json",
        dict(schema=1, title="Grid", attribution="Fixture", bounds_deg=bounds, sha256=digest),
    )
    (tmp_path / "active").mkdir()
    catalog.write(
        tmp_path / "active/catalog.json",
        dict(
            kind="terrain-index",
            title="Grid",
            attribution="Fixture",
            tiles=[
                dict(
                    id="square--1",
                    path="grid",
                    width=2,
                    height=2,
                    datum="fixture",
                    minimum_zoom=0,
                    bounds_deg=bounds,
                    sha256=digest,
                )
            ],
        ),
    )
    assets = Assets()
    assets.mount(tmp_path)
    url = assets.scene["terrain"]["page_url"].format(z=0, x=1, y=0)
    (item,) = json.loads(assets.get(url)[1])["tiles"]
    assert assets.get(item["url"])[1] == payload.read_bytes()
    with pytest.raises(ValueError):
        assets.get("/data/terrain-chunk/terrain-unknown")

"""Imagery checksum, coverage, attribution, and mounting remain separate from UI."""

import json
import math
import os
from pathlib import Path

import pytest

from tools.asset_builder.builder.inspect_mvt import tile_bounds
from tools.asset_builder.builder.local_imagery_pack import LocalImageryPack
from tools.asset_builder.builder.local_imagery_state import LocalImageryState


def test_xyz_imagery_coverage(imagery_pack, location):
    lon, lat, level, x, y = location
    bounds = tile_bounds(level, x, y)
    manifest = imagery_pack / "manifest.json"
    document = json.loads(manifest.read_text())
    document["bounds_deg"] = bounds
    manifest.write_text(json.dumps(document))
    state = LocalImageryPack.load(imagery_pack).state
    if lon == math.pi:
        lon = -math.pi
    assert state.west_rad <= lon < state.east_rad
    assert state.south_rad < lat <= state.north_rad


def test_pack_normalizes_coverage_and_keeps_paths_out_of_state(imagery_pack):
    loaded = LocalImageryPack.load(imagery_pack)
    assert loaded.state.west_rad == math.radians(0.125)
    assert "image" not in loaded.state.document()
    assert loaded.state.attribution == "USGS fixture"


def test_modified_image_is_rejected_before_browser_launch(imagery_pack):
    (imagery_pack / "imagery.jpg").write_bytes(b"changed")
    with pytest.raises(ValueError, match="checksum"):
        LocalImageryPack.load(imagery_pack)


def test_pack_cannot_mount_an_external_file(imagery_pack):
    document = json.loads((imagery_pack / "manifest.json").read_text())
    external = imagery_pack.parent / "outside.jpg"
    external.write_bytes(b"outside")
    document["image"] = "../outside.jpg"
    (imagery_pack / "manifest.json").write_text(json.dumps(document))
    with pytest.raises(ValueError, match="inside"):
        LocalImageryPack.load(imagery_pack)


def test_coverage_and_attribution_are_required():
    with pytest.raises(ValueError):
        LocalImageryState("title", "", -0.1, 0.1, 0.1, 0.2)
    with pytest.raises(ValueError):
        LocalImageryState("title", "credit", 0.1, 0.1, -0.1, 0.2)


def test_optional_local_imagery():
    directory = os.environ.get("EARTHFORGE_TEST_IMAGERY")
    if not directory:
        pytest.skip("Set EARTHFORGE_TEST_IMAGERY to a local imagery pack")
    loaded = LocalImageryPack.load(Path(directory))
    assert loaded.image.stat().st_size > 0
    assert loaded.state.attribution.strip()

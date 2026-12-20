"""Imagery checksum, coverage, attribution, and mounting remain separate from UI."""

import hashlib
import json
import math

import pytest

from tools.asset_builder.builder.local_imagery_pack import LocalImageryPack
from tools.asset_builder.builder.local_imagery_state import LocalImageryState


@pytest.fixture
def pack(tmp_path):
    root = tmp_path / "pack"
    root.mkdir()
    image = b"\xff\xd8fixture"
    (root / "imagery.jpg").write_bytes(image)
    manifest = {
        "schema": 1,
        "image": "imagery.jpg",
        "sha256": hashlib.sha256(image).hexdigest(),
        "title": "Synthetic fixture",
        "attribution": "USGS fixture",
        "bounds_deg": [0.125, 0.25, 0.5, 0.75],
    }
    (root / "manifest.json").write_text(json.dumps(manifest))
    return root


def test_pack_normalizes_coverage_and_keeps_paths_out_of_state(pack):
    loaded = LocalImageryPack.load(pack)
    assert loaded.state.west_rad == math.radians(0.125)
    assert "image" not in loaded.state.document()
    assert loaded.state.attribution == "USGS fixture"


def test_modified_image_is_rejected_before_browser_launch(pack):
    (pack / "imagery.jpg").write_bytes(b"changed")
    with pytest.raises(ValueError, match="checksum"):
        LocalImageryPack.load(pack)


def test_pack_cannot_mount_an_external_file(pack):
    document = json.loads((pack / "manifest.json").read_text())
    external = pack.parent / "outside.jpg"
    external.write_bytes(b"outside")
    document["image"] = "../outside.jpg"
    (pack / "manifest.json").write_text(json.dumps(document))
    with pytest.raises(ValueError, match="inside"):
        LocalImageryPack.load(pack)


def test_coverage_and_attribution_are_required():
    with pytest.raises(ValueError):
        LocalImageryState("title", "", -0.1, 0.1, 0.1, 0.2)
    with pytest.raises(ValueError):
        LocalImageryState("title", "credit", 0.1, 0.1, -0.1, 0.2)

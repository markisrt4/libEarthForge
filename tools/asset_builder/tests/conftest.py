"""Offline asset fixtures shared across builder tests."""

import hashlib
import json
from pathlib import Path

import pytest


def locations():
    path = Path(__file__).resolve().parents[3] / "tests/fixtures/locations.txt"
    header, *rows = path.read_text(encoding="ascii").splitlines()
    assert header == "id longitude_rad latitude_rad level x y" and rows
    for row in rows:
        name, lon, lat, level, x, y = row.split()
        yield pytest.param((float(lon), float(lat), int(level), int(x), int(y)), id=name)


@pytest.fixture(params=list(locations()))
def location(request):
    return request.param


@pytest.fixture
def imagery_pack(tmp_path):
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

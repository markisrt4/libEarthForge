import io
import json
from unittest.mock import Mock

import pytest

from tools.asset_builder.builder import map_3d
from tools.asset_builder.builder.building_geometry import normalize


def feature():
    return {
        "id": "w1",
        "properties": {"building": "yes", "height": "30"},
        "geometry": {
            "type": "Polygon",
            "coordinates": [
                [[-83.05, 42.33], [-83.049, 42.33], [-83.049, 42.331], [-83.05, 42.33]]
            ],
        },
    }


@pytest.fixture
def built(tmp_path, monkeypatch):
    root = tmp_path / "dataset"
    source = root / "maps/source/sample.osm.pbf"
    source.parent.mkdir(parents=True)
    source.write_bytes(b"OSM source fixture")
    run = Mock()
    run.return_value.stdout = ""
    run.real_run = map_3d.subprocess.run
    run.real_popen = map_3d.subprocess.Popen
    process = Mock(stdout=io.StringIO("\x1e" + json.dumps(feature()) + "\n"))
    process.wait.return_value = 0
    monkeypatch.setattr(map_3d.subprocess, "run", run)
    monkeypatch.setattr(map_3d.subprocess, "Popen", Mock(return_value=process))
    path = map_3d.build_pack(root, "sample", {"sample": ("Sample", (-84, 42, -83, 43))})
    return root, path, run


def test_height_estimates_and_holes_are_explicit():
    f = feature()
    f["properties"] = {"building": "yes", "building:levels": "5"}
    b = normalize(f, (-84, 42, -83, 43))
    assert (b["height_m"], b["height_source"]) == (15, "levels-estimate")
    f["geometry"]["coordinates"].append(f["geometry"]["coordinates"][0])
    assert normalize(f, (-84, 42, -83, 43)) is None


def test_osmium_single_part_multipolygon_matches_polygon():
    polygon = feature()
    expected = normalize(polygon, (-84, 42, -83, 43))
    multi = feature()
    multi["geometry"] = {
        "type": "MultiPolygon",
        "coordinates": [multi["geometry"]["coordinates"]],
    }
    assert normalize(multi, (-84, 42, -83, 43)) == expected
    multi["geometry"]["coordinates"].append(multi["geometry"]["coordinates"][0])
    assert normalize(multi, (-84, 42, -83, 43)) is None


def test_generated_pack(built):
    _, path, _ = built
    assert map_3d.validate_pack(path)

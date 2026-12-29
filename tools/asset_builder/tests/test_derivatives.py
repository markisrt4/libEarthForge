from copy import deepcopy

import pytest

from tools.asset_builder.builder import catalog, derivatives, formats, generate


def boundaries(tmp_path):
    catalog.write(
        tmp_path / "lines.geojson",
        {
            "type": "FeatureCollection",
            "features": [
                {
                    "type": "Feature",
                    "properties": {},
                    "geometry": {
                        "type": "LineString",
                        "coordinates": [[0, 0], [1, 1]],
                    },
                }
            ],
        },
    )
    path = tmp_path / "spec.json"
    catalog.write(
        path,
        {
            "dataset": "lines",
            "type": "boundaries",
            "sources": ["lines.geojson"],
            "provider": "fixture",
            "revision": "1",
            "license": "CC0",
            "attribution": "Test",
        },
    )
    return path, generate.plan(path)[0]


def test_shared_plan_is_deterministic_and_read_only(tmp_path):
    _, inputs = boundaries(tmp_path)
    other = deepcopy(inputs)
    other["config"]["revision"] = "2"
    backends = ["osgearth", "cesium", "maplibre", "openscenegraph"]
    plan = derivatives.plan([inputs, other, inputs], backends + ["maplibre"])
    assert plan == derivatives.plan([other, inputs], reversed(backends))
    assert len(plan["required"]) == len(plan["unsupported"]) == 2
    for row in plan["required"]:
        assert row["backends"] == ["cesium", "maplibre", "osgearth"]
        assert row["status"] == "missing" and row["installed"] is None
    assert {row["backend"] for row in plan["unsupported"]} == {"openscenegraph"}
    assert not list(tmp_path.rglob("earthforge.json"))


def test_reuse_requires_matching_verified_artifacts(tmp_path):
    path, inputs = boundaries(tmp_path)
    roots = [tmp_path / "b", tmp_path / "a"]
    for root in roots:
        generate.generate(path, root)
    before = (roots[1] / "earthforge.json").read_bytes()
    plan = derivatives.plan([inputs], ["maplibre", "cesium"], installed=roots)
    assert plan == derivatives.plan([inputs], ["cesium", "maplibre"], installed=reversed(roots))
    (row,) = plan["required"]
    assert row["status"] == "reusable"
    assert row["installed"]["root"] == str(roots[1].resolve())
    assert row["installed"]["manifest_id"] == catalog.identity(inputs)
    assert (roots[1] / "earthforge.json").read_bytes() == before
    changed = inputs | {"tool_versions": {"builder": "2"}}
    result = derivatives.plan([changed], ["maplibre"], installed=roots)
    assert result["required"][0]["status"] == "missing"
    (roots[1] / "maps/boundaries/lines.geojson").write_text("{}")
    with pytest.raises(ValueError, match="contents differ"):
        derivatives.plan([inputs], ["maplibre"], installed=roots)


def test_unavailable_formats_and_datums_are_not_build_jobs(tmp_path):
    _, inputs = boundaries(tmp_path)
    inputs["config"]["type"] = "terrain"
    inputs["output"]["format"] = formats.OUTPUTS["terrain"]
    for datum in (None, "NAVD88"):
        inputs["config"]["vertical_datum"] = datum
        result = derivatives.plan([inputs], ["osgearth"])
        assert not result["required"]
        assert "ellipsoid" in result["unsupported"][0]["reason"]
    inputs["config"]["vertical_datum"] = "WGS84 ellipsoid"
    old = inputs | {"output": inputs["output"] | {"format": "orc-terrain-3"}}
    assert len(derivatives.plan([inputs, old], ["osgearth"])["required"]) == 1
    for name, status in [("terrain-rgb", "unverified"), ("bogus", "unsupported")]:
        inputs["output"]["format"] = name
        result = derivatives.plan([inputs], ["maplibre"])
        assert not result["required"]
        assert result["unsupported"][0]["support"] == status
    with pytest.raises(ValueError, match="backend"):
        derivatives.plan([inputs], [])


def test_legacy_overview_reused_only_after_manifest_validation(imagery_pack):
    path = imagery_pack.parent / "spec.json"
    catalog.write(
        path,
        {
            "dataset": "sample",
            "type": "imagery",
            "provider": "usgs-naip-export",
            "revision": "1",
            "license": "CC0",
            "attribution": "Test",
            "bounds_deg": [0.125, 0.25, 0.5, 0.75],
            "image_size": [64, 64],
        },
    )
    inputs, _ = generate.plan(path)
    old = deepcopy(inputs)
    old["output"]["format"] = "orc-imagery-1"
    manifest = imagery_pack / "earthforge.json"
    data = {
        "schema": 1,
        "inputs": old,
        "id": catalog.identity(old),
        "artifacts": catalog.artifacts(imagery_pack),
    }
    catalog.write(manifest, data)
    original = manifest.read_bytes()
    result = derivatives.plan(
        [inputs], ["osgearth"], installed=[imagery_pack], operation="export-scene"
    )
    assert result["required"][0]["installed"]["manifest_id"] == data["id"]
    assert original == manifest.read_bytes()
    data["id"] = catalog.identity(inputs)
    catalog.write(manifest, data)
    with pytest.raises(ValueError, match="Invalid dataset identity"):
        derivatives.plan([inputs], ["osgearth"], installed=[imagery_pack])


def test_staged_request_and_incompatible_crs():
    inputs = {
        "config": {
            "provider": "usgs-dem",
            "revision": "v1",
            "type": "terrain",
            "vertical_datum": "WGS84 ellipsoid",
        },
        "sources": [],
        "algorithm": 1,
        "output": {"format": formats.OUTPUTS["terrain"], "crs": "EPSG:4326"},
    }
    result = derivatives.plan([inputs], ["osgearth"])
    assert result["required"][0]["pending_receipts"]
    inputs["output"]["crs"] = "EPSG:3857"
    result = derivatives.plan([inputs], ["osgearth"])
    assert not result["required"]
    assert "EPSG:4326" in result["unsupported"][0]["reason"]

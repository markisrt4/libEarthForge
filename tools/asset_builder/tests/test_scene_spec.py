"""Offline scene contract and catalog regressions."""

from pathlib import Path

import pytest

from tools.asset_builder.builder import generate, scene_catalog, scene_spec

SPEC = Path(__file__).parent / "fixtures/boundaries.json"


def test_boundary_scene_without_imagery(tmp_path):
    pack = tmp_path / "installed"
    generate.generate(SPEC, pack)
    (row,) = scene_catalog.discover(pack)
    assert row["kind"] == "boundaries"
    assert row["format"] == "geojson"
    document = {
        "schema": 1,
        "surface": "globe",
        "camera": {"latitude": 0.5, "longitude": 0.5, "zoom": 7},
        "layers": [{"id": "square", "kind": "boundaries", "manifest_id": row["manifest_id"]}],
    }
    assert scene_spec.validate_spec(document) == document
    assert scene_catalog.discover(tmp_path) == [row]


def test_empty_scene_and_catalog(tmp_path):
    assert scene_catalog.discover(tmp_path) == []
    assert scene_spec.validate_spec({"schema": 1, "layers": []})


@pytest.mark.parametrize(
    "changes",
    [
        {"schema": True},
        {"surface": "invalid"},
        {"budget_mib": 0},
        {"camera": {"latitude": 91}},
        {"camera": {"zoom": float("nan")}},
        {"layers": [{"id": "a", "kind": "boundaries", "opacity": 2}]},
        {"layers": [{"id": "a", "kind": "boundaries", "manifest_id": "../pack"}]},
        {"layers": [{"id": "a", "kind": "boundaries", "visible": 1}]},
        {"layers": [{"id": "a", "kind": "boundaries"}] * 2},
    ],
)
def test_invalid_scene(changes):
    with pytest.raises(ValueError):
        scene_spec.validate_spec({"schema": 1, "layers": []} | changes)


def test_discovery_rejects_corruption(tmp_path):
    pack = tmp_path / "installed"
    generate.generate(SPEC, pack)
    (pack / "maps/boundaries/square.geojson").write_text("corrupt")
    with pytest.raises(ValueError):
        scene_catalog.discover(tmp_path)


def test_discovery_deduplicates_and_ignores_staging(tmp_path):
    generate.generate(SPEC, tmp_path / "one")
    generate.generate(SPEC, tmp_path / "two")
    staging = tmp_path / ".pending"
    staging.mkdir()
    (staging / "earthforge.json").write_text("invalid")
    (row,) = scene_catalog.discover(tmp_path)
    assert row["root"] == str(tmp_path / "one")

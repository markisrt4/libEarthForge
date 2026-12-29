from copy import deepcopy

import pytest

from tools.asset_builder.builder import catalog, formats, identities


def terrain():
    return {
        "algorithm": 1,
        "config": {
            "type": "terrain",
            "provider": "fixture",
            "revision": "1",
            "bounds_deg": [0, 0, 1, 1],
            "spacing_m": 30,
            "vertical_datum": "WGS84 ellipsoid",
        },
        "sources": [{"name": "sample.tif", "sha256": "a" * 64}],
        "output": {"format": formats.OUTPUTS["terrain"], "crs": "EPSG:4326"},
    }


def test_legacy_hash_is_separate_from_planning_identity():
    inputs = terrain()
    old = deepcopy(inputs)
    old["output"]["format"] = "orc-terrain-3"
    original = catalog.identity(old)
    ids = identities.identify(inputs)
    assert ids == identities.identify(old) == identities.identify(dict(reversed(inputs.items())))
    assert original == catalog.identity(old) != catalog.identity(inputs)
    assert len({ids.source, ids.dataset, ids.derivative, original}) == 4


@pytest.mark.parametrize(
    "field,value",
    [
        ("bounds_deg", [0, 0, 2, 1]),
        ("spacing_m", 10),
        ("vertical_datum", "NAVD88"),
        ("nodata_policy", "mask"),
        ("crs", "EPSG:3857"),
    ],
)
def test_geographic_changes_preserve_source(field, value):
    inputs = terrain()
    before = identities.identify(inputs)
    inputs["config"][field] = value
    after = identities.identify(inputs)
    assert before.source == after.source
    assert before.dataset != after.dataset and before.derivative != after.derivative


def test_source_and_conversion_changes():
    original = identities.identify(terrain())
    for field, value in [("revision", "2"), ("sha256", "b" * 64)]:
        inputs = terrain()
        target = inputs["config"] if field == "revision" else inputs["sources"][0]
        target[field] = value
        changed = identities.identify(inputs)
        assert original.source != changed.source and original.dataset != changed.dataset
        assert original.derivative != changed.derivative
    for field, value in [
        ("algorithm", 2),
        ("tool_versions", {"gdal": "3.9"}),
        ("format", "different-1"),
    ]:
        inputs = terrain()
        target = inputs["output"] if field == "format" else inputs
        target[field] = value
        changed = identities.identify(inputs)
        assert original.dataset == changed.dataset and original.source == changed.source
        assert original.derivative != changed.derivative


def test_crop_identity_uses_receipt_evidence_without_transfer_diagnostics():
    inputs = terrain()
    inputs["sources"] = []
    receipt = {"spec": {"revision": 1}, "sha256": "a" * 64, "cached_bytes": 100}
    inputs["receipts"] = [{"receipt": receipt}]
    original = identities.identify(inputs)
    receipt["cached_bytes"] = 200
    assert identities.identify(inputs) == original
    receipt["sha256"] = "b" * 64
    assert identities.identify(inputs).source != original.source

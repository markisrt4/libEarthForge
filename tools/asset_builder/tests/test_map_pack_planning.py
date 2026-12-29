"""Regression coverage for migrated geographic selection and legacy build planning."""

import pytest

from tools.asset_builder.builder.map_pack_builds import BuildRequest, detail_matrix, plan_builds
from tools.asset_builder.builder.map_pack_selection import Selection, effective_selection, toggle


def test_additive_selection():
    selected = set()
    toggle(selected, "mi", 1)
    toggle(selected, "metro-detroit", 1)
    assert len(effective_selection(selected)) == 2
    toggle(selected, "mi", 1)
    assert selected == {Selection("metro-detroit", 1)}


def test_national_terrain_request():
    assert plan_builds({Selection("us", 1)}) == (
        (BuildRequest("us-coarse-terrain", (("national_scope", "all"),)),),
        (),
    )


def test_building_deduplication():
    requests, unavailable = plan_builds({Selection("mi", 2), Selection("metro-detroit", 2)})
    assert requests == (BuildRequest("michigan-buildings"),)
    assert not unavailable


def test_detail_combines_layers():
    requests, unavailable = plan_builds(
        {Selection("auburn-hills", 3), Selection("auburn-hills", 4)}
    )
    assert len(requests) == 2
    assert all(dict(request.fields)["detail_layers"] == "both" for request in requests)
    assert not unavailable


def test_unavailable_selection_preserved():
    item = Selection("us", 4)
    assert plan_builds({item}) == ((), (item,))


def test_invalid_detail_rejected():
    with pytest.raises(ValueError):
        detail_matrix("selected-detail", "../invalid", "both")
    with pytest.raises(ValueError):
        detail_matrix("selected-detail", "rochester", "invalid")

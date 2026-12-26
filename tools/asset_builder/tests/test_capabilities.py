from pathlib import Path

from tools.asset_builder.builder.capabilities import BACKENDS, Support, resolve


def test_audited_revisions_match_sdk_pins():
    pins = (Path(__file__).resolve().parents[3] / "dependencies.env").read_text().splitlines()
    assert set(BACKENDS) == {"maplibre", "osgearth", "cesium", "openscenegraph"}
    for name, backend in BACKENDS.items():
        assert f"{name.upper()}_REV={backend.revision}" in pins
        for entry in backend.capabilities:
            assert resolve(name, entry.kind, entry.format, entry.operation) == entry


def test_resolution_is_operation_specific():
    pyramid = "orc-imagery-pyramid-1"
    assert resolve("osgearth", "imagery", pyramid, "export-scene").support == Support.IMPLEMENTED
    assert resolve("osgearth", "imagery", pyramid).support == Support.UNSUPPORTED
    assert resolve("maplibre", "terrain", "terrain-rgb").support == Support.UNVERIFIED
    assert resolve("cesium", "terrain", "quantized-mesh").support == Support.UNSUPPORTED
    assert resolve("openscenegraph", "vector", "mvt-mbtiles").support == Support.UNSUPPORTED
    assert resolve("maplibre", "vector", "mvt-mbtiles", "compose-scene").support == Support.PLANNED
    assert resolve("unknown", "boundaries", "geojson").support == Support.UNSUPPORTED

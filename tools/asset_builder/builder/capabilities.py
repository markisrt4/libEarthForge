"""Offline adapter contracts audited against the revisions in dependencies.env."""

from dataclasses import dataclass
from enum import Enum

from . import formats


class Support(str, Enum):
    IMPLEMENTED = "implemented"
    UNVERIFIED = "unverified"
    PLANNED = "planned"
    UNSUPPORTED = "unsupported"


@dataclass(frozen=True)
class Capability:
    kind: str
    format: str
    operation: str
    support: Support
    evidence: str


@dataclass(frozen=True)
class Backend:
    revision: str
    capabilities: tuple[Capability, ...]


# Shared decoded geometry, not claims about vendor file readers.
_BOUNDARIES = Capability(
    "boundaries",
    formats.OUTPUTS["boundaries"],
    "render",
    Support.IMPLEMENTED,
    "GeoJsonBoundaryProvider with the supported boundary schema and styled boundaries",
)
_VECTOR = Capability(
    "vector",
    formats.OUTPUTS["vector"],
    "render",
    Support.IMPLEMENTED,
    "Vector-enabled build with open_map_pack and shared FeatureStream",
)
_BUILDINGS = Capability(
    "buildings",
    formats.OUTPUTS["buildings"],
    "mesh",
    Support.IMPLEMENTED,
    "geographic_pack.cpp building tile import and globe.cpp building mesh",
)
_GLOBE = (_BOUNDARIES, _VECTOR, _BUILDINGS)

BACKENDS = {
    "maplibre": Backend(
        "10453c1ec49199931c3860dd35e8da858ba2a7b4",
        (
            _BOUNDARIES,
            _VECTOR,
            Capability(
                "imagery",
                "http-xyz",
                "overlay",
                Support.IMPLEMENTED,
                "MapLibre raster overlays require HTTP XYZ tiles",
            ),
            Capability(
                "terrain",
                "terrain-rgb",
                "render",
                Support.UNVERIFIED,
                "Pinned raster-dem integration requires qualification",
            ),
        ),
    ),
    "osgearth": Backend(
        "161f3b30e690822daa54d381bb4b2d7fd6adbc25",
        _GLOBE
        + (
            Capability(
                "terrain",
                formats.OUTPUTS["terrain"],
                "render",
                Support.IMPLEMENTED,
                "TerrainPackProviderIf elevation layer requires ellipsoid heights or conversion",
            ),
            Capability(
                "terrain",
                "cog",
                "render",
                Support.UNVERIFIED,
                "Direct GDAL elevation driver path unqualified",
            ),
            Capability(
                "imagery",
                formats.OVERVIEW,
                "render",
                Support.IMPLEMENTED,
                "imagery_catalog.cpp and prepared GDALImageLayer",
            ),
            Capability(
                "imagery",
                formats.OVERVIEW,
                "export-scene",
                Support.IMPLEMENTED,
                "scene.py regional imagery",
            ),
            Capability(
                "imagery",
                formats.PYRAMID,
                "export-scene",
                Support.IMPLEMENTED,
                "scene.py imagery pyramid",
            ),
        ),
    ),
    "cesium": Backend(
        "c7d37dbf6f058e601f2a771df0afaac8e305e858",
        _GLOBE
        + (
            Capability(
                "terrain",
                "quantized-mesh",
                "render",
                Support.UNSUPPORTED,
                "CesiumGeospatial projection only; no native terrain loader",
            ),
            Capability(
                "buildings",
                "3d-tiles",
                "render",
                Support.UNSUPPORTED,
                "No native tileset streaming adapter",
            ),
        ),
    ),
    "openscenegraph": Backend(
        "a827840baf0786d72e11ac16d5338a4ee25779db",
        (
            _BUILDINGS,
            Capability(
                "boundaries",
                formats.OUTPUTS["boundaries"],
                "render",
                Support.UNSUPPORTED,
                "Shared scene infrastructure only, no standalone renderer",
            ),
        ),
    ),
}


def resolve(backend: str, kind: str, representation: str, operation: str = "render") -> Capability:
    """Resolve one request. Unknown combinations never imply support."""
    name = formats.canonical(representation)
    adapter = BACKENDS.get(backend)
    if adapter:
        for entry in adapter.capabilities:
            if (entry.kind, entry.format, entry.operation) == (kind, name, operation):
                return entry
        if operation == "compose-scene" and any(
            c.kind == kind
            and c.format == name
            and c.support == Support.IMPLEMENTED
            and c.operation == "render"
            for c in adapter.capabilities
        ):
            return Capability(
                kind, name, operation, Support.PLANNED, "EF-A19 optional geographic layers"
            )
    return Capability(
        kind,
        name,
        operation,
        Support.UNSUPPORTED,
        "No adapter path" if adapter else "Unknown backend",
    )


def inspect_backends(backends=(), *, kind=None, representation=None, operation=None):
    """List audited paths, or resolve an explicit request even when absent."""
    from dataclasses import asdict

    result = {}
    for name in sorted(set(backends or BACKENDS)):
        adapter = BACKENDS[name]
        if kind and representation:
            entries = [resolve(name, kind, representation, operation or "render")]
        else:
            entries = [
                entry
                for entry in adapter.capabilities
                if (not kind or kind == entry.kind)
                and (not operation or operation == entry.operation)
                and (not representation or formats.canonical(representation) == entry.format)
            ]
        result[name] = {
            "revision": adapter.revision,
            "capabilities": [asdict(entry) for entry in entries],
        }
    return result

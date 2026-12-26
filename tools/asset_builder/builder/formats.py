"""Manifest identifiers. Resolve aliases only after checking the stored identity."""

PYRAMID = "earthforge-imagery-pyramid-1"
OVERVIEW = "earthforge-imagery-1"
TERRAIN_INDEX = "earthforge-terrain-index-1"
OUTPUTS = {
    "terrain": "earthforge-terrain-3",
    "imagery": PYRAMID,
    "buildings": "earthforge-buildings-3",
    "vector": "mvt-mbtiles",
    "roads": "mvt-mbtiles",
    "search": "earthforge-search-sqlite-1",
    "boundaries": "geojson",
}

_LEGACY = {
    "orc-terrain-3": OUTPUTS["terrain"],
    "terrain-index-1": TERRAIN_INDEX,
    "orc-imagery-pyramid-1": PYRAMID,
    "orc-imagery-1": OVERVIEW,
    "orc-buildings-3": OUTPUTS["buildings"],
    "orc-search-sqlite": OUTPUTS["search"],
}


def canonical(name):
    return _LEGACY.get(name, name)


def comparable(inputs):
    """Compare plans without changing the manifest used for identity or export."""
    output = inputs["output"]
    return inputs | {"output": output | {"format": canonical(output["format"])}}

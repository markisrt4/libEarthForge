"""Domain-separated planning identities for existing generation inputs."""

from dataclasses import dataclass

from . import catalog, formats


@dataclass(frozen=True)
class Identities:
    source: str
    dataset: str
    derivative: str


# Sampling and coverage affect geographic equivalence even when source bytes match.
_GEOGRAPHY = (
    "type",
    "bounds_deg",
    "coverage",
    "polygon",
    "crs",
    "resolution",
    "resolution_m",
    "spacing_m",
    "levels",
    "minimum_zoom",
    "maximum_zoom",
    "image_size",
    "tile_size",
    "vertical_datum",
    "units",
    "nodata",
    "no_data",
    "nodata_policy",
    "no_data_policy",
)


def identify(inputs: dict) -> Identities:
    """Hash generate.plan inputs or verified manifest inputs without rewriting either."""
    spec = inputs["config"]
    output = inputs["output"]
    # Preserve source order: overlapping rasters may use it for precedence.
    source = {
        "provider": spec["provider"],
        "revision": spec["revision"],
        "checksums": [item["sha256"] for item in inputs["sources"]],
    }
    if not inputs["sources"]:
        # Remote requests can yield different crops at the same provider revision.
        for key in ("bounds_deg", "product", "crop_pixels", "image_size"):
            if key in spec:
                source[key] = spec[key]
    if "receipts" in inputs:
        source["crops"] = [
            {"spec": item["receipt"]["spec"], "sha256": item["receipt"]["sha256"]}
            for item in inputs["receipts"]
        ]
    source_id = catalog.identity({"earthforge-source-1": source})
    geography = {key: spec[key] for key in _GEOGRAPHY if key in spec}
    geography.setdefault("crs", output.get("crs"))
    geography.setdefault("units", output.get("units"))
    dataset_id = catalog.identity({"earthforge-dataset-1": geography, "source": source_id})

    # Include the complete recipe (algorithm, tool versions, layout, style hashes
    # and parameters). Transfer diagnostics are not conversion inputs.
    recipe = formats.comparable(inputs)
    recipe.pop("receipts", None)
    derivative_id = catalog.identity({"earthforge-derivative-1": recipe, "dataset": dataset_id})
    return Identities(source_id, dataset_id, derivative_id)

"""Versioned, backend-neutral scene intent; no rendering or filesystem writes."""

import math
import re

KINDS = ("terrain", "imagery", "boundaries", "vector", "roads", "buildings", "entities")


def _number(value, minimum, maximum):
    return type(value) in (int, float) and math.isfinite(value) and minimum <= value <= maximum


def validate_spec(document):
    """Validate JSON scene intent without modifying it or resolving datasets."""
    if (
        not isinstance(document, dict)
        or type(document.get("schema")) is not int
        or document["schema"] != 1
    ):
        raise ValueError("Expected scene schema 1")
    if set(document) - {"schema", "surface", "camera", "budget_mib", "layers"}:
        raise ValueError("Unknown scene field")
    if document.get("surface", "none") not in ("none", "map", "globe"):
        raise ValueError("Invalid reference surface")
    camera = document.get("camera", {})
    if not isinstance(camera, dict) or set(camera) - {"latitude", "longitude", "zoom"}:
        raise ValueError("Invalid scene camera")
    for key, limits in {"latitude": (-90, 90), "longitude": (-180, 180), "zoom": (0, 22)}.items():
        if key in camera and not _number(camera[key], *limits):
            raise ValueError(f"Invalid camera {key}")
    if not _number(document.get("budget_mib", 256), 1, 2**31):
        raise ValueError("Invalid scene budget")
    layers = document.get("layers")
    if not isinstance(layers, list):
        raise ValueError("Expected scene layers")
    seen = set()
    for layer in layers:
        if not isinstance(layer, dict) or set(layer) - {
            "id",
            "kind",
            "manifest_id",
            "visible",
            "required",
            "opacity",
        }:
            raise ValueError("Invalid scene layer")
        name = layer.get("id")
        if not isinstance(name, str) or not name.strip() or name in seen:
            raise ValueError("Expected unique layer id")
        seen.add(name)
        if layer.get("kind") not in KINDS:
            raise ValueError("Invalid layer kind")
        identity = layer.get("manifest_id")
        if identity is not None and (
            not isinstance(identity, str) or not re.fullmatch("[0-9a-f]{64}", identity)
        ):
            raise ValueError("Invalid layer manifest identity")
        for flag in ("visible", "required"):
            if flag in layer and type(layer[flag]) is not bool:
                raise ValueError(f"Invalid layer {flag}")
        if not _number(layer.get("opacity", 1), 0, 1):
            raise ValueError("Invalid layer opacity")
    return document

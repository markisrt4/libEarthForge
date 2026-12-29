"""Read-only, deterministic planning over builder recipes and installed packs."""

from collections.abc import Iterable
from dataclasses import asdict
from pathlib import Path

from . import capabilities, catalog, formats
from .capabilities import Support
from .generate import needs_receipts
from .identities import identify


def _installed(roots: Iterable[Path]) -> tuple[dict, dict]:
    """Only verified, input-addressed artifacts can prove a recipe match."""
    matches = {}
    crops = {}
    for root in sorted({path.resolve(strict=True) for path in roots}):
        manifest = root / "earthforge.json"
        if not manifest.is_file():
            # Legacy catalog entries without input evidence remain readable,
            # but a filename alone cannot establish geographic equivalence.
            continue
        catalog.inventory(root, check=True)
        data = catalog.read(manifest)
        inputs = data["inputs"]
        if needs_receipts(inputs):
            continue
        ids = identify(inputs)
        if inputs.get("receipts"):
            request = {k: v for k, v in inputs.items() if k != "receipts"}
            crops.setdefault(identify(request).derivative, set()).add(ids)
        matches.setdefault(
            ids.derivative,
            {
                "root": str(root),
                "manifest_id": data["id"],
                "bytes": sum(item["size"] for item in data["artifacts"].values()),
            },
        )
    # A request alone cannot choose between distinct acquired snapshots.
    unique = {key: next(iter(group)) for key, group in crops.items() if len(group) == 1}
    return matches, unique


def plan(
    requirements: Iterable[dict],
    backends: Iterable[str],
    *,
    installed: Iterable[Path] = (),
    operation: str = "render",
) -> dict:
    """Resolve generate.plan inputs against explicitly selected adapters.

    The requested output is a constraint. Never substitute a different CRS,
    representation or conversion recipe. No acquisition or conversion runs.
    """
    selected = sorted(set(backends))
    if not selected:
        raise ValueError("Select at least one backend")
    available, crops = _installed(installed)
    required = {}
    unsupported = {}
    for inputs in requirements:
        ids = identify(inputs)
        pending = needs_receipts(inputs)
        if pending and ids.derivative in crops:
            ids = crops[ids.derivative]
            pending = False
        spec = inputs["config"]
        kind = spec["type"]
        name = formats.canonical(inputs["output"]["format"])
        for backend in selected:
            entry = capabilities.resolve(backend, kind, name, operation)
            support, reason = entry.support, entry.evidence
            expected = formats.output_crs(name)
            if support == Support.IMPLEMENTED and expected and inputs["output"]["crs"] != expected:
                support = Support.UNSUPPORTED
                reason = f"Expected {expected} for {name}"
            if support == Support.IMPLEMENTED and kind == "terrain":
                if spec.get("vertical_datum") != "WGS84 ellipsoid":
                    support = Support.UNSUPPORTED
                    reason = "Strict terrain requires known WGS84 ellipsoid heights"
            if support != Support.IMPLEMENTED:
                unsupported[ids.derivative, backend] = {
                    "backend": backend,
                    "kind": kind,
                    "format": name,
                    "derivative": ids.derivative,
                    "support": support.value,
                    "reason": reason,
                }
                continue
            if ids.derivative not in required:
                match = available.get(ids.derivative)
                required[ids.derivative] = {
                    **asdict(ids),
                    "kind": kind,
                    "format": name,
                    "backends": set(),
                    "status": "reusable" if match else "missing",
                    "installed": match,
                    "pending_receipts": pending,
                }
            required[ids.derivative]["backends"].add(backend)
    rows = []
    for key in sorted(required):
        row = required[key]
        rows.append(row | {"backends": sorted(row["backends"])})
    return {
        "operation": operation,
        "required": rows,
        "unsupported": [unsupported[key] for key in sorted(unsupported)],
    }

"""Read-only discovery of published, identity-addressed geographic datasets."""

from pathlib import Path

from . import catalog, formats
from .scene_spec import KINDS


def discover(root: Path):
    """Discover a pack or collection of packs, without guessing from filenames.

    Legacy packs without EarthForge manifests remain available through existing
    loaders; they cannot supply verified scene manifest identities here.
    """
    root = root.resolve(strict=True)
    if not root.is_dir():
        raise ValueError("Expected geographic catalog directory")
    rows = []
    seen = set()
    for path in sorted(root.rglob("earthforge.json")):
        relative = path.relative_to(root)
        if any(
            part.startswith(".") or part.endswith((".download", ".artifacts"))
            for part in relative.parts
        ):
            continue
        if path.is_symlink() or not path.resolve().is_relative_to(root):
            raise ValueError(f"Unsafe scene manifest: {path}")
        pack = path.parent
        catalog.inventory(pack, check=True)
        manifest = catalog.read(path)
        inputs = manifest["inputs"]
        config = inputs["config"]
        if config["type"] not in KINDS:
            continue
        identity = manifest["id"]
        if identity in seen:
            continue
        seen.add(identity)
        rows.append(
            {
                "manifest_id": identity,
                "root": str(pack),
                "dataset": config["dataset"],
                "kind": config["type"],
                "format": formats.canonical(inputs["output"]["format"]),
                "bounds_deg": config.get("bounds_deg"),
                "attribution": config["attribution"],
                "license": config["license"],
                "inputs": inputs,
                "bytes": sum(item["size"] for item in manifest["artifacts"].values()),
            }
        )
    return sorted(rows, key=lambda row: (row["kind"], row["manifest_id"]))

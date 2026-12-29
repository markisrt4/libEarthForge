"""Immutable, verified asset entries under the existing EarthForge cache root."""

import os
import re
import sys
import tempfile
from contextlib import contextmanager
from pathlib import Path

from . import catalog, validate

LAYERS = ("source", "dataset", "derivative", "work")
_NAMESPACE = "earthforge-assets-v1"


def default_root():
    if configured := os.environ.get("EARTHFORGE_CACHE_ROOT"):
        return Path(configured)
    if configured := os.environ.get("XDG_CACHE_HOME"):
        return Path(configured) / "earthforge"
    try:
        home = Path.home()
    except RuntimeError:
        # Arbitrary numeric OCI users may have no passwd entry.
        return Path("/cache")
    return home / ("Library/Caches" if sys.platform == "darwin" else ".cache") / "earthforge"


def _directory(path):
    if path.is_symlink() or (path.exists() and not path.is_dir()):
        raise ValueError(f"Unsafe cache directory: {path}")
    return path


def directory(root):
    return _directory(_directory(root.expanduser()).resolve() / _NAMESPACE)


@contextmanager
def locked(root, *, write=False):
    """Readers never create directories or lock files."""
    store = directory(root)
    if write:
        store.mkdir(mode=0o700, parents=True, exist_ok=True)
    if not store.exists():
        yield store
        return
    with directory_lock(store, write=write):
        yield store


@contextmanager
def directory_lock(path, *, write=True):
    import fcntl

    fd = os.open(path, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX if write else fcntl.LOCK_SH)
        yield
    finally:
        os.close(fd)


def entry(store, layer, key):
    if layer not in LAYERS or not re.fullmatch("[0-9a-f]{64}", key):
        raise ValueError("Expected a cache layer and full SHA-256 key")
    return _directory(store / f"{layer}-{key}")


def _files(data):
    # catalog.artifacts deliberately omits the dataset manifest. Cache it too.
    files = catalog.artifacts(data)
    manifest = data / "earthforge.json"
    if manifest.is_file():
        files[manifest.name] = {
            "size": manifest.stat().st_size,
            "sha256": validate.sha256(manifest),
        }
    return files


def _receipt(path, *, verify):
    receipt = path / "entry.json"
    if receipt.is_symlink() or not receipt.is_file():
        raise ValueError(f"Missing cache receipt: {path.name}")
    record = catalog.read(receipt)
    digest = record.pop("digest")
    if (
        record["schema"] != 1
        or path.name != f"{record['layer']}-{record['key']}"
        or digest != catalog.identity(record)
    ):
        raise ValueError(f"Invalid cache receipt: {path.name}")
    data = _directory(path / "data")
    if verify and (not data.is_dir() or _files(data) != record["files"]):
        raise ValueError(f"Cache integrity failure: {path.name}")
    return record


def lookup(store, layer, key):
    path = entry(store, layer, key)
    if not path.exists():
        return None
    _receipt(path, verify=True)
    return path / "data"


def _commit(stage, target, layer, key):
    files = _files(stage / "data")
    if not files:
        raise ValueError("Empty cache entry")
    record = {"schema": 1, "layer": layer, "key": key, "files": files}
    catalog.write(stage / "entry.json", record | {"digest": catalog.identity(record)})
    stage.rename(target)


def materialize(store, layer, key, produce, *, resume=False):
    """Called under the writer lock. Only fully sealed directories are visible."""
    hit = lookup(store, layer, key)
    if hit is not None:
        return hit
    target = entry(store, layer, key)
    # Same-filesystem staging is required for atomic directory publication.
    with tempfile.TemporaryDirectory(dir=store, prefix=".pending-") as temporary:
        stage = Path(temporary)
        data = stage / "data"
        work = entry(store, "work", key)
        if resume and lookup(store, "work", key) is not None:
            # Only the tile and crop processors understand incomplete trees.
            work.rename(stage)
        else:
            data.mkdir()
        try:
            produce(data)
        except (Exception, KeyboardInterrupt):
            if resume and any(catalog.files(data)):
                _commit(stage, work, "work", key)
            raise
        _commit(stage, target, layer, key)
    return target / "data"


def inventory(root, *, verify=False):
    rows = []
    with locked(root) as store:
        for path in sorted(store.iterdir()) if store.exists() else ():
            layer, _, key = path.name.partition("-")
            if layer not in LAYERS or not re.fullmatch("[0-9a-f]{64}", key):
                continue
            record = _receipt(entry(store, layer, key), verify=verify)
            rows.append(
                {
                    "layer": layer,
                    "key": key,
                    "files": len(record["files"]),
                    "bytes": sum(f["size"] for f in record["files"].values()),
                }
            )
    return {"entries": rows, "bytes": sum(r["bytes"] for r in rows), "verified": verify}


def clean(root, layer, key):
    """Remove one explicitly selected managed copy, never a supplied directory."""
    with locked(root, write=True) as store:
        path = entry(store, layer, key)
        record = _receipt(path, verify=False)
        data = path / "data"
        if {p.name for p in path.iterdir()} != {"entry.json", "data"}:
            raise ValueError("Unexpected cache entry contents")
        # Corrupt payloads may be removed, but never unrelated or linked files.
        for item in data.rglob("*"):
            if item.is_symlink() or (
                not item.is_dir() and str(item.relative_to(data)) not in record["files"]
            ):
                raise ValueError("Unmanaged cache content")
        with tempfile.TemporaryDirectory(dir=store, prefix=".clean-") as tmp:
            path.rename(Path(tmp) / "removed")
    return {"removed": key, "layer": layer}

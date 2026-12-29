"""Small offline cache and publication regressions."""

import json
import os
import subprocess
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from threading import Barrier

import pytest

from tools.asset_builder.builder import cache, cached_generation, catalog, generate

CLI = Path(__file__).resolve().parents[1] / "earthforge-assets"
SPEC = Path(__file__).parent / "fixtures/boundaries.json"


def cli(*args):
    return json.loads(subprocess.check_output([CLI, *args]))


def snapshot(root):
    return {p.relative_to(root): (p.stat().st_mtime_ns, p.stat().st_size) for p in root.rglob("*")}


def test_read_only_plan_and_explicit_cleanup(tmp_path, monkeypatch):
    root = tmp_path / "cache"
    monkeypatch.setenv("EARTHFORGE_CACHE_ROOT", str(root))
    args = ("plan", SPEC, "--backend", "maplibre", "--backend", "osgearth", "--use-cache")
    assert cli(*args)["required"][0]["status"] == "missing"
    assert not root.exists()
    published = tmp_path / "published"
    dry = cli("generate", SPEC, published, "--cache", root, "--dry-run")
    assert not root.exists()
    cli("generate", SPEC, published, "--use-cache")
    before = snapshot(tmp_path)
    (row,) = cli(*args)["required"]
    assert row["status"] == "reusable"
    assert row["installed"]["manifest_id"] == dry["id"]
    assert before == snapshot(tmp_path)
    report = cli("cache", "verify")
    assert report["verified"] and report["bytes"] > 0
    entries = {row["layer"]: row["key"] for row in report["entries"]}
    assert set(entries) == {"source", "dataset", "derivative"}
    for layer, key in entries.items():
        command = ("cache", "clean", "--layer", layer, "--key", key)
        assert subprocess.run([CLI, *command], capture_output=True).returncode != 0
        assert cli(*command, "--confirm")["removed"] == key
    assert not cli("cache", "inventory")["entries"]
    assert cli("validate", published)["earthforge.json"] == "earthforge"


def test_concurrent_generation_and_detached_outputs(tmp_path, monkeypatch):
    root = tmp_path / "shared"
    calls = []
    original = generate.process
    start = Barrier(2)

    def counted(*args, **kwargs):
        calls.append(1)
        return original(*args, **kwargs)

    def publish(name):
        start.wait(timeout=10)
        return generate.generate(SPEC, tmp_path / name, cache_root=root)

    monkeypatch.setattr(generate, "process", counted)
    with ThreadPoolExecutor(max_workers=2) as pool:
        first, second = pool.map(publish, ["one", "two"])
    assert first == second and len(calls) == 1
    (tmp_path / "one/maps/boundaries/square.geojson").write_text("changed")
    assert catalog.inventory(tmp_path / "two", True) == second
    assert cache.inventory(root, verify=True)["verified"]


def test_generation_without_hard_links(tmp_path, monkeypatch):
    monkeypatch.delattr(os, "link", raising=False)
    root = tmp_path / "cache"
    output = tmp_path / "published"
    generate.generate(SPEC, output, cache_root=root)
    store = cache.directory(root)
    dataset = next(store.glob("dataset-*/data/maps/boundaries/square.geojson"))
    derivative = next(store.glob("derivative-*/data/maps/boundaries/square.geojson"))
    assert dataset.read_bytes() == derivative.read_bytes()
    assert not dataset.samefile(derivative)
    assert not derivative.samefile(output / "maps/boundaries/square.geojson")
    assert cache.inventory(root, verify=True)["verified"]


@pytest.mark.parametrize("layer", ["source", "dataset", "derivative"])
def test_corruption_is_rejected(tmp_path, layer):
    root = tmp_path / "cache"
    generate.generate(SPEC, tmp_path / "first", cache_root=root)
    store = cache.directory(root)
    target = next(store.glob(f"{layer}-*/data/**/square.geojson"))
    target.write_text("corrupt")
    with pytest.raises(ValueError, match="integrity"):
        cache.inventory(root, verify=True)
    if layer == "dataset":
        # Require reassembly even on filesystems without hard links.
        row = next(r for r in cache.inventory(root)["entries"] if r["layer"] == "derivative")
        cache.clean(root, "derivative", row["key"])
    with pytest.raises(ValueError, match="integrity"):
        generate.generate(SPEC, tmp_path / "second", cache_root=root)
    assert not (tmp_path / "second").exists()
    catalog.inventory(tmp_path / "first", True)


def test_interrupted_seal_reuses_processed_dataset(tmp_path, monkeypatch):
    root, out = tmp_path / "cache", tmp_path / "result"
    original = generate.seal

    def stop(*args):
        raise KeyboardInterrupt

    monkeypatch.setattr(generate, "seal", stop)
    with pytest.raises(KeyboardInterrupt):
        generate.generate(SPEC, out, cache_root=root)
    assert not out.exists()
    assert {r["layer"] for r in cache.inventory(root)["entries"]} == {"source", "dataset"}
    monkeypatch.setattr(generate, "seal", original)
    monkeypatch.setattr(generate, "process", lambda *a, **kw: pytest.fail("reprocessed"))
    generate.generate(SPEC, out, cache_root=root)
    catalog.inventory(out, True)


def test_resume_verified_work(tmp_path):
    def stop(data):
        (data / "tile").write_bytes(b"complete")
        raise InterruptedError

    def resume(data):
        assert (data / "tile").read_bytes() == b"complete"
        (data / "second").write_bytes(b"complete")

    key = "e" * 64
    with cache.locked(tmp_path, write=True) as store:
        with pytest.raises(InterruptedError):
            cache.materialize(store, "dataset", key, stop, resume=True)
        assert cache.lookup(store, "dataset", key) is None
        cache.materialize(store, "dataset", key, resume, resume=True)
    (row,) = cache.inventory(tmp_path, verify=True)["entries"]
    assert row["layer"] == "dataset" and row["files"] == 2


def test_processing_keys_and_legacy_ids():
    inputs, _ = generate.plan(SPEC)
    previous = catalog.identity(inputs)
    keys = cached_generation._keys(inputs)
    for changed in (
        inputs | {"algorithm": 2},
        inputs | {"config": inputs["config"] | {"resolution_m": 50}},
    ):
        other = cached_generation._keys(changed)
        assert all(keys[k] != other[k] for k in keys)
        assert cached_generation._source_key(inputs) == cached_generation._source_key(changed)
    styled = inputs | {"style_files": {"style.json": "a" * 64}}
    assert cached_generation._keys(styled)["dataset"] == keys["dataset"]
    assert cached_generation._keys(styled)["derivative"] != keys["derivative"]
    assert catalog.identity(inputs) == previous


def test_cleanup_refuses_foreign_paths_and_symlinks(tmp_path):
    published = tmp_path / "published"
    generate.generate(SPEC, published)
    root = tmp_path / "cache"
    with cache.locked(root, write=True) as store:
        entry = cache.entry(store, "dataset", "a" * 64)
        entry.symlink_to(published, target_is_directory=True)
    for key in ("../../published", "a" * 64):
        with pytest.raises(ValueError):
            cache.clean(root, "dataset", key)
    catalog.inventory(published, True)


def test_crop_receipts_reused_across_processing_changes(tmp_path, monkeypatch):
    from tools.asset_builder.builder import static_region_sources, validate

    calls = []

    def acquire(config, folder, jobs):
        calls.append(config["revision"])
        folder.mkdir()
        tile = folder / "fixture.tif"
        tile.write_bytes(b"crop")
        receipt = {"spec": {"revision": 1}, "sha256": validate.sha256(tile)}
        return [tile], [{"date": "2025-01-01", "receipt": receipt}]

    monkeypatch.setattr(static_region_sources, "acquire", acquire)
    spec = {
        "type": "imagery",
        "provider": "usda-naip",
        "revision": "1",
        "bounds_deg": [0, 0, 1, 1],
        "crop_pixels": 256,
    }
    inputs = {
        "config": spec,
        "output": {"format": "earthforge-imagery-pyramid-1"},
        "sources": [],
        "algorithm": 1,
    }
    with cache.locked(tmp_path, write=True) as store:
        first, paths = cached_generation._sources(store, inputs, [], 1)
        spec["maximum_zoom"] = 10
        second, again = cached_generation._sources(store, inputs, [], 1)
        assert first["receipts"] == second["receipts"] and paths == again
        assert calls == ["1"]
        spec["revision"] = "2"
        cached_generation._sources(store, inputs, [], 1)
        assert calls == ["1", "2"]


def test_existing_legacy_manifest_is_never_rekeyed(tmp_path, imagery_pack):
    spec = tmp_path / "imagery.json"
    catalog.write(
        spec,
        {
            "type": "imagery",
            "dataset": "fixture",
            "provider": "usgs-naip-export",
            "revision": "1",
            "bounds_deg": [0.125, 0.25, 0.5, 0.75],
            "image_size": [64, 64],
            "license": "CC0",
            "attribution": "Test",
        },
    )
    inputs, _ = generate.plan(spec)
    inputs["output"]["format"] = "orc-imagery-1"
    manifest = imagery_pack / "earthforge.json"
    catalog.write(
        manifest,
        {
            "schema": 1,
            "inputs": inputs,
            "id": catalog.identity(inputs),
            "artifacts": catalog.artifacts(imagery_pack),
        },
    )
    before = manifest.read_bytes()
    root = tmp_path / "cache"
    cli("generate", spec, imagery_pack, "--cache", root)
    (row,) = cli(
        "plan", spec, "--backend", "osgearth", "--installed", imagery_pack, "--cache", root
    )["required"]
    assert row["installed"]["manifest_id"] == catalog.identity(inputs)
    assert manifest.read_bytes() == before and not root.exists()

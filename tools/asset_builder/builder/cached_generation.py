"""Apply the existing acquisition, processing and sealing steps to immutable cache entries."""

import os
import shutil
import tempfile
from pathlib import Path

from . import cache, catalog, derivatives, generate, validate
from .identities import identify


def _keys(inputs):
    # Changing only a style must not cause a second geographic conversion.
    config = inputs["config"].copy()
    config.pop("style", None)
    recipe = inputs | {"config": config}
    recipe.pop("style_files", None)
    ids = identify(inputs)
    tools = Path(__file__).resolve().parents[1] / "toolchain.lock"
    versions = {"cache_recipe": 1, "toolchain": validate.sha256(tools)}
    if config["type"] == "roads":
        versions["roads_template"] = validate.sha256(generate.build.NATIONAL_FREEWAYS_PROCESS)
        versions["roads_vintage"] = generate.build.CENSUS_PRIMARY_ROADS_VINTAGE
    return {
        "dataset": catalog.identity(versions | {"dataset": ids.dataset,
                                                "processing": identify(recipe).derivative}),
        "derivative": catalog.identity(versions | {"derivative": ids.derivative}),
    }


def _source_key(inputs):
    return catalog.identity({
        "acquisition": 1, "source": identify(inputs).source,
        "crop_kind": inputs["config"]["type"] if generate.needs_receipts(inputs) else None,
        "names": [item["name"] for item in inputs["sources"]],
    })


def _sources(store, inputs, paths, jobs):
    """Snapshot local bytes or retain the existing verified regional crop receipts."""
    staged = generate.needs_receipts(inputs)
    if not staged and not paths:
        # Direct service downloads are part of the existing raster processor.
        return inputs, paths

    def acquire(data):
        if staged:
            from .static_region_sources import acquire as acquire_crops

            files, receipts = acquire_crops(inputs["config"], data / "crops", jobs)
            names = [str(p.relative_to(data)) for p in files]
            catalog.write(data / "index.json", {"paths": names, "receipts": receipts})
        else:
            for i, (source, item) in enumerate(zip(paths, inputs["sources"], strict=True)):
                target = data / str(i) / item["name"]
                target.parent.mkdir()
                shutil.copyfile(source, target)
                if validate.sha256(target) != item["sha256"]:
                    raise ValueError("Source changed during generation")

    data = cache.materialize(store, "source", _source_key(inputs), acquire, resume=staged)
    if staged:
        index = catalog.read(data / "index.json")
        paths = [data / name for name in index["paths"]]
        for path, record in zip(paths, index["receipts"], strict=True):
            if not path.resolve(strict=True).is_relative_to(data) or (
                validate.sha256(path) != record["receipt"]["sha256"]
            ):
                raise ValueError("Invalid cached crop")
        return inputs | {"receipts": index["receipts"]}, paths
    return inputs, [data / str(i) / item["name"] for i, item in enumerate(inputs["sources"])]


def _link_or_copy(source, destination):
    # Links are confined to immutable cache objects. Outputs always get copies.
    try:
        os.link(source, destination)
    except OSError:
        shutil.copyfile(source, destination)


def publish(root, path, output, inputs, paths, jobs):
    store = cache.directory(root)
    if output.resolve().is_relative_to(store) or store.is_relative_to(output.resolve()):
        raise ValueError("Cache and output must be separate")
    with cache.locked(root, write=True) as store:
        if output.exists():
            # Another writer may have committed this output while we waited.
            return generate.generate(path, output, jobs)
        inputs, paths = _sources(store, inputs, paths, jobs)
        keys = _keys(inputs)

        overview = inputs["config"]["type"] == "imagery" and not paths

        def process(data):
            if overview:
                # Retain downloaded tiles only until the overview is complete.
                tiles = data / ".overview-tiles"
                generate.process(data, inputs["config"], paths, jobs, overview_cache=tiles)
                shutil.rmtree(tiles)
            else:
                generate.process(data, inputs["config"], paths, jobs)

        def assemble(data):
            dataset = cache.materialize(
                store, "dataset", keys["dataset"], process,
                resume=overview or inputs["config"]["type"] == "terrain",
            )
            shutil.copytree(dataset, data, dirs_exist_ok=True, copy_function=_link_or_copy)
            generate.copy_style(path, data, inputs)
            generate.seal(data, inputs, catalog.identity(inputs))

        pack = cache.materialize(store, "derivative", keys["derivative"], assemble)
        if catalog.read(pack / "earthforge.json")["id"] != catalog.identity(inputs):
            raise ValueError("Cached derivative does not match request")
        output.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=output.parent, prefix=".publish-") as tmp:
            stage = Path(tmp) / "dataset"
            shutil.copytree(pack, stage)
            result = catalog.inventory(stage, True)
            stage.rename(output)
        return result


def plan(root, requirements, backends, installed, operation):
    """Expose only verified cached representations to the shared planner."""
    with cache.locked(root) as store:
        roots = list(installed)
        for inputs in requirements:
            if generate.needs_receipts(inputs):
                source = cache.lookup(store, "source", _source_key(inputs))
                if source is None:
                    continue
                inputs = inputs | {"receipts": catalog.read(source / "index.json")["receipts"]}
            pack = cache.lookup(store, "derivative", _keys(inputs)["derivative"])
            if pack is not None:
                roots.append(pack)
        return derivatives.plan(requirements, backends, installed=roots, operation=operation)

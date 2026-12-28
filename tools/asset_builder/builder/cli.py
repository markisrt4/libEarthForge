"""Standalone geographic asset commands."""

import argparse
import json
import sqlite3
import subprocess
import sys
import zipfile
from contextlib import redirect_stdout
from dataclasses import asdict
from pathlib import Path

from . import (
    archive,
    build,
    cache,
    cached_generation,
    capabilities,
    catalog,
    derivatives,
    geofabrik,
    identities,
    reports,
    selection,
    tui,
)
from .generate import generate, needs_receipts, plan
from .scene import scene


def cache_options(cmd):
    group = cmd.add_mutually_exclusive_group()
    group.add_argument("--cache", type=Path, help="reuse verified work under this directory")
    group.add_argument("--use-cache", action="store_true", help="use the platform cache directory")


def main():
    parser = argparse.ArgumentParser(prog="earthforge-assets")
    subs = parser.add_subparsers(dest="action", required=True)
    for name, help_text in (
        ("capabilities", "inspect pinned adapter operations"),
        ("identities", "show source, dataset and derivative keys"),
        ("plan", "resolve shared derivatives without building"),
        ("cache", "inspect, verify or explicitly remove cached work"),
    ):
        cmd = subs.add_parser(name, help=help_text)
        display = cmd.add_mutually_exclusive_group()
        display.add_argument("--human", action="store_true")
        display.add_argument("--json", action="store_true", help="JSON output (default)")
        if name == "cache":
            cmd.add_argument("command", choices=("inventory", "verify", "clean"))
            cmd.add_argument("--cache", type=Path)
            cmd.add_argument("--layer", choices=cache.LAYERS)
            cmd.add_argument("--key")
            cmd.add_argument("--confirm", action="store_true")
            continue
        if name != "identities":
            cmd.add_argument(
                "--backend",
                choices=sorted(capabilities.BACKENDS),
                action="append",
                required=name == "plan",
                help="repeat for multiple adapters",
            )
            cmd.add_argument("--operation")
        if name == "capabilities":
            cmd.add_argument("--kind")
            cmd.add_argument("--format")
        elif name == "plan":
            cache_options(cmd)
            cmd.add_argument("specs", type=Path, nargs="+")
            cmd.add_argument("--installed", type=Path, action="append", default=[])
        else:
            cmd.add_argument("spec", type=Path, help="generation spec or installed root")
    for name in ("inventory", "validate", "import"):
        cmd = subs.add_parser(name)
        cmd.add_argument("root", type=Path)
        if name == "import":
            cmd.add_argument("--catalog", type=Path, required=True)
            cmd.add_argument("--dry-run", action="store_true")
    for name in ("export", "install", "scene"):
        cmd = subs.add_parser(name)
        cmd.add_argument("source", type=Path)
        cmd.add_argument("destination", type=Path)
        if name == "scene":
            cmd.add_argument("--center", nargs=2, type=float, metavar=("LAT", "LON"))
            cmd.add_argument("--budget-mib", type=int, default=256)
            cmd.add_argument("--max-layers", type=int, default=1)
        if name == "install":
            cmd.add_argument("--coverage", required=True)
        cmd.add_argument("--dry-run", action="store_true")
    cmd = subs.add_parser("status")
    cmd.add_argument("--catalog", type=Path, required=True)
    for name in ("list", "tui", "download"):
        cmd = subs.add_parser(name)
        cmd.add_argument("--index", type=Path, required=True)
        if name == "download":
            cmd.add_argument("regions", nargs="*")
            cmd.add_argument("--selection", type=Path)
            cmd.add_argument("--cache", type=Path, required=True)
            cmd.add_argument("--dry-run", action="store_true")
        if name == "tui":
            cmd.add_argument("--selection", type=Path, required=True)
    for name in ("generate", "update"):
        cmd = subs.add_parser(name, help="build a new dataset version from JSON")
        if name == "update":
            cmd.add_argument("previous", type=Path)
        cmd.add_argument("spec", type=Path)
        cmd.add_argument("output", type=Path)
        cache_options(cmd)
        cmd.add_argument("--jobs", type=int, default=1)
        cmd.add_argument(
            "--force", action="store_true", help="ignore partial work for a new output"
        )
        cmd.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()
    try:
        with redirect_stdout(sys.stderr):
            result = execute(args)
        if getattr(args, "human", False):
            print("\n".join(reports.human(args.action, result)))
        else:
            print(json.dumps(result, indent=2))
    except KeyboardInterrupt:
        return 130
    except (
        zipfile.BadZipFile,
        AttributeError,
        IndexError,
        OSError,
        ValueError,
        TypeError,
        KeyError,
        RuntimeError,
        sqlite3.Error,
        subprocess.CalledProcessError,
    ) as error:
        parser.error(str(error))


def execute(args):
    action = args.action
    if action == "cache":
        root = args.cache or cache.default_root()
        if args.command == "clean":
            if not (args.layer and args.key and args.confirm):
                raise ValueError("Cleaning requires --layer, --key and --confirm")
            return cache.clean(root, args.layer, args.key)
        if args.layer or args.key or args.confirm:
            raise ValueError("Selection flags apply only to clean")
        return cache.inventory(root, verify=args.command == "verify")
    if action in ("generate", "update", "plan"):
        root = cache.default_root() if args.use_cache else args.cache
    if action == "capabilities":
        return capabilities.inspect_backends(
            args.backend, kind=args.kind, representation=args.format, operation=args.operation
        )
    if action == "identities":
        if args.spec.is_dir():
            catalog.inventory(args.spec, check=True)
            inputs = catalog.read(args.spec / "earthforge.json")["inputs"]
        else:
            inputs, _ = plan(args.spec)
        return asdict(identities.identify(inputs)) | {"pending_receipts": needs_receipts(inputs)}
    if action == "plan":
        requirements = [plan(path)[0] for path in args.specs]
        operation = args.operation or "render"
        if root is not None:
            return cached_generation.plan(
                root, requirements, args.backend, args.installed, operation
            )
        return derivatives.plan(
            requirements, args.backend, installed=args.installed, operation=operation
        )
    if action == "scene":
        return scene(
            args.source,
            args.destination,
            args.dry_run,
            center=args.center,
            budget_mib=args.budget_mib,
            max_layers=args.max_layers,
        )
    if action == "export":
        return archive.export(args.source, args.destination, args.dry_run)
    if action == "install":
        return archive.install(args.source, args.destination, args.coverage, args.dry_run)
    if action == "update":
        previous = catalog.read(args.previous / "earthforge.json")
        inputs, _ = plan(args.spec)
        config = previous["inputs"]["config"]
        if any(config[k] != inputs["config"][k] for k in ("type", "dataset")):
            raise ValueError("Update must target the same dataset and type")
        if not args.force and all(previous["inputs"].get(k) == v for k, v in inputs.items()):
            return {
                "reused": str(args.previous),
                "assets": catalog.inventory(args.previous, True),
            }
        if args.output.resolve().is_relative_to(args.previous.resolve()):
            raise ValueError("Use a separate version directory")
    if action in ("generate", "update"):
        return generate(
            args.spec, args.output, args.jobs, args.force, args.dry_run, cache_root=root
        )
    if action == "status":
        return {p: catalog.inventory(Path(p)) for p in catalog.read(args.catalog)}
    if action in ("inventory", "import", "validate"):
        result = catalog.inventory(args.root, action == "validate")
        if action == "import" and not args.dry_run:
            path = args.catalog.resolve()
            roots = set(catalog.read(path) if path.exists() else [])
            roots.add(str(args.root.resolve()))
            if any(path.is_relative_to(Path(root)) for root in roots):
                raise ValueError("Catalog must be external")
            path.parent.mkdir(parents=True, exist_ok=True)
            catalog.write(path, sorted(roots))
        return result
    regions = (
        geofabrik.load_index(args.index)
        if getattr(args, "dry_run", False)
        else geofabrik.fetch_index(args.index)
    )
    if action == "list":
        return {r.id: r.name for r in regions}
    if action == "tui":
        import curses

        try:
            chosen = tui.select_regions(regions, selection.load_region_ids(args.selection))
        except curses.error as exc:
            raise ValueError("Region selection requires a usable terminal") from exc
        if chosen is None:
            return None
        selection.save_region_ids(args.selection, [r.id for r in chosen])
        return [r.id for r in chosen]
    ids = args.regions
    if args.selection:
        ids = ids + sorted(selection.load_region_ids(args.selection))
    if not ids:
        raise ValueError("Specify a region or accepted selection")
    chosen = geofabrik.resolve_region_ids(regions, ids)
    return [
        r.pbf_url if args.dry_run else str(build._download_and_verify(r, cache_root=args.cache))
        for r in chosen
    ]

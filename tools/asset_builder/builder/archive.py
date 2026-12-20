"""Download a bounded, checksum-checked artifact with byte-range resume."""

import hashlib
import json
import re
import urllib.parse
import urllib.request
import zipfile
from pathlib import Path, PurePosixPath
from tempfile import TemporaryDirectory

from . import catalog

MAX_ARCHIVE_BYTES = 4 * 1024**3


def validate_descriptor(raw, coverage, *, max_archive_bytes=MAX_ARCHIVE_BYTES):
    descriptor = json.loads(raw)
    name = descriptor.get("archive", "")
    if (
        descriptor.get("schema") != 1
        or descriptor.get("coverage") != coverage
        or not re.fullmatch(r"[a-zA-Z0-9_-]+\.zip", name)
        or type(descriptor.get("bytes")) is not int
        or not 0 < descriptor["bytes"] <= max_archive_bytes
        or not re.fullmatch(r"[a-f0-9]{64}", descriptor.get("sha256", ""))
    ):
        raise ValueError("Invalid artifact descriptor or coverage")
    return descriptor


def read_local_archive(path, coverage, *, max_archive_bytes=MAX_ARCHIVE_BYTES):
    archive = Path(path).resolve()
    with archive.with_suffix(archive.suffix + ".json").open("rb") as source:
        raw = source.read(65537)
    if len(raw) > 65536:
        raise ValueError("Pack descriptor exceeds 64 KiB")
    descriptor = validate_descriptor(raw, coverage, max_archive_bytes=max_archive_bytes)
    if descriptor["archive"] != archive.name:
        raise ValueError("Descriptor names a different local archive")
    verify_archive(archive, descriptor)
    return descriptor, archive


def verify_archive(archive, descriptor):
    if archive.stat().st_size != descriptor["bytes"]:
        raise ValueError("Local archive size differs from its descriptor")
    with archive.open("rb") as source:
        digest = hashlib.file_digest(source, "sha256").hexdigest()
    if digest != descriptor["sha256"]:
        raise ValueError("Local archive checksum mismatch; active artifact unchanged")


def fetch_archive(url, descriptor, cache):
    cache.mkdir(parents=True, exist_ok=True)
    partial = cache / (descriptor["sha256"] + ".zip.part")
    size = descriptor["bytes"]
    offset = partial.stat().st_size if partial.exists() else 0
    if offset > size:
        partial.unlink()
        offset = 0
    if offset < size:
        request = urllib.request.Request(
            url, headers={"Range": f"bytes={offset}-"} if offset else {}
        )
        with urllib.request.urlopen(request, timeout=60) as response:
            if urllib.parse.urlsplit(response.geturl()).scheme != "https":
                raise ValueError("Artifact download redirected away from HTTPS")
            if response.status == 206:
                expected = f"bytes {offset}-{size - 1}/{size}"
                if response.headers.get("Content-Range") != expected:
                    raise ValueError(
                        "Artifact server returned an unexpected byte range"
                    )
            elif response.status == 200:
                offset = 0  # Server does not support resume: restart safely.
            else:
                raise ValueError("Unexpected artifact response status")
            with partial.open("ab" if offset else "wb") as target:
                print(
                    f"Download: {offset / 1048576:.2f}/{size / 1048576:.2f} MiB · {offset * 100 / size:.0f}%",
                    flush=True,
                )
                while chunk := response.read(min(65536, size - offset + 1)):
                    if offset + len(chunk) > size:
                        raise ValueError("Artifact exceeds its declared size")
                    target.write(chunk)
                    offset += len(chunk)
                    print(
                        f"\rDownload: {offset / 1048576:.2f}/{size / 1048576:.2f} MiB · {offset * 100 / size:.0f}%",
                        end="",
                        flush=True,
                    )
                print(flush=True)
    if partial.stat().st_size != size:
        raise ValueError("Artifact transfer incomplete; rerun to resume")
    with partial.open("rb") as source:
        digest = hashlib.file_digest(source, "sha256").hexdigest()
    if digest != descriptor["sha256"]:
        partial.unlink()
        raise ValueError("Artifact checksum mismatch; active artifact unchanged")
    return partial


def unpack(
    archive,
    destination,
    bounds,
    *,
    loader=lambda p: catalog.inventory(p, True),
    max_unpacked_bytes=MAX_ARCHIVE_BYTES,
):
    destination.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(
        dir=destination.parent, prefix=".artifact-unpack-"
    ) as temporary:
        root = Path(temporary) / "pack"
        root.mkdir()
        with zipfile.ZipFile(archive) as source:
            members = source.infolist()
            if (
                len(members) > 2048
                or sum(item.file_size for item in members) > max_unpacked_bytes
            ):
                raise ValueError("Geographic archive exceeds extraction limits")
            names = set()
            for item in members:
                path = PurePosixPath(item.filename)
                if (
                    path.is_absolute()
                    or ".." in path.parts
                    or "\\" in item.filename
                    or not path.parts
                    or item.filename in names
                    or (item.external_attr >> 16) & 0o170000 == 0o120000
                ):
                    raise ValueError("Unsafe artifact archive entry")
                names.add(item.filename)
                target = root.joinpath(*path.parts)
                if item.is_dir():
                    target.mkdir(parents=True, exist_ok=True)
                else:
                    target.parent.mkdir(parents=True, exist_ok=True)
                    with source.open(item) as incoming, target.open("xb") as outgoing:
                        while chunk := incoming.read(65536):
                            outgoing.write(chunk)
        loader(root)
        if bounds is not None:
            manifest = catalog.read(root / "manifest.json")
            if manifest["bounds_deg"] != list(bounds):
                raise ValueError("Artifact bounds do not match the selected region")
        root.rename(destination)


def install(archive, destination, coverage, dry_run):
    descriptor, path = read_local_archive(archive, coverage)
    if destination.exists() or destination.is_symlink():
        raise ValueError("Use a new installation path")

    def check(root):
        catalog.inventory(root, True)
        if descriptor.get("kind") == "earthforge":
            m = catalog.read(root / "earthforge.json")
            if (
                descriptor.get("build_fingerprint") != m["id"]
                or m["inputs"]["config"]["dataset"] != coverage
            ):
                raise ValueError("Descriptor does not identify this dataset")

    if not dry_run:
        unpack(path, destination, descriptor.get("bounds_deg"), loader=check)
    return descriptor


def export(root, output, dry_run):
    root = root.resolve()
    info = catalog.inventory(root, True)
    m = catalog.read(root / "earthforge.json")
    if output.resolve().is_relative_to(root) or not re.fullmatch(
        r"[a-zA-Z0-9_-]+\.zip", output.name
    ):
        raise ValueError("Use an external .zip path")
    sidecar = output.with_suffix(".zip.json")
    if output.exists() or sidecar.exists():
        raise ValueError("Choose an unused archive name")
    paths = [root / "earthforge.json", *catalog.files(root)]
    if len(paths) > 2048 or sum(p.stat().st_size for p in paths) > MAX_ARCHIVE_BYTES:
        raise ValueError("Archive exceeds installation budget")
    if dry_run:
        return info
    output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(dir=output.parent) as tmp:
        pending = Path(tmp) / output.name
        with zipfile.ZipFile(pending, "x", zipfile.ZIP_DEFLATED) as archive:
            for path in paths:
                archive.write(path, path.relative_to(root).as_posix())
        if pending.stat().st_size > MAX_ARCHIVE_BYTES:
            raise ValueError("Archive exceeds size budget")
        descriptor = {
            "schema": 1,
            "kind": "earthforge",
            "coverage": m["inputs"]["config"]["dataset"],
            "archive": output.name,
            "bytes": pending.stat().st_size,
            "sha256": catalog.validate.sha256(pending),
            "build_fingerprint": m["id"],
        }
        pending.rename(output)
        catalog.write(sidecar, descriptor)
        return descriptor

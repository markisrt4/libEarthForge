"""Resumable regional overview exports, combined into the existing imagery format."""

import hashlib
import json
import shutil
from datetime import UTC, datetime
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image, ImageChops

from .local_imagery_pack import LocalImageryPack
from .naip import (
    MAX_BYTES,
    NoImageryCoverage,
)
from .naip import (
    download as download_image,
)


def _save_overview(image, output, *, transparent):
    """Encode bounded imagery below the runtime cap while preserving gap alpha."""
    if not transparent:
        with image.convert("RGB") as opaque:
            for quality in (90, 86, 82, 78, 74, 68, 62):
                opaque.save(output, format="JPEG", quality=quality, optimize=True)
                if output.stat().st_size <= MAX_BYTES:
                    return
        raise ValueError("Regional imagery cannot fit the 20 MiB runtime limit")
    # Lossless PNG frequently exceeds 20 MiB for 4096px aerial photography.
    # WebP retains the transparent no-coverage cells with bounded lossy imagery.
    for quality in (88, 82, 76, 70, 64):
        image.save(output, format="WEBP", quality=quality, method=4, exact=True)
        if output.stat().st_size <= MAX_BYTES:
            return
    raise ValueError("Transparent regional imagery cannot fit the 20 MiB runtime limit")


def _nodata_alpha(rgb):
    """Make neutral near-black export padding transparent, retaining dark color."""
    red, green, blue = rgb.split()
    maximum = ImageChops.lighter(ImageChops.lighter(red, green), blue)
    return maximum.point(lambda value: 0 if value <= 24 else 255)


def download(destination, *, bounds, title, cache_directory, image_size=(2048, 1536)):
    # Keep large exports away from ImageServer: each request covers one sixteenth
    # of the envelope and produces one sixteenth of the final pixel count.
    if len(image_size) != 2 or any(
        type(v) is not int or not 4 <= v <= 8192 or v % 4 for v in image_size
    ):
        raise ValueError("Unsupported regional image dimensions")
    if destination.exists():
        LocalImageryPack.load(destination)
        existing = json.loads((destination / "manifest.json").read_text())
        if (existing["width"], existing["height"]) != image_size or existing[
            "bounds_deg"
        ] != list(bounds):
            raise ValueError(
                "Existing build has different dimensions or coverage; choose a new output directory"
            )
        print(f"Validated build already exists: {destination}")
        return
    tile_size = (image_size[0] // 4, image_size[1] // 4)
    cache = Path(cache_directory)
    cache.mkdir(parents=True, exist_ok=True)
    west, south, east, north = bounds
    manifests = []
    gaps = []
    has_nodata = False
    with Image.new("RGBA", image_size, (0, 0, 0, 0)) as overview:
        for row in range(4):
            for column in range(4):
                tile_bounds = (
                    west + (east - west) * column / 4,
                    north - (north - south) * (row + 1) / 4,
                    west + (east - west) * (column + 1) / 4,
                    north - (north - south) * row / 4,
                )
                tile = cache / f"r{row}-c{column}"
                print(
                    f"Overview image {row * 4 + column + 1}/16 · {(len(manifests) + len(gaps)) * 100 / 16:.0f}% tiles complete",
                    flush=True,
                )
                missing = tile / "no-coverage.json"
                if missing.exists():
                    gap = json.loads(missing.read_text())
                    if gap["bounds_deg"] != list(tile_bounds):
                        raise ValueError(
                            "Cached coverage gap does not match the requested overview"
                        )
                    gaps.append(gap)
                    print(
                        f"{tile.name}: no NAIP coverage; leaving this area transparent.",
                        flush=True,
                    )
                    continue
                if tile.exists():
                    manifest = json.loads((tile / "manifest.json").read_text())
                    if (
                        len(manifest["bounds_deg"]) != 4
                        or any(
                            abs(a - b) > 0.000001
                            for a, b in zip(
                                manifest["bounds_deg"], tile_bounds, strict=True
                            )
                        )
                        or (manifest["width"], manifest["height"]) != tile_size
                    ):
                        raise ValueError(
                            "Resume tile does not match the requested overview"
                        )
                try:
                    download_image(
                        tile,
                        bounds=tile_bounds,
                        title=title,
                        image_size=tile_size,
                        max_bytes=8 * 1024 * 1024
                        if image_size == (8192, 8192)
                        else MAX_BYTES // 16,
                    )
                except NoImageryCoverage as error:
                    gap = {
                        "bounds_deg": tile_bounds,
                        "reason": "No approved NAIP/USDA source in complete catalog",
                    }
                    with TemporaryDirectory(dir=cache, prefix=".gap-") as temporary:
                        prepared = Path(temporary) / "tile"
                        prepared.mkdir()
                        (prepared / "no-coverage.json").write_text(json.dumps(gap))
                        (prepared / "source-service.json").write_text(
                            json.dumps(error.metadata)
                        )
                        (prepared / "source-catalog.json").write_text(
                            json.dumps(error.catalog)
                        )
                        prepared.rename(tile)
                    gaps.append(gap)
                    print(
                        f"{tile.name}: no NAIP coverage; leaving this area transparent.",
                        flush=True,
                    )
                    continue
                pack = LocalImageryPack.load(tile)
                manifest = json.loads((tile / "manifest.json").read_text())
                if pack.image.stat().st_size > MAX_BYTES // 16:
                    raise ValueError("Resume image exceeds the tile payload limit")
                with Image.open(pack.image) as image:
                    if image.size != tile_size:
                        raise ValueError("Overview tile has unexpected JPEG dimensions")
                    rgb = image.convert("RGB")
                    # ArcGIS/JPEG encodes pixels outside raster footprints as
                    # black with a small compression halo. Remove only pixels
                    # whose every channel is near zero; dark colored imagery
                    # remains visible.
                    alpha = _nodata_alpha(rgb)
                    has_nodata = has_nodata or alpha.getextrema()[0] == 0
                    rgba = rgb.convert("RGBA")
                    rgba.putalpha(alpha)
                    overview.paste(
                        rgba, (column * tile_size[0], row * tile_size[1]), rgba
                    )
                manifests.append(manifest)
        if not manifests:
            raise ValueError(
                "No supported NAIP imagery anywhere in the selected region"
            )
        alpha_histogram = overview.getchannel("A").histogram()
        visible_fraction = (image_size[0] * image_size[1] - alpha_histogram[0]) / (
            image_size[0] * image_size[1]
        )
        if visible_fraction < 0.10:
            raise ValueError(
                f"Regional imagery contains only {visible_fraction:.1%} usable pixels; "
                "source mosaic is too incomplete to publish"
            )
        print(
            f"Overview: 16/16 areas checked · 100% · {len(gaps)} coverage gaps · combining and validating…",
            flush=True,
        )
        destination.parent.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(
            dir=destination.parent, prefix=".overview-"
        ) as temporary:
            prepared = Path(temporary) / "pack"
            prepared.mkdir()
            transparent = bool(gaps) or has_nodata
            output = prepared / ("imagery.webp" if transparent else "imagery.jpg")
            _save_overview(overview, output, transparent=transparent)
            records = [
                record
                for manifest in manifests
                for record in manifest["source_records"]
            ]
            attribution = " · ".join(
                dict.fromkeys(manifest["attribution"] for manifest in manifests)
            )
            suffix = f" · {len(gaps)} coverage gaps" if gaps else ""
            manifest = {
                "schema": 1,
                "image": output.name,
                "title": title
                + " NAIP "
                + ("detail" if image_size == (4096, 4096) else "overview")
                + suffix,
                "bounds_deg": bounds,
                "width": image_size[0],
                "height": image_size[1],
                "attribution": attribution,
                "sha256": hashlib.sha256(output.read_bytes()).hexdigest(),
                "source_records": records,
                "downloaded_at": datetime.now(UTC).isoformat(),
                "assembly": "4×4 north-first bounded exports; source years may differ by tile",
                "encoding": "WebP with alpha" if transparent else "JPEG",
                "export_nodata_transparent": has_nodata,
                "usable_pixel_fraction": visible_fraction,
                "bytes": output.stat().st_size,
                "missing_coverage": gaps,
            }
            (prepared / "manifest.json").write_text(json.dumps(manifest, indent=2))
            for tile in sorted(cache.iterdir()):
                if tile.is_dir():
                    evidence = prepared / "sources" / tile.name
                    evidence.mkdir(parents=True)
                    for source in tile.glob("*.json"):
                        shutil.copy2(source, evidence / source.name)
            LocalImageryPack.load(prepared)
            prepared.rename(destination)

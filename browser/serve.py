"""Read-only browser adapter for immutable EarthForge packs (Python 3.11+)."""

import argparse
import json
import math
import mimetypes
import re
from base64 import b64decode
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import unquote

from tools.asset_builder.builder import catalog, map_3d
from tools.asset_builder.builder.local_imagery_state import LocalImageryState
from tools.asset_builder.builder.local_map_tiles_state import LocalMapTile, LocalMapTilesState
from tools.asset_builder.builder.local_us_terrain import NationalTerrainIndex
from tools.asset_builder.builder.terrain_mesh_sampler import TerrainMeshSampler

from .roads import LocalRoadOverlay

HERE = Path(__file__).resolve().parent
SQUARE = HERE.parent / "tools/asset_builder/tests/fixtures/square.geojson"
EMPTY = b64decode(
    "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNgYAAAAAMAASsJTYQAAAAASUVORK5CYII="
)


def resolve_file(root, relative):
    """Resolve one decoded relative URL inside an explicitly mounted tree."""
    if any(part in ("", ".", "..") for part in relative.split("/")) or any(
        c in relative for c in ("\\", ":", "\0", "%")
    ):
        raise ValueError("Invalid asset path")
    root = root.resolve(strict=True)
    path = (root / relative).resolve(strict=True)
    if not path.is_relative_to(root) or not path.is_file():
        raise ValueError("Outside asset mount")
    return path


def coverage(record):
    return LocalImageryState(
        record["title"], record["attribution"], *map(math.radians, record["bounds_deg"])
    )


class Assets:
    """Construct before starting workers. Each pyramid request opens its own reader."""

    def __init__(self):
        self.scene = {"imagery_layers": [], "imagery_pyramids": [], "boundaries": []}
        self.files = {}
        self.pyramids = []
        self.roads = None
        self.mesh = None
        self.index = None

    def mount_roads(self, path, credit=None):
        if self.roads:
            raise ValueError("Select one road database")
        self.roads = LocalRoadOverlay(path)
        self.scene["roads_max_zoom"] = self.roads.max_zoom
        self.scene["roads_credit"] = credit

    def register(self, url, path):
        if url in self.files:
            raise ValueError("Duplicate asset URL")
        self.files[url] = path.resolve(strict=True)
        return url

    def mount(self, directory):
        root = Path(directory).resolve(strict=True)
        # Reject links before reading nested manifests or serving their payloads.
        for _ in catalog.files(root):
            pass
        inventory = catalog.inventory(root)
        supported = {
            "imagery",
            "imagery-pyramid",
            "terrain",
            "vector",
            "buildings",
            "boundaries",
            "terrain-index",
            "us-terrain-index",
        }
        if not supported.intersection(inventory.values()):
            raise ValueError("No supported browser layers")
        credit = None
        if "earthforge.json" in inventory:
            record = catalog.read(root / "earthforge.json")
            credit = record["inputs"]["config"]["attribution"]
        for relative, kind in inventory.items():
            if kind in {"terrain-index", "us-terrain-index"}:
                if "terrain" in self.scene:
                    raise ValueError("Select one terrain pack")
                self.index = NationalTerrainIndex(root, catalog.read(root / relative))
                first = self.index.state(next(iter(self.index.rows)))
                self.reference = first.reference_height_m
                self.scene["terrain"] = {
                    "tiles": [],
                    "attribution": self.index.attribution,
                    "page_url": "/data/terrain-page/{z}/{x}/{y}",
                    "page_minimum_zoom": 0,
                    "maximum_zoom": 16,
                    "display_mode": "relative-relief",
                }
                continue
            if kind not in supported:
                continue
            path = resolve_file(root, relative)
            pack = path.parent
            if kind == "imagery":
                image = catalog.LocalImageryPack.load(pack)
                layers = self.scene["imagery_layers"]
                layers.append(
                    dict(
                        image.state.document(),
                        url=self.register(f"/data/images/{len(layers)}", image.image),
                    )
                )
            elif kind == "imagery-pyramid":
                pyramid = catalog.LocalImageryPyramidPack.load(pack)
                url = f"/data/imagery-detail/{len(self.pyramids)}/{{z}}/{{x}}/{{y}}"
                self.pyramids.append(pyramid)
                self.scene["imagery_pyramids"].append(dict(pyramid.state.document(), url=url))
            elif kind == "terrain":
                if "terrain" in self.scene:
                    raise ValueError("Select one terrain pack")
                self.scene["terrain"] = catalog.load_terrain(pack).document()
                terrain = self.scene["terrain"]
                if "tiles" in terrain and len({t["vertical_datum"] for t in terrain["tiles"]}) == 1:
                    self.mesh = TerrainMeshSampler.from_pack(pack)
                    terrain["maximum_zoom"] = min(16, terrain["maximum_zoom"])
                    terrain["mesh_url"] = "/data/terrain-mesh/{z}/{x}/{y}"
            elif kind == "vector":
                self.mount_roads(path, credit)
            elif kind == "buildings":
                if "map_tiles" in self.scene:
                    raise ValueError("Select one building pack")
                map_3d.validate_pack(pack)
                manifest = catalog.read(path)
                tiles = []
                for item in manifest["tiles"]:
                    tile = LocalMapTile(
                        item["id"],
                        coverage({**manifest, **item}),
                        item["buildings_count"],
                        "imagery.jpg" in item["sha256"],
                    )
                    tiles.append(tile)
                    for name in item["sha256"]:
                        key = f"{tile.tile_id}/{name}"
                        self.register("/data/tiles/" + key, resolve_file(pack, key))
                self.scene["map_tiles"] = LocalMapTilesState(
                    coverage(manifest), tuple(tiles)
                ).document()
            elif kind == "boundaries":
                layers = self.scene["boundaries"]
                url = self.register(f"/data/boundaries/{len(layers)}", path)
                layers.append({"url": url, "attribution": credit or path.stem})

    def get(self, target):
        url = unquote(target.partition("?")[0], errors="strict")
        if url == "/scene.json":
            return "application/json", json.dumps(self.scene, allow_nan=False).encode()
        if self.index and url.startswith("/data/terrain-chunk/" + self.index.prefix):
            key = url.removeprefix("/data/terrain-chunk/" + self.index.prefix)
            return "application/json", self.index.chunk(key)
        address = re.fullmatch(
            r"/data/(roads|terrain-mesh|terrain-page)/([0-9]{1,2})/([0-9]{1,6})/([0-9]{1,6})", url
        )
        if address:
            kind, *coords = address.groups()
            if kind == "roads" and self.roads:
                data = self.roads.tile(*map(int, coords)).document()
            elif kind == "terrain-page" and self.index:
                data = self.index.page(*map(int, coords), self.reference)
            elif kind == "terrain-mesh" and self.mesh:
                data = self.mesh.mesh(*map(int, coords))
            else:
                raise KeyError(url)
            return "application/json", json.dumps(data, allow_nan=False).encode()
        match = re.fullmatch(
            r"/data/imagery-detail/([0-9]{1,5})/([0-9]{1,2})/([0-9]{1,6})/([0-9]{1,6})", url
        )
        if match:
            index, z, x, y = map(int, match.groups())
            pyramid = self.pyramids[index]
            data = pyramid.tile(z, x, y)
            if data is None:
                return "image/png", EMPTY
            fmt = pyramid.state.image_format
            return "image/" + ("jpeg" if fmt == "jpg" else fmt), data
        path = self.files[url]
        if path.resolve(strict=True) != path or not path.is_file():
            raise ValueError("Asset changed after registration")
        return mimetypes.guess_type(path.name)[0] or "application/octet-stream", path.read_bytes()


def handler(assets):
    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            try:
                mime, body = assets.get(self.path)
            except (KeyError, IndexError, ValueError, OSError):
                self.send_error(404)
                return
            self.send_response(200)
            self.send_header("Content-Type", mime)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("X-Content-Type-Options", "nosniff")
            self.end_headers()
            try:
                self.wfile.write(body)
            except (BrokenPipeError, ConnectionResetError):
                return

    return Handler


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cesium", required=True, type=Path)
    parser.add_argument("--pack", action="append", default=[], type=Path)
    parser.add_argument("--roads", type=Path)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--port", type=int, default=8080)
    args = parser.parse_args()
    assets = Assets()
    assets.register("/", HERE / "index.html")
    for path in (HERE / "js").glob("*.js"):
        assets.register("/js/" + path.name, path)
    if not (args.cesium / "Cesium.js").is_file():
        parser.error("Expected a local Build/Cesium directory")
    for path in args.cesium.rglob("*"):
        key = path.relative_to(args.cesium).as_posix()
        if path.is_file() and (
            key == "Cesium.js" or key.startswith(("Assets/", "Widgets/", "Workers/", "ThirdParty/"))
        ):
            assets.register("/cesium/" + key, resolve_file(args.cesium, key))
    if args.reference:
        assets.register("/data/world-reference.png", args.reference.resolve(strict=True))
    if args.roads:
        assets.mount_roads(args.roads)
    for pack in args.pack:
        assets.mount(pack)
    if not args.pack:
        assets.scene["boundaries"].append(
            {
                "url": assets.register("/data/square.geojson", SQUARE),
                "attribution": "EarthForge synthetic fixture",
            }
        )
    with ThreadingHTTPServer(("127.0.0.1", args.port), handler(assets)) as server:
        print(f"http://127.0.0.1:{server.server_port}/", flush=True)
        server.serve_forever()


if __name__ == "__main__":
    main()

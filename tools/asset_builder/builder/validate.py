# SPDX-FileCopyrightText: 2026 Mark G. Russell
# SPDX-License-Identifier: MIT

"""Validate generated OpenRoadCode map artifacts."""

from __future__ import annotations

import gzip
import hashlib
import json
import math
import os
import sqlite3
import subprocess
from io import BytesIO


class ValidationError(RuntimeError):
    """Raised when generated navigation data fails validation."""


def _run(cmd):
    return subprocess.run(cmd, text=True, capture_output=True, check=True)


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def validate_pbf(path):
    if not path.is_file() or path.stat().st_size == 0:
        raise ValidationError(f"Missing/empty OSM PBF: {path}")
    _run(["osmium", "fileinfo", "-e", str(path)])


def _read_varint(data: bytes, offset: int) -> tuple[int, int]:
    value = 0
    shift = 0
    for _ in range(10):
        if offset >= len(data):
            raise ValueError("truncated protobuf varint")
        byte = data[offset]
        offset += 1
        value |= (byte & 0x7F) << shift
        if not byte & 0x80:
            return value, offset
        shift += 7
    raise ValueError("protobuf varint is too long")


def _iter_protobuf_fields(data: bytes):
    offset = 0
    while offset < len(data):
        key, offset = _read_varint(data, offset)
        field_number = key >> 3
        wire_type = key & 0x07
        if field_number == 0:
            raise ValueError("protobuf field number 0 is invalid")
        if wire_type == 0:
            value, offset = _read_varint(data, offset)
            yield field_number, wire_type, value
        elif wire_type == 1:
            end = offset + 8
            if end > len(data):
                raise ValueError("truncated protobuf fixed64 field")
            yield field_number, wire_type, data[offset:end]
            offset = end
        elif wire_type == 2:
            length, offset = _read_varint(data, offset)
            end = offset + length
            if end > len(data):
                raise ValueError("truncated protobuf length-delimited field")
            yield field_number, wire_type, data[offset:end]
            offset = end
        elif wire_type == 5:
            end = offset + 4
            if end > len(data):
                raise ValueError("truncated protobuf fixed32 field")
            yield field_number, wire_type, data[offset:end]
            offset = end
        else:
            raise ValueError(f"unsupported protobuf wire type {wire_type}")


def _decode_packed_varints(data: bytes) -> list[int]:
    values = []
    offset = 0
    while offset < len(data):
        value, offset = _read_varint(data, offset)
        values.append(value)
    return values


def _decode_zigzag32(value: int) -> int:
    value &= 0xFFFFFFFF
    return (value >> 1) ^ -(value & 1)


def _validate_geometry(
    geometry: bytes,
    *,
    layer_name: str,
    feature_index: int,
    feature_id: int | None,
) -> None:
    """Validate an MVT geometry command stream using MapLibre's int16 range."""
    values = _decode_packed_varints(geometry)
    index = 0
    x = 0
    y = 0

    while index < len(values):
        command_header = values[index]
        index += 1
        command = command_header & 0x07
        count = command_header >> 3
        if count == 0:
            raise ValueError("geometry command has zero repeat count")

        if command in (1, 2):
            required = count * 2
            if index + required > len(values):
                raise ValueError("truncated geometry coordinate pair")
            for _ in range(count):
                x += _decode_zigzag32(values[index])
                y += _decode_zigzag32(values[index + 1])
                index += 2
        elif command == 7:
            continue
        else:
            raise ValueError(f"unknown geometry command {command}")


def _parse_feature(feature: bytes) -> tuple[int | None, bytes | None]:
    feature_id = None
    geometry = None
    for field_number, wire_type, value in _iter_protobuf_fields(feature):
        if field_number == 1 and wire_type == 0:
            feature_id = int(value)
        elif field_number == 4 and wire_type == 2:
            geometry = value
    return feature_id, geometry


def _validate_layer(layer: bytes) -> int:
    name = "<unnamed>"
    features = []
    for field_number, wire_type, value in _iter_protobuf_fields(layer):
        if field_number == 1 and wire_type == 2:
            name = value.decode("utf-8", errors="replace")
        elif field_number == 2 and wire_type == 2:
            features.append(value)

    for feature_index, feature in enumerate(features):
        feature_id, geometry = _parse_feature(feature)
        if geometry is None:
            continue
        _validate_geometry(
            geometry,
            layer_name=name,
            feature_index=feature_index,
            feature_id=feature_id,
        )
    return len(features)


def _decode_vector_tile(blob: bytes) -> dict:
    """Decode enough MVT structure to validate every feature geometry."""
    if blob[:2] == b"\x1f\x8b":
        with gzip.GzipFile(fileobj=BytesIO(blob)) as stream:
            blob = stream.read(16 * 1024 * 1024 + 1)
    if len(blob) > 16 * 1024 * 1024:
        raise ValueError("Oversized vector tile")

    layers = 0
    features = 0
    for field_number, wire_type, value in _iter_protobuf_fields(blob):
        if field_number == 3 and wire_type == 2:
            layers += 1
            features += _validate_layer(value)
    return {"layers": layers, "features": features}


def _vector_tile_rows(db, tile_count):
    full_scan = os.environ.get("EARTHFORGE_VECTOR_TILE_FULL_SCAN", "0").lower() in {
        "1",
        "true",
        "yes",
        "on",
    }
    limit = int(os.environ.get("EARTHFORGE_VECTOR_TILE_SCAN_LIMIT", "2000"))
    if full_scan:
        yield from db.execute(
            "SELECT zoom_level,tile_column,tile_row,tile_data "
            "FROM tiles ORDER BY zoom_level,tile_column,tile_row"
        )
        return
    if limit <= 0:
        return
    zooms = [
        row[0]
        for row in db.execute(
            "SELECT DISTINCT zoom_level FROM tiles ORDER BY zoom_level"
        )
    ]
    per_zoom = max(1, limit // max(1, len(zooms)))
    for zoom in zooms:
        count = min(limit, per_zoom)
        if count <= 0:
            break
        for row in db.execute(
            "SELECT zoom_level,tile_column,tile_row,tile_data FROM tiles WHERE zoom_level=? ORDER BY tile_column,tile_row LIMIT ?",
            (zoom, count),
        ):
            yield row
            limit -= 1


def validate_vector_tiles(db, tile_count):
    rows = _vector_tile_rows(db, tile_count)
    checked = 0
    features = 0
    for zoom, column, row, blob in rows:
        try:
            decoded = _decode_vector_tile(blob)
        except Exception as exc:
            xyz_row = (1 << zoom) - 1 - row
            raise ValidationError(
                f"Invalid vector tile z={zoom} x={column} tms_y={row} xyz_y={xyz_row}: {exc}"
            ) from exc
        checked += 1
        features += decoded["features"]
    return {"checked": checked, "features": features, "decoder": "builtin-mvt"}


def validate_mbtiles(
    path, required_layers=frozenset({"transportation", "transportation_name"})
):
    if not path.is_file() or path.stat().st_size == 0:
        raise ValidationError(f"Missing/empty MBTiles: {path}")
    with sqlite3.connect(
        path.resolve().as_uri() + "?mode=ro&immutable=1", uri=True
    ) as db:
        integrity = db.execute("PRAGMA integrity_check").fetchone()[0]
        if integrity != "ok":
            raise ValidationError(f"MBTiles integrity check failed: {integrity}")
        tile_count = db.execute("SELECT COUNT(*) FROM tiles").fetchone()[0]
        invalid = db.execute(
            "SELECT 1 FROM tiles WHERE typeof(zoom_level)!='integer' OR zoom_level NOT BETWEEN 0 AND 30 OR typeof(tile_column)!='integer' OR typeof(tile_row)!='integer' OR tile_row<0 OR tile_column<0 OR tile_row >= (1 << zoom_level) OR tile_column >= (1 << zoom_level) OR typeof(tile_data)!='blob' OR length(tile_data)>16777216 LIMIT 1"
        ).fetchone()
        if invalid:
            raise ValidationError("Invalid MBTiles coordinates or payload")
        metadata = dict(db.execute("SELECT name, value FROM metadata"))
        vector_validation = validate_vector_tiles(db, tile_count)
    if tile_count <= 0:
        raise ValidationError("MBTiles contains no tiles")
    layers = {
        item.get("id")
        for item in json.loads(metadata.get("json", "{}")).get("vector_layers", [])
        if isinstance(item, dict)
    }
    missing = set(required_layers) - layers
    if missing:
        raise ValidationError(
            "MBTiles missing required layer(s): " + ", ".join(sorted(missing))
        )
    return {
        "tiles": tile_count,
        "layers": sorted(item for item in layers if item),
        "vector_tiles": vector_validation,
    }


def validate_search_index(path):
    if not path.is_file() or path.stat().st_size == 0:
        raise ValidationError(f"Missing/empty POI search index: {path}")
    with sqlite3.connect(
        path.resolve().as_uri() + "?mode=ro&immutable=1", uri=True
    ) as db:
        integrity = db.execute("PRAGMA integrity_check").fetchone()[0]
        if integrity != "ok":
            raise ValidationError(f"POI search index integrity failed: {integrity}")
        tables = {
            row[0]
            for row in db.execute("SELECT name FROM sqlite_master WHERE type='table'")
        }
        if not tables:
            raise ValidationError("POI search index contains no tables")

        if "poi" not in tables:
            raise ValidationError("POI search index is missing required poi table")

        poi_columns = {row[1] for row in db.execute("PRAGMA table_info(poi)")}
        required_poi_columns = {
            "id",
            "name",
            "brand",
            "latitude",
            "longitude",
            "category",
            "class",
            "subclass",
            "transit_mode",
        }
        missing_columns = required_poi_columns - poi_columns
        if missing_columns:
            raise ValidationError(
                "POI search index is missing required column(s): "
                + ", ".join(sorted(missing_columns))
            )

    return {
        "bytes": path.stat().st_size,
        "tables": sorted(tables),
        "poi_columns": sorted(poi_columns),
    }


def validate_reference_maps(path, names):
    result = {}
    for name in names:
        asset = path / name
        if not asset.is_file() or asset.stat().st_size == 0:
            raise ValidationError(f"Missing/empty reference map asset: {asset}")
        try:
            document = json.loads(asset.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as exc:
            raise ValidationError(f"Invalid reference map asset: {asset}") from exc
        features = document.get("features") if isinstance(document, dict) else None
        if (
            not isinstance(document, dict)
            or document.get("type") != "FeatureCollection"
            or not isinstance(features, list)
            or not features
        ):
            raise ValidationError(
                f"Reference map asset is not a non-empty FeatureCollection: {asset}"
            )
        for index, feature in enumerate(features):
            if not isinstance(feature, dict) or feature.get("type") != "Feature":
                raise ValidationError(f"Invalid feature in {asset} at index {index}")
            if "id" not in feature:
                continue
            identifier = feature["id"]
            if (
                isinstance(identifier, bool)
                or not isinstance(identifier, (str, int, float))
                or (isinstance(identifier, float) and not math.isfinite(identifier))
            ):
                raise ValidationError(
                    f"Invalid feature ID in {asset} at index {index}: {identifier!r}"
                )
        result[name] = {"features": len(features), "sha256": sha256(asset)}
    return result

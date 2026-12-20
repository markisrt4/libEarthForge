import hashlib
import json
import re
import subprocess
import time
import xml.etree.ElementTree as ET
from datetime import UTC, datetime
from email.utils import parsedate_to_datetime
from http.client import IncompleteRead
from pathlib import Path
from urllib.error import HTTPError, URLError
from urllib.parse import quote, urlencode, urlsplit
from urllib.request import urlopen

TNM = "https://tnmaccess.nationalmap.gov/api/v1/products"
PC = "https://planetarycomputer.microsoft.com/api"


def retryable(error):
    return not isinstance(error, HTTPError) or error.code in (429, 500, 502, 503, 504)


def wait_to_retry(error, attempt, stage):
    delay = min(120, 10 * 2 ** min(attempt - 1, 4))
    header = getattr(error, "headers", None)
    value = header.get("Retry-After") if header else None
    if value:
        try:
            requested = int(value)
        except ValueError:
            try:
                requested = int(
                    (parsedate_to_datetime(value) - datetime.now(UTC)).total_seconds()
                )
            except (TypeError, ValueError, OverflowError):
                requested = 0
        delay = min(120, max(delay, requested))
    print(
        f"USGS {stage} failed: {error}. Retry {attempt}; Ctrl+C stops safely.",
        flush=True,
    )
    for remaining in range(delay, 0, -1):
        print(f"\rRetry {attempt} in {remaining}s… ", end="", flush=True)
        time.sleep(1)
    print(flush=True)


def retry_request(operation, *, stage, attempts=6):
    attempt = 0
    while True:
        try:
            return operation()
        except (URLError, TimeoutError, IncompleteRead) as error:
            attempt += 1
            if not retryable(error) or (attempts is not None and attempt >= attempts):
                raise
            wait_to_retry(error, attempt, stage)


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def write_json(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=2))


def read_source_metadata(address, *, limit, timeout=60):
    """Retry transient connection AND response-read failures using shared policy."""

    def read():
        with urlopen(address, timeout=timeout) as response:
            raw = response.read(limit + 1)
        if len(raw) > limit:
            raise ValueError("Source metadata exceeds bounded response limit")
        return raw

    return retry_request(read, stage="source metadata", attempts=6)


def get_json(url, **parameters):
    print(f"Catalog: {url}", flush=True)
    address = url + ("?" + urlencode(parameters) if parameters else "")
    raw = read_source_metadata(address, limit=4 * 1024 * 1024, timeout=30)
    data = json.loads(raw)
    if isinstance(data, dict) and data.get("error"):
        raise ValueError(f"Catalog error: {data['error']}")
    return data


def approved_url(url):
    parsed = urlsplit(url)
    staged = parsed.hostname == "prd-tnm.s3.amazonaws.com" and parsed.path.startswith(
        "/StagedProducts/"
    )
    mirror = (
        parsed.hostname == "naipeuwest.blob.core.windows.net"
        and parsed.path.startswith("/naip/")
    )
    if (
        parsed.scheme != "https"
        or not (staged or mirror)
        or parsed.query
        or parsed.fragment
    ):
        raise ValueError(
            f"Source is not an approved staged NAIP/3DEP file: {parsed.hostname}{parsed.path}"
        )
    return url


def staged_imagery_url(record):
    url = record["download_url"]
    if urlsplit(url).hostname == "prd-tnm.s3.amazonaws.com":
        return approved_url(url)
    if urlsplit(url).hostname != "earthexplorer.usgs.gov":
        return approved_url(url)
    stems = {Path(str(record.get(key) or "")).stem for key in ("Name", "raster_name")}
    stems = {
        stem for stem in stems if re.fullmatch(r"m_[0-9]{7}_[a-z0-9_]+", stem.lower())
    }
    if not stems:
        raise ValueError("NAIP catalog lacks a recognizable staged raster name")
    cells = {stem[2:7] for stem in stems}
    if len(cells) != 1:
        raise ValueError("NAIP catalog raster names disagree on grid cell")
    state = record["state"]
    if not re.fullmatch("[a-z]{2}", state):
        raise ValueError("Expected state code")
    prefix = f"StagedProducts/NAIP/{state}_{record['Year']}/{next(iter(cells))}/"
    address = "https://prd-tnm.s3.amazonaws.com/?" + urlencode(
        {"list-type": 2, "prefix": prefix, "max-keys": 1000}
    )
    print(f"Staged NAIP directory: {prefix}", flush=True)
    raw = read_source_metadata(address, limit=2 * 1024 * 1024)
    document = ET.fromstring(raw)
    if document.findtext("{*}IsTruncated") == "true":
        raise ValueError("Staged NAIP directory is truncated")
    matches = []
    for entry in document.findall("{*}Contents"):
        key = entry.findtext("{*}Key") or ""
        path = Path(key)
        if (
            key.startswith(prefix)
            and path.suffix.lower() in (".jp2", ".tif")
            and any(
                path.stem == stem or path.stem.startswith(stem + "_") for stem in stems
            )
        ):
            matches.append(key)
    if not matches:
        state_prefix = f"StagedProducts/NAIP/{state}_{record['Year']}/"
        address = "https://prd-tnm.s3.amazonaws.com/?" + urlencode(
            {"list-type": 2, "prefix": state_prefix, "delimiter": "/", "max-keys": 1000}
        )
        listing = ET.fromstring(read_source_metadata(address, limit=2 * 1024 * 1024))
        folders = [
            item.findtext("{*}Prefix") for item in listing.findall("{*}CommonPrefixes")
        ]
        keys = [item.findtext("{*}Key") for item in document.findall("{*}Contents")]
        raise ValueError(
            f"No matching staged NAIP file for catalog names {sorted(stems)}; directory keys={keys[:8]}; state folders={folders[:12]}"
        )
    chosen = max(matches, key=lambda key: (Path(key).suffix.lower() == ".jp2", key))
    return approved_url("https://prd-tnm.s3.amazonaws.com/" + quote(chosen, safe="/"))


def redact(text):
    return re.sub(r"(https://[^\s?]+)\?[^\s]+", r"\1?[redacted]", str(text))


def command(*args):
    print("GDAL:", *[redact(arg) for arg in args], flush=True)
    try:
        result = subprocess.run(
            list(map(str, args)),
            capture_output=True,
            text=True,
            check=False,
            timeout=600,
        )
    except subprocess.TimeoutExpired:
        raise RuntimeError("GDAL trial processing timed out") from None
    if result.returncode:
        raise RuntimeError("GDAL failed: " + redact(result.stderr[-3000:]))
    return result.stdout

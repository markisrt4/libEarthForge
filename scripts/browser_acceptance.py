"""Probe the real local browser server without requiring a native build."""

import json
import re
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def probe(cesium, packs, timeout):
    command = [
        sys.executable,
        "-m",
        "browser.serve",
        "--cesium",
        str(cesium.resolve()),
        "--port",
        "0",
    ]
    for pack in packs:
        command.extend(["--pack", str(pack.resolve())])
    result = {"name": "browser_sdk_http", "command": command}
    start = time.monotonic()
    deadline = start + timeout
    with tempfile.TemporaryFile() as log:
        process = None
        try:
            process = subprocess.Popen(command, cwd=ROOT, stdout=log, stderr=log)
            while True:
                log.seek(0)
                match = re.search(rb"^http://127\.0\.0\.1:([0-9]+)/\s*$", log.read(), re.MULTILINE)
                if match:
                    base = "http://127.0.0.1:" + match[1].decode()
                    break
                if process.poll() is not None:
                    raise RuntimeError("server exited before readiness")
                if time.monotonic() >= deadline:
                    raise TimeoutError("server readiness timeout")
                time.sleep(0.05)
            opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))

            def get(path):
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise TimeoutError("HTTP probe timeout")
                return opener.open(base + path, timeout=remaining)

            for path in ("/", "/cesium/Cesium.js", "/js/runtime.js"):
                with get(path) as response:
                    count = 0
                    while chunk := response.read(65536):
                        count += len(chunk)
                    if count == 0 or count != int(response.headers["Content-Length"]):
                        raise ValueError("incomplete response: " + path)
            with get("/scene.json") as response:
                scene = json.load(response)
            for layer in scene["boundaries"]:
                url = layer["url"]
                if not url.startswith("/data/"):
                    raise ValueError("unexpected boundary URL")
                with get(url) as response:
                    json.load(response)
            try:
                with get("/data/not-registered"):
                    raise ValueError("unregistered asset served")
            except urllib.error.HTTPError as error:
                if error.code != 404:
                    raise
            result.update(
                status="passed", boundary_layers=len(scene["boundaries"]), webgl_verified=False
            )
        except Exception as error:
            result.update(status="failed", reason=str(error))
        finally:
            if process is not None:
                if process.poll() is None:
                    process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
            log.seek(0)
            print(log.read().decode(errors="replace"), file=sys.stderr, end="")
    result["seconds"] = round(time.monotonic() - start, 3)
    return result

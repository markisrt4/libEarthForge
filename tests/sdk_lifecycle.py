"""Offline manifest and host protection regressions. No SDK, apt or engine needed."""
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("sdk", ROOT / "scripts/sdk.py")
sdk = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sdk)


class Lifecycle(unittest.TestCase):
    def test_workspace_identity(self):
        first = sdk.workspace("maplibre", "sha256:" + "a"*64)
        self.assertEqual(first, sdk.workspace("maplibre", "sha256:" + "a"*64))
        self.assertNotEqual(first, sdk.workspace("maplibre", "sha256:" + "b"*64))
        self.assertNotEqual(first, sdk.workspace("osgearth", "sha256:" + "a"*64))
        self.assertTrue(first.is_relative_to(sdk.ROOT / "work"))

    def test_import_integrity_and_cleanup(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "source"
            cache = Path(tmp) / "store"
            env = dict(os.environ, EARTHFORGE_SDK_ROOT=str(cache), CONTAINER_ENGINE="forbidden")

            def invoke(*args, success=True):
                result = subprocess.run([ROOT / "scripts/setup_native.sh", "--osgearth", *args],
                                        env=env, text=True, capture_output=True)
                self.assertEqual(result.returncode == 0, success, result.stderr)

            invoke("--dry-run")
            self.assertFalse(cache.exists())
            (source / "prefix").mkdir(parents=True)
            (source / "prefix/lib").write_text("fixture")
            manifest = source / "manifest.json"
            meta = dict(identity=sdk.identity("osgearth"), files=sdk.inventory(source),
                        abi={"__x86_64__" if sdk.ARCH == "amd64" else "__aarch64__": "1",
                             "__linux__": "1", "__GLIBC__": "2", "__GLIBC_MINOR__": "39",
                             "__SIZEOF_POINTER__": "8", "_GLIBCXX_RELEASE": "13",
                             "_GLIBCXX_USE_CXX11_ABI": "1"}, version="13.3.0", image="sha256:" + "a"*64)
            manifest.write_text(json.dumps(meta))
            invoke("--import", str(source), "--sha256", "0"*64, success=False)
            invoke("--import", str(source), "--sha256", sdk.digest(manifest))
            invoke("--verify")
            invoke("--export", str(Path(tmp) / "export"))
            installed = cache / sdk.key("osgearth")
            (installed / "prefix/lib").write_text("changed")
            invoke("--verify", success=False)
            invoke("--clean", success=False)
            self.assertTrue(installed.exists())
            invoke("--clean", "--confirm")
            self.assertTrue(source.exists())
            self.assertFalse(installed.exists())
            meta["identity"]["arch"] = "wrong"
            manifest.write_text(json.dumps(meta))
            invoke("--import", str(source), "--sha256", sdk.digest(manifest), success=False)


if __name__ == "__main__":
    unittest.main()

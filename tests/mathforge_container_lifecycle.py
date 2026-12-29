# SPDX-License-Identifier: MIT
"""Container orchestration regressions without Docker or network access."""
import runpy
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts/sdk"))
import mathforge
import sdk


class ContainerCache(unittest.TestCase):
    def test_native_jobs_mount_verified_store(self):
        script = sdk.REPO / "scripts/native_job.py"
        with tempfile.TemporaryDirectory() as tmp, patch.object(sdk, "REPO", Path(tmp)), \
                patch.object(sdk, "container_image", return_value="fixture"), \
                patch.object(sdk, "run"), patch.object(sdk, "container") as container, \
                patch.object(mathforge, "provision_container") as provision:
            for job in ("core", "extended", "release", "asan", "ubsan", "quality", "parity", "package"):
                backend = ["--backend", "maplibre"] if job == "package" else []
                profile = "maplibre" if backend else "extended"
                with self.subTest(job=job), patch.object(sys, "argv", [str(script), job, *backend]):
                    runpy.run_path(str(script), run_name="__main__")
                    provision.assert_called_once_with(profile, mathforge.root(), 2, image="fixture")
                    self.assertIn((mathforge.root(), "/mathforge-sdk"), container.call_args.args[1])
                    self.assertIn("MATHFORGE_SDK_ROOT=/mathforge-sdk", container.call_args.args[2])
                    provision.reset_mock()
                    container.reset_mock()

    def test_cache_hit_skips_source(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(
            mathforge, "container"
        ) as container, patch.object(mathforge, "run") as run:
            mathforge.provision_container("extended", Path(tmp), 2, image="sha256:fixture")
            run.assert_not_called()
            self.assertEqual(container.call_count, 1)
            self.assertIn("--cache-probe", container.call_args.args[2])
            self.assertFalse(container.call_args.kwargs["network"])

    def test_standalone_resolves_image_once(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(
            mathforge, "container_image", return_value="sha256:fixture"
        ) as resolve, patch.object(mathforge, "container") as container:
            mathforge.provision_container("extended", Path(tmp), 2)
            resolve.assert_called_once_with("extended")
            self.assertEqual(container.call_args.kwargs["image"], "sha256:fixture")

    def test_corruption_fails_closed(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(
            mathforge, "container", side_effect=subprocess.CalledProcessError(1, "probe")
        ), patch.object(mathforge, "run") as run:
            with self.assertRaises(subprocess.CalledProcessError):
                mathforge.provision_container("extended", Path(tmp), 2, image="sha256:fixture")
            run.assert_not_called()

    def test_missing_cache_acquires_source(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(
            mathforge, "container", side_effect=[subprocess.CalledProcessError(3, "probe"), None]
        ) as container, patch.object(mathforge, "run") as run:
            mathforge.provision_container("extended", Path(tmp), 2, image="sha256:fixture",
                                          flags="-O2 -fPIC", compiler="clang++")
            for call in container.call_args_list:
                self.assertIn("--flags=-O2 -fPIC", call.args[2])
                self.assertIn("--compiler=clang++", call.args[2])
            self.assertEqual(run.call_count, 3)
            self.assertEqual(container.call_count, 2)
            self.assertEqual([call.kwargs["image"] for call in container.call_args_list],
                             ["sha256:fixture", "sha256:fixture"])
            self.assertIn("--snapshot", container.call_args.args[2])
            self.assertFalse(container.call_args.kwargs["network"])

    def test_source_failure_prevents_build(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(
            mathforge, "container", side_effect=subprocess.CalledProcessError(3, "probe")
        ) as container, patch.object(
            mathforge, "run", side_effect=subprocess.CalledProcessError(128, "git")
        ):
            with self.assertRaises(subprocess.CalledProcessError):
                mathforge.provision_container("extended", Path(tmp), 2, image="sha256:fixture")
            self.assertEqual(container.call_count, 1)


if __name__ == "__main__":
    unittest.main()

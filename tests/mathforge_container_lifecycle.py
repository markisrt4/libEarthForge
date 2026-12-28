# SPDX-License-Identifier: MIT
"""Container orchestration regressions without Docker or network access."""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts/sdk"))
import mathforge


class ContainerCache(unittest.TestCase):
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
            mathforge.provision_container("extended", Path(tmp), 2, image="sha256:fixture")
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

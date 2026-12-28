# SPDX-License-Identifier: MIT
"""Reviewed osgEarth patch verification, isolated from the OSG recipe."""

import os
import subprocess
import tempfile
from pathlib import Path

from globe import HERE, output, run


def prepare_patch(src, git, modified):
    with tempfile.TemporaryDirectory() as tmp:
        env = dict(os.environ, GIT_INDEX_FILE=str(Path(tmp) / "index"))
        run(*git, "read-tree", "HEAD", env=env)
        run(*git, "apply", "--cached", HERE / "osgearth.patch", env=env)
        files = set(output(*git, "diff", "--cached", "--name-only", env=env).splitlines())
        if modified - files or output(*git, "diff", "--summary", "HEAD"):
            raise ValueError("Unrecognized osgEarth source changes")
        pending = {}
        for rel in files:
            path = src / rel
            expected = subprocess.check_output([*git, "show", ":" + rel], env=env)
            if path.read_bytes() != expected:
                if rel in modified:
                    raise ValueError(f"Expected reviewed osgEarth patch at {rel}")
                pending[path] = expected
        for path, data in pending.items():
            path.write_bytes(data)

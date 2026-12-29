#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Run maintainer workloads with the same image, ABI and SDK store as provisioning."""

import argparse
import os
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sdk import LAYOUT, REPO, ROOT, container, container_image, run
sys.path.insert(0, str(Path(__file__).resolve().parent / "sdk"))
from mathforge import provision_container, root as mathforge_root

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument(
    "job", choices=["quality", "parity", "core", "extended", "release", "asan", "ubsan", "package"]
)
parser.add_argument("--backend", choices=list(LAYOUT))
args = parser.parse_args()
if args.job == "package" and args.backend not in ("maplibre", "osgearth", "cesium"):
    parser.error("Select a viewer backend for packaging")
build = REPO / "build"
build.mkdir(exist_ok=True)
if build.is_symlink():
    parser.error("Unsafe build directory")
mounts = [(build, "/workspace/build")]
reference = build / "orc-reference"
if reference.is_symlink():
    parser.error("Unsafe ORC reference directory")
if args.job == "parity":
    if not reference.is_dir():
        parser.error("Parity requires a local build/orc-reference checkout")
    mounts.append((reference, "/workspace/build/orc-reference"))
env = ["env", "EARTHFORGE_CI_OPTIONAL=1"]
if args.backend:
    run(REPO / "scripts/earthforge-sdk", "--" + args.backend)
    env += [
        "EARTHFORGE_CI_VECTOR_PACK=1",
        "EARTHFORGE_SDK_ROOT=/sdk",
        "EARTHFORGE_CI_NATIVE=" + args.backend,
    ]
    mounts.append((ROOT, "/sdk"))
profile = args.backend or "extended"
image = container_image(profile)
store = mathforge_root()
provision_container(profile, store, 2, image=image)
mounts.append((store, "/mathforge-sdk"))
env.append("MATHFORGE_SDK_ROOT=/mathforge-sdk")
if args.job == "quality":
    cmd = ["forge-ci", "validate"]
elif args.job == "package":
    if os.getenv("EARTHFORGE_BUILD_JOBS"):
        env.append("EARTHFORGE_BUILD_JOBS=" + os.environ["EARTHFORGE_BUILD_JOBS"])
    cmd = ["bash", "scripts/package-viewer.sh", args.backend]
else:
    preset = "mathforge" if args.job == "parity" else args.job
    source = (
        "-DEARTHFORGE_ORC_SOURCE=/workspace/build/orc-reference" if args.job == "parity" else ""
    )
    target = "--target orc_motion_parity_test" if args.job == "parity" else ""
    selection = "-R '^orc_motion_parity[.]'" if args.job == "parity" else ""
    cmd = [
        "bash",
        "-ec",
        f"""
        cmake --fresh --preset {preset} {source}
        cmake --build --preset {preset} --parallel 2 {target}
        ctest --preset {preset} --no-tests=error {selection}
    """,
    ]
# A previous local parity checkout would otherwise be exposed by the writable build mount.
if args.job != "parity" and reference.is_dir():
    with tempfile.TemporaryDirectory(prefix="earthforge-empty-") as empty:
        mounts.append((Path(empty), "/workspace/build/orc-reference"))
        container(profile, mounts, env + cmd, network=False, image=image)
else:
    container(profile, mounts, env + cmd, network=False, image=image)

# SPDX-License-Identifier: MIT
"""Build compatibility only. Never use this fingerprint to authenticate an SDK."""

import hashlib
import json
from collections.abc import Callable
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import ClassVar, TypeVar

import globe


@dataclass(frozen=True)
class BuildContract:
    """Resolved producer inputs. Flag order within each tool is significant."""

    VERSION: ClassVar[int] = 1
    backend: str
    platform: str
    arch: str
    producer: str
    cpu_profile: str
    compiler: dict[str, str]
    abi: dict[str, str]
    flags: dict[str, list[str]]
    revisions: dict[str, str]
    dependencies: dict[str, str]
    patches: dict[str, str]
    recipe_revisions: dict[str, int]

    def payload(self) -> dict[str, object]:
        """Return an independent snapshot with its compatibility contract version."""
        if self.cpu_profile != "portable" and not (
            self.cpu_profile == "arm64-lse"
            and self.arch == "arm64"
            and self.producer == "native"
            and self.backend in globe.UPSTREAM
        ):
            raise ValueError("Unsupported SDK CPU profile")
        if not all(
            (
                self.backend,
                self.platform,
                self.arch,
                self.producer,
                self.compiler,
                self.abi,
                self.revisions,
                self.recipe_revisions,
            )
        ):
            raise ValueError("Missing SDK build inputs")
        if any(type(value) is not int or value < 1 for value in self.recipe_revisions.values()):
            raise ValueError("Expected positive recipe revisions")
        return {"contract_version": self.VERSION, **asdict(self)}

    def fingerprint(self) -> str:
        """Hash canonical JSON without consulting the host or SDK store."""
        data = json.dumps(self.payload(), sort_keys=True, separators=(",", ":"), allow_nan=False)
        return hashlib.sha256(data.encode("utf-8")).hexdigest()


# Bump only affected recipes when build logic changes outside declared inputs.
# Keys describe the build recipe, independent of the machine running the driver.
RECIPES = {
    ("native", "openscenegraph"): 1,
    ("native", "osgearth"): 1,
    ("native", "maplibre"): 1,
    ("container", "maplibre"): 1,
    ("container", "osgearth"): 1,
    ("container", "cesium"): 1,
}
GLOBE_REVISION = 1
TERMUX_MAPLIBRE_REVISION = 1


_T = TypeVar("_T")


def _with_pins(values: dict[str, _T], **pins: _T) -> dict[str, _T]:
    for key, value in pins.items():
        if key in values and values[key] != value:
            raise ValueError(f"Conflicting SDK input: {key}")
    return values | pins


def graphics_contract(
    backend: str,
    *,
    platform: str,
    arch: str,
    producer: str,
    cpu_profile: str,
    lock: dict[str, str],
    digest: Callable[[Path], str],
    compiler: dict[str, str],
    abi: dict[str, str],
    flags: dict[str, list[str]],
    dependencies: dict[str, str],
) -> BuildContract:
    """Select graphics recipe inputs alongside producer-resolved toolchain and libraries."""
    if (producer, backend) not in RECIPES or platform not in ("linux", "android"):
        raise ValueError("Unsupported graphics SDK producer")
    if arch not in ("arm64", "amd64") or (
        platform == "android" and (arch != "arm64" or producer != "native")
    ):
        raise ValueError("Unsupported graphics SDK target")

    revisions = {backend: lock[backend.upper() + "_REV"]}
    recipes = {backend: RECIPES[producer, backend]}
    patches = {}
    if producer == "container":
        dependencies = _with_pins(
            dependencies, base=lock["NATIVE_BASE"], snapshot=lock["NATIVE_SNAPSHOT"]
        )
        compiler = _with_pins(compiler, gcc=lock["NATIVE_GCC_VERSION"])
        abi = _with_pins(abi, glibc=lock["NATIVE_GLIBC"])
        if backend == "cesium":
            revisions["vcpkg"] = lock["VCPKG_REV"]
    elif backend in globe.UPSTREAM:
        if backend == "osgearth" and not dependencies.get("openscenegraph"):
            raise ValueError("Missing OpenSceneGraph compatibility fingerprint")
        recipes["globe"] = GLOBE_REVISION
        patch = backend + ".patch"
        patches[patch] = digest(globe.HERE / patch)
        flags = _with_pins(flags, globe_configuration=list(globe.CONFIGURATION))
        if cpu_profile == "arm64-lse":
            for tool in ("CFLAGS", "CXXFLAGS"):
                flags[tool] = [*flags.get(tool, []), "-march=armv8-a+lse"]
                globe.check_lse_flags(flags[tool])
    elif platform == "android":
        recipes = {"termux-maplibre": TERMUX_MAPLIBRE_REVISION}
        patches["termux-thread.patch"] = digest(globe.HERE / "termux-thread.patch")

    contract = BuildContract(
        backend=backend,
        platform=platform,
        arch=arch,
        producer=producer,
        cpu_profile=cpu_profile,
        compiler=compiler,
        abi=abi,
        flags=flags,
        revisions=revisions,
        dependencies=dependencies,
        patches=patches,
        recipe_revisions=recipes,
    )
    contract.payload()
    return contract

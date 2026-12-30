# SPDX-License-Identifier: MIT
"""Build compatibility only. Never use this fingerprint to authenticate an SDK."""

import hashlib
import json
from dataclasses import asdict, dataclass
from typing import ClassVar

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

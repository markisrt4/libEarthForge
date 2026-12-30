# SPDX-License-Identifier: MIT
"""Producer evidence for inclusion in the existing SDK manifest."""

import subprocess
from collections.abc import Callable, Iterable
from dataclasses import dataclass
from pathlib import Path
from typing import Any

from compatibility import BuildContract


@dataclass(frozen=True)
class Producer:
    """Snapshot the checkout that supplies the build scripts."""

    revision: str | None
    dirty: bool | None
    sources: tuple[tuple[str, str], ...]

    @classmethod
    def capture(cls, root: Path, paths: Iterable[str], digest: Callable[[Path], str]) -> "Producer":
        sources = tuple((name, digest(root / name)) for name in sorted(set(paths)))
        if not sources:
            raise ValueError("Missing producer sources")
        if not (root / ".git").exists():
            return cls(None, None, sources)
        git = ["git", "--no-optional-locks", "-C", str(root)]
        revision = subprocess.check_output(
            [*git, "rev-parse", "--verify", "HEAD"], text=True
        ).strip()
        status = subprocess.check_output(
            [*git, "status", "--porcelain=v1", "--untracked-files=normal"]
        )
        return cls(revision, bool(status), sources)

    def record(
        self, contract: BuildContract, environment: dict[str, str], tools: dict[str, str]
    ) -> dict[str, Any]:
        """Detach all recorded values from mutable producer inputs."""
        return {
            "provenance_version": 1,
            "revision": self.revision,
            "dirty": self.dirty,
            "sources": dict(self.sources),
            "environment": {
                **environment,
                "platform": contract.platform,
                "arch": contract.arch,
                "producer": contract.producer,
                "cpu_profile": contract.cpu_profile,
            },
            "toolchain": {
                "compiler": dict(contract.compiler),
                "abi": dict(contract.abi),
                "tools": dict(tools),
            },
            "recipe_revisions": dict(contract.recipe_revisions),
            "compatibility": {"version": contract.VERSION, "fingerprint": contract.fingerprint()},
        }

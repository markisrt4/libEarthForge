"""Launcher location resolution without live GPS or rendering."""

import importlib.util
import json
import subprocess
from pathlib import Path
from unittest.mock import patch

import pytest

SPEC = importlib.util.spec_from_file_location(
    "earthforge_launcher", Path(__file__).resolve().parents[2] / "scripts/runEarthForgeUi.py"
)
assert SPEC is not None and SPEC.loader is not None
launcher = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(launcher)


def test_legacy_arguments() -> None:
    assert launcher.resolve_location(["--zoom", "12"]) == ["--zoom", "12"]


def test_manual_override() -> None:
    with patch.object(launcher.subprocess, "run") as run:
        args = launcher.resolve_location(["--auto-location", "--latitude", "42",
                                          "--longitude", "-83"])
    run.assert_not_called()
    assert args == ["--latitude", "42", "--longitude", "-83", "--relative-scenario"]


def test_partial_override() -> None:
    with pytest.raises(ValueError):
        launcher.resolve_location(["--auto-location", "--latitude", "42"])


@pytest.mark.parametrize("scenario", [[], ["--scenario", "recorded.scenario"]])
def test_qualified_fix(scenario: list[str]) -> None:
    response = subprocess.CompletedProcess([], 0, json.dumps({
        "status": "qualified", "latitude_deg": 42.0, "longitude_deg": -83.0,
    }), "")
    with patch.object(launcher.subprocess, "run", return_value=response):
        args = launcher.resolve_location(["--auto-location", *scenario])
    assert args[:len(scenario)] == scenario
    assert args[len(scenario):len(scenario)+4] == ["--latitude", "42.0", "--longitude", "-83.0"]
    assert ("--relative-scenario" in args) == (not scenario)


def test_unavailable_fix() -> None:
    with (
        patch.object(launcher.subprocess, "run", side_effect=FileNotFoundError),
        pytest.raises(ValueError, match="unavailable"),
    ):
        launcher.resolve_location(["--auto-location"])


@pytest.mark.parametrize("latitude", [86, True, float("nan")])
def test_invalid_fix(latitude: object) -> None:
    response = subprocess.CompletedProcess([], 0, json.dumps({
        "status": "qualified", "latitude_deg": latitude, "longitude_deg": -83,
    }), "")
    with (
        patch.object(launcher.subprocess, "run", return_value=response),
        pytest.raises(ValueError),
    ):
        launcher.resolve_location(["--auto-location"])

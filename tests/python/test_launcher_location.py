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


@pytest.mark.parametrize("scenario", [[], ["--scenario", "recorded.scenario"], ["--explore"], ["--relative-scenario"]])
def test_qualified_fix(scenario: list[str]) -> None:
    response = subprocess.CompletedProcess([], 0, json.dumps({
        "status": "qualified", "latitude_deg": 42.0, "longitude_deg": -83.0,
    }), "")
    with patch.object(launcher.subprocess, "run", return_value=response):
        args = launcher.resolve_location(["--auto-location", *scenario])
    assert args[:len(scenario)] == scenario
    assert args[len(scenario):len(scenario)+4] == ["--latitude", "42.0", "--longitude", "-83.0"]
    assert args.count("--relative-scenario") == int(not scenario or "--relative-scenario" in scenario)


@pytest.mark.parametrize("error", [
    FileNotFoundError(),
    subprocess.CalledProcessError(1, ["forge-platform"]),
    subprocess.TimeoutExpired(["forge-platform"], 8),
])
@pytest.mark.parametrize("mode", [[], ["--scenario", "recorded.scenario"], ["--explore"]])
def test_unavailable_fix(error: Exception, mode: list[str], capsys: pytest.CaptureFixture[str]) -> None:
    with patch.object(launcher.subprocess, "run", side_effect=error):
        args = launcher.resolve_location(["--auto-location", "--zoom", "12", *mode])
    assert args == ["--zoom", "12", *mode]
    assert "default viewpoint" in capsys.readouterr().err


@pytest.mark.parametrize("stdout", [
    "invalid JSON",
    "[]",
    '{"status":"qualified"}',
    '{"status":"unqualified","latitude_deg":42,"longitude_deg":-83}',
    *[json.dumps({"status": "qualified", "latitude_deg": lat, "longitude_deg": lon})
      for lat, lon in [(86, 0), (0, -181), (True, 0), (0, "1"), (float("nan"), 0),
                       (0, float("inf")), (10**400, 0)]],
])
def test_invalid_fix(stdout: str, capsys: pytest.CaptureFixture[str]) -> None:
    response = subprocess.CompletedProcess([], 0, stdout, "")
    with patch.object(launcher.subprocess, "run", return_value=response):
        args = launcher.resolve_location(["--maplibre", "--auto-location", "--relative-scenario"])
    assert args == ["--maplibre"]
    diagnostic = capsys.readouterr().err
    assert "skipping --relative-scenario" in diagnostic
    assert "default viewpoint" in diagnostic
    assert stdout not in diagnostic


@pytest.mark.parametrize("backend", [[], ["--maplibre"]])
def test_fallback_launch(backend: list[str]) -> None:
    with (
        patch.dict(launcher.os.environ, {}, clear=True),
        patch.object(launcher.sys, "argv", ["viewer", *backend, "--auto-location"]),
        patch.object(launcher.subprocess, "run", side_effect=FileNotFoundError),
        patch.object(launcher.subprocess, "Popen") as viewer,
        patch.object(launcher.signal, "signal"),
        patch.object(launcher.signal, "alarm"),
    ):
        viewer.return_value.wait.return_value = 0
        assert launcher.main() == 0
    command = viewer.call_args.args[0]
    assert not {"--auto-location", "--latitude", "--longitude", "--relative-scenario"}.intersection(command)
    if backend:
        assert Path(command[command.index("--scenario") + 1]).name == "detroit.scenario"
    else:
        assert "--scenario" not in command

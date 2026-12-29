"""Exercise launch and cleanup without a display, SDK or child processes."""

import importlib.util
import io
from pathlib import Path
import signal
from unittest.mock import Mock

import pytest

SPEC = importlib.util.spec_from_file_location(
    "launcher", Path(__file__).resolve().parents[1] / "scripts/run_earthforge_ui.py"
)
launcher = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(launcher)


@pytest.fixture
def launch(monkeypatch):
    for key in ("PREFIX", "TERMUX_VERSION", "DISPLAY", "EARTHFORGE_FOREGROUND_X11",
                "EARTHFORGE_SCENARIO", "EARTHFORGE_MAP_PACK", "MESA_LOADER_DRIVER_OVERRIDE"):
        monkeypatch.delenv(key, raising=False)
    child = Mock(pid=654, returncode=None)
    child.stdout = io.StringIO("EarthForge startup first_present_ms=10\n")
    child.poll.return_value = None

    def wait():
        child.returncode = 0
        return 0

    child.wait.side_effect = wait
    start = Mock(return_value=child)
    activity = Mock()
    kill = Mock()
    monkeypatch.setattr(launcher.shutil, "which", lambda _: None)
    monkeypatch.setattr(launcher.subprocess, "Popen", start)
    monkeypatch.setattr(launcher.subprocess, "run", activity)
    monkeypatch.setattr(launcher.os, "killpg", kill)
    monkeypatch.setattr(launcher.signal, "alarm", Mock())
    monkeypatch.setattr(launcher.sys, "argv", ["launcher", "--native-roads"])
    return start, activity, kill


@pytest.mark.parametrize("termux,foreground", [(False, True), (True, False), (True, True)])
def test_platform_launch(launch, monkeypatch, termux, foreground):
    start, activity, kill = launch
    if termux:
        monkeypatch.setenv("TERMUX_VERSION", "test")
    if not foreground:
        monkeypatch.setenv("EARTHFORGE_FOREGROUND_X11", "0")
    monkeypatch.setenv("EARTHFORGE_ASSET_ROOT", "/example/root with spaces")
    monkeypatch.setenv("EARTHFORGE_WIDTH", "800")
    launcher.sys.argv.extend(["--width", "960"])
    assert launcher.main() == 0
    env = start.call_args.kwargs["env"]
    assert env["EARTHFORGE_ASSET_ROOT"] == "/example/root with spaces"
    assert env["EARTHFORGE_WIDTH"] == "800"
    assert start.call_args.args[0][-2:] == ["--width", "960"]
    assert ("DISPLAY" in env) == termux
    assert activity.called == (termux and foreground)
    assert start.return_value.wait.called
    kill.assert_not_called()


def test_linux_maplibre(launch, monkeypatch):
    start, activity, _ = launch
    monkeypatch.setattr(launcher.sys, "argv", ["launcher", "--maplibre"])
    assert launcher.main() == 0
    assert "viewer-maplibre" in start.call_args.args[0][0]
    assert "MESA_LOADER_DRIVER_OVERRIDE" not in start.call_args.kwargs["env"]
    activity.assert_not_called()


@pytest.mark.parametrize("signum", [signal.SIGINT, signal.SIGTERM, signal.SIGHUP])
def test_interrupt_reaps_viewer(launch, signum):
    start, activity, kill = launch

    def interrupt():
        signal.getsignal(signum)(signum, None)
        yield "EarthForge startup first_present_ms=10\n"

    start.return_value.stdout = interrupt()
    assert launcher.main() == 128 + signum
    kill.assert_called_once_with(654, signum)
    assert start.return_value.wait.called
    activity.assert_not_called()


@pytest.mark.parametrize("name", ["runEarthForgeUi.py", "earthforge-ui"])
def test_compatibility_entry_points(name):
    implementation = Path(launcher.__file__)
    alias = implementation.with_name(name)
    assert alias.is_symlink()
    assert alias.resolve(strict=True) == implementation


def test_relative_assets_and_scenario(launch, monkeypatch, tmp_path):
    start, _, _ = launch
    monkeypatch.chdir(tmp_path)
    monkeypatch.setenv("EARTHFORGE_MAP_PACK", "map pack")
    monkeypatch.setenv("EARTHFORGE_SCENARIO", "trip.scenario")
    monkeypatch.setattr(launcher.sys, "argv", ["launcher", "--maplibre"])
    assert launcher.main() == 0
    command = start.call_args.args[0]
    assert start.call_args.kwargs["cwd"] == Path(launcher.__file__).parents[1]
    assert start.call_args.kwargs["env"]["EARTHFORGE_MAP_PACK"] == str(tmp_path / "map pack")
    assert command[command.index("--scenario") + 1] == str(tmp_path / "trip.scenario")
    assert "--installed-map-pack" in command
    launcher.sys.argv.extend(["--scenario", "manual", "--map-pack", "chosen"])
    assert launcher.main() == 0
    command = start.call_args.args[0]
    assert command.count("--scenario") == 1
    assert command[-4:] == ["--scenario", str(tmp_path / "manual"), "--map-pack", str(tmp_path / "chosen")]


def test_osgearth_explicit_paths(launch, monkeypatch, tmp_path):
    start, _, _ = launch
    monkeypatch.chdir(tmp_path)
    launcher.sys.argv.extend(["--asset-root", "assets", "--road-archive", "roads.mbtiles"])
    assert launcher.main() == 0
    command = start.call_args.args[0]
    assert command[1].endswith("/scripts/earthforge-sdk")
    assert command[-4:] == [
        "--asset-root", str(tmp_path / "assets"), "--road-archive", str(tmp_path / "roads.mbtiles")
    ]

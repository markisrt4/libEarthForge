"""Exercise launch and cleanup without a display, SDK or child processes."""

import importlib.util
import io
from pathlib import Path
import signal
from unittest.mock import Mock

import pytest

SPEC = importlib.util.spec_from_file_location(
    "launcher", Path(__file__).resolve().parents[1] / "scripts/runEarthForgeUi.py"
)
launcher = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(launcher)


@pytest.fixture
def launch(monkeypatch):
    for key in ("PREFIX", "TERMUX_VERSION", "DISPLAY", "EARTHFORGE_FOREGROUND_X11",
                "MESA_LOADER_DRIVER_OVERRIDE"):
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


def test_interrupt_reaps_viewer(launch):
    start, activity, kill = launch

    def interrupt():
        signal.getsignal(signal.SIGINT)(signal.SIGINT, None)
        yield "EarthForge startup first_present_ms=10\n"

    start.return_value.stdout = interrupt()
    assert launcher.main() == 130
    kill.assert_called_once_with(654, signal.SIGINT)
    assert start.return_value.wait.called
    activity.assert_not_called()

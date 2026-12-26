"""Offline regression checks for published commands and dataset plans."""

import json
import os
import re
from pathlib import Path

from tools.asset_builder.builder import formats

HERE = Path(__file__).resolve().parent
SCRIPTS = HERE.parents[2] / "scripts"
CONTRACTS = json.loads((HERE / "public-contracts.json").read_text(encoding="utf-8"))


def test_command_paths():
    for name in CONTRACTS["commands"]:
        assert re.fullmatch(r"earthforge-[a-z0-9]+(-[a-z0-9]+)*", name)
        assert os.access(SCRIPTS / name, os.X_OK)
    for name in CONTRACTS["scripts"]:
        assert re.fullmatch(r"(setup|install|package|validate|run)(-[a-z0-9]+)+", name)
        assert os.access(SCRIPTS / f"{name}.sh", os.X_OK)


def test_output_identifiers():
    names = set(formats.OUTPUTS.values()) | {formats.OVERVIEW, formats.TERRAIN_INDEX}
    for name in names.difference(CONTRACTS["standard_formats"]):
        assert re.fullmatch(r"earthforge-([a-z]+-)+[1-9][0-9]*", name)
    for name in CONTRACTS["standard_formats"]:
        assert formats.canonical(name) == name

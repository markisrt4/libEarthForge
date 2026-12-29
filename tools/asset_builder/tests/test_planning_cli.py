import json
import subprocess
from pathlib import Path

CLI = Path(__file__).resolve().parents[1] / "earthforge-assets"
SPEC = Path(__file__).parent / "fixtures/boundaries.json"


def invoke(*args):
    return subprocess.check_output([CLI, *args], text=True)


def test_inspect_support():
    args = ("capabilities", "--kind", "terrain", "--format", "terrain-rgb")
    result = json.loads(invoke(*args, "--json"))
    assert result["maplibre"]["capabilities"][0]["support"] == "unverified"
    assert result["cesium"]["capabilities"][0]["support"] == "unsupported"
    assert "[unverified]" in invoke(*args, "--human")


def test_shared_cli_plan_and_existing_syntax(tmp_path):
    out = tmp_path / "published"
    before = json.loads(invoke("generate", SPEC, out, "--dry-run"))
    args = ("plan", SPEC, "--backend", "maplibre", "--backend", "cesium")
    result = invoke(*args)
    assert result == invoke("plan", SPEC, SPEC, "--backend", "cesium", "--backend", "maplibre")
    (row,) = json.loads(result)["required"]
    assert row["backends"] == ["cesium", "maplibre"]
    assert row["status"] == "missing"
    keys = json.loads(invoke("identities", SPEC))
    assert keys["derivative"] == row["derivative"]
    assert not list(tmp_path.iterdir())
    invoke("generate", SPEC, out)
    assert keys == json.loads(invoke("identities", out))
    reused = json.loads(invoke(*args, "--installed", out))["required"][0]
    assert reused["installed"]["manifest_id"] == before["id"]
    assert "reusable" in invoke(*args, "--installed", out, "--human")

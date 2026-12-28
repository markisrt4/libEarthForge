# SPDX-License-Identifier: MIT
"""Explicit native MathForge SDK provisioning; no graphics recipe changes."""
import argparse
import fcntl
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from sdk import LOCK, abi, compiler_version, inventory, digest, TERMUX, CXX

URL = "git@github.com:markisrt4/libMathForge.git"


def source_url():
    return os.environ.get("MATHFORGE_SOURCE") or URL


def root():
    data = Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local/share")
    if not data.is_absolute():
        data = Path.home() / ".local/share"
    return Path(os.environ.get("MATHFORGE_SDK_ROOT") or data / "mathforge").resolve()


def identity(compiler, flags):
    return dict(schema=1, version=LOCK["MATHFORGE_VERSION"],
                revision=LOCK["MATHFORGE_REV"], compiler=compiler_version(compiler),
                abi=abi(compiler, flags), standard="c++20", configuration="Release",
                flags=flags)


def verify(folder, expected):
    manifest = folder / "manifest.json"
    receipt = folder.with_suffix(".sha256")
    if folder.is_symlink() or manifest.is_symlink() or receipt.is_symlink():
        raise ValueError("Unsafe MathForge SDK paths")
    if digest(manifest) != receipt.read_text().strip():
        raise ValueError("MathForge manifest checksum mismatch")
    meta = json.loads(manifest.read_text())
    if meta["identity"] != expected or meta["files"] != inventory(folder):
        raise ValueError("MathForge SDK identity or content mismatch")
    if not list(folder.glob("lib*/**/MathForgeConfig.cmake")):
        raise ValueError("Missing MathForge CMake package")
    return folder


def run(*args):
    env = os.environ.copy()
    env["GIT_TERMINAL_PROMPT"] = "0"
    env.setdefault("GIT_SSH_COMMAND", "ssh -o BatchMode=yes")
    subprocess.run(args, check=True, stdout=sys.stderr, env=env)


def provision(folder, meta, compiler, jobs):
    store = root()
    work = store / "work" / folder.name
    work.mkdir(parents=True, exist_ok=True)
    source = work / "source"
    if not source.exists():
        run("git", "clone", "--no-checkout", source_url(), str(source))
    run("git", "-C", str(source), "remote", "set-url", "origin", source_url())
    run("git", "-C", str(source), "fetch", "origin", meta["revision"])
    run("git", "-C", str(source), "checkout", "--detach", meta["revision"])
    actual = subprocess.check_output(["git", "-C", str(source), "rev-parse", "HEAD"], text=True).strip()
    if actual != meta["revision"] or subprocess.check_output(
            ["git", "-C", str(source), "status", "--porcelain"], text=True).strip():
        raise ValueError("MathForge source revision or cleanliness mismatch")
    with tempfile.TemporaryDirectory(dir=folder.parent, prefix=".stage-") as temporary:
        stage = Path(temporary) / "payload"
        build = work / "build"
        run("cmake", "-S", str(source), "-B", str(build),
            "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_COMPILER=" + compiler,
            "-DCMAKE_CXX_FLAGS=" + meta["flags"],
            "-DCMAKE_POSITION_INDEPENDENT_CODE=ON", "-DBUILD_TESTING=OFF",
            "-DMATHFORGE_BUILD_PYTHON=OFF", "-DCMAKE_INSTALL_LIBDIR=lib")
        run("cmake", "--build", str(build), "--parallel", str(jobs))
        run("cmake", "--install", str(build), "--prefix", str(stage))
        if not list(stage.glob("lib/**/MathForgeConfig.cmake")):
            raise ValueError("Incomplete MathForge installation")
        manifest = stage / "manifest.json"
        manifest.write_text(json.dumps(dict(identity=meta, files=inventory(stage)),
                                       sort_keys=True, indent=2) + "\n")
        receipt = folder.with_suffix(".sha256")
        staged_receipt = Path(temporary) / "receipt"
        staged_receipt.write_text(digest(manifest) + "\n")
        stage.rename(folder)
        try:
            staged_receipt.rename(receipt)
            verify(folder, meta)
        except Exception:
            receipt.unlink(missing_ok=True)
            shutil.rmtree(folder)
            raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_mutually_exclusive_group()
    for action in ("verify", "paths", "dry-run"):
        actions.add_argument("--" + action, action="store_true")
    parser.add_argument("--native", action="store_true")
    parser.add_argument("--compiler", default=CXX)
    parser.add_argument("--flags", default=os.getenv("CXXFLAGS", ""))
    parser.add_argument("--jobs", type=int, default=2)
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    meta = identity(args.compiler, args.flags)
    key = hashlib.sha256(json.dumps(meta, sort_keys=True).encode()).hexdigest()
    folder = root() / "sdk" / meta["version"] / key
    if args.dry_run:
        print(folder)
        return
    if args.paths or args.verify:
        verify(folder, meta)
        print(folder if args.paths else "PASS MathForge SDK")
        return
    if not (TERMUX or args.native):
        parser.error("Linux native provisioning requires --native; container producer pending")
    folder.parent.mkdir(parents=True, exist_ok=True)
    with (folder.parent / (key + ".lock")).open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if folder.exists() or folder.with_suffix(".sha256").exists():
            verify(folder, meta)
        else:
            provision(folder, meta, args.compiler, args.jobs)
    print(folder)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        sys.exit(f"MathForge SDK: {error}")

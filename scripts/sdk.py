#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Content-checked Forge SDK directories. No package management on the host."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import tempfile

REPO = Path(__file__).resolve().parents[1]
LOCK = dict(line.split("=", 1) for line in (REPO / "dependencies.env").read_text().splitlines()
            if line and not line.startswith("#"))
LAYOUT = {"maplibre": ["source", "lib"], "osgearth": ["prefix"], "cesium": ["prefix", "deps"]}
sys.path.insert(0, str(REPO / "scripts/sdk"))
from host import ARCH, TERMUX, report, resources
ROOT = Path(os.environ.get("EARTHFORGE_SDK_ROOT") or REPO / ".sdk").resolve()
IMAGE = "development/containers/native/Containerfile"



def termux_version(compiler="clang++"):
    return subprocess.check_output([compiler, "--version"], text=True).splitlines()[0]



def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


OSG_REV = "a827840baf0786d72e11ac16d5338a4ee25779db"

def identity(name, legacy=False):
    if name == "openscenegraph":
        if not TERMUX:
            raise ValueError("OpenSceneGraph SDK provisioning currently targets Termux")
        files = ["scripts/sdk/termux-openscenegraph.sh", "cmake/sdk-probe/openscenegraph/CMakeLists.txt",
                 "cmake/sdk-probe/openscenegraph/main.cpp", "scripts/sdk.py"]
        recipe = hashlib.sha256("".join(digest(REPO / f) for f in files).encode()).hexdigest()
        return dict(schema=1, backend=name, revision=OSG_REV, arch=ARCH,
                    recipe=recipe, compiler=termux_version(), standard="c++17",
                    system="android", abi=abi("clang++"))
    files = ["dependencies.env", IMAGE, "scripts/sdk.py", "scripts/setup_host.sh", "scripts/native_sdk.sh",
             "scripts/setup_venv.sh", "scripts/install_forge_ci.sh", f"scripts/sdk/{name}.sh",
             "cmake/NativeSDK.cmake", "cmake/sdk-probe/CMakeLists.txt"]
    if TERMUX:
        if name != "maplibre":
            raise ValueError("Only MapLibre is supported on Termux")
        files += ["scripts/sdk/termux-maplibre.sh", "scripts/sdk/termux-thread.patch"]
        if legacy:
            # Only the reviewed pre-upgrade recipe is eligible for reuse.
            def previous(path):
                return subprocess.check_output(
                    ["git", "-C", str(REPO), "show", f"e2eb05665125e78abc8057875430de7efcf79aff:{path}"])

            old_lock = previous("dependencies.env")
            def native_lock(data):
                return [line for line in data.splitlines() if not line.startswith(b"FORGE_CI_")]

            if native_lock(old_lock) != native_lock((REPO / "dependencies.env").read_bytes()):
                raise ValueError("Legacy SDK native dependency pins changed")
            hashes = [hashlib.sha256(previous(f)).hexdigest()
                      if f in ("dependencies.env", "scripts/sdk.py") else digest(REPO / f)
                      for f in files]
        else:
            hashes = [hashlib.sha256(subprocess.check_output(["git", "-C", str(REPO), "show",
                      "4604fe04e111ab0db1b7bc901e4d81fb67474526:scripts/sdk.py"])).hexdigest()
                      if f == "scripts/sdk.py" else digest(REPO / f) for f in files]
        recipe = hashlib.sha256("".join(hashes).encode()).hexdigest()
        return dict(schema=1, backend=name, revision=LOCK["MAPLIBRE_REV"], arch=ARCH,
                    recipe=recipe, compiler=termux_version(), standard="c++20", system="android",
                    abi=abi("clang++"))
    recipe = hashlib.sha256("".join(digest(REPO / f) for f in files).encode()).hexdigest()
    return dict(schema=1, backend=name, revision=LOCK[name.upper() + "_REV"], arch=ARCH,
                base=LOCK["NATIVE_BASE"], snapshot=LOCK["NATIVE_SNAPSHOT"], recipe=recipe,
                compiler="gcc-" + LOCK["NATIVE_GCC"], standard="c++20", system="linux")


def key(name, legacy=False):
    meta = identity(name, legacy)
    return f"forge-v1-{name}-{meta['revision']}-{ARCH}-{meta['recipe'][:16]}"


def abi(compiler):
    result = subprocess.run([compiler, *json.loads(os.environ.get("FORGE_ABI_FLAGS", "[]")),
                             "-std=c++20", "-dM", "-E", "-x", "c++", "-"],
                            input="#include <string>\n", text=True, stdout=subprocess.PIPE, check=True)
    macros = {parts[1]: parts[2] for line in result.stdout.splitlines()
              if len(parts := line.split(maxsplit=2)) == 3}
    cpu = "__x86_64__" if ARCH == "amd64" else "__aarch64__"
    fields = [cpu, "__linux__", "__GLIBC__", "__GLIBC_MINOR__", "__SIZEOF_POINTER__",
              "_GLIBCXX_RELEASE", "_GLIBCXX_USE_CXX11_ABI", "__GXX_ABI_VERSION"]
    if TERMUX:
        fields = [cpu, "__linux__", "__ANDROID__", "__ANDROID_API__", "__SIZEOF_POINTER__",
                  "_LIBCPP_VERSION", "_LIBCPP_ABI_VERSION", "__clang_major__", "__clang_minor__"]
        if any(k not in macros for k in fields):
            raise ValueError("Expected Android Clang/libc++ ABI")
        return {k: macros[k] for k in fields}
    if "_GLIBCXX_DEBUG" in macros or any(k not in macros for k in fields):
        raise ValueError("Unsupported C++ runtime or target")
    # GCC and Clang use different __GXX_ABI_VERSION numbers for the Itanium ABI.
    return {k: macros[k] for k in fields if k != "__GXX_ABI_VERSION"}


def inventory(folder):
    result = {}
    for item in sorted(folder.rglob("*")):
        rel = item.relative_to(folder).as_posix()
        if item.is_symlink():
            target = os.readlink(item)
            if Path(target).is_absolute() or not item.resolve(strict=True).is_relative_to(folder):
                raise ValueError(f"Non-relocatable link: {rel}")
            result[rel] = "link:" + target
        elif item.is_file():
            if rel != "manifest.json":
                result[rel] = digest(item)
        elif not item.is_dir():
            raise ValueError(f"Unexpected artifact entry: {rel}")
    return result


def verify(name, folder, expected, compiler=None):
    manifest = folder / "manifest.json"
    if folder.is_symlink() or manifest.is_symlink() or not manifest.is_file():
        raise ValueError(f"Missing or unsafe manifest for {name}")
    if digest(manifest) != expected:
        raise ValueError(f"{name} manifest SHA-256 mismatch")
    meta = json.loads(manifest.read_text())
    if meta["identity"] != identity(name):
        if not TERMUX or name != "maplibre" or meta["identity"] != identity(name, legacy=True):
            raise ValueError(f"{name} revision, platform or recipe mismatch")
    cpu = "__x86_64__" if ARCH == "amd64" else "__aarch64__"
    major, minor = LOCK["NATIVE_GLIBC"].split(".")
    required = {cpu: "1", "__linux__": "1", "__GLIBC__": major, "__GLIBC_MINOR__": minor,
                "__SIZEOF_POINTER__": "8", "_GLIBCXX_RELEASE": LOCK["NATIVE_GCC"],
                "_GLIBCXX_USE_CXX11_ABI": "1"}
    if TERMUX:
        if meta["abi"] != abi("clang++") or meta["version"] != termux_version() or meta["image"] != "termux":
            raise ValueError("Termux producer ABI mismatch")
    elif (meta["abi"] != required or meta["version"] != LOCK["NATIVE_GCC_VERSION"] or
            not re.fullmatch(r"(sha256:)?[0-9a-f]{64}", meta["image"])):
        raise ValueError(f"{name} producer toolchain or ABI mismatch")
    if compiler and meta["abi"] != abi(compiler):
        raise ValueError(f"{name} consumer ABI mismatch")
    if not meta["files"] or inventory(folder) != meta["files"]:
        raise ValueError(f"{name} SDK content mismatch")
    for path in LAYOUT[name]:
        if not (folder / path).is_dir():
            raise ValueError(f"Missing SDK component {path}")


def run(*args, **kwargs):
    subprocess.run(args, check=True, **kwargs)


def workspace(name, image):
    """Isolate mutable compilation state by recipe and actual builder image."""
    image_key = hashlib.sha256(image.encode()).hexdigest()
    if name == "openscenegraph" and TERMUX:
        # Mutable build state is separate from the sealed recipe identity.
        meta = identity(name)
        inputs = {k: meta[k] for k in ("revision", "arch", "compiler", "standard", "abi")}
        build_key = hashlib.sha256(json.dumps(inputs, sort_keys=True).encode()).hexdigest()
        return ROOT / "work" / ("openscenegraph-" + build_key) / image_key
    return ROOT / "work" / key(name) / image_key


def container(profile, mounts, command, network=True, persistent=False):
    engine = os.environ.get("CONTAINER_ENGINE", "docker")
    if engine not in ("docker", "podman"):
        raise ValueError("Select docker or podman")
    tag = f"localhost/forge-native:{profile}-{ARCH}"
    # Limit build context to bootstrap inputs. Never send .git, datasets or SDK caches.
    with tempfile.TemporaryDirectory() as tmp:
        for file in (IMAGE, "dependencies.env", "scripts/setup_host.sh",
                     "scripts/setup_venv.sh", "scripts/install_forge_ci.sh"):
            dest = Path(tmp) / file
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(REPO / file, dest)
            dest.chmod(0o755)
        args = ["--build-arg", f"PROFILE={profile}"]
        for field in ("NATIVE_BASE", "NATIVE_SNAPSHOT", "NATIVE_GCC"):
            args.extend(["--build-arg", f"{field}={LOCK[field]}"])
        record = Path(tmp) / "image-id"
        run(engine, "build", "--iidfile", record, "-t", tag, "-f", Path(tmp) / IMAGE, *args, tmp)
        image = record.read_text().strip()
    args = [engine, "run", "--rm", "--cap-drop=ALL", "--security-opt=no-new-privileges",
            "--user", f"{os.getuid()}:{os.getgid()}", "-e", "HOME=/tmp",
            "-e", "BUILD_JOBS=" + os.getenv("BUILD_JOBS", "2"), "-e", "FORGE_IMAGE_ID=" + image,
            "-v", f"{REPO}:/workspace:ro"]
    if engine == "podman":
        args.append("--userns=keep-id")
    if not network:
        args.extend(["--network=none", "--read-only", "--tmpfs", "/tmp:rw,nosuid,nodev"])
    if persistent:
        work = workspace(profile, image)
        work.mkdir(parents=True, exist_ok=True)
        mounts = [*mounts, (work, "/native-work")]
        args.extend(["-e", "FORGE_NATIVE_WORK=/native-work"])
    for path, dest in mounts:
        mode = "rw" if dest in ("/workspace/build", "/out", "/native-work") else "ro"
        args.extend(["-v", f"{path}:{dest}:{mode}"])
    run(*args, image, *command)


def seal(name):
    folder = Path("/out")
    compiler = os.environ["CXX"]
    meta = dict(identity=identity(name), abi=abi(compiler), files=inventory(folder),
                image=os.environ["FORGE_IMAGE_ID"],
                version=subprocess.check_output([compiler, "-dumpfullversion"], text=True).strip())
    manifest = folder / "manifest.json"
    manifest.write_text(json.dumps(meta, sort_keys=True, indent=2) + "\n")
    verify(name, folder, digest(manifest), compiler)


def process(name, args):
    folder = ROOT / key(name)
    receipt = ROOT / (key(name) + ".sha256")
    if TERMUX and name == "maplibre" and not any((args.clean, args.source, args.seal, args.probe)):
        if not folder.exists() and not receipt.exists():
            try:
                legacy_key = key(name, legacy=True)
            except (ValueError, OSError, subprocess.CalledProcessError):
                legacy_key = None
            if legacy_key:
                legacy_folder = ROOT / legacy_key
                legacy_receipt = ROOT / (legacy_key + ".sha256")
                if legacy_folder.exists() and legacy_receipt.is_file():
                    folder, receipt = legacy_folder, legacy_receipt
    if args.seal:
        if os.getenv("FORGE_BUILD_STAGE") != "/out":
            raise ValueError("Sealing requires the build stage")
        seal(name)
        return
    if args.dry_run:
        print("clean" if args.clean else "import" if args.source else
              "verify" if folder.exists() or args.verify or args.status else "build", folder)
        return
    if args.clean:
        if not args.confirm or folder.is_symlink() or receipt.is_symlink():
            raise ValueError("Cleanup requires --confirm and real paths")
        if folder.exists():
            if not (folder / "manifest.json").is_file():
                raise ValueError("Refusing to remove an unmanaged directory")
            shutil.rmtree(folder)
        receipt.unlink(missing_ok=True)
        return
    if args.probe:
        if os.getenv("FORGE_BUILD_STAGE") != "/out":
            raise ValueError("Probe is restricted to the SDK build stage")
        folder = Path("/out")
        expected = digest(folder / "manifest.json")
    elif receipt.exists() or folder.exists() or args.verify or args.status or args.paths or args.export:
        if receipt.is_symlink() or not receipt.is_file():
            raise ValueError(f"{name} absent or incomplete: {folder.name}")
        expected = receipt.read_text().strip()
    else:
        ROOT.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT) as tmp:
            stage = Path(tmp) / "payload"
            if args.source:
                verify(name, args.source.resolve(), args.sha256)
                shutil.copytree(args.source, stage, symlinks=True)
                expected = args.sha256
            elif TERMUX:
                stage.mkdir()
                work = workspace(name, "termux")
                if args.adopt_workspace:
                    work = args.adopt_workspace.resolve(strict=True)
                    if not work.is_relative_to(ROOT / "work") or not (work / "build/CMakeCache.txt").is_file():
                        raise ValueError("Adoption requires an existing managed build workspace")
                    source = work / "source"
                    if subprocess.check_output(["git", "-C", str(source), "rev-parse", "HEAD"], text=True).strip() != OSG_REV:
                        raise ValueError("Adopted source revision mismatch")
                    cache = (work / "build/CMakeCache.txt").read_text()
                    if f"CMAKE_HOME_DIRECTORY:INTERNAL={source}" not in cache.splitlines():
                        raise ValueError("Adopted CMake source directory mismatch")
                work.mkdir(parents=True, exist_ok=True)
                env = dict(os.environ, FORGE_BUILD_STAGE=str(stage), FORGE_NATIVE_WORK=str(work))
                if args.adopt_workspace:
                    env["FORGE_ADOPT_WORKSPACE"] = "1"
                import fcntl
                with (work / ".build.lock").open("a") as work_lock:
                    fcntl.flock(work_lock, fcntl.LOCK_EX)
                    run("bash", REPO / f"scripts/sdk/termux-{name}.sh", env=env)
                meta = dict(identity=identity(name), abi=abi("clang++"), files=inventory(stage),
                            image="termux", version=termux_version())
                manifest = stage / "manifest.json"
                manifest.write_text(json.dumps(meta, sort_keys=True, indent=2) + "\n")
                expected = digest(manifest)
                verify(name, stage, expected, "clang++")
                run("cmake", "-S", REPO / ("cmake/sdk-probe/openscenegraph" if name == "openscenegraph" else "cmake/sdk-probe"), "-B", Path(tmp) / "probe",
                    "-G", "Ninja", "-DBACKEND=maplibre", "-DCMAKE_BUILD_TYPE=Release",
                    "-DCMAKE_CXX_COMPILER=clang++", env=dict(env, EARTHFORGE_TERMUX_PROBE=str(stage)))
                if name == "openscenegraph":
                    run("cmake", "--build", Path(tmp) / "probe", "--parallel", "1", env=env)
            else:
                stage.mkdir()
                container(name, [(stage, "/out")], ["bash", "-ec", f"""
                    export FORGE_BUILD_STAGE=/out
                    bash scripts/sdk/{name}.sh
                    python3 -I scripts/sdk.py --{name} --seal
                    cmake -S cmake/sdk-probe -B /tmp/probe -G Ninja -DBACKEND={name} -DCMAKE_BUILD_TYPE=Release
                """], persistent=True)
                expected = digest(stage / "manifest.json")
            verify(name, stage, expected)
            stage.rename(folder)
            pin = Path(tmp) / "pin"
            pin.write_text(expected + "\n")
            pin.replace(receipt)
    if args.sha256 and args.sha256 != expected:
        raise ValueError("Active SDK differs from requested pin")
    verify(name, folder, expected, args.compiler)
    if args.export:
        destination = args.export.resolve()
        if destination.is_relative_to(folder):
            raise ValueError("Export destination inside SDK")
        shutil.copytree(folder, destination, symlinks=True)
        verify(name, destination, expected)
    if args.paths or args.probe:
        print(";".join(str(folder / sub) for sub in LAYOUT[name]))
    else:
        print(f"{folder} SHA256(manifest)={expected}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    if TERMUX:
        LAYOUT["openscenegraph"] = ["prefix"]
    for name in LAYOUT:
        parser.add_argument("--" + name, action="store_true")
    parser.add_argument("--doctor", action="store_true")
    parser.add_argument("--jobs", type=int)
    parser.add_argument("--all", action="store_true")
    actions = parser.add_mutually_exclusive_group()
    for action in ("status", "verify", "clean", "paths", "probe", "seal"):
        actions.add_argument("--" + action, action="store_true",
                             help=argparse.SUPPRESS if action in ("paths","probe","seal") else None)
    actions.add_argument("--export", type=Path)
    actions.add_argument("--import", dest="source", type=Path)
    parser.add_argument("--sha256")
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--confirm", action="store_true")
    parser.add_argument("--compiler")
    parser.add_argument("--adopt-workspace", type=Path,
                        help="Reuse an existing OpenSceneGraph build directory; reject recompilation")
    parser.add_argument("--flags", default="", help=argparse.SUPPRESS)
    args = parser.parse_args()
    os.environ["FORGE_ABI_FLAGS"] = json.dumps(shlex.split(args.flags))
    if args.doctor:
        print(json.dumps(report(ROOT, abi), indent=2))
        return 0
    if ARCH not in ("amd64", "arm64") or (TERMUX and ARCH != "arm64"):
        parser.error("Unsupported native architecture")
    jobs = str(args.jobs) if args.jobs is not None else os.getenv("BUILD_JOBS", str(resources(ROOT)["recommended_jobs"]))
    if not re.fullmatch("[1-9][0-9]*", jobs):
        parser.error("Expected positive --jobs or BUILD_JOBS")
    os.environ["BUILD_JOBS"] = jobs
    names = [name for name in LAYOUT if (args.all and name != "openscenegraph") or getattr(args, name)]
    if not names or ((args.clean or args.export) and len(names) != 1):
        parser.error("Select SDKs explicitly. Cleanup accepts exactly one backend.")
    if args.adopt_workspace and (not TERMUX or names != ["openscenegraph"] or
            any((args.clean, args.source, args.seal, args.probe, args.status,
                 args.verify, args.paths, args.export, args.dry_run))):
        parser.error("--adopt-workspace requires a Termux OpenSceneGraph build")
    if args.sha256 and not (args.source or args.verify):
        parser.error("--sha256 requires --import or --verify")
    if args.source and (not args.sha256 or len(names) != 1):
        parser.error("Import requires one backend, --import DIR and --sha256 MANIFEST_DIGEST")
    failed = False
    for name in names:
        try:
            if args.clean or args.source or not any((args.status, args.verify, args.probe,
                                                       args.paths, args.seal, args.export, args.dry_run)):
                if not args.dry_run:
                    import fcntl
                    ROOT.mkdir(parents=True, exist_ok=True)
                    with (ROOT / (key(name) + ".lock")).open("a") as lock:
                        fcntl.flock(lock, fcntl.LOCK_EX)
                        process(name, args)
                    continue
            process(name, args)
        except (ValueError, KeyError, OSError, subprocess.CalledProcessError) as error:
            print(f"{name}: {error}", file=sys.stderr)
            failed = True
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())

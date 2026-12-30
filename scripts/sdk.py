#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Content-checked Forge SDK directories. No package management on the host."""

import argparse
import hashlib
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
LOCK = dict(
    line.split("=", 1)
    for line in (REPO / "dependencies.env").read_text().splitlines()
    if line and not line.startswith("#")
)
LAYOUT = {
    "openscenegraph": ["prefix"],
    "maplibre": ["source", "lib"],
    "osgearth": ["prefix"],
    "cesium": ["prefix", "deps"],
}
sys.dont_write_bytecode = True
sys.path.insert(0, str(REPO / "scripts/sdk"))
import globe
import qualification
from compatibility import graphics_contract
from host import (
    ARCH,
    CC,
    CXX,
    TERMUX,
    arm64_lse_available,
    query,
    report,
    resources,
    select_cpu_profile,
)
from provenance import Producer

ROOT = Path(os.environ.get("EARTHFORGE_SDK_ROOT") or REPO / ".sdk").resolve()
IMAGE = "development/containers/native/Containerfile"


def compiler_version(compiler="clang++"):
    return subprocess.check_output([compiler, "--version"], text=True).splitlines()[0]


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


CPU_PROFILE = "portable"
NATIVE = TERMUX or os.getenv("EARTHFORGE_NATIVE") == "1"
LEGACY = {
    "openscenegraph": "4842d59cf0dfb787035deffb0cdd8f3258c3101a656602cc2f4853f977cc4941",
    "maplibre": "adee1a6b659fc4de484bf55383e1074e6610688b92356ad768cea3e2a84a1d35",
}


# Reviewed Linux recipe digests from 56396b9, before the schema split.
CONTAINER_V1 = {
    "maplibre": "c894de5e66ac88930c71a0e024f7a35805a24e36b2fd5593aee045ddc7274c63",
    "osgearth": "a46a93680852a82800951892476b642e4a9668bc131ce44b2c1eb8d97e3bcaf0",
    "cesium": "e507ac109c161e0b299c85a4aec3c713381ff56b761efdfadf4e665240b6021c",
}


def container_v1(name):
    return dict(
        schema=1,
        backend=name,
        revision=LOCK[name.upper() + "_REV"],
        arch=ARCH,
        base=LOCK["NATIVE_BASE"],
        snapshot=LOCK["NATIVE_SNAPSHOT"],
        recipe=CONTAINER_V1[name],
        compiler="gcc-" + LOCK["NATIVE_GCC"],
        standard="c++20",
        system="linux",
    )


def publish_receipt(receipt, expected):
    """Publish under the SDK lock without requiring Android hard links."""
    with receipt.open("x") as stream:
        try:
            stream.write(expected + "\n")
            stream.flush()
            os.fsync(stream.fileno())
        except OSError:
            receipt.unlink()
            raise


def native(name):
    return name == "openscenegraph" or (NATIVE and name != "cesium")


def osg_dependency():
    folder = ROOT / key("openscenegraph")
    receipt = ROOT / (folder.name + ".sha256")
    if receipt.is_symlink() or not receipt.is_file():
        raise ValueError("Provision --openscenegraph first. No verified dependency receipt.")
    expected = receipt.read_text().strip()
    verified = verify("openscenegraph", folder, expected, CXX)
    return dict(identity=verified, manifest_sha256=expected)


def identity(name):
    if TERMUX and name == "cesium":
        raise ValueError("Cesium requires the Linux vcpkg toolchain")
    meta = dict(
        schema=2,
        backend=name,
        revision=LOCK[name.upper() + "_REV"],
        arch=ARCH,
        system="android" if TERMUX else "linux",
    )
    if CPU_PROFILE != "portable":
        select_cpu_profile(CPU_PROFILE)
        if name not in globe.UPSTREAM or not native(name):
            raise ValueError("arm64-lse currently supports native OSG and osgEarth only")
        meta["cpu_profile"] = CPU_PROFILE
        meta["cpu_target"] = "-march=armv8-a+lse"
        recipe_path = REPO / "scripts/sdk/globe.py"
        if name == "openscenegraph":
            # Normalize only the osgEarth-only dispatch to its previously reviewed form.
            # All other shared builder changes still invalidate the OSG identity.
            source = recipe_path.read_bytes()
            dispatch = '    if name == "osgearth":\n        from globe_osgearth import prepare_patch\n\n        prepare_patch(src, git, modified)\n        return\n'.encode()
            previous = '    if name == "osgearth":\n        if modified:\n            raise ValueError("Modified osgEarth sources")\n        return\n'.encode()
            if source.count(dispatch) != 1:
                raise ValueError("Unexpected osgEarth patch dispatch")
            meta["cpu_recipe"] = hashlib.sha256(source.replace(dispatch, previous)).hexdigest()
        else:
            meta["cpu_recipe"] = digest(recipe_path)
    if native(name):
        compiler = "clang++" if TERMUX and name == "maplibre" else CXX
        meta.update(
            compiler=compiler_version(compiler),
            abi=abi(compiler),
            configuration="Release",
            standard="c++17" if name in globe.UPSTREAM else "upstream",
            flags={k: os.getenv(k, "") for k in ("CFLAGS", "CXXFLAGS", "LDFLAGS")},
        )
        if name in globe.UPSTREAM:
            files = [f"scripts/sdk/{name}.cmake"]
            meta["c_compiler"] = compiler_version(CC)
            meta["configuration_flags"] = globe.CONFIGURATION
            modules = "gl x11 gdal libcurl zlib"
            if name == "openscenegraph":
                files.append("scripts/sdk/openscenegraph.patch")
                modules += " libpng libjpeg libtiff-4 freetype2 fontconfig xinerama xrandr"
                meta["gif"] = query("pkg-config", "--modversion", "libgif") or query(
                    "dpkg-query", "-W", "-f=${Version}", "giflib" if TERMUX else "libgif-dev"
                )
            else:
                meta["openscenegraph"] = osg_dependency()
                files.extend(
                    [
                        "scripts/sdk/FindWebP.cmake",
                        "scripts/sdk/osgearth.patch",
                        "scripts/sdk/globe.py",
                        "scripts/sdk/globe_osgearth.py",
                    ]
                )
                modules += " sqlite3 proj geos libwebp protobuf"
        else:
            files = (
                ["scripts/sdk/termux-maplibre.sh", "scripts/sdk/termux-thread.patch"]
                if TERMUX
                else ["scripts/sdk/maplibre.sh"]
            )
            modules = "egl glesv2 libcurl libuv libjpeg libwebp icu-uc libpng zlib"
        meta["libraries"] = {
            lib: query("pkg-config", "--modversion", lib) for lib in modules.split()
        }
    else:
        files = [f"scripts/sdk/{name}.sh"]
        meta.update(
            base=LOCK["NATIVE_BASE"],
            snapshot=LOCK["NATIVE_SNAPSHOT"],
            compiler="gcc-" + LOCK["NATIVE_GCC_VERSION"],
            glibc=LOCK["NATIVE_GLIBC"],
            standard="upstream",
        )
        if name == "cesium":
            meta["vcpkg"] = LOCK["VCPKG_REV"]
    if name in globe.UPSTREAM:
        meta["atomic_contract"] = "OpenThreads/GCC_BUILTINS/v1"
    meta["inputs"] = {file: digest(REPO / file) for file in files}
    meta["recipe"] = hashlib.sha256(json.dumps(meta, sort_keys=True).encode()).hexdigest()
    return meta


def key(name):
    meta = identity(name)
    return f"forge-v1-{name}-{meta['revision']}-{ARCH}-{meta['recipe'][:16]}"


def legacy_folder(name):
    if not native(name):
        old = container_v1(name)
        path = ROOT / f"forge-v1-{name}-{old['revision']}-{ARCH}-{old['recipe'][:16]}"
        if path.is_dir():
            return path
    if TERMUX and name in LEGACY:
        for file in ROOT.glob(f"forge-v1-{name}-*-{ARCH}-*/manifest.json"):
            if (
                not file.is_symlink()
                and not file.parent.is_symlink()
                and digest(file) == LEGACY[name]
            ):
                return file.parent
    raise ValueError("No recognized sealed legacy manifest")


def abi(compiler, flags=None):
    options = (
        shlex.split(flags)
        if flags is not None
        else json.loads(os.environ.get("FORGE_ABI_FLAGS", "[]"))
    )
    result = subprocess.run(
        [compiler, *options, "-std=c++20", "-dM", "-E", "-x", "c++", "-"],
        input="#include <string>\n",
        text=True,
        stdout=subprocess.PIPE,
        check=True,
    )
    macros = {
        parts[1]: parts[2]
        for line in result.stdout.splitlines()
        if len(parts := line.split(maxsplit=2)) == 3
    }
    cpu = "__x86_64__" if ARCH == "amd64" else "__aarch64__"
    fields = [
        cpu,
        "__linux__",
        "__GLIBC__",
        "__GLIBC_MINOR__",
        "__SIZEOF_POINTER__",
        "_GLIBCXX_RELEASE",
        "_GLIBCXX_USE_CXX11_ABI",
        "__GXX_ABI_VERSION",
    ]
    if TERMUX:
        fields = [
            cpu,
            "__linux__",
            "__ANDROID__",
            "__ANDROID_API__",
            "__SIZEOF_POINTER__",
            "_LIBCPP_VERSION",
            "_LIBCPP_ABI_VERSION",
            "__clang_major__",
            "__clang_minor__",
        ]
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


def sealed_identity(name, folder):
    # The recipe key selects the workspace before configuration. Only the
    # sealed producer identity can contain the exact generated config digest.
    producer = identity(name)
    if name == "openscenegraph":
        producer["openthreads"] = globe.atomic_config(folder / "prefix/include/OpenThreads/Config")
    elif name == "osgearth" and not native(name):
        producer["openthreads"] = globe.atomic_config(folder / "OpenThreads.Config")
    return producer


def verify(name, folder, expected, compiler=None, *, archive=False):
    manifest = folder / "manifest.json"
    if folder.is_symlink() or manifest.is_symlink() or not manifest.is_file():
        raise ValueError(f"Missing or unsafe manifest for {name}")
    if digest(manifest) != expected:
        raise ValueError(f"{name} manifest SHA-256 mismatch")
    meta = json.loads(manifest.read_text())
    legacy = TERMUX and expected == LEGACY.get(name)
    if name in globe.UPSTREAM and (legacy or meta["identity"].get("schema") == 1) and not archive:
        raise ValueError("Legacy globe SDK lacks atomic certification. Use --legacy --status only.")
    if legacy:
        for field, value in dict(
            backend=name, arch=ARCH, revision=LOCK[name.upper() + "_REV"], system="android"
        ).items():
            if meta["identity"][field] != value:
                raise ValueError("Legacy identity mismatch")
    elif not native(name) and meta["identity"] == container_v1(name):
        if name == "cesium" and LOCK["VCPKG_REV"] != "56bb2411609227288b70117ead2c47585ba07713":
            raise ValueError("Legacy Cesium vcpkg pin changed")
    elif meta["identity"] != sealed_identity(name, folder):
        raise ValueError(f"{name} revision, platform, dependencies or recipe mismatch")
    cpu = "__x86_64__" if ARCH == "amd64" else "__aarch64__"
    major, minor = LOCK["NATIVE_GLIBC"].split(".")
    required = {
        cpu: "1",
        "__linux__": "1",
        "__GLIBC__": major,
        "__GLIBC_MINOR__": minor,
        "__SIZEOF_POINTER__": "8",
        "_GLIBCXX_RELEASE": LOCK["NATIVE_GCC"],
        "_GLIBCXX_USE_CXX11_ABI": "1",
    }
    if native(name):
        producer = "clang++" if TERMUX and name == "maplibre" else CXX
        if (
            meta["abi"] != abi(producer)
            or meta["version"] != compiler_version(producer)
            or meta["image"] != ("termux" if TERMUX else "host")
        ):
            raise ValueError("Native producer ABI mismatch")
    elif (
        meta["abi"] != required
        or meta["version"] != LOCK["NATIVE_GCC_VERSION"]
        or not re.fullmatch(r"(sha256:)?[0-9a-f]{64}", meta["image"])
    ):
        raise ValueError(f"{name} producer toolchain or ABI mismatch")
    if compiler and meta["abi"] != abi(compiler):
        raise ValueError(f"{name} consumer ABI mismatch")
    if not meta["files"] or inventory(folder) != meta["files"]:
        raise ValueError(f"{name} SDK content mismatch")
    if native(name) and name in globe.UPSTREAM and not legacy:
        qualification.integrity(name, folder / "prefix", ARCH)
    for path in LAYOUT[name]:
        if not (folder / path).is_dir():
            raise ValueError(f"Missing SDK component {path}")
    return meta["identity"]


def run(*args, **kwargs):
    subprocess.run(args, check=True, **kwargs)


def workspace(name, image):
    """Isolate mutable compilation state by recipe and actual builder image."""
    image_key = hashlib.sha256(image.encode()).hexdigest()
    return ROOT / "work" / key(name) / image_key


IMAGE_INPUTS = (
    IMAGE,
    "dependencies.env",
    "scripts/setup_host.sh",
    "scripts/setup_venv.sh",
    "scripts/install_forge_ci.sh",
)


def producer_paths(identity):
    paths = set(identity["inputs"])
    paths.update(
        (
            "dependencies.env",
            "scripts/sdk.py",
            "scripts/setup_native.sh",
            "scripts/sdk/host.py",
            "scripts/sdk/globe.py",
            "scripts/sdk/qualification.py",
            "scripts/sdk/compatibility.py",
            "scripts/sdk/provenance.py",
        )
    )
    if not native(identity["backend"]):
        paths.update(IMAGE_INPUTS)
    if any(path.endswith(".sh") for path in identity["inputs"]) and not TERMUX:
        paths.add("scripts/native_sdk.sh")
    return paths


def producer_snapshot(identity):
    return Producer.capture(REPO, producer_paths(identity), digest)


def osg_compatibility(dependency):
    # Consume only the dependency manifest previously authenticated by osg_dependency.
    data = (ROOT / key("openscenegraph") / "manifest.json").read_bytes()
    if hashlib.sha256(data).hexdigest() != dependency["manifest_sha256"]:
        raise ValueError("OpenSceneGraph manifest changed during production")
    manifest = json.loads(data)
    if "provenance" not in manifest:
        # Historical producers have no compatibility record. Keep their identity distinct.
        return "schema2:" + dependency["identity"]["recipe"]
    link = manifest["provenance"]["compatibility"]
    return f"v{link['version']}:{link['fingerprint']}"


def write_manifest(folder, meta, snapshot):
    identity = meta["identity"]
    name = identity["backend"]
    if set(dict(snapshot.sources)) != producer_paths(identity):
        raise ValueError("Unexpected producer source list")
    for path, expected in snapshot.sources:
        if digest(REPO / path) != expected:
            raise ValueError(f"Producer source changed during build: {path}")
    if not identity["inputs"].items() <= dict(snapshot.sources).items():
        raise ValueError("Producer inputs differ from build snapshot")
    dependencies = dict(identity.get("libraries", {}))
    if "gif" in identity:
        dependencies["gif"] = identity["gif"]
    if "openscenegraph" in identity:
        dependencies["openscenegraph"] = osg_compatibility(identity["openscenegraph"])
    compiler = {"cxx": meta["version"]}
    if "c_compiler" in identity:
        compiler["cc"] = identity["c_compiler"]
    contract = graphics_contract(
        name,
        platform=identity["system"],
        arch=identity["arch"],
        producer="native" if native(name) else "container",
        cpu_profile=identity.get("cpu_profile", "portable"),
        lock=LOCK,
        digest=digest,
        compiler=compiler,
        abi=meta["abi"],
        flags={k: shlex.split(v) for k, v in identity.get("flags", {}).items()},
        dependencies=dependencies,
    )
    environment = {
        "image": meta["image"],
        "python": sys.version.split()[0],
        "kernel": os.uname().release,
    }
    tools = {
        "cmake": query("cmake", "--version").split("\n")[0],
        "ninja": query("ninja", "--version"),
        "cc": query(CC, "--version").split("\n")[0],
        "cxx": query("clang++" if TERMUX and name == "maplibre" else CXX, "--version").split("\n")[
            0
        ],
    }
    meta["provenance"] = snapshot.record(contract, environment, tools)
    manifest = folder / "manifest.json"
    with manifest.open("x") as stream:
        stream.write(json.dumps(meta, sort_keys=True, indent=2) + "\n")
    return digest(manifest)


def container(profile, mounts, command, network=True, persistent=False):
    if persistent:
        snapshot = producer_snapshot(identity(profile))
    engine = os.environ.get("CONTAINER_ENGINE", "docker")
    if engine not in ("docker", "podman"):
        raise ValueError("Select docker or podman")
    tag = f"localhost/forge-native:{profile}-{ARCH}"
    # Limit build context to bootstrap inputs. Never send .git, datasets or SDK caches.
    with tempfile.TemporaryDirectory() as tmp:
        for file in IMAGE_INPUTS:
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
    args = [
        engine,
        "run",
        "--rm",
        "--cap-drop=ALL",
        "--security-opt=no-new-privileges",
        "--user",
        f"{os.getuid()}:{os.getgid()}",
        "-e",
        "HOME=/tmp",
        "-e",
        "BUILD_JOBS=" + os.getenv("BUILD_JOBS", "2"),
        "-e",
        "FORGE_IMAGE_ID=" + image,
        "-v",
        f"{REPO}:/workspace:ro",
    ]
    if engine == "podman":
        args.append("--userns=keep-id")
    if not network:
        args.extend(["--network=none", "--read-only", "--tmpfs", "/tmp:rw,nosuid,nodev"])
    if persistent:
        evidence = json.dumps([snapshot.revision, snapshot.dirty, snapshot.sources])
        args.extend(["-e", "FORGE_PRODUCER_SNAPSHOT=" + evidence])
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
    if name == "osgearth":
        shutil.copyfile("/usr/include/OpenThreads/Config", folder / "OpenThreads.Config")
    meta = dict(
        identity=sealed_identity(name, folder),
        abi=abi(compiler),
        files=inventory(folder),
        image=os.environ["FORGE_IMAGE_ID"],
        version=subprocess.check_output([compiler, "-dumpfullversion"], text=True).strip(),
    )
    revision, dirty, sources = json.loads(os.environ["FORGE_PRODUCER_SNAPSHOT"])
    snapshot = Producer(revision, dirty, tuple((path, value) for path, value in sources))
    expected = write_manifest(folder, meta, snapshot)
    verify(name, folder, expected, compiler)


def qualify(name, folder, build, args):
    if name == "maplibre":
        env = dict(os.environ, EARTHFORGE_TERMUX_PROBE=str(folder))
        run(
            "cmake",
            "-S",
            REPO / "cmake/sdk-probe",
            "-B",
            build,
            "-G",
            "Ninja",
            "-DBACKEND=maplibre",
            "-DCMAKE_BUILD_TYPE=Release",
            "-DCMAKE_CXX_COMPILER=" + ("clang++" if TERMUX else CXX),
            env=env,
        )
        print("PASS MapLibre C++20 consumer link", flush=True)
        if args.graphics:
            qualification.map_graphics(build, args, env)
        else:
            print("SKIP graphics (requires --qualify --graphics)")
    else:
        osg = ROOT / key("openscenegraph") if name == "osgearth" else folder
        qualification.probe(name, folder, osg, build, args)


def process(name, args):
    folder = ROOT / key(name)
    if args.legacy or (
        TERMUX
        and name == "maplibre"
        and not folder.exists()
        and not (args.clean or args.source or args.rebuild)
    ):
        try:
            folder = legacy_folder(name)
        except ValueError:
            if args.legacy:
                raise
    receipt = ROOT / (folder.name + ".sha256")
    if args.recover:
        if args.dry_run:
            print("recover", folder)
            return
        if receipt.exists() or receipt.is_symlink():
            raise ValueError("Receipt already exists; use --verify")
        expected = args.sha256
        verify(name, folder, expected, args.compiler)
        with tempfile.TemporaryDirectory() as tmp:
            qualify(name, folder, Path(tmp) / "probe", args)
        verify(name, folder, expected, args.compiler)
        publish_receipt(receipt, expected)
        print(f"PASS: SDK receipt recovered: {receipt}")
        return
    if args.adopt_workspace and (folder.exists() or receipt.exists()):
        raise ValueError(
            "SDK already selected. Verify it before attempting adoption in another root."
        )
    if args.rebuild and (folder.exists() or receipt.exists()):
        raise ValueError("Protected SDK already exists. Select a separate EARTHFORGE_SDK_ROOT.")
    if args.seal:
        if os.getenv("FORGE_BUILD_STAGE") != "/out":
            raise ValueError("Sealing requires the build stage")
        seal(name)
        return
    if args.dry_run:
        print(
            "clean"
            if args.clean
            else "import"
            if args.source
            else "verify"
            if folder.exists() or args.verify or args.status
            else "build",
            folder,
        )
        return
    if args.clean:
        if (folder / "manifest.json").is_file() and digest(
            folder / "manifest.json"
        ) in LEGACY.values():
            raise ValueError("Protected qualification baseline")
        if not args.confirm or folder.is_symlink() or receipt.is_symlink():
            raise ValueError("Cleanup requires --confirm and real paths")
        if folder.exists():
            if not (folder / "manifest.json").is_file():
                raise ValueError("Refusing to remove an unmanaged directory")
            shutil.rmtree(folder)
        receipt.unlink(missing_ok=True)
        return
    stage_probe = args.probe and not native(name) and os.getenv("FORGE_BUILD_STAGE") == "/out"
    if stage_probe:
        folder = Path("/out")
        expected = digest(folder / "manifest.json")
    elif (
        receipt.exists()
        or folder.exists()
        or args.verify
        or args.status
        or args.paths
        or args.export
        or args.probe
        or args.qualify
        or args.legacy
        or args.run
    ):
        if receipt.is_symlink() or not receipt.is_file():
            raise ValueError(
                f"{name} absent or incomplete: {folder.name}. "
                "Check the selected SDK root, native mode and compiler with --doctor."
            )
        expected = receipt.read_text().strip()
    else:
        ROOT.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT) as tmp:
            stage = Path(tmp) / "payload"
            if args.source:
                verify(name, args.source.resolve(), args.sha256)
                shutil.copytree(args.source, stage, symlinks=True)
                expected = args.sha256
                if native(name) and name in globe.UPSTREAM:
                    verify(name, stage, expected)
                    qualify(name, stage, Path(tmp) / "probe", args)
            elif native(name):
                stage.mkdir()
                image = "termux" if TERMUX else "host"
                work = workspace(name, image)
                if args.adopt_workspace:
                    work = args.adopt_workspace.resolve(strict=True)
                    if (
                        not work.is_relative_to(ROOT / "work")
                        or not (work / "build/CMakeCache.txt").is_file()
                    ):
                        raise ValueError("Adoption requires a managed source/build workspace")
                if args.rebuild:
                    (ROOT / "work").mkdir(parents=True, exist_ok=True)
                    work = Path(tempfile.mkdtemp(prefix=name + "-clean-", dir=ROOT / "work"))
                work.mkdir(parents=True, exist_ok=True)
                print(f"No sealed SDK for {folder.name}. Building in {work}", flush=True)
                tools = ["git", "cmake", "ninja", "pkg-config", CC, CXX]
                if name in globe.UPSTREAM:
                    tools.append("readelf")
                    if TERMUX:
                        tools.append("patchelf")
                    qualification.check_image_dependencies()
                missing = [tool for tool in tools if not shutil.which(tool)]
                if missing:
                    raise ValueError(
                        f"Missing {', '.join(missing)}. Review scripts/setup_host.sh --{name} --print"
                    )
                import fcntl

                with (work / ".build.lock").open("a") as work_lock:
                    fcntl.flock(work_lock, fcntl.LOCK_EX)
                    producer = identity(name)
                    snapshot = producer_snapshot(producer)
                    build_info = {}
                    if name in globe.UPSTREAM:
                        osg = (
                            ROOT / key("openscenegraph") / "prefix" if name == "osgearth" else None
                        )
                        build_info = globe.build_sdk(name, work, stage, producer, osg, args, abi)
                        qualification.normalize_termux_runpaths(stage / "prefix")
                    else:
                        env = dict(
                            os.environ, FORGE_BUILD_STAGE=str(stage), FORGE_NATIVE_WORK=str(work)
                        )
                        recipe = "termux-maplibre.sh" if TERMUX else "maplibre.sh"
                        run("bash", REPO / "scripts/sdk" / recipe, env=env)
                qualify(name, stage, Path(tmp) / "probe", args)
                if name == "openscenegraph":
                    producer["openthreads"] = globe.atomic_config(
                        stage / "prefix/include/OpenThreads/Config"
                    )
                meta = dict(
                    identity=producer,
                    build=build_info,
                    abi=producer["abi"],
                    files=inventory(stage),
                    image=image,
                    version=producer["compiler"],
                )
                expected = write_manifest(stage, meta, snapshot)
            else:
                stage.mkdir()
                container(
                    name,
                    [(stage, "/out")],
                    [
                        "bash",
                        "-ec",
                        f"""
                    export FORGE_BUILD_STAGE=/out
                    bash scripts/sdk/{name}.sh
                    python3 -I scripts/sdk.py --{name} --seal
                    cmake -S cmake/sdk-probe -B /tmp/probe -G Ninja -DBACKEND={name} -DCMAKE_BUILD_TYPE=Release
                """,
                    ],
                    persistent=True,
                )
                expected = digest(stage / "manifest.json")
            verify(name, stage, expected)
            if folder.exists() or folder.is_symlink() or receipt.exists() or receipt.is_symlink():
                raise ValueError("Refusing to overwrite an existing SDK or receipt")
            stage.rename(folder)
            try:
                publish_receipt(receipt, expected)
            except OSError:
                folder.rename(stage)
                raise
    if args.sha256 and args.sha256 != expected:
        raise ValueError("Active SDK differs from requested pin")
    archive = args.legacy and name in globe.UPSTREAM
    verify(name, folder, expected, args.compiler, archive=archive)
    if archive:
        print(f"ARCHIVE ONLY: {folder} SHA256(manifest)={expected}. Atomic safety unqualified.")
        return
    if args.probe and not native(name) and not stage_probe:
        container(
            name,
            [(ROOT, "/sdk")],
            [
                "env",
                "EARTHFORGE_SDK_ROOT=/sdk",
                "cmake",
                "-S",
                "cmake/sdk-probe",
                "-B",
                "/tmp/probe",
                "-G",
                "Ninja",
                f"-DBACKEND={name}",
                "-DCMAKE_BUILD_TYPE=Release",
            ],
            network=False,
        )
    if args.qualify or (args.probe and native(name)):
        with tempfile.TemporaryDirectory() as tmp:
            qualify(name, folder, Path(tmp) / "probe", args)
    if args.run:
        roots = [folder / "prefix"]
        if name == "osgearth":
            roots.insert(0, ROOT / key("openscenegraph") / "prefix")
        os.execvpe(args.run[0], args.run, qualification.runtime_env(roots))
    if args.export:
        destination = args.export.resolve()
        if destination.is_relative_to(folder):
            raise ValueError("Export destination inside SDK")
        shutil.copytree(folder, destination, symlinks=True)
        verify(name, destination, expected)
    if args.paths or stage_probe:
        print(";".join(str(folder / sub) for sub in LAYOUT[name]))
    else:
        print(f"Verified {folder} SHA256(manifest)={expected}")


def install_development(build, prefix, jobs):
    """Refresh provenance, build the exported libraries and install only development files."""
    build, prefix = build.resolve(), prefix.resolve()
    cache = build / "CMakeCache.txt"
    entries = cache.read_text().splitlines() if cache.is_file() else []
    if f"CMAKE_HOME_DIRECTORY:INTERNAL={REPO}" not in entries:
        raise ValueError("Select an existing CMake build configured from this EarthForge checkout")
    run("cmake", "-S", REPO, "-B", build)
    # Multi-config generators can default to different build and install configurations.
    configurations = next(
        (
            line.split("=", 1)[1]
            for line in entries
            if line.startswith("CMAKE_CONFIGURATION_TYPES:")
        ),
        "",
    )
    config = ["--config", configurations.split(";")[0]] if configurations else []
    run(
        "cmake", "--build", build, "--target", "earthforge_development", "--parallel", jobs, *config
    )
    run("cmake", "--install", build, "--prefix", prefix, "--component", "Development", *config)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    global NATIVE, CPU_PROFILE
    parser.add_argument(
        "--profile",
        choices=("portable", "arm64-lse"),
        help="CPU optimization profile (default: portable)",
    )
    parser.add_argument("--native", action="store_true", help="Use local toolchain on Linux")
    parser.add_argument(
        "--legacy", action="store_true", help="Select a reviewed v1 receipt read-only"
    )
    parser.add_argument(
        "--rebuild", action="store_true", help="Use new workspace for missing native SDK"
    )
    parser.add_argument("--max-compile", type=int)
    parser.add_argument("--commands-sha256")
    parser.add_argument("--graphics", action="store_true")
    parser.add_argument("--seconds", type=int, default=60)
    parser.add_argument("--repeat", type=int, default=3)
    for name in LAYOUT:
        parser.add_argument("--" + name, action="store_true")
    parser.add_argument("--workspaces", action="store_true", help="List existing Ninja workspaces")
    parser.add_argument("--doctor", action="store_true")
    parser.add_argument("--jobs", type=int)
    parser.add_argument("--all", action="store_true")
    actions = parser.add_mutually_exclusive_group()
    for action in ("status", "verify", "clean", "paths", "probe", "qualify", "seal", "recover"):
        actions.add_argument(
            "--" + action,
            action="store_true",
            help=argparse.SUPPRESS if action in ("seal",) else None,
        )
    actions.add_argument(
        "--run", nargs=argparse.REMAINDER, help="Run a native globe consumer with scoped SDK paths"
    )
    actions.add_argument(
        "--install-dev",
        nargs=2,
        type=Path,
        metavar=("BUILD", "PREFIX"),
        help="Build and install an existing EarthForge development configuration",
    )
    actions.add_argument("--export", type=Path)
    actions.add_argument("--import", dest="source", type=Path)
    parser.add_argument("--sha256")
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--confirm", action="store_true")
    parser.add_argument("--compiler")
    parser.add_argument(
        "--adopt-workspace", type=Path, help="Adopt a managed native globe workspace"
    )
    parser.add_argument("--flags", default="", help=argparse.SUPPRESS)
    args = parser.parse_args()
    try:
        CPU_PROFILE = select_cpu_profile(args.profile)
    except ValueError as error:
        parser.error(str(error))
    os.environ["EARTHFORGE_CPU_PROFILE"] = CPU_PROFILE
    os.environ["FORGE_ABI_FLAGS"] = json.dumps(shlex.split(args.flags))
    NATIVE = NATIVE or args.native
    if NATIVE:
        os.environ["EARTHFORGE_NATIVE"] = "1"
    if args.install_dev and (
        args.workspaces
        or args.doctor
        or args.all
        or args.dry_run
        or args.rebuild
        or args.adopt_workspace
        or args.legacy
        or any(getattr(args, name) for name in LAYOUT)
    ):
        parser.error("--install-dev uses the configured build, without SDK actions")
    if args.workspaces:
        for cache in sorted((ROOT / "work").rglob("CMakeCache.txt")):
            if cache.parent.name == "build" and (cache.parent / "build.ninja").is_file():
                print(cache.parent.parent)
        return 0
    if args.doctor:
        print(
            json.dumps(
                dict(
                    report(ROOT, abi),
                    cpu_profile=CPU_PROFILE,
                    arm64_lse_available=arm64_lse_available(),
                ),
                indent=2,
            )
        )
        return 0
    if not (sys.platform.startswith("linux") or TERMUX):
        parser.error("Expected Linux or native Termux")
    if ARCH not in ("amd64", "arm64") or (TERMUX and ARCH != "arm64"):
        parser.error("Unsupported native architecture")
    jobs = (
        str(args.jobs)
        if args.jobs is not None
        else os.getenv(
            "EARTHFORGE_BUILD_JOBS",
            os.getenv("BUILD_JOBS", str(resources(ROOT)["recommended_jobs"])),
        )
    )
    if not re.fullmatch("[1-9][0-9]*", jobs):
        parser.error("Expected positive --jobs or EARTHFORGE_BUILD_JOBS")
    os.environ["BUILD_JOBS"] = jobs
    if args.install_dev:
        try:
            install_development(*args.install_dev, jobs)
        except (ValueError, OSError, subprocess.CalledProcessError) as error:
            parser.error(str(error))
        return 0
    defaults = (
        ["maplibre", "openscenegraph", "osgearth"] if NATIVE else ["maplibre", "osgearth", "cesium"]
    )
    names = [
        name
        for name in ("maplibre", "openscenegraph", "osgearth", "cesium")
        if (args.all and name in defaults) or getattr(args, name)
    ]
    if args.run is not None and (
        not args.run
        or len(names) != 1
        or names[0] not in globe.UPSTREAM
        or not native(names[0])
        or args.adopt_workspace
        or args.rebuild
        or args.max_compile is not None
    ):
        parser.error("--run requires one native globe SDK and a command")
    if not names or ((args.clean or args.export) and len(names) != 1):
        parser.error("Select SDKs explicitly. Cleanup accepts exactly one backend.")
    if CPU_PROFILE != "portable" and (
        args.legacy or any(n not in globe.UPSTREAM or not native(n) for n in names)
    ):
        parser.error("arm64-lse requires native OSG/osgEarth and cannot select legacy SDKs")
    if args.legacy and any(n in globe.UPSTREAM for n in names) and not args.status:
        parser.error("Legacy globe SDKs are restricted to --legacy --status")
    if args.legacy and (args.clean or args.source or args.seal or args.probe or args.qualify):
        parser.error("--legacy cannot modify or qualify a baseline")
    if args.legacy and not (args.status or args.verify or args.paths or args.export):
        parser.error("--legacy is read-only")
    if (args.native or TERMUX) and "cesium" in names:
        parser.error("Cesium uses the Linux container")
    if (args.graphics and not args.qualify) or min(args.seconds, args.repeat) < 1:
        parser.error("Graphics requires --qualify and positive durations and repetitions")
    if args.qualify and any(not native(n) for n in names):
        parser.error("--qualify requires native SDKs")
    if args.commands_sha256 and not args.adopt_workspace:
        parser.error("--commands-sha256 requires --adopt-workspace")
    if args.adopt_workspace or args.max_compile is not None or args.rebuild:
        if (
            len(names) != 1
            or not native(names[0])
            or names[0] not in globe.UPSTREAM
            or any(
                (
                    args.clean,
                    args.source,
                    args.seal,
                    args.probe,
                    args.qualify,
                    args.status,
                    args.verify,
                    args.paths,
                    args.export,
                    args.dry_run,
                )
            )
            or (args.adopt_workspace and args.rebuild)
            or (args.max_compile or 0) < 0
        ):
            parser.error("Select one native globe build and a nonnegative budget")
    if args.recover and (
        len(names) != 1
        or names[0] not in globe.UPSTREAM
        or not native(names[0])
        or args.legacy
        or args.adopt_workspace
        or args.rebuild
        or args.max_compile is not None
        or not re.fullmatch(r"[0-9a-f]{64}", args.sha256 or "")
    ):
        parser.error("--recover requires one native globe SDK and --sha256 MANIFEST_DIGEST")
    if args.sha256 and not (args.source or args.verify or args.recover):
        parser.error("--sha256 requires --import, --verify or --recover")
    if args.source and (not args.sha256 or len(names) != 1):
        parser.error("Import requires one backend, --import DIR and --sha256 MANIFEST_DIGEST")
    failed = False
    for name in names:
        try:
            if (
                args.clean
                or args.source
                or not any(
                    (
                        args.status,
                        args.verify,
                        args.probe,
                        args.qualify,
                        args.paths,
                        args.seal,
                        args.export,
                        args.dry_run,
                        args.run,
                    )
                )
            ):
                if not args.dry_run:
                    import fcntl

                    ROOT.mkdir(parents=True, exist_ok=True)
                    with (ROOT / (key(name) + ".lock")).open("a") as lock:
                        fcntl.flock(lock, fcntl.LOCK_EX)
                        process(name, args)
                    continue
            process(name, args)
        except (ValueError, KeyError, OSError, subprocess.SubprocessError) as error:
            print(f"{name}: {error}", file=sys.stderr)
            failed = True
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())

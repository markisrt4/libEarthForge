# SPDX-License-Identifier: MIT
"""Persistent native OSG and osgEarth workspaces. Caller owns the workspace lock."""

import hashlib
import os
import re
import shlex
import shutil
import subprocess
import tempfile
from pathlib import Path

from host import CC, CXX, PREFIX, TERMUX

HERE = Path(__file__).resolve().parent
UPSTREAM = {"openscenegraph": "openscenegraph/OpenSceneGraph", "osgearth": "gwaldron/osgearth"}
COMPONENTS = (
    "osgManipulator osgShadow osgSim osgViewer osgGA osgUtil osgText osgDB osg OpenThreads".split()
)


CONFIGURATION = [
    "-DCMAKE_BUILD_TYPE=Release",
    "-DCMAKE_POLICY_VERSION_MINIMUM=3.5",
    "-DCMAKE_CXX_STANDARD=17",
    "-DCMAKE_CXX_STANDARD_REQUIRED=ON",
    "-DCMAKE_CXX_EXTENSIONS=OFF",
    "-DBUILD_SHARED_LIBS=ON",
    "-DCMAKE_INSTALL_LIBDIR=lib",
    "-DCMAKE_INSTALL_RPATH=$ORIGIN;$ORIGIN/..",
    "-DCMAKE_INSTALL_PREFIX=/forge-sdk",
]


def output(*args, **kwargs):
    return subprocess.check_output(args, text=True, **kwargs).strip()


def run(*args, **kwargs):
    subprocess.run(args, check=True, **kwargs)


def prepare(src, name, revision, adopting):
    git = ["git", "-C", src]
    if not (src / ".git").exists():
        if adopting or (src.exists() and any(src.iterdir())):
            raise ValueError(f"Unmanaged source directory {src}")
        run("git", "init", "-q", src)
        run(*git, "remote", "add", "origin", f"https://github.com/{UPSTREAM[name]}.git")
    if (
        not adopting
        and subprocess.run(
            [*git, "rev-parse", "--quiet", "--verify", "HEAD"], stdout=subprocess.DEVNULL
        ).returncode
    ):
        run(*git, "fetch", "--depth=1", "origin", revision)
        run(*git, "checkout", "--detach", revision)
    if (
        output(*git, "rev-parse", "HEAD") != revision
        or Path(output(*git, "rev-parse", "--show-toplevel")) != src
    ):
        raise ValueError("Unexpected upstream checkout or revision")
    if output(*git, "ls-files", "--others", "--exclude-standard") or output(
        *git, "diff", "--cached", "--name-only"
    ):
        raise ValueError("Unrecognized untracked or staged upstream files")
    modified = set(output(*git, "diff", "--name-only", "HEAD").splitlines())
    if name == "osgearth":
        from globe_osgearth import prepare_patch

        prepare_patch(src, git, modified)
        return
    # Construct the reviewed tree in a private index. Compare every edit before writing.
    with tempfile.TemporaryDirectory() as tmp:
        env = dict(os.environ, GIT_INDEX_FILE=str(Path(tmp) / "index"))
        run(*git, "read-tree", "HEAD", env=env)
        run(*git, "apply", "--cached", HERE / "openscenegraph.patch", env=env)
        files = set(output(*git, "diff", "--cached", "--name-only", env=env).splitlines())
        # The earlier Termux recipe made a bundled GDAL install optional.
        # Native discovery bypasses that macro entirely. Preserve that one exact edit.
        android = "CMakeModules/OsgAndroidMacroUtils.cmake"
        if adopting and TERMUX and android in modified:
            old = subprocess.check_output([*git, "show", "HEAD:" + android])
            marker = b"install(DIRECTORY 3rdparty/build/gdal/ DESTINATION ./ )"
            if (src / android).read_bytes() == old.replace(marker, marker[:-1] + b"OPTIONAL)"):
                modified.remove(android)
        if modified - files or output(*git, "diff", "--summary", "HEAD"):
            raise ValueError("Unrecognized OSG source changes")
        pending = {}
        for rel in files:
            path = src / rel
            expected = subprocess.check_output([*git, "show", ":" + rel], env=env)
            if path.read_bytes() != expected:
                if rel in modified or adopting:
                    raise ValueError(f"Expected reviewed OSG patch at {rel}")
                pending[path] = expected
        for path, data in pending.items():
            path.write_bytes(data)


def atomic_config(header):
    """Only the upstream GCC/Clang builtins ABI is qualified on our targets."""
    if header.is_symlink() or not header.is_file():
        raise ValueError(f"Missing or unsafe OpenThreads configuration: {header}")
    data = header.read_bytes()
    defines = re.findall(rb"^\s*#\s*define\s+_OPENTHREADS_ATOMIC_USE_(\w+)", data, re.M)
    if defines != [b"GCC_BUILTINS"]:
        raise ValueError("Unsafe OpenThreads atomic configuration. Rebuild OSG and osgEarth.")
    return dict(backend="GCC_BUILTINS", config_sha256=hashlib.sha256(data).hexdigest())


def bind_atomic_workspace(build, config):
    # Inline operations are embedded in dependent objects. A replaced header
    # or a clean Ninja plan alone cannot prove which header produced them.
    marker = build / ".forge-openthreads"
    if marker.is_symlink():
        raise ValueError("Unsafe OpenThreads workspace marker")
    expected = config["config_sha256"]
    if marker.exists():
        if marker.read_text().strip() != expected:
            raise ValueError("OpenThreads configuration changed. Use a fresh workspace.")
    elif any(build.rglob("*.o")) or (build / ".ninja_log").exists():
        raise ValueError("Objects lack OpenThreads provenance. Rebuild in a fresh workspace.")
    else:
        marker.write_text(expected + "\n")


def cache_values(build):
    return dict(
        re.findall(r"^([A-Za-z0-9_]+):[^=\n]+=(.*)$", (build / "CMakeCache.txt").read_text(), re.M)
    )


def same_file(left, right):
    if left.resolve() == right.resolve() and right.is_file():
        return True
    if not left.is_file() or not right.is_file() or left.stat().st_size != right.stat().st_size:
        return False
    with left.open("rb") as a, right.open("rb") as b:
        return (
            hashlib.file_digest(a, "sha256").digest() == hashlib.file_digest(b, "sha256").digest()
        )


def check_cache(src, build, name, osg, abi):
    cache = cache_values(build)
    required = dict(
        CMAKE_HOME_DIRECTORY=str(src),
        CMAKE_CACHEFILE_DIR=str(build),
        CMAKE_GENERATOR="Ninja",
        CMAKE_BUILD_TYPE="Release",
    )
    if osg:
        required["OSGEARTH_BUILD_SHARED_LIBS"] = "ON"
        for key in ("TOOLS", "EXAMPLES", "BENCHMARKS", "DOCS", "IMGUI_NODEKIT"):
            required["OSGEARTH_BUILD_" + key] = "OFF"
        for lib in COMPONENTS:
            key = lib.upper() + "_LIBRARY_RELEASE"
            # Preflight builds may point at a byte-identical candidate prefix.
            library = Path(cache.get(key, ""))
            if not same_file(library, osg / "lib" / f"lib{lib}.so"):
                raise ValueError(f"Unverified OSG selection: {key}")
        selected = Path(cache["OPENTHREADS_INCLUDE_DIR"]) / "OpenThreads/Config"
        if atomic_config(selected) != atomic_config(osg / "include/OpenThreads/Config"):
            raise ValueError("osgEarth selected a different OpenThreads configuration")
        include = Path(cache["OSG_INCLUDE_DIR"])
        if include.resolve() != (osg / "include").resolve():
            for header in (osg / "include").rglob("*"):
                if header.is_file() and not same_file(
                    include / header.relative_to(osg / "include"), header
                ):
                    raise ValueError("OSG headers differ from the verified SDK")
    else:
        required.update(BUILD_OSG_APPLICATIONS="OFF", BUILD_OSG_EXAMPLES="OFF")
        required.update(
            DYNAMIC_OPENSCENEGRAPH="ON", OPENGL_PROFILE="GL2", OSG_WINDOWING_SYSTEM="X11"
        )
        if TERMUX:
            required["OSG_FORGE_NATIVE_TERMUX"] = "ON"
    for key, value in required.items():
        if cache.get(key) != value:
            raise ValueError(f"{name} workspace requires {key}={value}")
    for lang, compiler in (("C", CC), ("CXX", CXX)):
        cached = cache[f"CMAKE_{lang}_COMPILER"]
        cached_path = shutil.which(cached)
        expected_path = shutil.which(compiler)
        if (
            not cached_path
            or not expected_path
            or Path(cached_path).resolve(strict=True) != Path(expected_path).resolve(strict=True)
        ):
            raise ValueError(f"Changed {lang} compiler")
        records = list(build.glob(f"CMakeFiles/*/CMake{lang}Compiler.cmake"))
        if len(records) != 1:
            raise ValueError(f"Ambiguous {lang} compiler history")
        version = (
            output(compiler, "-dumpversion")
            if "clang" in output(compiler, "--version").lower()
            else output(compiler, "-dumpfullversion")
        )
        if f'set(CMAKE_{lang}_COMPILER_VERSION "{version}")' not in records[0].read_text():
            raise ValueError(f"Changed {lang} compiler version")
    if cache.get("CMAKE_CXX_STANDARD"):
        if (
            cache.get("CMAKE_CXX_EXTENSIONS") != "OFF"
            or cache.get("CMAKE_CXX_STANDARD_REQUIRED") != "ON"
        ):
            raise ValueError("Explicit C++17 requires extensions off and standard required")
    if abi(
        cache["CMAKE_CXX_COMPILER"],
        flags=cache.get("CMAKE_CXX_FLAGS", "") + " " + cache.get("CMAKE_CXX_FLAGS_RELEASE", ""),
    ) != abi(CXX):
        raise ValueError("Workspace ABI mismatch")
    if cache.get("CMAKE_CXX_STANDARD") != "17":
        macros = output(CXX, "-dM", "-E", "-x", "c++", os.devnull)
        if osg or cache.get("CMAKE_CXX_STANDARD") or "#define __cplusplus 201703L" not in macros:
            raise ValueError("Expected C++17 or original OSG compiler-default GNU C++17")
    return cache


def check_lse_flags(flags):
    """Require the final architecture selection to be the reviewed LSE target."""
    targets = [flag for flag in flags if flag.startswith(("-march=", "-mcpu=", "-mattr="))]
    if targets != ["-march=armv8-a+lse"]:
        raise ValueError("Expected exactly one reviewed ARM64 LSE target flag")


def inspect_graph(build, limit, profile="portable"):
    commands = output("ninja", "-C", build, "-t", "commands")
    if profile == "arm64-lse":
        compilers = {Path(CC).name, Path(CXX).name}
        checked = 0
        for line in commands.splitlines():
            tokens = shlex.split(line)
            if "-c" in tokens:
                if not any(Path(token).name in compilers for token in tokens):
                    raise ValueError("Unrecognized compiler in LSE command graph")
                check_lse_flags(tokens)
                checked += 1
        if not checked:
            raise ValueError("No compiler commands available for LSE verification")
    fingerprint = hashlib.sha256(commands.encode()).hexdigest()
    plan = output("ninja", "-C", build, "-n", "-v")
    if "RERUN_CMAKE" in plan or "--regenerate-during-build" in plan:
        raise ValueError("Ninja graph requires regeneration before it can be budgeted")
    compiles = [line for line in plan.splitlines() if re.search(r"\s-c\s", line)]
    print(
        f"Command SHA256={fingerprint}, scheduled compilations={len(compiles)}, limit={limit}",
        flush=True,
    )
    for line in compiles[:25]:
        print(line[-180:])
    if limit is not None and len(compiles) > limit:
        raise ValueError("Compilation budget exceeded before build")
    return fingerprint


def relocate(prefix, cache, work, osg):
    # Upstream exports resolved absolute OSG link paths. Rebind only the exact
    # verified library entries to the consumer's selected OSG_DIR.
    for file in prefix.rglob("*"):
        if file.suffix not in (".pc", ".cmake") or not file.is_file():
            continue
        if file.is_symlink():
            raise ValueError("Unexpected package metadata symlink")
        data = file.read_text()
        if file.suffix == ".pc":
            data = data.replace(
                "prefix=" + cache["CMAKE_INSTALL_PREFIX"], "prefix=${pcfiledir}/../.."
            )
        if osg:
            for lib in COMPONENTS:
                path = cache[lib.upper() + "_LIBRARY_RELEASE"]
                data = data.replace(path, "${OSG_DIR}/lib/lib" + lib + ".so")
        if any(str(path) in data for path in (work, prefix, osg) if path):
            raise ValueError(f"Stale absolute SDK path in {file}")
        file.write_text(data)


def build_sdk(name, work, stage, meta, osg, args, abi):
    src, build = work / "source", work / "build"
    profile = meta.get("cpu_profile", "portable")
    adopting = bool(args.adopt_workspace)
    if adopting:
        src = Path(cache_values(build)["CMAKE_HOME_DIRECTORY"]).resolve(strict=True)
        if src.parent != work or src == build:
            raise ValueError("Adopted source must be a sibling of build within this workspace")
    if src.is_symlink() or build.is_symlink():
        raise ValueError("Unsafe workspace links")
    prepare(src, name, meta["revision"], adopting)
    env = dict(os.environ)
    env.setdefault("CCACHE_DIR", str(work / "ccache"))
    if not adopting:
        options = [*CONFIGURATION, f"-DCMAKE_C_COMPILER={CC}", f"-DCMAKE_CXX_COMPILER={CXX}"]
        if profile == "arm64-lse":
            for lang, variable in (("C", "CFLAGS"), ("CXX", "CXXFLAGS")):
                flags = env.get(variable, "") + " -march=armv8-a+lse"
                check_lse_flags(shlex.split(flags))
                options.append(f"-DCMAKE_{lang}_FLAGS={flags.strip()}")
        if shutil.which("ccache"):
            for lang in ("C", "CXX"):
                env.setdefault(f"CMAKE_{lang}_COMPILER_LAUNCHER", "ccache")
        prefixes = [PREFIX] if TERMUX else []
        if osg:
            prefixes.insert(0, str(osg))
            options.append(f"-DOSG_DIR={osg}")
            for lib in COMPONENTS:
                options.extend(
                    [
                        f"-D{lib.upper()}_LIBRARY_RELEASE:FILEPATH={osg}/lib/lib{lib}.so",
                        f"-D{lib.upper()}_INCLUDE_DIR:PATH={osg}/include",
                    ]
                )
        elif TERMUX:
            options.append("-DOSG_FORGE_NATIVE_TERMUX=ON")
        run(
            "cmake",
            "-S",
            src,
            "-B",
            build,
            "-G",
            "Ninja",
            *options,
            "-DCMAKE_PREFIX_PATH=" + ";".join(prefixes),
            "-C",
            HERE / f"{name}.cmake",
            env=env,
        )
    cache = check_cache(src, build, name, osg, abi)
    header = (osg or build) / "include/OpenThreads/Config"
    config = atomic_config(header)
    if osg and config != meta["openscenegraph"]["identity"]["openthreads"]:
        raise ValueError("OpenThreads dependency changed before compilation")
    limit = args.max_compile
    if adopting and limit is None:
        limit = int(os.getenv("FORGE_ADOPT_MAX_COMPILE", "0"))
    fingerprint = inspect_graph(build, limit, profile)
    record = work / ".forge-commands"
    if record.is_symlink():
        raise ValueError("Unsafe command receipt")
    previous = record.read_text().strip() if record.exists() else None
    if (previous and previous != fingerprint) or (
        args.commands_sha256 and args.commands_sha256 != fingerprint
    ):
        raise ValueError("Compiler command fingerprint changed. Use a fresh workspace.")
    if adopting and not previous and not args.commands_sha256:
        raise ValueError("Review ninja -t commands and repeat with --commands-sha256 DIGEST")
    if profile == "portable" and (
        (build / ".forge-cpu-profile").exists() or (build / ".forge-cpu-profile").is_symlink()
    ):
        raise ValueError("Optimized workspace cannot be adopted as portable")
    if profile == "arm64-lse":
        marker = build / ".forge-cpu-profile"
        if marker.is_symlink():
            raise ValueError("Unsafe CPU profile marker")
        if marker.exists():
            if marker.read_text().strip() != profile + ":" + fingerprint:
                raise ValueError("CPU profile provenance mismatch")
        elif any(build.rglob("*.o")) or (build / ".ninja_log").exists():
            raise ValueError("Existing objects lack CPU profile provenance")
        else:
            marker.write_text(profile + ":" + fingerprint + "\n")
    bind_atomic_workspace(build, config)
    record.write_text(fingerprint + "\n")
    run("cmake", "--build", build, "--parallel", env["BUILD_JOBS"], env=env)
    prepare(src, name, meta["revision"], True)
    prefix = stage / "prefix"
    run("cmake", "--install", build, "--prefix", prefix, env=env)
    if atomic_config((osg or prefix) / "include/OpenThreads/Config") != config:
        raise ValueError("OpenThreads configuration changed during build or install")
    relocate(prefix, cache, work, osg)
    (stage / "licenses").mkdir()
    shutil.copyfile(src / "LICENSE.txt", stage / "licenses/LICENSE.txt")
    return dict(
        commands_sha256=fingerprint,
        adopted=adopting,
        dialect="c++17" if cache.get("CMAKE_CXX_STANDARD") else "compiler-default-gnu++17",
    )

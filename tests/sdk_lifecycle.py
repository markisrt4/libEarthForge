"""Offline manifest and host protection regressions. No SDK, apt or engine needed."""

import hashlib
import importlib.util
import json
import os
import shutil
import subprocess
import tempfile
import unittest
from dataclasses import replace
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("sdk", ROOT / "scripts/sdk.py")
sdk = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sdk)
import compatibility
import host
from compatibility import BuildContract
from host import native_termux
from provenance import Producer


class Compatibility(unittest.TestCase):
    def setUp(self):
        self.contract = BuildContract(
            backend="openscenegraph",
            platform="linux",
            arch="arm64",
            producer="native",
            cpu_profile="portable",
            compiler={"cc": "clang 18", "cxx": "clang++ 18"},
            abi={"glibc": "2.39"},
            flags={"cxx": ["-O2", "-O3"]},
            revisions={"openscenegraph": "a"},
            dependencies={"zlib": "1"},
            patches={"openscenegraph.patch": "a" * 64},
            recipe_revisions={"globe": 1},
        )

    def test_canonical_contract(self):
        contract = self.contract
        snapshot = contract.payload()
        self.assertEqual(snapshot["contract_version"], 1)
        self.assertNotIn("schema", snapshot)
        snapshot["compiler"].clear()
        reordered = replace(contract, compiler=dict(reversed(contract.compiler.items())))
        self.assertEqual(contract.fingerprint(), reordered.fingerprint())
        self.assertEqual(
            contract.fingerprint(),
            "86ad4d96834989246fd98545ee96d95b04bdeb29916a0571a8b575c04fe809f7",
        )

    def test_build_inputs(self):
        baseline = self.contract.fingerprint()
        changes = dict(
            backend="osgearth",
            platform="android",
            arch="amd64",
            producer="container",
            cpu_profile="arm64-lse",
            compiler={"cc": "clang 19", "cxx": "clang++ 18"},
            abi={"glibc": "2.40"},
            flags={"cxx": ["-O3", "-O2"]},
            revisions={"openscenegraph": "b"},
            dependencies={"zlib": "2"},
            patches={"openscenegraph.patch": "b" * 64},
            recipe_revisions={"globe": 2},
        )
        for field, value in changes.items():
            with self.subTest(field=field):
                self.assertNotEqual(
                    baseline, replace(self.contract, **{field: value}).fingerprint()
                )
        with mock.patch.object(BuildContract, "VERSION", 2):
            self.assertNotEqual(baseline, self.contract.fingerprint())

    def test_invalid_inputs(self):
        lse = replace(self.contract, cpu_profile="arm64-lse")
        for change in (
            dict(backend="maplibre"),
            dict(backend="cesium"),
            dict(arch="amd64"),
            dict(producer="container"),
            dict(cpu_profile="unknown"),
            dict(recipe_revisions={}),
            dict(recipe_revisions={"globe": 0}),
        ):
            with self.subTest(change=change), self.assertRaises(ValueError):
                replace(lse, **change).fingerprint()


class IdentityFingerprint(unittest.TestCase):
    # Backend, native build, Termux, CPU profile.
    cases = (
        ("maplibre", False, False, "portable"),
        ("osgearth", False, False, "portable"),
        ("cesium", False, False, "portable"),
        *(("maplibre", True, termux, "portable") for termux in (False, True)),
        *(
            (name, True, termux, profile)
            for name in sdk.globe.UPSTREAM
            for termux in (False, True)
            for profile in ("portable", "arm64-lse")
        ),
    )

    def setUp(self):
        self.enterContext(mock.patch.dict(os.environ, {}, clear=True))
        self.enterContext(mock.patch.multiple(sdk, ARCH="arm64", CC="clang", CXX="clang++"))
        self.enterContext(mock.patch.object(host, "arm64_lse_available", return_value=True))
        self.enterContext(mock.patch.object(sdk, "compiler_version", return_value="clang 18"))
        self.enterContext(mock.patch.object(sdk, "abi", return_value={"libc": "1"}))
        self.enterContext(mock.patch.object(sdk, "query", return_value="1"))
        self.enterContext(
            mock.patch.object(sdk, "osg_dependency", return_value={"manifest_sha256": "a" * 64})
        )

    def fingerprint(self, name):
        meta = sdk.identity(name)
        self.assertEqual(meta["schema"], 2)
        self.assertEqual(meta["backend"], name)
        self.assertEqual(meta, sdk.identity(name))
        recipe = meta.pop("recipe")
        payload = json.dumps(meta, sort_keys=True).encode()
        self.assertEqual(recipe, hashlib.sha256(payload).hexdigest())
        key = sdk.key(name)
        self.assertTrue(key.endswith("-" + recipe[:16]))
        return recipe, key

    def test_deterministic_identity(self):
        for name, native, termux, profile in self.cases:
            with (
                self.subTest(backend=name, native=native, termux=termux, profile=profile),
                mock.patch.multiple(sdk, NATIVE=native, TERMUX=termux, CPU_PROFILE=profile),
            ):
                baseline = self.fingerprint(name)
                with mock.patch.dict(sdk.LOCK, FORGE_CI_VERSION="unrelated"):
                    self.assertEqual(baseline, self.fingerprint(name))
                if profile == "arm64-lse":
                    meta = sdk.identity(name)
                    self.assertEqual(meta["cpu_profile"], profile)
                    self.assertEqual(meta["cpu_target"], "-march=armv8-a+lse")
                    with mock.patch.object(sdk, "CPU_PROFILE", "portable"):
                        self.assertNotIn("cpu_profile", sdk.identity(name))
                        self.assert_changed(baseline, name)

    def test_identity_inputs(self):
        for name, native, termux, profile in self.cases:
            with (
                self.subTest(backend=name, native=native, termux=termux, profile=profile),
                mock.patch.multiple(sdk, NATIVE=native, TERMUX=termux, CPU_PROFILE=profile),
            ):
                baseline = self.fingerprint(name)
                for field, change in self.input_changes(name, native):
                    with self.subTest(field=field), change:
                        self.assert_changed(baseline, name)
                    self.assertEqual(baseline, self.fingerprint(name))

    def input_changes(self, name, native):
        revision = name.upper() + "_REV"
        yield revision, mock.patch.dict(sdk.LOCK, {revision: "other"})
        if native:
            yield (
                "compiler",
                mock.patch.object(
                    sdk,
                    "compiler_version",
                    side_effect=lambda cc: "clang 19" if cc == sdk.CXX else "clang 18",
                ),
            )
            if name in sdk.globe.UPSTREAM:
                yield (
                    "c_compiler",
                    mock.patch.object(
                        sdk,
                        "compiler_version",
                        side_effect=lambda cc: "clang 19" if cc == sdk.CC else "clang 18",
                    ),
                )
            yield "abi", mock.patch.object(sdk, "abi", return_value={"libc": "2"})
            yield (
                "libcurl",
                mock.patch.object(
                    sdk, "query", side_effect=lambda *args: "2" if args[-1] == "libcurl" else "1"
                ),
            )
            if name == "osgearth":
                yield (
                    "openscenegraph",
                    mock.patch.object(
                        sdk, "osg_dependency", return_value={"manifest_sha256": "b" * 64}
                    ),
                )
        else:
            for field in ("NATIVE_GCC_VERSION", "NATIVE_GLIBC", "NATIVE_BASE", "NATIVE_SNAPSHOT"):
                yield field, mock.patch.dict(sdk.LOCK, {field: "other"})
            if name == "cesium":
                yield "VCPKG_REV", mock.patch.dict(sdk.LOCK, VCPKG_REV="other")

    def test_unsupported_lse_combinations(self):
        for name, native in (
            ("maplibre", True),
            ("maplibre", False),
            ("osgearth", False),
            ("cesium", False),
        ):
            with (
                self.subTest(backend=name, native=native),
                mock.patch.multiple(sdk, NATIVE=native, TERMUX=False, CPU_PROFILE="arm64-lse"),
                self.assertRaisesRegex(ValueError, "native OSG and osgEarth only"),
            ):
                sdk.key(name)

    def assert_changed(self, baseline, name):
        recipe, key = self.fingerprint(name)
        self.assertNotEqual(recipe, baseline[0])
        self.assertNotEqual(key, baseline[1])


class ProducerProvenance(unittest.TestCase):
    def setUp(self):
        self.contract = BuildContract(
            backend="future",
            platform="linux",
            arch="arm64",
            producer="native",
            cpu_profile="portable",
            compiler={"cxx": "clang 18"},
            abi={"libc": "1"},
            flags={},
            revisions={"upstream": "a"},
            dependencies={},
            patches={},
            recipe_revisions={"library": 1},
        )

    def test_exact_sources_and_checkout(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = root / "producer.py"
            source.write_bytes(b"# first\r\n")

            def capture():
                return Producer.capture(root, [source.name], sdk.digest)

            archive = capture()
            self.assertIsNone(archive.revision)
            self.assertIsNone(archive.dirty)
            (root / ".git").mkdir()
            with mock.patch.object(
                subprocess,
                "check_output",
                side_effect=[
                    "a" * 40,
                    b"",
                    "a" * 40,
                    b"",
                    "a" * 40,
                    b" M producer.py",
                    "a" * 40,
                    b" M producer.py",
                    "b" * 40,
                    b" M producer.py",
                ],
            ):
                clean = capture()
                self.assertEqual(clean, capture())
                dirty = capture()
                source.write_bytes(b"# first\n")
                edited = capture()
                revised = capture()
            self.assertFalse(clean.dirty)
            self.assertTrue(dirty.dirty)
            self.assertEqual(clean.sources, dirty.sources)
            self.assertNotEqual(dirty.sources, edited.sources)
            self.assertEqual(
                dict(edited.sources)[source.name], hashlib.sha256(b"# first\n").hexdigest()
            )
            self.assertNotEqual(edited.revision, revised.revision)
            records = [p.record(self.contract, {}, {}) for p in (clean, dirty, edited, revised)]
            self.assertEqual(len({json.dumps(r, sort_keys=True) for r in records}), 4)
            self.assertEqual(
                {r["compatibility"]["fingerprint"] for r in records}, {self.contract.fingerprint()}
            )

    def test_detached_evidence(self):
        producer = Producer("a" * 40, False, (("producer.py", "b" * 64),))
        env = {"image": "host"}
        tools = {"cmake": "3.30"}
        record = producer.record(self.contract, env, tools)
        snapshot = json.dumps(record, sort_keys=True)
        self.assertEqual(record["provenance_version"], 1)
        self.assertEqual(record["compatibility"]["version"], self.contract.VERSION)
        env.clear()
        tools.clear()
        self.contract.compiler.clear()
        self.contract.abi.clear()
        self.contract.recipe_revisions.clear()
        self.assertEqual(snapshot, json.dumps(record, sort_keys=True))


class ManifestProvenance(unittest.TestCase):
    def setUp(self):
        self.stage = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.manifest = self.stage / "manifest.json"
        for component in sdk.LAYOUT["maplibre"]:
            (self.stage / component).mkdir()
        (self.stage / "lib/archive").write_bytes(b"fixture")
        self.enterContext(mock.patch.multiple(sdk, NATIVE=True, TERMUX=False))
        self.enterContext(mock.patch.object(sdk, "compiler_version", return_value="clang 18"))
        self.enterContext(mock.patch.object(sdk, "abi", return_value={"libc": "1"}))
        self.enterContext(mock.patch.object(sdk, "query", return_value="1"))
        identity = sdk.identity("maplibre")
        self.snapshot = sdk.producer_snapshot(identity)
        self.meta = dict(
            identity=identity,
            abi=identity["abi"],
            version=identity["compiler"],
            image="host",
            files=sdk.inventory(self.stage),
        )

    def test_manifest_bound_evidence(self):
        key = sdk.key("maplibre")
        expected = sdk.write_manifest(self.stage, self.meta, self.snapshot)
        sealed = self.manifest.read_bytes()
        record = json.loads(sealed)["provenance"]
        self.assertEqual(record["sources"]["scripts/sdk.py"], sdk.digest(ROOT / "scripts/sdk.py"))
        self.assertEqual(record["revision"], self.snapshot.revision)
        self.assertEqual(
            record["recipe_revisions"], {"maplibre": compatibility.RECIPES["native", "maplibre"]}
        )
        self.assertEqual(record["environment"]["image"], "host")
        self.assertEqual(record["toolchain"]["compiler"]["cxx"], "clang 18")
        with (
            mock.patch.object(Producer, "capture", side_effect=AssertionError),
            mock.patch.object(BuildContract, "fingerprint", side_effect=AssertionError),
        ):
            self.assertEqual(sdk.verify("maplibre", self.stage, expected), self.meta["identity"])
            self.assertEqual(key, sdk.key("maplibre"))
        with self.assertRaises(FileExistsError):
            sdk.write_manifest(self.stage, self.meta, self.snapshot)
        self.assertEqual(sealed, self.manifest.read_bytes())
        self.meta["provenance"]["revision"] = "tampered"
        self.manifest.write_text(json.dumps(self.meta, sort_keys=True, indent=2) + "\n")
        with self.assertRaisesRegex(ValueError, "manifest SHA-256"):
            sdk.verify("maplibre", self.stage, expected)

    def test_container_seal_uses_host_snapshot(self):
        image = "sha256:" + "b" * 64
        abi = {
            "__x86_64__" if sdk.ARCH == "amd64" else "__aarch64__": "1",
            "__linux__": "1",
            "__GLIBC__": "2",
            "__GLIBC_MINOR__": "39",
            "__SIZEOF_POINTER__": "8",
            "_GLIBCXX_RELEASE": "13",
            "_GLIBCXX_USE_CXX11_ABI": "1",
        }
        with mock.patch.object(sdk, "NATIVE", False):
            snapshot = sdk.producer_snapshot(sdk.identity("maplibre"))
            env = dict(
                FORGE_IMAGE_ID=image,
                CXX="g++",
                FORGE_PRODUCER_SNAPSHOT=json.dumps(
                    [snapshot.revision, snapshot.dirty, snapshot.sources]
                ),
            )
            with (
                mock.patch.dict(os.environ, env),
                mock.patch.object(sdk, "Path", return_value=self.stage),
                mock.patch.object(sdk, "abi", return_value=abi),
                mock.patch.object(
                    subprocess, "check_output", return_value=sdk.LOCK["NATIVE_GCC_VERSION"]
                ),
                mock.patch.object(Producer, "capture", side_effect=AssertionError),
            ):
                sdk.seal("maplibre")
            record = json.loads(self.manifest.read_text())["provenance"]
            self.assertEqual(record["environment"]["image"], image)
            self.assertEqual(record["sources"], dict(snapshot.sources))
            self.assertIn(sdk.IMAGE, record["sources"])
            self.assertEqual(record["revision"], snapshot.revision)

    def test_source_drift_blocks_sealing(self):
        changed = replace(
            self.snapshot, sources=tuple((k, "0" * 64) for k, _ in self.snapshot.sources)
        )
        with self.assertRaisesRegex(ValueError, "source changed"):
            sdk.write_manifest(self.stage, self.meta, changed)
        self.assertFalse(self.manifest.exists())

    def test_osg_link_uses_verified_manifest(self):
        with (
            mock.patch.object(sdk, "ROOT", self.stage),
            mock.patch.object(sdk, "key", return_value="osg"),
        ):
            folder = self.stage / "osg"
            folder.mkdir()
            manifest = folder / "manifest.json"
            manifest.write_text("{}")
            dep = dict(identity={"recipe": "legacy"}, manifest_sha256=sdk.digest(manifest))
            self.assertEqual(sdk.osg_compatibility(dep), "schema2:legacy")
            link = {"version": 1, "fingerprint": "a" * 64}
            for revision in ("first", "second"):
                manifest.write_text(
                    json.dumps({"provenance": {"revision": revision, "compatibility": link}})
                )
                with self.assertRaisesRegex(ValueError, "manifest changed"):
                    sdk.osg_compatibility(dep)
                dep["manifest_sha256"] = sdk.digest(manifest)
                self.assertEqual(sdk.osg_compatibility(dep), "v1:" + link["fingerprint"])


class GraphicsCompatibility(unittest.TestCase):
    def contract(self, name, native=True, termux=False, profile="portable", **changes):
        inputs = dict(
            platform="android" if termux else "linux",
            arch="arm64",
            producer="native" if native else "container",
            cpu_profile=profile,
            lock=sdk.LOCK,
            digest=sdk.digest,
            compiler={"cxx": "clang 18"} if native else {},
            abi={"libc": "1"} if native else {},
            flags={"CFLAGS": ["-O2"]},
            dependencies={"openscenegraph": "a" * 64} if native and name == "osgearth" else {},
        )
        return compatibility.graphics_contract(name, **(inputs | changes))

    def test_graphics_matrix(self):
        for case in IdentityFingerprint.cases:
            name, native, termux, profile = case
            with self.subTest(case=case):
                contract = self.contract(*case)
                baseline = contract.fingerprint()
                self.assertEqual(baseline, self.contract(*case).fingerprint())
                for pin in (
                    "OPENSCENEGRAPH_REV",
                    "OSGEARTH_REV",
                    "MAPLIBRE_REV",
                    "CESIUM_REV",
                    "VCPKG_REV",
                    "NATIVE_BASE",
                    "NATIVE_SNAPSHOT",
                    "NATIVE_GCC_VERSION",
                    "NATIVE_GLIBC",
                    "FORGE_CI_VERSION",
                ):
                    relevant = (
                        pin == name.upper() + "_REV"
                        or (not native and pin.startswith("NATIVE_"))
                        or (name == "cesium" and pin == "VCPKG_REV")
                    )
                    with self.subTest(pin=pin):
                        other = self.contract(*case, lock={**sdk.LOCK, pin: "changed"})
                        self.assertEqual(baseline != other.fingerprint(), relevant)
                if profile == "arm64-lse":
                    self.assertIn("-march=armv8-a+lse", contract.flags["CXXFLAGS"])
                    self.assertNotEqual(baseline, self.contract(name, native, termux).fingerprint())
                expected = set()
                if native and name in sdk.globe.UPSTREAM:
                    expected.add(name + ".patch")
                elif termux:
                    expected.add("termux-thread.patch")
                self.assertEqual(set(contract.patches), expected)

    def test_recipe_isolation(self):
        osg = self.contract("openscenegraph").fingerprint()
        earth = self.contract("osgearth").fingerprint()
        with mock.patch.dict(compatibility.RECIPES, {("native", "osgearth"): 2}):
            self.assertEqual(osg, self.contract("openscenegraph").fingerprint())
            self.assertNotEqual(earth, self.contract("osgearth").fingerprint())
        changed = self.contract("osgearth", dependencies={"openscenegraph": "b" * 64})
        self.assertNotEqual(earth, changed.fingerprint())
        with self.assertRaisesRegex(ValueError, "OpenSceneGraph"):
            self.contract("osgearth", dependencies={})

    def test_python_edits_and_patch_content(self):
        with tempfile.TemporaryDirectory() as tmp, mock.patch.object(sdk.globe, "HERE", Path(tmp)):
            patch = Path(tmp) / "osgearth.patch"
            patch.write_text("first")
            source = Path(tmp) / "globe.py"
            source.write_text("def report(): return 1")
            baseline = self.contract("osgearth", profile="arm64-lse").fingerprint()
            for edit in ("def report():\n    return 1", "# comment", "def log(): pass"):
                source.write_text(edit)
                self.assertEqual(
                    baseline, self.contract("osgearth", profile="arm64-lse").fingerprint()
                )
            patch.write_text("second")
            self.assertNotEqual(
                baseline, self.contract("osgearth", profile="arm64-lse").fingerprint()
            )

    def test_conflicting_pins(self):
        for inputs in (
            dict(compiler={"gcc": "wrong"}),
            dict(abi={"glibc": "wrong"}),
            dict(dependencies={"base": "wrong"}),
        ):
            with self.subTest(inputs=inputs), self.assertRaisesRegex(ValueError, "Conflicting"):
                self.contract("cesium", native=False, **inputs)

    def test_invalid_targets(self):
        for name, native, termux in (
            ("cesium", False, False),
            ("maplibre", True, True),
            ("osgearth", False, False),
            ("maplibre", False, False),
        ):
            with self.subTest(name=name, native=native), self.assertRaises(ValueError):
                self.contract(name, native, termux, "arm64-lse")
        with self.assertRaises(ValueError):
            self.contract("openscenegraph", profile="arm64-lse", flags={"CFLAGS": ["-mcpu=native"]})


class Lifecycle(unittest.TestCase):
    def test_development_install_reuses_build_and_stops_on_failure(self):
        with tempfile.TemporaryDirectory() as temp, mock.patch.object(sdk, "run") as run:
            build = Path(temp).resolve()
            prefix = build / "prefix"
            cache = build / "CMakeCache.txt"
            cache.write_text("CMAKE_HOME_DIRECTORY:INTERNAL=/other\n")
            with self.assertRaises(ValueError):
                sdk.install_development(build, prefix, "2")
            run.assert_not_called()
            cache.write_text(f"CMAKE_HOME_DIRECTORY:INTERNAL={ROOT}\n")
            run.side_effect = [None, subprocess.CalledProcessError(1, "cmake")]
            with self.assertRaises(subprocess.CalledProcessError):
                sdk.install_development(build, prefix, "2")
            self.assertEqual(run.call_count, 2)
            run.reset_mock(side_effect=True)
            sdk.install_development(build, prefix, "2")
            self.assertEqual(
                run.call_args_list,
                [
                    mock.call("cmake", "-S", ROOT, "-B", build),
                    mock.call(
                        "cmake",
                        "--build",
                        build,
                        "--target",
                        "earthforge_development",
                        "--parallel",
                        "2",
                    ),
                    mock.call(
                        "cmake",
                        "--install",
                        build,
                        "--prefix",
                        prefix,
                        "--component",
                        "Development",
                    ),
                ],
            )

    def test_cpu_profile_selection(self):
        with mock.patch.dict(os.environ, {}, clear=True):
            self.assertEqual(host.select_cpu_profile(), "portable")
            with mock.patch.object(host, "arm64_lse_available", return_value=True):
                self.assertEqual(host.select_cpu_profile("arm64-lse"), "arm64-lse")
                with mock.patch.dict(os.environ, EARTHFORGE_CPU_PROFILE="arm64-lse"):
                    self.assertEqual(host.select_cpu_profile(), "arm64-lse")
                    self.assertEqual(host.select_cpu_profile("portable"), "portable")
            with mock.patch.object(host, "arm64_lse_available", return_value=False):
                with self.assertRaisesRegex(ValueError, "HWCAP_ATOMICS"):
                    host.select_cpu_profile("arm64-lse")
            with self.assertRaisesRegex(ValueError, "Unknown CPU profile"):
                host.select_cpu_profile("invalid")

    def test_lse_rejects_non_arm64(self):
        with mock.patch.object(host, "ARCH", "amd64"):
            self.assertFalse(host.arm64_lse_available())

    def test_lse_compiler_flags(self):
        sdk.globe.check_lse_flags(["-O3", "-march=armv8-a+lse"])
        for flags in (
            [],
            ["-march=armv8-a"],
            ["-march=armv8-a+lse", "-mcpu=cortex-a53"],
            ["-march=armv8-a+lse", "-march=armv8-a"],
        ):
            with self.assertRaises(ValueError):
                sdk.globe.check_lse_flags(flags)

    def test_cpu_profile_identity(self):
        with (
            mock.patch.object(sdk, "NATIVE", True),
            mock.patch.object(sdk, "abi", return_value={}),
            mock.patch.object(sdk, "compiler_version", return_value="test"),
            mock.patch.object(sdk, "query", return_value="1"),
        ):
            with mock.patch.object(sdk, "CPU_PROFILE", "portable"):
                portable = sdk.key("openscenegraph")
                self.assertNotIn("cpu_profile", sdk.identity("openscenegraph"))
            with (
                mock.patch.object(sdk, "CPU_PROFILE", "arm64-lse"),
                mock.patch.object(sdk, "select_cpu_profile", return_value="arm64-lse"),
            ):
                self.assertNotEqual(portable, sdk.key("openscenegraph"))
                self.assertEqual(sdk.identity("openscenegraph")["cpu_profile"], "arm64-lse")
                with self.assertRaises(ValueError):
                    sdk.identity("maplibre")

    def test_platform_diagnostics(self):
        data = json.loads(subprocess.check_output([ROOT / "scripts/setup_native.sh", "--doctor"]))
        self.assertEqual(data["arch"], sdk.ARCH)
        self.assertGreaterEqual(data["cores"], data["recommended_jobs"])
        self.assertGreater(data["recommended_jobs"], 0)
        self.assertIn("x11", data["libraries"])
        self.assertIn("ccache", data["tools"])

    def test_ndk_is_not_termux(self):
        self.assertFalse(native_termux({"ANDROID_NDK_HOME": "/opt/ndk", "PREFIX": "/usr"}))
        self.assertTrue(native_termux({"PREFIX": "/data/data/com.termux/files/usr"}))
        self.assertTrue(native_termux({"PREFIX": "/custom", "TERMUX_VERSION": "1"}))

    def test_termux_plan(self):
        env = dict(os.environ, PREFIX="/data/data/com.termux/files/usr", TERMUX_VERSION="test")
        plan = subprocess.check_output(
            [ROOT / "scripts/setup_host.sh", "--osgearth", "--print"], text=True, env=env
        )
        self.assertIn("Plan only", plan)
        self.assertIn("libxinerama", plan)
        self.assertNotIn("build-essential", plan)
        self.assertNotIn("sudo", plan)

    def test_isolated_identities(self):
        with (
            mock.patch.object(sdk, "NATIVE", True),
            mock.patch.object(sdk, "abi", return_value={}),
            mock.patch.object(sdk, "compiler_version", return_value="test"),
            mock.patch.object(sdk, "query", return_value="1"),
        ):
            first = sdk.key("openscenegraph")
            with mock.patch.dict(sdk.LOCK, FORGE_CI_VERSION="other", OSGEARTH_REV="other"):
                self.assertEqual(first, sdk.key("openscenegraph"))
            with mock.patch.dict(sdk.LOCK, OPENSCENEGRAPH_REV="other"):
                self.assertNotEqual(first, sdk.key("openscenegraph"))
            with mock.patch.object(
                sdk, "osg_dependency", return_value={"manifest_sha256": "a"}
            ) as dep:
                earth = sdk.key("osgearth")
                dep.return_value = {"manifest_sha256": "b"}
                self.assertNotEqual(earth, sdk.key("osgearth"))

    def test_atomic_config_rejects_volatile_or_conflicting_backends(self):
        with tempfile.TemporaryDirectory() as tmp:
            header = Path(tmp) / "Config"
            define = "#define _OPENTHREADS_ATOMIC_USE_"
            for text in (
                "",
                "/* #undef _OPENTHREADS_ATOMIC_USE_GCC_BUILTINS */",
                define + "MUTEX",
                define + "GCC_BUILTINS\n" + define + "SUN",
            ):
                header.write_text(text)
                with self.assertRaisesRegex(ValueError, "atomic configuration"):
                    sdk.globe.atomic_config(header)

    def test_atomic_provenance_and_downstream_identity(self):
        with (
            tempfile.TemporaryDirectory() as tmp,
            mock.patch.object(sdk, "NATIVE", True),
            mock.patch.object(sdk, "abi", return_value={}),
            mock.patch.object(sdk, "compiler_version", return_value="test"),
            mock.patch.object(sdk, "query", return_value="1"),
        ):
            folder = Path(tmp)
            header = folder / "prefix/include/OpenThreads/Config"
            header.parent.mkdir(parents=True)
            header.write_text("#define _OPENTHREADS_ATOMIC_USE_GCC_BUILTINS\n")
            first = sdk.sealed_identity("openscenegraph", folder)
            sdk.globe.bind_atomic_workspace(folder, first["openthreads"])
            (folder / "old.o").write_bytes(b"fixture")
            sdk.globe.bind_atomic_workspace(folder, first["openthreads"])
            header.write_text(header.read_text() + "// changed generated config\n")
            second = sdk.sealed_identity("openscenegraph", folder)
            self.assertNotEqual(first, second)
            with self.assertRaisesRegex(ValueError, "configuration changed"):
                sdk.globe.bind_atomic_workspace(folder, second["openthreads"])
            with mock.patch.object(sdk, "osg_dependency", return_value={"identity": first}) as dep:
                before = sdk.key("osgearth")
                dep.return_value = {"identity": second}
                self.assertNotEqual(before, sdk.key("osgearth"))

    def test_unmarked_objects_cannot_be_adopted(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp)
            (build / "bad.o").write_bytes(b"fixture")
            with self.assertRaisesRegex(ValueError, "provenance"):
                sdk.globe.bind_atomic_workspace(build, {"config_sha256": "a" * 64})
            self.assertFalse((build / ".forge-openthreads").exists())

    def test_absent_osg_receipt(self):
        with (
            tempfile.TemporaryDirectory() as tmp,
            mock.patch.object(sdk, "ROOT", Path(tmp)),
            mock.patch.object(sdk, "key", return_value="fixture"),
        ):
            with self.assertRaisesRegex(ValueError, "receipt"):
                sdk.osg_dependency()

    def test_unsafe_links(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = Path(tmp)
            (folder / "link").symlink_to(ROOT)
            with self.assertRaisesRegex(ValueError, "Non-relocatable"):
                sdk.inventory(folder)

    def test_adoption_rejects_wrong_source(self):
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            (work / "CMakeCache.txt").write_text("CMAKE_HOME_DIRECTORY:INTERNAL=/unrelated\n")
            with self.assertRaisesRegex(ValueError, "CMAKE_HOME_DIRECTORY"):
                sdk.globe.check_cache(work / "source", work, "openscenegraph", None, sdk.abi)

    def test_candidate_and_relocation(self):
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            candidate = work / "libosg.so"
            sealed = work / "sealed"
            candidate.write_bytes(b"abc")
            sealed.write_bytes(b"abc")
            self.assertTrue(sdk.globe.same_file(candidate, sealed))
            sealed.write_bytes(b"xyz")
            self.assertFalse(sdk.globe.same_file(candidate, sealed))
            prefix = work / "prefix"
            prefix.mkdir()
            cache = {
                lib.upper() + "_LIBRARY_RELEASE": str(work / f"lib{lib}.so")
                for lib in sdk.globe.COMPONENTS
            }
            target = prefix / "targets.cmake"
            target.write_text(str(candidate))
            sdk.globe.relocate(prefix, cache, work, work / "osg")
            self.assertEqual(target.read_text(), "${OSG_DIR}/lib/libosg.so")

    def test_graph_rejects_regeneration_and_over_budget(self):
        for plan in ("cmake --regenerate-during-build", "c++ -c sample.cpp"):
            with mock.patch.object(sdk.globe, "output", side_effect=["command", plan]):
                with self.assertRaises(ValueError):
                    sdk.globe.inspect_graph(ROOT, 0)

    @unittest.skipUnless(shutil.which("ninja") and shutil.which("c++"), "Ninja and C++ required")
    def test_incremental_ninja(self):
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            (work / "test.cpp").write_text("int value;\n")
            (work / "build.ninja").write_text(
                "rule cc\n  command = c++ -std=c++17 -c $in -o $out\nbuild test.o: cc test.cpp\n"
            )
            with self.assertRaisesRegex(ValueError, "budget"):
                sdk.globe.inspect_graph(work, 0)
            signature = sdk.globe.inspect_graph(work, 1)
            subprocess.run(["ninja", "-C", work], check=True)
            self.assertEqual(signature, sdk.globe.inspect_graph(work, 0))

    def test_tiles_and_globe_teardown_are_independent(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            (directory / "local.earth").write_text('<map version="2"></map>')
            sdk.qualification.tiles_fixture(directory)
            tile = json.loads((directory / "tileset.json").read_text())["root"]
            self.assertEqual((directory / tile["content"]["uri"]).read_bytes()[:4], b"glTF")
            hierarchy = json.loads((directory / "hierarchy.json").read_text())["root"]
            self.assertEqual(hierarchy["refine"], "REPLACE")
            self.assertGreater(hierarchy["geometricError"], 0)
            self.assertEqual(hierarchy["children"][0]["geometricError"], 0)
            self.assertEqual(
                (directory / hierarchy["children"][0]["content"]["uri"]).read_bytes()[:4], b"glTF"
            )
            args = mock.Mock(seconds=1, repeat=2)
            with mock.patch.object(
                subprocess,
                "run",
                side_effect=[
                    mock.Mock(returncode=status, stdout="") for status in (0, -11, 0, 0, 0, 0)
                ],
            ) as run:
                with self.assertRaisesRegex(ValueError, "--tiles.*-11"):
                    sdk.qualification.graphics(["probe", "--graphics"], args, {}, directory)
                self.assertEqual(
                    [call.args[0][1] for call in run.call_args_list],
                    ["--graphics", "--tiles", "--hierarchy"] * 2,
                )

    def test_streaming_acceptance(self):
        paths = [
            "/stream.json",
            "/root.glb",
            "/left.glb",
            "/right.glb",
            "/left-leaf.glb",
            "/right-leaf.glb",
        ]
        requests = list(zip(paths, (99.0, 99.1, 110.1, 110.2, 120.1, 120.2), strict=True))
        transfers = [(p, 10, t, t + 0.1) for p, t in requests]
        sizes = dict.fromkeys(paths, 10)
        log = "\n".join(
            f"STREAM phase={i} monotonic_s={100 + i * 10}.0\n"
            f"PASS hierarchy phase={i} refinement_ms=100.0\n"
            f"phase_end={i} VmRSS: 1000 kB"
            for i in range(9)
        )
        validate = sdk.qualification.validate_streaming
        self.assertEqual(validate(log, requests, transfers, sizes, 0), 0)
        for bad in (
            requests + [requests[-1]],
            requests[:-1],
            requests[:2] + [(paths[2], 105.0)] + requests[3:],
            requests[:2] + [(paths[2], 150.0)] + requests[3:],
            requests[:-1] + [("/unexpected", 120.0)],
        ):
            with self.assertRaises(ValueError):
                validate(log, bad, transfers, sizes, 0)
        with self.assertRaisesRegex(ValueError, "Incomplete"):
            validate(log, requests, transfers[:-1] + [(paths[-1], 9, 120.2, 120.3)], sizes, 0)
        with self.assertRaisesRegex(ValueError, "RSS growth"):
            validate(
                log.replace("phase_end=6 VmRSS: 1000", "phase_end=6 VmRSS: 1100"),
                requests,
                transfers,
                sizes,
                99,
            )

    def test_shader_failure_rejects_successful_exit(self):
        args = mock.Mock(seconds=1, repeat=1)
        for log in (
            'VERTEX glCompileShader "main(vertex)" FAILED',
            "glLinkProgram GDALImageLayer FAILED",
            "[VirtualProgram] Program will not link!",
            "ASSERTION FAILURE (createMains @ ShaderFactory.cpp:360)",
        ):
            with self.subTest(log=log):
                with mock.patch.object(
                    subprocess,
                    "run",
                    return_value=subprocess.CompletedProcess(["probe"], 0, stdout=log),
                ):
                    with self.assertRaisesRegex(ValueError, "shader/state failure"):
                        sdk.qualification.graphics(["probe"], args, {}, ROOT)
        with mock.patch.object(
            subprocess,
            "run",
            return_value=subprocess.CompletedProcess(["probe"], 0, stdout="fps=60"),
        ):
            sdk.qualification.graphics(["probe"], args, {}, ROOT)

    def test_shutdown_failure_is_not_hidden_by_retry(self):
        args = mock.Mock(seconds=1, repeat=2)
        with mock.patch.object(
            subprocess,
            "run",
            side_effect=[mock.Mock(returncode=-11, stdout=""), mock.Mock(returncode=0, stdout="")],
        ) as run:
            with self.assertRaisesRegex(ValueError, "-11"):
                sdk.qualification.graphics(["probe"], args, {}, ROOT)
            self.assertEqual(run.call_count, 2)

    @unittest.skipIf(sdk.NATIVE, "Container identity fixture")
    def test_workspace_identity(self):
        first = sdk.workspace("maplibre", "sha256:" + "a" * 64)
        self.assertEqual(first, sdk.workspace("maplibre", "sha256:" + "a" * 64))
        self.assertNotEqual(first, sdk.workspace("maplibre", "sha256:" + "b" * 64))
        self.assertNotEqual(first, sdk.workspace("osgearth", "sha256:" + "a" * 64))
        self.assertTrue(first.is_relative_to(sdk.ROOT / "work"))

    @unittest.skipIf(sdk.NATIVE, "Container ABI fixture")
    def test_import_integrity_and_cleanup(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "source"
            cache = Path(tmp) / "store"
            env = dict(os.environ, EARTHFORGE_SDK_ROOT=str(cache), CONTAINER_ENGINE="forbidden")

            def invoke(*args, success=True):
                result = subprocess.run(
                    [ROOT / "scripts/setup_native.sh", "--osgearth", *args],
                    env=env,
                    text=True,
                    capture_output=True,
                )
                self.assertEqual(result.returncode == 0, success, result.stderr)

            invoke("--dry-run")
            self.assertFalse(cache.exists())
            (source / "prefix").mkdir(parents=True)
            (source / "prefix/lib").write_text("fixture")
            manifest = source / "manifest.json"
            (source / "OpenThreads.Config").write_text(
                "#define _OPENTHREADS_ATOMIC_USE_GCC_BUILTINS\n"
            )
            meta = dict(
                identity=sdk.sealed_identity("osgearth", source),
                files=sdk.inventory(source),
                abi={
                    "__x86_64__" if sdk.ARCH == "amd64" else "__aarch64__": "1",
                    "__linux__": "1",
                    "__GLIBC__": "2",
                    "__GLIBC_MINOR__": "39",
                    "__SIZEOF_POINTER__": "8",
                    "_GLIBCXX_RELEASE": "13",
                    "_GLIBCXX_USE_CXX11_ABI": "1",
                },
                version="13.3.0",
                image="sha256:" + "a" * 64,
            )
            manifest.write_text(json.dumps(meta))
            invoke("--import", str(source), "--sha256", "0" * 64, success=False)
            invoke("--import", str(source), "--sha256", sdk.digest(manifest))
            invoke("--verify")
            invoke("--export", str(Path(tmp) / "export"))
            installed = cache / sdk.key("osgearth")
            (installed / "prefix/lib").write_text("changed")
            invoke("--verify", success=False)
            invoke("--clean", success=False)
            self.assertTrue(installed.exists())
            invoke("--clean", "--confirm")
            self.assertTrue(source.exists())
            self.assertFalse(installed.exists())
            meta["identity"]["arch"] = "wrong"
            manifest.write_text(json.dumps(meta))
            invoke("--import", str(source), "--sha256", sdk.digest(manifest), success=False)


if __name__ == "__main__":
    unittest.main()

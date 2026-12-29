# Shared native build infrastructure

## Audit for MAR-122

| Existing source | Reuse decision |
|---|---|
| [OpenRoadCode MapLibre container](https://github.com/markisrt4/OpenRoadCode/tree/122937cd44fd3a5790bb4cb313849ae3f0bcd5c8/development/containers/maplibre) | Keep the Linux OpenGL, Wayland and EGL settings, GCC, Ninja and ORC archive layout. Build mbgl-core with the headless frontend. GLFW application and debugger scripts stay in ORC. |
| [ORC map builder](https://github.com/markisrt4/OpenRoadCode/tree/122937cd44fd3a5790bb4cb313849ae3f0bcd5c8/tools/map_builder) | Consume its schema-2 deployment directly. Keep its toolchain lock and geographic processing upstream. Reuse CONTAINER_ENGINE selection. |
| [Forge native images](https://github.com/markisrt4/ForgeMetalWare/tree/27d9a8abe0a678214e0088fb363df432d52f2fb8/development/containers/native) | Use the Ubuntu native toolchain profile, separate writable build mount, read-only checkout and offline quality execution. The example GHCR digest is fictional. This consumer pins the Ubuntu index and snapshot and runs the existing pinned Forge CLI. Hosted image approval stays with the trusted Forge registry. |
| EarthForge installers and cmake/sdk-probe | Retain one recipe per backend, the existing dependency manifest and a consumer link probe. All public installer names dispatch to one driver. |

This change is confined to EarthForge. Other repositories can adopt the artifacts
without modifying the producer. Existing ORC scripts remain untouched. Unsealed
build trees and arbitrary parent targets cannot establish the required provenance.

## Container producer and lifecycle

For the direct Linux or Termux workflow see [native qualification](native-qualification.md).

Use Python 3.11+ on native Linux x86-64 or ARM64. Building needs Docker or
Podman. Set CONTAINER_ENGINE=podman for rootless Podman. Use BUILD_JOBS to set
SDK build concurrency. Package operations run in the builder. On a host,
scripts/setup-host.sh only lists packages unless the maintainer explicitly
approves --install. The SDK coordinator never invokes host apt or creates a host
environment. A separate trust-bootstrap stage uses the pinned base image's
signed Ubuntu archive to obtain the CA bundle before accessing the HTTPS
snapshot. Only the bundle crosses stages; the final image installs packages
from the pinned snapshot. The bootstrap trust bundle can change with Ubuntu
archive updates; TLS and APT signature verification remain enabled. APT index
fetch failures are fatal.

```bash
export EARTHFORGE_SDK_ROOT="$PWD/.sdk"
scripts/earthforge-sdk --all --dry-run
scripts/earthforge-sdk --maplibre
scripts/earthforge-sdk --maplibre --status
scripts/earthforge-sdk --maplibre --verify
scripts/earthforge-sdk --maplibre --export "$PWD/build/maplibre-export"
```

Select --osgearth or --cesium individually, combine switches, or use --all.
Status and verification read the entire inventory and return nonzero for a
missing or inconsistent selection. Add --compiler g++ to compare a local
toolchain. The plan creates no files. Normal setup reuses verified directories
and fails on corruption. Cleanup requires exactly one current identity, for
example `scripts/earthforge-sdk --osgearth --clean --confirm`. Preview with
--dry-run in place of --confirm. Cleanup leaves other revisions, locks, datasets,
exports and engine caches alone. Stop active consumers first.

## Artifact contract

[dependencies.env](../dependencies.env) pins source commits, vcpkg, the Ubuntu
multi-platform digest, apt snapshot and GCC version. The container identity includes the selected recipe, base, snapshot, toolchain and applicable source pins. Producers use the
local image ID resolved after image creation. Each payload records that ID,
platform, compiler version, glibc and libstdc++ ABI, file SHA-256 values and
relative symlink targets. A staged link probe must succeed before promotion.
Native builds on each architecture avoid cross-compiling or emulating graphics.
The workflow's native dispatch input selects both GitHub runner architectures.

Treat the producer and local cache as trusted. A local receipt detects accidental
changes. For distribution obtain the manifest SHA-256 independently from the
trusted producer. A checksum accompanying an untrusted download cannot prove
authenticity. Never invent a release checksum before the build. Copy the exported
directory preserving relative links, or extract the trusted CI SDK archive to
a fresh directory. Import with the approved digest.

```bash
scripts/earthforge-sdk --maplibre --import "$SDK_DIRECTORY" --sha256 "$APPROVED_MANIFEST_SHA256"
```

Share an absolute EARTHFORGE_SDK_ROOT between checkouts of the same recipe.
A second Forge consumer can include the producer checkout's cmake/NativeSDK.cmake
and call earthforge_maplibre_sdk(), earthforge_osgearth_sdk() or
earthforge_cesium_sdk() with that store selected. CMake invokes the matching
driver, checks the active compiler, then exposes mbgl-core, osgEarth::osgEarth
or CesiumGeospatial. Configure afresh when switching roots. Use the same pinned
build profile for transitive system libraries. A new lock or recipe needs a
new producer run. SDK archive publication is separate from runtime packaging.

## Runtime deployment

The [viewer guide](viewer.md) describes packaging and launch. The archive
contains the launcher, native executable, boundary fixtures, MathForge license and SDK provenance,
notices and any required osgEarth shared library. It omits compilers, SDK trees,
build tools, Forge CI and container software. A matching Ubuntu 24.04 target
provides SDL2, graphics drivers and the system libraries
listed in share/runtime-libraries.txt. Check the archive SHA-256 before
extraction. Keep system security updates current. Builder snapshot changes
require deliberate lock review.

Use a trusted, immutable ORC build-output directory or deployed equivalent.
EarthForge checks the manifest shape, required asset locations, SQLite headers
and local style inputs. Full tile coverage, provenance and geographic validation
remain the map builder's responsibility. MapLibre uses local MBTiles and glyphs.
Globe adapters consume the boundary subset. Routing graphs, elevation, imagery
and building packs remain outside this adapter.

## Incremental SDK recovery

Production mounts a persistent `work/<SDK identity>/<builder image hash>` directory
at `/native-work`. Source checkouts, build trees and available ccache state survive
failed packaging and link probes. Retry the same setup command; Ninja reuses
completed objects. Each attempt packages into a fresh staging payload and only
publishes after verification and the consumer link probe. Recipe or image changes
select a new workspace. Work directories are not SDK artifacts and are not removed
by published SDK cleanup. Stop active builds before manually removing a work tree.
The pinned MapLibre vendor recipe disables FastPFOR; only the MLT archive is exported.

## Theme serialization

The typed theme and entity registry build with the C++20 core. GeoJSON,
ORC and MapLibre configurations reuse the existing nlohmann/json dependency
for theme import and export. Core consumers can explicitly select
`-DEARTHFORGE_ENABLE_THEME_JSON=ON` with that same package available.
The target publishes `EARTHFORGE_THEME_JSON` when serialization is linked.
Reuse existing verified native artifacts. No vendor SDK recipe changed.

## Optional MVT archive decoding

[Shared geography](shared-geography.md#optional-data-adapter-and-derived-cache)
documents the native reader and optional GDAL reference. The vector target
defaults off outside the native matrix and packaging jobs. Existing renderer
profiles include SQLite and zlib development headers. For a standalone
provisioned environment provide SQLite3, zlib and nlohmann/json 3.10 or
newer. On Debian these correspond to `libsqlite3-dev`, `zlib1g-dev` and
`nlohmann-json3-dev`. On Termux use the provisioned equivalents and clang++.
Only reference builds require GDAL 3.1+ with the MVT driver. A backend
can independently bring a transitive GDAL dependency.

The SDK driver selects backend-specific pins and recipe inputs from the
checkout. MathForge has its own revision, compiler, flags and ABI identity.
The native osgEarth recipe hashes `scripts/sdk/globe.py` and
`scripts/sdk/globe_osgearth.py`. The arm64-lse OSG recipe also hashes
the shared builder after normalizing one exact osgEarth dispatch block.
Preserve these files byte-for-byte until a coordinated recipe change.
Host diagnostics and qualification scripts are outside these recipe hashes.
Consumer-only vector pins live in
`third_party/dependencies.env`. The vector target checks the protozero
revision and SHA-256 of the concatenated lowercase SHA-256 header digests
in filename order. Updating requires reviewing the upstream source,
retaining both licenses, reapplying the marked tenth-byte overflow check,
and updating the revision and digest together. Headers are private to
the adapter. Normal configuration and compilation require no download.
Globe rendering uses the tessellator from the existing OpenSceneGraph
distribution through its osgUtil component. No SDK pins or recipes changed.

### Deferred EF-I05 issues

- **Termux benchmark selection.** EARTHFORGE_CI_NATIVE unconditionally enables
  Linux benchmarks, overriding the viewer preset and explicit OFF. Unset it
  for local Termux configuration. Verify a future fix with a Termux native
  selection and a Linux benchmark configuration.
- **Native runtime paths.** Executables launched directly may miss SDK libraries
  and OSG plugins. Use the SDK driver's scoped --run environment or verified
  --paths prefixes for LD_LIBRARY_PATH and OSG_LIBRARY_PATH. Align viewer,
  probe and test launchers and verify all three from a clean shell.

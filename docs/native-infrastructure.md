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
scripts/setup_host.sh only lists packages unless the maintainer explicitly
approves --install. The SDK coordinator never invokes host apt or creates a host
environment. A separate trust-bootstrap stage uses the pinned base image's
signed Ubuntu archive to obtain the CA bundle before accessing the HTTPS
snapshot. Only the bundle crosses stages; the final image installs packages
from the pinned snapshot. The bootstrap trust bundle can change with Ubuntu
archive updates; TLS and APT signature verification remain enabled. APT index
fetch failures are fatal.

```bash
export EARTHFORGE_SDK_ROOT="$PWD/.sdk"
scripts/setup_native.sh --all --dry-run
scripts/setup_native.sh --maplibre
scripts/setup_native.sh --maplibre --status
scripts/setup_native.sh --maplibre --verify
scripts/setup_native.sh --maplibre --export "$PWD/build/maplibre-export"
```

Select --osgearth or --cesium individually, combine switches, or use --all.
Status and verification read the entire inventory and return nonzero for a
missing or inconsistent selection. Add --compiler g++ to compare a local
toolchain. The plan creates no files. Normal setup reuses verified directories
and fails on corruption. Cleanup requires exactly one current identity, for
example `scripts/setup_native.sh --osgearth --clean --confirm`. Preview with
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
scripts/setup_native.sh --maplibre --import "$SDK_DIRECTORY" --sha256 "$APPROVED_MANIFEST_SHA256"
```

Share an absolute EARTHFORGE_SDK_ROOT between checkouts of the same recipe.
A second Forge consumer can include the producer checkout's cmake/NativeSDK.cmake
and call earthforge_maplibre_sdk(), earthforge_osgearth_sdk() or
earthforge_cesium_sdk() with that store selected. CMake invokes the matching
driver, checks the active compiler, then exposes mbgl-core, osgEarth::osgEarth
or CesiumGeospatial. Configure afresh when switching roots. Use the same pinned
build profile for transitive system libraries. A new lock or recipe needs a
new producer run. SDK archive publication is separate from runtime packaging.

## Build compatibility contract v1

[BuildContract](../scripts/sdk/compatibility.py) describes the intended build.
Its fingerprint answers whether two producers declared the same build inputs.
It cannot establish that an artifact was built correctly or that its contents
are intact. Production still uses the complete historical schema-2 identity,
including its source digests, SDK keys, sealed metadata and verified dependency
receipts. The driver records this contract when sealing new SDKs. Existing manifests,
legacy readers, verification and cache selection are unchanged.

The payload includes `contract_version` and every declared field. Version 1
uses SHA-256 over UTF-8 Python JSON with sorted keys, ASCII escaping and compact
separators. Mapping order is immaterial. Flag lists preserve order and repeats.
Change the contract version when changing field meanings or encoding. This
version is independent of the SDK manifest schema.

### Producer responsibilities

Pass resolved backend, target platform and architecture, producer mode, CPU
profile, compiler versions, ABI values, ordered flags by tool, upstream pins,
dependency versions or compatibility fingerprints, patch digests and positive
recipe revisions. Supply only inputs used by that build. Keep the input maps
and lists unchanged while using the contract. Future producers such as
MathForge can construct a portable BuildContract directly with their own pins,
configuration and recipe revisions.

The graphics adapter accepts the existing SDK lock mapping and file digest
function. It selects the backend revision and the following additional inputs.

| Build | Adapter inputs |
| --- | --- |
| Native OpenSceneGraph and osgEarth | Shared globe configuration and revision, backend patch and recipe revision, applicable LSE flags |
| Native osgEarth | Required OpenSceneGraph compatibility fingerprint supplied by the producer |
| Android MapLibre | Termux recipe revision and thread patch |
| Linux native MapLibre | Native MapLibre recipe revision |
| Linux containers | Backend recipe revision, base, snapshot, GCC and glibc pins, plus vcpkg for Cesium |

Supply flags before adapter-added LSE options. Only native ARM64 globe builds
support LSE. The producer must still call the existing host profile selector
to check kernel capabilities before building. The contract describes targets
without probing the machine running the comparison.

### Changing recipes and migrating producers

Python text, comments, logging and dispatch layout are outside the fingerprint.
Patch bytes are hashed directly. For build changes outside the declared inputs,
including changes in shell scripts, CMake files or Python build steps, increment
the affected recipe revision in `compatibility.py`. Increment the shared globe
revision only for changes affecting both native globe builds. Retain source
digests and exact manifest checksums separately for provenance.

Before using compatibility for cache selection, qualify the declared toolchain,
flags, dependency fingerprints and builder pins for each producer. Retain the
exact OSG receipt for integrity checks. Compare old and proposed decisions on
qualified artifacts and define versioned storage, lookup and legacy fallback
rules in the production migration. A matching fingerprint alone must never
authorize reuse.

## Producer provenance v1

New native and container builds include a top-level `provenance` object in
the existing `manifest.json`. The [producer snapshot](../scripts/sdk/provenance.py)
records who built the SDK in terms of source revision and build environment.
It does not establish the identity of a person or authenticate a publisher.

- `provenance_version` is 1, independent of the compatibility version and SDK schema.
- `revision` is the producer checkout's Git HEAD. `dirty` includes staged,
  unstaged and non-ignored untracked changes at capture time. Both are null for
  source archives without Git metadata. Upstream pins remain in the SDK identity.
- `sources` maps repository-relative paths to SHA-256 over the exact bytes of
  the selected producer scripts, recipe inputs, patches, lock and applicable
  image bootstrap files. Even a Python comment changes that file's digest.
- `environment` records platform, architecture, producer mode, CPU profile,
  image or host label, kernel release and Python version. `toolchain` records
  compiler identity, ABI and tool versions. The driver avoids dumping the
  process environment or recording wall-clock timestamps.
- `recipe_revisions` and `compatibility` link the producer to the explicit
  recipes and versioned compatibility fingerprint used for that build.

The native driver captures the checkout under the workspace lock before
building. For containers the host captures it before preparing the image and
passes the snapshot into the builder. The sealing process checks the source
list and raw hashes again and records the builder's toolchain and environment.
A changed source blocks publication. An existing manifest cannot be overwritten
by the writer. Future producers can reuse `Producer.capture` and `record` with
their own source list and BuildContract.

Verification checks the existing manifest SHA-256 against the trusted digest
and checks the artifact inventory as before. This covers the provenance bytes.
Consumers neither regenerate provenance from their own checkout nor require it
on older SDKs. Import, export and receipt recovery retain the original manifest.
Never add provenance retroactively by resealing a historical SDK.

### Dependency and migration boundary

Native osgEarth uses the compatibility version and fingerprint from the verified
OSG manifest for its compatibility calculation. If that record predates
provenance, the driver tags its stored recipe digest with `schema2:` as a
conservative dependency identifier. No historical producer details are inferred.

Two builds can have identical compatibility fingerprints and different producer
records. Their manifest checksums will differ. Schema 2 still embeds the exact
OSG manifest checksum in osgEarth's identity, so newly sealed OSG builds can
select different osgEarth keys. Historical Python source dependencies also
remain in schema 2. Separating reuse from these differences requires the future
cache migration, including rules for legacy dependencies and qualification of
candidate SDKs. No lookup or receipt policy changes in this step.

## Runtime deployment

The [viewer guide](viewer.md) describes packaging and launch. The archive
contains the launcher, native executable, boundary fixtures, navigation module,
notices and any required osgEarth shared library. It omits compilers, SDK trees,
build tools, Forge CI and container software. A matching Ubuntu 24.04 target
provides Python 3.12, libpython, SDL2, graphics drivers and the system libraries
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

The root `dependencies.env` is hashed wholesale by `scripts/sdk.py`. To
preserve existing SDK identities, consumer-only pins live in
`third_party/dependencies.env`. The vector target checks the protozero
revision and SHA-256 of the concatenated lowercase SHA-256 header digests
in filename order. Updating requires reviewing the upstream source,
retaining both licenses, reapplying the marked tenth-byte overflow check,
and updating the revision and digest together. Headers are private to
the adapter. Normal configuration and compilation require no download.
Globe rendering uses the tessellator from the existing OpenSceneGraph
distribution through its osgUtil component. No SDK pins or recipes changed.

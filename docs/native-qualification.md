# Native SDK provisioning and qualification (MAR-122)

Use this workflow for local compilers. The [Linux container workflow](native-infrastructure.md)
remains the default on Linux for MapLibre, osgEarth with distribution OSG, and Cesium.
Native osgEarth instead consumes the sealed OSG SDK. Keep `EARTHFORGE_NATIVE=1`
in the same session for Linux CMake, builds and verification. Termux selects native
mode automatically. No root, NDK, proot, containers or remote build machine are
needed there. Run commands from the repository root in Bash.

## Prepare a checkout

First commit or otherwise account for local edits. Stop on an unfinished merge,
a divergent branch or a failed command. Use a checkout containing these commits.

```bash
git status --short --branch
if git rev-parse -q --verify MERGE_HEAD; then
    echo "Resolve the existing merge before proceeding"
else
    git fetch origin &&
    git switch feature/geographic-integration &&
    git pull --ff-only
fi
```

### Debian, Ubuntu, Raspberry Pi OS, Linux VMs and WSL2

Target 64-bit Debian 12+, Ubuntu 24.04+ or equivalent packages on x86-64
or ARM64. Raspberry Pi OS needs its 64-bit userland. Use x86-64 Linux
inside WSL2. Store sources and Ninja outputs on the Linux filesystem.

```bash
export EARTHFORGE_NATIVE=1
scripts/setup-host.sh --maplibre --osgearth --print
# Only with explicit system installation approval
scripts/setup-host.sh --maplibre --osgearth --install
scripts/earthforge-sdk --doctor
```

### Termux ARM64

Use private Termux storage with executable files and symlinks. The approved
installation enables x11-repo. Termux:X11 and a working GL driver are separate
display prerequisites for windowed rendering. No display is required for levels 1–4.

```bash
scripts/setup-host.sh --maplibre --osgearth --print
# Only with explicit package installation approval
scripts/setup-host.sh --maplibre --osgearth --install
scripts/earthforge-sdk --doctor
scripts/earthforge-sdk --workspaces
```

The plan in [setup_host.sh](../scripts/setup-host.sh) owns the package names.
Use Python 3.11+, CMake 3.25+, Ninja, Git, pkg-config, binutils, GCC with
libstdc++ or native Termux Clang with libc++. Linux Clang with libstdc++
can be selected with `export CC=clang CXX=clang++` before setup. The globe
profile includes GL, X11, Xinerama, Xrandr, GDAL, ZLIB, PNG, JPEG, TIFF,
GIF, FreeType, CURL, SQLite, PROJ, GEOS, Protobuf, WebP and Pillow.
MapLibre also uses EGL, GLES, ICU and libuv. SDL2 is for the viewer.
ccache, container engines and display diagnostics are optional capabilities.
Navigation and quality packages use separate profiles. The SDK driver never
installs packages or creates a venv. A null pkg-config field indicates absent
metadata. Confirm headers and libraries with CMake before assuming a library
is absent. Native system versions follow the host archive. Use the snapshot
container for fixed Linux package resolution.

## Reuse, adopt or provision

On the original Termux device inspect the two protected v1 receipts first.

```bash
scripts/earthforge-sdk --maplibre --legacy --verify
scripts/earthforge-sdk --openscenegraph --legacy --status
```

These compare the known manifest SHA-256 values, ABI, compiler and inventory.
The original OSG receipt is archive-only. Its broken atomic configuration
disqualifies the SDK from adoption, certification and consumer selection. MapLibre
automatically reuses the known receipt if no current SDK exists. Linux container
v1 artifacts from 56396b9 can be inspected with `--legacy --status` in container
mode. Treat the producer and store as trusted. Obtain distribution digests
independently before importing.

### P0 OpenThreads rebuild

The pinned OSG previously skipped CheckAtomicOps on Android. Missing backend
macros leave volatile operations in the inline reference-counting path.
On the original Termux device the defective library lost 19,015,226 of
24,000,000 increments across three trials. The corrected compiler-intrinsic
experiment passed three trials. These observations predate this patch.

Preserve all former payloads and workspaces. **Do not adopt pre-fix objects
or edit a generated Config in place.** After preparing the checkout and host
above, use the following on physical Termux or in native Linux mode. The
changed patch and atomic contract select new workspaces automatically.
Keep the same SDK root and use the ordinary build commands to resume.

```bash
(
    set -eo pipefail
    logdir=$(mktemp -d "${TMPDIR:-/tmp}/earthforge-atomic.XXXXXX")
    echo "$logdir"
    for sdk in openscenegraph osgearth; do
        scripts/earthforge-sdk --"$sdk" 2>&1 | tee "$logdir/$sdk-build.log"
        scripts/earthforge-sdk --"$sdk" --qualify 2>&1 | tee "$logdir/$sdk-offline.log"
    done
    # Start X11 and select a working GL driver before this step.
    scripts/earthforge-sdk --osgearth --qualify --graphics --repeat 10 --seconds 60         2>&1 | tee "$logdir/graphics.log"
)
```

Reconfigure and rebuild any downstream applications against the new pair.
The supported GCC and Clang targets require exactly the upstream
`_OPENTHREADS_ATOMIC_USE_GCC_BUILTINS` backend. Conventional Android
cross-compilation retains upstream behavior. The full generated header SHA-256
is part of the sealed OSG identity and thus of osgEarth's dependency key.
A workspace marker binds the objects to the header used for compilation.
An unmarked build with existing objects or a changed header requires a fresh
workspace. The probe exercises three trials of eight workers, one million
increments and decrements per worker, contended pointer CAS and OSG reference
counts using inline operations and the compiled libosg decrement.

Graphics repetitions start separate processes for the globe and the local
3D Tiles layer. The latter requires the glTF plugin and resolves a generated
GLB root tile with a valid bound. This checks root content loading and a
nonempty frame. It does not prove pixel attribution, streamed child refinement
or Cesium Native support. Inspect every exit including teardown. The cause
of the earlier intermittent segmentation fault remains unconfirmed.

### Existing native globe workspace

Only use this for compatible workspaces created with the atomic guard. Select a directory printed by `--workspaces`
inside the current SDK root's work directory. Use the OSG workspace first,
then repeat for osgEarth. The initial request stops before compilation and
prints a fingerprint when the source and cache checks succeed.

```bash
backend=openscenegraph  # then osgearth
read -r -p 'Managed workspace path: ' work
scripts/earthforge-sdk --"$backend" --adopt-workspace "$work" --max-compile 0
ninja -C "$work/build" -t commands | less
read -r -p 'Reviewed command SHA256: ' fingerprint
scripts/earthforge-sdk --"$backend" --adopt-workspace "$work" \
    --commands-sha256 "$fingerprint" --max-compile 0
```

The workspace must have a sibling source checkout and Ninja build directory
named `build`. The installer locks it and checks the pin, reviewed edits,
compiler records, ABI, Release settings and dependency selection. It preserves
the original OSG compiler-default GNU C++17 mode. An alternate OSG candidate
must have matching headers and byte-identical component libraries. Existing
candidate prefixes and preflight installations are never install destinations.
Unknown source changes, different CMake edits, changed commands, a pending
CMake regeneration or a budget overrun stop adoption. Preserve the workspace
on failure. Review the diff against the pinned revision. Use a separate fresh
build if incompatible. Increase `--max-compile` only after reviewing the plan.
The legacy `FORGE_ADOPT_MAX_COMPILE` override remains available.

### Fresh setup or reuse on either host

```bash
scripts/earthforge-sdk --maplibre
scripts/earthforge-sdk --openscenegraph
scripts/earthforge-sdk --osgearth
scripts/earthforge-sdk --osgearth --status
scripts/earthforge-sdk --osgearth --paths
scripts/earthforge-sdk --osgearth --verify
```

A matching receipt reuses the payload after verification. The native osgEarth
identity includes the full OSG identity and manifest digest. A missing dependency
stops setup. Source pins are in dependencies.env. Globe builds use shared C++17
libraries and C++20 consumers. MapLibre and Cesium keep their upstream language
requirements. Recipes, patch contents, relevant system versions and ABI drive
selection. Documentation, Forge CI pins and unrelated recipes are excluded.

Use `--jobs 1` for a small Pi or phone, or set BUILD_JOBS. The default leaves
roughly 2 GiB per job and bounds jobs by CPU affinity. Re-run the same command
after interruption. Work, command receipts and compiler caches stay under
`${EARTHFORGE_SDK_ROOT:-$PWD/.sdk}/work`. Set CCACHE_DIR before configuration
to share a persistent compiler cache. Inspect it with `ccache -s` using that
directory. Clean rebuilds use a new workspace and refuse an occupied payload.
For a completely separate build use a new persistent root.

```bash
(
    export EARTHFORGE_SDK_ROOT="$PWD/.sdk/rebuild-$(date +%s)"
    scripts/earthforge-sdk --openscenegraph --rebuild &&
    scripts/earthforge-sdk --osgearth --rebuild
)
```

## Maintainer qualification

On Linux in native mode and on the physical Termux device, run the offline
checks before opening a display. Use the system Python with Pillow and set
EARTHFORGE_TEST_FONT to an absolute TrueType font path if needed.

```bash
python3 -IB tests/sdk_lifecycle.py
scripts/earthforge-sdk --maplibre --qualify
scripts/earthforge-sdk --openscenegraph --qualify
scripts/earthforge-sdk --osgearth --qualify
```

1. `--verify` checks receipts, inventory, safe links and producer ABI. Native
   globe payloads additionally require headers, ELF machine, SONAME resolution,
   direct dependencies, relative runtime paths and required plugins.
2. `--probe` builds a C++20 consumer. MapLibre qualification covers this link
   check and optional headless rendering.
3. Globe probes run the concurrent OpenThreads checks and load each required plugin with RTLD_NOW in a separate
   process and check the OSG library locations.
4. Globe `--qualify` decodes Pillow fixtures, checks dimensions and colors,
   reads gzip and ZIP, loads a font and fetches PNG over loopback. osgEarth
   adds WebP, local geographic imagery, a 120 m elevation sample and a local 3D Tiles root.
   These checks gate native globe publication and require no public tile server.
5. `--qualify --graphics` runs separate timed processes. Each records GL
   details, first frame, elapsed seconds, frames, FPS and exit status. Renderer
   classification is heuristic. Unknown, skipped or unavailable graphics
   provide no hardware evidence. A failed run fails the series.

For Termux start Termux:X11 first. Example for a device with a working Zink
and Turnip stack, replacing the display number when necessary:

```bash
(
    export DISPLAY="${DISPLAY:-:1}" MESA_LOADER_DRIVER_OVERRIDE=zink GALLIUM_DRIVER=zink
    scripts/earthforge-sdk --openscenegraph --qualify --graphics --seconds 15 --repeat 3
    scripts/earthforge-sdk --osgearth --qualify --graphics --seconds 60 --repeat 10
    EGL_PLATFORM=surfaceless scripts/earthforge-sdk --maplibre --qualify --graphics
)
```

On Linux use the active X11 or XWayland display. Compare native and Mesa
software rendering on a VM, WSLg or a workstation.

```bash
scripts/earthforge-sdk --osgearth --qualify --graphics
LIBGL_ALWAYS_SOFTWARE=1 scripts/earthforge-sdk --osgearth --qualify --graphics
scripts/earthforge-sdk --osgearth --run ./build/viewer-osgearth/earthforge-viewer --backend osgearth
```

The viewer example assumes an already built native viewer. `--run` scopes
library and plugin searches to the verified pair. Move sealed directories
with their sibling .sha256 files together. Reconfigure consumers and repeat
qualification after relocation. Keep CMake workspaces at their original paths.

For diagnostic capture in Bash, review logs for private data before copying.
The helper retains the full local log, bounds clipboard output and returns
the underlying command status.

```bash
capture_sdk_log() {
    local log result
    log=$(mktemp "${TMPDIR:-/tmp}/earthforge.XXXXXX") || return 1
    "$@" 2>&1 | tee "$log"
    result=${PIPESTATUS[0]}
    printf 'Log %s, exit %s\n' "$log" "$result"
    if command -v forge-clipboard >/dev/null; then
        tail -n 100 "$log" | tail -c 12000 | forge-clipboard --full || true
    fi
    return "$result"
}
capture_sdk_log scripts/earthforge-sdk --osgearth --qualify --graphics --repeat 10
```

## Evidence and open work

The prior Termux ARM64 demonstration reported MapLibre at about 59–60 FPS
and osgEarth at 59.7553 FPS over 3,586 frames with Adreno 840 through Zink
and Turnip. OSG demonstrated nine plugin loads and four image formats.
These results predate this provisioning code. The new build, adoption,
relocation, offline decoders, font, compression, HTTP, terrain and graphics
probes await execution. An earlier intermittent segmentation fault remains
unresolved. Preserve every failing run, especially a signal exit after the
last frame. Scripted orbit and zoom do not establish interactive control quality.

The Forge workflow's separate `globe` dispatch input authorizes Linux runner
package installation and offline native qualification on x86-64 and ARM64.
Neither Linux architecture, Pi, WSL2, VMs nor the new Termux workflow has
been certified here. Forge CI stays at the dependencies.env pin. Keep the
existing Cesium Linux container path separate until globe qualification.
Termux still needs native vcpkg host-tool and triplet support, Bionic/libc++
compatibility and dependency checks for its static libraries. No Cesium build,
rendering or 3D Tiles qualification is implied.


## Native ARM64 CPU profiles

The default `portable` profile preserves existing SDK identities and compiler
configuration. Select `arm64-lse` explicitly for native OpenSceneGraph and
osgEarth on ARM64 hosts reporting HWCAP_ATOMICS through getauxval. CLI selection
overrides EARTHFORGE_CPU_PROFILE. Unsupported hosts fail before provisioning.

```sh
scripts/earthforge-sdk --doctor --profile arm64-lse
scripts/earthforge-sdk --openscenegraph --profile arm64-lse --jobs 1
scripts/earthforge-sdk --osgearth --profile arm64-lse --jobs 1
scripts/earthforge-sdk --osgearth --profile arm64-lse --qualify --graphics --repeat 10 --seconds 60
```

For native CMake consumers select `-DEARTHFORGE_CPU_PROFILE=arm64-lse`
and `EARTHFORGE_NATIVE=1` on Linux. Use a separate consumer build directory.
The optimized profile is not supported for MapLibre, Cesium, legacy SDKs or
cross-compilation. Portable and optimized SDKs have separate recipe identities.
Existing objects without optimized CPU provenance cannot be adopted.
Run `python3 tests/sdk_lifecycle.py` before provisioning. Physical graphics
qualification and performance measurement are separate from offline tests.


## HTTP 3D Tiles qualification (MAR-122)

Physical baseline 8b71b8c, Samsung Galaxy S26 Ultra, native Termux,
Mesa 26.3.1 Zink/Turnip Adreno 840, OpenGL 4.6, arm64-lse.
Two 30-second streaming trials passed all ten visibility phases, at
60.336 and 60.308 FPS. Each transferred exactly six resources and
3969 body bytes. Intermediate requests began at 6.393/6.404 seconds,
leaf requests at 12.406/12.410 seconds; retreat caused no transfers.
Peak RSS was 254652/256432 KiB. All six additional local graphics
trials exited successfully. This is a synthetic loopback fixture,
not a throughput benchmark.

The expanded test uses nine phases (0,1,2,1,0,1,2,1,0), a fixed
camera azimuth and at least 54 seconds per streaming process.
Each process has a fresh qualification-local osgEarth cache path.
The server requires exactly one GET per expected resource, full body
length, and initial transfers within the corresponding demand windows.
No repeat transfers are permitted during the second visit. Cold means
first visit in a fresh process/cache directory, not cold OS page cache.
Warm means second approach within that process. Latency includes
framebuffer sampling delay. The monotonic clocks must share a timebase
(as on the Linux/Termux target).

Set EARTHFORGE_STREAM_MAX_GROWTH_KIB to override the default 16384 KiB
maximum RSS increase between corresponding first and second cycle
phase-end samples. This is a provisional synthetic workload budget,
not a GPU memory or leak guarantee.

RESIDENCY reports ready tileset root nodes reachable in the scene graph
and weak scene lifetime after detachment. These diagnostics do not
enumerate all internal child tile caches or prove eviction; per-tile
release needs a verified upstream traversal/lifecycle API. Expanded
qualification remains pending physical validation.

## Incremental development package

From the checkout and toolchain environment used to configure the build, run

```sh
scripts/earthforge-sdk --install-dev "$EF_BUILD" "$EF_PREFIX"
```

Select the existing CMake build directory and a dedicated installation prefix.
Keep the original SDK root, native mode and ABI flags. This refreshes CMake
with its existing cache, checks SDK receipts, builds the exported libraries
and installs the Development component. Multi-config builds use the first
configured variant for both steps. It never provisions missing SDKs.
Use distinct prefixes for EARTHFORGE_ENABLE_ORC=ON and OFF. An OFF install
rejects a stale compatibility header. The enabled package still exports
EarthForge::ORC and its header.

EarthForge_PROVENANCE points to EarthForgeProvenance.json beside the installed
config. It records the configure-time Git revision and dirty state (including
untracked files), package version, exported components, compiler, target
processor, configuration, CPU profile and verified SDK manifest SHA-256 values.
Missing Git metadata yields "unknown" and null. Reconfigure after source
changes before manual builds. Compare the recorded revision with git rev-parse
HEAD and require a clean checkout for release qualification. The receipt does
not replace the installed archive checks. The MathForge digest also appears
under `sdk_manifest_sha256.mathforge`. For a relocated MathForge SDK, follow
the [installed consumer procedure](mathforge-sdk.md#installed-consumers).

For headless MapLibre probes use EGL_PLATFORM=surfaceless without DISPLAY.
Select the Mesa and Vulkan drivers in the launch environment only. Record the
renderer and frame result for hardware and software separately. Window tests
still require a display.

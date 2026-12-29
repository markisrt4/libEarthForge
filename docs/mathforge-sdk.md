# MathForge SDK

Every preset and installed consumer requires the verified MathForge v0.2.0
SDK at revision `5e2a7b0794580fcdbd062ec62a04b2efce29b746` from
`dependencies.env`. It must supply static Core, Geometry, Geodesy and
Statistics libraries. The metrics, MapLibre and viewer targets link
Statistics directly when enabled.
The mathforge preset remains an alias for extended.
The renderer does not embed Python or link NavigationForge.

## Provisioning

On Termux, use scripts/setup_native.sh --mathforge. On Linux the same command
selects the extended container profile; use --container-profile for a viewer
profile. Explicit --native selects local Linux compilation instead.
Set MATHFORGE_SOURCE to a trusted local Git repository or source URL.
The driver checks the pinned revision and clean checkout.

The shared store defaults to $XDG_DATA_HOME/mathforge or
$HOME/.local/share/mathforge; override with MATHFORGE_SDK_ROOT.
Native --verify and --paths verify the selected compiler and flags;
--dry-run previews the path. Linux container cache probes use the container
compiler, not the host compiler. No host system packages are installed.

## Validation

The Linux producer checks the cache before acquiring sources. Missing SDKs
are built in a network-disabled container from a host-acquired checkout.
Corrupt SDKs fail closed. Image preparation and source acquisition may need
network access. CI mounts the verified SDK read-only for consumer workloads.

```bash
python3 -IB tests/mathforge_container_lifecycle.py
python3 -I scripts/native_job.py quality
```

Termux SDK and native motion/flight integration have been qualified.
Linux container execution, hosted source access and runtime packaging remain
pending qualification. See [migration evidence](mathforge-migration-evidence.md)
for historical parity and performance measurements.

## Installed consumers

Every native job mounts the verified SDK. Core and extended share the extended
container image. For local builds select `--native` with the same compiler
and flags used by CMake.

Installed EarthForge packages default to the SDK prefix verified at build time.
To relocate, copy the complete directory printed by `--mathforge --paths`
including manifest.json and pass `-DEarthForge_MathForge_ROOT=/absolute/copy`
to the consumer. This is the individual SDK prefix, distinct from the store
root. Discovery requires the original manifest digest and matching payload,
including the compiler and ABI identity recorded in the manifest.

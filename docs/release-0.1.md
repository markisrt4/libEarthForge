# EarthForge 0.1.0 release contract

The initial release provides the native geographic foundation and installed
consumer interfaces. Production terrain rendering is a goal for 1.0.0,
not a condition of this release.

## Package profiles

- Core: EarthForge and Geography CMake targets.
- MapLibre: core, MapLibre, optional GeoJSON, Vector, ORC and XInput2.
- OsgEarth: core, Globe and OsgEarth, with optional GeoJSON.
- Python: native extension and typing metadata, matched to the interpreter ABI
  and enabled native components.

The standalone viewer is a separate runtime product. Its archive is not
the development SDK. Navigation and Cesium are not currently exported as
installed CMake components; do not advertise them as such.

## Qualification

Build from an identified clean source revision in Release configuration.
Disable BUILD_TESTING for production packages; qualify tests separately.
Record compiler, architecture, operating system, Python ABI where applicable,
enabled components, upstream SDK manifests and archive SHA-256 checksums.
Include license and attribution material.

Validate installed headers and libraries using independent consumer builds.
For native backends, exercise renderer construction, frame submission and
destruction. For Python, verify imports and the native contract. For ORC,
verify the in-process surface and input lifecycle with the installed package.

## Portability boundary

Current backend CMake exports contain absolute upstream SDK paths and
integrity receipts. Moving the EarthForge prefix on the same host with
unchanged SDK paths is qualified; moving to another host is not yet qualified.
Do not publish backend archives as portable SDKs until dependency resolution
and integrity verification succeed against independently provisioned SDKs
at different paths. Python extensions are ABI-specific, not universal wheels.

## Publication gates

Require clean-source quality validation, independent installed-consumer
qualification, artifact inventory, checksums and documented platform coverage.
Only advertise platforms actually qualified. Publish from the certified
mainline revision after review. Keep ORC pinned to an identified release
revision and package profile. Do not imply terrain or overlay feature parity
with the existing ORC renderer.

Termux ARM64 has local integration evidence. Linux x86-64 and ARM64 release
artifacts require their own qualification. Mesa DRI3 warnings and browser
cleanup optimization are outside this release's functional scope.

## Initial publication scope

Publish 0.1.0 as a source release with pinned SDK provisioning and documented
local installation. Portable precompiled backend archives are deferred to a
subsequent release. Artifact inventory and checksums apply to the published
source archive; native and Python packages remain locally built products.
Experimental SDK directory overrides are not a certified portability contract.

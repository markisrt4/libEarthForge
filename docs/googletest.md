# Native test inventory

The 29 original C++ sources build as 30 test executables across all options.
They define 42 GoogleTest cases including parameter instances and both motion
variants. A single preset discovers only the cases its feature guards enable.
Stateful sequences stay together so later assertions see the same mutations,
failures and resource lifetimes. Original case numbers appear in assertion
messages where multiple regressions share a test.

## Provisioning

Host installation and native image setup cache the GoogleTest 1.14.0 archive
(including GoogleMock, BSD-3-Clause, see the archive's LICENSE). For an existing
Linux x86_64, Linux ARM64 or native Android/Termux toolchain, use
`scripts/setup_native.sh --googletest` to provision only that archive.
This needs curl and sha256sum on first use and leaves renderer SDKs alone.

For offline reuse, copy `googletest-1.14.0.tar.gz` into
`EARTHFORGE_TEST_CACHE` or the default `$XDG_CACHE_HOME/earthforge`
(`$HOME/.cache/earthforge` when unset). Native images store it in
`/opt/forge`. Provisioning and CMake check the SHA-256 in
`dependencies.env`. Replace a corrupt archive explicitly. Configure and
build never download GoogleTest.

Use an out-of-source build and the existing [validation profiles](validation.md).
CTest discovers cases at test time. Select a group with a prefix expression
such as `^boundary_geometry[.]`. Termux relief discovery and execution both
use the scoped osgEarth runtime. Generated fixtures, discovery files and
framework builds live under the binary tree. Keep optional XML output there too.
With `-DBUILD_TESTS=OFF` (or `-DBUILD_TESTING=OFF`), no test archive is needed.
Tests are enabled by default; use `-DBUILD_TESTS=ON` to enable them explicitly.
When supplied, `BUILD_TESTS` takes precedence over `BUILD_TESTING` in that
build tree. To return to standard CTest option control, configure with
`-UBUILD_TESTS -DBUILD_TESTING=ON` (or `OFF`). Only test executables
link the framework, which inherits the selected sanitizer flags.

## Mapping

The first column is the original CTest name and remains the discovery prefix.
Source paths are relative to `tests/`.

| Original | Source | GoogleTest cases |
| --- | --- | --- |
| `renderer_contract` | `backend_conformance/renderer_contract_test.cpp` | `RendererContract.CapabilitiesAndFrameSubmission` |
| `runtime_style` | `backend_conformance/runtime_style_test.cpp` | `RuntimeStyle.AppliesRoadStyle` |
| `navigation_failure` | `integration/navigation_failure_test.cpp` | `NavigationFailure.RejectsInvalidNavigation` |
| `orc_motion_parity` | `integration/orc_motion_parity_test.cpp` | `OrcMotionParity.MatchesReferenceTrajectory` |
| `orc_presentation` | `integration/orc_presentation_test.cpp` | `OrcPresentation.AdaptsPresentation` |
| `boundary_geometry` | `unit/boundary_test.cpp` | `Boundary.SharedEdgesAndSnapshots` |
| `building_pack` | `unit/building_pack_test.cpp` | `BuildingPack.LoadsBuildingGeometry` |
| `entities` | `unit/entities_test.cpp` | `Entities.RegistrationAndProjection` |
| `flight_scene` | `unit/flight_scene_test.cpp` | `FlightScene.FlightCapabilitiesAndOverlays` |
| `frame_times` | `unit/frame_times_test.cpp` | `FrameTimesTest.SummarizesDescendingSamples`, `FrameTimesTest.RejectsNonfiniteAndEmptySamples` |
| `geography` | `unit/geography_test.cpp` | `Geography.CoordinatesTilesAndRepository` |
| `geojson_boundary` | `unit/geojson_boundary_test.cpp` | `GeojsonBoundary.ImportsAndRejectsInvalidGeometry` |
| `gesture_recognizer` | `unit/gesture_recognizer_test.cpp` | `GestureRecognizer.TracksPointerSequence` |
| `map_pack` | `unit/map_pack_test.cpp` | `MapPack.ResolvesAssetsAndRejectsInvalidPacks` |
| `native_relief` | `unit/native_relief_test.cpp` | `NativeRelief.BuildsElevationModel` |
| `overlays` | `unit/overlays_test.cpp` | `Overlays.SnapshotAndCatalog` |
| `pointer_input` | `unit/pointer_input_test.cpp` | `PointerInput.ClickDragAndWheel` |
| `presentation_statistics` | `unit/presentation_statistics_test.cpp` | `PresentationStatistics.ReportsFrameStatistics` |
| `residency` | `unit/residency_test.cpp` | `ResidencyBudget.Transitions`, `Residency.GeographicTransitions`, `Residency.ConcurrentPreparation`, `Residency.EvictionAndCancellation` |
| `recorded_scenario` | `unit/scenario_test.cpp` | `Scenario.ReadsRoute`, `InvalidScenario.RejectsMalformedRoute` |
| `scene_controls` | `unit/scene_test.cpp` | `Scene.ControlsAndBoundaries` |
| `seam_geometry` | `unit/seam_test.cpp` | `Seam.PreservesIncidentMeridians` |
| `terrain_coverage` | `unit/terrain_coverage_test.cpp` | `TerrainCoverage.MatchesExhaustiveGrid` |
| `terrain_pack` | `unit/terrain_pack_test.cpp` | `TerrainPack.DiscoversAndSamplesRelief` |
| `theme` | `unit/theme_test.cpp` | `Theme.AppliesLayerStyles` |
| `vector_pack` | `unit/vector_pack_test.cpp` | `VectorPack.ReadsAndValidatesTiles` |
| `vehicle_marker` | `unit/vehicle_marker_test.cpp` | `VehicleMarker.PixelsAndHeading` |
| `vehicle_motion` | `unit/vehicle_motion_test.cpp` | `VehicleMotion.TrajectoryAndHeading` |
| `navigation_motion` | `unit/vehicle_motion_test.cpp` | `VehicleMotion.TrajectoryAndHeading` |
| `viewer_surface` | `unit/viewer_surface_test.cpp` | `ViewerSurface.FloorAndProjection`, `LayerActionsTest.AppliesExaggeration`, `LayerActionsTest.RepeatedActionTogglesOnce` |

ResidencyBudget runs with 60 and 100 bytes. InvalidScenario runs all five
malformed inputs. The navigation motion executable enables the NavigationForge
path in the same source. GoogleMock checks that repeating the layer action
calls the renderer toggle exactly once.

## Retained standalone checks

No portable CTest executable was deferred. The map-pack positional path
mode (case 23) remains a CLI contract for the Python asset builder.
The installed consumer checks production exports independently. Python
contracts, SDK lifecycle checks, OpenThreads atomic and hardware diagnostics,
and standalone viewer acceptance retain their existing runners.

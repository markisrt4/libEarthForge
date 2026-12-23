# Viewer component contracts

The standalone viewer is a consumer of EarthForge, not a second geographic engine. ORC should consume the same contracts.

- Frontend: SDL input, layout, presentation, status and user intent. No native SDK objects.
- CameraIf and CameraControls: camera state, limits, ground-relative motion and tracking. Reuse existing operations rather than implementing projection in the frontend.
- RendererIf: native layer discovery and visibility commands; Theme, MapFeature and StyleSupport remain the semantic styling contract for shared geography. Do not duplicate semantic road/building visibility as native layers unless those layers actually belong to the native scene.
- Backends: SDK-specific translation and capability reporting. Unsupported operations must not appear successful.
- Geographic asset infrastructure: acquisition, manifests, format adapters, terrain sampling, caching and streaming. Coordinate with feature/geographic-asset-migration; do not implement another asset pipeline in the viewer branch.

NativeLayerState is a copied snapshot on the renderer owning thread. Indices refer to current native scene ordering; query again after scene changes. Only toggleable layers are actionable. The initial SDL chooser is modal and pauses frame submission; it is not the final in-window panel.

ORC feature/flight-camera provides useful interaction precedents: camera-relative pan, incremental tilt, reset, relief visibility, terrain exaggeration, contours/shade, roads, places and buildings. Reuse shared camera and theme contracts first. Terrain exaggeration must affect presentation only, not authoritative elevation sampling. Do not advertise unsupported terrain operations.

Validation: compile the viewer and exercise layer discovery, toggling, cancellation, camera reset and touch input on the target device before claiming product qualification. No SDK rebuild is required solely for these frontend changes.

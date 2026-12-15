# SI units and representation boundaries

All *physical* data in libEarthForge public and internal domain contracts uses SI, including metric distances and SI-derived quantities. A display user's selected units are not a library concern.

| Quantity | Internal representation | Suggested suffix |
| --- | --- | --- |
| Distance, elevation, altitude | metre (m) | `_m` |
| Duration / time interval | second (s) | `_s` |
| Linear speed | metre per second (m/s) | `_m_s` |
| Acceleration | metre per second squared (m/s²) | `_m_s2` |
| Geodetic longitude / latitude | radian (rad) | `_rad` |
| Heading, pitch, roll, field of view | radian (rad) | `_rad` |
| Angular velocity | radian per second (rad/s) | `_rad_s` |
| Temperature | kelvin (K) | `_k` |
| Pressure | pascal (Pa) | `_pa` |

## Boundaries

1. **Input adapters** parse third-party formats or legacy ORC messages and immediately normalize physical data to SI. GeoJSON and many third-party APIs specify angles in degrees; those raw values do not enter shared state.
2. **Common core** stores, manipulates and exchanges SI. Annotate coordinate reference systems, reference ellipsoid, and altitude datum explicitly. Ensure validation of finite values, legal latitude ranges, and valid altitudes.
3. **Backend adapters** translate core SI values into vendor API representation only at the call/serialization boundary, without changing or exposing a non-SI domain model. For example, a MapLibre camera setter requiring degrees can receive converted radians; the shared camera remains radians.
4. **UI presentation** is the only layer that converts SI quantities into user-facing units such as miles, feet, knots, degrees Fahrenheit, or angular degree labels. UI formatting must not modify the domain model.

## Nonphysical representations

Screen pixels (`_px`), viewport dimensions, map zoom levels, tile XYZ indices, identifiers, colors, and percentage/ratio values are not physical-unit conversions. Mark them explicitly to avoid unit confusion.

## ORC migration traps

- `apps/map_renderer/src/vehicle_motion.hpp` and legacy ZeroMQ commands use latitude/longitude/heading in degrees. Normalize at the legacy adapter; preserve behavior and thresholds (1.5 s prediction, 75 m discontinuity).
- ORC boundary contracts already store `paths_rad`. Preserve those semantics.
- Distinguish geodetic altitude references and vertical datum rather than treating ellipsoidal and terrain-relative height as interchangeable.
- Do not reimplement libNavigationForge geospatial transformations already supplied by that library.

Add deterministic tests for each external conversion boundary when the first implementation is introduced.

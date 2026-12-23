# Inspecting terrain in the osgEarth viewer

Use the existing viewer build with testing enabled. The native relief test writes a small
synthetic pack in the build directory. It contains a 2,400 m ellipsoid summit north of
the tile center, with 600 m steps down the four faces.

```sh
cd build/viewer-osgearth
cmake --build . --target earthforge-viewer native_relief_test viewer_surface_test terrain_pack_test residency_test
ctest -R '^(native_relief|viewer_surface|terrain_pack|residency)[.]' --output-on-failure
EARTHFORGE_WIREFRAME=1 ./earthforge-viewer --backend osgearth --asset-root fixtures/peak \
  --terrain --explore --touch-controls --latitude 0.10986328125 --longitude 0.087890625 --zoom 13
```

Unset `EARTHFORGE_WIREFRAME` for normal rendering. Select **3D view**, then **Layers**
(or L) and cycle relief from 1x to 10x and back. Pan across the summit while toggling
terrain. Check the window title for camera HAE, cached unscaled ground, intersected mesh
height and camera clearance above that mesh. All heights are ellipsoid metres. The
multiplier is the requested scale. Outgoing tiles may retain the previous scale while
the new tiles load. A missing cached height displays as n/a. A flat rendered surface
can still intersect when the source datum is unresolved. Such intersections do not
establish a source elevation.

The native adapter uses the pinned osgEarth revision in dependencies.env. It matches
the 33-sample north-first pack grid to south-first heightfield rows. Layer revisions
invalidate cached elevation and REX receives an elevation-only region invalidation.
The viewer samples Terrain::getHeight after update traversal, using the ellipsoid
output. If no mesh intersects, the camera reserves the pack ceiling of 9,000 m times
the multiplier or the previous floor, whichever is higher.

The asset viewer reserves at most one installed full-world image with bounds
`[-180,-90,180,90]` for the base. Estimated decoded cost must fit both 8 MiB and
one quarter of the imagery budget. Without a world image the fallback is dark blue.
International boundary lines alone cannot identify coastlines.

With FreeType present at configure time, set `EARTHFORGE_UI_FONT` to an installed
Titillium Web TTF. The viewer also looks under the platform font directories and
uses the compact fallback if FreeType or a usable font is missing.

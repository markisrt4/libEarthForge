# Real-data globe

Copy local-world.earth into a directory containing licensed georeferenced
imagery (world-imagery.tif), elevation in metres (world-elevation.tif),
and a georeferenced 3D Tiles tileset.json with its referenced assets.
Remove any layer you do not have. GDAL supports GeoTIFF and other
installed raster drivers. For example, use NASA Blue Marble imagery,
USGS 3DEP elevation, and a licensed municipal 3D Tiles export.
These assets are not bundled. Preserve source attribution and licenses.
The ThreeDTiles URL may also reference an authorized HTTP tileset.
Do not commit access tokens or signed URLs; use a private local scene.
Provider-specific authentication and automatic attribution are not yet
implemented; do not distribute a scene without required credits.

Launch earthforge-viewer --backend osgearth --earth-scene /path/to/local-world.earth
--explore --latitude 42.8 --longitude -83 --zoom 8 --touch-controls
(on one shell line). Keys 1–9 toggle supported visible layers in map
order. One finger pans, two pinch/twist, three drag vertically to tilt.
Arrow keys rotate/tilt, N resets north, Escape exits.

This is a product integration example, not a bundled dataset or
certified external provider. Build only the viewer for interactive
validation; the sealed SDK qualification need not be repeated.

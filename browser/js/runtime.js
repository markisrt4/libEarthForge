// Viewer setup adapted from OpenRoadCode viewer.js @ 769bc3b0 (MIT, docs/OpenRoadCode-LICENSE).
'use strict';

window.EarthForge = {
  // GeoJSON is the degree-based ingress boundary. Keep separate rings and parts.
  boundaries(collection, attribution) {
    const regions = collection.features.map(({geometry, properties}) => {
      const coordinates = geometry.coordinates;
      const paths = {
        LineString: () => [coordinates],
        MultiLineString: () => coordinates,
        Polygon: () => coordinates,
        MultiPolygon: () => coordinates.flat()
      }[geometry.type]?.();
      if (!paths) throw new TypeError('Expected boundary lines or polygons');
      const paths_rad = paths.map(path => path.map(([lon, lat]) => {
        if (!Number.isFinite(lon) || !Number.isFinite(lat) ||
            Math.abs(lon)>180 || Math.abs(lat)>90) throw new RangeError('Invalid WGS84 coordinate');
        return [lon*Math.PI/180, lat*Math.PI/180];
      }));
      return {name:properties?.name ?? properties?.NAME, kind:properties?.kind, paths_rad};
    });
    return {regions, attribution};
  },

  async create(container, C, scene={}, {onError=console.error, onStatus, camera={}}={}) {
    const viewer = new C.Viewer(container, {
      baseLayer:false, terrainProvider:new C.EllipsoidTerrainProvider(),
      geocoder:false, baseLayerPicker:false, animation:false, timeline:false,
      homeButton:false, navigationHelpButton:false, fullscreenButton:false,
      sceneModePicker:false, infoBox:false, selectionIndicator:false,
      requestRenderMode:true, maximumRenderTimeChange:Infinity
    });
    const resources = [];
    function own(resource) {
      if (resource?.destroy) resources.push(resource);
      return resource;
    }
    function destroy() {
      if (viewer.isDestroyed()) return;
      while (resources.length) resources.pop().destroy();
      viewer.destroy();
    }
    try {
      await window.EarthForgeReferenceGlobeLayer(viewer,C);
      const terrain = scene.terrain && window.EarthForgeLocalTerrain(scene.terrain,C);
      terrain?.setVisible(viewer,true);
      const heightAt = terrain?.heightAt;
      own(window.EarthForgeImageryPyramids(viewer,scene.imagery_pyramids ?? [],C));
      own(await window.EarthForgeLocalImageryLayers(viewer,scene.imagery_layers ?? [],C,onError));
      const buildings = scene.map_tiles && own(window.EarthForgeLocalMapTiles(
        viewer,scene.map_tiles,C,heightAt,true,onStatus));
      buildings?.update();
      const roads = scene.roads_max_zoom && own(window.EarthForgeRoadOverlay(
        viewer,C,heightAt,onError,scene.roads_max_zoom,undefined,scene.roads_credit));
      for (const layer of scene.boundaries ?? []) {
        const response = await fetch(layer.url);
        if (!response.ok) throw Error('Boundary data unavailable');
        own(window.EarthForgeBoundaryOverlay(viewer,
          window.EarthForge.boundaries(await response.json(),layer.attribution),C));
      }
      const controls = window.EarthForgeCameraControls(viewer,{
        maximum_tilt_rad:1.45,pitch_step_rad:0.15,pan_step_fraction:0.2,...camera
      },C,heightAt);
      return {viewer,terrain,buildings,roads,controls,destroy,
        entities:viewer.entities,
        follow:options=>own(window.EarthForgeFollow(viewer,{distance_m:1000,...options},C,heightAt))};
    } catch (error) {
      destroy();
      throw error;
    }
  }
};

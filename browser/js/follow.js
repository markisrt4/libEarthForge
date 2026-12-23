// Adapted from OpenRoadCode vehicle_follow.js @ 769bc3b0 (MIT, see docs/OpenRoadCode-LICENSE).
'use strict';
window.EarthForgeFollow = function(viewer, state, C, heightAt=()=>0) {
    const marker = viewer.entities.add({show:false,
      point:{pixelSize:12,color:C.Color.YELLOW,outlineColor:C.Color.BLACK,outlineWidth:2,
             disableDepthTestDistance:Infinity},
      label:{text:state.label ?? '',font:'13px sans-serif',pixelOffset:new C.Cartesian2(0,-22),
             disableDepthTestDistance:Infinity}});
    const update = (position, follow) => {
      if (!position) { marker.show=false; viewer.scene.requestRender(); return true; }
      if (!Number.isFinite(position.longitude_rad) || !Number.isFinite(position.latitude_rad)
          || Math.abs(position.longitude_rad)>Math.PI || Math.abs(position.latitude_rad)>Math.PI/2) return false;
      const ground = heightAt(position.longitude_rad,position.latitude_rad) || 0;
      const next = C.Cartesian3.fromRadians(position.longitude_rad,position.latitude_rad,ground+(state.offset_m ?? 2));
      marker.position = next;
      marker.show = true;
      if (follow) {
        const camera = viewer.camera;
        const centre = new C.Cartesian2(viewer.scene.canvas.clientWidth/2,viewer.scene.canvas.clientHeight/2);
        const ray = camera.getPickRay(centre);
        const anchor = (ray && viewer.scene.globe.pick(ray,viewer.scene)) || camera.pickEllipsoid(centre);
        const distance = anchor ? C.Cartesian3.distance(camera.positionWC,anchor) : state.distance_m;
        const followTarget = C.Cartesian3.fromRadians(position.longitude_rad,position.latitude_rad,ground);
        camera.lookAt(followTarget,new C.HeadingPitchRange(camera.heading,camera.pitch,Math.max(50,distance)));
        camera.lookAtTransform(C.Matrix4.IDENTITY);
      }
      viewer.scene.requestRender();
      return true;
    };
    update.destroy = () => viewer.entities.remove(marker);
    return update;
};

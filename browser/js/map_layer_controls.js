// Adapted from OpenRoadCode map_layer_controls.js @ 769bc3b0 (MIT, see docs/OpenRoadCode-LICENSE).
'use strict';
window.EarthForgeMapLayers = function(viewer,snapshot,controls={}) {
  const actions=['imagery','buildings','roads','places','terrain','terrain-scale','terrain-cues','references'];
  const labels={imagery:'Imagery',buildings:'Buildings',roads:'Roads',places:'Places',terrain:'Relief',
    'terrain-scale':'Height','terrain-cues':'Contours / shade',references:'Grid'};
  let imageryVisible=true,disposed=false;
  const imageryAvailable=Boolean(snapshot.imagery_pyramids?.length || snapshot.imagery || snapshot.imagery_layers?.length || snapshot.map_tiles?.tiles.some(t=>t.imagery_url));
  const isImagery=layer=>!['terrain-cues','reference-globe'].includes(layer.imageryProvider?.earthForgeLayerRole);
  const remove=viewer.imageryLayers.layerAdded.addEventListener(layer=>{if(isImagery(layer))layer.show=imageryVisible;});
  function state() {
    return actions.map(action=>{
      const control=controls[action];
      const available=action==='imagery'?imageryAvailable:Boolean(control && !control.disabled);
      return {action,label:action==='terrain-scale'?control?.label:labels[action],available,
        enabled:available && (action==='imagery'?imageryVisible:Boolean(control.enabled))};
    });
  }
  function request(action) {
    if(disposed || viewer.isDestroyed() || !actions.includes(action))return false;
    if(!state().find(item=>item.action===action).available)return false;
    if(action==='imagery') {
      imageryVisible=!imageryVisible;
      for(let i=0;i<viewer.imageryLayers.length;i++){const layer=viewer.imageryLayers.get(i);if(isImagery(layer))layer.show=imageryVisible;}
      viewer.scene.requestRender();
    } else {
      const control=controls[action];
      if(typeof control.toggle!=='function')return false;
      control.toggle();
    }
    return true;
  }
  return {state,request,destroy(){disposed=true;remove();}};
};

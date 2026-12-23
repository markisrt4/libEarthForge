// Adapted from OpenRoadCode unit_test/test_vehicle_follow.js @ 769bc3b0 (MIT, see docs/OpenRoadCode-LICENSE).
'use strict';
const assert=require('node:assert/strict');
const fs=require('node:fs');
const vm=require('node:vm');
const path=require('node:path');
const test=require('node:test');
const context={window:{}};
vm.runInNewContext(fs.readFileSync(path.join(__dirname,'../follow.js'),'utf8'),context);
test('marker follows live fixes, retains view range and hides on fix loss',()=>{
  let marker,anchor,pose,renders=0;
  const C={Color:{YELLOW:{},BLACK:{}},Cartesian2:class {},
    Cartesian3:{fromRadians:(longitude,latitude,height)=>({longitude,latitude,height}),distance:()=>800},
    HeadingPitchRange:class {constructor(heading,pitch,range){Object.assign(this,{heading,pitch,range});}},
    Matrix4:{IDENTITY:{}}};
  const camera={heading:.6,pitch:-.7,positionWC:{},getPickRay:()=>({}),
    lookAt(target,orientation){anchor=target;pose=orientation;},lookAtTransform(){}};
  const viewer={camera,entities:{add(entity){marker=entity;return entity;}},scene:{canvas:{clientWidth:600,clientHeight:400},
    globe:{pick:()=>({})},requestRender(){renders++;}}};
  const update=context.window.EarthForgeFollow(viewer,{distance_m:1500},C,()=>23);
  update({longitude_rad:-1.4,latitude_rad:.7},true);
  assert.equal(marker.show,true);
  assert.equal(marker.position.height,25);
  assert.equal(anchor.height,23); // Camera target uses ground, avoiding cumulative altitude drift.
  assert.equal(pose.range,800);
  assert.equal(pose.heading,.6);
  assert.equal(pose.pitch,-.7);
  anchor=null;
  update({longitude_rad:-1.41,latitude_rad:.71},false);
  assert.equal(marker.position.longitude,-1.41);
  assert.equal(anchor,null);
  assert.equal(update({longitude_rad:NaN,latitude_rad:0},true),false);
  update(null,true);
  assert.equal(marker.show,false);
  assert.equal(anchor,null);
  assert.equal(renders,3);
});

test('follow preserves shared seam, polar and tile-edge coordinates',async()=>{
  const {locations}=await import('../../../tests/fixtures/locations.mjs');
  const marker={};
  const viewer={entities:{add:()=>marker},scene:{requestRender(){}}};
  const C={Color:{},Cartesian2:class {},
    Cartesian3:{fromRadians:(longitude_rad,latitude_rad,height_m)=>({longitude_rad,latitude_rad,height_m})}};
  const update=context.window.EarthForgeFollow(viewer,{offset_m:5},C,()=>10);
  for (const {id,longitude_rad,latitude_rad} of locations()) {
    assert.equal(update({longitude_rad,latitude_rad},false),true,id);
    assert.deepEqual(marker.position,{longitude_rad,latitude_rad,height_m:15},id);
  }
});

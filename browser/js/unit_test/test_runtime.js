'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const test = require('node:test');
const context = {window:{}};
vm.runInNewContext(fs.readFileSync(path.join(__dirname,'../runtime.js'),'utf8'),context);
const {boundaries,create} = context.window.EarthForge;

test('shared GeoJSON fixture enters once as WGS84 radians',()=>{
  const square = JSON.parse(fs.readFileSync(path.join(__dirname,
    '../../../tools/asset_builder/tests/fixtures/square.geojson'),'utf8'));
  const state = boundaries(square,'fixture');
  assert.equal(state.regions[0].paths_rad[0][1][0],Math.PI/180);
  assert.equal(state.attribution,'fixture');
  for (const value of [181,Infinity,NaN]) {
    square.features[0].geometry.coordinates[0][1][0]=value;
    assert.throws(()=>boundaries(square,'fixture'),/WGS84/);
  }
});

test('offline construction releases mounted layers when later startup fails',async()=>{
  const released=[];
  const C={EllipsoidTerrainProvider:class {},Viewer:class {
    constructor(container,options){
      assert.equal(options.baseLayer,false);
      assert.equal(options.geocoder,false);
    }
    isDestroyed(){return false;}
    destroy(){released.push('viewer');}
  }};
  Object.assign(context.window,{
    EarthForgeReferenceGlobeLayer:async()=>{},
    EarthForgeImageryPyramids:()=>({destroy(){released.push('pyramid');}}),
    EarthForgeLocalImageryLayers:async()=>{throw Error('unavailable');}
  });
  await assert.rejects(create('map',C),/unavailable/);
  assert.deepEqual(released,['pyramid','viewer']);
});

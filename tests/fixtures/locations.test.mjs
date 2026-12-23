import assert from 'node:assert/strict';
import test from 'node:test';
import { locations } from './locations.mjs';

for (const site of locations()) {
  test(site.id, () => {
    const n = 2 ** site.level;
    const col = (site.longitude_rad / Math.PI + 1) * n / 2;
    const row = (1 - Math.asinh(Math.tan(site.latitude_rad)) / Math.PI) * n / 2;
    assert.equal(Math.floor(col) % n, site.x);
    assert.equal(Math.floor(row), site.y);
  });
}

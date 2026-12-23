import { readFileSync } from 'node:fs';

export function locations() {
  const source = readFileSync(new URL('./locations.txt', import.meta.url), 'ascii');
  const [header, ...rows] = source.trim().split(/\r?\n/);
  if (header !== 'id longitude_rad latitude_rad level x y' || !rows.length)
    throw new Error('Invalid location table');
  return rows.map(row => {
    const [id, ...fields] = row.split(/\s+/);
    const values = fields.map(Number);
    if (values.length !== 5 || !values.every(Number.isFinite))
      throw new Error(`Invalid location ${id}`);
    const [longitude_rad, latitude_rad, level, x, y] = values;
    return { id, longitude_rad, latitude_rad, level, x, y };
  });
}

// Builds the two-row RGBA8 material atlas from already attributed CC0 inputs.
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';

const source = process.argv[2];
if (!source) throw Error('usage: node tools/bake-woods-materials.mjs <web-project-root>');
const tiles = [
    'terrain/forest_ground_06_diff_2k.webp',
    'terrain/rock_ground_02_diff_2k.webp',
    'vegetation/penjing-bark.webp',
    'terrain/grass_ground_diff_2k.webp',
].map(name => execFileSync('magick', [path.join(source, 'public/assets', name),
    '-resize', '512x512!', '-colorspace', 'sRGB', '-alpha', 'off', '-depth', '8', 'RGBA:-'],
    {maxBuffer: 2 ** 22}));
const row = 512 * 4;
const output = Buffer.alloc(row * 512 * 4);
for (let i = 0; i < tiles.length; i++) {
    if (tiles[i].length !== row * 512) throw Error('Invalid RGBA8 material length');
    for (let y = 0; y < 512; y++) {
        const destRow = (Math.floor(i / 2) * 512 + y) * row * 2;
        tiles[i].copy(output, destRow + (i % 2) * row, y * row, (y + 1) * row);
    }
}
fs.writeFileSync(new URL('../Contents/Assets/woods-materials.rgba', import.meta.url), output);

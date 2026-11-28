// Repack the original WebP Poly Haven scans; requires ImageMagick.
import fs from 'node:fs';
import path from 'node:path';
import {execFileSync} from 'node:child_process';
import {createHash} from 'node:crypto';
const root=process.argv[2];
if(!root)throw Error('Provide the original Aotai web project root');
const sources=['gray_rocks_diff_4k.webp','lichen_rock_diff_4k.webp'];
const maps=sources.map(f=>execFileSync('magick',[
    path.join(root,'public/assets/terrain',f),'-resize','512x512!','-alpha','on','-depth','8','rgba:-'
],{maxBuffer:2*1024*1024}));
if(maps.some(b=>b.length!==512*512*4))throw Error('Unexpected scan dimensions');
const atlas=Buffer.alloc(1024*512*4);
for(let j=0;j<512;j++)for(let i=0;i<2;i++)maps[i].copy(atlas,(j*1024+i*512)*4,j*2048,(j+1)*2048);
fs.writeFileSync(new URL('../Contents/Assets/aotai-rock.rgba',import.meta.url),atlas);
console.log(createHash('sha256').update(atlas).digest('hex'));

// Node 22+: node tools/bake-valley.mjs /path/to/original-web-project
import fs from 'node:fs';
import path from 'node:path';
import { createHash } from 'node:crypto';

const web = process.argv[2];
if (!web) throw Error('Provide the original web project root');
const dir = path.join(web, 'public/assets/worlds/aotai');
const manifest = JSON.parse(fs.readFileSync(path.join(dir, 'manifest.json')));
const route = JSON.parse(fs.readFileSync(path.join(web, 'src/world/aotai/longwangRouteData.json')));
const hash = bytes => createHash('sha256').update(bytes).digest('hex');
const start = 3955.92, end = 4325.92;
const routeSource = route.route.filter(p => p[4] >= start-100 && p[4] <= end+100);
const origin = [ -19912, 1850, 7584 ];
const tiles = new Map();
const offset = manifest.bounds;
const cell = manifest.tileCells * manifest.surveySampleMetres;
const byGrid = new Map(manifest.tiles.map(t => [t.column+':'+t.row, t]));
const clamp = (v, lo, hi) => Math.max(lo, Math.min(v,hi));
const lerp = (a,b,t) => a+(b-a)*t;
const smooth = (a,b,x) => {const t=clamp((x-a)/(b-a),0,1);return t*t*(3-2*t);};
const normHash = (x,z) => {
    let h=Math.imul(x,374761393)+Math.imul(z,668265263);
    h=Math.imul(h^(h>>>13),1274126177);
    return ((h^(h>>>16))>>>0)/4294967295;
};
function noise(x,z) {
    const a=Math.floor(x),b=Math.floor(z),u=smooth(0,1,x-a),v=smooth(0,1,z-b);
    return lerp(lerp(normHash(a,b),normHash(a+1,b),u),
        lerp(normHash(a,b+1),normHash(a+1,b+1),u),v);
}
function dem(x,z) {
    const key=Math.floor((x-offset.minX)/cell)+':'+Math.floor((z-offset.minZ)/cell);
    let g=tiles.get(key);
    if (!g) {
        const t=byGrid.get(key);
        if (!t) throw Error('DEM tile out of bounds: '+key);
        const b=fs.readFileSync(path.join(dir,t.file));
        if (hash(b)!==t.sha256 || b.toString('ascii',0,4)!=='TBH1' || b.readUInt16LE(6)!==40)
            throw Error('Unverified DEM tile: '+t.file);
        g={ b,w:b.readUInt16LE(8),h:b.readUInt16LE(10),step:b.readFloatLE(12),
            x:b.readFloatLE(16),z:b.readFloatLE(20),s:b.readFloatLE(24),y:b.readFloatLE(28) };
        if (40+g.w*g.h*2!==b.length) throw Error('Invalid grid length');
        tiles.set(key,g);
    }
    const u=(x-g.x)/g.step,v=(z-g.z)/g.step;
    const ix=Math.min(g.w-2,Math.floor(u)),iz=Math.min(g.h-2,Math.floor(v));
    if (ix<0 || iz<0 || u>g.w-1 || v>g.h-1) throw Error('DEM sample outside tile');
    const a=(i,j)=>g.b.readUInt16LE(40+2*(j*g.w+i))*g.s+g.y;
    return lerp(lerp(a(ix,iz),a(ix+1,iz),u-ix),lerp(a(ix,iz+1),a(ix+1,iz+1),u-ix),v-iz)-origin[1];
}
const points=routeSource.map(([x,y,z,w,s])=>({x:x-origin[0],y:y-origin[1],z:z-origin[2],w,s}));
const mixPoint=(a,b,t)=>({x:lerp(a.x,b.x,t),y:lerp(a.y,b.y,t),z:lerp(a.z,b.z,t),
    w:lerp(a.w,b.w,t),s:lerp(a.s,b.s,t)});
function at(s) {
    const i=points.findIndex(p=>p.s>=s);
    if (i<1) throw Error('Route sample outside source');
    const a=points[i-1],b=points[i];
    const p=mixPoint(a,b,(s-a.s)/(b.s-a.s));
    const mag=Math.hypot(b.x-a.x,b.z-a.z);
    return {...p,nx:(b.z-a.z)/mag,nz:(a.x-b.x)/mag};
}
function project(x,z) {
    let best,d=Infinity;
    for (let i=1;i<points.length;i++) {
        const a=points[i-1],b=points[i],dx=b.x-a.x,dz=b.z-a.z;
        const t=clamp(((x-a.x)*dx+(z-a.z)*dz)/(dx*dx+dz*dz),0,1);
        const ex=x-a.x-dx*t,ez=z-a.z-dz*t,dd=ex*ex+ez*ez;
        if (dd>=d) continue;
        d=dd;best={i,t};
    }
    return {...mixPoint(points[best.i-1],points[best.i],best.t),d:Math.sqrt(d)};
}
// Match the old site's drainage side at the ford. Use a continuous centreline
// with gentle smoothing of per-segment normals so water joins never overlap.
const creek=[];
for (let s=3972;s<=4160;s+=2) {
    const p=at(s),a=at(s-5),b=at(s+5),l=Math.hypot(b.x-a.x,b.z-a.z);
    const shift=clamp((s-start-50)*.11,-9,12);
    creek.push({x:p.x+(b.z-a.z)/l*shift,z:p.z+(a.x-b.x)/l*shift,
        y:p.y-.13,w:1.7+.29*noise(p.x*.11,p.z*.13),s});
}
function stream(x,z) {
    let best=null,d=Infinity;
    for(let i=1;i<creek.length;i++) {
        const a=creek[i-1],b=creek[i],dx=b.x-a.x,dz=b.z-a.z,len=dx*dx+dz*dz;
        if(len<1e-7)continue;
        const t=clamp(((x-a.x)*dx+(z-a.z)*dz)/len,0,1);
        const ex=x-a.x-t*dx,ez=z-a.z-t*dz,dd=ex*ex+ez*ez;
        if(dd<d) {d=dd;best=mixPoint(a,b,t);}
    }
    return {...best,d:Math.sqrt(d)};
}
const close = {x:-64,z:-384,nx:129,nz:417,step:1};
const distant = {x:-2048,z:-2304,nx:129,nz:129,step:32};
const wide=(x,z)=>dem(x+origin[0],z+origin[2]);
// Same triangulation as the native far mesh. This pins every near border
// vertex to the actual (not bilinear) adjoining far triangle.
function farPlane(x,z) {
    const ix=Math.floor(x/32)*32,iz=Math.floor(z/32)*32,u=(x-ix)/32,v=(z-iz)/32;
    const a=wide(ix,iz), c=wide(ix,iz+32), b=wide(ix+32,iz),d=wide(ix+32,iz+32);
    return u+v<=1 ? a+(b-a)*u+(c-a)*v : d+(c-d)*(1-u)+(b-d)*(1-v);
}
function detailed(x,z) {
    const edge=Math.min(x-close.x,close.x+close.nx-1-x,z-close.z,close.z+close.nz-1-z);
    const base=wide(x,z)+1.4*(noise(x/9,z/8)-.5)+.43*(noise(x/3,z/4)-.5);
    const p=project(x,z);
    const tread=1-smooth(p.w*.61,p.w+13,p.d);
    let y=lerp(base,p.y+.14*(noise(x*1.1,z*.93)-.5),tread);
    const w=stream(x,z);
    const bank=(1-smooth(w.w*.88,w.w+3.4,w.d))*smooth(3972,3984,w.s)*(1-smooth(4144,4160,w.s));
    y=lerp(y,w.y-.24+.14*noise(x*1.3,z*1.19),bank);
    return lerp(farPlane(x,z),y,smooth(0,13,edge));
}
function bakeGrid(g, get) {
    const b=Buffer.alloc(32+g.nx*g.nz*2);
    b.write('LWG1',0);b.writeUInt16LE(g.nx,4);b.writeUInt16LE(g.nz,6);
    b.writeInt32LE(g.x,8);b.writeInt32LE(g.z,12);b.writeFloatLE(g.step,16);b.writeFloatLE(origin[1],20);
    b.writeUInt32LE(g.nx*g.nz,24);
    for(let j=0;j<g.nz;j++)for(let i=0;i<g.nx;i++) {
        const y=Math.round(get(g.x+i*g.step,g.z+j*g.step)*32);
        if(y< -32768 || y>32767)throw Error('Elevation outside Q5 range');
        b.writeInt16LE(y,32+2*(j*g.nx+i));
    }
    return b;
}
const asset=s=>new URL('../Contents/Assets/'+s,import.meta.url);
const near=bakeGrid(close,detailed),far=bakeGrid(distant,wide);
fs.writeFileSync(asset('valley-near.lwg'),near);
fs.writeFileSync(asset('valley-ridges.lwg'),far);
// Separate licensed route database; no map coordinates leave the game UI.
const table=(arr)=>arr.map(p=>[p.x,p.z,p.y,p.w,p.s-start].map(v=>Number(v.toFixed(4))).join(' ')).join('\n');
const walk=[];
for(let s=start;s<=end+.001;s+=2)walk.push(at(s));
fs.writeFileSync(asset('valley-path.txt'),'LWPATH1 '+walk.length+' '+creek.length+'\n'+
    table(walk)+'\n'+table(creek)+'\n');
fs.writeFileSync(asset('valley-provenance.json'),JSON.stringify({
    upstreamTrackSha256:route.sourceSha256, demSource:manifest.source,
    sampleMetres:manifest.surveySampleMetres, modifiedTerrain:true,
    runtime:{near:hash(near),ridges:hash(far)}, crop:'Longwang Valley / old trailhead, ford, first wooded rise'
},null,2)+'\n');

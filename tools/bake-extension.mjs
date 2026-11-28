// node tools/bake-extension.mjs /path/to/the/original/aotai-web-project
import fs from 'node:fs';
import path from 'node:path';
import {createHash} from 'node:crypto';

const source=process.argv[2];
if(!source)throw Error('Pass the original Aotai web project');
const assets=new URL('../Contents/Assets/',import.meta.url);
const raw=JSON.parse(fs.readFileSync(path.join(source,'src/world/aotai/longwangRouteData.json')));
const intro=fs.readFileSync(new URL('valley-near.lwg',assets));
const introRoute=fs.readFileSync(new URL('valley-path.txt',assets),'utf8');
const metadata=JSON.parse(fs.readFileSync(new URL('valley-provenance.json',assets)));
const sha=bytes=>createHash('sha256').update(bytes).digest('hex');
if(raw.sourceSha256!==metadata.upstreamTrackSha256||sha(intro)!==metadata.runtime.near)throw Error('Intro data does not match the published route');
const START=3955.92,YAOPENG=8042.76,END=9536.52, INTRO_END=370;
const origin={x:-19912,y:1850,z:7584};
const samples=raw.route.filter(p=>p[4]>=START+INTRO_END-160&&p[4]<=END+120)
    .map(([x,y,z,width,s])=>({x:x-origin.x,y:y-origin.y,z:z-origin.z,width,s:s-START}));
const route=[];
const clamp=(v,a,b)=>Math.max(a,Math.min(b,v));
const smooth=(a,b,v)=>{const t=clamp((v-a)/(b-a),0,1);return t*t*(3-2*t);};
const lerp=(a,b,t)=>a+(b-a)*t;
function at(s) {
    const i=samples.findIndex(p=>p.s>=s);
    if(i<1)throw Error('Route is outside its source interval');
    const a=samples[i-1],b=samples[i],t=(s-a.s)/(b.s-a.s);
    return {x:lerp(a.x,b.x,t),y:lerp(a.y,b.y,t),z:lerp(a.z,b.z,t),width:lerp(a.width,b.width,t),s};
}
for(let s=INTRO_END+2;s<END-START;s+=2)route.push(at(s));
route.push(at(END-START));
const [ix,iz]=[intro.readInt32LE(8),intro.readInt32LE(12)];
const [iw,ih]=[intro.readUInt16LE(4),intro.readUInt16LE(6)];
const introSample=(x,z)=>intro.readInt16LE(32+2*((z-iz)*iw+x-ix))/32;
const touchesIntro=(x,z)=>x>=ix&&x<=ix+iw-1&&z>=iz&&z<=iz+ih-1;
const demDir=path.join(source,'public/assets/worlds/aotai');
const manifest=JSON.parse(fs.readFileSync(path.join(demDir,'manifest.json')));
const demTiles=new Map(manifest.tiles.map(t=>[t.column+':'+t.row,t]));
const decoded=new Map(),cell=manifest.tileCells*manifest.surveySampleMetres;
function dem(x,z) {
    x+=origin.x;z+=origin.z;
    const key=Math.floor((x-manifest.bounds.minX)/cell)+':'+Math.floor((z-manifest.bounds.minZ)/cell);
    let g=decoded.get(key);
    if(!g) {
        const item=demTiles.get(key);
        if(!item)throw Error('DEM outside source: '+x+','+z);
        const b=fs.readFileSync(path.join(demDir,item.file));
        if(b.toString('ascii',0,4)!=='TBH1'||b.readUInt16LE(6)!==40||sha(b)!==item.sha256)throw Error(item.file);
        g={b,w:b.readUInt16LE(8),h:b.readUInt16LE(10),step:b.readFloatLE(12),
            x:b.readFloatLE(16),z:b.readFloatLE(20),scale:b.readFloatLE(24),base:b.readFloatLE(28)};
        if(b.length!==40+2*g.w*g.h)throw Error(item.file);
        decoded.set(key,g);
    }
    const u=(x-g.x)/g.step,v=(z-g.z)/g.step;
    const i=Math.min(g.w-2,Math.floor(u)),j=Math.min(g.h-2,Math.floor(v));
    if(i<0||j<0||u>g.w-1||v>g.h-1)throw Error('DEM grid bounds');
    const read=(i,j)=>g.b.readUInt16LE(40+2*(j*g.w+i))*g.scale+g.base-origin.y;
    return lerp(lerp(read(i,j),read(i+1,j),u-i),lerp(read(i,j+1),read(i+1,j+1),u-i),v-j);
}
const far={x:-4096,z:-8192,w:321,h:385,step:32};
const q5=y=>{const q=Math.round(y*32);if(!Number.isInteger(q)||q<-1048576||q>1048576)throw Error('Q5 elevation overflow: '+y);return q;};
const coarse=Buffer.alloc(32+4*far.w*far.h);
coarse.write('LWG2');coarse.writeUInt16LE(far.w,4);coarse.writeUInt16LE(far.h,6);
coarse.writeInt32LE(far.x,8);coarse.writeInt32LE(far.z,12);coarse.writeFloatLE(far.step,16);
coarse.writeFloatLE(origin.y,20);coarse.writeUInt32LE(far.w*far.h,24);
for(let j=0;j<far.h;j++)for(let i=0;i<far.w;i++) {
    // Resist flattening high ridges without altering the original near mesh.
    coarse.writeInt32LE(q5(dem(far.x+i*32,far.z+j*32)),32+4*(j*far.w+i));
}
function coarsePlane(x,z) {
    const u=(x-far.x)/32,v=(z-far.z)/32,i=Math.floor(u),j=Math.floor(v),a=u-i,b=v-j;
    const get=(i,j)=>coarse.readInt32LE(32+4*(j*far.w+i))/32;
    const A=get(i,j),B=get(i+1,j),C=get(i,j+1),D=get(i+1,j+1);
    return a+b<=1?A+(B-A)*a+(C-A)*b:D+(C-D)*(1-a)+(B-D)*(1-b);
}
const key=(x,z)=>`${x}:${z}`;
const coarseCells=new Map();
for(let i=1;i<samples.length;i++) {
    const a=samples[i-1],b=samples[i],cx=(a.x+b.x)*.5,cz=(a.z+b.z)*.5;
    for(let z=Math.floor((cz-100)/32);z<=Math.floor((cz+100)/32);z++)
        for(let x=Math.floor((cx-100)/32);x<=Math.floor((cx+100)/32);x++) {
            const id=key(x,z);
            if(!coarseCells.has(id))coarseCells.set(id,[]);
            coarseCells.get(id).push(i);
        }
}
function project(x,z,near) {
    let best=Infinity,p=null;
    for(const i of near??[]) {
        const a=samples[i-1],b=samples[i],dx=b.x-a.x,dz=b.z-a.z,d2=dx*dx+dz*dz;
        if(d2<1e-7)continue;
        const t=clamp(((x-a.x)*dx+(z-a.z)*dz)/d2,0,1),e=(x-a.x-dx*t)**2+(z-a.z-dz*t)**2;
        if(e<best){best=e;p={y:lerp(a.y,b.y,t),s:lerp(a.s,b.s,t),width:lerp(a.width,b.width,t)};}
    }
    return {...p,d:Math.sqrt(best)};
}
const required=new Map();
for(const p of route) {
    const tx=Math.floor(p.x/32),tz=Math.floor(p.z/32);
    for(let z=tz-2;z<=tz+2;z++)for(let x=tx-2;x<=tx+2;x++) {
        const bx=x*32,bz=z*32;
        if(bx>=ix&&bx<ix+iw-1&&bz>=iz&&bz<iz+ih-1)continue;
        const d=project(bx+16,bz+16,coarseCells.get(key(x,z)));
        if(d.d<=68&&d.s>=INTRO_END-32&&d.s<=END-START+33)required.set(key(x,z),{x,z,s:clamp(d.s,0,END-START)});
    }
}
const built=[...required.values()].sort((a,b)=>a.z-b.z||a.x-b.x);
if(!built.length||built.length>1000||route.length>3200)throw Error('Route is outside asset bounds');
const noise=(x,z)=>Math.sin(x*.24+z*.18)*.24+Math.sin(x*.79-z*.31)*.09;
function makeCamp(absolute,side,length,width) {
    const s=absolute-START,p=at(s),a=at(s-2),b=at(Math.min(END-START,s+2));
    const d=Math.hypot(b.x-a.x,b.z-a.z),ux=(b.x-a.x)/d,uz=(b.z-a.z)/d;
    const nx=uz,nz=-ux;
    const x=p.x+nx*side*(side===1?8:6),z=p.z+nz*side*(side===1?8:6);
    return {...p,s,x,z,ux,uz,nx,nz,length,width,waterX:x+nx*side*(width+4),waterZ:z+nz*side*(width+4)};
}
const camps=[makeCamp(YAOPENG,1,12,7),makeCamp(END,-1,14,8)];
function fine(x,z) {
    if(touchesIntro(x,z))return introSample(x,z);
    const tx=Math.floor(x/32),tz=Math.floor(z/32);
    if((x%32===0||z%32===0) &&
        (![tx,...(x%32===0?[tx-1]:[])].every(a=>[tz,...(z%32===0?[tz-1]:[])].every(b=>
            required.has(key(a,b))||touchesIntro(a*32+16,b*32+16)))))return coarsePlane(x,z);
    const d=project(x,z,coarseCells.get(key(tx,tz)));
    const ground=dem(x,z)+noise(x,z);
    if(!Number.isFinite(d.d))return ground;
    const trail=1-smooth(d.width*.5,d.width+12,d.d);
    const after=1-smooth(END-START+5,END-START+24,d.s);
    let y=lerp(ground,d.y+noise(x*1.6,z*1.5)*.19,trail*after);
    const away=smooth(d.width*.60,d.width+2,d.d);
    for(const camp of camps) {
        const u=(x-camp.x)*camp.ux+(z-camp.z)*camp.uz;
        const v=(x-camp.x)*camp.nx+(z-camp.z)*camp.nz;
        const clearing=1-smooth(.90,2.6,Math.hypot(u/camp.length,v/camp.width));
        const base=camp.y+u*(camp.s>5000?.12:.055)+v*.035+noise(x,z)*.23;
        y=lerp(y,base,clearing*away);
        const water=Math.hypot(x-camp.waterX,z-camp.waterZ);
        y=lerp(y,camp.y-1.13+Math.max(0,water-.9)*.11,(1-smooth(1.2,4.8,water))*away);
    }
    return y;
}
const payload=Buffer.alloc(16+20*route.length+built.length*(12+4*33*33));
payload.write('LWX2');payload.writeUInt32LE(route.length,4);payload.writeUInt32LE(built.length,8);
let cursor=16;
for(const p of route)for(const n of [p.x,p.z,p.y,p.width,p.s]){
    payload.writeFloatLE(n,cursor);cursor+=4;
}
for(const b of built) {
    payload.writeInt32LE(b.x,cursor);payload.writeInt32LE(b.z,cursor+4);payload.writeFloatLE(b.s,cursor+8);cursor+=12;
    for(let j=0;j<=32;j++)for(let i=0;i<=32;i++){
        payload.writeInt32LE(q5(fine(b.x*32+i,b.z*32+j)),cursor);cursor+=4;
    }
}
if(cursor!==payload.length||!introRoute.startsWith('LWPATH1 186 '))throw Error('Wrong end of route asset');
fs.writeFileSync(new URL('route-extension.lwx',assets),payload);
fs.writeFileSync(new URL('route-ridges.lwg',assets),coarse);
console.log(`${route.length} points, ${built.length} terrain tiles, ${(END-START).toFixed(2)}m from the old entrance\n${sha(payload)} route-extension.lwx\n${sha(coarse)} route-ridges.lwg`);

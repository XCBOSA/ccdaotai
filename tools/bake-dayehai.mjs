// node tools/bake-dayehai.mjs /path/to/original-aotai-web-project
import fs from 'node:fs';
import os from 'node:os';
import nodePath from 'node:path';
import { createHash } from 'node:crypto';
import { createRequire } from 'node:module';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { gunzipSync } from 'node:zlib';
import { bakeLandmarks, poolCut, cutTerrain } from './bake-aotai-landmarks.mjs';

const root=process.argv[2]&&nodePath.resolve(process.argv[2]);
if(!root)throw Error('Provide the original Aotai web project root');
const assets=new URL('../Contents/Assets/',import.meta.url);
const json=p=>JSON.parse(fs.readFileSync(p,'utf8'));
const sha=b=>createHash('sha256').update(b).digest('hex');
const origin=[-19912,1850,7584], START=3955.92, OLD_END=9536.52;
const assetsDir=nodePath.join(root,'public/assets/worlds/aotai');
const sourceDir=nodePath.join(root,'src/world/aotai');
const sourceRoute=json(nodePath.join(sourceDir,'routeData.json'));
const lower=json(nodePath.join(sourceDir,'longwangRouteData.json'));
const manifest=json(nodePath.join(assetsDir,'manifest.json'));
const read=(file,sum,gzip=false)=>{
    let b=fs.readFileSync(nodePath.join(assetsDir,file));
    if(sum&&sha(b)!==sum)throw Error('Unverified source '+file);
    if(gzip)b=gunzipSync(b);
    return b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength);
};
const clamp=(v,a,b)=>Math.max(a,Math.min(b,v));
const mix=(a,b,t)=>a+(b-a)*t;
const smooth=(a,b,v)=>{const t=clamp((v-a)/(b-a),0,1);return t*t*(3-2*t);};
const dist=(a,b)=>Math.hypot(a.x-b.x,a.z-b.z);
const at=(a,b,t)=>({x:mix(a.x,b.x,t),z:mix(a.z,b.z,t),y:mix(a.y,b.y,t),width:mix(a.width,b.width,t),s:mix(a.s,b.s,t)});
const key=(x,z)=>z*4096+x;
const contact=(p,a,b)=>{
    const dx=b.x-a.x,dz=b.z-a.z,d2=dx*dx+dz*dz;
    const t=d2?clamp(((p.x-a.x)*dx+(p.z-a.z)*dz)/d2,0,1):0;
    return { ...at(a,b,t), d:Math.hypot(p.x-a.x-t*dx,p.z-a.z-t*dz), t };
};
const projected=(p,route,indices=route.keys())=>{
    let best={d:Infinity};
    for(const i of indices)if(i>0){
        const q=contact(p,route[i-1],route[i]);
        if(q.d<best.d)best={...q,index:i};
    }
    return best;
};
const temporary=fs.mkdtempSync(nodePath.join(os.tmpdir(),'aotai-source-'));
try {
    const requireSource=createRequire(nodePath.join(root,'package.json'));
    const {rolldown}=await import(pathToFileURL(requireSource.resolve('rolldown')).href);
    const bundle=await rolldown({
        input:fileURLToPath(new URL('upstream-dayehai.ts',import.meta.url)),
        resolve:{alias:{'@aotai':sourceDir}},
    });
    const adapter=nodePath.join(temporary,'world.mjs');
    await bundle.write({ file:adapter, format:'esm', codeSplitting:false });
    await bundle.close();
    const src=await import(pathToFileURL(adapter).href);
    const world=src.AotaiWorld.fromPacket({
        manifest,revision:1,
        overview:read(manifest.overview.file,manifest.overview.sha256),
        // Only the DEM tiles intersecting the ported crop are necessary.
        tiles:manifest.tiles.filter(t=>t.column>=1&&t.column<=14&&t.row>=4&&t.row<=11)
            .map(t=>({column:t.column,row:t.row,bytes:read(t.file,t.sha256)})),
        trails:read('tangkou-baiqi-cf6009c15bcb.tbp',lower.sourceSha256),
        landCover:read('land-cover-b1f8359ccbb8.tbc',undefined,true),
    });
    const wx=x=>x+origin[0],wz=z=>z+origin[2];
    const structureGround=(x,z)=>world.heightAt(x,z);
    const dem=(x,z)=>world.reconstructedHeightAt(wx(x),wz(z))-origin[1];
    const arr=src.AOTAI_MAINLINE_SECTIONS;
    const first=arr.findIndex(p=>p.id==='way/199946472');
    const last=arr.findIndex(p=>p.id==='way/468360928');
    if(first<0||last<=first)throw Error('Missing ordered mainline sections');
    const sections=arr.slice(first,last+1);
    const survey=sections.flatMap((section,i)=>section.points.slice(i>0?1:0))
        .map(([x,z])=>({x:x-origin[0],z:z-origin[2],y:0,width:1.04,s:0}));
    const raw=lower.route.map(([x,y,z,width,s])=>({x:x-origin[0],y:y-origin[1],z:z-origin[2],width,s:s-START}));
    const startAt=raw.findIndex(p=>p.s>=OLD_END-START);
    const preserved=at(raw[startAt-1],raw[startAt],(OLD_END-START-raw[startAt-1].s)/(raw[startAt].s-raw[startAt-1].s));
    const pathEnd=raw.at(-1);
    const join=projected(pathEnd,survey);
    if(join.d>.5||join.index>=sections[0].points.length)throw Error('Refusing to bridge an unmatched mainline');
    const path=[preserved,...raw.slice(startAt)];
    const fixed=path.length-1;
    const remaining=[join,...survey.slice(join.index)];
    for(const target of remaining) {
        const p=path.at(-1),d=dist(p,target);
        if(d<.05)continue;
        const steps=Math.ceil(d/2);
        for(let j=1;j<=steps;j++) {
            const t=j/steps,x=mix(p.x,target.x,t),z=mix(p.z,target.z,t);
            const y=structureGround(wx(x),wz(z))-origin[1];
            path.push({x,y,z,width:target.width,s:p.s+d*t});
        }
    }
    // Make the sub-metre overlap between source surveys monotonic without
    // inserting a straight connector between unrelated tracks.
    for(let i=fixed+1;i<path.length;i++) {
        const a=path[i-1],b=path[i],h=dist(a,b)*.88;
        b.y=clamp(b.y,a.y-h,a.y+h);
    }
    for(let i=path.length-2;i>fixed;i--) {
        const a=path[i],b=path[i+1],h=dist(a,b)*.88;
        a.y=clamp(a.y,b.y-h,b.y+h);
    }
    const end=path.at(-1);
    if(path.length>27000||dist(end,{x:src.DAYEHAI.x-origin[0],z:src.DAYEHAI.z-origin[2]})>150)throw Error('Unexpected end station');
    console.log(`Path: ${(end.s/1000).toFixed(3)}km from old entrance, ${sections.length} source ways, ${path.length} new knots.`);

    const old=fs.readFileSync(new URL('route-extension.lwx',assets));
    if(old.toString('ascii',0,4)!=='LWX2')throw Error('Unsupported previous route format');
    const oldTiles=new Map();
    for(let i=0,o=16+20*old.readUInt32LE(4);i<old.readUInt32LE(8);i++,o+=12+4*1089)
        oldTiles.set(key(old.readInt32LE(o),old.readInt32LE(o+4)),o);
    const oldGrid=fs.readFileSync(new URL('route-ridges.lwg',assets));
    const ox=oldGrid.readInt32LE(8),oz=oldGrid.readInt32LE(12),ow=oldGrid.readUInt16LE(4),oh=oldGrid.readUInt16LE(6);
    const fromOld=(x,z)=>{
        const i=(x-ox)/32,j=(z-oz)/32;
        return i>=0&&j>=0&&i<ow&&j<oh?oldGrid.readInt32LE(32+4*(j*ow+i))/32:null;
    };
    const far={x:-5120,z:-15360,w:1409,h:641,step:32};
    const scree=(x,z)=>Math.max(src.stoneSeaStone(x,z),src.pyramidStone(x,z),src.wanxianStone(x,z),
        src.dongyuanStone(x,z),src.feijiStoneAt(x,z),src.maijiStoneAt(x,z),src.aoshanStoneAt(x,z));
    const coarse=Buffer.alloc(32+4*far.w*far.h);
    coarse.write('LWG2');coarse.writeUInt16LE(far.w,4);coarse.writeUInt16LE(far.h,6);
    coarse.writeInt32LE(far.x,8);coarse.writeInt32LE(far.z,12);coarse.writeFloatLE(32,16);
    coarse.writeFloatLE(origin[1],20);coarse.writeUInt32LE(far.w*far.h,24);
    // Height and geology are separate archives. A world-fixed material
    // field prevents a long scree tongue turning green at a mesh LOD seam.
    const geology=Buffer.alloc(24+far.w*far.h);
    geology.write('LWR1');geology.writeUInt16LE(far.w,4);geology.writeUInt16LE(far.h,6);
    geology.writeInt32LE(far.x,8);geology.writeInt32LE(far.z,12);
    geology.writeUInt32LE(far.step,16);geology.writeUInt32LE(far.w*far.h,20);
    for(let j=0;j<far.h;j++)for(let i=0;i<far.w;i++) {
        const x=far.x+32*i,z=far.z+32*j;
        coarse.writeInt32LE(Math.round((fromOld(x,z)??dem(x,z))*32),32+4*(j*far.w+i));
        geology[24+j*far.w+i]=Math.round(clamp(scree(wx(x),wz(z)),0,1)*255);
    }
    const coarseAt=(x,z)=>{
        const tx=Math.floor(x/32),tz=Math.floor(z/32);
        const fetch=(i,j)=>coarse.readInt32LE(32+4*((j-far.z/32)*far.w+(i-far.x/32)))/32;
        const u=x/32-tx,v=z/32-tz;
        const a=fetch(tx,tz),b=fetch(tx+1,tz),c=fetch(tx,tz+1),d=fetch(tx+1,tz+1);
        return u+v<=1?a+(b-a)*u+(c-a)*v:d+(c-d)*(1-u)+(b-d)*(1-v);
    };
    const cells=new Map();
    for(let i=1;i<path.length;i++){
        const a=path[i-1],b=path[i];
        for(let z=Math.floor((Math.min(a.z,b.z)-95)/32);z<=Math.floor((Math.max(a.z,b.z)+95)/32);z++)
            for(let x=Math.floor((Math.min(a.x,b.x)-95)/32);x<=Math.floor((Math.max(a.x,b.x)+95)/32);x++){
                const id=key(x,z),cell=cells.get(id)??{x,z,indices:[]};
                cell.indices.push(i);cells.set(id,cell);
            }
    }
    const playableSites=sourceRoute.waypoints.slice(
        sourceRoute.waypoints.findIndex(p=>p.id==='songlin'),sourceRoute.waypoints.findIndex(p=>p.id==='dayehai')+1);
    const sites=playableSites.map(p=>{
        const x=p.x-origin[0],z=p.z-origin[2],q=projected({x,z},path);
        return { id:p.id,name:p.name,x,z,mark:q.s,routeOffset:q.d,source:p.feature };
    });
    // Viewpoints from the source game's archived photo comparison. These
    // are separate from the OSM position/name of each parent landmark.
    const photoViews=[
        ['liang1-ledge','梁1 岩壁',-6186.910,-2458.810,'feiji-2026-09-27/desktop-liang1-ledge-final',.75],
        ['liang2-crest','梁2 刃脊',-4917.200,-3074.610,'feiji-2026-09-27/desktop-liang2-near',.75],
        ['tower3-overlook','远望塔3',2676.490,-3918.250,'pyramid-2026-09-27/final-tower3-from-tower2',44],
        ['xiyuan-camp-meadow','西塬营地草甸',5328.93,-3294.35,'xiyuan-2026-09-28/camp-meadow-local',60],
    ].map(([id,name,e,n,source,maxOffset])=>{
        const x=e-origin[0],z=n-origin[2],q=projected({x,z},path);
        if(q.d>maxOffset)throw Error('Archived view moved away from the source trail: '+id);
        return {id,name,x,z,mark:q.s,routeOffset:q.d,source};
    });
    // Fill the footprint around both surveyed lakes and named nearby sites.
    // Regional terrain uses the same shoreline sculpting as the browser.
    const extents=[...sites.map(p=>({...p,r:96})),
        ...[src.DAYEHAI,src.ERYEHAI].map(p=>({x:p.x-origin[0],z:p.z-origin[2],r:245}))];
    for(const p of extents)for(let z=Math.floor((p.z-p.r)/32);z<=Math.floor((p.z+p.r)/32);z++)
        for(let x=Math.floor((p.x-p.r)/32);x<=Math.floor((p.x+p.r)/32);x++){
            const id=key(x,z);
            if(!cells.has(id)&&dist({x:x*32+16,z:z*32+16},p)<=p.r)cells.set(id,{x,z,indices:[]});
        }
    const chosen=new Map();
    for(const [id,cell] of cells)if(!oldTiles.has(id)){
        const center={x:cell.x*32+16,z:cell.z*32+16},p=projected(center,path,cell.indices);
        if(p.d<=78||extents.some(s=>dist(center,s)<=s.r))
            chosen.set(id,{...cell,mark:p.s??projected(center,path).s});
    }
    const built=[...chosen.values()].sort((a,b)=>a.z-b.z||a.x-b.x);
    if(!built.length||built.length>16000)throw Error('Unsupported terrain tile count');
    const thirdBench=sites.find(s=>s.id==='liang3');
    const trailContact=(x,z)=>{
        const p={x:x-origin[0],z:z-origin[2]};
        // Only distances near the tread affect authored objects; the index
        // covers the whole protection envelope, even around a tight turn.
        return projected(p,path,cells.get(key(Math.floor(p.x/32),Math.floor(p.z/32)))?.indices??[]);
    };
    const catalog=sites.flatMap(s=>[s,...photoViews.filter(p=>p.id.startsWith(s.id+'-'))]);
    // Preserve the original catalog order and endpoint shortcut.
    if(catalog.at(-1)?.id!=='dayehai')throw Error('Dayehai must close the catalog');
    let springCuts=[];
    // Every corner of a 2 m cell touching a catchment must sit below its
    // rim. Lowering only the centre still lets triangles cut through the
    // pond at its edges. Blend the last few samples into the natural bank.
    function upperHeight(x,z) {
        const tx=Math.floor(x/32),tz=Math.floor(z/32);
        const around=[];
        for(const a of x%32===0?[tx-1,tx]:[tx])for(const b of z%32===0?[tz-1,tz]:[tz]){
            const id=key(a,b),o=oldTiles.get(id);
            if(o!==undefined)return old.readInt32LE(o+12+4*((z-b*32)*33+x-a*32))/32;
            around.push(id);
        }
        const isEdge=around.some(id=>!chosen.has(id));
        if(isEdge)return coarseAt(x,z);
        const p=projected({x,z},path,cells.get(key(tx,tz))?.indices??[]);
        const original=structureGround(wx(x),wz(z))-origin[1];
        const joinBlend=smooth(OLD_END-START-2,OLD_END-START+36,p.s);
        const tread=1-smooth(1.25,11.5,p.d);
        let h=p.d>=15?original:mix(original,p.y,tread*joinBlend);
        for(const spring of springCuts){
            if(x<spring.minX-3.6||x>spring.maxX+3.6||z<spring.minZ-3.6||z>spring.maxZ+3.6)continue;
            h=cutTerrain(spring,x,z,h);
        }
        return h;
    }
    const rootedTerrain=(e,n)=>{
        const x=e-origin[0],z=n-origin[2];
        if(!chosen.has(key(Math.floor(x/32),Math.floor(z/32))))return coarseAt(x,z)+origin[1];
        const i=Math.floor(x/2)*2,j=Math.floor(z/2)*2;
        const u=(x-i)*.5,v=(z-j)*.5,q=(x,z)=>Math.round(upperHeight(x,z)*16)/16;
        const a=q(i,j),b=q(i+2,j),c=q(i,j+2),d=q(i+2,j+2);
        return origin[1]+(u+v<=1?a+(b-a)*u+(c-a)*v:d+(c-d)*(1-u)+(b-d)*(1-v));
    };
    // The authored planting footprints exclude all catchments, so uncut
    // terrain is exactly what the runtime will load under their roots.
    const art=bakeLandmarks(src,world,origin,catalog,structureGround,trailContact,rootedTerrain);
    if(art.pools.length!==5)throw Error('Unexpected catchment count');
    springCuts=art.pools.map(poolCut);
    const data=Buffer.alloc(16+20*(path.length-1)+built.length*(12+2*17*17));
    data.write('LWA2');data.writeUInt32LE(path.length-1,4);data.writeUInt32LE(built.length,8);
    let pos=16;
    for(const p of path.slice(1))for(const value of [p.x,p.z,p.y,p.width,p.s]){
        data.writeFloatLE(value,pos);pos+=4;
    }
    for(const t of built){
        data.writeInt16LE(t.x,pos);data.writeInt16LE(t.z,pos+2);data.writeFloatLE(t.mark,pos+4);pos+=8;
        const x=wx(t.x*32+16),z=wz(t.z*32+16);
        const rock=scree(x,z);
        // Browser places this conifer belt from a separate field, so the
        // generic cover query omits it. Restore that source field in CCD.
        const y=structureGround(x,z);
        const firRim=Math.max(src.feijiForestAt(x,z,y)*.83,src.pyramidForest(x,z,y)*.72);
        // Photos show an open shoulder on the Liang 3 crest with dark
        // woodland on the flanks, not a curtain of trees across the top.
        const d3=Math.hypot((x-wx(thirdBench.x)-18)*.78,(z-wz(thirdBench.z)-5)*1.28);
        const crest=.12+.88*smooth(42,105,d3);
        const xy=[src.XIYUAN_PASS,src.XIYUAN_CAMP].map(p=>Math.hypot(x-p.x,z-p.z));
        const close=1-smooth(58,113,Math.min(...xy));
        // Within the authored camp/pass plots, don't grow a second random
        // stand or tall generic grass over the real approach/short turf.
        for(const v of [Math.max(world.vegetationDensityAt(x,z,'tree'),firRim)*crest*(1-.95*close),
            world.vegetationDensityAt(x,z,'shrub')*(1-.87*close),
            world.vegetationDensityAt(x,z,'ground')*.78*(1-.83*close),rock]){
            data.writeUInt8(Math.round(clamp(v,0,1)*255),pos++);
        }
        for(let j=0;j<=16;j++)for(let i=0;i<=16;i++){
            const h=Math.round(upperHeight(32*t.x+2*i,32*t.z+2*j)*16);
            if(h< -32768||h>32767||!Number.isInteger(h))throw Error('Terrain Q4 overflow');
            data.writeInt16LE(h,pos);pos+=2;
        }
    }
    if(pos!==data.length)throw Error('Invalid route archive length');
    const shoreMacro=(name,points)=>name+' \\\n'+points.map(([x,z])=>
        `    {${(x-origin[0]).toFixed(3)}f,${(z-origin[2]).toFixed(3)}f},`).join(' \\\n')+'\n';
    const landmarks='#ifndef CCD_AOTAI_ROUTE_DATA_H\n#define CCD_AOTAI_ROUTE_DATA_H\n'+
        `#define TRAIL_END_METRE ${end.s.toFixed(3)}f\n#define TRAIL_PINE_METRE ${(10404.12-START).toFixed(2)}f\n`+
        '#define AOTAI_UPPER_LANDMARKS \\\n'+catalog.map(p=>
            `    {"${p.id}","${p.name}",${p.x.toFixed(2)}f,${p.z.toFixed(2)}f,${p.mark.toFixed(2)}f},`).join(' \\\n')+
        '\n#define '+shoreMacro('AOTAI_DAYEHAI_SHORE',src.DAYEHAI_SHORE)+
        '#define '+shoreMacro('AOTAI_ERYEHAI_SHORE',src.ERYEHAI_SHORE)+'#endif\n';
    const filenames={'aotai-wide.lwg':coarse,'aotai-scree.lwr':geology,'aotai-upper.lwa':data,'aotai-landmarks.lsm':art.data,
        'aotai-collision.lwc':art.collider};
    for(const [name,b] of Object.entries(filenames))fs.writeFileSync(new URL(name,assets),b);
    fs.writeFileSync(new URL('../Contents/aotai-route-data.h',import.meta.url),landmarks);
    fs.writeFileSync(new URL('aotai-provenance.json',assets),JSON.stringify({
        source:sourceRoute.source,topology:sections.map(p=>p.id),seamMetres:join.d,
        crop:far,origin,courseMetres:end.s,sites,photoViews,modeledSites:art.info,catchments:art.pools,
        feijiArchive:art.feijiArchive,pyramidArchive:art.pyramidArchive,xiyuanCover:art.xiyuanCover,
        sourceSha256:{
            osm:sha(fs.readFileSync(nodePath.join(sourceDir,'routeData.json'))),
            dem:manifest.source.sha256,tangkou:lower.sourceSha256,
        },runtime:Object.fromEntries(Object.entries(filenames).map(([name,b])=>[name,sha(b)])),
    },null,2)+'\n');
    console.log(`Baked ${built.length} near tiles; CPU height archives ${((coarse.length+data.length)/1048576).toFixed(2)} MiB.`);
} finally { fs.rmSync(temporary,{recursive:true,force:true}); }

// Convert the source project's hand-authored, photo-oriented scene meshes.
// No photos, textures from reference photos, or Babylon runtime are packaged.
export function poolCut(p){
    return {minX:2*Math.floor((p.minX-.02)/2),minZ:2*Math.floor((p.minZ-.02)/2),
        maxX:2*Math.ceil((p.maxX+.02)/2),maxZ:2*Math.ceil((p.maxZ+.02)/2),bed:p.level-.15};
}
export function cutTerrain(p,x,z,h){
    const dx=Math.max(p.minX-x,x-p.maxX,0);
    const dz=Math.max(p.minZ-z,z-p.maxZ,0);
    const t=Math.min(1,Math.hypot(dx,dz)/3.6);
    const weight=1-t*t*(3-2*t);
    return Math.min(h,h+(p.bed-h)*weight);
}

export function bakeLandmarks(src,world,origin,sites,ground,trailContact,terrain=ground) {
    const trailDistance=(x,z)=>trailContact(x,z).d;
    const material={ foliage:3,grass:6,stone:10,metal:11,water:12,wood:13,paint:14,ridge:15,firNeedle:16 };
    const tint=(rgb,kind,value=1)=>[...rgb.map(c=>Math.round(Math.max(0,Math.min(255,c*value)))),material[kind]];
    const rock=(v=.5)=>tint([155,157,146],'stone',.80+v*.30);
    const wood=(v=.5)=>tint([127,107,78],'wood',.75+v*.38);
    const water=tint([57,111,117],'water');
    const f=(g,n,k)=>g.colors?.[n*4+k]??0;
    const woodPlant=(g,n)=>{
        const tag=f(g,n,0);
        if(tag===0)return tint([105,87,66],'wood',.85+f(g,n,3)*.2);
        if(tag===1)return tint([165,153,128],'wood',.85+f(g,n,3)*.2);
        if(tag===2||tag===7)return tint([69,105,44],'foliage',.70+f(g,n,3)*.3);
        return tint([84,117,50],'grass',.80+f(g,n,3)*.25);
    };
    const chunks=[];
    const info={};
    const collision=new Map();
    const pools=[];
    function recordPool(id,g){
        // Use the flat catchment faces, not the narrow jet above them. A
        // near-horizontal tube cap can be quantized away and is not a pond.
        const p=g.positions;
        let minX=Infinity,minZ=Infinity,maxX=-Infinity,maxZ=-Infinity,level=Infinity;
        for(let i=0;i<g.indices.length;i+=3){
            const a=g.indices[i]*3,b=g.indices[i+1]*3,c=g.indices[i+2]*3;
            if(p[a+1]!==p[b+1]||p[a+1]!==p[c+1])continue;
            if(Math.abs((p[b]-p[a])*(p[c+2]-p[a+2])-(p[c]-p[a])*(p[b+2]-p[a+2]))<.0005)continue;
            if(p[a+1]>level)continue;
            if(p[a+1]<level){
                level=p[a+1];minX=minZ=Infinity;maxX=maxZ=-Infinity;
            }
            for(const j of [a,b,c]){
                minX=Math.min(minX,p[j]);maxX=Math.max(maxX,p[j]);
                minZ=Math.min(minZ,p[j+2]);maxZ=Math.max(maxZ,p[j+2]);
            }
        }
        if(!Number.isFinite(level)||maxX-minX<.4||maxZ-minZ<.4)throw Error('Missing flat catchment '+id);
        const pool={id,minX:minX-origin[0],minZ:minZ-origin[2],
            maxX:maxX-origin[0],maxZ:maxZ-origin[2],level:level-origin[1]};
        pools.push(pool);return pool;
    }
    function rasterSolid(a,b,c,visit){
        const ax=a[0]-origin[0],az=a[2]-origin[2];
        const bx=b[0]-a[0],bz=b[2]-a[2],cx=c[0]-a[0],cz=c[2]-a[2];
        const den=bx*cz-bz*cx;
        if(Math.abs(den)<1e-6)return;
        const x0=Math.floor(2*(ax+Math.min(0,bx,cx))),x1=Math.floor(2*(ax+Math.max(0,bx,cx)));
        const z0=Math.floor(2*(az+Math.min(0,bz,cz))),z1=Math.floor(2*(az+Math.max(0,bz,cz)));
        for(let z=z0;z<=z1;z++)for(let x=x0;x<=x1;x++){
            const xx=(x+.5)*.5-ax,zz=(z+.5)*.5-az;
            const u=(xx*cz-zz*cx)/den,v=(bx*zz-bz*xx)/den;
            if(u<-.035||v<-.035||u+v>1.035)continue;
            const y=Math.round(16*(a[1]-origin[1]+(b[1]-a[1])*u+(c[1]-a[1])*v));
            if(!Number.isInteger(y)||y<=-32768||y>32767)throw Error('Invalid collision height');
            if(visit(x,z,y))return true;
        }
        return false;
    }
    function writeSolidCell(x,z,y){
        const rx=Math.floor(x/16),rz=Math.floor(z/16),k=rz*16384+rx;
        let cell=collision.get(k);
        if(!cell){
            cell={x:rx,z:rz,heights:new Int16Array(256).fill(-32768)};
            collision.set(k,cell);
        }
        const i=(z-rz*16)*16+x-rx*16;
        cell.heights[i]=Math.max(cell.heights[i],y);
    }
    const tagGeo=(id,g,color,options={})=>{
        if(!g?.indices.length)return;
        if(options.cell){
            const bins=new Map(),size=options.cell,p=g.positions;
            for(let k=0;k<g.indices.length;k+=3){
                const a=3*g.indices[k],b=3*g.indices[k+1],c=3*g.indices[k+2];
                const x=Math.floor((p[a]+p[b]+p[c])/(3*size)),z=Math.floor((p[a+2]+p[b+2]+p[c+2])/(3*size));
                const key=x+':'+z;
                const bin=bins.get(key)??{site:{x:(x+.5)*size-origin[0],z:(z+.5)*size-origin[2]},indices:[]};
                bin.indices.push(g.indices[k],g.indices[k+1],g.indices[k+2]);bins.set(key,bin);
            }
            for(const bin of bins.values())tagGeo(id,{...g,indices:bin.indices},color,{...options,cell:0,site:bin.site});
            return;
        }
        const {x,z}=options.site??sites.find(p=>p.id===id);
        const y=Math.round(ground(x+origin[0],z+origin[2])-origin[1]);
        const wx=x+origin[0],wz=z+origin[2],wy=y+origin[1];
        const adapt=options.transform??((p,n)=>[p,n]);
        const flag=options.water?1:0;
        let remap=new Map(),points=[],faces=[],loX=Infinity,loZ=Infinity,hiX=-Infinity,hiZ=-Infinity;
        function commit(){
            if(!faces.length)return;
            const b=Buffer.alloc(points.length*12+faces.length*2);
            for(const [i,[p,n,rgba]] of points.entries()){
                for(let k=0;k<3;k++){
                    const q=Math.round((p[k]-[wx,wy,wz][k])*32);
                    if(!Number.isInteger(q)||q< -32768||q>32767)throw Error('Vertex outside '+id+' '+p.join(','));
                    b.writeInt16LE(q,i*12+k*2);
                }
                const denom=Math.abs(n[0])+Math.abs(n[1])+Math.abs(n[2]);
                let a=denom>1e-6?n[0]/denom:0,c=denom>1e-6?n[2]/denom:0;
                if(n[1]<0)[a,c]=[(1-Math.abs(c))*(a<0?-1:1),(1-Math.abs(a))*(c<0?-1:1)];
                b.writeInt8(Math.round(a*127),i*12+6);b.writeInt8(Math.round(c*127),i*12+7);
                for(let k=0;k<4;k++)b.writeUInt8(rgba[k],i*12+8+k);
            }
            for(const [i,value] of faces.entries())b.writeUInt16LE(value,points.length*12+i*2);
            if(!flag&&!options.noCollision)for(let i=0;i<faces.length;i+=3){
                const a=points[faces[i]],b=points[faces[i+1]],c=points[faces[i+2]];
                if(a[2][3]===material.foliage||a[2][3]===material.grass)continue;
                rasterSolid(a[0],b[0],c[0],writeSolidCell);
            }
            const radius=Math.max(4,Math.hypot(Math.max(wx-loX,hiX-wx),Math.max(wz-loZ,hiZ-wz)));
            chunks.push({x,z,y,radius,b,n:points.length,m:faces.length,flag});
            info[id]??={batches:0,triangles:0};
            info[id].batches++;info[id].triangles+=faces.length/3;
            remap=new Map();points=[];faces=[];loX=loZ=Infinity;hiX=hiZ=-Infinity;
        }
        for(let i=0;i<g.indices.length;i+=3){
            if(faces.length>=99000||points.length>=35000)commit();
            for(let j=0;j<3;j++){
                const k=g.indices[i+j];
                let index=remap.get(k);
                if(index===undefined){
                    index=points.length;remap.set(k,index);
                    const [p,n]=adapt(Array.from(g.positions.slice(k*3,k*3+3)),Array.from(g.normals.slice(k*3,k*3+3)));
                    if(p.some(v=>!Number.isFinite(v))||n.some(v=>!Number.isFinite(v)))throw Error('Invalid model '+id);
                    loX=Math.min(loX,p[0]);hiX=Math.max(hiX,p[0]);loZ=Math.min(loZ,p[2]);hiZ=Math.max(hiZ,p[2]);
                    points.push([p,n,color(g,k)]);
                }
                faces.push(index);
            }
        }
        commit();
    };
    const springs=(id,g,palette=(_,i)=>rock(f(g.rocks,i,1)),poolId=id,wet=true)=>{
        tagGeo(id,g.rocks,palette);
        if(wet)tagGeo(id,g.water,()=>water,{water:true});
        const pool=recordPool(poolId,g.water);
        // The archived outlet contains rootlets and, at 2800, a dark
        // improvised pipe with a blue neck. None of that is a water surface.
        tagGeo(id,g.outlet,(g,i)=>{
            const kind=f(g,i,0);
            if(kind===3)return tint([44,47,46],'paint');
            if(kind===4)return tint([51,94,110],'paint');
            return wood(.33+f(g,i,1)*.20);
        },{noCollision:true});
        return pool;
    };
    const transformPlant=(p,n,t,y)=>{
        const c=Math.cos(t.yaw),s=Math.sin(t.yaw);
        return [[t.x+(p[0]*c-p[2]*s)*t.scale,y+p[1]*t.scale,t.z+(p[0]*s+p[2]*c)*t.scale],
            [n[0]*c-n[2]*s,n[1],n[0]*s+n[2]*c]];
    };
    const merge=(parts)=>{
        const out={positions:[],normals:[],colors:[],indices:[]};
        for(const {mesh,transform} of parts){
            const base=out.positions.length/3;
            for(let i=0;i<mesh.positions.length;i+=3){
                const [p,n]=transform(Array.from(mesh.positions.slice(i,i+3)),Array.from(mesh.normals.slice(i,i+3)));
                out.positions.push(...p);out.normals.push(...n);
                out.colors.push(...mesh.colors.slice(i/3*4,i/3*4+4));
            }
            for(const i of mesh.indices)out.indices.push(i+base);
        }
        return out;
    };
    const sourcePlants=src.penjingPlants(world.trails,true);
    for(const id of ['penjingyuan','penjing-camp']){
        const site=sites.find(p=>p.id===id);
        const distance=p=>Math.hypot(p.x-site.x-origin[0],p.z-site.z-origin[2]);
        const nearby=sourcePlants.filter(p=>distance(p)<(id==='penjingyuan'?88:72))
            .sort((a,b)=>distance(a)-distance(b));
        // A batch ordered by model index selected only dead trunks. Keep the
        // source composition of bare forks, live firs and low meadow growth.
        const plants=[
            ...nearby.filter(p=>p.model===0),
            ...nearby.filter(p=>p.model>=1&&p.model<=6).slice(0,23),
            ...nearby.filter(p=>p.model>=7&&p.model<=10).slice(0,34),
            ...nearby.filter(p=>p.model>=11).slice(0,27),
        ];
        tagGeo(id,merge(plants.map(t=>{
            const y=ground(t.x,t.z),lod=t.model===0?0:distance(t)<32&&t.model<=10?1:2;
            const mesh=src.penjingModel(t.model,lod,true,lod===2&&t.model>=7);
            return {mesh,transform:(p,n)=>transformPlant(p,n,t,y)};
        })),woodPlant,{noCollision:true,cell:40});
    }
    // Keep the individually authored margins of the Xiyuan clearing. Bake a
    // bounded set of rooted trees and low turf once instead of spawning and
    // rebuilding them on the WASM draw thread while the player turns.
    const xiyuanCover=(()=>{
        const points=[src.XIYUAN_HERO,src.XIYUAN_CAMP,src.XIYUAN_PASS];
        const distance=t=>Math.min(...points.map(v=>Math.hypot(t.x-v.x,t.z-v.z)));
        const placements=src.xiyuanPlants().filter(t=>distance(t)<132);
        const sceneClear=t=>trailDistance(t.x,t.z)>2.6&&src.xiyuanPathAt(t.x,t.z).distance>2.65;
        const fixed=t=>!t.id.startsWith('xiyuan-fir-')&&!t.id.startsWith('xiyuan-turf-');
        const noise=(x,z)=>.5+.5*Math.sin(x*.107-z*.173)*Math.sin(z*.297+x*.041);
        const trees=placements.filter(t=>(t.model<6||t.model>=8)&&sceneClear(t))
            .sort((a,b)=>Number(fixed(b))-Number(fixed(a))||distance(a)-distance(b));
        const treeCells=new Set(),selected=[];
        for(const t of trees){
            const size=distance(t)<49?6:distance(t)<88?10:14;
            const cell=[size,Math.floor(t.x/size),Math.floor(t.z/size)].join(':');
            if(treeCells.has(cell)&&!fixed(t))continue;
            treeCells.add(cell);selected.push(t);
        }
        const models=new Map(),load=(t,lod,timberline=false)=>{
            const id=t.model+':'+lod+':'+Number(timberline);
            if(!models.has(id)){
                const mesh=t.model>=8?src.penjingModel(t.model-6,lod,true,true):
                    t.model<6?src.camp2800Model(t.model-4,lod,true,lod===2&&!timberline,timberline?.67:1):
                    src.xiyuanGrassGeometry(t.model,Math.min(2,lod),true);
                if(lod===3){
                    // Each archived blade is a 5-point, 3-triangle strip.
                    // Drop whole blades instead of reducing vertex precision.
                    const small={positions:[],normals:[],colors:[],indices:[]};
                    for(let i=0;i<mesh.indices.length;i+=9){
                        if((i/9+t.model)%3!==0)continue;
                        const root=mesh.indices[i],dst=small.positions.length/3;
                        for(let j=0;j<5;j++) {
                            small.positions.push(...mesh.positions.slice(3*(root+j),3*(root+j+1)));
                            small.normals.push(...mesh.normals.slice(3*(root+j),3*(root+j+1)));
                            small.colors.push(...mesh.colors.slice(4*(root+j),4*(root+j+1)));
                        }
                        for(let j=0;j<9;j++) {
                            const index=mesh.indices[i+j]-root;
                            if(index<0||index>=5)throw Error('Unexpected Xiyuan grass topology');
                            small.indices.push(dst+index);
                        }
                    }
                    models.set(id,small);
                }else{
                    // Near sprays retain separate needles. Mid- and far-LOD
                    // fronds carry a wider six-lobe silhouette rather than
                    // changing opacity with the camera's screen coordinates.
                    if(t.model<6&&lod===2)for(let i=0;i<mesh.colors.length;i+=4)
                        if(mesh.colors[i]===7)mesh.colors[i+3]*=.5;
                    models.set(id,mesh);
                }
            }
            return models.get(id);
        };
        const woodBatch=[],turfBatch=[];
        let bytes=0;
        const bytesOf=g=>4*g.positions.length+2*g.indices.length+64;
        for(const t of selected){
            const d=distance(t),lod=d<17?1:2,mesh=load(t,lod,d>=17&&d<47),cost=bytesOf(mesh);
            if(bytes+cost>4800000)continue;
            bytes+=cost;
            const y=terrain(t.x,t.z)-.22;
            const wide=t.model<6?1.16+noise(t.x+9,t.z)*.43:1;
            const tall=t.model<6?.85+noise(t.x,t.z+11)*.16:1;
            woodBatch.push({mesh,transform:(p,n)=>transformPlant(
                [p[0]*wide,p[1]*tall,p[2]*wide],[n[0]/wide,n[1]/tall,n[2]/wide],t,y)});
        }
        const turf=placements.filter(t=>t.model===6||t.model===7)
            .filter(t=>trailDistance(t.x,t.z)>.88&&src.xiyuanPathAt(t.x,t.z).distance>.75);
        turf.sort((a,b)=>distance(a)-distance(b));
        // Preserve irregular source density across the slope; interlocking
        // turf clusters outside the near view can use the simplest geometry.
        const grassCells=new Set();
        const grassBytes=[0,0],grassBudgets=[900000,700000];
        for(const t of turf){
            const d=distance(t),size=d<22?2:d<54?3.8:d<92?5.4:8;
            const spot=[size,Math.floor(t.x/size),Math.floor(t.z/size)].join(':');
            if(grassCells.has(spot)||noise(t.x,t.z)<.12)continue;
            grassCells.add(spot);
            const side=Math.hypot(t.x-src.XIYUAN_PASS.x,t.z-src.XIYUAN_PASS.z)<
                Math.hypot(t.x-src.XIYUAN_CAMP.x,t.z-src.XIYUAN_CAMP.z)?1:0;
            let mesh=load(t,d<5?1:d<12?2:3),cost=bytesOf(mesh);
            // Reserve at least half the budget for the grass slope, so a
            // handful of detailed tufts cannot crowd out the mid-ground.
            if(d<12&&grassBytes[side]+cost>grassBudgets[side]*.50){
                mesh=load(t,3);cost=bytesOf(mesh);
            }
            if(grassBytes[side]+cost>grassBudgets[side])continue;
            grassBytes[side]+=cost;
            const y=terrain(t.x,t.z),gx=(terrain(t.x+.5,t.z)-terrain(t.x-.5,t.z)),
                gz=(terrain(t.x,t.z+.5)-terrain(t.x,t.z-.5)),trim=1-.55*src.xiyuanPad(t.x,t.z);
            turfBatch.push({mesh,transform:(p,n)=>{
                const [q,nn]=transformPlant(p,n,t,y-.018);
                const spread=1.10+noise(t.x-8,t.z+4)*.20;
                q[0]=t.x+(q[0]-t.x)*spread;q[2]=t.z+(q[2]-t.z)*spread;
                q[1]=y-.018+(q[1]-y+.018)*trim*1.28+gx*(q[0]-t.x)+gz*(q[2]-t.z);
                return [q,nn];
            }});
        }
        tagGeo('xiyuan-camp',merge(woodBatch),(g,i)=>{
            const v=f(g,i,3),role=f(g,i,0);
            if(role===0)return tint([104,88,69],'wood',.76+.30*v);
            if(role===1)return tint([163,151,125],'wood',.77+.25*v);
            // These crossed sheets are not leaves: their source material
            // cuts out fine needle silhouettes using lateral and axial UV.
            if(role===7)return [1,2,3].map(k=>Math.round(255*f(g,i,k))).concat(material.firNeedle);
            return tint([65,88,43],'foliage',.76+.29*v);
        },{noCollision:true,cell:64});
        tagGeo('xiyuan-camp',merge(turfBatch),(g,i)=>{
            const x=g.positions[3*i],z=g.positions[3*i+2],v=noise(x,z);
            return v>.49?tint([116,125,64],'grass',.83+v*.23):tint([123,110,71],'grass',.86+v*.25);
        },{noCollision:true,cell:48});
        const report={trees:woodBatch.length,turf:turfBatch.length,estimateBytes:bytes+grassBytes[0]+grassBytes[1]};
        console.log('Xiyuan source plants:',JSON.stringify(report));
        if(report.trees<24||report.turf<250)throw Error('Xiyuan woodland archive is underrepresented');
        return report;
    })();
    const bq=src.baiqiGeometry(ground,true).stone;
    tagGeo('baiqimiao',bq,(g,i)=>f(g,i,0)>1.5?tint([193,190,167],'stone',1.09):rock(f(g,i,1)));
    for(const [i,site] of src.NAVIGATION_SITES.entries()){
        const g=src.navigationGeometry(site,ground,true);
        const id=i===0?'navigation-old':'navigation-new';
        // Original masks use area-specific material IDs (not RGB).
        tagGeo(id,g.structure,(g,n)=>{
            const tag=f(g,n,0),v=f(g,n,1);
            if(tag===1)return wood(.57);
            if(tag===2)return tint([159,171,171],'metal');
            if(tag===3)return tint([115,116,106],'stone');
            if(tag===4)return tint(v<.5?[155,35,22]:[207,160,33],'paint');
            if(tag===5)return tint([30,58,86],'metal');
            if(tag===6)return tint([105,115,110],'metal');
            if(tag===8)return tint([204,189,155],'wood');
            return rock(v);
        });
    }
    tagGeo('aotou',src.aotouGeometry(ground,true).rocks,(g,i)=>rock(f(g,i,1)));
    tagGeo('yaowangmiao',src.yaowangGeometry(ground,true).rocks,(g,i)=>{
        const tag=f(g,i,0);
        return tag===3?tint([52,45,35],'stone'):tag>3?wood(.05):tint([156,153,132],'stone',.82+f(g,i,1)*.34);
    });
    springs('shuiwozi-spring',src.shuiGeometry(ground,true));
    const campSpring=src.camp2800Geometry(ground,true);
    const spring2800=sites.find(s=>s.id==='spring2800');
    const mouth=(g,i)=>Math.hypot(g.positions[i*3]-origin[0]-spring2800.x,
        g.positions[i*3+2]-origin[2]-spring2800.z);
    const pool2800=springs('camp2800',campSpring,(g,i)=>{
        const tone=f(g,i,1);
        return mouth(g,i)<1.65?tint([115,119,94],'stone',.75+tone*.31):rock(tone);
    },'spring2800');
    buildSpringSedges(spring2800,pool2800);
    springs('nantian-spring',src.nantianGeometry(ground,true));
    springs('xiyuan-spring',src.xiyuanGeometry(ground,true),(g,i)=>{
        const id=f(g,i,0),detail=f(g,i,1);
        // The site generator shares a batch for the spring and the
        // photograph's fallen fir, wood and dented metal basin.
        if(id===6)return tint([156,145,121],'wood',.79+detail*.42);
        if(id===7)return tint([130,140,143],'metal',.73+detail*.43);
        return rock(detail);
    },'xiyuan-spring',false);
    for(const [id,name] of [['wanxianzhen','cairns'],['leigongmiao','ruin']]){
        const g=src.buildWanxianGeometry(name,{heightAt:ground},true);
        tagGeo(id,g.rock[1],(g,i)=>tint([f(g,i,0)*220,f(g,i,1)*220,f(g,i,2)*215],'stone'));
        tagGeo(id,g.wood?.[1],(g,i)=>wood(f(g,i,1)));
    }
    tagGeo('baxiantai',src.baxiantaiGeometry(ground,true).stone,(g,i)=>rock(f(g,i,1)),{cell:72});
    for(const [id,place,shape] of [['dayehai',src.DAYEHAI,src.lakeSurfaceGeometry()],
        ['eryehai',src.ERYEHAI,src.eryehaiLakeGeometry()]]){
        tagGeo(id,shape,()=>water,{water:true,
            transform:(p,n)=>[[p[0]+place.x,place.level+.025,p[2]+place.z],n]});
    }
    tagGeo('eryehai',src.eryehaiStoneGeometry(ground,true),(g,i)=>rock(f(g,i,1)),{cell:72});
    tagGeo('sanguandian',src.sanguandianStoneGeometry(ground,true),(g,i)=>rock(f(g,i,1)),{cell:72});
    tagGeo('dayehai',src.shoreRubbleGeometry(ground,true),(g,i)=>rock(f(g,i,3) * (.55+.45*f(g,i,2))),{cell:56});
    buildLakeBuildings();
    buildRiverSites();
    buildFeijiMemorial();
    const feijiArchive=buildFeijiLandforms();
    const pyramidArchive=buildPyramidLandforms();

    function selectPoints(ids){
        return ids.map(id=>{
            const p=sites.find(p=>p.id===id);
            if(!p)throw Error('Missing ridge anchor '+id);
            return {...p,wx:p.x+origin[0],wz:p.z+origin[2]};
        });
    }
    function insertRibArchive({name,ribs,anchors,views,cell,draw,colour,minimum}){
        const clusters=[...anchors,...views];
        const closest=(x,z)=>clusters.reduce((a,b)=>Math.hypot(x-a.wx,z-a.wz)<Math.hypot(x-b.wx,z-b.wz)?a:b);
        const archive={};
        const report={source:ribs.length,unchanged:0,adjusted:0,rejected:0,
            viewpoints:Object.fromEntries(views.map(p=>[p.id,0]))};
        const limits=new Map();
        function blocksTread(x,z,y){
            const k=x+':'+z;
            let limit=limits.get(k);
            if(limit===undefined){
                const contact=trailContact(origin[0]+(x+.5)*.5,origin[2]+(z+.5)*.5);
                // Include the half-metre collision cell and shoulder in the
                // free corridor; harmless submerged faces needn't be cut.
                limit=contact.d<Math.max(.76,contact.width*.5)+.30?
                    Math.floor(16*(contact.y+.18)):Infinity;
                limits.set(k,limit);
            }
            return y>limit;
        }
        for(const s of ribs){
            const target=closest(s.x,s.z),d=Math.hypot(s.x-target.wx,s.z-target.wz);
            const faces=[];
            draw(s,d,(...tri)=>faces.push(tri));
            const contact=trailContact(s.x,s.z);
            const outward=Number.isFinite(contact.d)&&contact.d>.01?
                [(s.x-origin[0]-contact.x)/contact.d,(s.z-origin[2]-contact.z)/contact.d]:[0,0];
            const position=(v,shift)=>[v.p[0]+outward[0]*shift,v.p[1],v.p[2]+outward[1]*shift];
            const clear=shift=>!faces.some(([a,b,c])=>rasterSolid(position(a,shift),position(b,shift),
                position(c,shift),blocksTread));
            let shift=0;
            // Try the exact source pose first. Move a conflicting solid at
            // most one metre towards its own hillside, then reject it if
            // it still crosses the tread. Never omit only its collision.
            while(shift<=1&&!clear(shift))shift+=.25;
            if(shift>1){report.rejected++;continue;}
            report[shift===0?'unchanged':'adjusted']++;
            for(const p of views)
                if(Math.hypot(s.x-p.wx,s.z-p.wz)<45)report.viewpoints[p.id]++;
            const out=archive[target.id]??={positions:[],normals:[],colors:[],indices:[],keys:new Map()};
            for(const face of faces){
                for(const v of face){
                    const p=position(v,shift);
                    const key=p.join(',')+':'+v.n.map(n=>n.toFixed(4)).join(',');
                    let i=out.keys.get(key);
                    if(i===undefined){
                        i=out.positions.length/3;out.keys.set(key,i);
                        out.positions.push(...p);out.normals.push(...v.n);
                        out.colors.push(...colour(s,v));
                    }
                    out.indices.push(i);
                }
            }
        }
        if(Object.values(report.viewpoints).some(count=>count<minimum))
            throw Error('Archived '+name+' viewpoint is underrepresented: '+JSON.stringify(report));
        console.log(name+' source ribs:',JSON.stringify(report));
        for(const [id,g] of Object.entries(archive))tagGeo(id,g,(g,i)=>Array.from(g.colors.slice(i*4,i*4+4)),{cell});
        return report;
    }
    function buildPyramidLandforms(){
        const anchors=selectPoints(['pyramid','pyramid-pass','tower1','tower2','tower3']);
        // High detail around the original game's review points; retain the
        // same bedding shapes at low detail along the entire linked traverse.
        const review=[[-310.29,-3367.30],[850,-3770],[2410.24,-4015.40],
            [2676.49,-3918.25],[3199.92,-3501.98]];
        return insertRibArchive({name:'Pyramid',ribs:src.PYRAMID_RIBS,anchors,views:[],
            cell:112,minimum:0,draw:(s,d,emit)=>src.pyramidStoneGeometry(s,
                review.some(([x,z])=>Math.hypot(s.x-x,s.z-z)<86)||d<40?1:2,emit),
            colour:(s,v)=>tint([174,176,171],'ridge',
                (.72+.13*(s.variant%1)+.15*Math.max(v.n[1],0))*(v.ao??1)),
        });
    }
    function buildFeijiLandforms(){
        const anchors=selectPoints(['feijiliang','liang1','liang2','liang3']);
        const views=selectPoints(['liang1-ledge','liang2-crest']);
        const report=insertRibArchive({name:'Feiji',ribs:src.FEIJI_RIBS,anchors,views,cell:96,minimum:6,
            draw:(s,d,emit)=>src.ridgeStoneGeometry(s,d<125?0:1,emit,d<125?13:d<250?8:5,{meshNormals:true}),
            colour:(s,v)=>tint([167,170,166],'ridge',.77+.19*Math.max(0,v.n[1])+(s.variant%1)*.13),
        });
        const copyColor=(g,i)=>Array.from(g.colors.slice(i*4,i*4+4));

        // Photo-scale foreground relief. Shape distributions are distinct:
        // embedded slabs, angular ledge, tilting blade and downslope scree.
        // Heights still come from the source, not from a flat stage.
        const patch=(builder,dx,dz,w,h,d,angle,base,weathered=null)=>{
            const x=builder.origin.x+dx,z=builder.origin.z+dz;
            if(trailDistance(x,z)<Math.hypot(w,d)*.62+1.25)return;
            const gradeX=(ground(x+1,z)-ground(x-1,z))*.5;
            const gradeZ=(ground(x,z+1)-ground(x,z-1))*.5;
            if(weathered&&w>1.65){
                // Build the ledge from its own seeded fracture planes. A
                // slanted radial surface keeps breaks and facets without
                // leaving a rectangular wall of repeated cuboids.
                const raw=src.fracturedStone(builder.rand);
                const points=raw.flatMap(f=>f.points);
                const lo=[0,1,2].map(i=>Math.min(...points.map(p=>p[i])));
                const hi=[0,1,2].map(i=>Math.max(...points.map(p=>p[i])));
                const cs=Math.cos(angle),sn=Math.sin(angle);
                const lean=(builder.rand()-.5)*.62;
                const variant=builder.rand();
                const faces=raw.map(face=>({...face,points:face.points.map(p=>{
                    const a=(p[0]-lo[0])/(hi[0]-lo[0])-.50;
                    const b=(p[1]-lo[1])/(hi[1]-lo[1])-.48;
                    const c=(p[2]-lo[2])/(hi[2]-lo[2])-.50;
                    const u=a*w*cs-c*d*sn,v=a*w*sn+c*d*cs;
                    return [u+b*h*lean,b*h+(u*gradeX+v*gradeZ)*.78,v];
                })}));
                const color=tint([166,165,150],'stone',.72+.26*variant);
                const y=ground(x,z)+h*.13;
                src.ridgeStoneGeometry({x,y,z,faces,variant,relief:.42},0,(...tri)=>{
                    for(const v of tri){
                        weathered.indices.push(weathered.positions.length/3);
                        weathered.positions.push(...v.p);weathered.normals.push(...v.n);
                        weathered.colors.push(...color);
                    }
                },w>4?9:6,{meshNormals:true,sharpness:10});
                return;
            }
            const first=builder.positions.length;
            builder.stone(dx,ground(x,z)-base+h*.12,dz,w,h,d,
                tint([168,167,151],'stone',.72+.37*builder.rand()),angle);
            for(let i=first;i<builder.positions.length;i+=3){
                const tilt=(builder.positions[i]-x)*gradeX+(builder.positions[i+2]-z)*gradeZ;
                builder.positions[i+1]+=tilt*.72;
                const [nx,ny,nz]=builder.normals.slice(i,i+3);
                const n=[nx-ny*gradeX*.72,ny,nz-ny*gradeZ*.72],length=Math.hypot(...n);
                if(length>1e-8)for(let axis=0;axis<3;axis++)builder.normals[i+axis]=n[axis]/length;
            }
        };
        for(const a of anchors){
            const {wx:x,wz:z,id}=a,base=ground(x,z);
            const b=new src.SiteMeshBuilder({x,z,base});
            const shaped={positions:[],normals:[],colors:[],indices:[]};
            if(id==='feijiliang'){
                for(let i=0;i<120;i++){
                    const dx=-43+75*b.rand(),dz=-46+89*b.rand();
                    if(Math.hypot(dx,dz)<6)continue;
                    const w=.6+3.8*b.rand()**2;
                    patch(b,dx,dz,w,w*(.26+b.rand()*.28),w*(.68+b.rand()*.33),1.0+b.rand()*.88,base);
                }
            }else if(id==='liang1'){
                for(let i=0;i<48;i++){
                    const dx=-25+73*b.rand(),dz=8+15*b.rand()+Math.sin(dx*.11)*3;
                    const w=.8+7.5*b.rand()**2;
                    patch(b,dx,dz,w,w*(.35+b.rand()*.38),w*(.45+b.rand()*.29),.21+b.rand()*.3,base,shaped);
                }
                const p=[[-23,13,.97,.22],[-15,9,.67,-.88],[-34,16,.70,.38],[-27,20,.64,.46]];
                const parts=p.map(([dx,dz,scale,yaw],i)=>{
                    const x1=x+dx,z1=z+dz;
                    if(trailDistance(x1,z1)<5)return null;
                    return {mesh:src.penjingModel(i%2?3:2,i<2?0:1,true),
                        transform:(p,n)=>transformPlant(p,n,{x:x1,z:z1,yaw,scale},ground(x1,z1)-.035)};
                }).filter(Boolean);
                tagGeo(id,merge(parts),woodPlant,{noCollision:true});
            }else if(id==='liang2'){
                for(let i=0;i<78;i++){
                    const dx=-46+89*b.rand(),slant=Math.sin(dx*.10)*2.5;
                    const dz=slant+5+b.rand()*18;
                    const w=.65+4.6*b.rand()**1.6;
                    patch(b,dx,dz,w,w*(.31+b.rand()*.39),w*(.48+b.rand()*.38),-.7+b.rand()*.55,base,shaped);
                }
            }else{
                // Liang 3 is an open hillside with streaks of angular scree
                // separated by turf. Do not copy the Liang 1 cliff here.
                for(let i=0;i<124;i++){
                    const dx=3+82*b.rand(),band=i%3,along=b.rand();
                    const dz=-63+band*29+.45*dx+along*9+3.8*Math.sin(dx*.11+band);
                    const w=.38+3.7*b.rand()**2.15;
                    patch(b,dx,dz,w,w*(.18+b.rand()*.29),w*(.6+b.rand()*.5),1.1+b.rand()*.44,base);
                }
            }
            tagGeo(id,b.finish(),copyColor,{cell:84});
            tagGeo(id,shaped,copyColor,{cell:84});
        }
        return report;
    }

    function buildSpringSedges(p,pool){
        const cut=poolCut(pool),base=pool.level+origin[1];
        const art=new src.SiteMeshBuilder({x:p.x+origin[0],z:p.z+origin[2],base});
        const sample=(x,z)=>Math.round(16*cutTerrain(cut,x,z,ground(x+origin[0],z+origin[2])-origin[1]))/16;
        // This site is independent of the main tread. Match the triangles of
        // the quantized upper terrain for the end of each tussock's roots.
        const soil=(x,z)=>{
            const i=Math.floor(x*.5)*2,j=Math.floor(z*.5)*2;
            const u=(x-i)*.5,v=(z-j)*.5,b=sample(i+2,j),c=sample(i,j+2);
            if(u+v<=1) {
                const a=sample(i,j);return a+(b-a)*u+(c-a)*v;
            }
            const d=sample(i+2,j+2);return d+(c-d)*(1-u)+(b-d)*(1-v);
        };
        // The reference shows hanging straw and living sedges matted over
        // earth and rock. Keep the narrow outlet and foreground water open.
        const tufts=[[-.96,.05],[-.82,.46],[-.58,.98],[-.29,1.29],[.33,1.26],
            [.69,1.1],[.91,.69],[1.01,.29],[-1.21,-.56],[1.16,-.68],
            [-1.53,.55],[1.51,.90],[-.76,1.55],[.65,1.79],[-1.64,1.25]];
        for(const [j,[u,v]] of tufts.entries()){
            for(let i=0;i<48;i++){
                const a=art.rand()*6.283,r=.22*Math.sqrt(art.rand()),x=u+Math.cos(a)*r,z=v+Math.sin(a)*r;
                const y=soil(p.x+x,p.z+z)-pool.level-.03;
                const scale=.22+.39*art.rand(),lean=.16+.31*art.rand(),dir=a+j*.12;
                const dx=Math.cos(dir)*lean,dz=Math.sin(dir)*lean;
                const width=.019+.018*art.rand(),straw=art.rand()<.48;
                const blade=tint(straw?[145,129,80]:[83,104,52],'grass',.72+art.rand()*.43);
                const across=[-.76*Math.sin(dir)*width,0,.76*Math.cos(dir)*width];
                const edge=(t,side)=>[x+dx*t*t+across[0]*side*(1-t),
                    y+scale*(1.65*t-.93*t*t),z+dz*t*t+across[2]*side*(1-t)];
                art.quad(edge(0,-1),edge(0,1),edge(.55,1),edge(.55,-1),blade);
                art.triangle(edge(.55,-1),edge(.55,1),edge(1,0),blade);
            }
        }
        tagGeo('spring2800',art.finish(),(g,i)=>Array.from(g.colors.slice(i*4,i*4+4)),{noCollision:true});
    }

    function buildLakeBuildings() {
        const parts=[];
        for(const h of src.DAYEHAI_HUTS){
            const b=new src.SiteMeshBuilder({x:0,z:0,base:0});
            const walls=tint([207,209,195],'paint'),roof=tint([47,111,159],'metal'),
                metal=tint([108,126,126],'metal'),window=tint([43,61,64],'metal'),stone=rock(.56);
            b.box(0,-.20,0,h.width+.46,.51,h.depth+.6,stone);
            b.box(0,h.height/2,0,h.width,h.height,h.depth,walls);
            const rise=.94,half=h.depth*.5;
            const roofY=h.height+rise;
            for(const side of [-1,1]){
                const bottom=side*(half+.30),eave=h.height-.06;
                const w=h.width*.5+.31;
                b.quad([-w,roofY,0],[-w,eave,bottom],[w,eave,bottom],[w,roofY,0],roof);
                for(let x=-w+.12;x<w-.10;x+=.54)
                    b.tube([[x,roofY+.014,0],[x,eave+.028,bottom]],.013,tint([67,126,164],'metal'),4);
                for(let x=-h.width*.5+1.35;x<h.width*.5-.7;x+=2.65){
                    b.box(x,1.52,side*(half+.021),1.17,1.15,.045,metal);
                    b.box(x,1.52,side*(half+.052),1.04,1.02,.025,window);
                    b.box(x,1.52,side*(half+.069),.04,1.04,.018,metal);
                }
                b.triangle([side*h.width*.5,h.height,-half],[side*h.width*.5,h.height,half],
                    [side*h.width*.5,roofY,0],walls);
            }
            b.box(h.width*.5-1.1,1.02,-half-.06,1.22,2.04,.089,metal);
            b.box(0,roofY+.039,0,h.width+.63,.049,.15,roof);
            const c=Math.cos(h.yaw),s=Math.sin(h.yaw);
            parts.push({mesh:b.finish(),transform:(p,n)=>[
                [h.x+p[0]*c+p[2]*s,h.floor+p[1],h.z+p[2]*c-p[0]*s],
                [n[0]*c+n[2]*s,n[1],n[2]*c-n[0]*s]
            ]});
        }
        const x=14790.1,z=1158.9,y=ground(x,z);
        const shelter=new src.SiteMeshBuilder({x,z,base:y});
        for(const side of [-1,1]){
            for(let i=0;i<7;i++)for(let j=0;j<7;j++){
                const height=.33+(j%2)*.018,dx=-2.83+.94*j+(i%2)*.10;
                if(side===-1&&i<6&&Math.abs(dx)<.83)continue;
                shelter.stone(dx,.02+i*.34,side*3.88,.97,height,.42,rock(shelter.rand()),0,true);
                shelter.stone(side*3.05,.02+i*.34,-3.44+j*1.13,.43,height,1.13,rock(shelter.rand()),0,true);
            }
            for(let row=0;row<12;row++)for(let i=0;i<8;i++){
                const u=-3.23+i*.88,zz=side*row*.36;
                shelter.box(u,3.50-row*.117,zz,.91,.12,.50,tint([81,85,82],'stone',.78+shelter.rand()*.35));
            }
        }
        shelter.box(0,.93,-3.86,1.15,1.87,.06,wood(.14));
        parts.push({mesh:shelter.finish(),transform:(p,n)=>[p,n]});
        const shades=[[172,67,41],[188,145,52],[88,119,126],[78,114,107],[172,128,47]];
        for(const t of src.DAYEHAI_CAMP_SITES){
            const y=ground(t.x,t.z);
            const dx=(ground(t.x+1,t.z)-ground(t.x-1,t.z))*.5,dz=(ground(t.x,t.z+1)-ground(t.x,t.z-1))*.5;
            if(Math.hypot(dx,dz)>.25)continue;
            const b=new src.SiteMeshBuilder({x:t.x,z:t.z,base:y});
            const c=Math.cos(t.heading),s=Math.sin(t.heading);
            function tent(a,u){
                const q=Math.cos(a)*1.15*Math.sin(u),v=Math.cos(u)*1.5;
                return [(q*c-v*s)*t.scale,(Math.sin(a)*Math.sin(u)*1.36+.04)*t.scale,(q*s+v*c)*t.scale];
            }
            for(let j=0;j<18;j++)for(let i=0;i<24;i++){
                const a=i/24*Math.PI,beta=j/18*Math.PI,da=Math.PI/24,du=Math.PI/18;
                const color=tint(shades[t.color%shades.length],'paint',
                    j<4&&i>8&&i<15?.40:1-.11*Math.cos(a)**2);
                b.quad(tent(a,beta),tent(a+da,beta),tent(a+da,beta+du),tent(a,beta+du),color);
            }
            parts.push({mesh:b.finish(),transform:(p,n)=>[p,n]});
        }
        tagGeo('dayehai',merge(parts),(g,i)=>Array.from(g.colors.slice(i*4,i*4+4)));
    }
    function buildFeijiMemorial() {
        // Historic photos show a narrow metal tablet rising out of a rough
        // cairn; there is no plinth, wooden signboard, or modern monument wall.
        const site=sites.find(p=>p.id==='feijiliang');
        const x=site.x+origin[0],z=site.z+origin[2],base=ground(x,z);
        const b=new src.SiteMeshBuilder({x,z,base});
        for(let tier=0;tier<5;tier++){
            const count=13-tier*2;
            for(let i=0;i<count;i++){
                const phase=i/count*Math.PI*2+tier*.98+b.rand()*.49;
                const radius=(1.17-tier*.205)*(.68+b.rand()*.45);
                const u=Math.cos(phase)*radius,v=Math.sin(phase)*radius;
                const y=ground(x+u,z+v)-base+tier*.155+.08*b.rand();
                const width=.33+.39*b.rand();
                b.stone(u,y,v,width,.16+.16*b.rand(),width*(.68+.31*b.rand()),
                    rock(.25+.65*b.rand()),phase+b.rand(),false);
            }
        }
        b.box(0,.93,-.13,.26,1.08,.045,tint([137,139,129],'metal',.91));
        // The portable rock pack uses centimetre-scale positions. Do not
        // substitute fake glyphs for the fine inscription at that precision.
        tagGeo('feijiliang',b.finish(),(g,i)=>Array.from(g.colors.slice(i*4,i*4+4)));
    }
    function buildRiverSites() {
        const river=sites.find(p=>p.id==='dashihe'),grave=sites.find(p=>p.id==='laobian');
        for(const [id,p] of [['dashihe',river],['laobian',grave]]){
            const x=p.x+origin[0],z=p.z+origin[2],h=ground(x,z);
            const builder=new src.SiteMeshBuilder({x,z,base:h});
            if(id==='laobian'){
                // 云天's credited photograph: a rough timber crosspiece,
                // weathered ribbons and scattered stones. No readable text.
                const bark=wood(.91);
                builder.tube([[0,-.13,0],[.03,.83,.01],[.10,1.74,-.05],[.17,2.65,.02],[.20,3.04,-.03]],.095,bark,11);
                builder.tube([[-.49,2.85,-.03],[.18,2.88,.02],[.64,2.83,.09]],.052,bark,11);
                builder.tube([[-.02,1.46,0],[-.34,1.70,-.08],[-.51,1.84,-.12]],.031,bark,8);
                const ribbons=[[[153,61,56],1.66,.13,.04],[[171,161,105],1.48,-.06,-.03],
                    [[64,94,110],1.93,.18,.02],[[187,181,168],1.76,.02,-.04],[[120,66,74],2.08,.24,.06]];
                for(const [i,[rgb,y,dx,dz]] of ribbons.entries()){
                    const strip=(t,s)=>{
                        const wind=.08*Math.sin(t*7+i*1.3)*t;
                        return [dx+t*(.32+i*.08),y-t*(.22+i*.015)+wind+s*.034*(1-t*.35),dz+t*(.18+wind)];
                    };
                    for(let j=0;j<8;j++){
                        const a=j/8,b=(j+1)/8;
                        builder.quad(strip(a,-1),strip(a,1),strip(b,1),strip(b,-1),tint(rgb,'paint'));
                    }
                }
                for(let i=0;i<17;i++){
                    const a=i*2.399,r=.4+builder.rand()*1.2,u=Math.cos(a)*r,v=Math.sin(a)*r;
                    const size=.16+builder.rand()*.24;
                    builder.stone(u,ground(x+u,z+v)-h+size*.08,v,size,size*.6,size*.9,rock(builder.rand()),a,true);
                }
                builder.stone(-1.46,ground(x-1.46,z+.48)-h+.28,.48,1.03,.57,.83,rock(.63),.21);
            }else{
                // The field report describes clear water flowing from
                // beneath a large rock; the previous random ring read as a
                // pile of boulders and buried the shallow outlet.
                builder.stone(-.35,.54,-.62,2.9,1.48,1.55,rock(.68),.31);
                for(let i=0;i<26;i++){
                    const side=i%2?-1:1;
                    const u=side*(.76+builder.rand()*2.1),v=-1.03+builder.rand()*2.7;
                    const r=.11+builder.rand()*.57;
                    const y=Math.min(ground(x+u,z+v)-h,.12+Math.abs(u)*.12);
                    builder.stone(u,y+r*.11,v,r,r*.55,r*.72,rock(builder.rand()),builder.rand()*6.28);
                }
                const basin=new src.SiteMeshBuilder({x,z,base:h});
                const bank=(a)=>[Math.cos(a)*(.45+.06*Math.sin(a*3)),.04,
                    .23+Math.sin(a)*(.77+.09*Math.cos(a*3))];
                for(let j=0;j<24;j++){
                    const a=j/24*Math.PI*2,b=(j+1)/24*Math.PI*2;
                    basin.triangle([0,.04,.23],bank(a),bank(b),water);
                }
                const surface=basin.finish();
                tagGeo(id,surface,()=>water,{water:true});
                recordPool(id,surface);
            }
            tagGeo(id,builder.finish(),(g,i)=>Array.from(g.colors.slice(i*4,i*4+4)));
        }
    }
    if(!chunks.length||chunks.length>512)throw Error('Too many site batches');
    const head=Buffer.alloc(16+chunks.length*32);
    head.write('LSM1');head.writeUInt32LE(chunks.length,4);
    let offset=head.length;
    for(const [i,c] of chunks.entries()){
        const p=16+i*32;
        for(const [j,value] of [c.n,c.m,offset,c.flag].entries())head.writeUInt32LE(value,p+j*4);
        for(const [j,value] of [c.x,c.y,c.z,c.radius].entries())head.writeFloatLE(value,p+16+j*4);
        offset+=c.b.length;
    }
    const data=Buffer.concat([head,...chunks.map(c=>c.b)],offset);
    const solids=[...collision.values()].sort((a,b)=>a.z-b.z||a.x-b.x);
    const collider=Buffer.alloc(16+solids.length*516);
    collider.write('LWC1');collider.writeUInt32LE(solids.length,4);
    for(const [i,patch] of solids.entries()){
        const at=16+i*516;
        collider.writeInt16LE(patch.x,at);collider.writeInt16LE(patch.z,at+2);
        for(let j=0;j<256;j++)collider.writeInt16LE(patch.heights[j],at+4+j*2);
    }
    console.log(`Landmark geometry: ${Object.keys(info).length} sites, ${chunks.length} batches, ${(data.length/1048576).toFixed(2)} MiB.`);
    return {data,info,collider,pools,feijiArchive,pyramidArchive,xiyuanCover};
}

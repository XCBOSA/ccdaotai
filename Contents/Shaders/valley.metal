#include <metal_stdlib>
using namespace metal;

struct CameraData {
    float4x4 matrix;
    float4 eyeTime;
    float4 rightScale;
    float4 upScale;
    float4 forwardDir;
    float4 actor;
    float4 pose;
};
struct ShadowData {
    float4x4 matrix;
    float4 texel;
};
struct Input {
    float3 at [[attribute(0)]];
    float4 color [[attribute(1)]];
    float2 oct [[attribute(2)]];
};
struct Varying {
    float4 pos [[position]];
    float3 world;
    float3 normal;
    float3 color;
    float2 mat;
};
float hash21(float2 v) {
    float3 p = fract(v.xyx * float3(0.1031,0.11369,0.13787));
    p = p + dot(p,p.yzx+19.19);
    return fract((p.x+p.y)*p.z);
}
float noise2(float2 p) {
    float2 i=floor(p);
    float2 f=fract(p);
    f=f*f*(3.0-2.0*f);
    return mix(mix(hash21(i),hash21(i+float2(1,0)),f.x),
               mix(hash21(i+float2(0,1)),hash21(i+float2(1,1)),f.x),f.y);
}
float hills(float2 p) {
    return noise2(p)*0.58+noise2(p*2.12+17.1)*0.27+noise2(p*4.08-7.5)*0.15;
}
// Stratocumulus in the valley inversion. Accumulate a world-space volume,
// truncated by the first terrain hit, so spurs cut through the wisps rather
// than appearing in front of a sheet pasted onto the horizon.
float4 cloudSea(float3 eye,float3 dir,float range,float time) {
    if(eye.y<1420.0 || dir.y>=-.002 || range<140.0){return float4(0.0);}
    const float entry=max(0.0,(1540.0-eye.y)/dir.y);
    const float stop=min(min(range,10600.0),(1110.0-eye.y)/dir.y);
    if(stop<=entry+3.0){return float4(0.0);}
    const float cycle=time*.034906585;
    const float2 wind=float2(sin(cycle)*47.0,cos(cycle)*31.0);
    const float stride=(stop-entry)/6.0;
    float3 lightSum=float3(0.0);
    float transmission=1.0;
    for(int i=0;i<6;i++) {
        const float t=entry+(float(i)+.51)*stride;
        const float3 at=eye+dir*t;
        const float2 e=at.xz+wind;
        const float2 p=float2(dot(e,float2(.84,.54)),dot(e,float2(-.54,.84)));
        const float region=noise2(p*.00062+float2(11.4,4.4));
        const float2 q=p*.00228+float2(at.y*.0057,-at.y*.0051);
        const float billow=noise2(q+float2(7.2,3.4));
        const float curl=noise2(q*2.48+float2(at.y*.0023,18.0));
        const float cloudTop=1270.0+region*175.0+billow*82.0+curl*36.0;
        const float envelope=smoothstep(1110.0,1240.0,at.y)*(1.0-smoothstep(cloudTop-67.0,cloudTop+32.0,at.y));
        const float cover=smoothstep(.29,.64,region*.60+billow*.30+curl*.10);
        const float farFade=1.0-smoothstep(4200.0,10600.0,t);
        const float opacity=1.0-exp(-min(stride,880.0)*envelope*cover*farFade*.0095);
        const float towardSun=noise2(q+float2(6.91,3.14));
        const float crest=smoothstep(cloudTop-182.0,cloudTop+22.0,at.y);
        const float radiance=saturate(.34+.51*crest+1.14*(billow-towardSun)+.12*curl);
        const float3 body=mix(float3(.51,.63,.745),float3(.994,.98,.938),radiance);
        const float3 aerial=mix(body,float3(.68,.78,.827),smoothstep(1850.0,10600.0,t)*.88);
        lightSum+=transmission*opacity*aerial;
        transmission*=1.0-opacity;
    }
    const float opacity=1.0-transmission;
    return float4(lightSum/max(.001,opacity),opacity*smoothstep(1420.0,1535.0,eye.y));
}
float3 skyColor(float3 d) {
    float3 sun=normalize(float3(-0.51,0.56,-0.64));
    float y=max(d.y,0.0);
    float3 horizon=float3(0.68,0.791,0.832);
    float3 zenith=float3(0.212,0.449,0.680);
    float3 sky=mix(horizon,zenith,sqrt(saturate(y)));
    float mu=max(dot(sun,d),0.0);
    sky+=float3(0.41,0.235,0.108)*pow(mu,12.0)*0.48;
    sky+=float3(0.76,0.59,0.36)*smoothstep(0.99940,0.99991,mu);
    float2 layer=d.xz/(0.26+y)*2.16;
    float density=hills(layer+float2(-5.0,5.0));
    float detail=noise2(layer*5.77+15.0);
    float cloud=smoothstep(0.51,0.71,density+0.12*(detail-0.5))*smoothstep(0.04,0.35,y);
    float silver=smoothstep(0.48,0.73,density+0.13*detail);
    float3 pale=mix(float3(0.66,0.72,0.78),float3(0.95,0.94,0.88),silver);
    return mix(sky,pale,cloud*0.83);
}
float3 normalFromOct(float2 o) {
    float y=1.0-abs(o.x)-abs(o.y);
    float fold=max(-y,0.0);
    float2 edges=step(float2(0.0),o)*2.0-1.0;
    float2 flat=o-edges*fold;
    return normalize(float3(flat.x,y,flat.y));
}
float2 tileUV(float2 uv,float2 tile) {
    return tile*0.5+float2(0.0015)+fract(uv)*0.497;
}
float2 scanUV(float2 at,float tile) {
    return float2(tile*0.5+0.002+fract(at.x)*0.496,0.004+fract(at.y)*0.992);
}
vertex Varying relayVertex(Input v [[stage_in]],constant CameraData &c [[buffer(0)]]) {
    Varying o;
    float role=round(v.color.a*255.0);
    o.world=v.at;
    o.normal=normalFromOct(v.oct);
    o.color=v.color.rgb;
    o.mat=float2(role,(role==4.0||role==19.0)?v.color.r*2.0-1.0:v.color.r);
    if(role>4.5 && role<5.5) {
        o.pos=float4(v.at.xy,0.9999997,1.0);
        o.world=c.forwardDir.xyz+c.rightScale.xyz*v.at.x*c.rightScale.w
            +c.upScale.xyz*v.at.y*c.upScale.w;
    } else {
        if((role>3.5 && role<4.5)||role==19.0) {
            float a=v.at.x*2.6+v.at.z*1.14+c.eyeTime.w*2.9;
            float b=v.at.z*3.7-v.at.x*0.8+c.eyeTime.w*1.9;
            o.world.y+=sin(a)*0.012+sin(b)*0.009;
        }
        o.pos=c.matrix*float4(o.world,1.0);
    }
    return o;
}
struct HikerVarying {
    float4 pos [[position]];
    float2 uv;
    float3 normal;
};
float2 hikerTexel(float index) {
    float row=floor(index/1024.0);
    return float2((index-row*1024.0+0.5)/1024.0,(row+0.5)/2048.0);
}
float3 hikerPosition(float4 a,float4 b) {
    float3 low=floor(float3(a.x,a.z,b.x)*255.0+0.5);
    float3 high=floor(float3(a.y,a.w,b.y)*255.0+0.5);
    return (low+256.0*high-65536.0*step(float3(128.0),high))/4096.0;
}
vertex HikerVarying hikerVertex(Input v [[stage_in]],constant CameraData &c [[buffer(0)]],
    texture2d<float> frames [[texture(0)]],sampler poseSampler [[sampler(0)]]) {
    HikerVarying o;
    float frameA=2.0*(c.actor.w*c.forwardDir.w+v.at.x);
    float frameB=2.0*(c.actor.w*c.pose.w+v.at.x);
    float4 a0=frames.sample(poseSampler,hikerTexel(frameA),level(0));
    float4 a1=frames.sample(poseSampler,hikerTexel(frameA+1.0),level(0));
    float4 b0=frames.sample(poseSampler,hikerTexel(frameB),level(0));
    float4 b1=frames.sample(poseSampler,hikerTexel(frameB+1.0),level(0));
    float3 p=mix(hikerPosition(a0,a1),hikerPosition(b0,b1),c.pose.z);
    float3 raw=mix(normalFromOct(a1.zw*2.0-1.0),normalFromOct(b1.zw*2.0-1.0),c.pose.z);
    float co=c.pose.x;
    float si=c.pose.y;
    float3 world=c.actor.xyz+float3(p.x*co-p.z*si,p.y,p.x*si+p.z*co);
    o.normal=float3(raw.x*co-raw.z*si,raw.y,raw.x*si+raw.z*co);
    o.uv=v.oct;
    o.pos=c.matrix*float4(world,1.0);
    return o;
}
fragment float4 hikerFragment(HikerVarying o [[stage_in]],texture2d<float> albedo [[texture(0)]],
    sampler paintSampler [[sampler(0)]]) {
    float4 paint=albedo.sample(paintSampler,o.uv);
    if(paint.a<0.5){discard_fragment();}
    float3 n=normalize(o.normal);
    float3 sun=normalize(float3(-0.51,0.56,-0.64));
    float lit=0.60+0.20*saturate(n.y)+0.36*saturate(dot(n,sun));
    return float4(paint.rgb*float3(0.98,0.99,1.0)*lit,1.0);
}
fragment float4 relayFragment(Varying o [[stage_in]],constant CameraData &c [[buffer(0)]],
    constant ShadowData &lightInfo [[buffer(1)]],
    texture2d<float> surfaces [[texture(0)]],sampler surfaceSampler [[sampler(0)]],
    texture2d<float> occluders [[texture(1)]],sampler shadeSampler [[sampler(1)]],
    texture2d<float> rockSurface [[texture(2)]],sampler rockSampler [[sampler(2)]],
    texture2d<float> reflectedScene [[texture(3)]],sampler reflectedSampler [[sampler(3)]]) {
    float role=o.mat.x;
    if(role>4.5 && role<5.5) {
        const float3 ray=normalize(o.world);
        const float4 sea=cloudSea(c.eyeTime.xyz,ray,24000.0,c.eyeTime.w);
        return float4(saturate(mix(skyColor(ray),sea.rgb,sea.a)),1.0);
    }
    float3 view=c.eyeTime.xyz-o.world;
    float dist=length(view);
    float3 v=normalize(view);
    float3 n=normalize(o.normal);
    float3 sun=normalize(float3(-0.51,0.56,-0.64));
    float2 p=o.world.xz;
    float3 color=o.color;
    float nl=max(dot(n,sun),0.0);
    float ambient=0.64+0.29*saturate(n.y);
    float alpha=1.0;
    const bool isFirNeedle=role==16.0;
    if(isFirNeedle) {
        // The baked frond's two sheets carry UV instead of RGB. Keep the
        // woody axis and the angled needles, never the rectangular card.
        const float across=abs(color.r*2.0-1.0);
        const float axial=color.g;
        const bool fine=color.b>=.5;
        const float width=sqrt(max(4.0*axial*(1.0-axial),0.0))*(1.0-.35*axial);
        const float tooth=abs(fract(axial*(fine?18.0:6.0)-across*(fine?2.9:1.42))-.5);
        const float rib=fine?.042:.087;
        const float barb=(fine?.19:.31)+(1.0-across)*.11;
        if(across>width || (across>rib && tooth>barb)){discard_fragment();}
        color=mix(float3(.067,.116,.062),float3(.189,.246,.121),across*.55+axial*.29)
            *mix(.80,1.15,fine?color.b:color.b*2.0);
    }
    float3 stoneScan=float3(.46,.46,.43);
    float3 lichenScan=stoneScan;
    const bool isRidgeStone=role==15.0;
    if(dist<265.0 && ((role>8.5 && role<10.5)||isRidgeStone)) {
        // The CCD Metal profile allows resource parameters only on entry points.
        float3 w=max(abs(n)-0.16,float3(0.0001));
        w=w*w;w/=w.x+w.y+w.z;
        stoneScan=rockSurface.sample(rockSampler,scanUV(o.world.zy*0.79,0.0)).rgb*w.x
            +rockSurface.sample(rockSampler,scanUV(p*0.79,0.0)).rgb*w.y
            +rockSurface.sample(rockSampler,scanUV(o.world.xy*0.79,0.0)).rgb*w.z;
        lichenScan=rockSurface.sample(rockSampler,scanUV(p*0.27+1.17,1.0)).rgb;
    }
    if(role<0.5) {
        float region=hills(p*0.036+33.0);
        float patch=noise2(p*0.98+17.0);
        float slope=smoothstep(0.32,0.67,1.0-max(n.y,0.0));
        float trail=smoothstep(0.43,0.91,o.mat.y+0.14*(patch-0.5));
        float cover=smoothstep(0.13,0.73,region)*0.75+patch*0.25;
        float3 fern=mix(float3(0.24,0.34,0.133),float3(0.412,0.475,0.235),cover);
        float3 soil=mix(float3(0.369,0.283,0.202),float3(0.61,0.52,0.36),patch);
        float3 scree=mix(float3(0.43,0.47,0.445),float3(0.63,0.63,0.574),region);
        color=mix(mix(fern,soil,trail),scree,slope*(1.0-trail*0.63));
        if(dist<112.0) {
            float2 warp=(float2(patch,region)-0.5)*0.53;
            float3 litter=surfaces.sample(surfaceSampler,tileUV(p*0.476+warp,float2(0,0))).rgb;
            float3 tread=surfaces.sample(surfaceSampler,tileUV(p*0.72+warp*0.47,float2(1,0))).rgb;
            float3 turf=surfaces.sample(surfaceSampler,tileUV(p*0.39+warp,float2(1,1))).rgb;
            litter=litter*float3(0.87,0.94,0.89);
            tread=tread*float3(0.90,0.85,0.76);
            turf=mix(turf,turf*fern*2.5,0.24);
            float woods=saturate(o.color.b);
            float3 under=mix(turf,litter,woods);
            float3 realGround=mix(under,mix(tread,litter,0.20),max(trail,slope*0.7));
            color=mix(color,realGround,1.0-smoothstep(33.0,112.0,dist));
            ambient*=mix(1.03,0.86,woods);
            if(abs(o.color.g-0.48235)<0.01) {
                ambient*=mix(1.0,0.67+0.36*smoothstep(0.3,0.73,hills(p*0.37)),woods);
            }
        }
    } else if(role<1.5) {
        float2 stoneUV=o.world.xy*2.4;
        if(abs(n.z)<abs(n.x)) {stoneUV=o.world.zy*2.4;}
        if(abs(n.y)>0.65) {stoneUV=p*2.4;}
        float3 grain=surfaces.sample(surfaceSampler,tileUV(stoneUV,float2(1,0))).rgb;
        float cover=noise2(p*2.6+29.3)*smoothstep(0.25,0.73,n.y);
        color=mix(grain*float3(0.89,0.91,0.87),float3(0.235,0.28,0.178),cover*0.43);
    } else if(role<2.5) {
        float3 grainA=surfaces.sample(surfaceSampler,tileUV(o.world.xy*float2(1.62,0.76),float2(0,1))).rgb;
        float3 grainB=surfaces.sample(surfaceSampler,tileUV(o.world.zy*float2(1.62,0.76),float2(0,1))).rgb;
        float3 bark=mix(grainA,grainB,smoothstep(0.19,0.78,abs(n.x)));
        float grey=dot(bark,float3(0.299,0.587,0.114));
        color=mix(bark,float3(grey),0.43)*0.76+color*0.27;
    } else if(role<3.5 || isFirNeedle) {
        // A thin leaf seen from either side. Vein and shadow colors are
        // already baked into its vertices. No world-space blur on the crown.
        n*=step(0.0,dot(n,v))*2.0-1.0;
        float facingSun=dot(n,sun);
        float through=max(-facingSun,0.0);
        float glint=saturate(dot(n,normalize(sun+v)));
        float g2=glint*glint;
        color+=color*float3(0.93,0.81,0.30)*(through*0.67);
        color+=float3(0.15,0.15,0.08)*(g2*g2*g2*0.19);
        ambient=0.74+0.18*abs(n.y);
        nl=max(facingSun,0.0);
    } else if(role<4.5 || role==19.0) {
        float t=c.eyeTime.w;
        float wA=p.x*2.6+p.y*1.14+t*2.9;
        float wB=p.y*3.7-p.x*0.8+t*1.9;
        float wC=p.x*6.2-p.y*4.1+t*3.5;
        n=normalize(float3(-cos(wA)*0.14+cos(wC)*0.041,1.0,
                           -cos(wB)*0.12+cos(wA)*0.095));
        float3 ray=reflect(-v,n);
        float facing=saturate(dot(n,v));
        float fresnel=0.06+0.83*pow(1.0-facing,4.3);
        float bed=hills(p*2.12);
        float3 water=mix(float3(0.136,0.225,0.21),float3(0.34,0.43,0.346),bed);
        float3 reflected=skyColor(ray);
        float ridge=hills(ray.xz*3.6+5.1)*0.35;
        reflected=mix(float3(0.238,0.321,0.257),reflected,smoothstep(ridge-0.07,ridge+0.12,ray.y));
        float glint=pow(saturate(dot(ray,sun)),105.0);
        float foam=smoothstep(0.84,0.99,abs(o.mat.y))*smoothstep(0.62,0.87,noise2(p*4.4+t*0.49));
        color=mix(water,reflected,fresnel)+float3(0.72,0.70,0.60)*glint*0.72+foam*0.17;
        alpha=mix(0.76,0.99,fresnel)*(1.0-0.43*smoothstep(0.70,1.0,abs(o.mat.y)));
        if(role==19.0){
            const float bank=abs(o.mat.y);
            const float shallows=noise2(p*3.35+t*.18);
            const float edgeFade=1.0-smoothstep(.53+shallows*.19,.99,bank);
            alpha*=edgeFade;
            color=mix(color,float3(.38,.48,.43),smoothstep(.51,.83,bank)*.27);
        }
        nl=0.0;
        ambient=1.0;
    } else if(role<6.5) {
        ambient=0.83;
        nl=abs(dot(n,sun))*0.51;
    } else if(role<7.5) {
        color*=0.73+0.42*noise2(float2(p.x*35.0+p.y*43.0,o.world.y*1.9));
    } else if(role>8.5 && role<9.5) {
        const float broad=hills(p*0.020+17.0);
        const float tufts=hills(p*.48);
        const float route=smoothstep(.30,.76,o.color.r+.16*(tufts-.5));
        const float rock=smoothstep(.29,.76,o.color.g*.78+.31*(1.0-n.y)+.28*(broad-.41));
        const float green=saturate(.36+tufts*.55+o.color.b*.17);
        float3 grass=mix(float3(.238,.284,.125),float3(.431,.483,.246),green);
        float3 flint=mix(float3(.38,.393,.358),float3(.619,.604,.547),broad);
        float3 path=mix(float3(.412,.365,.285),float3(.58,.551,.469),tufts);
        if(dist<145) {
            const float close=1.0-smoothstep(40,145,dist);
            const float3 stone=mix(stoneScan,lichenScan,.36*tufts);
            flint=mix(flint,stone*float3(.90,.94,.93),close*.92);
            const float3 roughGrass=surfaces.sample(surfaceSampler,tileUV(p*.42+.17*tufts,float2(1,1))).rgb;
            grass=mix(grass,roughGrass*float3(.79,.87,.61),close*.85);
            path=mix(path,mix(roughGrass*1.13,stone,.71),close*.86);
        }
        color=mix(mix(grass,flint,rock),path,route*.78);
    } else if(role>9.5 && role<10.5) {
        const float lichen=smoothstep(.44,.72,hills(o.world.xz*.39+7.8))*(.25+.65*max(n.y,0.0));
        float3 stone=mix(stoneScan,lichenScan,lichen);
        const float warmth=.82+.22*noise2(o.world.xz*1.2+o.world.y);
        color=mix(color,stone*color*1.76,1.0-smoothstep(55,220,dist))*warmth;
    } else if(role>10.5 && role<11.5) {
        const float3 r=reflect(-v,n);
        color=color*(.82+.18*noise2(p*5.1))+
            .16*skyColor(r)+.18*pow(saturate(dot(r,sun)),45.0);
    } else if(role>11.5 && role<12.5) {
        const float t=c.eyeTime.w;
        const float twist=(hills(p*.077+float2(t*.047,0))-.5)*4.2;
        const float g=p.x*.65+p.y*.37+t*.83+twist;
        const float h=-p.x*.55+p.y*.96-t*.66+twist*1.63;
        const float k=p.x*2.35-p.y*1.49+t*1.12-twist;
        const float ripples=.35+.65*hills(p*.081+float2(0,t*.041));
        n=normalize(float3(ripples*(.012*cos(g)-.015*cos(h)+.006*cos(k)),1,
            ripples*(.022*cos(h)+.013*cos(g)-.008*cos(k))));
        const float3 ray=reflect(-v,n);
        const float fresnel=.14+.84*pow(1.0-saturate(dot(n,v)),3.5);
        const float edge=hills(p*.086+39.11);
        float3 reflection=skyColor(ray);
        const float2 dayeCenter=float2(34646.013,-6451.348);
        const float2 eryeCenter=float2(34765.8,-6962.0);
        const bool daye=length(p-dayeCenter)<150.0;
        const bool erye=length(p-eryeCenter)<165.0;
        if(daye||erye) {
            // The horizon atlas was traced from the actual game terrain and
            // boulders. Only the sky and ripple normal are evaluated live.
            // A bounded center correction keeps the nearby ridge oriented
            // as the observer walks around opposite shores.
            const float2 center=daye?dayeCenter:eryeCenter;
            const float2 dir=ray.xz+clamp((p-center)/300.0,-.21,.21);
            const float az=atan2(dir.x,-dir.y)*.15915494309+.5;
            const float elevation=atan2(ray.y,length(dir));
            const float row=saturate((elevation+.035)/.92)*191.0+.5+(daye?0.0:192.0);
            const float2 uv=float2((az*1023.0+.5)/1024.0,row/384.0);
            const float4 terrain=reflectedScene.sample(reflectedSampler,uv);
            reflection=mix(reflection,terrain.rgb,terrain.a);
            const float3 pool=mix(float3(.026,.075,.124),float3(.054,.136,.172),edge);
            color=mix(pool,reflection*float3(.58,.68,.78),fresnel)
                +float3(.64,.71,.67)*pow(saturate(dot(ray,sun)),120.0)*.29;
            alpha=.92+.075*fresnel;
        } else {
            // Shallow springs are clear over stone, not miniature opaque
            // alpine lakes. Reflection strengthens only at grazing angles.
            const float horizon=smoothstep(.0,.24,ray.y);
            const float flecks=.90+.10*sin(p.x*10.8-p.y*15.1+t*2.4+twist);
            reflection=mix(float3(.133,.177,.156),reflection,horizon);
            color=mix(float3(.145,.199,.154)*flecks,
                reflection*float3(.78,.86,.81),fresnel)
                +float3(.54,.59,.51)*pow(saturate(dot(ray,sun)),145.0)*.16;
            alpha=.33+.52*fresnel;
        }
        ambient=1;nl=0;
    } else if(role==18.0) {
        const float damp=noise2(float2((p.x+p.y)*1.82,o.world.y*3.85));
        const float drip=noise2(float2((p.x-p.y)*6.1,o.world.y*.56));
        color*=mix(.74,1.27,damp)*mix(.68,1.,drip);
        ambient=.96;nl=0;
    } else if(role==17.0) {
        const float time=c.eyeTime.w;
        const float axis=dot(p,float2(.81,.57));
        const float rapids=1.0-smoothstep(.42,.91,abs(n.y));
        const float advect=o.world.y*1.53+axis*.44+time*2.24;
        const float fingers=hills(float2(axis*7.1,advect));
        const float bubbly=noise2(float2(axis*11.2,advect*5.4));
        const float white=smoothstep(.43,.79,fingers*.67+bubbly*.38)
            *mix(.40,1.0,max(rapids,smoothstep(.56,.87,color.g)));
        const float fresnel=.12+.44*pow(1.0-saturate(abs(dot(n,v))),4.0);
        const float3 deep=mix(float3(.065,.194,.171),float3(.24,.46,.42),fingers);
        const float3 bounce=mix(deep,skyColor(reflect(-v,n))*.68,fresnel);
        color=mix(bounce,float3(.83,.91,.88),white);
        ambient=1;nl=0;
    } else if(role>12.5 && role<13.5) {
        const float2 grain=float2(p.x*3.2+p.y*1.7,o.world.y*.55);
        const float3 sample=surfaces.sample(surfaceSampler,tileUV(grain,float2(0,1))).rgb;
        color=mix(color,1.06*sample,0.40)*(0.91+0.13*noise2(grain*5.0));
    } else if(isRidgeStone) {
        // Baked RGB contains the archive's fracture depth/AO. Preserve
        // the dark inner faces instead of painting the whole slab beige.
        const float crust=smoothstep(.34,.65,hills(p*.73+o.world.y*.27))
            *(.25+.56*saturate(n.y));
        const float3 pore=mix(.35+1.28*stoneScan,.48+1.41*lichenScan,crust);
        const float wear=.87+.19*hills(p*.36+o.world.y*.73);
        const float strata=.94+.12*hills(float2((o.world.y+p.x*.21-p.y*.09)*2.7,p.y*.34));
        const float3 mineral=mix(color*.98,pore*color,1.0-smoothstep(75,250,dist));
        color=mineral*wear*strata;
        ambient=mix(ambient,.89,.31);
    } else if(role>13.5) {
        color*=.94+.11*noise2(float2(p.x*5.5+p.y*3.4,o.world.y*4.5));
    } else {
        ambient=0.98;
    }
    float shade=1.0;
    float4 litPoint=lightInfo.matrix*float4(o.world,1.0);
    float2 lightUV=litPoint.xy;
    float edge=max(abs(lightUV.x-0.5),abs(lightUV.y-0.5));
    if(edge<0.498 && litPoint.z>0.005 && litPoint.z<0.995 && (role<8.0 || isFirNeedle) && role!=4.0) {
        float2 px=lightInfo.texel.xy;
        float bias=mix(0.00036,0.00165,1.0-saturate(abs(dot(n,sun))));
        float at=litPoint.z-bias;
        // The landscape and its sun are static. Compare against the exact
        // mesh baked offline, without drawing the entire forest twice.
        float2 decode=float2(256.0,1.0)/257.0;
        float occlusion=1.0;
        if(dist<27.0 && role<3.0) {
            float2 cell=lightUV/px-0.5;
            float2 weight=fract(cell);
            float2 corner=(floor(cell)+0.5)*px;
            float d0=dot(occluders.sample(shadeSampler,corner).rg,decode);
            float d1=dot(occluders.sample(shadeSampler,corner+float2(px.x,0.0)).rg,decode);
            float d2=dot(occluders.sample(shadeSampler,corner+float2(0.0,px.y)).rg,decode);
            float d3=dot(occluders.sample(shadeSampler,corner+px).rg,decode);
            occlusion=mix(mix(step(at,d0),step(at,d1),weight.x),
                mix(step(at,d2),step(at,d3),weight.x),weight.y);
        } else {
            float d=dot(occluders.sample(shadeSampler,lightUV).rg,decode);
            occlusion=smoothstep(at-0.0011,at+0.0011,d);
        }
        shade=mix(1.0,occlusion,1.0-smoothstep(0.435,0.497,edge));
    }
    float3 direct=float3(1.0,0.888,0.72)*nl*0.59*shade;
    float hemi=(role>3.5 && role<4.5)?1.0:mix(0.73,1.0,shade);
    float3 light=(float3(0.879,0.935,1.0)*ambient*hemi+direct);
    float3 lit=color*light;
    float heightFog=exp(-max(0.0, (o.world.y+13.0))*0.0064);
    float density=mix(.00108,.00044,smoothstep(1100,1800,o.world.y))+heightFog*0.00127;
    float mist=1.0-exp(-dist*density);
    float3 haze=float3(0.550,0.680,0.758);
    const float4 sea=cloudSea(c.eyeTime.xyz,-v,dist,c.eyeTime.w);
    const float3 clear=mix(lit,haze,mist);
    return float4(saturate(mix(clear,sea.rgb,sea.a)),alpha);
}

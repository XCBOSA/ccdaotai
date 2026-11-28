#include <metal_stdlib>
using namespace metal;

struct CameraData {
    float4x4 matrix;
    float4 eyeTime;
    float4 rightScale;
    float4 upScale;
    float4 forwardDir;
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
vertex Varying relayVertex(Input v [[stage_in]],constant CameraData &c [[buffer(0)]]) {
    Varying o;
    float role=round(v.color.a*255.0);
    o.world=v.at;
    o.normal=normalFromOct(v.oct);
    o.color=v.color.rgb;
    o.mat=float2(role,role==4.0?v.color.r*2.0-1.0:v.color.r);
    if(role>4.5 && role<5.5) {
        o.pos=float4(v.at.xy,0.9999997,1.0);
        o.world=c.forwardDir.xyz+c.rightScale.xyz*v.at.x*c.rightScale.w
            +c.upScale.xyz*v.at.y*c.upScale.w;
    } else {
        if(role>3.5 && role<4.5) {
            float a=v.at.x*2.6+v.at.z*1.14+c.eyeTime.w*2.9;
            float b=v.at.z*3.7-v.at.x*0.8+c.eyeTime.w*1.9;
            o.world.y+=sin(a)*0.012+sin(b)*0.009;
        }
        o.pos=c.matrix*float4(o.world,1.0);
    }
    return o;
}
fragment float4 relayFragment(Varying o [[stage_in]],constant CameraData &c [[buffer(0)]]) {
    float role=o.mat.x;
    if(role>4.5 && role<5.5) {
        return float4(saturate(skyColor(normalize(o.world))),1.0);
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
    if(role<0.5) {
        float region=hills(p*0.036+33.0);
        float patch=noise2(p*0.59+17.0);
        float slope=smoothstep(0.32,0.67,1.0-max(n.y,0.0));
        float trail=smoothstep(0.08,0.88,o.mat.y);
        float cover=smoothstep(0.13,0.73,region)*0.75+patch*0.25;
        float3 fern=mix(float3(0.24,0.34,0.133),float3(0.412,0.475,0.235),cover);
        float3 soil=mix(float3(0.369,0.283,0.202),float3(0.61,0.52,0.36),patch);
        float3 scree=mix(float3(0.43,0.47,0.445),float3(0.63,0.63,0.574),region);
        color=mix(mix(fern,soil,trail),scree,slope*(1.0-trail*0.63));
        if(dist<110.0) {
            float m=noise2(p*13.4);
            float cells=noise2(p*32.5+float2(4.1,7.5));
            float gravel=smoothstep(0.65,0.82,noise2(p*5.8+9.78));
            float detail=1.0-smoothstep(39.0,110.0,dist);
            color=mix(color,color*(0.72+0.35*m+0.17*cells)
                +gravel*trail*float3(0.104,0.1,0.087),detail);
            float shade=o.color.g;
            float foliage=noise2(p*0.19+21.7);
            nl*=smoothstep(0.36,0.96,shade);
            ambient*=mix(0.70,1.12,shade)*(0.90+0.17*foliage);
        }
    } else if(role<1.5) {
        float tex=noise2(p*4.1+o.world.yy*5.17);
        float strata=noise2(float2((o.world.x+o.world.z)*8.0,o.world.y*14.0+tex*2.9));
        float cover=noise2(p*2.6+29.3)*smoothstep(0.25,0.73,n.y);
        color=mix(color*(0.76+strata*0.31),float3(0.34,0.39,0.255),cover*0.61);
    } else if(role<2.5) {
        float bark=hills(float2(o.world.x*32.0+o.world.z*38.0,o.world.y*2.5));
        color*=0.60+bark*0.74;
    } else if(role<3.5) {
        float2 leaves=p*6.5+o.world.yy*float2(2.8,6.7);
        float mid=hills(leaves);
        float bright=noise2(leaves*4.17+10.5);
        float clump=noise2(p*0.75+o.world.yy*1.81);
        color*=0.52+0.56*mid+0.39*bright+0.33*clump;
        color+=float3(0.106,0.125,0.022)*smoothstep(0.49,0.95,mid);
        ambient=0.61+0.36*saturate(n.y+0.1);
        nl=max(nl,0.28*max(-dot(n,sun),0.0));
    } else if(role<4.5) {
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
        nl=0.0;
        ambient=1.0;
    } else if(role<6.5) {
        ambient=0.83;
        nl=abs(dot(n,sun))*0.51;
    } else if(role<7.5) {
        color*=0.73+0.42*noise2(float2(p.x*35.0+p.y*43.0,o.world.y*1.9));
    } else if(role<8.5) {
        ambient=0.98;
    } else {
        float light=noise2(o.world.xz*11.0+o.world.yy*12.4);
        color*=0.88+0.29*light;
        ambient=0.82;nl=abs(dot(n,sun))*0.49;
    }
    float3 direct=float3(1.0,0.885,0.69)*nl*0.365;
    float3 light=(float3(0.878,0.942,1.0)*ambient+direct);
    float3 lit=color*light;
    float heightFog=exp(-max(0.0, (o.world.y+13.0))*0.0064);
    float density=0.00108+heightFog*0.00127;
    float mist=1.0-exp(-dist*density);
    float3 haze=float3(0.550,0.680,0.758);
    return float4(saturate(mix(lit,haze,mist)),alpha);
}

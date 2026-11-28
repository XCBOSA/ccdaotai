#include "valley.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { EARTH=0,STONE=1,BARK=2,LEAVES=3,WATER=4,SKY=5,GRASS=6,WOOD=7,MARK=8,SPRAY=9 };
enum { VERTEX_LIMIT=880000 };
static const float tau=6.28318530718f;
typedef struct { unsigned char r,g,b; } Color;
typedef struct { unsigned char *texels; const Height *grid; } Shade;
static Color rgb(int r,int g,int b) {return (Color){(unsigned char)r,(unsigned char)g,(unsigned char)b};}
static uint32_t random32(uint32_t *s) {
    *s+=0x9e3779b9u;
    uint32_t t=*s;t=(t^(t>>16))*0x21f0aaadu;t=(t^(t>>15))*0x735a2d97u;
    return t^(t>>15);
}
static float random01(uint32_t *s) {return (float)(random32(s)>>8)*(1.f/16777216.f);}
static float spread(uint32_t *s,float l,float h) { return l+(h-l)*random01(s); }
static void shade_stamp(Shade shade,float cx,float cz,float rx,float rz,float opacity) {
    if(!shade.texels)return;
    const Height *g=shade.grid;
    int left=(int)fmaxf(0.f,floorf(cx-rx-g->x)),right=(int)fminf(g->w-1,ceilf(cx+rx-g->x));
    int top=(int)fmaxf(0.f,floorf(cz-rz-g->z)),bottom=(int)fminf(g->h-1,ceilf(cz+rz-g->z));
    for(int j=top;j<=bottom;j++)for(int i=left;i<=right;i++) {
        float u=((g->x+i)-cx)/rx,v=((g->z+j)-cz)/rz,dist=u*u+v*v;
        if(dist>=1.f)continue;
        float soft=clampf((1.f-dist)*2.6f,0,1);
        uint32_t seed=(uint32_t)i*1431067u+(uint32_t)j*293147u;
        soft*=soft*(3.f-2.f*soft)*spread(&seed,.74f,1.f);
        const unsigned char light=(unsigned char)lroundf(255.f*(1.f-opacity*soft));
        unsigned char *pixel=&shade.texels[(unsigned)j*g->w+(unsigned)i];
        if(light<*pixel)*pixel=light;
    }
}
static void push(Mesh *m,Vertex v) {
    if(m->failed)return;
    if(m->used==m->allocated) {
        unsigned n=m->allocated ? m->allocated*2 : 32768;
        if(n>VERTEX_LIMIT)n=VERTEX_LIMIT;
        if(n<=m->allocated){m->failed=1;return;}
        void *p=realloc(m->vertices,n*sizeof(Vertex));
        if(!p){m->failed=1;return;}
        m->vertices=(Vertex *)p;m->allocated=n;
    }
    m->vertices[m->used++]=v;
}
static Vertex vertex(Vec v,Vec n,Color c,int kind,float detail) {
    float scale=1.f/fmaxf(.0001f,fabsf(n.x)+fabsf(n.y)+fabsf(n.z));
    float x=n.x*scale,z=n.z*scale;
    if(n.y<0) {
        const float a=x,b=z;
        x=copysignf(1.f-fabsf(b),a);z=copysignf(1.f-fabsf(a),b);
    }
    // The host accepts position / RGBA8 / float2. Reserve alpha as an
    // integer material ID, and use unneeded red for terrain/surface weights.
    if(kind==EARTH)c.r=(unsigned char)lroundf(clampf(detail,0,1)*255.f);
    if(kind==WATER)c.r=(unsigned char)lroundf(clampf(detail*.5f+.5f,0,1)*255.f);
    return (Vertex){v,{c.r,c.g,c.b,(unsigned char)kind},{x,z}};
}
static void triangle(Mesh *m,Vertex a,Vertex b,Vertex c) {push(m,a);push(m,b);push(m,c);}
static void flat(Mesh *m,Vec a,Vec b,Vec c,Color color,int kind,float k) {
    Vec n=unit(cross(plus(b,a,-1),plus(c,a,-1)));
    triangle(m,vertex(a,n,color,kind,k),vertex(b,n,color,kind,k),vertex(c,n,color,kind,k));
}
static void branch(Mesh *m,Vec a,Vec b,float ring_a,float ring_b,Color c,int kind,int sides) {
    Vec dir=unit(plus(b,a,-1)),x=unit(cross(dir,fabsf(dir.y)>.90f?vec(1,0,0):vec(0,1,0))),y=cross(dir,x);
    for (int i=0;i<sides;i++) {
        float u=i*tau/sides,v=(i+1)*tau/sides;
        Vec p=plus(plus(vec(0,0,0),x,cosf(u)),y,sinf(u));
        Vec q=plus(plus(vec(0,0,0),x,cosf(v)),y,sinf(v));
        Vertex pa=vertex(plus(a,p,ring_a),p,c,kind,0),pb=vertex(plus(b,p,ring_b),p,c,kind,0);
        Vertex qa=vertex(plus(a,q,ring_a),q,c,kind,0),qb=vertex(plus(b,q,ring_b),q,c,kind,0);
        triangle(m,pa,qa,pb);triangle(m,pb,qa,qb);
    }
}
// Uneven ellipsoid with a continuous surface and smoothed biological normals.
static void cluster(Mesh *m,Vec p,float x,float y,float z,Color c,int kind,uint32_t *rng,int sides) {
    Vec rings[3][8],norms[3][8];
    const float levels[3]={-.48f,.04f,.52f};
    for(int row=0;row<3;row++) for(int i=0;i<sides;i++) {
        float phi=i*tau/sides+.23f*row, a=cosf(phi), b=sinf(phi);
        float r=spread(rng,.77f,1.22f)*(row==1?1.f:.80f);
        float h=levels[row]+spread(rng,-.13f,.13f);
        rings[row][i]=vec(p.x+x*a*r,p.y+y*h,p.z+z*b*r);
        norms[row][i]=unit(vec(a,h*1.1f,b));
    }
    Vertex lower=vertex(plus(p,vec(0,1,0),-y*.82f),vec(0,-1,0),c,kind,0);
    Vertex upper=vertex(plus(p,vec(0,1,0),y*.90f),vec(0,1,0),c,kind,0);
    for(int i=0;i<sides;i++) {
        const int j=(i+1)%sides;
        Vertex a[3],b[3];
        for(int r=0;r<3;r++) {
            a[r]=vertex(rings[r][i],norms[r][i],c,kind,0);
            b[r]=vertex(rings[r][j],norms[r][j],c,kind,0);
        }
        triangle(m,a[0],lower,b[0]);
        for(int r=0;r<2;r++) {
            triangle(m,a[r],b[r],a[r+1]);
            triangle(m,a[r+1],b[r],b[r+1]);
        }
        triangle(m,a[2],b[2],upper);
    }
}
// Small real leaf sprays just outside the larger crown silhouettes. Explicit
// geometry avoids invisible cards writing depth in the sandbox GPU pipeline.
static void spray(Mesh *m,Vec at,Vec lateral,Vec along,float size,unsigned char tone) {
    lateral=unit(lateral);along=unit(along);
    const Color leafy=rgb(62+tone/9,106+tone/7,43+tone/16);
    for(int j=0;j<2;j++) for(int side=-1;side<=1;side+=2) {
        const float offset=(-.64f+j*.39f+side*.055f)*size;
        Vec a=plus(at,along,offset),b=plus(at,along,offset+size*.39f);
        Vec c=plus(plus(at,lateral,side*(.58f-.14f*j)*size),along,offset+size*.44f);
        flat(m,a,b,c,leafy,SPRAY,0);
    }
    Vec a=plus(plus(at,lateral,-size*.18f),along,size*.08f);
    Vec b=plus(plus(at,lateral, size*.20f),along,size*.16f);
    Vec c=plus(at,along,size*.78f);
    flat(m,a,b,c,leafy,SPRAY,0);
}
static void tree(Mesh *m,const Valley *v,Shade shade,Vec p,float scale,int near,uint32_t *s) {
    float height=scale*spread(s,7.4f,12.2f),bow=spread(s,-.66f,.66f);
    Color trunk=rgb(83,67,50), foliage=rgb(58+random32(s)%22,90+random32(s)%21,44+random32(s)%13);
    Vec fork=vec(p.x+bow,p.y+height*.55f,p.z+bow*.42f);
    Vec top=vec(p.x+bow*1.5f,p.y+height*.96f,p.z+bow);
    const float radius=scale*spread(s,.17f,.28f);
    branch(m,plus(p,vec(0,1,0),-.22f),fork,radius,radius*.58f,trunk,BARK,near?7:5);
    branch(m,fork,top,radius*.59f,radius*.08f,trunk,BARK,near?6:4);
    float begin=spread(s,0,tau);
    const int arms=near?5:2;
    for(int i=0;i<arms;i++) {
        float a=begin+i*2.399963f,w=spread(s,1.65f,3.2f)*scale;
        float h=spread(s,.60f,.83f)*height;
        Vec q=vec(fork.x+w*.65f*cosf(a),p.y+h,fork.z+w*.65f*sinf(a));
        if(near)branch(m,plus(fork,vec(0,1,0),-.35f),q,radius*.43f,radius*.07f,trunk,BARK,5);
        cluster(m,plus(q,vec(0,1,0),.80f*scale),w*.88f,w*.73f,w*.78f,foliage,LEAVES,s,near?7:4);
        if(near) {
            uint32_t sprigs=*s^(uint32_t)(8191*(1+i));
            for(int j=0;j<5;j++) {
                float turn=a+spread(&sprigs,-1.32f,1.32f);
                Vec across=vec(-sinf(turn),spread(&sprigs,-.40f,.40f),cosf(turn));
                Vec stem=vec(cosf(turn),spread(&sprigs,-1.25f,.74f),sinf(turn));
                Vec edge=plus(plus(q,stem,w*spread(&sprigs,.61f,.86f)),vec(0,1,0),scale*.82f);
                spray(m,edge,across,stem,scale*spread(&sprigs,.45f,1.06f),(unsigned char)(40+random32(&sprigs)%170));
            }
        }
    }
    cluster(m,top,scale*2.32f,scale*2.04f,scale*2.06f,foliage,LEAVES,s,near?7:5);
    if(near) for(int i=0;i<4;i++) {
        float a=begin+i*1.57f, w=spread(s,.48f,1.22f)*scale;
        branch(m,plus(p,vec(0,1,0),.20f),vec(p.x+cosf(a)*w,p.y-.07f,p.z+sinf(a)*w),radius*.54f,.021f,
            trunk,BARK,4);
    }
    // Bake shade from the actual crown position, in the same direction as
    // the lighting shader. Only affected metre cells are touched; runtime
    // shading just interpolates one byte per ground vertex.
    const float h=height*.83f;
    float sx=p.x+h*.91f,sz=p.z+h*1.14f;
    float local=clampf(h-(valley_height(v,sx,sz)-p.y),.26f*h,1.45f*h);
    sx=p.x+local*.91f;sz=p.z+local*1.14f;
    shade_stamp(shade,sx,sz,3.7f*scale,4.9f*scale,.45f);
    shade_stamp(shade,p.x+2.f*scale,p.z+2.f*scale,3.1f*scale,3.5f*scale,.29f);
    shade_stamp(shade,p.x,p.z,1.2f*scale,1.1f*scale,.43f);
}
static void rock(Mesh *m,Vec pos,float r,float height,uint32_t *rng) {
    int v=(int)(random32(rng)%21);
    cluster(m,pos,r,height,r*spread(rng,.70f,1.27f),rgb(108+v,112+v,104+v),STONE,rng,6);
}
static void tuft(Mesh *m,Vec p,float h,uint32_t *s) {
    Color c=rgb(77+random32(s)%30,112+random32(s)%45,43+random32(s)%24);
    for(int j=0;j<4;j++) {
        float a=spread(s,0,tau),b=spread(s,.06f,.19f),u=sinf(a),v=cosf(a);
        float x=spread(s,-.16f,.16f),z=spread(s,-.16f,.16f);
        Vec foot=vec(p.x+x,p.y-.02f,p.z+z);
        Vec l=vec(foot.x-u*b*.40f,foot.y,foot.z-v*b*.40f);
        Vec r=vec(foot.x+u*b*.4f,foot.y,foot.z+v*b*.4f);
        Vec tip=vec(foot.x+v*h*.42f,foot.y+spread(s,.41f,1.f)*h,foot.z-u*h*.42f);
        flat(m,l,r,tip,c,GRASS,0);
    }
}
static Vertex ground(const Valley *v,float x,float z,int close) {
    float y=valley_height(v,x,z),e=close?.7f:17.f;
    float hx=(valley_height(v,x+e,z)-valley_height(v,x-e,z))/(2*e);
    float hz=(valley_height(v,x,z+e)-valley_height(v,x,z-e))/(2*e);
    float trail=0;
    if(close) {
        float d;Waypoint p=valley_project(v,x,z,&d);
        trail=1-clampf((d-p.width*.42f)/1.5f,0,1);
    }
    return vertex(vec(x,y,z),unit(vec(-hx,1,-hz)),rgb(255,255,255),EARTH,trail);
}
static void ground_tile(Mesh *m,const Valley *v,float x,float z,int close) {
    Vertex cache[33][33];
    float step=close?1.f:32.f;
    for (int j=0;j<=32;++j)for(int i=0;i<=32;++i)cache[j][i]=ground(v,x+i*step,z+j*step,close);
    for(int j=0;j<32;j++)for(int i=0;i<32;i++) {
        float px=x+i*step+.5f,pz=z+j*step+.5f;
        if(!close && px>=v->near.x && pz>=v->near.z &&
           px<v->near.x+v->near.w-1 && pz<v->near.z+v->near.h-1)continue;
        Vertex a=cache[j][i],b=cache[j][i+1],c=cache[j+1][i],d=cache[j+1][i+1];
        triangle(m,a,c,b);triangle(m,d,b,c);
    }
}
static void greenery(Mesh *m,const Valley *v,Shade shade,float x,float z,uint32_t seed) {
    for(int i=0;i<84;i++) {
        float px=x+spread(&seed,.15f,31.85f),pz=z+spread(&seed,.15f,31.85f),d;
        const Waypoint p=valley_project(v,px,pz,&d);
        Vec q=vec(px,valley_height(v,px,pz),pz);
        if(i<20 && d>3.8f && random01(&seed)<.75f) {
            int dry=1;
            for(unsigned c=0;c<v->creek_count;c+=2)
                if(hypotf(px-v->creek[c].x,pz-v->creek[c].z)<5.f) {dry=0;break;}
            if(dry)tree(m,v,shade,q,spread(&seed,.57f,1.38f),d<19.f,&seed);
        } else if(i>55 && d>p.width*.8f && d<30.f) {
            tuft(m,q,spread(&seed,.18f,.68f),&seed);
            if(i%7==0)cluster(m,q,.79f,.55f,.87f,rgb(78,110,43),LEAVES,&seed,5);
        } else if(i%3==0 && d>p.width*.6f && d<27.f) {
            const float size=spread(&seed,.16f,1.25f);
            rock(m,q,size,size*.52f,&seed);
        }
    }
}
static Vec water_side(const Valley *v,unsigned i,float sign) {
    const Waypoint p=v->creek[i],a=v->creek[i>0?i-1:i],b=v->creek[i+1<v->creek_count?i+1:i];
    Vec n=unit(vec(b.z-a.z,0,a.x-b.x));
    const float taper=fminf(1.f,fminf(i*.31f,(v->creek_count-1-i)*.25f));
    return vec(p.x+n.x*p.width*taper*sign,p.y,p.z+n.z*p.width*taper*sign);
}
static void water(Mesh *m,const Valley *v) {
    const Color blue=rgb(64,104,102);const Vec up=vec(0,1,0);
    for(unsigned i=1;i<v->creek_count;i++) {
        Vec a=water_side(v,i-1,1),b=water_side(v,i-1,-1),c=water_side(v,i,1),d=water_side(v,i,-1);
        Vertex aa=vertex(a,up,blue,WATER,1),bb=vertex(b,up,blue,WATER,-1);
        Vertex cc=vertex(c,up,blue,WATER,1),dd=vertex(d,up,blue,WATER,-1);
        triangle(m,aa,cc,bb);triangle(m,dd,bb,cc);
    }
    // Small bed boulders around the ford: water runs between them instead of
    // looking like a single flat plane. Keep the main walking tread clear.
    uint32_t rng=0x64a91c13u;
    for(unsigned i=3;i+2<v->creek_count;i+=3) {
        const Waypoint p=v->creek[i];
        float corridor;valley_project(v,p.x,p.z,&corridor);
        if(corridor<3.f)continue;
        const float r=spread(&rng,.18f,.65f);
        rock(m,vec(p.x+spread(&rng,-1.1f,1.1f),p.y-.09f,p.z+spread(&rng,-1.f,1.f)),r,r*.41f,&rng);
    }
}
static void gate(Mesh *m,const Valley *v,float metre,int end) {
    Waypoint p=valley_at(v,metre),q=valley_at(v,metre+3.f),r=valley_at(v,metre-3.f);
    const Vec side=unit(vec(q.z-r.z,0,r.x-q.x)),up=vec(0,1,0);
    Vec at=plus(vec(p.x,0,p.z),side,end?-2.1f:2.1f);
    at.y=valley_height(v,at.x,at.z)-.16f;
    const Color c=rgb(93,64,43);
    branch(m,at,plus(at,up,1.72f),.092f,.086f,c,WOOD,5);
    Vec a=plus(plus(at,up,1.34f),side,-.48f),b=plus(plus(at,up,1.34f),side,.48f);
    const Vec a1=plus(a,up,.29f),b1=plus(b,up,.29f);
    const Color pale=end?rgb(246,195,100):rgb(215,174,101);
    flat(m,a,b,a1,pale,MARK,0);flat(m,a1,b,b1,pale,MARK,0);
    Vec arrow=plus(at,up,1.48f);
    Vec outward=unit(vec(side.z,0,-side.x));
    for(int sign=-1;sign<=1;sign+=2) {
        Vec mid=plus(arrow,outward,sign*.008f),left=plus(mid,side,-.25f),right=plus(mid,side,.27f);
        Color ink=rgb(76,50,31);
        flat(m,plus(left,up,.043f),plus(left,up,-.043f),right,ink,MARK,1);
        flat(m,plus(mid,up,.102f),plus(mid,up,-.102f),right,ink,MARK,1);
    }
}
int mesh_build(Mesh *m,const Valley *v) {
    m->sky=(Span){.first=m->used,.count=3};
    flat(m,vec(-1,-1,0),vec(3,-1,0),vec(-1,3,0),rgb(255,255,255),SKY,0);
    m->far.first=m->used;
    const Height *f=&v->far;
    for(unsigned j=0;j+32<f->h;j+=32) for(unsigned i=0;i+32<f->w;i+=32) {
        ground_tile(m,v,f->x+i*32.f,f->z+j*32.f,0);
    }
    m->far.count=m->used-m->far.first;
    const Height *n=&v->near;
    Shade shade={(unsigned char *)malloc(n->w*n->h),n};
    if(shade.texels)memset(shade.texels,255,n->w*n->h);
    const unsigned near_first=m->used;
    for(unsigned j=0;j+32<n->h;j+=32) for(unsigned i=0;i+32<n->w;i+=32) {
        if(m->near_count>=TILE_LIMIT){m->failed=1;break;}
        const float x=n->x+(float)i,z=n->z+(float)j;
        Span *s=&m->near[m->near_count++];
        *s=(Span){.first=m->used,.x=x+16.f,.z=z+16.f,.radius=31.f};
        ground_tile(m,v,x,z,1);
        greenery(m,v,shade,x,z,i*2340727u+j*271801u+6u);
        s->count=m->used-s->first;
    }
    if(shade.texels) {
        for(unsigned index=near_first;index<m->used;index++) {
            Vertex *a=&m->vertices[index];
            if(a->color[3]!=EARTH)continue;
            const int i=(int)(a->pos.x-n->x),j=(int)(a->pos.z-n->z);
            if(i>=0 && j>=0 && (unsigned)i<n->w && (unsigned)j<n->h)
                a->color[1]=shade.texels[(unsigned)j*n->w+(unsigned)i];
        }
        free(shade.texels);
    }
    gate(m,v,6.f,0);gate(m,v,v->route[v->route_count-1].metre-3.f,1);
    m->water.first=m->used;
    water(m,v);
    m->water.count=m->used-m->water.first;
    return !m->failed;
}
void mesh_free(Mesh *m) {free(m->vertices);memset(m,0,sizeof *m);}

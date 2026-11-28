#include "valley.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { EARTH=0,STONE=1,BARK=2,LEAVES=3,WATER=4,SKY=5,GRASS=6,WOOD=7,MARK=8 };
enum { VERTEX_LIMIT=2920000, INDEX_LIMIT=7500000 };
static const float tau=6.28318530718f;
typedef struct { unsigned char r,g,b; } Color;
static Color rgb(int r,int g,int b) {return (Color){(unsigned char)r,(unsigned char)g,(unsigned char)b};}
static float woods_at(float metre,float distance) {
    return clampf((metre-69.f)/29.f,0,1)*(1.f-clampf((distance-17.f)/35.f,0,1));
}
static uint32_t random32(uint32_t *s) {
    *s+=0x9e3779b9u;
    uint32_t t=*s;t=(t^(t>>16))*0x21f0aaadu;t=(t^(t>>15))*0x735a2d97u;
    return t^(t>>15);
}
static float random01(uint32_t *s) {return (float)(random32(s)>>8)*(1.f/16777216.f);}
static float spread(uint32_t *s,float l,float h) { return l+(h-l)*random01(s); }
static unsigned push(Mesh *m,Vertex v) {
    if(m->failed)return 0;
    if(m->used==m->allocated) {
        unsigned n=m->allocated ? m->allocated*2 : 32768;
        if(n>VERTEX_LIMIT)n=VERTEX_LIMIT;
        if(n<=m->allocated){m->failed=1;return 0;}
        void *p=realloc(m->vertices,n*sizeof(Vertex));
        if(!p){m->failed=1;return 0;}
        m->vertices=(Vertex *)p;m->allocated=n;
    }
    const unsigned index=m->used++;
    m->vertices[index]=v;return index;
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
static void face(Mesh *m,unsigned a,unsigned b,unsigned c) {
    if(m->failed)return;
    if(m->index_capacity-m->index_count<3) {
        unsigned n=m->index_capacity ? m->index_capacity*2 : 65536;
        if(n>INDEX_LIMIT)n=INDEX_LIMIT;
        if(n-m->index_count<3){m->failed=1;return;}
        void *p=realloc(m->indices,n*sizeof(uint32_t));
        if(!p){m->failed=1;return;}
        m->indices=(uint32_t *)p;m->index_capacity=n;
    }
    m->indices[m->index_count++]=a;m->indices[m->index_count++]=b;m->indices[m->index_count++]=c;
}
static void triangle(Mesh *m,Vertex a,Vertex b,Vertex c) {
    unsigned ia=push(m,a),ib=push(m,b),ic=push(m,c);face(m,ia,ib,ic);
}
static void flat(Mesh *m,Vec a,Vec b,Vec c,Color color,int kind,float k) {
    Vec n=unit(cross(plus(b,a,-1),plus(c,a,-1)));
    triangle(m,vertex(a,n,color,kind,k),vertex(b,n,color,kind,k),vertex(c,n,color,kind,k));
}
static void branch(Mesh *m,Vec a,Vec b,float ring_a,float ring_b,Color c,int kind,int sides) {
    Vec dir=unit(plus(b,a,-1)),x=unit(cross(dir,fabsf(dir.y)>.90f?vec(1,0,0):vec(0,1,0))),y=cross(dir,x);
    unsigned base[8],tip[8];
    if(sides<3 || sides>8){m->failed=1;return;}
    for (int i=0;i<sides;i++) {
        float u=i*tau/sides;
        Vec p=plus(plus(vec(0,0,0),x,cosf(u)),y,sinf(u));
        base[i]=push(m,vertex(plus(a,p,ring_a),p,c,kind,0));
        tip[i]=push(m,vertex(plus(b,p,ring_b),p,c,kind,0));
    }
    for(int i=0;i<sides;i++) {
        int j=(i+1)%sides;
        face(m,base[i],base[j],tip[i]);face(m,tip[i],base[j],tip[j]);
    }
}
// An uneven, closed rock. Never used for foliage.
static void cluster(Mesh *m,Vec p,float x,float y,float z,Color c,int kind,uint32_t *rng,int sides) {
    Vec rings[3][8],norms[3][8];
    unsigned idx[3][8];
    const float levels[3]={-.48f,.04f,.52f};
    for(int row=0;row<3;row++) for(int i=0;i<sides;i++) {
        float phi=i*tau/sides+.23f*row, a=cosf(phi), b=sinf(phi);
        float r=spread(rng,.77f,1.22f)*(row==1?1.f:.80f);
        float h=levels[row]+spread(rng,-.13f,.13f);
        rings[row][i]=vec(p.x+x*a*r,p.y+y*h,p.z+z*b*r);
        norms[row][i]=unit(vec(a,h*1.1f,b));
    }
    unsigned lower=push(m,vertex(plus(p,vec(0,1,0),-y*.82f),vec(0,-1,0),c,kind,0));
    unsigned upper=push(m,vertex(plus(p,vec(0,1,0),y*.90f),vec(0,1,0),c,kind,0));
    for(int r=0;r<3;r++)for(int i=0;i<sides;i++)idx[r][i]=push(m,vertex(rings[r][i],norms[r][i],c,kind,0));
    for(int i=0;i<sides;i++) {
        const int j=(i+1)%sides;
        face(m,idx[0][i],lower,idx[0][j]);
        for(int r=0;r<2;r++) {
            face(m,idx[r][i],idx[r][j],idx[r+1][i]);
            face(m,idx[r+1][i],idx[r][j],idx[r+1][j]);
        }
        face(m,idx[2][i],idx[2][j],upper);
    }
}
static Vec mix_vec(Vec a,Vec b,float t) {return plus(a,plus(b,a,-1),t);}
static Color tone(Color c,float value) {
    return rgb((int)clampf(c.r*value,0,255),(int)clampf(c.g*value,0,255),(int)clampf(c.b*value,0,255));
}
// Continuous shared rings: buttress flare, narrow waist, irregular knots,
// then taper into the leader. Each tree gets its own radial cross-section.
static void bole(Mesh *m,Vec p,Vec fork,Vec leader,Vec top,float radius,Color bark,int sides,uint32_t *seed) {
    const Vec path[]={
        plus(p,vec(0,1,0),-.24f),mix_vec(p,fork,.10f),mix_vec(p,fork,.44f),
        mix_vec(p,fork,.74f),fork,mix_vec(fork,leader,.60f),leader,top
    };
    const float widths[]={1.53f,1.19f,spread(seed,.83f,.98f),spread(seed,.72f,.86f),.73f,.49f,.29f,.042f};
    unsigned ring[8][8];
    Vec spoke[8];float rough[8],shade[8];
    const float start=spread(seed,0,tau);
    if(sides<3 || sides>8){m->failed=1;return;}
    for(int j=0;j<sides;j++) {
        float a=start+j*tau/sides;
        spoke[j]=vec(cosf(a),0,sinf(a));
        rough[j]=spread(seed,-.17f,.20f);
        shade[j]=spread(seed,.82f,1.13f);
    }
    for(unsigned i=0;i<sizeof(path)/sizeof(path[0]);i++) {
        for(int j=0;j<sides;j++) {
            const float flare=rough[j]*(i<=1?1.82f:1.f);
            const float swell=spread(seed,.94f,1.06f);
            Vec at=plus(path[i],spoke[j],radius*widths[i]*(1+flare)*swell);
            ring[i][j]=push(m,vertex(at,spoke[j],tone(bark,shade[j]),BARK,0));
        }
        if(!i)continue;
        for(int j=0;j<sides;j++) {
            const int k=(j+1)%sides;
            face(m,ring[i-1][j],ring[i-1][k],ring[i][j]);
            face(m,ring[i][j],ring[i-1][k],ring[i][k]);
        }
    }
}
// A folded, slightly asymmetric lamina. Both sides use actual geometry.
// At distance use two triangles, retaining the holes between the leaves.
static void lamina(Mesh *m,Vec root,Vec direction,float size,float breadth,Color c,int detail,uint32_t *s) {
    Vec d=unit(direction),up=vec(0,1,0);
    Vec across=unit(cross(d,fabsf(d.y)>.95f?vec(0,0,1):up));
    across=unit(plus(across,up,spread(s,-.71f,.71f)));
    Vec n=unit(cross(across,d));
    const float w=size*breadth;
    Vec tip=plus(plus(root,d,size),n,-size*.15f);
    Vec belly=plus(root,d,size*.43f);
    if(!detail) {
        unsigned a=push(m,vertex(root,n,tone(c,.77f),LEAVES,0));
        unsigned b=push(m,vertex(plus(belly,across,-w),n,c,LEAVES,0));
        unsigned h=push(m,vertex(tip,n,tone(c,1.06f),LEAVES,0));
        unsigned k=push(m,vertex(plus(belly,across,w*.92f),n,c,LEAVES,0));
        face(m,a,b,h);face(m,a,h,k);return;
    }
    Vec upper=plus(root,d,size*.68f),lower=plus(root,d,size*.27f);
    const Vec rim[]={root,plus(lower,across,-w*.84f),plus(upper,across,-w),tip,
        plus(upper,across,w*.76f),plus(lower,across,w)};
    unsigned outline[6];
    for(unsigned k=0;k<6;k++)outline[k]=push(m,vertex(rim[k],n,tone(c,k==0?.71f:k<3?.91f:1.00f),LEAVES,0));
    unsigned vein=push(m,vertex(plus(belly,n,size*.095f),n,tone(c,1.19f),LEAVES,0));
    for(unsigned k=0;k<6;k++)face(m,outline[k],outline[(k+1)%6],vein);
}
static void twig(Mesh *m,Vec a,Vec b,float leaf,Color tint,Color bark,int lod,int pairs,uint32_t *s) {
    Vec step=plus(b,a,-1);
    Vec toward=unit(step);
    Vec side=unit(cross(toward,fabsf(toward.y)>.94f?vec(1,0,0):vec(0,1,0)));
    if(lod<2)branch(m,a,b,leaf*.048f,leaf*.012f,bark,BARK,3);
    for(int i=0;i<pairs;i++)for(int sign=-1;sign<=1;sign+=2) {
        float t=(i+(sign>0?.38f:.05f))/(pairs+.34f);
        Vec root=plus(a,step,.14f+t*.82f);
        Vec leaf_dir=plus(plus(toward,side,sign*spread(s,.72f,2.08f)),vec(0,1,0),spread(s,-.68f,.45f));
        float length=leaf*(1.13f-.32f*t)*spread(s,.70f,1.24f);
        lamina(m,root,leaf_dir,length,spread(s,.24f,.40f),tone(tint,spread(s,.79f,1.23f)),lod==0,s);
    }
    lamina(m,plus(a,step,.90f),toward,leaf*.91f,.31f,tint,lod==0,s);
}
static void side_shoot(Mesh *m,Vec a,Vec b,float leaf,float scale,int sign,
                      Color greens,Color bark,int lod,uint32_t *s) {
    const Vec along=unit(plus(b,a,-1));
    const Vec lateral=unit(cross(along,vec(0,1,0)));
    const Vec base=mix_vec(a,b,spread(s,.37f,.84f));
    const Vec flare=plus(plus(along,lateral,sign*spread(s,.68f,1.68f)),vec(0,1,0),spread(s,-.59f,.63f));
    const Vec tip=plus(base,unit(flare),scale*spread(s,.46f,.82f));
    if(lod==0)branch(m,base,tip,scale*.010f,scale*.003f,bark,BARK,3);
    twig(m,base,tip,leaf*spread(s,.82f,1.16f),greens,bark,2,2,s);
}
static void tree(Mesh *m,Vec p,float scale,int lod,Vec lean,int landmark,uint32_t *s) {
    // Open-grown oak-like crowns and narrower upright broadleaf forms.
    float form=random01(s);
    int slim=!landmark && form<.22f, mature=landmark || form>.57f;
    float height=scale*spread(s,7.9f,12.7f)*(slim?1.15f:1.f),bow=spread(s,-.56f,.56f);
    float bent=spread(s,-.63f,.63f),first=mature?spread(s,.31f,.42f):spread(s,.37f,.50f);
    const int shape=(int)(random32(s)%4);
    const Color palette[]={ {81,114,40},{72,108,47},{94,124,43},{74,109,53} };
    const Color foliage=palette[shape];
    const Color bark=tone(slim?rgb(123,112,92):rgb(88,73,56),spread(s,.82f,1.15f));
    Vec fork=plus(vec(p.x+bow*.6f,p.y+height*first,p.z+bent*.4f),lean,.32f);
    Vec leader=plus(vec(p.x+bow,p.y+height*.77f,p.z+bent),lean,-.56f);
    Vec top=plus(vec(p.x+bow*1.36f,p.y+height,p.z+bent*.78f),lean,.79f);
    const float radius=scale*(slim?spread(s,.075f,.15f):mature?spread(s,.29f,.55f):spread(s,.16f,.29f));
    uint32_t grooves=*s^0x8393ad27u;
    bole(m,p,fork,leader,top,radius,bark,lod==0?8:5,&grooves);
    const float begin=spread(s,0,tau);
    const int arms=lod==0?9:lod==1?7:5;
    for(int i=0;i<arms;i++) {
        const float q=(float)i/(arms-1);
        float az=begin+i*2.399963f+spread(s,-.31f,.31f),turn=spread(s,-.56f,.56f);
        float width=scale*spread(s,2.0f,3.8f)*(1.f-.38f*q*q)*(slim?.73f:mature?1.20f:1.f);
        Vec start=q<.8f?mix_vec(fork,leader,q/.8f):mix_vec(leader,top,(q-.8f)*2.5f*.7f);
        Vec elbow=vec(start.x+cosf(az)*width*.47f,start.y+height*spread(s,.037f,.141f),start.z+sinf(az)*width*.47f);
        Vec tips=vec(start.x+width*cosf(az+turn*.4f),start.y+height*spread(s,.12f,.22f),start.z+width*sinf(az+turn*.4f));
        const float stem=radius*(.43f-.28f*q)*spread(s,.75f,1.18f);
        branch(m,start,elbow,stem,stem*.61f,bark,BARK,lod==0?5:4);
        branch(m,elbow,tips,stem*.61f,.009f,bark,BARK,lod==0?5:3);
        const int sprays=lod==0?8:lod==1?7:5;
        for(int j=0;j<sprays;j++) {
            float t=(j+.35f)/sprays;
            Vec bud=mix_vec(elbow,tips,t);
            float a=az+(j%2?1.f:-1.f)*spread(s,.39f,1.66f)+turn*.34f;
            float run=scale*spread(s,.53f,1.19f)*(1.f-.27f*t);
            Vec end=vec(bud.x+run*cosf(a),bud.y+run*spread(s,-.26f,.58f),bud.z+run*sinf(a));
            const Color lit=tone(foliage,spread(s,.70f,1.16f)*(0.89f+.21f*q));
            const float foliageSize=scale*spread(s,.34f,.54f)*(lod==0?1.f:lod==1?1.26f:1.60f)*(slim?.82f:1.f);
            twig(m,bud,end,foliageSize,lit,bark,lod,lod<2?3:2,s);
            // Mature crowns thicken into several layers of outward sprigs.
            // Leave narrower silhouettes on young trees among the old ones.
            if(mature || (!slim && lod<2 && j%2==0)) {
                const int side=j%2?1:-1;
                uint32_t offshoot=*s^(uint32_t)(91751*(i+1)+14983*(j+1));
                side_shoot(m,bud,end,foliageSize,scale,side,tone(lit,.92f),bark,lod,&offshoot);
                if(mature && (lod==0 || j%2==0))
                    side_shoot(m,bud,end,foliageSize,scale,-side,tone(lit,1.08f),bark,lod,&offshoot);
            }
        }
        // A second, offset layer of shorter shoots fills the interior of
        // the crown. These are still separate leaves, never a closed hull.
        const int inner=lod==2?1:2;
        for(int j=0;j<inner;j++) {
            const float t=.22f+.30f*j;
            const Vec bud=mix_vec(start,elbow,t+.31f);
            const float a=az+(j%2?-1.f:1.f)*spread(s,.78f,1.34f);
            const float run=scale*spread(s,.61f,.96f);
            const Vec end=vec(bud.x+cosf(a)*run,bud.y+(.12f+.067f*j)*height+spread(s,-.18f,.42f)*run,bud.z+sinf(a)*run);
            if(lod<2)branch(m,bud,end,stem*.36f,.007f,bark,BARK,3);
            twig(m,bud,end,scale*spread(s,.39f,.61f),tone(foliage,spread(s,.80f,1.07f)),bark,2,2,s);
        }
    }
    for(int i=0;i<(lod==2?1:3);i++) {
        const float a=begin+i*2.399963f;
        Vec bud=mix_vec(leader,top,.71f),end=vec(bud.x+cosf(a)*scale*.83f,top.y+scale*.18f,bud.z+sinf(a)*scale*.83f);
        if(lod<2)branch(m,bud,end,radius*.10f,.008f,bark,BARK,3);
        twig(m,bud,end,.39f*scale,tone(foliage,1.12f),bark,2,2,s);
    }
    if(lod==0)for(int i=0;i<4;i++) {
        float a=begin+i*1.57f,length=spread(s,.47f,1.13f)*scale;
        branch(m,plus(p,vec(0,1,0),.22f),vec(p.x+cosf(a)*length,p.y-.06f,p.z+sinf(a)*length),
            radius*.54f,.020f,bark,BARK,4);
    }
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
static void undergrowth(Mesh *m,Vec p,float height,uint32_t *seed) {
    const Color stem=rgb(89,79,63);
    const Color palettes[]={ {66,105,51},{87,124,58},{102,138,61},{54,90,49} };
    const Color greens=tone(palettes[random32(seed)%4],spread(seed,.80f,1.08f));
    float angle=spread(seed,0,tau);
    Vec high=vec(p.x+cosf(angle)*height*.17f,p.y+height,p.z+sinf(angle)*height*.17f);
    branch(m,p,high,.014f+height*.009f,.004f,stem,BARK,3);
    for(int i=0;i<8;i++) {
        float a=angle+i*2.399963f;
        const Vec out=vec(cosf(a),0,sinf(a)),tangent=vec(-out.z,0,out.x);
        const Vec bud=mix_vec(p,high,spread(seed,.21f,.78f));
        const Vec elbow=plus(plus(bud,out,height*spread(seed,.24f,.54f)),vec(0,1,0),height*spread(seed,.04f,.23f));
        const Vec end=plus(plus(elbow,out,height*spread(seed,.22f,.43f)),vec(0,1,0),height*spread(seed,.03f,.20f));
        branch(m,bud,elbow,.009f,.005f,stem,BARK,3);
        twig(m,elbow,end,spread(seed,.13f,.21f)*clampf(height,.8f,1.24f),greens,stem,1,3,seed);
        for(int j=0;j<2;j++) {
            const float sign=j==0?-1.f:1.f;
            const Vec leafbase=mix_vec(elbow,end,spread(seed,.12f,.45f));
            Vec tip=plus(plus(leafbase,tangent,sign*height*spread(seed,.16f,.44f)),out,height*.22f);
            tip.y+=height*spread(seed,-.05f,.21f);
            twig(m,leafbase,tip,spread(seed,.12f,.21f),tone(greens,spread(seed,.82f,1.15f)),stem,1,2,seed);
        }
    }
}
static void low_canopy(Mesh *m,Vec p,Vec along,Vec inward,float trail_y,uint32_t *seed) {
    const Color bark=rgb(108,95,73),green=rgb(83,118,46);
    const float height=spread(seed,3.1f,5.6f),crowd=fmaxf(p.y+height,trail_y+2.82f);
    const Vec fork=vec(p.x+along.x*.36f,p.y+height*.45f,p.z+along.z*.36f);
    Vec top=plus(plus(p,inward,spread(seed,.54f,1.32f)),along,spread(seed,-.7f,.7f));
    top.y=crowd+spread(seed,.22f,.68f);
    const Vec neck=mix_vec(fork,top,.62f);
    const float radius=spread(seed,.054f,.175f);
    branch(m,p,fork,radius,radius*.75f,bark,BARK,5);
    branch(m,fork,neck,radius*.75f,radius*.53f,bark,BARK,5);
    branch(m,neck,top,radius*.53f,.012f,bark,BARK,4);
    for(int limb=0;limb<5;limb++) {
        const Vec base=mix_vec(neck,top,(limb+.2f)/5.f);
        const float reach=spread(seed,1.6f,3.2f),offset=spread(seed,-1.7f,1.7f);
        Vec crown=plus(plus(base,inward,reach),along,offset);
        crown.y=fmaxf(trail_y+2.48f,base.y+spread(seed,-.48f,.58f));
        Vec elbow=plus(mix_vec(base,crown,.46f),vec(0,1,0),spread(seed,.09f,.36f));
        branch(m,base,elbow,radius*.26f,.015f,bark,BARK,4);
        branch(m,elbow,crown,.015f,.004f,bark,BARK,3);
        for(int i=0;i<7;i++) {
            const Vec bud=mix_vec(elbow,crown,.13f+(float)i*.13f);
            const float side=i%2?1.f:-1.f;
            Vec tip=plus(plus(bud,along,side*spread(seed,.39f,1.10f)),inward,spread(seed,.19f,.64f));
            tip.y+=spread(seed,-.27f,.40f);
            Color leaves=tone(green,spread(seed,.75f,1.18f));
            twig(m,bud,tip,spread(seed,.22f,.32f),leaves,bark,1,3,seed);
            side_shoot(m,bud,tip,spread(seed,.20f,.30f),.65f,(int)-side,leaves,bark,1,seed);
        }
    }
}
static Vertex ground(const Valley *v,float x,float z,int close) {
    float y=valley_height(v,x,z),e=close?.7f:17.f;
    float hx=(valley_height(v,x+e,z)-valley_height(v,x-e,z))/(2*e);
    float hz=(valley_height(v,x,z+e)-valley_height(v,x,z-e))/(2*e);
    float trail=0,woods=0;
    if(close) {
        float d;Waypoint p=valley_project(v,x,z,&d);
        woods=woods_at(p.metre,d);
        trail=1-clampf((d-p.width*(.42f-.23f*woods))/(1.55f-.07f*woods),0,1);
    }
    return vertex(vec(x,y,z),unit(vec(-hx,1,-hz)),rgb(255,255,(int)lroundf(255.f*woods)),EARTH,trail);
}
static void ground_tile(Mesh *m,const Valley *v,float x,float z,int close) {
    unsigned cache[33][33];
    float step=close?1.f:32.f;
    for (int j=0;j<=32;++j)for(int i=0;i<=32;++i)cache[j][i]=push(m,ground(v,x+i*step,z+j*step,close));
    for(int j=0;j<32;j++)for(int i=0;i<32;i++) {
        float px=x+i*step+.5f,pz=z+j*step+.5f;
        if(!close && valley_walkable(v,px,pz))continue;
        unsigned a=cache[j][i],b=cache[j][i+1],c=cache[j+1][i],d=cache[j+1][i+1];
        face(m,a,c,b);face(m,d,b,c);
    }
}
static void greenery(Mesh *m,const Valley *v,float x,float z,uint32_t seed) {
    for(int i=0;i<84;i++) {
        float px=x+spread(&seed,.15f,31.85f),pz=z+spread(&seed,.15f,31.85f),d;
        const Waypoint p=valley_project(v,px,pz,&d);
        Vec q=vec(px,valley_height(v,px,pz),pz);
        float woods=woods_at(p.metre,d);
        if(i<20 && d>3.8f-woods*1.21f && random01(&seed)<.75f) {
            int dry=1;
            for(unsigned c=0;c<v->creek_count;c+=2)
                if(hypotf(px-v->creek[c].x,pz-v->creek[c].z)<5.f) {dry=0;break;}
            if(dry) {
                float scale=spread(&seed,.62f,1.32f);
                // Placement and geometry use independent RNG sequences.
                uint32_t plant=random32(&seed);
                tree(m,q,scale,d<17.f?0:d<45.f?1:2,vec(0,0,0),0,&plant);
            }
        } else if(woods>.57f && i>=20 && i<72 && d>1.f && d<8.5f) {
            float h=spread(&seed,.36f,1.58f)*(i%5==0?1.50f:1.f);
            undergrowth(m,q,h,&seed);
        } else if(woods>.67f && d<1.22f && d>.28f && i%3==0) {
            const float size=spread(&seed,.06f,.20f);
            rock(m,q,size,size*.51f,&seed);
        } else if(i>55 && d>p.width*.8f && d<30.f) {
            tuft(m,q,spread(&seed,.18f,.68f),&seed);
            if(i%7==0)for(int t=0;t<4;t++) {
                float a=t*2.40f+spread(&seed,-.5f,.5f),reach=spread(&seed,.25f,.59f);
                const Vec tip=vec(q.x+cosf(a)*reach,q.y+spread(&seed,.31f,.72f),q.z+sinf(a)*reach);
                twig(m,q,tip,.24f,rgb(90,123,56),rgb(91,77,47),1,3,&seed);
            }
        } else if(i%3==0 && d>p.width*.6f && d<27.f) {
            const float size=spread(&seed,.16f,1.25f);
            rock(m,q,size,size*.52f,&seed);
        }
    }
}
static void trail_detail(Mesh *m,const Valley *v,float x,float z) {
    static const float landmarks[]={109.f,145.f,164.f,205.f,244.f,289.f,331.f,353.f};
    for(unsigned i=0;i<sizeof landmarks/sizeof *landmarks;i++) {
        float s=landmarks[i];
        Waypoint p=valley_at(v,s),a=valley_at(v,s-2.f),b=valley_at(v,s+2.f);
        Vec side=unit(vec(b.z-a.z,0,a.x-b.x));
        const float sign=i%3==0?-1.f:1.f;
        Vec treefoot=plus(vec(p.x,0,p.z),side,sign*(1.64f+.34f*(i%3)));
        if(treefoot.x<x || treefoot.x>=x+32 || treefoot.z<z || treefoot.z>=z+32)continue;
        treefoot.y=valley_height(v,treefoot.x,treefoot.z);
        uint32_t seed=0x6c90bb4du+(uint32_t)i*5072813u;
        const Vec lean=plus(vec(0,0,0),side,-sign*spread(&seed,.86f,1.84f));
        tree(m,treefoot,spread(&seed,.94f,1.13f),0,lean,1,&seed);
        // Exposed, curved roots emerging from the uphill edge and retreating
        // into the narrow worn tread rather than sitting on top of a lawn.
        Vec last=treefoot;
        const Vec heading=unit(vec(b.x-a.x,0,b.z-a.z));
        for(unsigned j=1;j<=5;j++) {
            const float t=j*.2f;
            Vec root=plus(plus(treefoot,side,-sign*(t*2.40f)),heading,.73f*t+.18f*sinf(t*7.f));
            root.y=valley_height(v,root.x,root.z)+.045f+.025f*sinf(t*5.f);
            branch(m,last,root,.119f*(1.12f-t),.108f*(1.03f-t),rgb(86,69,51),BARK,5);
            last=root;
        }
    }
    for(unsigned i=0;i<46;i++) {
        const float s=96.f+i*5.83f;
        const Waypoint p=valley_at(v,s),a=valley_at(v,s-1.5f),b=valley_at(v,s+1.5f);
        const Vec along=unit(vec(b.x-a.x,0,b.z-a.z)),side=vec(along.z,0,-along.x);
        for(int sign=-1;sign<=1;sign+=2) {
            uint32_t rng=0xab3f1871u+i*131813u+(uint32_t)(sign+1)*427091u;
            // Alternate open spots with overlapping low branches rather than
            // making every stretch a uniform arch.
            if(random01(&rng)<(i%8==0?.76f:.26f))continue;
            Vec root=plus(plus(vec(p.x,0,p.z),side,sign*spread(&rng,2.4f,4.4f)),along,spread(&rng,-1.8f,1.8f));
            if(root.x<x || root.x>=x+32 || root.z<z || root.z>=z+32)continue;
            root.y=valley_height(v,root.x,root.z);
            low_canopy(m,root,along,plus(vec(0,0,0),side,-sign),p.y,&rng);
        }
    }
    for(unsigned i=0;i<147;i++) {
        const float s=91.f+i*1.88f;
        Waypoint p=valley_at(v,s),a=valley_at(v,s-1.f),b=valley_at(v,s+1.f);
        Vec side=unit(vec(b.z-a.z,0,a.x-b.x));
        for(int j=0;j<3;j++) {
            uint32_t seed=0x841c0b2du+i*61881413u+(uint32_t)j*5846753u;
            Vec q=plus(vec(p.x,0,p.z),side,spread(&seed,-1.45f,1.45f));
            if(q.x<x || q.x>=x+32 || q.z<z || q.z>=z+32)continue;
            q.y=valley_height(v,q.x,q.z)+.02f;
            const float size=spread(&seed,.046f,j==0?.39f:.18f);
            rock(m,q,size,size*spread(&seed,.37f,.72f),&seed);
        }
        // Narrow, uneven thickets hug the footpath. Leave alternating gaps
        // so the old trunks and roots stay visible close to the walker.
        for(int sideSign=-1;sideSign<=1;sideSign+=2) {
            uint32_t shoots=0x9051297bu+i*3376349u+(uint32_t)(sideSign+1)*5939521u;
            float cover=random01(&shoots);
            if(cover<.19f || (i%13<2 && sideSign<0))continue;
            const Vec heading=unit(vec(b.x-a.x,0,b.z-a.z));
            Vec q=plus(plus(vec(p.x,0,p.z),side,sideSign*spread(&shoots,1.4f,2.8f)),heading,spread(&shoots,-.68f,.68f));
            if(q.x<x || q.x>=x+32 || q.z<z || q.z>=z+32)continue;
            q.y=valley_height(v,q.x,q.z);
            float h=spread(&shoots,.52f,1.32f)*(cover>.86f?1.34f:1.f);
            undergrowth(m,q,h,&shoots);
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
}
static void creek_stones(Mesh *m,const Valley *v) {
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
static void bounds(Mesh *mesh,Span *s,unsigned first) {
    if(first>=mesh->used)return;
    Vec low=mesh->vertices[first].pos,high=low;
    for(unsigned i=first+1;i<mesh->used;i++) {
        const Vec p=mesh->vertices[i].pos;
        low=vec(fminf(low.x,p.x),fminf(low.y,p.y),fminf(low.z,p.z));
        high=vec(fmaxf(high.x,p.x),fmaxf(high.y,p.y),fmaxf(high.z,p.z));
    }
    s->center=mix_vec(low,high,.5f);
    s->half=plus(vec(0,0,0),plus(high,low,-1),.5f);
}
int mesh_build(Mesh *m,const Valley *v) {
    m->sky=(Span){.first=m->index_count,.count=3};
    flat(m,vec(-1,-1,0),vec(3,-1,0),vec(-1,3,0),rgb(255,255,255),SKY,0);
    m->far.first=m->index_count;
    const Height *f=&v->far;
    for(unsigned j=0;j+32<f->h;j+=32) for(unsigned i=0;i+32<f->w;i+=32) {
        ground_tile(m,v,f->x+i*32.f,f->z+j*32.f,0);
    }
    m->far.count=m->index_count-m->far.first;
    const Height *n=&v->near;
    for(unsigned j=0;j+32<n->h;j+=32) for(unsigned i=0;i+32<n->w;i+=32) {
        if(m->near_count>=TILE_LIMIT){m->failed=1;break;}
        const float x=n->x+(float)i,z=n->z+(float)j;
        Span *s=&m->near[m->near_count++];
        const unsigned first=m->used;
        *s=(Span){.first=m->index_count};
        ground_tile(m,v,x,z,1);
        greenery(m,v,x,z,i*2340727u+j*271801u+6u);
        trail_detail(m,v,x,z);
        s->count=m->index_count-s->first;
        bounds(m,s,first);
    }
    m->props.first=m->index_count;
    gate(m,v,6.f,0);
    creek_stones(m,v);
    m->props.count=m->index_count-m->props.first;
    m->water.first=m->index_count;
    water(m,v);
    m->water.count=m->index_count-m->water.first;
    return !m->failed;
}
static float on_fire_slope(float mark) {
    return clampf((mark-2880.f)/390.f,0,1)*(1.f-clampf((mark-3845.f)/255.f,0,1));
}
static Vertex extension_vertex(const Valley *v,float x,float z,float mark) {
    float d;
    const Waypoint p=valley_project_near(v,x,z,mark,123.f,&d);
    const float y=valley_height(v,x,z);
    const float dx=valley_height(v,x+.7f,z)-valley_height(v,x-.7f,z);
    const float dz=valley_height(v,x,z+.7f)-valley_height(v,x,z-.7f);
    const float shade=(1.f-on_fire_slope(p.metre))*(1.f-clampf((d-42.f)/26.f,0,1));
    const float trail=1.f-clampf((d-p.width*.30f)/1.63f,0,1);
    return vertex(vec(x,y,z),unit(vec(-dx,1.4f,-dz)),rgb(255,123,(int)lroundf(shade*255.f)),EARTH,trail);
}
int mesh_extension_ground(Mesh *m,const Valley *v) {
    // Fine terrain is always present independently of the nearby decor
    // cache. Each contiguous group stays small on the SDL guest wire.
    for(unsigned i=0;i<v->extension_count;i++) {
        const TrailTile *t=&v->extension[i];
        const float x=t->x*32.f,z=t->z*32.f;
        unsigned cache[17][17];
        const unsigned first=m->used;
        const unsigned ci=m->index_count;
        for(int j=0;j<=16;j++)for(int k=0;k<=16;k++)
            cache[j][k]=push(m,extension_vertex(v,x+k*2.f,z+j*2.f,t->mark));
        for(int j=0;j<16;j++)for(int k=0;k<16;k++) {
            const unsigned a=cache[j][k],b=cache[j][k+1],c=cache[j+1][k],d=cache[j+1][k+1];
            face(m,a,c,b);face(m,d,b,c);
        }
        // Every four tiles share an upload. Include all fine terrain in the
        // drawn world even past the vegetation's residency window.
        if(i%4==0) {
            if(m->near_count>=TILE_LIMIT)return 0;
            m->near[m->near_count++]=(Span){.first=ci,.count=m->index_count-ci};
            bounds(m,&m->near[m->near_count-1],first);
        } else {
            Span *s=&m->near[m->near_count-1],b={0};
            bounds(m,&b,first);
            const Vec smin=plus(s->center,s->half,-1),smax=plus(s->center,s->half,1);
            const Vec bmin=plus(b.center,b.half,-1),bmax=plus(b.center,b.half,1);
            const Vec lo=vec(fminf(smin.x,bmin.x),fminf(smin.y,bmin.y),fminf(smin.z,bmin.z));
            const Vec hi=vec(fmaxf(smax.x,bmax.x),fmaxf(smax.y,bmax.y),fmaxf(smax.z,bmax.z));
            s->center=mix_vec(lo,hi,.5f);s->half=plus(vec(0,0,0),plus(hi,lo,-1),.5f);
            s->count=m->index_count-s->first;
        }
    }
    m->props.first=m->index_count;
    gate(m,v,TRAIL_FIRE_METRE,0);gate(m,v,TRAIL_CAMP_METRE-1.5f,1);
    const Waypoint site=valley_at(v,TRAIL_CAMP_METRE),a=valley_at(v,TRAIL_CAMP_METRE-6.f);
    const Vec along=unit(vec(site.x-a.x,0,site.z-a.z)),side=vec(along.z,0,-along.x);
    const Vec end=vec(site.x,site.y,site.z);
    uint32_t seed=189021u;
    for(int j=0;j<2;j++) {
        Vec l=plus(plus(end,side,4.3f+j*2.4f),along,-3.2f+j*2.05f);
        Vec r=plus(plus(l,along,3.3f+j*.78f),side,-1.48f+j*.35f);
        l.y=valley_height(v,l.x,l.z)+.21f;r.y=valley_height(v,r.x,r.z)+.16f;
        branch(m,l,r,.26f-j*.07f,.17f-j*.04f,rgb(102,83,61),BARK,8);
        Vec endNormal=unit(plus(l,r,-1)),axis=unit(cross(endNormal,vec(0,1,0)));
        Vec up=cross(endNormal,axis);
        for(int k=0;k<8;k++) {
            const float ra=k*tau/8,rb=(k+1)*tau/8;
            const float radius=.24f-j*.066f;
            flat(m,l,plus(plus(l,axis,cosf(ra)*radius),up,sinf(ra)*radius),
                plus(plus(l,axis,cosf(rb)*radius),up,sinf(rb)*radius),rgb(153,121,74),WOOD,0);
        }
    }
    for(int i=0;i<23;i++) {
        const float az=i*2.399963f,r=spread(&seed,3.f,15.f);
        Vec p=plus(end,vec(cosf(az),0,sinf(az)),r);
        float d;valley_project_near(v,p.x,p.z,site.metre,37.f,&d);
        if(d<2.15f)continue;
        p.y=valley_height(v,p.x,p.z);
        rock(m,p,spread(&seed,.17f,.60f),spread(&seed,.12f,.28f),&seed);
    }
    m->props.count=m->index_count-m->props.first;
    return !m->failed;
}
int mesh_extension_plants(Mesh *m,const Valley *v,const TrailTile *t) {
    uint32_t seed=0xaf8cb389u+(uint32_t)t->x*1031371u+(uint32_t)t->z*1364493u;
    const float x=t->x*32.f,z=t->z*32.f;
    const float grass=on_fire_slope(t->mark);
    const Waypoint camp=valley_at(v,TRAIL_CAMP_METRE);
    for(int i=0;i<103;i++) {
        Vec p=vec(x+spread(&seed,.1f,31.9f),0,z+spread(&seed,.1f,31.9f));
        float d;const Waypoint trail=valley_project_near(v,p.x,p.z,t->mark,120.f,&d);
        const float enddist=hypotf(p.x-camp.x,p.z-camp.z);
        const int clearing=enddist<11.f;
        p.y=valley_height(v,p.x,p.z);
        uint32_t rng=random32(&seed);
        if(i<17&&!clearing&&d>2.4f && random01(&seed)>grass*.87f) {
            const float size=spread(&rng,.60f,1.32f);
            tree(m,p,size,d<13.f?1:2,vec(0,0,0),0,&rng);
        } else if(i<57&&d>1.2f&&d<17.f&&!clearing &&
                  random01(&rng)>.40f+grass*.35f) {
            undergrowth(m,p,spread(&rng,.32f,.84f),&rng);
        } else if(i>22&&d>1.25f && (grass>.5f||i%3==0)) {
            tuft(m,p,spread(&rng,.23f,.62f)*(grass>.6f?1.3f:1.f),&rng);
        } else if(d<21.f&&d>.28f&&(i%7==0||d<1.2f)) {
            float r=spread(&rng,.09f,d<2.f?.27f:.97f);
            rock(m,p,r,r*.49f,&rng);
        }
        if(i%33==0&&trail.metre<TRAIL_FIRE_METRE-550.f&&d>2.5f&&d<6.f&&!clearing) {
            const Waypoint before=valley_at(v,trail.metre-3.f),after=valley_at(v,trail.metre+3.f);
            const Vec along=unit(vec(after.x-before.x,0,after.z-before.z));
            const Vec inward=unit(vec(trail.x-p.x,0,trail.z-p.z));
            low_canopy(m,p,along,inward,trail.y,&rng);
        }
    }
    m->props=(Span){.first=0,.count=m->index_count};
    bounds(m,&m->props,0);
    return !m->failed;
}
void mesh_free(Mesh *m) {free(m->vertices);free(m->indices);memset(m,0,sizeof *m);}

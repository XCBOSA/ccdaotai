#include "valley.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { EARTH=0,STONE=1,BARK=2,LEAVES=3,WATER=4,SKY=5,GRASS=6,WOOD=7,MARK=8,
    ALPINE=9,TINTED_STONE=10,LAKE_WATER=12,RIDGE_STONE=15,FIR_NEEDLE=16,CASCADE=17,TUNNEL_STONE=18,RIVER=19 };
enum { VERTEX_LIMIT=2920000, INDEX_LIMIT=7500000 };
static const float tau=6.28318530718f;
typedef struct { unsigned char r,g,b; } Color;
enum { PLANT_TREES, PLANT_FIRS, PLANT_SHRUBS, PLANT_GRASSES, PLANT_FERNS, PLANT_KINDS,
       PLANT_VARIANTS=4, PLANT_LEVELS=4 };
static void plant(Mesh *m,int kind,Vec position,float scale,int lod,uint32_t *seed);
static float scree_blend(float low,float high,float value);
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
static int reserve_vertices(Mesh *m,unsigned needed) {
    if(m->failed||needed>VERTEX_LIMIT){m->failed=1;return 0;}
    if(needed>m->allocated) {
        unsigned n=m->allocated ? m->allocated*2 : 32768;
        while(n<needed)n*=2;
        if(n>VERTEX_LIMIT)n=VERTEX_LIMIT;
        void *p=realloc(m->vertices,n*sizeof(Vertex));
        if(!p){m->failed=1;return 0;}
        m->vertices=(Vertex *)p;m->allocated=n;
    }
    return 1;
}
static unsigned push(Mesh *m,Vertex v) {
    if(!reserve_vertices(m,m->used+1))return 0;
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
    if(kind==EARTH||kind==ALPINE)c.r=(unsigned char)lroundf(clampf(detail,0,1)*255.f);
    if(kind==WATER||kind==RIVER)c.r=(unsigned char)lroundf(clampf(detail*.5f+.5f,0,1)*255.f);
    return (Vertex){v,{c.r,c.g,c.b,(unsigned char)kind},{x,z}};
}
static int reserve_indices(Mesh *m,unsigned needed) {
    if(m->failed||needed>INDEX_LIMIT){m->failed=1;return 0;}
    if(needed>m->index_capacity) {
        unsigned n=m->index_capacity ? m->index_capacity*2 : 65536;
        while(n<needed)n*=2;
        if(n>INDEX_LIMIT)n=INDEX_LIMIT;
        void *p=realloc(m->indices,n*sizeof(uint32_t));
        if(!p){m->failed=1;return 0;}
        m->indices=(uint32_t *)p;m->index_capacity=n;
    }
    return 1;
}
static void face(Mesh *m,unsigned a,unsigned b,unsigned c) {
    if(!reserve_indices(m,m->index_count+3))return;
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
    if(detail<=0) {
        unsigned a=push(m,vertex(root,n,tone(c,.77f),LEAVES,0));
        unsigned b=push(m,vertex(plus(belly,across,-w),n,c,LEAVES,0));
        unsigned h=push(m,vertex(tip,n,tone(c,1.06f),LEAVES,0));
        unsigned k=push(m,vertex(plus(belly,across,w*.92f),n,c,LEAVES,0));
        face(m,a,b,h);face(m,a,h,k);return;
    }
    const unsigned rows=detail==2?5:3;
    unsigned left=0,right=0,mid=push(m,vertex(root,n,tone(c,.79f),LEAVES,0));
    for(unsigned k=1;k<=rows;k++) {
        const float t=k/(rows+1.f),edge=sinf(3.14159265f*powf(t,.91f))*(k%2?.91f:1.f);
        const Vec center=plus(plus(root,d,size*t),n,size*(.11f*sinf(t*3.14f)-.10f*t*t));
        const Vec ribs=unit(plus(n,across,.20f));
        const unsigned a=push(m,vertex(plus(plus(center,across,-w*edge),n,-size*.065f),ribs,tone(c,.85f+.08f*t),LEAVES,0));
        const unsigned b=push(m,vertex(plus(plus(center,across,w*edge*.91f),n,-size*.077f),unit(plus(n,across,-.28f)),tone(c,.98f+.14f*t),LEAVES,0));
        const unsigned q=push(m,vertex(center,n,tone(c,1.12f-.06f*t),LEAVES,0));
        if(k==1){face(m,mid,a,q);face(m,mid,q,b);}
        else {face(m,left,a,mid);face(m,a,q,mid);face(m,mid,q,right);face(m,q,b,right);}
        left=a;right=b;mid=q;
    }
    const unsigned end=push(m,vertex(tip,n,tone(c,1.06f),LEAVES,0));
    face(m,left,end,mid);face(m,mid,end,right);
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
        lamina(m,root,leaf_dir,length,spread(s,.22f,.36f),tone(tint,spread(s,.79f,1.23f)),lod==0?2:lod==1?1:0,s);
    }
    lamina(m,plus(a,step,.90f),toward,leaf*.91f,.31f,tint,lod==0?2:lod==1?1:0,s);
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
// Many individual leaves on overlapping off-axis shoots, not solid crown
// shells. Keep the same lobe positions at each LOD; thin within the lobes.
static void leaf_lobe(Mesh *m,Vec p,float radius,float height,float leaf,Color c,
                      int lod,uint32_t seed) {
    const unsigned leaves[]={100,64,25,12};
    const float screen_coverage[]={1.f,1.29f,1.78f,2.22f};
    const float phase=spread(&seed,0,tau);
    for(unsigned i=0;i<leaves[lod];i++) {
        uint32_t rng=seed+(i+1)*0x9e3779b9u;
        const float a=phase+i*2.399963f,r=radius*sqrtf(spread(&rng,.05f,1.f));
        const float x=cosf(a),z=sinf(a),dy=spread(&rng,-1,1);
        Vec bud=vec(p.x+x*r,p.y+dy*height*(.72f+.28f*(1.f-r/radius)),p.z+z*r);
        const float turn=a+spread(&rng,-1.8f,1.8f);
        const Vec dir=vec(cosf(turn),spread(&rng,-.54f,.62f),sinf(turn));
        const float length=leaf*spread(&rng,.69f,1.31f)*screen_coverage[lod];
        const Color tint=tone(c,spread(&rng,.76f,1.18f)*(.94f+dy*.15f));
        lamina(m,bud,dir,length,spread(&rng,.24f,.40f),tint,lod==0&&i%12==0?1:0,&rng);
    }
}
static void tree(Mesh *m,Vec p,float scale,int lod,Vec lean,int landmark,uint32_t *s) {
    // Open-grown oak-like crowns and narrower upright broadleaf forms.
    float form=random01(s);
    int slim=!landmark && form<.22f, mature=landmark || form>.57f;
    float height=scale*spread(s,7.9f,12.7f)*(slim?1.15f:1.f),bow=spread(s,-.56f,.56f);
    float bent=spread(s,-.63f,.63f),first=mature?spread(s,.26f,.36f):spread(s,.33f,.44f);
    const int shape=(int)(random32(s)%4);
    const Color palette[]={ {74,115,38},{63,105,45},{94,124,39},{69,110,53} };
    const Color foliage=palette[shape];
    const Color bark=tone(slim?rgb(123,112,92):rgb(88,73,56),spread(s,.82f,1.15f));
    Vec fork=plus(vec(p.x+bow*.6f,p.y+height*first,p.z+bent*.4f),lean,.32f);
    Vec leader=plus(vec(p.x+bow,p.y+height*.77f,p.z+bent),lean,-.56f);
    Vec top=plus(vec(p.x+bow*1.36f,p.y+height,p.z+bent*.78f),lean,.79f);
    const float radius=scale*(slim?spread(s,.075f,.15f):mature?spread(s,.29f,.55f):spread(s,.16f,.29f));
    uint32_t grooves=*s^0x8393ad27u;
    bole(m,p,fork,leader,top,radius,bark,lod==0?8:5,&grooves);
    const float begin=spread(s,0,tau);
    const uint32_t crown_seed=random32(s);
    for(int i=0;i<9;i++) {
        // Preserve the trunk and the main branch attachments when a tile
        // switches levels. Thin the same crown instead of rolling a new tree.
        uint32_t branch_rng=crown_seed^(0x94D049BBu*(unsigned)(i+1));
        uint32_t *s=&branch_rng;
        const float q=(float)i/8.f;
        float az=begin+i*2.399963f+spread(s,-.31f,.31f),turn=spread(s,-.56f,.56f);
        float width=scale*spread(s,2.65f,4.5f)*(1.f-.44f*q*q)*(slim?.77f:mature?1.23f:1.f);
        Vec start=q<.8f?mix_vec(fork,leader,q/.8f):mix_vec(leader,top,(q-.8f)*2.5f*.7f);
        Vec elbow=vec(start.x+cosf(az)*width*.47f,start.y+height*spread(s,.037f,.141f),start.z+sinf(az)*width*.47f);
        Vec tips=vec(start.x+width*cosf(az+turn*.4f),start.y+height*spread(s,.12f,.22f),start.z+width*sinf(az+turn*.4f));
        const float stem=radius*(.43f-.28f*q)*spread(s,.75f,1.18f);
        branch(m,start,elbow,stem,stem*.61f,bark,BARK,lod==0?5:4);
        branch(m,elbow,tips,stem*.61f,.009f,bark,BARK,lod==0?5:3);
        const uint32_t spray_seed=random32(s);
        for(int j=0;j<4;j++) {
            uint32_t shoot_rng=spray_seed^(0xA24BAED5u*(unsigned)(j+1));
            uint32_t *s=&shoot_rng;
            const Vec bud=j==0?mix_vec(start,elbow,.82f):mix_vec(elbow,tips,j/3.f);
            const float a=az+(j%2?1.f:-1.f)*spread(s,.60f,1.38f);
            const float run=scale*spread(s,.61f,1.30f);
            const Vec end=vec(bud.x+run*cosf(a),bud.y+run*spread(s,-.23f,.66f),bud.z+run*sinf(a));
            if(lod<2)branch(m,bud,end,stem*.21f,.005f,bark,BARK,3);
            leaf_lobe(m,end,scale*spread(s,.70f,1.21f)*(slim?.75f:1.f),
                scale*spread(s,.37f,.80f),scale*spread(s,.25f,.37f),
                tone(foliage,spread(s,.80f,1.16f)),lod,*s);
        }
    }
    for(int i=0;i<3;i++) {
        const float a=begin+i*2.399963f;
        Vec bud=mix_vec(leader,top,.71f),end=vec(bud.x+cosf(a)*scale*.83f,top.y+scale*.32f,bud.z+sinf(a)*scale*.83f);
        if(lod<2)branch(m,bud,end,radius*.10f,.008f,bark,BARK,3);
        leaf_lobe(m,end,.89f*scale,.64f*scale,.32f*scale,tone(foliage,1.09f),lod,*s+(unsigned)i*7779);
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
static void meadow_grass(Mesh *m,Vec p,float scale,int lod,uint32_t *seed) {
    const int counts[]={11,8,6,4};
    const float angle=spread(seed,0,tau);
    const Color greens[]={ {63,115,31},{79,128,38},{95,139,49},{106,145,53} };
    const Color green=greens[random32(seed)%4];
    for(int i=0;i<counts[lod];i++){
        const float a=angle+i*2.399963f+spread(seed,-.45f,.45f);
        const float x=cosf(a),z=sinf(a),radius=scale*spread(seed,.04f,.42f);
        const float h=scale*spread(seed,.14f,.47f)*(i%4==0?1.25f:1);
        const float w=scale*spread(seed,.016f,.038f)*(1+.12f*lod);
        const Vec base=vec(p.x+x*radius,p.y-.045f,p.z+z*radius);
        const Vec side=vec(-z,0,x),n=vec(.38f*x,.92f,.38f*z);
        const Vec mid=vec(base.x+x*h*.29f,base.y+h*.56f,base.z+z*h*.29f);
        const Vec tip=vec(base.x+x*h*.68f,base.y+h,base.z+z*h*.68f);
        const Color shade=tone(green,spread(seed,.81f,1.11f));
        const unsigned l=push(m,vertex(plus(base,side,-w),n,tone(shade,.66f),GRASS,0));
        const unsigned r=push(m,vertex(plus(base,side,w),n,tone(shade,.72f),GRASS,0));
        const unsigned top=push(m,vertex(tip,n,tone(shade,1.13f),GRASS,0));
        if(lod>=2){face(m,l,r,top);continue;}
        const unsigned ml=push(m,vertex(plus(mid,side,-w*.57f),n,shade,GRASS,0));
        const unsigned mr=push(m,vertex(plus(mid,side,w*.57f),n,shade,GRASS,0));
        face(m,l,r,ml);face(m,r,mr,ml);face(m,ml,mr,top);
    }
}
static void fern(Mesh *m,Vec p,float scale,int lod,uint32_t *seed) {
    const float yaw=spread(seed,0,tau);
    const Color greens[]={ {78,126,39},{65,111,42},{96,140,47},{55,107,51} };
    const Color tint=greens[random32(seed)%4];
    const int count=lod==0?7:lod==1?6:5;
    const int pairs=lod==0?8:lod==1?6:4;
    for(int i=0;i<count;i++){
        const float a=yaw+i*2.399963f+spread(seed,-.29f,.29f),reach=scale*spread(seed,.41f,.74f);
        const float h=scale*spread(seed,.29f,.54f);
        const Vec out=vec(cosf(a),0,sinf(a)),side=vec(-out.z,0,out.x);
        Vec previous=p;
        for(int j=0;j<pairs;j++) {
            const float t=.17f+.79f*j/(pairs-1);
            Vec stem=plus(p,out,t*reach);stem.y+=h*(1.43f*t-.54f*t*t);
            const float broad=scale*(.04f+.16f*sinf(t*3.14159f));
            if(lod<2)branch(m,previous,stem,scale*.007f,scale*.004f,tint,GRASS,3);
            for(int sign=-1;sign<=1;sign+=2){
                const Vec d=plus(plus(out,side,sign*1.7f),vec(0,1,0),.20f);
                lamina(m,stem,d,broad,.21f,tone(tint,spread(seed,.77f,1.13f)),0,seed);
            }
            previous=stem;
        }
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
    float (*sample)(const Valley *,float,float)=close?valley_height:valley_far_height;
    float y=sample(v,x,z),e=close?.7f:17.f;
    float hx=(sample(v,x+e,z)-sample(v,x-e,z))/(2*e);
    float hz=(sample(v,x,z+e)-sample(v,x,z-e))/(2*e);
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
        if(!close && valley_has_lower_detail(v,px,pz))continue;
        unsigned a=cache[j][i],b=cache[j][i+1],c=cache[j+1][i],d=cache[j+1][i+1];
        face(m,a,c,b);face(m,d,b,c);
    }
}
static void greenery(Mesh *m,const Valley *v,float x,float z,uint32_t seed,int lod) {
    for(int i=0;i<84;i++) {
        float px=x+spread(&seed,.15f,31.85f),pz=z+spread(&seed,.15f,31.85f),d;
        const Waypoint p=valley_project(v,px,pz,&d);
        Vec q=vec(px,valley_height(v,px,pz),pz);
        if(p.metre<23&&d<14&&d>4.5f)continue;
        float woods=woods_at(p.metre,d);
        if(i<27 && d>3.65f-woods*1.30f && random01(&seed)<.78f) {
            int dry=1;
            for(unsigned c=0;c<v->creek_count;c+=2)
                if(hypotf(px-v->creek[c].x,pz-v->creek[c].z)<5.f) {dry=0;break;}
            if(dry) {
                float scale=spread(&seed,.62f,1.32f);
                // Placement and geometry use independent RNG sequences.
                uint32_t instance=random32(&seed);
                plant(m,PLANT_TREES,q,scale,lod,&instance);
            }
        } else if(woods>.44f && i>=27 && i<75 && d>1.05f && d<16.f) {
            float h=spread(&seed,.36f,1.58f)*(i%5==0?1.50f:1.f);
            uint32_t foliage=random32(&seed);
            if(lod<2)plant(m,PLANT_SHRUBS,q,h,lod,&foliage);else if(lod==2)tuft(m,q,h*.55f,&foliage);
        } else if(woods>.67f && d<1.22f && d>.28f && i%3==0) {
            const float size=spread(&seed,.06f,.20f);
            rock(m,q,size,size*.51f,&seed);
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
static void panel(Mesh *m,Vec a,Vec b,Vec c,Vec d,Color color,int material) {
    flat(m,a,b,c,color,material,0);flat(m,c,b,d,color,material,0);
}
static void block(Mesh *m,Vec at,Vec x,Vec z,float w,float d,float h,Color color,int material) {
    const Vec up=vec(0,h,0);
    Vec a=plus(plus(at,x,-w*.5f),z,-d*.5f),b=plus(a,x,w),c=plus(a,z,d),e=plus(c,x,w);
    Vec aa=plus(a,up,1),bb=plus(b,up,1),cc=plus(c,up,1),ee=plus(e,up,1);
    panel(m,a,aa,b,bb,tone(color,.94f),material);
    panel(m,e,ee,c,cc,tone(color,.79f),material);
    panel(m,b,bb,e,ee,tone(color,.86f),material);
    panel(m,c,cc,a,aa,tone(color,.97f),material);
    panel(m,aa,cc,bb,ee,color,material);
}
static void entry_house(Mesh *m,const Valley *v) {
    const Waypoint a=valley_at(v,0),b=valley_at(v,8);
    const Vec along=unit(vec(b.x-a.x,0,b.z-a.z)),side=vec(-along.z,0,along.x);
    Vec center=plus(plus(vec(a.x,0,a.z),along,6.2f),side,8.2f);
    float low=10000,high=-10000;
    for(int i=-1;i<=1;i+=2)for(int j=-1;j<=1;j+=2){
        const Vec p=plus(plus(center,along,i*3.1f),side,j*2.35f);
        const float y=valley_height(v,p.x,p.z);low=fminf(low,y);high=fmaxf(high,y);
    }
    center.y=low-.12f;
    const float plinth=high-low+.1f;
    block(m,center,along,side,6.25f,4.7f,plinth,rgb(123,122,105),MARK);
    center.y+=plinth;
    block(m,center,along,side,6.2f,4.68f,2.82f,rgb(231,231,215),MARK);
    block(m,plus(center,vec(0,1,0),2.8f),along,side,6.70f,5.10f,.19f,rgb(242,244,229),MARK);
    block(m,plus(center,vec(0,1,0),2.97f),along,side,6.25f,4.68f,.145f,rgb(218,225,209),MARK);
    for(int i=0;i<3;i++){
        Vec frame=plus(plus(center,along,-1.95f+i*1.92f),side,-2.35f);
        frame.y+=i==1?0:.91f;
        const float ht=i==1?2.09f:1.09f;
        block(m,frame,along,side,1.03f,.07f,ht,rgb(73,87,77),MARK);
        Vec pane=plus(plus(frame,side,-.051f),vec(0,1,0),.055f);
        block(m,pane,along,side,.92f,.025f,ht-.11f,i==1?rgb(57,67,60):rgb(90,123,132),MARK);
        block(m,plus(pane,side,-.022f),along,side,.035f,.027f,ht-.10f,rgb(189,194,179),MARK);
    }
    Vec board=plus(plus(vec(a.x,0,a.z),along,1.7f),side,-4.5f);
    board.y=valley_height(v,board.x,board.z);
    for(int j=-1;j<=1;j+=2){
        Vec leg=plus(board,side,j*.96f);
        branch(m,leg,plus(leg,vec(0,1,0),2.14f),.029f,.027f,rgb(215,221,209),MARK,6);
    }
    block(m,plus(board,vec(0,1,0),1.20f),side,along,1.91f,.065f,.90f,rgb(87,66,128),MARK);
    for(int i=0;i<8;i++){
        Vec row=plus(plus(board,along,-.057f),vec(0,1,0),1.34f+i*.079f);
        block(m,row,side,along,i==7?.54f:1.5f-(i%3)*.21f,.012f,.014f,rgb(224,224,201),MARK);
    }
}
static void fir(Mesh *m,Vec root,float h,int lod,uint32_t *s) {
    const float yaw=spread(s,0,tau),thick=h*.027f;
    const Vec trunk=plus(root,vec(.09f,h*.93f,.12f),1);
    branch(m,plus(root,vec(0,1,0),-.3f),trunk,thick,thick*.08f,rgb(103,92,71),BARK,7-lod);
    const int rows=lod<2?12:lod==2?10:7;
    const int fans=lod==3?4:lod==2?5:7;
    const uint32_t seed=random32(s);
    for(int row=0;row<rows;row++){
        const int i=row*11/(rows-1);
        const float t=i/12.f,y=h*(.28f+t*.70f);
        for(int fan=0;fan<fans;fan++){
            const int j=fan*6/(fans-1);
            uint32_t rng=seed^(0x77f12e13u*(unsigned)(i+1))^(0xd89d8a7bu*(unsigned)(j+1));
            Vec base=plus(root,vec(0,1,0),y+spread(&rng,-.32f,.35f));
            const float angle=yaw+i*2.399963f+j*tau/7.f+spread(&rng,-.28f,.28f);
            const Vec direction=vec(cosf(angle),0,sinf(angle)),across=vec(-direction.z,0,direction.x);
            const float reach=h*(1.f-.90f*t)*spread(&rng,.22f,.37f);
            Vec mid=plus(plus(base,direction,reach*.52f),vec(0,1,0),-reach*.16f);
            Vec tip=plus(plus(base,direction,reach),vec(0,1,0),spread(&rng,-.10f,.23f)*reach);
            if(lod<2)branch(m,base,mid,thick*.23f*(1-t),.008f,rgb(96,84,65),BARK,3);
            const int sprays=lod<2?5:lod==2?4:3;
            for(int b=0;b<sprays;b++){
                const float u=.15f+.80f*b/sprays;
                const Vec joint=u<.5f?mix_vec(base,mid,u*2):mix_vec(mid,tip,u*2-1);
                for(int sign=-1;sign<=1;sign+=2){
                    const Vec d=unit(plus(plus(direction,across,sign*spread(&rng,.75f,1.45f)),
                        vec(0,1,0),spread(&rng,-.18f,.42f)));
                    const float length=reach*(.59f-.29f*u);
                    const int needles=lod==0?5:lod==1?4:lod==2?2:1;
                    for(int n=0;n<needles;n++){
                        const float p=(n+.3f)/needles;
                        Vec anchor=plus(joint,d,length*p);
                        const Vec leaf=plus(plus(d,direction,n%2?.56f:-.52f),vec(0,1,0),spread(&rng,-.16f,.48f));
                        const Color c=tone(rgb(55,100,50),spread(&rng,.75f,1.21f)*(.83f+.24f*p));
                        lamina(m,anchor,leaf,length*(.58f-.33f*p)*(1+.23f*lod),
                            .095f+.037f*lod,c,0,&rng);
                    }
                }
            }
        }
    }
}
typedef struct {Vertex *vertices;uint32_t *indices;unsigned count,index_count;} PlantShape;
typedef struct {unsigned r,g,b;} PlantTint;
static PlantTint plant_tint(int kind,Vec root) {
    const PlantTint green={128,128,128};
    if(kind==PLANT_FIRS)return green;
    // A world-fixed pattern makes sunlit slope, damp pockets and red
    // undergrowth read as neighbouring patches, not random leaves or tiles.
    const float exposure=.61f*sinf(root.x*.040f+root.z*.029f)*
        cosf(root.z*.050f-root.x*.016f)+.39f*sinf(root.x*.096f-root.z*.074f);
    if(kind==PLANT_GRASSES)
        return exposure>.39f?(PlantTint){205,139,92}:
            exposure<-.43f?(PlantTint){122,139,119}:green;
    if(exposure>.51f||(kind==PLANT_SHRUBS&&exposure>.27f))
        return exposure>.72f?(PlantTint){312,63,112}:(PlantTint){278,83,97};
    if(exposure>.20f)return (PlantTint){219,140,84};
    if(exposure<-.50f)return (PlantTint){151,135,93};
    return green;
}
static void tint_plant_vertices(Vertex *vertices,unsigned count,PlantTint tint) {
    if(tint.r==128&&tint.g==128&&tint.b==128)return;
    for(unsigned i=0;i<count;i++){
        unsigned char *c=vertices[i].color;
        if(c[3]!=LEAVES&&c[3]!=GRASS)continue;
        const unsigned r=((unsigned)c[0]*tint.r+64)>>7,g=((unsigned)c[1]*tint.g+64)>>7,
            b=((unsigned)c[2]*tint.b+64)>>7;
        c[0]=(unsigned char)(r>255?255:r);c[1]=(unsigned char)(g>255?255:g);c[2]=(unsigned char)(b>255?255:b);
    }
}
static PlantShape plant_shapes[PLANT_KINDS][PLANT_VARIANTS][PLANT_LEVELS];
static int plants_loaded;
static void build_plant(Mesh *m,int kind,Vec root,float scale,int lod,uint32_t *seed) {
    if(kind==PLANT_FIRS)fir(m,root,10.f*scale,lod,seed);
    else if(kind==PLANT_SHRUBS)undergrowth(m,root,scale,seed);
    else if(kind==PLANT_GRASSES)meadow_grass(m,root,scale,lod,seed);
    else if(kind==PLANT_FERNS)fern(m,root,scale,lod,seed);
    else tree(m,root,scale,lod,vec(0,0,0),0,seed);
}
static void plant(Mesh *m,int kind,Vec root,float scale,int lod,uint32_t *seed) {
    const unsigned base=m->used,first=m->index_count;
    if(!plants_loaded){
        build_plant(m,kind,root,scale,lod,seed);
        if(m->used>base)tint_plant_vertices(m->vertices+base,m->used-base,plant_tint(kind,root));
        return;
    }
    const PlantShape *shape=&plant_shapes[kind][random32(seed)%PLANT_VARIANTS][lod];
    if(!reserve_vertices(m,base+shape->count)||!reserve_indices(m,first+shape->index_count))return;
    Vertex *out=m->vertices+base;
    memcpy(out,shape->vertices,shape->count*sizeof *out);
    // A whole plant only needs uniform scale and translation; all expensive
    // blade, twig and normal calculations were done by the asset baker.
    for(unsigned i=0;i<shape->count;i++){
        out[i].pos.x=out[i].pos.x*scale+root.x;
        out[i].pos.y=out[i].pos.y*scale+root.y;
        out[i].pos.z=out[i].pos.z*scale+root.z;
    }
    tint_plant_vertices(out,shape->count,plant_tint(kind,root));
    for(unsigned i=0;i<shape->index_count;i++)m->indices[first+i]=base+shape->indices[i];
    m->used+=shape->count;m->index_count+=shape->index_count;
}
void mesh_free_plant_library(void) {
    for(int k=0;k<PLANT_KINDS;k++)for(int i=0;i<PLANT_VARIANTS;i++)for(int d=0;d<PLANT_LEVELS;d++){
        PlantShape *p=&plant_shapes[k][i][d];
        free(p->vertices);free(p->indices);*p=(PlantShape){0};
    }
    plants_loaded=0;
}
int mesh_load_plant_library(const char *path) {
    if(plants_loaded)return 1;
    FILE *f=fopen(path,"rb");
    const uint32_t endian=1;
    if(!f)return 0;
    unsigned char header[8];
    int ok=*(const uint8_t *)&endian==1 && sizeof(Vertex)==24 &&
        fread(header,1,sizeof header,f)==sizeof header && !memcmp(header,"LWP2",4) &&
        header[4]==PLANT_KINDS && header[5]==PLANT_VARIANTS && header[6]==PLANT_LEVELS && header[7]==24;
    for(int k=0;ok&&k<PLANT_KINDS;k++)for(int i=0;ok&&i<PLANT_VARIANTS;i++)for(int d=0;ok&&d<PLANT_LEVELS;d++){
        PlantShape *p=&plant_shapes[k][i][d];
        uint32_t count[2];
        if(fread(count,sizeof *count,2,f)!=2 || !count[0] || count[0]>19000 ||
            !count[1] || count[1]>85000 || count[1]%3){ok=0;break;}
        p->vertices=(Vertex *)malloc(count[0]*sizeof(Vertex));
        p->indices=(uint32_t *)malloc(count[1]*sizeof(uint32_t));
        ok=p->vertices && p->indices &&
            fread(p->vertices,sizeof(Vertex),count[0],f)==count[0] &&
            fread(p->indices,sizeof(uint32_t),count[1],f)==count[1];
        if(!ok)break;
        for(unsigned j=0;j<count[0]&&ok;j++){
            const Vertex a=p->vertices[j];
            ok=isfinite(a.pos.x)&&isfinite(a.pos.y)&&isfinite(a.pos.z)&&isfinite(a.oct[0])&&isfinite(a.oct[1])
                && fabsf(a.pos.x)<32.f&&fabsf(a.pos.y)<32.f&&fabsf(a.pos.z)<32.f
                && (a.color[3]==BARK||a.color[3]==LEAVES||a.color[3]==GRASS);
        }
        for(unsigned j=0;j<count[1]&&ok;j++)ok=p->indices[j]<count[0];
        p->count=count[0];p->index_count=count[1];
    }
    ok=ok && fgetc(f)==EOF && !ferror(f);fclose(f);
    if(!ok){mesh_free_plant_library();return 0;}
    return (plants_loaded=1);
}
int mesh_bake_plant_library(const char *path) {
    const uint32_t endian=1;
    if(*(const uint8_t *)&endian!=1||sizeof(Vertex)!=24)return 0;
    FILE *f=fopen(path,"wb");
    if(!f)return 0;
    const unsigned char header[]={'L','W','P','2',PLANT_KINDS,PLANT_VARIANTS,PLANT_LEVELS,24};
    int ok=fwrite(header,1,sizeof header,f)==sizeof header;
    Mesh prototype={0};
    for(int k=0;ok&&k<PLANT_KINDS;k++)for(int i=0;ok&&i<PLANT_VARIANTS;i++)for(int d=0;ok&&d<PLANT_LEVELS;d++){
        prototype.used=prototype.index_count=0;
        uint32_t seed=0x63d13b89u+(unsigned)k*25939u+(unsigned)i*67511u;
        build_plant(&prototype,k,vec(0,0,0),1.f,d,&seed);
        const uint32_t count[]={prototype.used,prototype.index_count};
        ok=!prototype.failed && fwrite(count,sizeof *count,2,f)==2 &&
            fwrite(prototype.vertices,sizeof(Vertex),count[0],f)==count[0] &&
            fwrite(prototype.indices,sizeof(uint32_t),count[1],f)==count[1];
    }
    mesh_free(&prototype);
    return fclose(f)==0&&ok;
}
static void camp_water(Mesh *m,CampSite c) {
    const Color clear=rgb(70,131,123);
    const Vec up=vec(0,1,0);
    for(int i=0;i<24;i++){
        const float a=i*tau/24,b=(i+1)*tau/24;
        const float ar=1.20f+.16f*sinf(i*1.16f),br=1.20f+.16f*sinf((i+1)*1.16f);
        const Vec l=plus(c.water,vec(cosf(a),0,sinf(a)),ar),r=plus(c.water,vec(cosf(b),0,sinf(b)),br);
        triangle(m,vertex(c.water,up,clear,WATER,0.f),vertex(r,up,clear,WATER,1.f),vertex(l,up,clear,WATER,1.f));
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
    const Height *n=&v->near;
    for(unsigned j=0;j+32<n->h;j+=32) for(unsigned i=0;i+32<n->w;i+=32) {
        if(m->near_count>=TILE_LIMIT){m->failed=1;break;}
        const float x=n->x+(float)i,z=n->z+(float)j;
        Span *s=&m->near[m->near_count++];
        const unsigned first=m->used;
        *s=(Span){.first=m->index_count};
        ground_tile(m,v,x,z,1);
        trail_detail(m,v,x,z);
        s->count=m->index_count-s->first;
        bounds(m,s,first);
    }
    m->props.first=m->index_count;
    entry_house(m,v);
    creek_stones(m,v);
    m->props.count=m->index_count-m->props.first;
    m->water.first=m->index_count;
    water(m,v);
    camp_water(m,valley_camp(v,0));camp_water(m,valley_camp(v,1));
    m->water.count=m->index_count-m->water.first;
    return !m->failed;
}
static float on_fire_slope(float mark) {
    return clampf((mark-3120.f)/385.f,0,1)*(1.f-clampf((mark-3845.f)/220.f,0,1));
}
static Vertex extension_vertex(const Valley *v,float x,float z,float mark) {
    float d;
    const Waypoint p=valley_project_near(v,x,z,mark,123.f,&d);
    const float y=valley_height(v,x,z);
    const float dx=valley_height(v,x+.7f,z)-valley_height(v,x-.7f,z);
    const float dz=valley_height(v,x,z+.7f)-valley_height(v,x,z-.7f);
    const float meadow=clampf((p.metre-(TRAIL_2900_METRE-110.f))/76.f,0,1);
    const float shade=(1.f-on_fire_slope(p.metre))*(1.f-.77f*meadow)*(1.f-clampf((d-42.f)/26.f,0,1));
    const float trail=1.f-clampf((d-p.width*.30f)/1.63f,0,1);
    return vertex(vec(x,y,z),unit(vec(-dx,1.4f,-dz)),rgb(255,123,(int)lroundf(shade*255.f)),EARTH,trail);
}
static Vertex ridge_surface(const Valley *v,float x,float z,float y,Vec normal,float mark,int detail,
                            unsigned branch_kind,float trail) {
    if(branch_kind)return vertex(vec(x,y,z),normal,rgb(0,123,226),EARTH,trail);
    const float high=clampf((y-1200.f)/440.f,0,1);
    float rocky=clampf((y-1305.f)/1000.f+(1.f-normal.y)*.75f,0,1);
    // Use the same world-space scree field on both sides of a mesh LOD seam.
    rocky=fmaxf(rocky,.97f*valley_scree(v,x,z));
    if(y<1145.f&&x<1800.f)return detail?extension_vertex(v,x,z,mark):ground(v,x,z,0);
    return vertex(vec(x,y,z),normal,rgb(0,(int)lroundf(rocky*255), (int)lroundf((1-high)*255)),ALPINE,trail);
}
static Vertex ridge_vertex(const Valley *v,float x,float z,float mark,int detail,unsigned branch_kind) {
    float (*sample)(const Valley *,float,float)=detail?valley_height:valley_far_height;
    const float e=detail?1.0f:17.f,y=sample(v,x,z);
    const float dx=sample(v,x+e,z)-sample(v,x-e,z),dz=sample(v,x,z+e)-sample(v,x,z-e);
    const Vec normal=unit(vec(-dx,2*e,-dz));
    float d=95,trail=0;
    if(detail){
        const Waypoint p=branch_kind?valley_branch_project(v,branch_kind,x,z,mark,70.f,&d):
            valley_project_near(v,x,z,mark,160.f,&d);
        trail=1.f-clampf((d-p.width*.32f)/2.f,0,1);
    }
    return ridge_surface(v,x,z,y,normal,mark,detail,branch_kind,trail);
}
typedef struct {float x,z,dx,dz,reciprocal,width;} PaintSpan;
enum { PAINT_SPANS=34 };
static unsigned paint_spans(const Valley *v,const UpperTile *tile,float x,float z,PaintSpan out[PAINT_SPANS]) {
    Waypoint previous=tile->branch?valley_branch_at(v,tile->branch,tile->mark-68.f):valley_at(v,tile->mark-68.f);
    unsigned n=0;
    for(unsigned i=1;i<=PAINT_SPANS;i++){
        const float m=tile->mark-68.f+4.f*i;
        const Waypoint next=tile->branch?valley_branch_at(v,tile->branch,m):valley_at(v,m);
        const float dx=next.x-previous.x,dz=next.z-previous.z,d2=dx*dx+dz*dz;
        if(d2>.0001f && fmaxf(previous.x,next.x)>x-6.f&&fminf(previous.x,next.x)<x+38.f&&
           fmaxf(previous.z,next.z)>z-6.f&&fminf(previous.z,next.z)<z+38.f)
            out[n++]=(PaintSpan){previous.x,previous.z,dx,dz,1.f/d2,(previous.width+next.width)*.5f};
        previous=next;
    }
    return n;
}
static float paint_distance(const PaintSpan *spans,unsigned n,float x,float z,float *width){
    float d2=36.f;*width=0;
    for(unsigned i=0;i<n;i++){
        const PaintSpan p=spans[i];
        const float rx=x-p.x,rz=z-p.z,t=clampf((rx*p.dx+rz*p.dz)*p.reciprocal,0,1);
        const float a=rx-p.dx*t,b=rz-p.dz*t,r=a*a+b*b;
        if(r<d2){d2=r;*width=p.width;}
    }
    return d2<36.f?sqrtf(d2):6.f;
}
static float paint_at(const PaintSpan *spans,unsigned n,float x,float z){
    float width;
    const float distance=paint_distance(spans,n,x,z,&width);
    return 1.f-clampf((distance-width*.32f)/2.f,0,1);
}
static float upper_point(const UpperTile *tile,unsigned x,unsigned z){return tile->heights[z*17+x]/16.f;}
static void region_edge(Mesh *m,const Valley *v,float x,float z,int side) {
    const int dx=side<2?0:1,dz=side<2?1:0;
    for(int i=0;i<16;i++){
        const float a=x+2.f*i*dx,b=z+2.f*i*dz,c=a+2.f*dx,d=b+2.f*dz;
        const Vec a1=vec(a,valley_height(v,a,b),b),b1=vec(c,valley_height(v,c,d),d);
        const Vec a0=vec(a,fminf(a1.y,valley_far_height(v,a,b))-.25f,b);
        const Vec b0=vec(c,fminf(b1.y,valley_far_height(v,c,d))-.25f,d);
        const Color tint=rgb(105,105,93);
        flat(m,a1,a0,b1,tint,STONE,0);flat(m,b1,a0,b0,tint,STONE,0);
    }
}
static float tunnel_edge(ValleyTunnel t,Vec p,unsigned edge) {
    const float dx=p.x-t.mouth.x,dz=p.z-t.mouth.z;
    const float along=dx*t.axis.x+dz*t.axis.z,across=-dx*t.axis.z+dz*t.axis.x;
    switch(edge){
        case 0:return along;
        case 1:return t.length-along;
        case 2:return t.half_width+across;
        default:return t.half_width-across;
    }
}
static void tunnel_ground_face(Mesh *m,const Valley *v,float mark,unsigned a,unsigned b,unsigned c) {
    Vec active[12]={m->vertices[a].pos,m->vertices[b].pos,m->vertices[c].pos};
    unsigned count=3;
    // Subtract the tunnel footprint from the terrain triangle, not an
    // entire two-metre cell. Emit each outside band once; all endpoints
    // on the cut use the same interpolated terrain edge.
    for(unsigned side=0;side<4 && count>=3;side++){
        Vec exterior[12],interior[12];unsigned no=0,ni=0;
        for(unsigned i=0;i<count;i++){
            const Vec p=active[i],q=active[(i+1)%count];
            const float a0=tunnel_edge(v->tunnel,p,side),a1=tunnel_edge(v->tunnel,q,side);
            if(a0>=0)interior[ni++]=p;else exterior[no++]=p;
            if((a0>=0)!=(a1>=0)){
                const Vec cut=plus(p,plus(q,p,-1),a0/(a0-a1));
                exterior[no++]=cut;interior[ni++]=cut;
            }
        }
        if(no>=3){
            unsigned ids[12];
            for(unsigned i=0;i<no;i++){
                const Vec p=exterior[i];
                Vertex surface=ridge_vertex(v,p.x,p.z,mark,1,2);
                surface.pos.y=p.y;ids[i]=push(m,surface);
            }
            for(unsigned i=1;i+1<no;i++)face(m,ids[0],ids[i],ids[i+1]);
        }
        for(unsigned i=0;i<ni;i++)active[i]=interior[i];
        count=ni;
    }
}
int mesh_region_strip(Mesh *m,const Valley *v,int rx,int rz,int detail,int strip) {
    const float x0=rx*(float)REGION_SIZE,z0=rz*(float)REGION_SIZE;
    if(x0<v->far.x||z0<v->far.z||x0+REGION_SIZE>v->far.x+(v->far.w-1)*v->far.step||
        z0+REGION_SIZE>v->far.z+(v->far.h-1)*v->far.step||strip<0||strip>=8)return 0;
    if(!strip)m->far_count=0;
    // Independent strips keep every individual command below the host
    // transport ceiling even beside a lake with many contiguous close tiles.
    {
        const unsigned first=m->used,start=m->index_count;
        unsigned grid[5][33];
        for(int j=0;j<=4;j++)for(int i=0;i<=32;i++)
            grid[j][i]=push(m,ridge_vertex(v,x0+i*32.f,z0+(strip*4+j)*32.f,0,0,0));
        for(int j=0;j<4;j++)for(int i=0;i<32;i++){
            const int row=strip*4+j;
            const float x=x0+i*32.f,z=z0+row*32.f;
            if(valley_has_lower_detail(v,x+16,z+16))continue;
            const UpperTile *tile=detail?valley_upper_tile(v,rx*32+i,rz*32+row):NULL;
            if(!tile){
                const unsigned a=grid[j][i],b=grid[j][i+1],c=grid[j+1][i],d=grid[j+1][i+1];
                face(m,a,c,b);face(m,d,b,c);
                continue;
            }
            unsigned detail_grid[17][17];
            const int tunnel_tile=tile->branch==2&&hypotf(x+16-v->tunnel.mouth.x,z+16-v->tunnel.mouth.z)<v->tunnel.length+29.f;
            PaintSpan paint[PAINT_SPANS];const unsigned painted=paint_spans(v,tile,x,z,paint);
            for(unsigned r=0;r<=16;r++)for(unsigned k=0;k<=16;k++){
                const float xx=x+2.f*k,zz=z+2.f*r,y=upper_point(tile,k,r);
                const float left=k>0?upper_point(tile,k-1,r):valley_height(v,xx-2.f,zz);
                const float right=k<16?upper_point(tile,k+1,r):valley_height(v,xx+2.f,zz);
                const float near=r>0?upper_point(tile,k,r-1):valley_height(v,xx,zz-2.f);
                const float far=r<16?upper_point(tile,k,r+1):valley_height(v,xx,zz+2.f);
                const Vec n=unit(vec(left-right,4.f,near-far));
                detail_grid[r][k]=push(m,ridge_surface(v,xx,zz,y,n,tile->mark,1,tile->branch,
                    paint_at(paint,painted,xx,zz)));
            }
            for(int r=0;r<16;r++)for(int k=0;k<16;k++){
                const unsigned a=detail_grid[r][k],b=detail_grid[r][k+1],c=detail_grid[r+1][k],d=detail_grid[r+1][k+1];
                if(tunnel_tile &&
                   (valley_inside_tunnel(v,x+k*2.f+1,z+r*2.f+1)||
                    valley_inside_tunnel(v,x+k*2.f,z+r*2.f)||
                    valley_inside_tunnel(v,x+k*2.f+2,z+r*2.f)||
                    valley_inside_tunnel(v,x+k*2.f,z+r*2.f+2)||
                    valley_inside_tunnel(v,x+k*2.f+2,z+r*2.f+2))){
                    tunnel_ground_face(m,v,tile->mark,a,c,b);
                    tunnel_ground_face(m,v,tile->mark,d,b,c);
                }else {face(m,a,c,b);face(m,d,b,c);}
            }
            if(i==0)region_edge(m,v,x,z,0);
            if(i==31)region_edge(m,v,x+32,z,1);
            if(row==0)region_edge(m,v,x,z,2);
            if(row==31)region_edge(m,v,x,z+32,3);
        }
        Span *s=&m->far_tiles[strip];m->far_count=(unsigned)strip+1;
        *s=(Span){.first=start,.count=m->index_count-start};
        bounds(m,s,first);
        if(m->failed)return 0;
    }
    return 1;
}
int mesh_region(Mesh *m,const Valley *v,int rx,int rz,int detail) {
    for(int i=0;i<8;i++)if(!mesh_region_strip(m,v,rx,rz,detail,i))return 0;
    m->far=(Span){.count=m->index_count};bounds(m,&m->far,0);
    return 1;
}
static unsigned model_u16(const unsigned char *b) {return b[0]|(unsigned)b[1]<<8;}
static float water_drop(float t) {
    return .20f*t+.29f*scree_blend(.18f,.27f,t)+.29f*scree_blend(.48f,.565f,t)+.22f*scree_blend(.73f,.83f,t);
}
static int cascade_mesh(Mesh *m,const Valley *v,unsigned branch_id) {
    const ValleyBranch *b=&v->branches[branch_id];
    const Vec a=b->cascade_top,e=b->cascade_bottom;
    const Vec direction=unit(vec(e.x-a.x,0,e.z-a.z)),across=vec(-direction.z,0,direction.x);
    const float depth=a.y-e.y,length=hypotf(e.x-a.x,e.z-a.z);
    const float width=branch_id==0?1.8f:2.45f;
    // Geometry carries the volume: separated water strands over two
    // stepped lips, a submerged runout and river-sculpted shoulder rocks.
    // No billboard or photographic texture is supplied as a substitute.
    m->used=m->index_count=0;m->failed=0;
    uint32_t rng=0x609ad03u+branch_id*967u;
    Vec previous[9];
    for(int i=0;i<=26;i++){
        const float t=i/26.f;
        const float height=a.y-depth*water_drop(t);
        const Vec center=plus(a,direction,t*length);
        for(int lane=0;lane<=8;lane++){
            const float k=lane/8.f,side=2*k-1;
            Vec p=plus(center,across,side*width*(.96f+.18f*sinf(t*9.f+lane*.4f)));
            p.y=height+side*.12f;
            if(i&&lane){
                const Vec left=plus(center,across,(side-.25f)*width*(.96f+.18f*sinf(t*9.f+(lane-1)*.4f)));
                Vec q=left;
                q.y=height+(side-.25f)*.12f;
                const Color water=rgb((int)(40+140*k),(int)(66+145*t),225);
                flat(m,previous[lane-1],q,previous[lane],water,CASCADE,0);
                flat(m,previous[lane],q,p,water,CASCADE,0);
            }
        }
        for(int lane=0;lane<=8;lane++){
            const float side=lane/4.f-1;
            Vec p=plus(center,across,side*width*(.96f+.18f*sinf(t*9.f+lane*.4f)));
            p.y=height+side*.12f;previous[lane]=p;
        }
    }
    const Vec end=plus(e,direction,3.f);
    Vec pool=vec(end.x,e.y+.08f,end.z);
    for(int j=0;j<26;j++){
        const float t=j*tau/26.f,u=(j+1)*tau/26.f;
        Vec p=plus(plus(pool,across,cosf(t)*width*1.68f),direction,sinf(t)*5.8f);
        Vec q=plus(plus(pool,across,cosf(u)*width*1.68f),direction,sinf(u)*5.8f);
        p.y=q.y=pool.y;
        flat(m,pool,q,p,rgb(23,128,144),CASCADE,0);
    }
    for(int i=0;i<32;i++){
        Vec p=plus(a,direction,spread(&rng,-4,length+9));
        p=plus(p,across,(i%2?1:-1)*spread(&rng,width+.2f,width+5.9f));
        p.y=valley_height(v,p.x,p.z)-.28f;
        const float s=spread(&rng,.38f,1.77f);
        rock(m,p,s,s*spread(&rng,.26f,.54f),&rng);
    }
    // A stepped bed needs a fractured wall, not a strip of water painted
    // on ochre valley soil. Anchor the wall and buttresses below the ground
    // and expose varying ledges above each cascade shoulder.
    for(int side=-1;side<=1;side+=2)for(int j=0;j<13;j++){
        const float t0=j/13.f,t1=(j+1)/13.f;
        Vec c=plus(plus(a,direction,t0*length),across,side*(width+.42f+.33f*sinf(j*2.8f)));
        Vec d=plus(plus(a,direction,t1*length),across,side*(width+.42f+.33f*sinf((j+1)*2.8f)));
        const float deep=branch_id==0?2.9f:1.9f;
        c.y=fminf(a.y-depth*water_drop(t0)-.32f,valley_height(v,c.x,c.z)-.2f);
        d.y=fminf(a.y-depth*water_drop(t1)-.32f,valley_height(v,d.x,d.z)-.2f);
        const Vec l=plus(plus(c,vec(0,1,0),.7f+.45f*sinf(5.f+j*1.9f)),across,-side*.21f);
        const Vec r=plus(plus(d,vec(0,1,0),.7f+.45f*sinf(5.f+(j+1)*1.9f)),across,-side*.21f);
        Vec summit=plus(c,across,side*(.9f+.35f*cosf(j*2.1f)));
        Vec ridge=plus(d,across,side*(.9f+.35f*cosf((j+1)*2.1f)));
        summit.y=fmaxf(c.y+deep*(.52f+.36f*sinf(j*1.32f)*sinf(j*1.32f)),valley_height(v,summit.x,summit.z)+.10f);
        ridge.y=fmaxf(d.y+deep*(.52f+.36f*sinf((j+1)*1.32f)*sinf((j+1)*1.32f)),valley_height(v,ridge.x,ridge.z)+.10f);
        Vec out=plus(summit,across,side*1.7f),out2=plus(ridge,across,side*1.7f);
        out.y=valley_height(v,out.x,out.z)-.33f;out2.y=valley_height(v,out2.x,out2.z)-.33f;
        const Color wet=tone(rgb(85,99,92),j%3==1?.81f:.95f);
        const Color dry=tone(rgb(116,122,105),j%3==0?.83f:1.f);
        flat(m,c,d,l,wet,TINTED_STONE,0);flat(m,d,r,l,wet,TINTED_STONE,0);
        flat(m,l,r,summit,dry,RIDGE_STONE,0);flat(m,r,ridge,summit,dry,RIDGE_STONE,0);
        flat(m,summit,ridge,out,dry,TINTED_STONE,0);flat(m,ridge,out2,out,dry,TINTED_STONE,0);
    }
    m->props=(Span){.count=m->index_count};bounds(m,&m->props,0);
    return !m->failed&&m->index_count;
}
static int channel_mesh(Mesh *m,const Valley *v,unsigned index) {
    if(index>=v->channel_count)return 0;
    const ValleyChannel *c=&v->channels[index];
    m->used=m->index_count=0;m->failed=0;
    const Color clear=rgb(0,165,185);
    unsigned previous[3]={0};
    for(unsigned i=0;i<c->count;i++){
        const Waypoint p=c->points[i];
        Waypoint a=c->points[i?i-1:i],b=c->points[i+1<c->count?i+1:i];
        if(!i&&index){
            const ValleyChannel *prev=&v->channels[index-1];
            const Waypoint seam=prev->points[prev->count-1];
            if(hypotf(p.x-seam.x,p.z-seam.z)<.03f)a=prev->points[prev->count-2];
        }
        if(i+1==c->count&&index+1<v->channel_count){
            const ValleyChannel *next=&v->channels[index+1];
            const Waypoint seam=next->points[0];
            if(hypotf(p.x-seam.x,p.z-seam.z)<.03f)b=next->points[1];
        }
        const Vec axis=unit(vec(a.z-b.z,0,b.x-a.x));
        const float floor=valley_height(v,p.x,p.z);
        const float surface=clampf(p.y,floor+.10f,floor+1.75f);
        unsigned row[3]={0};
        for(int j=0;j<3;j++){
            Vec s=plus(vec(p.x,surface,p.z),axis,(j-1)*p.width);
            const float shoulder=valley_height(v,s.x,s.z);
            if(j!=1&&shoulder>surface+.4f){
                s=plus(vec(p.x,surface,p.z),axis,(j-1)*p.width*.45f);
            }
            row[j]=push(m,vertex(s,vec(0,1,0),clear,RIVER,j-1));
        }
        if(i)for(unsigned j=0;j<2;j++){
            face(m,previous[j],row[j],previous[j+1]);
            face(m,row[j],row[j+1],previous[j+1]);
        }
        for(int j=0;j<3;j++)previous[j]=row[j];
    }
    m->props=(Span){.count=m->index_count};bounds(m,&m->props,0);
    return !m->failed&&m->index_count;
}
static int rope_mesh(Mesh *m,const Valley *v,unsigned index) {
    m->used=m->index_count=0;m->failed=0;
    const Vec start=valley_rope_point(v,index,0),end=valley_rope_point(v,index,1);
    const Vec up=vec(0,1,0),across=unit(vec(start.z-end.z,0,end.x-start.x));
    const Color anchor=rgb(118,127,117),line=rgb(235,178,98);
    Vec previous=start;
    for(unsigned i=0;i<=18;i++){
        const float f=i/18.f;
        const Vec ground=valley_rope_point(v,index,f);
        const Vec eye=plus(plus(ground,up,.39f+.23f*sinf(f*3.14159f)),across,.53f);
        if(i)branch(m,previous,eye,.047f,.047f,line,MARK,6);
        previous=eye;
        if(i==0||i==18){
            const Vec pin=plus(ground,across,.50f);
            branch(m,pin,plus(pin,up,.51f),.075f,.057f,anchor,TINTED_STONE,6);
        }
        // Lean fractured slabs frame the traversed groove. Leave the
        // rope side and the entry ramps clear for the hiker and camera.
        if(i>2&&i<16&&i%2==0){
            const Vec slab=plus(ground,across,-2.6f);
            const Vec ahead=plus(valley_rope_point(v,index,f+2.f/18.f),across,-2.6f);
            const Vec toe=vec(slab.x,valley_height(v,slab.x,slab.z)-1.4f,slab.z);
            const Vec next=vec(ahead.x,valley_height(v,ahead.x,ahead.z)-1.4f,ahead.z);
            const float h=2.4f+.37f*sinf(f*13.f);
            const Vec cap=plus(plus(toe,up,h),across,-.4f),cap2=plus(plus(next,up,h+.1f),across,-.7f);
            const Vec shelf=plus(plus(toe,up,h*.57f),across,.23f),
                      shelf2=plus(plus(next,up,h*.55f),across,.18f);
            Vec back=plus(cap,across,-1.8f),back2=plus(cap2,across,-1.8f);
            back.y=valley_height(v,back.x,back.z)-.2f;
            back2.y=valley_height(v,back2.x,back2.z)-.2f;
            const Color gray=rgb(100,113,105);
            flat(m,toe,next,shelf,gray,TINTED_STONE,0);flat(m,next,shelf2,shelf,gray,TINTED_STONE,0);
            flat(m,shelf,shelf2,cap,gray,RIDGE_STONE,0);flat(m,shelf2,cap2,cap,gray,RIDGE_STONE,0);
            flat(m,cap,cap2,back,gray,RIDGE_STONE,0);flat(m,cap2,back2,back,gray,RIDGE_STONE,0);
        }
    }
    m->props=(Span){.count=m->index_count};bounds(m,&m->props,0);
    return !m->failed&&m->index_count;
}
static Vec tunnel_wall(ValleyTunnel t,float d,float angle) {
    const Vec x=vec(-t.axis.z,0,t.axis.x);
    const float width=t.half_width*(1.f+.071f*sinf(angle)*sinf(d*.81f+angle*4.f));
    Vec p=plus(plus(t.mouth,t.axis,d),x,cosf(angle)*width);
    p.y+=d*.045f+sinf(angle)*(3.06f+.17f*sinf(angle*9.f+d*1.6f));
    return p;
}
static int tunnel_mesh(Mesh *m,const Valley *v) {
    m->used=m->index_count=0;m->failed=0;
    const ValleyTunnel t=v->tunnel;
    const Color gr=rgb(111,119,105),mud=rgb(88,82,64),seam=rgb(104,108,81);
    const Vec across=vec(-t.axis.z,0,t.axis.x);
    const Vec a0=plus(plus(t.mouth,t.axis,-1.3f),vec(0,1,0),-.85f);
    const Vec b0=plus(plus(t.mouth,t.axis,t.length+1.3f),vec(0,1,0),t.length*.045f-.85f);
    const float cut=t.half_width+1.3f;
    const Vec an=plus(a0,across,-cut),ap=plus(a0,across,cut),bn=plus(b0,across,-cut),bp=plus(b0,across,cut);
    flat(m,an,ap,bn,mud,TUNNEL_STONE,0);flat(m,ap,bp,bn,mud,TUNNEL_STONE,0);
    for(int j=0;j<20;j++){
        const float d=j*t.length/20.f,e=(j+1)*t.length/20.f;
        const Color c=tone(gr,.24f+.76f*expf(-d*.175f));
        for(int i=0;i<11;i++){
            const float a=i*3.14159265f/11.f,b=(i+1)*3.14159265f/11.f;
            const Vec p=tunnel_wall(t,d,a),q=tunnel_wall(t,d,b),r=tunnel_wall(t,e,a),s=tunnel_wall(t,e,b);
            flat(m,p,q,r,c,TUNNEL_STONE,0);flat(m,q,s,r,c,TUNNEL_STONE,0);
            if(j==19)flat(m,r,s,plus(plus(t.mouth,t.axis,t.length),vec(0,1,0),t.length*.045f),
                tone(gr,.22f),TUNNEL_STONE,0);
            if(!j){
                // Fractured mouth surround, not a printed black rectangle.
                const Vec center=plus(t.mouth,t.axis,d);
                Vec aEdge=plus(center,plus(p,center,-1),1.45f),bEdge=plus(center,plus(q,center,-1),1.45f);
                aEdge=plus(aEdge,t.axis,.32f);bEdge=plus(bEdge,t.axis,.32f);
                flat(m,p,aEdge,q,gr,TINTED_STONE,0);flat(m,q,aEdge,bEdge,gr,TINTED_STONE,0);
            }
        }
        const Vec a=tunnel_wall(t,d,0),b=tunnel_wall(t,d,3.14159265f);
        const Vec c1=tunnel_wall(t,e,0),d1=tunnel_wall(t,e,3.14159265f);
        const Color dirt=tone(mud,.22f+.78f*expf(-d*.155f));
        flat(m,a,b,c1,dirt,TUNNEL_STONE,0);flat(m,b,d1,c1,dirt,TUNNEL_STONE,0);
        for(int sign=-1;sign<=1;sign+=2){
            const Vec lip=sign>0?a:b,edge=sign>0?c1:d1;
            Vec outer=plus(lip,across,sign*.018f),outer2=plus(edge,across,sign*.018f);
            outer.y=valley_height(v,outer.x,outer.z)+.02f;
            outer2.y=valley_height(v,outer2.x,outer2.z)+.02f;
            flat(m,lip,outer,edge,seam,TINTED_STONE,0);flat(m,outer,outer2,edge,seam,TINTED_STONE,0);
        }
        if(j==0||j==19){
            const float sign=j?-1.f:1.f;
            const Vec left=j?c1:a,right=j?d1:b;
            Vec apron1=plus(left,t.axis,-sign*.09f),apron2=plus(right,t.axis,-sign*.09f);
            apron1.y=valley_height(v,apron1.x,apron1.z)+.02f;
            apron2.y=valley_height(v,apron2.x,apron2.z)+.02f;
            flat(m,left,right,apron1,seam,TINTED_STONE,0);flat(m,right,apron2,apron1,seam,TINTED_STONE,0);
        }
    }
    m->props=(Span){.count=m->index_count};bounds(m,&m->props,0);
    return !m->failed&&m->index_count;
}
int mesh_site(Mesh *m,const Valley *v,unsigned index) {
    if(index>=v->site_count)return 0;
    if(index>=v->adventure_site_first){
        const unsigned i=index-v->adventure_site_first;
        return i<v->rope_count?rope_mesh(m,v,i):tunnel_mesh(m,v);
    }
    if(index>=v->branch_site_first){
        const unsigned i=index-v->branch_site_first;
        return i<BRANCH_COUNT?cascade_mesh(m,v,i):channel_mesh(m,v,i-BRANCH_COUNT);
    }
    const SitePart *p=&v->site_parts[index];
    FILE *f=fopen("Assets/aotai-landmarks.lsm","rb");
    if(!f)return 0;
    m->used=m->index_count=0;m->failed=0;
    int ok=0;
    if(fseek(f,(long)p->offset,SEEK_SET)||!reserve_vertices(m,p->vertices)||!reserve_indices(m,p->indices))
        goto done;
    unsigned char raw[12*256];
    for(unsigned j=0;j<p->vertices;){
        const unsigned n=p->vertices-j>256?256:p->vertices-j;
        if(fread(raw,12,n,f)!=n)goto done;
        for(unsigned i=0;i<n;i++){
            const unsigned char *b=raw+12*i;
            const unsigned role=b[11];
            if(role>FIR_NEEDLE||(role==LAKE_WATER)!=p->water)goto done;
            m->vertices[j+i]=(Vertex){
                vec(p->origin.x+(int16_t)model_u16(b)/32.f,p->origin.y+(int16_t)model_u16(b+2)/32.f,
                    p->origin.z+(int16_t)model_u16(b+4)/32.f),
                {b[8],b[9],b[10],b[11]}, {(int8_t)b[6]/127.f,(int8_t)b[7]/127.f}
            };
        }
        j+=n;
    }
    for(unsigned j=0;j<p->indices;){
        const unsigned n=p->indices-j>1536?1536:p->indices-j;
        if(fread(raw,2,n,f)!=n)goto done;
        for(unsigned i=0;i<n;i++){
            const unsigned q=model_u16(raw+2*i);
            if(q>=p->vertices)goto done;
            m->indices[j+i]=q;
        }
        j+=n;
    }
    m->used=p->vertices;m->index_count=p->indices;
    m->props=(Span){.count=p->indices};
    bounds(m,&m->props,0);ok=1;
done:
    fclose(f);return ok;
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
    const CampSite low=valley_camp(v,0),high=valley_camp(v,1);
    uint32_t seed=189021u;
    for(int camp=0;camp<2;camp++) {
        Span *group=&m->camps[camp];
        group->first=m->index_count;
        const unsigned first=m->used;
        if(!camp)for(int j=0;j<2;j++) {
            Vec l=plus(plus(low.center,low.side,j?3.2f:-3.8f),low.along,-3.2f);
            Vec r=plus(l,low.along,6.4f);
            l.y=valley_height(v,l.x,l.z)+.26f;r.y=valley_height(v,r.x,r.z)+.24f;
            const float radius=j?.32f:.28f;
            Vec knee=mix_vec(l,r,.48f);
            knee.y=valley_height(v,knee.x,knee.z)+.26f;
            branch(m,l,knee,radius,radius*.93f,rgb(115,101,78),BARK,8);
            branch(m,knee,r,radius*.93f,radius*.84f,rgb(106,91,71),BARK,8);
            Vec endNormal=unit(plus(l,r,-1)),axis=unit(cross(endNormal,vec(0,1,0)));
            Vec up=cross(endNormal,axis);
            for(int k=0;k<8;k++) {
                const float ra=k*tau/8,rb=(k+1)*tau/8;
                flat(m,l,plus(plus(l,axis,cosf(ra)*radius),up,sinf(ra)*radius),
                    plus(plus(l,axis,cosf(rb)*radius),up,sinf(rb)*radius),rgb(153,121,74),WOOD,0);
            }
        }
        const CampSite site=camp?high:low;
        for(int i=0;i<18;i++){
            const float a=i*2.399963f,r=spread(&seed,1.25f,2.32f);
            Vec p=plus(site.water,vec(cosf(a),0,sinf(a)),r);
            p.y=valley_height(v,p.x,p.z)+.12f;
            rock(m,p,spread(&seed,.18f,.58f),spread(&seed,.14f,.34f),&seed);
        }
        for(int i=0;i<33;i++) {
            const float az=i*2.399963f,r=spread(&seed,3.f,15.f);
            Vec p=plus(site.center,vec(cosf(az),0,sinf(az)),r);
            float d;valley_project_near(v,p.x,p.z,camp?TRAIL_2900_METRE:TRAIL_CAMP_METRE,50.f,&d);
            if(d<2.1f)continue;
            p.y=valley_height(v,p.x,p.z)+.014f;
            rock(m,p,spread(&seed,.12f,.54f),spread(&seed,.06f,.21f),&seed);
        }
        const float edge=camp?8.5f:7.4f;
        for(int i=0;i<8;i++){
            Vec treefoot=plus(plus(site.center,site.along,-13.f+i*3.7f),site.side,(camp?-1:1)*edge*(1.18f+.44f*sinf(i*2.4f)));
            treefoot.y=valley_height(v,treefoot.x,treefoot.z);
            fir(m,treefoot,spread(&seed,8.6f,13.8f),1,&seed);
        }
        group->count=m->index_count-group->first;
        bounds(m,group,first);
    }
    m->props.count=m->index_count-m->props.first;
    return !m->failed;
}
static int house_cover_excluded(Waypoint entry,Vec along,float x,float z) {
    const float dx=x-entry.x,dz=z-entry.z;
    return fabsf(dx*along.x+dz*along.z-6.2f)<3.62f &&
        fabsf(-dx*along.z+dz*along.x-8.2f)<2.89f;
}
static int grass_in_creek(const Valley *v,const unsigned *crossings,unsigned n,float x,float z,float pad) {
    for(unsigned j=0;j<n;j++){
        const unsigned i=crossings[j];
        const Waypoint a=v->creek[i-1],b=v->creek[i];
        const float dx=b.x-a.x,dz=b.z-a.z,px=x-a.x,pz=z-a.z;
        const float t=clampf((px*dx+pz*dz)/fmaxf(.001f,dx*dx+dz*dz),0,1);
        const float r=a.width+(b.width-a.width)*t+pad;
        const float qx=px-dx*t,qz=pz-dz*t;
        if(qx*qx+qz*qz<r*r)return 1;
    }
    return 0;
}
static void ground_cover(Mesh *m,const Valley *v,float x,float z,int lod,uint32_t seed) {
    // A cheap cache rules out most samples being near the path; recalculate
    // exactly around the edge so bends and narrow worn treads stay open.
    enum { GRID=8 };
    float mark[GRID][GRID],distant[GRID][GRID];
    for(int j=0;j<GRID;j++)for(int i=0;i<GRID;i++)
        mark[j][i]=valley_project_world(v,x+4*i+2,z+4*j+2,&distant[j][i]).metre;
    unsigned crossings[CREEK_LIMIT],n=0;
    for(unsigned i=1;i<v->creek_count;i++){
        const Waypoint a=v->creek[i-1],b=v->creek[i];
        const float margin=fmaxf(a.width,b.width)+1.7f;
        if(fminf(a.x,b.x)-margin<=x+32 && fmaxf(a.x,b.x)+margin>=x &&
           fminf(a.z,b.z)-margin<=z+32 && fmaxf(a.z,b.z)+margin>=z)crossings[n++]=i;
    }
    const Waypoint entry=valley_at(v,0),heading=valley_at(v,8);
    const Vec along=unit(vec(heading.x-entry.x,0,heading.z-entry.z));
    const CampSite low=valley_camp(v,0),high=valley_camp(v,1);
    const int samples[]={39,27,15,8};
    const float sizes[]={1.f,1.23f,1.77f,2.22f};
    const float step=32.f/samples[lod];
    for(int j=0;j<samples[lod];j++)for(int i=0;i<samples[lod];i++){
        float px=(i+spread(&seed,.08f,.92f))*step,pz=(j+spread(&seed,.08f,.92f))*step;
        const int gx=(int)(px*.25f),gz=(int)(pz*.25f);
        float distance=distant[gz][gx];
        const float s=mark[gz][gx];
        if(distance>TRAIL_RADIUS+35.f)continue;
        px+=x;pz+=z;
        const float spread_size=sizes[lod]*spread(&seed,.74f,1.21f);
        if(distance<7.f){
            const Waypoint path=valley_project_near(v,px,pz,s,150.f,&distance);
            const float dirt=path.width*(path.metre<95.f?.47f:.37f);
            if(distance<dirt+spread_size*.44f)continue;
        }
        if(s<33.f&&house_cover_excluded(entry,along,px,pz))continue;
        if(n&&grass_in_creek(v,crossings,n,px,pz,spread_size*.44f))continue;
        if(hypotf(px-low.water.x,pz-low.water.z)<1.52f+.43f*spread_size||
           hypotf(px-high.water.x,pz-high.water.z)<1.52f+.43f*spread_size)continue;
        const float y=valley_height(v,px,pz);
        if(y>1550.f)continue;
        // Patchwork rather than a lawn. Leave pockets of dirt and stone
        // beneath a continuous outer layer of low blades.
        const float patch=sinf(px*.29f+pz*.37f)*sinf(pz*.57f-px*.15f);
        const float bog=1.f-clampf(fabsf(s-TRAIL_2900_METRE)/115.f,0,1);
        if(random01(&seed)<.12f+.16f*patch-.06f*bog)continue;
        const Vec p=vec(px,y,pz);
        uint32_t placement=random32(&seed);
        plant(m,PLANT_GRASSES,p,spread_size*(.83f+.16f*patch+.16f*bog),lod,&placement);
        if(lod<3&&patch>-.45f&&random01(&seed)<(lod==0?.050f:lod==1?.048f:.034f)){
            const float size=spread(&seed,.52f,1.05f)*(1.f-.42f*on_fire_slope(s));
            plant(m,PLANT_FERNS,p,size,lod,&placement);
        }
    }
}
// World-fixed, plate-shaped scree between the metre-scale authored ribs.
// These shallow visual fragments stay out of the tread and off solid ledges.
static float scree_blend(float low,float high,float value) {
    const float t=clampf((value-low)/(high-low),0,1);
    return t*t*(3.f-2.f*t);
}
static void pyramid_scree(Mesh *m,const Valley *v,int tx,int tz,int lod,float mark,float band) {
    const int sides=lod<2?6:4;
    const float density=band*(lod==0?1.f:lod==1?.78f:lod==2?.44f:.24f);
    for(int j=0;j<16;j++)for(int i=0;i<16;i++){
        uint32_t rng=0xa5dc931bu+(uint32_t)(tx*16+i)*374761393u+(uint32_t)(tz*16+j)*668265263u;
        const float gate=random01(&rng);
        if(gate>=density)continue;
        Vec p=vec(tx*32.f+2.f*i+spread(&rng,.15f,1.85f),0,tz*32.f+2.f*j+spread(&rng,.15f,1.85f));
        const float cover=valley_scree(v,p.x,p.z);
        if(gate>=density*scree_blend(.23f,.83f,cover))continue;
        const float size=spread(&rng,.27f,1.13f),height=spread(&rng,.12f,.31f)*size;
        float d;
        const Waypoint tread=valley_project_near(v,p.x,p.z,mark,155.f,&d);
        if(d<tread.width*.50f+size+.45f)continue;
        p.y=valley_height(v,p.x,p.z);
        if(valley_surface(v,p.x,p.z)>p.y+.16f)continue;
        const float dx=(valley_height(v,p.x+.75f,p.z)-valley_height(v,p.x-.75f,p.z))/1.5f;
        const float dz=(valley_height(v,p.x,p.z+.75f)-valley_height(v,p.x,p.z-.75f))/1.5f;
        // Local bedding follows the slope with a minority of cross-set slabs.
        const float lean=spread(&rng,-.19f,.19f),angle=atan2f(dx,-dz)+spread(&rng,-.95f,.95f);
        const float ax=cosf(angle),az=sinf(angle),short_side=spread(&rng,.46f,.82f);
        Vec under[6],edge[6];
        for(int n=0;n<sides;n++){
            const float a=n*tau/sides+spread(&rng,-.12f,.12f),r=size*spread(&rng,.73f,1.f);
            const float u=cosf(a)*r,w=sinf(a)*r*short_side;
            const float x=u*ax-w*az,z=u*az+w*ax,tilt=(dx*x+dz*z)*.81f+lean*w;
            under[n]=vec(p.x+x,fminf(p.y+tilt-.12f,valley_height(v,p.x+x,p.z+z)-.045f),p.z+z);
            edge[n]=vec(p.x+x*.83f,p.y+.83f*tilt+height*spread(&rng,.52f,.95f),p.z+z*.83f);
        }
        const Vec crown=vec(p.x+.08f*size*ax,p.y+height,p.z+.08f*size*az);
        const Color c=tone(rgb(177,178,167),spread(&rng,.78f,1.09f));
        for(int n=0;n<sides;n++){
            const int next=(n+1)%sides;
            flat(m,under[n],edge[n],under[next],c,RIDGE_STONE,0);
            flat(m,edge[n],edge[next],under[next],c,RIDGE_STONE,0);
            flat(m,edge[n],crown,edge[next],c,RIDGE_STONE,0);
        }
    }
}
static void alpine_plants(Mesh *m,const Valley *v,int tx,int tz,int lod,const UpperTile *tile,
    float mark,unsigned branch_kind,uint32_t seed) {
    const float x=tx*32.f,z=tz*32.f,cy=valley_height(v,x+16,z+16);
    float firs=tile?tile->forest/255.f:1.f-clampf((cy-1280.f)/225.f,0,1);
    float under=tile?tile->shrub/255.f:.40f*(1.f-clampf((cy-1400.f)/360.f,0,1));
    float blades=tile?tile->grass/255.f:.55f;
    float talus=tile?tile->talus/255.f:0.f;
    if(branch_kind&&!tile){
        firs=.66f*(1.f-clampf((cy-1150.f)/330.f,0,1));under=.50f;blades=.66f;
    }
    if(cy>1540.f)firs*=1.f-clampf((cy-1540.f)/90.f,0,1);
    // The source game supplies a separate conifer canopy around this camp;
    // its generic tree density deliberately omits that forest.
    const float pine_distance=hypotf(x+16-1365.91f,z+16+5304.67f);
    const float pine_cover=1.f-clampf((pine_distance-112.f)/105.f,0,1);
    firs=fmaxf(firs,pine_cover*.94f);
    under=fmaxf(under,pine_cover*.45f);
    blades=fmaxf(blades,pine_cover*.64f);
    const float peak_distance=hypotf(x+16-34132.55f,z+16+7266.57f);
    const float peak_cover=1.f-clampf((peak_distance-56.f)/81.f,0,1);
    // Close photos of the pass show slabs in short alpine tussocks, not a
    // uniform bare DEM surface. Do not add an unverified ruined building.
    talus=fmaxf(talus,peak_cover*.94f);
    blades=fmaxf(blades,peak_cover*.85f);
    // Leave the actual lake basin clear, while retaining rugged grass slopes.
    const float lake=hypotf(x+16-34646.013f,z+16+6451.348f);
    const float second=hypotf(x+16-34765.8f,z+16+6962.f);
    if((lake<150&&cy<1747.f)||(second<100&&cy<1802.f)){blades*=.24f;firs=under=0;}
    const int treeCount=(int)((lod<2?31:lod==2?25:16)*firs);
    const int shrubCount=(int)((lod==0?38:lod==1?28:lod==2?19:9)*under);
    const int grassCount=(int)((lod==0?320:lod==1?212:lod==2?95:38)*blades);
    const float pyramid=scree_blend(31850.f,32400.f,mark)*(1.f-scree_blend(37850.f,38650.f,mark));
    const float rubbleBelt=pyramid*scree_blend(.21f,.48f,valley_scree(v,x+16,z+16));
    const int coarseStones=(int)((lod==0?153:lod==1?108:lod==2?65:33)*talus*(1.f-.83f*rubbleBelt));
    // In the photographed central stone sea, smaller fragments fill gaps
    // between the larger blocks instead of leaving empty slopes.
    const float denseSea=talus*(1.f-clampf((fabsf(mark-39802.53f)-180.f)/625.f,0,1));
    const int stoneCount=coarseStones+(int)((lod==0?140:lod==1?103:lod==2?52:23)*fmaxf(denseSea,peak_cover));
    const int total=treeCount+shrubCount+grassCount+stoneCount;
    PaintSpan paint[PAINT_SPANS];
    const unsigned painted=branch_kind&&tile?paint_spans(v,tile,x,z,paint):0;
    for(int i=0;i<total;i++){
        Vec p=vec(x+spread(&seed,.1f,31.9f),0,z+spread(&seed,.1f,31.9f));
        float d,trail_width;
        if(branch_kind)d=paint_distance(paint,painted,p.x,p.z,&trail_width);
        else trail_width=valley_project_near(v,p.x,p.z,mark,165.f,&d).width;
        p.y=valley_height(v,p.x,p.z);
        if(branch_kind==2&&valley_inside_tunnel(v,p.x,p.z))continue;
        if((lake<150&&p.y<=1745.07f)||(second<105&&p.y<=1800.07f))continue;
        uint32_t rng=random32(&seed);
        if(i<treeCount){
            if(d<2.6f||(pine_cover>0.f&&hypotf(p.x-1365.91f,p.z+5304.67f)<12.f))continue;
            if(branch_kind){
                const ValleyBranch *b=&v->branches[branch_kind-1];
                const Waypoint eye=b->points[b->viewpoint];
                const Vec a=b->cascade_top,e=b->cascade_bottom;
                const float x=(a.x+e.x)*.5f-eye.x,z=(a.z+e.z)*.5f-eye.z,den=x*x+z*z;
                if(den>1.f){
                    const float k=((p.x-eye.x)*x+(p.z-eye.z)*z)/den;
                    if(k>-.17f&&k<1.12f&&hypotf(p.x-eye.x-k*x,p.z-eye.z-k*z)<4.8f)continue;
                }
            }
            const float h=spread(&rng,.56f,1.32f)*(1.f-.43f*clampf((p.y-1350.f)/220.f,0,1))
                *(1.f+.55f*pine_cover);
            const int kind=branch_kind&&p.y<680.f&&i%5!=0?PLANT_TREES:PLANT_FIRS;
            plant(m,kind,p,h,lod,&rng);
        }else if(i<treeCount+shrubCount){
            if(d<1.45f)continue;
            plant(m,PLANT_SHRUBS,p,spread(&rng,.35f,.85f),lod,&rng);
        }else if(i<treeCount+shrubCount+grassCount){
            if(d<trail_width*.53f+.17f)continue;
            const float off=sinf(p.x*.39f+p.z*.46f)*sinf(p.z*.72f);
            if(off>-.48f)plant(m,PLANT_GRASSES,p,spread(&rng,.47f,.88f)*(1.f+lod*.28f),lod,&rng);
        }else {
            if(d<.85f)continue;
            // Closed fractured foreground blocks cast different profiles
            // instead of drawing the photographed stone sea as a flat decal.
            const int rubble=i>=treeCount+shrubCount+grassCount+coarseStones;
            const float from_memorial=hypotf(p.x-11015.42f,p.z+7811.90f);
            if(from_memorial<2.6f)continue; // The authored cairn owns this footprint.
            const float large=d<3.f?.58f:from_memorial<12.f?.52f:peak_cover>.30f?1.22f:talus>.7f?2.72f:1.35f;
            const float r=(rubble?spread(&rng,.19f,peak_cover>.30f?.93f:.72f):
                spread(&rng,.34f,large))*(1.f+lod*.22f);
            const float yaw=spread(&rng,0,tau),rough=spread(&rng,.68f,1.18f);
            const float h=r*spread(&rng,.23f,.59f);
            const Vec p1=plus(p,vec(0,1,0),-h*.15f);
            // Irregular top and lower rings preserve mass and overhang.
            Vec lo[7],hi[7];
            const Color c=tone(rgb(148,148,136),rough);
            const int sides=lod<2?7:lod==2?6:5;
            for(int k=0;k<sides;k++){
                const float angle=yaw+k*tau/sides,a=r*spread(&rng,.67f,1.f);
                lo[k]=plus(p1,vec(cosf(angle)*a,-h*.26f,sinf(angle)*a),1);
                // Anchor the foot to the downhill terrain as well as the
                // uphill side, rather than suspending a level block above
                // the steep side of the scree slope.
                lo[k].y=fminf(lo[k].y,valley_height(v,lo[k].x,lo[k].z)-.12f);
                hi[k]=plus(p1,vec(cosf(angle)*a*.79f,h*spread(&rng,.55f,1.30f),sinf(angle)*a*.78f),1);
            }
            const Vec top=plus(p1,vec(r*.08f,h*1.02f,-r*.05f),1);
            for(int k=0;k<sides;k++){
                const int a=(k+1)%sides;
                flat(m,lo[k],lo[a],hi[k],c,TINTED_STONE,0);
                flat(m,hi[k],lo[a],hi[a],c,TINTED_STONE,0);
                flat(m,hi[a],top,hi[k],c,TINTED_STONE,0);
            }
        }
    }
    if(rubbleBelt>.025f)pyramid_scree(m,v,tx,tz,lod,mark,rubbleBelt);
}
int mesh_plants(Mesh *m,const Valley *v,int tx,int tz,int lod) {
    if(lod<0||lod>=PLANT_LEVELS)return 0;
    uint32_t seed=0xaf8cb389u+(uint32_t)tx*1031371u+(uint32_t)tz*1364493u;
    const float x=tx*32.f,z=tz*32.f;
    if(x>=v->near.x && x<v->near.x+(v->near.w-1)*v->near.step &&
        z>=v->near.z && z<v->near.z+(v->near.h-1)*v->near.step){
        const unsigned i=(unsigned)(x-v->near.x),j=(unsigned)(z-v->near.z);
        greenery(m,v,x,z,i*2340727u+j*271801u+6u,lod);
        ground_cover(m,v,x,z,lod,seed^0x73912913u);
        m->props=(Span){.first=0,.count=m->index_count};
        bounds(m,&m->props,0);
        return !m->failed;
    }
    float into;
    const TrailTile *tile=valley_tile(v,tx,tz);
    const UpperTile *upper=tile?NULL:valley_upper_tile(v,tx,tz);
    float mark=tile?tile->mark:upper?upper->mark:valley_project_world(v,x+16,z+16,&into).metre;
    unsigned branch_kind=upper?upper->branch:0;
    if(tile||upper)into=0;
    else if(into>80){
        float d=fminf(into,TRAIL_RADIUS+46);Waypoint p;
        branch_kind=valley_nearest_branch(v,x+16,z+16,&d,&p);
        if(branch_kind){into=d;mark=p.metre;}
    }
    const float heath=on_fire_slope(mark);
    const CampSite low=valley_camp(v,0),high=valley_camp(v,1);
    const int highland=mark>TRAIL_CAMP_METRE-350.f;
    if(into>TRAIL_RADIUS+100.f){m->props=(Span){0};return 1;}
    if(upper||branch_kind||(!tile&&mark>TRAIL_2900_METRE+120.f)){
        alpine_plants(m,v,tx,tz,lod,upper,mark,branch_kind,seed);
        m->props=(Span){.count=m->index_count};bounds(m,&m->props,0);
        return !m->failed;
    }
    for(int i=0;i<(lod<2?121:lod==2?55:32);i++) {
        Vec p=vec(x+spread(&seed,.1f,31.9f),0,z+spread(&seed,.1f,31.9f));
        float d;const Waypoint trail=valley_project_near(v,p.x,p.z,mark,125.f,&d);
        const int meadow=valley_camp_shape(high,p.x,p.z)<1.14f;
        const int clearing=meadow||valley_camp_shape(low,p.x,p.z)<1.35f;
        p.y=valley_height(v,p.x,p.z);
        uint32_t rng=random32(&seed);
        if(hypotf(p.x-high.water.x,p.z-high.water.z)<3.4f||hypotf(p.x-low.water.x,p.z-low.water.z)<3.4f)continue;
        if(i<22&&!clearing&&d>2.4f&&random01(&rng)>heath*.93f && p.y<1530.f) {
            if(highland||p.y>980.f)plant(m,PLANT_FIRS,p,spread(&rng,.64f,1.36f),lod,&rng);
            else plant(m,PLANT_TREES,p,spread(&rng,.62f,1.28f),lod,&rng);
        } else if(lod<2&&i<65&&d>1.2f&&!clearing&&(d<35.f||heath>.5f)&&random01(&rng)>.27f) {
            plant(m,PLANT_SHRUBS,p,spread(&rng,.37f,.96f),lod,&rng);
        } else if(i>22&&d>1.25f&&(heath>.43f||meadow||i%3==0)) {
            const float h=spread(&rng,.20f,heath>.5f?.91f:meadow?.55f:.65f);
            tuft(m,p,h,&rng);
            if(lod<2&&(meadow||heath>.45f)&&i%7==0){
                Vec top=plus(plus(p,vec(0,1,0),h*.89f),vec(.06f,0,.07f),1);
                for(int petal=0;petal<5;petal++){
                    float a=petal*tau/5;
                    lamina(m,top,vec(cosf(a),.24f,sinf(a)),.061f,.35f,i%2?rgb(237,223,169):rgb(224,226,200),1,&rng);
                }
            }
        } else if(d<21.f&&d>.28f&&(i%7==0||d<1.2f)) {
            float r=spread(&rng,.09f,d<2.f?.27f:.97f);
            rock(m,p,r,r*.49f,&rng);
        }
        if(lod==0&&i%33==0&&trail.metre<TRAIL_FIRE_METRE-550.f&&d>2.5f&&d<6.f&&!clearing) {
            const Waypoint before=valley_at(v,trail.metre-3.f),after=valley_at(v,trail.metre+3.f);
            const Vec along=unit(vec(after.x-before.x,0,after.z-before.z));
            const Vec inward=unit(vec(trail.x-p.x,0,trail.z-p.z));
            low_canopy(m,p,along,inward,trail.y,&rng);
        }
    }
    ground_cover(m,v,x,z,lod,seed^0x73912913u);
    m->props=(Span){.first=0,.count=m->index_count};
    bounds(m,&m->props,0);
    return !m->failed;
}
void mesh_free(Mesh *m) {free(m->vertices);free(m->indices);memset(m,0,sizeof *m);}

#include "valley.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

float clampf(float v,float a,float b) { return fmaxf(a,fminf(v,b)); }
Vec vec(float x,float y,float z) { return (Vec){x,y,z}; }
Vec plus(Vec a,Vec b,float s) { return vec(a.x+b.x*s,a.y+b.y*s,a.z+b.z*s); }
float dot(Vec a,Vec b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
Vec cross(Vec a,Vec b) { return vec(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x); }
Vec unit(Vec v) { float l=sqrtf(dot(v,v));return l>1e-6f ? vec(v.x/l,v.y/l,v.z/l) : vec(0,1,0); }
static unsigned u16(const unsigned char *b) { return (unsigned)b[0]|(unsigned)b[1]<<8; }
static uint32_t u32(const unsigned char *b) { return u16(b)|(uint32_t)u16(b+2)<<16; }
static float f32(const unsigned char *b) { uint32_t u=u32(b);float x;memcpy(&x,&u,4);return x; }
static int load_height(const char *name,Height *grid) {
    FILE *f=fopen(name,"rb");
    if (!f) return 0;
    unsigned char h[32];
    if (fread(h,1,32,f)!=32 || memcmp(h,"LWG1",4)) { fclose(f);return 0; }
    Height g={.x=(int32_t)u32(h+8),.z=(int32_t)u32(h+12),.w=u16(h+4),.h=u16(h+6),
        .step=f32(h+16),.base=f32(h+20)};
    unsigned cells=g.w*g.h;
    if (g.w<2 || g.h<2 || g.w>513 || g.h>513 || (g.w-1)%32 || (g.h-1)%32 ||
        cells!=u32(h+24) || u32(h+28) || fabs((double)g.x)>10000 || fabs((double)g.z)>10000 ||
        !isfinite(g.base) || g.base<0 || g.base>9000 || (g.step!=1.f && g.step!=32.f)) {
        fclose(f);return 0;
    }
    g.samples=(int16_t *)malloc(cells*sizeof(*g.samples));
    if (!g.samples) { fclose(f);return 0; }
    unsigned char buf[1024];
    for (unsigned i=0;i<cells;) {
        unsigned n=cells-i>512 ? 512 : cells-i;
        if (fread(buf,2,n,f)!=n) { free(g.samples);fclose(f);return 0; }
        for (unsigned j=0;j<n;j++) g.samples[i+j]=(int16_t)u16(buf+2*j);
        i+=n;
    }
    if (fgetc(f)!=EOF || ferror(f)) { free(g.samples);fclose(f);return 0; }
    fclose(f);*grid=g;return 1;
}
static int inside(const Height *g,float x,float z) {
    return x>=g->x && z>=g->z && x<=g->x+(g->w-1)*g->step && z<=g->z+(g->h-1)*g->step;
}
static int read_table(FILE *f,Waypoint *p,unsigned n,const Height *g) {
    char line[192];
    for(unsigned i=0;i<n;i++) {
        char extra;
        if(!fgets(line,sizeof line,f) || !strchr(line,'\n') ||
            sscanf(line,"%f%f%f%f%f %c",&p[i].x,&p[i].z,&p[i].y,&p[i].width,&p[i].metre,&extra)!=5 ||
            !inside(g,p[i].x,p[i].z) || !isfinite(p[i].y) || fabsf(p[i].y)>950.f ||
            !isfinite(p[i].metre) || p[i].metre<0.f || p[i].metre>900.f ||
            !isfinite(p[i].width) || p[i].width<.25f || p[i].width>8.f ||
            (i && p[i].metre<=p[i-1].metre)) return 0;
    }
    return 1;
}
int valley_load(Valley *v) {
    FILE *f=NULL;
    char header[80],extra;
    int ok=0;
    if (!load_height("Assets/valley-near.lwg",&v->near) ||
        !load_height("Assets/valley-ridges.lwg",&v->far) ||
        v->near.step!=1.f || v->far.step!=32.f ||
        !inside(&v->far,v->near.x,v->near.z) ||
        !inside(&v->far,v->near.x+v->near.w-1,v->near.z+v->near.h-1) ||
        (v->near.w-1)*(v->near.h-1)/1024>TILE_LIMIT) goto fail;
    f=fopen("Assets/valley-path.txt","rb");
    if (!f) goto fail;
    ok=fgets(header,sizeof header,f) && strchr(header,'\n') &&
        sscanf(header,"LWPATH1 %u %u %c",&v->route_count,&v->creek_count,&extra)==2 &&
        v->route_count>=3 && v->route_count<=WAYPOINT_LIMIT &&
        v->creek_count>=3 && v->creek_count<=WAYPOINT_LIMIT &&
        read_table(f,v->route,v->route_count,&v->near) && v->route[0].metre==0.f &&
        read_table(f,v->creek,v->creek_count,&v->near) && fgetc(f)==EOF && !ferror(f);
    fclose(f);
    if (ok) return 1;
fail:
    valley_free(v);return 0;
}
void valley_free(Valley *v) {
    free(v->near.samples);free(v->far.samples);memset(v,0,sizeof *v);
}
static float grid_height(const Height *g,float x,float z) {
    float u=clampf((x-g->x)/g->step,0,(float)g->w-1),v=clampf((z-g->z)/g->step,0,(float)g->h-1);
    unsigned i=(unsigned)u,j=(unsigned)v;
    if(i==g->w-1)i--;if(j==g->h-1)j--;
    const int16_t *p=g->samples+j*g->w+i;
    float a=p[0],b=p[1],c=p[g->w],d=p[g->w+1];u-=i;v-=j;
    return (u+v<=1 ? a+(b-a)*u+(c-a)*v : d+(c-d)*(1-u)+(b-d)*(1-v))/32.f;
}
float valley_height(const Valley *v,float x,float z) {
    return grid_height(inside(&v->near,x,z)?&v->near:&v->far,x,z);
}
void valley_sun_map(const Valley *v,float matrix[16]) {
    // Align the long atlas axis with the trail in the light plane so its
    // texels are spent on the valley corridor instead of empty corners.
    const Vec f=unit(vec(.51f,-.56f,.64f));
    const Waypoint a=v->route[0],b=v->route[v->route_count-1];
    const Vec along=vec(b.x-a.x,b.y-a.y,b.z-a.z);
    const Vec r=unit(cross(f,along)),u=cross(r,f),axes[]={r,u,f};
    const float pad[]={38.f,40.f,95.f};
    memset(matrix,0,16*sizeof *matrix);
    for(int i=0;i<3;i++) {
        float min=INFINITY,max=-INFINITY;
        for(unsigned j=0;j<v->route_count;j++) {
            const Waypoint p=v->route[j];
            const float s=dot(axes[i],vec(p.x,p.y,p.z));
            min=fminf(min,s);max=fmaxf(max,s);
        }
        min-=pad[i];max+=pad[i];const float scale=1.f/(max-min);
        matrix[i]=axes[i].x*scale;matrix[4+i]=axes[i].y*scale;
        matrix[8+i]=axes[i].z*scale;matrix[12+i]=-min*scale;
    }
    matrix[15]=1.f;
}
static Waypoint mix(Waypoint a,Waypoint b,float t) {
    return (Waypoint){a.x+(b.x-a.x)*t,a.z+(b.z-a.z)*t,a.y+(b.y-a.y)*t,
        a.width+(b.width-a.width)*t,a.metre+(b.metre-a.metre)*t};
}
Waypoint valley_at(const Valley *v,float metre) {
    unsigned a=0,b=v->route_count-1;
    while(a+1<b) {
        unsigned p=(a+b)/2;
        if (v->route[p].metre<=metre) a=p;else b=p;
    }
    const Waypoint x=v->route[a],y=v->route[b];
    return mix(x,y,clampf((metre-x.metre)/(y.metre-x.metre),0,1));
}
Waypoint valley_project(const Valley *v,float x,float z,float *distance) {
    float best=1e20f;Waypoint p=v->route[0];
    for(unsigned i=1;i<v->route_count;i++) {
        Waypoint a=v->route[i-1],b=v->route[i];
        const float dx=b.x-a.x,dz=b.z-a.z,den=dx*dx+dz*dz;
        if(den<1e-6f)continue;
        const float t=clampf(((x-a.x)*dx+(z-a.z)*dz)/den,0,1);
        float ax=x-a.x-dx*t,az=z-a.z-dz*t,d=ax*ax+az*az;
        if(d<best) {best=d;p=mix(a,b,t);}
    }
    *distance=sqrtf(best);return p;
}
static void tile(Walker *w) {
    int x=(int)floorf(w->foot.x/TRAIL_TILE),z=(int)floorf(w->foot.z/TRAIL_TILE);
    if (w->visit_count && x==w->tile_x && z==w->tile_z)return;
    if(w->visit_count)w->tile_transitions++;
    w->visit_count++;w->tile_x=x;w->tile_z=z;
    printf("LONGWANG tile %d,%d mark=%.1fm walked=%.1fm transitions=%u\n",x,z,w->mark,w->walked,w->tile_transitions);
    fflush(stdout);
}
void walker_reset(Walker *w,const Valley *v) {
    const Waypoint a=valley_at(v,0),b=valley_at(v,12);
    *w=(Walker){.foot=vec(a.x,valley_height(v,a.x,a.z),a.z),
        .yaw=atan2f(b.x-a.x,a.z-b.z),.pitch=-.04f};
    tile(w);
}
void walker_step(Walker *w,const Valley *v,float front,float side,float dt) {
    const float end=v->route[v->route_count-1].metre;
    float dx=sinf(w->yaw)*front+cosf(w->yaw)*side;
    float dz=-cosf(w->yaw)*front+sinf(w->yaw)*side;
    if (w->assisted && fabsf(front)+fabsf(side)<.1f && !w->finished) {
        Waypoint look=valley_at(v,w->mark+8.f),next=valley_at(v,w->mark+1.3f);
        dx=next.x-w->foot.x;dz=next.z-w->foot.z;
        float length=hypotf(dx,dz);
        if(length>.001f){dx/=length;dz/=length;}
        const float aim=atan2f(look.x-w->foot.x,w->foot.z-look.z);
        float delta=remainderf(aim-w->yaw,6.2831853f);
        w->yaw+=clampf(delta,-dt*1.4f,dt*1.4f);
    }
    const float speed=4.35f*dt/fmaxf(1,hypotf(dx,dz));
    const Vec before=w->foot;
    float x=before.x+dx*speed,z=before.z+dz*speed,dist;
    Waypoint p=valley_project(v,x,z,&dist);
    const float floor=valley_height(v,x,z);
    // Reject high steps and leaving the authored corridor; no unbuilt land
    // or bounding-box edge is presented as another playable stretch.
    if(dist<=26.f && inside(&v->near,x,z) && floor-before.y<.37f && floor-before.y>-.65f) {
        w->foot=vec(x,floor,z);w->mark=p.metre;
        const float moved=hypotf(x-before.x,z-before.z);
        w->walked+=moved;
        w->pace+=(moved/fmaxf(dt,.001f)-w->pace)*fminf(1,dt*12);
    } else {
        w->pace*=fmaxf(0,1-dt*12);
        p=valley_project(v,w->foot.x,w->foot.z,&dist);
    }
    w->step_phase=fmodf(w->step_phase+w->pace*dt*3.1f,6.2831853f);
    // Near a winding route, never jump checkpoints from a single point sample.
    if (p.metre>w->progress && p.metre-w->progress<22.f && dist<11.f)w->progress=p.metre;
    if(!w->finished && p.metre>=end-.75f && w->progress>=end-.75f && dist<=6.f) {
        w->finished=1;w->assisted=0;
        printf("LONGWANG complete progress=%.1fm walked=%.1fm tiles=%u x=%.2f y=%.2f z=%.2f\n",
            w->progress,w->walked,w->tile_transitions,w->foot.x,w->foot.y,w->foot.z);fflush(stdout);
    }
    tile(w);
}

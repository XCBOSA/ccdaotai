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
    if (fread(h,1,32,f)!=32) { fclose(f);return 0; }
    const int wide=!memcmp(h,"LWG2",4);
    if(!wide&&memcmp(h,"LWG1",4)){fclose(f);return 0;}
    Height g={.x=(int32_t)u32(h+8),.z=(int32_t)u32(h+12),.w=u16(h+4),.h=u16(h+6),
        .step=f32(h+16),.base=f32(h+20)};
    unsigned cells=g.w*g.h;
    if (g.w<2 || g.h<2 || g.w>513 || g.h>513 || (g.w-1)%32 || (g.h-1)%32 ||
        cells!=u32(h+24) || u32(h+28) || fabs((double)g.x)>10000 || fabs((double)g.z)>10000 ||
        !isfinite(g.base) || g.base<0 || g.base>9000 || g.step!=(wide?32.f:1.f)) {
        fclose(f);return 0;
    }
    g.samples=(int32_t *)malloc(cells*sizeof(*g.samples));
    if (!g.samples) { fclose(f);return 0; }
    unsigned char buf[1024];
    const unsigned item=wide?4:2,limit=(unsigned)sizeof buf/item;
    for (unsigned i=0;i<cells;) {
        const unsigned n=cells-i>limit?limit:cells-i;
        if(fread(buf,item,n,f)!=n){free(g.samples);fclose(f);return 0;}
        for(unsigned j=0;j<n;j++) {
            const int32_t height=wide?(int32_t)u32(buf+4*j):(int16_t)u16(buf+2*j);
            if(height< -1048576||height>1048576){free(g.samples);fclose(f);return 0;}
            g.samples[i+j]=height;
        }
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
static int load_extension(Valley *v) {
    FILE *f=fopen("Assets/route-extension.lwx","rb");
    if(!f)return 0;
    unsigned char b[16],raw[12+4*33*33];
    int ok=0;
    if(fread(b,1,sizeof b,f)!=sizeof b || memcmp(b,"LWX2",4) || u32(b+12))goto done;
    {
        const unsigned count=u32(b+4),tiles=u32(b+8);
        if(!count || count>WAYPOINT_LIMIT-v->intro_count || !tiles || tiles>EXTENSION_TILE_LIMIT)goto done;
        v->extension=(TrailTile *)malloc((size_t)tiles*sizeof *v->extension);
        if(!v->extension)goto done;
        v->extension_count=tiles;
        for(unsigned i=0;i<count;i++) {
            if(fread(raw,1,20,f)!=20)goto done;
            Waypoint p={f32(raw),f32(raw+4),f32(raw+8),f32(raw+12),f32(raw+16)};
            const float last=v->route[v->route_count-1].metre;
            // Extended route elevations can exceed 1023 m above the local datum.
            // Bound them to the same signed range as the referenced height grid.
            if(!inside(&v->far,p.x,p.z)||!isfinite(p.y)||fabsf(p.y)>32768.f||
               !isfinite(p.width)||p.width<.25f||p.width>8.f||!isfinite(p.metre)||
               p.metre<=last||p.metre>TRAIL_END_METRE+.1f||p.metre-last>2.1f)goto done;
            v->route[v->route_count++]=p;
        }
        if(fabsf(v->route[v->route_count-1].metre-TRAIL_END_METRE)>.1f)goto done;
        for(unsigned i=0;i<tiles;i++) {
            if(fread(raw,1,sizeof raw,f)!=sizeof raw)goto done;
            TrailTile *t=&v->extension[i];
            t->x=(int32_t)u32(raw);t->z=(int32_t)u32(raw+4);t->mark=f32(raw+8);
            if(t->x< -310||t->x>310||t->z< -310||t->z>310||
               !inside(&v->far,t->x*32.f,t->z*32.f)||!inside(&v->far,t->x*32.f+32,t->z*32.f+32)||
               !isfinite(t->mark)||t->mark<0||t->mark>TRAIL_END_METRE+.1f)goto done;
            if(i) {
                const TrailTile *prev=t-1;
                if(prev->z>t->z||(prev->z==t->z&&prev->x>=t->x))goto done;
            }
            for(unsigned j=0;j<33*33;j++) {
                const int32_t height=(int32_t)u32(raw+12+4*j);
                if(height< -1048576||height>1048576)goto done;
                t->heights[j]=height;
            }
        }
        ok=fgetc(f)==EOF&&!ferror(f);
    }
done:
    fclose(f);return ok;
}
int valley_load(Valley *v) {
    FILE *f=NULL;
    char header[80],extra;
    int ok=0;
    if (!load_height("Assets/valley-near.lwg",&v->near) ||
        !load_height("Assets/route-ridges.lwg",&v->far) ||
        v->near.step!=1.f || v->far.step!=32.f ||
        !inside(&v->far,v->near.x,v->near.z) ||
        !inside(&v->far,v->near.x+v->near.w-1,v->near.z+v->near.h-1) ||
        (v->near.w-1)*(v->near.h-1)/1024>TILE_LIMIT) goto fail;
    f=fopen("Assets/valley-path.txt","rb");
    if (!f) goto fail;
    ok=fgets(header,sizeof header,f) && strchr(header,'\n') &&
        sscanf(header,"LWPATH1 %u %u %c",&v->route_count,&v->creek_count,&extra)==2 &&
        v->route_count>=3 && v->route_count<=WAYPOINT_LIMIT &&
        v->creek_count>=3 && v->creek_count<=CREEK_LIMIT &&
        read_table(f,v->route,v->route_count,&v->near) && v->route[0].metre==0.f &&
        read_table(f,v->creek,v->creek_count,&v->near) && fgetc(f)==EOF && !ferror(f);
    fclose(f);
    if(ok) {
        v->intro_count=v->route_count;
        if(load_extension(v)) {
            for(unsigned i=0;i+1<v->route_count;i++) {
                const Waypoint a=v->route[i],b=v->route[i+1];
                const float dx=b.x-a.x,dz=b.z-a.z,d2=dx*dx+dz*dz;
                v->segments[i]=(TrailSegment){a.x,a.z,dx,dz,d2>=1e-6f?1.f/d2:0.f};
                TrailBounds *box=&v->boxes[i/ROUTE_BIN];
                if(i%ROUTE_BIN==0)*box=(TrailBounds){a.x,a.z,a.x,a.z};
                box->x0=fminf(box->x0,b.x);box->z0=fminf(box->z0,b.z);
                box->x1=fmaxf(box->x1,b.x);box->z1=fmaxf(box->z1,b.z);
            }
            return 1;
        }
    }
fail:
    valley_free(v);return 0;
}
void valley_free(Valley *v) {
    free(v->near.samples);free(v->far.samples);free(v->extension);memset(v,0,sizeof *v);
}
static float grid_height(const Height *g,float x,float z) {
    float u=clampf((x-g->x)/g->step,0,(float)g->w-1),v=clampf((z-g->z)/g->step,0,(float)g->h-1);
    unsigned i=(unsigned)u,j=(unsigned)v;
    if(i==g->w-1)i--;if(j==g->h-1)j--;
    const int32_t *p=g->samples+j*g->w+i;
    float a=p[0],b=p[1],c=p[g->w],d=p[g->w+1];u-=i;v-=j;
    return (u+v<=1 ? a+(b-a)*u+(c-a)*v : d+(c-d)*(1-u)+(b-d)*(1-v))/32.f;
}
const TrailTile *valley_tile(const Valley *v,int x,int z) {
    unsigned lo=0,hi=v->extension_count;
    while(lo<hi) {
        const unsigned i=lo+(hi-lo)/2;
        const TrailTile *t=&v->extension[i];
        if(t->z==z&&t->x==x)return t;
        if(t->z<z||(t->z==z&&t->x<x))lo=i+1;else hi=i;
    }
    return NULL;
}
int valley_has_detail(const Valley *v,float x,float z) {
    return inside(&v->near,x,z)||
        (inside(&v->far,x,z)&&valley_tile(v,(int)floorf(x/32),(int)floorf(z/32))!=NULL);
}
int valley_walkable(const Valley *v,float x,float z) {
    float distance;
    if(!inside(&v->far,x,z))return 0;
    if(valley_has_detail(v,x,z))return 1;
    valley_project_world(v,x,z,&distance);
    return distance<=TRAIL_RADIUS;
}
float valley_height(const Valley *v,float x,float z) {
    if(inside(&v->near,x,z))return grid_height(&v->near,x,z);
    if(inside(&v->far,x,z)) {
        const TrailTile *t=valley_tile(v,(int)floorf(x/32),(int)floorf(z/32));
        if(t) {
            const Height fine={t->x*32,t->z*32,33,33,1,v->near.base,(int32_t *)t->heights};
            return grid_height(&fine,x,z);
        }
    }
    return grid_height(&v->far,x,z);
}
void valley_sun_map(const Valley *v,float matrix[16]) {
    // Align the long atlas axis with the trail in the light plane so its
    // texels are spent on the valley corridor instead of empty corners.
    const Vec f=unit(vec(.51f,-.56f,.64f));
    const Waypoint a=v->route[0],b=v->route[v->intro_count-1];
    const Vec along=vec(b.x-a.x,b.y-a.y,b.z-a.z);
    const Vec r=unit(cross(f,along)),u=cross(r,f),axes[]={r,u,f};
    const float pad[]={38.f,40.f,95.f};
    memset(matrix,0,16*sizeof *matrix);
    for(int i=0;i<3;i++) {
        float min=INFINITY,max=-INFINITY;
        for(unsigned j=0;j<v->intro_count;j++) {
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
static unsigned route_segment(const Valley *v,float metre) {
    unsigned a=0,b=v->route_count-1;
    while(a+1<b) {
        unsigned p=(a+b)/2;
        if (v->route[p].metre<=metre) a=p;else b=p;
    }
    return a;
}
Waypoint valley_at(const Valley *v,float metre) {
    const unsigned i=route_segment(v,metre);
    const Waypoint x=v->route[i],y=v->route[i+1];
    return mix(x,y,clampf((metre-x.metre)/(y.metre-x.metre),0,1));
}
CampSite valley_camp(const Valley *v,int high) {
    const float at=high?TRAIL_END_METRE:TRAIL_CAMP_METRE;
    const Waypoint p=valley_at(v,at),a=valley_at(v,at-2),b=valley_at(v,at+2);
    const Vec u=unit(vec(b.x-a.x,0,b.z-a.z)),n=vec(u.z,0,-u.x);
    const Vec center=plus(vec(p.x,p.y,p.z),n,high?-6:8);
    Vec water=plus(center,n,high?-12:11);
    water.y=p.y-.9f;
    return (CampSite){center,u,n,water,high?14.f:12.f,high?8.f:7.f};
}
float valley_camp_shape(CampSite c,float x,float z) {
    const Vec q=vec(x-c.center.x,0,z-c.center.z);
    return hypotf(dot(q,c.along)/c.length,dot(q,c.side)/c.width);
}
static int landmark_clear(const Valley *v,float x,float z,float mark) {
    if(mark<25.f) {
        const Waypoint a=valley_at(v,0),b=valley_at(v,8);
        const Vec along=unit(vec(b.x-a.x,0,b.z-a.z)),side=vec(-along.z,0,along.x);
        const Vec d=vec(x-a.x,0,z-a.z);
        if(fabsf(dot(d,along)-6.2f)<3.5f&&fabsf(dot(d,side)-8.2f)<3.4f)return 0;
    }
    if(fabsf(mark-TRAIL_CAMP_METRE)<33.f) {
        const CampSite c=valley_camp(v,0);
        const Vec d=vec(x-c.center.x,0,z-c.center.z);
        const float u=dot(d,c.along),n=dot(d,c.side);
        if(fabsf(u)<3.57f && (fabsf(n+3.8f)<.58f||fabsf(n-3.2f)<.67f))return 0;
    }
    return 1;
}
static Waypoint project(const Valley *v,float x,float z,unsigned begin,unsigned last,float *distance) {
    float best=1e20f,amount=0;unsigned closest=begin;
    for(unsigned i=begin;i<last;i++) {
        const TrailSegment *s=&v->segments[i];
        if(s->inverse_length_squared<=0)continue;
        const float px=x-s->x,pz=z-s->z;
        const float progress=(px*s->dx+pz*s->dz)*s->inverse_length_squared;
        const float t=progress<0?0:progress>1?1:progress;
        const float ax=px-s->dx*t,az=pz-s->dz*t,d=ax*ax+az*az;
        if(d<best){best=d;closest=i;amount=t;}
    }
    *distance=sqrtf(best);return mix(v->route[closest],v->route[closest+1],amount);
}
Waypoint valley_project(const Valley *v,float x,float z,float *distance) {
    return project(v,x,z,0,v->intro_count-1,distance);
}
Waypoint valley_project_near(const Valley *v,float x,float z,float mark,float range,float *distance) {
    const unsigned a=route_segment(v,mark-range),b=route_segment(v,mark+range);
    return project(v,x,z,a,b+1,distance);
}
Waypoint valley_project_world(const Valley *v,float x,float z,float *distance) {
    Waypoint result=v->route[0];
    float closest=1.e10f;
    for(unsigned a=0;a+1<v->route_count;a+=ROUTE_BIN) {
        const TrailBounds *b=&v->boxes[a/ROUTE_BIN];
        const float dx=x<b->x0?b->x0-x:x>b->x1?x-b->x1:0;
        const float dz=z<b->z0?b->z0-z:z>b->z1?z-b->z1:0;
        if(dx*dx+dz*dz>=closest*closest)continue;
        const unsigned end=(a+ROUTE_BIN<v->route_count)?a+ROUTE_BIN:v->route_count-1;
        float near;
        Waypoint p=project(v,x,z,a,end,&near);
        if(near<closest){closest=near;result=p;}
    }
    *distance=closest;return result;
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
        .yaw=atan2f(b.x-a.x,a.z-b.z),.pitch=-.10f,
        .heading=atan2f(b.x-a.x,a.z-b.z),.speed=1,.third_person=1};
    tile(w);
}
int walker_teleport(Walker *w,const Valley *v,float x,float z) {
    if(!valley_walkable(v,x,z))return 0;
    float distance;
    const Waypoint point=valley_project_world(v,x,z,&distance);
    if(!landmark_clear(v,x,z,point.metre))return 0;
    w->foot=vec(x,valley_height(v,x,z),z);w->mark=w->progress=point.metre;
    w->assisted=w->finished=0;w->pace=w->step_phase=0;
    const Waypoint target=valley_at(v,fminf(point.metre+9,TRAIL_END_METRE));
    if(hypotf(target.x-x,target.z-z)>1)w->yaw=w->heading=atan2f(target.x-x,z-target.z);
    tile(w);return 1;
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
    const float speed=TRAIL_PACE*dt/fmaxf(1,hypotf(dx,dz));
    const Vec before=w->foot;
    float x=before.x+dx*speed,z=before.z+dz*speed,dist;
    Waypoint p=valley_project_near(v,x,z,w->mark,78.f,&dist);
    if(dist>95.f && !w->assisted)p=valley_project_world(v,x,z,&dist);
    const float floor=valley_height(v,x,z);
    if(dist<=TRAIL_RADIUS && inside(&v->far,x,z) && floor-before.y<.37f && floor-before.y>-.65f
       && landmark_clear(v,x,z,p.metre)) {
        w->foot=vec(x,floor,z);w->mark=p.metre;
        const float moved=hypotf(x-before.x,z-before.z);
        w->walked+=moved;
        w->pace+=(moved/fmaxf(dt,.001f)-w->pace)*fminf(1,dt*12);
        if(moved>.0005f) {
            const float facing=atan2f(x-before.x,before.z-z);
            w->heading+=clampf(remainderf(facing-w->heading,6.2831853f),-dt*10.f,dt*10.f);
        }
    } else {
        w->pace*=fmaxf(0,1-dt*12);
        p=valley_project_near(v,w->foot.x,w->foot.z,w->mark,78.f,&dist);
    }
    w->step_phase=fmodf(w->step_phase+w->pace*dt*(6.2831853f/1.42f),6.2831853f);
    // Near a winding route, never jump checkpoints from a single point sample.
    if (p.metre>w->progress && p.metre-w->progress<22.f && dist<11.f)w->progress=p.metre;
    if(!w->finished && p.metre>=end-.75f && w->progress>=end-.75f && dist<=6.f) {
        w->finished=1;w->assisted=0;
        printf("LONGWANG complete progress=%.1fm walked=%.1fm tiles=%u x=%.2f y=%.2f z=%.2f\n",
            w->progress,w->walked,w->tile_transitions,w->foot.x,w->foot.y,w->foot.z);fflush(stdout);
    }
    tile(w);
}
void walker_tick(Walker *w,const Valley *v,float front,float side) {
    const unsigned steps=w->speed<1?1:w->speed>20?20:w->speed;
    for(unsigned i=0;i<steps;i++)walker_step(w,v,front,side,1.f/60.f);
}

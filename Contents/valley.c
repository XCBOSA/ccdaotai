#include "valley.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const TrailLandmark valley_landmarks[]={AOTAI_UPPER_LANDMARKS};
const unsigned valley_landmark_count=sizeof valley_landmarks/sizeof *valley_landmarks;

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
    if (g.w<2 || g.h<2 || g.w>(wide?2049:513) || g.h>(wide?1025:513) || (g.w-1)%32 || (g.h-1)%32 ||
        cells!=u32(h+24) || u32(h+28) || fabs((double)g.x)>65536 || fabs((double)g.z)>65536 ||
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
static int load_scree(Valley *v) {
    const Height *g=&v->far;
    FILE *f=fopen("Assets/aotai-scree.lwr","rb");
    if(!f)return 0;
    unsigned char h[24];
    const size_t cells=(size_t)g->w*g->h;
    int ok=0;
    if(fread(h,1,sizeof h,f)==sizeof h && !memcmp(h,"LWR1",4) &&
        u16(h+4)==g->w && u16(h+6)==g->h && (int32_t)u32(h+8)==g->x &&
        (int32_t)u32(h+12)==g->z && u32(h+16)==(uint32_t)g->step && u32(h+20)==cells) {
        v->scree=(uint8_t *)malloc(cells);
        ok=v->scree && fread(v->scree,1,cells,f)==cells && fgetc(f)==EOF && !ferror(f);
    }
    fclose(f);return ok;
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
               p.metre<=last||p.metre>TRAIL_2900_METRE+.1f||p.metre-last>2.1f)goto done;
            v->route[v->route_count++]=p;
        }
        if(fabsf(v->route[v->route_count-1].metre-TRAIL_2900_METRE)>.1f)goto done;
        for(unsigned i=0;i<tiles;i++) {
            if(fread(raw,1,sizeof raw,f)!=sizeof raw)goto done;
            TrailTile *t=&v->extension[i];
            t->x=(int32_t)u32(raw);t->z=(int32_t)u32(raw+4);t->mark=f32(raw+8);
            if(t->x< -310||t->x>310||t->z< -310||t->z>310||
               !inside(&v->far,t->x*32.f,t->z*32.f)||!inside(&v->far,t->x*32.f+32,t->z*32.f+32)||
               !isfinite(t->mark)||t->mark<0||t->mark>TRAIL_2900_METRE+.1f)goto done;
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
static int load_upper(Valley *v) {
    FILE *f=fopen("Assets/aotai-upper.lwa","rb");
    if(!f)return 0;
    unsigned char header[16],raw[12+2*17*17];
    int ok=0;
    if(fread(header,1,sizeof header,f)!=sizeof header||memcmp(header,"LWA2",4)||u32(header+12))goto done;
    {
    const unsigned points=u32(header+4),tiles=u32(header+8);
    if(!points||points>WAYPOINT_LIMIT-v->route_count||!tiles||tiles>UPPER_TILE_LIMIT)goto done;
    for(unsigned i=0;i<points;i++){
        if(fread(raw,1,20,f)!=20)goto done;
        const Waypoint p={f32(raw),f32(raw+4),f32(raw+8),f32(raw+12),f32(raw+16)};
        const Waypoint before=v->route[v->route_count-1];
        if(!inside(&v->far,p.x,p.z)||!isfinite(p.y)||fabsf(p.y)>2048||
           !isfinite(p.width)||p.width<.25f||p.width>8.f||!isfinite(p.metre)||
           p.metre<=before.metre||p.metre-before.metre>4.1f||p.metre>TRAIL_END_METRE+.02f||
           hypotf(before.x-p.x,before.z-p.z)>4.5f)goto done;
        v->route[v->route_count++]=p;
    }
    if(fabsf(v->route[v->route_count-1].metre-TRAIL_END_METRE)>.02f)goto done;
    v->upper=(UpperTile *)malloc(tiles*sizeof *v->upper);
    if(!v->upper)goto done;
    for(unsigned i=0;i<tiles;i++){
        if(fread(raw,1,sizeof raw,f)!=sizeof raw)goto done;
        UpperTile *t=&v->upper[i];
        t->x=(int16_t)u16(raw);t->z=(int16_t)u16(raw+2);t->mark=f32(raw+4);
        if(!inside(&v->far,t->x*32.f,t->z*32.f)||
           !inside(&v->far,t->x*32.f+32,t->z*32.f+32)||
           !isfinite(t->mark)||t->mark<TRAIL_2900_METRE-1.f||t->mark>TRAIL_END_METRE+.02f)goto done;
        if(i&&(t[-1].z>t->z||(t[-1].z==t->z&&t[-1].x>=t->x)))goto done;
        t->forest=raw[8];t->shrub=raw[9];t->grass=raw[10];t->talus=raw[11];t->branch=0;
        for(unsigned j=0;j<17*17;j++)t->heights[j]=(int16_t)u16(raw+12+2*j);
        const int rx=(t->x*32-v->far.x)/REGION_SIZE,rz=(t->z*32-v->far.z)/REGION_SIZE;
        if(rx<0||rx>=64||rz<0||rz>=32)goto done;
        v->upper_regions[rz*64+rx]=1;
    }
    v->upper_count=tiles;
    ok=fgetc(f)==EOF&&!ferror(f);
    }
done:
    fclose(f);return ok;
}
static int load_branches(Valley *v) {
    FILE *f=fopen("Assets/aotai-branches.lwb","rb");
    if(!f)return 0;
    uint8_t header[36],raw[590];
    UpperTile *tiles=NULL,*merged=NULL;
    int ok=0;
    {
    if(fread(header,1,sizeof header,f)!=sizeof header||memcmp(header,"LWB3",4))goto done;
    const unsigned extra=u32(header+12);
    const float junction=f32(header+16);
    v->channel_count=u32(header+20);
    v->ford_count=u32(header+24);v->rope_count=u32(header+28);v->tunnel_waypoint=u32(header+32);
    if(!isfinite(junction)||fabsf(junction-29565.31f)>250.f||!extra||extra>UPPER_TILE_LIMIT||
       !v->channel_count||v->channel_count>CHANNEL_LIMIT||v->ford_count<5||v->ford_count>FORD_LIMIT||
       v->rope_count<2||v->rope_count>ROPE_LIMIT)goto done;
    const Waypoint main=valley_at(v,junction);
    for(unsigned branch=0;branch<BRANCH_COUNT;branch++){
        ValleyBranch *b=&v->branches[branch];
        b->count=u32(header+4+branch*4);
        if(b->count<2||b->count>BRANCH_POINT_LIMIT)goto done;
        b->points=(Waypoint *)malloc(b->count*sizeof *b->points);
        b->boxes=(TrailBounds *)calloc((b->count+ROUTE_BIN-1)/ROUTE_BIN,sizeof *b->boxes);
        if(!b->points||!b->boxes)goto done;
        for(unsigned i=0;i<b->count;i++){
            if(fread(raw,1,20,f)!=20)goto done;
            const Waypoint p={f32(raw),f32(raw+4),f32(raw+8),f32(raw+12),f32(raw+16)};
            if(!inside(&v->far,p.x,p.z)||!isfinite(p.y)||fabsf(p.y)>2000||
               !isfinite(p.width)||p.width<.5f||p.width>5||!isfinite(p.metre))goto done;
            if(!i){
                if(p.metre!=0||hypotf(p.x-main.x,p.z-main.z)>.08f||fabsf(p.y-main.y)>.08f)goto done;
                b->extent=(TrailBounds){p.x,p.z,p.x,p.z};
            }else {
                const Waypoint a=b->points[i-1];
                if(p.metre<=a.metre||p.metre-a.metre>2.1f||hypotf(p.x-a.x,p.z-a.z)>2.1f)goto done;
                const unsigned k=i-1;
                TrailBounds *q=&b->boxes[k/ROUTE_BIN];
                if(k%ROUTE_BIN==0)*q=(TrailBounds){a.x,a.z,a.x,a.z};
                q->x0=fminf(q->x0,p.x);q->z0=fminf(q->z0,p.z);
                q->x1=fmaxf(q->x1,p.x);q->z1=fmaxf(q->z1,p.z);
            }
            b->extent.x0=fminf(b->extent.x0,p.x);b->extent.x1=fmaxf(b->extent.x1,p.x);
            b->extent.z0=fminf(b->extent.z0,p.z);b->extent.z1=fmaxf(b->extent.z1,p.z);
            b->points[i]=p;
        }
        if(!inside(&v->far,b->extent.x0-TRAIL_RADIUS,b->extent.z0-TRAIL_RADIUS)||
           !inside(&v->far,b->extent.x1+TRAIL_RADIUS,b->extent.z1+TRAIL_RADIUS))goto done;
    }
    for(unsigned branch=0;branch<BRANCH_COUNT;branch++){
        ValleyBranch *b=&v->branches[branch];
        if(fread(raw,1,28,f)!=28)goto done;
        b->viewpoint=u32(raw);
        b->cascade_top=vec(f32(raw+4),f32(raw+20),f32(raw+8));
        b->cascade_bottom=vec(f32(raw+12),f32(raw+24),f32(raw+16));
        if(b->viewpoint>=b->count||!inside(&v->far,b->cascade_top.x,b->cascade_top.z)||
           !inside(&v->far,b->cascade_bottom.x,b->cascade_bottom.z)||
           !isfinite(b->cascade_top.y)||!isfinite(b->cascade_bottom.y)||
           fabsf(b->cascade_top.y)>2000||fabsf(b->cascade_bottom.y)>2000||
           b->cascade_top.y<=b->cascade_bottom.y||
           hypotf(b->cascade_top.x-b->cascade_bottom.x,b->cascade_top.z-b->cascade_bottom.z)>34)goto done;
    }
    if(v->tunnel_waypoint<4||v->tunnel_waypoint>=v->branches[1].count-4)goto done;
    for(unsigned i=0;i<v->ford_count;i++){
        if(fread(raw,1,4,f)!=4)goto done;
        v->fords[i]=u32(raw);
        if(v->fords[i]>=v->branches[0].count||(i&&v->fords[i-1]>=v->fords[i]))goto done;
    }
    for(unsigned i=0;i<v->rope_count;i++){
        if(fread(raw,1,8,f)!=8)goto done;
        const unsigned a=u32(raw),b=u32(raw+4);
        if(a>=b||b>=v->branches[0].count||(i&&v->ropes[i-1].end>=a)||
           v->branches[0].points[a].y-v->branches[0].points[b].y<2.9f)goto done;
        v->ropes[i]=(RopeEdge){a,b};
    }
    v->channels=(ValleyChannel *)calloc(v->channel_count,sizeof *v->channels);
    if(!v->channels)goto done;
    for(unsigned i=0;i<v->channel_count;i++){
        ValleyChannel *p=&v->channels[i];
        if(fread(raw,1,4,f)!=4)goto done;
        p->count=u32(raw);
        if(p->count<2||p->count>CHANNEL_KNOT_LIMIT)goto done;
        for(unsigned j=0;j<p->count;j++){
            if(fread(raw,1,16,f)!=16)goto done;
            const Waypoint a={f32(raw),f32(raw+4),f32(raw+8),f32(raw+12),0};
            if(!inside(&v->far,a.x,a.z)||!isfinite(a.y)||fabsf(a.y)>2000||
               !isfinite(a.width)||a.width<.6f||a.width>5||
               (j&&hypotf(a.x-p->points[j-1].x,a.z-p->points[j-1].z)>5.2f))goto done;
            p->points[j]=a;
        }
    }
    tiles=(UpperTile *)malloc(extra*sizeof *tiles);
    merged=(UpperTile *)malloc((v->upper_count+extra)*sizeof *merged);
    if(!tiles||!merged)goto done;
    for(unsigned i=0;i<extra;i++){
        if(fread(raw,1,sizeof raw,f)!=sizeof raw)goto done;
        UpperTile *t=&tiles[i];
        t->x=(int16_t)u16(raw);t->z=(int16_t)u16(raw+2);t->mark=f32(raw+4);
        t->forest=raw[8];t->shrub=raw[9];t->grass=raw[10];t->talus=0;t->branch=raw[11];
        if(!t->branch||t->branch>BRANCH_COUNT||!isfinite(t->mark)||t->mark<0||
           t->mark>v->branches[t->branch-1].points[v->branches[t->branch-1].count-1].metre||
           !inside(&v->far,t->x*32.f,t->z*32.f)||!inside(&v->far,t->x*32.f+32,t->z*32.f+32)||
           (i&&(t[-1].z>t->z||(t[-1].z==t->z&&t[-1].x>=t->x))))goto done;
        for(unsigned j=0;j<17*17;j++)t->heights[j]=(int16_t)u16(raw+12+2*j);
        const int rx=(t->x*32-v->far.x)/REGION_SIZE,rz=(t->z*32-v->far.z)/REGION_SIZE;
        if(rx<0||rx>=64||rz<0||rz>=32)goto done;
        v->upper_regions[rz*64+rx]=1;
    }
    if(fgetc(f)!=EOF||ferror(f))goto done;
    unsigned a=0,b=0,n=0;
    while(a<v->upper_count||b<extra){
        const UpperTile *l=a<v->upper_count?&v->upper[a]:NULL,*r=b<extra?&tiles[b]:NULL;
        if(l&&r&&l->z==r->z&&l->x==r->x){merged[n++]=tiles[b++];a++;continue;}
        if(!r||(l&&(l->z<r->z||(l->z==r->z&&l->x<r->x))))merged[n++]=v->upper[a++];
        else merged[n++]=tiles[b++];
    }
    free(v->upper);v->upper=merged;merged=NULL;v->upper_count=n;v->branch_junction=junction;ok=1;
    }
done:
    free(tiles);free(merged);fclose(f);return ok;
}
static int load_sites(Valley *v) {
    FILE *f=fopen("Assets/aotai-landmarks.lsm","rb");
    if(!f)return 0;
    unsigned char raw[32];
    int ok=0;
    if(fread(raw,1,16,f)!=16||memcmp(raw,"LSM1",4)||u32(raw+8)||u32(raw+12))goto done;
    {
    const unsigned count=u32(raw+4);
    if(!count||count>SITE_PART_LIMIT)goto done;
    size_t offset=16+32*count;
    for(unsigned i=0;i<count;i++){
        if(fread(raw,1,32,f)!=32)goto done;
        SitePart p={.origin={f32(raw+16),f32(raw+20),f32(raw+24)},.radius=f32(raw+28),
            .vertices=u32(raw),.indices=u32(raw+4),.offset=u32(raw+8),.water=u32(raw+12)};
        if(!p.vertices||p.vertices>35003||!p.indices||p.indices>99000||p.indices%3||
           p.offset!=offset||p.water>1||!isfinite(p.radius)||p.radius<1.f||p.radius>1450.f||
           !inside(&v->far,p.origin.x,p.origin.z)||!isfinite(p.origin.y)||fabsf(p.origin.y)>3000.f)goto done;
        offset+=p.vertices*12u+p.indices*2u;
        if(offset>90u*1024u*1024u)goto done;
        v->site_parts[i]=p;
    }
    if(fseek(f,0,SEEK_END)||ftell(f)!=(long)offset)goto done;
    v->site_count=count;ok=1;
    }
done:
    fclose(f);return ok;
}
static int load_collision(Valley *v) {
    FILE *f=fopen("Assets/aotai-collision.lwc","rb");
    if(!f)return 0;
    unsigned char raw[516];int ok=0;
    if(fread(raw,1,16,f)!=16||memcmp(raw,"LWC1",4)||u32(raw+8)||u32(raw+12))goto done;
    {
        const unsigned count=u32(raw+4);
        if(!count||count>COLLISION_TILE_LIMIT)goto done;
        v->collision=(CollisionTile *)malloc(count*sizeof *v->collision);
        if(!v->collision)goto done;
        for(unsigned i=0;i<count;i++){
            if(fread(raw,1,sizeof raw,f)!=sizeof raw)goto done;
            CollisionTile *t=&v->collision[i];
            t->x=(int16_t)u16(raw);t->z=(int16_t)u16(raw+2);
            if(!inside(&v->far,t->x*8.f,t->z*8.f)||
               (i&&(t[-1].z>t->z||(t[-1].z==t->z&&t[-1].x>=t->x))))goto done;
            for(unsigned j=0;j<256;j++)t->heights[j]=(int16_t)u16(raw+4+2*j);
        }
        v->collision_count=count;ok=fgetc(f)==EOF&&!ferror(f);
    }
done:
    fclose(f);return ok;
}
int valley_load(Valley *v) {
    FILE *f=NULL;
    char header[80],extra;
    int ok=0;
    if (!load_height("Assets/valley-near.lwg",&v->near) ||
        !load_height("Assets/aotai-wide.lwg",&v->far) ||
        v->near.step!=1.f || v->far.step!=32.f ||
        v->far.x%REGION_SIZE || v->far.z%REGION_SIZE ||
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
        if(load_scree(v)&&load_extension(v)&&load_upper(v)&&load_branches(v)&&load_sites(v)&&load_collision(v)) {
            if(v->site_count+BRANCH_COUNT+v->channel_count+v->rope_count+1>SITE_PART_LIMIT)goto fail;
            v->branch_site_first=v->site_count;
            for(unsigned i=0;i<BRANCH_COUNT;i++){
                const Vec top=v->branches[i].cascade_top,bottom=v->branches[i].cascade_bottom;
                v->site_parts[v->site_count++]=(SitePart){.origin=plus(top,plus(bottom,top,-1),.5f),.radius=70};
            }
            for(unsigned i=0;i<v->channel_count;i++){
                const ValleyChannel *c=&v->channels[i];
                const Waypoint p=c->points[c->count/2];
                v->site_parts[v->site_count++]=(SitePart){.origin=vec(p.x,p.y,p.z),.radius=100,.water=1};
            }
            v->adventure_site_first=v->site_count;
            for(unsigned i=0;i<v->rope_count;i++)
                v->site_parts[v->site_count++]=(SitePart){.origin=valley_rope_point(v,i,.5f),.radius=35};
            const Waypoint *knot=v->branches[1].points+v->tunnel_waypoint;
            Vec side=unit(vec(knot[-3].z-knot[3].z,0,knot[3].x-knot[-3].x));
            if(valley_height(v,knot->x+side.x*18,knot->z+side.z*18)<
               valley_height(v,knot->x-side.x*18,knot->z-side.z*18))side=plus(vec(0,0,0),side,-1);
            const Vec approach=plus(vec(knot->x,0,knot->z),side,3.f);
            v->tunnel=(ValleyTunnel){.mouth=vec(approach.x,valley_height(v,approach.x,approach.z),approach.z),
                .axis=side,.length=19,.half_width=2.05f};
            v->site_parts[v->site_count++]=(SitePart){.origin=plus(v->tunnel.mouth,side,9.5f),.radius=28};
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
    free(v->near.samples);free(v->far.samples);free(v->extension);free(v->upper);free(v->collision);
    free(v->scree);
    free(v->channels);
    for(unsigned i=0;i<BRANCH_COUNT;i++){free(v->branches[i].points);free(v->branches[i].boxes);}
    memset(v,0,sizeof *v);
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
const UpperTile *valley_upper_tile(const Valley *v,int x,int z) {
    unsigned lo=0,hi=v->upper_count;
    while(lo<hi){
        const unsigned i=lo+(hi-lo)/2;
        const UpperTile *t=&v->upper[i];
        if(t->x==x&&t->z==z)return t;
        if(t->z<z||(t->z==z&&t->x<x))lo=i+1;else hi=i;
    }
    return NULL;
}
int valley_has_upper_region(const Valley *v,int rx,int rz) {
    rx-=v->far.x/REGION_SIZE;rz-=v->far.z/REGION_SIZE;
    return rx>=0&&rx<64&&rz>=0&&rz<32&&v->upper_regions[rz*64+rx];
}
int valley_has_lower_detail(const Valley *v,float x,float z) {
    return inside(&v->near,x,z)||
        (inside(&v->far,x,z)&&valley_tile(v,(int)floorf(x/32),(int)floorf(z/32))!=NULL);
}
int valley_has_detail(const Valley *v,float x,float z) {
    return valley_has_lower_detail(v,x,z)||(inside(&v->far,x,z)&&
        valley_upper_tile(v,(int)floorf(x/32),(int)floorf(z/32))!=NULL);
}
int valley_walkable(const Valley *v,float x,float z) {
    float distance;
    if(!inside(&v->far,x,z))return 0;
    if(valley_has_detail(v,x,z))return 1;
    valley_project_world(v,x,z,&distance);
    if(distance<=TRAIL_RADIUS)return 1;
    distance=TRAIL_RADIUS+.01f;
    Waypoint point;
    return valley_nearest_branch(v,x,z,&distance,&point)!=0&&distance<=TRAIL_RADIUS;
}
float valley_height(const Valley *v,float x,float z) {
    if(inside(&v->near,x,z))return grid_height(&v->near,x,z);
    if(inside(&v->far,x,z)) {
        const TrailTile *t=valley_tile(v,(int)floorf(x/32),(int)floorf(z/32));
        if(t) {
            const Height fine={t->x*32,t->z*32,33,33,1,v->near.base,(int32_t *)t->heights};
            return grid_height(&fine,x,z);
        }
        const UpperTile *tile=valley_upper_tile(v,(int)floorf(x/32),(int)floorf(z/32));
        if(tile){
            const float a=clampf((x-tile->x*32.f)*.5f,0,16),b=clampf((z-tile->z*32.f)*.5f,0,16);
            const unsigned i=(unsigned)fminf(a,15),j=(unsigned)fminf(b,15);
            const int16_t *p=tile->heights+j*17+i;
            const float u=a-i,w=b-j;
            return (u+w<=1?p[0]+(p[1]-p[0])*u+(p[17]-p[0])*w:
                p[18]+(p[17]-p[18])*(1-u)+(p[1]-p[18])*(1-w))/16.f;
        }
    }
    return grid_height(&v->far,x,z);
}
float valley_far_height(const Valley *v,float x,float z) {return grid_height(&v->far,x,z);}
float valley_scree(const Valley *v,float x,float z) {
    const Height *g=&v->far;
    if(!v->scree || !inside(g,x,z))return 0.f;
    const float u=(x-g->x)/g->step,w=(z-g->z)/g->step;
    const unsigned i=(unsigned)fminf(u,g->w-2),j=(unsigned)fminf(w,g->h-2);
    const uint8_t *p=v->scree+j*g->w+i;
    const float a=u-i,b=w-j;
    const float n=p[0]+(p[1]-p[0])*a,s=p[g->w]+(p[g->w+1]-p[g->w])*a;
    return (n+(s-n)*b)/255.f;
}
float valley_surface(const Valley *v,float x,float z) {
    if(valley_inside_tunnel(v,x,z)){
        const float d=(x-v->tunnel.mouth.x)*v->tunnel.axis.x+(z-v->tunnel.mouth.z)*v->tunnel.axis.z;
        return v->tunnel.mouth.y+d*.045f;
    }
    const float base=valley_height(v,x,z);
    if(!inside(&v->far,x,z))return base;
    const int tx=(int)floorf(x/8.f),tz=(int)floorf(z/8.f);
    unsigned lo=0,hi=v->collision_count;
    while(lo<hi){
        const unsigned i=lo+(hi-lo)/2;
        const CollisionTile *t=&v->collision[i];
        if(t->x==tx&&t->z==tz){
            const unsigned j=(unsigned)clampf((x-tx*8.f)*2.f,0,15);
            const unsigned k=(unsigned)clampf((z-tz*8.f)*2.f,0,15);
            return fmaxf(base,t->heights[k*16+j]/16.f);
        }
        if(t->z<tz||(t->z==tz&&t->x<tx))lo=i+1;else hi=i;
    }
    return base;
}
int valley_inside_tunnel(const Valley *v,float x,float z) {
    if(!(v->tunnel.length>0))return 0;
    const float dx=x-v->tunnel.mouth.x,dz=z-v->tunnel.mouth.z;
    if(dx*dx+dz*dz>480)return 0;
    const Vec axis=v->tunnel.axis;
    const float d=dx*axis.x+dz*axis.z,s=dx*axis.z-dz*axis.x;
    return d>=0 && d<=v->tunnel.length && fabsf(s)<v->tunnel.half_width;
}
static const float daye_shore[][2]={AOTAI_DAYEHAI_SHORE};
static const float erye_shore[][2]={AOTAI_ERYEHAI_SHORE};
static int in_shore(const float (*shore)[2],unsigned count,float x,float z) {
    int inside=0;
    for(unsigned i=0,j=count-1;i<count;j=i++){
        const float *a=shore[i],*b=shore[j];
        if((a[1]>z)!=(b[1]>z)&&x<(b[0]-a[0])*(z-a[1])/(b[1]-a[1])+a[0])
            inside=!inside;
    }
    return inside;
}
static int too_deep(const Valley *v,float x,float z,float floor) {
    for(unsigned i=0;i<BRANCH_COUNT;i++){
        const ValleyBranch *b=&v->branches[i];
        if(!b->count)continue;
        const Vec a=b->cascade_top,e=b->cascade_bottom;
        if(fabsf(x-e.x)>42||fabsf(z-e.z)>42)continue;
        const float dx=e.x-a.x,dz=e.z-a.z,d2=dx*dx+dz*dz;
        if(d2<.5f)continue;
        const float t=clampf(((x-a.x)*dx+(z-a.z)*dz)/d2,0.f,1.f);
        const float d=hypotf(x-a.x-t*dx,z-a.z-t*dz);
        if(d<(i==0?2.5f:3.45f)&&floor<=a.y+(e.y-a.y)*t+.35f)return 1;
    }
    if(fabsf(x-34646.f)<158.f&&fabsf(z+6451.35f)<158.f&&floor<1744.6f)
        return in_shore(daye_shore,sizeof daye_shore/sizeof *daye_shore,x,z);
    if(fabsf(x-34765.8f)<118.f&&fabsf(z+6962.f)<118.f&&floor<1799.6f)
        return in_shore(erye_shore,sizeof erye_shore/sizeof *erye_shore,x,z);
    return 0;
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
    const float at=high?TRAIL_2900_METRE:TRAIL_CAMP_METRE;
    const Waypoint p=valley_at(v,at),a=valley_at(v,at-2),b=valley_at(v,high?at:at+2);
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
static unsigned branch_segment(const ValleyBranch *b,float metre) {
    unsigned lo=0,hi=b->count-1;
    while(hi-lo>1){
        const unsigned mid=lo+(hi-lo)/2;
        if(metre<b->points[mid].metre)hi=mid;else lo=mid;
    }
    return lo;
}
Waypoint valley_branch_at(const Valley *v,unsigned branch,float metre) {
    if(branch<1||branch>BRANCH_COUNT||!v->branches[branch-1].count)return (Waypoint){0};
    const ValleyBranch *b=&v->branches[branch-1];
    const unsigned i=branch_segment(b,metre);
    const Waypoint a=b->points[i],c=b->points[i+1];
    return mix(a,c,clampf((metre-a.metre)/(c.metre-a.metre),0,1));
}
const char *valley_branch_name(unsigned branch) {
    return branch==1?"白云峡":branch==2?"核桃坪":"鳌太主线";
}
Waypoint valley_branch_project(const Valley *v,unsigned branch,float x,float z,float mark,float range,float *distance) {
    *distance=INFINITY;
    if(branch<1||branch>BRANCH_COUNT||!v->branches[branch-1].count)return (Waypoint){0};
    const ValleyBranch *b=&v->branches[branch-1];
    const unsigned lo=range>0?branch_segment(b,mark-range):0;
    const unsigned hi=range>0?branch_segment(b,mark+range)+1:b->count-1;
    float best=INFINITY;
    Waypoint found=b->points[lo];
    for(unsigned i=lo;i<hi;){
        const TrailBounds *q=&b->boxes[i/ROUTE_BIN];
        const unsigned stop=(i/ROUTE_BIN+1)*ROUTE_BIN;
        const float ax=x<q->x0?q->x0-x:x>q->x1?x-q->x1:0;
        const float az=z<q->z0?q->z0-z:z>q->z1?z-q->z1:0;
        if(ax*ax+az*az>=best){i=stop;continue;}
        for(;i<hi&&i<stop;i++){
            const Waypoint a=b->points[i],c=b->points[i+1];
            const float dx=c.x-a.x,dz=c.z-a.z,d2=dx*dx+dz*dz;
            if(d2<1.e-6f)continue;
            const float t=clampf(((x-a.x)*dx+(z-a.z)*dz)/d2,0.f,1.f);
            const float rx=x-a.x-dx*t,rz=z-a.z-dz*t;
            if(rx*rx+rz*rz<best){best=rx*rx+rz*rz;found=mix(a,c,t);}
        }
    }
    *distance=sqrtf(best);
    return found;
}
unsigned valley_nearest_branch(const Valley *v,float x,float z,float *distance,Waypoint *out) {
    unsigned id=0;
    for(unsigned i=1;i<=BRANCH_COUNT;i++){
        const ValleyBranch *b=&v->branches[i-1];
        const TrailBounds q=b->extent;
        if(!b->count||x<q.x0-*distance||x>q.x1+*distance||z<q.z0-*distance||z>q.z1+*distance)continue;
        float d;
        const Waypoint p=valley_branch_project(v,i,x,z,0,0,&d);
        if(d<*distance){*distance=d;*out=p;id=i;}
    }
    return id;
}
static void tile(Walker *w) {
    int x=(int)floorf(w->foot.x/TRAIL_TILE),z=(int)floorf(w->foot.z/TRAIL_TILE);
    if (w->visit_count && x==w->tile_x && z==w->tile_z)return;
    if(w->visit_count)w->tile_transitions++;
    w->visit_count++;w->tile_x=x;w->tile_z=z;
    printf("LONGWANG tile %d,%d mark=%.1fm walked=%.1fm transitions=%u\n",x,z,w->mark,w->walked,w->tile_transitions);
    fflush(stdout);
}
Vec valley_rope_point(const Valley *v,unsigned rope,float t) {
    if(rope>=v->rope_count)return vec(0,0,0);
    const Waypoint *p=v->branches[0].points;
    const RopeEdge edge=v->ropes[rope];
    const Waypoint w=valley_branch_at(v,1,p[edge.start].metre+
        (p[edge.end].metre-p[edge.start].metre)*clampf(t,0,1));
    return vec(w.x,valley_surface(v,w.x,w.z),w.z);
}
static int near_north_ford(const Valley *v,float x,float z) {
    for(unsigned i=0;i<v->ford_count;i++){
        const Waypoint p=v->branches[0].points[v->fords[i]];
        const float dx=x-p.x,dz=z-p.z;
        if(dx*dx+dz*dz<25.f)return 1;
    }
    return 0;
}
int walker_rope_available(const Walker *w,const Valley *v) {
    if(w->branch!=1||w->rope)return 0;
    for(unsigned i=0;i<v->rope_count;i++){
        if(w->rope_cooldown==i+1)continue;
        const RopeEdge e=v->ropes[i];
        const Waypoint a=v->branches[0].points[e.start],b=v->branches[0].points[e.end];
        const float m=w->branch_mark;
        if((m>a.metre-3.2f&&m<a.metre+1.5f&&hypotf(w->foot.x-a.x,w->foot.z-a.z)<=3.2f)||
           (m>b.metre-1.5f&&m<b.metre+3.2f&&hypotf(w->foot.x-b.x,w->foot.z-b.z)<=3.2f))
            return (int)i+1;
    }
    return 0;
}
int walker_start_rope(Walker *w,const Valley *v) {
    const unsigned rope=(unsigned)walker_rope_available(w,v);
    if(!rope)return 0;
    const RopeEdge e=v->ropes[rope-1];
    const float a=v->branches[0].points[e.start].metre,b=v->branches[0].points[e.end].metre;
    w->rope=rope;
    w->rope_direction=fabsf(w->branch_mark-a)<=fabsf(w->branch_mark-b)?1:-1;
    w->rope_position=w->rope_direction>0?0.f:1.f;
    w->detouring=w->assisted=0;
    printf("AOTAI rope %u begin direction=%d\n",rope,w->rope_direction);fflush(stdout);
    return 1;
}
static int rock_drop(const Walker *w,const Valley *v,unsigned branch,Waypoint dest,float gap) {
    if(branch!=1||gap>14.f)return 0;
    for(unsigned i=0;i<v->rope_count;i++){
        const RopeEdge edge=v->ropes[i];
        const Waypoint *p=v->branches[0].points;
        const float a=p[edge.start].metre,b=p[edge.end].metre;
        // Guard both directions. Hit the real ledge before the rope span,
        // and don't let ordinary assist walk along a rope-only segment.
        if(dest.metre>a+.20f&&dest.metre<b-.20f&&
           (!w->rope)&&(w->branch_mark<=a+.21f||w->branch_mark>=b-.21f))return 1;
    }
    return 0;
}
static void rope_step(Walker *w,const Valley *v,float dt) {
    const unsigned rope=w->rope-1;
    const RopeEdge edge=v->ropes[rope];
    const Waypoint *p=v->branches[0].points;
    const float a=p[edge.start].metre,b=p[edge.end].metre;
    const Vec goal=valley_rope_point(v,rope,w->rope_position);
    const float reach=hypotf(goal.x-w->foot.x,goal.z-w->foot.z);
    const Vec before=w->foot;
    if(reach>.085f && (w->rope_position==0.f||w->rope_position==1.f)){
        w->foot=plus(w->foot,plus(goal,w->foot,-1),fminf(1.f,dt*1.36f/reach));
    }else{
        w->rope_position=clampf(w->rope_position+dt*.92f*w->rope_direction/fmaxf(b-a,1.f),0,1);
        w->foot=valley_rope_point(v,rope,w->rope_position);
        // Stay balanced just off the rock while the legs take weight.
        w->foot.y+=.10f*sinf(w->rope_position*3.14159265f);
        w->branch_mark=a+(b-a)*w->rope_position;
        if((w->rope_direction>0&&w->rope_position>=1.f)||(w->rope_direction<0&&w->rope_position<=0.f)){
            printf("AOTAI rope %u complete\n",rope+1);fflush(stdout);
            w->rope_cooldown=w->rope;w->rope=0;w->assisted=0;
        }
    }
    const float h=hypotf(w->foot.x-before.x,w->foot.z-before.z);
    if(h>.001f){
        const float facing=atan2f(w->foot.x-before.x,before.z-w->foot.z);
        w->heading+=clampf(remainderf(facing-w->heading,6.2831853f),-6*dt,6*dt);
        if(!w->camera_dragging)w->yaw+=clampf(remainderf(facing-w->yaw,6.2831853f),-2*dt,2*dt);
    }
    w->walked+=h;w->pace=.62f;w->step_phase=fmodf(w->step_phase+dt*4.1f,6.2831853f);
    tile(w);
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
    Waypoint point=valley_project_world(v,x,z,&distance);
    const unsigned branch=valley_nearest_branch(v,x,z,&distance,&point);
    const float main_mark=branch?v->branch_junction:point.metre;
    const float floor=valley_inside_tunnel(v,x,z)?valley_surface(v,x,z):valley_height(v,x,z);
    if(!landmark_clear(v,x,z,main_mark)||too_deep(v,x,z,floor)||valley_surface(v,x,z)>floor+.32f)
        return 0;
    w->foot=vec(x,floor,z);w->mark=w->progress=main_mark;
    w->branch=branch;w->branch_mark=branch?point.metre:0.f;
    w->assisted=w->finished=w->detouring=0;w->pace=w->step_phase=0;
    w->rope=w->rope_cooldown=0;w->wet=0;
    w->detour_retry=0;
    const Waypoint target=branch?valley_branch_at(v,branch,point.metre+9):valley_at(v,fminf(point.metre+9,TRAIL_END_METRE));
    if(hypotf(target.x-x,target.z-z)>1)w->yaw=w->heading=atan2f(target.x-x,z-target.z);
    tile(w);return 1;
}
int walker_restore(Walker *w,const Valley *v,float x,float z,float mark,float progress,int finished) {
    const float end=v->route[v->route_count-1].metre;
    if(!isfinite(mark)||!isfinite(progress)||mark<0.f||mark>end||progress<0.f||progress>end||
       !valley_walkable(v,x,z))return 0;
    float off;
    const Waypoint point=valley_project_near(v,x,z,mark,78.f,&off);
    const float surface=valley_surface(v,x,z);
    // A route up several step-sized slabs can end well above the DEM;
    // restore the actual support surface rather than rejecting the pose.
    if(off>TRAIL_RADIUS||fabsf(point.metre-mark)>12.f||
       !isfinite(surface)||!landmark_clear(v,x,z,point.metre)||too_deep(v,x,z,surface))return 0;
    *w=(Walker){.foot=vec(x,surface,z),.mark=point.metre,.progress=progress,
       .speed=1,.third_person=1,.finished=finished&&progress>=end-.75f};
    tile(w);return 1;
}
int walker_restore_branch(Walker *w,const Valley *v,unsigned branch,float x,float z,float mark,float progress) {
    if(!branch||branch>BRANCH_COUNT||!isfinite(mark)||!isfinite(progress)||progress<0||
       progress>TRAIL_END_METRE||!valley_walkable(v,x,z))return 0;
    const ValleyBranch *b=&v->branches[branch-1];
    if(!b->count||mark<0||mark>b->points[b->count-1].metre)return 0;
    float gap;
    const Waypoint p=valley_branch_project(v,branch,x,z,mark,76,&gap);
    const float surface=valley_surface(v,x,z);
    if(gap>TRAIL_RADIUS||fabsf(p.metre-mark)>12||!isfinite(surface)||
       !landmark_clear(v,x,z,v->branch_junction)||too_deep(v,x,z,surface))return 0;
    *w=(Walker){.foot=vec(x,surface,z),.mark=v->branch_junction,.progress=progress,
        .branch=branch,.branch_mark=p.metre,.speed=1,.third_person=1};
    tile(w);return 1;
}
static int can_step(const Valley *v,Vec from,Vec to,float mark,int on_trail) {
    const float rise=on_trail?.57f:.37f,drop=on_trail?.78f:.65f;
    if(valley_inside_tunnel(v,from.x,from.z)&&!valley_inside_tunnel(v,to.x,to.z)){
        const float d=(to.x-v->tunnel.mouth.x)*v->tunnel.axis.x+(to.z-v->tunnel.mouth.z)*v->tunnel.axis.z;
        if(d>.35f)return 0; // Solid sides and a dead end, not a through-portal.
    }
    return inside(&v->far,to.x,to.z)&&to.y-from.y<rise&&to.y-from.y> -drop&&
        landmark_clear(v,to.x,to.z,mark)&&!too_deep(v,to.x,to.z,to.y);
}
int valley_navigation_step(const Valley *v,Vec from,Vec to,float mark) {
    return valley_walkable(v,to.x,to.z)&&fabsf(to.y-from.y)<=.30f&&
        to.y-valley_height(v,to.x,to.z)<=.25f&&can_step(v,from,to,mark,0);
}
static int detour_edge(const Valley *v,Vec a,Vec b,float mark) {
    // A diagonal can graze a corner of a half-metre solid cell. Sample
    // intermediate positions at the same stride as the walker.
    const unsigned count=(unsigned)ceilf(hypotf(a.x-b.x,a.z-b.z)/.025f);
    Vec last=a;
    for(unsigned i=1;i<=count;i++){
        const float t=i/(float)count,x=a.x+(b.x-a.x)*t,z=a.z+(b.z-a.z)*t;
        const Vec next=vec(x,i==count?b.y:valley_surface(v,x,z),z);
        if(!can_step(v,last,next,mark,1))return 0;
        last=next;
    }
    return 1;
}
static int plan_detour(Walker *w,const Valley *v) {
    // Search real support surfaces, not a teleport or a collision bypass.
    // A bounded patch is enough for a single scree step on the source trail.
    enum { SIDE=19, MID=9, COUNT=SIDE*SIDE, HOME=MID*SIDE+MID };
    const float step=.36f;
    Vec cells[COUNT];int16_t first[COUNT];uint16_t queue[COUNT];
    for(int j=0;j<SIDE;j++)for(int i=0;i<SIDE;i++){
        const unsigned k=j*SIDE+i;
        const float x=w->foot.x+(i-MID)*step,z=w->foot.z+(j-MID)*step;
        cells[k]=vec(x,valley_surface(v,x,z),z);first[k]=-1;
    }
    cells[HOME]=w->foot;first[HOME]=HOME;queue[0]=HOME;
    unsigned begin=0,end=1;
    float best=.60f;int target=-1;
    while(begin<end){
        const unsigned k=queue[begin++];
        const int gx=(int)(k%SIDE),gz=(int)(k/SIDE);
        const Vec a=cells[k];
        for(int j=gz-1;j<=gz+1;j++)for(int i=gx-1;i<=gx+1;i++){
            if(i<0||j<0||i>=SIDE||j>=SIDE)continue;
            const int q=j*SIDE+i;
            if(first[q]>=0)continue;
            const Vec b=cells[q];
            if(!detour_edge(v,a,b,w->mark))continue;
            first[q]=k==HOME?(int16_t)q:first[k];queue[end++]=(uint16_t)q;
            float dist;
            const Waypoint route=valley_project_near(v,b.x,b.z,w->mark,10.f,&dist);
            const float score=route.metre-w->mark-dist*.85f;
            if(dist<3.4f&&score>best){best=score;target=q;}
        }
    }
    if(target<0)return 0;
    w->detour=cells[first[target]];w->detouring=1;
    return 1;
}
void walker_step(Walker *w,const Valley *v,float front,float side,float dt) {
    if(w->rope){rope_step(w,v,dt);return;}
    if(w->rope_cooldown){
        const RopeEdge e=v->ropes[w->rope_cooldown-1];
        const Waypoint *p=v->branches[0].points;
        if(w->branch!=1||w->branch_mark<p[e.start].metre-4.4f||w->branch_mark>p[e.end].metre+4.4f)
            w->rope_cooldown=0;
    }
    const float end=v->route[v->route_count-1].metre;
    float dx=sinf(w->yaw)*front-cosf(w->yaw)*side;
    float dz=-cosf(w->yaw)*front-sinf(w->yaw)*side;
    const int assisted=w->assisted&&fabsf(front)+fabsf(side)<.1f&&(!w->finished||w->guide_direction);
    if(!assisted){w->detouring=0;w->detour_retry=0;}
    else if(w->detour_retry)w->detour_retry--;
    if (assisted) {
        const float at=w->branch?w->branch_mark:w->mark;
        const float dir=w->guide_direction<0?-1.f:1.f;
        float far=at+8.f*dir,near=at+1.3f*dir;
        if(w->guide_direction){
            far=dir>0?fminf(far,w->guide_limit):fmaxf(far,w->guide_limit);
            near=dir>0?fminf(near,w->guide_limit):fmaxf(near,w->guide_limit);
        }
        Waypoint look=w->branch?valley_branch_at(v,w->branch,far):valley_at(v,far);
        Waypoint next=w->branch?valley_branch_at(v,w->branch,near):valley_at(v,near);
        if(w->detouring&&hypotf(w->detour.x-w->foot.x,w->detour.z-w->foot.z)<.028f)w->detouring=0;
        if(w->detouring){next.x=w->detour.x;next.z=w->detour.z;}
        dx=next.x-w->foot.x;dz=next.z-w->foot.z;
        float length=hypotf(dx,dz);
        if(length>.001f){dx/=length;dz/=length;}
        if(!w->camera_dragging){
            float aim=atan2f(look.x-w->foot.x,w->foot.z-look.z);
            if(!w->branch&&!w->guide_direction&&end>TRAIL_2900_METRE&&end-w->mark<21.f){
                // At the end of guided walking, look toward the basin rather
                // than carrying the last uphill trail tangent into the ending.
                const float lake=atan2f(DAYEHAI_CENTER_X-w->foot.x,w->foot.z-DAYEHAI_CENTER_Z);
                const float blend=clampf((w->mark-end+21.f)/17.f,0.f,1.f);
                aim+=remainderf(lake-aim,6.2831853f)*blend;
                const float distance=hypotf(DAYEHAI_CENTER_X-w->foot.x,DAYEHAI_CENTER_Z-w->foot.z);
                const float pitch=clampf(atan2f(DAYEHAI_WATER_Y-w->foot.y-1.6f,distance),-.28f,.06f);
                w->pitch+=clampf((pitch-w->pitch)*blend,-dt*.55f,dt*.55f);
            }
            float delta=remainderf(aim-w->yaw,6.2831853f);
            w->yaw+=clampf(delta,-dt*1.4f,dt*1.4f);
        }
    }
    w->wet=w->branch==1&&near_north_ford(v,w->foot.x,w->foot.z);
    const float speed=TRAIL_PACE*dt*(w->wet?.52f:1.f)/fmaxf(1,hypotf(dx,dz));
    const Vec before=w->foot;
    float x=before.x+dx*speed,z=before.z+dz*speed,dist;
    const float old_branch_mark=w->branch_mark;
    unsigned branch=w->branch;
    Waypoint p;
    if(branch){
        p=valley_branch_project(v,branch,x,z,old_branch_mark,78,&dist);
        if(dist>95.f&&!assisted)p=valley_branch_project(v,branch,x,z,0,0,&dist);
        if(!assisted){
            float other;
            const Waypoint ridge=dist>85.f?valley_project_world(v,x,z,&other):
                valley_project_near(v,x,z,v->branch_junction,200.f,&other);
            if(other<((dist>85.f)?TRAIL_RADIUS:12.f)&&other+2.f<dist){p=ridge;dist=other;branch=0;}
            if(branch&&dist>85.f){
                Waypoint alternative;
                float best=dist-2.f;
                const unsigned nearest=valley_nearest_branch(v,x,z,&best,&alternative);
                if(nearest&&nearest!=branch){branch=nearest;dist=best;p=alternative;}
            }else if(branch&&old_branch_mark<210.f){
                const unsigned sibling=branch==1?2:1;
                const Waypoint choice=valley_branch_project(v,sibling,x,z,80,125,&other);
                if(other<16.f&&other+2.f<dist){p=choice;dist=other;branch=sibling;}
            }
        }
    }else {
        p=valley_project_near(v,x,z,w->mark,78.f,&dist);
        if(dist>95.f&&!assisted)p=valley_project_world(v,x,z,&dist);
        if(!assisted&&dist>4.f&&(fabsf(p.metre-v->branch_junction)<210.f||dist>85.f)){
            float best=fminf(dist-2.f,TRAIL_RADIUS+.01f);
            branch=valley_nearest_branch(v,x,z,&best,&p);
            if(branch)dist=best;
        }
    }
    const float main_mark=branch?v->branch_junction:p.metre;
    const float floor=valley_surface(v,x,z);
    if(dist<=TRAIL_RADIUS&&!rock_drop(w,v,branch,p,dist)&&
       can_step(v,before,vec(x,floor,z),main_mark,main_mark>TRAIL_2900_METRE&&(dist<2.f||w->detouring))) {
        w->foot=vec(x,floor,z);w->mark=main_mark;
        w->branch=branch;w->branch_mark=branch?p.metre:0.f;
        const float moved=hypotf(x-before.x,z-before.z);
        w->walked+=moved;
        w->pace+=(moved/fmaxf(dt,.001f)-w->pace)*fminf(1,dt*12);
        if(moved>.0005f) {
            const float facing=atan2f(x-before.x,before.z-z);
            w->heading+=clampf(remainderf(facing-w->heading,6.2831853f),-dt*10.f,dt*10.f);
        }
    } else {
        if(!w->branch&&assisted&&w->guide_direction>=0&&w->mark>TRAIL_2900_METRE&&!w->detour_retry) {
            w->detouring=0;
            if(!plan_detour(w,v))w->detour_retry=20;
        }
        w->pace*=fmaxf(0,1-dt*12);
        if(!w->branch)p=valley_project_near(v,w->foot.x,w->foot.z,w->mark,78.f,&dist);
    }
    w->step_phase=fmodf(w->step_phase+w->pace*dt*(6.2831853f/1.42f),6.2831853f);
    // Near a winding route, never jump checkpoints from a single point sample.
    if(!w->branch&&p.metre>w->progress && p.metre-w->progress<22.f && dist<11.f)w->progress=p.metre;
    if(w->branch){
        const ValleyBranch *b=&v->branches[w->branch-1];
        if(!w->guide_direction&&w->branch_mark>=b->points[b->count-1].metre-.75f&&dist<3.f)w->assisted=0;
    }else if(!w->finished && p.metre>=end-.75f && w->progress>=end-.75f && dist<=6.f) {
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

#include "valley.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static float edge(Vec a,Vec b,float x,float y) {
    return (b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x);
}
static Vec image_point(const float m[16],Vec p) {
    return vec((m[0]*p.x+m[4]*p.y+m[8]*p.z+m[12])*SUN_MAP_W-.5f,
               (m[1]*p.x+m[5]*p.y+m[9]*p.z+m[13])*SUN_MAP_H-.5f,
               m[2]*p.x+m[6]*p.y+m[10]*p.z+m[14]);
}
static void raster(uint16_t *depth,Vec a,Vec b,Vec c) {
    const float area=edge(a,b,c.x,c.y);
    if(fabsf(area)<1.e-5f)return;
    int left=(int)fmaxf(0,ceilf(fminf(a.x,fminf(b.x,c.x))));
    int top=(int)fmaxf(0,ceilf(fminf(a.y,fminf(b.y,c.y))));
    int right=(int)fminf(SUN_MAP_W-1,floorf(fmaxf(a.x,fmaxf(b.x,c.x))));
    int bottom=(int)fminf(SUN_MAP_H-1,floorf(fmaxf(a.y,fmaxf(b.y,c.y))));
    for(int y=top;y<=bottom;y++)for(int x=left;x<=right;x++) {
        const float ab=edge(a,b,x,y)/area,bc=edge(b,c,x,y)/area,ca=edge(c,a,x,y)/area;
        if(ab<0 || bc<0 || ca<0)continue;
        uint16_t d=(uint16_t)lroundf(clampf(ab*c.z+bc*a.z+ca*b.z,0.f,1.f)*65535.f);
        uint16_t *out=&depth[(size_t)y*SUN_MAP_W+x];
        if(d<*out)*out=d;
    }
}
static int bake_mesh(uint16_t *depth,const float matrix[16],const Mesh *mesh) {
    if(!mesh->used)return 1;
    Vec *points=malloc(mesh->used*sizeof *points);
    if(!points)return 0;
    for(unsigned i=0;i<mesh->used;i++)points[i]=image_point(matrix,mesh->vertices[i].pos);
    for(unsigned i=0;i+2<mesh->index_count;i+=3) {
        unsigned a=mesh->indices[i],b=mesh->indices[i+1],c=mesh->indices[i+2];
        const unsigned role=mesh->vertices[a].color[3];
        if(role!=4 && role!=5 && role!=6 && role!=8)raster(depth,points[a],points[b],points[c]);
    }
    free(points);
    return 1;
}
int main(int argc,char **argv) {
    if(argc!=2)return 2;
    Valley world={0};Mesh mesh={0};
    uint16_t *depth=NULL;unsigned char *image=NULL;FILE *output=NULL;
    const size_t pixels=(size_t)SUN_MAP_W*SUN_MAP_H;
    int ok=0;
    if(!valley_load(&world) || !mesh_load_plant_library("Assets/plants.lwp") || !mesh_build(&mesh,&world))goto done;
    float m[16];valley_sun_map(&world,m);
    depth=malloc(pixels*sizeof *depth);image=malloc(pixels*4);
    if(!depth || !image)goto done;
    for(size_t i=0;i<pixels;i++)depth[i]=UINT16_MAX;
    if(!bake_mesh(depth,m,&mesh))goto done;
    mesh_free(&mesh);
    // Vegetation is no longer stored in the permanent terrain mesh.
    // Raster one tile at a time to retain identical high-detail shadows.
    for(unsigned z=0;z+32<world.near.h;z+=32)for(unsigned x=0;x+32<world.near.w;x+=32){
        const int tx=(world.near.x+(int)x)/32,tz=(world.near.z+(int)z)/32;
        if(!mesh_plants(&mesh,&world,tx,tz,0)||!bake_mesh(depth,m,&mesh))goto done;
        mesh.used=mesh.index_count=0;
    }
    for(size_t i=0;i<pixels;i++) {
        image[4*i]=(unsigned char)(depth[i]>>8);
        image[4*i+1]=(unsigned char)depth[i];
        image[4*i+2]=0;image[4*i+3]=255;
    }
    output=fopen(argv[1],"wb");
    if(output){ok=fwrite(image,4,pixels,output)==pixels;ok=fclose(output)==0 && ok;}
done:
    if(!ok)fputs("Failed to bake the Longwang Valley sun map.\n",stderr);
    free(depth);free(image);mesh_free(&mesh);mesh_free_plant_library();valley_free(&world);
    return ok?0:1;
}

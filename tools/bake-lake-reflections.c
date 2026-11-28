// From Contents/: /tmp/bake-lake-reflections Assets/aotai-lake-reflections.rgba
// Bakes radiance and sky coverage from the actual exported terrain/solids.
// No reference image is encoded here; motion and sky are evaluated in Metal.
#include "valley.h"
#include <math.h>
#include <stdio.h>
#include <stdint.h>

enum { WIDTH=1024, HEIGHT=192 };
static Valley world;
static const Vec lakes[]={{34646.013f,1750.03f,-6451.348f},{34765.8f,1800.03f,-6962.f}};

static uint8_t byte(float value) {
    return (uint8_t)lroundf(clampf(value,0.f,1.f)*255.f);
}
static void sample(Vec eye,float yaw,float pitch,uint8_t *out) {
    const float dx=sinf(yaw),dz=-cosf(yaw),slope=tanf(pitch);
    for(float d=5.f;d<2140.f;d+=fmaxf(1.8f,d*.026f)){
        const float x=eye.x+dx*d,z=eye.z+dz*d,height=valley_surface(&world,x,z);
        if(height<eye.y+.22f || height<eye.y+slope*d)continue;
        const float rise=valley_surface(&world,x+2.f,z)-valley_surface(&world,x-2.f,z);
        const float run=valley_surface(&world,x,z+2.f)-valley_surface(&world,x,z-2.f);
        const Vec n=unit(vec(-rise,4.f,-run)),sun=unit(vec(-.51f,.56f,-.64f));
        const float crags=sinf(x*.075f+2.7f)*sinf(z*.11f-x*.027f),
            rock=clampf((1.f-n.y)*2.5f+crags*.23f+.28f,0.f,1.f),
            light=.66f+.40f*fmaxf(dot(n,sun),0.f),fog=1.f-expf(-.00052f*d);
        Vec rgb=plus(vec(.31f,.37f,.21f),vec(.23f,.17f,.27f),rock);
        rgb=plus(vec(rgb.x*light*(1.f-fog),rgb.y*light*(1.f-fog),rgb.z*light*(1.f-fog)),
            vec(.55f,.68f,.76f),fog);
        out[0]=byte(rgb.x);out[1]=byte(rgb.y);out[2]=byte(rgb.z);out[3]=255;return;
    }
    out[0]=139;out[1]=166;out[2]=183;out[3]=0;
}
int main(int argc,char **argv) {
    if(argc!=2||!valley_load(&world))return 1;
    FILE *f=fopen(argv[1],"wb");
    if(!f){valley_free(&world);return 1;}
    int ok=1;
    uint8_t row[WIDTH*4];
    for(unsigned i=0;i<sizeof lakes/sizeof *lakes&&ok;i++)
        for(unsigned y=0;y<HEIGHT&&ok;y++){
            const float pitch=-.035f+.92f*y/(HEIGHT-1);
            for(unsigned x=0;x<WIDTH;x++){
                const float yaw=6.28318530718f*(x/(float)(WIDTH-1)-.5f);
                sample(lakes[i],yaw,pitch,row+x*4);
            }
            ok=fwrite(row,1,sizeof row,f)==sizeof row;
        }
    if(fclose(f)!=0)ok=0;
    valley_free(&world);
    return ok?0:1;
}

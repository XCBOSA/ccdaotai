#include "../Contents/valley.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

int main(void) {
    Valley valley={0};Walker person;
    assert(valley_load(&valley));
    assert(valley.near.w==129 && valley.near.h==417);
    assert(valley_at(&valley,370).metre==370);
    float sun[16];valley_sun_map(&valley,sun);
    for(unsigned i=0;i<valley.route_count;i++) {
        const Waypoint p=valley.route[i];
        for(unsigned axis=0;axis<3;axis++) {
            const float value=sun[axis]*p.x+sun[axis+4]*p.y+sun[axis+8]*p.z+sun[axis+12];
            assert(value>.05f && value<.95f);
        }
    }
    FILE *atlas=fopen("Assets/woods-sun.rgba","rb");
    assert(atlas && fseek(atlas,0,SEEK_END)==0);
    assert(ftell(atlas)==(long)SUN_MAP_W*SUN_MAP_H*4);
    fclose(atlas);
    Mesh scene={0};assert(mesh_build(&scene,&valley));
    assert(scene.near_count==52 && scene.used>400000);
    assert(scene.index_count%3==0);
    for(unsigned i=0;i<scene.index_count;i++)assert(scene.indices[i]<scene.used);
    const Span other[]={scene.sky,scene.far,scene.props,scene.water};
    for(unsigned i=0;i<4+scene.near_count;i++) {
        const Span s=i<4?other[i]:scene.near[i-4];
        assert(s.count && s.count%3==0 && s.first<scene.index_count && s.count<=scene.index_count-s.first);
        uint32_t lo=UINT32_MAX,hi=0;
        for(unsigned j=s.first;j<s.first+s.count;j++) {
            if(scene.indices[j]<lo)lo=scene.indices[j];
            if(scene.indices[j]>hi)hi=scene.indices[j];
        }
        assert((size_t)(hi-lo+1)*sizeof(Vertex)+(size_t)s.count*4+32<8u*1024u*1024u);
    }
    printf("CPU mesh: %u vertices, %u triangles, %zu bytes\n",scene.used,scene.index_count/3,
        scene.used*sizeof(Vertex)+scene.index_count*sizeof(uint32_t));
    mesh_free(&scene);
    for(int j=-381;j<32;j+=2) {
        assert(fabsf(valley_height(&valley,-64.f,j)-valley_height(&valley,-64.001f,j))<.04f);
        assert(fabsf(valley_height(&valley,64.f,j)-valley_height(&valley,64.001f,j))<.04f);
    }
    walker_reset(&person,&valley);
    walker_step(&person,&valley,1,0,1.f/60.f);
    assert(person.walked>.02f);
    person.assisted=1;
    for(int i=0;i<10000 && !person.finished;i++)walker_step(&person,&valley,0,0,1.f/60.f);
    assert(person.finished && person.walked>352 && person.tile_transitions>=10);
    valley_free(&valley);
    return 0;
}

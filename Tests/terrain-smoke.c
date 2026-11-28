#include "../Contents/valley.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

int main(void) {
    Valley valley={0};Walker person;
    assert(valley_load(&valley));
    assert(valley.near.w==129 && valley.near.h==417);
    assert(valley_at(&valley,370).metre==370);
    Mesh scene={0};assert(mesh_build(&scene,&valley));
    assert(scene.near_count==52 && scene.used>400000);
    printf("CPU mesh: %u vertices, %zu bytes\n",scene.used,scene.used*sizeof(Vertex));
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

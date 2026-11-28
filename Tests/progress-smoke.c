#include "../Contents/progress.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static Valley world;

int main(int argc,char **argv) {
    assert(argc==2&&valley_load(&world));
    const char *path=argv[1]; // A path in the caller's isolated QA directory.
    Walker player={0},restored={0};
    walker_reset(&player,&world);
    assert(progress_read(path,&world,&restored)==0);
    player.assisted=1;
    for(unsigned i=0;i<900;i++)walker_tick(&player,&world,0,0);
    assert(player.mark>19);
    player.third_person=0;player.pitch=.19f;
    assert(progress_write(path,&player));
    assert(progress_read(path,&world,&restored)==1);
    assert(fabsf(player.mark-restored.mark)<.1f);
    assert(restored.foot.x==player.foot.x&&restored.foot.z==player.foot.z);
    assert(restored.progress==player.progress&&restored.pitch==player.pitch);
    assert(!restored.third_person&&!restored.assisted&&restored.speed==1);

    // A bad next checkpoint must not erase the last good one.
    player.pitch=NAN;
    assert(!progress_write(path,&player));
    assert(progress_read(path,&world,&restored)==1);
    FILE *broken=fopen(path,"ab");
    assert(broken&&fputc('x',broken)=='x'&&fclose(broken)==0);
    assert(progress_read(path,&world,&restored)==-1);
    assert(restored.progress==player.progress);
    valley_free(&world);
    puts("Process progress test passed; previous checkpoint survived failed write.");
    return 0;
}

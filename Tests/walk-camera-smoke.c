#include "../Contents/valley.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

int main(void) {
    Valley valley={0};
    assert(valley_load(&valley));
    Walker normal,dragging;
    walker_reset(&normal,&valley);
    dragging=normal;
    normal.assisted=dragging.assisted=1;
    dragging.camera_dragging=1;
    const float yaw=dragging.yaw+1.3f,pitch=.48f;
    dragging.yaw=yaw;dragging.pitch=pitch;
    for(unsigned i=0;i<240;i++){
        walker_tick(&normal,&valley,0,0);
        walker_tick(&dragging,&valley,0,0);
        assert(dragging.assisted && dragging.yaw==yaw && dragging.pitch==pitch);
        assert(dragging.foot.x==normal.foot.x && dragging.foot.z==normal.foot.z);
        assert(dragging.mark==normal.mark);
    }
    assert(dragging.walked>2.f);
    const float walked=dragging.walked;
    dragging.camera_dragging=0;
    walker_tick(&dragging,&valley,0,0);
    assert(dragging.walked>walked && fabsf(remainderf(dragging.yaw-yaw,6.2831853f))>.001f);
    printf("Camera drag preserved %.2f m of guided walking and camera angle.\n",walked);
    return 0;
}

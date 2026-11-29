#include "../Contents/map-nav.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

int main(void) {
    const Waypoint ridge[]={{0,0,0,1,0},{20,0,0,1,20},{100,0,0,1,100}};
    const Waypoint north[]={{20,0,0,1,0},{20,20,0,1,20},{20,80,0,1,80}};
    const Waypoint south[]={{20,0,0,1,0},{20,-80,0,1,80}};
    const MapTrail trails[]={{ridge,3,0},{north,3,20},{south,2,20}};
    MapStop a,b,c;
    MapPlan plan;
    assert(map_snap(trails,3,10,1,&a)&&a.trail==0&&a.metre==10&&a.gap==1);
    assert(map_snap(trails,3,22,60,&b)&&b.trail==1&&b.metre==60&&b.gap==2);
    assert(map_snap(trails,3,20,-40,&c)&&c.trail==2&&c.metre==40&&c.gap==0);
    assert(map_plan(trails,3,a,b,&plan)&&plan.count==2&&plan.length==70);
    assert(plan.legs[0].to==20&&plan.legs[1].from==0&&plan.legs[1].to==60);
    assert(map_plan(trails,3,c,b,&plan)&&plan.count==2&&plan.length==100);
    assert(plan.legs[0].trail==2&&plan.legs[0].from==40&&plan.legs[0].to==0);
    assert(map_plan(trails,3,b,a,&plan)&&plan.legs[1].from==20&&plan.legs[1].to==10);
    assert(map_plan(trails,3,a,a,&plan)&&!plan.count&&!plan.length);
    assert(!map_plan(trails,1,a,b,&plan)&&!map_snap(trails,3,NAN,0,&a));
    assert(map_trail_at(trails[1],-4).z==0&&map_trail_at(trails[1],81).z==80);
    float x=-5,y=4,u=16,v=4;
    assert(map_clip(10,8,&x,&y,&u,&v)&&fabsf(x)<.0001f&&fabsf(u-10)<.0001f);
    x=-10;u=-8;
    assert(!map_clip(10,8,&x,&y,&u,&v)&&!map_clip(10,8,NULL,&y,&u,&v));
    puts("Map snap, route planning and viewport clipping OK");
}

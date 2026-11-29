#include "../Contents/valley.h"
#include "../Contents/map-nav.h"
#include "../Contents/progress.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static Valley v;
static void verify_independent_strip(Waypoint p) {
    const int x=(int)floorf(p.x/REGION_SIZE),z=(int)floorf(p.z/REGION_SIZE);
    const int hot=(int)((p.z-z*REGION_SIZE)/(REGION_SIZE/8));
    assert(hot>=0&&hot<8);
    Mesh ordered={0},first={0};
    assert(mesh_region_strip(&first,&v,x,z,1,hot));
    for(int j=0;j<=hot;j++){
        const unsigned base=ordered.used,offset=ordered.index_count;
        assert(mesh_region_strip(&ordered,&v,x,z,1,j));
        if(j!=hot)continue;
        assert(first.used&&first.index_count&&first.used==ordered.used-base&&first.index_count==ordered.index_count-offset);
        assert(!memcmp(first.vertices,ordered.vertices+base,first.used*sizeof(Vertex)));
        for(unsigned k=0;k<first.index_count;k++)assert(first.indices[k]+base==ordered.indices[offset+k]);
    }
    mesh_free(&first);mesh_free(&ordered);
}
int main(int argc,char **argv) {
    assert(argc==2&&valley_load(&v));
    MapTrail route[MAP_TRAIL_LIMIT]={{v.route,v.route_count,0}};
    unsigned failures=0;
    for(unsigned i=1;i<=BRANCH_COUNT;i++){
        const ValleyBranch *b=&v.branches[i-1];
        route[i]=(MapTrail){b->points,b->count,v.branch_junction};
        const float end=b->points[b->count-1].metre;
        float grade=0;
        for(float metre=.3f;metre<end;metre+=.25f){
            const Waypoint a=valley_branch_at(&v,i,metre-.25f),p=valley_branch_at(&v,i,metre);
            const float y=valley_surface(&v,p.x,p.z),y0=valley_surface(&v,a.x,a.z);
            const float delta=fabsf(y-y0);
            if(delta>grade){grade=delta;if(delta>.49f)fprintf(stderr,
                "%s: %.2f m vertical jump at %.1fm (%.2f,%.2f): support %.2f → %.2f, terrain %.2f → %.2f\n",
                valley_branch_name(i),delta,metre,p.x,p.z,y0,y,valley_height(&v,a.x,a.z),valley_height(&v,p.x,p.z));}
            assert(valley_walkable(&v,p.x,p.z));
        }
        const Waypoint p=b->points[b->viewpoint];
        verify_independent_strip(p);
        Walker w={0},back={0};
        assert(walker_teleport(&w,&v,p.x,p.z)&&w.branch==i);
        w.progress=v.branch_junction+500;
        assert(progress_write(argv[1],&w)&&progress_read(argv[1],&v,&back)==1);
        assert(back.branch==i&&fabsf(back.branch_mark-w.branch_mark)<.1f&&back.progress==w.progress);
        unlink(argv[1]);
        // Sample the exclusive branch corridor, independent of the
        // pre-existing 3 km around the ridge. The same side ray must cross
        // from valid ground to outside every playable route.
        unsigned tested_edge=0;
        for(float m=end*.7f;m<=end&&!tested_edge;m+=end*.1f){
            const Waypoint anchor=valley_branch_at(&v,i,m);
            for(int angle=0;angle<36&&!tested_edge;angle++){
                const float x=cosf(angle*6.2831853f/36),z=sinf(angle*6.2831853f/36);
                const float ax=anchor.x+2900*x,az=anchor.z+2900*z;
                const float bx=anchor.x+3140*x,bz=anchor.z+3140*z;
                float main,dist;
                valley_project_world(&v,ax,az,&main);
                const Waypoint near=valley_branch_project(&v,i,ax,az,0,0,&dist);
                if(main<TRAIL_RADIUS||dist<2750||valley_walkable(&v,bx,bz))continue;
                assert(valley_walkable(&v,ax,az));
                assert(walker_teleport(&w,&v,ax,az)&&w.branch==i);
                assert(walker_restore_branch(&back,&v,i,ax,az,near.metre,w.progress));
                const float initial=w.walked;
                for(unsigned move=0;move<24;move++)walker_step(&w,&v,1,0,1.f/60.f);
                assert(w.walked>initial+.4f);
                tested_edge=1;
            }
        }
        assert(tested_edge);
        Mesh cascade={0};
        assert(mesh_site(&cascade,&v,v.branch_site_first+i-1)&&cascade.used>100&&cascade.index_count>600);
        mesh_free(&cascade);
        fprintf(stderr,"%s: %.0fm; viewpoint %.0fm; maximum rise over 25cm path %.2fm\n",
            valley_branch_name(i),end,p.metre,grade);
        const Waypoint early=valley_branch_at(&v,i,4.f);
        assert(walker_restore_branch(&w,&v,i,early.x,early.z,4.f,0));
        w.assisted=1;
        float last=0;unsigned stall=0;
        unsigned rope_done=0;int crossed_water=0;
        for(unsigned step=0;step<960000 && (w.assisted||w.rope);step++){
            int rope=w.rope!=0;
            walker_step(&w,&v,0,0,1.f/45.f);
            if(w.wet)crossed_water=1;
            if(rope&&!w.rope){w.assisted=1;rope_done++;}
            if(w.branch_mark>last+.16f){last=w.branch_mark;stall=0;}
            else if(++stall==90&&!w.rope&&walker_rope_available(&w,&v)){
                const RopeEdge e=v.ropes[walker_rope_available(&w,&v)-1];
                assert(w.branch_mark<b->points[e.start].metre+.4f);
                assert(walker_start_rope(&w,&v));stall=0;
            }else if(stall>360){fprintf(stderr,"%s: stuck at %.2fm (%.2f,%.2f)\n",valley_branch_name(i),last,w.foot.x,w.foot.z);break;}
        }
        fprintf(stderr,"%s: guided walk reached %.2f / %.2f metres\n",valley_branch_name(i),w.branch_mark,end);
        if(i==1)assert(rope_done==v.rope_count&&crossed_water);
        if(grade>=.58f||w.branch_mark<=end-1.1f)failures++;
    }
    const ValleyTunnel tunnel=v.tunnel;
    const Vec start=plus(tunnel.mouth,tunnel.axis,-.8f),inside=plus(tunnel.mouth,tunnel.axis,1.8f);
    Walker cave={0};
    assert(!valley_inside_tunnel(&v,start.x,start.z)&&valley_inside_tunnel(&v,inside.x,inside.z));
    assert(walker_teleport(&cave,&v,start.x,start.z));
    cave.yaw=atan2f(tunnel.axis.x,-tunnel.axis.z);
    for(unsigned i=0;i<120;i++)walker_step(&cave,&v,1,0,1.f/60.f);
    assert(valley_inside_tunnel(&v,cave.foot.x,cave.foot.z));
    for(unsigned i=0;i<1450;i++)walker_step(&cave,&v,1,0,1.f/60.f);
    assert(valley_inside_tunnel(&v,cave.foot.x,cave.foot.z));
    for(unsigned i=0;i<750;i++)walker_step(&cave,&v,-1,0,1.f/60.f);
    assert(!valley_inside_tunnel(&v,cave.foot.x,cave.foot.z));
    MapStop a,b;
    const Waypoint last_north=v.branches[0].points[v.branches[0].count-1],last_south=v.branches[1].points[v.branches[1].count-1];
    assert(map_snap(route,3,last_north.x,last_north.z,&a)&&a.trail==1);
    assert(map_snap(route,3,last_south.x,last_south.z,&b)&&b.trail==2);
    MapPlan plan;
    assert(map_plan(route,3,a,b,&plan)&&plan.count==2&&plan.length>20000);
    valley_free(&v);return failures!=0;
}

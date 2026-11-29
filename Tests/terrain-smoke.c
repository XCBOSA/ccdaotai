#include "../Contents/valley.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void check_batch(const Mesh *mesh, Span span) {
    assert(span.count && span.count%3==0 && span.first<mesh->index_count
        && span.count<=mesh->index_count-span.first);
    uint32_t lo=UINT32_MAX,hi=0;
    for(unsigned j=span.first;j<span.first+span.count;j++) {
        assert(mesh->indices[j]<mesh->used);
        if(mesh->indices[j]<lo)lo=mesh->indices[j];
        if(mesh->indices[j]>hi)hi=mesh->indices[j];
    }
    assert((size_t)(hi-lo+1)*sizeof(Vertex)+(size_t)span.count*4+32<8u*1024u*1024u);
}

static unsigned check_catchment(const Mesh *mesh,const Valley *v) {
    unsigned visible_faces=0;
    for(unsigned i=0;i<mesh->index_count;i+=3) {
        const Vec a=mesh->vertices[mesh->indices[i]].pos;
        const Vec b=mesh->vertices[mesh->indices[i+1]].pos;
        const Vec c=mesh->vertices[mesh->indices[i+2]].pos;
        const float area=fabsf((b.x-a.x)*(c.z-a.z)-(c.x-a.x)*(b.z-a.z));
        if(a.y!=b.y||a.y!=c.y||area<.0003f)continue;
        // Ignore incidental tube caps. The true basin surface has whole
        // horizontal faces of nontrivial area, all above the terrain.
        const float x=(a.x+b.x+c.x)/3.f,z=(a.z+b.z+c.z)/3.f;
        if(a.y-valley_height(v,x,z)>=.065f)visible_faces++;
        else assert(!"A flat spring face intersects the ground");
    }
    return visible_faces;
}

static void check_archived_ledge(const Valley *v,const char *id,float metre) {
    const TrailLandmark *p=NULL;
    for(unsigned i=0;i<valley_landmark_count;i++)
        if(!strcmp(id,valley_landmarks[i].id))p=&valley_landmarks[i];
    assert(p && fabsf(p->mark-metre)<.5f);
    assert(valley_walkable(v,p->x,p->z));
    assert(valley_surface(v,p->x,p->z)<valley_height(v,p->x,p->z)+.17f);
    unsigned raised=0;
    for(int i=-28;i<=28;i++)for(int j=-28;j<=28;j++){
        const float x=p->x+i,z=p->z+j;
        if(valley_surface(v,x,z)>=valley_height(v,x,z)+2.f)raised++;
    }
    assert(raised>65); // Collision has a rock face close to the actual view.
    for(int i=-35;i<=35;i++){
        const Waypoint w=valley_at(v,p->mark+i*.4f);
        assert(valley_surface(v,w.x,w.z)<valley_height(v,w.x,w.z)+.45f);
    }
}

int main(void) {
    Valley valley={0};Walker person;
    assert(valley_load(&valley));
    assert(valley_scree(&valley,19616.f,-10944.f)>.5f);
    assert(valley_scree(&valley,23680.f,-10624.f)>.9f);
    assert(fabsf(valley_scree(&valley,19615.99f,-10944.f)-
                 valley_scree(&valley,19616.01f,-10944.f))<.01f);
    assert(valley_scree(&valley,NAN,0)==0 && valley_scree(&valley,0,0)==0);
    assert(valley_scree(&valley,valley.far.x-32.f,valley.far.z)==0);
    assert(walker_teleport(&person,&valley,22322.24f,-11599.40f));
    assert(walker_teleport(&person,&valley,22588.49f,-11502.25f));
    assert(walker_teleport(&person,&valley,23111.92f,-11085.98f));
    assert(walker_teleport(&person,&valley,25227.f,-10881.80f)); // Camp basin
    assert(walker_teleport(&person,&valley,25240.93f,-10878.35f)); // Meadow view
    check_archived_ledge(&valley,"liang1-ledge",25389.30f);
    check_archived_ledge(&valley,"liang2-crest",26957.98f);
    assert(mesh_load_plant_library("Assets/plants.lwp"));
    assert(valley.near.w==129 && valley.near.h==417);
    int high=0;
    for(unsigned i=0;i<valley.far.w*valley.far.h;i++)
        if(valley.far.samples[i]>high)high=valley.far.samples[i];
    assert(high/32.f>1030.f && valley.far.w>=321 && valley.far.h>=385);
    assert(valley_at(&valley,370).metre==370);
    float sun[16];valley_sun_map(&valley,sun);
    for(unsigned i=0;i<valley.intro_count;i++) {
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
    assert(scene.near_count==52 && scene.used>55000);
    assert(scene.index_count%3==0);
    for(unsigned i=0;i<scene.index_count;i++)assert(scene.indices[i]<scene.used);
    check_batch(&scene,scene.sky);check_batch(&scene,scene.props);check_batch(&scene,scene.water);
    for(unsigned i=0;i<scene.near_count;i++)check_batch(&scene,scene.near[i]);
    printf("CPU mesh: %u vertices, %u triangles, %zu bytes\n",scene.used,scene.index_count/3,
        scene.used*sizeof(Vertex)+scene.index_count*sizeof(uint32_t));
    mesh_free(&scene);
    for(int j=-381;j<32;j+=2) {
        assert(fabsf(valley_height(&valley,-64.f,j)-valley_height(&valley,-64.001f,j))<.04f);
        assert(fabsf(valley_height(&valley,64.f,j)-valley_height(&valley,64.001f,j))<.04f);
    }
    walker_reset(&person,&valley);
    int inside_count=0,outside_count=0;
    for(int z=-4800;z<1300;z+=55)for(int x=-3800;x<5400;x+=55) {
        float dist;
        valley_project_world(&valley,(float)x,(float)z,&dist);
        if(dist>2800 && dist<2990 && !inside_count) {
            assert(valley_walkable(&valley,(float)x,(float)z));
            assert(walker_teleport(&person,&valley,(float)x,(float)z));
            assert(person.foot.x==x && person.foot.z==z);
            const float before=person.walked;
            for(unsigned j=0;j<90;j++)walker_tick(&person,&valley,1,0);
            assert(person.walked>before+1.8f);
            inside_count++;
        }
        if(dist>3001 && dist<3200 && !outside_count) {
            assert(!valley_walkable(&valley,(float)x,(float)z));
            assert(!walker_teleport(&person,&valley,(float)x,(float)z));
            outside_count++;
        }
    }
    assert(inside_count&&outside_count);
    assert(!walker_teleport(&person,&valley,INFINITY,0));
    assert(!walker_teleport(&person,&valley,0,NAN));
    assert(!walker_teleport(&person,&valley,34646.013f,-6451.348f));
    assert(!walker_teleport(&person,&valley,34765.8f,-6962.f));
    assert(walker_teleport(&person,&valley,34579.f,-6529.f));
    walker_reset(&person,&valley);
    walker_step(&person,&valley,1,0,1.f/60.f);
    assert(person.walked>.02f);
    person.assisted=1;
    float previous=0;
    for(int i=0;i<2200000 && !person.finished;i++) {
        walker_step(&person,&valley,0,0,1.f/60.f);
        assert(person.progress-previous<2.f);
        previous=person.progress;
    }
    if(!person.finished)fprintf(stderr,"Stopped at %.3fm, mark %.3fm, foot %.3f %.3f %.3f\n",
        person.progress,person.mark,person.foot.x,person.foot.y,person.foot.z);
    assert(person.finished && person.walked>50000.f && person.tile_transitions>=1500);
    Walker quick,normal;
    walker_reset(&normal,&valley);walker_reset(&quick,&valley);
    assert(normal.speed==1 && normal.third_person);
    normal.assisted=quick.assisted=1;
    quick.speed=30; // The game still caps invalid input to twenty fixed steps.
    for(unsigned i=0;i<950;i++) {
        walker_tick(&quick,&valley,0,0);
        for(unsigned j=0;j<20;j++)walker_tick(&normal,&valley,0,0);
        assert(quick.progress==normal.progress && quick.foot.x==normal.foot.x && quick.foot.y==normal.foot.y
            && quick.foot.z==normal.foot.z && quick.tile_transitions==normal.tile_transitions);
    }
    Mesh extension={0};assert(mesh_extension_ground(&extension,&valley));
    assert(extension.near_count>60 && extension.near_count<TILE_LIMIT && extension.props.count>0);
    check_batch(&extension,extension.camps[0]);
    check_batch(&extension,extension.camps[1]);
    for(unsigned i=0;i<extension.near_count;i++)check_batch(&extension,extension.near[i]);
    mesh_free(&extension);
    const Waypoint end=valley_at(&valley,TRAIL_END_METRE);
    const int rx=(int)floorf(end.x/REGION_SIZE),rz=(int)floorf(end.z/REGION_SIZE);
    assert(valley_has_upper_region(&valley,rx,rz));
    Mesh ridge={0};assert(mesh_region(&ridge,&valley,rx,rz,0));
    check_batch(&ridge,ridge.far);const unsigned coarse=ridge.used;
    ridge.used=ridge.index_count=0;
    assert(mesh_region(&ridge,&valley,rx,rz,1)&&ridge.used>coarse);
    for(unsigned i=0;i<ridge.far_count;i++)check_batch(&ridge,ridge.far_tiles[i]);
    mesh_free(&ridge);
    Mesh site={0};unsigned water_parts=0,total_faces=0,catchments=0;
    unsigned camp_needles=0,camp_turf=0,pass_needles=0,pass_turf=0;
    assert(valley.site_count>100 && valley_landmark_count>=40);
    for(unsigned i=0;i<valley.site_count;i++){
        assert(mesh_site(&site,&valley,i));
        check_batch(&site,site.props);
        water_parts+=valley.site_parts[i].water;
        // Large alpine lake surfaces meet the bank by design; all five small
        // spring patches should be fully open rather than shredded by it.
        if(i<valley.branch_site_first&&valley.site_parts[i].water&&valley.site_parts[i].origin.x<30000.f) {
            assert(check_catchment(&site,&valley)>10);
            catchments++;
        }
        const Vec focus=valley.site_parts[i].origin;
        if(focus.x>24710.f&&focus.x<25420.f&&focus.z>-11050.f&&focus.z< -10700.f){
            assert(!valley.site_parts[i].water);
            for(unsigned j=0;j<site.used;j++){
                const Vertex p=site.vertices[j];
                if(hypotf(p.pos.x-25228.f,p.pos.z+10876.f)<60.f){
                    camp_needles+=p.color[3]==16;camp_turf+=p.color[3]==6;
                }
                if(hypotf(p.pos.x-24911.f,p.pos.z+10879.f)<75.f){
                    pass_needles+=p.color[3]==16;pass_turf+=p.color[3]==6;
                }
            }
        }
        total_faces+=site.index_count/3;
    }
    // West Yuan is depicted in the documented dry-season state. Its bank
    // geometry remains, but it must not contribute a fake water surface.
    assert(water_parts>=6&&catchments==4&&total_faces>700000);
    assert(camp_needles>1000&&camp_turf>1000&&pass_needles>1000&&pass_turf>1000);
    mesh_free(&site);
    unsigned last=UINT32_MAX;
    unsigned last_scree=UINT32_MAX;
    const int scree_tx=700,scree_tz=-359;
    for(int lod=0;lod<4;lod++){
        Mesh rockfall={0};
        assert(mesh_plants(&rockfall,&valley,scree_tx,scree_tz,lod));
        unsigned scree=0;
        for(unsigned i=0;i<rockfall.used;i++){
            const Vertex *v=&rockfall.vertices[i];
            if(v->color[3]!=15)continue;
            ++scree;
            float tread_distance;
            valley_project_near(&valley,v->pos.x,v->pos.z,36180.f,260.f,&tread_distance);
            assert(tread_distance>.52f);
        }
        assert(scree>0&&scree<last_scree);
        last_scree=scree;
        printf("Tower scree detail %d: %u vertices\n",lod,scree);
        mesh_free(&rockfall);
        Mesh plants={0};
        assert(mesh_plants(&plants,&valley,0,-7,lod));
        assert(plants.used && plants.used<last && plants.index_count%3==0);
        last=plants.used;
        unsigned grass=0,leaves=0;
        for(unsigned i=0;i<plants.used;i++){
            grass+=plants.vertices[i].color[3]==6;
            leaves+=plants.vertices[i].color[3]==3;
        }
        if(!lod)assert(grass>35000 && leaves>90000);
        for(unsigned i=0;i<plants.props.count;i+=72000){
            Span chunk={.first=plants.props.first+i,.count=plants.props.count-i};
            if(chunk.count>72000)chunk.count=72000;
            check_batch(&plants,chunk);
        }
        printf("vegetation detail %d: %u vertices (%u grass, %u leaf)\n",lod,plants.used,grass,leaves);
        mesh_free(&plants);
    }
    valley_free(&valley);
    mesh_free_plant_library();
    return 0;
}

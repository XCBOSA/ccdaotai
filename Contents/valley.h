#ifndef CCD_LONGWANG_VALLEY_H
#define CCD_LONGWANG_VALLEY_H

#include <stdint.h>
#include <stddef.h>
#include "aotai-route-data.h"

typedef struct { float x, y, z; } Vec;
typedef struct { float x, z, y, width, metre; } Waypoint;
typedef struct {
    int32_t x,z;
    unsigned w,h;
    float step,base;
    int32_t *samples;
} Height;
enum { TRAIL_TILE=32, TILE_LIMIT=256, WAYPOINT_LIMIT=30000, CREEK_LIMIT=320,
    EXTENSION_TILE_LIMIT=1000, UPPER_TILE_LIMIT=16000, ROUTE_BIN=32, REGION_SIZE=1024,
    SITE_PART_LIMIT=768, COLLISION_TILE_LIMIT=16000, BRANCH_COUNT=2, BRANCH_POINT_LIMIT=16000,
    CHANNEL_LIMIT=255, CHANNEL_KNOT_LIMIT=25, FORD_LIMIT=32, ROPE_LIMIT=6 };
enum { SUN_MAP_W=1024, SUN_MAP_H=2048 };
#define TRAIL_FIRE_METRE 3694.86f
#define TRAIL_CAMP_METRE 4086.84f
#define TRAIL_2900_METRE 5580.60f
#define TRAIL_RADIUS 3000.f
#define TRAIL_PACE 1.64f
#define DAYEHAI_CENTER_X 34646.f
#define DAYEHAI_CENTER_Z (-6451.f)
#define DAYEHAI_WATER_Y 1750.f
typedef struct { int x,z; float mark; int32_t heights[33*33]; } TrailTile;
typedef struct { int16_t x,z; float mark; uint8_t forest,shrub,grass,talus,branch; int16_t heights[17*17]; } UpperTile;
typedef struct { int16_t x,z,heights[16*16]; } CollisionTile;
typedef struct { const char *id,*name; float x,z,mark; } TrailLandmark;
typedef struct { Vec origin; float radius; unsigned vertices,indices,offset,water; } SitePart;
typedef struct { float x,z,dx,dz,inverse_length_squared; } TrailSegment;
typedef struct { float x0,z0,x1,z1; } TrailBounds;
typedef struct {
    Waypoint *points;
    TrailBounds *boxes;
    TrailBounds extent;
    unsigned count,viewpoint;
    Vec cascade_top,cascade_bottom;
} ValleyBranch;
typedef struct { Waypoint points[CHANNEL_KNOT_LIMIT]; unsigned count; } ValleyChannel;
typedef struct { unsigned start,end; } RopeEdge;
typedef struct { Vec mouth,axis; float length,half_width; } ValleyTunnel;
typedef struct {Vec center,along,side,water;float length,width;} CampSite;
typedef struct {
    Height near,far;
    Waypoint route[WAYPOINT_LIMIT],creek[CREEK_LIMIT];
    TrailSegment segments[WAYPOINT_LIMIT-1];
    TrailBounds boxes[(WAYPOINT_LIMIT+ROUTE_BIN-1)/ROUTE_BIN];
    TrailTile *extension;
    UpperTile *upper;
    CollisionTile *collision;
    uint8_t *scree;
    uint8_t upper_regions[64*32];
    ValleyBranch branches[BRANCH_COUNT];
    ValleyChannel *channels;
    unsigned channel_count;
    unsigned ford_count,rope_count,tunnel_waypoint;
    unsigned fords[FORD_LIMIT];
    RopeEdge ropes[ROPE_LIMIT];
    ValleyTunnel tunnel;
    float branch_junction;
    SitePart site_parts[SITE_PART_LIMIT];
    unsigned route_count,intro_count,creek_count,extension_count,upper_count,site_count,collision_count,branch_site_first,adventure_site_first;
} Valley;
typedef struct {
    Vec pos;
    uint8_t color[4];
    float oct[2];
} Vertex;
typedef struct {
    unsigned first,count;
    Vec center,half;
} Span;
typedef struct {
    Vertex *vertices;
    unsigned used,allocated;
    uint32_t *indices;
    unsigned index_count,index_capacity;
    Span sky,far,props,water,camps[2],near[TILE_LIMIT],far_tiles[TILE_LIMIT]; // Index ranges.
    unsigned near_count,far_count;
    int failed;
} Mesh;
typedef struct {
    Vec foot,detour;
    float yaw,pitch,mark,progress,walked,pace,step_phase,heading,branch_mark,guide_limit,rope_position;
    unsigned tile_transitions,visit_count,speed,third_person,detour_retry;
    int tile_x,tile_z,finished,assisted,detouring,guide_direction,rope_direction,wet,camera_dragging;
    unsigned branch,rope,rope_cooldown;
} Walker;

float clampf(float v,float lo,float hi);
Vec vec(float x,float y,float z);
Vec plus(Vec a,Vec b,float s);
Vec unit(Vec v);
Vec cross(Vec a,Vec b);
float dot(Vec a,Vec b);
int valley_load(Valley *world);
void valley_free(Valley *world);
float valley_height(const Valley *world,float x,float z);
float valley_surface(const Valley *world,float x,float z);
float valley_far_height(const Valley *world,float x,float z);
float valley_scree(const Valley *world,float x,float z);
const TrailTile *valley_tile(const Valley *world,int x,int z);
const UpperTile *valley_upper_tile(const Valley *world,int x,int z);
int valley_has_upper_region(const Valley *world,int rx,int rz);
extern const TrailLandmark valley_landmarks[];
extern const unsigned valley_landmark_count;
int valley_walkable(const Valley *world,float x,float z);
int valley_navigation_step(const Valley *world,Vec from,Vec to,float mark);
int valley_inside_tunnel(const Valley *world,float x,float z);
Vec valley_rope_point(const Valley *world,unsigned rope,float t);
int valley_has_detail(const Valley *world,float x,float z);
int valley_has_lower_detail(const Valley *world,float x,float z);
void valley_sun_map(const Valley *world,float matrix[16]);
Waypoint valley_project(const Valley *world,float x,float z,float *distance);
Waypoint valley_project_near(const Valley *world,float x,float z,float mark,float range,float *distance);
Waypoint valley_project_world(const Valley *world,float x,float z,float *distance);
Waypoint valley_at(const Valley *world,float metre);
Waypoint valley_branch_at(const Valley *world,unsigned branch,float metre);
Waypoint valley_branch_project(const Valley *world,unsigned branch,float x,float z,float mark,float range,float *distance);
unsigned valley_nearest_branch(const Valley *world,float x,float z,float *distance,Waypoint *out);
const char *valley_branch_name(unsigned branch);
CampSite valley_camp(const Valley *world,int high);
float valley_camp_shape(CampSite camp,float x,float z);
int mesh_build(Mesh *mesh,const Valley *world);
int mesh_region(Mesh *mesh,const Valley *world,int rx,int rz,int detail);
int mesh_region_strip(Mesh *mesh,const Valley *world,int rx,int rz,int detail,int strip);
int mesh_site(Mesh *mesh,const Valley *world,unsigned part);
int mesh_extension_ground(Mesh *mesh,const Valley *world);
int mesh_plants(Mesh *mesh,const Valley *world,int tx,int tz,int lod);
int mesh_bake_plant_library(const char *path);
int mesh_load_plant_library(const char *path);
void mesh_free_plant_library(void);
void mesh_free(Mesh *m);
void walker_reset(Walker *w,const Valley *world);
int walker_teleport(Walker *w,const Valley *world,float x,float z);
int walker_restore(Walker *w,const Valley *world,float x,float z,float mark,float progress,int finished);
int walker_restore_branch(Walker *w,const Valley *world,unsigned branch,float x,float z,float mark,float progress);
void walker_step(Walker *w,const Valley *world,float forward,float strafe,float dt);
void walker_tick(Walker *w,const Valley *world,float forward,float strafe);
int walker_rope_available(const Walker *w,const Valley *world);
int walker_start_rope(Walker *w,const Valley *world);

// Draw returns 1 for a submitted drawable, 0 if the host is not presenting,
// and -1 on GPU failure. Submission is not a display-refresh measurement.
int video_open(int width,int height,const Valley *world);
int video_resize(int width,int height);
void video_close(void);
int video_draw(const Walker *w,float clock);
const char *video_error(void);
unsigned video_width(void);
unsigned video_height(void);
#endif

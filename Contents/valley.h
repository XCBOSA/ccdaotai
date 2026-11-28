#ifndef CCD_LONGWANG_VALLEY_H
#define CCD_LONGWANG_VALLEY_H

#include <stdint.h>
#include <stddef.h>

typedef struct { float x, y, z; } Vec;
typedef struct { float x, z, y, width, metre; } Waypoint;
typedef struct {
    int32_t x,z;
    unsigned w,h;
    float step,base;
    int32_t *samples;
} Height;
enum { TRAIL_TILE=32, TILE_LIMIT=256, WAYPOINT_LIMIT=2400, CREEK_LIMIT=320, EXTENSION_TILE_LIMIT=900 };
enum { SUN_MAP_W=1024, SUN_MAP_H=2048 };
#define TRAIL_FIRE_METRE 3694.86f
#define TRAIL_CAMP_METRE 4086.84f
typedef struct { int x,z; float mark; int32_t heights[33*33]; } TrailTile;
typedef struct { float x,z,dx,dz,inverse_length_squared; } TrailSegment;
typedef struct {
    Height near,far;
    Waypoint route[WAYPOINT_LIMIT],creek[CREEK_LIMIT];
    TrailSegment segments[WAYPOINT_LIMIT-1];
    TrailTile *extension;
    unsigned route_count,intro_count,creek_count,extension_count;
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
    Span sky,far,props,water,near[TILE_LIMIT]; // Index ranges, not vertex ranges.
    unsigned near_count;
    int failed;
} Mesh;
typedef struct {
    Vec foot;
    float yaw,pitch,mark,progress,walked,pace,step_phase,heading;
    unsigned tile_transitions,visit_count,speed,third_person;
    int tile_x,tile_z,finished,assisted;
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
const TrailTile *valley_tile(const Valley *world,int x,int z);
int valley_walkable(const Valley *world,float x,float z);
void valley_sun_map(const Valley *world,float matrix[16]);
Waypoint valley_project(const Valley *world,float x,float z,float *distance);
Waypoint valley_project_near(const Valley *world,float x,float z,float mark,float range,float *distance);
Waypoint valley_at(const Valley *world,float metre);
int mesh_build(Mesh *mesh,const Valley *world);
int mesh_extension_ground(Mesh *mesh,const Valley *world);
int mesh_extension_plants(Mesh *mesh,const Valley *world,const TrailTile *tile);
void mesh_free(Mesh *m);
void walker_reset(Walker *w,const Valley *world);
void walker_step(Walker *w,const Valley *world,float forward,float strafe,float dt);
void walker_tick(Walker *w,const Valley *world,float forward,float strafe);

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

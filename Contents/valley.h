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
    int16_t *samples;
} Height;
enum { TRAIL_TILE=32, TILE_LIMIT=256, WAYPOINT_LIMIT=320 };
typedef struct {
    Height near,far;
    Waypoint route[WAYPOINT_LIMIT],creek[WAYPOINT_LIMIT];
    unsigned route_count,creek_count;
} Valley;
typedef struct {
    Vec pos;
    uint8_t color[4];
    float oct[2];
} Vertex;
typedef struct {
    unsigned first,count;
    float x,z,radius;
} Span;
typedef struct {
    Vertex *vertices;
    unsigned used,allocated;
    Span sky,far,water,near[TILE_LIMIT];
    unsigned near_count;
    int failed;
} Mesh;
typedef struct {
    Vec foot;
    float yaw,pitch,mark,progress,walked,pace,step_phase;
    unsigned tile_transitions,visit_count;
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
Waypoint valley_project(const Valley *world,float x,float z,float *distance);
Waypoint valley_at(const Valley *world,float metre);
int mesh_build(Mesh *mesh,const Valley *world);
void mesh_free(Mesh *m);
void walker_reset(Walker *w,const Valley *world);
void walker_step(Walker *w,const Valley *world,float forward,float strafe,float dt);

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

#ifndef CCD_AOTAI_MAP_NAV_H
#define CCD_AOTAI_MAP_NAV_H
#include "valley.h"

enum { MAP_TRAIL_LIMIT=3, MAP_SPAN_LIMIT=2 };
typedef struct {
    const Waypoint *points;
    unsigned count;
    float main_junction;
} MapTrail;
typedef struct { unsigned trail; float metre; Vec point; float gap; } MapStop;
typedef struct { unsigned trail; float from,to; } MapLeg;
typedef struct {
    MapStop start,end;
    MapLeg legs[MAP_SPAN_LIMIT];
    unsigned count;
    float length;
} MapPlan;

Waypoint map_trail_at(MapTrail trail,float metre);
int map_snap(const MapTrail *trails,unsigned count,float x,float z,MapStop *out);
int map_plan(const MapTrail *trails,unsigned count,MapStop start,MapStop end,MapPlan *out);
int map_clip(float width,float height,float *x0,float *y0,float *x1,float *y1);
#endif

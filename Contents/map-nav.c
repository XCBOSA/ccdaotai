#include "map-nav.h"
#include <math.h>

static Waypoint interpolate(Waypoint a,Waypoint b,float t) {
    return (Waypoint){a.x+(b.x-a.x)*t,a.z+(b.z-a.z)*t,a.y+(b.y-a.y)*t,
        a.width+(b.width-a.width)*t,a.metre+(b.metre-a.metre)*t};
}
Waypoint map_trail_at(MapTrail trail,float metre) {
    if(!trail.points||!trail.count)return (Waypoint){0};
    if(!isfinite(metre)||metre<=trail.points[0].metre)return trail.points[0];
    if(metre>=trail.points[trail.count-1].metre)return trail.points[trail.count-1];
    unsigned lo=0,hi=trail.count-1;
    while(hi-lo>1){
        unsigned mid=lo+(hi-lo)/2;
        if(trail.points[mid].metre<=metre)lo=mid;else hi=mid;
    }
    const Waypoint a=trail.points[lo],b=trail.points[hi];
    return interpolate(a,b,(metre-a.metre)/(b.metre-a.metre));
}
int map_snap(const MapTrail *trails,unsigned count,float x,float z,MapStop *out) {
    if(!trails||!out||!count||count>MAP_TRAIL_LIMIT||!isfinite(x)||!isfinite(z))return 0;
    float best=INFINITY;
    for(unsigned leg=0;leg<count;leg++){
        const MapTrail t=trails[leg];
        for(unsigned i=1;t.points&&i<t.count;i++){
            const Waypoint a=t.points[i-1],b=t.points[i];
            const float dx=b.x-a.x,dz=b.z-a.z,den=dx*dx+dz*dz;
            if(den<.000001f)continue;
            const float k=fmaxf(0,fminf(1,((x-a.x)*dx+(z-a.z)*dz)/den));
            const float ex=x-a.x-k*dx,ez=z-a.z-k*dz,d2=ex*ex+ez*ez;
            if(d2>=best)continue;
            const Waypoint p=interpolate(a,b,k);
            best=d2;*out=(MapStop){leg,p.metre,{p.x,p.y,p.z},0};
        }
    }
    if(!isfinite(best))return 0;
    out->gap=sqrtf(best);return 1;
}
static int valid_stop(const MapTrail *trails,unsigned count,MapStop s){
    return s.trail<count&&trails[s.trail].points&&trails[s.trail].count>=2&&isfinite(s.metre)&&
        s.metre>=trails[s.trail].points[0].metre&&s.metre<=trails[s.trail].points[trails[s.trail].count-1].metre;
}
static void add_leg(MapPlan *p,unsigned route,float a,float b){
    if(fabsf(a-b)<.03f||p->count>=MAP_SPAN_LIMIT)return;
    p->legs[p->count++]=(MapLeg){route,a,b};p->length+=fabsf(a-b);
}
int map_plan(const MapTrail *trails,unsigned count,MapStop start,MapStop end,MapPlan *out){
    if(!trails||!out||!count||count>MAP_TRAIL_LIMIT||
       !valid_stop(trails,count,start)||!valid_stop(trails,count,end))return 0;
    MapPlan plan={.start=start,.end=end};
    if(start.trail==end.trail)add_leg(&plan,start.trail,start.metre,end.metre);
    else {
        const unsigned branch=start.trail?start.trail:end.trail;
        const float junction=trails[branch].main_junction;
        if(!valid_stop(trails,count,(MapStop){.metre=junction})||
           (start.trail&&end.trail&&fabsf(trails[start.trail].main_junction-trails[end.trail].main_junction)>.03f))
            return 0;
        add_leg(&plan,start.trail,start.metre,start.trail?trails[start.trail].points[0].metre:junction);
        add_leg(&plan,end.trail,end.trail?trails[end.trail].points[0].metre:junction,end.metre);
    }
    *out=plan;return 1;
}

// Clip before submitting any canvas commands. Zoomed-out and offscreen
// coordinates never become enormous/unbounded CCDUI drawing paths.
int map_clip(float width,float height,float *x0,float *y0,float *x1,float *y1){
    if(!x0||!y0||!x1||!y1||!isfinite(width)||!isfinite(height)||!(width>0)||!(height>0)||
       !isfinite(*x0)||!isfinite(*y0)||!isfinite(*x1)||!isfinite(*y1))return 0;
    const float x=*x0,y=*y0,dx=*x1-x,dy=*y1-y;
    const float p[]={-dx,dx,-dy,dy},q[]={x,width-x,y,height-y};
    float lo=0,hi=1;
    for(unsigned i=0;i<4;i++){
        if(fabsf(p[i])<1e-8f){if(q[i]<0)return 0;continue;}
        const float t=q[i]/p[i];
        if(p[i]<0)lo=fmaxf(lo,t);else hi=fminf(hi,t);
        if(lo>hi)return 0;
    }
    *x0=fmaxf(0,fminf(width,x+lo*dx));*y0=fmaxf(0,fminf(height,y+lo*dy));
    *x1=fmaxf(0,fminf(width,x+hi*dx));*y1=fmaxf(0,fminf(height,y+hi*dy));
    return 1;
}

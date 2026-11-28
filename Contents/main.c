#include <SDL3/SDL.h>
#include <autotree.h>
#include <ccdui.h>
#include <ccduicomp.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "valley.h"

enum { INITIAL_W=780, INITIAL_H=462,HIST=301,MAP_SIZE=116 };
typedef void (*ActionFn)(AutoTree,AutoTree);
typedef struct {
    unsigned frames,skipped,attempts,gaps,cpu[HIST],gap[HIST];
    Uint64 first,last,span_ns;
} Meter;
static Valley valley;
static Walker walker;
static Meter window_meter,trail_meter;
static int width=INITIAL_W,height=INITIAL_H,seen_layout,state,look_active,fail_streak,final_report;
static int configured_w,configured_h,reported_move,reported_look;
static int debug_open,reported_fire,map_finished,bigmap,map_pick_valid;
static float map_scale,map_cx,map_cz,map_selected_x,map_selected_z;
static int map_w,map_h;
static float forward,strafe,grab_yaw,grab_pitch,accumulator;
static float map_x=INFINITY,map_z=INFINITY,map_yaw;
static Uint64 opened_at,started_at,last_ns,opened_after,resize_at,hud_at;
static int last_status=(-1);
static float last_fps;
static void tick(AutoTree root,AutoTree sender);
static void refresh_minimap(AutoTree root);

static AutoTree label(const char *id,const char *text,float size,const char *fg) {
    return @{type:"label",id:id,text:text,fontSize:size,color:fg};
}
static AutoTree chip(const char *id,const char *text,float size,int w,int h,const char *bg) {
    AutoTree content=label(id,text,size,"#F0F3DE");
    content.width=w;content.height=h;content.cornerRadius=9;content.colorbg=bg;
    return content;
}
static AutoTree canvas(const char *id,AutoTree bits,int w,int h) {
    return @{type:"canvas",id:id,width:w,height:h,sub:bits};
}
static AutoTree anchor(const char *id,const char *align,AutoTree x) {
    AutoTree list=tree_newarr();tree_array_append(list,x);
    return @{type:"modifiedContent",id:id,align:align,width:INITIAL_W-32,height:INITIAL_H-32,sub:list};
}
static AutoTree pad_gesture(ActionFn fn) {
    AutoTree arr=tree_newarr();
    tree_array_append(arr,@{type:"dragGesture",minimumDistance:1,continuous:1,action:fn});
    return arr;
}
static int gesture_done(AutoTree sender) {
    const char *p=(const char *)sender.phase;
    return p && (!strcmp(p,"ended") || !strcmp(p,"cancelled") || !strcmp(p,"canceled"));
}
static void adjust_thumb(AutoTree root,float x,float y) {
    AutoTree dot=ccd_ui_id(root,"aotai-thumb");dot.x=33+24*x;dot.y=33+24*y;
}
static void move(AutoTree root,AutoTree sender) {
    if(state!=1 || debug_open || bigmap || !opened_after)return;
    const double dx=(double)sender.dx,dy=(double)sender.dy;
    float x=0,y=0;
    if(!gesture_done(sender) && isfinite(dx) && isfinite(dy)) {
        x=(float)(dx/32.);y=(float)(dy/32.);
        float magnitude=fmaxf(1,hypotf(x,y));x/=magnitude;y/=magnitude;
        if(fabsf(x)+fabsf(y)>.10f) {
            if(walker.assisted) {
                walker.assisted=0;ccd_ui_id(root,"aotai-autowalk-label").text="沿路前行";
            }
            if(!reported_move) {reported_move=1;puts("LONGWANG input touch-move");fflush(stdout);}
        }
    }
    strafe=x;forward=-y;adjust_thumb(root,x,y);
}
static void look(AutoTree root,AutoTree sender) {
    (void)root;
    if(state!=1 || debug_open || bigmap || !opened_after || gesture_done(sender)) {look_active=0;return;}
    const double dx=(double)sender.dx,dy=(double)sender.dy;
    if(!isfinite(dx) || !isfinite(dy))return;
    if(!look_active) {
        if((double)sender.startX<width*.39)return;
        look_active=1;grab_yaw=walker.yaw;grab_pitch=walker.pitch;
    }
    walker.yaw=remainderf(grab_yaw+(float)dx*.0085f,6.2831853f);
    walker.pitch=clampf(grab_pitch-(float)dy*.0085f,-1.09f,1.09f);
    if(!reported_look && fabs(dx)+fabs(dy)>9) {
        reported_look=1;printf("LONGWANG input touch-look yaw=%.3f pitch=%.3f\n",walker.yaw,walker.pitch);fflush(stdout);
    }
}
static void toggle_walk(AutoTree root,AutoTree sender) {
    (void)sender;if(state!=1 || debug_open || bigmap || !opened_after)return;
    if(walker.finished) {
        walker_reset(&walker,&valley);
        window_meter=(Meter){0};trail_meter=(Meter){0};final_report=reported_fire=0;last_status=-1;
        map_x=INFINITY;
    } else {
        walker.assisted=!walker.assisted;
        printf("LONGWANG walk assist=%d at %.1fm\n",walker.assisted,walker.mark);fflush(stdout);
    }
    ccd_ui_id(root,"aotai-autowalk-label").text=walker.assisted ?"暂停前行":"沿路前行";
}
static AutoTree move_control(void) {
    AutoTree shapes=tree_newarr();
    tree_array_append(shapes,@{type:"drawEllipse",x:2,y:2,width:90,height:90,fill:"#183028",stroke:"#E1E9C9",
        lineWidth:1.2,opacity:.74});
    tree_array_append(shapes,@{type:"drawEllipse",x:13,y:13,width:68,height:68,fill:"#00000000",stroke:"#C7D3B5",
        lineWidth:.6,opacity:.69});
    tree_array_append(shapes,@{type:"drawEllipse",id:"aotai-thumb",x:33,y:33,width:28,height:28,
        fill:"#DFE7BE",stroke:"#F1F8DC",lineWidth:1});
    AutoTree node=canvas("aotai-stick",shapes,94,94);
    node.accessibilityLabel="移动摇杆";node.gestures=pad_gesture(&move);return node;
}
static AutoTree walk_control(void) {
    AutoTree a=tree_newarr();
    const ActionFn handler=&toggle_walk;
    tree_array_append(a,chip("aotai-autowalk-label","沿路前行",14,100,44,"#243A2C"));
    return @{type:"buttonArea",id:"aotai-autowalk",width:100,height:44,cornerRadius:9,sub:a,action:handler};
}
static AutoTree control(const char *id,const char *caption,int w,int h,const char *color,ActionFn tap) {
    AutoTree a=tree_newarr();tree_array_append(a,chip("",caption,13,w,h,color));
    return @{type:"buttonArea",id:id,width:w,height:h,cornerRadius:9,sub:a,action:tap};
}
static void update_speed(AutoTree root,unsigned value) {
    if(value<1||value>20||walker.speed==value)return;
    walker.speed=value;
    char title[40];snprintf(title,sizeof title,"行走速度 · %u×",value);
    ccd_ui_id(root,"aotai-speed-value").text=title;
    ccd_ui_id(root,"aotai-speed-slider").value=(int)value;
    printf("LONGWANG debug multiplier=%u at %.1fm\n",value,walker.mark);fflush(stdout);
}
static void slide_speed(AutoTree root,AutoTree sender) {
    (void)sender;
    if(!debug_open)return;
    const double value=(double)ccd_ui_id(root,"aotai-speed-slider").value;
    if(isfinite(value)&&value>=1&&value<=20)update_speed(root,(unsigned)lround(value));
}
static void normal_speed(AutoTree root,AutoTree sender) {
    (void)sender;if(debug_open)update_speed(root,1);
}
static void max_speed(AutoTree root,AutoTree sender) {
    (void)sender;if(debug_open)update_speed(root,20);
}
static void camera_mode(AutoTree root,AutoTree sender) {
    (void)root;(void)sender;
    if(!debug_open)return;
    walker.third_person=!walker.third_person;
    ccd_ui_id(root,"aotai-camera").text=walker.third_person?"第三人称":"第一人称";
    printf("LONGWANG camera mode=%u\n",walker.third_person);fflush(stdout);
}
static void toggle_debug(AutoTree root,AutoTree sender);
static void open_debug_map(AutoTree root,AutoTree sender);
static void open_map(AutoTree root,AutoTree sender);
static void rebuild_bigmap(AutoTree root);
static void face_hiker(AutoTree root,AutoTree sender) {
    (void)sender;
    if(!debug_open)return;
    walker.third_person=1;
    walker.yaw=remainderf(walker.heading+3.14159265f,6.2831853f);
    walker.pitch=-.045f;
    ccd_ui_id(root,"aotai-camera").text="第三人称";
}
static AutoTree debug_panel(void) {
    const int w=width>=320?280:width-20;
    char title[40];snprintf(title,sizeof title,"行走速度 · %u×",walker.speed);
    AutoTree headings=tree_newarr(), rows=tree_newarr(), choices=tree_newarr(), views=tree_newarr(), tabs=tree_newarr();
    tree_array_append(headings,label("aotai-debug-title","Debug · 徒步测试",16,"#F2F5E6"));
    tree_array_append(headings,control("aotai-debug-close","返回游戏",78,34,"#30473B",&toggle_debug));
    tree_array_append(rows,@{type:"hstack",spacing:16,sub:headings});
    tree_array_append(rows,label("aotai-speed-value",title,14,"#F2F5E6"));
    tree_array_append(rows,@{type:"slider",id:"aotai-speed-slider",accessibilityLabel:"行走速度",
        minimum:1,maximum:20,step:1,value:(int)walker.speed,width:w-34,height:32,action:&slide_speed});
    tree_array_append(choices,control("aotai-speed-normal","1×",49,33,"#30473B",&normal_speed));
    tree_array_append(choices,control("aotai-speed-max","20×",55,33,"#3B624E",&max_speed));
    const ActionFn change_camera=&camera_mode;
    tree_array_append(views,chip("aotai-camera",walker.third_person?"第三人称":"第一人称",13,92,33,"#30473B"));
    tree_array_append(choices,@{type:"buttonArea",id:"aotai-camera-toggle",width:92,height:33,
        cornerRadius:9,sub:views,action:change_camera});
    tree_array_append(rows,@{type:"hstack",spacing:5,sub:choices});
    AutoTree more=tree_newarr();
    tree_array_append(more,control("aotai-map-debug","地图瞬移",88,34,"#365849",&open_debug_map));
    tree_array_append(more,control("aotai-face-hiker","查看人物正面",108,34,"#30473B",&face_hiker));
    tree_array_append(rows,@{type:"hstack",spacing:6,sub:more});
    tree_array_append(tabs,@{type:"vstack",spacing:5,sub:rows});
    return @{type:"zstack",width:w,height:192,cornerRadius:13,colorbg:"#152920",sub:tabs};
}
static void toggle_debug(AutoTree root,AutoTree sender) {
    (void)sender;
    if(state!=1||!opened_after||bigmap)return;
    debug_open=!debug_open;look_active=0;forward=strafe=accumulator=0;
    adjust_thumb(root,0,0);
    AutoTree overlay=ccd_ui_id(root,"aotai-debug-overlay"),items=tree_newarr();
    if(debug_open) {
        tree_array_append(items,@{type:"modifiedContent",id:"aotai-debug-scrim",width:width,
            height:height,colorbg:"#000000",opacity:.50,sub:tree_newarr()});
        tree_array_append(items,debug_panel());
    }
    overlay.sub=items;overlay.width=debug_open?width:0;overlay.height=debug_open?height:0;
    printf("LONGWANG debug open=%d at %.1fm\n",debug_open,walker.mark);fflush(stdout);
}
static void add_line(AutoTree bits,float x,float y,float x2,float y2,const char *color,float size) {
    tree_array_append(bits,@{type:"drawLine",x:x,y:y,x2:x2,y2:y2,stroke:color,lineWidth:size});
}
static const float stops[]={0,50,TRAIL_FIRE_METRE,TRAIL_CAMP_METRE,TRAIL_END_METRE};
static const char *stop_names[]={"旧入口","浅溪渡口","火烧坡","药棚营地","2900 营地"};
static float screen_x(float x){return map_w*.5f+(x-map_cx)*map_scale;}
static float screen_z(float z){return map_h*.5f+(z-map_cz)*map_scale;}
static void path_command(AutoTree path,const char *type,float x,float y) {
    tree_array_append(path,@{type:type,x:x,y:y});
}
static void marker(AutoTree path,float x,float y,float r,const char *fill) {
    tree_array_append(path,@{type:"drawEllipse",x:x-r,y:y-r,width:r*2,height:r*2,
        fill:fill,stroke:"#F0F6E9",lineWidth:1.2});
}
static void close_map(AutoTree root,AutoTree sender) {
    (void)sender;
    bigmap=map_pick_valid=0;
    rebuild_bigmap(root);
}
static void draw_map_pin(AutoTree root) {
    AutoTree symbol=tree_newarr();
    if(map_pick_valid)marker(symbol,screen_x(map_selected_x),screen_z(map_selected_z),6,"#FC9367");
    ccd_ui_id(root,"aotai-world-pin").sub=symbol;
}
static void select_point(AutoTree root,float x,float z) {
    if(bigmap!=2)return;
    map_selected_x=x;map_selected_z=z;
    map_pick_valid=valley_walkable(&valley,x,z);
    ccd_ui_id(root,"aotai-map-tip").text=map_pick_valid?"已选中落点 · 点击瞬移确认":"超出可探索区域，请重选";
    draw_map_pin(root);
}
static void select_map(AutoTree root,AutoTree sender) {
    if(bigmap!=2 || !gesture_done(sender))return;
    const double x=(double)sender.x,y=(double)sender.y;
    if(!isfinite(x)||!isfinite(y)||x<0||x>map_w||y<0||y>map_h||map_scale<=0)return;
    select_point(root,map_cx+(float)(x-map_w*.5)/map_scale,map_cz+(float)(y-map_h*.5)/map_scale);
}
static void select_stop(AutoTree root,float metre) {
    const Waypoint p=valley_at(&valley,metre);
    select_point(root,p.x,p.z);
}
static void select_entry(AutoTree r,AutoTree s){(void)s;select_stop(r,0);}
static void select_fire(AutoTree r,AutoTree s){(void)s;select_stop(r,TRAIL_FIRE_METRE-8);}
static void select_yaopeng(AutoTree r,AutoTree s){(void)s;select_stop(r,TRAIL_CAMP_METRE-9);}
static void select_camp(AutoTree r,AutoTree s){(void)s;select_stop(r,TRAIL_END_METRE-9);}
static void teleport_map(AutoTree root,AutoTree sender) {
    (void)sender;
    if(bigmap!=2||!map_pick_valid)return;
    if(!walker_teleport(&walker,&valley,map_selected_x,map_selected_z)){
        ccd_ui_id(root,"aotai-map-tip").text="落点有障碍，请在附近重选";
        return;
    }
    float offset;
    valley_project_world(&valley,walker.foot.x,walker.foot.z,&offset);
    printf("LONGWANG map teleport x=%.2f z=%.2f mark=%.1f off-trail=%.1fm\n",
        walker.foot.x,walker.foot.z,walker.mark,offset);fflush(stdout);
    last_status=-1;map_x=INFINITY;final_report=0;trail_meter=(Meter){0};
    ccd_ui_id(root,"aotai-autowalk-label").text="沿路前行";
    close_map(root,sender);
}
static void rebuild_bigmap(AutoTree root) {
    AutoTree overlay=ccd_ui_id(root,"aotai-world-overlay"),items=tree_newarr();
    overlay.width=bigmap?width:0;overlay.height=bigmap?height:0;
    if(!bigmap){overlay.sub=items;return;}
    map_w=(int)fminf(width-26,720);
    map_h=(int)fminf(height-(bigmap==2?140:100),620);
    if(map_w<90||map_h<45) {
        tree_array_append(items,control("aotai-close-map-short","关闭地图",94,34,"#365849",&close_map));
        overlay.sub=items;return;
    }
    const Height *f=&valley.far;
    map_cx=860;map_cz=-2210;
    map_scale=fminf((map_w-30)/7900.f,(map_h-25)/12000.f);
    AutoTree bits=tree_newarr(),route=tree_newarr(),contour=tree_newarr();
    tree_array_append(bits,@{type:"drawRect",x:0,y:0,width:map_w,height:map_h,radius:7,fill:"#1F342E"});
    for(unsigned i=0;i<valley.route_count;i+=5)
        path_command(route,i?"lineTo":"move",screen_x(valley.route[i].x),screen_z(valley.route[i].z));
    const Waypoint end=valley_at(&valley,TRAIL_END_METRE);
    path_command(route,"lineTo",screen_x(end.x),screen_z(end.z));
    // The canvas uses round stroke caps/joins, so a stroke 6 km wide
    // gives the whole 3 km corridor without square cell artifacts.
    tree_array_append(bits,@{type:"drawPath",stroke:"#415A46",lineWidth:2*TRAIL_RADIUS*map_scale,sub:route});
    // Contours are calculated from the same elevation grid as the walking and camera, not a route thumbnail.
    enum { NX=35,NY=34 };
    float elevation[NY+1][NX+1];
    for(int j=0;j<=NY;j++)for(int i=0;i<=NX;i++){
        const float x=map_cx+(map_w*(i/(float)NX-.5f))/map_scale;
        const float z=map_cz+(map_h*(j/(float)NY-.5f))/map_scale;
        elevation[j][i]=valley_height(&valley,x,z)+f->base;
    }
    for(int j=0;j<NY;j++)for(int i=0;i<NX;i++){
        const float px=map_w*(i/(float)NX),py=map_h*(j/(float)NY);
        const float dx=map_w/(float)NX,dy=map_h/(float)NY;
        const float ex[4]={px,px+dx,px+dx,px},ey[4]={py,py,py+dy,py+dy};
        const float v[4]={elevation[j][i],elevation[j][i+1],elevation[j+1][i+1],elevation[j+1][i]};
        for(int y=1500;y<=3700;y+=250){
            float xs[4],ys[4];unsigned n=0;
            for(unsigned k=0;k<4;k++){
                const unsigned b=(k+1)%4;
                if((v[k]>=y)==(v[b]>=y))continue;
                const float a=(y-v[k])/(v[b]-v[k]);
                xs[n]=ex[k]+a*(ex[b]-ex[k]);ys[n++]=ey[k]+a*(ey[b]-ey[k]);
            }
            for(unsigned k=0;k+1<n;k+=2){path_command(contour,"move",xs[k],ys[k]);path_command(contour,"lineTo",xs[k+1],ys[k+1]);}
        }
    }
    tree_array_append(bits,@{type:"drawPath",stroke:"#80927A",lineWidth:.7,opacity:.57,sub:contour});
    tree_array_append(bits,@{type:"drawPath",stroke:"#F5CF80",lineWidth:2.4,sub:route});
    for(unsigned i=0;i<sizeof stops/sizeof *stops;i++){
        if(map_h<190&&i==1)continue;
        const Waypoint at=valley_at(&valley,stops[i]);
        const float x=screen_x(at.x),y=screen_z(at.z);
        marker(bits,x,y,3,"#E1B756");
        const float shift=i==1?-62:i==2?-60:7;
        tree_array_append(bits,@{type:"drawText",x:x+shift,y:y+(i==1?6:-8),text:stop_names[i],fontSize:11,color:"#F4F0DE"});
    }
    marker(bits,screen_x(walker.foot.x),screen_z(walker.foot.z),4.7,"#58CACC");
    tree_array_append(bits,@{type:"drawText",x:9,y:8,text:"↑ 北",fontSize:13,color:"#E2ECE0"});
    const float scale=1000*map_scale;
    add_line(bits,10,map_h-12,10+scale,map_h-12,"#D4E1D8",1.8);
    tree_array_append(bits,@{type:"drawText",x:10,y:map_h-28,text:"1 km",fontSize:10,color:"#D4E1D8"});
    AutoTree stack=tree_newarr(),header=tree_newarr(),planes=tree_newarr(),footer=tree_newarr();
    tree_array_append(header,label("",bigmap==2?"地形地图 · Debug":"地形地图",17,"#E6F2E8"));
    tree_array_append(header,control("aotai-close-map","关闭地图",78,33,"#365849",&close_map));
    tree_array_append(stack,@{type:"hstack",spacing:12,sub:header});
    tree_array_append(planes,canvas("aotai-world-map",bits,map_w,map_h));
    tree_array_append(planes,canvas("aotai-world-pin",tree_newarr(),map_w,map_h));
    AutoTree board=@{type:"zstack",width:map_w,height:map_h,sub:planes};
    board.accessibilityLabel="区域地图画布";
    if(bigmap==2){
        AutoTree gestures=tree_newarr();
        tree_array_append(gestures,@{type:"dragGesture",minimumDistance:0,continuous:0,action:&select_map});
        board.gestures=gestures;
    }
    tree_array_append(stack,board);
    tree_array_append(stack,label("aotai-map-tip",bigmap==2?"选择地图落点，再确认瞬移":"青色为当前位置 · 主线周边 3 公里可探索",12,"#D5E9DC"));
    if(bigmap==2){
        tree_array_append(footer,control("aotai-loc-entry","入口",43,30,"#365849",&select_entry));
        tree_array_append(footer,control("aotai-loc-fire","火烧坡",55,30,"#365849",&select_fire));
        tree_array_append(footer,control("aotai-loc-yao","药棚",48,30,"#365849",&select_yaopeng));
        tree_array_append(footer,control("aotai-loc-camp","2900",47,30,"#365849",&select_camp));
        tree_array_append(footer,control("aotai-map-teleport","确认瞬移",70,30,"#865640",&teleport_map));
        tree_array_append(stack,@{type:"hstack",spacing:4,sub:footer});
    }
    tree_array_append(items,@{type:"vstack",width:map_w+16,height:map_h+(bigmap==2?105:67),spacing:5,
        cornerRadius:12,colorbg:"#172820",sub:stack});
    overlay.sub=items;
    if(map_pick_valid)draw_map_pin(root);
}
static void open_map(AutoTree root,AutoTree sender) {
    (void)sender;
    if(state!=1||!opened_after||debug_open||bigmap)return;
    forward=strafe=accumulator=0;look_active=0;bigmap=1;map_pick_valid=0;
    adjust_thumb(root,0,0);rebuild_bigmap(root);
}
static void open_debug_map(AutoTree root,AutoTree sender) {
    if(state!=1||!debug_open||bigmap)return;
    toggle_debug(root,sender);
    bigmap=2;map_pick_valid=0;
    rebuild_bigmap(root);
}
static AutoTree map_background(void) {
    AutoTree bits=tree_newarr();
    tree_array_append(bits,@{type:"drawRect",x:0,y:0,width:MAP_SIZE,height:MAP_SIZE,radius:9,
        fill:"#21352E",stroke:"#8BA49D",lineWidth:1,opacity:.94});
    for(int i=29;i<MAP_SIZE;i+=29) {
        add_line(bits,i,8,i,MAP_SIZE-8,"#354E44",.8f);
        add_line(bits,8,i,MAP_SIZE-8,i,"#354E44",.8f);
    }
    return bits;
}
static void refresh_minimap(AutoTree root) {
    if(hypotf(walker.foot.x-map_x,walker.foot.z-map_z)<1.3f &&
        fabsf(remainderf(walker.yaw-map_yaw,6.2831853f))<.12f && walker.finished==map_finished)return;
    map_x=walker.foot.x;map_z=walker.foot.z;map_yaw=walker.yaw;map_finished=walker.finished;
    AutoTree bits=tree_newarr(),pasts=tree_newarr(),future=tree_newarr();
    int previous_style=-1;
    const float mid=MAP_SIZE*.5f,scale=.62f,begin=fmaxf(0,walker.mark-54.f),end=fminf(TRAIL_END_METRE,walker.mark+70.f);
    Waypoint last=valley_at(&valley,begin);
    float x=mid+(last.x-map_x)*scale,y=mid+(last.z-map_z)*scale;
    for(float step=fminf(begin+4.f,end);step>begin;) {
        Waypoint here=valley_at(&valley,step);
        float sx=mid+(here.x-map_x)*scale,sy=mid+(here.z-map_z)*scale;
        if(fminf(fminf(x,y),fminf(sx,sy))>=8.f && fmaxf(fmaxf(x,y),fmaxf(sx,sy))<=MAP_SIZE-8.f) {
            int next_style=step>=walker.mark;
            AutoTree path=next_style?future:pasts;
            if(next_style!=previous_style)tree_array_append(path,@{type:"move",x:x,y:y});
            tree_array_append(path,@{type:"lineTo",x:sx,y:sy});
            previous_style=next_style;
        } else previous_style=-1;
        if(step>=end)break;
        x=sx;y=sy;step=fminf(step+4.f,end);
    }
    tree_array_append(bits,@{type:"drawPath",stroke:"#90B3A1",lineWidth:2.1,sub:pasts});
    tree_array_append(bits,@{type:"drawPath",stroke:"#F6DD9A",lineWidth:2.1,sub:future});
    const float ahead[]={TRAIL_FIRE_METRE,TRAIL_CAMP_METRE,TRAIL_END_METRE};
    for(unsigned i=0;i<3;i++) {
        if(ahead[i]<begin||ahead[i]>end)continue;
        Waypoint p=valley_at(&valley,ahead[i]);
        float a=mid+(p.x-map_x)*scale,b=mid+(p.z-map_z)*scale;
        if(a>8&&a<MAP_SIZE-8&&b>8&&b<MAP_SIZE-8)
            tree_array_append(bits,@{type:"drawEllipse",x:a-3,y:b-3,width:6,height:6,
                fill:i?"#FFCA72":"#F38963",stroke:"#FAF8E4",lineWidth:1});
    }
    float fx=sinf(map_yaw),fy=-cosf(map_yaw),rx=-fy,ry=fx;
    const float dx=mid+fx*7,dy=mid+fy*7,bx=mid-fx*4,by=mid-fy*4;
    add_line(bits,dx,dy,bx+rx*4,by+ry*4,"#EBFBF1",2.2f);
    add_line(bits,dx,dy,bx-rx*4,by-ry*4,"#EBFBF1",2.2f);
    add_line(bits,bx-rx*4,by-ry*4,bx+rx*4,by+ry*4,"#EBFBF1",2.2f);
    ccd_ui_id(root,"aotai-minimap").sub=bits;
}
static void fit(AutoTree root) {
    char *panels[]={"aotai-viewport","aotai-sdl","aotai-aim","aotai-overlay"};
    for(unsigned i=0;i<sizeof panels/sizeof *panels;i++) {
        AutoTree p=ccd_ui_id(root,panels[i]);p.width=width;p.height=height;
    }
    char *edges[]={"aotai-title-anchor","aotai-stats-anchor","aotai-stick-anchor","aotai-walk-anchor","aotai-credit-anchor"};
    int margin=width>=480 ? 19:10;
    for(unsigned i=0;i<sizeof edges/sizeof *edges;i++) {
        AutoTree p=ccd_ui_id(root,edges[i]);p.width=width-2*margin;p.height=height-2*margin;
    }
    int size=width>=480 ? 176:120;
    ccd_ui_id(root,"aotai-credit").opacity=(width>=650 && height>=330)?1:0;
    ccd_ui_id(root,"aotai-status").width=width>=480?228:(int)clampf(width-MAP_SIZE-3*margin,97,212);
    ccd_ui_id(root,"aotai-title").width=size;
    ccd_ui_id(root,"aotai-message").width=width>410?390:width-18;
    if(debug_open) {
        AutoTree overlay=ccd_ui_id(root,"aotai-debug-overlay"),items=tree_newarr();
        tree_array_append(items,@{type:"modifiedContent",id:"aotai-debug-scrim",width:width,
            height:height,colorbg:"#000000",opacity:.50,sub:tree_newarr()});
        tree_array_append(items,debug_panel());
        overlay.sub=items;overlay.width=width;overlay.height=height;
    }
    if(bigmap)rebuild_bigmap(root);
}
static void set_game_controls(AutoTree root,int visible) {
    ccd_ui_id(root,"aotai-stick-anchor").opacity=visible;
    ccd_ui_id(root,"aotai-walk-anchor").opacity=visible;
    ccd_ui_id(root,"aotai-stats-anchor").opacity=visible;
}
static void layout(AutoTree root,AutoTree sender) {
    double w=(double)sender.measuredWidth,h=(double)sender.measuredHeight;
    if(!(w>=120 && h>=120 && w<=4096 && h<=4096))return;
    seen_layout=1;
    if(width==(int)w && height==(int)h)return;
    width=(int)w;height=(int)h;resize_at=SDL_GetTicksNS();fit(root);
}
static AutoTree root_nodes(void) {
    AutoTree layers=tree_newarr();
    tree_array_append(layers,@{type:"sdl",id:"aotai-sdl",width:INITIAL_W,height:INITIAL_H});
    AutoTree clear=tree_newarr();
    tree_array_append(clear,@{type:"drawRect",x:0,y:0,width:3,height:3,fill:"#00000000"});
    AutoTree aim=canvas("aotai-aim",clear,INITIAL_W,INITIAL_H);
    aim.accessibilityLabel="右侧拖动转动视角";aim.gestures=pad_gesture(&look);
    tree_array_append(layers,aim);
    AutoTree labels=tree_newarr();
    tree_array_append(labels,chip("aotai-title","鳌太线",18,176,37,"#1A3127"));
    tree_array_append(labels,chip("aotai-status","旧入口 · 0 / 5581 m",12,176,25,"#203B2C"));
    tree_array_append(layers,anchor("aotai-title-anchor","topLeft",@{type:"vstack",spacing:4,sub:labels}));
    AutoTree hud=tree_newarr();
    AutoTree maps=tree_newarr();
    tree_array_append(maps,canvas("aotai-minimap-background",map_background(),MAP_SIZE,MAP_SIZE));
    AutoTree minimap=canvas("aotai-minimap",tree_newarr(),MAP_SIZE,MAP_SIZE);
    minimap.accessibilityLabel="小地图 · 北向上";tree_array_append(maps,minimap);
    AutoTree mini=tree_newarr();
    tree_array_append(mini,@{type:"zstack",width:MAP_SIZE,height:MAP_SIZE,sub:maps});
    tree_array_append(hud,@{type:"buttonArea",width:MAP_SIZE,height:MAP_SIZE,sub:mini,
        accessibilityLabel:"打开地图",action:&open_map});
    tree_array_append(hud,chip("aotai-fps","提交 — FPS",12,MAP_SIZE,25,"#243A2C"));
    tree_array_append(layers,anchor("aotai-stats-anchor","topRight",@{type:"vstack",spacing:4,sub:hud}));
    tree_array_append(layers,anchor("aotai-stick-anchor","bottomLeft",move_control()));
    AutoTree controls=tree_newarr();
    tree_array_append(controls,control("aotai-debug","Debug",66,41,"#243A2C",&toggle_debug));
    tree_array_append(controls,walk_control());
    tree_array_append(layers,anchor("aotai-walk-anchor","bottomRight",@{type:"vstack",spacing:6,sub:controls}));
    AutoTree credit=chip("aotai-credit","© OpenStreetMap contributors · Copernicus DEM",10,274,21,"#203629");
    tree_array_append(layers,anchor("aotai-credit-anchor","bottom",credit));
    AutoTree overlay=tree_newarr();
    tree_array_append(overlay,chip("aotai-message","正在加载鳌太线…",15,370,65,"#20382D"));
    tree_array_append(layers,@{type:"zstack",id:"aotai-overlay",width:INITIAL_W,height:INITIAL_H,sub:overlay});
    tree_array_append(layers,@{type:"zstack",id:"aotai-debug-overlay",width:0,height:0,sub:tree_newarr()});
    tree_array_append(layers,@{type:"zstack",id:"aotai-world-overlay",width:0,height:0,sub:tree_newarr()});
    AutoTree parts=tree_newarr();
    tree_array_append(parts,@{type:"zstack",id:"aotai-viewport",width:INITIAL_W,height:INITIAL_H,sub:layers});
    AutoTree slots=tree_newarr();
    tree_array_append(slots,@{type:"geometryReader",sub:parts,action:&layout});
    AutoTree base=tree_newarr();tree_array_append(base,@{type:"safeArea",sub:slots});
    tree_array_append(base,@{type:"timer",interval:1.0/60.0,repeats:1,action:&tick});
    return component(base);
}
static unsigned ms_bin(Uint64 ns) {
    Uint64 n=(ns+500000)/1000000;
    return (unsigned)(n>=HIST ? HIST-1:n);
}
static unsigned percentile(const unsigned *h,unsigned n,unsigned q) {
    if(n==0)return 0;
    unsigned sum=0,cutoff=(n*q+99)/100;
    for(unsigned i=0;i<HIST;i++){sum+=h[i];if(sum>=cutoff)return i;}
    return HIST-1;
}
static void meter_add(Meter *m,Uint64 begun,Uint64 ended,int result) {
    if(!m->first)m->first=begun;
    ++m->attempts;
    if(result!=1){++m->skipped;return;}
    ++m->frames;++m->cpu[ms_bin(ended-begun)];
    if(m->last) {
        Uint64 d=ended-m->last;
        ++m->gaps;++m->gap[ms_bin(d)];m->span_ns+=d;
    }
    m->last=ended;
}
static float cadence(const Meter *m) {
    return m->span_ns ? (float)((double)m->gaps*1000000000./(double)m->span_ns):0;
}
static void report(const char *key,const Meter *m) {
    printf("LONGWANG %s fps=%.2f span=%.2fs frames=%u attempts=%u skipped=%u interval-p50=%ums p95=%ums p99=%ums submit-cpu-p95=%ums drawable=%ux%u\n",
        key,cadence(m),(double)m->span_ns/1e9,m->frames,m->attempts,m->skipped,
        percentile(m->gap,m->gaps,50),percentile(m->gap,m->gaps,95),
        percentile(m->gap,m->gaps,99),percentile(m->cpu,m->frames,95),video_width(),video_height());
    fflush(stdout);
}
static void failure(AutoTree root,const char *text) {
    state=-1;forward=strafe=0;
    set_game_controls(root,0);
    ccd_ui_id(root,"aotai-message").text=text;
    ccd_ui_id(root,"aotai-overlay").opacity=1;
    fprintf(stderr,"LONGWANG runtime: %s\n",text);fflush(stderr);
}
static void refresh(AutoTree root) {
    const int rounded=walker.finished ? 5581 : (int)lroundf(walker.mark);
    if(last_status!=rounded) {
        char title[96];
        const char *landmark=walker.finished?"已到达 · 2900 营地":rounded<31?"旧入口":rounded<=67?"浅溪渡口":
            rounded<=370?"林下上坡":rounded<3520?"湿石林径":rounded<3990?"火烧坡":
            rounded<4160?"药棚营地":rounded<5500?"药棚至 2900 林脊":"2900 营地";
        snprintf(title,sizeof title,"%s · %d / 5581 m",landmark,rounded);
        ccd_ui_id(root,"aotai-status").text=title;
        last_status=rounded;
    }
    char pace[32];snprintf(pace,sizeof pace,"提交 %.0f FPS",last_fps);
    ccd_ui_id(root,"aotai-fps").text=last_fps>0 ? pace:"提交 — FPS";
}
static void size_for_display(int *w,int *h) {
    // Cap drawable area, not the view or aspect ratio. HD sampling remains
    // above points without forcing a full 2x render on a 13-inch viewport.
    const float scale=fminf(1.85f,sqrtf(2080000.f/((float)width*height)));
    *w=(int)ceilf(width*scale);*h=(int)ceilf(height*scale);
}
static void tick(AutoTree root,AutoTree sender) {
    (void)sender;
    Uint64 now=SDL_GetTicksNS();
    if(state<0)return;
    if(state==0) {
        if(!seen_layout && now-started_at<250000000u)return;
        if(!valley_load(&valley)){failure(root,"地形文件缺失或损坏");return;}
        walker_reset(&walker,&valley);
        int w,h;size_for_display(&w,&h);
        if(!video_open(w,h,&valley)) {
            fprintf(stderr,"LONGWANG GPU start: %s\n",video_error());
            failure(root,"无法启动 SDL3 / Metal 画面");return;
        }
        configured_w=width;configured_h=height;
        opened_at=SDL_GetTicksNS();last_ns=opened_at;state=1;return;
    }
    if((width!=configured_w || height!=configured_h) && now-resize_at>=200000000u) {
        int w,h;size_for_display(&w,&h);
        // CCD's SDL driver keeps the drawable at the creation size.
        int updated=video_resize(w,h);
        if(updated<0){failure(root,"无法调整渲染窗口");return;}
        if(updated){configured_w=width;configured_h=height;}
        last_ns=resize_at=SDL_GetTicksNS();return;
    }
    Uint64 begun=SDL_GetTicksNS(),dt=begun-last_ns;last_ns=begun;
    if(dt>400000000u){forward=strafe=0;adjust_thumb(root,0,0);}
    accumulator=(debug_open||bigmap)?0.f:fminf(.11f,accumulator+(float)((double)dt/1e9));
    for(int i=0;i<7 && accumulator>=1.f/60.f;i++) {
        const int assist=walker.assisted;
        if(look_active)walker.assisted=0;
        walker_tick(&walker,&valley,forward,strafe);
        if(look_active && !walker.finished)walker.assisted=assist;
        accumulator-=1.f/60.f;
    }
    if(!reported_fire&&walker.progress>=TRAIL_FIRE_METRE) {
        reported_fire=1;printf("LONGWANG reached fire at %.1fm\n",walker.progress);fflush(stdout);
    }
    const int result=video_draw(&walker,(float)((begun-opened_at)%180000000000u)*1.e-9f);
    const Uint64 ended=SDL_GetTicksNS();
    if(result==1) {
        fail_streak=0;
        if(!opened_after) {
            opened_after=ended;
            // Remove the blocking loading surface after the first real drawable.
            AutoTree overlay=ccd_ui_id(root,"aotai-overlay");overlay.sub=tree_newarr();
            overlay.width=0;overlay.height=0;
            set_game_controls(root,1);
            printf("LONGWANG first frame %.1fms\n",(double)(ended-started_at)/1e6);fflush(stdout);
        }
    } else if(result<0 && ++fail_streak>=15) {
        fprintf(stderr,"LONGWANG frame: %s\n",SDL_GetError());
        failure(root,"渲染已停止，请重新运行");return;
    }
    if(!opened_after)return;
    meter_add(&window_meter,begun,ended,result);
    if(!final_report && (walker.walked>.05f || (walker.finished && trail_meter.frames))) {
        meter_add(&trail_meter,begun,ended,result);
    }
    if(walker.finished && !final_report) {
        final_report=1;report("route-pacing",&trail_meter);
        ccd_ui_id(root,"aotai-autowalk-label").text="返回起点";
    }
    if(window_meter.last-window_meter.first>=3000000000u && window_meter.frames>2) {
        last_fps=cadence(&window_meter);
        if(!walker.finished)report("window",&window_meter);
        window_meter=(Meter){0};
    }
    if(ended-hud_at>=400000000u){hud_at=ended;refresh(root);if(!debug_open&&!bigmap)refresh_minimap(root);}
}
int main(void) {
    started_at=SDL_GetTicksNS();
    UIContainer program=ccd_ui_create();
    if(program<0){fputs("LONGWANG CCDUI unavailable\n",stderr);return 1;}
    AutoTree root=root_nodes();fit(root);set_game_controls(root,0);
    ccd_ui_attach(program,root);
    ccd_ui_show(program,UIShowTypeEditorTab);
    const int status=ccd_ui_start();
    video_close();valley_free(&valley);
    return status;
}

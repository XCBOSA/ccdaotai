#include <SDL3/SDL.h>
#include <autotree.h>
#include <ccdui.h>
#include <ccduicomp.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "valley.h"

enum { INITIAL_W=780, INITIAL_H=462,HIST=301 };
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
static float forward,strafe,grab_yaw,grab_pitch,accumulator;
static Uint64 opened_at,started_at,last_ns,opened_after,resize_at,hud_at;
static int last_status=(-1);
static float last_fps;
static void tick(AutoTree root,AutoTree sender);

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
    if(state!=1)return;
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
    if(state!=1 || gesture_done(sender)) {look_active=0;return;}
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
    (void)sender;if(state!=1)return;
    if(walker.finished) {
        walker_reset(&walker,&valley);
        window_meter=(Meter){0};trail_meter=(Meter){0};final_report=0;last_status=-1;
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
    ccd_ui_id(root,"aotai-status").width=size;
    ccd_ui_id(root,"aotai-title").width=size;
    ccd_ui_id(root,"aotai-message").width=width>410?390:width-18;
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
    tree_array_append(labels,chip("aotai-title","龙王河谷",18,176,37,"#1A3127"));
    tree_array_append(labels,chip("aotai-status","旧入口 · 0 / 370 m",12,176,25,"#203B2C"));
    tree_array_append(layers,anchor("aotai-title-anchor","topLeft",@{type:"vstack",spacing:4,sub:labels}));
    tree_array_append(layers,anchor("aotai-stats-anchor","topRight",chip("aotai-fps","提交 — FPS",12,98,25,"#243A2C")));
    tree_array_append(layers,anchor("aotai-stick-anchor","bottomLeft",move_control()));
    tree_array_append(layers,anchor("aotai-walk-anchor","bottomRight",walk_control()));
    AutoTree credit=chip("aotai-credit","© OpenStreetMap contributors · Copernicus DEM",10,274,21,"#203629");
    tree_array_append(layers,anchor("aotai-credit-anchor","bottom",credit));
    AutoTree overlay=tree_newarr();
    tree_array_append(overlay,chip("aotai-message","正在加载龙王河谷…",15,370,65,"#20382D"));
    tree_array_append(layers,@{type:"zstack",id:"aotai-overlay",width:INITIAL_W,height:INITIAL_H,sub:overlay});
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
    ccd_ui_id(root,"aotai-message").text=text;
    ccd_ui_id(root,"aotai-overlay").opacity=1;
    fprintf(stderr,"LONGWANG runtime: %s\n",text);fflush(stderr);
}
static void refresh(AutoTree root) {
    const int rounded=walker.finished ? 370 : (int)lroundf(walker.progress);
    if(last_status!=rounded) {
        char title[96];
        const char *landmark=walker.finished?"已到达 · 林下步道":rounded<31?"旧入口":rounded<=67?"浅溪渡口":"林下上坡";
        snprintf(title,sizeof title,"%s · %d / 370 m",landmark,rounded);
        ccd_ui_id(root,"aotai-status").text=title;
        last_status=rounded;
    }
    char pace[32];snprintf(pace,sizeof pace,"提交 %.0f FPS",last_fps);
    ccd_ui_id(root,"aotai-fps").text=last_fps>0 ? pace:"提交 — FPS";
}
static void size_for_display(int *w,int *h) {
    // Cap drawable area, not the view or aspect ratio. HD sampling remains
    // above points without forcing a full 2x render on a 13-inch viewport.
    const float scale=fminf(1.70f,sqrtf(1360000.f/((float)width*height)));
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
    accumulator=fminf(.11f,accumulator+(float)((double)dt/1e9));
    for(int i=0;i<7 && accumulator>=1.f/60.f;i++) {
        const int assist=walker.assisted;
        if(look_active)walker.assisted=0;
        walker_step(&walker,&valley,forward,strafe,1.f/60.f);
        if(look_active && !walker.finished)walker.assisted=assist;
        accumulator-=1.f/60.f;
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
    if(ended-hud_at>=400000000u){hud_at=ended;refresh(root);}
}
int main(void) {
    started_at=SDL_GetTicksNS();
    UIContainer program=ccd_ui_create();
    if(program<0){fputs("LONGWANG CCDUI unavailable\n",stderr);return 1;}
    AutoTree root=root_nodes();fit(root);
    ccd_ui_attach(program,root);
    ccd_ui_show(program,UIShowTypeEditorTab);
    const int status=ccd_ui_start();
    video_close();valley_free(&valley);
    return status;
}

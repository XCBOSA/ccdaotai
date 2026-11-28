#include "valley.h"
#include <SDL3/SDL.h>
#include <ccd_sdl.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {float matrix[16],eye[4],right[4],up[4],forward[4];} Camera;
static SDL_Window *window;
static SDL_GPUDevice *gpu;
static SDL_GPUGraphicsPipeline *pipeline;
static SDL_GPUBuffer *buffer;
static SDL_GPUTexture *depth;
static Span sky,far,water,near[TILE_LIMIT];
static unsigned near_count,depth_w,depth_h,asset_size,row_size;
static int initialized,primed,surface_w,surface_h;
static char diagnostic[360];

static SDL_GPUShader *shader(const char *code,size_t n,const char *entry,SDL_GPUShaderStage stage) {
    const SDL_GPUShaderCreateInfo info={
        .code=(const Uint8 *)code,.code_size=n,.entrypoint=entry,.format=SDL_GPU_SHADERFORMAT_MSL,
        .stage=stage,.num_uniform_buffers=1
    };
    return SDL_CreateGPUShader(gpu,&info);
}
static int setup(void) {
    const size_t limit=28000;
    FILE *f=fopen("Shaders/valley.metal","rb");
    if(!f)return SDL_SetError("找不到 Shaders/valley.metal");
    char *code=(char *)malloc(limit+1);
    if(!code){fclose(f);return SDL_SetError("光影内存不足");}
    size_t size=fread(code,1,limit+1,f);
    if(ferror(f) || size==0 || size>limit){free(code);fclose(f);return SDL_SetError("光影文件无法读取");}
    fclose(f);code[size]=0;
    SDL_GPUShader *v=shader(code,size,"relayVertex",SDL_GPU_SHADERSTAGE_VERTEX);
    SDL_GPUShader *p=v?shader(code,size,"relayFragment",SDL_GPU_SHADERSTAGE_FRAGMENT):NULL;
    free(code);
    if(!p){if(v)SDL_ReleaseGPUShader(gpu,v);return 0;}
    const SDL_GPUVertexAttribute attrs[]={
        {0,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,offsetof(Vertex,pos)},
        {1,0,SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM,offsetof(Vertex,color)},
        {2,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2,offsetof(Vertex,oct)},
    };
    const SDL_GPUVertexBufferDescription binding={0,sizeof(Vertex),SDL_GPU_VERTEXINPUTRATE_VERTEX,0};
    const SDL_GPUColorTargetDescription target={
        .format=SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
        .blend_state={
            .src_color_blendfactor=SDL_GPU_BLENDFACTOR_SRC_ALPHA,
            .dst_color_blendfactor=SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
            .color_blend_op=SDL_GPU_BLENDOP_ADD,.src_alpha_blendfactor=SDL_GPU_BLENDFACTOR_ONE,
            .dst_alpha_blendfactor=SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
            .alpha_blend_op=SDL_GPU_BLENDOP_ADD,.enable_blend=true
        }
    };
    const SDL_GPUGraphicsPipelineCreateInfo info={
        .vertex_shader=v,.fragment_shader=p,.primitive_type=SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
        .vertex_input_state={&binding,1,attrs,3},
        .rasterizer_state={.enable_depth_clip=true},
        .depth_stencil_state={.compare_op=SDL_GPU_COMPAREOP_LESS,.enable_depth_test=true,.enable_depth_write=true},
        .target_info={.color_target_descriptions=&target,.num_color_targets=1,
            .depth_stencil_format=SDL_GPU_TEXTUREFORMAT_D32_FLOAT,.has_depth_stencil_target=true}
    };
    pipeline=SDL_CreateGPUGraphicsPipeline(gpu,&info);
    SDL_ReleaseGPUShader(gpu,p);SDL_ReleaseGPUShader(gpu,v);
    return pipeline!=NULL;
}
static int upload(const Valley *world) {
    Mesh mesh={0};Uint64 start=SDL_GetTicksNS();
    if(!mesh_build(&mesh,world)){mesh_free(&mesh);return SDL_SetError("龙王河谷几何超过预算");}
    sky=mesh.sky;far=mesh.far;water=mesh.water;
    near_count=mesh.near_count;row_size=(world->near.w-1)/TRAIL_TILE;
    // Per-draw wire copies include one 32-bit index per submitted vertex.
    const unsigned max_span=(8u*1024u*1024u-32u)/(sizeof(Vertex)+4u);
    if(!row_size || !near_count || near_count%row_size || far.count>max_span || water.count>max_span) {
        mesh_free(&mesh);return SDL_SetError("地形批次超出宿主预算");
    }
    for(unsigned i=0;i<near_count;i+=row_size) {
        const Span a=mesh.near[i],b=mesh.near[i+row_size-1];
        if(b.first+b.count-a.first<=max_span)continue;
        mesh_free(&mesh);return SDL_SetError("近景批次超出宿主预算");
    }
    memcpy(near,mesh.near,near_count*sizeof(*near));
    unsigned bytes=mesh.used*sizeof(Vertex);asset_size=mesh.used;
    const SDL_GPUBufferCreateInfo info={SDL_GPU_BUFFERUSAGE_VERTEX,bytes,0};
    const SDL_GPUTransferBufferCreateInfo transfer_info={SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,bytes,0};
    buffer=SDL_CreateGPUBuffer(gpu,&info);
    SDL_GPUTransferBuffer *staging=buffer?SDL_CreateGPUTransferBuffer(gpu,&transfer_info):NULL;
    void *dst=staging?SDL_MapGPUTransferBuffer(gpu,staging,false):NULL;
    if(!dst){if(staging)SDL_ReleaseGPUTransferBuffer(gpu,staging);mesh_free(&mesh);return 0;}
    memcpy(dst,mesh.vertices,bytes);mesh_free(&mesh);
    SDL_UnmapGPUTransferBuffer(gpu,staging);
    SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(gpu);
    SDL_GPUCopyPass *pass=cmd?SDL_BeginGPUCopyPass(cmd):NULL;
    if(pass) {
        const SDL_GPUTransferBufferLocation from={staging,0};
        const SDL_GPUBufferRegion to={buffer,0,bytes};
        SDL_UploadToGPUBuffer(pass,&from,&to,false);
        SDL_EndGPUCopyPass(pass);
    } else if(cmd)SDL_CancelGPUCommandBuffer(cmd);
    int ok=pass && SDL_SubmitGPUCommandBuffer(cmd);
    SDL_ReleaseGPUTransferBuffer(gpu,staging);
    if(ok) {
        printf("LONGWANG geometry vertices=%u tiles=%u vertex-buffer=%.2fMiB build-upload=%.1fms\n",
            asset_size,near_count,(double)bytes/1048576.,(double)(SDL_GetTicksNS()-start)/1000000.);
        fflush(stdout);
    }
    return ok;
}
int video_open(int width,int height,const Valley *world) {
    if(window)return 1;
    const char *stage="SDL3";
    if(!SDL_Init(SDL_INIT_VIDEO))goto error;
    initialized=1;
    stage="CCDUI 宿主";if(!ccd_sdl_use_ccdui())goto error;
    stage="Metal 设备";
    if(!(gpu=SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL,false,NULL)))goto error;
    stage="SDL 窗口";
    window=SDL_CreateWindow("龙王河谷",width,height,SDL_WINDOW_RESIZABLE);
    if(!window || !SDL_ClaimWindowForGPUDevice(gpu,window))goto error;
    stage="Metal 光影";if(!setup())goto error;
    stage="地形上传";if(!upload(world))goto error;
    surface_w=width;surface_h=height;
    return 1;
error:
    snprintf(diagnostic,sizeof diagnostic,"%s：%s",stage,SDL_GetError());
    video_close();return 0;
}
void video_close(void) {
    if(depth)SDL_ReleaseGPUTexture(gpu,depth);
    if(buffer)SDL_ReleaseGPUBuffer(gpu,buffer);
    if(pipeline)SDL_ReleaseGPUGraphicsPipeline(gpu,pipeline);
    if(window){
        if(gpu)SDL_ReleaseWindowFromGPUDevice(gpu,window);
        SDL_DestroyWindow(window);
    }
    if(gpu)SDL_DestroyGPUDevice(gpu);
    if(initialized)SDL_QuitSubSystem(SDL_INIT_VIDEO);
    depth=NULL;buffer=NULL;pipeline=NULL;window=NULL;gpu=NULL;initialized=primed=0;depth_w=depth_h=0;
    surface_w=surface_h=0;
}
const char *video_error(void) { return diagnostic; }
unsigned video_width(void) { return depth_w; }
unsigned video_height(void) { return depth_h; }
int video_resize(int width,int height) {
    if(!window)return -1;
    if(width==surface_w && height==surface_h)return 1;
    SDL_Window *old=window;
    SDL_Window *replacement=SDL_CreateWindow("龙王河谷",width,height,SDL_WINDOW_RESIZABLE);
    // Keep all pipelines and guest geometry; only swap the hosted surface.
    // If the host rejects a second surface, reopen after releasing the first.
    SDL_ReleaseWindowFromGPUDevice(gpu,old);
    if(!replacement) {
        SDL_DestroyWindow(old);old=NULL;
        replacement=SDL_CreateWindow("龙王河谷",width,height,SDL_WINDOW_RESIZABLE);
    }
    if(replacement && SDL_ClaimWindowForGPUDevice(gpu,replacement)) {
        if(old)SDL_DestroyWindow(old);
        window=replacement;surface_w=width;surface_h=height;primed=0;return 1;
    }
    if(replacement)SDL_DestroyWindow(replacement);
    if(!old)old=SDL_CreateWindow("龙王河谷",surface_w,surface_h,SDL_WINDOW_RESIZABLE);
    if(old && SDL_ClaimWindowForGPUDevice(gpu,old)) {
        window=old;primed=0;return 0;
    }
    if(old)SDL_DestroyWindow(old);
    window=NULL;return -1;
}
static int build_depth(unsigned w,unsigned h) {
    if(depth && w==depth_w && h==depth_h)return 1;
    const SDL_GPUTextureCreateInfo info={
        .type=SDL_GPU_TEXTURETYPE_2D,.format=SDL_GPU_TEXTUREFORMAT_D32_FLOAT,
        .usage=SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET,.width=w,.height=h,.layer_count_or_depth=1,
        .num_levels=1,.sample_count=SDL_GPU_SAMPLECOUNT_1
    };
    SDL_GPUTexture *created=SDL_CreateGPUTexture(gpu,&info);
    if(!created)return 0;
    if(depth)SDL_ReleaseGPUTexture(gpu,depth);
    depth=created;depth_w=w;depth_h=h;
    printf("LONGWANG drawable=%ux%u\n",w,h);fflush(stdout);
    return 1;
}
static void write4(float out[4],Vec v,float w) {out[0]=v.x;out[1]=v.y;out[2]=v.z;out[3]=w;}
static Camera camera(const Walker *p,float aspect,float time) {
    Vec eye=plus(p->foot,vec(0,1,0),1.68f+sinf(p->step_phase)*clampf(p->pace*.009f,0,.032f));
    const float yaw=p->yaw,pitch=p->pitch;
    Vec f=vec(sinf(yaw)*cosf(pitch),sinf(pitch),-cosf(yaw)*cosf(pitch));
    Vec r=vec(cosf(yaw),0,sinf(yaw)),u=cross(r,f);
    const float view[16]={r.x,u.x,-f.x,0,r.y,u.y,-f.y,0,r.z,u.z,-f.z,0,-dot(r,eye),-dot(u,eye),dot(f,eye),1};
    const float close=.065f,far_clip=3800.f;
    const float zy=fminf(1.48f,aspect*1.45f),zx=zy/aspect;
    const float proj[16]={zx,0,0,0,0,zy,0,0,0,0,far_clip/(close-far_clip),-1,0,0,close*far_clip/(close-far_clip),0};
    Camera c={0};
    for(int i=0;i<4;i++)for(int j=0;j<4;j++)for(int k=0;k<4;k++)
        c.matrix[i*4+j]+=proj[k*4+j]*view[i*4+k];
    write4(c.eye,eye,time);write4(c.right,r,1.f/zx);write4(c.up,u,1.f/zy);write4(c.forward,f,0);
    return c;
}
static void draw(SDL_GPURenderPass *pass,Span s) {
    if(s.count)SDL_DrawGPUPrimitives(pass,s.count,1,s.first,0);
}
int video_draw(const Walker *w,float clock) {
    if(!window)return -1;
    SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(gpu);
    if(!cmd)return -1;
    Uint32 x=0,y=0;SDL_GPUTexture *target=NULL;
    if(!SDL_AcquireGPUSwapchainTexture(cmd,window,&target,&x,&y)) { SDL_CancelGPUCommandBuffer(cmd);return -1; }
    if(!target || !x || !y)return SDL_SubmitGPUCommandBuffer(cmd)?0:-1;
    if(!build_depth(x,y)){SDL_CancelGPUCommandBuffer(cmd);return -1;}
    Camera c=camera(w,(float)x/(float)y,clock);
    const SDL_GPUColorTargetInfo color={.texture=target,.clear_color={.38f,.52f,.65f,1},
        .load_op=SDL_GPU_LOADOP_CLEAR,.store_op=SDL_GPU_STOREOP_STORE};
    const SDL_GPUDepthStencilTargetInfo z={.texture=depth,.clear_depth=1,.load_op=SDL_GPU_LOADOP_CLEAR,
        .store_op=SDL_GPU_STOREOP_DONT_CARE,.stencil_load_op=SDL_GPU_LOADOP_DONT_CARE};
    SDL_GPURenderPass *pass=SDL_BeginGPURenderPass(cmd,&color,1,&z);
    if(!pass){SDL_CancelGPUCommandBuffer(cmd);return -1;}
    SDL_BindGPUGraphicsPipeline(pass,pipeline);
    SDL_PushGPUVertexUniformData(cmd,0,&c,sizeof c);
    SDL_PushGPUFragmentUniformData(cmd,0,&c,sizeof c);
    const SDL_GPUBufferBinding vb={buffer,0};
    SDL_BindGPUVertexBuffers(pass,0,&vb,1);
    draw(pass,far);
    float fx=sinf(w->yaw),fz=-cosf(w->yaw);
    for(unsigned i=0;i<near_count;i+=row_size) {
        const Span a=near[i],b=near[i+row_size-1];
        float dx=(a.x+b.x)*.5f-w->foot.x,dz=a.z-w->foot.z;
        // CCD caches uploads by exact draw range and enforces its mesh wire
        // byte limit. Always draw fixed batches; prewarm all of them before
        // the very first frame so no movement requires a fresh mesh.
        if(primed && dx*fx+dz*fz < -(a.radius+(b.x-a.x)*.5f))continue;
        draw(pass,(Span){.first=a.first,.count=b.first+b.count-a.first});
    }
    const Span last=near[near_count-1];
    draw(pass,(Span){.first=last.first+last.count,.count=water.first-last.first-last.count});
    draw(pass,water);
    // Depth rejects the full-screen sky wherever opaque geometry was drawn.
    draw(pass,sky);
    SDL_EndGPURenderPass(pass);
    if(!SDL_SubmitGPUCommandBuffer(cmd))return -1;
    primed=1;return 1;
}

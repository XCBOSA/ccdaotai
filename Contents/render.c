#include "valley.h"
#include <SDL3/SDL.h>
#include <ccd_sdl.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {float matrix[16],eye[4],right[4],up[4],forward[4];} Camera;
typedef struct {float matrix[16],texel[4];} Shadows;
enum { MATERIAL_SIDE=1024 };
static SDL_Window *window;
static SDL_GPUDevice *gpu;
static SDL_GPUGraphicsPipeline *pipeline,*water_pipeline;
static SDL_GPUBuffer *buffer,*index_buffer;
static SDL_GPUTexture *depth,*materials,*sun_map;
static SDL_GPUSampler *material_sampler,*shadow_sampler;
static Shadows light_data;
static Span sky,far,props,water,near[TILE_LIMIT];
static unsigned near_count,depth_w,depth_h;
static int initialized,surface_w,surface_h;
static char diagnostic[360];

static SDL_GPUShader *shader(const char *code,size_t n,const char *entry,SDL_GPUShaderStage stage) {
    const SDL_GPUShaderCreateInfo info={
        .code=(const Uint8 *)code,.code_size=n,.entrypoint=entry,.format=SDL_GPU_SHADERFORMAT_MSL,
        .stage=stage,.num_uniform_buffers=stage==SDL_GPU_SHADERSTAGE_FRAGMENT?2u:1u,
        .num_samplers=stage==SDL_GPU_SHADERSTAGE_FRAGMENT?2u:0u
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
    SDL_GPUColorTargetDescription target={
        .format=SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
        .blend_state={
            .src_color_blendfactor=SDL_GPU_BLENDFACTOR_SRC_ALPHA,
            .dst_color_blendfactor=SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
            .color_blend_op=SDL_GPU_BLENDOP_ADD,.src_alpha_blendfactor=SDL_GPU_BLENDFACTOR_ONE,
            .dst_alpha_blendfactor=SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
            .alpha_blend_op=SDL_GPU_BLENDOP_ADD,.enable_blend=false
        }
    };
    SDL_GPUGraphicsPipelineCreateInfo info={
        .vertex_shader=v,.fragment_shader=p,.primitive_type=SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
        .vertex_input_state={&binding,1,attrs,3},
        .rasterizer_state={.enable_depth_clip=true},
        .depth_stencil_state={.compare_op=SDL_GPU_COMPAREOP_LESS,.enable_depth_test=true,.enable_depth_write=true},
        .target_info={.color_target_descriptions=&target,.num_color_targets=1,
            .depth_stencil_format=SDL_GPU_TEXTUREFORMAT_D32_FLOAT,.has_depth_stencil_target=true}
    };
    pipeline=SDL_CreateGPUGraphicsPipeline(gpu,&info);
    if(pipeline) {
        target.blend_state.enable_blend=true;
        info.depth_stencil_state.enable_depth_write=false;
        water_pipeline=SDL_CreateGPUGraphicsPipeline(gpu,&info);
    }
    SDL_ReleaseGPUShader(gpu,p);SDL_ReleaseGPUShader(gpu,v);
    return pipeline!=NULL && water_pipeline!=NULL;
}
static int art_texture(SDL_GPUTexture **texture,unsigned width,unsigned height,const char *path) {
    const unsigned bytes=width*height*4u;
    const SDL_GPUTextureCreateInfo target={.type=SDL_GPU_TEXTURETYPE_2D,.format=SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
        .usage=SDL_GPU_TEXTUREUSAGE_SAMPLER,.width=width,.height=height,
        .layer_count_or_depth=1,.num_levels=1,.sample_count=SDL_GPU_SAMPLECOUNT_1};
    *texture=SDL_CreateGPUTexture(gpu,&target);
    if(!*texture)return 0;
    // CCD's SDL3 bridge accepts only a complete mip for textures. The
    // row-batching used by vertex/index buffers cannot be used here.
    const SDL_GPUTransferBufferCreateInfo info={SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,bytes,0};
    SDL_GPUTransferBuffer *staging=SDL_CreateGPUTransferBuffer(gpu,&info);
    if(!staging)return 0;
    FILE *f=fopen(path,"rb");
    void *dst=f?SDL_MapGPUTransferBuffer(gpu,staging,false):NULL;
    int ok=dst && fread(dst,1,bytes,f)==bytes && fgetc(f)==EOF && !ferror(f);
    if(!ok && (!f || dst))SDL_SetError("无法加载山林图集 %s (%u bytes)",path,bytes);
    if(dst)SDL_UnmapGPUTransferBuffer(gpu,staging);
    if(f)fclose(f);
    if(ok) {
        SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(gpu);
        SDL_GPUCopyPass *pass=cmd?SDL_BeginGPUCopyPass(cmd):NULL;
        if(pass) {
            const SDL_GPUTextureTransferInfo from={.transfer_buffer=staging,.pixels_per_row=width,.rows_per_layer=height};
            const SDL_GPUTextureRegion to={.texture=*texture,.w=width,.h=height,.d=1};
            SDL_UploadToGPUTexture(pass,&from,&to,false);
            SDL_EndGPUCopyPass(pass);ok=SDL_SubmitGPUCommandBuffer(cmd);
        } else { if(cmd)SDL_CancelGPUCommandBuffer(cmd);ok=0; }
    }
    SDL_ReleaseGPUTransferBuffer(gpu,staging);
    return ok;
}
static int art_textures(const Valley *world) {
    if(!art_texture(&materials,MATERIAL_SIDE,MATERIAL_SIDE,"Assets/woods-materials.rgba") ||
       !art_texture(&sun_map,SUN_MAP_W,SUN_MAP_H,"Assets/woods-sun.rgba"))return 0;
    SDL_GPUSamplerCreateInfo sampler={.min_filter=SDL_GPU_FILTER_LINEAR,.mag_filter=SDL_GPU_FILTER_LINEAR,
        .address_mode_u=SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,.address_mode_v=SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE};
    material_sampler=SDL_CreateGPUSampler(gpu,&sampler);
    sampler.min_filter=sampler.mag_filter=SDL_GPU_FILTER_NEAREST;
    shadow_sampler=SDL_CreateGPUSampler(gpu,&sampler);
    valley_sun_map(world,light_data.matrix);
    light_data.texel[0]=1.f/SUN_MAP_W;light_data.texel[1]=1.f/SUN_MAP_H;
    return material_sampler && shadow_sampler;
}
static int wire_fits(const Mesh *mesh,Span span) {
    if(!span.count || span.first>=mesh->index_count || span.count>mesh->index_count-span.first)return 0;
    uint32_t lo=UINT32_MAX,hi=0;
    for(unsigned i=span.first;i<span.first+span.count;i++) {
        const uint32_t n=mesh->indices[i];
        if(n>=mesh->used)return 0;
        if(n<lo)lo=n;
        if(n>hi)hi=n;
    }
    const size_t bytes=(size_t)(hi-lo+1)*sizeof(Vertex)+(size_t)span.count*4+32;
    return bytes<8u*1024u*1024u;
}
static int upload_data(SDL_GPUBuffer **out,SDL_GPUBufferUsageFlags usage,const void *data,unsigned bytes) {
    const unsigned chunk=bytes<4194304u?bytes:4194304u;
    const SDL_GPUBufferCreateInfo info={usage,bytes,0};
    const SDL_GPUTransferBufferCreateInfo transfer_info={SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,chunk,0};
    *out=SDL_CreateGPUBuffer(gpu,&info);
    SDL_GPUTransferBuffer *staging=*out?SDL_CreateGPUTransferBuffer(gpu,&transfer_info):NULL;
    if(!staging)return 0;
    // CCD snapshots each queued copy. Bound staging and copy snapshots
    // without changing the tree mesh or its final, immutable draw ranges.
    int ok=1;
    for(unsigned at=0;ok && at<bytes;) {
        const unsigned size=bytes-at<chunk?bytes-at:chunk;
        void *dst=SDL_MapGPUTransferBuffer(gpu,staging,false);
        if(!dst){ok=0;break;}
        memcpy(dst,(const uint8_t *)data+at,size);
        SDL_UnmapGPUTransferBuffer(gpu,staging);
        SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(gpu);
        SDL_GPUCopyPass *pass=cmd?SDL_BeginGPUCopyPass(cmd):NULL;
        if(!pass){if(cmd)SDL_CancelGPUCommandBuffer(cmd);ok=0;break;}
        const SDL_GPUTransferBufferLocation from={staging,0};
        const SDL_GPUBufferRegion to={*out,at,size};
        SDL_UploadToGPUBuffer(pass,&from,&to,false);
        SDL_EndGPUCopyPass(pass);
        ok=SDL_SubmitGPUCommandBuffer(cmd);
        at+=size;
    }
    SDL_ReleaseGPUTransferBuffer(gpu,staging);
    return ok;
}
static int upload(const Valley *world) {
    Mesh mesh={0};Uint64 start=SDL_GetTicksNS();
    if(!mesh_build(&mesh,world)){mesh_free(&mesh);return SDL_SetError("龙王河谷几何超过预算");}
    sky=mesh.sky;far=mesh.far;props=mesh.props;water=mesh.water;
    near_count=mesh.near_count;
    int fits=near_count && wire_fits(&mesh,sky) && wire_fits(&mesh,far)
        && wire_fits(&mesh,props) && wire_fits(&mesh,water);
    for(unsigned i=0;fits && i<near_count;i++)fits=wire_fits(&mesh,mesh.near[i]);
    if(!fits){mesh_free(&mesh);return SDL_SetError("地形批次超出宿主预算");}
    memcpy(near,mesh.near,near_count*sizeof(*near));
    const unsigned vertex_bytes=mesh.used*sizeof(Vertex),index_bytes=mesh.index_count*sizeof(uint32_t);
    const unsigned vertices=mesh.used,indices=mesh.index_count;
    int ok=upload_data(&buffer,SDL_GPU_BUFFERUSAGE_VERTEX,mesh.vertices,vertex_bytes);
    free(mesh.vertices);mesh.vertices=NULL;
    if(ok)ok=upload_data(&index_buffer,SDL_GPU_BUFFERUSAGE_INDEX,mesh.indices,index_bytes);
    mesh_free(&mesh);
    if(ok) {
        printf("LONGWANG geometry vertices=%u triangles=%u tiles=%u mesh-buffers=%.2fMiB build-upload=%.1fms\n",
            vertices,indices/3,near_count,(double)(vertex_bytes+index_bytes)/1048576.,(double)(SDL_GetTicksNS()-start)/1000000.);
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
    stage="山林材质";if(!art_textures(world))goto error;
    stage="地形上传";if(!upload(world))goto error;
    surface_w=width;surface_h=height;
    return 1;
error:
    snprintf(diagnostic,sizeof diagnostic,"%s：%s",stage,SDL_GetError());
    video_close();return 0;
}
void video_close(void) {
    if(depth)SDL_ReleaseGPUTexture(gpu,depth);
    if(materials)SDL_ReleaseGPUTexture(gpu,materials);
    if(sun_map)SDL_ReleaseGPUTexture(gpu,sun_map);
    if(material_sampler)SDL_ReleaseGPUSampler(gpu,material_sampler);
    if(shadow_sampler)SDL_ReleaseGPUSampler(gpu,shadow_sampler);
    if(buffer)SDL_ReleaseGPUBuffer(gpu,buffer);
    if(index_buffer)SDL_ReleaseGPUBuffer(gpu,index_buffer);
    if(pipeline)SDL_ReleaseGPUGraphicsPipeline(gpu,pipeline);
    if(water_pipeline)SDL_ReleaseGPUGraphicsPipeline(gpu,water_pipeline);
    if(window){
        if(gpu)SDL_ReleaseWindowFromGPUDevice(gpu,window);
        SDL_DestroyWindow(window);
    }
    if(gpu)SDL_DestroyGPUDevice(gpu);
    if(initialized)SDL_QuitSubSystem(SDL_INIT_VIDEO);
    depth=NULL;buffer=index_buffer=NULL;pipeline=water_pipeline=NULL;window=NULL;gpu=NULL;initialized=0;depth_w=depth_h=0;
    materials=sun_map=NULL;material_sampler=shadow_sampler=NULL;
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
        window=replacement;surface_w=width;surface_h=height;return 1;
    }
    if(replacement)SDL_DestroyWindow(replacement);
    if(!old)old=SDL_CreateWindow("龙王河谷",surface_w,surface_h,SDL_WINDOW_RESIZABLE);
    if(old && SDL_ClaimWindowForGPUDevice(gpu,old)) {
        window=old;return 0;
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
    if(s.count)SDL_DrawGPUIndexedPrimitives(pass,s.count,1,s.first,0,0);
}
static Vec xyz(const float v[4]) {return vec(v[0],v[1],v[2]);}
static int outside(Vec normal, Vec center, Vec extent) {
    const float radius=fabsf(normal.x)*extent.x+fabsf(normal.y)*extent.y+fabsf(normal.z)*extent.z;
    return dot(normal,center)>radius+3.f;
}
static int sees_tile(const Camera *camera,Span s) {
    const Vec center=plus(s.center,xyz(camera->eye),-1);
    const Vec r=xyz(camera->right),u=xyz(camera->up),f=xyz(camera->forward);
    const float x=camera->right[3],y=camera->up[3];
    return !outside(plus(r,f,-x),center,s.half) && !outside(plus(vec(-r.x,-r.y,-r.z),f,-x),center,s.half)
        && !outside(plus(u,f,-y),center,s.half) && !outside(plus(vec(-u.x,-u.y,-u.z),f,-y),center,s.half)
        && !outside(vec(-f.x,-f.y,-f.z),center,s.half);
}
static void bind_mesh(SDL_GPURenderPass *pass) {
    const SDL_GPUBufferBinding vb={buffer,0},ib={index_buffer,0};
    SDL_BindGPUVertexBuffers(pass,0,&vb,1);
    SDL_BindGPUIndexBuffer(pass,&ib,SDL_GPU_INDEXELEMENTSIZE_32BIT);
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
    SDL_PushGPUFragmentUniformData(cmd,1,&light_data,sizeof light_data);
    const SDL_GPUTextureSamplerBinding textures[]={{materials,material_sampler},{sun_map,shadow_sampler}};
    SDL_BindGPUFragmentSamplers(pass,0,textures,2);
    bind_mesh(pass);
    draw(pass,far);
    for(unsigned i=0;i<near_count;i++) {
        const Span a=near[i];
        // Keep resident ranges stable near the camera, but never upload the
        // forest behind the walker just to compute a static shadow.
        if(!sees_tile(&c,a))continue;
        draw(pass,a);
    }
    draw(pass,props);
    // Depth rejects the full-screen sky wherever opaque geometry was drawn.
    draw(pass,sky);
    SDL_BindGPUGraphicsPipeline(pass,water_pipeline);
    draw(pass,water);
    SDL_EndGPURenderPass(pass);
    return SDL_SubmitGPUCommandBuffer(cmd)?1:-1;
}

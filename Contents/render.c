#include "valley.h"
#include <SDL3/SDL.h>
#include <ccd_sdl.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {float matrix[16],eye[4],right[4],up[4],forward[4],actor[4],pose[4];} Camera;
typedef struct {float matrix[16],texel[4];} Shadows;
typedef struct {Vec pos;uint8_t unused[4];float uv[2];} HikerVertex;
enum { MATERIAL_SIDE=1024, HIKER_POSE_WIDTH=1024, HIKER_POSE_HEIGHT=2048,
       PLANT_POOL=140, PLANT_DRAW_CHUNK=72000, BASE_REGIONS=100, DETAIL_REGIONS=9, REGION_STRIPS=8,
       SITE_SLOTS=48 };
typedef struct {SDL_GPUBuffer *vertex,*index;Span shape;int x,z,lod,ready,preview;} RenderTile;
typedef struct {
    SDL_GPUBuffer *vertex,*index;
    Span span[REGION_STRIPS];
    unsigned count;
    int x,z,ready;
} Region;
typedef struct {SDL_GPUBuffer *vertex,*index;Span span;int ready;unsigned part;} SiteGPU;
static SDL_Window *window;
static SDL_GPUDevice *gpu;
static SDL_GPUGraphicsPipeline *pipeline,*water_pipeline,*hiker_pipeline;
static SDL_GPUBuffer *buffer,*index_buffer;
static SDL_GPUBuffer *route_buffer,*route_index,*hiker_buffer,*hiker_indices;
static SDL_GPUTexture *depth,*materials,*sun_map,*hiker_albedo,*hiker_poses,*granite;
static SDL_GPUTexture *reflection_atlas;
static SDL_GPUSampler *material_sampler,*shadow_sampler;
static Shadows light_data;
static Span sky,props,water,near[TILE_LIMIT];
static Span route_groups[TILE_LIMIT],camp_props[2];
static RenderTile plants[PLANT_POOL];
static Mesh vegetation_staging;
static Region base_regions[BASE_REGIONS],detail_regions[DETAIL_REGIONS];
static Mesh base_staging,detail_staging;
static SiteGPU sites[SITE_SLOTS];
static Mesh site_staging;
static uint8_t unusable_site[SITE_PART_LIMIT];
static float site_wait_x=INFINITY,site_wait_z=INFINITY;
static int pending_x,pending_z,pending_strip;
static float region_wait_x=INFINITY,region_wait_z=INFINITY;
static unsigned planted_lods;
static float plant_wait_x=INFINITY,plant_wait_z=INFINITY,plant_wait_yaw;
static Uint64 next_plant_work;
static const Valley *live_world;
static unsigned near_count,route_count,hiker_count,hiker_vertices,hiker_frames,depth_w,depth_h,stream_failures;
static int initialized,surface_w,surface_h;
static char diagnostic[360];

static SDL_GPUShader *shader(const char *code,size_t n,const char *entry,SDL_GPUShaderStage stage,unsigned uniforms,unsigned samplers) {
    SDL_GPUShaderCreateInfo info={0};
    info.code=(const Uint8 *)code;info.code_size=n;info.entrypoint=entry;
    info.format=SDL_GPU_SHADERFORMAT_MSL;info.stage=stage;
    info.num_uniform_buffers=uniforms;info.num_samplers=samplers;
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
    SDL_GPUShader *v=shader(code,size,"relayVertex",SDL_GPU_SHADERSTAGE_VERTEX,1,0);
    SDL_GPUShader *p=v?shader(code,size,"relayFragment",SDL_GPU_SHADERSTAGE_FRAGMENT,2,4):NULL;
    if(!p){if(v)SDL_ReleaseGPUShader(gpu,v);free(code);return 0;}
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
        .vertex_shader=v,.fragment_shader=p,
        .vertex_input_state={&binding,1,attrs,3},
        .primitive_type=SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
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
    v=pipeline&&water_pipeline?shader(code,size,"hikerVertex",SDL_GPU_SHADERSTAGE_VERTEX,1,1):NULL;
    p=v?shader(code,size,"hikerFragment",SDL_GPU_SHADERSTAGE_FRAGMENT,0,1):NULL;
    free(code);
    if(p) {
        const SDL_GPUVertexAttribute actor_attrs[]={
            {0,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,offsetof(HikerVertex,pos)},
            {1,0,SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM,offsetof(HikerVertex,unused)},
            {2,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2,offsetof(HikerVertex,uv)},
        };
        const SDL_GPUVertexBufferDescription actor_binding={0,sizeof(HikerVertex),SDL_GPU_VERTEXINPUTRATE_VERTEX,0};
        target.blend_state.enable_blend=false;
        info.vertex_shader=v;info.fragment_shader=p;
        info.vertex_input_state=(SDL_GPUVertexInputState){&actor_binding,1,actor_attrs,3};
        info.depth_stencil_state.enable_depth_write=true;
        hiker_pipeline=SDL_CreateGPUGraphicsPipeline(gpu,&info);
        SDL_ReleaseGPUShader(gpu,p);
    }
    if(v)SDL_ReleaseGPUShader(gpu,v);
    return hiker_pipeline!=NULL;
}
static int rgba_texture(SDL_GPUTexture **texture,unsigned width,unsigned height,const char *path,const uint8_t *memory) {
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
    FILE *f=path?fopen(path,"rb"):NULL;
    void *dst=(memory||f)?SDL_MapGPUTransferBuffer(gpu,staging,false):NULL;
    int ok=dst && (memory || (fread(dst,1,bytes,f)==bytes && fgetc(f)==EOF && !ferror(f)));
    if(dst && memory)memcpy(dst,memory,bytes);
    if(!ok && (!f || dst))SDL_SetError("无法加载 RGBA 图集 %s (%u bytes)",path?path:"pose",bytes);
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
    if(!rgba_texture(&materials,MATERIAL_SIDE,MATERIAL_SIDE,"Assets/woods-materials.rgba",NULL) ||
       !rgba_texture(&sun_map,SUN_MAP_W,SUN_MAP_H,"Assets/woods-sun.rgba",NULL) ||
       !rgba_texture(&granite,1024,512,"Assets/aotai-rock.rgba",NULL) ||
       !rgba_texture(&reflection_atlas,1024,384,"Assets/aotai-lake-reflections.rgba",NULL) ||
       !rgba_texture(&hiker_albedo,1024,1024,"Assets/hiker-albedo.rgba",NULL))return 0;
    SDL_GPUSamplerCreateInfo sampler={.min_filter=SDL_GPU_FILTER_LINEAR,.mag_filter=SDL_GPU_FILTER_LINEAR,
        .address_mode_u=SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,.address_mode_v=SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE};
    material_sampler=SDL_CreateGPUSampler(gpu,&sampler);
    sampler.min_filter=sampler.mag_filter=SDL_GPU_FILTER_NEAREST;
    shadow_sampler=SDL_CreateGPUSampler(gpu,&sampler);
    valley_sun_map(world,light_data.matrix);
    light_data.texel[0]=1.f/SUN_MAP_W;light_data.texel[1]=1.f/SUN_MAP_H;
    if(material_sampler&&shadow_sampler){puts("AOTAI terrain reflection atlas loaded");fflush(stdout);}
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
    sky=mesh.sky;props=mesh.props;water=mesh.water;
    near_count=mesh.near_count;
    int fits=near_count && wire_fits(&mesh,sky)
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
static int upload_extension(const Valley *world) {
    Mesh m={0};int ok=mesh_extension_ground(&m,world)&&wire_fits(&m,m.camps[0])&&wire_fits(&m,m.camps[1]);
    for(unsigned i=0;ok&&i<m.near_count;i++)ok=wire_fits(&m,m.near[i]);
    if(ok) {
        route_count=m.near_count;memcpy(camp_props,m.camps,sizeof camp_props);
        memcpy(route_groups,m.near,route_count*sizeof(*route_groups));
        ok=upload_data(&route_buffer,SDL_GPU_BUFFERUSAGE_VERTEX,m.vertices,m.used*sizeof(Vertex))&&
            upload_data(&route_index,SDL_GPU_BUFFERUSAGE_INDEX,m.indices,m.index_count*sizeof(uint32_t));
    }
    mesh_free(&m);return ok;
}
static unsigned read_u16(const unsigned char *p){return p[0]|(unsigned)p[1]<<8;}
static unsigned read_u32(const unsigned char *p){return read_u16(p)|(uint32_t)read_u16(p+2)<<16;}
static int upload_hiker(void) {
    FILE *f=fopen("Assets/hiker.lwh","rb");
    unsigned char header[16],row[10];
    unsigned n=0,count=0,frames=0;
    HikerVertex *vertices=NULL;uint8_t *pixels=NULL;uint32_t *indices=NULL;int ok=0;
    if(!f)return SDL_SetError("找不到徒步者模型");
    if(fread(header,1,sizeof header,f)!=sizeof header||memcmp(header,"LWH2",4))goto finish;
    n=read_u32(header+4);count=read_u32(header+8);frames=read_u32(header+12);
    if(n<4000||n>40000||count>180000||count<6000||count%3||frames<8||frames>24||
       (size_t)n*(frames+1)*2>HIKER_POSE_WIDTH*HIKER_POSE_HEIGHT)goto finish;
    vertices=(HikerVertex *)calloc(n,sizeof *vertices);
    pixels=(uint8_t *)calloc(HIKER_POSE_WIDTH*HIKER_POSE_HEIGHT,4);
    indices=(uint32_t *)malloc((size_t)count*sizeof *indices);
    if(!vertices||!pixels||!indices)goto finish;
    for(unsigned i=0;i<n;i++) {
        if(fread(row,1,4,f)!=4)goto finish;
        vertices[i].pos.x=(float)i;
        vertices[i].uv[0]=read_u16(row)*(1.f/65536.f);
        vertices[i].uv[1]=read_u16(row+2)*(1.f/65536.f);
    }
    for(unsigned i=0;i<count;i++) {
        if(fread(row,1,4,f)!=4||(indices[i]=read_u32(row))>=n)goto finish;
    }
    for(unsigned j=0;j<=frames;j++)for(unsigned i=0;i<n;i++) {
        if(fread(row,1,sizeof row,f)!=sizeof row)goto finish;
        // Two texels per vertex pose: three signed 16-bit positions and a
        // signed oct normal in two 8-bit channels. Mesh remains GPU-resident.
        uint8_t *dst=pixels+8*((size_t)j*n+i);
        memcpy(dst,row,6);
        dst[6]=(uint8_t)lroundf(127.5f*(1+clampf((int16_t)read_u16(row+6)/32767.f,-1,1)));
        dst[7]=(uint8_t)lroundf(127.5f*(1+clampf((int16_t)read_u16(row+8)/32767.f,-1,1)));
    }
    if(fgetc(f)!=EOF||ferror(f))goto finish;
    ok=upload_data(&hiker_buffer,SDL_GPU_BUFFERUSAGE_VERTEX,vertices,n*sizeof *vertices)&&
        upload_data(&hiker_indices,SDL_GPU_BUFFERUSAGE_INDEX,indices,count*sizeof *indices)&&
        rgba_texture(&hiker_poses,HIKER_POSE_WIDTH,HIKER_POSE_HEIGHT,NULL,pixels);
    if(ok){hiker_vertices=n;hiker_frames=frames;hiker_count=count;printf("LONGWANG hiker vertices=%u poses=%u\n",n,frames+1);fflush(stdout);}
finish:
    free(vertices);free(indices);free(pixels);fclose(f);
    return ok?1:SDL_SetError("徒步者模型损坏或上传失败");
}
static void release_tile(RenderTile *tile) {
    if(tile->vertex)SDL_ReleaseGPUBuffer(gpu,tile->vertex);
    if(tile->index)SDL_ReleaseGPUBuffer(gpu,tile->index);
    *tile=(RenderTile){0};
}
static void release_region(Region *region) {
    if(region->vertex)SDL_ReleaseGPUBuffer(gpu,region->vertex);
    if(region->index)SDL_ReleaseGPUBuffer(gpu,region->index);
    *region=(Region){0};
}
static float region_distance(int tx,int tz,float x,float z) {
    const float dx=fmaxf(0,fabsf(tx*1024.f+512-x)-512.f);
    const float dz=fmaxf(0,fabsf(tz*1024.f+512-z)-512.f);
    return dx*dx+dz*dz;
}
static int region_index(const Region *pool,unsigned count,int x,int z) {
    for(unsigned i=0;i<count;i++)if(pool[i].ready&&pool[i].x==x&&pool[i].z==z)return (int)i;
    return -1;
}
static void reset_staging(Mesh *m) {
    m->used=m->index_count=m->far_count=0;m->failed=0;
}
static void publish_region(Region *pool,unsigned capacity,Mesh *m,int x,int z,int detail,const Walker *w) {
    unsigned index=capacity;
    float farthest=-1.f;
    for(unsigned i=0;i<capacity;i++){
        if(!pool[i].ready){index=i;break;}
        const float d=region_distance(pool[i].x,pool[i].z,w->foot.x,w->foot.z);
        if(d>farthest){index=i;farthest=d;}
    }
    if(index==capacity)return;
    Region fresh={.count=detail?m->far_count:1,.x=x,.z=z,.ready=1};
    if(detail)memcpy(fresh.span,m->far_tiles,fresh.count*sizeof *fresh.span);
    else fresh.span[0]=m->far;
    int ok=1;
    for(unsigned i=0;ok&&i<fresh.count;i++)ok=!fresh.span[i].count||wire_fits(m,fresh.span[i]);
    if(ok&&m->index_count)ok=upload_data(&fresh.vertex,SDL_GPU_BUFFERUSAGE_VERTEX,m->vertices,m->used*sizeof(Vertex))&&
        upload_data(&fresh.index,SDL_GPU_BUFFERUSAGE_INDEX,m->indices,m->index_count*sizeof(uint32_t));
    if(!ok){
        release_region(&fresh);
        if(stream_failures++==0)fprintf(stderr,"AOTAI terrain upload failed (%d,%d): %s\n",x,z,SDL_GetError());
        return;
    }
    release_region(&pool[index]);pool[index]=fresh;
}
static int region_wanted(const Walker *w,int detail,int *nextx,int *nextz) {
    const Height *f=&live_world->far;
    const int rx=(int)floorf(w->foot.x/1024.f),rz=(int)floorf(w->foot.z/1024.f);
    const int off=detail?1:5;
    const float radius=detail?340.f:4410.f;
    const float frontx=sinf(w->yaw),frontz=-cosf(w->yaw);
    float best=INFINITY;
    const Region *pool=detail?detail_regions:base_regions;
    const unsigned count=detail?DETAIL_REGIONS:BASE_REGIONS;
    for(int z=rz-off;z<=rz+off;z++)for(int x=rx-off;x<=rx+off;x++){
        if(x<f->x/1024||z<f->z/1024||x>=f->x/1024+(int)(f->w-1)/32||z>=f->z/1024+(int)(f->h-1)/32)
            continue;
        const float d=region_distance(x,z,w->foot.x,w->foot.z);
        if(d>radius*radius||(detail&&!valley_has_upper_region(live_world,x,z)))continue;
        if(region_index(pool,count,x,z)>=0)continue;
        const float px=x*1024.f+512-w->foot.x,pz=z*1024.f+512-w->foot.z;
        const float defer=(px*frontx+pz*frontz)<-360.f?(detail?10000.f:500000.f):0.f;
        const float priority=d+defer+.05f*(px*px+pz*pz);
        if(priority<best){best=priority;*nextx=x;*nextz=z;}
    }
    return isfinite(best);
}
static void stream_regions(const Walker *w) {
    if(hypotf(w->foot.x-region_wait_x,w->foot.z-region_wait_z)<35.f)return;
    int x=0,z=0;
    int remaining=region_wanted(w,0,&x,&z);
    if(remaining){
        reset_staging(&base_staging);
        if(mesh_region(&base_staging,live_world,x,z,0))
            publish_region(base_regions,BASE_REGIONS,&base_staging,x,z,0,w);
    }
    if(pending_strip&&region_distance(pending_x,pending_z,w->foot.x,w->foot.z)>490.f*490.f)
        pending_strip=0;
    if(!pending_strip&&region_wanted(w,1,&x,&z)){
        pending_x=x;pending_z=z;reset_staging(&detail_staging);pending_strip=1;
    }
    if(pending_strip){
        if(!mesh_region_strip(&detail_staging,live_world,pending_x,pending_z,1,pending_strip-1))pending_strip=0;
        else if(++pending_strip>REGION_STRIPS){
            publish_region(detail_regions,DETAIL_REGIONS,&detail_staging,pending_x,pending_z,1,w);
            pending_strip=0;
        }
    }else if(!remaining){
        region_wait_x=w->foot.x;region_wait_z=w->foot.z;
    }
}
static void release_site(SiteGPU *site) {
    if(site->vertex)SDL_ReleaseGPUBuffer(gpu,site->vertex);
    if(site->index)SDL_ReleaseGPUBuffer(gpu,site->index);
    *site=(SiteGPU){0};
}
static float site_distance(const SitePart *p,const Walker *w) {
    return fmaxf(hypotf(p->origin.x-w->foot.x,p->origin.z-w->foot.z)-p->radius,0);
}
static void stream_sites(const Walker *w) {
    if(hypotf(w->foot.x-site_wait_x,w->foot.z-site_wait_z)<28.f)return;
    int nearest=-1;
    unsigned freeSlot=SITE_SLOTS;
    uint8_t live[SITE_PART_LIMIT]={0};
    for(unsigned i=0;i<SITE_SLOTS;i++){
        SiteGPU *s=&sites[i];
        if(s->ready&&site_distance(&live_world->site_parts[s->part],w)>980.f)release_site(s);
        if(s->ready)live[s->part]=1;
        else if(freeSlot==SITE_SLOTS)freeSlot=i;
    }
    float best=720.f;
    for(unsigned i=0;i<live_world->site_count;i++){
        if(live[i]||unusable_site[i])continue;
        const float d=site_distance(&live_world->site_parts[i],w);
        if(d<best){nearest=(int)i;best=d;}
    }
    if(freeSlot==SITE_SLOTS){
        float farthest=best+110;
        for(unsigned i=0;i<SITE_SLOTS;i++){
            const float d=site_distance(&live_world->site_parts[sites[i].part],w);
            if(d>farthest){farthest=d;freeSlot=i;}
        }
    }
    if(nearest<0||freeSlot==SITE_SLOTS){
        site_wait_x=w->foot.x;site_wait_z=w->foot.z;return;
    }
    const unsigned part=(unsigned)nearest;
    Mesh *m=&site_staging;
    SiteGPU fresh={.ready=1,.part=part};
    int ok=mesh_site(m,live_world,part)&&wire_fits(m,m->props);
    if(ok){
        fresh.span=m->props;
        ok=upload_data(&fresh.vertex,SDL_GPU_BUFFERUSAGE_VERTEX,m->vertices,m->used*sizeof(Vertex))&&
            upload_data(&fresh.index,SDL_GPU_BUFFERUSAGE_INDEX,m->indices,m->index_count*sizeof(uint32_t));
    }
    if(ok){release_site(&sites[freeSlot]);sites[freeSlot]=fresh;}
    else {
        release_site(&fresh);unusable_site[part]=1;
        if(stream_failures++<3)fprintf(stderr,"AOTAI site batch %u unavailable: %s\n",part,SDL_GetError());
    }
}
static int start_tile(RenderTile *slot,int x,int z,int lod) {
    Mesh *m=&vegetation_staging;
    m->failed=0;m->used=m->index_count=0;
    int ok=mesh_plants(m,live_world,x,z,lod);
    for(unsigned off=0;ok&&off<m->props.count;off+=PLANT_DRAW_CHUNK){
        Span chunk=m->props;
        chunk.first+=off;chunk.count=m->props.count-off;
        if(chunk.count>PLANT_DRAW_CHUNK)chunk.count=PLANT_DRAW_CHUNK;
        ok=wire_fits(m,chunk);
    }
    if(ok&&m->props.count)ok=
        upload_data(&slot->vertex,SDL_GPU_BUFFERUSAGE_VERTEX,m->vertices,m->used*sizeof(Vertex))&&
        upload_data(&slot->index,SDL_GPU_BUFFERUSAGE_INDEX,m->indices,m->index_count*sizeof(uint32_t));
    if(ok){slot->x=x;slot->z=z;slot->lod=lod;slot->ready=1;slot->shape=m->props;}
    else release_tile(slot);
    return ok;
}
static float tile_distance(int tx,int tz,float x,float z) {
    const float dx=tx*32.f+16-x,dz=tz*32.f+16-z;
    return dx*dx+dz*dz;
}
static int plant_detail(float d2,int current) {
    static const float edge[]={57,103,155};
    if(current<0) {
        current=0;
        while(current<3&&d2>edge[current]*edge[current])current++;
    } else {
        while(current<3&&d2>(edge[current]+10)*(edge[current]+10))current++;
        while(current>0&&d2<(edge[current-1]-8)*(edge[current-1]-8))current--;
    }
    return current;
}
static void stream_plants(const Walker *w) {
    if(!live_world||(hypotf(w->foot.x-plant_wait_x,w->foot.z-plant_wait_z)<3.f&&
       fabsf(remainderf(w->yaw-plant_wait_yaw,6.2831853f))<.17f))return;
    const Uint64 begin=SDL_GetTicksNS();
    if(begin<next_plant_work)return;
    const float front_x=sinf(w->yaw),front_z=-cosf(w->yaw);
    const int at_x=(int)floorf(w->foot.x/32),at_z=(int)floorf(w->foot.z/32);
    int resident[15][15];
    for(unsigned i=0;i<15;i++)for(unsigned j=0;j<15;j++)resident[i][j]=-1;
    for(unsigned i=0;i<PLANT_POOL;i++) {
        RenderTile *t=&plants[i];
        if(!t->ready)continue;
        const int x=t->x-at_x+7,z=t->z-at_z+7;
        if(x<0||x>=15||z<0||z>=15||tile_distance(t->x,t->z,w->foot.x,w->foot.z)>228.f*228.f)
            release_tile(t);
        else resident[z][x]=(int)i;
    }
    unsigned slot=0;while(slot<PLANT_POOL&&plants[slot].ready)slot++;
    float score=1.e20f;int tx=0,tz=0,new_lod=-1,update=-1,preview=0;
    for(int z=0;z<15;z++)for(int x=0;x<15;x++){
        const int a=at_x+x-7,b=at_z+z-7,index=resident[z][x];
        const float dx=a*32.f+16-w->foot.x,dz=b*32.f+16-w->foot.z;
        const float distance=dx*dx+dz*dz,forward=dx*front_x+dz*front_z;
        if(distance>208.f*208.f)continue;
        // Keep close vegetation around the walker; don't build new distant
        // geometry behind the camera when the visible scene is still warming.
        if(distance>68.f*68.f&&forward<-34.f)continue;
        const int want=plant_detail(distance,index<0||plants[index].preview?-1:plants[index].lod);
        if(index>=0&&want==plants[index].lod){plants[index].preview=0;continue;}
        const float s=distance+(forward<0?1600.f:0.f)+(index>=0?1550.f:0.f);
        if(s<score){
            score=s;tx=a;tz=b;update=index;
            preview=index<0&&want<2;new_lod=preview?2:want;
        }
    }
    if(new_lod<0){plant_wait_x=w->foot.x;plant_wait_z=w->foot.z;plant_wait_yaw=w->yaw;return;}
    if(update>=0)slot=(unsigned)update;
    else if(slot==PLANT_POOL) {
        float longest=score+1040.f;
        for(unsigned j=0;j<PLANT_POOL;j++) {
            const RenderTile *t=&plants[j];
            const float d=tile_distance(t->x,t->z,w->foot.x,w->foot.z);
            if(d>longest){longest=d;slot=j;}
        }
    }
    if(slot==PLANT_POOL){plant_wait_x=w->foot.x;plant_wait_z=w->foot.z;plant_wait_yaw=w->yaw;return;}
    RenderTile fresh={0};
    if(start_tile(&fresh,tx,tz,new_lod)) {
        fresh.preview=preview;
        release_tile(&plants[slot]);plants[slot]=fresh;
        if(!(planted_lods&(1u<<new_lod))){
            planted_lods|=1u<<new_lod;
            printf("LONGWANG vegetation LOD%d ready\n",new_lod);fflush(stdout);
        }
    } else if(stream_failures++==0) {
        fprintf(stderr,"LONGWANG vegetation tile unavailable: %s\n",SDL_GetError());fflush(stderr);
    }
    const Uint64 elapsed=SDL_GetTicksNS()-begin;
    // Leave actual render/input ticks between expensive loads rather than
    // making every upcoming CCDUI callback assemble a full-quality tile.
    next_plant_work=SDL_GetTicksNS()+(elapsed>36000000u?38000000u:0u);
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
    window=SDL_CreateWindow("鳌太线",width,height,SDL_WINDOW_RESIZABLE);
    if(!window || !SDL_ClaimWindowForGPUDevice(gpu,window))goto error;
    stage="Metal 光影";if(!setup())goto error;
    stage="山林材质";if(!art_textures(world))goto error;
    stage="地形上传";if(!upload(world))goto error;
    stage="延伸地形";if(!upload_extension(world))goto error;
    stage="徒步者";if(!upload_hiker())goto error;
    stage="植被图集";
    if(!mesh_load_plant_library("Assets/plants.lwp")){SDL_SetError("植被模型无法读取");goto error;}
    live_world=world;
    surface_w=width;surface_h=height;
    return 1;
error:
    snprintf(diagnostic,sizeof diagnostic,"%s：%s",stage,SDL_GetError());
    video_close();return 0;
}
void video_close(void) {
    for(unsigned i=0;i<PLANT_POOL;i++)release_tile(&plants[i]);
    for(unsigned i=0;i<BASE_REGIONS;i++)release_region(&base_regions[i]);
    for(unsigned i=0;i<DETAIL_REGIONS;i++)release_region(&detail_regions[i]);
    for(unsigned i=0;i<SITE_SLOTS;i++)release_site(&sites[i]);
    mesh_free(&base_staging);mesh_free(&detail_staging);mesh_free(&site_staging);
    mesh_free(&vegetation_staging);
    mesh_free_plant_library();
    if(route_buffer)SDL_ReleaseGPUBuffer(gpu,route_buffer);
    if(route_index)SDL_ReleaseGPUBuffer(gpu,route_index);
    if(hiker_buffer)SDL_ReleaseGPUBuffer(gpu,hiker_buffer);
    if(hiker_indices)SDL_ReleaseGPUBuffer(gpu,hiker_indices);
    if(depth)SDL_ReleaseGPUTexture(gpu,depth);
    if(reflection_atlas)SDL_ReleaseGPUTexture(gpu,reflection_atlas);
    if(materials)SDL_ReleaseGPUTexture(gpu,materials);
    if(granite)SDL_ReleaseGPUTexture(gpu,granite);
    if(sun_map)SDL_ReleaseGPUTexture(gpu,sun_map);
    if(hiker_albedo)SDL_ReleaseGPUTexture(gpu,hiker_albedo);
    if(hiker_poses)SDL_ReleaseGPUTexture(gpu,hiker_poses);
    if(material_sampler)SDL_ReleaseGPUSampler(gpu,material_sampler);
    if(shadow_sampler)SDL_ReleaseGPUSampler(gpu,shadow_sampler);
    if(buffer)SDL_ReleaseGPUBuffer(gpu,buffer);
    if(index_buffer)SDL_ReleaseGPUBuffer(gpu,index_buffer);
    if(pipeline)SDL_ReleaseGPUGraphicsPipeline(gpu,pipeline);
    if(water_pipeline)SDL_ReleaseGPUGraphicsPipeline(gpu,water_pipeline);
    if(hiker_pipeline)SDL_ReleaseGPUGraphicsPipeline(gpu,hiker_pipeline);
    if(window){
        if(gpu)SDL_ReleaseWindowFromGPUDevice(gpu,window);
        SDL_DestroyWindow(window);
    }
    if(gpu)SDL_DestroyGPUDevice(gpu);
    if(initialized)SDL_QuitSubSystem(SDL_INIT_VIDEO);
    depth=NULL;buffer=index_buffer=NULL;pipeline=water_pipeline=NULL;window=NULL;gpu=NULL;initialized=0;depth_w=depth_h=0;
    materials=sun_map=granite=NULL;material_sampler=shadow_sampler=NULL;
    route_buffer=route_index=hiker_buffer=hiker_indices=NULL;live_world=NULL;
    hiker_albedo=hiker_poses=NULL;hiker_pipeline=NULL;
    planted_lods=0;plant_wait_x=plant_wait_z=INFINITY;plant_wait_yaw=0;next_plant_work=0;
    route_count=hiker_count=hiker_vertices=hiker_frames=stream_failures=0;
    pending_strip=0;region_wait_x=region_wait_z=INFINITY;
    site_wait_x=site_wait_z=INFINITY;memset(unusable_site,0,sizeof unusable_site);
    reflection_atlas=NULL;
    surface_w=surface_h=0;
}
const char *video_error(void) { return diagnostic; }
unsigned video_width(void) { return depth_w; }
unsigned video_height(void) { return depth_h; }
int video_resize(int width,int height) {
    if(!window)return -1;
    if(width==surface_w && height==surface_h)return 1;
    SDL_Window *old=window;
    SDL_Window *replacement=SDL_CreateWindow("鳌太线",width,height,SDL_WINDOW_RESIZABLE);
    // Keep all pipelines and guest geometry; only swap the hosted surface.
    // If the host rejects a second surface, reopen after releasing the first.
    SDL_ReleaseWindowFromGPUDevice(gpu,old);
    if(!replacement) {
        SDL_DestroyWindow(old);old=NULL;
        replacement=SDL_CreateWindow("鳌太线",width,height,SDL_WINDOW_RESIZABLE);
    }
    if(replacement && SDL_ClaimWindowForGPUDevice(gpu,replacement)) {
        if(old)SDL_DestroyWindow(old);
        window=replacement;surface_w=width;surface_h=height;return 1;
    }
    if(replacement)SDL_DestroyWindow(replacement);
    if(!old)old=SDL_CreateWindow("鳌太线",surface_w,surface_h,SDL_WINDOW_RESIZABLE);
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
    // East, up, north is left-handed. This is the physical right direction
    // for the source map, not a mirrored view of every landmark.
    Vec r=vec(-cosf(yaw),0,-sinf(yaw)),u=cross(f,r);
    if(p->third_person) {
        const Vec anchor=plus(p->foot,vec(0,1,0),1.22f);
        const Vec goal=plus(plus(anchor,f,-3.85f),vec(0,1,0),.49f);
        const Vec arm=plus(goal,anchor,-1.f);
        for(unsigned i=1;i<=32;i++) {
            const Vec probe=plus(anchor,arm,i/32.f);
            if(probe.y<valley_surface(live_world,probe.x,probe.z)+.27f)break;
            eye=probe;
        }
    }
    const float view[16]={r.x,u.x,-f.x,0,r.y,u.y,-f.y,0,r.z,u.z,-f.z,0,-dot(r,eye),-dot(u,eye),dot(f,eye),1};
    const float close=.065f,far_clip=3800.f;
    const float zy=fminf(1.48f,aspect*1.45f),zx=zy/aspect;
    const float proj[16]={zx,0,0,0,0,zy,0,0,0,0,far_clip/(close-far_clip),-1,0,0,close*far_clip/(close-far_clip),0};
    Camera c={0};
    for(int i=0;i<4;i++)for(int j=0;j<4;j++)for(int k=0;k<4;k++)
        c.matrix[i*4+j]+=proj[k*4+j]*view[i*4+k];
    write4(c.eye,eye,time);write4(c.right,r,1.f/zx);write4(c.up,u,1.f/zy);write4(c.forward,f,0);
    write4(c.actor,p->foot,0);
    c.pose[0]=cosf(p->heading);c.pose[1]=sinf(p->heading);c.pose[2]=p->step_phase;
    c.pose[3]=clampf(p->pace*.17f,0.f,.71f);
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
typedef struct {Vec eye,planes[5];} Frustum;
static Frustum make_frustum(const Camera *camera) {
    const Vec r=xyz(camera->right),u=xyz(camera->up),f=xyz(camera->forward);
    const float x=camera->right[3],y=camera->up[3];
    return (Frustum){xyz(camera->eye),{plus(r,f,-x),plus(vec(-r.x,-r.y,-r.z),f,-x),
        plus(u,f,-y),plus(vec(-u.x,-u.y,-u.z),f,-y),vec(-f.x,-f.y,-f.z)}};
}
static int sees_tile(const Frustum *clip,Span s) {
    const Vec center=plus(s.center,clip->eye,-1);
    for(unsigned i=0;i<5;i++)if(outside(clip->planes[i],center,s.half))return 0;
    return 1;
}
static void bind_mesh(SDL_GPURenderPass *pass,SDL_GPUBuffer *vertex,SDL_GPUBuffer *index) {
    const SDL_GPUBufferBinding vb={vertex,0},ib={index,0};
    SDL_BindGPUVertexBuffers(pass,0,&vb,1);
    if(index)SDL_BindGPUIndexBuffer(pass,&ib,SDL_GPU_INDEXELEMENTSIZE_32BIT);
}
static void draw_world(SDL_GPURenderPass *pass,Frustum clip) {
    bind_mesh(pass,buffer,index_buffer);
    for(unsigned i=0;i<near_count;i++) {
        const Span a=near[i];
        // Keep resident ranges stable near the camera, but never upload the
        // forest behind the walker just to compute a static shadow.
        if(!sees_tile(&clip,a))continue;
        draw(pass,a);
    }
    draw(pass,props);
    bind_mesh(pass,route_buffer,route_index);
    for(unsigned i=0;i<route_count;i++)if(sees_tile(&clip,route_groups[i]))draw(pass,route_groups[i]);
    for(unsigned i=0;i<2;i++)if(sees_tile(&clip,camp_props[i]))draw(pass,camp_props[i]);
    for(unsigned i=0;i<SITE_SLOTS;i++){
        const SiteGPU *s=&sites[i];
        if(!s->ready||live_world->site_parts[s->part].water||!sees_tile(&clip,s->span))continue;
        bind_mesh(pass,s->vertex,s->index);draw(pass,s->span);
    }
    for(unsigned i=0;i<PLANT_POOL;i++) {
        const RenderTile *t=&plants[i];
        if(!t->ready||!t->shape.count||!sees_tile(&clip,t->shape))continue;
        bind_mesh(pass,t->vertex,t->index);
        for(unsigned off=0;off<t->shape.count;off+=PLANT_DRAW_CHUNK){
            Span chunk=t->shape;chunk.first+=off;chunk.count-=off;
            if(chunk.count>PLANT_DRAW_CHUNK)chunk.count=PLANT_DRAW_CHUNK;
            draw(pass,chunk);
        }
    }
    for(unsigned p=0;p<2;p++){
        const Region *pool=p?detail_regions:base_regions;
        const unsigned count=p?DETAIL_REGIONS:BASE_REGIONS;
        for(unsigned i=0;i<count;i++){
            const Region *r=&pool[i];
            if(!r->ready||!r->index||region_distance(r->x,r->z,clip.eye.x,clip.eye.z)>4400.f*4400.f||
               (!p&&region_index(detail_regions,DETAIL_REGIONS,r->x,r->z)>=0))continue;
            int bound=0;
            for(unsigned j=0;j<r->count;j++)if(r->span[j].count&&sees_tile(&clip,r->span[j])){
                if(!bound){bind_mesh(pass,r->vertex,r->index);bound=1;}
                draw(pass,r->span[j]);
            }
        }
    }
    bind_mesh(pass,buffer,index_buffer);
    draw(pass,sky);
}
int video_draw(const Walker *w,float clock) {
    if(!window)return -1;
    stream_regions(w);
    stream_sites(w);
    stream_plants(w);
    SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(gpu);
    if(!cmd)return -1;
    Uint32 x=0,y=0;SDL_GPUTexture *target=NULL;
    if(!SDL_AcquireGPUSwapchainTexture(cmd,window,&target,&x,&y)) { SDL_CancelGPUCommandBuffer(cmd);return -1; }
    if(!target||!x||!y)return SDL_SubmitGPUCommandBuffer(cmd)?0:-1;
    if(!build_depth(x,y)){SDL_CancelGPUCommandBuffer(cmd);return -1;}
    Camera c=camera(w,(float)x/(float)y,clock);
    unsigned pose_a=0,pose_b=0;
    if(w->pace>.035f && hiker_frames) {
        const float frame=w->step_phase*(hiker_frames/6.2831853f);
        const unsigned step=(unsigned)frame;
        pose_a=1+step%hiker_frames;pose_b=1+(step+1)%hiker_frames;
        c.pose[2]=frame-floorf(frame);
    } else c.pose[2]=0;
    c.actor[3]=(float)hiker_vertices;c.forward[3]=(float)pose_a;c.pose[3]=(float)pose_b;
    const Frustum clip=make_frustum(&c);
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
    const SDL_GPUTextureSamplerBinding textures[]={{materials,material_sampler},{sun_map,shadow_sampler},
        {granite,material_sampler},{reflection_atlas,material_sampler}};
    SDL_BindGPUFragmentSamplers(pass,0,textures,4);
    draw_world(pass,clip);
    if(w->third_person&&hypotf(c.eye[0]-w->foot.x,c.eye[2]-w->foot.z)>2.35f) {
        const SDL_GPUTextureSamplerBinding albedo={hiker_albedo,material_sampler};
        const SDL_GPUTextureSamplerBinding poses={hiker_poses,shadow_sampler};
        SDL_BindGPUGraphicsPipeline(pass,hiker_pipeline);
        bind_mesh(pass,hiker_buffer,hiker_indices);
        SDL_BindGPUVertexSamplers(pass,0,&poses,1);
        SDL_BindGPUFragmentSamplers(pass,0,&albedo,1);
        SDL_DrawGPUIndexedPrimitives(pass,hiker_count,1,0,0,0);
        bind_mesh(pass,buffer,index_buffer);
        SDL_BindGPUFragmentSamplers(pass,0,textures,4);
    }
    SDL_BindGPUGraphicsPipeline(pass,water_pipeline);
    draw(pass,water);
    for(unsigned i=0;i<SITE_SLOTS;i++){
        const SiteGPU *s=&sites[i];
        if(!s->ready||!live_world->site_parts[s->part].water||!sees_tile(&clip,s->span))continue;
        bind_mesh(pass,s->vertex,s->index);draw(pass,s->span);
    }
    SDL_EndGPURenderPass(pass);
    return SDL_SubmitGPUCommandBuffer(cmd)?1:-1;
}

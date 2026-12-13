#include "device.h"
#include "pipeline.h"

#include <errno.h>
#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

extern const unsigned char gxm_shader_texture_v[];
extern const unsigned char gxm_shader_texture_f[];
extern const unsigned char gxm_shader_clear_v[];
extern const unsigned char gxm_shader_clear_f[];

#ifndef GXM_CLEAR_COLOR_UNIFORM
#define GXM_CLEAR_COLOR_UNIFORM "uClearColor"
#endif

enum { DISPLAY_STRIDE = 1024, SPRITE_CAPACITY = 512, PATCHER_SIZE = 64 * 1024 };

typedef enum { GPU_DATA, VERTEX_USSE, FRAGMENT_USSE } Mapping;

typedef struct {
    SceUID uid;
    void *data;
    unsigned offset;
    Mapping mapping;
} GpuBlock;

struct GxmBuffer { GpuBlock storage; };

typedef struct {
    float x, y, u, v, rgba[4];
} Vertex;

typedef struct {
    SceGxmRenderTarget *handle;
    uint64_t epoch;
    unsigned scenes, capacity;
} RenderTarget;

struct GxmTexture {
    GpuBlock pixels;
    SceGxmTexture texture;
    RenderTarget target;
    uint64_t last_use;
    SceGxmColorSurface surface;
    unsigned width, height;
    int format; /* FNA SurfaceFormat: 0=RGBA8, 4=DXT1, 5=DXT3, 6=DXT5 (stored decoded) */
};

struct GxmDepthStencil {
    GpuBlock pixels;
    SceGxmDepthStencilSurface surface;
    uint64_t last_use;
    unsigned width, height;
    int format; /* FNA DepthFormat: 1=Depth16, 2=Depth24, 3=Depth24Stencil8 */
    unsigned bytes_per_sample;
};

typedef struct {
    GpuBlock pixels;
    SceGxmColorSurface surface;
    SceGxmSyncObject *sync;
} DisplayBuffer;

struct GxmDevice {
    bool initialized, in_scene, screen_ready, submitted;
    /* CPU-visible resources tagged with this epoch may still be in GPU use. */
    uint64_t epoch;
    GpuBlock vdm, vertex, fragment, fragment_usse;
    GpuBlock patcher_data, patcher_vertex, patcher_fragment;
    GpuBlock vertices, indices, clear_vertices, sequential_indices;
    void *context_host;
    SceGxmContext *context;
    RenderTarget screen;
    SceGxmShaderPatcher *patcher;
    GxmPipeline sprite, packed, clear;
#ifdef TERRARIA_GXM_XNA_EFFECT
    GxmPipeline effect;
    const SceGxmProgramParameter *effect_color;
#endif
    const SceGxmProgramParameter *matrix, *clear_color;
    DisplayBuffer display[2];
    unsigned front, width, height, sprites_used;
    GxmTexture *active_target;
    GxmDepthStencil *active_depth;
    bool has_viewport;
    float viewport_x, viewport_y, viewport_width, viewport_height;
    float viewport_min_depth, viewport_max_depth;
    int scissor_x, scissor_y, scissor_width, scissor_height;
    GxmRasterizerState rasterizer;
    GxmDepthStencilState depth_stencil;
};

static void finish_submitted(GxmDevice *d)
{
    if (!d->submitted) return;
    sceGxmFinish(d->context);
    d->submitted = false;
    ++d->epoch;
}

bool gxm_texture_in_use(const GxmDevice *d, const GxmTexture *texture)
{
    return texture && texture->last_use == d->epoch;
}

bool gxm_depth_stencil_in_use(const GxmDevice *d, const GxmDepthStencil *depth)
{
    return depth && depth->last_use == d->epoch;
}

static int allocate(GpuBlock *block, unsigned bytes, bool cdram, Mapping mapping)
{
    unsigned alignment = cdram ? 256 * 1024 : 4096;
    bytes = (bytes + alignment - 1) & ~(alignment - 1);
    SceUID uid = sceKernelAllocMemBlock("port-gxm", cdram ? SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW :
                                       SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, bytes, NULL);
    if (uid < 0) return uid;
    void *data = NULL;
    unsigned offset = 0;
    int rc = sceKernelGetMemBlockBase(uid, &data);
    if (rc >= 0) {
        switch (mapping) {
        case GPU_DATA: rc = sceGxmMapMemory(data, bytes, SCE_GXM_MEMORY_ATTRIB_RW); break;
        case VERTEX_USSE: rc = sceGxmMapVertexUsseMemory(data, bytes, &offset); break;
        case FRAGMENT_USSE: rc = sceGxmMapFragmentUsseMemory(data, bytes, &offset); break;
        }
    }
    if (rc < 0) {
        sceKernelFreeMemBlock(uid);
        return rc;
    }
    *block = (GpuBlock){uid, data, offset, mapping};
    return 0;
}

static void release(GpuBlock *block)
{
    if (!block->data) return;
    switch (block->mapping) {
    case GPU_DATA: sceGxmUnmapMemory(block->data); break;
    case VERTEX_USSE: sceGxmUnmapVertexUsseMemory(block->data); break;
    case FRAGMENT_USSE: sceGxmUnmapFragmentUsseMemory(block->data); break;
    }
    sceKernelFreeMemBlock(block->uid);
}

int gxm_buffer_create(GxmBuffer **buffer, unsigned size)
{
    *buffer = NULL;
    if (!size || size > UINT32_MAX - 4095) return -EINVAL;
    GxmBuffer *b = calloc(1, sizeof(*b));
    if (!b) return -ENOMEM;
    int rc = allocate(&b->storage, size, false, GPU_DATA);
    if (rc < 0) { free(b); return rc; }
    *buffer = b;
    return 0;
}

void gxm_buffer_destroy(GxmBuffer *b)
{
    if (!b) return;
    release(&b->storage);
    free(b);
}

void *gxm_buffer_data(GxmBuffer *b) { return b->storage.data; }

/* FNA CompareFunction order differs from SceGxm in the Greater pair. */
static SceGxmDepthFunc depth_func(int function)
{
    static const SceGxmDepthFunc values[] = {
        SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_FUNC_NEVER, SCE_GXM_DEPTH_FUNC_LESS,
        SCE_GXM_DEPTH_FUNC_LESS_EQUAL, SCE_GXM_DEPTH_FUNC_EQUAL, SCE_GXM_DEPTH_FUNC_GREATER_EQUAL,
        SCE_GXM_DEPTH_FUNC_GREATER, SCE_GXM_DEPTH_FUNC_NOT_EQUAL,
    };
    return values[function];
}

static SceGxmStencilFunc stencil_func(int function)
{
    static const SceGxmStencilFunc values[] = {
        SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_FUNC_NEVER, SCE_GXM_STENCIL_FUNC_LESS,
        SCE_GXM_STENCIL_FUNC_LESS_EQUAL, SCE_GXM_STENCIL_FUNC_EQUAL,
        SCE_GXM_STENCIL_FUNC_GREATER_EQUAL, SCE_GXM_STENCIL_FUNC_GREATER,
        SCE_GXM_STENCIL_FUNC_NOT_EQUAL,
    };
    return values[function];
}

/* XNA Increment/Decrement wrap; the Saturation pair clamps. */
static SceGxmStencilOp stencil_op(int operation)
{
    static const SceGxmStencilOp values[] = {
        SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_ZERO, SCE_GXM_STENCIL_OP_REPLACE,
        SCE_GXM_STENCIL_OP_INCR_WRAP, SCE_GXM_STENCIL_OP_DECR_WRAP, SCE_GXM_STENCIL_OP_INCR,
        SCE_GXM_STENCIL_OP_DECR, SCE_GXM_STENCIL_OP_INVERT,
    };
    return values[operation];
}

static void apply_state(GxmDevice *d)
{
    float vx = d->has_viewport ? d->viewport_x : 0;
    float vy = d->has_viewport ? d->viewport_y : 0;
    float vw = d->has_viewport ? d->viewport_width : (float)d->width;
    float vh = d->has_viewport ? d->viewport_height : (float)d->height;
    float zmin = d->has_viewport ? d->viewport_min_depth : 0;
    float zmax = d->has_viewport ? d->viewport_max_depth : 1;
    sceGxmSetViewport(d->context, vx + vw * 0.5f, vw * 0.5f, vy + vh * 0.5f, -vh * 0.5f,
                      zmin, zmax - zmin);

    if (d->rasterizer.scissor_enable && d->scissor_width > 0 && d->scissor_height > 0) {
        int x1 = d->scissor_x + d->scissor_width - 1;
        int y1 = d->scissor_y + d->scissor_height - 1;
        if (x1 >= (int)d->width) x1 = (int)d->width - 1;
        if (y1 >= (int)d->height) y1 = (int)d->height - 1;
        sceGxmSetRegionClip(d->context, SCE_GXM_REGION_CLIP_OUTSIDE,
                            (unsigned)d->scissor_x, (unsigned)d->scissor_y,
                            (unsigned)x1, (unsigned)y1);
    } else if (d->rasterizer.scissor_enable) {
        sceGxmSetRegionClip(d->context, SCE_GXM_REGION_CLIP_ALL, 0, 0, d->width - 1, d->height - 1);
    } else {
        sceGxmSetRegionClip(d->context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, d->width - 1, d->height - 1);
    }

    static const SceGxmCullMode cull[] = {SCE_GXM_CULL_NONE, SCE_GXM_CULL_CW, SCE_GXM_CULL_CCW};
    sceGxmSetCullMode(d->context, cull[d->rasterizer.cull_mode]);
    SceGxmPolygonMode polygon = d->rasterizer.fill_mode ?
        SCE_GXM_POLYGON_MODE_LINE : SCE_GXM_POLYGON_MODE_TRIANGLE_FILL;
    sceGxmSetFrontPolygonMode(d->context, polygon);
    sceGxmSetBackPolygonMode(d->context, polygon);
    /* GXM depth bias is integral; the 2D path applies no bias. */
    sceGxmSetFrontDepthBias(d->context, 0, 0);
    sceGxmSetBackDepthBias(d->context, 0, 0);
    sceGxmSetTwoSidedEnable(d->context, d->depth_stencil.two_sided ?
                            SCE_GXM_TWO_SIDED_ENABLED : SCE_GXM_TWO_SIDED_DISABLED);

    const GxmDepthStencilState *s = &d->depth_stencil;
    SceGxmDepthFunc df = s->depth_enable ? depth_func(s->depth_function) : SCE_GXM_DEPTH_FUNC_ALWAYS;
    SceGxmDepthWriteMode dw = (s->depth_enable && s->depth_write_enable) ?
        SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED;
    sceGxmSetFrontDepthFunc(d->context, df);
    sceGxmSetBackDepthFunc(d->context, df);
    sceGxmSetFrontDepthWriteEnable(d->context, dw);
    sceGxmSetBackDepthWriteEnable(d->context, dw);
    if (s->stencil_enable) {
        sceGxmSetFrontStencilFunc(d->context, stencil_func(s->stencil_function),
                                  stencil_op(s->stencil_fail), stencil_op(s->stencil_depth_fail),
                                  stencil_op(s->stencil_pass),
                                  (unsigned char)s->stencil_mask, (unsigned char)s->stencil_write_mask);
        sceGxmSetBackStencilFunc(d->context, stencil_func(s->ccw_stencil_function),
                                 stencil_op(s->ccw_stencil_fail), stencil_op(s->ccw_stencil_depth_fail),
                                 stencil_op(s->ccw_stencil_pass),
                                 (unsigned char)s->stencil_mask, (unsigned char)s->stencil_write_mask);
    } else {
        sceGxmSetFrontStencilFunc(d->context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                                  SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                                  (unsigned char)s->stencil_mask, (unsigned char)s->stencil_write_mask);
        sceGxmSetBackStencilFunc(d->context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP,
                                 SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP,
                                 (unsigned char)s->stencil_mask, (unsigned char)s->stencil_write_mask);
    }
    sceGxmSetFrontStencilRef(d->context, (unsigned)s->reference_stencil);
    sceGxmSetBackStencilRef(d->context, (unsigned)s->reference_stencil);
}

int gxm_set_viewport(GxmDevice *d, float x, float y, float width, float height,
                     float min_depth, float max_depth)
{
    d->has_viewport = true;
    d->viewport_x = x; d->viewport_y = y;
    d->viewport_width = width; d->viewport_height = height;
    d->viewport_min_depth = min_depth; d->viewport_max_depth = max_depth;
    if (d->in_scene) apply_state(d);
    return 0;
}

int gxm_set_scissor_rect(GxmDevice *d, int x, int y, int width, int height)
{
    d->scissor_x = x; d->scissor_y = y;
    d->scissor_width = width; d->scissor_height = height;
    if (d->in_scene) apply_state(d);
    return 0;
}

int gxm_set_rasterizer_state(GxmDevice *d, const GxmRasterizerState *state)
{
    d->rasterizer = *state;
    if (d->in_scene) apply_state(d);
    return 0;
}

int gxm_set_depth_stencil_state(GxmDevice *d, const GxmDepthStencilState *state)
{
    d->depth_stencil = *state;
    if (d->in_scene) apply_state(d);
    return 0;
}

int gxm_set_reference_stencil(GxmDevice *d, int reference)
{
    d->depth_stencil.reference_stencil = reference;
    if (d->in_scene) apply_state(d);
    return 0;
}

int gxm_reference_stencil(GxmDevice *d) { return d->depth_stencil.reference_stencil; }

int gxm_texture_set_sampler(GxmTexture *texture, int filter, int address_u, int address_v,
                            int address_w, float lod_bias, int max_anisotropy, int max_mip_level)
{
    (void)address_w; /* 2D textures have no third coordinate. */
    (void)max_anisotropy; /* GXM texture words expose no anisotropy field here. */
    (void)max_mip_level;
    if (!texture || filter < 0 || filter > 8 || address_u < 0 || address_u > 2 ||
        address_v < 0 || address_v > 2) return -EINVAL;
    static const SceGxmTextureAddrMode address[] = {
        SCE_GXM_TEXTURE_ADDR_REPEAT, SCE_GXM_TEXTURE_ADDR_CLAMP, SCE_GXM_TEXTURE_ADDR_MIRROR,
    };
    /* FNA TextureFilter order: Linear, Point, Anisotropic, LinearMipPoint,
     * PointMipLinear, MinLinearMagPointMipLinear, MinLinearMagPointMipPoint,
     * MinPointMagLinearMipLinear, MinPointMagLinearMipPoint. Single-level
     * textures collapse the mip modes to plain point/linear filtering. */
    static const SceGxmTextureFilter mag[] = {
        SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_POINT, SCE_GXM_TEXTURE_FILTER_LINEAR,
        SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_POINT,
        SCE_GXM_TEXTURE_FILTER_POINT, SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_LINEAR,
    };
    static const SceGxmTextureFilter min[] = {
        SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_POINT, SCE_GXM_TEXTURE_FILTER_LINEAR,
        SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_POINT, SCE_GXM_TEXTURE_FILTER_LINEAR,
        SCE_GXM_TEXTURE_FILTER_LINEAR, SCE_GXM_TEXTURE_FILTER_POINT, SCE_GXM_TEXTURE_FILTER_POINT,
    };
    int rc;
    if ((rc = sceGxmTextureSetMagFilter(&texture->texture, mag[filter])) < 0 ||
        (rc = sceGxmTextureSetMinFilter(&texture->texture, min[filter])) < 0 ||
        (rc = sceGxmTextureSetMipFilter(&texture->texture, SCE_GXM_TEXTURE_MIP_FILTER_DISABLED)) < 0) return rc;
    /* Vita3K stubs the address-mode setters with SCE_GXM_ERROR_UNSUPPORTED;
     * write the descriptor bitfields directly, as vitaGL does. */
    texture->texture.generic.uaddr_mode = address[address_u];
    texture->texture.generic.vaddr_mode = address[address_v];
    if (lod_bias != 0) {
        float scaled = lod_bias * 16.0f;
        unsigned fixed = scaled <= 0 ? 0 : scaled > 63 ? 63 : (unsigned)(scaled + 0.5f);
        texture->texture.generic.lod_bias = fixed;
    }
    return 0;
}

int gxm_depth_stencil_create(GxmDepthStencil **depth, unsigned width, unsigned height, int format)
{
    *depth = NULL;
    if (!width || !height || width > 4096 || height > 4096) return -EINVAL;
    SceGxmDepthStencilFormat gxm_format;
    unsigned bytes;
    if (format == 1) { gxm_format = SCE_GXM_DEPTH_STENCIL_FORMAT_D16; bytes = 2; }
    else if (format == 2 || format == 3) { gxm_format = SCE_GXM_DEPTH_STENCIL_FORMAT_S8D24; bytes = 4; }
    else return -EINVAL;
    GxmDepthStencil *ds = calloc(1, sizeof(*ds));
    if (!ds) return -ENOMEM;
    ds->width = width; ds->height = height; ds->format = format; ds->bytes_per_sample = bytes;
    int rc = allocate(&ds->pixels, width * height * bytes, false, GPU_DATA);
    if (rc < 0) { free(ds); return rc; }
    memset(ds->pixels.data, 0xFF, width * height * bytes);
    /* Packed S8D24 shares one buffer for depth and stencil. */
    rc = sceGxmDepthStencilSurfaceInit(&ds->surface, gxm_format,
                                       SCE_GXM_DEPTH_STENCIL_SURFACE_LINEAR, width,
                                       ds->pixels.data, ds->pixels.data);
    if (rc < 0) { release(&ds->pixels); free(ds); return rc; }
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&ds->surface, 1.0f);
    *depth = ds;
    return 0;
}

void gxm_depth_stencil_destroy(GxmDevice *d, GxmDepthStencil *depth)
{
    if (!depth) return;
    if (gxm_depth_stencil_in_use(d, depth)) gxm_wait_idle(d);
    release(&depth->pixels);
    free(depth);
}

int gxm_depth_stencil_format(const GxmDepthStencil *depth) { return depth ? depth->format : 0; }

int gxm_depth_stencil_clear(GxmDevice *d, GxmDepthStencil *depth, float value, bool stencil)
{
    if (!depth || !depth->pixels.data) return -EINVAL;
    if (gxm_depth_stencil_in_use(d, depth)) {
        if (d->in_scene) return -EBUSY;
        finish_submitted(d);
    }
    if (value < 0) value = 0;
    if (value > 1) value = 1;
    unsigned samples = depth->width * depth->height;
    if (depth->format == 1) {
        uint16_t fill = (uint16_t)(value * 65535.0f + 0.5f);
        uint16_t *data = depth->pixels.data;
        for (unsigned i = 0; i < samples; ++i) data[i] = fill;
    } else {
        uint32_t depth_bits = (uint32_t)(value * 16777215.0f + 0.5f);
        uint32_t fill = depth_bits | (stencil ? 0u : 0xFF000000u);
        uint32_t *data = depth->pixels.data;
        for (unsigned i = 0; i < samples; ++i) data[i] = fill;
    }
    sceGxmDepthStencilSurfaceSetBackgroundDepth(&depth->surface, value);
    return 0;
}

static void display_callback(const void *data)
{
    const SceDisplayFrameBuf *frame = data;
    sceDisplaySetFrameBuf(frame, SCE_DISPLAY_SETBUF_NEXTFRAME);
    sceDisplayWaitSetFrameBuf();
}

static void *patcher_alloc(void *user, SceSize size) { (void)user; return malloc(size); }
static void patcher_free(void *user, void *data) { (void)user; free(data); }

static int render_target(RenderTarget *target, unsigned width, unsigned height, unsigned scenes)
{
    SceGxmRenderTargetParams params = {
        .width = (uint16_t)width, .height = (uint16_t)height,
        .scenesPerFrame = (uint16_t)scenes, .driverMemBlock = -1,
    };
    int rc = sceGxmCreateRenderTarget(&params, &target->handle);
    if (rc >= 0) target->capacity = scenes;
    return rc;
}

static int color_surface(SceGxmColorSurface *surface, unsigned width, unsigned height, unsigned stride, void *data)
{
    return sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_U8U8U8U8_ABGR,
                                  SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                  SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width, height, stride, data);
}

static int create_pipelines(GxmDevice *d)
{
    const SceGxmProgram *vs = (const SceGxmProgram *)gxm_shader_texture_v;
    const SceGxmProgram *fs = (const SceGxmProgram *)gxm_shader_texture_f;
    const char *names[] = {"aPosition", "aTexcoord", "aColor"};
    SceGxmVertexAttribute layout[] = {
        {0, offsetof(Vertex, x), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2, 0},
        {0, offsetof(Vertex, u), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2, 0},
        {0, offsetof(Vertex, rgba), SCE_GXM_ATTRIBUTE_FORMAT_F32, 4, 0},
    };
    int rc;
    const SceGxmVertexStream stream = {sizeof(Vertex), SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
    rc = gxm_pipeline_create(&d->sprite, d->patcher, vs, fs, layout, names, 3, &stream, 1, true);
    if (rc < 0) return rc;
    SceGxmVertexAttribute packed[] = {
        {0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 2, 0},
        {0, 16, SCE_GXM_ATTRIBUTE_FORMAT_F32, 2, 0},
        {0, 12, SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4, 0},
    };
    const SceGxmVertexStream packed_stream = {24, SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
    rc = gxm_pipeline_create(&d->packed, d->patcher, vs, fs, packed, names, 3, &packed_stream, 1, true);
    if (rc < 0) return rc;
#ifdef TERRARIA_GXM_XNA_EFFECT
    extern const unsigned char gxm_effect_fragment[];
    const SceGxmProgram *effect = (const SceGxmProgram *)gxm_effect_fragment;
    rc = gxm_pipeline_create(&d->effect, d->patcher, vs, effect, packed, names, 3, &packed_stream, 1, true);
    if (rc < 0) return rc;
    d->effect_color = sceGxmProgramFindParameterByName(effect, "uniforms_float4");
    if (!d->effect_color) return -EINVAL;
#endif
    d->matrix = sceGxmProgramFindParameterByName(vs, "wvp");
    if (!d->matrix) return -EINVAL;

    vs = (const SceGxmProgram *)gxm_shader_clear_v;
    fs = (const SceGxmProgram *)gxm_shader_clear_f;
    SceGxmVertexAttribute position = {0, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 2, 0};
    const SceGxmVertexStream clear_stream = {2 * sizeof(float), SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
    rc = gxm_pipeline_create(&d->clear, d->patcher, vs, fs, &position, names, 1, &clear_stream, 1, false);
    if (rc < 0) return rc;
    d->clear_color = sceGxmProgramFindParameterByName(fs, GXM_CLEAR_COLOR_UNIFORM);
    return d->clear_color ? 0 : -EINVAL;
}

int gxm_create(GxmDevice **device)
{
    *device = NULL;
    GxmDevice *d = calloc(1, sizeof(*d));
    if (!d) return -ENOMEM;
    d->epoch = 1;
    const SceGxmInitializeParams init = {0, 1, display_callback, sizeof(SceDisplayFrameBuf), 1024 * 1024};
    int rc = sceGxmInitialize(&init);
    if (rc < 0) goto fail;
    d->initialized = true;
    d->context_host = malloc(SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE);
    if (!d->context_host) { rc = -ENOMEM; goto fail; }

    if ((rc = allocate(&d->vdm, SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE, false, GPU_DATA)) < 0 ||
        (rc = allocate(&d->vertex, 256 * 1024, false, GPU_DATA)) < 0 ||
        (rc = allocate(&d->fragment, 128 * 1024, false, GPU_DATA)) < 0 ||
        (rc = allocate(&d->fragment_usse, SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE, false, FRAGMENT_USSE)) < 0 ||
        (rc = allocate(&d->patcher_data, PATCHER_SIZE, false, GPU_DATA)) < 0 ||
        (rc = allocate(&d->patcher_vertex, PATCHER_SIZE, false, VERTEX_USSE)) < 0 ||
        (rc = allocate(&d->patcher_fragment, PATCHER_SIZE, false, FRAGMENT_USSE)) < 0 ||
        (rc = allocate(&d->clear_vertices, 6 * sizeof(float), false, GPU_DATA)) < 0 ||
        (rc = allocate(&d->vertices, SPRITE_CAPACITY * 4 * sizeof(Vertex), false, GPU_DATA)) < 0 ||
        (rc = allocate(&d->sequential_indices, 65536 * sizeof(uint16_t), false, GPU_DATA)) < 0 ||
        (rc = allocate(&d->indices, SPRITE_CAPACITY * 6 * sizeof(uint16_t), false, GPU_DATA)) < 0) goto fail;

    SceGxmContextParams context = {
        d->context_host, SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE,
        d->vdm.data, SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE, d->vertex.data, 256 * 1024,
        d->fragment.data, 128 * 1024, d->fragment_usse.data, SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE,
        d->fragment_usse.offset,
    };
    SceGxmShaderPatcherParams patcher = {
        .hostAllocCallback = patcher_alloc, .hostFreeCallback = patcher_free,
        .bufferMem = d->patcher_data.data, .bufferMemSize = PATCHER_SIZE,
        .vertexUsseMem = d->patcher_vertex.data, .vertexUsseMemSize = PATCHER_SIZE,
        .vertexUsseOffset = d->patcher_vertex.offset,
        .fragmentUsseMem = d->patcher_fragment.data, .fragmentUsseMemSize = PATCHER_SIZE,
        .fragmentUsseOffset = d->patcher_fragment.offset,
    };
    if ((rc = sceGxmCreateContext(&context, &d->context)) < 0 ||
        (rc = sceGxmShaderPatcherCreate(&patcher, &d->patcher)) < 0 ||
        (rc = create_pipelines(d)) < 0 ||
        (rc = render_target(&d->screen, GXM_SCREEN_WIDTH, GXM_SCREEN_HEIGHT, 4)) < 0) goto fail;

    for (unsigned i = 0; i < 2; ++i) {
        DisplayBuffer *back = &d->display[i];
        if ((rc = allocate(&back->pixels, DISPLAY_STRIDE * GXM_SCREEN_HEIGHT * 4, true, GPU_DATA)) < 0 ||
            (rc = color_surface(&back->surface, GXM_SCREEN_WIDTH, GXM_SCREEN_HEIGHT, DISPLAY_STRIDE, back->pixels.data)) < 0 ||
            (rc = sceGxmSyncObjectCreate(&back->sync)) < 0) goto fail;
    }
    uint16_t *indices = d->indices.data;
    for (unsigned i = 0; i < SPRITE_CAPACITY; ++i) {
        unsigned v = i * 4;
        uint16_t quad[] = {v, v + 1, v + 2, v + 2, v + 1, v + 3};
        memcpy(indices + i * 6, quad, sizeof(quad));
    }
    uint16_t *sequential = d->sequential_indices.data;
    for (unsigned i = 0; i < 65536; ++i) sequential[i] = (uint16_t)i;
    const float clear_vertices[] = {-1, -1, 3, -1, -1, 3};
    memcpy(d->clear_vertices.data, clear_vertices, sizeof(clear_vertices));
    *device = d;
    return 0;

fail:
    gxm_destroy(d);
    return rc;
}

void gxm_wait_idle(GxmDevice *d)
{
    if (!d->context) return;
    if (d->in_scene && gxm_end(d) < 0) {
        sceGxmFinish(d->context);
        return;
    }
    finish_submitted(d);
}

void gxm_destroy(GxmDevice *d)
{
    if (!d) return;
    if (d->initialized) sceGxmDisplayQueueFinish();
    if (d->context) {
        gxm_wait_idle(d);
        sceGxmDestroyContext(d->context);
    }
    if (d->patcher) {
        gxm_pipeline_release(&d->clear);
        gxm_pipeline_release(&d->packed);
#ifdef TERRARIA_GXM_XNA_EFFECT
        gxm_pipeline_release(&d->effect);
#endif
        gxm_pipeline_release(&d->sprite);
        sceGxmShaderPatcherDestroy(d->patcher);
    }
    if (d->screen.handle) sceGxmDestroyRenderTarget(d->screen.handle);
    for (unsigned i = 0; i < 2; ++i) {
        if (d->display[i].sync) sceGxmSyncObjectDestroy(d->display[i].sync);
        release(&d->display[i].pixels);
    }
    release(&d->indices);
    release(&d->sequential_indices);
    release(&d->vertices);
    release(&d->clear_vertices);
    release(&d->patcher_fragment);
    release(&d->patcher_vertex);
    release(&d->patcher_data);
    release(&d->fragment_usse);
    release(&d->fragment);
    release(&d->vertex);
    release(&d->vdm);
    free(d->context_host);
    if (d->initialized) sceGxmTerminate();
    free(d);
}

int gxm_create_texture(GxmTexture **texture, unsigned width, unsigned height, const uint8_t *rgba, bool target, int format)
{
    *texture = NULL;
    if (!width || !height || width > 4096 || height > 4096) return -EINVAL;
    if (format != 0 && format != 4 && format != 5 && format != 6) return -ENOTSUP;
    GxmTexture *t = calloc(1, sizeof(*t));
    if (!t) return -ENOMEM;
    t->width = width;
    t->height = height;
    t->format = format;
    unsigned stride = (width + 7) & ~7u;
    int rc = allocate(&t->pixels, stride * height * 4, target, GPU_DATA);
    if (rc < 0) goto fail;
    if (rgba) {
        for (unsigned i = 0; i < height; ++i) {
            memcpy((uint8_t *)t->pixels.data + i * stride * 4, rgba + i * width * 4, width * 4);
        }
    }
    if ((rc = sceGxmTextureInitLinear(&t->texture, t->pixels.data, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR,
                                      width, height, 0)) < 0) goto fail;
    if (target && ((rc = render_target(&t->target, stride, height, 2)) < 0 ||
                   (rc = color_surface(&t->surface, width, height, stride, t->pixels.data)) < 0)) goto fail;
    *texture = t;
    return 0;

fail:
    gxm_destroy_texture(NULL, t);
    return rc;
}

void gxm_destroy_texture(GxmDevice *d, GxmTexture *texture)
{
    if (!texture) return;
    if (d && gxm_texture_in_use(d, texture)) gxm_wait_idle(d);
    if (texture->target.handle) sceGxmDestroyRenderTarget(texture->target.handle);
    release(&texture->pixels);
    free(texture);
}

/* DXT1/3/5 blocks decode to RGBA8 on upload; storage stays plain RGBA8. */
static void expand565(unsigned color, uint8_t rgb[3])
{
    unsigned r = (color >> 11) & 31, g = (color >> 5) & 31, b = color & 31;
    rgb[0] = (uint8_t)((r << 3) | (r >> 2));
    rgb[1] = (uint8_t)((g << 2) | (g >> 4));
    rgb[2] = (uint8_t)((b << 3) | (b >> 2));
}

static void decode_color_block(const uint8_t *src, bool allow_transparent,
                               const uint8_t alpha[16], uint8_t out[16][4])
{
    unsigned c0 = src[0] | (src[1] << 8), c1 = src[2] | (src[3] << 8);
    uint32_t bits = src[4] | (src[5] << 8) | (src[6] << 16) | ((uint32_t)src[7] << 24);
    uint8_t rgb0[3], rgb1[3], palette[4][4];
    expand565(c0, rgb0);
    expand565(c1, rgb1);
    memcpy(palette[0], rgb0, 3); palette[0][3] = 255;
    memcpy(palette[1], rgb1, 3); palette[1][3] = 255;
    if (c0 > c1 || !allow_transparent) {
        for (unsigned ch = 0; ch < 3; ++ch) {
            palette[2][ch] = (uint8_t)((2 * rgb0[ch] + rgb1[ch]) / 3);
            palette[3][ch] = (uint8_t)((rgb0[ch] + 2 * rgb1[ch]) / 3);
        }
        palette[2][3] = palette[3][3] = 255;
    } else {
        for (unsigned ch = 0; ch < 3; ++ch)
            palette[2][ch] = (uint8_t)((rgb0[ch] + rgb1[ch]) / 2);
        palette[2][3] = 255;
        palette[3][0] = palette[3][1] = palette[3][2] = palette[3][3] = 0;
    }
    for (unsigned i = 0; i < 16; ++i) {
        memcpy(out[i], palette[(bits >> (2 * i)) & 3], 4);
        if (alpha) out[i][3] = alpha[i];
    }
}

static void decode_dxt_block(const uint8_t *src, int format, uint8_t out[16][4])
{
    if (format == 4) { /* DXT1 */
        decode_color_block(src, true, NULL, out);
    } else if (format == 5) { /* DXT3 */
        uint8_t alpha[16];
        for (unsigned i = 0; i < 16; ++i) {
            uint8_t byte = src[i / 2];
            alpha[i] = (uint8_t)(((i & 1) ? byte >> 4 : byte & 15) * 17);
        }
        decode_color_block(src + 8, false, alpha, out);
    } else { /* DXT5 */
        uint8_t alpha[16];
        unsigned a0 = src[0], a1 = src[1];
        uint64_t bits = 0;
        for (unsigned i = 0; i < 6; ++i) bits |= (uint64_t)src[2 + i] << (8 * i);
        unsigned table[8];
        table[0] = a0; table[1] = a1;
        if (a0 > a1) {
            for (unsigned i = 0; i < 6; ++i) table[2 + i] = ((6 - i) * a0 + (i + 1) * a1) / 7;
        } else {
            for (unsigned i = 0; i < 4; ++i) table[2 + i] = ((4 - i) * a0 + (i + 1) * a1) / 5;
            table[6] = 0; table[7] = 255;
        }
        for (unsigned i = 0; i < 16; ++i) alpha[i] = (uint8_t)table[(bits >> (3 * i)) & 7];
        decode_color_block(src + 8, false, alpha, out);
    }
}

void gxm_texture_size(const GxmTexture *texture, unsigned *width, unsigned *height)
{
    if (width) *width = texture ? texture->width : 0;
    if (height) *height = texture ? texture->height : 0;
}

int gxm_upload_texture(GxmDevice *d, GxmTexture *t, unsigned x, unsigned y,
                       unsigned width, unsigned height, const void *rgba, unsigned length)
{
    if (!t || !rgba || x > t->width || width > t->width - x ||
        y > t->height || height > t->height - y) return -EINVAL;
    unsigned block_bytes = t->format == 4 ? 8 : 16;
    unsigned blocks_x = (width + 3) / 4, blocks_y = (height + 3) / 4;
    if (t->format == 0 ? length < width * height * 4
                       : length < blocks_x * blocks_y * block_bytes) return -EINVAL;
    /* Uploads to fresh textures can run during a scene. Overwriting storage
     * used by a draw or render target must wait for the submitted scenes. */
    if (gxm_texture_in_use(d, t)) {
        if (d->in_scene) return -EBUSY;
        finish_submitted(d);
    }
    unsigned stride = (t->width + 7) & ~7u;
    uint8_t *dest = t->pixels.data;
    const uint8_t *source = rgba;
    if (t->format != 0) {
        for (unsigned by = 0; by < blocks_y; ++by) {
            for (unsigned bx = 0; bx < blocks_x; ++bx) {
                uint8_t texels[16][4];
                decode_dxt_block(source + (by * blocks_x + bx) * block_bytes, t->format, texels);
                for (unsigned dy = 0; dy < 4; ++dy) {
                    if (by * 4 + dy >= height) break;
                    unsigned py = y + by * 4 + dy;
                    for (unsigned dx = 0; dx < 4; ++dx) {
                        if (bx * 4 + dx >= width) break;
                        unsigned px = x + bx * 4 + dx;
                        memcpy(dest + (py * stride + px) * 4, texels[dy * 4 + dx], 4);
                    }
                }
            }
        }
        return 0;
    }
    for (unsigned row = 0; row < height; ++row) {
        memcpy(dest + ((y + row) * stride + x) * 4, source + row * width * 4, width * 4);
    }
    return 0;
}

int gxm_begin(GxmDevice *d, GxmTexture *target, GxmDepthStencil *depth)
{
    RenderTarget *destination = target ? &target->target : &d->screen;
    if (d->in_scene || !destination->handle) return -EINVAL;
    if (depth && ((int)depth->width != (target ? (int)target->width : GXM_SCREEN_WIDTH) ||
                  (int)depth->height != (target ? (int)target->height : GXM_SCREEN_HEIGHT))) return -EINVAL;
    /* Scene submission on this immediate context orders fragment reads and
     * writes. Reserve enough in-flight slots for each target and drain only
     * when its scene capacity would otherwise be exceeded. The backbuffer
     * sync object still orders rendering against the display queue. */
    if (destination->epoch == d->epoch && destination->scenes >= destination->capacity) {
        finish_submitted(d);
    }
    DisplayBuffer *back = &d->display[d->front ^ 1];
    int rc = sceGxmBeginScene(d->context, 0, destination->handle, NULL, NULL,
                              target ? NULL : back->sync, target ? &target->surface : &back->surface,
                              depth ? &depth->surface : NULL);
    if (rc < 0) return rc;
    if (destination->epoch != d->epoch) {
        destination->epoch = d->epoch;
        destination->scenes = 0;
    }
    ++destination->scenes;
    if (target) target->last_use = d->epoch;
    if (depth) depth->last_use = d->epoch;
    d->in_scene = true;
    d->active_target = target;
    d->active_depth = depth;
    d->width = target ? target->width : GXM_SCREEN_WIDTH;
    d->height = target ? target->height : GXM_SCREEN_HEIGHT;
    apply_state(d);
    return 0;
}

int gxm_clear_color(GxmDevice *d, const float rgba[4])
{
    if (!d->in_scene) return -EINVAL;
    const GxmUniform color = {d->clear_color, rgba, 4};
    int rc;
    if ((rc = gxm_pipeline_bind(d->context, &d->clear, GXM_BLEND_OPAQUE, NULL, 0, &color, 1)) < 0 ||
        (rc = sceGxmSetVertexStream(d->context, 0, d->clear_vertices.data)) < 0) return rc;
    return sceGxmDraw(d->context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, d->indices.data, 3);
}

int gxm_draw(GxmDevice *d, GxmTexture *t, const GxmSprite *sprites, unsigned count, GxmBlend blend)
{
    if (!d->in_scene || !t || t == d->active_target || (unsigned)blend >= GXM_BLEND_COUNT ||
        count > SPRITE_CAPACITY - d->sprites_used) return -EINVAL;
    if (!count) return 0;
    Vertex *vertices = (Vertex *)d->vertices.data + d->sprites_used * 4;
    for (unsigned i = 0; i < count; ++i) {
        const GxmSprite *s = &sprites[i];
        float left = 2 * s->x / d->width - 1;
        float right = 2 * (s->x + s->width) / d->width - 1;
        float top = 1 - 2 * s->y / d->height;
        float bottom = 1 - 2 * (s->y + s->height) / d->height;
        Vertex quad[] = {
            {left, top, s->u0, s->v0, {s->r, s->g, s->b, s->a}},
            {right, top, s->u1, s->v0, {s->r, s->g, s->b, s->a}},
            {left, bottom, s->u0, s->v1, {s->r, s->g, s->b, s->a}},
            {right, bottom, s->u1, s->v1, {s->r, s->g, s->b, s->a}},
        };
        memcpy(vertices + i * 4, quad, sizeof(quad));
    }
    static const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const GxmUniform matrix = {d->matrix, identity, 16};
    int rc;
    if ((rc = gxm_pipeline_bind(d->context, &d->sprite, blend, &matrix, 1, NULL, 0)) < 0 ||
        (rc = sceGxmSetVertexStream(d->context, 0, vertices)) < 0 ||
        (rc = sceGxmSetFragmentTexture(d->context, 0, &t->texture)) < 0) return rc;
    rc = sceGxmDraw(d->context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, d->indices.data, count * 6);
    if (rc >= 0) {
        t->last_use = d->epoch;
        d->sprites_used += count;
    }
    return rc;
}

int gxm_end(GxmDevice *d)
{
    if (!d->in_scene) return -EINVAL;
    int rc = sceGxmEndScene(d->context, NULL, NULL);
    if (rc < 0) return rc;
    d->in_scene = false;
    d->submitted = true;
    if (!d->active_target) d->screen_ready = true;
    d->active_target = NULL;
    d->active_depth = NULL;
    return 0;
}

static int draw_packed(GxmDevice *d, GxmTexture *t,
                       GxmBuffer *vertices, unsigned vertex_offset,
                       const float *effect_color, const float *effect_transform,
                       const GxmBlendDesc *blend,
                       SceGxmPrimitiveType primitive, const void *index_data, unsigned count)
{
    if (!d->in_scene || (!effect_color && (!t || t == d->active_target))) return -EINVAL;
    const float transform[16] = {
        2.0f / d->width, 0, 0, 0, 0, -2.0f / d->height, 0, 0,
        0, 0, 1, 0, -1, 1, 0, 1,
    };
    const GxmUniform matrix = {d->matrix, effect_transform ? effect_transform : transform, 16};
    int rc;
    bool samples_texture = !effect_color;
#ifdef TERRARIA_GXM_XNA_EFFECT
    if (effect_color) {
        const GxmUniform color = {d->effect_color, effect_color, 4};
        rc = gxm_pipeline_bind_desc(d->context, &d->effect, blend, &matrix, 1, &color, 1);
    } else
#endif
    {
        if (effect_color) return -ENOTSUP;
        rc = gxm_pipeline_bind_desc(d->context, &d->packed, blend, &matrix, 1, NULL, 0);
        if (rc >= 0) rc = sceGxmSetFragmentTexture(d->context, 0, &t->texture);
    }
    if (rc < 0 || (rc = sceGxmSetVertexStream(d->context, 0, (uint8_t *)gxm_buffer_data(vertices) + vertex_offset)) < 0) return rc;
    rc = sceGxmDraw(d->context, primitive, SCE_GXM_INDEX_FORMAT_U16, index_data, count);
    if (rc >= 0 && samples_texture) t->last_use = d->epoch;
    return rc;
}

int gxm_draw_packed_indexed(GxmDevice *device, GxmTexture *texture,
                            GxmBuffer *vertices, unsigned vertex_offset,
                            GxmBuffer *indices, unsigned index_offset, unsigned count,
                            const float *effect_color, const float *effect_transform,
                            const GxmBlendDesc *blend)
{
    return draw_packed(device, texture, vertices, vertex_offset, effect_color, effect_transform,
                       blend, SCE_GXM_PRIMITIVE_TRIANGLES,
                       (uint8_t *)gxm_buffer_data(indices) + index_offset, count);
}

int gxm_draw_packed(GxmDevice *d, GxmTexture *texture,
                    GxmBuffer *vertices, unsigned vertex_offset, int primitive,
                    unsigned first_vertex, unsigned primitive_count,
                    const float *effect_color, const float *effect_transform,
                    const GxmBlendDesc *blend)
{
    /* FNA PrimitiveType: TriangleList, TriangleStrip, LineList, LineStrip, PointList. */
    SceGxmPrimitiveType type;
    unsigned count;
    switch (primitive) {
    case 0: type = SCE_GXM_PRIMITIVE_TRIANGLES; count = primitive_count * 3; break;
    case 1: type = SCE_GXM_PRIMITIVE_TRIANGLE_STRIP; count = primitive_count + 2; break;
    case 2: type = SCE_GXM_PRIMITIVE_LINES; count = primitive_count * 2; break;
    case 4: type = SCE_GXM_PRIMITIVE_POINTS; count = primitive_count; break;
    default: return -ENOTSUP; /* LineStrip has no SceGxm primitive. */
    }
    (void)first_vertex;
    if (count > 65536) return -EINVAL;
    /* SceGxmDraw always consumes an index buffer; feed it sequential indices
     * relative to the already-advanced vertex stream pointer. */
    const uint16_t *indices = (const uint16_t *)d->sequential_indices.data;
    return draw_packed(d, texture, vertices, vertex_offset, effect_color, effect_transform,
                       blend, type, indices, count);
}

int gxm_present(GxmDevice *d)
{
    /* Retired FNA3D buffers and the shared vertex arena can be reused only
     * after submitted draws are complete, including offscreen-only frames. */
    finish_submitted(d);
    d->sprites_used = 0;
    if (!d->screen_ready) return 0;
    unsigned next = d->front ^ 1;
    DisplayBuffer *back = &d->display[next];
    SceDisplayFrameBuf frame = {sizeof(frame), back->pixels.data, DISPLAY_STRIDE,
                                SCE_DISPLAY_PIXELFORMAT_A8B8G8R8, GXM_SCREEN_WIDTH, GXM_SCREEN_HEIGHT};
    int rc = sceGxmPadHeartbeat(&back->surface, back->sync);
    if (rc >= 0) rc = sceGxmDisplayQueueAddEntry(d->display[d->front].sync, back->sync, &frame);
    if (rc >= 0) {
        d->front = next;
        d->screen_ready = false;
    }
    return rc;
}

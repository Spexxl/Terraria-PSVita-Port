#include "device.h"

#include <errno.h>
#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

extern const unsigned char gxm_shader_texture_v[];
extern const unsigned char gxm_shader_texture_f[];

enum { DISPLAY_STRIDE = 1024, SPRITE_CAPACITY = 512, PATCHER_SIZE = 64 * 1024 };

typedef enum { GPU_DATA, VERTEX_USSE, FRAGMENT_USSE } Mapping;

typedef struct {
    SceUID uid;
    void *data;
    unsigned offset;
    Mapping mapping;
} GpuBlock;

typedef struct {
    float x, y, u, v, rgba[4];
} Vertex;

struct GxmTexture {
    GpuBlock pixels;
    SceGxmTexture texture;
    SceGxmRenderTarget *target;
    SceGxmColorSurface surface;
    unsigned width, height;
};

typedef struct {
    GpuBlock pixels;
    SceGxmColorSurface surface;
    SceGxmSyncObject *sync;
} DisplayBuffer;

struct GxmDevice {
    bool initialized, in_scene, screen_ready;
    GpuBlock vdm, vertex, fragment, fragment_usse;
    GpuBlock patcher_data, patcher_vertex, patcher_fragment;
    GpuBlock vertices, indices;
    void *context_host;
    SceGxmContext *context;
    SceGxmRenderTarget *screen;
    SceGxmShaderPatcher *patcher;
    SceGxmShaderPatcherId vertex_id, fragment_id;
    SceGxmVertexProgram *sprite_vertex;
    SceGxmFragmentProgram *sprite_fragment[GXM_BLEND_COUNT];
    const SceGxmProgramParameter *matrix;
    DisplayBuffer display[2];
    unsigned front, width, height, sprites_used;
    GxmTexture *active_target;
};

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

static void display_callback(const void *data)
{
    const SceDisplayFrameBuf *frame = data;
    sceDisplaySetFrameBuf(frame, SCE_DISPLAY_SETBUF_NEXTFRAME);
    sceDisplayWaitSetFrameBuf();
}

static void *patcher_alloc(void *user, SceSize size) { (void)user; return malloc(size); }
static void patcher_free(void *user, void *data) { (void)user; free(data); }

static int render_target(SceGxmRenderTarget **target, unsigned width, unsigned height)
{
    SceGxmRenderTargetParams params = {.width = width, .height = height, .scenesPerFrame = 1, .driverMemBlock = -1};
    return sceGxmCreateRenderTarget(&params, target);
}

static int color_surface(SceGxmColorSurface *surface, unsigned width, unsigned height, unsigned stride, void *data)
{
    return sceGxmColorSurfaceInit(surface, SCE_GXM_COLOR_FORMAT_U8U8U8U8_ABGR,
                                  SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
                                  SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, width, height, stride, data);
}

static int sprite_programs(GxmDevice *d)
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
    if ((rc = sceGxmProgramCheck(vs)) < 0 || (rc = sceGxmProgramCheck(fs)) < 0) return rc;
    for (unsigned i = 0; i < 3; ++i) {
        const SceGxmProgramParameter *parameter = sceGxmProgramFindParameterByName(vs, names[i]);
        if (!parameter) return -EINVAL;
        layout[i].regIndex = sceGxmProgramParameterGetResourceIndex(parameter);
    }
    d->matrix = sceGxmProgramFindParameterByName(vs, "wvp");
    if (!d->matrix) return -EINVAL;
    const SceGxmVertexStream stream = {sizeof(Vertex), SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
    SceGxmBlendInfo blend = {
        .colorMask = SCE_GXM_COLOR_MASK_ALL,
        .colorFunc = SCE_GXM_BLEND_FUNC_ADD, .alphaFunc = SCE_GXM_BLEND_FUNC_ADD,
        .colorSrc = SCE_GXM_BLEND_FACTOR_SRC_ALPHA, .colorDst = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .alphaSrc = SCE_GXM_BLEND_FACTOR_ONE, .alphaDst = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
    };
    if ((rc = sceGxmShaderPatcherRegisterProgram(d->patcher, vs, &d->vertex_id)) < 0 ||
        (rc = sceGxmShaderPatcherRegisterProgram(d->patcher, fs, &d->fragment_id)) < 0 ||
        (rc = sceGxmShaderPatcherCreateVertexProgram(d->patcher, d->vertex_id, layout, 3, &stream, 1, &d->sprite_vertex)) < 0 ||
        (rc = sceGxmShaderPatcherCreateFragmentProgram(d->patcher, d->fragment_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                      SCE_GXM_MULTISAMPLE_NONE, NULL, vs, &d->sprite_fragment[GXM_BLEND_OPAQUE])) < 0 ||
        (rc = sceGxmShaderPatcherCreateFragmentProgram(d->patcher, d->fragment_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                      SCE_GXM_MULTISAMPLE_NONE, &blend, vs, &d->sprite_fragment[GXM_BLEND_STRAIGHT])) < 0) return rc;
    blend.colorSrc = SCE_GXM_BLEND_FACTOR_ONE;
    return sceGxmShaderPatcherCreateFragmentProgram(d->patcher, d->fragment_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                    SCE_GXM_MULTISAMPLE_NONE, &blend, vs, &d->sprite_fragment[GXM_BLEND_PREMULTIPLIED]);
}

int gxm_create(GxmDevice **device)
{
    *device = NULL;
    GxmDevice *d = calloc(1, sizeof(*d));
    if (!d) return -ENOMEM;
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
        (rc = allocate(&d->vertices, SPRITE_CAPACITY * 4 * sizeof(Vertex), false, GPU_DATA)) < 0 ||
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
        (rc = sprite_programs(d)) < 0 ||
        (rc = render_target(&d->screen, GXM_SCREEN_WIDTH, GXM_SCREEN_HEIGHT)) < 0) goto fail;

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
    *device = d;
    return 0;

fail:
    gxm_destroy(d);
    return rc;
}

void gxm_destroy(GxmDevice *d)
{
    if (!d) return;
    if (d->initialized) sceGxmDisplayQueueFinish();
    if (d->context) {
        if (d->in_scene) sceGxmEndScene(d->context, NULL, NULL);
        sceGxmFinish(d->context);
        sceGxmDestroyContext(d->context);
    }
    if (d->patcher) {
        for (unsigned i = 0; i < GXM_BLEND_COUNT; ++i) {
            if (d->sprite_fragment[i]) sceGxmShaderPatcherReleaseFragmentProgram(d->patcher, d->sprite_fragment[i]);
        }
        if (d->sprite_vertex) sceGxmShaderPatcherReleaseVertexProgram(d->patcher, d->sprite_vertex);
        if (d->fragment_id) sceGxmShaderPatcherUnregisterProgram(d->patcher, d->fragment_id);
        if (d->vertex_id) sceGxmShaderPatcherUnregisterProgram(d->patcher, d->vertex_id);
        sceGxmShaderPatcherDestroy(d->patcher);
    }
    if (d->screen) sceGxmDestroyRenderTarget(d->screen);
    for (unsigned i = 0; i < 2; ++i) {
        if (d->display[i].sync) sceGxmSyncObjectDestroy(d->display[i].sync);
        release(&d->display[i].pixels);
    }
    release(&d->indices);
    release(&d->vertices);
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

int gxm_create_texture(GxmTexture **texture, unsigned width, unsigned height, const uint8_t *rgba, bool target)
{
    *texture = NULL;
    if (!width || !height || width > 4096 || height > 4096 || (target && width % 8)) return -EINVAL;
    GxmTexture *t = calloc(1, sizeof(*t));
    if (!t) return -ENOMEM;
    t->width = width;
    t->height = height;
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
    if (target && ((rc = render_target(&t->target, width, height)) < 0 ||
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
    if (d) {
        if (d->in_scene) gxm_end(d);
        sceGxmFinish(d->context);
    }
    if (texture->target) sceGxmDestroyRenderTarget(texture->target);
    release(&texture->pixels);
    free(texture);
}

int gxm_begin(GxmDevice *d, GxmTexture *target)
{
    if (d->in_scene || d->screen_ready || (target && !target->target)) return -EINVAL;
    DisplayBuffer *back = &d->display[d->front ^ 1];
    int rc = sceGxmBeginScene(d->context, 0, target ? target->target : d->screen, NULL, NULL,
                              target ? NULL : back->sync, target ? &target->surface : &back->surface, NULL);
    if (rc < 0) return rc;
    d->in_scene = true;
    d->active_target = target;
    d->width = target ? target->width : GXM_SCREEN_WIDTH;
    d->height = target ? target->height : GXM_SCREEN_HEIGHT;
    float half_width = d->width * 0.5f;
    float half_height = d->height * 0.5f;
    sceGxmSetViewport(d->context, half_width, half_width, half_height, -half_height, 0.5f, 0.5f);
    sceGxmSetRegionClip(d->context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, d->width - 1, d->height - 1);
    sceGxmSetCullMode(d->context, SCE_GXM_CULL_NONE);
    return 0;
}

int gxm_draw(GxmDevice *d, const GxmTexture *t, const GxmSprite *sprites, unsigned count, GxmBlend blend)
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
    void *uniforms;
    sceGxmSetVertexProgram(d->context, d->sprite_vertex);
    sceGxmSetFragmentProgram(d->context, d->sprite_fragment[blend]);
    int rc;
    if ((rc = sceGxmReserveVertexDefaultUniformBuffer(d->context, &uniforms)) < 0 ||
        (rc = sceGxmSetUniformDataF(uniforms, d->matrix, 0, 16, identity)) < 0 ||
        (rc = sceGxmSetVertexStream(d->context, 0, vertices)) < 0 ||
        (rc = sceGxmSetFragmentTexture(d->context, 0, &t->texture)) < 0) return rc;
    rc = sceGxmDraw(d->context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, d->indices.data, count * 6);
    if (rc >= 0) d->sprites_used += count;
    return rc;
}

int gxm_end(GxmDevice *d)
{
    if (!d->in_scene) return -EINVAL;
    int rc = sceGxmEndScene(d->context, NULL, NULL);
    if (rc < 0) return rc;
    d->in_scene = false;
    if (!d->active_target) d->screen_ready = true;
    d->active_target = NULL;
    return 0;
}

int gxm_present(GxmDevice *d)
{
    if (!d->screen_ready) return -EINVAL;
    unsigned next = d->front ^ 1;
    DisplayBuffer *back = &d->display[next];
    SceDisplayFrameBuf frame = {sizeof(frame), back->pixels.data, DISPLAY_STRIDE,
                                SCE_DISPLAY_PIXELFORMAT_A8B8G8R8, GXM_SCREEN_WIDTH, GXM_SCREEN_HEIGHT};
    // This first backend uses a bounded shared vertex arena. Finish before reusing it.
    sceGxmFinish(d->context);
    int rc = sceGxmPadHeartbeat(&back->surface, back->sync);
    if (rc >= 0) rc = sceGxmDisplayQueueAddEntry(d->display[d->front].sync, back->sync, &frame);
    if (rc >= 0) {
        d->front = next;
        d->sprites_used = 0;
        d->screen_ready = false;
    }
    return rc;
}

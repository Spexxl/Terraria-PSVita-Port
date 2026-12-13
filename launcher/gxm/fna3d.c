#include "fna3d.h"

#include <errno.h>
#include <psp2/gxm.h>
#include <psp2/kernel/clib.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* The first device error wins and is logged once with the failing entry
 * point, so unsupported game paths fail loudly instead of drawing garbage. */
#define FAIL_TO(code) do { \
    int was_ = d->error; \
    int code_ = (code); \
    if (code_ && !was_) { \
        d->error = code_; \
        sceClibPrintf("GXM FNA3D ERROR %s: %d\n", __func__, code_); \
    } \
} while (0)

_Static_assert(sizeof(FNA3D_PresentationParameters) == 40, "FNA3D ARM presentation layout");
_Static_assert(offsetof(FNA3D_PresentationParameters, depth) == 24, "FNA3D ARM depth offset");
_Static_assert(sizeof(FNA3D_RenderTargetBinding) == 28, "FNA3D ARM render target layout");
_Static_assert(offsetof(FNA3D_RenderTargetBinding, texture) == 20, "FNA3D ARM texture offset");
_Static_assert(sizeof(FNA3D_VertexBufferBinding) == 24, "FNA3D ARM vertex binding layout");
_Static_assert(sizeof(FNA3D_BlendState) == 48, "FNA3D ARM blend state layout");
_Static_assert(sizeof(FNA3D_Viewport) == 24, "FNA3D ARM viewport layout");
_Static_assert(sizeof(FNA3D_Rectangle) == 16, "FNA3D ARM rectangle layout");
_Static_assert(sizeof(FNA3D_DepthStencilState) == 60, "FNA3D ARM depth stencil layout");
_Static_assert(offsetof(FNA3D_DepthStencilState, stencil_mask) == 12, "FNA3D ARM depth stencil offset");
_Static_assert(sizeof(FNA3D_RasterizerState) == 20, "FNA3D ARM rasterizer layout");
_Static_assert(sizeof(FNA3D_SamplerState) == 28, "FNA3D ARM sampler layout");

typedef struct BufferStorage {
    GxmBuffer *gpu;
    uint64_t last_draw;
    unsigned read_begin, read_end;
    struct BufferStorage *next;
} BufferStorage;

struct FNA3D_Buffer {
    BufferStorage *storage;
    unsigned size;
    bool index;
    struct FNA3D_Buffer *next;
};

struct FNA3D_Renderbuffer {
    bool depth;
    GxmDepthStencil *surface;
    FNA3D_Texture *color;
    int32_t format;
    struct FNA3D_Renderbuffer *next;
};

struct FNA3D_Device {
    GxmDevice *graphics;
    FNA3D_Texture *target;
    GxmDepthStencil *depth;
    GxmDepthStencil *screen_depth;
    FNA3D_Renderbuffer *bound_depth;
    FNA3D_Renderbuffer *renderbuffers;
    int32_t backbuffer_depth_format;
    int error;
    bool error_logged;
    bool scene;
    uint64_t frame;
    FNA3D_Buffer *buffers, *vertices;
    BufferStorage *retired;
    int32_t vertex_offset;
    FNA3D_Texture *sampled[16];
    GxmBlendDesc blend;
    uint8_t blend_factor[4];
    int32_t multisample_mask;
    bool has_effect;
    bool has_transform;
    float effect_color[4];
    float effect_transform[16];
};

static void free_storage(BufferStorage *storage)
{
    while (storage) {
        BufferStorage *next = storage->next;
        gxm_buffer_destroy(storage->gpu);
        free(storage);
        storage = next;
    }
}

static bool begin(FNA3D_Device *d)
{
    if (d->error) return false;
    if (!d->scene) {
        FAIL_TO(d->error = gxm_begin(d->graphics, d->target, d->depth));
        d->scene = d->error == 0;
    }
    return d->scene;
}

static bool end(FNA3D_Device *d)
{
    if (d->error) return false;
    if (d->scene) {
        FAIL_TO(d->error = gxm_end(d->graphics));
        if (!d->error) d->scene = false;
    }
    return d->error == 0;
}

uint32_t FNA3D_PrepareWindowAttributes(void) { return 0; }

void FNA3D_GetDrawableSize(void *window, int32_t *width, int32_t *height)
{
    (void)window;
    *width = GXM_SCREEN_WIDTH;
    *height = GXM_SCREEN_HEIGHT;
}

FNA3D_Device *FNA3D_CreateDevice(const FNA3D_PresentationParameters *p, uint8_t debug)
{
    (void)debug;
    if (!p || p->width != GXM_SCREEN_WIDTH || p->height != GXM_SCREEN_HEIGHT ||
        p->format != FNA3D_COLOR || p->depth < 0 || p->depth > 3 || p->samples != 0) return NULL;
    FNA3D_Device *d = calloc(1, sizeof(*d));
    if (d) {
        d->frame = 1;
        d->multisample_mask = -1;
        d->backbuffer_depth_format = p->depth;
        d->blend = (GxmBlendDesc){
            .color_mask = SCE_GXM_COLOR_MASK_ALL,
            .color_func = SCE_GXM_BLEND_FUNC_ADD, .alpha_func = SCE_GXM_BLEND_FUNC_ADD,
            .color_src = SCE_GXM_BLEND_FACTOR_ONE, .color_dst = SCE_GXM_BLEND_FACTOR_ZERO,
            .alpha_src = SCE_GXM_BLEND_FACTOR_ONE, .alpha_dst = SCE_GXM_BLEND_FACTOR_ZERO,
        };
    }
    if (d && gxm_create(&d->graphics) < 0) {
        free(d);
        return NULL;
    }
    if (d && p->depth != FNA3D_DEPTH_NONE) {
        d->screen_depth = NULL;
        if (gxm_depth_stencil_create(&d->screen_depth, GXM_SCREEN_WIDTH, GXM_SCREEN_HEIGHT, p->depth) < 0) {
            gxm_destroy(d->graphics);
            free(d);
            return NULL;
        }
        d->depth = d->screen_depth;
    }
    return d;
}

void FNA3D_DestroyDevice(FNA3D_Device *d)
{
    if (!d) return;
    gxm_wait_idle(d->graphics);
    while (d->buffers) {
        FNA3D_Buffer *buffer = d->buffers;
        d->buffers = buffer->next;
        free_storage(buffer->storage);
        free(buffer);
    }
    free_storage(d->retired);
    while (d->renderbuffers) {
        FNA3D_Renderbuffer *rb = d->renderbuffers;
        d->renderbuffers = rb->next;
        if (rb->depth) gxm_depth_stencil_destroy(d->graphics, rb->surface);
        free(rb);
    }
    gxm_depth_stencil_destroy(d->graphics, d->screen_depth);
    gxm_destroy(d->graphics);
    free(d);
}

FNA3D_Texture *FNA3D_CreateTexture2D(FNA3D_Device *d, int32_t format, int32_t w,
                                    int32_t h, int32_t levels, uint8_t target)
{
    if (d->error) return NULL;
    if ((format != FNA3D_COLOR && format != FNA3D_DXT1 && format != FNA3D_DXT3 &&
         format != FNA3D_DXT5) || levels < 1 || w <= 0 || h <= 0) {
        sceClibPrintf("GXM CreateTexture2D rejected format=%d %dx%d levels=%d target=%d\n",
                      format, w, h, levels, target);
        FAIL_TO(-ENOTSUP);
        return NULL;
    }
    /* Mip levels beyond 0 are accepted but not stored: sampling always
     * reads level 0, which is exact; uploads for level > 0 are dropped.
     * DXT formats are stored decoded to RGBA8 by the device. */
    FNA3D_Texture *texture = NULL;
    FAIL_TO(d->error = gxm_create_texture(&texture, w, h, NULL, target != 0, format));
    if (d->error) {
        sceClibPrintf("GXM CreateTexture2D failed %dx%d target=%d: %d\n", w, h, target, d->error);
    }
    return texture;
}

void FNA3D_SetTextureData2D(FNA3D_Device *d, FNA3D_Texture *texture, int32_t x,
                            int32_t y, int32_t w, int32_t h, int32_t level,
                            const void *data, int32_t length)
{
    if (d->error) return;
    if (level < 0 || x < 0 || y < 0 || w <= 0 || h <= 0 || length < 0) {
        FAIL_TO(-EINVAL);
        return;
    }
    if (level > 0) {
        unsigned tex_w = 0, tex_h = 0;
        gxm_texture_size(texture, &tex_w, &tex_h);
        unsigned level_w = tex_w >> level, level_h = tex_h >> level;
        if (!level_w) level_w = 1;
        if (!level_h) level_h = 1;
        if ((unsigned)x > level_w || (unsigned)w > level_w - (unsigned)x ||
            (unsigned)y > level_h || (unsigned)h > level_h - (unsigned)y) {
            FAIL_TO(-EINVAL);
        }
        return; /* Mip levels beyond 0 are not stored (see CreateTexture2D). */
    }
    if (gxm_texture_in_use(d->graphics, texture) && !end(d)) return;
    FAIL_TO(d->error = gxm_upload_texture(d->graphics, texture, x, y, w, h, data, length));
    if (d->error) {
        sceClibPrintf("GXM SetTextureData2D upload failed x=%d y=%d w=%d h=%d level=%d len=%d scene=%d: %d\n",
                      x, y, w, h, level, length, d->scene, d->error);
    }
}

void FNA3D_AddDisposeTexture(FNA3D_Device *d, FNA3D_Texture *texture)
{
    if (!texture) return;
    for (unsigned i = 0; i < 16; ++i) {
        if (d->sampled[i] == texture) d->sampled[i] = NULL;
    }
    if (d->scene && gxm_texture_in_use(d->graphics, texture)) {
        if (gxm_end(d->graphics) < 0) return;
        d->scene = false;
    }
    if (d->target == texture) d->target = NULL;
    gxm_destroy_texture(d->graphics, texture);
}

void FNA3D_SetRenderTargets(FNA3D_Device *d, const FNA3D_RenderTargetBinding *targets,
                            int32_t count, void *depth_buffer, int32_t depth_format, uint8_t preserve)
{
    (void)preserve; /* GXM stores the single color buffer after every scene. */
    if (d->error) return;
    FNA3D_Renderbuffer *bound = (FNA3D_Renderbuffer *)depth_buffer;
    if (count < 0 || count > 1 ||
        (count && (!targets || targets->type || targets->levels < 1 || targets->samples ||
                   !targets->texture || targets->color_buffer)) ||
        (bound && (!bound->depth || bound->format != depth_format)) ||
        (!bound && depth_format != FNA3D_DEPTH_NONE)) {
        sceClibPrintf("GXM SetRenderTargets rejected count=%d type=%d levels=%d samples=%d tex=%p cb=%p depth=%p dfmt=%d\n",
                      count, count && targets ? targets->type : -1,
                      count && targets ? targets->levels : -1,
                      count && targets ? targets->samples : -1,
                      count && targets ? (void *)targets->texture : NULL,
                      count && targets ? targets->color_buffer : NULL,
                      depth_buffer, depth_format);
        FAIL_TO(-ENOTSUP);
        return;
    }
    /* Without an explicit buffer the backbuffer uses the presentation depth. */
    FNA3D_Texture *target = count ? targets->texture : NULL;
    GxmDepthStencil *depth = bound ? bound->surface : (count ? NULL : d->screen_depth);
    FNA3D_Renderbuffer *next_bound = count ? bound : NULL;
    if ((target != d->target || depth != d->depth) && end(d)) {
        d->target = target;
        d->depth = depth;
        d->bound_depth = next_bound;
    }
}

void FNA3D_ResolveTarget(FNA3D_Device *d, const FNA3D_RenderTargetBinding *target)
{
    if (d->error) return;
    /* Single-sample surfaces already live in texture memory. */
    if (!target || target->type || target->levels < 1 || target->samples || !target->texture) {
        FAIL_TO(-ENOTSUP);
    }
}

void FNA3D_Clear(FNA3D_Device *d, int32_t options, const float color[4], float depth, int32_t stencil)
{
    if (d->error || !options) return;
    if (options & ~(FNA3D_CLEAR_TARGET | FNA3D_CLEAR_DEPTH | FNA3D_CLEAR_STENCIL)) {
        FAIL_TO(-ENOTSUP);
        return;
    }
    /* Depth clears rewrite surface memory, so they must run before the scene
     * begins. A mid-scene depth clear is skipped rather than stalling play. */
    if ((options & FNA3D_CLEAR_DEPTH) && d->depth && !d->scene) {
        FAIL_TO(d->error = gxm_depth_stencil_clear(d->graphics, d->depth, depth, (options & FNA3D_CLEAR_STENCIL) != 0));
        if (d->error) return;
    } else if ((options & FNA3D_CLEAR_STENCIL) && d->depth && !d->scene &&
               gxm_depth_stencil_format(d->depth) != 1) {
        FAIL_TO(d->error = gxm_depth_stencil_clear(d->graphics, d->depth, 1.0f, true));
        if (d->error) return;
    }
    (void)stencil;
    if ((options & FNA3D_CLEAR_TARGET) && begin(d)) {
        FAIL_TO(d->error = gxm_clear_color(d->graphics, color));
    }
}

void FNA3D_SwapBuffers(FNA3D_Device *d, const void *source, const void *destination, void *window)
{
    (void)window;
    if (d->error) {
        if (!d->error_logged) {
            d->error_logged = true;
            sceClibPrintf("GXM FNA3D ERROR sticky %d at swap\n", d->error);
        }
        return;
    }
    if (source || destination || d->target) { FAIL_TO(-ENOTSUP); return; }
    if (end(d)) FAIL_TO(d->error = gxm_present(d->graphics));
    if (!d->error) {
        ++d->frame;
        free_storage(d->retired);
        d->retired = NULL;
    }
}

static BufferStorage *make_storage(FNA3D_Device *d, unsigned size)
{
    BufferStorage *storage = calloc(1, sizeof(*storage));
    if (!storage) { FAIL_TO(-ENOMEM); return NULL; }
    FAIL_TO(d->error = gxm_buffer_create(&storage->gpu, size));
    if (d->error) { free(storage); return NULL; }
    return storage;
}

static FNA3D_Buffer *make_buffer(FNA3D_Device *d, int32_t size, bool index)
{
    if (d->error) return NULL;
    if (size <= 0) { FAIL_TO(-EINVAL); return NULL; }
    FNA3D_Buffer *buffer = calloc(1, sizeof(*buffer));
    if (!buffer) { FAIL_TO(-ENOMEM); return NULL; }
    buffer->storage = make_storage(d, size);
    if (!buffer->storage) { free(buffer); return NULL; }
    buffer->size = size;
    buffer->index = index;
    buffer->next = d->buffers;
    d->buffers = buffer;
    return buffer;
}

FNA3D_Buffer *FNA3D_GenVertexBuffer(FNA3D_Device *d, uint8_t dynamic, int32_t usage, int32_t size)
{
    (void)dynamic;
    (void)usage;
    return make_buffer(d, size, false);
}

FNA3D_Buffer *FNA3D_GenIndexBuffer(FNA3D_Device *d, uint8_t dynamic, int32_t usage, int32_t size)
{
    (void)dynamic;
    (void)usage;
    return make_buffer(d, size, true);
}

static void retire_storage(FNA3D_Device *d, BufferStorage *storage)
{
    if (storage->last_draw == d->frame) {
        storage->next = d->retired;
        d->retired = storage;
    } else free_storage(storage);
}

static void dispose_buffer(FNA3D_Device *d, FNA3D_Buffer *buffer)
{
    if (!buffer) return;
    FNA3D_Buffer **link = &d->buffers;
    while (*link && *link != buffer) link = &(*link)->next;
    if (!*link) return;
    *link = buffer->next;
    if (d->vertices == buffer) d->vertices = NULL;
    retire_storage(d, buffer->storage);
    free(buffer);
}

void FNA3D_AddDisposeVertexBuffer(FNA3D_Device *d, FNA3D_Buffer *buffer) { dispose_buffer(d, buffer); }
void FNA3D_AddDisposeIndexBuffer(FNA3D_Device *d, FNA3D_Buffer *buffer) { dispose_buffer(d, buffer); }

static void upload_buffer(FNA3D_Device *d, FNA3D_Buffer *b, bool index, int32_t offset, const void *data,
                          int32_t count, int32_t size, int32_t stride, int32_t options)
{
    if (d->error || !count) return;
    if (!b || b->index != index || !data || offset < 0 || count < 0 || size <= 0 || stride < size) {
        FAIL_TO(-EINVAL);
        return;
    }
    uint64_t write_end = (uint64_t)offset + (uint64_t)(count - 1) * stride + size;
    if (write_end > b->size) { FAIL_TO(-EINVAL); return; }
    bool overlaps = (unsigned)offset < b->storage->read_end && write_end > b->storage->read_begin;
    /* A submitted draw keeps its storage until gxm_present fences the GPU. */
    if (b->storage->last_draw == d->frame && (overlaps || options == FNA3D_SETDATA_DISCARD)) {
        BufferStorage *fresh = make_storage(d, b->size);
        if (!fresh) return;
        if (options != FNA3D_SETDATA_DISCARD && (offset || size != stride || (uint64_t)count * size != b->size)) {
            memcpy(gxm_buffer_data(fresh->gpu), gxm_buffer_data(b->storage->gpu), b->size);
        }
        retire_storage(d, b->storage);
        b->storage = fresh;
    }
    uint8_t *dest = (uint8_t *)gxm_buffer_data(b->storage->gpu) + offset;
    if (size == stride) memcpy(dest, data, (size_t)count * size);
    else for (int32_t i = 0; i < count; ++i) {
        memcpy(dest + (size_t)i * stride, (const uint8_t *)data + (size_t)i * size, size);
    }
}

void FNA3D_SetVertexBufferData(FNA3D_Device *d, FNA3D_Buffer *b, int32_t offset, const void *data,
                               int32_t count, int32_t size, int32_t stride, int32_t options)
{
    upload_buffer(d, b, false, offset, data, count, size, stride, options);
}

void FNA3D_SetIndexBufferData(FNA3D_Device *d, FNA3D_Buffer *b, int32_t offset, const void *data,
                              int32_t length, int32_t options)
{
    upload_buffer(d, b, true, offset, data, length, 1, 1, options);
}

static void read_buffer(FNA3D_Device *d, FNA3D_Buffer *b, bool index, int32_t offset, void *data,
                        int32_t count, int32_t size, int32_t stride)
{
    if (d->error || !count) return;
    if (!b || b->index != index || !data || offset < 0 || count < 0 || size <= 0 || stride < size) {
        FAIL_TO(-EINVAL);
        return;
    }
    uint64_t read_end = (uint64_t)offset + (uint64_t)(count - 1) * stride + size;
    if (read_end > b->size) { FAIL_TO(-EINVAL); return; }
    const uint8_t *source = (const uint8_t *)gxm_buffer_data(b->storage->gpu) + offset;
    if (size == stride) memcpy(data, source, (size_t)count * size);
    else for (int32_t i = 0; i < count; ++i) {
        memcpy((uint8_t *)data + (size_t)i * size, source + (size_t)i * stride, size);
    }
}

void FNA3D_GetVertexBufferData(FNA3D_Device *d, FNA3D_Buffer *b, int32_t offset, void *data,
                               int32_t count, int32_t size, int32_t stride)
{
    read_buffer(d, b, false, offset, data, count, size, stride);
}

void FNA3D_GetIndexBufferData(FNA3D_Device *d, FNA3D_Buffer *b, int32_t offset, void *data, int32_t length)
{
    read_buffer(d, b, true, offset, data, length, 1, 1);
}

void FNA3D_ApplyVertexBufferBindings(FNA3D_Device *d, const FNA3D_VertexBufferBinding *bindings,
                                    int32_t count, uint8_t updated, int32_t base_vertex)
{
    (void)updated;
    (void)base_vertex;
    if (d->error) return;
    d->vertices = NULL;
    if (!count) return;
    if (count != 1 || !bindings || !bindings->buffer || bindings->buffer->index || bindings->frequency ||
        bindings->vertex_offset < 0 || bindings->declaration.stride != 24 ||
        bindings->declaration.element_count != 3 || !bindings->declaration.elements) {
        sceClibPrintf("GXM ApplyVertexBufferBindings rejected count=%d stride=%d elems=%d freq=%d voff=%d\n",
                      count, bindings ? bindings->declaration.stride : -1,
                      bindings ? bindings->declaration.element_count : -1,
                      bindings ? bindings->frequency : -1,
                      bindings ? bindings->vertex_offset : -1);
        FAIL_TO(-ENOTSUP);
        return;
    }
    unsigned fields = 0;
    for (unsigned i = 0; i < 3; ++i) {
        const FNA3D_VertexElement *e = &bindings->declaration.elements[i];
        if (e->usage_index != 0) continue;
        if (e->usage == 0 && e->format == 2 && e->offset == 0) fields |= 1;
        if (e->usage == 1 && e->format == 4 && e->offset == 12) fields |= 2;
        if (e->usage == 2 && e->format == 1 && e->offset == 16) fields |= 4;
    }
    if (fields != 7) { FAIL_TO(-ENOTSUP); return; }
    d->vertex_offset = bindings->vertex_offset;
    d->vertices = bindings->buffer;
}

static bool valid_compare(int32_t value) { return value >= 0 && value <= 7; }
static bool valid_stencil_op(int32_t value) { return value >= 0 && value <= 7; }

void FNA3D_VerifySampler(FNA3D_Device *d, int32_t slot, FNA3D_Texture *texture, const FNA3D_SamplerState *sampler)
{
    if (d->error) return;
    if (slot < 0 || slot >= 16) {
        if (texture) FAIL_TO(-ENOTSUP);
        return;
    }
    d->sampled[slot] = texture;
    if (!texture) return;
    static const FNA3D_SamplerState fallback = {0, 0, 0, 0, 0, 4, 0};
    const FNA3D_SamplerState *state = sampler ? sampler : &fallback;
    FAIL_TO(d->error = gxm_texture_set_sampler(texture, state->filter, state->address_u, state->address_v,
                                       state->address_w, state->mip_bias, state->max_anisotropy,
                                       state->max_mip_level));
}

void FNA3D_VerifyVertexSampler(FNA3D_Device *d, int32_t slot, FNA3D_Texture *texture,
                               const FNA3D_SamplerState *sampler)
{
    (void)slot;
    (void)texture;
    (void)sampler;
    /* Vertex texture fetch is unused by the native sprite/effect programs. */
    if (d->error) return;
}

void FNA3D_SetViewport(FNA3D_Device *d, const FNA3D_Viewport *viewport)
{
    if (d->error) return;
    if (!viewport || viewport->x < 0 || viewport->y < 0 || viewport->width <= 0 || viewport->height <= 0 ||
        viewport->min_depth < 0 || viewport->max_depth > 1 || viewport->max_depth < viewport->min_depth) {
        FAIL_TO(-EINVAL);
        return;
    }
    FAIL_TO(d->error = gxm_set_viewport(d->graphics, (float)viewport->x, (float)viewport->y,
                                (float)viewport->width, (float)viewport->height,
                                viewport->min_depth, viewport->max_depth));
}

void FNA3D_SetScissorRect(FNA3D_Device *d, const FNA3D_Rectangle *rect)
{
    if (d->error) return;
    if (!rect || rect->x < 0 || rect->y < 0 || rect->width < 0 || rect->height < 0) {
        FAIL_TO(-EINVAL);
        return;
    }
    FAIL_TO(d->error = gxm_set_scissor_rect(d->graphics, rect->x, rect->y, rect->width, rect->height));
}

void FNA3D_ApplyRasterizerState(FNA3D_Device *d, const FNA3D_RasterizerState *state)
{
    if (d->error) return;
    if (!state || state->fill_mode < 0 || state->fill_mode > 1 || state->cull_mode < 0 ||
        state->cull_mode > 2 || state->scissor_enable > 1 || state->multi_sample_aa > 1) {
        FAIL_TO(-EINVAL);
        return;
    }
    GxmRasterizerState native = {
        .fill_mode = state->fill_mode,
        .cull_mode = state->cull_mode,
        .depth_bias = state->depth_bias,
        .slope_scale_depth_bias = state->slope_scale_depth_bias,
        .scissor_enable = state->scissor_enable,
        .multi_sample_aa = state->multi_sample_aa,
    };
    FAIL_TO(d->error = gxm_set_rasterizer_state(d->graphics, &native));
}

void FNA3D_SetDepthStencilState(FNA3D_Device *d, const FNA3D_DepthStencilState *state)
{
    if (d->error) return;
    if (!state || state->depth_enable > 1 || state->depth_write_enable > 1 ||
        state->stencil_enable > 1 || state->two_sided > 1 ||
        !valid_compare(state->depth_function) || !valid_compare(state->stencil_function) ||
        !valid_compare(state->ccw_stencil_function) ||
        !valid_stencil_op(state->stencil_fail) || !valid_stencil_op(state->stencil_depth_fail) ||
        !valid_stencil_op(state->stencil_pass) || !valid_stencil_op(state->ccw_stencil_fail) ||
        !valid_stencil_op(state->ccw_stencil_depth_fail) || !valid_stencil_op(state->ccw_stencil_pass)) {
        FAIL_TO(-EINVAL);
        return;
    }
    GxmDepthStencilState native = {
        .depth_enable = state->depth_enable,
        .depth_write_enable = state->depth_write_enable,
        .depth_function = state->depth_function,
        .stencil_enable = state->stencil_enable,
        .stencil_mask = state->stencil_mask,
        .stencil_write_mask = state->stencil_write_mask,
        .two_sided = state->two_sided,
        .stencil_fail = state->stencil_fail,
        .stencil_depth_fail = state->stencil_depth_fail,
        .stencil_pass = state->stencil_pass,
        .stencil_function = state->stencil_function,
        .ccw_stencil_fail = state->ccw_stencil_fail,
        .ccw_stencil_depth_fail = state->ccw_stencil_depth_fail,
        .ccw_stencil_pass = state->ccw_stencil_pass,
        .ccw_stencil_function = state->ccw_stencil_function,
        .reference_stencil = state->reference_stencil,
    };
    FAIL_TO(d->error = gxm_set_depth_stencil_state(d->graphics, &native));
}

void FNA3D_GetBlendFactor(FNA3D_Device *d, uint8_t *factor) { if (factor) memcpy(factor, d->blend_factor, 4); }
void FNA3D_SetBlendFactor(FNA3D_Device *d, const uint8_t *factor) { if (factor) memcpy(d->blend_factor, factor, 4); }
int32_t FNA3D_GetMultiSampleMask(FNA3D_Device *d) { return d->multisample_mask; }
void FNA3D_SetMultiSampleMask(FNA3D_Device *d, int32_t mask) { d->multisample_mask = mask; }
int32_t FNA3D_GetReferenceStencil(FNA3D_Device *d) { return gxm_reference_stencil(d->graphics); }
void FNA3D_SetReferenceStencil(FNA3D_Device *d, int32_t reference)
{
    if (!d->error) FAIL_TO(d->error = gxm_set_reference_stencil(d->graphics, reference));
}

void FNA3D_GetBackbufferSize(FNA3D_Device *d, int32_t *width, int32_t *height)
{
    (void)d;
    if (width) *width = GXM_SCREEN_WIDTH;
    if (height) *height = GXM_SCREEN_HEIGHT;
}

int32_t FNA3D_GetBackbufferSurfaceFormat(FNA3D_Device *d) { (void)d; return FNA3D_COLOR; }
int32_t FNA3D_GetBackbufferDepthFormat(FNA3D_Device *d) { return d->backbuffer_depth_format; }
int32_t FNA3D_GetBackbufferMultiSampleCount(FNA3D_Device *d) { (void)d; return 0; }

void FNA3D_ResetBackbuffer(FNA3D_Device *d, const FNA3D_PresentationParameters *parameters)
{
    if (d->error) return;
    if (!parameters || parameters->width != GXM_SCREEN_WIDTH ||
        parameters->height != GXM_SCREEN_HEIGHT || parameters->format != FNA3D_COLOR ||
        parameters->samples != 0 || parameters->depth != d->backbuffer_depth_format) {
        FAIL_TO(-ENOTSUP);
    }
}

void FNA3D_GetMaxTextureSlots(FNA3D_Device *d, int32_t *textures, int32_t *vertex_textures)
{
    (void)d;
    if (textures) *textures = 16;
    if (vertex_textures) *vertex_textures = 0;
}

int32_t FNA3D_GetMaxMultiSampleCount(FNA3D_Device *d, int32_t format, int32_t preferred)
{
    (void)d;
    (void)format;
    (void)preferred;
    return 0;
}

uint8_t FNA3D_SupportsDXT1(FNA3D_Device *d) { (void)d; return 0; }
uint8_t FNA3D_SupportsS3TC(FNA3D_Device *d) { (void)d; return 0; }
uint8_t FNA3D_SupportsBC7(FNA3D_Device *d) { (void)d; return 0; }
uint8_t FNA3D_SupportsHardwareInstancing(FNA3D_Device *d) { (void)d; return 0; }
uint8_t FNA3D_SupportsSRGBRenderTargets(FNA3D_Device *d) { (void)d; return 0; }
uint32_t FNA3D_LinkedVersion(void) { return 0; }
void FNA3D_HookLogFunctions(void *info, void *warn, void *error)
{
    (void)info;
    (void)warn;
    (void)error;
}
void FNA3D_SetStringMarker(FNA3D_Device *d, const char *text) { (void)d; (void)text; }
void FNA3D_SetTextureName(FNA3D_Device *d, FNA3D_Texture *texture, const char *text)
{
    (void)d;
    (void)texture;
    (void)text;
}

static FNA3D_Renderbuffer *make_renderbuffer(FNA3D_Device *d, bool depth, int32_t format)
{
    FNA3D_Renderbuffer *rb = calloc(1, sizeof(*rb));
    if (!rb) { FAIL_TO(-ENOMEM); return NULL; }
    rb->depth = depth;
    rb->format = format;
    rb->next = d->renderbuffers;
    d->renderbuffers = rb;
    return rb;
}

FNA3D_Renderbuffer *FNA3D_GenDepthStencilRenderbuffer(FNA3D_Device *d, int32_t width, int32_t height,
                                                      int32_t format, int32_t samples)
{
    if (d->error) return NULL;
    if (width <= 0 || height <= 0 || samples != 0 || format < 1 || format > 3) {
        FAIL_TO(-ENOTSUP);
        return NULL;
    }
    FNA3D_Renderbuffer *rb = make_renderbuffer(d, true, format);
    if (!rb) return NULL;
    FAIL_TO(d->error = gxm_depth_stencil_create(&rb->surface, (unsigned)width, (unsigned)height, format));
    if (d->error) {
        d->renderbuffers = rb->next;
        free(rb);
        return NULL;
    }
    return rb;
}

FNA3D_Renderbuffer *FNA3D_GenColorRenderbuffer(FNA3D_Device *d, int32_t width, int32_t height,
                                               int32_t format, int32_t samples, FNA3D_Texture *texture)
{
    if (d->error) return NULL;
    if (width <= 0 || height <= 0 || format != FNA3D_COLOR || samples != 0 || !texture) {
        FAIL_TO(-ENOTSUP);
        return NULL;
    }
    FNA3D_Renderbuffer *rb = make_renderbuffer(d, false, format);
    if (rb) rb->color = texture;
    return rb;
}

void FNA3D_AddDisposeRenderbuffer(FNA3D_Device *d, FNA3D_Renderbuffer *rb)
{
    if (!rb) return;
    FNA3D_Renderbuffer **link = &d->renderbuffers;
    while (*link && *link != rb) link = &(*link)->next;
    if (!*link) return;
    if ((d->bound_depth == rb || (rb->depth && gxm_depth_stencil_in_use(d->graphics, rb->surface))) &&
        !end(d)) return;
    if (d->bound_depth == rb) {
        d->bound_depth = NULL;
        d->depth = d->target ? NULL : d->screen_depth;
    }
    *link = rb->next;
    if (rb->depth) gxm_depth_stencil_destroy(d->graphics, rb->surface);
    free(rb);
}

static int translate_blend_func(int32_t fn)
{
    switch (fn) {
    case 0: return SCE_GXM_BLEND_FUNC_ADD;
    case 1: return SCE_GXM_BLEND_FUNC_SUBTRACT;
    case 2: return SCE_GXM_BLEND_FUNC_REVERSE_SUBTRACT;
    case 3: return SCE_GXM_BLEND_FUNC_MAX;
    case 4: return SCE_GXM_BLEND_FUNC_MIN;
    default: return -1;
    }
}

static int translate_blend_factor(int32_t factor)
{
    switch (factor) {
    case 0: return SCE_GXM_BLEND_FACTOR_ONE;
    case 1: return SCE_GXM_BLEND_FACTOR_ZERO;
    case 2: return SCE_GXM_BLEND_FACTOR_SRC_COLOR;
    case 3: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 4: return SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
    case 5: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 6: return SCE_GXM_BLEND_FACTOR_DST_COLOR;
    case 7: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case 8: return SCE_GXM_BLEND_FACTOR_DST_ALPHA;
    case 9: return SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case 12: return SCE_GXM_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    default: return -1;
    }
}

void FNA3D_SetBlendState(FNA3D_Device *d, const FNA3D_BlendState *s)
{
    if (d->error) return;
    if (!s) { FAIL_TO(-EINVAL); return; }
    int cfn = translate_blend_func(s->color_function);
    int afn = translate_blend_func(s->alpha_function);
    int csrc = translate_blend_factor(s->color_source);
    int cdst = translate_blend_factor(s->color_dest);
    int asrc = translate_blend_factor(s->alpha_source);
    int adst = translate_blend_factor(s->alpha_dest);
    if (cfn < 0 || afn < 0 || csrc < 0 || cdst < 0 || asrc < 0 || adst < 0 ||
        (s->write_mask[0] & ~15) != 0) {
        sceClibPrintf("GXM SetBlendState unsupported csrc=%d cdst=%d cfn=%d asrc=%d adst=%d afn=%d mask=%d\n",
                      s->color_source, s->color_dest, s->color_function,
                      s->alpha_source, s->alpha_dest, s->alpha_function, s->write_mask[0]);
        FAIL_TO(-ENOTSUP);
        return;
    }
    uint8_t mask = 0;
    if (s->write_mask[0] & 1) mask |= SCE_GXM_COLOR_MASK_R;
    if (s->write_mask[0] & 2) mask |= SCE_GXM_COLOR_MASK_G;
    if (s->write_mask[0] & 4) mask |= SCE_GXM_COLOR_MASK_B;
    if (s->write_mask[0] & 8) mask |= SCE_GXM_COLOR_MASK_A;
    d->blend = (GxmBlendDesc){
        .color_mask = mask,
        .color_func = (uint8_t)cfn, .alpha_func = (uint8_t)afn,
        .color_src = (uint8_t)csrc, .color_dst = (uint8_t)cdst,
        .alpha_src = (uint8_t)asrc, .alpha_dst = (uint8_t)adst,
    };
}

uint8_t FNA3D_SupportsNoOverwrite(FNA3D_Device *d) { (void)d; return 1; }

static void mark_read(BufferStorage *b, uint64_t frame, unsigned start, unsigned end)
{
    if (b->last_draw != frame || start < b->read_begin) b->read_begin = start;
    if (b->last_draw != frame || end > b->read_end) b->read_end = end;
    b->last_draw = frame;
}

void FNA3D_DrawIndexedPrimitives(FNA3D_Device *d, int32_t primitive, int32_t base_vertex,
                                 int32_t first_vertex, int32_t vertices, int32_t start_index,
                                 int32_t triangles, FNA3D_Buffer *indices, int32_t index_size)
{
    if (d->error || !triangles) return;
    int64_t offset = (int64_t)d->vertex_offset + base_vertex;
    if (primitive != 0 || index_size != 0 || !indices || !indices->index || !d->vertices ||
        offset < 0 || first_vertex < 0 || vertices <= 0 || start_index < 0 || triangles < 0 ||
        (offset + first_vertex + vertices) * 24 > d->vertices->size ||
        ((int64_t)start_index + (int64_t)triangles * 3) * 2 > indices->size) {
        FAIL_TO(-EINVAL);
        return;
    }
    if (!begin(d)) return;
    BufferStorage *vertex = d->vertices->storage;
    BufferStorage *index = indices->storage;
    FAIL_TO(d->error = gxm_draw_packed_indexed(d->graphics, d->sampled[0], vertex->gpu, offset * 24,
                                       index->gpu, (unsigned)start_index * 2, (unsigned)triangles * 3,
                                       d->has_effect ? d->effect_color : NULL,
                                       d->has_transform ? d->effect_transform : NULL, &d->blend));
    if (!d->error) {
        mark_read(vertex, d->frame, (offset + first_vertex) * 24, (offset + first_vertex + vertices) * 24);
        mark_read(index, d->frame, (unsigned)start_index * 2, ((unsigned)start_index + (unsigned)triangles * 3) * 2);
    }
}

static int64_t primitive_vertices(int32_t primitive, int32_t count)
{
    switch (primitive) {
    case 0: return (int64_t)count * 3;
    case 1: return (int64_t)count + 2;
    case 2: return (int64_t)count * 2;
    case 4: return count;
    default: return -1;
    }
}

void FNA3D_DrawPrimitives(FNA3D_Device *d, int32_t primitive, int32_t vertex_start, int32_t primitives)
{
    if (d->error || !primitives) return;
    int64_t needed = primitive_vertices(primitive, primitives);
    int64_t offset = (int64_t)d->vertex_offset + vertex_start;
    if (needed < 0 || !d->vertices || offset < 0 || vertex_start < 0 || primitives < 0 ||
        (offset + needed) * 24 > d->vertices->size) {
        FAIL_TO(-EINVAL);
        return;
    }
    if (!begin(d)) return;
    BufferStorage *vertex = d->vertices->storage;
    FAIL_TO(d->error = gxm_draw_packed(d->graphics, d->sampled[0], vertex->gpu, (unsigned)(offset * 24),
                               primitive, (unsigned)offset, (unsigned)primitives,
                               d->has_effect ? d->effect_color : NULL,
                               d->has_transform ? d->effect_transform : NULL, &d->blend));
    if (!d->error) mark_read(vertex, d->frame, (unsigned)(offset * 24), (unsigned)((offset + needed) * 24));
}

void FNA3D_DrawInstancedPrimitives(FNA3D_Device *d, int32_t primitive, int32_t base_vertex,
                                   int32_t first_vertex, int32_t vertices, int32_t start_index,
                                   int32_t primitives, int32_t instances, FNA3D_Buffer *indices,
                                   int32_t index_size)
{
    (void)primitive;
    (void)base_vertex;
    (void)first_vertex;
    (void)vertices;
    (void)start_index;
    (void)primitives;
    (void)instances;
    (void)indices;
    (void)index_size;
    /* FNA3D_SupportsHardwareInstancing reports 0, so managed code refuses first. */
    if (!d->error) FAIL_TO(-ENOTSUP);
}

void gxm_fna_draw_sprites(FNA3D_Device *d, FNA3D_Texture *texture,
                          const GxmSprite *sprites, unsigned count, GxmBlend blend)
{
    if (begin(d)) FAIL_TO(d->error = gxm_draw(d->graphics, texture, sprites, count, blend));
}

int gxm_fna_error(const FNA3D_Device *d) { return d->error; }

#ifdef TERRARIA_GXM_XNA_EFFECT
void gxm_fna_store_effect(FNA3D_Device *d, const float *color, int error)
{
    if (d->error) return;
    FAIL_TO(d->error = error);
    d->has_effect = color != NULL;
    if (color) memcpy(d->effect_color, color, sizeof(d->effect_color));
}

void gxm_fna_clear_effect(FNA3D_Device *d)
{
    d->has_effect = false;
    d->has_transform = false;
}

int gxm_fna_store_sprite_transform(FNA3D_Device *d, const float rows[16])
{
    /* The SDK's packed program consumes XY and supplies Z=0. Accept the
     * planar affine SpriteBatch projection, with depth disabled on this device. */
    if (rows[2] || rows[6] || rows[8] || rows[9] || rows[11] ||
        rows[12] || rows[13] || rows[14] || rows[15] != 1) return -ENOTSUP;
    if (d->error) return d->error;
    // DX9 c0..c3 contain rows. The native WVP input is column-major.
    for (unsigned row = 0; row < 4; ++row) {
        for (unsigned column = 0; column < 4; ++column) {
            d->effect_transform[4 * column + row] = rows[4 * row + column];
        }
    }
    d->has_transform = true;
    return 0;
}
#endif

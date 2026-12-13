#include "fna3d.h"

#include <errno.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(FNA3D_PresentationParameters) == 40, "FNA3D ARM presentation layout");
_Static_assert(offsetof(FNA3D_PresentationParameters, depth) == 24, "FNA3D ARM depth offset");
_Static_assert(sizeof(FNA3D_RenderTargetBinding) == 28, "FNA3D ARM render target layout");
_Static_assert(offsetof(FNA3D_RenderTargetBinding, texture) == 20, "FNA3D ARM texture offset");
_Static_assert(sizeof(FNA3D_VertexBufferBinding) == 24, "FNA3D ARM vertex binding layout");
_Static_assert(sizeof(FNA3D_BlendState) == 48, "FNA3D ARM blend state layout");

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

struct FNA3D_Device {
    GxmDevice *graphics;
    FNA3D_Texture *target;
    int error;
    bool scene;
    uint64_t frame;
    FNA3D_Buffer *buffers, *vertices;
    BufferStorage *retired;
    int32_t vertex_offset;
    FNA3D_Texture *sampled;
    GxmBlend blend;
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
        d->error = gxm_begin(d->graphics, d->target);
        d->scene = d->error == 0;
    }
    return d->scene;
}

static bool end(FNA3D_Device *d)
{
    if (d->error) return false;
    if (d->scene) {
        d->error = gxm_end(d->graphics);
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
        p->format != FNA3D_COLOR || p->depth != FNA3D_DEPTH_NONE || p->samples != 0) return NULL;
    FNA3D_Device *d = calloc(1, sizeof(*d));
    if (d) d->frame = 1;
    if (d && gxm_create(&d->graphics) < 0) {
        free(d);
        return NULL;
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
    gxm_destroy(d->graphics);
    free(d);
}

FNA3D_Texture *FNA3D_CreateTexture2D(FNA3D_Device *d, int32_t format, int32_t w,
                                    int32_t h, int32_t levels, uint8_t target)
{
    if (d->error) return NULL;
    if (format != FNA3D_COLOR || levels != 1 || w <= 0 || h <= 0) {
        d->error = -ENOTSUP;
        return NULL;
    }
    FNA3D_Texture *texture = NULL;
    d->error = gxm_create_texture(&texture, w, h, NULL, target != 0);
    return texture;
}

void FNA3D_SetTextureData2D(FNA3D_Device *d, FNA3D_Texture *texture, int32_t x,
                            int32_t y, int32_t w, int32_t h, int32_t level,
                            const void *data, int32_t length)
{
    if (d->error) return;
    if (level != 0 || x < 0 || y < 0 || w <= 0 || h <= 0 || length < 0) {
        d->error = -EINVAL;
        return;
    }
    d->error = gxm_upload_texture(d->graphics, texture, x, y, w, h, data, length);
}

void FNA3D_AddDisposeTexture(FNA3D_Device *d, FNA3D_Texture *texture)
{
    if (!texture) return;
    if (d->sampled == texture) d->sampled = NULL;
    if (d->scene && gxm_end(d->graphics) == 0) d->scene = false;
    if (d->target == texture) d->target = NULL;
    gxm_destroy_texture(d->graphics, texture);
}

void FNA3D_SetRenderTargets(FNA3D_Device *d, const FNA3D_RenderTargetBinding *targets,
                            int32_t count, void *depth_buffer, int32_t depth_format, uint8_t preserve)
{
    (void)preserve; /* GXM stores the single color buffer after every scene. */
    if (d->error) return;
    if (depth_buffer || depth_format != FNA3D_DEPTH_NONE || count < 0 || count > 1 ||
        (count && (!targets || targets->type || targets->levels != 1 || targets->samples ||
                   !targets->texture || targets->color_buffer))) {
        d->error = -ENOTSUP;
        return;
    }
    FNA3D_Texture *target = count ? targets->texture : NULL;
    if (target != d->target && end(d)) d->target = target;
}

void FNA3D_Clear(FNA3D_Device *d, int32_t options, const float color[4], float depth, int32_t stencil)
{
    (void)depth;
    (void)stencil;
    if (d->error || !options) return;
    if (options != FNA3D_CLEAR_TARGET) { d->error = -ENOTSUP; return; }
    if (begin(d)) d->error = gxm_clear_color(d->graphics, color);
}

void FNA3D_SwapBuffers(FNA3D_Device *d, const void *source, const void *destination, void *window)
{
    (void)window;
    if (d->error) return;
    if (source || destination || d->target) { d->error = -ENOTSUP; return; }
    if (end(d)) d->error = gxm_present(d->graphics);
    if (!d->error) {
        ++d->frame;
        free_storage(d->retired);
        d->retired = NULL;
    }
}

static BufferStorage *make_storage(FNA3D_Device *d, unsigned size)
{
    BufferStorage *storage = calloc(1, sizeof(*storage));
    if (!storage) { d->error = -ENOMEM; return NULL; }
    d->error = gxm_buffer_create(&storage->gpu, size);
    if (d->error) { free(storage); return NULL; }
    return storage;
}

static FNA3D_Buffer *make_buffer(FNA3D_Device *d, int32_t size, bool index)
{
    if (d->error) return NULL;
    if (size <= 0) { d->error = -EINVAL; return NULL; }
    FNA3D_Buffer *buffer = calloc(1, sizeof(*buffer));
    if (!buffer) { d->error = -ENOMEM; return NULL; }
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
        d->error = -EINVAL;
        return;
    }
    uint64_t write_end = (uint64_t)offset + (uint64_t)(count - 1) * stride + size;
    if (write_end > b->size) { d->error = -EINVAL; return; }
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
        d->error = -ENOTSUP;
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
    if (fields != 7) { d->error = -ENOTSUP; return; }
    d->vertex_offset = bindings->vertex_offset;
    d->vertices = bindings->buffer;
}

void FNA3D_VerifySampler(FNA3D_Device *d, int32_t slot, FNA3D_Texture *texture, const void *sampler)
{
    (void)sampler; /* This first path uses the native texture's default sampler. */
    if (d->error) return;
    if (slot == 0) d->sampled = texture;
    else if (texture) d->error = -ENOTSUP;
}

void FNA3D_SetBlendState(FNA3D_Device *d, const FNA3D_BlendState *s)
{
    enum { ONE = 0, ZERO = 1, SOURCE_ALPHA = 4, INVERSE_SOURCE_ALPHA = 5, ADD = 0, ALL_CHANNELS = 15 };
    if (d->error) return;
    if (!s || s->write_mask[0] != ALL_CHANNELS || s->color_function != ADD || s->alpha_function != ADD ||
        s->color_source != s->alpha_source || s->color_dest != s->alpha_dest) {
        d->error = -ENOTSUP;
        return;
    }
    if (s->color_source == ONE && s->color_dest == ZERO) d->blend = GXM_BLEND_OPAQUE;
    else if (s->color_source == ONE && s->color_dest == INVERSE_SOURCE_ALPHA) d->blend = GXM_BLEND_PREMULTIPLIED;
    else if (s->color_source == SOURCE_ALPHA && s->color_dest == INVERSE_SOURCE_ALPHA) d->blend = GXM_BLEND_NONPREMULTIPLIED;
    else if (s->color_source == SOURCE_ALPHA && s->color_dest == ONE) d->blend = GXM_BLEND_ADDITIVE;
    else d->error = -ENOTSUP;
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
        d->error = -EINVAL;
        return;
    }
    if (!begin(d)) return;
    BufferStorage *vertex = d->vertices->storage;
    BufferStorage *index = indices->storage;
    d->error = gxm_draw_packed_indexed(d->graphics, d->sampled, vertex->gpu, offset * 24,
                                       index->gpu, (unsigned)start_index * 2, (unsigned)triangles * 3,
                                       d->has_effect ? d->effect_color : NULL,
                                       d->has_transform ? d->effect_transform : NULL, d->blend);
    if (!d->error) {
        mark_read(vertex, d->frame, (offset + first_vertex) * 24, (offset + first_vertex + vertices) * 24);
        mark_read(index, d->frame, (unsigned)start_index * 2, ((unsigned)start_index + (unsigned)triangles * 3) * 2);
    }
}

void gxm_fna_draw_sprites(FNA3D_Device *d, const FNA3D_Texture *texture,
                          const GxmSprite *sprites, unsigned count, GxmBlend blend)
{
    if (begin(d)) d->error = gxm_draw(d->graphics, texture, sprites, count, blend);
}

int gxm_fna_error(const FNA3D_Device *d) { return d->error; }

#ifdef TERRARIA_GXM_XNA_EFFECT
void gxm_fna_store_effect(FNA3D_Device *d, const float *color, int error)
{
    if (d->error) return;
    d->error = error;
    d->has_effect = color != NULL;
    if (color) memcpy(d->effect_color, color, sizeof(d->effect_color));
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

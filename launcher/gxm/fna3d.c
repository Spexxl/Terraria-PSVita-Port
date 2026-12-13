#include "fna3d.h"

#include <errno.h>
#include <stddef.h>
#include <stdlib.h>

_Static_assert(sizeof(FNA3D_PresentationParameters) == 40, "FNA3D ARM presentation layout");
_Static_assert(offsetof(FNA3D_PresentationParameters, depth) == 24, "FNA3D ARM depth offset");
_Static_assert(sizeof(FNA3D_RenderTargetBinding) == 28, "FNA3D ARM render target layout");
_Static_assert(offsetof(FNA3D_RenderTargetBinding, texture) == 20, "FNA3D ARM texture offset");

struct FNA3D_Device {
    GxmDevice *graphics;
    FNA3D_Texture *target;
    int error;
    bool scene;
};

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
    if (d && gxm_create(&d->graphics) < 0) {
        free(d);
        return NULL;
    }
    return d;
}

void FNA3D_DestroyDevice(FNA3D_Device *d)
{
    if (!d) return;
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
}

void gxm_fna_draw_sprites(FNA3D_Device *d, const FNA3D_Texture *texture,
                          const GxmSprite *sprites, unsigned count, GxmBlend blend)
{
    if (begin(d)) d->error = gxm_draw(d->graphics, texture, sprites, count, blend);
}

int gxm_fna_error(const FNA3D_Device *d) { return d->error; }

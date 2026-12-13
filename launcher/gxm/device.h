#ifndef PORT_GXM_DEVICE_H
#define PORT_GXM_DEVICE_H

#include <stdbool.h>
#include <stdint.h>

enum { GXM_SCREEN_WIDTH = 960, GXM_SCREEN_HEIGHT = 544 };

typedef struct GxmDevice GxmDevice;
typedef struct GxmTexture GxmTexture;
typedef struct GxmBuffer GxmBuffer;

typedef enum {
    GXM_BLEND_OPAQUE,
    GXM_BLEND_STRAIGHT,
    GXM_BLEND_PREMULTIPLIED,
    GXM_BLEND_NONPREMULTIPLIED,
    GXM_BLEND_ADDITIVE,
    GXM_BLEND_COUNT,
} GxmBlend;

typedef struct {
    float x, y, width, height;
    float u0, v0, u1, v1;
    float r, g, b, a;
} GxmSprite;

int gxm_create(GxmDevice **device);
void gxm_destroy(GxmDevice *device);
int gxm_create_texture(GxmTexture **texture, unsigned width, unsigned height,
                       const uint8_t *rgba, bool target);
int gxm_upload_texture(GxmDevice *device, GxmTexture *texture, unsigned x, unsigned y,
                       unsigned width, unsigned height, const void *rgba, unsigned length);
void gxm_destroy_texture(GxmDevice *device, GxmTexture *texture);
int gxm_begin(GxmDevice *device, GxmTexture *target);
int gxm_clear_color(GxmDevice *device, const float rgba[4]);
int gxm_draw(GxmDevice *device, const GxmTexture *texture, const GxmSprite *sprites,
             unsigned count, GxmBlend blend);
int gxm_end(GxmDevice *device);
int gxm_present(GxmDevice *device);
void gxm_wait_idle(GxmDevice *device);
int gxm_buffer_create(GxmBuffer **buffer, unsigned size);
void gxm_buffer_destroy(GxmBuffer *buffer);
void *gxm_buffer_data(GxmBuffer *buffer);
int gxm_draw_packed_indexed(GxmDevice *device, const GxmTexture *texture,
                            GxmBuffer *vertices, unsigned vertex_offset,
                            GxmBuffer *indices, unsigned index_offset, unsigned count,
                            const float *effect_color, const float *effect_transform, GxmBlend blend);

#endif

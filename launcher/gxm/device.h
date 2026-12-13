#ifndef PORT_GXM_DEVICE_H
#define PORT_GXM_DEVICE_H

#include <stdbool.h>
#include <stdint.h>

enum { GXM_SCREEN_WIDTH = 960, GXM_SCREEN_HEIGHT = 544 };

typedef struct GxmDevice GxmDevice;
typedef struct GxmTexture GxmTexture;
typedef struct GxmBuffer GxmBuffer;
typedef struct GxmDepthStencil GxmDepthStencil;

/* FNA/XNA-ordered state values, translated to SceGxm enums in device.c. */
typedef struct {
    int depth_enable, depth_write_enable, depth_function;
    int stencil_enable, stencil_mask, stencil_write_mask, two_sided;
    int stencil_fail, stencil_depth_fail, stencil_pass, stencil_function;
    int ccw_stencil_fail, ccw_stencil_depth_fail, ccw_stencil_pass, ccw_stencil_function;
    int reference_stencil;
} GxmDepthStencilState;

typedef struct {
    int fill_mode, cull_mode;
    float depth_bias, slope_scale_depth_bias;
    int scissor_enable, multi_sample_aa;
} GxmRasterizerState;

typedef enum {
    GXM_BLEND_OPAQUE,
    GXM_BLEND_STRAIGHT,
    GXM_BLEND_PREMULTIPLIED,
    GXM_BLEND_NONPREMULTIPLIED,
    GXM_BLEND_ADDITIVE,
    GXM_BLEND_COUNT,
} GxmBlend;

typedef struct {
    uint8_t color_mask;
    uint8_t color_func, alpha_func;
    uint8_t color_src, color_dst;
    uint8_t alpha_src, alpha_dst;
} GxmBlendDesc;

typedef struct {
    float x, y, width, height;
    float u0, v0, u1, v1;
    float r, g, b, a;
} GxmSprite;

int gxm_create(GxmDevice **device);
void gxm_destroy(GxmDevice *device);
int gxm_create_texture(GxmTexture **texture, unsigned width, unsigned height,
                       const uint8_t *rgba, bool target, int format);
int gxm_upload_texture(GxmDevice *device, GxmTexture *texture, unsigned x, unsigned y,
                       unsigned width, unsigned height, const void *rgba, unsigned length);
void gxm_texture_size(const GxmTexture *texture, unsigned *width, unsigned *height);
bool gxm_texture_in_use(const GxmDevice *device, const GxmTexture *texture);
void gxm_destroy_texture(GxmDevice *device, GxmTexture *texture);
int gxm_depth_stencil_create(GxmDepthStencil **depth, unsigned width, unsigned height, int format);
bool gxm_depth_stencil_in_use(const GxmDevice *device, const GxmDepthStencil *depth);
void gxm_depth_stencil_destroy(GxmDevice *device, GxmDepthStencil *depth);
int gxm_depth_stencil_format(const GxmDepthStencil *depth);
int gxm_depth_stencil_clear(GxmDevice *device, GxmDepthStencil *depth, float value, bool stencil);
int gxm_texture_set_sampler(GxmTexture *texture, int filter, int address_u, int address_v,
                            int address_w, float lod_bias, int max_anisotropy, int max_mip_level);
int gxm_set_viewport(GxmDevice *device, float x, float y, float width, float height,
                     float min_depth, float max_depth);
int gxm_set_scissor_rect(GxmDevice *device, int x, int y, int width, int height);
int gxm_set_rasterizer_state(GxmDevice *device, const GxmRasterizerState *state);
int gxm_set_depth_stencil_state(GxmDevice *device, const GxmDepthStencilState *state);
int gxm_set_reference_stencil(GxmDevice *device, int reference);
int gxm_reference_stencil(GxmDevice *device);
int gxm_begin(GxmDevice *device, GxmTexture *target, GxmDepthStencil *depth);
int gxm_clear_color(GxmDevice *device, const float rgba[4]);
int gxm_draw(GxmDevice *device, GxmTexture *texture, const GxmSprite *sprites,
             unsigned count, GxmBlend blend);
int gxm_end(GxmDevice *device);
int gxm_present(GxmDevice *device);
void gxm_wait_idle(GxmDevice *device);
int gxm_buffer_create(GxmBuffer **buffer, unsigned size);
void gxm_buffer_destroy(GxmBuffer *buffer);
void *gxm_buffer_data(GxmBuffer *buffer);
int gxm_draw_packed_indexed(GxmDevice *device, GxmTexture *texture,
                            GxmBuffer *vertices, unsigned vertex_offset,
                            GxmBuffer *indices, unsigned index_offset, unsigned count,
                            const float *effect_color, const float *effect_transform,
                            const GxmBlendDesc *blend);
int gxm_draw_packed(GxmDevice *device, GxmTexture *texture,
                    GxmBuffer *vertices, unsigned vertex_offset, int primitive,
                    unsigned first_vertex, unsigned primitive_count,
                    const float *effect_color, const float *effect_transform,
                    const GxmBlendDesc *blend);

#endif

#ifndef PORT_GXM_FNA3D_H
#define PORT_GXM_FNA3D_H

#include "device.h"

/* Subset of the native layout consumed by FNA's Graphics/FNA3D.cs. */
typedef struct FNA3D_Device FNA3D_Device;
typedef GxmTexture FNA3D_Texture;
typedef struct {
    int32_t width, height, format, samples;
    void *window;
    uint8_t fullscreen;
    int32_t depth, interval, orientation, usage;
} FNA3D_PresentationParameters;
typedef struct {
    uint8_t type;
    int32_t width, height, levels, samples;
    FNA3D_Texture *texture;
    void *color_buffer;
} FNA3D_RenderTargetBinding;

enum { FNA3D_COLOR = 0, FNA3D_DEPTH_NONE = 0, FNA3D_CLEAR_TARGET = 1 };

uint32_t FNA3D_PrepareWindowAttributes(void);
void FNA3D_GetDrawableSize(void *window, int32_t *width, int32_t *height);
FNA3D_Device *FNA3D_CreateDevice(const FNA3D_PresentationParameters *parameters, uint8_t debug);
void FNA3D_DestroyDevice(FNA3D_Device *device);
FNA3D_Texture *FNA3D_CreateTexture2D(FNA3D_Device *device, int32_t format, int32_t width,
                                    int32_t height, int32_t levels, uint8_t render_target);
void FNA3D_SetTextureData2D(FNA3D_Device *device, FNA3D_Texture *texture, int32_t x,
                            int32_t y, int32_t width, int32_t height, int32_t level,
                            const void *data, int32_t length);
void FNA3D_AddDisposeTexture(FNA3D_Device *device, FNA3D_Texture *texture);
void FNA3D_SetRenderTargets(FNA3D_Device *device, const FNA3D_RenderTargetBinding *targets,
                            int32_t count, void *depth_buffer, int32_t depth_format, uint8_t preserve);
void FNA3D_Clear(FNA3D_Device *device, int32_t options, const float color[4], float depth, int32_t stencil);
void FNA3D_SwapBuffers(FNA3D_Device *device, const void *source, const void *destination, void *window);

/* Temporary draw entry used by the native smoke test while the FNA3D
 * vertex buffer and effect entry points are being implemented. */
void gxm_fna_draw_sprites(FNA3D_Device *device, const FNA3D_Texture *texture,
                          const GxmSprite *sprites, unsigned count, GxmBlend blend);
int gxm_fna_error(const FNA3D_Device *device);

#endif

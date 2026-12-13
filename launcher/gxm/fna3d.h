#ifndef PORT_GXM_FNA3D_H
#define PORT_GXM_FNA3D_H

#include "device.h"

/* Subset of the native layout consumed by FNA's Graphics/FNA3D.cs. */
typedef struct FNA3D_Device FNA3D_Device;
typedef struct FNA3D_Buffer FNA3D_Buffer;
typedef struct FNA3D_Effect FNA3D_Effect;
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

typedef struct { int32_t offset, format, usage, usage_index; } FNA3D_VertexElement;
typedef struct {
    int32_t stride, element_count;
    const FNA3D_VertexElement *elements;
} FNA3D_VertexDeclaration;
typedef struct {
    FNA3D_Buffer *buffer;
    FNA3D_VertexDeclaration declaration;
    int32_t vertex_offset, frequency;
} FNA3D_VertexBufferBinding;

typedef struct {
    int32_t color_source, color_dest, color_function;
    int32_t alpha_source, alpha_dest, alpha_function;
    int32_t write_mask[4];
    uint32_t constant;
    int32_t sample_mask;
} FNA3D_BlendState;

enum { FNA3D_COLOR = 0, FNA3D_DEPTH_NONE = 0, FNA3D_CLEAR_TARGET = 1 };
enum { FNA3D_SETDATA_DISCARD = 1 };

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
FNA3D_Buffer *FNA3D_GenVertexBuffer(FNA3D_Device *, uint8_t, int32_t, int32_t);
FNA3D_Buffer *FNA3D_GenIndexBuffer(FNA3D_Device *, uint8_t, int32_t, int32_t);
void FNA3D_SetVertexBufferData(FNA3D_Device *, FNA3D_Buffer *, int32_t, const void *, int32_t, int32_t, int32_t, int32_t);
void FNA3D_SetIndexBufferData(FNA3D_Device *, FNA3D_Buffer *, int32_t, const void *, int32_t, int32_t);
void FNA3D_AddDisposeVertexBuffer(FNA3D_Device *, FNA3D_Buffer *);
void FNA3D_AddDisposeIndexBuffer(FNA3D_Device *, FNA3D_Buffer *);
void FNA3D_ApplyVertexBufferBindings(FNA3D_Device *, const FNA3D_VertexBufferBinding *, int32_t, uint8_t, int32_t);
void FNA3D_VerifySampler(FNA3D_Device *, int32_t, FNA3D_Texture *, const void *);
void FNA3D_SetBlendState(FNA3D_Device *, const FNA3D_BlendState *);
uint8_t FNA3D_SupportsNoOverwrite(FNA3D_Device *);
void FNA3D_DrawIndexedPrimitives(FNA3D_Device *, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, FNA3D_Buffer *, int32_t);

/* Native fixture helper for testing blend and render target behavior. */
void gxm_fna_draw_sprites(FNA3D_Device *device, const FNA3D_Texture *texture,
                          const GxmSprite *sprites, unsigned count, GxmBlend blend);
int gxm_fna_error(const FNA3D_Device *device);

#ifdef TERRARIA_GXM_XNA_EFFECT
void FNA3D_CreateEffect(FNA3D_Device *, const unsigned char *, uint32_t, FNA3D_Effect **, void **);
void FNA3D_SetEffectTechnique(FNA3D_Device *, FNA3D_Effect *, const void *);
void FNA3D_ApplyEffect(FNA3D_Device *, FNA3D_Effect *, uint32_t, void *);
void FNA3D_AddDisposeEffect(FNA3D_Device *, FNA3D_Effect *);
void gxm_fna_store_effect(FNA3D_Device *, const float *color, int error);
int gxm_fna_store_sprite_transform(FNA3D_Device *, const float rows[16]);
#endif

#endif

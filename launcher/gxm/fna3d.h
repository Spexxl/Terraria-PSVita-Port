#ifndef PORT_GXM_FNA3D_H
#define PORT_GXM_FNA3D_H

#include "device.h"

/* Subset of the native layout consumed by FNA's Graphics/FNA3D.cs. */
typedef struct FNA3D_Device FNA3D_Device;
typedef struct FNA3D_Buffer FNA3D_Buffer;
typedef struct FNA3D_Effect FNA3D_Effect;
typedef struct FNA3D_Renderbuffer FNA3D_Renderbuffer;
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

typedef struct { int32_t x, y, width, height; float min_depth, max_depth; } FNA3D_Viewport;
typedef struct { int32_t x, y, width, height; } FNA3D_Rectangle;

typedef struct {
    uint8_t depth_enable, depth_write_enable;
    int32_t depth_function;
    uint8_t stencil_enable;
    int32_t stencil_mask, stencil_write_mask;
    uint8_t two_sided;
    int32_t stencil_fail, stencil_depth_fail, stencil_pass, stencil_function;
    int32_t ccw_stencil_fail, ccw_stencil_depth_fail, ccw_stencil_pass, ccw_stencil_function;
    int32_t reference_stencil;
} FNA3D_DepthStencilState;

typedef struct {
    int32_t fill_mode, cull_mode;
    float depth_bias, slope_scale_depth_bias;
    uint8_t scissor_enable, multi_sample_aa;
} FNA3D_RasterizerState;

typedef struct {
    int32_t filter, address_u, address_v, address_w;
    float mip_bias;
    int32_t max_anisotropy, max_mip_level;
} FNA3D_SamplerState;

enum { FNA3D_COLOR = 0, FNA3D_DXT1 = 4, FNA3D_DXT3 = 5, FNA3D_DXT5 = 6 };
enum { FNA3D_DEPTH_NONE = 0, FNA3D_CLEAR_TARGET = 1 };
enum { FNA3D_CLEAR_DEPTH = 2, FNA3D_CLEAR_STENCIL = 4 };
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
void FNA3D_VerifySampler(FNA3D_Device *, int32_t, FNA3D_Texture *, const FNA3D_SamplerState *);
void FNA3D_VerifyVertexSampler(FNA3D_Device *, int32_t, FNA3D_Texture *, const FNA3D_SamplerState *);
void FNA3D_SetBlendState(FNA3D_Device *, const FNA3D_BlendState *);
uint8_t FNA3D_SupportsNoOverwrite(FNA3D_Device *);
void FNA3D_DrawIndexedPrimitives(FNA3D_Device *, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, FNA3D_Buffer *, int32_t);
void FNA3D_DrawPrimitives(FNA3D_Device *, int32_t, int32_t, int32_t);
void FNA3D_DrawInstancedPrimitives(FNA3D_Device *, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, FNA3D_Buffer *, int32_t);
void FNA3D_SetViewport(FNA3D_Device *, const FNA3D_Viewport *);
void FNA3D_SetScissorRect(FNA3D_Device *, const FNA3D_Rectangle *);
void FNA3D_ApplyRasterizerState(FNA3D_Device *, const FNA3D_RasterizerState *);
void FNA3D_SetDepthStencilState(FNA3D_Device *, const FNA3D_DepthStencilState *);
void FNA3D_GetBlendFactor(FNA3D_Device *, uint8_t *);
void FNA3D_SetBlendFactor(FNA3D_Device *, const uint8_t *);
int32_t FNA3D_GetMultiSampleMask(FNA3D_Device *);
void FNA3D_SetMultiSampleMask(FNA3D_Device *, int32_t);
int32_t FNA3D_GetReferenceStencil(FNA3D_Device *);
void FNA3D_SetReferenceStencil(FNA3D_Device *, int32_t);
void FNA3D_GetBackbufferSize(FNA3D_Device *, int32_t *, int32_t *);
int32_t FNA3D_GetBackbufferSurfaceFormat(FNA3D_Device *);
int32_t FNA3D_GetBackbufferDepthFormat(FNA3D_Device *);
int32_t FNA3D_GetBackbufferMultiSampleCount(FNA3D_Device *);
void FNA3D_ResetBackbuffer(FNA3D_Device *, const FNA3D_PresentationParameters *);
void FNA3D_ResolveTarget(FNA3D_Device *, const FNA3D_RenderTargetBinding *);
FNA3D_Renderbuffer *FNA3D_GenDepthStencilRenderbuffer(FNA3D_Device *, int32_t, int32_t, int32_t, int32_t);
FNA3D_Renderbuffer *FNA3D_GenColorRenderbuffer(FNA3D_Device *, int32_t, int32_t, int32_t, int32_t, FNA3D_Texture *);
void FNA3D_AddDisposeRenderbuffer(FNA3D_Device *, FNA3D_Renderbuffer *);
void FNA3D_GetVertexBufferData(FNA3D_Device *, FNA3D_Buffer *, int32_t, void *, int32_t, int32_t, int32_t);
void FNA3D_GetIndexBufferData(FNA3D_Device *, FNA3D_Buffer *, int32_t, void *, int32_t);
void FNA3D_GetMaxTextureSlots(FNA3D_Device *, int32_t *, int32_t *);
int32_t FNA3D_GetMaxMultiSampleCount(FNA3D_Device *, int32_t, int32_t);
uint8_t FNA3D_SupportsDXT1(FNA3D_Device *);
uint8_t FNA3D_SupportsS3TC(FNA3D_Device *);
uint8_t FNA3D_SupportsBC7(FNA3D_Device *);
uint8_t FNA3D_SupportsHardwareInstancing(FNA3D_Device *);
uint8_t FNA3D_SupportsSRGBRenderTargets(FNA3D_Device *);
uint32_t FNA3D_LinkedVersion(void);
void FNA3D_HookLogFunctions(void *, void *, void *);
void FNA3D_SetStringMarker(FNA3D_Device *, const char *);
void FNA3D_SetTextureName(FNA3D_Device *, FNA3D_Texture *, const char *);

/* Native fixture helper for testing blend and render target behavior. */
void gxm_fna_draw_sprites(FNA3D_Device *device, const FNA3D_Texture *texture,
                          const GxmSprite *sprites, unsigned count, GxmBlend blend);
int gxm_fna_error(const FNA3D_Device *device);

#ifdef TERRARIA_GXM_XNA_EFFECT
void FNA3D_CreateEffect(FNA3D_Device *, const unsigned char *, uint32_t, FNA3D_Effect **, void **);
void FNA3D_CloneEffect(FNA3D_Device *, FNA3D_Effect *, FNA3D_Effect **, void **);
void FNA3D_BeginPassRestore(FNA3D_Device *, FNA3D_Effect *, void *);
void FNA3D_EndPassRestore(FNA3D_Device *, FNA3D_Effect *);
void FNA3D_SetEffectTechnique(FNA3D_Device *, FNA3D_Effect *, const void *);
void FNA3D_ApplyEffect(FNA3D_Device *, FNA3D_Effect *, uint32_t, void *);
void FNA3D_AddDisposeEffect(FNA3D_Device *, FNA3D_Effect *);
void gxm_fna_store_effect(FNA3D_Device *, const float *color, int error);
void gxm_fna_clear_effect(FNA3D_Device *);
int gxm_fna_store_sprite_transform(FNA3D_Device *, const float rows[16]);
#endif

#endif

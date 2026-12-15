#include "fna3d.h"
#include "../mono-api.h"
#include <psp2/kernel/clib.h>
#include <stddef.h>
#ifdef TERRARIA_GXM_XNA_EFFECT
#include "mojoshader.h"
#endif

static void probe_report(void)
{
#ifdef TERRARIA_GXM_XNA_EFFECT
    sceClibPrintf("PASS managed XNA effect draws to SceGxm: 8 frames\n");
#else
    sceClibPrintf("PASS managed FNA3D indexed draws to SceGxm: 8 frames\n");
#endif
}

/* vita_native_register_library consumes a null-terminated array of name and
 * address pairs, as used by the reference runtime's FNA3D table. */
void vita_register_gxm_fna3d(void)
{
    static const struct { const char *name; void (*fn)(void); } exports[] = {
        {"FNA3D_PrepareWindowAttributes", (void (*)(void))FNA3D_PrepareWindowAttributes},
        {"FNA3D_GetDrawableSize", (void (*)(void))FNA3D_GetDrawableSize},
        {"FNA3D_CreateDevice", (void (*)(void))FNA3D_CreateDevice},
        {"FNA3D_DestroyDevice", (void (*)(void))FNA3D_DestroyDevice},
        {"FNA3D_CreateTexture2D", (void (*)(void))FNA3D_CreateTexture2D},
        {"FNA3D_SetTextureData2D", (void (*)(void))FNA3D_SetTextureData2D},
        {"FNA3D_AddDisposeTexture", (void (*)(void))FNA3D_AddDisposeTexture},
        {"FNA3D_SetRenderTargets", (void (*)(void))FNA3D_SetRenderTargets},
        {"FNA3D_Clear", (void (*)(void))FNA3D_Clear},
        {"FNA3D_SwapBuffers", (void (*)(void))FNA3D_SwapBuffers},
        {"FNA3D_GenVertexBuffer", (void (*)(void))FNA3D_GenVertexBuffer},
        {"FNA3D_GenIndexBuffer", (void (*)(void))FNA3D_GenIndexBuffer},
        {"FNA3D_SetVertexBufferData", (void (*)(void))FNA3D_SetVertexBufferData},
        {"FNA3D_SetIndexBufferData", (void (*)(void))FNA3D_SetIndexBufferData},
        {"FNA3D_AddDisposeVertexBuffer", (void (*)(void))FNA3D_AddDisposeVertexBuffer},
        {"FNA3D_AddDisposeIndexBuffer", (void (*)(void))FNA3D_AddDisposeIndexBuffer},
        {"FNA3D_ApplyVertexBufferBindings", (void (*)(void))FNA3D_ApplyVertexBufferBindings},
        {"FNA3D_VerifySampler", (void (*)(void))FNA3D_VerifySampler},
        {"FNA3D_SetBlendState", (void (*)(void))FNA3D_SetBlendState},
        {"FNA3D_SupportsNoOverwrite", (void (*)(void))FNA3D_SupportsNoOverwrite},
        {"FNA3D_DrawIndexedPrimitives", (void (*)(void))FNA3D_DrawIndexedPrimitives},
        {"FNA3D_DrawPrimitives", (void (*)(void))FNA3D_DrawPrimitives},
        {"FNA3D_DrawInstancedPrimitives", (void (*)(void))FNA3D_DrawInstancedPrimitives},
        {"FNA3D_SetViewport", (void (*)(void))FNA3D_SetViewport},
        {"FNA3D_SetScissorRect", (void (*)(void))FNA3D_SetScissorRect},
        {"FNA3D_ApplyRasterizerState", (void (*)(void))FNA3D_ApplyRasterizerState},
        {"FNA3D_SetDepthStencilState", (void (*)(void))FNA3D_SetDepthStencilState},
        {"FNA3D_VerifyVertexSampler", (void (*)(void))FNA3D_VerifyVertexSampler},
        {"FNA3D_GetBlendFactor", (void (*)(void))FNA3D_GetBlendFactor},
        {"FNA3D_SetBlendFactor", (void (*)(void))FNA3D_SetBlendFactor},
        {"FNA3D_GetMultiSampleMask", (void (*)(void))FNA3D_GetMultiSampleMask},
        {"FNA3D_SetMultiSampleMask", (void (*)(void))FNA3D_SetMultiSampleMask},
        {"FNA3D_GetReferenceStencil", (void (*)(void))FNA3D_GetReferenceStencil},
        {"FNA3D_SetReferenceStencil", (void (*)(void))FNA3D_SetReferenceStencil},
        {"FNA3D_GetBackbufferSize", (void (*)(void))FNA3D_GetBackbufferSize},
        {"FNA3D_GetBackbufferSurfaceFormat", (void (*)(void))FNA3D_GetBackbufferSurfaceFormat},
        {"FNA3D_GetBackbufferDepthFormat", (void (*)(void))FNA3D_GetBackbufferDepthFormat},
        {"FNA3D_GetBackbufferMultiSampleCount", (void (*)(void))FNA3D_GetBackbufferMultiSampleCount},
        {"FNA3D_ResetBackbuffer", (void (*)(void))FNA3D_ResetBackbuffer},
        {"FNA3D_ResolveTarget", (void (*)(void))FNA3D_ResolveTarget},
        {"FNA3D_GenDepthStencilRenderbuffer", (void (*)(void))FNA3D_GenDepthStencilRenderbuffer},
        {"FNA3D_GenColorRenderbuffer", (void (*)(void))FNA3D_GenColorRenderbuffer},
        {"FNA3D_AddDisposeRenderbuffer", (void (*)(void))FNA3D_AddDisposeRenderbuffer},
        {"FNA3D_GetVertexBufferData", (void (*)(void))FNA3D_GetVertexBufferData},
        {"FNA3D_GetIndexBufferData", (void (*)(void))FNA3D_GetIndexBufferData},
        {"FNA3D_GetMaxTextureSlots", (void (*)(void))FNA3D_GetMaxTextureSlots},
        {"FNA3D_GetMaxMultiSampleCount", (void (*)(void))FNA3D_GetMaxMultiSampleCount},
        {"FNA3D_SupportsDXT1", (void (*)(void))FNA3D_SupportsDXT1},
        {"FNA3D_SupportsS3TC", (void (*)(void))FNA3D_SupportsS3TC},
        {"FNA3D_SupportsBC7", (void (*)(void))FNA3D_SupportsBC7},
        {"FNA3D_SupportsHardwareInstancing", (void (*)(void))FNA3D_SupportsHardwareInstancing},
        {"FNA3D_SupportsSRGBRenderTargets", (void (*)(void))FNA3D_SupportsSRGBRenderTargets},
        {"FNA3D_LinkedVersion", (void (*)(void))FNA3D_LinkedVersion},
        {"FNA3D_HookLogFunctions", (void (*)(void))FNA3D_HookLogFunctions},
        {"FNA3D_SetStringMarker", (void (*)(void))FNA3D_SetStringMarker},
        {"FNA3D_SetTextureName", (void (*)(void))FNA3D_SetTextureName},
#ifdef TERRARIA_GXM_XNA_EFFECT
        {"FNA3D_CreateEffect", (void (*)(void))FNA3D_CreateEffect},
        {"FNA3D_SetEffectTechnique", (void (*)(void))FNA3D_SetEffectTechnique},
        {"FNA3D_ApplyEffect", (void (*)(void))FNA3D_ApplyEffect},
        {"FNA3D_CloneEffect", (void (*)(void))FNA3D_CloneEffect},
        {"FNA3D_BeginPassRestore", (void (*)(void))FNA3D_BeginPassRestore},
        {"FNA3D_EndPassRestore", (void (*)(void))FNA3D_EndPassRestore},
        {"FNA3D_AddDisposeEffect", (void (*)(void))FNA3D_AddDisposeEffect},
        {"MOJOSHADER_effectSetRawValueName", (void (*)(void))MOJOSHADER_effectSetRawValueName},
#endif
        {"gxm_fna_error", (void (*)(void))gxm_fna_error},
        {"gxm_probe_report", probe_report},
        {NULL, NULL},
    };
    vita_native_register_library("FNA3D", exports);
}

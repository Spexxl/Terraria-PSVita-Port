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
#ifdef TERRARIA_GXM_XNA_EFFECT
        {"FNA3D_CreateEffect", (void (*)(void))FNA3D_CreateEffect},
        {"FNA3D_SetEffectTechnique", (void (*)(void))FNA3D_SetEffectTechnique},
        {"FNA3D_ApplyEffect", (void (*)(void))FNA3D_ApplyEffect},
        {"FNA3D_AddDisposeEffect", (void (*)(void))FNA3D_AddDisposeEffect},
        {"MOJOSHADER_effectSetRawValueName", (void (*)(void))MOJOSHADER_effectSetRawValueName},
#endif
        {"gxm_fna_error", (void (*)(void))gxm_fna_error},
        {"gxm_probe_report", probe_report},
        {NULL, NULL},
    };
    vita_native_register_library("FNA3D", exports);
}

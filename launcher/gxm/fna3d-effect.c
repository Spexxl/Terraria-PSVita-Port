#include "fna3d.h"
#include "mojoshader.h"
#include <psp2/kernel/clib.h>

#include <errno.h>
#include <stdlib.h>
#include <string.h>

extern const unsigned char gxm_effect_dx9[];
extern const unsigned gxm_effect_dx9_size;
extern const unsigned char gxm_sprite_vertex_dx9[], gxm_sprite_fragment_dx9[];
extern const unsigned gxm_sprite_vertex_dx9_size, gxm_sprite_fragment_dx9_size;
extern const unsigned char gxm_effect_screen_default_dx9[], gxm_effect_pixel_default_dx9[];
extern const unsigned char gxm_effect_tile_default_dx9[];
extern const unsigned gxm_effect_screen_default_dx9_size, gxm_effect_pixel_default_dx9_size;
extern const unsigned gxm_effect_tile_default_dx9_size;

/* The Default fragment stages of SpriteEffect, ScreenShader, PixelShader and
 * TileShader are all texel * vertex color, which the packed pipeline already
 * computes; they need no effect fragment program. */
typedef enum { STAGE_UNSUPPORTED, STAGE_MONOFIX, STAGE_SPRITE_VERTEX, STAGE_SPRITE_FRAGMENT,
               STAGE_PASSTHROUGH } StageKind;

typedef struct {
    const MOJOSHADER_parseData *parsed;
    StageKind kind;
} Stage;

struct FNA3D_Effect {
    unsigned char *bytes;
    uint32_t size;
    MOJOSHADER_effect *effect;
    void *vertex, *fragment;
    float vertex_constants[256 * 4];
    float fragment_constants[224 * 4];
    int vertex_integers[16 * 4], fragment_integers[16 * 4];
    unsigned char vertex_booleans[16], fragment_booleans[16];
};

static void *MOJOSHADERCALL parse_stage(const void *context, const char *entry,
                                        const unsigned char *tokens, unsigned length,
                                        const MOJOSHADER_swizzle *swizzles, unsigned swizzle_count,
                                        const MOJOSHADER_samplerMap *samplers, unsigned sampler_count)
{
    (void)context;
    Stage *stage = malloc(sizeof(*stage));
    if (!stage) return NULL;
    /* The bytecode passthrough profile drops CTAB reflection. The HLSL
     * parser profile retains it and the preshader. Its text is never run. */
    stage->parsed = MOJOSHADER_parse(MOJOSHADER_PROFILE_HLSL, entry, tokens, length,
                                     swizzles, swizzle_count, samplers, sampler_count, NULL, NULL, NULL);
    stage->kind = STAGE_UNSUPPORTED;
    if (length == gxm_effect_dx9_size && !memcmp(tokens, gxm_effect_dx9, length)) stage->kind = STAGE_MONOFIX;
    else if (length == gxm_sprite_vertex_dx9_size && !memcmp(tokens, gxm_sprite_vertex_dx9, length)) stage->kind = STAGE_SPRITE_VERTEX;
    else if (length == gxm_sprite_fragment_dx9_size && !memcmp(tokens, gxm_sprite_fragment_dx9, length)) stage->kind = STAGE_SPRITE_FRAGMENT;
    else if (length == gxm_effect_screen_default_dx9_size && !memcmp(tokens, gxm_effect_screen_default_dx9, length)) stage->kind = STAGE_PASSTHROUGH;
    else if (length == gxm_effect_pixel_default_dx9_size && !memcmp(tokens, gxm_effect_pixel_default_dx9, length)) stage->kind = STAGE_PASSTHROUGH;
    else if (length == gxm_effect_tile_default_dx9_size && !memcmp(tokens, gxm_effect_tile_default_dx9, length)) stage->kind = STAGE_PASSTHROUGH;
    return stage;
}

static void MOJOSHADERCALL delete_stage(const void *context, void *handle)
{
    (void)context;
    Stage *stage = handle;
    if (!stage) return;
    MOJOSHADER_freeParseData(stage->parsed);
    free(stage);
}

static MOJOSHADER_parseData *MOJOSHADERCALL stage_data(void *handle)
{
    const Stage *stage = handle;
    return stage ? (MOJOSHADER_parseData *)stage->parsed : NULL;
}

static void MOJOSHADERCALL bind_stages(const void *context, void *vertex, void *fragment)
{
    FNA3D_Effect *effect = (FNA3D_Effect *)context;
    effect->vertex = vertex;
    effect->fragment = fragment;
}

static void MOJOSHADERCALL bound_stages(const void *context, void **vertex, void **fragment)
{
    const FNA3D_Effect *effect = context;
    *vertex = effect->vertex;
    *fragment = effect->fragment;
}

static void MOJOSHADERCALL map_constants(const void *context, float **vf, int **vi, unsigned char **vb,
                                         float **pf, int **pi, unsigned char **pb)
{
    FNA3D_Effect *effect = (FNA3D_Effect *)context;
    *vf = effect->vertex_constants;
    *vi = effect->vertex_integers;
    *vb = effect->vertex_booleans;
    *pf = effect->fragment_constants;
    *pi = effect->fragment_integers;
    *pb = effect->fragment_booleans;
}

static void MOJOSHADERCALL unmap_constants(const void *context) { (void)context; }
static const char *MOJOSHADERCALL shader_error(const void *context) { (void)context; return "Could not allocate shader"; }

void FNA3D_CreateEffect(FNA3D_Device *d, const unsigned char *bytes, uint32_t length, FNA3D_Effect **result, void **data)
{
    *result = NULL;
    *data = NULL;
    if (!bytes || length < 4) { gxm_fna_store_effect(d, NULL, -EINVAL); return; }
    FNA3D_Effect *effect = calloc(1, sizeof(*effect));
    if (!effect) { gxm_fna_store_effect(d, NULL, -ENOMEM); return; }
    effect->bytes = malloc(length);
    if (!effect->bytes) {
        free(effect);
        gxm_fna_store_effect(d, NULL, -ENOMEM);
        return;
    }
    memcpy(effect->bytes, bytes, length);
    effect->size = length;
    const MOJOSHADER_effectShaderContext context = {
        .compileShader = parse_stage, .deleteShader = delete_stage, .getParseData = stage_data,
        .bindShaders = bind_stages, .getBoundShaders = bound_stages, .mapUniformBufferMemory = map_constants,
        .unmapUniformBufferMemory = unmap_constants, .getError = shader_error, .shaderContext = effect,
    };
    effect->effect = MOJOSHADER_compileEffect(bytes, length, NULL, 0, NULL, 0, &context);
    if (!effect->effect) {
        free(effect->bytes);
        free(effect);
        gxm_fna_store_effect(d, NULL, -EINVAL);
        return;
    }
    *result = effect;
    *data = effect->effect;
    {
        const MOJOSHADER_effect *parsed = effect->effect;
        sceClibPrintf("GXM CreateEffect ok: errors=%d params=%d techniques=%d objects=%d (param=%u value=%u typeinfo=%u)\n",
                      parsed->error_count, parsed->param_count,
                      parsed->technique_count, parsed->object_count,
                      (unsigned)sizeof(MOJOSHADER_effectParam), (unsigned)sizeof(MOJOSHADER_effectValue),
                      (unsigned)sizeof(MOJOSHADER_symbolTypeInfo));
    }
}

void FNA3D_SetEffectTechnique(FNA3D_Device *d, FNA3D_Effect *effect, const void *technique)
{
    (void)d;
    if (effect) MOJOSHADER_effectSetTechnique(effect->effect, technique);
}

void FNA3D_ApplyEffect(FNA3D_Device *d, FNA3D_Effect *handle, uint32_t index, void *changes)
{
    if (!handle || !changes) { gxm_fna_store_effect(d, NULL, -EINVAL); return; }
    MOJOSHADER_effect *effect = handle->effect;
    const MOJOSHADER_effectTechnique *technique = MOJOSHADER_effectGetCurrentTechnique(effect);
    if (!technique || effect->error_count || index >= technique->pass_count) {
        gxm_fna_store_effect(d, NULL, -EINVAL);
        return;
    }
    const MOJOSHADER_effectPass *pass = &technique->passes[index];
    const Stage *vertex = NULL, *fragment = NULL;
    for (unsigned i = 0; i < pass->state_count; ++i) {
        const MOJOSHADER_effectState *state = &pass->states[i];
        bool is_vertex = state->type == MOJOSHADER_RS_VERTEXSHADER;
        if ((!is_vertex && state->type != MOJOSHADER_RS_PIXELSHADER) || !state->value.value_count || !state->value.valuesI) {
            gxm_fna_store_effect(d, NULL, -ENOTSUP);
            return;
        }
        int id = state->value.valuesI[0];
        if (id < 0 || id >= effect->object_count ||
            effect->objects[id].type != (is_vertex ? MOJOSHADER_SYMTYPE_VERTEXSHADER : MOJOSHADER_SYMTYPE_PIXELSHADER) ||
            effect->objects[id].shader.is_preshader) {
            gxm_fna_store_effect(d, NULL, -ENOTSUP);
            return;
        }
        if (is_vertex) vertex = effect->objects[id].shader.shader;
        else fragment = effect->objects[id].shader.shader;
    }
    bool sprite = vertex && vertex->kind == STAGE_SPRITE_VERTEX && fragment && fragment->kind == STAGE_SPRITE_FRAGMENT;
    bool mono_fix = !vertex && fragment && fragment->kind == STAGE_MONOFIX;
    bool passthrough = !vertex && fragment &&
        (fragment->kind == STAGE_PASSTHROUGH || fragment->kind == STAGE_SPRITE_FRAGMENT);
    if (!sprite && !mono_fix && !passthrough) {
        sceClibPrintf("GXM ApplyEffect unsupported tech=%s pass=%s (%u) vs=%d fs=%d\n",
                      technique->name ? technique->name : "?",
                      pass->name ? pass->name : "?", index,
                      vertex ? (int)vertex->kind : -1, fragment ? (int)fragment->kind : -1);
        gxm_fna_store_effect(d, NULL, -ENOTSUP);
        return;
    }

    /* MonoFix uses c0 from a preshader. Let the original effect evaluator run
     * it, then bind the resulting register to the matching native program.
     * The pass does not replace the packed vertex program. */
    unsigned passes;
    memset(changes, 0, sizeof(MOJOSHADER_effectStateChanges));
    MOJOSHADER_effectBegin(effect, &passes, 0, changes);
    MOJOSHADER_effectBeginPass(effect, index);
    MOJOSHADER_effectEndPass(effect);
    MOJOSHADER_effectEnd(effect);
    if (sprite) gxm_fna_store_effect(d, NULL, gxm_fna_store_sprite_transform(d, handle->vertex_constants));
    else if (mono_fix) gxm_fna_store_effect(d, handle->fragment_constants, 0);
    else gxm_fna_store_effect(d, NULL, 0); /* Passthrough: packed pipeline samples texel * vertex color. */
}

void FNA3D_CloneEffect(FNA3D_Device *d, FNA3D_Effect *source, FNA3D_Effect **result, void **data)
{
    /* MojoShader exposes no clone API; recompile from the stored XNA blob. */
    if (!source || !source->bytes) {
        *result = NULL;
        *data = NULL;
        gxm_fna_store_effect(d, NULL, -EINVAL);
        return;
    }
    FNA3D_CreateEffect(d, source->bytes, source->size, result, data);
}

void FNA3D_BeginPassRestore(FNA3D_Device *d, FNA3D_Effect *effect, void *changes)
{
    (void)d;
    (void)effect;
    (void)changes;
    /* The video path restores managed state itself; nothing to snapshot. */
}

void FNA3D_EndPassRestore(FNA3D_Device *d, FNA3D_Effect *effect)
{
    (void)effect;
    if (d) gxm_fna_clear_effect(d);
}

void FNA3D_AddDisposeEffect(FNA3D_Device *d, FNA3D_Effect *effect)
{
    (void)d;
    if (!effect) return;
    MOJOSHADER_deleteEffect(effect->effect);
    free(effect->bytes);
    free(effect);
}

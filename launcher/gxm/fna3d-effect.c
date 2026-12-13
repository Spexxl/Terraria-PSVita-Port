#include "fna3d.h"
#include "mojoshader.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

extern const unsigned char gxm_effect_dx9[];
extern const unsigned gxm_effect_dx9_size;

typedef struct {
    const MOJOSHADER_parseData *parsed;
    bool available;
} Stage;

struct FNA3D_Effect {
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
    stage->available = length == gxm_effect_dx9_size && !memcmp(tokens, gxm_effect_dx9, length);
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
    const MOJOSHADER_effectShaderContext context = {
        .compileShader = parse_stage, .deleteShader = delete_stage, .getParseData = stage_data,
        .bindShaders = bind_stages, .getBoundShaders = bound_stages, .mapUniformBufferMemory = map_constants,
        .unmapUniformBufferMemory = unmap_constants, .getError = shader_error, .shaderContext = effect,
    };
    effect->effect = MOJOSHADER_compileEffect(bytes, length, NULL, 0, NULL, 0, &context);
    if (!effect->effect) {
        free(effect);
        gxm_fna_store_effect(d, NULL, -EINVAL);
        return;
    }
    *result = effect;
    *data = effect->effect;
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
    const Stage *fragment = NULL;
    for (unsigned i = 0; i < pass->state_count; ++i) {
        const MOJOSHADER_effectState *state = &pass->states[i];
        if (state->type != MOJOSHADER_RS_PIXELSHADER || !state->value.value_count || !state->value.valuesI) {
            gxm_fna_store_effect(d, NULL, -ENOTSUP);
            return;
        }
        int id = state->value.valuesI[0];
        if (id < 0 || id >= effect->object_count || effect->objects[id].type != MOJOSHADER_SYMTYPE_PIXELSHADER ||
            effect->objects[id].shader.is_preshader) {
            gxm_fna_store_effect(d, NULL, -ENOTSUP);
            return;
        }
        fragment = effect->objects[id].shader.shader;
    }
    if (!fragment || !fragment->available) { gxm_fna_store_effect(d, NULL, -ENOTSUP); return; }

    /* MonoFix uses c0 from a preshader. Let the original effect evaluator run
     * it, then bind the resulting register to the matching native program.
     * The pass does not replace the packed vertex program. */
    unsigned passes;
    memset(changes, 0, sizeof(MOJOSHADER_effectStateChanges));
    MOJOSHADER_effectBegin(effect, &passes, 0, changes);
    MOJOSHADER_effectBeginPass(effect, index);
    MOJOSHADER_effectEndPass(effect);
    MOJOSHADER_effectEnd(effect);
    gxm_fna_store_effect(d, handle->fragment_constants, 0);
}

void FNA3D_AddDisposeEffect(FNA3D_Device *d, FNA3D_Effect *effect)
{
    (void)d;
    if (!effect) return;
    MOJOSHADER_deleteEffect(effect->effect);
    free(effect);
}

#include "pipeline.h"

#include <errno.h>

void gxm_pipeline_release(GxmPipeline *p)
{
    if (!p->patcher) return;
    for (unsigned i = 0; i < GXM_BLEND_COUNT; ++i) {
        if (p->fragments[i]) sceGxmShaderPatcherReleaseFragmentProgram(p->patcher, p->fragments[i]);
    }
    if (p->vertex) sceGxmShaderPatcherReleaseVertexProgram(p->patcher, p->vertex);
    if (p->fragment_id) sceGxmShaderPatcherUnregisterProgram(p->patcher, p->fragment_id);
    if (p->vertex_id) sceGxmShaderPatcherUnregisterProgram(p->patcher, p->vertex_id);
    *p = (GxmPipeline){0};
}

int gxm_pipeline_create(GxmPipeline *p, SceGxmShaderPatcher *patcher,
                        const SceGxmProgram *vs, const SceGxmProgram *fs,
                        SceGxmVertexAttribute *layout, const char *const *names, unsigned attributes,
                        const SceGxmVertexStream *streams, unsigned stream_count, bool alpha_variants)
{
    int rc;
    if (p->patcher) return -EINVAL;
    if ((rc = sceGxmProgramCheck(vs)) < 0 || (rc = sceGxmProgramCheck(fs)) < 0) return rc;
    if (sceGxmProgramGetType(vs) != SCE_GXM_VERTEX_PROGRAM || sceGxmProgramGetType(fs) != SCE_GXM_FRAGMENT_PROGRAM) return -EINVAL;
    for (unsigned i = 0; i < attributes; ++i) {
        const SceGxmProgramParameter *param = sceGxmProgramFindParameterByName(vs, names[i]);
        if (!param || sceGxmProgramParameterGetCategory(param) != SCE_GXM_PARAMETER_CATEGORY_ATTRIBUTE) return -EINVAL;
        layout[i].regIndex = sceGxmProgramParameterGetResourceIndex(param);
    }

    SceGxmBlendInfo blend = {
        .colorMask = SCE_GXM_COLOR_MASK_ALL,
        .colorFunc = SCE_GXM_BLEND_FUNC_ADD, .alphaFunc = SCE_GXM_BLEND_FUNC_ADD,
        .colorSrc = SCE_GXM_BLEND_FACTOR_SRC_ALPHA, .colorDst = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .alphaSrc = SCE_GXM_BLEND_FACTOR_ONE, .alphaDst = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
    };
    p->patcher = patcher;
    if ((rc = sceGxmShaderPatcherRegisterProgram(patcher, vs, &p->vertex_id)) < 0 ||
        (rc = sceGxmShaderPatcherRegisterProgram(patcher, fs, &p->fragment_id)) < 0 ||
        (rc = sceGxmShaderPatcherCreateVertexProgram(patcher, p->vertex_id, layout, attributes,
                                                    streams, stream_count, &p->vertex)) < 0) goto fail;
    for (unsigned i = 0; i < (alpha_variants ? GXM_BLEND_COUNT : 1); ++i) {
        SceGxmBlendInfo variant = blend;
        if (i == GXM_BLEND_PREMULTIPLIED) variant.colorSrc = SCE_GXM_BLEND_FACTOR_ONE;
        if (i == GXM_BLEND_NONPREMULTIPLIED || i == GXM_BLEND_ADDITIVE) variant.alphaSrc = SCE_GXM_BLEND_FACTOR_SRC_ALPHA;
        if (i == GXM_BLEND_ADDITIVE) variant.colorDst = variant.alphaDst = SCE_GXM_BLEND_FACTOR_ONE;
        rc = sceGxmShaderPatcherCreateFragmentProgram(patcher, p->fragment_id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
                                                       SCE_GXM_MULTISAMPLE_NONE, i == GXM_BLEND_OPAQUE ? NULL : &variant,
                                                       vs, &p->fragments[i]);
        if (rc < 0) goto fail;
    }
    return 0;

fail:
    gxm_pipeline_release(p);
    return rc;
}

static int set_uniforms(void *buffer, const GxmUniform *uniforms, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        int rc = sceGxmSetUniformDataF(buffer, uniforms[i].parameter, 0, uniforms[i].count, uniforms[i].values);
        if (rc < 0) return rc;
    }
    return 0;
}

int gxm_pipeline_bind(SceGxmContext *context, const GxmPipeline *p, GxmBlend blend,
                      const GxmUniform *vertex, unsigned vertex_count,
                      const GxmUniform *fragment, unsigned fragment_count)
{
    if ((unsigned)blend >= GXM_BLEND_COUNT || !p->vertex || !p->fragments[blend]) return -EINVAL;
    sceGxmSetVertexProgram(context, p->vertex);
    sceGxmSetFragmentProgram(context, p->fragments[blend]);
    void *buffer;
    int rc;
    if (vertex_count && ((rc = sceGxmReserveVertexDefaultUniformBuffer(context, &buffer)) < 0 ||
                         (rc = set_uniforms(buffer, vertex, vertex_count)) < 0)) return rc;
    if (fragment_count && ((rc = sceGxmReserveFragmentDefaultUniformBuffer(context, &buffer)) < 0 ||
                           (rc = set_uniforms(buffer, fragment, fragment_count)) < 0)) return rc;
    return 0;
}

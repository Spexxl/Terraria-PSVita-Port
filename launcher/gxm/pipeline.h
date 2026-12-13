#ifndef PORT_GXM_PIPELINE_H
#define PORT_GXM_PIPELINE_H

#include "device.h"
#include <psp2/gxm.h>

typedef struct {
    SceGxmShaderPatcher *patcher;
    SceGxmShaderPatcherId vertex_id, fragment_id;
    SceGxmVertexProgram *vertex;
    SceGxmFragmentProgram *fragments[GXM_BLEND_COUNT];
} GxmPipeline;

typedef struct {
    const SceGxmProgramParameter *parameter;
    const float *values;
    unsigned count;
} GxmUniform;

/* Program storage must remain alive until the pipeline has been released. */
int gxm_pipeline_create(GxmPipeline *pipeline, SceGxmShaderPatcher *patcher,
                        const SceGxmProgram *vertex, const SceGxmProgram *fragment,
                        SceGxmVertexAttribute *layout, const char *const *names, unsigned attributes,
                        const SceGxmVertexStream *streams, unsigned stream_count, bool alpha_variants);
void gxm_pipeline_release(GxmPipeline *pipeline);
int gxm_pipeline_bind(SceGxmContext *context, const GxmPipeline *pipeline, GxmBlend blend,
                      const GxmUniform *vertex, unsigned vertex_count,
                      const GxmUniform *fragment, unsigned fragment_count);

#endif

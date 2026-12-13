#include "mojoshader.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const MOJOSHADER_parseData *parsed;
    unsigned char *tokens;
    unsigned length;
} Stage;

static void *MOJOSHADERCALL compile_stage(const void *ctx, const char *entry,
                                           const unsigned char *tokens, unsigned length,
                                           const MOJOSHADER_swizzle *swizzle, unsigned swizzle_count,
                                           const MOJOSHADER_samplerMap *samplers, unsigned sampler_count)
{
    (void)ctx;
    Stage *stage = malloc(sizeof(*stage));
    if (!stage) return NULL;
    stage->tokens = malloc(length);
    if (!stage->tokens) { free(stage); return NULL; }
    memcpy(stage->tokens, tokens, length);
    stage->length = length;
    stage->parsed = MOJOSHADER_parse(MOJOSHADER_PROFILE_HLSL, entry, tokens, length,
                                     swizzle, swizzle_count, samplers, sampler_count, NULL, NULL, NULL);
    return stage;
}

static void MOJOSHADERCALL delete_stage(const void *ctx, void *handle)
{
    (void)ctx;
    Stage *stage = handle;
    if (!stage) return;
    MOJOSHADER_freeParseData(stage->parsed);
    free(stage->tokens);
    free(stage);
}

static MOJOSHADER_parseData *MOJOSHADERCALL get_stage(void *handle)
{
    const Stage *stage = handle;
    return stage ? (MOJOSHADER_parseData *)stage->parsed : NULL;
}

static int write_stage(const char *directory, unsigned id, const char *extension, const void *data, size_t length)
{
    char name[4096];
    int result = snprintf(name, sizeof(name), "%s/%u.%s", directory, id, extension);
    if (result < 0 || (size_t)result >= sizeof(name)) return 1;
    FILE *file = fopen(name, "wb");
    if (!file) { perror(name); return 1; }
    int failed = fwrite(data, 1, length, file) != length;
    return fclose(file) != 0 || failed;
}

static int inspect(const MOJOSHADER_effect *effect, const char *directory)
{
    if (effect->error_count) {
        for (int i = 0; i < effect->error_count; ++i) fprintf(stderr, "%s\n", effect->errors[i].error);
        return 1;
    }
    unsigned stages = 0;
    for (int i = 0; i < effect->object_count; ++i) {
        const MOJOSHADER_effectObject *o = &effect->objects[i];
        if ((o->type != MOJOSHADER_SYMTYPE_VERTEXSHADER && o->type != MOJOSHADER_SYMTYPE_PIXELSHADER) ||
            o->shader.is_preshader) continue;
        const Stage *stage = o->shader.shader;
        if (!stage || !stage->parsed) return 1;
        const MOJOSHADER_parseData *p = stage->parsed;
        if (p->error_count || !p->output || p->output_len <= 0) {
            for (int j = 0; j < p->error_count; ++j) fprintf(stderr, "object %d: %s\n", i, p->errors[j].error);
            return 1;
        }
        printf("stage\t%d\t%s\t%s\t%d\t%d\n", i, o->type == MOJOSHADER_SYMTYPE_VERTEXSHADER ? "vertex" : "fragment",
               p->mainfn, p->uniform_count, p->sampler_count);
        if (write_stage(directory, i, "dx9", stage->tokens, stage->length) ||
            write_stage(directory, i, "hlsl", p->output, p->output_len)) return 1;
        ++stages;
    }
    for (int i = 0; i < effect->technique_count; ++i) {
        const MOJOSHADER_effectTechnique *t = &effect->techniques[i];
        for (int j = 0; j < t->pass_count; ++j) {
            const MOJOSHADER_effectPass *p = &t->passes[j];
            int vs = -1, fs = -1;
            for (int k = 0; k < p->state_count; ++k) {
                const MOJOSHADER_effectState *s = &p->states[k];
                if (s->type != MOJOSHADER_RS_VERTEXSHADER && s->type != MOJOSHADER_RS_PIXELSHADER) continue;
                if (!s->value.valuesI || !s->value.value_count) return 1;
                int object = s->value.valuesI[0];
                if (object < 0 || object >= effect->object_count) return 1;
                if (s->type == MOJOSHADER_RS_VERTEXSHADER) vs = object;
                else fs = object;
            }
            printf("pass\t%d\t%d\t%s\t%s\t%d\t%d\n", i, j, t->name ? t->name : "", p->name ? p->name : "", vs, fs);
        }
    }
    return stages == 0 || effect->technique_count == 0 || ferror(stdout);
}

int main(int argc, char **argv)
{
    if (argc != 3) { fprintf(stderr, "usage: inspect effect.fxb output-directory\n"); return 1; }
    FILE *file = fopen(argv[1], "rb");
    if (!file) { perror(argv[1]); return 1; }
    long length = fseek(file, 0, SEEK_END) ? -1 : ftell(file);
    unsigned char *bytes = NULL;
    if (length >= 4 && length <= 64 * 1024 * 1024 && !fseek(file, 0, SEEK_SET)) bytes = malloc((size_t)length);
    int read_ok = bytes && fread(bytes, 1, length, file) == (size_t)length;
    fclose(file);
    if (!read_ok) { free(bytes); return 1; }
    const MOJOSHADER_effectShaderContext context = {
        .compileShader = compile_stage, .deleteShader = delete_stage, .getParseData = get_stage,
    };
    const MOJOSHADER_effect *effect = MOJOSHADER_compileEffect(bytes, length, NULL, 0, NULL, 0, &context);
    int failed = !effect || inspect(effect, argv[2]);
    if (effect) MOJOSHADER_deleteEffect(effect);
    free(bytes);
    return failed;
}

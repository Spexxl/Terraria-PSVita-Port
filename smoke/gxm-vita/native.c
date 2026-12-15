#include "fna3d.h"

#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <psp2/kernel/threadmgr.h>
#include <stdio.h>
#include <string.h>

static void write_log(const char *text)
{
    const char *path = "ux0:data/gxm-native.log";
    sceIoRemove(path);
    SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd >= 0) {
        sceIoWrite(fd, text, strlen(text));
        sceIoClose(fd);
    }
}

int main(void)
{
    FNA3D_Device *device = NULL;
    FNA3D_Texture *white = NULL, *sprite = NULL, *premultiplied = NULL, *target = NULL;
    FNA3D_Renderbuffer *offscreen_depth = NULL;
    const uint8_t white_pixel[] = {255, 255, 255, 255};
    const uint8_t black_pixel[] = {0, 0, 0, 255};
    const uint8_t pixels[] = {0, 240, 0, 128, 240, 0, 0, 255, 0, 0, 0, 0, 240, 240, 0, 255};
    const uint8_t premultiplied_pixel[] = {0, 120, 0, 128};
    const float blue[] = {0, 0, 200.0f / 255, 1};
    const GxmSprite fill = {0, 0, 256, 128, 0, 0, 1, 1, 1, 1, 1, 1};
    const GxmSprite full_fill = {0, 0, GXM_SCREEN_WIDTH, GXM_SCREEN_HEIGHT, 0, 0, 1, 1, 1, 1, 1, 1};
    const GxmSprite premultiplied_quad = {64, 0, 64, 64, 0, 0, 1, 1, 1, 1, 1, 1};
    const GxmSprite restore_blue = {64, 0, 64, 64, 0, 0, 1, 1, 0, 0, 200.0f / 255, 1};
    const float backdrop[] = {20.0f / 255, 20.0f / 255, 20.0f / 255, 1};
    const GxmSprite depth_zero_quad = {780, 350, 80, 80, 0, 0, 1, 1, 1, 1, 1, 1};
    const GxmSprite red_left = {0, 0, 200, 100, 0, 0, 1, 1, 1, 0, 0, 1};
    const GxmSprite green_left = {0, 0, 200, 100, 0, 0, 1, 1, 0, 1, 0, 1};
    const GxmSprite red_right = {220, 0, 200, 100, 0, 0, 1, 1, 1, 0, 0, 1};
    const GxmSprite green_right = {220, 0, 200, 100, 0, 0, 1, 1, 0, 1, 0, 1};
    const FNA3D_DepthStencilState depth_less_equal = {
        .depth_enable = 1, .depth_write_enable = 1, .depth_function = 3,
        .stencil_mask = -1, .stencil_write_mask = -1,
    };
    const FNA3D_DepthStencilState depth_less = {
        .depth_enable = 1, .depth_write_enable = 0, .depth_function = 2,
        .stencil_mask = -1, .stencil_write_mask = -1,
    };
    const FNA3D_DepthStencilState depth_off = {.stencil_mask = -1, .stencil_write_mask = -1};
    const FNA3D_Viewport quarter = {736, 0, 224, 272, 0, 1};
    const FNA3D_Viewport target_viewport = {0, 0, 256, 128, 0, 1};
    const FNA3D_Viewport full_viewport = {0, 0, GXM_SCREEN_WIDTH, GXM_SCREEN_HEIGHT, 0, 1};
    const FNA3D_Rectangle left_strip = {0, 144, 224, 256};
    const FNA3D_RasterizerState scissor_on = {.scissor_enable = 1, .multi_sample_aa = 1};
    const FNA3D_RasterizerState scissor_off = {.multi_sample_aa = 1};
    const GxmSprite tiles[] = {
        {224, 144, 256, 256, 0, 0, 0.5f, 1, 1, 1, 1, 1},
        {480, 144, 256, 256, 0.5f, 0, 1, 1, 1, 1, 1, 1},
    };
    int rc = -1;
    const char *step = "create context";
    FNA3D_PresentationParameters parameters = {.width = GXM_SCREEN_WIDTH, .height = GXM_SCREEN_HEIGHT, .depth = 1};
    device = FNA3D_CreateDevice(&parameters, 0);
    if (!device) goto done;
    step = "backbuffer info";
    {
        int32_t width = 0, height = 0, slots = 0, vertex_slots = -1;
        FNA3D_GetBackbufferSize(device, &width, &height);
        FNA3D_GetMaxTextureSlots(device, &slots, &vertex_slots);
        if (width != GXM_SCREEN_WIDTH || height != GXM_SCREEN_HEIGHT ||
            FNA3D_GetBackbufferSurfaceFormat(device) != FNA3D_COLOR ||
            FNA3D_GetBackbufferDepthFormat(device) != 1 ||
            FNA3D_GetBackbufferMultiSampleCount(device) != 0 || slots != 16 || vertex_slots != 0 ||
            FNA3D_GetMaxMultiSampleCount(device, FNA3D_COLOR, 4) != 0) goto done;
    }
    step = "allocate textures";
    white = FNA3D_CreateTexture2D(device, FNA3D_COLOR, 1, 1, 1, 0);
    sprite = FNA3D_CreateTexture2D(device, FNA3D_COLOR, 2, 2, 1, 0);
    premultiplied = FNA3D_CreateTexture2D(device, FNA3D_COLOR, 1, 1, 1, 0);
    target = FNA3D_CreateTexture2D(device, FNA3D_COLOR, 256, 128, 1, 1);
    if ((rc = gxm_fna_error(device)) < 0) goto done;
    step = "upload textures";
    FNA3D_SetTextureData2D(device, white, 0, 0, 1, 1, 0, white_pixel, sizeof(white_pixel));
    FNA3D_SetTextureData2D(device, sprite, 0, 0, 2, 2, 0, pixels, sizeof(pixels));
    FNA3D_SetTextureData2D(device, premultiplied, 0, 0, 1, 1, 0, premultiplied_pixel, sizeof(premultiplied_pixel));
    if ((rc = gxm_fna_error(device)) < 0) goto done;
    step = "sampler states";
    {
        const FNA3D_SamplerState point_clamp = {1, 1, 1, 1, 0, 4, 0};
        const FNA3D_SamplerState linear_wrap = {0, 0, 0, 0, 0, 4, 0};
        const FNA3D_SamplerState aniso_mirror = {2, 2, 2, 2, 0, 8, 0};
        FNA3D_VerifySampler(device, 0, white, &point_clamp);
        FNA3D_VerifySampler(device, 0, white, &linear_wrap);
        FNA3D_VerifySampler(device, 0, white, &aniso_mirror);
        FNA3D_VerifySampler(device, 0, white, &point_clamp);
    }
    step = "depth renderbuffer";
    offscreen_depth = FNA3D_GenDepthStencilRenderbuffer(device, 256, 128, 1, 0);
    if (!offscreen_depth || (rc = gxm_fna_error(device)) < 0) goto done;

    const FNA3D_RenderTargetBinding binding = {.width = 256, .height = 128, .levels = 1, .texture = target};
    for (unsigned frame = 0; frame < 8; ++frame) {
        step = "first backbuffer scene";
        FNA3D_SetViewport(device, &full_viewport);
        FNA3D_Clear(device, FNA3D_CLEAR_TARGET | FNA3D_CLEAR_DEPTH, backdrop, 0, 0);
        /* A later clear to 1 must not change the first scene's depth load.
         * With Less, a sprite at depth 0 stays clipped by depth 0 here. */
        FNA3D_SetDepthStencilState(device, &depth_less);
        gxm_fna_draw_sprites(device, white, &depth_zero_quad, 1, GXM_BLEND_OPAQUE);
        FNA3D_SetDepthStencilState(device, &depth_off);
        if ((rc = gxm_fna_error(device)) < 0) goto done;
        step = "offscreen scene";
        FNA3D_SetRenderTargets(device, &binding, 1, offscreen_depth, 1, 0);
        FNA3D_SetViewport(device, &target_viewport);
        FNA3D_Clear(device, FNA3D_CLEAR_TARGET, blue, 0, 0);
        gxm_fna_draw_sprites(device, sprite, &fill, 1, GXM_BLEND_STRAIGHT);
        gxm_fna_draw_sprites(device, white, &restore_blue, 1, GXM_BLEND_OPAQUE);
        gxm_fna_draw_sprites(device, premultiplied, &premultiplied_quad, 1, GXM_BLEND_PREMULTIPLIED);
        if ((rc = gxm_fna_error(device)) < 0) goto done;
        step = "reopen backbuffer";
        FNA3D_SetRenderTargets(device, NULL, 0, NULL, FNA3D_DEPTH_NONE, 0);
        FNA3D_SetViewport(device, &full_viewport);
        FNA3D_Clear(device, FNA3D_CLEAR_DEPTH, backdrop, 1, 0);
        /* Same-depth pairs: Less must keep the first quad, LessEqual replaces it. */
        FNA3D_SetDepthStencilState(device, &depth_less_equal);
        gxm_fna_draw_sprites(device, white, &red_left, 1, GXM_BLEND_OPAQUE);
        gxm_fna_draw_sprites(device, white, &red_right, 1, GXM_BLEND_OPAQUE);
        FNA3D_SetDepthStencilState(device, &depth_less);
        gxm_fna_draw_sprites(device, white, &green_left, 1, GXM_BLEND_OPAQUE);
        FNA3D_SetDepthStencilState(device, &depth_less_equal);
        gxm_fna_draw_sprites(device, white, &green_right, 1, GXM_BLEND_OPAQUE);
        FNA3D_SetDepthStencilState(device, &depth_off);
        /* A full-screen quad confined to the top-right viewport quarter. */
        FNA3D_SetViewport(device, &quarter);
        gxm_fna_draw_sprites(device, white, &full_fill, 1, GXM_BLEND_OPAQUE);
        FNA3D_SetViewport(device, &full_viewport);
        /* A full-screen quad clipped to the left scissor strip. */
        FNA3D_ApplyRasterizerState(device, &scissor_on);
        FNA3D_SetScissorRect(device, &left_strip);
        gxm_fna_draw_sprites(device, white, &full_fill, 1, GXM_BLEND_OPAQUE);
        FNA3D_ApplyRasterizerState(device, &scissor_off);
        if ((rc = gxm_fna_error(device)) < 0) goto done;
        gxm_fna_draw_sprites(device, target, tiles, 2, GXM_BLEND_OPAQUE);
        if ((rc = gxm_fna_error(device)) < 0) goto done;
        if (frame == 7) {
            /* The queued white draws must sample the old pixels even when
             * the game updates that texture before presenting. */
            step = "update sampled texture";
            FNA3D_SetTextureData2D(device, white, 0, 0, 1, 1, 0, black_pixel, sizeof(black_pixel));
            if ((rc = gxm_fna_error(device)) < 0) goto done;
        }
        step = "present";
        FNA3D_SwapBuffers(device, NULL, NULL, NULL);
        if ((rc = gxm_fna_error(device)) < 0) goto done;
    }
    write_log("PASS FNA3D to SceGxm: 8 frames with texture upload, clear, target and swap\n");

    for (;;) {
        SceCtrlData pad;
        if (sceCtrlPeekBufferPositive(0, &pad, 1) > 0 && (pad.buttons & SCE_CTRL_START)) break;
        sceKernelDelayThread(20000);
    }

done:
    if (rc < 0) {
        char error[128];
        snprintf(error, sizeof(error), "FAIL %s: %#x\n", step, (unsigned)rc);
        write_log(error);
    }
    FNA3D_AddDisposeRenderbuffer(device, offscreen_depth);
    FNA3D_AddDisposeTexture(device, target);
    FNA3D_AddDisposeTexture(device, premultiplied);
    FNA3D_AddDisposeTexture(device, sprite);
    FNA3D_AddDisposeTexture(device, white);
    FNA3D_DestroyDevice(device);
    return rc < 0;
}

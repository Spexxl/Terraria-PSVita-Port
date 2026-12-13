#include "device.h"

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
    GxmDevice *device = NULL;
    GxmTexture *white = NULL, *sprite = NULL, *premultiplied = NULL, *target = NULL;
    const uint8_t white_pixel[] = {255, 255, 255, 255};
    const uint8_t pixels[] = {0, 240, 0, 128, 240, 0, 0, 255, 0, 0, 0, 0, 240, 240, 0, 255};
    const uint8_t premultiplied_pixel[] = {0, 120, 0, 128};
    const GxmSprite blue = {0, 0, 256, 128, 0, 0, 1, 1, 0, 0, 200.0f / 255, 1};
    const GxmSprite fill = {0, 0, 256, 128, 0, 0, 1, 1, 1, 1, 1, 1};
    const GxmSprite premultiplied_quad = {64, 0, 64, 64, 0, 0, 1, 1, 1, 1, 1, 1};
    const GxmSprite restore_blue = {64, 0, 64, 64, 0, 0, 1, 1, 0, 0, 200.0f / 255, 1};
    const GxmSprite backdrop = {0, 0, GXM_SCREEN_WIDTH, GXM_SCREEN_HEIGHT, 0, 0, 1, 1,
                                20.0f / 255, 20.0f / 255, 20.0f / 255, 1};
    const GxmSprite tiles[] = {
        {224, 144, 256, 256, 0, 0, 0.5f, 1, 1, 1, 1, 1},
        {480, 144, 256, 256, 0.5f, 0, 1, 1, 1, 1, 1, 1},
    };
    int rc;
    const char *step = "create context";
    if ((rc = gxm_create(&device)) < 0) goto done;
    step = "allocate textures";
    if ((rc = gxm_create_texture(&white, 1, 1, white_pixel, false)) < 0 ||
        (rc = gxm_create_texture(&sprite, 2, 2, pixels, false)) < 0 ||
        (rc = gxm_create_texture(&premultiplied, 1, 1, premultiplied_pixel, false)) < 0 ||
        (rc = gxm_create_texture(&target, 256, 128, NULL, true)) < 0) goto done;

    for (unsigned frame = 0; frame < 8; ++frame) {
        step = "offscreen scene";
        if ((rc = gxm_begin(device, target)) < 0 ||
            (rc = gxm_draw(device, white, &blue, 1, GXM_BLEND_OPAQUE)) < 0 ||
            (rc = gxm_draw(device, sprite, &fill, 1, GXM_BLEND_STRAIGHT)) < 0 ||
            (rc = gxm_draw(device, white, &restore_blue, 1, GXM_BLEND_OPAQUE)) < 0 ||
            (rc = gxm_draw(device, premultiplied, &premultiplied_quad, 1, GXM_BLEND_PREMULTIPLIED)) < 0 ||
            (rc = gxm_end(device)) < 0) goto done;
        step = "display scene";
        if ((rc = gxm_begin(device, NULL)) < 0 ||
            (rc = gxm_draw(device, white, &backdrop, 1, GXM_BLEND_OPAQUE)) < 0 ||
            (rc = gxm_draw(device, target, tiles, 2, GXM_BLEND_OPAQUE)) < 0 ||
            (rc = gxm_end(device)) < 0) goto done;
        step = "present";
        if ((rc = gxm_present(device)) < 0) goto done;
    }
    write_log("PASS native SceGxm: 8 frames with indexed sprite batches, alpha and a render target\n");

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
    gxm_destroy_texture(device, target);
    gxm_destroy_texture(device, premultiplied);
    gxm_destroy_texture(device, sprite);
    gxm_destroy_texture(device, white);
    gxm_destroy(device);
    return rc < 0;
}

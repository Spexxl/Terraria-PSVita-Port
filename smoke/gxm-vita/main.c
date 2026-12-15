#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <psp2/ctrl.h>
#include <psp2/io/fcntl.h>
#include <stdio.h>

static void write_log(const char *message)
{
    const char *path = "ux0:data/gxm-probe.log";
    sceIoRemove(path);
    SceUID fd = sceIoOpen(path, SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
    if (fd >= 0) {
        sceIoWrite(fd, message, SDL_strlen(message));
        sceIoClose(fd);
    } else {
        fputs(message, stderr);
    }
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    SDL_Window *window = NULL;
    SDL_Renderer *renderer = NULL;
    SDL_Texture *sprite = NULL;
    SDL_Texture *target = NULL;
    char message[256];
    int result = 1;

    if (!SDL_Init(SDL_INIT_VIDEO)) goto done;
    window = SDL_CreateWindow("GXM probe", 960, 544, 0);
    if (!window) goto done;

    renderer = SDL_CreateRenderer(window, "VITA gxm");
    if (!renderer) goto done;

    static const Uint8 pixels[] = {
        0, 240, 0, 128,  240, 0, 0, 255,
        0, 0, 0, 0,      240, 240, 0, 255
    };
    sprite = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, 2, 2);
    if (!sprite) goto done;
    target = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, 256, 128);
    if (!target) goto done;
    if (!SDL_UpdateTexture(sprite, NULL, pixels, 8) ||
        !SDL_SetTextureBlendMode(sprite, SDL_BLENDMODE_BLEND) ||
        !SDL_SetTextureScaleMode(sprite, SDL_SCALEMODE_NEAREST) ||
        !SDL_SetTextureBlendMode(target, SDL_BLENDMODE_NONE) ||
        !SDL_SetTextureScaleMode(target, SDL_SCALEMODE_NEAREST) ||
        !SDL_SetRenderTarget(renderer, target) ||
        !SDL_SetRenderDrawColor(renderer, 0, 0, 200, 255) ||
        !SDL_RenderClear(renderer) || !SDL_RenderTexture(renderer, sprite, NULL, NULL) ||
        !SDL_SetRenderTarget(renderer, NULL)) goto done;

    const SDL_FRect destination = {224, 144, 512, 256};
    if (!SDL_SetRenderDrawColor(renderer, 20, 20, 20, 255) ||
        !SDL_RenderClear(renderer) || !SDL_RenderTexture(renderer, target, NULL, &destination) ||
        !SDL_RenderPresent(renderer)) goto done;

    snprintf(message, sizeof(message), "renderer=%s\nFrame submitted: texture, blend, target and present\n",
             SDL_GetRendererName(renderer));
    write_log(message);
    result = 0;
    for (;;) {
        SceCtrlData pad;
        if (sceCtrlPeekBufferPositive(0, &pad, 1) > 0 && (pad.buttons & SCE_CTRL_START)) break;
        SDL_Event event;
        if (SDL_WaitEventTimeout(&event, 50) && event.type == SDL_EVENT_QUIT) {
            break;
        }
    }

done:
    if (result) {
        snprintf(message, sizeof(message), "FAIL: %s\n", SDL_GetError());
        write_log(message);
    }
    if (target) SDL_DestroyTexture(target);
    if (sprite) SDL_DestroyTexture(sprite);
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}

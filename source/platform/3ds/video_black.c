#include "video_black.h"
#include <3ds.h>
#include <string.h>

static bool waitForPresentation(void)
{
    while (gspHasGpuRight() &&
           (gspIsPresentPending(GSP_SCREEN_TOP) || gspIsPresentPending(GSP_SCREEN_BOTTOM)))
        gspWaitForVBlank();
    return gspHasGpuRight();
}

static bool fillScreens(u8 shade)
{
    gfxSet3D(false);
    /* Limpiamos los dos bancos... que no vuelva el fantasma del vídeo anterior XD. */
    for (unsigned bank = 0; bank < 2; ++bank) {
        if (!waitForPresentation()) return false;
        u16 width, height;
        u8 *pixels = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &width, &height);
        memset(pixels, shade, (size_t)width * height * 3);
        pixels = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &width, &height);
        memset(pixels, shade, (size_t)width * height * 3);
        gfxFlushBuffers();
        gfxScreenSwapBuffers(GFX_TOP, false);
        gfxScreenSwapBuffers(GFX_BOTTOM, false);
        gspWaitForVBlank();
    }
    return waitForPresentation();
}

void videoBlackScreens(void)
{
    if (!gspHasGpuRight()) return;
    GSPGPU_SetLcdForceBlack(1);
    if (fillScreens(0)) GSPGPU_SetLcdForceBlack(0);
}

bool videoWhiteScreens(void)
{
    return gspHasGpuRight() && fillScreens(255);
}

#include "top_capture.h"
#include "renderer.h"
#include "ui/prologue_view.h"
#include "ui/story_view.h"
#include <3ds.h>
#include <citro3d.h>

static C3D_RenderTarget *captureTarget;
static uint8_t *captureBuffer;

bool topCaptureInit(void)
{
    if (captureTarget && captureBuffer) return true;
    captureTarget = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, -1);
    if (!captureTarget) return false;
    captureBuffer = linearAlloc(THUMBNAIL_SOURCE_BYTES);
    // Este bloque puede venir con caché vieja... la limpiamos antes de meter nuestra captura.
    if (!captureBuffer || R_FAILED(GSPGPU_FlushDataCache(captureBuffer, THUMBNAIL_SOURCE_BYTES))) {
        topCaptureShutdown();
        return false;
    }
    return true;
}

void topCaptureShutdown(void)
{
    // Este target no sale al LCD... Delete espera a que termine su dibujo antes de soltar la memoria de vídeo.
    if (captureTarget) C3D_RenderTargetDelete(captureTarget);
    captureTarget = NULL;
    if (captureBuffer) linearFree(captureBuffer);
    captureBuffer = NULL;
}

static bool capture(const PrologueSnapshot *snapshot, const StorySnapshot *story,
                    uint16_t pixels[THUMBNAIL_PIXELS])
{
    if ((!snapshot && !story) || !pixels || !captureTarget || !captureBuffer) return false;
    // Nota para mi yo de las 3am: Begin(0) espera la GPU... FrameSync sólo espera el refresco del LCD.
    if (!C3D_FrameBegin(0)) return false;
    rendererFrameBegin();
    C3D_RenderTargetClear(captureTarget, C3D_CLEAR_COLOR, 0x000000ffu, 0);
    rendererBeginScreen(captureTarget, 400, 240);
    /* El main ya dejó todo listo... esta foto no debe arrancar otra precarga. */
    const bool drawn = story ? storyViewTop(story, 0) : prologueViewTop(snapshot, 0);
    rendererFlush();
    C3D_FrameEnd(GX_CMDLIST_FLUSH);

    // Ya fuera del frame, esperamos la copia de la GPU y su evento PPF antes de leer los píxeles.
    const u32 flags = GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) |
        GX_TRANSFER_RAW_COPY(0) | GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) |
        GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO);
    C3D_SyncDisplayTransfer(captureTarget->frameBuf.colorBuf, GX_BUFFER_DIM(240, 400),
                           (u32 *)captureBuffer, GX_BUFFER_DIM(240, 400), flags);
    if (R_FAILED(GSPGPU_InvalidateDataCache(captureBuffer, THUMBNAIL_SOURCE_BYTES))) return false;
    return drawn && thumbnailFromRotatedBgr8(captureBuffer, THUMBNAIL_SOURCE_BYTES, pixels);
}

bool topCapture(const PrologueSnapshot *snapshot, uint16_t pixels[THUMBNAIL_PIXELS])
{
    return capture(snapshot, NULL, pixels);
}

bool topCaptureStory(const StorySnapshot *snapshot, uint16_t pixels[THUMBNAIL_PIXELS])
{
    return capture(NULL, snapshot, pixels);
}

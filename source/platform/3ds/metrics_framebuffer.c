#include "metrics_framebuffer.h"
#include "metrics.h"
#include <3ds.h>
#include <string.h>

enum { WIDTH = 320, HEIGHT = 240, BAND_HEIGHT = 32, COLUMNS = 40 };

void metricsDrawFramebuffer(void)
{
    if (!gspHasGpuRight() || gfxGetScreenFormat(GFX_BOTTOM) != GSP_BGR8_OES) return;
    while (gspHasGpuRight() && gspIsPresentPending(GSP_SCREEN_BOTTOM))
        gspWaitForVBlank();
    if (!gspHasGpuRight()) return;
    u16 width, height;
    u8 *pixels = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &width, &height);
    if (!pixels || width != HEIGHT || height != WIDTH) return;

    // La pantalla vive de costado en memoria... las columnas van de abajo arriba, ojo con eso.
    for (unsigned x = 0; x < WIDTH; ++x)
        memset(pixels + (x * HEIGHT + HEIGHT - BAND_HEIGHT) * 3, 0, BAND_HEIGHT * 3);

    const ConsoleFont *font = &consoleGetDefault()->font;
    const char (*lines)[METRICS_LINE_BYTES] = metricsLines();
    if (font->gfx) {
        for (unsigned line = 0; line < METRICS_LINE_COUNT; ++line) {
            for (unsigned column = 0; column < COLUMNS && lines[line][column]; ++column) {
                const unsigned codepoint = (unsigned char)lines[line][column];
                if (codepoint < font->asciiOffset ||
                    codepoint - font->asciiOffset >= font->numChars) continue;
                const u8 *glyph = font->gfx + (codepoint - font->asciiOffset) * 8;
                for (unsigned y = 0; y < 8; ++y) {
                    for (unsigned x = 0; x < 8; ++x) {
                        if (!(glyph[y] & (0x80u >> x))) continue;
                        const unsigned px = column * 8 + x;
                        const unsigned py = 2 + line * 10 + y;
                        memset(pixels + (px * HEIGHT + HEIGHT - 1 - py) * 3, 255, 3);
                    }
                }
            }
        }
    }
    GSPGPU_FlushDataCache(pixels, WIDTH * HEIGHT * 3);
    gfxScreenSwapBuffers(GFX_BOTTOM, false);
}

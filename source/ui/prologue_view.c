#include "prologue_view.h"
#include "menu_view.h"
#include "content/menu_assets.h"
#include "content/menu_font.h"
#include "content/menu_texts.h"
#include "content/prologue_assets.h"
#include "core/texto/text_layout.h"
#include "platform/3ds/renderer.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

enum { WOODS, IWANAKO, HEART, BOTTOM, NVL, BUTTON, PASSOUT, SNOW, SOLID, TEXTURES };
static RenderTexture images[TEXTURES];
static const char *const paths[TEXTURES] = {
    PROLOGUE_WOODS_PATH, PROLOGUE_IWANAKO_PATH, PROLOGUE_HEART_PATH,
    PROLOGUE_BOTTOM_PATH, PROLOGUE_NVL_PATH, PROLOGUE_MENU_BUTTON_PATH,
    PROLOGUE_PASSOUT_PATH, PROLOGUE_SNOW_PATH, MENU_SOLID_PATH
};

static bool picture(unsigned image, float x, float y, float width, float height,
                    float opacity, u32 rgba)
{
    return rendererDraw(&images[image], NULL, NULL, NULL, x, y, width, height,
                        0, opacity, rgba);
}

static bool snowfall(float elapsed, float eye)
{
    bool ok = true;
    // Mismas semillas para posición y velocidad... copos iguales al cargar y en los dos ojos.
    for (unsigned i = 0; i < 50; ++i) {
        const bool foreground = i < 20;
        const unsigned seed = i * 1103515245u + 12345u;
        const float speedY = (foreground ? 48.0f : 32.0f) + (float)(seed % (foreground ? 2400u : 1600u)) / 100.0f;
        const float speedX = 4.166667f + (float)((seed >> 8) % 625u) / 100.0f;
        const float x = fmodf((float)(seed % 420u) + elapsed * speedX, 420.0f) - 10.0f;
        const float y = fmodf((float)((seed >> 12) % 260u) + elapsed * speedY, 260.0f) - 10.0f;
        const float size = foreground ? 5.33f : 2.66f;
        const float depth = foreground ? 1.25f : 0.25f;
        ok = picture(SNOW, x + depth * eye, y, size, size, 1, 0xffffffffu) && ok;
    }
    return ok;
}

static const MenuGlyph *glyph(uint32_t codepoint)
{
    for (unsigned i = 0; i < MENU_GLYPH_COUNT; ++i)
        if (MENU_FONT14_GLYPHS[i].codepoint == codepoint)
            return &MENU_FONT14_GLYPHS[i];
    return NULL;
}

static float advance(uint32_t codepoint)
{
    const MenuGlyph *found = glyph(codepoint);
    return found ? found->advance : -1;
}

static bool nvlOrigins(const PrologueSnapshot *state, float origins[2])
{
    float y = 0, top = 240, bottom = 0;
    bool hasInk = false;
    // Medimos también el párrafo que falta... antes venía el segundo y empujaba al primero XD.
    for (unsigned i = 0; i < 2; ++i) {
        const char *value = state->nvlText[i];
        origins[i] = y;
        if (!value || !*value) continue;
        y += (float)state->nvlSpace[i] * (240.0f / 1080.0f);
        origins[i] = y;
        TextLayout layout;
        if (!textLayoutBuild(&layout, value, 380, MENU_FONT14_LINE_HEIGHT, 12, advance))
            return false;
        for (size_t j = 0; j < layout.count; ++j) {
            const TextGlyph *placed = &layout.glyphs[j];
            const MenuGlyph *g = glyph(placed->codepoint);
            if (!g || !g->width || !g->height) continue;
            const float start = y + placed->y + g->offset_y;
            const float end = start + g->height;
            if (!hasInk || start < top) top = start;
            if (!hasInk || end > bottom) bottom = end;
            hasInk = true;
        }
        y += (float)layout.lines * MENU_FONT14_LINE_HEIGHT;
    }
    if (hasInk) {
        if (bottom - top > 240) return false;
        const float offset = 120 - (top + bottom) / 2;
        origins[0] += offset;
        origins[1] += offset;
    }
    return true;
}

bool prologueViewInit(void)
{
    // Los dos fondos de medio MiB se quedan aquí... dibujando no vamos a buscar archivos.
    for (unsigned i = 0; i < TEXTURES; ++i)
        if (!rendererLoadTexture(&images[i], paths[i])) {
            prologueViewShutdown();
            return false;
        }
    return true;
}

void prologueViewShutdown(void)
{
    for (unsigned i = 0; i < TEXTURES; ++i) rendererFreeTexture(&images[i]);
}

bool prologueViewTop(const PrologueSnapshot *state, float eye)
{
    if (!state) return false;
    bool ok = picture(SOLID, 0, 0, 400, 240, 1, 0xff000000u);
    const float backgroundShift = -1.25f * eye;
    if (state->background == PROLOGUE_BG_WOODS || state->background == PROLOGUE_BG_IWANAKO)
        ok = picture(state->background == PROLOGUE_BG_WOODS ? WOODS : IWANAKO,
                     state->bgX + backgroundShift, state->bgY, state->bgWidth, state->bgHeight,
                     1, 0xffffffffu) && ok;
    if (state->snow && state->background != PROLOGUE_BG_BLACK)
        ok = snowfall(state->visualTime, eye) && ok;
    if (state->heartOpacity > 0)
        ok = picture(HEART, state->heartX, state->heartY, state->heartWidth, state->heartHeight,
                     state->heartOpacity, 0xffffffffu) && ok;
    if (state->passoutProgress > 0)
        ok = rendererDrawMask(&images[PASSOUT], 0, 0, 400, 240, state->passoutProgress) && ok;
    if (state->backUpperWhite > 0)
        ok = picture(SOLID, 0, 0, 400, 240, state->backUpperWhite, 0xffffffffu) && ok;
    if (state->backUpperBlack > 0)
        ok = picture(SOLID, 0, 0, 400, 240, state->backUpperBlack, 0xff000000u) && ok;
    if (state->nvlOpacity > 0) {
        ok = picture(NVL, 0, 0, 400, 240, state->nvlOpacity, 0xffffffffu) && ok;
        float origins[2];
        if (!nvlOrigins(state, origins)) return false;
        for (unsigned i = 0; i < state->nvlCount && i < 2; ++i) {
            const char *value = state->nvlText[i];
            if (!value) continue;
            ok = menuViewText(value, 10, origins[i], 380, false, state->nvlOpacity,
                              false, 0xffffffffu, eye, state->nvlVisible[i]) && ok;
        }
    }
    if (state->whiteOpacity > 0)
        ok = picture(SOLID, 0, 0, 400, 240, state->whiteOpacity, 0xffffffffu) && ok;
    if (state->blackOpacity > 0)
        ok = picture(SOLID, 0, 0, 400, 240, state->blackOpacity, 0xff000000u) && ok;
    return ok;
}

bool prologueViewBottom(const PrologueSnapshot *state, MenuLanguage language)
{
    if (!state) return false;
    bool ok = picture(SOLID, 0, 0, 320, 240, 1, 0xff000000u);
    ok = menuViewPaperBottom() && ok;
    if (state->backLowerWhite > 0)
        ok = picture(SOLID, 0, 0, 320, 240, state->backLowerWhite, 0xffffffffu) && ok;
    if (state->backLowerBlack > 0)
        ok = picture(SOLID, 0, 0, 320, 240, state->backLowerBlack, 0xff000000u) && ok;
    if (state->textboxOpacity > 0) {
        ok = picture(BOTTOM, -96, -8, 512, 256, state->textboxOpacity, 0xffffffffu) && ok;
        if (state->speaker && *state->speaker) {
            char label[256];
            const int length = snprintf(label, sizeof label, "%c%s%c", TEXT_BOLD_ON, state->speaker, TEXT_BOLD_OFF);
            if (length < 0 || (size_t)length >= sizeof label) return false;
            const uint32_t color = !strcmp(state->speaker, "Hisao") ? 0xff769262u : 0xffffffffu;
            ok = menuViewText(label, 10, 49, 160, false, state->textboxOpacity, false, color, 0, SIZE_MAX) && ok;
        }
        ok = menuViewText(state->text, 14, 77.5f, 298, false, state->textboxOpacity,
                          false, 0xffffffffu, 0, state->visibleGlyphs) && ok;
    }
    ok = menuViewButtonPaper(&images[BUTTON], 12.5f, 195, 125, 30, 1, state->menuPressed) && ok;
    ok = menuViewText(menuText(language, MENU_TEXT_MENU_BUTTON), 12.5f, 201, 125,
                      false, 1, true, 0xff000000u, 0, SIZE_MAX) && ok;
    if (state->lowerWhite > 0)
        ok = picture(SOLID, 0, 0, 320, 240, state->lowerWhite, 0xffffffffu) && ok;
    if (state->lowerBlack > 0)
        ok = picture(SOLID, 0, 0, 320, 240, state->lowerBlack, 0xff000000u) && ok;
    return ok;
}

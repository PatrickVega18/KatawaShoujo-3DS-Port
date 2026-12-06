#ifndef KS_MENU_VIEW_H
#define KS_MENU_VIEW_H
#include <stdbool.h>
#include <stddef.h>
#include "core/menu/menu.h"
#include "platform/3ds/saves.h"
#include "platform/3ds/renderer.h"
#include "core/narrativa/dialogue_history.h"

static inline bool menuViewButtonPaper(const RenderTexture *paper, float x, float y,
                                       float width, float height, float alpha, bool pressed)
{
    if (!paper || !paper->loaded) return false;
    /* Sólo apretamos el centro... si el filtro lineal escala todo el papel, se come el borde finito. */
    const float edge = 8;
    const float sourceWidth = (float)paper->sub.width, sourceHeight = (float)paper->sub.height;
    const uint32_t tint = pressed ? 0xffd9d9d9u : 0xffffffffu;
    const Tex3DS_SubTexture left = rendererSubRect(paper, 0, 0, edge, sourceHeight);
    const Tex3DS_SubTexture middle = rendererSubRect(paper, edge, 0, sourceWidth - 2 * edge, sourceHeight);
    const Tex3DS_SubTexture right = rendererSubRect(paper, sourceWidth - edge, 0, edge, sourceHeight);
    bool ok = rendererDraw(paper, &left, NULL, NULL, x, y, edge, height, 0, alpha, tint);
    ok = rendererDraw(paper, &middle, NULL, NULL, x + edge, y, width - 2 * edge, height, 0, alpha, tint) && ok;
    return rendererDraw(paper, &right, NULL, NULL, x + width - edge, y, edge, height, 0, alpha, tint) && ok;
}

bool menuViewInit(void);
void menuViewShutdown(void);
void menuViewSetSlot(const GameSave *save, unsigned slot);
void menuViewSetSlots(const GameSave slots[SAVE_SLOT_COUNT]);
/* El frame anterior tiene que estar sincronizado... después recién leemos los recursos de Extras. */
bool menuViewPrepareExtras(const MenuSnapshot *state);
/* El historial lee texto al abrirlo o desplazarse... al dibujar, nada de leer archivos. */
bool menuViewPrepareHistory(const MenuSnapshot *state, const DialogueHistory *history);
bool menuViewTop(const MenuSnapshot *state, const GameSave slots[SAVE_SLOT_COUNT],
                 float eye, const char *notice);
bool menuViewBottom(const MenuSnapshot *state, const char *notice);
bool menuViewText(const char *value, float x, float y, float width, bool small,
                  float alpha, bool centered, uint32_t rgba, float eye, size_t maxGlyphs);
bool menuViewNumber(unsigned number, float x, float y, float alpha);
typedef struct { float x, y; uint16_t index; bool bold; } MenuHistoryGlyph;
bool menuViewPrepareHistoryLine(const char *text, MenuHistoryGlyph *glyphs, unsigned capacity, unsigned *count);
bool menuViewDrawHistoryLine(const MenuHistoryGlyph *glyphs, unsigned count,
                             float x, float y, float alpha, float eye);
bool menuViewGameBottom(const MenuSnapshot *state, uint32_t playedSeconds,
                        const char *scene, const char *music);
bool menuViewCurtain(float width, float opacity);
bool menuViewPaperBottom(void);
bool menuViewMonitor(const char *status, const char *memory, const char *timing);
#endif

#ifndef KS_EXTRAS_VIEW_H
#define KS_EXTRAS_VIEW_H

#include "core/menu/menu.h"
#include "platform/3ds/renderer.h"

typedef struct {
    const RenderTexture *panel, *popup, *button, *track, *thumb, *frame, *chibis, *locked, *lockedTrack, *solid;
} ExtrasViewArt;

/* Primero esperamos a que la GPU termine de leer la caché anterior... recién ahí preparamos o liberamos. */
bool extrasViewPrepare(const ExtrasSnapshot *state);
void extrasViewRelease(void);
bool extrasViewTop(const MenuSnapshot *menu, const ExtrasViewArt *art, float offset);
bool extrasViewBottom(const MenuSnapshot *menu, const ExtrasViewArt *art);

#endif

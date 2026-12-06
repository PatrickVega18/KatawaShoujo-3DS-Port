#ifndef KS_HISTORY_VIEW_H
#define KS_HISTORY_VIEW_H
#include "core/menu/menu.h"
#include "core/narrativa/dialogue_history.h"
#include "platform/3ds/renderer.h"
bool historyViewPrepare(const MenuSnapshot *state, const DialogueHistory *history);
bool historyViewTop(const MenuSnapshot *state, const RenderTexture *paper, float offset);
bool historyViewBottom(const MenuSnapshot *state, const RenderTexture *button,
                       const RenderTexture *track, const RenderTexture *thumb);
#endif

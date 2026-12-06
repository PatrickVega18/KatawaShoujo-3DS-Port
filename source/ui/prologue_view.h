#ifndef KS_PROLOGUE_VIEW_H
#define KS_PROLOGUE_VIEW_H

#include "core/narrativa/prologue.h"

bool prologueViewInit(void);
void prologueViewShutdown(void);
bool prologueViewTop(const PrologueSnapshot *state, float eye);
bool prologueViewBottom(const PrologueSnapshot *state, MenuLanguage language);

#endif

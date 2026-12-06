#ifndef KS_PROLOGUE_MIGRATION_H
#define KS_PROLOGUE_MIGRATION_H
#include "save_format.h"

bool prologueMigrateV2(Prologue *game, const PrologueState *legacy, MenuLanguage language);
void prologueUpdateCovers(PrologueState *state);
#endif

#ifndef KS_DIALOGUE_HISTORY_CONTENT_H
#define KS_DIALOGUE_HISTORY_CONTENT_H

#include "core/narrativa/dialogue_history.h"

typedef struct {
    char speaker[129];
    char text[4097];
} DialogueHistoryText;

/* Aquí sólo miramos el texto... el banco, sus ventanas y los relojes del juego se quedan como estaban. */
bool dialogueHistoryRead(const DialogueHistoryEntry *entry, DialogueHistoryText *out);
void dialogueHistoryResetLookup(void);

#endif

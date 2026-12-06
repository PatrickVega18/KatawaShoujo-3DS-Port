#ifndef KS_DIALOGUE_HISTORY_H
#define KS_DIALOGUE_HISTORY_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define DIALOGUE_HISTORY_LIMIT 250u

typedef struct {
    uint32_t sceneId, nodeId, textId;
    uint16_t language, part;
} DialogueHistoryEntry;

typedef struct {
    uint32_t first, count;
    DialogueHistoryEntry entries[DIALOGUE_HISTORY_LIMIT];
} DialogueHistory;

static inline void dialogueHistoryReset(DialogueHistory *history)
{
    if (history) memset(history, 0, sizeof *history);
}

static inline const DialogueHistoryEntry *dialogueHistoryAt(const DialogueHistory *history, unsigned index)
{
    if (!history || history->first >= DIALOGUE_HISTORY_LIMIT ||
        history->count > DIALOGUE_HISTORY_LIMIT || index >= history->count) return NULL;
    return &history->entries[(history->first + index) % DIALOGUE_HISTORY_LIMIT];
}

static inline bool dialogueHistoryValid(const DialogueHistory *history)
{
    if (!history || history->first >= DIALOGUE_HISTORY_LIMIT || history->count > DIALOGUE_HISTORY_LIMIT) return false;
    for (unsigned i = 0; i < history->count; ++i) {
        const DialogueHistoryEntry *entry = dialogueHistoryAt(history, i);
        if ((entry->sceneId != 1 && entry->sceneId != 2) || !entry->nodeId || !entry->textId ||
            entry->language > 1 || entry->part > 2 || (entry->sceneId == 1 && entry->part)) return false;
    }
    return true;
}

// Acá sólo nos pasan lo que sí se jugó... no le inventemos recuerdos a Hisao.
static inline void dialogueHistoryPush(DialogueHistory *history, DialogueHistoryEntry entry)
{
    if (!history) return;
    const unsigned index = (history->first + history->count) % DIALOGUE_HISTORY_LIMIT;
    history->entries[index] = entry;
    if (history->count < DIALOGUE_HISTORY_LIMIT) ++history->count;
    else history->first = (history->first + 1) % DIALOGUE_HISTORY_LIMIT;
}

#endif

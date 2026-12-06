#ifndef KS_SAVE_FORMAT_H
#define KS_SAVE_FORMAT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/menu/menu.h"
#include "core/narrativa/prologue.h"
#include "core/narrativa/story.h"
#include "core/narrativa/dialogue_history.h"
#include "core/settings.h"
#include "audio_state.h"
#include "thumbnail.h"

#define SAVE_SLOT_COUNT MENU_SLOT_COUNT
#define SAVE_LEGACY_BYTES 280
#define SAVE_LEGACY_PROLOGUE_BYTES 480
#define SAVE_LEGACY_PROLOGUE_REVISION 0x05f736f6u
#define SAVE_PRE_CAPTURE_BYTES 528
#define SAVE_PRE_VARIABLES_BYTES 2932
#define SAVE_PRE_STORY_BYTES 3060
#define SAVE_PRE_HISTORY_BYTES 4484
#define SAVE_FORMAT_VERSION 8
#define SAVE_FORMAT_BYTES (SAVE_PRE_HISTORY_BYTES + 4 + DIALOGUE_HISTORY_LIMIT * 16)
#define SETTINGS_LEGACY_BYTES 36
#define SETTINGS_FORMAT_VERSION 2
#define SETTINGS_FORMAT_BYTES 48

typedef struct {
    bool valid, unreadable;
    uint32_t sceneId, nodeId, playedSeconds;
    int64_t timestamp;
    uint64_t creationOrder;
    unsigned language;
    char sceneES[64], sceneEN[64], thumbnail[96];
    bool legacy, legacyPrologue;
    PrologueState prologue;
    StoryState story;
    AudioSnapshot audio;
    bool hasCapture;
    uint16_t capture[THUMBNAIL_PIXELS];
    DialogueHistory history;
} GameSave;

/* valid dice si pudimos leerla... para guardar una nueva no hace falta marcarlo antes. */
bool saveFormatEncode(uint8_t output[SAVE_FORMAT_BYTES], const GameSave *save,
                      uint64_t generation);
bool saveFormatDecode(const uint8_t *data, size_t size, GameSave *save,
                      uint64_t *generation);
bool settingsFormatEncode(uint8_t output[SETTINGS_FORMAT_BYTES], const GameSettings *settings,
                          uint64_t generation);
bool settingsFormatDecode(const uint8_t *data, size_t size, GameSettings *settings,
                          uint64_t *generation);
#endif

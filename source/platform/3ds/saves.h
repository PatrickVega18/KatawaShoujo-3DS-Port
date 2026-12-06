#ifndef KS_SAVES_H
#define KS_SAVES_H
#include "core/partidas/save_format.h"

bool savesInit(const char *directory);
void savesList(GameSave slots[SAVE_SLOT_COUNT]);
bool saveRead(unsigned slot, GameSave *save);
bool saveWrite(unsigned slot, const GameSave *save);
bool saveDelete(unsigned slot);
bool settingsRead(GameSettings *settings);
bool settingsWrite(const GameSettings *settings);
bool settingsReadLanguage(unsigned *language);
bool settingsWriteLanguage(unsigned language);
const char *savesError(void);
#endif

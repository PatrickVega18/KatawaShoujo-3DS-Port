#include "prologue_migration.h"
#include <math.h>

void prologueUpdateCovers(PrologueState *state)
{
    // Esta versión sólo añadió los negros y blancos de pantalla... los IDs y la historia guardada siguen siendo los mismos.
    if (state && state->revision == 0x71ddd3d1u) {
        state->revision = prologueContentRevision();
        if (state->nvlCount) state->backLowerBlack = 1;
    }
}

static void discardAudio(Prologue *game)
{
    PrologueAudio audio;
    while (prologueTakeAudio(game, &audio)) {}
}

bool prologueMigrateV2(Prologue *game, const PrologueState *legacy, MenuLanguage language)
{
    if (!game || !legacy || legacy->revision != SAVE_LEGACY_PROLOGUE_REVISION ||
        legacy->language > MENU_EN || language > MENU_EN || !legacy->dialogue ||
        legacy->visibleGlyphs != prologueContentGlyphs((MenuLanguage)legacy->language, legacy->dialogue) ||
        legacy->nvlCount > 2 || !isfinite(legacy->visualTime) || legacy->visualTime < 0)
        return false;
    Prologue prepared;
    if (!prologueInit(&prepared, language)) return false;
    for (unsigned step = 0; step < PROLOGUE_MAX_COMMANDS * 3; ++step) {
        const PrologueCommand *command = prologueContentCommand(prepared.state.commandId);
        if (!command || command->op == PROLOGUE_OPENING || command->op == PROLOGUE_END ||
            command->op == PROLOGUE_AWAIT) return false;
        if (command->op == PROLOGUE_SAY && command->text == legacy->dialogue) {
            if (!prologueFinishForSave(&prepared)) return false;
            discardAudio(&prepared);
            const PrologueState *state = &prepared.state;
            if (state->background != legacy->background || state->snow != legacy->snow ||
                state->musicId != legacy->musicId || state->sfxId != legacy->sfxId ||
                state->nvlCount != legacy->nvlCount || state->zoomActive != legacy->zoomActive ||
                state->passoutActive != legacy->passoutActive ||
                fabsf(state->heartOpacity - legacy->heartOpacity) > .0001f ||
                fabsf(state->nvlOpacity - legacy->nvlOpacity) > .0001f) return false;
            for (unsigned i = 0; i < state->nvlCount; ++i)
                if (state->nvlDialogue[i] != legacy->nvlDialogue[i] ||
                    legacy->nvlVisible[i] != prologueContentGlyphs((MenuLanguage)legacy->language, legacy->nvlDialogue[i]))
                    return false;
            prepared.state.visualTime = legacy->visualTime;
            if (!prologueStateValid(&prepared.state)) return false;
            // Che, Codex... lo reconstruimos en memoria nomás. No toques el archivo ni vuelvas a disparar los sonidos XD.
            *game = prepared;
            return true;
        }
        if (!prologueStep(&prepared, command->op == PROLOGUE_SAY ? 0.0f : 3600.0f,
                          command->op == PROLOGUE_SAY)) return false;
        discardAudio(&prepared);
    }
    return false;
}

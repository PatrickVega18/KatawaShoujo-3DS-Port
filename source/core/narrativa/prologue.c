#include "prologue.h"
#include "core/settings.h"
#include "time_warp.h"

#include <math.h>
#include <string.h>

static float clamp01(float value) {
    return value < 0 ? 0 : value > 1 ? 1 : value;
}

static bool unit(float value) {
    return isfinite(value) && value >= 0 && value <= 1;
}

static bool clockValid(float value) { return isfinite(value) && value >= 0; }

static const PrologueGeometry *geometry(uint32_t id, PrologueOp op) {
    return id ? prologueContentGeometry(id, op) : NULL;
}

static float *cover(PrologueState *state, unsigned action, bool lower) {
    if (action == 5 || action == 6) return lower ? &state->backLowerBlack : &state->backUpperBlack;
    if (action == 7 || action == 8) return lower ? &state->backLowerWhite : &state->backUpperWhite;
    if (action == 1 || action == 2) return lower ? &state->lowerBlack : &state->upperBlack;
    if (action == 3 || action == 4) return lower ? &state->lowerWhite : &state->upperWhite;
    return NULL;
}

static void updateCover(PrologueState *state, const PrologueCommand *command, float progress) {
    for (unsigned screen = 0; screen < 2; ++screen) {
        const unsigned action = (command->resource >> (screen * 4)) & 15u;
        float *alpha = cover(state, action, screen != 0);
        const float from = screen ? state->coverFromLower : state->coverFromUpper;
        if (alpha) *alpha = from + (((action & 1u) ? 1.0f : 0.0f) - from) * progress;
    }
}

static float commandDuration(const PrologueCommand *command) {
    switch (command->op) {
        case PROLOGUE_DISSOLVE: case PROLOGUE_PAUSE: case PROLOGUE_COVER: return command->a;
        case PROLOGUE_WHITEOUT: return command->a + command->b + command->c;
        case PROLOGUE_HEART: case PROLOGUE_NVL: return command->b;
        default: return 0;
    }
}

static void commitScene(PrologueState *state) {
    if (!state->nextBackground) return;
    state->background = state->nextBackground;
    state->nextBackground = 0;
    if (state->background == PROLOGUE_BG_BLACK) {
        state->snow = 0;
        state->zoomActive = 0;
        state->heartOpacity = 0;
        state->passoutActive = 0;
        state->passoutTime = 0;
        state->textboxOpacity = 0;
    }
}

static bool queueAudio(Prologue *game, PrologueAudioType type, uint32_t resource,
                       float seconds, float volume, bool loop) {
    PrologueAudio *audio;
    if (game->audioCount == 16) return false;
    audio = &game->audio[(game->audioRead + game->audioCount) % 16];
    audio->type = type; audio->resource = resource;
    audio->seconds = seconds; audio->volume = volume;
    audio->loop = loop;
    ++game->audioCount;
    return true;
}

static bool resolveTechnical(PrologueState *state) {
    for (unsigned i = 0; i < PROLOGUE_MAX_COMMANDS; ++i) {
        const PrologueCommand *command = prologueContentCommand(state->commandId);
        if (!command) return false;
        if (command->op != PROLOGUE_VARIABLE && command->op != PROLOGUE_CHECK) return true;
        const unsigned index = command->resource;
        if (index >= PROLOGUE_VARIABLE_COUNT) return false;
        uint32_t target = command->next;
        if (command->op == PROLOGUE_VARIABLE) {
            const int64_t value = (command->b == 1 ? (int64_t)state->variables[index] : 0) +
                (int32_t)command->a;
            if (value < -PROLOGUE_VARIABLE_LIMIT || value > PROLOGUE_VARIABLE_LIMIT) return false;
            state->variables[index] = (int32_t)value;
        } else {
            const int32_t left = state->variables[index], right = (int32_t)command->a;
            bool result;
            switch ((unsigned)command->b) {
                case 0: result = left == right; break;
                case 1: result = left != right; break;
                case 2: result = left < right; break;
                case 3: result = left <= right; break;
                case 4: result = left > right; break;
                case 5: result = left >= right; break;
                default: return false;
            }
            target = result ? command->next : command->text;
        }
        // Las condiciones se resuelven de una... no vamos a dibujar un cuadro por cada pregunta xd.
        state->commandId = target;
        state->entered = 0;
        state->elapsed = 0;
    }
    return false;
}

static bool nextCommand(PrologueState *state, const PrologueCommand *command) {
    if (!command->next) return false;
    state->commandId = command->next;
    state->entered = 0;
    state->elapsed = 0;
    return resolveTechnical(state);
}

static void tick(PrologueState *state, float seconds) {
    const PrologueCommand *command = prologueContentCommand(state->commandId);
    // La caja sigue el tiempo de la escena... pasar por una condición no la apaga.
    if (command && command->op != PROLOGUE_SAY)
        state->textboxOpacity = fmaxf(0, state->textboxOpacity - seconds / .2f);
    state->visualTime += seconds;
    if (state->zoomActive) {
        const PrologueGeometry *zoom = geometry(state->zoomId, PROLOGUE_BG_ZOOM);
        state->bgTime += seconds;
        if (zoom && state->bgTime > zoom->c) state->bgTime = zoom->c;
    }
    if (state->passoutActive) {
        state->passoutTime += seconds;
        if (state->passoutTime > state->passoutDuration) state->passoutTime = state->passoutDuration;
    }
}

static bool enter(Prologue *game, const PrologueCommand *command) {
    PrologueState *state = &game->state;
    switch (command->op) {
        case PROLOGUE_SCENE:
            state->nextBackground = command->resource;
            if (command->b != 0) commitScene(state);
            break;
        case PROLOGUE_SNOW: state->snow = command->a != 0; break;
        case PROLOGUE_DISSOLVE:
            commitScene(state);
            state->coverFromUpper = state->upperBlack;
            state->coverFromLower = state->lowerBlack;
            break;
        case PROLOGUE_COVER: {
            float *upper = cover(state, command->resource & 15u, false);
            float *lower = cover(state, (command->resource >> 4) & 15u, true);
            state->coverFromUpper = upper ? *upper : 0;
            state->coverFromLower = lower ? *lower : 0;
            break;
        }
        case PROLOGUE_BG_SIZE:
            state->sizeId = command->id; state->zoomId = state->zoomActive = 0; state->bgTime = 0;
            break;
        case PROLOGUE_BG_POSITION: state->positionId = command->id; break;
        case PROLOGUE_BG_ZOOM:
            state->zoomId = command->id; state->zoomActive = 1; state->bgTime = 0;
            break;
        case PROLOGUE_VFX_SIZE: state->heartSizeId = command->id; break;
        case PROLOGUE_VFX_POSITION: state->heartPositionId = command->id; break;
        case PROLOGUE_WHITEOUT:
            if (!queueAudio(game, PROLOGUE_AUDIO_SOUND, 5, 0, 1, false)) return false;
            state->sfxId = 5;
            if (command->a == 0) commitScene(state);
            break;
        case PROLOGUE_MUSIC:
            if (!queueAudio(game, PROLOGUE_AUDIO_MUSIC, command->resource, command->a, command->b, true)) return false;
            state->musicId = command->resource;
            break;
        case PROLOGUE_STOP_MUSIC:
            /* Conservamos qué pista era... uno puede guardar a mitad del fundido XD. */
            if (!queueAudio(game, PROLOGUE_AUDIO_STOP_MUSIC, state->musicId, command->a, 0, false)) return false;
            break;
        case PROLOGUE_SOUND:
            if (!queueAudio(game, PROLOGUE_AUDIO_SOUND, command->resource, 0, command->b, command->c != 0)) return false;
            state->sfxId = command->resource;
            break;
        case PROLOGUE_STOP_SOUND:
            if (!queueAudio(game, PROLOGUE_AUDIO_STOP_SOUND, state->sfxId, 0, 0, false)) return false;
            state->sfxId = 0;
            break;
        case PROLOGUE_HEART: state->heartFrom = state->heartOpacity; break;
        case PROLOGUE_SAY:
            state->dialogue = command->text;
            state->visibleGlyphs = 0;
            state->textTime = 0;
            state->textboxOpacity = command->resource ? 0.0f : 1.0f;
            if (command->resource) {
                if (state->nvlCount == 2) return false;
                state->nvlDialogue[state->nvlCount] = command->text;
                state->nvlVisible[state->nvlCount] = 0;
                ++state->nvlCount;
            }
            break;
        case PROLOGUE_PASSOUT:
            state->passoutActive = 1;
            state->passoutTime = 0;
            state->passoutDuration = command->a;
            break;
        case PROLOGUE_NVL:
            state->nvlFrom = state->nvlOpacity;
            state->textboxOpacity = 0;
            break;
        case PROLOGUE_NVL_CLEAR:
            state->nvlCount = 0;
            memset(state->nvlDialogue, 0, sizeof state->nvlDialogue);
            memset(state->nvlVisible, 0, sizeof state->nvlVisible);
            state->dialogue = state->visibleGlyphs = 0;
            state->textTime = 0;
            break;
        case PROLOGUE_OPENING:
            state->openingWaiting = 1;
            game->openingRequest = true;
            break;
        case PROLOGUE_END: state->finished = 1; break;
        default: break;
    }
    state->entered = 1;
    return command->op != PROLOGUE_SAY || prologueHistoryCurrent(game);
}

void prologueSetHistory(Prologue *game, DialogueHistory *history) {
    if (game) game->history = history;
}

bool prologueHistoryCurrent(Prologue *game) {
    if (!game) return false;
    if (!game->history || !game->state.entered || !game->state.dialogue) return true;
    const PrologueCommand *command = prologueContentCommand(game->state.commandId);
    if (!command) return false;
    if (command->op != PROLOGUE_SAY) return true;
    if (!dialogueHistoryValid(game->history)) return false;
    const DialogueHistoryEntry entry = {1, game->state.commandId, game->state.dialogue,
        (uint16_t)game->state.language, 0};
    const DialogueHistoryEntry *last = game->history->count ?
        dialogueHistoryAt(game->history, game->history->count - 1) : NULL;
    if (last && last->sceneId == entry.sceneId && last->nodeId == entry.nodeId && last->textId == entry.textId) {
        game->history->entries[(game->history->first + game->history->count - 1) % DIALOGUE_HISTORY_LIMIT].language =
            entry.language;
    } else dialogueHistoryPush(game->history, entry);
    return true;
}

bool prologueInit(Prologue *game, MenuLanguage language) {
    if (!game || (unsigned)language > MENU_EN || !prologueContentRevision()) return false;
    memset(game, 0, sizeof *game);
    game->textSpeed = SETTINGS_TEXT_NORMAL;
    game->state.revision = prologueContentRevision();
    game->state.commandId = prologueContentFirst();
    game->state.language = (uint32_t)language;
    game->state.background = PROLOGUE_BG_BLACK;
    game->state.upperBlack = game->state.lowerBlack = 1;
    return prologueStep(game, 0, false);
}

static bool finishStep(PrologueState *state, bool forced, const PrologueState *before,
                       float actualSeconds, bool passoutRestarted) {
    if (forced) {
        state->visualTime = before->visualTime + actualSeconds;
        if (state->zoomActive) {
            const PrologueGeometry *zoom = geometry(state->zoomId, PROLOGUE_BG_ZOOM);
            state->bgTime = (state->zoomId == before->zoomId ? before->bgTime : 0) + actualSeconds;
            if (zoom && state->bgTime > zoom->c) state->bgTime = zoom->c;
        }
        if (state->passoutActive) {
            state->passoutTime = (before->passoutActive && !passoutRestarted ? before->passoutTime : 0) + actualSeconds;
            if (state->passoutTime > state->passoutDuration) state->passoutTime = state->passoutDuration;
        }
    }
    return true;
}

bool prologueStep(Prologue *game, float seconds, bool advance) {
    PrologueState *state;
    const PrologueCommand *initial;
    unsigned iterations;
    bool mayAdvance, forced, passoutRestarted = false;
    float actualSeconds;
    PrologueState before;
    if (!game || !clockValid(seconds)) return false;
    state = &game->state;
    if (state->revision != prologueContentRevision() || !state->revision) return false;
    if (!resolveTechnical(state)) return false;
    initial = prologueContentCommand(state->commandId);
    mayAdvance = advance && initial &&
        (initial->op == PROLOGUE_SAY || initial->op == PROLOGUE_AWAIT) && state->entered;
    forced = advance && initial && (initial->flags & PROLOGUE_FORZADO) &&
        initial->op != PROLOGUE_SAY && initial->op != PROLOGUE_AWAIT;
    before = *state;
    actualSeconds = seconds;
    if (state->finished || state->openingWaiting) return true;
    for (iterations = 0; iterations < PROLOGUE_MAX_COMMANDS; ++iterations) {
        const PrologueCommand *loaded = prologueContentCommand(state->commandId);
        float duration = 0, consumed, progress;
        if (!loaded) return false;
        const PrologueCommand current = *loaded;
        const PrologueCommand *command = &current;
        if (!state->entered) {
            if (command->op == PROLOGUE_PASSOUT) passoutRestarted = true;
            if (!enter(game, command)) return false;
        }
        switch (command->op) {
            case PROLOGUE_SAY: {
                MenuLanguage language = (MenuLanguage)state->language;
                unsigned total = prologueContentGlyphs(language, command->text);
                const float authored = prologueContentSpeed(language, command->text);
                const float interval = gameSettingsTextInterval(authored,
                    game->textSpeedSet ? game->textSpeed : SETTINGS_TEXT_NORMAL);
                const float fullTime = authored * (float)total;
                if (mayAdvance) {
                    mayAdvance = false;
                    if (state->visibleGlyphs == total) {
                        if (!nextCommand(state, command)) return false;
                        continue;
                    }
                    state->visibleGlyphs = total;
                    state->textTime = fullTime;
                } else if (interval > 0) {
                    // Cambiar la velocidad no cambia las unidades de tiempo que tenía escrito el texto en el guion.
                    state->textTime = fminf(fullTime, state->textTime + seconds * (authored / interval));
                    const unsigned revealed = state->textTime < fullTime ? (unsigned)(state->textTime / authored) : total;
                    if (revealed > state->visibleGlyphs) state->visibleGlyphs = revealed;
                } else {
                    state->textTime = authored > 0 ? fullTime : state->textTime + seconds;
                    state->visibleGlyphs = total;
                }
                if (command->resource && state->nvlCount)
                    state->nvlVisible[state->nvlCount - 1] = state->visibleGlyphs;
                tick(state, seconds);
                return finishStep(state, forced, &before, actualSeconds, passoutRestarted);
            }
            case PROLOGUE_AWAIT:
                if (!mayAdvance) {
                    tick(state, seconds);
                    return finishStep(state, forced, &before, actualSeconds, passoutRestarted);
                }
                mayAdvance = false;
                if (!nextCommand(state, command)) return false;
                if (forced && (command->flags & PROLOGUE_ROW_END))
                    return finishStep(state, forced, &before, actualSeconds, passoutRestarted);
                continue;
            case PROLOGUE_OPENING: case PROLOGUE_END:
                return finishStep(state, forced, &before, actualSeconds, passoutRestarted);
            case PROLOGUE_DISSOLVE: case PROLOGUE_PAUSE: case PROLOGUE_COVER: duration = command->a; break;
            case PROLOGUE_WHITEOUT: duration = command->a + command->b + command->c; break;
            case PROLOGUE_HEART: case PROLOGUE_NVL: duration = command->b; break;
            default:
                if (!nextCommand(state, command)) return false;
                if (forced && (command->flags & PROLOGUE_ROW_END))
                    return finishStep(state, forced, &before, actualSeconds, passoutRestarted);
                continue;
        }
        consumed = duration > state->elapsed ? duration - state->elapsed : 0;
        if (!forced && consumed > seconds) consumed = seconds;
        if (command->op == PROLOGUE_WHITEOUT && state->nextBackground &&
            state->elapsed < command->a && state->elapsed + consumed >= command->a) {
            float beforePeak = command->a - state->elapsed;
            tick(state, beforePeak);
            commitScene(state);
            tick(state, consumed - beforePeak);
        } else tick(state, consumed);
        state->elapsed += consumed;
        seconds = forced ? 0 : seconds - consumed;
        progress = duration > 0 ? clamp01(state->elapsed / duration) : 1;
        if (command->op == PROLOGUE_WHITEOUT && state->elapsed >= command->a) commitScene(state);
        if (command->op == PROLOGUE_WHITEOUT) {
            const float elapsed = state->elapsed;
            state->upperWhite = command->a > 0 && elapsed < command->a ? elapsed / command->a :
                elapsed < command->a + command->b ? 1 :
                command->c > 0 ? 1 - clamp01((elapsed - command->a - command->b) / command->c) : 0;
        }
        if (command->op == PROLOGUE_DISSOLVE) {
            state->upperBlack = state->coverFromUpper * (1 - progress);
            state->lowerBlack = state->coverFromLower * (1 - progress);
        }
        if (command->op == PROLOGUE_COVER) updateCover(state, command, progress);
        if (command->op == PROLOGUE_HEART)
            state->heartOpacity = state->heartFrom + (command->a - state->heartFrom) * progress;
        if (command->op == PROLOGUE_NVL)
            state->nvlOpacity = state->nvlFrom + (command->a - state->nvlFrom) * progress;
        if (state->elapsed < duration) return finishStep(state, forced, &before, actualSeconds, passoutRestarted);
        if (!nextCommand(state, command)) return false;
        if (forced && (command->flags & PROLOGUE_ROW_END))
            return finishStep(state, forced, &before, actualSeconds, passoutRestarted);
    }
    return false;
}

bool prologueStateValid(const PrologueState *state) {
    const PrologueCommand *command;
    MenuLanguage language;
    unsigned index;
    if (!state || !state->revision || state->revision != prologueContentRevision() ||
        !(command = prologueContentCommand(state->commandId))) return false;
    const PrologueCommand current = *command;
    command = &current;
    if (state->entered > 1 ||
        state->language > MENU_EN || state->background > PROLOGUE_BG_BLACK ||
        state->nextBackground > PROLOGUE_BG_BLACK ||
        state->zoomActive > 1 || state->snow > 1 || state->passoutActive > 1 ||
        state->openingWaiting > 1 || state->finished > 1 || state->nvlCount > 2 ||
        state->musicId > 2 || state->sfxId > 5 || !clockValid(state->elapsed) ||
        !clockValid(state->visualTime) || !clockValid(state->bgTime) || !clockValid(state->textTime) ||
        !clockValid(state->passoutTime) || !clockValid(state->passoutDuration) || state->passoutDuration > 3600 ||
        state->passoutTime > state->passoutDuration ||
        !unit(state->heartOpacity) || !unit(state->heartFrom) || !unit(state->nvlOpacity) ||
        !unit(state->nvlFrom) || !unit(state->textboxOpacity) ||
        !unit(state->upperWhite) || !unit(state->lowerWhite) || !unit(state->upperBlack) || !unit(state->lowerBlack) ||
        !unit(state->coverFromUpper) || !unit(state->coverFromLower) ||
        !unit(state->backUpperWhite) || !unit(state->backLowerWhite) ||
        !unit(state->backUpperBlack) || !unit(state->backLowerBlack) ||
        (state->sizeId && !geometry(state->sizeId, PROLOGUE_BG_SIZE)) ||
        (state->positionId && !geometry(state->positionId, PROLOGUE_BG_POSITION)) ||
        (state->zoomId && !geometry(state->zoomId, PROLOGUE_BG_ZOOM)) ||
        (state->heartSizeId && !geometry(state->heartSizeId, PROLOGUE_VFX_SIZE)) ||
        (state->heartPositionId && !geometry(state->heartPositionId, PROLOGUE_VFX_POSITION))) return false;
    if ((state->zoomActive && !state->zoomId) ||
        (state->openingWaiting && (command->op != PROLOGUE_OPENING || !state->entered)) ||
        (state->finished && (command->op != PROLOGUE_END || !state->entered))) return false;
    if (state->zoomId && state->bgTime > geometry(state->zoomId, PROLOGUE_BG_ZOOM)->c) return false;
    const uint32_t flags = prologueContentFlagMask();
    for (index = 0; index < PROLOGUE_VARIABLE_COUNT; ++index)
        if (state->variables[index] < -PROLOGUE_VARIABLE_LIMIT ||
            state->variables[index] > PROLOGUE_VARIABLE_LIMIT ||
            ((flags & (1u << index)) && state->variables[index] != 0 && state->variables[index] != 1))
            return false;
    language = (MenuLanguage)state->language;
    if (state->dialogue) {
        unsigned total = prologueContentGlyphs(language, state->dialogue);
        if (!total || state->visibleGlyphs > total) return false;
    } else if (state->visibleGlyphs) return false;
    for (index = 0; index < 2; ++index) {
        if (index < state->nvlCount) {
            unsigned total = prologueContentGlyphs(language, state->nvlDialogue[index]);
            if (!total || state->nvlVisible[index] > total) return false;
        } else if (state->nvlDialogue[index] || state->nvlVisible[index]) return false;
    }
    if (command->op == PROLOGUE_SAY && state->entered && state->dialogue != command->text) return false;
    return true;
}

bool prologueRestore(Prologue *game, const PrologueState *state) {
    if (!game || !prologueStateValid(state)) return false;
    memset(game, 0, sizeof *game);
    game->state = *state;
    game->textSpeed = SETTINGS_TEXT_NORMAL;
    game->openingRequest = state->openingWaiting != 0;
    return true;
}

void prologueSetTextSpeed(Prologue *game, unsigned speed) {
    if (!game) return;
    game->textSpeed = speed <= SETTINGS_LEVEL_MAX ? speed : SETTINGS_TEXT_NORMAL;
    game->textSpeedSet = true;
}

bool prologueFinishForSave(Prologue *game) {
    Prologue prepared;
    unsigned iteration;
    if (!game || !prologueStateValid(&game->state)) return false;
    prepared = *game;
    for (iteration = 0; iteration < PROLOGUE_MAX_COMMANDS; ++iteration) {
        const PrologueCommand *command = prologueContentCommand(prepared.state.commandId);
        float duration = 0, remaining;
        if (!command || command->op == PROLOGUE_OPENING || prepared.state.openingWaiting) return false;
        if (command->op == PROLOGUE_SAY && prepared.state.entered) {
            MenuLanguage language = (MenuLanguage)prepared.state.language;
            prepared.state.visibleGlyphs = prologueContentGlyphs(language, command->text);
            prepared.state.textTime = prologueContentSpeed(language, command->text) * (float)prepared.state.visibleGlyphs;
            if (command->resource && prepared.state.nvlCount)
                prepared.state.nvlVisible[prepared.state.nvlCount - 1] = prepared.state.visibleGlyphs;
            break;
        }
        if (command->op == PROLOGUE_END || command->op == PROLOGUE_AWAIT) break;
        duration = commandDuration(command);
        remaining = duration > prepared.state.elapsed ? duration - prepared.state.elapsed : 0;
        if (!prologueStep(&prepared, remaining, false)) return false;
    }
    if (iteration == PROLOGUE_MAX_COMMANDS) return false;
    if (prepared.state.zoomActive) {
        const PrologueGeometry *zoom = geometry(prepared.state.zoomId, PROLOGUE_BG_ZOOM);
        if (!zoom) return false;
        prepared.state.bgTime = prepared.state.zoomId == game->state.zoomId ? game->state.bgTime : 0;
    }
    if (prepared.state.passoutActive)
        prepared.state.passoutTime = game->state.passoutActive ? game->state.passoutTime : 0;
    // Terminamos sólo las barreras... los efectos libres conservan su reloj y siguen por su cuenta.
    prepared.state.visualTime = game->state.visualTime;
    if (!prologueStateValid(&prepared.state)) return false;
    *game = prepared;
    return true;
}

static void rectangle(uint32_t sizeId, uint32_t positionId, uint32_t zoomId, float bgTime,
                      PrologueOp sizeOp, PrologueOp positionOp,
                      float defaultWidth, float *x, float *y, float *width, float *height) {
    PrologueGeometry size = {0}, position = {0}, zoom = {0};
    const PrologueGeometry *loaded = geometry(sizeId, sizeOp);
    if (loaded) size = *loaded;
    loaded = geometry(positionId, positionOp);
    if (loaded) position = *loaded;
    loaded = geometry(zoomId, PROLOGUE_BG_ZOOM);
    if (loaded) zoom = *loaded;
    *width = size.id ? size.a : defaultWidth;
    *height = size.id ? size.b : 240;
    if (zoom.id) {
        const float progress = zoom.c > 0 ? acdcWarp(bgTime / zoom.c) : 1;
        *width += (zoom.a - *width) * progress;
        *height += (zoom.b - *height) * progress;
    }
    *x = (400 - *width) / 2 + (position.id ? position.a : 0);
    *y = (240 - *height) / 2 - (position.id ? position.b : 0);
}

PrologueSnapshot prologueSnapshot(const Prologue *game) {
    PrologueSnapshot result;
    const PrologueState *state;
    MenuLanguage language;
    unsigned index;
    memset(&result, 0, sizeof result);
    result.speaker = result.text = result.nvlText[0] = result.nvlText[1] = "";
    if (!game || !game->state.revision) return result;
    if (!prologueContentRevision()) { result.text = NULL; return result; }
    state = &game->state;
    if (!prologueStateValid(state)) { result.text = NULL; return result; }
    language = (MenuLanguage)state->language;
    const uint32_t next = state->nvlCount == 1 ? prologueContentNextNVLDialogue(state->nvlDialogue[0]) : 0;
    const uint32_t texts[4] = {state->dialogue, state->nvlDialogue[0], state->nvlDialogue[1], next};
    if (!prologueContentTextWindow(language, texts, 4)) { result.text = NULL; return result; }
    result.background = (PrologueBackground)state->background;
    result.visualTime = state->visualTime; result.bgTime = state->bgTime;
    result.snow = state->snow != 0; result.zoomActive = state->zoomActive != 0;
    result.heartOpacity = state->heartOpacity;
    result.passoutProgress = state->passoutActive ?
        state->passoutDuration > 0 ? clamp01(state->passoutTime / state->passoutDuration) : 1 : 0;
    result.whiteOpacity = state->upperWhite; result.blackOpacity = state->upperBlack;
    result.lowerWhite = state->lowerWhite; result.lowerBlack = state->lowerBlack;
    result.backUpperWhite = state->backUpperWhite; result.backLowerWhite = state->backLowerWhite;
    result.backUpperBlack = state->backUpperBlack; result.backLowerBlack = state->backLowerBlack;
    rectangle(state->sizeId, state->positionId, state->zoomId, state->bgTime,
              PROLOGUE_BG_SIZE, PROLOGUE_BG_POSITION, 480,
              &result.bgX, &result.bgY, &result.bgWidth, &result.bgHeight);
    rectangle(state->heartSizeId, state->heartPositionId, 0, 0,
              PROLOGUE_VFX_SIZE, PROLOGUE_VFX_POSITION, 450,
              &result.heartX, &result.heartY, &result.heartWidth, &result.heartHeight);
    result.textboxOpacity = state->textboxOpacity; result.nvlOpacity = state->nvlOpacity;
    result.speaker = prologueContentSpeaker(language, state->dialogue);
    result.text = prologueContentText(language, state->dialogue);
    result.visibleGlyphs = state->visibleGlyphs;
    result.totalGlyphs = prologueContentGlyphs(language, state->dialogue);
    result.nvlCount = state->nvlCount;
    for (index = 0; index < state->nvlCount && index < 2; ++index) {
        result.nvlText[index] = prologueContentText(language, state->nvlDialogue[index]);
        result.nvlVisible[index] = state->nvlVisible[index];
        result.nvlSpace[index] = prologueContentSpace(language, state->nvlDialogue[index]);
    }
    if (state->nvlCount == 1) {
        // Le guardamos sitio al segundo párrafo desde el inicio... que el primero no salga volando cuando llegue.
        if (next) {
            result.nvlText[1] = prologueContentText(language, next);
            result.nvlSpace[1] = prologueContentSpace(language, next);
        }
    }
    result.finished = state->finished != 0;
    result.openingWaiting = state->openingWaiting != 0;
    result.canSave = !state->openingWaiting && !game->audioCount;
    return result;
}

bool prologueTakeAudio(Prologue *game, PrologueAudio *audio) {
    if (!game || !audio || !game->audioCount) return false;
    *audio = game->audio[game->audioRead];
    game->audioRead = (game->audioRead + 1) % 16;
    --game->audioCount;
    if (!game->audioCount) game->audioRead = 0;
    return true;
}

bool prologueTakeOpening(Prologue *game) {
    if (!game || !game->openingRequest) return false;
    game->openingRequest = false;
    return true;
}

bool prologueFinishOpening(Prologue *game) {
    const PrologueCommand *command;
    if (!game || !game->state.openingWaiting ||
        !(command = prologueContentCommand(game->state.commandId)) || command->op != PROLOGUE_OPENING)
        return false;
    game->state.openingWaiting = 0;
    game->openingRequest = false;
    return nextCommand(&game->state, command) && prologueStep(game, 0, false);
}

#ifndef KS_PROLOGUE_H
#define KS_PROLOGUE_H

#include "content/prologue.h"
#include "dialogue_history.h"

/* Acá sólo van números... la partida los escribe uno por uno, no guarda direcciones de memoria. */
typedef struct {
    uint32_t revision, commandId, entered, language;
    uint32_t background, nextBackground, zoomActive, snow;
    uint32_t dialogue, visibleGlyphs, nvlCount, nvlDialogue[2], nvlVisible[2];
    uint32_t musicId, sfxId, passoutActive, openingWaiting, finished;
    float elapsed, visualTime, bgTime, textTime;
    float heartOpacity, heartFrom, passoutTime, nvlOpacity, nvlFrom;
    float textboxOpacity;
    uint32_t sizeId, positionId, zoomId;
    float upperWhite, lowerWhite, upperBlack, lowerBlack;
    float coverFromUpper, coverFromLower, passoutDuration;
    uint32_t heartSizeId, heartPositionId;
    int32_t variables[PROLOGUE_VARIABLE_COUNT];
    float backUpperWhite, backLowerWhite, backUpperBlack, backLowerBlack;
} PrologueState;

typedef enum {
    PROLOGUE_AUDIO_MUSIC, PROLOGUE_AUDIO_STOP_MUSIC, PROLOGUE_AUDIO_SOUND,
    PROLOGUE_AUDIO_STOP_SOUND
} PrologueAudioType;

typedef struct {
    PrologueAudioType type;
    uint32_t resource;
    float seconds, volume;
    bool loop;
} PrologueAudio;

typedef struct {
    PrologueState state;
    PrologueAudio audio[16];
    unsigned audioRead, audioCount, textSpeed;
    bool openingRequest, textSpeedSet;
    DialogueHistory *history;
} Prologue;

typedef struct {
    PrologueBackground background;
    float visualTime, bgTime, whiteOpacity, blackOpacity, heartOpacity;
    float passoutProgress, textboxOpacity, nvlOpacity;
    float bgX, bgY, bgWidth, bgHeight, lowerWhite, lowerBlack;
    float backUpperWhite, backLowerWhite, backUpperBlack, backLowerBlack;
    float heartX, heartY, heartWidth, heartHeight;
    bool snow, zoomActive, finished, openingWaiting, canSave, menuPressed;
    const char *speaker, *text;
    unsigned visibleGlyphs, totalGlyphs;
    unsigned nvlCount, nvlVisible[2], nvlSpace[2];
    const char *nvlText[2];
} PrologueSnapshot;

bool prologueInit(Prologue *game, MenuLanguage language);
void prologueSetHistory(Prologue *game, DialogueHistory *history);
bool prologueHistoryCurrent(Prologue *game);
/* El juego sigue detrás del menú... tocar sus botones no cuenta como avanzar el diálogo. */
bool prologueStep(Prologue *game, float seconds, bool advance);
bool prologueStateValid(const PrologueState *state);
bool prologueRestore(Prologue *game, const PrologueState *state);
void prologueSetTextSpeed(Prologue *game, unsigned speed);
/* Terminamos el efecto, pero ese mismo A no confirma también el diálogo. */
bool prologueFinishForSave(Prologue *game);
PrologueSnapshot prologueSnapshot(const Prologue *game);
bool prologueTakeAudio(Prologue *game, PrologueAudio *audio);
bool prologueTakeOpening(Prologue *game);
bool prologueFinishOpening(Prologue *game);

#endif

#ifndef KS_STORY_H
#define KS_STORY_H

#include "core/menu/menu.h"
#include "dialogue_history.h"
#include <stddef.h>
#include <stdint.h>

#define STORY_SPRITE_COUNT 5
#define STORY_MEDICAL_COUNT 8
#define STORY_NVL_LINES 16
#define STORY_VARIABLE_COUNT 32
#define STORY_AUDIO_COUNT 32
#define STORY_NO_SELECTION UINT32_MAX
#define STORY_DECISION_FADE_SECONDS .2f

typedef struct {
    uint32_t resource;
    float x, y, width, height, opacity;
} StoryImage;

typedef struct {
    StoryImage current, next;
    float clock, nextClock;
    uint32_t order;
    bool cropped, nextCropped, movingGeometry;
} StoryLayer;
enum { STORY_LAYER_FROM_CROP = 1u << 16, STORY_LAYER_TARGET_CROP = 1u << 17,
       STORY_LAYER_CROP_FADE_SHIFT = 18u };

/* Sólo números de 32 bits... cada uno va a la partida en su sitio, sin copiar toda la memoria. */
typedef struct {
    StoryImage current, next, from, target;
    uint32_t action, blocking;
    float elapsed, duration;
    float clock, nextClock;
    uint32_t order;
} StoryLayerState;

typedef struct { float from, target, elapsed, duration; } StoryTween;

typedef struct {
    uint32_t revision, nodeId, entered, language, finished;
    uint32_t dialogueId, visibleGlyphs, inlineIndex, selected, decision;
    uint32_t textMode, nvlPage, nvlCount, nvlClosing, videoWaiting, nvlNode[STORY_NVL_LINES];
    uint32_t nvlVisible[STORY_NVL_LINES];
    int32_t variables[STORY_VARIABLE_COUNT];
    float elapsed, visualTime, textTime, inlineWait, textboxOpacity, nvlOpacity;
    StoryLayerState background, sprites[STORY_SPRITE_COUNT];
    StoryTween covers[2][2][2];
    StoryTween shutters, eyes, timeFirst, timeSecond, timeBlack;
    uint32_t medicalNode, medicalSeed, saveLock;
    float medicalTime;
    uint32_t musicId, sfxId, sfxLoop;
    float musicVolume, sfxVolume, eventTime, sfxWait;
    StoryTween hands;
    uint32_t inlinePaused;
    uint32_t ambientId, ambientLoop;
    float ambientVolume;
} StoryState;

typedef enum {
    STORY_AUDIO_MUSIC, STORY_AUDIO_STOP_MUSIC, STORY_AUDIO_SOUND,
    STORY_AUDIO_STOP_SOUND, STORY_AUDIO_MUSIC_VOLUME, STORY_AUDIO_SOUND_VOLUME,
    STORY_AUDIO_AMBIENT_PLAY, STORY_AUDIO_AMBIENT_STOP, STORY_AUDIO_AMBIENT_VOLUME
} StoryAudioType;

typedef struct {
    StoryAudioType type;
    uint32_t resource;
    float seconds, volume;
    bool loop;
} StoryAudio;

typedef struct {
    StoryState state;
    StoryAudio audio[STORY_AUDIO_COUNT];
    unsigned audioRead, audioCount, textSpeed;
    bool videoRequest, textSpeedSet;
    bool presentationGuard, presentationPending;
    DialogueHistory *history;
} Story;

typedef struct {
    uint32_t nodeId; /* Esta identidad actual prepara la vista... no es otro dato para meter en el guardado. */
    StoryLayer background, sprites[STORY_SPRITE_COUNT];
    /* Arriba/abajo, detrás/delante, negro/blanco... ojo con cruzar las casillas. */
    float cover[2][2][2];
    float shutters, eyes, timeFirst, timeSecond, timeBlack, hands;
    bool shuttersOpening, eyesOpening;
    StoryImage medical[STORY_MEDICAL_COUNT];
    unsigned medicalCount;
    bool medicalActive;
    float medicalTime;
    float visualTime;
    uint32_t medicalSeed;
    MenuLanguage language;
    const char *speaker, *text;
    unsigned visibleGlyphs, totalGlyphs;
    bool centered;
    float textboxOpacity, nvlOpacity;
    /* Los párrafos alcanzados y la página completa reservada son cosas distintas... estos datos van a la vista, nunca al guardado. */
    unsigned nvlCount, nvlVisible[STORY_NVL_LINES];
    unsigned nvlReserveCount, nvlDeclaredLines[STORY_NVL_LINES];
    uint32_t nvlLayoutId; /* El primer ID de texto identifica la disposición de la página... así las letras no se mudan al llegar otro párrafo. */
    const char *nvlText[STORY_NVL_LINES];
    float nvlY[STORY_NVL_LINES];
    const char *options[5];
    unsigned optionCount, selected;
    float decisionOpacity; /* Esto sale de elapsed... no agranda StoryState ni el formato v6. */
    bool canSave, finished, menuPressed;
    bool timePassActive; /* Se calcula al pedir el estado... StoryState y el formato de guardado no crecen. */
    bool presentationPending; /* El último cuadro tiene que llegar a LCD antes de preparar la escena siguiente... con fe sola no alcanza XD. */
} StorySnapshot;

bool storyInit(Story *game, MenuLanguage language);
void storySetHistory(Story *game, DialogueHistory *history);
/* Al iniciar o cargar registramos el diálogo activo... si su grupo ya quedó al final del historial, no lo pegamos otra vez. */
bool storyHistoryCurrent(Story *game);
bool storyStep(Story *game, float seconds, bool advance);
/* Las vistas reales se apuntan a esta confirmación... una simulación sin pantalla no necesita reconocer cuadros. */
void storySetPresentationGuard(Story *game, bool enabled);
bool storyPresentationPending(const Story *game);
void storyPresented(Story *game);
bool storyTimePassActive(const Story *game);
bool storyChoose(Story *game, unsigned option);
void storySelect(Story *game, int direction);
/* Para leer el listado de partidas no necesitamos el guion en RAM... sería mucho trámite para mirar los slots. */
bool storyStateStoredValid(const StoryState *state);
bool storyStateValid(const StoryState *state);
bool storyRestore(Story *game, const StoryState *state);
bool storySetLanguage(Story *game, MenuLanguage language);
void storySetTextSpeed(Story *game, unsigned speed);
bool storyFinishForSave(Story *game);
/* Si text es NULL falló la ventana... los textos son prestados hasta el próximo snapshot, no son para llevárselos de recuerdo. */
StorySnapshot storySnapshot(const Story *game);
bool storyTakeAudio(Story *game, StoryAudio *audio);
bool storyTakeVideo(Story *game, uint32_t *resource);
bool storyFinishVideo(Story *game);
bool storyResumeAfterVideo(Story *game, uint32_t continuation);
const char *storySceneName(const Story *game, MenuLanguage language);

#endif

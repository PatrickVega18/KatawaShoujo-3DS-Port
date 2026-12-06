#ifndef KS_STORY_CONTENT_H
#define KS_STORY_CONTENT_H

#include "core/menu/menu.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define STORY_VARIABLE_COUNT 32
#define STORY_SPRITE_COUNT 5
#define STORY_OPTION_COUNT 5
#define STORY_MAX_NODES 4096
#define STORY_MAX_BANKS 32
#define STORY_MAX_TEXTS 8192
#define STORY_MAX_RESOURCES 1024
#define STORY_MAX_INLINE 128
#define STORY_TEXT_BYTES 524288

typedef enum {
    STORY_NODE_SAY, STORY_NODE_EVENT, STORY_NODE_CHECK,
    STORY_NODE_DECISION, STORY_NODE_VARIABLE, STORY_NODE_VIDEO, STORY_NODE_END
} StoryNodeKind;

typedef enum {
    STORY_VISUAL_NONE, STORY_VISUAL_VISIBLE, STORY_VISUAL_FADE_IN,
    STORY_VISUAL_FADE_OUT, STORY_VISUAL_SWITCH, STORY_VISUAL_MOVE,
    STORY_VISUAL_MOVE_FORCE, STORY_VISUAL_MOVE_FADE_IN,
    STORY_VISUAL_MOVE_FADE_OUT, STORY_VISUAL_ZOOM, STORY_VISUAL_SHAKE_Y,
    STORY_VISUAL_SHAKE_X, STORY_VISUAL_BOUNCE_Y, STORY_VISUAL_ORDER, STORY_VISUAL_CROP
} StoryVisualAction;

enum { STORY_VISUAL_ACTION_MASK = 255u, STORY_CURVE_SHIFT = 8u };
typedef enum {
    STORY_CURVE_LINEAR, STORY_CURVE_EASE, STORY_CURVE_EASE_IN,
    STORY_CURVE_EASE_OUT, STORY_CURVE_ACDC
} StoryCurve;

/* Esto mueve, acerca y recorta el dibujo... la textura se queda como estaba XD.
 * Origen y destino sólo cambian la geometría del dibujo, la textura conserva sus medidas.
 * ZOOM interpola centro y tamaño... el recorte es el viewport, no un rectángulo UV.
 * SHAKE_X/Y ponen la amplitud en toWidth y los ciclos en toHeight, sin pedir otra textura.
 * BOUNCE_Y sólo usa toWidth como amplitud para un salto parabólico que sí termina.
 * CROP interpola los dos rectángulos en texels de la PNG preparada y llena 400x240.
 * ORDER toca sólo la profundidad... va en flags con ORDER_SET | orden<<8. */
typedef struct {
    uint32_t resource, action, flags;
    float x, y, width, height, toX, toY, toWidth, toHeight, seconds;
} StoryVisual;
enum { STORY_VISUAL_SIZE = 1u, STORY_VISUAL_POSITION = 2u,
       STORY_VISUAL_TO_SIZE = 4u, STORY_VISUAL_TO_POSITION = 8u,
       STORY_VISUAL_ORDER_SET = 16u, STORY_VISUAL_ORDER_SHIFT = 8u,
       STORY_VISUAL_CROP_FADE_SHIFT = 16u };

typedef enum {
    STORY_AUDIO_NONE, STORY_AUDIO_PLAY, STORY_AUDIO_FADE_IN,
    STORY_AUDIO_FADE_OUT, STORY_AUDIO_VOLUME, STORY_AUDIO_LOOP, STORY_AUDIO_STOP,
    STORY_AUDIO_PLAY_IF_CHANGED, STORY_AUDIO_FADE_IN_IF_CHANGED
} StoryAudioAction;
enum { STORY_AUDIO_ACTION_MASK = 255u, STORY_AUDIO_AMBIENT = 256u,
       STORY_AUDIO_PRESERVE_VOLUME = 512u };

typedef struct {
    uint32_t resource, action;
    float seconds, volume;
} StoryMusic;

typedef enum {
    STORY_EFFECT_NONE, STORY_EFFECT_BLACK_IN, STORY_EFFECT_BLACK_OUT,
    STORY_EFFECT_WHITE_IN, STORY_EFFECT_WHITE_OUT,
    STORY_EFFECT_BACK_BLACK_IN, STORY_EFFECT_BACK_BLACK_OUT,
    STORY_EFFECT_BACK_WHITE_IN, STORY_EFFECT_BACK_WHITE_OUT,
    STORY_EFFECT_NVL_IN, STORY_EFFECT_NVL_OUT, STORY_EFFECT_CENTER_TEXT,
    STORY_EFFECT_MEDICAL, STORY_EFFECT_MEDICAL_OUT,
    STORY_EFFECT_PAN_IN, STORY_EFFECT_PAN_OUT,
    STORY_EFFECT_CLOSE_EYES, STORY_EFFECT_OPEN_EYES,
    STORY_EFFECT_TIME_IN, STORY_EFFECT_TIME_OUT,
    STORY_EFFECT_WAIT, STORY_EFFECT_SAVE_UNLOCK, STORY_EFFECT_AUTO,
    STORY_EFFECT_HANDS_IN, STORY_EFFECT_HANDS_OUT,
    STORY_EFFECT_WINDOW_HIDE, STORY_EFFECT_WINDOW_SHOW
} StoryEffect;

enum { STORY_AUTO = 1u, STORY_FORZADO = 2u, STORY_SFX_WAIT = 4u };
enum { STORY_TEXT_NVL = 1u, STORY_TEXT_CENTERED = 2u,
       STORY_TEXT_NEW_PAGE = 4u, STORY_TEXT_NO_WAIT = 8u };

typedef struct {
    uint32_t upper, lower, flags;
    float seconds, outSeconds, width, height, x, y;
    float lowerWidth, lowerHeight, lowerX, lowerY;
    StoryMusic sound;
} StoryEvent;

typedef struct {
    uint32_t id, next, kind, flags, text, decision, video, scene;
    uint32_t variable, comparison, trueNext, falseNext;
    int32_t value;
    StoryVisual background, sprites[STORY_SPRITE_COUNT];
    StoryMusic music;
    StoryEvent event;
} StoryNode;

typedef enum { STORY_INLINE_WAIT, STORY_INLINE_VISUAL, STORY_INLINE_SOUND, STORY_INLINE_RUN, STORY_INLINE_PAUSE } StoryInlineKind;

typedef struct {
    uint32_t glyph, kind, target;
    float seconds;
    StoryVisual visual;
    StoryMusic sound;
} StoryInline;

typedef struct {
    uint32_t next, variableMask, operation;
    int32_t value;
    uint32_t text;
} StoryOption;

typedef struct {
    uint32_t id, count;
    StoryOption options[STORY_OPTION_COUNT];
} StoryDecision;

typedef enum { STORY_RESOURCE_IMAGE, STORY_RESOURCE_MUSIC, STORY_RESOURCE_SOUND, STORY_RESOURCE_VIDEO } StoryResourceKind;

typedef struct {
    uint32_t id, kind;
    const char *path;
    uint32_t english;
} StoryResource;

bool storyContentLoad(const char *path);
/* Mientras leemos o validamos archivos podemos llamar a este ayudante... pero que no consulte ni cambie la historia. */
void storyContentSetLoadService(void (*service)(void));
typedef uint32_t StoryBank;
enum { STORY_BANK_NONE, STORY_BANK_DOCTOR, STORY_BANK_ACT1 };
bool storyContentLoadRoutes(const char *directory);
void storyContentUnloadRoutes(void);
uint32_t storyContentReleaseRevision(void);
StoryBank storyContentBankForNode(uint32_t id);
/* Buscamos el archivo de esa entrada sin activar ni preparar el banco... sólo vamos a mirar el texto. */
bool storyContentHistoryPath(uint32_t nodeId, char *path, size_t capacity);
/* Nos da 1 si lo leyó, 0 si es de otro banco y -1 si la entrada está mal... las ventanas activas ni tocarlas. */
int storyContentHistoryText(uint32_t nodeId, uint32_t textId, MenuLanguage language,
                           char *speaker, size_t speakerCapacity, char *text, size_t textCapacity);
StoryBank storyContentActiveBank(void);
StoryBank storyContentPendingBank(uint32_t id);
uint32_t storyContentBridgeNext(uint32_t videoNode);
bool storyContentBridgeWhite(uint32_t videoNode);
bool storyContentCompatibleRevision(uint32_t savedRevision);
bool storyContentHasNode(uint32_t id);
/* Mientras probamos el banco candidato, las consultas van a él... al confirmar se queda, al deshacer volvemos al de antes. */
bool storyContentBeginBank(StoryBank bank);
/* Seguimos otro enlace automático sin perder el banco que guardamos para volver si algo falla. */
bool storyContentContinueBank(StoryBank bank);
void storyContentEndBank(bool commit);
void storyContentUnload(void);
uint32_t storyContentRevision(void);
uint32_t storyContentFirst(void);
uint32_t storyContentFlagMask(void);
unsigned storyContentNodeCount(void);
/* Aquí sólo hay tres nodos a mano... si vas a pedir otros tres IDs, copia antes el valor que quieras conservar. */
const StoryNode *storyContentNode(uint32_t id);
const StoryDecision *storyContentDecision(uint32_t id);
const StoryResource *storyContentResource(uint32_t id);
const StoryResource *storyContentResourceForLanguage(uint32_t id, MenuLanguage language);
enum { STORY_UPCOMING_NODES = 64, STORY_UPCOMING_BYTES = 65536,
       STORY_UPCOMING_HOSPITAL_PETALS = 0x80000000u };
/* guion.idx no es obligatorio... si falta o está roto, devuelve 0 y el juego sigue por la carga normal. */
uint32_t storyContentBlock(uint32_t nodeId);
/* Al cambiar de nodo o idioma miramos las dos ramas por cercanía (BFS)... sin leer archivos ni ejecutar órdenes.
   En effects va 1u<<StoryEffect y el bit de pétalos... los IDs salen sin repetir y con el idioma ya resuelto. */
unsigned storyContentUpcoming(uint32_t nodeId, MenuLanguage language,
                              uint32_t *imageIds, unsigned capacity, uint32_t *effects);
const char *storyContentText(MenuLanguage language, uint32_t id);
const char *storyContentSpeaker(MenuLanguage language, uint32_t id);
const char *storyContentScene(MenuLanguage language, uint32_t id);
/* El texto del diálogo y el de quien habla se quedan fijados, hasta 23... duran hasta la siguiente ventana o la descarga. */
bool storyContentKeepTexts(MenuLanguage language, const uint32_t *ids, unsigned count);
unsigned storyContentMedicalCount(void);
const char *storyContentMedicalWord(MenuLanguage language, unsigned index);
unsigned storyContentGlyphs(MenuLanguage language, uint32_t id);
float storyContentSpeed(MenuLanguage language, uint32_t id);
float storyContentSpace(MenuLanguage language, uint32_t id);
unsigned storyContentInlineCount(MenuLanguage language, uint32_t id);
const StoryInline *storyContentInline(MenuLanguage language, uint32_t id, unsigned index);

#endif

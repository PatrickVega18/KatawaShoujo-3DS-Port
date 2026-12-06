#ifndef KS_PROLOGUE_CONTENT_H
#define KS_PROLOGUE_CONTENT_H

#include "core/menu/menu.h"
#include <stdbool.h>
#include <stdint.h>

#define PROLOGUE_MAX_COMMANDS 256
#define PROLOGUE_MAX_TEXTS 64
#define PROLOGUE_TEXT_BYTES 49152
#define PROLOGUE_VARIABLE_COUNT 32
#define PROLOGUE_VARIABLE_LIMIT 16777216

typedef enum {
    PROLOGUE_SCENE = 1, PROLOGUE_SNOW, PROLOGUE_DISSOLVE,
    PROLOGUE_WHITEOUT, PROLOGUE_MUSIC, PROLOGUE_STOP_MUSIC,
    PROLOGUE_SOUND, PROLOGUE_HEART, PROLOGUE_PAUSE, PROLOGUE_SAY,
    PROLOGUE_PASSOUT, PROLOGUE_NVL, PROLOGUE_NVL_CLEAR,
    PROLOGUE_OPENING, PROLOGUE_END,
    PROLOGUE_COVER, PROLOGUE_BG_SIZE, PROLOGUE_BG_POSITION,
    PROLOGUE_BG_ZOOM, PROLOGUE_AWAIT, PROLOGUE_STOP_SOUND,
    PROLOGUE_VFX_SIZE, PROLOGUE_VFX_POSITION,
    PROLOGUE_VARIABLE, PROLOGUE_CHECK
} PrologueOp;

enum { PROLOGUE_FORZADO = 1u, PROLOGUE_ROW_END = 2u, PROLOGUE_VARIABLE_FLAG = 4u };

typedef enum {
    PROLOGUE_BG_NONE, PROLOGUE_BG_WOODS, PROLOGUE_BG_IWANAKO,
    PROLOGUE_BG_BLACK
} PrologueBackground;

typedef struct {
    uint32_t id, next, op, resource, text;
    float a, b, c;
    uint32_t flags;
} PrologueCommand;

typedef struct {
    uint32_t id, op;
    float a, b, c;
} PrologueGeometry;

bool prologueContentLoad(const char *path);
/* Si cargamos otro bloque o soltamos éste... chau a sus referencias, ya no sirven. */
void prologueContentUnload(void);
uint32_t prologueContentRevision(void);
uint32_t prologueContentFirst(void);
uint32_t prologueContentFlagMask(void);
/* Esta ventana guarda tres comandos... copia el valor antes de pedir otros IDs o una consulta te lo puede pisar. */
const PrologueCommand *prologueContentCommand(uint32_t id);
/* Aquí quedan cinco geometrías activas sacadas de las órdenes... no guardamos las filas completas del guion. */
const PrologueGeometry *prologueContentGeometry(uint32_t id, PrologueOp op);
/* Fijamos hasta cuatro textos para preparar el snapshot y dibujarlo... que sigan ahí mientras los usamos.
   Si algo falla, se queda la ventana anterior.
   Las referencias duran hasta la siguiente ventana válida o hasta cargar o descargar el bloque.
   Lo que consultamos fuera de ella usa un hueco temporal compartido, sin sacar los textos fijados. */
bool prologueContentTextWindow(MenuLanguage language, const uint32_t *ids, unsigned count);
const char *prologueContentText(MenuLanguage language, uint32_t id);
const char *prologueContentSpeaker(MenuLanguage language, uint32_t id);
unsigned prologueContentGlyphs(MenuLanguage language, uint32_t id);
float prologueContentSpeed(MenuLanguage language, uint32_t id);
unsigned prologueContentSpace(MenuLanguage language, uint32_t id);
/* Miramos el siguiente párrafo sin ejecutar nada... así le reservamos sitio antes de dibujar. */
uint32_t prologueContentNextNVLDialogue(uint32_t textId);

#endif

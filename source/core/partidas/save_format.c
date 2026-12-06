#include "save_format.h"
#include <limits.h>
#include <math.h>
#include <string.h>

enum { HEADER_BYTES = 28, SAVE_KIND = 1, SETTINGS_KIND = 2,
       SAVE_AMBIENT_OFFSET = 3072 + sizeof(StoryState),
       SAVE_HISTORY_OFFSET = SAVE_PRE_HISTORY_BYTES - 4 };
_Static_assert(THUMBNAIL_PIXELS == 1200, "El formato 4 fija una captura de 1200 píxeles");
_Static_assert(PROLOGUE_VARIABLE_COUNT == 32, "El formato 5 fija treinta y dos variables");
_Static_assert(sizeof(StoryState) == 1368, "Revisar relojes, manos, pausas y ambiente del formato 7");
_Static_assert(sizeof(DialogueHistoryEntry) == 16, "El historial serializa referencias de dieciséis bytes");
_Static_assert(sizeof(DialogueHistory) == 4008, "El anillo conserva un presupuesto fijo de historial");
_Static_assert(SAVE_PRE_HISTORY_BYTES == 3116 + sizeof(StoryState), "El formato 7 permanece legible sin historial");
_Static_assert(SAVE_FORMAT_BYTES == 8488, "El formato 8 conserva 250 referencias y el mismo estado narrativo");
static const uint8_t signature[8] = {'K','S','3','D','S','A','V',0};

static void put16(uint8_t *data, uint16_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
}

static uint16_t get16(const uint8_t *data)
{
    return (uint16_t)((uint16_t)data[0] | (uint16_t)data[1] << 8);
}

static void put32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (i * 8));
}

static uint32_t get32(const uint8_t *p)
{
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= (uint32_t)p[i] << (i * 8);
    return value;
}

static int32_t getSigned32(const uint8_t *data)
{
    const uint32_t value = get32(data);
    return value > INT32_MAX ? (int32_t)((int64_t)value - INT64_C(4294967296)) : (int32_t)value;
}

static void put64(uint8_t *p, uint64_t value)
{
    for (unsigned i = 0; i < 8; ++i) p[i] = (uint8_t)(value >> (i * 8));
}

static uint64_t get64(const uint8_t *p)
{
    uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) value |= (uint64_t)p[i] << (i * 8);
    return value;
}

static uint32_t checksum(const uint8_t *data, size_t size)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static bool validText(const char *text, size_t capacity)
{
    const char *end = memchr(text, 0, capacity);
    if (!end) return false;
    const uint8_t *p = (const uint8_t *)text;
    const uint8_t *limit = (const uint8_t *)end;
    while (p < limit) {
        uint32_t codepoint = *p++;
        unsigned remaining;
        uint32_t minimum;
        if (codepoint < 0x80) continue;
        if (codepoint >= 0xc2 && codepoint <= 0xdf) {
            codepoint &= 0x1f; remaining = 1; minimum = 0x80;
        } else if (codepoint >= 0xe0 && codepoint <= 0xef) {
            codepoint &= 0x0f; remaining = 2; minimum = 0x800;
        } else if (codepoint >= 0xf0 && codepoint <= 0xf4) {
            codepoint &= 0x07; remaining = 3; minimum = 0x10000;
        } else return false;
        if ((size_t)(limit - p) < remaining) return false;
        while (remaining--) {
            if ((*p & 0xc0) != 0x80) return false;
            codepoint = (codepoint << 6) | (*p++ & 0x3f);
        }
        if (codepoint < minimum || codepoint > 0x10ffff ||
            (codepoint >= 0xd800 && codepoint <= 0xdfff)) return false;
    }
    return true;
}

static bool validMetadata(const GameSave *save)
{
    if (!save || save->language > 1 || save->timestamp < 0 ||
        !validText(save->sceneES, sizeof(save->sceneES)) ||
        !validText(save->sceneEN, sizeof(save->sceneEN)) ||
        !validText(save->thumbnail, sizeof(save->thumbnail))) return false;
    /* Guardamos la clave del recurso... nada de que el archivo nos mande abrir una ruta absoluta. */
    return save->thumbnail[0] != '/' && !strchr(save->thumbnail, ':') &&
           !strchr(save->thumbnail, '\\') && !strstr(save->thumbnail, "..");
}

static bool validPrologue(const PrologueState *state, bool legacyPrologue)
{
    const float times[] = {state->elapsed, state->visualTime, state->bgTime,
                          state->textTime, state->passoutTime, state->passoutDuration};
    const float opacities[] = {state->heartOpacity, state->heartFrom, state->nvlOpacity,
                              state->nvlFrom, state->textboxOpacity, state->upperWhite,
                              state->lowerWhite, state->upperBlack, state->lowerBlack,
                              state->coverFromUpper, state->coverFromLower,
                              state->backUpperWhite, state->backLowerWhite,
                              state->backUpperBlack, state->backLowerBlack};
    if (!state->revision || !state->commandId || state->language > 1 ||
        state->entered > 1 || state->background > PROLOGUE_BG_BLACK ||
        (state->nextBackground > PROLOGUE_BG_BLACK && state->nextBackground != 0x102) || state->zoomActive > 1 ||
        state->snow > 1 || state->nvlCount > 2 || state->musicId > 2 || state->sfxId > 5 ||
        state->passoutActive > 1 || state->openingWaiting > 1 || state->finished > 1 ||
        state->passoutDuration > 3600 ||
        (!legacyPrologue && state->passoutActive && state->passoutTime > state->passoutDuration))
        return false;
    for (unsigned i = 0; i < sizeof(times) / sizeof(times[0]); ++i)
        if (!isfinite(times[i]) || times[i] < 0 || times[i] > 31536000) return false;
    for (unsigned i = 0; i < sizeof(opacities) / sizeof(opacities[0]); ++i)
        if (!isfinite(opacities[i]) || opacities[i] < 0 || opacities[i] > 1) return false;
    for (unsigned i = 0; i < PROLOGUE_VARIABLE_COUNT; ++i)
        if (state->variables[i] < -PROLOGUE_VARIABLE_LIMIT ||
            state->variables[i] > PROLOGUE_VARIABLE_LIMIT) return false;
    return true;
}

static bool validSave(const GameSave *save, bool legacyPrologue)
{
    if (!validMetadata(save) || !audioStateValid(&save->audio) || !dialogueHistoryValid(&save->history)) return false;
    if (save->sceneId == 2)
        return !legacyPrologue && save->language == save->story.language &&
               save->nodeId == save->story.nodeId && storyStateStoredValid(&save->story);
    return save->sceneId == 1 && validPrologue(&save->prologue, legacyPrologue) &&
           save->language == save->prologue.language && save->nodeId == save->prologue.commandId;
}

static void header(uint8_t *data, size_t size, unsigned kind, uint64_t generation)
{
    memset(data, 0, size);
    memcpy(data, signature, sizeof(signature));
    put32(data + 8, kind == SAVE_KIND ? SAVE_FORMAT_VERSION : SETTINGS_FORMAT_VERSION);
    put32(data + 12, kind);
    put64(data + 16, generation);
    put32(data + 24, (uint32_t)(size - HEADER_BYTES - 4));
}

static bool validHeader(const uint8_t *data, size_t size, size_t expected, unsigned kind,
                        unsigned version)
{
    return data && size == expected && !memcmp(data, signature, sizeof(signature)) &&
           get32(data + 8) == version && get32(data + 12) == kind &&
           get64(data + 16) != 0 && get32(data + 24) == size - HEADER_BYTES - 4 &&
           get32(data + size - 4) == checksum(data, size - 4);
}

static void putFloat(uint8_t *data, float value)
{
    uint32_t bits;
    _Static_assert(sizeof(float) == 4, "El formato necesita float IEEE de 32 bits");
    memcpy(&bits, &value, sizeof(bits));
    put32(data, bits);
}

static float getFloat(const uint8_t *data)
{
    const uint32_t bits = get32(data);
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

/* Este orden viene del formato 3... no volcamos el struct con su relleno. Si lees esto a las 3am, no lo improvises XD. */
#define PROLOGUE_INTEGERS(X) \
    X(revision) X(commandId) X(entered) X(language) \
    X(background) X(nextBackground) X(zoomActive) X(snow) \
    X(dialogue) X(visibleGlyphs) X(nvlCount) X(nvlDialogue[0]) X(nvlDialogue[1]) \
    X(nvlVisible[0]) X(nvlVisible[1]) X(musicId) X(sfxId) \
    X(passoutActive) X(openingWaiting) X(finished)
#define PROLOGUE_FLOATS(X) \
    X(elapsed) X(visualTime) X(bgTime) X(textTime) X(heartOpacity) X(heartFrom) \
    X(passoutTime) X(nvlOpacity) X(nvlFrom) X(textboxOpacity)
#define PROLOGUE_GEOMETRY(X) X(sizeId) X(positionId) X(zoomId)
#define PROLOGUE_COVERS(X) \
    X(upperWhite) X(lowerWhite) X(upperBlack) X(lowerBlack) \
    X(coverFromUpper) X(coverFromLower) X(passoutDuration)
#define PROLOGUE_HEART_GEOMETRY(X) X(heartSizeId) X(heartPositionId)

static void encodePrologue(uint8_t *data, const PrologueState *state)
{
    unsigned offset = 0;
#define PUT_INTEGER(field) put32(data + offset, state->field); offset += 4;
    PROLOGUE_INTEGERS(PUT_INTEGER)
#define PUT_FLOAT(field) putFloat(data + offset, state->field); offset += 4;
    PROLOGUE_FLOATS(PUT_FLOAT)
    PROLOGUE_GEOMETRY(PUT_INTEGER)
    PROLOGUE_COVERS(PUT_FLOAT)
    PROLOGUE_HEART_GEOMETRY(PUT_INTEGER)
#undef PUT_INTEGER
#undef PUT_FLOAT
}

static void decodePrologue(const uint8_t *data, PrologueState *state, bool geometry)
{
    unsigned offset = 0;
#define GET_INTEGER(field) state->field = get32(data + offset); offset += 4;
    PROLOGUE_INTEGERS(GET_INTEGER)
#define GET_FLOAT(field) state->field = getFloat(data + offset); offset += 4;
    PROLOGUE_FLOATS(GET_FLOAT)
    if (geometry) {
        PROLOGUE_GEOMETRY(GET_INTEGER)
        PROLOGUE_COVERS(GET_FLOAT)
        PROLOGUE_HEART_GEOMETRY(GET_INTEGER)
    }
#undef GET_INTEGER
#undef GET_FLOAT
}

static void encodeTrack(uint8_t *data, const AudioTrackState *state, bool sound)
{
    put64(data, 0);
    putFloat(data + 8, state->gain);
    putFloat(data + 12, state->fadeStart);
    putFloat(data + 16, state->fadeTarget);
    putFloat(data + 20, state->fadeElapsed);
    putFloat(data + 24, state->fadeDuration);
    put32(data + 28, state->playing && (!sound || state->looping));
    put32(data + 32, state->looping);
    put32(data + 36, state->stopAtFadeEnd);
}

static void decodeTrack(const uint8_t *data, AudioTrackState *state)
{
    state->frame = 0;
    state->gain = getFloat(data + 8);
    state->fadeStart = getFloat(data + 12);
    state->fadeTarget = getFloat(data + 16);
    state->fadeElapsed = getFloat(data + 20);
    state->fadeDuration = getFloat(data + 24);
    state->playing = get32(data + 28);
    state->looping = get32(data + 32);
    state->stopAtFadeEnd = get32(data + 36);
}

/* Todos los miembros van en palabras de 32 bits y little endian... byte de menor peso primero, sin cambiar ese orden. */
static void encodeStory(uint8_t *data, const StoryState *state)
{
    uint32_t words[sizeof(StoryState) / 4];
    _Static_assert(sizeof(StoryState) % 4 == 0, "Revisar el formato narrativo de partida");
    memcpy(words, state, sizeof *state);
    for (unsigned i = 0; i < sizeof words / sizeof words[0]; ++i) put32(data + i * 4, words[i]);
}

static void decodeStory(const uint8_t *data, StoryState *state)
{
    uint32_t words[sizeof(StoryState) / 4];
    for (unsigned i = 0; i < sizeof words / sizeof words[0]; ++i) words[i] = get32(data + i * 4);
    memcpy(state, words, sizeof *state);
}

static void encodeHistory(uint8_t *data, const DialogueHistory *history)
{
    put32(data, history->count);
    for (unsigned i = 0; i < history->count; ++i) {
        const DialogueHistoryEntry *entry = dialogueHistoryAt(history, i);
        uint8_t *record = data + 4 + i * 16;
        put32(record, entry->sceneId);
        put32(record + 4, entry->nodeId);
        put32(record + 8, entry->textId);
        put16(record + 12, entry->language);
        put16(record + 14, entry->part);
    }
}

static bool decodeHistory(const uint8_t *data, DialogueHistory *history)
{
    const uint32_t count = get32(data);
    if (count > DIALOGUE_HISTORY_LIMIT) return false;
    history->count = count;
    for (unsigned i = 0; i < DIALOGUE_HISTORY_LIMIT; ++i) {
        const uint8_t *record = data + 4 + i * 16;
        const DialogueHistoryEntry entry = {get32(record), get32(record + 4), get32(record + 8),
                                            get16(record + 12), get16(record + 14)};
        if (i < count) history->entries[i] = entry;
        else if (entry.sceneId || entry.nodeId || entry.textId || entry.language || entry.part) return false;
    }
    return dialogueHistoryValid(history);
}

bool saveFormatEncode(uint8_t output[SAVE_FORMAT_BYTES], const GameSave *save,
                      uint64_t generation)
{
    if (!output || !generation || !validSave(save, false)) return false;
    header(output, SAVE_FORMAT_BYTES, SAVE_KIND, generation);
    put32(output + 28, save->sceneId);
    put32(output + 32, save->nodeId);
    put32(output + 36, save->playedSeconds);
    put64(output + 40, (uint64_t)save->timestamp);
    put32(output + 48, save->language);
    memcpy(output + 52, save->sceneES, strlen(save->sceneES) + 1);
    memcpy(output + 116, save->sceneEN, strlen(save->sceneEN) + 1);
    memcpy(output + 180, save->thumbnail, strlen(save->thumbnail) + 1);
    encodePrologue(output + 276, &save->prologue);
    encodeTrack(output + 444, &save->audio.music, false);
    encodeTrack(output + 484, &save->audio.sfx, true);
    // La miniatura lleva el mismo CRC y generación que la partida... así no quedan archivos sueltos xd.
    if (save->hasCapture) {
        put32(output + 524, 1);
        for (unsigned i = 0; i < THUMBNAIL_PIXELS; ++i)
            put16(output + 528 + i * 2, save->capture[i]);
    }
    for (unsigned i = 0; i < PROLOGUE_VARIABLE_COUNT; ++i)
        put32(output + 2928 + i * 4, (uint32_t)save->prologue.variables[i]);
    putFloat(output + 3056, save->prologue.backUpperWhite);
    putFloat(output + 3060, save->prologue.backLowerWhite);
    putFloat(output + 3064, save->prologue.backUpperBlack);
    putFloat(output + 3068, save->prologue.backLowerBlack);
    if (save->sceneId == 2) encodeStory(output + 3072, &save->story);
    encodeTrack(output + SAVE_AMBIENT_OFFSET, &save->audio.ambient, true);
    // Desde la primera v7 el cursor de ambiente se escribe en cero y se ignora al cargar... el bucle arranca de nuevo.
    put64(output + SAVE_AMBIENT_OFFSET, save->creationOrder);
    // El historial se escribe en orden de lectura... el anillo de RAM no se vuelca tal cual.
    encodeHistory(output + SAVE_HISTORY_OFFSET, &save->history);
    put32(output + SAVE_FORMAT_BYTES - 4, checksum(output, SAVE_FORMAT_BYTES - 4));
    return true;
}

bool saveFormatDecode(const uint8_t *data, size_t size, GameSave *save,
                      uint64_t *generation)
{
    const bool legacy = validHeader(data, size, SAVE_LEGACY_BYTES, SAVE_KIND, 1);
    const bool legacyPrologue = validHeader(data, size, SAVE_LEGACY_PROLOGUE_BYTES, SAVE_KIND, 2);
    const bool preCapture = validHeader(data, size, SAVE_PRE_CAPTURE_BYTES, SAVE_KIND, 3);
    const bool preVariables = validHeader(data, size, SAVE_PRE_VARIABLES_BYTES, SAVE_KIND, 4);
    const bool preStory = validHeader(data, size, SAVE_PRE_STORY_BYTES, SAVE_KIND, 5);
    const bool preHistory = validHeader(data, size, SAVE_PRE_HISTORY_BYTES, SAVE_KIND, 7);
    const bool current = validHeader(data, size, SAVE_FORMAT_BYTES, SAVE_KIND, SAVE_FORMAT_VERSION);
    if (!save || !generation ||
        (!legacy && !legacyPrologue && !preCapture && !preVariables && !preStory && !preHistory && !current) ||
        get64(data + 40) > INT64_MAX) return false;
    // Sólo entra el hilo de guardado. Reutilizamos esta copia fija... otra partida entera en la pila, no, por favor XD.
    static GameSave candidate;
    GameSave *decoded = &candidate;
    memset(decoded, 0, sizeof *decoded);
    bool result = false;
    decoded->sceneId = get32(data + 28);
    decoded->nodeId = get32(data + 32);
    decoded->playedSeconds = get32(data + 36);
    decoded->timestamp = (int64_t)get64(data + 40);
    decoded->language = get32(data + 48);
    if ((legacy || legacyPrologue || preCapture || preVariables || preStory) && decoded->sceneId != 1)
        goto done;
    memcpy(decoded->sceneES, data + 52, sizeof(decoded->sceneES));
    memcpy(decoded->sceneEN, data + 116, sizeof(decoded->sceneEN));
    memcpy(decoded->thumbnail, data + 180, sizeof(decoded->thumbnail));
    if (current && !decodeHistory(data + SAVE_HISTORY_OFFSET, &decoded->history)) goto done;
    if (legacy) {
        if (!validMetadata(decoded) || decoded->sceneId != 1 || decoded->nodeId != 0) goto done;
        decoded->legacy = true;
    } else {
        decodePrologue(data + 276, &decoded->prologue, !legacyPrologue);
        if (legacyPrologue && decoded->prologue.revision != SAVE_LEGACY_PROLOGUE_REVISION) goto done;
        decodeTrack(data + (legacyPrologue ? 396 : 444), &decoded->audio.music);
        decodeTrack(data + (legacyPrologue ? 436 : 484), &decoded->audio.sfx);
        decoded->legacyPrologue = legacyPrologue;
        if (!legacyPrologue && !preCapture) {
            const uint32_t capture = get32(data + 524);
            if (capture > 1) goto done;
            decoded->hasCapture = capture != 0;
            for (unsigned i = 0; i < THUMBNAIL_PIXELS; ++i) {
                const uint16_t pixel = get16(data + 528 + i * 2);
                if (!capture && pixel) goto done;
                decoded->capture[i] = pixel;
            }
        }
        if (!legacyPrologue && !preCapture && !preVariables)
            for (unsigned i = 0; i < PROLOGUE_VARIABLE_COUNT; ++i)
                decoded->prologue.variables[i] = getSigned32(data + 2928 + i * 4);
        if (!legacyPrologue && !preCapture && !preVariables && !preStory) {
            decoded->prologue.backUpperWhite = getFloat(data + 3056);
            decoded->prologue.backLowerWhite = getFloat(data + 3060);
            decoded->prologue.backUpperBlack = getFloat(data + 3064);
            decoded->prologue.backLowerBlack = getFloat(data + 3068);
            decodeStory(data + 3072, &decoded->story);
            decodeTrack(data + SAVE_AMBIENT_OFFSET, &decoded->audio.ambient);
            decoded->creationOrder = get64(data + SAVE_AMBIENT_OFFSET);
        }
        if (!validSave(decoded, legacyPrologue)) goto done;
    }
    // Al cargar no repetimos golpes ni puertas... sólo vuelven los sonidos que estaban en bucle.
    if (!decoded->audio.sfx.looping) decoded->audio.sfx.playing = 0;
    if (!decoded->audio.ambient.looping) decoded->audio.ambient.playing = 0;
    decoded->valid = true;
    *save = *decoded;
    *generation = get64(data + 16);
    result = true;
done:
    return result;
}

bool settingsFormatEncode(uint8_t output[SETTINGS_FORMAT_BYTES], const GameSettings *settings,
                          uint64_t generation)
{
    if (!output || !gameSettingsValid(settings) || !generation) return false;
    header(output, SETTINGS_FORMAT_BYTES, SETTINGS_KIND, generation);
    put32(output + 28, settings->language);
    put32(output + 32, settings->musicVolume);
    put32(output + 36, settings->sfxVolume);
    put32(output + 40, settings->textSpeed);
    put32(output + SETTINGS_FORMAT_BYTES - 4, checksum(output, SETTINGS_FORMAT_BYTES - 4));
    return true;
}

bool settingsFormatDecode(const uint8_t *data, size_t size, GameSettings *settings,
                          uint64_t *generation)
{
    const bool legacy = size == SETTINGS_LEGACY_BYTES;
    if (!settings || !generation ||
        !validHeader(data, size, legacy ? SETTINGS_LEGACY_BYTES : SETTINGS_FORMAT_BYTES,
                     SETTINGS_KIND, legacy ? 1 : SETTINGS_FORMAT_VERSION)) return false;
    GameSettings decoded = gameSettingsDefault(0);
    decoded.language = get32(data + 28);
    if (!legacy) {
        decoded.musicVolume = get32(data + 32);
        decoded.sfxVolume = get32(data + 36);
        decoded.textSpeed = get32(data + 40);
    }
    if (!gameSettingsValid(&decoded)) return false;
    *settings = decoded;
    *generation = get64(data + 16);
    return true;
}

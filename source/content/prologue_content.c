#include "prologue.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HEADER_BYTES 24u
#define PAYLOAD_BYTES 60000u
#define COMMAND_CACHE_COUNT 3u
#define TEXT_CACHE_COUNT 5u
#define TEXT_WINDOW_COUNT 4u
#define IO_BYTES 512u

typedef struct {
    uint32_t id, offset;
} CommandIndex;

typedef struct {
    uint32_t id, offset, nextNVL;
    uint16_t glyphs[2];
} TextIndex;

typedef struct {
    uint32_t speaker[2], text[2];
    float speed[2];
    uint16_t space[2], speakerSize[2], textSize[2], glyphs[2];
} TextRecord;

typedef struct {
    uint32_t id;
    MenuLanguage language;
    TextRecord record;
    char *bytes;
    bool pinned;
} TextSlot;

typedef struct {
    FILE *file;
    CommandIndex *commands;
    TextIndex *texts;
    PrologueCommand commandCache[COMMAND_CACHE_COUNT];
    PrologueGeometry geometryCache[5];
    TextSlot textCache[TEXT_CACHE_COUNT];
    uint32_t revision, first, commandCount, textCount, flagMask, payloadBytes;
    unsigned commandHand, geometryHand;
    char ioBuffer[IO_BYTES];
} Content;

static Content *active;

static uint16_t read16(const unsigned char *bytes) {
    return (uint16_t)(bytes[0] | (uint16_t)bytes[1] << 8);
}

static uint32_t read32(const unsigned char *bytes) {
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
           (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

static float readFloat(const unsigned char *bytes) {
    uint32_t bits = read32(bytes);
    float result;
    memcpy(&result, &bits, sizeof result);
    return result;
}

static uint32_t crc32(uint32_t crc, const unsigned char *bytes, size_t size) {
    size_t index;
    unsigned bit;
    for (index = 0; index < size; ++index) {
        crc ^= bytes[index];
        for (bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return crc;
}

static void release(Content *content) {
    if (!content) return;
    if (content->file) fclose(content->file);
    for (unsigned i = 0; i < TEXT_CACHE_COUNT; ++i) free(content->textCache[i].bytes);
    free(content->commands);
    free(content->texts);
    free(content);
}

static bool readAt(Content *content, uint32_t offset, void *bytes, size_t count) {
    return offset <= HEADER_BYTES + content->payloadBytes &&
        count <= HEADER_BYTES + content->payloadBytes - offset &&
        fseek(content->file, (long)offset, SEEK_SET) == 0 &&
        fread(bytes, 1, count, content->file) == count;
}

static bool readCommand(Content *content, unsigned index, PrologueCommand *command) {
    unsigned char bytes[36];
    if (index >= content->commandCount) return false;
    uint32_t offset = content->commands[index].offset;
    if (!offset) offset = HEADER_BYTES + index * 36u;
    if (!readAt(content, offset, bytes, sizeof bytes)) return false;
    command->id = read32(bytes); command->next = read32(bytes + 4);
    command->op = read32(bytes + 8); command->resource = read32(bytes + 12);
    command->text = read32(bytes + 16); command->a = readFloat(bytes + 20);
    command->b = readFloat(bytes + 24); command->c = readFloat(bytes + 28);
    command->flags = read32(bytes + 32);
    return true;
}

static int commandIndex(const Content *content, uint32_t id) {
    if (!content) return -1;
    uint32_t index;
    for (index = 0; index < content->commandCount; ++index)
        if (content->commands[index].id == id) return (int)index;
    return -1;
}

static int textIndex(const Content *content, uint32_t id) {
    if (!content || !id) return -1;
    uint32_t index;
    for (index = 0; index < content->textCount; ++index)
        if (content->texts[index].id == id) return (int)index;
    return -1;
}

static bool unit(float value) {
    return isfinite(value) && value >= 0 && value <= 1;
}

static bool duration(float value) { return isfinite(value) && value >= 0 && value <= 3600; }
static bool dimension(float value) { return isfinite(value) && value > 0 && value <= 4096; }

static bool commandValid(const PrologueCommand *command) {
    if (!command->id || command->op < PROLOGUE_SCENE || command->op > PROLOGUE_CHECK ||
        !isfinite(command->a) || !isfinite(command->b) || !isfinite(command->c) ||
        (command->flags & ~(PROLOGUE_FORZADO | PROLOGUE_ROW_END | PROLOGUE_VARIABLE_FLAG)) ||
        (command->op != PROLOGUE_END && !command->next)) return false;
    const bool technical = command->op == PROLOGUE_VARIABLE || command->op == PROLOGUE_CHECK;
    if ((command->flags & PROLOGUE_VARIABLE_FLAG) && !technical) return false;
    if (technical) {
        if (command->resource >= PROLOGUE_VARIABLE_COUNT ||
            fabsf(command->a) > PROLOGUE_VARIABLE_LIMIT || floorf(command->a) != command->a ||
            command->c != 0 || floorf(command->b) != command->b || command->b < 0 ||
            command->b > (command->op == PROLOGUE_VARIABLE ? 1 : 5)) return false;
        if ((command->flags & PROLOGUE_VARIABLE_FLAG) &&
            ((command->a != 0 && command->a != 1) ||
             (command->op == PROLOGUE_VARIABLE && command->b != 0))) return false;
        return command->op == PROLOGUE_CHECK ? command->text != 0 : command->text == 0;
    }
    if (command->op == PROLOGUE_SAY)
        return command->resource <= 1 && command->text != 0 &&
               command->a == 0 && command->b == 0 && command->c == 0;
    if (command->text) return false;
    switch (command->op) {
        case PROLOGUE_SCENE:
            return command->resource >= PROLOGUE_BG_WOODS && command->resource <= PROLOGUE_BG_BLACK &&
                   command->a == 0 &&
                   (command->b == 0 || command->b == 1) && command->c == 0;
        case PROLOGUE_SNOW:
            return command->resource == 0 && (command->a == 0 || command->a == 1) && command->b == 0 && command->c == 0;
        case PROLOGUE_MUSIC:
            return command->resource >= 1 && command->resource <= 2 && duration(command->a) && unit(command->b) && command->c == 0;
        case PROLOGUE_SOUND:
            return command->resource >= 1 && command->resource <= 5 && command->a == 0 && unit(command->b) &&
                   (command->c == 0 || command->c == 1);
        case PROLOGUE_HEART: case PROLOGUE_NVL:
            return command->resource == 0 && unit(command->a) && duration(command->b) && command->c == 0;
        case PROLOGUE_OPENING:
            return command->resource == 1 && command->a == 0 && command->b == 0 && command->c == 0;
        case PROLOGUE_PASSOUT: case PROLOGUE_DISSOLVE: case PROLOGUE_PAUSE: case PROLOGUE_STOP_MUSIC:
            return command->resource == 0 && duration(command->a) && command->b == 0 && command->c == 0;
        case PROLOGUE_WHITEOUT:
            return command->resource == 0 && duration(command->a) && duration(command->b) && duration(command->c);
        case PROLOGUE_COVER:
            return command->resource != 0 && command->resource <= 0x88u &&
                   (command->resource & 15u) <= 8 && (command->resource >> 4) <= 8 &&
                   duration(command->a) && command->b == 0 && command->c == 0;
        case PROLOGUE_BG_SIZE: case PROLOGUE_VFX_SIZE:
            return command->resource == 0 && dimension(command->a) && dimension(command->b) && command->c == 0;
        case PROLOGUE_BG_POSITION: case PROLOGUE_VFX_POSITION:
            return command->resource == 0 && fabsf(command->a) <= 8192 && fabsf(command->b) <= 8192 && command->c == 0;
        case PROLOGUE_BG_ZOOM:
            return command->resource == 0 && dimension(command->a) && dimension(command->b) && duration(command->c);
        case PROLOGUE_END:
            return command->resource == 0 && command->next == 0 && command->a == 0 && command->b == 0 && command->c == 0;
        default:
            return command->resource == 0 && command->a == 0 && command->b == 0 && command->c == 0;
    }
}

/* Revisamos también lo que todavía no se ve... sin guardarnos todo el texto. */
static bool validString(Content *content, uint32_t offset, uint16_t size, uint16_t *glyphs) {
    unsigned char bytes[256];
    uint32_t code = 0, minimum = 0;
    unsigned pending = 0, count = 0;
    for (unsigned cursor = 0; cursor < size;) {
        unsigned block = size - cursor;
        if (block > sizeof bytes) block = sizeof bytes;
        if (!readAt(content, offset + cursor, bytes, block)) return false;
        for (unsigned i = 0; i < block; ++i) {
            const unsigned char byte = bytes[i];
            if (cursor + i == (unsigned)size - 1) {
                if (byte || pending) return false;
                continue;
            }
            if (pending) {
                if ((byte & 0xc0u) != 0x80u) return false;
                code = (code << 6) | (byte & 63u);
                if (!--pending) {
                    if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
                        return false;
                    ++count;
                }
            } else if (byte < 0x80) {
                if (!byte || (byte < 32 && byte != '\n' && byte != '\t')) return false;
                ++count;
            } else if (byte >= 0xc2 && byte <= 0xdf) {
                code = byte & 31u; pending = 1; minimum = 0x80;
            } else if (byte >= 0xe0 && byte <= 0xef) {
                code = byte & 15u; pending = 2; minimum = 0x800;
            } else if (byte >= 0xf0 && byte <= 0xf4) {
                code = byte & 7u; pending = 3; minimum = 0x10000;
            } else return false;
        }
        cursor += block;
    }
    *glyphs = (uint16_t)count;
    return size != 0;
}

static bool languageRecord(Content *content, uint32_t *cursor, TextRecord *record, unsigned language) {
    unsigned char bytes[10];
    if (!readAt(content, *cursor, bytes, sizeof bytes)) return false;
    *cursor += sizeof bytes;
    record->speed[language] = readFloat(bytes);
    record->space[language] = read16(bytes + 4);
    record->speakerSize[language] = read16(bytes + 6);
    record->textSize[language] = read16(bytes + 8);
    if (!unit(record->speed[language]) || record->space[language] > 1000 ||
        !record->speakerSize[language] || record->speakerSize[language] > 64 ||
        record->textSize[language] < 2 || record->textSize[language] > 2048 ||
        *cursor > HEADER_BYTES + content->payloadBytes ||
        (uint32_t)record->speakerSize[language] + record->textSize[language] >
            HEADER_BYTES + content->payloadBytes - *cursor) return false;
    record->speaker[language] = *cursor;
    *cursor += record->speakerSize[language];
    record->text[language] = *cursor;
    *cursor += record->textSize[language];
    return true;
}

static bool readTextRecord(Content *content, unsigned index, TextRecord *record) {
    uint32_t cursor = content->texts[index].offset + 4;
    memset(record, 0, sizeof *record);
    for (unsigned language = 0; language < 2; ++language) {
        if (!languageRecord(content, &cursor, record, language)) return false;
        record->glyphs[language] = content->texts[index].glyphs[language];
    }
    return true;
}

typedef struct {
    uint16_t next, branch, incoming, queue;
} GraphNode;

static bool graphValid(Content *content) {
    GraphNode *nodes = malloc(content->commandCount * sizeof *nodes);
    bool result = false;
    if (!nodes) return false;
    memset(nodes, 0, content->commandCount * sizeof *nodes);
    for (unsigned i = 0; i < content->commandCount; ++i) {
        PrologueCommand command;
        if (!readCommand(content, i, &command)) goto done;
        const int next = command.next ? commandIndex(content, command.next) : -1;
        const int branch = command.op == PROLOGUE_CHECK ? commandIndex(content, command.text) : -1;
        if ((command.next && next < 0) || (command.op == PROLOGUE_CHECK && branch < 0) ||
            (command.op == PROLOGUE_SAY && textIndex(content, command.text) < 0)) goto done;
        nodes[i].next = next < 0 ? UINT16_MAX : (uint16_t)next;
        nodes[i].branch = branch < 0 ? UINT16_MAX : (uint16_t)branch;
        if (next >= 0) ++nodes[next].incoming;
        if (branch >= 0) ++nodes[branch].incoming;
    }
    const int first = commandIndex(content, content->first);
    if (first < 0 || nodes[first].incoming) goto done;
    unsigned read = 0, count = 1;
    nodes[0].queue = (uint16_t)first;
    while (read < count) {
        const unsigned index = nodes[read++].queue;
        const uint16_t targets[2] = {nodes[index].next, nodes[index].branch};
        for (unsigned edge = 0; edge < 2; ++edge) {
            if (targets[edge] != UINT16_MAX && !--nodes[targets[edge]].incoming)
                nodes[count++].queue = targets[edge];
        }
    }
    // Arrancamos sólo por first: si algo forma un bucle o queda suelto, lo vemos aquí.
    if (count != content->commandCount) goto done;
    uint64_t seenNVL = 0;
    for (unsigned i = 0; i < content->commandCount; ++i) {
        PrologueCommand command;
        if (!readCommand(content, i, &command)) goto done;
        if (command.op != PROLOGUE_SAY || !command.resource) continue;
        const unsigned text = (unsigned)textIndex(content, command.text);
        const uint64_t bit = UINT64_C(1) << text;
        if (seenNVL & bit) continue;
        seenNVL |= bit;
        for (uint16_t next = nodes[i].next; next != UINT16_MAX; next = nodes[next].next) {
            if (!readCommand(content, next, &command)) goto done;
            if (command.op == PROLOGUE_SAY) {
                content->texts[text].nextNVL = command.resource ? command.text : 0;
                break;
            }
            if (command.op == PROLOGUE_NVL_CLEAR || command.op == PROLOGUE_CHECK ||
                command.op == PROLOGUE_OPENING || command.op == PROLOGUE_END ||
                (command.op == PROLOGUE_NVL && command.a == 0)) break;
        }
    }
    result = true;
done:
    free(nodes);
    return result;
}

static bool scan(Content *content) {
    uint32_t cursor = HEADER_BYTES + content->commandCount * 36u, textBytes = 0;
    uint32_t flagVariables = 0, countVariables = 0;
    for (unsigned index = 0; index < content->commandCount; ++index) {
        PrologueCommand command;
        if (!readCommand(content, index, &command) || !commandValid(&command)) return false;
        if (commandIndex(content, command.id) >= 0) return false;
        content->commands[index].id = command.id;
        content->commands[index].offset = HEADER_BYTES + index * 36u;
        if (command.op == PROLOGUE_VARIABLE || command.op == PROLOGUE_CHECK) {
            const uint32_t bit = 1u << command.resource;
            if (command.flags & PROLOGUE_VARIABLE_FLAG) flagVariables |= bit;
            else countVariables |= bit;
            if (flagVariables & countVariables) return false;
        }
    }
    for (unsigned index = 0; index < content->textCount; ++index) {
        unsigned char bytes[4];
        TextRecord record;
        if (!readAt(content, cursor, bytes, sizeof bytes)) return false;
        const uint32_t id = read32(bytes);
        if (!id || textIndex(content, id) >= 0) return false;
        content->texts[index].id = id;
        content->texts[index].offset = cursor;
        cursor += sizeof bytes;
        for (unsigned language = 0; language < 2; ++language) {
            uint16_t ignored;
            if (!languageRecord(content, &cursor, &record, language) ||
                !validString(content, record.speaker[language], record.speakerSize[language], &ignored) ||
                !validString(content, record.text[language], record.textSize[language],
                             &content->texts[index].glyphs[language])) return false;
            textBytes += record.speakerSize[language] + record.textSize[language];
        }
    }
    if (cursor != HEADER_BYTES + content->payloadBytes || textBytes > PROLOGUE_TEXT_BYTES) return false;
    content->flagMask = flagVariables;
    return graphValid(content);
}

bool prologueContentLoad(const char *path) {
    unsigned char header[HEADER_BYTES], bytes[IO_BYTES];
    Content *candidate = NULL;
    FILE *file;
    if (!path || !(file = fopen(path, "rb"))) return false;
    candidate = malloc(sizeof *candidate);
    if (!candidate) goto failed;
    memset(candidate, 0, sizeof *candidate);
    candidate->file = file;
    if (setvbuf(file, candidate->ioBuffer, _IOFBF, sizeof candidate->ioBuffer) ||
        fread(header, 1, sizeof header, file) != sizeof header || memcmp(header, "KSPR", 4) ||
        read16(header + 4) != 2) goto failed;
    candidate->commandCount = read16(header + 6); candidate->textCount = read32(header + 8);
    candidate->first = read32(header + 12); candidate->payloadBytes = read32(header + 16);
    candidate->revision = read32(header + 20);
    if (!candidate->commandCount || candidate->commandCount > PROLOGUE_MAX_COMMANDS ||
        !candidate->textCount || candidate->textCount > PROLOGUE_MAX_TEXTS ||
        !candidate->first || !candidate->revision || candidate->payloadBytes > PAYLOAD_BYTES) goto failed;
    uint32_t crc = UINT32_MAX;
    for (uint32_t remaining = candidate->payloadBytes; remaining;) {
        size_t count = remaining < sizeof bytes ? remaining : sizeof bytes;
        if (fread(bytes, 1, count, file) != count) goto failed;
        crc = crc32(crc, bytes, count);
        remaining -= (uint32_t)count;
    }
    if (fgetc(file) != EOF || ferror(file) || ~crc != candidate->revision) goto failed;
    candidate->commands = malloc(candidate->commandCount * sizeof *candidate->commands);
    candidate->texts = malloc(candidate->textCount * sizeof *candidate->texts);
    if (!candidate->commands || !candidate->texts) goto failed;
    memset(candidate->commands, 0, candidate->commandCount * sizeof *candidate->commands);
    memset(candidate->texts, 0, candidate->textCount * sizeof *candidate->texts);
    if (!scan(candidate)) goto failed;
    release(active);
    active = candidate;
    return true;
failed:
    if (candidate) release(candidate);
    else fclose(file);
    return false;
}

void prologueContentUnload(void) { release(active); active = NULL; }
uint32_t prologueContentRevision(void) { return active ? active->revision : 0; }
uint32_t prologueContentFirst(void) { return active ? active->first : 0; }
uint32_t prologueContentFlagMask(void) { return active ? active->flagMask : 0; }

const PrologueCommand *prologueContentCommand(uint32_t id) {
    const int index = commandIndex(active, id);
    if (index < 0) return NULL;
    for (unsigned i = 0; i < COMMAND_CACHE_COUNT; ++i)
        if (active->commandCache[i].id == id) return &active->commandCache[i];
    PrologueCommand command;
    if (!readCommand(active, (unsigned)index, &command)) return NULL;
    PrologueCommand *slot = &active->commandCache[active->commandHand];
    *slot = command;
    active->commandHand = (active->commandHand + 1) % COMMAND_CACHE_COUNT;
    return slot;
}

const PrologueGeometry *prologueContentGeometry(uint32_t id, PrologueOp op) {
    const int index = commandIndex(active, id);
    if (index < 0 || (op != PROLOGUE_BG_SIZE && op != PROLOGUE_BG_POSITION && op != PROLOGUE_BG_ZOOM &&
                     op != PROLOGUE_VFX_SIZE && op != PROLOGUE_VFX_POSITION)) return NULL;
    for (unsigned i = 0; i < 5; ++i)
        if (active->geometryCache[i].id == id)
            return active->geometryCache[i].op == (uint32_t)op ? &active->geometryCache[i] : NULL;
    PrologueCommand command;
    if (!readCommand(active, (unsigned)index, &command) || command.op != (uint32_t)op) return NULL;
    PrologueGeometry *slot = &active->geometryCache[active->geometryHand];
    slot->id = id; slot->op = command.op;
    slot->a = command.a; slot->b = command.b; slot->c = command.c;
    active->geometryHand = (active->geometryHand + 1) % 5;
    return slot;
}

static int cachedText(MenuLanguage language, uint32_t id) {
    for (unsigned i = 0; i < TEXT_CACHE_COUNT; ++i)
        if (active->textCache[i].id == id && active->textCache[i].language == language) return (int)i;
    return -1;
}

static bool loadText(MenuLanguage language, uint32_t id, TextSlot *slot) {
    const int index = textIndex(active, id);
    memset(slot, 0, sizeof *slot);
    if ((unsigned)language >= 2 || index < 0 || !readTextRecord(active, (unsigned)index, &slot->record)) return false;
    const size_t size = (size_t)slot->record.speakerSize[language] + slot->record.textSize[language];
    slot->bytes = malloc(size);
    if (!slot->bytes) return false;
    if (!readAt(active, slot->record.speaker[language], slot->bytes, size)) {
        free(slot->bytes); slot->bytes = NULL;
        return false;
    }
    slot->id = id; slot->language = language;
    return true;
}

bool prologueContentTextWindow(MenuLanguage language, const uint32_t *ids, unsigned count) {
    TextSlot pending[TEXT_WINDOW_COUNT];
    uint32_t wanted[TEXT_WINDOW_COUNT];
    unsigned wantedCount = 0, pendingCount = 0;
    if (!active || (unsigned)language >= 2 || count > TEXT_WINDOW_COUNT || (count && !ids)) return false;
    memset(pending, 0, sizeof pending);
    for (unsigned i = 0; i < count; ++i) {
        if (!ids[i]) continue;
        unsigned j;
        for (j = 0; j < wantedCount && wanted[j] != ids[i]; ++j) {}
        if (j < wantedCount) continue;
        wanted[wantedCount++] = ids[i];
        if (cachedText(language, ids[i]) >= 0) continue;
        if (!loadText(language, ids[i], &pending[pendingCount])) goto failed;
        ++pendingCount;
    }
    for (unsigned i = 0; i < TEXT_CACHE_COUNT; ++i) {
        TextSlot *slot = &active->textCache[i];
        slot->pinned = false;
        for (unsigned j = 0; j < wantedCount; ++j)
            if (slot->id == wanted[j] && slot->language == language) slot->pinned = true;
    }
    for (unsigned i = 0; i < pendingCount; ++i) {
        for (unsigned j = 0; j < TEXT_CACHE_COUNT; ++j) {
            TextSlot *slot = &active->textCache[j];
            if (slot->pinned) continue;
            free(slot->bytes);
            *slot = pending[i]; slot->pinned = true;
            break;
        }
    }
    return true;
failed:
    for (unsigned i = 0; i < pendingCount; ++i) free(pending[i].bytes);
    return false;
}

static TextSlot *textSlot(MenuLanguage language, uint32_t id) {
    if (!active || !id || (unsigned)language >= 2) return NULL;
    const int found = cachedText(language, id);
    if (found >= 0) return &active->textCache[found];
    TextSlot loaded;
    if (!loadText(language, id, &loaded)) return NULL;
    for (unsigned i = 0; i < TEXT_CACHE_COUNT; ++i) {
        TextSlot *slot = &active->textCache[i];
        if (slot->pinned) continue;
        free(slot->bytes);
        *slot = loaded;
        return slot;
    }
    free(loaded.bytes);
    return NULL;
}

const char *prologueContentText(MenuLanguage language, uint32_t id) {
    const TextSlot *slot = textSlot(language, id);
    return slot ? slot->bytes + slot->record.speakerSize[language] : "";
}

const char *prologueContentSpeaker(MenuLanguage language, uint32_t id) {
    const TextSlot *slot = textSlot(language, id);
    return slot ? slot->bytes : "";
}

static bool textMetadata(MenuLanguage language, uint32_t id, TextRecord *record) {
    if (!active || (unsigned)language >= 2) return false;
    const int found = cachedText(language, id);
    if (found >= 0) { *record = active->textCache[found].record; return true; }
    const int index = textIndex(active, id);
    return index >= 0 && readTextRecord(active, (unsigned)index, record);
}

unsigned prologueContentGlyphs(MenuLanguage language, uint32_t id) {
    const int index = textIndex(active, id);
    return index >= 0 && (unsigned)language < 2 ? active->texts[index].glyphs[language] : 0;
}

float prologueContentSpeed(MenuLanguage language, uint32_t id) {
    TextRecord record;
    return textMetadata(language, id, &record) ? record.speed[language] : 0;
}

unsigned prologueContentSpace(MenuLanguage language, uint32_t id) {
    TextRecord record;
    return textMetadata(language, id, &record) ? record.space[language] : 0;
}

uint32_t prologueContentNextNVLDialogue(uint32_t textId) {
    const int index = textIndex(active, textId);
    return index < 0 ? 0 : active->texts[index].nextNVL;
}

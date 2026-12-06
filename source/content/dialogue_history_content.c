#include "dialogue_history_content.h"
#include "prologue.h"
#include "story.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>

enum { STORY_HEADER_BYTES = 44, PROLOGUE_HEADER_BYTES = 24, HISTORY_PATH_BYTES = 320,
       LOOKUP_SOURCES = 2, LOOKUP_OFFSETS = 64 };

typedef struct {
    DialogueHistoryEntry entry;
    uint32_t offset;
} HistoryOffset;

typedef struct {
    char path[HISTORY_PATH_BYTES];
    unsigned char header[STORY_HEADER_BYTES];
    uint32_t size, revision;
    unsigned next;
    HistoryOffset offsets[LOOKUP_OFFSETS];
} HistorySource;

static HistorySource lookupSources[LOOKUP_SOURCES];
static unsigned nextSource;

void dialogueHistoryResetLookup(void)
{
    memset(lookupSources, 0, sizeof lookupSources);
    nextSource = 0;
}

static HistorySource *lookupSource(const char *path, uint32_t size,
                                   const unsigned char header[STORY_HEADER_BYTES])
{
    const uint32_t revision = storyContentReleaseRevision();
    for (unsigned i = 0; i < LOOKUP_SOURCES; ++i) {
        HistorySource *source = &lookupSources[i];
        if (source->size == size && source->revision == revision && !strcmp(source->path, path) &&
            !memcmp(source->header, header, sizeof source->header)) return source;
    }
    HistorySource *source = &lookupSources[nextSource];
    nextSource = (nextSource + 1) % LOOKUP_SOURCES;
    memset(source, 0, sizeof *source);
    strcpy(source->path, path);
    memcpy(source->header, header, sizeof source->header);
    source->size = size;
    source->revision = revision;
    return source;
}

static HistoryOffset *lookupOffset(HistorySource *source, const DialogueHistoryEntry *entry)
{
    for (unsigned i = 0; i < LOOKUP_OFFSETS; ++i)
        if (source->offsets[i].offset && !memcmp(&source->offsets[i].entry, entry, sizeof *entry))
            return &source->offsets[i];
    return NULL;
}

static uint16_t read16(const unsigned char *p)
{
    return (uint16_t)((uint16_t)p[0] | (uint16_t)p[1] << 8);
}

static uint32_t read32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static FILE *openHistory(const char *path)
{
#ifndef __3DS__
    if (!strncmp(path, "romfs:/", 7)) {
        char local[HISTORY_PATH_BYTES];
        const int length = snprintf(local, sizeof local, "romfs/%s", path + 7);
        return length > 0 && (size_t)length < sizeof local ? fopen(local, "rb") : NULL;
    }
#endif
    return fopen(path, "rb");
}

static bool readAt(FILE *file, uint32_t size, uint32_t offset, void *data, size_t count)
{
    return offset <= size && count <= size - offset && offset <= LONG_MAX &&
        fseek(file, (long)offset, SEEK_SET) == 0 && fread(data, 1, count, file) == count;
}

static bool validText(const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    while (*p) {
        uint32_t code = *p++;
        unsigned continuation = 0;
        uint32_t minimum = 0;
        if (code < 128) {
            if (code < 32 && code != '\n' && code != '\t' && code != 1 && code != 2) return false;
            continue;
        }
        if (code >= 0xc2 && code <= 0xdf) { continuation = 1; minimum = 0x80; code &= 31; }
        else if (code >= 0xe0 && code <= 0xef) { continuation = 2; minimum = 0x800; code &= 15; }
        else if (code >= 0xf0 && code <= 0xf4) { continuation = 3; minimum = 0x10000; code &= 7; }
        else return false;
        while (continuation--) {
            if ((*p & 0xc0u) != 0x80u) return false;
            code = (code << 6) | (*p++ & 63u);
        }
        if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) return false;
    }
    return true;
}

static bool readString(FILE *file, uint32_t size, uint32_t offset, char *text, size_t capacity)
{
    if (offset >= size || !capacity || offset > LONG_MAX || fseek(file, (long)offset, SEEK_SET)) return false;
    size_t available = size - offset;
    if (available > capacity) available = capacity;
    for (size_t used = 0; used < available;) {
        size_t count = available - used;
        if (count > 128) count = 128;
        if (fread(text + used, 1, count, file) != count) return false;
        if (memchr(text + used, 0, count)) return validText(text);
        used += count;
    }
    return false;
}

static bool storyMatches(const unsigned char *record, const DialogueHistoryEntry *entry)
{
    return read32(record) == entry->textId && read32(record + 4) == entry->language;
}

static bool storyRecord(FILE *file, uint32_t size, uint32_t stringOffset, uint32_t strings,
                        const unsigned char *record, DialogueHistoryText *out)
{
    const uint32_t speaker = read32(record + 8), text = read32(record + 12);
    return speaker < strings && text < strings &&
        readString(file, size, stringOffset + speaker, out->speaker, sizeof out->speaker) &&
        readString(file, size, stringOffset + text, out->text, sizeof out->text);
}

static bool storyText(FILE *file, uint32_t size, const unsigned char *header,
                      const DialogueHistoryEntry *entry, uint32_t *offset, DialogueHistoryText *out)
{
    enum { TEXT_RECORD_BYTES = 36, BLOCK_RECORDS = 16 };
    unsigned char records[BLOCK_RECORDS * TEXT_RECORD_BYTES];
    if (memcmp(header, "KSST", 4) || read32(header + 4) != 1) return false;
    const uint32_t nodes = read32(header + 16), resources = read32(header + 20),
        texts = read32(header + 24), inlines = read32(header + 28), decisions = read32(header + 32),
        strings = read32(header + 40);
    if (!nodes || nodes > STORY_MAX_NODES || resources > STORY_MAX_RESOURCES || texts > STORY_MAX_TEXTS ||
        inlines > STORY_MAX_INLINE || decisions > 64 || !strings || strings > STORY_TEXT_BYTES) return false;
    const uint32_t textOffset = STORY_HEADER_BYTES + nodes * 424u + resources * 16u;
    const uint32_t stringOffset = textOffset + texts * TEXT_RECORD_BYTES + inlines * 80u + decisions * 108u;
    if (stringOffset > size || strings != size - stringOffset) return false;
    if (*offset) {
        if (!readAt(file, size, *offset, records, TEXT_RECORD_BYTES)) return false;
        if (storyMatches(records, entry)) return storyRecord(file, size, stringOffset, strings, records, out);
    }
    // Estos textos van seguidos... buscamos el primero y seguimos de largo.
    if (!texts || textOffset > LONG_MAX || fseek(file, (long)textOffset, SEEK_SET)) return false;
    for (uint32_t first = 0; first < texts;) {
        const uint32_t count = texts - first < BLOCK_RECORDS ? texts - first : BLOCK_RECORDS;
        if (fread(records, TEXT_RECORD_BYTES, count, file) != count) return false;
        for (uint32_t i = 0; i < count; ++i) {
            const unsigned char *record = records + i * TEXT_RECORD_BYTES;
            if (!storyMatches(record, entry)) continue;
            *offset = textOffset + (first + i) * TEXT_RECORD_BYTES;
            return storyRecord(file, size, stringOffset, strings, record, out);
        }
        first += count;
    }
    return false;
}

static bool prologueLocale(FILE *file, uint32_t size, uint32_t *cursor, DialogueHistoryText *out)
{
    unsigned char bytes[10];
    if (!readAt(file, size, *cursor, bytes, sizeof bytes)) return false;
    *cursor += (uint32_t)sizeof bytes;
    const uint32_t speakerBytes = read16(bytes + 6), textBytes = read16(bytes + 8);
    const uint32_t start = *cursor;
    if (!speakerBytes || speakerBytes > 64 || textBytes < 2 || textBytes > 2048 ||
        start > size || speakerBytes + textBytes > size - start) return false;
    *cursor += speakerBytes + textBytes;
    return !out || (readAt(file, size, start, out->speaker, speakerBytes) &&
        readAt(file, size, start + speakerBytes, out->text, textBytes) &&
        out->speaker[speakerBytes - 1] == 0 && out->text[textBytes - 1] == 0 &&
        !memchr(out->speaker, 0, speakerBytes - 1) && !memchr(out->text, 0, textBytes - 1) &&
        validText(out->speaker) && validText(out->text));
}

static bool prologueText(FILE *file, uint32_t size, const unsigned char *header,
                         const DialogueHistoryEntry *entry, uint32_t *offset, DialogueHistoryText *out)
{
    unsigned char command[36], bytes[4];
    if (memcmp(header, "KSPR", 4) || read16(header + 4) != 2 ||
        read32(header + 16) != size - PROLOGUE_HEADER_BYTES) return false;
    const uint32_t commands = read16(header + 6), texts = read32(header + 8);
    if (!commands || commands > PROLOGUE_MAX_COMMANDS || !texts || texts > PROLOGUE_MAX_TEXTS) return false;
    const uint32_t textStart = PROLOGUE_HEADER_BYTES + commands * (uint32_t)sizeof command;
    if (textStart > size || fseek(file, PROLOGUE_HEADER_BYTES, SEEK_SET)) return false;
    bool reached = false;
    for (uint32_t i = 0; i < commands; ++i) {
        if (fread(command, 1, sizeof command, file) != sizeof command) return false;
        if (read32(command) == entry->nodeId) {
            if (read32(command + 8) != PROLOGUE_SAY || read32(command + 16) != entry->textId) return false;
            reached = true;
        }
    }
    if (!reached) return false;
    if (*offset) {
        if (!readAt(file, size, *offset, bytes, sizeof bytes)) return false;
        if (read32(bytes) == entry->textId) {
            uint32_t cursor = *offset + (uint32_t)sizeof bytes;
            for (unsigned language = 0; language <= entry->language; ++language)
                if (!prologueLocale(file, size, &cursor, language == entry->language ? out : NULL)) return false;
            return true;
        }
    }
    uint32_t cursor = textStart;
    for (uint32_t i = 0; i < texts; ++i) {
        const uint32_t position = cursor;
        if (!readAt(file, size, cursor, bytes, sizeof bytes)) return false;
        const uint32_t id = read32(bytes);
        cursor += (uint32_t)sizeof bytes;
        for (unsigned language = 0; language < 2; ++language) {
            const bool matches = id == entry->textId && language == entry->language;
            if (!prologueLocale(file, size, &cursor, matches ? out : NULL)) return false;
            if (matches) {
                *offset = position;
                return true;
            }
        }
    }
    return false;
}

static bool readableSpeaker(const DialogueHistoryEntry *entry, DialogueHistoryText *out)
{
    if (!strncmp(out->speaker, "duo|", 4)) {
        char *nameBreak = strchr(out->speaker + 4, '|'), *textBreak = strstr(out->text, "\n\n");
        if (!nameBreak || !textBreak || !entry->part) return false;
        if (entry->part == 1) { *nameBreak = 0; *textBreak = 0; }
        memmove(out->speaker, entry->part == 1 ? out->speaker + 4 : nameBreak + 1,
                strlen(entry->part == 1 ? out->speaker + 4 : nameBreak + 1) + 1);
        if (entry->part == 2) memmove(out->text, textBreak + 2, strlen(textBreak + 2) + 1);
    } else if (entry->part) return false;
    const char *source = out->speaker;
    if (!strncmp(source, "bbs", 3)) { out->speaker[0] = 0; return true; }
    if (!strncmp(source, "C_", 2)) {
        source = strchr(source + 2, '-');
        if (!source) return false;
        ++source;
    }
    char *target = out->speaker;
    bool striking = false;
    while (*source) {
        if (!strncmp(source, "{s}", 3)) { striking = true; source += 3; continue; }
        if (!strncmp(source, "{/s}", 4)) { striking = false; source += 4; continue; }
        if (*source == 1 || *source == 2) { ++source; continue; }
        if (!strncmp(source, "_SPACE_", 7)) {
            if (!striking && target != out->speaker) *target++ = ' ';
            source += 7; continue;
        }
        if (!striking && (*source != ' ' || target != out->speaker)) *target++ = *source;
        ++source;
    }
    *target = 0;
    return !striking;
}

bool dialogueHistoryRead(const DialogueHistoryEntry *entry, DialogueHistoryText *out)
{
    if (!out) return false;
    memset(out, 0, sizeof *out);
    if (!entry || (entry->sceneId != 1 && entry->sceneId != 2) || !entry->nodeId || !entry->textId ||
        entry->language > MENU_EN || entry->part > 2 || (entry->sceneId == 1 && entry->part)) return false;
    if (entry->sceneId == 2) {
        const int active = storyContentHistoryText(entry->nodeId, entry->textId, (MenuLanguage)entry->language,
            out->speaker, sizeof out->speaker, out->text, sizeof out->text);
        if (active) {
            const bool ok = active > 0 && validText(out->speaker) && validText(out->text) && readableSpeaker(entry, out);
            if (!ok) memset(out, 0, sizeof *out);
            return ok;
        }
    }
    char path[HISTORY_PATH_BYTES];
    if (entry->sceneId == 1) strcpy(path, "romfs:/datos/intro/guion.bin");
    else if (!storyContentHistoryPath(entry->nodeId, path, sizeof path)) return false;
    FILE *file = openHistory(path);
    if (!file) return false;
    bool ok = false;
    if (!fseek(file, 0, SEEK_END)) {
        const long length = ftell(file);
        unsigned char header[STORY_HEADER_BYTES] = {0};
        const bool prologue = entry->sceneId == 1;
        if (length >= STORY_HEADER_BYTES && (uint64_t)length <= UINT32_MAX &&
            readAt(file, (uint32_t)length, 0, header, prologue ? PROLOGUE_HEADER_BYTES : STORY_HEADER_BYTES)) {
            HistorySource *source = lookupSource(path, (uint32_t)length, header);
            HistoryOffset *cached = lookupOffset(source, entry);
            uint32_t offset = cached ? cached->offset : 0;
            ok = (prologue ? prologueText(file, (uint32_t)length, header, entry, &offset, out) :
                             storyText(file, (uint32_t)length, header, entry, &offset, out)) &&
                 readableSpeaker(entry, out);
            if (ok && !cached) {
                cached = &source->offsets[source->next];
                source->next = (source->next + 1) % LOOKUP_OFFSETS;
                cached->entry = *entry;
            }
            if (cached) cached->offset = ok ? offset : 0;
        }
    }
    fclose(file);
    if (!ok) memset(out, 0, sizeof *out);
    return ok;
}

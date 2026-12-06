#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "extras_progress.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#define SYNC_FILE(file) _commit(_fileno(file))
#else
#include <unistd.h>
#define SYNC_FILE(file) fsync(fileno(file))
#endif

static const unsigned char signature[8] = {'K','S','X','S','E','E','N',0};
static char directoryPath[512], errorText[160];
static uint32_t seen[EXTRAS_PROGRESS_MAX_KEYS];
static uint32_t musicKey = UINT32_MAX;
static unsigned seenCount;
static bool initialized, dirty;

typedef struct {
    bool exists, valid, blocked;
    uint64_t generation;
    uint32_t musicKey;
    unsigned count;
    uint32_t keys[EXTRAS_PROGRESS_MAX_KEYS];
} Copy;
typedef struct { Copy copies[2]; unsigned char bytes[EXTRAS_PROGRESS_BYTES + 1]; } Work;

static bool fail(const char *message)
{
    snprintf(errorText, sizeof errorText, "%s", message);
    return false;
}
static void put32(unsigned char *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (unsigned char)(value >> (8 * i));
}
static uint32_t get32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static uint32_t crc32(const unsigned char *data, size_t size)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}
static bool pathFor(char path[600], unsigned copy)
{
    const int length = snprintf(path, 600, "%s/extras_%c.dat", directoryPath, 'a' + (int)copy);
    return length > 0 && length < 600;
}
static void progressReadCopy(Work *work, unsigned index)
{
    Copy *copy = &work->copies[index];
    memset(copy, 0, sizeof *copy);
    char path[600];
    if (!pathFor(path, index)) { copy->blocked = true; return; }
    errno = 0;
    FILE *file = fopen(path, "rb");
    if (!file) { copy->blocked = errno != ENOENT; return; }
    copy->exists = true;
    unsigned char *data = work->bytes;
    const size_t size = fread(data, 1, sizeof work->bytes, file);
    copy->blocked = ferror(file) != 0;
    if (fclose(file) != 0) copy->blocked = true;
    if (copy->blocked) return;
    const uint32_t version = size >= 12 ? get32(data + 8) : 0;
    if (size >= 12 && !memcmp(data, signature, 8) && version > 2) copy->blocked = true;
    const size_t recordSize = version == 1 ? 1056u : EXTRAS_PROGRESS_BYTES;
    if ((version != 1 && version != 2) || size != recordSize || memcmp(data, signature, 8) ||
        get32(data + 12) != recordSize || crc32(data, recordSize - 4) != get32(data + recordSize - 4)) return;
    copy->generation = (uint64_t)get32(data + 16) | (uint64_t)get32(data + 20) << 32;
    copy->count = get32(data + 24);
    copy->musicKey = version == 1 ? UINT32_MAX : get32(data + 1052);
    if (!copy->generation || copy->count > EXTRAS_PROGRESS_MAX_KEYS) return;
    for (unsigned i = 0; i < EXTRAS_PROGRESS_MAX_KEYS; ++i) {
        const uint32_t key = get32(data + 28 + i * 4);
        if (i >= copy->count) { if (key) return; continue; }
        if (!key) return;
        for (unsigned j = 0; j < i; ++j) if (copy->keys[j] == key) return;
        copy->keys[i] = key;
    }
    copy->valid = true;
}
static bool progressReadPair(Work *work, int *active)
{
    progressReadCopy(work, 0);
    progressReadCopy(work, 1);
    *active = -1;
    if (work->copies[0].blocked || work->copies[1].blocked)
        return fail("No se reemplazan desbloqueos ilegibles o de una versión futura.");
    for (unsigned i = 0; i < 2; ++i)
        if (work->copies[i].valid && (*active < 0 || work->copies[i].generation > work->copies[*active].generation))
            *active = (int)i;
    if (*active < 0 && (work->copies[0].exists || work->copies[1].exists))
        return fail("Las dos copias de desbloqueos están dañadas; se conservan los archivos.");
    return true;
}

bool extrasProgressContains(uint32_t key)
{
    if (!key) return false;
    for (unsigned i = 0; i < seenCount; ++i) if (seen[i] == key) return true;
    return false;
}
bool extrasProgressInit(const char *directory)
{
    initialized = dirty = false;
    seenCount = 0;
    musicKey = UINT32_MAX;
    errorText[0] = directoryPath[0] = 0;
    if (!directory || !directory[0] || strlen(directory) >= sizeof directoryPath)
        return fail("La ruta de desbloqueos no es válida.");
    strcpy(directoryPath, directory);
    Work *work = malloc(sizeof *work);
    if (!work) return fail("Sin memoria para leer desbloqueos.");
    int active;
    const bool ok = progressReadPair(work, &active);
    if (ok && active >= 0) {
        seenCount = work->copies[active].count;
        memcpy(seen, work->copies[active].keys, seenCount * sizeof *seen);
        musicKey = work->copies[active].musicKey;
    }
    free(work);
    initialized = ok;
    return ok;
}
bool extrasProgressMark(uint32_t key)
{
    if (!initialized || !key) return fail("No se pudo registrar el desbloqueo.");
    if (extrasProgressContains(key)) return true;
    if (seenCount == EXTRAS_PROGRESS_MAX_KEYS) return fail("Se alcanzó el límite del registro de desbloqueos.");
    seen[seenCount++] = key;
    dirty = true;
    return true;
}
bool extrasProgressDirty(void) { return dirty; }
uint32_t extrasProgressMusic(void) { return musicKey; }
bool extrasProgressSetMusic(uint32_t key)
{
    if (!initialized) return fail("No se pudo registrar la canción de la rocola.");
    if (musicKey != key) { musicKey = key; dirty = true; }
    return true;
}
const char *extrasProgressError(void) { return errorText; }

bool extrasProgressFlush(void)
{
    if (!initialized) return fail("El registro de desbloqueos no está disponible.");
    if (!dirty) return true;
    Work *work = malloc(sizeof *work);
    if (!work) return fail("Sin memoria para escribir desbloqueos.");
    bool ok = false;
    int active;
    if (!progressReadPair(work, &active)) goto done;
    const uint64_t generation = active >= 0 ? work->copies[active].generation : 0;
    if (generation == UINT64_MAX) { fail("Se alcanzó el límite de versiones de desbloqueos."); goto done; }
    if (active >= 0)
        for (unsigned i = 0; i < work->copies[active].count; ++i)
            if (!extrasProgressMark(work->copies[active].keys[i])) goto done;
    const unsigned target = active < 0 ? 0u : (unsigned)active ^ 1u;
    unsigned char *data = work->bytes;
    memset(data, 0, EXTRAS_PROGRESS_BYTES);
    memcpy(data, signature, 8);
    put32(data + 8, 2); put32(data + 12, EXTRAS_PROGRESS_BYTES);
    put32(data + 16, (uint32_t)(generation + 1)); put32(data + 20, (uint32_t)((generation + 1) >> 32));
    put32(data + 24, seenCount);
    for (unsigned i = 0; i < seenCount; ++i) put32(data + 28 + i * 4, seen[i]);
    put32(data + 1052, musicKey);
    put32(data + EXTRAS_PROGRESS_BYTES - 4, crc32(data, EXTRAS_PROGRESS_BYTES - 4));
    char path[600];
    if (!pathFor(path, target)) { fail("La ruta de desbloqueos es demasiado larga."); goto done; }
    FILE *file = fopen(path, "wb");
    if (!file) { fail("No se pudo abrir la copia de desbloqueos."); goto done; }
    ok = fwrite(data, 1, EXTRAS_PROGRESS_BYTES, file) == EXTRAS_PROGRESS_BYTES && fflush(file) == 0;
    if (ok && SYNC_FILE(file) != 0) ok = false;
    if (fclose(file) != 0) ok = false;
    if (!ok) {
        // Si la primera escritura quedó a medias, todavía tenemos que poder intentarlo otra vez.
        if (active < 0) (void)remove(path);
        fail("No se pudieron guardar los desbloqueos; se conserva la copia anterior.");
        goto done;
    }
    progressReadCopy(work, target);
    ok = work->copies[target].valid && work->copies[target].generation == generation + 1 &&
         work->copies[target].count == seenCount && work->copies[target].musicKey == musicKey &&
         !memcmp(work->copies[target].keys, seen, seenCount * sizeof *seen);
    if (!ok) { fail("La copia escrita de desbloqueos no superó la validación."); goto done; }
    dirty = false;
    errorText[0] = 0;
done:
    free(work);
    return ok;
}

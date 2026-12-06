#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "saves.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#define MAKE_DIRECTORY(path) _mkdir(path)
#define SYNC_FILE(stream) _commit(_fileno(stream))
#define DIRECTORY_MODE(mode) (((mode) & _S_IFMT) == _S_IFDIR)
#else
#include <unistd.h>
#define MAKE_DIRECTORY(path) mkdir(path, 0777)
#define SYNC_FILE(stream) fsync(fileno(stream))
#define DIRECTORY_MODE(mode) S_ISDIR(mode)
#endif

static char saveDirectory[512], errorText[160];

typedef struct {
    bool exists, valid, ioError, incompatible;
    uint64_t generation;
    GameSave save;
    GameSettings settings;
} Copy;

typedef struct {
    Copy copies[2];
    uint8_t bytes[SAVE_FORMAT_BYTES + 1];
} SaveWork;

static bool fail(const char *message)
{
    snprintf(errorText, sizeof(errorText), "%s", message);
    return false;
}

static bool ready(void)
{
    return saveDirectory[0] || fail("El directorio de guardado no está inicializado.");
}

static SaveWork *allocateWork(void)
{
    SaveWork *work = malloc(sizeof *work);
    if (!work) fail("Sin memoria para preparar las partidas.");
    return work;
}

static bool pathFor(char path[600], bool settings, unsigned slot, unsigned copy)
{
    const int size = settings ?
        snprintf(path, 600, "%s/settings_%c.dat", saveDirectory, 'a' + (int)copy) :
        snprintf(path, 600, "%s/slot_%02u_%c.sav", saveDirectory, slot + 1, 'a' + (int)copy);
    return size > 0 && size < 600;
}

static bool directoryExists(const char *path)
{
    struct stat info;
    return stat(path, &info) == 0 && DIRECTORY_MODE(info.st_mode);
}

bool savesInit(const char *directory)
{
    errorText[0] = 0;
    saveDirectory[0] = 0;
    if (!directory || !directory[0] || strlen(directory) >= sizeof(saveDirectory))
        return fail("La ruta de guardado no es válida.");
    char path[sizeof(saveDirectory)];
    strcpy(path, directory);
    /* Si falta /3ds en la SD, la hacemos... las partidas de Unity se quedan tranquilitas. */
    for (size_t i = 1; path[i]; ++i) {
        if ((path[i] != '/' && path[i] != '\\') || path[i - 1] == ':') continue;
        const char separator = path[i];
        path[i] = 0;
        if (!directoryExists(path) && MAKE_DIRECTORY(path) != 0 && errno != EEXIST)
            return fail("No se pudo crear la carpeta de guardado.");
        path[i] = separator;
    }
    if (!directoryExists(path) && MAKE_DIRECTORY(path) != 0 && errno != EEXIST)
        return fail("No se pudo crear el directorio de guardado.");
    if (!directoryExists(path)) return fail("La ruta de guardado no es una carpeta.");
    strcpy(saveDirectory, path);
    return true;
}

static void readCopy(bool settings, unsigned slot, unsigned copy, Copy *result, uint8_t *bytes)
{
    memset(result, 0, sizeof *result);
    char path[600];
    if (!pathFor(path, settings, slot, copy)) {
        result->ioError = true;
        return;
    }
    FILE *file = fopen(path, "rb");
    if (!file) {
        result->ioError = errno != ENOENT;
        return;
    }
    result->exists = true;
    const size_t expected = settings ? SETTINGS_FORMAT_BYTES : SAVE_FORMAT_BYTES;
    const size_t size = fread(bytes, 1, expected + 1, file);
    result->ioError = ferror(file) != 0;
    if (fclose(file) != 0) result->ioError = true;
    if (result->ioError) return;
    result->valid = settings ?
        settingsFormatDecode(bytes, size, &result->settings, &result->generation) :
        saveFormatDecode(bytes, size, &result->save, &result->generation);
    if (!result->valid && size >= 12 && !memcmp(bytes, "KS3DSAV\0", 8)) {
        const uint32_t version = (uint32_t)bytes[8] | (uint32_t)bytes[9] << 8 |
                                 (uint32_t)bytes[10] << 16 | (uint32_t)bytes[11] << 24;
        result->incompatible = settings ? version != 1 && version != SETTINGS_FORMAT_VERSION :
                              version == 2 || (version != 1 && version != 3 && version != 4 && version != 5 &&
                                               version != 7 && version != SAVE_FORMAT_VERSION);
    }
}

static int newest(const Copy copies[2])
{
    if (copies[0].valid && copies[1].valid)
        return copies[1].generation > copies[0].generation ? 1 : 0;
    if (copies[0].valid) return 0;
    return copies[1].valid ? 1 : -1;
}

static bool readPair(bool settings, unsigned slot, SaveWork *work, int *active)
{
    Copy *copies = work->copies;
    readCopy(settings, slot, 0, &copies[0], work->bytes);
    readCopy(settings, slot, 1, &copies[1], work->bytes);
    *active = newest(copies);
    if (*active >= 0) return true;
    if (copies[0].ioError || copies[1].ioError)
        return fail("No se pudo leer el archivo de guardado.");
    if (copies[0].exists || copies[1].exists)
        return fail("El archivo está dañado o su versión no es compatible.");
    return false;
}

bool saveRead(unsigned slot, GameSave *save)
{
    errorText[0] = 0;
    if (!ready()) return false;
    if (slot >= SAVE_SLOT_COUNT || !save) return fail("El slot solicitado no es válido.");
    SaveWork *work = allocateWork();
    if (!work) return false;
    int active;
    const bool result = readPair(false, slot, work, &active);
    if (result) *save = work->copies[active].save;
    free(work);
    return result;
}

void savesList(GameSave slots[SAVE_SLOT_COUNT])
{
    errorText[0] = 0;
    if (!slots) {
        fail("La lista de partidas no es válida.");
        return;
    }
    memset(slots, 0, sizeof(GameSave) * SAVE_SLOT_COUNT);
    if (!ready()) return;
    SaveWork *work = allocateWork();
    if (!work) {
        for (unsigned slot = 0; slot < SAVE_SLOT_COUNT; ++slot) slots[slot].unreadable = true;
        return;
    }
    for (unsigned slot = 0; slot < SAVE_SLOT_COUNT; ++slot) {
        const Copy *copies = work->copies;
        int active;
        if (readPair(false, slot, work, &active))
            slots[slot] = copies[active].save;
        else
            slots[slot].unreadable = copies[0].exists || copies[1].exists ||
                                     copies[0].ioError || copies[1].ioError;
    }
    free(work);
}

static bool writeCopy(const char *path, const uint8_t *bytes, size_t size)
{
    FILE *file = fopen(path, "wb");
    if (!file) return fail("No se pudo abrir la nueva copia de guardado.");
    bool ok = fwrite(bytes, 1, size, file) == size;
    if (ok && fflush(file) != 0) ok = false;
    if (ok && SYNC_FILE(file) != 0) ok = false;
    if (fclose(file) != 0) ok = false;
    return ok || fail("No se pudo completar la escritura; se conserva la copia anterior.");
}

static bool writeRecord(unsigned slot, const GameSave *save, const GameSettings *preferences, bool languageOnly)
{
    const bool settings = preferences != NULL;
    SaveWork *work = allocateWork();
    if (!work) return false;
    uint8_t *bytes = work->bytes;
    Copy *copies = work->copies;
    bool result = false;
    /* Con fe, pero primero validamos... los datos malos no pueden pisar una partida buena. */
    if (settings ? !settingsFormatEncode(bytes, preferences, 1) :
                   !saveFormatEncode(bytes, save, 1)) {
        fail("Los datos de guardado no son válidos.");
        goto done;
    }
    int active;
    (void)readPair(settings, slot, work, &active);
    if (copies[0].ioError || copies[1].ioError) {
        fail("No se reemplaza una partida cuyo archivo no se pudo leer.");
        goto done;
    }
    if (copies[0].incompatible || copies[1].incompatible) {
        fail("El slot conserva una versión incompatible; hay que borrarlo explícitamente antes de reutilizarlo.");
        goto done;
    }
    if (active < 0 && (copies[0].exists || copies[1].exists)) {
        fail("El slot contiene datos incompatibles; hay que borrarlos explícitamente antes de reutilizarlo.");
        goto done;
    }
    const uint64_t generation = active >= 0 ? copies[active].generation : 0;
    if (generation == UINT64_MAX) {
        fail("Se alcanzó el límite de versiones del guardado.");
        goto done;
    }
    const unsigned destination = active >= 0 ? (unsigned)active ^ 1u : 0;
    if (settings) {
        GameSettings updated = languageOnly && active >= 0 ? copies[active].settings : *preferences;
        updated.language = preferences->language;
        (void)settingsFormatEncode(bytes, &updated, generation + 1);
    } else
        (void)saveFormatEncode(bytes, save, generation + 1);
    char path[600];
    if (!pathFor(path, settings, slot, destination)) {
        fail("La ruta de la nueva copia es demasiado larga.");
        goto done;
    }
    const size_t size = settings ? SETTINGS_FORMAT_BYTES : SAVE_FORMAT_BYTES;
    if (!writeCopy(path, bytes, size)) goto done;
    readCopy(settings, slot, destination, &copies[destination], work->bytes);
    if (!copies[destination].valid || copies[destination].generation != generation + 1) {
        fail("La copia escrita no superó la comprobación; se conserva la anterior.");
        goto done;
    }
    errorText[0] = 0;
    result = true;
done:
    free(work);
    return result;
}

bool saveWrite(unsigned slot, const GameSave *save)
{
    errorText[0] = 0;
    if (!ready()) return false;
    if (slot >= SAVE_SLOT_COUNT || !save) return fail("El slot solicitado no es válido.");
    return writeRecord(slot, save, NULL, false);
}

bool saveDelete(unsigned slot)
{
    errorText[0] = 0;
    if (!ready()) return false;
    if (slot >= SAVE_SLOT_COUNT) return fail("El slot solicitado no es válido.");
    bool ok = true;
    for (unsigned copy = 0; copy < 2; ++copy) {
        char path[600];
        if (!pathFor(path, false, slot, copy) ||
            (remove(path) != 0 && errno != ENOENT)) ok = false;
    }
    return ok || fail("No se pudo borrar toda la partida.");
}

bool settingsRead(GameSettings *settings)
{
    errorText[0] = 0;
    if (!ready()) return false;
    if (!settings) return fail("El destino de los ajustes no es válido.");
    SaveWork *work = allocateWork();
    if (!work) return false;
    int active;
    const bool result = readPair(true, 0, work, &active);
    if (result) *settings = work->copies[active].settings;
    free(work);
    return result;
}

bool settingsWrite(const GameSettings *settings)
{
    errorText[0] = 0;
    if (!ready()) return false;
    if (!settings) return fail("Los ajustes no son válidos.");
    return writeRecord(0, NULL, settings, false);
}

bool settingsReadLanguage(unsigned *language)
{
    GameSettings settings;
    if (!language) return fail("El destino del idioma no es válido.");
    if (!settingsRead(&settings)) return false;
    *language = settings.language;
    return true;
}

bool settingsWriteLanguage(unsigned language)
{
    errorText[0] = 0;
    if (!ready()) return false;
    if (language > 1) return fail("El idioma no es válido.");
    const GameSettings settings = gameSettingsDefault(language);
    return writeRecord(0, NULL, &settings, true);
}

const char *savesError(void)
{
    return errorText;
}

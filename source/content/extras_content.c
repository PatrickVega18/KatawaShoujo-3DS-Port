#include "extras.h"
#include "extras_data.h"
#include "video_paths.h"
#include <string.h>

typedef struct {
    const ExtrasEntry *entries;
    unsigned count;
} ExtrasCatalog;

#define CATALOG(entries) { entries, (unsigned)(sizeof entries / sizeof *entries) }
static const ExtrasCatalog catalogs[] = {
    [EXTRAS_JUKEBOX] = CATALOG(EXTRAS_MUSIC),
    [EXTRAS_GALLERY] = CATALOG(EXTRAS_IMAGES),
    [EXTRAS_CREDITS] = CATALOG(EXTRAS_CREDIT_LINES),
    [EXTRAS_CINEMA] = CATALOG(EXTRAS_VIDEOS)
};
#undef CATALOG

_Static_assert(sizeof EXTRAS_IMAGES / sizeof *EXTRAS_IMAGES <= 64, "Extras gallery mask");
_Static_assert(sizeof EXTRAS_VIDEOS / sizeof *EXTRAS_VIDEOS <= 64, "Extras cinema mask");
_Static_assert(sizeof EXTRAS_MUSIC / sizeof *EXTRAS_MUSIC <= 64, "Extras music mask");
_Static_assert(sizeof EXTRAS_MUSIC / sizeof *EXTRAS_MUSIC == sizeof EXTRAS_MUSIC_KEYS / sizeof *EXTRAS_MUSIC_KEYS,
               "Extras music keys");
_Static_assert(sizeof EXTRAS_IMAGES / sizeof *EXTRAS_IMAGES == sizeof EXTRAS_IMAGE_KEYS / sizeof *EXTRAS_IMAGE_KEYS,
               "Extras gallery keys");
_Static_assert(sizeof EXTRAS_VIDEOS / sizeof *EXTRAS_VIDEOS == sizeof EXTRAS_VIDEO_KEYS / sizeof *EXTRAS_VIDEO_KEYS,
               "Extras cinema keys");

static ExtrasUnlocks seen;

unsigned extrasContentCount(ExtrasSection section)
{
    return (unsigned)section < sizeof catalogs / sizeof *catalogs ? catalogs[section].count : 0;
}

const ExtrasEntry *extrasContentEntry(ExtrasSection section, unsigned index)
{
    return index < extrasContentCount(section) ? &catalogs[section].entries[index] : NULL;
}

uint32_t extrasContentKey(ExtrasSection section, unsigned index)
{
    if (index >= extrasContentCount(section)) return 0;
    if (section == EXTRAS_GALLERY) return EXTRAS_IMAGE_KEYS[index];
    if (section == EXTRAS_CINEMA) return EXTRAS_VIDEO_KEYS[index];
    if (section == EXTRAS_JUKEBOX) return EXTRAS_MUSIC_KEYS[index];
    return 0;
}

static uint64_t *unlockMask(ExtrasSection section)
{
    if (section == EXTRAS_GALLERY) return &seen.gallery;
    if (section == EXTRAS_CINEMA) return &seen.cinema;
    if (section == EXTRAS_JUKEBOX) return &seen.music;
    return NULL;
}

bool extrasContentUnlocked(ExtrasSection section, unsigned index)
{
    if (index >= extrasContentCount(section)) return false;
    const uint64_t *mask = unlockMask(section);
    return !mask || (*mask & (UINT64_C(1) << index)) != 0;
}

bool extrasContentUnlock(ExtrasSection section, unsigned index)
{
    uint64_t *mask = unlockMask(section);
    if (!mask || index >= extrasContentCount(section)) return false;
    const uint64_t bit = UINT64_C(1) << index;
    if (*mask & bit) return false;
    *mask |= bit;
    return true;
}

ExtrasUnlocks extrasContentGetUnlocks(void) { return seen; }
void extrasContentSetUnlocked(uint64_t gallery, uint64_t cinema) { seen.gallery = gallery; seen.cinema = cinema; }
void extrasContentResetUnlocks(void) { seen = (ExtrasUnlocks){0}; }

int extrasMusicIndexForPath(const char *path)
{
    if (!path) return -1;
    for (unsigned i = 0; i < extrasContentCount(EXTRAS_JUKEBOX); ++i)
        if (!strcmp(path, EXTRAS_MUSIC[i].path)) return (int)i;
    return -1;
}

int extrasMusicIndexForKey(uint32_t key)
{
    for (unsigned i = 0; i < extrasContentCount(EXTRAS_JUKEBOX); ++i)
        if (key == EXTRAS_MUSIC_KEYS[i]) return (int)i;
    return -1;
}

int extrasGalleryIndexForPath(const char *path)
{
    if (!path) return -1;
    for (unsigned i = 0; i < sizeof EXTRAS_IMAGE_ALIASES / sizeof *EXTRAS_IMAGE_ALIASES; ++i)
        if (!strcmp(EXTRAS_IMAGE_ALIASES[i].path, path)) return EXTRAS_IMAGE_ALIASES[i].index;
    return -1;
}

int extrasVideoIndexForPath(const char *path)
{
    if (!path) return -1;
    for (unsigned i = 0; i < extrasContentCount(EXTRAS_CINEMA); ++i) {
        const char *base = EXTRAS_VIDEOS[i].path;
        if (!strcmp(path, base) || !strcmp(path, localizedVideoPath(base, MENU_ES)) ||
            !strcmp(path, localizedVideoPath(base, MENU_EN))) return (int)i;
    }
    return -1;
}

const char *extrasVideoPath(unsigned index, MenuLanguage language)
{
    const ExtrasEntry *entry = extrasContentEntry(EXTRAS_CINEMA, index);
    return entry ? localizedVideoPath(entry->path, language) : NULL;
}

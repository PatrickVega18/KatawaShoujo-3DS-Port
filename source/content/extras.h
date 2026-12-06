#ifndef KS_EXTRAS_CONTENT_H
#define KS_EXTRAS_CONTENT_H

#include "core/menu/extras.h"
#include "core/menu/menu.h"

typedef struct {
    const char *path, *thumbnail;
    const char *title[2];
    bool heading;
} ExtrasEntry;

typedef struct { uint64_t gallery, cinema, music; } ExtrasUnlocks;

unsigned extrasContentCount(ExtrasSection section);
const ExtrasEntry *extrasContentEntry(ExtrasSection section, unsigned index);
uint32_t extrasContentKey(ExtrasSection section, unsigned index);
bool extrasContentUnlocked(ExtrasSection section, unsigned index);
bool extrasContentUnlock(ExtrasSection section, unsigned index);
ExtrasUnlocks extrasContentGetUnlocks(void);
void extrasContentSetUnlocked(uint64_t gallery, uint64_t cinema);
void extrasContentResetUnlocks(void);
int extrasGalleryIndexForPath(const char *path);
int extrasVideoIndexForPath(const char *path);
int extrasMusicIndexForPath(const char *path);
int extrasMusicIndexForKey(uint32_t key);
const char *extrasVideoPath(unsigned index, MenuLanguage language);

#endif

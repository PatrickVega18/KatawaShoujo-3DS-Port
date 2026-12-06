#ifndef KS_EXTRAS_PROGRESS_H
#define KS_EXTRAS_PROGRESS_H
#include <stdbool.h>
#include <stdint.h>

#define EXTRAS_PROGRESS_MAX_KEYS 256u
#define EXTRAS_PROGRESS_BYTES 1060u

/* Guardamos la clave, no el número de la lista... así reordenarla no pierde lo desbloqueado. */
bool extrasProgressInit(const char *directory);
bool extrasProgressContains(uint32_t key);
bool extrasProgressMark(uint32_t key);
/* UINT32_MAX deja elegir al juego... 0 pide silencio y cualquier otra clave apunta a una canción. */
uint32_t extrasProgressMusic(void);
bool extrasProgressSetMusic(uint32_t key);
bool extrasProgressDirty(void);
bool extrasProgressFlush(void);
const char *extrasProgressError(void);
#endif

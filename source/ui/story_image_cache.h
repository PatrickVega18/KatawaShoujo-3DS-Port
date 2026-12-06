#ifndef KS_STORY_IMAGE_CACHE_H
#define KS_STORY_IMAGE_CACHE_H

#include "platform/3ds/renderer.h"
#include <stdint.h>

enum { STORY_IMAGE_CACHE_COUNT = 24, STORY_IMAGE_CACHE_BYTES = 8 * 1024 * 1024,
       STORY_IMAGE_WARM_COUNT = 2, STORY_IMAGE_WARM_BYTES = 1536 * 1024 };

typedef struct { uint32_t id; const char *path; size_t bytes; } StoryImageAsset;
typedef struct {
    unsigned hits, coldLoads, prefetchedLoads, prefetchHits, evictions, failures;
    size_t bytes, peakBytes, maxRequiredBytes;
    uint64_t maxColdTicks, maxImportTicks;
} StoryImageCacheStats;

/* Las texturas las toca sólo el hilo de presentación... el otro sólo lee archivos.
   Si Init no puede arrancar el lector, seguimos con la lectura síncrona de siempre. */
void storyImageCacheInit(void);
void storyImageCacheShutdown(void);
RenderTexture *storyImageCacheTexture(uint32_t id);
/* Mientras preparamos, required se queda fijado... upcoming se atiende por orden de cercanía. */
bool storyImageCachePrepare(const StoryImageAsset *required, unsigned count,
                           const StoryImageAsset *upcoming, unsigned nextCount,
                           uint32_t block, bool covered);
StoryImageCacheStats storyImageCacheStats(void);

#endif

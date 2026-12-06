#include "video_paths.h"
#include "video_variants.h"
#include <string.h>

const char *localizedVideoPath(const char *base, MenuLanguage language)
{
    if (!base) return NULL;
    for (size_t i = 0; i < sizeof VIDEO_VARIANTS / sizeof *VIDEO_VARIANTS; ++i) {
        const VideoVariant *variant = &VIDEO_VARIANTS[i];
        if (variant->base && variant->path && variant->language == language &&
            !strcmp(variant->base, base)) return variant->path;
    }
    return base;
}

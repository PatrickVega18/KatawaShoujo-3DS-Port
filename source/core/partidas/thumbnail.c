#include "thumbnail.h"
#include <string.h>

bool thumbnailFromRotatedBgr8(const uint8_t *source, size_t bytes,
                              uint16_t output[THUMBNAIL_PIXELS])
{
    if (!source || !output || bytes != THUMBNAIL_SOURCE_BYTES) return false;
    memset(output, 0, THUMBNAIL_BYTES);
    for (unsigned y = 0; y < 24; ++y)
        for (unsigned x = 0; x < THUMBNAIL_WIDTH; ++x) {
            unsigned red = 0, green = 0, blue = 0;
            for (unsigned dy = 0; dy < 10; ++dy)
                for (unsigned dx = 0; dx < 10; ++dx) {
                    const unsigned sx = x * 10 + dx, sy = y * 10 + dy;
                    const uint8_t *pixel = source + (sx * THUMBNAIL_SOURCE_HEIGHT +
                        (THUMBNAIL_SOURCE_HEIGHT - 1 - sy)) * 3;
                    blue += pixel[0]; green += pixel[1]; red += pixel[2];
                }
            // Promediamos los cien píxeles y redondeamos una sola vez a RGB565... lo que sea que signifique xd.
            const unsigned r = (red * 31 + 12750) / 25500;
            const unsigned g = (green * 63 + 12750) / 25500;
            const unsigned b = (blue * 31 + 12750) / 25500;
            output[(y + 3) * THUMBNAIL_WIDTH + x] = (uint16_t)((r << 11) | (g << 5) | b);
        }
    return true;
}

static unsigned morton(unsigned x, unsigned y)
{
    unsigned result = 0;
    for (unsigned bit = 0; bit < 3; ++bit) {
        result |= ((x >> bit) & 1u) << (2 * bit);
        result |= ((y >> bit) & 1u) << (2 * bit + 1);
    }
    return result;
}

bool thumbnailSwizzle565(const uint16_t source[THUMBNAIL_PIXELS],
                         uint16_t output[THUMBNAIL_TEXTURE_PIXELS])
{
    if (!source || !output) return false;
    for (unsigned y = 0; y < THUMBNAIL_TEXTURE_HEIGHT; ++y)
        for (unsigned x = 0; x < THUMBNAIL_TEXTURE_WIDTH; ++x) {
            const unsigned tile = (y / 8) * (THUMBNAIL_TEXTURE_WIDTH / 8) + x / 8;
            const unsigned sx = x < THUMBNAIL_WIDTH ? x : THUMBNAIL_WIDTH - 1;
            const unsigned sy = y < THUMBNAIL_HEIGHT ? y : THUMBNAIL_HEIGHT - 1;
            output[tile * 64 + morton(x, y)] = source[sy * THUMBNAIL_WIDTH + sx];
        }
    return true;
}

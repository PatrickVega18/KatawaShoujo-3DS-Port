#ifndef KS_THUMBNAIL_H
#define KS_THUMBNAIL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define THUMBNAIL_WIDTH 40
#define THUMBNAIL_HEIGHT 30
#define THUMBNAIL_PIXELS (THUMBNAIL_WIDTH * THUMBNAIL_HEIGHT)
#define THUMBNAIL_BYTES (THUMBNAIL_PIXELS * 2)
#define THUMBNAIL_SOURCE_WIDTH 400
#define THUMBNAIL_SOURCE_HEIGHT 240
#define THUMBNAIL_SOURCE_BYTES (THUMBNAIL_SOURCE_WIDTH * THUMBNAIL_SOURCE_HEIGHT * 3)
#define THUMBNAIL_TEXTURE_WIDTH 64
#define THUMBNAIL_TEXTURE_HEIGHT 32
#define THUMBNAIL_TEXTURE_PIXELS (THUMBNAIL_TEXTURE_WIDTH * THUMBNAIL_TEXTURE_HEIGHT)

/* La 3DS lo entrega girado en BGR8, offset=(x * 240 + (239 - y)) * 3... la salida va por filas en RGB565 de 16 bits: 5 rojos, 6 verdes y 5 azules. */
bool thumbnailFromRotatedBgr8(const uint8_t *source, size_t bytes,
                              uint16_t output[THUMBNAIL_PIXELS]);
/* Van en orden Morton de 8x8... hasta completar 64x32 repetimos los bordes, que no entre basura de otros píxeles. */
bool thumbnailSwizzle565(const uint16_t source[THUMBNAIL_PIXELS],
                         uint16_t output[THUMBNAIL_TEXTURE_PIXELS]);

#endif

#ifndef FAST_DECODER_H
#define FAST_DECODER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void *handle;
    unsigned width;
    unsigned height;
    bool initialized;
    bool frameHeld;
} FastDecoder;

typedef struct {
    const uint8_t *planes[3];
    unsigned strides[3];
    unsigned width;
    unsigned height;
} FastVideoFrame;


bool fastDecoderOpen(FastDecoder *decoder, unsigned width, unsigned height);

/* Fast nos presta los planos del frame... úsalos antes de Pop y no los liberes por tu cuenta. */
bool fastDecoderDecode(FastDecoder *decoder, const void *packet, size_t bytes,
                       FastVideoFrame *frame);
bool fastDecoderPop(FastDecoder *decoder);
void fastDecoderClose(FastDecoder *decoder);
const char *fastDecoderError(void);
size_t fastDecoderLiveBytes(void);
size_t fastDecoderPeakBytes(void);

#ifdef __cplusplus
}
#endif

#endif

#include "fast_decoder.h"

#include <3ds.h>
#include <string.h>


typedef struct {
    const uint8_t *planes[3];
    int strides[3];
    int width;
    int height;
    int privateValues[3];
} SdkYuvImage;

_Static_assert(sizeof(void *) == 4, "Fast library requires ARM32");
_Static_assert(sizeof(SdkYuvImage) == 44, "Fast YUV ABI mismatch");
_Static_assert(offsetof(SdkYuvImage, width) == 24, "Fast YUV ABI mismatch");

extern void mwmomobiclipDecoderInitialize(void *(*allocate)(unsigned int),
                                          void (*release)(void *));
extern void mwmomobiclipDecoderFinalize(void);
extern bool mwmomobiclipDecoderCreate(void **handle, int width, int height,
                                      int maxBufferedFrames);
extern void mwmomobiclipDecoderRelease(void *handle);
extern bool mwmomobiclipDecoderUnpackFrame(void *handle, const void *packet);
extern bool mwmomobiclipDecoderGetFrame(void *handle, SdkYuvImage *frame);
extern bool mwmomobiclipDecoderPopFrame(void *handle);

enum {
    FAST_REFERENCE_FRAMES = 6,
    FAST_PACKET_CAPACITY = 64 * 1024,
    FAST_PACKET_PADDING = 64,
    FAST_ALLOCATION_LIMIT = 32,
    FAST_MEMORY_LIMIT = 6 * 1024 * 1024
};

typedef struct {
    void *pointer;
    size_t bytes;
} FastAllocation;


static FastDecoder *activeDecoder;
static FastAllocation allocations[FAST_ALLOCATION_LIMIT];
static uint8_t *packetBuffer;
static size_t liveBytes;
static size_t peakBytes;
static const char *lastError = "";

static bool fail(const char *message)
{
    lastError = message;
    return false;
}

static void *allocateLinear(unsigned int bytes)
{
    unsigned i;
    void *pointer;
    size_t reserved;
    if (!bytes || bytes > FAST_MEMORY_LIMIT) {
        fail("Fast: limite de RAM del decoder");
        return NULL;
    }
    reserved = ((size_t)bytes + 127u) & ~(size_t)127u;
    if (reserved > FAST_MEMORY_LIMIT - liveBytes) {
        fail("Fast: limite de RAM del decoder");
        return NULL;
    }
    for (i = 0; i < FAST_ALLOCATION_LIMIT; ++i)
        if (!allocations[i].pointer)
            break;
    if (i == FAST_ALLOCATION_LIMIT) {
        fail("Fast: demasiadas reservas");
        return NULL;
    }
    pointer = linearMemAlign(reserved, 128);
    if (!pointer) {
        fail("Fast: sin memoria lineal");
        return NULL;
    }
    memset(pointer, 0, reserved);
    allocations[i].pointer = pointer;
    allocations[i].bytes = reserved;
    liveBytes += reserved;
    if (liveBytes > peakBytes)
        peakBytes = liveBytes;
    return pointer;
}

static void releaseLinear(void *pointer)
{
    unsigned i;
    if (!pointer)
        return;
    for (i = 0; i < FAST_ALLOCATION_LIMIT; ++i) {
        if (allocations[i].pointer == pointer) {
            linearFree(pointer);
            liveBytes -= allocations[i].bytes;
            allocations[i].pointer = NULL;
            allocations[i].bytes = 0;
            return;
        }
    }
    fail("Fast: liberacion de puntero ajeno");
}

static bool ownsSpan(const uint8_t *pointer, size_t bytes)
{
    unsigned i;
    uintptr_t address = (uintptr_t)pointer;
    for (i = 0; i < FAST_ALLOCATION_LIMIT; ++i) {
        uintptr_t start = (uintptr_t)allocations[i].pointer;
        if (start && address >= start && address - start < allocations[i].bytes &&
            bytes <= allocations[i].bytes - (address - start))
            return true;
    }
    return false;
}

bool fastDecoderOpen(FastDecoder *decoder, unsigned width, unsigned height)
{
    if (!decoder)
        return fail("Fast: decoder nulo");
    if (activeDecoder)
        return fail("Fast: ya hay un decoder abierto");
    if (width != 400 || height != 240)
        return fail("Fast: esta prueba requiere 400x240");
    memset(decoder, 0, sizeof(*decoder));
    activeDecoder = decoder;
    liveBytes = peakBytes = 0;
    lastError = "";
    packetBuffer = allocateLinear(FAST_PACKET_CAPACITY + FAST_PACKET_PADDING);
    if (!packetBuffer) {
        fastDecoderClose(decoder);
        return false;
    }
    mwmomobiclipDecoderInitialize(allocateLinear, releaseLinear);
    decoder->initialized = true;
    if (!mwmomobiclipDecoderCreate(&decoder->handle, (int)width, (int)height,
                                   FAST_REFERENCE_FRAMES)) {
        if (!*lastError)
            fail("Fast: no se pudo crear el decoder");
        fastDecoderClose(decoder);
        return false;
    }
    decoder->width = width;
    decoder->height = height;
    return true;
}

bool fastDecoderDecode(FastDecoder *decoder, const void *packet, size_t bytes,
                       FastVideoFrame *frame)
{
    SdkYuvImage nativeFrame;
    unsigned i;
    if (frame)
        memset(frame, 0, sizeof(*frame));
    if (!decoder || activeDecoder != decoder || !decoder->handle || !frame)
        return fail("Fast: decoder cerrado o salida nula");
    if (decoder->frameHeld)
        return fail("Fast: falta Pop despues de Y2R");
    if (!packet || bytes < 4 || bytes > FAST_PACKET_CAPACITY)
        return fail("Fast: paquete fuera del limite");

    
    memcpy(packetBuffer, packet, bytes);
    memset(packetBuffer + bytes, 0, FAST_PACKET_PADDING);
    if (!mwmomobiclipDecoderUnpackFrame(decoder->handle, packetBuffer))
        return fail("Fast: no pudo decodificar el paquete");
    decoder->frameHeld = true;
    memset(&nativeFrame, 0, sizeof(nativeFrame));
    if (!mwmomobiclipDecoderGetFrame(decoder->handle, &nativeFrame))
        return fail("Fast: no entrego frame");
    if (nativeFrame.width != (int)decoder->width ||
        nativeFrame.height != (int)decoder->height)
        return fail("Fast: dimensiones YUV inesperadas");
    for (i = 0; i < 3; ++i) {
        unsigned width = i ? decoder->width / 2 : decoder->width;
        unsigned rows = i ? decoder->height / 2 : decoder->height;
        int stride = nativeFrame.strides[i];
        if (stride < (int)width || stride > 1024 ||
            !ownsSpan(nativeFrame.planes[i], (size_t)stride * (rows - 1) + width))
            return fail("Fast: plano YUV fuera de memoria lineal");
    }
    for (i = 0; i < 3; ++i) {
        frame->planes[i] = nativeFrame.planes[i];
        frame->strides[i] = (unsigned)nativeFrame.strides[i];
    }
    frame->width = decoder->width;
    frame->height = decoder->height;
    return true;
}

bool fastDecoderPop(FastDecoder *decoder)
{
    if (!decoder || activeDecoder != decoder || !decoder->handle ||
        !decoder->frameHeld)
        return fail("Fast: no hay frame prestado");
    if (!mwmomobiclipDecoderPopFrame(decoder->handle))
        return fail("Fast: no pudo liberar el frame");
    decoder->frameHeld = false;
    return true;
}

void fastDecoderClose(FastDecoder *decoder)
{
    unsigned i;
    if (!decoder || activeDecoder != decoder)
        return;
    if (decoder->handle)
        mwmomobiclipDecoderRelease(decoder->handle);
    if (decoder->initialized)
        mwmomobiclipDecoderFinalize();
    
    // Primero cerramos Fast... recién después recogemos la memoria que haya quedado pendiente.
    for (i = 0; i < FAST_ALLOCATION_LIMIT; ++i)
        if (allocations[i].pointer)
            releaseLinear(allocations[i].pointer);
    packetBuffer = NULL;
    memset(decoder, 0, sizeof(*decoder));
    activeDecoder = NULL;
}

const char *fastDecoderError(void) { return lastError; }
size_t fastDecoderLiveBytes(void) { return liveBytes; }
size_t fastDecoderPeakBytes(void) { return peakBytes; }

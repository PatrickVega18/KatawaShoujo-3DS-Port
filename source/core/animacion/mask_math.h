#ifndef KS_MASK_MATH_H
#define KS_MASK_MATH_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool additive;
    uint8_t offset;
} MaskParameters;


static inline MaskParameters maskParametersRamp(float progress, unsigned ramp)
{
    if (!(progress > 0.0f))
        return (MaskParameters){false, 255};
    if (progress > 1.0f)
        progress = 1.0f;
    const float offset = -1.0f + (1.0f + (float)ramp / 256.0f) * progress;
    const bool additive = offset >= 0.0f;
    const float magnitude = additive ? offset : -offset;
    return (MaskParameters){additive, (uint8_t)(magnitude * 255.0f + 0.5f)};
}

static inline MaskParameters maskParameters(float progress) { return maskParametersRamp(progress, 32); }

#endif

#ifndef KS_TIME_WARP_H
#define KS_TIME_WARP_H

#include <math.h>

/* La curva es acdc_generic(x, 10), de definitions.rpy de KSRE... con el mismo tirón al entrar y salir. */
static inline float acdcWarp(float value) {
    const float p = value < 0 ? 0 : value > 1 ? 1 : value;
    if (p < .1f) return (1 - cosf(15.7079633f * p)) / 18;
    if (p > .9f) return 1 - (1 - cosf(15.7079633f * (1 - p))) / 18;
    return (p - .05f) * (10.0f / 9.0f);
}

#endif

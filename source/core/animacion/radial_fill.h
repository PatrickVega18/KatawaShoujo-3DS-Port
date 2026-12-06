#ifndef KS_RADIAL_FILL_H
#define KS_RADIAL_FILL_H

#include <math.h>
#include <stddef.h>

/* El abanico empieza arriba y gira en sentido horario... como Radial360/Top de Unity, no al revés porfa. */
static inline size_t radialFillBoundary(float progress, float points[6][2])
{
    if (!isfinite(progress) || progress <= 0) return 0;
    if (progress > 1) progress = 1;
    const float turn = 6.28318530718f;
    const float angle = progress * turn;
    size_t count = 0;
    points[count][0] = .5f; points[count++][1] = 0;
    const float corners[4][2] = {{1,0},{1,1},{0,1},{0,0}};
    for (unsigned i = 0; i < 4; ++i) {
        if (angle <= turn * (.125f + .25f * (float)i)) break;
        points[count][0] = corners[i][0]; points[count++][1] = corners[i][1];
    }
    const float dx = sinf(angle), dy = -cosf(angle);
    const float scale = .5f / fmaxf(fabsf(dx), fabsf(dy));
    points[count][0] = .5f + dx * scale;
    points[count++][1] = .5f + dy * scale;
    return count;
}

#endif

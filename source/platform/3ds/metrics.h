#ifndef KS_METRICS_H
#define KS_METRICS_H

#include "perfil.h"
#include <stddef.h>

enum { METRICS_LINE_COUNT = 3, METRICS_LINE_BYTES = 64 };

void metricsInit(const PerfilEstado *profile);
void metricsFrameReset(void);
/* El cronómetro arranca después de esperar a la GPU y al refresco... esa espera no cuenta. */
void metricsFrameBegin(void);
void metricsFrameEnd(float gpuMs);
/* La caché ya está dentro de la RAM lineal... no la contemos dos veces, por favor. */
void metricsMemory(size_t cacheBytes, size_t cacheCapacity);
/* Si el tiempo sale negativo, no tenemos esa medición... no es que viajamos al pasado. */
void metricsVideo(float cpuMs, float y2rMs, float fps, float targetFps);
const char (*metricsLines(void))[METRICS_LINE_BYTES];

#endif

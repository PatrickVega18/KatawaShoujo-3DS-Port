#include "metrics.h"
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static PerfilEstado profile;
static char lines[METRICS_LINE_COUNT][METRICS_LINE_BYTES];
static u64 intervalStart, workStart, workTicks, lastFrameEnd;
static unsigned frames, gpuSamples;
static float gpuTotal, cpuTime, gpuTime, videoY2r, frameRate, targetRate;
static bool videoMode, frameStarted, acceptGpuSample;
static size_t imageCacheBytes, imageCacheCapacity;

static void decimal(char text[12], float value)
{
    if (!isfinite(value) || value < 0) strcpy(text, "N/D");
    else if (value >= 999.95f) strcpy(text, ">999");
    else {
        const unsigned tenths = (unsigned)(value * 10 + .5f);
        snprintf(text, 12, "%u.%u", tenths / 10, tenths % 10);
    }
}

static void milliseconds(char text[12], float value)
{
    decimal(text, value);
    if (strcmp(text, "N/D")) strcat(text, "ms");
}

static void percentage(char text[12], float milliseconds)
{
    // Ese 100 % es el tiempo disponible para un frame... no significa que toda la consola esté al límite.
    decimal(text, targetRate > 0 ? milliseconds * targetRate / 10 : -1);
    if (strcmp(text, "N/D")) strcat(text, "%");
}

void metricsMemory(size_t cacheBytes, size_t cacheCapacity)
{
    char normal[12], normalMax[12], linear[12], linearMax[12], cache[12], cacheMax[12];
    const struct mallinfo heap = mallinfo();
    const u32 normalCapacity = envGetHeapSize(), normalUsed = (u32)heap.uordblks;
    const u32 linearCapacity = envGetLinearHeapSize(), linearFree = linearSpaceFree();
    imageCacheBytes = cacheBytes;
    imageCacheCapacity = cacheCapacity;
    decimal(normal, normalCapacity && normalUsed <= normalCapacity ? (float)normalUsed / 1048576 : -1);
    decimal(normalMax, (float)normalCapacity / 1048576);
    decimal(linear, linearCapacity && linearFree <= linearCapacity ?
        (float)(linearCapacity - linearFree) / 1048576 : -1);
    decimal(linearMax, (float)linearCapacity / 1048576);
    decimal(cache, cacheBytes <= cacheCapacity ? (float)cacheBytes / 1048576 : -1);
    decimal(cacheMax, (float)cacheCapacity / 1048576);
    snprintf(lines[1], sizeof(lines[1]), "N %.5s/%.5s L %.5s/%.5s C %.5s/%.5s MiB",
             normal, normalMax, linear, linearMax, cache, cacheMax);
}

static void refreshLines(void)
{
    char fps[12], target[12], cpu[12], gpu[12], y2r[12], maximum[12];
    decimal(fps, frameRate);
    decimal(target, targetRate > 0 ? targetRate : -1);
    percentage(cpu, cpuTime);
    percentage(gpu, gpuTime);
    milliseconds(y2r, videoY2r);
    metricsMemory(imageCacheBytes, imageCacheCapacity);
    if (profile.memoriaValida)
        snprintf(maximum, sizeof(maximum), "%lu", (unsigned long)(profile.memoriaLimiteBytes / 1048576));
    else strcpy(maximum, "N/D");
    const char *model = profile.modeloValido ? (profile.esNew ? "NEW" : "OLD") : "?";
    const char *build = !strcmp(perfilNombre(), "OLD_NEW") ? "OLD+NEW" : perfilNombre();
    snprintf(lines[0], sizeof(lines[0]), "%s %s %s/%sFPS Max%s", model, build, fps, target, maximum);
    if (videoMode)
        snprintf(lines[2], sizeof(lines[2]), "CPU~ %s | GPU~ N/D | Y2R %s", cpu, y2r);
    else
        snprintf(lines[2], sizeof(lines[2]), "CPU~ %s | GPU~ %s", cpu, gpu);
}

static void resetWindow(u64 now)
{
    intervalStart = lastFrameEnd = now;
    workTicks = 0;
    frames = gpuSamples = 0;
    gpuTotal = 0;
    frameStarted = false;
}

static void clearFrameTiming(u64 now)
{
    resetWindow(now);
    cpuTime = gpuTime = videoY2r = -1;
    frameRate = 0;
    refreshLines();
}

void metricsFrameReset(void)
{
    clearFrameTiming(svcGetSystemTick());
}

void metricsInit(const PerfilEstado *selected)
{
    memset(&profile, 0, sizeof(profile));
    if (selected) profile = *selected;
    targetRate = 0;
    imageCacheBytes = imageCacheCapacity = 0;
    videoMode = true;
    metricsFrameReset();
}

void metricsFrameBegin(void)
{
    const u64 now = svcGetSystemTick();
    acceptGpuSample = !videoMode && now >= lastFrameEnd;
    if (!acceptGpuSample) {
        videoMode = false;
        targetRate = 60;
        clearFrameTiming(now);
    }
    workStart = now;
    frameStarted = true;
}

void metricsFrameEnd(float gpuMs)
{
    if (!frameStarted) return;
    frameStarted = false;
    const u64 now = svcGetSystemTick();
    if (now < workStart) {
        clearFrameTiming(now);
        return;
    }
    lastFrameEnd = now;
    workTicks += now - workStart;
    ++frames;
    if (acceptGpuSample && isfinite(gpuMs) && gpuMs >= 0) {
        gpuTotal += gpuMs;
        ++gpuSamples;
    }
    const u64 interval = now - intervalStart;
    if (interval < SYSCLOCK_ARM11 / 2u) return;
    frameRate = (float)((double)frames * SYSCLOCK_ARM11 / (double)interval);
    cpuTime = (float)((double)workTicks * 1000 / ((double)SYSCLOCK_ARM11 * frames));
    gpuTime = gpuSamples ? gpuTotal / gpuSamples : -1;
    refreshLines();
    resetWindow(now);
}

void metricsVideo(float cpuMs, float y2rMs, float fps, float targetFps)
{
    videoMode = true;
    cpuTime = cpuMs;
    gpuTime = -1;
    videoY2r = y2rMs;
    frameRate = fps;
    targetRate = isfinite(targetFps) && targetFps > 0 ? targetFps : 0;
    imageCacheBytes = imageCacheCapacity = 0;
    resetWindow(svcGetSystemTick());
    refreshLines();
}

const char (*metricsLines(void))[METRICS_LINE_BYTES]
{
    return lines;
}

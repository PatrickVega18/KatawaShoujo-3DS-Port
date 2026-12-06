#ifndef KS_PERFORMANCE_TRACE_H
#define KS_PERFORMANCE_TRACE_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    PERFORMANCE_APT, PERFORMANCE_ACTIONS, PERFORMANCE_WAIT, PERFORMANCE_UPDATE,
    PERFORMANCE_UI, PERFORMANCE_AUDIO, PERFORMANCE_SCENE, PERFORMANCE_DRAW,
    PERFORMANCE_PROGRESS, PERFORMANCE_CAPTURE, PERFORMANCE_SAVE, PERFORMANCE_SETTINGS,
    PERFORMANCE_STAGE_COUNT
} PerformanceStage;

typedef enum {
    PERFORMANCE_GPU_VISIBLE, PERFORMANCE_GPU_NO_SUBMISSION, PERFORMANCE_GPU_CAPTURE,
    PERFORMANCE_GPU_FENCE, PERFORMANCE_GPU_REOPEN, PERFORMANCE_GPU_RESUME,
    PERFORMANCE_GPU_CLOCK, PERFORMANCE_GPU_INVALID
} PerformanceGpuStatus;

enum { PERFORMANCE_EVENT_SLEEP = 1, PERFORMANCE_EVENT_WAKE = 2,
       PERFORMANCE_EVENT_SUSPEND = 4, PERFORMANCE_EVENT_RESTORE = 8,
       PERFORMANCE_EVENT_CLOCK = 16, PERFORMANCE_EVENT_VIDEO = 32, PERFORMANCE_EVENT_EXIT = 64 };

typedef struct {
    uint32_t node, bank, historyRevision;
    uint8_t mode, view, phase, popup, action;
    bool dragging, transitioning, covered;
    float stereo;
} PerformanceContext;

/* Mientras jugamos sólo miramos reloj y memoria... escribir el informe espera hasta la salida. */
void performanceInit(void);
void performanceBegin(void);
void performanceStage(PerformanceStage stage);
void performanceContext(const PerformanceContext *context);
void performanceEvent(unsigned event);
uint32_t performanceGpuSubmit(void);
void performanceGpuRead(uint32_t submission, float rawMilliseconds, PerformanceGpuStatus status);
void performanceEnd(void);
bool performanceWrite(const char *path, const char *version, const char *profile, const char *model);

#endif

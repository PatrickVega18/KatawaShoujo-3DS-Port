#include "performance_trace.h"
#ifdef __3DS__
#include <3ds.h>
#endif
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum {
    MODE_COUNT = 3, VIEW_COUNT = 8, STEREO_COUNT = 2,
    PRESENTATION_COUNT = 2,
    BASE_CONTEXTS = MODE_COUNT * VIEW_COUNT * STEREO_COUNT * PRESENTATION_COUNT,
    CONTEXT_COUNT = BASE_CONTEXTS + MODE_COUNT * STEREO_COUNT * PRESENTATION_COUNT,
    HISTORY_VIEW = 6,
    SLOW_COUNT = 16, GPU_STATUS_COUNT = PERFORMANCE_GPU_INVALID + 1
};

typedef struct {
    uint64_t total, work, wait;
    uint32_t ticks[PERFORMANCE_STAGE_COUNT];
    uint32_t id, events, gpuSubmission;
    PerformanceContext context, gpuContext;
    float gpuMs;
    uint16_t saturated;
    uint8_t gpuStatus;
    bool submitted, gpuRead, gpuHasContext;
} Record;

typedef struct {
    uint64_t loopTicks, workTicks, waitTicks, gpuUs;
    uint32_t maxLoop, maxWork, maxWait, maxGpu;
    uint32_t loops, frames, excluded, submitted;
    uint32_t gpu[GPU_STATUS_COUNT];
} Summary;

static struct {
    Summary summaries[CONTEXT_COUNT];
    Record current, worst[PERFORMANCE_STAGE_COUNT], worstGpu, slow[SLOW_COUNT];
    PerformanceContext context, gpuContext;
    uint64_t stageStart;
    uint32_t lastId, pendingEvents, gpuId, gpuEvents, total, submitted, excluded, slowTotal;
    uint32_t unassignedGpu[GPU_STATUS_COUNT];
    unsigned slowNext, slowSize;
    PerformanceStage stage;
    bool open, hasTick;
} trace;

_Static_assert(sizeof(trace) < 16u * 1024, "El diagnóstico debe usar menos de 16 KiB de RAM");
_Static_assert(PERFORMANCE_STAGE_COUNT <= 16, "La máscara debe cubrir todas las etapas");

static const char *const stageNames[PERFORMANCE_STAGE_COUNT] = {
    "apt", "acciones", "espera", "actualizacion", "interfaz", "audio",
    "escena", "dibujo", "extras", "captura", "guardado", "ajustes"
};
static const char *const gpuNames[GPU_STATUS_COUNT] = {
    "visible", "sin_envio", "captura", "barrera", "reapertura", "reanudar", "reloj", "invalida"
};

static uint32_t limited(uint64_t value)
{
    return value <= UINT32_MAX ? (uint32_t)value : UINT32_MAX;
}

static void increment(uint32_t *value)
{
    if (*value != UINT32_MAX) ++*value;
}

static void addTime(uint64_t *total, uint64_t ticks)
{
    *total = ticks <= UINT64_MAX - *total ? *total + ticks : UINT64_MAX;
}

static void maximum(uint32_t *max, uint64_t ticks)
{
    if (ticks > *max) *max = limited(ticks);
}

static Summary *summaryFor(const PerformanceContext *context)
{
    if (context->mode >= MODE_COUNT || context->view >= VIEW_COUNT) return NULL;
    const bool historyDrag = context->view == HISTORY_VIEW && context->dragging;
    const unsigned group = historyDrag ? context->mode : context->mode * VIEW_COUNT + context->view;
    const unsigned stereo = context->stereo > 0 ? 1u : 0u;
    const unsigned presentation = context->transitioning || context->covered ? 1u : 0u;
    return &trace.summaries[(historyDrag ? BASE_CONTEXTS : 0u) +
                            (group * STEREO_COUNT + stereo) * PRESENTATION_COUNT + presentation];
}

static void finishStage(uint64_t now)
{
    Record *frame = &trace.current;
    if (now < trace.stageStart) frame->events |= PERFORMANCE_EVENT_CLOCK;
    else {
        const uint64_t delta = now - trace.stageStart;
        uint32_t *ticks = &frame->ticks[trace.stage];
        if (delta > UINT32_MAX - *ticks) frame->saturated |= (uint16_t)(1u << trace.stage);
        *ticks = delta <= UINT32_MAX - *ticks ? *ticks + (uint32_t)delta : UINT32_MAX;
        addTime(&frame->total, delta);
        if (trace.stage != PERFORMANCE_APT && trace.stage != PERFORMANCE_WAIT)
            addTime(&frame->work, delta);
        if (trace.stage == PERFORMANCE_WAIT) addTime(&frame->wait, delta);
    }
    trace.stageStart = now;
    trace.hasTick = true;
}

static void finishFrame(uint64_t now)
{
    finishStage(now);
    Record *frame = &trace.current;
    Summary *summary = summaryFor(&frame->context);
    increment(&trace.total);
    if (frame->events) {
        increment(&trace.excluded);
        if (summary) increment(&summary->excluded);
        if (trace.gpuId == frame->id) trace.gpuEvents |= frame->events;
    } else {
        if (summary) {
            increment(&summary->loops);
            if (frame->submitted) increment(&summary->frames);
            addTime(&summary->loopTicks, frame->total);
            addTime(&summary->workTicks, frame->work);
            addTime(&summary->waitTicks, frame->wait);
            maximum(&summary->maxLoop, frame->total);
            maximum(&summary->maxWork, frame->work);
            maximum(&summary->maxWait, frame->wait);
        }
        for (unsigned stage = 0; stage < PERFORMANCE_STAGE_COUNT; ++stage)
            if (frame->ticks[stage] > trace.worst[stage].ticks[stage])
                trace.worst[stage] = *frame;
    }
    if (frame->gpuRead && frame->gpuStatus == PERFORMANCE_GPU_VISIBLE &&
        (!trace.worstGpu.id || frame->gpuMs > trace.worstGpu.gpuMs)) trace.worstGpu = *frame;
    if (frame->events || frame->total >= SYSCLOCK_ARM11 / 10u) {
        trace.slow[trace.slowNext] = *frame;
        trace.slowNext = (trace.slowNext + 1) % SLOW_COUNT;
        if (trace.slowSize != SLOW_COUNT) ++trace.slowSize;
        increment(&trace.slowTotal);
    }
    trace.open = false;
}

void performanceInit(void)
{
    memset(&trace, 0, sizeof trace);
}

void performanceBegin(void)
{
    const uint64_t now = svcGetSystemTick();
    if (trace.open) finishFrame(now);
    else if (trace.hasTick && now < trace.stageStart) trace.pendingEvents |= PERFORMANCE_EVENT_CLOCK;
    memset(&trace.current, 0, sizeof trace.current);
    if (!++trace.lastId) ++trace.lastId;
    trace.current.id = trace.lastId;
    trace.current.context = trace.context;
    trace.current.events = trace.pendingEvents;
    trace.current.gpuMs = -1.0f;
    trace.current.gpuStatus = PERFORMANCE_GPU_NO_SUBMISSION;
    trace.pendingEvents = 0;
    trace.stage = PERFORMANCE_APT;
    trace.stageStart = now;
    trace.open = true;
}

void performanceStage(PerformanceStage stage)
{
    if (!trace.open || (unsigned)stage >= PERFORMANCE_STAGE_COUNT || stage == trace.stage) return;
    finishStage(svcGetSystemTick());
    trace.stage = stage;
}

void performanceContext(const PerformanceContext *context)
{
    if (!context) return;
    trace.context = *context;
    if (trace.open) trace.current.context = *context;
}

void performanceEvent(unsigned event)
{
    if (trace.open) trace.current.events |= event;
    else trace.pendingEvents |= event;
}

uint32_t performanceGpuSubmit(void)
{
    if (!trace.open) return 0;
    if (!trace.current.submitted) {
        trace.current.submitted = true;
        increment(&trace.submitted);
        Summary *summary = summaryFor(&trace.current.context);
        if (summary) increment(&summary->submitted);
        trace.gpuId = trace.current.id;
        trace.gpuEvents = trace.current.events;
        trace.gpuContext = trace.current.context;
    }
    return trace.current.id;
}

void performanceGpuRead(uint32_t submission, float rawMilliseconds, PerformanceGpuStatus status)
{
    if (!trace.open) return;
    const bool matches = submission && submission == trace.gpuId;
    if ((unsigned)status >= GPU_STATUS_COUNT) status = PERFORMANCE_GPU_INVALID;
    if (status == PERFORMANCE_GPU_VISIBLE) {
        const uint32_t events = trace.gpuEvents | trace.current.events;
        if (!matches || !isfinite(rawMilliseconds) || rawMilliseconds < 0)
            status = PERFORMANCE_GPU_INVALID;
        else if (events & PERFORMANCE_EVENT_CLOCK) status = PERFORMANCE_GPU_CLOCK;
        else if (events & PERFORMANCE_EVENT_VIDEO) status = PERFORMANCE_GPU_REOPEN;
        else if (events) status = PERFORMANCE_GPU_RESUME;
    }
    Summary *summary = matches ? summaryFor(&trace.gpuContext) : NULL;
    uint32_t *gpu = summary ? summary->gpu : trace.unassignedGpu;
    increment(&gpu[status]);
    if (status == PERFORMANCE_GPU_VISIBLE && summary) {
        const double us = (double)rawMilliseconds * 1000.0;
        const uint32_t bounded = us >= UINT32_MAX - .5 ? UINT32_MAX : (uint32_t)(us + .5);
        addTime(&summary->gpuUs, bounded);
        maximum(&summary->maxGpu, bounded);
    }
    // Este tiempo es del dibujo anterior... aunque en pantalla ya estemos mirando otra cosa.
    trace.current.gpuRead = true;
    trace.current.gpuSubmission = submission;
    trace.current.gpuStatus = (uint8_t)status;
    trace.current.gpuMs = rawMilliseconds;
    trace.current.gpuHasContext = matches;
    if (matches) {
        trace.current.gpuContext = trace.gpuContext;
        trace.gpuId = trace.gpuEvents = 0;
    }
}

void performanceEnd(void)
{
    if (trace.open) finishFrame(svcGetSystemTick());
}

static double ms(uint64_t ticks)
{
    return (double)ticks * 1000.0 / SYSCLOCK_ARM11;
}

static void writeContext(FILE *file, const char *prefix, const PerformanceContext *context)
{
    fprintf(file, " %smode=%u %sview=%u %sphase=%u %spopup=%u %sstereo=%.3f %sdrag=%u"
                  " %stransicion=%u %scubierto=%u %saccion=%u"
                  " %snode=%" PRIu32 " %sbank=%" PRIu32 " %shistory=%" PRIu32,
            prefix, (unsigned)context->mode, prefix, (unsigned)context->view,
            prefix, (unsigned)context->phase, prefix, (unsigned)context->popup,
            prefix, (double)context->stereo, prefix, (unsigned)context->dragging,
            prefix, (unsigned)context->transitioning, prefix, (unsigned)context->covered, prefix, (unsigned)context->action,
            prefix, context->node, prefix, context->bank, prefix, context->historyRevision);
}

static void writeGpuCounts(FILE *file, const uint32_t counts[GPU_STATUS_COUNT])
{
    uint64_t rejected = 0;
    for (unsigned status = 0; status < GPU_STATUS_COUNT; ++status) {
        fprintf(file, " gpu_%s=%" PRIu32, gpuNames[status], counts[status]);
        if (status != PERFORMANCE_GPU_VISIBLE) rejected += counts[status];
    }
    fprintf(file, " gpu_rechazadas=%" PRIu64, rejected);
}

static void writeSummary(FILE *file, unsigned index, const Summary *summary)
{
    const bool historyDrag = index >= BASE_CONTEXTS;
    if (historyDrag) index -= BASE_CONTEXTS;
    const unsigned presentation = index % PRESENTATION_COUNT;
    const unsigned stereo = index / PRESENTATION_COUNT % STEREO_COUNT;
    const unsigned group = index / (PRESENTATION_COUNT * STEREO_COUNT);
    const uint32_t loops = summary->loops, gpu = summary->gpu[PERFORMANCE_GPU_VISIBLE];
    uint64_t gpuReads = 0;
    for (unsigned status = 0; status < GPU_STATUS_COUNT; ++status) gpuReads += summary->gpu[status];
    if (!loops && !summary->excluded && !summary->submitted && !gpuReads) return;
    fprintf(file, "mode=%u view=%u stereo=%u presentacion=%s arrastre=%u"
                  " vueltas=%" PRIu32 " cuadros=%" PRIu32 " excluidos=%" PRIu32
                  " gpu_envios=%" PRIu32 " gpu_lecturas=%" PRIu64,
            historyDrag ? group : group / VIEW_COUNT, historyDrag ? HISTORY_VIEW : group % VIEW_COUNT,
            stereo, presentation ? "transicion" : "estable", (unsigned)historyDrag,
            loops, summary->frames, summary->excluded, summary->submitted, gpuReads);
    writeGpuCounts(file, summary->gpu);
    fprintf(file, " fps=%.3f loop_total_ms=%.3f loop_media_ms=%.3f loop_max_ms=%.3f"
                  " trabajo_total_ms=%.3f trabajo_media_ms=%.3f trabajo_max_ms=%.3f"
                  " espera_total_ms=%.3f espera_media_ms=%.3f espera_max_ms=%.3f"
                  " gpu_total_ms=%.3f gpu_media_ms=%.3f gpu_max_ms=%.3f\n",
            summary->loopTicks ? (double)summary->frames * SYSCLOCK_ARM11 / (double)summary->loopTicks : 0.0,
            ms(summary->loopTicks), loops ? ms(summary->loopTicks) / loops : 0.0, ms(summary->maxLoop),
            ms(summary->workTicks), loops ? ms(summary->workTicks) / loops : 0.0, ms(summary->maxWork),
            ms(summary->waitTicks), loops ? ms(summary->waitTicks) / loops : 0.0, ms(summary->maxWait),
            (double)summary->gpuUs / 1000.0, gpu ? (double)summary->gpuUs / (1000.0 * gpu) : 0.0,
            (double)summary->maxGpu / 1000.0);
}

static void writeRecord(FILE *file, const Record *frame)
{
    fprintf(file, "id=%" PRIu32 " eventos=%" PRIu32 " envio=%u total_ms=%.3f trabajo_ms=%.3f espera_ms=%.3f"
                  " etapas_saturadas=%u",
            frame->id, frame->events, (unsigned)frame->submitted, ms(frame->total), ms(frame->work), ms(frame->wait),
            (unsigned)frame->saturated);
    writeContext(file, "", &frame->context);
    for (unsigned stage = 0; stage < PERFORMANCE_STAGE_COUNT; ++stage)
        fprintf(file, " %s_ms=%.3f", stageNames[stage], ms(frame->ticks[stage]));
    if (frame->gpuRead) {
        fprintf(file, " gpu=%s gpu_id=%" PRIu32 " gpu_cruda_ms=%.3f",
                gpuNames[frame->gpuStatus], frame->gpuSubmission, (double)frame->gpuMs);
        if (frame->gpuHasContext) writeContext(file, "gpu_", &frame->gpuContext);
    } else fprintf(file, " gpu=sin_lectura");
    fprintf(file, "\n");
}

bool performanceWrite(const char *path, const char *version, const char *profile, const char *model)
{
    if (!path) return false;
    FILE *file = fopen(path, "wb");
    if (!file) return false;
    fprintf(file, "Katawa Shoujo 3DS | traza 1\nversion=%s perfil=%s modelo=%s SYSCLOCK_ARM11=%" PRIu32 "\n"
                  "Salida limpia. Cuadros completos en RAM, anillo de 16 lentos (>=100 ms) o con eventos.\n"
                  "Mode 0 titulo / 1 prologo / 2 historia. View 0-6 menu / 7 juego. Stereo 0 no / 1 si.\n"
                  "Presentacion transicion agrupa los fundidos y las pantallas cubiertas. Arrastre separa Historial.\n"
                  "Eventos (mascara): 1 dormir, 2 despertar, 4 suspender, 8 restaurar, 16 reloj, 32 video, 64 salida.\n"
                  "Medias y maximos por etapa excluyen cuadros con eventos de sistema o reloj.\n"
                  "Etapas y maximos CPU saturan a 32 bits de ticks; maximo GPU a 32 bits de microsegundos.\n"
                  "Trabajo incluye todas las etapas salvo APT y espera; el HUD mide su propio intervalo.\n"
                  "GPU es tiempo de cola; FPS es envios visibles por tiempo de vueltas, no una lectura del LCD.\n"
                  "Medias en cero sin muestras. No se confirma rendimiento fisico con pruebas de PC.\n"
                  "vueltas=%" PRIu32 " envios=%" PRIu32 " excluidos=%" PRIu32 " lentos_o_eventos=%" PRIu32 " retenidos=%u\n",
            version ? version : "?", profile ? profile : "?", model ? model : "?", (uint32_t)SYSCLOCK_ARM11,
            trace.total, trace.submitted, trace.excluded, trace.slowTotal, trace.slowSize);
    fprintf(file, "[resumen_por_contexto]\n");
    for (unsigned i = 0; i < CONTEXT_COUNT; ++i) writeSummary(file, i, &trace.summaries[i]);
    fprintf(file, "sin_contexto");
    writeGpuCounts(file, trace.unassignedGpu);
    fprintf(file, "\n[cuadros_lentos_y_eventos]\n");
    const unsigned oldest = (trace.slowNext + SLOW_COUNT - trace.slowSize) % SLOW_COUNT;
    for (unsigned i = 0; i < trace.slowSize; ++i) writeRecord(file, &trace.slow[(oldest + i) % SLOW_COUNT]);
    fprintf(file, "[peor_por_etapa]\n");
    for (unsigned stage = 0; stage < PERFORMANCE_STAGE_COUNT; ++stage) {
        fprintf(file, "%s ", stageNames[stage]);
        if (trace.worst[stage].id) writeRecord(file, &trace.worst[stage]);
        else fprintf(file, "sin_muestra\n");
    }
    fprintf(file, "[peor_gpu]\n");
    if (trace.worstGpu.id) writeRecord(file, &trace.worstGpu);
    else fprintf(file, "sin_muestra\n");
    const bool wrote = !ferror(file);
    const bool flushed = fflush(file) == 0;
    const bool closed = fclose(file) == 0;
    return wrote && flushed && closed;
}

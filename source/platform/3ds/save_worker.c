#include "save_worker.h"
#include "saves.h"
#include <stdio.h>
#include <string.h>

static void saveThread(void *argument)
{
    SaveWorker *worker = argument;
    for (;;) {
        LightEvent_Wait(&worker->wake);
        LightLock_Lock(&worker->lock);
        const bool requested = worker->state == SAVE_WORKER_BUSY;
        const bool stopping = worker->stopping;
        LightLock_Unlock(&worker->lock);
        if (!requested) {
            if (stopping) break;
            continue;
        }

        // Si aceptamos guardar, al cerrar esperamos hasta el final... nada de irnos a mitad de escritura.
        const bool saved = saveWrite(worker->slot, &worker->save);
        char error[SAVE_WORKER_ERROR_BYTES] = {0};
        if (!saved) snprintf(error, sizeof error, "%s", savesError());
        LightLock_Lock(&worker->lock);
        memcpy(worker->error, error, sizeof error);
        worker->state = saved ? SAVE_WORKER_SAVED : SAVE_WORKER_FAILED;
        const bool stop = worker->stopping;
        LightLock_Unlock(&worker->lock);
        if (stop) break;
    }
}

bool saveWorkerInit(SaveWorker *worker)
{
    if (!worker || worker->initialized) return false;
    memset(worker, 0, sizeof *worker);
    LightLock_Init(&worker->lock);
    LightEvent_Init(&worker->wake, RESET_ONESHOT);
    worker->initialized = true;
    s32 priority;
    if (R_FAILED(svcGetThreadPriority(&priority, CUR_THREAD_HANDLE)) || priority >= 0x3f) {
        snprintf(worker->error, sizeof worker->error, "No se pudo elegir la prioridad del guardado.");
        return false;
    }
    worker->thread = threadCreate(saveThread, worker, SAVE_WORKER_STACK, priority + 1, 0, false);
    if (!worker->thread) {
        snprintf(worker->error, sizeof worker->error, "No se pudo crear el hilo de guardado.");
        return false;
    }
    return true;
}

bool saveWorkerStart(SaveWorker *worker, unsigned slot, const GameSave *save)
{
    if (!worker || !worker->initialized || !worker->thread || !save || slot >= SAVE_SLOT_COUNT)
        return false;
    LightLock_Lock(&worker->lock);
    if (worker->state != SAVE_WORKER_IDLE || worker->stopping) {
        LightLock_Unlock(&worker->lock);
        return false;
    }
    worker->save = *save;
    worker->slot = slot;
    worker->error[0] = 0;
    worker->state = SAVE_WORKER_BUSY;
    LightLock_Unlock(&worker->lock);
    LightEvent_Signal(&worker->wake);
    return true;
}

SaveWorkerState saveWorkerPoll(SaveWorker *worker, SaveWorkerResult *result)
{
    if (!worker || !worker->initialized) return SAVE_WORKER_IDLE;
    LightLock_Lock(&worker->lock);
    const SaveWorkerState state = worker->state;
    if (result && (state == SAVE_WORKER_SAVED || state == SAVE_WORKER_FAILED)) {
        result->slot = worker->slot;
        result->success = state == SAVE_WORKER_SAVED;
        memcpy(result->error, worker->error, sizeof result->error);
        worker->state = SAVE_WORKER_IDLE;
    }
    LightLock_Unlock(&worker->lock);
    return state;
}

bool saveWorkerShutdown(SaveWorker *worker)
{
    if (!worker || !worker->initialized) return true;
    LightLock_Lock(&worker->lock);
    worker->stopping = true;
    LightLock_Unlock(&worker->lock);
    LightEvent_Signal(&worker->wake);
    if (worker->thread) {
        if (R_FAILED(threadJoin(worker->thread, UINT64_MAX))) return false;
        threadFree(worker->thread);
    }
    memset(worker, 0, sizeof *worker);
    return true;
}

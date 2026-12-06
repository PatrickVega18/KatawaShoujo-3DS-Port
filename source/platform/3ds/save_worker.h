#ifndef KS_SAVE_WORKER_H
#define KS_SAVE_WORKER_H

#include <3ds.h>
#include "core/partidas/save_format.h"

enum { SAVE_WORKER_STACK = 16 * 1024, SAVE_WORKER_ERROR_BYTES = 160 };

typedef enum {
    SAVE_WORKER_IDLE, SAVE_WORKER_BUSY, SAVE_WORKER_SAVED, SAVE_WORKER_FAILED
} SaveWorkerState;

typedef struct {
    unsigned slot;
    bool success;
    char error[SAVE_WORKER_ERROR_BYTES];
} SaveWorkerResult;

typedef struct {
    Thread thread;
    LightLock lock;
    LightEvent wake;
    GameSave save;
    unsigned slot;
    SaveWorkerState state;
    bool initialized, stopping;
    char error[SAVE_WORKER_ERROR_BYTES];
} SaveWorker;

/* Arranca con {0} y haz estas llamadas desde el mismo hilo... el trabajador se queda con su propia copia.
 * Hasta recoger el resultado final, nada de otras llamadas a partidas/ajustes, ni savesError().
 * La GPU, el menú y actualizar los slots van en el hilo que lo creó... cada uno a lo suyo. */
bool saveWorkerInit(SaveWorker *worker);
bool saveWorkerStart(SaveWorker *worker, unsigned slot, const GameSave *save);
/* Con NULL sólo echas un ojo... con result recoges SAVED/FAILED y vuelve a IDLE.
 * En los demás estados dejamos result quieto. Si init falló, el error está en worker->error. */
SaveWorkerState saveWorkerPoll(SaveWorker *worker, SaveWorkerResult *result);
/* Si aceptó guardar, al cerrar esperamos hasta que acabe... true sólo confirma que soltamos los recursos.
 * Ojo, el guardado pudo fallar. Si no pudimos esperar al hilo, no soltamos nada y puedes reintentar. */
bool saveWorkerShutdown(SaveWorker *worker);

#endif

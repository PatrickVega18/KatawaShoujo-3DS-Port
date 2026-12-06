#ifndef KS_ASSET_READER_H
#define KS_ASSET_READER_H

#include <3ds.h>
#include <stddef.h>

enum { ASSET_READER_CAPACITY = 1024 * 1024 + 64, ASSET_READER_FILES = 2,
       ASSET_READER_PATH = 256, ASSET_READER_STACK = 32 * 1024 };

typedef enum {
    ASSET_READ_IDLE, ASSET_READ_READING, ASSET_READ_READY, ASSET_READ_FAILED
} AssetReadState;

typedef struct {
    Thread thread;
    LightLock lock;
    LightEvent wake;
    unsigned char *buffer;
    char paths[ASSET_READER_FILES][ASSET_READER_PATH];
    size_t offsets[ASSET_READER_FILES], sizes[ASSET_READER_FILES];
    unsigned count;
    AssetReadState state;
    bool initialized, stopping;
    char error[128];
} AssetReader;

/* Arranca con {0} y haz estas llamadas desde el mismo hilo... el lector toca archivos, la GPU ni la mira.
 * El pedido se queda con el búfer hasta release. poll/get sólo miran cómo va, sin esperar al disco. */
bool assetReaderInit(AssetReader *reader);
bool assetReaderRequest(AssetReader *reader, const char *const *paths, unsigned count);
AssetReadState assetReaderPoll(AssetReader *reader);
bool assetReaderGet(AssetReader *reader, unsigned index, const void **data, size_t *size);
bool assetReaderRelease(AssetReader *reader);
/* Este error sólo se mira si falló init o quedó en FAILED... dura hasta release/shutdown.
 * Si lo quieres después, cópialo antes de cerrar. */
const char *assetReaderError(const AssetReader *reader);
/* Primero esperamos al lector y recién soltamos memoria... con false sigue siendo suya para reintentar. */
bool assetReaderShutdown(AssetReader *reader);

#endif

#ifndef KS_TEST_RENDERER_H
#define KS_TEST_RENDERER_H

#include <3ds.h>
#include <citro3d.h>
#include <tex3ds.h>
#include <stddef.h>

typedef struct {
    C3D_Tex tex;
    Tex3DS_SubTexture sub;
    bool loaded;
} RenderTexture;


bool rendererInit(void);
void rendererShutdown(void);

bool rendererLoadTexture(RenderTexture *texture, const char *path);
/* Aquí atendemos lo pendiente, pero nada de tocar la GPU ni empezar a dibujar otra vez. */
void rendererSetLoadService(void (*service)(void));
bool rendererLoadTextureMemory(RenderTexture *texture, const void *data, size_t bytes);
/* Miramos el tamaño que ya quedó preparado sin abrir archivos... si da 0, esa textura todavía no está verificada aquí. */
size_t rendererPreparedTextureBytes(const char *path);
bool rendererLoadThumbnail(RenderTexture *texture, const uint16_t *pixels);
void rendererFreeTexture(RenderTexture *texture);
Tex3DS_SubTexture rendererSubRect(const RenderTexture *texture,
                                 float x, float y, float width, float height);


void rendererFrameBegin(void);
void rendererBeginScreen(C3D_RenderTarget *target, float width, float height);
// Si la altura es negativa, damos vuelta a la imagen... el atlas de Tex3DS se queda como estaba.
bool rendererDraw(const RenderTexture *a, const Tex3DS_SubTexture *rectA,
                  const RenderTexture *b, const Tex3DS_SubTexture *rectB,
                  float x, float y, float width, float height,
                  float mix, float opacity, u32 rgba);

/* Giramos desde el centro y hacia la derecha... sin mover el recorte ni copiar otra textura. */
bool rendererDrawRotated(const RenderTexture *a, const Tex3DS_SubTexture *rectA,
                         const RenderTexture *b, const Tex3DS_SubTexture *rectB,
                         float x, float y, float width, float height, float degrees,
                         float mix, float opacity, u32 rgba);

/* Las dos imágenes ya vienen con su alfa aplicado... las multiplicamos y cada una se queda con su propio recorte. */
bool rendererDrawProduct(const RenderTexture *image, const Tex3DS_SubTexture *imageRect,
                         const RenderTexture *mask, const Tex3DS_SubTexture *maskRect,
                         float x, float y, float width, float height, float opacity);

/* El fundido va con el ImageDissolve lineal de Ren'Py... si image es NULL, ponemos blanco para poder teñir la cortina. */
bool rendererDrawDissolve(const RenderTexture *image, const Tex3DS_SubTexture *imageRect,
                          const RenderTexture *mask, const Tex3DS_SubTexture *maskRect,
                          float x, float y, float width, float height, float progress,
                          unsigned ramp, bool reverse, float opacity, u32 rgba);

bool rendererDrawMask(const RenderTexture *mask, float x, float y,
                      float width, float height, float progress);
bool rendererDrawMaskRamp(const RenderTexture *mask, float x, float y,
                          float width, float height, float progress,
                          unsigned ramp, bool reverse);

bool rendererDrawRadial(const RenderTexture *texture, float x, float y,
                        float width, float height, float progress);

void rendererFlush(void);

#endif

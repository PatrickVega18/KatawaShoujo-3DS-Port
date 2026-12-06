#ifndef KS_TOP_CAPTURE_H
#define KS_TOP_CAPTURE_H

#include "core/narrativa/prologue.h"
#include "core/narrativa/story.h"
#include "core/partidas/thumbnail.h"

bool topCaptureInit(void);
void topCaptureShutdown(void);
/* Entre frames y con el estado definitivo ya preparado... la foto usa esas mismas imágenes. */
bool topCapture(const PrologueSnapshot *snapshot, uint16_t pixels[THUMBNAIL_PIXELS]);
bool topCaptureStory(const StorySnapshot *snapshot, uint16_t pixels[THUMBNAIL_PIXELS]);

#endif

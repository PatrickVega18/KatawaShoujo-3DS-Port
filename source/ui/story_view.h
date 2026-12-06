#ifndef KS_STORY_VIEW_H
#define KS_STORY_VIEW_H

#include "core/narrativa/story.h"

bool storyViewInit(void);
void storyViewShutdown(void);
/* La GPU tiene que haber terminado... recién ahí preparamos esto, antes de dibujar cualquiera de las dos pantallas. */
bool storyViewPrepare(const StorySnapshot *state);
/* El negro ya tiene que estar presentado en la LCD y la GPU terminada.
   Ahí adelantamos como mucho dos recursos próximos, con tope de 1.5 MiB... no el banco entero de golpe XD. */
bool storyViewPrepareBlack(const StorySnapshot *state);
bool storyViewTop(const StorySnapshot *state, float eye);
#define STORY_SHOWN_RESOURCES_MAX (2u * (STORY_SPRITE_COUNT + 1u))
/* Juntamos los IDs de las capas dibujadas en este frame, incluidos ambos ojos... no sólo lo del izquierdo. */
unsigned storyViewShownResources(uint32_t *out, unsigned capacity);
bool storyViewBottom(const StorySnapshot *state, MenuLanguage language);

#endif

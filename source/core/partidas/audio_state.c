#include "audio_state.h"
#include <math.h>

static bool validTrack(const AudioTrackState *state)
{
    return isfinite(state->gain) && state->gain >= 0 && state->gain <= 1 &&
           isfinite(state->fadeStart) && state->fadeStart >= 0 && state->fadeStart <= 1 &&
           isfinite(state->fadeTarget) && state->fadeTarget >= 0 && state->fadeTarget <= 1 &&
           isfinite(state->fadeElapsed) && state->fadeElapsed >= 0 &&
           isfinite(state->fadeDuration) && state->fadeDuration >= 0 &&
           state->fadeDuration <= 86400 && state->fadeElapsed <= state->fadeDuration &&
           state->playing <= 1 && state->looping <= 1 && state->stopAtFadeEnd <= 1;
}

bool audioStateValid(const AudioSnapshot *state)
{
    return state && validTrack(&state->music) && validTrack(&state->sfx) && validTrack(&state->ambient);
}

/* El fundido llega a su destino y se queda... más allá no hay volumen secreto, wiiiii. */
void audioStateTick(AudioTrackState *state, float seconds)
{
    if (!state || !state->playing || !isfinite(seconds) || seconds <= 0 ||
        state->fadeElapsed >= state->fadeDuration) return;
    state->fadeElapsed += seconds;
    if (state->fadeElapsed >= state->fadeDuration) state->fadeElapsed = state->fadeDuration;
    const float progress = state->fadeElapsed / state->fadeDuration;
    state->gain = state->fadeStart + (state->fadeTarget - state->fadeStart) * progress;
    if (state->fadeElapsed == state->fadeDuration && state->stopAtFadeEnd) state->playing = 0;
}

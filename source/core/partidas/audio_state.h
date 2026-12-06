#ifndef KS_AUDIO_STATE_H
#define KS_AUDIO_STATE_H
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint64_t frame;
    float gain, fadeStart, fadeTarget, fadeElapsed, fadeDuration;
    uint32_t playing, looping, stopAtFadeEnd;
} AudioTrackState;

typedef struct {
    AudioTrackState music, sfx, ambient;
} AudioSnapshot;

bool audioStateValid(const AudioSnapshot *state);
void audioStateTick(AudioTrackState *state, float seconds);
#endif

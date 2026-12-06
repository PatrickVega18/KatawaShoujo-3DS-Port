#ifndef KS_SETTINGS_H
#define KS_SETTINGS_H

#include <stdbool.h>

#define SETTINGS_LEVEL_MAX 100u
#define SETTINGS_TEXT_NORMAL 50u

typedef struct {
    unsigned language, musicVolume, sfxVolume, textSpeed;
} GameSettings;

static inline GameSettings gameSettingsDefault(unsigned language)
{
    return (GameSettings){language == 1 ? 1u : 0u, 100u, 100u, SETTINGS_TEXT_NORMAL};
}

static inline bool gameSettingsValid(const GameSettings *settings)
{
    return settings && settings->language <= 1 && settings->musicVolume <= SETTINGS_LEVEL_MAX &&
        settings->sfxVolume <= SETTINGS_LEVEL_MAX && settings->textSpeed <= SETTINGS_LEVEL_MAX;
}

static inline float gameSettingsTextInterval(float authored, unsigned speed)
{
    if (speed > SETTINGS_LEVEL_MAX) speed = SETTINGS_TEXT_NORMAL;
    const float scale = (float)(SETTINGS_LEVEL_MAX - speed) / 50.0f;
    return authored * scale * scale;
}

#endif

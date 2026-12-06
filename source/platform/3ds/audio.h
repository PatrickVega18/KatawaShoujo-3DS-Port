#ifndef KS_AUDIO_H
#define KS_AUDIO_H
#include <stdbool.h>
#include <stdint.h>
#include "core/partidas/audio_state.h"
bool audioInit(const char *path);
void audioPlay(void);
void audioStop(void);
void audioUpdate(void);
void audioTick(float seconds);
/* Que el audio no se quede sin comer durante una carga larga... sin adelantar dos veces el fundido. */
void audioService(void);
void audioSetVolume(float volume);
/* El fundido de pantalla sigue aunque cerremos el audio... esto no se guarda en la partida. */
void audioSetTransitionGain(float gain);
void audioSetUserVolumes(float music, float sfx);
bool audioMusicPlay(const char *path, bool loop, float fadeInSeconds);
void audioMusicFade(float target, float seconds, bool stopAtEnd);
void audioSfxFade(float target, float seconds, bool stopAtEnd);
void audioFinishFades(void);
bool audioMusicSeek(uint64_t frame);
uint64_t audioMusicPosition(void);
bool audioSfxPlay(const char *path, bool loop, float volume, float fadeInSeconds);
void audioSfxSetVolume(float volume);
void audioSfxStop(void);
bool audioAmbientPlay(const char *path, bool loop, float volume, float fadeInSeconds);
void audioAmbientFade(float target, float seconds, bool stopAtEnd);
void audioAmbientSetVolume(float volume);
void audioAmbientStop(void);
void audioSetPaused(bool paused);
bool audioGetSnapshot(AudioSnapshot *state);
bool audioRestore(const char *musicPath, const char *sfxPath, const AudioSnapshot *state);
bool audioRestoreWithAmbient(const char *musicPath, const char *sfxPath,
                             const char *ambientPath, const AudioSnapshot *state);
void audioShutdown(void);
const char *audioStatus(void);
#endif

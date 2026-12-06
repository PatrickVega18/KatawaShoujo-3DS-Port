#include "audio.h"
#include <3ds.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MUSIC_CHANNEL, SFX_CHANNEL, AMBIENT_CHANNEL, CHANNEL_COUNT, SAMPLE_RATE = 22050,
       BYTES_PER_FRAME = 4, FRAMES_PER_BUFFER = 4096, BUFFER_COUNT = 3,
       BUFFER_BYTES = FRAMES_PER_BUFFER * BYTES_PER_FRAME };

typedef struct {
    FILE *file;
    unsigned char *samples;
    ndspWaveBuf buffers[BUFFER_COUNT];
    uint64_t starts[BUFFER_COUNT], totalFrames, readFrame;
    unsigned nextRefill;
    AudioTrackState state;
} Stream;

static Stream streams[CHANNEL_COUNT];
static unsigned char *sampleMemory;
static char statusText[96] = "Sin iniciar";
static bool dspReady, paused;
static uint64_t previousTick, serviceTick;
static float transitionGain = 1;
static float userMusicGain = 1, userSfxGain = 1;
static float appliedGain[CHANNEL_COUNT];
static bool mixValid[CHANNEL_COUNT];

#ifdef __3DS__
typedef struct { uint64_t start, read, flush, maximum; unsigned count; } RefillCost;
static RefillCost refillCosts[CHANNEL_COUNT];

static void recordRefill(unsigned channel, uint64_t read, uint64_t flush)
{
    RefillCost *cost = &refillCosts[channel];
    const uint64_t now = svcGetSystemTick();
    if (!cost->start) cost->start = now;
    cost->read += read; cost->flush += flush; ++cost->count;
    if (read + flush > cost->maximum) cost->maximum = read + flush;
    if (now - cost->start < (uint64_t)SYSCLOCK_ARM11 * 5) return;
    char message[224];
    const int length = snprintf(message, sizeof message,
        "[KS audio] ch=%u interval_ms=%llu refills=%u read_us=%llu flush_us=%llu max_refill_us=%llu frame_ticks=%u\n",
        channel, (unsigned long long)((now - cost->start) * 1000 / SYSCLOCK_ARM11), cost->count,
        (unsigned long long)(cost->read * 1000000 / SYSCLOCK_ARM11),
        (unsigned long long)(cost->flush * 1000000 / SYSCLOCK_ARM11),
        (unsigned long long)(cost->maximum * 1000000 / SYSCLOCK_ARM11), SYSCLOCK_ARM11 / 60u);
    if (length > 0) svcOutputDebugString(message, (s32)strlen(message));
    memset(cost, 0, sizeof *cost);
    cost->start = now;
}
#endif

static float clampGain(float value)
{
    if (!isfinite(value) || value < 0) return 0;
    return value > 1 ? 1 : value;
}

static bool fail(const char *message)
{
    snprintf(statusText, sizeof(statusText), "%s", message);
    return false;
}

static bool streamFail(unsigned channel, const Stream *stream, const char *message)
{
    fail(message);
#ifdef __3DS__
    char detail[224];
    const int length = snprintf(detail, sizeof detail, "[KS audio] %s ch=%u readFrame=%llu totalFrames=%llu\n",
        message, channel, (unsigned long long)stream->readFrame, (unsigned long long)stream->totalFrames);
    if (length > 0) svcOutputDebugString(detail, (s32)strlen(detail));
#else
    (void)channel; (void)stream;
#endif
    return false;
}

static void mixVolume(unsigned channel)
{
    const float userGain = channel == MUSIC_CHANNEL ? userMusicGain : userSfxGain;
    const float gain = streams[channel].state.gain * transitionGain * userGain;
    if (mixValid[channel] && appliedGain[channel] == gain) return;
    float mix[12] = {0};
    mix[0] = mix[1] = gain;
    ndspChnSetMix((int)channel, mix);
    appliedGain[channel] = gain;
    mixValid[channel] = true;
}

static void clearQueue(unsigned channel)
{
    Stream *stream = &streams[channel];
    if (dspReady) {
        ndspChnSetPaused((int)channel, true);
        ndspChnWaveBufClear((int)channel);
    }
    memset(stream->buffers, 0, sizeof(stream->buffers));
    for (unsigned i = 0; i < BUFFER_COUNT; ++i)
        stream->buffers[i].data_vaddr = stream->samples ? stream->samples + i * BUFFER_BYTES : NULL;
    stream->nextRefill = 0;
}

static void closeStream(unsigned channel)
{
    Stream *stream = &streams[channel];
    clearQueue(channel);
    if (stream->file) fclose(stream->file);
    stream->file = NULL;
    stream->totalFrames = stream->readFrame = 0;
    memset(&stream->state, 0, sizeof(stream->state));
}

static FILE *openPcm(const char *path, uint64_t *frames)
{
    FILE *file = path ? fopen(path, "rb") : NULL;
    if (!file) { fail("Falta un recurso de audio PCM"); return NULL; }
    /* El bloque ya tiene memoria... no hace falta que stdio le arme otra mochila. */
    if (setvbuf(file, NULL, _IONBF, 0) != 0) {
        fclose(file); fail("No se pudo preparar la lectura PCM"); return NULL;
    }
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file); fail("No se puede leer el recurso de audio"); return NULL;
    }
    const long bytes = ftell(file);
    if (bytes <= 0 || bytes % BYTES_PER_FRAME || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file); fail("El recurso PCM no es valido"); return NULL;
    }
    *frames = (uint64_t)bytes / BYTES_PER_FRAME;
    return file;
}

static bool initialize(void)
{
    if (dspReady) return true;
    const Result result = ndspInit();
    if (R_FAILED(result)) {
        snprintf(statusText, sizeof(statusText), "DSP 0x%08lX: revisar dspfirm.cdc", (unsigned long)result);
        return false;
    }
    dspReady = true;
    sampleMemory = linearAlloc(CHANNEL_COUNT * BUFFER_COUNT * BUFFER_BYTES);
    if (!sampleMemory) { audioShutdown(); return fail("Sin memoria para audio"); }
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    for (unsigned channel = 0; channel < CHANNEL_COUNT; ++channel) {
        streams[channel].samples = sampleMemory + channel * BUFFER_COUNT * BUFFER_BYTES;
        ndspChnReset((int)channel);
        mixValid[channel] = false;
        ndspChnSetFormat((int)channel, NDSP_FORMAT_STEREO_PCM16);
        ndspChnSetRate((int)channel, SAMPLE_RATE);
        ndspChnSetInterp((int)channel, NDSP_INTERP_LINEAR);
        clearQueue(channel);
        mixVolume(channel);
    }
    paused = false;
    previousTick = osGetTime();
    serviceTick = previousTick;
    return true;
}

static bool fillBuffer(Stream *stream, unsigned index, unsigned channel)
{
    stream->buffers[index].nsamples = 0;
    if (!stream->state.looping && stream->readFrame == stream->totalFrames) return true;
    unsigned char *destination = stream->samples + index * BUFFER_BYTES;
    stream->starts[index] = stream->readFrame;
    size_t filled = 0;
    while (filled < FRAMES_PER_BUFFER) {
        if (stream->readFrame == stream->totalFrames) {
            if (!stream->state.looping) break;
            if (fseek(stream->file, 0, SEEK_SET) != 0) return streamFail(channel, stream, "Error reiniciando el audio");
            stream->readFrame = 0;
        }
        const uint64_t available = stream->totalFrames - stream->readFrame;
        size_t wanted = FRAMES_PER_BUFFER - filled;
        if (available < wanted) wanted = (size_t)available;
        const size_t count = fread(destination + filled * BYTES_PER_FRAME, BYTES_PER_FRAME, wanted, stream->file);
        if (count != wanted || ferror(stream->file)) return streamFail(channel, stream, "Error leyendo el audio");
        filled += count;
        stream->readFrame += count;
    }
    if (!filled) return true;
    stream->buffers[index].nsamples = (u32)filled;
    return true;
}

static void submitBuffer(unsigned channel, unsigned index)
{
    Stream *stream = &streams[channel];
    if (!stream->buffers[index].nsamples) return;
    DSP_FlushDataCache(stream->samples + index * BUFFER_BYTES,
                       stream->buffers[index].nsamples * BYTES_PER_FRAME);
    ndspChnWaveBufAdd((int)channel, &stream->buffers[index]);
}

static bool queueBuffer(unsigned channel, unsigned index)
{
#ifdef __3DS__
    const uint64_t start = svcGetSystemTick();
#endif
    if (!fillBuffer(&streams[channel], index, channel)) return false;
#ifdef __3DS__
    const uint64_t readEnd = svcGetSystemTick();
#endif
    submitBuffer(channel, index);
#ifdef __3DS__
    recordRefill(channel, readEnd - start, svcGetSystemTick() - readEnd);
#endif
    return true;
}

static uint64_t position(unsigned channel)
{
    Stream *stream = &streams[channel];
    if (!dspReady || !stream->file) return 0;
    /* Leemos por delante, pero el cursor bueno es el del bloque que está haciendo sonar el DSP. */
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        const u16 sequence = ndspChnGetWaveBufSeq((int)channel);
        const u32 offset = ndspChnGetSamplePos((int)channel);
        if (sequence != ndspChnGetWaveBufSeq((int)channel)) continue;
        for (unsigned i = 0; i < BUFFER_COUNT; ++i) {
            const ndspWaveBuf *buffer = &stream->buffers[i];
            if (!sequence || buffer->sequence_id != sequence || offset > buffer->nsamples) continue;
            uint64_t frame = stream->starts[i] + offset;
            if (stream->state.looping) frame %= stream->totalFrames;
            stream->state.frame = frame;
            return frame;
        }
    }
    return stream->state.frame;
}

static bool startQueue(unsigned channel)
{
    Stream *stream = &streams[channel];
    clearQueue(channel);
    if (!stream->file || !stream->state.playing) return true;
    for (unsigned i = 0; i < BUFFER_COUNT; ++i) {
        if (!queueBuffer(channel, i)) {
            clearQueue(channel); stream->state.playing = 0; return false;
        }
    }
    ndspChnSetPaused((int)channel, paused);
    return true;
}

static bool install(unsigned channel, FILE *file, uint64_t frames, const AudioTrackState *state)
{
    Stream *stream = &streams[channel];
    closeStream(channel);
    stream->file = file;
    stream->totalFrames = frames;
    stream->state = *state;
    stream->readFrame = state->frame;
    if (file && stream->readFrame == frames && state->looping) stream->readFrame = 0;
    if (file && fseek(file, (long)(stream->readFrame * BYTES_PER_FRAME), SEEK_SET) != 0) {
        stream->state.playing = 0;
        return fail("No se pudo restaurar la posicion de audio");
    }
    mixVolume(channel);
    return startQueue(channel);
}

bool audioInit(const char *path)
{
    audioShutdown();
    if (!initialize()) return false;
    if (path) {
        uint64_t frames;
        FILE *file = openPcm(path, &frames);
        if (!file) { audioShutdown(); return fail("Falta la musica PCM"); }
        AudioTrackState state = {0};
        state.looping = 1; state.gain = 1;
        if (!install(MUSIC_CHANNEL, file, frames, &state)) return false;
    }
    snprintf(statusText, sizeof(statusText), "Audio listo");
    return true;
}

void audioPlay(void)
{
    Stream *music = &streams[MUSIC_CHANNEL];
    if (!dspReady || !music->file || music->state.playing) return;
    music->state.playing = 1;
    (void)startQueue(MUSIC_CHANNEL);
}

void audioStop(void)
{
    Stream *music = &streams[MUSIC_CHANNEL];
    if (!dspReady) return;
    clearQueue(MUSIC_CHANNEL);
    music->state.playing = 0;
    music->state.frame = music->readFrame = 0;
    music->state.fadeElapsed = music->state.fadeDuration = 0;
    if (music->file && fseek(music->file, 0, SEEK_SET) != 0) fail("Error rebobinando la musica");
}

bool audioMusicPlay(const char *path, bool loop, float fadeInSeconds)
{
    if (!isfinite(fadeInSeconds) || fadeInSeconds < 0 || fadeInSeconds > 86400)
        return fail("Tiempo de fundido de musica invalido");
    uint64_t frames;
    FILE *file = openPcm(path, &frames);
    if (!file) return false;
    if (!initialize()) { fclose(file); return false; }
    AudioTrackState state = {0};
    state.playing = 1; state.looping = loop;
    state.gain = fadeInSeconds > 0 ? 0.0f : 1.0f;
    state.fadeTarget = 1;
    state.fadeDuration = fadeInSeconds;
    return install(MUSIC_CHANNEL, file, frames, &state);
}

static void fade(unsigned channel, float target, float seconds, bool stopAtEnd)
{
    Stream *music = &streams[channel];
    if (!dspReady || !music->file || !isfinite(seconds) || seconds < 0 || seconds > 86400) return;
    music->state.fadeStart = music->state.gain;
    music->state.fadeTarget = clampGain(target);
    music->state.fadeElapsed = 0;
    music->state.fadeDuration = seconds;
    music->state.stopAtFadeEnd = stopAtEnd;
    if (seconds == 0) {
        music->state.gain = music->state.fadeTarget;
        mixVolume(channel);
        if (stopAtEnd) { clearQueue(channel); music->state.playing = 0; }
    }
}

void audioMusicFade(float target, float seconds, bool stopAtEnd) { fade(MUSIC_CHANNEL, target, seconds, stopAtEnd); }
void audioSfxFade(float target, float seconds, bool stopAtEnd) { fade(SFX_CHANNEL, target, seconds, stopAtEnd); }
void audioAmbientFade(float target, float seconds, bool stopAtEnd) { fade(AMBIENT_CHANNEL, target, seconds, stopAtEnd); }

bool audioMusicSeek(uint64_t frame)
{
    Stream *music = &streams[MUSIC_CHANNEL];
    if (!dspReady || !music->file || frame >= music->totalFrames) return false;
    if (fseek(music->file, (long)(frame * BYTES_PER_FRAME), SEEK_SET) != 0)
        return fail("No se pudo buscar la posicion musical");
    music->state.frame = music->readFrame = frame;
    return startQueue(MUSIC_CHANNEL);
}

void audioFinishFades(void)
{
    if (!dspReady) return;
    for (unsigned channel = 0; channel < CHANNEL_COUNT; ++channel) {
        AudioTrackState *state = &streams[channel].state;
        if (state->fadeDuration <= 0 || state->fadeElapsed >= state->fadeDuration) continue;
        // Se acabó el fundido... el cursor queda donde sonaba, no donde íbamos leyendo.
        (void)position(channel);
        state->fadeElapsed = state->fadeDuration;
        state->gain = state->fadeTarget;
        mixVolume(channel);
        if (state->stopAtFadeEnd) {
            clearQueue(channel);
            state->playing = 0;
        }
    }
}

uint64_t audioMusicPosition(void) { return position(MUSIC_CHANNEL); }

static bool effectPlay(unsigned channel, const char *path, bool loop, float volume, float fadeInSeconds)
{
    if (!isfinite(fadeInSeconds) || fadeInSeconds < 0 || fadeInSeconds > 86400)
        return fail("Tiempo de fundido de sonido invalido");
    uint64_t frames;
    FILE *file = openPcm(path, &frames);
    if (!file) return false;
    if (!initialize()) { fclose(file); return false; }
    AudioTrackState state = {0};
    state.playing = 1; state.looping = loop;
    // Primero mandamos el volumen inicial al DSP y después soltamos la cola... en ese orden.
    state.gain = state.fadeStart = fadeInSeconds > 0 ? 0 : clampGain(volume);
    state.fadeTarget = clampGain(volume); state.fadeDuration = fadeInSeconds;
    return install(channel, file, frames, &state);
}

bool audioSfxPlay(const char *path, bool loop, float volume, float fadeInSeconds)
{
    return effectPlay(SFX_CHANNEL, path, loop, volume, fadeInSeconds);
}

bool audioAmbientPlay(const char *path, bool loop, float volume, float fadeInSeconds)
{
    return effectPlay(AMBIENT_CHANNEL, path, loop, volume, fadeInSeconds);
}

void audioSfxStop(void) { if (dspReady) closeStream(SFX_CHANNEL); }
void audioAmbientStop(void) { if (dspReady) closeStream(AMBIENT_CHANNEL); }

static void effectSetVolume(unsigned channel, float volume)
{
    if (!dspReady) return;
    AudioTrackState *state = &streams[channel].state;
    state->gain = state->fadeStart = state->fadeTarget = clampGain(volume);
    state->fadeElapsed = state->fadeDuration = 0;
    state->stopAtFadeEnd = 0;
    mixVolume(channel);
}

void audioSfxSetVolume(float volume) { effectSetVolume(SFX_CHANNEL, volume); }
void audioAmbientSetVolume(float volume) { effectSetVolume(AMBIENT_CHANNEL, volume); }

void audioSetPaused(bool value)
{
    paused = value;
    if (!dspReady) return;
    for (unsigned i = 0; i < CHANNEL_COUNT; ++i)
        ndspChnSetPaused((int)i, value || !streams[i].state.playing);
    previousTick = osGetTime();
}

void audioTick(float seconds)
{
    if (!dspReady || paused) return;
    for (unsigned channel = 0; channel < CHANNEL_COUNT; ++channel) {
        Stream *stream = &streams[channel];
        if (!stream->file || !stream->state.playing) continue;
        (void)position(channel);
        audioStateTick(&stream->state, seconds);
        mixVolume(channel);
        if (!stream->state.playing) { clearQueue(channel); continue; }
        /* La cola va en orden, aunque un frame tarde más de un bloque... sin colarse XD. */
        for (unsigned i = 0; i < BUFFER_COUNT; ++i) {
            const unsigned index = stream->nextRefill;
            if (stream->buffers[index].status != NDSP_WBUF_DONE) break;
            if (!queueBuffer(channel, index)) {
                clearQueue(channel); stream->state.playing = 0; break;
            }
            stream->nextRefill = (index + 1) % BUFFER_COUNT;
        }
        bool queued = false;
        for (unsigned i = 0; i < BUFFER_COUNT; ++i)
            queued |= stream->buffers[i].status == NDSP_WBUF_QUEUED ||
                      stream->buffers[i].status == NDSP_WBUF_PLAYING;
        if (!queued && !stream->state.looping && stream->readFrame == stream->totalFrames) {
            stream->state.playing = 0;
            stream->state.frame = stream->totalFrames;
        }
    }
}

void audioUpdate(void)
{
    const uint64_t now = osGetTime();
    const float seconds = previousTick ? (float)(now - previousTick) / 1000.0f : 0;
    previousTick = now;
    audioTick(seconds);
}

void audioService(void)
{
    if (!dspReady || paused) return;
    const uint64_t now = osGetTime();
    if (now >= serviceTick && now-serviceTick < 20) return;
    serviceTick = now;
    audioTick(0);
}

void audioSetVolume(float volume)
{
    if (!dspReady) return;
    AudioTrackState *state = &streams[MUSIC_CHANNEL].state;
    state->gain = clampGain(volume);
    state->fadeElapsed = state->fadeDuration = 0;
    state->stopAtFadeEnd = 0;
    mixVolume(MUSIC_CHANNEL);
}

void audioSetTransitionGain(float gain)
{
    transitionGain = clampGain(gain);
    if (!dspReady) return;
    for (unsigned channel = 0; channel < CHANNEL_COUNT; ++channel) mixVolume(channel);
}

void audioSetUserVolumes(float music, float sfx)
{
    userMusicGain = clampGain(music);
    userSfxGain = clampGain(sfx);
    if (!dspReady) return;
    for (unsigned channel = 0; channel < CHANNEL_COUNT; ++channel) mixVolume(channel);
}

bool audioGetSnapshot(AudioSnapshot *state)
{
    if (!state) return false;
    (void)position(MUSIC_CHANNEL); (void)position(SFX_CHANNEL); (void)position(AMBIENT_CHANNEL);
    state->music = streams[MUSIC_CHANNEL].state;
    state->sfx = streams[SFX_CHANNEL].state;
    state->ambient = streams[AMBIENT_CHANNEL].state;
    return audioStateValid(state);
}

bool audioRestore(const char *musicPath, const char *sfxPath, const AudioSnapshot *state)
{
    return audioRestoreWithAmbient(musicPath, sfxPath, NULL, state);
}

bool audioRestoreWithAmbient(const char *musicPath, const char *sfxPath,
                             const char *ambientPath, const AudioSnapshot *state)
{
    if (!audioStateValid(state)) return fail("Estado de audio incompatible");
    Stream prepared[CHANNEL_COUNT] = {0};
    unsigned char *staging = malloc(CHANNEL_COUNT * BUFFER_COUNT * BUFFER_BYTES);
    if (!staging) return fail("Sin memoria para preparar el audio de la partida");
    const char *paths[CHANNEL_COUNT] = {musicPath, sfxPath, ambientPath};
    const AudioTrackState *states[CHANNEL_COUNT] = {&state->music, &state->sfx, &state->ambient};
    for (unsigned i = 0; i < CHANNEL_COUNT; ++i) {
        Stream *stream = &prepared[i];
        stream->samples = staging + i * BUFFER_COUNT * BUFFER_BYTES;
        stream->state = *states[i];
        stream->readFrame = stream->state.frame;
        if (!paths[i]) {
            if (states[i]->playing || states[i]->frame) goto failRestore;
            continue;
        }
        stream->file = openPcm(paths[i], &stream->totalFrames);
        if (!stream->file || states[i]->frame > stream->totalFrames ||
            (states[i]->playing && states[i]->frame == stream->totalFrames)) goto failRestore;
        if (fseek(stream->file, (long)(states[i]->frame * BYTES_PER_FRAME), SEEK_SET) != 0) goto failRestore;
        if (stream->state.playing)
            for (unsigned j = 0; j < BUFFER_COUNT; ++j)
                if (!fillBuffer(stream, j, i)) goto failRestore;
    }
    if (!initialize()) goto failRestore;
    /* Todos los canales están listos... recién ahora cambiamos lo que sonaba... nada de cargar a medias. */
    for (unsigned i = 0; i < CHANNEL_COUNT; ++i) closeStream(i);
    for (unsigned i = 0; i < CHANNEL_COUNT; ++i) {
        unsigned char *destination = streams[i].samples;
        streams[i] = prepared[i];
        streams[i].samples = destination;
        for (unsigned j = 0; j < BUFFER_COUNT; ++j) {
            streams[i].buffers[j].data_vaddr = destination + j * BUFFER_BYTES;
            const size_t size = (size_t)streams[i].buffers[j].nsamples * BYTES_PER_FRAME;
            if (size) memcpy(destination + j * BUFFER_BYTES, prepared[i].samples + j * BUFFER_BYTES, size);
            submitBuffer(i, j);
        }
        mixValid[i] = false;
        mixVolume(i);
        ndspChnSetPaused((int)i, paused || !streams[i].state.playing);
    }
    free(staging);
    return true;
failRestore:
    for (unsigned i = 0; i < CHANNEL_COUNT; ++i) if (prepared[i].file) fclose(prepared[i].file);
    free(staging);
    return fail("No se pudo validar el audio de la partida");
}

void audioShutdown(void)
{
    if (dspReady) {
        for (unsigned i = 0; i < CHANNEL_COUNT; ++i) ndspChnWaveBufClear((int)i);
        ndspExit();
    }
    dspReady = false;
    if (sampleMemory) linearFree(sampleMemory);
    sampleMemory = NULL;
    for (unsigned i = 0; i < CHANNEL_COUNT; ++i) if (streams[i].file) fclose(streams[i].file);
    memset(streams, 0, sizeof(streams));
    memset(mixValid, 0, sizeof(mixValid));
#ifdef __3DS__
    memset(refillCosts, 0, sizeof refillCosts);
#endif
    paused = false;
    previousTick = 0;
    snprintf(statusText, sizeof(statusText), "Detenida");
}

const char *audioStatus(void) { return statusText; }

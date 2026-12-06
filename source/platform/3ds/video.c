#include "video.h"
#include "video_black.h"
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include "moflex_demux.h"
#include "fast_decoder.h"
#include "adpcm_moflex.h"
#include "core/animacion/frame_schedule.h"

enum { WIDTH = 400, HEIGHT = 240, AUDIO_BUFFERS = 3, AUDIO_FRAMES = 4096,
       CHANNEL = 0, AUDIO_BYTES = AUDIO_FRAMES * 2 * sizeof(int16_t) };

typedef struct {
    FILE *videoFile, *audioFile;
    MfxDemux videoDemux, audioDemux;
    bool videoOpened, audioOpened, dspReady, y2rReady, audioEof;
    int videoStream, audioStream;
    FastDecoder codec;
    FastVideoFrame frame;
    unsigned char *rgb;
    int16_t *pcm;
    ndspWaveBuf waves[AUDIO_BUFFERS];
    Handle conversionDone;
} Intro;

static char introError[112];
static VideoStats stats;
static u64 reportStart;
static unsigned reportFrames;

static void recordTiming(unsigned phase, u64 begin)
{
    const u64 ticks = svcGetSystemTick() - begin;
    VideoTiming *timing = &stats.phases[phase];
    timing->total += ticks;
    if (ticks > timing->maximum) timing->maximum = ticks;
    ++timing->count;
}

static void sampleHeap(void)
{
    const struct mallinfo heap = mallinfo();
    stats.heapBytes = (unsigned)heap.uordblks + envGetLinearHeapSize() - linearSpaceFree();
    stats.heapCapacity = envGetHeapSize() + envGetLinearHeapSize();
    if (stats.heapBytes > stats.heapPeakBytes) stats.heapPeakBytes = stats.heapBytes;
}


static void updateReport(u64 start)
{
    const u64 now = svcGetSystemTick();
    stats.durationTicks = now - start;
    if (now - reportStart >= SYSCLOCK_ARM11 / 2) {
        stats.fpsTenths = (unsigned)((u64)(stats.presented - reportFrames) * SYSCLOCK_ARM11 * 10 /
                                    (now - reportStart));
        sampleHeap();
        reportFrames = stats.presented;
        reportStart = now;
    }
}

static bool failure(const char *text)
{
    snprintf(introError, sizeof(introError), "%s", text);
    return false;
}

static bool serviceFailure(const char *text, Result result)
{
    snprintf(introError, sizeof(introError), "%s (0x%08lX)", text, (unsigned long)result);
    return false;
}

static int findStream(const MfxDemux *demux, int type)
{
    for (int i = 0; i < demux->nb_streams; ++i)
        if (demux->streams[i].media_type == type)
            return i;
    return -1;
}

static bool initialize(Intro *intro, const char *path)
{
    intro->videoFile = fopen(path, "rb");
    if (!intro->videoFile)
        return failure("No se pudo abrir el video Moflex.");
    if (fseek(intro->videoFile, 0, SEEK_END) != 0)
        return failure("No se pudo medir el video Moflex.");
    const long fileSize = ftell(intro->videoFile);
    if (fileSize <= 0 || fileSize > 16 * 1024 * 1024 || fseek(intro->videoFile, 0, SEEK_SET) != 0)
        return failure("Intro Moflex vacia, demasiado grande o ilegible.");
    intro->videoOpened = true;
    if (mfx_open(&intro->videoDemux, intro->videoFile) != 0)
        return failure("Cabecera Moflex invalida.");
    intro->videoStream = findStream(&intro->videoDemux, MFX_TYPE_VIDEO);
    intro->audioStream = findStream(&intro->videoDemux, MFX_TYPE_AUDIO);
    if (intro->videoStream < 0 || intro->audioStream < 0)
        return failure("La intro requiere video y audio Moflex.");
    const MfxStream *video = &intro->videoDemux.streams[intro->videoStream];
    const MfxStream *audio = &intro->videoDemux.streams[intro->audioStream];
    
    if (video->width != WIDTH || video->height != HEIGHT || video->codec_id != MFX_VCODEC_MOBICLIP ||
        video->tb_num <= 0 || video->tb_den <= 0 || video->tb_den > 60 * video->tb_num ||
        audio->codec_id != MFX_ACODEC_ADPCM_IMA || audio->channels != 2 || audio->sample_rate != 48000)
        return failure("Formato Moflex no soportado: requiere 400x240/48k stereo.");

    if (!fastDecoderOpen(&intro->codec, WIDTH, HEIGHT)) return failure(fastDecoderError());

    Result result = y2rInit();
    if (R_FAILED(result)) return serviceFailure("No se pudo iniciar Y2R", result);
    intro->y2rReady = true;
    Y2RU_StopConversion();
    intro->rgb = linearAlloc(WIDTH * HEIGHT * 3);
    if (!intro->rgb)
        return failure("Sin memoria para el convertidor Y2R.");
    GSPGPU_FlushDataCache(intro->rgb, WIDTH * HEIGHT * 3);
    Y2RU_ConversionParams conversion = {0};
    conversion.input_format = INPUT_YUV420_INDIV_8;
    conversion.output_format = OUTPUT_RGB_24;
    conversion.rotation = ROTATION_NONE;
    conversion.block_alignment = BLOCK_LINE;
    conversion.input_line_width = WIDTH;
    conversion.input_lines = HEIGHT;
    
    conversion.standard_coefficient = COEFFICIENT_ITU_R_BT_601_SCALING;
    conversion.alpha = 255;
    result = Y2RU_SetConversionParams(&conversion);
    if (R_FAILED(result)) return serviceFailure("Parametros Y2R invalidos", result);
    result = Y2RU_SetTransferEndInterrupt(true);
    if (R_FAILED(result)) return serviceFailure("Interrupcion Y2R no disponible", result);
    result = Y2RU_GetTransferEndEvent(&intro->conversionDone);
    if (R_FAILED(result)) return serviceFailure("Evento Y2R no disponible", result);

    intro->audioFile = fopen(path, "rb");
    if (!intro->audioFile)
        return failure("No se pudo abrir el stream de audio Moflex.");
    intro->audioOpened = true;
    if (mfx_open(&intro->audioDemux, intro->audioFile) != 0)
        return failure("No se pudo abrir el stream de audio Moflex.");
    intro->audioDemux.audio_only = 1;
    result = ndspInit();
    if (R_FAILED(result)) return serviceFailure("DSP de intro: revisar dspfirm.cdc", result);
    intro->dspReady = true;
    intro->pcm = linearAlloc(AUDIO_BUFFERS * AUDIO_BYTES);
    if (!intro->pcm)
        return failure("Sin memoria para los buffers de audio Moflex.");
    for (unsigned i = 0; i < AUDIO_BUFFERS; ++i)
        intro->waves[i].data_vaddr = (unsigned char *)intro->pcm + i * AUDIO_BYTES;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnReset(CHANNEL);
    ndspChnSetFormat(CHANNEL, NDSP_FORMAT_STEREO_PCM16);
    ndspChnSetRate(CHANNEL, 48000);
    ndspChnSetInterp(CHANNEL, NDSP_INTERP_LINEAR);
    float mix[12] = {0};
    mix[0] = mix[1] = 1.0f;
    ndspChnSetMix(CHANNEL, mix);
    ndspChnSetPaused(CHANNEL, true);
    return true;
}

static bool pumpAudio(Intro *intro)
{
    for (unsigned i = 0; i < AUDIO_BUFFERS && !intro->audioEof; ++i) {
        ndspWaveBuf *wave = &intro->waves[i];
        if (wave->status != NDSP_WBUF_DONE && wave->status != NDSP_WBUF_FREE)
            continue;
        MfxPacket packet;
        int result;
        const u64 readStart = svcGetSystemTick();
        do {
            result = mfx_next_packet(&intro->audioDemux, &packet);
        } while (result == 1 && packet.stream_index != intro->audioStream);
        recordTiming(VIDEO_IO, readStart);
        if (result == 0) {
            if (ferror(intro->audioFile)) return failure("Error leyendo el audio Moflex.");
            intro->audioEof = true;
            break;
        }
        if (result < 0 || packet.size < 8 || packet.size > AUDIO_FRAMES + 8)
            return failure("Paquete de audio Moflex invalido o demasiado grande.");
        int frames = adpcm_moflex_decode(packet.data, packet.size, 2, wave->data_pcm16);
        if (frames <= 0 || frames > AUDIO_FRAMES)
            return failure("No se pudo decodificar el audio Moflex.");
        wave->nsamples = (u32)frames;
        DSP_FlushDataCache(wave->data_vaddr, (u32)frames * 4);
        ndspChnWaveBufAdd(CHANNEL, wave);
    }
    return true;
}

static bool audioDrained(const Intro *intro)
{
    if (!intro->audioEof)
        return false;
    for (unsigned i = 0; i < AUDIO_BUFFERS; ++i)
        if (intro->waves[i].status == NDSP_WBUF_QUEUED || intro->waves[i].status == NDSP_WBUF_PLAYING)
            return false;
    return true;
}

static int decodeNextVideo(Intro *intro)
{
    MfxPacket packet;
    int result;
    u64 readStart = svcGetSystemTick();
    while ((result = mfx_next_packet(&intro->videoDemux, &packet)) == 1) {
        if (packet.stream_index != intro->videoStream)
            continue;
        recordTiming(VIDEO_IO, readStart);
        if (packet.size < 4 || packet.size > 64 * 1024) {
            failure("Paquete de video Moflex invalido.");
            return -1;
        }
        const u64 decodeStart = svcGetSystemTick();
        const bool decoded = fastDecoderDecode(&intro->codec, packet.data, (size_t)packet.size, &intro->frame);
        recordTiming(VIDEO_DECODE, decodeStart);
        if (!decoded) {
            failure(fastDecoderError());
            return -1;
        }
        ++stats.decoded;
        return 1;
    }
    if (result == 0 && ferror(intro->videoFile)) {
        failure("Error leyendo el video Moflex.");
        return -1;
    }
    if (result < 0) failure("Stream de video Moflex incompleto.");
    return result;
}

static bool displayFrame(Intro *intro)
{
    const FastVideoFrame *frame = &intro->frame;
    const u64 conversionStart = svcGetSystemTick();
    for (unsigned plane = 0; plane < 3; ++plane) {
        const unsigned width = plane ? WIDTH / 2 : WIDTH;
        const unsigned height = plane ? HEIGHT / 2 : HEIGHT;
        if (!frame->planes[plane] || frame->strides[plane] < width || frame->strides[plane] > 1024)
            return failure("Distribucion YUV de Moflex invalida.");
        GSPGPU_FlushDataCache(frame->planes[plane], (height - 1) * frame->strides[plane] + width);
    }
    Result result = Y2RU_SetSendingY(frame->planes[0], WIDTH * HEIGHT, WIDTH, frame->strides[0] - WIDTH);
    if (R_FAILED(result)) return serviceFailure("Y2R plano Y", result);
    result = Y2RU_SetSendingU(frame->planes[1], WIDTH * HEIGHT / 4, WIDTH / 2, frame->strides[1] - WIDTH / 2);
    if (R_FAILED(result)) return serviceFailure("Y2R plano U", result);
    result = Y2RU_SetSendingV(frame->planes[2], WIDTH * HEIGHT / 4, WIDTH / 2, frame->strides[2] - WIDTH / 2);
    if (R_FAILED(result)) return serviceFailure("Y2R plano V", result);
    result = Y2RU_SetReceiving(intro->rgb, WIDTH * HEIGHT * 3, WIDTH * 3 * 8, 0);
    if (R_FAILED(result)) return serviceFailure("Y2R destino", result);
    svcClearEvent(intro->conversionDone);
    result = Y2RU_StartConversion();
    if (R_FAILED(result)) return serviceFailure("Y2R conversion", result);
    result = svcWaitSynchronization(intro->conversionDone, 300000000LL);
    if (R_FAILED(result)) {
        Y2RU_StopConversion();
        return serviceFailure("Y2R espera", result);
    }
    GSPGPU_InvalidateDataCache(intro->rgb, WIDTH * HEIGHT * 3);
    recordTiming(VIDEO_Y2R, conversionStart);
    
    while (gspIsPresentPending(GSP_SCREEN_TOP))
        gspWaitForVBlank();
    const u64 copyStart = svcGetSystemTick();
    u8 *framebuffer = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
    
    for (unsigned xo = 0; xo < WIDTH; xo += 16)
        for (unsigned yo = 0; yo < HEIGHT; yo += 16)
            for (unsigned x = xo; x < xo + 16; ++x)
                for (unsigned y = yo; y < yo + 16; ++y) {
                    const u8 *source = intro->rgb + (y * WIDTH + x) * 3;
                    u8 *destination = framebuffer + (x * HEIGHT + HEIGHT - 1 - y) * 3;
                    destination[0] = source[0]; destination[1] = source[1]; destination[2] = source[2];
                }
    GSPGPU_FlushDataCache(framebuffer, WIDTH * HEIGHT * 3);
    recordTiming(VIDEO_COPY, copyStart);
    return fastDecoderPop(&intro->codec) || failure(fastDecoderError());
}

static VideoResult checkInput(void)
{
    if (!aptMainLoop())
        return VIDEO_EXIT;
    hidScanInput();
    const u32 down = hidKeysDown();
    if (down & KEY_START) return VIDEO_SKIPPED;
    return down & (KEY_A | KEY_TOUCH) ? VIDEO_SKIPPED : VIDEO_FINISHED;
}

static void closeIntro(Intro *intro)
{
    if (intro->dspReady) {
        ndspChnWaveBufClear(CHANNEL);
        ndspExit();
    }
    if (intro->y2rReady) {
        Y2RU_StopConversion();
        if (intro->conversionDone) svcCloseHandle(intro->conversionDone);
        y2rExit();
    }
    if (intro->pcm) linearFree(intro->pcm);
    if (intro->rgb) linearFree(intro->rgb);
    fastDecoderClose(&intro->codec);
    if (intro->videoOpened) mfx_close(&intro->videoDemux);
    if (intro->audioOpened) mfx_close(&intro->audioDemux);
    if (intro->videoFile) fclose(intro->videoFile);
    if (intro->audioFile) fclose(intro->audioFile);
}

static VideoResult playVideo(const char *path, bool whiteBackdrop)
{
    Intro intro = {0};
    introError[0] = 0;
    memset(&stats, 0, sizeof(stats));
    reportStart = 0;
    reportFrames = 0;
    sampleHeap();
    VideoResult status = VIDEO_ERROR;
    u64 start = 0;
    if (whiteBackdrop) {
        if (!videoWhiteScreens()) { status = VIDEO_EXIT; goto done; }
    }
    if (!path) {
        failure("Ruta de intro no valida.");
        goto done;
    }
    if (!initialize(&intro, path) || !pumpAudio(&intro))
        goto done;
    int decoded = decodeNextVideo(&intro);
    if (decoded != 1) {
        if (!introError[0]) failure("La intro no contiene frames de video.");
        goto done;
    }
    if (!displayFrame(&intro)) goto done;
    gfxScreenSwapBuffers(GFX_TOP, false);
    gspWaitForVBlank();
    stats.presented = 1;
    ndspChnSetPaused(CHANNEL, false);
    start = reportStart = svcGetSystemTick();
    reportFrames = stats.presented;
    const MfxStream *stream = &intro.videoDemux.streams[intro.videoStream];
    const u64 frameTicks = (u64)SYSCLOCK_ARM11 * (unsigned)stream->tb_num / (unsigned)stream->tb_den;
    unsigned frameNumber = 1;
    FrameSchedule schedule = {0};

    while ((decoded = decodeNextVideo(&intro)) == 1) {
        status = checkInput();
        if (status != VIDEO_FINISHED) goto done;
        const u64 deadline = frameScheduleDeadline(start, frameNumber, frameTicks);
        
        if (frameScheduleShouldPresent(&schedule, svcGetSystemTick(), deadline, frameTicks)) {
            if (!displayFrame(&intro)) { status = VIDEO_ERROR; goto done; }
        } else {
            if (!fastDecoderPop(&intro.codec)) { failure(fastDecoderError()); status = VIDEO_ERROR; goto done; }
            ++stats.dropped;
            ++frameNumber;
            updateReport(start);
            continue;
        }
        const u64 queueTime = frameScheduleQueueTime(start, frameNumber, frameTicks, SYSCLOCK_ARM11 / 60);
        while (svcGetSystemTick() < queueTime) {
            if (!pumpAudio(&intro)) { status = VIDEO_ERROR; goto done; }
            status = checkInput();
            if (status != VIDEO_FINISHED) goto done;
            gspWaitForVBlank();
        }
        if (!pumpAudio(&intro)) { status = VIDEO_ERROR; goto done; }
        gfxScreenSwapBuffers(GFX_TOP, false);
        ++stats.presented;
        ++frameNumber;
        updateReport(start);
    }
    status = decoded < 0 ? VIDEO_ERROR : VIDEO_FINISHED;
    const u64 drainDeadline = frameScheduleDeadline(svcGetSystemTick(), 1, SYSCLOCK_ARM11 / 2);
    while (status == VIDEO_FINISHED && !audioDrained(&intro) && svcGetSystemTick() < drainDeadline) {
        if (!pumpAudio(&intro)) { status = VIDEO_ERROR; break; }
        status = checkInput();
        if (status != VIDEO_FINISHED) break;
        gspWaitForVBlank();
    }

done:
    stats.endedTick = svcGetSystemTick();
    if (start) {
        stats.durationTicks = stats.endedTick - start;
        if (stats.durationTicks) stats.fpsTenths = (unsigned)((u64)stats.presented * SYSCLOCK_ARM11 * 10 / stats.durationTicks);
    }
    if (whiteBackdrop) {
        if (status != VIDEO_EXIT && !videoWhiteScreens()) status = VIDEO_EXIT;
    } else if (status == VIDEO_SKIPPED) videoBlackScreens();
    sampleHeap();
    closeIntro(&intro);
    
    while (gspHasGpuRight() && gspIsPresentPending(GSP_SCREEN_TOP))
        gspWaitForVBlank();
    hidScanInput(); 
    return status;
}

VideoResult videoPlayIntro(const char *path)
{
    return playVideo(path, false);
}

VideoResult videoPlayWhite(const char *path)
{
    return playVideo(path, true);
}

const char *videoLastError(void)
{
    return introError;
}

const VideoStats *videoStats(void) { return &stats; }

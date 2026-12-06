#include <3ds.h>
#include <citro3d.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "content/menu_assets.h"
#include "content/menu_title_cards.h"
#include "content/extras.h"
#include "content/menu_texts.h"
#include "content/prologue_assets.h"
#include "content/video_paths.h"
#include "core/menu/menu.h"
#include "core/narrativa/prologue.h"
#include "core/narrativa/story.h"
#include "content/story.h"
#include "core/partidas/prologue_migration.h"
#include "core/partidas/story_migration.h"
#include "platform/3ds/audio.h"
#include "platform/3ds/perfil.h"
#include "platform/3ds/performance_trace.h"
#include "platform/3ds/renderer.h"
#include "platform/3ds/saves.h"
#include "platform/3ds/save_worker.h"
#include "platform/3ds/extras_progress.h"
#include "platform/3ds/top_capture.h"
#include "platform/3ds/video.h"
#include "ui/menu_view.h"
#include "ui/prologue_view.h"
#include "ui/story_view.h"
#include "perfil_generado.h"

#define TRANSFER_FLAGS (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | \
    GX_TRANSFER_RAW_COPY(0) | GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | \
    GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

static GameSave slots[SAVE_SLOT_COUNT];
static bool present[SAVE_SLOT_COUNT];
static C3D_RenderTarget *top, *right, *bottom;
static bool gpuReady, menuViewReady, gameViewReady, storyViewReady;
static bool visibleGpuPending;
static u64 visibleGpuSubmit;
static uint32_t visibleGpuFrame;
static PerformanceGpuStatus invisibleGpuReason = PERFORMANCE_GPU_NO_SUBMISSION;
static bool dirtySlotTextures[SAVE_SLOT_COUNT];
static bool allSlotTexturesDirty = true;
static GameSave queuedSave;
static SaveWorker saveWorker;
static bool saveInFlight;
static DialogueHistory history, historyCheckpoint;
static int queuedSaveSlot = -1;
static const char *const saveDirectory = "sdmc:/3ds/KatawaShoujo3DSPort";
static uint32_t expectedPrologueRevision, expectedStoryRevision;
static bool extrasProgressReady, extrasFlushPending;
static uint32_t titleCards;

static bool initExtrasProgress(void)
{
    extrasContentResetUnlocks();
    extrasFlushPending = false;
    titleCards = 0;
    extrasProgressReady = extrasProgressInit(saveDirectory);
    if (!extrasProgressReady) return false;
    for (unsigned i = 0; i < MENU_TITLE_CARD_COUNT; ++i)
        if (extrasProgressContains(MENU_TITLE_CARDS[i].key)) titleCards |= UINT32_C(1) << i;
    for (unsigned section = EXTRAS_JUKEBOX; section <= EXTRAS_CINEMA; ++section) {
        if (section == EXTRAS_CREDITS) continue;
        for (unsigned i = 0; i < extrasContentCount((ExtrasSection)section); ++i)
            if (extrasProgressContains(extrasContentKey((ExtrasSection)section, i)))
                extrasContentUnlock((ExtrasSection)section, i);
    }
    return true;
}

static void markStoryTitleCards(void)
{
    const uint32_t first = storyContentFirst();
    if (!extrasProgressReady || !first) return;
    for (unsigned i = 0; i < MENU_TITLE_CARD_COUNT; ++i) {
        const uint32_t bit = UINT32_C(1) << i;
        // Si entramos a cualquier banco de Historia, Hisao ya llegó al hospital... ese hito ya está.
        if ((titleCards & bit) || (i != 0 && MENU_TITLE_CARDS[i].node != first)) continue;
        if (extrasProgressMark(MENU_TITLE_CARDS[i].key)) {
            titleCards |= bit;
            extrasFlushPending = true;
        }
    }
}

static void markExtrasContent(ExtrasSection section, int index)
{
    if (index < 0 || !extrasContentUnlock(section, (unsigned)index)) return;
    if (extrasProgressReady && extrasProgressMark(extrasContentKey(section, (unsigned)index)))
        extrasFlushPending = true;
}

static bool flushExtrasProgress(void)
{
    if (!extrasFlushPending) return true;
    extrasFlushPending = false;
    return extrasProgressFlush();
}

static void markStoryVideo(const char *path, VideoResult result)
{
    if (result == VIDEO_FINISHED || ((result == VIDEO_SKIPPED || result == VIDEO_EXIT) && videoStats()->presented))
        markExtrasContent(EXTRAS_CINEMA, extrasVideoIndexForPath(path));
}

static int menuMusicIndex(void)
{
    for (unsigned i = 0; i < extrasContentCount(EXTRAS_JUKEBOX); ++i) {
        const ExtrasEntry *entry = extrasContentEntry(EXTRAS_JUKEBOX, i);
        if (entry && !strcmp(entry->path, MENU_WIOSNA_PATH)) return (int)i;
    }
    return -1;
}

static void markMusicPath(const char *path)
{
    markExtrasContent(EXTRAS_JUKEBOX, extrasMusicIndexForPath(path));
}

static int preferredMenuTrack(void)
{
    const uint32_t key = extrasProgressReady ? extrasProgressMusic() : UINT32_MAX;
    if (!key) return -1;
    const int index = key == UINT32_MAX ? -1 : extrasMusicIndexForKey(key);
    return index >= 0 && extrasContentUnlocked(EXTRAS_JUKEBOX, (unsigned)index) ? index : menuMusicIndex();
}

static bool initTitleAudio(int index)
{
    const ExtrasEntry *track = index >= 0 ? extrasContentEntry(EXTRAS_JUKEBOX, (unsigned)index) : NULL;
    if ((index >= 0 && !track) || !audioInit(NULL)) return false;
    if (track) {
        if (!audioMusicPlay(track->path, true, 0)) return false;
        markMusicPath(track->path);
    }
    return true;
}

static bool rememberMenuMusic(int index)
{
    const uint32_t key = index >= 0 ? extrasContentKey(EXTRAS_JUKEBOX, (unsigned)index) : 0;
    if (!extrasProgressReady || !extrasProgressSetMusic(key)) return false;
    if (extrasProgressDirty()) extrasFlushPending = true;
    return true;
}

static uint32_t contentWord(const unsigned char *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
           (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

static uint32_t contentHeaderRevision(void)
{
    unsigned char header[24];
    FILE *file = fopen("romfs:/datos/intro/guion.bin", "rb");
    if (!file) return 0;
    const bool read = fread(header, 1, sizeof header, file) == sizeof header;
    fclose(file);
    if (!read) return 0;
    const uint32_t revision = contentWord(header + 20);
    if (!revision || !contentWord(header + 12)) return 0;
    const unsigned count = (unsigned)header[6] | (unsigned)header[7] << 8;
    if (memcmp(header, "KSPR", 4) || header[4] != 2 || header[5] || !count ||
        count > PROLOGUE_MAX_COMMANDS || !contentWord(header + 8) ||
        contentWord(header + 8) > PROLOGUE_MAX_TEXTS || !contentWord(header + 16) ||
        contentWord(header + 16) > 60000) return 0;
    // Al arrancar miramos la cabecera... la integridad del cuerpo y sus referencias se revisa al entrar al guion.
    return revision;
}

static bool ensureContent(bool useStory)
{
    uint32_t *expected = useStory ? &expectedStoryRevision : &expectedPrologueRevision;
    uint32_t revision = useStory ? storyContentRevision() : prologueContentRevision();
    if (!revision) {
        const bool loaded = useStory ? storyContentBeginBank(STORY_BANK_DOCTOR) :
                                       prologueContentLoad("romfs:/datos/intro/guion.bin");
        if (!loaded) return false;
        if (useStory) storyContentEndBank(true);
        revision = useStory ? storyContentRevision() : prologueContentRevision();
    }
    if (!*expected) *expected = revision;
    return revision != 0 && revision == *expected;
}

static void refreshSlots(void)
{
    savesList(slots);
    for (unsigned i = 0; i < SAVE_SLOT_COUNT; ++i) {
        GameSave *slot = &slots[i];
        if (slot->valid && !slot->legacy && !slot->legacyPrologue) {
            storyUpdateRevision(slot, expectedStoryRevision);
            // Al listar leemos la revisión... al cargar sí comprobamos las referencias con el banco de esa partida.
            const bool compatible = slot->sceneId == 2 ?
                storyContentBankForNode(slot->story.nodeId) && slot->story.revision == expectedStoryRevision &&
                    storyStateStoredValid(&slot->story) :
                slot->prologue.revision == expectedPrologueRevision || slot->prologue.revision == 0x71ddd3d1u;
            if (!compatible) {
                slot->valid = false;
                slot->unreadable = true;
            } else if (slot->sceneId == 2) storyUpdateSceneNames(slot);
        }
        present[i] = slot->valid || slot->unreadable;
    }
    allSlotTexturesDirty = true;
}

static void updateSlotTextures(void)
{
    if (allSlotTexturesDirty) {
        menuViewSetSlots(slots);
        memset(dirtySlotTextures, 0, sizeof dirtySlotTextures);
        allSlotTexturesDirty = false;
    } else {
        for (unsigned slot = 0; slot < SAVE_SLOT_COUNT; ++slot)
            if (dirtySlotTextures[slot]) {
                menuViewSetSlot(&slots[slot], slot);
                dirtySlotTextures[slot] = false;
            }
    }
}

static void updateMenuSlots(Menu *menu)
{
    uint64_t order[SAVE_SLOT_COUNT];
    for (unsigned i = 0; i < SAVE_SLOT_COUNT; ++i) order[i] = slots[i].creationOrder;
    menuSetSlots(menu, present);
    menuSetSlotOrder(menu, order);
}

static bool saveCreationOrder(unsigned slot, uint64_t *order)
{
    if (present[slot]) {
        *order = slots[slot].creationOrder;
        return true;
    }
    uint64_t latest = SAVE_SLOT_COUNT;
    for (unsigned i = 0; i < SAVE_SLOT_COUNT; ++i)
        if (present[i] && slots[i].creationOrder > latest) latest = slots[i].creationOrder;
    if (latest == UINT64_MAX) return false;
    *order = latest + 1;
    return true;
}

static float elapsedForFrame(u64 now,u64 previous)
{
    if (now < previous) return 0;
    const float elapsed = (float)((double)(now-previous)/SYSCLOCK_ARM11);
    return isfinite(elapsed) && elapsed > 0 ? fminf(elapsed,.1f) : 0;
}

static void reportVisibleGpuTime(void)
{
    if (!visibleGpuPending) {
        performanceGpuRead(visibleGpuFrame,-1,invisibleGpuReason);
        return;
    }
    visibleGpuPending = false;
    const float elapsed = C3D_GetDrawingTime();
    const u64 now = svcGetSystemTick();
    if (now < visibleGpuSubmit) {
        performanceGpuRead(visibleGpuFrame,elapsed,PERFORMANCE_GPU_CLOCK);
        return;
    }
    const double maximum = (double)(now - visibleGpuSubmit) * 1000.0 / SYSCLOCK_ARM11;
    // El tiempo de la última cola visible tiene que caber entre su envío y esta lectura... si no, esa cifra no cuadra.
    const bool valid = isfinite(elapsed) && elapsed >= 0 && elapsed <= maximum + .01;
    performanceGpuRead(visibleGpuFrame,elapsed,valid ? PERFORMANCE_GPU_VISIBLE : PERFORMANCE_GPU_INVALID);
}

static void performanceAppEvent(APT_HookType event, void *pending)
{
    if (event == APTHOOK_ONWAKEUP || event == APTHOOK_ONRESTORE) *(bool *)pending = true;
    if (event == APTHOOK_ONSLEEP) performanceEvent(PERFORMANCE_EVENT_SLEEP);
    else if (event == APTHOOK_ONWAKEUP) performanceEvent(PERFORMANCE_EVENT_WAKE);
    else if (event == APTHOOK_ONSUSPEND) performanceEvent(PERFORMANCE_EVENT_SUSPEND);
    else if (event == APTHOOK_ONRESTORE) performanceEvent(PERFORMANCE_EVENT_RESTORE);
}

static void closeDisplay(void)
{
    visibleGpuPending = false;
    invisibleGpuReason = PERFORMANCE_GPU_REOPEN;
    // Primero que termine la GPU... todavía puede usar esas imágenes y vértices. Después sí recogemos los juguetes xd.
    if (right) C3D_RenderTargetDelete(right);
    if (top) C3D_RenderTargetDelete(top);
    if (bottom) C3D_RenderTargetDelete(bottom);
    top = right = bottom = NULL;
    topCaptureShutdown();
    if (gameViewReady) prologueViewShutdown();
    if (storyViewReady) storyViewShutdown();
    if (menuViewReady) menuViewShutdown();
    gameViewReady = storyViewReady = menuViewReady = false;
    rendererShutdown();
    if (gpuReady) C3D_Fini();
    gpuReady = false;
}

static bool openDisplay(bool stereo)
{
    visibleGpuPending = false;
    invisibleGpuReason = PERFORMANCE_GPU_REOPEN;
    gfxSet3D(stereo);
    if (!C3D_Init(C3D_DEFAULT_CMDBUF_SIZE)) return false;
    gpuReady = true;
    C3D_FrameRate(60);
    top = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, -1);
    right = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, -1);
    bottom = C3D_RenderTargetCreate(240, 320, GPU_RB_RGBA8, -1);
    if (!top || !right || !bottom) return false;
    C3D_RenderTargetSetOutput(top, GFX_TOP, GFX_LEFT, TRANSFER_FLAGS);
    C3D_RenderTargetSetOutput(right, GFX_TOP, GFX_RIGHT, TRANSFER_FLAGS);
    C3D_RenderTargetSetOutput(bottom, GFX_BOTTOM, GFX_LEFT, TRANSFER_FLAGS);
    if (!rendererInit() || !menuViewInit()) return false;
    menuViewReady = true;
    allSlotTexturesDirty = true;
    return true;
}

static void blankFramebuffers(void)
{
    gfxSet3D(false);
    for (unsigned frame = 0; frame < 2; ++frame) {
        while (gspHasGpuRight() && (gspIsPresentPending(GSP_SCREEN_TOP) ||
               gspIsPresentPending(GSP_SCREEN_BOTTOM))) gspWaitForVBlank();
        if (!gspHasGpuRight()) return;
        memset(gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL), 0, 400 * 240 * 3);
        memset(gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL), 0, 320 * 240 * 3);
        gfxFlushBuffers();
        gfxScreenSwapBuffers(GFX_TOP, false);
        gfxScreenSwapBuffers(GFX_BOTTOM, false);
        gspWaitForVBlank();
    }
}

static bool errorScreen(const char *message, bool canContinue)
{
    blankFramebuffers();
    consoleInit(GFX_TOP, NULL);
    printf("KatawaShoujo3DS\n\n%s\n\n", message);
    if (canContinue) printf("A: continuar al menu\n");
    printf("START: salir\n");
    while (aptMainLoop()) {
        hidScanInput();
        const u32 down = hidKeysDown();
        if (down & KEY_START) return false;
        if (canContinue && (down & KEY_A)) return true;
        gfxFlushBuffers();
        gfxScreenSwapBuffers(GFX_TOP, false);
        gspWaitForVBlank();
    }
    return false;
}

static uint32_t menuInput(u32 down)
{
    uint32_t result = 0;
    if (down & (KEY_DUP | KEY_CPAD_UP)) result |= MENU_INPUT_UP;
    if (down & (KEY_DDOWN | KEY_CPAD_DOWN)) result |= MENU_INPUT_DOWN;
    if (down & (KEY_DLEFT | KEY_CPAD_LEFT)) result |= MENU_INPUT_LEFT;
    if (down & (KEY_DRIGHT | KEY_CPAD_RIGHT)) result |= MENU_INPUT_RIGHT;
    if (down & KEY_A) result |= MENU_INPUT_A;
    if (down & KEY_B) result |= MENU_INPUT_B;
    if (down & KEY_START) result |= MENU_INPUT_START;
    if (down & KEY_X) result |= MENU_INPUT_X;
    if (down & KEY_L) result |= MENU_INPUT_L;
    if (down & KEY_R) result |= MENU_INPUT_R;
    return result;
}

static uint32_t menuHeldInput(u32 held)
{
    uint32_t result = 0;
    if (held & (KEY_DUP | KEY_CPAD_UP)) result |= MENU_INPUT_HELD_UP;
    if (held & (KEY_DDOWN | KEY_CPAD_DOWN)) result |= MENU_INPUT_HELD_DOWN;
    if (held & (KEY_DLEFT | KEY_CPAD_LEFT)) result |= MENU_INPUT_HELD_LEFT;
    if (held & (KEY_DRIGHT | KEY_CPAD_RIGHT)) result |= MENU_INPUT_HELD_RIGHT;
    return result;
}

typedef struct { bool held, armed; } GameMenuTouch;

static bool gameMenuTouchStep(GameMenuTouch *state, bool enabled, bool touching, unsigned x, unsigned y)
{
    const bool pressed = touching && !state->held;
    const bool released = !touching && state->held;
    state->held = touching;
    const bool inside = x >= 12 && x <= 138 && y >= 195 && y <= 225;
    if (!enabled) state->armed = false;
    else if (pressed) state->armed = inside;
    else if (touching && !inside) state->armed = false;
    const bool activate = released && state->armed;
    if (!touching) state->armed = false;
    return activate;
}

static const char *musicPath(uint32_t id)
{
    switch (id) {
        case 1: return PROLOGUE_SERENE_PATH;
        case 2: return PROLOGUE_TRAGIC_PATH;
        default: return NULL;
    }
}

static const char *soundPath(uint32_t id)
{
    static const char *const paths[] = {NULL, PROLOGUE_RUSTLING_PATH,
        PROLOGUE_HEART_SLOW_PATH, PROLOGUE_HEART_FAST_PATH, PROLOGUE_HEART_STOP_PATH,
        PROLOGUE_WHITEOUT_PATH};
    return id < sizeof(paths) / sizeof(paths[0]) ? paths[id] : NULL;
}

static bool dispatchAudio(Prologue *game)
{
    PrologueAudio command;
    while (prologueTakeAudio(game, &command)) {
        if (command.type == PROLOGUE_AUDIO_STOP_MUSIC)
            audioMusicFade(0, command.seconds, true);
        else if (command.type == PROLOGUE_AUDIO_STOP_SOUND) audioSfxStop();
        else if (command.type == PROLOGUE_AUDIO_MUSIC) {
            const char *path = musicPath(command.resource);
            if (!path || !audioMusicPlay(path, true, command.seconds)) return false;
            markMusicPath(path);
            audioMusicFade(command.volume, command.seconds, false);
        } else {
            const char *path = soundPath(command.resource);
            if (!path || !audioSfxPlay(path, command.loop, command.volume, command.seconds)) return false;
        }
    }
    return true;
}

static const char *storyResourcePath(uint32_t id)
{
    const StoryResource *resource = storyContentResource(id);
    return resource ? resource->path : NULL;
}

static bool dispatchStoryAudio(Story *game)
{
    StoryAudio command;
    while (storyTakeAudio(game, &command)) {
        if (command.type == STORY_AUDIO_STOP_MUSIC)
            audioMusicFade(0, command.seconds, true);
        else if (command.type == STORY_AUDIO_STOP_SOUND) audioSfxFade(0, command.seconds, true);
        else if (command.type == STORY_AUDIO_SOUND_VOLUME)
            audioSfxFade(command.volume, command.seconds, false);
        else if (command.type == STORY_AUDIO_MUSIC_VOLUME)
            audioMusicFade(command.volume, command.seconds, false);
        else if (command.type == STORY_AUDIO_AMBIENT_STOP)
            audioAmbientFade(0, command.seconds, true);
        else if (command.type == STORY_AUDIO_AMBIENT_VOLUME)
            audioAmbientFade(command.volume, command.seconds, false);
        else if (command.type == STORY_AUDIO_AMBIENT_PLAY) {
            const char *path = storyResourcePath(command.resource);
            if (!path || !audioAmbientPlay(path, command.loop, command.volume, command.seconds)) return false;
        }
        else if (command.type == STORY_AUDIO_MUSIC) {
            const char *path = storyResourcePath(command.resource);
            if (!path || !audioMusicPlay(path, command.loop, command.seconds)) return false;
            markMusicPath(path);
            audioMusicFade(command.volume, command.seconds, false);
        } else {
            const char *path = storyResourcePath(command.resource);
            if (!path || !audioSfxPlay(path, command.loop, command.volume, command.seconds)) return false;
        }
    }
    return true;
}

static bool prepareGameView(bool useStory)
{
    if (!ensureContent(useStory)) return false;
    if (useStory) {
        if (gameViewReady) prologueViewShutdown();
        gameViewReady = false;
        if (!storyViewReady) storyViewReady = storyViewInit();
        return storyViewReady;
    }
    if (storyViewReady) storyViewShutdown();
    storyViewReady = false;
    if (!gameViewReady) gameViewReady = prologueViewInit();
    return gameViewReady;
}

static bool settleStoryBanks(Story *story, bool staged)
{
    for (unsigned hops = 0; hops < STORY_MAX_BANKS; ++hops) {
        const StoryBank bank = storyContentPendingBank(story->state.nodeId);
        if (!bank) return true;
        if (!(staged ? storyContentContinueBank(bank) : storyContentBeginBank(bank)) ||
            !storyStep(story, 0, false)) return false;
        staged = true;
    }
    return !storyContentPendingBank(story->state.nodeId);
}

static bool stepStoryForFrame(Story *story, float elapsed, bool advance)
{
    static Story before;
    before = *story;
    historyCheckpoint = history;
    if (!storyStep(story, elapsed, advance)) {
        *story = before;
        history = historyCheckpoint;
        return false;
    }
    const StoryBank bank = storyContentPendingBank(story->state.nodeId);
    if (!bank) return true;
    bool ready = settleStoryBanks(story, false);
    if (ready) {
        const StorySnapshot scene = storySnapshot(story);
        ready = scene.text && storyViewPrepare(&scene);
    }
    storyContentEndBank(ready);
    if (!ready) { *story = before; history = historyCheckpoint; }
    else markStoryTitleCards();
    return ready;
}

static void unloadGameplay(void)
{
    // Llegamos con el negro ya presentado y la GPU terminada... primero soltamos imágenes, después sus tablas.
    if (gameViewReady) prologueViewShutdown();
    if (storyViewReady) storyViewShutdown();
    gameViewReady = storyViewReady = false;
    topCaptureShutdown();
    storyContentUnload();
    prologueContentUnload();
    dialogueHistoryReset(&history);
    queuedSaveSlot = -1;
    memset(&queuedSave, 0, sizeof queuedSave);
}

static bool waitForPresentation(void)
{
    // Che Codex... FrameSync espera el refresco, pero Begin(0) también espera el dibujo y sus transferencias XD.
    if (!C3D_FrameBegin(0)) return false;
    // Esta cola vacía es sólo una barrera... no la medimos ni hace falta vaciar todo el heap.
    visibleGpuPending = false;
    invisibleGpuReason = PERFORMANCE_GPU_FENCE;
    C3D_FrameEnd(GX_CMDLIST_FLUSH);
    while (gspHasGpuRight() &&
           (gspIsPresentPending(GSP_SCREEN_TOP) || gspIsPresentPending(GSP_SCREEN_BOTTOM)))
        gspWaitForVBlank();
    return gspHasGpuRight();
}

#ifdef __3DS__
typedef struct { u64 start, display, bank, prepared; } OpeningTiming;

static double openingMilliseconds(u64 start, u64 end)
{
    return end >= start ? (double)(end - start) * 1000.0 / SYSCLOCK_ARM11 : 0;
}

static void recordOpeningTiming(OpeningTiming *timing, StoryBank bank)
{
    if (!waitForPresentation()) return;
    const u64 presented = svcGetSystemTick();
    FILE *log = fopen("sdmc:/3ds/KatawaShoujo3DSPort/carga.txt", "a");
    if (log) {
        fprintf(log, "%s %s pantalla=%.1f banco=%.1f preparacion=%.1f presentacion=%.1f total=%.1f ms\n",
            KS_VERSION, bank == STORY_BANK_DOCTOR ? "doctor" : "acto01",
            openingMilliseconds(timing->start, timing->display),
            openingMilliseconds(timing->display, timing->bank),
            openingMilliseconds(timing->bank, timing->prepared),
            openingMilliseconds(timing->prepared, presented),
            openingMilliseconds(timing->start, presented));
        fclose(log);
    }
    timing->start = 0;
}
#endif

static bool prepareStoryProgress(Story *game, double playedSeconds, GameSave *save)
{
    historyCheckpoint = history;
    if (!storyFinishForSave(game)) {
        history = historyCheckpoint;
        return false;
    }
    if (!dispatchStoryAudio(game) || !storySnapshot(game).canSave) return false;
    audioFinishFades();
    memset(save, 0, sizeof *save);
    save->sceneId = 2;
    save->nodeId = game->state.nodeId;
    save->language = game->state.language;
    save->playedSeconds = playedSeconds < UINT32_MAX ? (uint32_t)playedSeconds : UINT32_MAX;
    save->timestamp = (int64_t)time(NULL);
    if (save->timestamp < 0) save->timestamp = 0;
    save->story = game->state;
    save->history = history;
    snprintf(save->sceneES, sizeof save->sceneES, "%s", storySceneName(game, MENU_ES));
    snprintf(save->sceneEN, sizeof save->sceneEN, "%s", storySceneName(game, MENU_EN));
    snprintf(save->thumbnail, sizeof save->thumbnail, "%s", "school_gate");
    return storyStateValid(&save->story) && audioGetSnapshot(&save->audio);
}

static bool prepareProgress(Prologue *game, double playedSeconds, GameSave *save)
{
    historyCheckpoint = history;
    if (!prologueFinishForSave(game)) { history = historyCheckpoint; return false; }
    if (!dispatchAudio(game)) return false;
    audioFinishFades();
    if (!prologueSnapshot(game).canSave) return false;
    memset(save, 0, sizeof(*save));
    save->sceneId = 1;
    save->nodeId = game->state.commandId;
    save->language = game->state.language;
    save->playedSeconds = playedSeconds < UINT32_MAX ? (uint32_t)playedSeconds : UINT32_MAX;
    save->timestamp = (int64_t)time(NULL);
    if (save->timestamp < 0) save->timestamp = 0;
    save->prologue = game->state;
    save->history = history;
    snprintf(save->sceneES, sizeof(save->sceneES), "%s", menuText(MENU_ES, MENU_TEXT_PROLOGUE_SCENE));
    snprintf(save->sceneEN, sizeof(save->sceneEN), "%s", menuText(MENU_EN, MENU_TEXT_PROLOGUE_SCENE));
    snprintf(save->thumbnail, sizeof(save->thumbnail), "%s",
             game->state.background == PROLOGUE_BG_IWANAKO ? "intro-iwanako" : "snowywoods");
    return prologueStateValid(&save->prologue) && audioGetSnapshot(&save->audio);
}

static bool restoreProgress(Prologue *game, Story *story, bool *useStory,
                            double *playedSeconds, unsigned language, unsigned slot)
{
    // La 3DS ya nos dio un susto... este candidato trae 250 referencias y se queda fuera de la pila, por favor xd.
    static GameSave save;
    Prologue prepared;
    if (!saveRead(slot, &save)) return false;
    if (save.sceneId == 2) {
        storyUpdateRevision(&save, expectedStoryRevision);
        const StoryBank bank = storyContentBankForNode(save.story.nodeId);
        if (save.story.revision != expectedStoryRevision || !storyContentBeginBank(bank)) return false;
        Story preparedStory;
        bool ready = storyRestore(&preparedStory, &save.story) &&
            storySetLanguage(&preparedStory, (MenuLanguage)language);
        if (ready) {
            storySetHistory(&preparedStory, &save.history);
            ready = storyHistoryCurrent(&preparedStory);
        }
        if (ready) {
            const StorySnapshot preparedScene = storySnapshot(&preparedStory);
            ready = preparedScene.text && prepareGameView(true) && storyViewPrepareBlack(&preparedScene) &&
                audioRestoreWithAmbient(storyResourcePath(save.story.musicId), storyResourcePath(save.story.sfxId),
                                        storyResourcePath(save.story.ambientId), &save.audio);
        }
        storyContentEndBank(ready);
        if (!ready) return false;
        markStoryTitleCards();
        *story = preparedStory;
        storySetPresentationGuard(story, true);
        history = save.history;
        storySetHistory(story, &history);
        *useStory = true;
        *playedSeconds = save.playedSeconds;
        if (save.audio.music.playing) markMusicPath(storyResourcePath(save.story.musicId));
        return true;
    }
    if (save.sceneId != 1 || !prepareGameView(false)) return false;
    prologueUpdateCovers(&save.prologue);
    if (save.legacy) {
        if (!prologueInit(&prepared, (MenuLanguage)language)) return false;
    } else if (save.legacyPrologue) {
        if (!prologueMigrateV2(&prepared, &save.prologue, (MenuLanguage)language))
            return false;
    } else {
        PrologueState state = save.prologue;
        // nota: cambiar el idioma no cambia los IDs... la historia sigue en el mismo sitio xd.
        state.language = language;
        unsigned total = prologueContentGlyphs((MenuLanguage)language, state.dialogue);
        state.visibleGlyphs = total;
        state.textTime = prologueContentSpeed((MenuLanguage)language, state.dialogue) * (float)total;
        for (unsigned i = 0; i < state.nvlCount && i < 2; ++i) {
            total = prologueContentGlyphs((MenuLanguage)language, state.nvlDialogue[i]);
            state.nvlVisible[i] = total;
        }
        if (!prologueRestore(&prepared, &state)) return false;
    }
    prologueSetHistory(&prepared, &save.history);
    if (!prologueHistoryCurrent(&prepared) || !prologueSnapshot(&prepared).text) return false;
    if (save.legacy) { audioStop(); audioSfxStop(); audioAmbientStop(); }
    else if (!audioRestore(musicPath(prepared.state.musicId), soundPath(prepared.state.sfxId), &save.audio))
        return false;
    *game = prepared;
    history = save.history;
    prologueSetHistory(game, &history);
    *useStory = false;
    *playedSeconds = save.playedSeconds;
    if (!save.legacy && save.audio.music.playing) markMusicPath(musicPath(prepared.state.musicId));
    return true;
}

static const char *musicName(const Prologue *game, MenuLanguage language)
{
    AudioSnapshot state;
    if (!audioGetSnapshot(&state) || !state.music.playing)
        return menuText(language, MENU_TEXT_NO_MUSIC);
    if (game->state.musicId == 1) return "Lullaby Of Open Eyes";
    if (game->state.musicId == 2) return "Cold Iron";
    return menuText(language, MENU_TEXT_NO_MUSIC);
}

static const char *storyMusicName(const Story *game, MenuLanguage language)
{
    static char name[96];
    AudioSnapshot state;
    const char *path = storyResourcePath(game->state.musicId);
    if (!audioGetSnapshot(&state) || !state.music.playing || !path)
        return menuText(language, MENU_TEXT_NO_MUSIC);
    const char *base = strrchr(path, '/');
    snprintf(name, sizeof name, "%s", base ? base + 1 : path);
    char *extension = strrchr(name, '.');
    if (extension) *extension = 0;
    for (char *p = name; *p; ++p) if (*p == '_') *p = ' ';
    return name;
}

int main(void)
{
    bool romfsReady = false, inGame = false, gameMenuOpen = false, opening = false;
    const char *error = NULL;
    char notice[192] = "";
    // Estos estados viven toda la aplicación... no van en la pila de cada llamada, ya tuvimos ese drama.
    static Menu menu;
    static Prologue game;
    static Story story;
    static PerformanceContext traceContext;
    dialogueHistoryReset(&history);
    bool useStory = false;
    GameMenuTouch gameMenuTouch = {0};
#ifdef __3DS__
    OpeningTiming timing = {0};
#endif
    const char *videoPath = PROLOGUE_OPENING_PATH;
    PerfilEstado profile;
    double playedSeconds = 0;
    float loadReveal = 0;
    MenuAction pendingAction = {MENU_ACTION_NONE, -1, MENU_ES};
    unsigned language = MENU_ES;
    GameSettings settings = gameSettingsDefault(MENU_ES);
    bool settingsDirty = false;
    bool extrasWasOpen = false;
    int titleTrack = menuMusicIndex();
    float settingsSaveDelay = 0;
    storyContentSetLoadService(audioService);
    rendererSetLoadService(audioService);
    gfxInitDefault();
    perfilInit(&profile);
    performanceInit();
    aptHookCookie performanceHook;
    bool performanceResumePending = false;
    aptHook(&performanceHook, performanceAppEvent, &performanceResumePending);
    if (R_FAILED(romfsInit())) { error = "No se pudo abrir RomFS."; goto cleanup; }
    romfsReady = true;
    mkdir("sdmc:/3ds", 0777);
    if (!savesInit(saveDirectory)) { error = savesError(); goto cleanup; }
    if (!saveWorkerInit(&saveWorker)) { error = "No se pudo iniciar el guardado en segundo plano."; goto cleanup; }
    const bool unlocksLoaded = initExtrasProgress();
    titleTrack = preferredMenuTrack();
    settingsRead(&settings);
    language = settings.language;
    audioSetUserVolumes((float)settings.musicVolume / 100, (float)settings.sfxVolume / 100);
    blankFramebuffers();
    const char *introPath = localizedVideoPath("romfs:/video/4Ls.moflex", (MenuLanguage)language);
    const VideoResult intro = videoPlayIntro(introPath);
    markStoryVideo(introPath, intro);
    if (intro == VIDEO_EXIT) goto cleanup;
    if (intro == VIDEO_ERROR && !errorScreen(videoLastError(), true)) goto cleanup;

    // Aquí Fast le deja las pantallas a Citro3D... cada uno a lo suyo.
    gfxExit();
    gfxInitDefault();
    blankFramebuffers();
    expectedPrologueRevision = contentHeaderRevision();
    if (!menuTextsLoad("romfs:/datos/menu/textos.bin") || !expectedPrologueRevision ||
        !storyContentLoadRoutes("romfs:/datos/story")) {
        error = "No se pudo validar el contenido del juego."; goto cleanup;
    }
    expectedStoryRevision = storyContentReleaseRevision();
    if (!openDisplay(true)) { error = "No se pudo iniciar la presentacion."; goto cleanup; }
    perfilGuardarDiagnostico(&profile, "sdmc:/3ds/KatawaShoujo3DSPort/perfil.txt");
    refreshSlots();
    menuInit(&menu, (MenuLanguage)language, present);
    menuSetSettings(&menu, &settings);
    updateMenuSlots(&menu);
    audioSetTransitionGain(0);
    if (!initTitleAudio(titleTrack)) { error = audioStatus(); goto cleanup; }
    if (!unlocksLoaded || !flushExtrasProgress())
        snprintf(notice, sizeof notice, "%s", menuText(menu.language, MENU_TEXT_UNLOCKS_ERROR));
    u64 previous = svcGetSystemTick();
    for (;;) {
        performanceBegin();
        if (!aptMainLoop()) { performanceEvent(PERFORMANCE_EVENT_EXIT); break; }
        bool saveCompleted = false;
        if (saveInFlight) {
            SaveWorkerResult result;
            const SaveWorkerState state = saveWorkerPoll(&saveWorker, &result);
            if (state == SAVE_WORKER_SAVED || state == SAVE_WORKER_FAILED) {
                saveInFlight = false;
                saveCompleted = true;
                if (result.success) {
                    slots[result.slot] = saveWorker.save;
                    slots[result.slot].valid = true;
                    present[result.slot] = true;
                    dirtySlotTextures[result.slot] = true;
                } else refreshSlots();
                updateMenuSlots(&menu);
                menuSaveResult(&menu, result.success);
                snprintf(notice, sizeof notice, "%s", result.success ? "" :
                         menuText(menu.language, MENU_TEXT_SAVE_ERROR));
            }
        }
        performanceStage(PERFORMANCE_ACTIONS);
        traceContext.mode = !inGame ? 0 : useStory ? 2 : 1;
        traceContext.view = inGame && !gameMenuOpen ? 7 : (uint8_t)menu.page;
        traceContext.node = !inGame ? 0 : useStory ? story.state.nodeId : game.state.commandId;
        traceContext.bank = inGame && useStory ? (uint32_t)storyContentActiveBank() : 0;
        traceContext.phase = (uint8_t)menu.phase;
        traceContext.popup = (uint8_t)menu.popup;
        traceContext.action = (uint8_t)pendingAction.type;
        traceContext.historyRevision = menu.historyRevision;
        traceContext.dragging = menu.historyDragging;
        traceContext.covered = pendingAction.type != MENU_ACTION_NONE;
        traceContext.transitioning = loadReveal > 0 || ((!inGame || gameMenuOpen) &&
            menu.phase != MENU_IDLE && menu.phase != MENU_POPUP_IDLE);
        performanceContext(&traceContext);
        if (performanceResumePending) {
            performanceResumePending = false;
            visibleGpuPending = false;
            invisibleGpuReason = PERFORMANCE_GPU_RESUME;
        }
        bool changedScene = false;
        if (pendingAction.type == MENU_ACTION_CINEMA_PLAY) {
            if (!waitForPresentation()) continue;
            const int index = pendingAction.slot;
            pendingAction.type = MENU_ACTION_NONE;
            const char *path = index >= 0 && extrasContentUnlocked(EXTRAS_CINEMA, (unsigned)index) ?
                extrasVideoPath((unsigned)index, (MenuLanguage)language) : NULL;
            if (path) {
                performanceEvent(PERFORMANCE_EVENT_VIDEO);
                audioShutdown();
                closeDisplay();
                gfxExit();
                gfxInitDefault();
                blankFramebuffers();
                const VideoResult result = videoPlayIntro(path);
                if (result == VIDEO_EXIT) break;
                gfxExit();
                gfxInitDefault();
                blankFramebuffers();
                if (!openDisplay(true)) { error = "No se pudo volver de Cine."; break; }
                if (!audioInit(NULL)) { error = audioStatus(); break; }
                if (titleTrack >= 0) {
                    const ExtrasEntry *track = extrasContentEntry(EXTRAS_JUKEBOX, (unsigned)titleTrack);
                    if (!track || !audioMusicPlay(track->path, true, .2f)) {
                        titleTrack = -1;
                        menuSetExtrasPlaying(&menu, -1);
                        snprintf(notice, sizeof notice, "%s", menuText(menu.language, MENU_TEXT_MEDIA_ERROR));
                    } else markMusicPath(track->path);
                }
                if (result == VIDEO_ERROR)
                    snprintf(notice, sizeof notice, "%s", menuText(menu.language, MENU_TEXT_MEDIA_ERROR));
                previous = svcGetSystemTick();
                continue;
            }
        }
        if (pendingAction.type != MENU_ACTION_NONE) {
            if (!waitForPresentation()) continue;
            audioSetTransitionGain(0);
            audioSetPaused(true);
            const MenuAction action = pendingAction;
            pendingAction.type = MENU_ACTION_NONE;
#ifdef __3DS__
            timing.start = 0;
#endif
            if (action.type == MENU_ACTION_RETURN_TITLE) {
                const bool ended = useStory && story.state.finished;
                audioShutdown();
                unloadGameplay();
                memset(&game, 0, sizeof game);
                memset(&story, 0, sizeof story);
                inGame = gameMenuOpen = opening = useStory = false;
                videoPath = PROLOGUE_OPENING_PATH;
                playedSeconds = 0;
                loadReveal = 0;
                refreshSlots();
                menuInit(&menu, (MenuLanguage)language, present);
                menuSetSettings(&menu, &settings);
                updateMenuSlots(&menu);
                snprintf(notice, sizeof notice, "%s", ended ?
                    menuText((MenuLanguage)language, MENU_TEXT_PROLOGUE_END) : "");
                titleTrack = preferredMenuTrack();
                if (!initTitleAudio(titleTrack)) { error = audioStatus(); break; }
                extrasWasOpen = false;
                if (extrasProgressReady && extrasProgressDirty()) extrasFlushPending = true;
            } else {
                bool loaded;
                if (action.type == MENU_ACTION_START_GAME) {
                    loaded = prepareGameView(false) && prologueInit(&game, (MenuLanguage)language);
                    if (loaded) {
                        dialogueHistoryReset(&history);
                        prologueSetHistory(&game, &history);
                        loaded = prologueHistoryCurrent(&game);
                        useStory = false;
                        audioStop(); audioSfxStop();
                        playedSeconds = 0;
                    }
                } else loaded = action.slot >= 0 && action.slot < SAVE_SLOT_COUNT &&
                    restoreProgress(&game, &story, &useStory, &playedSeconds, language, (unsigned)action.slot);
                if (loaded) {
                    prologueSetTextSpeed(&game, settings.textSpeed);
                    storySetTextSpeed(&story, settings.textSpeed);
                    inGame = true;
                    gameMenuOpen = opening = false;
                    videoPath = PROLOGUE_OPENING_PATH;
                    loadReveal = action.type == MENU_ACTION_LOAD_SLOT ? MENU_LOAD_FADE_SECONDS : 0;
                    notice[0] = 0;
                    if (useStory) { prologueContentUnload(); memset(&game, 0, sizeof game); }
                    else { storyContentUnload(); memset(&story, 0, sizeof story); }
                    if (!(useStory ? dispatchStoryAudio(&story) : dispatchAudio(&game))) {
                        error = audioStatus(); break;
                    }
                } else {
                    snprintf(notice, sizeof notice, "%s", menuText(menu.language, MENU_TEXT_LOAD_ERROR));
                    refreshSlots();
                    if (inGame) {
                        if (!prepareGameView(useStory)) { error = "No se pudo recuperar la escena anterior."; break; }
                        if (useStory) {
                            const StorySnapshot oldScene = storySnapshot(&story);
                            if (!storyViewPrepare(&oldScene)) { error = "No se pudo recuperar la imagen anterior."; break; }
                            prologueContentUnload();
                        } else storyContentUnload();
                        menuInitPause(&menu, (MenuLanguage)language, present);
                        menuSetSettings(&menu, &settings);
                        menu.page = MENU_LOAD;
                        menu.phase = MENU_IDLE;
                        updateMenuSlots(&menu);
                        loadReveal = MENU_LOAD_FADE_SECONDS;
                    } else {
                        unloadGameplay();
                        menuInit(&menu, (MenuLanguage)language, present);
                        menuSetSettings(&menu, &settings);
                        updateMenuSlots(&menu);
                    }
                }
            }
            audioSetPaused(false);
            previous = svcGetSystemTick();
            changedScene = true;
        }
        if (opening) {
            performanceEvent(PERFORMANCE_EVENT_VIDEO);
            const uint32_t continuation = useStory ? storyContentBridgeNext(story.state.nodeId) : 0;
            const bool whiteOpening = useStory && storyContentBridgeWhite(story.state.nodeId);
            if (whiteOpening && !waitForPresentation()) continue;
            audioShutdown();
            closeDisplay();
            if (!whiteOpening) {
                gfxExit();
                gfxInitDefault();
                blankFramebuffers();
            }
            const char *localizedPath = localizedVideoPath(videoPath, (MenuLanguage)language);
            const VideoResult result = whiteOpening ? videoPlayWhite(localizedPath) : videoPlayIntro(localizedPath);
            markStoryVideo(localizedPath, result);
            if (result == VIDEO_EXIT) break;
            if (result == VIDEO_ERROR) { error = videoLastError(); break; }
#ifdef __3DS__
            timing.start = !useStory || whiteOpening ? videoStats()->endedTick : 0;
#endif
            if (!whiteOpening) {
                gfxExit();
                gfxInitDefault();
                blankFramebuffers();
            }
            if (!openDisplay(!whiteOpening)) {
                error = "No se pudo volver del opening."; break;
            }
#ifdef __3DS__
            timing.display = svcGetSystemTick();
#endif
            if ((continuation && !storyContentBeginBank(storyContentBankForNode(continuation))) ||
                !prepareGameView(true)) {
                error = "No se pudo abrir el bloque del guion."; break;
            }
#ifdef __3DS__
            timing.bank = svcGetSystemTick();
#endif
            if (!audioInit(NULL)) { error = audioStatus(); break; }
            audioStop();
            if (useStory) {
                if (!(continuation ? storyResumeAfterVideo(&story, continuation) : storyFinishVideo(&story)) ||
                    !settleStoryBanks(&story, continuation != 0)) {
                    error = "Estado de video invalido."; break;
                }
            } else {
                if (!prologueFinishOpening(&game) || !storyInit(&story, (MenuLanguage)language)) {
                    error = "No se pudo comenzar el hospital."; break;
                }
                useStory = true;
                storySetPresentationGuard(&story, true);
            }
            storySetHistory(&story, &history);
            if (!storyHistoryCurrent(&story)) { error = "No se pudo recuperar el historial del bloque."; break; }
            storySetTextSpeed(&story, settings.textSpeed);
            const StorySnapshot initialScene = storySnapshot(&story);
            if (!initialScene.text || !storyViewPrepareBlack(&initialScene)) {
                error = "No se pudieron preparar los recursos del bloque."; break;
            }
            if (!dispatchStoryAudio(&story)) { error = audioStatus(); break; }
            storyContentEndBank(true);
            markStoryTitleCards();
#ifdef __3DS__
            timing.prepared = svcGetSystemTick();
#endif
            prologueContentUnload();
            memset(&game, 0, sizeof game);
            opening = false;
            videoPath = PROLOGUE_OPENING_PATH;
            previous = svcGetSystemTick();
            continue;
        }
        hidScanInput();
        const u32 down = hidKeysDown();
        const u32 held = hidKeysHeld();
        const uint32_t input = menuInput(down);
        touchPosition touch = {0};
        if ((held | down) & KEY_TOUCH) hidTouchRead(&touch);
        const bool pauseTouchHit = (down & KEY_TOUCH) &&
            touch.px >= 12 && touch.px <= 138 && touch.py >= 195 && touch.py <= 225;
        performanceStage(PERFORMANCE_WAIT);
        if (!C3D_FrameBegin(C3D_FRAME_SYNCDRAW)) continue;
        performanceStage(PERFORMANCE_UPDATE);
        reportVisibleGpuTime();
        updateSlotTextures();
        const u64 now = svcGetSystemTick();
        float elapsed = elapsedForFrame(now,previous);
        if (now < previous) performanceEvent(PERFORMANCE_EVENT_CLOCK);
        previous = now;
        if (changedScene) elapsed = 0;
        if (loadReveal > 0) loadReveal = fmaxf(0, loadReveal - elapsed);

        const bool inputReady = inGame && !changedScene && loadReveal == 0 &&
                                (!useStory || !storyTimePassActive(&story));
        const bool pauseTouchReleased = gameMenuTouchStep(&gameMenuTouch,
            inputReady && !gameMenuOpen, (held & KEY_TOUCH) != 0, touch.px, touch.py);

        if (inGame && !changedScene) {
            prologueSetTextSpeed(&game, settings.textSpeed);
            storySetTextSpeed(&story, settings.textSpeed);
            const bool pauseRequested = !gameMenuOpen && inputReady &&
                (pauseTouchReleased || (input & (MENU_INPUT_B | MENU_INPUT_START)));
            const bool gameInput = !gameMenuOpen && inputReady && !pauseRequested;
            playedSeconds += elapsed;
            // El menú se queda con los botones... detrás sigue todo vivito, wiiiii.
            const bool advance = gameInput &&
                    ((input & MENU_INPUT_A) || ((down & KEY_TOUCH) && !pauseTouchHit));
            if (useStory) {
                if (gameInput) {
                    if (input & MENU_INPUT_UP) storySelect(&story, -1);
                    if (input & MENU_INPUT_DOWN) storySelect(&story, 1);
                }
                if (!stepStoryForFrame(&story, elapsed, advance) || !dispatchStoryAudio(&story))
                    error = "No se pudo ejecutar una orden de la historia.";
                uint32_t video = 0;
                opening = storyTakeVideo(&story, &video);
                if (opening) {
                    videoPath = storyResourcePath(video);
                    if (!videoPath) { opening = false; error = "Falta el video de la escena."; }
                }
            } else {
                if (!prologueStep(&game, elapsed, advance) || !dispatchAudio(&game))
                    error = "No se pudo ejecutar una orden del prologo.";
                opening = prologueTakeOpening(&game);
                if (opening) videoPath = PROLOGUE_OPENING_PATH;
            }
            const bool timePass = useStory && storyTimePassActive(&story);
            if (opening || timePass) {
                gameMenuOpen = false;
                gameMenuTouch.armed = false;
            }
            else if (pauseRequested) {
                menuInitPause(&menu, (MenuLanguage)language, present);
                gameMenuTouch.armed = false;
                menuSetSettings(&menu, &settings);
                updateMenuSlots(&menu);
                notice[0] = 0;
                gameMenuOpen = true;
            }
            if (useStory && !timePass && storySnapshot(&story).finished && !gameMenuOpen) {
                menuInitPause(&menu, (MenuLanguage)language, present);
                menuSetSettings(&menu, &settings);
                updateMenuSlots(&menu);
                menu.popup = MENU_POPUP_MAIN;
                menu.phase = MENU_LOAD_COVER;
                gameMenuOpen = true;
            }
        }
        if ((!inGame || gameMenuOpen) && !changedScene) {
            const bool saving = saveInFlight || queuedSaveSlot >= 0 || saveCompleted;
            // El dedo puede seguir ahí... pero no pulsamos nada hasta que todo aparezca.
            menuTouch(&menu, !saving && (held & KEY_TOUCH) != 0,
                      loadReveal > 0 || saving ? 320u : touch.px, loadReveal > 0 || saving ? 240u : touch.py);
            const uint32_t menuHeld = menuHeldInput(held);
            menuStep(&menu, elapsed, loadReveal > 0 || saving ? 0 : input | menuHeld);
            const MenuAction action = saving ? (MenuAction){MENU_ACTION_NONE, -1, menu.language} : menuTakeAction(&menu);
            if (action.type == MENU_ACTION_JUKEBOX_PLAY && !inGame) {
                const ExtrasEntry *track = action.slot >= 0 ?
                    extrasContentEntry(EXTRAS_JUKEBOX, (unsigned)action.slot) : NULL;
                if (track && extrasContentUnlocked(EXTRAS_JUKEBOX, (unsigned)action.slot) &&
                    audioMusicPlay(track->path, true, .2f)) {
                    titleTrack = action.slot;
                    markMusicPath(track->path);
                    menuSetExtrasPlaying(&menu, titleTrack);
                    notice[0] = 0;
                    if (!rememberMenuMusic(titleTrack))
                        snprintf(notice, sizeof notice, "%s", menuText(menu.language, MENU_TEXT_SETTINGS_ERROR));
                } else snprintf(notice, sizeof notice, "%s", menuText(menu.language, MENU_TEXT_MEDIA_ERROR));
            } else if (action.type == MENU_ACTION_JUKEBOX_STOP && !inGame) {
                audioMusicFade(0, .25f, true);
                titleTrack = -1;
                menuSetExtrasPlaying(&menu, -1);
                if (!rememberMenuMusic(-1))
                    snprintf(notice, sizeof notice, "%s", menuText(menu.language, MENU_TEXT_SETTINGS_ERROR));
            } else if (action.type == MENU_ACTION_CINEMA_PLAY && !inGame) {
                if (action.slot >= 0 && extrasContentUnlocked(EXTRAS_CINEMA, (unsigned)action.slot))
                    pendingAction = action;
            } else if (action.type == MENU_ACTION_SETTINGS || (action.type == MENU_ACTION_LANGUAGE && !inGame)) {
                settings = menu.settings;
                if (action.type != MENU_ACTION_LANGUAGE) settings.language = language;
                language = settings.language;
                menuSetSettings(&menu, &settings);
                audioSetUserVolumes((float)settings.musicVolume / 100, (float)settings.sfxVolume / 100);
                prologueSetTextSpeed(&game, settings.textSpeed);
                storySetTextSpeed(&story, settings.textSpeed);
                settingsDirty = true;
                settingsSaveDelay = .4f;
                notice[0] = 0;
            } else if (action.type == MENU_ACTION_LANGUAGE) {
                menuSetSettings(&menu, &settings);
            } else if (action.type == MENU_ACTION_CONTINUE) {
                gameMenuOpen = false;
                notice[0] = 0;
            } else if (action.type == MENU_ACTION_RETURN_TITLE) {
                pendingAction = action;
            } else if (action.type == MENU_ACTION_SAVE_SLOT) {
                uint64_t creationOrder = 0;
                const bool prepared = action.slot >= 0 && action.slot < SAVE_SLOT_COUNT &&
                    saveCreationOrder((unsigned)action.slot, &creationOrder) &&
                    (useStory ? prepareStoryProgress(&story, playedSeconds, &queuedSave) :
                     prepareProgress(&game, playedSeconds, &queuedSave));
                if (prepared) {
                    queuedSave.creationOrder = creationOrder;
                    queuedSaveSlot = action.slot;
                    snprintf(notice, sizeof notice, "%s", menu.language == MENU_ES ? "Guardando..." : "Saving...");
                }
                else {
                    menuSaveResult(&menu, false);
                    snprintf(notice, sizeof(notice), "%s", menuText(menu.language, MENU_TEXT_SAVE_ERROR));
                }
            } else if (action.type == MENU_ACTION_DELETE_SLOT) {
                const bool deleted = action.slot >= 0 && action.slot < SAVE_SLOT_COUNT &&
                    saveDelete((unsigned)action.slot);
                snprintf(notice, sizeof(notice), "%s",
                         deleted ? "" : menuText(menu.language, MENU_TEXT_DELETE_ERROR));
                if (deleted) {
                    memset(&slots[action.slot], 0, sizeof slots[action.slot]);
                    present[action.slot] = false;
                    dirtySlotTextures[action.slot] = true;
                } else refreshSlots();
                updateMenuSlots(&menu);
            } else if (action.type == MENU_ACTION_START_GAME || action.type == MENU_ACTION_LOAD_SLOT) {
                pendingAction = action;
            }
        }
        const bool extrasOpen = !inGame && menu.page == MENU_EXTRAS;
        if (extrasOpen && !extrasWasOpen) {
            menuSetExtrasPlaying(&menu, titleTrack);
            if (extrasProgressReady && extrasProgressDirty()) extrasFlushPending = true;
        }
        extrasWasOpen = extrasOpen;
        performanceStage(PERFORMANCE_UI);
        MenuSnapshot menuState = menuSnapshot(&menu);
        menuState.titleCards = titleCards;
        if (!menuViewPrepareExtras(&menuState))
            snprintf(notice, sizeof notice, "%s", menuText(menu.language, MENU_TEXT_MEDIA_ERROR));
        if (!menuViewPrepareHistory(&menuState, &history))
            snprintf(notice, sizeof notice, "%s", menuText(menu.language, MENU_TEXT_MEDIA_ERROR));
        if (inGame && useStory && story.state.finished && menu.phase == MENU_LOAD_COVER)
            menuState.popupOpacity = 0;
        performanceStage(PERFORMANCE_AUDIO);
        const bool covered = pendingAction.type != MENU_ACTION_NONE;
        const float gain = covered ? 0 : loadReveal > 0 ? 1 - loadReveal / MENU_LOAD_FADE_SECONDS :
                           (!inGame || gameMenuOpen) ? menuState.musicGain : 1;
        audioSetTransitionGain(inGame && useStory && story.state.decision ? gain * .5f : gain);
        audioTick(elapsed);
        if (!inGame && titleTrack >= 0) {
            AudioSnapshot playback;
            if (audioGetSnapshot(&playback) && !playback.music.playing) {
                titleTrack = -1;
                menuSetExtrasPlaying(&menu, -1);
                menuState.extras.playingTrack = -1;
                snprintf(notice, sizeof notice, "%s", menuText(menu.language, MENU_TEXT_MEDIA_ERROR));
            }
        }
        performanceStage(PERFORMANCE_SCENE);
        PrologueSnapshot scene = prologueSnapshot(&game);
        StorySnapshot storyScene = storySnapshot(&story);
        scene.menuPressed = storyScene.menuPressed = gameMenuTouch.armed;
        if (inGame && !covered && (!(useStory ? storyScene.text : scene.text) ||
            !prepareGameView(useStory) || (useStory && !storyViewPrepare(&storyScene))))
            error = "No se pudieron preparar los recursos de la escena.";
        const float slider = osGet3DSliderState();
        const float stereo = isfinite(slider) && slider > 0 ? fminf(slider, 1) : 0;
        traceContext.mode = !inGame ? 0 : useStory ? 2 : 1;
        traceContext.view = inGame && !gameMenuOpen ? 7 : (uint8_t)menuState.page;
        traceContext.node = !inGame ? 0 : useStory ? story.state.nodeId : game.state.commandId;
        traceContext.bank = inGame && useStory ? (uint32_t)storyContentActiveBank() : 0;
        traceContext.phase = (uint8_t)menuState.phase;
        traceContext.popup = (uint8_t)menuState.popup;
        traceContext.historyRevision = menuState.historyRevision;
        traceContext.dragging = menuState.historyDragging;
        traceContext.covered = covered;
        traceContext.transitioning = loadReveal > 0 || ((!inGame || gameMenuOpen) &&
            menuState.phase != MENU_IDLE && menuState.phase != MENU_POPUP_IDLE);
        traceContext.stereo = stereo;
        performanceContext(&traceContext);
        // Los puntitos (dots) aplanan la escena antes del panel... las letras quedan detrás del menú y el mundo sigue moviéndose.
        const float sceneStereo = stereo * (gameMenuOpen ? 1 - menuState.dotsTop : 1);
        // Dejamos el modo 3D disponible... con el deslizador en cero sólo dibujamos un ojo.
        gfxSet3D(true);
        const bool historyCover = inGame && gameMenuOpen && menuState.page == MENU_HISTORY;
        const bool bottomCover = historyCover || (inGame && gameMenuOpen &&
            (menuState.page == MENU_SAVE || menuState.page == MENU_LOAD || menuState.page == MENU_OPTIONS) &&
            menuState.panelOpacity + menuState.popupOpacity >= 1.0f);
        performanceStage(PERFORMANCE_DRAW);
        rendererFrameBegin();
        C3D_RenderTargetClear(top, C3D_CLEAR_COLOR, 0x000000ffu, 0);
        rendererBeginScreen(top, 400, 240);
        bool ok = inGame && !covered && !historyCover ? (useStory ? storyViewTop(&storyScene, sceneStereo) : prologueViewTop(&scene, sceneStereo)) : true;
        if (!covered && (!inGame || gameMenuOpen)) ok = menuViewTop(&menuState, slots, stereo, notice) && ok;
        if (covered) ok = menuViewCurtain(400, 1) && ok;
        if (inGame && loadReveal > 0) ok = menuViewCurtain(400, loadReveal / MENU_LOAD_FADE_SECONDS) && ok;
        if (stereo > 0) {
            C3D_RenderTargetClear(right, C3D_CLEAR_COLOR, 0x000000ffu, 0);
            rendererBeginScreen(right, 400, 240);
            if (inGame && !covered && !historyCover) ok = (useStory ? storyViewTop(&storyScene, -sceneStereo) : prologueViewTop(&scene, -sceneStereo)) && ok;
            if (!covered && (!inGame || gameMenuOpen)) ok = menuViewTop(&menuState, slots, -stereo, notice) && ok;
            if (covered) ok = menuViewCurtain(400, 1) && ok;
            if (inGame && loadReveal > 0) ok = menuViewCurtain(400, loadReveal / MENU_LOAD_FADE_SECONDS) && ok;
        }
        C3D_RenderTargetClear(bottom, C3D_CLEAR_COLOR, 0x000000ffu, 0);
        rendererBeginScreen(bottom, 320, 240);
        if (covered) ok = menuViewCurtain(320, 1) && ok;
        else if (inGame) {
            if (!bottomCover)
                ok = (useStory ? storyViewBottom(&storyScene, (MenuLanguage)language) : prologueViewBottom(&scene, (MenuLanguage)language)) && ok;
            if (gameMenuOpen) ok = menuViewGameBottom(&menuState,
                playedSeconds < UINT32_MAX ? (uint32_t)playedSeconds : UINT32_MAX,
                useStory ? storySceneName(&story, (MenuLanguage)language) : menuText((MenuLanguage)language, MENU_TEXT_PROLOGUE_SCENE),
                useStory ? storyMusicName(&story, (MenuLanguage)language) : musicName(&game, (MenuLanguage)language)) && ok;
            if (loadReveal > 0) ok = menuViewCurtain(320, loadReveal / MENU_LOAD_FADE_SECONDS) && ok;
        } else ok = menuViewBottom(&menuState, notice) && ok;
        rendererFlush();
        visibleGpuSubmit = svcGetSystemTick();
        visibleGpuFrame = performanceGpuSubmit();
        C3D_FrameEnd(GX_CMDLIST_FLUSH);
        visibleGpuPending = true;
        if (ok && inGame && useStory && !covered && storyPresentationPending(&story) &&
            waitForPresentation()) storyPresented(&story);
        performanceStage(PERFORMANCE_PROGRESS);
        if (!ok && !error) error = "Se excedio el limite de dibujo o texto.";
        if (error) break;
        if (inGame && !covered && !historyCover && loadReveal == 0) {
            if (useStory) {
                uint32_t shown[2 * (STORY_SPRITE_COUNT + 1)];
                const unsigned count = storyViewShownResources(shown, sizeof shown / sizeof shown[0]);
                for (unsigned i = 0; i < count; ++i)
                    markExtrasContent(EXTRAS_GALLERY, extrasGalleryIndexForPath(storyResourcePath(shown[i])));
            } else if (scene.background == PROLOGUE_BG_IWANAKO && scene.whiteOpacity < 1 &&
                       scene.blackOpacity < 1 && scene.backUpperWhite < 1 && scene.backUpperBlack < 1 &&
                       scene.passoutProgress < 1) {
                markExtrasContent(EXTRAS_GALLERY, extrasGalleryIndexForPath(PROLOGUE_IWANAKO_PATH));
            }
        }
        if (!saveInFlight && queuedSaveSlot < 0 && !flushExtrasProgress())
            snprintf(notice, sizeof notice, "%s", menuText(menu.language, MENU_TEXT_UNLOCKS_ERROR));
#ifdef __3DS__
        if (timing.start && useStory && !covered) {
            const StoryBank bank = storyContentActiveBank();
            if ((bank == STORY_BANK_DOCTOR && storyScene.centered && storyScene.visibleGlyphs) ||
                (bank == STORY_BANK_ACT1 && storyScene.background.current.resource && storyScene.cover[0][1][1] < 1))
                recordOpeningTiming(&timing, bank);
        }
#endif
        if (queuedSaveSlot >= 0 && !saveInFlight) {
            performanceStage(PERFORMANCE_CAPTURE);
            // La cola de la miniatura sustituye el tiempo de la cola visible en Citro3D... que no se cuele en esa medición.
            visibleGpuPending = false;
            invisibleGpuReason = PERFORMANCE_GPU_CAPTURE;
            // La fotito es sólo de arriba, en 2D y sin menú... que no se cuele el ojo 3D xd.
            queuedSave.hasCapture = topCaptureInit() &&
                (useStory ? topCaptureStory(&storyScene, queuedSave.capture) : topCapture(&scene, queuedSave.capture));
            const unsigned slot = (unsigned)queuedSaveSlot;
            performanceStage(PERFORMANCE_SAVE);
            // Le damos su propia copia... que el juego siga respirando mientras guarda.
            saveInFlight = queuedSave.hasCapture && saveWorkerStart(&saveWorker, slot, &queuedSave);
            queuedSaveSlot = -1;
            if (!saveInFlight) {
                menuSaveResult(&menu, false);
                snprintf(notice, sizeof notice, "%s", menuText(menu.language, MENU_TEXT_SAVE_ERROR));
            }
        }
        // El arrastre cambia el audio al instante... la SD se escribe una sola vez al soltar y reposar un ratito xd.
        performanceStage(PERFORMANCE_SETTINGS);
        if (!saveInFlight && settingsDirty && settingsSaveDelay >= 0 && !(held & KEY_TOUCH)) {
            settingsSaveDelay -= elapsed;
            if (settingsSaveDelay <= 0) {
                settingsDirty = !settingsWrite(&settings);
                settingsSaveDelay = -1;
                if (settingsDirty)
                    snprintf(notice, sizeof notice, "%s", menuText(menu.language, MENU_TEXT_SETTINGS_ERROR));
            }
        }
        performanceEnd();
    }

cleanup:
    aptUnhook(&performanceHook);
    performanceEnd();
    while (!saveWorkerShutdown(&saveWorker)) audioService();
    saveInFlight = false;
    if (extrasProgressReady && extrasProgressDirty()) extrasProgressFlush();
    if (settingsDirty) settingsWrite(&settings);
    audioShutdown();
    closeDisplay();
    storyContentUnloadRoutes();
    prologueContentUnload();
    if (romfsReady) (void)performanceWrite("sdmc:/3ds/KatawaShoujo3DSPort/rendimiento_" KS_PERFIL ".txt",
        KS_VERSION_TEXTO " / CIA " KS_VERSION_TECNICA,perfilNombre(),
        profile.modeloValido ? (profile.esNew ? "NEW" : "OLD") : "?");
    if (romfsReady) romfsExit();
    if (error) errorScreen(error, false);
    gfxExit();
    return error ? 1 : 0;
}


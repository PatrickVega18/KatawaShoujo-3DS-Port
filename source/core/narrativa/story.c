#include "story.h"
#include "content/story.h"
#include "core/settings.h"
#include "time_warp.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static float clamp01(float n) { return n < 0 ? 0 : n > 1 ? 1 : n; }
static float lerp(float a, float b, float p) { return a + (b - a) * p; }
static unsigned visualKind(uint32_t action) { return action & STORY_VISUAL_ACTION_MASK; }
static float visualProgress(uint32_t action, float progress) {
    const float p = clamp01(progress);
    if (p == 0 || p == 1) return p;
    switch ((action >> STORY_CURVE_SHIFT) & 255u) {
        case STORY_CURVE_EASE: return .5f - .5f * cosf(3.14159265359f * p);
        case STORY_CURVE_EASE_IN: return sinf(1.57079632679f * p);
        case STORY_CURVE_EASE_OUT: return 1 - cosf(1.57079632679f * p);
        case STORY_CURVE_ACDC: return acdcWarp(p);
        default: return p;
    }
}
static float tweenValue(const StoryTween *t) {
    return lerp(t->from, t->target, t->duration > 0 ? clamp01(t->elapsed / t->duration) : 1);
}
static void tweenStart(StoryTween *t, float target, float seconds) {
    t->from = tweenValue(t); t->target = target; t->duration = seconds; t->elapsed = 0;
}
static void tweenTick(StoryTween *t, float seconds) {
    t->elapsed = fminf(t->duration, t->elapsed + seconds);
}
static bool tweenBusy(const StoryTween *t) { return t->elapsed < t->duration; }

static float cropFadeSeconds(const StoryLayerState *s) {
    return visualKind(s->action) == STORY_VISUAL_CROP ? (float)(s->action >> STORY_LAYER_CROP_FADE_SHIFT)*.001f : 0;
}
static bool cropFadeBusy(const StoryLayerState *s) { return s->nextClock < cropFadeSeconds(s); }

static void layerFinish(StoryLayerState *s) {
    if (visualKind(s->action) == STORY_VISUAL_SWITCH || cropFadeSeconds(s)>0) s->clock = s->nextClock;
    s->current = s->target;
    memset(&s->next, 0, sizeof s->next);
    s->nextClock = 0;
    s->elapsed = s->duration;
    s->action &= STORY_LAYER_TARGET_CROP;
    s->blocking = 0;
}

static void layerTick(StoryLayerState *s, float seconds) {
    if (s->current.resource) s->clock += seconds;
    if (s->next.resource) s->nextClock += seconds;
    if (!visualKind(s->action)) return;
    s->elapsed = fminf(s->duration, s->elapsed + seconds);
    const float raw = s->duration > 0 ? clamp01(s->elapsed / s->duration) : 1;
    const float p = visualProgress(s->action, raw);
    const unsigned kind = visualKind(s->action);
    const float fadeSeconds=cropFadeSeconds(s);
    if (fadeSeconds>0) {
        const float fade=clamp01(s->nextClock/fadeSeconds);
        s->current.opacity=s->from.opacity*(1-fade);
        if (fade>=1) s->current.resource=0;
        s->next=s->target;
        s->next.x=lerp(s->from.x,s->target.x,p); s->next.y=lerp(s->from.y,s->target.y,p);
        s->next.width=lerp(s->from.width,s->target.width,p); s->next.height=lerp(s->from.height,s->target.height,p);
        s->next.opacity*=fade;
    } else if (kind == STORY_VISUAL_SWITCH) {
        s->current = s->from;
        s->current.opacity *= 1 - p;
        s->next = s->target;
        s->next.opacity *= p;
    } else {
        s->current = s->target;
        s->current.x = lerp(s->from.x, s->target.x, p);
        s->current.y = lerp(s->from.y, s->target.y, p);
        s->current.width = lerp(s->from.width, s->target.width, p);
        s->current.height = lerp(s->from.height, s->target.height, p);
        s->current.opacity = lerp(s->from.opacity, s->target.opacity, p);
        if ((kind == STORY_VISUAL_SHAKE_Y || kind == STORY_VISUAL_SHAKE_X || kind == STORY_VISUAL_BOUNCE_Y) && raw < 1) {
            /* Los dos efectos terminan en la base... para saltar al final no necesitamos ciclos ni velocidad. */
            float offset;
            if (kind == STORY_VISUAL_BOUNCE_Y) offset = 4*p*(1-p)*s->next.x;
            else {
                const float phase = fmodf(raw * s->next.y, 1);
                offset = (1 - fabsf(4 * phase - 2)) * s->next.x;
            }
            if (kind == STORY_VISUAL_SHAKE_X) s->current.x -= offset;
            else s->current.y += offset;
        }
    }
    if (raw >= 1 && !cropFadeBusy(s)) layerFinish(s);
}

/* Acabamos sólo el fundido... al guardar, el paneo libre conserva su origen y su reloj. */
static void cropFinishFade(StoryLayerState *s) {
    if (cropFadeSeconds(s)<=0) return;
    s->current=s->next; s->current.opacity=s->target.opacity; s->clock=s->nextClock;
    memset(&s->next,0,sizeof s->next); s->nextClock=0;
    s->action=(s->action & UINT32_C(0xffff)) | STORY_LAYER_FROM_CROP | STORY_LAYER_TARGET_CROP;
    s->from.opacity=s->target.opacity;
}

static void layerStart(StoryLayerState *s, const StoryVisual *v, bool background) {
    const unsigned kind = visualKind(v->action);
    if (kind == STORY_VISUAL_NONE) return;
    if (v->flags & STORY_VISUAL_ORDER_SET) s->order = (v->flags >> STORY_VISUAL_ORDER_SHIFT) & 255u;
    if (kind == STORY_VISUAL_ORDER) return;
    /* Esta orden cambia la animación de su capa... no la de otra fila ni la de otra capa. */
    if (visualKind(s->action) == STORY_VISUAL_SWITCH) layerFinish(s);
    else if (cropFadeSeconds(s)>0) cropFinishFade(s);
    if (kind == STORY_VISUAL_ZOOM && !s->current.resource && !v->resource) return;
    const bool cropped = (s->action & STORY_LAYER_TARGET_CROP) != 0;
    const unsigned fadeMs=kind==STORY_VISUAL_CROP ? v->flags >> STORY_VISUAL_CROP_FADE_SHIFT : 0;
    const bool replacement = v->resource && v->resource != s->current.resource;
    const bool restart = replacement || (s->current.opacity <= 0 && kind != STORY_VISUAL_FADE_OUT &&
        kind != STORY_VISUAL_MOVE_FADE_OUT && kind != STORY_VISUAL_MOVE && kind != STORY_VISUAL_MOVE_FORCE);
    s->from = s->current;
    s->target = s->current;
    if (v->resource) s->target.resource = v->resource;
    if (v->flags & STORY_VISUAL_SIZE) { s->target.width = v->width; s->target.height = v->height; }
    if (v->flags & STORY_VISUAL_POSITION) {
        s->target.x = v->x; s->target.y = v->y;
    }
    s->action = v->action | (cropped ? STORY_LAYER_FROM_CROP : 0u);
    if (cropped && !replacement && kind != STORY_VISUAL_ZOOM && kind != STORY_VISUAL_VISIBLE)
        s->action |= STORY_LAYER_TARGET_CROP;
    s->blocking = kind != STORY_VISUAL_MOVE && !(background && (kind == STORY_VISUAL_ZOOM || kind == STORY_VISUAL_CROP));
    s->elapsed = 0; s->duration = v->seconds;
    if (restart && kind != STORY_VISUAL_SWITCH && !fadeMs) s->clock = 0;
    s->nextClock = kind == STORY_VISUAL_SWITCH && !restart ? s->clock : 0;
    switch (kind) {
        case STORY_VISUAL_VISIBLE:
            s->target.opacity = 1; s->duration = 0; break;
        case STORY_VISUAL_FADE_IN:
            s->from = s->target; s->from.opacity = 0; s->target.opacity = 1; break;
        case STORY_VISUAL_FADE_OUT:
            s->target = s->current; s->target.opacity = 0; break;
        case STORY_VISUAL_SWITCH:
            s->target.opacity = 1; break;
        case STORY_VISUAL_MOVE: case STORY_VISUAL_MOVE_FORCE:
            if (v->resource && (restart || s->current.opacity <= 0)) { s->target.opacity = 1; s->clock = 0; }
            s->from = s->target;
            s->target.x = v->toX; s->target.y = v->toY;
            if (s->duration) layerTick(s, 0);
            break;
        case STORY_VISUAL_MOVE_FADE_IN:
            s->from = s->target; s->from.x = v->x; s->from.y = v->y; s->from.opacity = 0;
            s->target.x = v->toX; s->target.y = v->toY; s->target.opacity = 1; break;
        case STORY_VISUAL_MOVE_FADE_OUT:
            s->target = s->current; s->target.x = v->toX; s->target.y = v->toY;
            s->target.opacity = 0; break;
        case STORY_VISUAL_ZOOM:
            if (!s->current.resource) {
                s->from = s->target;
                s->from.opacity = s->target.opacity = 1;
                s->from.width = v->toWidth;
                s->from.height = v->toHeight;
            }
            if (v->flags & STORY_VISUAL_SIZE) { s->from.width = v->width; s->from.height = v->height; }
            if (v->flags & STORY_VISUAL_POSITION) { s->from.x = v->x; s->from.y = v->y; }
            if (v->flags & STORY_VISUAL_TO_POSITION) { s->target.x = v->toX; s->target.y = v->toY; }
            s->target.width = v->toWidth; s->target.height = v->toHeight;
            if (s->duration) layerTick(s, 0);
            break;
        case STORY_VISUAL_CROP:
            s->action |= STORY_LAYER_TARGET_CROP | (fadeMs ? (fadeMs<<STORY_LAYER_CROP_FADE_SHIFT) : STORY_LAYER_FROM_CROP);
            s->from = s->target;
            s->from.x = v->x; s->from.y = v->y;
            s->from.width = v->width; s->from.height = v->height;
            s->from.opacity = fadeMs ? s->current.opacity : 1;
            s->target.opacity = 1;
            s->target.x = v->toX; s->target.y = v->toY;
            s->target.width = v->toWidth; s->target.height = v->toHeight;
            if (s->duration || fadeMs) layerTick(s, 0);
            break;
        case STORY_VISUAL_SHAKE_Y: case STORY_VISUAL_SHAKE_X: case STORY_VISUAL_BOUNCE_Y:
            if (v->resource) s->target.opacity = 1;
            s->from = s->target;
            /* Acá van los parámetros del efecto... no estamos usando una segunda textura escondida por ahí. */
            memset(&s->next, 0, sizeof s->next);
            s->next.x = v->toWidth; s->next.y = v->toHeight; break;
        default: break;
    }
    if (!s->duration && !fadeMs) layerFinish(s);
    else if (kind == STORY_VISUAL_SWITCH) layerTick(s, 0);
}

static bool queueAudio(Story *g, StoryAudioType type, uint32_t resource,
                       float seconds, float volume, bool loop) {
    if (g->audioCount >= STORY_AUDIO_COUNT) return false;
    StoryAudio *a = &g->audio[(g->audioRead + g->audioCount) % STORY_AUDIO_COUNT];
    a->type = type; a->resource = resource; a->seconds = seconds;
    a->volume = volume; a->loop = loop;
    ++g->audioCount;
    return true;
}

static bool music(Story *g, const StoryMusic *m, bool sound) {
    StoryState *s = &g->state;
    const unsigned action = m->action & STORY_AUDIO_ACTION_MASK;
    const bool ambient = (m->action & STORY_AUDIO_AMBIENT) != 0;
    uint32_t *resource = ambient ? &s->ambientId : sound ? &s->sfxId : &s->musicId;
    uint32_t *loop = ambient ? &s->ambientLoop : &s->sfxLoop;
    float *volume = ambient ? &s->ambientVolume : sound ? &s->sfxVolume : &s->musicVolume;
    const float desiredVolume = m->action & STORY_AUDIO_PRESERVE_VOLUME ? *volume : m->volume;
    if (!action) return true;
    if ((action == STORY_AUDIO_PLAY_IF_CHANGED || action == STORY_AUDIO_FADE_IN_IF_CHANGED) &&
        m->resource && m->resource == *resource) return true;
    if (action == STORY_AUDIO_FADE_OUT || action == STORY_AUDIO_STOP) {
        if (!queueAudio(g, ambient ? STORY_AUDIO_AMBIENT_STOP : sound ? STORY_AUDIO_STOP_SOUND : STORY_AUDIO_STOP_MUSIC,
                        *resource, m->seconds, 0, false)) return false;
        if (sound || ambient) *loop = 0;
        return true;
    }
    if (action == STORY_AUDIO_VOLUME) {
        *volume = m->volume;
        if (!queueAudio(g, ambient ? STORY_AUDIO_AMBIENT_VOLUME : sound ? STORY_AUDIO_SOUND_VOLUME : STORY_AUDIO_MUSIC_VOLUME,
                        *resource, m->seconds, m->volume, false)) return false;
        return true;
    }
    if (m->resource) *resource = m->resource;
    if (sound || ambient) *loop = action == STORY_AUDIO_LOOP;
    *volume = desiredVolume;
    return queueAudio(g, ambient ? STORY_AUDIO_AMBIENT_PLAY : sound ? STORY_AUDIO_SOUND : STORY_AUDIO_MUSIC, *resource,
                      action == STORY_AUDIO_FADE_IN || action == STORY_AUDIO_FADE_IN_IF_CHANGED || action == STORY_AUDIO_LOOP ? m->seconds : 0,
                      desiredVolume, action == STORY_AUDIO_LOOP || (!sound && !ambient));
}

static bool visualBusy(const StoryState *s) {
    if ((s->background.blocking && s->background.action) || cropFadeBusy(&s->background)) return true;
    for (unsigned i = 0; i < STORY_SPRITE_COUNT; ++i)
        if ((s->sprites[i].blocking && s->sprites[i].action) || cropFadeBusy(&s->sprites[i])) return true;
    return false;
}

static bool eventBusy(const StoryState *s) {
    if (s->eventTime > 0 || s->sfxWait > 0) return true;
    for (unsigned screen = 0; screen < 2; ++screen)
        for (unsigned plane = 0; plane < 2; ++plane)
            for (unsigned color = 0; color < 2; ++color)
                if (tweenBusy(&s->covers[screen][plane][color])) return true;
    return tweenBusy(&s->shutters) || tweenBusy(&s->eyes) ||
        tweenBusy(&s->timeFirst) || tweenBusy(&s->timeSecond) || tweenBusy(&s->timeBlack) || tweenBusy(&s->hands);
}

static bool visualEventTime(const StoryNode *n) {
    return n->event.upper == STORY_EFFECT_NVL_IN || n->event.upper == STORY_EFFECT_NVL_OUT ||
        n->event.lower == STORY_EFFECT_NVL_IN || n->event.lower == STORY_EFFECT_NVL_OUT ||
        n->event.upper == STORY_EFFECT_WINDOW_HIDE || n->event.upper == STORY_EFFECT_WINDOW_SHOW ||
        n->event.lower == STORY_EFFECT_WINDOW_HIDE || n->event.lower == STORY_EFFECT_WINDOW_SHOW ||
        (n->event.upper == STORY_EFFECT_CLOSE_EYES && !n->event.seconds &&
         (n->event.lower == STORY_EFFECT_BLACK_IN || n->event.lower == STORY_EFFECT_BACK_BLACK_IN));
}

static bool transitionBusy(const StoryState *s, const StoryNode *n) {
    if (visualBusy(s) || (s->eventTime > 0 && visualEventTime(n))) return true;
    for (unsigned screen = 0; screen < 2; ++screen)
        for (unsigned plane = 0; plane < 2; ++plane)
            for (unsigned color = 0; color < 2; ++color)
                if (tweenBusy(&s->covers[screen][plane][color])) return true;
    return tweenBusy(&s->shutters) || tweenBusy(&s->eyes) || tweenBusy(&s->hands);
}

/* A termina la transición... las animaciones libres y las esperas del guion siguen intactas. */
static void finishTransition(StoryState *s, const StoryNode *n) {
    if (s->background.blocking) layerFinish(&s->background);
    for (unsigned i = 0; i < STORY_SPRITE_COUNT; ++i)
        if (s->sprites[i].blocking) layerFinish(&s->sprites[i]);
    for (unsigned screen = 0; screen < 2; ++screen)
        for (unsigned plane = 0; plane < 2; ++plane)
            for (unsigned color = 0; color < 2; ++color) {
                StoryTween *t = &s->covers[screen][plane][color]; t->elapsed = t->duration;
            }
    s->shutters.elapsed = s->shutters.duration; s->eyes.elapsed = s->eyes.duration;
    s->hands.elapsed = s->hands.duration;
    if (visualEventTime(n)) {
        s->eventTime = 0;
        if (n->event.upper == STORY_EFFECT_NVL_OUT || n->event.lower == STORY_EFFECT_NVL_OUT) {
            s->nvlOpacity = 0; s->nvlClosing = s->nvlCount = s->nvlPage = 0;
        } else if (n->event.upper == STORY_EFFECT_NVL_IN || n->event.lower == STORY_EFFECT_NVL_IN) s->nvlOpacity = 1;
        if (n->event.upper == STORY_EFFECT_WINDOW_HIDE || n->event.lower == STORY_EFFECT_WINDOW_HIDE) s->textboxOpacity = 0;
        else if (n->event.upper == STORY_EFFECT_WINDOW_SHOW || n->event.lower == STORY_EFFECT_WINDOW_SHOW) s->textboxOpacity = 1;
    }
}

static void applyEffect(StoryState *s, unsigned effect, unsigned screen, float seconds) {
    if (effect >= STORY_EFFECT_BLACK_IN && effect <= STORY_EFFECT_BACK_WHITE_OUT) {
        const unsigned index = effect - STORY_EFFECT_BLACK_IN;
        tweenStart(&s->covers[screen][1 - index / 4][(index % 4) / 2],
                   index % 2 == 0 ? 1.0f : 0.0f, seconds);
        return;
    }
    switch (effect) {
        case STORY_EFFECT_NVL_IN:
            s->textMode = 1; s->nvlClosing = 0; s->eventTime = seconds;
            if (!seconds) s->nvlOpacity = 1;
            break;
        case STORY_EFFECT_NVL_OUT:
            s->nvlClosing = 1; s->textMode = 0; s->eventTime = seconds;
            if (!seconds) s->nvlOpacity = 0;
            break;
        case STORY_EFFECT_CENTER_TEXT: s->textMode = 2; break;
        case STORY_EFFECT_MEDICAL: {
            uint32_t clock;
            memcpy(&clock, &s->visualTime, sizeof clock);
            s->medicalNode = s->nodeId; s->saveLock = 1; s->medicalTime = 0;
            s->medicalSeed = s->nodeId ^ clock ^ 0x9e3779b9u; break;
        }
        case STORY_EFFECT_MEDICAL_OUT: s->medicalNode = s->saveLock = 0; break;
        case STORY_EFFECT_PAN_IN:
            s->saveLock = 1; tweenStart(&s->shutters, 1, seconds); break;
        case STORY_EFFECT_PAN_OUT: tweenStart(&s->shutters, 0, seconds); break;
        case STORY_EFFECT_CLOSE_EYES:
            s->saveLock = 1; tweenStart(&s->eyes, 1, seconds); break;
        case STORY_EFFECT_OPEN_EYES: tweenStart(&s->eyes, 0, seconds); break;
        case STORY_EFFECT_TIME_IN:
            s->saveLock = 1;
            tweenStart(&s->covers[1][1][0], 1, seconds * .5f);
            s->timeFirst.from = s->timeFirst.target = 0;
            s->timeSecond.from = s->timeSecond.target = 0;
            tweenStart(&s->timeFirst, 1, seconds * .5f);
            tweenStart(&s->timeSecond, 1, seconds * .5f);
            s->timeSecond.elapsed = -seconds * .5f; break;
        case STORY_EFFECT_TIME_OUT:
            s->saveLock = 1; tweenStart(&s->timeBlack, 1, seconds); break;
        case STORY_EFFECT_WAIT: s->eventTime = seconds; break;
        case STORY_EFFECT_SAVE_UNLOCK:
            s->saveLock = 0;
            /* Abajo nos quedamos en negro hasta tener la escena siguiente... aunque pasemos por condiciones u otro archivo. */
            if (!s->timeBlack.target && !tweenBusy(&s->timeBlack) && !s->covers[1][1][0].target)
                memset(&s->timeBlack, 0, sizeof s->timeBlack);
            break;
        case STORY_EFFECT_HANDS_IN: tweenStart(&s->hands, 1, seconds); break;
        case STORY_EFFECT_HANDS_OUT: tweenStart(&s->hands, 0, seconds); break;
        case STORY_EFFECT_WINDOW_HIDE: case STORY_EFFECT_WINDOW_SHOW:
            s->eventTime = seconds;
            if (!seconds) s->textboxOpacity = effect == STORY_EFFECT_WINDOW_SHOW ? 1.0f : 0.0f;
            break;
        default: break;
    }
}

static uint32_t pageId(const char *name) {
    if (!name || strncmp(name, "bbs", 3)) return 0;
    return (uint32_t)strtoul(name + 3, NULL, 10) + 1;
}

static bool setNode(StoryState *s, uint32_t id) {
    s->entered = 0; s->elapsed = s->textTime = s->inlineWait = 0;
    s->dialogueId = s->visibleGlyphs = s->inlineIndex = s->decision = s->selected = 0;
    s->inlinePaused = 0;
    if (!id) { s->finished = 1; return true; }
    if (!storyContentPendingBank(id) && !storyContentNode(id)) return false;
    s->nodeId = id;
    return true;
}

static bool condition(int32_t left, unsigned comparison, int32_t right) {
    switch (comparison) {
        case 0: return left == right;
        case 1: return left != right;
        case 2: return left < right;
        case 3: return left <= right;
        case 4: return left > right;
        case 5: return left >= right;
        default: return false;
    }
}

static bool variable(StoryState *s, unsigned index, unsigned operation, int32_t value) {
    if (index >= STORY_VARIABLE_COUNT) return false;
    const int64_t result = operation == 1 ? (int64_t)s->variables[index] + value : value;
    if (result < -16777216 || result > 16777216) return false;
    if ((storyContentFlagMask() & (1u << index)) && result != 0 && result != 1) return false;
    s->variables[index] = (int32_t)result;
    return true;
}

static bool recordHistory(Story *g, bool reconcile) {
    if (!g->history || !g->state.entered || !g->state.dialogueId) return true;
    const char *speaker = storyContentSpeaker((MenuLanguage)g->state.language, g->state.dialogueId);
    if (!speaker || !dialogueHistoryValid(g->history)) return false;
    const unsigned parts = !strncmp(speaker, "duo|", 4) ? 2u : 1u;
    DialogueHistoryEntry entries[2];
    for (unsigned i = 0; i < parts; ++i)
        entries[i] = (DialogueHistoryEntry){2, g->state.nodeId, g->state.dialogueId,
            (uint16_t)g->state.language, (uint16_t)(parts == 2 ? i + 1 : 0)};
    bool same = reconcile && g->history->count >= parts;
    for (unsigned i = 0; same && i < parts; ++i) {
        const DialogueHistoryEntry *old = dialogueHistoryAt(g->history, g->history->count - parts + i);
        same = old && old->sceneId == entries[i].sceneId && old->nodeId == entries[i].nodeId &&
            old->textId == entries[i].textId && old->part == entries[i].part;
    }
    if (same) {
        // Cargar en otro idioma cambia el texto actual... no le inventa otro recuerdo a Hisao.
        for (unsigned i = 0; i < parts; ++i)
            g->history->entries[(g->history->first + g->history->count - parts + i) % DIALOGUE_HISTORY_LIMIT].language =
                (uint16_t)g->state.language;
    } else
        for (unsigned i = 0; i < parts; ++i) dialogueHistoryPush(g->history, entries[i]);
    return true;
}

void storySetHistory(Story *g, DialogueHistory *history) {
    if (g) g->history = history;
}

bool storyHistoryCurrent(Story *g) {
    return g && recordHistory(g, true);
}

static bool enter(Story *g, const StoryNode *n) {
    StoryState *s = &g->state;
    s->entered = 1;
    const bool openSetup = n->event.upper == STORY_EFFECT_CLOSE_EYES && !n->event.seconds &&
        (n->event.lower == STORY_EFFECT_BLACK_IN || n->event.lower == STORY_EFFECT_BACK_BLACK_IN);
    unsigned lower = n->event.lower;
    /* Los bancos viejos ponían el negro de los ojos detrás del botón Menú... acá lo acomodamos. */
    if (n->event.upper == STORY_EFFECT_CLOSE_EYES && lower == STORY_EFFECT_BACK_BLACK_IN) lower = STORY_EFFECT_BLACK_IN;
    if (n->event.upper == STORY_EFFECT_OPEN_EYES && lower == STORY_EFFECT_BACK_BLACK_OUT) lower = STORY_EFFECT_BLACK_OUT;
    const bool timeReveal = s->timeBlack.from > 0 && !s->timeBlack.target && !tweenBusy(&s->timeBlack);
    if (timeReveal && (n->event.upper == STORY_EFFECT_OPEN_EYES ||
        (n->background.resource && visualKind(n->background.action) != STORY_VISUAL_NONE &&
         !s->eyes.target && !openSetup))) {
        const StoryResource *background = storyContentResource(n->background.resource);
        if (n->event.upper == STORY_EFFECT_OPEN_EYES ||
            (background && strcmp(background->path, "romfs:/vfx/solid_black.t3x"))) {
            const float seconds = n->event.upper == STORY_EFFECT_OPEN_EYES ? n->event.seconds : n->background.seconds;
            tweenStart(&s->covers[1][1][0], 0, seconds > 0 ? seconds : .2f);
            if (!s->saveLock) memset(&s->timeBlack, 0, sizeof s->timeBlack);
        }
    }
    layerStart(&s->background, &n->background, true);
    for (unsigned i = 0; i < STORY_SPRITE_COUNT; ++i) layerStart(&s->sprites[i], &n->sprites[i], false);
    if (!music(g, &n->music, false) || !music(g, &n->event.sound, true)) return false;
    applyEffect(s, n->event.upper, 0, n->event.seconds);
    if (openSetup) {
        /* La máscara de arriba se prepara de una... abajo sólo esperamos si todavía falta el fundido a negro. */
        const float seconds = tweenValue(&s->covers[1][1][0]) < 1 ? .2f : 0;
        applyEffect(s, STORY_EFFECT_BLACK_IN, 1, seconds);
        s->eventTime = fmaxf(s->eventTime, seconds);
    } else applyEffect(s, lower, 1, n->event.seconds);
    if (n->event.flags & STORY_SFX_WAIT) s->sfxWait = n->event.outSeconds;
    s->dialogueId = storyContentGlyphs((MenuLanguage)s->language, n->text) ? n->text : 0;
    if (n->flags & STORY_TEXT_CENTERED) s->textMode = 2;
    if (n->text && storyContentGlyphs((MenuLanguage)s->language, n->text)) {
        const uint32_t page = pageId(storyContentSpeaker((MenuLanguage)s->language, n->text));
        if (page) {
            if (page != s->nvlPage) s->nvlCount = 0;
            if (s->nvlCount >= STORY_NVL_LINES) return false;
            s->nvlPage = page; s->textMode = 1; s->nvlClosing = 0;
            s->nvlNode[s->nvlCount] = n->text;
            s->nvlVisible[s->nvlCount++] = 0;
        } else if (s->textMode != 2) s->textMode = 0;
    }
    if (n->kind == STORY_NODE_DECISION) {
        s->decision = n->decision;
        s->selected = STORY_NO_SELECTION;
    }
    if (n->kind == STORY_NODE_VIDEO) { s->videoWaiting = 1; g->videoRequest = true; }
    if (n->kind == STORY_NODE_END) s->finished = 1;
    return recordHistory(g, false);
}

/* Pasamos estas órdenes de corrido... sin gastar cuadros ni borrar la caja que ya se veía. */
static bool resolve(Story *g) {
    if (storyPresentationPending(g)) return true;
    StoryState *s = &g->state;
    for (unsigned i = 0; i < STORY_MAX_NODES && !s->finished; ++i) {
        if (storyContentPendingBank(s->nodeId)) return true;
        const StoryNode *n = storyContentNode(s->nodeId);
        if (!n) return false;
        if (n->kind == STORY_NODE_CHECK) {
            if (n->variable >= STORY_VARIABLE_COUNT || n->comparison > 5) return false;
            if (!setNode(s, condition(s->variables[n->variable], n->comparison, n->value) ? n->trueNext : n->falseNext)) return false;
            continue;
        }
        if (n->kind == STORY_NODE_VARIABLE) {
            if (!variable(s, n->variable, n->comparison, n->value) || !setNode(s, n->next)) return false;
            continue;
        }
        if (!s->entered && !enter(g, n)) return false;
        if (s->finished || s->videoWaiting || s->decision || s->dialogueId || visualBusy(s) || eventBusy(s)) return true;
        if (!(n->event.flags & STORY_AUTO) && n->kind != STORY_NODE_VIDEO) return true;
        if (!setNode(s, n->next)) return false;
    }
    return s->finished != 0;
}

static bool keepsAdvBox(const StoryNode *node) {
    if (node->kind != STORY_NODE_EVENT || node->text || !(node->event.flags & STORY_AUTO) ||
        (node->event.flags & STORY_SFX_WAIT) || visualKind(node->background.action) != STORY_VISUAL_NONE ||
        (node->event.upper != STORY_EFFECT_NONE && node->event.upper != STORY_EFFECT_AUTO) ||
        (node->event.lower != STORY_EFFECT_NONE && node->event.lower != STORY_EFFECT_AUTO)) return false;
    for (unsigned i = 0; i < STORY_SPRITE_COUNT; ++i) {
        unsigned kind = visualKind(node->sprites[i].action);
        if (kind != STORY_VISUAL_NONE && kind != STORY_VISUAL_ORDER) return true;
    }
    return false;
}

static void tick(StoryState *s, const StoryNode *node, float seconds) {
    const bool nvlEvent = node->event.upper == STORY_EFFECT_NVL_IN || node->event.upper == STORY_EFFECT_NVL_OUT ||
                          node->event.lower == STORY_EFFECT_NVL_IN || node->event.lower == STORY_EFFECT_NVL_OUT;
    const float nvlSeconds = nvlEvent ? node->event.seconds : .2f;
    s->elapsed += seconds; s->visualTime += seconds;
    layerTick(&s->background, seconds);
    for (unsigned i = 0; i < STORY_SPRITE_COUNT; ++i) layerTick(&s->sprites[i], seconds);
    for (unsigned screen = 0; screen < 2; ++screen)
        for (unsigned plane = 0; plane < 2; ++plane)
            for (unsigned color = 0; color < 2; ++color) tweenTick(&s->covers[screen][plane][color], seconds);
    tweenTick(&s->shutters, seconds); tweenTick(&s->eyes, seconds);
    tweenTick(&s->hands, seconds);
    tweenTick(&s->timeFirst, seconds); tweenTick(&s->timeSecond, seconds); tweenTick(&s->timeBlack, seconds);
    if (s->timeBlack.target == 1 && !tweenBusy(&s->timeBlack)) {
        const float duration = s->timeBlack.duration;
        memset(&s->timeFirst, 0, sizeof s->timeFirst);
        memset(&s->timeSecond, 0, sizeof s->timeSecond);
        memset(&s->timeBlack, 0, sizeof s->timeBlack);
        // El reloj se fue, pero su espera sigue protegida hasta saveUnlocker... todavía no se puede guardar.
        if (s->saveLock) {
            s->timeBlack.from = 1;
            s->timeBlack.elapsed = s->timeBlack.duration = duration;
        }
    }
    s->eventTime = fmaxf(0, s->eventTime - seconds);
    s->sfxWait = fmaxf(0, s->sfxWait - seconds);
    if (s->medicalNode) {
        const StoryNode *medical = storyContentNode(s->medicalNode);
        if (medical) s->medicalTime = fminf(medical->event.seconds, s->medicalTime + seconds);
    }
    if (s->textMode != 0 || s->dialogueId || !keepsAdvBox(node)) {
        const bool windowHide = node->event.upper == STORY_EFFECT_WINDOW_HIDE || node->event.lower == STORY_EFFECT_WINDOW_HIDE;
        const bool windowShow = node->event.upper == STORY_EFFECT_WINDOW_SHOW || node->event.lower == STORY_EFFECT_WINDOW_SHOW;
        const bool adv = windowShow || (s->dialogueId && s->textMode == 0 && !windowHide);
        const float boxSeconds = (windowHide || windowShow) ? node->event.seconds : .2f;
        s->textboxOpacity = boxSeconds > 0 ? clamp01(s->textboxOpacity + (adv ? seconds : -seconds) / boxSeconds) : (adv ? 1.0f : 0.0f);
    }
    const float nvlTarget = s->textMode == 1 && !s->nvlClosing ? 1.0f : 0.0f;
    s->nvlOpacity = nvlSeconds > 0 ? clamp01(s->nvlOpacity + (nvlTarget ? seconds : -seconds) / nvlSeconds) : nvlTarget;
    if (s->nvlClosing && !s->nvlOpacity) s->nvlClosing = s->nvlCount = s->nvlPage = 0;
}

static bool inlineCommand(Story *g, const StoryInline *cmd) {
    if (!cmd) return false;
    if (cmd->kind == STORY_INLINE_WAIT) g->state.inlineWait = cmd->seconds;
    else if (cmd->kind == STORY_INLINE_VISUAL) {
        if (cmd->target >= STORY_SPRITE_COUNT) return false;
        layerStart(&g->state.sprites[cmd->target], &cmd->visual, false);
    } else if (cmd->kind == STORY_INLINE_SOUND) {
        if (!music(g, &cmd->sound, true)) return false;
        g->state.inlineWait = cmd->seconds;
    }
    else if (cmd->kind == STORY_INLINE_RUN) return true;
    else if (cmd->kind == STORY_INLINE_PAUSE) { g->state.inlinePaused = 1; g->state.textTime = 0; }
    else return false;
    return true;
}

/* finish=1 revela hasta la próxima pausa manual... finish=2 deja el guardado estable, sin saltarnos el guion. */
static bool textStep(Story *g, float seconds, unsigned finish) {
    StoryState *s = &g->state;
    if (!s->dialogueId) return true;
    const MenuLanguage lang = (MenuLanguage)s->language;
    const unsigned total = storyContentGlyphs(lang, s->dialogueId);
    const unsigned count = storyContentInlineCount(lang, s->dialogueId);
    if (finish) { s->inlineWait = 0; s->inlinePaused = 0; }
    else if (s->inlinePaused) return true;
    else if (s->inlineWait > 0) {
        s->inlineWait = fmaxf(0, s->inlineWait - seconds);
        return true;
    }
    if (!finish && visualBusy(s)) return true;
    const float authored = storyContentSpeed(lang, s->dialogueId);
    const float interval = gameSettingsTextInterval(authored,g->textSpeedSet ? g->textSpeed : SETTINGS_TEXT_NORMAL);
    // Si cambiamos la velocidad con una letra a medias, conservamos la fracción del glifo... no empieza de cero.
    if (interval > 0) s->textTime += seconds * (authored / interval);
    else if (!authored) s->textTime += seconds;
    for (unsigned guard = 0; guard <= total + count; ++guard) {
        unsigned runGlyph = 0;
        for (unsigned i = s->inlineIndex; i < count; ++i) {
            const StoryInline *run = storyContentInline(lang, s->dialogueId, i);
            if (!run) return false;
            if (run && run->kind == STORY_INLINE_RUN) { runGlyph = run->glyph; break; }
        }
        const bool running = s->visibleGlyphs < runGlyph;
        const StoryInline *cmd = s->inlineIndex < count ? storyContentInline(lang, s->dialogueId, s->inlineIndex) : NULL;
        if (s->inlineIndex < count && !cmd) return false;
        if (cmd && cmd->glyph <= s->visibleGlyphs) {
            if (!inlineCommand(g, cmd)) return false;
            ++s->inlineIndex;
            if (running) s->inlineWait = 0;
            if ((!finish && (s->inlineWait > 0 || visualBusy(s))) || (s->inlinePaused && finish != 2)) break;
            s->inlineWait = 0; s->inlinePaused = 0;
            continue;
        }
        if (s->visibleGlyphs >= total || (!finish && !running && interval > 0 && s->textTime < authored)) break;
        ++s->visibleGlyphs;
        if (interval > 0 && !finish && !running) s->textTime -= authored;
    }
    if (s->textMode == 1 && s->nvlCount) s->nvlVisible[s->nvlCount - 1] = s->visibleGlyphs;
    return true;
}

bool storyInit(Story *g, MenuLanguage language) {
    if (!g || (unsigned)language > MENU_EN || !storyContentFirst()) return false;
    memset(g, 0, sizeof *g);
    g->textSpeed = SETTINGS_TEXT_NORMAL;
    g->state.revision = storyContentRevision(); g->state.language = language;
    g->state.musicVolume = g->state.sfxVolume = g->state.ambientVolume = 1;
    for (unsigned i = 0; i < STORY_SPRITE_COUNT; ++i) g->state.sprites[i].order = i;
    for (unsigned screen = 0; screen < 2; ++screen)
        g->state.covers[screen][1][0].from = g->state.covers[screen][1][0].target = 1;
    if (!setNode(&g->state, storyContentFirst())) return false;
    return resolve(g);
}

bool storyTimePassActive(const Story *g) {
    if (!g) return false;
    const StoryState *s = &g->state;
    return s->timeFirst.target > 0 || s->timeSecond.target > 0 || s->timeBlack.target > 0 ||
           (s->saveLock && s->timeBlack.from > 0);
}

void storySetPresentationGuard(Story *g, bool enabled) {
    if (!g) return;
    g->presentationGuard = enabled;
    if (!enabled) g->presentationPending = false;
}

bool storyPresentationPending(const Story *g) {
    return g && g->presentationGuard && g->presentationPending;
}

void storyPresented(Story *g) {
    if (g) g->presentationPending = false;
}

bool storyStep(Story *g, float seconds, bool advance) {
    if (!g || !isfinite(seconds) || seconds < 0 || seconds > 60) return false;
    if (storyPresentationPending(g)) return true;
    StoryState *s = &g->state;
    if (s->finished || s->videoWaiting) return true;
    if (!resolve(g)) return false;
    if (s->finished || s->videoWaiting || storyContentPendingBank(s->nodeId)) return true;
    if (storyTimePassActive(g)) advance = false;
    const StoryNode *n = storyContentNode(s->nodeId);
    if (!n) return false;
    const bool hadTransition = transitionBusy(s, n);
    const bool protected = s->sfxWait > 0 || s->inlineWait > 0 ||
        (s->eventTime > 0 && !visualEventTime(n));
    tick(s, n, seconds);
    if (protected) advance = false;
    if (g->presentationGuard && hadTransition && !transitionBusy(s, n)) {
        g->presentationPending = true;
        return true;
    }
    if (advance && s->inlinePaused) {
        s->inlinePaused = 0;
        advance = false;
    }
    if (advance && hadTransition) {
        finishTransition(s, n);
        advance = false;
        if (g->presentationGuard && !transitionBusy(s, n)) {
            g->presentationPending = true;
            return true;
        }
        if (!textStep(g, 0, true)) return false;
    }
    if (s->decision) {
        const bool ready = !visualBusy(s) && !eventBusy(s);
        if (advance && ready && s->elapsed >= STORY_DECISION_FADE_SECONDS && s->selected != STORY_NO_SELECTION)
            return storyChoose(g, s->selected);
        return textStep(g, seconds, advance && ready);
    }
    const unsigned total = s->dialogueId ? storyContentGlyphs((MenuLanguage)s->language, s->dialogueId) : 0;
    if (advance) {
        if (visualBusy(s) || eventBusy(s)) {
            if (!textStep(g, 0, true)) return false;
            advance = false;
        } else if (s->visibleGlyphs < total || s->inlineIndex < storyContentInlineCount((MenuLanguage)s->language, s->dialogueId)) {
            if (!textStep(g, 0, true)) return false;
            advance = false;
        }
        if (advance) {
            if (s->textMode == 2) s->textMode = 0;
            if (!setNode(s, n->next) || !resolve(g)) return false;
            return true;
        }
    }
    if (!textStep(g, seconds, false)) return false;
    n = storyContentNode(s->nodeId);
    if (!n) return false;
    const bool noWait = (n->flags & STORY_TEXT_NO_WAIT) && s->dialogueId && !s->inlinePaused && !s->inlineWait &&
        s->visibleGlyphs >= total && s->inlineIndex >= storyContentInlineCount((MenuLanguage)s->language,s->dialogueId);
    if (((!s->dialogueId && (n->event.flags & STORY_AUTO)) || noWait) && !visualBusy(s) && !eventBusy(s)) {
        if (!setNode(s, n->next) || !resolve(g)) return false;
    }
    return true;
}

void storySelect(Story *g, int direction) {
    if (!g || !g->state.decision) return;
    const StoryDecision *d = storyContentDecision(g->state.decision);
    if (!d || !d->count) return;
    if (g->state.selected == STORY_NO_SELECTION) g->state.selected = direction < 0 ? d->count-1 : 0;
    else g->state.selected = (unsigned)(((int)g->state.selected + (direction < 0 ? (int)d->count - 1 : 1)) % (int)d->count);
}

bool storyChoose(Story *g, unsigned option) {
    if (!g || !g->state.decision) return false;
    const StoryDecision *d = storyContentDecision(g->state.decision);
    if (!d || option >= d->count) return false;
    const StoryOption *o = &d->options[option];
    StoryState state = g->state;
    for (unsigned i = 0; i < STORY_VARIABLE_COUNT; ++i)
        if ((o->variableMask & (1u << i)) && !variable(&state, i, o->operation, o->value)) return false;
    const StoryNode *n = storyContentNode(state.nodeId);
    if (!n || !setNode(&state, o->next ? o->next : n->next)) return false;
    g->state = state;
    return resolve(g);
}

bool storyTakeAudio(Story *g, StoryAudio *audio) {
    if (!g || !audio || !g->audioCount) return false;
    *audio = g->audio[g->audioRead]; g->audioRead = (g->audioRead + 1) % STORY_AUDIO_COUNT;
    --g->audioCount;
    return true;
}

static StoryLayer layerSnapshot(const StoryLayerState *s) {
    const unsigned kind = visualKind(s->action);
    StoryLayer out = {s->current, s->next, s->clock, s->nextClock, s->order,
        (s->action & ((kind == STORY_VISUAL_SWITCH || cropFadeSeconds(s)>0) ? STORY_LAYER_FROM_CROP : STORY_LAYER_TARGET_CROP)) != 0,
        (s->action & STORY_LAYER_TARGET_CROP) != 0,
        kind != STORY_VISUAL_NONE && kind != STORY_VISUAL_SWITCH &&
        kind != STORY_VISUAL_FADE_IN && kind != STORY_VISUAL_FADE_OUT};
    return out;
}

typedef struct {
    uint32_t revision, language, page, count, ids[STORY_NVL_LINES];
    float y[STORY_NVL_LINES];
    unsigned lines[STORY_NVL_LINES];
} NvlPage;
static NvlPage nvlPage;

static bool reserveNvl(const StoryState *s, const StoryNode *current) {
    if (!s->nvlCount) return true;
    bool cached = nvlPage.revision == s->revision && nvlPage.language == s->language &&
                  nvlPage.page == s->nvlPage && s->nvlCount <= nvlPage.count;
    for (unsigned i = 0; cached && i < s->nvlCount; ++i) cached = nvlPage.ids[i] == s->nvlNode[i];
    if (cached) return true;
    NvlPage page = {0};
    page.revision = s->revision; page.language = s->language; page.page = s->nvlPage;
    page.count = s->nvlCount;
    if (page.count > STORY_NVL_LINES) return false;
    memcpy(page.ids, s->nvlNode, page.count * sizeof *page.ids);
    uint32_t next = current->kind == STORY_NODE_SAY ? current->next : 0;
    while (next) {
        if (storyContentPendingBank(next)) break;
        const StoryNode *following = storyContentNode(next);
        if (!following) return false;
        const StoryNode node = *following;
        if (node.kind != STORY_NODE_SAY || !node.text) break;
        if (pageId(storyContentSpeaker((MenuLanguage)s->language, node.text)) != s->nvlPage) break;
        if (page.count == STORY_NVL_LINES) return false;
        page.ids[page.count++] = node.text;
        next = node.next;
    }
    for (unsigned i = 0; i < page.count; ++i) {
        const char *name = storyContentSpeaker((MenuLanguage)s->language, page.ids[i]);
        const char *position = name ? strchr(name, '_') : NULL;
        if (!position || pageId(name) != s->nvlPage) return false;
        page.y[i] = strtof(position + 1, NULL);
        for (const char *line = name; (line = strstr(line, "-line")) != NULL; line += 5) ++page.lines[i];
        if (!page.lines[i] || !isfinite(page.y[i])) return false;
    }
    // El vistazo no puede sacar de la ventana al nodo que ejecutamos en el siguiente cuadro... mirar no es borrar.
    if (!storyContentNode(s->nodeId)) return false;
    nvlPage = page;
    return true;
}

StorySnapshot storySnapshot(const Story *g) {
    StorySnapshot out;
    memset(&out, 0, sizeof out);
    out.speaker = out.text = "";
    if (!g) return out;
    const StoryState *s = &g->state;
    if (s->revision) {
        const StoryNode *loaded = storyContentNode(s->nodeId);
        if (!loaded) { out.text = NULL; return out; }
        const StoryNode node = *loaded;
        const StoryDecision *decision = s->decision ? storyContentDecision(s->decision) : NULL;
        uint32_t ids[2 + STORY_NVL_LINES + STORY_OPTION_COUNT];
        unsigned count = 0;
        ids[count++] = s->dialogueId;
        ids[count++] = node.scene;
        if (!reserveNvl(s, &node)) { out.text = NULL; return out; }
        if (s->nvlCount) {
            out.nvlReserveCount = nvlPage.count;
            out.nvlLayoutId = nvlPage.ids[0];
            for (unsigned i = 0; i < nvlPage.count; ++i) ids[count++] = nvlPage.ids[i];
        }
        if (decision)
            for (unsigned i = 0; i < decision->count && i < STORY_OPTION_COUNT; ++i) ids[count++] = decision->options[i].text;
        if ((s->decision && !decision) || !storyContentKeepTexts((MenuLanguage)s->language, ids, count)) {
            out.text = NULL;
            return out;
        }
    }
    out.nodeId = s->nodeId;
    out.presentationPending = storyPresentationPending(g);
    out.timePassActive = storyTimePassActive(g);
    out.background = layerSnapshot(&s->background);
    for (unsigned i = 0; i < STORY_SPRITE_COUNT; ++i) out.sprites[i] = layerSnapshot(&s->sprites[i]);
    for (unsigned screen = 0; screen < 2; ++screen)
        for (unsigned plane = 0; plane < 2; ++plane)
            for (unsigned color = 0; color < 2; ++color) out.cover[screen][plane][color] = tweenValue(&s->covers[screen][plane][color]);
    out.shutters = tweenValue(&s->shutters); out.eyes = tweenValue(&s->eyes);
    out.hands = tweenValue(&s->hands);
    out.shuttersOpening = s->shutters.target == 0;
    out.eyesOpening = s->eyes.target == 0;
    out.timeFirst = tweenValue(&s->timeFirst); out.timeSecond = tweenValue(&s->timeSecond); out.timeBlack = tweenValue(&s->timeBlack);
    out.medicalActive = s->medicalNode != 0; out.medicalTime = s->medicalTime;
    out.visualTime = s->visualTime;
    out.medicalSeed = s->medicalSeed; out.language = (MenuLanguage)s->language;
    out.speaker = storyContentSpeaker((MenuLanguage)s->language, s->dialogueId);
    /* El nombre aparece con el diálogo... una pausa inline conserva lo que ya se mostró. */
    if (!s->visibleGlyphs && (visualBusy(s) || eventBusy(s))) out.speaker = "";
    out.text = storyContentText((MenuLanguage)s->language, s->dialogueId);
    out.visibleGlyphs = s->visibleGlyphs;
    out.totalGlyphs = storyContentGlyphs((MenuLanguage)s->language, s->dialogueId);
    out.centered = s->textMode == 2;
    out.textboxOpacity = s->textboxOpacity; out.nvlOpacity = s->nvlOpacity;
    out.nvlCount = s->nvlCount;
    for (unsigned i = 0; i < out.nvlReserveCount; ++i) {
        out.nvlText[i] = storyContentText((MenuLanguage)s->language, nvlPage.ids[i]);
        out.nvlVisible[i] = i < s->nvlCount ? s->nvlVisible[i] : 0;
        out.nvlY[i] = nvlPage.y[i];
        out.nvlDeclaredLines[i] = nvlPage.lines[i];
    }
    if (s->decision) {
        const StoryDecision *d = storyContentDecision(s->decision);
        if (d) {
            out.optionCount = d->count; out.selected = s->selected;
            out.decisionOpacity = clamp01(s->elapsed / STORY_DECISION_FADE_SECONDS);
            for (unsigned i = 0; i < d->count && i < 5; ++i) out.options[i] = storyContentText((MenuLanguage)s->language, d->options[i].text);
        }
    }
    out.canSave = s->nodeId && s->entered && s->revision == storyContentRevision() &&
        !s->saveLock && !s->medicalNode && !s->finished && !s->videoWaiting && s->textMode != 2;
    out.finished = s->finished != 0;
    return out;
}

static bool imageStoredValid(const StoryImage *i) {
    return isfinite(i->x) && isfinite(i->y) &&
        fabsf(i->x) <= 8192 && fabsf(i->y) <= 8192 && isfinite(i->width) && isfinite(i->height) &&
        i->width >= 0 && i->width <= 8192 && i->height >= 0 && i->height <= 8192 &&
        isfinite(i->opacity) && i->opacity >= 0 && i->opacity <= 1;
}
static bool layerStoredValid(const StoryLayerState *s) {
    const unsigned kind = visualKind(s->action);
    const unsigned curve = (s->action >> STORY_CURVE_SHIFT) & 255u;
    if ((s->action & STORY_LAYER_TARGET_CROP) && (s->target.x < 0 || s->target.y < 0 ||
        s->target.width <= 0 || s->target.height <= 0)) return false;
    if ((s->action & STORY_LAYER_FROM_CROP) && (s->from.x < 0 || s->from.y < 0 ||
        s->from.width <= 0 || s->from.height <= 0)) return false;
    if ((kind == STORY_VISUAL_SHAKE_X || kind == STORY_VISUAL_SHAKE_Y) &&
        (s->next.resource || s->next.x <= 0 || s->next.y <= 0)) return false;
    if (kind == STORY_VISUAL_BOUNCE_Y && (s->next.resource || s->next.x <= 0)) return false;
    if ((kind == STORY_VISUAL_ZOOM || kind == STORY_VISUAL_CROP) && (s->from.width <= 0 || s->from.height <= 0 ||
        s->target.width <= 0 || s->target.height <= 0)) return false;
    return imageStoredValid(&s->current) && imageStoredValid(&s->next) && imageStoredValid(&s->from) && imageStoredValid(&s->target) &&
        kind <= STORY_VISUAL_CROP && kind != STORY_VISUAL_ORDER && curve <= STORY_CURVE_ACDC &&
        (kind == STORY_VISUAL_CROP || (s->action >> STORY_LAYER_CROP_FADE_SHIFT) == 0) &&
        (!curve || (kind >= STORY_VISUAL_MOVE && kind <= STORY_VISUAL_ZOOM) || kind == STORY_VISUAL_CROP) &&
        isfinite(s->clock) && s->clock >= 0 && isfinite(s->nextClock) && s->nextClock >= 0 && s->order < STORY_SPRITE_COUNT &&
        s->blocking <= 1 && isfinite(s->elapsed) &&
        isfinite(s->duration) && s->elapsed >= 0 && s->elapsed <= s->duration && s->duration <= 3600;
}
static bool tweenValid(const StoryTween *t) {
    return isfinite(t->from) && isfinite(t->target) && t->from >= 0 && t->from <= 1 &&
        t->target >= 0 && t->target <= 1 && isfinite(t->elapsed) && isfinite(t->duration) &&
        t->duration >= 0 && t->duration <= 3600 && t->elapsed >= -t->duration && t->elapsed <= t->duration;
}

bool storyStateStoredValid(const StoryState *s) {
    if (!s || !s->revision || !s->nodeId || s->language > MENU_EN ||
        s->entered > 1 || s->finished > 1 || s->saveLock > 1 || s->nvlClosing > 1 || s->videoWaiting > 1 || s->sfxLoop > 1 ||
        s->inlinePaused > 1 || s->ambientLoop > 1 || (s->ambientLoop && !s->ambientId) ||
        s->textMode > 2 || s->nvlCount > STORY_NVL_LINES ||
        (s->selected != STORY_NO_SELECTION && s->selected >= STORY_OPTION_COUNT) ||
        s->visibleGlyphs > 4096 || s->inlineIndex > STORY_MAX_INLINE ||
        (!s->dialogueId && (s->visibleGlyphs || s->inlineIndex || s->inlineWait != 0 || s->inlinePaused)) ||
        (!s->decision && s->selected) || (s->sfxLoop && !s->sfxId) ||
        (s->medicalNode && !s->saveLock) || (s->nvlCount && !s->nvlPage) ||
        !isfinite(s->elapsed) || s->elapsed < 0 || !isfinite(s->visualTime) || s->visualTime < 0 ||
        !isfinite(s->textTime) || s->textTime < 0 || !isfinite(s->inlineWait) || s->inlineWait < 0 ||
        !isfinite(s->textboxOpacity) || s->textboxOpacity < 0 || s->textboxOpacity > 1 ||
        !isfinite(s->nvlOpacity) || s->nvlOpacity < 0 || s->nvlOpacity > 1 ||
        !isfinite(s->medicalTime) || s->medicalTime < 0 || s->medicalTime > 3600 ||
        !isfinite(s->musicVolume) || s->musicVolume < 0 || s->musicVolume > 1 ||
        !isfinite(s->sfxVolume) || s->sfxVolume < 0 || s->sfxVolume > 1 ||
        !isfinite(s->ambientVolume) || s->ambientVolume < 0 || s->ambientVolume > 1 ||
        !isfinite(s->eventTime) || s->eventTime < 0 || !isfinite(s->sfxWait) || s->sfxWait < 0 ||
        !layerStoredValid(&s->background) || !tweenValid(&s->shutters) || !tweenValid(&s->eyes) ||
        !tweenValid(&s->timeFirst) || !tweenValid(&s->timeSecond) || !tweenValid(&s->timeBlack) || !tweenValid(&s->hands)) return false;
    for (unsigned i = 0; i < STORY_SPRITE_COUNT; ++i) if (!layerStoredValid(&s->sprites[i])) return false;
    for (unsigned screen = 0; screen < 2; ++screen)
        for (unsigned plane = 0; plane < 2; ++plane)
            for (unsigned color = 0; color < 2; ++color) if (!tweenValid(&s->covers[screen][plane][color])) return false;
    for (unsigned i = 0; i < STORY_NVL_LINES; ++i)
        if (s->nvlVisible[i] > 4096 || (i < s->nvlCount && !s->nvlNode[i])) return false;
    for (unsigned i = 0; i < STORY_VARIABLE_COUNT; ++i)
        if (s->variables[i] < -16777216 || s->variables[i] > 16777216) return false;
    return true;
}

static bool imageContentValid(const StoryImage *image) {
    const StoryResource *resource = image->resource ? storyContentResource(image->resource) : NULL;
    return !image->resource || (resource && resource->kind == STORY_RESOURCE_IMAGE);
}

static bool layerContentValid(const StoryLayerState *layer) {
    return imageContentValid(&layer->current) && imageContentValid(&layer->next) &&
           imageContentValid(&layer->from) && imageContentValid(&layer->target);
}

bool storyStateValid(const StoryState *s) {
    if (!storyStateStoredValid(s) || s->revision != storyContentRevision() || !storyContentNode(s->nodeId) ||
        !layerContentValid(&s->background)) return false;
    const StoryNode *node = storyContentNode(s->nodeId);
    if (s->medicalNode) {
        const StoryNode *medical = storyContentNode(s->medicalNode);
        if (!medical || medical->event.upper != STORY_EFFECT_MEDICAL || s->medicalTime > medical->event.seconds || !s->saveLock) return false;
    }
    if (s->dialogueId && (s->dialogueId != node->text ||
        !storyContentGlyphs((MenuLanguage)s->language, s->dialogueId) ||
        s->visibleGlyphs > storyContentGlyphs((MenuLanguage)s->language, s->dialogueId))) return false;
    if (s->decision && s->decision != node->decision) return false;
    if (s->videoWaiting && node->kind != STORY_NODE_VIDEO) return false;
    if (s->inlineIndex > storyContentInlineCount((MenuLanguage)s->language, s->dialogueId)) return false;
    if (s->decision) {
        const StoryDecision *d = storyContentDecision(s->decision);
        if (!d || (s->selected != STORY_NO_SELECTION && s->selected >= d->count)) return false;
    }
    for (unsigned i = 0; i < STORY_SPRITE_COUNT; ++i) if (!layerContentValid(&s->sprites[i])) return false;
    for (unsigned i = 0; i < STORY_NVL_LINES; ++i)
        if (i < s->nvlCount && (!storyContentGlyphs((MenuLanguage)s->language, s->nvlNode[i]) ||
            s->nvlVisible[i] > storyContentGlyphs((MenuLanguage)s->language, s->nvlNode[i]))) return false;
    for (unsigned i = 0; i < STORY_VARIABLE_COUNT; ++i) {
        if ((storyContentFlagMask() & (1u << i)) && s->variables[i] != 0 && s->variables[i] != 1) return false;
    }
    const StoryResource *musicResource = s->musicId ? storyContentResource(s->musicId) : NULL;
    const StoryResource *soundResource = s->sfxId ? storyContentResource(s->sfxId) : NULL;
    const StoryResource *ambientResource = s->ambientId ? storyContentResource(s->ambientId) : NULL;
    return (!s->musicId || (musicResource && musicResource->kind == STORY_RESOURCE_MUSIC)) &&
        (!s->sfxId || (soundResource && soundResource->kind == STORY_RESOURCE_SOUND)) &&
        (!s->ambientId || (ambientResource && ambientResource->kind == STORY_RESOURCE_SOUND));
}

bool storyRestore(Story *g, const StoryState *state) {
    if (!g || !storyStateValid(state)) return false;
    memset(g, 0, sizeof *g); g->state = *state;
    g->textSpeed = SETTINGS_TEXT_NORMAL;
    g->videoRequest = state->videoWaiting != 0;
    return true;
}

void storySetTextSpeed(Story *g, unsigned speed) {
    if (!g) return;
    g->textSpeed = speed <= SETTINGS_LEVEL_MAX ? speed : SETTINGS_TEXT_NORMAL;
    g->textSpeedSet = true;
}

bool storySetLanguage(Story *g, MenuLanguage language) {
    if (!g || (unsigned)language > MENU_EN) return false;
    StoryState *s = &g->state;
    const unsigned oldTotal = storyContentGlyphs((MenuLanguage)s->language, s->dialogueId);
    const unsigned oldInlineCount = storyContentInlineCount((MenuLanguage)s->language, s->dialogueId);
    const unsigned oldInlineIndex = s->inlineIndex;
    const MenuLanguage oldLanguage = (MenuLanguage)s->language;
    const bool complete = s->visibleGlyphs >= oldTotal;
    s->language = language;
    const unsigned total = storyContentGlyphs(language, s->dialogueId);
    s->visibleGlyphs = complete ? total : (unsigned)((uint64_t)s->visibleGlyphs * total / (oldTotal ? oldTotal : 1));
    /* La partida ya está quieta... cambiar el idioma no repite sus órdenes ni sus sonidos. */
    const unsigned newCount = storyContentInlineCount(language, s->dialogueId);
    s->inlineIndex = oldInlineIndex == oldInlineCount ? newCount : oldInlineIndex < newCount ? oldInlineIndex : newCount;
    s->inlineWait = s->textTime = 0;
    for (unsigned i = 0; i < s->nvlCount; ++i) {
        const unsigned oldGlyphs = storyContentGlyphs(oldLanguage, s->nvlNode[i]);
        const unsigned newGlyphs = storyContentGlyphs(language, s->nvlNode[i]);
        s->nvlVisible[i] = s->nvlVisible[i] >= oldGlyphs ? newGlyphs :
            (unsigned)((uint64_t)s->nvlVisible[i] * newGlyphs / (oldGlyphs ? oldGlyphs : 1));
    }
    return true;
}

bool storyTakeVideo(Story *g, uint32_t *resource) {
    if (!g || !resource || !g->videoRequest || !g->state.videoWaiting) return false;
    const StoryNode *n = storyContentNode(g->state.nodeId);
    if (!n || n->kind != STORY_NODE_VIDEO || !n->video) return false;
    g->videoRequest = false; *resource = n->video;
    return true;
}

bool storyFinishVideo(Story *g) {
    if (!g || !g->state.videoWaiting) return false;
    const StoryNode *n = storyContentNode(g->state.nodeId);
    if (!n || n->kind != STORY_NODE_VIDEO) return false;
    return storyResumeAfterVideo(g, n->next);
}

bool storyResumeAfterVideo(Story *g, uint32_t continuation) {
    if (!g || !g->state.videoWaiting) return false;
    g->state.videoWaiting = 0; g->videoRequest = false;
    if (!setNode(&g->state, continuation)) return false;
    return resolve(g);
}

static void finishBlocking(StoryState *s) {
    if (s->background.blocking) layerFinish(&s->background);
    else cropFinishFade(&s->background);
    for (unsigned i = 0; i < STORY_SPRITE_COUNT; ++i)
        if (s->sprites[i].blocking) layerFinish(&s->sprites[i]);
        else cropFinishFade(&s->sprites[i]);
    for (unsigned screen = 0; screen < 2; ++screen)
        for (unsigned plane = 0; plane < 2; ++plane)
            for (unsigned color = 0; color < 2; ++color) {
                StoryTween *t = &s->covers[screen][plane][color]; t->elapsed = t->duration;
            }
    s->shutters.elapsed = s->shutters.duration; s->eyes.elapsed = s->eyes.duration;
    s->timeFirst.elapsed = s->timeFirst.duration; s->timeSecond.elapsed = s->timeSecond.duration;
    s->timeBlack.elapsed = s->timeBlack.duration;
    s->hands.elapsed = s->hands.duration;
    if (s->timeBlack.target == 1) {
        memset(&s->timeFirst, 0, sizeof s->timeFirst);
        memset(&s->timeSecond, 0, sizeof s->timeSecond);
        memset(&s->timeBlack, 0, sizeof s->timeBlack);
    }
    s->eventTime = s->sfxWait = 0;
    if (s->nvlClosing) {
        s->nvlOpacity = 0; s->nvlClosing = s->nvlCount = s->nvlPage = 0;
    }
    else if (s->textMode == 1) s->nvlOpacity = 1;
}

bool storyFinishForSave(Story *g) {
    if (!g || !storySnapshot(g).canSave) return false;
    Story copy = *g;
    storySetPresentationGuard(&copy, false);
    for (unsigned guard = 0; guard < STORY_MAX_NODES; ++guard) {
        StoryState *s = &copy.state;
        finishBlocking(s);
        if (!textStep(&copy, 0, 2)) return false;
        finishBlocking(s);
        const StoryNode *n = storyContentNode(s->nodeId);
        if (!n) return false;
        if (s->dialogueId || s->decision || !(n->event.flags & STORY_AUTO)) {
            s->inlineWait = s->textTime = 0; s->inlinePaused = 0;
            s->textboxOpacity = s->textMode == 0 ? 1.0f : 0.0f;
            if (s->textMode == 1) s->nvlOpacity = 1;
            if (!storySnapshot(&copy).canSave || !storyStateValid(s)) return false;
            copy.presentationGuard = g->presentationGuard;
            *g = copy;
            return true;
        }
        if (!storyStep(&copy, 0, false) || s->finished || s->saveLock) return false;
    }
    return false;
}

const char *storySceneName(const Story *game, MenuLanguage language) {
    const StoryNode *n = game ? storyContentNode(game->state.nodeId) : NULL;
    return n ? storyContentScene(language, n->scene) : "";
}

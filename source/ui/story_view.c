#include "story_view.h"
#include "menu_view.h"
#include "content/story.h"
#include "content/story_assets.h"
#include "content/story_close_poses.h"
#include "core/narrativa/time_warp.h"
#include "content/prologue_assets.h"
#include "content/menu_assets.h"
#include "content/menu_font.h"
#include "content/menu_texts.h"
#include "core/texto/text_layout.h"
#include "platform/3ds/renderer.h"
#include "story_image_cache.h"
#include <math.h>
#include <string.h>

enum { CACHE_COUNT = STORY_IMAGE_CACHE_COUNT, UPCOMING_COUNT = 32 };
#define AUX_BASE UINT32_C(0xffffff00)
enum { SOLID, BOTTOM, BUTTON, NVL, EYES_CLOSE, EYES_OPEN, TIME_FIRST, TIME_SECOND, TIME_BLACK,
       MEDICAL_ES, MEDICAL_EN, HOSPITAL_PETALS, HOSPITAL_WINDOW, SHUTTERS, CLOCK,
       STEAM1, STEAM2, STEAM3, HANDS, FW_SPARKLE, AUX_COUNT };
#define ATLAS_BASE (AUX_BASE + AUX_COUNT)
static const char *const auxiliary[AUX_COUNT] = {
    MENU_SOLID_PATH, PROLOGUE_BOTTOM_PATH, PROLOGUE_MENU_BUTTON_PATH, PROLOGUE_NVL_PATH,
    STORY_EYES_CLOSE_PATH, STORY_EYES_OPEN_PATH, STORY_TIME_FIRST_PATH, STORY_TIME_SECOND_PATH, STORY_TIME_BLACK_PATH,
    STORY_MEDICAL_ES_PATH, STORY_MEDICAL_EN_PATH, STORY_HOSPITAL_PETALS_PATH, STORY_HOSPITAL_WINDOW_PATH,
    STORY_SHUTTERS_PATH, STORY_CLOCK_PATH,
    STORY_STEAM1_PATH, STORY_STEAM2_PATH, STORY_STEAM3_PATH, STORY_HANDS_PATH, STORY_FW_SPARKLE_PATH
};
static MenuLanguage currentLanguage;
static uint32_t upcomingNode, upcomingRevision, upcomingBlock, upcomingEffects;
static MenuLanguage upcomingLanguage;
static uint32_t upcomingImages[UPCOMING_COUNT];
static unsigned upcomingCount;
static uint32_t medicalSeed;
static bool medicalPrepared;
static uint32_t shownResources[STORY_SHOWN_RESOURCES_MAX];
static unsigned shownCount;
static bool recordShown;
typedef struct {
    bool valid;
    uint32_t id;
    MenuLanguage language;
    unsigned count, declared[STORY_NVL_LINES];
    const char *text[STORY_NVL_LINES];
    float authoredY[STORY_NVL_LINES], origins[STORY_NVL_LINES];
} NvlLayout;
static NvlLayout nvlLayout;
typedef struct { unsigned word, size; float x, y; } MedicalWord;
static MedicalWord medical[STORY_MEDICAL_WORDS * 5];

static float unit(float value) { return fminf(1, fmaxf(0, value)); }

static uint32_t localizedResource(uint32_t resource)
{
    if (!resource || resource >= AUX_BASE) return resource;
    const StoryResource *found = storyContentResourceForLanguage(resource,currentLanguage);
    return found ? found->id : resource;
}

static RenderTexture *texture(uint32_t resource)
{
    resource = localizedResource(resource);
    return storyImageCacheTexture(resource);
}

static bool needed(uint32_t resources[CACHE_COUNT], unsigned *count, uint32_t resource)
{
    if (!resource) return true;
    for (unsigned i = 0; i < *count; ++i) if (resources[i] == resource) return true;
    if (*count == CACHE_COUNT) return false;
    resources[(*count)++] = resource;
    return true;
}

static bool steamResource(uint32_t resource)
{
    return resource == STORY_STEAM_RESOURCE || resource == STORY_STEAM2_RESOURCE;
}

static const StoryAnimationAsset *animationAsset(uint32_t resource)
{
    for (unsigned i = 0; STORY_ANIMATIONS[i].resource; ++i)
        if (STORY_ANIMATIONS[i].resource == resource) return &STORY_ANIMATIONS[i];
    return NULL;
}

static bool layerNeeded(uint32_t resources[CACHE_COUNT], unsigned *count, uint32_t resource)
{
    if (steamResource(resource)) return needed(resources,count,AUX_BASE+STEAM1) &&
        needed(resources,count,AUX_BASE+STEAM2) && needed(resources,count,AUX_BASE+STEAM3);
    const StoryAnimationAsset *animation = animationAsset(resource);
    if (animation) {
        for (unsigned i = 0; i < animation->pages; ++i)
            if (!needed(resources,count,ATLAS_BASE+animation->page+i)) return false;
        return animation->kind != STORY_ANIM_FIREWORKS || needed(resources,count,AUX_BASE+FW_SPARKLE);
    }
    return needed(resources,count,localizedResource(resource));
}

bool storyViewInit(void)
{
    storyViewShutdown();
    storyImageCacheInit();
    return true;
}

void storyViewShutdown(void)
{
    storyImageCacheShutdown();
    upcomingNode = upcomingRevision = upcomingBlock = upcomingEffects = 0;
    upcomingCount = 0;
    medicalPrepared = false;
    shownCount = 0;
    recordShown = false;
    memset(&nvlLayout, 0, sizeof nvlLayout);
}

static StoryImageAsset asset(uint32_t resource)
{
    const StoryResource *found = resource >= AUX_BASE ? NULL : storyContentResource(resource);
    const char *path = found && found->kind == STORY_RESOURCE_IMAGE ? found->path : NULL;
    if (resource >= ATLAS_BASE && resource-ATLAS_BASE < sizeof STORY_ANIMATION_ATLASES/sizeof *STORY_ANIMATION_ATLASES)
        path = STORY_ANIMATION_ATLASES[resource-ATLAS_BASE];
    else if (resource >= AUX_BASE && resource-AUX_BASE < AUX_COUNT)
        path = auxiliary[resource-AUX_BASE];
    return (StoryImageAsset){resource,path,rendererPreparedTextureBytes(path)};
}

static bool upcomingNeeded(StoryImageAsset *assets, unsigned *count, uint32_t resource)
{
    if (!resource) return true;
    for (unsigned i = 0; i < *count; ++i) if (assets[i].id == resource) return true;
    if (*count == UPCOMING_COUNT) return false;
    assets[(*count)++] = asset(resource);
    return true;
}

static bool prepare(const StorySnapshot *state, bool covered)
{
    if (!state) return false;
    currentLanguage = state->language;
    uint32_t resources[CACHE_COUNT] = {0};
    unsigned count = 0;
    if (!needed(resources, &count, AUX_BASE+SOLID) ||
        !needed(resources, &count, AUX_BASE+BOTTOM) ||
        !needed(resources, &count, AUX_BASE+BUTTON)) return false;
    const StoryLayer *layers[6] = {&state->background, &state->sprites[0], &state->sprites[1],
        &state->sprites[2], &state->sprites[3], &state->sprites[4]};
    for (unsigned i = 0; i < 6; ++i)
        if (!layerNeeded(resources, &count, layers[i]->current.resource) ||
            !layerNeeded(resources, &count, layers[i]->next.resource)) return false;
    if ((state->background.current.resource == STORY_HOSPITAL_BACKGROUND_RESOURCE ||
         state->background.next.resource == STORY_HOSPITAL_BACKGROUND_RESOURCE) &&
        (!needed(resources, &count, AUX_BASE+HOSPITAL_PETALS) ||
         !needed(resources, &count, AUX_BASE+HOSPITAL_WINDOW))) return false;
    if (state->nvlOpacity > 0 && !needed(resources, &count, AUX_BASE+NVL)) return false;
    if (state->eyes > 0 && state->eyes < 1 && !needed(resources, &count, AUX_BASE+(state->eyesOpening ? EYES_OPEN : EYES_CLOSE))) return false;
    if (state->hands > 0 && state->hands < 1 && !needed(resources, &count, AUX_BASE+HANDS)) return false;
    if (state->shutters > 0 && state->shutters < 1 && !needed(resources, &count, AUX_BASE+SHUTTERS)) return false;
    /* La salida comparte lo que ya reside en memoria... nada de cargar negro justo al empezar su barrido. */
    if ((state->timePassActive || state->timeFirst > 0 || state->timeSecond > 0 || state->timeBlack > 0) &&
        (!needed(resources,&count,AUX_BASE+TIME_FIRST) || !needed(resources,&count,AUX_BASE+TIME_SECOND) ||
         !needed(resources,&count,AUX_BASE+TIME_BLACK) || !needed(resources,&count,AUX_BASE+CLOCK))) return false;
    if (state->medicalActive && !needed(resources, &count, AUX_BASE+
        (state->language == MENU_EN ? MEDICAL_EN : MEDICAL_ES))) return false;
    StoryImageAsset required[CACHE_COUNT], future[UPCOMING_COUNT];
    for (unsigned i = 0; i < count; ++i) required[i] = asset(resources[i]);
    /* Primero el negro final tiene que llegar a la LCD de verdad... recién ahí aprovechamos para precargar. */
    if (state->presentationPending)
        return storyImageCachePrepare(required,count,NULL,0,0,false);
    const uint32_t revision = storyContentRevision();
    if (upcomingNode != state->nodeId || upcomingLanguage != state->language || upcomingRevision != revision) {
        upcomingNode = state->nodeId; upcomingLanguage = state->language; upcomingRevision = revision;
        upcomingBlock = storyContentBlock(state->nodeId);
        upcomingCount = storyContentUpcoming(state->nodeId,state->language,upcomingImages,UPCOMING_COUNT,&upcomingEffects);
    }
    unsigned futureCount = 0;
    /* Los atlas y las máscaras también van con este bloque... sólo pedimos los del idioma elegido. */
    if (upcomingEffects & (1u << STORY_EFFECT_MEDICAL))
        upcomingNeeded(future,&futureCount,AUX_BASE+(state->language == MENU_EN ? MEDICAL_EN : MEDICAL_ES));
    if (upcomingEffects & (1u << STORY_EFFECT_NVL_IN)) upcomingNeeded(future,&futureCount,AUX_BASE+NVL);
    if (upcomingEffects & (1u << STORY_EFFECT_CLOSE_EYES)) upcomingNeeded(future,&futureCount,AUX_BASE+EYES_CLOSE);
    if (upcomingEffects & (1u << STORY_EFFECT_OPEN_EYES)) upcomingNeeded(future,&futureCount,AUX_BASE+EYES_OPEN);
    if (upcomingEffects & (1u << STORY_EFFECT_HANDS_IN)) upcomingNeeded(future,&futureCount,AUX_BASE+HANDS);
    if (upcomingEffects & (1u << STORY_EFFECT_PAN_IN)) upcomingNeeded(future,&futureCount,AUX_BASE+SHUTTERS);
    if (upcomingEffects & ((1u << STORY_EFFECT_TIME_IN) | (1u << STORY_EFFECT_TIME_OUT))) {
        upcomingNeeded(future,&futureCount,AUX_BASE+TIME_FIRST); upcomingNeeded(future,&futureCount,AUX_BASE+TIME_SECOND);
        upcomingNeeded(future,&futureCount,AUX_BASE+TIME_BLACK); upcomingNeeded(future,&futureCount,AUX_BASE+CLOCK);
    }
    if (upcomingEffects & STORY_UPCOMING_HOSPITAL_PETALS) {
        upcomingNeeded(future,&futureCount,AUX_BASE+HOSPITAL_PETALS); upcomingNeeded(future,&futureCount,AUX_BASE+HOSPITAL_WINDOW);
    }
    for (unsigned i = 0; i < upcomingCount; ++i) {
        if (steamResource(upcomingImages[i])) {
            if (!upcomingNeeded(future,&futureCount,AUX_BASE+STEAM1) ||
                !upcomingNeeded(future,&futureCount,AUX_BASE+STEAM2) ||
                !upcomingNeeded(future,&futureCount,AUX_BASE+STEAM3)) break;
        } else {
            const StoryAnimationAsset *animation = animationAsset(upcomingImages[i]);
            if (!animation) {
                if (!upcomingNeeded(future,&futureCount,localizedResource(upcomingImages[i]))) break;
                continue;
            }
            if (animation->kind == STORY_ANIM_FIREWORKS &&
                !upcomingNeeded(future,&futureCount,AUX_BASE+FW_SPARKLE)) break;
            for (unsigned page = 0; page < animation->pages; ++page)
                if (!upcomingNeeded(future,&futureCount,ATLAS_BASE+animation->page+page)) break;
        }
    }
    const StoryResource *background = storyContentResource(state->background.current.resource);
    bool black = background && !strcmp(background->path,"romfs:/vfx/solid_black.t3x") &&
        state->background.current.opacity >= 1 &&
        (!state->background.next.resource || state->background.next.opacity <= 0) &&
        (!((state->timeFirst > 0 || state->timeSecond > 0) && state->timeBlack < 1)) &&
        !state->medicalActive && state->nvlOpacity <= 0 &&
        !(state->centered && state->text && state->text[0]) &&
        state->cover[0][0][1] <= 0 && state->cover[0][1][1] <= 0;
    for (unsigned i = 0; black && i < STORY_SPRITE_COUNT; ++i)
        black = (!state->sprites[i].current.resource || state->sprites[i].current.opacity <= 0) &&
                (!state->sprites[i].next.resource || state->sprites[i].next.opacity <= 0);
    return storyImageCachePrepare(required,count,future,futureCount,upcomingBlock,
        covered || black || state->cover[0][1][0] >= 1);
}

bool storyViewPrepare(const StorySnapshot *state) { return prepare(state,false); }
bool storyViewPrepareBlack(const StorySnapshot *state) { return prepare(state,true); }

static bool rectangle(float x, float y, float width, float height, float opacity, uint32_t rgba)
{
    return opacity <= 0 || rendererDraw(texture(AUX_BASE+SOLID), NULL, NULL, NULL,
        x, y, width, height, 0, opacity, rgba);
}

static bool auxiliaryPicture(unsigned image, float x, float y, float width, float height, float opacity, uint32_t rgba)
{
    return opacity <= 0 || rendererDraw(texture(AUX_BASE+image), NULL, NULL, NULL,
        x, y, width, height, 0, opacity, rgba);
}

unsigned storyViewShownResources(uint32_t *out, unsigned capacity)
{
    if (!out) return 0;
    const unsigned count = capacity < shownCount ? capacity : shownCount;
    memcpy(out, shownResources, count * sizeof *out);
    return count;
}

static bool visibleQuad(float x, float y, float width, float height, float angle)
{
    if (width <= 0 || height == 0) return false;
    const float w = width * .5f, h = fabsf(height) * .5f;
    const float dx = x + w - 200, dy = y + height * .5f - 120;
    if (!angle) return fabsf(dx) < 200 + w && fabsf(dy) < 120 + h;

    /* La imagen gira... comprobamos el rectángulo y el viewport sobre sus cuatro ejes, no sólo los bordes de siempre. */
    const float radians = angle * (3.14159265358979323846f / 180.0f);
    const float cosAngle = cosf(radians), sinAngle = sinf(radians);
    const float c = fabsf(cosAngle), s = fabsf(sinAngle);
    return fabsf(dx) < 200 + w * c + h * s && fabsf(dy) < 120 + w * s + h * c &&
           fabsf(dx * cosAngle + dy * sinAngle) < w + 200 * c + 120 * s &&
           fabsf(dy * cosAngle - dx * sinAngle) < h + 200 * s + 120 * c;
}

static void noteShown(uint32_t resource, float opacity, float x, float y, float width, float height, float angle)
{
    if (!recordShown || !resource || !(opacity > 0) || shownCount == STORY_SHOWN_RESOURCES_MAX ||
        !visibleQuad(x,y,width,height,angle)) return;
    for (unsigned i = 0; i < shownCount; ++i)
        if (shownResources[i] == resource) return;
    shownResources[shownCount++] = resource;
}

static void notePose(const StoryImage *pose, const RenderTexture *image, float offset, float angle)
{
    if (image) noteShown(pose->resource,pose->opacity,pose->x+offset,pose->y,pose->width,pose->height,angle);
}

static bool drawPose(const StoryImage *pose, const RenderTexture *picture,
                     const Tex3DS_SubTexture *crop, float offset, float angle)
{
    if (!pose->resource || pose->opacity <= 0) return true;
    const bool ok = picture && rendererDrawRotated(picture,crop,NULL,NULL,pose->x+offset,pose->y,
                                                   pose->width,pose->height,angle,0,pose->opacity,0xffffffffu);
    if (ok) notePose(pose,picture,offset,angle);
    return ok;
}

static bool motionOffset(uint32_t resource,float clock,float *x,float *y)
{
    bool moving = false;
    for (unsigned i=0;STORY_BOUNCES[i].resource;++i) if (STORY_BOUNCES[i].resource==resource) {
        const StoryBounceAsset *bounce=&STORY_BOUNCES[i];
        const float phase=unit(clock/bounce->seconds);
        *y-=bounce->amplitude*(1-fabsf(sinf(phase*3.14159265359f*bounce->cycles)));
        moving = phase < 1;
    }
    for (unsigned i=0;i<sizeof STORY_TREMBLES/sizeof *STORY_TREMBLES;++i) if (resource && STORY_TREMBLES[i]==resource) {
        /* Una sola tirada por frame lógico... al cargar y en ambos ojos tiene que salir el mismo azar. */
        const uint32_t tick=(uint32_t)floorf(fmodf(clock,65536)*60);
        uint32_t seed=resource ^ tick*UINT32_C(0x9e3779b9);
        seed^=seed<<13; seed^=seed>>17; seed^=seed<<5;
        const float jitter=(float)(seed%3u)-1;
        *x+=sinf(fmodf(clock,1)*125.663706144f)*.4f+jitter*.08f;
        *y-=jitter*.048f;
        return true;
    }
    return moving;
}

static bool steamImage(const StoryImage *value,float clock,float eye)
{
    if (!value->resource || value->opacity <= 0) return true;
    const float phase=fmodf(clock+(value->resource==STORY_STEAM2_RESOURCE ? 4.75f : 0),6);
    const unsigned frame=(unsigned)(phase/2);
    const float mix=unit((phase-(float)frame*2-1.5f)/.5f);
    const unsigned next=(frame+1)%3;
    const RenderTexture *a = texture(AUX_BASE+STEAM1+(mix>=1?next:frame));
    const float x = 200+value->x-value->width/2+eye, y = 120-value->y-value->height/2;
    const bool ok = rendererDraw(a,NULL,mix>0 && mix<1 ? texture(AUX_BASE+STEAM1+next) : NULL,NULL,
                                 x,y,value->width,value->height,mix,value->opacity,0xffffffffu);
    if (ok && a) noteShown(value->resource,value->opacity,x,y,value->width,value->height,0);
    return ok;
}

static bool atlasFrame(const StoryAnimationAsset *animation, const StoryImage *pose, float offset,
                       unsigned first, unsigned next, float mix, float alpha, bool sparkle, float angle)
{
    if (!(alpha > 0)) return true;
    if (mix >= 1) { first = next; mix = 0; }
    const StoryAnimationFrame *frame = &STORY_ANIMATION_FRAMES[animation->first+first];
    const RenderTexture *a = texture(ATLAS_BASE+frame->page);
    if (!a) return false;
    const Tex3DS_SubTexture cropA = rendererSubRect(a,frame->u,frame->v,frame->w,frame->h);
    const float sx = pose->width/animation->width, sy = pose->height/animation->height;
    const float x = pose->x+offset+frame->x*sx, y = pose->y+frame->y*sy;
    const float width = frame->width*sx, height = frame->height*sy;
    if (sparkle) {
        const RenderTexture *mask = texture(AUX_BASE+FW_SPARKLE);
        if (!mask) return false;
        const Tex3DS_SubTexture cropMask = rendererSubRect(mask,frame->x,frame->y,frame->width,frame->height);
        const bool ok = rendererDrawDissolve(a,&cropA,mask,&cropMask,x,y,width,height,alpha,32,false,pose->opacity,0xffffffffu);
        if (ok) noteShown(pose->resource,pose->opacity,x,y,width,height,0);
        return ok;
    }
    const RenderTexture *b = NULL;
    Tex3DS_SubTexture cropB = {0};
    if (mix > 0) {
        const StoryAnimationFrame *other = &STORY_ANIMATION_FRAMES[animation->first+next];
        b = texture(ATLAS_BASE+other->page);
        if (!b) return false;
        cropB = rendererSubRect(b,other->u,other->v,other->w,other->h);
    }
    const float opacity = alpha*pose->opacity;
    const bool ok = rendererDrawRotated(a,&cropA,b,b?&cropB:NULL,x,y,width,height,angle,mix,opacity,0xffffffffu);
    if (ok) noteShown(pose->resource,opacity,x,y,width,height,angle);
    return ok;
}

static uint32_t effectRandom(uint32_t value)
{
    value ^= value >> 16; value *= UINT32_C(0x7feb352d);
    value ^= value >> 15; value *= UINT32_C(0x846ca68b);
    return value ^ (value >> 16);
}

static bool animatedImage(const StoryAnimationAsset *animation, const StoryImage *pose, float clock, float offset, float angle)
{
    if (pose->opacity <= 0) return true;
    if (animation->kind == STORY_ANIM_EPIC)
        return atlasFrame(animation,pose,offset,0,1,unit((clock-.2f)/1.8f),1,false,angle);
    if (animation->kind == STORY_ANIM_CROWD) {
        const float phase = fmodf(clock,3.9f)/1.3f;
        const unsigned frame = (unsigned)phase%animation->count;
        const float mix = unit(((phase-floorf(phase))*1.3f-1)/.3f);
        return atlasFrame(animation,pose,offset,frame,(frame+1)%animation->count,mix,1,false,angle);
    }
    const bool hanako = animation->kind == STORY_ANIM_HANAKO_FW;
    const float period = hanako ? 12.05f : 10.2f;
    bool ok = true;
    // La ráfaga repite sus elecciones si redibujamos o volvemos al mismo reloj.
    for (unsigned i = 0; i < animation->count; ++i) {
        const float local = clock-.27f*(float)i;
        if (local < 0) continue;
        const unsigned episode = (unsigned)floorf(local/period);
        const uint32_t draw = effectRandom(animation->resource ^ (i+1)*UINT32_C(0x9e3779b9) ^ episode);
        const float uniform = (float)((draw & UINT32_C(0xffff))+1u)/65536.0f;
        const float wait = .2f*floorf(logf(uniform)/-.0645385211f);
        if (wait+3.4f > period) continue;
        const float age = fmodf(local,period)-wait;
        if (age < 0 || age >= 3.4f) continue;
        const float blendIn = unit((age-(hanako?.05f:.2f))/.2f);
        const float fall = 1-unit((age-(hanako?.04f:.4f))/3);
        const float flash = .4f*unit(age/.04f)*(1-blendIn)*(hanako?fall:1);
        if (flash > 0) ok = rectangle(pose->x,pose->y,pose->width,pose->height,
                                      flash*pose->opacity,0xffffffffu) && ok;
        if (!(blendIn > 0 && fall > 0)) continue;
        if (animation->kind == STORY_ANIM_FIRESHINE) {
            const uint32_t color = STORY_ANIMATION_FRAMES[animation->first+i].color;
            ok = rectangle(pose->x,pose->y,pose->width,pose->height,
                           blendIn*fall*pose->opacity,color) && ok;
        } else {
            const bool sparkle = !hanako && age > .4f && (draw & UINT32_C(0x10000));
            ok = atlasFrame(animation,pose,offset,i,i,0,blendIn*fall,sparkle,angle) && ok;
        }
    }
    return ok;
}

static float atlProgress(unsigned curve, float p)
{
    if (curve==STORY_CURVE_EASE) return .5f-.5f*cosf(3.14159265359f*p);
    if (curve==STORY_CURVE_EASE_IN) return sinf(1.57079632679f*p);
    if (curve==STORY_CURVE_EASE_OUT) return 1-cosf(1.57079632679f*p);
    if (curve==STORY_CURVE_ACDC) return acdcWarp(p);
    return p;
}

static bool atlasTransform(StoryImage *pose, float clock, float *angle)
{
    const StoryAtlAsset *track;
    for (track = STORY_ATL; track->resource; ++track)
        if (track->resource == pose->resource) break;
    if (!track->resource) return false;
    const StoryAtlFrame *points = &STORY_ATL_FRAMES[track->first];
    unsigned index = 0;
    while (index+1 < track->count && clock >= points[index+1].time) ++index;
    const StoryAtlFrame *a = &points[index], *b = index+1 < track->count ? a+1 : a;
    const float p = b == a || b->time <= a->time ? 0 : atlProgress(a->curve,unit((clock-a->time)/(b->time-a->time)));
    const float zoom = a->zoom+(b->zoom-a->zoom)*p;
    pose->width *= zoom; pose->height *= zoom;
    pose->opacity *= a->alpha+(b->alpha-a->alpha)*p;
    pose->x += a->dx+(b->dx-a->dx)*p;
    pose->y += a->dy+(b->dy-a->dy)*p;
    *angle = a->degrees+(b->degrees-a->degrees)*p;
    if (b == a && track->rotatePeriod > 0)
        *angle += fmodf(fmaxf(0,clock-a->time),track->rotatePeriod)*(a->degrees-points->degrees)/track->rotatePeriod;
    return b != a || zoom != 1 || *angle != 0 || track->rotatePeriod > 0;
}

static bool characterPose(const StoryImage *pose)
{
    if (!pose->resource || pose->opacity <= 0) return true;
    const StoryResource *resource = storyContentResourceForLanguage(pose->resource,currentLanguage);
    return resource && resource->path &&
        strncmp(resource->path,"romfs:/sprites/",sizeof "romfs:/sprites/"-1) == 0;
}

static bool backgroundPlane(const StoryImage *pose)
{
    if (!pose->resource || pose->opacity <= 0) return false;
    for (unsigned i=0;STORY_BACKGROUND_PLANE_RESOURCES[i];++i)
        if (STORY_BACKGROUND_PLANE_RESOURCES[i] == pose->resource) return true;
    return false;
}

static bool closePose(uint32_t resource)
{
    if (!resource) return false;
    for (unsigned i = 0; STORY_CLOSE_POSE_RESOURCES[i]; ++i)
        if (STORY_CLOSE_POSE_RESOURCES[i] == resource) return true;
    return false;
}

static float spriteOffset(const StoryImage poses[2], float eye, bool snap)
{
    if (!eye || (snap && eye > 0)) return 0;
    const float current = poses[0].resource ? poses[0].opacity : 0;
    const float next = poses[1].resource ? poses[1].opacity : 0;
    const float total = current + next;
    const float closeWeight = total > 0 ?
        ((closePose(poses[0].resource) ? current : 0) + (closePose(poses[1].resource) ? next : 0)) / total : 0;
    if (!snap) return eye * (1 + closeWeight);

    // El izquierdo se queda en su sitio 2D... el derecho mezcla sólo los dos extremos nítidos.
    const float gap = 2 * fabsf(eye);
    const float normalGap = floorf(gap + .5f), closeGap = floorf(2 * gap + .5f);
    return -(normalGap + (closeGap - normalGap) * closeWeight);
}

static const StoryLayerLink *layerLink(uint32_t resource)
{
    const StoryLayerLink *link = STORY_LAYER_LINKS;
    while (link->resource && link->resource != resource) ++link;
    return link;
}

static bool backgroundOccludes(const StoryLayer *background, uint32_t occluder)
{
    return occluder && ((background->current.resource == occluder && background->current.opacity > 0) ||
                        (background->next.resource == occluder && background->next.opacity > 0));
}

static float linkedClock(const StorySnapshot *state, uint32_t resource, float fallback)
{
    if (!resource) return fallback;
    for (unsigned i = 0; i <= STORY_SPRITE_COUNT; ++i) {
        const StoryLayer *source = i ? &state->sprites[i-1] : &state->background;
        if (source->current.resource == resource) return source->clock;
        if (source->next.resource == resource) return source->nextClock;
    }
    return fallback;
}

static bool layer(const StorySnapshot *state, const StoryLayer *value, float eye, bool spriteLayer)
{
    if (!value->current.resource && !value->next.resource) return true;
    StoryImage original[2]={value->current,value->next};
    const StoryLayerLink *links[2]={layerLink(original[0].resource),layerLink(original[1].resource)};
    for (unsigned i=0;i<2;++i)
        if (backgroundOccludes(&state->background,links[i]->occluder)) original[i]=(StoryImage){0};
    if (!original[0].resource && !original[1].resource) return true;
    const bool currentMoving=motionOffset(original[0].resource,value->clock,&original[0].x,&original[0].y);
    const bool nextMoving=motionOffset(original[1].resource,value->nextClock,&original[1].x,&original[1].y);
    StoryImage geometry[2]={original[0],original[1]};
    const bool cropped[2]={original[0].resource && value->cropped,original[1].resource && value->nextCropped};
    const float clock[2]={value->clock,value->nextClock};
    const RenderTexture *textures[2]={texture(original[0].resource),texture(original[1].resource)};
    const StoryAnimationAsset *animations[2]={animationAsset(original[0].resource),animationAsset(original[1].resource)};
    Tex3DS_SubTexture crop[2]={{0}};
    float angle[2]={0};
    bool atlMoving=false;
    for (unsigned i=0;i<2;++i) {
        StoryImage *pose=&geometry[i];
        if (cropped[i]) {
            if (textures[i]) crop[i]=rendererSubRect(textures[i],pose->x,pose->y,pose->width,pose->height);
            pose->x=pose->y=0;
            pose->width=400; pose->height=240;
        }
        const float atlClock=linkedClock(state,links[i]->clockSource,clock[i]);
        atlMoving=atlasTransform(pose,atlClock,&angle[i]) || atlMoving;
    }
    const bool snap=spriteLayer && !value->movingGeometry && !cropped[0] && !cropped[1] &&
        !currentMoving && !nextMoving && !atlMoving && characterPose(&original[0]) && characterPose(&original[1]);
    const bool screen = original[0].resource == STORY_FW_SCREEN_RESOURCE || original[1].resource == STORY_FW_SCREEN_RESOURCE;
    const float offset=screen ? 0 : spriteLayer ? spriteOffset(geometry,eye,snap) : eye;
    for (unsigned i=0;i<2;++i) {
        StoryImage *pose=&geometry[i];
        if (snap && textures[i] &&
            fabsf(pose->width-textures[i]->sub.width)<=.5f &&
            fabsf(pose->height-textures[i]->sub.height)<=.5f) {
            pose->width=textures[i]->sub.width;
            pose->height=textures[i]->sub.height;
        }
        pose->x=200+pose->x-pose->width/2;
        pose->y=120-pose->y-pose->height/2;
        if (snap) {
            pose->x=floorf(pose->x+.5f);
            pose->y=floorf(pose->y+.5f);
        }
    }
    if (animations[0] || animations[1] || steamResource(original[0].resource) || steamResource(original[1].resource)) {
        bool ok = true;
        for (unsigned i=0;i<2;++i) {
            if (animations[i]) ok = animatedImage(animations[i],&geometry[i],clock[i],offset,angle[i]) && ok;
            else if (steamResource(original[i].resource)) ok = steamImage(&original[i],clock[i],eye) && ok;
            else ok = drawPose(&geometry[i],textures[i],cropped[i]?&crop[i]:NULL,offset,angle[i]) && ok;
        }
        return ok;
    }
    const StoryImage *a = &geometry[0], *b = &geometry[1];
    if (a->resource && b->resource && a->x == b->x && a->y == b->y &&
        a->width == b->width && a->height == b->height && angle[0] == angle[1]) {
        const float opacity = a->opacity+b->opacity;
        if (opacity <= 0) return true;
        const bool ok = rendererDrawRotated(textures[0], cropped[0]?&crop[0]:NULL, textures[1], cropped[1]?&crop[1]:NULL,
            a->x+offset, a->y, a->width, a->height,
            angle[0], b->opacity/opacity, fminf(1,opacity), 0xffffffffu);
        if (ok) {
            notePose(a,textures[0],offset,angle[0]);
            notePose(b,textures[1],offset,angle[1]);
        }
        return ok;
    }
    if (!a->resource || !b->resource || a->opacity <= 0 || b->opacity <= 0 || angle[0] || angle[1])
        return drawPose(a,textures[0],cropped[0]?&crop[0]:NULL,offset,angle[0]) &&
               drawPose(b,textures[1],cropped[1]?&crop[1]:NULL,offset,angle[1]);
    if (!textures[0] || !textures[1]) return false;
    const float left[2] = {a->x,b->x};
    const float top[2] = {a->y,b->y};
    const float widths[2] = {a->width,b->width}, heights[2] = {a->height,b->height};
    float xs[4] = {left[0],left[0]+widths[0],left[1],left[1]+widths[1]};
    float ys[4] = {top[0],top[0]+heights[0],top[1],top[1]+heights[1]};
    for (unsigned i = 0; i < 4; ++i) for (unsigned j = i+1; j < 4; ++j) {
        if (xs[j] < xs[i]) { const float temp=xs[i];xs[i]=xs[j];xs[j]=temp; }
        if (ys[j] < ys[i]) { const float temp=ys[i];ys[i]=ys[j];ys[j]=temp; }
    }
    bool ok = true;
    // Donde se juntan contamos el borde una sola vez... si no, sale más oscuro de regalo.
    for (unsigned y = 0; y < 3; ++y) for (unsigned x = 0; x < 3; ++x) {
        const float w=xs[x+1]-xs[x], h=ys[y+1]-ys[y];
        if (w <= 0 || h <= 0) continue;
        const float mx=xs[x]+w/2, my=ys[y]+h/2;
        bool inside[2];
        Tex3DS_SubTexture rectangles[2] = {{0}};
        for (unsigned i = 0; i < 2; ++i) {
            inside[i] = mx >= left[i] && mx < left[i]+widths[i] &&
                        my >= top[i] && my < top[i]+heights[i];
            if (!inside[i]) continue;
            const float sourceWidth=cropped[i]?original[i].width:textures[i]->sub.width;
            const float sourceHeight=cropped[i]?original[i].height:textures[i]->sub.height;
            const float sourceX=cropped[i]?original[i].x:0, sourceY=cropped[i]?original[i].y:0;
            const float sx=sourceX+fmaxf(0,(xs[x]-left[i])*sourceWidth/widths[i]);
            const float sy=sourceY+fmaxf(0,(ys[y]-top[i])*sourceHeight/heights[i]);
            const float sw=fminf(sourceX+sourceWidth-sx,w*sourceWidth/widths[i]);
            const float sh=fminf(sourceY+sourceHeight-sy,h*sourceHeight/heights[i]);
            rectangles[i] = rendererSubRect(textures[i],sx,sy,sw,sh);
            if (!rectangles[i].width) rectangles[i].width=1;
            if (!rectangles[i].height) rectangles[i].height=1;
        }
        if (!inside[0] && !inside[1]) continue;
        if (inside[0] && inside[1]) {
            const float opacity=a->opacity+b->opacity;
            ok=rendererDraw(textures[0],&rectangles[0],textures[1],&rectangles[1],
                xs[x]+offset,ys[y],w,h,b->opacity/opacity,fminf(1,opacity),0xffffffffu) && ok;
        } else {
            const unsigned i=inside[0]?0u:1u;
            ok=rendererDraw(textures[i],&rectangles[i],NULL,NULL,xs[x]+offset,ys[y],w,h,0,
                i?b->opacity:a->opacity,0xffffffffu) && ok;
        }
    }
    if (ok) {
        notePose(a,textures[0],offset,0);
        notePose(b,textures[1],offset,0);
    }
    return ok;
}

static bool covers(const StorySnapshot *state, unsigned screen, unsigned plane)
{
    const float width = screen ? 320.0f : 400.0f;
    return rectangle(0, 0, width, 240, state->cover[screen][plane][0], 0xff000000u) &&
           rectangle(0, 0, width, 240, state->cover[screen][plane][1], 0xffffffffu);
}

static bool hospitalPetals(const StoryImage *background, float time, float eye)
{
    if (background->resource != STORY_HOSPITAL_BACKGROUND_RESOURCE || background->opacity <= 0) return true;
    const RenderTexture *petals = texture(AUX_BASE+HOSPITAL_PETALS), *window = texture(AUX_BASE+HOSPITAL_WINDOW);
    if (!petals || !window) return false;
    const float width = background->width, height = background->height;
    const float left = 200+background->x-width/2+eye, top = 120-background->y-height/2;
    bool ok = true;
    // El reloj que guardamos y las semillas fijas dejan la misma lluvia al cargar y en ambos ojos... si no, qué mareo XD.
    for (unsigned i = 0; i < 80; ++i) {
        const uint32_t seed = i*1103515245u+12345u;
        const float vx = 100+(float)((seed >> 8)%51u), vy = 135+(float)((seed >> 16)%136u);
        const float x = (fmodf((float)(seed%1920u)+time*vx,1940)-20)*(width/1920);
        const float y = (fmodf((float)((seed >> 4)%1080u)+time*vy,1100)-20)*(height/1080);
        const float petalWidth = 20*(width/1920), petalHeight = 20*(height/1080);
        const float l = fmaxf(0,x), t = fmaxf(0,y), r = fminf(width,x+petalWidth), b = fminf(height,y+petalHeight);
        if (r <= l || b <= t) continue;
        const unsigned frame = (unsigned)floorf(time*4+(float)i*.17f)&1u;
        const float sx = (float)frame*20+(l-x)*20/petalWidth, sy = (t-y)*20/petalHeight;
        Tex3DS_SubTexture petal = rendererSubRect(petals,sx,sy,
            fminf((float)(frame+1)*20-sx,(r-l)*20/petalWidth),fminf(20-sy,(b-t)*20/petalHeight));
        const float mx = l*window->sub.width/width, my = t*window->sub.height/height;
        Tex3DS_SubTexture mask = rendererSubRect(window,mx,my,
            fminf(window->sub.width-mx,(r-l)*window->sub.width/width),
            fminf(window->sub.height-my,(b-t)*window->sub.height/height));
        // Tex3DS guarda el tamaño entero... las UV conservan también esos bordes subpíxel.
        if (!petal.width) petal.width = 1;
        if (!petal.height) petal.height = 1;
        if (!mask.width) mask.width = 1;
        if (!mask.height) mask.height = 1;
        ok = rendererDrawProduct(petals,&petal,window,&mask,left+l,top+t,r-l,b-t,background->opacity) && ok;
    }
    return ok;
}

static uint32_t randomNumber(uint32_t *seed)
{
    *seed = *seed * 1664525u + 1013904223u;
    return *seed;
}

static bool medicalText(const StorySnapshot *state, float eye)
{
    if (!state->medicalActive) return true;
    if (!medicalPrepared || medicalSeed != state->medicalSeed) {
        medicalSeed = state->medicalSeed;
        uint32_t seed = medicalSeed;
        for (unsigned i = 0; i < STORY_MEDICAL_WORDS*5; ++i) medical[i].word = i%STORY_MEDICAL_WORDS;
        for (unsigned i = STORY_MEDICAL_WORDS*5-1; i > 0; --i) {
            const unsigned j = randomNumber(&seed) % (i+1), word = medical[i].word;
            medical[i].word = medical[j].word; medical[j].word = word;
        }
        for (unsigned i = 0; i < STORY_MEDICAL_WORDS*5; ++i) {
            medical[i].x = (float)(randomNumber(&seed)%3841u)*(400.0f/1920.0f);
            medical[i].y = (float)(randomNumber(&seed)%1081u)*(240.0f/1080.0f);
            medical[i].size = 30u + randomNumber(&seed)%71u;
        }
        medicalPrepared = true;
    }
    bool ok = rectangle(0,0,400,240,1,0xffffffffu);
    const unsigned language = state->language == MENU_EN ? MENU_EN : MENU_ES;
    const RenderTexture *atlas = texture(AUX_BASE+(language == MENU_EN ? MEDICAL_EN : MEDICAL_ES));
    if (!atlas) return false;
    const float pan = -400*sinf(unit(state->medicalTime/25)*1.57079632679f);
    for (unsigned i = 0; i < STORY_MEDICAL_WORDS*5; ++i) {
        const float age = state->medicalTime - (float)i*(22.0f/(STORY_MEDICAL_WORDS*5));
        if (age < 0) break;
        const MedicalWord *word = &medical[i];
        const StoryMedicalRect *placed = &STORY_MEDICAL_RECTS[language][word->word];
        const float scale = (7.0f + ((float)word->size-30.0f)*(32.0f/70.0f))/22.0f;
        const float width = placed->width*scale, height = placed->height*scale;
        const float x = word->x+pan-width/2+.5f*eye, y = word->y-height/2;
        if (x+width <= 0 || x >= 400 || y+height <= 0 || y >= 240) continue;
        const Tex3DS_SubTexture rect = rendererSubRect(atlas, placed->x, placed->y, placed->width, placed->height);
        ok = rendererDraw(atlas,&rect,NULL,NULL,x,y,width,height,0,unit(age),0xffffffffu) && ok;
    }
    return ok;
}

static const MenuGlyph *nvlGlyph(uint32_t codepoint)
{
    for (unsigned i = 0; i < MENU_GLYPH_COUNT; ++i)
        if (MENU_FONT14_GLYPHS[i].codepoint == codepoint) return &MENU_FONT14_GLYPHS[i];
    return NULL;
}

static float glyphAdvance(uint32_t codepoint)
{
    const MenuGlyph *glyph = nvlGlyph(codepoint);
    return glyph ? glyph->advance : -1;
}

// Medimos hasta aquí... las letras llevan su cuenta aparte.
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static bool storyNvlOrigins(const StorySnapshot *state)
{
    const unsigned count = state->nvlReserveCount;
    if (!count || count > STORY_NVL_LINES || state->nvlCount > count) return false;
    bool cached = nvlLayout.valid && nvlLayout.id == state->nvlLayoutId &&
                  nvlLayout.language == state->language && nvlLayout.count == count;
    for (unsigned i = 0; cached && i < count; ++i)
        cached = nvlLayout.text[i] == state->nvlText[i] && nvlLayout.authoredY[i] == state->nvlY[i] &&
                 nvlLayout.declared[i] == state->nvlDeclaredLines[i];
    if (cached) return true;
    float origins[STORY_NVL_LINES], y = 0, top = 240, bottom = 0;
    bool hasInk = false;
    for (unsigned i = 0; i < count; ++i) {
        if (!state->nvlText[i] || !state->nvlDeclaredLines[i] || !isfinite(state->nvlY[i])) return false;
        if (i) {
            const float gap = state->nvlY[i - 1] - state->nvlY[i] -
                              state->nvlDeclaredLines[i - 1] * (float)MENU_FONT14_LINE_HEIGHT;
            if (gap < 0 || !isfinite(gap)) return false;
            y += gap;
        }
        origins[i] = y;
        TextLayout layout;
        if (!textLayoutBuild(&layout, state->nvlText[i], 380, MENU_FONT14_LINE_HEIGHT, 16, glyphAdvance)) return false;
        for (size_t j = 0; j < layout.count; ++j) {
            const TextGlyph *placed = &layout.glyphs[j];
            const MenuGlyph *glyph = nvlGlyph(placed->codepoint);
            if (!glyph) return false;
            if (!glyph->width || !glyph->height) continue;
            const float glyphTop = y + placed->y + glyph->offset_y;
            if (!hasInk || glyphTop < top) top = glyphTop;
            if (!hasInk || glyphTop + glyph->height > bottom) bottom = glyphTop + glyph->height;
            hasInk = true;
        }
        y += layout.lines * (float)MENU_FONT14_LINE_HEIGHT;
    }
    const float height = hasInk ? bottom - top : y;
    if (height > 240) return false;
    const float shift = (240 - height) / 2 - (hasInk ? top : 0);
    nvlLayout.valid = true; nvlLayout.id = state->nvlLayoutId;
    nvlLayout.language = state->language; nvlLayout.count = count;
    for (unsigned i = 0; i < count; ++i) {
        nvlLayout.text[i] = state->nvlText[i]; nvlLayout.authoredY[i] = state->nvlY[i];
        nvlLayout.declared[i] = state->nvlDeclaredLines[i]; nvlLayout.origins[i] = origins[i] + shift;
    }
    return true;
}

static bool nvlText(const StorySnapshot *state, float eye)
{
    if (state->nvlOpacity <= 0) return true;
    if (state->nvlCount && !storyNvlOrigins(state)) return false;
    bool ok = auxiliaryPicture(NVL,0,0,400,240,state->nvlOpacity,0xffffffffu);
    for (unsigned i = 0; i < state->nvlCount; ++i)
        ok = menuViewText(state->nvlText[i],10,nvlLayout.origins[i],380,false,
            state->nvlOpacity,false,0xffffffffu,eye,state->nvlVisible[i]) && ok;
    return ok;
}

static bool timePicture(unsigned image,float progress,float eye)
{
    const RenderTexture *picture = texture(AUX_BASE+image);
    if (!picture) return false;
    // El barrido se queda fijo... este margen deja mover el logo sin destapar sus bordes.
    const float sourceX = image == TIME_BLACK ? 0 : 1 - .5f*eye;
    const Tex3DS_SubTexture crop = rendererSubRect(picture,sourceX,80,400,240);
    if (progress >= 1)
        return rendererDraw(picture,&crop,NULL,NULL,0,0,400,240,0,1,0xffffffffu);
    const RenderTexture *clock = texture(AUX_BASE+CLOCK);
    if (!clock) return false;
    return rendererDrawDissolve(picture,&crop,clock,NULL,0,0,400,240,progress,8,false,1,0xffffffffu);
}

static bool choices(const StorySnapshot *state, float eye)
{
    bool ok = true;
    /* El botón mide 389x24 como en game.unity... DecisionManager centra el grupo con pasos de 30 px. */
    const float firstY = 120 - 15 * (float)(state->optionCount ? state->optionCount-1 : 0);
    for (unsigned i = 0; i < state->optionCount; ++i) {
        const float y = firstY + (float)i*30;
        const float alpha = state->decisionOpacity * (i == state->selected ? 1 : .5f);
        ok = auxiliaryPicture(BUTTON,5.5f+1.5f*eye,y-12,389,24,alpha,0xffffffffu) && ok;
        ok = menuViewText(state->options[i],5.5f,y-8,389,false,alpha,true,
                          0xff323232u,eye,SIZE_MAX) && ok;
    }
    return ok;
}

bool storyViewTop(const StorySnapshot *state, float eye)
{
    if (eye >= 0) shownCount = 0;
    if (!state) return false;
    const unsigned before = shownCount;
    recordShown = !state->medicalActive && state->cover[0][0][0] < 1 && state->cover[0][0][1] < 1 &&
                  state->cover[0][1][0] < 1 && state->cover[0][1][1] < 1 &&
                  state->eyes < 1 && state->shutters < 1 && state->hands < 1 &&
                  state->timeSecond < 1 && state->timeBlack < 1;
    bool ok = true;
    // El logo y el negro ya lo tapan todo... los relojes siguen andando fuera de este dibujo.
    if (state->timeSecond < 1 && state->timeBlack < 1) {
        /* El campo médico ya deja todo el escenario blanco y opaco... no lo dibujamos otra vez por deporte. */
        if (!state->medicalActive) {
            ok = rectangle(0,0,400,240,1,0xff000000u);
            const float backgroundEye = -1.25f*eye;
            ok = layer(state,&state->background,backgroundEye,false) && ok;
            ok = hospitalPetals(&state->background.current,state->visualTime,backgroundEye) && ok;
            ok = hospitalPetals(&state->background.next,state->visualTime,backgroundEye) && ok;
            for (unsigned order=0;order<STORY_SPRITE_COUNT;++order)
                for (unsigned i=0;i<STORY_SPRITE_COUNT;++i) if (state->sprites[i].order==order) {
                    const StoryLayer *sprite = &state->sprites[i];
                    const bool attached = backgroundPlane(&sprite->current) || backgroundPlane(&sprite->next);
                    ok = layer(state,sprite,attached ? backgroundEye : .5f*eye,!attached) && ok;
                }
            ok = choices(state,eye) && ok;
            ok = covers(state,0,0) && ok;
        }
        ok = medicalText(state,eye) && ok;
        if (state->hands >= 1)
            ok = rectangle(0,0,400,240,1,0xff000000u) && ok;
        else if (state->hands > 0)
            ok = rendererDrawMaskRamp(texture(AUX_BASE+HANDS),0,0,400,240,state->hands,256,true) && ok;
        ok = nvlText(state,eye) && ok;
        if (state->eyes >= 1) {
            /* A puede cerrar antes de que la máscara esté precargada... al final pintamos negro sólido y seguimos. */
            ok = rectangle(0,0,400,240,1,0xff000000u) && ok;
        } else if (state->eyes > 0) {
            ok = rendererDrawMaskRamp(texture(AUX_BASE+(state->eyesOpening ? EYES_OPEN : EYES_CLOSE)),
                                      0,0,400,240,state->eyes,64,false) && ok;
        }
        if (state->shutters >= 1) {
            ok = rectangle(0,0,400,240,1,0xff000000u) && ok;
        } else if (state->shutters > 0) {
            ok = rendererDrawMaskRamp(texture(AUX_BASE+SHUTTERS),0,0,400,240,
                                      state->shutters,8,state->shuttersOpening) && ok;
        }
    }
    if (state->timeFirst > 0 && state->timeSecond < 1 && state->timeBlack < 1)
        ok = timePicture(TIME_FIRST,state->timeFirst,eye) && ok;
    if (state->timeSecond > 0 && state->timeBlack < 1)
        ok = timePicture(TIME_SECOND,state->timeSecond,eye) && ok;
    if (state->timeBlack > 0)
        ok = timePicture(TIME_BLACK,state->timeBlack,0) && ok;
    ok = covers(state,0,1) && ok;
    if (state->centered && state->text && state->text[0]) {
        TextLayout layout;
        if (textLayoutBuild(&layout,state->text,380,MENU_FONT14_LINE_HEIGHT,12,glyphAdvance))
            ok = menuViewText(state->text,10,(240-layout.lines*MENU_FONT14_LINE_HEIGHT)/2.0f,380,
                false,1,true,0xffffffffu,eye,state->visibleGlyphs) && ok;
        else ok = false;
    }
    recordShown = false;
    if (!ok) shownCount = before;
    return ok;
}

static uint32_t speakerColor(const char *speaker)
{
    if (!speaker) return 0xffffffffu;
    if (!strcmp(speaker,"Hisao")) return 0xff769262u;
    if (!strcmp(speaker,"Misha")) return 0xff9f80ffu;
    if (!strcmp(speaker,"Shizune")) return 0xffeead72u;
    if (!strcmp(speaker,"Hanako")) return 0xffbf7c89u;
    if (!strcmp(speaker,"Kenji")) return 0xff2a7cccu;
    if (!strcmp(speaker,"Yuuko")) return 0xff319e2cu;
    if (!strcmp(speaker,"Lilly")) return 0xffa0eaf9u;
    if (!strcmp(speaker,"Emi")) return 0xff7c8dffu;
    if (!strcmp(speaker,"Rin")) return 0xff4343b1u;
    if (!strcmp(speaker,"Cratobeta")) return 0xfffd854du;
    if (!strcmp(speaker,"Mutou") || !strcmp(speaker,"Nurse") || !strcmp(speaker,"Enfermero") ||
        !strcmp(speaker,"Doctor") || !strcmp(speaker,"Dad") || !strcmp(speaker,"Papá")) return 0xffffffffu;
    return 0xffffffffu;
}

#if defined(__GNUC__)
__attribute__((noinline))
#endif
static bool speakerStrike(const char *name, unsigned start, unsigned end, float x, float width,
                          float opacity, uint32_t color)
{
    TextLayout layout;
    if (!textLayoutBuild(&layout,name,width,MENU_FONT14_LINE_HEIGHT,16,glyphAdvance)) return false;
    float left[16],right[16] = {0};
    for (unsigned i = 0; i < 16; ++i) left[i] = width;
    for (size_t i = 0; i < layout.count; ++i) {
        const TextGlyph *g = &layout.glyphs[i];
        if (g->sourceIndex < start || g->sourceIndex >= end) continue;
        const unsigned row = (unsigned)(g->y/MENU_FONT14_LINE_HEIGHT);
        const float advance = glyphAdvance(g->codepoint);
        if (row >= 16 || advance < 0) return false;
        left[row] = fminf(left[row],g->x);
        right[row] = fmaxf(right[row],g->x+advance);
    }
    bool ok = true;
    for (unsigned row = 0; row < 16; ++row) if (right[row] > left[row])
        ok = rectangle(roundf(x+left[row]),49+(float)row*MENU_FONT14_LINE_HEIGHT+8,
                       roundf(right[row]-left[row]),1,opacity,color) && ok;
    return ok;
}

static bool speakerText(const char *value, float x, float width, float opacity)
{
    char name[256 + 2], colorName[32];
    const char *display = value ? value : "", *color = display;
    if (!strncmp(display,"C_",2)) {
        const char *dash = strchr(display+2,'-');
        if (!dash || dash-display-2 >= (ptrdiff_t)sizeof colorName) return false;
        const size_t bytes = (size_t)(dash-display-2);
        memcpy(colorName,display+2,bytes); colorName[bytes] = 0;
        color = colorName; display = dash+1;
    }
    unsigned used = 1, glyphs = 0, strikeStart = 0, strikeEnd = 0;
    name[0] = TEXT_BOLD_ON;
    bool marked = false, striking = false;
    while (*display) {
        if (!strncmp(display,"{s}",3)) {
            if (marked || striking) return false;
            marked = striking = true; strikeStart = glyphs; display += 3; continue;
        }
        if (!strncmp(display,"{/s}",4)) {
            if (!striking) return false;
            striking = false; strikeEnd = glyphs; display += 4; continue;
        }
        if (*display == TEXT_BOLD_ON || *display == TEXT_BOLD_OFF) { ++display; continue; }
        if (used+2 >= sizeof name) return false;
        if (!strncmp(display,"_SPACE_",7)) { name[used++] = ' '; ++glyphs; display += 7; continue; }
        const unsigned char byte = (unsigned char)*display++;
        name[used++] = (char)byte;
        if ((byte&0xc0u) != 0x80u) ++glyphs;
    }
    if (striking) return false;
    if (used > 1) name[used++] = TEXT_BOLD_OFF;
    else used = 0;
    name[used] = 0;
    const uint32_t rgba = speakerColor(color);
    bool ok = menuViewText(name,x,49,width,false,opacity,false,rgba,0,SIZE_MAX);
    if (marked) ok = speakerStrike(name,strikeStart,strikeEnd,x,width,opacity,rgba) && ok;
    return ok;
}

static bool doublespeak(const StorySnapshot *state)
{
    const char *name = state->speaker+4;
    const char *nameBreak = strchr(name,'|');
    const char *textBreak = state->text ? strstr(state->text,"\n\n") : NULL;
    char firstName[256], firstText[256];
    if (!nameBreak || !textBreak || nameBreak == name || !nameBreak[1] ||
        nameBreak-name >= (ptrdiff_t)sizeof firstName || textBreak-state->text >= (ptrdiff_t)sizeof firstText)
        return false;
    const size_t nameLength = (size_t)(nameBreak-name), textLength = (size_t)(textBreak-state->text);
    memcpy(firstName,name,nameLength); firstName[nameLength] = 0;
    memcpy(firstText,state->text,textLength); firstText[textLength] = 0;
    const RenderTexture *panel = texture(AUX_BASE+BOTTOM);
    if (!panel) return false;
    const Tex3DS_SubTexture title = rendererSubRect(panel,97,52,159,25);
    const Tex3DS_SubTexture body = rendererSubRect(panel,105,77,311,115);
    const float opacity = state->textboxOpacity;
    const size_t visible = state->visibleGlyphs ? SIZE_MAX : 0;
    bool ok = true;
    for (unsigned i = 0; i < 2; ++i) {
        const float x = 160.0f*i;
        ok = rendererDraw(panel,&title,NULL,NULL,x+1,44,152,25,0,opacity,0xffffffffu) && ok;
        ok = rendererDraw(panel,&body,NULL,NULL,x+9,69,147,115,0,opacity,0xffffffffu) && ok;
        ok = speakerText(i ? nameBreak+1 : firstName,x+10,140,opacity) && ok;
        ok = menuViewText(i ? textBreak+2 : firstText,x+14,77.5f,139,false,opacity,
                          false,0xffffffffu,0,visible) && ok;
    }
    return ok;
}

bool storyViewBottom(const StorySnapshot *state, MenuLanguage language)
{
    if (!state) return false;
    bool ok = menuViewPaperBottom();
    ok = covers(state,1,0) && ok;
    if (state->textboxOpacity > 0 && !state->centered && state->nvlOpacity <= 0) {
        if (state->speaker && !strncmp(state->speaker,"duo|",4)) {
            ok = doublespeak(state) && ok;
        } else {
            ok = auxiliaryPicture(BOTTOM,-96,-8,512,256,state->textboxOpacity,0xffffffffu) && ok;
            ok = speakerText(state->speaker,10,160,state->textboxOpacity) && ok;
            ok = menuViewText(state->text,14,77.5f,298,false,state->textboxOpacity,
                false,0xffffffffu,0,state->visibleGlyphs) && ok;
        }
    }
    ok = menuViewButtonPaper(texture(AUX_BASE+BUTTON), 12.5f, 195, 125, 30, 1, state->menuPressed) && ok;
    ok = menuViewText(menuText(language,MENU_TEXT_MENU_BUTTON),12.5f,201,125,
        false,1,true,0xff000000u,0,SIZE_MAX) && ok;
    return covers(state,1,1) && ok;
}

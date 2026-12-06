#include "story_migration.h"
#include "content/story.h"
#include <string.h>

#define PREVIOUS_REVISION UINT32_C(0x97633bed)
#define KSRE_REVISION UINT32_C(0x9ebfb5d7)
#define LAYOUT_REVISION UINT32_C(0x5792d9a4)
#define CURRENT_REVISION UINT32_C(0x139248e9)
#define PUBLISHED_V7_REVISION UINT32_C(0x69606f79)
#define MOTION_V7_REVISION UINT32_C(0x4ae8984d)
#define DEMO_V7_REVISION UINT32_C(0x5995c923)
#define INTRODUCE UINT32_C(0x9d9b727d)
#define QUESTION UINT32_C(0x63371854)

typedef struct { uint32_t id; const char *es, *en; } SceneCorrection;
#include "story_scene_corrections.h"

void storyUpdateSceneNames(GameSave *save)
{
    if (!save || save->sceneId != 2 || save->legacy || save->legacyPrologue) return;
    size_t low = 0, high = sizeof sceneCorrections / sizeof *sceneCorrections;
    while (low < high) {
        const size_t middle = low + (high - low) / 2;
        if (sceneCorrections[middle].id < save->story.nodeId) low = middle + 1;
        else high = middle;
    }
    if (low < sizeof sceneCorrections / sizeof *sceneCorrections && sceneCorrections[low].id == save->story.nodeId) {
        strcpy(save->sceneES, sceneCorrections[low].es);
        strcpy(save->sceneEN, sceneCorrections[low].en);
    }
}

typedef struct { uint32_t id, language, oldGlyphs, newGlyphs, oldInline, newInline; } TextChange;
// Estos deltas son de los dos BIN publicados... se contrastaron en build/host_ksre/text_progress_deltas.json, no están puestos al tanteo.
static const TextChange textChanges[] = {
    {UINT32_C(0x6db1b73f), 0u, 102u, 102u, 2u, 2u},
    {UINT32_C(0x7394d96b), 1u, 116u, 114u, 0u, 0u},
    {UINT32_C(0x46390047), 1u, 91u, 89u, 0u, 0u},
    {UINT32_C(0xfdab4e15), 1u, 151u, 149u, 0u, 0u},
    {UINT32_C(0x35957c30), 1u, 48u, 46u, 0u, 0u},
    {UINT32_C(0xac9c2d8a), 1u, 139u, 137u, 0u, 0u},
    {UINT32_C(0x5ce4b9fe), 1u, 10u, 8u, 0u, 0u},
    {UINT32_C(0x00cedaab), 1u, 134u, 132u, 0u, 0u},
    {UINT32_C(0x7e7fa616), 1u, 147u, 145u, 0u, 0u},
    {UINT32_C(0x69bf1f65), 1u, 83u, 81u, 0u, 0u},
    {UINT32_C(0x87b17e49), 1u, 31u, 29u, 0u, 0u},
    {UINT32_C(0x1063a7c1), 1u, 110u, 107u, 0u, 0u},
    {UINT32_C(0x772e5210), 1u, 101u, 99u, 0u, 0u},
    {UINT32_C(0xe94ac7b3), 1u, 92u, 90u, 0u, 0u},
    {UINT32_C(0xbadca258), 1u, 51u, 49u, 0u, 0u},
    {UINT32_C(0x618965ef), 1u, 21u, 19u, 0u, 0u},
    {UINT32_C(0x4ae85e0a), 1u, 74u, 72u, 0u, 0u},
    {UINT32_C(0xb7c1a292), 1u, 136u, 134u, 0u, 0u},
    {UINT32_C(0x5ea207a7), 1u, 51u, 49u, 0u, 0u},
    {UINT32_C(0x9b813548), 1u, 187u, 185u, 0u, 0u},
    {UINT32_C(0x1cfe91aa), 1u, 63u, 61u, 0u, 0u},
    {UINT32_C(0x317c6c47), 1u, 61u, 59u, 0u, 0u},
    {UINT32_C(0x6269dd44), 1u, 129u, 127u, 0u, 0u},
    {UINT32_C(0x0fb3546b), 1u, 183u, 179u, 0u, 0u},
    {UINT32_C(0x1873ed18), 1u, 73u, 71u, 0u, 0u},
    {UINT32_C(0xf110482d), 1u, 128u, 126u, 0u, 0u},
    {UINT32_C(0xe6374973), 1u, 10u, 8u, 0u, 0u},
    {UINT32_C(0xf69a3419), 1u, 122u, 120u, 0u, 0u},
    {UINT32_C(0x6f9365a3), 1u, 1u, 2u, 0u, 0u},
    {UINT32_C(0x18945535), 1u, 105u, 102u, 0u, 0u},
    {UINT32_C(0x21f7217e), 1u, 58u, 56u, 0u, 0u},
    {UINT32_C(0xd18fb50a), 1u, 85u, 83u, 0u, 0u},
    {UINT32_C(0xfdcf22d0), 1u, 43u, 41u, 0u, 0u},
    {UINT32_C(0xe4d41391), 1u, 21u, 19u, 0u, 0u},
    {UINT32_C(0xdbff71d9), 1u, 24u, 22u, 0u, 0u},
    {UINT32_C(0x4b406c48), 1u, 207u, 205u, 0u, 0u},
    {UINT32_C(0x525b5d09), 1u, 27u, 25u, 0u, 0u},
    {UINT32_C(0xf7bfe603), 1u, 61u, 59u, 0u, 0u},
    {UINT32_C(0x606d3f8b), 1u, 105u, 103u, 0u, 0u},
    {UINT32_C(0x7027facc), 1u, 74u, 72u, 0u, 0u},
    {UINT32_C(0xf0359a37), 1u, 154u, 152u, 0u, 0u},
    {UINT32_C(0xfeee1205), 1u, 189u, 187u, 0u, 0u},
    {UINT32_C(0xbab8ce9d), 1u, 115u, 113u, 0u, 0u},
    {UINT32_C(0x5a6d2783), 1u, 66u, 64u, 0u, 0u},
    {UINT32_C(0xa3a3ffdc), 1u, 111u, 109u, 0u, 0u},
    {UINT32_C(0xa4ce3bc5), 1u, 58u, 56u, 0u, 0u},
    {UINT32_C(0xff899c89), 1u, 6u, 4u, 0u, 0u},
    {UINT32_C(0x8fe36806), 1u, 140u, 138u, 0u, 0u},
    {UINT32_C(0x7f9bfc72), 1u, 104u, 102u, 0u, 0u},
    {UINT32_C(0xe1ff69d1), 1u, 151u, 149u, 0u, 0u},
    {UINT32_C(0x37b7aeac), 1u, 62u, 60u, 0u, 0u},
    {UINT32_C(0x29c15bf4), 1u, 148u, 146u, 0u, 0u},
    {UINT32_C(0xf2949c43), 1u, 69u, 67u, 0u, 0u},
    {UINT32_C(0x9b02e1a0), 1u, 150u, 148u, 0u, 0u},
    {UINT32_C(0xf51ee077), 1u, 6u, 4u, 0u, 0u},
    {UINT32_C(0x8baf9cca), 1u, 22u, 20u, 0u, 0u},
    {UINT32_C(0xfcfa30b6), 0u, 21u, 9u, 0u, 0u},
    {UINT32_C(0xfcfa30b6), 1u, 16u, 4u, 0u, 0u},
    {UINT32_C(0x65f3610c), 0u, 9u, 21u, 0u, 0u},
    {UINT32_C(0x65f3610c), 1u, 4u, 16u, 0u, 0u},
    {UINT32_C(0xacdf65c9), 0u, 29u, 30u, 0u, 0u},
    {UINT32_C(0x35d63473), 0u, 42u, 38u, 0u, 0u},
    {UINT32_C(0x35d63473), 1u, 40u, 29u, 0u, 0u},
    {UINT32_C(0x42d104e5), 0u, 36u, 43u, 0u, 0u},
    {UINT32_C(0x42d104e5), 1u, 29u, 40u, 0u, 0u},
};

typedef struct { uint32_t id; uint16_t glyphs[2]; uint8_t inlines[2]; } QuotedText;
#include "story_migration_quotes.h"

static const QuotedText *quotedText(uint32_t id)
{
    size_t low = 0, high = sizeof quotedTexts / sizeof *quotedTexts;
    while (low < high) {
        const size_t middle = low + (high - low) / 2;
        if (quotedTexts[middle].id < id) low = middle + 1;
        else high = middle;
    }
    return low < sizeof quotedTexts / sizeof *quotedTexts && quotedTexts[low].id == id ? &quotedTexts[low] : NULL;
}

static bool upgradeQuotes(StoryState *state)
{
    if (state->language > MENU_EN || state->nvlCount > STORY_NVL_LINES) return false;
    const unsigned language = state->language;
    const QuotedText *spoken = quotedText(state->dialogueId);
    if (spoken && (state->visibleGlyphs != spoken->glyphs[language] ||
                   state->inlineIndex != spoken->inlines[language])) return false;
    // Las páginas NVL de esos bancos publicados usan frases del narrador... no hay otro hablante que recuperar.
    for (unsigned i = 0; i < state->nvlCount; ++i)
        if (quotedText(state->nvlNode[i])) return false;
    if (spoken) state->visibleGlyphs += 2;
    return true;
}

static void fullGain(AudioTrackState *track)
{
    track->gain = track->fadeStart = track->fadeTarget = 1;
    track->fadeElapsed = track->fadeDuration = 0;
    track->stopAtFadeEnd = 0;
}

static bool upgradeKsre(GameSave *save)
{
    StoryState *state = &save->story;
    if (state->language > MENU_EN || state->nvlCount > STORY_NVL_LINES) return false;
    if ((state->decision == INTRODUCE && state->selected > 1) ||
        (state->decision == QUESTION && state->selected > 2)) return false;
    // En teoría la partida vieja ya completó el texto... si no cuadra, salimos sin tocar nada. Ojalá todas avisaran así.
    for (unsigned i = 0; i < sizeof textChanges / sizeof *textChanges; ++i) {
        const TextChange *change = &textChanges[i];
        if (change->language != state->language) continue;
        if (state->dialogueId == change->id &&
            (state->visibleGlyphs != change->oldGlyphs || state->inlineIndex != change->oldInline)) return false;
        for (unsigned line = 0; line < state->nvlCount; ++line)
            if (state->nvlNode[line] == change->id && state->nvlVisible[line] != change->oldGlyphs) return false;
    }
    // Mismos IDs y variables... arreglamos lo conocido, no reescribimos la historia por las dudas.
    if (state->decision == INTRODUCE) state->selected = 1 - state->selected;
    if (state->decision == QUESTION && state->selected) state->selected = 3 - state->selected;
    state->variables[2] = 0;
    if (state->decision == INTRODUCE || state->decision == QUESTION) {
        state->musicVolume = 1;
        fullGain(&save->audio.music);
    }
    if (state->sfxId == UINT32_C(0x53e5d821) && state->sfxLoop) {
        state->sfxVolume = 1;
        fullGain(&save->audio.sfx);
    }
    if (state->nodeId == UINT32_C(0x3e43be11) &&
        state->sprites[0].current.resource == UINT32_C(0xa43c404d))
        memset(&state->sprites[0], 0, sizeof state->sprites[0]);
    for (unsigned i = 0; i < sizeof textChanges / sizeof *textChanges; ++i) {
        const TextChange *change = &textChanges[i];
        if (change->language != state->language) continue;
        if (state->dialogueId == change->id) {
            state->visibleGlyphs = change->newGlyphs;
            state->inlineIndex = change->newInline;
        }
        for (unsigned line = 0; line < state->nvlCount; ++line)
            if (state->nvlNode[line] == change->id) state->nvlVisible[line] = change->newGlyphs;
    }
    return true;
}

static void repairDemoEyes(StoryState *state)
{
    const StoryBank bank = storyContentBankForNode(state->nodeId);
    if (!bank || bank == STORY_BANK_DOCTOR || !state->entered || !state->dialogueId ||
        state->saveLock || state->finished || state->videoWaiting || state->textMode == 2) return;
    // En esa demo, los ojos cerrados durante un diálogo guardable sólo venían de shuteye... no lo confundamos con otro efecto.
    if (state->eyes.target == 1 && state->eyes.duration == 2 && state->eyes.elapsed >= state->eyes.duration)
        memset(&state->eyes, 0, sizeof state->eyes);
}

void storyUpdateRevision(GameSave *save, uint32_t revision)
{
    if (!save || save->sceneId != 2) return;
    const uint32_t saved = save->story.revision;
    if (saved == revision) return;
    if (revision == storyContentReleaseRevision() && storyContentCompatibleRevision(saved)) {
        if (saved == DEMO_V7_REVISION) repairDemoEyes(&save->story);
        save->story.revision = revision;
        return;
    }
    if (revision == MOTION_V7_REVISION && saved == PUBLISHED_V7_REVISION) {
        save->story.revision = revision;
        return;
    }
    if (revision != CURRENT_REVISION) return;
    if (saved == PREVIOUS_REVISION) {
        GameSave converted = *save;
        if (!upgradeKsre(&converted) || !upgradeQuotes(&converted.story)) return;
        converted.story.revision = revision;
        *save = converted;
        return;
    }
    if ((saved == KSRE_REVISION || saved == LAYOUT_REVISION) && upgradeQuotes(&save->story))
        save->story.revision = revision;
}

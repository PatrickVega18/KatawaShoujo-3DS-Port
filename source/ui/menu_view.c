#include "menu_view.h"
#include "extras_view.h"
#include "history_view.h"
#include "content/menu_assets.h"
#include "content/menu_font.h"
#include "content/menu_texts.h"
#include "content/menu_title_cards.h"
#include "content/prologue_assets.h"
#include "core/texto/text_layout.h"
#include "platform/3ds/renderer.h"
#include "perfil_generado.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { TOP, BOTTOM, PANEL, LOAD_PANEL, POPUP, EMI, LOAD_CHIBI,
       SLOT_FRAME, DOTS, SOLID, THUMBNAILS, FONT14, FONT11,
       PAUSE_PANEL, SAVE_CHIBI, MAIN_CHIBI, OVERWRITE_CHIBI, CREATE_ICON,
       OPTION_BUTTON, SLIDER_TRACK, SLIDER_THUMB, EXTRAS_CHIBIS, EXTRAS_LOCKED, EXTRAS_LOCKED_TRACK,
       TITLE_CARDS, TEXTURES };
static RenderTexture images[TEXTURES];
static RenderTexture slotCaptures[SAVE_SLOT_COUNT];
static const MenuGlyph *fontGlyphs;
static float eyeOffset;
static bool drawn;
static const char *const paths[TEXTURES] = {
    MENU_TOP_PATH, MENU_BOTTOM_PATH, MENU_PANEL_PATH, MENU_LOAD_PANEL_PATH,
    MENU_POPUP_PATH, MENU_CHIBI_PATH, MENU_LOAD_CHIBI_PATH,
    MENU_SLOT_FRAME_PATH, MENU_DOTS_PATH, MENU_SOLID_PATH, MENU_THUMBNAILS_PATH,
    MENU_FONT14_PATH, MENU_FONT11_PATH, PROLOGUE_PAUSE_PANEL_PATH,
    PROLOGUE_SAVE_CHIBI_PATH, PROLOGUE_MAIN_CHIBI_PATH, PROLOGUE_OVERWRITE_CHIBI_PATH,
    PROLOGUE_CREATE_ICON_PATH, PROLOGUE_MENU_BUTTON_PATH, MENU_SLIDER_TRACK_PATH, MENU_SLIDER_THUMB_PATH,
    MENU_EXTRAS_CHIBIS_PATH, MENU_EXTRAS_LOCKED_PATH, MENU_EXTRAS_LOCKED_TRACK_PATH, MENU_TITLE_CARDS_PATH
};

static const ExtrasViewArt extrasArt = {
    &images[PANEL], &images[POPUP], &images[OPTION_BUTTON], &images[SLIDER_TRACK], &images[SLIDER_THUMB],
    &images[SLOT_FRAME], &images[EXTRAS_CHIBIS], &images[EXTRAS_LOCKED], &images[EXTRAS_LOCKED_TRACK], &images[SOLID]
};

static const MenuGlyph *glyph(uint32_t codepoint)
{
    size_t first = 0, end = MENU_GLYPH_COUNT;
    while (first < end) {
        const size_t middle = first + (end - first) / 2;
        if (fontGlyphs[middle].codepoint < codepoint) first = middle + 1;
        else end = middle;
    }
    if (first < MENU_GLYPH_COUNT && fontGlyphs[first].codepoint == codepoint)
        return &fontGlyphs[first];
    return &fontGlyphs['?' - ' '];
}

static float measure(uint32_t codepoint) { return glyph(codepoint)->advance; }

static bool drawGlyph(const RenderTexture *atlas, const MenuGlyph *g, float x, float y,
                      float alpha, u32 rgba, bool bold)
{
    const Tex3DS_SubTexture rect = rendererSubRect(atlas, g->x, g->y, g->width, g->height);
    const float px = roundf(x + g->offset_x), py = roundf(y + g->offset_y);
    bool ok = rendererDraw(atlas, &rect, NULL, NULL, px, py, g->width, g->height, 0, alpha, rgba);
    if (bold) ok = rendererDraw(atlas, &rect, NULL, NULL, px + 1, py, g->width, g->height, 0, alpha, rgba) && ok;
    return ok;
}

static void picture(unsigned image, float x, float y, float width, float height, float alpha)
{
    drawn = rendererDraw(&images[image], NULL, NULL, NULL, x, y, width, height,
                         0, alpha, 0xffffffffu) && drawn;
}

static void textLimited(const char *value, float x, float y, float width,
                        bool small, float alpha, bool centered, u32 rgba, size_t maxGlyphs)
{
    if (!(alpha > 0.0f) || !value || !*value) return;
    fontGlyphs = small ? MENU_FONT11_GLYPHS : MENU_FONT14_GLYPHS;
    TextLayout layout;
    const float line = (float)(small ? MENU_FONT11_LINE_HEIGHT : MENU_FONT14_LINE_HEIGHT);
    if (!textLayoutBuild(&layout, value, width, line, 16, measure)) {
        drawn = false;
        return;
    }
    float lineWidths[16] = {0};
    if (centered) {
        for (size_t i = 0; i < layout.count; ++i) {
            const TextGlyph *placed = &layout.glyphs[i];
            const unsigned row = (unsigned)(placed->y / line);
            const float end = placed->x + glyph(placed->codepoint)->advance;
            if (row < 16 && end > lineWidths[row]) lineWidths[row] = end;
        }
    }
    RenderTexture *atlas = &images[small ? FONT11 : FONT14];
    for (size_t i = 0; i < layout.count; ++i) {
        const TextGlyph *placed = &layout.glyphs[i];
        if (placed->sourceIndex >= maxGlyphs) break;
        const MenuGlyph *g = glyph(placed->codepoint);
        if (!g->width || !g->height) continue;
        const unsigned row = (unsigned)(placed->y / line);
        const float shift = centered && row < 16 ? (width - lineWidths[row]) / 2 : 0;
        // Centramos, movemos en 3D y recién redondeamos... si no, las letras se vuelven a lavar XD.
        drawn = drawGlyph(atlas, g, x + eyeOffset + shift + placed->x, y + placed->y,
                          alpha, rgba, placed->bold != 0) && drawn;
    }
}

static void textAligned(const char *value, float x, float y, float width,
                        bool small, float alpha, bool centered, u32 rgba)
{
    textLimited(value, x, y, width, small, alpha, centered, rgba, SIZE_MAX);
}

bool menuViewText(const char *value, float x, float y, float width, bool small,
                  float alpha, bool centered, uint32_t rgba, float eye, size_t maxGlyphs)
{
    drawn = true;
    eyeOffset = eye * 1.5f;
    textLimited(value, x, y, width, small, alpha, centered, rgba, maxGlyphs);
    return drawn;
}

bool menuViewPrepareHistoryLine(const char *text, MenuHistoryGlyph *glyphs, unsigned capacity, unsigned *count)
{
    *count = 0;
    if (!*text) return true;
    fontGlyphs = MENU_FONT14_GLYPHS;
    TextLayout layout;
    if (!textLayoutBuild(&layout, text, 354, MENU_FONT14_LINE_HEIGHT, 16, measure)) return false;
    for (size_t i = 0; i < layout.count; ++i) {
        const TextGlyph *placed = &layout.glyphs[i];
        const MenuGlyph *g = glyph(placed->codepoint);
        if (!g->width || !g->height) continue;
        if (*count >= capacity) return false;
        glyphs[(*count)++] = (MenuHistoryGlyph){placed->x, placed->y, (uint16_t)(g - fontGlyphs), placed->bold != 0};
    }
    return true;
}

bool menuViewDrawHistoryLine(const MenuHistoryGlyph *glyphs, unsigned count,
                             float x, float y, float alpha, float eye)
{
    if (!(alpha > 0.0f)) return true;
    const float offset = eye * 1.5f;
    bool ok = true;
    for (unsigned i = 0; i < count; ++i) {
        const MenuHistoryGlyph *placed = &glyphs[i];
        ok = drawGlyph(&images[FONT14], &MENU_FONT14_GLYPHS[placed->index], x + offset + placed->x,
                       y + placed->y, alpha, 0xff2b3845u, placed->bold) && ok;
    }
    return ok;
}

static void text(const char *value, float x, float y, float width, bool small, float alpha)
{
    textAligned(value, x, y, width, small, alpha, false, 0xff000000u);
}

static void black(float width, float alpha)
{
    drawn = rendererDraw(&images[SOLID], NULL, NULL, NULL,
                         0, 0, width, 240, 0, alpha, 0xff000000u) && drawn;
}

static void optionsTop(const MenuSnapshot *s, float offset)
{
    const float a = s->panelOpacity;
    const float language = s->inGame ? 0.0f : s->languageOpacity * a;
    const float options = a - language;
    picture(PANEL, MENU_PANEL_X + offset, MENU_PANEL_Y, MENU_PANEL_SIZE, MENU_PANEL_SIZE, a);
    textAligned(menuText(s->language, MENU_TEXT_OPTIONS), 95, 57, 210, false, options, true, 0xff2b3845u);
    if (options > 0) {
        const unsigned chibis[] = {EMI, LOAD_CHIBI, OVERWRITE_CHIBI, SAVE_CHIBI, MAIN_CHIBI};
        for (unsigned i = 0; i < sizeof chibis / sizeof *chibis; ++i)
            picture(chibis[i], 79 + 48.0f * i + offset, 102, 50, 50, options);
    }
    if (language <= 0) return;

    const MenuTextKey names[] = {MENU_TEXT_SPANISH, MENU_TEXT_ENGLISH};
    for (unsigned i = 0; i < 2; ++i) {
        const bool selected = s->languageIndex == i;
        const float y = 77 + 48.0f * i;
        picture(OPTION_BUTTON, 105 + offset, y, 190, 28, language * (selected ? 1.0f : 0.46f));
        textAligned(menuText((MenuLanguage)i, names[i]), 105, y + 6, 190,
                    false, language * (selected ? 1.0f : 0.7f), true, 0xff2b3845u);
    }
}

static void paperButton(MenuLanguage language, MenuTextKey label, float x, float y, float width, float height,
                        float alpha, bool emphasized, bool pressed)
{
    drawn = rendererDraw(&images[OPTION_BUTTON], NULL, NULL, NULL, x, y, width, height,
                         0, alpha * (emphasized ? 1.0f : 0.60f), pressed ? 0xffd9d9d9u : 0xffffffffu) && drawn;
    textAligned(menuText(language, label), x, y + (height - 16) * .5f, width,
                false, alpha * (emphasized ? 1.0f : 0.78f), true, 0xff2b3845u);
}

static void optionButton(const MenuSnapshot *s, unsigned option, float y, MenuTextKey label)
{
    const bool pressed = (option == MENU_OPTION_BACK && s->pressedButton == MENU_PRESS_OPTIONS_BACK) ||
                         (option == MENU_OPTION_LANGUAGE && s->pressedButton == MENU_PRESS_OPTIONS_LANGUAGE);
    paperButton(s->language, label, MENU_OPTION_BUTTON_LEFT, y, MENU_OPTION_BUTTON_WIDTH, MENU_OPTION_BUTTON_HEIGHT,
                 s->panelOpacity, s->optionIndex == option || pressed, pressed);
}

static void optionsBottom(const MenuSnapshot *s)
{
    const float a = s->panelOpacity;
    if (a <= 0) return;
    picture(PANEL, 24, 13, 272, 250, a);
    const MenuTextKey labels[] = {MENU_TEXT_MUSIC_VOLUME, MENU_TEXT_SFX_VOLUME, MENU_TEXT_TEXT_SPEED};
    const unsigned levels[] = {s->settings.musicVolume, s->settings.sfxVolume, s->settings.textSpeed};
    const float left = MENU_SLIDER_LEFT, width = MENU_SLIDER_RIGHT - MENU_SLIDER_LEFT;
    for (unsigned slider = 0; slider < sizeof labels / sizeof *labels; ++slider) {
        const bool selected = s->optionIndex == slider;
        const float y = (float)(MENU_SLIDER_Y + slider * MENU_SLIDER_ROW);
        const float thumb = left + roundf(width * levels[slider] / SETTINGS_LEVEL_MAX);
        char percent[16];
        snprintf(percent, sizeof percent, "%u%%", levels[slider]);
        text(menuText(s->language, labels[slider]), left, y - 21, width - 40, false, a);
        textAligned(percent, MENU_SLIDER_RIGHT - 36, y - 20, 36, true, a, true, 0xff2b3845u);
        picture(SLIDER_TRACK, left - 2, y - 8, width + 4, 16, a * (selected ? 0.85f : 0.55f));
        picture(SLIDER_THUMB, thumb - 5, y - 9, 10, 18, a * (selected ? 1.0f : 0.75f));
    }
    if (!s->inGame) optionButton(s, MENU_OPTION_LANGUAGE, MENU_OPTION_LANGUAGE_Y, MENU_TEXT_LANGUAGE_SELECTION);
    const float backY = (float)(s->inGame ? MENU_OPTION_PAUSE_BACK_Y : MENU_OPTION_BACK_Y);
    optionButton(s, MENU_OPTION_BACK, backY, MENU_TEXT_BACK);
    if (!s->inGame && s->languageOpacity > 0) black(320, s->languageOpacity * .42f);
}

static void dots(float progress, float width, bool fromBottom, float alpha)
{
    if (!(progress > 0.0f) || !(alpha > 0.0f)) return;
    if (progress > 1) progress = 1;
    const float y = fromBottom ? 240.0f - 325.0f * progress : 325.0f * progress;
    const float height = fromBottom ? MENU_DOTS_HEIGHT : -MENU_DOTS_HEIGHT;
    drawn = rendererDraw(&images[DOTS], NULL, NULL, NULL,
                         (width - MENU_DOTS_WIDTH) / 2, y,
                         MENU_DOTS_WIDTH, height, 0, alpha, 0xffffffffu) && drawn;
}

bool menuViewCurtain(float width, float opacity)
{
    drawn = true;
    black(width, opacity);
    return drawn;
}

bool menuViewPaperBottom(void)
{
    drawn = true;
    picture(BOTTOM, 0, 0, MENU_BOTTOM_WIDTH, MENU_BOTTOM_HEIGHT, 1);
    return drawn;
}

static void thumbnail(const char *key, float x, float y, float alpha)
{
    const char *name = strrchr(key, '/');
    name = name ? name + 1 : key;
    for (unsigned i = 0; i < MENU_THUMBNAIL_COUNT; ++i) {
        const MenuThumbnail *entry = &MENU_THUMBNAILS[i];
        const size_t n = strlen(entry->key);
        if (!strncmp(name, entry->key, n) && (!name[n] || name[n] == '.')) {
            const Tex3DS_SubTexture rect = rendererSubRect(&images[THUMBNAILS],
                entry->x, entry->y, entry->width, entry->height);
            drawn = rendererDraw(&images[THUMBNAILS], &rect, NULL, NULL,
                                 x, y, 40, 30, 0, alpha, 0xffffffffu) && drawn;
            return;
        }
    }
}

bool menuViewNumber(unsigned number, float x, float y, float alpha)
{
    if (number > 99) return false;
    if (!(alpha > 0)) return true;
    const float scale = .8f;
    const unsigned digits[] = {number / 10, number % 10};
    bool ok = true;
    for (unsigned i = 0; i < 2; ++i) {
        const MenuGlyph *g = &MENU_FONT11_GLYPHS['0' - ' ' + digits[i]];
        const Tex3DS_SubTexture rect = rendererSubRect(&images[FONT11], g->x, g->y, g->width, g->height);
        ok = rendererDraw(&images[FONT11], &rect, NULL, NULL,
                          roundf(x + g->offset_x * scale), roundf(y + g->offset_y * scale),
                          roundf(g->width * scale), roundf(g->height * scale),
                          0, alpha, 0xff2b3845u) && ok;
        x += g->advance * scale;
    }
    return ok;
}

static void loadPanel(const MenuSnapshot *s, const GameSave slots[SAVE_SLOT_COUNT], float panelOffset)
{
    const float a = s->panelOpacity;
    picture(LOAD_PANEL, MENU_LOAD_PANEL_X + panelOffset, MENU_LOAD_PANEL_Y,
            MENU_LOAD_PANEL_SIZE, MENU_LOAD_PANEL_SIZE, a);
    text(menuText(s->language, s->page == MENU_SAVE ? MENU_TEXT_SAVE : MENU_TEXT_LOAD),
         80, 33, 240, false, a);
    if (!s->saveCount)
        text(menuText(s->language, MENU_TEXT_NO_SAVES), 90, 99, 230, false, a);
    for (unsigned row = 0; row < MENU_VISIBLE_SLOTS; ++row) {
        const int index = s->visibleSlots[row];
        if (index < 0 || index >= SAVE_SLOT_COUNT ||
            (!slots[index].valid && !slots[index].unreadable)) continue;
        const GameSave *save = &slots[index];
        const float opacity = a * (index == s->selectedSlot ? 1.0f : 0.5f);
        const float y = 58 + 42.0f * row;
        drawn = menuViewNumber(s->scrollOffset + row + 1, 312 + panelOffset, y + 2, opacity) && drawn;
        if (save->unreadable) {
            text(menuText(s->language, MENU_TEXT_INVALID_SAVE), 132, y, 174, true, opacity);
            textAligned("[X]", 310, y + 17, 25, true, opacity, false, 0xff3030ffu);
            continue;
        }
        if (slotCaptures[index].loaded)
            drawn = rendererDraw(&slotCaptures[index], NULL, NULL, NULL,
                                 82 + panelOffset, y, 40, 30, 0, opacity, 0xffffffffu) && drawn;
        else thumbnail(save->thumbnail, 82 + panelOffset, y, opacity);
        picture(SLOT_FRAME, 79 + panelOffset, y - 3, 46, 36, opacity);
        char date[32] = "";
        const time_t timestamp = (time_t)save->timestamp;
        const struct tm *when = localtime(&timestamp);
        if (when) snprintf(date, sizeof(date), "%02d/%02d %02d:%02d",
                           when->tm_mday, when->tm_mon + 1, when->tm_hour, when->tm_min);
        char info[128];
        snprintf(info, sizeof(info), "%s // %s %02lu:%02lu", date,
                 menuText(s->language, MENU_TEXT_PLAY_TIME),
                 (unsigned long)(save->playedSeconds / 3600),
                 (unsigned long)((save->playedSeconds / 60) % 60));
        text(info, 132, y, 212, true, opacity);
        text(s->language == MENU_EN ? save->sceneEN : save->sceneES,
             132, y + 17, 187, true, opacity);
        textAligned("[X]", 310, y + 17, 25, true, opacity, false, 0xff3030ffu);
    }
    if (s->page == MENU_SAVE && s->canCreate) {
        picture(CREATE_ICON, 80 + panelOffset, 188, 16, 16, a * (s->newFocus ? 1.0f : 0.5f));
        text(menuText(s->language, MENU_TEXT_CREATE_SAVE), 98, 188, 165, false,
             a * (s->newFocus ? 1.0f : 0.5f));
    }
}

static bool slotsPage(const MenuSnapshot *s)
{
    return s->page == MENU_LOAD || s->page == MENU_SAVE;
}

static void slotButtons(const MenuSnapshot *s)
{
    const float alpha = s->panelOpacity + s->popupOpacity;
    if (alpha <= 0) return;
    picture(PANEL, 24, 62, 272, 160, alpha);
    const bool save = s->page == MENU_SAVE;
    const bool actionPressed = s->pressedButton == MENU_PRESS_SLOT_ACTION;
    const bool backPressed = s->pressedButton == MENU_PRESS_SLOT_BACK;
    const bool normalStyle = (s->phase == MENU_IDLE && s->acceptsInput) || actionPressed || backPressed;
    const bool hasAction = (s->saveCount && s->selectedSlot >= 0) || (save && s->canCreate && s->newFocus);
    const float x = MENU_SLOTS_TOUCH_X, width = MENU_SLOTS_TOUCH_WIDTH, height = MENU_SLOTS_TOUCH_HEIGHT;
    paperButton(s->language, save ? MENU_TEXT_SAVE : MENU_TEXT_LOAD, x, MENU_SLOTS_TOUCH_ACTION_Y, width, height,
                alpha * (normalStyle && hasAction ? 1.0f : 0.55f), normalStyle && hasAction,
                actionPressed);
    paperButton(s->language, MENU_TEXT_BACK, x, MENU_SLOTS_TOUCH_BACK_Y, width, height,
                alpha * (normalStyle ? 1.0f : 0.55f), normalStyle, backPressed);
}

static void popup(const MenuSnapshot *s, float panelOffset)
{
    const float a = s->popupOpacity;
    picture(POPUP, MENU_PANEL_X + panelOffset, MENU_PANEL_Y, MENU_PANEL_SIZE, MENU_PANEL_SIZE, a);
    MenuTextKey question = MENU_TEXT_LOAD_QUESTION;
    unsigned chibi = LOAD_CHIBI;
    float chibiX = MENU_CHIBI_X, chibiY = MENU_CHIBI_Y;
    if (s->popup == MENU_POPUP_DELETE) { question = MENU_TEXT_DELETE_QUESTION; chibi = EMI; }
    else if (s->popup == MENU_POPUP_OVERWRITE) {
        question = MENU_TEXT_OVERWRITE_QUESTION; chibi = OVERWRITE_CHIBI;
        chibiX = 27; chibiY = 122;
    } else if (s->popup == MENU_POPUP_MAIN) {
        question = MENU_TEXT_MAIN_QUESTION; chibi = MAIN_CHIBI;
        chibiX = 27; chibiY = 122;
    } else if (s->popup == MENU_POPUP_SAVED) {
        question = MENU_TEXT_SAVE_OK; chibi = SAVE_CHIBI;
        chibiX = 277; chibiY = 32;
    } else if (s->inGame) question = MENU_TEXT_DISCARD_QUESTION;
    textAligned(menuText(s->language, question), 100, s->popup == MENU_POPUP_SAVED ? 92.0f : 73.0f,
                200, false, a, true, 0xff000000u);
    if (s->popup == MENU_POPUP_SAVED)
        textAligned(menuText(s->language, MENU_TEXT_CONTINUE), 130, 132, 140, false, a, true, 0xff000000u);
    else {
        textAligned(menuText(s->language, MENU_TEXT_YES), 140, 132, 60, false,
             a * (s->popupIndex == 0 ? 1.0f : 0.5f), true, 0xff000000u);
        textAligned(menuText(s->language, MENU_TEXT_NO), 200, 132, 60, false,
             a * (s->popupIndex == 1 ? 1.0f : 0.5f), true, 0xff000000u);
    }
    picture(chibi, chibiX + panelOffset, chibiY, MENU_CHIBI_SIZE, MENU_CHIBI_SIZE, a);
}

bool menuViewInit(void)
{
    for (unsigned i = 0; i < TEXTURES; ++i)
        if (!rendererLoadTexture(&images[i], paths[i])) {
            menuViewShutdown();
            return false;
        }
    return true;
}

void menuViewSetSlot(const GameSave *save, unsigned slot)
{
    // Ojo, la cola GPU tiene que haber terminado antes de cambiar estas imágenes... las texturas no se suben al dibujar.
    if (!save || slot >= SAVE_SLOT_COUNT) return;
    RenderTexture *texture = &slotCaptures[slot];
    rendererFreeTexture(texture);
    if (save->valid && save->hasCapture) (void)rendererLoadThumbnail(texture, save->capture);
}

void menuViewSetSlots(const GameSave slots[SAVE_SLOT_COUNT])
{
    for (unsigned i = 0; i < SAVE_SLOT_COUNT; ++i) menuViewSetSlot(&slots[i], i);
}

bool menuViewPrepareExtras(const MenuSnapshot *state)
{
    return extrasViewPrepare(state && state->page == MENU_EXTRAS ? &state->extras : NULL);
}

bool menuViewPrepareHistory(const MenuSnapshot *state, const DialogueHistory *history)
{
    return historyViewPrepare(state,history);
}

void menuViewShutdown(void)
{
    (void)historyViewPrepare(NULL,NULL);
    extrasViewRelease();
    for (unsigned i = 0; i < SAVE_SLOT_COUNT; ++i) rendererFreeTexture(&slotCaptures[i]);
    for (unsigned i = 0; i < TEXTURES; ++i) rendererFreeTexture(&images[i]);
}

static float titleOpacity(const MenuSnapshot *s)
{
    return s->page == MENU_OPTIONS || s->page == MENU_EXTRAS || slotsPage(s) ?
           1.0f - s->panelOpacity - s->popupOpacity : 1.0f;
}

static void titleCards(const MenuSnapshot *s, float opacity, float panelOffset)
{
    const RenderTexture *atlas = &images[TITLE_CARDS];
    if (!s->titleCards || opacity <= 0) return;
    const float stagger = .07f;
    float delay = stagger * MENU_TITLE_CARD_COUNT;
    for (unsigned i = MENU_TITLE_CARD_COUNT; i-- > 0;) {
        if (!(s->titleCards & (UINT32_C(1) << i))) continue;
        const float elapsed = s->titleCardTime - delay;
        delay -= stagger;
        if (elapsed <= 0) continue;
        const float rise = elapsed >= .3f ? 1.0f : 1.0f - cosf(elapsed * (1.57079633f / .3f));
        const MenuTitleCard *card = &MENU_TITLE_CARDS[i];
        const Tex3DS_SubTexture rect = rendererSubRect(atlas, card->sourceX, card->sourceY,
                                                       card->width, card->height);
        drawn = rendererDraw(atlas, &rect, NULL, NULL, card->x + panelOffset, card->y + 48.0f * (1.0f - rise),
                             card->width, card->height, 0, opacity * rise, 0xffffffffu) && drawn;
    }
}

bool menuViewTop(const MenuSnapshot *s, const GameSave slots[SAVE_SLOT_COUNT],
                 float eye, const char *notice)
{
    drawn = true;
    // Estos paneles se desplazan juntos un píxel entre ojos al máximo, como los sprites.
    const float panelOffset = eye < 0 ? -roundf(-eye) : 0;
    eyeOffset = eye * 1.5f;
    if (!s->inGame) {
        picture(TOP, MENU_TOP_X, MENU_TOP_Y, MENU_TOP_WIDTH, MENU_TOP_HEIGHT, 1);
        const float titleText = titleOpacity(s);
        titleCards(s, titleText, panelOffset);
        const MenuTextKey labels[] = {MENU_TEXT_START, MENU_TEXT_LOAD, MENU_TEXT_OPTIONS, MENU_TEXT_EXTRAS};
        for (unsigned i = 0; i < sizeof labels / sizeof *labels; ++i)
            text(menuText(s->language, labels[i]), MENU_MAIN_TEXT_X,
                 MENU_MAIN_TEXT_Y + MENU_MAIN_TEXT_STEP * i, 130, false,
                 titleText * (i == s->mainIndex ? 1.0f : 0.5f));
    }
    const bool historyCovered = s->page == MENU_HISTORY && s->panelOpacity >= 1 && panelOffset == 0;
    if (s->page == MENU_HISTORY && !historyCovered) black(400,1);
    if (!historyCovered) dots(s->dotsTop, 400, s->dotsFromBottom, s->dotsOpacity);
    if (s->page == MENU_PAUSE || s->page == MENU_LOAD || s->page == MENU_SAVE || s->page == MENU_OPTIONS || s->page == MENU_HISTORY)
        eyeOffset = panelOffset;
    if (s->panelOpacity > 0.0f) {
        if (s->page == MENU_PAUSE) {
            picture(PAUSE_PANEL, 87.5f + panelOffset, 7.5f, 225, 225, s->panelOpacity);
            const MenuTextKey labels[] = {MENU_TEXT_CONTINUE, MENU_TEXT_SAVE, MENU_TEXT_LOAD,
                                          MENU_TEXT_OPTIONS, MENU_TEXT_HISTORY, MENU_TEXT_MAIN_MENU};
            for (unsigned i = 0; i < sizeof labels / sizeof *labels; ++i)
                textAligned(menuText(s->language, labels[i]), 125, 64 + i * 25.0f, 150,
                            false, s->panelOpacity * (s->mainIndex == i ? 1.0f : 0.5f), true, 0xff000000u);
        }
        else if (s->page == MENU_LOAD || s->page == MENU_SAVE) loadPanel(s, slots, panelOffset);
        else if (s->page == MENU_OPTIONS) optionsTop(s, panelOffset);
        else if (s->page == MENU_HISTORY) {
            const bool before = drawn;
            drawn = historyViewTop(s,&images[BOTTOM],panelOffset) && before;
            eyeOffset = panelOffset;
        }
        else if (s->page == MENU_EXTRAS) {
            /* Extras llama a menuViewText y éste toca drawn... guardamos cómo estaba y lo devolvemos al salir. */
            const bool before = drawn;
            drawn = extrasViewTop(s, &extrasArt, panelOffset) && before;
            eyeOffset = panelOffset;
        }
    }
    if (s->popupOpacity > 0.0f) {
        eyeOffset = panelOffset;
        popup(s, panelOffset);
    }
    if (notice && *notice && strcmp(notice, menuText(s->language, MENU_TEXT_PROLOGUE_END))) {
        if (s->inGame)
            drawn = rendererDraw(&images[SOLID],NULL,NULL,NULL,78,212,268,24,0,.9f,0xffffffffu) && drawn;
        text(notice, 82, 216, 260, true, 1);
    }
    black(400, s->blackOpacity);
    return drawn;
}

bool menuViewGameBottom(const MenuSnapshot *s, uint32_t playedSeconds,
                        const char *scene, const char *music)
{
    drawn = true;
    eyeOffset = 0;
    if (s->page == MENU_OPTIONS || slotsPage(s))
        picture(BOTTOM, 0, 0, MENU_BOTTOM_WIDTH, MENU_BOTTOM_HEIGHT,
                s->panelOpacity + s->popupOpacity);
    if (s->page != MENU_HISTORY) dots(s->dotsBottom, 320, s->dotsFromBottom, s->dotsOpacity);
    if (s->page == MENU_HISTORY)
        picture(BOTTOM, 0, 0, MENU_BOTTOM_WIDTH, MENU_BOTTOM_HEIGHT, 1);
    if (s->page == MENU_OPTIONS || slotsPage(s) || s->page == MENU_HISTORY) {
        if (s->page == MENU_OPTIONS) optionsBottom(s);
        else if (s->page == MENU_HISTORY) {
            const bool before = drawn;
            drawn = historyViewBottom(s,&images[OPTION_BUTTON],&images[SLIDER_TRACK],&images[SLIDER_THUMB]) && before;
        }
        else slotButtons(s);
        black(320, s->blackOpacity);
        return drawn;
    }
    const float alpha = s->phase == MENU_OPEN_DOTS || s->phase == MENU_CLOSE_DOTS ? 0 :
                        s->page == MENU_PAUSE ? s->panelOpacity : 1;
    char info[192];
    snprintf(info, sizeof(info), "%s %02lu:%02lu", menuText(s->language, MENU_TEXT_PLAY_TIME),
             (unsigned long)(playedSeconds / 3600), (unsigned long)((playedSeconds / 60) % 60));
    textAligned(info, 8, 4, 304, true, alpha, true, 0xffffffffu);
    snprintf(info, sizeof(info), "%s %s", menuText(s->language, MENU_TEXT_CURRENT_SCENE), scene);
    textAligned(info, 8, 17, 304, true, alpha, true, 0xffffffffu);
    snprintf(info, sizeof(info), "%s %s", menuText(s->language, MENU_TEXT_CURRENT_MUSIC), music);
    textAligned(info, 8, 30, 304, true, alpha, true, 0xffffffffu);
    if (s->page == MENU_PAUSE) {
        drawn = menuViewButtonPaper(&images[OPTION_BUTTON], 165, 195, 142, 30, alpha,
                                    s->pressedButton == MENU_PRESS_PAUSE_HISTORY) && drawn;
        textAligned(menuText(s->language, MENU_TEXT_HISTORY), 165, 202, 142, false, alpha, true, 0xff2b3845u);
    }
    black(320, s->blackOpacity);
    return drawn;
}

bool menuViewMonitor(const char *status, const char *memory, const char *timing)
{
    drawn = true;
    eyeOffset = 0;
    drawn = rendererDraw(&images[SOLID], NULL, NULL, NULL,
                         0, 0, 320, 42, 0, .9f, 0xff000000u) && drawn;
    textAligned(status, 4, 0, 312, true, 1, false, 0xffffffffu);
    textAligned(memory, 4, 14, 312, true, 1, false, 0xffffffffu);
    textAligned(timing, 4, 28, 312, true, 1, false, 0xffffffffu);
    return drawn;
}

bool menuViewBottom(const MenuSnapshot *s, const char *notice)
{
    drawn = true;
    eyeOffset = 0;
    if (s->page != MENU_HISTORY)
        picture(BOTTOM, 0, 0, MENU_BOTTOM_WIDTH, MENU_BOTTOM_HEIGHT, 1);
    const float titleText = titleOpacity(s);
    if (!s->inGame && titleText > 0) {
        if (notice && !strcmp(notice, menuText(s->language, MENU_TEXT_PROLOGUE_END)))
            textAligned(notice, 8, 112, 304, false, titleText, true, 0xff000000u);
        const char version[] = KS_VERSION_TEXTO;
        fontGlyphs = MENU_FONT14_GLYPHS;
        float width = 0;
        for (const unsigned char *c = (const unsigned char *)version; *c; ++c)
            width += measure(*c);
        text(version, 309 - width, 219, width + 1, false, .65f * titleText);
    }
    if (s->page != MENU_HISTORY) dots(s->dotsBottom, 320, s->dotsFromBottom, s->dotsOpacity);
    if (s->page == MENU_HISTORY)
        picture(BOTTOM, 0, 0, MENU_BOTTOM_WIDTH, MENU_BOTTOM_HEIGHT, 1);
    if (s->page == MENU_OPTIONS) optionsBottom(s);
    else if (s->page == MENU_HISTORY) {
        const bool before = drawn;
        drawn = historyViewBottom(s,&images[OPTION_BUTTON],&images[SLIDER_TRACK],&images[SLIDER_THUMB]) && before;
    }
    else if (slotsPage(s)) slotButtons(s);
    else if (s->page == MENU_EXTRAS) {
        const bool before = drawn;
        drawn = extrasViewBottom(s, &extrasArt) && before;
    }
    black(320, s->blackOpacity);
    return drawn;
}

#include "extras_view.h"
#include "content/extras.h"
#include "content/menu_texts.h"
#include "ui/menu_view.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct { RenderTexture image; const char *path; } ExtrasTexture;
static ExtrasTexture preview, thumbnails[EXTRAS_GRID_SIZE];

static bool gridSection(ExtrasSection section)
{
    return section == EXTRAS_GALLERY || section == EXTRAS_CINEMA;
}

static bool setTexture(ExtrasTexture *slot, const char *path)
{
    if ((!slot->path && !path) || (slot->path && path && !strcmp(slot->path, path))) return true;
    rendererFreeTexture(&slot->image);
    slot->path = NULL;
    if (!path) return true;
    if (!rendererLoadTexture(&slot->image, path)) return false;
    slot->path = path;
    return true;
}

bool extrasViewPrepare(const ExtrasSnapshot *state)
{
    if (!state || !gridSection(state->section)) {
        extrasViewRelease();
        return true;
    }
    const ExtrasEntry *entry = state->previewing && extrasContentUnlocked(state->section, state->selected) ?
                               extrasContentEntry(state->section, state->selected) : NULL;
    /* Una imagen grande o hasta seis miniaturas... nunca ambas a la vez, aquí no hacemos colección de texturas. */
    bool ok = true;
    if (state->previewing) {
        for (unsigned i = 0; i < EXTRAS_GRID_SIZE; ++i) (void)setTexture(&thumbnails[i], NULL);
        return setTexture(&preview, entry ? (state->section == EXTRAS_GALLERY ? entry->path : entry->thumbnail) : NULL);
    }
    (void)setTexture(&preview, NULL);
    for (unsigned i = 0; i < EXTRAS_GRID_SIZE; ++i) {
        const unsigned index = state->firstVisible + i;
        entry = extrasContentUnlocked(state->section, index) ? extrasContentEntry(state->section, index) : NULL;
        ok = setTexture(&thumbnails[i], entry ? entry->thumbnail : NULL) && ok;
    }
    return ok;
}

void extrasViewRelease(void)
{
    (void)setTexture(&preview, NULL);
    for (unsigned i = 0; i < EXTRAS_GRID_SIZE; ++i) (void)setTexture(&thumbnails[i], NULL);
}

static bool picture(const RenderTexture *image, float x, float y, float width, float height, float alpha)
{
    return rendererDraw(image, NULL, NULL, NULL, x, y, width, height, 0, alpha, 0xffffffffu);
}

static bool ink(const char *text, float x, float y, float width, bool small, float alpha, bool center)
{
    return menuViewText(text, x, y, width, small, alpha, center, 0xff2b3845u, 0, SIZE_MAX);
}

static bool button(const RenderTexture *art, const char *name, float x, float y, float w, bool focused, float alpha)
{
    bool ok = picture(art, x, y, w, 20, alpha * (focused ? 1 : .55f));
    return ink(name, x, y + 4, w, true, alpha, true) && ok;
}

static bool hubBottom(const MenuSnapshot *menu, const ExtrasViewArt *art)
{
    const MenuTextKey labels[] = {MENU_TEXT_JUKEBOX, MENU_TEXT_GALLERY, MENU_TEXT_CREDITS, MENU_TEXT_CINEMA, MENU_TEXT_BACK};
    const ExtrasSnapshot *state = &menu->extras;
    const unsigned selected = state->section == EXTRAS_HUB ? state->selected : (unsigned)state->section - 1;
    const unsigned focus = state->touchPressedTarget ? state->touchPressedTarget - 1 : selected;
    const float a = menu->panelOpacity;
    const Tex3DS_SubTexture paper = rendererSubRect(art->popup, 0, 63, 256, 134);
    bool ok = rendererDraw(art->popup, &paper, NULL, NULL, 8, 48, 304, 184, 0, a, 0xffffffffu);
    for (unsigned i = 0; i < EXTRAS_HUB_ITEMS; ++i) {
        const float x = (float)EXTRAS_HUB_ITEM_X(i), y = (float)EXTRAS_HUB_ITEM_Y(i);
        const bool focused = i == focus;
        const Tex3DS_SubTexture rect = rendererSubRect(art->chibis, 64.0f * (float)i, focused ? 64.0f : 0.0f, 64, 64);
        ok = rendererDraw(art->chibis, &rect, NULL, NULL,
                          x + (EXTRAS_HUB_WIDTH - EXTRAS_HUB_ICON_SIZE) / 2, y,
                          EXTRAS_HUB_ICON_SIZE, EXTRAS_HUB_ICON_SIZE, 0, a, 0xffffffffu) && ok;
        ok = ink(menuText(menu->language, labels[i]), x, y + 57, EXTRAS_HUB_WIDTH, false,
                 a * (focused ? 1 : .8f), true) && ok;
    }
    return ok;
}

static bool title(const MenuSnapshot *menu, MenuTextKey key, float x)
{
    return ink(menuText(menu->language, key), 65 + x, 31, 270, false, menu->panelOpacity, true);
}

static bool jukeboxTop(const MenuSnapshot *menu, const ExtrasViewArt *art, float x)
{
    const ExtrasSnapshot *state = &menu->extras;
    const float a = menu->panelOpacity;
    const ExtrasEntry *playing = state->playingTrack >= 0 && extrasContentUnlocked(EXTRAS_JUKEBOX, (unsigned)state->playingTrack) ?
                                 extrasContentEntry(EXTRAS_JUKEBOX, (unsigned)state->playingTrack) : NULL;
    char heading[96], status[160], volume[32], stop[48], back[48];
    snprintf(heading, sizeof heading, "\001%s > %s\002", menuText(menu->language, MENU_TEXT_EXTRAS),
             menuText(menu->language, MENU_TEXT_JUKEBOX));
    bool ok = ink(heading, 66 + x, 31, 268, false, a, false);
    snprintf(status, sizeof status, "%s: %s", menuText(menu->language, MENU_TEXT_EXTRAS_PLAYING),
             playing ? playing->title[menu->language] : menuText(menu->language, MENU_TEXT_EXTRAS_NONE));
    ok = ink(status, 66 + x, 50, 272, true, a, false) && ok;
    const Tex3DS_SubTexture lockLeft = rendererSubRect(art->lockedTrack, 0, 0, 24, 24);
    const float lockWidth = (float)art->lockedTrack->sub.width;
    const Tex3DS_SubTexture lockStar = rendererSubRect(art->lockedTrack, (lockWidth - 24) / 2, 0, 24, 24);
    const Tex3DS_SubTexture lockRight = rendererSubRect(art->lockedTrack, lockWidth - 24, 0, 24, 24);
    const float rowX = 80 + x, rowWidth = 254;
    for (unsigned row = 0; row < EXTRAS_JUKEBOX_VISIBLE; ++row) {
        const unsigned index = state->firstVisible + row;
        const ExtrasEntry *entry = extrasContentEntry(state->section, index);
        if (!entry) break;
        const float y = 71 + 17.0f * (float)row;
        const bool selected = index == state->selected && state->focus == EXTRAS_FOCUS_TRACKS;
        ok = menuViewNumber(index + 1, 65 + x, y + 3, a * (selected ? 1 : .78f)) && ok;
        if (selected) ok = picture(art->button, rowX, y - 1, rowWidth, 17, a) && ok;
        if ((int)index == state->playingTrack) ok = ink(">", rowX + 2, y + 1, 12, true, a, false) && ok;
        if (extrasContentUnlocked(state->section, index))
            ok = ink(entry->title[menu->language], rowX + 17, y + 1, rowWidth - 23, true, a * (selected ? 1 : .78f), false) && ok;
        else {
            const float alpha = a * (selected ? 1 : .78f);
            ok = rendererDraw(art->lockedTrack, &lockLeft, NULL, NULL, rowX, y, 16, 16, 0, alpha, 0xffffffffu) && ok;
            ok = rendererDraw(art->lockedTrack, &lockStar, NULL, NULL, rowX + rowWidth / 2 - 8, y, 16, 16, 0, alpha, 0xffffffffu) && ok;
            ok = rendererDraw(art->lockedTrack, &lockRight, NULL, NULL, rowX + rowWidth - 16, y, 16, 16, 0, alpha, 0xffffffffu) && ok;
        }
    }
    snprintf(volume, sizeof volume, "Vol. %u%%", menu->settings.musicVolume);
    if (state->focus == EXTRAS_FOCUS_VOLUME) ok = picture(art->button, 64 + x, 195, 108, 20, a) && ok;
    ok = ink(volume, 66 + x, 199, 50, true, a, false) && ok;
    ok = picture(art->track, 118 + x, 202, 50, 6, a) && ok;
    const float thumb = roundf(118 + 50.0f * (float)menu->settings.musicVolume / SETTINGS_LEVEL_MAX);
    ok = picture(art->thumb, thumb - 3 + x, 197, 6, 16, a) && ok;
    snprintf(stop, sizeof stop, "X: %s", menuText(menu->language, MENU_TEXT_STOP));
    snprintf(back, sizeof back, "B: %s", menuText(menu->language, MENU_TEXT_BACK));
    ok = button(art->button, stop, 178 + x, 195, 66, state->focus == EXTRAS_FOCUS_STOP, a) && ok;
    return button(art->button, back, 250 + x, 195, 84, state->focus == EXTRAS_FOCUS_BACK, a) && ok;
}

static bool pageLabel(const MenuSnapshot *menu, unsigned size, float x)
{
    const unsigned pages = (menu->extras.itemCount + size - 1) / size;
    char label[48];
    snprintf(label, sizeof label, "<   %u / %u   >", menu->extras.firstVisible / size + 1, pages ? pages : 1);
    return ink(label, 65 + x, 183, 270, true, menu->panelOpacity, true);
}

static bool gridOutline(const RenderTexture *solid, float x, float y, float alpha)
{
    const float edge = 2, width = EXTRAS_GRID_WIDTH, height = EXTRAS_GRID_HEIGHT;
    const uint32_t color = 0xff2b3845u;
    bool ok = rendererDraw(solid, NULL, NULL, NULL, x - edge, y - edge, width + 2 * edge, edge, 0, alpha, color);
    ok = rendererDraw(solid, NULL, NULL, NULL, x - edge, y + height, width + 2 * edge, edge, 0, alpha, color) && ok;
    ok = rendererDraw(solid, NULL, NULL, NULL, x - edge, y, edge, height, 0, alpha, color) && ok;
    return rendererDraw(solid, NULL, NULL, NULL, x + width, y, edge, height, 0, alpha, color) && ok;
}

static bool gridTop(const MenuSnapshot *menu, const ExtrasViewArt *art, float offset)
{
    const ExtrasSnapshot *state = &menu->extras;
    const float a = menu->panelOpacity;
    bool ok = title(menu, state->section == EXTRAS_GALLERY ? MENU_TEXT_GALLERY : MENU_TEXT_CINEMA, offset);
    for (unsigned i = 0; i < EXTRAS_GRID_SIZE; ++i) {
        const unsigned index = state->firstVisible + i;
        if (index >= state->itemCount) break;
        const float x = (float)(EXTRAS_GRID_X + (i % EXTRAS_GRID_COLUMNS) * EXTRAS_GRID_STEP_X) + offset;
        const float y = (float)(EXTRAS_GRID_Y + (i / EXTRAS_GRID_COLUMNS) * EXTRAS_GRID_STEP_Y);
        const bool selected = index == state->selected;
        if (selected) ok = gridOutline(art->solid, x, y, a * .75f) && ok;
        if (thumbnails[i].image.loaded) {
            ok = picture(&thumbnails[i].image, x + 3, y + 5, EXTRAS_GRID_WIDTH - 6, EXTRAS_GRID_HEIGHT - 10,
                         a * (selected ? 1 : .75f)) && ok;
            ok = picture(art->frame, x, y, EXTRAS_GRID_WIDTH, EXTRAS_GRID_HEIGHT, a) && ok;
        } else ok = picture(art->locked, x, y, EXTRAS_GRID_WIDTH, EXTRAS_GRID_HEIGHT, a * (selected ? 1 : .6f)) && ok;
    }
    ok = pageLabel(menu, EXTRAS_GRID_SIZE, offset) && ok;
    return ink(menuText(menu->language, MENU_TEXT_EXTRAS_OPEN_HELP), 65 + offset, 201, 270, true, a, true) && ok;
}

static bool previewTop(const MenuSnapshot *menu, const ExtrasViewArt *art, float x)
{
    const ExtrasEntry *entry = extrasContentUnlocked(menu->extras.section, menu->extras.selected) ?
                               extrasContentEntry(menu->extras.section, menu->extras.selected) : NULL;
    const float a = menu->panelOpacity;
    bool ok = true;
    if (preview.image.loaded) ok = picture(&preview.image, 75 + x, 47, 250, 150, a);
    else ok = picture(art->locked, 130 + x, 66, 140, 98, a);
    ok = ink(entry ? entry->title[menu->language] : menuText(menu->language, MENU_TEXT_EXTRAS_LOCKED),
             60 + x, 31, 280, true, a, true) && ok;
    if (menu->extras.section == EXTRAS_CINEMA)
        return ink(menuText(menu->language, MENU_TEXT_EXTRAS_VIDEO_HELP), 60 + x, 201, 280, true, a, true) && ok;
    char back[48];
    snprintf(back, sizeof back, "B: %s", menuText(menu->language, MENU_TEXT_BACK));
    return ink(back, 60 + x, 201, 280, true, a, true) && ok;
}

static bool creditsTop(const MenuSnapshot *menu, float x)
{
    const unsigned start = menu->extras.firstVisible;
    const float a = menu->panelOpacity;
    bool ok = title(menu, MENU_TEXT_CREDITS, x);
    float y = 49;
    for (unsigned row = 0; row < EXTRAS_CREDITS_PAGE_SIZE; ++row) {
        const ExtrasEntry *entry = extrasContentEntry(EXTRAS_CREDITS, start + row);
        if (!entry) break;
        const ExtrasEntry *previous = row ? extrasContentEntry(EXTRAS_CREDITS, start + row - 1) : NULL;
        if (row && (start + row + 1 == menu->extras.itemCount ||
                    (entry->heading && previous && !previous->heading))) y += 10;
        ok = ink(entry->title[menu->language], (entry->heading ? 64 : 74) + x, y, 262, !entry->heading, a, false) && ok;
        y += 18;
    }
    if (menu->extras.itemCount > EXTRAS_CREDITS_PAGE_SIZE) ok = pageLabel(menu, EXTRAS_CREDITS_PAGE_SIZE, x) && ok;
    char back[48];
    snprintf(back, sizeof back, "B: %s", menuText(menu->language, MENU_TEXT_BACK));
    return ink(back, 65 + x, 201, 270, true, a, true) && ok;
}

bool extrasViewTop(const MenuSnapshot *menu, const ExtrasViewArt *art, float offset)
{
    if (menu->panelOpacity <= 0) return true;
    if (menu->extras.section == EXTRAS_GALLERY && menu->extras.previewing && preview.image.loaded)
        return picture(&preview.image, 0, 0, 400, 240, menu->panelOpacity);
    bool ok = picture(art->panel, 50 + offset, -6, 300, 256, menu->panelOpacity);
    switch (menu->extras.section) {
        case EXTRAS_HUB: return title(menu, MENU_TEXT_EXTRAS, offset) && ok;
        case EXTRAS_JUKEBOX: return jukeboxTop(menu, art, offset) && ok;
        case EXTRAS_GALLERY:
        case EXTRAS_CINEMA: return (menu->extras.previewing ? previewTop(menu, art, offset) : gridTop(menu, art, offset)) && ok;
        case EXTRAS_CREDITS: return creditsTop(menu, offset) && ok;
        default: return ok;
    }
}

bool extrasViewBottom(const MenuSnapshot *menu, const ExtrasViewArt *art)
{
    return menu->panelOpacity <= 0 || hubBottom(menu, art);
}


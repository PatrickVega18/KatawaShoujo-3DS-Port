#include "menu.h"
#include <math.h>
#include <string.h>

enum {
    TOUCH_NONE, TOUCH_SLOT_ACTION, TOUCH_SLOT_BACK, TOUCH_LANGUAGE,
    TOUCH_OPTIONS_BACK, TOUCH_PAUSE_HISTORY, TOUCH_HISTORY_BACK
};

static float unit(float value)
{
    return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

static unsigned saveCount(const Menu *menu)
{
    unsigned count = 0;
    for (unsigned i = 0; i < MENU_SLOT_COUNT; ++i)
        if (menu->slots[i]) ++count;
    return count;
}

static int slotAt(const Menu *menu, unsigned index)
{
    for (unsigned i = 0; i < MENU_SLOT_COUNT; ++i) {
        const unsigned slot = menu->slotOrder[i];
        if (!menu->slots[slot]) continue;
        if (index == 0) return (int)slot;
        --index;
    }
    return -1;
}

static void normalizeSlots(Menu *menu)
{
    const unsigned count = saveCount(menu);
    menu->newFocus = menu->page == MENU_SAVE && count < MENU_SLOT_COUNT && (menu->newFocus || !count);
    if (count == 0) {
        menu->slotIndex = menu->scrollOffset = 0;
        return;
    }
    if (menu->slotIndex >= count) menu->slotIndex = count - 1;
    const unsigned maxScroll = count > MENU_VISIBLE_SLOTS ? count - MENU_VISIBLE_SLOTS : 0;
    if (menu->scrollOffset > maxScroll) menu->scrollOffset = maxScroll;
    if (menu->slotIndex < menu->scrollOffset) menu->scrollOffset = menu->slotIndex;
    if (menu->slotIndex >= menu->scrollOffset + MENU_VISIBLE_SLOTS)
        menu->scrollOffset = menu->slotIndex - MENU_VISIBLE_SLOTS + 1;
}

static void keepSlotSelection(Menu *menu, int selected)
{
    if (selected >= 0 && menu->slots[selected]) {
        menu->slotIndex = 0;
        for (unsigned i = 0; menu->slotOrder[i] != (unsigned)selected; ++i)
            if (menu->slots[menu->slotOrder[i]]) ++menu->slotIndex;
    }
    normalizeSlots(menu);
}

void menuSetSlots(Menu *menu, const bool slots[MENU_SLOT_COUNT])
{
    if (!menu) return;
    const int selected = slotAt(menu, menu->slotIndex);
    if (slots) memcpy(menu->slots, slots, sizeof(menu->slots));
    else memset(menu->slots, 0, sizeof(menu->slots));
    keepSlotSelection(menu, selected);
}

void menuSetSlotOrder(Menu *menu, const uint64_t creationOrder[MENU_SLOT_COUNT])
{
    if (!menu) return;
    const int selected = slotAt(menu, menu->slotIndex);
    uint64_t keys[MENU_SLOT_COUNT];
    for (unsigned slot = 0; slot < MENU_SLOT_COUNT; ++slot) {
        // Las partidas viejas se quedan en su sitio hasta borrarlas... sobrescribir no las manda al final.
        keys[slot] = creationOrder && creationOrder[slot] ? creationOrder[slot] : slot + 1;
        unsigned position = slot;
        while (position && keys[menu->slotOrder[position - 1]] > keys[slot]) {
            menu->slotOrder[position] = menu->slotOrder[position - 1];
            --position;
        }
        menu->slotOrder[position] = slot;
    }
    keepSlotSelection(menu, selected);
}

static void cancelTouchButton(Menu *menu)
{
    menu->touchButton = TOUCH_NONE;
    if (menu->pressedButton != MENU_PRESS_GAME_MENU) {
        menu->pressedButton = MENU_PRESS_NONE;
        menu->pressRemaining = 0.0f;
    }
}

static void cancelTouch(Menu *menu)
{
    cancelTouchButton(menu);
    menu->touchSlider = MENU_OPTION_COUNT;
    menu->historyDragging = false;
    menu->historyRepeatDirection = 0;
    menu->historyRepeatRemaining = 0;
    extrasCancelTouch(&menu->extras);
    menu->extras.volumeRepeatDirection = 0;
}

static void phase(Menu *menu, MenuPhase next)
{
    cancelTouch(menu);
    menu->phase = next;
    menu->elapsed = 0.0f;
}

void menuSetSettings(Menu *menu, const GameSettings *settings)
{
    if (!menu || !gameSettingsValid(settings)) return;
    menu->settings = *settings;
    menu->language = (MenuLanguage)settings->language;
}

void menuInit(Menu *menu, MenuLanguage language, const bool slots[MENU_SLOT_COUNT])
{
    if (!menu) return;
    memset(menu, 0, sizeof(*menu));
    extrasInit(&menu->extras);
    for (unsigned i = 0; i < MENU_SLOT_COUNT; ++i) menu->slotOrder[i] = i;
    const GameSettings defaults = gameSettingsDefault((unsigned)language);
    menuSetSettings(menu, &defaults);
    menu->popupIndex = 1;
    menu->targetSlot = -1;
    menu->pending.slot = -1;
    menuSetSlots(menu, slots);
    phase(menu, MENU_REVEAL);
}

static void action(Menu *menu, MenuActionType type, int slot)
{
    if (type != MENU_ACTION_SETTINGS) cancelTouch(menu);
    menu->pending = (MenuAction){type, slot, menu->language};
}

static void pressButton(Menu *menu, MenuButtonPress button)
{
    menu->pressedButton = button;
    menu->pressRemaining = MENU_BUTTON_PRESS_SECONDS;
}

void menuInitPause(Menu *menu, MenuLanguage language, const bool slots[MENU_SLOT_COUNT])
{
    menuInit(menu, language, slots);
    if (!menu) return;
    menu->inGame = true;
    menu->page = MENU_PAUSE;
    phase(menu, MENU_OPEN_DOTS);
}

void menuPressGameMenu(Menu *menu)
{
    if (menu) pressButton(menu, MENU_PRESS_GAME_MENU);
}

void menuSetExtrasPlaying(Menu *menu, int track)
{
    if (menu) extrasSetPlaying(&menu->extras, track);
}

void menuSaveResult(Menu *menu, bool success)
{
    if (!menu || !menu->inGame || menu->page != MENU_SAVE) return;
    if (success) {
        const bool wasPopup = menu->phase == MENU_POPUP_IDLE;
        menu->popup = MENU_POPUP_SAVED;
        menu->popupIndex = 0;
        phase(menu, wasPopup ? MENU_POPUP_IDLE : MENU_POPUP_OPEN);
    } else if (menu->phase == MENU_POPUP_IDLE) phase(menu, MENU_POPUP_CLOSE);
}

static float phaseDuration(MenuPhase current)
{
    switch (current) {
        case MENU_REVEAL: return MENU_REVEAL_SECONDS;
        case MENU_OPEN_DOTS:
        case MENU_CLOSE_DOTS:
        case MENU_START_DOTS: return MENU_DOTS_SECONDS * 2.0f;
        case MENU_OPEN_PANEL:
        case MENU_CLOSE_PANEL:
        case MENU_LANGUAGE_OPEN:
        case MENU_LANGUAGE_CLOSE:
        case MENU_POPUP_OPEN:
        case MENU_POPUP_CLOSE: return MENU_PANEL_SECONDS;
        case MENU_LOAD_COVER: return MENU_LOAD_FADE_SECONDS;
        default: return 0.0f;
    }
}

static void finishPhase(Menu *menu)
{
    switch (menu->phase) {
        case MENU_REVEAL:
        case MENU_OPEN_PANEL: phase(menu, MENU_IDLE); break;
        case MENU_OPEN_DOTS: phase(menu, MENU_OPEN_PANEL); break;
        case MENU_CLOSE_PANEL:
            if (menu->inGame && menu->page != MENU_PAUSE) {
                menu->page = MENU_PAUSE;
                phase(menu, MENU_OPEN_PANEL);
            } else phase(menu, MENU_CLOSE_DOTS);
            break;
        case MENU_CLOSE_DOTS: {
            const bool closedExtras = menu->page == MENU_EXTRAS;
            menu->page = menu->inGame ? MENU_PAUSE : MENU_MAIN;
            menu->popup = MENU_POPUP_NONE;
            phase(menu, MENU_IDLE);
            if (menu->inGame) action(menu, MENU_ACTION_CONTINUE, -1);
            else if (closedExtras) action(menu, MENU_ACTION_EXTRAS_CLOSE, -1);
            break;
        }
        case MENU_START_DOTS:
            phase(menu, MENU_COVERED);
            action(menu, MENU_ACTION_START_GAME, -1);
            break;
        case MENU_POPUP_OPEN: phase(menu, MENU_POPUP_IDLE); break;
        case MENU_POPUP_CLOSE:
            menu->popup = MENU_POPUP_NONE;
            phase(menu, MENU_IDLE);
            break;
        case MENU_LANGUAGE_OPEN: phase(menu, MENU_IDLE); break;
        case MENU_LANGUAGE_CLOSE:
            menu->languageOpen = false;
            phase(menu, MENU_IDLE);
            break;
        case MENU_LOAD_COVER:
            phase(menu, MENU_COVERED);
            action(menu, menu->popup == MENU_POPUP_MAIN ? MENU_ACTION_RETURN_TITLE :
                   MENU_ACTION_LOAD_SLOT, menu->targetSlot);
            break;
        default: break;
    }
}

/*Sexoooooooooo xd */
static void update(Menu *menu, float seconds)
{
    float duration;
    while (seconds > 0.0f && (duration = phaseDuration(menu->phase)) > 0.0f) {
        const float remaining = duration - menu->elapsed;
        if (seconds < remaining) {
            menu->elapsed += seconds;
            return;
        }
        seconds -= remaining;
        finishPhase(menu);
    }
}

static bool navigation(uint32_t input, uint32_t previous, uint32_t next, int *delta)
{
    if (!(input & (previous | next))) return false;
    *delta = !!(input & next) - !!(input & previous);
    return true;
}

static unsigned wrap(unsigned index, int delta, unsigned count)
{
    if (delta < 0) return index ? index - 1 : count - 1;
    if (delta > 0) return index + 1 == count ? 0 : index + 1;
    return index;
}

static void openPage(Menu *menu, MenuPage page)
{
    menu->page = page;
    if (page == MENU_LOAD || page == MENU_SAVE) {
        menu->slotIndex = menu->scrollOffset = 0;
        menu->newFocus = false;
        normalizeSlots(menu);
    }
    if (page == MENU_OPTIONS) menu->optionIndex = MENU_OPTION_MUSIC;
    if (page == MENU_EXTRAS) extrasInit(&menu->extras);
    if (page == MENU_HISTORY) {
        menu->historyMovement = 0;
        menu->historyDragging = false;
        menu->historySeeking = false;
    }
    phase(menu, menu->inGame ? MENU_OPEN_PANEL : MENU_OPEN_DOTS);
}

static bool openPopup(Menu *menu, MenuPopup popup)
{
    menu->targetSlot = slotAt(menu, menu->slotIndex);
    if (menu->targetSlot < 0 && popup != MENU_POPUP_MAIN) return false;
    menu->popup = popup;
    menu->popupIndex = 1;
    phase(menu, MENU_POPUP_OPEN);
    return true;
}

static void popupInput(Menu *menu, uint32_t input)
{
    if (menu->popup == MENU_POPUP_SAVED) {
        if (input & (MENU_INPUT_A | MENU_INPUT_B | MENU_INPUT_START)) {
            menu->page = MENU_PAUSE;
            phase(menu, MENU_POPUP_CLOSE);
        }
        return;
    }
    if (input & (MENU_INPUT_B | MENU_INPUT_START)) {
        phase(menu, MENU_POPUP_CLOSE);
        return;
    }
    if (input & (MENU_INPUT_UP | MENU_INPUT_DOWN | MENU_INPUT_LEFT | MENU_INPUT_RIGHT)) {
        const bool previous = (input & (MENU_INPUT_UP | MENU_INPUT_LEFT)) != 0;
        const bool next = (input & (MENU_INPUT_DOWN | MENU_INPUT_RIGHT)) != 0;
        if (previous != next) menu->popupIndex = 1 - menu->popupIndex;
        return;
    }
    if (!(input & MENU_INPUT_A)) return;
    if (menu->popupIndex == 1) {
        phase(menu, MENU_POPUP_CLOSE);
    } else if (menu->popup == MENU_POPUP_MAIN) {
        phase(menu, MENU_LOAD_COVER);
    } else if (menu->targetSlot < 0 ||
        !menu->slots[menu->targetSlot]) {
        phase(menu, MENU_POPUP_CLOSE);
    } else if (menu->popup == MENU_POPUP_LOAD) {
        phase(menu, MENU_LOAD_COVER);
    } else if (menu->popup == MENU_POPUP_DELETE) {
        action(menu, MENU_ACTION_DELETE_SLOT, menu->targetSlot);
        phase(menu, MENU_POPUP_CLOSE);
    } else if (menu->popup == MENU_POPUP_OVERWRITE) {
        action(menu, MENU_ACTION_SAVE_SLOT, menu->targetSlot);
    }
}

static bool activateSlot(Menu *menu)
{
    if (!menu->newFocus)
        return openPopup(menu, menu->page == MENU_SAVE ? MENU_POPUP_OVERWRITE : MENU_POPUP_LOAD);
    for (unsigned slot = 0; slot < MENU_SLOT_COUNT; ++slot)
        if (!menu->slots[slot]) {
            action(menu, MENU_ACTION_SAVE_SLOT, (int)slot);
            return true;
        }
    return false;
}

static void slotInput(Menu *menu, uint32_t input)
{
    int delta;
    if (input & MENU_INPUT_B) {
        phase(menu, MENU_CLOSE_PANEL);
    } else if (menu->page == MENU_SAVE && (input & (MENU_INPUT_LEFT | MENU_INPUT_RIGHT)) &&
               saveCount(menu) < MENU_SLOT_COUNT) {
        menu->newFocus = true;
    } else if (navigation(input, MENU_INPUT_UP, MENU_INPUT_DOWN, &delta)) {
        const unsigned count = saveCount(menu);
        const unsigned choices = count + (menu->page == MENU_SAVE && count < MENU_SLOT_COUNT);
        if (!choices || !delta) return;
        const unsigned selected = wrap(menu->newFocus ? count : menu->slotIndex, delta, choices);
        menu->newFocus = selected == count;
        if (!menu->newFocus) menu->slotIndex = selected;
        normalizeSlots(menu);
    } else if ((input & MENU_INPUT_X) && !menu->newFocus) {
        openPopup(menu, MENU_POPUP_DELETE);
    } else if (input & MENU_INPUT_A) {
        activateSlot(menu);
    }
}

static unsigned *optionLevel(Menu *menu, unsigned option)
{
    switch (option) {
        case MENU_OPTION_MUSIC: return &menu->settings.musicVolume;
        case MENU_OPTION_SFX: return &menu->settings.sfxVolume;
        case MENU_OPTION_TEXT: return &menu->settings.textSpeed;
        default: return NULL;
    }
}

static void setOptionLevel(Menu *menu, unsigned *level, unsigned value)
{
    if (*level == value) return;
    *level = value;
    action(menu, MENU_ACTION_SETTINGS, -1);
}

static void openLanguages(Menu *menu)
{
    if (menu->inGame) return;
    menu->optionIndex = MENU_OPTION_LANGUAGE;
    menu->languageIndex = menu->settings.language;
    menu->languageOpen = true;
    phase(menu, MENU_LANGUAGE_OPEN);
}

static void optionsInput(Menu *menu, uint32_t input)
{
    int delta;
    if (menu->inGame) menu->languageOpen = false;
    if (menu->languageOpen) {
        if (input & (MENU_INPUT_B | MENU_INPUT_START)) phase(menu, MENU_LANGUAGE_CLOSE);
        else if (navigation(input, MENU_INPUT_UP | MENU_INPUT_LEFT, MENU_INPUT_DOWN | MENU_INPUT_RIGHT, &delta))
            menu->languageIndex = wrap(menu->languageIndex, delta, 2);
        else if (input & MENU_INPUT_A) {
            if (menu->settings.language != menu->languageIndex) {
                menu->settings.language = menu->languageIndex;
                menu->language = (MenuLanguage)menu->languageIndex;
                action(menu, MENU_ACTION_LANGUAGE, -1);
            }
            phase(menu, MENU_LANGUAGE_CLOSE);
        }
        return;
    }
    if (input & (MENU_INPUT_B | MENU_INPUT_START)) phase(menu, MENU_CLOSE_PANEL);
    else if (navigation(input, MENU_INPUT_UP, MENU_INPUT_DOWN, &delta)) {
        menu->optionIndex = wrap(menu->optionIndex, delta, MENU_OPTION_COUNT);
        if (menu->inGame && menu->optionIndex == MENU_OPTION_LANGUAGE)
            menu->optionIndex = delta < 0 ? MENU_OPTION_TEXT : MENU_OPTION_BACK;
    } else if (navigation(input, MENU_INPUT_LEFT, MENU_INPUT_RIGHT, &delta)) {
        unsigned *level = optionLevel(menu, menu->optionIndex);
        if (level && ((delta < 0 && *level > 0) || (delta > 0 && *level < SETTINGS_LEVEL_MAX)))
            setOptionLevel(menu, level, (unsigned)((int)*level + delta));
    } else if (input & MENU_INPUT_A) {
        if (menu->optionIndex == MENU_OPTION_LANGUAGE) openLanguages(menu);
        else if (menu->optionIndex == MENU_OPTION_BACK) phase(menu, MENU_CLOSE_PANEL);
    }
}

static void applyExtrasAction(Menu *menu, ExtrasAction extra)
{
    switch (extra.type) {
        case EXTRAS_ACTION_CLOSE: phase(menu, MENU_CLOSE_PANEL); break;
        case EXTRAS_ACTION_PLAY_MUSIC: action(menu, MENU_ACTION_JUKEBOX_PLAY, extra.index); break;
        case EXTRAS_ACTION_STOP_MUSIC: action(menu, MENU_ACTION_JUKEBOX_STOP, -1); break;
        case EXTRAS_ACTION_PLAY_VIDEO: action(menu, MENU_ACTION_CINEMA_PLAY, extra.index); break;
        case EXTRAS_ACTION_VOLUME:
            setOptionLevel(menu, &menu->settings.musicVolume, (unsigned)extra.index);
            break;
        case EXTRAS_ACTION_NONE: break;
    }
}

static unsigned touchButtonAt(const Menu *menu, unsigned x, unsigned y)
{
    if (menu->page == MENU_SAVE || menu->page == MENU_LOAD) {
        if (x < MENU_SLOTS_TOUCH_X || x >= MENU_SLOTS_TOUCH_X + MENU_SLOTS_TOUCH_WIDTH) return TOUCH_NONE;
        if (y >= MENU_SLOTS_TOUCH_ACTION_Y && y < MENU_SLOTS_TOUCH_ACTION_Y + MENU_SLOTS_TOUCH_HEIGHT &&
            (menu->newFocus || slotAt(menu, menu->slotIndex) >= 0)) return TOUCH_SLOT_ACTION;
        if (y >= MENU_SLOTS_TOUCH_BACK_Y && y < MENU_SLOTS_TOUCH_BACK_Y + MENU_SLOTS_TOUCH_HEIGHT)
            return TOUCH_SLOT_BACK;
    } else if (menu->page == MENU_OPTIONS && (menu->inGame || !menu->languageOpen) &&
               x >= MENU_OPTION_BUTTON_LEFT && x < MENU_OPTION_BUTTON_LEFT + MENU_OPTION_BUTTON_WIDTH) {
        const unsigned backY = menu->inGame ? MENU_OPTION_PAUSE_BACK_Y : MENU_OPTION_BACK_Y;
        if (!menu->inGame && y >= MENU_OPTION_LANGUAGE_Y && y < MENU_OPTION_LANGUAGE_Y + MENU_OPTION_BUTTON_HEIGHT)
            return TOUCH_LANGUAGE;
        if (y >= backY && y < backY + MENU_OPTION_BUTTON_HEIGHT) return TOUCH_OPTIONS_BACK;
    } else if (menu->page == MENU_PAUSE && x >= 165 && x < 307 && y >= 195 && y < 225) {
        return TOUCH_PAUSE_HISTORY;
    } else if (menu->page == MENU_HISTORY && x >= 90 && x < 230 && y >= 188 && y < 220) {
        return TOUCH_HISTORY_BACK;
    }
    return TOUCH_NONE;
}

void menuTouch(Menu *menu, bool touching, unsigned x, unsigned y)
{
    if (!menu) return;
    const bool pressed = touching && !menu->touchHeld;
    const bool released = !touching && menu->touchHeld;
    menu->touchHeld = touching;
    const bool settingsPending = menu->pending.type == MENU_ACTION_SETTINGS &&
                                 (menu->page == MENU_OPTIONS || menu->page == MENU_EXTRAS);
    if (menu->phase != MENU_IDLE || menu->popup != MENU_POPUP_NONE ||
        (menu->pending.type != MENU_ACTION_NONE && !settingsPending)) {
        cancelTouch(menu);
        return;
    }
    if (menu->page == MENU_EXTRAS) {
        applyExtrasAction(menu, extrasTouch(&menu->extras, touching, pressed, x, y));
        return;
    }
    if (touching) {
        menu->touchX = x;
        menu->touchY = y;
        if (pressed) {
            menu->touchPage = menu->page;
            menu->touchButton = touchButtonAt(menu, x, y);
        }
        if (menu->touchPage != menu->page) cancelTouchButton(menu);
        const unsigned button = touchButtonAt(menu, x, y);
        const bool inside = menu->touchButton != TOUCH_NONE && button == menu->touchButton;
        static const MenuButtonPress pressedButtons[] = {
            [TOUCH_SLOT_ACTION] = MENU_PRESS_SLOT_ACTION, [TOUCH_SLOT_BACK] = MENU_PRESS_SLOT_BACK,
            [TOUCH_LANGUAGE] = MENU_PRESS_OPTIONS_LANGUAGE,
            [TOUCH_OPTIONS_BACK] = MENU_PRESS_OPTIONS_BACK,
            [TOUCH_PAUSE_HISTORY] = MENU_PRESS_PAUSE_HISTORY, [TOUCH_HISTORY_BACK] = MENU_PRESS_HISTORY_BACK
        };
        const MenuButtonPress visible = inside ? pressedButtons[button] : MENU_PRESS_NONE;
        if (visible || menu->pressedButton != MENU_PRESS_GAME_MENU) menu->pressedButton = visible;
    } else {
        // Al soltar se pierde la posición del lápiz... no la adivinemos ahora XD.
        const unsigned button = released && menu->touchPage == menu->page &&
                                touchButtonAt(menu, menu->touchX, menu->touchY) == menu->touchButton ?
                                menu->touchButton : TOUCH_NONE;
        cancelTouchButton(menu);
        menu->touchSlider = MENU_OPTION_COUNT;
        menu->historyDragging = false;
        switch (button) {
            case TOUCH_SLOT_ACTION: activateSlot(menu); break;
            case TOUCH_SLOT_BACK:
            case TOUCH_HISTORY_BACK: phase(menu, MENU_CLOSE_PANEL); break;
            case TOUCH_LANGUAGE: openLanguages(menu); break;
            case TOUCH_OPTIONS_BACK:
                menu->optionIndex = MENU_OPTION_BACK;
                phase(menu, MENU_CLOSE_PANEL);
                break;
            case TOUCH_PAUSE_HISTORY:
                menu->mainIndex = 4;
                openPage(menu, MENU_HISTORY);
                break;
            default: break;
        }
        return;
    }
    if (menu->page == MENU_HISTORY) {
        menu->historyRepeatDirection = 0;
        menu->historyRepeatRemaining = 0;
        if (pressed) menu->historyDragging = x >= 28 && x < 292 && y >= 105 && y < 157;
        if (menu->historyDragging) {
            const unsigned position = x <= 40 ? 0 : x >= 280 ? 1000 : (x-40)*1000/240;
            if (pressed || !menu->historySeeking || menu->historyPosition != position) {
                menu->historyPosition = position;
                menu->historySeeking = true;
                ++menu->historyRevision;
            }
        }
        return;
    }
    if (menu->page != MENU_OPTIONS || (!menu->inGame && menu->languageOpen)) {
        menu->touchSlider = MENU_OPTION_COUNT;
        return;
    }
    if (pressed) {
        for (unsigned slider = 0; slider < MENU_OPTION_LANGUAGE; ++slider) {
            const unsigned track = MENU_SLIDER_Y + MENU_SLIDER_ROW * slider;
            if (x >= MENU_SLIDER_LEFT - 12 && x <= MENU_SLIDER_RIGHT + 12 && y >= track - 21 && y <= track + 11) {
                menu->touchSlider = menu->optionIndex = slider;
                break;
            }
        }
    }
    unsigned *level = optionLevel(menu, menu->touchSlider);
    if (!level) return;
    const unsigned span = MENU_SLIDER_RIGHT - MENU_SLIDER_LEFT;
    const unsigned position = x < MENU_SLIDER_LEFT ? 0 : x > MENU_SLIDER_RIGHT ? span : x - MENU_SLIDER_LEFT;
    setOptionLevel(menu, level, (position * SETTINGS_LEVEL_MAX + span / 2) / span);
}

static void historyInput(Menu *menu, float seconds, uint32_t inputEdges, uint32_t held)
{
    if (inputEdges & (MENU_INPUT_B | MENU_INPUT_START)) {
        phase(menu, MENU_CLOSE_PANEL);
        return;
    }
    const unsigned vertical = MENU_INPUT_UP | MENU_INPUT_DOWN;
    const int heldDirection = !!(held & MENU_INPUT_HELD_DOWN) - !!(held & MENU_INPUT_HELD_UP);
    int direction;
    if (navigation(inputEdges, MENU_INPUT_UP, MENU_INPUT_DOWN, &direction)) {
        menu->historyRepeatDirection = !(inputEdges & ~vertical) && !menu->touchHeld && direction == heldDirection ? direction : 0;
        menu->historyRepeatRemaining = .35f;
        if (!direction) return;
    } else if (!inputEdges && !menu->touchHeld && heldDirection && heldDirection == menu->historyRepeatDirection) {
        menu->historyRepeatRemaining -= seconds;
        if (menu->historyRepeatRemaining > 0) return;
        menu->historyRepeatRemaining = .08f;
        direction = heldDirection;
    } else {
        menu->historyRepeatDirection = 0;
        menu->historyRepeatRemaining = 0;
        if (!(inputEdges & (MENU_INPUT_L | MENU_INPUT_R))) return;
        direction = inputEdges & MENU_INPUT_L ? -11 : 11;
    }
    menu->historySeeking = false;
    menu->historyMovement = direction;
    ++menu->historyRevision;
}

static bool jukeboxVolumeInput(Menu *menu, float seconds, uint32_t inputEdges, uint32_t held)
{
    ExtrasState *extras = &menu->extras;
    const unsigned horizontal = MENU_INPUT_LEFT | MENU_INPUT_RIGHT;
    const int heldDirection = !!(held & MENU_INPUT_HELD_RIGHT) - !!(held & MENU_INPUT_HELD_LEFT);
    int direction;
    if (!(inputEdges & ~horizontal) && navigation(inputEdges, MENU_INPUT_LEFT, MENU_INPUT_RIGHT, &direction)) {
        extrasCancelTouch(extras);
        extras->volumeRepeatDirection = direction == heldDirection ? direction : 0;
        extras->volumeRepeatRemaining = .35f;
        if (!direction) return true;
        if (extras->focus != EXTRAS_FOCUS_VOLUME) {
            extras->focus = EXTRAS_FOCUS_VOLUME;
            return true;
        }
    } else if (!inputEdges && extras->focus == EXTRAS_FOCUS_VOLUME &&
               heldDirection && heldDirection == extras->volumeRepeatDirection) {
        extras->volumeRepeatRemaining -= seconds;
        if (extras->volumeRepeatRemaining > 0) return true;
        extras->volumeRepeatRemaining = .08f;
        direction = heldDirection;
    } else {
        extras->volumeRepeatDirection = 0;
        return false;
    }
    const unsigned level = menu->settings.musicVolume;
    if ((direction < 0 && level > 0) || (direction > 0 && level < SETTINGS_LEVEL_MAX))
        setOptionLevel(menu, &menu->settings.musicVolume, (unsigned)((int)level + direction));
    return true;
}

void menuStep(Menu *menu, float seconds, uint32_t input)
{
    if (!menu) return;
    if (!isfinite(seconds) || seconds < 0.0f) {
        cancelTouch(menu);
        return;
    }
    const uint32_t inputEdges = input & ~(uint32_t)(MENU_INPUT_HELD_LEFT | MENU_INPUT_HELD_RIGHT |
                                                 MENU_INPUT_HELD_UP | MENU_INPUT_HELD_DOWN);
    if (inputEdges) cancelTouchButton(menu);
    if (menu->pressedButton == MENU_PRESS_GAME_MENU) {
        menu->pressRemaining -= seconds;
        if (menu->pressRemaining <= 0.0f) {
            menu->pressedButton = MENU_PRESS_NONE;
            menu->pressRemaining = 0.0f;
        }
    }
    const bool wasInteractive = menu->phase == MENU_IDLE || menu->phase == MENU_POPUP_IDLE;
    update(menu, seconds);
    /* Ojo... si la transición termina aquí, ese mismo A no entra también al menú xd. */
    if (!wasInteractive || (menu->pending.type != MENU_ACTION_NONE && menu->pending.type != MENU_ACTION_SETTINGS)) {
        cancelTouch(menu);
        return;
    }
    if (menu->phase == MENU_POPUP_IDLE) {
        popupInput(menu, inputEdges);
        return;
    }
    if (menu->phase != MENU_IDLE) return;
    int delta;
    switch (menu->page) {
        case MENU_MAIN:
            if (navigation(inputEdges, MENU_INPUT_UP, MENU_INPUT_DOWN, &delta))
                menu->mainIndex = wrap(menu->mainIndex, delta, 4);
            else if (inputEdges & MENU_INPUT_A) {
                if (menu->mainIndex == 0) phase(menu, MENU_START_DOTS);
                else openPage(menu, (MenuPage)menu->mainIndex);
            }
            break;
        case MENU_PAUSE:
            if (inputEdges & (MENU_INPUT_B | MENU_INPUT_START)) phase(menu, MENU_CLOSE_PANEL);
            else if (navigation(inputEdges, MENU_INPUT_UP, MENU_INPUT_DOWN, &delta))
                menu->mainIndex = wrap(menu->mainIndex, delta, 6);
            else if (inputEdges & MENU_INPUT_A) {
                if (menu->mainIndex == 0) phase(menu, MENU_CLOSE_PANEL);
                else if (menu->mainIndex == 1) openPage(menu, MENU_SAVE);
                else if (menu->mainIndex == 2) openPage(menu, MENU_LOAD);
                else if (menu->mainIndex == 3) openPage(menu, MENU_OPTIONS);
                else if (menu->mainIndex == 4) openPage(menu, MENU_HISTORY);
                else openPopup(menu, MENU_POPUP_MAIN);
            }
            break;
        case MENU_SAVE:
        case MENU_LOAD: slotInput(menu, inputEdges); break;
        case MENU_OPTIONS: optionsInput(menu, inputEdges); break;
        case MENU_HISTORY:
            historyInput(menu, seconds, inputEdges, input);
            break;
        case MENU_EXTRAS:
            if (menu->pending.type == MENU_ACTION_NONE &&
                (menu->extras.section != EXTRAS_JUKEBOX || !jukeboxVolumeInput(menu, seconds, inputEdges, input)))
                applyExtrasAction(menu, extrasInput(&menu->extras, inputEdges));
            break;
        default: break;
    }
}

MenuAction menuTakeAction(Menu *menu)
{
    if (!menu) return (MenuAction){MENU_ACTION_NONE, -1, MENU_ES};
    const MenuAction result = menu->pending;
    menu->pending = (MenuAction){MENU_ACTION_NONE, -1, menu->language};
    return result;
}

MenuSnapshot menuSnapshot(const Menu *menu)
{
    MenuSnapshot result = {0};
    for (unsigned i = 0; i < MENU_VISIBLE_SLOTS; ++i) result.visibleSlots[i] = -1;
    result.selectedSlot = -1;
    result.extras.playingTrack = result.extras.shownImage = -1;
    if (!menu) return result;
    result.page = menu->page;
    result.phase = menu->phase;
    result.language = menu->language;
    result.settings = menu->settings;
    result.extras = extrasSnapshot(&menu->extras);
    result.languageIndex = menu->languageIndex;
    result.historyRevision = menu->historyRevision;
    result.historyMovement = menu->historyMovement;
    result.historyDragging = menu->historyDragging;
    result.historyPosition = menu->historyPosition;
    result.historySeeking = menu->historySeeking;
    result.languageOpacity = menu->languageOpen && !menu->inGame ? 1.0f : 0.0f;
    result.popup = menu->popup;
    result.mainIndex = menu->mainIndex;
    result.optionIndex = menu->optionIndex;
    result.popupIndex = menu->popupIndex;
    result.scrollOffset = menu->scrollOffset;
    result.saveCount = saveCount(menu);
    result.newFocus = menu->newFocus;
    result.pressedButton = menu->pressedButton;
    result.inGame = menu->inGame;
    result.canCreate = menu->page == MENU_SAVE && result.saveCount < MENU_SLOT_COUNT;
    result.acceptsInput = (menu->phase == MENU_IDLE || menu->phase == MENU_POPUP_IDLE) &&
                          menu->pending.type == MENU_ACTION_NONE;
    if (!menu->newFocus) result.selectedSlot = slotAt(menu, menu->slotIndex);
    for (unsigned i = 0; i < MENU_VISIBLE_SLOTS; ++i)
        result.visibleSlots[i] = slotAt(menu, menu->scrollOffset + i);
    result.titleCardTime = menu->phase == MENU_REVEAL ? menu->elapsed : MENU_REVEAL_SECONDS;
    result.musicGain = 1.0f;
    if (menu->page != MENU_MAIN) {
        result.dotsTop = result.dotsBottom = 1.0f;
        result.dotsOpacity = MENU_DIM_OPACITY;
        result.panelOpacity = 1.0f;
    }
    const float panel = unit(menu->elapsed / MENU_PANEL_SECONDS);
    const float first = unit(menu->elapsed / MENU_DOTS_SECONDS);
    const float second = unit((menu->elapsed - MENU_DOTS_SECONDS) / MENU_DOTS_SECONDS);
    switch (menu->phase) {
        case MENU_REVEAL:
            result.blackOpacity = 1.0f - unit(menu->elapsed / MENU_REVEAL_SECONDS);
            result.musicGain = 1.0f - result.blackOpacity;
            break;
        case MENU_OPEN_DOTS:
            result.dotsTop = first;
            result.dotsBottom = second;
            result.panelOpacity = 0.0f;
            break;
        case MENU_OPEN_PANEL: result.panelOpacity = panel; break;
        case MENU_CLOSE_PANEL: result.panelOpacity = 1.0f - panel; break;
        case MENU_LANGUAGE_OPEN: result.languageOpacity = menu->inGame ? 0.0f : panel; break;
        case MENU_LANGUAGE_CLOSE: result.languageOpacity = menu->inGame ? 0.0f : 1.0f - panel; break;
        case MENU_CLOSE_DOTS:
            result.dotsTop = 1.0f - second;
            result.dotsBottom = 1.0f - first;
            result.panelOpacity = 0.0f;
            break;
        case MENU_START_DOTS:
            result.dotsFromBottom = true;
            result.dotsOpacity = 1.0f;
            result.dotsTop = second;
            result.dotsBottom = first;
            result.musicGain = 1.0f - unit(menu->elapsed / (MENU_DOTS_SECONDS * 2.0f));
            break;
        case MENU_POPUP_OPEN:
            result.panelOpacity = 1.0f - panel;
            result.popupOpacity = panel;
            break;
        case MENU_POPUP_IDLE:
            result.panelOpacity = 0.0f;
            result.popupOpacity = 1.0f;
            break;
        case MENU_POPUP_CLOSE:
            result.panelOpacity = panel;
            result.popupOpacity = 1.0f - panel;
            break;
        case MENU_LOAD_COVER:
            result.blackOpacity = unit(menu->elapsed / MENU_LOAD_FADE_SECONDS);
            result.panelOpacity = 0.0f;
            result.popupOpacity = 1.0f - panel;
            result.musicGain = 1.0f - result.blackOpacity;
            break;
        case MENU_COVERED:
            result.blackOpacity = 1.0f;
            result.panelOpacity = 0.0f;
            result.musicGain = 0.0f;
            break;
        default: break;
    }
    return result;
}

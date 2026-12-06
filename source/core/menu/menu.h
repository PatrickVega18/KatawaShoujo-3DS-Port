#ifndef KS_MENU_H
#define KS_MENU_H

#include "core/settings.h"
#include "extras.h"
#include <stdbool.h>
#include <stdint.h>

#define MENU_SLOT_COUNT 99
#define MENU_VISIBLE_SLOTS 3
#define MENU_REVEAL_SECONDS 1.5f
#define MENU_DOTS_SECONDS 0.5f
#define MENU_PANEL_SECONDS 0.3f
#define MENU_LOAD_FADE_SECONDS 0.5f
#define MENU_DIM_OPACITY 0.4f

/* Los controles de abajo y el toque usan las mismas coordenadas... que el botón no viva en dos sitios distintos. */
#define MENU_SLIDER_LEFT 61u
#define MENU_SLIDER_RIGHT 259u
#define MENU_SLIDER_Y 70u
#define MENU_SLIDER_ROW 37u
#define MENU_OPTION_BUTTON_LEFT 58u
#define MENU_OPTION_BUTTON_WIDTH 204u
#define MENU_OPTION_LANGUAGE_Y 165u
#define MENU_OPTION_BACK_Y 200u
#define MENU_OPTION_PAUSE_BACK_Y 184u
#define MENU_OPTION_BUTTON_HEIGHT 26u
#define MENU_SLOTS_TOUCH_X 58u
#define MENU_SLOTS_TOUCH_WIDTH 204u
#define MENU_SLOTS_TOUCH_HEIGHT 30u
#define MENU_SLOTS_TOUCH_ACTION_Y 100u
#define MENU_SLOTS_TOUCH_BACK_Y 152u
#define MENU_BUTTON_PRESS_SECONDS 0.12f

typedef enum { MENU_ES, MENU_EN } MenuLanguage;
typedef enum { MENU_MAIN, MENU_LOAD, MENU_OPTIONS, MENU_EXTRAS, MENU_PAUSE, MENU_SAVE, MENU_HISTORY } MenuPage;
typedef enum {
    MENU_PRESS_NONE, MENU_PRESS_SLOT_ACTION, MENU_PRESS_SLOT_BACK, MENU_PRESS_GAME_MENU,
    MENU_PRESS_PAUSE_HISTORY, MENU_PRESS_HISTORY_BACK, MENU_PRESS_OPTIONS_BACK,
    MENU_PRESS_OPTIONS_LANGUAGE
} MenuButtonPress;
typedef enum {
    MENU_OPTION_MUSIC, MENU_OPTION_SFX, MENU_OPTION_TEXT, MENU_OPTION_LANGUAGE, MENU_OPTION_BACK, MENU_OPTION_COUNT
} MenuOption;
typedef enum {
    MENU_POPUP_NONE, MENU_POPUP_LOAD, MENU_POPUP_DELETE, MENU_POPUP_OVERWRITE,
    MENU_POPUP_MAIN, MENU_POPUP_SAVED
} MenuPopup;
typedef enum {
    MENU_REVEAL, MENU_IDLE, MENU_OPEN_DOTS, MENU_OPEN_PANEL,
    MENU_CLOSE_PANEL, MENU_CLOSE_DOTS, MENU_START_DOTS,
    MENU_POPUP_OPEN, MENU_POPUP_IDLE, MENU_POPUP_CLOSE,
    MENU_LOAD_COVER, MENU_COVERED, MENU_LANGUAGE_OPEN, MENU_LANGUAGE_CLOSE
} MenuPhase;

typedef enum {
    MENU_INPUT_UP = 1u << 0,
    MENU_INPUT_DOWN = 1u << 1,
    MENU_INPUT_LEFT = 1u << 2,
    MENU_INPUT_RIGHT = 1u << 3,
    MENU_INPUT_A = 1u << 4,
    MENU_INPUT_B = 1u << 5,
    MENU_INPUT_START = 1u << 6,
    MENU_INPUT_X = 1u << 7,
    MENU_INPUT_L = 1u << 8,
    MENU_INPUT_R = 1u << 9,
    MENU_INPUT_HELD_LEFT = 1u << 10,
    MENU_INPUT_HELD_RIGHT = 1u << 11,
    MENU_INPUT_HELD_UP = 1u << 12,
    MENU_INPUT_HELD_DOWN = 1u << 13
} MenuInput;

typedef enum {
    MENU_ACTION_NONE, MENU_ACTION_START_GAME, MENU_ACTION_LOAD_SLOT,
    MENU_ACTION_DELETE_SLOT, MENU_ACTION_LANGUAGE, MENU_ACTION_CONTINUE,
    MENU_ACTION_SAVE_SLOT, MENU_ACTION_RETURN_TITLE, MENU_ACTION_SETTINGS,
    MENU_ACTION_JUKEBOX_PLAY, MENU_ACTION_JUKEBOX_STOP, MENU_ACTION_CINEMA_PLAY, MENU_ACTION_EXTRAS_CLOSE
} MenuActionType;

typedef struct {
    MenuActionType type;
    int slot;
    MenuLanguage language;
} MenuAction;

typedef struct {
    MenuPage page;
    MenuPhase phase;
    MenuLanguage language;
    GameSettings settings;
    ExtrasState extras;
    unsigned mainIndex, optionIndex, slotIndex, scrollOffset;
    unsigned slotOrder[MENU_SLOT_COUNT];
    bool slots[MENU_SLOT_COUNT];
    bool newFocus, inGame;
    bool languageOpen, touchHeld;
    unsigned languageIndex, touchSlider;
    unsigned touchButton, touchX, touchY;
    MenuPage touchPage;
    uint32_t historyRevision;
    int historyMovement;
    unsigned historyPosition;
    bool historyDragging, historySeeking;
    int historyRepeatDirection;
    float historyRepeatRemaining;
    MenuButtonPress pressedButton;
    float pressRemaining;
    MenuPopup popup;
    unsigned popupIndex;
    int targetSlot;
    float elapsed;
    MenuAction pending;
} Menu;

typedef struct {
    MenuPage page;
    MenuPhase phase;
    MenuLanguage language;
    GameSettings settings;
    ExtrasSnapshot extras;
    MenuPopup popup;
    unsigned mainIndex, optionIndex, popupIndex, scrollOffset, saveCount, languageIndex;
    uint32_t historyRevision;
    int historyMovement;
    unsigned historyPosition;
    bool historyDragging, historySeeking;
    int selectedSlot;
    int visibleSlots[MENU_VISIBLE_SLOTS];
    bool newFocus, canCreate, inGame, acceptsInput;
    MenuButtonPress pressedButton;
    uint32_t titleCards;
    float titleCardTime;
    /* Esto es la fracción ya cubierta... si invertimos, seguimos desde ese borde, no desde cero. */
    float dotsTop, dotsBottom, dotsOpacity;
    bool dotsFromBottom;
    float blackOpacity, panelOpacity, popupOpacity, musicGain, languageOpacity;
} MenuSnapshot;

/* Volvemos al título por acá... no me pongas la intro otra vez. */
void menuInit(Menu *menu, MenuLanguage language, const bool slots[MENU_SLOT_COUNT]);
void menuInitPause(Menu *menu, MenuLanguage language, const bool slots[MENU_SLOT_COUNT]);
void menuPressGameMenu(Menu *menu);
void menuSetSettings(Menu *menu, const GameSettings *settings);
void menuSetExtrasPlaying(Menu *menu, int track);
/* Pasamos el estado continuo del lápiz antes de menuStep, en todas las páginas... también al cambiar de una a otra. */
void menuTouch(Menu *menu, bool touching, unsigned x, unsigned y);
void menuSetSlots(Menu *menu, const bool slots[MENU_SLOT_COUNT]);
void menuSetSlotOrder(Menu *menu, const uint64_t creationOrder[MENU_SLOT_COUNT]);
void menuSaveResult(Menu *menu, bool success);
/* La pulsación nueva llega junto a HELD en el primer cuadro... Rocola usa HELD_LEFT/RIGHT e Historial HELD_UP/DOWN. Al soltar dejamos de mandar HELD. */
void menuStep(Menu *menu, float seconds, uint32_t input);
MenuAction menuTakeAction(Menu *menu);
MenuSnapshot menuSnapshot(const Menu *menu);

#endif

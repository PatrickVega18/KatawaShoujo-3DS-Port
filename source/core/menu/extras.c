#include "extras.h"
#include "menu.h"
#include "content/extras.h"

static const ExtrasAction noAction = {EXTRAS_ACTION_NONE, -1};

void extrasInit(ExtrasState *state)
{
    *state = (ExtrasState){.playingTrack = -1, .shownImage = -1};
}

void extrasSetPlaying(ExtrasState *state, int track)
{
    if (track == -1 || (track >= 0 && extrasContentUnlocked(EXTRAS_JUKEBOX, (unsigned)track)))
        state->playingTrack = track;
}

void extrasCancelTouch(ExtrasState *state)
{
    state->touchTarget = 0;
    state->touchInside = false;
}

static unsigned itemCount(ExtrasSection section)
{
    return section == EXTRAS_HUB ? EXTRAS_HUB_ITEMS : extrasContentCount(section);
}

static void selectItem(ExtrasState *state, unsigned index)
{
    state->selected = index;
    if (state->section == EXTRAS_HUB) return;
    state->selection[(unsigned)state->section - 1] = index;
    if (state->section == EXTRAS_JUKEBOX) {
        if (index < state->firstVisible) state->firstVisible = index;
        else if (index >= state->firstVisible + EXTRAS_JUKEBOX_VISIBLE)
            state->firstVisible = index - EXTRAS_JUKEBOX_VISIBLE + 1;
    } else {
        const unsigned size = state->section == EXTRAS_CREDITS ? EXTRAS_CREDITS_PAGE_SIZE : EXTRAS_GRID_SIZE;
        state->firstVisible = index - index % size;
    }
}

static void openSection(ExtrasState *state, unsigned shortcut)
{
    state->section = (ExtrasSection)(shortcut + 1);
    state->firstVisible = 0;
    state->focus = EXTRAS_FOCUS_TRACKS;
    state->previewing = false;
    state->volumeRepeatDirection = 0;
    const unsigned saved = state->selection[shortcut];
    selectItem(state, saved < itemCount(state->section) ? saved : 0);
}

static ExtrasAction back(ExtrasState *state)
{
    if (state->section == EXTRAS_HUB) return (ExtrasAction){EXTRAS_ACTION_CLOSE, -1};
    if (state->previewing) {
        state->previewing = false;
        return noAction;
    }
    state->selected = (unsigned)state->section - 1;
    state->section = EXTRAS_HUB;
    state->firstVisible = 0;
    state->focus = EXTRAS_FOCUS_TRACKS;
    return noAction;
}

static ExtrasAction shortcut(ExtrasState *state, unsigned index)
{
    if (index == EXTRAS_HUB_ITEMS - 1) return (ExtrasAction){EXTRAS_ACTION_CLOSE, -1};
    openSection(state, index);
    return noAction;
}

static ExtrasAction activate(ExtrasState *state)
{
    if (state->section == EXTRAS_HUB) return shortcut(state, state->selected);
    if (state->section == EXTRAS_JUKEBOX) {
        if (state->focus == EXTRAS_FOCUS_BACK) return back(state);
        if (state->focus == EXTRAS_FOCUS_STOP) return (ExtrasAction){EXTRAS_ACTION_STOP_MUSIC, -1};
        if (state->focus == EXTRAS_FOCUS_TRACKS && extrasContentUnlocked(state->section, state->selected))
            return (ExtrasAction){EXTRAS_ACTION_PLAY_MUSIC, (int)state->selected};
    } else if (extrasContentUnlocked(state->section, state->selected)) {
        if (state->section == EXTRAS_GALLERY) {
            state->shownImage = (int)state->selected;
            state->previewing = true;
        } else if (state->section == EXTRAS_CINEMA) {
            if (state->previewing) return (ExtrasAction){EXTRAS_ACTION_PLAY_VIDEO, (int)state->selected};
            state->previewing = true;
        }
    }
    return noAction;
}

static void jukeboxMove(ExtrasState *state, int delta, unsigned count)
{
    if (state->focus == EXTRAS_FOCUS_TRACKS) {
        if (delta < 0 && state->selected == 0) state->focus = EXTRAS_FOCUS_BACK;
        else if (delta > 0 && state->selected + 1 >= count) state->focus = EXTRAS_FOCUS_VOLUME;
        else selectItem(state, (unsigned)((int)state->selected + delta));
    } else {
        const int next = (int)state->focus + delta;
        state->focus = next < EXTRAS_FOCUS_VOLUME || next > EXTRAS_FOCUS_BACK ?
                       EXTRAS_FOCUS_TRACKS : (ExtrasFocus)next;
    }
}

ExtrasAction extrasInput(ExtrasState *state, uint32_t inputEdges)
{
    if (inputEdges) extrasCancelTouch(state);
    if (inputEdges & (MENU_INPUT_B | MENU_INPUT_START)) return back(state);
    if (state->section == EXTRAS_JUKEBOX && (inputEdges & MENU_INPUT_X))
        return (ExtrasAction){EXTRAS_ACTION_STOP_MUSIC, -1};
    const unsigned count = itemCount(state->section);
    if (!count) return noAction;
    const int vertical = !!(inputEdges & MENU_INPUT_DOWN) - !!(inputEdges & MENU_INPUT_UP);
    const int horizontal = !!(inputEdges & MENU_INPUT_RIGHT) - !!(inputEdges & MENU_INPUT_LEFT);
    if (state->previewing) return inputEdges & MENU_INPUT_A ? activate(state) : noAction;
    if (state->section == EXTRAS_JUKEBOX) {
        const int jump = !!(inputEdges & MENU_INPUT_R) - !!(inputEdges & MENU_INPUT_L);
        if (jump) {
            const int index = (int)state->selected + jump * (int)EXTRAS_JUKEBOX_VISIBLE;
            state->focus = EXTRAS_FOCUS_TRACKS;
            selectItem(state, index < 0 ? 0 : (unsigned)index >= count ? count - 1 : (unsigned)index);
        } else if (vertical) jukeboxMove(state, vertical, count);
        else if (inputEdges & MENU_INPUT_A) return activate(state);
        return noAction;
    }
    if (state->section == EXTRAS_CREDITS) {
        const int delta = vertical ? vertical : horizontal;
        const unsigned first = state->firstVisible;
        if (delta < 0 && first >= EXTRAS_CREDITS_PAGE_SIZE) selectItem(state, first - EXTRAS_CREDITS_PAGE_SIZE);
        else if (delta > 0 && first + EXTRAS_CREDITS_PAGE_SIZE < count) selectItem(state, first + EXTRAS_CREDITS_PAGE_SIZE);
        return noAction;
    }
    const int delta = state->section == EXTRAS_HUB ? (horizontal ? horizontal : vertical) :
                      vertical * (int)EXTRAS_GRID_COLUMNS + horizontal;
    if (delta) {
        const int index = ((int)state->selected + delta) % (int)count;
        selectItem(state, (unsigned)(index < 0 ? index + (int)count : index));
    } else if (inputEdges & MENU_INPUT_A) return activate(state);
    return noAction;
}

static unsigned touchTarget(unsigned x, unsigned y)
{
    for (unsigned i = 0; i < EXTRAS_HUB_ITEMS; ++i) {
        const unsigned left = EXTRAS_HUB_ITEM_X(i), top = EXTRAS_HUB_ITEM_Y(i);
        if (x >= left && x - left < EXTRAS_HUB_WIDTH && y >= top && y - top < EXTRAS_HUB_HEIGHT) return i + 1;
    }
    return 0;
}

ExtrasAction extrasTouch(ExtrasState *state, bool touching, bool pressed, unsigned x, unsigned y)
{
    if (!touching) {
        /* Al soltar ya no tenemos una posición útil... nos quedamos con la última del lápiz. */
        const unsigned target = state->touchInside && state->touchSection == state->section ? state->touchTarget : 0;
        extrasCancelTouch(state);
        return target ? shortcut(state, target - 1) : noAction;
    }
    if (pressed) {
        extrasCancelTouch(state);
        state->touchSection = state->section;
        state->touchTarget = touchTarget(x, y);
    }
    state->touchInside = state->touchSection == state->section && state->touchTarget && state->touchTarget == touchTarget(x, y);
    return noAction;
}

ExtrasSnapshot extrasSnapshot(const ExtrasState *state)
{
    const int image = state->shownImage;
    return (ExtrasSnapshot){state->section, state->selected, state->firstVisible, itemCount(state->section),
                            state->playingTrack,
                            image >= 0 && extrasContentUnlocked(EXTRAS_GALLERY, (unsigned)image) ? image : -1,
                            state->focus, state->previewing, state->touchInside ? state->touchTarget : 0};
}

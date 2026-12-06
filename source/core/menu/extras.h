#ifndef KS_CORE_EXTRAS_H
#define KS_CORE_EXTRAS_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { EXTRAS_HUB, EXTRAS_JUKEBOX, EXTRAS_GALLERY, EXTRAS_CREDITS, EXTRAS_CINEMA } ExtrasSection;
typedef enum { EXTRAS_FOCUS_TRACKS, EXTRAS_FOCUS_VOLUME, EXTRAS_FOCUS_STOP, EXTRAS_FOCUS_BACK } ExtrasFocus;

#define EXTRAS_HUB_ITEMS 5u
/* Puedes tocar la imagen o su rótulo... comparten el área y dejamos libre el HUD de arriba. */
#define EXTRAS_HUB_WIDTH 84u
#define EXTRAS_HUB_HEIGHT 80u
#define EXTRAS_HUB_ICON_SIZE 56u
#define EXTRAS_HUB_ITEM_X(i) ((i) < 3u ? 20u + (i) * 98u : 69u + ((i) - 3u) * 98u)
#define EXTRAS_HUB_ITEM_Y(i) ((i) < 3u ? 60u : 142u)
#define EXTRAS_JUKEBOX_VISIBLE 7u
#define EXTRAS_CREDITS_PAGE_SIZE 7u
#define EXTRAS_GRID_COLUMNS 3u
#define EXTRAS_GRID_ROWS 2u
#define EXTRAS_GRID_SIZE (EXTRAS_GRID_COLUMNS * EXTRAS_GRID_ROWS)
#define EXTRAS_GRID_X 66u
#define EXTRAS_GRID_Y 48u
#define EXTRAS_GRID_WIDTH 84u
#define EXTRAS_GRID_HEIGHT 60u
#define EXTRAS_GRID_STEP_X 92u
#define EXTRAS_GRID_STEP_Y 68u

typedef struct {
    ExtrasSection section;
    unsigned selected, firstVisible;
    int playingTrack, shownImage;
    ExtrasFocus focus;
    bool previewing;
    unsigned selection[4];
    ExtrasSection touchSection;
    unsigned touchTarget;
    bool touchInside;
    int volumeRepeatDirection;
    float volumeRepeatRemaining;
} ExtrasState;

typedef struct {
    ExtrasSection section;
    unsigned selected, firstVisible, itemCount;
    int playingTrack, shownImage;
    ExtrasFocus focus;
    bool previewing;
    unsigned touchPressedTarget;
} ExtrasSnapshot;

typedef enum {
    EXTRAS_ACTION_NONE, EXTRAS_ACTION_CLOSE, EXTRAS_ACTION_PLAY_MUSIC, EXTRAS_ACTION_STOP_MUSIC,
    EXTRAS_ACTION_PLAY_VIDEO, EXTRAS_ACTION_VOLUME
} ExtrasActionType;

typedef struct {
    ExtrasActionType type;
    int index;
} ExtrasAction;

void extrasInit(ExtrasState *state);
void extrasSetPlaying(ExtrasState *state, int track);
void extrasCancelTouch(ExtrasState *state);
ExtrasAction extrasInput(ExtrasState *state, uint32_t inputEdges);
ExtrasAction extrasTouch(ExtrasState *state, bool touching, bool pressed, unsigned x, unsigned y);
ExtrasSnapshot extrasSnapshot(const ExtrasState *state);

#endif

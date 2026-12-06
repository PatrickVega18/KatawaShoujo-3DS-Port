#ifndef KS_FAST_VIDEO_H
#define KS_FAST_VIDEO_H

#include <stdint.h>

typedef enum { VIDEO_FINISHED, VIDEO_SKIPPED, VIDEO_ERROR, VIDEO_EXIT } VideoResult;
enum { VIDEO_IO, VIDEO_DECODE, VIDEO_Y2R, VIDEO_COPY, VIDEO_PHASES };
typedef struct { uint64_t total, maximum; unsigned count; } VideoTiming;
typedef struct {
    unsigned decoded, presented, dropped, fpsTenths;
    uint64_t durationTicks, endedTick;
    unsigned heapBytes, heapPeakBytes, heapCapacity;
    VideoTiming phases[VIDEO_PHASES];
} VideoStats;

VideoResult videoPlayIntro(const char *path);
VideoResult videoPlayWhite(const char *path);
const char *videoLastError(void);
const VideoStats *videoStats(void);


#endif

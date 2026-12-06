#ifndef KS_FRAME_SCHEDULE_H
#define KS_FRAME_SCHEDULE_H

#include <stdbool.h>
#include <stdint.h>

enum { VIDEO_MAX_CONSECUTIVE_DROPS = 2 };

typedef struct {
    unsigned consecutiveDrops;
} FrameSchedule;

static inline uint64_t frameScheduleDeadline(uint64_t start, uint64_t index, uint64_t frameTicks)
{
    if (frameTicks && index > (UINT64_MAX - start) / frameTicks)
        return UINT64_MAX;
    return start + index * frameTicks;
}

// Si vamos tarde saltamos hasta dos cuadros... tampoco me dejes mirando una foto XD.
static inline bool frameScheduleShouldPresent(FrameSchedule *schedule, uint64_t now,
                                               uint64_t deadline, uint64_t frameTicks)
{
    
    const bool late = frameTicks && now >= deadline && now - deadline >= frameTicks;
    if (!late || schedule->consecutiveDrops >= VIDEO_MAX_CONSECUTIVE_DROPS) {
        schedule->consecutiveDrops = 0;
        return true;
    }
    ++schedule->consecutiveDrops;
    return false;
}

static inline uint64_t frameScheduleQueueTime(uint64_t start, uint64_t index,
                                             uint64_t frameTicks, uint64_t refreshTicks)
{
    const uint64_t deadline = frameScheduleDeadline(start, index, frameTicks);
    return deadline > refreshTicks ? deadline - refreshTicks : 0;
}

#endif

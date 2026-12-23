/* ow_frame_timer.h - how long a frame lasts.
 *
 * The original draws 30 frames a second and no more (0x5299C8). At the end of each it waits until
 * a million, divided by the microseconds since the frame has begun, is not above that any more
 * (0x47AB22). The next update goes on by the time from the end of the frame before to the end of
 * this one (0x4CC38C). */
#ifndef OW_FRAME_TIMER_H
#define OW_FRAME_TIMER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_FRAMES_A_SECOND 30u
#define OW_FRAME_US        (1000000u / (OW_FRAMES_A_SECOND + 1u) + 1u) /* 32,259: the least that a frame lasts */

/* All of it in microseconds, of any clock that only goes on */
typedef struct ow_frame_timer {
    uint64_t began, ended;
    int      runs;
} ow_frame_timer;

static inline void ow_frame_begin(ow_frame_timer *t, uint64_t now)
{
    if (!t->runs) t->ended = now;
    t->runs  = 1;
    t->began = now;
}

/* How long this one has to wait yet */
static inline uint32_t ow_frame_left(const ow_frame_timer *t, uint64_t now)
{
    const uint64_t gone = now > t->began ? now - t->began : 0u;
    return gone < OW_FRAME_US ? (uint32_t)(OW_FRAME_US - gone) : 0u;
}

/* It is over. Returns by how much the next update goes on. */
static inline uint32_t ow_frame_end(ow_frame_timer *t, uint64_t now)
{
    const uint64_t gone = now > t->ended ? now - t->ended : 0u;
    t->ended = now;
    return gone < 200000u ? (uint32_t)gone : 200000u; /* after a long halt he does not go on by all of it */
}

#ifdef __cplusplus
}
#endif

#endif /* OW_FRAME_TIMER_H */

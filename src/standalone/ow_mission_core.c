/* OpenOutwars Stage 4: Pure-C11 Mission Simulation Tick & Trigger Core
 * (0x433F70 / 0x485B98 / 0x4843FC).
 */
#include "standalone/ow_mission_core.h"

#include <stddef.h>

void ow_mission_timer_reset(ow_mission_timer_state *ts)
{
    if (ts == NULL) return;
    ts->accum_us     = 0u;
    ts->elapsed_secs = 0;
}

int ow_mission_timer_advance(ow_mission_timer_state *ts,
                             uint64_t advance_us,
                             int clamp_load_spike,
                             int32_t *out_mins,
                             int32_t *out_secs)
{
    uint64_t step_us = advance_us;
    int32_t new_secs;

    if (out_mins != NULL) *out_mins = 0;
    if (out_secs != NULL) *out_secs = 0;
    if (ts == NULL) return 0;

    /* Clamp one-off mission-load frame hitches (> 50ms) to 50ms (3 ticks @ 60Hz)
     * so the 1-second mission timer stays aligned with retail timeGetTime(). */
    if (clamp_load_spike && step_us > 50000u) {
        step_us = 50000u;
    }

    ts->accum_us += step_us;
    {
        uint64_t s64 = ts->accum_us / 1000000u;
        new_secs = (s64 > 2147483647u) ? 2147483647 : (int32_t)s64;
    }

    if (new_secs > ts->elapsed_secs) {
        ts->elapsed_secs = new_secs;
        if (out_mins != NULL) *out_mins = new_secs / 60;
        if (out_secs != NULL) *out_secs = new_secs % 60;
        return 1;
    }
    return 0;
}

/* Exact 0x485B98 ranged helper (mission.c:1703-1712) */
static int32_t mission_ev_test_ranged(int32_t trig_v, int32_t event_v)
{
    if (event_v >= 1 && event_v <= 3) {
        if (trig_v < event_v) {
            return 2;
        }
        return (trig_v == event_v) ? 1 : 0;
    }
    return (trig_v == event_v) ? 1 : 0;
}

/* Exact 0x485B98 ow_trigger_match (mission.c:1714-1763) */
int32_t ow_mission_trigger_match(const ow_mission_trig_pkt *trig,
                                 const ow_mission_trig_pkt *ev)
{
    int32_t ta, tb, tc, td, ea, eb, ec, ed;

    if (trig == NULL || ev == NULL) return 0;
    if (trig->kind != ev->kind) return 0;
    if (trig->kind > 6u) return 1;

    ta = trig->a; tb = trig->b; tc = trig->c; td = trig->d;
    ea = ev->a;   eb = ev->b;   ec = ev->c;   ed = ev->d;

    switch (trig->kind) {
    case 0u:
        if (ea != ta) return 0;
        return mission_ev_test_ranged(tb, eb);

    case 1u:
        if (ea != ta || ec != tc || ed != td) return 0;
        return mission_ev_test_ranged(tb, eb);

    case 2u:
        if (ea != ta) return 0;
        return mission_ev_test_ranged(tc, ec);

    case 3u:
        return (ea == ta && eb == tb) ? 1 : 0;

    case 4u:
        if (ea != ta) return 0;
        if (tc > ec && tb == 9)  return 1;
        if (tc < ec && tb == 10) return 1;
        return (ec == tc && tb == 8) ? 1 : 0;

    case 5u:
        if (td == 1) return 0;
        if (tc == 1) return (ec == tc) ? 1 : 0;
        {
            int64_t trig_s = (int64_t)tb + 60 * (int64_t)ta;
            int64_t ev_s   = (int64_t)eb + 60 * (int64_t)ea;
            if (trig_s > ev_s) return 0;
            return (ea <= ta) ? 1 : 0;
        }

    default: /* 6: percentage roll */
        return (ea <= ta) ? 1 : 0;
    }
}

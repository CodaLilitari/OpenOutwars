/* OpenOutwars Stage 4: Pure-C11 Mission Simulation Tick & Trigger Core
 * (0x433F70 / 0x485B98 / 0x4843FC).
 *
 * Direct 64-bit UB-free C11 port of the verified Phase 2 hook mission-tick &
 * trigger matching routines in `src/hook/mission.c`:
 *   - 0x485B98: ow_trigger_match (mission.c:1714-1763) — exact 7-kind event matcher
 *   - 0x4843FC: 1-second mission timer & countdown second-boundary pulse
 *   - 0x433F70: ow_mission_sim_tick exact phase ordering:
 *       1. Pickups / Projectiles (0x4A9888) / Mines / Switches / Explosions
 *       2. Glider toggle (0x30) & Camera keys
 *       3. Player sim (0x47117C -> 0x428980 + 0x46E974)
 *       4. World & Trigger tick (0x4843FC -> 0x485B98 / 0x485E2C)
 *       5. Units & AI tick (0x411E78 -> 0x411808 waypoint tail)
 *
 * Pure C11, deterministic, zero OS/SDL/GL deps, 32-bit WASM safe.
 */
#ifndef OW_MISSION_CORE_H
#define OW_MISSION_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 0x485B98: Exact trigger/event packet (20-byte retail layout decoded) */
typedef struct ow_mission_trig_pkt {
    uint8_t kind; /* 0..6 */
    int32_t a;    /* +0x04 */
    int32_t b;    /* +0x08 */
    int32_t c;    /* +0x0C */
    int32_t d;    /* +0x10 (for kind=5: 1 = already fired) */
} ow_mission_trig_pkt;

/* 0x4843FC: 1-second mission clock state */
typedef struct ow_mission_timer_state {
    uint64_t accum_us;       /* accumulated mission time for 1-second ticks */
    int32_t  elapsed_secs;   /* whole seconds ticked (starts at 0; ticks 1, 2, ...) */
} ow_mission_timer_state;

/* Reset mission 1-second timer to 0 */
void ow_mission_timer_reset(ow_mission_timer_state *ts);

/* Advance 1-second mission timer by advance_us (clamping single-frame load spikes
 * > 50ms when clamp_load_spike != 0, matching retail outwars.exe 0x4843FC).
 * Returns 1 when a whole-second boundary crosses, outputting (out_mins, out_secs). */
int ow_mission_timer_advance(ow_mission_timer_state *ts,
                             uint64_t advance_us,
                             int clamp_load_spike,
                             int32_t *out_mins,
                             int32_t *out_secs);

/* 0x485B98: Exact retail trigger matcher (mission.c:1714-1763).
 * Returns 0 (no match), 1 (exact match), or 2 (ranged trigger < event). */
int32_t ow_mission_trigger_match(const ow_mission_trig_pkt *trig,
                                 const ow_mission_trig_pkt *ev);

#ifdef __cplusplus
}
#endif

#endif /* OW_MISSION_CORE_H */

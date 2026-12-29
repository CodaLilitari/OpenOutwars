#ifndef OW_SCRIPT_FX_H
#define OW_SCRIPT_FX_H

/* OpenOutwars: what a mission's script sets going besides orders and texts,
 * the nineteen effects of its action "play animation" (jump table 0x484EA8).
 *
 *   - 0x484F30 action_run, kind 0        ow_script_effect
 *   - 0x4843FC triggers_update           ow_script_fx_step (the timed ones)
 *   - 0x43852C lightning_bolt_spawn, 0x4385C4 lightning_sweep
 *   - 0x486F60 comet_spawn
 *
 * They run after the players' update and before the squads', and most of their
 * draws come from the generator that the squads share. */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ow_sim;

/* A bolt of lightning, or one of the arcs that close a force field: 17 points
 * between two places, all but the ends jumping about (0x4385C4). */
#define OW_SCRIPT_BOLTS        4
#define OW_SCRIPT_BOLT_POINTS 17
typedef struct ow_script_bolt {
    int32_t active;
    int32_t ticks;     /* 0xA03BC0: what is left of its two seconds */
    int32_t width;     /* +0xD6 */
    int32_t from[3], to[3];
    int32_t points[OW_SCRIPT_BOLT_POINTS][3];
} ow_script_bolt;

typedef struct ow_script_fx {
    int32_t nuke;      /* 0xA03910: how long ago it went off, 0 for not at all */
    int32_t nuke_pos[3], nuke_level; /* its light: where he was, and how strong (0x4E723C) */
    int32_t nuke_lamp; /* 0xA03914: which one that is (ow_effects.h) and one more, or 0 */
    int32_t bombs;     /* 0xA039AC, the same */
    int32_t lightning; /* 0xA039B0 */
    int32_t fields;    /* 0xA039B4 */
    int32_t comets;    /* 0xA0390C: how long they still come. The last tick never ends. */
    int32_t wait;      /* 0xA03BBC: until the next bolt */
    int32_t next;      /* 0xA04090: which one it will be */
    ow_script_bolt bolts[OW_SCRIPT_BOLTS];
    int32_t left;      /* -1 when a blast of this update could be heard: that stays on the stack for
                          the first marine who flies (ow_marine.h) */
} ow_script_fx;

/* An action's effect, 0 to 18. */
void ow_script_effect(struct ow_sim *sim, int32_t effect);

/* One update of those that take their time. */
void ow_script_fx_step(struct ow_sim *sim);

#ifdef __cplusplus
}
#endif

#endif /* OW_SCRIPT_FX_H */

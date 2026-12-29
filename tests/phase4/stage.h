/* stage.h - a small level (small_level.h) with the player in it, and a count
 * of the sounds that are heard there. Include ow_test.h first. */
#ifndef OW_TEST_STAGE_H
#define OW_TEST_STAGE_H

#include "small_level.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_sim.h"

#include <stdlib.h>

typedef struct stage {
    small_level     level;
    ow_dpc_scene    scene;
    ow_mis_mission *mis;
    ow_sim         *sim;
    int             sounds[256]; /* how often each was heard, */
    int32_t         at[256][3];  /* and where the last time, */
    int32_t         who[256];    /* of whom; */
    int             ended[256];  /* and how often it was ended; */
    int32_t         said[32];    /* what the voices have said, the oldest first, */
    int             sayings;     /* and how much that was */
} stage;

/* An empty stage */
static inline stage *stage_bare(void)
{
    stage *s = (stage *)calloc(1u, sizeof *s);
    small_check(s != NULL, "no memory");
    s->mis = (ow_mis_mission *)calloc(1u, sizeof *s->mis);
    s->sim = (ow_sim *)calloc(1u, sizeof *s->sim);
    small_check(s->mis != NULL && s->sim != NULL, "no memory");
    small_begin(&s->level);
    return s;
}

/* The same with a floor, whose top is at 0 */
static inline stage *stage_new(void)
{
    const small_box floor_box = {-4000, 4000, -4000, 8000, -400, 0};
    stage *s = stage_bare();
    small_hang(&s->level, SMALL_THINGS, small_solid(&s->level, 0u, floor_box));
    return s;
}

static inline void stage_open(stage *s, int32_t x, int32_t y, int32_t z)
{
    small_mission(s->mis, x, y, z);
    small_load(&s->level, &s->scene);
    ow_sim_init(s->sim);
    OW_ASSERT_EQ_INT(ow_sim_load(s->sim, "stage", s->mis, &s->scene, NULL, 5u), 0);
}

static inline void stage_free(stage *s)
{
    ow_sim_destroy(s->sim);
    free(s->sim);
    free(s->mis);
    free(s);
}

/* An update with these keys, and with the mouse that far to the right and towards him */
static inline void stage_look(stage *s, uint64_t actions, int32_t right, int32_t down)
{
    ow_sim_audio_event heard[OW_SIM_MAX_AUDIO_EVENTS];
    ow_sim_input in;
    uint32_t n, i;
    memset(&in, 0, sizeof in);
    in.actions  = actions;
    in.mouse_dx = right;
    in.mouse_dy = down;
    ow_sim_set_input(s->sim, &in);
    ow_sim_step(s->sim, 33u);
    n = ow_sim_drain_audio_events(s->sim, heard, OW_SIM_MAX_AUDIO_EVENTS);
    for (i = 0u; i < n; i++) {
        const int32_t id = heard[i].sfx_id;
        if (heard[i].voice != 0u && heard[i].op == OW_SOUND_BEGINS && s->sayings < 32) s->said[s->sayings++] = id;
        if (heard[i].voice != 0u || id < 0 || id > 255) continue;
        if (heard[i].op != OW_SOUND_BEGINS) {
            s->ended[id] += heard[i].op == OW_SOUND_ENDS;
            continue;
        }
        s->sounds[id]++;
        s->who[id] = heard[i].who;
        memcpy(s->at[id], heard[i].pos, sizeof heard[i].pos);
    }
}

static inline void stage_step(stage *s, uint64_t actions) { stage_look(s, actions, 0, 0); }

static inline void stage_run(stage *s, int updates, uint64_t actions)
{
    while (updates-- > 0) stage_step(s, actions);
}

/* A shot that nobody owns, from there along those angles */
static inline const ow_sim_projectile *shoot(stage *s, int weapon, int32_t x, int32_t y, int32_t z, int pitch, int yaw)
{
    ow_combat_shot shot;
    int at;
    memset(&shot, 0, sizeof shot);
    shot.weapon = weapon;
    shot.owner_unit = shot.owner_player_slot = -1;
    shot.from[0] = x;
    shot.from[1] = y;
    shot.from[2] = z;
    shot.ang[0] = (int16_t)pitch;
    shot.ang[2] = (int16_t)yaw;
    at = ow_combat_launch(s->sim, &shot);
    small_check(at >= 0, "no place for a shot");
    return &s->sim->projectiles[at];
}

/* The picture that a switch shows now */
static inline int picture(const stage *s, uint32_t node) { return s->sim->dpc.raw_data[node + 7u]; }

static inline int told(const stage *s, const char *text)
{
    uint32_t i;
    int n = 0;
    for (i = 0u; i < s->sim->text_log_count; i++) n += strcmp(s->sim->text_log[i], text) == 0;
    return n;
}

#endif /* OW_TEST_STAGE_H */

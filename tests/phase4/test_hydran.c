/* Synthetic tests for the Hydran body and behavior stack (ow_hydran.c), as
 * decoded from outwars.exe (docs/reverse-engineering.md, "Hydran brain and
 * body"). No game files needed. The expected values follow the decoded
 * routines; parity with the original is measured by the trace replays. */
#include "standalone/ow_hydran.h"
#include "standalone/ow_game.h"
#include "standalone/ow_trace_replay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        if (cond) {                                                          \
            g_pass++;                                                        \
        } else {                                                             \
            fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
            g_fail++;                                                        \
        }                                                                    \
    } while (0)

/* approach_i32 divides by the frame scale; at 20 a step is diff*rate/100. */
#define SCALE 20

typedef ow_hy_actor actor;

static void actor_init(actor *a)
{
    memset(a, 0, sizeof *a);
    ow_hy_body_reset(&a->body);
    ow_hy_bind_body(a);     /* hydran_bind_body (0x447E9C) */
    ow_hy_brain_reset(&a->brain);
    ow_hy_ground_behaviors(&a->brain, 1020);
    a->has_model = 1;
    a->height = 4;          /* laborer_setup */
    a->speed = 6;
}

/* A synthetic ground: one answer for every query, and what was asked. */
typedef struct floor_ctx {
    ow_hy_ground answer;
    int32_t asked[3];
    int32_t asked_down;
    int calls;
} floor_ctx;

static void floor_fn(void *user, const int32_t pos[3], int32_t up, int32_t down,
                     ow_hy_ground *out)
{
    floor_ctx *f = (floor_ctx *)user;
    (void)up;
    f->asked[0] = pos[0];
    f->asked[1] = pos[1];
    f->asked[2] = pos[2];
    f->asked_down = down;
    f->calls++;
    *out = f->answer;
}

static void level_floor(floor_ctx *f, int32_t z)
{
    memset(f, 0, sizeof *f);
    f->answer.z = z;
    f->answer.n[2] = -0x1000;
    f->answer.heightfield = 1;
}

static ow_hy_entry entry(int32_t vy, int32_t turn_rate, int32_t rate,
                         int16_t yaw, int32_t duration)
{
    ow_hy_entry e;
    memset(&e, 0, sizeof e);
    e.vel[1] = vy;
    e.turn_rate = turn_rate;
    e.rate = rate;
    e.ang[2] = yaw;
    e.duration = duration;
    return e;
}

static void test_body(void)
{
    actor a;
    actor_init(&a);
    CHECK(a.body.neg_normal[2] == -0x1000 && a.body.rate == 0 && a.body.vel[1] == 0,
          "body_reset: -0x1000 at +0x64, the rest zero");

    a.pos[0] = 1000; a.pos[1] = 2000; a.pos[2] = 300;
    a.body.vel[1] = 100;
    ow_hy_body_tick(&a.body);
    CHECK(a.body.prev_pos[0] == 1000 && a.body.prev_pos[1] == 2000 &&
          a.body.prev_pos[2] == 300, "body_tick saves the position first");
    CHECK(a.pos[0] == 1000 && a.pos[1] == 2100 && a.pos[2] == 300,
          "level angles: the local velocity moves along +y");

    a.body.ang_vel[2] = 1024; /* a quarter turn of yaw */
    ow_hy_body_tick(&a.body);
    CHECK(a.ang[2] == 1024 && a.body.prev_ang[2] == 0,
          "body_tick adds the angular velocity and keeps the old angles");
    CHECK((a.body.world_vel[0] == 100 || a.body.world_vel[0] == -100) &&
          a.body.world_vel[1] == 0 && a.body.world_vel[2] == 0,
          "after a quarter turn the velocity runs along x");

    a.ang[2] = 0x7FFF;
    a.body.ang_vel[2] = 1;
    a.body.vel[1] = 0;
    ow_hy_body_tick(&a.body);
    CHECK(a.ang[2] == (int16_t)-0x8000, "the angle add wraps in 16 bits");
}

static void test_push_order(void)
{
    actor a;
    ow_hy_entry e = entry(0, 0, 0, 0, 0);
    actor_init(&a);

    ow_hy_behavior_push(&a.brain, 1, 50, 0, &e);
    ow_hy_behavior_push(&a.brain, 2, 100, 0, &e);
    ow_hy_behavior_push(&a.brain, 3, 75, 0, &e);
    ow_hy_behavior_push(&a.brain, 4, 100, 7, &e);
    CHECK(a.brain.count == 4, "four behaviors pushed");
    CHECK(a.brain.state[0] == 2 && a.brain.state[1] == 4 &&
          a.brain.state[2] == 3 && a.brain.state[3] == 1,
          "descending priority, a new one after equal ones");
    CHECK(a.brain.tag[1] == 7 && a.brain.priority[2] == 75, "tags and priorities move with them");

    ow_hy_behavior_push(&a.brain, 3, 75, 0, &e);
    CHECK(a.brain.count == 4, "the same state, priority and tag again: nothing");

    ow_hy_behavior_push(&a.brain, 5, 60, 0, &e);
    CHECK(a.brain.count == 5 && a.brain.state[3] == 5 && a.brain.state[4] == 1,
          "the fifth goes in its place");

    e.vel[1] = 99;
    ow_hy_behavior_push(&a.brain, 6, 80, 0, &e);
    CHECK(a.brain.count == 5 && a.brain.state[2] == 6 && a.brain.entry[2].vel[1] == 99 &&
          a.brain.state[3] == 5 && a.brain.state[4] == 1,
          "full: overwrites the entry at its place without shifting");
    ow_hy_behavior_push(&a.brain, 7, 10, 0, &e);
    CHECK(a.brain.count == 5 && a.brain.state[4] == 1, "full: a lower priority is dropped");

    a.brain.priority[0] = 130;
    a.brain.priority[1] = 120;
    ow_hy_behavior_clear_below_120(&a.brain);
    CHECK(a.brain.count == 2 && a.brain.state[0] == 2 && a.brain.state[1] == 4 &&
          a.brain.state[2] == -1 && a.brain.priority[4] == -1,
          "0x41792C keeps priorities of 120 and up");
}

static void test_drive_and_pop(void)
{
    actor a;
    ow_hy_entry drive = entry(64, 0, 100, 0, 3);
    ow_hy_entry stop = entry(0, 0, 100, 0, 2);
    int32_t y0;
    int ticks = 0;
    actor_init(&a);
    ow_hy_behavior_push(&a.brain, 0, 100, 0, &drive);
    ow_hy_behavior_push(&a.brain, 1, 90, 0, &stop);

    ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
    /* rate: 0 -> 0 + (100*10)/100 = 10; vel: 0 -> 0 + (64*10)/100 = 6 */
    CHECK(a.body.rate == 10 && a.body.vel[1] == 6 && a.pos[1] == 6 &&
          a.brain.entry[0].count == 1, "first tick of drive: exact easing");

    y0 = a.pos[1];
    while (a.brain.count == 2 && ticks < 200) {
        ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
        ticks++;
    }
    CHECK(a.brain.count == 1 && a.brain.state[0] == 1, "drive pops when reached, stop moves up");
    CHECK(a.body.vel[1] == 64 && a.pos[1] > y0, "drive reached its velocity");
    CHECK(a.brain.state[1] == -1 && a.brain.entry[1].vel[1] == 0, "the freed slot is cleared");

    ticks = 0;
    while (a.brain.count == 1 && ticks < 200) {
        ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
        ticks++;
    }
    CHECK(a.brain.count == 0 && a.body.vel[1] == 0, "stop ends at rest");
    y0 = a.pos[1];
    ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
    CHECK(a.pos[1] == y0, "an empty stack still ticks the body, at rest");
}

static void test_turns(void)
{
    actor a;
    ow_hy_entry left = entry(0, 40, 0, 100, 0);
    ow_hy_entry right = entry(0, 40, 0, -100, 0);
    int ticks = 0, overshoot = 0;
    actor_init(&a);

    ow_hy_behavior_push(&a.brain, 4, 100, 0, &left);
    ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
    /* yaw rate: 0 -> (40*6)/100 = 2, left (positive) */
    CHECK(a.body.ang_vel[2] == 2 && a.ang[2] == 2, "turn: the short way to +100 is left");
    while (a.brain.count == 1 && ticks < 500) {
        ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
        if (a.ang[2] > 100)
            overshoot = 1;
        ticks++;
    }
    CHECK(a.brain.count == 0 && a.ang[2] == 100 && !overshoot, "turn lands on the yaw without passing it");
    CHECK(a.body.ang_vel[2] == 0, "and stops turning");

    a.ang[2] = 0;
    ow_hy_behavior_push(&a.brain, 4, 100, 0, &right);
    ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
    CHECK(a.body.ang_vel[2] < 0, "the short way to -100 is right");

    a.ang[2] = 2000;
    a.body.ang_vel[2] = 0;
    left.ang[2] = -2000;
    ow_hy_brain_reset(&a.brain);
    ow_hy_ground_behaviors(&a.brain, 1020);
    ow_hy_behavior_push(&a.brain, 4, 100, 0, &left);
    ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
    CHECK(a.body.ang_vel[2] > 0, "across the wrap the short way from 2000 to -2000 is left");

    a.ang[2] = 0;
    a.body.ang_vel[2] = 0;
    a.body.vel[1] = 50;
    left.ang[2] = 100;
    ow_hy_brain_reset(&a.brain);
    ow_hy_ground_behaviors(&a.brain, 1020);
    a.body.mode = 1;
    ow_hy_behavior_push(&a.brain, 7, 100, 0, &left);
    ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
    /* 50 -> 50 + (-50*60)/100 = 20 */
    CHECK(a.body.vel[1] == 20 && a.body.mode == 0 && a.body.ang_vel[2] > 0,
          "stop_turn: eases to rest at rate 60, clears +0x50, turns the short way");
}

static void test_laborer_table(void)
{
    actor a;
    actor_init(&a);
    CHECK(a.brain.handler[0] == ow_hy_beh_drive && a.brain.anim[0] == 1, "state 0");
    CHECK(a.brain.handler[1] == ow_hy_beh_stop && a.brain.anim[1] == 0, "state 1");
    CHECK(a.brain.handler[9] == ow_hy_beh_stop && a.brain.anim[9] == 0, "state 9 is state 1's");
    CHECK(a.brain.handler[5] == ow_hy_beh_stop_turn_right && a.brain.anim[5] == 3, "state 5");
    CHECK(a.brain.handler[8] == ow_hy_beh_drive_turn && a.brain.anim[8] == 1, "state 8");
    CHECK(a.brain.handler[21] != NULL && a.brain.anim[21] == 1, "state 21, the jolt");
    CHECK(a.brain.handler[10] == NULL && a.brain.count == 0, "unregistered states stay empty");
}

static void test_berzerker_table_and_halt(void)
{
    actor a;
    ow_hy_entry halt = entry(0, 0, 100, 0, 30);
    actor_init(&a);
    ow_hy_brain_reset(&a.brain);
    ow_hy_ground_behaviors(&a.brain, 1150);
    CHECK(a.brain.handler[0] == ow_hy_beh_drive && a.brain.anim[0] == 1 &&
              a.brain.handler[1] == ow_hy_beh_halt && a.brain.anim[1] == 0 &&
              a.brain.handler[7] == ow_hy_beh_stop_turn && a.brain.anim[7] == 1 &&
              a.brain.handler[9] == ow_hy_beh_halt && a.brain.anim[9] == 6,
          "the berzerkers' behaviors as walking_berzerker_setup registers them");
    a.body.vel[1] = 64;
    a.body.ang_vel[2] = 40;
    CHECK(ow_hy_beh_halt(&a.body, &halt, SCALE) == 0 && a.body.rate == 10 && a.body.vel[1] == 58 &&
              a.body.ang_vel[2] == 0 && halt.count == 0,
          "halt eases toward rest at the eased rate and stops turning");
    a.body.vel[1] = 0;
    CHECK(ow_hy_beh_halt(&a.body, &halt, SCALE) == 1, "halt is done once at rest, whatever its duration");
}

static void test_isqrt(void)
{
    CHECK(ow_hy_isqrt(0u) == 0u && ow_hy_isqrt(1u) == 1u && ow_hy_isqrt(99u) == 9u,
          "isqrt: small values");
    CHECK(ow_hy_isqrt(1677721600u) == 40960u, "isqrt: 40960 squared");
    /* above 2^31 the signed compares give up on the top bit, as the original does */
    CHECK(ow_hy_isqrt(0x80000000u) != 46340u, "isqrt: the signed compares change results above 2^31");
}

static void test_move_ground(void)
{
    actor a;
    floor_ctx f;
    int i;

    actor_init(&a);
    level_floor(&f, 0);
    a.pos[2] = 1000;
    ow_hy_move(&a, floor_fn, &f, SCALE);
    CHECK(a.pos[2] == 128 && a.body.ground_z == 0, "above its height (4 * 32) it goes down at once");
    CHECK(a.body.neg_normal[2] == 0x1000 && a.falling == 0 && a.fall_frames == 0,
          "the negated normal is kept, not falling");
    CHECK(f.asked[2] == 1000 && f.asked_down == 0x14, "asks below its own position, 20 tiles down");
    CHECK(a.model.dirty == 1 && a.model.pos[2] == 128, "the model follows");

    a.pos[2] = -500;
    for (i = 0; i < 20; i++)
        ow_hy_move(&a, floor_fn, &f, SCALE);
    CHECK(a.pos[2] == 127, "below its height it rises halfway each tick and stops at 127");

    a.pos[2] = 20000;
    ow_hy_move(&a, floor_fn, &f, SCALE);
    CHECK(a.falling == 1 && a.body.f68 == 1 && a.fall_frames == 1 && a.pos[2] == 20000,
          "high above (at least 128 + 0x2580) it falls; the first ticks drop nothing");
    CHECK(a.body.saved_pos[2] == 20000, "the position is saved when falling");
    for (i = 0; i < 200 && a.falling; i++)
        ow_hy_move(&a, floor_fn, &f, SCALE);
    CHECK(!a.falling && a.pos[2] == 128, "once within reach of the ground it snaps down");

    a.pos[2] = 30000;
    a.fall_frames = 44;
    ow_hy_move(&a, floor_fn, &f, SCALE);
    CHECK(a.fall_frames == 45 && a.fell_long == 1 && a.pos[2] == 30000 - 253,
          "45 frames sets the long-fall flag and drops 45 * 45 / 8");
    ow_hy_move(&a, floor_fn, &f, SCALE);
    CHECK(a.fall_frames == 46 && a.pos[2] == 30000 - 253 - 0x100,
          "from 46 frames the drop is capped at 0x100 a tick");
}

static void test_move_steep_and_modes(void)
{
    actor a;
    floor_ctx f;

    actor_init(&a);
    level_floor(&f, 0);
    f.answer.n[1] = -0xF00;
    f.answer.n[2] = -0x300;     /* above -0x400: too steep on a heightfield */
    a.pos[2] = 500;
    a.fall_frames = 7;
    ow_hy_move(&a, floor_fn, &f, SCALE);
    CHECK(a.falling == 1 && a.fall_frames == 0 && a.body.neg_normal[1] == 0 &&
          a.body.neg_normal[2] == 0x1000, "too steep: treated as level ground");
    CHECK(a.pos[2] == 500, "and it neither snaps down nor drops");

    f.answer.heightfield = 0;
    f.answer.n[2] = -0x500;     /* between -0x60E and -0x400 */
    a.falling = 0;
    ow_hy_move(&a, floor_fn, &f, SCALE);
    CHECK(a.falling == 1, "off a heightfield the limit is -0x60E");

    actor_init(&a);
    level_floor(&f, 0);
    a.body.mode = 1;
    a.pos[2] = 1000;
    a.ang[0] = 300;
    ow_hy_move(&a, floor_fn, &f, SCALE);
    CHECK(a.pos[2] == 1000 && a.ang[0] == 300 && f.asked_down == 0x96,
          "mode 1: no tilt, no height change, 150 tiles down");

    a.body.mode = 2;
    ow_hy_move(&a, floor_fn, &f, SCALE);
    CHECK(a.pos[2] == 1000 && a.ang[0] < 300 && a.ang[0] >= 0,
          "mode 2: tilts toward level, no height change");

    actor_init(&a);
    level_floor(&f, 0);
    a.placed = 1;
    a.pos[2] = 1000;
    a.ang[2] = 77;
    ow_hy_move(&a, floor_fn, &f, SCALE);
    CHECK(f.calls == 0 && a.pos[2] == 1000 && a.model.ang[2] == 77 && a.model.pos[2] == 1000,
          "placed: only the model is updated");

    actor_init(&a);
    a.has_model = 0;
    a.pos[2] = 1000;
    ow_hy_move(&a, floor_fn, &f, SCALE);
    CHECK(a.pos[2] == 1000, "no model: nothing");
}

static void test_move_tilt(void)
{
    actor a;
    floor_ctx f;
    int i;

    actor_init(&a);
    level_floor(&f, 0);
    a.pos[2] = 128;
    a.ang[0] = 400;
    a.ang[1] = -300;
    ow_hy_move(&a, floor_fn, &f, SCALE);
    CHECK(a.model.ang[0] == 400 && a.model.ang[1] == -300,
          "the model gets the angles from before this tick's tilt");
    for (i = 0; i < 300; i++)
        ow_hy_move(&a, floor_fn, &f, SCALE);
    CHECK(a.ang[0] == 0 && a.ang[1] == 0, "on level ground pitch and roll settle at 0");

    /* a slope: the same answer gives the same tilt from either side */
    f.answer.n[0] = 0;
    f.answer.n[1] = -1024;
    f.answer.n[2] = -3966;
    for (i = 0; i < 300; i++)
        ow_hy_move(&a, floor_fn, &f, SCALE);
    {
        int16_t settled0 = a.ang[0], settled1 = a.ang[1];
        ow_hy_move(&a, floor_fn, &f, SCALE);
        CHECK(a.ang[0] == settled0 && a.ang[1] == settled1 && (settled0 != 0 || settled1 != 0),
              "on a slope the tilt settles on a non-zero angle and stays");
    }

    actor_init(&a);
    level_floor(&f, 0);
    a.body.neg_normal[2] = -0x800;   /* the last ground faced down */
    a.pos[0] = 0; a.pos[1] = 0; a.pos[2] = 128;
    ow_hy_move(&a, floor_fn, &f, SCALE);
    CHECK(f.asked[1] == 6 * 32 && f.asked[0] == 0, "after a downward normal it probes speed * 32 ahead");
}

/* +0x154 as each class's setup leaves it, for the classes whose move slot
 * is hydran_move (0x4481A8) or a stub that jumps to it; -1 for the rest. */
static int class_height(int32_t type)
{
    switch (type) {
    case 1000: return 3;  case 1020: return 4;  case 1030: return 5;
    case 1070: return 10; case 1080: return 10; case 1090: return 4;
    case 1110: return 3;  case 1150: return 4;  case 1160: return 4;
    case 1190: return 2;  case 1210: return 6;  case 1230: return 5;
    case 1250: return 3;  case 1260: return 6;
    default:   return -1;
    }
}

static const ow_trace_unit *frame_unit(const ow_trace_frame *fr, int32_t id)
{
    uint32_t k;
    for (k = 0u; k < fr->unit_count; k++) {
        if (fr->units[k].unit_id == id)
            return &fr->units[k];
    }
    return NULL;
}

/* With game data: in the original's traces, a materialized Hydran squad that
 * stands still shows only the ground following in its height. Predict each
 * next tick's height from the recorded one with ow_hy_move on the real level
 * (ow_hy_ground_test) and compare, for the squads whose orders keep them
 * standing, on the ticks they keep their place. */
static void test_traces_ground_following(void)
{
#ifdef OW_TEST_TRACES_DIR
    static const char *names[] = {
        "Anub01_combat_jet", "ANUB03_death", "ANUB05_idle", "Jug01_idle",
        "Mik01_route", "oasis6_idle", "rag02_idle"
    };
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    ow_game_config cfg;
    ow_game *game = NULL;
    size_t n;
    int checked = 0, matched = 0, units = 0, moved = 0;

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("SKIP test_traces_ground_following (OW_TEST_GAME_DIR unset)\n");
        return;
    }
    ow_game_config_defaults(&cfg);
    cfg.game_dir      = game_dir;
    cfg.headless      = 1;
    cfg.offscreen     = 1;
    cfg.enable_audio  = 0;
    cfg.enable_input  = 0;
    cfg.renderer_name = "none";
    if (ow_game_create(&cfg, &game) != 0) {
        CHECK(0, "game created");
        return;
    }
    for (n = 0u; n < sizeof names / sizeof names[0]; n++) {
        char path[1024];
        ow_trace_file tf;
        const ow_sim *sim;
        ow_hy_ground_ctx ctx;
        uint32_t u;
        snprintf(path, sizeof path, "%s/%s.owtr", OW_TEST_TRACES_DIR, names[n]);
        if (ow_trace_load_file(path, &tf) != 0) {
            CHECK(0, "trace loads");
            continue;
        }
        if (ow_game_load_mission(game, tf.mission, NULL, 1u) != 0) {
            CHECK(0, "mission loads");
            ow_trace_file_free(&tf);
            continue;
        }
        sim = ow_game_sim_const(game);
        memset(&ctx, 0, sizeof ctx);
        ctx.scene = &sim->dpc;
        ctx.ramps = &sim->ramps;
        for (u = 0u; u < sim->mission.unit_count; u++) {
            const ow_mis_unit *mu = &sim->mission.units[u];
            int height = class_height(mu->type_id);
            /* the squads whose first order keeps them standing (none, Hold,
             * Freeze, Fire On): a squad with a moving order can start
             * walking on a tick that leaves its x and y as they were */
            uint8_t cmd = (mu->order_count > 0u) ? mu->orders[0].command : 5u;
            uint32_t t;
            int used = 0;
            if (height < 0 || (cmd != 5u && cmd != 6u && cmd != 10u))
                continue;
            for (t = 0u; t + 1u < tf.frame_count && t < 40u; t++) {
                const ow_trace_unit *now = frame_unit(&tf.frames[t], (int32_t)u);
                const ow_trace_unit *next = frame_unit(&tf.frames[t + 1u], (int32_t)u);
                actor a;
                if (now == NULL || next == NULL ||
                    (now->state_flags & 4u) == 0u || (next->state_flags & 4u) == 0u ||
                    now->pos[0] != next->pos[0] || now->pos[1] != next->pos[1])
                    continue;
                actor_init(&a);
                a.height = (int8_t)height;
                a.pos[0] = now->pos[0];
                a.pos[1] = now->pos[1];
                a.pos[2] = now->pos[2];
                a.body.neg_normal[2] = 0x1000;
                ow_hy_move(&a, ow_hy_ground_test, &ctx, SCALE);
                checked++;
                used = 1;
                if (next->pos[2] != now->pos[2])
                    moved++;
                if (a.pos[2] == next->pos[2]) {
                    matched++;
                } else if (checked - matched <= 5) {
                    printf("  %s unit %u (type %d) tick %u: z %d -> original %d, port %d (ground %d)\n",
                           names[n], (unsigned)u, (int)sim->mission.units[u].type_id,
                           (unsigned)t, (int)now->pos[2], (int)next->pos[2],
                           (int)a.pos[2], (int)a.body.ground_z);
                }
            }
            units += used;
        }
        ow_trace_file_free(&tf);
    }
    ow_game_destroy(game);
    printf("  ground following: %d of %d steps of %d standing Hydran squads match (%d of them change height)\n",
           matched, checked, units, moved);
    CHECK(checked > 100 && moved > 100, "the traces have standing Hydran squads whose height changes");
    CHECK(matched == checked, "every step matches the original's height");
#endif
}

/* One controller tick at 0x417DB0 per state using the GOG 1.0 flyer
 * handler table. Test angular wrap and the integrated displacement. */
static void test_flyer_table(void)
{
    static const int32_t expected[8][3] = {
        {28, -59, 10}, {-2, -104, 15}, {2, -103, 19}, {2, -94, 17},
        {28, -59, 8}, {1, -103, 19}, {1, -94, 18}, {28, -59, 8}
    };
    static const int16_t angles[4][3] = {
        {425, -261, 712}, {425, -307, 712}, {425, -275, 705}, {431, -277, 712}
    };
    int state;
    for (state = 13; state <= 20; state++) {
        ow_hy_actor a;
        ow_hy_entry e;
        int idx = state <= 14 ? state - 13 : (state <= 17 ? 2 : 3);
        memset(&a, 0, sizeof a);
        ow_hy_body_reset(&a.body);
        ow_hy_bind_body(&a);
        ow_hy_brain_reset(&a.brain);
        ow_hy_flyer_behaviors(&a.brain);
        a.ang[0] = 420; a.ang[1] = -300; a.ang[2] = 700;
        a.body.vel[0] = 89; a.body.vel[1] = -48; a.body.vel[2] = 26;
        a.body.ang_vel[0] = 5; a.body.ang_vel[1] = -7; a.body.ang_vel[2] = 12;
        a.body.rate = 18;
        ow_hy_entry_clear(&e);
        e.vel[0] = -75; e.vel[1] = 160; e.vel[2] = 60;
        e.ang[0] = 1400; e.ang[1] = 400; e.ang[2] = -900;
        e.turn_rate = 120; e.rate = 45;
        e.count = 2; e.duration = 3;
        ow_hy_behavior_push(&a.brain, state, 105, 50, &e);
        ow_hy_behavior_stack_tick(&a.brain, &a.body, 20);
        CHECK(!memcmp(a.pos, expected[state - 13], sizeof a.pos), "flyer world displacement");
        CHECK(!memcmp(a.ang, angles[idx], sizeof a.ang), "flyer pitch, bank and yaw");
        CHECK(a.brain.count == (state != 14), "only the timed wait completed");
    }
}

int main(void)
{
    test_body();
    test_push_order();
    test_drive_and_pop();
    test_turns();
    test_laborer_table();
    test_flyer_table();
    test_berzerker_table_and_halt();
    test_isqrt();
    test_move_ground();
    test_move_steep_and_modes();
    test_move_tilt();
    test_traces_ground_following();
    printf("test_hydran: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}

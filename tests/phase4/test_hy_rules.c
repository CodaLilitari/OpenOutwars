/* Tests for the Hydran AI rules (ow_hy_rules.c): the rule lists, the laborer's
 * Patrol & Defend, Hold, Patrol & Evade and look, behavior_push_replace, and
 * the vector helpers and squad_abstract_move against values the original's
 * code gives under emulation (docs/reverse-engineering.md#the-laborers-rules).
 * No game files needed. */
#include "standalone/ow_combat.h"
#include "standalone/ow_hy_rules.h"
#include "standalone/ow_hy_rules_int.h"
#include "standalone/ow_proj_core.h"
#include "standalone/ow_units_core.h"
#include "standalone/ow_unit_actors.h"

#include <stdint.h>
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

/* ---- vector helpers against the original (tools: Unicorn, 16 December) -- */

static void test_vectors(void)
{
    static const int32_t norm[][6] = {
        {3, 4, 0, 2457, 3276, 0},
        {100, -200, 50, 1788, -3576, 894},
        {-320, 10112, -101, -129, 4092, -40},
        {0, 0, 0, 0, 0, 0},
        {50000, 40000, 0, 0, 0, 0},       /* the square sum overflows */
        {1, 1, 1, 4095, 4095, 4095},
        {-7, 0, 9, -2605, 0, 3350},
    };
    static const int32_t ang[][7] = {
        {-320, 10112, -101, 10117, 6, 0, -20},
        {159, 256, 0, 335, 0, 0, 361},
        {0, 0, -89, 89, 513, 0, 0},
        {5000, -5000, 300, 7650, -25, 0, 1535},
        {-1, 0, 0, 0, 0, 0, -513},
        {0, -300, 50, 312, -103, 0, -2047},
    };
    static const int32_t dist[][7] = {
        {159, 256, 0, 0, 0, 0, 335},
        {-14369, -3424, 192, -14528, -3680, 192, 335},
        {1, 2, 3, -4, 5, -6, 11},
        {60000, -60000, 0, -60000, 60000, 1000, 180250},
    };
    size_t i;
    int ok = 1;
    for (i = 0; i < sizeof norm / sizeof norm[0]; i++) {
        int32_t out[3];
        ow_hy_vec3_normalize(norm[i], out);
        if (out[0] != norm[i][3] || out[1] != norm[i][4] || out[2] != norm[i][5]) {
            fprintf(stderr, "  normalize (%d %d %d): %d %d %d, want %d %d %d\n", norm[i][0], norm[i][1],
                    norm[i][2], out[0], out[1], out[2], norm[i][3], norm[i][4], norm[i][5]);
            ok = 0;
        }
    }
    CHECK(ok, "vec3_normalize gives the original's values, overflow included");
    ok = 1;
    for (i = 0; i < sizeof ang / sizeof ang[0]; i++) {
        int16_t out[3];
        ow_hy_vec3_to_angles(ang[i], ang[i][3], out);
        if (out[0] != ang[i][4] || out[1] != ang[i][5] || out[2] != ang[i][6]) {
            fprintf(stderr, "  to_angles (%d %d %d, %d): %d %d %d, want %d %d %d\n", ang[i][0], ang[i][1],
                    ang[i][2], ang[i][3], out[0], out[1], out[2], ang[i][4], ang[i][5], ang[i][6]);
            ok = 0;
        }
    }
    CHECK(ok, "vec3_to_angles gives the original's values");
    ok = 1;
    for (i = 0; i < sizeof dist / sizeof dist[0]; i++) {
        if (ow_proj_dist_approx(&dist[i][0], &dist[i][3]) != dist[i][6]) {
            fprintf(stderr, "  distance case %u: %d, want %d\n", (unsigned)i,
                    ow_proj_dist_approx(&dist[i][0], &dist[i][3]), dist[i][6]);
            ok = 0;
        }
    }
    CHECK(ok, "vec3_distance is the largest plus half the middle plus a quarter of the smallest");
}

/* ---- the lists ---------------------------------------------------------- */

static int g_calls[8];
static int g_ret[8];
#define RULE(n)                                                          \
    static int rule##n(ow_hy_rule_ctx *c) { (void)c; g_calls[n]++; return g_ret[n]; }
RULE(0) RULE(1) RULE(2) RULE(3) RULE(4) RULE(5)

static void test_lists(void)
{
    ow_hy_prio_list p;
    ow_hy_order_list o;
    ow_hy_rule_ctx c;
    memset(&p, 0, sizeof p);
    memset(&o, 0, sizeof o);
    memset(&c, 0, sizeof c);
    memset(g_calls, 0, sizeof g_calls);
    memset(g_ret, 0, sizeof g_ret);

    (void)ow_hy_prio_add(&p, "a", rule0, 50);
    (void)ow_hy_prio_add(&p, "b", rule1, 100);
    (void)ow_hy_prio_add(&p, "c", rule2, 50);
    CHECK(p.fn[0] == rule1 && p.fn[1] == rule0 && p.fn[2] == rule2, "higher first, equal ones in the order added");
    g_ret[0] = 1;
    CHECK(ow_hy_prio_tick(&p, &c) == 0 && g_calls[1] == 1 && g_calls[0] == 1 && g_calls[2] == 0,
          "the tick stops at the first rule that returns nonzero");
    g_ret[0] = 0;
    CHECK(ow_hy_prio_tick(&p, &c) == 1 && g_calls[2] == 1, "none handles it: 1");

    memset(g_calls, 0, sizeof g_calls);
    (void)ow_hy_order_add(&o, "x", rule3, rule4, rule5);
    g_ret[3] = 1;
    CHECK(ow_hy_order_tick(&o, &c) == 1 && o.active && g_calls[4] == 0,
          "a rule starts on its condition; its run waits for the next tick");
    g_ret[5] = 0;
    CHECK(ow_hy_order_tick(&o, &c) == 1 && g_calls[4] == 1 && g_calls[5] == 1 && o.frames == 1,
          "then it runs and asks its end each tick");
    g_ret[5] = 1;
    CHECK(ow_hy_order_tick(&o, &c) == 0 && !o.active && g_calls[4] == 2, "it ends when its end says so");
}

/* ---- behavior_push_replace (0x417B64) ----------------------------------- */

static void test_push_replace(void)
{
    ow_hy_brain br;
    ow_hy_entry e;
    ow_hy_brain_reset(&br);
    ow_hy_entry_clear(&e);
    e.rate = 1;
    ow_hy_behavior_push_replace(&br, 0, 0x69, 10, &e);
    CHECK(br.count == 1 && br.tag[0] == 10, "appended to an empty stack");
    e.rate = 2;
    ow_hy_behavior_push_replace(&br, 0, 0x69, 10, &e);
    CHECK(br.count == 1 && br.entry[0].rate == 1, "the same state, tag and priority: nothing");
    ow_hy_behavior_push_replace(&br, 0, 0x69, 11, &e);
    CHECK(br.count == 1 && br.tag[0] == 11 && br.entry[0].rate == 2,
          "the same state and priority with another tag: overwritten in place");
    ow_hy_behavior_push(&br, 7, 0x69, 0x1E, &e);
    ow_hy_behavior_push_replace(&br, 3, 0x70, 1, &e);
    CHECK(br.count == 2 && br.state[0] == 3 && br.state[1] == 7,
          "a higher priority overwrites the first lower entry instead of inserting");
    ow_hy_behavior_push_replace(&br, 5, 0x10, 1, &e);
    CHECK(br.count == 3 && br.state[2] == 5, "a lower priority than all is appended");
}

/* ---- Patrol & Defend (0x47DDCC) ----------------------------------------- */

static void flat_ground(void *user, const int32_t pos[3], int32_t up, int32_t down, ow_hy_ground *out)
{
    (void)user;
    (void)pos;
    (void)up;
    (void)down;
    memset(out, 0, sizeof *out);
    out->z = 0;
    out->n[2] = (int16_t)-0x1000;
}

static void test_patrol_defend(void)
{
    static ow_hy_laborer l;
    static const int32_t navs[2][3] = {{0, 4000, 0}, {4000, 4000, 0}};
    static const int32_t radius[2] = {640, 640};
    static ow_hy_actor a;
    uint8_t kind = 0;
    int16_t index = 0;
    ow_hy_world w;
    uint32_t seed = 12345u;
    int32_t player[3] = {100000, 0, 0};
    int t, prev_y = 0, accel = 1, moved_x = 0;
    ow_unit_setup_vals vals;

    memset(&a, 0, sizeof a);
    ow_hy_body_reset(&a.body);
    ow_hy_bind_body(&a);
    ow_hy_brain_reset(&a.brain);
    ow_hy_ground_behaviors(&a.brain, 1020);
    a.has_model = 1;
    a.height = 4;
    a.speed = 6;
    a.pos[2] = 128;
    a.body.neg_normal[2] = 0x1000;
    memset(&vals, 0, sizeof vals);
    vals.f1c0 = 30;
    vals.f1cc = 300;
    ow_hy_laborer_init(&l, &vals, 1, 8);

    memset(&w, 0, sizeof w);
    w.order.command = 1u;
    w.order.target = 3u;
    w.order.len = 2u;
    w.order.nav[0] = 0u;
    w.order.nav[1] = 1u;
    w.target_kind = &kind;
    w.target_index = &index;
    w.player_pos = player;
    w.player_side = 0;
    w.nav_pos = navs;
    w.nav_radius = radius;
    w.nav_count = 2u;
    w.dt_ticks = 2;

    ow_hy_laborer_tick(&l, &a, &w, &seed, flat_ground, NULL, 20);
    CHECK(l.orders.active && l.orders.current == 1 && a.pos[1] == 0 && l.draws == 1,
          "the first tick starts Patrol & Defend without running it");
    {
        /* the tick's only draw: 17 hit points below 0x19, so 0x380 of 0x400 */
        uint32_t r = (((12345u * 0x41C64E6Du + 0x3039u) >> 16) & 0x7FFFu) % 0x400u;
        CHECK(l.last_hp == 8 && l.damaged == (r < 0x380u ? 1 : 0),
              "and its 8 hit points, below laborer_setup's 0x19, make the damage roll");
    }
    for (t = 0; t < 12; t++) {
        ow_hy_laborer_tick(&l, &a, &w, &seed, flat_ground, NULL, 20);
        if (t > 0 && t < 6 && a.pos[1] - prev_y <= 0)
            accel = 0;
        prev_y = a.pos[1];
    }
    CHECK(accel && a.pos[1] > 0 && a.pos[0] == 0, "it eases into a drive toward the first nav");
    CHECK(l.draws == 25 && l.en17c && !l.en180 && !l.en184,
          "two draws a tick, and it enables the targeting and disables the other two");
    CHECK(l.target == 0 && kind == 0u, "the player out of range is no target");
    for (t = 0; t < 600 && l.route_step == 0; t++)
        ow_hy_laborer_tick(&l, &a, &w, &seed, flat_ground, NULL, 20);
    CHECK(l.route_step == 1, "within the nav's radius it takes the next step");
    for (t = 0; t < 200; t++) {
        ow_hy_laborer_tick(&l, &a, &w, &seed, flat_ground, NULL, 20);
        if (a.pos[0] > 100)
            moved_x = 1;
    }
    CHECK(moved_x, "then it turns toward the second");

    player[0] = a.pos[0];
    player[1] = a.pos[1] + 1000;
    ow_hy_laborer_tick(&l, &a, &w, &seed, flat_ground, NULL, 20);
    CHECK(l.target == 1 && kind == 2u, "a player within range of another side becomes the target");
    w.order.command = 5u;
    ow_hy_laborer_tick(&l, &a, &w, &seed, flat_ground, NULL, 20);
    CHECK(!l.orders.active, "the rule ends once the order changes");
}

/* A laborer standing at the origin, its rules set up, on flat ground */
static void laborer_at_origin(ow_hy_laborer *l, ow_hy_actor *a, int32_t phase)
{
    ow_unit_setup_vals vals;
    memset(a, 0, sizeof *a);
    ow_hy_body_reset(&a->body);
    ow_hy_bind_body(a);
    ow_hy_brain_reset(&a->brain);
    ow_hy_ground_behaviors(&a->brain, 1020);
    a->has_model = 1;
    a->height = 4;
    a->speed = 6;
    a->pos[2] = 128;
    a->body.neg_normal[2] = 0x1000;
    memset(&vals, 0, sizeof vals);
    vals.f1bc = 20;
    vals.f1c0 = 30;
    vals.f1cc = 300;
    vals.f1d0 = phase;
    ow_hy_laborer_init(l, &vals, 1, 8);
}

static int g_events, g_event_args[5];
static void count_event(ow_hy_world *w, int32_t kind, int32_t a, int32_t b, int32_t c, int32_t d)
{
    (void)w;
    g_events++;
    g_event_args[0] = kind;
    g_event_args[1] = a;
    g_event_args[2] = b;
    g_event_args[3] = c;
    g_event_args[4] = d;
}

/* What stands in the way of every look: a solid of that id (-1: of none), or
 * with 5 the ground */
static int g_ray_blocked, g_ray_kind = 1;
static int block_ray(void *user, const int32_t a[3], const int32_t b[3], int *id)
{
    (void)user;
    (void)a;
    (void)b;
    *id = g_ray_blocked > 0 ? g_ray_blocked : 0;
    return g_ray_blocked != 0 ? g_ray_kind : 0;
}

/* ---- Hold (0x44523C) and the look (hydran_actor_tick 0x44893D) ---------- */

static void test_hold_and_look(void)
{
    static ow_hy_laborer l;
    static ow_hy_actor a;
    uint8_t kind = 0;
    int16_t index = 0;
    ow_hy_world w;
    uint32_t seed = 777u;
    int32_t player[3] = {0, -1500, 128}; /* behind it: it faces +y */
    int t, turned = 0, stood = 0, posted_off_phase = 0, draws_before;

    laborer_at_origin(&l, &a, 3);
    memset(&w, 0, sizeof w);
    w.order.command = 5u;
    w.order.target = 5u;
    w.order.len = 1u;
    w.target_kind = &kind;
    w.target_index = &index;
    w.player_pos = player;
    w.player_side = 0;
    w.dt_ticks = 2;
    w.post_event = count_event;
    w.ray_hit = block_ray;
    w.unit_id = 7;
    g_events = 0;
    g_ray_blocked = 0;

    for (t = 0; t < 60; t++) {
        int before = g_events;
        w.frame_count = (uint32_t)t;
        ow_hy_laborer_tick(&l, &a, &w, &seed, flat_ground, NULL, 20);
        if (a.brain.count > 0 && a.brain.state[0] == 7)
            turned = 1;
        if (turned && a.brain.count > 0 && a.brain.state[0] == 1)
            stood = 1;
        if (g_events != before && ((uint32_t)t + 3u) % 5u != 0u)
            posted_off_phase = 1;
    }
    CHECK(l.target == 1 && kind == 2u, "Hold enables the targeting, which takes the player");
    CHECK(turned && stood, "it turns to face the player behind it (state 7), then stands (state 1)");
    CHECK(a.pos[0] > -64 && a.pos[0] < 64 && a.pos[1] > -64 && a.pos[1] < 64,
          "and stays where it is");
    CHECK(g_events > 0 && !posted_off_phase,
          "seen within 0x280 it posts its events only on its frames (the counter plus +0x1D0)");
    CHECK(g_event_args[0] == 1 && g_event_args[1] == 7 && g_event_args[2] == 1 &&
          g_event_args[3] == 0 && g_event_args[4] == 0,
          "the event is \"unit 7 is threatened\" (1, 7, 1, 0, 0)");
    CHECK(l.threatened == 1 && l.sight == 1 && l.sees_target == 1, "and the laborer is threatened");

    /* the world in the way: no event, and a threatened laborer counts */
    g_ray_blocked = 1;
    g_events = 0;
    draws_before = l.draws;
    for (t = 60; t < 70; t++) {
        int prev = l.draws;
        w.frame_count = (uint32_t)t;
        ow_hy_laborer_tick(&l, &a, &w, &seed, flat_ground, NULL, 20);
        CHECK(l.draws - prev == (t <= 62 ? 2 : 1), "weapon check precedes staggered look");
        CHECK(l.fire_request == (t == 62), "only the last clear weapon check requests fire");
    }
    CHECK(g_events == 0 && l.sight == 0 && l.threat_frames == 2,
          "hidden, it posts nothing and counts two looks in ten frames");
    /* The previous line of sight remains valid for the weapon check
     * through t62, when the next staggered look observes the wall. */
    CHECK(l.draws - draws_before == 13, "ten Hold rolls plus three weapon checks");

    /* out of range: the look forgets the target */
    player[1] = -0x8000;
    for (t = 70; t < 80; t++) {
        w.frame_count = (uint32_t)t;
        ow_hy_laborer_tick(&l, &a, &w, &seed, flat_ground, NULL, 20);
    }
    CHECK(l.threatened == 0 && l.threat_frames == 0 && l.target == 0,
          "past 0x7D00 the target goes and the threat with it");
}

/* ---- Patrol & Evade (0x47DB20) ------------------------------------------ */

static void test_patrol_evade(void)
{
    static ow_hy_laborer l;
    static ow_hy_actor a;
    static const int32_t navs[2][3] = {{3000, 0, 0}, {3000, 3000, 0}};
    static const int32_t radius[2] = {640, 640};
    uint8_t kind = 0;
    int16_t index = 0;
    ow_hy_world w;
    uint32_t seed = 99u;
    int32_t player[3] = {0, 500, 128};
    int t, draws_before;

    laborer_at_origin(&l, &a, 0);
    memset(&w, 0, sizeof w);
    w.order.command = 0u;
    w.order.target = 3u;
    w.order.len = 2u;
    w.order.nav[0] = 0u;
    w.order.nav[1] = 1u;
    w.target_kind = &kind;
    w.target_index = &index;
    w.player_pos = player;
    w.nav_pos = navs;
    w.nav_radius = radius;
    w.nav_count = 2u;
    w.dt_ticks = 2;

    ow_hy_laborer_tick(&l, &a, &w, &seed, flat_ground, NULL, 20);
    draws_before = l.draws;
    for (t = 0; t < 300 && l.route_step == 0; t++)
        ow_hy_laborer_tick(&l, &a, &w, &seed, flat_ground, NULL, 20);
    CHECK(l.route_step == 1 && a.pos[0] > 2000, "Patrol & Evade turns to its nav (+x) and walks there");
    CHECK(!l.en17c && l.target == 0, "it enables no targeting, so the player near it is no target");
    CHECK(l.draws == draws_before, "and it draws nothing");
    for (t = 0; t < 300; t++)
        ow_hy_laborer_tick(&l, &a, &w, &seed, flat_ground, NULL, 20);
    CHECK(a.pos[1] > 1500, "then it walks on to the second");
}

/* ---- squad_abstract_move (0x4124DC) against the original ---------------- */

static void test_abstract_move(void)
{
    /* pos, target, type, 70 Hz ticks, the original's result (Unicorn,
     * 16 December); the second overshoots, the eighth from far off too */
    static const struct {
        int32_t p[3], q[3], type, dt, r[3];
    } k[] = {
        { {11456, 4192, 4032}, {10912, 3680, 4000}, 1020, 2, {11435, 4172, 4031} },
        { {11435, 4173, 4032}, {11430, 4170, 4031}, 1020, 2, {11409, 4157, 4027} },
        { {0, 0, 0}, {0, 0, 0}, 1020, 2, {0, 0, 0} },
        { {4073, 39792, 3231}, {-60000, 20000, 5000}, 100, 3, {4032, 39780, 3232} },
        { {-12519, 48524, 40000}, {12000, 52000, 40000}, 1030, 2, {-12490, 48528, 40000} },
        { {100, 100, 100}, {100, 100, 5000}, 1060, 2, {100, 100, 1124} },
        { {50000, -50000, 0}, {-50000, 50000, 200}, 1300, 12, {48977, -48977, 2} },
        { {1, 2, 3}, {4, 5, 6}, 1020, 1, {13, 14, 15} },
        { {-35110, -80456, -16500}, {-101012, 95292, 20478}, 1020, 6, {-35139, -80379, -16484} },
        { {32774, -104796, 118473}, {-110171, -97470, -6323}, 1060, 2, {32569, -104786, 118294} },
        { {-56912, -96221, 24453}, {-55280, -98207, 23281}, 1160, 11, {-56820, -96333, 24387} },
        { {32829, -103784, 31284}, {-107001, -62045, -107789}, 5012, 3, {32555, -103703, 31011} },
        { {27945, -104376, 42269}, {30518, -103021, 42771}, 100, 8, {28042, -104325, 42288} },
        { {-41292, 17677, 9791}, {71219, -2341, -44519}, 5012, 2, {-41081, 17640, 9689} },
        { {-89050, 14200, -10392}, {-89248, 12445, -9387}, 1060, 1, {-89062, 14094, -10331} },
        { {62725, 54103, -102961}, {65471, 53639, -100660}, 5012, 11, {63813, 53920, -102050} },
        { {-26818, -75948, 40148}, {-29336, -77161, 39502}, 1030, 12, {-26965, -76018, 40111} },
        { {-55090, -15694, -17515}, {10156, -98877, -76389}, 1060, 7, {-54643, -16265, -17919} },
    };
    size_t i;
    int ok = 1;
    for (i = 0; i < sizeof k / sizeof k[0]; i++) {
        int32_t p[3];
        memcpy(p, k[i].p, sizeof p);
        ow_units_core_abstract_move(p, k[i].q, (uint16_t)k[i].type, k[i].dt);
        if (p[0] != k[i].r[0] || p[1] != k[i].r[1] || p[2] != k[i].r[2]) {
            fprintf(stderr, "  abstract move %u: %d %d %d, want %d %d %d\n", (unsigned)i,
                    p[0], p[1], p[2], k[i].r[0], k[i].r[1], k[i].r[2]);
            ok = 0;
        }
    }
    CHECK(ok, "squad_abstract_move matches the original on 18 cases, overshooting included");
}

/* ---- Hunt, Hold and the cliff rule against the original ---------------- */

#define K INT32_MIN /* a step leaves the input as it was */
/* Generated by tools/emulate_laborer_rules.py from GOG 1.00 outwars.exe. */
#define LR_STEPS 221
#define LR_RECORD 101
static const int32_t lr_steps[LR_STEPS][39] = {
    /* fn, brain_reset, px, py, pz, a0, a1, a2, tgt, tx, ty, tz, kind_da, sight, damaged, falling, fell_long, dt, spx, spy, spz, hk, hpx, hpy, hpz, hf, hw, hsx, hsy, hsz, ord_t, ord_nav, seed, sst, thr, rs, ord_len, ord_nav1, ord_nav2 (K: keep) */
    {0, 1, 10000, 10000, 500, 0, 0, 0, 0, K, K, K, 2, 0, 0, 0, 0, 2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, K, K, K, K, K, K, K, 1, 10000, 45201, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, K, K, K, K, K, K, K, K, K, 45200, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, K, K, K, K, K, K, K, K, 10000, 42000, 500, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, K, K, K, K, K, K, K, K, K, 18001, K, 2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, K, K, K, K, K, K, K, K, K, 18000, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, K, K, K, K, K, K, K, K, K, 18000, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 4, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, 10300, 10900, 500, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, -1, 10900, 500, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, K, 16144, K, K, 1, K, K, K, K, 10000, 10960, 500, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, 0, K, K, K, K, K, 0, K, K, K, K, 10000, 10960, 500, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, 40, K, K, K, K, K, K, K, K, K, K, 10000, 10960, 500, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, -227, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, -226, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, 10500, 12000, 500, 0, 50, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, 10100, 10100, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, 1500, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, 0, K, 10300, 10300, 500, K, 1, K, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, 1500, K, K, K, K, K, K, K, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, 512, K, K, K, K, K, K, K, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, 10000, 20000, K, K, 1, K, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, 512, K, 10300, 10300, K, K, K, K, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, 585399611, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, 10000, 12000, K, K, K, K, K, K, K, K, K, K, 2, 10000, 10640, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, K, 10641, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, 1, 10000, 14096, 500, K, 1, 0, 0, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, 1, 10000, 14096, 500, K, 1, 0, 0, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, 1, 10000, 14096, 500, K, 1, 0, 0, K, K, K, K, K, 2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, 1, 10000, 14096, 500, K, 1, 0, 0, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, 1, 10000, 14096, 500, K, 1, 0, 0, K, K, K, K, K, 4, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, 0, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, 38800, K, K, K, 0, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, 38801, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, 14800, K, 2, 1, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, 2, K, K, K, 10, 9, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, 15746, K, K, K, K, K, K, K, K, K, K, 2, K, K, K, 9, 9, 10000, 14096, 500, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, 14096, K, K, K, K, K, K, K, K, K, K, 2, 10000, 10641, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, 2, K, 10640, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, 2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, 2, K, K, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {3, 1, K, K, K, K, K, K, 1, K, K, K, 2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {3, K, K, K, K, K, K, 0, 0, K, K, K, K, K, K, K, K, K, 10000, 11000, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {3, K, K, K, K, K, K, -1500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {3, 1, K, K, K, K, K, -40, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {3, 1, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {3, 1, K, K, K, K, K, -227, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {3, 1, K, K, K, K, K, -228, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, 1, K, K, K, K, K, K, 1, 10000, 12000, 500, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, 0, K, K, K, K, K, K, K},
    {4, K, K, K, K, K, K, 1000, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 3, 1, K, K, K, K, K, K, K},
    {4, 1, K, K, K, K, K, -2000, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, 2, K, K, K, K, K, K, K},
    {4, 1, K, K, K, K, K, 20, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, 1, K, 0, K, K, K, K, K},
    {4, 1, K, K, K, K, K, -56, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, 1, K, K, K, K, K, -57, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, 1, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 5, 0, K, K, K, K, K, K, K},
    {4, K, K, K, K, K, K, 1500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {5, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {5, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {5, K, K, K, K, K, K, 1800, K, K, K, K, K, K, K, 1, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {5, K, K, K, K, K, K, -300, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {6, 1, 8000, 10000, 500, 0, 0, 300, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, 0, K, K, K, K, K, K, K},
    {6, 1, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, -1177020288, K, K, K, K, K, K},
    {6, 1, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, -1591795570, K, K, K, K, K, K},
    {6, 1, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 1503813761, K, K, K, K, K, K},
    {6, 1, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, 1, K, K, K, K, K, K, K},
    {6, K, K, K, K, K, K, -1000, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 3, 2, K, K, K, K, K, K, K},
    {3, 1, K, K, K, K, K, K, 1, 8000, 12000, 500, 2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {7, 1, 8000, 10000, 500, 0, 0, 0, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 3, 0, K, 2, 0, 0, 3, 1, 2},
    {7, 1, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, 8000, 10960, 500, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K},
    {7, 1, K, K, K, K, K, -56, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {7, 1, K, K, K, K, K, -57, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {7, 1, 8000, 28400, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {7, 1, K, 28401, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {7, 1, -4000, 5900, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, K, K, K},
    {7, 1, K, K, K, K, K, K, 1, 8000, 12000, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K},
    {7, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K},
    {7, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, K, K, K, K},
    {7, 1, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K},
    {8, 1, 10000, 10000, 500, 0, 0, 0, 1, 8000, 12000, 500, 2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {8, 1, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, 10000, 11000, 500, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K},
    {8, 1, K, K, K, K, K, -227, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {8, 1, K, K, K, K, K, -228, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {8, K, K, K, K, K, K, -1500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {8, 1, K, K, K, K, K, 40, K, K, K, K, K, K, K, K, K, K, 10000, 10128, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {9, 1, K, K, K, K, K, 0, 0, K, K, K, K, K, K, K, K, K, 10000, 11000, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {9, 1, K, K, K, K, K, -57, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {9, 1, K, K, K, K, K, -58, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {9, K, K, K, K, K, K, -1500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {9, 1, K, K, K, K, K, -1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {9, 1, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {9, K, K, K, K, K, K, -58, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {9, 1, K, K, K, K, K, 0, 1, 8000, 12000, 500, 2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {9, 1, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {6, 1, 8000, 10000, 500, 0, 0, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, 0, K, K, K, K, K, K, K},
    {9, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 1, 10000, 10000, 500, -27, 0, 811, 1, 2445, 4244, 322, 2, 1, 0, 0, 0, 4, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -2021, K, K, K, K, K, 1, K, K, K, 1, 9505, 9458, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1122, K, K, K, K, K, 1, K, K, K, 1, 9722, 9591, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1095, K, K, K, K, K, 0, K, K, K, 2, 9291, 9919, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1797, K, K, K, K, K, 0, K, K, K, 1, 10864, 9201, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 1, 10000, 10000, 500, -28, 0, 881, 1, 11509, 9971, 540, 2, 1, 0, 0, 0, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1256, K, K, K, K, K, 1, K, K, K, 3, 10123, 9452, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 735, K, K, K, K, K, 0, K, K, K, 2, 10670, 10617, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 650, K, K, K, K, K, 1, K, K, K, 1, 10191, 9946, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -254, K, K, K, K, K, 0, K, K, K, 3, 10400, 9321, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 1, 10000, 10000, 500, -14, 0, -1245, 1, 13080, 14281, 525, 2, 0, 0, 0, 0, 3, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1747, K, K, K, K, K, 1, K, K, K, 3, 10596, 10007, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 976, K, K, K, K, K, 1, K, K, K, 3, 9900, 9194, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1770, K, K, K, K, K, 1, K, K, K, 1, 10180, 9803, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1336, K, K, K, K, K, 0, K, K, K, 1, 9633, 10592, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 1, 10000, 10000, 500, 27, 0, 291, 1, 11127, 6447, 359, 2, 1, 0, 0, 0, 2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1941, K, K, K, K, K, 1, K, K, K, 1, 9220, 9992, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1196, K, K, K, K, K, 1, K, K, K, 3, 9714, 10395, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -807, K, K, K, K, K, 0, K, K, K, 1, 10449, 10143, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1689, K, K, K, K, K, 1, K, K, K, 3, 10381, 9946, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 0, 10000, 10000, 500, -5, 0, 1843, 1, 14010, 10543, 384, 1, 1, 0, 0, 0, 3, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1733, K, K, K, K, K, 1, K, K, K, 2, 10804, 10583, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1199, K, K, K, K, K, 0, K, K, K, 2, 10177, 9801, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1364, K, K, K, K, K, 0, K, K, K, 2, 9789, 10676, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1294, K, K, K, K, K, 0, K, K, K, 2, 10019, 10142, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 1, 10000, 10000, 500, 26, 0, 1119, 1, 16335, 18696, 399, 2, 0, 0, 0, 0, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1409, K, K, K, K, K, 0, K, K, K, 3, 9785, 9153, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1506, K, K, K, K, K, 0, K, K, K, 1, 9958, 10810, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1110, K, K, K, K, K, 0, K, K, K, 2, 9994, 10705, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -241, K, K, K, K, K, 0, K, K, K, 2, 10057, 9679, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 1, 10000, 10000, 500, -16, 0, -623, 1, 11267, 4474, 425, 2, 0, 0, 0, 0, 3, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -2035, K, K, K, K, K, 1, K, K, K, 3, 10194, 9612, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -742, K, K, K, K, K, 0, K, K, K, 1, 9844, 9969, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 773, K, K, K, K, K, 0, K, K, K, 2, 10176, 10001, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1476, K, K, K, K, K, 1, K, K, K, 3, 10342, 9794, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 0, 10000, 10000, 500, 3, 0, -51, 1, -21155, -20601, 694, 2, 0, 0, 0, 0, 2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1606, K, K, K, K, K, 0, K, K, K, 2, 10523, 9653, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1608, K, K, K, K, K, 0, K, K, K, 2, 10012, 10774, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -776, K, K, K, K, K, 0, K, K, K, 3, 9562, 9161, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1987, K, K, K, K, K, 0, K, K, K, 3, 10829, 9960, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 1, 10000, 10000, 500, -26, 0, 1321, 1, 11025, 8840, 339, 2, 1, 0, 0, 0, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 866, K, K, K, K, K, 0, K, K, K, 1, 9696, 10789, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1562, K, K, K, K, K, 1, K, K, K, 2, 9574, 9544, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1980, K, K, K, K, K, 1, K, K, K, 2, 10055, 9479, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1902, K, K, K, K, K, 0, K, K, K, 1, 10801, 9314, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 0, 10000, 10000, 500, -1, 0, -1582, 1, 6482, 14822, 481, 2, 0, 0, 0, 0, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1569, K, K, K, K, K, 1, K, K, K, 1, 9419, 10286, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 306, K, K, K, K, K, 0, K, K, K, 2, 10598, 10290, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -836, K, K, K, K, K, 1, K, K, K, 1, 9532, 10521, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -6, K, K, K, K, K, 0, K, K, K, 2, 10405, 10384, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 0, 10000, 10000, 500, -6, 0, -952, 1, 9820, 8561, 477, 2, 1, 0, 0, 0, 4, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -173, K, K, K, K, K, 1, K, K, K, 2, 10618, 9840, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1801, K, K, K, K, K, 1, K, K, K, 3, 9247, 10398, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1380, K, K, K, K, K, 0, K, K, K, 3, 10617, 10663, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1967, K, K, K, K, K, 1, K, K, K, 3, 9481, 10830, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 1, 10000, 10000, 500, 10, 0, -1256, 1, 5506, 1127, 441, 2, 1, 0, 0, 0, 4, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 478, K, K, K, K, K, 0, K, K, K, 3, 9801, 9147, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1768, K, K, K, K, K, 0, K, K, K, 1, 10424, 10354, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1058, K, K, K, K, K, 0, K, K, K, 2, 10317, 9569, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 629, K, K, K, K, K, 0, K, K, K, 3, 9200, 9812, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, 1, -3679, 9000, 0, -5, 8, 800, 0, K, K, K, K, 0, K, K, K, 2, K, K, K, K, K, K, K, K, K, K, K, K, 2, 2, 324478056, 2, K, K, K, K, K},
    {4, K, -3680, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, 1, K, K, K, K, K, K, 1, 28321, 9000, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, 1, -4000, K, K, K, K, K, K, -3680, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, K, K, K, K, K, K, 0, K, -4100, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, K, K, K, K, K, K, 0, K, -4000, 9250, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, K, -4320, K, K, K, K, 1024, K, -4000, 9300, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, 1, K, K, K, K, K, 400, K, -4000, 9000, 320, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, 1, -4321, K, K, K, K, 50, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
};
/* each step: the record's hash, then the result, the draws, the stack's count and top
 * state, priority and tag, the hunt's kind, the steering's on, mode and target */
static const int32_t lr_expect[LR_STEPS][11] = {
    {(int32_t)0x4338B90Fu, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0},
    {(int32_t)0x5EFE1DCEu, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {(int32_t)0x691E124Eu, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0},
    {(int32_t)0x87D082B8u, 1, 0, 0, 0, 0, 0, 3, 1, 0, 0},
    {(int32_t)0x691E124Eu, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0},
    {(int32_t)0x691E124Eu, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0},
    {(int32_t)0x6E19F7FAu, 1, 4, 0, 0, 0, 0, 2, 1, 0, 0},
    {(int32_t)0x9B37D47Au, 1, 1, 1, 1, 100, 20, 0, 1, 0, 0},
    {(int32_t)0x17235013u, 1, 1, 1, 1, 100, 20, 4, 1, 0, 0},
    {(int32_t)0x918A56EDu, 1, 2, 1, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x34004624u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x391FBFC0u, 1, 3, 1, 0, 100, 1254, 1, 1, 0, 1},
    {(int32_t)0x4E1C90A3u, 1, 3, 1, 0, 100, 599, 1, 1, 0, 1},
    {(int32_t)0x064D57A7u, 1, 2, 1, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x08FAA45Au, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x75087A19u, 1, 2, 1, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x60B6E3ABu, 1, 2, 1, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xD0B48CF2u, 1, 2, 1, 1, 105, 20, 2, 1, 0, 1},
    {(int32_t)0xC58A7C2Bu, 1, 2, 1, 7, 105, 10, 2, 1, 0, 1},
    {(int32_t)0x868AAF79u, 1, 2, 1, 7, 105, 10, 3, 1, 0, 1},
    {(int32_t)0x868AAF79u, 1, 2, 1, 7, 105, 10, 3, 1, 0, 1},
    {(int32_t)0xD660CBDBu, 1, 4, 1, 1, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x4A00996Bu, 1, 2, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0xB835EC01u, 1, 2, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0xC0633170u, 1, 4, 1, 9, 105, 10, 3, 1, 0, 1},
    {(int32_t)0xA3D177AAu, 1, 2, 1, 7, 105, 10, 2, 1, 0, 1},
    {(int32_t)0xAB2D6BFEu, 1, 2, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x4DA8C414u, 0, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x37F627A2u, 1, 0, 1, 7, 105, 30, 0, 1, 0, 1},
    {(int32_t)0x2CF80063u, 1, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x287A3D9Cu, 1, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x79773C2Du, 1, 0, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0xD1BC1EDEu, 1, 0, 1, 7, 105, 30, 4, 1, 0, 1},
    {(int32_t)0x2CF80063u, 1, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x2CF80063u, 1, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x79773C2Du, 1, 0, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x37F627A2u, 1, 0, 1, 7, 105, 30, 0, 1, 0, 1},
    {(int32_t)0x9FE69BFBu, 0, 0, 1, 7, 105, 30, 0, 1, 0, 1},
    {(int32_t)0x2CF80063u, 1, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x2CF80063u, 1, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xEF35627Au, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xDB250988u, 1, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x1A1C8FF0u, 1, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xA866B135u, 0, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x2B41BFB0u, 0, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xF8F28575u, 1, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x8BDEFB5Du, 0, 0, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0xEC435468u, 1, 0, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x98D95A8Bu, 1, 0, 0, 0, 0, 0, 3, 1, 0, 1},
    {(int32_t)0xF9563EC7u, 1, 0, 1, 0, 100, 60, 3, 1, 1, 1},
    {(int32_t)0xB0EE9F5Fu, 1, 0, 2, 7, 105, 50, 3, 1, 1, 1},
    {(int32_t)0xA330C2E0u, 1, 0, 2, 8, 105, 50, 3, 1, 1, 1},
    {(int32_t)0xF9563EC7u, 1, 0, 1, 0, 100, 60, 3, 1, 1, 1},
    {(int32_t)0xA330C2E0u, 1, 0, 2, 8, 105, 50, 3, 1, 1, 1},
    {(int32_t)0xB0EE9F5Fu, 1, 0, 2, 7, 105, 50, 3, 1, 1, 1},
    {(int32_t)0x5AFFC982u, 1, 0, 2, 7, 105, 50, 3, 1, 0, 2},
    {(int32_t)0xDF2757EBu, 1, 0, 2, 7, 105, 50, 3, 1, 0, 2},
    {(int32_t)0xD691CC94u, 1, 0, 2, 7, 105, 50, 3, 1, 0, 2},
    {(int32_t)0x83AB51DAu, 1, 0, 2, 8, 105, 50, 3, 1, 0, 2},
    {(int32_t)0x83AB51DAu, 1, 0, 2, 8, 105, 50, 3, 1, 0, 2},
    {(int32_t)0x52840F0Du, 1, 0, 2, 7, 105, 50, 3, 1, 0, 2},
    {(int32_t)0x89AD6BBFu, 1, 1, 1, 1, 100, 20, 3, 0, 0, 2},
    {(int32_t)0x0B4801D2u, 1, 1, 2, 1, 100, 20, 3, 0, 0, 2},
    {(int32_t)0x973F759Eu, 1, 0, 2, 1, 100, 20, 3, 0, 0, 2},
    {(int32_t)0x97FB27ADu, 0, 0, 0, 0, 0, 0, 3, 0, 0, 2},
    {(int32_t)0x147B85F3u, 1, 0, 0, 0, 0, 0, 3, 0, 0, 2},
    {(int32_t)0xEB64079Du, 1, 0, 3, 0, 120, 20, 3, 0, 0, 2},
    {(int32_t)0xEB64079Du, 1, 0, 3, 0, 120, 20, 3, 0, 0, 2},
    {(int32_t)0x03991056u, 1, 0, 1, 7, 100, 10, 3, 0, 0, 2},
    {(int32_t)0x1B4B391Fu, 1, 2, 1, 9, 100, 10, 3, 0, 0, 2},
    {(int32_t)0x17D5A557u, 1, 2, 1, 1, 100, 10, 3, 0, 0, 2},
    {(int32_t)0x17D5A557u, 1, 2, 1, 1, 100, 10, 3, 0, 0, 2},
    {(int32_t)0x94CFBCC0u, 1, 0, 1, 7, 100, 10, 3, 0, 0, 2},
    {(int32_t)0x9B7FD89Eu, 1, 0, 1, 7, 100, 10, 3, 0, 0, 2},
    {(int32_t)0xF2F968C9u, 1, 0, 0, 0, 0, 0, 3, 0, 0, 2},
    {(int32_t)0x880F7EA3u, 1, 0, 1, 0, 100, 60, 3, 1, 0, 2},
    {(int32_t)0x96936A6Du, 1, 0, 1, 0, 100, 60, 3, 1, 0, 2},
    {(int32_t)0x89D94972u, 1, 0, 2, 8, 105, 50, 3, 1, 0, 2},
    {(int32_t)0x876A6F55u, 1, 0, 2, 7, 105, 50, 3, 1, 0, 2},
    {(int32_t)0x876A6F55u, 1, 0, 2, 7, 105, 50, 3, 1, 0, 2},
    {(int32_t)0x373E3044u, 1, 0, 2, 7, 105, 50, 3, 1, 0, 2},
    {(int32_t)0xF74DBFE3u, 1, 0, 2, 7, 105, 50, 3, 1, 0, 2},
    {(int32_t)0xB3DDFF24u, 1, 0, 2, 7, 105, 50, 3, 1, 0, 2},
    {(int32_t)0x2231863Au, 1, 0, 0, 0, 0, 0, 3, 1, 0, 2},
    {(int32_t)0xB3DDFF24u, 1, 0, 2, 7, 105, 50, 3, 1, 0, 2},
    {(int32_t)0x876A6F55u, 1, 0, 2, 7, 105, 50, 3, 1, 0, 2},
    {(int32_t)0x2231863Au, 1, 0, 0, 0, 0, 0, 3, 1, 0, 2},
    {(int32_t)0xBCB22381u, 1, 0, 1, 0, 100, 60, 3, 1, 1, 2},
    {(int32_t)0x27A2D726u, 1, 0, 2, 8, 105, 50, 3, 1, 1, 2},
    {(int32_t)0x4FB9A1C9u, 1, 0, 2, 7, 105, 50, 3, 1, 1, 2},
    {(int32_t)0x4FB9A1C9u, 1, 0, 2, 7, 105, 50, 3, 1, 1, 2},
    {(int32_t)0x0E2CCF29u, 1, 0, 2, 8, 105, 50, 3, 1, 1, 2},
    {(int32_t)0x45341085u, 1, 0, 2, 8, 105, 50, 3, 1, 1, 2},
    {(int32_t)0x45341085u, 1, 0, 2, 8, 105, 50, 3, 1, 1, 2},
    {(int32_t)0xCED46A32u, 1, 0, 2, 7, 105, 50, 3, 1, 1, 2},
    {(int32_t)0xCED46A32u, 1, 0, 2, 7, 105, 50, 3, 1, 1, 2},
    {(int32_t)0x017715E8u, 1, 0, 1, 0, 100, 60, 3, 1, 1, 2},
    {(int32_t)0x45341085u, 1, 0, 2, 8, 105, 50, 3, 1, 1, 2},
    {(int32_t)0x45341085u, 1, 0, 2, 8, 105, 50, 3, 1, 1, 2},
    {(int32_t)0x762A88B2u, 1, 0, 2, 8, 105, 50, 3, 1, 3, 3},
    {(int32_t)0x69C2FF75u, 1, 0, 2, 8, 105, 50, 3, 1, 1, 3},
    {(int32_t)0x5FE6C2D5u, 1, 2, 1, 1, 100, 10, 3, 1, 1, 3},
    {(int32_t)0x2AF1A677u, 1, 0, 2, 8, 105, 50, 3, 1, 3, 2},
    {(int32_t)0x4A90EF4Bu, 1, 0, 0, 0, 0, 0, 1, 1, 3, 2},
    {(int32_t)0xA8F0E607u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x46B47F8Cu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x7FE3609Bu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xB36E40A8u, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xF96CF07Fu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xBA43ADFCu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xDCD7D57Fu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xEE74AD9Cu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x465CF57Fu, 1, 4, 0, 0, 0, 0, 2, 1, 0, 1},
    {(int32_t)0x5CABF84Bu, 1, 2, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x1B60D215u, 1, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x8F64C592u, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xFC14FF79u, 0, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xFFC26177u, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xC16FC344u, 0, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x33B4AA2Cu, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xB202FFCAu, 1, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xC9612C78u, 1, 0, 0, 0, 0, 0, 1, 1, 0, 1},
    {(int32_t)0xA2AD9532u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xD3D9A889u, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x055F8C12u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x4AF8D571u, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xEC80E3E6u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x4A965DB5u, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xA3E3C5EAu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xA616C768u, 1, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x9D0971C8u, 1, 4, 0, 0, 0, 0, 2, 1, 0, 1},
    {(int32_t)0x7DFDD8FDu, 1, 2, 1, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x6FB0485Au, 0, 0, 1, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xB777ABCEu, 1, 2, 2, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xC9F0FF6Du, 0, 0, 2, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xBB19D25Bu, 1, 2, 2, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x80D63E00u, 0, 0, 2, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x38777784u, 1, 2, 2, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x73172397u, 0, 0, 2, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x08766B09u, 1, 0, 0, 0, 0, 0, 3, 1, 0, 1},
    {(int32_t)0x37554AC9u, 1, 2, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0xE5F7802Au, 0, 0, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x72D90909u, 1, 2, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x3C15D2EAu, 0, 0, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0xFE9993F9u, 1, 2, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x7FBCF192u, 0, 0, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x9FA38BADu, 1, 2, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x38925A6Eu, 0, 0, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x043DC8EEu, 1, 0, 0, 0, 0, 0, 1, 1, 0, 1},
    {(int32_t)0x9380B8D8u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xC66EA01Bu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x3B4950ECu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x640DAD7Fu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x6FFFDD80u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xF9DB4D7Au, 1, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xDAADACE0u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x710449EBu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x9EC77284u, 1, 0, 0, 0, 0, 0, 1, 1, 0, 1},
    {(int32_t)0xED65A074u, 1, 2, 1, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x1D68A533u, 0, 0, 1, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x1DF4FEEBu, 1, 2, 2, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xEC040354u, 0, 0, 2, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x6F9C5D33u, 1, 2, 2, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xD9A5890Cu, 0, 0, 2, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x7DA23DBBu, 1, 2, 2, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xF0ECF8C4u, 0, 0, 2, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x88C39C7Bu, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1},
    {(int32_t)0x7CB9F805u, 1, 1, 1, 1, 100, 20, 0, 0, 0, 1},
    {(int32_t)0x80652CA8u, 1, 0, 1, 1, 100, 20, 0, 0, 0, 1},
    {(int32_t)0xEA3D1332u, 1, 1, 1, 1, 100, 20, 0, 0, 0, 1},
    {(int32_t)0x29329422u, 0, 0, 1, 1, 100, 20, 0, 0, 0, 1},
    {(int32_t)0x92990376u, 1, 1, 1, 1, 100, 20, 0, 0, 0, 1},
    {(int32_t)0xE80BDF46u, 0, 0, 1, 1, 100, 20, 0, 0, 0, 1},
    {(int32_t)0x45BB8C62u, 1, 1, 1, 1, 100, 20, 0, 0, 0, 1},
    {(int32_t)0x36765ED2u, 0, 0, 1, 1, 100, 20, 0, 0, 0, 1},
    {(int32_t)0x507F077Eu, 1, 4, 0, 0, 0, 0, 2, 1, 0, 1},
    {(int32_t)0x84830A53u, 1, 2, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x13024908u, 0, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xBB4B6833u, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xAEA1B1CCu, 0, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x555F6587u, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x4E055ED0u, 0, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x7F18ABC4u, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x691E5D2Bu, 0, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xD035E2FAu, 1, 0, 0, 0, 0, 0, 1, 1, 0, 1},
    {(int32_t)0x7639FB0Eu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xB81FB50Du, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x08FB4C8Eu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x26737BEDu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x4EDA892Eu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x73547ACDu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x2044B656u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x1AEF09FDu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x3F6C970Du, 1, 4, 0, 0, 0, 0, 2, 1, 0, 1},
    {(int32_t)0x506BA0B8u, 1, 2, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x7037B583u, 0, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xC0F96F6Du, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xC7E6BB0Au, 0, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x6B32A529u, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xF0134E17u, 1, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x8305160Fu, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xF1F53550u, 0, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x0AC26B3Fu, 1, 0, 0, 0, 0, 0, 1, 1, 0, 1},
    {(int32_t)0x429DE184u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x8553888Bu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x40F21541u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x4BD5D556u, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x688F5F98u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x5A285CA7u, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x05BD8EB0u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xAB8B258Fu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xDA536C70u, 1, 0, 2, 7, 105, 50, 1, 1, 0, 2},
    {(int32_t)0x9DAF7E67u, 1, 0, 3, 7, 105, 50, 1, 1, 0, 2},
    {(int32_t)0xBBEFCA90u, 1, 0, 1, 1, 105, 20, 1, 1, 0, 2},
    {(int32_t)0xF607A7A5u, 1, 1, 1, 1, 100, 20, 1, 0, 0, 2},
    {(int32_t)0x51FC3F01u, 1, 1, 2, 1, 100, 20, 1, 0, 0, 2},
    {(int32_t)0xB14970F4u, 1, 1, 2, 1, 100, 20, 1, 0, 0, 2},
    {(int32_t)0x51FC3F01u, 1, 1, 2, 1, 100, 20, 1, 0, 0, 2},
    {(int32_t)0x310EC967u, 1, 1, 1, 7, 100, 10, 1, 0, 0, 2},
    {(int32_t)0x0C2D012Au, 1, 0, 2, 1, 105, 20, 1, 0, 0, 2},
    {(int32_t)0x3204C14Bu, 1, 0, 2, 8, 105, 50, 1, 1, 0, 2},
};
#undef K

enum {
    LR_FN, LR_RESET, LR_PX, LR_A0 = LR_PX + 3, LR_TGT = LR_A0 + 3, LR_TX, LR_KIND = LR_TX + 3,
    LR_SIGHT, LR_DAMAGED, LR_FALLING, LR_FELL_LONG, LR_DT, LR_SPX, LR_HK = LR_SPX + 3, LR_HPX,
    LR_HF = LR_HPX + 3, LR_HW, LR_HSX, LR_ORD_T = LR_HSX + 3, LR_ORD_NAV, LR_SEED, LR_SST,
    LR_THR, LR_RS, LR_ORD_LEN, LR_ORD_NAV1, LR_ORD_NAV2
};

static const int32_t LR_NAV_POS[3][3] = {{8000, 30000, 600}, {20000, 20000, 300}, {-4000, 9000, 0}};
static const int32_t LR_NAV_DEV[3] = {640, 1280, 320};
static const int32_t LR_NAV_RAD[3] = {1600, 800, 3200};

static int lr_order(const ow_hy_order_list *l, const char *name)
{
    int32_t i;
    for (i = 0; i < l->count; i++)
        if (l->name[i] != NULL && strcmp(l->name[i], name) == 0)
            return (int)i;
    return -1;
}

/* As tools/emulate_laborer_rules.py records a step */
static void lr_record(const ow_hy_laborer *l, const ow_hy_actor *a, int32_t ret, int32_t draws,
                      int32_t r[LR_RECORD])
{
    const ow_hy_steer *st = &l->steer;
    int n = 0, k, i;
    r[n++] = ret;
    r[n++] = draws;
    r[n++] = a->brain.count;
    for (k = 0; k < 5; k++) {
        const ow_hy_entry *e = &a->brain.entry[k];
        if (k < a->brain.count) {
            r[n++] = a->brain.state[k];
            r[n++] = a->brain.priority[k];
            r[n++] = a->brain.tag[k];
            for (i = 0; i < 3; i++)
                r[n++] = e->vel[i];
            r[n++] = e->turn_rate;
            r[n++] = e->rate;
            for (i = 0; i < 3; i++)
                r[n++] = e->ang[i];
            r[n++] = e->duration;
        } else {
            for (i = 0; i < 12; i++)
                r[n++] = 0;
        }
    }
    r[n++] = l->f168;
    r[n++] = l->facing_target;
    for (i = 0; i < 3; i++)
        r[n++] = l->nav_pos[i];
    for (i = 0; i < 3; i++)
        r[n++] = l->hunt_point[i];
    r[n++] = l->hunt_frames;
    r[n++] = l->hunt_wait;
    r[n++] = l->hunt_kind;
    for (i = 0; i < 3; i++)
        r[n++] = l->hunt_seen_at[i];
    r[n++] = a->body.mode;
    r[n++] = l->en17c;
    r[n++] = l->en180;
    r[n++] = l->en184;
    r[n++] = st->active;
    r[n++] = st->mode;
    /* where the steering's +0x34 points, as the tool sorts it: 1 the hunt's
     * point, 2 a nav point, 3 with 1 the player */
    if (l->steer_target == 3u && l->steer_tkind == 4) {
        r[n++] = 2;
        r[n++] = l->steer_tidx;
    } else if (l->steer_target == 3u) {
        r[n++] = 3;
        r[n++] = (l->steer_tkind == 1) ? 1 : 0;
    } else {
        r[n++] = l->steer_target;
        r[n++] = (l->steer_target == 2u) ? l->steer_nav : 0;
    }
    r[n++] = st->frames;
    r[n++] = st->duration;
    r[n++] = st->state;
    r[n++] = st->avoid;
    r[n++] = st->avoid_step;
    r[n++] = st->side;
    r[n++] = st->probe;
    for (i = 0; i < 3; i++)
        r[n++] = st->heading[i];
    for (i = 0; i < 3; i++)
        r[n++] = st->point[i];
    r[n++] = (l->target == 1 || l->target == 4) ? l->target : (l->target != 0) ? 5 : 0;
    r[n++] = (l->target == 4) ? l->target_actor : 0;
    r[n++] = l->route_step;
}

#define LR_FNV_START 0x811C9DC5u

static uint32_t lr_fnv_more(uint32_t h, const int32_t *v, int n)
{
    int i, b;
    for (i = 0; i < n; i++)
        for (b = 0; b < 4; b++)
            h = (h ^ (((uint32_t)v[i] >> (8 * b)) & 0xFFu)) * 0x01000193u;
    return h;
}

static uint32_t lr_fnv(const int32_t *v, int n) { return lr_fnv_more(LR_FNV_START, v, n); }

static void lr_set(int32_t *dst, int32_t v)
{
    if (v != INT32_MIN)
        *dst = v;
}

static void test_rules_vs_original(void)
{
    ow_unit_setup_vals vals;
    ow_hy_laborer l;
    ow_hy_actor a;
    ow_hy_world w;
    ow_hy_rule_ctx c;
    ow_hy_rule_fn fns[10];
    uint32_t seed = 0x13572468u;
    uint8_t kind_da = 0;
    int16_t tidx = 0;
    int32_t tpos[3] = {0, 0, 0}, rec[LR_RECORD], v;
    int hunt, hold, fire, sd, att, flee, i, k, bad = 0;

    memset(&vals, 0, sizeof vals);
    vals.f1bc = 21;  /* tools/emulate_laborer_rules.py's F1BC, F1C0, F1C8, F1CC */
    vals.f1c0 = 23;
    vals.f1c8 = 26;
    vals.f1cc = 250;
    memset(&a, 0, sizeof a);
    ow_hy_brain_reset(&a.brain);
    ow_hy_laborer_init(&l, &vals, 1, 8);
    memset(&w, 0, sizeof w);
    w.player_pos = tpos;
    w.target_kind = &kind_da;
    w.target_index = &tidx;
    w.nav_pos = LR_NAV_POS;
    w.nav_deviation = LR_NAV_DEV;
    w.nav_radius = LR_NAV_RAD;
    w.nav_count = 3;
    w.order.command = 5;
    c.l = &l;
    c.a = &a;
    c.w = &w;
    c.seed = &seed;
    hunt = lr_order(&l.orders, "hunt");
    hold = lr_order(&l.orders, "hold");
    fire = lr_order(&l.orders, "fire");
    sd = lr_order(&l.orders, "search and destroy");
    att = lr_order(&l.orders, "attack");
    flee = lr_order(&l.orders, "flee");
    CHECK(hunt >= 0 && hold >= 0 && fire >= 0 && sd >= 0 && att >= 0 && flee >= 0 &&
              l.o184.count == 1 && l.p180.count == 1,
          "laborer_setup's Hunt, Hold, Fire On, Search & Destroy, Attack, Flee, hunt and cliff rules "
          "are registered");
    if (hunt < 0 || hold < 0 || fire < 0 || sd < 0 || att < 0 || flee < 0 || l.o184.count != 1 ||
        l.p180.count != 1)
        return;
    fns[0] = l.o184.cond[0];
    fns[1] = l.o184.run[0];
    fns[2] = l.o184.end[0];
    fns[3] = l.orders.run[hunt];
    fns[4] = l.orders.run[hold];
    fns[5] = l.p180.fn[0];
    fns[6] = l.orders.run[fire];
    fns[7] = l.orders.run[sd];
    fns[8] = l.orders.run[att];
    fns[9] = l.orders.run[flee];
    for (i = 0; i < LR_STEPS; i++) {
        const int32_t *s = lr_steps[i];
        int32_t d0, ret;
        if (s[LR_RESET] == 1)
            ow_hy_brain_reset(&a.brain);
        for (k = 0; k < 3; k++) {
            lr_set(&a.pos[k], s[LR_PX + k]);
            if (s[LR_A0 + k] != INT32_MIN)
                a.ang[k] = (int16_t)s[LR_A0 + k];
            lr_set(&tpos[k], s[LR_TX + k]);
            lr_set(&l.steer.point[k], s[LR_SPX + k]);
            lr_set(&l.hunt_point[k], s[LR_HPX + k]);
            lr_set(&l.hunt_seen_at[k], s[LR_HSX + k]);
        }
        if (s[LR_TGT] != INT32_MIN)
            l.target = s[LR_TGT] ? 1 : 0;
        if (s[LR_KIND] != INT32_MIN)
            kind_da = (uint8_t)s[LR_KIND];
        lr_set(&l.sight, s[LR_SIGHT]);
        if (s[LR_DAMAGED] != INT32_MIN)
            l.damaged = (uint8_t)s[LR_DAMAGED];
        if (s[LR_FALLING] != INT32_MIN)
            a.falling = (uint8_t)s[LR_FALLING];
        lr_set(&a.fell_long, s[LR_FELL_LONG]);
        lr_set(&w.dt_ticks, s[LR_DT]);
        if (s[LR_HK] != INT32_MIN)
            l.hunt_kind = (uint8_t)s[LR_HK];
        lr_set(&l.hunt_frames, s[LR_HF]);
        lr_set(&l.hunt_wait, s[LR_HW]);
        if (s[LR_ORD_T] != INT32_MIN) {
            w.order.target = (uint8_t)s[LR_ORD_T];
            w.order.nav[0] = (uint8_t)s[LR_ORD_NAV];
        }
        if (s[LR_SEED] != INT32_MIN)
            seed = (uint32_t)s[LR_SEED];
        if (s[LR_ORD_LEN] != INT32_MIN)
            w.order.len = (uint8_t)s[LR_ORD_LEN];
        if (s[LR_ORD_NAV1] != INT32_MIN)
            w.order.nav[1] = (uint8_t)s[LR_ORD_NAV1];
        if (s[LR_ORD_NAV2] != INT32_MIN)
            w.order.nav[2] = (uint8_t)s[LR_ORD_NAV2];
        if (s[LR_THR] != INT32_MIN)
            l.threatened = (uint8_t)s[LR_THR];
        if (s[LR_RS] != INT32_MIN)
            l.route_step = (int8_t)s[LR_RS];
        lr_set(&l.steer.state, s[LR_SST]);
        a.body.mode = 7;
        d0 = l.draws;
        ret = fns[s[LR_FN]](&c);
        lr_record(&l, &a, ret, l.draws - d0, rec);
        v = (int32_t)lr_fnv(rec, LR_RECORD);
        if (v != lr_expect[i][0]) {
            if (bad++ < 4)
                fprintf(stderr,
                        "  rule step %d (rule %d): result %d draws %d count %d top %d/%d/%d kind %d "
                        "steering %d/%d/%d, the original's %d %d %d %d/%d/%d %d %d/%d/%d\n",
                        i, (int)s[LR_FN], (int)rec[0], (int)rec[1], (int)rec[2], (int)rec[3],
                        (int)rec[4], (int)rec[5], (int)rec[63 + 10], (int)rec[63 + 18],
                        (int)rec[63 + 19], (int)rec[63 + 20], (int)lr_expect[i][1],
                        (int)lr_expect[i][2], (int)lr_expect[i][3], (int)lr_expect[i][4],
                        (int)lr_expect[i][5], (int)lr_expect[i][6], (int)lr_expect[i][7],
                        (int)lr_expect[i][8], (int)lr_expect[i][9], (int)lr_expect[i][10]);
        }
    }
    CHECK(bad == 0, "Hunt, the hunt, Hold, Fire On, Search & Destroy, Attack, Flee and the cliff rule match "
                    "the original on every step");
}

/* tools/emulate_laborer_rules.py EXE --assassin. The old rule sees the
 * incoming route before it ends. Its steering survives the stack clear. */
static void test_assassin_route(void)
{
    static const uint32_t expected[] = {
        0x90D42C14u, 0x5F5BE233u, 0x4B5F00A3u, 0x6C813169u, 0x28460B48u, 0x718970EAu,
        0xF7E7958Du, 0x562DFD59u, 0xC7F97EFDu, 0xF46D0ECCu
    };
    ow_unit_setup_vals vals;
    ow_hy_laborer l;
    ow_hy_actor a;
    ow_hy_world w;
    ow_hy_rule_ctx c;
    ow_hy_steer_env env;
    uint32_t seed = 0x13572468u;
    int32_t target[3] = {13000, 10000, 500}, rec[LR_RECORD];
    int hold, sd, i;

    memset(&vals, 0, sizeof vals);
    vals.f1bc = 21;
    vals.f1c0 = 23;
    vals.f1c8 = 26;
    vals.f1cc = 568;
    memset(&a, 0, sizeof a);
    ow_hy_brain_reset(&a.brain);
    ow_hy_assassin_init(&l, &vals, 1, 25);
    a.pos[0] = a.pos[1] = 10000;
    a.pos[2] = a.ang[2] = 500;
    a.body.mode = 7;
    l.target = 1;
    memset(&w, 0, sizeof w);
    w.player_pos = target;
    w.dt_ticks = 2;
    w.nav_pos = LR_NAV_POS;
    w.nav_deviation = LR_NAV_DEV;
    w.nav_radius = LR_NAV_RAD;
    w.nav_count = 3;
    w.order.command = 5;
    w.order.target = 5;
    c.l = &l;
    c.a = &a;
    c.w = &w;
    c.seed = &seed;
    hold = lr_order(&l.orders, "hold");
    sd = lr_order(&l.orders, "search and destroy");
    CHECK(hold >= 0 && sd >= 0, "walking assassin has Hold and Search & Destroy");
    if (hold < 0 || sd < 0)
        return;
    for (i = 0; i < (int)(sizeof expected / sizeof expected[0]); i++) {
        int32_t ret = 0, before = l.draws;
        if (i == 1) {
            w.order.command = 2;
            w.order.target = 3;
            w.order.len = 3;
            w.order.nav[0] = 2;
        }
        switch (i) {
        case 0:
        case 1: ret = l.orders.run[hold](&c); break;
        case 2: ret = l.orders.end[hold](&c); break;
        case 3:
            memset(&env, 0, sizeof env);
            env.seed = &seed;
            env.draws = &l.draws;
            env.dt_ticks = w.dt_ticks;
            ow_hy_steer_tick(&l.steer, &a, LR_NAV_POS[2], &env);
            break;
        case 4: ret = l.orders.cond[sd](&c); break;
        case 5: ret = l.orders.run[sd](&c); break;
        default:
            if (i == 6) {
                ow_hy_brain_reset(&a.brain);
                w.order.command = 5;
                w.order.target = 2;
                a.pos[0] = -4000;
                a.pos[1] = target[1] = 9000;
                a.pos[2] = target[2] = 0;
                a.ang[2] = 800;
                target[0] = -3680;
                seed = 0x13572468u;
            } else if (i == 7) {
                a.ang[2] = 0;
            } else if (i == 8) {
                l.target = 0;
            } else {
                l.target = 1;
                target[0] = 28001;
            }
            ret = l.orders.run[hold](&c);
            break;
        }
        lr_record(&l, &a, ret, l.draws - before, rec);
        if (lr_fnv(rec, LR_RECORD) != expected[i])
            fprintf(stderr, "assassin route step %d: got 0x%08X expected 0x%08X\n",
                    i, (unsigned)lr_fnv(rec, LR_RECORD), (unsigned)expected[i]);
        CHECK(lr_fnv(rec, LR_RECORD) == expected[i], "assassin route matches the original");
    }
}

/* tools/emulate_laborer_rules.py EXE --assassin-hunt. The condition
 * chooses a flank. Test both turns and the last two timeout checks. */
static void test_assassin_hunt(void)
{
    static const uint32_t expected[] = {
        0x0E9CCF09u, 0x19F5CC31u, 0x3E8F8321u, 0x14E9E715u,
        0xFEE5C985u, 0x64C3877Au, 0xA12CB870u
    };
    ow_unit_setup_vals vals;
    ow_hy_laborer l;
    ow_hy_actor a;
    ow_hy_world w;
    ow_hy_rule_ctx c;
    uint32_t seed = 1576125677u;
    uint8_t kind_da = 2;
    int32_t target[3] = {-15360, 3072, -10937}, rec[LR_RECORD];
    int registered, i;

    memset(&vals, 0, sizeof vals);
    vals.f1bc = 78;
    vals.f1c0 = 23;
    vals.f1c8 = 26;
    vals.f1cc = 568;
    ow_hy_assassin_init(&l, &vals, 1, 70);
    registered = l.o184.count == 1 && l.o184.cond[0] != NULL &&
                 l.o184.run[0] != NULL && l.o184.end[0] != NULL;
    CHECK(registered, "walking assassin registers all three hunt callbacks");
    if (!registered)
        return;
    l.target = 1;
    l.sight = 1;
    l.threatened = 1;
    l.steer.state = 0;
    l.steer.heading[2] = -838;
    memset(&a, 0, sizeof a);
    ow_hy_brain_reset(&a.brain);
    a.pos[0] = -20790;
    a.pos[1] = 16592;
    a.pos[2] = -10713;
    a.ang[2] = -1902;
    a.body.mode = 7;
    memset(&w, 0, sizeof w);
    w.player_pos = target;
    w.target_kind = &kind_da;
    w.dt_ticks = 2;
    c.l = &l;
    c.a = &a;
    c.w = &w;
    c.seed = &seed;
    for (i = 0; i < (int)(sizeof expected / sizeof expected[0]); i++) {
        int32_t ret, before = l.draws;
        uint32_t hash;
        if (i == 3) {
            ow_hy_brain_reset(&a.brain);
            l.steer.heading[2] = -2021;
        } else if (i == 5 || i == 6) {
            l.hunt_frames = (i == 5) ? 77 : 78;
        }
        if (i == 0)
            ret = l.o184.cond[0](&c);
        else if (i == 1 || i == 3)
            ret = l.o184.run[0](&c);
        else
            ret = l.o184.end[0](&c);
        lr_record(&l, &a, ret, l.draws - before, rec);
        hash = lr_fnv(rec, LR_RECORD);
        if (hash != expected[i])
            fprintf(stderr, "assassin hunt step %d: got 0x%08X expected 0x%08X\n",
                    i, (unsigned)hash, (unsigned)expected[i]);
        CHECK(hash == expected[i], "assassin hunt matches the original");
    }
}

/* The remaining --assassin-hunt records isolate each hunt kind, including
 * the two sides of the 0xAA turn threshold and arrival at a flank point. */
static void test_assassin_hunt_cases(void)
{
    static const struct {
        int32_t dy;
        uint8_t target_kind;
        int hp, sight;
        uint32_t seed;
        int16_t yaw, heading;
        int arrived;
        uint32_t hash[3];
    } cases[] = {
        {36000, 2, 70, 1, 1, 0, 0, 0, {0xBE712C22u, 0xC5A387DCu, 0x9D07B5CDu}},
        {25000, 2, 70, 1, 1, 0, 0, 0, {0x66A22F24u, 0xD0483BA5u, 0xC377BE15u}},
        {12000, 2, 70, 0, 1, 0, 171, 0, {0xB7CDCBDFu, 0x50131E7Au, 0x803D70CAu}},
        {12000, 2, 70, 1, 0, 0, -170, 0, {0x54F21EF4u, 0x70B6920Au, 0xE0111D3Au}},
        {12000, 2, 70, 1, 1576125677u, 0, 170, 0, {0x66E1F7C9u, 0x057014C0u, 0xECC4C450u}},
        {12000, 2, 70, 1, 1576125677u, 0, 200, 1, {0x059E1F0Bu, 0x93B78F0Cu, 0x1BF6476Bu}},
        {12000, 2, 70, 1, 1576125677u, 500, 0, 1, {0x6052C7C3u, 0x7904DEE7u, 0x27B68C77u}},
        {12000, 2, 23, 1, 1, 0, 0, 0, {0x76280D31u, 0xEDDB0AF7u, 0xB5379967u}},
        {12000, 1, 70, 1, 1, 0, -171, 0, {0x175CC576u, 0x172DCEC7u, 0x4D24AC97u}},
        {1000, 1, 70, 1, 1, 0, 0, 0, {0x5AEF4750u, 0xA382C7F7u, 0xF69280B9u}},
        {1000, 1, 70, 1, 1, 260, 0, 0, {0x5AEF4750u, 0x63FCE317u, 0x79086ED8u}}
    };
    size_t i;
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        ow_unit_setup_vals vals;
        ow_hy_laborer l;
        ow_hy_actor a;
        ow_hy_world w;
        ow_hy_rule_ctx c;
        uint32_t seed = cases[i].seed;
        uint8_t kind = cases[i].target_kind;
        int32_t target[3] = {5000, 5000 + cases[i].dy, 0}, rec[LR_RECORD];
        int k;
        memset(&vals, 0, sizeof vals);
        vals.f1bc = 78;
        vals.f1c8 = 26;
        vals.f1cc = 568;
        ow_hy_assassin_init(&l, &vals, 1, 70);
        l.hp = cases[i].hp;
        l.target = 1;
        l.sight = cases[i].sight;
        l.threatened = 1;
        l.steer.state = 0;
        l.steer.heading[2] = cases[i].heading;
        memset(&a, 0, sizeof a);
        ow_hy_brain_reset(&a.brain);
        a.pos[0] = a.pos[1] = 5000;
        a.ang[2] = cases[i].yaw;
        a.body.mode = 7;
        memset(&w, 0, sizeof w);
        w.player_pos = target;
        w.target_kind = &kind;
        w.dt_ticks = 2;
        c.l = &l;
        c.a = &a;
        c.w = &w;
        c.seed = &seed;
        for (k = 0; k < 3; k++) {
            int32_t ret, before = l.draws;
            uint32_t hash;
            if (k == 0)
                ret = l.o184.cond[0](&c);
            else if (k == 1) {
                if (cases[i].arrived)
                    memcpy(l.hunt_point, a.pos, sizeof l.hunt_point);
                ret = l.o184.run[0](&c);
            } else
                ret = l.o184.end[0](&c);
            lr_record(&l, &a, ret, l.draws - before, rec);
            hash = lr_fnv(rec, LR_RECORD);
            if (hash != cases[i].hash[k])
                fprintf(stderr, "hunt case %u step %d: got 0x%08X expected 0x%08X\n",
                        (unsigned)i, k, (unsigned)hash, (unsigned)cases[i].hash[k]);
            CHECK(hash == cases[i].hash[k], "assassin hunt branch matches the original");
        }
    }
}

/* tools/emulate_laborer_rules.py --mortar-hunt. At each step compare
 * the stack, steering, target, hunt state, return value and draw count. */
static void test_mortar_hunt_cases(void)
{
    static const struct {
        int32_t dy;
        uint8_t target_kind;
        int hp, sight;
        uint32_t seed;
        int16_t yaw, heading, rounds, change;
        uint32_t hash[3];
    } cases[] = {
        {36000, 2, 18, 1, 1, 0, 0, 3, 0, {0xA51C6FF5u, 0xAD7317D7u, 0xB65C71FAu}},
        {25000, 2, 18, 1, 1, 0, 227, 3, 0, {0xA29179ACu, 0x8ED708C6u, 0x8B35C3D6u}},
        {12000, 2, 18, 0, 1, 0, -228, 3, 0, {0x16F3B6C8u, 0xEF7A0740u, 0x2CD4B9D0u}},
        {12000, 2, 18, 1, 1, 0, 0, 3, 0, {0x9E264B04u, 0x610DFB0Eu, 0xF3712315u}},
        {12000, 2, 18, 1, 1, 227, 0, 3, 0, {0x9E264B04u, 0x610DFB0Eu, 0xF3712315u}},
        {12000, 2, 18, 1, 1, -228, 0, 3, 0, {0x9E264B04u, 0x3B9FE8DAu, 0xDFAC1F0Au}},
        {12000, 2, 18, 1, 1, 0, 228, 3, 1, {0x94C77420u, 0x1F9FFA3Du, 0x9BF9A950u}},
        {12000, 2, 18, 1, 1, 0, 0, 2, 0, {0x6586FBA4u, 0xF521EE1Bu, 0xBDBA52FEu}},
        {12000, 2, 6, 1, 1, 0, 0, 3, 0, {0x8E587D36u, 0x20512021u, 0xAC0CDE51u}},
        {12000, 1, 18, 1, 1, 0, -227, 3, 0, {0x06053C3Du, 0x079CB346u, 0x8EEAE116u}},
        {1000, 1, 18, 1, 1, 0, 0, 3, 0, {0x419A8B23u, 0xBBB337FCu, 0x0EC2F0BEu}},
        {1000, 1, 18, 1, 1, 260, 0, 3, 0, {0x419A8B23u, 0x7C2D531Cu, 0x5FB3B2ABu}},
        {12000, 2, 18, 1, 1, 0, 0, 3, 2, {0x9E264B04u, 0x610DFB0Eu, 0x8ABC2ECCu}},
        {12000, 2, 18, 1, 1, 0, 0, 3, 3, {0x9E264B04u, 0x610DFB0Eu, 0x8ABC2ECCu}}
    };
    size_t i;
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        ow_unit_setup_vals vals;
        ow_hy_laborer l;
        ow_hy_actor a;
        ow_hy_world w;
        ow_hy_rule_ctx c;
        uint32_t seed = cases[i].seed;
        uint8_t kind = cases[i].target_kind;
        int32_t target[3] = {5000, 5000 + cases[i].dy, 0}, rec[LR_RECORD];
        int k;
        memset(&vals, 0, sizeof vals);
        vals.f1bc = 21;
        vals.f1c8 = 26;
        vals.f1cc = 284;
        ow_hy_defender_init(&l, &vals, 1, 18, 1030);
        l.magazine = cases[i].rounds;
        l.hp = cases[i].hp;
        l.target = 1;
        l.sight = cases[i].sight;
        l.threatened = 1;
        l.steer.state = 0;
        l.steer.heading[2] = cases[i].heading;
        memset(&a, 0, sizeof a);
        ow_hy_brain_reset(&a.brain);
        a.pos[0] = a.pos[1] = 5000;
        a.ang[2] = cases[i].yaw;
        a.body.mode = 7;
        memset(&w, 0, sizeof w);
        w.player_pos = target;
        w.target_kind = &kind;
        w.dt_ticks = 2;
        c.l = &l;
        c.a = &a;
        c.w = &w;
        c.seed = &seed;
        for (k = 0; k < 3; k++) {
            int32_t ret, before = l.draws;
            uint32_t hash;
            if (k == 0)
                ret = l.o184.cond[0](&c);
            else if (k == 1) {
                if (cases[i].change == 1) l.sight = 0;
                ret = l.o184.run[0](&c);
            } else {
                if (cases[i].change == 2) l.magazine = 0;
                if (cases[i].change == 3) target[1] += 1650;
                ret = l.o184.end[0](&c);
            }
            lr_record(&l, &a, ret, l.draws - before, rec);
            hash = lr_fnv(rec, LR_RECORD);
            if (hash != cases[i].hash[k])
                fprintf(stderr, "mortar hunt case %u step %d: got 0x%08X expected 0x%08X\n",
                        (unsigned)i, k, (unsigned)hash, (unsigned)cases[i].hash[k]);
            CHECK(hash == cases[i].hash[k], "mortar hunt branch matches the original");
        }
    }
}

/* Hold of the laborer, the defenders and the walking assassin on the same
 * script, and the defenders' Freeze, against the original's
 * (tools/emulate_laborer_rules.py EXE --hold). */
#define K INT32_MIN
#include "hy_hold_golden.h"
#undef K

enum {
    HO_RESET, HO_TOP, HO_PX, HO_A0 = HO_PX + 3, HO_TGT = HO_A0 + 3, HO_TX, HO_DT = HO_TX + 3, HO_HK,
    HO_NP, HO_HPX, HO_ORD_T = HO_HPX + 3, HO_ORD_NAV, HO_SEED, HO_SST, HO_H0, HO_H2, HO_E17C, HO_E180,
    HO_E184, HO_FIELDS
};

static void hold_byte(uint8_t *dst, int32_t v)
{
    if (v != INT32_MIN)
        *dst = (uint8_t)v;
}

static void hold_vals(ow_unit_setup_vals *vals)
{
    memset(vals, 0, sizeof *vals);
    vals->f1bc = 21; /* F1BC, F1C0, F1C8, F1CC of the tool */
    vals->f1c0 = 23;
    vals->f1c8 = 26;
    vals->f1cc = 250;
}

static int hold_replay(const char *name, ow_hy_laborer *l, const uint32_t *want)
{
    ow_hy_actor a;
    ow_hy_world w;
    ow_hy_rule_ctx c;
    uint32_t seed = 0x13572468u;
    int32_t tpos[3] = {0, 0, 0}, rec[LR_RECORD + 1];
    int hold = lr_order(&l->orders, "hold"), i, k, bad = 0;

    CHECK(sizeof hold_steps[0] / sizeof hold_steps[0][0] == HO_FIELDS, "the fixture's fields");
    if (hold < 0)
        return -1;
    memset(&a, 0, sizeof a);
    ow_hy_brain_reset(&a.brain);
    memset(&w, 0, sizeof w);
    w.player_pos = tpos;
    w.nav_pos = LR_NAV_POS;
    w.nav_deviation = LR_NAV_DEV;
    w.nav_radius = LR_NAV_RAD;
    w.nav_count = 3;
    w.order.command = 5;
    /* the tool's actor before the first step */
    ow_hy_steer_init(&l->steer, 0x80);
    c.l = l;
    c.a = &a;
    c.w = &w;
    c.seed = &seed;
    for (i = 0; i < HOLD_STEPS; i++) {
        const int32_t *s = hold_steps[i];
        int32_t before, ret;
        uint32_t hash;
        if (s[HO_RESET] == 1)
            ow_hy_brain_reset(&a.brain);
        if (s[HO_TOP] != INT32_MIN) {
            ow_hy_entry e;
            ow_hy_entry_clear(&e);
            ow_hy_behavior_push(&a.brain, s[HO_TOP], 110, 77, &e);
        }
        for (k = 0; k < 3; k++) {
            lr_set(&a.pos[k], s[HO_PX + k]);
            if (s[HO_A0 + k] != INT32_MIN)
                a.ang[k] = (int16_t)s[HO_A0 + k];
            lr_set(&tpos[k], s[HO_TX + k]);
            lr_set(&l->hunt_point[k], s[HO_HPX + k]);
        }
        if (s[HO_TGT] != INT32_MIN)
            l->target = s[HO_TGT] ? 1 : 0;
        lr_set(&w.dt_ticks, s[HO_DT]);
        hold_byte(&l->hunt_kind, s[HO_HK]);
        hold_byte(&l->new_post, s[HO_NP]);
        hold_byte(&w.order.target, s[HO_ORD_T]);
        hold_byte(&w.order.nav[0], s[HO_ORD_NAV]);
        if (s[HO_SEED] != INT32_MIN)
            seed = (uint32_t)s[HO_SEED];
        lr_set(&l->steer.state, s[HO_SST]);
        if (s[HO_H0] != INT32_MIN)
            l->steer.heading[0] = (int16_t)s[HO_H0];
        if (s[HO_H2] != INT32_MIN)
            l->steer.heading[2] = (int16_t)s[HO_H2];
        hold_byte(&l->en17c, s[HO_E17C]);
        hold_byte(&l->en180, s[HO_E180]);
        hold_byte(&l->en184, s[HO_E184]);
        a.body.mode = 7;
        before = l->draws;
        ret = l->orders.run[hold](&c);
        lr_record(l, &a, ret, l->draws - before, rec);
        rec[LR_RECORD] = l->new_post;
        hash = lr_fnv(rec, LR_RECORD + 1);
        if (hash != want[i] && bad++ < 4) {
            fprintf(stderr, "  %s Hold step %d:", name, i);
            for (k = 0; k <= LR_RECORD; k++)
                fprintf(stderr, " %d", (int)rec[k]);
            fprintf(stderr, "\n");
        }
    }
    return bad;
}

static void test_hold_cases(void)
{
    ow_unit_setup_vals vals;
    ow_hy_laborer l;
    int32_t types[3] = {1030, 1090, 1110};
    int i;
    hold_vals(&vals);
    ow_hy_laborer_init(&l, &vals, 1, 8);
    CHECK(l.new_post == 1 && l.hunt_kind == 1, "a laborer starts with a post to draw");
    CHECK(hold_replay("laborer", &l, hold_laborer) == 0, "the laborer's Hold matches the original on every step");
    for (i = 0; i < 3; i++) {
        ow_hy_defender_init(&l, &vals, 1, 18, types[i]);
        CHECK(l.new_post == 1 && l.hunt_kind == 1, "a defender starts with a post to draw");
        CHECK(hold_replay("defender", &l, hold_defender) == 0,
              "the defenders' Hold matches the original on every step");
    }
    ow_hy_assassin_init(&l, &vals, 1, 70);
    CHECK(l.new_post == 1 && l.hunt_kind == 1, "an assassin starts with a post to draw");
    CHECK(hold_replay("assassin", &l, hold_assassin) == 0,
          "the walking assassin's Hold matches the original on every step");
}

/* ---- the order rules of every ground class -------------------------------- */

#include "hy_orders_golden.h"

static uint32_t g_scene_seed;

static int32_t sc_pick(int32_t n)
{
    g_scene_seed = g_scene_seed * 0x41C64E6Du + 0x3039u;
    return (int32_t)((g_scene_seed >> 16) & 0x7FFFu) % n;
}

static int32_t sc_span(int32_t n) { return sc_pick(2 * n + 1) - n; }

/* One order rule on the scenes of order_scene in tools/emulate_laborer_rules.py,
 * drawn in the same order. With OW_HY_ROWS set it prints each record as the
 * tool's --orders --rows does, to be compared with diff. */
static uint32_t orders_replay(ow_hy_laborer *l, ow_hy_rule_fn run, int32_t type, const char *name)
{
    static const int32_t tops[9] = {-1, -1, 0, 1, 7, 8, 9, 10, 11}, targets[3] = {2, 3, 5};
    static const int32_t near_nav[3] = {200, 1500, 9000}, near_actor[3] = {700, 5000, 16000};
    static const int32_t kinds[4] = {0, 1, 1, 3};
    static const int32_t reaches[4] = {0xC80, 0xC81, 0x7D00, 0x7D01};
    static const int16_t edges[12] = {0, 1, 0x38, 0x39, -0x38, -0x39, 0xE2, 0xE3, 0xE4, -0xE2, -0xE3, -0xE4};
    const int rows = getenv("OW_HY_ROWS") != NULL;
    ow_hy_actor a;
    ow_hy_world w;
    ow_hy_rule_ctx c;
    uint32_t seed = 0, h = LR_FNV_START;
    int32_t tpos[3] = {0, 0, 0}, rec[LR_RECORD + 1];
    int scene, step, k;

    memset(&a, 0, sizeof a);
    ow_hy_brain_reset(&a.brain);
    memset(&w, 0, sizeof w);
    w.player_pos = tpos;
    w.nav_pos = LR_NAV_POS;
    w.nav_deviation = LR_NAV_DEV;
    w.nav_radius = LR_NAV_RAD;
    w.nav_count = 3;
    w.order.command = 5;
    c.l = l;
    c.a = &a;
    c.w = &w;
    c.seed = &seed;
    g_scene_seed = ORDER_SEED;
    for (scene = 0; scene < ORDER_SCENES; scene++) {
        const int32_t *nav;
        int32_t top, d, far, lost, lined_up;
        if (sc_pick(2))
            ow_hy_brain_reset(&a.brain);
        top = tops[sc_pick(9)];
        if (top >= 0) {
            ow_hy_entry e;
            ow_hy_entry_clear(&e);
            ow_hy_behavior_push(&a.brain, top, 110, 77, &e);
        }
        w.order.target = (uint8_t)targets[sc_pick(3)];
        w.order.len = (uint8_t)(1 + sc_pick(3));
        for (k = 0; k < 3; k++)
            w.order.nav[k] = (uint8_t)sc_pick(3);
        l->route_step = (int8_t)sc_pick(w.order.len);
        nav = LR_NAV_POS[w.order.nav[l->route_step]];
        d = near_nav[sc_pick(3)];
        a.pos[0] = nav[0] + sc_span(d);
        a.pos[1] = nav[1] + sc_span(d);
        a.pos[2] = nav[2] + sc_span(100);
        a.ang[0] = (int16_t)sc_span(60);
        a.ang[1] = (int16_t)sc_span(60);
        a.ang[2] = (int16_t)sc_span(2047);
        l->target = sc_pick(4) != 0;
        d = near_actor[sc_pick(3)];
        far = 1 + sc_pick(3);
        tpos[0] = a.pos[0] + far * sc_span(d);
        tpos[1] = a.pos[1] + far * sc_span(d);
        tpos[2] = a.pos[2] + sc_span(300);
        l->threatened = (uint8_t)sc_pick(2);
        w.dt_ticks = 1 + sc_pick(4);
        l->hunt_kind = (uint8_t)kinds[sc_pick(4)];
        l->new_post = (uint8_t)sc_pick(2);
        for (k = 0; k < 3; k++)
            l->hunt_point[k] = nav[k] + sc_span(1200);
        for (k = 0; k < 3; k++)
            l->steer.point[k] = nav[k] + sc_span(3000);
        l->steer.state = sc_pick(3);
        lost = sc_pick(8) == 0;
        l->steer.heading[0] = lost ? -1 : (int16_t)sc_span(60);
        l->steer.heading[2] = lost ? -1 : (int16_t)sc_span(2047);
        l->en17c = (uint8_t)sc_pick(2);
        l->en180 = (uint8_t)sc_pick(2);
        l->en184 = (uint8_t)sc_pick(2);
        l->f168 = (uint8_t)sc_pick(2);
        l->facing_target = sc_pick(2);
        seed = (uint32_t)sc_pick(0x8000) << 16;
        seed |= (uint32_t)sc_pick(0x8000);
        lined_up = sc_pick(3) == 0;
        if (lined_up) { /* the nav point due north, the target north or south */
            int32_t reach;
            a.pos[0] = tpos[0] = nav[0];
            a.pos[1] = nav[1] - 400 - sc_pick(9000);
            reach = 200 + sc_pick(20000);
            k = sc_pick(5);
            if (k < 4)
                reach = reaches[k];
            tpos[1] = a.pos[1] + (sc_pick(2) ? reach : -reach);
            tpos[2] = a.pos[2];
            l->steer.heading[0] = l->steer.heading[2] = 0;
            a.ang[2] = edges[sc_pick(12)];
        }
        for (step = 0; step < ORDER_STEPS; step++) {
            int32_t before = l->draws, ret;
            if (step > 0 && lined_up) {
                a.ang[2] = edges[sc_pick(12)];
                l->steer.heading[2] = 0;
            } else if (step > 0) {
                a.ang[2] = (int16_t)sc_span(2047);
                l->steer.heading[2] = lost ? -1 : (int16_t)sc_span(2047);
                a.pos[0] = a.pos[0] + sc_span(60);
                a.pos[1] = a.pos[1] + sc_span(60);
            }
            a.body.mode = 7;
            ret = run(&c);
            lr_record(l, &a, ret, l->draws - before, rec);
            rec[LR_RECORD] = l->new_post;
            h = lr_fnv_more(h, rec, LR_RECORD + 1);
            if (rows) {
                printf("%d ", (int)type);
                for (k = 0; name[k] != '\0'; k++)
                    putchar(name[k] == ' ' ? '_' : name[k]);
                printf(" %d", scene * ORDER_STEPS + step);
                for (k = 0; k <= LR_RECORD; k++)
                    printf(" %d", (int)rec[k]);
                putchar('\n');
            }
        }
    }
    return h;
}

/* A class as its setup leaves it, with the tool's speeds */
static void orders_class(ow_hy_laborer *l, int32_t type)
{
    ow_unit_setup_vals vals;
    hold_vals(&vals);
    switch (type) {
    case 1020:
        ow_hy_laborer_init(l, &vals, 1, 8);
        break;
    case 1030:
    case 1090:
    case 1110:
        ow_hy_defender_init(l, &vals, 1, 18, type);
        break;
    case 1150:
    case 1160:
    case 1190:
    case 1230:
    case 1250:
    case 1260:
        ow_hy_ground_init(l, &vals, 1, 70, type);
        break;
    default: /* the three assassins */
        ow_hy_assassin_init(l, &vals, 1, 70);
        break;
    }
}

/* Every order rule a class registers, found by its name as the original's
 * setup registers it, gives the original's records on the scenes. */
static void test_class_orders(void)
{
    size_t i;
    int r;
    for (i = 0; i < sizeof order_golden / sizeof order_golden[0]; i++) {
        const int32_t type = order_golden[i].type;
        for (r = 0; r < ORDER_RULES; r++) {
            ow_hy_laborer l;
            char what[96];
            uint32_t have = 0u;
            int order;
            orders_class(&l, type);
            order = lr_order(&l.orders, order_names[r]);
            if (order >= 0)
                have = orders_replay(&l, l.orders.run[order], type, order_names[r]);
            snprintf(what, sizeof what, "type %d's rule \"%s\" matches the original on the scenes",
                     (int)type, order_names[r]);
            CHECK((order >= 0) == (order_golden[i].want[r] != 0u) && have == order_golden[i].want[r], what);
        }
    }
}

/* ---- the assassins' grab ------------------------------------------------- */

#include "hy_grab_golden.h"

typedef struct grab_log {
    int32_t hurt[2], sound[2], hurts, sounds;
    int dies;
} grab_log;

static int grab_hurt(void *user, int32_t damage, int32_t least)
{
    grab_log *g = (grab_log *)user;
    if (g->hurts++ == 0) {
        g->hurt[0] = damage;
        g->hurt[1] = least;
    }
    return g->dies;
}

static void grab_sound(void *user, int32_t id)
{
    grab_log *g = (grab_log *)user;
    if (g->sounds < 2)
        g->sound[g->sounds] = id;
    g->sounds++;
}

/* The assassins' hunt run and end on the scenes of grab_scene in
 * tools/emulate_laborer_rules.py, drawn in the same order. */
static uint32_t grab_replay(ow_hy_laborer *l, int32_t type, int8_t height, int32_t *seized, int32_t *held)
{
    static const int32_t tops[9] = {-1, -1, 0, 1, 7, 8, 9, 10, 11}, hps[6] = {70, 70, 70, 70, 24, 23};
    static const int32_t scales[5] = {12, 20, 30, 35, 70};
    const int rows = getenv("OW_HY_ROWS") != NULL;
    ow_hy_actor a;
    ow_hy_world w;
    ow_hy_captive p;
    ow_hy_rule_ctx c;
    grab_log log;
    uint32_t seed = 0, h = LR_FNV_START;
    uint8_t kind_da = 0;
    int16_t tidx = 0;
    int32_t tpos[3] = {0, 0, 0}, rec[GRAB_RECORD], reach = height * 32 + 0xA0;
    int scene, step, k;

    CHECK(GRAB_RECORD == LR_RECORD + 26, "the fixture's record");
    *seized = *held = 0;
    memset(&a, 0, sizeof a);
    a.height = height;
    ow_hy_brain_reset(&a.brain);
    memset(&w, 0, sizeof w);
    memset(&p, 0, sizeof p);
    memset(&log, 0, sizeof log);
    p.hurt = grab_hurt;
    p.sound = grab_sound;
    p.user = &log;
    w.captive = &p;
    w.player_pos = tpos;
    w.target_kind = &kind_da;
    w.target_index = &tidx;
    w.nav_pos = LR_NAV_POS;
    w.nav_deviation = LR_NAV_DEV;
    w.nav_radius = LR_NAV_RAD;
    w.nav_count = 3;
    w.order.command = 5;
    l->target = 1;
    memset(&c, 0, sizeof c);
    c.l = l;
    c.a = &a;
    c.w = &w;
    c.seed = &seed;
    g_scene_seed = ORDER_SEED;
    for (scene = 0; scene < GRAB_SCENES; scene++) {
        int32_t top, near_by, far_off, dist, axis;
        if (sc_pick(2))
            ow_hy_brain_reset(&a.brain);
        top = tops[sc_pick(9)];
        if (top >= 0) {
            ow_hy_entry e;
            ow_hy_entry_clear(&e);
            ow_hy_behavior_push(&a.brain, top, 110, 77, &e);
        }
        for (k = 0; k < 3; k++)
            a.pos[k] = 10000 + sc_span(3000);
        a.ang[0] = (int16_t)sc_span(300);
        a.ang[1] = (int16_t)sc_span(300);
        a.ang[2] = (int16_t)sc_span(2047);
        l->hp = hps[sc_pick(6)];
        l->max_hp = 70;
        kind_da = sc_pick(8) ? 2 : 1;
        p.held = sc_pick(8) == 0;
        p.female = (uint8_t)sc_pick(2);
        log.dies = sc_pick(8) == 0;
        near_by = sc_pick(reach);
        far_off = reach + sc_pick(500);
        k = sc_pick(6);
        dist = k == 0 ? reach : k == 1 ? reach + 1 : k == 5 ? far_off : near_by;
        axis = sc_pick(3);
        if (sc_pick(2))
            dist = -dist;
        for (k = 0; k < 3; k++)
            p.pos[k] = a.pos[k] + (k == axis ? dist : 0);
        w.dt_ticks = 1 + sc_pick(4);
        c.scale = scales[sc_pick(5)];
        l->hunt_wait = 100 + sc_pick(100);
        near_by = sc_pick(100);
        k = sc_pick(4);
        l->hunt_frames = k == 0 ? 0 : k == 1 ? l->hunt_wait - 3 : k == 2 ? l->hunt_wait - 2 : near_by;
        l->steer.state = sc_pick(3);
        l->steer.heading[0] = (int16_t)sc_span(60);
        l->steer.heading[2] = (int16_t)sc_span(2047);
        l->sight = sc_pick(2);
        seed = (uint32_t)sc_pick(0x8000) << 16;
        seed |= (uint32_t)sc_pick(0x8000);
        l->holding = 0;
        for (step = 0; step < GRAB_STEPS; step++) {
            int32_t before = l->draws, drift[3];
            int hurt, end, edge, n = LR_RECORD;
            for (k = 0; k < 3; k++)
                drift[k] = sc_span(40);
            p.jet = sc_pick(12) == 0;
            a.falling = sc_pick(30) == 0;
            hurt = sc_pick(40) == 0;
            l->hunt_kind = (uint8_t)(sc_pick(20) ? 2 : sc_pick(6));
            edge = sc_pick(16);
            /* the player's tick, as far as the grab sees it */
            for (k = 0; k < 3; k++) {
                p.pos[k] += drift[k];
                p.vel[k] = 11 * drift[k];
                p.ang_vel[k] = 5 + k;
            }
            if (l->holding && edge < 2) { /* nearly there */
                memcpy(p.pos, l->hold_point, sizeof p.pos);
                p.pos[1] += 0xA0 + edge;
            } else if (l->holding && edge < 4) { /* nearly out of time */
                l->hold_frames = l->hold_limit - (edge == 2);
            }
            memcpy(tpos, p.pos, sizeof tpos);
            if (hurt)
                l->hp = 20;
            k = log.dies;
            memset(&log, 0, sizeof log);
            log.dies = k;
            a.body.mode = 7;
            k = l->o184.run[0](&c);
            lr_record(l, &a, k, l->draws - before, rec);
            rec[n++] = p.held;
            for (k = 0; k < 3; k++)
                rec[n++] = p.pos[k];
            for (k = 0; k < 3; k++)
                rec[n++] = p.vel[k];
            for (k = 0; k < 3; k++)
                rec[n++] = p.ang_vel[k];
            rec[n++] = l->holding;
            rec[n++] = l->captive;
            rec[n++] = l->hold_frames;
            rec[n++] = l->hold_limit;
            for (k = 0; k < 3; k++)
                rec[n++] = l->hold_point[k];
            for (k = 0; k < 2; k++)
                rec[n++] = log.hurt[k];
            for (k = 0; k < 2; k++)
                rec[n++] = log.sound[k];
            rec[n++] = log.hurts;
            rec[n++] = log.sounds;
            end = l->o184.end[0](&c);
            rec[n++] = end;
            rec[n++] = l->holding;
            rec[n++] = p.held;
            *seized += log.hurts;
            *held += l->holding;
            h = lr_fnv_more(h, rec, n);
            if (rows) {
                printf("%d grab %d", (int)type, scene * GRAB_STEPS + step);
                for (k = 0; k < n; k++)
                    printf(" %d", (int)rec[k]);
                putchar('\n');
            }
        }
    }
    return h;
}

/* 0x41B59C and 0x41C58C in the direct chase, for the three assassins. The
 * micro assassin is smaller, so its reach is shorter. */
static void test_assassin_grab(void)
{
    size_t i;
    for (i = 0; i < sizeof grab_golden / sizeof grab_golden[0]; i++) {
        ow_hy_laborer l;
        char what[80];
        int32_t seized, held;
        uint32_t have;
        orders_class(&l, grab_golden[i].type);
        have = grab_replay(&l, grab_golden[i].type, grab_golden[i].type == 1210 ? 6 : 10, &seized, &held);
        snprintf(what, sizeof what, "type %d's grab matches the original on the scenes",
                 (int)grab_golden[i].type);
        CHECK(have == grab_golden[i].want && seized == grab_golden[i].seized && held == grab_golden[i].held, what);
    }
}

static void test_defender_freeze(void)
{
    static const struct {
        int32_t type;
        const int16_t (*want)[6];
    } runs[] = {{1030, freeze_mortar}, {1090, freeze_missile}, {1110, freeze_small}};
    ow_unit_setup_vals vals;
    size_t r;
    int i;
    hold_vals(&vals);
    for (r = 0; r < sizeof runs / sizeof runs[0]; r++) {
        ow_hy_laborer l;
        int order, bad = 0;
        ow_hy_defender_init(&l, &vals, 1, 18, runs[r].type);
        order = lr_order(&l.orders, "freeze");
        CHECK(order == 8 && l.orders.count == 9, "the defenders register nine orders, Freeze last");
        if (order < 0)
            continue;
        for (i = 0; i < FREEZE_SEEDS; i++) {
            ow_hy_actor a;
            ow_hy_world w;
            ow_hy_rule_ctx c;
            uint32_t seed = freeze_seeds[i];
            const ow_hy_entry *e = &a.brain.entry[0];
            const int16_t *want = runs[r].want[i];
            memset(&a, 0, sizeof a);
            memset(&w, 0, sizeof w);
            ow_hy_brain_reset(&a.brain);
            w.order.command = 6;
            c.l = &l;
            c.a = &a;
            c.w = &w;
            c.seed = &seed;
            l.draws = 0;
            if (!l.orders.cond[order](&c) || l.orders.run[order](&c) != 1 || a.brain.count != 1 ||
                l.draws != want[0] || a.brain.state[0] != want[1] || a.brain.priority[0] != want[2] ||
                a.brain.tag[0] != want[3] || e->rate != want[4] || e->duration != want[5] ||
                l.orders.end[order](&c) != 0)
                bad++;
            w.order.command = 5;
            if (l.orders.cond[order](&c) || l.orders.end[order](&c) != 1 || a.brain.count != 0)
                bad++;
        }
        CHECK(bad == 0, "the defenders' Freeze matches the original from every generator state");
    }
}

/* 0x4283FC under emulation, Mik01's first dropship with a fixed pose,
 * clear ground, no target and a reset seed. The counters restart on
 * different ticks, including the extra step past zero on the return. */
static void test_dropship_hold(void)
{
    static const struct {
        uint32_t frame;
        int32_t pos[3];
        int16_t pitch, roll;
        int32_t draws;
        uint32_t seed;
    } cases[] = {
        {  1, {1000, 2000, 3000}, 100, -80,  0, 0x12345678u},
        {  2, {1002, 1998, 3008},  94, -76,  6, 0x7789FF42u},
        { 30, {1054, 1974, 3200},  24, -21,  6, 0x7789FF42u},
        { 44, {1026, 2002, 3088},  10,  -7,  6, 0x7789FF42u},
        { 45, {1024, 2000, 3080},   9,  -6,  8, 0x6AC77C90u},
        { 57, {1000, 1976, 2984},   0,   0, 10, 0x93BCCD8Eu},
        { 59, { 996, 1972, 2968},   0,   0, 12, 0xAFCFD1BCu},
        {116, { 954, 2002, 2944},   0,   0, 12, 0xAFCFD1BCu},
        {117, { 956, 2000, 2952},   0,   0, 14, 0x253C349Au},
    };
    ow_hy_laborer l;
    ow_hy_actor a;
    ow_hy_world w;
    uint32_t seed = 0x12345678u;
    size_t i;

    memset(&a, 0, sizeof a);
    memset(&w, 0, sizeof w);
    a.has_model = 1;
    a.height = 15;
    a.pos[0] = 1000;
    a.pos[1] = 2000;
    a.pos[2] = 3000;
    a.ang[0] = 100;
    a.ang[1] = -80;
    a.ang[2] = 700;
    ow_hy_body_reset(&a.body);
    ow_hy_bind_body(&a);
    ow_hy_flyer_behaviors(&a.brain);
    a.body.f44 = 1000;
    a.body.f48 = 341;
    a.body.f4c = 60;
    w.order.command = 5;
    w.order.target = 5;
    w.dt_ticks = 2;
    ow_hy_flyer_init(&l, NULL, 0, 60, 5012);
    l.phase = 4;
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        while (w.frame_count < cases[i].frame) {
            w.frame_count++;
            ow_hy_flyer_tick(&l, &a, &w, &seed, NULL, NULL, 20);
        }
        CHECK(l.orders.active && l.en17c == (w.frame_count > 1),
              "dropship selects Hold one update before running it");
        CHECK(l.draws == cases[i].draws && seed == cases[i].seed,
              "dropship hover draws only when an axis starts a trip");
        CHECK(!memcmp(a.pos, cases[i].pos, sizeof a.pos) &&
              !memcmp(a.model.pos, a.pos, sizeof a.pos) &&
              a.ang[0] == cases[i].pitch && a.ang[1] == cases[i].roll && a.ang[2] == 700,
              "dropship hover, leveling and model pose match the original");
        if (w.frame_count == 1) {
            /* Branch from the selection tick to test a moving dropship. */
            ow_hy_actor moving = a;
            ow_hy_laborer braking = l;
            ow_hy_world next = w;
            uint32_t brake_seed = seed;
            next.frame_count++;
            ow_hy_bind_body(&moving);
            moving.body.vel[0] = 30;
            moving.body.vel[1] = 80;
            moving.body.vel[2] = -40;
            ow_hy_flyer_tick(&braking, &moving, &next, &brake_seed, NULL, NULL, 20);
            CHECK(moving.body.vel[0] == 29 && moving.body.vel[1] == 79 &&
                  moving.body.vel[2] == -39 && brake_seed == 0x7789FF42u &&
                  moving.pos[0] == 1076 && moving.pos[1] == 2010 && moving.pos[2] == 2955,
                  "dropship Hold brakes residual velocity through the flyer stack");
        } else if (w.frame_count == 2) {
            CHECK(l.hover[0].limit == 27 && l.hover[1].limit == 28 && l.hover[2].limit == 21,
                  "dropship draws direction and length in Z, X, Y order");
        }
    }
    ow_hy_flyer_init(&l, NULL, 0, 60, 5012);
    a.has_model = 0;
    seed = 0x12345678u;
    w.frame_count = 1;
    ow_hy_flyer_tick(&l, &a, &w, &seed, NULL, NULL, 20);
    CHECK(l.draws == 1 && seed == 0x0B719151u && l.hover[0].fresh,
          "a model-less dropship draws its probe skip id before Hold runs");
}

/* What takes a flyer longer than the scenes of test_hydran_squads.c */
/* What is met on the way: 1 a solid, 5 the ground */
static int hidden(void *user, const int32_t a[3], const int32_t b[3], int *id)
{
    (void)a;
    (void)b;
    *id = 0;
    return *(const int *)user;
}

static void flyer_ready(ow_hy_laborer *l, ow_hy_actor *a, ow_hy_world *w, int32_t type, int32_t hp)
{
    static const int32_t at[3] = {1000, 2000, 3000}, player[3] = {1000, 8000, 3000};
    memset(a, 0, sizeof *a);
    memset(w, 0, sizeof *w);
    a->has_model = 1;
    memcpy(a->pos, at, sizeof a->pos);
    ow_hy_body_reset(&a->body);
    ow_hy_bind_body(a);
    ow_hy_flyer_behaviors(&a->brain);
    w->player_pos = w->listener_pos = player;
    w->dt_ticks = 2;
    w->frame_count = 1;
    ow_hy_flyer_init(l, NULL, 1, hp, type);
}

static void test_a_flyer_forgets(void)
{
    int behind = 0, i;
    uint32_t seed = 1u;
    ow_hy_laborer l;
    ow_hy_actor a;
    ow_hy_world w;
    flyer_ready(&l, &a, &w, 5028, 60);
    w.order.command = 5;
    w.ray_hit = hidden;
    w.ray_user = &behind;
    for (; !l.threatened && w.frame_count < 20u; w.frame_count++)
        ow_hy_flyer_tick(&l, &a, &w, &seed, NULL, NULL, 20);
    CHECK(l.threatened && l.sight && l.threat_frames == 0, "a flyer that sees its target is threatened");
    behind = 5; /* 0x433278 asks for a solid */
    for (i = 0; i < 50; i++, w.frame_count++)
        ow_hy_flyer_tick(&l, &a, &w, &seed, NULL, NULL, 20);
    CHECK(l.threatened && l.sight && l.threat_frames == 0, "the ground hides nobody from it");
    behind = 1;
    for (i = 0; i < 1504; i++, w.frame_count++) /* it looks in every fifth frame */
        ow_hy_flyer_tick(&l, &a, &w, &seed, NULL, NULL, 20);
    CHECK(l.threatened && !l.sight && l.threat_frames == 300, "and stays so for 300 looks in vain");
    ow_hy_flyer_tick(&l, &a, &w, &seed, NULL, NULL, 20);
    CHECK(!l.threatened && l.threat_frames == 300, "but no longer");
}

/* The flying assassin after a glider: hurt below half its hit points it flees
 * out of sight, where it gains one in every 26th frame (at two ticks each),
 * until it has three quarters of them again. */
static void test_a_flyer_recovers(void)
{
    int behind = 1, i, back = 0;
    uint32_t seed = 1u;
    uint8_t target_kind = 0;
    int16_t target_index = 0;
    static const int16_t ang[3] = {0, 0, 0};
    ow_hy_laborer l;
    ow_hy_actor a;
    ow_hy_world w;
    flyer_ready(&l, &a, &w, 1060, 50);
    l.hp = 24;
    w.order.command = 3;
    w.order_unit_is_player = 1;
    w.player_gliding = 1;
    w.player_ang = ang;
    w.target_kind = &target_kind;
    w.target_index = &target_index;
    w.ray_hit = hidden;
    w.ray_user = &behind;
    for (i = 0; i < 26 * 13; i++, w.frame_count++) {
        ow_hy_flyer_tick(&l, &a, &w, &seed, NULL, NULL, 20);
        if (i > 3) back += l.hunt_kind != 3;
    }
    CHECK(l.air_hunt && l.hp >= 36 && l.hp <= 37 && back <= 1, "a hurt flying assassin flees and recovers");
    for (i = 0; i < 26 * 4; i++, w.frame_count++)
        ow_hy_flyer_tick(&l, &a, &w, &seed, NULL, NULL, 20);
    CHECK(l.hp == 37 && l.hunt_kind != 3, "until it has three quarters of its hit points");
}

/* ---- the firing slots ---------------------------------------------------- */

#include "hy_shots_golden.h"

typedef struct shot_log {
    int full, shots;
    int32_t shot[7]; /* weapon, muzzle, angles */
} shot_log;

static int shot_launch(const ow_hy_world *w, const ow_hy_shot *shot)
{
    shot_log *g = (shot_log *)w->event_user;
    int k;
    g->shots++;
    g->shot[0] = shot->weapon;
    for (k = 0; k < 3; k++) {
        g->shot[1 + k] = shot->from[k];
        g->shot[4 + k] = shot->ang[k];
    }
    return !g->full;
}

static int32_t sc_gun_state(int32_t a, int32_t b, int32_t c, int32_t n)
{
    int32_t other = sc_pick(n), k = sc_pick(4);
    return k == 0 ? a : k == 1 ? b : k == 2 ? c : other;
}

/* A class's firing slot on the scenes of shot_scene in
 * tools/emulate_laborer_rules.py, drawn in the same order. */
static uint32_t shots_replay(ow_hy_laborer *l, int32_t type, int32_t *shots)
{
    static const int32_t hps[8] = {9, 9, 9, 9, 9, 9, 1, 0};
    const int rows = getenv("OW_HY_ROWS") != NULL;
    const int guns = l->second.capacity != 0 ? 2 : 1;
    const int32_t ranges[2] = {ow_weapon_get(l->primary)->range,
                               guns == 2 ? ow_weapon_get(l->second.weapon)->range : 0};
    ow_hy_actor a;
    ow_hy_world w;
    ow_hy_rule_ctx c;
    shot_log log;
    uint32_t seed = 0, h = LR_FNV_START;
    uint8_t kind_da = 2;
    int16_t tidx = 0;
    int32_t tpos[3], rec[SHOT_RECORD];
    int scene, step, k;

    *shots = 0;
    memset(&a, 0, sizeof a);
    memset(&w, 0, sizeof w);
    memset(&c, 0, sizeof c);
    w.player_pos = tpos;
    w.target_kind = &kind_da;
    w.target_index = &tidx;
    w.launch = shot_launch;
    w.event_user = &log;
    a.has_model = 1;
    c.l = l;
    c.a = &a;
    c.w = &w;
    c.seed = &seed;
    g_scene_seed = ORDER_SEED;
    for (scene = 0; scene < SHOT_SCENES; scene++) {
        l->second_in_use = (uint8_t)(guns == 2 && !l->flyer ? sc_pick(2) : 0);
        l->magazine = sc_gun_state(0, 1, l->capacity, l->capacity + 1);
        l->cooldown = sc_gun_state(0, 0, 1, 200);
        l->recharge = sc_pick(300);
        l->second.magazine = sc_gun_state(0, 1, l->second.capacity, l->second.capacity + 1);
        l->second.cooldown = sc_gun_state(0, 0, 1, 200);
        l->second.recharge = sc_pick(300);
        if (guns == 1)
            l->second.magazine = l->second.cooldown = l->second.recharge = 0;
        seed = (uint32_t)sc_pick(0x8000) << 16;
        seed |= (uint32_t)sc_pick(0x8000);
        for (step = 0; step < SHOT_STEPS; step++) {
            int32_t before = l->draws, reach, dist, axis;
            int n = 0;
            for (k = 0; k < 3; k++)
                a.pos[k] = 10000 + sc_span(3000);
            a.ang[0] = (int16_t)sc_span(300);
            a.ang[1] = (int16_t)sc_span(300);
            a.ang[2] = (int16_t)sc_span(2047);
            ow_col_angles_to_matrix(a.ang, a.model.mat);
            reach = ranges[sc_pick(guns)];
            dist = sc_gun_state(reach, reach - 1, reach + 1, reach);
            axis = sc_pick(4);
            if (sc_pick(2))
                dist = -dist;
            for (k = 0; k < 3; k++)
                tpos[k] = a.pos[k] + (k == axis ? dist : axis == 3 ? sc_span(reach / 2) : 0);
            l->target = sc_pick(8) != 0;
            l->facing_target = sc_pick(6) != 0;
            l->sight = sc_pick(4) != 0;
            l->target_in_cover = (uint8_t)sc_pick(2);
            w.unarmed = sc_pick(12) == 0;
            memset(&log, 0, sizeof log);
            log.full = sc_pick(8) == 0;
            l->hp = hps[sc_pick(8)];
            w.dt_ticks = 1 + sc_pick(4);
            l->shot_signal = l->fire_request = 0;
            ow_hy_fire_tick(&c);
            rec[n++] = l->draws - before;
            rec[n++] = l->flyer ? 0 : l->second_in_use;
            rec[n++] = l->magazine;
            rec[n++] = l->cooldown;
            rec[n++] = l->recharge;
            rec[n++] = l->second.magazine;
            rec[n++] = l->second.cooldown;
            rec[n++] = l->second.recharge;
            rec[n++] = l->shot_signal ? 300 : 0;
            rec[n++] = log.shots;
            for (k = 0; k < 7; k++)
                rec[n++] = log.shot[k];
            *shots += log.shots;
            h = lr_fnv_more(h, rec, n);
            if (rows) {
                printf("%d shots %d", (int)type, scene * SHOT_STEPS + step);
                for (k = 0; k < n; k++)
                    printf(" %d", (int)rec[k]);
                putchar('\n');
            }
        }
    }
    return h;
}

static int g_cover_shots;
static int count_shot(const ow_hy_world *w, const ow_hy_shot *shot)
{
    (void)w;
    (void)shot;
    g_cover_shots++;
    return 1;
}

/* 0x448A04: what hides the target decides whether a laborer goes on
 * shooting. The assassins only shoot at what they see (0x41A0F9). */
static void test_shots_at_cover(void)
{
    static const struct {
        int id, assassin, fires, ground;
    } cases[] = {{0, 0, 1, 0},    {-1, 0, 0, 0},   {1, 0, 0, 0},    {3999, 0, 0, 0}, {4000, 0, 1, 0},
                 {4999, 0, 1, 0}, {5000, 0, 0, 0}, {4000, 1, 0, 0}, {0, 1, 1, 0},    {-1, 0, 0, 1}};
    size_t i;
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        ow_hy_laborer l;
        ow_hy_actor a;
        ow_hy_world w;
        uint32_t seed = 4242u;
        uint8_t kind = 0;
        int16_t index = 0;
        int32_t player[3] = {0, 3000, 128}; /* ahead of it */
        char what[96];
        int t;
        laborer_at_origin(&l, &a, 3);
        if (cases[i].assassin) {
            l.is_laborer = 0;
            l.assassin = 1;
        }
        memset(&w, 0, sizeof w);
        w.order.command = 5u;
        w.order.target = 5u;
        w.order.len = 1u;
        w.target_kind = &kind;
        w.target_index = &index;
        w.player_pos = player;
        w.dt_ticks = 2;
        w.ray_hit = block_ray;
        w.launch = count_shot;
        g_ray_blocked = cases[i].id;
        g_ray_kind = cases[i].ground ? 5 : 1;
        g_cover_shots = 0;
        for (t = 0; t < 120; t++) {
            w.frame_count = (uint32_t)t;
            ow_hy_laborer_tick(&l, &a, &w, &seed, flat_ground, NULL, 20);
        }
        snprintf(what, sizeof what, "%s and an obstacle of id %d", cases[i].assassin ? "an assassin" : "a laborer",
                 cases[i].id);
        CHECK((g_cover_shots > 0) == cases[i].fires, what);
        CHECK(l.sight == (cases[i].id == 0) && l.target_in_cover == (cases[i].id >= 4000 && cases[i].id < 5000), what);
    }
    g_ray_blocked = 0;
    g_ray_kind = 1;
}

static int some_actor(void *user, int32_t index, int32_t out[3])
{
    (void)user;
    (void)index;
    out[0] = 0;
    out[1] = 900;
    out[2] = 128;
    return 1;
}

/* 0x453A29, 0x453A81: which weapons an actor launches at a target, and at
 * whose. The squad's index is the target when its target is a unit. */
static void test_guided_shots(void)
{
    enum { PLAYER_ACTOR = 50, MATE = 60 };
    static const struct {
        int weapon, kind, index;       /* the squad's target */
        int target, actor;             /* the member's own */
        int want_kind, want_actor;
        const char *what;
    } cases[] = {
        {22, 2, 7, 1, 0, 1, 0, "a guided shot follows the player"},
        {22, 1, 7, 3, 7, 3, 7, "or the actor that is the squad's target"},
        {33, 1, PLAYER_ACTOR, 3, MATE, 1, PLAYER_ACTOR, "with a squadmate for a target it follows the one before him"},
        {23, 1, 7, 3, MATE, 3, 7, "whoever that was"},
        {25, 2, 7, 3, MATE, 3, MATE, "unless another member has turned the squad to the player"},
        {28, 1, 7, 5, 4, 3, 7, "a scripted target is the squad's too"},
        {34, 2, 7, 1, 0, 1, 0, "all six weapons do"},
        {27, 1, 7, 3, 7, 0, 0, "a mortar's shell follows nobody"},
        {26, 2, 7, 1, 0, 0, 0, "nor does the berzerker's other missile"},
    };
    size_t i;
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        static int32_t there[3] = {0, 900, 128};
        ow_hy_laborer l;
        ow_hy_actor a;
        ow_hy_world w;
        ow_hy_rule_ctx c;
        shot_log log = {0};
        uint32_t seed = 1u;
        uint8_t kind = (uint8_t)cases[i].kind;
        int16_t index = (int16_t)cases[i].index;
        int t;
        laborer_at_origin(&l, &a, 3);
        ow_hy_arm(&l, cases[i].weapon, -1);
        memset(&w, 0, sizeof w);
        w.target_kind = &kind;
        w.target_index = &index;
        w.player_actor = PLAYER_ACTOR;
        w.player_pos = there;
        w.has_mate = 1;
        w.mate_actor = MATE;
        w.mate_pos[1] = 1100;
        w.order.nav[0] = 4;
        w.order_unit_pos = there;
        w.actor_pos = some_actor;
        w.dt_ticks = 2;
        w.launch = shot_launch;
        w.event_user = &log;
        c.l = &l;
        c.a = &a;
        c.w = &w;
        c.seed = &seed;
        c.scale = 20;
        l.target = cases[i].target;
        l.target_actor = cases[i].actor;
        l.sight = l.facing_target = 1;
        for (t = 0; t < 40 && log.shots == 0; t++)
            ow_hy_fire_tick(&c);
        CHECK(log.shots == 1 && l.shot.weapon == cases[i].weapon &&
              l.shot.target_kind == cases[i].want_kind && l.shot.target_actor == cases[i].want_actor,
              cases[i].what);
    }
}

static void test_class_shots(void)
{
    size_t i;
    CHECK(SHOT_RECORD == 17, "the fixture's record");
    for (i = 0; i < sizeof gun_golden / sizeof gun_golden[0]; i++) {
        const ow_units_class_info info = ow_units_core_stats_get((uint16_t)gun_golden[i].type);
        char what[96];
        snprintf(what, sizeof what, "type %d carries the original's weapons", (int)gun_golden[i].type);
        CHECK(info.primary_weapon == gun_golden[i].primary &&
              info.secondary_weapon == gun_golden[i].secondary, what);
    }
    for (i = 0; i < sizeof shot_golden / sizeof shot_golden[0]; i++) {
        const int32_t type = shot_golden[i].type;
        const ow_units_class_info info = ow_units_core_stats_get((uint16_t)type);
        ow_hy_laborer l;
        int32_t shots = 0;
        uint32_t have;
        char what[96];
        memset(&l, 0, sizeof l);
        l.type = type;
        l.assassin = type == 1070 || type == 1080 || type == 1210;
        l.flyer = type == 1060 || type == 5028 || type == 5012;
        ow_hy_arm(&l, info.primary_weapon, info.secondary_weapon);
        have = shots_replay(&l, type, &shots);
        snprintf(what, sizeof what, "type %d fires as the original does on the scenes", (int)type);
        CHECK(have == shot_golden[i].want && shots == shot_golden[i].shots, what);
    }
}

/* ---- what is heard of them ----------------------------------------------- */

typedef struct tail_heard {
    char   text[160];
    size_t n;
} tail_heard;

/* h: one of his own begins, g: it goes along, e: it ends, n: near by, t: there */
static void tail_hears(void *user, ow_hy_voice voice, int32_t id, const int32_t pos[3])
{
    tail_heard *h = (tail_heard *)user;
    (void)pos;
    h->n += (size_t)snprintf(h->text + h->n, sizeof h->text - h->n, "%s%c%x", h->n > 0u ? " " : "", "thgenl"[voice],
                             (unsigned)id);
}

/* Whatever begins, without what goes along */
static void tail_begins(char *text, char *out, size_t cap)
{
    const char *word;
    for (word = strtok(text, " "); word != NULL; word = strtok(NULL, " ")) {
        const size_t n = strlen(out);
        if (word[0] != 'g') snprintf(out + n, cap - n, "%s%s", n > 0u ? " " : "", word);
    }
}

/* The sounds with which the walking classes' ticks end. In order: the class, what
 * the squad does and what he hunts, the motion and its frame, whether he lives, is
 * in the picture and has been silent for long enough, and how far the player is.
 * Then what is heard. After a growl he is silent for a while (0x44F957, 0x48F88A,
 * 0x439B65, 0x48E972, 0x47841F). */
static void test_what_is_heard_of_them(void)
{
    static const struct {
        int32_t type, command, hunt, motion, frame, hp, model, timer, away;
        const char *heard;
        int32_t least; /* what the timer is afterwards, or that much and up to 63 more */
    } scenes[] = {
        {1150, 2, 0, 0, 0, 9, 1, 0, 0, "h10 g11 gb g10 ga", 20},
        {1150, 2, 1, 0, 0, 9, 1, 0, 0, "h10 g11 gb g10 ga", 20},
        {1160, 3, 1, 0, 0, 9, 1, 0, 0, "h10 g11 gb g10 ga", 20},
        {1160, 3, 2, 0, 0, 9, 1, 0, 0, "g11 gb g10 ga", 0},
        {1160, 4, 0, 0, 0, 9, 1, 0, 0, "g11 gb g10 ga", 0},
        {1150, 3, 0, 0, 0, 9, 1, 7, 0, "g11 gb g10 ga", 6},
        {1150, 5, 0, 6, 1, 9, 1, 7, 0, "hb g11 gb g10 ga", 7},
        {1150, 5, 0, 6, 2, 9, 1, 7, 0, "g11 gb g10 ga", 7},
        {1150, 3, 0, 6, 1, 9, 0, 0, 0, "", 0},
        {1190, 3, 0, 0, 0, 9, 1, 0, 0x63F, "h0 g0 g1", 70},
        {1190, 3, 0, 0, 0, 9, 1, 0, 0x640, "g0 g1", 0},
        {1190, 3, 0, 0, 0, 9, 1, 7, 0, "g0 g1", 6},
        {1190, 3, 1, 0, 0, 9, 1, 0, 0, "g0 g1", 0},
        {1190, 2, 0, 0, 0, 9, 1, 0, 0, "g0 g1", 0},
        {1190, 3, 0, 0, 0, 9, 0, 0, 0, "g0 g1", 0},
        {1190, 3, 0, 6, 1, 1, 1, 0, 0, "g0 h1", 0},
        {1190, 3, 0, 6, 2, 1, 1, 0, 0, "g0 g1", 0},
        {1190, 2, 0, 0, 0, 0, 1, 0, 0, "e0 e1", 0},
        {1190, 2, 0, 6, 1, 0, 1, 0, 0, "e0 h1", 0},
        {1230, 5, 0, 5, 1, 9, 1, 0, 0, "h16 g16 g1c g17 g1d", 1},
        {1230, 5, 0, 5, 1, 9, 1, 1, 0, "h1c g16 g1c g17 g1d", 0},
        {1230, 5, 0, 5, 2, 9, 1, 0, 0, "g16 g1c g17 g1d", 0},
        {1230, 5, 0, 7, 1, 9, 1, 0, 0, "h17 t21 g16 g1c g17 g1d", 0},
        {1230, 5, 0, 7, 2, 9, 1, 0, 0, "g16 g1c g17 g1d", 0},
        {1230, 5, 0, 5, 1, 9, 0, 0, 0, "", 0},
        {1250, 5, 0, 1, 1, 9, 1, 0, 0, "h9 g9 g8", 0},
        {1250, 5, 0, 1, 2, 9, 1, 0, 0, "g9 g8", 0},
        {1250, 5, 0, 1, 1, 0, 1, 0, 0, "g9 g8", 0},
        {1250, 5, 0, 2, 1, 1, 1, 0, 0, "g9 g8 n6f", 0},
        {1250, 5, 0, 2, 1, 0, 1, 0, 0, "g9 g8", 0},
        {1250, 5, 0, 2, 1, 9, 0, 0, 0, "g9 g8", 0},
        {1260, 4, 5, 0, 0, 9, 1, 0, 0x18FF, "h11 g10 g11", 20},
        {1260, 4, 5, 0, 0, 9, 1, 0, 0x1900, "g10 g11", 0},
        {1260, 4, 5, 0, 0, 9, 1, 7, 0, "g10 g11", 6},
        {1260, 3, 0, 0, 0, 9, 1, 0, 0, "h11 g10 g11", 20},
        {1260, 3, 1, 0, 0, 9, 1, 0, 0, "g10 g11", 0},
        {1260, 2, 1, 0, 0, 9, 1, 0, 0, "h11 g10 g11", 20},
        {1260, 2, 0, 0, 0, 9, 1, 0, 0, "g10 g11", 0},
        {1260, 2, 1, 0, 0, 9, 0, 0, 0, "", 0},
        {1260, 3, 0, 0, 0, 9, 0, 0, 0, "h11", 20},
        {1000, 5, 0, 0, 0, 9, 1, 0, 0, "g4", 0}
    };
    size_t i;
    for (i = 0; i < sizeof scenes / sizeof scenes[0]; i++) {
        const int32_t player[3] = {0, scenes[i].away, 0};
        const int growls = scenes[i].least >= 20;
        tail_heard heard = {"", 0u};
        uint32_t seed = 77u;
        ow_hy_laborer l;
        ow_hy_actor a;
        ow_hy_world w;
        ow_hy_rule_ctx c;
        char what[256];
        memset(&a, 0, sizeof a);
        memset(&w, 0, sizeof w);
        memset(&c, 0, sizeof c);
        memset(&l, 0, sizeof l);
        ow_hy_ground_init(&l, NULL, 1, 9, scenes[i].type);
        l.hp            = scenes[i].hp;
        l.target        = 1;
        l.hunt_kind     = (uint8_t)scenes[i].hunt;
        l.growl_timer   = scenes[i].timer;
        l.growl_sound   = l.growl_other = 0;
        a.has_model     = (uint8_t)scenes[i].model;
        a.motion.now    = scenes[i].motion;
        a.motion.frame  = scenes[i].frame;
        w.order.command = (uint8_t)scenes[i].command;
        w.player_pos    = w.listener_pos = player;
        w.sound         = tail_hears;
        w.sound_user    = &heard;
        c.l             = &l;
        c.a             = &a;
        c.w             = &w;
        c.seed          = &seed;
        hyg_tail(&c);
        snprintf(what, sizeof what, "scene %d (type %d): \"%s\" is heard", (int)i, (int)scenes[i].type, heard.text);
        CHECK(strcmp(heard.text, scenes[i].heard) == 0, what);
        snprintf(what, sizeof what, "scene %d: silent for %d", (int)i, (int)l.growl_timer);
        CHECK(growls ? l.growl_timer >= scenes[i].least && l.growl_timer < scenes[i].least + 64
                     : l.growl_timer == scenes[i].least, what);
        CHECK(growls == (seed != 77u), "he draws only when he growls");
    }
}

/* Two sounds take turns, and the shredder is heard as it stops after a run. */
static void test_they_take_turns(void)
{
    static const struct {
        int32_t type, command, motion[5];
        const char *heard;
    } turns[] = {
        {1150, 5, {6, 6, 6, -1}, "hb h11 hb"},
        {1150, 3, {0, 0, 0, -1}, "h10 ha h10"},
        {1230, 5, {5, 5, 5, -1}, "h16 h1c h16"},
        {1230, 5, {7, 7, 7, -1}, "h17 t21 h1d t21 h17 t21"},
        {1260, 4, {0, 0, 0, -1}, "h11 h10 h11"},
        {1250, 5, {0, 2, 0, 0, 1}, "n6f h8 h9"}
    };
    static const int32_t player[3] = {0, 0, 0};
    size_t i;
    int k;
    for (i = 0; i < sizeof turns / sizeof turns[0]; i++) {
        char all[160] = "", what[256];
        uint32_t seed = 5u;
        ow_hy_laborer l;
        ow_hy_actor a;
        ow_hy_world w;
        ow_hy_rule_ctx c;
        memset(&a, 0, sizeof a);
        memset(&w, 0, sizeof w);
        memset(&c, 0, sizeof c);
        memset(&l, 0, sizeof l);
        ow_hy_ground_init(&l, NULL, 1, 9, turns[i].type);
        l.target        = 1;
        l.growl_other   = 0;
        a.has_model     = 1;
        a.motion.frame  = 1;
        w.player_pos    = w.listener_pos = player;
        w.order.command = (uint8_t)turns[i].command;
        w.sound         = tail_hears;
        c.l             = &l;
        c.a             = &a;
        c.w             = &w;
        c.seed          = &seed;
        for (k = 0; k < 5 && turns[i].motion[k] >= 0; k++) {
            tail_heard heard = {"", 0u};
            w.sound_user = &heard;
            a.motion.now = turns[i].motion[k];
            if (turns[i].type != 1230) l.growl_timer = 0;
            hyg_tail(&c);
            tail_begins(heard.text, all, sizeof all);
        }
        snprintf(what, sizeof what, "\"%s\" is heard", all);
        CHECK(strcmp(all, turns[i].heard) == 0, what);
    }
}

/* What a queen's end sounds like goes by the last of an update's draws (0x458B1C):
 * one time in four for each of the bursts, and every other time for the last one. */
static void test_what_is_heard_of_a_queen(void)
{
    static const struct {
        int32_t hp;
        int     burst, draws;
        int32_t ids[4];
    } stages[] = {
        {29, 0, 1, {0x4F}}, {10, 0, 1, {0x4F}}, {9, 0, 2, {0x4F, 0x54}}, {5, 0, 2, {0x4F, 0x54}},
        {4, 0, 4, {0x4F, 0x4E, 0x54, 0x69}}, {4, 1, 0, {0}}, {30, 0, 0, {0}}
    };
    static const int32_t player[3] = {0, 9000, 0};
    int32_t type;
    size_t i;
    for (type = 1170; type <= 1270; type += 100)
        for (i = 0; i < sizeof stages / sizeof stages[0]; i++) {
            uint32_t first;
            int wrong = 0, some[4] = {0, 0, 0, 0}, k;
            char what[128];
            for (first = 1u; first <= 64u; first++) {
                uint32_t seed = first * 7919u, again = seed, last[4] = {0u, 0u, 0u, 0u};
                char want[64] = "", all[160] = "";
                tail_heard heard = {"", 0u};
                ow_hy_queens queens;
                ow_hy_laborer l;
                ow_hy_actor a;
                ow_hy_world w;
                ow_hy_rule_ctx c;
                int n = 0;
                memset(&a, 0, sizeof a);
                memset(&w, 0, sizeof w);
                memset(&c, 0, sizeof c);
                memset(&l, 0, sizeof l);
                memset(&queens, 0, sizeof queens);
                a.has_model = 1;
                ow_hy_queen_init(&l, 1, 200, type);
                l.hp         = l.last_hp = stages[i].hp;
                queens.burst = (uint8_t)stages[i].burst;
                w.queens     = &queens;
                w.player_pos = w.listener_pos = player;
                w.dt_ticks   = 2;
                w.sound      = tail_hears;
                w.sound_user = &heard;
                ow_hy_queen_tick(&l, &a, &w, &seed, 20);
                c.l    = &l;
                c.a    = &a;
                c.w    = &w;
                c.seed = &again;
                while (again != seed && n++ < 500) {
                    for (k = 0; k < 3; k++) last[k] = last[k + 1];
                    last[3] = hyr_rand(&c);
                }
                for (k = 0; k < stages[i].draws; k++) {
                    const uint32_t draw = last[4 - stages[i].draws + k];
                    const size_t at = strlen(want);
                    if (stages[i].ids[k] == 0x69 ? (draw & 1u) == 0u : (draw & 3u) != 1u) continue;
                    snprintf(want + at, sizeof want - at, "%st%x", at > 0u ? " " : "", (unsigned)stages[i].ids[k]);
                    some[k]++;
                }
                tail_begins(heard.text, all, sizeof all);
                wrong += strcmp(all, want) != 0;
            }
            snprintf(what, sizeof what, "a queen (%d) with %d hit points: %d of 64 sound otherwise", (int)type, (int)stages[i].hp,
                     wrong);
            CHECK(wrong == 0, what);
            for (k = 0; k < stages[i].draws; k++) CHECK(some[k] > 4 && some[k] < 50, "now and then");
        }
}

int main(void)
{
    test_vectors();
    test_lists();
    test_push_replace();
    test_hold_and_look();
    test_patrol_evade();
    test_abstract_move();
    test_patrol_defend();
    test_rules_vs_original();
    test_assassin_route();
    test_assassin_hunt();
    test_assassin_hunt_cases();
    test_mortar_hunt_cases();
    test_hold_cases();
    test_class_orders();
    test_assassin_grab();
    test_class_shots();
    test_shots_at_cover();
    test_guided_shots();
    test_defender_freeze();
    test_dropship_hold();
    test_a_flyer_forgets();
    test_a_flyer_recovers();
    test_what_is_heard_of_them();
    test_they_take_turns();
    test_what_is_heard_of_a_queen();
    printf("test_hy_rules: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}

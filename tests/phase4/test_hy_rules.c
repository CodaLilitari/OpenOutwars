/* Tests for the Hydran AI rules (ow_hy_rules.c): the rule lists, the laborer's
 * Patrol & Defend, Hold, Patrol & Evade and look, behavior_push_replace, and
 * the vector helpers and squad_abstract_move against values the original's
 * code gives under emulation (docs/reverse-engineering.md#the-laborers-rules).
 * No game files needed. */
#include "standalone/ow_hy_rules.h"
#include "standalone/ow_proj_core.h"
#include "standalone/ow_units_core.h"

#include <stdint.h>
#include <stdio.h>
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
    ow_hy_laborer_behaviors(&a.brain);
    a.has_model = 1;
    a.height = 4;
    a.speed = 6;
    a.pos[2] = 128;
    a.neg_normal[2] = 0x1000;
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
    ow_hy_laborer_behaviors(&a->brain);
    a->has_model = 1;
    a->height = 4;
    a->speed = 6;
    a->pos[2] = 128;
    a->neg_normal[2] = 0x1000;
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

static int g_ray_blocked;
static int block_ray(void *user, const int32_t a[3], const int32_t b[3])
{
    (void)user;
    (void)a;
    (void)b;
    return g_ray_blocked;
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
        w.frame_count = (uint32_t)t;
        ow_hy_laborer_tick(&l, &a, &w, &seed, flat_ground, NULL, 20);
    }
    CHECK(g_events == 0 && l.sight == 0 && l.threat_frames == 2,
          "hidden, it posts nothing and counts two looks in ten frames");
    CHECK(l.draws - draws_before == 10, "Hold draws once a tick while the target is in range");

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
#define LR_STEPS 176
#define LR_RECORD 98
static const int32_t lr_steps[LR_STEPS][34] = {
    /* fn, brain_reset, px, py, pz, a0, a1, a2, tgt, tx, ty, tz, kind_da, sight, damaged, falling, fell_long, dt, spx, spy, spz, hk, hpx, hpy, hpz, hf, hw, hsx, hsy, hsz, ord_t, ord_nav, seed, sst (K: keep) */
    {0, 1, 10000, 10000, 500, 0, 0, 0, 0, K, K, K, 2, 0, 0, 0, 0, 2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, K, K, K, K, K, K, K, 1, 10000, 45201, 500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, K, K, K, K, K, K, K, K, K, 45200, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, K, K, K, K, K, K, K, K, 10000, 42000, 500, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, K, K, K, K, K, K, K, K, K, 18001, K, 2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, K, K, K, K, K, K, K, K, K, 18000, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, K, K, K, K, K, K, K, K, K, 18000, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 4, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, 10300, 10900, 500, 1, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, -1, 10900, 500, 1, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, K, 16144, K, K, 1, K, K, K, K, 10000, 10960, 500, 1, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, 0, K, K, K, K, K, 0, K, K, K, K, 10000, 10960, 500, 1, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, 40, K, K, K, K, K, K, K, K, K, K, 10000, 10960, 500, 1, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, -227, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, -226, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, 10500, 12000, 500, 0, 50, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, 10100, 10100, 500, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, 1500, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, 0, K, 10300, 10300, 500, K, 1, K, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, 1500, K, K, K, K, K, K, K, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, 512, K, K, K, K, K, K, K, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, 10000, 20000, K, K, 1, K, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, 512, K, 10300, 10300, K, K, K, K, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, 585399611, K},
    {1, 1, K, K, K, K, K, K, K, 10000, 12000, K, K, K, K, K, K, K, K, K, K, 2, 10000, 10640, 500, K, K, K, K, K, K, K, K, K},
    {1, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, K, 10641, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, 1, 10000, 14096, 500, K, 1, 0, 0, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, 1, 10000, 14096, 500, K, 1, 0, 0, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, 1, 10000, 14096, 500, K, 1, 0, 0, K, K, K, K, K, 2, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, 1, 10000, 14096, 500, K, 1, 0, 0, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, 1, 10000, 14096, 500, K, 1, 0, 0, K, K, K, K, K, 4, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, 0, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, 38800, K, K, K, 0, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, 38801, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, 14800, K, 2, 1, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, 2, K, K, K, 10, 9, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, 15746, K, K, K, K, K, K, K, K, K, K, 2, K, K, K, 9, 9, 10000, 14096, 500, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, 14096, K, K, K, K, K, K, K, K, K, K, 2, 10000, 10641, 500, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, 2, K, 10640, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, 2, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, 2, K, K, K, K, K, K, K, K, 3, K, K, K, K, K, K, K, K, K, K, K, K},
    {3, 1, K, K, K, K, K, K, 1, K, K, K, 2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {3, K, K, K, K, K, K, 0, 0, K, K, K, K, K, K, K, K, K, 10000, 11000, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {3, K, K, K, K, K, K, -1500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {3, 1, K, K, K, K, K, -40, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {3, 1, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {3, 1, K, K, K, K, K, -227, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {3, 1, K, K, K, K, K, -228, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, 1, K, K, K, K, K, K, 1, 10000, 12000, 500, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, 0, K, K},
    {4, K, K, K, K, K, K, 1000, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 3, 1, K, K},
    {4, 1, K, K, K, K, K, -2000, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, 2, K, K},
    {4, 1, K, K, K, K, K, 20, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 2, 1, K, 0},
    {4, 1, K, K, K, K, K, -56, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, 1, K, K, K, K, K, -57, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, 1, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 5, 0, K, K},
    {4, K, K, K, K, K, K, 1500, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {4, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {5, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {5, K, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {5, K, K, K, K, K, K, 1800, K, K, K, K, K, K, K, 1, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {5, K, K, K, K, K, K, -300, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 1, 10000, 10000, 500, -27, 0, 811, 1, 2445, 4244, 322, 2, 1, 0, 0, 0, 4, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -2021, K, K, K, K, K, 1, K, K, K, 1, 9505, 9458, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1122, K, K, K, K, K, 1, K, K, K, 1, 9722, 9591, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1095, K, K, K, K, K, 0, K, K, K, 2, 9291, 9919, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1797, K, K, K, K, K, 0, K, K, K, 1, 10864, 9201, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 1, 10000, 10000, 500, -28, 0, 881, 1, 11509, 9971, 540, 2, 1, 0, 0, 0, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1256, K, K, K, K, K, 1, K, K, K, 3, 10123, 9452, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 735, K, K, K, K, K, 0, K, K, K, 2, 10670, 10617, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 650, K, K, K, K, K, 1, K, K, K, 1, 10191, 9946, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -254, K, K, K, K, K, 0, K, K, K, 3, 10400, 9321, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 1, 10000, 10000, 500, -14, 0, -1245, 1, 13080, 14281, 525, 2, 0, 0, 0, 0, 3, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1747, K, K, K, K, K, 1, K, K, K, 3, 10596, 10007, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 976, K, K, K, K, K, 1, K, K, K, 3, 9900, 9194, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1770, K, K, K, K, K, 1, K, K, K, 1, 10180, 9803, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1336, K, K, K, K, K, 0, K, K, K, 1, 9633, 10592, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 1, 10000, 10000, 500, 27, 0, 291, 1, 11127, 6447, 359, 2, 1, 0, 0, 0, 2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1941, K, K, K, K, K, 1, K, K, K, 1, 9220, 9992, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1196, K, K, K, K, K, 1, K, K, K, 3, 9714, 10395, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -807, K, K, K, K, K, 0, K, K, K, 1, 10449, 10143, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1689, K, K, K, K, K, 1, K, K, K, 3, 10381, 9946, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 0, 10000, 10000, 500, -5, 0, 1843, 1, 14010, 10543, 384, 1, 1, 0, 0, 0, 3, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1733, K, K, K, K, K, 1, K, K, K, 2, 10804, 10583, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1199, K, K, K, K, K, 0, K, K, K, 2, 10177, 9801, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1364, K, K, K, K, K, 0, K, K, K, 2, 9789, 10676, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1294, K, K, K, K, K, 0, K, K, K, 2, 10019, 10142, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 1, 10000, 10000, 500, 26, 0, 1119, 1, 16335, 18696, 399, 2, 0, 0, 0, 0, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1409, K, K, K, K, K, 0, K, K, K, 3, 9785, 9153, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1506, K, K, K, K, K, 0, K, K, K, 1, 9958, 10810, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1110, K, K, K, K, K, 0, K, K, K, 2, 9994, 10705, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -241, K, K, K, K, K, 0, K, K, K, 2, 10057, 9679, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 1, 10000, 10000, 500, -16, 0, -623, 1, 11267, 4474, 425, 2, 0, 0, 0, 0, 3, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -2035, K, K, K, K, K, 1, K, K, K, 3, 10194, 9612, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -742, K, K, K, K, K, 0, K, K, K, 1, 9844, 9969, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 773, K, K, K, K, K, 0, K, K, K, 2, 10176, 10001, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1476, K, K, K, K, K, 1, K, K, K, 3, 10342, 9794, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 0, 10000, 10000, 500, 3, 0, -51, 1, -21155, -20601, 694, 2, 0, 0, 0, 0, 2, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1606, K, K, K, K, K, 0, K, K, K, 2, 10523, 9653, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1608, K, K, K, K, K, 0, K, K, K, 2, 10012, 10774, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -776, K, K, K, K, K, 0, K, K, K, 3, 9562, 9161, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1987, K, K, K, K, K, 0, K, K, K, 3, 10829, 9960, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 1, 10000, 10000, 500, -26, 0, 1321, 1, 11025, 8840, 339, 2, 1, 0, 0, 0, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 866, K, K, K, K, K, 0, K, K, K, 1, 9696, 10789, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1562, K, K, K, K, K, 1, K, K, K, 2, 9574, 9544, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1980, K, K, K, K, K, 1, K, K, K, 2, 10055, 9479, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1902, K, K, K, K, K, 0, K, K, K, 1, 10801, 9314, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 0, 10000, 10000, 500, -1, 0, -1582, 1, 6482, 14822, 481, 2, 0, 0, 0, 0, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1569, K, K, K, K, K, 1, K, K, K, 1, 9419, 10286, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 306, K, K, K, K, K, 0, K, K, K, 2, 10598, 10290, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -836, K, K, K, K, K, 1, K, K, K, 1, 9532, 10521, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -6, K, K, K, K, K, 0, K, K, K, 2, 10405, 10384, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 0, 10000, 10000, 500, -6, 0, -952, 1, 9820, 8561, 477, 2, 1, 0, 0, 0, 4, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -173, K, K, K, K, K, 1, K, K, K, 2, 10618, 9840, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1801, K, K, K, K, K, 1, K, K, K, 3, 9247, 10398, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1380, K, K, K, K, K, 0, K, K, K, 3, 10617, 10663, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 1, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1967, K, K, K, K, K, 1, K, K, K, 3, 9481, 10830, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {0, 1, 10000, 10000, 500, 10, 0, -1256, 1, 5506, 1127, 441, 2, 1, 0, 0, 0, 4, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 478, K, K, K, K, K, 0, K, K, K, 3, 9801, 9147, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, -1768, K, K, K, K, K, 0, K, K, K, 1, 10424, 10354, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 1058, K, K, K, K, K, 0, K, K, K, 2, 10317, 9569, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {1, K, K, K, K, K, K, 629, K, K, K, K, K, 0, K, K, K, 3, 9200, 9812, 500, K, K, K, K, K, K, K, K, K, K, K, K, K},
    {2, K, K, K, K, K, K, K, K, K, K, K, K, K, 0, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K, K},
};
/* each step: the record's hash, then the result, the draws, the stack's count and top
 * state, priority and tag, the hunt's kind, the steering's on, mode and target */
static const int32_t lr_expect[LR_STEPS][11] = {
    {(int32_t)0xAB58AD3Fu, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0},
    {(int32_t)0x0B61052Fu, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0},
    {(int32_t)0x6B0BA1AFu, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0},
    {(int32_t)0x7D517839u, 1, 0, 0, 0, 0, 0, 3, 1, 0, 0},
    {(int32_t)0x6B0BA1AFu, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0},
    {(int32_t)0x6B0BA1AFu, 1, 0, 0, 0, 0, 0, 1, 1, 0, 0},
    {(int32_t)0xE966031Bu, 1, 4, 0, 0, 0, 0, 2, 1, 0, 0},
    {(int32_t)0xD49B079Bu, 1, 1, 1, 1, 100, 20, 0, 1, 0, 0},
    {(int32_t)0xBC699782u, 1, 1, 1, 1, 100, 20, 4, 1, 0, 0},
    {(int32_t)0xCCB3BF7Cu, 1, 2, 1, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x0AF9E365u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x4DB18BC1u, 1, 3, 1, 0, 100, 1254, 1, 1, 0, 1},
    {(int32_t)0xBD29CD12u, 1, 3, 1, 0, 100, 599, 1, 1, 0, 1},
    {(int32_t)0x0707E756u, 1, 2, 1, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xAF89BD7Bu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xED1E5668u, 1, 2, 1, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x4FC6D69Au, 1, 2, 1, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xD93A6193u, 1, 2, 1, 1, 105, 20, 2, 1, 0, 1},
    {(int32_t)0xB8BA571Au, 1, 2, 1, 7, 105, 10, 2, 1, 0, 1},
    {(int32_t)0xBD4AE9C8u, 1, 2, 1, 7, 105, 10, 3, 1, 0, 1},
    {(int32_t)0xBD4AE9C8u, 1, 2, 1, 7, 105, 10, 3, 1, 0, 1},
    {(int32_t)0x4E28E5CAu, 1, 4, 1, 1, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x3EAA385Au, 1, 2, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x825294D0u, 1, 2, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0xD108DC71u, 1, 4, 1, 9, 105, 10, 3, 1, 0, 1},
    {(int32_t)0xEE2CC1CBu, 1, 2, 1, 7, 105, 10, 2, 1, 0, 1},
    {(int32_t)0x191B5A5Fu, 1, 2, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xD0EA3454u, 0, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xDC392B43u, 1, 0, 1, 7, 105, 30, 0, 1, 0, 1},
    {(int32_t)0xB09608D2u, 1, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x1171AC5Du, 1, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x8BDCE8BCu, 1, 0, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x5C36633Fu, 1, 0, 1, 7, 105, 30, 4, 1, 0, 1},
    {(int32_t)0xB09608D2u, 1, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xB09608D2u, 1, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x8BDCE8BCu, 1, 0, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0xDC392B43u, 1, 0, 1, 7, 105, 30, 0, 1, 0, 1},
    {(int32_t)0xE684CFEAu, 0, 0, 1, 7, 105, 30, 0, 1, 0, 1},
    {(int32_t)0xB09608D2u, 1, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xB09608D2u, 1, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x174BF59Bu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xFF400809u, 1, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xED0302F1u, 1, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xBECAB444u, 0, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xC4A4FEB1u, 0, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xC44CFC84u, 1, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x40137EECu, 0, 0, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x035628E9u, 1, 0, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x8624E37Au, 1, 0, 0, 0, 0, 0, 3, 1, 0, 1},
    {(int32_t)0x04419877u, 1, 0, 1, 0, 100, 60, 3, 1, 1, 1},
    {(int32_t)0x3F52348Fu, 1, 0, 2, 7, 105, 50, 3, 1, 1, 1},
    {(int32_t)0xA1EA18E0u, 1, 0, 2, 8, 105, 50, 3, 1, 1, 1},
    {(int32_t)0x04419877u, 1, 0, 1, 0, 100, 60, 3, 1, 1, 1},
    {(int32_t)0xA1EA18E0u, 1, 0, 2, 8, 105, 50, 3, 1, 1, 1},
    {(int32_t)0x3F52348Fu, 1, 0, 2, 7, 105, 50, 3, 1, 1, 1},
    {(int32_t)0x7C495323u, 1, 0, 2, 7, 105, 50, 3, 1, 0, 2},
    {(int32_t)0x7DEFBEDAu, 1, 0, 2, 7, 105, 50, 3, 1, 0, 2},
    {(int32_t)0x5CDE24D5u, 1, 0, 2, 7, 105, 50, 3, 1, 0, 2},
    {(int32_t)0x290362FBu, 1, 0, 2, 8, 105, 50, 3, 1, 0, 2},
    {(int32_t)0x290362FBu, 1, 0, 2, 8, 105, 50, 3, 1, 0, 2},
    {(int32_t)0x54F0119Cu, 1, 0, 2, 7, 105, 50, 3, 1, 0, 2},
    {(int32_t)0x54CE0EEEu, 1, 1, 1, 1, 100, 20, 3, 0, 0, 2},
    {(int32_t)0x9C07CC73u, 1, 1, 2, 1, 100, 20, 3, 0, 0, 2},
    {(int32_t)0x3C0E35FEu, 1, 0, 2, 1, 100, 20, 3, 0, 0, 2},
    {(int32_t)0x5CFC2C3Du, 0, 0, 0, 0, 0, 0, 3, 0, 0, 2},
    {(int32_t)0x3CC09363u, 1, 0, 0, 0, 0, 0, 3, 0, 0, 2},
    {(int32_t)0xF9CC7F2Du, 1, 0, 3, 0, 120, 20, 3, 0, 0, 2},
    {(int32_t)0xF9CC7F2Du, 1, 0, 3, 0, 120, 20, 3, 0, 0, 2},
    {(int32_t)0x70EA9187u, 1, 0, 0, 0, 0, 0, 1, 1, 0, 2},
    {(int32_t)0xF7F050DDu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x8F7AC5DEu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xA8AAAAF1u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xA688F0EAu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xB8C23AE1u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x00D8BE92u, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xDC2869C5u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x6B08C74Eu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xEF3FF5D9u, 1, 4, 0, 0, 0, 0, 2, 1, 0, 1},
    {(int32_t)0x785742B9u, 1, 2, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x2B79E667u, 1, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xABDDB9C4u, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xE80D3037u, 0, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xEDB195E1u, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xD799508Au, 0, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xF958DA3Au, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xC29B7F3Cu, 1, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x583F6AB6u, 1, 0, 0, 0, 0, 0, 1, 1, 0, 1},
    {(int32_t)0xB28131B0u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xB606F86Bu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xD4C5BF9Cu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xD20EAB4Fu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x92B225F0u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x88666FD3u, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x453BFF54u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xBA9AB9B6u, 1, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x02F2D1DBu, 1, 4, 0, 0, 0, 0, 2, 1, 0, 1},
    {(int32_t)0x4477647Au, 1, 2, 1, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x071E7C95u, 0, 0, 1, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xA95CBB39u, 1, 2, 2, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x989C5C9Au, 0, 0, 2, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xAC087628u, 1, 2, 2, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xF5432623u, 0, 0, 2, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x2DA8818Fu, 1, 2, 2, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x307ABDA4u, 0, 0, 2, 8, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xA8B05A22u, 1, 0, 0, 0, 0, 0, 3, 1, 0, 1},
    {(int32_t)0x753537A4u, 1, 2, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x793E9D37u, 0, 0, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0xB41CD4ECu, 1, 2, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x476FD947u, 0, 0, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x4B8BDD8Cu, 1, 2, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x09FF0DC7u, 0, 0, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0xD50C9B50u, 1, 2, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x3B43E27Bu, 0, 0, 1, 7, 105, 30, 3, 1, 0, 1},
    {(int32_t)0x1760987Bu, 1, 0, 0, 0, 0, 0, 1, 1, 0, 1},
    {(int32_t)0xD153D2BDu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x012A7BE6u, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xCB59E981u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x5A9AD5DAu, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x8B35423Du, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x093149FFu, 1, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x32C74EDDu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x93EE7006u, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x35EDDEA9u, 1, 0, 0, 0, 0, 0, 1, 1, 0, 1},
    {(int32_t)0x0599A018u, 1, 2, 1, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x55F6E367u, 0, 0, 1, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x6A87302Eu, 1, 2, 2, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x2E852B89u, 0, 0, 2, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x91D9B72Eu, 1, 2, 2, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xB6B744C9u, 0, 0, 2, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x27FB7FBEu, 1, 2, 2, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xDBBEBAB1u, 0, 0, 2, 8, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xEA60FDFDu, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1},
    {(int32_t)0x307817D6u, 1, 1, 1, 1, 100, 20, 0, 0, 0, 1},
    {(int32_t)0xE45C84C3u, 1, 0, 1, 1, 100, 20, 0, 0, 0, 1},
    {(int32_t)0x1AFB565Cu, 1, 1, 1, 1, 100, 20, 0, 0, 0, 1},
    {(int32_t)0x9E1471ACu, 0, 0, 1, 1, 100, 20, 0, 0, 0, 1},
    {(int32_t)0xA0901BACu, 1, 1, 1, 1, 100, 20, 0, 0, 0, 1},
    {(int32_t)0x9CA9D21Cu, 0, 0, 1, 1, 100, 20, 0, 0, 0, 1},
    {(int32_t)0x2759F564u, 1, 1, 1, 1, 100, 20, 0, 0, 0, 1},
    {(int32_t)0x5B4EE1F4u, 0, 0, 1, 1, 100, 20, 0, 0, 0, 1},
    {(int32_t)0x4021FC71u, 1, 4, 0, 0, 0, 0, 2, 1, 0, 1},
    {(int32_t)0x84A64750u, 1, 2, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x3E677B5Fu, 0, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xA3338B24u, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xAB95F97Fu, 0, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x85F87BA8u, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x4BD3111Bu, 0, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xA7E56F4Fu, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x2D721554u, 0, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x37CA14D9u, 1, 0, 0, 0, 0, 0, 1, 1, 0, 1},
    {(int32_t)0xA178886Eu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x560D0B1Du, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xF855DD2Au, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xFEACD6B9u, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xC378C1A6u, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xC1829025u, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x00B4FD1Eu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x1E35347Du, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xC925B28Eu, 1, 4, 0, 0, 0, 0, 2, 1, 0, 1},
    {(int32_t)0x24B2D6FBu, 1, 2, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x864E2F34u, 0, 0, 1, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x4AD4A312u, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xE5DB8261u, 0, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xF98DCA8Au, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x1EBF3058u, 1, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xD9947A30u, 1, 2, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0xA57C0153u, 0, 0, 2, 7, 105, 30, 2, 1, 0, 1},
    {(int32_t)0x975E29FCu, 1, 0, 0, 0, 0, 0, 1, 1, 0, 1},
    {(int32_t)0x1D0F172Bu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xD8F7D9F4u, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xCCC7347Au, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0x694B8AA5u, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xD851F9EFu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xF1BAE380u, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xF66BDAEFu, 1, 2, 1, 7, 105, 30, 1, 1, 0, 1},
    {(int32_t)0xB48EAC70u, 0, 0, 1, 7, 105, 30, 1, 1, 0, 1},
};
#undef K

enum {
    LR_FN, LR_RESET, LR_PX, LR_A0 = LR_PX + 3, LR_TGT = LR_A0 + 3, LR_TX, LR_KIND = LR_TX + 3,
    LR_SIGHT, LR_DAMAGED, LR_FALLING, LR_FELL_LONG, LR_DT, LR_SPX, LR_HK = LR_SPX + 3, LR_HPX,
    LR_HF = LR_HPX + 3, LR_HW, LR_HSX, LR_ORD_T = LR_HSX + 3, LR_ORD_NAV, LR_SEED, LR_SST
};

static const int32_t LR_NAV_POS[3][3] = {{8000, 30000, 600}, {20000, 20000, 300}, {-4000, 9000, 0}};
static const int32_t LR_NAV_DEV[3] = {640, 1280, 320};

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
    r[n++] = a->mode;
    r[n++] = l->en17c;
    r[n++] = l->en180;
    r[n++] = l->en184;
    r[n++] = st->active;
    r[n++] = st->mode;
    r[n++] = l->steer_target;
    r[n++] = (l->steer_target == 2u) ? l->steer_nav : 0;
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
}

static uint32_t lr_fnv(const int32_t *v, int n)
{
    uint32_t h = 0x811C9DC5u;
    int i, b;
    for (i = 0; i < n; i++)
        for (b = 0; b < 4; b++)
            h = (h ^ (((uint32_t)v[i] >> (8 * b)) & 0xFFu)) * 0x01000193u;
    return h;
}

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
    ow_hy_rule_fn fns[6];
    uint32_t seed = 0x13572468u;
    uint8_t kind_da = 0;
    int16_t tidx = 0;
    int32_t tpos[3] = {0, 0, 0}, rec[LR_RECORD], v;
    int hunt, hold, i, k, bad = 0;

    memset(&vals, 0, sizeof vals);
    vals.f1bc = 21;  /* tools/emulate_laborer_rules.py's F1BC, F1C8, F1CC */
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
    w.nav_count = 3;
    w.order.command = 5;
    c.l = &l;
    c.a = &a;
    c.w = &w;
    c.seed = &seed;
    hunt = lr_order(&l.orders, "hunt");
    hold = lr_order(&l.orders, "hold");
    CHECK(hunt >= 0 && hold >= 0 && l.o184.count == 1 && l.p180.count == 1,
          "laborer_setup's Hunt, Hold, hunt and cliff rules are registered");
    if (hunt < 0 || hold < 0 || l.o184.count != 1 || l.p180.count != 1)
        return;
    fns[0] = l.o184.cond[0];
    fns[1] = l.o184.run[0];
    fns[2] = l.o184.end[0];
    fns[3] = l.orders.run[hunt];
    fns[4] = l.orders.run[hold];
    fns[5] = l.p180.fn[0];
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
        lr_set(&l.steer.state, s[LR_SST]);
        a.mode = 7;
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
    CHECK(bad == 0, "Hunt, the hunt, Hold and the cliff rule match the original on every step");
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
    printf("test_hy_rules: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}

/* Tests for the Hydran AI rules (ow_hy_rules.c): the rule lists, the laborer's
 * Patrol & Defend, behavior_push_replace and the vector helpers they use,
 * against values the original's code gives under emulation
 * (docs/reverse-engineering.md#the-laborers-rules). No game files needed. */
#include "standalone/ow_hy_rules.h"
#include "standalone/ow_proj_core.h"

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
    ow_hy_laborer_init(&l, 30, 300, 1);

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
    CHECK(l.orders.active && l.orders.current == 1 && a.pos[1] == 0 && l.draws == 0,
          "the first tick starts Patrol & Defend without running it");
    for (t = 0; t < 12; t++) {
        ow_hy_laborer_tick(&l, &a, &w, &seed, flat_ground, NULL, 20);
        if (t > 0 && t < 6 && a.pos[1] - prev_y <= 0)
            accel = 0;
        prev_y = a.pos[1];
    }
    CHECK(accel && a.pos[1] > 0 && a.pos[0] == 0, "it eases into a drive toward the first nav");
    CHECK(l.draws == 24 && l.en17c && !l.en180 && !l.en184,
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

int main(void)
{
    test_vectors();
    test_lists();
    test_push_replace();
    test_patrol_defend();
    printf("test_hy_rules: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}

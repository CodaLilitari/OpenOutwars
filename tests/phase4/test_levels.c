/* test_levels.c - what a level does by itself and to whoever is in it: doors,
 * locks and keys, the lift, zones, parts that command other parts, and the
 * coarse grid. The levels are small ones of our own (small_level.h), so this
 * needs no game files. What the original's levels do was compared with the
 * original under emulation, update by update (docs/reverse-engineering.md). */
#include "../phase3/ow_test.h"

#include "stage.h"
#include "standalone/ow_ai.h"
#include "standalone/ow_collide.h"
#include "standalone/ow_doors.h"
#include "standalone/ow_script_fx.h"

/* ---- doors ---------------------------------------------------------------- */

static const small_box doorway = {-300, 300, 1000, 1100, 0, 500};

/* A door in three pictures, from shut to open, in a wall from one side of the
 * level to the other */
static uint32_t put_door(small_level *l, uint16_t id, uint16_t number)
{
    const small_box half = {-300, 300, 1000, 1100, 250, 500};
    const small_box left = {-4000, -300, 1000, 1100, 0, 500}, right = {300, 4000, 1000, 1100, 0, 500};
    uint32_t pictures[3], door;
    small_hang(l, SMALL_THINGS, small_solid(l, 0u, left));
    small_hang(l, SMALL_THINGS, small_solid(l, 0u, right));
    pictures[0] = small_solid(l, 0u, doorway);
    pictures[1] = small_solid(l, 0u, half);
    pictures[2] = small_nothing(l);
    door = small_switch(l, id, number, 3u, pictures);
    small_hang(l, SMALL_THINGS, door);
    return door;
}

static void test_a_door(void)
{
    const small_box before = {-300, 300, 600, 2100, -50, 500}; /* its middle is y = 1350 */
    stage *s = stage_new();
    const uint32_t door = put_door(&s->level, OW_DOOR_PLAIN, 1u);
    int seen[4] = {0}, last = 0, i;
    (void)small_zone(&s->level, OW_DOOR_ZONE, 1u, before, 3u, 0u);
    stage_open(s, 0, 0, 100);
    stage_run(s, 40, 0u);
    OW_ASSERT_EQ_INT(picture(s, door), 0);
    OW_ASSERT_EQ_INT(s->sounds[0x58], 0);

    /* He walks up to it and through it. It opens a picture an update. */
    for (i = 0; i < 400 && s->sim->player.pos[1] < 1450; i++) {
        stage_step(s, OW_SIM_ACT_FORWARD);
        OW_ASSERT(picture(s, door) == last || picture(s, door) == last + 1);
        last = picture(s, door);
        seen[last]++;
        if (s->sim->player.pos[1] < 600) OW_ASSERT_EQ_INT(last, 0);
    }
    OW_ASSERT(s->sim->player.pos[1] >= 1450);
    OW_ASSERT_EQ_INT(seen[1], 1);
    OW_ASSERT_EQ_INT(s->sounds[0x58], 1);
    OW_ASSERT_EQ_INT(s->at[0x58][1], 1350);
    OW_ASSERT_EQ_INT(s->sim->doors.doors[1].state, OW_DOOR_IS_OPEN);

    /* It stays open while he stands there, and shuts two seconds after. */
    stage_run(s, 90, 0u);
    OW_ASSERT_EQ_INT(s->sounds[0x6E], 0);
    for (i = 0; i < 200 && s->sim->player.pos[1] < 2100; i++) stage_step(s, OW_SIM_ACT_FORWARD);
    OW_ASSERT(s->sim->player.pos[1] >= 2100);
    for (i = 0; i < 200 && s->sounds[0x6E] == 0; i++) stage_step(s, OW_SIM_ACT_FORWARD);
    OW_ASSERT(i >= 59 && i <= 61);
    OW_ASSERT_EQ_INT(picture(s, door), 2);
    stage_step(s, 0u);
    OW_ASSERT_EQ_INT(picture(s, door), 1);
    stage_step(s, 0u);
    OW_ASSERT_EQ_INT(picture(s, door), 0);
    stage_step(s, 0u);
    OW_ASSERT_EQ_INT(s->sim->doors.doors[1].state, OW_DOOR_IS_SHUT);
    OW_ASSERT_EQ_INT(s->sounds[0x58], 1);
    stage_free(s);
}

/* The zone's number is what counts. This one has another, so the door stays
 * shut, and it stops him. */
static void test_a_door_that_stays_shut(void)
{
    const small_box before = {-300, 300, 600, 1500, -50, 500};
    stage *s = stage_new();
    const uint32_t door = put_door(&s->level, OW_DOOR_PLAIN, 1u);
    int32_t furthest = 0;
    int i;
    (void)small_zone(&s->level, OW_DOOR_ZONE, 2u, before, 3u, 0u);
    stage_open(s, 0, 0, 100);
    for (i = 0; i < 130; i++) {
        stage_step(s, OW_SIM_ACT_FORWARD);
        if (s->sim->player.pos[1] > furthest) furthest = s->sim->player.pos[1];
    }
    OW_ASSERT_EQ_INT(picture(s, door), 0);
    OW_ASSERT(furthest > 800 && furthest < 1000);
    stage_free(s);
}

/* 0x4233EB: the door that is heard at one certain place hums until it shuts, */
static const small_box HUMS = {-300, 300, 600 - 960, 1640, -26180, -25980}; /* its middle is (0, 640, -26080) */

static void test_the_door_that_hums(void)
{
    stage *s = stage_new();
    const uint32_t door = put_door(&s->level, OW_DOOR_PLAIN, 5u);
    (void)small_zone(&s->level, OW_DOOR_ZONE, 5u, HUMS, 3u, 0u);
    stage_open(s, 0, 0, 100);
    OW_ASSERT_EQ_INT(ow_door_open(s->sim, 5), 1);
    stage_run(s, 40, 0u);
    OW_ASSERT_EQ_INT(s->sounds[0x5C], 1);
    OW_ASSERT_EQ_INT(s->ended[0x5C], 0);
    stage_run(s, 40, 0u);
    OW_ASSERT_EQ_INT(picture(s, door), 0);
    OW_ASSERT_EQ_INT(s->ended[0x5C], 1);
    OW_ASSERT_EQ_INT(s->sounds[0x5C], 1);
    OW_ASSERT_EQ_INT(s->sounds[0x6E], 0);
    stage_free(s);
}

/* and once the script has shut it for good (effect 17) nobody opens it any more. */
static void test_the_door_that_hummed(void)
{
    stage *s = stage_new();
    const uint32_t door = put_door(&s->level, OW_DOOR_PLAIN, 5u);
    (void)small_zone(&s->level, OW_DOOR_ZONE, 5u, HUMS, 3u, 0u);
    stage_open(s, 0, 0, 100);
    OW_ASSERT_EQ_INT(ow_door_open(s->sim, 5), 1);
    stage_run(s, 4, 0u);
    OW_ASSERT_EQ_INT(picture(s, door), 2);
    OW_ASSERT_EQ_INT(s->sounds[0x5C], 1);
    OW_ASSERT_EQ_INT(s->sounds[0x58], 0);
    ow_script_effect(s->sim, 17);
    OW_ASSERT_EQ_INT(ow_door_open(s->sim, 5), 0); /* nor does its wait begin again */
    stage_step(s, 0u);
    OW_ASSERT_EQ_INT(picture(s, door), 2);
    OW_ASSERT_EQ_INT(s->ended[0x5C], 1); /* it is silent at once */
    stage_run(s, 70, 0u);
    OW_ASSERT_EQ_INT(picture(s, door), 0);
    OW_ASSERT_EQ_INT(s->sounds[0x6E], 0);
    OW_ASSERT_EQ_INT(ow_door_open(s->sim, 5), 0);
    stage_run(s, 4, 0u);
    OW_ASSERT_EQ_INT(picture(s, door), 0);
    stage_free(s);
}

static void test_a_lock_and_its_key(void)
{
    const small_box before = {-4000, 4000, 600, 1500, -50, 500}, card = {-60, 60, -700, -600, 0, 400};
    int with;
    for (with = 0; with < 2; with++) {
        stage *s = stage_new();
        const uint32_t door = put_door(&s->level, OW_DOOR_LOCKED, 5u);
        uint32_t pictures[2], key;
        int i;
        pictures[0] = small_solid(&s->level, 0u, card); /* it goes by the switch's id */
        pictures[1] = small_nothing(&s->level);
        key = small_switch(&s->level, OW_DOOR_KEY, 0u, 2u, pictures);
        small_hang(&s->level, SMALL_THINGS, key);
        (void)small_zone(&s->level, OW_DOOR_LOCK_ZONE, 5u, before, 3u, 0u);
        stage_open(s, 0, 0, 100);
        stage_run(s, 40, 0u);
        if (with) { /* the key lies behind him */
            stage_run(s, 150, OW_SIM_ACT_BACK);
            OW_ASSERT_EQ_INT(s->sim->doors.has_key[0], 1);
            OW_ASSERT_EQ_INT(picture(s, key), 1);
            OW_ASSERT_EQ_INT(s->sounds[0x68], 1);
            OW_ASSERT_EQ_INT(told(s, "[RES#28413]"), 1);
            OW_ASSERT(s->sim->player.pos[1] < -700); /* and is not in the way any more */
        }
        for (i = 0; i < 300 && s->sim->player.pos[1] < 650; i++) stage_step(s, OW_SIM_ACT_FORWARD);
        if (!with) { /* refused once, as long as he stands there, and again when he comes back */
            stage_run(s, 5, 0u);
            OW_ASSERT_EQ_INT(s->sounds[0x67], 1);
            OW_ASSERT_EQ_INT(told(s, "[RES#180]"), 1);
            for (i = 0; i < 300 && s->sim->player.pos[1] > 550; i++) stage_step(s, OW_SIM_ACT_BACK);
            OW_ASSERT_EQ_INT(s->sounds[0x67], 1);
            for (i = 0; i < 300 && s->sim->player.pos[1] < 650; i++) stage_step(s, OW_SIM_ACT_FORWARD);
        }
        for (i = 0; i < (with ? 300 : 40) && s->sim->player.pos[1] < 1600; i++) stage_step(s, OW_SIM_ACT_FORWARD);
        OW_ASSERT_EQ_INT(s->sounds[0x58], with);
        OW_ASSERT_EQ_INT(s->sounds[0x5A], with);
        OW_ASSERT_EQ_INT(s->sounds[0x67], with ? 0 : 2);
        OW_ASSERT(with ? s->sim->player.pos[1] >= 1600 : s->sim->player.pos[1] < 1000);
        OW_ASSERT(with ? picture(s, door) > 0 : picture(s, door) == 0);
        stage_free(s);
    }
}

/* ---- the lift ------------------------------------------------------------- */

static void test_the_lift(void)
{
    const small_box deck = {-500, 500, -500, 500, 0, 40}, plate = {-200, 200, -200, 200, -100, 20000};
    static const int32_t past[4] = {960, 3520, 6080, 10784};
    stage *s = stage_new();
    const uint32_t lift = small_place(&s->level, OW_DOOR_LIFT, 0, 0, 100, small_solid(&s->level, 0u, deck));
    const uint32_t door = put_door(&s->level, OW_DOOR_PLAIN, 0u);
    int32_t way = 0;
    int i, k;
    small_hang(&s->level, SMALL_THINGS, lift);
    (void)small_zone(&s->level, OW_DOOR_LIFT_ZONE, 0u, plate, 3u, 0u);
    stage_open(s, 0, 0, 240);
    s->sim->mission.flag_count = 4u;
    for (i = 0; i < 5600; i++) {
        const int32_t z = s->sim->player.pos[2];
        stage_step(s, 0u);
        way = s->sim->doors.lift_way;
        OW_ASSERT_EQ_INT(way, 2 * (i + 1) < 10816 ? 2 * (i + 1) : 10816);
        for (k = 0; k < 4; k++) OW_ASSERT_EQ_INT((int)s->sim->flags[k], k < 3 ? way > past[k] : way >= past[k]);
        if (way > 200 && way < 10700) OW_ASSERT_EQ_INT(s->sim->player.pos[2] - z, 2); /* it takes him along */
        if (way <= 8320) OW_ASSERT_EQ_INT(picture(s, door), 0);
    }
    OW_ASSERT_EQ_INT(way, 10816);
    OW_ASSERT(s->sim->player.pos[2] > 10816 + 140 && s->sim->player.pos[2] < 10816 + 300);
    /* near the top the doors 0 and 1 open, and stay open */
    OW_ASSERT_EQ_INT(picture(s, door), 2);
    OW_ASSERT_EQ_INT(s->sim->doors.doors[0].shuts, 0);
    stage_free(s);
}

/* Without him it stays where it is. */
static void test_the_lift_waits(void)
{
    const small_box deck = {-500, 500, -500, 1500, 0, 40}, plate = {-200, 200, -200, 200, -100, 20000};
    stage *s = stage_new();
    const uint32_t lift = small_place(&s->level, OW_DOOR_LIFT, 0, 0, 100, small_solid(&s->level, 0u, deck));
    int32_t way;
    int i;
    small_hang(&s->level, SMALL_THINGS, lift);
    (void)small_zone(&s->level, OW_DOOR_LIFT_ZONE, 0u, plate, 3u, 0u);
    stage_open(s, 0, 0, 240);
    stage_run(s, 100, 0u);
    OW_ASSERT_EQ_INT(s->sim->doors.lift_way, 200);
    for (i = 0; i < 100 && s->sim->player.pos[1] < 300; i++) stage_step(s, OW_SIM_ACT_FORWARD);
    way = s->sim->doors.lift_way;
    OW_ASSERT(way > 200 && way < 400);
    stage_run(s, 20, 0u);
    OW_ASSERT_EQ_INT(s->sim->doors.lift_way, way);
    OW_ASSERT(s->sim->player.pos[1] < 1500);
    for (i = 0; i < 200 && s->sim->player.pos[1] > 150; i++) stage_step(s, OW_SIM_ACT_BACK);
    OW_ASSERT(s->sim->doors.lift_way > way);
    stage_free(s);
}

/* ---- how far one can see --------------------------------------------------- */

/* A ray's length is the root of a square that has 32 bits (0x4C9154). So one of
 * more than 46,340 units goes through everything, until they begin at 0 again. */
static void test_a_ray_that_is_too_long(void)
{
    static const struct { int32_t length; int meets; } rays[] = {
        {599, 0}, {700, 1}, {46340, 1}, {46341, 0}, {54252, 0}, {65535, 0}, {66000, 1}, {80263, 1}, {80265, 0}
    };
    const small_box wall = {-300, 300, 600, 900, -50, 300};
    stage *s = stage_new();
    size_t i;
    small_hang(&s->level, SMALL_THINGS, small_solid(&s->level, 0u, wall));
    stage_open(s, 0, 0, 100);
    for (i = 0u; i < sizeof rays / sizeof rays[0]; i++) {
        const int32_t from[3] = {10, 0, 200}, to[3] = {10, rays[i].length, 200};
        ow_col_ray_result ray;
        OW_ASSERT_EQ_INT(ow_col_hierarchy_raycast(&s->sim->dpc, from, to, 1, &ray), rays[i].meets);
        if (rays[i].meets) OW_ASSERT(ray.hit_pos[1] >= 590 && ray.hit_pos[1] <= 610);
    }
    stage_free(s);
}

/* ---- parts that command others (0x4DF204) --------------------------------- */

/* As before the lift of oasis04: a bridge that is not there until he stands in
 * a zone, and is gone again when he goes back through another. */
static void test_a_zone_shows_a_bridge(void)
{
    const small_box a = {-300, 300, 600, 900, -50, 300}, b = {-300, 300, 100, 400, -50, 300};
    const small_box bridge = {-300, 300, 1000, 2000, 100, 140};
    stage *s = stage_new();
    uint32_t pictures[2], span;
    int32_t probe[3] = {0, 1500, 1000}, down[3] = {0, 1500, 50};
    ow_col_ray_result ray;
    int i;
    pictures[0] = small_nothing(&s->level);
    pictures[1] = small_solid(&s->level, 0u, bridge);
    span = small_switch(&s->level, 7018u, 0u, 2u, pictures);
    small_hang(&s->level, SMALL_THINGS, span);
    (void)small_zone(&s->level, 0u, 0u, a, 2u, span); /* the last picture */
    (void)small_zone(&s->level, 0u, 0u, b, 0u, span); /* the first one */
    stage_open(s, 0, -300, 100);
    OW_ASSERT_EQ_INT(s->sim->dpc.zones_tell, 1);
    stage_run(s, 40, 0u);
    for (i = 0; i < 300 && s->sim->player.pos[1] < 590; i++) stage_step(s, OW_SIM_ACT_FORWARD);
    OW_ASSERT_EQ_INT(picture(s, span), 0);
    OW_ASSERT_EQ_INT(ow_col_hierarchy_raycast(&s->sim->dpc, probe, down, 1, &ray), 0);
    stage_run(s, 20, OW_SIM_ACT_FORWARD);
    OW_ASSERT_EQ_INT(picture(s, span), 1);
    OW_ASSERT(ow_col_hierarchy_raycast(&s->sim->dpc, probe, down, 1, &ray) != 0);
    for (i = 0; i < 300 && s->sim->player.pos[1] > 420; i++) stage_step(s, OW_SIM_ACT_BACK);
    OW_ASSERT_EQ_INT(picture(s, span), 1);
    stage_run(s, 30, OW_SIM_ACT_BACK);
    OW_ASSERT_EQ_INT(picture(s, span), 0);
    stage_free(s);
}

/* The four commands, and a switch that passes one on */
static void test_commands(void)
{
    stage *s = stage_new();
    small_level *l = &s->level;
    ow_picture *seen = &s->sim->picture;
    uint32_t none[3], one, two;
    int i;
    for (i = 0; i < 3; i++) none[i] = small_nothing(l);
    one = small_switch(l, 100u, 0u, 3u, none);
    two = small_switch(l, 101u, 0u, 3u, none);
    small_switch_tells(l, one, 1u, 2u, two); /* at its second picture: the last one there */
    small_hang(l, SMALL_THINGS, one);
    small_hang(l, SMALL_THINGS, two);
    stage_open(s, 0, 0, 100);
    stage_step(s, 0u);
    OW_ASSERT_EQ_INT(s->sim->dpc.zones_tell, 0);
    ow_anim_command(&seen->level, one, 2u, &seen->clock);
    OW_ASSERT_EQ_INT(picture(s, one), 2);
    OW_ASSERT_EQ_INT(picture(s, two), 0); /* it did not come past the second */
    ow_anim_command(&seen->level, one, 1u, &seen->clock);
    OW_ASSERT_EQ_INT(picture(s, one), 0); /* after the last comes the first */
    ow_anim_command(&seen->level, one, 3u, &seen->clock);
    OW_ASSERT_EQ_INT(picture(s, one), 0); /* nothing */
    ow_anim_command(&seen->level, one, 1u, &seen->clock);
    OW_ASSERT_EQ_INT(picture(s, one), 1);
    OW_ASSERT_EQ_INT(picture(s, two), 2);
    /* and that is what is drawn as well */
    for (i = 0; (uint32_t)i < s->sim->dpc.switch_count; i++)
        OW_ASSERT_EQ_INT(s->sim->dpc.switches[i].state, picture(s, s->sim->dpc.switches[i].node_offset));
    OW_ASSERT(s->sim->dpc.switch_count >= 2u);
    ow_anim_command(&seen->level, two, 0u, &seen->clock);
    OW_ASSERT_EQ_INT(picture(s, two), 0);
    ow_anim_command(&seen->level, one, 0u, &seen->clock);
    OW_ASSERT_EQ_INT(picture(s, one), 0);
    stage_free(s);
}

/* ---- what moves by itself ------------------------------------------------- */

/* A door that opens as soon as somebody looks at it, as in Anub01: it has four
 * pictures, and on the last a command for the switch that it hangs from, which
 * then shows nothing any more. Behind it is a wall with an open doorway. */
static uint32_t put_show(small_level *l)
{
    const small_box shut = {-300, 300, 1000, 1100, 0, 500};
    const small_box left = {-4000, -300, 1000, 1100, 0, 500}, right = {300, 4000, 1000, 1100, 0, 500};
    uint32_t moves[4], pictures[2], door;
    int i;
    small_hang(l, SMALL_THINGS, small_solid(l, 0u, left));
    small_hang(l, SMALL_THINGS, small_solid(l, 0u, right));
    for (i = 0; i < 4; i++) moves[i] = small_solid(l, 0u, shut);
    pictures[0] = small_moving(l, 5u, 4u, moves);
    pictures[1] = small_nothing(l);
    door = small_switch(l, 4901u, 0u, 2u, pictures);
    small_moving_tells(l, pictures[0], 3u, 2u, door);
    small_hang(l, SMALL_THINGS, small_group(l, 0, 1050, 250, 600u, door));
    return door;
}

static void test_a_door_to_look_at(void)
{
    stage *s = stage_new();
    const uint32_t door = put_show(&s->level);
    int32_t waits;
    int i;

    /* He stands before it, and it goes through its four pictures. */
    stage_open(s, 0, 0, 100);
    for (i = 0; i < 3; i++) {
        for (waits = 0; waits <= 5; waits += s->sim->clock.dt_ticks) {
            OW_ASSERT_EQ_INT(picture(s, door), 0);
            stage_step(s, 0u);
        }
    }
    OW_ASSERT_EQ_INT(picture(s, door), 1);
    for (i = 0; i < 400 && s->sim->player.pos[1] < 1300; i++) stage_step(s, OW_SIM_ACT_FORWARD);
    OW_ASSERT(s->sim->player.pos[1] >= 1300);

    /* When the mission begins again it is shut again. */
    ow_sim_reset(s->sim, 5u);
    OW_ASSERT_EQ_INT(picture(s, door), 0);
    stage_step(s, 0u);
    OW_ASSERT_EQ_INT(picture(s, door), 0);
    stage_free(s);

    /* With his back to it, it stays shut until he turns round. */
    s = stage_new();
    (void)put_show(&s->level);
    stage_open(s, 0, 2500, 100);
    stage_run(s, 100, 0u);
    OW_ASSERT_EQ_INT(picture(s, door), 0);
    for (i = 0; i < 200 && picture(s, door) == 0; i++) stage_step(s, OW_SIM_ACT_TURN_LEFT);
    OW_ASSERT_EQ_INT(picture(s, door), 1);
    stage_free(s);
}

/* Something breaks into eight pieces: twelve random numbers, and those of what
 * moves in it, which goes on once if the last picture did not show it. There
 * are places for the pieces of four. */
static void test_pieces(void)
{
    stage *s = stage_new();
    small_level *l = &s->level;
    const int32_t at[3] = {0, 3000, 100};
    uint32_t none[3], moving, seed;
    int i, k;
    for (i = 0; i < 3; i++) none[i] = small_nothing(l);
    moving = small_moving(l, 0u, 3u, none);
    l->raw[moving + 0x0Au] = 2u; /* any but the last */
    small_hang(l, SMALL_THINGS, small_group(l, 0, -3000, 0, 100u, moving)); /* behind him */
    stage_open(s, 0, 0, 100);
    stage_run(s, 3, 0u);
    for (i = 0; i < 5; i++) {
        const int draws = i == 0 ? 13 : i < 4 ? 12 : 0;
        seed = s->sim->rng_state;
        for (k = 0; k < draws; k++) seed = seed * 0x41C64E6Du + 0x3039u;
        ow_ai_break(s->sim, moving, at, 12, 40);
        OW_ASSERT_EQ_U32(s->sim->rng_state, seed);
    }
    stage_free(s);
}

/* A mission that begins again finds everything as it was, in the level and in
 * the suits, and goes the same way. */
static void test_once_more(void)
{
    stage *s = stage_new();
    small_level *l = &s->level;
    const uint32_t nothing = small_nothing(l), shapes[5] = {nothing, nothing, nothing, nothing, nothing};
    const uint32_t moves = small_moving(l, 0u, 5u, shapes);
    uint8_t seen[2][30];
    int again, i;
    l->raw[moves + 0x0Au] = 2u; /* any but the last */
    small_hang(l, SMALL_THINGS, small_group(l, 0, 3000, 100, 100u, moves));
    stage_open(s, 0, 0, 100);
    for (again = 0; again < 2; again++) {
        ow_sim_reset(s->sim, 5u);
        OW_ASSERT_EQ_INT(s->sim->dpc.raw_data[moves + 0x0Cu], 0);
        OW_ASSERT(s->sim->picture.open == 0 && s->sim->picture.model_count == 0u && s->sim->picture.clock.frames == 0u);
        for (i = 0; i < 30; i++) {
            stage_step(s, 0u);
            seen[again][i] = s->sim->dpc.raw_data[moves + 0x0Cu];
        }
        OW_ASSERT_EQ_INT((int)s->sim->picture.clock.frames, 30);
    }
    OW_ASSERT(memcmp(seen[0], seen[1], sizeof seen[0]) == 0);
    for (i = 1; i < 30 && seen[0][i] == seen[0][0]; i++) {}
    OW_ASSERT(i < 30);
    stage_free(s);
}

/* A suit for a player: the wings, the jets' flame, the flash of his gun, how far
 * the wings are open and the torso, with ids that go by its own, and something that moves on
 * in every picture in which it is drawn, wherever that is */
enum { SUIT = 200, STEPS = 120 };

typedef struct small_suit {
    small_level  file;
    ow_dpc_scene scene;
    uint32_t     flame, goes_on, wings, jets, flash, unfolds, torso;
} small_suit;

static small_suit *suit_new(int always)
{
    small_suit *u = (small_suit *)calloc(1u, sizeof *u);
    small_level *l = &u->file;
    uint32_t none[STEPS], two[2], i;
    if (u == NULL) abort();
    small_begin(l);
    for (i = 0u; i < STEPS; i++) none[i] = i == 0u ? small_nothing(l) : none[0];
    u->flame = small_moving(l, 0u, 8u, none);
    l->raw[u->flame + 0x0Au] = 2u; /* any but the last */
    u->goes_on = small_moving(l, 0u, STEPS, none);
    l->raw[u->goes_on + 0x12u] = (uint8_t)always;
    two[0] = none[0];
    two[1] = u->flame;
    u->wings = small_switch(l, SUIT + OW_SUIT_GLIDER, 0u, 2u, none);
    u->jets = small_switch(l, SUIT + OW_SUIT_JETS, 0u, 2u, two);
    u->flash = small_switch(l, SUIT + OW_SUIT_FLASH, 0u, 2u, none);
    u->unfolds = small_switch(l, SUIT + OW_SUIT_WINGS, 0u, 9u, none);
    u->torso = small_switch(l, SUIT + OW_SUIT_HURT, 0u, 2u, none);
    small_hang(l, SMALL_THINGS, u->wings);
    small_hang(l, SMALL_THINGS, u->jets);
    small_hang(l, SMALL_THINGS, u->flash);
    small_hang(l, SMALL_THINGS, u->unfolds);
    small_hang(l, SMALL_THINGS, u->torso);
    small_hang(l, SMALL_THINGS, u->goes_on);
    wr_le16(l->raw + SMALL_THINGS + 2u, SUIT);
    l->raw[SMALL_THINGS + 0x15u] = 4u; /* no look whether it is in view */
    small_load(l, &u->scene);
    u->scene.root_offset = SMALL_THINGS;
    return u;
}

static void suit_free(small_suit *u)
{
    ow_dpc_free(&u->scene);
    free(u);
}

/* The next picture: how many numbers it draws */
static int next_picture(ow_sim *sim)
{
    uint32_t seed = sim->rng_state;
    int n = 0;
    ow_picture_step(sim);
    for (; seed != sim->rng_state && n < 99; n++) seed = seed * 0x41C64E6Du + 0x3039u;
    return n;
}

/* The model has already been visited at rng_pictured. On this empty
 * stage ow_panel_finish then draws once for each of five nonempty gauges
 * and three times for the radar ring, even when the jitter mask is zero.
 * Check both boundaries. An extra draw cannot hide in the cockpit count. */
static void check_suit_draws(ow_sim *sim, int draws)
{
    uint32_t expected = sim->rng_state;
    int total = next_picture(sim);
    int i;
    for (i = 0; i < draws; ++i) expected = expected * 0x41C64E6Du + 0x3039u;
    OW_ASSERT_EQ_U32(sim->rng_pictured, expected);
    OW_ASSERT_EQ_INT(total, draws + 5 + 3);
}

static void test_his_own_figure(void)
{
    stage *s = stage_new();
    small_suit *suit = suit_new(0), *other = suit_new(1);
    ow_sim *sim = s->sim;
    ow_body_state *b = &sim->player.combat.body;
    const ow_anim_model *seen;
    int i, now = 0;
    stage_open(s, 0, 0, 100);
    sim->suit_model[sim->player.combat.gender != 0] = &suit->scene;
    sim->suit_model[sim->player.combat.gender == 0] = &other->scene;
    ow_picture_reset(sim);
    sim->camera.view = OW_VIEW_NEAR;
    b->jet_active = 0u;
    for (i = 0; i < 3; i++) check_suit_draws(sim, 0);
    seen = ow_picture_model(sim, &suit->scene);
    OW_ASSERT(seen != NULL && seen->raw != suit->scene.raw_data);
    now = seen->raw[suit->goes_on + 0x0Cu];
    OW_ASSERT(now >= 3); /* he and his shadow share it, and the first picture has only one mark */
    OW_ASSERT_EQ_INT(ow_picture_model(sim, &other->scene)->raw[other->goes_on + 0x0Cu], 3); /* nobody wears that */

    /* From his own eyes he is not to be seen, and one picture later neither is
     * his shadow. (One picture more, and the mark of the last one that had him
     * would still count for the next, here as in the original.) */
    sim->camera.view = OW_VIEW_FIRST;
    for (i = 0; i < 3; i++) (void)next_picture(sim);
    OW_ASSERT_EQ_INT(seen->raw[suit->goes_on + 0x0Cu], now + 1);
    sim->camera.view = OW_VIEW_FAR;
    (void)next_picture(sim);
    OW_ASSERT_EQ_INT(seen->raw[suit->goes_on + 0x0Cu], now + 2);
    /* The dead are to be seen from everywhere, or if they are gone at least their shadows. */
    sim->camera.view = OW_VIEW_FIRST;
    b->dead = 1u;
    for (i = 0; i < 4; i++) {
        b->hidden = i >= 2;
        (void)next_picture(sim);
        OW_ASSERT_EQ_INT(seen->raw[suit->goes_on + 0x0Cu], now + 3 + i);
    }
    b->dead = b->hidden = 0u;
    sim->camera.view = OW_VIEW_NEAR;

    /* What he wears goes by what he does. */
    for (i = 0; i < 8; i++) {
        const int jets = i >> 2, open = i >> 1 & 1, hurt = i & 1;
        b->jet_active = (uint8_t)jets;
        b->glider_active = (uint8_t)open;
        b->glider_anim_cnt = open ? 5 : 0;
        sim->player.max_hp = 50;
        sim->player.hp = hurt ? 24 : 25;
        check_suit_draws(sim, jets); /* the flame is any of its pictures */
        OW_ASSERT_EQ_INT(seen->raw[suit->jets + 7u], jets);
        OW_ASSERT_EQ_INT(seen->raw[suit->wings + 7u], open);
        OW_ASSERT_EQ_INT(seen->raw[suit->unfolds + 7u], open ? 5 : 0);
        OW_ASSERT_EQ_INT(seen->raw[suit->torso + 7u], hurt);
    }
    b->glider_active = 0u; /* they fold */
    b->glider_anim_cnt = 2;
    (void)next_picture(sim);
    OW_ASSERT_EQ_INT(seen->raw[suit->wings + 7u], 1);
    OW_ASSERT_EQ_INT(seen->raw[suit->unfolds + 7u], 2);
    b->glider_active = 1u;
    b->glider_anim_cnt = 0;
    (void)next_picture(sim);
    OW_ASSERT_EQ_INT(seen->raw[suit->wings + 7u], 1);
    OW_ASSERT_EQ_INT(seen->raw[suit->unfolds + 7u], 0);

    sim->suit_model[0] = sim->suit_model[1] = NULL; /* without the game's files there is nothing to see */
    now = seen->raw[suit->goes_on + 0x0Cu];
    (void)next_picture(sim);
    OW_ASSERT_EQ_INT(seen->raw[suit->goes_on + 0x0Cu], now);
    stage_free(s);
    suit_free(suit);
    suit_free(other);
}

/* An update. Returns how many shots of that unit it adds, from that weapon. */
static int new_shots(stage *s, int32_t unit, int32_t weapon)
{
    int before[OW_SIM_MAX_PROJECTILES], i, n = 0;
    for (i = 0; i < (int)OW_SIM_MAX_PROJECTILES; i++) before[i] = s->sim->projectiles[i].active;
    stage_step(s, 0u);
    for (i = 0; i < (int)OW_SIM_MAX_PROJECTILES; i++) {
        const ow_sim_projectile *p = &s->sim->projectiles[i];
        n += p->active && !before[i] && p->owner_unit == unit && p->weapon_id == weapon;
    }
    return n;
}

/* A squadmate's suit shows how he is, and what he does. */
static void test_a_mates_figure(void)
{
    int glider, i, flashes = 0;
    for (glider = 0; glider < 2; glider++) {
        stage *s = stage_new();
        small_suit *suit = suit_new(0);
        const ow_anim_model *seen;
        ow_ai_member_view v;
        ow_ai_hit hit;
        small_mission(s->mis, 0, glider ? -3000 : 0, glider ? 3000 : 100);
        s->mis->squadmates[0] = 1;
        s->mis->mission_start = glider ? 2 : 0;
        (void)add_unit(s->mis, "Laborer", 1020, 1, 1u, 0u, 300, 1500, 100);
        small_load(&s->level, &s->scene);
        ow_sim_init(s->sim);
        OW_ASSERT_EQ_INT(ow_sim_load(s->sim, "stage", s->mis, &s->scene, NULL, 5u), 0);
        s->sim->suit_model[0] = s->sim->suit_model[1] = &suit->scene;
        ow_picture_reset(s->sim);
        memset(&hit, 0, sizeof hit);
        hit.damage = hit.least = 1;
        hit.side = 1;
        for (i = 0; i < 60; i++) {
            int fires;
            s->sim->player.hp = s->sim->players[0].hp = 50;
            s->sim->camera.view = OW_VIEW_FIRST; /* the player wears the same, but is not to be seen */
            if (i > 20) ow_ai_hurt(s->sim, 0u, 0, &hit);
            fires = new_shots(s, 0, 0); /* his first weapon, which alone has a flash */
            seen = ow_picture_model(s->sim, &suit->scene);
            OW_ASSERT_EQ_INT(ow_ai_member_get(s->sim, 0u, 0, &v), 1);
            OW_ASSERT(seen != NULL && v.marine && v.shown);
            OW_ASSERT_EQ_INT(v.gliding, glider);
            OW_ASSERT_EQ_INT(seen->raw[suit->torso + 7u], v.hp < 25);
            OW_ASSERT_EQ_INT(seen->raw[suit->jets + 7u], v.thrust != 0);
            OW_ASSERT_EQ_INT(seen->raw[suit->wings + 7u], glider);
            OW_ASSERT_EQ_INT(seen->raw[suit->unfolds + 7u], glider ? 8 : 7);
            OW_ASSERT_EQ_INT(seen->raw[suit->flash + 7u], fires);
            flashes += seen->raw[suit->flash + 7u];
        }
        OW_ASSERT(v.hp < 25);
        stage_free(s);
        suit_free(suit);
    }
    OW_ASSERT(flashes > 1);
}

/* A Hydran's model shows a motion and a frame of it, a queen's what is left of
 * her, and twice how far she is open. */
static void test_a_hydrans_figure(void)
{
    static const struct { uint16_t type; int motion, frame, again; } who[] = {{1020, 1, 2, 0}, {1170, 2, 4, 5}};
    size_t w;
    for (w = 0u; w < sizeof who / sizeof who[0]; w++) {
        stage *s = stage_new();
        small_suit *body = (small_suit *)calloc(1u, sizeof *body);
        small_level *l;
        const ow_anim_model *seen;
        ow_ai_member_view v;
        ow_ai_hit hit;
        uint32_t none[32], part[OW_ANIM_PARTS], ui;
        int i, k, motions = 0, frames = 0, last = -1;
        OW_ASSERT(body != NULL);
        l = &body->file;
        small_begin(l);
        for (i = 0; i < 32; i++) none[i] = i == 0 ? small_nothing(l) : none[0];
        for (i = 1; i < OW_ANIM_PARTS; i++) {
            part[i] = small_switch(l, (uint16_t)(who[w].type + i), 0u, 32u, none);
            small_hang(l, SMALL_THINGS, part[i]);
        }
        small_hang(l, SMALL_THINGS, small_moving(l, 0u, 2u, none));
        wr_le16(l->raw + SMALL_THINGS + 2u, who[w].type);
        small_load(l, &body->scene);
        body->scene.root_offset = SMALL_THINGS;

        small_mission(s->mis, 0, 0, 100);
        ui = add_unit(s->mis, "Hydran", (int16_t)who[w].type, 1, 1u, 0u, 300, 1500, 100);
        small_load(&s->level, &s->scene);
        ow_sim_init(s->sim);
        OW_ASSERT_EQ_INT(ow_sim_load(s->sim, "stage", s->mis, &s->scene, NULL, 5u), 0);
        s->sim->actor_model[ui] = &body->scene;
        ow_picture_reset(s->sim);
        memset(&hit, 0, sizeof hit);
        hit.damage = hit.least = 30;
        for (i = 0; i < 200; i++) {
            s->sim->player.hp = s->sim->players[0].hp = 50;
            if (i == 100) ow_ai_hurt(s->sim, ui, 0, &hit);
            stage_step(s, 0u);
            OW_ASSERT_EQ_INT(ow_ai_member_get(s->sim, ui, 0, &v), 1);
            seen = ow_picture_model(s->sim, &body->scene);
            OW_ASSERT(seen != NULL);
            if (!v.shown) break;
            k = who[w].again != 0 ? who[w].frame : who[w].frame + v.motion;
            OW_ASSERT_EQ_INT(seen->raw[part[who[w].motion] + 7u], v.motion);
            if (k < OW_ANIM_PARTS) OW_ASSERT_EQ_INT(seen->raw[part[k] + 7u], v.frame);
            if (who[w].again != 0) OW_ASSERT_EQ_INT(seen->raw[part[who[w].again] + 7u], v.frame);
            motions |= 1 << v.motion;
            frames += v.frame != last;
            last = v.frame;
        }
        OW_ASSERT(i >= 100 && frames > 5 && (motions != 1 || who[w].again != 0));
        stage_free(s);
        ow_dpc_free(&body->scene);
        free(body);
    }
}

/* His shadow is on the ground below him, and his figure where he is: here one
 * of them only is in view. */
static void test_his_shadow(void)
{
    int up;
    for (up = 0; up < 2; up++) {
        stage *s = stage_new();
        small_suit *suit = suit_new(0);
        ow_sim *sim = s->sim;
        ow_body_state *b = &sim->player.combat.body;
        const ow_anim_model *seen;
        int32_t i, was;
        stage_open(s, 0, 0, 100);
        sim->suit_model[0] = sim->suit_model[1] = &suit->scene;
        ow_picture_reset(sim);
        suit->scene.raw_data[SMALL_THINGS + 0x15u] = 0u; /* now it has to be in view, */
        wr_le32(suit->scene.raw_data + SMALL_THINGS + 0x10u, 60u); /* and is small */
        sim->camera.view = OW_VIEW_DROP;
        sim->camera.pos[0] = 0;
        sim->camera.pos[1] = -2000;
        sim->camera.pos[2] = 100;
        b->view[0] = b->view[1] = b->view[2] = 0;
        b->figure[0] = b->figure[1] = 0;
        b->figure[2] = up ? 5000 : 100;
        b->ground_z = up ? 100 : -5000;
        for (i = was = 0; i < 6; i++) {
            (void)next_picture(sim);
            seen = ow_picture_model(sim, &suit->scene);
            if (i == 1) was = seen->raw[suit->goes_on + 0x0Cu];
        }
        OW_ASSERT_EQ_INT(seen->raw[suit->goes_on + 0x0Cu], was + 4);
        b->figure[2] = 5000;
        b->ground_z = -5000; /* neither */
        for (i = 0; i < 3; i++) (void)next_picture(sim);
        OW_ASSERT_EQ_INT(seen->raw[suit->goes_on + 0x0Cu], was + 4);
        stage_free(s);
        suit_free(suit);
    }
}

/* One sees as far as the mission says, and in ANUB05 the level only as far as
 * the camera reaches (ow_body_camera). */
static void test_how_far_one_sees(void)
{
    static const struct { uint32_t clip; int32_t reach, y; int level, figure; } cases[] = {
        {1000u, 0, 3000, 1, 1}, {60u, 0, 3000, 0, 0}, {1000u, 60, 3000, 0, 1}, {60u, 1000, 3000, 1, 0}, {1000u, 0, -9000, 0, 0},
    };
    size_t c;
    for (c = 0u; c < sizeof cases / sizeof cases[0]; c++) {
        stage *s = stage_new();
        small_level *l = &s->level;
        small_suit *suit = suit_new(0);
        ow_sim *sim = s->sim;
        uint32_t none[STEPS], part, i;
        int32_t was[2] = {0, 0};
        const uint8_t *his;
        for (i = 0u; i < STEPS; i++) none[i] = i == 0u ? small_nothing(l) : none[0];
        part = small_moving(l, 0u, STEPS, none);
        small_hang(l, SMALL_THINGS, small_group(l, 0, cases[c].y, 100, 100u, part));
        stage_open(s, 0, 0, 100);
        sim->suit_model[0] = sim->suit_model[1] = &suit->scene;
        ow_picture_reset(sim);
        suit->scene.raw_data[SMALL_THINGS + 0x15u] = 0u;
        wr_le32(suit->scene.raw_data + SMALL_THINGS + 0x10u, 100u);
        sim->mission.atmo_raw.clip_range = cases[c].clip;
        sim->camera.reach = cases[c].reach;
        sim->camera.view = OW_VIEW_DROP;
        sim->camera.pos[0] = sim->camera.pos[1] = 0;
        sim->camera.pos[2] = 100;
        memset(sim->player.combat.body.view, 0, sizeof sim->player.combat.body.view);
        sim->player.combat.body.figure[0] = 0;
        sim->player.combat.body.figure[1] = cases[c].y;
        sim->player.combat.body.figure[2] = 100;
        sim->player.combat.body.ground_z = 100;
        for (i = 0u; i < 5u; i++) {
            (void)next_picture(sim);
            his = ow_picture_model(sim, &suit->scene)->raw + suit->goes_on;
            if (i == 1u) {
                was[0] = sim->dpc.raw_data[part + 0x0Cu];
                was[1] = his[0x0C];
            }
        }
        OW_ASSERT_EQ_INT(sim->dpc.raw_data[part + 0x0Cu] - was[0], cases[c].level ? 3 : 0);
        OW_ASSERT_EQ_INT(his[0x0C] - was[1], cases[c].figure ? 3 : 0);
        stage_free(s);
        suit_free(suit);
    }
}

/* Everybody's figure gives them, not only the player (0x453C6A). */
static void test_a_squad_in_a_zone(void)
{
    const small_box there = {1800, 2200, 1800, 2200, -50, 400};
    stage *s = stage_new();
    uint32_t pictures[2], span;
    int who;
    pictures[0] = small_nothing(&s->level);
    pictures[1] = small_nothing(&s->level);
    span = small_switch(&s->level, 7018u, 0u, 2u, pictures);
    small_hang(&s->level, SMALL_THINGS, span);
    (void)small_zone(&s->level, 0u, 0u, there, 2u, span);
    small_mission(s->mis, 0, 0, 100);
    small_load(&s->level, &s->scene);
    who = (int)add_unit(s->mis, "Laborer", 1020, 1, 1u, 0u, 2000, 2000, 100);
    ow_sim_init(s->sim);
    OW_ASSERT_EQ_INT(ow_sim_load(s->sim, "stage", s->mis, &s->scene, NULL, 5u), 0);
    stage_run(s, 5, 0u);
    OW_ASSERT(s->sim->units[who].alive);
    OW_ASSERT_EQ_INT(picture(s, span), 1);
    stage_free(s);
}

/* ---- zones ----------------------------------------------------------------- */

typedef struct zone_case {
    uint16_t id;
    int32_t vz;   /* what an update in it does to his fall, */
    int32_t hp;   /* and to his health */
    int     water, sound;
} zone_case;

static void test_zones(void)
{
    static const small_box all = {-3000, 3000, -3000, 3000, -100, 3000};
    static const zone_case cases[] = {
        {OW_VOL_WATER, 0, 0, 1, 0x5B},     {OW_VOL_CURRENT_0, -0x10, 0, 0, 0}, {OW_VOL_CURRENT_1, -0x20, 0, 0, 0},
        {OW_VOL_CURRENT_2, -0x30, 0, 0, 0}, {OW_VOL_LAVA, 0, -1, 0, 0},
    };
    size_t i;
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        stage *with = stage_new(), *without = stage_new();
        const zone_case *c = &cases[i];
        (void)small_zone(&with->level, c->id, 0u, all, 3u, 0u);
        stage_open(with, 0, 0, 2500);
        stage_open(without, 0, 0, 2500);
        with->sim->player.armor = without->sim->player.armor = 0;
        stage_run(with, 1, 0u);
        stage_run(without, 1, 0u);
        OW_ASSERT_EQ_INT(with->sim->player.combat.body.in_water, c->water);
        if (c->vz != 0)
            OW_ASSERT_EQ_INT(with->sim->player.combat.body.vel[2] - without->sim->player.combat.body.vel[2], c->vz);
        OW_ASSERT(c->hp == 0 ? with->sim->player.hp == without->sim->player.hp
                             : with->sim->player.hp < without->sim->player.hp);
        if (c->sound) OW_ASSERT_EQ_INT(with->sounds[c->sound], 1);
        stage_run(with, 5, 0u);
        if (c->sound) OW_ASSERT_EQ_INT(with->sounds[c->sound], 1); /* only as he comes in */
        stage_free(with);
        stage_free(without);
    }
}

/* Acid takes one from him now and then, in one update of sixteen. But it counts
 * as water, and there a third less of one is nothing (0x471DBF): it costs him
 * no more than a draw in every update. */
static void test_acid(void)
{
    static const small_box all = {-3000, 3000, -3000, 3000, -100, 3000};
    stage *s = stage_new();
    int i;
    (void)small_zone(&s->level, OW_VOL_ACID, 0u, all, 3u, 0u);
    stage_open(s, 0, 0, 100);
    s->sim->player.armor = 0;
    for (i = 0; i < 640; i++) {
        stage_step(s, 0u);
        OW_ASSERT_EQ_INT(s->sim->player.hp, 50);
    }
    OW_ASSERT_EQ_INT(s->sim->player.combat.body.in_water, 1);
    stage_free(s);
}

/* It is his end: 500 of damage, below 0, and nothing is left of him to be
 * seen. A shot still meets him. */
static void test_a_kill_zone(void)
{
    static const small_box low = {-3000, 3000, -3000, 3000, -100, 200};
    stage *s = stage_new();
    int i;
    (void)small_zone(&s->level, OW_VOL_KILLZONE, 0u, low, 3u, 0u);
    stage_open(s, 0, 0, 1500);
    s->sim->player.armor = 0;
    for (i = 0; i < 200 && s->sim->player.hp > 0; i++) stage_step(s, 0u);
    OW_ASSERT(s->sim->player.hp <= 0);
    OW_ASSERT_EQ_INT(s->sim->player.hp, 50 - 500);
    OW_ASSERT_EQ_INT(s->sim->player.combat.body.dead, 1);
    OW_ASSERT_EQ_INT(s->sim->player.combat.body.hidden, 1);
    { /* nothing is left of him to be seen, but shots still end where he fell (0x477B17) */
        const int32_t *at = s->sim->player.pos;
        const ow_sim_projectile *pr = shoot(s, OW_WEAP_PULSE_RIFLE, at[0], at[1] - 900, at[2], 0, 0);
        const ow_sim_projectile *past = shoot(s, OW_WEAP_PULSE_RIFLE, at[0] + 900, at[1] - 900, at[2], 0, 0);
        const int32_t y = at[1];
        stage_run(s, 7, 0u);
        OW_ASSERT_EQ_INT(pr->active, 0);
        OW_ASSERT(past->active && past->pos[1] > y + 500);
        OW_ASSERT_EQ_INT(s->sim->player.hp, 50 - 500);
    }
    stage_run(s, 600, 0u);
    OW_ASSERT_EQ_INT(s->sim->mission_result, OW_MISSION_PLAYER_DEAD);
    stage_free(s);
}

/* The updraft lifts only somebody with open wings. */
static void test_an_updraft(void)
{
    static const small_box all = {-3000, 3000, -4000, 8000, -100, 6000};
    int wings;
    for (wings = 0; wings < 2; wings++) {
        stage *s = stage_new();
        int32_t rise;
        (void)small_zone(&s->level, OW_VOL_UPDRAFT, 0u, all, 3u, 0u);
        stage_open(s, 0, -2000, 3000);
        s->sim->player.combat.body.glider_active = (uint8_t)wings;
        s->sim->player.combat.body.air_speed = 600;
        stage_run(s, 20, 0u);
        rise = s->sim->player.combat.body.vel[2];
        OW_ASSERT(wings ? rise > 100 : rise < 0);
        stage_free(s);
    }
}

/* The two zones that tell the script of him, each only once */
static void test_the_script_is_told(void)
{
    static const small_box a = {-300, 300, 400, 800, -50, 500};
    stage *s = stage_new();
    int i;
    (void)small_zone(&s->level, OW_VOL_AREA_TRIG_0, 0u, a, 3u, 0u);
    small_mission(s->mis, 0, 0, 100);
    s->mis->counter_count = 1u;
    s->mis->trigger_count = 1u;
    s->mis->triggers[0].kind = 1u; /* unit 0 touches it */
    s->mis->triggers[0].params[1] = 5;
    s->mis->triggers[0].params[2] = OW_VOL_AREA_TRIG_0;
    s->mis->action_count = 1u;
    s->mis->actions[0].kind = 4u; /* counter 0 gets one more */
    s->mis->actions[0].params[1] = 4;
    s->mis->actions[0].params[2] = 1;
    small_load(&s->level, &s->scene);
    ow_sim_init(s->sim);
    OW_ASSERT_EQ_INT(ow_sim_load(s->sim, "stage", s->mis, &s->scene, NULL, 5u), 0);
    stage_run(s, 40, 0u);
    OW_ASSERT_EQ_INT(s->sim->counters[0], 0);
    for (i = 0; i < 300 && s->sim->player.pos[1] < 900; i++) stage_step(s, OW_SIM_ACT_FORWARD);
    OW_ASSERT_EQ_INT(s->sim->counters[0], 1);
    for (i = 0; i < 300 && s->sim->player.pos[1] > 500; i++) stage_step(s, OW_SIM_ACT_BACK);
    OW_ASSERT_EQ_INT(s->sim->counters[0], 1);
    stage_free(s);
}

/* ---- the coarse grid (0x4DFB18) -------------------------------------------- */

/* Where the level's own table says that there is nothing, the player's body
 * meets nothing: this one leaves out the right half, and there he walks through
 * the wall. The ground under him is looked for with a ray, which does not ask. */
static void test_the_coarse_grid(void)
{
    int side;
    for (side = 0; side < 2; side++) {
        stage *s = stage_new();
        uint8_t *raw = s->level.raw;
        const uint32_t grid = small_node(&s->level, 0x1Cu + 8u * 4u);
        const int32_t x = side ? 1500 : -1500;
        uint32_t bits = 0u, i;
        const small_box wall = {-4000, 4000, 1000, 1100, 0, 500};
        int32_t in[3] = {x, 1050, 100}, out[3] = {9000, 0, 0};
        small_hang(&s->level, SMALL_THINGS, small_solid(&s->level, 0u, wall));
        wr_le32(raw + 0x08u, 0x34000000u); /* only levels of a later date have one */
        wr_le32(raw + 0x1Cu, small_ptr(grid));
        for (i = 0u; i < 3u; i++) {
            wr_le32s(raw + grid + i * 4u, -128);          /* from there, in units of 32 */
            wr_le32s(raw + grid + 0xCu + i * 4u, 256);    /* four cells of 64 a side */
        }
        wr_le32(raw + grid + 0x18u, 64u);
        for (i = 0u; i < 64u; i++) {
            if (i % 4u < 2u) bits |= 1u << (i % 32u);
            if (i % 32u == 31u) {
                wr_le32(raw + grid + 0x1Cu + i / 32u * 4u, bits);
                bits = 0u;
            }
        }
        stage_open(s, x, 0, 200);
        OW_ASSERT_EQ_INT(ow_dpc_cell_empty(&s->sim->dpc, in), side);
        OW_ASSERT_EQ_INT(ow_dpc_cell_empty(&s->sim->dpc, out), 0); /* outside it says nothing */
        stage_run(s, 100, OW_SIM_ACT_FORWARD);
        OW_ASSERT(side ? s->sim->player.pos[1] > 1100 : s->sim->player.pos[1] < 1000);
        OW_ASSERT(s->sim->player.pos[2] > 0);
        stage_free(s);
    }
}

/* ---- what the scripts do --------------------------------------------------- */

/* Effect 1 brings down every structure (0x427FF8). A door is none. */
static void test_the_doors_outlast_the_structures(void)
{
    stage *s = stage_new();
    const uint32_t door = put_door(&s->level, OW_DOOR_PLAIN, 1u);
    small_mission(s->mis, 0, 0, 100);
    s->mis->trigger_count = 1u;
    s->mis->triggers[0].kind = 5u; /* when the mission begins */
    s->mis->action_count = 1u;
    s->mis->actions[0].params[0] = 1; /* kind 0, params 1 and 2: effect 1 */
    s->mis->actions[0].params[1] = 2;
    small_load(&s->level, &s->scene);
    ow_sim_init(s->sim);
    OW_ASSERT_EQ_INT(ow_sim_load(s->sim, "stage", s->mis, &s->scene, NULL, 5u), 0);
    stage_run(s, 40, 0u);
    OW_ASSERT(s->sim->trigger_fire_count[0] >= 1u);
    OW_ASSERT_EQ_INT(s->sim->structures.count, 0);
    OW_ASSERT_EQ_INT(picture(s, door), 0);
    OW_ASSERT_EQ_INT(ow_door_open(s->sim, 1), 1);
    stage_run(s, 4, 0u);
    OW_ASSERT_EQ_INT(picture(s, door), 2);
    stage_free(s);
}

/* Effect 11 (0x486F60): shots that nobody has fired and that hurt nobody */
static void test_a_comet(void)
{
    stage *s = stage_new();
    int i, k, comets = 0;
    stage_open(s, 0, 0, 100);
    ow_script_effect(s->sim, 11);
    for (i = 0; i < 400; i++) {
        stage_step(s, 0u);
        for (k = 0; k < (int)OW_SIM_MAX_PROJECTILES; k++) {
            const ow_sim_projectile *pr = &s->sim->projectiles[k];
            if (!pr->active || pr->weapon_id != OW_PROJ_COMET) continue;
            comets++;
            OW_ASSERT_EQ_INT(pr->damage, 0);
            OW_ASSERT(pr->ttl <= 240);
        }
    }
    OW_ASSERT(comets > 0);
    OW_ASSERT_EQ_INT(s->sim->player.hp, 50);
    stage_free(s);
}

/* ---- fires ----------------------------------------------------------------- */

enum { DOWNWARDS = 1024 };

/* The eight of a cluster grenade that has gone just into a wall: each begins
 * its way at its own place (0x41E5A2), not at the grenade's. Those that fly
 * away from the wall come out of it, and the others go off at once. */
static void test_bomblets(void)
{
    static const small_box wall = {-3000, 3000, 2000, 2400, 0, 3000};
    stage *s = stage_new();
    int i, k, left = 0, gone = 0;
    small_hang(&s->level, SMALL_THINGS, small_solid(&s->level, 0u, wall));
    stage_open(s, 0, 0, 100);
    for (k = 0; k < 12; k++) {
        /* its last step has taken it just into the wall */
        const ow_sim_projectile *grenade = shoot(s, OW_WEAP_CLUSTER_GRENADE, k * 100 - 600, 1907, 1500, 0, 0);
        int flying = 0;
        for (i = 0; i < 20 && grenade->active && grenade->weapon_id == OW_WEAP_CLUSTER_GRENADE; i++) stage_step(s, 0u);
        for (i = 0; i < (int)OW_SIM_MAX_PROJECTILES; i++) {
            const ow_sim_projectile *pr = &s->sim->projectiles[i];
            if (!pr->active || pr->weapon_id != OW_PROJ_BOMBLET) continue;
            flying++;
            OW_ASSERT(pr->move.vel[1] < 0.0f); /* back to where the grenade has come from */
        }
        OW_ASSERT(flying <= 8);
        left += flying;
        gone += 8 - flying;
        memset(s->sim->projectiles, 0, sizeof s->sim->projectiles);
    }
    OW_ASSERT(left > 20 && gone > 20);
    stage_free(s);
}

/* A napalm grenade burns for 1,200 60ths of a second in a circle of 480, and
 * takes a point of everybody who stands in it at the end of his update, whatever
 * armour he has (0x4706C6, 0x453E16). */
static void test_a_fire(void)
{
    stage *s = stage_new();
    const ow_combat_state *fires;
    int who, away, i, lit = 0;
    int32_t hp;
    float before;
    small_mission(s->mis, 0, 0, 100);
    small_load(&s->level, &s->scene);
    who = (int)add_unit(s->mis, "In it", 1020, 1, 1u, 0u, 2000, 2000, 100);
    away = (int)add_unit(s->mis, "Not in it", 1020, 1, 1u, 0u, 3500, 3500, 100);
    ow_sim_init(s->sim);
    OW_ASSERT_EQ_INT(ow_sim_load(s->sim, "stage", s->mis, &s->scene, NULL, 5u), 0);
    s->sim->units[who].unarmed = s->sim->units[away].unarmed = 1;
    stage_run(s, 5, 0u);
    fires = ow_combat_get_state(s->sim);
    OW_ASSERT_EQ_INT(fires->active_napalm_count, 0);
    (void)shoot(s, OW_WEAP_NAPALM_GRENADE, s->sim->player.pos[0], s->sim->player.pos[1] + 300, 60, DOWNWARDS, 0);
    (void)shoot(s, OW_WEAP_NAPALM_GRENADE, s->sim->units[who].pos[0], s->sim->units[who].pos[1] - 300, 60, DOWNWARDS, 0);
    for (i = 0; i < 40 && fires->active_napalm_count < 2u; i++) stage_step(s, 0u);
    OW_ASSERT_EQ_INT(fires->active_napalm_count, 2);
    OW_ASSERT_EQ_INT(fires->napalm[0].radius, 480);
    OW_ASSERT(ow_combat_in_fire(s->sim, s->sim->player.pos, NULL));
    OW_ASSERT(!ow_combat_in_fire(s->sim, s->sim->units[away].pos, NULL));

    before = fires->napalm[0].time;
    s->sim->players[0].armor = s->sim->player.armor = 40;
    s->sim->players[0].hp = s->sim->player.hp = 50;
    hp = s->sim->units[who].hp;
    OW_ASSERT(hp >= 4);
    stage_run(s, 3, 0u);
    OW_ASSERT_EQ_INT(s->sim->player.hp, 47);
    OW_ASSERT_EQ_INT(s->sim->units[who].hp, hp - 3);
    OW_ASSERT(before - fires->napalm[0].time > 5.8f && before - fires->napalm[0].time < 6.0f);
    stage_run(s, hp - 3, 0u);
    OW_ASSERT(!s->sim->units[who].alive);
    OW_ASSERT(s->sim->units[away].alive);

    /* there is room for 16 */
    for (i = 0; i < 20; i++) {
        (void)shoot(s, OW_WEAP_NAPALM_GRENADE, -3000 + 100 * i, -3000, 60, DOWNWARDS, 0);
        stage_run(s, 12, 0u);
        if ((int)fires->active_napalm_count > lit) lit = (int)fires->active_napalm_count;
    }
    OW_ASSERT_EQ_INT(lit, OW_COMBAT_MAX_NAPALM);
    for (i = 0; i < 620; i++) {
        s->sim->players[0].hp = s->sim->player.hp = 50;
        stage_step(s, 0u);
    }
    OW_ASSERT_EQ_INT(fires->active_napalm_count, 0);
    stage_free(s);
}

/* ---- his body ---------------------------------------------------------------- */

/* Head on into a wall at nearly full speed with the wings open (0x4314C1): they
 * burst, he cries out and loses 20 points, and the camera comes back to its
 * height. */
static void test_a_crash(void)
{
    static const small_box wall = {-1500, 1500, 2600, 2900, -100, 3000};
    int slow;
    for (slow = 0; slow < 2; slow++) {
        stage *s = stage_new();
        ow_body_state *b, *own;
        int32_t high;
        int i;
        small_hang(&s->level, SMALL_THINGS, small_solid(&s->level, 0u, wall));
        small_mission(s->mis, 0, 1500, 1500);
        s->mis->mission_start = 2;
        small_load(&s->level, &s->scene);
        ow_sim_init(s->sim);
        OW_ASSERT_EQ_INT(ow_sim_load(s->sim, "stage", s->mis, &s->scene, NULL, 5u), 0);
        b   = &s->sim->player.combat.body;
        own = &s->sim->players[0].combat.body;
        OW_ASSERT_EQ_INT(b->glider_active, 1);
        high = s->sim->camera.height[0];
        s->sim->players[0].armor = s->sim->player.armor = 0;
        own->vel[1] = b->vel[1] = 2200;
        for (i = 0; i < 200 && b->glider_active; i++) {
            if (slow) { /* they have stalled, and he was walking when he opened them */
                own->glider_stalled = b->glider_stalled = 1u;
                own->walk_flag      = b->walk_flag      = 1u;
                own->vel[1]         = b->vel[1]         = 0x100;
            }
            stage_step(s, 0u);
        }
        OW_ASSERT_EQ_INT(b->glider_active, 0);
        OW_ASSERT_EQ_INT(b->glider_stalled, slow); /* the crash does not touch that (+0x22) */
        OW_ASSERT_EQ_INT(s->sim->player.hp, 30);
        OW_ASSERT_EQ_INT(b->angles[0], 0);
        OW_ASSERT_EQ_INT(b->ang_vel[2], 0);
        OW_ASSERT(s->sounds[0x4F] > 0);
        OW_ASSERT(s->sounds[0x30] + s->sounds[0x31] > 0);
        OW_ASSERT(s->sim->camera.height[0] < high - 0x1C); /* 0x20 down, and on its way up again */
        stage_free(s);
    }
}

/* With the wings out and something under him, his nose goes up or down by a
 * number that the last shot of the same update has left (0x43134A): the
 * distance of the terrain's cell that is below it, or the side of a solid
 * that it has come near. */
static void test_what_shots_leave(void)
{
    enum { UP = 0xB40 };
    static const struct { int shots, x, y; int16_t distance; int32_t nose, left; } cases[] = {
        {0, 0, 0, 300, 0, 0},
        {1, -22000, 2000, 300, UP, 300 * 65536 + 2789},
        {1, -22000, 2000, -300, -UP, -300 * 65536 + 2789},
        {1, -32000, 2000, 300, 0, 0}, /* beside the terrain */
        {1, 20000, 2000, 300, -UP, -20000},
        {1, 20000, -6000, 300, 0, 0}, /* too far from the tower */
    };
    static const int16_t steep[3] = {0, 3000, 2789};
    static const small_box ground = {-2000, 2000, -2000, 2000, -400, 0}, tower = {19500, 20500, 3900, 4100, -100, 6000};
    size_t i;
    for (i = 0u; i < sizeof cases / sizeof cases[0]; i++) {
        stage *s = stage_bare();
        small_level *l = &s->level;
        ow_body_state *b, *own;
        small_hang(l, SMALL_THINGS, small_group(l, 0, 0, 0, 3000u, small_solid(l, 0u, ground)));
        small_hang(l, SMALL_THINGS, small_group(l, 20000, 4000, 3000, 5000u, small_solid(l, 0u, tower)));
        small_hang(l, SMALL_THINGS, small_slope(l, -24000, 0, steep, cases[i].distance));
        small_mission(s->mis, 0, 0, 500);
        s->mis->mission_start = 2;
        small_load(l, &s->scene);
        ow_sim_init(s->sim);
        OW_ASSERT_EQ_INT(ow_sim_load(s->sim, "stage", s->mis, &s->scene, NULL, 5u), 0);
        b   = &s->sim->player.combat.body;
        own = &s->sim->players[0].combat.body;
        stage_step(s, 0u);
        s->sim->players[0].pos[2] = s->sim->player.pos[2] = 90; /* his feet touch the ground */
        own->vel[2]     = b->vel[2]     = -200;
        own->ang_vel[0] = b->ang_vel[0] = 0;
        if (cases[i].shots) (void)shoot(s, OW_WEAP_PULSE_RIFLE, cases[i].x, cases[i].y, 2000, 0, 0);
        stage_step(s, 0u);
        OW_ASSERT_EQ_INT(b->glider_active, 1);
        OW_ASSERT_EQ_INT(s->sim->shot_left, cases[i].left);
        OW_ASSERT_EQ_INT(b->ang_vel[0], cases[i].nose);
        stage_free(s);
    }
}

/* While somebody carries him, his body is elsewhere already: the camera looks
 * after that, and shots still meet his figure (+0xEC), which stays where his own
 * last update has left it. */
static void test_somebody_carries_him(void)
{
    static const int32_t to[3] = {1500, 100, 700};
    stage *s = stage_new();
    ow_body_state *b;
    ow_body_camera cam;
    int32_t was[3], near_body[3], near_figure[3];
    int16_t view[3], turned;
    stage_open(s, 0, 0, 100);
    stage_run(s, 30, 0u);
    b = &s->sim->player.combat.body;
    memcpy(was, s->sim->player.pos, sizeof was);
    OW_ASSERT_EQ_INT(memcmp(b->figure, was, sizeof was), 0);

    cam = s->sim->camera;
    ow_body_camera_step(&cam, was, b, NULL, &s->sim->clock);
    memcpy(near_figure, cam.pos, sizeof near_figure);
    cam = s->sim->camera;
    memcpy(b->carried_to, to, sizeof to);
    memcpy(b->carried_ang, b->angles, sizeof b->carried_ang);
    b->carried = 1u;
    ow_body_camera_step(&cam, was, b, NULL, &s->sim->clock);
    memcpy(near_body, cam.pos, sizeof near_body);
    OW_ASSERT(near_body[0] > near_figure[0] + 100);

    /* When that turns him, the camera learns it with his own next update. */
    turned = ow_body_angle_wrap_16(b->angles[2] + 1000);
    for (cam.view = OW_VIEW_FIRST; cam.view <= OW_VIEW_HELICOPTER; cam.view++) {
        ow_body_camera seen[2];
        int i;
        for (i = 0; i < 2; i++) {
            seen[i] = cam;
            b->carried_ang[2] = i == 0 ? b->angles[2] : turned;
            memcpy(view, b->view, sizeof view);
            ow_body_camera_step(&seen[i], was, b, NULL, &s->sim->clock);
            OW_ASSERT(cam.view != OW_VIEW_FIRST || b->view[2] == b->angles[2]);
            memcpy(b->view, view, sizeof view);
        }
        OW_ASSERT_EQ_INT(memcmp(seen[0].pos, seen[1].pos, sizeof seen[0].pos), 0);
    }
    OW_ASSERT(b->aim[2] != turned);
    stage_step(s, 0u);
    OW_ASSERT_EQ_INT(b->angles[2], turned);
    OW_ASSERT_EQ_INT(b->aim[2], turned);
    stage_free(s);
}

int main(void)
{
    OW_RUN_TEST(test_a_door);
    OW_RUN_TEST(test_a_door_that_stays_shut);
    OW_RUN_TEST(test_the_door_that_hums);
    OW_RUN_TEST(test_the_door_that_hummed);
    OW_RUN_TEST(test_a_lock_and_its_key);
    OW_RUN_TEST(test_the_lift);
    OW_RUN_TEST(test_the_lift_waits);
    OW_RUN_TEST(test_a_ray_that_is_too_long);
    OW_RUN_TEST(test_a_zone_shows_a_bridge);
    OW_RUN_TEST(test_commands);
    OW_RUN_TEST(test_a_door_to_look_at);
    OW_RUN_TEST(test_pieces);
    OW_RUN_TEST(test_once_more);
    OW_RUN_TEST(test_his_own_figure);
    OW_RUN_TEST(test_a_mates_figure);
    OW_RUN_TEST(test_a_hydrans_figure);
    OW_RUN_TEST(test_his_shadow);
    OW_RUN_TEST(test_how_far_one_sees);
    OW_RUN_TEST(test_a_squad_in_a_zone);
    OW_RUN_TEST(test_zones);
    OW_RUN_TEST(test_acid);
    OW_RUN_TEST(test_a_kill_zone);
    OW_RUN_TEST(test_an_updraft);
    OW_RUN_TEST(test_the_script_is_told);
    OW_RUN_TEST(test_the_coarse_grid);
    OW_RUN_TEST(test_the_doors_outlast_the_structures);
    OW_RUN_TEST(test_a_comet);
    OW_RUN_TEST(test_bomblets);
    OW_RUN_TEST(test_a_fire);
    OW_RUN_TEST(test_a_crash);
    OW_RUN_TEST(test_what_shots_leave);
    OW_RUN_TEST(test_somebody_carries_him);
    OW_TEST_FINISH("levels");
}

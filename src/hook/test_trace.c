/* Open Watcom / portable unit tests for src/hook/trace.c (OWTR v1). */
#include "trace.h"

#include <stdio.h>
#include <string.h>

static int fail(const char *msg)
{
    printf("FAIL: %s\n", msg);
    return 1;
}

static int test_default_inactive(void)
{
    ow_trace_reset_for_test();
    if (ow_trace_enabled() != 0)
        return fail("trace should be inactive by default");
    if (ow_trace_original_sim() != 0)
        return fail("original_sim should be 0 when trace inactive");
    if (ow_trace_mission()[0] != '\0')
        return fail("mission override should be empty by default");
    return 0;
}

static int test_script_parser_and_eval(void)
{
    static const char csv[] =
        "# numeric driver script\n"
        "tick,actions_hex,mouse_dx,mouse_dy\n"
        "10,0x41,0,0\n"
        "0,0x00,0,0\n"
        "5,0x101,12,-4\n"
        "15,0x00,0,0\n";
    ow_trace_keyframe kfs[16];
    uint32_t count = 0u, held = 0u, cur = 0u, a;
    int32_t mdx = 0, mdy = 0;

    if (ow_trace_parse_script_csv(csv, kfs, 16u, &count) != 0)
        return fail("parse_script_csv failed");
    if (count != 4u)
        return fail("expected 4 parsed keyframes");
    if (kfs[0].tick != 0u || kfs[1].tick != 5u || kfs[2].tick != 10u ||
        kfs[3].tick != 15u)
        return fail("keyframes not sorted ascending");

    a = ow_trace_eval_script(kfs, count, 0u, &held, &cur, &mdx, &mdy);
    if (a != 0u || mdx != 0 || mdy != 0)
        return fail("tick 0 mismatch");

    a = ow_trace_eval_script(kfs, count, 5u, &held, &cur, &mdx, &mdy);
    if (a != 0x101u || mdx != 12 || mdy != -4)
        return fail("tick 5 mismatch");

    /* Mouse impulse applies only on the exact keyframe tick; actions stay held. */
    a = ow_trace_eval_script(kfs, count, 6u, &held, &cur, &mdx, &mdy);
    if (a != 0x101u || mdx != 0 || mdy != 0)
        return fail("tick 6 held actions / zero impulse mismatch");

    a = ow_trace_eval_script(kfs, count, 10u, &held, &cur, &mdx, &mdy);
    if (a != 0x41u)
        return fail("tick 10 actions mismatch");

    a = ow_trace_eval_script(kfs, count, 20u, &held, &cur, &mdx, &mdy);
    if (a != 0u)
        return fail("tick 20 release mismatch");

    return 0;
}

static int test_mik01_route_driver(void)
{
    ow_trace_route_state st;
    uint32_t a;
    memset(&st, 0, sizeof st);

    /* Wait first 50 ticks before steering/moving. */
    a = ow_trace_mik01_route_step(&st, 0u, 23090, 22241, 0, 0);
    if (a != 0u)
        return fail("route should not emit inputs before tick 50");

    /* Tick 50: player at (23090, 22241) facing +Y (yaw 0), waypoint (36500, 48000) is NE -> turn right + forward. */
    a = ow_trace_mik01_route_step(&st, 50u, 23090, 22241, 0, 0);
    if ((a & OW_TR_ACT_TURN_RIGHT) == 0u)
        return fail("expected turn right toward waypoint 0");

    /* Stage progression when Y crosses 47300 and 65700. */
    (void)ow_trace_mik01_route_step(&st, 51u, 36500, 48000, 0, 0);
    if (st.stage != 1)
        return fail("expected stage 1 after y > 47300");

    (void)ow_trace_mik01_route_step(&st, 52u, 36400, 66000, 0, 0);
    if (st.stage != 2)
        return fail("expected stage 2 after y > 65700");

    /* Release keys once end event is queued. */
    a = ow_trace_mik01_route_step(&st, 1500u, 42898, 63458, 1024, 1);
    if (a != 0u)
        return fail("expected zero inputs when end_queued != 0");

    return 0;
}

static int test_sorting_and_formatting(void)
{
    char buf[1024];
    ow_trace_tick_snap snap;
    size_t n;

    memset(&snap, 0, sizeof snap);
    snap.tick = 42u;
    snap.dt_ticks = 2;
    snap.dt_us = 33333u;
    snap.actions = OW_TR_ACT_FORWARD | OW_TR_ACT_FIRE_PRIMARY;
    snap.mouse_dx = -3;
    snap.mouse_dy = 7;
    snap.px = 23090;
    snap.py = 22241;
    snap.pz = 3179;
    snap.yaw = 512;
    snap.pitch = -16;
    snap.roll = 4;
    snap.vx = 0;
    snap.vy = 144;
    snap.vz = -64;
    snap.hp = 47;
    snap.armour = 21;
    snap.fuel = 300;
    snap.weapon = 0;
    snap.grounded = 1;
    snap.mode = OW_TR_MODE_JET;
    snap.result = 0;

    snap.trigs[0] = 5;
    snap.trigs[1] = 2;
    snap.trigs[2] = 5;
    snap.trigs[3] = 0;
    snap.trig_count = 4u;
    ow_trace_sort_unique_i32(snap.trigs, &snap.trig_count);
    if (snap.trig_count != 3u || snap.trigs[0] != 0 || snap.trigs[1] != 2 ||
        snap.trigs[2] != 5)
        return fail("trigger sort/unique failed");

    snap.units[0].unit_id = 7;
    snap.units[0].x = 100; snap.units[0].y = 200; snap.units[0].z = 300;
    snap.units[0].hp = 50; snap.units[0].state_flags = 0x7u;
    snap.units[1].unit_id = 2;
    snap.units[1].x = -10; snap.units[1].y = 20; snap.units[1].z = 30;
    snap.units[1].hp = 120; snap.units[1].state_flags = 0x3u;
    snap.unit_count = 2u;
    ow_trace_sort_units(snap.units, snap.unit_count);
    if (snap.units[0].unit_id != 2 || snap.units[1].unit_id != 7)
        return fail("unit sort failed");

    n = ow_trace_format_header(buf, sizeof buf, "Mik01", 1, 60u, 0u, 1, NULL);
    if (n == 0u || strcmp(buf, "OWTR 1 mission=Mik01 original_sim=1 tick_rate=60 seed=0 driver=1\n") != 0)
        return fail("header format mismatch");

    /* the rand() state on either side of mission_load_entities */
    {
        ow_trace_load_rng lr;
        memset(&lr, 0xFF, sizeof lr);
        ow_trace_load_rng_note(&lr, 0, 0x9E3779B9u);
        if (!lr.have_at_load || lr.at_load != 0x9E3779B9u || lr.have_after_load)
            return fail("load rng note (begin) mismatch");
        n = ow_trace_format_header(buf, sizeof buf, "Mik01", 1, 60u, 0u, 1, &lr);
        if (n == 0u || strcmp(buf, "OWTR 1 mission=Mik01 original_sim=1 tick_rate=60 seed=0 driver=1"
                                   " rng_at_load=0x9e3779b9\n") != 0) {
            printf("GOT: %s\n", buf);
            return fail("header load rng (begin only) mismatch");
        }
        ow_trace_load_rng_note(&lr, 1, 0x0u);
        if (!lr.have_after_load || lr.after_load != 0u || lr.at_load != 0x9E3779B9u)
            return fail("load rng note (end) mismatch");
        n = ow_trace_format_header(buf, sizeof buf, "Mik01", 1, 60u, 0u, 1, &lr);
        if (n == 0u || strcmp(buf, "OWTR 1 mission=Mik01 original_sim=1 tick_rate=60 seed=0 driver=1"
                                   " rng_at_load=0x9e3779b9 rng_after_load=0x0\n") != 0) {
            printf("GOT: %s\n", buf);
            return fail("header load rng mismatch");
        }
        /* a second load forgets the first one's end state */
        ow_trace_load_rng_note(&lr, 0, 5u);
        if (lr.have_after_load || lr.at_load != 5u)
            return fail("load rng note did not reset on a new load");
        ow_trace_load_rng_note(NULL, 0, 1u); /* no-op, must not crash */
    }

    n = ow_trace_format_tick(buf, sizeof buf, &snap);
    if (n == 0u ||
        strcmp(buf,
               "T 42 2 33333 0x101 -3 7 23090 22241 3179 512 -16 4 0 144 -64 "
               "47 21 300 0 1 0x2 0 | 0,2,5 | 2,-10,20,30,120,0x3;7,100,200,300,50,0x7\n") != 0) {
        printf("GOT: %s\n", buf);
        return fail("tick format mismatch");
    }

    /* the game's rand() seed at the start of the tick, as a fourth section */
    snap.has_rng = 1;
    snap.rng_state = 0x1234ABCDu;
    n = ow_trace_format_tick(buf, sizeof buf, &snap);
    if (n == 0u ||
        strcmp(buf,
               "T 42 2 33333 0x101 -3 7 23090 22241 3179 512 -16 4 0 144 -64 "
               "47 21 300 0 1 0x2 0 | 0,2,5 | 2,-10,20,30,120,0x3;7,100,200,300,50,0x7"
               " | r=0x1234abcd\n") != 0) {
        printf("GOT: %s\n", buf);
        return fail("tick rng format mismatch");
    }

    /* the mission clock after the tick joins the fourth section */
    snap.has_clock = 1;
    snap.clock_us = 1016708;
    n = ow_trace_format_tick(buf, sizeof buf, &snap);
    if (n == 0u ||
        strcmp(buf,
               "T 42 2 33333 0x101 -3 7 23090 22241 3179 512 -16 4 0 144 -64 "
               "47 21 300 0 1 0x2 0 | 0,2,5 | 2,-10,20,30,120,0x3;7,100,200,300,50,0x7"
               " | r=0x1234abcd c=1016708\n") != 0) {
        printf("GOT: %s\n", buf);
        return fail("tick rng+clock format mismatch");
    }
    snap.has_rng = 0;
    n = ow_trace_format_tick(buf, sizeof buf, &snap);
    if (n == 0u ||
        strcmp(buf,
               "T 42 2 33333 0x101 -3 7 23090 22241 3179 512 -16 4 0 144 -64 "
               "47 21 300 0 1 0x2 0 | 0,2,5 | 2,-10,20,30,120,0x3;7,100,200,300,50,0x7"
               " | c=1016708\n") != 0) {
        printf("GOT: %s\n", buf);
        return fail("tick clock format mismatch");
    }
    snap.has_clock = 0;

    n = ow_trace_format_footer(buf, sizeof buf, 1858u, 4, 42898, 63458, 4288, 37, 17);
    if (n == 0u ||
        strcmp(buf, "E ticks=1858 final_result=4 final_pos=42898,63458,4288 final_hp=37 final_armour=17\n") != 0)
        return fail("footer format mismatch");

    return 0;
}

int main(void)
{
    if (test_default_inactive() != 0)
        return 1;
    if (test_script_parser_and_eval() != 0)
        return 1;
    if (test_mik01_route_driver() != 0)
        return 1;
    if (test_sorting_and_formatting() != 0)
        return 1;
    printf("test_trace: all cases passed\n");
    return 0;
}

/* Synthetic offline unit tests for OWTR v1 parser, replayer & diff engine.
 * Runs cleanly with zero game files required (CI-safe). */
#include "standalone/ow_trace_replay.h"
#include "standalone/ow_unit_setup.h"

#include <math.h>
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

static void build_synthetic_mission(ow_mis_mission *mis)
{
    memset(mis, 0, sizeof(*mis));
    snprintf(mis->title, sizeof(mis->title), "SYNTH01");
    mis->suit          = 2; /* Combat suit (50 HP, 40 armor, 300 fuel) */
    mis->unit_count    = 2u;
    mis->trigger_count = 1u;
    mis->action_count  = 1u;
    mis->nav_count     = 1u;

    /* Unit 0: Player */
    snprintf(mis->units[0].name, sizeof(mis->units[0].name), "Player");
    mis->units[0].type_id      = 100;
    mis->units[0].side         = 0;
    mis->units[0].squad_size   = 1u;
    mis->units[0].flags        = 0x21u; /* active + player */
    mis->units[0].world_pos[0] = 1000;
    mis->units[0].world_pos[1] = 1000;
    mis->units[0].world_pos[2] = 0;

    /* Unit 1: Stationary ally */
    snprintf(mis->units[1].name, sizeof(mis->units[1].name), "Unit1");
    mis->units[1].type_id      = 100;
    mis->units[1].side         = 0;
    mis->units[1].squad_size   = 1u;
    mis->units[1].flags        = 0x01u; /* active */
    mis->units[1].world_pos[0] = 5000;
    mis->units[1].world_pos[1] = 5000;
    mis->units[1].world_pos[2] = 0;

    /* Nav 0 at (1000, 1500, 0), radius 400 -> triggers victory when player walks north */
    mis->nav_points[0].world_pos[0]      = 1000;
    mis->nav_points[0].world_pos[1]      = 1500;
    mis->nav_points[0].world_pos[2]      = 0;
    mis->nav_points[0].acceptance_radius = 400;

    mis->triggers[0].kind      = 1u; /* Unit */
    mis->triggers[0].params[0] = 0;  /* unit 0 */
    mis->triggers[0].params[1] = 4;  /* arrived at nav */
    mis->triggers[0].params[2] = 0;  /* nav 0 */

    mis->actions[0].trigger_index = 0;
    mis->actions[0].kind          = 6u; /* End mission */
    mis->actions[0].params[0]     = 0;  /* Victory */
}

static void test_parser_valid_and_invalid(void)
{
    static const char good[] =
        "# synthetic OWTR v1\n"
        "OWTR 1 mission=Mik01 original_sim=1 tick_rate=60 seed=42 driver=1\n"
        "T 0 2 33333 0x0 0 0 23090 22241 3179 0 0 0 0 0 0 50 20 0 0 1 0x0 0 | - | 0,23090,22241,3179,50,0xf;1,25000,25000,3179,30,0x7\n"
        "T 1 2 33333 0x1 3 -2 23090 22300 3179 64 -4 2 0 144 0 48 19 0 0 1 0x0 0 | 0,3 | 0,23090,22300,3179,48,0xf\n"
        "E ticks=2 final_result=4 final_pos=23090,22300,3179 final_hp=48 final_armour=19\n";
    ow_trace_file tf;

    CHECK(ow_trace_parse(good, &tf) == 0, "parse valid OWTR v1");
    CHECK(tf.schema_version == 1u, "schema_version == 1");
    CHECK(strcmp(tf.mission, "Mik01") == 0, "mission == Mik01");
    CHECK(tf.original_sim == 1, "original_sim == 1");
    CHECK(tf.tick_rate == 60u, "tick_rate == 60");
    CHECK(tf.seed == 42u, "seed == 42");
    CHECK(tf.driver_id == 1, "driver_id == 1");
    CHECK(tf.frame_count == 2u, "frame_count == 2");
    CHECK(tf.frames[0].pos[0] == 23090 && tf.frames[0].pos[2] == 3179, "tick 0 pos");
    CHECK(tf.frames[0].trig_count == 0u, "tick 0 zero trigs");
    CHECK(tf.frames[0].unit_count == 2u && tf.frames[0].units[1].unit_id == 1, "tick 0 two units");
    CHECK(tf.frames[1].actions == 0x1u && tf.frames[1].mouse_dx == 3 && tf.frames[1].mouse_dy == -2, "tick 1 inputs");
    CHECK(tf.frames[1].trig_count == 2u && tf.frames[1].trigs[0] == 0 && tf.frames[1].trigs[1] == 3, "tick 1 trigs");
    CHECK(tf.has_footer == 1 && tf.footer_ticks == 2u && tf.footer_result == 4, "footer parsed");
    ow_trace_file_free(&tf);

    /* Optional fourth section: the game's rand() state as the tick began */
    CHECK(ow_trace_parse("OWTR 1 mission=Mik01 original_sim=1 tick_rate=60 seed=0 driver=0\n"
                         "T 0 1 16667 0x0 0 0 0 0 0 0 0 0 0 0 0 50 20 0 0 1 0x0 0 | - | - | r=0x1234abcd\n"
                         "T 1 1 16667 0x0 0 0 0 0 0 0 0 0 0 0 0 50 20 0 0 1 0x0 0 | - | -\n", &tf) == 0,
          "parse a frame with the rand state section");
    CHECK(tf.frames[0].has_rng == 1 && tf.frames[0].rng_state == 0x1234ABCDu,
          "tick 0 rand state parsed");
    CHECK(tf.frames[1].has_rng == 0, "a frame without the section has no rand state");
    {
        char line[512];
        CHECK(ow_trace_format_frame(line, sizeof(line), &tf.frames[0]) > 0u &&
              strstr(line, " | - | - | r=0x1234abcd\n") != NULL,
              "format_frame writes the rand state section");
    }
    ow_trace_file_free(&tf);
    CHECK(ow_trace_parse("OWTR 1 mission=Mik01 original_sim=1 tick_rate=60 seed=0 driver=0\n"
                         "T 0 1 16667 0x0 0 0 0 0 0 0 0 0 0 0 0 50 20 0 0 1 0x0 0 | - | - | x=0x1\n", &tf) != 0,
          "reject an unknown fourth section");
    CHECK(ow_trace_parse("OWTR 1 mission=Mik01 original_sim=1 tick_rate=60 seed=0 driver=0\n"
                         "T 0 1 16667 0x0 0 0 0 0 0 0 0 0 0 0 0 50 20 0 0 1 0x0 0 | - | - | r=\n", &tf) != 0,
          "reject a rand state section without a value");
    CHECK(ow_trace_parse("OWTR 1 mission=Mik01 original_sim=1 tick_rate=60 seed=0 driver=0\n"
                         "T 0 1 16667 0x0 0 0 0 0 0 0 0 0 0 0 0 50 20 0 0 1 0x0 0 | - | - | r=0x1 | r=0x2\n", &tf) != 0,
          "reject a fifth section");

    /* The mission clock after the tick (c=) joins the fourth section, and
     * the header can carry the rand() state on either side of the load */
    CHECK(ow_trace_parse("OWTR 1 mission=Mik01 original_sim=1 tick_rate=60 seed=0 driver=0"
                         " rng_at_load=0x9e3779b9 rng_after_load=0x0\n"
                         "T 0 1 16667 0x0 0 0 0 0 0 0 0 0 0 0 0 50 20 0 0 1 0x0 0 | - | - | r=0x1234abcd c=1016708\n"
                         "T 1 1 16667 0x0 0 0 0 0 0 0 0 0 0 0 0 50 20 0 0 1 0x0 0 | - | - | c=1033375\n"
                         "T 2 1 16667 0x0 0 0 0 0 0 0 0 0 0 0 0 50 20 0 0 1 0x0 0 | - | -\n", &tf) == 0,
          "parse clock tokens and the load states");
    CHECK(tf.has_rng_at_load == 1 && tf.rng_at_load == 0x9E3779B9u &&
          tf.has_rng_after_load == 1 && tf.rng_after_load == 0u, "load states parsed");
    CHECK(tf.frames[0].has_rng == 1 && tf.frames[0].rng_state == 0x1234ABCDu &&
          tf.frames[0].has_clock == 1 && tf.frames[0].clock_us == 1016708, "tick 0 r= and c= parsed");
    CHECK(tf.frames[1].has_rng == 0 && tf.frames[1].has_clock == 1 &&
          tf.frames[1].clock_us == 1033375, "tick 1 c= alone parsed");
    CHECK(tf.frames[2].has_clock == 0, "a frame without the section has no clock");
    {
        char line[512];
        CHECK(ow_trace_format_frame(line, sizeof(line), &tf.frames[0]) > 0u &&
              strstr(line, " | - | - | r=0x1234abcd c=1016708\n") != NULL,
              "format_frame writes r= and c=");
        CHECK(ow_trace_format_frame(line, sizeof(line), &tf.frames[1]) > 0u &&
              strstr(line, " | - | - | c=1033375\n") != NULL,
              "format_frame writes c= alone");
    }
    ow_trace_file_free(&tf);
    CHECK(ow_trace_parse("OWTR 1 mission=Mik01 original_sim=1 tick_rate=60 seed=0 driver=0\n", &tf) != 0 &&
          tf.has_rng_at_load == 0, "a header without the load states has none");
    {
        static const char *const bad[] = {
            " | - | - | c=1 r=0x1", " | - | - | c=", " | - | - | r=0x1 c=1 c=2",
            " | - | - | r=0x1 x=1", " | - | - | "
        };
        size_t k;
        for (k = 0u; k < sizeof(bad) / sizeof(bad[0]); k++) {
            char text[512];
            snprintf(text, sizeof(text),
                     "OWTR 1 mission=Mik01 original_sim=1 tick_rate=60 seed=0 driver=0\n"
                     "T 0 1 16667 0x0 0 0 0 0 0 0 0 0 0 0 0 50 20 0 0 1 0x0 0%s\n", bad[k]);
            CHECK(ow_trace_parse(text, &tf) != 0, "reject a malformed fourth section");
        }
    }
    CHECK(ow_trace_parse("OWTR 1 mission=Mik01 original_sim=1 tick_rate=60 seed=0 driver=0 rng_at_load=x\n"
                         "T 0 1 16667 0x0 0 0 0 0 0 0 0 0 0 0 0 50 20 0 0 1 0x0 0 | - | -\n", &tf) != 0,
          "reject a load state that is not a number");

    /* Invalid schema version */
    CHECK(ow_trace_parse("OWTR 99 mission=Mik01 original_sim=1 tick_rate=60 seed=0 driver=0\nT 0 1 16667 0x0 0 0 0 0 0 0 0 0 0 0 0 50 20 0 0 1 0x0 0 | - | -\n", &tf) != 0,
          "reject unsupported version");
    /* Non-monotonic ticks */
    CHECK(ow_trace_parse("OWTR 1 mission=Mik01 original_sim=1 tick_rate=60 seed=0 driver=0\n"
                         "T 5 1 16667 0x0 0 0 0 0 0 0 0 0 0 0 0 50 20 0 0 1 0x0 0 | - | -\n"
                         "T 5 1 16667 0x0 0 0 0 0 0 0 0 0 0 0 0 50 20 0 0 1 0x0 0 | - | -\n", &tf) != 0,
          "reject duplicate tick index");
    /* Missing ticks */
    CHECK(ow_trace_parse("OWTR 1 mission=Mik01 original_sim=1 tick_rate=60 seed=0 driver=0\n", &tf) != 0,
          "reject trace with zero frames");
}

static void test_parser_boundaries(void)
{
    static const char header[] =
        "OWTR 1 mission=Test_1 original_sim=0 tick_rate=60 seed=4294967295 driver=-1";
    static const char tick[] =
        "T 0 1 4294967295 0xFFFFFFFF 0 0 010 0 0 0 0 0 0 0 0 50 20 0 0 1 0x0 0";
    static const char footer[] =
        "E ticks=1 final_result=4 final_pos=10,0,0 final_hp=50 final_armour=20";
    static const char *const bad_sections[] = {
        "1,1 | -", "2,1 | -", "-1 | -",
        "- | 1,0,0,0,0,0x0;1,1,2,3,4,0x1", "- | 2,0,0,0,0,0x0;1,1,2,3,4,0x1",
        "- | -1,0,0,0,0,0x0", "- | 0,2147483648,0,0,0,0x0",
        "- | 0,0,0,0,0,0x100000000", "- | - | r=12", "- | - | e=0x123456789",
        "- | - | c=0x10", "- | - | c=-2147483649", "- | - | c=1e=0x1",
        "- | - | e=0x2 c=3", "- | - | p=0x2 e=0x3", "- | - | p=12",
        "- | - | v=1,2,3", "- | - | v=1,2,3@4,5", "- | - | v=1,2,3@4,5,6,7", "- | - | v=1,2,3@4,5,x", "- | - | v=1,2,3@4,5,+6",
        "- | - | v=1,2@3,4,5,6", "- | - | v=2147483648,2,3@4,5,6", "- | - | v=1,2,-2147483649@4,5,6", "- | - | v=1,,3@4,5,6",
        "- | - | v=99999999999999999999,2,3@4,5,6", "- | - | v= 1,2,3@4,5,6", "- | - | s=1.0 v=1,2,3@4,5,6", "- | - | v=1,2,3@4,5,6 p=0x1",
        "- | - | m=w1 f=1.0"
    };
    static const char *const bad_headers[] = {
        "driver=2", "rng_at_load=12", "rng_at_load=0x0z", "rng_after_load=0x1 rng_at_load=0x2",
        "whole=50", "whole=50,", "whole=50,40,30", "whole=50;40", "whole=x,40", "whole=50,40 rng_at_load=0x2",
        "detail=3", "detail=-1", "detail=low", "detail=", "detail=1 whole=50,40"
    };
    char text[4096], trigs[512] = "", units[2048] = "";
    ow_trace_file tf;
    size_t k;

    snprintf(text, sizeof(text),
             "%s rng_after_load=0x0 whole=50,40 detail=1\n%s | - | - | r=0x1 c=-2147483648 e=0xFEDCBA98 p=0x7 "
             "v=-2147483648,2147483647,-3@4,-5,6 m=w1\n%s\n# end\n", header, tick, footer);
    CHECK(ow_trace_parse(text, &tf) == 0 && tf.frame_count == 1u &&
          tf.has_rng_after_load && !tf.has_rng_at_load && tf.seed == UINT32_MAX &&
          tf.frames[0].pos[0] == 10 && tf.frames[0].dt_us == UINT32_MAX &&
          tf.frames[0].actions == UINT32_MAX && tf.frames[0].clock_us == INT32_MIN &&
          tf.frames[0].has_rng_end && tf.frames[0].rng_end == 0xFEDCBA98u &&
          tf.frames[0].has_rng_picture && tf.frames[0].rng_picture == 7u,
          "parse decimal and hex boundaries, dump end states and optional load keys");
    CHECK(tf.whole[0] == 50 && tf.whole[1] == 40, "a player who is whole again");
    CHECK(tf.has_detail == 1 && tf.detail == 1, "the level of detail at which it was played");
    CHECK(tf.frames[0].has_view == 1 && tf.frames[0].view[0] == INT32_MIN && tf.frames[0].view[1] == INT32_MAX &&
          tf.frames[0].view[2] == -3 && tf.frames[0].eye[0] == 4 && tf.frames[0].eye[1] == -5 && tf.frames[0].eye[2] == 6,
          "how the picture is seen");
    CHECK(tf.frames[0].sounds_sum[0] == 0u && tf.frames[0].sounds_sum[1] == 0u && tf.frames[0].sounds_sum[2] != 0u, "and the music");
    ow_trace_file_free(&tf);
    snprintf(text, sizeof(text), "%s\n%s | - | -\n", header, tick);
    CHECK(ow_trace_parse(text, &tf) == 0 && tf.whole[0] == 0 && tf.has_detail == 0 && tf.frames[0].has_view == 0,
          "nothing of that when it is not there");
    ow_trace_file_free(&tf);

    for (k = 0; k < sizeof(bad_sections) / sizeof(bad_sections[0]); ++k) {
        snprintf(text, sizeof(text), "%s\n%s | %s\n", header, tick, bad_sections[k]);
        CHECK(ow_trace_parse(text, &tf) != 0, bad_sections[k]);
        ow_trace_file_free(&tf);
    }
    for (k = 0; k < sizeof(bad_headers) / sizeof(bad_headers[0]); ++k) {
        snprintf(text, sizeof(text), "%s %s\n%s | - | -\n", header, bad_headers[k], tick);
        CHECK(ow_trace_parse(text, &tf) != 0, bad_headers[k]);
        ow_trace_file_free(&tf);
    }

    for (k = 0; k < OW_TRACE_MAX_TRIGS; ++k) {
        size_t n = strlen(trigs);
        snprintf(trigs + n, sizeof(trigs) - n, "%s%u", k ? "," : "", (unsigned)k);
    }
    for (k = 0; k < OW_TRACE_MAX_UNITS; ++k) {
        size_t n = strlen(units);
        snprintf(units + n, sizeof(units) - n, "%s%u,0,0,0,1,0xf", k ? ";" : "", (unsigned)k);
    }
    snprintf(text, sizeof(text), "%s\n%s | %s | %s\n", header, tick, trigs, units);
    CHECK(ow_trace_parse(text, &tf) == 0 && tf.frames[0].trig_count == OW_TRACE_MAX_TRIGS &&
          tf.frames[0].unit_count == OW_TRACE_MAX_UNITS, "accept both lists at capacity");
    ow_trace_file_free(&tf);
    snprintf(text, sizeof(text), "%s\n%s | %s,99 | -\n", header, tick, trigs);
    CHECK(ow_trace_parse(text, &tf) != 0, "reject an extra trigger without truncating");
    snprintf(text, sizeof(text), "%s\n%s | - | %s;99,0,0,0,1,0xf\n", header, tick, units);
    CHECK(ow_trace_parse(text, &tf) != 0, "reject an extra unit without truncating");

    snprintf(text, sizeof(text), "%s\nT 2147483648 %s | - | -\n", header, tick + 4);
    CHECK(ow_trace_parse(text, &tf) != 0, "reject tick outside signed report range");
    snprintf(text, sizeof(text), "%s\n%s | - | -\n%s\n%s\n", header, tick, footer, footer);
    CHECK(ow_trace_parse(text, &tf) != 0, "reject duplicate footer");
    snprintf(text, sizeof(text), "%s\n%s | - | -\n%s\nT 1 %s | - | -\n", header, tick, footer, tick + 4);
    CHECK(ow_trace_parse(text, &tf) != 0, "reject tick after footer");
    snprintf(text, sizeof(text), "%s\n%s | - | -\nE ticks=2 final_result=4 final_pos=10,0,0 "
             "final_hp=50 final_armour=20\n", header, tick);
    CHECK(ow_trace_parse(text, &tf) != 0, "reject footer count mismatch");
    snprintf(text, sizeof(text), "%s\n%s | - | -\n%sx\n", header, tick, footer);
    CHECK(ow_trace_parse(text, &tf) != 0, "reject a numeric suffix in a footer");
}

/* The sim draws from the game's rand() (0x4C65D9), the C standard's sample
 * LCG: seed 1 gives 16838, 5758, 10113, 17515, 31051. */
static void test_game_rand_sequence(void)
{
    static const uint32_t from1[5] = { 16838u, 5758u, 10113u, 17515u, 31051u };
    static ow_sim sim; /* 270 KB: kept off the stack */
    uint32_t i;
    int same = 1;

    memset(&sim, 0, sizeof(sim));
    sim.rng_state = 1u;
    for (i = 0u; i < 5u; i++) {
        if (ow_sim_next_rand(&sim) != from1[i]) same = 0;
    }
    CHECK(same, "seed 1 gives the C standard's sample sequence");

    sim.rng_state = 0u;
    CHECK(ow_sim_next_rand(&sim) == 0u && sim.rng_state == 0x3039u, "seed 0: first draw 0, state 0x3039");
    CHECK(ow_sim_next_rand(&sim) == 21468u && sim.rng_state == 0xD3DC167Eu, "seed 0: second draw 21468");

    sim.rng_state = 0xFFFFFFFFu;
    for (i = 0u; i < 1000u; i++) {
        if (ow_sim_next_rand(&sim) > 0x7FFFu) same = 0;
    }
    CHECK(same, "draws stay within 15 bits");
}

static void test_compare_frames_exact_and_tolerance(void)
{
    ow_trace_frame a, b;
    ow_trace_diff_opts opts;
    char fields[OW_TRACE_FIELDS_CAP];
    char detail[OW_TRACE_DETAIL_CAP];
    double delta = 0.0;
    uint32_t mask = 0u;

    memset(&a, 0, sizeof(a));
    a.pos[0] = 100; a.pos[1] = 200; a.pos[2] = 300;
    a.yaw = 2047; a.hp = 50; a.armour = 20; a.fuel = 300;
    a.weapon = 0; a.grounded = 1;
    a.unit_count = 1u;
    a.units[0].unit_id = 3;
    a.units[0].pos[0] = 500; a.units[0].pos[1] = 600; a.units[0].pos[2] = 10;
    a.units[0].hp = 40;
    b = a;

    ow_trace_diff_opts_defaults(&opts);
    CHECK(ow_trace_compare_frames(&a, &b, &opts, fields, sizeof(fields),
                                  detail, sizeof(detail), &delta, &mask) == 0,
          "identical frames match");

    /* Angle wraparound: 2047 vs -2047 is 2 steps apart on 4096-step circle! */
    b.yaw = -2047;
    opts.angle_tol = 2;
    CHECK(ow_trace_compare_frames(&a, &b, &opts, fields, sizeof(fields),
                                  detail, sizeof(detail), &delta, &mask) == 0,
          "angle wraparound within tolerance 2 matches");
    opts.angle_tol = 1;
    CHECK(ow_trace_compare_frames(&a, &b, &opts, fields, sizeof(fields),
                                  detail, sizeof(detail), &delta, &mask) == 1 &&
          strstr(fields, "player.heading") != NULL && fabs(delta - 2.0) < 0.01,
          "angle wraparound outside tolerance 1 reports delta=2");

    /* Unit HP divergence */
    b = a;
    ow_trace_diff_opts_defaults(&opts);
    b.units[0].hp = 35;
    CHECK(ow_trace_compare_frames(&a, &b, &opts, fields, sizeof(fields),
                                  detail, sizeof(detail), &delta, &mask) == 1 &&
          strstr(fields, "unit[3].hp") != NULL && fabs(delta - 5.0) < 0.01,
          "unit HP divergence detected with delta=5");
    opts.unit_pos_tol = 3;
    b.units[0].pos[0] += 3;
    b.units[0].pos[1] += 3;
    CHECK(ow_trace_compare_frames(&a, &b, &opts, fields, sizeof(fields),
                                  detail, sizeof(detail), &delta, &mask) == 1 &&
          strstr(fields, "unit[3].hp") != NULL && delta == 5.0,
          "within-tolerance position cannot hide the HP delta");

    b = a;
    b.units[0].state_flags ^= OW_TRACE_UFLAG_MATERIALIZED;
    CHECK(ow_trace_compare_frames(&a, &b, &opts, fields, sizeof(fields),
                                  detail, sizeof(detail), &delta, &mask) == 1 &&
          strstr(fields, "unit[3].flags") != NULL, "a flag change alone breaks parity");
    b = a;
    b.units[1].unit_id = 4;
    b.unit_count = 2u;
    CHECK(ow_trace_compare_frames(&a, &b, &opts, fields, sizeof(fields),
                                  detail, sizeof(detail), &delta, &mask) == 1 &&
          strstr(detail, "unit[4] extra") != NULL, "extra standalone unit detected");
    CHECK(ow_trace_compare_frames(&b, &a, &opts, fields, sizeof(fields),
                                  detail, sizeof(detail), &delta, &mask) == 1 &&
          strstr(detail, "unit[4] missing") != NULL, "missing standalone unit detected");
    opts.check_units = 0;
    CHECK(ow_trace_compare_frames(&a, &b, &opts, fields, sizeof(fields),
                                  detail, sizeof(detail), &delta, &mask) == 0,
          "the unit comparison can still be disabled");
    a.yaw = INT32_MAX;
    b.yaw = -1;
    CHECK(ow_trace_compare_frames(&a, &b, &opts, fields, sizeof(fields),
                                  detail, sizeof(detail), &delta, &mask) == 0,
          "angle difference wraps even when subtraction exceeds int32");
}

static void test_self_replay_and_injected_divergence(void)
{
    ow_mis_mission mis;
    ow_sim sim_rec, sim_rep;
    ow_trace_file tf;
    ow_trace_diff_opts opts;
    ow_trace_diff_report rep;
    uint32_t t;
    uint32_t prev_trigs[OW_MIS_MAX_TRIGGERS];
    uint32_t rec_rng[20];
    char jbuf[4096];

    build_synthetic_mission(&mis);
    ow_sim_init(&sim_rec);
    ow_sim_init(&sim_rep);
    CHECK(ow_sim_load(&sim_rec, "SYNTH01", &mis, NULL, NULL, 77u) == 0, "load sim_rec");
    CHECK(ow_sim_load(&sim_rep, "SYNTH01", &mis, NULL, NULL, 77u) == 0, "load sim_rep");

    {
        uint32_t after = 77u;
        /* One non-player squad word and two fallback fire delays. Reset must keep
         * each squad's scan timer instead of drawing it a second time. */
        ow_unit_rand_skip(&after, 3u);
        CHECK(sim_rec.rng_state == after, "normal play keeps the load's scan timers");
    }

    /* Record 20 ticks from sim_rec into an in-memory ow_trace_file. */
    memset(&tf, 0, sizeof(tf));
    tf.schema_version = 1u;
    snprintf(tf.mission, sizeof(tf.mission), "SYNTH01");
    tf.original_sim = 1;
    tf.tick_rate    = 60u;
    tf.seed         = 77u;
    tf.frame_count  = 20u;
    tf.frames       = (ow_trace_frame *)calloc(tf.frame_count, sizeof(ow_trace_frame));
    CHECK(tf.frames != NULL, "alloc frames");

    for (t = 0u; t < tf.frame_count; t++) {
        ow_sim_input in;
        memset(&in, 0, sizeof(in));
        in.actions = (t >= 3u && t < 15u) ? OW_SIM_ACT_FORWARD : 0u;
        memcpy(prev_trigs, sim_rec.trigger_fire_count, sizeof(prev_trigs));
        ow_sim_set_input(&sim_rec, &in);
        rec_rng[t] = sim_rec.rng_state;
        ow_sim_step(&sim_rec, 33u);
        ow_trace_capture_sim_frame(&sim_rec, t, 2, 33000u, in.actions, 0, 0,
                                   prev_trigs, &tf.frames[t]);
    }

    /* 1. Exact self-replay must match 100% across all 20 ticks! */
    ow_trace_diff_opts_defaults(&opts);
    CHECK(ow_trace_replay_diff(&sim_rep, &tf, &opts, &rep) == 0, "self-replay succeeded");
    CHECK(rep.matched == 1 && rep.first_div_tick == -1 && rep.ticks_compared == 20u,
          "exact self-replay matched all 20 ticks");

    /* 1b. The same replay with --trace-dump writes the standalone's frames as OWTR v1:
     *     they parse back and equal the recorded frames tick for tick. */
    {
        static const char dump_path[] = "test_trace_replay_dump.owtr";
        ow_trace_file dumped;
        ow_trace_diff_opts dopts;
        uint32_t k;
        int same = 1;
        ow_trace_diff_opts_defaults(&dopts);
        dopts.dump_path = dump_path;
        ow_sim_reset(&sim_rep, 77u);
        CHECK(ow_trace_replay_diff(&sim_rep, &tf, &dopts, &rep) == 0 && rep.matched == 1,
              "self-replay with dump matched");
        CHECK(ow_trace_load_file(dump_path, &dumped) == 0, "dump parses as OWTR v1");
        CHECK(dumped.frame_count == tf.frame_count && dumped.has_footer == 1 &&
              strcmp(dumped.mission, "SYNTH01") == 0, "dump has every frame, a footer and the mission");
        for (k = 0u; k < dumped.frame_count && k < tf.frame_count; k++) {
            char f[OW_TRACE_FIELDS_CAP], d[OW_TRACE_DETAIL_CAP];
            if (ow_trace_compare_frames(&tf.frames[k], &dumped.frames[k], &opts, f, sizeof(f),
                                        d, sizeof(d), NULL, NULL) != 0) {
                same = 0;
            }
        }
        CHECK(same, "dumped frames equal the recorded frames");
        ow_sim_reset(&sim_rep, 77u);
        CHECK(ow_trace_replay_diff(&sim_rep, &dumped, &opts, &rep) == 0 &&
              rep.matched && rep.draws_alike == tf.frame_count && rep.draws_first_div == -1,
              "a dump replays with matching end states including the last tick");
        if (dumped.frame_count > 0u) {
            dumped.frames[0].rng_end ^= 1u;
            ow_sim_reset(&sim_rep, 77u);
            CHECK(ow_trace_replay_diff(&sim_rep, &dumped, &opts, &rep) == 0 &&
                  rep.draws_first_div == 0 && rep.draws_alike + 1u == tf.frame_count &&
                  rep.picture_first_div == -1 && rep.pictures_alike == tf.frame_count,
                  "the explicit end state takes priority over the next start");
            dumped.frames[3].rng_picture ^= 1u;
            dumped.frames[5].has_rng_picture = 0;
            ow_sim_reset(&sim_rep, 77u);
            CHECK(ow_trace_replay_diff(&sim_rep, &dumped, &opts, &rep) == 0 && rep.draws_first_div == 0 &&
                  rep.picture_first_div == 3 && rep.pictures_alike + 2u == tf.frame_count,
                  "the state after a picture is compared where there is one");
        }
        ow_trace_file_free(&dumped);
        (void)remove(dump_path);
        dopts.dump_path = "no-such-dir/x/dump.owtr";
        ow_sim_reset(&sim_rep, 77u);
        CHECK(ow_trace_replay_diff(&sim_rep, &tf, &dopts, &rep) != 0, "unwritable dump path fails the replay");
    }
    /* 1c. A trace that records the rand state resets the standalone's to it
     *     at the start of every tick: a replay that starts from the wrong
     *     state still dumps the recorded states, and the frames still match. */
    {
        static const char dump_path[] = "test_trace_replay_rng.owtr";
        ow_trace_file dumped;
        ow_trace_diff_opts dopts;
        uint32_t k;
        int same = 1;
        for (k = 0u; k < tf.frame_count; k++) {
            tf.frames[k].has_rng   = 1;
            tf.frames[k].rng_state = rec_rng[k];
        }
        ow_trace_diff_opts_defaults(&dopts);
        dopts.dump_path = dump_path;
        ow_sim_reset(&sim_rep, 77u);
        sim_rep.rng_state = 0xDEADBEEFu;
        CHECK(ow_trace_replay_diff(&sim_rep, &tf, &dopts, &rep) == 0 && rep.matched == 1,
              "replay with recorded rand states matched");
        CHECK(ow_trace_load_file(dump_path, &dumped) == 0 && dumped.frame_count == tf.frame_count,
              "rand-state dump parses");
        for (k = 0u; k < dumped.frame_count && k < tf.frame_count; k++) {
            if (!dumped.frames[k].has_rng || dumped.frames[k].rng_state != rec_rng[k]) same = 0;
        }
        CHECK(same, "each tick starts from the recorded rand state");
        CHECK(rep.draws_alike + 1u == tf.frame_count && rep.draws_first_div == -1,
              "compare consecutive starts after the picture and HUD, excluding the last frame");
        if (dumped.frame_count == tf.frame_count) {
            /* A bad middle r= must be visible once and cannot steer subsequent
             * ticks in continuous mode. e= still checks the earlier boundary. */
            tf.frames[3].has_rng_end = 1;
            tf.frames[3].rng_end = dumped.frames[3].rng_end;
            tf.frames[4].rng_state ^= 1u;
            dopts.continuous = 1;
            dopts.dump_path = NULL;
            ow_sim_reset(&sim_rep, 77u);
            sim_rep.rng_state = 0xDEADBEEFu;
            CHECK(ow_trace_replay_diff(&sim_rep, &tf, &dopts, &rep) == 0 && rep.matched &&
                  rep.synchronized_ticks == 1u && rep.frame_rng_first_div == 3 &&
                  rep.frame_rng_compared == 19u && rep.frame_rng_alike == 18u &&
                  rep.draws_first_div == -1 && rep.draws_alike == 19u && sim_rep.rng_state == sim_rec.rng_state,
                  "continuous replay checks later starts without adopting them, including beside an explicit end");
            tf.frames[3].has_rng_end = 0;
            tf.frames[4].rng_state ^= 1u;
        }
        ow_trace_file_free(&dumped);
        (void)remove(dump_path);
        for (k = 0u; k < tf.frame_count; k++) {
            tf.frames[k].has_rng = 0;
        }
    }
    /* 1d. No level data here. The mission's three nonnegative squadmate
     *     slots make no wingmen, so only the ally draws a squad word. */
    {
        uint32_t at = 0xC0FFEEu, after = 0xC0FFEEu;
        ow_unit_rand_skip(&after, 1u);
        ow_sim_reset(&sim_rep, 77u);
        CHECK(ow_trace_replay_diff(&sim_rep, &tf, &opts, &rep) == 0 &&
              rep.load_draws == 1u && rep.load_rng == -1,
              "without the load states the check is absent");
        tf.has_rng_at_load = 1;
        tf.rng_at_load = at;
        tf.has_rng_after_load = 1;
        tf.rng_after_load = after;
        ow_sim_reset(&sim_rep, 77u);
        CHECK(ow_trace_replay_diff(&sim_rep, &tf, &opts, &rep) == 0 && rep.load_rng == 1,
              "the load ends on rng_after_load");
        CHECK(ow_trace_format_report_json(&tf, &rep, jbuf, sizeof(jbuf)) > 0 &&
              strstr(jbuf, "\"load\":{\"draws\":1,\"rng\":\"match\"}") != NULL &&
              strstr(jbuf, "\"pictures\":{\"first_div\":-2,\"alike\":0}") != NULL,
              "JSON reports the load check, and that no picture was recorded");
        tf.rng_after_load = after + 1u;
        ow_sim_reset(&sim_rep, 77u);
        opts.dump_path = "test_trace_load_rng.owtr";
        CHECK(ow_trace_replay_diff(&sim_rep, &tf, &opts, &rep) == 0 && rep.load_rng == 0,
              "another rng_after_load is a mismatch");
        {
            ow_trace_file dumped = {0};
            CHECK(ow_trace_load_file(opts.dump_path, &dumped) == 0 &&
                  dumped.has_rng_at_load && dumped.rng_at_load == at &&
                  dumped.has_rng_after_load && dumped.rng_after_load == after,
                  "dump carries the actual load states, even if the original disagrees");
            ow_trace_file_free(&dumped);
            (void)remove(opts.dump_path);
            opts.dump_path = NULL;
        }
        tf.has_rng_at_load = 0;
        tf.has_rng_after_load = 0;
    }
    {
        char line[64];
        ow_trace_frame big;
        memset(&big, 0, sizeof(big));
        big.unit_count = 4u;
        CHECK(ow_trace_format_frame(line, sizeof(line), &big) == 0u && line[0] == '\0',
              "format_frame reports a too-small buffer");
    }
    ow_sim_reset(&sim_rep, 77u);

    tf.frames[4].units[0].state_flags ^= OW_TRACE_UFLAG_MATERIALIZED;
    tf.frames[9].units[0].hp--;
    CHECK(ow_trace_replay_diff(&sim_rep, &tf, &opts, &rep) == 0 &&
          !rep.matched && rep.first_div_tick == 4 && rep.first_unit_flags_tick == 4 &&
          rep.first_unit_tick == 9, "flag and HP differences have separate first ticks");
    CHECK(ow_trace_format_report_json(&tf, &rep, jbuf, sizeof(jbuf)) > 0 &&
          strstr(jbuf, "\"units\":9,\"unit_flags\":4") != NULL,
          "JSON preserves both squad categories");
    tf.frames[4].units[0].state_flags ^= OW_TRACE_UFLAG_MATERIALIZED;
    tf.frames[9].units[0].hp++;

    /* 2. Inject a synthetic divergence at tick 7 (pos[0] + 15, hp - 5) and verify exact detection! */
    tf.frames[7].pos[0] += 15;
    tf.frames[7].hp     -= 5;
    ow_sim_reset(&sim_rep, 77u);
    CHECK(ow_trace_replay_diff(&sim_rep, &tf, &opts, &rep) == 0, "perturbed replay succeeded");
    CHECK(rep.matched == 0 && rep.first_div_tick == 7,
          "detected exact first divergence at tick 7");
    CHECK(rep.first_pos_tick == 7 && rep.first_hp_tick == 7,
          "category first divergence ticks equal 7");
    CHECK(strstr(rep.first_div_fields, "player.pos") != NULL &&
          strstr(rep.first_div_fields, "player.hp") != NULL,
          "both player.pos and player.hp reported in first_div_fields");
    CHECK(fabs(rep.first_div_delta - 15.0) < 0.01, "delta magnitude == 15.0");

    /* 3. Verify JSON formatting succeeds and contains expected keys. */
    CHECK(ow_trace_format_report_json(&tf, &rep, jbuf, sizeof(jbuf)) > 0, "format JSON report");
    CHECK(strstr(jbuf, "\"first_div_tick\":7") != NULL &&
          strstr(jbuf, "\"mission\":\"SYNTH01\"") != NULL,
          "JSON report contains mission and first_div_tick");

    ow_trace_file_free(&tf);
    ow_sim_destroy(&sim_rec);
    ow_sim_destroy(&sim_rep);
}

/* A recorded mission clock (c=) puts time triggers on the original's tick:
 * the 0:01 trigger fires when the recorded total reaches one second, not
 * when the frame clock does. */
static void test_recorded_mission_clock(void)
{
    static const char dump_path[] = "test_trace_replay_clock.owtr";
    ow_mis_mission mis;
    ow_sim sim;
    ow_trace_file tf, dumped;
    ow_trace_diff_opts opts;
    ow_trace_diff_report rep;
    uint32_t k;
    int32_t fired_free = -1, fired_clock = -1;
    int same = 1;

    build_synthetic_mission(&mis);
    mis.trigger_count = 2u;
    mis.triggers[1].kind      = 5u; /* Time */
    mis.triggers[1].params[0] = 0;  /* 0 minutes */
    mis.triggers[1].params[1] = 1;  /* 1 second */
    mis.triggers[1].params[2] = 0;  /* elapsed time, not the countdown */
    ow_sim_init(&sim);
    CHECK(ow_sim_load(&sim, "SYNTH01", &mis, NULL, NULL, 77u) == 0, "load the timed mission");

    memset(&tf, 0, sizeof(tf));
    tf.schema_version = 1u;
    snprintf(tf.mission, sizeof(tf.mission), "SYNTH01");
    tf.original_sim = 1;
    tf.tick_rate    = 60u;
    tf.seed         = 77u;
    tf.frame_count  = 40u;
    tf.frames       = (ow_trace_frame *)calloc(tf.frame_count, sizeof(ow_trace_frame));
    CHECK(tf.frames != NULL, "alloc clock frames");
    if (tf.frames == NULL) {
        ow_sim_destroy(&sim);
        return;
    }
    for (k = 0u; k < tf.frame_count; k++) {
        tf.frames[k].tick     = k;
        tf.frames[k].dt_ticks = 2;
        tf.frames[k].dt_us    = 33000u;
    }
    ow_trace_diff_opts_defaults(&opts);
    opts.dump_path = dump_path;

    /* Without c=, the frame clock (33 ms a tick) crosses one second at tick 30 */
    CHECK(ow_trace_replay_diff(&sim, &tf, &opts, &rep) == 0, "replay without a recorded clock ran");
    CHECK(ow_trace_load_file(dump_path, &dumped) == 0 && dumped.frame_count == tf.frame_count,
          "clock-free dump parses");
    for (k = 0u; k < dumped.frame_count; k++) {
        uint32_t j;
        for (j = 0u; j < dumped.frames[k].trig_count; j++) {
            if (dumped.frames[k].trigs[j] == 1 && fired_free < 0) fired_free = (int32_t)k;
        }
    }
    CHECK(fired_free == 30, "the frame clock fires the 0:01 trigger at tick 30");
    ow_trace_file_free(&dumped);

    /* With c=, the recorded total (50 ms a tick) reaches one second at tick 19 */
    for (k = 0u; k < tf.frame_count; k++) {
        tf.frames[k].has_clock = 1;
        tf.frames[k].clock_us  = (int32_t)((k + 1u) * 50000u);
    }
    ow_sim_reset(&sim, 77u);
    CHECK(ow_trace_replay_diff(&sim, &tf, &opts, &rep) == 0, "replay with a recorded clock ran");
    CHECK(ow_trace_load_file(dump_path, &dumped) == 0 && dumped.frame_count == tf.frame_count,
          "clock dump parses");
    for (k = 0u; k < dumped.frame_count; k++) {
        uint32_t j;
        if (!dumped.frames[k].has_clock || dumped.frames[k].clock_us != tf.frames[k].clock_us) same = 0;
        for (j = 0u; j < dumped.frames[k].trig_count; j++) {
            if (dumped.frames[k].trigs[j] == 1 && fired_clock < 0) fired_clock = (int32_t)k;
        }
    }
    CHECK(same, "every tick ends on the recorded clock total");
    CHECK(fired_clock == 19, "the recorded clock fires the 0:01 trigger at tick 19");
    CHECK(sim.has_clock_target == 0, "each target is used by one step");
    ow_trace_file_free(&dumped);
    (void)remove(dump_path);

    /* A target behind the total does not run the clock backwards */
    sim.has_clock_target = 1;
    sim.clock_target_us  = 0;
    {
        uint64_t before = sim.mission_timer.accum_us;
        ow_sim_step_exact(&sim, 2, 33000u);
        CHECK(sim.mission_timer.accum_us == before, "a stale target holds the clock");
    }
    free(tf.frames);
    ow_sim_destroy(&sim);
}

/* The recorder writes the original's key for the view before (0x49) as the
 * action that goes on to the next one here. */
static void test_recorded_view_key(void)
{
    ow_mis_mission mis;
    ow_sim sim;
    ow_trace_file tf;
    ow_trace_diff_opts opts;
    ow_trace_diff_report rep;
    ow_trace_frame frames[3];
    uint32_t k;

    build_synthetic_mission(&mis);
    ow_sim_init(&sim);
    CHECK(ow_sim_load(&sim, "SYNTH01", &mis, NULL, NULL, 77u) == 0, "load the mission");
    memset(&tf, 0, sizeof(tf));
    memset(frames, 0, sizeof(frames));
    tf.schema_version = 1u;
    snprintf(tf.mission, sizeof(tf.mission), "SYNTH01");
    tf.original_sim = 1;
    tf.tick_rate    = 60u;
    tf.seed         = 77u;
    tf.frame_count  = 3u;
    tf.frames       = frames;
    for (k = 0u; k < 3u; k++) {
        frames[k].tick     = k;
        frames[k].dt_ticks = 2;
        frames[k].dt_us    = 33000u;
        frames[k].actions  = OW_SIM_ACT_FORWARD | (k == 1u ? OW_SIM_ACT_CAMERA_TOGGLE : 0u);
    }
    ow_trace_diff_opts_defaults(&opts);
    CHECK(sim.camera.view == OW_VIEW_NEAR, "a mission begins with the near view");
    CHECK(ow_trace_replay_diff(&sim, &tf, &opts, &rep) == 0, "the replay ran");
    CHECK(sim.camera.view == OW_VIEW_FIRST, "the recorded key goes back to the first person");
    CHECK(sim.player.pos[1] > 1000, "and he walks on");
    ow_sim_destroy(&sim);
}

/* A player who is whole again before each update, and what the replay says of the picture */
static ow_trace_frame g_seen[4];

static void see(void *user, const ow_trace_frame *frame)
{
    ow_sim *sim = (ow_sim *)user;
    if (frame->tick < 4u) g_seen[frame->tick] = *frame;
    CHECK(frame->has_view == 1 && frame->view[2] == sim->player.combat.body.view[2] && frame->eye[1] == sim->camera.pos[1],
          "every frame has its picture's view");
    sim->player.hp -= 7;
    sim->player.armor = 1;
    if (frame->tick == 2u) sim->player.hp = 0;
}

static void test_a_whole_player(void)
{
    static const char path[] = "test_trace_replay_whole.owtr";
    ow_mis_mission mis;
    ow_sim sim;
    ow_trace_file tf;
    ow_trace_diff_opts opts;
    ow_trace_diff_report rep;
    ow_trace_frame frames[4];
    uint32_t k;
    int whole;

    build_synthetic_mission(&mis);
    ow_sim_init(&sim);
    CHECK(ow_sim_load(&sim, "SYNTH01", &mis, NULL, NULL, 77u) == 0, "load the mission");
    memset(&tf, 0, sizeof(tf));
    memset(frames, 0, sizeof(frames));
    tf.schema_version = 1u;
    snprintf(tf.mission, sizeof(tf.mission), "SYNTH01");
    tf.original_sim = 1;
    tf.tick_rate    = 60u;
    tf.seed         = 77u;
    tf.frame_count  = 4u;
    tf.frames       = frames;
    for (k = 0u; k < 4u; k++) {
        frames[k].tick     = k;
        frames[k].dt_ticks = 2;
        frames[k].dt_us    = 33000u;
        frames[k].actions  = OW_SIM_ACT_TURN_RIGHT;
    }
    for (whole = 0; whole < 2; whole++) {
        ow_trace_diff_opts_defaults(&opts);
        opts.frame      = see;
        opts.frame_user = &sim;
        opts.dump_path  = path;
        tf.whole[0]     = whole ? 45 : 0;
        tf.whole[1]     = whole ? 31 : 0;
        ow_sim_reset(&sim, 77u);
        CHECK(ow_trace_replay_diff(&sim, &tf, &opts, &rep) == 0, "the replay ran");
        CHECK(whole ? g_seen[1].hp == 45 && g_seen[1].armour == 31 && g_seen[2].hp == 45 : g_seen[1].hp == g_seen[0].hp - 7 && g_seen[1].armour == 1,
              "he has what the recording says, or what is left to him");
        CHECK(g_seen[3].hp == 0, "but the dead stay dead");
    }
    CHECK(g_seen[3].view[2] != g_seen[0].view[2], "he looks another way in the end");
    CHECK(ow_trace_load_file(path, &tf) == 0 && tf.frame_count == 4u, "the dump parses");
    for (k = 0u; k < tf.frame_count; k++)
        CHECK(tf.frames[k].has_view == 1 && memcmp(tf.frames[k].view, g_seen[k].view, sizeof g_seen[k].view) == 0 &&
              memcmp(tf.frames[k].eye, g_seen[k].eye, sizeof g_seen[k].eye) == 0 && tf.frames[k].sounds_sum[2] == g_seen[k].sounds_sum[2],
              "and has the same views, and the music");
    CHECK(g_seen[0].sounds_sum[2] != 0u, "which begins with the mission");
    ow_trace_file_free(&tf);
    (void)remove(path);
    ow_sim_destroy(&sim);
}

/* What the frames of a replay sound like, for its callback */
static uint32_t g_sums[8][2];

static void hear(void *user, const ow_trace_frame *frame)
{
    if (frame->tick < 8u) memcpy(g_sums[frame->tick], frame->sounds_sum, sizeof g_sums[0]);
    if (frame->sounds[0] == NULL || frame->sounds[1] == NULL) (*(int *)user)++;
}

/* Writes the file again with one text in the place of another. Returns how many there were. */
static int written_again(const char *from, const char *to, const char *old, const char *with)
{
    static char text[1 << 16];
    FILE *f = fopen(from, "rb");
    size_t n = f != NULL ? fread(text, 1u, sizeof text - 1u, f) : 0u;
    char *at, *p = text;
    int count = 0;
    if (f != NULL) fclose(f);
    text[n] = '\0';
    f = fopen(to, "wb");
    if (f == NULL) return -1;
    while ((at = strstr(p, old)) != NULL) {
        (void)fwrite(p, 1u, (size_t)(at - p), f);
        (void)fputs(with, f);
        p = at + strlen(old);
        count++;
    }
    (void)fputs(p, f);
    return fclose(f) == 0 ? count : -1;
}

/* A recording that says what was heard is compared by that as well. */
static void test_recorded_sounds(void)
{
    static const char path[] = "test_trace_replay_sounds.owtr", other[] = "test_trace_replay_other.owtr";
    ow_mis_mission mis;
    ow_sim sim;
    ow_trace_file tf, dumped;
    ow_trace_diff_opts opts;
    ow_trace_diff_report rep;
    ow_trace_frame frames[8];
    uint32_t sums[8][2];
    char line[256];
    uint32_t k;
    int without = 0;

    build_synthetic_mission(&mis);
    ow_sim_init(&sim);
    CHECK(ow_sim_load(&sim, "SYNTH01", &mis, NULL, NULL, 77u) == 0, "load the mission");
    memset(&tf, 0, sizeof(tf));
    memset(frames, 0, sizeof(frames));
    tf.schema_version = 1u;
    snprintf(tf.mission, sizeof(tf.mission), "SYNTH01");
    tf.original_sim = 1;
    tf.tick_rate    = 60u;
    tf.seed         = 77u;
    tf.frame_count  = 8u;
    tf.frames       = frames;
    for (k = 0u; k < 8u; k++) {
        frames[k].tick     = k;
        frames[k].dt_ticks = 2;
        frames[k].dt_us    = 33000u;
        frames[k].actions  = k >= 2u && k < 6u ? OW_SIM_ACT_JUMP : 0u; /* his jets */
    }
    ow_trace_diff_opts_defaults(&opts);
    CHECK(ow_trace_replay_diff(&sim, &tf, &opts, &rep) == 0 && rep.sounds_first_div == -2 && rep.sounds_alike == 0u,
          "nothing is compared when the recording says nothing");

    opts.dump_path  = path;
    opts.frame      = hear;
    opts.frame_user = &without;
    ow_sim_reset(&sim, 77u);
    CHECK(ow_trace_replay_diff(&sim, &tf, &opts, &rep) == 0, "the replay ran");
    CHECK(without == 0, "every frame has its two texts");
    CHECK(g_sums[1][0] == 0u && g_sums[2][0] != 0u && g_sums[5][0] != 0u, "the jets are heard, and nothing before them");
    CHECK(sim.audio_event_count < 8u, "the requests do not pile up");
    memcpy(sums, g_sums, sizeof sums);
    CHECK(ow_trace_load_file(path, &dumped) == 0, "the dump parses");
    for (k = 0u; k < dumped.frame_count; k++)
        CHECK(dumped.frames[k].sounds_sum[0] == sums[k][0] && dumped.frames[k].sounds_sum[1] == sums[k][1],
              "what is read is what was written");

    ow_trace_diff_opts_defaults(&opts);
    opts.frame      = hear; /* without a dump too */
    opts.frame_user = &without;
    memset(g_sums, 0, sizeof g_sums);
    ow_sim_reset(&sim, 77u);
    CHECK(ow_trace_replay_diff(&sim, &dumped, &opts, &rep) == 0 && rep.sounds_first_div == -1 && rep.sounds_alike == 8u,
          "it sounds the same again");
    CHECK(memcmp(sums, g_sums, sizeof sums) == 0 && without == 0, "and the callback hears it");
    dumped.frames[4].sounds_sum[0] ^= 1u;
    dumped.frames[6].sounds_sum[0] ^= 1u;
    dumped.frames[1].sounds_sum[1] ^= 1u; /* a frame's own are not compared here */
    ow_sim_reset(&sim, 77u);
    opts.frame = NULL;
    CHECK(ow_trace_replay_diff(&sim, &dumped, &opts, &rep) == 0 && rep.sounds_first_div == 4 && rep.sounds_alike == 6u,
          "the first that is not the same is told, and how many are");
    CHECK(rep.matched == 1, "which does not make the player's way another one");
    ow_trace_file_free(&dumped);

    CHECK(written_again(path, other, " s=52.1@", " s=52.2@") == 4, "the jets are in the file four times");
    CHECK(ow_trace_load_file(other, &dumped) == 0, "it is read");
    for (k = 0u; k < dumped.frame_count; k++)
        CHECK((dumped.frames[k].sounds_sum[0] != sums[k][0]) == (k >= 2u && k < 6u), "one letter makes a difference");
    ow_trace_file_free(&dumped);
    CHECK(written_again(path, other, " s=52.1@", " s= 52.1@") == 4 && ow_trace_load_file(other, &dumped) != 0,
          "nothing at all is not a sound");
    CHECK(written_again(path, other, " s=52.1@", " f=1.0;52.1@") == 4 && ow_trace_load_file(other, &dumped) == 0,
          "a frame's alone");
    CHECK(dumped.frames[3].sounds_sum[0] == 0u && dumped.frames[3].sounds_sum[1] != 0u, "are the frame's");
    ow_trace_file_free(&dumped);
    CHECK(written_again(path, other, " s=52.1@", " f=1.0 s=52.1@") == 4 && ow_trace_load_file(other, &dumped) != 0,
          "the update's come first");
    (void)remove(path);
    (void)remove(other);

    { /* 0x811C9DC5 and 0x01000193 are FNV-1a's, as in the tools that write such sums. */
        static const char head[] = "OWTR 1 mission=SYNTH01 original_sim=1 tick_rate=60 seed=1 driver=0\n";
        snprintf(line, sizeof line, "%sT 0 2 33000 0x0 0 0 0 0 0 0 0 0 0 0 0 50 40 300 0 1 0x1 0 | - | - | c=5 s=a f=foobar\n", head);
        CHECK(ow_trace_parse(line, &dumped) == 0, "a line by hand");
        CHECK(dumped.frame_count == 1u && dumped.frames[0].sounds_sum[0] == 0xE40C292Cu &&
              dumped.frames[0].sounds_sum[1] == 0xBF9CF968u, "has the sums that everybody has for it");
        ow_trace_file_free(&dumped);
    }
    ow_sim_destroy(&sim);
}

int main(void)
{
    test_parser_valid_and_invalid();
    test_parser_boundaries();
    test_game_rand_sequence();
    test_compare_frames_exact_and_tolerance();
    test_self_replay_and_injected_divergence();
    test_recorded_mission_clock();
    test_recorded_view_key();
    test_a_whole_player();
    test_recorded_sounds();
    printf("test_trace_replay: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}

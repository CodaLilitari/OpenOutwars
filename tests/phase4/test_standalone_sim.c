#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

/* OpenOutwars Phase 4: Standalone Engine Loaders, Deterministic Simulation,
 * Shift-3 Heightfield Contact, Replay Determinism, Fan Missions & GL3 Capture Test.
 */

#include "standalone/ow_formats.h"
#include "standalone/ow_game.h"
#include "standalone/ow_replay.h"
#include "standalone/ow_sim.h"

#include "../phase3/ow_test.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#define ow_p4_mkdir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define ow_p4_mkdir(p) mkdir((p), 0755)
#endif

/* ---------------------------------------------------------------------------
 * Binary Writers for Synthetic Format Fixtures (zero game files needed!)
 * --------------------------------------------------------------------------- */

typedef struct bbuf {
    uint8_t *data;
    size_t   len;
    size_t   cap;
} bbuf;

static void bb_free(bbuf *b)
{
    free(b->data);
    b->data = NULL;
    b->len = b->cap = 0u;
}

static void bb_put(bbuf *b, const void *src, size_t n)
{
    if (b->len + n > b->cap) {
        size_t ncap = (b->cap == 0u) ? 512u : (b->cap * 2u);
        while (ncap < b->len + n) ncap *= 2u;
        b->data = (uint8_t *)realloc(b->data, ncap);
        b->cap  = ncap;
    }
    if (n > 0u) {
        memcpy(b->data + b->len, src, n);
        b->len += n;
    }
}

static void bb_u8(bbuf *b, uint8_t v)  { bb_put(b, &v, 1u); }
static void bb_u16(bbuf *b, uint16_t v)
{
    uint8_t d[2];
    d[0] = (uint8_t)(v & 0xFFu);
    d[1] = (uint8_t)((v >> 8u) & 0xFFu);
    bb_put(b, d, 2u);
}
static void bb_i16(bbuf *b, int16_t v) { bb_u16(b, (uint16_t)v); }
static void bb_u32(bbuf *b, uint32_t v)
{
    uint8_t d[4];
    d[0] = (uint8_t)(v & 0xFFu);
    d[1] = (uint8_t)((v >> 8u) & 0xFFu);
    d[2] = (uint8_t)((v >> 16u) & 0xFFu);
    d[3] = (uint8_t)((v >> 24u) & 0xFFu);
    bb_put(b, d, 4u);
}
static void bb_i32(bbuf *b, int32_t v) { bb_u32(b, (uint32_t)v); }
static void bb_f32(bbuf *b, float f)
{
    uint32_t u = 0u;
    memcpy(&u, &f, 4u);
    bb_u32(b, u);
}
static void bb_pstr(bbuf *b, const char *s)
{
    size_t n = strlen(s);
    if (n > 255u) n = 255u;
    bb_u8(b, (uint8_t)n);
    bb_put(b, s, n);
}
static void bb_zeros(bbuf *b, size_t n)
{
    uint8_t z = 0u;
    size_t i;
    for (i = 0u; i < n; i++) bb_u8(b, z);
}

/* Build a complete valid .MIS v1.8 or v1.9 binary in memory */
static void build_synthetic_mis(bbuf *b, int is_v19)
{
    int i;
    memset(b, 0, sizeof(*b));
    bb_pstr(b, is_v19 ? "Mission Builder v1.9" : "Mission Builder v1.8");
    bb_pstr(b, "Synthetic Test Mission");
    bb_i32(b, 0); /* multiplayer */
    bb_pstr(b, "SynthOp");
    bb_i32(b, 4); /* max_players */
    bb_i32(b, 0); /* game_type */
    bb_u8(b, 0x1Fu); /* game_options */
    bb_i32(b, 1); /* tech_level */
    bb_i32(b, -1); bb_i32(b, -1); bb_i32(b, -1); /* squadmates */
    bb_i32(b, 1); /* suit */
    for (i = 0; i < 5; i++) bb_i32(b, 0); /* weapons */
    bb_pstr(b, "synth.dpc");
    bb_u16(b, 1u);
    bb_i32(b, 0); /* climate */
    bb_zeros(b, 12u); /* reserved_12 */
    bb_i32(b, 0); /* model_files */
    bb_i32(b, 1); bb_pstr(b, "inf_ma.dpc"); bb_u16(b, 100u); /* unit_files */
    bb_i32(b, 0); /* time_limit */

    /* Environment */
    bb_i32(b, 2000); bb_i32(b, 2000); /* map_size */
    bb_i32(b, 0); /* mission_start */
    bb_i32(b, 32000);  bb_i32(b, 0); /* N */
    bb_i32(b, -32000); bb_i32(b, 0); /* S */
    bb_i32(b, 32000);  bb_i32(b, 0); /* E */
    bb_i32(b, -32000); bb_i32(b, 0); /* W */
    bb_i32(b, 32000);  bb_i32(b, 0); /* Top */
    bb_i32(b, -32000); bb_i32(b, 0); /* Bottom */

    /* Packed 48B atmosphere */
    bb_u16(b, 1u); /* fog_on */
    bb_u32(b, 800u); /* fog_range */
    bb_u8(b, 60u); bb_u8(b, 90u); bb_u8(b, 110u); /* fog_rgb */
    bb_f32(b, 0.8f); bb_f32(b, 0.9f); bb_f32(b, 1.0f); /* fog_power */
    bb_u8(b, 20u); bb_u8(b, 30u); bb_u8(b, 40u); /* bg_rgb */
    bb_u32(b, 1000u); /* clip_range */
    bb_u32(b, 0u); bb_u32(b, 0u); bb_u32(b, 0u);
    bb_i32(b, 1); bb_i32(b, 2); /* sound_use_special_id, cd_track */

    bb_pstr(b, "synth_m1.pcx");
    if (is_v19) {
        bb_pstr(b, ""); bb_pstr(b, ""); bb_pstr(b, "");
        for (i = 0; i < 8; i++) bb_i32(b, 0);
    }
    bb_i32(b, 2000); bb_i32(b, 2000);
    bb_i32(b, 0); bb_i32(b, 0);
    bb_pstr(b, "");

    /* Body */
    bb_zeros(b, 12u);
    bb_pstr(b, "Move to Goal Nav! Counter=%0");
    bb_pstr(b, "Goal Reached!");
    bb_pstr(b, ""); bb_pstr(b, ""); bb_pstr(b, "");

    /* 1 Flag */
    bb_i32(b, 1);
    bb_pstr(b, "Started"); bb_i32(b, 0);

    /* 1 Counter */
    bb_i32(b, 1);
    bb_pstr(b, "Kills"); bb_i32(b, 1);

    /* 3 Triggers:
     * 0: Time 0:00 -> set flag 0, display text 0, turn off jets
     * 1: Unit 0 reaches Nav 0 -> Mission Completed (result=4)
     * 2: Counter 0 == 0 -> Mission Completed
     */
    bb_i32(b, 3);
    bb_pstr(b, "Start");     bb_i32(b, 5); bb_i32(b, 0); bb_i32(b, 0); bb_i32(b, 0); bb_i32(b, 0);
    bb_pstr(b, "ReachGoal"); bb_i32(b, 1); bb_i32(b, 0); bb_i32(b, 4); bb_i32(b, 0); bb_i32(b, 0);
    bb_pstr(b, "AllDead");   bb_i32(b, 4); bb_i32(b, 0); bb_i32(b, 8); bb_i32(b, 0); bb_i32(b, 0);

    /* 4 Actions */
    bb_i32(b, 4);
    bb_pstr(b, "SetFlag");   bb_i32(b, 0); bb_i32(b, 3); bb_i32(b, 0); bb_i32(b, 3); bb_i32(b, 0); bb_i32(b, 0);
    bb_pstr(b, "ShowMsg");   bb_i32(b, 0); bb_i32(b, 0); bb_i32(b, 0); bb_i32(b, 3); bb_i32(b, 0); bb_i32(b, 0);
    bb_pstr(b, "JetsOff");   bb_i32(b, 0); bb_i32(b, 0); bb_i32(b, 12); bb_i32(b, 2); bb_i32(b, 0); bb_i32(b, 0);
    bb_pstr(b, "WinGame");   bb_i32(b, 1); bb_i32(b, 6); bb_i32(b, 0); bb_i32(b, 0); bb_i32(b, 0); bb_i32(b, 0);

    /* 1 Nav point at file pos (0, 100, 0) -> world (0, 3200, 0), radius 15 (480 world) */
    bb_i32(b, 1);
    bb_pstr(b, "GoalNav");
    bb_i32(b, 0); bb_i32(b, 100); bb_i32(b, 0);
    bb_i32(b, 15); bb_i32(b, 20);
    bb_u8(b, 0u);

    /* 0 Objects */
    bb_i32(b, 0);

    /* 2 Units: player at (0, 0, 10) facing +Y (0 deg), enemy at (0, 30, 10) */
    bb_i32(b, 2);
    bb_pstr(b, "Player1");
    bb_i32(b, 1); bb_i32(b, 5);
    bb_pstr(b, "inf_ma.dpc");
    bb_i16(b, 100); bb_i32(b, 0);
    bb_i32(b, 0); bb_i32(b, 0); bb_i32(b, 10);
    bb_i32(b, 0); bb_i32(b, 0); bb_i32(b, 0);
    bb_i32(b, 0); bb_u8(b, 0x21u); bb_zeros(b, 8u);
    /* 1 order, as the game's player units carry: Patrol & Evade (0) over a
     * point list (3) holding GoalNav. The player's point-list navs form its area
     * list (player_spawn_finalize 0x482940), so reaching GoalNav fires
     * "unit 0 reaches nav 0"; with no such order the original never would. */
    bb_i32(b, 1);
    bb_i32(b, -1); bb_i32(b, 0); bb_i32(b, 3);
    bb_i32(b, 1); bb_i32(b, 0); bb_zeros(b, 28u);

    bb_pstr(b, "Target1");
    bb_i32(b, 1); bb_i32(b, 5);
    bb_pstr(b, "Laborer.dpc");
    bb_i16(b, 1020); bb_i32(b, 1);
    bb_i32(b, 0); bb_i32(b, 30); bb_i32(b, 10);
    bb_i32(b, 180); bb_i32(b, 0); bb_i32(b, 0);
    bb_i32(b, 0); bb_u8(b, 0x01u); bb_zeros(b, 8u);
    bb_i32(b, 0); /* orders */

    /* 1 Pickup (health at (0, 50, 0)) */
    bb_i32(b, 1);
    bb_i32(b, 2600); bb_i32(b, 500); bb_i32(b, 15);
    bb_i32(b, 0); bb_i32(b, 50); bb_i32(b, 0);
}

/* ---------------------------------------------------------------------------
 * Synthetic Tests (run everywhere, zero game assets required)
 * --------------------------------------------------------------------------- */

static void test_synthetic_formats(void)
{
    /* 1. .MML */
    {
        uint8_t mml_buf[64 * 2 + 44];
        ow_mml_list list;
        memset(mml_buf, 0, sizeof(mml_buf));
        memcpy(mml_buf, "mikhal1m", 8u);
        memcpy(mml_buf + 64, "abyss", 5u);
        OW_ASSERT_EQ_INT(ow_mml_parse(mml_buf, sizeof(mml_buf), &list), 0);
        OW_ASSERT_EQ_U32(list.count, 2u);
        OW_ASSERT_EQ_U32(list.tail_bytes, 44u);
        OW_ASSERT_STREQ(list.names[0], "mikhal1m");
        OW_ASSERT_STREQ(list.names[1], "abyss");
    }

    /* 2. .MIS v1.8 & v1.9 */
    {
        bbuf b18, b19;
        ow_mis_mission m18, m19;
        build_synthetic_mis(&b18, 0);
        build_synthetic_mis(&b19, 1);

        OW_ASSERT_EQ_INT(ow_mis_parse(b18.data, b18.len, &m18), 0);
        OW_ASSERT_EQ_SIZE(m18.trailing_bytes, 0u);
        OW_ASSERT_EQ_INT(m18.is_v19, 0);
        OW_ASSERT_STREQ(m18.environment_stem, "synth");
        OW_ASSERT_EQ_U32(m18.unit_count, 2u);
        OW_ASSERT_EQ_U32(m18.trigger_count, 3u);
        OW_ASSERT_EQ_U32(m18.action_count, 4u);
        OW_ASSERT_EQ_U32(m18.nav_count, 1u);

        OW_ASSERT_EQ_INT(ow_mis_parse(b19.data, b19.len, &m19), 0);
        OW_ASSERT_EQ_SIZE(m19.trailing_bytes, 0u);
        OW_ASSERT_EQ_INT(m19.is_v19, 1);
        OW_ASSERT_EQ_U32(m19.pickup_count, 1u);
        OW_ASSERT_EQ_INT(m19.nav_points[0].world_pos[1], 3200);

        bb_free(&b18);
        bb_free(&b19);
    }

    /* 3. .MC motion + shortest-arc interpolation */
    {
        bbuf mc = { NULL, 0u, 0u };
        ow_mc_motion mot;
        ow_mc_frame pose;
        int v;
        bb_u32(&mc, 2u); /* 2 frames */
        /* Frame 0: root (10, 600, 20), bone 1 yaw = 2000 */
        bb_i16(&mc, 10); bb_i16(&mc, 600); bb_i16(&mc, 20); bb_u16(&mc, 0xBFF7u);
        bb_i16(&mc, 2000); bb_i16(&mc, 0); bb_i16(&mc, 0); bb_u16(&mc, 0xBFF7u);
        for (v = 2; v < 19; v++) { bb_i16(&mc, 0); bb_i16(&mc, 0); bb_i16(&mc, 0); bb_u16(&mc, 0xBFF7u); }
        /* Frame 1: root (30, 620, 20), bone 1 yaw = -2000 (shortest arc across 2048 -> +96 steps) */
        bb_i16(&mc, 30); bb_i16(&mc, 620); bb_i16(&mc, 20); bb_u16(&mc, 0xBFF7u);
        bb_i16(&mc, -2000); bb_i16(&mc, 0); bb_i16(&mc, 0); bb_u16(&mc, 0xBFF7u);
        for (v = 2; v < 19; v++) { bb_i16(&mc, 0); bb_i16(&mc, 0); bb_i16(&mc, 0); bb_u16(&mc, 0xBFF7u); }

        OW_ASSERT_EQ_INT(ow_mc_parse(mc.data, mc.len, &mot), 0);
        OW_ASSERT_EQ_U32(mot.frame_count, 2u);
        /* 600 - 578.56 = 21.44 -> 21 */
        OW_ASSERT_EQ_INT(mot.frames[0].root_pos[1], 21);
        ow_mc_sample(&mot, 0.5f, 0, &pose);
        OW_ASSERT_EQ_INT(pose.root_pos[0], 20);
        /* Halfway from 2000 to -2000 via +96 wrap is 2048 -> wraps to -2048 */
        OW_ASSERT_EQ_INT(pose.bone_angles[0][0], -2048);
        ow_mc_free(&mot);
        bb_free(&mc);
    }

    /* 4. .SPT parser */
    {
        static const char spt_txt[] =
            "; sample script\n"
            "DB shelldb/main.ff\n"
            "BACKGROUND mainbg.pcx\n"
            "CONTROLS keyboard,mouse\n"
            "BUTTON 102\n"
            "  LOCATION 120 240\n"
            "  DIMENSIONS 200 32\n"
            "  STRING \"SINGLE PLAYER\"\n"
            "END\n"
            "ENDSCRIPT\n";
        ow_spt_screen scr;
        OW_ASSERT_EQ_INT(ow_spt_parse(spt_txt, sizeof(spt_txt) - 1u, &scr), 0);
        OW_ASSERT_STREQ(scr.db_path, "shelldb/main.ff");
        OW_ASSERT_STREQ(scr.background, "mainbg.pcx");
        OW_ASSERT_EQ_U32(scr.control_count, 1u);
        OW_ASSERT_EQ_INT(scr.controls[0].id, 102);
        OW_ASSERT_EQ_INT(scr.controls[0].x, 120);
        OW_ASSERT_STREQ(scr.controls[0].text, "SINGLE PLAYER");
    }

    /* Regression: malformed TPC overflow/zero-advance & cyclic DPC pointer guards */
    {
        uint8_t bad_tpc[48];
        ow_tpc_bank tpc_out;
        memset(bad_tpc, 0, sizeof(bad_tpc));
        memcpy(bad_tpc, "TCPM", 4u);
        bad_tpc[4] = 0x43u; /* version */
        bad_tpc[12] = 1u;   /* count = 1 */
        /* rec_sz = 0 (would zero-advance), tim_id = 0x10, flags = 9 (palette bit) */
        bad_tpc[20] = 0x10u;
        bad_tpc[24] = 0x09u;
        /* pal_len = 0xFFFFFFF0 (32-bit wrap hazard on WASM32) */
        bad_tpc[28] = 0xF0u; bad_tpc[29] = 0xFFu; bad_tpc[30] = 0xFFu; bad_tpc[31] = 0xFFu;
        OW_ASSERT(ow_tpc_parse_copy(bad_tpc, sizeof(bad_tpc), &tpc_out) != 0);
    }
    {
        /* Cyclic DPC: op=1 group node at offset 0x20 pointing back to itself */
        uint8_t cyc_dpc[0x40];
        ow_dpc_scene dpc_out;
        memset(cyc_dpc, 0, sizeof(cyc_dpc));
        /* header: base=0x1000, root_shift=5, root_count=1, root[0]=0x1020 */
        cyc_dpc[0] = 0x00u; cyc_dpc[1] = 0x10u;
        cyc_dpc[8] = 5u;
        cyc_dpc[12] = 1u;
        cyc_dpc[16] = 0x20u; cyc_dpc[17] = 0x10u;
        /* node at 0x20: op=1, cnt=1 at +0x14, child[0]=0x1020 at +0x18 */
        cyc_dpc[0x20] = 1u;
        cyc_dpc[0x34] = 1u;
        cyc_dpc[0x38] = 0x20u; cyc_dpc[0x39] = 0x10u;
        OW_ASSERT(ow_dpc_parse(cyc_dpc, sizeof(cyc_dpc), NULL, &dpc_out) != 0);
    }
}

static void test_synthetic_sim_and_replay_determinism(void)
{
    bbuf b19;
    ow_mis_mission mis;
    ow_sim sim1, sim2;
    ow_replay_script script;
    ow_replay_result r1, r2;
    static const char csv[] =
        "# Walk straight north (+Y) from (0,0) to GoalNav (0,3200)\n"
        "frame,actions_hex,mouse_dx,mouse_dy,dt_ms\n"
        "0,0x01,0.0,0.0,33\n"
        "200,0x00,0.0,0.0,33\n";

    build_synthetic_mis(&b19, 1);
    OW_ASSERT_EQ_INT(ow_mis_parse(b19.data, b19.len, &mis), 0);
    bb_free(&b19);

    ow_sim_init(&sim1);
    ow_sim_init(&sim2);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim1, "synth", &mis, NULL, NULL, 12345u), 0);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim2, "synth", &mis, NULL, NULL, 12345u), 0);
    OW_ASSERT_EQ_INT(ow_replay_parse_csv(csv, &script), 0);

    OW_ASSERT_EQ_INT(ow_replay_run(&sim1, &script, 33u, 1, &r1), 0);
    OW_ASSERT_EQ_INT(ow_replay_run(&sim2, &script, 33u, 1, &r2), 0);

    OW_ASSERT_EQ_INT(r1.victory, 1);
    OW_ASSERT_EQ_INT(r1.mission_result, OW_MISSION_VICTORY);
    OW_ASSERT_EQ_INT(sim1.flags[0], 1);
    OW_ASSERT_EQ_INT(sim1.player.jets_enabled, 0);
    OW_ASSERT_STREQ(r1.state_hash, r2.state_hash);
    OW_ASSERT_EQ_INT(r1.frames_executed, r2.frames_executed);

    /* Verify JSON state snapshot contains key fields */
    {
        char jbuf[16384];
        int jn = ow_sim_serialize_state_json(&sim1, jbuf, sizeof(jbuf));
        OW_ASSERT(jn > 100);
        OW_ASSERT(strstr(jbuf, "\"mission_result\":4") != NULL);
        OW_ASSERT(strstr(jbuf, "\"victory\":true") != NULL);
        OW_ASSERT(strstr(jbuf, r1.state_hash) != NULL);
    }

    /* Regression: unsorted replay keyframes produce exact same state hash as sorted */
    {
        ow_replay_script s_sorted, s_unsorted;
        ow_replay_result r_sorted, r_unsorted;
        OW_ASSERT_EQ_INT(ow_replay_parse_csv("0,0x01,0,0,33\n5,0x00,0,0,33\n", &s_sorted), 0);
        OW_ASSERT_EQ_INT(ow_replay_parse_csv("5,0x00,0,0,33\n0,0x01,0,0,33\n", &s_unsorted), 0);
        ow_sim_reset(&sim1, 42u);
        OW_ASSERT_EQ_INT(ow_replay_run(&sim1, &s_sorted, 33u, 0, &r_sorted), 0);
        ow_sim_reset(&sim2, 42u);
        OW_ASSERT_EQ_INT(ow_replay_run(&sim2, &s_unsorted, 33u, 0, &r_unsorted), 0);
        OW_ASSERT_STREQ(r_sorted.state_hash, r_unsorted.state_hash);
        OW_ASSERT_EQ_INT(r_sorted.final_pos[0], r_unsorted.final_pos[0]);
        OW_ASSERT_EQ_INT(r_sorted.final_pos[1], r_unsorted.final_pos[1]);
        ow_replay_free(&s_sorted);
        ow_replay_free(&s_unsorted);
    }

    /* Regression: held dt_ms persists across frames until overridden */
    {
        ow_replay_script s_dt;
        ow_replay_result r_dt;
        OW_ASSERT_EQ_INT(ow_replay_parse_csv("0,0x01,0,0,50\n3,0x00,0,0,50\n", &s_dt), 0);
        ow_sim_reset(&sim1, 42u);
        OW_ASSERT_EQ_INT(ow_replay_run(&sim1, &s_dt, 33u, 0, &r_dt), 0);
        OW_ASSERT_EQ_U32((uint32_t)(sim1.sim_time_us / 1000u), 200u);
        ow_replay_free(&s_dt);
    }

    /* Regression: ow_sim_reset restores DPC switch initial_state */
    {
        sim1.has_dpc = 1;
        sim1.dpc.switch_count = 1u;
        sim1.dpc.switches[0].special_id    = 4901u;
        sim1.dpc.switches[0].initial_state = 2u;
        sim1.dpc.switches[0].state         = 0u;
        sim1.dpc.switches[0].destroyed     = 1;
        ow_sim_reset(&sim1, 42u);
        OW_ASSERT_EQ_INT((int)sim1.dpc.switches[0].state, 2);
        OW_ASSERT_EQ_INT(sim1.dpc.switches[0].destroyed, 0);
        sim1.has_dpc = 0;
    }

    ow_replay_free(&script);
    ow_sim_destroy(&sim1);
    ow_sim_destroy(&sim2);
}

/* ---------------------------------------------------------------------------
 * Real GOG Asset Tests (Read-Only against OW_TEST_GAME_DIR & OW_TEST_FAN_DIR)
 * --------------------------------------------------------------------------- */

static void test_real_gog_mik01_heightfield_and_victory(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    ow_game_config cfg;
    ow_game *game = NULL;
    ow_replay_script script;
    ow_replay_result res1, res2;
    const ow_sim *sim;

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("SKIP test_real_gog_mik01_heightfield_and_victory (OW_TEST_GAME_DIR unset)\n");
        return;
    }

    ow_game_config_defaults(&cfg);
    cfg.game_dir      = game_dir;
    cfg.headless      = 1;
    cfg.offscreen     = 1;
    cfg.enable_audio  = 0;
    cfg.enable_input  = 0;
    cfg.renderer_name = "none";

    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
    OW_ASSERT(ow_game_mml(game) != NULL);
    OW_ASSERT_EQ_U32(ow_game_mml(game)->count, 11u);
    OW_ASSERT(ow_game_main_menu_spt(game) != NULL);
    OW_ASSERT(ow_game_main_menu_spt(game)->control_count > 0u);

    OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Mik01", NULL, 42u), 0);
    sim = ow_game_sim_const(game);
    OW_ASSERT_EQ_SIZE(sim->mission.trailing_bytes, 0u);
    OW_ASSERT(sim->has_dpc);
    OW_ASSERT(sim->dpc.heightfield_count > 0u);
    OW_ASSERT(sim->ramps.loaded);

    /* EXACT Phase 2 shift-3 heightfield contact check from docs/handoff.md:1300-1310!
     * Player at (23072, 22240, 3179) + mover 4 (0, 0, -96) ->
     * local=(5768, 5560, 770), plane=(2220, 634, 3383, -4625),
     * depth_hf=-3, world_depth=12, push=(+6, +1, +9)! */
    {
        static const int32_t wpos[3]  = { 23072, 22240, 3179 };
        static const int32_t mover[3] = { 0, 0, -96 };
        ow_hf_contact ct;
        OW_ASSERT_EQ_INT(ow_dpc_query_heightfield_contact(&sim->dpc, wpos, mover, &ct), 1);
        OW_ASSERT_EQ_INT(ct.node_shift, 3);
        OW_ASSERT_EQ_INT(ct.root_shift, 5);
        OW_ASSERT_EQ_INT(ct.shift_delta, -2);
        OW_ASSERT_EQ_INT(ct.local_pt[0], 5768);
        OW_ASSERT_EQ_INT(ct.local_pt[1], 5560);
        OW_ASSERT_EQ_INT(ct.local_pt[2], 770);
        OW_ASSERT_EQ_INT(ct.plane[0], 2220);
        OW_ASSERT_EQ_INT(ct.plane[1], 634);
        OW_ASSERT_EQ_INT(ct.plane[2], 3383);
        OW_ASSERT_EQ_INT(ct.plane[3], -4625);
        OW_ASSERT_EQ_INT(ct.depth_hf, -3);
        OW_ASSERT_EQ_INT(ct.world_depth, 12);
        OW_ASSERT_EQ_INT(ct.push[0], 6);
        OW_ASSERT_EQ_INT(ct.push[1], 1);
        OW_ASSERT_EQ_INT(ct.push[2], 9);
    }

    /* Deterministic Mik01 canyon corridor walk from spawn (23072, 22240, -120 deg)
     * to Nav Charlie (44224, 62720, radius 1600) under verified 0x428980 + 0x42F8E0 physics. */
    {
        static const char mik01_csv[] =
            "frame,actions_hex,mouse_dx,mouse_dy,dt_ms\n"
            "0,0x01,580.0,0.0,33\n"
            "160,0x01,-210.0,0.0,33\n"
            "161,0x01,0.0,0.0,33\n"
            "1320,0x01,360.0,0.0,33\n"
            "1321,0x01,0.0,0.0,33\n"
            "1800,0x00,0.0,0.0,33\n";
        OW_ASSERT_EQ_INT(ow_replay_parse_csv(mik01_csv, &script), 0);

        OW_ASSERT_EQ_INT(ow_replay_run(ow_game_sim(game), &script, 33u, 1, &res1), 0);
        OW_ASSERT_EQ_INT(res1.victory, 1);
        OW_ASSERT_EQ_INT(res1.mission_result, OW_MISSION_VICTORY);
        OW_ASSERT_EQ_INT(sim->trigger_fired[1], 1); /* Game Start */
        OW_ASSERT_EQ_INT(sim->trigger_fired[2], 1); /* Time for sgt to die */
        OW_ASSERT_EQ_INT(sim->trigger_fired[8], 1); /* Time for Base Message */
        OW_ASSERT_EQ_INT(sim->trigger_fired[0], 1); /* ReachShip -> end game */
        OW_ASSERT_EQ_INT(sim->player.jets_enabled, 0); /* Effect 12 TurnOffJets */
        OW_ASSERT_EQ_INT(sim->units[2].alive, 0);      /* Sgt Deathwish eliminated */

        /* Re-run from scratch with same seed and assert 100% bit-identical hash! */
        ow_sim_reset(ow_game_sim(game), 42u);
        OW_ASSERT_EQ_INT(ow_replay_run(ow_game_sim(game), &script, 33u, 1, &res2), 0);
        OW_ASSERT_STREQ(res1.state_hash, res2.state_hash);
        OW_ASSERT_EQ_INT(res1.frames_executed, res2.frames_executed);
        OW_ASSERT_EQ_INT(res1.final_pos[0], res2.final_pos[0]);
        OW_ASSERT_EQ_INT(res1.final_pos[1], res2.final_pos[1]);
        OW_ASSERT_EQ_INT(res1.final_pos[2], res2.final_pos[2]);

        printf("  Mik01 standalone victory: frames=%lu pos=(%d,%d,%d) result=%d hash=%s\n",
               (unsigned long)res1.frames_executed,
               (int)res1.final_pos[0], (int)res1.final_pos[1], (int)res1.final_pos[2],
               (int)res1.mission_result, res1.state_hash);

        ow_replay_free(&script);
    }

    /* Offscreen GL3 PNG capture across all 3 visual modes (if renderer enabled) */
#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    {
        const char *cap_dir = getenv("OW_CAPTURE_DIR");
        if (cap_dir != NULL && cap_dir[0] != '\0') {
            char p_sw[512], p_d3d[512], p_enh[512];
            ow_capture_receipt r_sw, r_d3d, r_enh;
            (void)ow_p4_mkdir(cap_dir);
            ow_sim_reset(ow_game_sim(game), 42u);
            (void)ow_game_step(game, 33u);

            snprintf(p_sw,  sizeof(p_sw),  "%s/p4_mik01_classic_sw.png",  cap_dir);
            snprintf(p_d3d, sizeof(p_d3d), "%s/p4_mik01_classic_d3d.png", cap_dir);
            snprintf(p_enh, sizeof(p_enh), "%s/p4_mik01_enhanced.png",    cap_dir);

            OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_sw,  OW_VMODE_CLASSIC_SW,  0, 0, &r_sw),  0);
            OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_d3d, OW_VMODE_CLASSIC_D3D, 0, 0, &r_d3d), 0);
            OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_enh, OW_VMODE_ENHANCED,    0, 0, &r_enh), 0);
            /* Regression: capture_frame restores game visual mode and rejects invalid dims */
            OW_ASSERT_EQ_INT(ow_game_get_visual_mode(game), OW_VMODE_CLASSIC_D3D);
            OW_ASSERT(ow_game_capture_frame(game, p_enh, OW_VMODE_ENHANCED, 65536, 65536, &r_enh) != 0);
            OW_ASSERT(ow_game_capture_frame(game, p_enh, OW_VMODE_ENHANCED, 100, 100, &r_enh) != 0);
            OW_ASSERT_EQ_INT(ow_game_get_visual_mode(game), OW_VMODE_CLASSIC_D3D);

            OW_ASSERT_EQ_INT(r_sw.width, 640);
            OW_ASSERT_EQ_INT(r_sw.height, 480);
            OW_ASSERT_EQ_INT(r_enh.width, 1280);
            OW_ASSERT_EQ_INT(r_enh.height, 720);
            OW_ASSERT(r_sw.non_black_pct > 10.0f);
            OW_ASSERT(r_d3d.non_black_pct > 10.0f);
            OW_ASSERT(r_enh.non_black_pct > 10.0f);
            OW_ASSERT(strcmp(r_sw.sha256_hex, r_d3d.sha256_hex) != 0);
            OW_ASSERT(strcmp(r_d3d.sha256_hex, r_enh.sha256_hex) != 0);
            printf("  GL3 Captures: sw=%.1f%% (%s) d3d=%.1f%% (%s) enh=%.1f%% (%s)\n",
                   (double)r_sw.non_black_pct, r_sw.sha256_hex,
                   (double)r_d3d.non_black_pct, r_d3d.sha256_hex,
                   (double)r_enh.non_black_pct, r_enh.sha256_hex);
        }
    }
#endif

    ow_game_destroy(game);
}

static void test_real_gog_rag01_anub03_and_fan_missions(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    const char *fan_dir  = getenv("OW_TEST_FAN_DIR");
    ow_game_config cfg;
    ow_game *game = NULL;

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("SKIP test_real_gog_rag01_anub03_and_fan_missions (OW_TEST_GAME_DIR unset)\n");
        return;
    }

    ow_game_config_defaults(&cfg);
    cfg.game_dir      = game_dir;
    cfg.headless      = 1;
    cfg.offscreen     = 1;
    cfg.enable_audio  = 0;
    cfg.enable_input  = 0;
    cfg.renderer_name = "none";
    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);

    /* Rag01: load cleanly, step 30 frames, destroy sealed tunnel 4003 -> victory (result=4) */
    {
        char h1[OW_SHA256_HEX_SIZE], h2[OW_SHA256_HEX_SIZE];
        int f;
        OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Rag01", NULL, 7u), 0);
        OW_ASSERT_EQ_SIZE(ow_game_sim_const(game)->mission.trailing_bytes, 0u);
        for (f = 0; f < 30; f++) (void)ow_game_step(game, 33u);
        /* the level walk registered the tunnel's record; 1000 - armour 20
         * is past its 50 hit points */
        OW_ASSERT(ow_struct_find(ow_game_sim_const(game), 0x0FA3u, 0) >= 0);
        ow_struct_damage(ow_game_sim(game), ow_struct_find(ow_game_sim_const(game), 0x0FA3u, 0), 1000);
        OW_ASSERT_EQ_INT(ow_game_sim_const(game)->mission_result, OW_MISSION_VICTORY);
        ow_sim_compute_state_hash(ow_game_sim_const(game), h1);

        ow_sim_reset(ow_game_sim(game), 7u);
        OW_ASSERT_EQ_INT(ow_game_sim_const(game)->mission_result, OW_MISSION_RUNNING);
        OW_ASSERT_EQ_INT(ow_game_sim_const(game)->structures.count, 1);
        for (f = 0; f < 30; f++) (void)ow_game_step(game, 33u);
        ow_struct_damage(ow_game_sim(game), ow_struct_find(ow_game_sim_const(game), 0x0FA3u, 0), 1000);
        ow_sim_compute_state_hash(ow_game_sim_const(game), h2);
        OW_ASSERT_STREQ(h1, h2);
        printf("  Rag01 victory hash=%s\n", h1);
    }

    /* Anub03: load cleanly, kill turret 4 -> decrements counter 0, destroy tunnel 4011 -> victory */
    {
        int32_t c0_before;
        int f;
        OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Anub03", NULL, 9u), 0);
        OW_ASSERT_EQ_SIZE(ow_game_sim_const(game)->mission.trailing_bytes, 0u);
        c0_before = ow_game_sim_const(game)->counters[0];
        for (f = 0; f < 10; f++) (void)ow_game_step(game, 33u);
        ow_sim_damage_unit(ow_game_sim(game), 4u, 9999);
        OW_ASSERT_EQ_INT(ow_game_sim_const(game)->counters[0], c0_before - 1);
        OW_ASSERT(ow_struct_find(ow_game_sim_const(game), 0x0FABu, 0) >= 0);
        ow_struct_damage(ow_game_sim(game), ow_struct_find(ow_game_sim_const(game), 0x0FABu, 0), 1000);
        OW_ASSERT_EQ_INT(ow_game_sim_const(game)->mission_result, OW_MISSION_VICTORY);
        printf("  Anub03 counter0 %d->%d & victory OK\n", (int)c0_before, (int)ow_game_sim_const(game)->counters[0]);
    }

    /* Fan-made missions: abyss.mis & anub1-sml.mis (read-only via OW_TEST_FAN_DIR) */
    if (fan_dir != NULL && fan_dir[0] != '\0') {
        char p_abyss[512], p_anub1[512];
        char ha1[OW_SHA256_HEX_SIZE], ha2[OW_SHA256_HEX_SIZE];
        char hb1[OW_SHA256_HEX_SIZE], hb2[OW_SHA256_HEX_SIZE];
        FILE *probe = NULL;
        int f;

        snprintf(p_abyss, sizeof(p_abyss), "%s/netmisn/abyss.mis", fan_dir);
        snprintf(p_anub1, sizeof(p_anub1), "%s/netmisn/anub1-sml.mis", fan_dir);
        probe = fopen(p_abyss, "rb");
        if (probe != NULL) {
            fclose(probe);
        } else {
            snprintf(p_abyss, sizeof(p_abyss), "%s/abyss.mis", fan_dir);
            snprintf(p_anub1, sizeof(p_anub1), "%s/anub1-sml.mis", fan_dir);
        }

        /* abyss.mis */
        OW_ASSERT_EQ_INT(ow_game_load_mission(game, "abyss", p_abyss, 99u), 0);
        OW_ASSERT_EQ_SIZE(ow_game_sim_const(game)->mission.trailing_bytes, 0u);
        OW_ASSERT_EQ_U32(ow_game_sim_const(game)->unit_count, 18u);
        for (f = 0; f < 60; f++) (void)ow_game_step(game, 33u);
        ow_sim_compute_state_hash(ow_game_sim_const(game), ha1);
        ow_sim_reset(ow_game_sim(game), 99u);
        for (f = 0; f < 60; f++) (void)ow_game_step(game, 33u);
        ow_sim_compute_state_hash(ow_game_sim_const(game), ha2);
        OW_ASSERT_STREQ(ha1, ha2);

        /* anub1-sml.mis: fires trigger 0 'GameStart' at 0:01 (31 frames @ 33ms) */
        OW_ASSERT_EQ_INT(ow_game_load_mission(game, "anub1-sml", p_anub1, 99u), 0);
        OW_ASSERT_EQ_SIZE(ow_game_sim_const(game)->mission.trailing_bytes, 0u);
        OW_ASSERT_EQ_U32(ow_game_sim_const(game)->unit_count, 25u);
        for (f = 0; f < 60; f++) (void)ow_game_step(game, 33u);
        OW_ASSERT_EQ_INT(ow_game_sim_const(game)->trigger_fired[0], 1);
        ow_sim_compute_state_hash(ow_game_sim_const(game), hb1);
        ow_sim_reset(ow_game_sim(game), 99u);
        for (f = 0; f < 60; f++) (void)ow_game_step(game, 33u);
        ow_sim_compute_state_hash(ow_game_sim_const(game), hb2);
        OW_ASSERT_STREQ(hb1, hb2);

        printf("  Fan missions OK: abyss=%s anub1-sml=%s\n", ha1, hb1);
    } else {
        printf("SKIP fan missions (OW_TEST_FAN_DIR unset and default path absent)\n");
    }

    ow_game_destroy(game);
}

int main(void)
{
    OW_RUN_TEST(test_synthetic_formats);
    OW_RUN_TEST(test_synthetic_sim_and_replay_determinism);
    OW_RUN_TEST(test_real_gog_mik01_heightfield_and_victory);
    OW_RUN_TEST(test_real_gog_rag01_anub03_and_fan_missions);
    OW_TEST_FINISH("phase4_standalone_sim");
}

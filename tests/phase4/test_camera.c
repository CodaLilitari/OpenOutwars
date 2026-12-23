/* test_camera.c - the player's camera (0x4A690C: ow_body_camera_step in
 * ow_body_core.c) against outwars.exe
 *
 * tools/emulate_camera.py moves a body about, in the open and near the squads of
 * every mission in its level, with a camera that changes its view now and then,
 * has a player press the keys for the views and the wings in places that change
 * the view, and prints camera_golden.h; this makes the same scenes from the same
 * seed and compares the hashes. The levels need the game's files, so without
 * OW_TEST_GAME_DIR they are left out. With OW_CAMERA_ROWS=views, levels or keys the
 * records go to stdout as the tool's --rows prints them. */
#include "standalone/ow_body_core.h"
#include "standalone/ow_camera.h"
#include "standalone/ow_collide.h"
#include "standalone/ow_game.h"
#include "standalone/ow_sim.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "camera_golden.h"

enum { SEED = 0x2468ACE1, HEAVY_HIT = -0x32, VIEWS = 6 };

static int g_checks, g_bad;

#define CHECK(cond, ...)                       \
    do {                                       \
        g_checks++;                            \
        if (!(cond)) {                         \
            g_bad++;                           \
            fprintf(stderr, "FAIL ");          \
            fprintf(stderr, __VA_ARGS__);      \
            fputc('\n', stderr);               \
        }                                      \
    } while (0)

/* ---- the scenes ----------------------------------------------------------- */

static uint32_t g_scenes;

static int32_t pick(int32_t n)
{
    g_scenes = g_scenes * 0x41C64E6Du + 0x3039u;
    return (int32_t)((g_scenes >> 16) & 0x7FFFu) % n;
}

static int32_t span(int32_t n) { return pick(2 * n + 1) - n; }

static uint32_t g_hash;
static int g_rows;

static void put(int32_t v)
{
    int i;
    for (i = 0; i < 4; i++)
        g_hash = (g_hash ^ (((uint32_t)v >> (8 * i)) & 0xFFu)) * 0x01000193u;
    if (g_rows) printf(" %d", (int)v);
}

static void begin(const char *kind)
{
    const char *rows = getenv("OW_CAMERA_ROWS");
    g_rows = rows != NULL && strcmp(rows, kind) == 0;
    g_hash = 0x811C9DC5u;
    g_scenes = (uint32_t)SEED;
}

/* What else there is to a tick */
static void pick_moment(ow_body_state *b, ow_body_clock *clk, int dead)
{
    static const int32_t scales[6] = {12, 20, 30, 35, 60, 70};
    int left, right;
    b->glider_active = pick(5) == 0;
    b->quickturn = pick(9) == 0;
    b->dead = dead != 0;
    b->airborne = (uint8_t)pick(2);
    b->glider_roll_lock = pick(8) == 0;
    b->glider_flip = pick(8) == 0;
    left = pick(6) == 0;
    right = pick(6) == 0;
    b->roll_keys = (uint8_t)(left || right);
    b->clearance = pick(700);
    if (pick(12) == 0) b->view_jolt = HEAVY_HIT;
    b->any_collision = pick(5) == 0;
    clk->scale = scales[pick(6)];
}

static int32_t clamp(int32_t v, int32_t most) { return v > most ? most : v < -most ? -most : v; }

/* One body and its camera. From tick end on he is dead. */
static void walk(const char *what, int32_t pos[3], int32_t tilt, int32_t far_off, int32_t change, int ticks, int end,
                 const ow_dpc_scene *level, int32_t behind[9])
{
    static ow_body_state b;
    ow_body_camera cam;
    ow_body_clock clk;
    int32_t step[3] = {0, 0, 0}, turn[2] = {0, 0};
    int t, k;
    memset(&b, 0, sizeof b);
    ow_body_camera_init(&cam);
    memset(&clk, 0, sizeof clk);
    /* the original keeps the turn of the last chase camera from one mission to the next */
    memcpy(cam.behind, behind, sizeof cam.behind);
    b.view_rate = 2;
    b.angles[0] = (int16_t)span(tilt);
    b.angles[2] = (int16_t)span(2047);
    memcpy(b.view, b.angles, sizeof b.view);
    ow_body_camera_spawn(&cam, pos);
    for (t = 0; t < ticks; t++) {
        if (pick(6) == 0) {
            turn[0] = span(60);
            turn[1] = span(200);
        }
        if (pick(6) == 0)
            for (k = 0; k < 3; k++) step[k] = span(k < 2 ? far_off : far_off / 3);
        if (pick(change) == 0) cam.view = OW_VIEW_FIRST + pick(VIEWS);
        for (k = 0; k < 3; k++) pos[k] += step[k];
        b.angles[0] = (int16_t)clamp(b.angles[0] + turn[0], 1000);
        b.angles[1] = (int16_t)span(700);
        b.angles[2] = (int16_t)((b.angles[2] + turn[1] + 2047 + 4095) % 4095 - 2047);
        pick_moment(&b, &clk, t >= end);
        /* or somebody else has turned him, and he aims as before */
        if (t == 0 || pick(5) != 0) memcpy(b.aim, b.angles, sizeof b.aim);
        clk.frame_count = (uint32_t)t;
        ow_body_camera_key(&cam, &b, OW_VIEW_KEY_NONE);
        ow_body_camera_step(&cam, pos, &b, level, &clk);
        if (g_rows) printf("%s %d:", what, t);
        for (k = 0; k < 3; k++) put(b.view[k]);
        for (k = 0; k < 3; k++) put(cam.pos[k]);
        put(cam.rate);
        put(b.view_rate);
        for (k = 0; k < 3; k++) put(cam.height[k]);
        put(cam.walled);
        if (g_rows) putchar('\n');
    }
    memcpy(behind, cam.behind, sizeof cam.behind);
}

static void test_in_the_open(void)
{
    int32_t behind[9] = {0};
    int i, k;
    begin("views");
    for (i = 0; i < CAMERA_SCENES; i++) {
        char what[40];
        int32_t pos[3];
        int end;
        for (k = 0; k < 3; k++) pos[k] = span(20000);
        end = 40 + pick(80);
        (void)snprintf(what, sizeof what, "scene %d", i);
        walk(what, pos, 900, 120, 15, CAMERA_TICKS, end, NULL, behind);
    }
    CHECK(g_hash == views_golden, "the five views are the original's (0x%08X)", (unsigned)g_hash);
}

static void test_in_level(ow_game *game, const char *mission, uint32_t want)
{
    const ow_sim *sim = ow_game_sim(game);
    int32_t behind[9] = {0};
    int i, k;
    if (ow_game_load_mission(game, mission, NULL, 1u) != 0) {
        CHECK(0, "%s does not load", mission);
        return;
    }
    begin("levels");
    for (i = 0; i < CAMERA_WALKS; i++) {
        const int32_t *squad = sim->mission.units[pick((int32_t)sim->mission.unit_count)].world_pos;
        char what[60];
        int32_t pos[3];
        int end;
        for (k = 0; k < 2; k++) pos[k] = squad[k] + span(800);
        pos[2] = squad[2] - 96 + pick(260);
        end = 30 + pick(60);
        (void)snprintf(what, sizeof what, "%s %d", mission, i);
        walk(what, pos, 300, 60, 25, CAMERA_WALK_TICKS, end, &sim->dpc, behind);
    }
    CHECK(g_hash == want, "%s: the camera sees walls as the original's (0x%08X)", mission, (unsigned)g_hash);
}

/* Most of Anub05 is a tunnel that wants the close view and has a fog of its
 * own, and the mission begins in there. */
static void test_the_tunnels(ow_game *game)
{
    ow_sim *sim = ow_game_sim(game);
    const ow_body_camera *cam = &sim->camera;
    static const int32_t above[3] = {-4928, 8192, 4000};
    if (ow_game_load_mission(game, "Anub05", NULL, 1u) != 0) {
        CHECK(0, "Anub05 does not load");
        return;
    }
    CHECK(cam->view == OW_VIEW_NEAR && cam->reach == 0, "Anub05: a mission begins with the near view and its own fog");
    ow_sim_step(sim, 33u);
    CHECK(cam->view == OW_VIEW_CLOSE && cam->fog == 300 && cam->reach == 400, "Anub05: the tunnel changes both");
    memcpy(sim->player.pos, above, sizeof above);
    ow_sim_step(sim, 33u);
    CHECK(cam->view == OW_VIEW_NEAR && cam->fog == 1400 && cam->reach == 1500, "Anub05: and so does its end");
    if (ow_game_load_mission(game, "Anub01", NULL, 1u) != 0) return;
    ow_sim_step(sim, 33u);
    CHECK(cam->view == OW_VIEW_NEAR && cam->reach == 0, "Anub01 has nothing of that");
}

/* The camera of the game's picture: the player's or one that somebody has
 * set, and the picture above the panel of the original's display */
static void test_the_picture(ow_game *game)
{
    static const float eye[3] = {10.0f, 20.0f, 30.0f}, target[3] = {10.0f, 520.0f, 30.0f};
    const ow_sim *sim = ow_game_sim(game);
    ow_dpc_eval_stats stats;
    ow_p3_atmosphere atmo;
    ow_camera cam;
    float reach;
    if (ow_game_load_mission(game, "Anub05", NULL, 1u) != 0) return;
    ow_sim_step(ow_game_sim(game), 33u);
    CHECK(ow_game_set_visual_mode(game, OW_VMODE_CLASSIC_D3D, 0, 0) == 0, "the classic mode");
    CHECK(ow_game_set_detail_level(game, 0) == 0, "low detail");
    ow_game_camera(game, &cam);
    CHECK(cam.eye[0] == (float)sim->camera.pos[0] && cam.eye[2] == (float)sim->camera.pos[2], "the player's camera");
    CHECK(cam.width == 640 && cam.height == 480 && fabsf(cam.middle - 19.0f / 120.0f) < 1e-6f, "above the panel");
    CHECK(cam.zfar == 400.0f * 32.0f, "the picture reaches as far as the tunnel lets it (%f)", (double)cam.zfar);
    CHECK(ow_game_get_last_render_stats(game, &stats, &atmo, &reach) == 1 && reach == cam.zfar &&
              atmo.fog_range == 300.0f * 32.0f && atmo.detail_level == 0u,
          "and the fog at every level of detail");
    ow_game_set_hud_hidden(game, 1);
    ow_game_camera(game, &cam);
    CHECK(cam.middle == 0.0f, "the whole screen without the display");
    ow_game_set_hud_hidden(game, 0);
    CHECK(ow_game_set_visual_mode(game, OW_VMODE_ENHANCED, 1280, 720) == 0, "the enhanced mode");
    ow_game_set_camera_override(game, eye, target, NULL);
    ow_game_camera(game, &cam);
    CHECK(cam.middle == 0.0f && cam.width == 1280 && cam.eye[1] == 20.0f && cam.front[1] == 1.0f && cam.top[2] == 1.0f,
          "a camera of one's own in the enhanced mode");
    CHECK(fabsf(cam.scale[0] * 16.0f / 9.0f - cam.scale[1]) < 1e-4f, "which is wide, and not stretched");
    ow_game_clear_camera_override(game);
}

static void test_levels(const char *dir)
{
    ow_game_config cfg;
    ow_game *game = NULL;
    size_t m;
    ow_game_config_defaults(&cfg);
    cfg.game_dir = dir;
    cfg.headless = 1;
    if (ow_game_create(&cfg, &game) != 0) {
        CHECK(0, "the game's files do not open");
        return;
    }
    for (m = 0; m < sizeof camera_levels_golden / sizeof camera_levels_golden[0]; m++)
        test_in_level(game, camera_levels_golden[m].mission, camera_levels_golden[m].hash);
    test_the_tunnels(game);
    test_the_picture(game);
    ow_game_destroy(game);
}

/* The renderer's matrix puts a point where the display marks it. From one side
 * of a picture of 4 to 3 to the other it is 70 degrees, as the original asks for
 * (0x46), and a wider one shows more to the sides. */
static void test_the_lens(void)
{
    static const int32_t sizes[3][2] = {{640, 480}, {1280, 720}, {1920, 800}};
    int i, k;
    g_scenes = (uint32_t)SEED;
    for (i = 0; i < 300; i++) {
        const int32_t *size = sizes[pick(3)];
        const int wide = pick(2);
        const float share = pick(2) ? OW_CAMERA_ABOVE_PANEL : 1.0f;
        const float edge = wide ? (float)size[0] / (float)size[1] * 0.75f : 1.0f;
        int32_t pos[3], axes[9];
        int16_t ang[3];
        float at[3], to[3], x, y, ahead, clip[4];
        ow_camera cam;
        for (k = 0; k < 3; k++) {
            pos[k] = span(20000);
            ang[k] = (int16_t)span(k == 0 ? 900 : 2047);
        }
        ow_col_angles_to_matrix(ang, axes);
        ow_camera_take(&cam, pos, axes);
        ow_camera_lens(&cam, size[0], size[1], wide, share);
        ow_camera_matrix(&cam, 16.0f, 32000.0f);
        for (k = 0; k < 3; k++) at[k] = cam.eye[k] + (float)span(9000);
        ahead = ow_camera_project(&cam, at, &x, &y);
        for (k = 0; k < 4; k++)
            clip[k] = cam.view_proj[k] * at[0] + cam.view_proj[4 + k] * at[1] + cam.view_proj[8 + k] * at[2] + cam.view_proj[12 + k];
        CHECK(fabsf(clip[3] - ahead) < 0.1f, "lens %d: how far ahead", i);
        if (ahead > 500.0f) {
            CHECK(fabsf((clip[0] / clip[3] * 0.5f + 0.5f) * (float)size[0] - x) < 0.2f &&
                      fabsf((0.5f - 0.5f * clip[1] / clip[3]) * (float)size[1] - y) < 0.2f,
                  "lens %d: the same place in the picture and on the display", i);
            CHECK(clip[2] / clip[3] > -1.0f && clip[2] / clip[3] < 1.0f, "lens %d: depth", i);
        }
        /* 35 degrees to the right of straight ahead. The axes are rounded to a
         * 4096th. */
        for (k = 0; k < 3; k++)
            to[k] = cam.eye[k] + 5000.0f * cam.front[k] + 5000.0f * tanf(35.0f * 3.14159265f / 180.0f) * edge * cam.right[k];
        (void)ow_camera_project(&cam, to, &x, &y);
        CHECK(fabsf(x - (float)size[0]) < 0.002f * (float)size[0] &&
                  fabsf(y - 0.5f * share * (float)size[1]) < 0.002f * (float)size[0],
              "lens %d: the edge is at %.1f %.1f", i, (double)x, (double)y);
    }
}

/* He leans when he turns by the keys, but not in the view from his eyes. */
static void test_he_leans(void)
{
    static const int32_t high_up[3] = {0, 0, 20000};
    int eyes, right;
    for (eyes = 0; eyes < 2; eyes++)
        for (right = 0; right < 2; right++) {
            static ow_body_state b;
            ow_body_clock clk;
            int32_t pos[3];
            int t;
            memset(&b, 0, sizeof b);
            ow_body_frame_clock_reset(&clk);
            memcpy(pos, high_up, sizeof pos);
            ow_body_init_for_suit(&b, 1, pos, NULL, 0);
            b.own_eyes = (uint8_t)eyes;
            for (t = 0; t < 10; t++) {
                ow_body_frame_clock_update(&clk, 2, 33000u);
                ow_body_control_tick(&b, pos, NULL, 340, 0, 0, right ? OW_SIM_ACT_TURN_RIGHT : OW_SIM_ACT_TURN_LEFT,
                                     0.0f, 0.0f, 1, &clk, NULL, NULL, NULL, NULL, NULL, NULL);
            }
            CHECK(eyes ? b.angles[1] == 0 : right ? b.angles[1] < -50 : b.angles[1] > 50, "he leans by %d", b.angles[1]);
            CHECK(right ? b.angles[2] > 0 : b.angles[2] < 0, "and turns by %d", b.angles[2]);
        }
}

/* His view begins as the mission turns him, from 0 to 4095, which is not yet the way
 * the camera counts. So it can be off by one in his first update. */
static void test_his_first_look(void)
{
    static const int32_t high_up[3] = {0, 0, 20000};
    static const struct { int16_t turned, seen[2]; } looks[] = {
        {0, {0, 0}}, {1024, {1024, 1024}}, {2560, {-1535, -1535}}, {3072, {-1024, -1023}}, {3584, {-512, -511}}
    };
    size_t i;
    int t;
    for (i = 0u; i < sizeof looks / sizeof looks[0]; i++) {
        static ow_body_state b;
        const int16_t ang[3] = {0, 0, looks[i].turned};
        ow_body_camera cam;
        ow_body_clock clk;
        int32_t pos[3];
        memset(&b, 0, sizeof b);
        ow_body_frame_clock_reset(&clk);
        memcpy(pos, high_up, sizeof pos);
        ow_body_init_for_suit(&b, 1, pos, ang, 0);
        ow_body_camera_init(&cam);
        ow_body_camera_spawn(&cam, pos);
        for (t = 0; t < 2; t++) {
            ow_body_frame_clock_update(&clk, 2, 33000u);
            ow_body_control_tick(&b, pos, NULL, 340, 0, 0, 0u, 0.0f, 0.0f, 1, &clk, NULL, NULL, NULL, NULL, NULL, NULL);
            ow_body_camera_step(&cam, pos, &b, NULL, &clk);
            CHECK(b.view[2] == looks[i].seen[t], "turned by %d he looks to %d in update %d", ang[2], b.view[2], t);
        }
    }
}

/* The keys for the views and for the wings, and the places that want another
 * view or have a fog of their own */
static void test_what_changes_the_view(void)
{
    enum { CLOSE = 0x1645, WATER = 0x1644, ACID = 0x1648, OTHER = 0x1646 };
    static const int marks[7] = {0, 0, CLOSE, CLOSE, WATER, ACID, OTHER};
    int i, t, k;
    begin("keys");
    for (i = 0; i < CAMERA_KEY_SCENES; i++) {
        static ow_body_state b;
        ow_body_camera cam;
        int wings, end, keys = 0, wings_key = 0, place[2] = {0, 0};
        memset(&b, 0, sizeof b);
        ow_body_camera_init(&cam);
        b.glider_latch = 1u;
        wings = pick(3) > 0;
        cam.hazy = pick(2);
        end = 60 + pick(80);
        for (t = 0; t < CAMERA_KEY_TICKS; t++) {
            int turned, wet, was_wet;
            if (pick(3) == 0) {
                keys = pick(3) ? 1 << pick(7) : 0;
                if (pick(5) == 0) keys |= 1 << pick(7);
            }
            if (pick(4) == 0) wings_key ^= 1;
            if (pick(6) == 0)
                for (k = 0; k < 2; k++) place[k] = marks[pick(7)];
            b.glider_flip = pick(8) == 0;
            b.glider_inverted = pick(8) == 0;
            b.glider_roll_lock = pick(8) == 0;
            b.glider_stalled = pick(8) == 0;
            b.airborne = (uint8_t)pick(2);
            b.glider_anim_cnt = (int16_t)pick(9);
            b.air_frames = (int16_t)pick(100);
            b.angles[0] = (int16_t)span(1000);
            b.angles[1] = (int16_t)span(700);
            b.angles[2] = (int16_t)span(2047);
            b.dead = t >= end;

            for (k = 0; k < 7 && !(keys >> k & 1); k++) {}
            ow_body_camera_key(&cam, &b, k < 7 ? k : OW_VIEW_KEY_NONE);
            turned = ow_body_toggle_glider(&b, wings_key, wings);
            if (turned != 0) ow_body_camera_wings(&cam, turned > 0);
            /* as body_physics_collide does it */
            wet = place[0] == WATER || place[0] == ACID || place[1] == WATER || place[1] == ACID;
            was_wet = b.in_water;
            b.in_water = (uint8_t)wet;
            b.water_frames = (int16_t)(wet ? b.water_frames + 1 : 0);
            ow_body_camera_place(&cam, &b, place[0] == CLOSE || place[1] == CLOSE, was_wet);

            if (g_rows) printf("keys %d %d:", i, t);
            put(cam.view);
            put(cam.outside);
            put(cam.key_down);
            put(cam.height[0]);
            put(cam.height[1]);
            put(cam.rate);
            put(cam.fog);
            put(cam.reach);
            put(b.glider_active);
            put(b.airborne);
            put(b.glider_stalled);
            put(b.glider_anim_cnt);
            put(b.air_frames);
            for (k = 0; k < 3; k++) put(b.move_angles[k]);
            if (g_rows) putchar('\n');
        }
    }
    CHECK(g_hash == keys_golden, "keys and places change the view as the original's (0x%08X)", (unsigned)g_hash);
}

int main(void)
{
    const char *dir = getenv("OW_TEST_GAME_DIR");
    test_the_lens();
    test_he_leans();
    test_his_first_look();
    test_in_the_open();
    test_what_changes_the_view();
    if (dir != NULL && dir[0] != '\0') test_levels(dir);
    fprintf(getenv("OW_CAMERA_ROWS") != NULL ? stderr : stdout, "test_camera: %d checks, %d failed\n", g_checks, g_bad);
    return g_bad != 0;
}

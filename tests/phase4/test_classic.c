/* A picture can be requested after the last update, repeatedly, without a
 * graphics device. Exercise the actual game/capture path, including reload. */
#include "../phase3/ow_test.h"
#include "standalone/ow_classic.h"
#include "standalone/ow_collide.h"
#include "standalone/ow_hy_rules.h"
#include "standalone/ow_game.h"
#include "renderer/ow_visual_mode.h"
#include "standalone/ow_shell.h"

#include <stdlib.h>

/* No game files. Two slots share one model but select different clips.
 * Also cover peers whose snapshots do not carry the motion nibble. */
static void test_pilot_clocks(void)
{
    static ow_sim sim;
    static ow_dpc_scene suit;
    ow_mc_motion clips[30] = {0};
    ow_mc_frame frames[2] = {0};
    ow_sim_remote_player *one = &sim.players[1], *two = &sim.players[2];
    ow_sim_init(&sim);
    sim.mission.multiplayer = 1;
    sim.mp_client = 1u;
    sim.clock.dt_ticks = 2;
    sim.mp_suits[1][0] = &suit;
    sim.suit_motion[0] = clips;
    clips[4].frame_count = clips[9].frame_count = 1;
    clips[4].frames = &frames[0];
    clips[9].frames = &frames[1];
    frames[0].root_pos[2] = 27;
    frames[1].root_pos[2] = -31;
    one->active = one->alive = one->grounded = 1;
    one->hp = one->max_hp = 50;
    one->combat.suit_class = 1;
    one->vel[1] = 32.0f;
    *two = *one;
    two->combat.body.posture_rate = 8;
    two->combat.body.posture = 9;
    ow_picture_step(&sim);
    OW_ASSERT_EQ_INT(sim.pilot_picture[1].clip, 4);
    OW_ASSERT_EQ_INT(sim.pilot_picture[2].clip, 9);
    OW_ASSERT_EQ_INT(sim.pilot_picture[1].pose.pos[2], 27);
    OW_ASSERT_EQ_INT(sim.pilot_picture[2].pose.pos[2], -31);
    one->active = 0;
    two->combat.suit_class = -1;
    ow_picture_step(&sim);
    OW_ASSERT(!sim.pilot_picture[1].suit && !sim.pilot_picture[2].suit);
    two->combat.suit_class = 1;
    two->combat.body.posture_rate = 0;
    ow_picture_step(&sim);
    OW_ASSERT_EQ_INT(sim.pilot_picture[2].pose.pos[2], 27);
    ow_picture_reset(&sim);
    OW_ASSERT(!sim.pilot_picture[2].suit);
    ow_sim_destroy(&sim);
}

static void test_detach(void)
{
    static ow_sim sim;
    ow_classic *c = ow_classic_new();
    OW_ASSERT(c != NULL);
    OW_ASSERT(c->tiles == NULL && c->picture == NULL);
    ow_sim_init(&sim);
    ow_classic_watch(c, &sim);
    OW_ASSERT(sim.picture.scene == &c->scene);
    ow_picture_reset(&sim);
    OW_ASSERT(sim.picture.scene == &c->scene);
    ow_classic_leave(c, &sim);
    OW_ASSERT(sim.picture.scene == NULL);
    ow_classic_free(c);
    ow_sim_destroy(&sim);
}

/* The last corner crosses a tile boundary by 1/32 of a pixel. It
 * touches a tile outside the final span. No mask from the old picture
 * should cut into the first full rectangle of an independent redraw. */
static void test_tile_restart(void)
{
    ow_tiles *t = ow_tiles_new();
    uint16_t fb[64 * 32] = {0};
    ow_poly sliver = {0}, full = {0};
    static const int32_t thin[4][2] = {{1035, 1409}, {2279, 847}, {2131, 945}, {1023, 1409}};
    static const int32_t rect[4][2] = {{512, 512}, {2560, 512}, {2560, 1536}, {512, 1536}};
    int i;
    OW_ASSERT(t != NULL);
    sliver.count = full.count = 4;
    memcpy(sliver.corners, thin, sizeof thin);
    memcpy(full.corners, rect, sizeof rect);
    full.colour = 0x1254;
    ow_tiles_begin(t, fb, 64, 64, 32, 0, 63, 0, 31);
    ow_tiles_draw(t, &sliver);
    ow_tiles_begin(t, fb, 64, 64, 32, 0, 63, 0, 31);
    ow_tiles_draw(t, &full);
    ow_tiles_free(t);
    for (i = 0; i < 64 * 32; i++)
        if (fb[i] != full.colour) break;
    OW_ASSERT_EQ_U32(i, 64 * 32);
}

/* The fast loop at 0x510D20 shares samples on a full opaque row
 * only. The two edge tiles here are partial. The last row is unpaired. */
static void test_texture_rows(void)
{
    static const int32_t rect[4][2] = {{640, 512}, {1152, 512}, {1152, 1056}, {640, 1056}};
    uint16_t pixels[24 * 18], plain[256] = {0};
    uint8_t indices[8 * 8];
    ow_tiles_texture texture = {indices, plain, 8u, 8u};
    ow_tiles *t = ow_tiles_new();
    ow_poly p = {0};
    int i, mode;
    OW_ASSERT(t != NULL);
    for (i = 0; i < 8; i++) {
        memset(indices + 8 * i, i, 8u);
        plain[i] = (uint16_t)(i + 1);
    }
    p.count = 4;
    memcpy(p.corners, rect, sizeof rect);
    memcpy(p.at, rect, sizeof p.at);
    p.uv[1][0] = p.uv[2][0] = 16 * 4096;
    p.uv[2][1] = 17 * 4096;
    for (mode = 0; mode < 3; mode++) {
        memset(pixels, 0, sizeof pixels);
        p.flags = OW_POLY_TEXTURED | OW_POLY_CLEAR | (mode == 1 ? OW_POLY_KEYED : 0u);
        ow_tiles_begin(t, pixels, 24, 24, 17, 0, 23, 0, 16);
        ow_tiles_use(t, &texture, 1, NULL, 0);
        ow_tiles_reduction(t, mode != 2);
        ow_tiles_draw(t, &p);
        for (i = 0; i < 17; i++) {
            OW_ASSERT_EQ_INT(pixels[24 * i + 6], (i & 7) + 1);
            OW_ASSERT_EQ_INT(pixels[24 * i + 10], (i & (mode == 0 ? 6 : 7)) + 1);
            OW_ASSERT_EQ_INT(pixels[24 * i + 17], (i & 7) + 1);
        }
        for (i = 24 * 17; i < 24 * 18; i++) OW_ASSERT_EQ_INT(pixels[i], 0);
    }
    ow_tiles_free(t);
}

/* At x = 512, half an ulp changes which side of a texel we sample.
 * 0x4FC36D spills dx to a float for the UV calculation. The path at
 * 0x4FCB17 keeps it in the x87 register with shadows disabled. */
static void test_tile_origin(void)
{
    static const int32_t rect[4][2] = {{512, 512}, {1024, 512}, {1024, 1024}, {512, 1024}};
    uint16_t pixels[16 * 16] = {0}, plain[256] = {17, 31};
    uint8_t indices[8 * 8] = {0, 1};
    ow_tiles_texture texture = {indices, plain, 8u, 8u};
    ow_tiles *t = ow_tiles_new();
    ow_poly p = {0};
    int level;
    OW_ASSERT(t != NULL);
    p.count = 4;
    memcpy(p.corners, rect, sizeof rect);
    p.flags = OW_POLY_TEXTURED | OW_POLY_DEEP;
    p.nearest = p.farthest = p.plane[OW_PLANE_NEAR][0] = 1.0f;
    p.range = 65536.0f;
    p.from[0] = -1.0f / 32768.0f;
    p.plane[OW_PLANE_U][0] = 512.0f * 32768.0f + 4096.0f;
    p.plane[OW_PLANE_U][1] = -32768.0f;
    ow_tiles_use(t, &texture, 1, NULL, 0);
    for (level = 2; level >= 0; level--) {
        pixels[0] = 0;
        ow_tiles_reduction(t, level);
        ow_tiles_begin(t, pixels, 16, 16, 16, 0, 15, 0, 15);
        ow_tiles_draw(t, &p);
        OW_ASSERT_EQ_INT(pixels[0], level == 2 ? 17 : 31);
    }
    ow_tiles_free(t);
}

/* The scene can reach the end of a tile that straddles the panel.
 * It must not cover the instruments, or write into the next tile. */
static void test_panel_coverage(void)
{
    ow_tiles *t = ow_tiles_new();
    uint16_t fb[32 * 24] = {0};
    ow_poly p = {0};
    static const int32_t panel[4][2] = {{768, 832}, {1024, 832}, {1024, 960}, {768, 960}};
    static const int32_t scene[4][2] = {{512, 768}, {1536, 768}, {1536, 1280}, {512, 1280}};
    OW_ASSERT(t != NULL);
    p.count = 4;
    memcpy(p.corners, panel, sizeof panel);
    p.colour = 0x1234;
    ow_tiles_begin_panel(t, fb, 32, 24, 1);
    ow_tiles_draw(t, &p);
    ow_tiles_scene(t, 11);
    memcpy(p.corners, scene, sizeof scene);
    p.colour = 0x2345;
    ow_tiles_draw(t, &p);
    ow_tiles_free(t);
    OW_ASSERT_EQ_U32(fb[10 * 32 + 8], 0x1234u);
    OW_ASSERT_EQ_U32(fb[13 * 32 + 8], 0x1234u);
    OW_ASSERT_EQ_U32(fb[13 * 32 + 7], 0x2345u);
    OW_ASSERT_EQ_U32(fb[15 * 32 + 8], 0x2345u);
    OW_ASSERT_EQ_U32(fb[16 * 32 + 8], 0u);
}

/* The mission stores ranges in metres. The scene uses 32 units per
 * metre. A negative visible range starts hidden, but after a reveal
 * its magnitude is still the viewing distance. */
static void test_pickup_view(void)
{
    static ow_sim sim;
    ow_classic *c = ow_classic_new();
    ow_sim_pickup *item = &sim.pickups[1];
    OW_ASSERT(c != NULL);
    ow_sim_init(&sim);
    ow_classic_watch(c, &sim);
    sim.pickup_count = 2;
    sim.pickups[0].collision_range = -2;
    item->active = 1;
    item->item_id = 2600;
    item->visible_range = 300;
    item->collision_range = 3;
    item->pos[1] = 9600;
    ow_picture_step(&sim);
    OW_ASSERT_EQ_U32(c->scene.sprite_count, 1u);
    OW_ASSERT_EQ_U32(c->scene.sprites[0].wide, 64u);
    OW_ASSERT_EQ_U32(c->scene.sprites[0].high, 64u);
    item->pos[1]++;
    ow_picture_step(&sim);
    OW_ASSERT_EQ_U32(c->scene.sprite_count, 0u);
    item->visible_range = -300;
    item->pos[1] = 5000;
    item->hidden = 1;
    ow_picture_step(&sim);
    OW_ASSERT_EQ_U32(c->scene.sprite_count, 0u);
    item->hidden = 0;
    ow_picture_step(&sim);
    OW_ASSERT_EQ_U32(c->scene.sprite_count, 1u);
    ow_classic_leave(c, &sim);
    ow_classic_free(c);
    ow_sim_destroy(&sim);
}

/* 0x4f9fc4 handles panel packets front to back. Its upper edges
 * are inclusive, but a solid rectangle's right and bottom are out. */
static void test_cockpit(void)
{
    static ow_sim sim;
    static uint16_t fb[640 * 480];
    ow_panel *p = &sim.picture.panel;
    ow_classic *c = ow_classic_new();
    uint32_t rng;

    OW_ASSERT(c != NULL);
    ow_sim_init(&sim);
    ow_classic_watch(c, &sim);
    c->tiles = ow_tiles_new();
    OW_ASSERT(c->tiles != NULL);
    sim.has_dpc = 1;
    p->bars[0].maximum = 50;
    p->bars[0].value = 25;
    p->shapes[0].kind = 2;
    p->shapes[0].x = 60;
    p->shapes[0].y = 425;
    p->shapes[0].size = 1;
    p->shapes[0].rgb[0] = 248u;
    p->shapes[1].kind = 4;
    p->shapes[1].x = 70;
    p->shapes[1].y = 425;
    p->shapes[1].size = 19;
    memset(p->shapes[1].rgb, 100, 3);
    p->shape_count = 2;
    rng = sim.rng_state;
    memset(fb, 0x33, sizeof fb);
    ow_classic_cockpit(c, &sim, fb);
    OW_ASSERT_EQ_U32(fb[425 * 640 + 59], 0xF800u);
    OW_ASSERT_EQ_U32(fb[425 * 640 + 60], 0x632Cu);
    OW_ASSERT_EQ_U32(fb[425 * 640 + 61], 0xF800u);
    OW_ASSERT_EQ_U32(fb[425 * 640 + 50], 0u);
    OW_ASSERT_EQ_U32(fb[434 * 640 + 591], 0u);
    OW_ASSERT_EQ_U32(fb[435 * 640 + 591], 0x1462u);
    OW_ASSERT_EQ_U32(fb[467 * 640 + 602], 0x1462u);
    OW_ASSERT_EQ_U32(fb[468 * 640 + 602], 0x3333u);
    OW_ASSERT_EQ_U32(fb[467 * 640 + 603], 0x3333u);
    OW_ASSERT_EQ_U32(fb[100 * 640 + 100], 0x3333u);
    /* A target at the centre. At 70% of 16 dots the last five are red. */
    {
        ow_panel_hit *h = &p->hits[0];
        int j;
        for (j = 0; j < 9; j++) c->scene.frame.turned[j] = j % 4 ? 0 : 4096;
        h->life = 3;
        h->pos[2] = 2020;
        h->width = 16;
        h->filled = 11;
        ow_classic_cockpit(c, &sim, fb);
        OW_ASSERT_EQ_U32(fb[198 * 640 + 311], 0x3333u);
        OW_ASSERT_EQ_U32(fb[198 * 640 + 312], 0x0640u);
        OW_ASSERT_EQ_U32(fb[201 * 640 + 322], 0x0640u);
        OW_ASSERT_EQ_U32(fb[201 * 640 + 323], 0xC800u);
        OW_ASSERT_EQ_U32(fb[201 * 640 + 327], 0xC800u);
        OW_ASSERT_EQ_U32(fb[202 * 640 + 327], 0x3333u);
    }
    /* At the top edge the two strokes that cross row zero are
     * rejected as whole packets. The other two remain visible. */
    {
        ow_body_state *b = &sim.player.combat.body;
        b->initialized = 1;
        b->obj_rot[4] = -4096;
        b->obj_rot[5] = 4096;
        ow_classic_cockpit(c, &sim, fb);
        OW_ASSERT_EQ_U32(fb[1 * 640 + 317], 0x3333u);
        OW_ASSERT_EQ_U32(fb[5 * 640 + 319], 0xDEFBu);
        b->initialized = 0;
    }
    /* Number every texel by its row. The moving layer can cover the base,
     * and the two shifted view flags leave the final tile without the
     * horizontal edge mask. Check both sides of the join. */
    {
        static uint8_t dots[128 * 128];
        static uint16_t plain[256];
        ow_dpc_hud_sprite *base = &sim.dpc.hud_art.panels[4];
        ow_dpc_hud_sprite *rim = &sim.dpc.hud_art.panels[7];
        int row;
        for (row = 0; row < 128; row++) {
            memset(dots + row * 128, row, 128);
            plain[row] = (uint16_t)row;
        }
        c->textures.count = 1;
        c->textures.pictures[0].dots = dots;
        c->textures.pictures[0].plain = plain;
        c->textures.pictures[0].width = c->textures.pictures[0].height = 128;
        base->valid = rim->valid = 1;
        base->tex_slot = rim->tex_slot = 0;
        base->du = rim->du = 127;
        base->v0 = rim->dv = 51;
        base->dv = 76;
        ow_classic_cockpit(c, &sim, fb);
        OW_ASSERT_EQ_U32(fb[435 * 640 + 591], 0x1462u);
        OW_ASSERT_EQ_U32(fb[404 * 640 + 631], 51u);
        OW_ASSERT_EQ_U32(fb[404 * 640 + 632], 50u);
        OW_ASSERT_EQ_U32(fb[407 * 640 + 639], 53u);
        OW_ASSERT_EQ_U32(fb[408 * 640 + 639], 55u);
        /* Slot 2 includes the extra column at x = 640. Its tiles
         * have surface offset zero. The last strip of the right rim
         * ends up in the corner but does not claim its coverage. */
        OW_ASSERT_EQ_U32(fb[0], 47u);
        OW_ASSERT_EQ_U32(fb[7 * 640 + 7], 53u);
        OW_ASSERT_EQ_U32(fb[8], 0x3333u);
        {
            ow_poly scene = {0};
            static const int32_t rect[4][2] = {{512, 512}, {768, 512}, {768, 768}, {512, 768}};
            memcpy(scene.corners, rect, sizeof rect);
            scene.count = 4;
            scene.colour = 0x2D4Eu;
            ow_tiles_draw(c->tiles, &scene);
            OW_ASSERT_EQ_U32(fb[0], 0x2D4Eu);
            OW_ASSERT_EQ_U32(fb[7 * 640 + 7], 0x2D4Eu);
        }
        /* 0x47A9FD repaints the fixed pieces in batches. Between
         * them the last four rows of the scene's last tile persist. */
        ow_panel_reset(p);
        for (sim.tick = 1; sim.tick <= 11; sim.tick++) {
            ow_panel_begin(p);
            OW_ASSERT_EQ_U32(p->redraw_base, sim.tick <= 4 ? 1u : 0u);
        }
        ow_panel_begin(p);
        ow_classic_cockpit(c, &sim, fb);
        fb[406 * 640 + 525] = 0x1245u;
        sim.tick++;
        ow_panel_begin(p);
        ow_classic_cockpit(c, &sim, fb);
        OW_ASSERT_EQ_U32(fb[406 * 640 + 525], 0x1245u);
        /* The music changes after the panel at 0x4B3AAA. Repaint
         * the next four pictures, even if we read a picture twice. */
        ow_music_begin(&sim);
        ow_music_frame(&sim);
        ow_classic_cockpit(c, &sim, fb);
        OW_ASSERT_EQ_U32(fb[406 * 640 + 525], 0x1245u);
        for (int step = 1; step <= 7; step++) {
            sim.tick++;
            ow_panel_begin(p);
            if (step == 2) {
                /* A second request renews the count without cancelling
                 * the repaint due on this very picture. */
                ow_music_begin(&sim);
                ow_music_frame(&sim);
            }
            fb[406 * 640 + 525] = 0x1245u;
            ow_classic_cockpit(c, &sim, fb);
            ow_classic_cockpit(c, &sim, fb);
            OW_ASSERT_EQ_U32(fb[406 * 640 + 525], step <= 6 ? 53u : 0x1245u);
        }
        while (sim.tick < 300) {
            sim.tick++;
            ow_panel_begin(p);
        }
        OW_ASSERT_EQ_U32(p->redraw_base, 0u);
        ow_classic_cockpit(c, &sim, fb);
        OW_ASSERT_EQ_U32(fb[406 * 640 + 525], 53u);
        fb[406 * 640 + 525] = 0x1245u;
        sim.tick++;
        ow_panel_begin(p);
        OW_ASSERT_EQ_U32(p->redraw_base, 1u);
        ow_classic_cockpit(c, &sim, fb);
        OW_ASSERT_EQ_U32(fb[406 * 640 + 525], 53u);
        c->textures.count = 0;
    }
    OW_ASSERT_EQ_U32(sim.rng_state, rng);
    ow_classic_leave(c, &sim);
    ow_classic_free(c);
    sim.has_dpc = 0;
    ow_sim_destroy(&sim);
}

#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
static ow_game *game;
static const char *output = "classic-capture-test.png";

static void test_capture(void)
{
    const char *dir = getenv("OW_TEST_GAME_DIR");
    char before[OW_SHA256_HEX_SIZE], after[OW_SHA256_HEX_SIZE];
    ow_capture_receipt a, b, other;
    ow_game_config cfg;
    ow_sim *sim;
    uint32_t rng;
    int i;

    if (!dir || !*dir) {
        puts("  SKIP captures without OW_TEST_GAME_DIR");
        return;
    }
    ow_game_config_defaults(&cfg);
    cfg.game_dir = dir;
    cfg.offscreen = cfg.headless = 1;
    cfg.enable_audio = cfg.enable_input = 0;
    cfg.renderer_name = "none";
    cfg.visual_mode = OW_VMODE_CLASSIC_D3D;
    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
    OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Jug01", NULL, 1u), 0);
    sim = ow_game_sim(game);
    OW_ASSERT(ow_game_software_view(game, 0u, 0) == NULL);
    for (i = 0; i < 3; i++) (void)ow_game_step(game, 33u);
    rng = sim->rng_state;
    ow_sim_compute_state_hash(sim, before);
    OW_ASSERT_EQ_INT(ow_game_capture_frame(game, output, OW_VMODE_CLASSIC_SW, 0, 0, &a), 0);
    OW_ASSERT_EQ_INT(a.width, 640);
    OW_ASSERT_EQ_INT(a.height, 480);
    OW_ASSERT(a.non_black_pct > 40.0f);
    OW_ASSERT_STREQ(ow_game_renderer_name(game), "headless");
    OW_ASSERT_EQ_INT(ow_game_get_visual_mode(game), OW_VMODE_CLASSIC_D3D);
    OW_ASSERT_EQ_INT(ow_game_capture_frame(game, output, OW_VMODE_CLASSIC_SW, 0, 0, &b), 0);
    OW_ASSERT_STREQ(a.sha256_hex, b.sha256_hex);
    ow_game_set_hud_hidden(game, 1);
    OW_ASSERT_EQ_INT(ow_game_capture_frame(game, output, OW_VMODE_CLASSIC_SW, 0, 0, &b), 0);
    OW_ASSERT(strcmp(a.sha256_hex, b.sha256_hex) != 0);
    ow_game_set_hud_hidden(game, 0);
    ow_game_set_hud_style(game, OW_HUD_STYLE_ENHANCED);
    OW_ASSERT_EQ_INT(ow_game_capture_frame(game, output, OW_VMODE_CLASSIC_SW, 0, 0, &other), 0);
    OW_ASSERT(strcmp(a.sha256_hex, other.sha256_hex) != 0);
    OW_ASSERT(strcmp(b.sha256_hex, other.sha256_hex) != 0);
    ow_game_set_hud_style(game, OW_HUD_STYLE_AUTO);
    ow_sim_compute_state_hash(sim, after);
    OW_ASSERT_STREQ(before, after);
    OW_ASSERT_EQ_U32(sim->rng_state, rng);
    OW_ASSERT_EQ_INT(ow_game_set_visual_mode(game, OW_VMODE_CLASSIC_SW, 0, 0), 0);
    OW_ASSERT_EQ_INT(ow_game_capture_frame(game, output, -1, 0, 0, &b), 0);
    OW_ASSERT_STREQ(a.sha256_hex, b.sha256_hex);
    OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Mik01", NULL, 1u), 0);
    (void)ow_game_step(game, 33u);
    OW_ASSERT_EQ_INT(ow_game_capture_frame(game, output, -1, 0, 0, &other), 0);
    OW_ASSERT(other.non_black_pct > 40.0f);
    OW_ASSERT(strcmp(a.sha256_hex, other.sha256_hex) != 0);
    OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Jug01", NULL, 1u), 0);
    for (i = 0; i < 3; i++) (void)ow_game_step(game, 33u);
    OW_ASSERT_EQ_INT(ow_game_capture_frame(game, output, -1, 0, 0, &b), 0);
    OW_ASSERT_STREQ(a.sha256_hex, b.sha256_hex);
}

/* Read the live software view after switching settings, and again across
 * a reload. The mission's own ranges and the camera override stay intact. */
static void test_software_settings(void)
{
    ow_sim *sim;
    const ow_mesh_frame *frame;
    if (!game) return;
    OW_ASSERT_EQ_INT(ow_game_set_detail_level(game, OW_DETAIL_MEDIUM), 0);
    OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Jug01", NULL, 1u), 0);
    sim = ow_game_sim(game);
    OW_ASSERT_EQ_INT(ow_game_step(game, 33u), 0);
    OW_ASSERT(ow_game_software_view(game, 0u, 0) != NULL);
    frame = &sim->picture.scene->frame;
    OW_ASSERT(frame->end == 825.0f && frame->fog == 1050.0f && frame->foggy);
    ow_game_set_fog_enabled(game, 0);
    OW_ASSERT_EQ_INT(ow_game_set_detail_level(game, OW_DETAIL_LOW), 0);
    OW_ASSERT_EQ_INT(ow_game_step(game, 33u), 0);
    OW_ASSERT(ow_game_software_view(game, 0u, 0) != NULL);
    OW_ASSERT(frame->end == 550.0f && frame->fog == 700.0f && !frame->foggy);
    ow_game_set_fog_enabled(game, 1);
    OW_ASSERT(ow_game_software_view(game, 0u, 0) != NULL);
    OW_ASSERT(frame->foggy);
    OW_ASSERT_EQ_INT(ow_game_set_detail_level(game, OW_DETAIL_HIGH), 0);
    OW_ASSERT_EQ_INT(ow_game_step(game, 33u), 0);
    OW_ASSERT(ow_game_software_view(game, 0u, 0) != NULL);
    OW_ASSERT(frame->end == 1100.0f && frame->fog == 1400.0f && frame->foggy);
    OW_ASSERT_EQ_U32(sim->mission.atmo_raw.clip_range, 1100u);
    OW_ASSERT_EQ_U32(sim->mission.atmo_raw.fog_range, 1400u);
}

/* A first person view with another pilot standing directly in front.
 * Keep the view still and compare the collected meshes and real pixels. */
static uint32_t pilot_meshes(const ow_scene *scene, const int32_t pos[3])
{
    uint32_t i, count = 0;
    for (i = 0; i < scene->mesh_count; i++) {
        int owner = scene->meshes[i].owner;
        if (owner >= 0 && !scene->owners[owner].shadow &&
            memcmp(scene->owners[owner].at, pos, sizeof scene->owners[owner].at) == 0) count++;
    }
    return count;
}

static void test_network_figures(void)
{
    static uint16_t empty[OW_SCENE_WIDTH * OW_SCENE_HEIGHT];
    ow_sim *sim;
    const uint16_t *pixels;
    uint32_t rng;
    int i;
    ow_sim_remote_player *rp;
    if (game == NULL) return;
    OW_ASSERT_EQ_INT(ow_game_load_mission(game, "rag2m", NULL, 1u), 0);
    sim = ow_game_sim(game);
    OW_ASSERT(sim->mission.multiplayer);
    OW_ASSERT_EQ_INT(ow_game_step(game, 33u), 0);
    sim->camera.view = OW_VIEW_FIRST;
    sim->camera.pos[2] += 500;
    memset(sim->player.combat.body.view, 0, sizeof sim->player.combat.body.view);
    sim->mp_client = 1u;
    rp = &sim->players[1];
    memset(rp, 0, sizeof *rp);
    memcpy(rp->pos, sim->camera.pos, sizeof rp->pos);
    rp->pos[1] += 420;
    rp->pos[2] -= 48;
    rp->max_hp = rp->hp = 100;
    rp->alive = rp->grounded = 1;
    rp->yaw_deg = 160.0f;
    ow_picture_step(sim);
    pixels = ow_game_software_view(game, 0u, 0);
    OW_ASSERT(pixels != NULL);
    memcpy(empty, pixels, sizeof empty);
    OW_ASSERT_EQ_U32(pilot_meshes(sim->picture.scene, rp->pos), 0u);
    rp->active = 1;
    for (i = 0; i < 10; i++) {
        rp->combat.suit_class = i / 2;
        rp->combat.gender = i & 1;
        ow_picture_step(sim);
        OW_ASSERT(pilot_meshes(sim->picture.scene, rp->pos) > 0u);
        rng = sim->rng_state;
        pixels = ow_game_software_view(game, 0u, 0);
        OW_ASSERT(pixels != NULL && memcmp(empty, pixels, sizeof empty) != 0);
        OW_ASSERT_EQ_U32(rng, sim->rng_state);
    }
    {
        /* Simultaneous poses in one model. A different slot can be the
         * local pilot. His old row must never become a second figure. */
        ow_sim_remote_player *second = &sim->players[2];
        int32_t old[3];
        const ow_pilot_picture *first = &sim->pilot_picture[1];
        const ow_pilot_picture *other = &sim->pilot_picture[2];
        *second = *rp;
        second->pos[0] += 120;
        second->combat.glider_active = 1;
        second->grounded = 0;
        rp->vel[1] = 60.0f;
        ow_picture_step(sim);
        OW_ASSERT(pilot_meshes(sim->picture.scene, rp->pos) > 0u);
        OW_ASSERT(pilot_meshes(sim->picture.scene, second->pos) > 0u);
        OW_ASSERT(first->suit && first->suit == other->suit);
        OW_ASSERT_EQ_INT(first->clip, 4);
        OW_ASSERT_EQ_INT(other->clip, 13);
        OW_ASSERT(memcmp(&first->pose, &other->pose, sizeof first->pose) != 0);
        memcpy(old, rp->pos, sizeof old);
        rp->pos[0] -= 120;
        second->alive = 0;
        ow_picture_step(sim);
        OW_ASSERT_EQ_U32(pilot_meshes(sim->picture.scene, old), 0u);
        OW_ASSERT_EQ_U32(pilot_meshes(sim->picture.scene, second->pos), 0u);
        OW_ASSERT(pilot_meshes(sim->picture.scene, rp->pos) > 0u);
        sim->local_player_slot = 1;
        sim->players[0].active = 0;
        ow_picture_step(sim);
        OW_ASSERT_EQ_U32(pilot_meshes(sim->picture.scene, rp->pos), 0u);
        sim->local_player_slot = 0;
        /* The host has already run the body controls. Take its actual
         * posture and clock even when the reported velocity differs. */
        sim->mp_client = 0;
        rp->combat.body = sim->player.combat.body;
        rp->combat.body.hidden = 0;
        rp->combat.body.posture = 9u;
        rp->combat.body.posture_rate = 8;
        rp->combat.body.posture_time = 12;
        memcpy(rp->combat.body.figure, rp->pos, sizeof rp->pos);
        rp->combat.body.ground_z = OW_COL_NO_GROUND_Z;
        ow_picture_step(sim);
        OW_ASSERT(pilot_meshes(sim->picture.scene, rp->pos) > 0u);
        OW_ASSERT_EQ_INT(first->clip, 9);
        OW_ASSERT_EQ_INT(first->time, 12);
        rp->combat.body.hidden = 1u;
        ow_picture_step(sim);
        OW_ASSERT_EQ_U32(pilot_meshes(sim->picture.scene, rp->pos), 0u);
        rp->combat.body.hidden = 0;
    }
    rp->active = 0;
    ow_picture_step(sim);
    OW_ASSERT_EQ_U32(pilot_meshes(sim->picture.scene, rp->pos), 0u);
    pixels = ow_game_software_view(game, 0u, 0);
    OW_ASSERT(pixels != NULL && memcmp(empty, pixels, sizeof empty) == 0);
}

static uint32_t queen_word(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Mission selector tables are one-based. Exercise both installed files
 * with a synthetic pose, including a model hidden on mission load. */
static void test_queen_models(void)
{
    static const char *const missions[] = {"ANUB05", "jug03"};
    static const int parts[] = {3, 6, 8};
    int i, j;
    if (game == NULL) return;
    for (i = 0; i < 2; i++) {
        const int type = i ? 1270 : 1170;
        const ow_dpc_scene *file;
        ow_anim_model *model;
        ow_hy_queens state = {0};
        ow_sim *sim;
        uint32_t u;
        OW_ASSERT_EQ_INT(ow_game_load_mission(game, missions[i], NULL, 1u), 0);
        (void)ow_game_step(game, 33u);
        sim = ow_game_sim(game);
        for (u = 0; u < sim->mission.unit_count && sim->mission.units[u].type_id != type; u++) {}
        OW_ASSERT(u < sim->mission.unit_count);
        file = sim->actor_model[u];
        OW_ASSERT(file != NULL);
        model = ow_picture_model(sim, file);
        OW_ASSERT(model != NULL && model->raw != NULL && model->raw != file->raw_data);
        for (j = 0; j < 3; j++) {
            const int part = parts[j];
            const uint32_t off = model->parts[part];
            uint8_t original[0x34];
            int32_t matrix[9];
            int k;
            OW_ASSERT(off != 0u && off < file->raw_size && file->raw_size - off >= sizeof original);
            memcpy(original, file->raw_data + off, sizeof original);
            OW_ASSERT_EQ_INT(original[0], 5);
            OW_ASSERT_EQ_INT(original[2] + 256 * original[3], type + part);
            state.turned |= (uint16_t)(1u << part);
            state.angles[part][0] = (int16_t)(100 * part);
            state.angles[part][2] = (int16_t)(-141 * part);
            state.sunk = -320;
            ow_anim_model_queen(model, &state);
            ow_anim_model_queen(model, &state);
            ow_col_angles_to_matrix(state.angles[part], matrix);
            for (k = 0; k < 9; k++)
                OW_ASSERT_EQ_U32(queen_word(model->raw + off + 4 + 4 * k), (uint32_t)matrix[k]);
            OW_ASSERT_EQ_U32(queen_word(model->raw + off + 0x30), part == 6 ? (uint32_t)-320 : 0u);
            OW_ASSERT(memcmp(original, file->raw_data + off, sizeof original) == 0);
        }
    }
}
#endif

int main(void)
{
    OW_RUN_TEST(test_detach);
    OW_RUN_TEST(test_pilot_clocks);
    OW_RUN_TEST(test_tile_restart);
    OW_RUN_TEST(test_texture_rows);
    OW_RUN_TEST(test_tile_origin);
    OW_RUN_TEST(test_panel_coverage);
    OW_RUN_TEST(test_pickup_view);
    OW_RUN_TEST(test_cockpit);
#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    OW_RUN_TEST(test_capture);
    OW_RUN_TEST(test_software_settings);
    OW_RUN_TEST(test_queen_models);
    OW_RUN_TEST(test_network_figures);
    if (game != NULL) {
        ow_game_destroy(game);
        (void)remove(output);
    }
#endif
    OW_TEST_FINISH("phase4_classic");
}

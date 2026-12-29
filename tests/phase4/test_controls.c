/* test_controls.c - what the keys, the mouse and a pad do, and how long a frame lasts
 *
 * With the game (OW_TEST_GAME_DIR) every key is looked up in the original's own table. */
#include "platform/ow_dik_map.h"
#include "platform/ow_rebind.h"
#include "standalone/ow_frame_timer.h"
#include "standalone/ow_game.h"
#include "standalone/ow_music.h"
#include "standalone/ow_shell.h"
#include "vfs/ow_asset_setup.h"

#if defined(OW_STANDALONE_HAVE_INPUT) && OW_STANDALONE_HAVE_INPUT
#include "platform/ow_input.h"
#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
#include "renderer/ow_renderer.h"
#include <SDL3/SDL.h>
#define WITH_A_WINDOW 1
#endif
#endif

#include "../phase3/ow_test.h"
#include "stage.h"

#include <math.h>
#include <stdlib.h>

/* A game without any files. It begins in the menus. */
static ow_game *made(int with_input)
{
    ow_game_config cfg;
    ow_game *game = NULL;
    ow_game_config_defaults(&cfg);
    cfg.offscreen     = 1;
    cfg.enable_audio  = 0;
    cfg.enable_input  = with_input;
    cfg.enable_shell  = 1;
    cfg.renderer_name = "none";
    if (ow_game_create(&cfg, &game) != 0) return NULL;
    ow_shell_set_screen(ow_game_shell(game), OW_SHELL_MAIN_MENU);
    return game;
}

static ow_game *bare(void) { return made(0); }

/* 0x47AB22: it waits until there are no more than 30 of them in a second, counted in whole ones. */
static void test_a_frame(void)
{
    ow_frame_timer t = {0};
    OW_ASSERT_EQ_INT(1000000u / OW_FRAME_US, 30);
    OW_ASSERT_EQ_INT(1000000u / (OW_FRAME_US - 1u), 31);
    ow_frame_begin(&t, 5000u);
    OW_ASSERT_EQ_INT(ow_frame_left(&t, 5000u), 32259);
    OW_ASSERT_EQ_INT(ow_frame_left(&t, 5000u + 32258u), 1);
    OW_ASSERT_EQ_INT(ow_frame_left(&t, 5000u + 32259u), 0);
    OW_ASSERT_EQ_INT(ow_frame_left(&t, 4000u), 32259); /* a clock that has gone back */
    OW_ASSERT_EQ_INT(ow_frame_end(&t, 45000u), 40000);
    /* The next one is as long from its own beginning on, but time goes on from the end of the last. */
    ow_frame_begin(&t, 46000u);
    OW_ASSERT_EQ_INT(ow_frame_left(&t, 50000u), 28259);
    OW_ASSERT_EQ_INT(ow_frame_end(&t, 79000u), 34000);
    OW_ASSERT_EQ_INT(ow_frame_end(&t, 9000000u), 200000);
    OW_ASSERT_EQ_INT(ow_frame_end(&t, 8000000u), 0);
}

/* The microseconds go to the mission as they are, and what goes by milliseconds loses none. */
static void test_the_time(void)
{
    ow_game *game = bare();
    ow_shell *menus;
    int i;
    OW_ASSERT(game != NULL);
    menus = ow_game_shell(game);
    for (i = 0; i < 100; i++) OW_ASSERT_EQ_INT(ow_game_step_us(game, 32259u), 0);
    ow_shell_push_chat(menus, "A", "b", 0);
    {
        ow_shell_chat_line line;
        OW_ASSERT_EQ_U32(ow_shell_get_chat(menus, &line, 1u), 1u);
        OW_ASSERT_EQ_INT(line.timestamp_ms, 3225);
    }
    OW_ASSERT_EQ_INT(ow_game_step(game, 33u), 0);
    OW_ASSERT_EQ_INT(ow_game_step(NULL, 33u), -1);
    ow_game_destroy(game);
}

static uint64_t acts_of(uint8_t key, int letters_aim)
{
    ow_sim_input in;
    memset(&in, 0, sizeof in);
    in.has_dik       = 1;
    in.dik_keys[key] = 0x80u;
    in.letters_aim   = letters_aim;
    return ow_sim_resolve_actions(&in);
}

static void test_keys(void)
{
    static const struct { uint8_t key; uint64_t acts, aims; } keys[] = {
        {OW_DIK_W, OW_SIM_ACT_FORWARD | OW_SIM_ACT_NOSE_DOWN, OW_SIM_ACT_AIM_UP},
        {OW_DIK_S, OW_SIM_ACT_BACK | OW_SIM_ACT_NOSE_UP, OW_SIM_ACT_AIM_DOWN},
        {OW_DIK_A, OW_SIM_ACT_STRAFE_LEFT | OW_SIM_ACT_BANK_LEFT, OW_SIM_ACT_AIM_LEFT},
        {OW_DIK_D, OW_SIM_ACT_STRAFE_RIGHT | OW_SIM_ACT_BANK_RIGHT, OW_SIM_ACT_AIM_RIGHT},
        {OW_DIK_UP, OW_SIM_ACT_FORWARD | OW_SIM_ACT_NOSE_DOWN, OW_SIM_ACT_FORWARD | OW_SIM_ACT_NOSE_DOWN},
        {OW_DIK_END, OW_SIM_ACT_STRAFE_LEFT | OW_SIM_ACT_ROLL_LEFT, OW_SIM_ACT_STRAFE_LEFT | OW_SIM_ACT_ROLL_LEFT},
        {OW_DIK_6, OW_SIM_ACT_WEAPON(5), OW_SIM_ACT_WEAPON(5)},
        {OW_DIK_EQUALS, OW_SIM_ACT_FIRE_WEAPON(5), OW_SIM_ACT_FIRE_WEAPON(5)},
        {OW_DIK_X, OW_SIM_ACT_REMOTE_DET, OW_SIM_ACT_REMOTE_DET},
        {OW_DIK_L, OW_SIM_ACT_LIGHT, OW_SIM_ACT_LIGHT},
        {OW_DIK_N, 0u, 0u}, {OW_DIK_ESCAPE, 0u, 0u}, {0u, 0u, 0u}
    };
    ow_sim_input in;
    size_t i;
    for (i = 0u; i < sizeof keys / sizeof keys[0]; i++) {
        OW_ASSERT(acts_of(keys[i].key, 0) == keys[i].acts);
        OW_ASSERT(acts_of(keys[i].key, 1) == keys[i].aims);
    }
    /* All that are down count, with what somebody else has asked for */
    memset(&in, 0, sizeof in);
    in.actions = OW_SIM_ACT_AIM_TOGGLE;
    in.has_dik = 1;
    in.dik_keys[OW_DIK_W] = in.dik_keys[OW_DIK_G] = 0x80u;
    in.dik_keys[OW_DIK_SPACE] = 0x7Fu; /* which is not down */
    OW_ASSERT(ow_sim_resolve_actions(&in) == (OW_SIM_STICK_UP | OW_SIM_ACT_GLIDER | OW_SIM_ACT_AIM_TOGGLE));
    in.has_dik = 0;
    OW_ASSERT(ow_sim_resolve_actions(&in) == OW_SIM_ACT_AIM_TOGGLE);
    OW_ASSERT(ow_sim_resolve_actions(NULL) == 0u);
}

/* 0x42B6E4: holding L does not retrigger it. No graphics card or
 * installed files required. */
static void test_lantern(void)
{
    static const uint8_t keys[] = {0u, 1u, 1u, 0u, 1u, 0u};
    static const int expected[] = {5, 0, 0, 0, 5, 5}; /* 11 intensity, stored in pairs */
    ow_game *game = bare();
    ow_sim *sim;
    stage *s = stage_new();
    size_t i;
    int lamp;
    OW_ASSERT(game != NULL && s != NULL);
    sim = ow_game_sim(game);
    small_mission(s->mis, 0, 0, 340);
    small_load(&s->level, &s->scene);
    s->mis->atmo_raw.lantern_range = 100u;
    s->mis->atmo_raw.lantern_intensity = 11u;
    OW_ASSERT_EQ_INT(ow_sim_load(sim, "stage", s->mis, &s->scene, NULL, 5u), 0);
    stage_free(s);
    ow_shell_set_screen(ow_game_shell(game), OW_SHELL_IN_GAME);
    lamp = sim->effects.lantern;
    OW_ASSERT(lamp >= 0);
    for (i = 0u; i < sizeof keys; i++) {
        ow_sim_input in;
        memset(&in, 0, sizeof in);
        in.has_dik = 1;
        in.dik_keys[OW_DIK_L] = keys[i] ? 0x80u : 0u;
        ow_game_set_input(game, &in);
        (void)ow_game_step_us(game, OW_FRAME_US);
        OW_ASSERT_EQ_INT(sim->effects.lantern_off, expected[i] == 0);
        OW_ASSERT_EQ_INT(sim->effects.lamps[lamp].level, expected[i]);
    }
    ow_game_destroy(game);
}

/* ---- the original's own table --------------------------------------------- */

/* Its number of each of our actions */
static uint64_t ours(int action)
{
    static const uint64_t FROM_22[] = {
        OW_SIM_ACT_FORWARD, OW_SIM_ACT_BACK, OW_SIM_ACT_TURN_LEFT, OW_SIM_ACT_TURN_RIGHT, OW_SIM_ACT_STRAFE_LEFT,
        OW_SIM_ACT_STRAFE_RIGHT, OW_SIM_ACT_NOSE_DOWN, OW_SIM_ACT_NOSE_UP, OW_SIM_ACT_BANK_LEFT, OW_SIM_ACT_BANK_RIGHT,
        OW_SIM_ACT_ROLL_LEFT, OW_SIM_ACT_ROLL_RIGHT, OW_SIM_ACT_JUMP, OW_SIM_ACT_CROUCH, OW_SIM_ACT_GLIDER,
        OW_SIM_ACT_FIRE_PRIMARY, OW_SIM_ACT_WEAP_NEXT, OW_SIM_ACT_WEAP_PREV};
    static const uint64_t FROM_40[] = {
        OW_SIM_ACT_LOCK, OW_SIM_ACT_UNLOCK, OW_SIM_ACT_AIM_UP, OW_SIM_ACT_AIM_DOWN, OW_SIM_ACT_AIM_LEFT,
        OW_SIM_ACT_AIM_RIGHT, OW_SIM_ACT_AIM_CENTER, OW_SIM_ACT_AIM_ONLY, OW_SIM_ACT_AIM_TOGGLE};
    if (action >= 0x22 && action < 0x34) return FROM_22[action - 0x22];
    if (action >= 0x34 && action < 0x3A) return OW_SIM_ACT_WEAPON(action - 0x34);
    if (action >= 0x3A && action < 0x40) return OW_SIM_ACT_FIRE_WEAPON(action - 0x3A);
    if (action >= 0x40 && action < 0x49) return FROM_40[action - 0x40];
    if (action == 0x56) return OW_SIM_ACT_LIGHT;
    return action == 0x5B ? OW_SIM_ACT_SQUAD_MENU : action == 0x61 ? OW_SIM_ACT_QUICK_TURN : 0u;
}

static uint32_t u32_at(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* That address of a Windows program, or NULL */
static const uint8_t *in_program(const uint8_t *file, size_t size, uint32_t address, size_t count)
{
    size_t at, i, sections;
    if (size < 0x40u || (at = u32_at(file + 0x3C)) > size || size - at < 0x100u) return NULL;
    address -= u32_at(file + at + 0x34);
    sections = file[at + 6u];
    at += 24u + file[at + 20u] + ((size_t)file[at + 21u] << 8);
    for (i = 0u; i < sections && at + 40u <= size; i++, at += 40u) {
        const uint32_t from = u32_at(file + at + 12u), length = u32_at(file + at + 16u), where = u32_at(file + at + 20u);
        if (address >= from && address - from < length && (size_t)where + (address - from) + count <= size)
            return file + where + (address - from);
    }
    return NULL;
}

static void test_the_originals_table(void)
{
    enum { ROWS = 74, ROW = 5 }; /* the action, a key, what the mouse does, a stick, and another key */
    const char *dir = getenv("OW_TEST_GAME_DIR");
    uint64_t by_key[256] = {0}, by_mouse[8] = {0};
    const uint8_t *rows;
    uint8_t *file;
    char path[1024];
    long size;
    FILE *f;
    int i, known = 0;
    if (dir == NULL || dir[0] == '\0') {
        printf("SKIP the original's table (OW_TEST_GAME_DIR unset)\n");
        return;
    }
    snprintf(path, sizeof path, "%s/outwars.exe", dir);
    f = fopen(path, "rb");
    OW_ASSERT(f != NULL);
    OW_ASSERT(fseek(f, 0, SEEK_END) == 0 && (size = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0);
    file = malloc((size_t)size);
    OW_ASSERT(file != NULL && fread(file, 1u, (size_t)size, f) == (size_t)size);
    fclose(f);
    rows = in_program(file, (size_t)size, 0x527CACu, ROWS * ROW);
    OW_ASSERT(rows != NULL && rows[0] != 0u);
    for (i = 0; i < ROWS; i++) {
        const uint8_t *r = rows + i * ROW;
        const uint64_t acts = ours(r[0]);
        known += acts != 0u;
        by_key[r[1]] |= acts;
        by_key[r[4]] |= acts;
        OW_ASSERT(r[2] < 8u);
        by_mouse[r[2]] |= acts;
    }
    free(file);
    OW_ASSERT_EQ_INT(known, 42);
    for (i = 1; i < 256; i++)
        if (i != OW_DIK_X) OW_ASSERT(acts_of((uint8_t)i, 1) == by_key[i]);
    OW_ASSERT(by_key[OW_DIK_X] == 0u); /* where ours is */
    /* To the right, to the left, towards him and away from him, and the three buttons */
    OW_ASSERT(by_mouse[1] == (OW_SIM_ACT_TURN_RIGHT | OW_SIM_ACT_BANK_RIGHT | OW_SIM_ACT_AIM_RIGHT));
    OW_ASSERT(by_mouse[2] == (OW_SIM_ACT_TURN_LEFT | OW_SIM_ACT_BANK_LEFT | OW_SIM_ACT_AIM_LEFT));
    OW_ASSERT(by_mouse[3] == (OW_SIM_ACT_NOSE_UP | OW_SIM_ACT_AIM_DOWN));
    OW_ASSERT(by_mouse[4] == (OW_SIM_ACT_NOSE_DOWN | OW_SIM_ACT_AIM_UP));
    {
        ow_game *game = bare();
        OW_ASSERT(game != NULL);
        ow_shell_set_screen(ow_game_shell(game), OW_SHELL_IN_GAME);
        for (i = 0; i < 3; i++) {
            ow_sim_input in;
            memset(&in, 0, sizeof in);
            ow_game_press_mouse(game, 1u << i, 0, &in);
            OW_ASSERT(in.actions == by_mouse[5 + i]);
        }
        ow_game_destroy(game);
    }
}

/* ---- the mouse ------------------------------------------------------------ */

static void moves(ow_game *game, float right, float down, int32_t dx, int32_t dy)
{
    ow_sim_input in;
    memset(&in, 0, sizeof in);
    in.mouse_dx = 100; /* somebody else has moved him too */
    ow_game_move_mouse(game, right, down, &in);
    OW_ASSERT_EQ_INT(in.mouse_dx, 100 + dx);
    OW_ASSERT_EQ_INT(in.mouse_dy, dy);
    OW_ASSERT(in.actions == 0u);
}

static void test_the_mouse_moves(void)
{
    ow_game_controls c = {5, 5, 0}, got;
    ow_game *game = bare();
    OW_ASSERT(game != NULL);
    ow_game_get_controls(game, &got);
    OW_ASSERT(got.mouse_x == 5 && got.mouse_y == 5 && got.letters_aim == 0);
    /* As it is at first, each count is one */
    moves(game, 7.0f, -4.0f, 7, -4);
    moves(game, -300.0f, 1.0f, -300, 1);
    /* A single one to a side would do nothing, so it waits */
    moves(game, 1.0f, -1.0f, 0, -1);
    moves(game, 0.0f, 0.0f, 0, 0);
    moves(game, 1.0f, 0.0f, 2, 0);
    moves(game, -1.0f, 0.0f, 0, 0);
    moves(game, 1.0f, 0.0f, 0, 0);
    moves(game, 1.0f, 0.0f, 0, 0);
    moves(game, 2.0f, 0.0f, 3, 0);
    /* With his wings out the same goes for his nose */
    ow_game_sim(game)->player.combat.glider_active = 1;
    moves(game, 0.0f, 1.0f, 0, 0);
    moves(game, 0.0f, 1.0f, 0, 2);
    ow_game_sim(game)->player.combat.glider_active = 0;
    /* Twice as fast sideways, and a fifth of it up and down */
    c.mouse_x = 10;
    c.mouse_y = 1;
    ow_game_set_controls(game, &c);
    moves(game, 3.0f, 4.0f, 6, 0);
    moves(game, 3.0f, 4.0f, 6, 1);
    moves(game, 0.0f, 2.0f, 0, 1);
    moves(game, 0.0f, -7.0f, 0, -1);
    moves(game, 0.0f, -3.0f, 0, -1);
    /* No number is none, and spoils nothing that comes */
    moves(game, NAN, INFINITY, 0, 0);
    moves(game, 1.0e30f, -1.0e30f, 0, 0);
    moves(game, 2.0f, 5.0f, 4, 1);
    /* and there are only ten speeds */
    c.mouse_x = 0;
    c.mouse_y = 11;
    c.letters_aim = 7;
    ow_game_set_controls(game, &c);
    ow_game_get_controls(game, &got);
    OW_ASSERT(got.mouse_x == 1 && got.mouse_y == 10 && got.letters_aim == 1);
    ow_game_destroy(game);
    ow_game_get_controls(NULL, &got);
    OW_ASSERT(got.mouse_x == 5 && got.mouse_y == 5 && got.letters_aim == 0);
}

static uint64_t presses(ow_game *game, uint32_t buttons, int32_t wheel)
{
    ow_sim_input in;
    memset(&in, 0, sizeof in);
    ow_game_press_mouse(game, buttons, wheel, &in);
    return in.actions;
}

static void test_the_buttons(void)
{
    ow_game *game = bare();
    ow_shell *menus;
    int i;
    OW_ASSERT(game != NULL);
    menus = ow_game_shell(game);
    /* One that he has pressed in a menu does nothing until he lets it go. */
    OW_ASSERT(presses(game, 1u, 0) == 0u);
    ow_shell_set_screen(menus, OW_SHELL_IN_GAME);
    OW_ASSERT(presses(game, 1u, 0) == 0u);
    OW_ASSERT(presses(game, 3u, 0) == OW_SIM_ACT_JUMP);
    OW_ASSERT(presses(game, 1u, 0) == 0u);
    OW_ASSERT(presses(game, 0u, 0) == 0u);
    OW_ASSERT(presses(game, 1u, 0) == OW_SIM_ACT_FIRE_PRIMARY);
    OW_ASSERT(presses(game, 7u, 0) == (OW_SIM_ACT_FIRE_PRIMARY | OW_SIM_ACT_JUMP | OW_SIM_ACT_WEAP_NEXT));
    OW_ASSERT(presses(game, 0x18u, 0) == 0u); /* the original knows three of them */
    /* Each notch is a key that is pressed and let go again. */
    for (i = 0; i < 8; i++)
        OW_ASSERT(presses(game, 0u, i == 0 ? -3 : 0) == (i == 0 || i == 2 || i == 4 ? OW_SIM_ACT_WEAP_NEXT : 0u));
    for (i = 0; i < 6; i++)
        OW_ASSERT(presses(game, 0u, i < 2 ? 1 : 0) == (i == 0 || i == 2 ? OW_SIM_ACT_WEAP_PREV : 0u));
    for (i = 0; i < 40; i++) /* and nobody waits for a hundred of them */
        OW_ASSERT(presses(game, 0u, i == 0 ? 100 : 0) == (i < 12 && i % 2 == 0 ? OW_SIM_ACT_WEAP_PREV : 0u));
    /* Those that he has turned it by in a menu are not for the mission. */
    ow_shell_set_screen(menus, OW_SHELL_PAUSE);
    OW_ASSERT(presses(game, 0u, -2) == 0u);
    ow_shell_set_screen(menus, OW_SHELL_IN_GAME);
    OW_ASSERT(presses(game, 0u, 0) == 0u);
    ow_game_destroy(game);
}

/* ---- a pad ---------------------------------------------------------------- */

static uint64_t pad_does(ow_game *game, const ow_p3_gamepad_state *pad, int32_t dx, int32_t dy)
{
    ow_sim_input in;
    memset(&in, 0, sizeof in);
    ow_game_read_gamepad(game, pad, &in);
    return in.mouse_dx == dx && in.mouse_dy == dy ? in.actions : ~(uint64_t)0;
}

static void test_a_pad(void)
{
    /* the left stick: to the right, to the left, down and up */
    static const uint64_t STICK[4] = {OW_SIM_STICK_RIGHT, OW_SIM_STICK_LEFT, OW_SIM_STICK_DOWN, OW_SIM_STICK_UP};
    static const int32_t LOOK[4][2] = {{24, 0}, {-24, 0}, {0, 24}, {0, -24}};
    ow_game *game = bare();
    ow_p3_gamepad_state pad;
    int i;
    OW_ASSERT(game != NULL);
    ow_shell_set_screen(ow_game_shell(game), OW_SHELL_IN_GAME);
    memset(&pad, 0, sizeof pad);
    pad.half_axes[3] = 255u;
    OW_ASSERT(pad_does(game, &pad, 0, 0) == 0u); /* there is none */
    pad.half_axes[3] = 0u;
    pad.connected    = 1u;
    OW_ASSERT(pad_does(game, &pad, 0, 0) == 0u);
    for (i = 0; i < 4; i++) {
        pad.half_axes[i] = 255u;
        OW_ASSERT(pad_does(game, &pad, 0, 0) == STICK[i]);
        pad.half_axes[i] = 90u; /* not far enough */
        OW_ASSERT(pad_does(game, &pad, 0, 0) == 0u);
        pad.half_axes[i]     = 0u;
        pad.half_axes[4 + i] = 255u; /* the right one looks around */
        OW_ASSERT(pad_does(game, &pad, LOOK[i][0], LOOK[i][1]) == 0u);
        pad.half_axes[4 + i] = 0u;
    }
    pad.half_axes[0] = pad.half_axes[3] = 200u;
    pad.buttons = 1u << OW_PAD_BTN_SOUTH | 1u << OW_PAD_BTN_RT_DIGITAL | 1u << OW_PAD_BTN_RB;
    OW_ASSERT(pad_does(game, &pad, 0, 0) == (OW_SIM_STICK_RIGHT | OW_SIM_STICK_UP | OW_SIM_ACT_JUMP |
                                             OW_SIM_ACT_FIRE_PRIMARY | OW_SIM_ACT_WEAP_NEXT));
#if defined(OW_STANDALONE_HAVE_INPUT) && OW_STANDALONE_HAVE_INPUT
    { /* SDL's sticks go down with a positive number */
        ow_gamepad_raw raw;
        memset(&raw, 0, sizeof raw);
        raw.connected = 1;
        raw.left_y    = -32768;
        raw.right_x   = 32767;
        ow_input_eval_gamepad_raw(&raw, NULL, &pad);
        OW_ASSERT(pad_does(game, &pad, 24, 0) == OW_SIM_STICK_UP);
    }
#endif
    ow_game_destroy(game);
}

/* ---- the menu's page ------------------------------------------------------ */

static void press_key(ow_game *game, uint8_t key)
{
    ow_shell_event ev;
    memset(&ev, 0, sizeof ev);
    ev.type     = OW_SHELL_EVT_KEY_DOWN;
    ev.dik_code = key;
    (void)ow_shell_handle_event(ow_game_shell(game), game, &ev);
}

/* What the game has and what is kept for the next time */
static int both_are(ow_game *game, int32_t x, int32_t y, int letters_aim)
{
    ow_game_controls c;
    ow_asset_config kept;
    ow_game_get_controls(game, &c);
    return c.mouse_x == x && c.mouse_y == y && c.letters_aim == letters_aim &&
           ow_asset_config_load(&kept) == OW_ASSET_OK && kept.mouse_x == x && kept.mouse_y == y &&
           kept.letters_aim == letters_aim && kept.update_check_enabled == 0;
}

static void test_the_page(void)
{
    const char *folder = getenv("OW_CONFIG_DIR"); /* where they are kept */
    ow_game *game = bare();
    ow_shell *menus;
    ow_asset_config kept;
    ow_sim_input in;
    int i;
    OW_ASSERT(game != NULL);
    menus = ow_game_shell(game);
    ow_asset_config_defaults(&kept);
    OW_ASSERT(kept.mouse_x == 5 && kept.mouse_y == 5 && kept.letters_aim == 0);
    kept.update_check_enabled = 0; /* what else is kept there stays */
    OW_ASSERT_EQ_INT(ow_asset_config_save(&kept), OW_ASSET_OK);

    /* From the main menu to the options, and there up to the last but one */
    press_key(game, OW_DIK_5);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(menus), (int)OW_SHELL_OPTIONS);
    press_key(game, OW_DIK_UP);
    press_key(game, OW_DIK_UP);
    press_key(game, OW_DIK_RETURN);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(menus), (int)OW_SHELL_CONTROLS);
    OW_ASSERT_EQ_INT(ow_shell_music(menus), OW_MUSIC_MENU);

    press_key(game, OW_DIK_RIGHT);
    OW_ASSERT(both_are(game, 6, 5, 0));
    for (i = 0; i < 5; i++) press_key(game, OW_DIK_LEFT);
    OW_ASSERT(both_are(game, 1, 5, 0));
    press_key(game, OW_DIK_LEFT); /* and on to the other end */
    OW_ASSERT(both_are(game, 10, 5, 0));
    press_key(game, OW_DIK_RETURN);
    OW_ASSERT(both_are(game, 1, 5, 0));
    press_key(game, OW_DIK_DOWN);
    press_key(game, OW_DIK_LEFT);
    OW_ASSERT(both_are(game, 1, 4, 0));
    press_key(game, OW_DIK_DOWN);
    press_key(game, OW_DIK_LEFT);
    OW_ASSERT(both_are(game, 1, 4, 1));
    memset(&in, 0, sizeof in); /* which every input takes along */
    ow_game_set_input(game, &in);
    OW_ASSERT_EQ_INT(ow_game_sim(game)->input.letters_aim, 1);
    press_key(game, OW_DIK_RIGHT);
    OW_ASSERT(both_are(game, 1, 4, 0));
    ow_game_set_input(game, &in);
    OW_ASSERT_EQ_INT(ow_game_sim(game)->input.letters_aim, 0);
    press_key(game, OW_DIK_DOWN);
    press_key(game, OW_DIK_RIGHT);
    OW_ASSERT_EQ_INT(ow_game_get_hud_style(game), 1);
    press_key(game, OW_DIK_LEFT);
    OW_ASSERT_EQ_INT(ow_game_get_hud_style(game), 0);
    OW_ASSERT(both_are(game, 1, 4, 0));

    /* Back by its last line, or by Escape, each time by one page */
    press_key(game, OW_DIK_DOWN);
    press_key(game, OW_DIK_RETURN);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(menus), (int)OW_SHELL_OPTIONS);
    ow_shell_set_screen(menus, OW_SHELL_CONTROLS);
    press_key(game, OW_DIK_ESCAPE);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(menus), (int)OW_SHELL_OPTIONS);
    press_key(game, OW_DIK_ESCAPE);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(menus), (int)OW_SHELL_MAIN_MENU);
    press_key(game, OW_DIK_5);
    press_key(game, OW_DIK_UP);
    press_key(game, OW_DIK_RETURN);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(menus), (int)OW_SHELL_MAIN_MENU);

    /* From the pause menu the mission's music does not end. */
    ow_shell_set_screen(menus, OW_SHELL_PAUSE);
    press_key(game, OW_DIK_3);
    ow_shell_set_screen(menus, OW_SHELL_CONTROLS);
    OW_ASSERT_EQ_INT(ow_shell_music(menus), OW_MUSIC_NOT_YET);

    /* Who types another folder for the game keeps all this. */
    if (folder != NULL && folder[0] != '\0') {
        ow_shell_event ev;
        const char *p;
        ow_shell_set_screen(menus, OW_SHELL_FIRST_RUN_ASSETS);
        press_key(game, OW_DIK_4);
        memset(&ev, 0, sizeof ev);
        ev.type = OW_SHELL_EVT_TEXT_INPUT;
        for (p = folder; *p != '\0'; p++) {
            ev.ch = *p;
            (void)ow_shell_handle_event(menus, game, &ev);
        }
        press_key(game, OW_DIK_RETURN);
        OW_ASSERT_EQ_INT((int)ow_shell_get_screen(menus), (int)OW_SHELL_MAIN_MENU);
        OW_ASSERT(both_are(game, 1, 4, 0));
        OW_ASSERT_EQ_INT(ow_asset_config_load(&kept), OW_ASSET_OK);
        OW_ASSERT_STREQ(kept.game_dir, folder);
        OW_ASSERT_STREQ(kept.game_iso, "");
    }
    ow_game_destroy(game);
}

/* The scores have the original's key. Tab, which they had, is there to aim. */
static void test_the_scores(void)
{
    ow_game *game = bare();
    uint8_t keys[256];
    char state[4096];
    OW_ASSERT(game != NULL);
    ow_shell_set_screen(ow_game_shell(game), OW_SHELL_IN_GAME);
    memset(keys, 0, sizeof keys);
    keys[OW_DIK_TAB] = 0x80u;
    ow_game_read_keys(game, keys);
    OW_ASSERT_EQ_INT(keys[OW_DIK_TAB], 0x80);
    OW_ASSERT(ow_shell_serialize_state_json(ow_game_shell(game), state, sizeof state) > 0);
    OW_ASSERT(strstr(state, "\"scoreboard_open\":false") != NULL);
    keys[OW_DIK_N] = 0x80u;
    ow_game_read_keys(game, keys);
    OW_ASSERT(ow_shell_serialize_state_json(ow_game_shell(game), state, sizeof state) > 0);
    OW_ASSERT(strstr(state, "\"scoreboard_open\":true") != NULL);
    ow_game_destroy(game);
}

/* ---- with a window -------------------------------------------------------- */

#ifdef WITH_A_WINDOW
enum { WINDOW_W = 900, WINDOW_H = 600, PAGE_W = 640, PAGE_H = 480 };

/* The pointer at that place of the menu's picture, which is in the middle of the window */
static void point_at(SDL_Window *win, int x, int y)
{
    SDL_WarpMouseInWindow(win, (float)(x + (WINDOW_W - PAGE_W) / 2), (float)(y + (WINDOW_H - PAGE_H) / 2));
}

static void push_button(Uint8 button, int down)
{
    SDL_Event ev;
    SDL_zero(ev);
    ev.type          = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    ev.button.button = button;
    ev.button.down   = down != 0;
    OW_ASSERT(SDL_PushEvent(&ev));
}

static void push_wheel(float notches)
{
    SDL_Event ev;
    SDL_zero(ev);
    ev.type    = SDL_EVENT_MOUSE_WHEEL;
    ev.wheel.y = notches;
    OW_ASSERT(SDL_PushEvent(&ev));
}

static void push_move(float right, float down)
{
    SDL_Event ev;
    SDL_zero(ev);
    ev.type        = SDL_EVENT_MOUSE_MOTION;
    ev.motion.xrel = right;
    ev.motion.yrel = down;
    OW_ASSERT(SDL_PushEvent(&ev));
}

static void push_scancode(SDL_Scancode code, int down)
{
    SDL_Event ev;
    SDL_zero(ev);
    ev.type         = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    ev.key.scancode = code;
    ev.key.down     = down != 0;
    OW_ASSERT(SDL_PushEvent(&ev));
}

static int chosen_line(ow_game *game)
{
    char state[4096];
    const char *p;
    if (ow_shell_serialize_state_json(ow_game_shell(game), state, sizeof state) <= 0) return -1;
    p = strstr(state, "\"selected_item\":");
    return p != NULL ? atoi(p + 16) : -1;
}

static void frame(ow_game *game) { OW_ASSERT_EQ_INT(ow_game_step_us(game, OW_FRAME_US), 0); }

/* Sample the button fills beside the text in the image sent to the renderer.
 * This checks the visible highlight independently of the hit rectangles. */
typedef struct controls_picture {
    int w, h;
    uint16_t fill[5];
} controls_picture;

static void see_controls(ow_renderer *r, const uint16_t *pixels, int32_t w, int32_t h,
                         int32_t pitch, int32_t transparent)
{
    controls_picture *picture = (controls_picture *)r->impl;
    (void)transparent;
    OW_ASSERT(pixels && w >= 640 && h >= 480 && pitch == w * 2);
    picture->w = w;
    picture->h = h;
    for (int i = 0; i < 5; ++i) {
        int y = (h - 440) / 2 + 44 + 14 + 34 * i;
        picture->fill[i] = pixels[y * w + w / 2 + 250];
    }
}

static void enhanced_controls(SDL_Window *win, ow_game *game)
{
    static const ow_renderer_vtbl watch = {.backend_name = "none", .upload_2d_rgb565 = see_controls};
    /* Output size, drawn menu size, centre and spacing of rows in output pixels. */
    static const int sizes[][6] = {
        { 640,  480, 640, 480,  78, 34},
        {1280,  720, 853, 480, 117, 51},
        {1920, 1080, 960, 540, 216, 68}
    };
    controls_picture picture = {0};
    ow_renderer observer = {&watch, &picture};
    ow_shell *menus = ow_game_shell(game);
    for (size_t n = 0; n < sizeof sizes / sizeof sizes[0]; ++n) {
        const int *p = sizes[n];
        OW_ASSERT_EQ_INT(ow_game_set_visual_mode(game, OW_VMODE_ENHANCED, p[0], p[1]), 0);
        OW_ASSERT_EQ_INT(ow_shell_render(menus, game, &observer, p[0], p[1]), 1);
        OW_ASSERT_EQ_INT(picture.w, p[2]);
        OW_ASSERT_EQ_INT(picture.h, p[3]);
        for (int i = 4; i >= 0; --i) {
            float y = (float)((p[4] + p[5] * i) * WINDOW_H) / (float)p[1];
            SDL_WarpMouseInWindow(win, WINDOW_W / 2.0f, y);
            frame(game);
            OW_ASSERT_EQ_INT(chosen_line(game), i);
            OW_ASSERT_EQ_INT(ow_shell_render(menus, game, &observer, p[0], p[1]), 1);
            for (int j = 0; j < 5; ++j) {
                OW_ASSERT_EQ_INT(picture.fill[i] == picture.fill[j], i == j);
            }
            if (i == 2) {
                for (int toggle = 1; toggle >= 0; --toggle) {
                    push_button(SDL_BUTTON_LEFT, 1);
                    frame(game);
                    OW_ASSERT(both_are(game, 4, 6, toggle));
                    push_button(SDL_BUTTON_LEFT, 0);
                    frame(game);
                    OW_ASSERT(both_are(game, 4, 6, toggle));
                }
            }
        }
    }
}

/* The mouse in the menus, by SDL's events and the place of the pointer */
static void in_the_menus(SDL_Window *win, ow_game *game)
{
    static const ow_renderer_vtbl NO_CARD = {.backend_name = "none"}; /* a page has its lines without one */
    ow_renderer nowhere = {&NO_CARD, NULL};
    ow_shell *menus     = ow_game_shell(game);
    int k;
    /* The page of the controls. Its lines are 34 apart, and the middle of the first is at 78. */
    ow_shell_set_screen(menus, OW_SHELL_CONTROLS);
    OW_ASSERT_EQ_INT(ow_shell_render(menus, game, &nowhere, PAGE_W, PAGE_H), 1);
    for (k = 3; k >= 0; k--) {
        point_at(win, 400, 78 + 34 * k);
        frame(game);
        OW_ASSERT_EQ_INT(chosen_line(game), k);
    }
    /* A click does it once, however long the button is held, */
    point_at(win, 400, 78 + 34);
    push_button(SDL_BUTTON_LEFT, 1);
    for (k = 0; k < 3; k++) frame(game);
    OW_ASSERT(both_are(game, 5, 6, 0));
    push_button(SDL_BUTTON_LEFT, 0);
    frame(game);
    OW_ASSERT(both_are(game, 5, 6, 0));
    /* and also when it is over within a frame. At the left end is an arrow back. */
    point_at(win, 60, 78);
    push_button(SDL_BUTTON_LEFT, 1);
    push_button(SDL_BUTTON_LEFT, 0);
    for (k = 0; k < 3; k++) frame(game);
    OW_ASSERT(both_are(game, 4, 6, 0));
    push_button(SDL_BUTTON_RIGHT, 1);
    frame(game);
    push_button(SDL_BUTTON_RIGHT, 0);
    frame(game);
    OW_ASSERT(both_are(game, 4, 6, 0));
    /* The keys and the wheel choose as well, and a pointer that rests does not take it back. */
    press_key(game, OW_DIK_DOWN);
    frame(game);
    OW_ASSERT_EQ_INT(chosen_line(game), 1);
    push_wheel(-1.0f);
    frame(game);
    OW_ASSERT_EQ_INT(chosen_line(game), 2);
    push_wheel(1.0f);
    frame(game);
    frame(game);
    OW_ASSERT_EQ_INT(chosen_line(game), 1);
    /* Beside the picture there is nothing. */
    point_at(win, -100, 78);
    push_button(SDL_BUTTON_LEFT, 1);
    push_button(SDL_BUTTON_LEFT, 0);
    frame(game);
    OW_ASSERT_EQ_INT(chosen_line(game), 1);
    OW_ASSERT(both_are(game, 4, 6, 0));
    enhanced_controls(win, game);
    OW_ASSERT_EQ_INT(ow_game_set_visual_mode(game, OW_VMODE_CLASSIC_D3D, PAGE_W, PAGE_H), 0);
}

static void push_text(const char *text)
{
    SDL_Event ev;
    SDL_zero(ev);
    ev.type      = SDL_EVENT_TEXT_INPUT;
    ev.text.text = text;
    OW_ASSERT(SDL_PushEvent(&ev));
}

/* He talks. What he writes comes in his own layout and with large letters, but only while the chat is open. */
static void in_the_chat(SDL_Window *win, ow_game *game)
{
    ow_shell_chat_line said[2];
    SDL_Event ev;
    int k;
    OW_ASSERT(!SDL_TextInputActive(win));
    push_text("not yet");
    push_scancode(SDL_SCANCODE_T, 1);
    push_scancode(SDL_SCANCODE_T, 0);
    frame(game);
    OW_ASSERT(SDL_TextInputActive(win));
    push_text("W\xC3\xA4hre Z: /xx");
    push_scancode(SDL_SCANCODE_W, 1);
    frame(game);
    OW_ASSERT_EQ_INT(ow_game_sim(game)->input.dik_keys[OW_DIK_W], 0);
    push_scancode(SDL_SCANCODE_W, 0);
    push_scancode(SDL_SCANCODE_BACKSPACE, 1); /* the first one is a key, and held down there are more of them */
    SDL_zero(ev);
    ev.type         = SDL_EVENT_KEY_DOWN;
    ev.key.scancode = SDL_SCANCODE_BACKSPACE;
    ev.key.down     = true;
    ev.key.repeat   = true;
    OW_ASSERT(SDL_PushEvent(&ev));
    frame(game);
    push_scancode(SDL_SCANCODE_BACKSPACE, 0);
    push_text("7");
    push_scancode(SDL_SCANCODE_RETURN, 1);
    push_scancode(SDL_SCANCODE_RETURN, 0);
    frame(game);
    OW_ASSERT(!SDL_TextInputActive(win));
    OW_ASSERT_EQ_U32(ow_shell_get_chat(ow_game_shell(game), said, 2u), 1u);
    OW_ASSERT_STREQ(said[0].text, "Whre Z: /7");
    push_text("too late");
    for (k = 0; k < 2; k++) frame(game);
    OW_ASSERT_EQ_U32(ow_shell_get_chat(ow_game_shell(game), said, 2u), 1u);
}

/* and in a mission, with the keys and a pad */
static void in_a_mission(SDL_Window *win, ow_game *game)
{
    static const ow_renderer_vtbl NO_CARD = {.backend_name = "none"};
    ow_renderer nowhere   = {&NO_CARD, NULL};
    ow_shell *menus       = ow_game_shell(game);
    ow_sim *sim           = ow_game_sim(game);
    const int16_t *angles = sim->player.combat.body.angles;
    stage *s              = stage_new();
    SDL_VirtualJoystickDesc desc;
    SDL_JoystickID pad;
    SDL_Joystick *stick;
    int k, before;
    small_mission(s->mis, 0, 0, 340);
    small_load(&s->level, &s->scene);
    OW_ASSERT(!SDL_GetWindowRelativeMouseMode(win));
    OW_ASSERT_EQ_INT(ow_sim_load(sim, "stage", s->mis, &s->scene, NULL, 5u), 0);
    stage_free(s);
    frame(game);
    OW_ASSERT(!SDL_GetWindowRelativeMouseMode(win)); /* the menu is still there */

    /* What it has gone before is not for the mission. Then the window keeps it, and it turns him. */
    ow_shell_set_screen(menus, OW_SHELL_IN_GAME);
    before = angles[2];
    push_move(300.0f, 0.0f);
    push_scancode(SDL_SCANCODE_G, 1);
    push_scancode(SDL_SCANCODE_G, 0);
    ow_shell_set_screen(menus, OW_SHELL_PAUSE);
    frame(game);
    ow_shell_set_screen(menus, OW_SHELL_IN_GAME);
    frame(game);
    OW_ASSERT(SDL_GetWindowRelativeMouseMode(win));
    OW_ASSERT_EQ_INT(angles[2], before);
    push_move(30.0f, 0.0f);
    push_move(20.0f, 0.0f);
    frame(game);
    OW_ASSERT_EQ_INT(angles[2] - before, 2 * 50 * 4 / 5); /* 4 is what the page has left */
    before = angles[2];
    frame(game);
    OW_ASSERT_EQ_INT(angles[2], before);

    push_scancode(SDL_SCANCODE_W, 1);
    push_button(SDL_BUTTON_RIGHT, 1);
    for (k = 0; k < 2; k++) {
        frame(game);
        OW_ASSERT_EQ_INT(sim->input.has_dik, 1);
        OW_ASSERT_EQ_INT(sim->input.dik_keys[OW_DIK_W], 0x80);
        OW_ASSERT(sim->input.actions == OW_SIM_ACT_JUMP);
    }
    push_scancode(SDL_SCANCODE_W, 0);
    push_button(SDL_BUTTON_RIGHT, 0);
    push_wheel(1.0f);
    frame(game);
    OW_ASSERT_EQ_INT(sim->input.dik_keys[OW_DIK_W], 0);
    OW_ASSERT(sim->input.actions == OW_SIM_ACT_WEAP_PREV);
    frame(game);
    OW_ASSERT(sim->input.actions == 0u);

    /* The menu over it lets the pointer go, and the click that ends the menu is no shot. */
    push_scancode(SDL_SCANCODE_ESCAPE, 1);
    push_scancode(SDL_SCANCODE_ESCAPE, 0);
    frame(game);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(menus), (int)OW_SHELL_PAUSE);
    OW_ASSERT(!SDL_GetWindowRelativeMouseMode(win));
    OW_ASSERT_EQ_INT(ow_shell_render(menus, game, &nowhere, PAGE_W, PAGE_H), 1);
    press_key(game, OW_DIK_DOWN);
    for (k = 0; k < PAGE_H && chosen_line(game) != 0; k += 4) { /* where its first line is */
        point_at(win, PAGE_W / 2, k);
        frame(game);
    }
    push_button(SDL_BUTTON_LEFT, 1);
    frame(game);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(menus), (int)OW_SHELL_IN_GAME);
    frame(game);
    OW_ASSERT(sim->input.actions == 0u);
    push_button(SDL_BUTTON_LEFT, 0);
    frame(game);
    push_button(SDL_BUTTON_LEFT, 1);
    frame(game);
    OW_ASSERT(sim->input.actions == OW_SIM_ACT_FIRE_PRIMARY);
    push_button(SDL_BUTTON_LEFT, 0);
    frame(game);
    in_the_chat(win, game);

    /* A pad that is plugged in then */
    SDL_INIT_INTERFACE(&desc);
    desc.type     = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes    = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    pad           = SDL_AttachVirtualJoystick(&desc);
    OW_ASSERT(pad != 0u);
    stick = SDL_OpenJoystick(pad);
    OW_ASSERT(stick != NULL);
    frame(game);
    before = angles[2];
    OW_ASSERT(SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_RIGHTX, 32767));
    OW_ASSERT(SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFTY, -32768));
    frame(game);
    frame(game);
    OW_ASSERT_EQ_INT(angles[2] - before, 2 * (2 * 19)); /* 24 * 4 / 5 each time, and a rest */
    OW_ASSERT(sim->input.actions == OW_SIM_STICK_UP);
    SDL_CloseJoystick(stick);
    OW_ASSERT(SDL_DetachVirtualJoystick(pad));
    frame(game);
}

static void test_a_window(void)
{
    ow_asset_config kept;
    SDL_Window *win;
    ow_game *game;
    SDL_Event ev;
    ow_asset_config_defaults(&kept);
    kept.update_check_enabled = 0;
    OW_ASSERT_EQ_INT(ow_asset_config_save(&kept), OW_ASSET_OK);
    OW_ASSERT(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE));
    OW_ASSERT(SDL_InitSubSystem(SDL_INIT_VIDEO));
    win = SDL_CreateWindow("", WINDOW_W, WINDOW_H, 0);
    OW_ASSERT(win != NULL);
    game = made(1);
    OW_ASSERT(game != NULL);
    in_the_menus(win, game);
    in_a_mission(win, game);
    SDL_zero(ev);
    ev.type = SDL_EVENT_QUIT; /* somebody closes it */
    OW_ASSERT(SDL_PushEvent(&ev));
    OW_ASSERT_EQ_INT(ow_game_should_quit(game), 0);
    frame(game);
    OW_ASSERT_EQ_INT(ow_game_should_quit(game), 1);
    ow_game_destroy(game);
    SDL_DestroyWindow(win);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}
#endif

int main(void)
{
    OW_RUN_TEST(test_a_frame);
    OW_RUN_TEST(test_the_time);
    OW_RUN_TEST(test_keys);
    OW_RUN_TEST(test_lantern);
    OW_RUN_TEST(test_the_originals_table);
    OW_RUN_TEST(test_the_mouse_moves);
    OW_RUN_TEST(test_the_buttons);
    OW_RUN_TEST(test_a_pad);
    OW_RUN_TEST(test_the_page);
    OW_RUN_TEST(test_the_scores);
#ifdef WITH_A_WINDOW
    OW_RUN_TEST(test_a_window);
#endif
    OW_TEST_FINISH("controls");
}

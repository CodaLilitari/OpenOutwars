#include "ow_test.h"

#include "platform/ow_dik_map.h"
#include "platform/ow_input.h"
#include "platform/ow_rebind.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#  define OW_TEST_MKDIR(p) _mkdir(p)
#else
#  include <sys/stat.h>
#  define OW_TEST_MKDIR(p) mkdir((p), 0755)
#endif

/* Exact 0x5279F4 cheat string table (all 33 IDs 0..32 from board #20 & binary audit). */
typedef struct cheat_spec {
    uint8_t     action_id;
    const char *text;
} cheat_spec;

static const cheat_spec k_all_33_cheats[33] = {
    {  0, "SINGLETRAC"     },
    {  1, "KEYMASTER"      },
    {  2, "MACLEOD"        },
    {  3, "THRASHER"       },
    {  4, "DIRTYHARRY"     },
    {  5, "CAMPER"         },
    {  6, "SNEAKERS"       },
    {  7, "BIGISBETTER"    },
    {  8, "BADGER"         },
    {  9, "BAUMER"         },
    { 10, "SHOWALL"        },
    { 11, "NOCD"           },
    { 12, "FRAMERATE"      },
    { 13, "GOHOME"         },
    { 14, "WEAPONCAM"      },
    { 15, "BUZZ"           },
    { 16, "SNIPSNIP"       },
    { 17, "BIGEARS"        },
    { 18, "TIMEWARP"       },
    { 19, "HAMLIN"         },
    { 20, "JUMPOASIS"      },
    { 21, "JUMPANUBIS"     },
    { 22, "JUMPRAGNAROK"   },
    { 23, "JUMPJUGGERNAUT" },
    { 24, "JUMPDEAD"       },
    { 25, "RED"            },
    { 26, "BLUE"           },
    { 27, "BALL"           },
    { 28, "DASBAK POWER"   },
    { 29, "PHANTOM"        },
    { 30, "BIGBROTHER"     },
    { 31, "WARPME"         },
    { 32, "DEREK7"         }
};

/* Exact 0x140-byte stream from outwars.exe 0x5279F4 for byte-for-byte parity. */
static const uint8_t k_exe_5279f4_stream[0x140] = {
    0x1f,0x17,0x31,0x22,0x26,0x12,0x14,0x13,0x1e,0x2e,0x00,0x00,0x25,0x12,0x15,0x32,
    0x1e,0x1f,0x14,0x12,0x13,0x00,0x01,0x32,0x1e,0x2e,0x26,0x12,0x18,0x20,0x00,0x02,
    0x14,0x23,0x13,0x1e,0x1f,0x23,0x12,0x13,0x00,0x03,0x20,0x17,0x13,0x14,0x15,0x23,
    0x1e,0x13,0x13,0x15,0x00,0x04,0x2e,0x1e,0x32,0x19,0x12,0x13,0x00,0x05,0x1f,0x31,
    0x12,0x1e,0x25,0x12,0x13,0x1f,0x00,0x06,0x30,0x17,0x22,0x17,0x1f,0x30,0x12,0x14,
    0x14,0x12,0x13,0x00,0x07,0x30,0x1e,0x20,0x22,0x12,0x13,0x00,0x08,0x30,0x1e,0x16,
    0x32,0x12,0x13,0x00,0x09,0x1f,0x23,0x18,0x11,0x1e,0x26,0x26,0x00,0x0a,0x31,0x18,
    0x2e,0x20,0x00,0x0b,0x21,0x13,0x1e,0x32,0x12,0x13,0x1e,0x14,0x12,0x00,0x0c,0x22,
    0x18,0x23,0x18,0x32,0x12,0x00,0x0d,0x11,0x12,0x1e,0x19,0x18,0x31,0x2e,0x1e,0x32,
    0x00,0x0e,0x30,0x16,0x2c,0x2c,0x00,0x0f,0x1f,0x31,0x17,0x19,0x1f,0x31,0x17,0x19,
    0x00,0x10,0x30,0x17,0x22,0x12,0x1e,0x13,0x1f,0x00,0x11,0x14,0x17,0x32,0x12,0x11,
    0x1e,0x13,0x19,0x00,0x12,0x23,0x1e,0x32,0x26,0x17,0x31,0x00,0x13,0x24,0x16,0x32,
    0x19,0x18,0x1e,0x1f,0x17,0x1f,0x00,0x14,0x24,0x16,0x32,0x19,0x1e,0x31,0x16,0x30,
    0x17,0x1f,0x00,0x15,0x24,0x16,0x32,0x19,0x13,0x1e,0x22,0x31,0x1e,0x13,0x18,0x25,
    0x00,0x16,0x24,0x16,0x32,0x19,0x24,0x16,0x22,0x22,0x12,0x13,0x31,0x1e,0x16,0x14,
    0x00,0x17,0x24,0x16,0x32,0x19,0x20,0x12,0x1e,0x20,0x00,0x18,0x13,0x12,0x20,0x00,
    0x19,0x30,0x26,0x16,0x12,0x00,0x1a,0x30,0x1e,0x26,0x26,0x00,0x1b,0x20,0x1e,0x1f,
    0x30,0x1e,0x25,0x39,0x19,0x18,0x11,0x12,0x13,0x00,0x1c,0x19,0x23,0x1e,0x31,0x14,
    0x18,0x32,0x00,0x1d,0x30,0x17,0x22,0x30,0x13,0x18,0x14,0x23,0x12,0x13,0x00,0x1e,
    0x11,0x1e,0x13,0x19,0x32,0x12,0x00,0x1f,0x20,0x12,0x13,0x12,0x25,0x08,0x00,0x20
};

static void test_dik_map_and_all_33_cheats(void)
{
    uint8_t built[0x140];
    size_t pos = 0;
    size_t i, j;

    /* 1. Verify key special scancodes: Pause, PrintScreen, F10, extended arrows, modifiers */
    OW_ASSERT_EQ_U32(ow_sdl_scancode_to_dik(SDL_SCANCODE_ESCAPE),      OW_DIK_ESCAPE);
    OW_ASSERT_EQ_U32(ow_sdl_scancode_to_dik(SDL_SCANCODE_SPACE),       OW_DIK_SPACE);
    OW_ASSERT_EQ_U32(ow_sdl_scancode_to_dik(SDL_SCANCODE_PAUSE),       OW_DIK_PAUSE);
    OW_ASSERT_EQ_U32(ow_sdl_scancode_to_dik(SDL_SCANCODE_PRINTSCREEN), OW_DIK_SYSRQ);
    OW_ASSERT_EQ_U32(ow_sdl_scancode_to_dik(SDL_SCANCODE_F10),         OW_DIK_F10);
    OW_ASSERT_EQ_U32(ow_sdl_scancode_to_dik(SDL_SCANCODE_UP),          OW_DIK_UP);
    OW_ASSERT_EQ_U32(ow_sdl_scancode_to_dik(SDL_SCANCODE_DOWN),        OW_DIK_DOWN);
    OW_ASSERT_EQ_U32(ow_sdl_scancode_to_dik(SDL_SCANCODE_LEFT),        OW_DIK_LEFT);
    OW_ASSERT_EQ_U32(ow_sdl_scancode_to_dik(SDL_SCANCODE_RIGHT),       OW_DIK_RIGHT);
    OW_ASSERT_EQ_U32(ow_sdl_scancode_to_dik(SDL_SCANCODE_RCTRL),       OW_DIK_RCONTROL);
    OW_ASSERT_EQ_U32(ow_sdl_scancode_to_dik(SDL_SCANCODE_RALT),        OW_DIK_RMENU);
    OW_ASSERT_EQ_U32(ow_sdl_scancode_to_dik(SDL_SCANCODE_KP_ENTER),    OW_DIK_NUMPADENTER);
    OW_ASSERT_EQ_U32(ow_sdl_scancode_to_dik(SDL_SCANCODE_MEDIA_SELECT),OW_DIK_MEDIASELECT);

    /* Bidirectional SDL <-> DIK roundtrip across all mapped keys */
    {
        int sc;
        int mapped_count = 0;
        for (sc = 1; sc < SDL_SCANCODE_COUNT; ++sc) {
            uint8_t dik = ow_sdl_scancode_to_dik(sc);
            if (dik != OW_DIK_NONE && sc != SDL_SCANCODE_NONUSHASH && sc != SDL_SCANCODE_SYSREQ) {
                int back = ow_dik_to_sdl_scancode(dik);
                const char *name = ow_dik_name(dik);
                OW_ASSERT_EQ_INT(back, sc);
                OW_ASSERT(name != NULL);
                OW_ASSERT_EQ_U32(ow_dik_from_name(name), dik);
                mapped_count++;
            }
        }
        OW_ASSERT(mapped_count >= 115);
    }

    /* 2. Rebuild the exact 0x5279F4 0x140-byte stream via ASCII->DIK->SDL->DIK! */
    for (i = 0; i < 33u; ++i) {
        const char *s = k_all_33_cheats[i].text;
        for (j = 0; s[j] != '\0'; ++j) {
            uint8_t dik = ow_ascii_to_dik(s[j]);
            int sc = ow_dik_to_sdl_scancode(dik);
            uint8_t dik_back = ow_sdl_scancode_to_dik(sc);
            OW_ASSERT(dik != OW_DIK_NONE);
            OW_ASSERT(sc != SDL_SCANCODE_UNKNOWN);
            OW_ASSERT_EQ_U32(dik_back, dik);
            OW_ASSERT(pos < sizeof(built));
            built[pos++] = dik_back;
        }
        OW_ASSERT(pos + 2u <= sizeof(built));
        built[pos++] = 0x00u;
        built[pos++] = k_all_33_cheats[i].action_id;
    }
    OW_ASSERT_EQ_SIZE(pos, sizeof(k_exe_5279f4_stream));
    OW_ASSERT_MEMEQ(built, k_exe_5279f4_stream, sizeof(k_exe_5279f4_stream));
}

static void test_keyboard_queue_and_special_keys(void)
{
    ow_input_ctx *ctx = NULL;
    uint8_t keys[256];
    ow_special_keys sp;
    ow_p3_dik_event evs[64];
    uint32_t n;
    const char *cheat = "DASBAK POWER";
    size_t i;

    OW_ASSERT_EQ_INT(ow_input_create(&ctx, 1), 0);
    OW_ASSERT(ctx != NULL);

    /* Feed a cheat sequence with press + release timestamps */
    for (i = 0; cheat[i] != '\0'; ++i) {
        int sc = ow_dik_to_sdl_scancode(ow_ascii_to_dik(cheat[i]));
        ow_input_inject_sdl_scancode(ctx, sc, 1, (uint32_t)(100u + i * 20u));
        ow_input_read_dik_state(ctx, keys);
        OW_ASSERT_EQ_U32(keys[ow_ascii_to_dik(cheat[i])], 0x80u);

        ow_input_inject_sdl_scancode(ctx, sc, 0, (uint32_t)(110u + i * 20u));
        ow_input_read_dik_state(ctx, keys);
        OW_ASSERT_EQ_U32(keys[ow_ascii_to_dik(cheat[i])], 0x00u);
    }

    /* One that is let go before anybody looks is down once all the same */
    ow_input_inject_sdl_scancode(ctx, SDL_SCANCODE_G, 1, 400u);
    ow_input_inject_sdl_scancode(ctx, SDL_SCANCODE_G, 0, 401u);
    ow_input_read_dik_state(ctx, keys);
    OW_ASSERT_EQ_U32(keys[OW_DIK_G], 0x80u);
    ow_input_read_dik_state(ctx, keys);
    OW_ASSERT_EQ_U32(keys[OW_DIK_G], 0x00u);

    n = ow_input_read_dik_events(ctx, evs, 64u);
    OW_ASSERT_EQ_U32(n, (uint32_t)(strlen(cheat) * 2u + 2u));
    for (i = 0; cheat[i] != '\0'; ++i) {
        uint8_t want = ow_ascii_to_dik(cheat[i]);
        OW_ASSERT_EQ_U32(evs[i * 2u + 0u].dik_code, want);
        OW_ASSERT_EQ_U32(evs[i * 2u + 0u].pressed, 0x80u);
        OW_ASSERT_EQ_U32(evs[i * 2u + 1u].dik_code, want);
        OW_ASSERT_EQ_U32(evs[i * 2u + 1u].pressed, 0x00u);
    }
    /* Queue is now empty */
    OW_ASSERT_EQ_U32(ow_input_read_dik_events(ctx, evs, 64u), 0u);

    /* Special keys: Pause, PrintScreen (0xB7 + Outwars 0x54 mirror), F10 */
    ow_input_inject_sdl_scancode(ctx, SDL_SCANCODE_PAUSE, 1, 500u);
    ow_input_inject_sdl_scancode(ctx, SDL_SCANCODE_PRINTSCREEN, 1, 501u);
    ow_input_inject_sdl_scancode(ctx, SDL_SCANCODE_F10, 1, 502u);
    ow_input_read_special_keys(ctx, &sp);
    OW_ASSERT_EQ_U32(sp.pause_down, 1u);
    OW_ASSERT_EQ_U32(sp.prtsc_down, 1u);
    OW_ASSERT_EQ_U32(sp.f10_down, 1u);
    ow_input_read_dik_state(ctx, keys);
    OW_ASSERT_EQ_U32(keys[OW_DIK_PAUSE], 0x80u);
    OW_ASSERT_EQ_U32(keys[OW_DIK_SYSRQ], 0x80u);
    OW_ASSERT_EQ_U32(keys[OW_DIK_OUTWARS_PRTSC], 0x80u);
    OW_ASSERT_EQ_U32(keys[OW_DIK_F10], 0x80u);

    ow_input_destroy(ctx);
}

static void test_raw_mouse_accumulation(void)
{
    ow_input_ctx *ctx = NULL;
    ow_p3_pointer_state ptr;

    OW_ASSERT_EQ_INT(ow_input_create(&ctx, 0), 0);

    /* Accumulate sub-pixel raw relative deltas + wheel + 5 buttons */
    ow_input_inject_mouse_motion(ctx, 1.5f, -2.25f);
    ow_input_inject_mouse_motion(ctx, 2.75f, -3.75f);
    ow_input_inject_mouse_wheel(ctx, 2);
    ow_input_inject_mouse_wheel(ctx, -1);
    ow_input_inject_mouse_button(ctx, 0u, 1); /* L */
    ow_input_inject_mouse_button(ctx, 1u, 1); /* R */
    ow_input_inject_mouse_button(ctx, 4u, 1); /* X2 */

    ow_input_read_pointer(ctx, &ptr);
    OW_ASSERT_EQ_INT(ptr.rel_x, 4);    /* trunc(4.25) = 4, remainder 0.25 preserved */
    OW_ASSERT_EQ_INT(ptr.rel_y, -6);   /* trunc(-6.0) = -6 */
    OW_ASSERT_EQ_INT(ptr.wheel_y, 1);
    OW_ASSERT_EQ_U32(ptr.buttons, (1u << 0) | (1u << 1) | (1u << 4));

    /* Next frame: add 0.75 -> with 0.25 remainder gives exact +1! */
    ow_input_inject_mouse_motion(ctx, 0.75f, 0.0f);
    ow_input_inject_mouse_button(ctx, 1u, 0);
    ow_input_read_pointer(ctx, &ptr);
    OW_ASSERT_EQ_INT(ptr.rel_x, 1);
    OW_ASSERT_EQ_INT(ptr.rel_y, 0);
    OW_ASSERT_EQ_INT(ptr.wheel_y, 0);
    OW_ASSERT_EQ_U32(ptr.buttons, (1u << 0) | (1u << 4));

    /* A click that is over before anybody looks */
    ow_input_inject_mouse_button(ctx, 2u, 1);
    ow_input_inject_mouse_button(ctx, 2u, 0);
    ow_input_inject_mouse_button(ctx, 0u, 0);
    ow_input_read_pointer(ctx, &ptr);
    OW_ASSERT_EQ_U32(ptr.buttons, (1u << 2) | (1u << 4));
    ow_input_read_pointer(ctx, &ptr);
    OW_ASSERT_EQ_U32(ptr.buttons, 1u << 4);

    /* A window that nobody has: there is nothing to hold, and nowhere to point */
    {
        float place[2];
        int32_t size[2];
        OW_ASSERT_EQ_INT(ow_input_hold_pointer(ctx, 1), 0);
        OW_ASSERT_EQ_INT(ow_input_hold_pointer(NULL, 1), 0);
        OW_ASSERT_EQ_INT(ow_input_pointer_place(ctx, place, size), 0);
        OW_ASSERT_EQ_INT(ow_input_pointer_place(NULL, place, size), 0);
    }

    ow_input_destroy(ctx);
}

/* The fine wheels of today send parts of a notch, which add up. */
static void test_a_fine_wheel(void)
{
    static const float moves[8] = {0.25f, 0.5f, 0.375f, -0.125f, -1.0f, -0.5f, -0.75f, 3.0f};
    static const int32_t notches[8] = {0, 0, 1, 0, -1, 0, -1, 2};
    ow_input_ctx *ctx = NULL;
    ow_p3_pointer_state ptr;
    int i;
    OW_ASSERT_EQ_INT(ow_input_create(&ctx, 1), 0);
    for (i = 0; i < 8; i++) {
        SDL_Event ev;
        SDL_zero(ev);
        ev.type    = SDL_EVENT_MOUSE_WHEEL;
        ev.wheel.y = moves[i];
        OW_ASSERT(SDL_PushEvent(&ev));
        OW_ASSERT_EQ_INT(ow_input_pump_events(ctx), 1);
        ow_input_read_pointer(ctx, &ptr);
        OW_ASSERT_EQ_INT(ptr.wheel_y, notches[i]);
    }
    ow_input_destroy(ctx);
}

static void test_gamepad_deadzone_half_axes_and_pov(void)
{
    ow_gamepad_config cfg;
    ow_gamepad_raw raw;
    ow_p3_gamepad_state pad;
    ow_p3_gamepad_state pad_lin;

    ow_gamepad_config_defaults(&cfg);
    memset(&raw, 0, sizeof(raw));
    raw.connected = 1;

    /* 1. Inside radial deadzone (0.15): must output exact 0 across all half-axes */
    raw.left_x = 3000;  /* ~0.091 */
    raw.left_y = -3000; /* r ~ 0.129 < 0.15 */
    raw.left_trigger = 1000; /* ~0.030 < 0.08 */
    ow_input_eval_gamepad_raw(&raw, &cfg, &pad);
    OW_ASSERT_EQ_U32(pad.connected, 1u);
    OW_ASSERT_EQ_U32(pad.half_axes[0], 0u);
    OW_ASSERT_EQ_U32(pad.half_axes[1], 0u);
    OW_ASSERT_EQ_U32(pad.half_axes[2], 0u);
    OW_ASSERT_EQ_U32(pad.half_axes[3], 0u);
    OW_ASSERT_EQ_U32(pad.half_axes[8], 0u);
    OW_ASSERT_EQ_INT(pad.pov_angle, -1);

    /* 2. Mid-deflection: compare linear curve=1.0 vs precision curve=2.0 */
    raw.left_x = 18000; /* ~0.549 > 0.15 */
    raw.left_y = 0;
    raw.right_x = -32768; /* Full -RX -> half_axes[5] = 255 */
    raw.right_y = 32767;  /* Full +RY -> half_axes[6] */
    raw.left_trigger  = 16384; /* ~50% */
    raw.right_trigger = 32767; /* 100% */
    raw.buttons_mask  = (1u << OW_PAD_BTN_SOUTH) | (1u << OW_PAD_BTN_RB);

    cfg.response_curve = 1.0f;
    ow_input_eval_gamepad_raw(&raw, &cfg, &pad_lin);
    cfg.response_curve = 2.0f;
    ow_input_eval_gamepad_raw(&raw, &cfg, &pad);

    OW_ASSERT(pad_lin.half_axes[0] > 100u && pad_lin.half_axes[0] < 200u);
    OW_ASSERT(pad.half_axes[0] > 0u && pad.half_axes[0] < pad_lin.half_axes[0]);
    OW_ASSERT_EQ_U32(pad.half_axes[1], 0u);
    OW_ASSERT(pad.half_axes[5] >= 170u); /* Diagonal (-1, +1) -> ~0.707*255 = 180 */
    OW_ASSERT(pad.half_axes[6] >= 170u);
    OW_ASSERT(pad.half_axes[8] > 100u && pad.half_axes[8] < 160u);
    OW_ASSERT_EQ_U32(pad.half_axes[10], 255u);
    OW_ASSERT((pad.buttons & (1u << OW_PAD_BTN_SOUTH)) != 0u);
    OW_ASSERT((pad.buttons & (1u << OW_PAD_BTN_RB)) != 0u);
    OW_ASSERT((pad.buttons & (1u << OW_PAD_BTN_LT_DIGITAL)) != 0u);
    OW_ASSERT((pad.buttons & (1u << OW_PAD_BTN_RT_DIGITAL)) != 0u);

    /* 3. All 8 D-pad POV angles + centered */
    raw.dpad_up = 1; raw.dpad_right = 0; raw.dpad_down = 0; raw.dpad_left = 0;
    ow_input_eval_gamepad_raw(&raw, &cfg, &pad); OW_ASSERT_EQ_INT(pad.pov_angle, 0);
    raw.dpad_right = 1;
    ow_input_eval_gamepad_raw(&raw, &cfg, &pad); OW_ASSERT_EQ_INT(pad.pov_angle, 4500);
    raw.dpad_up = 0;
    ow_input_eval_gamepad_raw(&raw, &cfg, &pad); OW_ASSERT_EQ_INT(pad.pov_angle, 9000);
    raw.dpad_down = 1;
    ow_input_eval_gamepad_raw(&raw, &cfg, &pad); OW_ASSERT_EQ_INT(pad.pov_angle, 13500);
    raw.dpad_right = 0;
    ow_input_eval_gamepad_raw(&raw, &cfg, &pad); OW_ASSERT_EQ_INT(pad.pov_angle, 18000);
    raw.dpad_left = 1;
    ow_input_eval_gamepad_raw(&raw, &cfg, &pad); OW_ASSERT_EQ_INT(pad.pov_angle, 22500);
    raw.dpad_down = 0;
    ow_input_eval_gamepad_raw(&raw, &cfg, &pad); OW_ASSERT_EQ_INT(pad.pov_angle, 27000);
    raw.dpad_up = 1;
    ow_input_eval_gamepad_raw(&raw, &cfg, &pad); OW_ASSERT_EQ_INT(pad.pov_angle, 31500);
}

static void test_rebind_runtime_and_ini_roundtrip(void)
{
    ow_input_ctx *ctx = NULL;
    ow_rebind_table orig;
    ow_rebind_table reloaded;
    const char *tmp_dir = getenv("OW_TEST_TEMP_DIR");
    char ini_path[512];
    ow_input_binding custom_k = { OW_BIND_KEY, 0, OW_DIK_UP };
    ow_input_binding custom_m = { OW_BIND_MOUSE_BTN, 0, 3u }; /* X1 */
    ow_input_binding custom_p = { OW_BIND_GAMEPAD_BTN, 0, OW_PAD_BTN_NORTH };
    uint32_t i, s;

    if (!tmp_dir || !*tmp_dir) {
        tmp_dir = "/tmp/ow_test_3c";
    }
    (void)OW_TEST_MKDIR(tmp_dir);
    snprintf(ini_path, sizeof(ini_path), "%s/rebind_roundtrip.ini", tmp_dir);

    ow_rebind_init_defaults(&orig);
    /* Rebind primary & secondary slots across Keyboard, Mouse, and Gamepad */
    OW_ASSERT_EQ_INT(ow_rebind_set(&orig, OW_ACT_MOVE_FORWARD, 0u, custom_k), 0);
    OW_ASSERT_EQ_INT(ow_rebind_set(&orig, OW_ACT_FIRE_PRIMARY, 0u, custom_m), 0);
    OW_ASSERT_EQ_INT(ow_rebind_set(&orig, OW_ACT_JUMPJET,      1u, custom_p), 0);
    OW_ASSERT_EQ_INT(ow_rebind_clear(&orig, OW_ACT_CHAT,       1u), 0);

    OW_ASSERT_EQ_INT(ow_rebind_save_ini(&orig, ini_path), 0);

    /* Reload into a zeroed table and verify exact slot-for-slot equality */
    memset(&reloaded, 0, sizeof(reloaded));
    OW_ASSERT_EQ_INT(ow_rebind_load_ini(&reloaded, ini_path), 0);

    for (i = 0; i < (uint32_t)OW_ACT_COUNT; ++i) {
        for (s = 0; s < OW_REBIND_SLOTS; ++s) {
            ow_input_binding a = ow_rebind_get(&orig, i, s);
            ow_input_binding b = ow_rebind_get(&reloaded, i, s);
            OW_ASSERT_EQ_U32(b.device, a.device);
            OW_ASSERT_EQ_U32(b.code, a.code);
        }
    }

    /* Live runtime reload inside ow_input_ctx + cross-device evaluation */
    OW_ASSERT_EQ_INT(ow_input_create(&ctx, 0), 0);
    OW_ASSERT_EQ_INT(ow_input_reload_bindings(ctx, ini_path), 0);

    OW_ASSERT_EQ_U32(ow_input_eval_action(ctx, OW_ACT_MOVE_FORWARD), 0u);
    ow_input_inject_sdl_scancode(ctx, SDL_SCANCODE_UP, 1, 10u);
    OW_ASSERT_EQ_U32(ow_input_eval_action(ctx, OW_ACT_MOVE_FORWARD), 255u);

    ow_input_inject_mouse_button(ctx, 3u, 1); /* X1 */
    OW_ASSERT_EQ_U32(ow_input_eval_action(ctx, OW_ACT_FIRE_PRIMARY), 255u);

    {
        ow_gamepad_raw raw;
        memset(&raw, 0, sizeof(raw));
        raw.connected = 1;
        raw.buttons_mask = (1u << OW_PAD_BTN_NORTH);
        ow_input_inject_gamepad_raw(ctx, &raw);
        OW_ASSERT_EQ_U32(ow_input_eval_action(ctx, OW_ACT_JUMPJET), 255u);
    }

    ow_input_destroy(ctx);
    (void)remove(ini_path);
}

static void test_phase3_input_abi_vtable(void)
{
    ow_p3_input_api api;
    uint8_t keys[256];
    ow_p3_pointer_state ptr;
    ow_p3_gamepad_state pad;
    ow_p3_dik_event evs[8];

    memset(&api, 0, sizeof(api));
    ow_sdl3_input_fill_api(&api);
    OW_ASSERT(api.init != NULL && api.shutdown != NULL && api.pump_events != NULL);
    OW_ASSERT(api.read_dik_state != NULL && api.read_dik_events != NULL);
    OW_ASSERT(api.read_pointer != NULL && api.read_gamepad != NULL);
    OW_ASSERT(api.reload_bindings != NULL);

    OW_ASSERT_EQ_INT(api.init(), 0);
    OW_ASSERT_EQ_INT(api.pump_events(), 1);
    api.read_dik_state(keys);
    OW_ASSERT_EQ_U32(keys[OW_DIK_W], 0u);
    OW_ASSERT_EQ_U32(api.read_dik_events(evs, 8u), 0u);
    api.read_pointer(&ptr);
    OW_ASSERT_EQ_INT(ptr.rel_x, 0);
    api.read_gamepad(&pad);
    OW_ASSERT_EQ_INT(pad.pov_angle, -1);
    OW_ASSERT_EQ_INT(api.reload_bindings(NULL), 0);
    api.shutdown();
}

int main(void)
{
    OW_RUN_TEST(test_dik_map_and_all_33_cheats);
    OW_RUN_TEST(test_keyboard_queue_and_special_keys);
    OW_RUN_TEST(test_raw_mouse_accumulation);
    OW_RUN_TEST(test_a_fine_wheel);
    OW_RUN_TEST(test_gamepad_deadzone_half_axes_and_pov);
    OW_RUN_TEST(test_rebind_runtime_and_ini_roundtrip);
    OW_RUN_TEST(test_phase3_input_abi_vtable);
    OW_TEST_FINISH("phase3_input");
}

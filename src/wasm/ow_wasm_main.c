/* OpenOutwars Phase 4: Emscripten WebAssembly + WebGL 2 Entrypoints.
 *
 * Drives the exact same non-blocking ow_game_step_us(game, dt_us) frame tick via
 * emscripten_set_main_loop (browser) or direct JS calls (Node.js smoke test).
 */

#include "standalone/ow_combat.h"
#include "standalone/ow_frame_timer.h"
#include "standalone/ow_game.h"
#include "standalone/ow_net_proto.h"
#include "standalone/ow_render_scene.h"
#include "standalone/ow_replay.h"
#include "standalone/ow_shell.h"
#include "standalone/ow_updater.h"
#include "vfs/ow_asset_setup.h"

#include <emscripten/emscripten.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ow_game *g_wasm_game = NULL;
static int      g_loop_running = 0;
static ow_frame_timer g_timer;
static uint64_t g_asked;             /* when the browser has asked last */
static uint32_t g_wasm_actions = 0u;
static uint8_t  g_wasm_keys[256];   /* the keys that are down: 0x80, */
static uint8_t  g_wasm_taken[256];  /* and those that a menu has taken, until they are let go */
static float    g_wasm_mouse_dx = 0.0f;
static float    g_wasm_mouse_dy = 0.0f;
static uint32_t g_wasm_buttons = 0u; /* the mouse's, as in ow_game_press_mouse, */
static int32_t  g_wasm_wheel = 0;    /* and the notches of its wheel since the last frame */
static char     g_state_json_buf[65536];
static char     g_aux_json_buf[16384];

/* Shared accessor for Stage 2 WASM modules (src/wasm/ow_wasm_mp.c, ow_wasm_assets.c). */
ow_game *ow_wasm_get_game(void);
ow_game *ow_wasm_get_game(void)
{
    return g_wasm_game;
}

/* What has come from the page since the last frame */
static void wasm_give_input(void)
{
    ow_sim_input sin;
    uint32_t k;
    memset(&sin, 0, sizeof(sin));
    sin.actions = g_wasm_actions;
    sin.has_dik = 1;
    for (k = 0u; k < 256u; k++) {
        sin.dik_keys[k] = g_wasm_taken[k] ? 0u : g_wasm_keys[k];
    }
    ow_game_move_mouse(g_wasm_game, g_wasm_mouse_dx, g_wasm_mouse_dy, &sin);
    ow_game_press_mouse(g_wasm_game, g_wasm_buttons, g_wasm_wheel, &sin);
    g_wasm_mouse_dx = 0.0f;
    g_wasm_mouse_dy = 0.0f;
    g_wasm_wheel    = 0;
    ow_game_set_input(g_wasm_game, &sin);
}

/* The browser asks once for each picture that the screen shows, which is more often than the game
 * has frames. A frame lasts until the picture that is nearest to its end. */
static void wasm_main_loop_tick(void)
{
    const uint64_t now = (uint64_t)(emscripten_get_now() * 1000.0), before = g_asked;
    uint32_t dt_us = OW_SIM_DEFAULT_DT_MS * 1000u;

    g_asked = now;
    if (g_wasm_game == NULL) {
        return;
    }
    if (g_timer.runs) {
        if (ow_frame_left(&g_timer, now) > (now - before) / 2u) return;
        dt_us = ow_frame_end(&g_timer, now);
    }
    ow_frame_begin(&g_timer, now);
    wasm_give_input();
    (void)ow_game_step_us(g_wasm_game, dt_us);
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_init(const char *game_dir, int headless, int32_t visual_mode,
                 int32_t width, int32_t height)
{
    ow_game_config cfg;

    if (g_wasm_game != NULL) {
        if (g_loop_running) {
            emscripten_cancel_main_loop();
            g_loop_running = 0;
        }
        ow_game_destroy(g_wasm_game);
        g_wasm_game = NULL;
    }

    g_wasm_actions  = 0u;
    g_wasm_mouse_dx = 0.0f;
    g_wasm_mouse_dy = 0.0f;
    g_wasm_buttons  = 0u;
    g_wasm_wheel    = 0;

    ow_game_config_defaults(&cfg);
    cfg.game_dir      = (game_dir != NULL && game_dir[0] != '\0') ? game_dir : NULL;
    cfg.headless      = headless ? 1 : 0;
    cfg.offscreen     = 0;
    cfg.enable_audio  = 0;
    cfg.enable_input  = 0;
    cfg.renderer_name = headless ? "none" : "gl3";
    cfg.visual_mode   = visual_mode;
    cfg.width         = width;
    cfg.height        = height;
    cfg.net_backend   = "none";

    return ow_game_create(&cfg, &g_wasm_game);
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_mount_dir(const char *game_dir)
{
    if (g_wasm_game == NULL || game_dir == NULL || game_dir[0] == '\0') {
        return -1;
    }
    return ow_game_mount_dir(g_wasm_game, game_dir, NULL);
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_load_mission(const char *mission_name, uint32_t seed)
{
    if (g_wasm_game == NULL || mission_name == NULL || mission_name[0] == '\0') {
        return -1;
    }
    return ow_game_load_mission(g_wasm_game, mission_name, NULL, seed);
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_load_mission_file(const char *mis_path, const char *mission_name, uint32_t seed)
{
    if (g_wasm_game == NULL || mis_path == NULL || mis_path[0] == '\0') {
        return -1;
    }
    return ow_game_load_mission(g_wasm_game, mission_name, mis_path, seed);
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_step(uint32_t dt_ms)
{
    if (g_wasm_game == NULL) {
        return -1;
    }
    wasm_give_input();
    return ow_game_step(g_wasm_game, (dt_ms > 0u) ? dt_ms : OW_SIM_DEFAULT_DT_MS);
}

EMSCRIPTEN_KEEPALIVE
void ow_wasm_set_input(uint32_t actions, float mouse_dx, float mouse_dy)
{
    g_wasm_actions  = actions;
    g_wasm_mouse_dx += mouse_dx;
    g_wasm_mouse_dy += mouse_dy;
}

/* The mouse's buttons that are down (bit 0 the left one, 1 the right one, 2 the middle one, as a
 * browser counts them), and by how many notches its wheel has gone up. */
EMSCRIPTEN_KEEPALIVE
void ow_wasm_set_mouse(uint32_t buttons, int wheel)
{
    g_wasm_buttons = buttons;
    g_wasm_wheel  += wheel;
}

/* A key by its DirectInput code goes down or up. */
EMSCRIPTEN_KEEPALIVE
void ow_wasm_set_key(int dik_code, int down)
{
    const uint32_t k = (uint32_t)dik_code & 0xFFu;
    g_wasm_keys[k] = down ? 0x80u : 0u;
    if (!down) g_wasm_taken[k] = 0u;
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_set_visual_mode(int32_t visual_mode, int32_t width, int32_t height)
{
    if (g_wasm_game == NULL) return -1;
    return ow_game_set_visual_mode(g_wasm_game, visual_mode, width, height);
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_set_detail_level(int32_t detail_level)
{
    if (g_wasm_game == NULL) return -1;
    return ow_game_set_detail_level(g_wasm_game, detail_level);
}

EMSCRIPTEN_KEEPALIVE
void ow_wasm_set_audio_muted(int muted)
{
    if (g_wasm_game != NULL) {
        ow_game_set_audio_muted(g_wasm_game, muted);
    }
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_net_connect(const char *signal_url, const char *callsign, const char *password)
{
    if (g_wasm_game == NULL) return -1;
    return ow_game_net_connect(g_wasm_game, signal_url, callsign, password);
}

EMSCRIPTEN_KEEPALIVE
void ow_wasm_net_disconnect(void)
{
    if (g_wasm_game != NULL) {
        ow_game_net_disconnect(g_wasm_game);
    }
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_net_is_connected(void)
{
    return (g_wasm_game != NULL) ? ow_game_net_is_connected(g_wasm_game) : 0;
}

EMSCRIPTEN_KEEPALIVE
const char *ow_wasm_read_state_json(void)
{
    if (g_wasm_game == NULL) {
        return "{\"loaded\":false}";
    }
    if (ow_sim_serialize_state_json(ow_game_sim_const(g_wasm_game),
                                    g_state_json_buf, sizeof(g_state_json_buf)) < 0) {
        return "{\"loaded\":false,\"error\":\"overflow\"}";
    }
    return g_state_json_buf;
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_get_mission_result(void)
{
    if (g_wasm_game == NULL) return -1;
    return (int)ow_game_sim_const(g_wasm_game)->mission_result;
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_run_replay_csv(const char *csv_text, uint32_t seed, uint32_t dt_ms)
{
    ow_replay_script script;
    ow_replay_result res;
    if (g_wasm_game == NULL || csv_text == NULL) return -1;
    if (ow_replay_parse_csv(csv_text, &script) != 0) return -1;
    ow_sim_reset(ow_game_sim(g_wasm_game), seed);
    if (ow_replay_run(ow_game_sim(g_wasm_game), &script,
                      (dt_ms > 0u) ? dt_ms : OW_SIM_DEFAULT_DT_MS, 1, &res) != 0) {
        ow_replay_free(&script);
        return -1;
    }
    ow_replay_free(&script);
    return (int)res.mission_result;
}

EMSCRIPTEN_KEEPALIVE
void ow_wasm_start_main_loop(void)
{
    if (g_wasm_game == NULL || g_loop_running) return;
    memset(&g_timer, 0, sizeof(g_timer));
    g_loop_running = 1;
    emscripten_set_main_loop(wasm_main_loop_tick, 0, 0);
}

EMSCRIPTEN_KEEPALIVE
void ow_wasm_stop_main_loop(void)
{
    if (!g_loop_running) return;
    emscripten_cancel_main_loop();
    g_loop_running = 0;
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_mount_iso(const char *iso_path)
{
    if (g_wasm_game == NULL || iso_path == NULL || iso_path[0] == '\0') {
        return -1;
    }
    return ow_game_mount_iso(g_wasm_game, iso_path, NULL);
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_import_zip(const char *zip_path, const char *dest_dir)
{
    uint32_t files = 0u;
    uint64_t bytes = 0u;
    if (zip_path == NULL || zip_path[0] == '\0' || dest_dir == NULL || dest_dir[0] == '\0') {
        return -1;
    }
    if (ow_zip_extract_file(zip_path, dest_dir, NULL, NULL, &files, &bytes) != OW_ASSET_OK) {
        return -1;
    }
    return (int)files;
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_validate_dir(const char *dir_path)
{
    ow_asset_validation val;
    if (dir_path == NULL || dir_path[0] == '\0') {
        return 0;
    }
    memset(&val, 0, sizeof(val));
    if (ow_asset_validate_dir(dir_path, &val) != OW_ASSET_OK) {
        return 0;
    }
    return val.valid ? (int)val.mis_count + 1 : 0;
}

EMSCRIPTEN_KEEPALIVE
const char *ow_wasm_shell_get_state_json(void)
{
    if (g_wasm_game == NULL || ow_game_shell(g_wasm_game) == NULL) {
        return "{\"active\":false,\"screen\":\"in_game\"}";
    }
    if (ow_shell_serialize_state_json(ow_game_shell(g_wasm_game),
                                      g_aux_json_buf, sizeof(g_aux_json_buf)) < 0) {
        return "{\"active\":false,\"screen\":\"in_game\"}";
    }
    return g_aux_json_buf;
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_shell_send_key(int dik_code, int pressed)
{
    ow_shell_event ev;
    int taken;
    if (g_wasm_game == NULL || ow_game_shell(g_wasm_game) == NULL) {
        return 0;
    }
    memset(&ev, 0, sizeof(ev));
    ev.type     = pressed ? OW_SHELL_EVT_KEY_DOWN : OW_SHELL_EVT_KEY_UP;
    ev.dik_code = (uint8_t)(dik_code & 0xFF);
    taken = ow_shell_handle_event(ow_game_shell(g_wasm_game), g_wasm_game, &ev);
    if (taken && pressed && g_wasm_keys[ev.dik_code] != 0u) {
        g_wasm_taken[ev.dik_code] = 1u;
    }
    return taken;
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_shell_send_pointer(int x, int y, int button, int down)
{
    ow_shell_event ev;
    if (g_wasm_game == NULL || ow_game_shell(g_wasm_game) == NULL) {
        return 0;
    }
    memset(&ev, 0, sizeof(ev));
    ev.type   = (button < 0) ? OW_SHELL_EVT_MOUSE_MOVE
                             : (down ? OW_SHELL_EVT_MOUSE_DOWN : OW_SHELL_EVT_MOUSE_UP);
    ev.x      = (int32_t)x;
    ev.y      = (int32_t)y;
    ev.button = (int32_t)button;
    return ow_shell_handle_event(ow_game_shell(g_wasm_game), g_wasm_game, &ev);
}

EMSCRIPTEN_KEEPALIVE
const char *ow_wasm_drain_audio_events_json(void)
{
    if (g_wasm_game == NULL) {
        return "[]";
    }
    if (ow_audio_bridge_drain_web_events_json(ow_game_audio_bridge(g_wasm_game),
                                              ow_game_sim(g_wasm_game),
                                              g_aux_json_buf, sizeof(g_aux_json_buf)) < 0) {
        return "[]";
    }
    return g_aux_json_buf;
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_mp_send_chat(const char *text)
{
    if (g_wasm_game == NULL || text == NULL || text[0] == '\0') {
        return -1;
    }
    return ow_net_session_send_chat(ow_game_net_session(g_wasm_game), text);
}

EMSCRIPTEN_KEEPALIVE
const char *ow_wasm_mp_status_json(void)
{
    if (g_wasm_game == NULL || ow_game_net_session(g_wasm_game) == NULL) {
        return "{\"role\":\"offline\",\"connected\":false,\"slot\":0}";
    }
    if (ow_net_session_serialize_status_json(ow_game_net_session(g_wasm_game),
                                             g_aux_json_buf, sizeof(g_aux_json_buf)) < 0) {
        return "{\"role\":\"offline\",\"connected\":false,\"slot\":0}";
    }
    return g_aux_json_buf;
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_set_suit(int suit_class, int gender)
{
    ow_sim *sim;
    if (g_wasm_game == NULL || suit_class < 0 || suit_class > 4) {
        return -1;
    }
    sim = ow_game_sim(g_wasm_game);
    ow_combat_apply_suit_loadout(sim, sim->local_player_slot, suit_class,
                                 gender ? 1 : 0, sim->mission.weapons);
    return 0;
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_select_weapon(int slot_idx)
{
    ow_sim *sim;
    if (g_wasm_game == NULL || slot_idx < 0 || (uint32_t)slot_idx >= OW_SIM_MAX_WEAPON_SLOTS) {
        return -1;
    }
    sim = ow_game_sim(g_wasm_game);
    sim->player.combat.active_weapon_slot = slot_idx;
    ow_sim_sync_local_player_to_slot(sim);
    return 0;
}

EMSCRIPTEN_KEEPALIVE
const char *ow_wasm_get_version(void)
{
    return ow_updater_current_version();
}

EMSCRIPTEN_KEEPALIVE
const char *ow_wasm_updater_evaluate_release_json(const char *json_text, int prerelease)
{
    ow_update_channel ch = prerelease ? OW_UPDATE_CHANNEL_PRERELEASE : OW_UPDATE_CHANNEL_STABLE;
    if (json_text == NULL) {
        return "{\"ok\":false,\"available\":false,\"error\":\"invalid_argument\"}";
    }
    if (ow_updater_evaluate_json_summary(json_text, strlen(json_text), ch,
                                         "wasm-webgl2", g_aux_json_buf, sizeof(g_aux_json_buf)) < 0) {
        return "{\"ok\":false,\"available\":false,\"error\":\"parse_error\"}";
    }
    return g_aux_json_buf;
}

EMSCRIPTEN_KEEPALIVE
void ow_wasm_shutdown(void)
{
    ow_wasm_stop_main_loop();
    if (g_wasm_game != NULL) {
        ow_game_destroy(g_wasm_game);
        g_wasm_game = NULL;
    }
}

int main(void)
{
    /* Modularized Emscripten build: browser web/app.js or Node.js test drives
     * lifecycle explicitly via ow_wasm_* exports without blocking main(). */
    return 0;
}

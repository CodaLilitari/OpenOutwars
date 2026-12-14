/* OpenOutwars Phase 4: Emscripten WebAssembly + WebGL 2 Entrypoints.
 *
 * Drives the exact same non-blocking ow_game_step(game, dt_ms) frame tick via
 * emscripten_set_main_loop (browser) or direct JS calls (Node.js smoke test).
 */

#include "standalone/ow_game.h"
#include "standalone/ow_replay.h"

#include <emscripten/emscripten.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static ow_game *g_wasm_game = NULL;
static int      g_loop_running = 0;
static double   g_last_frame_ms = 0.0;
static uint32_t g_wasm_actions = 0u;
static float    g_wasm_mouse_dx = 0.0f;
static float    g_wasm_mouse_dy = 0.0f;
static char     g_state_json_buf[65536];

static void wasm_push_pending_input(void)
{
    ow_sim_input sin;
    if (g_wasm_game == NULL) return;
    memset(&sin, 0, sizeof(sin));
    sin.actions  = g_wasm_actions;
    sin.mouse_dx = g_wasm_mouse_dx;
    sin.mouse_dy = g_wasm_mouse_dy;
    ow_game_set_input(g_wasm_game, &sin);
}

static void wasm_main_loop_tick(void)
{
    double now_ms;
    uint32_t dt_ms = OW_SIM_DEFAULT_DT_MS;

    if (g_wasm_game == NULL) {
        return;
    }
    now_ms = emscripten_get_now();
    if (g_last_frame_ms > 0.0) {
        double delta = now_ms - g_last_frame_ms;
        if (delta >= 1.0 && delta <= 100.0) {
            dt_ms = (uint32_t)delta;
        }
    }
    g_last_frame_ms = now_ms;
    wasm_push_pending_input();
    (void)ow_game_step(g_wasm_game, dt_ms);
    g_wasm_mouse_dx = 0.0f;
    g_wasm_mouse_dy = 0.0f;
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
    int rc;
    if (g_wasm_game == NULL) {
        return -1;
    }
    wasm_push_pending_input();
    rc = ow_game_step(g_wasm_game, (dt_ms > 0u) ? dt_ms : OW_SIM_DEFAULT_DT_MS);
    g_wasm_mouse_dx = 0.0f;
    g_wasm_mouse_dy = 0.0f;
    return rc;
}

EMSCRIPTEN_KEEPALIVE
void ow_wasm_set_input(uint32_t actions, float mouse_dx, float mouse_dy)
{
    g_wasm_actions  = actions;
    g_wasm_mouse_dx += mouse_dx;
    g_wasm_mouse_dy += mouse_dy;
    wasm_push_pending_input();
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_set_visual_mode(int32_t visual_mode, int32_t width, int32_t height)
{
    if (g_wasm_game == NULL) return -1;
    return ow_game_set_visual_mode(g_wasm_game, visual_mode, width, height);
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
    g_last_frame_ms = emscripten_get_now();
    g_loop_running  = 1;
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

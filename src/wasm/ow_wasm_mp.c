/* OpenOutwars Stage 2: Emscripten WASM Multiplayer & Dropzone Bindings.
 *
 * Exposes browser-callable OWP2 session controls and JSON telemetry helpers
 * used by web/mp_client.js (registered via window.OWStage2.register("mp", ...)).
 * Note: ow_wasm_mp_send_chat() and ow_wasm_mp_status_json() are already exported
 * by src/wasm/ow_wasm_main.c and delegate directly to ow_net_session.c.
 */

#include "standalone/ow_game.h"
#include "standalone/ow_net_proto.h"

#include <emscripten/emscripten.h>

#include <stddef.h>
#include <stdint.h>
#include <string.h>

extern ow_game *ow_wasm_get_game(void);
extern int ow_net_session_serialize_chat_json(const ow_net_session *sess,
                                              char *out_buf, size_t out_cap);
extern int ow_net_session_serialize_roster_json(const ow_net_session *sess, const ow_sim *sim,
                                                char *out_buf, size_t out_cap);

static char g_mp_roster_buf[16384];
static char g_mp_chat_buf[16384];
static char g_mp_stats_buf[16384];

EMSCRIPTEN_KEEPALIVE
const char *ow_wasm_mp_get_roster_json(void)
{
    ow_game *game = ow_wasm_get_game();
    if (game == NULL) {
        return "{\"local_slot\":0,\"mp_mode\":0,\"team_scores\":[0,0],\"players\":[],\"ctf_flags\":[]}";
    }
    if (ow_net_session_serialize_roster_json(ow_game_net_session(game),
                                             ow_game_sim_const(game),
                                             g_mp_roster_buf, sizeof(g_mp_roster_buf)) < 0) {
        return "{\"local_slot\":0,\"mp_mode\":0,\"team_scores\":[0,0],\"players\":[],\"ctf_flags\":[]}";
    }
    return g_mp_roster_buf;
}

EMSCRIPTEN_KEEPALIVE
const char *ow_wasm_mp_get_chat_json(void)
{
    ow_game *game = ow_wasm_get_game();
    if (game == NULL || ow_game_net_session(game) == NULL) {
        return "[]";
    }
    if (ow_net_session_serialize_chat_json(ow_game_net_session(game),
                                           g_mp_chat_buf, sizeof(g_mp_chat_buf)) < 0) {
        return "[]";
    }
    return g_mp_chat_buf;
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_mp_connect_dropzone(const char *signal_url, const char *callsign,
                                const char *password, const char *lobby_url)
{
    ow_game *game = ow_wasm_get_game();
    ow_net_session *sess;
    ow_net_session_config cfg;

    if (game == NULL || signal_url == NULL || signal_url[0] == '\0') {
        return OW_NET_ERR_INVALID;
    }
    sess = ow_game_net_session(game);
    if (sess == NULL) {
        return OW_NET_ERR_STATE;
    }

    ow_net_session_config_defaults(&cfg);
    cfg.backend    = "webrtc";
    cfg.signal_url = signal_url;
    cfg.lobby_url  = (lobby_url != NULL && lobby_url[0] != '\0') ? lobby_url : NULL;
    cfg.callsign   = (callsign != NULL && callsign[0] != '\0') ? callsign : "Vespera";
    cfg.password   = (password != NULL) ? password : "";

    return ow_net_session_join(sess, ow_game_sim(game), &cfg);
}

EMSCRIPTEN_KEEPALIVE
void ow_wasm_mp_disconnect(void)
{
    ow_game *game = ow_wasm_get_game();
    if (game != NULL) {
        ow_game_net_disconnect(game);
    }
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_mp_load_net_mission(const char *memfs_path, const char *mission_name, uint32_t seed)
{
    ow_game *game = ow_wasm_get_game();
    if (game == NULL || memfs_path == NULL || memfs_path[0] == '\0') {
        return -1;
    }
    return ow_game_load_mission(game,
                                (mission_name != NULL && mission_name[0] != '\0') ? mission_name : NULL,
                                memfs_path,
                                seed ? seed : 1u);
}

EMSCRIPTEN_KEEPALIVE
const char *ow_wasm_mp_get_stats_json(void)
{
    ow_game *game = ow_wasm_get_game();
    if (game == NULL || ow_game_net_session(game) == NULL) {
        return "{\"role\":\"offline\",\"connected\":false,\"welcomed\":false,\"slot\":0}";
    }
    if (ow_net_session_serialize_status_json(ow_game_net_session(game),
                                             g_mp_stats_buf, sizeof(g_mp_stats_buf)) < 0) {
        return "{\"role\":\"offline\",\"connected\":false,\"welcomed\":false,\"slot\":0}";
    }
    return g_mp_stats_buf;
}

/* OpenOutwars: network games for the page around the engine (web/mp_client.js).
 *
 * The page has the list of games, because only it can ask a lobby. The room, the talk and the game are the
 * engine's own (ow_room_menu.h), so the page only joins, looks, and brings a mission that is missing.
 */

#include "standalone/ow_game.h"
#include "standalone/ow_game_net.h"

#include <emscripten/emscripten.h>

extern ow_game *ow_wasm_get_game(void);

static char g_net_json[65536];

EMSCRIPTEN_KEEPALIVE
int ow_wasm_net_connect(const char *signal_url, const char *callsign, const char *password)
{
    return ow_game_net_connect(ow_wasm_get_game(), signal_url, callsign, password);
}

EMSCRIPTEN_KEEPALIVE
void ow_wasm_net_disconnect(void)
{
    ow_game_net_disconnect(ow_wasm_get_game());
}

/* The room, the talk and how the game stands, as ow_game_net_json has it */
EMSCRIPTEN_KEEPALIVE
const char *ow_wasm_net_json(void)
{
    if (ow_wasm_get_game() == NULL || ow_game_net_json(ow_wasm_get_game(), g_net_json, sizeof g_net_json) < 0) return "{}";
    return g_net_json;
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_net_ready(int ready)
{
    return ow_net_session_set_ready(ow_game_net_session(ow_wasm_get_game()), ready);
}

EMSCRIPTEN_KEEPALIVE
int ow_wasm_net_say(const char *text, int to_team)
{
    return ow_net_session_say(ow_game_net_session(ow_wasm_get_game()), text, to_team);
}

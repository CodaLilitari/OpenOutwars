#ifndef OW_MCP_SERVER_H
#define OW_MCP_SERVER_H

/* OpenOutwars Phase 4: Engine Agent Hooks & MCP Server (JSON-RPC 2.0 stdio).
 *
 * Implements both:
 *   - Official Model Context Protocol (MCP) stdio transport (JSON-RPC 2.0,
 *     auto-detecting newline-delimited JSON and Content-Length framed messages)
 *   - Plain JSON control CLI (`openoutwars --json-control`)
 *
 * Exposed tools (docs/roadmap.md:97-103):
 *   - load_mission(game_dir, mission_name, seed, headless, mission_file?)
 *   - step_frames(count, dt_ms)
 *   - send_input(keys, mouse_dx, mouse_dy, actions)
 *   - read_state()
 *   - run_replay(replay_csv, ...)
 *   - compare_trace(game_dir, trace_path)
 *   - capture_frame(out_png, visual_mode, width?, height?)
 */

#include "standalone/ow_game.h"

#include <stddef.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ow_mcp_server ow_mcp_server;

ow_mcp_server *ow_mcp_server_create(ow_game *initial_game_opt);
void           ow_mcp_server_destroy(ow_mcp_server *srv);

/* Handle a single JSON-RPC 2.0 or plain JSON command line, writing the JSON
 * response into out_resp (empty string for notifications).
 * Returns 1 if a response was produced, 0 for notification, -1 on error. */
int ow_mcp_server_handle_message(ow_mcp_server *srv, const char *req_json,
                                 char *out_resp, size_t out_cap);

/* Run interactive stdio loop until EOF (supports both newline JSON and
 * Content-Length: N framing). Returns 0 on clean EOF. */
int ow_mcp_server_run_stdio(ow_mcp_server *srv, FILE *in_fp, FILE *out_fp);

/* Access active game handle managed by server. */
ow_game *ow_mcp_server_game(ow_mcp_server *srv);

#ifdef __cplusplus
}
#endif

#endif /* OW_MCP_SERVER_H */

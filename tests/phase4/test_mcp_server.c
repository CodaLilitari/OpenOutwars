#if !defined(_WIN32)
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

/* OpenOutwars Phase 4: JSON-RPC 2.0 / MCP Server End-to-End Test Suite.
 *
 * Tests:
 *   - initialize, notifications/initialized, ping, tools/list (all 7 tools + schemas)
 *   - tools/call: load_mission, send_input, step_frames, read_state, run_replay, capture_frame, compare_trace
 *   - Plain JSON control CLI mode ({"cmd":"..."})
 *   - Content-Length framed stdio MCP transport
 *   - Real GOG Mik01 standalone victory & offscreen PNG capture via MCP (when OW_TEST_GAME_DIR set)
 */

#include "standalone/ow_mcp_server.h"
#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
#include "renderer/ow_tex_cache.h"
#endif
#include "vfs/ow_vfs.h"

#include "../phase3/ow_test.h"

#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#define ow_mcp_mkdir(p) _mkdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define ow_mcp_mkdir(p) mkdir((p), 0755)
#endif

#if !defined(_WIN32) && defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
static int test_dir_is_inside_git(const char *dir)
{
    char cur[PATH_MAX];
    char probe[PATH_MAX + 16];

    if (dir == NULL || dir[0] == '\0') return 0;
    if (realpath(dir, cur) == NULL) {
        char parent[PATH_MAX];
        char *slash;
        size_t len = strlen(dir);
        if (len >= sizeof(parent)) return 0;
        memcpy(parent, dir, len + 1u);
        while (len > 1u && parent[len - 1u] == '/') {
            parent[--len] = '\0';
        }
        slash = strrchr(parent, '/');
        if (slash == NULL) {
            if (realpath(".", cur) == NULL) return 0;
        } else {
            if (slash == parent) {
                parent[1] = '\0';
            } else {
                *slash = '\0';
            }
            if (realpath(parent, cur) == NULL) return 0;
        }
    }
    for (;;) {
        size_t clen = strlen(cur);
        char *slash;
        struct stat st;
        if (clen > 0u && cur[clen - 1u] == '/') {
            snprintf(probe, sizeof(probe), "%s.git", cur);
        } else {
            snprintf(probe, sizeof(probe), "%s/.git", cur);
        }
        if (lstat(probe, &st) == 0) {
            return 1;
        }
        if (clen <= 1u) break;
        slash = strrchr(cur, '/');
        if (slash == NULL) break;
        if (slash == cur) {
            cur[1] = '\0';
        } else {
            *slash = '\0';
        }
    }
    return 0;
}
#endif

static void write_synthetic_mis_file(const char *path)
{
    FILE *fp = fopen(path, "wb");
    uint8_t buf[1024];
    size_t pos = 0u;
    int i;
    OW_ASSERT(fp != NULL);

#define W8(v)  do { buf[pos++] = (uint8_t)(v); } while (0)
#define W16(v) do { uint16_t _x = (uint16_t)(v); buf[pos++] = (uint8_t)(_x & 0xFFu); buf[pos++] = (uint8_t)(_x >> 8u); } while (0)
#define W32(v) do { uint32_t _x = (uint32_t)(v); buf[pos++] = (uint8_t)(_x & 0xFFu); buf[pos++] = (uint8_t)((_x >> 8u) & 0xFFu); buf[pos++] = (uint8_t)((_x >> 16u) & 0xFFu); buf[pos++] = (uint8_t)((_x >> 24u) & 0xFFu); } while (0)
#define WP(s)  do { size_t _n = strlen(s); W8(_n); memcpy(buf + pos, (s), _n); pos += _n; } while (0)
#define WZ(n)  do { memset(buf + pos, 0, (n)); pos += (n); } while (0)

    WP("Mission Builder v1.9");
    WP("MCP Synth");
    W32(0);
    WP("McpOp");
    W32(4); W32(0); W8(0x1Fu); W32(1);
    W32((uint32_t)-1); W32((uint32_t)-1); W32((uint32_t)-1);
    W32(1);
    for (i = 0; i < 5; i++) W32(0);
    WP("synth.dpc"); W16(1); W32(0); WZ(12);
    W32(0); W32(0); W32(0); /* models, units_inc, time_limit */
    W32(2000); W32(2000); W32(0);
    for (i = 0; i < 6; i++) { W32((i % 2 == 0) ? 32000u : (uint32_t)-32000); W32(0); }
    WZ(48); /* atmosphere */
    WP(""); WP(""); WP(""); WP("");
    WZ(32); /* map_z */
    W32(2000); W32(2000); W32(0); W32(0); WP("");
    WZ(12);
    WP("Hello MCP"); WP(""); WP(""); WP(""); WP("");
    W32(0); W32(0); /* flags, counters */
    /* 1 trigger: unit 0 reaches nav 0 */
    W32(1);
    WP("Goal"); W32(1); W32(0); W32(4); W32(0); W32(0);
    /* 1 action: win mission */
    W32(1);
    WP("Win"); W32(0); W32(6); W32(0); W32(0); W32(0); W32(0);
    /* 1 nav at (0, 60, 0) */
    W32(1);
    WP("N0"); W32(0); W32(60); W32(0); W32(15); W32(20); W8(0);
    W32(0); /* objects */
    /* 1 player unit at (0, 0, 0) */
    W32(1);
    WP("Pilot"); W32(1); W32(5); WP("inf_ma.dpc"); W16(100); W32(0);
    W32(0); W32(0); W32(0); W32(0); W32(0); W32(0);
    W32(0); W8(0x21u); WZ(8);
    /* 1 order: Patrol & Evade over a point list holding N0, so N0 is in the
     * player's area list (player_spawn_finalize 0x482940) */
    W32(1);
    W32((uint32_t)-1); W32(0); W32(3); W32(1); W32(0); WZ(28);
    W32(0); /* pickups */

#undef W8
#undef W16
#undef W32
#undef WP
#undef WZ

    OW_ASSERT_EQ_SIZE(fwrite(buf, 1u, pos, fp), pos);
    fclose(fp);
}

static void json_escape_str(const char *src, char *dst, size_t cap)
{
    size_t o = 0u;
    if (src == NULL || dst == NULL || cap == 0u) return;
    while (*src != '\0' && o + 2u < cap) {
        if (*src == '\\' || *src == '"') {
            dst[o++] = '\\';
        }
        dst[o++] = *src++;
    }
    dst[o] = '\0';
}

static void test_mcp_protocol_and_synthetic_tools(void)
{
    const char *tmp_dir = getenv("OW_TEST_TEMP_DIR");
    char mis_path[512];
    char req[4096];
    char resp[65536];
    ow_mcp_server *srv;

    if (tmp_dir == NULL || tmp_dir[0] == '\0') {
        tmp_dir = ".";
    } else {
        (void)ow_mcp_mkdir(tmp_dir);
    }
    snprintf(mis_path, sizeof(mis_path), "%s/mcp_synth.mis", tmp_dir);
    write_synthetic_mis_file(mis_path);

    srv = ow_mcp_server_create(NULL);
    OW_ASSERT(srv != NULL);

    /* 1. initialize */
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(
        srv, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{}}",
        resp, sizeof(resp)), 1);
    OW_ASSERT(strstr(resp, "\"openoutwars-mcp\"") != NULL);
    OW_ASSERT(strstr(resp, "\"protocolVersion\":\"2024-11-05\"") != NULL);

    /* 2. notifications/initialized -> returns 0 (no reply) */
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(
        srv, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}",
        resp, sizeof(resp)), 0);

    /* 3. tools/list -> all 7 required tools present */
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(
        srv, "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\",\"params\":{}}",
        resp, sizeof(resp)), 1);
    OW_ASSERT(strstr(resp, "\"load_mission\"") != NULL);
    OW_ASSERT(strstr(resp, "\"step_frames\"") != NULL);
    OW_ASSERT(strstr(resp, "\"send_input\"") != NULL);
    OW_ASSERT(strstr(resp, "\"read_state\"") != NULL);
    OW_ASSERT(strstr(resp, "\"run_replay\"") != NULL);
    OW_ASSERT(strstr(resp, "\"capture_frame\"") != NULL);

    OW_ASSERT(strstr(resp, "\"compare_trace\"") != NULL);
    OW_ASSERT(strstr(resp, "\"detail\":{\"type\":\"string\",\"enum\":[\"low\",\"medium\",\"high\"]") != NULL);
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(
        srv, "{\"cmd\":\"compare_trace\",\"game_dir\":\".\",\"trace_path\":\"fake\",\"detail\":\"tiny\"}",
        resp, sizeof(resp)), 1);
    OW_ASSERT(strstr(resp, "detail must be") != NULL);
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(
        srv, "{\"cmd\":\"compare_trace\",\"game_dir\":\".\",\"trace_path\":\"fake\",\"continuous\":1}",
        resp, sizeof(resp)), 1);
    OW_ASSERT(strstr(resp, "continuous must be a boolean") != NULL);
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(
        srv, "{\"cmd\":\"compare_trace\"}", resp, sizeof(resp)), 1);
    OW_ASSERT(strstr(resp, "\"error\"") != NULL);
    OW_ASSERT(ow_mcp_server_game(srv) == NULL);
    {
        char esc[1024];
        json_escape_str(mis_path, esc, sizeof(esc));
        snprintf(req, sizeof req,
                 "{\"jsonrpc\":\"2.0\",\"id\":20,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"compare_trace\",\"arguments\":{"
                 "\"game_dir\":\".\",\"trace_path\":\"%s\"}}}", esc);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof resp), 1);
        OW_ASSERT(strstr(resp, "\"isError\":true") != NULL);
        OW_ASSERT(strstr(resp, "valid OWTR") != NULL);
        OW_ASSERT(ow_mcp_server_game(srv) == NULL);
    }

    /* 4. tools/call load_mission */
    {
        char esc_mis[1024];
        json_escape_str(mis_path, esc_mis, sizeof(esc_mis));
        snprintf(req, sizeof(req),
                 "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"load_mission\",\"arguments\":{"
                 "\"mission_name\":\"mcp_synth\",\"mission_file\":\"%s\",\"seed\":77,\"headless\":true,\"detail\":\"low\"}}}",
                 esc_mis);
    }
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
    OW_ASSERT(strstr(resp, "\"isError\":false") != NULL);
    OW_ASSERT(strstr(resp, "\"ok\":true") != NULL);

    OW_ASSERT(strstr(resp, "\"detail\":\"low\"") != NULL);
    OW_ASSERT_EQ_INT(ow_game_get_detail_level(ow_mcp_server_game(srv)), 0);
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv,
        "{\"cmd\":\"load_mission\",\"mission_name\":\"nosuch\",\"detail\":1}", resp, sizeof resp), 1);
    OW_ASSERT(strstr(resp, "detail must be") != NULL);
    OW_ASSERT_EQ_INT(ow_game_get_detail_level(ow_mcp_server_game(srv)), 0);

    /* Physical key names and numeric DIKs must give identical controls. */
    {
        char other[512];
        int k;
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv,
            "{\"cmd\":\"send_input\",\"keys\":[\"G\",\"PERIOD\",\"e\",\"COMMA\",\"X\"]}",
            resp, sizeof resp), 1);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv,
            "{\"cmd\":\"send_input\",\"keys\":[34,52,18,51,45]}", other, sizeof other), 1);
        OW_ASSERT_STREQ(resp, other);
        OW_ASSERT(strstr(resp, "\"actions\":549755998208") != NULL); /* bits 12, 14, 15, 17 and 39 */
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv,
            "{\"cmd\":\"send_input\",\"actions\":[\"glider\",\"aim_center\",\"weapon_next\","
            "\"weapon_prev\",\"remote_det\"]}", other, sizeof other), 1);
        OW_ASSERT_STREQ(resp, other);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv,
            "{\"cmd\":\"send_input\",\"keys\":[\"L\"]}", resp, sizeof resp), 1);
        OW_ASSERT(strstr(resp, "\"actions\":18014398509481984") != NULL);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv,
            "{\"cmd\":\"send_input\",\"actions\":[\"light\"]}", other, sizeof other), 1);
        OW_ASSERT_STREQ(resp, other);
        /* Each weapon by its number, and a key among the actions */
        for (k = 0; k < 12; k++) {
            char call[128], want[64];
            snprintf(call, sizeof call, "{\"cmd\":\"send_input\",\"actions\":[\"%s_%d\",\"SPACE\"]}",
                     k < 6 ? "weapon" : "fire_weapon", k % 6 + 1);
            snprintf(want, sizeof want, "\"actions\":%" PRIu64 ",\"mouse_dx\":0,\"mouse_dy\":0}",
                     OW_SIM_ACT_JUMP | (k < 6 ? OW_SIM_ACT_WEAPON(k) : OW_SIM_ACT_FIRE_WEAPON(k - 6)));
            OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, call, resp, sizeof resp), 1);
            OW_ASSERT(strstr(resp, want) != NULL);
        }
        /* All of them in one number, and the mouse to the nearest count */
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv,
            "{\"cmd\":\"send_input\",\"actions\":2199023255553,\"mouse_dx\":-1.6,\"mouse_dy\":3.4}", resp, sizeof resp), 1);
        OW_ASSERT(strstr(resp, "\"actions\":2199023255553,\"mouse_dx\":-2,\"mouse_dy\":3}") != NULL);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv,
            "{\"cmd\":\"send_input\",\"mouse_dx\":1e30,\"mouse_dy\":-1e30}", resp, sizeof resp), 1);
        OW_ASSERT(strstr(resp, "\"actions\":0,\"mouse_dx\":0,\"mouse_dy\":0}") != NULL);
        /* What there is not does nothing, and the answer names it. */
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv,
            "{\"cmd\":\"send_input\",\"actions\":[\"use\",\"jump\",\"re\\\"load\"],\"keys\":[\"W\",\"crouch_toggle\"]}",
            resp, sizeof resp), 1);
        OW_ASSERT(strstr(resp, ",\"unknown\":[\"use\",\"re\\\"load\",\"crouch_toggle\"]}") != NULL);
        OW_ASSERT(strstr(resp, "\"actions\":536870977,") != NULL); /* W and his jets: bits 0, 6 and 29 */
        /* the commands to the squad and the lock on a target, and their keys */
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv,
            "{\"cmd\":\"send_input\",\"actions\":[\"squad_menu\",\"squad_attack\",\"squad_hunt\",\"squad_rejoin\","
            "\"squad_hold\",\"squad_withdraw\",\"squad_fire\",\"lock_target\",\"unlock_target\"]}",
            resp, sizeof resp), 1);
        OW_ASSERT(strstr(resp, "\"actions\":535822336") != NULL); /* bits 20 to 28 */
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv,
            "{\"cmd\":\"send_input\",\"keys\":[\"C\",\"ENTER\",\"BACKSPACE\"]}", resp, sizeof resp), 1);
        OW_ASSERT(strstr(resp, "\"actions\":403701760") != NULL); /* 20, 27 and 28 */
    }

    /* 5. send_input + step_frames + read_state */
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(
        srv, "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\","
             "\"params\":{\"name\":\"send_input\",\"arguments\":{\"keys\":[\"W\"],\"mouse_dx\":0,\"mouse_dy\":0}}}",
        resp, sizeof(resp)), 1);
    OW_ASSERT(strstr(resp, "\"isError\":false") != NULL);

    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(
        srv, "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\","
             "\"params\":{\"name\":\"step_frames\",\"arguments\":{\"count\":80,\"dt_ms\":33}}}",
        resp, sizeof(resp)), 1);
    OW_ASSERT(strstr(resp, "\"victory\":true") != NULL);
    OW_ASSERT(strstr(resp, "\"mission_result\":4") != NULL);

    /* 6. Plain JSON control command (--json-control) */
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(
        srv, "{\"cmd\":\"read_state\"}", resp, sizeof(resp)), 1);
    OW_ASSERT(strstr(resp, "\"mission_result\":4") != NULL);
    OW_ASSERT(strstr(resp, "\"state_hash\":") != NULL);
    OW_ASSERT(strstr(resp, "\"target\":null,\"squad\":{\"members\":0,\"alive\":0,\"order\":\"rejoin\","
                           "\"cease_fire\":false,\"menu\":false}") != NULL);

    OW_ASSERT(strstr(resp, "\"lantern_on\":null") != NULL);

    /* 7. run_replay inline CSV */
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(
        srv, "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\","
             "\"params\":{\"name\":\"run_replay\",\"arguments\":{"
             "\"replay_csv\":\"frame,actions_hex,mouse_dx,mouse_dy,dt_ms\\n0,0x01,0,0,33\\n120,0x00,0,0,33\\n\","
             "\"seed\":77,\"detail\":\"medium\"}}}",
        resp, sizeof(resp)), 1);
    OW_ASSERT(strstr(resp, "\"victory\":true") != NULL);
    OW_ASSERT(strstr(resp, "\"detail\":\"medium\"") != NULL);
    OW_ASSERT_EQ_INT(ow_game_get_detail_level(ow_mcp_server_game(srv)), 1);
    OW_ASSERT(strstr(resp, "\"state_hash\":") != NULL);

    /* 8. Regression: run_replay huge frame cap (>100000) rejected immediately */
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(
        srv, "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\","
             "\"params\":{\"name\":\"run_replay\",\"arguments\":{"
             "\"replay_csv\":\"999999999999,0x01,0,0,33\\n\",\"seed\":77}}}",
        resp, sizeof(resp)), 1);
    OW_ASSERT(strstr(resp, "\"isError\":true") != NULL);

    /* 9. Regression: JSON \uXXXX escape decoding in string params */
    {
        char esc_mis[1024];
        json_escape_str(mis_path, esc_mis, sizeof(esc_mis));
        snprintf(req, sizeof(req),
                 "{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"load_mission\",\"arguments\":{"
                 "\"mission_name\":\"mcp_\\u0073ynth\",\"mission_file\":\"%s\",\"seed\":77,\"headless\":true}}}",
                 esc_mis);
    }
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
    OW_ASSERT(strstr(resp, "\"isError\":false") != NULL);
    OW_ASSERT(strstr(resp, "\"mission\":\"mcp_synth\"") != NULL);

    /* 10. Regression: invalid JSON-RPC id & truncated \u / \u0000 escapes (ASan-safe) */
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(
        srv, "{\"jsonrpc\":\"2.0\",\"id\":{\"bad\":1},\"method\":\"ping\"}",
        resp, sizeof(resp)), 1);
    OW_ASSERT(strstr(resp, "\"id\":null") != NULL);
    OW_ASSERT(strstr(resp, "-32600") != NULL);
    OW_ASSERT(strstr(resp, "\"bad\"") == NULL);
    {
        /* Tight heap-allocated buffers so ASan immediately flags any 1-byte over-read */
        static const char *const k_trunc_cases[] = {
            "{\"method\":\"\\u",
            "{\"method\":\"\\u12",
            "{\"id\":\"\\u",
            "{\"id\":\"\\u123",
            "{\"method\":\"\\u0000\"}",
            "{\"jsonrpc\":\"2.0\",\"id\":\"\\u0000\",\"method\":\"ping\"}"
        };
        size_t ci;
        for (ci = 0u; ci < sizeof(k_trunc_cases) / sizeof(k_trunc_cases[0]); ci++) {
            size_t slen = strlen(k_trunc_cases[ci]);
            char *tight = (char *)malloc(slen + 1u);
            OW_ASSERT(tight != NULL);
            memcpy(tight, k_trunc_cases[ci], slen + 1u);
            OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, tight, resp, sizeof(resp)), 1);
            OW_ASSERT(strstr(resp, "-32600") != NULL);
            free(tight);
        }
    }

    /* 11. Regression: capture_frame path sandboxing & dimension bounds */
    {
        char esc_tmp[1024];
        json_escape_str(tmp_dir, esc_tmp, sizeof(esc_tmp));
        /* Traversal with .. */
        snprintf(req, sizeof(req),
                 "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"capture_frame\",\"arguments\":{"
                 "\"out_png\":\"%s/sub/../pwned.png\"}}}", esc_tmp);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
        OW_ASSERT(strstr(resp, "\"isError\":true") != NULL);

        /* Non-.png extension */
        snprintf(req, sizeof(req),
                 "{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"capture_frame\",\"arguments\":{"
                 "\"out_png\":\"%s/pwned.txt\"}}}", esc_tmp);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
        OW_ASSERT(strstr(resp, "\"isError\":true") != NULL);

        /* .git segment */
        snprintf(req, sizeof(req),
                 "{\"jsonrpc\":\"2.0\",\"id\":11,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"capture_frame\",\"arguments\":{"
                 "\"out_png\":\"%s/.git/evil.png\"}}}", esc_tmp);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
        OW_ASSERT(strstr(resp, "\"isError\":true") != NULL);

        /* Huge / invalid dimensions */
        snprintf(req, sizeof(req),
                 "{\"jsonrpc\":\"2.0\",\"id\":12,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"capture_frame\",\"arguments\":{"
                 "\"out_png\":\"%s/huge.png\",\"width\":65536,\"height\":65536}}}", esc_tmp);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
        OW_ASSERT(strstr(resp, "\"isError\":true") != NULL);
    }

    /* 12. Regression: stdio Content-Type before Content-Length + oversized drain + UTF-8 byte count */
    {
        char in_path[512], out_path[512];
        FILE *fp_in, *fp_out;
        const char *msg1 = "{\"jsonrpc\":\"2.0\",\"id\":\"utf8-caf\\u00e9\",\"method\":\"ping\"}";
        const char *msg2 = "{\"jsonrpc\":\"2.0\",\"id\":99,\"method\":\"ping\"}";
        char *out_buf;
        size_t out_n;

        snprintf(in_path, sizeof(in_path), "%s/mcp_stdio_in.bin", tmp_dir);
        snprintf(out_path, sizeof(out_path), "%s/mcp_stdio_out.bin", tmp_dir);
        fp_in = fopen(in_path, "wb");
        OW_ASSERT(fp_in != NULL);

        /* Frame 1: Content-Type header BEFORE Content-Length (case-mixed) */
        fprintf(fp_in, "Content-Type: application/vscode-jsonrpc; charset=utf-8\r\n"
                       "content-length: %lu\r\n\r\n%s",
                (unsigned long)strlen(msg1), msg1);

        /* Frame 2: Oversized payload (70000 bytes) that must be drained without desync */
        fprintf(fp_in, "Content-Length: 70000\r\n\r\n");
        {
            char pad[1000];
            int k;
            memset(pad, ' ', sizeof(pad));
            for (k = 0; k < 70; k++) {
                OW_ASSERT_EQ_SIZE(fwrite(pad, 1u, sizeof(pad), fp_in), sizeof(pad));
            }
        }

        /* Frame 2b: Trailing garbage in Content-Length header rejected cleanly */
        fprintf(fp_in, "Content-Length: 10abc\r\n\r\n");

        /* Frame 3: Valid framed ping after oversized frame */
        fprintf(fp_in, "Content-Length: %lu\r\n\r\n%s",
                (unsigned long)strlen(msg2), msg2);
        fclose(fp_in);

        fp_in  = fopen(in_path, "rb");
        fp_out = fopen(out_path, "wb");
        OW_ASSERT(fp_in != NULL && fp_out != NULL);
        OW_ASSERT_EQ_INT(ow_mcp_server_run_stdio(srv, fp_in, fp_out), 0);
        fclose(fp_in);
        fclose(fp_out);

        fp_out = fopen(out_path, "rb");
        OW_ASSERT(fp_out != NULL);
        out_buf = (char *)calloc(1u, 16384u);
        OW_ASSERT(out_buf != NULL);
        out_n = fread(out_buf, 1u, 16383u, fp_out);
        fclose(fp_out);
        out_buf[out_n] = '\0';

        /* Must start with Content-Length: (zero stray unframed errors!) */
        OW_ASSERT(strncmp(out_buf, "Content-Length: ", 16u) == 0);
        OW_ASSERT(strstr(out_buf, "\"id\":\"utf8-caf\\u00e9\",\"result\":{}") != NULL);
        OW_ASSERT(strstr(out_buf, "message too large") != NULL);
        OW_ASSERT(strstr(out_buf, "missing or invalid Content-Length") != NULL);
        OW_ASSERT(strstr(out_buf, "\"id\":99,\"result\":{}") != NULL);

        free(out_buf);
        (void)remove(in_path);
        (void)remove(out_path);
    }

    ow_mcp_server_destroy(srv);
    (void)remove(mis_path);
}

#ifdef OW_TEST_TRACES_DIR
/* The beginning of a recording that says which level of detail it was, once
 * with the call going by that and once with a level of its own */
static void test_recorded_detail(ow_mcp_server *srv, const char *game_dir)
{
    static const char path[] = "test_mcp_detail.owtr";
    static char line[65536], req[4096], resp[65536];
    FILE *from = fopen(OW_TEST_TRACES_DIR "/Jug01_idle.owtr", "rb"), *to = fopen(path, "wb");
    int ticks = 0;
    OW_ASSERT(from != NULL && to != NULL);
    while (ticks < 30 && fgets(line, sizeof line, from) != NULL) {
        line[strcspn(line, "\r\n")] = '\0';
        fprintf(to, "%s%s\n", line, strncmp(line, "OWTR", 4u) == 0 ? " detail=0" : "");
        ticks += line[0] == 'T';
    }
    fclose(from);
    OW_ASSERT_EQ_INT(fclose(to), 0);
    snprintf(req, sizeof req, "{\"cmd\":\"compare_trace\",\"game_dir\":\"%s\",\"trace_path\":\"%s\"}", game_dir, path);
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof resp), 1);
    OW_ASSERT(strstr(resp, "\"detail\":\"low\"") != NULL);
    OW_ASSERT(strstr(resp, "\"ticks_compared\":30") != NULL);
    snprintf(req, sizeof req, "{\"cmd\":\"compare_trace\",\"game_dir\":\"%s\",\"trace_path\":\"%s\",\"detail\":\"high\"}",
             game_dir, path);
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof resp), 1);
    OW_ASSERT(strstr(resp, "\"detail\":\"high\"") != NULL);
    OW_ASSERT(strstr(resp, "\"matched\":true") != NULL);
    (void)remove(path);
}
#endif

static void test_mcp_real_gog_mik01_and_capture(void)
{
    const char *game_dir_env = getenv("OW_TEST_GAME_DIR");
    const char *cap_dir_env  = getenv("OW_CAPTURE_DIR");
    char saved_game_dir[1024] = "";
    char saved_cap_dir[1024]  = "";
    ow_mcp_server *srv;
    char req[4096];
    char resp1[65536];
    char resp2[65536];

    if (game_dir_env == NULL || game_dir_env[0] == '\0') {
        printf("SKIP test_mcp_real_gog_mik01_and_capture (OW_TEST_GAME_DIR unset)\n");
        return;
    }
    snprintf(saved_game_dir, sizeof(saved_game_dir), "%s", game_dir_env);
    if (cap_dir_env != NULL && cap_dir_env[0] != '\0') {
        snprintf(saved_cap_dir, sizeof(saved_cap_dir), "%s", cap_dir_env);
    }

    srv = ow_mcp_server_create(NULL);
    OW_ASSERT(srv != NULL);

    {
        char esc_dir[2048];
        json_escape_str(saved_game_dir, esc_dir, sizeof(esc_dir));
        /* Key and action reach the same lantern. Holding the button cannot
         * toggle it again before it has been released. */
        snprintf(req, sizeof req,
                 "{\"cmd\":\"load_mission\",\"game_dir\":\"%s\",\"mission_name\":\"Anub04\",\"detail\":\"low\"}",
                 esc_dir);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp1, sizeof resp1), 1);
        OW_ASSERT(strstr(resp1, "\"detail\":\"low\"") != NULL);
        {
            static const char *inputs[] = {"{}", "{\"keys\":[\"L\"]}", "{\"keys\":[\"L\"]}",
                                           "{}", "{\"actions\":[\"light\"]}"};
            int i;
            for (i = 0; i < 5; ++i) {
                snprintf(req, sizeof req,
                         "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":\"tools/call\","
                         "\"params\":{\"name\":\"send_input\",\"arguments\":%s}}", inputs[i]);
                OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp1, sizeof resp1), 1);
                OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv,
                    "{\"cmd\":\"step_frames\",\"count\":1}", resp1, sizeof resp1), 1);
                OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv,
                    "{\"cmd\":\"read_state\"}", resp1, sizeof resp1), 1);
                OW_ASSERT(strstr(resp1, i == 0 || i == 4 ? "\"lantern_on\":true" : "\"lantern_on\":false") != NULL);
            }
        }
        snprintf(req, sizeof(req),
                 "{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"load_mission\",\"arguments\":{"
                 "\"game_dir\":\"%s\",\"mission_name\":\"Mik01\",\"seed\":42,\"headless\":true}}}",
                 esc_dir);
    }
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp1, sizeof(resp1)), 1);
    OW_ASSERT(strstr(resp1, "\"isError\":false") != NULL);
    OW_ASSERT(strstr(resp1, "\"environment\":\"mik01.dpc\"") != NULL);
    OW_ASSERT(strstr(resp1, "\"detail\":\"high\"") != NULL);

#ifdef OW_TEST_TRACES_DIR
    /* Comparing another mission must preserve the loaded game and input. */
    {
        char esc[2048], path[1536];
        ow_game *active = ow_mcp_server_game(srv);
        json_escape_str(saved_game_dir, esc, sizeof esc);
        json_escape_str(OW_TEST_TRACES_DIR "/Jug01_idle.owtr", path, sizeof path);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv,
            "{\"cmd\":\"send_input\",\"keys\":[\"W\"]}", resp1, sizeof resp1), 1);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv,
            "{\"cmd\":\"read_state\"}", resp1, sizeof resp1), 1);
        OW_ASSERT(strstr(resp1, "\"rng_state\":") != NULL);
        OW_ASSERT(strstr(resp1, "\"type_id\":5012") != NULL);
        OW_ASSERT(strstr(resp1, "\"active_order\":") != NULL);
        OW_ASSERT(strstr(resp1, "\"lod_materialized\":") != NULL);
        snprintf(req, sizeof req,
                 "{\"jsonrpc\":\"2.0\",\"id\":21,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"compare_trace\",\"arguments\":{"
                 "\"game_dir\":\"%s\",\"trace_path\":\"%s\"}}}", esc, path);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp2, sizeof resp2), 1);
        OW_ASSERT(strstr(resp2, "\"isError\":false") != NULL);
        OW_ASSERT(strstr(resp2, "\"ticks_compared\":900") != NULL);
        OW_ASSERT(strstr(resp2, "\"matched\":true") != NULL);
        OW_ASSERT(strstr(resp2, "\"synchronized_ticks\":900") != NULL);
        OW_ASSERT(strstr(resp2, "\"next_starts\":899") != NULL);
        OW_ASSERT(strstr(resp2, "\"draws\":267,\"rng\":\"match\"") != NULL);
        OW_ASSERT(strstr(resp2, "\"draws\":{\"first_div\":-1,\"alike\":899}") != NULL);
        snprintf(req, sizeof req,
                 "{\"cmd\":\"compare_trace\",\"game_dir\":\"%s\",\"trace_path\":\"%s\","
                 "\"continuous\":true,\"detail\":\"medium\"}", esc, path);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp2, sizeof resp2), 1);
        OW_ASSERT(strstr(resp2, "\"synchronized_ticks\":1,") != NULL);
        OW_ASSERT(strstr(resp2, "\"continuous\":true") != NULL);
        OW_ASSERT(strstr(resp2, "\"detail\":\"medium\"") != NULL);
        /* Negative control. Medium uses fewer draws than this high-detail
         * recording. Even a bad comparison must leave our Mik01 untouched. */
        OW_ASSERT(strstr(resp2, "\"matched\":false") != NULL);
        OW_ASSERT(strstr(resp2, "\"first_div_tick\":839,") != NULL);
        OW_ASSERT(strstr(resp2, "\"first_div\":820") != NULL);
        OW_ASSERT_EQ_INT(ow_game_get_detail_level(active), 2);
        snprintf(req, sizeof req,
                 "{\"cmd\":\"compare_trace\",\"game_dir\":\"%s\",\"trace_path\":\"%s\","
                 "\"continuous\":true}", esc, path);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp2, sizeof resp2), 1);
        OW_ASSERT(strstr(resp2, "\"synchronized_ticks\":1,") != NULL);
        OW_ASSERT(strstr(resp2, "\"continuous\":true") != NULL);
        OW_ASSERT(strstr(resp2, "\"detail\":\"high\"") != NULL);
        OW_ASSERT(strstr(resp2, "\"matched\":true") != NULL);
        OW_ASSERT(strstr(resp2, "\"alike\":899") != NULL);
        /* A recording can say at which detail it was played. */
        test_recorded_detail(srv, esc);
        OW_ASSERT(ow_mcp_server_game(srv) == active);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv,
            "{\"cmd\":\"read_state\"}", resp2, sizeof resp2), 1);
        OW_ASSERT_STREQ(resp1, resp2);
    }
#endif

    /* Run Mik01 victory replay twice via MCP and assert identical responses */
    snprintf(req, sizeof(req),
             "{\"jsonrpc\":\"2.0\",\"id\":11,\"method\":\"tools/call\","
             "\"params\":{\"name\":\"run_replay\",\"arguments\":{"
             "\"replay_csv\":\"frame,actions_hex,mouse_dx,mouse_dy,dt_ms\\n0,0x01,827,0,33\\n160,0x01,-316,0,33\\n161,0x01,0,0,33\\n1320,0x01,512,0,33\\n1321,0x01,0,0,33\\n1800,0x00,0,0,33\\n\","
             "\"seed\":42}}}");
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp1, sizeof(resp1)), 1);
    OW_ASSERT(strstr(resp1, "\"victory\":true") != NULL);
    OW_ASSERT(strstr(resp1, "\"mission_result\":4") != NULL);

    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp2, sizeof(resp2)), 1);
    OW_ASSERT_STREQ(resp1, resp2);

#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    if (saved_cap_dir[0] != '\0') {
        const char *active_cap = saved_cap_dir;
        char png_path[1100];
        char esc_png[2200];
#if !defined(_WIN32)
        char tmp_cap_tmpl[] = "/tmp/ow-mcp-cap-XXXXXX";
        int  used_tmp_cap = 0;
        if (test_dir_is_inside_git(saved_cap_dir)) {
            char *created = mkdtemp(tmp_cap_tmpl);
            OW_ASSERT(created != NULL);
            active_cap = created;
            used_tmp_cap = 1;
            (void)setenv("OW_CAPTURE_DIR", active_cap, 1);
        } else {
            (void)ow_mcp_mkdir(saved_cap_dir);
        }
#else
        (void)ow_mcp_mkdir(saved_cap_dir);
#endif
        snprintf(png_path, sizeof(png_path), "%s/mcp_mik01_d3d.png", active_cap);
        json_escape_str(png_path, esc_png, sizeof(esc_png));
        snprintf(req, sizeof(req),
                 "{\"jsonrpc\":\"2.0\",\"id\":12,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"capture_frame\",\"arguments\":{"
                 "\"out_png\":\"%s\",\"visual_mode\":\"enhanced\"}}}",
                 esc_png);
        {
            int32_t mode_before = ow_game_get_visual_mode(ow_mcp_server_game(srv));
            OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp1, sizeof(resp1)), 1);
            OW_ASSERT(strstr(resp1, "\"isError\":false") != NULL);
            OW_ASSERT(strstr(resp1, "\"sha256\":") != NULL);
            /* Regression: capture_frame must restore prior visual_mode after completion */
            OW_ASSERT_EQ_INT(ow_game_get_visual_mode(ow_mcp_server_game(srv)), mode_before);
        }

        /* Regression: reject writing inside read-only game_dir */
        {
            char evil_in_game[1100], esc_evil[2200];
            snprintf(evil_in_game, sizeof(evil_in_game), "%s/evil_mcp.png", saved_game_dir);
            json_escape_str(evil_in_game, esc_evil, sizeof(esc_evil));
            snprintf(req, sizeof(req),
                     "{\"jsonrpc\":\"2.0\",\"id\":13,\"method\":\"tools/call\","
                     "\"params\":{\"name\":\"capture_frame\",\"arguments\":{"
                     "\"out_png\":\"%s\"}}}",
                     esc_evil);
            OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp1, sizeof(resp1)), 1);
            OW_ASSERT(strstr(resp1, "\"isError\":true") != NULL);
        }

#if !defined(_WIN32)
        /* Regression: reject dangling symlink escaping OW_CAPTURE_DIR & existing symlink to non-.png */
        {
            const char *tmp_dir = getenv("OW_TEST_TEMP_DIR");
            char outside_txt[1100], dangling_link[1100];
            char inside_txt[1100], txt_link[1100];
            char esc_link[2200];
            FILE *fp;
            char check_buf[16];

            if (tmp_dir == NULL || tmp_dir[0] == '\0') tmp_dir = "/tmp";
            (void)ow_mcp_mkdir(tmp_dir);
            snprintf(outside_txt,   sizeof(outside_txt),   "%s/escaped_outside.txt", tmp_dir);
            snprintf(dangling_link, sizeof(dangling_link), "%s/dangling_escape.png", active_cap);
            snprintf(inside_txt,    sizeof(inside_txt),    "%s/do_not_overwrite.txt", active_cap);
            snprintf(txt_link,      sizeof(txt_link),      "%s/link_to_txt.png", active_cap);

            (void)remove(outside_txt);
            (void)remove(dangling_link);
            (void)remove(txt_link);

            /* Dangling symlink -> outside target */
            OW_ASSERT_EQ_INT(symlink(outside_txt, dangling_link), 0);
            json_escape_str(dangling_link, esc_link, sizeof(esc_link));
            snprintf(req, sizeof(req),
                     "{\"jsonrpc\":\"2.0\",\"id\":14,\"method\":\"tools/call\","
                     "\"params\":{\"name\":\"capture_frame\",\"arguments\":{"
                     "\"out_png\":\"%s\"}}}", esc_link);
            OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp1, sizeof(resp1)), 1);
            OW_ASSERT(strstr(resp1, "\"isError\":true") != NULL);
            OW_ASSERT(fopen(outside_txt, "rb") == NULL);

            /* Existing symlink -> non-.png inside active_cap */
            fp = fopen(inside_txt, "wb");
            OW_ASSERT(fp != NULL);
            fputs("SAFE", fp);
            fclose(fp);
            OW_ASSERT_EQ_INT(symlink(inside_txt, txt_link), 0);
            json_escape_str(txt_link, esc_link, sizeof(esc_link));
            snprintf(req, sizeof(req),
                     "{\"jsonrpc\":\"2.0\",\"id\":15,\"method\":\"tools/call\","
                     "\"params\":{\"name\":\"capture_frame\",\"arguments\":{"
                     "\"out_png\":\"%s\"}}}", esc_link);
            OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp1, sizeof(resp1)), 1);
            OW_ASSERT(strstr(resp1, "\"isError\":true") != NULL);

            /* Verify inside_txt was NOT overwritten */
            fp = fopen(inside_txt, "rb");
            OW_ASSERT(fp != NULL);
            memset(check_buf, 0, sizeof(check_buf));
            OW_ASSERT_EQ_SIZE(fread(check_buf, 1u, 4u, fp), 4u);
            fclose(fp);
            OW_ASSERT_STREQ(check_buf, "SAFE");

            (void)remove(dangling_link);
            (void)remove(txt_link);
            (void)remove(inside_txt);
        }
        if (used_tmp_cap) {
            (void)remove(png_path);
            OW_ASSERT_EQ_INT(rmdir(active_cap), 0);
            (void)setenv("OW_CAPTURE_DIR", saved_cap_dir, 1);
        }
#endif
    }
#endif

    ow_mcp_server_destroy(srv);
}

static void test_mcp_security_hardening_regressions(void)
{
    const char *tmp_base = getenv("OW_TEST_TEMP_DIR");
    const char *orig_cap = getenv("OW_CAPTURE_DIR");
    char saved_cap[512] = "";
    char base_dir[512];
    char mis_path[600];
    char req[4096];
    char resp[65536];
    ow_mcp_server *srv;

    if (orig_cap != NULL) {
        snprintf(saved_cap, sizeof(saved_cap), "%s", orig_cap);
    }
    if (tmp_base == NULL || tmp_base[0] == '\0') {
        tmp_base = "/tmp";
    }
    (void)ow_mcp_mkdir(tmp_base);
    snprintf(base_dir, sizeof(base_dir), "%s/mcp_sec_audit", tmp_base);
    (void)ow_mcp_mkdir(base_dir);
    snprintf(mis_path, sizeof(mis_path), "%s/sec_synth.mis", base_dir);
    write_synthetic_mis_file(mis_path);

    srv = ow_mcp_server_create(NULL);
    OW_ASSERT(srv != NULL);

    /* 1. load_mission MUST force headless=true even if caller passes headless=false */
    {
        char esc_mis[1024];
        json_escape_str(mis_path, esc_mis, sizeof(esc_mis));
        snprintf(req, sizeof(req),
                 "{\"jsonrpc\":\"2.0\",\"id\":101,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"load_mission\",\"arguments\":{"
                 "\"mission_name\":\"sec_synth\",\"mission_file\":\"%s\",\"seed\":1,\"headless\":false}}}",
                 esc_mis);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
        OW_ASSERT(strstr(resp, "\"isError\":false") != NULL);
        OW_ASSERT(strstr(resp, "\"headless\":true") != NULL);
    }

#if !defined(_WIN32)
    /* Create an isolated temp directory strictly OUTSIDE any git repo (even when
     * CMake builds in-tree like GitHub Actions' `build/`), so default capture sandbox
     * and synthetic `.git` worktree tests are not masked by the repo's own `.git`. */
    {
        char sec_tmp_tmpl[] = "/tmp/ow-mcp-sec-XXXXXX";
        char *sec_tmp = mkdtemp(sec_tmp_tmpl);
        OW_ASSERT(sec_tmp != NULL);

        /* 2. When OW_CAPTURE_DIR is unset, capture_frame MUST enforce a per-UID 0700
         *    default temp sandbox: reject paths outside it, reject pre-existing 0777 /
         *    group-accessible / symlink squatted sandbox dirs, and accept a clean 0700 dir. */
        {
            const char *orig_tmpdir = getenv("TMPDIR");
            char saved_tmpdir[512] = "";
            char isolated_tmp[128], uid_sandbox[256], squat_target[256];
            char outside_png[128], inside_png[320], esc_path[1536];
            struct stat st;

            if (orig_tmpdir != NULL) {
                snprintf(saved_tmpdir, sizeof(saved_tmpdir), "%s", orig_tmpdir);
            }
            (void)unsetenv("OW_CAPTURE_DIR");

            snprintf(isolated_tmp, sizeof(isolated_tmp), "%s/isolated_tmpdir", sec_tmp);
            snprintf(uid_sandbox, sizeof(uid_sandbox), "%s/openoutwars-mcp-captures-%lu",
                     isolated_tmp, (unsigned long)geteuid());
            snprintf(squat_target, sizeof(squat_target), "%s/squat_real_dir", isolated_tmp);
            snprintf(inside_png, sizeof(inside_png), "%s/shot.png", uid_sandbox);
            (void)ow_mcp_mkdir(isolated_tmp);
            (void)setenv("TMPDIR", isolated_tmp, 1);

            /* 2a. Pre-existing 0777 default sandbox dir MUST be rejected (multi-user /tmp squat) */
            (void)unlink(uid_sandbox);
            (void)rmdir(uid_sandbox);
            OW_ASSERT_EQ_INT(mkdir(uid_sandbox, 0777), 0);
            OW_ASSERT_EQ_INT(chmod(uid_sandbox, 0777), 0);
            (void)remove(inside_png);
            json_escape_str(inside_png, esc_path, sizeof(esc_path));
            snprintf(req, sizeof(req),
                     "{\"jsonrpc\":\"2.0\",\"id\":1021,\"method\":\"tools/call\","
                     "\"params\":{\"name\":\"capture_frame\",\"arguments\":{"
                     "\"out_png\":\"%s\",\"visual_mode\":\"__probe_invalid__\"}}}",
                     esc_path);
            OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
            OW_ASSERT(strstr(resp, "\"isError\":true") != NULL);
            OW_ASSERT(strstr(resp, "default capture sandbox") != NULL);
            OW_ASSERT(strstr(resp, "invalid visual_mode") == NULL);
            OW_ASSERT(fopen(inside_png, "rb") == NULL);

            /* 2b. Group-readable 0750 default sandbox dir MUST also be rejected */
            OW_ASSERT_EQ_INT(chmod(uid_sandbox, 0750), 0);
            OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
            OW_ASSERT(strstr(resp, "\"isError\":true") != NULL);
            OW_ASSERT(strstr(resp, "default capture sandbox") != NULL);
            OW_ASSERT(strstr(resp, "invalid visual_mode") == NULL);

            /* 2c. Pre-existing symlink at UID sandbox path MUST be rejected */
            OW_ASSERT_EQ_INT(rmdir(uid_sandbox), 0);
            (void)mkdir(squat_target, 0700);
            OW_ASSERT_EQ_INT(symlink(squat_target, uid_sandbox), 0);
            OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
            OW_ASSERT(strstr(resp, "\"isError\":true") != NULL);
            OW_ASSERT(strstr(resp, "default capture sandbox") != NULL);
            OW_ASSERT(strstr(resp, "invalid visual_mode") == NULL);
            OW_ASSERT_EQ_INT(unlink(uid_sandbox), 0);
            OW_ASSERT_EQ_INT(rmdir(squat_target), 0);

            /* 2d. Arbitrary path outside default sandbox MUST be rejected (and sandbox created 0700) */
            snprintf(outside_png, sizeof(outside_png), "%s/outside_default_sandbox.png", sec_tmp);
            (void)remove(outside_png);
            json_escape_str(outside_png, esc_path, sizeof(esc_path));
            snprintf(req, sizeof(req),
                     "{\"jsonrpc\":\"2.0\",\"id\":102,\"method\":\"tools/call\","
                     "\"params\":{\"name\":\"capture_frame\",\"arguments\":{\"out_png\":\"%s\"}}}",
                     esc_path);
            OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
            OW_ASSERT(strstr(resp, "\"isError\":true") != NULL);
            OW_ASSERT(strstr(resp, "sandbox") != NULL);
            OW_ASSERT(fopen(outside_png, "rb") == NULL);
            OW_ASSERT_EQ_INT(lstat(uid_sandbox, &st), 0);
            OW_ASSERT(S_ISDIR(st.st_mode));
            OW_ASSERT_EQ_INT((int)st.st_uid, (int)geteuid());
            OW_ASSERT_EQ_INT((int)(st.st_mode & 0077), 0);

            /* 2e. Path inside clean UID-scoped 0700 default sandbox passes path validation */
            json_escape_str(inside_png, esc_path, sizeof(esc_path));
            snprintf(req, sizeof(req),
                     "{\"jsonrpc\":\"2.0\",\"id\":1022,\"method\":\"tools/call\","
                     "\"params\":{\"name\":\"capture_frame\",\"arguments\":{"
                     "\"out_png\":\"%s\",\"visual_mode\":\"__probe_invalid__\"}}}",
                     esc_path);
            OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
            OW_ASSERT(strstr(resp, "\"isError\":true") != NULL);
            OW_ASSERT(strstr(resp, "invalid visual_mode") != NULL);

            (void)remove(outside_png);
            OW_ASSERT_EQ_INT(rmdir(uid_sandbox), 0);
            OW_ASSERT_EQ_INT(rmdir(isolated_tmp), 0);
            if (saved_tmpdir[0] != '\0') {
                (void)setenv("TMPDIR", saved_tmpdir, 1);
            } else {
                (void)unsetenv("TMPDIR");
            }
        }

        /* 3. Ancestor .git worktree walk blocks capture inside ANY git repo or worktree
         *    (both .git file worktree pointers AND .git directories), even if OW_CAPTURE_DIR points inside! */
        {
            char wt_root[128], wt_git[256], wt_docs[256], wt_png[320], esc_png[1024];
            FILE *gf;
            snprintf(wt_root, sizeof(wt_root), "%s/fake_git_worktree", sec_tmp);
            snprintf(wt_git,  sizeof(wt_git),  "%s/.git", wt_root);
            snprintf(wt_docs, sizeof(wt_docs), "%s/docs", wt_root);
            snprintf(wt_png,  sizeof(wt_png),  "%s/shot.png", wt_docs);
            (void)ow_mcp_mkdir(wt_root);
            (void)ow_mcp_mkdir(wt_docs);
            gf = fopen(wt_git, "wb");
            OW_ASSERT(gf != NULL);
            fputs("gitdir: /nonexistent/.git/worktrees/test\n", gf);
            fclose(gf);

            (void)setenv("OW_CAPTURE_DIR", wt_docs, 1);
            json_escape_str(wt_png, esc_png, sizeof(esc_png));
            snprintf(req, sizeof(req),
                     "{\"jsonrpc\":\"2.0\",\"id\":103,\"method\":\"tools/call\","
                     "\"params\":{\"name\":\"capture_frame\",\"arguments\":{\"out_png\":\"%s\"}}}",
                     esc_png);
            OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
            OW_ASSERT(strstr(resp, "\"isError\":true") != NULL);
            OW_ASSERT(strstr(resp, "git worktree") != NULL);
            OW_ASSERT(fopen(wt_png, "rb") == NULL);

            (void)remove(wt_git);
            (void)rmdir(wt_docs);
            (void)rmdir(wt_root);
        }

        /* 4. DOS reserved filename stem (CON.png / NUL.png) rejected */
        {
            char dos_png[128], esc_dos[1024];
            (void)setenv("OW_CAPTURE_DIR", sec_tmp, 1);
            snprintf(dos_png, sizeof(dos_png), "%s/CON.png", sec_tmp);
            json_escape_str(dos_png, esc_dos, sizeof(esc_dos));
            snprintf(req, sizeof(req),
                     "{\"jsonrpc\":\"2.0\",\"id\":104,\"method\":\"tools/call\","
                     "\"params\":{\"name\":\"capture_frame\",\"arguments\":{\"out_png\":\"%s\"}}}",
                     esc_dos);
            OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
            OW_ASSERT(strstr(resp, "\"isError\":true") != NULL);
        }

        OW_ASSERT_EQ_INT(rmdir(sec_tmp), 0);
    }

    /* 5. FIFO deadlock prevention on load_mission (mission_file) & run_replay (replay_csv is_path) */
    {
        char fifo_mis[640], fifo_csv[640], esc_fifo[1024];
        snprintf(fifo_mis, sizeof(fifo_mis), "%s/trap_mis.fifo", base_dir);
        snprintf(fifo_csv, sizeof(fifo_csv), "%s/trap_csv.fifo", base_dir);
        (void)unlink(fifo_mis);
        (void)unlink(fifo_csv);
        OW_ASSERT_EQ_INT(mkfifo(fifo_mis, 0600), 0);
        OW_ASSERT_EQ_INT(mkfifo(fifo_csv, 0600), 0);

        json_escape_str(fifo_mis, esc_fifo, sizeof(esc_fifo));
        snprintf(req, sizeof(req),
                 "{\"jsonrpc\":\"2.0\",\"id\":105,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"load_mission\",\"arguments\":{"
                 "\"mission_name\":\"trap\",\"mission_file\":\"%s\"}}}", esc_fifo);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
        OW_ASSERT(strstr(resp, "\"isError\":true") != NULL);

        json_escape_str(fifo_csv, esc_fifo, sizeof(esc_fifo));
        snprintf(req, sizeof(req),
                 "{\"jsonrpc\":\"2.0\",\"id\":106,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"run_replay\",\"arguments\":{"
                 "\"replay_csv\":\"%s\",\"is_path\":true}}}", esc_fifo);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
        OW_ASSERT(strstr(resp, "\"isError\":true") != NULL);

        (void)unlink(fifo_mis);
        (void)unlink(fifo_csv);
    }

    /* 6. ow_vfs scan_directory uses lstat() to skip symlink cycles and outside-file symlinks */
    {
        char vfs_root[600], real_file[640], outside_file[640], sym_file[640], sym_loop[640];
        FILE *fp;
        ow_vfs *vfs = NULL;

        snprintf(vfs_root,     sizeof(vfs_root),     "%s/vfs_sym_test", base_dir);
        snprintf(real_file,    sizeof(real_file),    "%s/real.txt", vfs_root);
        snprintf(outside_file, sizeof(outside_file), "%s/outside_secret.txt", base_dir);
        snprintf(sym_file,     sizeof(sym_file),     "%s/escape.txt", vfs_root);
        snprintf(sym_loop,     sizeof(sym_loop),     "%s/loop_dir", vfs_root);
        (void)ow_mcp_mkdir(vfs_root);

        fp = fopen(real_file, "wb"); OW_ASSERT(fp != NULL); fputs("OK", fp); fclose(fp);
        fp = fopen(outside_file, "wb"); OW_ASSERT(fp != NULL); fputs("SECRET", fp); fclose(fp);
        (void)unlink(sym_file);
        (void)unlink(sym_loop);
        OW_ASSERT_EQ_INT(symlink(outside_file, sym_file), 0);
        OW_ASSERT_EQ_INT(symlink(vfs_root, sym_loop), 0);

        OW_ASSERT_EQ_INT(ow_vfs_mount(&vfs, vfs_root, NULL), OW_VFS_OK);
        OW_ASSERT_EQ_SIZE(ow_vfs_base_file_count(vfs), 1u); /* Only real.txt; symlinks skipped cleanly */
        OW_ASSERT(!ow_vfs_exists(vfs, "escape.txt"));
        OW_ASSERT(ow_vfs_exists(vfs, "real.txt"));
        ow_vfs_unmount(vfs);

        (void)unlink(sym_file);
        (void)unlink(sym_loop);
        (void)remove(real_file);
        (void)remove(outside_file);
        (void)rmdir(vfs_root);
    }

#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    /* 7. Atomic PNG write rejects symlink targets without clobbering victim & returns exact SHA-256 */
    {
        uint8_t rgba[4 * 4 * 4];
        char ok_png[640], victim_txt[640], sym_png[640];
        char sha_out[OW_SHA256_HEX_SIZE];
        char sha_disk[OW_SHA256_HEX_SIZE];
        FILE *fp;
        uint8_t *disk = NULL;
        size_t dlen;
        char vbuf[16];

        memset(rgba, 0xA5, sizeof(rgba));
        snprintf(ok_png,     sizeof(ok_png),     "%s/atomic_ok.png", base_dir);
        snprintf(victim_txt, sizeof(victim_txt), "%s/png_victim.txt", base_dir);
        snprintf(sym_png,    sizeof(sym_png),    "%s/atomic_sym.png", base_dir);
        (void)remove(ok_png);
        (void)unlink(sym_png);

        memset(sha_out, 0, sizeof(sha_out));
        OW_ASSERT_EQ_INT(ow_png_write_rgba_atomic(ok_png, 4u, 4u, rgba, sha_out), 0);
        OW_ASSERT_EQ_SIZE(strlen(sha_out), 64u);

        fp = fopen(ok_png, "rb");
        OW_ASSERT(fp != NULL);
        disk = (uint8_t *)malloc(65536u);
        OW_ASSERT(disk != NULL);
        dlen = fread(disk, 1u, 65536u, fp);
        fclose(fp);
        OW_ASSERT(dlen > 8u);
        ow_sha256_hex(disk, dlen, sha_disk);
        OW_ASSERT_STREQ(sha_out, sha_disk);
        free(disk);
        (void)remove(ok_png);

        fp = fopen(victim_txt, "wb"); OW_ASSERT(fp != NULL); fputs("INTACT", fp); fclose(fp);
        OW_ASSERT_EQ_INT(symlink(victim_txt, sym_png), 0);
        OW_ASSERT(ow_png_write_rgba_atomic(sym_png, 4u, 4u, rgba, sha_out) != 0);
        fp = fopen(victim_txt, "rb");
        OW_ASSERT(fp != NULL);
        memset(vbuf, 0, sizeof(vbuf));
        OW_ASSERT_EQ_SIZE(fread(vbuf, 1u, 6u, fp), 6u);
        fclose(fp);
        OW_ASSERT_STREQ(vbuf, "INTACT");
        (void)unlink(sym_png);
        (void)remove(victim_txt);
    }
#endif

    if (saved_cap[0] != '\0') {
        (void)setenv("OW_CAPTURE_DIR", saved_cap, 1);
    } else {
        (void)unsetenv("OW_CAPTURE_DIR");
    }
#endif

    ow_mcp_server_destroy(srv);
    (void)remove(mis_path);
}

int main(void)
{
    OW_RUN_TEST(test_mcp_protocol_and_synthetic_tools);
    OW_RUN_TEST(test_mcp_security_hardening_regressions);
    OW_RUN_TEST(test_mcp_real_gog_mik01_and_capture);
    OW_TEST_FINISH("phase4_mcp_server");
}

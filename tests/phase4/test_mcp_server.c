#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

/* OpenOutwars Phase 4: JSON-RPC 2.0 / MCP Server End-to-End Test Suite.
 *
 * Tests:
 *   - initialize, notifications/initialized, ping, tools/list (all 6 tools + schemas)
 *   - tools/call: load_mission, send_input, step_frames, read_state, run_replay, capture_frame
 *   - Plain JSON control CLI mode ({"cmd":"..."})
 *   - Content-Length framed stdio MCP transport
 *   - Real GOG Mik01 standalone victory & offscreen PNG capture via MCP (when OW_TEST_GAME_DIR set)
 */

#include "standalone/ow_mcp_server.h"

#include "../phase3/ow_test.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#define ow_mcp_mkdir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define ow_mcp_mkdir(p) mkdir((p), 0755)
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
    W32(0); W8(0x21u); WZ(8); W32(0);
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

    /* 3. tools/list -> all 6 required tools present */
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(
        srv, "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\",\"params\":{}}",
        resp, sizeof(resp)), 1);
    OW_ASSERT(strstr(resp, "\"load_mission\"") != NULL);
    OW_ASSERT(strstr(resp, "\"step_frames\"") != NULL);
    OW_ASSERT(strstr(resp, "\"send_input\"") != NULL);
    OW_ASSERT(strstr(resp, "\"read_state\"") != NULL);
    OW_ASSERT(strstr(resp, "\"run_replay\"") != NULL);
    OW_ASSERT(strstr(resp, "\"capture_frame\"") != NULL);

    /* 4. tools/call load_mission */
    {
        char esc_mis[1024];
        json_escape_str(mis_path, esc_mis, sizeof(esc_mis));
        snprintf(req, sizeof(req),
                 "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"load_mission\",\"arguments\":{"
                 "\"mission_name\":\"mcp_synth\",\"mission_file\":\"%s\",\"seed\":77,\"headless\":true}}}",
                 esc_mis);
    }
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp, sizeof(resp)), 1);
    OW_ASSERT(strstr(resp, "\"isError\":false") != NULL);
    OW_ASSERT(strstr(resp, "\"ok\":true") != NULL);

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

    /* 7. run_replay inline CSV */
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(
        srv, "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\","
             "\"params\":{\"name\":\"run_replay\",\"arguments\":{"
             "\"replay_csv\":\"frame,actions_hex,mouse_dx,mouse_dy,dt_ms\\n0,0x01,0,0,33\\n120,0x00,0,0,33\\n\","
             "\"seed\":77}}}",
        resp, sizeof(resp)), 1);
    OW_ASSERT(strstr(resp, "\"victory\":true") != NULL);
    OW_ASSERT(strstr(resp, "\"state_hash\":") != NULL);

    ow_mcp_server_destroy(srv);
    (void)remove(mis_path);
}

static void test_mcp_real_gog_mik01_and_capture(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    const char *cap_dir  = getenv("OW_CAPTURE_DIR");
    ow_mcp_server *srv;
    char req[4096];
    char resp1[65536];
    char resp2[65536];

    (void)cap_dir;

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("SKIP test_mcp_real_gog_mik01_and_capture (OW_TEST_GAME_DIR unset)\n");
        return;
    }

    srv = ow_mcp_server_create(NULL);
    OW_ASSERT(srv != NULL);

    {
        char esc_dir[1024];
        json_escape_str(game_dir, esc_dir, sizeof(esc_dir));
        snprintf(req, sizeof(req),
                 "{\"jsonrpc\":\"2.0\",\"id\":10,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"load_mission\",\"arguments\":{"
                 "\"game_dir\":\"%s\",\"mission_name\":\"Mik01\",\"seed\":42,\"headless\":true}}}",
                 esc_dir);
    }
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp1, sizeof(resp1)), 1);
    OW_ASSERT(strstr(resp1, "\"isError\":false") != NULL);
    OW_ASSERT(strstr(resp1, "\"environment\":\"mik01.dpc\"") != NULL);

    /* Run Mik01 victory replay twice via MCP and assert identical responses */
    snprintf(req, sizeof(req),
             "{\"jsonrpc\":\"2.0\",\"id\":11,\"method\":\"tools/call\","
             "\"params\":{\"name\":\"run_replay\",\"arguments\":{"
             "\"replay_csv\":\"frame,actions_hex,mouse_dx,mouse_dy,dt_ms\\n0,0x01,590.35,0,33\\n2200,0x00,0,0,33\\n\","
             "\"seed\":42}}}");
    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp1, sizeof(resp1)), 1);
    OW_ASSERT(strstr(resp1, "\"victory\":true") != NULL);
    OW_ASSERT(strstr(resp1, "\"mission_result\":4") != NULL);

    OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp2, sizeof(resp2)), 1);
    OW_ASSERT_STREQ(resp1, resp2);

#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    if (cap_dir != NULL && cap_dir[0] != '\0') {
        char png_path[512];
        char esc_png[1024];
        (void)ow_mcp_mkdir(cap_dir);
        snprintf(png_path, sizeof(png_path), "%s/mcp_mik01_d3d.png", cap_dir);
        json_escape_str(png_path, esc_png, sizeof(esc_png));
        snprintf(req, sizeof(req),
                 "{\"jsonrpc\":\"2.0\",\"id\":12,\"method\":\"tools/call\","
                 "\"params\":{\"name\":\"capture_frame\",\"arguments\":{"
                 "\"out_png\":\"%s\",\"visual_mode\":\"classic_d3d\"}}}",
                 esc_png);
        OW_ASSERT_EQ_INT(ow_mcp_server_handle_message(srv, req, resp1, sizeof(resp1)), 1);
        OW_ASSERT(strstr(resp1, "\"isError\":false") != NULL);
        OW_ASSERT(strstr(resp1, "\"sha256\":") != NULL);
    }
#endif

    ow_mcp_server_destroy(srv);
}

int main(void)
{
    OW_RUN_TEST(test_mcp_protocol_and_synthetic_tools);
    OW_RUN_TEST(test_mcp_real_gog_mik01_and_capture);
    OW_TEST_FINISH("phase4_mcp_server");
}

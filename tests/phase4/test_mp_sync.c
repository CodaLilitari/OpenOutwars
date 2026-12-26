/* OpenOutwars Stage 2 Track 4: OWP2 Protocol, Authoritative MP Session & Dropzone Client Tests.
 *
 * Covers:
 *   (a) OWP2 deterministic little-endian roundtrip & fuzz/truncation safety for all 13 packet types
 *   (b) Full 2-player Host <-> Client loopback multiplayer session (join, spawn, movement
 *       CLIENT_INPUT -> WORLD_SNAPSHOT sync, armor-absorbed damage & kill, CTF flag capture,
 *       bidirectional chat, mission change, clean disconnect)
 *   (c) Native Outwars Dropzone HTTP client roundtrip against a live loopback HTTP/1.1 server
 *       (rooms, create/list/heartbeat/close game, list/download .MIS, security rejections)
 *   (d) Live native WebRTC (libdatachannel) Host <-> Client OWP2 handshake + snapshot + chat
 */

#if !defined(_WIN32)
#  if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#    define _DARWIN_C_SOURCE 1
#  endif
#  define _POSIX_C_SOURCE 200809L
#endif

#include "platform/ow_dik_map.h"
#include "renderer/ow_sha256.h"
#include "renderer/ow_visual_mode.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_formats.h"
#include "standalone/ow_net_proto.h"
#include "standalone/ow_sim.h"

#include "../phase3/ow_test.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  include <windows.h>
#  include <process.h>
#  include <direct.h>
typedef SOCKET ow_tsock_t;
#  define OW_TINV_SOCK INVALID_SOCKET
#  define ow_tsock_close(s) closesocket(s)
#  define ow_test_sleep_ms(ms) Sleep(ms)
#  define ow_test_mkdir(p) _mkdir(p)
#else
#  include <arpa/inet.h>
#  include <netinet/in.h>
#  include <poll.h>
#  include <pthread.h>
#  include <sys/socket.h>
#  include <sys/stat.h>
#  include <time.h>
#  include <unistd.h>
typedef int ow_tsock_t;
#  define OW_TINV_SOCK (-1)
#  define ow_tsock_close(s) close(s)
#  define ow_test_mkdir(p) mkdir((p), 0755)
#if (!defined(OW_STANDALONE_HAVE_NET) || OW_STANDALONE_HAVE_NET) && \
    defined(OW_HAVE_WEBRTC) && OW_HAVE_WEBRTC
static void ow_test_sleep_ms(uint32_t ms)
{
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)((ms % 1000u) * 1000000u);
    (void)nanosleep(&ts, NULL);
}
#endif
#endif

/* Additional scalar codecs & helpers from ow_net_proto.c / ow_net_session.c / ow_lobby_client.c */
extern int ow_net_proto_pack_mission_change(const char *mission, const char *custom_mis_url,
                                            uint8_t mp_mode, uint32_t seed, uint32_t seq,
                                            uint8_t *out, size_t cap, size_t *out_len);
extern int ow_net_proto_unpack_mission_change(const uint8_t *buf, size_t len,
                                              char *out_mission, size_t mission_cap,
                                              char *out_url, size_t url_cap,
                                              uint8_t *out_mp_mode, uint32_t *out_seed,
                                              uint32_t *out_seq);
extern int ow_net_proto_pack_spawn(int32_t player_slot, const int32_t pos[3], float yaw_deg,
                                   int32_t hp, int32_t armor, int32_t suit_class,
                                   uint32_t seq, uint8_t *out, size_t cap, size_t *out_len);
extern int ow_net_proto_unpack_spawn(const uint8_t *buf, size_t len,
                                     int32_t *out_slot, int32_t out_pos[3], float *out_yaw_deg,
                                     int32_t *out_hp, int32_t *out_armor, int32_t *out_suit_class,
                                     uint32_t *out_seq);
extern int ow_net_proto_pack_score_sync(const int32_t team_scores[2],
                                        const int16_t player_scores[OW_SIM_MAX_PLAYERS],
                                        const int16_t player_kills[OW_SIM_MAX_PLAYERS],
                                        const int16_t player_deaths[OW_SIM_MAX_PLAYERS],
                                        uint32_t seq, uint8_t *out, size_t cap, size_t *out_len);
extern int ow_net_proto_unpack_score_sync(const uint8_t *buf, size_t len,
                                          int32_t out_team_scores[2],
                                          int16_t out_player_scores[OW_SIM_MAX_PLAYERS],
                                          int16_t out_player_kills[OW_SIM_MAX_PLAYERS],
                                          int16_t out_player_deaths[OW_SIM_MAX_PLAYERS],
                                          uint32_t *out_seq);
extern int ow_net_proto_pack_match_end(int32_t winner_slot, int32_t winner_team,
                                       const int32_t team_scores[2], uint32_t seq,
                                       uint8_t *out, size_t cap, size_t *out_len);
extern int ow_net_proto_unpack_match_end(const uint8_t *buf, size_t len,
                                         int32_t *out_winner_slot, int32_t *out_winner_team,
                                         int32_t out_team_scores[2], uint32_t *out_seq);

extern int ow_net_session_host_apply_damage(ow_net_session *sess, ow_sim *sim,
                                            int32_t attacker_slot, int32_t victim_slot,
                                            int32_t raw_dmg, int32_t min_dmg, int32_t weapon_id,
                                            const float dir[3]);
extern int ow_net_session_host_change_mission(ow_net_session *sess, ow_sim *sim,
                                              const char *mission, const char *custom_mis_url,
                                              uint8_t mp_mode, uint32_t seed);
extern int ow_net_session_serialize_chat_json(const ow_net_session *sess,
                                              char *out_buf, size_t out_cap);
extern int ow_net_session_serialize_roster_json(const ow_net_session *sess, const ow_sim *sim,
                                                char *out_buf, size_t out_cap);
extern uint32_t ow_net_session_get_chat_count(const ow_net_session *sess);
extern int ow_lobby_list_rooms_json(const char *lobby_url, char *out_buf, size_t out_cap);
extern int ow_lobby_http_request(const char *url, const char *method,
                                 const char *extra_header_name, const char *extra_header_val,
                                 const uint8_t *req_body, size_t req_len,
                                 uint32_t timeout_ms, size_t max_resp_bytes,
                                 uint32_t *out_status, uint8_t **out_body, size_t *out_len);
extern int ow_lobby_http_request_socket(const char *url, const char *method,
                                        const char *extra_header_name, const char *extra_header_val,
                                        const uint8_t *req_body, size_t req_len,
                                        uint32_t timeout_ms, size_t max_resp_bytes,
                                        uint32_t *out_status, uint8_t **out_body, size_t *out_len);

/* ---------------------------------------------------------------------------
 * Synthetic Mission Builder Helper
 * --------------------------------------------------------------------------- */

typedef struct t_bbuf {
    uint8_t *data;
    size_t   len;
    size_t   cap;
} t_bbuf;

static void tbb_free(t_bbuf *b) { free(b->data); b->data = NULL; b->len = b->cap = 0u; }
static void tbb_put(t_bbuf *b, const void *src, size_t n)
{
    if (b->len + n > b->cap) {
        size_t ncap = (b->cap == 0u) ? 512u : (b->cap * 2u);
        while (ncap < b->len + n) ncap *= 2u;
        b->data = (uint8_t *)realloc(b->data, ncap);
        b->cap  = ncap;
    }
    if (n > 0u) {
        memcpy(b->data + b->len, src, n);
        b->len += n;
    }
}
static void tbb_u8(t_bbuf *b, uint8_t v) { tbb_put(b, &v, 1u); }
static void tbb_u16(t_bbuf *b, uint16_t v)
{
    uint8_t d[2] = { (uint8_t)(v & 0xFFu), (uint8_t)((v >> 8u) & 0xFFu) };
    tbb_put(b, d, 2u);
}
static void tbb_i16(t_bbuf *b, int16_t v) { tbb_u16(b, (uint16_t)v); }
static void tbb_u32(t_bbuf *b, uint32_t v)
{
    uint8_t d[4] = {
        (uint8_t)(v & 0xFFu), (uint8_t)((v >> 8u) & 0xFFu),
        (uint8_t)((v >> 16u) & 0xFFu), (uint8_t)((v >> 24u) & 0xFFu)
    };
    tbb_put(b, d, 4u);
}
static void tbb_i32(t_bbuf *b, int32_t v) { tbb_u32(b, (uint32_t)v); }
static void tbb_pstr(t_bbuf *b, const char *s)
{
    size_t n = strlen(s);
    if (n > 255u) n = 255u;
    tbb_u8(b, (uint8_t)n);
    tbb_put(b, s, n);
}
static void tbb_zeros(t_bbuf *b, size_t n)
{
    uint8_t z = 0u;
    size_t i;
    for (i = 0u; i < n; i++) tbb_u8(b, z);
}

static void build_mp_arena_mis(t_bbuf *b)
{
    int i;
    memset(b, 0, sizeof(*b));
    tbb_pstr(b, "Mission Builder v1.9");
    tbb_pstr(b, "Dropzone CTF Arena");
    tbb_i32(b, 1); /* multiplayer */
    tbb_pstr(b, "ArenaOp");
    tbb_i32(b, 8); /* max_players */
    tbb_i32(b, (int32_t)OW_MP_MODE_CTF);
    tbb_u8(b, 0x1Fu);
    tbb_i32(b, 2);
    tbb_i32(b, -1); tbb_i32(b, -1); tbb_i32(b, -1);
    tbb_i32(b, 1);
    for (i = 0; i < 5; i++) tbb_i32(b, i);
    tbb_pstr(b, "arena.dpc");
    tbb_u16(b, 1u);
    tbb_i32(b, 0);
    tbb_zeros(b, 12u);
    tbb_i32(b, 0);
    tbb_i32(b, 1); tbb_pstr(b, "scout_ma.dpc"); tbb_u16(b, 100u);
    tbb_i32(b, 0);
    tbb_i32(b, 2000); tbb_i32(b, 2000);
    tbb_i32(b, 0);
    for (i = 0; i < 6; i++) {
        tbb_i32(b, (i % 2 == 0) ? 32000 : -32000);
        tbb_i32(b, 0);
    }
    tbb_zeros(b, 48u);
    tbb_pstr(b, ""); tbb_pstr(b, ""); tbb_pstr(b, ""); tbb_pstr(b, "");
    for (i = 0; i < 8; i++) tbb_i32(b, 0);
    tbb_i32(b, 2000); tbb_i32(b, 2000);
    tbb_i32(b, 0); tbb_i32(b, 0);
    tbb_pstr(b, "");
    tbb_zeros(b, 12u);
    for (i = 0; i < 5; i++) tbb_pstr(b, "");
    tbb_i32(b, 0); /* flags */
    tbb_i32(b, 0); /* counters */
    tbb_i32(b, 0); /* triggers */
    tbb_i32(b, 0); /* actions */
    tbb_i32(b, 0); /* navs */
    tbb_i32(b, 0); /* objects */
    /* 1 player spawn unit */
    tbb_i32(b, 1);
    tbb_pstr(b, "HostSpawn");
    tbb_i32(b, 1); tbb_i32(b, 5);
    tbb_pstr(b, "scout_ma.dpc");
    tbb_i16(b, 100); tbb_i32(b, 0);
    tbb_i32(b, 0); tbb_i32(b, 0); tbb_i32(b, 0);
    tbb_i32(b, 0); tbb_i32(b, 0); tbb_i32(b, 0);
    tbb_i32(b, 0); tbb_u8(b, 0x21u); tbb_zeros(b, 8u);
    tbb_i32(b, 0);
    tbb_i32(b, 0); /* pickups */
}

/* ---------------------------------------------------------------------------
 * Test 1: OWP2 Wire Codec — All 13 Packet Types + Exhaustive Truncation & Fuzz
 * --------------------------------------------------------------------------- */

static void test_owp2_codec_all_13_and_fuzz(void)
{
    uint8_t buf[2048];
    size_t len = 0u;
    size_t t;
    uint32_t seq_out = 0u;
    ow_net_hdr hdr;

    /* 1. HELLO */
    {
        ow_msg_hello in, out;
        memset(&in, 0, sizeof(in));
        snprintf(in.callsign, sizeof(in.callsign), "Vespera");
        in.suit_class = 2;
        in.gender     = 1;
        in.weapons[0] = 0; in.weapons[1] = 2; in.weapons[2] = 5; in.weapons[3] = 7; in.weapons[4] = 17;
        in.proto_ver  = OW_NET_PROTO_VERSION;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_hello(&in, 11u, buf, sizeof(buf), &len), 0);
        OW_ASSERT_EQ_INT(ow_net_proto_peek_header(buf, len, &hdr), 0);
        OW_ASSERT_EQ_U32(hdr.magic, OW_NET_PROTO_MAGIC);
        OW_ASSERT_EQ_U32(hdr.version, OW_NET_PROTO_VERSION);
        OW_ASSERT_EQ_U32(hdr.msg_type, OW_MSG_HELLO);
        OW_ASSERT_EQ_U32(hdr.seq, 11u);
        OW_ASSERT_EQ_INT(ow_net_proto_unpack_hello(buf, len, &out, &seq_out), 0);
        OW_ASSERT_EQ_U32(seq_out, 11u);
        OW_ASSERT_STREQ(out.callsign, "Vespera");
        OW_ASSERT_EQ_INT(out.suit_class, 2);
        OW_ASSERT_EQ_INT(out.gender, 1);
        OW_ASSERT_EQ_INT(out.weapons[4], 17);
        for (t = 0u; t < len; t++) {
            OW_ASSERT(ow_net_proto_unpack_hello(buf, t, &out, NULL) < 0);
            OW_ASSERT(ow_net_proto_pack_hello(&in, 11u, buf, t, NULL) < 0);
        }
    }

    /* 2. WELCOME */
    {
        ow_msg_welcome in, out;
        memset(&in, 0, sizeof(in));
        in.assigned_slot = 3;
        in.seed          = 0xCAFEBABEu;
        in.mp_mode       = OW_MP_MODE_CTF;
        snprintf(in.mission, sizeof(in.mission), "mikhal1m");
        snprintf(in.custom_mis_url, sizeof(in.custom_mis_url), "http://127.0.0.1:27920/mission/dogfood.mis");
        OW_ASSERT_EQ_INT(ow_net_proto_pack_welcome(&in, 12u, buf, sizeof(buf), &len), 0);
        OW_ASSERT_EQ_INT(ow_net_proto_unpack_welcome(buf, len, &out, &seq_out), 0);
        OW_ASSERT_EQ_U32(seq_out, 12u);
        OW_ASSERT_EQ_INT(out.assigned_slot, 3);
        OW_ASSERT_EQ_U32(out.seed, 0xCAFEBABEu);
        OW_ASSERT_EQ_U32(out.mp_mode, OW_MP_MODE_CTF);
        OW_ASSERT_STREQ(out.mission, "mikhal1m");
        OW_ASSERT_STREQ(out.custom_mis_url, "http://127.0.0.1:27920/mission/dogfood.mis");
        for (t = 0u; t < len; t++) OW_ASSERT(ow_net_proto_unpack_welcome(buf, t, &out, NULL) < 0);
    }

    /* 3. MISSION_CHANGE */
    {
        char mis[64], url[256];
        uint8_t mode = 0u;
        uint32_t seed = 0u;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_mission_change("rag2m", "http://127.0.0.1/mission/rag2m.mis",
                                                          OW_MP_MODE_TEAM_WAR, 777u, 13u,
                                                          buf, sizeof(buf), &len), 0);
        OW_ASSERT_EQ_INT(ow_net_proto_unpack_mission_change(buf, len, mis, sizeof(mis), url, sizeof(url),
                                                            &mode, &seed, &seq_out), 0);
        OW_ASSERT_EQ_U32(seq_out, 13u);
        OW_ASSERT_STREQ(mis, "rag2m");
        OW_ASSERT_STREQ(url, "http://127.0.0.1/mission/rag2m.mis");
        OW_ASSERT_EQ_U32(mode, OW_MP_MODE_TEAM_WAR);
        OW_ASSERT_EQ_U32(seed, 777u);
        for (t = 0u; t < len; t++) {
            OW_ASSERT(ow_net_proto_unpack_mission_change(buf, t, mis, sizeof(mis), url, sizeof(url),
                                                         &mode, &seed, NULL) < 0);
        }
    }

    /* 4. LOADOUT */
    {
        ow_msg_loadout in, out;
        memset(&in, 0, sizeof(in));
        in.player_slot = 5;
        in.suit_class  = 4;
        in.gender      = 0;
        in.team        = 1;
        in.weapons[0] = 1; in.weapons[1] = 3; in.weapons[2] = 6; in.weapons[3] = 13; in.weapons[4] = 18;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_loadout(&in, 14u, buf, sizeof(buf), &len), 0);
        OW_ASSERT_EQ_INT(ow_net_proto_unpack_loadout(buf, len, &out, &seq_out), 0);
        OW_ASSERT_EQ_U32(seq_out, 14u);
        OW_ASSERT_EQ_INT(out.player_slot, 5);
        OW_ASSERT_EQ_INT(out.suit_class, 4);
        OW_ASSERT_EQ_INT(out.team, 1);
        OW_ASSERT_EQ_INT(out.weapons[3], 13);
        for (t = 0u; t < len; t++) OW_ASSERT(ow_net_proto_unpack_loadout(buf, t, &out, NULL) < 0);
    }

    /* 5. SPAWN */
    {
        int32_t sp[3] = { 1024, -2048, 512 };
        int32_t out_slot = 0, out_pos[3] = {0}, out_hp = 0, out_ar = 0, out_suit = 0;
        float out_yaw = 0.0f;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_spawn(2, sp, -45.5f, 50, 40, 2, 15u, buf, sizeof(buf), &len), 0);
        OW_ASSERT_EQ_INT(ow_net_proto_unpack_spawn(buf, len, &out_slot, out_pos, &out_yaw,
                                                   &out_hp, &out_ar, &out_suit, &seq_out), 0);
        OW_ASSERT_EQ_INT(out_slot, 2);
        OW_ASSERT_EQ_INT(out_pos[0], 1024);
        OW_ASSERT_EQ_INT(out_pos[1], -2048);
        OW_ASSERT_EQ_INT(out_pos[2], 512);
        OW_ASSERT(fabsf(out_yaw - (-45.5f)) < 0.001f);
        OW_ASSERT_EQ_INT(out_hp, 50);
        OW_ASSERT_EQ_INT(out_ar, 40);
        OW_ASSERT_EQ_INT(out_suit, 2);
        for (t = 0u; t < len; t++) {
            OW_ASSERT(ow_net_proto_unpack_spawn(buf, t, &out_slot, out_pos, &out_yaw,
                                                &out_hp, &out_ar, &out_suit, NULL) < 0);
        }
    }

    /* 6. DAMAGE_EVENT */
    {
        ow_msg_damage_event in, out;
        memset(&in, 0, sizeof(in));
        in.attacker_slot = 0; in.victim_slot = 1; in.raw_dmg = 25; in.min_dmg = 12; in.weapon_id = 7;
        in.dir[0] = 0.5f; in.dir[1] = -0.5f; in.dir[2] = 0.707f;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_damage(&in, 16u, buf, sizeof(buf), &len), 0);
        OW_ASSERT_EQ_INT(ow_net_proto_unpack_damage(buf, len, &out, &seq_out), 0);
        OW_ASSERT_EQ_INT(out.attacker_slot, 0);
        OW_ASSERT_EQ_INT(out.victim_slot, 1);
        OW_ASSERT_EQ_INT(out.raw_dmg, 25);
        OW_ASSERT(fabsf(out.dir[2] - 0.707f) < 0.001f);
        for (t = 0u; t < len; t++) OW_ASSERT(ow_net_proto_unpack_damage(buf, t, &out, NULL) < 0);
    }

    /* 7. KILL_EVENT */
    {
        ow_msg_kill_event in, out;
        memset(&in, 0, sizeof(in));
        in.killer_slot = 0; in.victim_slot = 1; in.weapon_id = 17; in.killer_score = 4; in.victim_deaths = 2;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_kill(&in, 17u, buf, sizeof(buf), &len), 0);
        OW_ASSERT_EQ_INT(ow_net_proto_unpack_kill(buf, len, &out, &seq_out), 0);
        OW_ASSERT_EQ_INT(out.killer_slot, 0);
        OW_ASSERT_EQ_INT(out.victim_slot, 1);
        OW_ASSERT_EQ_INT(out.killer_score, 4);
        OW_ASSERT_EQ_INT(out.victim_deaths, 2);
        for (t = 0u; t < len; t++) OW_ASSERT(ow_net_proto_unpack_kill(buf, t, &out, NULL) < 0);
    }

    /* 8. FLAG_EVENT */
    {
        ow_msg_flag_event in, out;
        memset(&in, 0, sizeof(in));
        in.flag_team = 0; in.actor_slot = 1; in.event_kind = 2;
        in.pos[0] = 100; in.pos[1] = 200; in.pos[2] = 300;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_flag(&in, 18u, buf, sizeof(buf), &len), 0);
        OW_ASSERT_EQ_INT(ow_net_proto_unpack_flag(buf, len, &out, &seq_out), 0);
        OW_ASSERT_EQ_INT(out.flag_team, 0);
        OW_ASSERT_EQ_INT(out.actor_slot, 1);
        OW_ASSERT_EQ_INT(out.event_kind, 2);
        OW_ASSERT_EQ_INT(out.pos[2], 300);
        for (t = 0u; t < len; t++) OW_ASSERT(ow_net_proto_unpack_flag(buf, t, &out, NULL) < 0);
    }

    /* 9. SCORE_SYNC */
    {
        int32_t ts_in[2] = { 20, 30 }, ts_out[2] = {0};
        int16_t ps_in[8] = {10, 20, 0, 5, 0, 0, 0, -1}, ps_out[8];
        int16_t pk_in[8] = {3, 6, 0, 1, 0, 0, 0, 0}, pk_out[8];
        int16_t pd_in[8] = {1, 2, 0, 4, 0, 0, 0, 1}, pd_out[8];
        OW_ASSERT_EQ_INT(ow_net_proto_pack_score_sync(ts_in, ps_in, pk_in, pd_in, 19u, buf, sizeof(buf), &len), 0);
        OW_ASSERT_EQ_INT(ow_net_proto_unpack_score_sync(buf, len, ts_out, ps_out, pk_out, pd_out, &seq_out), 0);
        OW_ASSERT_EQ_INT(ts_out[0], 20);
        OW_ASSERT_EQ_INT(ts_out[1], 30);
        OW_ASSERT_EQ_INT(ps_out[1], 20);
        OW_ASSERT_EQ_INT(ps_out[7], -1);
        OW_ASSERT_EQ_INT(pk_out[1], 6);
        OW_ASSERT_EQ_INT(pd_out[3], 4);
        for (t = 0u; t < len; t++) {
            OW_ASSERT(ow_net_proto_unpack_score_sync(buf, t, ts_out, ps_out, pk_out, pd_out, NULL) < 0);
        }
    }

    /* 10. CHAT */
    {
        ow_msg_chat in, out;
        memset(&in, 0, sizeof(in));
        in.sender_slot = 1;
        snprintf(in.sender, sizeof(in.sender), "Darkahn");
        snprintf(in.text, sizeof(in.text), "Meet at Nav Charlie!");
        OW_ASSERT_EQ_INT(ow_net_proto_pack_chat(&in, 20u, buf, sizeof(buf), &len), 0);
        OW_ASSERT_EQ_INT(ow_net_proto_unpack_chat(buf, len, &out, &seq_out), 0);
        OW_ASSERT_EQ_INT(out.sender_slot, 1);
        OW_ASSERT_STREQ(out.sender, "Darkahn");
        OW_ASSERT_STREQ(out.text, "Meet at Nav Charlie!");
        for (t = 0u; t < len; t++) OW_ASSERT(ow_net_proto_unpack_chat(buf, t, &out, NULL) < 0);
    }

    /* 11. MATCH_END */
    {
        int32_t ts_in[2] = { 50, 30 }, ts_out[2] = {0};
        int32_t ws = -1, wt = -1;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_match_end(0, 0, ts_in, 21u, buf, sizeof(buf), &len), 0);
        OW_ASSERT_EQ_INT(ow_net_proto_unpack_match_end(buf, len, &ws, &wt, ts_out, &seq_out), 0);
        OW_ASSERT_EQ_INT(ws, 0);
        OW_ASSERT_EQ_INT(wt, 0);
        OW_ASSERT_EQ_INT(ts_out[0], 50);
        OW_ASSERT_EQ_INT(ts_out[1], 30);
        for (t = 0u; t < len; t++) OW_ASSERT(ow_net_proto_unpack_match_end(buf, t, &ws, &wt, ts_out, NULL) < 0);
    }

    /* 12. CLIENT_INPUT (unreliable) + NaN rejection */
    {
        ow_msg_client_input in, out;
        memset(&in, 0, sizeof(in));
        in.seq         = 4096u;
        in.actions     = OW_SIM_ACT_FORWARD | OW_SIM_ACT_FIRE_PRIMARY | OW_SIM_ACT_FIRE_WEAPON(5);
        in.aim[0]      = -1000;
        in.aim[1]      = 777;
        in.yaw_deg     = 135.25f;
        in.pitch_deg   = -12.5f;
        in.weapon_slot = 2;
        in.client_tick = 12345u;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_input(&in, buf, sizeof(buf), &len), 0);
        OW_ASSERT_EQ_INT(ow_net_proto_unpack_input(buf, len, &out), 0);
        OW_ASSERT_EQ_U32(out.seq, 4096u);
        OW_ASSERT(out.actions == in.actions);
        OW_ASSERT_EQ_INT(out.aim[0], -1000);
        OW_ASSERT_EQ_INT(out.aim[1], 777);
        OW_ASSERT(fabsf(out.yaw_deg - 135.25f) < 0.001f);
        OW_ASSERT(fabsf(out.pitch_deg - (-12.5f)) < 0.001f);
        OW_ASSERT_EQ_INT(out.weapon_slot, 2);
        OW_ASSERT_EQ_U32(out.client_tick, 12345u);
        for (t = 0u; t < len; t++) OW_ASSERT(ow_net_proto_unpack_input(buf, t, &out) < 0);

        /* Inject IEEE-754 quiet NaN into yaw_deg bytes (offset 20..23) -> MUST reject */
        buf[20] = 0x00u; buf[21] = 0x00u; buf[22] = 0xC0u; buf[23] = 0x7Fu;
        OW_ASSERT(ow_net_proto_unpack_input(buf, len, &out) < 0);
    }

    /* 13. WORLD_SNAPSHOT (unreliable) */
    {
        ow_msg_world_snapshot in, out;
        memset(&in, 0, sizeof(in));
        in.tick           = 987654321ull;
        in.mp_mode        = OW_MP_MODE_CTF;
        in.player_count   = 2u;
        in.proj_count     = 1u;
        in.match_over     = 0u;
        in.team_scores[0] = 10;
        in.team_scores[1] = 20;
        in.players[0].active = 1u; in.players[0].alive = 1u; in.players[0].team = 0u;
        in.players[0].suit_class = 1u; in.players[0].pos[0] = 100; in.players[0].pos[1] = 200;
        in.players[0].hp = 50; in.players[0].armor = 25; in.players[0].jet_fuel = 340;
        in.players[5].active = 1u; in.players[5].alive = 1u; in.players[5].team = 1u;
        in.players[5].suit_class = 3u; in.players[5].pos[0] = -400; in.players[5].pos[1] = 800;
        in.players[5].hp = 42; in.players[5].armor = 18; in.players[5].score = 15;
        in.projectiles[0].active = 1u; in.projectiles[0].weapon_id = 3u;
        in.projectiles[0].owner_slot = 5u; in.projectiles[0].pos[0] = 55; in.projectiles[0].vel[1] = 800;
        in.ctf_flags[0].active = 1; in.ctf_flags[0].team = 0; in.ctf_flags[0].state = OW_FLAG_CARRIED;
        in.ctf_flags[0].carrier_slot = 5; in.ctf_flags[0].pos[0] = -400;
        in.ctf_flags[1].active = 1; in.ctf_flags[1].team = 1; in.ctf_flags[1].state = OW_FLAG_AT_BASE;
        in.ctf_flags[1].carrier_slot = -1;

        OW_ASSERT_EQ_INT(ow_net_proto_pack_snapshot(&in, 99u, buf, sizeof(buf), &len), 0);
        OW_ASSERT_EQ_INT(ow_net_proto_unpack_snapshot(buf, len, &out, &seq_out), 0);
        OW_ASSERT_EQ_U32(seq_out, 99u);
        OW_ASSERT(out.tick == 987654321ull);
        OW_ASSERT_EQ_U32(out.player_count, 2u);
        OW_ASSERT_EQ_U32(out.proj_count, 1u);
        OW_ASSERT_EQ_INT(out.players[0].active, 1);
        OW_ASSERT_EQ_INT(out.players[1].active, 0);
        OW_ASSERT_EQ_INT(out.players[5].active, 1);
        OW_ASSERT_EQ_INT(out.players[5].hp, 42);
        OW_ASSERT_EQ_INT(out.players[5].score, 15);
        OW_ASSERT_EQ_INT(out.projectiles[0].weapon_id, 3);
        OW_ASSERT_EQ_INT(out.ctf_flags[0].carrier_slot, 5);
        for (t = 0u; t < len; t++) OW_ASSERT(ow_net_proto_unpack_snapshot(buf, t, &out, NULL) < 0);
    }

    /* Deterministic 2,000-iteration fuzz sweep across all 13 unpackers */
    {
        uint32_t rng = 0x51A7F00Du;
        uint32_t iter;
        for (iter = 0u; iter < 2000u; iter++) {
            uint8_t fuzz[256];
            size_t flen;
            size_t bi;
            ow_msg_hello h; ow_msg_welcome w; ow_msg_loadout lo;
            ow_msg_client_input inp; ow_msg_world_snapshot snap;
            ow_msg_damage_event dmg; ow_msg_kill_event kl;
            ow_msg_flag_event fl; ow_msg_chat ch;
            char ms[64], mu[256]; uint8_t mm; uint32_t sd;
            int32_t sl, sp[3], hp, ar, su, ws, wt, ts[2]; float yw;
            int16_t ps[8], pk[8], pd[8];

            rng ^= rng << 13u; rng ^= rng >> 17u; rng ^= rng << 5u;
            flen = (size_t)(rng % sizeof(fuzz));
            for (bi = 0u; bi < flen; bi++) {
                rng ^= rng << 13u; rng ^= rng >> 17u; rng ^= rng << 5u;
                fuzz[bi] = (uint8_t)(rng & 0xFFu);
            }
            /* Occasionally stamp valid OWP2 magic+ver to penetrate deeper into unpackers */
            if (flen >= 12u && (iter & 3u) == 0u) {
                fuzz[0] = 0x32u; fuzz[1] = 0x50u; fuzz[2] = 0x57u; fuzz[3] = 0x4Fu;
                fuzz[4] = 0x02u; fuzz[5] = 0x00u;
            }
            (void)ow_net_proto_peek_header(fuzz, flen, &hdr);
            (void)ow_net_proto_unpack_hello(fuzz, flen, &h, NULL);
            (void)ow_net_proto_unpack_welcome(fuzz, flen, &w, NULL);
            (void)ow_net_proto_unpack_mission_change(fuzz, flen, ms, sizeof(ms), mu, sizeof(mu), &mm, &sd, NULL);
            (void)ow_net_proto_unpack_loadout(fuzz, flen, &lo, NULL);
            (void)ow_net_proto_unpack_spawn(fuzz, flen, &sl, sp, &yw, &hp, &ar, &su, NULL);
            (void)ow_net_proto_unpack_damage(fuzz, flen, &dmg, NULL);
            (void)ow_net_proto_unpack_kill(fuzz, flen, &kl, NULL);
            (void)ow_net_proto_unpack_flag(fuzz, flen, &fl, NULL);
            (void)ow_net_proto_unpack_score_sync(fuzz, flen, ts, ps, pk, pd, NULL);
            (void)ow_net_proto_unpack_chat(fuzz, flen, &ch, NULL);
            (void)ow_net_proto_unpack_match_end(fuzz, flen, &ws, &wt, ts, NULL);
            (void)ow_net_proto_unpack_input(fuzz, flen, &inp);
            (void)ow_net_proto_unpack_snapshot(fuzz, flen, &snap, NULL);
        }
    }

    /* Regression #7: Reject out-of-range active_weapon and ctf_flags[i].team in WORLD_SNAPSHOT */
    {
        ow_msg_world_snapshot bad_in, bad_out;
        memset(&bad_in, 0, sizeof(bad_in));
        bad_in.tick = 5u;
        bad_in.mp_mode = OW_MP_MODE_CTF;
        bad_in.player_count = 1u;
        bad_in.players[0].active = 1u;
        bad_in.players[0].alive = 1u;
        bad_in.players[0].suit_class = 1u;
        bad_in.players[0].active_weapon = 255u; /* OOB >= OW_SIM_MAX_WEAPON_SLOTS */
        bad_in.ctf_flags[0].active = 1;
        bad_in.ctf_flags[0].team = 0;
        bad_in.ctf_flags[1].active = 1;
        bad_in.ctf_flags[1].team = 1;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_snapshot(&bad_in, 1u, buf, sizeof(buf), &len), 0);
        OW_ASSERT(ow_net_proto_unpack_snapshot(buf, len, &bad_out, NULL) != 0);

        bad_in.players[0].active_weapon = 0u;
        bad_in.ctf_flags[0].team = -999; /* OOB flag team */
        OW_ASSERT_EQ_INT(ow_net_proto_pack_snapshot(&bad_in, 2u, buf, sizeof(buf), &len), 0);
        OW_ASSERT(ow_net_proto_unpack_snapshot(buf, len, &bad_out, NULL) != 0);
    }
}

/* ---------------------------------------------------------------------------
 * Test 2: Full 2-Player Host <-> Client Loopback Multiplayer Session
 * --------------------------------------------------------------------------- */

#if !defined(OW_STANDALONE_HAVE_NET) || OW_STANDALONE_HAVE_NET

typedef struct chat_capture {
    uint32_t count;
    char     last_sender[OW_NET_NAME_CAP];
    char     last_text[OW_NET_CHAT_MAX_BYTES];
} chat_capture;

static void on_test_chat(const ow_msg_chat *chat, void *ctx)
{
    chat_capture *cap = (chat_capture *)ctx;
    if (cap == NULL || chat == NULL) return;
    cap->count++;
    snprintf(cap->last_sender, sizeof(cap->last_sender), "%s", chat->sender);
    snprintf(cap->last_text, sizeof(cap->last_text), "%s", chat->text);
}

static void step_pair(ow_net_session *host, ow_sim *hsim,
                      ow_net_session *cli, ow_sim *csim,
                      ow_net_loopback_hub *hub, int frames)
{
    int f;
    for (f = 0; f < frames; f++) {
        ow_net_loopback_hub_advance_ms(hub, 33u);
        ow_sim_step(hsim, 33u);
        (void)ow_net_session_step(host, hsim, 33u);
        ow_sim_step(csim, 33u);
        (void)ow_net_session_step(cli, csim, 33u);
    }
}

static void test_host_client_loopback_session(void)
{
    t_bbuf mbuf;
    ow_mis_mission mis;
    ow_sim *hsim = NULL;
    ow_sim *csim = NULL;
    ow_net_loopback_hub *hub = NULL;
    ow_net_session *host = NULL;
    ow_net_session *cli  = NULL;
    ow_net_session_config hcfg, ccfg;
    chat_capture hchat, cchat;
    int32_t start_x, start_y;
    char jbuf[4096];
    int k;

    build_mp_arena_mis(&mbuf);
    OW_ASSERT_EQ_INT(ow_mis_parse(mbuf.data, mbuf.len, &mis), 0);
    tbb_free(&mbuf);

    hsim = (ow_sim *)calloc(1u, sizeof(ow_sim));
    csim = (ow_sim *)calloc(1u, sizeof(ow_sim));
    OW_ASSERT(hsim != NULL && csim != NULL);
    ow_sim_init(hsim);
    ow_sim_init(csim);
    OW_ASSERT_EQ_INT(ow_sim_load(hsim, "arena_ctf", &mis, NULL, NULL, 42u), 0);
    OW_ASSERT_EQ_INT(ow_sim_load(csim, "arena_ctf", &mis, NULL, NULL, 42u), 0);

    hub = ow_net_loopback_hub_create();
    OW_ASSERT(hub != NULL);
    OW_ASSERT_EQ_INT(ow_net_session_create(&host), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_session_create(&cli), OW_NET_OK);

    memset(&hchat, 0, sizeof(hchat));
    memset(&cchat, 0, sizeof(cchat));

    ow_net_session_config_defaults(&hcfg);
    hcfg.backend      = "loopback";
    hcfg.callsign     = "Vespera";
    hcfg.session_name = "CTF Verification";
    hcfg.mission      = "arena_ctf";
    hcfg.mp_mode      = OW_MP_MODE_CTF;
    hcfg.max_players  = 8u;
    hcfg.seed         = 42u;
    hcfg.loopback_hub = hub;
    hcfg.chat_cb      = on_test_chat;
    hcfg.chat_ctx     = &hchat;
    OW_ASSERT_EQ_INT(ow_net_session_host(host, hsim, &hcfg), OW_NET_OK);
    OW_ASSERT_EQ_INT((int)ow_net_session_get_role(host), (int)OW_NET_ROLE_HOST);
    OW_ASSERT_EQ_INT(ow_net_session_is_connected(host), 1);

    ow_net_session_config_defaults(&ccfg);
    ccfg.backend      = "loopback";
    ccfg.callsign     = "Darkahn";
    ccfg.loopback_hub = hub;
    ccfg.chat_cb      = on_test_chat;
    ccfg.chat_ctx     = &cchat;
    OW_ASSERT_EQ_INT(ow_net_session_join(cli, csim, &ccfg), OW_NET_OK);
    OW_ASSERT_EQ_INT((int)ow_net_session_get_role(cli), (int)OW_NET_ROLE_CLIENT);

    /* 1. Handshake & spawn */
    step_pair(host, hsim, cli, csim, hub, 6);
    OW_ASSERT(!hsim->mp_client && csim->mp_client);
    OW_ASSERT_EQ_INT(ow_net_session_is_connected(cli), 1);
    OW_ASSERT_EQ_INT(ow_net_session_local_slot(cli), 1);
    OW_ASSERT_EQ_INT(hsim->players[1].active, 1);
    OW_ASSERT_STREQ(hsim->players[1].callsign, "Darkahn");
    OW_ASSERT_EQ_INT(csim->players[0].active, 1);
    OW_ASSERT_EQ_INT(csim->players[1].active, 1);

    /* Velocity alone cannot distinguish walking, running and turning.
     * The host's choice must reach the remote slot even when still. */
    {
        ow_body_state saved = hsim->player.combat.body;
        static const uint8_t clips[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13 };
        for (size_t k = 0; k < sizeof clips; k++) {
            hsim->player.combat.body.posture = clips[k];
            hsim->player.combat.body.jet_active = (uint8_t)(clips[k] == 11);
            ow_net_loopback_hub_advance_ms(hub, 34u);
            (void)ow_net_session_step(host, hsim, 34u);
            (void)ow_net_session_step(cli, csim, 34u);
            OW_ASSERT_EQ_INT(csim->players[0].combat.body.posture, clips[k]);
            OW_ASSERT_EQ_INT(csim->players[0].combat.body.jet_active, clips[k] == 11);
        }
        hsim->player.combat.body.jet_active = 0u;
        hsim->player.combat.body.posture = 11u;
        ow_net_loopback_hub_advance_ms(hub, 34u);
        (void)ow_net_session_step(host, hsim, 34u);
        (void)ow_net_session_step(cli, csim, 34u);
        OW_ASSERT_EQ_INT(csim->players[0].combat.body.posture, 11u);
        OW_ASSERT_EQ_INT(csim->players[0].combat.body.jet_active, 0);
        /* The idle and death clips use the old, empty upper nibble. */
        hsim->player.combat.body.posture = 24u;
        ow_net_loopback_hub_advance_ms(hub, 34u);
        (void)ow_net_session_step(host, hsim, 34u);
        (void)ow_net_session_step(cli, csim, 34u);
        OW_ASSERT_EQ_INT(csim->players[0].combat.body.posture_rate, 0);
        hsim->player.combat.body = saved;
    }

    /* 2. Movement CLIENT_INPUT -> Host authoritative simulation -> WORLD_SNAPSHOT sync */
    start_x = hsim->players[1].pos[0];
    start_y = hsim->players[1].pos[1];
    {
        ow_sim_input in;
        memset(&in, 0, sizeof(in));
        in.actions = OW_SIM_ACT_FORWARD;
        csim->player.yaw_deg = 45.0f;
        ow_sim_set_input(csim, &in);
    }
    step_pair(host, hsim, cli, csim, hub, 25);
    OW_ASSERT(hsim->players[1].pos[0] > start_x + 200);
    OW_ASSERT(hsim->players[1].pos[1] > start_y + 200);
    OW_ASSERT(abs(csim->player.pos[0] - hsim->players[1].pos[0]) < 160);
    OW_ASSERT(abs(csim->player.pos[1] - hsim->players[1].pos[1]) < 160);

    /* The same with a key, which is all that a keyboard gives */
    ow_sim_set_input(csim, NULL);
    step_pair(host, hsim, cli, csim, hub, 25);
    start_x = hsim->players[1].pos[0];
    start_y = hsim->players[1].pos[1];
    {
        ow_sim_input in;
        memset(&in, 0, sizeof(in));
        in.has_dik = 1;
        in.dik_keys[OW_DIK_W] = in.dik_keys[OW_DIK_RETURN] = 0x80u;
        ow_sim_set_input(csim, &in);
    }
    step_pair(host, hsim, cli, csim, hub, 25);
    OW_ASSERT(hsim->players[1].last_input.actions == (OW_SIM_STICK_UP | OW_SIM_ACT_LOCK));
    OW_ASSERT(hsim->players[1].pos[0] > start_x + 200);
    OW_ASSERT(hsim->players[1].pos[1] > start_y + 200);
    OW_ASSERT(abs(csim->player.pos[0] - hsim->players[1].pos[0]) < 160);
    /* The client's camera is behind his own player. */
    for (k = 0; k < 2; k++)
        OW_ASSERT(csim->camera.pos[k] < csim->player.pos[k] - 200 && csim->camera.pos[k] > csim->player.pos[k] - 480);

    /* He aims away from where he goes, and turns round. The host has both from him, one update
     * later, and does neither a second time. */
    {
        const int32_t *his = csim->player.combat.body.aim_off, *there = hsim->players[1].combat.body.aim_off;
        float before = csim->player.yaw_deg;
        ow_sim_input in;
        int f;
        memset(&in, 0, sizeof(in));
        in.actions  = OW_SIM_ACT_AIM_ONLY;
        in.mouse_dx = 300;
        in.mouse_dy = -40;
        ow_sim_set_input(csim, &in);
        step_pair(host, hsim, cli, csim, hub, 3);
        OW_ASSERT(his[0] == -40 && his[2] == 300 && there[0] == -40 && there[2] == 300);
        in.actions  = OW_SIM_ACT_QUICK_TURN | OW_SIM_ACT_AIM_RIGHT;
        in.mouse_dx = in.mouse_dy = 0;
        ow_sim_set_input(csim, &in);
        step_pair(host, hsim, cli, csim, hub, 1);
        OW_ASSERT(cosf((csim->player.yaw_deg - before) * 0.0174533f) < -0.999f);
        for (f = 0; f < 5; f++) {
            step_pair(host, hsim, cli, csim, hub, 1);
            OW_ASSERT_EQ_INT(there[2], his[2] - 16);
            OW_ASSERT(cosf((hsim->players[1].yaw_deg - before) * 0.0174533f) < -0.999f);
        }
        in.actions = OW_SIM_ACT_AIM_CENTER;
        ow_sim_set_input(csim, &in);
        step_pair(host, hsim, cli, csim, hub, 3);
        OW_ASSERT(his[0] == 0 && his[2] == 0 && there[0] == 0 && there[2] == 0);
        in.actions = OW_SIM_ACT_QUICK_TURN; /* and back, when he can do it again */
        ow_sim_set_input(csim, NULL);
        step_pair(host, hsim, cli, csim, hub, 50);
        ow_sim_set_input(csim, &in);
        step_pair(host, hsim, cli, csim, hub, 2);
        OW_ASSERT(cosf((hsim->players[1].yaw_deg - before) * 0.0174533f) > 0.999f);
    }

    /* Stop client movement */
    ow_sim_set_input(csim, NULL);
    step_pair(host, hsim, cli, csim, hub, 4);

    /* 3. Authoritative Damage & Kill sync */
    {
        float dir[3] = { 1.0f, 0.0f, 0.0f };
        int32_t hp_before = hsim->players[1].hp;
        int32_t ar_before = hsim->players[1].armor;
        OW_ASSERT_EQ_INT(ow_net_session_host_apply_damage(host, hsim, 0, 1, 20, 8, 0, dir), 0);
        OW_ASSERT(hsim->players[1].hp < hp_before);
        OW_ASSERT(hsim->players[1].armor < ar_before);
        step_pair(host, hsim, cli, csim, hub, 4);
        OW_ASSERT_EQ_INT(csim->players[1].hp, hsim->players[1].hp);
        OW_ASSERT_EQ_INT(csim->players[1].armor, hsim->players[1].armor);

        /* A reporting client must not add the remote blast for itself. */
        csim->effects.albums[OW_FX_CLOUD].count[OW_CLOUD_BLAST] = 15;
        /* Lethal hit -> KILL_EVENT + SCORE_SYNC */
        OW_ASSERT_EQ_INT(ow_net_session_host_apply_damage(host, hsim, 0, 1, 150, 110, 17, dir), 0);
        step_pair(host, hsim, cli, csim, hub, 4);
        OW_ASSERT_EQ_INT(hsim->players[1].alive, 0);
        OW_ASSERT_EQ_INT(csim->players[1].alive, 0);
        OW_ASSERT_EQ_INT(hsim->players[0].combat.kills, 1);
        OW_ASSERT_EQ_INT(csim->players[0].combat.kills, 1);
        OW_ASSERT_EQ_INT(csim->players[1].combat.deaths, 1);
        OW_ASSERT_EQ_INT(csim->effects.clouds[0].on, 0);
        ow_sim_step(csim, 33u); /* no authoritative respawn yet */
        OW_ASSERT_EQ_INT(csim->players[1].alive, 0);

        /* If the client predicted the death too, its body, camera
         * and timers must come back with the host's live snapshot. */
        csim->players[1].combat.body.dead = 1u;
        csim->players[1].combat.body.death_timer_4610 = 32;
        csim->players[1].combat.respawn_ticks = 32;
        ow_sim_sync_slot_to_local_player(csim);
        ow_combat_respawn_player(hsim, 1);
        step_pair(host, hsim, cli, csim, hub, 2);
        OW_ASSERT(csim->players[1].alive && csim->player.hp > 0);
        OW_ASSERT_EQ_INT(csim->player.combat.body.dead, 0);
        OW_ASSERT_EQ_INT(csim->player.combat.body.death_timer_4610, 0);
        OW_ASSERT_EQ_INT(csim->player.combat.respawn_ticks, 0);
    }

    /* 4. CTF Flag Take & Capture (+10 team score) */
    hsim->players[1].alive = 1;
    hsim->players[1].hp    = 50;
    hsim->players[1].combat.team = 1;
    /* Place slot 1 onto team 0's blue flag */
    memcpy(hsim->players[1].pos, hsim->ctf_flags[0].home_pos, sizeof(hsim->players[1].pos));
    step_pair(host, hsim, cli, csim, hub, 3);
    OW_ASSERT_EQ_INT(hsim->ctf_flags[0].state, OW_FLAG_CARRIED);
    OW_ASSERT_EQ_INT(hsim->ctf_flags[0].carrier_slot, 1);
    OW_ASSERT_EQ_INT(csim->ctf_flags[0].state, OW_FLAG_CARRIED);
    /* Move slot 1 back to team 1's red base -> Capture! */
    memcpy(hsim->players[1].pos, hsim->ctf_flags[1].home_pos, sizeof(hsim->players[1].pos));
    step_pair(host, hsim, cli, csim, hub, 4);
    OW_ASSERT_EQ_INT(hsim->ctf_flags[0].state, OW_FLAG_AT_BASE);
    OW_ASSERT_EQ_INT(hsim->mp_team_scores[1], 10);
    OW_ASSERT_EQ_INT(csim->mp_team_scores[1], 10);

    /* 5. Bidirectional Chat */
    OW_ASSERT_EQ_INT(ow_net_session_send_chat(cli, "Flag captured!"), OW_NET_OK);
    step_pair(host, hsim, cli, csim, hub, 4);
    OW_ASSERT_EQ_U32(hchat.count, 1u);
    OW_ASSERT_STREQ(hchat.last_sender, "Darkahn");
    OW_ASSERT_STREQ(hchat.last_text, "Flag captured!");
    OW_ASSERT_EQ_U32(cchat.count, 1u);
    OW_ASSERT_STREQ(cchat.last_text, "Flag captured!");

    OW_ASSERT_EQ_INT(ow_net_session_send_chat(host, "Nice run!"), OW_NET_OK);
    step_pair(host, hsim, cli, csim, hub, 4);
    OW_ASSERT_EQ_U32(cchat.count, 2u);
    OW_ASSERT_STREQ(cchat.last_sender, "Vespera");
    OW_ASSERT_STREQ(cchat.last_text, "Nice run!");

    /* Status, roster & chat JSON serialization */
    OW_ASSERT(ow_net_session_serialize_status_json(cli, jbuf, sizeof(jbuf)) > 0);
    OW_ASSERT(strstr(jbuf, "\"welcomed\":true") != NULL);
    OW_ASSERT(ow_net_session_serialize_roster_json(cli, csim, jbuf, sizeof(jbuf)) > 0);
    OW_ASSERT(strstr(jbuf, "Darkahn") != NULL);
    OW_ASSERT(ow_net_session_serialize_chat_json(cli, jbuf, sizeof(jbuf)) > 0);
    OW_ASSERT(strstr(jbuf, "Nice run!") != NULL);

    /* 0x46754C..0x4675BD. The first report that another pilot died
     * explodes at the old position. The next snapshot must not repeat it. */
    {
        int32_t last[3];
        uint32_t i, heard = 0;
        const ow_fx_cloud *cloud = &csim->effects.clouds[0];
        OW_ASSERT(csim->players[0].active && csim->players[0].hp > 0);
        OW_ASSERT_EQ_INT(cloud->on, 0);
        memcpy(last, csim->players[0].pos, sizeof last);
        csim->audio_event_count = 0u; /* this test has no mixer to drain the queue */
        OW_ASSERT_EQ_INT(ow_net_session_host_apply_damage(host, hsim, 1, 0, 250, 200, 17, NULL), 0);
        step_pair(host, hsim, cli, csim, hub, 4);
        for (i = 0u; i < csim->audio_event_count; i++) {
            const ow_sim_audio_event *ev = &csim->audio_events[i];
            if (ev->op == OW_SOUND_BEGINS && !ev->voice && ev->sfx_id == 0x4F) {
                OW_ASSERT(ev->positional && memcmp(ev->pos, last, sizeof last) == 0);
                heard++;
            }
        }
        OW_ASSERT_EQ_U32(heard, 1u);
        OW_ASSERT(csim->players[0].hp <= 0 && !csim->players[0].alive);
        OW_ASSERT_EQ_INT(cloud->on, 1);
        OW_ASSERT_EQ_INT(cloud->kind, OW_CLOUD_BLAST);
        OW_ASSERT_EQ_INT(cloud->size, 0x80);
        OW_ASSERT(memcmp(cloud->pos, last, sizeof last) == 0);
        OW_ASSERT_EQ_INT(csim->effects.clouds[1].on, 0);
        ow_sim_step(csim, 33u);
        OW_ASSERT(!csim->players[0].alive);

        /* Repeat with a client that still has a live slot and only
         * receives the regular snapshot of the fallen player. */
        csim->players[0].alive = 1;
        csim->players[0].hp = 25;
        memcpy(last, csim->players[0].pos, sizeof last);
        step_pair(host, hsim, cli, csim, hub, 3);
        OW_ASSERT(!csim->players[0].alive);
        OW_ASSERT(csim->effects.clouds[1].on && csim->effects.clouds[1].kind == OW_CLOUD_BLAST);
        OW_ASSERT(memcmp(csim->effects.clouds[1].pos, last, sizeof last) == 0);
        OW_ASSERT_EQ_INT(csim->effects.clouds[2].on, 0);
    }

    /* 6. Mission change */
    OW_ASSERT_EQ_INT(ow_net_session_host_change_mission(host, hsim, "rag2m", "", OW_MP_MODE_FFA, 99u), 0);
    step_pair(host, hsim, cli, csim, hub, 3);
    OW_ASSERT_EQ_U32(csim->mp_mode, OW_MP_MODE_FFA);
    OW_ASSERT_EQ_U32(csim->seed, 99u);

    /* 7. Regression #8: Disconnect while carrying flag sets drop_timer_ms & flag pos,
     *    and ow_net_session_disconnect clears stale session/chat/cached state */
    OW_ASSERT_EQ_INT(ow_net_session_host_change_mission(host, hsim, "arena_ctf", "", OW_MP_MODE_CTF, 42u), 0);
    step_pair(host, hsim, cli, csim, hub, 2);
    hsim->players[1].alive = 1;
    hsim->players[1].hp = 50;
    hsim->players[1].combat.team = 1;
    hsim->ctf_flags[0].active = 1;
    hsim->ctf_flags[0].state = OW_FLAG_CARRIED;
    hsim->ctf_flags[0].carrier_slot = 1;
    hsim->ctf_flags[0].drop_timer_ms = 0;
    hsim->players[1].pos[0] = 3333;
    hsim->players[1].pos[1] = 4444;
    hsim->players[1].pos[2] = 55;
    ow_net_session_disconnect(cli);
    step_pair(host, hsim, cli, csim, hub, 3);
    OW_ASSERT_EQ_INT(csim->mp_client, 0);
    OW_ASSERT_EQ_INT(hsim->players[1].active, 0);
    OW_ASSERT_EQ_INT(hsim->ctf_flags[0].state, OW_FLAG_DROPPED);
    OW_ASSERT_EQ_INT(hsim->ctf_flags[0].carrier_slot, -1);
    OW_ASSERT(hsim->ctf_flags[0].drop_timer_ms > 14000 &&
              hsim->ctf_flags[0].drop_timer_ms <= 15000);
    OW_ASSERT_EQ_INT(hsim->ctf_flags[0].pos[0], 3333);
    OW_ASSERT_EQ_INT(hsim->ctf_flags[0].pos[1], 4444);
    OW_ASSERT_EQ_U32(ow_net_session_get_chat_count(cli), 0u);
    {
        char sbuf[128];
        OW_ASSERT(ow_net_session_get_signal_url(cli, sbuf, sizeof(sbuf)) != 0);
        OW_ASSERT(ow_net_session_serialize_status_json(cli, jbuf, sizeof(jbuf)) > 0);
        OW_ASSERT(strstr(jbuf, "\"role\":\"offline\"") != NULL);
        OW_ASSERT(strstr(jbuf, "\"players\":[]") != NULL);
        OW_ASSERT(strstr(jbuf, "\"recent_chat\":[]") != NULL);
    }

    ow_net_session_destroy(cli);
    ow_net_session_destroy(host);
    ow_net_loopback_hub_destroy(hub);
    ow_sim_destroy(hsim);
    ow_sim_destroy(csim);
    free(hsim);
    free(csim);
}

/* ---------------------------------------------------------------------------
 * Test 2b: Host Authority, norm_deg DoS, Duplicate HELLO, NULL sim & Flag Flip
 * --------------------------------------------------------------------------- */

static void test_host_authority_and_dos_regressions(void)
{
    t_bbuf mbuf;
    ow_mis_mission mis;
    ow_sim *hsim = NULL;
    ow_net_loopback_hub *hub = NULL;
    ow_net_session *host = NULL;
    ow_net_transport *evil = NULL;
    ow_net_session_config hcfg;
    ow_net_config ncfg;
    ow_net_session_desc desc;
    uint8_t pkt[512];
    size_t plen = 0u;
    int i;

    build_mp_arena_mis(&mbuf);
    OW_ASSERT_EQ_INT(ow_mis_parse(mbuf.data, mbuf.len, &mis), 0);
    tbb_free(&mbuf);

    hsim = (ow_sim *)calloc(1u, sizeof(ow_sim));
    OW_ASSERT(hsim != NULL);
    ow_sim_init(hsim);
    OW_ASSERT_EQ_INT(ow_sim_load(hsim, "sec_arena", &mis, NULL, NULL, 7u), 0);

    hub = ow_net_loopback_hub_create();
    OW_ASSERT(hub != NULL);
    OW_ASSERT_EQ_INT(ow_net_session_create(&host), OW_NET_OK);

    ow_net_session_config_defaults(&hcfg);
    hcfg.backend      = "loopback";
    hcfg.callsign     = "Vespera";
    hcfg.session_name = "Security Regression";
    hcfg.mission      = "sec_arena";
    hcfg.mp_mode      = OW_MP_MODE_CTF;
    hcfg.max_players  = 8u;
    hcfg.loopback_hub = hub;
    OW_ASSERT_EQ_INT(ow_net_session_host(host, hsim, &hcfg), OW_NET_OK);

    evil = ow_net_create_loopback();
    OW_ASSERT(evil != NULL);
    ow_net_config_defaults(&ncfg);
    ncfg.local_callsign = "Mallory";
    ncfg.backend_ctx    = hub;
    OW_ASSERT_EQ_INT(ow_net_init(evil, &ncfg), OW_NET_OK);
    ow_net_session_desc_defaults(&desc);
    OW_ASSERT_EQ_INT(ow_net_join(evil, "loopback://host", &desc), OW_NET_OK);

    /* Initial legitimate HELLO */
    {
        ow_msg_hello hello;
        memset(&hello, 0, sizeof(hello));
        snprintf(hello.callsign, sizeof(hello.callsign), "Mallory");
        hello.suit_class = 1;
        hello.proto_ver  = OW_NET_PROTO_VERSION;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_hello(&hello, 1u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(evil, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1), OW_NET_OK);
    }
    for (i = 0; i < 4; i++) {
        ow_net_loopback_hub_advance_ms(hub, 33u);
        (void)ow_net_session_step(host, hsim, 33u);
    }
    OW_ASSERT_EQ_INT(hsim->players[1].active, 1);
    OW_ASSERT_EQ_INT(hsim->players[1].alive, 1);

    /* Regression #1: Extreme finite yaw (1e10f / -1e10f) must NOT hang norm_deg() */
    {
        ow_msg_client_input inp;
        memset(&inp, 0, sizeof(inp));
        inp.seq     = 1u;
        inp.yaw_deg = 1.0e10f;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_input(&inp, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(evil, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 0), OW_NET_OK);
        ow_net_loopback_hub_advance_ms(hub, 33u);
        (void)ow_net_session_step(host, hsim, 33u);
        OW_ASSERT(isfinite(hsim->players[1].yaw_deg));
        OW_ASSERT(hsim->players[1].yaw_deg >= -180.0f && hsim->players[1].yaw_deg <= 180.0f);

        inp.seq     = 2u;
        inp.yaw_deg = -1.0e10f;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_input(&inp, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(evil, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 0), OW_NET_OK);
        ow_net_loopback_hub_advance_ms(hub, 33u);
        (void)ow_net_session_step(host, hsim, 33u);
        OW_ASSERT(isfinite(hsim->players[1].yaw_deg));
        OW_ASSERT(hsim->players[1].yaw_deg >= -180.0f && hsim->players[1].yaw_deg <= 180.0f);
    }

    /* Regression #4b: Team flip via LOADOUT while carrying CTF flag is blocked */
    {
        int32_t host_suit_before = hsim->players[0].combat.suit_class;
        ow_msg_loadout lo;
        hsim->players[1].combat.team = 1;
        hsim->ctf_flags[0].active = 1;
        hsim->ctf_flags[0].state = OW_FLAG_CARRIED;
        hsim->ctf_flags[0].carrier_slot = 1;
        hsim->players[1].combat.carrying_flag_team = 0;
        memset(&lo, 0, sizeof(lo));
        lo.player_slot = 0; /* Spoofed host slot -> host enforces slot 1 */
        lo.suit_class  = (host_suit_before == 2) ? 3 : 2;
        lo.team        = 0; /* Attempt flip from team 1 -> team 0 while carrying flag 0 */
        OW_ASSERT_EQ_INT(ow_net_proto_pack_loadout(&lo, 2u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(evil, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1), OW_NET_OK);
        ow_net_loopback_hub_advance_ms(hub, 33u);
        (void)ow_net_session_step(host, hsim, 33u);
        OW_ASSERT_EQ_INT(hsim->players[1].combat.team, 1); /* Team flip denied while carrying */
        OW_ASSERT_EQ_INT(hsim->ctf_flags[0].state, OW_FLAG_CARRIED);
        OW_ASSERT_EQ_INT(hsim->ctf_flags[0].carrier_slot, 1);
        OW_ASSERT_EQ_INT(hsim->players[0].combat.suit_class, host_suit_before); /* Host slot untouched */
    }

    /* Regression #4a: Duplicate OW_MSG_HELLO must NOT revive/heal/reset deaths/teleport */
    {
        float dir[3] = { 1.0f, 0.0f, 0.0f };
        ow_msg_hello hello2;
        hsim->players[1].pos[0] = 9999;
        OW_ASSERT_EQ_INT(ow_net_session_host_apply_damage(host, hsim, 0, 1, 200, 200, 0, dir), 0);
        OW_ASSERT_EQ_INT(hsim->players[1].alive, 0);
        OW_ASSERT(hsim->players[1].hp <= 0);
        OW_ASSERT_EQ_INT(hsim->players[1].combat.deaths, 1);

        memset(&hello2, 0, sizeof(hello2));
        snprintf(hello2.callsign, sizeof(hello2.callsign), "Cheater");
        hello2.suit_class = 3;
        hello2.proto_ver  = OW_NET_PROTO_VERSION;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_hello(&hello2, 3u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(evil, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1), OW_NET_OK);
        ow_net_loopback_hub_advance_ms(hub, 33u);
        (void)ow_net_session_step(host, hsim, 33u);

        OW_ASSERT_EQ_INT(hsim->players[1].alive, 0);
        OW_ASSERT(hsim->players[1].hp <= 0);
        OW_ASSERT_EQ_INT(hsim->players[1].combat.deaths, 1);
        OW_ASSERT_EQ_INT(hsim->players[1].pos[0], 9999);
    }

    ow_net_leave(evil);
    ow_net_shutdown(evil);
    ow_net_destroy(evil);
    ow_net_session_destroy(host);
    ow_net_loopback_hub_destroy(hub);
    ow_sim_destroy(hsim);
    free(hsim);

    /* Regression #4c: Host with NULL sim safely handles HELLO / INPUT / LOADOUT / CHAT */
    hub = ow_net_loopback_hub_create();
    OW_ASSERT(hub != NULL);
    OW_ASSERT_EQ_INT(ow_net_session_create(&host), OW_NET_OK);
    ow_net_session_config_defaults(&hcfg);
    hcfg.backend      = "loopback";
    hcfg.callsign     = "Vespera";
    hcfg.mission      = "null_sim";
    hcfg.loopback_hub = hub;
    OW_ASSERT_EQ_INT(ow_net_session_host(host, NULL, &hcfg), OW_NET_OK);

    evil = ow_net_create_loopback();
    OW_ASSERT(evil != NULL);
    ow_net_config_defaults(&ncfg);
    ncfg.local_callsign = "NullSimGuest";
    ncfg.backend_ctx    = hub;
    OW_ASSERT_EQ_INT(ow_net_init(evil, &ncfg), OW_NET_OK);
    ow_net_session_desc_defaults(&desc);
    OW_ASSERT_EQ_INT(ow_net_join(evil, "loopback://host", &desc), OW_NET_OK);

    {
        ow_msg_hello hello;
        ow_msg_client_input inp;
        ow_msg_loadout lo;
        ow_msg_chat ch;
        memset(&hello, 0, sizeof(hello));
        snprintf(hello.callsign, sizeof(hello.callsign), "NullSimGuest");
        hello.proto_ver = OW_NET_PROTO_VERSION;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_hello(&hello, 1u, pkt, sizeof(pkt), &plen), 0);
        (void)ow_net_send(evil, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1);
        memset(&inp, 0, sizeof(inp));
        inp.seq = 1u;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_input(&inp, pkt, sizeof(pkt), &plen), 0);
        (void)ow_net_send(evil, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 0);
        memset(&lo, 0, sizeof(lo));
        OW_ASSERT_EQ_INT(ow_net_proto_pack_loadout(&lo, 2u, pkt, sizeof(pkt), &plen), 0);
        (void)ow_net_send(evil, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1);
        memset(&ch, 0, sizeof(ch));
        snprintf(ch.sender, sizeof(ch.sender), "NullSimGuest");
        snprintf(ch.text, sizeof(ch.text), "Hi headless host");
        OW_ASSERT_EQ_INT(ow_net_proto_pack_chat(&ch, 3u, pkt, sizeof(pkt), &plen), 0);
        (void)ow_net_send(evil, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1);
    }
    for (i = 0; i < 4; i++) {
        ow_net_loopback_hub_advance_ms(hub, 33u);
        (void)ow_net_session_step(host, NULL, 33u);
    }
    OW_ASSERT_EQ_U32(ow_net_session_get_chat_count(host), 1u);

    ow_net_leave(evil);
    ow_net_shutdown(evil);
    ow_net_destroy(evil);
    ow_net_session_destroy(host);
    ow_net_loopback_hub_destroy(hub);
}

#else /* OW_STANDALONE_HAVE_NET == 0 */

static void test_net_disabled_session_stubs(void)
{
    ow_net_session *sess = NULL;
    ow_net_session_config cfg;
    char buf[256];

    ow_net_session_config_defaults(&cfg);
    OW_ASSERT(cfg.callsign != NULL && cfg.callsign[0] != '\0');
    OW_ASSERT_STREQ(cfg.callsign, "Pilot");

    OW_ASSERT_EQ_INT(ow_net_session_create(&sess), OW_NET_OK);
    OW_ASSERT(sess != NULL);
    OW_ASSERT_EQ_INT((int)ow_net_session_get_role(sess), (int)OW_NET_ROLE_OFFLINE);
    OW_ASSERT_EQ_INT(ow_net_session_is_connected(sess), 0);
    OW_ASSERT_EQ_INT(ow_net_session_local_slot(sess), 0);
    OW_ASSERT_EQ_INT(ow_net_session_host(sess, NULL, &cfg), OW_NET_ERR_UNSUPPORTED);
    OW_ASSERT_EQ_INT(ow_net_session_join(sess, NULL, &cfg), OW_NET_ERR_UNSUPPORTED);
    OW_ASSERT_EQ_INT(ow_net_session_step(sess, NULL, 33u), 0);
    OW_ASSERT_EQ_INT(ow_net_session_send_chat(sess, "offline"), OW_NET_ERR_UNSUPPORTED);
    OW_ASSERT(ow_net_session_get_signal_url(sess, buf, sizeof(buf)) != 0);
    OW_ASSERT_EQ_U32(ow_net_session_get_chat_count(sess), 0u);
    OW_ASSERT(ow_net_session_serialize_chat_json(sess, buf, sizeof(buf)) > 0);
    OW_ASSERT_STREQ(buf, "[]");
    OW_ASSERT(ow_net_session_serialize_roster_json(sess, NULL, buf, sizeof(buf)) > 0);
    OW_ASSERT(strstr(buf, "\"players\":[]") != NULL);
    OW_ASSERT(ow_net_session_serialize_status_json(sess, buf, sizeof(buf)) > 0);
    OW_ASSERT(strstr(buf, "\"role\":\"offline\"") != NULL);
    ow_net_session_disconnect(sess);
    ow_net_session_destroy(sess);
}

#endif /* OW_STANDALONE_HAVE_NET */

/* ---------------------------------------------------------------------------
 * Test 3: Outwars Dropzone HTTP Client Roundtrip (In-Process Mock Dropzone)
 * --------------------------------------------------------------------------- */

typedef struct mock_dropzone {
    ow_tsock_t listen_fd;
    uint16_t   port;
    volatile int stop;
    int        game_active;
    int        heartbeat_seen;
    int        close_seen;
    uint32_t   cur_players;
    uint8_t   *mis_bytes;
    size_t     mis_len;
    char       mis_sha[OW_SHA256_HEX_SIZE];
#if defined(_WIN32)
    HANDLE     thread;
#else
    pthread_t  thread;
#endif
} mock_dropzone;

static void send_http_resp(ow_tsock_t cfd, int status, const char *status_txt,
                           const char *ctype, const void *body, size_t blen)
{
    char hdr[512];
    int n = snprintf(hdr, sizeof(hdr),
                     "HTTP/1.1 %d %s\r\n"
                     "Content-Type: %s\r\n"
                     "Content-Length: %lu\r\n"
                     "Connection: close\r\n"
                     "\r\n",
                     status, status_txt, ctype, (unsigned long)blen);
    if (n > 0) {
        (void)send(cfd, hdr, n, 0);
    }
    if (body != NULL && blen > 0u) {
        (void)send(cfd, (const char *)body, (int)blen, 0);
    }
}

static void mock_dropzone_serve(mock_dropzone *m)
{
    while (!m->stop) {
        ow_tsock_t cfd;
        char req[4096];
        int got;
        char method[16] = "", path[256] = "";
#if defined(_WIN32)
        fd_set fds;
        struct timeval tv;
        FD_ZERO(&fds);
        FD_SET(m->listen_fd, &fds);
        tv.tv_sec = 0; tv.tv_usec = 50000;
        if (select(0, &fds, NULL, NULL, &tv) <= 0) continue;
#else
        struct pollfd pfd;
        pfd.fd = m->listen_fd; pfd.events = POLLIN; pfd.revents = 0;
        if (poll(&pfd, 1u, 50) <= 0) continue;
#endif
        cfd = accept(m->listen_fd, NULL, NULL);
        if (cfd == OW_TINV_SOCK) continue;

        memset(req, 0, sizeof(req));
        got = (int)recv(cfd, req, (int)sizeof(req) - 1, 0);
        if (got > 0 && sscanf(req, "%15s %255s", method, path) == 2) {
            char body[2048];
            if (strcmp(method, "GET") == 0 && strcmp(path, "/api/v1/rooms") == 0) {
                const char *j = "{\"rooms\":[{\"id\":\"capture-the-flag\",\"name\":\"Capture the Flag\",\"game_count\":1}]}";
                send_http_resp(cfd, 200, "OK", "application/json", j, strlen(j));
            } else if (strcmp(method, "POST") == 0 && strcmp(path, "/api/v1/games") == 0) {
                if (strstr(req, "off_origin_relay") != NULL) {
                    snprintf(body, sizeof(body),
                             "{\"game\":{\"id\":\"gm_evil\",\"room_id\":\"capture-the-flag\","
                             "\"name\":\"Evil Relay\",\"host_callsign\":\"Vespera\","
                             "\"mission\":\"dropzone_test.mis\",\"mode\":\"Capture the Flag\","
                             "\"cur_players\":1,\"max_players\":8,\"has_password\":false,"
                             "\"signaling_mode\":\"relay\","
                             "\"signal_url\":\"http://127.0.0.1:%u/api/v1/games/gm_evil\"},"
                             "\"host_token\":\"ht_secret99\","
                             "\"poll_offers_url\":\"http://evil.example/steal-token\","
                             "\"answer_url\":\"http://127.0.0.1:%u/api/v1/games/gm_evil/answer\"}",
                             (unsigned)m->port, (unsigned)m->port);
                    send_http_resp(cfd, 201, "Created", "application/json", body, strlen(body));
                } else {
                    m->game_active = 1;
                    m->cur_players = 1u;
                    snprintf(body, sizeof(body),
                             "{\"game\":{\"id\":\"gm_test01\",\"room_id\":\"capture-the-flag\","
                             "\"name\":\"Vespera Arena\",\"host_callsign\":\"Vespera\","
                             "\"mission\":\"dropzone_test.mis\",\"mode\":\"Capture the Flag\","
                             "\"cur_players\":1,\"max_players\":8,\"has_password\":false,"
                             "\"signaling_mode\":\"relay\","
                             "\"signal_url\":\"http://127.0.0.1:%u/api/v1/games/gm_test01\","
                             "\"custom_mission\":{\"name\":\"dropzone_test.mis\",\"url\":\"/mission/dropzone_test.mis\"}},"
                             "\"host_token\":\"ht_secret99\","
                             "\"poll_offers_url\":\"http://127.0.0.1:%u/api/v1/games/gm_test01/poll-offers\","
                             "\"answer_url\":\"http://127.0.0.1:%u/api/v1/games/gm_test01/answer\"}",
                             (unsigned)m->port, (unsigned)m->port, (unsigned)m->port);
                    send_http_resp(cfd, 201, "Created", "application/json", body, strlen(body));
                }
            } else if (strcmp(method, "GET") == 0 && strcmp(path, "/api/v1/games?room=off_origin") == 0) {
                snprintf(body, sizeof(body),
                         "{\"games\":[{\"id\":\"gm_ssrf\",\"room_id\":\"capture-the-flag\","
                         "\"name\":\"SSRF Game\",\"host_callsign\":\"Mallory\","
                         "\"mission\":\"evil.mis\",\"mode\":\"Free For All\","
                         "\"cur_players\":1,\"max_players\":8,\"has_password\":false,"
                         "\"signaling_mode\":\"relay\","
                         "\"signal_url\":\"http://evil.example/api/v1/games/gm_ssrf\","
                         "\"custom_mission\":{\"name\":\"evil.mis\",\"url\":\"http://169.254.169.254/mission/evil.mis\"}}]}");
                send_http_resp(cfd, 200, "OK", "application/json", body, strlen(body));
            } else if (strcmp(method, "GET") == 0 && strcmp(path, "/test/trunc_cl") == 0) {
                const char *raw_resp =
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 500\r\n"
                    "Connection: close\r\n"
                    "\r\n"
                    "0123456789";
                (void)send(cfd, raw_resp, (int)strlen(raw_resp), 0);
            } else if (strcmp(method, "GET") == 0 && strcmp(path, "/test/keepalive_cl") == 0) {
                const char *raw_resp =
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Length: 4\r\n"
                    "Connection: keep-alive\r\n"
                    "\r\n"
                    "OKAY";
                (void)send(cfd, raw_resp, (int)strlen(raw_resp), 0);
                /* Keep socket briefly open so socket client MUST stop on Content-Length */
                {
#if defined(_WIN32)
                    Sleep(250);
#else
                    struct timespec ts = { 0, 250000000L };
                    (void)nanosleep(&ts, NULL);
#endif
                }
            } else if (strcmp(method, "GET") == 0 && strcmp(path, "/api/v1/games?room=trunc_u") == 0) {
                /* Regression #2: 1023-byte JSON ending in "\u (heap OOB read guard) */
                char evil_json[1024];
                memset(evil_json, ' ', 1023u);
                memcpy(evil_json, "{\"games\":[{\"id\":\"", 17u);
                evil_json[1021] = '\\';
                evil_json[1022] = 'u';
                evil_json[1023] = '\0';
                send_http_resp(cfd, 200, "OK", "application/json", evil_json, 1023u);
            } else if (strcmp(method, "GET") == 0 && strcmp(path, "/api/v1/games?room=unchunked_hdr") == 0) {
                /* Regression #6a: "unchunked" in Server header must NOT trigger chunked decoding */
                const char *raw_resp =
                    "HTTP/1.1 200 OK\r\n"
                    "Server: unchunked-proxy\r\n"
                    "Content-Type: application/json\r\n"
                    "Content-Length: 12\r\n"
                    "Connection: close\r\n"
                    "\r\n"
                    "{\"games\":[]}";
                (void)send(cfd, raw_resp, (int)strlen(raw_resp), 0);
            } else if (strcmp(method, "GET") == 0 && strcmp(path, "/api/v1/games?room=valid_chunked") == 0) {
                /* Regression #6b: Proper Transfer-Encoding: chunked */
                const char *raw_resp =
                    "HTTP/1.1 200 OK\r\n"
                    "Transfer-Encoding: chunked\r\n"
                    "Content-Type: application/json\r\n"
                    "Connection: close\r\n"
                    "\r\n"
                    "c\r\n{\"games\":[]}\r\n0\r\n\r\n";
                (void)send(cfd, raw_resp, (int)strlen(raw_resp), 0);
            } else if (strcmp(method, "GET") == 0 && strcmp(path, "/api/v1/games?room=trunc_chunked") == 0) {
                /* Regression #6c: Truncated chunked response missing terminating 0\r\n\r\n */
                const char *raw_resp =
                    "HTTP/1.1 200 OK\r\n"
                    "Transfer-Encoding: chunked\r\n"
                    "Connection: close\r\n"
                    "\r\n"
                    "5\r\nhello\r\n";
                (void)send(cfd, raw_resp, (int)strlen(raw_resp), 0);
            } else if (strcmp(method, "GET") == 0 && strncmp(path, "/api/v1/games", 13u) == 0) {
                if (m->game_active) {
                    snprintf(body, sizeof(body),
                             "{\"games\":[{\"id\":\"gm_test01\",\"room_id\":\"capture-the-flag\","
                             "\"name\":\"Vespera Arena\",\"host_callsign\":\"Vespera\","
                             "\"mission\":\"dropzone_test.mis\",\"mode\":\"Capture the Flag\","
                             "\"cur_players\":%u,\"max_players\":8,\"has_password\":false,"
                             "\"signaling_mode\":\"relay\","
                             "\"signal_url\":\"http://127.0.0.1:%u/api/v1/games/gm_test01\","
                             "\"custom_mission\":{\"name\":\"dropzone_test.mis\",\"url\":\"/mission/dropzone_test.mis\"}}]}",
                             (unsigned)m->cur_players, (unsigned)m->port);
                } else {
                    snprintf(body, sizeof(body), "{\"games\":[]}");
                }
                send_http_resp(cfd, 200, "OK", "application/json", body, strlen(body));
            } else if (strcmp(method, "POST") == 0 &&
                       strcmp(path, "/api/v1/games/gm_test01/heartbeat") == 0) {
                if (strstr(req, "ht_secret99") != NULL) {
                    m->heartbeat_seen = 1;
                    m->cur_players = 2u;
                    snprintf(body, sizeof(body), "{\"id\":\"gm_test01\",\"cur_players\":2}");
                    send_http_resp(cfd, 200, "OK", "application/json", body, strlen(body));
                } else {
                    send_http_resp(cfd, 401, "Unauthorized", "application/json", "{}", 2u);
                }
            } else if (strcmp(method, "DELETE") == 0 &&
                       strcmp(path, "/api/v1/games/gm_test01") == 0) {
                if (strstr(req, "ht_secret99") != NULL) {
                    m->game_active = 0;
                    m->close_seen = 1;
                    send_http_resp(cfd, 204, "No Content", "application/json", NULL, 0u);
                } else {
                    send_http_resp(cfd, 401, "Unauthorized", "application/json", "{}", 2u);
                }
            } else if (strcmp(method, "GET") == 0 && strcmp(path, "/api/v1/missions") == 0) {
                snprintf(body, sizeof(body),
                         "{\"missions\":[{\"name\":\"dropzone_test.mis\",\"version\":\"v1.9\","
                         "\"sha256\":\"%s\",\"size_bytes\":%lu,\"url\":\"/mission/dropzone_test.mis\"}]}",
                         m->mis_sha, (unsigned long)m->mis_len);
                send_http_resp(cfd, 200, "OK", "application/json", body, strlen(body));
            } else if (strcmp(method, "GET") == 0 && strcmp(path, "/mission/dropzone_test.mis") == 0) {
                send_http_resp(cfd, 200, "OK", "application/octet-stream", m->mis_bytes, m->mis_len);
            } else if (strcmp(method, "GET") == 0 && strcmp(path, "/mission/bad_magic.mis") == 0) {
                const char *bad = "NOT_AN_OUTWARS_MISSION_FILE";
                send_http_resp(cfd, 200, "OK", "application/octet-stream", bad, strlen(bad));
            } else if (strcmp(method, "GET") == 0 && strcmp(path, "/mission/trunc_mis.mis") == 0) {
                const uint8_t trunc[32] = {
                    0x14u, 'M','i','s','s','i','o','n',' ','B','u','i','l','d','e','r',' ','v','1','.','9',
                    0x06u, 'T','r','u','n','c','!'
                };
                send_http_resp(cfd, 200, "OK", "application/octet-stream", trunc, sizeof(trunc));
            } else {
                send_http_resp(cfd, 404, "Not Found", "application/json", "{\"error\":\"not found\"}", 21u);
            }
        }
        ow_tsock_close(cfd);
    }
}

#if defined(_WIN32)
static unsigned __stdcall mock_dropzone_proc(void *arg) { mock_dropzone_serve((mock_dropzone *)arg); return 0u; }
#else
static void *mock_dropzone_proc(void *arg) { mock_dropzone_serve((mock_dropzone *)arg); return NULL; }
#endif

static void test_dropzone_http_client_roundtrip(void)
{
    mock_dropzone srv;
    t_bbuf mis_buf;
    struct sockaddr_in addr;
    socklen_t alen = (socklen_t)sizeof(addr);
    char lobby_url[128];
    char rooms_json[1024];
    ow_lobby_create_req creq;
    ow_lobby_created_game created;
    ow_lobby_game_info games[8];
    ow_lobby_mission_info missions[8];
    uint32_t gcount = 0u, mcount = 0u;
    const char *tmp_env = getenv("OW_TEST_TEMP_DIR");
    char dest_dir[256];
    char saved_path[512];
    int opt = 1;

#if defined(_WIN32)
    WSADATA wsa;
    (void)WSAStartup(MAKEWORD(2, 2), &wsa);
#endif

    memset(&srv, 0, sizeof(srv));
    build_mp_arena_mis(&mis_buf);
    srv.mis_bytes = mis_buf.data;
    srv.mis_len   = mis_buf.len;
    ow_sha256_hex(srv.mis_bytes, srv.mis_len, srv.mis_sha);

    srv.listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    OW_ASSERT(srv.listen_fd != OW_TINV_SOCK);
    (void)setsockopt(srv.listen_fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, (socklen_t)sizeof(opt));

    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port        = 0;
    OW_ASSERT_EQ_INT(bind(srv.listen_fd, (struct sockaddr *)&addr, (socklen_t)sizeof(addr)), 0);
    OW_ASSERT_EQ_INT(listen(srv.listen_fd, 8), 0);
    OW_ASSERT_EQ_INT(getsockname(srv.listen_fd, (struct sockaddr *)&addr, &alen), 0);
    srv.port = ntohs(addr.sin_port);
    OW_ASSERT(srv.port > 0u);

#if defined(_WIN32)
    srv.thread = (HANDLE)_beginthreadex(NULL, 0u, mock_dropzone_proc, &srv, 0u, NULL);
    OW_ASSERT(srv.thread != NULL);
#else
    OW_ASSERT_EQ_INT(pthread_create(&srv.thread, NULL, mock_dropzone_proc, &srv), 0);
#endif

    snprintf(lobby_url, sizeof(lobby_url), "http://127.0.0.1:%u", (unsigned)srv.port);

    /* 1. GET /api/v1/rooms */
    OW_ASSERT_EQ_INT(ow_lobby_list_rooms_json(lobby_url, rooms_json, sizeof(rooms_json)), OW_NET_OK);
    OW_ASSERT(strstr(rooms_json, "capture-the-flag") != NULL);

    /* 2. POST /api/v1/games */
    memset(&creq, 0, sizeof(creq));
    creq.room           = "capture-the-flag";
    creq.name           = "Vespera Arena";
    creq.host_callsign  = "Vespera";
    creq.mission        = "dropzone_test.mis";
    creq.mode           = "Capture the Flag";
    creq.signaling_mode = "relay";
    creq.max_players    = 8u;
    OW_ASSERT_EQ_INT(ow_lobby_create_game(lobby_url, &creq, &created), OW_NET_OK);
    OW_ASSERT_STREQ(created.game_id, "gm_test01");
    OW_ASSERT_STREQ(created.host_token, "ht_secret99");
    OW_ASSERT(strstr(created.signal_url, "/api/v1/games/gm_test01") != NULL);
    OW_ASSERT(strstr(created.poll_offers_url, "/poll-offers") != NULL);
    OW_ASSERT(strstr(created.answer_url, "/answer") != NULL);

    /* 3. GET /api/v1/games */
    OW_ASSERT_EQ_INT(ow_lobby_list_games(lobby_url, "capture-the-flag", games, 8u, &gcount), OW_NET_OK);
    OW_ASSERT_EQ_U32(gcount, 1u);
    OW_ASSERT_STREQ(games[0].id, "gm_test01");
    OW_ASSERT_STREQ(games[0].host_callsign, "Vespera");
    OW_ASSERT_STREQ(games[0].signaling_mode, "relay");
    OW_ASSERT(strstr(games[0].custom_mission_url, "/mission/dropzone_test.mis") != NULL);

    /* 4. POST /api/v1/games/{id}/heartbeat */
    OW_ASSERT_EQ_INT(ow_lobby_heartbeat_game(lobby_url, created.game_id, created.host_token, 2u), OW_NET_OK);
    OW_ASSERT_EQ_INT(srv.heartbeat_seen, 1);

    /* 5. GET /api/v1/missions */
    OW_ASSERT_EQ_INT(ow_lobby_list_missions(lobby_url, missions, 8u, &mcount), OW_NET_OK);
    OW_ASSERT_EQ_U32(mcount, 1u);
    OW_ASSERT_STREQ(missions[0].name, "dropzone_test.mis");
    OW_ASSERT_STREQ(missions[0].version, "v1.9");
    OW_ASSERT_STREQ(missions[0].sha256, srv.mis_sha);
    OW_ASSERT(missions[0].size_bytes == (uint64_t)srv.mis_len);

    /* 6. GET /mission/{name} + SHA-256 verification + security checks */
    snprintf(dest_dir, sizeof(dest_dir), "%s",
             (tmp_env != NULL && tmp_env[0] != '\0') ? tmp_env : "/tmp/ow_mp_test_dl");
    (void)ow_test_mkdir(dest_dir);
    OW_ASSERT_EQ_INT(ow_lobby_download_mission(lobby_url, "dropzone_test.mis", dest_dir,
                                               saved_path, sizeof(saved_path)), OW_NET_OK);
    {
        FILE *fp = fopen(saved_path, "rb");
        uint8_t *rbuf;
        size_t rlen;
        char dl_sha[OW_SHA256_HEX_SIZE];
        OW_ASSERT(fp != NULL);
        rbuf = (uint8_t *)malloc(srv.mis_len + 16u);
        OW_ASSERT(rbuf != NULL);
        rlen = fread(rbuf, 1u, srv.mis_len + 16u, fp);
        fclose(fp);
        OW_ASSERT_EQ_SIZE(rlen, srv.mis_len);
        ow_sha256_hex(rbuf, rlen, dl_sha);
        OW_ASSERT_STREQ(dl_sha, srv.mis_sha);
        free(rbuf);
        (void)remove(saved_path);
    }

    /* Security: reject invalid .MIS magic, truncated/corrupt .MIS, mismatched SHA-256,
     * DOS reserved stems, retail stock names, off-origin SSRF, NULL lobby_url, and CRLF */
    OW_ASSERT_EQ_INT(ow_lobby_download_mission_verified(lobby_url, "dropzone_test.mis", srv.mis_sha,
                                                        dest_dir, saved_path, sizeof(saved_path)),
                     OW_NET_OK);
    (void)remove(saved_path);
    OW_ASSERT_EQ_INT(ow_lobby_download_mission_verified(
                         lobby_url, "dropzone_test.mis",
                         "0000000000000000000000000000000000000000000000000000000000000000",
                         dest_dir, saved_path, sizeof(saved_path)),
                     OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_lobby_download_mission(lobby_url, "trunc_mis.mis", dest_dir,
                                               saved_path, sizeof(saved_path)), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_lobby_download_mission(lobby_url, "CON.mis", dest_dir,
                                               saved_path, sizeof(saved_path)), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_lobby_download_mission(lobby_url, "NUL.mis", dest_dir,
                                               saved_path, sizeof(saved_path)), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_lobby_download_mission(lobby_url, "Mik01.mis", dest_dir,
                                               saved_path, sizeof(saved_path)), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_lobby_download_mission(lobby_url, "mikhal1m.mis", dest_dir,
                                               saved_path, sizeof(saved_path)), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_lobby_download_mission(NULL, "dropzone_test.mis", dest_dir,
                                               saved_path, sizeof(saved_path)), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_lobby_download_mission(lobby_url, "http://169.254.169.254/mission/meta.mis",
                                               dest_dir, saved_path, sizeof(saved_path)),
                     OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_lobby_download_mission(lobby_url, "http://127.0.0.1@evil.example/mission/a.mis",
                                               dest_dir, saved_path, sizeof(saved_path)),
                     OW_NET_ERR_SECURITY);
    /* Off-origin relay URLs on POST /api/v1/games MUST fail with OW_NET_ERR_SECURITY */
    {
        ow_lobby_create_req bad_creq = creq;
        ow_lobby_created_game bad_created;
        bad_creq.name = "off_origin_relay";
        OW_ASSERT_EQ_INT(ow_lobby_create_game(lobby_url, &bad_creq, &bad_created), OW_NET_ERR_SECURITY);
    }
    /* Off-origin custom_mission.url & relay signal_url in GET /api/v1/games MUST be stripped */
    {
        ow_lobby_game_info ogames[4];
        uint32_t ogcount = 0u;
        OW_ASSERT_EQ_INT(ow_lobby_list_games(lobby_url, "off_origin", ogames, 4u, &ogcount), OW_NET_OK);
        OW_ASSERT_EQ_U32(ogcount, 1u);
        OW_ASSERT_STREQ(ogames[0].custom_mission_url, "");
        OW_ASSERT_STREQ(ogames[0].signal_url, "");
    }
    /* Non-curl HTTP/1.1 socket fallback: truncated Content-Length fails cleanly;
     * valid Content-Length completes without hanging on keep-alive */
    {
        char test_url[256];
        uint32_t st = 0u;
        uint8_t *rb = NULL;
        size_t rl = 0u;
        snprintf(test_url, sizeof(test_url), "%s/test/trunc_cl", lobby_url);
        OW_ASSERT_EQ_INT(ow_lobby_http_request_socket(test_url, "GET", NULL, NULL, NULL, 0u,
                                                      2000u, 4096u, &st, &rb, &rl),
                         OW_NET_ERR_IO);
        OW_ASSERT(rb == NULL);

        snprintf(test_url, sizeof(test_url), "%s/test/keepalive_cl", lobby_url);
        OW_ASSERT_EQ_INT(ow_lobby_http_request_socket(test_url, "GET", NULL, NULL, NULL, 0u,
                                                      2000u, 4096u, &st, &rb, &rl),
                         OW_NET_OK);
        OW_ASSERT_EQ_U32(st, 200u);
        OW_ASSERT_EQ_SIZE(rl, 4u);
        OW_ASSERT_MEMEQ(rb, "OKAY", 4u);
        free(rb);
    }
    OW_ASSERT_EQ_INT(ow_lobby_download_mission(lobby_url, "bad_magic.mis", dest_dir,
                                               saved_path, sizeof(saved_path)), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_lobby_download_mission(lobby_url, "../evil.mis", dest_dir,
                                               saved_path, sizeof(saved_path)), OW_NET_ERR_SECURITY);
    {
        char mixed_url[256];
        snprintf(mixed_url, sizeof(mixed_url), "%s/mission/%%2e%%2E/evil.mis", lobby_url);
        OW_ASSERT_EQ_INT(ow_lobby_download_mission(lobby_url, mixed_url, dest_dir,
                                                   saved_path, sizeof(saved_path)), OW_NET_ERR_SECURITY);
        snprintf(mixed_url, sizeof(mixed_url), "%s/mission/a%%2fb.mis", lobby_url);
        OW_ASSERT_EQ_INT(ow_lobby_download_mission(lobby_url, mixed_url, dest_dir,
                                                   saved_path, sizeof(saved_path)), OW_NET_ERR_SECURITY);
    }

    /* Regression #3: Reject HTTP header CRLF injection in both curl and no-curl modes */
    OW_ASSERT_EQ_INT(ow_lobby_heartbeat_game(lobby_url, created.game_id,
                                             "tok123\r\nX-Injected: pwned", 2u),
                     OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_lobby_close_game(lobby_url, created.game_id, "tok\nEvil: 1"),
                     OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_lobby_http_request(lobby_url, "GET\r\nX: 1", NULL, NULL,
                                           NULL, 0u, 2000u, 1024u, NULL, NULL, NULL),
                     OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_lobby_http_request(lobby_url, "GET", "X-Bad:Hdr", "ok",
                                           NULL, 0u, 2000u, 1024u, NULL, NULL, NULL),
                     OW_NET_ERR_SECURITY);

    /* Regression #2: Truncated \u in JSON must not trigger heap OOB read */
    (void)ow_lobby_list_games(lobby_url, "trunc_u", games, 8u, &gcount);

    /* Regression #6: Unchunked Server header, valid chunked, and truncated chunked rejection */
    OW_ASSERT_EQ_INT(ow_lobby_list_games(lobby_url, "unchunked_hdr", games, 8u, &gcount), OW_NET_OK);
    OW_ASSERT_EQ_U32(gcount, 0u);
    OW_ASSERT_EQ_INT(ow_lobby_list_games(lobby_url, "valid_chunked", games, 8u, &gcount), OW_NET_OK);
    OW_ASSERT_EQ_U32(gcount, 0u);
    OW_ASSERT(ow_lobby_list_games(lobby_url, "trunc_chunked", games, 8u, &gcount) != OW_NET_OK);

#if !defined(_WIN32)
    /* Regression #5: Predictable .tmp symlink and target symlink must never be clobbered */
    {
        char victim_path[384];
        char tmp_link[384];
        char tgt_link[384];
        char vbuf[32];
        FILE *vf;
        snprintf(victim_path, sizeof(victim_path), "%s/victim_guard.txt", dest_dir);
        snprintf(tmp_link, sizeof(tmp_link), "%s/dropzone_test.mis.tmp", dest_dir);
        snprintf(tgt_link, sizeof(tgt_link), "%s/dropzone_test.mis", dest_dir);
        (void)unlink(tmp_link);
        (void)unlink(tgt_link);
        vf = fopen(victim_path, "wb");
        OW_ASSERT(vf != NULL);
        OW_ASSERT_EQ_SIZE(fwrite("KEEP_ME", 1u, 7u, vf), 7u);
        fclose(vf);

        OW_ASSERT_EQ_INT(symlink(victim_path, tmp_link), 0);
        OW_ASSERT_EQ_INT(ow_lobby_download_mission(lobby_url, "dropzone_test.mis", dest_dir,
                                                   saved_path, sizeof(saved_path)), OW_NET_OK);
        (void)unlink(saved_path);
        (void)unlink(tmp_link);

        vf = fopen(victim_path, "rb");
        OW_ASSERT(vf != NULL);
        memset(vbuf, 0, sizeof(vbuf));
        OW_ASSERT_EQ_SIZE(fread(vbuf, 1u, 7u, vf), 7u);
        fclose(vf);
        OW_ASSERT_STREQ(vbuf, "KEEP_ME");

        OW_ASSERT_EQ_INT(symlink(victim_path, tgt_link), 0);
        OW_ASSERT_EQ_INT(ow_lobby_download_mission(lobby_url, "dropzone_test.mis", dest_dir,
                                                   saved_path, sizeof(saved_path)),
                         OW_NET_ERR_SECURITY);
        (void)unlink(tgt_link);
        (void)unlink(victim_path);
    }
#endif

    /* 7. DELETE /api/v1/games/{id} */
    OW_ASSERT_EQ_INT(ow_lobby_close_game(lobby_url, created.game_id, created.host_token), OW_NET_OK);
    OW_ASSERT_EQ_INT(srv.close_seen, 1);

    srv.stop = 1;
#if defined(_WIN32)
    (void)WaitForSingleObject(srv.thread, 3000u);
    CloseHandle(srv.thread);
#else
    (void)pthread_join(srv.thread, NULL);
#endif
    ow_tsock_close(srv.listen_fd);
    tbb_free(&mis_buf);
}

/* ---------------------------------------------------------------------------
 * Test 4: Live Native WebRTC (libdatachannel) OWP2 Handshake + Sync + Chat
 * --------------------------------------------------------------------------- */

#if (!defined(OW_STANDALONE_HAVE_NET) || OW_STANDALONE_HAVE_NET) && \
    defined(OW_HAVE_WEBRTC) && OW_HAVE_WEBRTC
static void test_native_webrtc_owp2_session(void)
{
    t_bbuf mbuf;
    ow_mis_mission mis;
    ow_sim *hsim = NULL;
    ow_sim *csim = NULL;
    ow_net_session *host = NULL;
    ow_net_session *cli  = NULL;
    ow_net_session_config hcfg, ccfg;
    char sig_url[256];
    chat_capture hchat, cchat;
    int step;

    build_mp_arena_mis(&mbuf);
    OW_ASSERT_EQ_INT(ow_mis_parse(mbuf.data, mbuf.len, &mis), 0);
    tbb_free(&mbuf);

    hsim = (ow_sim *)calloc(1u, sizeof(ow_sim));
    csim = (ow_sim *)calloc(1u, sizeof(ow_sim));
    OW_ASSERT(hsim != NULL && csim != NULL);
    ow_sim_init(hsim);
    ow_sim_init(csim);
    OW_ASSERT_EQ_INT(ow_sim_load(hsim, "webrtc_arena", &mis, NULL, NULL, 7u), 0);
    OW_ASSERT_EQ_INT(ow_sim_load(csim, "webrtc_arena", &mis, NULL, NULL, 7u), 0);

    OW_ASSERT_EQ_INT(ow_net_session_create(&host), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_session_create(&cli), OW_NET_OK);
    memset(&hchat, 0, sizeof(hchat));
    memset(&cchat, 0, sizeof(cchat));

    ow_net_session_config_defaults(&hcfg);
    hcfg.backend      = "webrtc";
    hcfg.callsign     = "Vespera";
    hcfg.session_name = "WebRTC OWP2 Test";
    hcfg.mission      = "webrtc_arena";
    hcfg.mp_mode      = OW_MP_MODE_FFA;
    hcfg.max_players  = 4u;
    hcfg.signal_port  = 0u; /* ephemeral */
    hcfg.lan_port     = 0u; /* ephemeral */
    hcfg.chat_cb      = on_test_chat;
    hcfg.chat_ctx     = &hchat;
    OW_ASSERT_EQ_INT(ow_net_session_host(host, hsim, &hcfg), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_session_get_signal_url(host, sig_url, sizeof(sig_url)), 0);

    ow_net_session_config_defaults(&ccfg);
    ccfg.backend    = "webrtc";
    ccfg.signal_url = sig_url;
    ccfg.callsign   = "WebRtcGuest";
    ccfg.chat_cb    = on_test_chat;
    ccfg.chat_ctx   = &cchat;
    OW_ASSERT_EQ_INT(ow_net_session_join(cli, csim, &ccfg), OW_NET_OK);

    /* Pump up to 3 seconds for real DTLS/SCTP "ow-rel" + "ow-unrel" OWP2 exchange */
    for (step = 0; step < 90; step++) {
        ow_sim_step(hsim, 33u);
        (void)ow_net_session_step(host, hsim, 33u);
        ow_sim_step(csim, 33u);
        (void)ow_net_session_step(cli, csim, 33u);
        if (ow_net_session_local_slot(cli) == 1 && csim->players[0].active) {
            break;
        }
        ow_test_sleep_ms(20u);
    }
    OW_ASSERT_EQ_INT(ow_net_session_local_slot(cli), 1);
    OW_ASSERT_EQ_INT(hsim->players[1].active, 1);

    /* Exchange live WebRTC reliable chat */
    OW_ASSERT_EQ_INT(ow_net_session_send_chat(cli, "Hello over libdatachannel!"), OW_NET_OK);
    for (step = 0; step < 40 && (hchat.count == 0u || cchat.count == 0u); step++) {
        (void)ow_net_session_step(host, hsim, 33u);
        (void)ow_net_session_step(cli, csim, 33u);
        ow_test_sleep_ms(20u);
    }
    OW_ASSERT(hchat.count >= 1u);
    OW_ASSERT(cchat.count >= 1u);
    OW_ASSERT_STREQ(cchat.last_text, "Hello over libdatachannel!");

    ow_net_session_destroy(cli);
    ow_net_session_destroy(host);
    ow_sim_destroy(hsim);
    ow_sim_destroy(csim);
    free(hsim);
    free(csim);
}
#endif

/* ---------------------------------------------------------------------------
 * Test 3b: Security Audit Regressions (OWP2 Forgery, Mid-Match LOADOUT, Tech
 *          Rules, Carrier Flip, Pre-Welcome, Rate Limits, .MIS/Sim UB)
 * --------------------------------------------------------------------------- */

#if !defined(OW_STANDALONE_HAVE_NET) || OW_STANDALONE_HAVE_NET
static void test_sec_audit_owp2_and_mis_hardening(void)
{
    t_bbuf mbuf;
    ow_mis_mission mis;
    ow_sim *hsim = NULL;
    ow_sim *bsim = NULL;
    ow_net_loopback_hub *hub = NULL;
    ow_net_session *host = NULL;
    ow_net_session *bob  = NULL;
    ow_net_transport *mallory = NULL;
    ow_net_transport *unwelcomed = NULL;
    ow_net_session_config hcfg, bcfg;
    ow_net_config ncfg;
    ow_net_session_desc desc;
    chat_capture hchat, bchat;
    uint8_t pkt[2048];
    size_t plen = 0u;
    uint32_t bob_peer_id;
    int i;

    build_mp_arena_mis(&mbuf);
    OW_ASSERT_EQ_INT(ow_mis_parse(mbuf.data, mbuf.len, &mis), 0);
    tbb_free(&mbuf);

    hsim = (ow_sim *)calloc(1u, sizeof(ow_sim));
    bsim = (ow_sim *)calloc(1u, sizeof(ow_sim));
    OW_ASSERT(hsim != NULL && bsim != NULL);
    ow_sim_init(hsim);
    ow_sim_init(bsim);
    OW_ASSERT_EQ_INT(ow_sim_load(hsim, "audit_arena", &mis, NULL, NULL, 11u), 0);
    OW_ASSERT_EQ_INT(ow_sim_load(bsim, "audit_arena", &mis, NULL, NULL, 11u), 0);

    hub = ow_net_loopback_hub_create();
    OW_ASSERT(hub != NULL);
    OW_ASSERT_EQ_INT(ow_net_session_create(&host), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_session_create(&bob), OW_NET_OK);
    memset(&hchat, 0, sizeof(hchat));
    memset(&bchat, 0, sizeof(bchat));

    ow_net_session_config_defaults(&hcfg);
    hcfg.backend      = "loopback";
    hcfg.callsign     = "Vespera";
    hcfg.mission      = "audit_arena";
    hcfg.mp_mode      = OW_MP_MODE_CTF;
    hcfg.max_players  = 8u;
    hcfg.seed         = 11u;
    hcfg.loopback_hub = hub;
    hcfg.chat_cb      = on_test_chat;
    hcfg.chat_ctx     = &hchat;
    OW_ASSERT_EQ_INT(ow_net_session_host(host, hsim, &hcfg), OW_NET_OK);

    /* Raw guest 1 (Mallory) joins -> slot 1 */
    mallory = ow_net_create_loopback();
    OW_ASSERT(mallory != NULL);
    ow_net_config_defaults(&ncfg);
    ncfg.local_callsign = "Mallory";
    ncfg.backend_ctx    = hub;
    OW_ASSERT_EQ_INT(ow_net_init(mallory, &ncfg), OW_NET_OK);
    ow_net_session_desc_defaults(&desc);
    OW_ASSERT_EQ_INT(ow_net_join(mallory, "loopback://host", &desc), OW_NET_OK);

    /* HELLO with out-of-range weapons (99) MUST be sanitized to -1 (never Plasma Cannon/Designator) */
    {
        ow_msg_hello h;
        memset(&h, 0, sizeof(h));
        snprintf(h.callsign, sizeof(h.callsign), "Mal\x1b\r\nlory");
        h.suit_class = 2;
        h.gender     = 0;
        for (i = 0; i < 5; i++) h.weapons[i] = 99;
        h.proto_ver  = OW_NET_PROTO_VERSION;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_hello(&h, 1u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(mallory, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1), OW_NET_OK);
    }

    /* Legitimate guest 2 (Bob) joins -> slot 2 */
    ow_net_session_config_defaults(&bcfg);
    bcfg.backend      = "loopback";
    bcfg.callsign     = "Bob";
    bcfg.loopback_hub = hub;
    bcfg.chat_cb      = on_test_chat;
    bcfg.chat_ctx     = &bchat;
    OW_ASSERT_EQ_INT(ow_net_session_join(bob, bsim, &bcfg), OW_NET_OK);

    for (i = 0; i < 6; i++) {
        ow_net_loopback_hub_advance_ms(hub, 33u);
        (void)ow_net_session_step(host, hsim, 33u);
        (void)ow_net_session_step(bob, bsim, 33u);
    }
    OW_ASSERT_EQ_INT(hsim->players[1].active, 1);
    OW_ASSERT_STREQ(hsim->players[1].callsign, "Mallory"); /* Control chars stripped */
    OW_ASSERT(hsim->players[1].combat.weapon_ids[1] != OW_WEAP_PLASMA_CANNON);
    OW_ASSERT(hsim->players[1].combat.weapon_ids[2] != OW_WEAP_DESIGNATOR);
    OW_ASSERT_EQ_INT(ow_net_session_local_slot(bob), 2);
    bob_peer_id = hsim->players[2].peer_id;
    OW_ASSERT(bob_peer_id >= 2u);

    /* 1. CRITICAL: Guest-to-guest forged host packets MUST be ignored by Bob */
    {
        ow_msg_welcome fw;
        ow_msg_world_snapshot fs;
        ow_msg_chat fc;
        int32_t ts[2] = { 99, 0 };

        memset(&fw, 0, sizeof(fw));
        fw.assigned_slot = 0;
        fw.seed          = 999u;
        fw.mp_mode       = OW_MP_MODE_FFA;
        snprintf(fw.mission, sizeof(fw.mission), "pwned");
        snprintf(fw.custom_mis_url, sizeof(fw.custom_mis_url), "http://evil.example/mission/pwned.mis");
        OW_ASSERT_EQ_INT(ow_net_proto_pack_welcome(&fw, 10u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(mallory, bob_peer_id, pkt, (uint32_t)plen, 1), OW_NET_OK);

        OW_ASSERT_EQ_INT(ow_net_proto_pack_mission_change("pwned", "http://evil.example/mission/pwned.mis",
                                                          OW_MP_MODE_FFA, 777u, 11u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(mallory, bob_peer_id, pkt, (uint32_t)plen, 1), OW_NET_OK);

        memset(&fs, 0, sizeof(fs));
        fs.tick = 999999u;
        fs.match_over = 1u;
        fs.team_scores[0] = 999;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_snapshot(&fs, 0x7FFFFFFFu, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(mallory, bob_peer_id, pkt, (uint32_t)plen, 0), OW_NET_OK);

        OW_ASSERT_EQ_INT(ow_net_proto_pack_match_end(1, 1, ts, 12u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(mallory, bob_peer_id, pkt, (uint32_t)plen, 1), OW_NET_OK);

        memset(&fc, 0, sizeof(fc));
        fc.sender_slot = 0;
        snprintf(fc.sender, sizeof(fc.sender), "AdminSpoof");
        snprintf(fc.text, sizeof(fc.text), "Forged!");
        OW_ASSERT_EQ_INT(ow_net_proto_pack_chat(&fc, 13u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(mallory, bob_peer_id, pkt, (uint32_t)plen, 1), OW_NET_OK);

        for (i = 0; i < 4; i++) {
            ow_net_loopback_hub_advance_ms(hub, 33u);
            (void)ow_net_session_step(host, hsim, 33u);
            (void)ow_net_session_step(bob, bsim, 33u);
        }

        OW_ASSERT_EQ_INT(ow_net_session_local_slot(bob), 2);
        OW_ASSERT_EQ_U32(bsim->mp_mode, OW_MP_MODE_CTF);
        OW_ASSERT_EQ_U32(bsim->seed, 11u);
        OW_ASSERT_EQ_INT(bsim->mp_match_over, 0);
        OW_ASSERT_EQ_U32(bchat.count, 0u);
        /* Verify real host snapshots are NOT poisoned by Mallory's seq=0x7FFFFFFF */
        hsim->mp_team_scores[0] = 5;
        for (i = 0; i < 4; i++) {
            ow_net_loopback_hub_advance_ms(hub, 33u);
            (void)ow_net_session_step(host, hsim, 33u);
            (void)ow_net_session_step(bob, bsim, 33u);
        }
        OW_ASSERT_EQ_INT(bsim->mp_team_scores[0], 5);
    }

    /* 2. HIGH: Mid-match OW_MSG_LOADOUT must NOT heal, refill ammo, revive, or switch team immediately;
     *    it must defer to pending_loadout applied ONLY upon authoritative respawn. */
    {
        float dir[3] = { 1.0f, 0.0f, 0.0f };
        int32_t dmg_hp, dmg_armor, prev_suit;
        ow_msg_loadout lo;

        OW_ASSERT_EQ_INT(ow_net_session_host_apply_damage(host, hsim, 0, 1, 25, 15, 0, dir), 0);
        dmg_hp    = hsim->players[1].hp;
        dmg_armor = hsim->players[1].armor;
        prev_suit = hsim->players[1].combat.suit_class;
        hsim->players[1].combat.weapon_ammo[0] = 3;
        OW_ASSERT(dmg_hp < hsim->players[1].max_hp);

        memset(&lo, 0, sizeof(lo));
        lo.player_slot = 1;
        lo.suit_class  = 3;
        lo.gender      = 1;
        lo.team        = 0;
        lo.weapons[0]  = 0; lo.weapons[1] = 1; lo.weapons[2] = 0; lo.weapons[3] = 1; lo.weapons[4] = 2;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_loadout(&lo, 20u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(mallory, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1), OW_NET_OK);

        ow_net_loopback_hub_advance_ms(hub, 33u);
        (void)ow_net_session_step(host, hsim, 33u);
        /* Still damaged, ammo NOT refilled, suit/team NOT swapped mid-life */
        OW_ASSERT_EQ_INT(hsim->players[1].hp, dmg_hp);
        OW_ASSERT_EQ_INT(hsim->players[1].armor, dmg_armor);
        OW_ASSERT_EQ_INT(hsim->players[1].combat.weapon_ammo[0], 3);
        OW_ASSERT_EQ_INT(hsim->players[1].combat.suit_class, prev_suit);
        OW_ASSERT_EQ_INT(hsim->players[1].combat.team, 1);

        /* Lethal hit -> sending OW_MSG_LOADOUT while dead MUST NOT instant-revive */
        OW_ASSERT_EQ_INT(ow_net_session_host_apply_damage(host, hsim, 0, 1, 200, 200, 0, dir), 0);
        OW_ASSERT_EQ_INT(hsim->players[1].alive, 0);
        for (i = 0; i < 18; i++) {
            ow_net_loopback_hub_advance_ms(hub, 33u);
            (void)ow_net_session_step(host, hsim, 33u);
        }
        OW_ASSERT_EQ_INT(ow_net_proto_pack_loadout(&lo, 21u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(mallory, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1), OW_NET_OK);
        ow_net_loopback_hub_advance_ms(hub, 33u);
        (void)ow_net_session_step(host, hsim, 33u);
        OW_ASSERT_EQ_INT(hsim->players[1].alive, 0);
        OW_ASSERT(hsim->players[1].hp <= 0);

        /* Authoritative respawn transition (0 -> 1) applies deferred pending_loadout cleanly */
        hsim->players[1].alive = 1;
        ow_net_loopback_hub_advance_ms(hub, 33u);
        (void)ow_net_session_step(host, hsim, 33u);
        OW_ASSERT_EQ_INT(hsim->players[1].alive, 1);
        OW_ASSERT_EQ_INT(hsim->players[1].combat.suit_class, 3);
        OW_ASSERT_EQ_INT(hsim->players[1].combat.team, 0);
        OW_ASSERT_EQ_INT(hsim->players[1].combat.weapon_ids[1], OW_WEAP_FLECHETTE);
    }

    /* 3. tech_level + invalid weapon index rejection + Cyball / Outball carrier flip block */
    {
        ow_msg_loadout lo;
        hsim->mission.tech_level = 1; /* Max suit 2, max rifle 2 (no Plasma Cannon 3) */
        for (i = 0; i < 18; i++) {
            ow_net_loopback_hub_advance_ms(hub, 33u);
            (void)ow_net_session_step(host, hsim, 33u);
        }
        memset(&lo, 0, sizeof(lo));
        lo.suit_class = 2; lo.team = 1;
        lo.weapons[0] = 0; lo.weapons[1] = 0; lo.weapons[2] = 0; lo.weapons[3] = 0; lo.weapons[4] = 3; /* Plasma disallowed at tech 1 */
        OW_ASSERT_EQ_INT(ow_net_proto_pack_loadout(&lo, 22u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(mallory, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1), OW_NET_OK);
        lo.weapons[4] = 99; /* OOB */
        OW_ASSERT_EQ_INT(ow_net_proto_pack_loadout(&lo, 23u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(mallory, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1), OW_NET_OK);

        /* Cyball carrier team flip blocked */
        hsim->mission.tech_level = 4;
        hsim->cyball_active = 1;
        hsim->cyball_carrier_slot = 1;
        lo.suit_class = 1; lo.team = 1; lo.weapons[4] = 0;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_loadout(&lo, 24u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(mallory, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1), OW_NET_OK);
        ow_net_loopback_hub_advance_ms(hub, 33u);
        (void)ow_net_session_step(host, hsim, 33u);
        hsim->cyball_active = 0;
        hsim->cyball_carrier_slot = -1;

        /* Outball carrier team flip blocked */
        hsim->players[1].combat.carrying_flag_team = 2;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_loadout(&lo, 25u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(mallory, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1), OW_NET_OK);
        ow_net_loopback_hub_advance_ms(hub, 33u);
        (void)ow_net_session_step(host, hsim, 33u);
        hsim->players[1].combat.carrying_flag_team = -1;

        /* Force respawn: NONE of those rejected/carrier-blocked loadouts should apply! */
        hsim->players[1].alive = 0;
        ow_net_loopback_hub_advance_ms(hub, 33u);
        (void)ow_net_session_step(host, hsim, 33u);
        hsim->players[1].alive = 1;
        ow_net_loopback_hub_advance_ms(hub, 33u);
        (void)ow_net_session_step(host, hsim, 33u);
        OW_ASSERT_EQ_INT(hsim->players[1].combat.suit_class, 3); /* Unchanged */
        OW_ASSERT_EQ_INT(hsim->players[1].combat.team, 0);       /* Team flip never applied */
        OW_ASSERT(hsim->players[1].combat.weapon_ids[1] != OW_WEAP_PLASMA_CANNON);
    }

    /* 4. Chat control-char stripping + chat flood token bucket rate-limiting */
    {
        ow_msg_chat ch;
        uint32_t before = hchat.count;
        /* Control-char-only chat MUST be dropped */
        memset(&ch, 0, sizeof(ch));
        snprintf(ch.text, sizeof(ch.text), "\x1b\r\n\t\x7f");
        OW_ASSERT_EQ_INT(ow_net_proto_pack_chat(&ch, 30u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(mallory, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1), OW_NET_OK);

        /* Chat with embedded ANSI escape / CRLF MUST strip < 0x20 and 0x7F */
        memset(&ch, 0, sizeof(ch));
        snprintf(ch.text, sizeof(ch.text), "\x1b[31mHi\r\nThere\x7f");
        OW_ASSERT_EQ_INT(ow_net_proto_pack_chat(&ch, 31u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(mallory, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1), OW_NET_OK);

        /* Burst 6 more messages immediately -> token bucket allows only 3 total (1 above + 2 more) */
        for (i = 0; i < 6; i++) {
            memset(&ch, 0, sizeof(ch));
            snprintf(ch.text, sizeof(ch.text), "flood_%d", i);
            OW_ASSERT_EQ_INT(ow_net_proto_pack_chat(&ch, (uint32_t)(32 + i), pkt, sizeof(pkt), &plen), 0);
            OW_ASSERT_EQ_INT(ow_net_send(mallory, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1), OW_NET_OK);
        }
        ow_net_loopback_hub_advance_ms(hub, 33u);
        (void)ow_net_session_step(host, hsim, 33u);
        OW_ASSERT_EQ_U32(hchat.count - before, 3u);
        OW_ASSERT(strstr(hchat.last_text, "flood_1") != NULL);
    }

    /* 5. Pre-welcome CLIENT_INPUT/LOADOUT/CHAT blocked & mismatched proto_ver rejected */
    {
        ow_msg_hello bad_h;
        ow_msg_chat pre_ch;
        uint32_t chat_before = hchat.count;
        unwelcomed = ow_net_create_loopback();
        OW_ASSERT(unwelcomed != NULL);
        ow_net_config_defaults(&ncfg);
        ncfg.local_callsign = "Unwelcomed";
        ncfg.backend_ctx    = hub;
        OW_ASSERT_EQ_INT(ow_net_init(unwelcomed, &ncfg), OW_NET_OK);
        OW_ASSERT_EQ_INT(ow_net_join(unwelcomed, "loopback://host", &desc), OW_NET_OK);

        /* Send CHAT before HELLO -> ignored */
        memset(&pre_ch, 0, sizeof(pre_ch));
        snprintf(pre_ch.text, sizeof(pre_ch.text), "pre-welcome-spam");
        OW_ASSERT_EQ_INT(ow_net_proto_pack_chat(&pre_ch, 1u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(unwelcomed, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1), OW_NET_OK);

        /* Send HELLO with wrong proto_ver -> rejected */
        memset(&bad_h, 0, sizeof(bad_h));
        snprintf(bad_h.callsign, sizeof(bad_h.callsign), "BadVer");
        bad_h.proto_ver = 99u;
        OW_ASSERT_EQ_INT(ow_net_proto_pack_hello(&bad_h, 2u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(unwelcomed, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1), OW_NET_OK);

        /* Send CHAT again -> still ignored because bad HELLO was rejected */
        OW_ASSERT_EQ_INT(ow_net_proto_pack_chat(&pre_ch, 3u, pkt, sizeof(pkt), &plen), 0);
        OW_ASSERT_EQ_INT(ow_net_send(unwelcomed, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 1), OW_NET_OK);

        for (i = 0; i < 3; i++) {
            ow_net_loopback_hub_advance_ms(hub, 33u);
            (void)ow_net_session_step(host, hsim, 33u);
        }
        OW_ASSERT_EQ_U32(hchat.count, chat_before);
        ow_net_leave(unwelcomed);
        ow_net_shutdown(unwelcomed);
        ow_net_destroy(unwelcomed);
    }

    /* 6. Adversarial .MIS signed-overflow (INT32_MAX * 32) & NaN/Inf fog_power + saturating pos */
    {
        t_bbuf ub_buf;
        ow_mis_mission ub_mis;
        ow_sim *ub_sim = (ow_sim *)calloc(1u, sizeof(ow_sim));
        ow_p3_atmosphere atmo;
        const float nan_fp[3] = { NAN, INFINITY, -INFINITY };
        const uint8_t rgb[3] = { 10u, 20u, 30u };
        OW_ASSERT(ub_sim != NULL);
        memset(&ub_buf, 0, sizeof(ub_buf));
        tbb_pstr(&ub_buf, "Mission Builder v1.9");
        tbb_pstr(&ub_buf, "UB Stress");
        tbb_u32(&ub_buf, 1u);
        tbb_pstr(&ub_buf, "UBOp");
        tbb_u32(&ub_buf, 4u); tbb_u32(&ub_buf, 0u); tbb_u8(&ub_buf, 0x1Fu); tbb_u32(&ub_buf, 1u);
        tbb_u32(&ub_buf, (uint32_t)-1); tbb_u32(&ub_buf, (uint32_t)-1); tbb_u32(&ub_buf, (uint32_t)-1);
        tbb_u32(&ub_buf, 1u);
        for (i = 0; i < 5; i++) tbb_u32(&ub_buf, 0u);
        tbb_pstr(&ub_buf, "ub.dpc"); tbb_u16(&ub_buf, 1u); tbb_u32(&ub_buf, 0u); tbb_zeros(&ub_buf, 12u);
        tbb_u32(&ub_buf, 0u); tbb_u32(&ub_buf, 0u); tbb_u32(&ub_buf, 0u);
        tbb_u32(&ub_buf, 2000u); tbb_u32(&ub_buf, 2000u); tbb_u32(&ub_buf, 0u);
        /* Bounds with INT32_MAX / INT32_MIN so * 32 would overflow int32_t without clamp */
        for (i = 0; i < 6; i++) {
            tbb_u32(&ub_buf, (i % 2 == 0) ? (uint32_t)INT32_MAX : (uint32_t)INT32_MIN);
            tbb_u32(&ub_buf, 0u);
        }
        /* Packed 48-byte atmosphere block: NaN / +Inf / -Inf at fog_power[0..2] (0x09..0x14) */
        tbb_u16(&ub_buf, 1u);             /* 0x00: fog_on */
        tbb_u32(&ub_buf, 500u);           /* 0x02: fog_range */
        tbb_zeros(&ub_buf, 3u);           /* 0x06: fog_rgb */
        tbb_u32(&ub_buf, 0x7FC00000u);    /* 0x09: quiet NaN fog_power[0] */
        tbb_u32(&ub_buf, 0x7F800000u);    /* 0x0D: +Inf fog_power[1] */
        tbb_u32(&ub_buf, 0xFF800000u);    /* 0x11: -Inf fog_power[2] */
        tbb_zeros(&ub_buf, 27u);          /* 0x15..0x2F */
        tbb_pstr(&ub_buf, ""); tbb_pstr(&ub_buf, ""); tbb_pstr(&ub_buf, ""); tbb_pstr(&ub_buf, "");
        tbb_zeros(&ub_buf, 32u);
        tbb_u32(&ub_buf, 2000u); tbb_u32(&ub_buf, 2000u); tbb_u32(&ub_buf, 0u); tbb_u32(&ub_buf, 0u);
        tbb_pstr(&ub_buf, "");
        tbb_zeros(&ub_buf, 12u);
        tbb_pstr(&ub_buf, ""); tbb_pstr(&ub_buf, ""); tbb_pstr(&ub_buf, ""); tbb_pstr(&ub_buf, ""); tbb_pstr(&ub_buf, "");
        tbb_u32(&ub_buf, 0u); tbb_u32(&ub_buf, 0u); /* flags, counters */
        tbb_u32(&ub_buf, 0u); tbb_u32(&ub_buf, 0u); /* triggers, actions */
        /* 1 nav with INT32_MAX coords & acceptance_radius */
        tbb_u32(&ub_buf, 1u);
        tbb_pstr(&ub_buf, "BigNav");
        tbb_u32(&ub_buf, (uint32_t)INT32_MAX); tbb_u32(&ub_buf, (uint32_t)INT32_MIN); tbb_u32(&ub_buf, (uint32_t)INT32_MAX);
        tbb_u32(&ub_buf, (uint32_t)INT32_MAX); tbb_u32(&ub_buf, 10u); tbb_u8(&ub_buf, 0u);
        tbb_u32(&ub_buf, 0u); /* objects */
        /* 1 player unit near INT32_MAX */
        tbb_u32(&ub_buf, 1u);
        tbb_pstr(&ub_buf, "UBPilot"); tbb_u32(&ub_buf, 1u); tbb_u32(&ub_buf, 5u);
        tbb_pstr(&ub_buf, "inf_ma.dpc"); tbb_u16(&ub_buf, 100u); tbb_u32(&ub_buf, 0u);
        tbb_u32(&ub_buf, (uint32_t)INT32_MAX); tbb_u32(&ub_buf, (uint32_t)INT32_MAX); tbb_u32(&ub_buf, 0u);
        tbb_u32(&ub_buf, 0u); tbb_u32(&ub_buf, 0u); tbb_u32(&ub_buf, 0u);
        tbb_u32(&ub_buf, 0u); tbb_u8(&ub_buf, 0x21u); tbb_zeros(&ub_buf, 8u); tbb_u32(&ub_buf, 0u);
        tbb_u32(&ub_buf, 0u); /* pickups */

        OW_ASSERT_EQ_INT(ow_mis_parse(ub_buf.data, ub_buf.len, &ub_mis), 0);
        OW_ASSERT(isfinite(ub_mis.atmosphere.fog_power[0]));
        OW_ASSERT(isfinite(ub_mis.atmosphere.fog_power[1]));
        OW_ASSERT(isfinite(ub_mis.atmosphere.fog_power[2]));
        OW_ASSERT(isfinite(ub_mis.atmosphere.d3d_fog_end));
        OW_ASSERT_EQ_INT(ub_mis.nav_points[0].world_pos[0], INT32_MAX);
        OW_ASSERT_EQ_INT(ub_mis.nav_points[0].world_pos[1], INT32_MIN);

        ow_sim_init(ub_sim);
        OW_ASSERT_EQ_INT(ow_sim_load(ub_sim, "ub_stress", &ub_mis, NULL, NULL, 1u), 0);
        ow_sim_step(ub_sim, 33u);

        /* Also verify ow_atmosphere_build guards NaN/Inf directly */
        ow_atmosphere_build(&atmo, 1u, 2u, rgb, rgb, INFINITY, NAN, nan_fp);
        OW_ASSERT(isfinite(atmo.fog_power[0]));
        OW_ASSERT(isfinite(atmo.fog_power[1]));
        OW_ASSERT(isfinite(atmo.fog_power[2]));
        OW_ASSERT(isfinite(atmo.fog_range));
        OW_ASSERT(isfinite(atmo.clip_range));
        OW_ASSERT(isfinite(atmo.d3d_fog_end));

        ow_sim_destroy(ub_sim);
        free(ub_sim);
        tbb_free(&ub_buf);

        /* Saturating position step near INT32_MAX on host session (zero UBSan overflow) */
        {
            ow_msg_client_input inp;
            hsim->players[1].pos[0] = INT32_MAX - 5;
            hsim->players[1].pos[1] = INT32_MAX - 5;
            memset(&inp, 0, sizeof(inp));
            inp.seq     = 500u;
            inp.actions = OW_SIM_ACT_FORWARD;
            inp.yaw_deg = 45.0f;
            OW_ASSERT_EQ_INT(ow_net_proto_pack_input(&inp, pkt, sizeof(pkt), &plen), 0);
            OW_ASSERT_EQ_INT(ow_net_send(mallory, OW_NET_PEER_HOST, pkt, (uint32_t)plen, 0), OW_NET_OK);
            ow_net_loopback_hub_advance_ms(hub, 33u);
            (void)ow_net_session_step(host, hsim, 33u);
        }
    }

    ow_net_leave(mallory);
    ow_net_shutdown(mallory);
    ow_net_destroy(mallory);
    ow_net_session_destroy(bob);
    ow_net_session_destroy(host);
    ow_net_loopback_hub_destroy(hub);
    ow_sim_destroy(hsim);
    ow_sim_destroy(bsim);
    free(hsim);
    free(bsim);
}

#endif /* OW_STANDALONE_HAVE_NET (test_sec_audit_owp2_and_mis_hardening) */

int main(void)
{
    OW_RUN_TEST(test_owp2_codec_all_13_and_fuzz);
#if !defined(OW_STANDALONE_HAVE_NET) || OW_STANDALONE_HAVE_NET
    OW_RUN_TEST(test_host_client_loopback_session);
    OW_RUN_TEST(test_host_authority_and_dos_regressions);
    OW_RUN_TEST(test_sec_audit_owp2_and_mis_hardening);
#else
    OW_RUN_TEST(test_net_disabled_session_stubs);
    printf("SKIP test_host_client_loopback_session / test_host_authority_and_dos_regressions / "
           "test_sec_audit_owp2_and_mis_hardening (OW_STANDALONE_HAVE_NET=0)\n");
#endif
    OW_RUN_TEST(test_dropzone_http_client_roundtrip);
#if (!defined(OW_STANDALONE_HAVE_NET) || OW_STANDALONE_HAVE_NET) && \
    defined(OW_HAVE_WEBRTC) && OW_HAVE_WEBRTC
    OW_RUN_TEST(test_native_webrtc_owp2_session);
#else
    printf("SKIP test_native_webrtc_owp2_session (WebRTC or networking disabled)\n");
#endif
    OW_TEST_FINISH("phase4_mp_sync");
}

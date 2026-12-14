#if !defined(_WIN32)
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include "ow_test.h"

#include "net/ow_net_http.h"
#include "net/ow_net_lan_signal.h"
#include "net/ow_net_transport.h"
#include "renderer/ow_sha256.h"
#include "vfs/ow_vfs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  include <windows.h>
#  include <direct.h>
#  if defined(OW_HAVE_WEBRTC) && OW_HAVE_WEBRTC
static void sleep_ms(uint32_t ms) { Sleep(ms); }
static void test_set_env(const char *k, const char *v)
{
    (void)_putenv_s(k, v ? v : "");
}
#  endif
static int make_dir_one(const char *p) { return _mkdir(p); }
static unsigned long current_pid(void) { return (unsigned long)GetCurrentProcessId(); }
#else
#  include <arpa/inet.h>
#  include <dirent.h>
#  include <netinet/in.h>
#  include <sys/socket.h>
#  include <sys/stat.h>
#  include <time.h>
#  include <unistd.h>
#  if defined(OW_HAVE_WEBRTC) && OW_HAVE_WEBRTC
static void sleep_ms(uint32_t ms)
{
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)((ms % 1000u) * 1000000u);
    (void)nanosleep(&ts, NULL);
}
static void test_set_env(const char *k, const char *v)
{
    if (v != NULL) (void)setenv(k, v, 1);
    else (void)unsetenv(k);
}
#  endif
static int make_dir_one(const char *p) { return mkdir(p, 0755); }
static unsigned long current_pid(void) { return (unsigned long)getpid(); }
#endif

static void make_test_subdir(char *out, size_t cap, const char *leaf)
{
    const char *base = getenv("OW_TEST_TMP_DIR");
    char root[160];
    if (base != NULL && base[0] != '\0') {
        snprintf(root, sizeof(root), "%.120s/ow_net_test_%lu", base, current_pid());
    } else {
        /* CTest runs inside the out-of-tree build directory (never in repo). */
        snprintf(root, sizeof(root), "ow_net_test_%lu", current_pid());
    }
    (void)make_dir_one(root);
    snprintf(out, cap, "%.160s/%.64s", root, leaf);
    (void)make_dir_one(out);
}

#if defined(__linux__)
static int count_proc_dir_entries(const char *path)
{
    DIR *d = opendir(path);
    struct dirent *ent;
    int count = 0;
    if (d == NULL) {
        return -1;
    }
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        count++;
    }
    closedir(d);
    return count;
}
#endif

static int file_exists(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (fp != NULL) {
        fclose(fp);
        return 1;
    }
    return 0;
}

static int read_entire_file(const char *path, uint8_t **out_data, size_t *out_len)
{
    FILE *fp = fopen(path, "rb");
    long sz;
    uint8_t *buf;
    size_t got;
    if (fp == NULL) {
        return 0;
    }
    if (fseek(fp, 0, SEEK_END) != 0 || (sz = ftell(fp)) < 0 || fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return 0;
    }
    buf = (uint8_t *)malloc((size_t)sz > 0u ? (size_t)sz : 1u);
    if (buf == NULL) {
        fclose(fp);
        return 0;
    }
    got = fread(buf, 1u, (size_t)sz, fp);
    fclose(fp);
    if (got != (size_t)sz) {
        free(buf);
        return 0;
    }
    *out_data = buf;
    *out_len  = got;
    return 1;
}

static size_t build_synthetic_mis(uint8_t *buf, size_t cap, int v19, int corrupt_magic)
{
    const char *hdr = corrupt_magic ? "Mission Builder v1.7"
                    : (v19 ? "Mission Builder v1.9" : "Mission Builder v1.8");
    size_t pos = 0u;
    int i;

    if (cap < 512u) {
        return 0u;
    }

#define M_W8(v)  do { buf[pos++] = (uint8_t)(v); } while (0)
#define M_W16(v) do { uint16_t _x = (uint16_t)(v); buf[pos++] = (uint8_t)(_x & 0xFFu); buf[pos++] = (uint8_t)(_x >> 8u); } while (0)
#define M_W32(v) do { uint32_t _x = (uint32_t)(v); buf[pos++] = (uint8_t)(_x & 0xFFu); buf[pos++] = (uint8_t)((_x >> 8u) & 0xFFu); buf[pos++] = (uint8_t)((_x >> 16u) & 0xFFu); buf[pos++] = (uint8_t)((_x >> 24u) & 0xFFu); } while (0)
#define M_WP(s)  do { size_t _n = strlen(s); M_W8(_n); memcpy(buf + pos, (s), _n); pos += _n; } while (0)
#define M_WZ(n)  do { memset(buf + pos, 0, (n)); pos += (n); } while (0)

    M_WP(hdr);
    M_WP(v19 ? "Synthetic v1.9" : "Synthetic v1.8");
    M_W32(0);
    M_WP("SynthOp");
    M_W32(4); M_W32(0); M_W8(0x1Fu); M_W32(1);
    M_W32((uint32_t)-1); M_W32((uint32_t)-1); M_W32((uint32_t)-1);
    M_W32(1);
    for (i = 0; i < 5; i++) M_W32(0);
    M_WP("synth.dpc"); M_W16(1); M_W32(0); M_WZ(12);
    M_W32(0); M_W32(0); M_W32(0);
    M_W32(2000); M_W32(2000); M_W32(0);
    for (i = 0; i < 6; i++) { M_W32((i % 2 == 0) ? 32000u : (uint32_t)-32000); M_W32(0); }
    M_WZ(48);
    M_WP("");
    if (v19) {
        M_WP(""); M_WP(""); M_WP("");
        M_WZ(32);
    }
    M_W32(2000); M_W32(2000); M_W32(0); M_W32(0); M_WP("");
    M_WZ(12);
    M_WP("Hello"); M_WP(""); M_WP(""); M_WP(""); M_WP("");
    M_W32(0); M_W32(0); /* flags, counters */
    M_W32(0); M_W32(0); /* triggers, actions */
    M_W32(0); M_W32(0); /* navs, objects */
    M_W32(0); M_W32(0); /* units, pickups */

#undef M_W8
#undef M_W16
#undef M_W32
#undef M_WP
#undef M_WZ
    return pos;
}

/* ---------------------------------------------------------------------------
 * 1. GUID & DirectPlay Bridge Wire Contract Tests
 * --------------------------------------------------------------------------- */

static void test_guid_and_dplay_bridge(void)
{
    ow_net_guid g = ow_net_guid_outwars();
    ow_net_guid parsed;
    char fmt[OW_NET_GUID_STR_CAP];
    ow_net_session_desc in_s, out_s;
    ow_dp_wire_session_desc wire;
    ow_net_transport *dp;
    ow_net_config cfg;
#if !defined(_WIN32)
    uint32_t count = 99u;
#endif

    OW_ASSERT(!ow_net_guid_is_zero(&g));
    OW_ASSERT_EQ_INT(ow_net_guid_format(&g, fmt, sizeof(fmt)), OW_NET_OK);
    OW_ASSERT_STREQ(fmt, OW_OUTWARS_APP_GUID_STR);
    OW_ASSERT_EQ_INT(ow_net_guid_parse(fmt, &parsed), OW_NET_OK);
    OW_ASSERT(ow_net_guid_equal(&g, &parsed));
    OW_ASSERT(ow_net_dplay_validate_app_guid(&parsed));

    /* Wrong GUID must be rejected by DirectPlay adapter */
    parsed.data1 ^= 1u;
    OW_ASSERT(!ow_net_dplay_validate_app_guid(&parsed));

    ow_net_session_desc_defaults(&in_s);
    snprintf(in_s.name, sizeof(in_s.name), "Anubis Arena");
    snprintf(in_s.password, sizeof(in_s.password), "secret");
    in_s.max_players = 6u;
    in_s.cur_players = 2u;
    in_s.flags       = 4u;
    in_s.user1       = 0x123u;
    in_s.user2       = 0x12340007u;
    in_s.user3       = 0x567u;
    in_s.user4       = 0x89Au;
    in_s.instance_guid.data1 = 0xCAFEBABEu;

    OW_ASSERT_EQ_INT(ow_net_dplay_pack_session_desc(&in_s, &wire), OW_NET_OK);
    OW_ASSERT_EQ_U32(wire.dw_size, 0x50u);
    OW_ASSERT_EQ_INT(ow_net_dplay_unpack_session_desc(&wire, &out_s), OW_NET_OK);
    OW_ASSERT(ow_net_guid_equal(&out_s.app_guid, &g));
    OW_ASSERT_EQ_U32(out_s.instance_guid.data1, 0xCAFEBABEu);
    OW_ASSERT_STREQ(out_s.name, "Anubis Arena");
    OW_ASSERT_STREQ(out_s.password, "secret");
    OW_ASSERT_EQ_U32(out_s.max_players, 6u);
    OW_ASSERT_EQ_U32(out_s.cur_players, 2u);
    OW_ASSERT_EQ_U32(out_s.user1, 0x123u);
    OW_ASSERT_EQ_U32(out_s.user2, 0x12340007u);
    OW_ASSERT_EQ_U32(out_s.user3, 0x567u);
    OW_ASSERT_EQ_U32(out_s.user4, 0x89Au);

    /* Reject bad size / bad GUID / excessive max_players */
    wire.dw_size = 0x40u;
    OW_ASSERT_EQ_INT(ow_net_dplay_unpack_session_desc(&wire, &out_s), OW_NET_ERR_INVALID);
    wire.dw_size = 0x50u;
    wire.guid_application.data1 ^= 0xFFu;
    OW_ASSERT_EQ_INT(ow_net_dplay_unpack_session_desc(&wire, &out_s), OW_NET_ERR_INVALID);
    in_s.max_players = 9u;
    OW_ASSERT_EQ_INT(ow_net_dplay_pack_session_desc(&in_s, &wire), OW_NET_ERR_INVALID);

    OW_ASSERT_EQ_U32(ow_net_dplay_send_flags(1), 1u);
    OW_ASSERT_EQ_U32(ow_net_dplay_send_flags(0), 0u);

    dp = ow_net_create_dplay_bridge();
    OW_ASSERT(dp != NULL);
    OW_ASSERT_STREQ(dp->vtbl->name, "dplay");
    ow_net_config_defaults(&cfg);
    OW_ASSERT_EQ_INT(ow_net_init(dp, &cfg), OW_NET_OK);
#if !defined(_WIN32)
    OW_ASSERT_EQ_INT(ow_net_dplay_is_supported(), 0);
    OW_ASSERT_EQ_INT(ow_net_host(dp, NULL), OW_NET_ERR_UNSUPPORTED);
    OW_ASSERT_EQ_INT(ow_net_discover(dp, NULL, 0u, &count, 10u), OW_NET_ERR_UNSUPPORTED);
    OW_ASSERT_EQ_U32(count, 0u);
    OW_ASSERT_EQ_INT(ow_net_join(dp, "127.0.0.1", NULL), OW_NET_ERR_UNSUPPORTED);
    OW_ASSERT_EQ_INT(ow_net_send(dp, 1u, "hi", 2u, 1), OW_NET_ERR_UNSUPPORTED);
    OW_ASSERT_EQ_U32(ow_net_local_peer_id(dp), OW_NET_PEER_NONE);
#endif
    ow_net_shutdown(dp);
    ow_net_destroy(dp);
}

/* ---------------------------------------------------------------------------
 * 2. Offline "none" Stub Backend Tests (Zero Sockets)
 * --------------------------------------------------------------------------- */

static void test_net_none(void)
{
    ow_net_transport *t = ow_net_create_none();
    ow_net_config cfg;
    ow_net_session_desc desc;
    ow_net_event evs[4];
    uint32_t count = 7u;
#if defined(__linux__)
    int fds_before = count_proc_dir_entries("/proc/self/fd");
#endif

    OW_ASSERT(t != NULL);
    OW_ASSERT_STREQ(t->vtbl->name, "none");

    /* Before init -> state errors */
    OW_ASSERT_EQ_INT(ow_net_host(t, NULL), OW_NET_ERR_STATE);
    OW_ASSERT_EQ_INT(ow_net_join(t, "127.0.0.1", NULL), OW_NET_ERR_STATE);
    OW_ASSERT_EQ_INT(ow_net_send(t, 1u, "x", 1u, 1), OW_NET_ERR_STATE);

    ow_net_config_defaults(&cfg);
    OW_ASSERT_EQ_INT(ow_net_init(t, &cfg), OW_NET_OK);
    OW_ASSERT_EQ_U32(ow_net_local_peer_id(t), OW_NET_PEER_NONE);
    OW_ASSERT_EQ_INT(ow_net_discover(t, &desc, 1u, &count, 10u), OW_NET_OK);
    OW_ASSERT_EQ_U32(count, 0u);
    OW_ASSERT_EQ_INT(ow_net_host(t, NULL), OW_NET_ERR_UNSUPPORTED);
    OW_ASSERT_EQ_INT(ow_net_join(t, "127.0.0.1", NULL), OW_NET_ERR_UNSUPPORTED);
    OW_ASSERT_EQ_INT(ow_net_send(t, OW_NET_PEER_BROADCAST, "abc", 3u, 1), OW_NET_ERR_UNSUPPORTED);
    OW_ASSERT_EQ_U32(ow_net_poll(t, evs, 4u), 0u);
    OW_ASSERT_EQ_INT(ow_net_get_session_desc(t, &desc), OW_NET_ERR_STATE);
    OW_ASSERT_EQ_INT(ow_net_set_session_desc(t, &desc), OW_NET_ERR_UNSUPPORTED);
    OW_ASSERT_EQ_INT(ow_net_download_mission(t, "http://127.0.0.1/a.mis", "a.mis", NULL, 0u),
                     OW_NET_ERR_UNSUPPORTED);
    ow_net_leave(t);

#if defined(__linux__)
    if (fds_before >= 0) {
        int fds_during = count_proc_dir_entries("/proc/self/fd");
        OW_ASSERT_EQ_INT(fds_during, fds_before);
    }
#endif

    ow_net_shutdown(t);
    OW_ASSERT_EQ_INT(ow_net_host(t, NULL), OW_NET_ERR_STATE);
    ow_net_destroy(t);
}

/* ---------------------------------------------------------------------------
 * 3. Loopback 4-Peer Star Session + Latency/Drop Simulation Tests
 * --------------------------------------------------------------------------- */

static void test_net_loopback_star(void)
{
    ow_net_loopback_hub *hub = ow_net_loopback_hub_create();
    ow_net_transport *host = ow_net_create_loopback();
    ow_net_transport *p2   = ow_net_create_loopback();
    ow_net_transport *p3   = ow_net_create_loopback();
    ow_net_transport *p4   = ow_net_create_loopback();
    ow_net_transport *p5   = ow_net_create_loopback();
    ow_net_config cfg;
    ow_net_session_desc sdesc, found[2], join_desc, readback;
    ow_net_event evs[32];
    uint32_t count = 0u;
    uint32_t id2, id3, id4, id2_rejoin;
    uint32_t n;

    OW_ASSERT(hub != NULL && host != NULL && p2 != NULL && p3 != NULL && p4 != NULL && p5 != NULL);

    ow_net_config_defaults(&cfg);
    cfg.backend_ctx = hub;
    cfg.local_callsign = "Host";    OW_ASSERT_EQ_INT(ow_net_init(host, &cfg), OW_NET_OK);
    cfg.local_callsign = "Vespera"; OW_ASSERT_EQ_INT(ow_net_init(p2, &cfg), OW_NET_OK);
    cfg.local_callsign = "Judd";    OW_ASSERT_EQ_INT(ow_net_init(p3, &cfg), OW_NET_OK);
    cfg.local_callsign = "Jett";    OW_ASSERT_EQ_INT(ow_net_init(p4, &cfg), OW_NET_OK);
    cfg.local_callsign = "Extra";   OW_ASSERT_EQ_INT(ow_net_init(p5, &cfg), OW_NET_OK);

    /* Host opens 4-slot password-protected session */
    ow_net_session_desc_defaults(&sdesc);
    snprintf(sdesc.name, sizeof(sdesc.name), "first");
    snprintf(sdesc.mission, sizeof(sdesc.mission), "anub1m.mis");
    snprintf(sdesc.password, sizeof(sdesc.password), "key");
    sdesc.max_players = 4u;
    sdesc.flags       = 4u;
    sdesc.user1       = 0x123u;
    sdesc.user2       = 0x12340007u;
    sdesc.user3       = 0x567u;
    sdesc.user4       = 0x89Au;
    OW_ASSERT_EQ_INT(ow_net_host(host, &sdesc), OW_NET_OK);
    OW_ASSERT_EQ_U32(ow_net_local_peer_id(host), OW_NET_PEER_HOST);

    /* Discover returns session with password scrubbed */
    OW_ASSERT_EQ_INT(ow_net_discover(p2, found, 2u, &count, 0u), OW_NET_OK);
    OW_ASSERT_EQ_U32(count, 1u);
    OW_ASSERT_STREQ(found[0].name, "first");
    OW_ASSERT_STREQ(found[0].password, "");
    OW_ASSERT_EQ_U32(found[0].max_players, 4u);
    OW_ASSERT_EQ_U32(found[0].cur_players, 1u);

    /* Negative join checks (mirroring pair_cases): wrong password, wrong GUID, stale instance */
    join_desc = found[0];
    snprintf(join_desc.password, sizeof(join_desc.password), "wrong");
    OW_ASSERT_EQ_INT(ow_net_join(p2, NULL, &join_desc), OW_NET_ERR_AUTH);

    snprintf(join_desc.password, sizeof(join_desc.password), "key");
    join_desc.app_guid.data1 ^= 1u;
    OW_ASSERT_EQ_INT(ow_net_join(p2, NULL, &join_desc), OW_NET_ERR_INVALID);
    join_desc.app_guid = found[0].app_guid;

    join_desc.instance_guid.data1 ^= 1u;
    OW_ASSERT_EQ_INT(ow_net_join(p2, NULL, &join_desc), OW_NET_ERR_NOT_FOUND);
    join_desc.instance_guid = found[0].instance_guid;

    /* Valid joins for peers 2, 3, 4; 5th peer hits max_players=4 */
    OW_ASSERT_EQ_INT(ow_net_join(p2, NULL, &join_desc), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_join(p3, NULL, &join_desc), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_join(p4, NULL, &join_desc), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_join(p5, NULL, &join_desc), OW_NET_ERR_FULL);

    id2 = ow_net_local_peer_id(p2);
    id3 = ow_net_local_peer_id(p3);
    id4 = ow_net_local_peer_id(p4);
    OW_ASSERT(id2 > 1u && id3 > id2 && id4 > id3);

    /* Drain join events: host saw 3 joins, p4 saw 3 existing peers */
    n = ow_net_poll(host, evs, 32u);
    OW_ASSERT_EQ_U32(n, 3u);
    OW_ASSERT_EQ_U32(evs[0].type, OW_NET_EVT_PEER_JOIN);
    OW_ASSERT_EQ_U32(evs[0].peer_id, id2);
    OW_ASSERT_EQ_U32(evs[1].peer_id, id3);
    OW_ASSERT_EQ_U32(evs[2].peer_id, id4);
    (void)ow_net_poll(p2, evs, 32u);
    (void)ow_net_poll(p3, evs, 32u);
    n = ow_net_poll(p4, evs, 32u);
    OW_ASSERT_EQ_U32(n, 3u);

    /* Unicast reliable (host -> p3) and unreliable (p2 -> p4 via star relay) */
    {
        const char msg_rel[]   = "deploy-shield";
        const char msg_unrel[] = "pos:23090,22241,3179";
        const char msg_bcast[] = "ctf-flag-captured";

        OW_ASSERT_EQ_INT(ow_net_send(host, id3, msg_rel, (uint32_t)strlen(msg_rel), 1), OW_NET_OK);
        OW_ASSERT_EQ_INT(ow_net_send(p2, id4, msg_unrel, (uint32_t)strlen(msg_unrel), 0), OW_NET_OK);
        OW_ASSERT_EQ_INT(ow_net_send(p3, OW_NET_PEER_BROADCAST, msg_bcast, (uint32_t)strlen(msg_bcast), 1), OW_NET_OK);

        /* Host should receive broadcast from p3 */
        n = ow_net_poll(host, evs, 32u);
        OW_ASSERT_EQ_U32(n, 1u);
        OW_ASSERT_EQ_U32(evs[0].type, OW_NET_EVT_DATA);
        OW_ASSERT_EQ_U32(evs[0].peer_id, id3);
        OW_ASSERT_EQ_U32(evs[0].reliable, 1u);
        OW_ASSERT_EQ_U32(evs[0].data_len, (uint32_t)strlen(msg_bcast));
        OW_ASSERT_MEMEQ(evs[0].data, msg_bcast, strlen(msg_bcast));

        /* p3 receives host unicast (NOT its own broadcast) */
        n = ow_net_poll(p3, evs, 32u);
        OW_ASSERT_EQ_U32(n, 1u);
        OW_ASSERT_EQ_U32(evs[0].peer_id, OW_NET_PEER_HOST);
        OW_ASSERT_EQ_U32(evs[0].reliable, 1u);
        OW_ASSERT_MEMEQ(evs[0].data, msg_rel, strlen(msg_rel));

        /* p4 receives unreliable from p2 AND broadcast from p3 */
        n = ow_net_poll(p4, evs, 32u);
        OW_ASSERT_EQ_U32(n, 2u);
        OW_ASSERT_EQ_U32(evs[0].peer_id, id2);
        OW_ASSERT_EQ_U32(evs[0].reliable, 0u);
        OW_ASSERT_MEMEQ(evs[0].data, msg_unrel, strlen(msg_unrel));
        OW_ASSERT_EQ_U32(evs[1].peer_id, id3);
        OW_ASSERT_EQ_U32(evs[1].reliable, 1u);
        OW_ASSERT_MEMEQ(evs[1].data, msg_bcast, strlen(msg_bcast));

        /* p2 receives broadcast from p3 */
        n = ow_net_poll(p2, evs, 32u);
        OW_ASSERT_EQ_U32(n, 1u);
        OW_ASSERT_EQ_U32(evs[0].peer_id, id3);
    }

    /* Host publishes updated session desc -> guests receive SESSION_UPDATED */
    snprintf(sdesc.name, sizeof(sdesc.name), "second");
    snprintf(sdesc.mission, sizeof(sdesc.mission), "rag2m.mis");
    OW_ASSERT_EQ_INT(ow_net_set_session_desc(host, &sdesc), OW_NET_OK);
    n = ow_net_poll(p2, evs, 32u);
    OW_ASSERT_EQ_U32(n, 1u);
    OW_ASSERT_EQ_U32(evs[0].type, OW_NET_EVT_SESSION_UPDATED);
    OW_ASSERT_EQ_INT(ow_net_get_session_desc(p2, &readback), OW_NET_OK);
    OW_ASSERT_STREQ(readback.name, "second");
    OW_ASSERT_STREQ(readback.mission, "rag2m.mis");
    OW_ASSERT_EQ_U32(readback.user2, 0x12340007u);
    (void)ow_net_poll(p3, evs, 32u);
    (void)ow_net_poll(p4, evs, 32u);

    /* p2 leaves -> host sees PEER_LEAVE, p2 rejoins with fresh peer ID */
    ow_net_leave(p2);
    OW_ASSERT_EQ_U32(ow_net_local_peer_id(p2), OW_NET_PEER_NONE);
    n = ow_net_poll(host, evs, 32u);
    OW_ASSERT_EQ_U32(n, 1u);
    OW_ASSERT_EQ_U32(evs[0].type, OW_NET_EVT_PEER_LEAVE);
    OW_ASSERT_EQ_U32(evs[0].peer_id, id2);
    (void)ow_net_poll(p3, evs, 32u);
    (void)ow_net_poll(p4, evs, 32u);

    OW_ASSERT_EQ_INT(ow_net_join(p2, NULL, &join_desc), OW_NET_OK);
    id2_rejoin = ow_net_local_peer_id(p2);
    OW_ASSERT(id2_rejoin != id2 && id2_rejoin > id4);
    (void)ow_net_poll(host, evs, 32u);
    (void)ow_net_poll(p2, evs, 32u);
    (void)ow_net_poll(p3, evs, 32u);
    (void)ow_net_poll(p4, evs, 32u);

    /* Deterministic latency + unreliable drop simulation */
    {
        uint32_t i;
        uint32_t rel_rx = 0u, unrel_rx = 0u;
        ow_net_loopback_hub_set_sim(hub, 50u, 50u, 0xDEADBEEFu);
        for (i = 0u; i < 40u; i++) {
            uint8_t b = (uint8_t)i;
            OW_ASSERT_EQ_INT(ow_net_send(host, id3, &b, 1u, 1), OW_NET_OK);
            OW_ASSERT_EQ_INT(ow_net_send(host, id3, &b, 1u, 0), OW_NET_OK);
        }
        /* Before latency elapses -> 0 events delivered */
        OW_ASSERT_EQ_U32(ow_net_poll(p3, evs, 32u), 0u);
        ow_net_loopback_hub_advance_ms(hub, 49u);
        OW_ASSERT_EQ_U32(ow_net_poll(p3, evs, 32u), 0u);
        /* At +50 ms -> all 40 reliable delivered, subset of unreliable dropped */
        ow_net_loopback_hub_advance_ms(hub, 1u);
        for (;;) {
            uint32_t k;
            n = ow_net_poll(p3, evs, 32u);
            if (n == 0u) break;
            for (k = 0u; k < n; k++) {
                if (evs[k].type == OW_NET_EVT_DATA) {
                    if (evs[k].reliable) rel_rx++;
                    else unrel_rx++;
                }
            }
        }
        OW_ASSERT_EQ_U32(rel_rx, 40u);
        OW_ASSERT(unrel_rx > 0u && unrel_rx < 40u);
        ow_net_loopback_hub_set_sim(hub, 0u, 0u, 1u);
    }

    /* Host teardown -> remaining guests receive DISCONNECTED; new joins fail */
    ow_net_leave(host);
    n = ow_net_poll(p3, evs, 32u);
    OW_ASSERT_EQ_U32(n, 1u);
    OW_ASSERT_EQ_U32(evs[0].type, OW_NET_EVT_DISCONNECTED);
    OW_ASSERT_EQ_INT(ow_net_join(p5, NULL, &join_desc), OW_NET_ERR_NOT_FOUND);

    ow_net_destroy(p5);
    ow_net_destroy(p4);
    ow_net_destroy(p3);
    ow_net_destroy(p2);
    ow_net_destroy(host);
    ow_net_loopback_hub_destroy(hub);
}

/* ---------------------------------------------------------------------------
 * 4. HTTP Custom .MIS Downloader Security & SHA-256 Verification Tests
 * --------------------------------------------------------------------------- */

typedef struct http_test_fixture {
    uint8_t  v19_bytes[512];
    size_t   v19_len;
    uint8_t  v18_bytes[512];
    size_t   v18_len;
    uint8_t  corrupt_bytes[512];
    size_t   corrupt_len;
    uint8_t *oversized_bytes;
    size_t   oversized_len;
    uint8_t *real_mik01_bytes;
    size_t   real_mik01_len;
} http_test_fixture;

static int test_mission_cb(void *ctx, const char *raw_name,
                           uint8_t **out_data, size_t *out_len)
{
    const http_test_fixture *fx = (const http_test_fixture *)ctx;
    const uint8_t *src = NULL;
    size_t len = 0u;

    if (strcmp(raw_name, "synth_v19.mis") == 0) {
        src = fx->v19_bytes; len = fx->v19_len;
    } else if (strcmp(raw_name, "synth_v18.mis") == 0) {
        src = fx->v18_bytes; len = fx->v18_len;
    } else if (strcmp(raw_name, "corrupt.mis") == 0) {
        src = fx->corrupt_bytes; len = fx->corrupt_len;
    } else if (strcmp(raw_name, "oversized.mis") == 0) {
        src = fx->oversized_bytes; len = fx->oversized_len;
    } else if (strcmp(raw_name, "Mik01.mis") == 0 && fx->real_mik01_bytes != NULL) {
        src = fx->real_mik01_bytes; len = fx->real_mik01_len;
    } else {
        return OW_NET_ERR_NOT_FOUND;
    }

    *out_data = (uint8_t *)malloc(len);
    if (*out_data == NULL) {
        return OW_NET_ERR_NOMEM;
    }
    memcpy(*out_data, src, len);
    *out_len = len;
    return OW_NET_OK;
}

static void test_net_http_downloader(void)
{
    http_test_fixture fx;
    ow_lan_signal_server_cfg scfg;
    ow_lan_signal_server *srv = NULL;
    uint16_t port;
    char url[256];
    char custom_dir[256];
    char check_path[512];
    ow_net_http_download_result res;
    char want_sha[OW_SHA256_HEX_SIZE];
    char got_sha[OW_SHA256_HEX_SIZE];
    uint8_t *disk_bytes = NULL;
    size_t disk_len = 0u;
    const char *game_dir = getenv("OW_TEST_GAME_DIR");

    memset(&fx, 0, sizeof(fx));
    fx.v19_len     = build_synthetic_mis(fx.v19_bytes, sizeof(fx.v19_bytes), 1, 0);
    fx.v18_len     = build_synthetic_mis(fx.v18_bytes, sizeof(fx.v18_bytes), 0, 0);
    fx.corrupt_len = build_synthetic_mis(fx.corrupt_bytes, sizeof(fx.corrupt_bytes), 1, 1);

    /* Oversized: 256 KB + 1024 bytes, even starting with valid v1.9 header! */
    fx.oversized_len   = OW_NET_MAX_MIS_BYTES + 1024u;
    fx.oversized_bytes = (uint8_t *)calloc(1u, fx.oversized_len);
    OW_ASSERT(fx.oversized_bytes != NULL);
    (void)build_synthetic_mis(fx.oversized_bytes, fx.oversized_len, 1, 0);

    /* Optionally load real read-only misn/Mik01.mis via VFS when OW_TEST_GAME_DIR is set */
    if (game_dir != NULL && game_dir[0] != '\0') {
        ow_vfs *vfs = NULL;
        int vrc = ow_vfs_mount(&vfs, game_dir, NULL);
        OW_ASSERT_EQ_INT(vrc, OW_VFS_OK);
        OW_ASSERT_EQ_INT(ow_vfs_read_all(vfs, "MISN\\Mik01.mis",
                                         &fx.real_mik01_bytes, &fx.real_mik01_len),
                         OW_VFS_OK);
        ow_vfs_unmount(vfs);
        OW_ASSERT(fx.real_mik01_bytes != NULL && fx.real_mik01_len >= 21u);
    }

    /* Sandboxed temp output dir inside out-of-tree build dir (never touches repo or game dir) */
    make_test_subdir(custom_dir, sizeof(custom_dir), "custom_missions");

    memset(&scfg, 0, sizeof(scfg));
    scfg.bind_addr          = "127.0.0.1";
    scfg.http_port          = 0u; /* ephemeral */
    scfg.disable_lan_beacon = 1;
    scfg.on_mission         = test_mission_cb;
    scfg.mission_ctx        = &fx;

    OW_ASSERT_EQ_INT(ow_lan_signal_server_create(&srv, &scfg, NULL), OW_NET_OK);
    port = ow_lan_signal_server_http_port(srv);
    OW_ASSERT(port > 0u);
    OW_ASSERT_EQ_INT(ow_lan_signal_server_start_bg(srv), OW_NET_OK);

    /* 1. Valid synthetic v1.9 .MIS download + exact SHA-256 verification */
    snprintf(url, sizeof(url), "http://127.0.0.1:%u/mission/synth_v19.mis", (unsigned)port);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "dl_v19.mis", 5000u, &res), OW_NET_OK);
    OW_ASSERT_EQ_U32(res.http_status, 200u);
    OW_ASSERT_EQ_SIZE(res.bytes_written, fx.v19_len);
    ow_sha256_hex(fx.v19_bytes, fx.v19_len, want_sha);
    OW_ASSERT_STREQ(res.sha256_hex, want_sha);
    OW_ASSERT(read_entire_file(res.saved_path, &disk_bytes, &disk_len));
    OW_ASSERT_EQ_SIZE(disk_len, fx.v19_len);
    OW_ASSERT_MEMEQ(disk_bytes, fx.v19_bytes, fx.v19_len);
    free(disk_bytes); disk_bytes = NULL;

    /* 2. Valid synthetic v1.8 .MIS download */
    snprintf(url, sizeof(url), "http://127.0.0.1:%u/mission/synth_v18.mis", (unsigned)port);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "dl_v18.mis", 5000u, &res), OW_NET_OK);
    ow_sha256_hex(fx.v18_bytes, fx.v18_len, want_sha);
    OW_ASSERT_STREQ(res.sha256_hex, want_sha);

    /* 3. Real Mik01.mis download & byte-for-byte SHA-256 match (when OW_TEST_GAME_DIR set) */
    if (fx.real_mik01_bytes != NULL) {
        snprintf(url, sizeof(url), "http://127.0.0.1:%u/mission/Mik01.mis", (unsigned)port);
        OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "dl_Mik01.mis", 5000u, &res), OW_NET_OK);
        OW_ASSERT_EQ_SIZE(res.bytes_written, fx.real_mik01_len);
        ow_sha256_hex(fx.real_mik01_bytes, fx.real_mik01_len, want_sha);
        OW_ASSERT_STREQ(res.sha256_hex, want_sha);
        OW_ASSERT(read_entire_file(res.saved_path, &disk_bytes, &disk_len));
        OW_ASSERT_EQ_SIZE(disk_len, fx.real_mik01_len);
        ow_sha256_hex(disk_bytes, disk_len, got_sha);
        OW_ASSERT_STREQ(got_sha, want_sha);
        OW_ASSERT_MEMEQ(disk_bytes, fx.real_mik01_bytes, fx.real_mik01_len);
        free(disk_bytes); disk_bytes = NULL;
        printf("  [http] real Mik01.mis SHA-256 verified: %s (%lu bytes)\n", got_sha, (unsigned long)disk_len);
    } else {
        printf("  [http] OW_TEST_GAME_DIR unset; skipped real Mik01.mis download check\n");
    }

    /* 4. Reject corrupt magic header and verify NO file created */
    snprintf(check_path, sizeof(check_path), "%s/should_not_exist_corrupt.mis", custom_dir);
    (void)remove(check_path);
    snprintf(url, sizeof(url), "http://127.0.0.1:%u/mission/corrupt.mis", (unsigned)port);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "should_not_exist_corrupt.mis", 5000u, &res),
                     OW_NET_ERR_SECURITY);
    OW_ASSERT(!file_exists(check_path));

    /* 5. Reject oversized (>256 KB) payload and verify NO file created */
    snprintf(check_path, sizeof(check_path), "%s/should_not_exist_big.mis", custom_dir);
    (void)remove(check_path);
    snprintf(url, sizeof(url), "http://127.0.0.1:%u/mission/oversized.mis", (unsigned)port);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "should_not_exist_big.mis", 5000u, &res),
                     OW_NET_ERR_SECURITY);
    OW_ASSERT(!file_exists(check_path));

    /* 6. Reject path traversal, encoded traversal, userinfo @, DOS stems, stock names & SSRF */
    snprintf(url, sizeof(url), "http://127.0.0.1:%u/mission/synth_v19.mis", (unsigned)port);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "../escape.mis", 5000u, &res), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "..\\escape.mis", 5000u, &res), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "/tmp/abs.mis", 5000u, &res), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "sub/dir.mis", 5000u, &res), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "C:evil.mis", 5000u, &res), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "payload.exe", 5000u, &res), OW_NET_ERR_SECURITY);
    /* Windows DOS reserved stems */
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "CON.mis", 5000u, &res), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "NUL.mis", 5000u, &res), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "COM1.mis", 5000u, &res), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "lpt9.mis", 5000u, &res), OW_NET_ERR_SECURITY);
    /* Retail stock mission overwrite protection */
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "Mik01.mis", 5000u, &res), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "mikhal1m.mis", 5000u, &res), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission("file:///etc/passwd", custom_dir, "ok.mis", 5000u, &res),
                     OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission("FILE:///etc/passwd", custom_dir, "ok.mis", 5000u, &res),
                     OW_NET_ERR_SECURITY);
    /* URL userinfo '@' & encoded traversal sequences */
    OW_ASSERT_EQ_INT(ow_net_http_validate_url("http://127.0.0.1@evil.example/mission/a.mis"), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_validate_url("http://localhost:80@169.254.169.254/mission/a.mis"), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_validate_url("http://127.0.0.1:8080/mission/a%2fb.mis"), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_validate_url("http://127.0.0.1:8080/mission/a%5cb.mis"), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_validate_url("http://127.0.0.1:8080/mission/.%2e/secret.mis"), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_validate_url("http://127.0.0.1:8080/mission/%2e./secret.mis"), OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_http_validate_url("http://127.0.0.1:8080/mission/..?a=1"), OW_NET_ERR_SECURITY);
    /* Origin pinning & private/loopback SSRF rejection */
    {
        char origin[128];
        char flat[128];
        snprintf(origin, sizeof(origin), "http://127.0.0.1:%u", (unsigned)port);
        OW_ASSERT_EQ_INT(ow_net_http_validate_pinned_mission_url(url, origin, flat, sizeof(flat)), OW_NET_OK);
        OW_ASSERT_STREQ(flat, "synth_v19.mis");
        OW_ASSERT_EQ_INT(ow_net_http_validate_pinned_mission_url(
                             "http://evil.example/mission/synth_v19.mis", origin, flat, sizeof(flat)),
                         OW_NET_ERR_SECURITY);
        OW_ASSERT_EQ_INT(ow_net_http_validate_pinned_mission_url(
                             "http://127.0.0.1:80/api/v1/games", origin, flat, sizeof(flat)),
                         OW_NET_ERR_SECURITY);
        OW_ASSERT_EQ_INT(ow_net_http_validate_pinned_mission_url(
                             "http://169.254.169.254/mission/meta.mis", "https://lobby.example.com",
                             flat, sizeof(flat)),
                         OW_NET_ERR_SECURITY);
        OW_ASSERT(ow_net_http_host_is_private_or_loopback("127.0.0.1"));
        OW_ASSERT(ow_net_http_host_is_private_or_loopback("127.1"));
        OW_ASSERT(ow_net_http_host_is_private_or_loopback("169.254.169.254"));
        OW_ASSERT(ow_net_http_host_is_private_or_loopback("10.0.0.1"));
        OW_ASSERT(ow_net_http_host_is_private_or_loopback("::1"));
        OW_ASSERT(ow_net_http_host_is_private_or_loopback("::ffff:127.0.0.1"));
        OW_ASSERT(!ow_net_http_host_is_private_or_loopback("lobby.example.com"));
        /* Structural .MIS validation: valid 21-byte header + truncated body must fail */
        {
            const uint8_t trunc_mis[32] = {
                0x14u, 'M','i','s','s','i','o','n',' ','B','u','i','l','d','e','r',' ','v','1','.','9',
                0x05u, 'B','a','d','!','!'
            };
            OW_ASSERT_EQ_INT(ow_net_http_validate_mis_bytes(trunc_mis, sizeof(trunc_mis)), OW_NET_ERR_SECURITY);
        }
    }
    snprintf(url, sizeof(url), "http://127.0.0.1:%u/mission/../secret.mis", (unsigned)port);
    OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "ok.mis", 5000u, &res),
                     OW_NET_ERR_SECURITY);

#if !defined(_WIN32)
    /* 7. Symlink safety in write_file_atomic (pre-existing target symlink must fail without clobbering victim) */
    {
        char victim_path[384], sym_target[384];
        FILE *vf;
        uint8_t *vbytes = NULL;
        size_t vlen = 0u;
        snprintf(victim_path, sizeof(victim_path), "%s/http_victim.txt", custom_dir);
        snprintf(sym_target,  sizeof(sym_target),  "%s/sym_dl.mis", custom_dir);
        (void)remove(sym_target);
        vf = fopen(victim_path, "wb");
        OW_ASSERT(vf != NULL);
        OW_ASSERT_EQ_SIZE(fwrite("DO_NOT_TOUCH", 1u, 12u, vf), 12u);
        fclose(vf);
        OW_ASSERT_EQ_INT(symlink(victim_path, sym_target), 0);
        snprintf(url, sizeof(url), "http://127.0.0.1:%u/mission/synth_v19.mis", (unsigned)port);
        OW_ASSERT_EQ_INT(ow_net_http_download_mission(url, custom_dir, "sym_dl.mis", 5000u, &res),
                         OW_NET_ERR_SECURITY);
        OW_ASSERT(read_entire_file(victim_path, &vbytes, &vlen));
        OW_ASSERT_EQ_SIZE(vlen, 12u);
        OW_ASSERT_MEMEQ(vbytes, "DO_NOT_TOUCH", 12u);
        free(vbytes);
        (void)remove(sym_target);
        (void)remove(victim_path);
    }
#endif

    ow_lan_signal_server_destroy(srv);
    free(fx.oversized_bytes);
    ow_vfs_free(fx.real_mik01_bytes);
}

/* ---------------------------------------------------------------------------
 * 5. Real libdatachannel WebRTC Localhost 2-Peer Handshake + LAN Discovery
 * --------------------------------------------------------------------------- */

#if defined(OW_HAVE_WEBRTC) && OW_HAVE_WEBRTC

static int wait_for_event(ow_net_transport *t, uint32_t want_type,
                          uint32_t timeout_ms, ow_net_event *out_ev,
                          uint8_t *out_copy, size_t copy_cap)
{
    uint32_t waited = 0u;
    while (waited < timeout_ms) {
        ow_net_event evs[16];
        uint32_t n = ow_net_poll(t, evs, 16u);
        uint32_t i;
        for (i = 0u; i < n; i++) {
            if (evs[i].type == want_type) {
                if (out_ev != NULL) {
                    *out_ev = evs[i];
                }
                if (out_copy != NULL && evs[i].data != NULL && evs[i].data_len > 0u) {
                    size_t ncopy = (evs[i].data_len < copy_cap) ? evs[i].data_len : copy_cap;
                    memcpy(out_copy, evs[i].data, ncopy);
                }
                return 1;
            }
        }
        sleep_ms(10u);
        waited += 10u;
    }
    return 0;
}

static void test_net_webrtc_real_handshake(void)
{
    ow_net_transport *host = NULL;
    ow_net_transport *cli  = NULL;
    ow_net_transport *cli2 = NULL;
    ow_net_config hcfg, ccfg, c2cfg;
    ow_net_session_desc hdesc, live_desc, discovered[4], info_desc, join_desc;
    ow_net_event ev;
    uint8_t rx_buf[256];
    uint32_t dcount = 0u;
    uint32_t cli_id = 0u;
    uint32_t cli2_id = 0u;
    char endpoint[128];
    char serve_dir[256];
    char custom_dir[256];
    char saved_path[512];
    char synth_path[320];
    uint8_t synth_bytes[512];
    size_t synth_len;
#if defined(__linux__)
    int fds_before     = count_proc_dir_entries("/proc/self/fd");
    int threads_before = count_proc_dir_entries("/proc/self/task");
#endif

    /* Prepare a synthetic v1.9 mission file in out-of-tree temp dir for host GET /mission/ test */
    make_test_subdir(serve_dir, sizeof(serve_dir), "host_missions");
    make_test_subdir(custom_dir, sizeof(custom_dir), "webrtc_custom");
    {
        synth_len = build_synthetic_mis(synth_bytes, sizeof(synth_bytes), 1, 0);
        snprintf(synth_path, sizeof(synth_path), "%s/arena_rtc.mis", serve_dir);
        {
            FILE *fp = fopen(synth_path, "wb");
            OW_ASSERT(fp != NULL);
            OW_ASSERT_EQ_SIZE(fwrite(synth_bytes, 1u, synth_len, fp), synth_len);
            fclose(fp);
        }
    }

    host = ow_net_create_webrtc();
    cli  = ow_net_create_webrtc();
    cli2 = ow_net_create_webrtc();
    OW_ASSERT(host != NULL && cli != NULL && cli2 != NULL);
    OW_ASSERT_STREQ(host->vtbl->name, "webrtc");

    /* Host uses OS ephemeral LAN UDP port & ephemeral HTTP signaling TCP port (no collisions!) */
    ow_net_config_defaults(&hcfg);
    hcfg.local_callsign     = "VesperaHost";
    hcfg.ephemeral_lan_port = 1;
    hcfg.lan_port           = 0u;
    hcfg.signal_port        = 0u;
    hcfg.ice_servers        = ""; /* direct localhost ICE candidates, mandatory DTLS */
    hcfg.serve_missions_dir = serve_dir;
    OW_ASSERT_EQ_INT(ow_net_init(host, &hcfg), OW_NET_OK);

    ow_net_session_desc_defaults(&hdesc);
    snprintf(hdesc.name, sizeof(hdesc.name), "Vespera WebRTC Arena");
    snprintf(hdesc.mission, sizeof(hdesc.mission), "arena_rtc.mis");
    snprintf(hdesc.password, sizeof(hdesc.password), "ow3d");
    hdesc.max_players = 4u;
    hdesc.signal_port = 0u;
    hdesc.lan_port    = 0u;
    OW_ASSERT_EQ_INT(ow_net_host(host, &hdesc), OW_NET_OK);
    OW_ASSERT_EQ_U32(ow_net_local_peer_id(host), OW_NET_PEER_HOST);

    OW_ASSERT_EQ_INT(ow_net_get_session_desc(host, &live_desc), OW_NET_OK);
    OW_ASSERT(live_desc.signal_port > 0u);
    OW_ASSERT(live_desc.lan_port > 0u);
    printf("  [webrtc] host bound HTTP=:%u LAN_UDP=:%u\n",
           (unsigned)live_desc.signal_port, (unsigned)live_desc.lan_port);

    /* Client initializes with host's ephemeral LAN discovery port */
    ow_net_config_defaults(&ccfg);
    ccfg.local_callsign      = "VesperaClient";
    ccfg.lan_port            = live_desc.lan_port;
    ccfg.ice_servers         = "";
    ccfg.custom_missions_dir = custom_dir;
    OW_ASSERT_EQ_INT(ow_net_init(cli, &ccfg), OW_NET_OK);

    /* 1. UDP LAN discovery probe finds hosted session */
    OW_ASSERT_EQ_INT(ow_net_discover(cli, discovered, 4u, &dcount, 1000u), OW_NET_OK);
    OW_ASSERT(dcount >= 1u);
    OW_ASSERT_STREQ(discovered[0].name, "Vespera WebRTC Arena");
    OW_ASSERT_STREQ(discovered[0].mission, "arena_rtc.mis");
    OW_ASSERT_EQ_U32(discovered[0].signal_port, live_desc.signal_port);

    /* 2. Micro-HTTP GET /info check */
    snprintf(endpoint, sizeof(endpoint), "http://127.0.0.1:%u", (unsigned)discovered[0].signal_port);
    OW_ASSERT_EQ_INT(ow_lan_signal_http_get_info(endpoint, 3000u, &info_desc), OW_NET_OK);
    OW_ASSERT_STREQ(info_desc.name, "Vespera WebRTC Arena");
    OW_ASSERT_EQ_U32(info_desc.max_players, 4u);

    /* 3. Wrong password rejected at HTTP /offer */
    join_desc = discovered[0];
    snprintf(join_desc.password, sizeof(join_desc.password), "badpass");
    OW_ASSERT_EQ_INT(ow_net_join(cli, endpoint, &join_desc), OW_NET_ERR_AUTH);

    /* 4. Real libdatachannel WebRTC handshake over HTTP POST /offer */
    snprintf(join_desc.password, sizeof(join_desc.password), "ow3d");
    OW_ASSERT_EQ_INT(ow_net_join(cli, endpoint, &join_desc), OW_NET_OK);
    cli_id = ow_net_local_peer_id(cli);
    OW_ASSERT(cli_id >= 2u);

    /* Client receives PEER_JOIN(host) and Host receives PEER_JOIN(cli_id) */
    OW_ASSERT(wait_for_event(cli, OW_NET_EVT_PEER_JOIN, 3000u, &ev, NULL, 0u));
    OW_ASSERT_EQ_U32(ev.peer_id, OW_NET_PEER_HOST);
    OW_ASSERT(wait_for_event(host, OW_NET_EVT_PEER_JOIN, 5000u, &ev, NULL, 0u));
    OW_ASSERT_EQ_U32(ev.peer_id, cli_id);
    printf("  [webrtc] DTLS+SCTP dual channels open! client peer_id=%u\n", (unsigned)cli_id);

    /* 5. Exchange reliable ("ow-rel") messages in BOTH directions */
    {
        const char h2c_rel[] = "host->client-reliable-dtls";
        const char c2h_rel[] = "client->host-reliable-dtls";

        OW_ASSERT_EQ_INT(ow_net_send(host, cli_id, h2c_rel, (uint32_t)strlen(h2c_rel), 1), OW_NET_OK);
        OW_ASSERT(wait_for_event(cli, OW_NET_EVT_DATA, 3000u, &ev, rx_buf, sizeof(rx_buf)));
        OW_ASSERT_EQ_U32(ev.peer_id, OW_NET_PEER_HOST);
        OW_ASSERT_EQ_U32(ev.reliable, 1u);
        OW_ASSERT_EQ_U32(ev.data_len, (uint32_t)strlen(h2c_rel));
        OW_ASSERT_MEMEQ(rx_buf, h2c_rel, strlen(h2c_rel));

        OW_ASSERT_EQ_INT(ow_net_send(cli, OW_NET_PEER_HOST, c2h_rel, (uint32_t)strlen(c2h_rel), 1), OW_NET_OK);
        OW_ASSERT(wait_for_event(host, OW_NET_EVT_DATA, 3000u, &ev, rx_buf, sizeof(rx_buf)));
        OW_ASSERT_EQ_U32(ev.peer_id, cli_id);
        OW_ASSERT_EQ_U32(ev.reliable, 1u);
        OW_ASSERT_EQ_U32(ev.data_len, (uint32_t)strlen(c2h_rel));
        OW_ASSERT_MEMEQ(rx_buf, c2h_rel, strlen(c2h_rel));
    }

    /* 6. Exchange unreliable ("ow-unrel", maxRetransmits=0) messages in BOTH directions */
    {
        const char h2c_unrel[] = "host->client-unrel-tick42";
        const char c2h_unrel[] = "client->host-unrel-tick43";

        OW_ASSERT_EQ_INT(ow_net_send(host, cli_id, h2c_unrel, (uint32_t)strlen(h2c_unrel), 0), OW_NET_OK);
        OW_ASSERT(wait_for_event(cli, OW_NET_EVT_DATA, 3000u, &ev, rx_buf, sizeof(rx_buf)));
        OW_ASSERT_EQ_U32(ev.peer_id, OW_NET_PEER_HOST);
        OW_ASSERT_EQ_U32(ev.reliable, 0u);
        OW_ASSERT_EQ_U32(ev.data_len, (uint32_t)strlen(h2c_unrel));
        OW_ASSERT_MEMEQ(rx_buf, h2c_unrel, strlen(h2c_unrel));

        OW_ASSERT_EQ_INT(ow_net_send(cli, OW_NET_PEER_HOST, c2h_unrel, (uint32_t)strlen(c2h_unrel), 0), OW_NET_OK);
        OW_ASSERT(wait_for_event(host, OW_NET_EVT_DATA, 3000u, &ev, rx_buf, sizeof(rx_buf)));
        OW_ASSERT_EQ_U32(ev.peer_id, cli_id);
        OW_ASSERT_EQ_U32(ev.reliable, 0u);
        OW_ASSERT_EQ_U32(ev.data_len, (uint32_t)strlen(c2h_unrel));
        OW_ASSERT_MEMEQ(rx_buf, c2h_unrel, strlen(c2h_unrel));
    }

    /* 7. Second client joins -> verify 3-peer WebRTC star broadcast + peer-to-peer relay */
    ow_net_config_defaults(&c2cfg);
    c2cfg.local_callsign      = "JuddClient";
    c2cfg.lan_port            = live_desc.lan_port;
    c2cfg.ice_servers         = "";
    c2cfg.custom_missions_dir = custom_dir;
    OW_ASSERT_EQ_INT(ow_net_init(cli2, &c2cfg), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_join(cli2, endpoint, &join_desc), OW_NET_OK);
    cli2_id = ow_net_local_peer_id(cli2);
    OW_ASSERT(cli2_id > cli_id);
    OW_ASSERT(wait_for_event(cli2, OW_NET_EVT_PEER_JOIN, 3000u, &ev, NULL, 0u));
    OW_ASSERT(wait_for_event(host, OW_NET_EVT_PEER_JOIN, 5000u, &ev, NULL, 0u));
    OW_ASSERT_EQ_U32(ev.peer_id, cli2_id);
    /* cli1 receives star notification about cli2 joining */
    OW_ASSERT(wait_for_event(cli, OW_NET_EVT_PEER_JOIN, 3000u, &ev, NULL, 0u));
    OW_ASSERT_EQ_U32(ev.peer_id, cli2_id);

    {
        const char bcast_msg[] = "host-broadcast-start-match";
        const char relay_msg[] = "cli1->cli2-star-relayed-dtls";

        /* Host broadcast reaches BOTH cli and cli2 */
        OW_ASSERT_EQ_INT(ow_net_send(host, OW_NET_PEER_BROADCAST, bcast_msg, (uint32_t)strlen(bcast_msg), 1), OW_NET_OK);
        OW_ASSERT(wait_for_event(cli, OW_NET_EVT_DATA, 3000u, &ev, rx_buf, sizeof(rx_buf)));
        OW_ASSERT_EQ_U32(ev.peer_id, OW_NET_PEER_HOST);
        OW_ASSERT_EQ_U32(ev.reliable, 1u);
        OW_ASSERT_MEMEQ(rx_buf, bcast_msg, strlen(bcast_msg));
        OW_ASSERT(wait_for_event(cli2, OW_NET_EVT_DATA, 3000u, &ev, rx_buf, sizeof(rx_buf)));
        OW_ASSERT_EQ_U32(ev.peer_id, OW_NET_PEER_HOST);
        OW_ASSERT_EQ_U32(ev.reliable, 1u);
        OW_ASSERT_MEMEQ(rx_buf, bcast_msg, strlen(bcast_msg));

        /* Security: Guest-to-guest and guest-broadcast blind relay MUST be blocked */
        OW_ASSERT_EQ_INT(ow_net_send(cli, cli2_id, relay_msg, (uint32_t)strlen(relay_msg), 0),
                         OW_NET_ERR_SECURITY);
        OW_ASSERT_EQ_INT(ow_net_send(cli, OW_NET_PEER_BROADCAST, relay_msg, (uint32_t)strlen(relay_msg), 1),
                         OW_NET_ERR_SECURITY);

        snprintf(hdesc.name, sizeof(hdesc.name), "Vespera Round 2");
        OW_ASSERT_EQ_INT(ow_net_set_session_desc(host, &hdesc), OW_NET_OK);
        OW_ASSERT(wait_for_event(cli, OW_NET_EVT_SESSION_UPDATED, 3000u, &ev, NULL, 0u));
        OW_ASSERT_EQ_INT(ow_net_get_session_desc(cli, &live_desc), OW_NET_OK);
        OW_ASSERT_STREQ(live_desc.name, "Vespera Round 2");
    }

    /* 8. Client downloads custom mission directly via joined host's HTTP /mission/ endpoint,
     *    while relative traversal, off-origin SSRF, DOS stems, and stock names are rejected. */
    saved_path[0] = '\0';
    OW_ASSERT_EQ_INT(ow_net_download_mission(cli, "../escape.mis", "downloaded_rtc.mis",
                                             saved_path, sizeof(saved_path)),
                     OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_download_mission(cli, ".%2e/api/v1/games", "downloaded_rtc.mis",
                                             saved_path, sizeof(saved_path)),
                     OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_download_mission(cli, "http://evil.example/mission/arena_rtc.mis",
                                             "downloaded_rtc.mis", saved_path, sizeof(saved_path)),
                     OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_download_mission(cli, "arena_rtc.mis", "Mik01.mis",
                                             saved_path, sizeof(saved_path)),
                     OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_download_mission(cli, "arena_rtc.mis", "CON.mis",
                                             saved_path, sizeof(saved_path)),
                     OW_NET_ERR_SECURITY);
    OW_ASSERT_EQ_INT(ow_net_download_mission(cli, "arena_rtc.mis", "downloaded_rtc.mis",
                                             saved_path, sizeof(saved_path)),
                     OW_NET_OK);
    {
        uint8_t *got_bytes = NULL;
        size_t got_len = 0u;
        OW_ASSERT(read_entire_file(saved_path, &got_bytes, &got_len));
        OW_ASSERT_EQ_SIZE(got_len, synth_len);
        OW_ASSERT_MEMEQ(got_bytes, synth_bytes, synth_len);
        free(got_bytes);
    }

    /* 9. Clean disconnect & shutdown with zero leaked threads/fds */
    ow_net_leave(cli2);
    OW_ASSERT(wait_for_event(host, OW_NET_EVT_PEER_LEAVE, 3000u, &ev, NULL, 0u));
    OW_ASSERT_EQ_U32(ev.peer_id, cli2_id);
    OW_ASSERT(wait_for_event(cli, OW_NET_EVT_PEER_LEAVE, 3000u, &ev, NULL, 0u));
    OW_ASSERT_EQ_U32(ev.peer_id, cli2_id);

    ow_net_leave(cli);
    OW_ASSERT(wait_for_event(host, OW_NET_EVT_PEER_LEAVE, 3000u, &ev, NULL, 0u));
    OW_ASSERT_EQ_U32(ev.peer_id, cli_id);

    ow_net_destroy(cli2);
    ow_net_destroy(cli);
    ow_net_destroy(host);

#if defined(__linux__)
    /* Give OS a brief beat for detached RTC cleanup thread exit if still unwinding */
    {
        int attempt;
        int fds_after = -1;
        int threads_after = -1;
        for (attempt = 0; attempt < 40; attempt++) {
            fds_after     = count_proc_dir_entries("/proc/self/fd");
            threads_after = count_proc_dir_entries("/proc/self/task");
            if (fds_after <= fds_before && threads_after <= threads_before) {
                break;
            }
            sleep_ms(25u);
        }
        printf("  [webrtc] hygiene: fds %d -> %d, threads %d -> %d\n",
               fds_before, fds_after, threads_before, threads_after);
        if (fds_before >= 0) {
            OW_ASSERT(fds_after <= fds_before);
        }
        if (threads_before >= 0) {
            OW_ASSERT(threads_after <= threads_before);
        }
    }
#endif
}

#endif /* OW_HAVE_WEBRTC */

static void send_raw_http_and_read(uint16_t port, const char *raw_req,
                                   char *out_resp, size_t out_cap)
{
    struct sockaddr_in sa;
    int got;
#if defined(_WIN32)
    SOCKET fd = socket(AF_INET, SOCK_STREAM, 0);
    OW_ASSERT(fd != INVALID_SOCKET);
#else
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    OW_ASSERT(fd >= 0);
#endif
    memset(&sa, 0, sizeof(sa));
    sa.sin_family      = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sa.sin_port        = htons(port);
    OW_ASSERT_EQ_INT(connect(fd, (struct sockaddr *)&sa, (socklen_t)sizeof(sa)), 0);
    OW_ASSERT(send(fd, raw_req, (int)strlen(raw_req), 0) == (int)strlen(raw_req));
    memset(out_resp, 0, out_cap);
    got = (int)recv(fd, out_resp, (int)(out_cap - 1u), 0);
    OW_ASSERT(got > 0);
    out_resp[got] = '\0';
#if defined(_WIN32)
    closesocket(fd);
#else
    close(fd);
#endif
}

static void test_lan_signal_http_security(void)
{
    ow_lan_signal_server_cfg scfg;
    ow_lan_signal_server *srv = NULL;
    uint16_t port;
    char host_out[128];
    uint16_t port_out = 0u;
    char resp[512];

    /* Endpoint parser rejects userinfo '@', negative port, and trailing garbage */
    OW_ASSERT_EQ_INT(ow_lan_signal_parse_endpoint("http://127.0.0.1@evil.com:8080/x", 80u,
                                                  host_out, sizeof(host_out), &port_out, NULL, 0u),
                     OW_NET_ERR_INVALID);
    OW_ASSERT_EQ_INT(ow_lan_signal_parse_endpoint("http://127.0.0.1:-1/offer", 80u,
                                                  host_out, sizeof(host_out), &port_out, NULL, 0u),
                     OW_NET_ERR_INVALID);
    OW_ASSERT_EQ_INT(ow_lan_signal_parse_endpoint("http://127.0.0.1:80abc/offer", 80u,
                                                  host_out, sizeof(host_out), &port_out, NULL, 0u),
                     OW_NET_ERR_INVALID);
    OW_ASSERT_EQ_INT(ow_lan_signal_parse_endpoint("http://127.0.0.1:8080/api", 80u,
                                                  host_out, sizeof(host_out), &port_out, NULL, 0u),
                     OW_NET_OK);
    OW_ASSERT_STREQ(host_out, "127.0.0.1");
    OW_ASSERT_EQ_U32(port_out, 8080u);

    memset(&scfg, 0, sizeof(scfg));
    scfg.bind_addr          = "127.0.0.1";
    scfg.http_port          = 0u;
    scfg.disable_lan_beacon = 1;
    OW_ASSERT_EQ_INT(ow_lan_signal_server_create(&srv, &scfg, NULL), OW_NET_OK);
    port = ow_lan_signal_server_http_port(srv);
    OW_ASSERT(port > 0u);
    OW_ASSERT_EQ_INT(ow_lan_signal_server_start_bg(srv), OW_NET_OK);

    /* Negative Content-Length must return 400 Bad Request (never wrap strtoul) */
    send_raw_http_and_read(port,
                           "POST /offer HTTP/1.1\r\n"
                           "Host: 127.0.0.1\r\n"
                           "Content-Length: -1\r\n"
                           "\r\n",
                           resp, sizeof(resp));
    OW_ASSERT(strstr(resp, "400 Bad Request") != NULL);

    /* Non-digit Content-Length must return 400 Bad Request */
    send_raw_http_and_read(port,
                           "POST /offer HTTP/1.1\r\n"
                           "Host: 127.0.0.1\r\n"
                           "Content-Length: 10abc\r\n"
                           "\r\n",
                           resp, sizeof(resp));
    OW_ASSERT(strstr(resp, "400 Bad Request") != NULL);

    /* Huge Content-Length must return 413 Payload Too Large (never overflow header_end + content_len) */
    send_raw_http_and_read(port,
                           "POST /offer HTTP/1.1\r\n"
                           "Host: 127.0.0.1\r\n"
                           "Content-Length: 18446744073709551615\r\n"
                           "\r\n",
                           resp, sizeof(resp));
    OW_ASSERT(strstr(resp, "413 Payload Too Large") != NULL);

    ow_lan_signal_server_destroy(srv);
}

#if defined(OW_HAVE_WEBRTC) && OW_HAVE_WEBRTC
static void test_net_webrtc_zombie_slot_reap_and_relay_bind(void)
{
    ow_net_transport *host = NULL;
    ow_net_config hcfg;
    ow_net_session_desc hdesc, live_desc;
    char endpoint[128];
    ow_signal_offer_req *req = NULL;
    ow_signal_offer_resp *resp = NULL;
    static const char k_dummy_sdp[] =
        "v=0\r\n"
        "o=- 123456 2 IN IP4 127.0.0.1\r\n"
        "s=-\r\n"
        "t=0 0\r\n"
        "a=group:BUNDLE 0\r\n"
        "m=application 9 UDP/DTLS/SCTP webrtc-datachannel\r\n"
        "c=IN IP4 0.0.0.0\r\n"
        "a=ice-ufrag:zombieufrag\r\n"
        "a=ice-pwd:zombiepassword1234567890\r\n"
        "a=fingerprint:sha-256 00:11:22:33:44:55:66:77:88:99:AA:BB:CC:DD:EE:FF:00:11:22:33:44:55:66:77:88:99:AA:BB:CC:DD:EE:FF\r\n"
        "a=setup:actpass\r\n"
        "a=mid:0\r\n"
        "a=sctp-port:5000\r\n";

    /* Configure short handshake timeout for deterministic test */
    test_set_env("OW_WEBRTC_HANDSHAKE_TIMEOUT_MS", "350");

    host = ow_net_create_webrtc();
    OW_ASSERT(host != NULL);
    ow_net_config_defaults(&hcfg);
    hcfg.local_callsign     = "RelayHost";
    hcfg.signal_url         = "relay"; /* Forces 127.0.0.1 loopback bind */
    hcfg.signal_port        = 0u;
    hcfg.disable_lan_beacon = 1;
    hcfg.ice_servers        = "";
    OW_ASSERT_EQ_INT(ow_net_init(host, &hcfg), OW_NET_OK);

    ow_net_session_desc_defaults(&hdesc);
    snprintf(hdesc.name, sizeof(hdesc.name), "Zombie Reap Test");
    hdesc.max_players = 3u; /* 1 host + 2 guest slots */
    OW_ASSERT_EQ_INT(ow_net_host(host, &hdesc), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_get_session_desc(host, &live_desc), OW_NET_OK);
    OW_ASSERT(live_desc.signal_port > 0u);
    snprintf(endpoint, sizeof(endpoint), "http://127.0.0.1:%u", (unsigned)live_desc.signal_port);

    req  = (ow_signal_offer_req *)calloc(1u, sizeof(*req));
    resp = (ow_signal_offer_resp *)calloc(1u, sizeof(*resp));
    OW_ASSERT(req != NULL && resp != NULL);
    snprintf(req->guid, sizeof(req->guid), "%s", OW_OUTWARS_APP_GUID_STR);
    snprintf(req->callsign, sizeof(req->callsign), "ZombieOffer");
    snprintf(req->sdp, sizeof(req->sdp), "%s", k_dummy_sdp);

    /* Fill both guest slots with incomplete offers that never open DataChannels */
    OW_ASSERT_EQ_INT(ow_lan_signal_http_post_offer(endpoint, 5000u, req, resp), OW_NET_OK);
    memset(resp, 0, sizeof(*resp));
    OW_ASSERT_EQ_INT(ow_lan_signal_http_post_offer(endpoint, 5000u, req, resp), OW_NET_OK);

    /* 3rd immediate offer hits full capacity */
    memset(resp, 0, sizeof(*resp));
    OW_ASSERT_EQ_INT(ow_lan_signal_http_post_offer(endpoint, 5000u, req, resp), OW_NET_ERR_FULL);

    /* Wait past 350ms handshake timeout -> zombie slots MUST be reaped automatically */
    sleep_ms(450u);
    memset(resp, 0, sizeof(*resp));
    OW_ASSERT_EQ_INT(ow_lan_signal_http_post_offer(endpoint, 5000u, req, resp), OW_NET_OK);
    OW_ASSERT(resp->peer_id >= 4u);

    free(req);
    free(resp);
    ow_net_destroy(host);
    test_set_env("OW_WEBRTC_HANDSHAKE_TIMEOUT_MS", NULL);
}
#endif

int main(void)
{
    OW_RUN_TEST(test_guid_and_dplay_bridge);
    OW_RUN_TEST(test_net_none);
    OW_RUN_TEST(test_net_loopback_star);
    OW_RUN_TEST(test_net_http_downloader);
    OW_RUN_TEST(test_lan_signal_http_security);
#if defined(OW_HAVE_WEBRTC) && OW_HAVE_WEBRTC
    OW_RUN_TEST(test_net_webrtc_real_handshake);
    OW_RUN_TEST(test_net_webrtc_zombie_slot_reap_and_relay_bind);
#else
    printf("SKIP test_net_webrtc_real_handshake (OW_HAVE_WEBRTC=0)\n");
#endif
    OW_TEST_FINISH("phase3_net_transports");
}

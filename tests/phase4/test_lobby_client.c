/* test_lobby_client.c - the lobby's client, the relay of a hosted game, and a pair over real WebRTC
 *
 * The lobby is a small HTTP server in this process that also answers wrongly on purpose: addresses that lead somewhere
 * else, files that are no missions, broken JSON and broken HTTP. At the end is what a mission from a stranger can
 * do to the reader. */

#if !defined(_WIN32)
#  if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#    define _DARWIN_C_SOURCE 1
#  endif
#  define _POSIX_C_SOURCE 200809L
#endif

#include "renderer/ow_sha256.h"
#include "renderer/ow_visual_mode.h"
#include "standalone/ow_formats.h"
#include "standalone/ow_json.h"
#include "standalone/ow_lobby_relay.h"
#include "standalone/ow_net_session.h"
#include "standalone/ow_sim.h"

#include "../phase3/ow_test.h"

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
#if !defined(OW_STANDALONE_HAVE_NET) || OW_STANDALONE_HAVE_NET
static void ow_test_sleep_ms(uint32_t ms)
{
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)((ms % 1000u) * 1000000u);
    (void)nanosleep(&ts, NULL);
}
#endif
#endif

extern int ow_lobby_list_rooms_json(const char *lobby_url, char *out_buf, size_t out_cap);
extern int ow_lobby_http_request_socket(const char *url, const char *method,
                                        const char *extra_header_name, const char *extra_header_val,
                                        const uint8_t *req_body, size_t req_len,
                                        uint32_t timeout_ms, size_t max_resp_bytes,
                                        uint32_t *out_status, uint8_t **out_body, size_t *out_len);

/* ---- a small mission file --------------------------------------------------- */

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

/* ---- a pretend lobby --------------------------------------------------------- */

typedef struct mock_dropzone {
    ow_tsock_t listen_fd;
    uint16_t   port;
    volatile int stop;
    int        game_active;
    int        heartbeat_seen;
    int        close_seen;
    int        offers;           /* so many knock at the lobby's door, each once */
    int        answers;
    char       told[1024];       /* the last heartbeat, */
    char       answer[4][1024];  /* and what the relay has answered */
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

/* A whole request: until its head ends, and then as much as it says. Returns its length, or 0. */
static int recv_http_req(ow_tsock_t cfd, char *req, size_t cap)
{
    size_t have = 0u;
    memset(req, 0, cap);
    while (have + 1u < cap) {
        const int got = (int)recv(cfd, req + have, (int)(cap - 1u - have), 0);
        const char *end, *says;
        if (got <= 0) break;
        have += (size_t)got;
        end = strstr(req, "\r\n\r\n");
        if (end == NULL) continue;
        says = strstr(req, "ontent-");
        while (says != NULL && says < end && strncmp(says, "ontent-Length: ", 15u) != 0 &&
               strncmp(says, "ontent-length: ", 15u) != 0) says = strstr(says + 1, "ontent-");
        if (says == NULL || says > end || have >= (size_t)(end + 4 - req) + (size_t)atol(says + 15)) break;
    }
    return (int)have;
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

        got = recv_http_req(cfd, req, sizeof(req));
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
            } else if (strcmp(method, "GET") == 0 &&
                       strncmp(path, "/api/v1/games/gm_test01/poll-offers", 35u) == 0) {
                if (strstr(req, "ht_secret99") == NULL) {
                    send_http_resp(cfd, 401, "Unauthorized", "application/json", "{}", 2u);
                } else if (m->offers > 0) { /* with things in it that a careless reader would trip over */
                    m->offers--;
                    snprintf(body, sizeof(body),
                             "{ \"offers\" : [ {\"note\":\"}]\\\"{\",\"offer_id\":\"of_%d\",\"callsign\":\"Kim \\\"K\\\"\","
                             "\"password\":\"%s\",\"sdp\":\"v=0\\r\\na=x\",\"candidates\":[{\"c\":\"1 ]\"}]} ,"
                             " {\"offer_id\":\"\"}, {\"offer_id\":\"of_no_sdp\"} ] }",
                             m->offers, m->offers == 1 ? "blue" : m->offers == 0 ? "red" : "full");
                    send_http_resp(cfd, 200, "OK", "application/json", body, strlen(body));
                } else {
                    send_http_resp(cfd, 200, "OK", "application/json", "{\"offers\":[]}", 13u);
                }
            } else if (strcmp(method, "POST") == 0 && strcmp(path, "/offer") == 0) {
                /* This would be our own signalling. */
                if (strstr(req, "\"password\":\"blue\"") != NULL &&
                    strstr(req, "\"callsign\":\"Kim \\\"K\\\"\"") != NULL && strstr(req, "\"sdp\":\"v=0\\r\\na=x\"") != NULL &&
                    strstr(req, "\"candidates\":[{\"c\":\"1 ]\"}]") != NULL && strstr(req, OW_OUTWARS_APP_GUID_STR) != NULL) {
                    const char *j = "{\"peer_id\":5,\"host_peer_id\":1,\"sdp\":\"v=0 yes\",\"candidates\":[1,2]}";
                    send_http_resp(cfd, 200, "OK", "application/json", j, strlen(j));
                } else if (strstr(req, "\"password\":\"full\"") != NULL) {
                    send_http_resp(cfd, 503, "Full", "application/json", "{}", 2u);
                } else {
                    send_http_resp(cfd, 403, "Forbidden", "application/json", "{}", 2u);
                }
            } else if (strcmp(method, "POST") == 0 &&
                       strcmp(path, "/api/v1/games/gm_test01/answer") == 0) {
                const char *said = strstr(req, "\r\n\r\n");
                if (strstr(req, "ht_secret99") != NULL && said != NULL && m->answers < 4)
                    snprintf(m->answer[m->answers], sizeof(m->answer[0]), "%s", said + 4);
                m->answers++;
                send_http_resp(cfd, 200, "OK", "application/json", "{}", 2u);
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
                    const char *said = strstr(req, "\r\n\r\n");
                    m->cur_players = 2u;
                    snprintf(m->told, sizeof(m->told), "%s", said != NULL ? said + 4 : "");
                    m->heartbeat_seen++;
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

    OW_ASSERT_STREQ(srv.told, "{\"cur_players\":2}");
    {
        ow_lobby_update what = {"new \"one\"", "Team War", 1, 3u, 6u};
        OW_ASSERT_EQ_INT(ow_lobby_update_game(lobby_url, created.game_id, created.host_token, &what), OW_NET_OK);
        OW_ASSERT_STREQ(srv.told, "{\"cur_players\":3,\"max_players\":6,\"mission\":\"new \\\"one\\\"\","
                                  "\"mode\":\"Team War\",\"status\":\"in_progress\"}");
        what.playing = 0;
        what.mission = what.mode = NULL;
        what.max_players = 0u;
        OW_ASSERT_EQ_INT(ow_lobby_update_game(lobby_url, created.game_id, created.host_token, &what), OW_NET_OK);
        OW_ASSERT_STREQ(srv.told, "{\"cur_players\":3,\"status\":\"open\"}");
        OW_ASSERT_EQ_INT(ow_lobby_update_game(lobby_url, created.game_id, "nobody's", &what), OW_NET_ERR_AUTH);
        OW_ASSERT_EQ_INT(ow_lobby_update_game(lobby_url, "../x", created.host_token, &what), OW_NET_ERR_INVALID);
        OW_ASSERT_EQ_INT(ow_lobby_update_game(lobby_url, created.game_id, created.host_token, NULL), OW_NET_ERR_INVALID);
    }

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

#if !defined(OW_STANDALONE_HAVE_NET) || OW_STANDALONE_HAVE_NET
    /* 8. The relay: whoever knocks at the lobby's door gets our own signalling's answer, and the lobby hears what is
     * played as soon as it changes. The pretend lobby is our signalling as well. */
    {
        ow_lobby_shown what;
        ow_lobby_relay *relay;
        char value[64];
        int i;
        memset(&what, 0, sizeof(what));
        snprintf(what.mission, sizeof(what.mission), "rag2m");
        snprintf(what.mode, sizeof(what.mode), "Free For All");
        what.players = 2u;
        what.max_players = 8u;
        srv.close_seen = srv.heartbeat_seen = 0;
        srv.offers = 3;
        relay = ow_lobby_relay_start(lobby_url, &created, srv.port, &what);
        OW_ASSERT(relay != NULL);
        for (i = 0; i < 500 && srv.answers < 3; i++) ow_test_sleep_ms(10u);
        OW_ASSERT_EQ_INT(srv.answers, 3);
        OW_ASSERT_EQ_INT(srv.heartbeat_seen, 0); /* nothing new */
        OW_ASSERT(ow_json_text(ow_json_find(srv.answer[0], "offer_id"), value, sizeof(value)));
        OW_ASSERT_STREQ(value, "of_2");
        OW_ASSERT(ow_json_text(ow_json_find(srv.answer[0], "status"), value, sizeof(value)));
        OW_ASSERT_STREQ(value, "full");
        OW_ASSERT_STREQ(srv.answer[1], "{\"offer_id\":\"of_1\",\"status\":\"ok\",\"peer_id\":5,\"host_peer_id\":1,"
                                       "\"sdp\":\"v=0 yes\",\"candidates\":[1,2],\"cur_players\":2}");
        OW_ASSERT(ow_json_text(ow_json_find(srv.answer[2], "status"), value, sizeof(value)));
        OW_ASSERT_STREQ(value, "auth");
        ow_lobby_relay_show(relay, &what); /* still nothing new */
        ow_test_sleep_ms(100u);
        OW_ASSERT_EQ_INT(srv.heartbeat_seen, 0);
        what.playing = 1;
        ow_lobby_relay_show(relay, &what);
        for (i = 0; i < 500 && srv.heartbeat_seen == 0; i++) ow_test_sleep_ms(10u);
        OW_ASSERT(strstr(srv.told, "\"mission\":\"rag2m\",\"mode\":\"Free For All\",\"status\":\"in_progress\"") != NULL);
        ow_lobby_relay_stop(relay);
        OW_ASSERT_EQ_INT(srv.close_seen, 1);
        ow_lobby_relay_stop(NULL);
    }
#endif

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

/* ---- a real pair over WebRTC ------------------------------------------------ */

#if (!defined(OW_STANDALONE_HAVE_NET) || OW_STANDALONE_HAVE_NET) && defined(OW_HAVE_WEBRTC) && OW_HAVE_WEBRTC
/* A host and a guest on this machine, with a password. He is let in, and they talk. */
static void test_a_real_pair(void)
{
    ow_net_session *host = NULL, *guest = NULL;
    ow_net_session_config cfg;
    char url[OW_NET_URL_CAP];
    int i, said = 0;
    OW_ASSERT_EQ_INT(ow_net_session_create(&host), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_session_create(&guest), OW_NET_OK);
    ow_net_session_config_defaults(&cfg);
    cfg.callsign = "Vespera";
    cfg.password = "blue";
    strcpy(cfg.game.mission, "rag2m");
    OW_ASSERT_EQ_INT(ow_net_session_host(host, &cfg), OW_NET_OK);
    snprintf(url, sizeof url, "%s", ow_net_session_signal_url(host));
    OW_ASSERT(strncmp(url, "http://127.0.0.1:", 17u) == 0);

    ow_net_session_config_defaults(&cfg);
    cfg.callsign   = "Guest";
    cfg.signal_url = url;
    cfg.password   = "red";
    OW_ASSERT_EQ_INT(ow_net_session_join(guest, &cfg), OW_NET_ERR_AUTH);
    OW_ASSERT_EQ_INT(ow_net_session_get_role(guest), OW_NET_ROLE_OFFLINE);
    cfg.password = "blue";
    OW_ASSERT_EQ_INT(ow_net_session_join(guest, &cfg), OW_NET_OK);
    for (i = 0; i < 400; i++) {
        (void)ow_net_session_step(host, NULL, 33u);
        (void)ow_net_session_step(guest, NULL, 33u);
        if (ow_net_session_state(guest) == OW_ROOM_WAITING && !said) said = ow_net_session_say(guest, "Over a real line", 0) == 0;
        if (said && ow_net_session_chat_count(guest) > 0u) break;
        ow_test_sleep_ms(20u);
    }
    OW_ASSERT_EQ_INT(ow_net_session_state(guest), OW_ROOM_WAITING);
    OW_ASSERT_EQ_INT(ow_net_session_room(guest)->own, 1);
    OW_ASSERT_STREQ(ow_net_session_room(guest)->mission, "rag2m");
    OW_ASSERT_STREQ(ow_net_session_room(host)->seat[1].name, "Guest");
    OW_ASSERT_STREQ(ow_net_session_chat(guest, ow_net_session_chat_count(guest))->text, "Over a real line");
    /* The host goes, and the guest hears of it. */
    ow_net_session_destroy(host);
    for (i = 0; i < 1000 && ow_net_session_get_role(guest) != OW_NET_ROLE_OFFLINE; i++) {
        (void)ow_net_session_step(guest, NULL, 33u);
        ow_test_sleep_ms(20u);
    }
    OW_ASSERT_EQ_INT(ow_net_session_why(guest), OW_REFUSED_GONE);
    ow_net_session_destroy(guest);
}
#endif

/* ---- a mission from a stranger ------------------------------------------------ */

/* Numbers that do not fit (INT32_MAX times 32), and fog that is no number at all */
static void test_a_hostile_mission(void)
{
    int i;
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
}

int main(void)
{
    OW_RUN_TEST(test_dropzone_http_client_roundtrip);
#if (!defined(OW_STANDALONE_HAVE_NET) || OW_STANDALONE_HAVE_NET) && defined(OW_HAVE_WEBRTC) && OW_HAVE_WEBRTC
    OW_RUN_TEST(test_a_real_pair);
#endif
    OW_RUN_TEST(test_a_hostile_mission);
    OW_TEST_FINISH("test_lobby_client");
}

#if !defined(_WIN32)
#  if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#    define _DARWIN_C_SOURCE 1
#  endif
#  define _POSIX_C_SOURCE 200809L
#endif

#include "net/ow_net_lan_signal.h"
#include "net/ow_net_http.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  include <windows.h>
#  include <process.h>
typedef SOCKET ow_sock_t;
#  define OW_INVALID_SOCK INVALID_SOCKET
#  define ow_sock_close(s) closesocket(s)
typedef CRITICAL_SECTION ow_mutex_t;
#  define ow_mutex_init(m)    InitializeCriticalSection(m)
#  define ow_mutex_destroy(m) DeleteCriticalSection(m)
#  define ow_mutex_lock(m)    EnterCriticalSection(m)
#  define ow_mutex_unlock(m)  LeaveCriticalSection(m)
#else
#  include <arpa/inet.h>
#  include <fcntl.h>
#  include <netdb.h>
#  include <netinet/in.h>
#  include <poll.h>
#  include <pthread.h>
#  include <sys/socket.h>
#  include <sys/types.h>
#  include <unistd.h>
typedef int ow_sock_t;
#  define OW_INVALID_SOCK (-1)
#  define ow_sock_close(s) close(s)
typedef pthread_mutex_t ow_mutex_t;
#  define ow_mutex_init(m)    pthread_mutex_init((m), NULL)
#  define ow_mutex_destroy(m) pthread_mutex_destroy(m)
#  define ow_mutex_lock(m)    pthread_mutex_lock(m)
#  define ow_mutex_unlock(m)  pthread_mutex_unlock(m)
#endif

#define OW_LAN_MAGIC            "OWLAN1"
#define OW_LAN_MAGIC_LEN        6u
#define OW_LAN_PKT_PROBE        ((uint8_t)'P')
#define OW_LAN_PKT_ANNOUNCE     ((uint8_t)'A')

#define OW_HTTP_MAX_CONNS       16u
#define OW_HTTP_REQ_MAX_BYTES   (64u * 1024u)
#define OW_HTTP_CONN_TIMEOUT_MS 5000u

/* ---------------------------------------------------------------------------
 * Time & Platform Socket Helpers
 * --------------------------------------------------------------------------- */

static void net_platform_init_once(void)
{
#if defined(_WIN32)
    static volatile LONG g_wsa_init = 0;
    if (InterlockedCompareExchange(&g_wsa_init, 1, 0) == 0) {
        WSADATA wsa;
        (void)WSAStartup(MAKEWORD(2, 2), &wsa);
    }
#endif
}

static uint64_t monotonic_ms(void)
{
#if defined(_WIN32)
    return (uint64_t)GetTickCount64();
#else
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0u;
    }
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
#endif
}

static int sock_set_nonblocking(ow_sock_t s)
{
#if defined(_WIN32)
    u_long mode = 1u;
    return (ioctlsocket(s, FIONBIO, &mode) == 0) ? OW_NET_OK : OW_NET_ERR_IO;
#else
    int flags = fcntl(s, F_GETFL, 0);
    if (flags < 0) {
        return OW_NET_ERR_IO;
    }
    if (fcntl(s, F_SETFL, flags | O_NONBLOCK) < 0) {
        return OW_NET_ERR_IO;
    }
    return OW_NET_OK;
#endif
}

static int sock_would_block(void)
{
#if defined(_WIN32)
    int err = WSAGetLastError();
    return (err == WSAEWOULDBLOCK || err == WSAEINPROGRESS);
#else
    return (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS);
#endif
}

static void copy_cstr(char *dst, size_t cap, const char *src)
{
    size_t len;
    if (dst == NULL || cap == 0u) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    len = strlen(src);
    if (len >= cap) {
        len = cap - 1u;
    }
    if (len > 0u) {
        memcpy(dst, src, len);
    }
    dst[len] = '\0';
}

/* ---------------------------------------------------------------------------
 * Minimal Dynamic String Builder + Safe JSON Encode / Decode Helpers
 * --------------------------------------------------------------------------- */

typedef struct str_buf {
    char  *data;
    size_t len;
    size_t cap;
    int    oom;
} str_buf;

static void sb_free(str_buf *sb)
{
    free(sb->data);
    sb->data = NULL;
    sb->len  = 0u;
    sb->cap  = 0u;
    sb->oom  = 0;
}

static int sb_reserve(str_buf *sb, size_t extra)
{
    size_t need;
    if (sb->oom) {
        return 0;
    }
    need = sb->len + extra + 1u;
    if (need <= sb->cap) {
        return 1;
    }
    {
        size_t ncap = (sb->cap == 0u) ? 512u : (sb->cap * 2u);
        char *next;
        while (ncap < need) {
            ncap *= 2u;
        }
        next = (char *)realloc(sb->data, ncap);
        if (next == NULL) {
            sb->oom = 1;
            return 0;
        }
        sb->data = next;
        sb->cap  = ncap;
        return 1;
    }
}

static void sb_append_n(str_buf *sb, const char *s, size_t n)
{
    if (!sb_reserve(sb, n)) {
        return;
    }
    if (n > 0u) {
        memcpy(sb->data + sb->len, s, n);
        sb->len += n;
    }
    sb->data[sb->len] = '\0';
}

static void sb_append(str_buf *sb, const char *s)
{
    if (s != NULL) {
        sb_append_n(sb, s, strlen(s));
    }
}

static void sb_append_u32(str_buf *sb, uint32_t v)
{
    char tmp[16];
    int n = snprintf(tmp, sizeof(tmp), "%u", (unsigned)v);
    if (n > 0) {
        sb_append_n(sb, tmp, (size_t)n);
    }
}

static void sb_append_json_str(str_buf *sb, const char *s)
{
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    sb_append_n(sb, "\"", 1u);
    while (*p != '\0') {
        unsigned char c = *p++;
        switch (c) {
        case '"':  sb_append_n(sb, "\\\"", 2u); break;
        case '\\': sb_append_n(sb, "\\\\", 2u); break;
        case '\r': sb_append_n(sb, "\\r", 2u);  break;
        case '\n': sb_append_n(sb, "\\n", 2u);  break;
        case '\t': sb_append_n(sb, "\\t", 2u);  break;
        case '\b': sb_append_n(sb, "\\b", 2u);  break;
        case '\f': sb_append_n(sb, "\\f", 2u);  break;
        default:
            if (c < 0x20u) {
                char esc[8];
                (void)snprintf(esc, sizeof(esc), "\\u%04x", (unsigned)c);
                sb_append_n(sb, esc, 6u);
            } else {
                char ch = (char)c;
                sb_append_n(sb, &ch, 1u);
            }
            break;
        }
    }
    sb_append_n(sb, "\"", 1u);
}

/* Locate a JSON object field value pointer by exact key name (top-level or flat). */
static const char *json_find_value(const char *json, const char *key)
{
    const char *p = json;
    size_t key_len = strlen(key);
    int depth = 0;

    if (json == NULL || key == NULL) {
        return NULL;
    }

    while (*p != '\0') {
        if (*p == '{' || *p == '[') {
            depth++;
            p++;
            continue;
        }
        if (*p == '}' || *p == ']') {
            if (depth > 0) {
                depth--;
            }
            p++;
            continue;
        }
        if (*p == '"') {
            const char *start = p + 1;
            const char *end = start;
            while (*end != '\0' && *end != '"') {
                if (*end == '\\' && end[1] != '\0') {
                    end += 2;
                } else {
                    end++;
                }
            }
            if (*end != '"') {
                return NULL;
            }
            p = end + 1;
            while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
                p++;
            }
            if (*p == ':') {
                p++;
                while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
                    p++;
                }
                if (depth == 1 && (size_t)(end - start) == key_len &&
                    memcmp(start, key, key_len) == 0) {
                    return p;
                }
            }
            continue;
        }
        p++;
    }
    return NULL;
}

static int json_parse_string_at(const char *p, char *out_buf, size_t out_cap, const char **out_end)
{
    size_t w = 0u;
    if (p == NULL || *p != '"' || out_buf == NULL || out_cap == 0u) {
        return 0;
    }
    p++;
    while (*p != '\0' && *p != '"') {
        char ch;
        if (*p == '\\') {
            p++;
            if (*p == '\0') {
                return 0;
            }
            switch (*p) {
            case '"':  ch = '"';  p++; break;
            case '\\': ch = '\\'; p++; break;
            case '/':  ch = '/';  p++; break;
            case 'r':  ch = '\r'; p++; break;
            case 'n':  ch = '\n'; p++; break;
            case 't':  ch = '\t'; p++; break;
            case 'b':  ch = '\b'; p++; break;
            case 'f':  ch = '\f'; p++; break;
            case 'u': {
                unsigned code = 0u;
                int i;
                p++;
                for (i = 0; i < 4; i++) {
                    char hc = p[i];
                    unsigned nib = 0u;
                    if (hc >= '0' && hc <= '9') nib = (unsigned)(hc - '0');
                    else if (hc >= 'a' && hc <= 'f') nib = 10u + (unsigned)(hc - 'a');
                    else if (hc >= 'A' && hc <= 'F') nib = 10u + (unsigned)(hc - 'A');
                    else return 0;
                    code = (code << 4u) | nib;
                }
                p += 4;
                ch = (code < 0x80u) ? (char)code : '?';
                break;
            }
            default:
                ch = *p++;
                break;
            }
        } else {
            ch = *p++;
        }
        if (w + 1u < out_cap) {
            out_buf[w++] = ch;
        }
    }
    if (*p != '"') {
        return 0;
    }
    out_buf[w] = '\0';
    if (out_end != NULL) {
        *out_end = p + 1;
    }
    return 1;
}

static int json_get_string(const char *json, const char *key, char *out_buf, size_t out_cap)
{
    const char *v = json_find_value(json, key);
    if (v == NULL) {
        return 0;
    }
    return json_parse_string_at(v, out_buf, out_cap, NULL);
}

static int json_get_u32(const char *json, const char *key, uint32_t *out_val)
{
    const char *v = json_find_value(json, key);
    unsigned long ul;
    char *endp = NULL;
    if (v == NULL || (!isdigit((unsigned char)*v))) {
        return 0;
    }
    ul = strtoul(v, &endp, 10);
    if (endp == v) {
        return 0;
    }
    *out_val = (uint32_t)ul;
    return 1;
}

static uint32_t json_get_string_array(const char *json, const char *key,
                                      char out_arr[][OW_SIGNAL_MAX_CANDIDATE_LEN],
                                      uint32_t max_items)
{
    const char *p = json_find_value(json, key);
    uint32_t count = 0u;
    if (p == NULL || *p != '[') {
        return 0u;
    }
    p++;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ',') {
            p++;
        }
        if (*p == ']') {
            break;
        }
        if (*p == '"' && count < max_items) {
            const char *next_p = NULL;
            if (!json_parse_string_at(p, out_arr[count], OW_SIGNAL_MAX_CANDIDATE_LEN, &next_p)) {
                break;
            }
            count++;
            p = next_p;
        } else {
            break;
        }
    }
    return count;
}

/* ---------------------------------------------------------------------------
 * Session JSON Encoding / Decoding
 * --------------------------------------------------------------------------- */

static void encode_session_json(str_buf *sb, const ow_net_session_desc *s,
                                uint16_t http_port, uint16_t lan_port)
{
    char guid_str[OW_NET_GUID_STR_CAP];
    if (ow_net_guid_format(&s->app_guid, guid_str, sizeof(guid_str)) != OW_NET_OK) {
        copy_cstr(guid_str, sizeof(guid_str), OW_OUTWARS_APP_GUID_STR);
    }
    sb_append(sb, "{\"guid\":");
    sb_append_json_str(sb, guid_str);
    sb_append(sb, ",\"name\":");
    sb_append_json_str(sb, s->name);
    sb_append(sb, ",\"mission\":");
    sb_append_json_str(sb, s->mission);
    sb_append(sb, ",\"cur_players\":");
    sb_append_u32(sb, s->cur_players);
    sb_append(sb, ",\"max_players\":");
    sb_append_u32(sb, s->max_players);
    sb_append(sb, ",\"flags\":");
    sb_append_u32(sb, s->flags);
    sb_append(sb, ",\"signal_port\":");
    sb_append_u32(sb, (uint32_t)(http_port ? http_port : s->signal_port));
    sb_append(sb, ",\"lan_port\":");
    sb_append_u32(sb, (uint32_t)(lan_port ? lan_port : s->lan_port));
    sb_append(sb, "}");
}

static int decode_session_json(const char *json, ow_net_session_desc *out_s)
{
    char guid_str[OW_NET_GUID_STR_CAP];
    uint32_t v = 0u;
    ow_net_guid g;
    ow_net_guid expected = ow_net_guid_outwars();

    if (json == NULL || out_s == NULL) {
        return OW_NET_ERR_INVALID;
    }
    if (!json_get_string(json, "guid", guid_str, sizeof(guid_str))) {
        return OW_NET_ERR_INVALID;
    }
    if (ow_net_guid_parse(guid_str, &g) != OW_NET_OK || !ow_net_guid_equal(&g, &expected)) {
        return OW_NET_ERR_INVALID;
    }

    ow_net_session_desc_defaults(out_s);
    out_s->app_guid = g;
    (void)json_get_string(json, "name", out_s->name, sizeof(out_s->name));
    (void)json_get_string(json, "mission", out_s->mission, sizeof(out_s->mission));
    if (json_get_u32(json, "cur_players", &v)) out_s->cur_players = v;
    if (json_get_u32(json, "max_players", &v)) out_s->max_players = v;
    if (json_get_u32(json, "flags", &v))       out_s->flags = v;
    if (json_get_u32(json, "signal_port", &v)) out_s->signal_port = (uint16_t)v;
    if (json_get_u32(json, "lan_port", &v))    out_s->lan_port = (uint16_t)v;
    return OW_NET_OK;
}

/* ---------------------------------------------------------------------------
 * Embedded Non-Blocking Server State
 * --------------------------------------------------------------------------- */

typedef enum http_conn_state {
    HTTP_CONN_FREE = 0,
    HTTP_CONN_READING,
    HTTP_CONN_WRITING
} http_conn_state;

typedef struct http_conn {
    http_conn_state state;
    ow_sock_t       fd;
    uint64_t        last_active_ms;
    char           *req_buf;
    size_t          req_len;
    size_t          req_cap;
    size_t          header_end;
    size_t          content_len;
    int             headers_parsed;
    uint8_t        *resp_buf;
    size_t          resp_len;
    size_t          resp_sent;
} http_conn;

struct ow_lan_signal_server {
    ow_sock_t                tcp_fd;
    ow_sock_t                udp_fd;
    uint16_t                 http_port;
    uint16_t                 lan_port;
    char                     serve_missions_dir[512];
    ow_lan_signal_offer_cb   on_offer;
    void                    *offer_ctx;
    ow_lan_signal_mission_cb on_mission;
    void                    *mission_ctx;

    ow_mutex_t               lock;
    ow_net_session_desc      session;
    http_conn                conns[OW_HTTP_MAX_CONNS];

    /* Optional background pump thread */
    int                      bg_running;
    volatile int             bg_stop;
#if defined(_WIN32)
    HANDLE                   bg_thread;
#else
    pthread_t                bg_thread;
#endif
};

static void http_conn_reset(http_conn *c)
{
    if (c->fd != OW_INVALID_SOCK) {
        ow_sock_close(c->fd);
        c->fd = OW_INVALID_SOCK;
    }
    free(c->req_buf);
    free(c->resp_buf);
    memset(c, 0, sizeof(*c));
    c->fd = OW_INVALID_SOCK;
}

static void http_conn_set_response(http_conn *c, int status_code, const char *status_text,
                                   const char *content_type, const void *body, size_t body_len)
{
    char hdr[512];
    int hdr_len = snprintf(hdr, sizeof(hdr),
                           "HTTP/1.1 %d %s\r\n"
                           "Content-Type: %s\r\n"
                           "Content-Length: %lu\r\n"
                           "Connection: close\r\n"
                           "\r\n",
                           status_code, status_text, content_type, (unsigned long)body_len);
    if (hdr_len <= 0) {
        http_conn_reset(c);
        return;
    }
    free(c->resp_buf);
    c->resp_len  = (size_t)hdr_len + body_len;
    c->resp_sent = 0u;
    c->resp_buf  = (uint8_t *)malloc(c->resp_len);
    if (c->resp_buf == NULL) {
        http_conn_reset(c);
        return;
    }
    memcpy(c->resp_buf, hdr, (size_t)hdr_len);
    if (body_len > 0u && body != NULL) {
        memcpy(c->resp_buf + hdr_len, body, body_len);
    }
    c->state = HTTP_CONN_WRITING;
}

/* Returns:
 *   1  = valid Content-Length header parsed into *out_len
 *   0  = no Content-Length header present (*out_len = 0)
 *  -1  = malformed / negative / non-digit / conflicting duplicate Content-Length
 *  -2  = Content-Length overflows OW_HTTP_REQ_MAX_BYTES */
static int parse_content_length(const char *headers, size_t hdr_len, size_t *out_len)
{
    const char *p = headers;
    const char *end = headers + hdr_len;
    int seen = 0;
    size_t seen_val = 0u;
    *out_len = 0u;

    while (p < end) {
        const char *line_end = strstr(p, "\r\n");
        size_t line_len;
        if (line_end == NULL || line_end > end) {
            break;
        }
        line_len = (size_t)(line_end - p);
        if (line_len >= 15u) {
            static const char k_cl[] = "content-length:";
            size_t i;
            int match = 1;
            for (i = 0u; i < 15u; i++) {
                char ch = p[i];
                if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + 32);
                if (ch != k_cl[i]) {
                    match = 0;
                    break;
                }
            }
            if (match) {
                const char *vp = p + 15u;
                size_t val = 0u;
                int has_digit = 0;
                int too_large = 0;

                while (vp < line_end && (*vp == ' ' || *vp == '\t')) {
                    vp++;
                }
                while (vp < line_end && *vp >= '0' && *vp <= '9') {
                    size_t digit = (size_t)(*vp - '0');
                    has_digit = 1;
                    if (!too_large) {
                        if (val > ((size_t)OW_HTTP_REQ_MAX_BYTES - digit) / 10u) {
                            too_large = 1;
                        } else {
                            val = val * 10u + digit;
                        }
                    }
                    vp++;
                }
                while (vp < line_end && (*vp == ' ' || *vp == '\t')) {
                    vp++;
                }
                if (!has_digit || vp != line_end) {
                    return -1;
                }
                if (too_large) {
                    return -2;
                }
                if (seen && val != seen_val) {
                    return -1;
                }
                seen = 1;
                seen_val = val;
            }
        }
        p = line_end + 2;
    }
    if (seen) {
        *out_len = seen_val;
        return 1;
    }
    return 0;
}

static void handle_http_request(ow_lan_signal_server *srv, http_conn *c)
{
    char method[16];
    char path[256];
    const char *line_end;
    const char *sp1;
    const char *sp2;
    const char *body = c->req_buf + c->header_end;

    line_end = strstr(c->req_buf, "\r\n");
    if (line_end == NULL) {
        http_conn_set_response(c, 400, "Bad Request", "application/json", "{\"error\":\"bad request\"}", 23u);
        return;
    }
    sp1 = memchr(c->req_buf, ' ', (size_t)(line_end - c->req_buf));
    if (sp1 == NULL) {
        http_conn_set_response(c, 400, "Bad Request", "application/json", "{\"error\":\"bad request\"}", 23u);
        return;
    }
    sp2 = memchr(sp1 + 1, ' ', (size_t)(line_end - (sp1 + 1)));
    if (sp2 == NULL) {
        http_conn_set_response(c, 400, "Bad Request", "application/json", "{\"error\":\"bad request\"}", 23u);
        return;
    }
    {
        size_t mlen = (size_t)(sp1 - c->req_buf);
        size_t plen = (size_t)(sp2 - (sp1 + 1));
        if (mlen >= sizeof(method) || plen >= sizeof(path)) {
            http_conn_set_response(c, 400, "Bad Request", "application/json", "{\"error\":\"too long\"}", 20u);
            return;
        }
        memcpy(method, c->req_buf, mlen);
        method[mlen] = '\0';
        memcpy(path, sp1 + 1, plen);
        path[plen] = '\0';
    }

    if (strcmp(method, "GET") == 0 && strcmp(path, "/info") == 0) {
        ow_net_session_desc snap;
        str_buf sb = { NULL, 0u, 0u, 0 };
        ow_mutex_lock(&srv->lock);
        snap = srv->session;
        ow_mutex_unlock(&srv->lock);
        encode_session_json(&sb, &snap, srv->http_port, srv->lan_port);
        if (sb.oom || sb.data == NULL) {
            http_conn_set_response(c, 500, "Internal Server Error", "application/json", "{\"error\":\"oom\"}", 15u);
        } else {
            http_conn_set_response(c, 200, "OK", "application/json", sb.data, sb.len);
        }
        sb_free(&sb);
        return;
    }

    if (strcmp(method, "POST") == 0 && strcmp(path, "/offer") == 0) {
        ow_signal_offer_req *req;
        ow_signal_offer_resp *resp;
        int rc;

        if (srv->on_offer == NULL) {
            http_conn_set_response(c, 503, "Service Unavailable", "application/json", "{\"error\":\"no handler\"}", 22u);
            return;
        }
        req  = (ow_signal_offer_req *)calloc(1u, sizeof(*req));
        resp = (ow_signal_offer_resp *)calloc(1u, sizeof(*resp));
        if (req == NULL || resp == NULL) {
            free(req);
            free(resp);
            http_conn_set_response(c, 500, "Internal Server Error", "application/json", "{\"error\":\"oom\"}", 15u);
            return;
        }
        (void)json_get_string(body, "guid", req->guid, sizeof(req->guid));
        (void)json_get_string(body, "callsign", req->callsign, sizeof(req->callsign));
        (void)json_get_string(body, "password", req->password, sizeof(req->password));
        (void)json_get_string(body, "sdp", req->sdp, sizeof(req->sdp));
        req->candidate_count = json_get_string_array(body, "candidates",
                                                     req->candidates,
                                                     OW_SIGNAL_MAX_CANDIDATES);

        rc = srv->on_offer(srv->offer_ctx, req, resp);
        if (rc == OW_NET_OK) {
            str_buf sb = { NULL, 0u, 0u, 0 };
            uint32_t i;
            char guid_str[OW_NET_GUID_STR_CAP];
            if (ow_net_guid_format(&resp->session.app_guid, guid_str, sizeof(guid_str)) != OW_NET_OK) {
                copy_cstr(guid_str, sizeof(guid_str), OW_OUTWARS_APP_GUID_STR);
            }
            sb_append(&sb, "{\"peer_id\":");
            sb_append_u32(&sb, resp->peer_id);
            sb_append(&sb, ",\"host_peer_id\":");
            sb_append_u32(&sb, resp->host_peer_id ? resp->host_peer_id : OW_NET_PEER_HOST);
            sb_append(&sb, ",\"guid\":");
            sb_append_json_str(&sb, guid_str);
            sb_append(&sb, ",\"name\":");
            sb_append_json_str(&sb, resp->session.name);
            sb_append(&sb, ",\"mission\":");
            sb_append_json_str(&sb, resp->session.mission);
            sb_append(&sb, ",\"cur_players\":");
            sb_append_u32(&sb, resp->session.cur_players);
            sb_append(&sb, ",\"max_players\":");
            sb_append_u32(&sb, resp->session.max_players);
            sb_append(&sb, ",\"flags\":");
            sb_append_u32(&sb, resp->session.flags);
            sb_append(&sb, ",\"sdp\":");
            sb_append_json_str(&sb, resp->sdp);
            sb_append(&sb, ",\"candidates\":[");
            for (i = 0u; i < resp->candidate_count && i < OW_SIGNAL_MAX_CANDIDATES; i++) {
                if (i > 0u) sb_append_n(&sb, ",", 1u);
                sb_append_json_str(&sb, resp->candidates[i]);
            }
            sb_append(&sb, "]}");
            if (sb.oom || sb.data == NULL) {
                http_conn_set_response(c, 500, "Internal Server Error", "application/json", "{\"error\":\"oom\"}", 15u);
            } else {
                http_conn_set_response(c, 200, "OK", "application/json", sb.data, sb.len);
            }
            sb_free(&sb);
        } else if (rc == OW_NET_ERR_AUTH) {
            http_conn_set_response(c, 403, "Forbidden", "application/json", "{\"error\":\"auth\"}", 16u);
        } else if (rc == OW_NET_ERR_FULL) {
            http_conn_set_response(c, 503, "Service Unavailable", "application/json", "{\"error\":\"full\"}", 16u);
        } else {
            http_conn_set_response(c, 400, "Bad Request", "application/json", "{\"error\":\"offer rejected\"}", 26u);
        }
        free(req);
        free(resp);
        return;
    }

    if (strcmp(method, "GET") == 0 && strncmp(path, "/mission/", 9u) == 0) {
        const char *name = path + 9;
        uint8_t *data = NULL;
        size_t len = 0u;

        /* Allow optional test/custom callback first (still rejecting traversal if disk fallback). */
        if (srv->on_mission != NULL) {
            int cb_rc = srv->on_mission(srv->mission_ctx, name, &data, &len);
            if (cb_rc == OW_NET_OK && data != NULL) {
                http_conn_set_response(c, 200, "OK", "application/octet-stream", data, len);
                free(data);
                return;
            }
            free(data);
            data = NULL;
            if (cb_rc == OW_NET_ERR_SECURITY) {
                http_conn_set_response(c, 403, "Forbidden", "application/json", "{\"error\":\"forbidden\"}", 21u);
                return;
            }
        }

        if (ow_net_http_validate_mis_name(name) != OW_NET_OK) {
            http_conn_set_response(c, 403, "Forbidden", "application/json", "{\"error\":\"invalid mission name\"}", 32u);
            return;
        }
        if (srv->serve_missions_dir[0] == '\0') {
            http_conn_set_response(c, 404, "Not Found", "application/json", "{\"error\":\"no missions dir\"}", 27u);
            return;
        }
        {
            char full[768];
            FILE *fp;
            long fsz;
            int n = snprintf(full, sizeof(full), "%s/%s", srv->serve_missions_dir, name);
            if (n < 0 || (size_t)n >= sizeof(full)) {
                http_conn_set_response(c, 400, "Bad Request", "application/json", "{\"error\":\"path too long\"}", 25u);
                return;
            }
            fp = fopen(full, "rb");
            if (fp == NULL) {
                http_conn_set_response(c, 404, "Not Found", "application/json", "{\"error\":\"not found\"}", 21u);
                return;
            }
            if (fseek(fp, 0, SEEK_END) != 0 || (fsz = ftell(fp)) < 0 || fseek(fp, 0, SEEK_SET) != 0) {
                fclose(fp);
                http_conn_set_response(c, 500, "Internal Server Error", "application/json", "{\"error\":\"io\"}", 14u);
                return;
            }
            if ((size_t)fsz > OW_NET_MAX_MIS_BYTES) {
                fclose(fp);
                http_conn_set_response(c, 403, "Forbidden", "application/json", "{\"error\":\"oversized\"}", 21u);
                return;
            }
            data = (uint8_t *)malloc((size_t)fsz > 0u ? (size_t)fsz : 1u);
            if (data == NULL) {
                fclose(fp);
                http_conn_set_response(c, 500, "Internal Server Error", "application/json", "{\"error\":\"oom\"}", 15u);
                return;
            }
            len = fread(data, 1u, (size_t)fsz, fp);
            fclose(fp);
            if (len != (size_t)fsz) {
                free(data);
                http_conn_set_response(c, 500, "Internal Server Error", "application/json", "{\"error\":\"read\"}", 16u);
                return;
            }
            http_conn_set_response(c, 200, "OK", "application/octet-stream", data, len);
            free(data);
            return;
        }
    }

    http_conn_set_response(c, 404, "Not Found", "application/json", "{\"error\":\"not found\"}", 21u);
}

static void server_handle_udp(ow_lan_signal_server *srv)
{
    uint8_t buf[1500];
    struct sockaddr_in from;
    socklen_t from_len = (socklen_t)sizeof(from);
    int n;

    for (;;) {
        from_len = (socklen_t)sizeof(from);
        n = (int)recvfrom(srv->udp_fd, (char *)buf, (int)(sizeof(buf) - 1u), 0,
                          (struct sockaddr *)&from, &from_len);
        if (n <= 0) {
            break;
        }
        buf[n] = '\0';
        if ((size_t)n < OW_LAN_MAGIC_LEN + 2u) {
            continue;
        }
        if (memcmp(buf, OW_LAN_MAGIC, OW_LAN_MAGIC_LEN) != 0) {
            continue;
        }
        if (buf[OW_LAN_MAGIC_LEN] == OW_LAN_PKT_PROBE) {
            const char *json = (const char *)(buf + OW_LAN_MAGIC_LEN + 2u);
            char guid_str[OW_NET_GUID_STR_CAP];
            ow_net_guid g;
            ow_net_guid expected = ow_net_guid_outwars();
            if (json_get_string(json, "guid", guid_str, sizeof(guid_str)) &&
                ow_net_guid_parse(guid_str, &g) == OW_NET_OK &&
                ow_net_guid_equal(&g, &expected)) {
                ow_net_session_desc snap;
                str_buf sb = { NULL, 0u, 0u, 0 };
                ow_mutex_lock(&srv->lock);
                snap = srv->session;
                ow_mutex_unlock(&srv->lock);

                sb_append_n(&sb, OW_LAN_MAGIC, OW_LAN_MAGIC_LEN);
                {
                    char hdr2[2];
                    hdr2[0] = (char)OW_LAN_PKT_ANNOUNCE;
                    hdr2[1] = 0;
                    sb_append_n(&sb, hdr2, 2u);
                }
                encode_session_json(&sb, &snap, srv->http_port, srv->lan_port);
                if (!sb.oom && sb.data != NULL) {
                    (void)sendto(srv->udp_fd, sb.data, (int)sb.len, 0,
                                 (const struct sockaddr *)&from, from_len);
                }
                sb_free(&sb);
            }
        }
    }
}

static void server_accept_tcp(ow_lan_signal_server *srv, uint64_t now_ms)
{
    for (;;) {
        struct sockaddr_in cli;
        socklen_t cli_len = (socklen_t)sizeof(cli);
        ow_sock_t cfd = accept(srv->tcp_fd, (struct sockaddr *)&cli, &cli_len);
        uint32_t i;
        int placed = 0;

        if (cfd == OW_INVALID_SOCK) {
            break;
        }
        if (sock_set_nonblocking(cfd) != OW_NET_OK) {
            ow_sock_close(cfd);
            continue;
        }
        for (i = 0u; i < OW_HTTP_MAX_CONNS; i++) {
            if (srv->conns[i].state == HTTP_CONN_FREE) {
                http_conn *c = &srv->conns[i];
                memset(c, 0, sizeof(*c));
                c->state          = HTTP_CONN_READING;
                c->fd             = cfd;
                c->last_active_ms = now_ms;
                placed = 1;
                break;
            }
        }
        if (!placed) {
            ow_sock_close(cfd);
        }
    }
}

static void server_step_conn(ow_lan_signal_server *srv, http_conn *c, uint64_t now_ms)
{
    if (c->state == HTTP_CONN_READING) {
        char tmp[4096];
        for (;;) {
            int n = (int)recv(c->fd, tmp, (int)sizeof(tmp), 0);
            if (n > 0) {
                c->last_active_ms = now_ms;
                if ((size_t)n > OW_HTTP_REQ_MAX_BYTES ||
                    c->req_len > OW_HTTP_REQ_MAX_BYTES - (size_t)n) {
                    http_conn_set_response(c, 413, "Payload Too Large", "application/json", "{\"error\":\"too large\"}", 21u);
                    return;
                }
                if (c->req_len + (size_t)n + 1u > c->req_cap) {
                    size_t ncap = (c->req_cap == 0u) ? 4096u : (c->req_cap * 2u);
                    char *next;
                    while (ncap < c->req_len + (size_t)n + 1u) {
                        ncap *= 2u;
                    }
                    next = (char *)realloc(c->req_buf, ncap);
                    if (next == NULL) {
                        http_conn_reset(c);
                        return;
                    }
                    c->req_buf = next;
                    c->req_cap = ncap;
                }
                memcpy(c->req_buf + c->req_len, tmp, (size_t)n);
                c->req_len += (size_t)n;
                c->req_buf[c->req_len] = '\0';

                if (!c->headers_parsed) {
                    const char *hend = strstr(c->req_buf, "\r\n\r\n");
                    if (hend != NULL) {
                        int cl_rc;
                        c->headers_parsed = 1;
                        c->header_end = (size_t)((hend + 4) - c->req_buf);
                        cl_rc = parse_content_length(c->req_buf, c->header_end, &c->content_len);
                        if (cl_rc == -1) {
                            http_conn_set_response(c, 400, "Bad Request", "application/json",
                                                   "{\"error\":\"invalid content-length\"}", 34u);
                            return;
                        }
                        if (cl_rc == -2 ||
                            c->content_len > OW_HTTP_REQ_MAX_BYTES ||
                            c->header_end > OW_HTTP_REQ_MAX_BYTES - c->content_len) {
                            http_conn_set_response(c, 413, "Payload Too Large", "application/json", "{\"error\":\"too large\"}", 21u);
                            return;
                        }
                    }
                }
                if (c->headers_parsed && c->req_len >= c->header_end + c->content_len) {
                    handle_http_request(srv, c);
                    break;
                }
            } else if (n == 0) {
                if (c->headers_parsed && c->req_len >= c->header_end + c->content_len) {
                    handle_http_request(srv, c);
                } else {
                    http_conn_reset(c);
                }
                return;
            } else {
                if (sock_would_block()) {
                    break;
                }
                http_conn_reset(c);
                return;
            }
        }
    }

    if (c->state == HTTP_CONN_WRITING) {
        while (c->resp_sent < c->resp_len) {
            int n = (int)send(c->fd, (const char *)(c->resp_buf + c->resp_sent),
                              (int)(c->resp_len - c->resp_sent), 0);
            if (n > 0) {
                c->last_active_ms = now_ms;
                c->resp_sent += (size_t)n;
            } else {
                if (sock_would_block()) {
                    return;
                }
                http_conn_reset(c);
                return;
            }
        }
        http_conn_reset(c);
    }
}

int ow_lan_signal_server_create(ow_lan_signal_server **out_srv,
                                const ow_lan_signal_server_cfg *cfg,
                                const ow_net_session_desc *initial_session)
{
    ow_lan_signal_server *srv;
    struct sockaddr_in addr;
    socklen_t alen;
    int opt = 1;

    if (out_srv == NULL) {
        return OW_NET_ERR_INVALID;
    }
    *out_srv = NULL;
    net_platform_init_once();

    srv = (ow_lan_signal_server *)calloc(1u, sizeof(*srv));
    if (srv == NULL) {
        return OW_NET_ERR_NOMEM;
    }
    srv->tcp_fd = OW_INVALID_SOCK;
    srv->udp_fd = OW_INVALID_SOCK;
    {
        uint32_t i;
        for (i = 0u; i < OW_HTTP_MAX_CONNS; i++) {
            srv->conns[i].fd = OW_INVALID_SOCK;
        }
    }
    ow_mutex_init(&srv->lock);

    ow_net_session_desc_defaults(&srv->session);
    if (initial_session != NULL) {
        srv->session = *initial_session;
        if (ow_net_guid_is_zero(&srv->session.app_guid)) {
            srv->session.app_guid = ow_net_guid_outwars();
        }
    }

    if (cfg != NULL) {
        if (cfg->serve_missions_dir != NULL) {
            copy_cstr(srv->serve_missions_dir, sizeof(srv->serve_missions_dir),
                      cfg->serve_missions_dir);
        }
        srv->on_offer    = cfg->on_offer;
        srv->offer_ctx   = cfg->offer_ctx;
        srv->on_mission  = cfg->on_mission;
        srv->mission_ctx = cfg->mission_ctx;
    }

    /* 1. Bind non-blocking TCP HTTP signaling socket. */
    srv->tcp_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (srv->tcp_fd == OW_INVALID_SOCK) {
        ow_lan_signal_server_destroy(srv);
        return OW_NET_ERR_IO;
    }
    (void)setsockopt(srv->tcp_fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));
    if (sock_set_nonblocking(srv->tcp_fd) != OW_NET_OK) {
        ow_lan_signal_server_destroy(srv);
        return OW_NET_ERR_IO;
    }
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(cfg ? cfg->http_port : 0u);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (cfg != NULL && cfg->bind_addr != NULL && cfg->bind_addr[0] != '\0') {
        if (inet_pton(AF_INET, cfg->bind_addr, &addr.sin_addr) != 1) {
            ow_lan_signal_server_destroy(srv);
            return OW_NET_ERR_INVALID;
        }
    }
    if (bind(srv->tcp_fd, (const struct sockaddr *)&addr, (socklen_t)sizeof(addr)) != 0 ||
        listen(srv->tcp_fd, 16) != 0) {
        ow_lan_signal_server_destroy(srv);
        return OW_NET_ERR_IO;
    }
    alen = (socklen_t)sizeof(addr);
    if (getsockname(srv->tcp_fd, (struct sockaddr *)&addr, &alen) == 0) {
        srv->http_port = ntohs(addr.sin_port);
        srv->session.signal_port = srv->http_port;
    }

    /* 2. Bind optional non-blocking UDP LAN discovery beacon socket. */
    if (cfg == NULL || !cfg->disable_lan_beacon) {
        uint16_t want_lan_port = OW_NET_DEFAULT_LAN_PORT;
        if (cfg != NULL) {
            if (cfg->ephemeral_lan_port) {
                want_lan_port = 0u;
            } else if (cfg->lan_port != 0u) {
                want_lan_port = cfg->lan_port;
            }
        }
        srv->udp_fd = socket(AF_INET, SOCK_DGRAM, 0);
        if (srv->udp_fd == OW_INVALID_SOCK) {
            ow_lan_signal_server_destroy(srv);
            return OW_NET_ERR_IO;
        }
        (void)setsockopt(srv->udp_fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));
        (void)setsockopt(srv->udp_fd, SOL_SOCKET, SO_BROADCAST, (const char *)&opt, sizeof(opt));
        if (sock_set_nonblocking(srv->udp_fd) != OW_NET_OK) {
            ow_lan_signal_server_destroy(srv);
            return OW_NET_ERR_IO;
        }
        memset(&addr, 0, sizeof(addr));
        addr.sin_family      = AF_INET;
        addr.sin_port        = htons(want_lan_port);
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        if (cfg != NULL && cfg->bind_addr != NULL && cfg->bind_addr[0] != '\0') {
            (void)inet_pton(AF_INET, cfg->bind_addr, &addr.sin_addr);
        }
        if (bind(srv->udp_fd, (const struct sockaddr *)&addr, (socklen_t)sizeof(addr)) != 0) {
            ow_lan_signal_server_destroy(srv);
            return OW_NET_ERR_IO;
        }
        alen = (socklen_t)sizeof(addr);
        if (getsockname(srv->udp_fd, (struct sockaddr *)&addr, &alen) == 0) {
            srv->lan_port = ntohs(addr.sin_port);
            srv->session.lan_port = srv->lan_port;
        }
    }

    *out_srv = srv;
    return OW_NET_OK;
}

void ow_lan_signal_server_destroy(ow_lan_signal_server *srv)
{
    uint32_t i;
    if (srv == NULL) {
        return;
    }
    ow_lan_signal_server_stop_bg(srv);
    for (i = 0u; i < OW_HTTP_MAX_CONNS; i++) {
        http_conn_reset(&srv->conns[i]);
    }
    if (srv->tcp_fd != OW_INVALID_SOCK) {
        ow_sock_close(srv->tcp_fd);
        srv->tcp_fd = OW_INVALID_SOCK;
    }
    if (srv->udp_fd != OW_INVALID_SOCK) {
        ow_sock_close(srv->udp_fd);
        srv->udp_fd = OW_INVALID_SOCK;
    }
    ow_mutex_destroy(&srv->lock);
    free(srv);
}

void ow_lan_signal_server_set_session(ow_lan_signal_server *srv,
                                      const ow_net_session_desc *session)
{
    if (srv == NULL || session == NULL) {
        return;
    }
    ow_mutex_lock(&srv->lock);
    srv->session = *session;
    if (srv->http_port != 0u) {
        srv->session.signal_port = srv->http_port;
    }
    if (srv->lan_port != 0u) {
        srv->session.lan_port = srv->lan_port;
    }
    ow_mutex_unlock(&srv->lock);
}

uint16_t ow_lan_signal_server_http_port(const ow_lan_signal_server *srv)
{
    return (srv != NULL) ? srv->http_port : 0u;
}

uint16_t ow_lan_signal_server_lan_port(const ow_lan_signal_server *srv)
{
    return (srv != NULL) ? srv->lan_port : 0u;
}

int ow_lan_signal_server_poll(ow_lan_signal_server *srv, uint32_t wait_ms)
{
    uint64_t now_ms;
    uint32_t i;

    if (srv == NULL) {
        return OW_NET_ERR_INVALID;
    }

#if defined(_WIN32)
    {
        fd_set rfds, wfds;
        struct timeval tv;
        FD_ZERO(&rfds);
        FD_ZERO(&wfds);
        if (srv->tcp_fd != OW_INVALID_SOCK) FD_SET(srv->tcp_fd, &rfds);
        if (srv->udp_fd != OW_INVALID_SOCK) FD_SET(srv->udp_fd, &rfds);
        for (i = 0u; i < OW_HTTP_MAX_CONNS; i++) {
            if (srv->conns[i].state == HTTP_CONN_READING) FD_SET(srv->conns[i].fd, &rfds);
            else if (srv->conns[i].state == HTTP_CONN_WRITING) FD_SET(srv->conns[i].fd, &wfds);
        }
        tv.tv_sec  = (long)(wait_ms / 1000u);
        tv.tv_usec = (long)((wait_ms % 1000u) * 1000u);
        (void)select(0, &rfds, &wfds, NULL, &tv);
    }
#else
    {
        struct pollfd pfds[2u + OW_HTTP_MAX_CONNS];
        nfds_t nfds = 0u;
        if (srv->tcp_fd != OW_INVALID_SOCK) {
            pfds[nfds].fd      = srv->tcp_fd;
            pfds[nfds].events  = POLLIN;
            pfds[nfds].revents = 0;
            nfds++;
        }
        if (srv->udp_fd != OW_INVALID_SOCK) {
            pfds[nfds].fd      = srv->udp_fd;
            pfds[nfds].events  = POLLIN;
            pfds[nfds].revents = 0;
            nfds++;
        }
        for (i = 0u; i < OW_HTTP_MAX_CONNS; i++) {
            if (srv->conns[i].state == HTTP_CONN_READING) {
                pfds[nfds].fd      = srv->conns[i].fd;
                pfds[nfds].events  = POLLIN;
                pfds[nfds].revents = 0;
                nfds++;
            } else if (srv->conns[i].state == HTTP_CONN_WRITING) {
                pfds[nfds].fd      = srv->conns[i].fd;
                pfds[nfds].events  = POLLOUT;
                pfds[nfds].revents = 0;
                nfds++;
            }
        }
        if (nfds > 0u) {
            (void)poll(pfds, nfds, (int)wait_ms);
        }
    }
#endif

    now_ms = monotonic_ms();
    if (srv->udp_fd != OW_INVALID_SOCK) {
        server_handle_udp(srv);
    }
    if (srv->tcp_fd != OW_INVALID_SOCK) {
        server_accept_tcp(srv, now_ms);
    }
    for (i = 0u; i < OW_HTTP_MAX_CONNS; i++) {
        if (srv->conns[i].state != HTTP_CONN_FREE) {
            server_step_conn(srv, &srv->conns[i], now_ms);
            if (srv->conns[i].state != HTTP_CONN_FREE &&
                now_ms > srv->conns[i].last_active_ms &&
                (now_ms - srv->conns[i].last_active_ms) > OW_HTTP_CONN_TIMEOUT_MS) {
                http_conn_reset(&srv->conns[i]);
            }
        }
    }
    return OW_NET_OK;
}

#if defined(_WIN32)
static unsigned __stdcall server_bg_main(void *arg)
{
    ow_lan_signal_server *srv = (ow_lan_signal_server *)arg;
    while (!srv->bg_stop) {
        (void)ow_lan_signal_server_poll(srv, 10u);
    }
    return 0u;
}
#else
static void *server_bg_main(void *arg)
{
    ow_lan_signal_server *srv = (ow_lan_signal_server *)arg;
    while (!srv->bg_stop) {
        (void)ow_lan_signal_server_poll(srv, 10u);
    }
    return NULL;
}
#endif

int ow_lan_signal_server_start_bg(ow_lan_signal_server *srv)
{
    if (srv == NULL) {
        return OW_NET_ERR_INVALID;
    }
    if (srv->bg_running) {
        return OW_NET_OK;
    }
    srv->bg_stop = 0;
#if defined(_WIN32)
    {
        uintptr_t th = _beginthreadex(NULL, 0u, server_bg_main, srv, 0u, NULL);
        if (th == 0u) {
            return OW_NET_ERR_IO;
        }
        srv->bg_thread  = (HANDLE)th;
        srv->bg_running = 1;
    }
#else
    if (pthread_create(&srv->bg_thread, NULL, server_bg_main, srv) != 0) {
        return OW_NET_ERR_IO;
    }
    srv->bg_running = 1;
#endif
    return OW_NET_OK;
}

void ow_lan_signal_server_stop_bg(ow_lan_signal_server *srv)
{
    if (srv == NULL || !srv->bg_running) {
        return;
    }
    srv->bg_stop = 1;
#if defined(_WIN32)
    (void)WaitForSingleObject(srv->bg_thread, INFINITE);
    CloseHandle(srv->bg_thread);
    srv->bg_thread = NULL;
#else
    (void)pthread_join(srv->bg_thread, NULL);
#endif
    srv->bg_running = 0;
}

/* ---------------------------------------------------------------------------
 * UDP LAN Discovery Client
 * --------------------------------------------------------------------------- */

int ow_lan_signal_discover(uint16_t lan_port,
                           const char *target_host,
                           uint32_t timeout_ms,
                           ow_net_session_desc *out_list,
                           uint32_t max_items,
                           uint32_t *out_count)
{
    ow_sock_t fd;
    int opt = 1;
    char probe_pkt[128];
    int probe_len;
    uint64_t start_ms;
    uint64_t deadline_ms;
    uint64_t first_reply_ms = 0u;
    uint32_t found = 0u;

    if (out_count == NULL) {
        return OW_NET_ERR_INVALID;
    }
    *out_count = 0u;
    net_platform_init_once();

    if (lan_port == 0u) {
        lan_port = OW_NET_DEFAULT_LAN_PORT;
    }
    if (timeout_ms == 0u) {
        timeout_ms = 500u;
    }

    fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd == OW_INVALID_SOCK) {
        return OW_NET_ERR_IO;
    }
    (void)setsockopt(fd, SOL_SOCKET, SO_BROADCAST, (const char *)&opt, sizeof(opt));
    if (sock_set_nonblocking(fd) != OW_NET_OK) {
        ow_sock_close(fd);
        return OW_NET_ERR_IO;
    }

    /* Write exact magic + binary type byte + NUL reserved byte before JSON */
    memcpy(probe_pkt, OW_LAN_MAGIC, OW_LAN_MAGIC_LEN);
    probe_pkt[OW_LAN_MAGIC_LEN]      = (char)OW_LAN_PKT_PROBE;
    probe_pkt[OW_LAN_MAGIC_LEN + 1u] = 0;
    probe_len = (int)(OW_LAN_MAGIC_LEN + 2u) +
                snprintf(probe_pkt + OW_LAN_MAGIC_LEN + 2u,
                         sizeof(probe_pkt) - (OW_LAN_MAGIC_LEN + 2u),
                         "{\"guid\":\"%s\"}", OW_OUTWARS_APP_GUID_STR);

    if (target_host != NULL && target_host[0] != '\0') {
        struct sockaddr_in dst;
        memset(&dst, 0, sizeof(dst));
        dst.sin_family = AF_INET;
        dst.sin_port   = htons(lan_port);
        if (inet_pton(AF_INET, target_host, &dst.sin_addr) == 1) {
            (void)sendto(fd, probe_pkt, probe_len, 0,
                         (const struct sockaddr *)&dst, (socklen_t)sizeof(dst));
        }
    } else {
        struct sockaddr_in dst;
        memset(&dst, 0, sizeof(dst));
        dst.sin_family      = AF_INET;
        dst.sin_port        = htons(lan_port);
        dst.sin_addr.s_addr = htonl(INADDR_BROADCAST);
        (void)sendto(fd, probe_pkt, probe_len, 0,
                     (const struct sockaddr *)&dst, (socklen_t)sizeof(dst));
        /* Also probe loopback so localhost sessions respond even when LAN broadcast is blocked. */
        dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        (void)sendto(fd, probe_pkt, probe_len, 0,
                     (const struct sockaddr *)&dst, (socklen_t)sizeof(dst));
    }

    start_ms    = monotonic_ms();
    deadline_ms = start_ms + (uint64_t)timeout_ms;

    for (;;) {
        uint64_t now = monotonic_ms();
        uint64_t rem;
        if (now >= deadline_ms) {
            break;
        }
        if (first_reply_ms != 0u && now >= first_reply_ms + 60u) {
            break;
        }
        rem = deadline_ms - now;
        if (rem > 25u) {
            rem = 25u;
        }

#if defined(_WIN32)
        {
            fd_set rfds;
            struct timeval tv;
            FD_ZERO(&rfds);
            FD_SET(fd, &rfds);
            tv.tv_sec  = (long)(rem / 1000u);
            tv.tv_usec = (long)((rem % 1000u) * 1000u);
            if (select(0, &rfds, NULL, NULL, &tv) <= 0) {
                continue;
            }
        }
#else
        {
            struct pollfd pfd;
            pfd.fd      = fd;
            pfd.events  = POLLIN;
            pfd.revents = 0;
            if (poll(&pfd, 1u, (int)rem) <= 0) {
                continue;
            }
        }
#endif

        for (;;) {
            uint8_t rbuf[1500];
            struct sockaddr_in from;
            socklen_t from_len = (socklen_t)sizeof(from);
            int n = (int)recvfrom(fd, (char *)rbuf, (int)(sizeof(rbuf) - 1u), 0,
                                  (struct sockaddr *)&from, &from_len);
            if (n <= 0) {
                break;
            }
            rbuf[n] = '\0';
            if ((size_t)n < OW_LAN_MAGIC_LEN + 2u ||
                memcmp(rbuf, OW_LAN_MAGIC, OW_LAN_MAGIC_LEN) != 0 ||
                rbuf[OW_LAN_MAGIC_LEN] != OW_LAN_PKT_ANNOUNCE) {
                continue;
            }
            {
                ow_net_session_desc item;
                char ip_str[64];
                uint32_t k;
                int dup = 0;
                if (decode_session_json((const char *)(rbuf + OW_LAN_MAGIC_LEN + 2u), &item) != OW_NET_OK) {
                    continue;
                }
                if (inet_ntop(AF_INET, &from.sin_addr, ip_str, sizeof(ip_str)) != NULL) {
                    copy_cstr(item.host_addr, sizeof(item.host_addr), ip_str);
                }
                for (k = 0u; k < found; k++) {
                    if (out_list != NULL &&
                        strcmp(out_list[k].host_addr, item.host_addr) == 0 &&
                        out_list[k].signal_port == item.signal_port) {
                        dup = 1;
                        break;
                    }
                }
                if (!dup) {
                    if (first_reply_ms == 0u) {
                        first_reply_ms = monotonic_ms();
                    }
                    if (out_list != NULL && found < max_items) {
                        out_list[found] = item;
                    }
                    found++;
                    if (found >= max_items && max_items > 0u) {
                        ow_sock_close(fd);
                        *out_count = found;
                        return OW_NET_OK;
                    }
                }
            }
        }
    }

    ow_sock_close(fd);
    *out_count = (max_items > 0u && found > max_items) ? max_items : found;
    return OW_NET_OK;
}

/* ---------------------------------------------------------------------------
 * Micro-HTTP JSON Client (for Embedded Host Server & Future Zone Lobby)
 * --------------------------------------------------------------------------- */

int ow_lan_signal_parse_endpoint(const char *endpoint,
                                 uint16_t default_port,
                                 char *out_host, size_t host_cap,
                                 uint16_t *out_port,
                                 char *out_base_path, size_t path_cap)
{
    const char *p = endpoint;
    const char *slash;
    const char *colon;
    const char *auth_end;
    const char *q;
    size_t host_len;

    if (endpoint == NULL || endpoint[0] == '\0' || out_host == NULL || out_port == NULL) {
        return OW_NET_ERR_INVALID;
    }
    for (q = p; *q != '\0'; q++) {
        unsigned char ch = (unsigned char)*q;
        if (ch <= 0x20u || ch == 0x7Fu) {
            return OW_NET_ERR_INVALID;
        }
    }
    if ((p[0] == 'h' || p[0] == 'H') &&
        (p[1] == 't' || p[1] == 'T') &&
        (p[2] == 't' || p[2] == 'T') &&
        (p[3] == 'p' || p[3] == 'P')) {
        if (p[4] == ':' && p[5] == '/' && p[6] == '/') {
            p += 7;
        } else if ((p[4] == 's' || p[4] == 'S') &&
                   p[5] == ':' && p[6] == '/' && p[7] == '/') {
            return OW_NET_ERR_UNSUPPORTED; /* plain micro-HTTP client is HTTP; HTTPS uses libcurl/WinHTTP */
        }
    }

    slash = strchr(p, '/');
    auth_end = (slash != NULL) ? slash : (p + strlen(p));
    for (q = p; q < auth_end; q++) {
        if (*q == '@' || *q == '\\' || *q == '?' || *q == '#') {
            return OW_NET_ERR_INVALID;
        }
    }
    if (out_base_path != NULL && path_cap > 0u) {
        if (slash != NULL) {
            size_t plen = strlen(slash);
            while (plen > 0u && slash[plen - 1u] == '/') {
                plen--;
            }
            if (plen >= path_cap) {
                plen = path_cap - 1u;
            }
            memcpy(out_base_path, slash, plen);
            out_base_path[plen] = '\0';
        } else {
            out_base_path[0] = '\0';
        }
    }

    colon = strchr(p, ':');
    if (colon != NULL && colon < auth_end) {
        const char *dp = colon + 1;
        unsigned long port_ul = 0ul;
        if (dp >= auth_end) {
            return OW_NET_ERR_INVALID;
        }
        while (dp < auth_end) {
            if (*dp < '0' || *dp > '9') {
                return OW_NET_ERR_INVALID;
            }
            port_ul = port_ul * 10ul + (unsigned long)(*dp - '0');
            if (port_ul > 65535ul) {
                return OW_NET_ERR_INVALID;
            }
            dp++;
        }
        if (port_ul == 0ul) {
            return OW_NET_ERR_INVALID;
        }
        *out_port = (uint16_t)port_ul;
        host_len = (size_t)(colon - p);
    } else {
        *out_port = default_port ? default_port : OW_NET_DEFAULT_SIGNAL_PORT;
        host_len = (size_t)(auth_end - p);
    }

    if (host_len == 0u || host_len >= host_cap) {
        return OW_NET_ERR_INVALID;
    }
    memcpy(out_host, p, host_len);
    out_host[host_len] = '\0';
    return OW_NET_OK;
}

static int tcp_wait_ready(ow_sock_t fd, int for_write, uint32_t timeout_ms)
{
#if defined(_WIN32)
    fd_set fds;
    struct timeval tv;
    FD_ZERO(&fds);
    FD_SET(fd, &fds);
    tv.tv_sec  = (long)(timeout_ms / 1000u);
    tv.tv_usec = (long)((timeout_ms % 1000u) * 1000u);
    return select(0, for_write ? NULL : &fds, for_write ? &fds : NULL, NULL, &tv) > 0;
#else
    struct pollfd pfd;
    pfd.fd      = fd;
    pfd.events  = for_write ? POLLOUT : POLLIN;
    pfd.revents = 0;
    return poll(&pfd, 1u, (int)timeout_ms) > 0;
#endif
}

static int http_client_exchange(const char *endpoint,
                                const char *method,
                                const char *rel_path,
                                const char *body,
                                size_t body_len,
                                uint32_t timeout_ms,
                                int *out_http_status,
                                str_buf *out_body)
{
    char host[128];
    char base_path[128];
    uint16_t port = 0u;
    char port_str[16];
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    ow_sock_t fd = OW_INVALID_SOCK;
    str_buf req = { NULL, 0u, 0u, 0 };
    str_buf raw = { NULL, 0u, 0u, 0 };
    uint64_t deadline;
    size_t sent = 0u;
    int rc = OW_NET_ERR_IO;

    net_platform_init_once();
    if (timeout_ms == 0u) {
        timeout_ms = 5000u;
    }
    if (out_http_status != NULL) {
        *out_http_status = 0;
    }

    rc = ow_lan_signal_parse_endpoint(endpoint, OW_NET_DEFAULT_SIGNAL_PORT,
                                      host, sizeof(host), &port,
                                      base_path, sizeof(base_path));
    if (rc != OW_NET_OK) {
        return rc;
    }

    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    (void)snprintf(port_str, sizeof(port_str), "%u", (unsigned)port);
    if (getaddrinfo(host, port_str, &hints, &res) != 0 || res == NULL) {
        return OW_NET_ERR_IO;
    }

    fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd == OW_INVALID_SOCK) {
        freeaddrinfo(res);
        return OW_NET_ERR_IO;
    }
    (void)sock_set_nonblocking(fd);
    deadline = monotonic_ms() + (uint64_t)timeout_ms;

    if (connect(fd, res->ai_addr, (socklen_t)res->ai_addrlen) != 0) {
        if (!sock_would_block()) {
            freeaddrinfo(res);
            ow_sock_close(fd);
            return OW_NET_ERR_IO;
        }
        {
            uint64_t now = monotonic_ms();
            uint32_t rem = (now < deadline) ? (uint32_t)(deadline - now) : 0u;
            int so_err = 0;
            socklen_t slen = (socklen_t)sizeof(so_err);
            if (!tcp_wait_ready(fd, 1, rem) ||
                getsockopt(fd, SOL_SOCKET, SO_ERROR, (char *)&so_err, &slen) != 0 ||
                so_err != 0) {
                freeaddrinfo(res);
                ow_sock_close(fd);
                return OW_NET_ERR_TIMEOUT;
            }
        }
    }
    freeaddrinfo(res);

    {
        char hdr[1024];
        int hlen = snprintf(hdr, sizeof(hdr),
                            "%s %s%s HTTP/1.1\r\n"
                            "Host: %s:%u\r\n"
                            "Content-Type: application/json\r\n"
                            "Content-Length: %lu\r\n"
                            "Connection: close\r\n"
                            "\r\n",
                            method, base_path, rel_path,
                            host, (unsigned)port, (unsigned long)body_len);
        if (hlen <= 0 || (size_t)hlen >= sizeof(hdr)) {
            ow_sock_close(fd);
            return OW_NET_ERR_INVALID;
        }
        sb_append_n(&req, hdr, (size_t)hlen);
        if (body_len > 0u && body != NULL) {
            sb_append_n(&req, body, body_len);
        }
        if (req.oom) {
            sb_free(&req);
            ow_sock_close(fd);
            return OW_NET_ERR_NOMEM;
        }
    }

    while (sent < req.len) {
        int n = (int)send(fd, req.data + sent, (int)(req.len - sent), 0);
        if (n > 0) {
            sent += (size_t)n;
        } else if (sock_would_block()) {
            uint64_t now = monotonic_ms();
            if (now >= deadline || !tcp_wait_ready(fd, 1, (uint32_t)(deadline - now))) {
                sb_free(&req);
                ow_sock_close(fd);
                return OW_NET_ERR_TIMEOUT;
            }
        } else {
            sb_free(&req);
            ow_sock_close(fd);
            return OW_NET_ERR_IO;
        }
    }
    sb_free(&req);

    for (;;) {
        char chunk[4096];
        int n = (int)recv(fd, chunk, (int)sizeof(chunk), 0);
        if (n > 0) {
            if (raw.len + (size_t)n > OW_HTTP_REQ_MAX_BYTES * 2u) {
                sb_free(&raw);
                ow_sock_close(fd);
                return OW_NET_ERR_SECURITY;
            }
            sb_append_n(&raw, chunk, (size_t)n);
            if (raw.oom) {
                sb_free(&raw);
                ow_sock_close(fd);
                return OW_NET_ERR_NOMEM;
            }
        } else if (n == 0) {
            break;
        } else if (sock_would_block()) {
            uint64_t now = monotonic_ms();
            if (now >= deadline || !tcp_wait_ready(fd, 0, (uint32_t)(deadline - now))) {
                sb_free(&raw);
                ow_sock_close(fd);
                return OW_NET_ERR_TIMEOUT;
            }
        } else {
            sb_free(&raw);
            ow_sock_close(fd);
            return OW_NET_ERR_IO;
        }
    }
    ow_sock_close(fd);

    if (raw.data == NULL) {
        return OW_NET_ERR_IO;
    }
    {
        const char *hend = strstr(raw.data, "\r\n\r\n");
        const char *sp = strchr(raw.data, ' ');
        int status = 0;
        if (hend == NULL || sp == NULL) {
            sb_free(&raw);
            return OW_NET_ERR_IO;
        }
        status = (int)strtol(sp + 1, NULL, 10);
        if (out_http_status != NULL) {
            *out_http_status = status;
        }
        {
            const char *bptr = hend + 4;
            size_t blen = raw.len - (size_t)(bptr - raw.data);
            sb_append_n(out_body, bptr, blen);
        }
        sb_free(&raw);
        if (out_body->oom) {
            return OW_NET_ERR_NOMEM;
        }
        if (status == 403) return OW_NET_ERR_AUTH;
        if (status == 503) return OW_NET_ERR_FULL;
        if (status == 404) return OW_NET_ERR_NOT_FOUND;
        if (status != 200) return OW_NET_ERR_IO;
        return OW_NET_OK;
    }
}

int ow_lan_signal_http_get_info(const char *endpoint,
                                uint32_t timeout_ms,
                                ow_net_session_desc *out_desc)
{
    str_buf body = { NULL, 0u, 0u, 0 };
    int status = 0;
    int rc;

    if (out_desc == NULL) {
        return OW_NET_ERR_INVALID;
    }
    rc = http_client_exchange(endpoint, "GET", "/info", NULL, 0u, timeout_ms, &status, &body);
    if (rc == OW_NET_OK && body.data != NULL) {
        rc = decode_session_json(body.data, out_desc);
        if (rc == OW_NET_OK) {
            char host[128];
            uint16_t port = 0u;
            if (ow_lan_signal_parse_endpoint(endpoint, OW_NET_DEFAULT_SIGNAL_PORT,
                                             host, sizeof(host), &port, NULL, 0u) == OW_NET_OK) {
                copy_cstr(out_desc->host_addr, sizeof(out_desc->host_addr), host);
                if (out_desc->signal_port == 0u) {
                    out_desc->signal_port = port;
                }
            }
        }
    }
    sb_free(&body);
    return rc;
}

int ow_lan_signal_http_post_offer(const char *endpoint,
                                  uint32_t timeout_ms,
                                  const ow_signal_offer_req *req,
                                  ow_signal_offer_resp *out_resp)
{
    str_buf req_json = { NULL, 0u, 0u, 0 };
    str_buf resp_body = { NULL, 0u, 0u, 0 };
    uint32_t i;
    int status = 0;
    int rc;

    if (req == NULL || out_resp == NULL) {
        return OW_NET_ERR_INVALID;
    }
    memset(out_resp, 0, sizeof(*out_resp));

    sb_append(&req_json, "{\"guid\":");
    sb_append_json_str(&req_json, req->guid[0] ? req->guid : OW_OUTWARS_APP_GUID_STR);
    sb_append(&req_json, ",\"callsign\":");
    sb_append_json_str(&req_json, req->callsign);
    sb_append(&req_json, ",\"password\":");
    sb_append_json_str(&req_json, req->password);
    sb_append(&req_json, ",\"sdp\":");
    sb_append_json_str(&req_json, req->sdp);
    sb_append(&req_json, ",\"candidates\":[");
    for (i = 0u; i < req->candidate_count && i < OW_SIGNAL_MAX_CANDIDATES; i++) {
        if (i > 0u) sb_append_n(&req_json, ",", 1u);
        sb_append_json_str(&req_json, req->candidates[i]);
    }
    sb_append(&req_json, "]}");
    if (req_json.oom || req_json.data == NULL) {
        sb_free(&req_json);
        return OW_NET_ERR_NOMEM;
    }

    rc = http_client_exchange(endpoint, "POST", "/offer",
                              req_json.data, req_json.len, timeout_ms,
                              &status, &resp_body);
    sb_free(&req_json);

    if (rc == OW_NET_OK && resp_body.data != NULL) {
        uint32_t v = 0u;
        if (!json_get_u32(resp_body.data, "peer_id", &out_resp->peer_id) ||
            !json_get_string(resp_body.data, "sdp", out_resp->sdp, sizeof(out_resp->sdp))) {
            sb_free(&resp_body);
            return OW_NET_ERR_IO;
        }
        out_resp->host_peer_id = json_get_u32(resp_body.data, "host_peer_id", &v)
                               ? v : OW_NET_PEER_HOST;
        out_resp->candidate_count = json_get_string_array(resp_body.data, "candidates",
                                                          out_resp->candidates,
                                                          OW_SIGNAL_MAX_CANDIDATES);
        (void)decode_session_json(resp_body.data, &out_resp->session);
    }
    sb_free(&resp_body);
    return rc;
}

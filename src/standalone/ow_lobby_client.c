/* OpenOutwars Stage 2: Native Outwars Dropzone Lobby HTTP Client.
 *
 * Talks directly to Outwars Dropzone (`lobby/src/routes.rs`):
 *   - GET    /api/v1/rooms
 *   - GET    /api/v1/games[?room=...]
 *   - POST   /api/v1/games
 *   - POST   /api/v1/games/{id}/heartbeat   (X-Host-Token)
 *   - DELETE /api/v1/games/{id}             (X-Host-Token)
 *   - GET    /api/v1/missions
 *   - GET    /mission/{name}                (sandboxed .MIS v1.8/v1.9 download)
 *
 * Transport:
 *   - Uses libcurl when OW_HAVE_CURL=1 is defined (HTTP + HTTPS).
 *   - Uses a clean C11 POSIX / WinSock HTTP/1.1 client when OW_HAVE_CURL is unset
 *     (supports Content-Length and Transfer-Encoding: chunked, zero external deps).
 *   - Under Emscripten WASM (__EMSCRIPTEN__), returns OW_NET_ERR_UNSUPPORTED
 *     because browser web/mp_client.js talks to Dropzone directly via fetch().
 */

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)
#  if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#    define _DARWIN_C_SOURCE 1
#  endif
#  if !defined(_POSIX_C_SOURCE)
#    define _POSIX_C_SOURCE 200809L
#  endif
#endif

#include "standalone/ow_net_proto.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Internal cross-TU helpers exposed to ow_net_session.c & tests */
int ow_lobby_http_request(const char *url, const char *method,
                          const char *extra_header_name, const char *extra_header_val,
                          const uint8_t *req_body, size_t req_len,
                          uint32_t timeout_ms, size_t max_resp_bytes,
                          uint32_t *out_status, uint8_t **out_body, size_t *out_len);
int ow_lobby_http_request_socket(const char *url, const char *method,
                                 const char *extra_header_name, const char *extra_header_val,
                                 const uint8_t *req_body, size_t req_len,
                                 uint32_t timeout_ms, size_t max_resp_bytes,
                                 uint32_t *out_status, uint8_t **out_body, size_t *out_len);
int ow_lobby_list_rooms_json(const char *lobby_url, char *out_buf, size_t out_cap);
int ow_lobby_download_mission_verified(const char *lobby_url, const char *mission_name,
                                       const char *expected_sha256_opt,
                                       const char *dest_dir,
                                       char *out_saved_path, size_t out_cap);

#if defined(__EMSCRIPTEN__)

int ow_lobby_http_request(const char *url, const char *method,
                          const char *extra_header_name, const char *extra_header_val,
                          const uint8_t *req_body, size_t req_len,
                          uint32_t timeout_ms, size_t max_resp_bytes,
                          uint32_t *out_status, uint8_t **out_body, size_t *out_len)
{
    (void)url; (void)method; (void)extra_header_name; (void)extra_header_val;
    (void)req_body; (void)req_len; (void)timeout_ms; (void)max_resp_bytes;
    if (out_status != NULL) *out_status = 0u;
    if (out_body != NULL) *out_body = NULL;
    if (out_len != NULL) *out_len = 0u;
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_lobby_http_request_socket(const char *url, const char *method,
                                 const char *extra_header_name, const char *extra_header_val,
                                 const uint8_t *req_body, size_t req_len,
                                 uint32_t timeout_ms, size_t max_resp_bytes,
                                 uint32_t *out_status, uint8_t **out_body, size_t *out_len)
{
    return ow_lobby_http_request(url, method, extra_header_name, extra_header_val,
                                 req_body, req_len, timeout_ms, max_resp_bytes,
                                 out_status, out_body, out_len);
}

int ow_lobby_list_rooms_json(const char *lobby_url, char *out_buf, size_t out_cap)
{
    (void)lobby_url;
    if (out_buf != NULL && out_cap > 0u) out_buf[0] = '\0';
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_lobby_download_mission_verified(const char *lobby_url, const char *mission_name,
                                       const char *expected_sha256_opt,
                                       const char *dest_dir,
                                       char *out_saved_path, size_t out_cap)
{
    (void)lobby_url; (void)mission_name; (void)expected_sha256_opt; (void)dest_dir;
    if (out_saved_path != NULL && out_cap > 0u) out_saved_path[0] = '\0';
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_lobby_list_games(const char *lobby_url, const char *room_opt,
                        ow_lobby_game_info *out_games, uint32_t max_games,
                        uint32_t *out_count)
{
    (void)lobby_url; (void)room_opt; (void)out_games; (void)max_games;
    if (out_count != NULL) *out_count = 0u;
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_lobby_create_game(const char *lobby_url, const ow_lobby_create_req *req,
                         ow_lobby_created_game *out_created)
{
    (void)lobby_url; (void)req;
    if (out_created != NULL) memset(out_created, 0, sizeof(*out_created));
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_lobby_heartbeat_game(const char *lobby_url, const char *game_id,
                            const char *host_token, uint32_t cur_players)
{
    (void)lobby_url; (void)game_id; (void)host_token; (void)cur_players;
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_lobby_update_game(const char *lobby_url, const char *game_id,
                         const char *host_token, const ow_lobby_update *what)
{
    (void)lobby_url; (void)game_id; (void)host_token; (void)what;
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_lobby_close_game(const char *lobby_url, const char *game_id,
                        const char *host_token)
{
    (void)lobby_url; (void)game_id; (void)host_token;
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_lobby_list_missions(const char *lobby_url,
                           ow_lobby_mission_info *out_missions, uint32_t max_missions,
                           uint32_t *out_count)
{
    (void)lobby_url; (void)out_missions; (void)max_missions;
    if (out_count != NULL) *out_count = 0u;
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_lobby_download_mission(const char *lobby_url, const char *mission_name,
                              const char *dest_dir, char *out_saved_path, size_t out_cap)
{
    (void)lobby_url; (void)mission_name; (void)dest_dir;
    if (out_saved_path != NULL && out_cap > 0u) out_saved_path[0] = '\0';
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_lobby_make_dir(const char *dir)
{
    (void)dir;
    return OW_NET_ERR_UNSUPPORTED;
}

#else /* Native Linux / macOS / Windows */

#include "net/ow_net_http.h"
#include "renderer/ow_sha256.h"
#include "standalone/ow_formats.h"
#include "standalone/ow_json.h"

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  include <windows.h>
#  include <direct.h>
typedef SOCKET ow_lsock_t;
#  define OW_LINV_SOCK INVALID_SOCKET
#  define ow_lsock_close(s) closesocket(s)
#else
#  include <arpa/inet.h>
#  include <fcntl.h>
#  include <netdb.h>
#  include <netinet/in.h>
#  include <poll.h>
#  include <sys/socket.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <time.h>
#  include <unistd.h>
typedef int ow_lsock_t;
#  define OW_LINV_SOCK (-1)
#  define ow_lsock_close(s) close(s)
#endif

#if defined(OW_HAVE_CURL) && OW_HAVE_CURL
#  include <curl/curl.h>
#endif

#define OW_LOBBY_DEFAULT_TIMEOUT_MS 8000u
#define OW_LOBBY_MAX_JSON_BYTES     (512u * 1024u)
#define OW_LOBBY_MIS_HDR_LEN        21u

static const char k_lobby_mis_v18[OW_LOBBY_MIS_HDR_LEN + 1u] = "\x14Mission Builder v1.8";
static const char k_lobby_mis_v19[OW_LOBBY_MIS_HDR_LEN + 1u] = "\x14Mission Builder v1.9";

/* ---------------------------------------------------------------------------
 * String, URL & Security Validation Helpers
 * --------------------------------------------------------------------------- */

static void copy_cstr(char *dst, size_t cap, const char *src)
{
    size_t n;
    if (dst == NULL || cap == 0u) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    n = strlen(src);
    if (n >= cap) n = cap - 1u;
    if (n > 0u) memcpy(dst, src, n);
    dst[n] = '\0';
}

static uint8_t lower_u8(uint8_t c)
{
    if (c >= (uint8_t)'A' && c <= (uint8_t)'Z') {
        return (uint8_t)(c + 0x20u);
    }
    return c;
}

static int starts_with_ci(const char *s, const char *prefix)
{
    size_t i;
    if (s == NULL || prefix == NULL) return 0;
    for (i = 0u; prefix[i] != '\0'; i++) {
        if (s[i] == '\0') return 0;
        if (lower_u8((uint8_t)s[i]) != lower_u8((uint8_t)prefix[i])) return 0;
    }
    return 1;
}

static int ends_with_ci(const char *s, const char *suffix)
{
    size_t slen, suflen, i;
    if (s == NULL || suffix == NULL) return 0;
    slen   = strlen(s);
    suflen = strlen(suffix);
    if (slen < suflen) return 0;
    for (i = 0u; i < suflen; i++) {
        if (lower_u8((uint8_t)s[slen - suflen + i]) != lower_u8((uint8_t)suffix[i])) {
            return 0;
        }
    }
    return 1;
}

static int ci_eq_str(const char *a, const char *b)
{
    if (a == NULL || b == NULL) return 0;
    while (*a != '\0' && *b != '\0') {
        if (lower_u8((uint8_t)*a) != lower_u8((uint8_t)*b)) return 0;
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0') ? 1 : 0;
}

static int validate_http_url(const char *url)
{
    return ow_net_http_validate_url(url);
}

#if defined(OW_HAVE_CURL) && OW_HAVE_CURL
static int url_is_exact_http_loopback(const char *url)
{
    char origin[320];
    const char *p;
    const char *host_end;
    char host[256];
    size_t hlen;

    if (url == NULL || !starts_with_ci(url, "http://")) return 0;
    if (ow_net_http_extract_origin(url, origin, sizeof(origin)) != OW_NET_OK) return 0;
    if (!starts_with_ci(origin, "http://")) return 0;
    p = origin + 7;
    if (*p == '[') {
        const char *rb = strchr(p, ']');
        if (rb == NULL) return 0;
        hlen = (size_t)(rb - (p + 1));
        if (hlen == 0u || hlen >= sizeof(host)) return 0;
        memcpy(host, p + 1, hlen);
        host[hlen] = '\0';
    } else {
        host_end = strchr(p, ':');
        hlen = (host_end != NULL) ? (size_t)(host_end - p) : strlen(p);
        if (hlen == 0u || hlen >= sizeof(host)) return 0;
        memcpy(host, p, hlen);
        host[hlen] = '\0';
    }
    return (ci_eq_str(host, "127.0.0.1") ||
            ci_eq_str(host, "localhost") ||
            ci_eq_str(host, "::1")) ? 1 : 0;
}
#endif

static int url_host_is_private_or_loopback(const char *url)
{
    char origin[320];
    const char *p;
    const char *host_end;
    char host[256];
    size_t hlen;

    if (ow_net_http_extract_origin(url, origin, sizeof(origin)) != OW_NET_OK) return 1;
    p = strstr(origin, "://");
    if (p == NULL) return 1;
    p += 3;
    if (*p == '[') {
        const char *rb = strchr(p, ']');
        if (rb == NULL) return 1;
        hlen = (size_t)(rb - (p + 1));
        if (hlen == 0u || hlen >= sizeof(host)) return 1;
        memcpy(host, p + 1, hlen);
        host[hlen] = '\0';
    } else {
        host_end = strchr(p, ':');
        hlen = (host_end != NULL) ? (size_t)(host_end - p) : strlen(p);
        if (hlen == 0u || hlen >= sizeof(host)) return 1;
        memcpy(host, p, hlen);
        host[hlen] = '\0';
    }
    return ow_net_http_host_is_private_or_loopback(host);
}

static int pin_url_to_lobby_origin(const char *lobby_url, const char *candidate,
                                   char *out_url, size_t out_cap)
{
    char built[512];
    int lobby_is_public;

    if (out_url != NULL && out_cap > 0u) out_url[0] = '\0';
    if (lobby_url == NULL || lobby_url[0] == '\0' ||
        candidate == NULL || candidate[0] == '\0' ||
        out_url == NULL || out_cap < 16u) {
        return OW_NET_ERR_SECURITY;
    }
    if (validate_http_url(lobby_url) != OW_NET_OK) {
        return OW_NET_ERR_SECURITY;
    }
    lobby_is_public = !url_host_is_private_or_loopback(lobby_url);

    if (candidate[0] == '/') {
        char origin[320];
        int n;
        if (candidate[1] == '/') return OW_NET_ERR_SECURITY; /* Reject protocol-relative //host */
        if (ow_net_http_extract_origin(lobby_url, origin, sizeof(origin)) != OW_NET_OK) {
            return OW_NET_ERR_SECURITY;
        }
        n = snprintf(built, sizeof(built), "%s%s", origin, candidate);
        if (n < 0 || (size_t)n >= sizeof(built)) return OW_NET_ERR_INVALID;
    } else {
        if (strlen(candidate) >= sizeof(built)) return OW_NET_ERR_INVALID;
        copy_cstr(built, sizeof(built), candidate);
    }

    if (validate_http_url(built) != OW_NET_OK) {
        return OW_NET_ERR_SECURITY;
    }
    if (!ow_net_http_same_origin(built, lobby_url)) {
        return OW_NET_ERR_SECURITY;
    }
    if (lobby_is_public && url_host_is_private_or_loopback(built)) {
        return OW_NET_ERR_SECURITY;
    }
    if (strlen(built) >= out_cap) {
        return OW_NET_ERR_INVALID;
    }
    copy_cstr(out_url, out_cap, built);
    return OW_NET_OK;
}

static int validate_http_method(const char *method)
{
    size_t i;
    if (method == NULL || method[0] == '\0') return OW_NET_ERR_SECURITY;
    for (i = 0u; method[i] != '\0'; i++) {
        unsigned char c = (unsigned char)method[i];
        if (c <= 0x20u || c >= 0x7Fu) return OW_NET_ERR_SECURITY;
        if (!(isalnum(c) || c == '-' || c == '_')) return OW_NET_ERR_SECURITY;
    }
    return OW_NET_OK;
}

static int validate_http_header_name(const char *name)
{
    size_t i;
    if (name == NULL || name[0] == '\0') return OW_NET_ERR_SECURITY;
    for (i = 0u; name[i] != '\0'; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c <= 0x20u || c >= 0x7Fu || c == ':') return OW_NET_ERR_SECURITY;
    }
    return OW_NET_OK;
}

static int validate_http_header_val(const char *val)
{
    size_t i;
    if (val == NULL) return OW_NET_ERR_SECURITY;
    for (i = 0u; val[i] != '\0'; i++) {
        unsigned char c = (unsigned char)val[i];
        if (c < 0x20u || c == 0x7Fu) return OW_NET_ERR_SECURITY;
    }
    return OW_NET_OK;
}

static int validate_flat_mis_name(const char *name)
{
    return ow_net_http_validate_mis_name(name);
}

static int validate_token_segment(const char *seg)
{
    size_t i;
    if (seg == NULL || seg[0] == '\0') return 0;
    for (i = 0u; seg[i] != '\0'; i++) {
        unsigned char c = (unsigned char)seg[i];
        if (!(isalnum(c) || c == '-' || c == '_' || c == '.')) {
            return 0;
        }
    }
    return (strstr(seg, "..") == NULL) ? 1 : 0;
}

static int build_lobby_url(const char *base, const char *suffix, char *out, size_t out_cap)
{
    size_t blen;
    int n;
    if (base == NULL || base[0] == '\0' || suffix == NULL || out == NULL || out_cap < 16u) {
        return OW_NET_ERR_INVALID;
    }
    if (validate_http_url(base) != OW_NET_OK) {
        return OW_NET_ERR_SECURITY;
    }
    blen = strlen(base);
    while (blen > 0u && base[blen - 1u] == '/') {
        blen--;
    }
    n = snprintf(out, out_cap, "%.*s%s", (int)blen, base, suffix);
    if (n < 0 || (size_t)n >= out_cap) {
        return OW_NET_ERR_INVALID;
    }
    return OW_NET_OK;
}

/* ---------------------------------------------------------------------------
 * Dynamic Byte Buffer & JSON Builder
 * --------------------------------------------------------------------------- */

typedef struct ow_dbuf {
    uint8_t *data;
    size_t   len;
    size_t   cap;
    size_t   limit;
    int      overflow;
    int      oom;
} ow_dbuf;

static void db_free(ow_dbuf *b)
{
    free(b->data);
    b->data = NULL;
    b->len  = 0u;
    b->cap  = 0u;
    b->overflow = 0;
    b->oom = 0;
}

static int db_append(ow_dbuf *b, const void *src, size_t n)
{
    if (b->overflow || b->oom) return 0;
    if (n == 0u) return 1;
    if (b->limit > 0u && (n > b->limit || b->len > b->limit - n)) {
        b->overflow = 1;
        return 0;
    }
    if (b->len + n + 1u > b->cap) {
        size_t ncap = (b->cap == 0u) ? 1024u : (b->cap * 2u);
        uint8_t *next;
        while (ncap < b->len + n + 1u) {
            ncap *= 2u;
        }
        next = (uint8_t *)realloc(b->data, ncap);
        if (next == NULL) {
            b->oom = 1;
            return 0;
        }
        b->data = next;
        b->cap  = ncap;
    }
    memcpy(b->data + b->len, src, n);
    b->len += n;
    b->data[b->len] = 0u;
    return 1;
}

static void db_puts(ow_dbuf *b, const char *s)
{
    if (s != NULL) {
        (void)db_append(b, s, strlen(s));
    }
}

static void db_put_json_str(ow_dbuf *b, const char *s)
{
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    (void)db_append(b, "\"", 1u);
    while (*p != '\0' && !b->oom && !b->overflow) {
        unsigned char c = *p++;
        char esc[8];
        if (c == '"')       (void)db_append(b, "\\\"", 2u);
        else if (c == '\\') (void)db_append(b, "\\\\", 2u);
        else if (c == '\r') (void)db_append(b, "\\r", 2u);
        else if (c == '\n') (void)db_append(b, "\\n", 2u);
        else if (c == '\t') (void)db_append(b, "\\t", 2u);
        else if (c < 0x20u) {
            int n = snprintf(esc, sizeof(esc), "\\u%04x", (unsigned)c);
            if (n > 0) (void)db_append(b, esc, (size_t)n);
        } else {
            (void)db_append(b, &c, 1u);
        }
    }
    (void)db_append(b, "\"", 1u);
}

/* ---------------------------------------------------------------------------
 * Minimal Balanced JSON Object & Array Parser
 * --------------------------------------------------------------------------- */

static const char *j_ws(const char *p)
{
    while (p != NULL && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) {
        p++;
    }
    return p;
}

static const char *j_skip_str(const char *p)
{
    if (p == NULL || *p != '"') return p;
    p++;
    while (*p != '\0') {
        if (*p == '\\' && p[1] != '\0') {
            p += 2;
        } else if (*p == '"') {
            return p + 1;
        } else {
            p++;
        }
    }
    return p;
}

static const char *j_skip_val(const char *p)
{
    p = j_ws(p);
    if (p == NULL || *p == '\0') return p;
    if (*p == '"') return j_skip_str(p);
    if (*p == '{' || *p == '[') {
        char open = *p;
        char close = (open == '{') ? '}' : ']';
        int depth = 0;
        while (*p != '\0') {
            if (*p == '"') {
                p = j_skip_str(p);
                continue;
            }
            if (*p == open) depth++;
            else if (*p == close) {
                depth--;
                if (depth == 0) return p + 1;
            }
            p++;
        }
        return p;
    }
    while (*p != '\0' && *p != ',' && *p != '}' && *p != ']' &&
           *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
        p++;
    }
    return p;
}

static int j_hex_nib(char c)
{
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return 10 + (int)(c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (int)(c - 'A');
    return -1;
}

static int j_decode_str(const char *p, char *out, size_t cap)
{
    size_t w = 0u;
    if (p == NULL || *p != '"' || out == NULL || cap == 0u) return 0;
    p++;
    while (*p != '\0' && *p != '"') {
        char ch;
        if (*p == '\\') {
            p++;
            if (*p == '\0') return 0;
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
                int a, b, c, d;
                unsigned cp;
                p++;
                if (p[0] == '\0' || p[1] == '\0' || p[2] == '\0' || p[3] == '\0') {
                    return 0;
                }
                a = j_hex_nib(p[0]); b = j_hex_nib(p[1]);
                c = j_hex_nib(p[2]); d = j_hex_nib(p[3]);
                if (a < 0 || b < 0 || c < 0 || d < 0) return 0;
                cp = ((unsigned)a << 12u) | ((unsigned)b << 8u) |
                     ((unsigned)c << 4u) | (unsigned)d;
                if (cp == 0u) return 0;
                p += 4;
                ch = (cp < 0x80u) ? (char)cp : '?';
                break;
            }
            default:
                ch = *p++;
                break;
            }
        } else {
            ch = *p++;
        }
        if (w + 1u < cap) out[w++] = ch;
    }
    if (*p != '"') return 0;
    out[w] = '\0';
    return 1;
}

/* Locate a direct top-level key inside JSON object starting at *obj == '{'. */
static const char *j_obj_find(const char *obj, const char *key)
{
    const char *p = j_ws(obj);
    size_t klen;
    if (p == NULL || *p != '{' || key == NULL) return NULL;
    klen = strlen(key);
    p++;
    while (*p != '\0') {
        char cur_key[128];
        p = j_ws(p);
        if (*p == '}') return NULL;
        if (*p == ',') { p++; continue; }
        if (*p != '"') return NULL;
        if (!j_decode_str(p, cur_key, sizeof(cur_key))) return NULL;
        p = j_skip_str(p);
        p = j_ws(p);
        if (*p != ':') return NULL;
        p = j_ws(p + 1);
        if (strlen(cur_key) == klen && strcmp(cur_key, key) == 0) {
            return p;
        }
        p = j_skip_val(p);
    }
    return NULL;
}

static int j_obj_get_str(const char *obj, const char *key, char *out, size_t cap)
{
    const char *v = j_obj_find(obj, key);
    if (v == NULL || *v != '"') return 0;
    return j_decode_str(v, out, cap);
}

static int j_obj_get_u64(const char *obj, const char *key, uint64_t *out)
{
    const char *v = j_obj_find(obj, key);
    char *endp = NULL;
    unsigned long long ull;
    if (v == NULL || !isdigit((unsigned char)*v)) return 0;
    ull = strtoull(v, &endp, 10);
    if (endp == v) return 0;
    if (out != NULL) *out = (uint64_t)ull;
    return 1;
}

static int j_obj_get_bool(const char *obj, const char *key, int *out)
{
    const char *v = j_obj_find(obj, key);
    if (v == NULL) return 0;
    if (strncmp(v, "true", 4u) == 0) {
        if (out != NULL) *out = 1;
        return 1;
    }
    if (strncmp(v, "false", 5u) == 0) {
        if (out != NULL) *out = 0;
        return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * HTTP Transport: libcurl (when OW_HAVE_CURL=1) OR Portable Socket HTTP/1.1
 * --------------------------------------------------------------------------- */

#if defined(OW_HAVE_CURL) && OW_HAVE_CURL

static size_t lobby_curl_write_cb(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    ow_dbuf *b = (ow_dbuf *)userdata;
    size_t total = size * nmemb;
    if (!db_append(b, ptr, total)) {
        return 0u;
    }
    return total;
}

int ow_lobby_http_request(const char *url, const char *method,
                          const char *extra_header_name, const char *extra_header_val,
                          const uint8_t *req_body, size_t req_len,
                          uint32_t timeout_ms, size_t max_resp_bytes,
                          uint32_t *out_status, uint8_t **out_body, size_t *out_len)
{
    CURL *curl;
    struct curl_slist *hdrs = NULL;
    CURLcode res;
    long http_code = 0;
    ow_dbuf resp;

    if (out_status != NULL) *out_status = 0u;
    if (out_body != NULL) *out_body = NULL;
    if (out_len != NULL) *out_len = 0u;

    if (url == NULL || method == NULL) return OW_NET_ERR_INVALID;
    if (validate_http_url(url) != OW_NET_OK ||
        validate_http_method(method) != OW_NET_OK) {
        return OW_NET_ERR_SECURITY;
    }
    if (extra_header_name != NULL && extra_header_name[0] != '\0') {
        if (validate_http_header_name(extra_header_name) != OW_NET_OK ||
            validate_http_header_val(extra_header_val) != OW_NET_OK) {
            return OW_NET_ERR_SECURITY;
        }
    }
    if (timeout_ms == 0u) timeout_ms = OW_LOBBY_DEFAULT_TIMEOUT_MS;

    memset(&resp, 0, sizeof(resp));
    resp.limit = max_resp_bytes ? max_resp_bytes : OW_LOBBY_MAX_JSON_BYTES;

    curl = curl_easy_init();
    if (curl == NULL) return OW_NET_ERR_NOMEM;

    (void)curl_easy_setopt(curl, CURLOPT_URL, url);
    (void)curl_easy_setopt(curl, CURLOPT_USERAGENT, "OpenOutwars/0.4");
    (void)curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method);
    (void)curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, lobby_curl_write_cb);
    (void)curl_easy_setopt(curl, CURLOPT_WRITEDATA, &resp);
    (void)curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    (void)curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    (void)curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, (long)timeout_ms);
    (void)curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, (long)timeout_ms);
#if defined(CURLOPT_PROTOCOLS_STR)
    (void)curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
#endif
    if (url_is_exact_http_loopback(url)) {
        (void)curl_easy_setopt(curl, CURLOPT_NOPROXY, "*");
    }

    if (req_body != NULL && req_len > 0u) {
        hdrs = curl_slist_append(hdrs, "Content-Type: application/json");
        (void)curl_easy_setopt(curl, CURLOPT_POSTFIELDS, (const char *)req_body);
        (void)curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)req_len);
    } else if (strcmp(method, "POST") == 0) {
        hdrs = curl_slist_append(hdrs, "Content-Type: application/json");
        (void)curl_easy_setopt(curl, CURLOPT_POSTFIELDS, "");
        (void)curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, 0L);
    }

    if (extra_header_name != NULL && extra_header_val != NULL &&
        extra_header_name[0] != '\0') {
        char hline[512];
        int n = snprintf(hline, sizeof(hline), "%s: %s", extra_header_name, extra_header_val);
        if (n <= 0 || (size_t)n >= sizeof(hline)) {
            if (hdrs != NULL) curl_slist_free_all(hdrs);
            curl_easy_cleanup(curl);
            return OW_NET_ERR_INVALID;
        }
        hdrs = curl_slist_append(hdrs, hline);
    }
    if (hdrs != NULL) {
        (void)curl_easy_setopt(curl, CURLOPT_HTTPHEADER, hdrs);
    }

    res = curl_easy_perform(curl);
    (void)curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    if (hdrs != NULL) curl_slist_free_all(hdrs);
    curl_easy_cleanup(curl);

    if (out_status != NULL) {
        *out_status = (uint32_t)((http_code > 0) ? http_code : 0);
    }
    if (resp.overflow) {
        db_free(&resp);
        return OW_NET_ERR_SECURITY;
    }
    if (resp.oom) {
        db_free(&resp);
        return OW_NET_ERR_NOMEM;
    }
    if (res != CURLE_OK) {
        db_free(&resp);
        return (res == CURLE_OPERATION_TIMEDOUT) ? OW_NET_ERR_TIMEOUT : OW_NET_ERR_IO;
    }

    if (out_body != NULL) {
        if (resp.data == NULL) {
            resp.data = (uint8_t *)calloc(1u, 1u);
            if (resp.data == NULL) return OW_NET_ERR_NOMEM;
        }
        *out_body = resp.data;
        if (out_len != NULL) *out_len = resp.len;
    } else {
        db_free(&resp);
    }
    return OW_NET_OK;
}

#endif /* OW_HAVE_CURL */

/* Pure POSIX / WinSock HTTP/1.1 fallback (always compiled on native so tests can
 * exercise Content-Length / chunked framing even when libcurl is linked). */

static void lobby_wsa_init_once(void)
{
#if defined(_WIN32)
    static volatile LONG g_lobby_wsa = 0;
    if (InterlockedCompareExchange(&g_lobby_wsa, 1, 0) == 0) {
        WSADATA wsa;
        (void)WSAStartup(MAKEWORD(2, 2), &wsa);
    }
#endif
}

static uint64_t lobby_now_ms(void)
{
#if defined(_WIN32)
    return (uint64_t)GetTickCount64();
#else
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0u;
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
#endif
}

static int lobby_sock_nonblock(ow_lsock_t s)
{
#if defined(_WIN32)
    u_long mode = 1u;
    return (ioctlsocket(s, FIONBIO, &mode) == 0) ? 0 : -1;
#else
    int fl = fcntl(s, F_GETFL, 0);
    if (fl < 0) return -1;
    return (fcntl(s, F_SETFL, fl | O_NONBLOCK) == 0) ? 0 : -1;
#endif
}

static int lobby_would_block(void)
{
#if defined(_WIN32)
    int e = WSAGetLastError();
    return (e == WSAEWOULDBLOCK || e == WSAEINPROGRESS);
#else
    return (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINPROGRESS);
#endif
}

static int lobby_wait_sock(ow_lsock_t fd, int for_write, uint32_t timeout_ms)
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

static int parse_port_range(const char *start, const char *end, uint16_t *out_port)
{
    const char *q;
    unsigned long pl;
    char buf[16];
    size_t len;
    char *endp = NULL;

    if (start == NULL || end == NULL || start >= end) return OW_NET_ERR_INVALID;
    len = (size_t)(end - start);
    if (len == 0u || len >= sizeof(buf)) return OW_NET_ERR_INVALID;
    for (q = start; q < end; q++) {
        if (!isdigit((unsigned char)*q)) return OW_NET_ERR_INVALID;
    }
    memcpy(buf, start, len);
    buf[len] = '\0';
    errno = 0;
    pl = strtoul(buf, &endp, 10);
    if (errno != 0 || endp != buf + len || pl == 0ul || pl > 65535ul) {
        return OW_NET_ERR_INVALID;
    }
    *out_port = (uint16_t)pl;
    return OW_NET_OK;
}

static int parse_http_url_parts(const char *url, char *host, size_t host_cap,
                                uint16_t *port, char *path, size_t path_cap)
{
    const char *p = url;
    const char *auth_end;
    const char *colon;
    size_t hlen;

    if (starts_with_ci(p, "http://")) {
        p += 7;
    } else if (starts_with_ci(p, "https://")) {
        return OW_NET_ERR_UNSUPPORTED; /* HTTPS requires OW_HAVE_CURL=1 */
    } else {
        return OW_NET_ERR_SECURITY;
    }

    auth_end = p;
    while (*auth_end != '\0' && *auth_end != '/' && *auth_end != '?' && *auth_end != '#') {
        if (*auth_end == '@') return OW_NET_ERR_SECURITY; /* Reject userinfo */
        auth_end++;
    }

    if (*auth_end == '/') {
        const char *frag = strchr(auth_end, '#');
        size_t plen = (frag != NULL) ? (size_t)(frag - auth_end) : strlen(auth_end);
        if (plen >= path_cap) return OW_NET_ERR_INVALID;
        memcpy(path, auth_end, plen);
        path[plen] = '\0';
    } else if (*auth_end == '?') {
        const char *frag = strchr(auth_end, '#');
        size_t qlen = (frag != NULL) ? (size_t)(frag - auth_end) : strlen(auth_end);
        if (qlen + 1u >= path_cap) return OW_NET_ERR_INVALID;
        path[0] = '/';
        memcpy(path + 1, auth_end, qlen);
        path[qlen + 1u] = '\0';
    } else {
        if (path_cap < 2u) return OW_NET_ERR_INVALID;
        path[0] = '/';
        path[1] = '\0';
    }

    if (*p == '[') {
        const char *rb = strchr(p, ']');
        if (rb == NULL || rb >= auth_end) return OW_NET_ERR_INVALID;
        hlen = (size_t)(rb - (p + 1));
        if (hlen == 0u || hlen >= host_cap) return OW_NET_ERR_INVALID;
        memcpy(host, p + 1, hlen);
        host[hlen] = '\0';
        if (rb + 1 == auth_end) {
            *port = 80u;
        } else if (rb[1] == ':') {
            if (parse_port_range(rb + 2, auth_end, port) != OW_NET_OK) {
                return OW_NET_ERR_INVALID;
            }
        } else {
            return OW_NET_ERR_INVALID;
        }
        return OW_NET_OK;
    }

    colon = (const char *)memchr(p, ':', (size_t)(auth_end - p));
    if (colon != NULL) {
        if (parse_port_range(colon + 1, auth_end, port) != OW_NET_OK) {
            return OW_NET_ERR_INVALID;
        }
        hlen = (size_t)(colon - p);
    } else {
        *port = 80u;
        hlen = (size_t)(auth_end - p);
    }
    if (hlen == 0u || hlen >= host_cap) return OW_NET_ERR_INVALID;
    memcpy(host, p, hlen);
    host[hlen] = '\0';
    return OW_NET_OK;
}

static int decode_chunked_body(const uint8_t *src, size_t src_len, ow_dbuf *out)
{
    size_t pos = 0u;
    int saw_zero = 0;

    while (pos < src_len) {
        size_t line_end = pos;
        unsigned long chunk_sz = 0ul;
        char sz_buf[64];
        size_t sz_len;
        char *endp = NULL;

        while (line_end + 1u < src_len && !(src[line_end] == '\r' && src[line_end + 1u] == '\n')) {
            line_end++;
        }
        if (line_end + 1u >= src_len) return OW_NET_ERR_IO;
        sz_len = line_end - pos;
        if (sz_len == 0u || sz_len >= sizeof(sz_buf)) return OW_NET_ERR_IO;
        memcpy(sz_buf, src + pos, sz_len);
        sz_buf[sz_len] = '\0';
        if (!isxdigit((unsigned char)sz_buf[0])) return OW_NET_ERR_IO;
        errno = 0;
        chunk_sz = strtoul(sz_buf, &endp, 16);
        if (errno != 0 || endp == sz_buf ||
            (*endp != '\0' && *endp != ';' && *endp != ' ' && *endp != '\t')) {
            return OW_NET_ERR_IO;
        }
        pos = line_end + 2u;
        if (chunk_sz == 0ul) {
            /* Consume optional trailers and require final CRLF */
            while (pos + 2u <= src_len) {
                if (src[pos] == '\r' && src[pos + 1u] == '\n') {
                    saw_zero = 1;
                    break;
                }
                while (pos + 1u < src_len && !(src[pos] == '\r' && src[pos + 1u] == '\n')) {
                    pos++;
                }
                if (pos + 1u >= src_len) return OW_NET_ERR_IO;
                pos += 2u;
            }
            break;
        }
        if (chunk_sz > src_len - pos) return OW_NET_ERR_IO;
        if (!db_append(out, src + pos, (size_t)chunk_sz)) {
            return out->overflow ? OW_NET_ERR_SECURITY : OW_NET_ERR_NOMEM;
        }
        pos += (size_t)chunk_sz;
        if (pos + 2u > src_len || src[pos] != '\r' || src[pos + 1u] != '\n') {
            return OW_NET_ERR_IO;
        }
        pos += 2u;
    }
    return saw_zero ? OW_NET_OK : OW_NET_ERR_IO;
}

static int eq_ci_n(const char *a, size_t alen, const char *lit)
{
    size_t i, llen = strlen(lit);
    if (alen != llen) return 0;
    for (i = 0u; i < alen; i++) {
        if (lower_u8((uint8_t)a[i]) != lower_u8((uint8_t)lit[i])) return 0;
    }
    return 1;
}

static int headers_have_chunked(const char *hdrs, size_t hdr_len)
{
    size_t pos = 0u;
    /* Skip HTTP status line */
    while (pos + 1u < hdr_len && !(hdrs[pos] == '\r' && hdrs[pos + 1u] == '\n')) {
        pos++;
    }
    if (pos + 2u <= hdr_len) {
        pos += 2u;
    } else {
        return 0;
    }

    while (pos < hdr_len) {
        size_t line_start = pos;
        size_t line_end = pos;
        size_t colon = 0u;
        int found_colon = 0;

        while (line_end + 1u < hdr_len && !(hdrs[line_end] == '\r' && hdrs[line_end + 1u] == '\n')) {
            line_end++;
        }
        if (line_end + 1u < hdr_len && hdrs[line_end] == '\r' && hdrs[line_end + 1u] == '\n') {
            pos = line_end + 2u;
        } else {
            line_end = hdr_len;
            pos = hdr_len;
        }

        for (colon = line_start; colon < line_end; colon++) {
            if (hdrs[colon] == ':') {
                found_colon = 1;
                break;
            }
        }
        if (!found_colon) continue;

        {
            size_t nend = colon;
            while (nend > line_start && (hdrs[nend - 1u] == ' ' || hdrs[nend - 1u] == '\t')) {
                nend--;
            }
            if (!eq_ci_n(hdrs + line_start, nend - line_start, "transfer-encoding")) {
                continue;
            }
        }

        /* Scan comma-separated transfer-coding tokens */
        {
            size_t vpos = colon + 1u;
            while (vpos < line_end) {
                size_t tstart, tend;
                while (vpos < line_end && (hdrs[vpos] == ' ' || hdrs[vpos] == '\t' || hdrs[vpos] == ',')) {
                    vpos++;
                }
                tstart = vpos;
                while (vpos < line_end && hdrs[vpos] != ',') {
                    vpos++;
                }
                tend = vpos;
                while (tend > tstart && (hdrs[tend - 1u] == ' ' || hdrs[tend - 1u] == '\t')) {
                    tend--;
                }
                if (eq_ci_n(hdrs + tstart, tend - tstart, "chunked")) {
                    return 1;
                }
            }
        }
    }
    return 0;
}

static int headers_parse_content_length(const char *hdrs, size_t hdr_len,
                                        int *out_has_cl, size_t *out_cl)
{
    size_t pos = 0u;
    int seen = 0;
    size_t cl_val = 0u;

    *out_has_cl = 0;
    *out_cl = 0u;

    /* Skip HTTP status line */
    while (pos + 1u < hdr_len && !(hdrs[pos] == '\r' && hdrs[pos + 1u] == '\n')) {
        pos++;
    }
    if (pos + 2u <= hdr_len) {
        pos += 2u;
    } else {
        return OW_NET_OK;
    }

    while (pos < hdr_len) {
        size_t line_start = pos;
        size_t line_end = pos;
        size_t colon = 0u;
        int found_colon = 0;

        while (line_end + 1u < hdr_len && !(hdrs[line_end] == '\r' && hdrs[line_end + 1u] == '\n')) {
            line_end++;
        }
        if (line_end + 1u < hdr_len && hdrs[line_end] == '\r' && hdrs[line_end + 1u] == '\n') {
            pos = line_end + 2u;
        } else {
            line_end = hdr_len;
            pos = hdr_len;
        }

        for (colon = line_start; colon < line_end; colon++) {
            if (hdrs[colon] == ':') {
                found_colon = 1;
                break;
            }
        }
        if (!found_colon) continue;

        {
            size_t nend = colon;
            while (nend > line_start && (hdrs[nend - 1u] == ' ' || hdrs[nend - 1u] == '\t')) {
                nend--;
            }
            if (!eq_ci_n(hdrs + line_start, nend - line_start, "content-length")) {
                continue;
            }
        }

        {
            size_t vstart = colon + 1u;
            size_t vend = line_end;
            size_t parsed = 0u;
            size_t k;
            while (vstart < vend && (hdrs[vstart] == ' ' || hdrs[vstart] == '\t')) vstart++;
            while (vend > vstart && (hdrs[vend - 1u] == ' ' || hdrs[vend - 1u] == '\t')) vend--;
            if (vstart >= vend) {
                return OW_NET_ERR_IO; /* Empty Content-Length */
            }
            for (k = vstart; k < vend; k++) {
                unsigned char c = (unsigned char)hdrs[k];
                size_t d;
                if (!isdigit(c)) {
                    return OW_NET_ERR_IO; /* Reject negative, sign, or non-digit */
                }
                d = (size_t)(c - '0');
                if (parsed > (SIZE_MAX - d) / 10u) {
                    return OW_NET_ERR_IO; /* Overflow */
                }
                parsed = parsed * 10u + d;
            }
            if (seen && parsed != cl_val) {
                return OW_NET_ERR_IO; /* Conflicting duplicate Content-Length */
            }
            seen = 1;
            cl_val = parsed;
        }
    }

    *out_has_cl = seen;
    *out_cl = cl_val;
    return OW_NET_OK;
}

static int chunked_body_is_complete(const uint8_t *src, size_t src_len)
{
    size_t pos = 0u;
    while (pos < src_len) {
        size_t line_end = pos;
        unsigned long chunk_sz = 0ul;
        char sz_buf[64];
        size_t sz_len;
        char *endp = NULL;

        while (line_end + 1u < src_len && !(src[line_end] == '\r' && src[line_end + 1u] == '\n')) {
            line_end++;
        }
        if (line_end + 1u >= src_len) return 0;
        sz_len = line_end - pos;
        if (sz_len == 0u || sz_len >= sizeof(sz_buf)) return 0;
        memcpy(sz_buf, src + pos, sz_len);
        sz_buf[sz_len] = '\0';
        if (!isxdigit((unsigned char)sz_buf[0])) return 0;
        errno = 0;
        chunk_sz = strtoul(sz_buf, &endp, 16);
        if (errno != 0 || endp == sz_buf ||
            (*endp != '\0' && *endp != ';' && *endp != ' ' && *endp != '\t')) {
            return 0;
        }
        pos = line_end + 2u;
        if (chunk_sz == 0ul) {
            while (pos + 2u <= src_len) {
                if (src[pos] == '\r' && src[pos + 1u] == '\n') {
                    return 1;
                }
                while (pos + 1u < src_len && !(src[pos] == '\r' && src[pos + 1u] == '\n')) {
                    pos++;
                }
                if (pos + 1u >= src_len) return 0;
                pos += 2u;
            }
            return 0;
        }
        if (chunk_sz > src_len - pos) return 0;
        pos += (size_t)chunk_sz;
        if (pos + 2u > src_len || src[pos] != '\r' || src[pos + 1u] != '\n') {
            return 0;
        }
        pos += 2u;
    }
    return 0;
}

int ow_lobby_http_request_socket(const char *url, const char *method,
                                 const char *extra_header_name, const char *extra_header_val,
                                 const uint8_t *req_body, size_t req_len,
                                 uint32_t timeout_ms, size_t max_resp_bytes,
                                 uint32_t *out_status, uint8_t **out_body, size_t *out_len)
{
    char host[256];
    char path[512];
    char port_str[16];
    uint16_t port = 80u;
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    ow_lsock_t fd = OW_LINV_SOCK;
    ow_dbuf req;
    ow_dbuf raw;
    ow_dbuf decoded;
    uint64_t deadline;
    size_t sent = 0u;
    size_t lim;
    int headers_parsed = 0;
    size_t parsed_hdr_len = 0u;
    size_t parsed_body_off = 0u;
    uint32_t parsed_status = 0u;
    int is_chunked = 0;
    int has_cl = 0;
    size_t expected_cl = 0u;
    int rc;

    if (out_status != NULL) *out_status = 0u;
    if (out_body != NULL) *out_body = NULL;
    if (out_len != NULL) *out_len = 0u;

    if (url == NULL || method == NULL) return OW_NET_ERR_INVALID;
    if (validate_http_url(url) != OW_NET_OK ||
        validate_http_method(method) != OW_NET_OK) {
        return OW_NET_ERR_SECURITY;
    }
    if (extra_header_name != NULL && extra_header_name[0] != '\0') {
        if (validate_http_header_name(extra_header_name) != OW_NET_OK ||
            validate_http_header_val(extra_header_val) != OW_NET_OK) {
            return OW_NET_ERR_SECURITY;
        }
    }
    if (timeout_ms == 0u) timeout_ms = OW_LOBBY_DEFAULT_TIMEOUT_MS;
    lim = max_resp_bytes ? max_resp_bytes : OW_LOBBY_MAX_JSON_BYTES;

    rc = parse_http_url_parts(url, host, sizeof(host), &port, path, sizeof(path));
    if (rc != OW_NET_OK) return rc;

    lobby_wsa_init_once();
    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    (void)snprintf(port_str, sizeof(port_str), "%u", (unsigned)port);
    if (getaddrinfo(host, port_str, &hints, &res) != 0 || res == NULL) {
        return OW_NET_ERR_IO;
    }

    fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd == OW_LINV_SOCK) {
        freeaddrinfo(res);
        return OW_NET_ERR_IO;
    }
#if defined(SO_NOSIGPIPE)
    {
        int one = 1;
        (void)setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, (socklen_t)sizeof(one));
    }
#endif
    (void)lobby_sock_nonblock(fd);
    deadline = lobby_now_ms() + (uint64_t)timeout_ms;

    if (connect(fd, res->ai_addr, (socklen_t)res->ai_addrlen) != 0) {
        if (!lobby_would_block()) {
            freeaddrinfo(res);
            ow_lsock_close(fd);
            return OW_NET_ERR_IO;
        }
        {
            uint64_t now = lobby_now_ms();
            uint32_t rem = (now < deadline) ? (uint32_t)(deadline - now) : 0u;
            int so_err = 0;
            socklen_t slen = (socklen_t)sizeof(so_err);
            if (!lobby_wait_sock(fd, 1, rem) ||
                getsockopt(fd, SOL_SOCKET, SO_ERROR, (char *)&so_err, &slen) != 0 ||
                so_err != 0) {
                freeaddrinfo(res);
                ow_lsock_close(fd);
                return OW_NET_ERR_TIMEOUT;
            }
        }
    }
    freeaddrinfo(res);

    memset(&req, 0, sizeof(req));
    req.limit = req_len + 4096u;
    {
        char hdr[1536];
        char extra[512];
        char host_hdr[300];
        int n;
        extra[0] = '\0';
        if (extra_header_name != NULL && extra_header_val != NULL &&
            extra_header_name[0] != '\0') {
            n = snprintf(extra, sizeof(extra), "%s: %s\r\n",
                         extra_header_name, extra_header_val);
            if (n <= 0 || (size_t)n >= sizeof(extra)) {
                ow_lsock_close(fd);
                return OW_NET_ERR_INVALID;
            }
        }
        if (strchr(host, ':') != NULL) {
            n = snprintf(host_hdr, sizeof(host_hdr), "[%s]:%u", host, (unsigned)port);
        } else {
            n = snprintf(host_hdr, sizeof(host_hdr), "%s:%u", host, (unsigned)port);
        }
        if (n <= 0 || (size_t)n >= sizeof(host_hdr)) {
            ow_lsock_close(fd);
            return OW_NET_ERR_INVALID;
        }
        n = snprintf(hdr, sizeof(hdr),
                     "%s %s HTTP/1.1\r\n"
                     "Host: %s\r\n"
                     "User-Agent: OpenOutwars/0.4\r\n"
                     "%s"
                     "%s"
                     "Content-Length: %lu\r\n"
                     "Connection: close\r\n"
                     "\r\n",
                     method, path, host_hdr,
                     (req_len > 0u || strcmp(method, "POST") == 0)
                         ? "Content-Type: application/json\r\n" : "",
                     extra,
                     (unsigned long)req_len);
        if (n <= 0 || (size_t)n >= sizeof(hdr)) {
            ow_lsock_close(fd);
            return OW_NET_ERR_INVALID;
        }
        (void)db_append(&req, hdr, (size_t)n);
        if (req_body != NULL && req_len > 0u) {
            (void)db_append(&req, req_body, req_len);
        }
        if (req.oom || req.overflow) {
            db_free(&req);
            ow_lsock_close(fd);
            return OW_NET_ERR_NOMEM;
        }
    }

    while (sent < req.len) {
        int send_flags = 0;
#if defined(MSG_NOSIGNAL)
        send_flags = MSG_NOSIGNAL;
#endif
        int n = (int)send(fd, (const char *)(req.data + sent), (int)(req.len - sent), send_flags);
        if (n > 0) {
            sent += (size_t)n;
        } else if (lobby_would_block()) {
            uint64_t now = lobby_now_ms();
            if (now >= deadline || !lobby_wait_sock(fd, 1, (uint32_t)(deadline - now))) {
                db_free(&req);
                ow_lsock_close(fd);
                return OW_NET_ERR_TIMEOUT;
            }
        } else {
            db_free(&req);
            ow_lsock_close(fd);
            return OW_NET_ERR_IO;
        }
    }
    db_free(&req);

    memset(&raw, 0, sizeof(raw));
    raw.limit = lim + 16384u;
    for (;;) {
        uint8_t chunk[4096];
        int n = (int)recv(fd, (char *)chunk, (int)sizeof(chunk), 0);
        if (n > 0) {
            if (!db_append(&raw, chunk, (size_t)n)) {
                int err = raw.overflow ? OW_NET_ERR_SECURITY : OW_NET_ERR_NOMEM;
                db_free(&raw);
                ow_lsock_close(fd);
                return err;
            }
            if (!headers_parsed && raw.len >= 4u) {
                size_t i;
                for (i = 0u; i + 3u < raw.len; i++) {
                    if (raw.data[i] == '\r' && raw.data[i + 1u] == '\n' &&
                        raw.data[i + 2u] == '\r' && raw.data[i + 3u] == '\n') {
                        headers_parsed = 1;
                        parsed_hdr_len = i;
                        parsed_body_off = i + 4u;
                        break;
                    }
                }
                if (headers_parsed) {
                    if (parsed_hdr_len < 12u ||
                        memcmp(raw.data, "HTTP/1.", 7u) != 0 ||
                        (raw.data[7] != '0' && raw.data[7] != '1') ||
                        raw.data[8] != ' ' ||
                        !isdigit((unsigned char)raw.data[9]) ||
                        !isdigit((unsigned char)raw.data[10]) ||
                        !isdigit((unsigned char)raw.data[11]) ||
                        (parsed_hdr_len > 12u && raw.data[12] != ' ' && raw.data[12] != '\r')) {
                        db_free(&raw);
                        ow_lsock_close(fd);
                        return OW_NET_ERR_IO;
                    }
                    parsed_status = (uint32_t)(raw.data[9] - '0') * 100u +
                                    (uint32_t)(raw.data[10] - '0') * 10u +
                                    (uint32_t)(raw.data[11] - '0');
                    if (parsed_status < 100u || parsed_status > 599u) {
                        db_free(&raw);
                        ow_lsock_close(fd);
                        return OW_NET_ERR_IO;
                    }
                    is_chunked = headers_have_chunked((const char *)raw.data, parsed_hdr_len);
                    if (headers_parse_content_length((const char *)raw.data, parsed_hdr_len,
                                                     &has_cl, &expected_cl) != OW_NET_OK) {
                        db_free(&raw);
                        ow_lsock_close(fd);
                        return OW_NET_ERR_IO;
                    }
                    if (is_chunked && has_cl) {
                        db_free(&raw);
                        ow_lsock_close(fd);
                        return OW_NET_ERR_IO;
                    }
                    if (has_cl && expected_cl > lim) {
                        db_free(&raw);
                        ow_lsock_close(fd);
                        return OW_NET_ERR_SECURITY;
                    }
                }
            }
            if (headers_parsed) {
                size_t got_body = raw.len - parsed_body_off;
                if (parsed_status == 204u || parsed_status == 304u ||
                    (parsed_status >= 100u && parsed_status < 200u) ||
                    strcmp(method, "HEAD") == 0) {
                    break;
                }
                if (!is_chunked && has_cl && got_body >= expected_cl) {
                    break; /* Full Content-Length received: avoid keep-alive hang */
                }
                if (is_chunked && chunked_body_is_complete(raw.data + parsed_body_off, got_body)) {
                    break;
                }
            }
        } else if (n == 0) {
            break;
        } else if (lobby_would_block()) {
            uint64_t now = lobby_now_ms();
            if (now >= deadline || !lobby_wait_sock(fd, 0, (uint32_t)(deadline - now))) {
                db_free(&raw);
                ow_lsock_close(fd);
                return OW_NET_ERR_TIMEOUT;
            }
        } else {
            db_free(&raw);
            ow_lsock_close(fd);
            return OW_NET_ERR_IO;
        }
    }
    ow_lsock_close(fd);

    if (!headers_parsed || raw.data == NULL || raw.len < parsed_body_off) {
        db_free(&raw);
        return OW_NET_ERR_IO;
    }
    if (out_status != NULL) *out_status = parsed_status;

    {
        size_t body_len = raw.len - parsed_body_off;
        memset(&decoded, 0, sizeof(decoded));
        decoded.limit = lim;
        if (parsed_status == 204u || parsed_status == 304u ||
            (parsed_status >= 100u && parsed_status < 200u) ||
            strcmp(method, "HEAD") == 0) {
            /* No response body expected */
        } else if (is_chunked) {
            rc = decode_chunked_body(raw.data + parsed_body_off, body_len, &decoded);
            if (rc != OW_NET_OK) {
                db_free(&raw);
                db_free(&decoded);
                return rc;
            }
        } else {
            if (has_cl) {
                if (body_len < expected_cl) {
                    /* Premature EOF: reject truncated body cleanly */
                    db_free(&raw);
                    return OW_NET_ERR_IO;
                }
                body_len = expected_cl;
            }
            if (body_len > lim) {
                db_free(&raw);
                return OW_NET_ERR_SECURITY;
            }
            if (!db_append(&decoded, raw.data + parsed_body_off, body_len)) {
                int err = decoded.overflow ? OW_NET_ERR_SECURITY : OW_NET_ERR_NOMEM;
                db_free(&raw);
                db_free(&decoded);
                return err;
            }
        }
        db_free(&raw);

        if (out_body != NULL) {
            if (decoded.data == NULL) {
                decoded.data = (uint8_t *)calloc(1u, 1u);
                if (decoded.data == NULL) return OW_NET_ERR_NOMEM;
            }
            *out_body = decoded.data;
            if (out_len != NULL) *out_len = decoded.len;
        } else {
            db_free(&decoded);
        }
        return OW_NET_OK;
    }
}

#if !defined(OW_HAVE_CURL) || !OW_HAVE_CURL
int ow_lobby_http_request(const char *url, const char *method,
                          const char *extra_header_name, const char *extra_header_val,
                          const uint8_t *req_body, size_t req_len,
                          uint32_t timeout_ms, size_t max_resp_bytes,
                          uint32_t *out_status, uint8_t **out_body, size_t *out_len)
{
    return ow_lobby_http_request_socket(url, method, extra_header_name, extra_header_val,
                                        req_body, req_len, timeout_ms, max_resp_bytes,
                                        out_status, out_body, out_len);
}
#endif

/* ---------------------------------------------------------------------------
 * Atomic File & Directory Helpers for Mission Download
 * --------------------------------------------------------------------------- */

int ow_lobby_make_dir(const char *dir)
{
    char tmp[512];
    size_t len, i;
    if (dir == NULL || dir[0] == '\0') return OW_NET_ERR_INVALID;
    len = strlen(dir);
    if (len >= sizeof(tmp)) return OW_NET_ERR_INVALID;
    memcpy(tmp, dir, len + 1u);

    for (i = 1u; i <= len; i++) {
        if (tmp[i] == '/' || tmp[i] == '\\' || tmp[i] == '\0') {
            char saved = tmp[i];
            if (i == 2u && tmp[1] == ':') continue;
            tmp[i] = '\0';
#if defined(_WIN32)
            if (_mkdir(tmp) != 0 && errno != EEXIST) {
                DWORD attr = GetFileAttributesA(tmp);
                if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
                    return OW_NET_ERR_IO;
                }
            }
#else
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
                struct stat sb;
                if (stat(tmp, &sb) != 0 || !S_ISDIR(sb.st_mode)) {
                    return OW_NET_ERR_IO;
                }
            }
#endif
            tmp[i] = saved;
        }
    }
    return OW_NET_OK;
}

static int lobby_check_dir_nosymlink(const char *dir)
{
#if defined(_WIN32)
    DWORD attr = GetFileAttributesA(dir);
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        return OW_NET_ERR_IO;
    }
    if ((attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) {
        return OW_NET_ERR_SECURITY;
    }
    return OW_NET_OK;
#else
    struct stat lsb;
    if (lstat(dir, &lsb) != 0) return OW_NET_ERR_IO;
    if (S_ISLNK(lsb.st_mode)) return OW_NET_ERR_SECURITY;
    if (!S_ISDIR(lsb.st_mode)) return OW_NET_ERR_IO;
    return OW_NET_OK;
#endif
}

static int lobby_check_target_nosymlink(const char *final_path)
{
#if defined(_WIN32)
    DWORD attr = GetFileAttributesA(final_path);
    if (attr != INVALID_FILE_ATTRIBUTES) {
        if ((attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0u ||
            (attr & FILE_ATTRIBUTE_DIRECTORY) != 0u) {
            return OW_NET_ERR_SECURITY;
        }
    }
    return OW_NET_OK;
#else
    struct stat lsb;
    if (lstat(final_path, &lsb) == 0) {
        if (S_ISLNK(lsb.st_mode) || !S_ISREG(lsb.st_mode)) {
            return OW_NET_ERR_SECURITY;
        }
    }
    return OW_NET_OK;
#endif
}

static int lobby_write_atomic(const char *dir, const char *filename,
                              const uint8_t *data, size_t len,
                              char *out_path, size_t out_cap)
{
    static uint32_t g_tmp_seq = 0u;
    char final_path[512];
    char tmp_path[576];
    size_t dlen;
    int has_sep;
    int n;
    int attempt;
    int rc;

    if (ow_lobby_make_dir(dir) != OW_NET_OK) return OW_NET_ERR_IO;
    rc = lobby_check_dir_nosymlink(dir);
    if (rc != OW_NET_OK) return rc;
    dlen = strlen(dir);
    has_sep = (dlen > 0u && (dir[dlen - 1u] == '/' || dir[dlen - 1u] == '\\'));
    n = snprintf(final_path, sizeof(final_path), "%s%s%s", dir, has_sep ? "" : "/", filename);
    if (n < 0 || (size_t)n >= sizeof(final_path)) return OW_NET_ERR_INVALID;
    rc = lobby_check_target_nosymlink(final_path);
    if (rc != OW_NET_OK) return rc;

#if defined(_WIN32)
    for (attempt = 0; attempt < 32; attempt++) {
        HANDLE h;
        size_t off = 0u;
        uint32_t seq = ++g_tmp_seq;
        n = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.%lu.%u",
                     final_path, (unsigned long)GetCurrentProcessId(), (unsigned)seq);
        if (n < 0 || (size_t)n >= sizeof(tmp_path)) return OW_NET_ERR_INVALID;
        h = CreateFileA(tmp_path, GENERIC_WRITE, 0u, NULL, CREATE_NEW,
                        FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_FILE_EXISTS) continue;
            return OW_NET_ERR_IO;
        }
        while (off < len) {
            DWORD chunk = (len - off > 65536u) ? 65536u : (DWORD)(len - off);
            DWORD nw = 0u;
            if (!WriteFile(h, data + off, chunk, &nw, NULL) || nw == 0u) {
                CloseHandle(h);
                (void)DeleteFileA(tmp_path);
                return OW_NET_ERR_IO;
            }
            off += (size_t)nw;
        }
        if (!FlushFileBuffers(h) || !CloseHandle(h)) {
            (void)DeleteFileA(tmp_path);
            return OW_NET_ERR_IO;
        }
        if (lobby_check_dir_nosymlink(dir) != OW_NET_OK ||
            lobby_check_target_nosymlink(final_path) != OW_NET_OK) {
            (void)DeleteFileA(tmp_path);
            return OW_NET_ERR_SECURITY;
        }
        if (!MoveFileExA(tmp_path, final_path,
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            (void)DeleteFileA(tmp_path);
            return OW_NET_ERR_IO;
        }
        if (lobby_check_target_nosymlink(final_path) != OW_NET_OK) {
            return OW_NET_ERR_SECURITY;
        }
        copy_cstr(out_path, out_cap, final_path);
        return OW_NET_OK;
    }
    return OW_NET_ERR_IO;
#else
    for (attempt = 0; attempt < 32; attempt++) {
        int fd;
        size_t off = 0u;
        uint32_t seq = ++g_tmp_seq;
        n = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.%lu.%u",
                     final_path, (unsigned long)getpid(), (unsigned)seq);
        if (n < 0 || (size_t)n >= sizeof(tmp_path)) return OW_NET_ERR_INVALID;
        fd = open(tmp_path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, (mode_t)0600);
        if (fd < 0) {
            if (errno == EEXIST) continue;
            return OW_NET_ERR_IO;
        }
        while (off < len) {
            ssize_t nw = write(fd, data + off, len - off);
            if (nw < 0) {
                if (errno == EINTR) continue;
                (void)close(fd);
                (void)unlink(tmp_path);
                return OW_NET_ERR_IO;
            }
            if (nw == 0) {
                (void)close(fd);
                (void)unlink(tmp_path);
                return OW_NET_ERR_IO;
            }
            off += (size_t)nw;
        }
        if (fsync(fd) != 0 || close(fd) != 0) {
            (void)unlink(tmp_path);
            return OW_NET_ERR_IO;
        }
        if (lobby_check_dir_nosymlink(dir) != OW_NET_OK ||
            lobby_check_target_nosymlink(final_path) != OW_NET_OK) {
            (void)unlink(tmp_path);
            return OW_NET_ERR_SECURITY;
        }
        if (rename(tmp_path, final_path) != 0) {
            (void)unlink(tmp_path);
            return OW_NET_ERR_IO;
        }
        if (lobby_check_target_nosymlink(final_path) != OW_NET_OK) {
            return OW_NET_ERR_SECURITY;
        }
        copy_cstr(out_path, out_cap, final_path);
        return OW_NET_OK;
    }
    return OW_NET_ERR_IO;
#endif
}

/* ---------------------------------------------------------------------------
 * Public Dropzone Lobby API (src/standalone/ow_net_proto.h)
 * --------------------------------------------------------------------------- */

int ow_lobby_list_rooms_json(const char *lobby_url, char *out_buf, size_t out_cap)
{
    char url[512];
    uint32_t status = 0u;
    uint8_t *body = NULL;
    size_t blen = 0u;
    int rc;

    if (out_buf != NULL && out_cap > 0u) out_buf[0] = '\0';
    if (out_buf == NULL || out_cap < 16u) return OW_NET_ERR_INVALID;
    rc = build_lobby_url(lobby_url, "/api/v1/rooms", url, sizeof(url));
    if (rc != OW_NET_OK) return rc;

    rc = ow_lobby_http_request(url, "GET", NULL, NULL, NULL, 0u,
                               OW_LOBBY_DEFAULT_TIMEOUT_MS, OW_LOBBY_MAX_JSON_BYTES,
                               &status, &body, &blen);
    if (rc != OW_NET_OK) return rc;
    if (status != 200u || body == NULL || blen >= out_cap) {
        free(body);
        return (status == 404u) ? OW_NET_ERR_NOT_FOUND : OW_NET_ERR_IO;
    }
    memcpy(out_buf, body, blen);
    out_buf[blen] = '\0';
    free(body);
    return OW_NET_OK;
}

int ow_lobby_list_games(const char *lobby_url, const char *room_opt,
                        ow_lobby_game_info *out_games, uint32_t max_games,
                        uint32_t *out_count)
{
    char suffix[192];
    char url[512];
    uint32_t status = 0u;
    uint8_t *body = NULL;
    size_t blen = 0u;
    const char *arr;
    const char *p;
    uint32_t count = 0u;
    int rc;

    if (out_count != NULL) *out_count = 0u;
    if (room_opt != NULL && room_opt[0] != '\0') {
        int sn;
        if (!validate_token_segment(room_opt)) return OW_NET_ERR_SECURITY;
        sn = snprintf(suffix, sizeof(suffix), "/api/v1/games?room=%s", room_opt);
        if (sn < 0 || (size_t)sn >= sizeof(suffix)) return OW_NET_ERR_INVALID;
    } else {
        copy_cstr(suffix, sizeof(suffix), "/api/v1/games");
    }

    rc = build_lobby_url(lobby_url, suffix, url, sizeof(url));
    if (rc != OW_NET_OK) return rc;

    rc = ow_lobby_http_request(url, "GET", NULL, NULL, NULL, 0u,
                               OW_LOBBY_DEFAULT_TIMEOUT_MS, OW_LOBBY_MAX_JSON_BYTES,
                               &status, &body, &blen);
    if (rc != OW_NET_OK) return rc;
    if (status != 200u || body == NULL) {
        free(body);
        return (status == 404u) ? OW_NET_ERR_NOT_FOUND : OW_NET_ERR_IO;
    }

    arr = j_obj_find((const char *)body, "games");
    if (arr == NULL || *arr != '[') {
        free(body);
        return OW_NET_ERR_IO;
    }

    p = arr + 1;
    while (*p != '\0') {
        p = j_ws(p);
        if (*p == ']') break;
        if (*p == ',') { p++; continue; }
        if (*p == '{') {
            if (out_games != NULL && count < max_games) {
                ow_lobby_game_info *g = &out_games[count];
                uint64_t uval = 0u;
                int bval = 0;
                const char *cm_obj;
                memset(g, 0, sizeof(*g));
                (void)j_obj_get_str(p, "id", g->id, sizeof(g->id));
                (void)j_obj_get_str(p, "room_id", g->room, sizeof(g->room));
                (void)j_obj_get_str(p, "name", g->name, sizeof(g->name));
                (void)j_obj_get_str(p, "host_callsign", g->host_callsign, sizeof(g->host_callsign));
                (void)j_obj_get_str(p, "mission", g->mission, sizeof(g->mission));
                (void)j_obj_get_str(p, "mode", g->mode, sizeof(g->mode));
                (void)j_obj_get_str(p, "signaling_mode", g->signaling_mode, sizeof(g->signaling_mode));
                {
                    char raw_sig[256];
                    raw_sig[0] = '\0';
                    if (j_obj_get_str(p, "signal_url", raw_sig, sizeof(raw_sig)) && raw_sig[0] != '\0') {
                        if (ci_eq_str(g->signaling_mode, "relay")) {
                            (void)pin_url_to_lobby_origin(lobby_url, raw_sig,
                                                          g->signal_url, sizeof(g->signal_url));
                        } else if (validate_http_url(raw_sig) == OW_NET_OK &&
                                   (url_host_is_private_or_loopback(lobby_url) ||
                                    !url_host_is_private_or_loopback(raw_sig))) {
                            copy_cstr(g->signal_url, sizeof(g->signal_url), raw_sig);
                        }
                    }
                }
                if (j_obj_get_u64(p, "cur_players", &uval)) g->cur_players = (uint32_t)uval;
                if (j_obj_get_u64(p, "max_players", &uval)) g->max_players = (uint32_t)uval;
                if (j_obj_get_bool(p, "has_password", &bval)) g->has_password = bval;
                {
                    char how[16] = "";
                    (void)j_obj_get_str(p, "status", how, sizeof how);
                    g->playing = strcmp(how, "in_progress") == 0;
                }
                cm_obj = j_obj_find(p, "custom_mission");
                if (cm_obj != NULL && *cm_obj == '{') {
                    char cm_url[256];
                    char pinned[256];
                    cm_url[0] = '\0';
                    if (j_obj_get_str(cm_obj, "url", cm_url, sizeof(cm_url)) && cm_url[0] != '\0') {
                        if (pin_url_to_lobby_origin(lobby_url, cm_url, pinned, sizeof(pinned)) == OW_NET_OK &&
                            ow_net_http_validate_pinned_mission_url(pinned, lobby_url, NULL, 0u) == OW_NET_OK) {
                            copy_cstr(g->custom_mission_url, sizeof(g->custom_mission_url), pinned);
                        }
                    }
                }
            }
            count++;
            p = j_skip_val(p);
        } else {
            p = j_skip_val(p);
        }
    }

    free(body);
    if (out_count != NULL) {
        *out_count = (max_games > 0u && count > max_games) ? max_games : count;
    }
    return OW_NET_OK;
}

int ow_lobby_create_game(const char *lobby_url, const ow_lobby_create_req *req,
                         ow_lobby_created_game *out_created)
{
    char url[512];
    ow_dbuf payload;
    uint32_t status = 0u;
    uint8_t *body = NULL;
    size_t blen = 0u;
    uint32_t max_p;
    const char *game_obj;
    int rc;

    if (out_created != NULL) memset(out_created, 0, sizeof(*out_created));
    if (req == NULL || req->name == NULL || req->name[0] == '\0' ||
        req->mission == NULL || req->mission[0] == '\0') {
        return OW_NET_ERR_INVALID;
    }

    rc = build_lobby_url(lobby_url, "/api/v1/games", url, sizeof(url));
    if (rc != OW_NET_OK) return rc;

    max_p = req->max_players;
    if (max_p < 2u) max_p = 4u;
    if (max_p > OW_NET_MAX_PEERS) max_p = OW_NET_MAX_PEERS;

    memset(&payload, 0, sizeof(payload));
    payload.limit = 4096u;
    db_puts(&payload, "{\"guid\":");
    db_put_json_str(&payload, OW_OUTWARS_APP_GUID_STR);
    db_puts(&payload, ",\"room_id\":");
    db_put_json_str(&payload, (req->room != NULL && req->room[0] != '\0') ? req->room : "drop-bay-alpha");
    db_puts(&payload, ",\"name\":");
    db_put_json_str(&payload, req->name);
    db_puts(&payload, ",\"host_callsign\":");
    db_put_json_str(&payload, (req->host_callsign != NULL && req->host_callsign[0] != '\0') ? req->host_callsign : "Pilot");
    db_puts(&payload, ",\"mission\":");
    db_put_json_str(&payload, req->mission);
    if (req->mode != NULL && req->mode[0] != '\0') {
        db_puts(&payload, ",\"mode\":");
        db_put_json_str(&payload, req->mode);
    }
    if (req->password != NULL && req->password[0] != '\0') {
        db_puts(&payload, ",\"password\":");
        db_put_json_str(&payload, req->password);
    }
    db_puts(&payload, ",\"signaling_mode\":");
    db_put_json_str(&payload, (req->signaling_mode != NULL && req->signaling_mode[0] != '\0') ? req->signaling_mode : "relay");
    if (req->direct_signal_url != NULL && req->direct_signal_url[0] != '\0') {
        db_puts(&payload, ",\"direct_signal_url\":");
        db_put_json_str(&payload, req->direct_signal_url);
    }
    {
        char num[32];
        (void)snprintf(num, sizeof(num), ",\"max_players\":%u}", (unsigned)max_p);
        db_puts(&payload, num);
    }
    if (payload.oom || payload.overflow || payload.data == NULL) {
        db_free(&payload);
        return OW_NET_ERR_NOMEM;
    }

    rc = ow_lobby_http_request(url, "POST", NULL, NULL, payload.data, payload.len,
                               OW_LOBBY_DEFAULT_TIMEOUT_MS, OW_LOBBY_MAX_JSON_BYTES,
                               &status, &body, &blen);
    db_free(&payload);
    if (rc != OW_NET_OK) return rc;
    if ((status != 201u && status != 200u) || body == NULL) {
        free(body);
        if (status == 403u || status == 401u) return OW_NET_ERR_AUTH;
        if (status == 404u) return OW_NET_ERR_NOT_FOUND;
        if (status == 503u) return OW_NET_ERR_FULL;
        return OW_NET_ERR_IO;
    }

    if (out_created != NULL) {
        char raw_poll[256] = "";
        char raw_ans[256] = "";
        char raw_sig[256] = "";
        int is_relay = (req->signaling_mode == NULL || req->signaling_mode[0] == '\0' ||
                        ci_eq_str(req->signaling_mode, "relay"));

        (void)j_obj_get_str((const char *)body, "host_token",
                            out_created->host_token, sizeof(out_created->host_token));
        (void)j_obj_get_str((const char *)body, "poll_offers_url", raw_poll, sizeof(raw_poll));
        (void)j_obj_get_str((const char *)body, "answer_url", raw_ans, sizeof(raw_ans));
        game_obj = j_obj_find((const char *)body, "game");
        if (game_obj != NULL && *game_obj == '{') {
            (void)j_obj_get_str(game_obj, "id",
                                out_created->game_id, sizeof(out_created->game_id));
            (void)j_obj_get_str(game_obj, "signal_url", raw_sig, sizeof(raw_sig));
        }
        if (out_created->game_id[0] == '\0' || out_created->host_token[0] == '\0' ||
            !validate_token_segment(out_created->game_id)) {
            memset(out_created, 0, sizeof(*out_created));
            free(body);
            return OW_NET_ERR_IO;
        }
        /* Pin relay poll/answer URLs strictly to configured lobby_url origin so an
         * untrusted lobby cannot steer host polling or leak X-Host-Token off-origin. */
        if (raw_poll[0] != '\0') {
            if (pin_url_to_lobby_origin(lobby_url, raw_poll,
                                        out_created->poll_offers_url,
                                        sizeof(out_created->poll_offers_url)) != OW_NET_OK) {
                memset(out_created, 0, sizeof(*out_created));
                free(body);
                return OW_NET_ERR_SECURITY;
            }
        }
        if (raw_ans[0] != '\0') {
            if (pin_url_to_lobby_origin(lobby_url, raw_ans,
                                        out_created->answer_url,
                                        sizeof(out_created->answer_url)) != OW_NET_OK) {
                memset(out_created, 0, sizeof(*out_created));
                free(body);
                return OW_NET_ERR_SECURITY;
            }
        }
        if (is_relay && (out_created->poll_offers_url[0] == '\0' || out_created->answer_url[0] == '\0')) {
            memset(out_created, 0, sizeof(*out_created));
            free(body);
            return OW_NET_ERR_SECURITY;
        }
        if (raw_sig[0] != '\0') {
            if (is_relay) {
                if (pin_url_to_lobby_origin(lobby_url, raw_sig,
                                            out_created->signal_url,
                                            sizeof(out_created->signal_url)) != OW_NET_OK) {
                    memset(out_created, 0, sizeof(*out_created));
                    free(body);
                    return OW_NET_ERR_SECURITY;
                }
            } else if (validate_http_url(raw_sig) == OW_NET_OK) {
                copy_cstr(out_created->signal_url, sizeof(out_created->signal_url), raw_sig);
            }
        }
    }

    free(body);
    return OW_NET_OK;
}

int ow_lobby_heartbeat_game(const char *lobby_url, const char *game_id,
                            const char *host_token, uint32_t cur_players)
{
    ow_lobby_update what;
    memset(&what, 0, sizeof(what));
    what.players = cur_players ? cur_players : 1u;
    what.playing = -1;
    return ow_lobby_update_game(lobby_url, game_id, host_token, &what);
}

int ow_lobby_update_game(const char *lobby_url, const char *game_id,
                         const char *host_token, const ow_lobby_update *what)
{
    char suffix[160];
    char url[512];
    char json_body[512];
    ow_json_out w;
    uint32_t status = 0u;
    int rc;

    if (what == NULL || !validate_token_segment(game_id) || host_token == NULL || host_token[0] == '\0') {
        return OW_NET_ERR_INVALID;
    }
    {
        int sn = snprintf(suffix, sizeof(suffix), "/api/v1/games/%s/heartbeat", game_id);
        if (sn < 0 || (size_t)sn >= sizeof(suffix)) return OW_NET_ERR_INVALID;
    }
    rc = build_lobby_url(lobby_url, suffix, url, sizeof(url));
    if (rc != OW_NET_OK) return rc;

    ow_json_begin(&w, json_body, sizeof(json_body));
    ow_json_raw(&w, "{\"cur_players\":");
    ow_json_int(&w, (long)what->players);
    if (what->max_players >= 2u) {
        ow_json_raw(&w, ",\"max_players\":");
        ow_json_int(&w, (long)what->max_players);
    }
    if (what->mission != NULL && what->mission[0] != '\0') {
        ow_json_raw(&w, ",\"mission\":");
        ow_json_str(&w, what->mission);
    }
    if (what->mode != NULL && what->mode[0] != '\0') {
        ow_json_raw(&w, ",\"mode\":");
        ow_json_str(&w, what->mode);
    }
    if (what->playing >= 0) /* the lobby itself says when it is full */
        ow_json_raw(&w, what->playing ? ",\"status\":\"in_progress\"" : ",\"status\":\"open\"");
    ow_json_raw(&w, "}");
    if (w.overflow) return OW_NET_ERR_INVALID;
    rc = ow_lobby_http_request(url, "POST", "X-Host-Token", host_token,
                               (const uint8_t *)json_body, w.pos,
                               OW_LOBBY_DEFAULT_TIMEOUT_MS, 16384u,
                               &status, NULL, NULL);
    if (rc != OW_NET_OK) return rc;
    if (status == 401u || status == 403u) return OW_NET_ERR_AUTH;
    if (status == 404u) return OW_NET_ERR_NOT_FOUND;
    return (status == 200u) ? OW_NET_OK : OW_NET_ERR_IO;
}

int ow_lobby_close_game(const char *lobby_url, const char *game_id,
                        const char *host_token)
{
    char suffix[160];
    char url[512];
    uint32_t status = 0u;
    int rc;

    if (!validate_token_segment(game_id) || host_token == NULL || host_token[0] == '\0') {
        return OW_NET_ERR_INVALID;
    }
    {
        int sn = snprintf(suffix, sizeof(suffix), "/api/v1/games/%s", game_id);
        if (sn < 0 || (size_t)sn >= sizeof(suffix)) return OW_NET_ERR_INVALID;
    }
    rc = build_lobby_url(lobby_url, suffix, url, sizeof(url));
    if (rc != OW_NET_OK) return rc;

    rc = ow_lobby_http_request(url, "DELETE", "X-Host-Token", host_token,
                               NULL, 0u, OW_LOBBY_DEFAULT_TIMEOUT_MS, 16384u,
                               &status, NULL, NULL);
    if (rc != OW_NET_OK) return rc;
    if (status == 401u || status == 403u) return OW_NET_ERR_AUTH;
    if (status == 404u) return OW_NET_ERR_NOT_FOUND;
    return (status == 204u || status == 200u) ? OW_NET_OK : OW_NET_ERR_IO;
}

int ow_lobby_list_missions(const char *lobby_url,
                           ow_lobby_mission_info *out_missions, uint32_t max_missions,
                           uint32_t *out_count)
{
    char url[512];
    uint32_t status = 0u;
    uint8_t *body = NULL;
    size_t blen = 0u;
    const char *arr;
    const char *p;
    uint32_t count = 0u;
    int rc;

    if (out_count != NULL) *out_count = 0u;
    rc = build_lobby_url(lobby_url, "/api/v1/missions", url, sizeof(url));
    if (rc != OW_NET_OK) return rc;

    rc = ow_lobby_http_request(url, "GET", NULL, NULL, NULL, 0u,
                               OW_LOBBY_DEFAULT_TIMEOUT_MS, OW_LOBBY_MAX_JSON_BYTES,
                               &status, &body, &blen);
    if (rc != OW_NET_OK) return rc;
    if (status != 200u || body == NULL) {
        free(body);
        return OW_NET_ERR_IO;
    }

    arr = j_obj_find((const char *)body, "missions");
    if (arr == NULL || *arr != '[') {
        free(body);
        return OW_NET_ERR_IO;
    }

    p = arr + 1;
    while (*p != '\0') {
        p = j_ws(p);
        if (*p == ']') break;
        if (*p == ',') { p++; continue; }
        if (*p == '{') {
            if (out_missions != NULL && count < max_missions) {
                ow_lobby_mission_info *m = &out_missions[count];
                char rel_url[256];
                uint64_t sz = 0u;
                memset(m, 0, sizeof(*m));
                (void)j_obj_get_str(p, "name", m->name, sizeof(m->name));
                (void)j_obj_get_str(p, "version", m->version, sizeof(m->version));
                (void)j_obj_get_str(p, "sha256", m->sha256, sizeof(m->sha256));
                if (j_obj_get_u64(p, "size_bytes", &sz)) m->size_bytes = sz;
                rel_url[0] = '\0';
                if (j_obj_get_str(p, "url", rel_url, sizeof(rel_url)) && rel_url[0] != '\0') {
                    char pinned[256];
                    if (pin_url_to_lobby_origin(lobby_url, rel_url, pinned, sizeof(pinned)) == OW_NET_OK &&
                        ow_net_http_validate_pinned_mission_url(pinned, lobby_url, NULL, 0u) == OW_NET_OK) {
                        copy_cstr(m->download_url, sizeof(m->download_url), pinned);
                    }
                }
            }
            count++;
            p = j_skip_val(p);
        } else {
            p = j_skip_val(p);
        }
    }

    free(body);
    if (out_count != NULL) {
        *out_count = (max_missions > 0u && count > max_missions) ? max_missions : count;
    }
    return OW_NET_OK;
}

int ow_lobby_download_mission_verified(const char *lobby_url, const char *mission_name,
                                       const char *expected_sha256_opt,
                                       const char *dest_dir,
                                       char *out_saved_path, size_t out_cap)
{
    char lobby_origin[320];
    char clean_name[128];
    char url[512];
    uint32_t status = 0u;
    uint8_t *body = NULL;
    size_t blen = 0u;
    ow_mis_mission *parsed_mis = NULL;
    int rc;

    if (out_saved_path != NULL && out_cap > 0u) out_saved_path[0] = '\0';
    if (mission_name == NULL || mission_name[0] == '\0' ||
        dest_dir == NULL || dest_dir[0] == '\0') {
        return OW_NET_ERR_INVALID;
    }
    if (lobby_url == NULL || lobby_url[0] == '\0' ||
        ow_net_http_extract_origin(lobby_url, lobby_origin, sizeof(lobby_origin)) != OW_NET_OK) {
        return OW_NET_ERR_SECURITY;
    }

    if (starts_with_ci(mission_name, "http://") || starts_with_ci(mission_name, "https://")) {
        /* Strictly pin full URL to configured lobby origin + /mission/<flat_name>.mis */
        rc = ow_net_http_validate_pinned_mission_url(mission_name, lobby_origin,
                                                     clean_name, sizeof(clean_name));
        if (rc != OW_NET_OK) return OW_NET_ERR_SECURITY;
        if (strlen(mission_name) >= sizeof(url)) return OW_NET_ERR_INVALID;
        copy_cstr(url, sizeof(url), mission_name);
    } else {
        int sn;
        if (strstr(mission_name, "://") != NULL) return OW_NET_ERR_SECURITY;
        if (!ends_with_ci(mission_name, ".mis")) {
            int n = snprintf(clean_name, sizeof(clean_name), "%s.mis", mission_name);
            if (n < 0 || (size_t)n >= sizeof(clean_name)) return OW_NET_ERR_SECURITY;
        } else {
            if (strlen(mission_name) >= sizeof(clean_name)) return OW_NET_ERR_SECURITY;
            copy_cstr(clean_name, sizeof(clean_name), mission_name);
        }
        if (validate_flat_mis_name(clean_name) != OW_NET_OK) return OW_NET_ERR_SECURITY;
        sn = snprintf(url, sizeof(url), "%s/mission/%s", lobby_origin, clean_name);
        if (sn < 0 || (size_t)sn >= sizeof(url)) return OW_NET_ERR_INVALID;
    }

    /* Block shadowing / overwriting retail stock Outwars missions. */
    if (ow_net_http_is_stock_mission_name(clean_name)) {
        return OW_NET_ERR_SECURITY;
    }

    rc = ow_lobby_http_request(url, "GET", NULL, NULL, NULL, 0u,
                               OW_LOBBY_DEFAULT_TIMEOUT_MS, OW_NET_MAX_MIS_BYTES,
                               &status, &body, &blen);
    if (rc != OW_NET_OK) return rc;
    if (status == 404u) {
        free(body);
        return OW_NET_ERR_NOT_FOUND;
    }
    if (status == 403u || status == 400u) {
        free(body);
        return OW_NET_ERR_SECURITY;
    }
    if (status != 200u || body == NULL) {
        free(body);
        return OW_NET_ERR_IO;
    }

    /* Validate exact Outwars .MIS Pascal v1.8 / v1.9 magic & size cap */
    if (blen < OW_LOBBY_MIS_HDR_LEN || blen > OW_NET_MAX_MIS_BYTES ||
        (memcmp(body, k_lobby_mis_v18, OW_LOBBY_MIS_HDR_LEN) != 0 &&
         memcmp(body, k_lobby_mis_v19, OW_LOBBY_MIS_HDR_LEN) != 0)) {
        free(body);
        return OW_NET_ERR_SECURITY;
    }

    /* Verify Dropzone SHA-256 digest when supplied */
    if (expected_sha256_opt != NULL && expected_sha256_opt[0] != '\0') {
        char got_sha[OW_SHA256_HEX_SIZE];
        ow_sha256_hex(body, blen, got_sha);
        if (strlen(expected_sha256_opt) != 64u || !ci_eq_str(got_sha, expected_sha256_opt)) {
            free(body);
            return OW_NET_ERR_SECURITY;
        }
    }

    /* Run full structural ow_mis_parse validation before writing to disk */
    parsed_mis = (ow_mis_mission *)calloc(1u, sizeof(ow_mis_mission));
    if (parsed_mis == NULL) {
        free(body);
        return OW_NET_ERR_NOMEM;
    }
    if (ow_mis_parse(body, blen, parsed_mis) != 0) {
        free(parsed_mis);
        free(body);
        return OW_NET_ERR_SECURITY;
    }
    free(parsed_mis);

    rc = lobby_write_atomic(dest_dir, clean_name, body, blen, out_saved_path, out_cap);
    free(body);
    return rc;
}

int ow_lobby_download_mission(const char *lobby_url, const char *mission_name,
                              const char *dest_dir, char *out_saved_path, size_t out_cap)
{
    return ow_lobby_download_mission_verified(lobby_url, mission_name, NULL,
                                              dest_dir, out_saved_path, out_cap);
}

#endif /* __EMSCRIPTEN__ */

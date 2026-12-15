#if !defined(_WIN32)
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

#include "net/ow_net_http.h"

#include <ctype.h>
#include <errno.h>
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
#  include <winhttp.h>
#  include <direct.h>
#else
#  include <arpa/inet.h>
#  if defined(OW_HAVE_CURL) && OW_HAVE_CURL
#    include <curl/curl.h>
#  endif
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

#define OW_MIS_HEADER_LEN 21u
static const char k_mis_v18[OW_MIS_HEADER_LEN + 1u] = "\x14Mission Builder v1.8";
static const char k_mis_v19[OW_MIS_HEADER_LEN + 1u] = "\x14Mission Builder v1.9";

/* Retail Outwars stock .MIS filenames (11 netmisn/ + 27 misn/, matching lobby/src/mission.rs). */
static const char *const k_stock_retail_missions[] = {
    "anub1m.mis", "anub2m.mis", "anub3m.mis", "dead1m.mis", "dead2m.mis",
    "mikhal1m.mis", "oasis1m.mis", "oasis6m.mis", "rag2m.mis", "rag3m.mis", "rag4m.mis",
    "anub01.mis", "anub02.mis", "anub03.mis", "anub04.mis", "anub05.mis",
    "dead01.mis", "dead02.mis", "dead03.mis", "dead04.mis", "ia01.mis",
    "jug01.mis", "jug02.mis", "jug03.mis", "mik01.mis",
    "oasis1.mis", "oasis2.mis", "oasis3.mis", "oasis4.mis",
    "oasis5.mis", "oasis6.mis", "oasis7.mis",
    "rag01.mis", "rag02.mis", "rag03.mis", "rag04.mis", "rag05.mis", "rag06.mis"
};

static uint8_t ascii_lower_u8(uint8_t c)
{
    if (c >= (uint8_t)'A' && c <= (uint8_t)'Z') {
        return (uint8_t)(c + 0x20u);
    }
    return c;
}

static int ci_eq_str(const char *a, const char *b)
{
    if (a == NULL || b == NULL) {
        return 0;
    }
    while (*a != '\0' && *b != '\0') {
        if (ascii_lower_u8((uint8_t)*a) != ascii_lower_u8((uint8_t)*b)) {
            return 0;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0') ? 1 : 0;
}

static int ends_with_ci(const char *s, const char *suffix)
{
    size_t slen = strlen(s);
    size_t suflen = strlen(suffix);
    size_t i;
    if (slen < suflen) {
        return 0;
    }
    for (i = 0u; i < suflen; i++) {
        if (ascii_lower_u8((uint8_t)s[slen - suflen + i]) !=
            ascii_lower_u8((uint8_t)suffix[i])) {
            return 0;
        }
    }
    return 1;
}

static int starts_with_ci(const char *s, const char *prefix)
{
    size_t i;
    for (i = 0u; prefix[i] != '\0'; i++) {
        if (s[i] == '\0') {
            return 0;
        }
        if (ascii_lower_u8((uint8_t)s[i]) != ascii_lower_u8((uint8_t)prefix[i])) {
            return 0;
        }
    }
    return 1;
}

static int contains_ci(const char *hay, const char *needle)
{
    size_t hlen, nlen, i, j;
    if (hay == NULL || needle == NULL) {
        return 0;
    }
    hlen = strlen(hay);
    nlen = strlen(needle);
    if (nlen == 0u || hlen < nlen) {
        return 0;
    }
    for (i = 0u; i + nlen <= hlen; i++) {
        for (j = 0u; j < nlen; j++) {
            if (ascii_lower_u8((uint8_t)hay[i + j]) != ascii_lower_u8((uint8_t)needle[j])) {
                break;
            }
        }
        if (j == nlen) {
            return 1;
        }
    }
    return 0;
}

static int is_windows_dos_reserved_stem(const char *filename)
{
    char stem[16];
    size_t slen = 0u;
    const char *p = filename;

    if (p == NULL || *p == '\0') {
        return 0;
    }
    /* Windows treats any filename whose prefix before the first '.' matches a DOS
     * device name (after stripping trailing spaces/dots) as a reserved device. */
    while (*p != '\0' && *p != '.') {
        if (slen + 1u >= sizeof(stem)) {
            return 0; /* Longer than any DOS device name (max 4 chars: COM1..9, LPT1..9) */
        }
        stem[slen++] = (char)ascii_lower_u8((uint8_t)*p);
        p++;
    }
    while (slen > 0u && (stem[slen - 1u] == ' ' || stem[slen - 1u] == '.')) {
        slen--;
    }
    stem[slen] = '\0';

    if (strcmp(stem, "con") == 0 || strcmp(stem, "prn") == 0 ||
        strcmp(stem, "aux") == 0 || strcmp(stem, "nul") == 0) {
        return 1;
    }
    if (slen == 4u &&
        (strncmp(stem, "com", 3u) == 0 || strncmp(stem, "lpt", 3u) == 0) &&
        stem[3] >= '1' && stem[3] <= '9') {
        return 1;
    }
    return 0;
}

int ow_net_http_validate_mis_name(const char *dest_name)
{
    size_t len;
    size_t i;

    if (dest_name == NULL || dest_name[0] == '\0') {
        return OW_NET_ERR_SECURITY;
    }
    len = strlen(dest_name);
    if (len < 5u || len > 120u) {
        return OW_NET_ERR_SECURITY;
    }
    /* Must be a flat safe filename ending in .mis (case-insensitive). */
    if (dest_name[0] == '.' || dest_name[0] == '/' || dest_name[0] == '\\') {
        return OW_NET_ERR_SECURITY;
    }
    if (!ends_with_ci(dest_name, ".mis")) {
        return OW_NET_ERR_SECURITY;
    }
    if (is_windows_dos_reserved_stem(dest_name)) {
        return OW_NET_ERR_SECURITY;
    }
    for (i = 0u; i < len; i++) {
        unsigned char c = (unsigned char)dest_name[i];
        if (c <= 0x20u || c >= 0x7Fu) {
            return OW_NET_ERR_SECURITY;
        }
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|' || c == '%' ||
            c == '#' || c == '&' || c == ';' || c == '\'' || c == '@') {
            return OW_NET_ERR_SECURITY;
        }
        if (c == '.' && i + 1u < len && dest_name[i + 1u] == '.') {
            return OW_NET_ERR_SECURITY;
        }
    }
    return OW_NET_OK;
}

int ow_net_http_is_stock_mission_name(const char *name)
{
    char norm[136];
    size_t len;
    size_t i;

    if (name == NULL || name[0] == '\0') {
        return 0;
    }
    len = strlen(name);
    if (len + 5u >= sizeof(norm)) {
        return 0;
    }
    if (ends_with_ci(name, ".mis")) {
        memcpy(norm, name, len + 1u);
    } else {
        memcpy(norm, name, len);
        memcpy(norm + len, ".mis", 5u);
    }
    for (i = 0u; i < sizeof(k_stock_retail_missions) / sizeof(k_stock_retail_missions[0]); i++) {
        if (ci_eq_str(norm, k_stock_retail_missions[i])) {
            return 1;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Strict HTTP/HTTPS URL Parser, Origin Pinning & Private/Loopback IP Filter
 * --------------------------------------------------------------------------- */

typedef struct parsed_http_url {
    int      is_https;
    char     host[256]; /* lowercased, brackets stripped for IPv6 */
    int      is_ipv6;
    uint16_t port;      /* normalized: default 80 (http) / 443 (https) */
    char     path[512]; /* starts with '/', excludes query & fragment */
    int      has_query_or_frag;
} parsed_http_url;

static int parse_port_span(const char *start, const char *end, uint16_t *out_port)
{
    const char *q;
    char buf[16];
    size_t len;
    char *endp = NULL;
    unsigned long pl;

    if (start == NULL || end == NULL || start >= end || out_port == NULL) {
        return OW_NET_ERR_SECURITY;
    }
    len = (size_t)(end - start);
    if (len == 0u || len >= sizeof(buf)) {
        return OW_NET_ERR_SECURITY;
    }
    for (q = start; q < end; q++) {
        if (!isdigit((unsigned char)*q)) {
            return OW_NET_ERR_SECURITY;
        }
    }
    memcpy(buf, start, len);
    buf[len] = '\0';
    errno = 0;
    pl = strtoul(buf, &endp, 10);
    if (errno != 0 || endp != buf + len || pl == 0ul || pl > 65535ul) {
        return OW_NET_ERR_SECURITY;
    }
    *out_port = (uint16_t)pl;
    return OW_NET_OK;
}

static int parse_http_url_strict(const char *url, parsed_http_url *out)
{
    const char *p;
    const char *auth_end;
    const char *path_end;
    size_t i;
    size_t hlen;

    if (url == NULL || url[0] == '\0' || out == NULL) {
        return OW_NET_ERR_SECURITY;
    }
    memset(out, 0, sizeof(*out));

    if (starts_with_ci(url, "http://")) {
        out->is_https = 0;
        p = url + 7;
    } else if (starts_with_ci(url, "https://")) {
        out->is_https = 1;
        p = url + 8;
    } else {
        return OW_NET_ERR_SECURITY;
    }

    for (i = 0u; url[i] != '\0'; i++) {
        unsigned char c = (unsigned char)url[i];
        if (c <= 0x20u || c >= 0x7Fu || c == '\\') {
            return OW_NET_ERR_SECURITY;
        }
    }

    /* Reject percent-encoded traversal and path separators anywhere in URL. */
    if (contains_ci(url, "%2e%2e") || contains_ci(url, ".%2e") ||
        contains_ci(url, "%2e.") || contains_ci(url, "%2f") ||
        contains_ci(url, "%5c")) {
        return OW_NET_ERR_SECURITY;
    }

    auth_end = p;
    while (*auth_end != '\0' && *auth_end != '/' && *auth_end != '?' && *auth_end != '#') {
        /* Reject userinfo ('@') strictly (blocks http://127.0.0.1@evil.com/ bypasses). */
        if (*auth_end == '@') {
            return OW_NET_ERR_SECURITY;
        }
        auth_end++;
    }
    if (auth_end == p) {
        return OW_NET_ERR_SECURITY;
    }

    if (*p == '[') {
        const char *rb = (const char *)memchr(p, ']', (size_t)(auth_end - p));
        if (rb == NULL || rb == p + 1) {
            return OW_NET_ERR_SECURITY;
        }
        hlen = (size_t)(rb - (p + 1));
        if (hlen >= sizeof(out->host)) {
            return OW_NET_ERR_SECURITY;
        }
        for (i = 0u; i < hlen; i++) {
            char ch = (char)ascii_lower_u8((uint8_t)p[1u + i]);
            if (!isxdigit((unsigned char)ch) && ch != ':' && ch != '.') {
                return OW_NET_ERR_SECURITY;
            }
            out->host[i] = ch;
        }
        out->host[hlen] = '\0';
        out->is_ipv6 = 1;
        if (rb + 1 == auth_end) {
            out->port = out->is_https ? 443u : 80u;
        } else if (rb[1] == ':') {
            if (parse_port_span(rb + 2, auth_end, &out->port) != OW_NET_OK) {
                return OW_NET_ERR_SECURITY;
            }
        } else {
            return OW_NET_ERR_SECURITY;
        }
    } else {
        const char *colon = (const char *)memchr(p, ':', (size_t)(auth_end - p));
        if (colon != NULL) {
            if (memchr(colon + 1, ':', (size_t)(auth_end - (colon + 1))) != NULL) {
                return OW_NET_ERR_SECURITY; /* Unbracketed IPv6 or extra colon */
            }
            if (parse_port_span(colon + 1, auth_end, &out->port) != OW_NET_OK) {
                return OW_NET_ERR_SECURITY;
            }
            hlen = (size_t)(colon - p);
        } else {
            out->port = out->is_https ? 443u : 80u;
            hlen = (size_t)(auth_end - p);
        }
        if (hlen == 0u || hlen >= sizeof(out->host)) {
            return OW_NET_ERR_SECURITY;
        }
        for (i = 0u; i < hlen; i++) {
            unsigned char c = (unsigned char)p[i];
            if (!(isalnum(c) || c == '.' || c == '-')) {
                return OW_NET_ERR_SECURITY;
            }
            out->host[i] = (char)ascii_lower_u8(c);
        }
        out->host[hlen] = '\0';
    }

    if (*auth_end == '/') {
        path_end = auth_end;
        while (*path_end != '\0' && *path_end != '?' && *path_end != '#') {
            path_end++;
        }
        out->has_query_or_frag = (*path_end == '?' || *path_end == '#') ? 1 : 0;
        {
            size_t plen = (size_t)(path_end - auth_end);
            if (plen >= sizeof(out->path)) {
                return OW_NET_ERR_SECURITY;
            }
            memcpy(out->path, auth_end, plen);
            out->path[plen] = '\0';
        }
    } else {
        out->has_query_or_frag = (*auth_end == '?' || *auth_end == '#') ? 1 : 0;
        out->path[0] = '/';
        out->path[1] = '\0';
    }

    /* Reject any raw ".." path segment (handles /../, /.., /..?, /..#). */
    {
        const char *seg = out->path;
        while (*seg != '\0') {
            const char *sstart;
            size_t slen;
            while (*seg == '/') seg++;
            if (*seg == '\0') break;
            sstart = seg;
            while (*seg != '\0' && *seg != '/') seg++;
            slen = (size_t)(seg - sstart);
            if (slen == 2u && sstart[0] == '.' && sstart[1] == '.') {
                return OW_NET_ERR_SECURITY;
            }
        }
    }

    return OW_NET_OK;
}

static int is_exact_loopback_host(const char *host)
{
    if (host == NULL || host[0] == '\0') {
        return 0;
    }
    return (ci_eq_str(host, "127.0.0.1") ||
            ci_eq_str(host, "localhost") ||
            ci_eq_str(host, "::1")) ? 1 : 0;
}

static int ipv4_bytes_is_private_or_loopback(const uint8_t b[4])
{
    /* 0.0.0.0/8 (unspecified) */
    if (b[0] == 0u) return 1;
    /* 10.0.0.0/8 (RFC 1918) */
    if (b[0] == 10u) return 1;
    /* 100.64.0.0/10 (RFC 6598 CGNAT) */
    if (b[0] == 100u && (b[1] & 0xC0u) == 64u) return 1;
    /* 127.0.0.0/8 (loopback) */
    if (b[0] == 127u) return 1;
    /* 169.254.0.0/16 (link-local / cloud metadata) */
    if (b[0] == 169u && b[1] == 254u) return 1;
    /* 172.16.0.0/12 (RFC 1918) */
    if (b[0] == 172u && (b[1] & 0xF0u) == 16u) return 1;
    /* 192.0.0.0/24, 192.0.2.0/24, 192.168.0.0/16 */
    if (b[0] == 192u && b[1] == 168u) return 1;
    if (b[0] == 192u && b[1] == 0u && (b[2] == 0u || b[2] == 2u)) return 1;
    /* 198.18.0.0/15 (benchmarking) */
    if (b[0] == 198u && (b[1] == 18u || b[1] == 19u)) return 1;
    /* 224.0.0.0/4 (multicast) and 240.0.0.0/4 (reserved / broadcast) */
    if (b[0] >= 224u) return 1;
    return 0;
}

int ow_net_http_host_is_private_or_loopback(const char *host)
{
    struct in_addr v4;
    struct in6_addr v6;
    char clean[256];
    size_t len, i;
    int all_num_or_dot = 1;
    int all_hex_prefix = 0;

    if (host == NULL || host[0] == '\0') {
        return 1;
    }
    len = strlen(host);
    if (len >= sizeof(clean)) {
        return 1;
    }
    /* Strip optional surrounding brackets for IPv6 */
    if (host[0] == '[' && len >= 2u && host[len - 1u] == ']') {
        memcpy(clean, host + 1, len - 2u);
        clean[len - 2u] = '\0';
        len -= 2u;
    } else {
        memcpy(clean, host, len + 1u);
    }
    for (i = 0u; i < len; i++) {
        clean[i] = (char)ascii_lower_u8((uint8_t)clean[i]);
    }
    /* Strip trailing DNS root dot if present */
    while (len > 0u && clean[len - 1u] == '.') {
        clean[--len] = '\0';
    }
    if (len == 0u) {
        return 1;
    }

    if (strcmp(clean, "localhost") == 0 || ends_with_ci(clean, ".localhost") ||
        strcmp(clean, "ip6-localhost") == 0 || strcmp(clean, "ip6-loopback") == 0) {
        return 1;
    }

    if (inet_pton(AF_INET, clean, &v4) == 1) {
        uint8_t bytes[4];
        memcpy(bytes, &v4, 4u);
        return ipv4_bytes_is_private_or_loopback(bytes);
    }

    if (inet_pton(AF_INET6, clean, &v6) == 1) {
        const uint8_t *b = v6.s6_addr;
        int all_zero = 1;
        for (i = 0u; i < 16u; i++) {
            if (b[i] != 0u) {
                all_zero = 0;
                break;
            }
        }
        if (all_zero) return 1; /* :: */
        /* ::1 loopback */
        {
            int is_lo = 1;
            for (i = 0u; i < 15u; i++) {
                if (b[i] != 0u) { is_lo = 0; break; }
            }
            if (is_lo && b[15] == 1u) return 1;
        }
        /* IPv4-mapped ::ffff:a.b.c.d */
        {
            int is_v4m = 1;
            for (i = 0u; i < 10u; i++) {
                if (b[i] != 0u) { is_v4m = 0; break; }
            }
            if (is_v4m && b[10] == 0xFFu && b[11] == 0xFFu) {
                return ipv4_bytes_is_private_or_loopback(b + 12);
            }
        }
        /* fc00::/7 (ULA) */
        if ((b[0] & 0xFEu) == 0xFCu) return 1;
        /* fe80::/10 (link-local) */
        if (b[0] == 0xFEu && (b[1] & 0xC0u) == 0x80u) return 1;
        /* ff00::/8 (multicast) */
        if (b[0] == 0xFFu) return 1;
        return 0;
    }

    /* Block non-canonical numeric IP shorthand (e.g. 2130706433, 0x7f000001, 0177.0.0.1, 127.1). */
    for (i = 0u; i < len; i++) {
        unsigned char c = (unsigned char)clean[i];
        if (!isdigit(c) && c != '.') {
            all_num_or_dot = 0;
            break;
        }
    }
    if (all_num_or_dot) {
        return 1;
    }
    if (len > 2u && clean[0] == '0' && clean[1] == 'x') {
        all_hex_prefix = 1;
        for (i = 2u; i < len; i++) {
            if (!isxdigit((unsigned char)clean[i]) && clean[i] != '.') {
                all_hex_prefix = 0;
                break;
            }
        }
        if (all_hex_prefix) {
            return 1;
        }
    }

    return 0;
}

int ow_net_http_validate_url(const char *url)
{
    parsed_http_url parts;
    return parse_http_url_strict(url, &parts);
}

static int parse_url_or_endpoint_origin(const char *url_or_endpoint, parsed_http_url *out)
{
    char synth[512];
    if (url_or_endpoint == NULL || url_or_endpoint[0] == '\0' || out == NULL) {
        return OW_NET_ERR_SECURITY;
    }
    if (starts_with_ci(url_or_endpoint, "http://") ||
        starts_with_ci(url_or_endpoint, "https://")) {
        return parse_http_url_strict(url_or_endpoint, out);
    }
    if (strstr(url_or_endpoint, "://") != NULL) {
        return OW_NET_ERR_SECURITY; /* Non-HTTP(S) scheme */
    }
    {
        int n = snprintf(synth, sizeof(synth), "http://%s", url_or_endpoint);
        if (n < 0 || (size_t)n >= sizeof(synth)) {
            return OW_NET_ERR_SECURITY;
        }
    }
    return parse_http_url_strict(synth, out);
}

int ow_net_http_extract_origin(const char *url_or_endpoint,
                               char *out_origin, size_t out_cap)
{
    parsed_http_url p;
    int n;

    if (out_origin != NULL && out_cap > 0u) {
        out_origin[0] = '\0';
    }
    if (out_origin == NULL || out_cap < 16u) {
        return OW_NET_ERR_INVALID;
    }
    if (parse_url_or_endpoint_origin(url_or_endpoint, &p) != OW_NET_OK) {
        return OW_NET_ERR_SECURITY;
    }
    if (p.is_ipv6) {
        n = snprintf(out_origin, out_cap, "%s://[%s]:%u",
                     p.is_https ? "https" : "http", p.host, (unsigned)p.port);
    } else {
        n = snprintf(out_origin, out_cap, "%s://%s:%u",
                     p.is_https ? "https" : "http", p.host, (unsigned)p.port);
    }
    if (n < 0 || (size_t)n >= out_cap) {
        out_origin[0] = '\0';
        return OW_NET_ERR_INVALID;
    }
    return OW_NET_OK;
}

int ow_net_http_same_origin(const char *url_a, const char *url_b)
{
    parsed_http_url a, b;
    if (parse_url_or_endpoint_origin(url_a, &a) != OW_NET_OK) {
        return 0;
    }
    if (parse_url_or_endpoint_origin(url_b, &b) != OW_NET_OK) {
        return 0;
    }
    return (a.is_https == b.is_https &&
            a.port == b.port &&
            strcmp(a.host, b.host) == 0) ? 1 : 0;
}

int ow_net_http_validate_pinned_mission_url(const char *url,
                                            const char *allowed_origin,
                                            char *out_flat_name,
                                            size_t name_cap)
{
    parsed_http_url u, orig;
    const char *fname;

    if (out_flat_name != NULL && name_cap > 0u) {
        out_flat_name[0] = '\0';
    }
    if (url == NULL || allowed_origin == NULL || allowed_origin[0] == '\0') {
        return OW_NET_ERR_SECURITY;
    }
    if (parse_http_url_strict(url, &u) != OW_NET_OK) {
        return OW_NET_ERR_SECURITY;
    }
    if (parse_url_or_endpoint_origin(allowed_origin, &orig) != OW_NET_OK) {
        return OW_NET_ERR_SECURITY;
    }
    /* Reject private/loopback targets when configured origin is public. */
    if (!ow_net_http_host_is_private_or_loopback(orig.host) &&
        ow_net_http_host_is_private_or_loopback(u.host)) {
        return OW_NET_ERR_SECURITY;
    }
    /* Enforce exact scheme + host + port origin match. */
    if (u.is_https != orig.is_https || u.port != orig.port ||
        strcmp(u.host, orig.host) != 0) {
        return OW_NET_ERR_SECURITY;
    }
    /* Enforce exact path shape: /mission/<validated_flat_name>.mis with no query/fragment. */
    if (u.has_query_or_frag) {
        return OW_NET_ERR_SECURITY;
    }
    if (strncmp(u.path, "/mission/", 9u) != 0) {
        return OW_NET_ERR_SECURITY;
    }
    fname = u.path + 9;
    if (ow_net_http_validate_mis_name(fname) != OW_NET_OK) {
        return OW_NET_ERR_SECURITY;
    }
    if (out_flat_name != NULL && name_cap > 0u) {
        size_t flen = strlen(fname);
        if (flen >= name_cap) {
            return OW_NET_ERR_INVALID;
        }
        memcpy(out_flat_name, fname, flen + 1u);
    }
    return OW_NET_OK;
}

/* ---------------------------------------------------------------------------
 * Structural .MIS Binary Validation (mirrors ow_mis_parse in ow_formats.c)
 * --------------------------------------------------------------------------- */

typedef struct http_mis_reader {
    const uint8_t *data;
    size_t         size;
    size_t         pos;
} http_mis_reader;

static int hmr_take(http_mis_reader *r, size_t n, const uint8_t **out_ptr)
{
    if (n > r->size - r->pos) {
        return -1;
    }
    if (out_ptr != NULL) {
        *out_ptr = r->data + r->pos;
    }
    r->pos += n;
    return 0;
}

static int hmr_i32(http_mis_reader *r, int32_t *out)
{
    const uint8_t *p = NULL;
    uint32_t v;
    if (hmr_take(r, 4u, &p) != 0) return -1;
    v = ((uint32_t)p[0]) | ((uint32_t)p[1] << 8u) |
        ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
    if (out != NULL) *out = (int32_t)v;
    return 0;
}

static int hmr_skip_pstr(http_mis_reader *r)
{
    const uint8_t *p = NULL;
    if (hmr_take(r, 1u, &p) != 0) return -1;
    return hmr_take(r, (size_t)p[0], NULL);
}

static int validate_mis_structure(const uint8_t *data, size_t len)
{
    http_mis_reader r;
    int is_v19;
    int32_t count = 0;
    int32_t i;

    if (data == NULL || len < OW_MIS_HEADER_LEN || len > OW_NET_MAX_MIS_BYTES) {
        return OW_NET_ERR_SECURITY;
    }
    if (memcmp(data, k_mis_v19, OW_MIS_HEADER_LEN) == 0) {
        is_v19 = 1;
    } else if (memcmp(data, k_mis_v18, OW_MIS_HEADER_LEN) == 0) {
        is_v19 = 0;
    } else {
        return OW_NET_ERR_SECURITY;
    }

    r.data = data;
    r.size = len;
    r.pos  = OW_MIS_HEADER_LEN;

    /* Header fields matching ow_mis_parse (ow_formats.c:270-288) */
    if (hmr_skip_pstr(&r) != 0) return OW_NET_ERR_SECURITY; /* title */
    if (hmr_take(&r, 4u, NULL) != 0) return OW_NET_ERR_SECURITY; /* multiplayer */
    if (hmr_skip_pstr(&r) != 0) return OW_NET_ERR_SECURITY; /* default_codename */
    /* max_players(4) + game_type(4) + game_options(1) + tech_level(4) +
     * squadmates(12) + suit(4) + weapons(20) = 49 bytes */
    if (hmr_take(&r, 49u, NULL) != 0) return OW_NET_ERR_SECURITY;
    if (hmr_skip_pstr(&r) != 0) return OW_NET_ERR_SECURITY; /* environment_file */
    /* environment_id(2) + climate(4) + reserved_12(12) = 18 bytes */
    if (hmr_take(&r, 18u, NULL) != 0) return OW_NET_ERR_SECURITY;

    /* model_files */
    if (hmr_i32(&r, &count) != 0 || count < 0 || count > 10000) return OW_NET_ERR_SECURITY;
    for (i = 0; i < count; i++) {
        if (hmr_skip_pstr(&r) != 0 || hmr_take(&r, 2u, NULL) != 0) return OW_NET_ERR_SECURITY;
    }

    /* unit_files */
    if (hmr_i32(&r, &count) != 0 || count < 0 || count > 10000) return OW_NET_ERR_SECURITY;
    for (i = 0; i < count; i++) {
        if (hmr_skip_pstr(&r) != 0 || hmr_take(&r, 2u, NULL) != 0) return OW_NET_ERR_SECURITY;
    }

    /* time_limit(4) + map_size(8) + mission_start(4) + bounds(48) + atmosphere(48) = 112 bytes */
    if (hmr_take(&r, 112u, NULL) != 0) return OW_NET_ERR_SECURITY;

    /* map_files[0] + v1.9 extras */
    if (hmr_skip_pstr(&r) != 0) return OW_NET_ERR_SECURITY;
    if (is_v19) {
        for (i = 1; i < 4; i++) {
            if (hmr_skip_pstr(&r) != 0) return OW_NET_ERR_SECURITY;
        }
        if (hmr_take(&r, 32u, NULL) != 0) return OW_NET_ERR_SECURITY; /* map_z[4][2] */
    }
    /* map_dimensions(8) + map_offset(8) = 16 bytes */
    if (hmr_take(&r, 16u, NULL) != 0) return OW_NET_ERR_SECURITY;
    if (hmr_skip_pstr(&r) != 0) return OW_NET_ERR_SECURITY; /* panorama_file */

    /* body reserved_12(12) + 5 text lines */
    if (hmr_take(&r, 12u, NULL) != 0) return OW_NET_ERR_SECURITY;
    for (i = 0; i < 5; i++) {
        if (hmr_skip_pstr(&r) != 0) return OW_NET_ERR_SECURITY;
    }

    /* flags */
    if (hmr_i32(&r, &count) != 0 || count < 0 || count > 256) return OW_NET_ERR_SECURITY;
    for (i = 0; i < count; i++) {
        if (hmr_skip_pstr(&r) != 0 || hmr_take(&r, 4u, NULL) != 0) return OW_NET_ERR_SECURITY;
    }

    /* counters */
    if (hmr_i32(&r, &count) != 0 || count < 0 || count > 256) return OW_NET_ERR_SECURITY;
    for (i = 0; i < count; i++) {
        if (hmr_skip_pstr(&r) != 0 || hmr_take(&r, 4u, NULL) != 0) return OW_NET_ERR_SECURITY;
    }

    /* triggers */
    if (hmr_i32(&r, &count) != 0 || count < 0 || count > 256) return OW_NET_ERR_SECURITY;
    for (i = 0; i < count; i++) {
        if (hmr_skip_pstr(&r) != 0 || hmr_take(&r, 20u, NULL) != 0) return OW_NET_ERR_SECURITY;
    }

    /* actions */
    if (hmr_i32(&r, &count) != 0 || count < 0 || count > 1000) return OW_NET_ERR_SECURITY;
    for (i = 0; i < count; i++) {
        if (hmr_skip_pstr(&r) != 0 || hmr_take(&r, 24u, NULL) != 0) return OW_NET_ERR_SECURITY;
    }

    /* nav points */
    if (hmr_i32(&r, &count) != 0 || count < 0 || count > 1000) return OW_NET_ERR_SECURITY;
    for (i = 0; i < count; i++) {
        if (hmr_skip_pstr(&r) != 0 || hmr_take(&r, 21u, NULL) != 0) return OW_NET_ERR_SECURITY;
    }

    /* objects */
    if (hmr_i32(&r, &count) != 0 || count < 0 || count > 1000) return OW_NET_ERR_SECURITY;
    for (i = 0; i < count; i++) {
        if (hmr_skip_pstr(&r) != 0 || hmr_skip_pstr(&r) != 0 ||
            hmr_take(&r, 34u, NULL) != 0) {
            return OW_NET_ERR_SECURITY;
        }
    }

    /* units & orders */
    if (hmr_i32(&r, &count) != 0 || count < 0 || count > 1000) return OW_NET_ERR_SECURITY;
    for (i = 0; i < count; i++) {
        int32_t norders = 0;
        if (hmr_skip_pstr(&r) != 0 || hmr_take(&r, 8u, NULL) != 0 ||
            hmr_skip_pstr(&r) != 0 || hmr_take(&r, 43u, NULL) != 0) {
            return OW_NET_ERR_SECURITY;
        }
        if (hmr_i32(&r, &norders) != 0 || norders < 0 || norders > 64) {
            return OW_NET_ERR_SECURITY;
        }
        if (hmr_take(&r, (size_t)norders * 48u, NULL) != 0) {
            return OW_NET_ERR_SECURITY;
        }
    }

    /* pickups */
    if (hmr_i32(&r, &count) != 0 || count < 0 || count > 256) return OW_NET_ERR_SECURITY;
    if (hmr_take(&r, (size_t)count * 24u, NULL) != 0) return OW_NET_ERR_SECURITY;

    return OW_NET_OK;
}

int ow_net_http_validate_mis_bytes(const uint8_t *data, size_t len)
{
    return validate_mis_structure(data, len);
}

/* ---------------------------------------------------------------------------
 * Symlink-Safe Atomic File Write (O_CREAT|O_EXCL|O_NOFOLLOW + fsync + lstat)
 * --------------------------------------------------------------------------- */

static int ensure_dir_recursive(const char *dir)
{
    char tmp[512];
    size_t len;
    size_t i;

    if (dir == NULL || dir[0] == '\0') {
        return OW_NET_ERR_INVALID;
    }
    len = strlen(dir);
    if (len >= sizeof(tmp)) {
        return OW_NET_ERR_INVALID;
    }
    memcpy(tmp, dir, len + 1u);

    for (i = 1u; i <= len; i++) {
        if (tmp[i] == '/' || tmp[i] == '\\' || tmp[i] == '\0') {
            char saved = tmp[i];
            if (i == 2u && tmp[1] == ':') {
                continue; /* Windows drive prefix */
            }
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

static int check_dir_safe_nosymlink(const char *dir)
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
    if (lstat(dir, &lsb) != 0) {
        return OW_NET_ERR_IO;
    }
    if (S_ISLNK(lsb.st_mode)) {
        return OW_NET_ERR_SECURITY;
    }
    if (!S_ISDIR(lsb.st_mode)) {
        return OW_NET_ERR_IO;
    }
    return OW_NET_OK;
#endif
}

static int check_target_safe_nosymlink(const char *final_path)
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

static int write_file_atomic(const char *dir, const char *filename,
                             const uint8_t *data, size_t len,
                             char *out_path, size_t out_cap)
{
    static uint32_t g_http_tmp_seq = 0u;
    char final_path[512];
    char tmp_path[592];
    int n;
    int attempt;
    int rc;

    if (ensure_dir_recursive(dir) != OW_NET_OK) {
        return OW_NET_ERR_IO;
    }
    rc = check_dir_safe_nosymlink(dir);
    if (rc != OW_NET_OK) {
        return rc;
    }
    {
        size_t dlen = strlen(dir);
        int has_sep = (dlen > 0u && (dir[dlen - 1u] == '/' || dir[dlen - 1u] == '\\'));
        n = snprintf(final_path, sizeof(final_path), "%s%s%s",
                     dir, has_sep ? "" : "/", filename);
        if (n < 0 || (size_t)n >= sizeof(final_path)) {
            return OW_NET_ERR_INVALID;
        }
    }

    rc = check_target_safe_nosymlink(final_path);
    if (rc != OW_NET_OK) {
        return rc;
    }

#if defined(_WIN32)
    for (attempt = 0; attempt < 32; attempt++) {
        HANDLE h;
        size_t off = 0u;
        uint32_t seq = ++g_http_tmp_seq;
        n = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.%lu.%u",
                     final_path, (unsigned long)GetCurrentProcessId(), (unsigned)seq);
        if (n < 0 || (size_t)n >= sizeof(tmp_path)) {
            return OW_NET_ERR_INVALID;
        }
        h = CreateFileA(tmp_path, GENERIC_WRITE, 0u, NULL, CREATE_NEW,
                        FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_FILE_EXISTS) {
                continue;
            }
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
        if (check_dir_safe_nosymlink(dir) != OW_NET_OK ||
            check_target_safe_nosymlink(final_path) != OW_NET_OK) {
            (void)DeleteFileA(tmp_path);
            return OW_NET_ERR_SECURITY;
        }
        if (!MoveFileExA(tmp_path, final_path,
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            (void)DeleteFileA(tmp_path);
            return OW_NET_ERR_IO;
        }
        if (check_target_safe_nosymlink(final_path) != OW_NET_OK) {
            return OW_NET_ERR_SECURITY;
        }
        if (out_path != NULL && out_cap > 0u) {
            size_t flen = strlen(final_path);
            if (flen >= out_cap) flen = out_cap - 1u;
            memcpy(out_path, final_path, flen);
            out_path[flen] = '\0';
        }
        return OW_NET_OK;
    }
    return OW_NET_ERR_IO;
#else
    for (attempt = 0; attempt < 32; attempt++) {
        int fd;
        size_t off = 0u;
        uint32_t seq = ++g_http_tmp_seq;
        n = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.%lu.%u",
                     final_path, (unsigned long)getpid(), (unsigned)seq);
        if (n < 0 || (size_t)n >= sizeof(tmp_path)) {
            return OW_NET_ERR_INVALID;
        }
        fd = open(tmp_path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, (mode_t)0600);
        if (fd < 0) {
            if (errno == EEXIST) {
                continue;
            }
            return OW_NET_ERR_IO;
        }
        while (off < len) {
            ssize_t nw = write(fd, data + off, len - off);
            if (nw < 0) {
                if (errno == EINTR) {
                    continue;
                }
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
        if (check_dir_safe_nosymlink(dir) != OW_NET_OK ||
            check_target_safe_nosymlink(final_path) != OW_NET_OK) {
            (void)unlink(tmp_path);
            return OW_NET_ERR_SECURITY;
        }
        if (rename(tmp_path, final_path) != 0) {
            (void)unlink(tmp_path);
            return OW_NET_ERR_IO;
        }
        if (check_target_safe_nosymlink(final_path) != OW_NET_OK) {
            return OW_NET_ERR_SECURITY;
        }
        if (out_path != NULL && out_cap > 0u) {
            size_t flen = strlen(final_path);
            if (flen >= out_cap) flen = out_cap - 1u;
            memcpy(out_path, final_path, flen);
            out_path[flen] = '\0';
        }
        return OW_NET_OK;
    }
    return OW_NET_ERR_IO;
#endif
}

typedef struct http_mem_buf {
    uint8_t *data;
    size_t   len;
    size_t   cap;
    int      overflow;
} http_mem_buf;

static int mem_buf_append(http_mem_buf *b, const uint8_t *src, size_t n)
{
    if (n == 0u) {
        return 1;
    }
    if (n > OW_NET_MAX_MIS_BYTES || b->len > OW_NET_MAX_MIS_BYTES - n) {
        b->overflow = 1;
        return 0;
    }
    if (b->len + n > b->cap) {
        size_t new_cap = (b->cap == 0u) ? 4096u : (b->cap * 2u);
        uint8_t *next;
        while (new_cap < b->len + n) {
            new_cap *= 2u;
        }
        if (new_cap > OW_NET_MAX_MIS_BYTES) {
            new_cap = OW_NET_MAX_MIS_BYTES;
        }
        next = (uint8_t *)realloc(b->data, new_cap);
        if (next == NULL) {
            return 0;
        }
        b->data = next;
        b->cap  = new_cap;
    }
    memcpy(b->data + b->len, src, n);
    b->len += n;
    return 1;
}

#if defined(_WIN32)

static int platform_http_get(const char *url, const parsed_http_url *parts,
                             uint32_t timeout_ms,
                             http_mem_buf *buf, uint32_t *out_status)
{
    URL_COMPONENTSW uc;
    wchar_t wurl[1024];
    wchar_t whost[256];
    wchar_t wpath[512];
    HINTERNET h_sess = NULL;
    HINTERNET h_conn = NULL;
    HINTERNET h_req  = NULL;
    DWORD status = 0u;
    DWORD status_sz = sizeof(status);
    DWORD flags = 0u;
    DWORD access_type;
    int rc = OW_NET_ERR_IO;

    if (MultiByteToWideChar(CP_UTF8, 0, url, -1, wurl, 1024) <= 0) {
        return OW_NET_ERR_INVALID;
    }
    memset(&uc, 0, sizeof(uc));
    uc.dwStructSize     = sizeof(uc);
    uc.lpszHostName     = whost;
    uc.dwHostNameLength = 256u;
    uc.lpszUrlPath      = wpath;
    uc.dwUrlPathLength  = 512u;
    if (!WinHttpCrackUrl(wurl, 0u, 0u, &uc)) {
        return OW_NET_ERR_INVALID;
    }
    if (uc.nScheme == INTERNET_SCHEME_HTTPS) {
        flags |= WINHTTP_FLAG_SECURE;
    } else if (uc.nScheme != INTERNET_SCHEME_HTTP) {
        return OW_NET_ERR_SECURITY;
    }
    if (wpath[0] == L'\0') {
        wpath[0] = L'/';
        wpath[1] = L'\0';
    }

    access_type = is_exact_loopback_host(parts->host)
                ? WINHTTP_ACCESS_TYPE_NO_PROXY
                : WINHTTP_ACCESS_TYPE_DEFAULT_PROXY;
    h_sess = WinHttpOpen(L"OpenOutwars/0.3", access_type,
                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0u);
    if (h_sess == NULL) {
        goto cleanup;
    }
    (void)WinHttpSetTimeouts(h_sess, (int)timeout_ms, (int)timeout_ms,
                             (int)timeout_ms, (int)timeout_ms);
    h_conn = WinHttpConnect(h_sess, whost, uc.nPort, 0u);
    if (h_conn == NULL) {
        goto cleanup;
    }
    h_req = WinHttpOpenRequest(h_conn, L"GET", wpath, NULL,
                               WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (h_req == NULL) {
        goto cleanup;
    }
    {
        DWORD disable_feat = WINHTTP_DISABLE_REDIRECTS;
        (void)WinHttpSetOption(h_req, WINHTTP_OPTION_DISABLE_FEATURE,
                               &disable_feat, (DWORD)sizeof(disable_feat));
    }
    if (!WinHttpSendRequest(h_req, WINHTTP_NO_ADDITIONAL_HEADERS, 0u,
                            WINHTTP_NO_REQUEST_DATA, 0u, 0u, 0u) ||
        !WinHttpReceiveResponse(h_req, NULL)) {
        goto cleanup;
    }
    if (WinHttpQueryHeaders(h_req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_sz,
                            WINHTTP_NO_HEADER_INDEX)) {
        *out_status = (uint32_t)status;
    }
    if (status == 404u) {
        rc = OW_NET_ERR_NOT_FOUND;
        goto cleanup;
    }
    if (status == 403u || status == 400u) {
        rc = OW_NET_ERR_SECURITY;
        goto cleanup;
    }
    if (status != 200u) {
        rc = OW_NET_ERR_IO;
        goto cleanup;
    }
    for (;;) {
        uint8_t chunk[4096];
        DWORD avail = 0u;
        DWORD got = 0u;
        if (!WinHttpQueryDataAvailable(h_req, &avail)) {
            goto cleanup;
        }
        if (avail == 0u) {
            break;
        }
        if (avail > sizeof(chunk)) {
            avail = (DWORD)sizeof(chunk);
        }
        if (!WinHttpReadData(h_req, chunk, avail, &got)) {
            goto cleanup;
        }
        if (got == 0u) {
            break;
        }
        if (!mem_buf_append(buf, chunk, (size_t)got)) {
            rc = buf->overflow ? OW_NET_ERR_SECURITY : OW_NET_ERR_NOMEM;
            goto cleanup;
        }
    }
    rc = OW_NET_OK;

cleanup:
    if (h_req != NULL)  WinHttpCloseHandle(h_req);
    if (h_conn != NULL) WinHttpCloseHandle(h_conn);
    if (h_sess != NULL) WinHttpCloseHandle(h_sess);
    return rc;
}

#elif defined(OW_HAVE_CURL) && OW_HAVE_CURL /* POSIX / Linux / macOS: libcurl */

static size_t curl_write_cb(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    http_mem_buf *buf = (http_mem_buf *)userdata;
    size_t total = size * nmemb;
    if (!mem_buf_append(buf, (const uint8_t *)ptr, total)) {
        return 0u; /* aborts curl transfer cleanly */
    }
    return total;
}

static int platform_http_get(const char *url, const parsed_http_url *parts,
                             uint32_t timeout_ms,
                             http_mem_buf *buf, uint32_t *out_status)
{
    CURL *curl;
    CURLcode res;
    long http_code = 0;

    curl = curl_easy_init();
    if (curl == NULL) {
        return OW_NET_ERR_NOMEM;
    }
    (void)curl_easy_setopt(curl, CURLOPT_URL, url);
    (void)curl_easy_setopt(curl, CURLOPT_USERAGENT, "OpenOutwars/0.3");
    (void)curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_cb);
    (void)curl_easy_setopt(curl, CURLOPT_WRITEDATA, buf);
    (void)curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    (void)curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    (void)curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, (long)timeout_ms);
    (void)curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, (long)timeout_ms);
#if defined(CURLOPT_PROTOCOLS_STR)
    (void)curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
#endif
    /* Bypass environment proxies ONLY when the parsed exact host is loopback
     * (never prefix-match URL strings, which userinfo like 127.0.0.1@evil could bypass). */
    if (!parts->is_https && is_exact_loopback_host(parts->host)) {
        (void)curl_easy_setopt(curl, CURLOPT_NOPROXY, "*");
    }

    res = curl_easy_perform(curl);
    (void)curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_easy_cleanup(curl);

    *out_status = (uint32_t)((http_code > 0) ? http_code : 0);

    if (buf->overflow) {
        return OW_NET_ERR_SECURITY;
    }
    if (res != CURLE_OK) {
        if (res == CURLE_OPERATION_TIMEDOUT) {
            return OW_NET_ERR_TIMEOUT;
        }
        return OW_NET_ERR_IO;
    }
    if (http_code == 404) {
        return OW_NET_ERR_NOT_FOUND;
    }
    if (http_code == 403 || http_code == 400) {
        return OW_NET_ERR_SECURITY;
    }
    if (http_code != 200) {
        return OW_NET_ERR_IO;
    }
    return OW_NET_OK;
}

#else /* No WinHTTP / no libcurl (e.g. Android NDK or OW_ENABLE_NET=OFF) */

static int platform_http_get(const char *url, const parsed_http_url *parts,
                             uint32_t timeout_ms,
                             http_mem_buf *buf, uint32_t *out_status)
{
    (void)url;
    (void)timeout_ms;
    (void)is_exact_loopback_host(parts != NULL ? parts->host : NULL);
    (void)mem_buf_append(buf, NULL, 0u);
    if (out_status != NULL) {
        *out_status = 0u;
    }
    return OW_NET_ERR_UNSUPPORTED;
}

#endif /* _WIN32 / OW_HAVE_CURL */

static int download_mission_impl(const char *url,
                                 const char *allowed_origin_opt,
                                 const char *expected_sha256_opt,
                                 const char *custom_missions_dir,
                                 const char *dest_name,
                                 uint32_t timeout_ms,
                                 ow_net_http_download_result *out_res)
{
    parsed_http_url parts;
    http_mem_buf buf;
    uint32_t status = 0u;
    int rc;
    char saved_path[512];
    char computed_sha[OW_SHA256_HEX_SIZE];

    if (out_res != NULL) {
        memset(out_res, 0, sizeof(*out_res));
    }
    if (custom_missions_dir == NULL || custom_missions_dir[0] == '\0') {
        return OW_NET_ERR_INVALID;
    }
    rc = parse_http_url_strict(url, &parts);
    if (rc != OW_NET_OK) {
        return rc;
    }
    if (allowed_origin_opt != NULL) {
        rc = ow_net_http_validate_pinned_mission_url(url, allowed_origin_opt, NULL, 0u);
        if (rc != OW_NET_OK) {
            return rc;
        }
    }
    rc = ow_net_http_validate_mis_name(dest_name);
    if (rc != OW_NET_OK) {
        return rc;
    }
    if (ow_net_http_is_stock_mission_name(dest_name)) {
        return OW_NET_ERR_SECURITY;
    }

    if (timeout_ms == 0u) {
        timeout_ms = 10000u;
    }

    memset(&buf, 0, sizeof(buf));
    rc = platform_http_get(url, &parts, timeout_ms, &buf, &status);
    if (out_res != NULL) {
        out_res->http_status = status;
    }
    if (rc != OW_NET_OK) {
        free(buf.data);
        return rc;
    }

    rc = ow_net_http_validate_mis_bytes(buf.data, buf.len);
    if (rc != OW_NET_OK) {
        free(buf.data);
        return rc;
    }

    ow_sha256_hex(buf.data, buf.len, computed_sha);
    if (expected_sha256_opt != NULL && expected_sha256_opt[0] != '\0') {
        if (strlen(expected_sha256_opt) != 64u || !ci_eq_str(computed_sha, expected_sha256_opt)) {
            free(buf.data);
            return OW_NET_ERR_SECURITY;
        }
    }

    saved_path[0] = '\0';
    rc = write_file_atomic(custom_missions_dir, dest_name, buf.data, buf.len,
                           saved_path, sizeof(saved_path));
    if (rc == OW_NET_OK && out_res != NULL) {
        out_res->bytes_written = buf.len;
        memcpy(out_res->saved_path, saved_path, sizeof(out_res->saved_path));
        memcpy(out_res->sha256_hex, computed_sha, sizeof(out_res->sha256_hex));
    }

    free(buf.data);
    return rc;
}

int ow_net_http_download_mission(const char *url,
                                 const char *custom_missions_dir,
                                 const char *dest_name,
                                 uint32_t timeout_ms,
                                 ow_net_http_download_result *out_res)
{
    return download_mission_impl(url, NULL, NULL,
                                 custom_missions_dir, dest_name,
                                 timeout_ms, out_res);
}

int ow_net_http_download_mission_pinned(const char *url,
                                        const char *allowed_origin,
                                        const char *expected_sha256_opt,
                                        const char *custom_missions_dir,
                                        const char *dest_name,
                                        uint32_t timeout_ms,
                                        ow_net_http_download_result *out_res)
{
    if (allowed_origin == NULL || allowed_origin[0] == '\0') {
        return OW_NET_ERR_SECURITY;
    }
    return download_mission_impl(url, allowed_origin, expected_sha256_opt,
                                 custom_missions_dir, dest_name,
                                 timeout_ms, out_res);
}

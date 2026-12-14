#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "net/ow_net_http.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#  include <winhttp.h>
#  include <direct.h>
#else
#  include <curl/curl.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

#define OW_MIS_HEADER_LEN 21u
static const char k_mis_v18[OW_MIS_HEADER_LEN + 1u] = "\x14Mission Builder v1.8";
static const char k_mis_v19[OW_MIS_HEADER_LEN + 1u] = "\x14Mission Builder v1.9";

static uint8_t ascii_lower_u8(uint8_t c)
{
    if (c >= (uint8_t)'A' && c <= (uint8_t)'Z') {
        return (uint8_t)(c + 0x20u);
    }
    return c;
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
    for (i = 0u; i < len; i++) {
        unsigned char c = (unsigned char)dest_name[i];
        if (c < 0x20u || c == 0x7Fu) {
            return OW_NET_ERR_SECURITY;
        }
        if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|') {
            return OW_NET_ERR_SECURITY;
        }
        if (c == '.' && i + 1u < len && dest_name[i + 1u] == '.') {
            return OW_NET_ERR_SECURITY;
        }
    }
    return OW_NET_OK;
}

int ow_net_http_validate_url(const char *url)
{
    size_t i;
    if (url == NULL || url[0] == '\0') {
        return OW_NET_ERR_SECURITY;
    }
    if (!starts_with_ci(url, "http://") && !starts_with_ci(url, "https://")) {
        return OW_NET_ERR_SECURITY;
    }
    for (i = 0u; url[i] != '\0'; i++) {
        unsigned char c = (unsigned char)url[i];
        if (c <= 0x20u || c == 0x7Fu) {
            return OW_NET_ERR_SECURITY;
        }
    }
    /* Reject encoded or raw parent-directory traversal inside URL path. */
    if (strstr(url, "/../") != NULL || strstr(url, "\\..\\") != NULL ||
        strstr(url, "%2e%2e") != NULL || strstr(url, "%2E%2E") != NULL ||
        strstr(url, "%2e%2E") != NULL || strstr(url, "%2E%2e") != NULL ||
        ends_with_ci(url, "/..")) {
        return OW_NET_ERR_SECURITY;
    }
    return OW_NET_OK;
}

int ow_net_http_validate_mis_bytes(const uint8_t *data, size_t len)
{
    if (data == NULL || len < OW_MIS_HEADER_LEN || len > OW_NET_MAX_MIS_BYTES) {
        return OW_NET_ERR_SECURITY;
    }
    if (memcmp(data, k_mis_v18, OW_MIS_HEADER_LEN) == 0 ||
        memcmp(data, k_mis_v19, OW_MIS_HEADER_LEN) == 0) {
        return OW_NET_OK;
    }
    return OW_NET_ERR_SECURITY;
}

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

static int write_file_atomic(const char *dir, const char *filename,
                             const uint8_t *data, size_t len,
                             char *out_path, size_t out_cap)
{
    char final_path[512];
    char tmp_path[544];
    int n;
    FILE *fp;
    size_t written;

    if (ensure_dir_recursive(dir) != OW_NET_OK) {
        return OW_NET_ERR_IO;
    }
    {
        size_t dlen = strlen(dir);
        int has_sep = (dlen > 0u && (dir[dlen - 1u] == '/' || dir[dlen - 1u] == '\\'));
        n = snprintf(final_path, sizeof(final_path), "%s%s%s",
                     dir, has_sep ? "" : "/", filename);
        if (n < 0 || (size_t)n >= sizeof(final_path)) {
            return OW_NET_ERR_INVALID;
        }
        n = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", final_path);
        if (n < 0 || (size_t)n >= sizeof(tmp_path)) {
            return OW_NET_ERR_INVALID;
        }
    }

    fp = fopen(tmp_path, "wb");
    if (fp == NULL) {
        return OW_NET_ERR_IO;
    }
    written = fwrite(data, 1u, len, fp);
    if (fclose(fp) != 0 || written != len) {
        (void)remove(tmp_path);
        return OW_NET_ERR_IO;
    }
#if defined(_WIN32)
    if (!MoveFileExA(tmp_path, final_path, MOVEFILE_REPLACE_EXISTING)) {
        (void)remove(tmp_path);
        return OW_NET_ERR_IO;
    }
#else
    if (rename(tmp_path, final_path) != 0) {
        (void)remove(tmp_path);
        return OW_NET_ERR_IO;
    }
#endif
    if (out_path != NULL && out_cap > 0u) {
        size_t flen = strlen(final_path);
        if (flen >= out_cap) {
            flen = out_cap - 1u;
        }
        memcpy(out_path, final_path, flen);
        out_path[flen] = '\0';
    }
    return OW_NET_OK;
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
    if (b->len + n > OW_NET_MAX_MIS_BYTES) {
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

static int platform_http_get(const char *url, uint32_t timeout_ms,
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

    h_sess = WinHttpOpen(L"OpenOutwars/0.3", WINHTTP_ACCESS_TYPE_NO_PROXY,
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

#else /* POSIX / Linux / macOS: libcurl */

static size_t curl_write_cb(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    http_mem_buf *buf = (http_mem_buf *)userdata;
    size_t total = size * nmemb;
    if (!mem_buf_append(buf, (const uint8_t *)ptr, total)) {
        return 0u; /* aborts curl transfer cleanly */
    }
    return total;
}

static int platform_http_get(const char *url, uint32_t timeout_ms,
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
    /* Bypass environment proxies for localhost test stability; libcurl honors no_proxy,
     * and disabling proxy for explicit loopback URLs avoids corporate proxy interference. */
    if (starts_with_ci(url, "http://127.0.0.1") ||
        starts_with_ci(url, "http://localhost") ||
        starts_with_ci(url, "http://[::1]")) {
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

#endif /* _WIN32 */

int ow_net_http_download_mission(const char *url,
                                 const char *custom_missions_dir,
                                 const char *dest_name,
                                 uint32_t timeout_ms,
                                 ow_net_http_download_result *out_res)
{
    http_mem_buf buf;
    uint32_t status = 0u;
    int rc;
    char saved_path[512];

    if (out_res != NULL) {
        memset(out_res, 0, sizeof(*out_res));
    }
    if (custom_missions_dir == NULL || custom_missions_dir[0] == '\0') {
        return OW_NET_ERR_INVALID;
    }
    rc = ow_net_http_validate_url(url);
    if (rc != OW_NET_OK) {
        return rc;
    }
    rc = ow_net_http_validate_mis_name(dest_name);
    if (rc != OW_NET_OK) {
        return rc;
    }

    if (timeout_ms == 0u) {
        timeout_ms = 10000u;
    }

    memset(&buf, 0, sizeof(buf));
    rc = platform_http_get(url, timeout_ms, &buf, &status);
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

    saved_path[0] = '\0';
    rc = write_file_atomic(custom_missions_dir, dest_name, buf.data, buf.len,
                           saved_path, sizeof(saved_path));
    if (rc == OW_NET_OK && out_res != NULL) {
        out_res->bytes_written = buf.len;
        memcpy(out_res->saved_path, saved_path, sizeof(out_res->saved_path));
        ow_sha256_hex(buf.data, buf.len, out_res->sha256_hex);
    }

    free(buf.data);
    return rc;
}

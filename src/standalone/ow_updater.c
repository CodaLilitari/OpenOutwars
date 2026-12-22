#if !defined(_WIN32)
#  if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#    define _DARWIN_C_SOURCE 1
#  endif
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#  ifndef _FILE_OFFSET_BITS
#    define _FILE_OFFSET_BITS 64
#  endif
#endif

#include "standalone/ow_updater.h"
#include "standalone/ow_release_sig.h"

#include "vfs/ow_asset_setup.h"

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <direct.h>
#  include <io.h>
#  if defined(OW_STANDALONE_HAVE_NET) && OW_STANDALONE_HAVE_NET
#    include <winhttp.h>
#  endif
#else
#  include <dirent.h>
#  include <fcntl.h>
#  include <sys/stat.h>
#  include <sys/types.h>
#  include <unistd.h>
#  if !defined(__EMSCRIPTEN__)
#    include <pthread.h>
#  endif
#  if defined(__APPLE__)
#    include <mach-o/dyld.h>
#  endif
#  if defined(OW_STANDALONE_HAVE_NET) && OW_STANDALONE_HAVE_NET && \
      defined(OW_HAVE_CURL) && OW_HAVE_CURL && !defined(__EMSCRIPTEN__) && !defined(__ANDROID__)
#    define OW_UPD_USE_CURL 1
#    include <curl/curl.h>
#  endif
#endif

#define OW_UPD_PATH_CAP        1024u
#define OW_UPD_JSON_MAX_DEPTH  32
#define OW_UPD_TAR_MAX_META    16384u
#define OW_UPD_TAR_MAX_DEPTH   32u
#define OW_UPD_GZIP_MAX_MEMBERS 64u
#define OW_UPD_SWAP_MAX_FILES  256u

/* ---------------------------------------------------------------------------
 * Compile-Time Test-Only Hook State (NEVER compiled into production builds!)
 * --------------------------------------------------------------------------- */
#if defined(OW_UPDATER_ENABLE_TEST_HOOKS) && OW_UPDATER_ENABLE_TEST_HOOKS
static ow_updater_mock_transport_fn g_test_transport_fn = NULL;
static void                        *g_test_transport_ctx = NULL;
static char                         g_test_platform[64] = "";
static char                         g_test_version[64] = "";
static char                         g_test_exe_path[OW_UPD_PATH_CAP] = "";
static int                          g_test_force_readonly = 0;
static int                          g_test_fail_swap_index = -1;

void ow_updater_test_set_transport(ow_updater_mock_transport_fn fn, void *ctx)
{
    g_test_transport_fn  = fn;
    g_test_transport_ctx = ctx;
}

void ow_updater_test_set_platform(const char *platform_id)
{
    if (platform_id == NULL) {
        g_test_platform[0] = '\0';
    } else {
        snprintf(g_test_platform, sizeof(g_test_platform), "%s", platform_id);
    }
}

void ow_updater_test_set_current_version(const char *version)
{
    if (version == NULL) {
        g_test_version[0] = '\0';
    } else {
        snprintf(g_test_version, sizeof(g_test_version), "%s", version);
    }
}

void ow_updater_test_set_exe_path(const char *exe_path)
{
    if (exe_path == NULL) {
        g_test_exe_path[0] = '\0';
    } else {
        snprintf(g_test_exe_path, sizeof(g_test_exe_path), "%s", exe_path);
    }
}

void ow_updater_test_set_force_readonly(int force_readonly)
{
    g_test_force_readonly = force_readonly ? 1 : 0;
}

void ow_updater_test_set_fail_swap_index(int fail_after_index)
{
    g_test_fail_swap_index = fail_after_index;
}

void ow_updater_test_reset(void)
{
    g_test_transport_fn     = NULL;
    g_test_transport_ctx    = NULL;
    g_test_platform[0]      = '\0';
    g_test_version[0]       = '\0';
    g_test_exe_path[0]      = '\0';
    g_test_force_readonly   = 0;
    g_test_fail_swap_index  = -1;
}
#endif

/* ---------------------------------------------------------------------------
 * Core String, Hex & Constant-Time Helpers
 * --------------------------------------------------------------------------- */

static void upd_copy_str(char *dst, size_t cap, const char *src)
{
    size_t len;
    if (dst == NULL || cap == 0u) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    len = strlen(src);
    if (len >= cap) len = cap - 1u;
    if (len > 0u) memcpy(dst, src, len);
    dst[len] = '\0';
}

static unsigned char upd_lower(unsigned char c)
{
    if (c >= (unsigned char)'A' && c <= (unsigned char)'Z') {
        return (unsigned char)(c + 0x20u);
    }
    return c;
}

static int upd_ci_eq(const char *a, const char *b)
{
    if (a == NULL || b == NULL) return 0;
    while (*a != '\0' && *b != '\0') {
        if (upd_lower((unsigned char)*a) != upd_lower((unsigned char)*b)) return 0;
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0') ? 1 : 0;
}

static int upd_ci_eq_n(const char *a, const char *b, size_t n)
{
    size_t i;
    if (a == NULL || b == NULL) return 0;
    for (i = 0u; i < n; i++) {
        if (upd_lower((unsigned char)a[i]) != upd_lower((unsigned char)b[i])) return 0;
    }
    return 1;
}

static int upd_ci_endswith(const char *s, const char *suffix)
{
    size_t slen, suflen;
    if (s == NULL || suffix == NULL) return 0;
    slen = strlen(s);
    suflen = strlen(suffix);
    if (suflen > slen) return 0;
    return upd_ci_eq_n(s + slen - suflen, suffix, suflen);
}

static int upd_ct_eq_64(const char a[64], const char b[64])
{
    unsigned char diff = 0u;
    size_t i;
    for (i = 0u; i < 64u; i++) {
        diff |= (unsigned char)((unsigned char)a[i] ^ (unsigned char)b[i]);
    }
    return (diff == 0u) ? 1 : 0;
}

static int upd_is_hex(unsigned char c)
{
    return (c >= '0' && c <= '9') ||
           (c >= 'a' && c <= 'f') ||
           (c >= 'A' && c <= 'F');
}

/* ---------------------------------------------------------------------------
 * Version, Platform & Policy Helpers
 * --------------------------------------------------------------------------- */

/* The version behind a fixed label, so that tools/release_audit.py can read it
 * from the built client of every platform. */
#define OW_CLIENT_VERSION_LABEL "OW_CLIENT_VERSION="
static const char k_client_version[] = OW_CLIENT_VERSION_LABEL OW_CLIENT_VERSION;

const char *ow_updater_current_version(void)
{
#if defined(OW_UPDATER_ENABLE_TEST_HOOKS) && OW_UPDATER_ENABLE_TEST_HOOKS
    if (g_test_version[0] != '\0') {
        return g_test_version;
    }
#endif
    return k_client_version + (sizeof(OW_CLIENT_VERSION_LABEL) - 1u);
}

const char *ow_updater_platform_id(void)
{
#if defined(OW_UPDATER_ENABLE_TEST_HOOKS) && OW_UPDATER_ENABLE_TEST_HOOKS
    if (g_test_platform[0] != '\0') {
        return g_test_platform;
    }
#endif
#if defined(__EMSCRIPTEN__)
    return "wasm-webgl2";
#elif defined(__ANDROID__)
#  if defined(__aarch64__) || defined(_M_ARM64)
    return "android-arm64";
#  else
    return "android-universal";
#  endif
#elif defined(_WIN32)
#  if defined(_M_ARM64) || defined(__aarch64__)
    return "windows-arm64";
#  else
    return "windows-x64";
#  endif
#elif defined(__APPLE__)
#  if defined(__aarch64__) || defined(__arm64__)
    return "macos-arm64";
#  else
    return "macos-x64";
#  endif
#elif defined(__linux__)
#  if defined(__aarch64__) || defined(_M_ARM64)
    return "linux-arm64";
#  else
    return "linux-x64";
#  endif
#else
    return "unknown";
#endif
}

const char *ow_updater_user_agent(void)
{
    return "OpenOutwars/" OW_CLIENT_VERSION;
}

const char *ow_updater_status_name(int status)
{
    switch (status) {
    case OW_UPDATE_OK:                    return "ok";
    case OW_UPDATE_UP_TO_DATE:            return "up_to_date";
    case OW_UPDATE_AVAILABLE:             return "update_available";
    case OW_UPDATE_ERR_INVALID:           return "invalid_argument";
    case OW_UPDATE_ERR_NET_DISABLED:      return "network_disabled";
    case OW_UPDATE_ERR_NETWORK:           return "network_error";
    case OW_UPDATE_ERR_TIMEOUT:           return "timeout";
    case OW_UPDATE_ERR_HTTP:              return "http_error";
    case OW_UPDATE_ERR_SECURITY:          return "security_rejected";
    case OW_UPDATE_ERR_PARSE:             return "parse_error";
    case OW_UPDATE_ERR_NO_ASSET:          return "no_platform_asset";
    case OW_UPDATE_ERR_CHECKSUM_MISSING:  return "checksum_missing";
    case OW_UPDATE_ERR_CHECKSUM_MISMATCH: return "checksum_mismatch";
    case OW_UPDATE_ERR_ARCHIVE:           return "archive_error";
    case OW_UPDATE_ERR_IO:                return "io_error";
    case OW_UPDATE_ERR_READONLY_DIR:      return "readonly_install_dir";
    case OW_UPDATE_ERR_CANCELLED:         return "cancelled";
    case OW_UPDATE_ERR_UNSUPPORTED:       return "unsupported";
    case OW_UPDATE_ERR_SIGNATURE:         return "signature_rejected";
    default:                              return "unknown_error";
    }
}

const char *ow_updater_ui_state_name(ow_update_ui_state state)
{
    switch (state) {
    case OW_UPD_STATE_IDLE:              return "idle";
    case OW_UPD_STATE_CHECKING:          return "checking";
    case OW_UPD_STATE_UP_TO_DATE:        return "up_to_date";
    case OW_UPD_STATE_AVAILABLE:         return "available";
    case OW_UPD_STATE_DOWNLOADING:       return "downloading";
    case OW_UPD_STATE_VERIFYING:         return "verifying";
    case OW_UPD_STATE_INSTALLING:        return "installing";
    case OW_UPD_STATE_INSTALLED_RESTART: return "installed_restart";
    case OW_UPD_STATE_MANUAL_REQUIRED:   return "manual_required";
    case OW_UPD_STATE_ERROR:             return "error";
    case OW_UPD_STATE_DISMISSED:         return "dismissed";
    case OW_UPD_STATE_DISABLED:          return "disabled";
    default:                             return "unknown";
    }
}

const char *ow_updater_channel_name(ow_update_channel ch)
{
    return (ch == OW_UPDATE_CHANNEL_PRERELEASE) ? "prerelease" : "stable";
}

int ow_updater_parse_channel(const char *s, ow_update_channel *out_ch)
{
    if (s == NULL || out_ch == NULL) return OW_UPDATE_ERR_INVALID;
    if (upd_ci_eq(s, "stable")) {
        *out_ch = OW_UPDATE_CHANNEL_STABLE;
        return OW_UPDATE_OK;
    }
    if (upd_ci_eq(s, "prerelease") || upd_ci_eq(s, "pre")) {
        *out_ch = OW_UPDATE_CHANNEL_PRERELEASE;
        return OW_UPDATE_OK;
    }
    return OW_UPDATE_ERR_INVALID;
}

int ow_updater_env_disabled(void)
{
    const char *v = getenv("OW_NO_UPDATE_CHECK");
    if (v == NULL || v[0] == '\0') return 0;
    if (strcmp(v, "0") == 0 || upd_ci_eq(v, "false") || upd_ci_eq(v, "no") || upd_ci_eq(v, "off")) {
        return 0;
    }
    return 1;
}

/* ---------------------------------------------------------------------------
 * 1. Strict SemVer 2.0.0 Parser & Comparator
 * --------------------------------------------------------------------------- */

static int parse_semver_u32(const char **io_p, uint32_t *out_val)
{
    const char *p = *io_p;
    uint64_t acc = 0u;
    size_t digits = 0u;

    if (p == NULL || *p < '0' || *p > '9') {
        return -1;
    }
    /* Strict SemVer 2.0.0: no leading zeros on multi-digit numeric identifiers. */
    if (*p == '0' && p[1] >= '0' && p[1] <= '9') {
        return -1;
    }
    while (*p >= '0' && *p <= '9') {
        acc = acc * 10u + (uint64_t)(*p - '0');
        if (acc > (uint64_t)UINT32_MAX) {
            return -1;
        }
        digits++;
        p++;
    }
    if (digits == 0u) return -1;
    *io_p = p;
    *out_val = (uint32_t)acc;
    return 0;
}

static int validate_semver_ident_list(const char *s, size_t len, int forbid_leading_zero_num)
{
    size_t i = 0u;
    if (len == 0u) return -1;

    while (i < len) {
        size_t start = i;
        size_t seg_len;
        int all_digits = 1;
        while (i < len && s[i] != '.') {
            unsigned char c = (unsigned char)s[i];
            int is_dig = (c >= '0' && c <= '9');
            int is_alp = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
            if (!is_dig && !is_alp && c != '-') {
                return -1;
            }
            if (!is_dig) all_digits = 0;
            i++;
        }
        seg_len = i - start;
        if (seg_len == 0u) {
            return -1; /* empty identifier, e.g. "rc..1" or leading/trailing dot */
        }
        if (forbid_leading_zero_num && all_digits && seg_len > 1u && s[start] == '0') {
            return -1;
        }
        if (i < len && s[i] == '.') {
            i++;
            if (i == len) return -1; /* trailing dot */
        }
    }
    return 0;
}

int ow_updater_semver_parse(const char *tag_or_ver, ow_semver *out_ver)
{
    const char *p;
    ow_semver v;

    if (out_ver != NULL) memset(out_ver, 0, sizeof(*out_ver));
    if (tag_or_ver == NULL || tag_or_ver[0] == '\0') {
        return OW_UPDATE_ERR_PARSE;
    }

    memset(&v, 0, sizeof(v));
    p = tag_or_ver;
    if (*p == 'v' || *p == 'V') {
        p++;
    }
    if (parse_semver_u32(&p, &v.major) != 0) return OW_UPDATE_ERR_PARSE;
    if (*p != '.') return OW_UPDATE_ERR_PARSE;
    p++;
    if (parse_semver_u32(&p, &v.minor) != 0) return OW_UPDATE_ERR_PARSE;
    if (*p != '.') return OW_UPDATE_ERR_PARSE;
    p++;
    if (parse_semver_u32(&p, &v.patch) != 0) return OW_UPDATE_ERR_PARSE;

    if (*p == '-') {
        const char *pre_start = p + 1;
        const char *pre_end = pre_start;
        size_t pre_len;
        while (*pre_end != '\0' && *pre_end != '+') {
            pre_end++;
        }
        pre_len = (size_t)(pre_end - pre_start);
        if (pre_len == 0u || pre_len >= sizeof(v.prerelease)) {
            return OW_UPDATE_ERR_PARSE;
        }
        if (validate_semver_ident_list(pre_start, pre_len, 1) != 0) {
            return OW_UPDATE_ERR_PARSE;
        }
        memcpy(v.prerelease, pre_start, pre_len);
        v.prerelease[pre_len] = '\0';
        v.has_prerelease = 1;
        p = pre_end;
    }

    if (*p == '+') {
        const char *bld_start = p + 1;
        size_t bld_len = strlen(bld_start);
        if (bld_len == 0u || bld_len > 63u) {
            return OW_UPDATE_ERR_PARSE;
        }
        if (validate_semver_ident_list(bld_start, bld_len, 0) != 0) {
            return OW_UPDATE_ERR_PARSE;
        }
        p = bld_start + bld_len;
    }

    if (*p != '\0') {
        return OW_UPDATE_ERR_PARSE;
    }

    if (out_ver != NULL) {
        *out_ver = v;
    }
    return OW_UPDATE_OK;
}

static int semver_ident_all_digits(const char *s, size_t len)
{
    size_t i;
    if (len == 0u) return 0;
    for (i = 0u; i < len; i++) {
        if (s[i] < '0' || s[i] > '9') return 0;
    }
    return 1;
}

static int compare_prerelease(const char *a, const char *b)
{
    const char *pa = a;
    const char *pb = b;

    for (;;) {
        const char *ea = pa;
        const char *eb = pb;
        size_t la, lb;
        int na, nb;

        while (*ea != '\0' && *ea != '.') ea++;
        while (*eb != '\0' && *eb != '.') eb++;
        la = (size_t)(ea - pa);
        lb = (size_t)(eb - pb);

        na = semver_ident_all_digits(pa, la);
        nb = semver_ident_all_digits(pb, lb);

        if (na && nb) {
            /* No leading zeros guaranteed by parser -> longer digit run is larger. */
            if (la != lb) return (la < lb) ? -1 : 1;
            {
                int cmp = memcmp(pa, pb, la);
                if (cmp != 0) return (cmp < 0) ? -1 : 1;
            }
        } else if (na && !nb) {
            return -1; /* SemVer §11.4.3: numeric identifiers have lower precedence */
        } else if (!na && nb) {
            return 1;
        } else {
            size_t m = (la < lb) ? la : lb;
            int cmp = memcmp(pa, pb, m);
            if (cmp != 0) return (cmp < 0) ? -1 : 1;
            if (la != lb) return (la < lb) ? -1 : 1;
        }

        if (*ea == '\0' && *eb == '\0') return 0;
        if (*ea == '\0') return -1; /* larger set of fields has higher precedence */
        if (*eb == '\0') return 1;
        pa = ea + 1;
        pb = eb + 1;
    }
}

int ow_updater_semver_compare(const ow_semver *a, const ow_semver *b)
{
    if (a == NULL || b == NULL) return 0;
    if (a->major != b->major) return (a->major < b->major) ? -1 : 1;
    if (a->minor != b->minor) return (a->minor < b->minor) ? -1 : 1;
    if (a->patch != b->patch) return (a->patch < b->patch) ? -1 : 1;
    if (!a->has_prerelease && !b->has_prerelease) return 0;
    if (!a->has_prerelease && b->has_prerelease) return 1;  /* stable > prerelease */
    if (a->has_prerelease && !b->has_prerelease) return -1; /* prerelease < stable */
    return compare_prerelease(a->prerelease, b->prerelease);
}

/* ---------------------------------------------------------------------------
 * 2. Strict HTTPS URL & Exact-Host Allowlist Validation
 * --------------------------------------------------------------------------- */

static const char *const k_allowed_hosts[] = {
    "api.github.com",
    "github.com",
    "objects.githubusercontent.com",
    "release-assets.githubusercontent.com",
    "github-releases.githubusercontent.com"
};

static int host_is_allowlisted(const char *host_lower)
{
    size_t i;
    for (i = 0u; i < sizeof(k_allowed_hosts) / sizeof(k_allowed_hosts[0]); i++) {
        if (strcmp(host_lower, k_allowed_hosts[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

/* Strictly parse and validate an allowlisted HTTPS URL, extracting normalized
 * lowercase host and path+query so WinHTTP/redirect logic never diverges from
 * the validator. */
static int upd_parse_https_url(const char *url,
                               char *out_host, size_t host_cap,
                               char *out_path, size_t path_cap)
{
    size_t len;
    size_t i;
    const char *auth_start;
    const char *auth_end;
    const char *colon = NULL;
    size_t host_len;
    char host_lower[128];

    if (out_host != NULL && host_cap > 0u) out_host[0] = '\0';
    if (out_path != NULL && path_cap > 0u) out_path[0] = '\0';

    if (url == NULL || url[0] == '\0') {
        return OW_UPDATE_ERR_SECURITY;
    }
    len = strlen(url);
    if (len < 12u || len >= OW_UPD_PATH_CAP) {
        return OW_UPDATE_ERR_SECURITY;
    }
    /* Strict https:// scheme only (case-insensitive scheme, zero http:// downgrade). */
    if (!upd_ci_eq_n(url, "https://", 8u)) {
        return OW_UPDATE_ERR_SECURITY;
    }

    /* Reject control chars, whitespace, backslashes, fragments across entire URL. */
    for (i = 0u; i < len; i++) {
        unsigned char c = (unsigned char)url[i];
        if (c <= 0x20u || c >= 0x7Fu || c == '\\' || c == '#') {
            return OW_UPDATE_ERR_SECURITY;
        }
    }

    auth_start = url + 8;
    auth_end = auth_start;
    while (*auth_end != '\0' && *auth_end != '/' && *auth_end != '?') {
        unsigned char c = (unsigned char)*auth_end;
        /* Reject userinfo ('@'), percent-encoding in authority ('%'), brackets ('[',']'). */
        if (c == '@' || c == '%' || c == '[' || c == ']') {
            return OW_UPDATE_ERR_SECURITY;
        }
        if (c == ':') {
            if (colon != NULL) return OW_UPDATE_ERR_SECURITY; /* duplicate colon */
            colon = auth_end;
        }
        auth_end++;
    }

    if (colon != NULL) {
        const char *port_str = colon + 1;
        size_t port_len = (size_t)(auth_end - port_str);
        /* Only explicit :443 allowed (reject :80, :8443, empty port, non-digits). */
        if (port_len != 3u || memcmp(port_str, "443", 3u) != 0) {
            return OW_UPDATE_ERR_SECURITY;
        }
        host_len = (size_t)(colon - auth_start);
    } else {
        host_len = (size_t)(auth_end - auth_start);
    }

    if (host_len == 0u || host_len >= sizeof(host_lower)) {
        return OW_UPDATE_ERR_SECURITY;
    }
    for (i = 0u; i < host_len; i++) {
        unsigned char c = upd_lower((unsigned char)auth_start[i]);
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-')) {
            return OW_UPDATE_ERR_SECURITY;
        }
        host_lower[i] = (char)c;
    }
    host_lower[host_len] = '\0';

    if (!host_is_allowlisted(host_lower)) {
        return OW_UPDATE_ERR_SECURITY;
    }

    /* Require a '/' path (reject bare origin or '?query' without '/'). */
    if (*auth_end != '/') {
        return OW_UPDATE_ERR_SECURITY;
    }

    if (out_host != NULL && host_cap > 0u) {
        if (host_len >= host_cap) return OW_UPDATE_ERR_SECURITY;
        memcpy(out_host, host_lower, host_len + 1u);
    }
    if (out_path != NULL && path_cap > 0u) {
        size_t plen = strlen(auth_end);
        if (plen >= path_cap) return OW_UPDATE_ERR_SECURITY;
        memcpy(out_path, auth_end, plen + 1u);
    }
    return OW_UPDATE_OK;
}

int ow_updater_validate_url(const char *url)
{
    return upd_parse_https_url(url, NULL, 0u, NULL, 0u);
}

/* ---------------------------------------------------------------------------
 * 3. Platform Asset Matcher
 * --------------------------------------------------------------------------- */

static int asset_name_safe(const char *name)
{
    size_t i;
    if (name == NULL || name[0] == '\0') return 0;
    if (name[0] == '.') return 0;
    for (i = 0u; name[i] != '\0'; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c <= 0x20u || c >= 0x7Fu || c == '/' || c == '\\' || c == ':') {
            return 0;
        }
        if (c == '.' && name[i + 1u] == '.') return 0;
    }
    return (i <= 120u) ? 1 : 0;
}

static int match_expected_asset_pattern(const char *asset_name, const char *tag_name,
                                        const char *plat_suffix)
{
    char expected[160];
    int n;
    if (!asset_name_safe(asset_name) || tag_name == NULL || tag_name[0] == '\0' ||
        plat_suffix == NULL || plat_suffix[0] == '\0') {
        return 0;
    }
    /* Match both canonical "OpenOutwars-<tag>-<plat>" (release.yml) and
     * lowercase "openoutwars-<tag>-<plat>" (case-insensitive on prefix only). */
    n = snprintf(expected, sizeof(expected), "openoutwars-%s-%s", tag_name, plat_suffix);
    if (n <= 0 || (size_t)n >= sizeof(expected)) return 0;
    if (strlen(asset_name) != (size_t)n) return 0;
    if (!upd_ci_eq_n(asset_name, "openoutwars-", 12u)) return 0;
    return (strcmp(asset_name + 12, expected + 12) == 0) ? 1 : 0;
}

int ow_updater_match_asset_name(const char *asset_name, const char *tag_name,
                                const char *platform_id)
{
    const char *plat = (platform_id != NULL && platform_id[0] != '\0')
                     ? platform_id : ow_updater_platform_id();

    if (strcmp(plat, "windows-x64") == 0) {
        return match_expected_asset_pattern(asset_name, tag_name, "windows-x64.zip");
    }
    if (strcmp(plat, "windows-arm64") == 0) {
        return match_expected_asset_pattern(asset_name, tag_name, "windows-arm64.zip");
    }
    if (strcmp(plat, "macos-arm64") == 0) {
        return match_expected_asset_pattern(asset_name, tag_name, "macos-arm64.tar.gz");
    }
    if (strcmp(plat, "macos-x64") == 0) {
        return match_expected_asset_pattern(asset_name, tag_name, "macos-x64.tar.gz");
    }
    if (strcmp(plat, "linux-x64") == 0) {
        return match_expected_asset_pattern(asset_name, tag_name, "linux-x64.tar.gz");
    }
    if (strcmp(plat, "linux-arm64") == 0) {
        return match_expected_asset_pattern(asset_name, tag_name, "linux-arm64.tar.gz");
    }
    if (strcmp(plat, "android-arm64") == 0) {
        if (match_expected_asset_pattern(asset_name, tag_name, "android-arm64.apk")) return 2;
        if (match_expected_asset_pattern(asset_name, tag_name, "android-universal.apk")) return 1;
        return 0;
    }
    if (strcmp(plat, "android-universal") == 0) {
        return match_expected_asset_pattern(asset_name, tag_name, "android-universal.apk");
    }
    if (strcmp(plat, "wasm-webgl2") == 0) {
        return match_expected_asset_pattern(asset_name, tag_name, "wasm-webgl2.zip");
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * 4. Strict Depth-Bounded JSON Parser for GitHub Releases API
 * --------------------------------------------------------------------------- */

typedef struct upd_jcur {
    const char *s;
    size_t      len;
    size_t      pos;
    int         depth;
} upd_jcur;

static void j_skip_ws(upd_jcur *c)
{
    while (c->pos < c->len) {
        unsigned char ch = (unsigned char)c->s[c->pos];
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            c->pos++;
        } else {
            break;
        }
    }
}

static int j_hex_val(unsigned char ch)
{
    if (ch >= '0' && ch <= '9') return (int)(ch - '0');
    if (ch >= 'a' && ch <= 'f') return (int)(ch - 'a' + 10);
    if (ch >= 'A' && ch <= 'F') return (int)(ch - 'A' + 10);
    return -1;
}

static int j_parse_string(upd_jcur *c, char *out, size_t cap, int *out_truncated)
{
    size_t o = 0u;
    if (out_truncated != NULL) *out_truncated = 0;
    j_skip_ws(c);
    if (c->pos >= c->len || c->s[c->pos] != '"') return -1;
    c->pos++;

    while (c->pos < c->len) {
        unsigned char ch = (unsigned char)c->s[c->pos++];
        if (ch == '"') {
            if (out != NULL && cap > 0u) out[o] = '\0';
            return 0;
        }
        if (ch < 0x20u) {
            return -1; /* unescaped control character illegal in RFC 8259 */
        }
        if (ch == '\\') {
            unsigned char esc;
            if (c->pos >= c->len) return -1;
            esc = (unsigned char)c->s[c->pos++];
            switch (esc) {
            case '"':  ch = '"';  break;
            case '\\': ch = '\\'; break;
            case '/':  ch = '/';  break;
            case 'b':  ch = '\b'; break;
            case 'f':  ch = '\f'; break;
            case 'n':  ch = '\n'; break;
            case 'r':  ch = '\r'; break;
            case 't':  ch = '\t'; break;
            case 'u': {
                int h0, h1, h2, h3;
                uint32_t cp;
                if (c->pos + 4u > c->len) return -1;
                h0 = j_hex_val((unsigned char)c->s[c->pos + 0u]);
                h1 = j_hex_val((unsigned char)c->s[c->pos + 1u]);
                h2 = j_hex_val((unsigned char)c->s[c->pos + 2u]);
                h3 = j_hex_val((unsigned char)c->s[c->pos + 3u]);
                if (h0 < 0 || h1 < 0 || h2 < 0 || h3 < 0) return -1;
                c->pos += 4u;
                cp = ((uint32_t)h0 << 12u) | ((uint32_t)h1 << 8u) |
                     ((uint32_t)h2 << 4u) | (uint32_t)h3;
                if (cp == 0u) return -1; /* reject NUL injection */
                ch = (cp < 0x80u) ? (unsigned char)cp : (unsigned char)'?';
                break;
            }
            default:
                return -1;
            }
        }
        if (out != NULL && cap > 0u) {
            if (o + 1u < cap) {
                out[o++] = (char)ch;
            } else if (out_truncated != NULL) {
                *out_truncated = 1;
            }
        }
    }
    return -1; /* unterminated string */
}

static int j_parse_u64(upd_jcur *c, uint64_t *out_val)
{
    uint64_t acc = 0u;
    size_t digits = 0u;

    j_skip_ws(c);
    if (c->pos >= c->len) return -1;
    if (c->s[c->pos] == '-') return -1;
    if (c->s[c->pos] == '0' && c->pos + 1u < c->len &&
        c->s[c->pos + 1u] >= '0' && c->s[c->pos + 1u] <= '9') {
        return -1;
    }
    while (c->pos < c->len && c->s[c->pos] >= '0' && c->s[c->pos] <= '9') {
        uint64_t d = (uint64_t)(c->s[c->pos] - '0');
        if (acc > (UINT64_MAX - d) / 10u) return -1;
        acc = acc * 10u + d;
        digits++;
        c->pos++;
    }
    if (digits == 0u) return -1;
    /* Reject fractional/exponent numbers where integer is required. */
    if (c->pos < c->len && (c->s[c->pos] == '.' || c->s[c->pos] == 'e' || c->s[c->pos] == 'E')) {
        return -1;
    }
    if (out_val != NULL) *out_val = acc;
    return 0;
}

static int j_parse_bool(upd_jcur *c, int *out_b)
{
    j_skip_ws(c);
    if (c->pos + 4u <= c->len && memcmp(c->s + c->pos, "true", 4u) == 0) {
        c->pos += 4u;
        if (out_b != NULL) *out_b = 1;
        return 0;
    }
    if (c->pos + 5u <= c->len && memcmp(c->s + c->pos, "false", 5u) == 0) {
        c->pos += 5u;
        if (out_b != NULL) *out_b = 0;
        return 0;
    }
    return -1;
}

static int j_skip_number(upd_jcur *c)
{
    size_t start;
    j_skip_ws(c);
    if (c->pos >= c->len) return -1;
    if (c->s[c->pos] == '-') c->pos++;
    if (c->pos >= c->len || c->s[c->pos] < '0' || c->s[c->pos] > '9') return -1;
    if (c->s[c->pos] == '0') {
        c->pos++;
    } else {
        while (c->pos < c->len && c->s[c->pos] >= '0' && c->s[c->pos] <= '9') c->pos++;
    }
    if (c->pos < c->len && c->s[c->pos] == '.') {
        c->pos++;
        start = c->pos;
        while (c->pos < c->len && c->s[c->pos] >= '0' && c->s[c->pos] <= '9') c->pos++;
        if (c->pos == start) return -1;
    }
    if (c->pos < c->len && (c->s[c->pos] == 'e' || c->s[c->pos] == 'E')) {
        c->pos++;
        if (c->pos < c->len && (c->s[c->pos] == '+' || c->s[c->pos] == '-')) c->pos++;
        start = c->pos;
        while (c->pos < c->len && c->s[c->pos] >= '0' && c->s[c->pos] <= '9') c->pos++;
        if (c->pos == start) return -1;
    }
    return 0;
}

static int j_skip_value(upd_jcur *c);

static int j_skip_array(upd_jcur *c)
{
    if (++c->depth > OW_UPD_JSON_MAX_DEPTH) return -1;
    c->pos++; /* '[' */
    j_skip_ws(c);
    if (c->pos < c->len && c->s[c->pos] == ']') {
        c->pos++;
        c->depth--;
        return 0;
    }
    for (;;) {
        if (j_skip_value(c) != 0) return -1;
        j_skip_ws(c);
        if (c->pos >= c->len) return -1;
        if (c->s[c->pos] == ']') {
            c->pos++;
            c->depth--;
            return 0;
        }
        if (c->s[c->pos] != ',') return -1;
        c->pos++;
    }
}

static int j_skip_object(upd_jcur *c)
{
    if (++c->depth > OW_UPD_JSON_MAX_DEPTH) return -1;
    c->pos++; /* '{' */
    j_skip_ws(c);
    if (c->pos < c->len && c->s[c->pos] == '}') {
        c->pos++;
        c->depth--;
        return 0;
    }
    for (;;) {
        if (j_parse_string(c, NULL, 0u, NULL) != 0) return -1;
        j_skip_ws(c);
        if (c->pos >= c->len || c->s[c->pos] != ':') return -1;
        c->pos++;
        if (j_skip_value(c) != 0) return -1;
        j_skip_ws(c);
        if (c->pos >= c->len) return -1;
        if (c->s[c->pos] == '}') {
            c->pos++;
            c->depth--;
            return 0;
        }
        if (c->s[c->pos] != ',') return -1;
        c->pos++;
    }
}

static int j_skip_value(upd_jcur *c)
{
    j_skip_ws(c);
    if (c->pos >= c->len) return -1;
    switch (c->s[c->pos]) {
    case '"': return j_parse_string(c, NULL, 0u, NULL);
    case '{': return j_skip_object(c);
    case '[': return j_skip_array(c);
    case 't':
        if (c->pos + 4u <= c->len && memcmp(c->s + c->pos, "true", 4u) == 0) {
            c->pos += 4u;
            return 0;
        }
        return -1;
    case 'f':
        if (c->pos + 5u <= c->len && memcmp(c->s + c->pos, "false", 5u) == 0) {
            c->pos += 5u;
            return 0;
        }
        return -1;
    case 'n':
        if (c->pos + 4u <= c->len && memcmp(c->s + c->pos, "null", 4u) == 0) {
            c->pos += 4u;
            return 0;
        }
        return -1;
    default:
        return j_skip_number(c);
    }
}

typedef struct parsed_asset {
    char     name[128];
    char     url[1024];
    uint64_t size;
    int      url_truncated;
    int      name_truncated;
} parsed_asset;

static int j_parse_asset_object(upd_jcur *c, parsed_asset *out_a)
{
    memset(out_a, 0, sizeof(*out_a));
    j_skip_ws(c);
    if (c->pos >= c->len || c->s[c->pos] != '{') return -1;
    if (++c->depth > OW_UPD_JSON_MAX_DEPTH) return -1;
    c->pos++;
    j_skip_ws(c);
    if (c->pos < c->len && c->s[c->pos] == '}') {
        c->pos++;
        c->depth--;
        return 0;
    }

    for (;;) {
        char key[64];
        int key_trunc = 0;
        if (j_parse_string(c, key, sizeof(key), &key_trunc) != 0) return -1;
        j_skip_ws(c);
        if (c->pos >= c->len || c->s[c->pos] != ':') return -1;
        c->pos++;
        j_skip_ws(c);

        if (!key_trunc && strcmp(key, "name") == 0) {
            if (c->pos < c->len && c->s[c->pos] == '"') {
                if (j_parse_string(c, out_a->name, sizeof(out_a->name), &out_a->name_truncated) != 0) return -1;
            } else if (j_skip_value(c) != 0) {
                return -1;
            }
        } else if (!key_trunc && strcmp(key, "browser_download_url") == 0) {
            if (c->pos < c->len && c->s[c->pos] == '"') {
                if (j_parse_string(c, out_a->url, sizeof(out_a->url), &out_a->url_truncated) != 0) return -1;
            } else if (j_skip_value(c) != 0) {
                return -1;
            }
        } else if (!key_trunc && strcmp(key, "size") == 0) {
            if (j_parse_u64(c, &out_a->size) != 0) return -1;
        } else {
            if (j_skip_value(c) != 0) return -1;
        }

        j_skip_ws(c);
        if (c->pos >= c->len) return -1;
        if (c->s[c->pos] == '}') {
            c->pos++;
            c->depth--;
            return 0;
        }
        if (c->s[c->pos] != ',') return -1;
        c->pos++;
    }
}

typedef struct parsed_release_raw {
    ow_update_release_info info;
    int                    asset_priority;
    int                    security_violation;
    /* Buffer assets temporarily because in JSON "assets" may appear before "tag_name". */
    parsed_asset          *assets;
    size_t                 asset_count;
    size_t                 asset_cap;
} parsed_release_raw;

static void raw_rel_free(parsed_release_raw *r)
{
    free(r->assets);
    r->assets = NULL;
    r->asset_count = 0u;
    r->asset_cap = 0u;
}

static int j_parse_release_object(upd_jcur *c, const char *platform_id,
                                  parsed_release_raw *out_r)
{
    size_t i;

    memset(out_r, 0, sizeof(*out_r));
    j_skip_ws(c);
    if (c->pos >= c->len || c->s[c->pos] != '{') return -1;
    if (++c->depth > OW_UPD_JSON_MAX_DEPTH) return -1;
    c->pos++;
    j_skip_ws(c);
    if (c->pos < c->len && c->s[c->pos] == '}') {
        c->pos++;
        c->depth--;
        return 0;
    }

    for (;;) {
        char key[64];
        int key_trunc = 0;
        if (j_parse_string(c, key, sizeof(key), &key_trunc) != 0) {
            raw_rel_free(out_r);
            return -1;
        }
        j_skip_ws(c);
        if (c->pos >= c->len || c->s[c->pos] != ':') {
            raw_rel_free(out_r);
            return -1;
        }
        c->pos++;
        j_skip_ws(c);

        if (!key_trunc && strcmp(key, "tag_name") == 0) {
            int trunc = 0;
            if (c->pos < c->len && c->s[c->pos] == '"') {
                if (j_parse_string(c, out_r->info.tag_name, sizeof(out_r->info.tag_name), &trunc) != 0 || trunc) {
                    raw_rel_free(out_r);
                    return -1;
                }
            } else if (j_skip_value(c) != 0) {
                raw_rel_free(out_r);
                return -1;
            }
        } else if (!key_trunc && strcmp(key, "name") == 0) {
            if (c->pos < c->len && c->s[c->pos] == '"') {
                if (j_parse_string(c, out_r->info.release_name, sizeof(out_r->info.release_name), NULL) != 0) {
                    raw_rel_free(out_r);
                    return -1;
                }
            } else if (j_skip_value(c) != 0) {
                raw_rel_free(out_r);
                return -1;
            }
        } else if (!key_trunc && strcmp(key, "html_url") == 0) {
            int trunc = 0;
            if (c->pos < c->len && c->s[c->pos] == '"') {
                if (j_parse_string(c, out_r->info.html_url, sizeof(out_r->info.html_url), &trunc) != 0) {
                    raw_rel_free(out_r);
                    return -1;
                }
                if (trunc) out_r->security_violation = 1;
            } else if (j_skip_value(c) != 0) {
                raw_rel_free(out_r);
                return -1;
            }
        } else if (!key_trunc && strcmp(key, "published_at") == 0) {
            if (c->pos < c->len && c->s[c->pos] == '"') {
                if (j_parse_string(c, out_r->info.published_at, sizeof(out_r->info.published_at), NULL) != 0) {
                    raw_rel_free(out_r);
                    return -1;
                }
            } else if (j_skip_value(c) != 0) {
                raw_rel_free(out_r);
                return -1;
            }
        } else if (!key_trunc && strcmp(key, "prerelease") == 0) {
            if (j_parse_bool(c, &out_r->info.prerelease) != 0) {
                raw_rel_free(out_r);
                return -1;
            }
        } else if (!key_trunc && strcmp(key, "draft") == 0) {
            if (j_parse_bool(c, &out_r->info.draft) != 0) {
                raw_rel_free(out_r);
                return -1;
            }
        } else if (!key_trunc && strcmp(key, "assets") == 0) {
            if (c->pos >= c->len || c->s[c->pos] != '[') {
                raw_rel_free(out_r);
                return -1;
            }
            if (++c->depth > OW_UPD_JSON_MAX_DEPTH) {
                raw_rel_free(out_r);
                return -1;
            }
            c->pos++;
            j_skip_ws(c);
            if (c->pos < c->len && c->s[c->pos] == ']') {
                c->pos++;
                c->depth--;
            } else {
                for (;;) {
                    parsed_asset a;
                    if (j_parse_asset_object(c, &a) != 0) {
                        raw_rel_free(out_r);
                        return -1;
                    }
                    if (out_r->asset_count < 128u) {
                        if (out_r->asset_count == out_r->asset_cap) {
                            size_t ncap = (out_r->asset_cap == 0u) ? 16u : (out_r->asset_cap * 2u);
                            parsed_asset *next = (parsed_asset *)realloc(out_r->assets, ncap * sizeof(parsed_asset));
                            if (next == NULL) {
                                raw_rel_free(out_r);
                                return -1;
                            }
                            out_r->assets = next;
                            out_r->asset_cap = ncap;
                        }
                        out_r->assets[out_r->asset_count++] = a;
                    }
                    j_skip_ws(c);
                    if (c->pos >= c->len) {
                        raw_rel_free(out_r);
                        return -1;
                    }
                    if (c->s[c->pos] == ']') {
                        c->pos++;
                        c->depth--;
                        break;
                    }
                    if (c->s[c->pos] != ',') {
                        raw_rel_free(out_r);
                        return -1;
                    }
                    c->pos++;
                }
            }
        } else {
            if (j_skip_value(c) != 0) {
                raw_rel_free(out_r);
                return -1;
            }
        }

        j_skip_ws(c);
        if (c->pos >= c->len) {
            raw_rel_free(out_r);
            return -1;
        }
        if (c->s[c->pos] == '}') {
            c->pos++;
            c->depth--;
            break;
        }
        if (c->s[c->pos] != ',') {
            raw_rel_free(out_r);
            return -1;
        }
        c->pos++;
    }

    /* Post-process: validate html_url (if present) and match platform + SHA256SUMS.txt assets. */
    if (out_r->info.html_url[0] != '\0' &&
        ow_updater_validate_url(out_r->info.html_url) != OW_UPDATE_OK) {
        out_r->security_violation = 1;
    }

    if (out_r->info.tag_name[0] != '\0') {
        const char *ver_s = (out_r->info.tag_name[0] == 'v' || out_r->info.tag_name[0] == 'V')
                          ? (out_r->info.tag_name + 1) : out_r->info.tag_name;
        upd_copy_str(out_r->info.version, sizeof(out_r->info.version), ver_s);
    }

    for (i = 0u; i < out_r->asset_count; i++) {
        const parsed_asset *a = &out_r->assets[i];
        if (a->name_truncated || !asset_name_safe(a->name)) continue;

        if (strcmp(a->name, "SHA256SUMS.txt") == 0) {
            if (a->url_truncated || ow_updater_validate_url(a->url) != OW_UPDATE_OK) {
                out_r->security_violation = 1;
            } else if (a->size <= (uint64_t)OW_UPDATER_MAX_SUMS_BYTES) {
                out_r->info.has_checksums  = 1;
                out_r->info.checksums_size = a->size;
                upd_copy_str(out_r->info.checksums_url, sizeof(out_r->info.checksums_url), a->url);
            }
        } else if (strcmp(a->name, "SHA256SUMS.txt.minisig") == 0) {
            if (a->url_truncated || ow_updater_validate_url(a->url) != OW_UPDATE_OK) {
                out_r->security_violation = 1;
            } else if (a->size <= (uint64_t)OW_UPDATER_MAX_SIG_BYTES) {
                out_r->info.has_signature  = 1;
                out_r->info.signature_size = a->size;
                upd_copy_str(out_r->info.signature_url, sizeof(out_r->info.signature_url), a->url);
            }
        } else if (out_r->info.tag_name[0] != '\0') {
            int prio = ow_updater_match_asset_name(a->name, out_r->info.tag_name, platform_id);
            if (prio > out_r->asset_priority) {
                if (a->url_truncated || ow_updater_validate_url(a->url) != OW_UPDATE_OK) {
                    out_r->security_violation = 1;
                } else if (a->size <= OW_UPDATER_MAX_ARCHIVE_BYTES) {
                    out_r->asset_priority  = prio;
                    out_r->info.has_asset  = 1;
                    out_r->info.asset_size = a->size;
                    upd_copy_str(out_r->info.asset_name, sizeof(out_r->info.asset_name), a->name);
                    upd_copy_str(out_r->info.asset_url, sizeof(out_r->info.asset_url), a->url);
                }
            }
        }
    }

    raw_rel_free(out_r);
    return 0;
}

int ow_updater_parse_release_json(const char *json, size_t json_len,
                                  ow_update_channel channel,
                                  const char *platform_id,
                                  ow_update_release_info *out_info)
{
    upd_jcur cur;
    int found = 0;
    int sec_seen = 0;
    ow_update_release_info best;

    if (out_info != NULL) memset(out_info, 0, sizeof(*out_info));
    if (json == NULL || json_len == 0u || json_len > OW_UPDATER_MAX_JSON_BYTES || out_info == NULL) {
        return OW_UPDATE_ERR_PARSE;
    }
    if (memchr(json, '\0', json_len) != NULL) {
        return OW_UPDATE_ERR_PARSE;
    }

    memset(&cur, 0, sizeof(cur));
    cur.s   = json;
    cur.len = json_len;
    memset(&best, 0, sizeof(best));

    j_skip_ws(&cur);
    if (cur.pos >= cur.len) return OW_UPDATE_ERR_PARSE;

    if (cur.s[cur.pos] == '{') {
        parsed_release_raw r;
        if (j_parse_release_object(&cur, platform_id, &r) != 0) {
            return OW_UPDATE_ERR_PARSE;
        }
        j_skip_ws(&cur);
        if (cur.pos != cur.len) return OW_UPDATE_ERR_PARSE;
        if (r.security_violation) return OW_UPDATE_ERR_SECURITY;
        if (r.info.draft) return OW_UPDATE_ERR_PARSE;
        if (channel == OW_UPDATE_CHANNEL_STABLE && r.info.prerelease) {
            return OW_UPDATE_ERR_PARSE;
        }
        if (ow_updater_semver_parse(r.info.tag_name, &r.info.semver) != OW_UPDATE_OK) {
            return OW_UPDATE_ERR_PARSE;
        }
        *out_info = r.info;
        return OW_UPDATE_OK;
    }

    if (cur.s[cur.pos] == '[') {
        if (++cur.depth > OW_UPD_JSON_MAX_DEPTH) return OW_UPDATE_ERR_PARSE;
        cur.pos++;
        j_skip_ws(&cur);
        if (cur.pos < cur.len && cur.s[cur.pos] == ']') {
            cur.pos++;
            cur.depth--;
            j_skip_ws(&cur);
            if (cur.pos != cur.len) return OW_UPDATE_ERR_PARSE;
            return OW_UPDATE_ERR_PARSE;
        }
        for (;;) {
            parsed_release_raw r;
            if (j_parse_release_object(&cur, platform_id, &r) != 0) {
                return OW_UPDATE_ERR_PARSE;
            }
            if (!r.info.draft &&
                (channel == OW_UPDATE_CHANNEL_PRERELEASE || !r.info.prerelease) &&
                ow_updater_semver_parse(r.info.tag_name, &r.info.semver) == OW_UPDATE_OK) {
                if (r.security_violation) {
                    sec_seen = 1;
                } else if (!found || ow_updater_semver_compare(&r.info.semver, &best.semver) > 0) {
                    best  = r.info;
                    found = 1;
                }
            }
            j_skip_ws(&cur);
            if (cur.pos >= cur.len) return OW_UPDATE_ERR_PARSE;
            if (cur.s[cur.pos] == ']') {
                cur.pos++;
                cur.depth--;
                break;
            }
            if (cur.s[cur.pos] != ',') return OW_UPDATE_ERR_PARSE;
            cur.pos++;
        }
        j_skip_ws(&cur);
        if (cur.pos != cur.len) return OW_UPDATE_ERR_PARSE;
        if (sec_seen && !found) return OW_UPDATE_ERR_SECURITY;
        if (!found) return OW_UPDATE_ERR_PARSE;
        *out_info = best;
        return OW_UPDATE_OK;
    }

    return OW_UPDATE_ERR_PARSE;
}

/* ---------------------------------------------------------------------------
 * 5. Mandatory SHA256SUMS.txt Parser & Constant-Time Verification
 * --------------------------------------------------------------------------- */

int ow_updater_parse_sha256sums(const char *sums_text, size_t sums_len,
                                const char *asset_name,
                                char out_hex[OW_SHA256_HEX_SIZE])
{
    size_t pos = 0u;
    int found = 0;
    char found_hex[OW_SHA256_HEX_SIZE];

    if (out_hex != NULL) out_hex[0] = '\0';
    if (sums_text == NULL || sums_len == 0u || sums_len > OW_UPDATER_MAX_SUMS_BYTES ||
        !asset_name_safe(asset_name) || out_hex == NULL) {
        return OW_UPDATE_ERR_CHECKSUM_MISSING;
    }
    if (memchr(sums_text, '\0', sums_len) != NULL) {
        return OW_UPDATE_ERR_PARSE;
    }
    memset(found_hex, 0, sizeof(found_hex));

    while (pos < sums_len) {
        size_t line_start = pos;
        size_t line_end;
        size_t line_len;
        const char *line;
        const char *fname;
        size_t fname_len;
        size_t i;
        char hex_norm[OW_SHA256_HEX_SIZE];

        while (pos < sums_len && sums_text[pos] != '\n') {
            pos++;
        }
        line_end = pos;
        if (pos < sums_len && sums_text[pos] == '\n') {
            pos++;
        }
        if (line_end > line_start && sums_text[line_end - 1u] == '\r') {
            line_end--;
        }
        line_len = line_end - line_start;
        line = sums_text + line_start;

        if (line_len == 0u || line[0] == '#') {
            continue;
        }
        /* Strictly `<64-hex><space><space|*><filename>` (66 prefix bytes + >=1 char). */
        if (line_len < 67u) {
            return OW_UPDATE_ERR_PARSE;
        }
        for (i = 0u; i < 64u; i++) {
            if (!upd_is_hex((unsigned char)line[i])) {
                return OW_UPDATE_ERR_PARSE;
            }
            hex_norm[i] = (char)upd_lower((unsigned char)line[i]);
        }
        hex_norm[64] = '\0';

        if (line[64] != ' ' || (line[65] != ' ' && line[65] != '*')) {
            return OW_UPDATE_ERR_PARSE;
        }

        fname = line + 66;
        fname_len = line_len - 66u;
        if (fname_len >= 2u && fname[0] == '.' && fname[1] == '/') {
            fname += 2;
            fname_len -= 2u;
        }
        if (fname_len == 0u) {
            return OW_UPDATE_ERR_PARSE;
        }
        /* Reject control characters or path separators in listed filenames. */
        for (i = 0u; i < fname_len; i++) {
            unsigned char c = (unsigned char)fname[i];
            if (c < 0x20u || c >= 0x7Fu || c == '/' || c == '\\') {
                return OW_UPDATE_ERR_PARSE;
            }
        }

        if (fname_len == strlen(asset_name) && memcmp(fname, asset_name, fname_len) == 0) {
            if (found && !upd_ct_eq_64(found_hex, hex_norm)) {
                return OW_UPDATE_ERR_CHECKSUM_MISMATCH; /* conflicting duplicate entry */
            }
            memcpy(found_hex, hex_norm, OW_SHA256_HEX_SIZE);
            found = 1;
        }
    }

    if (!found) {
        return OW_UPDATE_ERR_CHECKSUM_MISSING;
    }
    memcpy(out_hex, found_hex, OW_SHA256_HEX_SIZE);
    return OW_UPDATE_OK;
}

static int upd_sha256_file(const char *path, char out_hex[OW_SHA256_HEX_SIZE])
{
    FILE *fp;
    ow_sha256_ctx ctx;
    uint8_t buf[32768];
    uint8_t digest[OW_SHA256_DIGEST_SIZE];
    size_t n;

    if (out_hex != NULL) out_hex[0] = '\0';
    if (path == NULL || path[0] == '\0' || out_hex == NULL) {
        return OW_UPDATE_ERR_INVALID;
    }
    fp = fopen(path, "rb");
    if (fp == NULL) {
        return OW_UPDATE_ERR_IO;
    }
    ow_sha256_init(&ctx);
    while ((n = fread(buf, 1u, sizeof(buf), fp)) > 0u) {
        ow_sha256_update(&ctx, buf, n);
    }
    if (ferror(fp)) {
        fclose(fp);
        return OW_UPDATE_ERR_IO;
    }
    fclose(fp);
    ow_sha256_final(&ctx, digest);
    ow_sha256_to_hex(digest, out_hex);
    return OW_UPDATE_OK;
}

int ow_updater_verify_file_sha256sums(const char *file_path,
                                      const char *sums_text, size_t sums_len,
                                      const char *asset_name,
                                      char out_expected_hex[OW_SHA256_HEX_SIZE],
                                      char out_actual_hex[OW_SHA256_HEX_SIZE])
{
    char expected[OW_SHA256_HEX_SIZE];
    char actual[OW_SHA256_HEX_SIZE];
    int rc;

    if (out_expected_hex != NULL) out_expected_hex[0] = '\0';
    if (out_actual_hex != NULL) out_actual_hex[0] = '\0';

    rc = ow_updater_parse_sha256sums(sums_text, sums_len, asset_name, expected);
    if (rc != OW_UPDATE_OK) return rc;
    if (out_expected_hex != NULL) memcpy(out_expected_hex, expected, OW_SHA256_HEX_SIZE);

    rc = upd_sha256_file(file_path, actual);
    if (rc != OW_UPDATE_OK) return rc;
    if (out_actual_hex != NULL) memcpy(out_actual_hex, actual, OW_SHA256_HEX_SIZE);

    if (!upd_ct_eq_64(expected, actual)) {
        return OW_UPDATE_ERR_CHECKSUM_MISMATCH;
    }
    return OW_UPDATE_OK;
}

/* ---------------------------------------------------------------------------
 * 6. Archive Path Sanitization (Zip/Tar-Slip + Windows DOS Reserved Names)
 * --------------------------------------------------------------------------- */

static int is_windows_dos_reserved(const char *seg, size_t seg_len)
{
    /* Match CON, PRN, AUX, NUL, COM1..COM9, LPT1..LPT9 case-insensitively,
     * either exact or before the first '.' (e.g. "CON.txt", "nul.exe"). */
    size_t base_len = 0u;
    while (base_len < seg_len && seg[base_len] != '.') {
        base_len++;
    }
    if (base_len == 3u) {
        if (upd_ci_eq_n(seg, "CON", 3u) ||
            upd_ci_eq_n(seg, "PRN", 3u) ||
            upd_ci_eq_n(seg, "AUX", 3u) ||
            upd_ci_eq_n(seg, "NUL", 3u)) {
            return 1;
        }
    } else if (base_len == 4u) {
        if ((upd_ci_eq_n(seg, "COM", 3u) || upd_ci_eq_n(seg, "LPT", 3u)) &&
            seg[3] >= '1' && seg[3] <= '9') {
            return 1;
        }
    }
    return 0;
}

int ow_updater_sanitize_archive_path(const char *raw, size_t raw_len,
                                     char *out_rel, size_t out_cap, int *out_is_dir)
{
    size_t i = 0u;
    size_t out_len = 0u;
    uint32_t depth = 0u;
    int is_dir = 0;

    if (out_rel != NULL && out_cap > 0u) out_rel[0] = '\0';
    if (out_is_dir != NULL) *out_is_dir = 0;

    if (raw == NULL || raw_len == 0u || out_rel == NULL || out_cap < 2u) {
        return OW_UPDATE_ERR_SECURITY;
    }
    if (raw_len >= OW_UPD_PATH_CAP) {
        return OW_UPDATE_ERR_SECURITY;
    }
    /* Reject absolute paths and backslashes upfront. */
    if (raw[0] == '/' || raw[0] == '\\') {
        return OW_UPDATE_ERR_SECURITY;
    }
    if (raw[raw_len - 1u] == '/') {
        is_dir = 1;
    }

    while (i < raw_len) {
        size_t seg_start;
        size_t seg_len;

        while (i < raw_len && raw[i] == '/') {
            i++;
        }
        if (i >= raw_len) break;

        seg_start = i;
        while (i < raw_len && raw[i] != '/') {
            unsigned char c = (unsigned char)raw[i];
            if (c < 0x20u || c == 0x7Fu || c == '\\' || c == ':' ||
                c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
                return OW_UPDATE_ERR_SECURITY;
            }
            i++;
        }
        seg_len = i - seg_start;
        if (seg_len == 0u) continue;

        /* Reject parent traversal ("..") and dot-only segments beyond leading "./". */
        if (seg_len == 2u && raw[seg_start] == '.' && raw[seg_start + 1u] == '.') {
            return OW_UPDATE_ERR_SECURITY;
        }
        if (seg_len == 1u && raw[seg_start] == '.') {
            continue;
        }
        /* Reject trailing space or trailing dot (Windows normalization bypass). */
        if (raw[seg_start + seg_len - 1u] == ' ' || raw[seg_start + seg_len - 1u] == '.') {
            return OW_UPDATE_ERR_SECURITY;
        }
        if (is_windows_dos_reserved(raw + seg_start, seg_len)) {
            return OW_UPDATE_ERR_SECURITY;
        }
        if (++depth > OW_UPD_TAR_MAX_DEPTH) {
            return OW_UPDATE_ERR_SECURITY;
        }

        if (out_len > 0u) {
            if (out_len + 1u >= out_cap) return OW_UPDATE_ERR_SECURITY;
            out_rel[out_len++] = '/';
        }
        if (out_len + seg_len >= out_cap) return OW_UPDATE_ERR_SECURITY;
        memcpy(out_rel + out_len, raw + seg_start, seg_len);
        out_len += seg_len;
    }

    if (out_len == 0u) {
        if (is_dir) {
            out_rel[0] = '\0';
            if (out_is_dir != NULL) *out_is_dir = 1;
            return OW_UPDATE_OK;
        }
        return OW_UPDATE_ERR_SECURITY;
    }

    out_rel[out_len] = '\0';
    if (out_is_dir != NULL) *out_is_dir = is_dir;
    return OW_UPDATE_OK;
}

/* ---------------------------------------------------------------------------
 * 7. Safe Filesystem Primitives (Zero Symlink Following, Zero Shell Calls)
 * --------------------------------------------------------------------------- */

#if defined(_WIN32)
static int upd_utf8_to_wide(const char *utf8, wchar_t *out_w, int out_cap)
{
    int n;
    if (utf8 == NULL || out_w == NULL || out_cap <= 0) return -1;
    n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, out_w, out_cap);
    if (n <= 0) {
        n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, out_w, out_cap);
    }
    return (n > 0) ? 0 : -1;
}

static int upd_wide_to_utf8(const wchar_t *w, char *out_u8, int out_cap)
{
    int n;
    if (w == NULL || out_u8 == NULL || out_cap <= 0) return -1;
    n = WideCharToMultiByte(CP_UTF8, 0, w, -1, out_u8, out_cap, NULL, NULL);
    return (n > 0) ? 0 : -1;
}
#endif

static int upd_join_path(const char *a, const char *b, char *out, size_t cap)
{
    size_t la;
    int has_sep;
    int n;
    if (a == NULL || b == NULL || out == NULL || cap == 0u) return -1;
    la = strlen(a);
    has_sep = (la > 0u && (a[la - 1u] == '/' || a[la - 1u] == '\\'));
    n = snprintf(out, cap, "%s%s%s", a, has_sep ? "" : "/", b);
    return (n < 0 || (size_t)n >= cap) ? -1 : 0;
}

static int upd_is_symlink(const char *path)
{
    if (path == NULL || path[0] == '\0') return 0;
#if defined(_WIN32)
    {
        wchar_t wp[OW_UPD_PATH_CAP];
        DWORD attr;
        if (upd_utf8_to_wide(path, wp, (int)OW_UPD_PATH_CAP) != 0) return 0;
        attr = GetFileAttributesW(wp);
        return (attr != INVALID_FILE_ATTRIBUTES &&
                (attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) ? 1 : 0;
    }
#else
    {
        struct stat st;
        if (lstat(path, &st) != 0) return 0;
        return S_ISLNK(st.st_mode) ? 1 : 0;
    }
#endif
}

static int upd_is_regular_file(const char *path)
{
    if (path == NULL || path[0] == '\0') return 0;
#if defined(_WIN32)
    {
        wchar_t wp[OW_UPD_PATH_CAP];
        DWORD attr;
        if (upd_utf8_to_wide(path, wp, (int)OW_UPD_PATH_CAP) != 0) return 0;
        attr = GetFileAttributesW(wp);
        return (attr != INVALID_FILE_ATTRIBUTES &&
                (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == 0u) ? 1 : 0;
    }
#else
    {
        struct stat st;
        if (lstat(path, &st) != 0) return 0;
        return S_ISREG(st.st_mode) ? 1 : 0;
    }
#endif
}

static int upd_is_dir_nofollow(const char *path)
{
    if (path == NULL || path[0] == '\0') return 0;
#if defined(_WIN32)
    {
        wchar_t wp[OW_UPD_PATH_CAP];
        DWORD attr;
        if (upd_utf8_to_wide(path, wp, (int)OW_UPD_PATH_CAP) != 0) return 0;
        attr = GetFileAttributesW(wp);
        return (attr != INVALID_FILE_ATTRIBUTES &&
                (attr & FILE_ATTRIBUTE_DIRECTORY) != 0u &&
                (attr & FILE_ATTRIBUTE_REPARSE_POINT) == 0u) ? 1 : 0;
    }
#else
    {
        struct stat st;
        if (lstat(path, &st) != 0) return 0;
        return S_ISDIR(st.st_mode) ? 1 : 0;
    }
#endif
}

static int upd_mkdir_one(const char *path)
{
#if defined(_WIN32)
    wchar_t wp[OW_UPD_PATH_CAP];
    DWORD attr;
    if (upd_utf8_to_wide(path, wp, (int)OW_UPD_PATH_CAP) != 0) return -1;
    attr = GetFileAttributesW(wp);
    if (attr != INVALID_FILE_ATTRIBUTES) {
        if ((attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) return -1;
        return ((attr & FILE_ATTRIBUTE_DIRECTORY) != 0u) ? 0 : -1;
    }
    if (CreateDirectoryW(wp, NULL)) return 0;
    return (GetLastError() == ERROR_ALREADY_EXISTS && upd_is_dir_nofollow(path)) ? 0 : -1;
#else
    struct stat st;
    if (lstat(path, &st) == 0) {
        if (S_ISLNK(st.st_mode)) return -1;
        return S_ISDIR(st.st_mode) ? 0 : -1;
    }
    if (mkdir(path, 0755) == 0) return 0;
    if (errno == EEXIST && lstat(path, &st) == 0 && S_ISDIR(st.st_mode)) return 0;
    return -1;
#endif
}

static int upd_mkdirs(const char *dir_path)
{
    char tmp[OW_UPD_PATH_CAP];
    size_t len, i;

    if (dir_path == NULL || dir_path[0] == '\0') return -1;
    len = strlen(dir_path);
    if (len >= sizeof(tmp)) return -1;
    memcpy(tmp, dir_path, len + 1u);

    while (len > 1u && (tmp[len - 1u] == '/' || tmp[len - 1u] == '\\')) {
        if (len == 3u && tmp[1] == ':') break;
        tmp[--len] = '\0';
    }
    for (i = 1u; i < len; i++) {
        if (tmp[i] == '/' || tmp[i] == '\\') {
            char saved = tmp[i];
            if (i == 2u && tmp[1] == ':') continue;
            tmp[i] = '\0';
            if (tmp[0] != '\0' && upd_mkdir_one(tmp) != 0) return -1;
            tmp[i] = saved;
        }
    }
    return upd_mkdir_one(tmp);
}

static int upd_unlink_file(const char *path)
{
#if defined(_WIN32)
    wchar_t wp[OW_UPD_PATH_CAP];
    if (upd_utf8_to_wide(path, wp, (int)OW_UPD_PATH_CAP) != 0) return -1;
    return DeleteFileW(wp) ? 0 : -1;
#else
    return unlink(path);
#endif
}

static int upd_rename_path(const char *src, const char *dst)
{
#if defined(_WIN32)
    wchar_t wsrc[OW_UPD_PATH_CAP];
    wchar_t wdst[OW_UPD_PATH_CAP];
    if (upd_utf8_to_wide(src, wsrc, (int)OW_UPD_PATH_CAP) != 0 ||
        upd_utf8_to_wide(dst, wdst, (int)OW_UPD_PATH_CAP) != 0) {
        return -1;
    }
    return MoveFileExW(wsrc, wdst, MOVEFILE_REPLACE_EXISTING) ? 0 : -1;
#else
    return rename(src, dst);
#endif
}

static void upd_rm_tree_nofollow(const char *path, int depth)
{
    if (path == NULL || path[0] == '\0' || depth > 24) return;
#if defined(_WIN32)
    {
        wchar_t wp[OW_UPD_PATH_CAP];
        DWORD attr;
        if (upd_utf8_to_wide(path, wp, (int)OW_UPD_PATH_CAP) != 0) return;
        attr = GetFileAttributesW(wp);
        if (attr == INVALID_FILE_ATTRIBUTES) return;
        if ((attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) {
            if ((attr & FILE_ATTRIBUTE_DIRECTORY) != 0u) (void)RemoveDirectoryW(wp);
            else (void)DeleteFileW(wp);
            return;
        }
        if ((attr & FILE_ATTRIBUTE_DIRECTORY) != 0u) {
            char pat[OW_UPD_PATH_CAP];
            wchar_t wpat[OW_UPD_PATH_CAP];
            WIN32_FIND_DATAW ffd;
            HANDLE hfind;
            if (upd_join_path(path, "*", pat, sizeof(pat)) == 0 &&
                upd_utf8_to_wide(pat, wpat, (int)OW_UPD_PATH_CAP) == 0) {
                hfind = FindFirstFileW(wpat, &ffd);
                if (hfind != INVALID_HANDLE_VALUE) {
                    do {
                        char name[260];
                        char child[OW_UPD_PATH_CAP];
                        if (wcscmp(ffd.cFileName, L".") == 0 || wcscmp(ffd.cFileName, L"..") == 0) {
                            continue;
                        }
                        if (upd_wide_to_utf8(ffd.cFileName, name, (int)sizeof(name)) == 0 &&
                            upd_join_path(path, name, child, sizeof(child)) == 0) {
                            upd_rm_tree_nofollow(child, depth + 1);
                        }
                    } while (FindNextFileW(hfind, &ffd) != 0);
                    FindClose(hfind);
                }
            }
            (void)RemoveDirectoryW(wp);
        } else {
            (void)DeleteFileW(wp);
        }
    }
#else
    {
        struct stat st;
        if (lstat(path, &st) != 0) return;
        if (S_ISLNK(st.st_mode) || !S_ISDIR(st.st_mode)) {
            (void)unlink(path);
            return;
        }
        {
            DIR *d = opendir(path);
            struct dirent *ent;
            if (d != NULL) {
                while ((ent = readdir(d)) != NULL) {
                    char child[OW_UPD_PATH_CAP];
                    if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
                        continue;
                    }
                    if (upd_join_path(path, ent->d_name, child, sizeof(child)) == 0) {
                        upd_rm_tree_nofollow(child, depth + 1);
                    }
                }
                closedir(d);
            }
        }
        (void)rmdir(path);
    }
#endif
}

/* Open a brand-new exclusive non-symlink file for writing (mode strictly masked). */
static FILE *upd_open_excl_write(const char *path, int executable, int *out_sec_err)
{
    if (out_sec_err != NULL) *out_sec_err = 0;
#if defined(_WIN32)
    {
        wchar_t wp[OW_UPD_PATH_CAP];
        HANDLE h;
        int fd;
        FILE *fp;
        (void)executable;
        if (upd_is_symlink(path)) {
            if (out_sec_err != NULL) *out_sec_err = 1;
            return NULL;
        }
        if (upd_utf8_to_wide(path, wp, (int)OW_UPD_PATH_CAP) != 0) return NULL;
        h = CreateFileW(wp, GENERIC_WRITE, 0u, NULL, CREATE_NEW,
                        FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            return NULL;
        }
        fd = _open_osfhandle((intptr_t)h, 0);
        if (fd < 0) {
            CloseHandle(h);
            return NULL;
        }
        fp = _fdopen(fd, "wb");
        if (fp == NULL) {
            _close(fd);
            return NULL;
        }
        return fp;
    }
#else
    {
        mode_t mode = executable ? (mode_t)0755 : (mode_t)0644;
        int fd;
        FILE *fp;
        if (upd_is_symlink(path)) {
            if (out_sec_err != NULL) *out_sec_err = 1;
            return NULL;
        }
        fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, mode);
        if (fd < 0) {
            if (errno == ELOOP && out_sec_err != NULL) *out_sec_err = 1;
            return NULL;
        }
        /* Explicitly set masked mode unaffected by over-permissive defaults (never SUID/SGID). */
        (void)fchmod(fd, mode);
        fp = fdopen(fd, "wb");
        if (fp == NULL) {
            close(fd);
            (void)unlink(path);
            return NULL;
        }
        return fp;
    }
#endif
}

/* Create a unique private temporary staging directory inside `parent_dir`. */
static int upd_create_private_temp_dir(const char *parent_dir, char *out_dir, size_t out_cap)
{
    if (parent_dir == NULL || parent_dir[0] == '\0' || out_dir == NULL || out_cap < 32u) {
        return OW_UPDATE_ERR_INVALID;
    }
    out_dir[0] = '\0';

#if defined(_WIN32)
    {
        static uint32_t s_seq = 0u;
        uint32_t pid = (uint32_t)GetCurrentProcessId();
        int attempt;
        for (attempt = 0; attempt < 64; attempt++) {
            LARGE_INTEGER qpc;
            uint64_t ticks = (uint64_t)GetTickCount64();
            char name[96];
            char full[OW_UPD_PATH_CAP];
            wchar_t wfull[OW_UPD_PATH_CAP];
            uint32_t mix;
            QueryPerformanceCounter(&qpc);
            mix = (uint32_t)((qpc.QuadPart ^ ticks ^ ((uint64_t)pid << 16u)) + (++s_seq) * 2654435761u);
            snprintf(name, sizeof(name), ".openoutwars-upd-%08x-%08x",
                     (unsigned)pid, (unsigned)mix);
            if (upd_join_path(parent_dir, name, full, sizeof(full)) != 0 ||
                strlen(full) >= out_cap) {
                return OW_UPDATE_ERR_IO;
            }
            if (upd_utf8_to_wide(full, wfull, (int)OW_UPD_PATH_CAP) != 0) {
                return OW_UPDATE_ERR_IO;
            }
            if (CreateDirectoryW(wfull, NULL)) {
                upd_copy_str(out_dir, out_cap, full);
                return OW_UPDATE_OK;
            }
            {
                DWORD err = GetLastError();
                if (err == ERROR_ACCESS_DENIED || err == ERROR_WRITE_PROTECT) {
                    return OW_UPDATE_ERR_READONLY_DIR;
                }
                if (err != ERROR_ALREADY_EXISTS) {
                    return OW_UPDATE_ERR_IO;
                }
            }
        }
        return OW_UPDATE_ERR_IO;
    }
#else
    {
        char tmpl[OW_UPD_PATH_CAP];
        char *res;
        if (upd_join_path(parent_dir, ".openoutwars-upd-XXXXXX", tmpl, sizeof(tmpl)) != 0 ||
            strlen(tmpl) >= out_cap) {
            return OW_UPDATE_ERR_IO;
        }
        res = mkdtemp(tmpl);
        if (res == NULL) {
            if (errno == EACCES || errno == EROFS || errno == EPERM) {
                return OW_UPDATE_ERR_READONLY_DIR;
            }
            return OW_UPDATE_ERR_IO;
        }
        (void)chmod(res, 0700);
        upd_copy_str(out_dir, out_cap, res);
        return OW_UPDATE_OK;
    }
#endif
}

static int upd_default_cache_updates_dir(const char *tag_name, char *out_dir, size_t out_cap)
{
    const char *env;
    char base[OW_UPD_PATH_CAP];
    int n;

    if (out_dir == NULL || out_cap < 16u || !asset_name_safe(tag_name)) {
        return OW_UPDATE_ERR_INVALID;
    }
    base[0] = '\0';

#if defined(_WIN32)
    env = getenv("LOCALAPPDATA");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(base, sizeof(base), "%s/OpenOutwars/updates", env);
    } else {
        env = getenv("TEMP");
        if (env == NULL || env[0] == '\0') return OW_UPDATE_ERR_IO;
        n = snprintf(base, sizeof(base), "%s/OpenOutwars/updates", env);
    }
#elif defined(__APPLE__)
    env = getenv("HOME");
    if (env == NULL || env[0] == '\0') return OW_UPDATE_ERR_IO;
    n = snprintf(base, sizeof(base), "%s/Library/Caches/OpenOutwars/updates", env);
#elif defined(__ANDROID__)
    env = getenv("OW_ANDROID_DATA_DIR");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(base, sizeof(base), "%s/updates", env);
    } else {
        env = getenv("HOME");
        if (env == NULL || env[0] == '\0') return OW_UPDATE_ERR_IO;
        n = snprintf(base, sizeof(base), "%s/openoutwars/updates", env);
    }
#else
    env = getenv("XDG_CACHE_HOME");
    if (env != NULL && env[0] != '\0') {
        n = snprintf(base, sizeof(base), "%s/openoutwars/updates", env);
    } else {
        env = getenv("HOME");
        if (env == NULL || env[0] == '\0') return OW_UPDATE_ERR_IO;
        n = snprintf(base, sizeof(base), "%s/.cache/openoutwars/updates", env);
    }
#endif
    if (n <= 0 || (size_t)n >= sizeof(base)) return OW_UPDATE_ERR_IO;
    if (upd_join_path(base, tag_name, out_dir, out_cap) != 0) return OW_UPDATE_ERR_IO;
    return OW_UPDATE_OK;
}

static int upd_get_self_exe_path(char *out_path, size_t out_cap)
{
    if (out_path == NULL || out_cap < 8u) return OW_UPDATE_ERR_INVALID;
    out_path[0] = '\0';

#if defined(OW_UPDATER_ENABLE_TEST_HOOKS) && OW_UPDATER_ENABLE_TEST_HOOKS
    if (g_test_exe_path[0] != '\0') {
        if (strlen(g_test_exe_path) >= out_cap) return OW_UPDATE_ERR_IO;
        upd_copy_str(out_path, out_cap, g_test_exe_path);
        return OW_UPDATE_OK;
    }
#endif

#if defined(_WIN32)
    {
        wchar_t wbuf[OW_UPD_PATH_CAP];
        DWORD n = GetModuleFileNameW(NULL, wbuf, (DWORD)(sizeof(wbuf) / sizeof(wbuf[0])));
        if (n == 0u || n >= (DWORD)(sizeof(wbuf) / sizeof(wbuf[0]))) {
            return OW_UPDATE_ERR_IO;
        }
        wbuf[n] = L'\0';
        if (upd_wide_to_utf8(wbuf, out_path, (int)out_cap) != 0) {
            return OW_UPDATE_ERR_IO;
        }
        return OW_UPDATE_OK;
    }
#elif defined(__APPLE__)
    {
        char raw[OW_UPD_PATH_CAP];
        char resolved[OW_UPD_PATH_CAP];
        uint32_t sz = (uint32_t)sizeof(raw);
        if (_NSGetExecutablePath(raw, &sz) != 0) {
            return OW_UPDATE_ERR_IO;
        }
        if (realpath(raw, resolved) != NULL) {
            if (strlen(resolved) >= out_cap) return OW_UPDATE_ERR_IO;
            upd_copy_str(out_path, out_cap, resolved);
        } else {
            if (strlen(raw) >= out_cap) return OW_UPDATE_ERR_IO;
            upd_copy_str(out_path, out_cap, raw);
        }
        return OW_UPDATE_OK;
    }
#elif defined(__linux__)
    {
        ssize_t n = readlink("/proc/self/exe", out_path, out_cap - 1u);
        if (n <= 0 || (size_t)n >= out_cap) {
            return OW_UPDATE_ERR_IO;
        }
        out_path[n] = '\0';
        return OW_UPDATE_OK;
    }
#else
    return OW_UPDATE_ERR_UNSUPPORTED;
#endif
}

static int upd_dirname(const char *path, char *out_dir, size_t out_cap)
{
    const char *sep;
    const char *bsep;
    size_t len;

    if (path == NULL || out_dir == NULL || out_cap < 2u) return -1;
    sep  = strrchr(path, '/');
    bsep = strrchr(path, '\\');
    if (bsep != NULL && (sep == NULL || bsep > sep)) sep = bsep;
    if (sep == NULL) return -1;
    len = (size_t)(sep - path);
    if (len == 0u) len = 1u; /* preserve "/" */
    if (len >= out_cap) return -1;
    memcpy(out_dir, path, len);
    out_dir[len] = '\0';
    return 0;
}

/* ---------------------------------------------------------------------------
 * 8. Pure-C11 Streaming RFC 1952 GZIP + RFC 1951 DEFLATE + USTAR/PAX TAR Extractor
 * --------------------------------------------------------------------------- */

static uint32_t crc32_update_table_ready = 0u;
static uint32_t crc32_table[256];

static void upd_crc32_init_table(void)
{
    uint32_t i;
    int bit;
    if (crc32_update_table_ready) return;
    for (i = 0u; i < 256u; i++) {
        uint32_t c = i;
        for (bit = 0; bit < 8; bit++) {
            c = ((c & 1u) != 0u) ? ((c >> 1u) ^ 0xEDB88320u) : (c >> 1u);
        }
        crc32_table[i] = c;
    }
    crc32_update_table_ready = 1u;
}

static uint32_t upd_crc32_step(uint32_t crc, uint8_t byte)
{
    return crc32_table[(crc ^ (uint32_t)byte) & 0xFFu] ^ (crc >> 8u);
}

static uint16_t upd_rd16_le(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
}

static uint32_t upd_rd32_le(const uint8_t *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) |
           ((uint32_t)p[3] << 24u);
}

typedef enum tar_parse_phase {
    TAR_PHASE_HEADER = 0,
    TAR_PHASE_DATA   = 1,
    TAR_PHASE_META   = 2,
    TAR_PHASE_PAD    = 3,
    TAR_PHASE_EOF    = 4
} tar_parse_phase;

typedef struct tar_stream {
    const char     *dest_dir;
    tar_parse_phase phase;
    uint8_t         hdr_buf[512];
    size_t          hdr_pos;
    int             zero_blocks;
    int             err_code;

    FILE           *cur_fp;
    uint64_t        cur_rem;
    uint64_t        pad_rem;

    /* Pending metadata (PAX 'x' or GNU LongName 'L') for next entry only. */
    uint8_t         meta_kind;
    uint8_t        *meta_buf;
    size_t          meta_len;
    size_t          meta_pos;

    int             has_next_path;
    char            next_path[OW_UPD_PATH_CAP];
    int             has_next_size;
    uint64_t        next_size;

    uint32_t        files_extracted;
    uint64_t        bytes_extracted;
} tar_stream;

static void tar_stream_close_cur(tar_stream *t)
{
    if (t->cur_fp != NULL) {
        fclose(t->cur_fp);
        t->cur_fp = NULL;
    }
    free(t->meta_buf);
    t->meta_buf = NULL;
    t->meta_len = 0u;
    t->meta_pos = 0u;
}

static int tar_parse_octal_u64(const uint8_t *field, size_t len, uint64_t *out_val)
{
    size_t i = 0u;
    uint64_t acc = 0u;
    int got_digit = 0;

    if (len == 0u) return -1;
    /* Handle GNU/POSIX positive base-256 size encoding (high bit set). */
    if ((field[0] & 0x80u) != 0u) {
        if (field[0] != 0x80u) return -1; /* negative or oversized */
        for (i = 1u; i < len; i++) {
            if (acc > (UINT64_MAX >> 8u)) return -1;
            acc = (acc << 8u) | (uint64_t)field[i];
        }
        *out_val = acc;
        return 0;
    }

    while (i < len && (field[i] == ' ' || field[i] == '\0')) {
        i++;
    }
    while (i < len && field[i] != '\0' && field[i] != ' ') {
        if (field[i] < '0' || field[i] > '7') return -1;
        if (acc > (UINT64_MAX >> 3u)) return -1;
        acc = (acc << 3u) | (uint64_t)(field[i] - '0');
        got_digit = 1;
        i++;
    }
    while (i < len) {
        if (field[i] != '\0' && field[i] != ' ') return -1;
        i++;
    }
    *out_val = got_digit ? acc : 0u;
    return 0;
}

static int tar_verify_checksum(const uint8_t hdr[512])
{
    uint64_t expected = 0u;
    uint64_t usum = 0u;
    int64_t  ssum = 0;
    size_t i;

    if (tar_parse_octal_u64(hdr + 148, 8u, &expected) != 0) {
        return -1;
    }
    for (i = 0u; i < 512u; i++) {
        uint8_t b = (i >= 148u && i < 156u) ? (uint8_t)' ' : hdr[i];
        usum += (uint64_t)b;
        ssum += (int64_t)(int8_t)b;
    }
    if (expected == usum) return 0;
    if (ssum >= 0 && expected == (uint64_t)ssum) return 0;
    return -1;
}

static int tar_parse_pax_records(tar_stream *t, const uint8_t *buf, size_t len)
{
    size_t pos = 0u;
    while (pos < len) {
        size_t rec_start = pos;
        uint64_t rec_len = 0u;
        size_t digits = 0u;
        size_t rec_end;
        const char *kv;
        size_t kv_len;

        while (pos < len && buf[pos] >= '0' && buf[pos] <= '9') {
            rec_len = rec_len * 10u + (uint64_t)(buf[pos] - '0');
            if (rec_len > OW_UPD_TAR_MAX_META) return OW_UPDATE_ERR_ARCHIVE;
            digits++;
            pos++;
        }
        if (digits == 0u || pos >= len || buf[pos] != ' ') {
            return OW_UPDATE_ERR_ARCHIVE;
        }
        pos++;
        if (rec_len < (uint64_t)(pos - rec_start) + 2u ||
            rec_start + (size_t)rec_len > len) {
            return OW_UPDATE_ERR_ARCHIVE;
        }
        rec_end = rec_start + (size_t)rec_len;
        if (buf[rec_end - 1u] != '\n') {
            return OW_UPDATE_ERR_ARCHIVE;
        }

        kv = (const char *)(buf + pos);
        kv_len = rec_end - 1u - pos;

        if (kv_len > 5u && memcmp(kv, "path=", 5u) == 0) {
            size_t vlen = kv_len - 5u;
            if (vlen == 0u || vlen >= sizeof(t->next_path) ||
                memchr(kv + 5, '\0', vlen) != NULL) {
                return OW_UPDATE_ERR_SECURITY;
            }
            memcpy(t->next_path, kv + 5, vlen);
            t->next_path[vlen] = '\0';
            t->has_next_path = 1;
        } else if (kv_len > 5u && memcmp(kv, "size=", 5u) == 0) {
            size_t vlen = kv_len - 5u;
            size_t k;
            uint64_t sz = 0u;
            if (vlen == 0u) return OW_UPDATE_ERR_ARCHIVE;
            for (k = 0u; k < vlen; k++) {
                if (kv[5u + k] < '0' || kv[5u + k] > '9') return OW_UPDATE_ERR_ARCHIVE;
                if (sz > (UINT64_MAX - 9u) / 10u) return OW_UPDATE_ERR_ARCHIVE;
                sz = sz * 10u + (uint64_t)(kv[5u + k] - '0');
            }
            t->next_size = sz;
            t->has_next_size = 1;
        }

        pos = rec_end;
    }
    return OW_UPDATE_OK;
}

static int tar_process_header(tar_stream *t)
{
    int all_zero = 1;
    size_t i;
    uint8_t typeflag;
    uint64_t fsize = 0u;
    uint64_t fmode = 0u;
    char raw_path[OW_UPD_PATH_CAP];
    char clean_rel[OW_UPD_PATH_CAP];
    char full_out[OW_UPD_PATH_CAP];
    int is_dir = 0;
    int rc;

    for (i = 0u; i < 512u; i++) {
        if (t->hdr_buf[i] != 0u) {
            all_zero = 0;
            break;
        }
    }
    if (all_zero) {
        t->zero_blocks++;
        if (t->zero_blocks >= 2) {
            t->phase = TAR_PHASE_EOF;
        }
        return OW_UPDATE_OK;
    }
    t->zero_blocks = 0;

    if (tar_verify_checksum(t->hdr_buf) != 0) {
        return OW_UPDATE_ERR_ARCHIVE;
    }
    if (tar_parse_octal_u64(t->hdr_buf + 100, 8u, &fmode) != 0 ||
        tar_parse_octal_u64(t->hdr_buf + 124, 12u, &fsize) != 0) {
        return OW_UPDATE_ERR_ARCHIVE;
    }
    typeflag = t->hdr_buf[156];

    /* PAX extended header ('x'/'g') or GNU LongName ('L'). */
    if (typeflag == 'x' || typeflag == 'g' || typeflag == 'L') {
        if (fsize > (uint64_t)OW_UPD_TAR_MAX_META) {
            return OW_UPDATE_ERR_SECURITY;
        }
        t->meta_kind = typeflag;
        free(t->meta_buf);
        t->meta_buf = (uint8_t *)malloc((size_t)fsize + 1u);
        if (t->meta_buf == NULL) return OW_UPDATE_ERR_IO;
        t->meta_len = (size_t)fsize;
        t->meta_pos = 0u;
        t->pad_rem  = (fsize % 512u == 0u) ? 0u : (512u - (fsize % 512u));
        t->phase    = (fsize > 0u) ? TAR_PHASE_META : TAR_PHASE_HEADER;
        return OW_UPDATE_OK;
    }

    /* Strictly allow ONLY regular files ('0', '\0') and directories ('5').
     * Reject symlinks ('2'), hardlinks ('1'), devices ('3','4'), FIFOs ('6'), etc.! */
    if (typeflag != '0' && typeflag != '\0' && typeflag != '5') {
        return OW_UPDATE_ERR_SECURITY;
    }

    /* Apply pending PAX overrides for this single entry, then clear them. */
    if (t->has_next_size) {
        fsize = t->next_size;
        t->has_next_size = 0;
    }
    if (t->has_next_path) {
        upd_copy_str(raw_path, sizeof(raw_path), t->next_path);
        t->has_next_path = 0;
        t->next_path[0]  = '\0';
    } else {
        char name_part[101];
        char pref_part[156];
        size_t nlen = 0u, plen = 0u;
        while (nlen < 100u && t->hdr_buf[nlen] != 0u) nlen++;
        memcpy(name_part, t->hdr_buf, nlen);
        name_part[nlen] = '\0';

        if (memcmp(t->hdr_buf + 257, "ustar", 5u) == 0) {
            while (plen < 155u && t->hdr_buf[345u + plen] != 0u) plen++;
            memcpy(pref_part, t->hdr_buf + 345u, plen);
            pref_part[plen] = '\0';
        } else {
            pref_part[0] = '\0';
        }

        if (plen > 0u) {
            int n = snprintf(raw_path, sizeof(raw_path), "%s/%s", pref_part, name_part);
            if (n < 0 || (size_t)n >= sizeof(raw_path)) return OW_UPDATE_ERR_SECURITY;
        } else {
            upd_copy_str(raw_path, sizeof(raw_path), name_part);
        }
    }

    rc = ow_updater_sanitize_archive_path(raw_path, strlen(raw_path),
                                          clean_rel, sizeof(clean_rel), &is_dir);
    if (rc != OW_UPDATE_OK) return rc;

    if (typeflag == '5') {
        is_dir = 1;
        if (fsize != 0u) return OW_UPDATE_ERR_SECURITY;
    }

    if (clean_rel[0] == '\0') {
        if (is_dir) {
            t->phase = TAR_PHASE_HEADER;
            return OW_UPDATE_OK;
        }
        return OW_UPDATE_ERR_SECURITY;
    }

    if (upd_join_path(t->dest_dir, clean_rel, full_out, sizeof(full_out)) != 0) {
        return OW_UPDATE_ERR_SECURITY;
    }

    if (is_dir) {
        if (upd_mkdirs(full_out) != 0) return OW_UPDATE_ERR_IO;
        t->phase = TAR_PHASE_HEADER;
        return OW_UPDATE_OK;
    }

    /* Regular file checks (tar-bomb caps). */
    if (++t->files_extracted > OW_UPDATER_MAX_EXTRACT_FILES) {
        return OW_UPDATE_ERR_SECURITY;
    }
    if (fsize > OW_UPDATER_MAX_ARCHIVE_BYTES ||
        t->bytes_extracted > OW_UPDATER_MAX_EXTRACT_BYTES - fsize) {
        return OW_UPDATE_ERR_SECURITY;
    }

    /* Create parent directories safely (nofollow). */
    {
        char parent[OW_UPD_PATH_CAP];
        if (upd_dirname(full_out, parent, sizeof(parent)) == 0) {
            if (upd_mkdirs(parent) != 0) return OW_UPDATE_ERR_IO;
        }
    }

    {
        int sec_err = 0;
        int is_exec = ((fmode & 0111u) != 0u) ? 1 : 0;
        t->cur_fp = upd_open_excl_write(full_out, is_exec, &sec_err);
        if (t->cur_fp == NULL) {
            return sec_err ? OW_UPDATE_ERR_SECURITY : OW_UPDATE_ERR_IO;
        }
    }

    if (fsize == 0u) {
        fclose(t->cur_fp);
        t->cur_fp = NULL;
        t->phase  = TAR_PHASE_HEADER;
    } else {
        t->cur_rem = fsize;
        t->pad_rem = (fsize % 512u == 0u) ? 0u : (512u - (fsize % 512u));
        t->phase   = TAR_PHASE_DATA;
    }
    return OW_UPDATE_OK;
}

static int tar_stream_feed(tar_stream *t, const uint8_t *data, size_t len)
{
    size_t pos = 0u;
    while (pos < len) {
        if (t->phase == TAR_PHASE_EOF) {
            /* Standard tar pads trailing 512-byte zero blocks to 10 KiB boundary. */
            if (data[pos++] != 0u) {
                t->err_code = OW_UPDATE_ERR_ARCHIVE;
                return -1;
            }
            continue;
        }
        if (t->phase == TAR_PHASE_HEADER) {
            size_t need = 512u - t->hdr_pos;
            size_t take = (len - pos < need) ? (len - pos) : need;
            memcpy(t->hdr_buf + t->hdr_pos, data + pos, take);
            t->hdr_pos += take;
            pos += take;
            if (t->hdr_pos == 512u) {
                int rc;
                t->hdr_pos = 0u;
                rc = tar_process_header(t);
                if (rc != OW_UPDATE_OK) {
                    t->err_code = rc;
                    return -1;
                }
            }
        } else if (t->phase == TAR_PHASE_DATA) {
            size_t take = ((uint64_t)(len - pos) < t->cur_rem) ? (len - pos) : (size_t)t->cur_rem;
            if (fwrite(data + pos, 1u, take, t->cur_fp) != take) {
                t->err_code = OW_UPDATE_ERR_IO;
                return -1;
            }
            t->bytes_extracted += (uint64_t)take;
            t->cur_rem -= (uint64_t)take;
            pos += take;
            if (t->cur_rem == 0u) {
                if (fclose(t->cur_fp) != 0) {
                    t->cur_fp = NULL;
                    t->err_code = OW_UPDATE_ERR_IO;
                    return -1;
                }
                t->cur_fp = NULL;
                t->phase = (t->pad_rem > 0u) ? TAR_PHASE_PAD : TAR_PHASE_HEADER;
            }
        } else if (t->phase == TAR_PHASE_META) {
            size_t rem = t->meta_len - t->meta_pos;
            size_t take = (len - pos < rem) ? (len - pos) : rem;
            memcpy(t->meta_buf + t->meta_pos, data + pos, take);
            t->meta_pos += take;
            pos += take;
            if (t->meta_pos == t->meta_len) {
                t->meta_buf[t->meta_len] = '\0';
                if (t->meta_kind == 'x') {
                    int rc = tar_parse_pax_records(t, t->meta_buf, t->meta_len);
                    if (rc != OW_UPDATE_OK) {
                        t->err_code = rc;
                        return -1;
                    }
                } else if (t->meta_kind == 'L') {
                    size_t slen = t->meta_len;
                    while (slen > 0u && t->meta_buf[slen - 1u] == '\0') slen--;
                    if (slen == 0u || slen >= sizeof(t->next_path) ||
                        memchr(t->meta_buf, '\0', slen) != NULL) {
                        t->err_code = OW_UPDATE_ERR_SECURITY;
                        return -1;
                    }
                    memcpy(t->next_path, t->meta_buf, slen);
                    t->next_path[slen] = '\0';
                    t->has_next_path = 1;
                }
                /* Global PAX 'g' metadata is intentionally ignored for path/size safety. */
                free(t->meta_buf);
                t->meta_buf = NULL;
                t->meta_len = 0u;
                t->meta_pos = 0u;
                t->phase = (t->pad_rem > 0u) ? TAR_PHASE_PAD : TAR_PHASE_HEADER;
            }
        } else if (t->phase == TAR_PHASE_PAD) {
            size_t take = ((uint64_t)(len - pos) < t->pad_rem) ? (len - pos) : (size_t)t->pad_rem;
            t->pad_rem -= (uint64_t)take;
            pos += take;
            if (t->pad_rem == 0u) {
                t->phase = TAR_PHASE_HEADER;
            }
        }
    }
    return 0;
}

/* Streaming RFC 1951 DEFLATE + RFC 1952 GZIP reader feeding tar_stream. */
#define GZ_MAX_BITS   15
#define GZ_MAX_LCODES 286
#define GZ_MAX_SYMS   288
#define GZ_MAX_DCODES 30
#define GZ_MAX_CODES  (GZ_MAX_LCODES + GZ_MAX_DCODES)

typedef struct gz_huff {
    int16_t  count[GZ_MAX_BITS + 1];
    uint16_t symbol[GZ_MAX_SYMS];
    int      num_syms;
} gz_huff;

typedef struct gz_reader {
    FILE          *fp;
    const uint8_t *mem;
    size_t         mem_len;
    size_t         mem_pos;
    uint8_t        fbuf[16384];
    size_t         fbuf_pos;
    size_t         fbuf_len;

    uint32_t       bitbuf;
    int            bitcnt;

    uint8_t        win[32768];
    size_t         win_pos;
    size_t         win_filled;

    uint8_t        out_chunk[4096];
    size_t         out_chunk_len;

    uint32_t       member_crc;
    uint64_t       member_out;
    uint64_t       total_in;
    uint64_t       total_out;

    tar_stream    *tar;
    int            err_code;
} gz_reader;

static int gz_read_byte(gz_reader *g, uint8_t *out_b)
{
    if (g->mem != NULL) {
        if (g->mem_pos >= g->mem_len) return -1;
        *out_b = g->mem[g->mem_pos++];
        g->total_in++;
        return 0;
    }
    if (g->fbuf_pos >= g->fbuf_len) {
        g->fbuf_len = fread(g->fbuf, 1u, sizeof(g->fbuf), g->fp);
        g->fbuf_pos = 0u;
        if (g->fbuf_len == 0u) return -1;
    }
    *out_b = g->fbuf[g->fbuf_pos++];
    g->total_in++;
    return 0;
}

static int gz_peek_eof(gz_reader *g)
{
    if (g->mem != NULL) return (g->mem_pos >= g->mem_len) ? 1 : 0;
    if (g->fbuf_pos < g->fbuf_len) return 0;
    g->fbuf_len = fread(g->fbuf, 1u, sizeof(g->fbuf), g->fp);
    g->fbuf_pos = 0u;
    return (g->fbuf_len == 0u) ? 1 : 0;
}

static int gz_bits(gz_reader *g, int need, uint32_t *out_val)
{
    uint32_t val = g->bitbuf;
    while (g->bitcnt < need) {
        uint8_t b = 0u;
        if (gz_read_byte(g, &b) != 0) {
            g->err_code = OW_UPDATE_ERR_ARCHIVE;
            return -1;
        }
        val |= ((uint32_t)b) << g->bitcnt;
        g->bitcnt += 8;
    }
    g->bitbuf = val >> need;
    g->bitcnt -= need;
    *out_val = val & ((1u << need) - 1u);
    return 0;
}

static int gz_flush_out(gz_reader *g)
{
    if (g->out_chunk_len == 0u) return 0;
    if (tar_stream_feed(g->tar, g->out_chunk, g->out_chunk_len) != 0) {
        g->err_code = (g->tar->err_code != 0) ? g->tar->err_code : OW_UPDATE_ERR_ARCHIVE;
        return -1;
    }
    g->out_chunk_len = 0u;
    return 0;
}

static int gz_emit_byte(gz_reader *g, uint8_t b)
{
    if (g->total_out >= OW_UPDATER_MAX_EXTRACT_BYTES) {
        g->err_code = OW_UPDATE_ERR_SECURITY;
        return -1;
    }
    /* Tar-bomb compression-ratio defense (>16 MiB output at >100:1 expansion). */
    if (g->total_out > (16ULL * 1024ULL * 1024ULL) &&
        g->total_in > 0u && g->total_out > g->total_in * 100ULL) {
        g->err_code = OW_UPDATE_ERR_SECURITY;
        return -1;
    }

    g->win[g->win_pos] = b;
    g->win_pos = (g->win_pos + 1u) & 32767u;
    if (g->win_filled < 32768u) g->win_filled++;

    g->member_crc = upd_crc32_step(g->member_crc, b);
    g->member_out++;
    g->total_out++;

    g->out_chunk[g->out_chunk_len++] = b;
    if (g->out_chunk_len == sizeof(g->out_chunk)) {
        return gz_flush_out(g);
    }
    return 0;
}

static int gz_build_huff(gz_huff *h, const uint8_t *lengths, int num_syms)
{
    int16_t offs[GZ_MAX_BITS + 1];
    int len, sym, left;

    if (num_syms <= 0 || num_syms > GZ_MAX_SYMS) return -1;
    h->num_syms = num_syms;

    for (len = 0; len <= GZ_MAX_BITS; len++) h->count[len] = 0;
    for (sym = 0; sym < num_syms; sym++) {
        if (lengths[sym] > GZ_MAX_BITS) return -1;
        h->count[lengths[sym]]++;
    }
    if (h->count[0] == num_syms) return 0;

    left = 1;
    for (len = 1; len <= GZ_MAX_BITS; len++) {
        left <<= 1;
        left -= (int)h->count[len];
        if (left < 0) return -1;
    }

    offs[1] = 0;
    for (len = 1; len < GZ_MAX_BITS; len++) {
        offs[len + 1] = (int16_t)(offs[len] + h->count[len]);
    }
    for (sym = 0; sym < num_syms; sym++) {
        if (lengths[sym] != 0u) {
            h->symbol[offs[lengths[sym]]++] = (uint16_t)sym;
        }
    }
    return 0;
}

static int gz_decode_sym(gz_reader *g, const gz_huff *h, int *out_sym)
{
    int len;
    int code = 0;
    int first = 0;
    int index = 0;

    for (len = 1; len <= GZ_MAX_BITS; len++) {
        uint32_t bit = 0u;
        int count;
        if (gz_bits(g, 1, &bit) != 0) return -1;
        code |= (int)bit;
        count = (int)h->count[len];
        if (code - count < first) {
            int pos = index + (code - first);
            if (pos < 0 || pos >= h->num_syms) {
                g->err_code = OW_UPDATE_ERR_ARCHIVE;
                return -1;
            }
            *out_sym = (int)h->symbol[pos];
            return 0;
        }
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    g->err_code = OW_UPDATE_ERR_ARCHIVE;
    return -1;
}

static int gz_stored_block(gz_reader *g)
{
    uint8_t hdr[4];
    uint16_t len, nlen;
    uint16_t i;

    g->bitbuf = 0u;
    g->bitcnt = 0;
    for (i = 0u; i < 4u; i++) {
        if (gz_read_byte(g, &hdr[i]) != 0) {
            g->err_code = OW_UPDATE_ERR_ARCHIVE;
            return -1;
        }
    }
    len  = upd_rd16_le(hdr);
    nlen = upd_rd16_le(hdr + 2u);
    if ((uint16_t)(len ^ 0xFFFFu) != nlen) {
        g->err_code = OW_UPDATE_ERR_ARCHIVE;
        return -1;
    }
    for (i = 0u; i < len; i++) {
        uint8_t b = 0u;
        if (gz_read_byte(g, &b) != 0) {
            g->err_code = OW_UPDATE_ERR_ARCHIVE;
            return -1;
        }
        if (gz_emit_byte(g, b) != 0) return -1;
    }
    return 0;
}

static int gz_codes(gz_reader *g, const gz_huff *lencode, const gz_huff *distcode)
{
    static const uint16_t len_base[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static const uint8_t len_extra[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static const uint16_t dist_base[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193,
        12289, 16385, 24577
    };
    static const uint8_t dist_extra[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };

    for (;;) {
        int sym = 0;
        if (gz_decode_sym(g, lencode, &sym) != 0) return -1;
        if (sym < 256) {
            if (gz_emit_byte(g, (uint8_t)sym) != 0) return -1;
        } else if (sym == 256) {
            return 0;
        } else {
            int lidx = sym - 257;
            uint32_t extra = 0u;
            size_t match_len;
            int dsym = 0;
            size_t dist;

            if (lidx < 0 || lidx >= 29) {
                g->err_code = OW_UPDATE_ERR_ARCHIVE;
                return -1;
            }
            if (len_extra[lidx] > 0u && gz_bits(g, (int)len_extra[lidx], &extra) != 0) {
                return -1;
            }
            match_len = (size_t)len_base[lidx] + (size_t)extra;

            if (gz_decode_sym(g, distcode, &dsym) != 0) return -1;
            if (dsym < 0 || dsym >= 30) {
                g->err_code = OW_UPDATE_ERR_ARCHIVE;
                return -1;
            }
            extra = 0u;
            if (dist_extra[dsym] > 0u && gz_bits(g, (int)dist_extra[dsym], &extra) != 0) {
                return -1;
            }
            dist = (size_t)dist_base[dsym] + (size_t)extra;
            if (dist == 0u || dist > g->win_filled || dist > 32768u) {
                g->err_code = OW_UPDATE_ERR_ARCHIVE;
                return -1;
            }
            while (match_len-- > 0u) {
                uint8_t b = g->win[(g->win_pos - dist) & 32767u];
                if (gz_emit_byte(g, b) != 0) return -1;
            }
        }
    }
}

static int gz_fixed_block(gz_reader *g)
{
    uint8_t lengths[288];
    gz_huff lencode, distcode;
    int i;
    for (i = 0; i < 144; i++) lengths[i] = 8u;
    for (; i < 256; i++)      lengths[i] = 9u;
    for (; i < 280; i++)      lengths[i] = 7u;
    for (; i < 288; i++)      lengths[i] = 8u;
    if (gz_build_huff(&lencode, lengths, 288) != 0) {
        g->err_code = OW_UPDATE_ERR_ARCHIVE;
        return -1;
    }
    for (i = 0; i < 30; i++) lengths[i] = 5u;
    if (gz_build_huff(&distcode, lengths, 30) != 0) {
        g->err_code = OW_UPDATE_ERR_ARCHIVE;
        return -1;
    }
    return gz_codes(g, &lencode, &distcode);
}

static int gz_dynamic_block(gz_reader *g)
{
    static const uint8_t order[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };
    uint32_t v = 0u;
    int nlen, ndist, ncode, i;
    uint8_t lengths[GZ_MAX_CODES];
    gz_huff code_huff, lencode, distcode;

    if (gz_bits(g, 5, &v) != 0) return -1;
    nlen = (int)v + 257;
    if (gz_bits(g, 5, &v) != 0) return -1;
    ndist = (int)v + 1;
    if (gz_bits(g, 4, &v) != 0) return -1;
    ncode = (int)v + 4;
    if (nlen > GZ_MAX_LCODES || ndist > GZ_MAX_DCODES) {
        g->err_code = OW_UPDATE_ERR_ARCHIVE;
        return -1;
    }

    memset(lengths, 0, 19u);
    for (i = 0; i < ncode; i++) {
        if (gz_bits(g, 3, &v) != 0) return -1;
        lengths[order[i]] = (uint8_t)v;
    }
    if (gz_build_huff(&code_huff, lengths, 19) != 0) {
        g->err_code = OW_UPDATE_ERR_ARCHIVE;
        return -1;
    }

    i = 0;
    while (i < nlen + ndist) {
        int sym = 0;
        if (gz_decode_sym(g, &code_huff, &sym) != 0) return -1;
        if (sym < 16) {
            lengths[i++] = (uint8_t)sym;
        } else {
            uint8_t rep_val = 0u;
            int rep_cnt = 0;
            if (sym == 16) {
                if (i == 0) { g->err_code = OW_UPDATE_ERR_ARCHIVE; return -1; }
                rep_val = lengths[i - 1];
                if (gz_bits(g, 2, &v) != 0) return -1;
                rep_cnt = 3 + (int)v;
            } else if (sym == 17) {
                if (gz_bits(g, 3, &v) != 0) return -1;
                rep_cnt = 3 + (int)v;
            } else if (sym == 18) {
                if (gz_bits(g, 7, &v) != 0) return -1;
                rep_cnt = 11 + (int)v;
            } else {
                g->err_code = OW_UPDATE_ERR_ARCHIVE;
                return -1;
            }
            if (i + rep_cnt > nlen + ndist) {
                g->err_code = OW_UPDATE_ERR_ARCHIVE;
                return -1;
            }
            while (rep_cnt-- > 0) lengths[i++] = rep_val;
        }
    }

    if (lengths[256] == 0u ||
        gz_build_huff(&lencode, lengths, nlen) != 0 ||
        gz_build_huff(&distcode, lengths + nlen, ndist) != 0) {
        g->err_code = OW_UPDATE_ERR_ARCHIVE;
        return -1;
    }
    return gz_codes(g, &lencode, &distcode);
}

static int gz_read_member(gz_reader *g)
{
    uint8_t hdr[10];
    uint8_t flg;
    uint32_t hdr_crc = 0xFFFFFFFFu;
    uint32_t bfinal = 0u;
    uint8_t trailer[8];
    uint32_t exp_crc, exp_isize;
    size_t i;

    g->bitbuf = 0u;
    g->bitcnt = 0;
    g->win_pos = 0u;
    g->win_filled = 0u;
    g->member_crc = 0xFFFFFFFFu;
    g->member_out = 0u;

    for (i = 0u; i < 10u; i++) {
        if (gz_read_byte(g, &hdr[i]) != 0) {
            g->err_code = OW_UPDATE_ERR_ARCHIVE;
            return -1;
        }
        hdr_crc = upd_crc32_step(hdr_crc, hdr[i]);
    }
    if (hdr[0] != 0x1Fu || hdr[1] != 0x8Bu || hdr[2] != 8u) {
        g->err_code = OW_UPDATE_ERR_ARCHIVE;
        return -1;
    }
    flg = hdr[3];
    if ((flg & 0xE0u) != 0u) {
        g->err_code = OW_UPDATE_ERR_ARCHIVE; /* RFC 1952 reserved flags must be zero */
        return -1;
    }

    if ((flg & 0x04u) != 0u) { /* FEXTRA */
        uint8_t xl[2];
        uint16_t xlen;
        if (gz_read_byte(g, &xl[0]) != 0 || gz_read_byte(g, &xl[1]) != 0) {
            g->err_code = OW_UPDATE_ERR_ARCHIVE;
            return -1;
        }
        hdr_crc = upd_crc32_step(hdr_crc, xl[0]);
        hdr_crc = upd_crc32_step(hdr_crc, xl[1]);
        xlen = upd_rd16_le(xl);
        while (xlen-- > 0u) {
            uint8_t b = 0u;
            if (gz_read_byte(g, &b) != 0) { g->err_code = OW_UPDATE_ERR_ARCHIVE; return -1; }
            hdr_crc = upd_crc32_step(hdr_crc, b);
        }
    }
    if ((flg & 0x08u) != 0u) { /* FNAME */
        size_t cnt = 0u;
        for (;;) {
            uint8_t b = 0u;
            if (++cnt > 4096u || gz_read_byte(g, &b) != 0) {
                g->err_code = OW_UPDATE_ERR_ARCHIVE;
                return -1;
            }
            hdr_crc = upd_crc32_step(hdr_crc, b);
            if (b == 0u) break;
        }
    }
    if ((flg & 0x10u) != 0u) { /* FCOMMENT */
        size_t cnt = 0u;
        for (;;) {
            uint8_t b = 0u;
            if (++cnt > 16384u || gz_read_byte(g, &b) != 0) {
                g->err_code = OW_UPDATE_ERR_ARCHIVE;
                return -1;
            }
            hdr_crc = upd_crc32_step(hdr_crc, b);
            if (b == 0u) break;
        }
    }
    if ((flg & 0x02u) != 0u) { /* FHCRC */
        uint8_t hc[2];
        uint16_t got_hc;
        if (gz_read_byte(g, &hc[0]) != 0 || gz_read_byte(g, &hc[1]) != 0) {
            g->err_code = OW_UPDATE_ERR_ARCHIVE;
            return -1;
        }
        got_hc = upd_rd16_le(hc);
        if (got_hc != (uint16_t)((~hdr_crc) & 0xFFFFu)) {
            g->err_code = OW_UPDATE_ERR_ARCHIVE;
            return -1;
        }
    }

    do {
        uint32_t btype = 0u;
        int rc;
        if (gz_bits(g, 1, &bfinal) != 0 || gz_bits(g, 2, &btype) != 0) {
            return -1;
        }
        if (btype == 0u)      rc = gz_stored_block(g);
        else if (btype == 1u) rc = gz_fixed_block(g);
        else if (btype == 2u) rc = gz_dynamic_block(g);
        else { g->err_code = OW_UPDATE_ERR_ARCHIVE; rc = -1; }
        if (rc != 0) return -1;
    } while (bfinal == 0u);

    if (gz_flush_out(g) != 0) return -1;

    /* Align to byte boundary before reading 8-byte GZIP trailer. */
    g->bitbuf = 0u;
    g->bitcnt = 0;
    for (i = 0u; i < 8u; i++) {
        if (gz_read_byte(g, &trailer[i]) != 0) {
            g->err_code = OW_UPDATE_ERR_ARCHIVE;
            return -1;
        }
    }
    exp_crc   = upd_rd32_le(trailer);
    exp_isize = upd_rd32_le(trailer + 4u);
    if ((~g->member_crc) != exp_crc ||
        (uint32_t)(g->member_out & 0xFFFFFFFFu) != exp_isize) {
        g->err_code = OW_UPDATE_ERR_ARCHIVE;
        return -1;
    }
    return 0;
}

static int upd_extract_targz_common(gz_reader *g, const char *dest_dir,
                                    uint32_t *out_files, uint64_t *out_bytes)
{
    tar_stream tar;
    uint32_t members = 0u;
    int rc = OW_UPDATE_OK;

    if (out_files != NULL) *out_files = 0u;
    if (out_bytes != NULL) *out_bytes = 0u;

    if (dest_dir == NULL || dest_dir[0] == '\0') {
        return OW_UPDATE_ERR_INVALID;
    }
    if (upd_mkdirs(dest_dir) != 0) {
        return OW_UPDATE_ERR_IO;
    }

    upd_crc32_init_table();
    memset(&tar, 0, sizeof(tar));
    tar.dest_dir = dest_dir;
    tar.phase    = TAR_PHASE_HEADER;
    g->tar       = &tar;

    while (!gz_peek_eof(g)) {
        if (++members > OW_UPD_GZIP_MAX_MEMBERS) {
            rc = OW_UPDATE_ERR_SECURITY;
            goto done;
        }
        if (gz_read_member(g) != 0) {
            rc = (g->err_code != 0) ? g->err_code : OW_UPDATE_ERR_ARCHIVE;
            goto done;
        }
    }

    if (members == 0u) {
        rc = OW_UPDATE_ERR_ARCHIVE;
        goto done;
    }
    /* Reject truncated TAR entries or unclosed headers. */
    if (tar.phase != TAR_PHASE_EOF &&
        !(tar.phase == TAR_PHASE_HEADER && tar.hdr_pos == 0u)) {
        rc = OW_UPDATE_ERR_ARCHIVE;
        goto done;
    }
    if (tar.cur_fp != NULL) {
        rc = OW_UPDATE_ERR_ARCHIVE;
        goto done;
    }

    if (out_files != NULL) *out_files = tar.files_extracted;
    if (out_bytes != NULL) *out_bytes = tar.bytes_extracted;

done:
    tar_stream_close_cur(&tar);
    return rc;
}

int ow_updater_extract_targz_memory(const uint8_t *data, size_t len,
                                    const char *dest_dir,
                                    uint32_t *out_files, uint64_t *out_bytes)
{
    gz_reader *g;
    int rc;
    if (data == NULL || len == 0u || dest_dir == NULL || dest_dir[0] == '\0') {
        return OW_UPDATE_ERR_INVALID;
    }
    g = (gz_reader *)calloc(1u, sizeof(gz_reader));
    if (g == NULL) return OW_UPDATE_ERR_IO;
    g->mem     = data;
    g->mem_len = len;
    rc = upd_extract_targz_common(g, dest_dir, out_files, out_bytes);
    free(g);
    return rc;
}

int ow_updater_extract_targz_file(const char *targz_path, const char *dest_dir,
                                  uint32_t *out_files, uint64_t *out_bytes)
{
    gz_reader *g;
    int rc;
    if (targz_path == NULL || targz_path[0] == '\0' || dest_dir == NULL || dest_dir[0] == '\0') {
        return OW_UPDATE_ERR_INVALID;
    }
    g = (gz_reader *)calloc(1u, sizeof(gz_reader));
    if (g == NULL) return OW_UPDATE_ERR_IO;
    g->fp = fopen(targz_path, "rb");
    if (g->fp == NULL) {
        free(g);
        return OW_UPDATE_ERR_IO;
    }
    rc = upd_extract_targz_common(g, dest_dir, out_files, out_bytes);
    fclose(g->fp);
    free(g);
    return rc;
}

/* Pre-check ZIP central directory entry count and total bytes against the tighter
 * updater caps (4096 files, 512 MiB extracted, strict updater path sanitization)
 * before delegating decompression to ow_zip_extract_file(). */
static int upd_prevalidate_zip_file(const char *zip_path)
{
    FILE *fp;
    uint64_t fsize = 0u;
    uint64_t tail_len;
    uint8_t *tail = NULL;
    uint8_t *cd = NULL;
    uint16_t num_entries = 0u;
    uint32_t cd_size = 0u, cd_off = 0u;
    size_t pos;
    int found_eocd = 0;
    uint64_t total_uncomp = 0u;
    uint32_t i;
    int rc = OW_UPDATE_OK;

    fp = fopen(zip_path, "rb");
    if (fp == NULL) return OW_UPDATE_ERR_IO;

#if defined(_WIN32)
    if (_fseeki64(fp, 0, SEEK_END) != 0) { fclose(fp); return OW_UPDATE_ERR_IO; }
    {
        __int64 s = _ftelli64(fp);
        if (s < 22) { fclose(fp); return OW_UPDATE_ERR_ARCHIVE; }
        fsize = (uint64_t)s;
    }
#else
    if (fseeko(fp, 0, SEEK_END) != 0) { fclose(fp); return OW_UPDATE_ERR_IO; }
    {
        off_t s = ftello(fp);
        if (s < 22) { fclose(fp); return OW_UPDATE_ERR_ARCHIVE; }
        fsize = (uint64_t)s;
    }
#endif
    tail_len = (fsize > 65557u) ? 65557u : fsize;
    tail = (uint8_t *)malloc((size_t)tail_len);
    if (tail == NULL) { fclose(fp); return OW_UPDATE_ERR_IO; }
#if defined(_WIN32)
    if (_fseeki64(fp, (__int64)(fsize - tail_len), SEEK_SET) != 0 ||
        fread(tail, 1u, (size_t)tail_len, fp) != (size_t)tail_len) {
        free(tail); fclose(fp); return OW_UPDATE_ERR_IO;
    }
#else
    if (fseeko(fp, (off_t)(fsize - tail_len), SEEK_SET) != 0 ||
        fread(tail, 1u, (size_t)tail_len, fp) != (size_t)tail_len) {
        free(tail); fclose(fp); return OW_UPDATE_ERR_IO;
    }
#endif

    for (pos = (size_t)tail_len - 22u; ; pos--) {
        if (upd_rd32_le(tail + pos) == 0x06054B50u) {
            uint16_t clen = upd_rd16_le(tail + pos + 20u);
            if ((uint64_t)pos + 22u + (uint64_t)clen == tail_len) {
                num_entries = upd_rd16_le(tail + pos + 10u);
                cd_size     = upd_rd32_le(tail + pos + 12u);
                cd_off      = upd_rd32_le(tail + pos + 16u);
                found_eocd  = 1;
                break;
            }
        }
        if (pos == 0u) break;
    }
    free(tail);
    if (!found_eocd) { fclose(fp); return OW_UPDATE_ERR_ARCHIVE; }
    if ((uint32_t)num_entries > OW_UPDATER_MAX_EXTRACT_FILES) {
        fclose(fp);
        return OW_UPDATE_ERR_SECURITY;
    }
    if ((uint64_t)cd_off + (uint64_t)cd_size > fsize || cd_size > 16u * 1024u * 1024u) {
        fclose(fp);
        return OW_UPDATE_ERR_ARCHIVE;
    }
    if (num_entries == 0u) {
        fclose(fp);
        return OW_UPDATE_OK;
    }

    cd = (uint8_t *)malloc((size_t)cd_size);
    if (cd == NULL) { fclose(fp); return OW_UPDATE_ERR_IO; }
#if defined(_WIN32)
    if (_fseeki64(fp, (__int64)cd_off, SEEK_SET) != 0 ||
        fread(cd, 1u, (size_t)cd_size, fp) != (size_t)cd_size) {
        free(cd); fclose(fp); return OW_UPDATE_ERR_IO;
    }
#else
    if (fseeko(fp, (off_t)cd_off, SEEK_SET) != 0 ||
        fread(cd, 1u, (size_t)cd_size, fp) != (size_t)cd_size) {
        free(cd); fclose(fp); return OW_UPDATE_ERR_IO;
    }
#endif
    fclose(fp);

    pos = 0u;
    for (i = 0u; i < (uint32_t)num_entries; i++) {
        uint16_t name_len, extra_len, cmt_len;
        uint32_t uncomp_size, ext_attr;
        char clean_rel[OW_UPD_PATH_CAP];
        int is_dir = 0;

        if (pos + 46u > (size_t)cd_size || upd_rd32_le(cd + pos) != 0x02014B50u) {
            rc = OW_UPDATE_ERR_ARCHIVE;
            break;
        }
        uncomp_size = upd_rd32_le(cd + pos + 24u);
        name_len    = upd_rd16_le(cd + pos + 28u);
        extra_len   = upd_rd16_le(cd + pos + 30u);
        cmt_len     = upd_rd16_le(cd + pos + 32u);
        ext_attr    = upd_rd32_le(cd + pos + 38u);
        if (pos + 46u + (size_t)name_len + (size_t)extra_len + (size_t)cmt_len > (size_t)cd_size) {
            rc = OW_UPDATE_ERR_ARCHIVE;
            break;
        }
        {
            uint32_t pmode = (ext_attr >> 16u) & 0xF000u;
            if (pmode != 0u && pmode != 0x8000u && pmode != 0x4000u) {
                rc = OW_UPDATE_ERR_SECURITY;
                break;
            }
            if ((ext_attr & 0x0400u) != 0u) { /* Windows FILE_ATTRIBUTE_REPARSE_POINT */
                rc = OW_UPDATE_ERR_SECURITY;
                break;
            }
        }
        if (ow_updater_sanitize_archive_path((const char *)(cd + pos + 46u), (size_t)name_len,
                                             clean_rel, sizeof(clean_rel), &is_dir) != OW_UPDATE_OK) {
            rc = OW_UPDATE_ERR_SECURITY;
            break;
        }
        if (!is_dir) {
            if ((uint64_t)uncomp_size > OW_UPDATER_MAX_ARCHIVE_BYTES ||
                total_uncomp > OW_UPDATER_MAX_EXTRACT_BYTES - (uint64_t)uncomp_size) {
                rc = OW_UPDATE_ERR_SECURITY;
                break;
            }
            total_uncomp += (uint64_t)uncomp_size;
        }
        pos += 46u + (size_t)name_len + (size_t)extra_len + (size_t)cmt_len;
    }

    free(cd);
    return rc;
}

int ow_updater_extract_zip_file(const char *zip_path, const char *dest_dir,
                                uint32_t *out_files, uint64_t *out_bytes)
{
    int rc;
    if (out_files != NULL) *out_files = 0u;
    if (out_bytes != NULL) *out_bytes = 0u;
    if (zip_path == NULL || zip_path[0] == '\0' || dest_dir == NULL || dest_dir[0] == '\0') {
        return OW_UPDATE_ERR_INVALID;
    }

    rc = upd_prevalidate_zip_file(zip_path);
    if (rc != OW_UPDATE_OK) return rc;

    rc = ow_zip_extract_file(zip_path, dest_dir, NULL, NULL, out_files, out_bytes);
    if (rc == OW_ASSET_OK) return OW_UPDATE_OK;
    if (rc == OW_ASSET_ERR_SECURITY) return OW_UPDATE_ERR_SECURITY;
    if (rc == OW_ASSET_ERR_BAD_ARCHIVE || rc == OW_ASSET_ERR_UNSUPPORTED) return OW_UPDATE_ERR_ARCHIVE;
    return OW_UPDATE_ERR_IO;
}

/* ---------------------------------------------------------------------------
 * 9. HTTPS-Only Manual-Redirect Fetcher (libcurl / WinHTTP / Test Mock)
 * --------------------------------------------------------------------------- */

typedef struct upd_http_sink {
    /* Either memory sink (fp == NULL) or file sink (fp != NULL). */
    uint8_t              *mem;
    size_t                mem_len;
    size_t                mem_cap;
    FILE                 *fp;
    uint64_t              bytes_written;
    uint64_t              max_bytes;
    uint64_t              expected_total;
    int                   overflow;
    int                   io_error;
    int                   cancelled;

    int                   has_sha256;
    ow_sha256_ctx         sha;

    char                  location[1024];
    int                   location_count;
    int                   location_invalid;

    ow_update_ui_state    phase;
    ow_update_progress_fn progress_cb;
    void                 *progress_ctx;
} upd_http_sink;

#if defined(OW_UPD_USE_CURL) || \
    (defined(_WIN32) && defined(OW_STANDALONE_HAVE_NET) && OW_STANDALONE_HAVE_NET) || \
    (defined(OW_UPDATER_ENABLE_TEST_HOOKS) && OW_UPDATER_ENABLE_TEST_HOOKS)
static int upd_sink_write(upd_http_sink *s, const uint8_t *data, size_t n)
{
    if (n == 0u) return 0;
    if (s->bytes_written > s->max_bytes || (uint64_t)n > s->max_bytes - s->bytes_written) {
        s->overflow = 1;
        return -1;
    }
    if (s->fp != NULL) {
        if (fwrite(data, 1u, n, s->fp) != n) {
            s->io_error = 1;
            return -1;
        }
    } else {
        if (s->mem_len + n + 1u > s->mem_cap) {
            size_t ncap = (s->mem_cap == 0u) ? 4096u : (s->mem_cap * 2u);
            uint8_t *next;
            while (ncap < s->mem_len + n + 1u) ncap *= 2u;
            if ((uint64_t)ncap > s->max_bytes + 1u) {
                ncap = (size_t)s->max_bytes + 1u;
            }
            next = (uint8_t *)realloc(s->mem, ncap);
            if (next == NULL) {
                s->io_error = 1;
                return -1;
            }
            s->mem     = next;
            s->mem_cap = ncap;
        }
        memcpy(s->mem + s->mem_len, data, n);
        s->mem_len += n;
        s->mem[s->mem_len] = '\0';
    }
    if (s->has_sha256) {
        ow_sha256_update(&s->sha, data, n);
    }
    s->bytes_written += (uint64_t)n;

    if (s->progress_cb != NULL) {
        if (s->progress_cb(s->phase, s->bytes_written, s->expected_total, NULL, s->progress_ctx) != 0) {
            s->cancelled = 1;
            return -1;
        }
    }
    return 0;
}
#endif

static int upd_resolve_redirect_url(const char *current_host, const char *location,
                                    char *out_url, size_t out_cap)
{
    if (location == NULL || location[0] == '\0' || out_url == NULL || out_cap == 0u) {
        return OW_UPDATE_ERR_SECURITY;
    }
    /* Reject protocol-relative redirects like "//evil.com/x". */
    if (location[0] == '/' && location[1] == '/') {
        return OW_UPDATE_ERR_SECURITY;
    }
    if (location[0] == '/') {
        int n = snprintf(out_url, out_cap, "https://%s%s", current_host, location);
        if (n <= 0 || (size_t)n >= out_cap) return OW_UPDATE_ERR_SECURITY;
    } else {
        if (strlen(location) >= out_cap) return OW_UPDATE_ERR_SECURITY;
        upd_copy_str(out_url, out_cap, location);
    }
    return ow_updater_validate_url(out_url);
}

#if defined(OW_UPD_USE_CURL)

static size_t upd_curl_write_cb(char *ptr, size_t size, size_t nmemb, void *userdata)
{
    upd_http_sink *s = (upd_http_sink *)userdata;
    size_t total;
    if (size != 0u && nmemb > SIZE_MAX / size) {
        s->overflow = 1;
        return 0u;
    }
    total = size * nmemb;
    if (upd_sink_write(s, (const uint8_t *)ptr, total) != 0) {
        return 0u;
    }
    return total;
}

static size_t upd_curl_header_cb(char *buffer, size_t size, size_t nitems, void *userdata)
{
    upd_http_sink *s = (upd_http_sink *)userdata;
    size_t total = size * nitems;
    if (total > 9u && upd_ci_eq_n(buffer, "Location:", 9u)) {
        size_t start = 9u;
        size_t end = total;
        size_t vlen;
        while (start < end && (buffer[start] == ' ' || buffer[start] == '\t')) start++;
        while (end > start && (buffer[end - 1u] == '\r' || buffer[end - 1u] == '\n' ||
                               buffer[end - 1u] == ' ' || buffer[end - 1u] == '\t')) {
            end--;
        }
        vlen = end - start;
        s->location_count++;
        if (s->location_count > 1 || vlen == 0u || vlen >= sizeof(s->location)) {
            s->location_invalid = 1;
        } else {
            memcpy(s->location, buffer + start, vlen);
            s->location[vlen] = '\0';
        }
    }
    return total;
}

static int upd_curl_xferinfo_cb(void *clientp, curl_off_t dltotal, curl_off_t dlnow,
                                curl_off_t ultotal, curl_off_t ulnow)
{
    upd_http_sink *s = (upd_http_sink *)clientp;
    (void)ultotal;
    (void)ulnow;
    if (dltotal > 0 && (uint64_t)dltotal > s->max_bytes) {
        s->overflow = 1;
        return 1;
    }
    if (dltotal > 0 && s->expected_total == 0u) {
        s->expected_total = (uint64_t)dltotal;
    }
    if (s->progress_cb != NULL) {
        uint64_t done = (dlnow > 0) ? (uint64_t)dlnow : s->bytes_written;
        if (s->progress_cb(s->phase, done, s->expected_total, NULL, s->progress_ctx) != 0) {
            s->cancelled = 1;
            return 1;
        }
    }
    return 0;
}

static int upd_http_once_platform(const char *url, const char *host, int is_api_json,
                                  uint32_t connect_ms, uint32_t total_ms,
                                  upd_http_sink *sink, uint32_t *out_status)
{
    CURL *curl;
    struct curl_slist *headers = NULL;
    CURLcode res;
    long http_code = 0;

    (void)host;
    *out_status = 0u;
    curl = curl_easy_init();
    if (curl == NULL) return OW_UPDATE_ERR_IO;

    if (is_api_json && strcmp(host, "api.github.com") == 0) {
        headers = curl_slist_append(headers, "Accept: application/vnd.github+json");
        headers = curl_slist_append(headers, "X-GitHub-Api-Version: 2022-11-28");
    } else {
        headers = curl_slist_append(headers, "Accept: application/octet-stream");
    }

    (void)curl_easy_setopt(curl, CURLOPT_URL, url);
    (void)curl_easy_setopt(curl, CURLOPT_USERAGENT, ow_updater_user_agent());
    (void)curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    (void)curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, upd_curl_write_cb);
    (void)curl_easy_setopt(curl, CURLOPT_WRITEDATA, sink);
    (void)curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, upd_curl_header_cb);
    (void)curl_easy_setopt(curl, CURLOPT_HEADERDATA, sink);
    (void)curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    (void)curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, upd_curl_xferinfo_cb);
    (void)curl_easy_setopt(curl, CURLOPT_XFERINFODATA, sink);
    (void)curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    (void)curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    (void)curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    (void)curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    (void)curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, (long)connect_ms);
    (void)curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, (long)total_ms);
    (void)curl_easy_setopt(curl, CURLOPT_NETRC, (long)CURL_NETRC_IGNORED);
    (void)curl_easy_setopt(curl, CURLOPT_MAXFILESIZE_LARGE, (curl_off_t)sink->max_bytes);
#if defined(CURLOPT_PROTOCOLS_STR)
    (void)curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https");
    (void)curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
#elif defined(CURLOPT_PROTOCOLS)
    (void)curl_easy_setopt(curl, CURLOPT_PROTOCOLS, (long)CURLPROTO_HTTPS);
    (void)curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, (long)CURLPROTO_HTTPS);
#endif

    res = curl_easy_perform(curl);
    (void)curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    *out_status = (http_code > 0) ? (uint32_t)http_code : 0u;
    if (sink->cancelled) return OW_UPDATE_ERR_CANCELLED;
    if (sink->overflow)  return OW_UPDATE_ERR_SECURITY;
    if (sink->io_error)  return OW_UPDATE_ERR_IO;
    if (res != CURLE_OK) {
        if (res == CURLE_OPERATION_TIMEDOUT) return OW_UPDATE_ERR_TIMEOUT;
        if (res == CURLE_PEER_FAILED_VERIFICATION || res == CURLE_SSL_CONNECT_ERROR ||
            res == CURLE_SSL_CACERT_BADFILE || res == CURLE_UNSUPPORTED_PROTOCOL ||
            res == CURLE_FILESIZE_EXCEEDED) {
            return OW_UPDATE_ERR_SECURITY;
        }
        return OW_UPDATE_ERR_NETWORK;
    }
    return OW_UPDATE_OK;
}

#elif defined(_WIN32) && defined(OW_STANDALONE_HAVE_NET) && OW_STANDALONE_HAVE_NET

static int upd_http_once_platform(const char *url, const char *host, int is_api_json,
                                  uint32_t connect_ms, uint32_t total_ms,
                                  upd_http_sink *sink, uint32_t *out_status)
{
    char parsed_host[128];
    char parsed_path[OW_UPD_PATH_CAP];
    wchar_t whost[128];
    wchar_t wpath[OW_UPD_PATH_CAP];
    wchar_t wua[128];
    HINTERNET h_sess = NULL;
    HINTERNET h_conn = NULL;
    HINTERNET h_req  = NULL;
    DWORD status = 0u;
    DWORD status_sz = sizeof(status);
    DWORD disable_feat = WINHTTP_DISABLE_REDIRECTS;
    DWORD access_type;
    int rc = OW_UPDATE_ERR_NETWORK;

    (void)host;
    *out_status = 0u;
    if (upd_parse_https_url(url, parsed_host, sizeof(parsed_host),
                            parsed_path, sizeof(parsed_path)) != OW_UPDATE_OK) {
        return OW_UPDATE_ERR_SECURITY;
    }
    if (upd_utf8_to_wide(parsed_host, whost, (int)(sizeof(whost) / sizeof(whost[0]))) != 0 ||
        upd_utf8_to_wide(parsed_path, wpath, (int)(sizeof(wpath) / sizeof(wpath[0]))) != 0 ||
        upd_utf8_to_wide(ow_updater_user_agent(), wua, (int)(sizeof(wua) / sizeof(wua[0]))) != 0) {
        return OW_UPDATE_ERR_INVALID;
    }

#ifdef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
    access_type = WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY;
#else
    access_type = WINHTTP_ACCESS_TYPE_DEFAULT_PROXY;
#endif
    h_sess = WinHttpOpen(wua, access_type, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0u);
    if (h_sess == NULL) {
        h_sess = WinHttpOpen(wua, WINHTTP_ACCESS_TYPE_NO_PROXY,
                             WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0u);
    }
    if (h_sess == NULL) goto cleanup;

    (void)WinHttpSetTimeouts(h_sess, (int)connect_ms, (int)connect_ms,
                             (int)total_ms, (int)total_ms);

    h_conn = WinHttpConnect(h_sess, whost, INTERNET_DEFAULT_HTTPS_PORT, 0u);
    if (h_conn == NULL) goto cleanup;

    h_req = WinHttpOpenRequest(h_conn, L"GET", wpath, NULL, WINHTTP_NO_REFERER,
                               WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (h_req == NULL) goto cleanup;

    if (!WinHttpSetOption(h_req, WINHTTP_OPTION_DISABLE_FEATURE,
                          &disable_feat, (DWORD)sizeof(disable_feat))) {
        rc = OW_UPDATE_ERR_SECURITY;
        goto cleanup;
    }
    if (is_api_json && strcmp(parsed_host, "api.github.com") == 0) {
        const wchar_t *hdrs = L"Accept: application/vnd.github+json\r\n"
                              L"X-GitHub-Api-Version: 2022-11-28\r\n";
        (void)WinHttpAddRequestHeaders(h_req, hdrs, (DWORD)-1L, WINHTTP_ADDREQ_FLAG_ADD);
    } else {
        (void)WinHttpAddRequestHeaders(h_req, L"Accept: application/octet-stream\r\n",
                                       (DWORD)-1L, WINHTTP_ADDREQ_FLAG_ADD);
    }

    if (!WinHttpSendRequest(h_req, WINHTTP_NO_ADDITIONAL_HEADERS, 0u,
                            WINHTTP_NO_REQUEST_DATA, 0u, 0u, 0u) ||
        !WinHttpReceiveResponse(h_req, NULL)) {
        DWORD err = GetLastError();
        if (err == ERROR_WINHTTP_TIMEOUT) rc = OW_UPDATE_ERR_TIMEOUT;
        else if (err == ERROR_WINHTTP_SECURE_FAILURE) rc = OW_UPDATE_ERR_SECURITY;
        else rc = OW_UPDATE_ERR_NETWORK;
        goto cleanup;
    }

    if (WinHttpQueryHeaders(h_req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_sz,
                            WINHTTP_NO_HEADER_INDEX)) {
        *out_status = (uint32_t)status;
    }

    if (status == 301u || status == 302u || status == 303u || status == 307u || status == 308u) {
        wchar_t wloc[1024];
        DWORD wloc_sz = sizeof(wloc);
        DWORD hdr_idx = 0u;
        if (WinHttpQueryHeaders(h_req, WINHTTP_QUERY_LOCATION,
                                WINHTTP_HEADER_NAME_BY_INDEX, wloc, &wloc_sz,
                                &hdr_idx)) {
            wchar_t wloc2[64];
            DWORD wloc2_sz = sizeof(wloc2);
            if (WinHttpQueryHeaders(h_req, WINHTTP_QUERY_LOCATION,
                                    WINHTTP_HEADER_NAME_BY_INDEX, wloc2, &wloc2_sz,
                                    &hdr_idx) ||
                GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
                sink->location_invalid = 1;
            } else if (upd_wide_to_utf8(wloc, sink->location, (int)sizeof(sink->location)) == 0) {
                sink->location_count = 1;
            } else {
                sink->location_invalid = 1;
            }
        }
        rc = OW_UPDATE_OK;
        goto cleanup;
    }

    if (status == 200u) {
        wchar_t wclen[64];
        DWORD wclen_sz = sizeof(wclen);
        if (WinHttpQueryHeaders(h_req, WINHTTP_QUERY_CONTENT_LENGTH,
                                WINHTTP_HEADER_NAME_BY_INDEX, wclen, &wclen_sz,
                                WINHTTP_NO_HEADER_INDEX)) {
            char clen_u8[64];
            if (upd_wide_to_utf8(wclen, clen_u8, (int)sizeof(clen_u8)) == 0) {
                uint64_t cl = (uint64_t)strtoull(clen_u8, NULL, 10);
                if (cl > sink->max_bytes) {
                    sink->overflow = 1;
                    rc = OW_UPDATE_ERR_SECURITY;
                    goto cleanup;
                }
                if (cl > 0u && sink->expected_total == 0u) {
                    sink->expected_total = cl;
                }
            }
        }

        for (;;) {
            uint8_t chunk[16384];
            DWORD avail = 0u;
            DWORD got = 0u;
            if (!WinHttpQueryDataAvailable(h_req, &avail)) {
                rc = (GetLastError() == ERROR_WINHTTP_TIMEOUT) ? OW_UPDATE_ERR_TIMEOUT : OW_UPDATE_ERR_NETWORK;
                goto cleanup;
            }
            if (avail == 0u) break;
            if (avail > sizeof(chunk)) avail = (DWORD)sizeof(chunk);
            if (!WinHttpReadData(h_req, chunk, avail, &got)) {
                rc = (GetLastError() == ERROR_WINHTTP_TIMEOUT) ? OW_UPDATE_ERR_TIMEOUT : OW_UPDATE_ERR_NETWORK;
                goto cleanup;
            }
            if (got == 0u) break;
            if (upd_sink_write(sink, chunk, (size_t)got) != 0) {
                if (sink->cancelled) rc = OW_UPDATE_ERR_CANCELLED;
                else if (sink->overflow) rc = OW_UPDATE_ERR_SECURITY;
                else rc = OW_UPDATE_ERR_IO;
                goto cleanup;
            }
        }
    }
    rc = OW_UPDATE_OK;

cleanup:
    if (h_req != NULL)  WinHttpCloseHandle(h_req);
    if (h_conn != NULL) WinHttpCloseHandle(h_conn);
    if (h_sess != NULL) WinHttpCloseHandle(h_sess);
    return rc;
}

#else

static int upd_http_once_platform(const char *url, const char *host, int is_api_json,
                                  uint32_t connect_ms, uint32_t total_ms,
                                  upd_http_sink *sink, uint32_t *out_status)
{
    (void)url; (void)host; (void)is_api_json;
    (void)connect_ms; (void)total_ms; (void)sink;
    *out_status = 0u;
#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
    return OW_UPDATE_ERR_UNSUPPORTED;
#else
    return OW_UPDATE_ERR_NET_DISABLED;
#endif
}

#endif

/* Unified HTTPS GET with manual <= 5-hop redirect validation. */
static int upd_https_fetch(const char *start_url, int is_api_json,
                           uint32_t connect_ms, uint32_t total_ms,
                           uint64_t max_bytes, uint64_t expected_total,
                           const char *dest_file_opt,
                           ow_update_ui_state phase,
                           ow_update_progress_fn progress_cb, void *progress_ctx,
                           uint8_t **out_mem, size_t *out_len,
                           char out_sha256_hex[OW_SHA256_HEX_SIZE],
                           uint32_t *out_http_status)
{
    char cur_url[OW_UPD_PATH_CAP];
    uint32_t hop;

    if (out_mem != NULL) *out_mem = NULL;
    if (out_len != NULL) *out_len = 0u;
    if (out_sha256_hex != NULL) out_sha256_hex[0] = '\0';
    if (out_http_status != NULL) *out_http_status = 0u;

    if (start_url == NULL || strlen(start_url) >= sizeof(cur_url)) {
        return OW_UPDATE_ERR_SECURITY;
    }
    upd_copy_str(cur_url, sizeof(cur_url), start_url);

    for (hop = 0u; hop <= OW_UPDATER_MAX_REDIRECTS; hop++) {
        char cur_host[128];
        upd_http_sink sink;
        uint32_t http_status = 0u;
        int rc;

        /* Strictly validate EVERY URL (initial + every redirect hop!). */
        if (upd_parse_https_url(cur_url, cur_host, sizeof(cur_host), NULL, 0u) != OW_UPDATE_OK) {
            return OW_UPDATE_ERR_SECURITY;
        }

        memset(&sink, 0, sizeof(sink));
        sink.max_bytes      = max_bytes;
        sink.expected_total = expected_total;
        sink.phase          = phase;
        sink.progress_cb    = progress_cb;
        sink.progress_ctx   = progress_ctx;
        if (out_sha256_hex != NULL) {
            sink.has_sha256 = 1;
            ow_sha256_init(&sink.sha);
        }

        if (dest_file_opt != NULL) {
            int sec_err = 0;
            sink.fp = upd_open_excl_write(dest_file_opt, 0, &sec_err);
            if (sink.fp == NULL) {
                return sec_err ? OW_UPDATE_ERR_SECURITY : OW_UPDATE_ERR_IO;
            }
        }

#if defined(OW_UPDATER_ENABLE_TEST_HOOKS) && OW_UPDATER_ENABLE_TEST_HOOKS
        if (g_test_transport_fn != NULL) {
            ow_updater_mock_response mresp;
            memset(&mresp, 0, sizeof(mresp));
            rc = g_test_transport_fn(cur_url, &mresp, g_test_transport_ctx);
            http_status = mresp.http_status;
            if (rc == 0 && mresp.transport_err != 0) {
                rc = mresp.transport_err;
            }
            if (rc == 0) {
                if (mresp.location[0] != '\0') {
                    upd_copy_str(sink.location, sizeof(sink.location), mresp.location);
                    sink.location_count = 1;
                }
                if (http_status == 200u && mresp.body != NULL && mresp.body_len > 0u) {
                    if (upd_sink_write(&sink, mresp.body, mresp.body_len) != 0) {
                        if (sink.cancelled) rc = OW_UPDATE_ERR_CANCELLED;
                        else if (sink.overflow) rc = OW_UPDATE_ERR_SECURITY;
                        else rc = OW_UPDATE_ERR_IO;
                    }
                }
            }
        } else
#endif
        {
            rc = upd_http_once_platform(cur_url, cur_host, is_api_json,
                                        connect_ms, total_ms, &sink, &http_status);
        }

        if (sink.fp != NULL) {
            int close_rc = fclose(sink.fp);
            sink.fp = NULL;
            if (close_rc != 0 && rc == OW_UPDATE_OK) {
                rc = OW_UPDATE_ERR_IO;
            }
        }

        if (out_http_status != NULL) *out_http_status = http_status;

        if (rc != OW_UPDATE_OK) {
            free(sink.mem);
            if (dest_file_opt != NULL) (void)upd_unlink_file(dest_file_opt);
            return rc;
        }

        /* Explicit manual redirect handling with full re-validation. */
        if (http_status == 301u || http_status == 302u || http_status == 303u ||
            http_status == 307u || http_status == 308u) {
            char next_url[OW_UPD_PATH_CAP];
            free(sink.mem);
            if (dest_file_opt != NULL) (void)upd_unlink_file(dest_file_opt);
            if (hop >= OW_UPDATER_MAX_REDIRECTS) {
                return OW_UPDATE_ERR_SECURITY;
            }
            if (sink.location_invalid || sink.location_count != 1 || sink.location[0] == '\0') {
                return OW_UPDATE_ERR_SECURITY;
            }
            if (upd_resolve_redirect_url(cur_host, sink.location, next_url, sizeof(next_url)) != OW_UPDATE_OK) {
                return OW_UPDATE_ERR_SECURITY;
            }
            upd_copy_str(cur_url, sizeof(cur_url), next_url);
            continue;
        }

        if (http_status != 200u) {
            free(sink.mem);
            if (dest_file_opt != NULL) (void)upd_unlink_file(dest_file_opt);
            return OW_UPDATE_ERR_HTTP;
        }

        if (out_sha256_hex != NULL) {
            uint8_t digest[OW_SHA256_DIGEST_SIZE];
            ow_sha256_final(&sink.sha, digest);
            ow_sha256_to_hex(digest, out_sha256_hex);
        }
        if (out_mem != NULL) *out_mem = sink.mem;
        else free(sink.mem);
        if (out_len != NULL) *out_len = sink.mem_len;
        return OW_UPDATE_OK;
    }

    return OW_UPDATE_ERR_SECURITY;
}

/* ---------------------------------------------------------------------------
 * 10. Atomic Binary Swap, Rollback & `.old` Backup Cleanup
 * --------------------------------------------------------------------------- */

static int upd_is_known_bundle_backup(const char *filename)
{
    static const char *const k_known_old[] = {
        "openoutwars.old",
        "openoutwars.exe.old",
        "openoutwars-mcp.old",
        "openoutwars-mcp.exe.old",
        "owedit.old",
        "owedit.exe.old",
        "owedit-agent.old",
        "owedit-agent.exe.old",
        "owedit-mcp.old",
        "owedit-mcp.exe.old",
        "ow-lobby.old",
        "ow-lobby.exe.old",
        "LICENSE.old",
        "LICENSE-ADDENDUM.md.old",
        "NOTICE.old",
        "README.txt.old",
        "Info.plist.old",
        "SDL3.dll.old"
    };
    size_t i;
    if (filename == NULL) return 0;
    for (i = 0u; i < sizeof(k_known_old) / sizeof(k_known_old[0]); i++) {
        if (upd_ci_eq(filename, k_known_old[i])) return 1;
    }
    if (upd_ci_endswith(filename, ".dll.old")) return 1;
    return 0;
}

#if !defined(_WIN32)
/* Detect macOS `.app` bundle layout: `<parent>/<Name>.app/Contents/MacOS`.
 * Kept platform-independent on POSIX so Linux CI tests exercise the exact
 * `release.yml` macOS bundle install & cleanup logic too. */
static int upd_detect_macos_app_bundle(const char *install_dir,
                                       char *out_contents_dir, size_t contents_cap,
                                       char *out_bundle_parent, size_t parent_cap)
{
    static const char k_suffix[] = "/Contents/MacOS";
    const size_t suffix_len = sizeof(k_suffix) - 1u;
    size_t len;
    size_t bundle_len;
    char bundle_root[OW_UPD_PATH_CAP];

    if (out_contents_dir != NULL && contents_cap > 0u) out_contents_dir[0] = '\0';
    if (out_bundle_parent != NULL && parent_cap > 0u) out_bundle_parent[0] = '\0';
    if (install_dir == NULL || install_dir[0] == '\0') return 0;

    len = strlen(install_dir);
    while (len > 1u && install_dir[len - 1u] == '/') {
        len--;
    }
    if (len <= suffix_len + 5u) return 0;
    if (memcmp(install_dir + len - suffix_len, k_suffix, suffix_len) != 0) {
        return 0;
    }

    bundle_len = len - suffix_len;
    if (bundle_len >= sizeof(bundle_root)) return 0;
    /* Require `<Name>.app` with non-empty `<Name>` before `.app`. */
    if (bundle_len < 5u || memcmp(install_dir + bundle_len - 4u, ".app", 4u) != 0 ||
        install_dir[bundle_len - 5u] == '/') {
        return 0;
    }

    memcpy(bundle_root, install_dir, bundle_len);
    bundle_root[bundle_len] = '\0';

    if (out_contents_dir != NULL && contents_cap > 0u) {
        if (upd_join_path(bundle_root, "Contents", out_contents_dir, contents_cap) != 0) {
            return 0;
        }
    }
    if (out_bundle_parent != NULL && parent_cap > 0u) {
        if (upd_dirname(bundle_root, out_bundle_parent, parent_cap) != 0) {
            return 0;
        }
    }
    return 1;
}

static int upd_cleanup_known_old_in_dir(const char *dir)
{
    DIR *d;
    struct dirent *ent;
    int removed = 0;

    if (dir == NULL || dir[0] == '\0' || upd_is_symlink(dir) || !upd_is_dir_nofollow(dir)) {
        return 0;
    }
    d = opendir(dir);
    if (d == NULL) return 0;
    while ((ent = readdir(d)) != NULL) {
        char full[OW_UPD_PATH_CAP];
        if (!upd_is_known_bundle_backup(ent->d_name)) continue;
        if (upd_join_path(dir, ent->d_name, full, sizeof(full)) != 0) continue;
        if (upd_is_regular_file(full)) {
            if (upd_unlink_file(full) == 0) removed++;
        }
    }
    closedir(d);
    return removed;
}

/* Inside `<Name>.app/Contents/Resources`, remove `<res>.old` backups only when
 * the companion updated `<res>` regular file exists alongside it. */
static int upd_cleanup_resources_old_in_dir(const char *res_dir)
{
    DIR *d;
    struct dirent *ent;
    int removed = 0;

    if (res_dir == NULL || res_dir[0] == '\0' ||
        upd_is_symlink(res_dir) || !upd_is_dir_nofollow(res_dir)) {
        return 0;
    }
    d = opendir(res_dir);
    if (d == NULL) return 0;
    while ((ent = readdir(d)) != NULL) {
        size_t nlen = strlen(ent->d_name);
        char base_name[260];
        char full_old[OW_UPD_PATH_CAP];
        char full_cur[OW_UPD_PATH_CAP];
        if (nlen <= 4u || nlen >= sizeof(base_name) || !upd_ci_endswith(ent->d_name, ".old")) {
            continue;
        }
        memcpy(base_name, ent->d_name, nlen - 4u);
        base_name[nlen - 4u] = '\0';
        if (!asset_name_safe(base_name)) continue;
        if (upd_join_path(res_dir, ent->d_name, full_old, sizeof(full_old)) != 0 ||
            upd_join_path(res_dir, base_name, full_cur, sizeof(full_cur)) != 0) {
            continue;
        }
        if (upd_is_regular_file(full_old) && upd_is_regular_file(full_cur)) {
            if (upd_unlink_file(full_old) == 0) removed++;
        }
    }
    closedir(d);
    return removed;
}
#endif

int ow_updater_cleanup_old_backups(const char *install_dir)
{
    char dir_buf[OW_UPD_PATH_CAP];
    const char *dir = install_dir;
    int removed = 0;

    if (dir == NULL || dir[0] == '\0') {
        char exe_path[OW_UPD_PATH_CAP];
        if (upd_get_self_exe_path(exe_path, sizeof(exe_path)) != OW_UPDATE_OK ||
            upd_dirname(exe_path, dir_buf, sizeof(dir_buf)) != 0) {
            return 0;
        }
        dir = dir_buf;
    }
    if (upd_is_symlink(dir) || !upd_is_dir_nofollow(dir)) return 0;

#if defined(_WIN32)
    {
        char pat[OW_UPD_PATH_CAP];
        wchar_t wpat[OW_UPD_PATH_CAP];
        WIN32_FIND_DATAW ffd;
        HANDLE hfind;
        if (upd_join_path(dir, "*.old", pat, sizeof(pat)) == 0 &&
            upd_utf8_to_wide(pat, wpat, (int)OW_UPD_PATH_CAP) == 0) {
            hfind = FindFirstFileW(wpat, &ffd);
            if (hfind != INVALID_HANDLE_VALUE) {
                do {
                    char name[260];
                    char full[OW_UPD_PATH_CAP];
                    if ((ffd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0u) {
                        continue;
                    }
                    if (upd_wide_to_utf8(ffd.cFileName, name, (int)sizeof(name)) == 0 &&
                        upd_is_known_bundle_backup(name) &&
                        upd_join_path(dir, name, full, sizeof(full)) == 0) {
                        if (upd_unlink_file(full) == 0) removed++;
                    }
                } while (FindNextFileW(hfind, &ffd) != 0);
                FindClose(hfind);
            }
        }
    }
#else
    removed += upd_cleanup_known_old_in_dir(dir);
    {
        char contents_dir[OW_UPD_PATH_CAP];
        char bundle_parent[OW_UPD_PATH_CAP];
        if (upd_detect_macos_app_bundle(dir, contents_dir, sizeof(contents_dir),
                                        bundle_parent, sizeof(bundle_parent))) {
            char res_dir[OW_UPD_PATH_CAP];
            removed += upd_cleanup_known_old_in_dir(contents_dir);
            if (upd_join_path(contents_dir, "Resources", res_dir, sizeof(res_dir)) == 0) {
                removed += upd_cleanup_resources_old_in_dir(res_dir);
            }
            removed += upd_cleanup_known_old_in_dir(bundle_parent);
        }
    }
#endif
    return removed;
}

/* Detect single top-level wrapper directory inside an extracted bundle (e.g.
 * `OpenOutwars-v0.2.0-linux-x64/`) so both flat Windows ZIPs and nested
 * Linux/macOS tarballs install cleanly. */
static void upd_find_payload_root(const char *extracted_dir, char *out_root, size_t out_cap)
{
    char single_dir[OW_UPD_PATH_CAP];
    int dir_cnt = 0;
    int file_cnt = 0;

    single_dir[0] = '\0';
    upd_copy_str(out_root, out_cap, extracted_dir);

#if defined(_WIN32)
    {
        char pat[OW_UPD_PATH_CAP];
        wchar_t wpat[OW_UPD_PATH_CAP];
        WIN32_FIND_DATAW ffd;
        HANDLE hfind;
        if (upd_join_path(extracted_dir, "*", pat, sizeof(pat)) == 0 &&
            upd_utf8_to_wide(pat, wpat, (int)OW_UPD_PATH_CAP) == 0) {
            hfind = FindFirstFileW(wpat, &ffd);
            if (hfind != INVALID_HANDLE_VALUE) {
                do {
                    char name[260];
                    char child[OW_UPD_PATH_CAP];
                    if (wcscmp(ffd.cFileName, L".") == 0 || wcscmp(ffd.cFileName, L"..") == 0) continue;
                    if ((ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) continue;
                    if (upd_wide_to_utf8(ffd.cFileName, name, (int)sizeof(name)) != 0 ||
                        upd_join_path(extracted_dir, name, child, sizeof(child)) != 0) {
                        continue;
                    }
                    if ((ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0u) {
                        dir_cnt++;
                        if (dir_cnt == 1) upd_copy_str(single_dir, sizeof(single_dir), child);
                    } else {
                        file_cnt++;
                    }
                } while (FindNextFileW(hfind, &ffd) != 0);
                FindClose(hfind);
            }
        }
    }
#else
    {
        DIR *d = opendir(extracted_dir);
        struct dirent *ent;
        if (d != NULL) {
            while ((ent = readdir(d)) != NULL) {
                char child[OW_UPD_PATH_CAP];
                struct stat st;
                if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
                if (upd_join_path(extracted_dir, ent->d_name, child, sizeof(child)) != 0) continue;
                if (lstat(child, &st) != 0 || S_ISLNK(st.st_mode)) continue;
                if (S_ISDIR(st.st_mode)) {
                    dir_cnt++;
                    if (dir_cnt == 1) upd_copy_str(single_dir, sizeof(single_dir), child);
                } else if (S_ISREG(st.st_mode)) {
                    file_cnt++;
                }
            }
            closedir(d);
        }
    }
#endif

    if (file_cnt == 0 && dir_cnt == 1 && single_dir[0] != '\0') {
        upd_copy_str(out_root, out_cap, single_dir);
    }
}

typedef struct swap_entry {
    char src_path[OW_UPD_PATH_CAP];
    char dst_path[OW_UPD_PATH_CAP];
    char bak_path[OW_UPD_PATH_CAP];
    int  is_exec;
    int  had_existing;
    int  moved_new;
} swap_entry;

#if !defined(_WIN32)
static int upd_is_executable_name(const char *name)
{
    return (strcmp(name, "openoutwars") == 0 ||
            strcmp(name, "openoutwars-mcp") == 0 ||
            strcmp(name, "owedit") == 0 ||
            strcmp(name, "owedit-agent") == 0 ||
            strcmp(name, "owedit-mcp") == 0 ||
            strcmp(name, "ow-lobby") == 0) ? 1 : 0;
}
#endif

static int upd_add_swap_entry(swap_entry *entries, size_t *io_count, size_t max_entries,
                              const char *src, const char *dst, int is_exec)
{
    size_t i;
    swap_entry *e;

    if (entries == NULL || io_count == NULL || src == NULL || dst == NULL) {
        return OW_UPDATE_ERR_INVALID;
    }
    /* Reject duplicate destination paths so backups (*.old) can never collide or clobber. */
    for (i = 0u; i < *io_count; i++) {
#if defined(_WIN32)
        if (upd_ci_eq(entries[i].dst_path, dst)) {
            return OW_UPDATE_ERR_SECURITY;
        }
#else
        if (strcmp(entries[i].dst_path, dst) == 0) {
            return OW_UPDATE_ERR_SECURITY;
        }
#endif
    }
    if (*io_count >= max_entries) {
        return OW_UPDATE_ERR_SECURITY;
    }

    e = &entries[*io_count];
    memset(e, 0, sizeof(*e));
    if (strlen(src) >= sizeof(e->src_path) || strlen(dst) >= sizeof(e->dst_path)) {
        return OW_UPDATE_ERR_IO;
    }
    upd_copy_str(e->src_path, sizeof(e->src_path), src);
    upd_copy_str(e->dst_path, sizeof(e->dst_path), dst);
    if (snprintf(e->bak_path, sizeof(e->bak_path), "%s.old", dst) >= (int)sizeof(e->bak_path)) {
        return OW_UPDATE_ERR_IO;
    }
    e->is_exec = is_exec ? 1 : 0;
    (*io_count)++;
    return OW_UPDATE_OK;
}

static int upd_collect_swap_files(const char *payload_root, const char *install_dir,
                                  swap_entry *entries, size_t max_entries, size_t *out_count)
{
    size_t count = 0u;
    int found_main_bin = 0;
#if defined(_WIN32)
    const char *main_bin = "openoutwars.exe";
#else
    const char *main_bin = "openoutwars";
#endif

    *out_count = 0u;

#if defined(_WIN32)
    {
        char pat[OW_UPD_PATH_CAP];
        wchar_t wpat[OW_UPD_PATH_CAP];
        WIN32_FIND_DATAW ffd;
        HANDLE hfind;
        if (upd_join_path(payload_root, "*", pat, sizeof(pat)) != 0 ||
            upd_utf8_to_wide(pat, wpat, (int)OW_UPD_PATH_CAP) != 0) {
            return OW_UPDATE_ERR_IO;
        }
        hfind = FindFirstFileW(wpat, &ffd);
        if (hfind == INVALID_HANDLE_VALUE) return OW_UPDATE_ERR_ARCHIVE;
        do {
            char name[260];
            char src[OW_UPD_PATH_CAP];
            char dst[OW_UPD_PATH_CAP];
            int rc;
            if (wcscmp(ffd.cFileName, L".") == 0 || wcscmp(ffd.cFileName, L"..") == 0) continue;
            if ((ffd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0u) {
                continue;
            }
            if (upd_wide_to_utf8(ffd.cFileName, name, (int)sizeof(name)) != 0) continue;
            if (!asset_name_safe(name) || upd_ci_endswith(name, ".old")) continue;
            if (upd_join_path(payload_root, name, src, sizeof(src)) != 0 ||
                upd_join_path(install_dir, name, dst, sizeof(dst)) != 0) {
                FindClose(hfind);
                return OW_UPDATE_ERR_IO;
            }
            rc = upd_add_swap_entry(entries, &count, max_entries, src, dst, 0);
            if (rc != OW_UPDATE_OK) {
                FindClose(hfind);
                return rc;
            }
            if (upd_ci_eq(name, main_bin)) found_main_bin = 1;
        } while (FindNextFileW(hfind, &ffd) != 0);
        FindClose(hfind);
    }
#else
    {
        char dst_contents[OW_UPD_PATH_CAP];
        char dst_bundle_parent[OW_UPD_PATH_CAP];
        char payload_app_bin[OW_UPD_PATH_CAP];
        int is_app_bundle = upd_detect_macos_app_bundle(install_dir,
                                                        dst_contents, sizeof(dst_contents),
                                                        dst_bundle_parent, sizeof(dst_bundle_parent));
        int has_payload_app = (upd_join_path(payload_root, "OpenOutwars.app/Contents/MacOS/openoutwars",
                                             payload_app_bin, sizeof(payload_app_bin)) == 0 &&
                               upd_is_regular_file(payload_app_bin));

        /* Branch A: macOS `.app` bundle layout (`<parent>/OpenOutwars.app/Contents/MacOS`).
         * Keep `Contents/MacOS/` clean (executable only), update `Contents/Info.plist` and
         * `Contents/Resources/` at their bundle paths, and only update top-level sibling
         * CLI/doc files in `<parent>` if they ALREADY exist there (never pollute `/Applications`). */
        if (is_app_bundle && has_payload_app) {
            char dst_bin[OW_UPD_PATH_CAP];
            char src_plist[OW_UPD_PATH_CAP];
            char dst_plist[OW_UPD_PATH_CAP];
            char src_res_dir[OW_UPD_PATH_CAP];
            char dst_res_dir[OW_UPD_PATH_CAP];
            int rc;

            if (upd_is_symlink(dst_contents) || !upd_is_dir_nofollow(dst_contents)) {
                return OW_UPDATE_ERR_SECURITY;
            }
            if (upd_join_path(install_dir, "openoutwars", dst_bin, sizeof(dst_bin)) != 0) {
                return OW_UPDATE_ERR_IO;
            }
            rc = upd_add_swap_entry(entries, &count, max_entries, payload_app_bin, dst_bin, 1);
            if (rc != OW_UPDATE_OK) return rc;
            found_main_bin = 1;

            /* Contents/Info.plist */
            if (upd_join_path(payload_root, "OpenOutwars.app/Contents/Info.plist",
                              src_plist, sizeof(src_plist)) == 0 &&
                upd_is_regular_file(src_plist)) {
                if (upd_join_path(dst_contents, "Info.plist", dst_plist, sizeof(dst_plist)) != 0) {
                    return OW_UPDATE_ERR_IO;
                }
                rc = upd_add_swap_entry(entries, &count, max_entries, src_plist, dst_plist, 0);
                if (rc != OW_UPDATE_OK) return rc;
            }

            /* Contents/Resources/<files> */
            if (upd_join_path(payload_root, "OpenOutwars.app/Contents/Resources",
                              src_res_dir, sizeof(src_res_dir)) == 0 &&
                !upd_is_symlink(src_res_dir) && upd_is_dir_nofollow(src_res_dir)) {
                DIR *rd = opendir(src_res_dir);
                struct dirent *rent;
                if (rd != NULL) {
                    int dst_res_ready = 0;
                    if (upd_join_path(dst_contents, "Resources", dst_res_dir, sizeof(dst_res_dir)) != 0) {
                        closedir(rd);
                        return OW_UPDATE_ERR_IO;
                    }
                    while ((rent = readdir(rd)) != NULL) {
                        char rsrc[OW_UPD_PATH_CAP];
                        char rdst[OW_UPD_PATH_CAP];
                        struct stat rst;
                        if (strcmp(rent->d_name, ".") == 0 || strcmp(rent->d_name, "..") == 0) continue;
                        if (!asset_name_safe(rent->d_name) || upd_ci_endswith(rent->d_name, ".old")) continue;
                        if (upd_join_path(src_res_dir, rent->d_name, rsrc, sizeof(rsrc)) != 0) {
                            closedir(rd);
                            return OW_UPDATE_ERR_IO;
                        }
                        if (lstat(rsrc, &rst) != 0 || !S_ISREG(rst.st_mode)) continue;
                        if (!dst_res_ready) {
                            if (upd_is_symlink(dst_res_dir)) {
                                closedir(rd);
                                return OW_UPDATE_ERR_SECURITY;
                            }
                            if (!upd_is_dir_nofollow(dst_res_dir) && upd_mkdirs(dst_res_dir) != 0) {
                                closedir(rd);
                                return OW_UPDATE_ERR_IO;
                            }
                            dst_res_ready = 1;
                        }
                        if (upd_join_path(dst_res_dir, rent->d_name, rdst, sizeof(rdst)) != 0) {
                            closedir(rd);
                            return OW_UPDATE_ERR_IO;
                        }
                        rc = upd_add_swap_entry(entries, &count, max_entries, rsrc, rdst, 0);
                        if (rc != OW_UPDATE_OK) {
                            closedir(rd);
                            return rc;
                        }
                    }
                    closedir(rd);
                }
            }

            /* Top-level sibling files (openoutwars-mcp, owedit*, ow-lobby, docs) in
             * `<bundle_parent>` ONLY if `<bundle_parent>` is writable AND the sibling
             * file already exists there as a regular non-symlink file. */
            if (!upd_is_symlink(dst_bundle_parent) &&
                upd_is_dir_nofollow(dst_bundle_parent) &&
                access(dst_bundle_parent, W_OK) == 0) {
                DIR *sd = opendir(payload_root);
                struct dirent *sent;
                if (sd != NULL) {
                    while ((sent = readdir(sd)) != NULL) {
                        char ssrc[OW_UPD_PATH_CAP];
                        char sdst[OW_UPD_PATH_CAP];
                        struct stat sst;
                        int is_exec;
                        if (strcmp(sent->d_name, ".") == 0 || strcmp(sent->d_name, "..") == 0) continue;
                        if (strcmp(sent->d_name, main_bin) == 0) continue;
                        if (!asset_name_safe(sent->d_name) || upd_ci_endswith(sent->d_name, ".old")) continue;
                        if (upd_join_path(payload_root, sent->d_name, ssrc, sizeof(ssrc)) != 0) {
                            closedir(sd);
                            return OW_UPDATE_ERR_IO;
                        }
                        if (lstat(ssrc, &sst) != 0 || !S_ISREG(sst.st_mode)) continue;
                        if (upd_join_path(dst_bundle_parent, sent->d_name, sdst, sizeof(sdst)) != 0) {
                            closedir(sd);
                            return OW_UPDATE_ERR_IO;
                        }
                        if (!upd_is_regular_file(sdst)) continue; /* do not pollute parent dir */
                        is_exec = (upd_is_executable_name(sent->d_name) || ((sst.st_mode & 0111) != 0)) ? 1 : 0;
                        rc = upd_add_swap_entry(entries, &count, max_entries, ssrc, sdst, is_exec);
                        if (rc != OW_UPDATE_OK) {
                            closedir(sd);
                            return rc;
                        }
                    }
                    closedir(sd);
                }
            }

            *out_count = count;
            return OW_UPDATE_OK;
        }

        /* Branch B: Flat directory install (Linux tarball or standalone CLI binary). */
        if (has_payload_app) {
            char dst_bin[OW_UPD_PATH_CAP];
            int rc;
            if (upd_join_path(install_dir, main_bin, dst_bin, sizeof(dst_bin)) != 0) {
                return OW_UPDATE_ERR_IO;
            }
            rc = upd_add_swap_entry(entries, &count, max_entries, payload_app_bin, dst_bin, 1);
            if (rc != OW_UPDATE_OK) return rc;
            found_main_bin = 1;
        }

        {
            DIR *d = opendir(payload_root);
            struct dirent *ent;
            if (d == NULL) return OW_UPDATE_ERR_ARCHIVE;
            while ((ent = readdir(d)) != NULL) {
                char src[OW_UPD_PATH_CAP];
                char dst[OW_UPD_PATH_CAP];
                struct stat st;
                int is_exec;
                int rc;
                if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
                if (!asset_name_safe(ent->d_name) || upd_ci_endswith(ent->d_name, ".old")) continue;
                if (upd_join_path(payload_root, ent->d_name, src, sizeof(src)) != 0) {
                    closedir(d);
                    return OW_UPDATE_ERR_IO;
                }
                if (lstat(src, &st) != 0 || !S_ISREG(st.st_mode)) continue;
                if (upd_join_path(install_dir, ent->d_name, dst, sizeof(dst)) != 0) {
                    closedir(d);
                    return OW_UPDATE_ERR_IO;
                }
                is_exec = (upd_is_executable_name(ent->d_name) || ((st.st_mode & 0111) != 0)) ? 1 : 0;
                rc = upd_add_swap_entry(entries, &count, max_entries, src, dst, is_exec);
                if (rc != OW_UPDATE_OK) {
                    closedir(d);
                    return rc;
                }
                if (strcmp(ent->d_name, main_bin) == 0) found_main_bin = 1;
            }
            closedir(d);
        }
    }
#endif

    if (!found_main_bin || count == 0u) {
        return OW_UPDATE_ERR_ARCHIVE;
    }
    *out_count = count;
    return OW_UPDATE_OK;
}

static int upd_atomic_swap_with_rollback(swap_entry *entries, size_t count)
{
    size_t i;

    /* Pre-check: refuse to overwrite or back up symlinks. */
    for (i = 0u; i < count; i++) {
        if (upd_is_symlink(entries[i].dst_path) || upd_is_symlink(entries[i].bak_path)) {
            return OW_UPDATE_ERR_SECURITY;
        }
    }

    for (i = 0u; i < count; i++) {
        swap_entry *e = &entries[i];
#if !defined(_WIN32)
        if (chmod(e->src_path, e->is_exec ? (mode_t)0755 : (mode_t)0644) != 0) {
            goto rollback;
        }
#endif
        if (upd_is_regular_file(e->dst_path)) {
            if (upd_is_regular_file(e->bak_path)) {
                (void)upd_unlink_file(e->bak_path);
            }
            if (upd_rename_path(e->dst_path, e->bak_path) != 0) {
                goto rollback;
            }
            e->had_existing = 1;
        }

#if defined(OW_UPDATER_ENABLE_TEST_HOOKS) && OW_UPDATER_ENABLE_TEST_HOOKS
        if (g_test_fail_swap_index >= 0 && (int)i == g_test_fail_swap_index) {
            goto rollback;
        }
#endif
        if (upd_rename_path(e->src_path, e->dst_path) != 0) {
            goto rollback;
        }
        e->moved_new = 1;
    }

    return OW_UPDATE_OK;

rollback:
    while (i + 1u > 0u) {
        swap_entry *e = &entries[i];
        if (e->moved_new) {
            (void)upd_unlink_file(e->dst_path);
            e->moved_new = 0;
        }
        if (e->had_existing) {
            (void)upd_rename_path(e->bak_path, e->dst_path);
            e->had_existing = 0;
        }
        if (i == 0u) break;
        i--;
    }
    return OW_UPDATE_ERR_IO;
}

/* ---------------------------------------------------------------------------
 * 11. Synchronous Update Check & Verified Download/Install Flow
 * --------------------------------------------------------------------------- */

int ow_updater_check_sync(ow_update_channel channel,
                          ow_update_release_info *out_info,
                          char *out_err, size_t out_err_cap)
{
    const char *api_url = (channel == OW_UPDATE_CHANNEL_PRERELEASE)
                        ? OW_UPDATER_API_LIST_URL
                        : OW_UPDATER_API_LATEST_URL;
    uint8_t *body = NULL;
    size_t body_len = 0u;
    uint32_t http_status = 0u;
    ow_update_release_info info;
    ow_semver cur_ver;
    int rc;

    if (out_info != NULL) memset(out_info, 0, sizeof(*out_info));
    if (out_err != NULL && out_err_cap > 0u) out_err[0] = '\0';

    if (ow_updater_semver_parse(ow_updater_current_version(), &cur_ver) != OW_UPDATE_OK) {
        if (out_err != NULL) upd_copy_str(out_err, out_err_cap, "Invalid compiled client version.");
        return OW_UPDATE_ERR_INVALID;
    }

    rc = upd_https_fetch(api_url, 1,
                         OW_UPDATER_CHECK_CONNECT_MS, OW_UPDATER_CHECK_TIMEOUT_MS,
                         (uint64_t)OW_UPDATER_MAX_JSON_BYTES, 0u, NULL,
                         OW_UPD_STATE_CHECKING, NULL, NULL,
                         &body, &body_len, NULL, &http_status);
    if (rc == OW_UPDATE_ERR_HTTP && http_status == 404u && channel == OW_UPDATE_CHANNEL_STABLE) {
        /* /releases/latest answers 404 when every published release is a
         * pre-release: the stable channel has nothing to offer. */
        free(body);
        if (out_err != NULL) upd_copy_str(out_err, out_err_cap, "No stable release is published yet.");
        return OW_UPDATE_UP_TO_DATE;
    }
    if (rc != OW_UPDATE_OK) {
        if (out_err != NULL) {
            if (rc == OW_UPDATE_ERR_NET_DISABLED) {
                upd_copy_str(out_err, out_err_cap, "Update check unavailable (built with OW_ENABLE_NET=OFF).");
            } else if (rc == OW_UPDATE_ERR_UNSUPPORTED) {
                upd_copy_str(out_err, out_err_cap, "Use the Android or Web platform update dialog on this target.");
            } else if (rc == OW_UPDATE_ERR_HTTP && http_status == 404u) {
                upd_copy_str(out_err, out_err_cap, "No published GitHub releases found yet.");
            } else if (rc == OW_UPDATE_ERR_HTTP && (http_status == 403u || http_status == 429u)) {
                upd_copy_str(out_err, out_err_cap, "GitHub API rate limit exceeded; try again later.");
            } else if (rc == OW_UPDATE_ERR_TIMEOUT) {
                upd_copy_str(out_err, out_err_cap, "Timed out contacting api.github.com.");
            } else if (rc == OW_UPDATE_ERR_SECURITY) {
                upd_copy_str(out_err, out_err_cap, "Rejected unsafe URL, redirect, or TLS certificate.");
            } else {
                snprintf(out_err, out_err_cap, "Update check failed (%s, HTTP %u).",
                         ow_updater_status_name(rc), (unsigned)http_status);
            }
        }
        return rc;
    }

    rc = ow_updater_parse_release_json((const char *)body, body_len, channel,
                                       ow_updater_platform_id(), &info);
    free(body);
    if (rc != OW_UPDATE_OK) {
        if (out_err != NULL) {
            snprintf(out_err, out_err_cap, "Failed to parse GitHub release metadata (%s).",
                     ow_updater_status_name(rc));
        }
        return rc;
    }

    if (out_info != NULL) {
        *out_info = info;
    }

    if (ow_updater_semver_compare(&info.semver, &cur_ver) > 0) {
        return OW_UPDATE_AVAILABLE;
    }
    return OW_UPDATE_UP_TO_DATE;
}

/* Download SHA256SUMS.txt.minisig and check it against the release keys built
 * into this client (ow_release_sig.c). On failure, writes the reason to
 * out_res->message. */
static int upd_check_sums_signature(const ow_update_release_info *info,
                                    const uint8_t *sums, size_t sums_len,
                                    ow_update_progress_fn progress_cb, void *progress_ctx,
                                    ow_update_install_result *out_res)
{
    uint8_t *sig_buf = NULL;
    size_t sig_len = 0u;
    uint32_t http_status = 0u;
    char err[256];
    int rc;

    if (progress_cb != NULL) {
        if (progress_cb(OW_UPD_STATE_VERIFYING, 0u, info->signature_size,
                        "Checking the release signature...", progress_ctx) != 0) {
            return OW_UPDATE_ERR_CANCELLED;
        }
    }
    rc = upd_https_fetch(info->signature_url, 0,
                         OW_UPDATER_CHECK_CONNECT_MS, OW_UPDATER_CHECK_TIMEOUT_MS,
                         (uint64_t)OW_UPDATER_MAX_SIG_BYTES, info->signature_size, NULL,
                         OW_UPD_STATE_VERIFYING, progress_cb, progress_ctx,
                         &sig_buf, &sig_len, NULL, &http_status);
    if (rc != OW_UPDATE_OK) {
        snprintf(out_res->message, sizeof(out_res->message),
                 "Failed to download SHA256SUMS.txt.minisig (%s, HTTP %u).",
                 ow_updater_status_name(rc), (unsigned)http_status);
        return rc;
    }
    rc = ow_release_verify_signed_file(sums, sums_len, (const char *)sig_buf, sig_len,
                                       err, sizeof(err));
    free(sig_buf);
    if (rc != OW_SIG_OK) {
        snprintf(out_res->message, sizeof(out_res->message),
                 "Release signature check failed: %s Aborting update.", err);
        return OW_UPDATE_ERR_SIGNATURE;
    }
    return OW_UPDATE_OK;
}

int ow_updater_download_and_install_sync(const ow_update_release_info *info,
                                         ow_update_progress_fn progress_cb,
                                         void *progress_ctx,
                                         ow_update_install_result *out_res)
{
    char exe_path[OW_UPD_PATH_CAP];
    char install_dir[OW_UPD_PATH_CAP];
    char stage_root[OW_UPD_PATH_CAP];
    char archive_path[OW_UPD_PATH_CAP];
    char extract_dir[OW_UPD_PATH_CAP];
    char payload_root[OW_UPD_PATH_CAP];
    uint8_t *sums_buf = NULL;
    size_t sums_len = 0u;
    uint32_t http_status = 0u;
    int readonly_install = 0;
    int is_apk = 0;
    int is_zip = 0;
    int is_targz = 0;
    int keep_stage = 0;
    int rc;

    if (out_res != NULL) memset(out_res, 0, sizeof(*out_res));
    if (info == NULL || out_res == NULL) {
        return OW_UPDATE_ERR_INVALID;
    }

    if (!info->has_asset || info->asset_url[0] == '\0' || !asset_name_safe(info->asset_name)) {
        out_res->status = OW_UPDATE_ERR_NO_ASSET;
        snprintf(out_res->message, sizeof(out_res->message),
                 "No release bundle available for platform '%s'.", ow_updater_platform_id());
        return OW_UPDATE_ERR_NO_ASSET;
    }
    if (!info->has_checksums || info->checksums_url[0] == '\0') {
        out_res->status = OW_UPDATE_ERR_CHECKSUM_MISSING;
        upd_copy_str(out_res->message, sizeof(out_res->message),
                     "Release is missing mandatory SHA256SUMS.txt; aborting update.");
        return OW_UPDATE_ERR_CHECKSUM_MISSING;
    }
    if (ow_release_key_count() == 0u) {
        out_res->status = OW_UPDATE_ERR_SIGNATURE;
        snprintf(out_res->message, sizeof(out_res->message),
                 "This build trusts no release signing key, so it cannot install %s; "
                 "download it from the release page instead.", info->tag_name);
        return OW_UPDATE_ERR_SIGNATURE;
    }
    if (!info->has_signature || info->signature_url[0] == '\0') {
        out_res->status = OW_UPDATE_ERR_SIGNATURE;
        upd_copy_str(out_res->message, sizeof(out_res->message),
                     "Release is not signed (no SHA256SUMS.txt.minisig); aborting update.");
        return OW_UPDATE_ERR_SIGNATURE;
    }
    if (ow_updater_validate_url(info->asset_url) != OW_UPDATE_OK ||
        ow_updater_validate_url(info->checksums_url) != OW_UPDATE_OK ||
        ow_updater_validate_url(info->signature_url) != OW_UPDATE_OK) {
        out_res->status = OW_UPDATE_ERR_SECURITY;
        upd_copy_str(out_res->message, sizeof(out_res->message),
                     "Release download URL failed strict HTTPS GitHub allowlist.");
        return OW_UPDATE_ERR_SECURITY;
    }

    is_apk   = upd_ci_endswith(info->asset_name, ".apk");
    is_zip   = upd_ci_endswith(info->asset_name, ".zip");
    is_targz = upd_ci_endswith(info->asset_name, ".tar.gz");
    if (!is_apk && !is_zip && !is_targz) {
        out_res->status = OW_UPDATE_ERR_UNSUPPORTED;
        upd_copy_str(out_res->message, sizeof(out_res->message),
                     "Unsupported release package format.");
        return OW_UPDATE_ERR_UNSUPPORTED;
    }

    /* 1. Determine install directory & create unique private staging directory. */
    stage_root[0] = '\0';
    install_dir[0] = '\0';
    if (!is_apk) {
        if (upd_get_self_exe_path(exe_path, sizeof(exe_path)) == OW_UPDATE_OK &&
            upd_dirname(exe_path, install_dir, sizeof(install_dir)) == 0) {
            upd_copy_str(out_res->install_dir, sizeof(out_res->install_dir), install_dir);
#if defined(OW_UPDATER_ENABLE_TEST_HOOKS) && OW_UPDATER_ENABLE_TEST_HOOKS
            if (g_test_force_readonly) {
                readonly_install = 1;
            } else
#endif
            {
                rc = upd_create_private_temp_dir(install_dir, stage_root, sizeof(stage_root));
                if (rc == OW_UPDATE_ERR_READONLY_DIR || rc == OW_UPDATE_ERR_IO) {
                    readonly_install = 1;
                } else if (rc != OW_UPDATE_OK) {
                    out_res->status = rc;
                    upd_copy_str(out_res->message, sizeof(out_res->message),
                                 "Failed to create private temporary staging directory.");
                    return rc;
                }
            }
        } else {
            readonly_install = 1;
        }
    }

    if (is_apk || readonly_install) {
        char cache_dir[OW_UPD_PATH_CAP];
        rc = upd_default_cache_updates_dir(info->tag_name, cache_dir, sizeof(cache_dir));
        if (rc != OW_UPDATE_OK || upd_mkdirs(cache_dir) != 0) {
            out_res->status = OW_UPDATE_ERR_IO;
            upd_copy_str(out_res->message, sizeof(out_res->message),
                         "Failed to prepare user cache directory for update staging.");
            return OW_UPDATE_ERR_IO;
        }
        rc = upd_create_private_temp_dir(cache_dir, stage_root, sizeof(stage_root));
        if (rc != OW_UPDATE_OK) {
            out_res->status = rc;
            upd_copy_str(out_res->message, sizeof(out_res->message),
                         "Failed to create private cache staging directory.");
            return rc;
        }
    }

    /* 2. Download SHA256SUMS.txt via allowlisted HTTPS and parse expected hash FIRST. */
    if (progress_cb != NULL) {
        if (progress_cb(OW_UPD_STATE_VERIFYING, 0u, info->checksums_size,
                        "Downloading SHA256SUMS.txt...", progress_ctx) != 0) {
            rc = OW_UPDATE_ERR_CANCELLED;
            goto fail;
        }
    }
    rc = upd_https_fetch(info->checksums_url, 0,
                         OW_UPDATER_CHECK_CONNECT_MS, OW_UPDATER_CHECK_TIMEOUT_MS,
                         (uint64_t)OW_UPDATER_MAX_SUMS_BYTES, info->checksums_size, NULL,
                         OW_UPD_STATE_VERIFYING, progress_cb, progress_ctx,
                         &sums_buf, &sums_len, NULL, &http_status);
    if (rc != OW_UPDATE_OK) {
        snprintf(out_res->message, sizeof(out_res->message),
                 "Failed to download SHA256SUMS.txt (%s, HTTP %u).",
                 ow_updater_status_name(rc), (unsigned)http_status);
        goto fail;
    }

    /* 2b. SHA256SUMS.txt must carry a signature from a release key built into this client. */
    rc = upd_check_sums_signature(info, sums_buf, sums_len, progress_cb, progress_ctx, out_res);
    if (rc != OW_UPDATE_OK) {
        goto fail;
    }

    rc = ow_updater_parse_sha256sums((const char *)sums_buf, sums_len,
                                     info->asset_name, out_res->expected_sha256);
    free(sums_buf);
    sums_buf = NULL;
    if (rc != OW_UPDATE_OK) {
        snprintf(out_res->message, sizeof(out_res->message),
                 "SHA256SUMS.txt does not contain a valid checksum for '%s'.",
                 info->asset_name);
        goto fail;
    }

    /* 3. Stream platform archive directly into private staging dir while hashing SHA-256. */
    if (upd_join_path(stage_root, info->asset_name, archive_path, sizeof(archive_path)) != 0) {
        rc = OW_UPDATE_ERR_IO;
        upd_copy_str(out_res->message, sizeof(out_res->message), "Staging archive path too long.");
        goto fail;
    }

    rc = upd_https_fetch(info->asset_url, 0,
                         OW_UPDATER_DL_CONNECT_MS, OW_UPDATER_DL_TIMEOUT_MS,
                         OW_UPDATER_MAX_ARCHIVE_BYTES, info->asset_size, archive_path,
                         OW_UPD_STATE_DOWNLOADING, progress_cb, progress_ctx,
                         NULL, NULL, out_res->actual_sha256, &http_status);
    if (rc != OW_UPDATE_OK) {
        snprintf(out_res->message, sizeof(out_res->message),
                 "Failed to download %s (%s, HTTP %u).",
                 info->asset_name, ow_updater_status_name(rc), (unsigned)http_status);
        goto fail;
    }

    /* 4. Mandatory bit-for-bit constant-time SHA-256 verification before touching ANYTHING! */
    if (progress_cb != NULL) {
        if (progress_cb(OW_UPD_STATE_VERIFYING, info->asset_size, info->asset_size,
                        "Verifying SHA-256 checksum...", progress_ctx) != 0) {
            rc = OW_UPDATE_ERR_CANCELLED;
            goto fail;
        }
    }
    if (!upd_ct_eq_64(out_res->expected_sha256, out_res->actual_sha256)) {
        rc = OW_UPDATE_ERR_CHECKSUM_MISMATCH;
        snprintf(out_res->message, sizeof(out_res->message),
                 "SHA-256 mismatch for %s! Expected %.16s..., got %.16s... — deleted staged download.",
                 info->asset_name, out_res->expected_sha256, out_res->actual_sha256);
        goto fail;
    }

    /* Android APK path: verified APK is staged cleanly for package installer intent handoff. */
    if (is_apk) {
        upd_copy_str(out_res->archive_path, sizeof(out_res->archive_path), archive_path);
        upd_copy_str(out_res->staged_dir, sizeof(out_res->staged_dir), stage_root);
        out_res->android_apk_ready = 1;
        out_res->status = OW_UPDATE_OK;
        snprintf(out_res->message, sizeof(out_res->message),
                 "Verified APK %s (SHA-256 OK). Ready for Android package installer.",
                 info->asset_name);
        keep_stage = 1;
        return OW_UPDATE_OK;
    }

    /* 5. Safe bounded extraction into private staging subdirectory. */
    if (progress_cb != NULL) {
        if (progress_cb(OW_UPD_STATE_INSTALLING, 0u, 0u,
                        "Extracting verified update archive...", progress_ctx) != 0) {
            rc = OW_UPDATE_ERR_CANCELLED;
            goto fail;
        }
    }
    if (upd_join_path(stage_root, "extracted", extract_dir, sizeof(extract_dir)) != 0) {
        rc = OW_UPDATE_ERR_IO;
        upd_copy_str(out_res->message, sizeof(out_res->message), "Staging extraction path too long.");
        goto fail;
    }

    {
        uint32_t ext_files = 0u;
        uint64_t ext_bytes = 0u;
        if (is_zip) {
            rc = ow_updater_extract_zip_file(archive_path, extract_dir, &ext_files, &ext_bytes);
        } else {
            rc = ow_updater_extract_targz_file(archive_path, extract_dir, &ext_files, &ext_bytes);
        }
        if (rc != OW_UPDATE_OK) {
            snprintf(out_res->message, sizeof(out_res->message),
                     "Archive extraction rejected/failed (%s).", ow_updater_status_name(rc));
            goto fail;
        }
    }

    upd_find_payload_root(extract_dir, payload_root, sizeof(payload_root));

    /* 6. Read-only install directory: preserve verified archive + extracted files in user cache. */
    if (readonly_install) {
        upd_copy_str(out_res->archive_path, sizeof(out_res->archive_path), archive_path);
        upd_copy_str(out_res->staged_dir, sizeof(out_res->staged_dir), payload_root);
        out_res->manual_copy_required = 1;
        out_res->status = OW_UPDATE_ERR_READONLY_DIR;
        snprintf(out_res->message, sizeof(out_res->message),
                 "Install directory '%.120s' is read-only. Verified update staged at '%.160s'; copy files into '%.120s' manually.",
                 install_dir[0] ? install_dir : "(unknown)",
                 payload_root,
                 install_dir[0] ? install_dir : "your install directory");
        keep_stage = 1;
        return OW_UPDATE_ERR_READONLY_DIR;
    }

    /* 7. Atomic binary swap with rollback on any error. */
    {
        swap_entry *entries = (swap_entry *)calloc(OW_UPD_SWAP_MAX_FILES, sizeof(swap_entry));
        size_t entry_count = 0u;
        if (entries == NULL) {
            rc = OW_UPDATE_ERR_IO;
            upd_copy_str(out_res->message, sizeof(out_res->message), "Out of memory during install.");
            goto fail;
        }
        rc = upd_collect_swap_files(payload_root, install_dir, entries,
                                    OW_UPD_SWAP_MAX_FILES, &entry_count);
        if (rc != OW_UPDATE_OK) {
            free(entries);
            snprintf(out_res->message, sizeof(out_res->message),
                     "Verified update bundle missing expected executable (%s).",
                     ow_updater_status_name(rc));
            goto fail;
        }
        rc = upd_atomic_swap_with_rollback(entries, entry_count);
        free(entries);
        if (rc != OW_UPDATE_OK) {
            snprintf(out_res->message, sizeof(out_res->message),
                     "Atomic binary swap failed (%s); rolled back cleanly to previous version.",
                     ow_updater_status_name(rc));
            goto fail;
        }
    }

    /* Success: clean up temporary staging directory; `.old` backups cleaned on next launch. */
    upd_rm_tree_nofollow(stage_root, 0);
    out_res->installed_in_place = 1;
    out_res->status = OW_UPDATE_OK;
    snprintf(out_res->message, sizeof(out_res->message),
             "Restart OpenOutwars to run %s (SHA-256 verified).", info->tag_name);
    return OW_UPDATE_OK;

fail:
    free(sums_buf);
    if (!keep_stage && stage_root[0] != '\0') {
        upd_rm_tree_nofollow(stage_root, 0);
    }
    out_res->status = rc;
    if (out_res->message[0] == '\0') {
        snprintf(out_res->message, sizeof(out_res->message),
                 "Update failed (%s).", ow_updater_status_name(rc));
    }
    return rc;
}

/* ---------------------------------------------------------------------------
 * 12. Compact JSON Status Evaluator (WASM / Android Bridge)
 * --------------------------------------------------------------------------- */

static void upd_json_escape(const char *src, char *dst, size_t cap)
{
    size_t o = 0u;
    if (dst == NULL || cap == 0u) return;
    if (src == NULL) { dst[0] = '\0'; return; }
    while (*src != '\0' && o + 2u < cap) {
        unsigned char c = (unsigned char)*src++;
        if (c == '"' || c == '\\') {
            dst[o++] = '\\';
            dst[o++] = (char)c;
        } else if (c >= 0x20u && c < 0x7Fu) {
            dst[o++] = (char)c;
        }
    }
    dst[o] = '\0';
}

int ow_updater_evaluate_json_summary(const char *release_json, size_t release_json_len,
                                     ow_update_channel channel,
                                     const char *platform_id,
                                     char *out_buf, size_t out_cap)
{
    ow_update_release_info info;
    ow_semver cur_ver;
    int rc;
    int avail = 0;
    char esc_cur[96], esc_tag[96], esc_ver[96], esc_html[640];
    char esc_aname[160], esc_aurl[1200], esc_curl[1200], esc_surl[1200];
    int n;

    if (out_buf == NULL || out_cap < 64u) return -1;
    out_buf[0] = '\0';

    if (ow_updater_semver_parse(ow_updater_current_version(), &cur_ver) != OW_UPDATE_OK) {
        return -1;
    }

    rc = ow_updater_parse_release_json(release_json, release_json_len, channel, platform_id, &info);
    if (rc != OW_UPDATE_OK) {
        n = snprintf(out_buf, out_cap,
                     "{\"ok\":false,\"available\":false,\"error\":\"%s\"}",
                     ow_updater_status_name(rc));
        return (n < 0 || (size_t)n >= out_cap) ? -1 : n;
    }

    avail = (ow_updater_semver_compare(&info.semver, &cur_ver) > 0) ? 1 : 0;
    upd_json_escape(ow_updater_current_version(), esc_cur, sizeof(esc_cur));
    upd_json_escape(info.tag_name, esc_tag, sizeof(esc_tag));
    upd_json_escape(info.version, esc_ver, sizeof(esc_ver));
    upd_json_escape(info.html_url, esc_html, sizeof(esc_html));
    upd_json_escape(info.asset_name, esc_aname, sizeof(esc_aname));
    upd_json_escape(info.asset_url, esc_aurl, sizeof(esc_aurl));
    upd_json_escape(info.checksums_url, esc_curl, sizeof(esc_curl));
    upd_json_escape(info.signature_url, esc_surl, sizeof(esc_surl));

    n = snprintf(out_buf, out_cap,
                 "{\"ok\":true,\"available\":%s,\"current\":\"%s\",\"latest\":\"%s\","
                 "\"tag\":\"%s\",\"prerelease\":%s,\"html_url\":\"%s\","
                 "\"has_asset\":%s,\"asset_name\":\"%s\",\"asset_url\":\"%s\","
                 "\"asset_size\":%" PRIu64 ",\"has_checksums\":%s,\"checksums_url\":\"%s\","
                 "\"has_signature\":%s,\"signature_url\":\"%s\",\"installable\":%s}",
                 avail ? "true" : "false",
                 esc_cur, esc_ver, esc_tag,
                 info.prerelease ? "true" : "false",
                 esc_html,
                 info.has_asset ? "true" : "false",
                 esc_aname, esc_aurl,
                 info.asset_size,
                 info.has_checksums ? "true" : "false",
                 esc_curl,
                 info.has_signature ? "true" : "false",
                 esc_surl,
                 (ow_updater_can_install() && info.has_asset && info.has_checksums &&
                  info.has_signature) ? "true" : "false");
    return (n < 0 || (size_t)n >= out_cap) ? -1 : n;
}

/* ---------------------------------------------------------------------------
 * 13. Non-Blocking Background Updater Controller (Zero Dangling Threads/Leaks)
 * --------------------------------------------------------------------------- */

typedef enum upd_job_kind {
    UPD_JOB_NONE    = 0,
    UPD_JOB_CHECK   = 1,
    UPD_JOB_INSTALL = 2
} upd_job_kind;

struct ow_updater {
#if defined(_WIN32)
    CRITICAL_SECTION lock;
    HANDLE           thread;
#elif !defined(__EMSCRIPTEN__)
    pthread_mutex_t  lock;
    pthread_t        thread;
#endif
    int              has_thread;
    int              worker_active;
    int              cancel_requested;
    int              enabled;
    upd_job_kind     job_kind;

    ow_update_snapshot snap;
};

static void upd_lock(ow_updater *u)
{
#if defined(_WIN32)
    EnterCriticalSection(&u->lock);
#elif !defined(__EMSCRIPTEN__)
    pthread_mutex_lock(&u->lock);
#else
    (void)u;
#endif
}

static void upd_unlock(ow_updater *u)
{
#if defined(_WIN32)
    LeaveCriticalSection(&u->lock);
#elif !defined(__EMSCRIPTEN__)
    pthread_mutex_unlock(&u->lock);
#else
    (void)u;
#endif
}

static void upd_join_thread_if_any(ow_updater *u)
{
#if defined(_WIN32)
    HANDLE h = NULL;
    upd_lock(u);
    if (u->has_thread) {
        h = u->thread;
        u->thread = NULL;
        u->has_thread = 0;
    }
    upd_unlock(u);
    if (h != NULL) {
        (void)WaitForSingleObject(h, INFINITE);
        CloseHandle(h);
    }
#elif !defined(__EMSCRIPTEN__)
    pthread_t th;
    int do_join = 0;
    upd_lock(u);
    if (u->has_thread) {
        th = u->thread;
        u->has_thread = 0;
        do_join = 1;
    }
    upd_unlock(u);
    if (do_join) {
        (void)pthread_join(th, NULL);
    }
#else
    (void)u;
#endif
}

#if !defined(__EMSCRIPTEN__)

static int upd_bg_progress_cb(ow_update_ui_state phase, uint64_t done_bytes,
                              uint64_t total_bytes, const char *detail, void *ctx)
{
    ow_updater *u = (ow_updater *)ctx;
    int cancelled;
    upd_lock(u);
    cancelled = u->cancel_requested;
    if (!cancelled) {
        u->snap.state          = phase;
        u->snap.progress_done  = done_bytes;
        u->snap.progress_total = total_bytes;
        if (detail != NULL && detail[0] != '\0') {
            upd_copy_str(u->snap.status_text, sizeof(u->snap.status_text), detail);
        } else if (phase == OW_UPD_STATE_DOWNLOADING) {
            if (total_bytes > 0u) {
                unsigned pct = (unsigned)((done_bytes * 100ULL) / total_bytes);
                if (pct > 100u) pct = 100u;
                snprintf(u->snap.status_text, sizeof(u->snap.status_text),
                         "Downloading %s: %u%% (%" PRIu64 "/%" PRIu64 " KB)",
                         u->snap.release.tag_name, pct,
                         (uint64_t)(done_bytes / UINT64_C(1024)),
                         (uint64_t)(total_bytes / UINT64_C(1024)));
            } else {
                snprintf(u->snap.status_text, sizeof(u->snap.status_text),
                         "Downloading %s: %" PRIu64 " KB...",
                         u->snap.release.tag_name,
                         (uint64_t)(done_bytes / UINT64_C(1024)));
            }
        }
    }
    upd_unlock(u);
    return cancelled ? 1 : 0;
}

static void upd_worker_body(ow_updater *u)
{
    upd_job_kind kind;
    ow_update_channel ch;
    ow_update_release_info rel_copy;

    upd_lock(u);
    kind     = u->job_kind;
    ch       = u->snap.channel;
    rel_copy = u->snap.release;
    upd_unlock(u);

    if (kind == UPD_JOB_CHECK) {
        ow_update_release_info info;
        char err[256];
        int rc = ow_updater_check_sync(ch, &info, err, sizeof(err));

        upd_lock(u);
        u->snap.last_status = rc;
        if (u->cancel_requested) {
            u->snap.state = OW_UPD_STATE_IDLE;
        } else if (rc == OW_UPDATE_AVAILABLE) {
            u->snap.has_release = 1;
            u->snap.release     = info;
            u->snap.state       = OW_UPD_STATE_AVAILABLE;
            snprintf(u->snap.status_text, sizeof(u->snap.status_text),
                     "Update available: %s -> %s",
                     ow_updater_current_version(), info.tag_name);
        } else if (rc == OW_UPDATE_UP_TO_DATE) {
            u->snap.has_release = 1;
            u->snap.release     = info;
            u->snap.state       = OW_UPD_STATE_UP_TO_DATE;
            snprintf(u->snap.status_text, sizeof(u->snap.status_text),
                     "OpenOutwars %s is up to date.", ow_updater_current_version());
        } else {
            u->snap.state = OW_UPD_STATE_ERROR;
            upd_copy_str(u->snap.status_text, sizeof(u->snap.status_text),
                         err[0] ? err : ow_updater_status_name(rc));
        }
        u->worker_active = 0;
        upd_unlock(u);
    } else if (kind == UPD_JOB_INSTALL) {
        ow_update_install_result res;
        int rc = ow_updater_download_and_install_sync(&rel_copy, upd_bg_progress_cb, u, &res);

        upd_lock(u);
        u->snap.last_status    = rc;
        u->snap.install_result = res;
        if (rc == OW_UPDATE_OK && res.installed_in_place) {
            u->snap.state = OW_UPD_STATE_INSTALLED_RESTART;
            snprintf(u->snap.status_text, sizeof(u->snap.status_text),
                     "Restart OpenOutwars to run %s", rel_copy.tag_name);
        } else if (rc == OW_UPDATE_ERR_READONLY_DIR || res.manual_copy_required) {
            u->snap.state = OW_UPD_STATE_MANUAL_REQUIRED;
            upd_copy_str(u->snap.status_text, sizeof(u->snap.status_text), res.message);
        } else if (rc == OW_UPDATE_OK && res.android_apk_ready) {
            u->snap.state = OW_UPD_STATE_INSTALLED_RESTART;
            upd_copy_str(u->snap.status_text, sizeof(u->snap.status_text), res.message);
        } else if (rc == OW_UPDATE_ERR_CANCELLED) {
            u->snap.state = OW_UPD_STATE_AVAILABLE;
            upd_copy_str(u->snap.status_text, sizeof(u->snap.status_text), "Update cancelled.");
        } else {
            u->snap.state = OW_UPD_STATE_ERROR;
            upd_copy_str(u->snap.status_text, sizeof(u->snap.status_text), res.message);
        }
        u->worker_active = 0;
        upd_unlock(u);
    } else {
        upd_lock(u);
        u->worker_active = 0;
        upd_unlock(u);
    }
}

#if defined(_WIN32)
static DWORD WINAPI upd_win_thread_entry(LPVOID param)
{
    upd_worker_body((ow_updater *)param);
    return 0u;
}
#else
static void *upd_posix_thread_entry(void *param)
{
    upd_worker_body((ow_updater *)param);
    return NULL;
}
#endif

static int upd_spawn_job(ow_updater *u, upd_job_kind kind, ow_update_ui_state init_state,
                         const char *init_text)
{
    upd_lock(u);
    if (u->worker_active) {
        upd_unlock(u);
        return OW_UPDATE_ERR_INVALID;
    }
    upd_unlock(u);

    /* Reap any previously finished worker thread cleanly before spawning a new one. */
    upd_join_thread_if_any(u);

    upd_lock(u);
    if (u->worker_active) {
        upd_unlock(u);
        return OW_UPDATE_ERR_INVALID;
    }
    u->cancel_requested    = 0;
    u->worker_active       = 1;
    u->job_kind            = kind;
    u->snap.state          = init_state;
    u->snap.progress_done  = 0u;
    u->snap.progress_total = 0u;
    upd_copy_str(u->snap.status_text, sizeof(u->snap.status_text), init_text);

#if defined(_WIN32)
    u->thread = CreateThread(NULL, 0u, upd_win_thread_entry, u, 0u, NULL);
    if (u->thread == NULL) {
        u->worker_active = 0;
        u->snap.state = OW_UPD_STATE_ERROR;
        upd_copy_str(u->snap.status_text, sizeof(u->snap.status_text), "Failed to spawn updater thread.");
        upd_unlock(u);
        return OW_UPDATE_ERR_IO;
    }
    u->has_thread = 1;
#else
    if (pthread_create(&u->thread, NULL, upd_posix_thread_entry, u) != 0) {
        u->worker_active = 0;
        u->snap.state = OW_UPD_STATE_ERROR;
        upd_copy_str(u->snap.status_text, sizeof(u->snap.status_text), "Failed to spawn updater thread.");
        upd_unlock(u);
        return OW_UPDATE_ERR_IO;
    }
    u->has_thread = 1;
#endif
    upd_unlock(u);
    return OW_UPDATE_OK;
}
#endif /* !__EMSCRIPTEN__ */

int ow_updater_create(ow_update_channel channel, int auto_check_enabled,
                      ow_updater **out_updater)
{
    ow_updater *u;
    if (out_updater == NULL) return OW_UPDATE_ERR_INVALID;
    *out_updater = NULL;

    u = (ow_updater *)calloc(1u, sizeof(ow_updater));
    if (u == NULL) return OW_UPDATE_ERR_IO;

#if defined(_WIN32)
    InitializeCriticalSection(&u->lock);
#elif !defined(__EMSCRIPTEN__)
    if (pthread_mutex_init(&u->lock, NULL) != 0) {
        free(u);
        return OW_UPDATE_ERR_IO;
    }
#endif

    u->enabled      = auto_check_enabled ? 1 : 0;
    u->snap.channel = channel;
    u->snap.state   = u->enabled ? OW_UPD_STATE_IDLE : OW_UPD_STATE_DISABLED;
    *out_updater = u;
    return OW_UPDATE_OK;
}

void ow_updater_destroy(ow_updater *u)
{
    if (u == NULL) return;
    ow_updater_request_cancel(u);
    upd_join_thread_if_any(u);
#if defined(_WIN32)
    DeleteCriticalSection(&u->lock);
#elif !defined(__EMSCRIPTEN__)
    pthread_mutex_destroy(&u->lock);
#endif
    free(u);
}

int ow_updater_start_check(ow_updater *u)
{
    if (u == NULL) return OW_UPDATE_ERR_INVALID;
#if defined(__EMSCRIPTEN__)
    return OW_UPDATE_ERR_UNSUPPORTED;
#else
    return upd_spawn_job(u, UPD_JOB_CHECK, OW_UPD_STATE_CHECKING, "Checking GitHub Releases...");
#endif
}

int ow_updater_can_install(void)
{
#if defined(__EMSCRIPTEN__)
    return 0;
#else
    return (ow_release_key_count() > 0u) ? 1 : 0;
#endif
}

int ow_updater_start_install(ow_updater *u)
{
    if (u == NULL) return OW_UPDATE_ERR_INVALID;
#if defined(__EMSCRIPTEN__)
    return OW_UPDATE_ERR_UNSUPPORTED;
#else
    if (!ow_updater_can_install()) {
        /* No release key: report-only, nothing to download. */
        return OW_UPDATE_ERR_SIGNATURE;
    }
    {
        int can_install = 0;
        upd_lock(u);
        can_install = (!u->worker_active && u->snap.has_release &&
                       (u->snap.state == OW_UPD_STATE_AVAILABLE ||
                        u->snap.state == OW_UPD_STATE_ERROR));
        upd_unlock(u);
        if (!can_install) return OW_UPDATE_ERR_INVALID;
    }
    return upd_spawn_job(u, UPD_JOB_INSTALL, OW_UPD_STATE_DOWNLOADING, "Starting verified download...");
#endif
}

void ow_updater_dismiss(ow_updater *u)
{
    if (u == NULL) return;
    upd_lock(u);
    if (!u->worker_active) {
        u->snap.state = OW_UPD_STATE_DISMISSED;
    }
    upd_unlock(u);
}

void ow_updater_set_enabled(ow_updater *u, int enabled)
{
    if (u == NULL) return;
    upd_lock(u);
    u->enabled = enabled ? 1 : 0;
    if (!u->enabled) {
        u->cancel_requested = 1;
        if (!u->worker_active) {
            u->snap.state = OW_UPD_STATE_DISABLED;
            upd_copy_str(u->snap.status_text, sizeof(u->snap.status_text),
                         "Automatic update checks disabled.");
        }
    } else if (!u->worker_active && u->snap.state == OW_UPD_STATE_DISABLED) {
        u->snap.state = OW_UPD_STATE_IDLE;
    }
    upd_unlock(u);
}

int ow_updater_is_enabled(const ow_updater *u)
{
    int en;
    if (u == NULL) return 0;
    upd_lock((ow_updater *)u);
    en = u->enabled;
    upd_unlock((ow_updater *)u);
    return en;
}

void ow_updater_request_cancel(ow_updater *u)
{
    if (u == NULL) return;
    upd_lock(u);
    u->cancel_requested = 1;
    upd_unlock(u);
}

void ow_updater_get_snapshot(const ow_updater *u, ow_update_snapshot *out_snap)
{
    if (out_snap == NULL) return;
    memset(out_snap, 0, sizeof(*out_snap));
    if (u == NULL) return;
    upd_lock((ow_updater *)u);
    *out_snap = u->snap;
    upd_unlock((ow_updater *)u);
}

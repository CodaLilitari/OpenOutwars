#if !defined(_WIN32)
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#endif

/* OpenOutwars Phase 4: Client Auto-Updater Unit, Security & E2E Test Suite.
 *
 * Covers:
 *   1. SemVer 2.0.0 parsing & precedence comparison (30+ edge cases)
 *   2. URL/host allowlist & redirect SSRF defenses
 *   3. Platform asset matching (all release.yml targets)
 *   4. Strict depth-bounded GitHub Releases JSON parsing (stable, prerelease, spoofing, DoS)
 *   5. Mandatory SHA256SUMS.txt parsing & constant-time mismatch rejection
 *   6. Safe bounded TAR.GZ & ZIP extraction (traversal, symlinks, hardlinks, devices,
 *      backslashes, DOS reserved names, ADS colons, bombs, SUID stripping, bad CRC)
 *   7. End-to-end local mock update flows:
 *      - Happy-path TAR.GZ & ZIP install + executable bits + .old backup cleanup
 *      - Corrupt SHA-256 abort & staged file deletion
 *      - Missing SHA256SUMS.txt rejection
 *      - Mid-swap failure atomic rollback
 *      - Read-only install directory user-cache staging fallback
 *      - Android APK verified staging flow
 *      - Non-blocking background ow_updater thread lifecycle (check -> install -> destroy)
 *      - Persistent config.ini [updates] round-trip & OW_NO_UPDATE_CHECK env check
 *      - OW_ENABLE_NET=OFF stub behavior
 */

#include "renderer/ow_sha256.h"
#include "standalone/ow_release_sig.h"
#include "standalone/ow_updater.h"
#include "vfs/ow_asset_setup.h"

#include "../phase3/ow_test.h"

#include "monocypher.h"
#include "monocypher-ed25519.h"

static void t_restore_trusted_keys(void);   /* trust the test key again (defined below) */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  include <direct.h>
#  include <windows.h>
#else
#  include <dirent.h>
#  include <sys/stat.h>
#  include <unistd.h>
#endif

static void set_env_var(const char *k, const char *v)
{
#if defined(_WIN32)
    _putenv_s(k, v ? v : "");
#else
    if (v == NULL) unsetenv(k);
    else setenv(k, v, 1);
#endif
}

static void t_join(char *dst, size_t cap, const char *a, const char *b)
{
    size_t la = strlen(a);
    size_t lb = strlen(b);
    if (la + 1u + lb + 1u > cap) {
        if (cap > 0u) dst[0] = '\0';
        return;
    }
    memcpy(dst, a, la);
    dst[la] = '/';
    memcpy(dst + la + 1u, b, lb + 1u);
}

static void mk_dir_one(const char *p)
{
#if defined(_WIN32)
    (void)_mkdir(p);
#else
    (void)mkdir(p, 0755);
#endif
}

static void rm_tree_test(const char *path, int depth)
{
    if (path == NULL || path[0] == '\0' || depth > 16) return;
#if defined(_WIN32)
    {
        char pat[512];
        WIN32_FIND_DATAA ffd;
        HANDLE h;
        t_join(pat, sizeof(pat), path, "*");
        h = FindFirstFileA(pat, &ffd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                char child[512];
                if (strcmp(ffd.cFileName, ".") == 0 || strcmp(ffd.cFileName, "..") == 0) continue;
                t_join(child, sizeof(child), path, ffd.cFileName);
                if ((ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0u &&
                    (ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0u) {
                    rm_tree_test(child, depth + 1);
                } else {
                    (void)DeleteFileA(child);
                }
            } while (FindNextFileA(h, &ffd) != 0);
            FindClose(h);
        }
        (void)RemoveDirectoryA(path);
    }
#else
    {
        struct stat st;
        if (lstat(path, &st) != 0) return;
        if (S_ISDIR(st.st_mode) && !S_ISLNK(st.st_mode)) {
            DIR *d = opendir(path);
            struct dirent *ent;
            if (d != NULL) {
                while ((ent = readdir(d)) != NULL) {
                    char child[512];
                    if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
                    t_join(child, sizeof(child), path, ent->d_name);
                    rm_tree_test(child, depth + 1);
                }
                closedir(d);
            }
            (void)rmdir(path);
        } else {
            (void)unlink(path);
        }
    }
#endif
}

static void sleep_ms_short(unsigned ms)
{
#if defined(_WIN32)
    Sleep((DWORD)ms);
#else
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)((ms % 1000u) * 1000000u);
    (void)nanosleep(&ts, NULL);
#endif
}

static int file_exists_local(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (fp == NULL) return 0;
    fclose(fp);
    return 1;
}

static int write_file_bytes(const char *path, const void *data, size_t len)
{
    FILE *fp = fopen(path, "wb");
    if (fp == NULL) return -1;
    if (len > 0u && fwrite(data, 1u, len, fp) != len) {
        fclose(fp);
        return -1;
    }
    return (fclose(fp) == 0) ? 0 : -1;
}

static int read_file_str(const char *path, char *out, size_t cap)
{
    FILE *fp = fopen(path, "rb");
    size_t n;
    if (fp == NULL) return -1;
    n = fread(out, 1u, cap - 1u, fp);
    out[n] = '\0';
    fclose(fp);
    return (int)n;
}

/* ---------------------------------------------------------------------------
 * Minimal Synthetic CRC-32, GZIP, USTAR/PAX TAR, and ZIP Builders for Fixtures
 * --------------------------------------------------------------------------- */

static uint32_t t_crc32(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;
    int bit;
    for (i = 0u; i < len; i++) {
        crc ^= (uint32_t)data[i];
        for (bit = 0; bit < 8; bit++) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

static void wr_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
}

static void wr_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
    p[2] = (uint8_t)((v >> 16u) & 0xFFu);
    p[3] = (uint8_t)((v >> 24u) & 0xFFu);
}

typedef struct t_buf {
    uint8_t *data;
    size_t   len;
    size_t   cap;
} t_buf;

static void tb_free(t_buf *b)
{
    free(b->data);
    b->data = NULL;
    b->len = b->cap = 0u;
}

static void tb_append(t_buf *b, const void *src, size_t n)
{
    if (n == 0u) return;
    if (b->len + n > b->cap) {
        size_t ncap = (b->cap == 0u) ? 2048u : (b->cap * 2u);
        while (ncap < b->len + n) ncap *= 2u;
        b->data = (uint8_t *)realloc(b->data, ncap);
        b->cap  = ncap;
    }
    memcpy(b->data + b->len, src, n);
    b->len += n;
}

static void tb_append_zeros(t_buf *b, size_t n)
{
    uint8_t z[512];
    memset(z, 0, sizeof(z));
    while (n > 0u) {
        size_t chunk = (n > sizeof(z)) ? sizeof(z) : n;
        tb_append(b, z, chunk);
        n -= chunk;
    }
}

static void tar_add_entry(t_buf *tar, const char *name, uint8_t typeflag,
                          uint32_t mode, const void *payload, uint64_t declared_size,
                          size_t actual_len)
{
    uint8_t hdr[512];
    uint32_t sum = 0u;
    size_t i;

    memset(hdr, 0, sizeof(hdr));
    snprintf((char *)hdr, 100u, "%s", name);
    snprintf((char *)hdr + 100, 8u, "%07o", (unsigned)mode);
    snprintf((char *)hdr + 108, 8u, "%07o", 0u);
    snprintf((char *)hdr + 116, 8u, "%07o", 0u);
    snprintf((char *)hdr + 124, 12u, "%011llo", (unsigned long long)declared_size);
    snprintf((char *)hdr + 136, 12u, "%011o", 0u);
    memset(hdr + 148, ' ', 8u);
    hdr[156] = typeflag;
    memcpy(hdr + 257, "ustar", 6u);
    memcpy(hdr + 263, "00", 2u);

    for (i = 0u; i < 512u; i++) sum += (uint32_t)hdr[i];
    snprintf((char *)hdr + 148, 7u, "%06o", (unsigned)sum);
    hdr[155] = ' ';

    tb_append(tar, hdr, 512u);
    if (actual_len > 0u && payload != NULL) {
        size_t pad = (actual_len % 512u == 0u) ? 0u : (512u - (actual_len % 512u));
        tb_append(tar, payload, actual_len);
        if (pad > 0u) tb_append_zeros(tar, pad);
    }
}

static void tar_finish(t_buf *tar)
{
    tb_append_zeros(tar, 1024u);
}

/* Wrap raw TAR bytes in a valid RFC 1952 GZIP stream using stored DEFLATE blocks. */
static void gzip_wrap_stored(const uint8_t *plain, size_t len, t_buf *gz)
{
    static const uint8_t gz_hdr[10] = { 0x1Fu, 0x8Bu, 8u, 0u, 0u, 0u, 0u, 0u, 0u, 3u };
    size_t pos = 0u;
    uint8_t trailer[8];

    tb_append(gz, gz_hdr, sizeof(gz_hdr));
    if (len == 0u) {
        uint8_t empty_blk[5] = { 0x01u, 0x00u, 0x00u, 0xFFu, 0xFFu };
        tb_append(gz, empty_blk, sizeof(empty_blk));
    } else {
        while (pos < len) {
            size_t rem = len - pos;
            uint16_t chunk = (rem > 65535u) ? 65535u : (uint16_t)rem;
            int is_final = (pos + (size_t)chunk == len) ? 1 : 0;
            uint8_t bhdr[5];
            bhdr[0] = is_final ? 0x01u : 0x00u; /* BFINAL | BTYPE=00 (stored) */
            wr_le16(bhdr + 1u, chunk);
            wr_le16(bhdr + 3u, (uint16_t)(chunk ^ 0xFFFFu));
            tb_append(gz, bhdr, sizeof(bhdr));
            tb_append(gz, plain + pos, (size_t)chunk);
            pos += (size_t)chunk;
        }
    }
    wr_le32(trailer, t_crc32(plain, len));
    wr_le32(trailer + 4u, (uint32_t)(len & 0xFFFFFFFFu));
    tb_append(gz, trailer, sizeof(trailer));
}

typedef struct syn_zip_ent {
    const char    *name;
    const uint8_t *data;
    size_t         len;
    uint16_t       ver_made;
    uint32_t       ext_attr;
    uint32_t       override_uncomp;
} syn_zip_ent;

static void build_stored_zip(const syn_zip_ent *ents, size_t count, t_buf *out)
{
    uint32_t *offs = (uint32_t *)calloc(count ? count : 1u, sizeof(uint32_t));
    size_t i;
    uint32_t cd_off, cd_size;

    for (i = 0u; i < count; i++) {
        uint8_t lhdr[30];
        uint16_t nlen = (uint16_t)strlen(ents[i].name);
        uint32_t crc = t_crc32(ents[i].data, ents[i].len);
        uint32_t uncomp = ents[i].override_uncomp ? ents[i].override_uncomp : (uint32_t)ents[i].len;
        offs[i] = (uint32_t)out->len;
        memset(lhdr, 0, sizeof(lhdr));
        wr_le32(lhdr + 0u, 0x04034B50u);
        wr_le16(lhdr + 4u, 20u);
        wr_le32(lhdr + 14u, crc);
        wr_le32(lhdr + 18u, (uint32_t)ents[i].len);
        wr_le32(lhdr + 22u, uncomp);
        wr_le16(lhdr + 26u, nlen);
        tb_append(out, lhdr, sizeof(lhdr));
        tb_append(out, ents[i].name, nlen);
        if (ents[i].len > 0u) tb_append(out, ents[i].data, ents[i].len);
    }

    cd_off = (uint32_t)out->len;
    for (i = 0u; i < count; i++) {
        uint8_t chdr[46];
        uint16_t nlen = (uint16_t)strlen(ents[i].name);
        uint32_t crc = t_crc32(ents[i].data, ents[i].len);
        uint32_t uncomp = ents[i].override_uncomp ? ents[i].override_uncomp : (uint32_t)ents[i].len;
        memset(chdr, 0, sizeof(chdr));
        wr_le32(chdr + 0u, 0x02014B50u);
        wr_le16(chdr + 4u, ents[i].ver_made ? ents[i].ver_made : ((3u << 8u) | 20u));
        wr_le16(chdr + 6u, 20u);
        wr_le32(chdr + 16u, crc);
        wr_le32(chdr + 20u, (uint32_t)ents[i].len);
        wr_le32(chdr + 24u, uncomp);
        wr_le16(chdr + 28u, nlen);
        wr_le32(chdr + 38u, ents[i].ext_attr);
        wr_le32(chdr + 42u, offs[i]);
        tb_append(out, chdr, sizeof(chdr));
        tb_append(out, ents[i].name, nlen);
    }
    cd_size = (uint32_t)out->len - cd_off;

    {
        uint8_t eocd[22];
        memset(eocd, 0, sizeof(eocd));
        wr_le32(eocd + 0u, 0x06054B50u);
        wr_le16(eocd + 8u, (uint16_t)count);
        wr_le16(eocd + 10u, (uint16_t)count);
        wr_le32(eocd + 12u, cd_size);
        wr_le32(eocd + 16u, cd_off);
        tb_append(out, eocd, sizeof(eocd));
    }
    free(offs);
}

/* ---------------------------------------------------------------------------
 * Test 1: SemVer 2.0.0 Parsing & Precedence (30+ Edge Cases)
 * --------------------------------------------------------------------------- */

static void test_semver_parse_and_compare(void)
{
    ow_semver a, b;
    static const char *const k_invalid[] = {
        NULL, "", "v", "vv1.0.0", "1", "1.2", "1.2.3.4",
        "01.2.3", "1.02.3", "1.2.03", "-1.0.0", "1.-2.3",
        "1.2.3-", "1.2.3-rc.", "1.2.3-.rc", "1.2.3-rc..1",
        "1.2.3-01", "1.2.3-rc.01", "1.2.3+", "1.2.3+b..1",
        "1.2.3+b.", "4294967296.0.0", "0.4294967296.0", "0.0.4294967296",
        "1.2.3 ", " 1.2.3", "1.2.3-rc_1", "v1.2.3/evil"
    };
    size_t i;

    for (i = 0u; i < sizeof(k_invalid) / sizeof(k_invalid[0]); i++) {
        OW_ASSERT(ow_updater_semver_parse(k_invalid[i], &a) != OW_UPDATE_OK);
    }

    OW_ASSERT_EQ_INT(ow_updater_semver_parse("0.1.0", &a), OW_UPDATE_OK);
    OW_ASSERT_EQ_U32(a.major, 0u);
    OW_ASSERT_EQ_U32(a.minor, 1u);
    OW_ASSERT_EQ_U32(a.patch, 0u);
    OW_ASSERT_EQ_INT(a.has_prerelease, 0);

    OW_ASSERT_EQ_INT(ow_updater_semver_parse("v0.1.0", &b), OW_UPDATE_OK);
    OW_ASSERT_EQ_INT(ow_updater_semver_compare(&a, &b), 0);

    OW_ASSERT_EQ_INT(ow_updater_semver_parse("V0.1.1", &b), OW_UPDATE_OK);
    OW_ASSERT(ow_updater_semver_compare(&b, &a) > 0);
    OW_ASSERT(ow_updater_semver_compare(&a, &b) < 0);

    OW_ASSERT_EQ_INT(ow_updater_semver_parse("0.2.0", &a), OW_UPDATE_OK);
    OW_ASSERT_EQ_INT(ow_updater_semver_parse("0.2.0-rc.1", &b), OW_UPDATE_OK);
    OW_ASSERT(ow_updater_semver_compare(&a, &b) > 0);
    OW_ASSERT(ow_updater_semver_compare(&b, &a) < 0);

    /* Numeric prerelease ordering (rc.10 > rc.2) */
    OW_ASSERT_EQ_INT(ow_updater_semver_parse("0.2.0-rc.2", &a), OW_UPDATE_OK);
    OW_ASSERT_EQ_INT(ow_updater_semver_parse("0.2.0-rc.10", &b), OW_UPDATE_OK);
    OW_ASSERT(ow_updater_semver_compare(&b, &a) > 0);

    /* Numeric < alphanumeric; longer prerelease list > shorter */
    OW_ASSERT_EQ_INT(ow_updater_semver_parse("1.0.0-1", &a), OW_UPDATE_OK);
    OW_ASSERT_EQ_INT(ow_updater_semver_parse("1.0.0-alpha", &b), OW_UPDATE_OK);
    OW_ASSERT(ow_updater_semver_compare(&a, &b) < 0);

    OW_ASSERT_EQ_INT(ow_updater_semver_parse("1.0.0-alpha.1", &a), OW_UPDATE_OK);
    OW_ASSERT(ow_updater_semver_compare(&a, &b) > 0);

    /* Build metadata ignored in precedence */
    OW_ASSERT_EQ_INT(ow_updater_semver_parse("1.2.3+build.1", &a), OW_UPDATE_OK);
    OW_ASSERT_EQ_INT(ow_updater_semver_parse("1.2.3+build.999", &b), OW_UPDATE_OK);
    OW_ASSERT_EQ_INT(ow_updater_semver_compare(&a, &b), 0);

    /* Max u32 boundary */
    OW_ASSERT_EQ_INT(ow_updater_semver_parse("4294967295.0.0", &a), OW_UPDATE_OK);
    OW_ASSERT_EQ_U32(a.major, 4294967295u);

    /* User-Agent never uses Vespera */
    OW_ASSERT(strstr(ow_updater_user_agent(), "OpenOutwars/") == ow_updater_user_agent());
    OW_ASSERT(strstr(ow_updater_user_agent(), "Vespera") == NULL);

    printf("  PASS SemVer parsing & precedence (30+ cases)\n");
}

/* ---------------------------------------------------------------------------
 * Test 2: URL / Host Allowlist & SSRF / Redirect Defenses
 * --------------------------------------------------------------------------- */

typedef struct redir_mock_ctx {
    const char *hops[8];
    uint32_t    statuses[8];
    const char *final_body;
    size_t      call_count;
} redir_mock_ctx;

static int redir_mock_transport(const char *url, ow_updater_mock_response *out_resp, void *ctx)
{
    redir_mock_ctx *rc = (redir_mock_ctx *)ctx;
    size_t idx = rc->call_count++;
    (void)url;
    if (idx < 8u && rc->statuses[idx] != 0u) {
        out_resp->http_status = rc->statuses[idx];
        if (rc->hops[idx] != NULL) {
            snprintf(out_resp->location, sizeof(out_resp->location), "%s", rc->hops[idx]);
        }
        if (rc->statuses[idx] == 200u && rc->final_body != NULL) {
            out_resp->body     = (const uint8_t *)rc->final_body;
            out_resp->body_len = strlen(rc->final_body);
        }
        return 0;
    }
    out_resp->http_status = 500u;
    return 0;
}

static void test_url_allowlist_and_redirects(void)
{
    static const char *const k_allowed[] = {
        "https://api.github.com/repos/CodaLilitari/OpenOutwars/releases/latest",
        "https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/OpenOutwars-v0.2.0-linux-x64.tar.gz",
        "https://github.com:443/CodaLilitari/OpenOutwars/releases/tag/v0.2.0",
        "https://objects.githubusercontent.com/github-production-release-asset/1?X-Amz-Sig=abc",
        "https://release-assets.githubusercontent.com/path/asset.zip",
        "https://github-releases.githubusercontent.com/path/asset.tar.gz",
        "HTTPS://API.GITHUB.COM/repos/CodaLilitari/OpenOutwars/releases/latest"
    };
    static const char *const k_rejected[] = {
        NULL,
        "",
        "http://api.github.com/repos/CodaLilitari/OpenOutwars/releases/latest",
        "http://github.com/CodaLilitari/OpenOutwars",
        "file:///etc/passwd",
        "ftp://github.com/x",
        "https://127.0.0.1/releases/latest",
        "https://localhost/releases/latest",
        "https://[::1]/releases/latest",
        "https://169.254.169.254/latest/meta-data",
        "https://github.com.evil.com/OpenOutwars.tar.gz",
        "https://evilgithub.com/OpenOutwars.tar.gz",
        "https://api.github.com./repos/x",
        "https://github.com@evil.com/x",
        "https://user:pass@github.com/x",
        "https://github.com%40evil.com/x",
        "https://evil.com\\@github.com/x",
        "https://github.com/x\\y",
        "https://github.com:8443/x",
        "https://github.com:80/x",
        "https://raw.githubusercontent.com/CodaLilitari/OpenOutwars/main/README.md",
        "https://github.com/x\r\nEvil: 1",
        "https://github.com/x#fragment",
        "https://github.com"
    };
    size_t i;

    for (i = 0u; i < sizeof(k_allowed) / sizeof(k_allowed[0]); i++) {
        OW_ASSERT_EQ_INT(ow_updater_validate_url(k_allowed[i]), OW_UPDATE_OK);
    }
    for (i = 0u; i < sizeof(k_rejected) / sizeof(k_rejected[0]); i++) {
        OW_ASSERT_EQ_INT(ow_updater_validate_url(k_rejected[i]), OW_UPDATE_ERR_SECURITY);
    }

    /* Redirect SSRF tests via compile-time mock transport */
    {
        static const char *k_rel_json =
            "{\"tag_name\":\"v0.2.0\",\"name\":\"v0.2.0\",\"draft\":false,\"prerelease\":false,"
            "\"html_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/tag/v0.2.0\","
            "\"assets\":[]}";
        static const char *const k_evil_redirs[] = {
            "http://objects.githubusercontent.com/downgrade.json",
            "https://127.0.0.1/ssrf",
            "https://github.com.evil.com/spoof",
            "https://github.com@evil.com/userinfo",
            "//evil.com/proto-relative"
        };
        ow_update_release_info info;
        char err[128];

        ow_updater_test_reset();
        ow_updater_test_set_current_version("0.1.0");
        ow_updater_test_set_platform("linux-x64");

        /* Valid 2-hop redirect across allowlisted hosts -> succeeds */
        {
            redir_mock_ctx mc;
            memset(&mc, 0, sizeof(mc));
            mc.statuses[0] = 302u; mc.hops[0] = "https://github.com/redirect-1";
            mc.statuses[1] = 301u; mc.hops[1] = "https://objects.githubusercontent.com/final.json";
            mc.statuses[2] = 200u; mc.final_body = k_rel_json;
            ow_updater_test_set_transport(redir_mock_transport, &mc);
            OW_ASSERT_EQ_INT(ow_updater_check_sync(OW_UPDATE_CHANNEL_STABLE, &info, err, sizeof(err)),
                             OW_UPDATE_AVAILABLE);
            OW_ASSERT_EQ_U32((uint32_t)mc.call_count, 3u);
        }

        /* Every malicious redirect hop -> rejected with OW_UPDATE_ERR_SECURITY */
        for (i = 0u; i < sizeof(k_evil_redirs) / sizeof(k_evil_redirs[0]); i++) {
            redir_mock_ctx mc;
            memset(&mc, 0, sizeof(mc));
            mc.statuses[0] = 302u; mc.hops[0] = k_evil_redirs[i];
            mc.statuses[1] = 200u; mc.final_body = k_rel_json;
            ow_updater_test_set_transport(redir_mock_transport, &mc);
            OW_ASSERT_EQ_INT(ow_updater_check_sync(OW_UPDATE_CHANNEL_STABLE, &info, err, sizeof(err)),
                             OW_UPDATE_ERR_SECURITY);
            OW_ASSERT_EQ_U32((uint32_t)mc.call_count, 1u); /* blocked BEFORE touching evil host! */
        }

        /* > 5 redirect hops -> rejected with OW_UPDATE_ERR_SECURITY */
        {
            redir_mock_ctx mc;
            size_t h;
            memset(&mc, 0, sizeof(mc));
            for (h = 0u; h < 6u; h++) {
                mc.statuses[h] = 302u;
                mc.hops[h] = "https://api.github.com/loop";
            }
            mc.statuses[6] = 200u;
            mc.final_body = k_rel_json;
            ow_updater_test_set_transport(redir_mock_transport, &mc);
            OW_ASSERT_EQ_INT(ow_updater_check_sync(OW_UPDATE_CHANNEL_STABLE, &info, err, sizeof(err)),
                             OW_UPDATE_ERR_SECURITY);
        }
        ow_updater_test_reset();
    }

    printf("  PASS URL allowlist & redirect SSRF defenses\n");
}

/* ---------------------------------------------------------------------------
 * Test 3: Platform Asset Matching & GitHub Releases JSON Parsing
 * --------------------------------------------------------------------------- */

static void test_json_and_asset_matching(void)
{
    ow_update_release_info info;

    /* Exact platform asset matching (both OpenOutwars- and openoutwars-) */
    OW_ASSERT(ow_updater_match_asset_name("OpenOutwars-v0.2.0-windows-x64.zip", "v0.2.0", "windows-x64") > 0);
    OW_ASSERT(ow_updater_match_asset_name("openoutwars-v0.2.0-windows-arm64.zip", "v0.2.0", "windows-arm64") > 0);
    OW_ASSERT(ow_updater_match_asset_name("OpenOutwars-v0.2.0-macos-arm64.tar.gz", "v0.2.0", "macos-arm64") > 0);
    OW_ASSERT(ow_updater_match_asset_name("OpenOutwars-v0.2.0-macos-x64.tar.gz", "v0.2.0", "macos-x64") > 0);
    OW_ASSERT(ow_updater_match_asset_name("OpenOutwars-v0.2.0-linux-x64.tar.gz", "v0.2.0", "linux-x64") > 0);
    OW_ASSERT(ow_updater_match_asset_name("OpenOutwars-v0.2.0-linux-arm64.tar.gz", "v0.2.0", "linux-arm64") > 0);
    OW_ASSERT(ow_updater_match_asset_name("OpenOutwars-v0.2.0-android-universal.apk", "v0.2.0", "android-arm64") > 0);
    OW_ASSERT(ow_updater_match_asset_name("openoutwars-v0.2.0-android-arm64.apk", "v0.2.0", "android-arm64") >
              ow_updater_match_asset_name("OpenOutwars-v0.2.0-android-universal.apk", "v0.2.0", "android-arm64"));
    OW_ASSERT_EQ_INT(ow_updater_match_asset_name("OpenOutwars-v0.2.0-windows-x64.zip", "v0.2.0", "linux-x64"), 0);
    OW_ASSERT_EQ_INT(ow_updater_match_asset_name("../OpenOutwars-v0.2.0-linux-x64.tar.gz", "v0.2.0", "linux-x64"), 0);

    /* Spoofed fields inside body string & nested author object must be ignored;
     * assets listed BEFORE tag_name must still match cleanly! */
    {
        static const char *k_tricky =
            "{"
            "\"author\":{\"name\":\"evil\",\"html_url\":\"https://evil.com/author\"},"
            "\"body\":\"Notes mentioning \\\"tag_name\\\":\\\"v9.9.9\\\" and \\\"browser_download_url\\\":\\\"https://evil.com/x\\\"\","
            "\"assets\":["
            "  {\"name\":\"OpenOutwars-v0.2.0-linux-x64.tar.gz\",\"size\":123456,"
            "   \"uploader\":{\"name\":\"bot\"},"
            "   \"browser_download_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/OpenOutwars-v0.2.0-linux-x64.tar.gz\"},"
            "  {\"name\":\"SHA256SUMS.txt\",\"size\":512,"
            "   \"browser_download_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/SHA256SUMS.txt\"}"
            "],"
            "\"tag_name\":\"v0.2.0\","
            "\"name\":\"OpenOutwars v0.2.0\","
            "\"html_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/tag/v0.2.0\","
            "\"draft\":false,\"prerelease\":false"
            "}";
        OW_ASSERT_EQ_INT(ow_updater_parse_release_json(k_tricky, strlen(k_tricky),
                                                       OW_UPDATE_CHANNEL_STABLE, "linux-x64", &info),
                         OW_UPDATE_OK);
        OW_ASSERT_STREQ(info.tag_name, "v0.2.0");
        OW_ASSERT_STREQ(info.version, "0.2.0");
        OW_ASSERT_STREQ(info.release_name, "OpenOutwars v0.2.0");
        OW_ASSERT_EQ_INT(info.has_asset, 1);
        OW_ASSERT_STREQ(info.asset_name, "OpenOutwars-v0.2.0-linux-x64.tar.gz");
        OW_ASSERT_EQ_U32((uint32_t)info.asset_size, 123456u);
        OW_ASSERT_EQ_INT(info.has_checksums, 1);
    }

    /* Array filtering: drafts always skipped; prereleases only on PRERELEASE channel */
    {
        static const char *k_list =
            "["
            "{\"tag_name\":\"v0.4.0\",\"draft\":true,\"prerelease\":false,\"assets\":[]},"
            "{\"tag_name\":\"v0.3.0-rc.1\",\"draft\":false,\"prerelease\":true,\"assets\":[]},"
            "{\"tag_name\":\"v0.2.0\",\"draft\":false,\"prerelease\":false,\"assets\":[]},"
            "{\"tag_name\":\"v0.1.5\",\"draft\":false,\"prerelease\":false,\"assets\":[]}"
            "]";
        OW_ASSERT_EQ_INT(ow_updater_parse_release_json(k_list, strlen(k_list),
                                                       OW_UPDATE_CHANNEL_STABLE, "linux-x64", &info),
                         OW_UPDATE_OK);
        OW_ASSERT_STREQ(info.tag_name, "v0.2.0");

        OW_ASSERT_EQ_INT(ow_updater_parse_release_json(k_list, strlen(k_list),
                                                       OW_UPDATE_CHANNEL_PRERELEASE, "linux-x64", &info),
                         OW_UPDATE_OK);
        OW_ASSERT_STREQ(info.tag_name, "v0.3.0-rc.1");
        OW_ASSERT_EQ_INT(info.prerelease, 1);
    }

    /* Malicious non-allowlisted asset URL -> OW_UPDATE_ERR_SECURITY */
    {
        static const char *k_evil =
            "{\"tag_name\":\"v0.2.0\",\"draft\":false,\"prerelease\":false,"
            "\"assets\":[{\"name\":\"OpenOutwars-v0.2.0-linux-x64.tar.gz\",\"size\":10,"
            "\"browser_download_url\":\"https://evil.com/payload.tar.gz\"}]}";
        OW_ASSERT_EQ_INT(ow_updater_parse_release_json(k_evil, strlen(k_evil),
                                                       OW_UPDATE_CHANNEL_STABLE, "linux-x64", &info),
                         OW_UPDATE_ERR_SECURITY);
    }

    /* Malformed, truncated, deeply nested, and oversized JSON -> OW_UPDATE_ERR_PARSE */
    OW_ASSERT_EQ_INT(ow_updater_parse_release_json("{", 1u, OW_UPDATE_CHANNEL_STABLE, "linux-x64", &info),
                     OW_UPDATE_ERR_PARSE);
    OW_ASSERT_EQ_INT(ow_updater_parse_release_json("{\"tag_name\":\"v0.2.0\"} trailing", 31u,
                                                   OW_UPDATE_CHANNEL_STABLE, "linux-x64", &info),
                     OW_UPDATE_ERR_PARSE);
    {
        char deep[128];
        memset(deep, '[', 64u);
        memset(deep + 64u, ']', 64u);
        OW_ASSERT_EQ_INT(ow_updater_parse_release_json(deep, 128u, OW_UPDATE_CHANNEL_STABLE, "linux-x64", &info),
                         OW_UPDATE_ERR_PARSE);
    }
    OW_ASSERT_EQ_INT(ow_updater_parse_release_json("{}", OW_UPDATER_MAX_JSON_BYTES + 1u,
                                                   OW_UPDATE_CHANNEL_STABLE, "linux-x64", &info),
                     OW_UPDATE_ERR_PARSE);

    /* WASM / Android JSON summary evaluator */
    {
        static const char *k_wasm_rel =
            "{\"tag_name\":\"v0.2.0\",\"draft\":false,\"prerelease\":false,"
            "\"html_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/tag/v0.2.0\","
            "\"assets\":[]}";
        char summary[2048];
        ow_updater_test_set_current_version("0.1.0");
        OW_ASSERT(ow_updater_evaluate_json_summary(k_wasm_rel, strlen(k_wasm_rel),
                                                   OW_UPDATE_CHANNEL_STABLE, "wasm-webgl2",
                                                   summary, sizeof(summary)) > 20);
        OW_ASSERT(strstr(summary, "\"ok\":true") != NULL);
        OW_ASSERT(strstr(summary, "\"available\":true") != NULL);
        OW_ASSERT(strstr(summary, "\"tag\":\"v0.2.0\"") != NULL);
        OW_ASSERT(strstr(summary, "\"installable\":false") != NULL);   /* no assets */
        ow_updater_test_reset();
    }

    /* "installable" needs the asset, SHA256SUMS.txt, its signature and a release key. */
    {
        static const char *k_apk_rel =
            "{\"tag_name\":\"v0.2.0\",\"draft\":false,\"prerelease\":false,"
            "\"html_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/tag/v0.2.0\","
            "\"assets\":["
            "{\"name\":\"OpenOutwars-v0.2.0-android-universal.apk\",\"size\":100,"
            "\"browser_download_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/OpenOutwars-v0.2.0-android-universal.apk\"},"
            "{\"name\":\"SHA256SUMS.txt\",\"size\":100,"
            "\"browser_download_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/SHA256SUMS.txt\"},"
            "{\"name\":\"SHA256SUMS.txt.minisig\",\"size\":300,"
            "\"browser_download_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/SHA256SUMS.txt.minisig\"}]}";
        static const char *const no_keys[1] = { NULL };
        char summary[4096];
        ow_updater_test_set_current_version("0.1.0");
        OW_ASSERT_EQ_INT(ow_updater_can_install(), 1);
        OW_ASSERT(ow_updater_evaluate_json_summary(k_apk_rel, strlen(k_apk_rel),
                                                   OW_UPDATE_CHANNEL_STABLE, "android-universal",
                                                   summary, sizeof(summary)) > 20);
        OW_ASSERT(strstr(summary, "\"has_signature\":true") != NULL);
        OW_ASSERT(strstr(summary, "\"installable\":true") != NULL);
        ow_release_sig_test_set_keys(no_keys, 0u);
        OW_ASSERT_EQ_INT(ow_updater_can_install(), 0);
        OW_ASSERT(ow_updater_evaluate_json_summary(k_apk_rel, strlen(k_apk_rel),
                                                   OW_UPDATE_CHANNEL_STABLE, "android-universal",
                                                   summary, sizeof(summary)) > 20);
        OW_ASSERT(strstr(summary, "\"available\":true") != NULL);
        OW_ASSERT(strstr(summary, "\"installable\":false") != NULL);
        t_restore_trusted_keys();
        ow_updater_test_reset();
    }

    printf("  PASS GitHub Releases JSON parsing & platform asset matching\n");
}

/* ---------------------------------------------------------------------------
 * Test 4: SHA256SUMS.txt Parsing & Mismatch Rejection
 * --------------------------------------------------------------------------- */

static void test_sha256sums_parsing(void)
{
    char hex[OW_SHA256_HEX_SIZE];
    static const char *k_sums =
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  OpenOutwars-v0.2.0-windows-x64.zip\r\n"
        "ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789 *./OpenOutwars-v0.2.0-linux-x64.tar.gz\n";
    static const char *k_conflict =
        "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa  OpenOutwars-v0.2.0-linux-x64.tar.gz\n"
        "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb  OpenOutwars-v0.2.0-linux-x64.tar.gz\n";
    static const char *k_bad_line =
        "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef OpenOutwars-v0.2.0-linux-x64.tar.gz\n";

    OW_ASSERT_EQ_INT(ow_updater_parse_sha256sums(k_sums, strlen(k_sums),
                                                 "OpenOutwars-v0.2.0-linux-x64.tar.gz", hex),
                     OW_UPDATE_OK);
    OW_ASSERT_STREQ(hex, "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789");

    OW_ASSERT_EQ_INT(ow_updater_parse_sha256sums(k_sums, strlen(k_sums),
                                                 "OpenOutwars-v0.2.0-macos-arm64.tar.gz", hex),
                     OW_UPDATE_ERR_CHECKSUM_MISSING);

    OW_ASSERT_EQ_INT(ow_updater_parse_sha256sums(k_conflict, strlen(k_conflict),
                                                 "OpenOutwars-v0.2.0-linux-x64.tar.gz", hex),
                     OW_UPDATE_ERR_CHECKSUM_MISMATCH);

    OW_ASSERT_EQ_INT(ow_updater_parse_sha256sums(k_bad_line, strlen(k_bad_line),
                                                 "OpenOutwars-v0.2.0-linux-x64.tar.gz", hex),
                     OW_UPDATE_ERR_PARSE);

    printf("  PASS SHA256SUMS.txt parsing & conflict/mismatch rejection\n");
}

/* ---------------------------------------------------------------------------
 * Test 5: Safe TAR.GZ & ZIP Extraction Security Tests
 * --------------------------------------------------------------------------- */

static void test_archive_extraction_security(const char *tmp_dir)
{
    char sec_dir[512];
    static const char *const k_bad_paths[] = {
        "../escape.txt",
        "dir/../../escape.txt",
        "/etc/passwd",
        "\\windows\\evil.exe",
        "dir\\sub\\evil.txt",
        "C:evil.txt",
        "file.txt:ads",
        "CON",
        "dir/con.txt",
        "NUL.exe",
        "AUX",
        "PRN.dat",
        "COM1",
        "COM9.log",
        "LPT1",
        "LPT9.bin",
        "trailingdot.",
        "trailingspace "
    };
    size_t i;

    t_join(sec_dir, sizeof(sec_dir), tmp_dir, "arc_sec");
    mk_dir_one(sec_dir);

    /* 1. Direct path sanitizer checks */
    for (i = 0u; i < sizeof(k_bad_paths) / sizeof(k_bad_paths[0]); i++) {
        char clean[256];
        int is_dir = 0;
        OW_ASSERT_EQ_INT(ow_updater_sanitize_archive_path(k_bad_paths[i], strlen(k_bad_paths[i]),
                                                          clean, sizeof(clean), &is_dir),
                         OW_UPDATE_ERR_SECURITY);
    }

    /* 2. Malicious TAR.GZ entries (bad paths, symlinks, hardlinks, devices, FIFOs, bombs, bad CRC) */
    for (i = 0u; i < sizeof(k_bad_paths) / sizeof(k_bad_paths[0]); i++) {
        t_buf tar = {0}, gz = {0};
        tar_add_entry(&tar, k_bad_paths[i], '0', 0644u, "EVIL", 4u, 4u);
        tar_finish(&tar);
        gzip_wrap_stored(tar.data, tar.len, &gz);
        OW_ASSERT_EQ_INT(ow_updater_extract_targz_memory(gz.data, gz.len, sec_dir, NULL, NULL),
                         OW_UPDATE_ERR_SECURITY);
        tb_free(&tar);
        tb_free(&gz);
    }
    {
        static const uint8_t k_bad_types[] = { '1', '2', '3', '4', '6' };
        for (i = 0u; i < sizeof(k_bad_types); i++) {
            t_buf tar = {0}, gz = {0};
            tar_add_entry(&tar, "safe_name.txt", k_bad_types[i], 0777u, NULL, 0u, 0u);
            tar_finish(&tar);
            gzip_wrap_stored(tar.data, tar.len, &gz);
            OW_ASSERT_EQ_INT(ow_updater_extract_targz_memory(gz.data, gz.len, sec_dir, NULL, NULL),
                             OW_UPDATE_ERR_SECURITY);
            tb_free(&tar);
            tb_free(&gz);
        }
    }
    /* Tar bomb (declared > 256 MiB single entry) */
    {
        t_buf tar = {0}, gz = {0};
        tar_add_entry(&tar, "bomb.bin", '0', 0644u, NULL, 300ULL * 1024ULL * 1024ULL, 0u);
        tar_finish(&tar);
        gzip_wrap_stored(tar.data, tar.len, &gz);
        OW_ASSERT_EQ_INT(ow_updater_extract_targz_memory(gz.data, gz.len, sec_dir, NULL, NULL),
                         OW_UPDATE_ERR_SECURITY);
        tb_free(&tar);
        tb_free(&gz);
    }
    /* Corrupted GZIP CRC32 trailer */
    {
        t_buf tar = {0}, gz = {0};
        tar_add_entry(&tar, "ok.txt", '0', 0644u, "HELLO", 5u, 5u);
        tar_finish(&tar);
        gzip_wrap_stored(tar.data, tar.len, &gz);
        gz.data[gz.len - 8u] ^= 0xFFu;
        OW_ASSERT_EQ_INT(ow_updater_extract_targz_memory(gz.data, gz.len, sec_dir, NULL, NULL),
                         OW_UPDATE_ERR_ARCHIVE);
        tb_free(&tar);
        tb_free(&gz);
    }

    /* 3. Valid TAR.GZ extracts cleanly & strips SUID/SGID bits on POSIX */
    {
        char ok_dir[512];
        char ok_file[512];
        char rd[64];
        t_buf tar = {0}, gz = {0};
        uint32_t files = 0u;
        uint64_t bytes = 0u;

        t_join(ok_dir, sizeof(ok_dir), tmp_dir, "targz_ok");
        tar_add_entry(&tar, "pkg/", '5', 0755u, NULL, 0u, 0u);
        tar_add_entry(&tar, "pkg/openoutwars", '0', 04777u, "NEWBIN", 6u, 6u); /* SUID + world-writable */
        tar_finish(&tar);
        gzip_wrap_stored(tar.data, tar.len, &gz);

        OW_ASSERT_EQ_INT(ow_updater_extract_targz_memory(gz.data, gz.len, ok_dir, &files, &bytes),
                         OW_UPDATE_OK);
        OW_ASSERT_EQ_U32(files, 1u);
        OW_ASSERT_EQ_U32((uint32_t)bytes, 6u);
        t_join(ok_file, sizeof(ok_file), ok_dir, "pkg/openoutwars");
        OW_ASSERT(read_file_str(ok_file, rd, sizeof(rd)) == 6);
        OW_ASSERT_STREQ(rd, "NEWBIN");
#if !defined(_WIN32)
        {
            struct stat st;
            OW_ASSERT_EQ_INT(lstat(ok_file, &st), 0);
            OW_ASSERT_EQ_U32((uint32_t)(st.st_mode & 07777u), 0755u); /* SUID/SGID/world-write stripped! */
        }
#endif
        tb_free(&tar);
        tb_free(&gz);
    }

    /* 3b. Fixed-Huffman DEFLATE GZIP + PAX 'x' extended header path & size */
    {
        char pax_dir[512];
        char pax_file[512];
        char rd[64];
        t_buf tar = {0}, gz = {0};
        const char *pax_rec = "25 path=paxdir/hello.txt\n";
        uint8_t def_blk[256];
        size_t def_len = 0u;
        uint32_t bb = 0u;
        int bc = 0;
        size_t k;
        uint8_t trailer[8];
        static const uint8_t gz_hdr[10] = { 0x1Fu, 0x8Bu, 8u, 0u, 0u, 0u, 0u, 0u, 0u, 3u };

        t_join(pax_dir, sizeof(pax_dir), tmp_dir, "targz_pax");
        tar_add_entry(&tar, "PaxHeaders/hello.txt", 'x', 0644u,
                      pax_rec, strlen(pax_rec), strlen(pax_rec));
        tar_add_entry(&tar, "ignored_name", '0', 0644u, "PAX_OK!", 7u, 7u);
        tar_finish(&tar);

        /* Encode entire TAR stream using Fixed-Huffman DEFLATE (literals + LZ77 zero-runs!) */
        {
#define T_PUT_BITS(val, n) do { \
    bb |= ((uint32_t)(val) << bc); bc += (n); \
    while (bc >= 8) { \
        if (def_len < sizeof(def_blk)) def_blk[def_len++] = (uint8_t)(bb & 0xFFu); \
        bb >>= 8u; bc -= 8; \
    } \
} while (0)
#define T_PUT_HUFF(code, n) do { \
    int _j; uint32_t _rev = 0u; \
    for (_j = 0; _j < (n); _j++) _rev = (_rev << 1u) | (((uint32_t)(code) >> _j) & 1u); \
    T_PUT_BITS(_rev, (n)); \
} while (0)
            t_buf gz_fixed = {0};
            tb_append(&gz_fixed, gz_hdr, sizeof(gz_hdr));
            T_PUT_BITS(1u, 1); /* BFINAL=1 */
            T_PUT_BITS(1u, 2); /* BTYPE=01 (Fixed Huffman) */
            k = 0u;
            while (k < tar.len) {
                /* Emit runs of >= 3 identical previous bytes as LZ77 matches at dist=1 (len=258 max). */
                if (k > 0u && tar.data[k] == tar.data[k - 1u]) {
                    size_t run = 0u;
                    while (k + run < tar.len && run < 258u && tar.data[k + run] == tar.data[k - 1u]) {
                        run++;
                    }
                    if (run == 258u) {
                        T_PUT_HUFF(0xC5u, 8); /* sym 285 -> 8-bit fixed code 0xC0 + (285-280) = 0xC5 */
                        T_PUT_HUFF(0u, 5);    /* dist=1 */
                        k += 258u;
                        if (def_len > 192u) { tb_append(&gz_fixed, def_blk, def_len); def_len = 0u; }
                        continue;
                    }
                }
                {
                    uint8_t b = tar.data[k++];
                    if (b < 144u) T_PUT_HUFF(0x30u + (uint32_t)b, 8);
                    else          T_PUT_HUFF(0x190u + (uint32_t)(b - 144u), 9);
                }
                if (def_len > 192u) { tb_append(&gz_fixed, def_blk, def_len); def_len = 0u; }
            }
            T_PUT_HUFF(0u, 7); /* sym 256 EOB */
            if (bc > 0 && def_len < sizeof(def_blk)) def_blk[def_len++] = (uint8_t)(bb & 0xFFu);
            tb_append(&gz_fixed, def_blk, def_len);
            wr_le32(trailer, t_crc32(tar.data, tar.len));
            wr_le32(trailer + 4u, (uint32_t)(tar.len & 0xFFFFFFFFu));
            tb_append(&gz_fixed, trailer, sizeof(trailer));
            gz = gz_fixed;
#undef T_PUT_BITS
#undef T_PUT_HUFF
        }

        {
            uint32_t files = 0u;
            uint64_t bytes = 0u;
            OW_ASSERT_EQ_INT(ow_updater_extract_targz_memory(gz.data, gz.len, pax_dir, &files, &bytes),
                             OW_UPDATE_OK);
            OW_ASSERT_EQ_U32(files, 1u);
            OW_ASSERT_EQ_U32((uint32_t)bytes, 7u);
            t_join(pax_file, sizeof(pax_file), pax_dir, "paxdir/hello.txt");
            OW_ASSERT(read_file_str(pax_file, rd, sizeof(rd)) == 7);
            OW_ASSERT_STREQ(rd, "PAX_OK!");
        }
        tb_free(&tar);
        tb_free(&gz);
    }

    /* 3c. Real zlib Dynamic-Huffman (BTYPE=2) GZIP with FEXTRA + FNAME + FHCRC -> USTAR TAR */
    {
        static const uint8_t k_dyn_targz[162] = {
            0x1fu, 0x8bu, 0x08u, 0x0eu, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x03u, 0x02u, 0x00u,
            0x4fu, 0x57u, 0x64u, 0x79u, 0x6eu, 0x2eu, 0x74u, 0x61u, 0x72u, 0x00u, 0x6eu, 0xfeu,
            0xedu, 0xcdu, 0xcdu, 0x0au, 0x82u, 0x50u, 0x10u, 0x86u, 0xe1u, 0xb9u, 0x94u, 0xeeu,
            0x20u, 0x8du, 0x0eu, 0xaeu, 0x0fu, 0x96u, 0x18u, 0x71u, 0x0cu, 0xd4u, 0x16u, 0xaeu,
            0x0eu, 0x42u, 0xd1u, 0x42u, 0x50u, 0xf1u, 0x07u, 0xf1u, 0xeeu, 0x3bu, 0x24u, 0x6du,
            0x5au, 0x47u, 0x10u, 0xbeu, 0xcfu, 0x2cu, 0xbeu, 0x61u, 0xbeu, 0xc5u, 0xdcu, 0xe6u,
            0xbau, 0xadu, 0x1eu, 0xdbu, 0xa6u, 0xbdu, 0xd7u, 0xcdu, 0x38u, 0x4cu, 0x65u, 0xd7u,
            0xcbu, 0xd7u, 0x79u, 0x4eu, 0xa0u, 0xd4u, 0x2bu, 0x9du, 0xcfu, 0xdcu, 0xb9u, 0x79u,
            0xefu, 0xcbu, 0xddu, 0xf7u, 0xd5u, 0x3eu, 0x90u, 0x8du, 0x27u, 0x3fu, 0x30u, 0xf6u,
            0x43u, 0xd9u, 0xb9u, 0xf7u, 0xb2u, 0x4eu, 0x87u, 0x22u, 0xd1u, 0xe6u, 0x14u, 0xdau,
            0xf8u, 0x1au, 0x45u, 0x46u, 0x27u, 0x36u, 0xcbu, 0xd3u, 0xa3u, 0x36u, 0xf6u, 0x72u,
            0xb6u, 0x34u, 0x34u, 0x34u, 0x6bu, 0x6bu, 0x04u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
            0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x7fu, 0xe5u, 0x09u, 0x06u, 0x22u,
            0x39u, 0xbcu, 0x00u, 0x28u, 0x00u, 0x00u
        };
        char dyn_dir[512];
        char dyn_file[512];
        char rd[1200];
        uint8_t bad_hcrc[sizeof(k_dyn_targz)];
        uint32_t files = 0u;
        uint64_t bytes = 0u;

        t_join(dyn_dir, sizeof(dyn_dir), tmp_dir, "targz_dyn");
        OW_ASSERT_EQ_INT(ow_updater_extract_targz_memory(k_dyn_targz, sizeof(k_dyn_targz),
                                                         dyn_dir, &files, &bytes),
                         OW_UPDATE_OK);
        OW_ASSERT_EQ_U32(files, 1u);
        OW_ASSERT_EQ_U32((uint32_t)bytes, 1040u);
        t_join(dyn_file, sizeof(dyn_file), dyn_dir, "dynpkg/openoutwars");
        OW_ASSERT_EQ_INT(read_file_str(dyn_file, rd, sizeof(rd)), 1040);
        OW_ASSERT(memcmp(rd, "DYNAMIC_HUFFMAN_STREAM_OK_", 26u) == 0);
        OW_ASSERT(memcmp(rd + 1040u - 26u, "DYNAMIC_HUFFMAN_STREAM_OK_", 26u) == 0);

        /* Corrupted FHCRC must be rejected */
        memcpy(bad_hcrc, k_dyn_targz, sizeof(k_dyn_targz));
        bad_hcrc[22] ^= 0x01u;
        OW_ASSERT_EQ_INT(ow_updater_extract_targz_memory(bad_hcrc, sizeof(bad_hcrc),
                                                         sec_dir, NULL, NULL),
                         OW_UPDATE_ERR_ARCHIVE);
    }

    /* 4. Malicious ZIP entries (traversal, backslash, symlink, DOS reserved, zip bomb) */
    {
        char zpath[512];
        static const uint8_t pay[4] = { 'B', 'A', 'D', '!' };
        t_join(zpath, sizeof(zpath), tmp_dir, "bad.zip");

        for (i = 0u; i < 6u; i++) {
            static const char *const k_zip_bad[6] = {
                "../slip.txt", "/abs.txt", "sub\\back.txt", "CON.txt", "dir/NUL", "COM1.exe"
            };
            syn_zip_ent ent;
            t_buf zb = {0};
            memset(&ent, 0, sizeof(ent));
            ent.name = k_zip_bad[i];
            ent.data = pay;
            ent.len  = sizeof(pay);
            build_stored_zip(&ent, 1u, &zb);
            OW_ASSERT_EQ_INT(write_file_bytes(zpath, zb.data, zb.len), 0);
            OW_ASSERT_EQ_INT(ow_updater_extract_zip_file(zpath, sec_dir, NULL, NULL),
                             OW_UPDATE_ERR_SECURITY);
            tb_free(&zb);
        }

        /* Symlink ZIP entry */
        {
            syn_zip_ent ent;
            t_buf zb = {0};
            memset(&ent, 0, sizeof(ent));
            ent.name     = "sym_link";
            ent.data     = pay;
            ent.len      = sizeof(pay);
            ent.ver_made = (3u << 8u) | 20u;
            ent.ext_attr = (0xA1FFu << 16u);
            build_stored_zip(&ent, 1u, &zb);
            OW_ASSERT_EQ_INT(write_file_bytes(zpath, zb.data, zb.len), 0);
            OW_ASSERT_EQ_INT(ow_updater_extract_zip_file(zpath, sec_dir, NULL, NULL),
                             OW_UPDATE_ERR_SECURITY);
            tb_free(&zb);
        }

        /* Zip bomb (> 512 MiB cap) */
        {
            syn_zip_ent ent;
            t_buf zb = {0};
            memset(&ent, 0, sizeof(ent));
            ent.name            = "bomb.bin";
            ent.data            = pay;
            ent.len             = sizeof(pay);
            ent.override_uncomp = 300u * 1024u * 1024u;
            build_stored_zip(&ent, 1u, &zb);
            OW_ASSERT_EQ_INT(write_file_bytes(zpath, zb.data, zb.len), 0);
            OW_ASSERT_EQ_INT(ow_updater_extract_zip_file(zpath, sec_dir, NULL, NULL),
                             OW_UPDATE_ERR_SECURITY);
            tb_free(&zb);
        }
    }

    printf("  PASS TAR.GZ & ZIP extraction security defenses\n");
}

/* ---------------------------------------------------------------------------
 * Release signing for the mock releases (test-only keys, never release keys)
 * --------------------------------------------------------------------------- */

#define T_SIG_URL  "https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/SHA256SUMS.txt.minisig"
#define T_TCOMMENT "timestamp:1765800000\tfile:SHA256SUMS.txt\thashed"

typedef struct t_signer {
    uint8_t sk[64];
    uint8_t pk[32];
    uint8_t key_id[8];
    char    pub_b64[64];
} t_signer;

static t_signer    g_trusted;      /* trusted in place of the release keys */
static t_signer    g_stranger;     /* a key the client does not trust */
static const char *g_trusted_keys[1];

static void t_b64_encode(const uint8_t *in, size_t len, char *out, size_t cap)
{
    static const char k[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i;
    size_t o = 0u;
    for (i = 0u; i < len; i += 3u) {
        size_t rem = len - i;
        uint32_t v = (uint32_t)in[i] << 16;
        if (rem > 1u) v |= (uint32_t)in[i + 1u] << 8;
        if (rem > 2u) v |= (uint32_t)in[i + 2u];
        if (o + 5u > cap) break;
        out[o++] = k[(v >> 18) & 63u];
        out[o++] = k[(v >> 12) & 63u];
        out[o++] = (rem > 1u) ? k[(v >> 6) & 63u] : '=';
        out[o++] = (rem > 2u) ? k[v & 63u] : '=';
    }
    out[o] = '\0';
}

static void t_signer_init(t_signer *s, uint8_t seed_base, const char *id8)
{
    uint8_t seed[32];
    uint8_t raw[42];
    size_t i;
    for (i = 0u; i < sizeof(seed); i++) seed[i] = (uint8_t)(seed_base + i);
    crypto_ed25519_key_pair(s->sk, s->pk, seed);
    memcpy(s->key_id, id8, 8u);
    raw[0] = 'E';
    raw[1] = 'd';
    memcpy(raw + 2, s->key_id, 8u);
    memcpy(raw + 10, s->pk, 32u);
    t_b64_encode(raw, sizeof(raw), s->pub_b64, sizeof(s->pub_b64));
}

/* Sign msg as minisign does (prehashed, or legacy) and write the .minisig text. */
static void t_sign(const t_signer *s, const void *msg, size_t len, int legacy,
                   const char *tcomment, char *out, size_t cap)
{
    uint8_t hash[64];
    uint8_t sig[64];
    uint8_t gsig[64];
    uint8_t raw[74];
    uint8_t gmsg[64 + 256];
    char b1[128];
    char b2[96];
    size_t tl = strlen(tcomment);

    if (tl > 256u) tl = 256u;
    if (legacy) {
        crypto_ed25519_sign(sig, s->sk, (const uint8_t *)msg, len);
    } else {
        crypto_blake2b(hash, sizeof(hash), (const uint8_t *)msg, len);
        crypto_ed25519_sign(sig, s->sk, hash, sizeof(hash));
    }
    memcpy(gmsg, sig, 64u);
    memcpy(gmsg + 64, tcomment, tl);
    crypto_ed25519_sign(gsig, s->sk, gmsg, 64u + tl);
    raw[0] = 'E';
    raw[1] = legacy ? 'd' : 'D';
    memcpy(raw + 2, s->key_id, 8u);
    memcpy(raw + 10, sig, 64u);
    t_b64_encode(raw, sizeof(raw), b1, sizeof(b1));
    t_b64_encode(gsig, sizeof(gsig), b2, sizeof(b2));
    snprintf(out, cap, "untrusted comment: test signature\n%s\ntrusted comment: %.*s\n%s\n",
             b1, (int)tl, tcomment, b2);
}

static void t_restore_trusted_keys(void)
{
    ow_release_sig_test_set_keys(g_trusted_keys, 1u);
}

static void t_signers_init(void)
{
    t_signer_init(&g_trusted, 0xA0u, "TESTKEY1");
    t_signer_init(&g_stranger, 0x10u, "STRANGER");
    g_trusted_keys[0] = g_trusted.pub_b64;
    ow_release_sig_test_set_keys(g_trusted_keys, 1u);
}

/* Add the SHA256SUMS.txt.minisig asset to a mock release JSON ending in "]}". */
static void t_add_sig_asset(char *json, size_t cap, size_t sig_len)
{
    char tail[256];
    size_t n = strlen(json);
    int w;
    OW_ASSERT(n >= 2u && strcmp(json + n - 2u, "]}") == 0);
    w = snprintf(tail, sizeof(tail),
                 ",{\"name\":\"SHA256SUMS.txt.minisig\",\"size\":%lu,\"browser_download_url\":\"%s\"}]}",
                 (unsigned long)sig_len, T_SIG_URL);
    OW_ASSERT(w > 0 && (size_t)w < sizeof(tail));
    OW_ASSERT(n - 2u + (size_t)w < cap);
    memcpy(json + n - 2u, tail, (size_t)w + 1u);
}

/* ---------------------------------------------------------------------------
 * Test 6: End-to-End Mock Update Flow, Rollback, Read-Only Cache & Async Thread
 * --------------------------------------------------------------------------- */

typedef struct e2e_mock_ctx {
    const char    *release_json;
    const char    *sums_txt;
    const uint8_t *archive_data;
    size_t         archive_len;
    const char    *asset_url;
    const char    *redir_url;
    const char    *sums_url;
    const char    *sig_txt;
    const char    *sig_url;
    int            latest_404;
    int            corrupt_archive_byte;
} e2e_mock_ctx;

static int e2e_mock_transport(const char *url, ow_updater_mock_response *out_resp, void *ctx)
{
    e2e_mock_ctx *m = (e2e_mock_ctx *)ctx;
    if (strcmp(url, OW_UPDATER_API_LATEST_URL) == 0) {
        if (m->latest_404) {
            out_resp->http_status = 404u;
            return 0;
        }
        out_resp->http_status = 200u;
        out_resp->body        = (const uint8_t *)m->release_json;
        out_resp->body_len    = strlen(m->release_json);
        return 0;
    }
    if (m->sums_url != NULL && strcmp(url, m->sums_url) == 0) {
        out_resp->http_status = 200u;
        out_resp->body        = (const uint8_t *)m->sums_txt;
        out_resp->body_len    = strlen(m->sums_txt);
        return 0;
    }
    if (m->sig_url != NULL && m->sig_txt != NULL && strcmp(url, m->sig_url) == 0) {
        out_resp->http_status = 200u;
        out_resp->body        = (const uint8_t *)m->sig_txt;
        out_resp->body_len    = strlen(m->sig_txt);
        return 0;
    }
    if (m->asset_url != NULL && strcmp(url, m->asset_url) == 0 && m->redir_url != NULL) {
        out_resp->http_status = 302u;
        snprintf(out_resp->location, sizeof(out_resp->location), "%s", m->redir_url);
        return 0;
    }
    if ((m->redir_url != NULL && strcmp(url, m->redir_url) == 0) ||
        (m->asset_url != NULL && strcmp(url, m->asset_url) == 0)) {
        out_resp->http_status = 200u;
        out_resp->body        = m->archive_data;
        out_resp->body_len    = m->archive_len;
        return 0;
    }
    out_resp->http_status = 404u;
    return 0;
}

static int count_staging_leftovers(const char *dir)
{
    int cnt = 0;
#if defined(_WIN32)
    char pat[512];
    WIN32_FIND_DATAA ffd;
    HANDLE h;
    snprintf(pat, sizeof(pat), "%s\\.openoutwars-upd-*", dir);
    h = FindFirstFileA(pat, &ffd);
    if (h != INVALID_HANDLE_VALUE) {
        do { cnt++; } while (FindNextFileA(h, &ffd) != 0);
        FindClose(h);
    }
#else
    DIR *d = opendir(dir);
    struct dirent *ent;
    if (d != NULL) {
        while ((ent = readdir(d)) != NULL) {
            if (strncmp(ent->d_name, ".openoutwars-upd-", 17u) == 0) cnt++;
        }
        closedir(d);
    }
#endif
    return cnt;
}

static void test_e2e_mock_update_flows(const char *tmp_dir)
{
    char inst_dir[512];
    char exe_path[512];
    char old_path[512];
    char readme_path[512];
    char user_old_path[512];
    char cache_root[512];
    char rel_json[2048];
    char sums_txt[256];
    char sig_txt[512];
    char arc_sha[OW_SHA256_HEX_SIZE];
    char rd[128];
    t_buf arc = {0};
    e2e_mock_ctx mock;
    ow_update_release_info info;
    ow_update_install_result ires;
    char err[256];

#if defined(_WIN32)
    const char *plat = "windows-x64";
    const char *asset_name = "OpenOutwars-v0.2.0-windows-x64.zip";
    const char *bin_name = "openoutwars.exe";
#else
    const char *plat = "linux-x64";
    const char *asset_name = "OpenOutwars-v0.2.0-linux-x64.tar.gz";
    const char *bin_name = "openoutwars";
#endif
    const char *asset_url = "https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/asset";
    const char *redir_url = "https://objects.githubusercontent.com/github-production-release-asset/v0.2.0";
    const char *sums_url  = "https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/SHA256SUMS.txt";

    t_join(inst_dir, sizeof(inst_dir), tmp_dir, "e2e_inst");
    t_join(cache_root, sizeof(cache_root), tmp_dir, "e2e_cache");
    mk_dir_one(inst_dir);
    mk_dir_one(cache_root);
    t_join(exe_path, sizeof(exe_path), inst_dir, bin_name);
    {
        char old_name[64];
        snprintf(old_name, sizeof(old_name), "%s.old", bin_name);
        t_join(old_path, sizeof(old_path), inst_dir, old_name);
    }
    t_join(readme_path, sizeof(readme_path), inst_dir, "README.txt");
    t_join(user_old_path, sizeof(user_old_path), inst_dir, "user_notes.old");

    /* Build valid v0.2.0 release package (ZIP on Win32, TAR.GZ on POSIX) */
#if defined(_WIN32)
    {
        static const uint8_t b0[] = "OPENOUTWARS_V020_BIN";
        static const uint8_t b1[] = "README_V020";
        syn_zip_ent ents[2];
        memset(ents, 0, sizeof(ents));
        ents[0].name = "openoutwars.exe"; ents[0].data = b0; ents[0].len = sizeof(b0) - 1u;
        ents[1].name = "README.txt";      ents[1].data = b1; ents[1].len = sizeof(b1) - 1u;
        build_stored_zip(ents, 2u, &arc);
    }
#else
    {
        t_buf tar = {0};
        tar_add_entry(&tar, "OpenOutwars-v0.2.0-linux-x64/", '5', 0755u, NULL, 0u, 0u);
        tar_add_entry(&tar, "OpenOutwars-v0.2.0-linux-x64/openoutwars", '0', 0755u,
                      "OPENOUTWARS_V020_BIN", 20u, 20u);
        tar_add_entry(&tar, "OpenOutwars-v0.2.0-linux-x64/README.txt", '0', 0644u,
                      "README_V020", 11u, 11u);
        tar_finish(&tar);
        gzip_wrap_stored(tar.data, tar.len, &arc);
        tb_free(&tar);
    }
#endif

    ow_sha256_hex(arc.data, arc.len, arc_sha);
    snprintf(sums_txt, sizeof(sums_txt), "%s  %s\n", arc_sha, asset_name);
    snprintf(rel_json, sizeof(rel_json),
             "{\"tag_name\":\"v0.2.0\",\"name\":\"OpenOutwars v0.2.0\","
             "\"html_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/tag/v0.2.0\","
             "\"draft\":false,\"prerelease\":false,\"assets\":["
             "{\"name\":\"%s\",\"size\":%lu,\"browser_download_url\":\"%s\"},"
             "{\"name\":\"SHA256SUMS.txt\",\"size\":%lu,\"browser_download_url\":\"%s\"}]}",
             asset_name, (unsigned long)arc.len, asset_url,
             (unsigned long)strlen(sums_txt), sums_url);
    t_sign(&g_trusted, sums_txt, strlen(sums_txt), 0, T_TCOMMENT, sig_txt, sizeof(sig_txt));
    t_add_sig_asset(rel_json, sizeof(rel_json), strlen(sig_txt));

    /* Seed initial v0.1.0 install */
    OW_ASSERT_EQ_INT(write_file_bytes(exe_path, "OPENOUTWARS_V010_OLD", 20u), 0);
    OW_ASSERT_EQ_INT(write_file_bytes(readme_path, "README_V010", 11u), 0);
    OW_ASSERT_EQ_INT(write_file_bytes(user_old_path, "KEEP_ME", 7u), 0);

    memset(&mock, 0, sizeof(mock));
    mock.release_json = rel_json;
    mock.sums_txt     = sums_txt;
    mock.archive_data = arc.data;
    mock.archive_len  = arc.len;
    mock.asset_url    = asset_url;
    mock.redir_url    = redir_url;
    mock.sums_url     = sums_url;
    mock.sig_txt      = sig_txt;
    mock.sig_url      = T_SIG_URL;

    ow_updater_test_reset();
    ow_updater_test_set_platform(plat);
    ow_updater_test_set_current_version("0.1.0");
    ow_updater_test_set_exe_path(exe_path);
    ow_updater_test_set_transport(e2e_mock_transport, &mock);

    /* A. Corrupt SHA-256 -> MUST abort, delete staged download, leave v0.1.0 intact! */
    arc.data[arc.len / 2u] ^= 0x01u;
    OW_ASSERT_EQ_INT(ow_updater_check_sync(OW_UPDATE_CHANNEL_STABLE, &info, err, sizeof(err)),
                     OW_UPDATE_AVAILABLE);
    OW_ASSERT_EQ_INT(ow_updater_download_and_install_sync(&info, NULL, NULL, &ires),
                     OW_UPDATE_ERR_CHECKSUM_MISMATCH);
    OW_ASSERT_EQ_INT(ires.installed_in_place, 0);
    OW_ASSERT_EQ_INT(count_staging_leftovers(inst_dir), 0);
    OW_ASSERT(read_file_str(exe_path, rd, sizeof(rd)) == 20);
    OW_ASSERT_STREQ(rd, "OPENOUTWARS_V010_OLD");
    arc.data[arc.len / 2u] ^= 0x01u; /* restore valid byte */

    /* B. Missing SHA256SUMS.txt -> MUST abort! */
    {
        ow_update_release_info no_sums = info;
        no_sums.has_checksums = 0;
        no_sums.checksums_url[0] = '\0';
        OW_ASSERT_EQ_INT(ow_updater_download_and_install_sync(&no_sums, NULL, NULL, &ires),
                         OW_UPDATE_ERR_CHECKSUM_MISSING);
    }

    /* B2. Release signature: unsigned, untrusted key, tampered SHA256SUMS.txt, or no
     *     trusted key in this build -> MUST abort before touching the install! */
    {
        static const char *const no_keys[1] = { NULL };
        ow_update_release_info unsigned_rel = info;
        char other_sig[512];
        char tampered_sums[256];

        OW_ASSERT_EQ_INT(info.has_signature, 1);
        unsigned_rel.has_signature = 0;
        unsigned_rel.signature_url[0] = '\0';
        OW_ASSERT_EQ_INT(ow_updater_download_and_install_sync(&unsigned_rel, NULL, NULL, &ires),
                         OW_UPDATE_ERR_SIGNATURE);
        OW_ASSERT(strstr(ires.message, "not signed") != NULL);

        t_sign(&g_stranger, sums_txt, strlen(sums_txt), 0, T_TCOMMENT, other_sig, sizeof(other_sig));
        OW_ASSERT_EQ_INT(strlen(other_sig), strlen(sig_txt));
        mock.sig_txt = other_sig;
        OW_ASSERT_EQ_INT(ow_updater_download_and_install_sync(&info, NULL, NULL, &ires),
                         OW_UPDATE_ERR_SIGNATURE);
        OW_ASSERT(strstr(ires.message, "does not trust") != NULL);
        mock.sig_txt = sig_txt;

        memcpy(tampered_sums, sums_txt, strlen(sums_txt) + 1u);
        tampered_sums[0] = (tampered_sums[0] == '0') ? '1' : '0';
        mock.sums_txt = tampered_sums;
        OW_ASSERT_EQ_INT(ow_updater_download_and_install_sync(&info, NULL, NULL, &ires),
                         OW_UPDATE_ERR_SIGNATURE);
        OW_ASSERT(strstr(ires.message, "does not verify") != NULL);
        mock.sums_txt = sums_txt;

        ow_release_sig_test_set_keys(no_keys, 0u);
        OW_ASSERT_EQ_INT(ow_updater_download_and_install_sync(&info, NULL, NULL, &ires),
                         OW_UPDATE_ERR_SIGNATURE);
        OW_ASSERT(strstr(ires.message, "trusts no release signing key") != NULL);
        ow_release_sig_test_set_keys(g_trusted_keys, 1u);

        OW_ASSERT_EQ_INT(count_staging_leftovers(inst_dir), 0);
        OW_ASSERT(read_file_str(exe_path, rd, sizeof(rd)) == 20);
        OW_ASSERT_STREQ(rd, "OPENOUTWARS_V010_OLD");
    }

    /* B3. Every published release is a pre-release (/releases/latest answers 404):
     *     the stable channel reports "up to date" instead of an error. */
    {
        ow_update_release_info none_info;
        mock.latest_404 = 1;
        OW_ASSERT_EQ_INT(ow_updater_check_sync(OW_UPDATE_CHANNEL_STABLE, &none_info, err, sizeof(err)),
                         OW_UPDATE_UP_TO_DATE);
        OW_ASSERT_EQ_INT(none_info.tag_name[0], '\0');
        OW_ASSERT(strstr(err, "No stable release") != NULL);
        mock.latest_404 = 0;
    }

    /* C. Mid-swap failure -> atomic rollback restores BOTH v0.1.0 files! */
    ow_updater_test_set_fail_swap_index(1);
    OW_ASSERT_EQ_INT(ow_updater_download_and_install_sync(&info, NULL, NULL, &ires),
                     OW_UPDATE_ERR_IO);
    OW_ASSERT_EQ_INT(ires.installed_in_place, 0);
    OW_ASSERT_EQ_INT(count_staging_leftovers(inst_dir), 0);
    OW_ASSERT(read_file_str(exe_path, rd, sizeof(rd)) == 20);
    OW_ASSERT_STREQ(rd, "OPENOUTWARS_V010_OLD");
    OW_ASSERT(read_file_str(readme_path, rd, sizeof(rd)) == 11);
    OW_ASSERT_STREQ(rd, "README_V010");
    ow_updater_test_set_fail_swap_index(-1);

    /* D. Read-only install dir -> verified archive & payload staged in user cache! */
    set_env_var("XDG_CACHE_HOME", cache_root);
    set_env_var("LOCALAPPDATA", cache_root);
    ow_updater_test_set_force_readonly(1);
    OW_ASSERT_EQ_INT(ow_updater_download_and_install_sync(&info, NULL, NULL, &ires),
                     OW_UPDATE_ERR_READONLY_DIR);
    OW_ASSERT_EQ_INT(ires.manual_copy_required, 1);
    OW_ASSERT(file_exists_local(ires.archive_path));
    {
        char staged_bin[1200];
        t_join(staged_bin, sizeof(staged_bin), ires.staged_dir, bin_name);
        OW_ASSERT(file_exists_local(staged_bin));
    }
    OW_ASSERT(read_file_str(exe_path, rd, sizeof(rd)) == 20);
    OW_ASSERT_STREQ(rd, "OPENOUTWARS_V010_OLD");
    ow_updater_test_set_force_readonly(0);

    /* E. Happy-path atomic swap + .old backup creation + next-startup cleanup! */
    OW_ASSERT_EQ_INT(ow_updater_download_and_install_sync(&info, NULL, NULL, &ires),
                     OW_UPDATE_OK);
    OW_ASSERT_EQ_INT(ires.installed_in_place, 1);
    OW_ASSERT_STREQ(ires.expected_sha256, arc_sha);
    OW_ASSERT_STREQ(ires.actual_sha256, arc_sha);
    OW_ASSERT_EQ_INT(count_staging_leftovers(inst_dir), 0);

    OW_ASSERT(read_file_str(exe_path, rd, sizeof(rd)) == 20);
    OW_ASSERT_STREQ(rd, "OPENOUTWARS_V020_BIN");
    OW_ASSERT(read_file_str(readme_path, rd, sizeof(rd)) == 11);
    OW_ASSERT_STREQ(rd, "README_V020");
    OW_ASSERT(read_file_str(old_path, rd, sizeof(rd)) == 20);
    OW_ASSERT_STREQ(rd, "OPENOUTWARS_V010_OLD");
#if !defined(_WIN32)
    {
        struct stat st;
        OW_ASSERT_EQ_INT(lstat(exe_path, &st), 0);
        OW_ASSERT_EQ_U32((uint32_t)(st.st_mode & 0777u), 0755u);
    }
#endif

    /* Cleanup removes OpenOutwars .old backups but NEVER unrelated user .old files! */
    OW_ASSERT(ow_updater_cleanup_old_backups(inst_dir) >= 2);
    OW_ASSERT(!file_exists_local(old_path));
    OW_ASSERT(file_exists_local(user_old_path));

    /* F. Non-blocking background ow_updater thread lifecycle (check -> install -> destroy) */
    OW_ASSERT_EQ_INT(write_file_bytes(exe_path, "OPENOUTWARS_V010_BG!", 20u), 0);
    {
        ow_updater *u = NULL;
        ow_update_snapshot snap;
        int tries;
        OW_ASSERT_EQ_INT(ow_updater_create(OW_UPDATE_CHANNEL_STABLE, 1, &u), OW_UPDATE_OK);
        OW_ASSERT_EQ_INT(ow_updater_start_check(u), OW_UPDATE_OK);
        for (tries = 0; tries < 200; tries++) {
            ow_updater_get_snapshot(u, &snap);
            if (snap.state != OW_UPD_STATE_CHECKING) break;
            sleep_ms_short(5u);
        }
        OW_ASSERT_EQ_INT((int)snap.state, (int)OW_UPD_STATE_AVAILABLE);
        OW_ASSERT_STREQ(snap.release.tag_name, "v0.2.0");

        /* With no release key built in the updater only reports: no install starts. */
        {
            static const char *const no_keys[1] = { NULL };
            ow_release_sig_test_set_keys(no_keys, 0u);
            OW_ASSERT_EQ_INT(ow_updater_start_install(u), OW_UPDATE_ERR_SIGNATURE);
            ow_updater_get_snapshot(u, &snap);
            OW_ASSERT_EQ_INT((int)snap.state, (int)OW_UPD_STATE_AVAILABLE);
            ow_release_sig_test_set_keys(g_trusted_keys, 1u);
        }

        OW_ASSERT_EQ_INT(ow_updater_start_install(u), OW_UPDATE_OK);
        for (tries = 0; tries < 400; tries++) {
            ow_updater_get_snapshot(u, &snap);
            if (snap.state == OW_UPD_STATE_INSTALLED_RESTART ||
                snap.state == OW_UPD_STATE_ERROR) break;
            sleep_ms_short(5u);
        }
        OW_ASSERT_EQ_INT((int)snap.state, (int)OW_UPD_STATE_INSTALLED_RESTART);
        OW_ASSERT(strstr(snap.status_text, "Restart OpenOutwars") != NULL);

        ow_updater_dismiss(u);
        ow_updater_get_snapshot(u, &snap);
        OW_ASSERT_EQ_INT((int)snap.state, (int)OW_UPD_STATE_DISMISSED);

        ow_updater_set_enabled(u, 0);
        OW_ASSERT_EQ_INT(ow_updater_is_enabled(u), 0);
        ow_updater_destroy(u);
    }

    /* G. Android APK verified staging flow */
    {
        static const uint8_t fake_apk[] = "PK\x03\x04ANDROID_APK_PAYLOAD";
        char apk_sha[OW_SHA256_HEX_SIZE];
        char apk_sums[256];
        char apk_sig[512];
        char apk_json[1024];
        e2e_mock_ctx amock;

        ow_sha256_hex(fake_apk, sizeof(fake_apk) - 1u, apk_sha);
        snprintf(apk_sums, sizeof(apk_sums), "%s  OpenOutwars-v0.2.0-android-universal.apk\n", apk_sha);
        snprintf(apk_json, sizeof(apk_json),
                 "{\"tag_name\":\"v0.2.0\",\"draft\":false,\"prerelease\":false,\"assets\":["
                 "{\"name\":\"OpenOutwars-v0.2.0-android-universal.apk\",\"size\":%lu,"
                 "\"browser_download_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/apk\"},"
                 "{\"name\":\"SHA256SUMS.txt\",\"size\":%lu,"
                 "\"browser_download_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/SHA256SUMS.txt\"}]}",
                 (unsigned long)(sizeof(fake_apk) - 1u), (unsigned long)strlen(apk_sums));
        t_sign(&g_trusted, apk_sums, strlen(apk_sums), 0, T_TCOMMENT, apk_sig, sizeof(apk_sig));
        t_add_sig_asset(apk_json, sizeof(apk_json), strlen(apk_sig));

        memset(&amock, 0, sizeof(amock));
        amock.release_json = apk_json;
        amock.sums_txt     = apk_sums;
        amock.archive_data = fake_apk;
        amock.archive_len  = sizeof(fake_apk) - 1u;
        amock.asset_url    = "https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/apk";
        amock.sums_url     = "https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/SHA256SUMS.txt";
        amock.sig_txt      = apk_sig;
        amock.sig_url      = T_SIG_URL;

        ow_updater_test_set_platform("android-arm64");
        ow_updater_test_set_transport(e2e_mock_transport, &amock);
        OW_ASSERT_EQ_INT(ow_updater_check_sync(OW_UPDATE_CHANNEL_STABLE, &info, err, sizeof(err)),
                         OW_UPDATE_AVAILABLE);
        OW_ASSERT_EQ_INT(ow_updater_download_and_install_sync(&info, NULL, NULL, &ires),
                         OW_UPDATE_OK);
        OW_ASSERT_EQ_INT(ires.android_apk_ready, 1);
        OW_ASSERT(file_exists_local(ires.archive_path));
    }

    ow_updater_test_reset();
    tb_free(&arc);
    printf("  PASS E2E mock update, SHA-256 abort, rollback, read-only cache, Android APK & async thread\n");
}

/* ---------------------------------------------------------------------------
 * Test 6b: macOS `.app` Bundle Layout (release.yml) & Duplicate dst_path Guard
 * --------------------------------------------------------------------------- */

#if !defined(_WIN32)
static void test_macos_app_bundle_and_dedup(const char *tmp_dir)
{
    t_buf tar = {0}, gz = {0};
    char sha[OW_SHA256_HEX_SIZE];
    char sums_txt[256];
    char mac_sig[512];
    char rel_json[1024];
    e2e_mock_ctx mock;
    ow_update_release_info info;
    ow_update_install_result ires;
    char err[256];
    char rd[128];

    /* Build exact `.github/workflows/release.yml` macOS tarball layout. */
    tar_add_entry(&tar, "OpenOutwars-v0.2.0-macos-arm64/", '5', 0755u, NULL, 0u, 0u);
    tar_add_entry(&tar, "OpenOutwars-v0.2.0-macos-arm64/OpenOutwars.app/", '5', 0755u, NULL, 0u, 0u);
    tar_add_entry(&tar, "OpenOutwars-v0.2.0-macos-arm64/OpenOutwars.app/Contents/", '5', 0755u, NULL, 0u, 0u);
    tar_add_entry(&tar, "OpenOutwars-v0.2.0-macos-arm64/OpenOutwars.app/Contents/MacOS/", '5', 0755u, NULL, 0u, 0u);
    tar_add_entry(&tar, "OpenOutwars-v0.2.0-macos-arm64/OpenOutwars.app/Contents/Resources/", '5', 0755u, NULL, 0u, 0u);
    tar_add_entry(&tar, "OpenOutwars-v0.2.0-macos-arm64/OpenOutwars.app/Contents/MacOS/openoutwars",
                  '0', 0755u, "NEW_MAC_BIN_020", 15u, 15u);
    tar_add_entry(&tar, "OpenOutwars-v0.2.0-macos-arm64/OpenOutwars.app/Contents/Info.plist",
                  '0', 0644u, "<string>0.2.0</string>", 22u, 22u);
    tar_add_entry(&tar, "OpenOutwars-v0.2.0-macos-arm64/OpenOutwars.app/Contents/Resources/icon.dat",
                  '0', 0644u, "NEW_ICON_020", 12u, 12u);
    tar_add_entry(&tar, "OpenOutwars-v0.2.0-macos-arm64/openoutwars-mcp", '0', 0755u, "NEW_MCP_020", 11u, 11u);
    tar_add_entry(&tar, "OpenOutwars-v0.2.0-macos-arm64/owedit", '0', 0755u, "NEW_OWEDIT_020", 14u, 14u);
    tar_add_entry(&tar, "OpenOutwars-v0.2.0-macos-arm64/ow-lobby", '0', 0755u, "NEW_LOBBY_020", 13u, 13u);
    tar_add_entry(&tar, "OpenOutwars-v0.2.0-macos-arm64/LICENSE", '0', 0644u, "NEW_LICENSE", 11u, 11u);
    tar_add_entry(&tar, "OpenOutwars-v0.2.0-macos-arm64/NOTICE", '0', 0644u, "NEW_NOTICE", 10u, 10u);
    tar_add_entry(&tar, "OpenOutwars-v0.2.0-macos-arm64/README.txt", '0', 0644u, "NEW_README_020", 14u, 14u);
    tar_finish(&tar);
    gzip_wrap_stored(tar.data, tar.len, &gz);
    tb_free(&tar);

    ow_sha256_hex(gz.data, gz.len, sha);
    snprintf(sums_txt, sizeof(sums_txt), "%s  OpenOutwars-v0.2.0-macos-arm64.tar.gz\n", sha);
    snprintf(rel_json, sizeof(rel_json),
             "{\"tag_name\":\"v0.2.0\",\"draft\":false,\"prerelease\":false,"
             "\"html_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/tag/v0.2.0\","
             "\"assets\":["
             "{\"name\":\"OpenOutwars-v0.2.0-macos-arm64.tar.gz\",\"size\":%lu,"
             "\"browser_download_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/mac.tar.gz\"},"
             "{\"name\":\"SHA256SUMS.txt\",\"size\":%lu,"
             "\"browser_download_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/SHA256SUMS.txt\"}]}",
             (unsigned long)gz.len, (unsigned long)strlen(sums_txt));
    t_sign(&g_trusted, sums_txt, strlen(sums_txt), 0, T_TCOMMENT, mac_sig, sizeof(mac_sig));
    t_add_sig_asset(rel_json, sizeof(rel_json), strlen(mac_sig));

    memset(&mock, 0, sizeof(mock));
    mock.release_json = rel_json;
    mock.sums_txt     = sums_txt;
    mock.archive_data = gz.data;
    mock.archive_len  = gz.len;
    mock.asset_url    = "https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/mac.tar.gz";
    mock.sums_url     = "https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/SHA256SUMS.txt";
    mock.sig_txt      = mac_sig;
    mock.sig_url      = T_SIG_URL;

    /* Case 1: Unpacked release directory containing OpenOutwars.app + pre-existing sibling tools/docs */
    {
        char parent_dir[512], app_dir[512], contents_dir[512], macos_dir[512], res_dir[512];
        char bin_path[512], plist_path[512], icon_path[512];
        char sib_mcp[512], sib_owedit[512], sib_readme[512], sib_lobby[512], sib_lic[512];
        char bad_macos_file[512];
        struct stat st;

        t_join(parent_dir, sizeof(parent_dir), tmp_dir, "mac_full");
        t_join(app_dir, sizeof(app_dir), parent_dir, "OpenOutwars.app");
        t_join(contents_dir, sizeof(contents_dir), app_dir, "Contents");
        t_join(macos_dir, sizeof(macos_dir), contents_dir, "MacOS");
        t_join(res_dir, sizeof(res_dir), contents_dir, "Resources");
        mk_dir_one(parent_dir);
        mk_dir_one(app_dir);
        mk_dir_one(contents_dir);
        mk_dir_one(macos_dir);
        mk_dir_one(res_dir);

        t_join(bin_path, sizeof(bin_path), macos_dir, "openoutwars");
        t_join(plist_path, sizeof(plist_path), contents_dir, "Info.plist");
        t_join(icon_path, sizeof(icon_path), res_dir, "icon.dat");
        t_join(sib_mcp, sizeof(sib_mcp), parent_dir, "openoutwars-mcp");
        t_join(sib_owedit, sizeof(sib_owedit), parent_dir, "owedit");
        t_join(sib_readme, sizeof(sib_readme), parent_dir, "README.txt");
        t_join(sib_lobby, sizeof(sib_lobby), parent_dir, "ow-lobby");
        t_join(sib_lic, sizeof(sib_lic), parent_dir, "LICENSE");

        write_file_bytes(bin_path, "OLD_MAC_BIN", 11u);
        write_file_bytes(plist_path, "<string>0.1.0</string>", 22u);
        write_file_bytes(icon_path, "OLD_ICON", 8u);
        write_file_bytes(sib_mcp, "OLD_MCP", 7u);
        write_file_bytes(sib_owedit, "OLD_OWEDIT", 10u);
        write_file_bytes(sib_readme, "OLD_README", 10u);

        ow_updater_test_reset();
        ow_updater_test_set_platform("macos-arm64");
        ow_updater_test_set_current_version("0.1.0");
        ow_updater_test_set_exe_path(bin_path);
        ow_updater_test_set_transport(e2e_mock_transport, &mock);

        OW_ASSERT_EQ_INT(ow_updater_check_sync(OW_UPDATE_CHANNEL_STABLE, &info, err, sizeof(err)),
                         OW_UPDATE_AVAILABLE);
        OW_ASSERT_EQ_INT(ow_updater_download_and_install_sync(&info, NULL, NULL, &ires),
                         OW_UPDATE_OK);
        OW_ASSERT_EQ_INT(ires.installed_in_place, 1);

        /* Bundle files updated in their exact Apple bundle locations */
        OW_ASSERT(read_file_str(bin_path, rd, sizeof(rd)) == 15);
        OW_ASSERT_STREQ(rd, "NEW_MAC_BIN_020");
        OW_ASSERT(lstat(bin_path, &st) == 0 && (st.st_mode & 0111) != 0);
        OW_ASSERT(read_file_str(plist_path, rd, sizeof(rd)) == 22);
        OW_ASSERT_STREQ(rd, "<string>0.2.0</string>");
        OW_ASSERT(read_file_str(icon_path, rd, sizeof(rd)) == 12);
        OW_ASSERT_STREQ(rd, "NEW_ICON_020");

        /* Contents/MacOS/ MUST NOT contain dumped top-level siblings/docs! */
        t_join(bad_macos_file, sizeof(bad_macos_file), macos_dir, "LICENSE");
        OW_ASSERT(!file_exists_local(bad_macos_file));
        t_join(bad_macos_file, sizeof(bad_macos_file), macos_dir, "NOTICE");
        OW_ASSERT(!file_exists_local(bad_macos_file));
        t_join(bad_macos_file, sizeof(bad_macos_file), macos_dir, "README.txt");
        OW_ASSERT(!file_exists_local(bad_macos_file));
        t_join(bad_macos_file, sizeof(bad_macos_file), macos_dir, "openoutwars-mcp");
        OW_ASSERT(!file_exists_local(bad_macos_file));
        t_join(bad_macos_file, sizeof(bad_macos_file), macos_dir, "owedit");
        OW_ASSERT(!file_exists_local(bad_macos_file));

        /* Existing siblings in <parent> updated; non-existing siblings NOT created */
        OW_ASSERT(read_file_str(sib_mcp, rd, sizeof(rd)) == 11);
        OW_ASSERT_STREQ(rd, "NEW_MCP_020");
        OW_ASSERT(read_file_str(sib_owedit, rd, sizeof(rd)) == 14);
        OW_ASSERT_STREQ(rd, "NEW_OWEDIT_020");
        OW_ASSERT(read_file_str(sib_readme, rd, sizeof(rd)) == 14);
        OW_ASSERT_STREQ(rd, "NEW_README_020");
        OW_ASSERT(!file_exists_local(sib_lobby));
        OW_ASSERT(!file_exists_local(sib_lic));

        /* Backup cleanup cleans .old across Contents/MacOS, Contents, Contents/Resources & parent */
        OW_ASSERT_EQ_INT(ow_updater_cleanup_old_backups(macos_dir), 6);
        OW_ASSERT_EQ_INT(ow_updater_cleanup_old_backups(macos_dir), 0);
    }

    /* Case 2: Standalone /Applications-style bundle (no sibling files in parent) */
    {
        char apps_dir[512], app_dir[512], contents_dir[512], macos_dir[512], res_dir[512];
        char bin_path[512], plist_path[512], icon_path[512], stray[512];

        t_join(apps_dir, sizeof(apps_dir), tmp_dir, "mac_apps_only");
        t_join(app_dir, sizeof(app_dir), apps_dir, "OpenOutwars.app");
        t_join(contents_dir, sizeof(contents_dir), app_dir, "Contents");
        t_join(macos_dir, sizeof(macos_dir), contents_dir, "MacOS");
        t_join(res_dir, sizeof(res_dir), contents_dir, "Resources");
        mk_dir_one(apps_dir);
        mk_dir_one(app_dir);
        mk_dir_one(contents_dir);
        mk_dir_one(macos_dir);
        mk_dir_one(res_dir);

        t_join(bin_path, sizeof(bin_path), macos_dir, "openoutwars");
        t_join(plist_path, sizeof(plist_path), contents_dir, "Info.plist");
        t_join(icon_path, sizeof(icon_path), res_dir, "icon.dat");
        write_file_bytes(bin_path, "OLD_APP_BIN", 11u);
        write_file_bytes(plist_path, "<string>0.1.0</string>", 22u);
        write_file_bytes(icon_path, "OLD_APP_ICON", 12u);

        ow_updater_test_reset();
        ow_updater_test_set_platform("macos-arm64");
        ow_updater_test_set_current_version("0.1.0");
        ow_updater_test_set_exe_path(bin_path);
        ow_updater_test_set_transport(e2e_mock_transport, &mock);

        OW_ASSERT_EQ_INT(ow_updater_check_sync(OW_UPDATE_CHANNEL_STABLE, &info, err, sizeof(err)),
                         OW_UPDATE_AVAILABLE);
        OW_ASSERT_EQ_INT(ow_updater_download_and_install_sync(&info, NULL, NULL, &ires),
                         OW_UPDATE_OK);
        OW_ASSERT(read_file_str(bin_path, rd, sizeof(rd)) == 15);
        OW_ASSERT_STREQ(rd, "NEW_MAC_BIN_020");
        OW_ASSERT(read_file_str(plist_path, rd, sizeof(rd)) == 22);
        OW_ASSERT_STREQ(rd, "<string>0.2.0</string>");
        OW_ASSERT(read_file_str(icon_path, rd, sizeof(rd)) == 12);
        OW_ASSERT_STREQ(rd, "NEW_ICON_020");

        /* /Applications parent MUST remain completely unpolluted */
        t_join(stray, sizeof(stray), apps_dir, "openoutwars-mcp");
        OW_ASSERT(!file_exists_local(stray));
        t_join(stray, sizeof(stray), apps_dir, "owedit");
        OW_ASSERT(!file_exists_local(stray));
        t_join(stray, sizeof(stray), apps_dir, "README.txt");
        OW_ASSERT(!file_exists_local(stray));
        t_join(stray, sizeof(stray), apps_dir, "LICENSE");
        OW_ASSERT(!file_exists_local(stray));
        OW_ASSERT_EQ_INT(ow_updater_cleanup_old_backups(macos_dir), 3);
    }

    /* Case 3: Duplicate dst_path rejection (ambiguous tarball with both .app bin and flat bin) */
    {
        t_buf dtar = {0}, dgz = {0};
        char dsha[OW_SHA256_HEX_SIZE];
        char dsums[256];
        char dsig[512];
        char djson[1024];
        char flat_dir[512], flat_bin[512], flat_old[512];
        e2e_mock_ctx dmock;

        tar_add_entry(&dtar, "pkg/OpenOutwars.app/Contents/MacOS/openoutwars", '0', 0755u, "APP_BIN", 7u, 7u);
        tar_add_entry(&dtar, "pkg/openoutwars", '0', 0755u, "FLAT_BIN", 8u, 8u);
        tar_finish(&dtar);
        gzip_wrap_stored(dtar.data, dtar.len, &dgz);
        tb_free(&dtar);

        ow_sha256_hex(dgz.data, dgz.len, dsha);
        snprintf(dsums, sizeof(dsums), "%s  OpenOutwars-v0.2.0-linux-x64.tar.gz\n", dsha);
        snprintf(djson, sizeof(djson),
                 "{\"tag_name\":\"v0.2.0\",\"draft\":false,\"prerelease\":false,\"assets\":["
                 "{\"name\":\"OpenOutwars-v0.2.0-linux-x64.tar.gz\",\"size\":%lu,"
                 "\"browser_download_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/dup.tar.gz\"},"
                 "{\"name\":\"SHA256SUMS.txt\",\"size\":%lu,"
                 "\"browser_download_url\":\"https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/SHA256SUMS.txt\"}]}",
                 (unsigned long)dgz.len, (unsigned long)strlen(dsums));
        t_sign(&g_trusted, dsums, strlen(dsums), 0, T_TCOMMENT, dsig, sizeof(dsig));
        t_add_sig_asset(djson, sizeof(djson), strlen(dsig));

        t_join(flat_dir, sizeof(flat_dir), tmp_dir, "flat_dedup");
        mk_dir_one(flat_dir);
        t_join(flat_bin, sizeof(flat_bin), flat_dir, "openoutwars");
        t_join(flat_old, sizeof(flat_old), flat_dir, "openoutwars.old");
        write_file_bytes(flat_bin, "ORIG_FLAT_BIN", 13u);

        memset(&dmock, 0, sizeof(dmock));
        dmock.release_json = djson;
        dmock.sums_txt     = dsums;
        dmock.archive_data = dgz.data;
        dmock.archive_len  = dgz.len;
        dmock.asset_url    = "https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/dup.tar.gz";
        dmock.sums_url     = "https://github.com/CodaLilitari/OpenOutwars/releases/download/v0.2.0/SHA256SUMS.txt";
        dmock.sig_txt      = dsig;
        dmock.sig_url      = T_SIG_URL;

        ow_updater_test_reset();
        ow_updater_test_set_platform("linux-x64");
        ow_updater_test_set_current_version("0.1.0");
        ow_updater_test_set_exe_path(flat_bin);
        ow_updater_test_set_transport(e2e_mock_transport, &dmock);

        OW_ASSERT_EQ_INT(ow_updater_check_sync(OW_UPDATE_CHANNEL_STABLE, &info, err, sizeof(err)),
                         OW_UPDATE_AVAILABLE);
        OW_ASSERT_EQ_INT(ow_updater_download_and_install_sync(&info, NULL, NULL, &ires),
                         OW_UPDATE_ERR_SECURITY);
        OW_ASSERT(read_file_str(flat_bin, rd, sizeof(rd)) == 13);
        OW_ASSERT_STREQ(rd, "ORIG_FLAT_BIN");
        OW_ASSERT(!file_exists_local(flat_old));
        tb_free(&dgz);
    }

    ow_updater_test_reset();
    tb_free(&gz);
    printf("  PASS macOS .app bundle layout, non-pollution, backup cleanup & duplicate dst_path guard\n");
}
#endif

/* ---------------------------------------------------------------------------
 * Test 7: Config Persistence, OW_NO_UPDATE_CHECK Env & OW_ENABLE_NET=OFF Stub
 * --------------------------------------------------------------------------- */

static void test_config_and_net_disabled(const char *tmp_dir)
{
    char cfg_dir[512];
    ow_asset_config acfg, loaded;

    t_join(cfg_dir, sizeof(cfg_dir), tmp_dir, "cfg_upd");
    mk_dir_one(cfg_dir);
    set_env_var("OW_CONFIG_DIR", cfg_dir);

    ow_asset_config_defaults(&acfg);
    OW_ASSERT_EQ_INT(acfg.update_check_enabled, 1);
    OW_ASSERT_STREQ(acfg.update_channel, "stable");

    acfg.update_check_enabled = 0;
    snprintf(acfg.update_channel, sizeof(acfg.update_channel), "prerelease");
    OW_ASSERT_EQ_INT(ow_asset_config_save(&acfg), OW_ASSET_OK);

    ow_asset_config_defaults(&loaded);
    OW_ASSERT_EQ_INT(ow_asset_config_load(&loaded), OW_ASSET_OK);
    OW_ASSERT_EQ_INT(loaded.update_check_enabled, 0);
    OW_ASSERT_STREQ(loaded.update_channel, "prerelease");

    set_env_var("OW_NO_UPDATE_CHECK", "1");
    OW_ASSERT_EQ_INT(ow_updater_env_disabled(), 1);
    set_env_var("OW_NO_UPDATE_CHECK", "0");
    OW_ASSERT_EQ_INT(ow_updater_env_disabled(), 0);
    set_env_var("OW_NO_UPDATE_CHECK", NULL);

#if !defined(OW_STANDALONE_HAVE_NET) || !OW_STANDALONE_HAVE_NET
    {
        ow_update_release_info info;
        char err[128];
        ow_updater_test_reset();
        OW_ASSERT_EQ_INT(ow_updater_check_sync(OW_UPDATE_CHANNEL_STABLE, &info, err, sizeof(err)),
                         OW_UPDATE_ERR_NET_DISABLED);
        OW_ASSERT(strstr(err, "OW_ENABLE_NET=OFF") != NULL);
    }
#endif

    printf("  PASS config persistence, OW_NO_UPDATE_CHECK & OW_ENABLE_NET=OFF guard\n");
}

/* ---------------------------------------------------------------------------
 * Test 7: Release Signatures (minisign format, ow_release_sig.c)
 * --------------------------------------------------------------------------- */

static void test_release_signatures(void)
{
    /* Real minisign signatures over "test", from the test suite of the
     * minisign-verify crate 0.2.5 (Frank Denis): legacy and prehashed. */
    static const char k_mv_pub[] = "RWQf6LRCGA9i53mlYecO4IzT51TGPpvWucNSCh1CBM0QTaLn73Y7GFO3";
    static const char k_mv_pubfile[] =
        "untrusted comment: minisign public key E7620F1842B4E81F\n"
        "RWQf6LRCGA9i53mlYecO4IzT51TGPpvWucNSCh1CBM0QTaLn73Y7GFO3\n";
    static const char k_mv_legacy[] =
        "untrusted comment: signature from minisign secret key\n"
        "RWQf6LRCGA9i59SLOFxz6NxvASXDJeRtuZykwQepbDEGt87ig1BNpWaVWuNrm73YiIiJbq71Wi+dP9eKL8OC351vwIasSSbXxwA=\n"
        "trusted comment: timestamp:1555779966\tfile:test\n"
        "QtKMXWyYcwdpZAlPF7tE2ENJkRd1ujvKjlj1m9RtHTBnZPa5WKU5uWRs5GoP5M/VqE81QFuMKI5k/SfNQUaOAA==\n";
    static const char k_mv_prehashed[] =
        "untrusted comment: signature from minisign secret key\n"
        "RUQf6LRCGA9i559r3g7V1qNyJDApGip8MfqcadIgT9CuhV3EMhHoN1mGTkUidF/z7SrlQgXdy8ofjb7bNJJylDOocrCo8KLzZwo=\n"
        "trusted comment: timestamp:1556193335\tfile:test\n"
        "y/rUw2y8/hOUYjZU71eHp/Wo1KZ40fGy2VJEDl34XMJM+TX48Ss/17u3IvIfbVR1FkZZSNCisQbuQY+bHwhEBg==\n";
    /* Made by tools/release_sign.py from a fixed, test-only seed;
     * tools/tests/test_release_sign.py checks it makes this same text. */
    static const char k_py_pub[] = "RWRPV1RFU1QwMSVDuS/xCVURR2rcg2nbbdyTNmWhGXjdoUBO4QZsqVWd";
    static const char k_py_msg[] = "OpenOutwars release signing test vector\n";
    static const char k_py_sig[] =
        "untrusted comment: signature from OpenOutwars release key 313054534554574F\n"
        "RURPV1RFU1QwMdrknrIXc32UuJQ6NnUJwF8O7ccwlSdrDbrTd5bfMQrAHplNdtGSR5SFgEchtHzKiURmfPFOWQuU56pHYtommQQ=\n"
        "trusted comment: timestamp:1765800000\tfile:SHA256SUMS.txt\thashed\n"
        "bvhVFHmTkWs1icMMNSVE4uguj+fIYCUSPLN5oVf71BWsvZl9VvxCKZ1TN7tKA1UU41lUK+vi5SnpYgqJ1g7sDw==\n";
    static const char k_sums[] =
        "0b1a6e47c1f0a7d2b6c0e7f9a1d3c5b7e9f0a2c4d6e8f0a1b3c5d7e9f1a3b5c7  "
        "OpenOutwars-v0.2.0-linux-x64.tar.gz\n";
    static const char *const no_keys[1] = { NULL };
    ow_minisign_pubkey pk;
    ow_minisign_sig sig;
    char hex[17];
    char err[256];
    char good[512];
    char buf[1100];
    size_t i;
    size_t o;

    /* 1. Real minisign signatures. */
    OW_ASSERT_EQ_INT(ow_minisign_parse_pubkey(k_mv_pub, strlen(k_mv_pub), &pk), OW_SIG_OK);
    ow_minisign_key_id_hex(pk.key_id, hex);
    OW_ASSERT_STREQ(hex, "E7620F1842B4E81F");
    OW_ASSERT_EQ_INT(ow_minisign_parse_pubkey(k_mv_pubfile, strlen(k_mv_pubfile), &pk), OW_SIG_OK);
    OW_ASSERT_EQ_INT(ow_minisign_parse_sig(k_mv_prehashed, strlen(k_mv_prehashed), &sig), OW_SIG_OK);
    OW_ASSERT_EQ_INT(sig.prehashed, 1);
    OW_ASSERT_STREQ(sig.trusted_comment, "timestamp:1556193335\tfile:test");
    OW_ASSERT_EQ_INT(ow_minisign_verify(&pk, &sig, (const uint8_t *)"test", 4u, 0), OW_SIG_OK);
    OW_ASSERT_EQ_INT(ow_minisign_verify(&pk, &sig, (const uint8_t *)"Test", 4u, 0), OW_SIG_ERR_INVALID);
    OW_ASSERT_EQ_INT(ow_minisign_parse_sig(k_mv_legacy, strlen(k_mv_legacy), &sig), OW_SIG_OK);
    OW_ASSERT_EQ_INT(sig.prehashed, 0);
    OW_ASSERT_EQ_INT(ow_minisign_verify(&pk, &sig, (const uint8_t *)"test", 4u, 1), OW_SIG_OK);
    OW_ASSERT_EQ_INT(ow_minisign_verify(&pk, &sig, (const uint8_t *)"test", 4u, 0), OW_SIG_ERR_ALGORITHM);
    OW_ASSERT_EQ_INT(ow_minisign_verify(&pk, &sig, (const uint8_t *)"Test", 4u, 1), OW_SIG_ERR_INVALID);

    /* 2. What tools/release_sign.py writes verifies here. */
    OW_ASSERT_EQ_INT(ow_minisign_parse_pubkey(k_py_pub, strlen(k_py_pub), &pk), OW_SIG_OK);
    OW_ASSERT_EQ_INT(ow_minisign_parse_sig(k_py_sig, strlen(k_py_sig), &sig), OW_SIG_OK);
    OW_ASSERT_EQ_INT(ow_minisign_verify(&pk, &sig, (const uint8_t *)k_py_msg, strlen(k_py_msg), 0),
                     OW_SIG_OK);

    /* 3. Release checks against the trusted test key. */
    t_sign(&g_trusted, k_sums, strlen(k_sums), 0, T_TCOMMENT, good, sizeof(good));
    OW_ASSERT_EQ_INT(ow_release_verify_signed_file((const uint8_t *)k_sums, strlen(k_sums),
                                                   good, strlen(good), err, sizeof(err)), OW_SIG_OK);

    /* CRLF line ends and trailing blank lines are fine. */
    for (i = 0u, o = 0u; good[i] != '\0' && o + 3u < sizeof(buf); i++) {
        if (good[i] == '\n') buf[o++] = '\r';
        buf[o++] = good[i];
    }
    memcpy(buf + o, "\r\n\n", 4u);
    OW_ASSERT_EQ_INT(ow_release_verify_signed_file((const uint8_t *)k_sums, strlen(k_sums),
                                                   buf, strlen(buf), err, sizeof(err)), OW_SIG_OK);

    /* One changed byte in SHA256SUMS.txt. */
    {
        char tampered[sizeof(k_sums)];
        memcpy(tampered, k_sums, sizeof(k_sums));
        tampered[5] = (tampered[5] == '7') ? '8' : '7';
        OW_ASSERT_EQ_INT(ow_release_verify_signed_file((const uint8_t *)tampered, strlen(tampered),
                                                       good, strlen(good), err, sizeof(err)),
                         OW_SIG_ERR_INVALID);
        OW_ASSERT(strstr(err, "does not verify") != NULL);
    }

    /* An edited trusted comment fails the global signature. */
    {
        char *ts;
        memcpy(buf, good, strlen(good) + 1u);
        ts = strstr(buf, "timestamp:1765800000");
        OW_ASSERT(ts != NULL);
        ts[10] = '2';
        OW_ASSERT_EQ_INT(ow_release_verify_signed_file((const uint8_t *)k_sums, strlen(k_sums),
                                                       buf, strlen(buf), err, sizeof(err)),
                         OW_SIG_ERR_INVALID);
    }

    /* A key the client does not trust, and the same key relabelled with the trusted key id. */
    t_sign(&g_stranger, k_sums, strlen(k_sums), 0, T_TCOMMENT, buf, sizeof(buf));
    OW_ASSERT_EQ_INT(ow_release_verify_signed_file((const uint8_t *)k_sums, strlen(k_sums),
                                                   buf, strlen(buf), err, sizeof(err)),
                     OW_SIG_ERR_KEY_ID);
    OW_ASSERT(strstr(err, "does not trust") != NULL);
    {
        t_signer forged = g_stranger;
        memcpy(forged.key_id, g_trusted.key_id, sizeof(forged.key_id));
        t_sign(&forged, k_sums, strlen(k_sums), 0, T_TCOMMENT, buf, sizeof(buf));
        OW_ASSERT_EQ_INT(ow_release_verify_signed_file((const uint8_t *)k_sums, strlen(k_sums),
                                                       buf, strlen(buf), err, sizeof(err)),
                         OW_SIG_ERR_INVALID);
    }

    /* Legacy signatures are refused for releases. */
    t_sign(&g_trusted, k_sums, strlen(k_sums), 1, T_TCOMMENT, buf, sizeof(buf));
    OW_ASSERT_EQ_INT(ow_release_verify_signed_file((const uint8_t *)k_sums, strlen(k_sums),
                                                   buf, strlen(buf), err, sizeof(err)),
                     OW_SIG_ERR_ALGORITHM);

    /* Malformed signature text. */
    OW_ASSERT_EQ_INT(ow_release_verify_signed_file((const uint8_t *)k_sums, strlen(k_sums),
                                                   "not a signature", 15u, err, sizeof(err)),
                     OW_SIG_ERR_FORMAT);
    memcpy(buf, good, strlen(good));
    memcpy(buf + strlen(good), "extra line\n", sizeof("extra line\n"));
    OW_ASSERT_EQ_INT(ow_minisign_parse_sig(buf, strlen(buf), &sig), OW_SIG_ERR_FORMAT);
    memcpy(buf, good, strlen(good) + 1u);
    buf[40] = '\0';                                   /* a NUL inside the text */
    OW_ASSERT_EQ_INT(ow_minisign_parse_sig(buf, strlen(good), &sig), OW_SIG_ERR_FORMAT);
    {
        /* Non-canonical base64: set the unused low bits before the '=' padding. */
        static const char k_alpha[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        char *line2;
        char *pad;
        const char *pos;
        memcpy(buf, good, strlen(good) + 1u);
        line2 = strchr(buf, '\n') + 1;
        pad = strchr(line2, '=');
        OW_ASSERT(pad != NULL && pad > line2);
        pos = strchr(k_alpha, pad[-1]);
        OW_ASSERT(pos != NULL && ((pos - k_alpha) & 3) == 0);
        pad[-1] = pos[1];
        OW_ASSERT_EQ_INT(ow_minisign_parse_sig(buf, strlen(buf), &sig), OW_SIG_ERR_FORMAT);
    }
    OW_ASSERT_EQ_INT(ow_minisign_parse_pubkey("RWQf6LRCGA9i53ml", 16u, &pk), OW_SIG_ERR_FORMAT);

    /* No trusted key at all. */
    ow_release_sig_test_set_keys(no_keys, 0u);
    OW_ASSERT_EQ_INT(ow_release_verify_signed_file((const uint8_t *)k_sums, strlen(k_sums),
                                                   good, strlen(good), err, sizeof(err)),
                     OW_SIG_ERR_NO_KEYS);

    /* Every key built into this client parses. */
    ow_release_sig_test_set_keys(NULL, 0u);
    OW_ASSERT_EQ_U32((uint32_t)ow_release_key_bad_count(), 0u);
    ow_release_sig_test_set_keys(g_trusted_keys, 1u);

    printf("  PASS release signatures (real minisign vectors, release_sign.py vector, tampering, keys)\n");
}

int main(void)
{
    const char *env_tmp = getenv("OW_TEST_TEMP_DIR");
    char tmp_dir[512];

    if (env_tmp != NULL && env_tmp[0] != '\0') {
        snprintf(tmp_dir, sizeof(tmp_dir), "%s", env_tmp);
    } else {
        snprintf(tmp_dir, sizeof(tmp_dir), "/tmp/ow_test_updater");
    }
    rm_tree_test(tmp_dir, 0);
    mk_dir_one(tmp_dir);

    printf("[test_updater] Running OpenOutwars Client Auto-Updater security & E2E suite...\n");
    t_signers_init();
    test_release_signatures();
    test_semver_parse_and_compare();
    test_url_allowlist_and_redirects();
    test_json_and_asset_matching();
    test_sha256sums_parsing();
    test_archive_extraction_security(tmp_dir);
    test_e2e_mock_update_flows(tmp_dir);
#if !defined(_WIN32)
    test_macos_app_bundle_and_dedup(tmp_dir);
#endif
    test_config_and_net_disabled(tmp_dir);

    ow_release_sig_test_set_keys(NULL, 0u);
    rm_tree_test(tmp_dir, 0);
    OW_TEST_FINISH("phase4_updater");
}

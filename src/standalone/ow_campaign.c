#if !defined(_WIN32)
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

/* OpenOutwars Stage 2: Campaign (.CMP) Parser, Briefings & Progression Saves.
 *
 * Pure C11, 32-bit WASM safe, zero external dependencies.
 * Implements:
 *   - Exact 416-byte outwars.cmp binary parser (26 retail campaign records)
 *   - Case-insensitive campaign mission lookup (+ Instant Action ia01 support)
 *   - Atomic JSON save write + JSON/INI profile loader & platform config paths
 *   - Campaign progression & tech unlock advancement on mission victory
 *   - Retail briefing/accept/debrief/fail text loader over ow_vfs
 */

#include "standalone/ow_campaign.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#include <windows.h>
#define OW_CMP_MKDIR(p) _mkdir(p)
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#define OW_CMP_MKDIR(p) mkdir((p), 0755)
#endif

/* ---------------------------------------------------------------------------
 * Internal Helpers
 * --------------------------------------------------------------------------- */

static int32_t cmp_le32s(const uint8_t *p)
{
    uint32_t u = (uint32_t)p[0] |
                 ((uint32_t)p[1] << 8u) |
                 ((uint32_t)p[2] << 16u) |
                 ((uint32_t)p[3] << 24u);
    return (int32_t)u;
}

static void cmp_copy_fixed_str(char *dst, size_t dst_cap, const uint8_t *src, size_t src_len)
{
    size_t n = 0u;
    if (dst == NULL || dst_cap == 0u) return;
    while (n < src_len && n + 1u < dst_cap && src[n] != 0u) {
        dst[n] = (char)src[n];
        n++;
    }
    dst[n] = '\0';
}

static void cmp_copy_cstr(char *dst, size_t cap, const char *src)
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

static int cmp_ci_eq(const char *a, const char *b)
{
    if (a == NULL || b == NULL) return 0;
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return 0;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

/* Strip leading directory prefixes and trailing .mis/.txt extension into clean stem. */
static void cmp_extract_stem(const char *in, char *out, size_t out_cap)
{
    const char *base;
    const char *p;
    size_t len;

    if (out == NULL || out_cap == 0u) return;
    out[0] = '\0';
    if (in == NULL || in[0] == '\0') return;

    base = in;
    for (p = in; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    cmp_copy_cstr(out, out_cap, base);
    len = strlen(out);
    if (len >= 4u) {
        const char *ext = out + (len - 4u);
        if (cmp_ci_eq(ext, ".mis") || cmp_ci_eq(ext, ".txt")) {
            out[len - 4u] = '\0';
        }
    }
}

static int cmp_mkdirs_for_file(const char *file_path)
{
    char buf[OW_PHASE3_PATH_CAP];
    size_t i, len;

    if (file_path == NULL || file_path[0] == '\0') return -1;
    len = strlen(file_path);
    if (len >= sizeof(buf)) return -1;
    memcpy(buf, file_path, len + 1u);
    for (i = 1u; i < len; i++) {
        if (buf[i] == '/' || buf[i] == '\\') {
            char saved = buf[i];
            if (i == 2u && buf[1] == ':') {
                continue; /* Windows drive root e.g. C:\ */
            }
            buf[i] = '\0';
            (void)OW_CMP_MKDIR(buf);
            buf[i] = saved;
        }
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * 1. Binary outwars.cmp Parser & Mission Lookup
 * --------------------------------------------------------------------------- */

int ow_cmp_parse(const uint8_t *data, size_t size, ow_cmp_campaign *out)
{
    size_t count, i;

    if (out != NULL) {
        memset(out, 0, sizeof(*out));
    }
    if (data == NULL || out == NULL) {
        return -1;
    }
    if (size < OW_CMP_RECORD_BYTES || (size % OW_CMP_RECORD_BYTES) != 0u) {
        return -1;
    }

    count = size / OW_CMP_RECORD_BYTES;
    if (count == 0u || count > OW_CMP_MAX_MISSIONS) {
        return -1;
    }

    for (i = 0u; i < count; i++) {
        const uint8_t *src = data + i * OW_CMP_RECORD_BYTES;
        ow_cmp_record *rec = &out->records[i];
        uint32_t j;

        cmp_copy_fixed_str(rec->mission_name, sizeof(rec->mission_name), src + 0x000u, 64u);
        rec->disc_number = cmp_le32s(src + 0x040u);
        cmp_copy_fixed_str(rec->world_pcx, sizeof(rec->world_pcx), src + 0x044u, 64u);
        cmp_copy_fixed_str(rec->mission_pcx, sizeof(rec->mission_pcx), src + 0x084u, 64u);

        for (j = 0u; j < OW_CMP_PARAM_COUNT; j++) {
            rec->params[j] = cmp_le32s(src + 0x0C4u + (size_t)j * 4u);
        }
        for (j = 0u; j < OW_CMP_MOVIE_SLOTS; j++) {
            const uint8_t *slot = src + 0x0DCu + (size_t)j * OW_CMP_MOVIE_BYTES;
            cmp_copy_fixed_str(rec->movies[j], OW_CMP_MOVIE_NAME_CAP, slot, OW_CMP_MOVIE_NAME_CAP);
            rec->movies[j][OW_CMP_MOVIE_NAME_CAP] = (char)slot[OW_CMP_MOVIE_NAME_CAP];
        }
        rec->pad_byte = src[0x19Fu];

        if (rec->mission_name[0] == '\0') {
            memset(out, 0, sizeof(*out));
            return -1;
        }
    }

    out->count = (uint32_t)count;
    return 0;
}

int ow_cmp_load_vfs(const ow_vfs *vfs, const char *rel_path, ow_cmp_campaign *out)
{
    const char *path = (rel_path != NULL && rel_path[0] != '\0') ? rel_path : "outwars.cmp";
    uint8_t *buf = NULL;
    size_t size = 0u;
    int rc;

    if (out != NULL) {
        memset(out, 0, sizeof(*out));
    }
    if (vfs == NULL || out == NULL) {
        return -1;
    }
    if (ow_vfs_read_all(vfs, path, &buf, &size) != OW_VFS_OK) {
        return -1;
    }
    rc = ow_cmp_parse(buf, size, out);
    ow_vfs_free(buf);
    return rc;
}

const ow_cmp_record *ow_cmp_find(const ow_cmp_campaign *cmp, const char *mission_name,
                                 uint32_t *out_index)
{
    char want[128];
    uint32_t i;

    if (out_index != NULL) *out_index = 0u;
    if (cmp == NULL || mission_name == NULL || mission_name[0] == '\0') {
        return NULL;
    }
    cmp_extract_stem(mission_name, want, sizeof(want));
    if (want[0] == '\0') {
        return NULL;
    }

    for (i = 0u; i < cmp->count && i < OW_CMP_MAX_MISSIONS; i++) {
        char rec_stem[128];
        cmp_extract_stem(cmp->records[i].mission_name, rec_stem, sizeof(rec_stem));
        if (cmp_ci_eq(rec_stem, want)) {
            if (out_index != NULL) *out_index = i;
            return &cmp->records[i];
        }
    }
    return NULL;
}

/* ---------------------------------------------------------------------------
 * 2. Campaign Profile Defaults, Progression & Platform Paths
 * --------------------------------------------------------------------------- */

void ow_campaign_save_defaults(ow_campaign_save *save, const char *profile_name)
{
    if (save == NULL) return;
    memset(save, 0, sizeof(*save));
    cmp_copy_cstr(save->profile_name, sizeof(save->profile_name),
                  (profile_name != NULL && profile_name[0] != '\0') ? profile_name : "Pilot");
    save->current_mission = 0u;
    save->unlocked_tech   = 0u;
    save->suit_class      = 1; /* PA-9 Scout */
    save->gender          = 0;
    save->squadmates[0]   = -1;
    save->squadmates[1]   = -1;
    save->squadmates[2]   = -1;
    save->difficulty      = 1; /* Normal */
}

static void cmp_clamp_save(ow_campaign_save *s)
{
    if (s->profile_name[0] == '\0') {
        cmp_copy_cstr(s->profile_name, sizeof(s->profile_name), "Pilot");
    }
    if (s->current_mission >= OW_CMP_MAX_MISSIONS) {
        s->current_mission = OW_CMP_MAX_MISSIONS - 1u;
    }
    if (s->unlocked_tech > 4u) s->unlocked_tech = 4u;
    if (s->suit_class < 0) s->suit_class = 0;
    if (s->suit_class > 4) s->suit_class = 4;
    s->gender = s->gender ? 1 : 0;
    if (s->difficulty < 0) s->difficulty = 0;
    if (s->difficulty > 2) s->difficulty = 2;
}

int ow_campaign_advance_on_victory(ow_campaign_save *save, const ow_cmp_campaign *cmp,
                                   uint32_t mission_idx, int32_t score)
{
    uint32_t count;
    uint32_t next_idx;

    if (save == NULL || mission_idx >= OW_CMP_MAX_MISSIONS) {
        return -1;
    }

    count = (cmp != NULL && cmp->count > 0u && cmp->count <= OW_CMP_MAX_MISSIONS)
          ? cmp->count : 26u;
    if (mission_idx >= count) {
        return -1;
    }

    save->completed_mask |= (1u << mission_idx);
    if (score > save->mission_scores[mission_idx]) {
        save->mission_scores[mission_idx] = score;
    }

    next_idx = (mission_idx + 1u < count) ? (mission_idx + 1u) : mission_idx;
    if (next_idx > save->current_mission) {
        save->custom_loadout = 0;
        save->current_mission = next_idx;
    }

    if (cmp != NULL) {
        int32_t t_cur  = cmp->records[mission_idx].params[4];
        int32_t t_next = cmp->records[next_idx].params[4];
        int32_t best_t = (t_next > t_cur) ? t_next : t_cur;
        if (best_t > 4) best_t = 4;
        if (best_t > 0 && (uint32_t)best_t > save->unlocked_tech) {
            save->unlocked_tech = (uint32_t)best_t;
        }
    }

    cmp_clamp_save(save);
    return (int)next_idx;
}

int ow_campaign_default_save_path(const char *profile_name, char *out_path, size_t out_cap)
{
    char slug[64];
    size_t si = 0u;
    const char *src = (profile_name != NULL && profile_name[0] != '\0') ? profile_name : "pilot";
    int n;

    if (out_path == NULL || out_cap < 16u) {
        return -1;
    }
    out_path[0] = '\0';

    while (*src != '\0' && si + 1u < sizeof(slug)) {
        unsigned char c = (unsigned char)*src++;
        if (isalnum(c) || c == '_' || c == '-') {
            slug[si++] = (char)tolower(c);
        } else if (c == ' ') {
            slug[si++] = '_';
        }
    }
    slug[si] = '\0';
    if (slug[0] == '\0') {
        cmp_copy_cstr(slug, sizeof(slug), "pilot");
    }

#if defined(__EMSCRIPTEN__)
    n = snprintf(out_path, out_cap, "/save/%s.json", slug);
#elif defined(_WIN32)
    {
        const char *appdata = getenv("APPDATA");
        if (appdata != NULL && appdata[0] != '\0') {
            n = snprintf(out_path, out_cap, "%s/OpenOutwars/saves/%s.json", appdata, slug);
        } else {
            const char *prof = getenv("USERPROFILE");
            if (prof != NULL && prof[0] != '\0') {
                n = snprintf(out_path, out_cap, "%s/OpenOutwars/saves/%s.json", prof, slug);
            } else {
                n = snprintf(out_path, out_cap, "./%s.json", slug);
            }
        }
    }
#elif defined(__APPLE__)
    {
        const char *home = getenv("HOME");
        if (home != NULL && home[0] != '\0') {
            n = snprintf(out_path, out_cap,
                         "%s/Library/Application Support/OpenOutwars/saves/%s.json",
                         home, slug);
        } else {
            n = snprintf(out_path, out_cap, "/tmp/openoutwars_%s.json", slug);
        }
    }
#else
    {
        const char *xdg = getenv("XDG_CONFIG_HOME");
        const char *home = getenv("HOME");
        if (xdg != NULL && xdg[0] != '\0') {
            n = snprintf(out_path, out_cap, "%s/openoutwars/saves/%s.json", xdg, slug);
        } else if (home != NULL && home[0] != '\0') {
            n = snprintf(out_path, out_cap, "%s/.config/openoutwars/saves/%s.json", home, slug);
        } else {
            n = snprintf(out_path, out_cap, "/tmp/openoutwars_%s.json", slug);
        }
    }
#endif

    if (n < 0 || (size_t)n >= out_cap) {
        out_path[0] = '\0';
        return -1;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * 3. Atomic JSON Save Writer & JSON/INI Save Loader
 * --------------------------------------------------------------------------- */

static int cmp_format_save_json(const ow_campaign_save *save, char *out, size_t cap, size_t *out_len)
{
    size_t pos = 0u;
    const unsigned char *p;
    uint32_t i;
    int n;

    if (save == NULL || out == NULL || cap < 64u) return -1;
    n = snprintf(out + pos, cap - pos,
                 "{\n  \"format\": \"openoutwars_campaign_v1\",\n  \"profile_name\": \"");
    if (n < 0 || (size_t)n >= cap - pos) return -1;
    pos += (size_t)n;

    p = (const unsigned char *)save->profile_name;
    while (*p != '\0') {
        unsigned char c = *p++;
        if (c == '"')       n = snprintf(out + pos, cap - pos, "\\\"");
        else if (c == '\\') n = snprintf(out + pos, cap - pos, "\\\\");
        else if (c == '\n') n = snprintf(out + pos, cap - pos, "\\n");
        else if (c == '\r') n = snprintf(out + pos, cap - pos, "\\r");
        else if (c == '\t') n = snprintf(out + pos, cap - pos, "\\t");
        else if (c < 0x20u) n = snprintf(out + pos, cap - pos, "\\u%04x", (unsigned)c);
        else                n = snprintf(out + pos, cap - pos, "%c", (int)c);
        if (n < 0 || (size_t)n >= cap - pos) return -1;
        pos += (size_t)n;
    }

    n = snprintf(out + pos, cap - pos,
                 "\",\n  \"current_mission\": %u,\n"
                 "  \"unlocked_tech\": %u,\n"
                 "  \"custom_loadout\": %d,\n"
                 "  \"suit_class\": %d,\n"
                 "  \"gender\": %d,\n"
                 "  \"weapons\": [%d, %d, %d, %d, %d],\n"
                 "  \"squadmates\": [%d, %d, %d],\n"
                 "  \"difficulty\": %d,\n"
                 "  \"completed_mask\": %u,\n"
                 "  \"mission_scores\": [",
                 (unsigned)save->current_mission,
                 (unsigned)save->unlocked_tech,
                 save->custom_loadout ? 1 : 0,
                 (int)save->suit_class,
                 (int)save->gender,
                 (int)save->weapons[0], (int)save->weapons[1], (int)save->weapons[2],
                 (int)save->weapons[3], (int)save->weapons[4],
                 (int)save->squadmates[0], (int)save->squadmates[1], (int)save->squadmates[2],
                 (int)save->difficulty,
                 (unsigned)save->completed_mask);
    if (n < 0 || (size_t)n >= cap - pos) return -1;
    pos += (size_t)n;

    for (i = 0u; i < OW_CMP_MAX_MISSIONS; i++) {
        n = snprintf(out + pos, cap - pos, "%s%d", (i > 0u) ? ", " : "", (int)save->mission_scores[i]);
        if (n < 0 || (size_t)n >= cap - pos) return -1;
        pos += (size_t)n;
    }

    n = snprintf(out + pos, cap - pos,
                 "],\n  \"total_kills\": %u,\n"
                 "  \"total_playtime_s\": %u\n}\n",
                 (unsigned)save->total_kills,
                 (unsigned)save->total_playtime_s);
    if (n < 0 || (size_t)n >= cap - pos) return -1;
    pos += (size_t)n;

    if (out_len != NULL) *out_len = pos;
    return 0;
}

int ow_campaign_save_write(const char *path, const ow_campaign_save *save)
{
    static uint32_t s_tmp_seq = 0u;
    char json_buf[4096];
    size_t json_len = 0u;
    char tmp_path[OW_PHASE3_PATH_CAP + 48];
    size_t path_len;
    unsigned int attempt;

    if (path == NULL || path[0] == '\0' || save == NULL) {
        return -1;
    }
    path_len = strlen(path);
    if (path_len >= OW_PHASE3_PATH_CAP) {
        return -1;
    }
    if (cmp_format_save_json(save, json_buf, sizeof(json_buf), &json_len) != 0) {
        return -1;
    }
    if (cmp_mkdirs_for_file(path) != 0) {
        return -1;
    }

#if defined(_WIN32)
    {
        DWORD attrs = GetFileAttributesA(path);
        HANDLE h = INVALID_HANDLE_VALUE;
        DWORD written = 0u;
        DWORD pid = GetCurrentProcessId();

        if (attrs != INVALID_FILE_ATTRIBUTES &&
            (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) {
            return -1;
        }
        for (attempt = 0u; attempt < 64u; attempt++) {
            uint32_t seq = ++s_tmp_seq;
            int tn = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.%lu.%u",
                              path, (unsigned long)pid, (unsigned)seq);
            if (tn < 0 || (size_t)tn >= sizeof(tmp_path)) return -1;
            h = CreateFileA(tmp_path, GENERIC_WRITE, 0u, NULL,
                            CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
            if (h != INVALID_HANDLE_VALUE) break;
            if (GetLastError() != ERROR_FILE_EXISTS) return -1;
        }
        if (h == INVALID_HANDLE_VALUE) return -1;
        if (!WriteFile(h, json_buf, (DWORD)json_len, &written, NULL) ||
            written != (DWORD)json_len || !FlushFileBuffers(h)) {
            CloseHandle(h);
            DeleteFileA(tmp_path);
            return -1;
        }
        CloseHandle(h);
        if (!MoveFileExA(tmp_path, path,
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            DeleteFileA(tmp_path);
            return -1;
        }
        return 0;
    }
#else
    {
        struct stat st;
        int fd = -1;
        int flags = O_WRONLY | O_CREAT | O_EXCL;
        size_t off = 0u;
        unsigned long pid = (unsigned long)getpid();

#if defined(O_NOFOLLOW)
        flags |= O_NOFOLLOW;
#endif
        /* Refuse to overwrite an existing symlink target */
        if (lstat(path, &st) == 0 && S_ISLNK(st.st_mode)) {
            return -1;
        }

        for (attempt = 0u; attempt < 64u; attempt++) {
            uint32_t seq = ++s_tmp_seq;
            int tn = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.%lu.%u",
                              path, pid, (unsigned)seq);
            if (tn < 0 || (size_t)tn >= sizeof(tmp_path)) return -1;
            fd = open(tmp_path, flags, (mode_t)0600);
            if (fd >= 0) break;
            if (errno != EEXIST) return -1;
        }
        if (fd < 0) return -1;

        while (off < json_len) {
            ssize_t w = write(fd, json_buf + off, json_len - off);
            if (w <= 0) {
                if (w < 0 && errno == EINTR) continue;
                close(fd);
                (void)unlink(tmp_path);
                return -1;
            }
            off += (size_t)w;
        }

#if !defined(__EMSCRIPTEN__)
        if (fsync(fd) != 0) {
            close(fd);
            (void)unlink(tmp_path);
            return -1;
        }
#endif
        if (close(fd) != 0) {
            (void)unlink(tmp_path);
            return -1;
        }

        /* Re-verify target wasn't swapped to a symlink before atomic replace */
        if (lstat(path, &st) == 0 && S_ISLNK(st.st_mode)) {
            (void)unlink(tmp_path);
            return -1;
        }
        if (rename(tmp_path, path) != 0) {
            (void)unlink(tmp_path);
            return -1;
        }
        return 0;
    }
#endif
}

/* Compact bounded JSON cursor for save loading */
typedef struct cmp_jcur {
    const char *s;
    size_t      len;
    size_t      pos;
} cmp_jcur;

static void jc_ws(cmp_jcur *c)
{
    while (c->pos < c->len &&
           (c->s[c->pos] == ' ' || c->s[c->pos] == '\t' ||
            c->s[c->pos] == '\r' || c->s[c->pos] == '\n')) {
        c->pos++;
    }
}

static int jc_parse_str(cmp_jcur *c, char *out, size_t cap)
{
    size_t o = 0u;
    jc_ws(c);
    if (c->pos >= c->len || c->s[c->pos] != '"') return -1;
    c->pos++;
    while (c->pos < c->len && c->s[c->pos] != '"') {
        char ch = c->s[c->pos++];
        if (ch == '\\') {
            if (c->pos >= c->len) return -1;
            ch = c->s[c->pos++];
            if (ch == 'n') ch = '\n';
            else if (ch == 'r') ch = '\r';
            else if (ch == 't') ch = '\t';
            else if (ch == 'u') {
                unsigned int code = 0u;
                int k;
                if (c->pos + 4u > c->len) return -1;
                for (k = 0; k < 4; k++) {
                    char h = c->s[c->pos++];
                    code <<= 4u;
                    if (h >= '0' && h <= '9') code |= (unsigned int)(h - '0');
                    else if (h >= 'a' && h <= 'f') code |= (unsigned int)(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') code |= (unsigned int)(h - 'A' + 10);
                    else return -1;
                }
                ch = (code > 0u && code < 128u) ? (char)code : '?';
            }
        }
        if (out != NULL && cap > 0u && o + 1u < cap) {
            out[o++] = ch;
        }
    }
    if (c->pos >= c->len || c->s[c->pos] != '"') return -1;
    c->pos++;
    if (out != NULL && cap > 0u) out[o] = '\0';
    return 0;
}

static int jc_parse_i64(cmp_jcur *c, int64_t *out)
{
    char num[64];
    size_t n = 0u;
    char *endp = NULL;
    long long v;

    jc_ws(c);
    if (c->pos >= c->len) return -1;
    while (c->pos < c->len && n + 1u < sizeof(num)) {
        char ch = c->s[c->pos];
        if ((ch >= '0' && ch <= '9') || ch == '-' || ch == '+') {
            num[n++] = ch;
            c->pos++;
        } else {
            break;
        }
    }
    if (n == 0u) return -1;
    num[n] = '\0';
    errno = 0;
    v = strtoll(num, &endp, 10);
    if (errno != 0 || endp == num || *endp != '\0') return -1;
    *out = (int64_t)v;
    return 0;
}

static int jc_parse_i32_array(cmp_jcur *c, int32_t *arr, uint32_t max_elems)
{
    uint32_t idx = 0u;
    jc_ws(c);
    if (c->pos >= c->len || c->s[c->pos] != '[') return -1;
    c->pos++;
    jc_ws(c);
    if (c->pos < c->len && c->s[c->pos] == ']') {
        c->pos++;
        return 0;
    }
    while (c->pos < c->len) {
        int64_t v = 0;
        if (jc_parse_i64(c, &v) != 0) return -1;
        if (v < (int64_t)INT32_MIN || v > (int64_t)INT32_MAX) return -1;
        if (idx < max_elems) {
            arr[idx] = (int32_t)v;
        }
        idx++;
        jc_ws(c);
        if (c->pos < c->len && c->s[c->pos] == ',') {
            c->pos++;
            continue;
        }
        if (c->pos < c->len && c->s[c->pos] == ']') {
            c->pos++;
            return 0;
        }
        return -1;
    }
    return -1;
}

static int jc_skip_value(cmp_jcur *c, int depth)
{
    if (depth > 16) return -1;
    jc_ws(c);
    if (c->pos >= c->len) return -1;

    if (c->s[c->pos] == '"') {
        return jc_parse_str(c, NULL, 0u);
    }
    if (c->s[c->pos] == '{') {
        c->pos++;
        jc_ws(c);
        if (c->pos < c->len && c->s[c->pos] == '}') { c->pos++; return 0; }
        while (c->pos < c->len) {
            if (jc_parse_str(c, NULL, 0u) != 0) return -1;
            jc_ws(c);
            if (c->pos >= c->len || c->s[c->pos] != ':') return -1;
            c->pos++;
            if (jc_skip_value(c, depth + 1) != 0) return -1;
            jc_ws(c);
            if (c->pos < c->len && c->s[c->pos] == ',') { c->pos++; continue; }
            if (c->pos < c->len && c->s[c->pos] == '}') { c->pos++; return 0; }
            return -1;
        }
        return -1;
    }
    if (c->s[c->pos] == '[') {
        c->pos++;
        jc_ws(c);
        if (c->pos < c->len && c->s[c->pos] == ']') { c->pos++; return 0; }
        while (c->pos < c->len) {
            if (jc_skip_value(c, depth + 1) != 0) return -1;
            jc_ws(c);
            if (c->pos < c->len && c->s[c->pos] == ',') { c->pos++; continue; }
            if (c->pos < c->len && c->s[c->pos] == ']') { c->pos++; return 0; }
            return -1;
        }
        return -1;
    }
    /* Strict primitive: true, false, null, or valid JSON number */
    if (c->pos + 4u <= c->len && memcmp(c->s + c->pos, "true", 4u) == 0) {
        c->pos += 4u;
        return 0;
    }
    if (c->pos + 5u <= c->len && memcmp(c->s + c->pos, "false", 5u) == 0) {
        c->pos += 5u;
        return 0;
    }
    if (c->pos + 4u <= c->len && memcmp(c->s + c->pos, "null", 4u) == 0) {
        c->pos += 4u;
        return 0;
    }
    {
        size_t start = c->pos;
        if (c->pos < c->len && c->s[c->pos] == '-') c->pos++;
        if (c->pos >= c->len || !(c->s[c->pos] >= '0' && c->s[c->pos] <= '9')) {
            return -1;
        }
        while (c->pos < c->len && c->s[c->pos] >= '0' && c->s[c->pos] <= '9') c->pos++;
        if (c->pos < c->len && c->s[c->pos] == '.') {
            c->pos++;
            if (c->pos >= c->len || !(c->s[c->pos] >= '0' && c->s[c->pos] <= '9')) return -1;
            while (c->pos < c->len && c->s[c->pos] >= '0' && c->s[c->pos] <= '9') c->pos++;
        }
        if (c->pos < c->len && (c->s[c->pos] == 'e' || c->s[c->pos] == 'E')) {
            c->pos++;
            if (c->pos < c->len && (c->s[c->pos] == '+' || c->s[c->pos] == '-')) c->pos++;
            if (c->pos >= c->len || !(c->s[c->pos] >= '0' && c->s[c->pos] <= '9')) return -1;
            while (c->pos < c->len && c->s[c->pos] >= '0' && c->s[c->pos] <= '9') c->pos++;
        }
        return (c->pos > start) ? 0 : -1;
    }
}

static int cmp_load_json(const char *buf, size_t len, ow_campaign_save *out)
{
    cmp_jcur c;
    int seen_known = 0;

    c.s   = buf;
    c.len = len;
    c.pos = 0u;

    jc_ws(&c);
    if (c.pos >= c.len || c.s[c.pos] != '{') return -1;
    c.pos++;
    jc_ws(&c);
    if (c.pos < c.len && c.s[c.pos] == '}') {
        return -1; /* Empty object is not a valid campaign save */
    }

    while (c.pos < c.len) {
        char key[64];
        int64_t iv = 0;

        if (jc_parse_str(&c, key, sizeof(key)) != 0) return -1;
        jc_ws(&c);
        if (c.pos >= c.len || c.s[c.pos] != ':') return -1;
        c.pos++;

        if (strcmp(key, "profile_name") == 0) {
            if (jc_parse_str(&c, out->profile_name, sizeof(out->profile_name)) != 0) return -1;
            seen_known = 1;
        } else if (strcmp(key, "current_mission") == 0) {
            if (jc_parse_i64(&c, &iv) != 0 || iv < 0 || iv > (int64_t)UINT32_MAX) return -1;
            out->current_mission = (uint32_t)iv;
            seen_known = 1;
        } else if (strcmp(key, "unlocked_tech") == 0) {
            if (jc_parse_i64(&c, &iv) != 0 || iv < 0 || iv > (int64_t)UINT32_MAX) return -1;
            out->unlocked_tech = (uint32_t)iv;
            seen_known = 1;
        } else if (strcmp(key, "custom_loadout") == 0) {
            if (jc_parse_i64(&c, &iv) != 0 || (iv != 0 && iv != 1)) return -1;
            out->custom_loadout = (int32_t)iv;
        } else if (strcmp(key, "suit_class") == 0) {
            if (jc_parse_i64(&c, &iv) != 0 || iv < (int64_t)INT32_MIN || iv > (int64_t)INT32_MAX) return -1;
            out->suit_class = (int32_t)iv;
            seen_known = 1;
        } else if (strcmp(key, "gender") == 0) {
            if (jc_parse_i64(&c, &iv) != 0 || iv < (int64_t)INT32_MIN || iv > (int64_t)INT32_MAX) return -1;
            out->gender = (int32_t)iv;
            seen_known = 1;
        } else if (strcmp(key, "difficulty") == 0) {
            if (jc_parse_i64(&c, &iv) != 0 || iv < (int64_t)INT32_MIN || iv > (int64_t)INT32_MAX) return -1;
            out->difficulty = (int32_t)iv;
            seen_known = 1;
        } else if (strcmp(key, "completed_mask") == 0) {
            if (jc_parse_i64(&c, &iv) != 0 || iv < 0 || iv > (int64_t)UINT32_MAX) return -1;
            out->completed_mask = (uint32_t)iv;
            seen_known = 1;
        } else if (strcmp(key, "total_kills") == 0) {
            if (jc_parse_i64(&c, &iv) != 0 || iv < 0 || iv > (int64_t)UINT32_MAX) return -1;
            out->total_kills = (uint32_t)iv;
            seen_known = 1;
        } else if (strcmp(key, "total_playtime_s") == 0) {
            if (jc_parse_i64(&c, &iv) != 0 || iv < 0 || iv > (int64_t)UINT32_MAX) return -1;
            out->total_playtime_s = (uint32_t)iv;
            seen_known = 1;
        } else if (strcmp(key, "weapons") == 0) {
            if (jc_parse_i32_array(&c, out->weapons, 5u) != 0) return -1;
            seen_known = 1;
        } else if (strcmp(key, "squadmates") == 0) {
            if (jc_parse_i32_array(&c, out->squadmates, 3u) != 0) return -1;
            seen_known = 1;
        } else if (strcmp(key, "mission_scores") == 0) {
            if (jc_parse_i32_array(&c, out->mission_scores, OW_CMP_MAX_MISSIONS) != 0) return -1;
            seen_known = 1;
        } else {
            if (jc_skip_value(&c, 0) != 0) return -1;
        }

        jc_ws(&c);
        if (c.pos < c.len && c.s[c.pos] == ',') {
            c.pos++;
            continue;
        }
        if (c.pos < c.len && c.s[c.pos] == '}') {
            c.pos++;
            jc_ws(&c);
            if (c.pos != c.len) return -1;
            return seen_known ? 0 : -1;
        }
        return -1;
    }
    return -1;
}

static int cmp_parse_strict_u32(const char *s, uint32_t *out)
{
    char *endp = NULL;
    unsigned long long v;
    if (s == NULL || s[0] == '\0' || s[0] == '-') return -1;
    errno = 0;
    v = strtoull(s, &endp, 0);
    if (errno != 0 || endp == s || *endp != '\0' || v > (unsigned long long)UINT32_MAX) {
        return -1;
    }
    *out = (uint32_t)v;
    return 0;
}

static int cmp_parse_strict_i32(const char *s, int32_t *out)
{
    char *endp = NULL;
    long long v;
    if (s == NULL || s[0] == '\0') return -1;
    errno = 0;
    v = strtoll(s, &endp, 0);
    if (errno != 0 || endp == s || *endp != '\0' ||
        v < (long long)INT32_MIN || v > (long long)INT32_MAX) {
        return -1;
    }
    *out = (int32_t)v;
    return 0;
}

static void cmp_parse_csv_i32(const char *val, int32_t *arr, uint32_t max_elems)
{
    uint32_t idx = 0u;
    const char *p = val;
    while (*p != '\0' && idx < max_elems) {
        char *endp = NULL;
        long long v;
        while (*p == ' ' || *p == '\t' || *p == ',') p++;
        if (*p == '\0') break;
        errno = 0;
        v = strtoll(p, &endp, 0);
        if (errno != 0 || endp == p || v < (long long)INT32_MIN || v > (long long)INT32_MAX) break;
        arr[idx++] = (int32_t)v;
        p = endp;
    }
}

static int cmp_load_ini(const char *buf, size_t len, ow_campaign_save *out)
{
    size_t pos = 0u;
    int seen_known = 0;

    while (pos < len) {
        char line[512];
        size_t l = 0u;
        char *eq, *k, *v, *end;
        uint32_t uv = 0u;
        int32_t iv = 0;

        while (pos < len && buf[pos] != '\n') {
            if (buf[pos] != '\r' && l + 1u < sizeof(line)) {
                line[l++] = buf[pos];
            }
            pos++;
        }
        if (pos < len && buf[pos] == '\n') pos++;
        line[l] = '\0';

        k = line;
        while (*k == ' ' || *k == '\t') k++;
        if (*k == '\0' || *k == ';' || *k == '#' || *k == '[') continue;

        eq = strchr(k, '=');
        if (eq == NULL) continue;
        *eq = '\0';
        end = eq;
        while (end > k && (end[-1] == ' ' || end[-1] == '\t')) {
            *--end = '\0';
        }
        v = eq + 1;
        while (*v == ' ' || *v == '\t') v++;
        end = v + strlen(v);
        while (end > v && (end[-1] == ' ' || end[-1] == '\t')) {
            *--end = '\0';
        }

        if (cmp_ci_eq(k, "profile_name")) {
            cmp_copy_cstr(out->profile_name, sizeof(out->profile_name), v);
            seen_known = 1;
        } else if (cmp_ci_eq(k, "current_mission")) {
            if (cmp_parse_strict_u32(v, &uv) != 0) return -1;
            out->current_mission = uv;
            seen_known = 1;
        } else if (cmp_ci_eq(k, "unlocked_tech")) {
            if (cmp_parse_strict_u32(v, &uv) != 0) return -1;
            out->unlocked_tech = uv;
            seen_known = 1;
        } else if (cmp_ci_eq(k, "custom_loadout")) {
            if (cmp_parse_strict_u32(v, &uv) != 0 || uv > 1) return -1;
            out->custom_loadout = (int32_t)uv;
        } else if (cmp_ci_eq(k, "suit_class")) {
            if (cmp_parse_strict_i32(v, &iv) != 0) return -1;
            out->suit_class = iv;
            seen_known = 1;
        } else if (cmp_ci_eq(k, "gender")) {
            if (cmp_parse_strict_i32(v, &iv) != 0) return -1;
            out->gender = iv;
            seen_known = 1;
        } else if (cmp_ci_eq(k, "difficulty")) {
            if (cmp_parse_strict_i32(v, &iv) != 0) return -1;
            out->difficulty = iv;
            seen_known = 1;
        } else if (cmp_ci_eq(k, "completed_mask")) {
            if (cmp_parse_strict_u32(v, &uv) != 0) return -1;
            out->completed_mask = uv;
            seen_known = 1;
        } else if (cmp_ci_eq(k, "total_kills")) {
            if (cmp_parse_strict_u32(v, &uv) != 0) return -1;
            out->total_kills = uv;
            seen_known = 1;
        } else if (cmp_ci_eq(k, "total_playtime_s")) {
            if (cmp_parse_strict_u32(v, &uv) != 0) return -1;
            out->total_playtime_s = uv;
            seen_known = 1;
        } else if (cmp_ci_eq(k, "weapons")) {
            cmp_parse_csv_i32(v, out->weapons, 5u);
            seen_known = 1;
        } else if (cmp_ci_eq(k, "squadmates")) {
            cmp_parse_csv_i32(v, out->squadmates, 3u);
            seen_known = 1;
        } else if (cmp_ci_eq(k, "mission_scores")) {
            cmp_parse_csv_i32(v, out->mission_scores, OW_CMP_MAX_MISSIONS);
            seen_known = 1;
        }
    }
    return seen_known ? 0 : -1;
}

int ow_campaign_save_load(const char *path, ow_campaign_save *out_save)
{
    FILE *fp;
    long sz_l;
    size_t sz, nread, start = 0u;
    char *buf;
    int rc;

    if (out_save != NULL) {
        ow_campaign_save_defaults(out_save, "Pilot");
    }
    if (path == NULL || path[0] == '\0' || out_save == NULL) {
        return -1;
    }

    fp = fopen(path, "rb");
    if (fp == NULL) {
        return -1;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return -1;
    }
    sz_l = ftell(fp);
    if (sz_l <= 0 || sz_l > 262144L) {
        fclose(fp);
        return -1;
    }
    if (fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return -1;
    }
    sz = (size_t)sz_l;
    buf = (char *)malloc(sz + 1u);
    if (buf == NULL) {
        fclose(fp);
        return -1;
    }
    nread = fread(buf, 1u, sz, fp);
    fclose(fp);
    if (nread != sz) {
        free(buf);
        return -1;
    }
    buf[sz] = '\0';

    /* Skip optional UTF-8 BOM + whitespace */
    if (sz >= 3u && (unsigned char)buf[0] == 0xEFu &&
        (unsigned char)buf[1] == 0xBBu && (unsigned char)buf[2] == 0xBFu) {
        start = 3u;
    }
    while (start < sz && (buf[start] == ' ' || buf[start] == '\t' ||
                          buf[start] == '\r' || buf[start] == '\n')) {
        start++;
    }

    if (start < sz && buf[start] == '{') {
        rc = cmp_load_json(buf + start, sz - start, out_save);
    } else {
        rc = cmp_load_ini(buf + start, sz - start, out_save);
    }

    free(buf);
    if (rc != 0) {
        ow_campaign_save_defaults(out_save, "Pilot");
        return -1;
    }
    cmp_clamp_save(out_save);
    return 0;
}

/* ---------------------------------------------------------------------------
 * 4. Mission Briefing / Accept / Debrief / Fail Text Loader (ow_vfs)
 * --------------------------------------------------------------------------- */

static int cmp_try_read_text(const ow_vfs *vfs, const char *rel_path,
                             char *buf, size_t cap)
{
    uint8_t *raw = NULL;
    size_t sz = 0u;
    size_t copy_n;

    if (ow_vfs_read_all(vfs, rel_path, &raw, &sz) != OW_VFS_OK) {
        return -1;
    }
    copy_n = (sz < cap - 1u) ? sz : (cap - 1u);
    if (copy_n > 0u) {
        memcpy(buf, raw, copy_n);
    }
    buf[copy_n] = '\0';
    ow_vfs_free(raw);
    return 0;
}

int ow_campaign_load_briefing(const ow_vfs *vfs, const char *mis_stem, int kind,
                              char *buf, size_t cap)
{
    char stem[128];
    char rel[256];
    const char *suf;
    const char *alt_suf = NULL;
    const char *undef_path;

    if (buf != NULL && cap > 0u) {
        buf[0] = '\0';
    }
    if (vfs == NULL || mis_stem == NULL || mis_stem[0] == '\0' ||
        buf == NULL || cap == 0u) {
        return -1;
    }

    cmp_extract_stem(mis_stem, stem, sizeof(stem));
    if (stem[0] == '\0') {
        return -1;
    }

    switch (kind) {
    case OW_BRIEF_MISSION:
        suf        = "";
        alt_suf    = "a";
        undef_path = "misn/undef.txt";
        break;
    case OW_BRIEF_ACCEPT:
        suf        = "a";
        alt_suf    = NULL;
        undef_path = "misn/undefa.txt";
        break;
    case OW_BRIEF_DEBRIEF:
        suf        = "d";
        alt_suf    = "da";
        undef_path = "misn/undefd.txt";
        break;
    case OW_BRIEF_FAIL:
        suf        = "f";
        alt_suf    = "fa";
        undef_path = "misn/undeff.txt";
        break;
    case OW_BRIEF_WON_OBJECTIVES:
        suf        = "da";
        undef_path = NULL;
        break;
    case OW_BRIEF_LOST_OBJECTIVES:
        suf        = "fa";
        undef_path = NULL;
        break;
    default:
        return -1;
    }

    /* 1. Primary retail location: misn/<stem><suf>.txt */
    snprintf(rel, sizeof(rel), "misn/%s%s.txt", stem, suf);
    if (cmp_try_read_text(vfs, rel, buf, cap) == 0) {
        return 0;
    }

    /* 2. Alternate mission-specific suffix (e.g. da/fa or a) */
    if (alt_suf != NULL) {
        snprintf(rel, sizeof(rel), "misn/%s%s.txt", stem, alt_suf);
        if (cmp_try_read_text(vfs, rel, buf, cap) == 0) {
            return 0;
        }
    }

    /* 3. Shell database text fallback: shelldb/<stem><suf>.txt */
    snprintf(rel, sizeof(rel), "shelldb/%s%s.txt", stem, suf);
    if (cmp_try_read_text(vfs, rel, buf, cap) == 0) {
        return 0;
    }

    /* 4. Root-relative text fallback: <stem><suf>.txt */
    snprintf(rel, sizeof(rel), "%s%s.txt", stem, suf);
    if (cmp_try_read_text(vfs, rel, buf, cap) == 0) {
        return 0;
    }

    /* 5. Retail undef fallback (misn/undef*.txt) */
    if (undef_path && cmp_try_read_text(vfs, undef_path, buf, cap) == 0) {
        return 0;
    }

    buf[0] = '\0';
    return -1;
}

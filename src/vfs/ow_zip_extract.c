#if !defined(_WIN32)
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#define _FILE_OFFSET_BITS 64
#endif

#include "vfs/ow_asset_setup.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <direct.h>
#include <sys/stat.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#define OW_ZIP_MAX_ENTRIES      65000u
#define OW_ZIP_MAX_ENTRY_BYTES  (512ULL * 1024ULL * 1024ULL)
#define OW_ZIP_MAX_TOTAL_BYTES  (2ULL * 1024ULL * 1024ULL * 1024ULL)
#define OW_ZIP_MAX_PATH         2048u

#define OW_ZIP_SIG_LOCAL        0x04034B50u
#define OW_ZIP_SIG_CENTRAL      0x02014B50u
#define OW_ZIP_SIG_EOCD         0x06054B50u

/* ---------------------------------------------------------------------------
 * Endian, CRC-32 & Safe Filesystem Helpers
 * --------------------------------------------------------------------------- */

static uint16_t z_rd16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
}

static uint32_t z_rd32(const uint8_t *p)
{
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8u)
         | ((uint32_t)p[2] << 16u)
         | ((uint32_t)p[3] << 24u);
}

static uint32_t ow_crc32_compute(const uint8_t *data, size_t len)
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

static int z_mkdir_one(const char *path)
{
    int rc;
#if defined(_WIN32)
    DWORD attr = GetFileAttributesA(path);
    if (attr != INVALID_FILE_ATTRIBUTES) {
        if ((attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) return -1;
        return ((attr & FILE_ATTRIBUTE_DIRECTORY) != 0u) ? 0 : -1;
    }
    rc = _mkdir(path);
#else
    struct stat st;
    if (lstat(path, &st) == 0) {
        if (S_ISLNK(st.st_mode)) return -1;
        return S_ISDIR(st.st_mode) ? 0 : -1;
    }
    rc = mkdir(path, 0755);
#endif
    if (rc == 0 || errno == EEXIST) {
        return 0;
    }
    return -1;
}

static FILE *z_open_write_nofollow(const char *path, int *out_security_err)
{
    if (out_security_err != NULL) *out_security_err = 0;
#if defined(_WIN32)
    {
        DWORD attr = GetFileAttributesA(path);
        if (attr != INVALID_FILE_ATTRIBUTES &&
            (attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) {
            if (out_security_err != NULL) *out_security_err = 1;
            return NULL;
        }
        return fopen(path, "wb");
    }
#else
    {
        struct stat st;
        int fd;
        FILE *fp;
        if (lstat(path, &st) == 0 && S_ISLNK(st.st_mode)) {
            if (out_security_err != NULL) *out_security_err = 1;
            return NULL;
        }
        fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0644);
        if (fd < 0) {
            if (errno == ELOOP && out_security_err != NULL) {
                *out_security_err = 1;
            }
            return NULL;
        }
        fp = fdopen(fd, "wb");
        if (fp == NULL) {
            close(fd);
            return NULL;
        }
        return fp;
    }
#endif
}

static int z_mkdirs(const char *dir_path)
{
    char tmp[OW_ZIP_MAX_PATH];
    size_t len;
    size_t i;

    if (dir_path == NULL || dir_path[0] == '\0') {
        return -1;
    }
    len = strlen(dir_path);
    if (len >= sizeof(tmp)) {
        return -1;
    }
    memcpy(tmp, dir_path, len + 1u);

    /* Trim trailing separators (preserving root "/" or "C:\"). */
    while (len > 1u && (tmp[len - 1u] == '/' || tmp[len - 1u] == '\\')) {
        if (len == 3u && tmp[1] == ':') {
            break;
        }
        tmp[--len] = '\0';
    }

    for (i = 1u; i < len; i++) {
        if (tmp[i] == '/' || tmp[i] == '\\') {
            char saved = tmp[i];
            if (i == 2u && tmp[1] == ':') {
                continue; /* skip Windows drive root like C:\ */
            }
            tmp[i] = '\0';
            if (tmp[0] != '\0') {
                if (z_mkdir_one(tmp) != 0) {
                    return -1;
                }
            }
            tmp[i] = saved;
        }
    }
    return z_mkdir_one(tmp);
}

static int z_is_dos_reserved_name(const char *seg, size_t seg_len)
{
    size_t base_len = 0u;
    char up[5];
    size_t i;

    while (base_len < seg_len && seg[base_len] != '.') {
        base_len++;
    }
    if (base_len != 3u && base_len != 4u) {
        return 0;
    }
    for (i = 0u; i < base_len; i++) {
        unsigned char c = (unsigned char)seg[i];
        if (c >= (unsigned char)'a' && c <= (unsigned char)'z') {
            c = (unsigned char)(c - 0x20u);
        }
        up[i] = (char)c;
    }
    up[base_len] = '\0';
    if (base_len == 3u) {
        return (strcmp(up, "CON") == 0 || strcmp(up, "PRN") == 0 ||
                strcmp(up, "AUX") == 0 || strcmp(up, "NUL") == 0) ? 1 : 0;
    }
    if ((memcmp(up, "COM", 3u) == 0 || memcmp(up, "LPT", 3u) == 0) &&
        up[3] >= '1' && up[3] <= '9') {
        return 1;
    }
    return 0;
}

/* Strictly validate a ZIP entry path against directory traversal, absolute paths,
 * backslashes, Windows drive letters, ADS colons, control bytes, trailing dots/spaces,
 * and Windows DOS reserved names (CON, PRN, AUX, NUL, COM1..9, LPT1..9). */
static int z_sanitize_entry_path(const char *raw, size_t raw_len,
                                 char *out_rel, size_t out_cap, int *out_is_dir)
{
    size_t i;
    size_t out_len = 0u;
    int is_dir = 0;

    if (raw == NULL || raw_len == 0u || out_rel == NULL || out_cap < 2u) {
        return OW_ASSET_ERR_SECURITY;
    }
    if (raw_len >= OW_ZIP_MAX_PATH) {
        return OW_ASSET_ERR_SECURITY;
    }

    /* Reject leading slash/backslash, drive prefixes, control chars, NULs, colons. */
    if (raw[0] == '/' || raw[0] == '\\') {
        return OW_ASSET_ERR_SECURITY;
    }
    if (raw_len >= 2u && raw[1] == ':') {
        return OW_ASSET_ERR_SECURITY;
    }
    if (raw[raw_len - 1u] == '/') {
        is_dir = 1;
    }

    i = 0u;
    while (i < raw_len) {
        size_t seg_start;
        size_t seg_len;
        size_t j;

        while (i < raw_len && raw[i] == '/') {
            i++;
        }
        if (i >= raw_len) {
            break;
        }
        seg_start = i;
        while (i < raw_len && raw[i] != '/') {
            uint8_t c = (uint8_t)raw[i];
            if (c < 0x20u || c == 0x7Fu || c == (uint8_t)'\\' || c == (uint8_t)':' ||
                c == (uint8_t)'*' || c == (uint8_t)'?' || c == (uint8_t)'"' ||
                c == (uint8_t)'<' || c == (uint8_t)'>' || c == (uint8_t)'|') {
                return OW_ASSET_ERR_SECURITY;
            }
            i++;
        }
        seg_len = i - seg_start;
        if (seg_len == 2u && raw[seg_start] == '.' && raw[seg_start + 1u] == '.') {
            return OW_ASSET_ERR_SECURITY;
        }
        if (seg_len == 1u && raw[seg_start] == '.') {
            continue;
        }
        if (raw[seg_start + seg_len - 1u] == ' ' || raw[seg_start + seg_len - 1u] == '.') {
            return OW_ASSET_ERR_SECURITY;
        }
        if (z_is_dos_reserved_name(raw + seg_start, seg_len)) {
            return OW_ASSET_ERR_SECURITY;
        }

        if (out_len > 0u) {
            if (out_len + 1u >= out_cap) {
                return OW_ASSET_ERR_SECURITY;
            }
            out_rel[out_len++] = '/';
        }
        if (out_len + seg_len >= out_cap) {
            return OW_ASSET_ERR_SECURITY;
        }
        for (j = 0u; j < seg_len; j++) {
            out_rel[out_len++] = raw[seg_start + j];
        }
    }

    if (out_len == 0u) {
        if (is_dir) {
            out_rel[0] = '\0';
            if (out_is_dir != NULL) *out_is_dir = 1;
            return OW_ASSET_OK;
        }
        return OW_ASSET_ERR_SECURITY;
    }
    out_rel[out_len] = '\0';
    if (out_is_dir != NULL) {
        *out_is_dir = is_dir;
    }
    return OW_ASSET_OK;
}

/* ---------------------------------------------------------------------------
 * Self-Contained RFC 1951 DEFLATE Inflater (Zero External Dependencies)
 * --------------------------------------------------------------------------- */

#define INF_MAX_BITS   15
#define INF_MAX_LCODES 286
#define INF_MAX_SYMS   288
#define INF_MAX_DCODES 30
#define INF_MAX_CODES  (INF_MAX_LCODES + INF_MAX_DCODES)

typedef struct inf_huff {
    int16_t  count[INF_MAX_BITS + 1];
    uint16_t symbol[INF_MAX_SYMS];
} inf_huff;

typedef struct inf_stream {
    const uint8_t *in;
    size_t         in_len;
    size_t         in_pos;
    uint32_t       bitbuf;
    int            bitcnt;

    uint8_t       *out;
    size_t         out_cap;
    size_t         out_pos;
} inf_stream;

static int inf_bits(inf_stream *s, int need, uint32_t *out_val)
{
    uint32_t val = s->bitbuf;
    while (s->bitcnt < need) {
        if (s->in_pos >= s->in_len) {
            return -1;
        }
        val |= ((uint32_t)s->in[s->in_pos++]) << s->bitcnt;
        s->bitcnt += 8;
    }
    s->bitbuf = val >> need;
    s->bitcnt -= need;
    *out_val = val & ((1u << need) - 1u);
    return 0;
}

static int inf_build_huff(inf_huff *h, const uint8_t *lengths, int num_syms)
{
    int16_t offs[INF_MAX_BITS + 1];
    int len;
    int sym;
    int left;

    if (num_syms <= 0 || num_syms > INF_MAX_SYMS) {
        return -1;
    }

    for (len = 0; len <= INF_MAX_BITS; len++) {
        h->count[len] = 0;
    }
    for (sym = 0; sym < num_syms; sym++) {
        if (lengths[sym] > INF_MAX_BITS) {
            return -1;
        }
        h->count[lengths[sym]]++;
    }
    if (h->count[0] == num_syms) {
        return 0; /* empty tree (valid for unused distance tree) */
    }

    /* Verify tree is not over-subscribed. */
    left = 1;
    for (len = 1; len <= INF_MAX_BITS; len++) {
        left <<= 1;
        left -= (int)h->count[len];
        if (left < 0) {
            return -1;
        }
    }

    offs[1] = 0;
    for (len = 1; len < INF_MAX_BITS; len++) {
        offs[len + 1] = (int16_t)(offs[len] + h->count[len]);
    }
    for (sym = 0; sym < num_syms; sym++) {
        if (lengths[sym] != 0u) {
            h->symbol[offs[lengths[sym]]++] = (uint16_t)sym;
        }
    }
    return 0;
}

static int inf_decode_sym(inf_stream *s, const inf_huff *h, int *out_sym)
{
    int len;
    int code = 0;
    int first = 0;
    int index = 0;

    for (len = 1; len <= INF_MAX_BITS; len++) {
        uint32_t bit = 0u;
        int count;
        if (inf_bits(s, 1, &bit) != 0) {
            return -1;
        }
        code |= (int)bit;
        count = (int)h->count[len];
        if (code - count < first) {
            *out_sym = (int)h->symbol[index + (code - first)];
            return 0;
        }
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

static int inf_stored_block(inf_stream *s)
{
    uint16_t len;
    uint16_t nlen;

    /* Discard remaining bits in current byte. */
    s->bitbuf = 0u;
    s->bitcnt = 0;

    if (s->in_len - s->in_pos < 4u) {
        return -1;
    }
    len  = z_rd16(s->in + s->in_pos);
    nlen = z_rd16(s->in + s->in_pos + 2u);
    s->in_pos += 4u;

    if ((uint16_t)(len ^ 0xFFFFu) != nlen) {
        return -1;
    }
    if (s->in_len - s->in_pos < (size_t)len) {
        return -1;
    }
    if (s->out_cap - s->out_pos < (size_t)len) {
        return -1;
    }
    if (len > 0u) {
        memcpy(s->out + s->out_pos, s->in + s->in_pos, (size_t)len);
        s->in_pos += (size_t)len;
        s->out_pos += (size_t)len;
    }
    return 0;
}

static int inf_codes(inf_stream *s, const inf_huff *lencode, const inf_huff *distcode)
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
        if (inf_decode_sym(s, lencode, &sym) != 0) {
            return -1;
        }
        if (sym < 256) {
            if (s->out_pos >= s->out_cap) {
                return -1;
            }
            s->out[s->out_pos++] = (uint8_t)sym;
        } else if (sym == 256) {
            return 0;
        } else {
            int lidx = sym - 257;
            uint32_t extra = 0u;
            size_t match_len;
            int dsym = 0;
            size_t dist;

            if (lidx < 0 || lidx >= 29) {
                return -1;
            }
            if (len_extra[lidx] > 0u) {
                if (inf_bits(s, (int)len_extra[lidx], &extra) != 0) {
                    return -1;
                }
            }
            match_len = (size_t)len_base[lidx] + (size_t)extra;

            if (inf_decode_sym(s, distcode, &dsym) != 0) {
                return -1;
            }
            if (dsym < 0 || dsym >= 30) {
                return -1;
            }
            extra = 0u;
            if (dist_extra[dsym] > 0u) {
                if (inf_bits(s, (int)dist_extra[dsym], &extra) != 0) {
                    return -1;
                }
            }
            dist = (size_t)dist_base[dsym] + (size_t)extra;
            if (dist == 0u || dist > s->out_pos) {
                return -1;
            }
            if (match_len > s->out_cap - s->out_pos) {
                return -1;
            }
            while (match_len-- > 0u) {
                s->out[s->out_pos] = s->out[s->out_pos - dist];
                s->out_pos++;
            }
        }
    }
}

static int inf_fixed_block(inf_stream *s)
{
    uint8_t lengths[288];
    inf_huff lencode;
    inf_huff distcode;
    int i;

    for (i = 0; i < 144; i++) lengths[i] = 8u;
    for (; i < 256; i++)      lengths[i] = 9u;
    for (; i < 280; i++)      lengths[i] = 7u;
    for (; i < 288; i++)      lengths[i] = 8u;
    if (inf_build_huff(&lencode, lengths, 288) != 0) {
        return -1;
    }

    for (i = 0; i < 30; i++) lengths[i] = 5u;
    if (inf_build_huff(&distcode, lengths, 30) != 0) {
        return -1;
    }

    return inf_codes(s, &lencode, &distcode);
}

static int inf_dynamic_block(inf_stream *s)
{
    static const uint8_t order[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };
    uint32_t v = 0u;
    int nlen, ndist, ncode;
    uint8_t lengths[INF_MAX_CODES];
    inf_huff code_huff;
    inf_huff lencode;
    inf_huff distcode;
    int i;

    if (inf_bits(s, 5, &v) != 0) return -1;
    nlen = (int)v + 257;
    if (inf_bits(s, 5, &v) != 0) return -1;
    ndist = (int)v + 1;
    if (inf_bits(s, 4, &v) != 0) return -1;
    ncode = (int)v + 4;

    if (nlen > INF_MAX_LCODES || ndist > INF_MAX_DCODES) {
        return -1;
    }

    memset(lengths, 0, 19u);
    for (i = 0; i < ncode; i++) {
        if (inf_bits(s, 3, &v) != 0) return -1;
        lengths[order[i]] = (uint8_t)v;
    }
    if (inf_build_huff(&code_huff, lengths, 19) != 0) {
        return -1;
    }

    i = 0;
    while (i < nlen + ndist) {
        int sym = 0;
        if (inf_decode_sym(s, &code_huff, &sym) != 0) {
            return -1;
        }
        if (sym < 16) {
            lengths[i++] = (uint8_t)sym;
        } else {
            uint8_t repeat_val = 0u;
            int repeat_cnt = 0;
            if (sym == 16) {
                if (i == 0) return -1;
                repeat_val = lengths[i - 1];
                if (inf_bits(s, 2, &v) != 0) return -1;
                repeat_cnt = 3 + (int)v;
            } else if (sym == 17) {
                if (inf_bits(s, 3, &v) != 0) return -1;
                repeat_cnt = 3 + (int)v;
            } else if (sym == 18) {
                if (inf_bits(s, 7, &v) != 0) return -1;
                repeat_cnt = 11 + (int)v;
            } else {
                return -1;
            }
            if (i + repeat_cnt > nlen + ndist) {
                return -1;
            }
            while (repeat_cnt-- > 0) {
                lengths[i++] = repeat_val;
            }
        }
    }

    if (lengths[256] == 0u) {
        return -1; /* End-of-block symbol must have a valid code */
    }
    if (inf_build_huff(&lencode, lengths, nlen) != 0) {
        return -1;
    }
    if (inf_build_huff(&distcode, lengths + nlen, ndist) != 0) {
        return -1;
    }
    return inf_codes(s, &lencode, &distcode);
}

static int ow_deflate_inflate(const uint8_t *comp, size_t comp_len,
                              uint8_t *out, size_t out_cap, size_t *out_written)
{
    inf_stream s;
    uint32_t bfinal = 0u;

    memset(&s, 0, sizeof(s));
    s.in = comp;
    s.in_len = comp_len;
    s.out = out;
    s.out_cap = out_cap;

    do {
        uint32_t btype = 0u;
        int rc;
        if (inf_bits(&s, 1, &bfinal) != 0) return -1;
        if (inf_bits(&s, 2, &btype) != 0) return -1;

        if (btype == 0u) {
            rc = inf_stored_block(&s);
        } else if (btype == 1u) {
            rc = inf_fixed_block(&s);
        } else if (btype == 2u) {
            rc = inf_dynamic_block(&s);
        } else {
            return -1;
        }
        if (rc != 0) {
            return -1;
        }
    } while (bfinal == 0u);

    if (out_written != NULL) {
        *out_written = s.out_pos;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Abstract Random-Access Reader (Memory Buffer OR Streaming FILE*)
 * --------------------------------------------------------------------------- */

typedef struct z_reader {
    const uint8_t *mem;
    FILE          *fp;
    uint64_t       size;
} z_reader;

static int z_fseek64(FILE *fp, uint64_t off)
{
#if defined(_WIN32)
    return _fseeki64(fp, (__int64)off, SEEK_SET);
#else
    return fseeko(fp, (off_t)off, SEEK_SET);
#endif
}

static int z_file_size64(FILE *fp, uint64_t *out_size)
{
#if defined(_WIN32)
    __int64 pos;
    if (_fseeki64(fp, 0, SEEK_END) != 0) return -1;
    pos = _ftelli64(fp);
    if (pos < 0) return -1;
    if (_fseeki64(fp, 0, SEEK_SET) != 0) return -1;
    *out_size = (uint64_t)pos;
    return 0;
#else
    off_t pos;
    if (fseeko(fp, 0, SEEK_END) != 0) return -1;
    pos = ftello(fp);
    if (pos < 0) return -1;
    if (fseeko(fp, 0, SEEK_SET) != 0) return -1;
    *out_size = (uint64_t)pos;
    return 0;
#endif
}

static int z_read_at(const z_reader *r, uint64_t off, uint8_t *dst, size_t len)
{
    if (len == 0u) return 0;
    if (off > r->size || (uint64_t)len > r->size - off) {
        return -1;
    }
    if (r->mem != NULL) {
        memcpy(dst, r->mem + (size_t)off, len);
        return 0;
    }
    if (r->fp != NULL) {
        if (z_fseek64(r->fp, off) != 0) return -1;
        if (fread(dst, 1u, len, r->fp) != len) return -1;
        return 0;
    }
    return -1;
}

static int z_find_eocd(const z_reader *r, uint16_t *out_entries,
                       uint32_t *out_cd_size, uint32_t *out_cd_off)
{
    uint64_t tail_len;
    uint64_t tail_off;
    uint8_t *tail;
    size_t pos;

    if (r->size < 22u) {
        return OW_ASSET_ERR_BAD_ARCHIVE;
    }
    tail_len = (r->size > 65557u) ? 65557u : r->size;
    tail_off = r->size - tail_len;

    tail = (uint8_t *)malloc((size_t)tail_len);
    if (tail == NULL) {
        return OW_ASSET_ERR_IO;
    }
    if (z_read_at(r, tail_off, tail, (size_t)tail_len) != 0) {
        free(tail);
        return OW_ASSET_ERR_IO;
    }

    for (pos = (size_t)tail_len - 22u; ; pos--) {
        if (z_rd32(tail + pos) == OW_ZIP_SIG_EOCD) {
            uint16_t comment_len = z_rd16(tail + pos + 20u);
            if ((uint64_t)pos + 22u + (uint64_t)comment_len == tail_len) {
                uint16_t disk_num = z_rd16(tail + pos + 4u);
                uint16_t cd_disk  = z_rd16(tail + pos + 6u);
                uint16_t entries  = z_rd16(tail + pos + 10u);
                uint32_t cd_size  = z_rd32(tail + pos + 12u);
                uint32_t cd_off   = z_rd32(tail + pos + 16u);
                free(tail);
                if (disk_num != 0u || cd_disk != 0u) {
                    return OW_ASSET_ERR_UNSUPPORTED;
                }
                if (entries == 0xFFFFu || cd_size == 0xFFFFFFFFu || cd_off == 0xFFFFFFFFu) {
                    return OW_ASSET_ERR_UNSUPPORTED;
                }
                *out_entries = entries;
                *out_cd_size = cd_size;
                *out_cd_off  = cd_off;
                return OW_ASSET_OK;
            }
        }
        if (pos == 0u) {
            break;
        }
    }

    free(tail);
    return OW_ASSET_ERR_BAD_ARCHIVE;
}

static int z_extract_from_reader(const z_reader *r, const char *dest_dir,
                                 ow_asset_progress_fn progress_cb, void *progress_ctx,
                                 uint32_t *out_files, uint64_t *out_bytes)
{
    uint16_t num_entries = 0u;
    uint32_t cd_size = 0u;
    uint32_t cd_off = 0u;
    uint8_t *cd_buf = NULL;
    size_t cd_pos = 0u;
    uint32_t i;
    uint32_t files_done = 0u;
    uint64_t bytes_done = 0u;
    int rc;

    if (out_files != NULL) *out_files = 0u;
    if (out_bytes != NULL) *out_bytes = 0u;

    if (dest_dir == NULL || dest_dir[0] == '\0') {
        return OW_ASSET_ERR_INVALID;
    }

    rc = z_find_eocd(r, &num_entries, &cd_size, &cd_off);
    if (rc != OW_ASSET_OK) {
        return rc;
    }
    if ((uint32_t)num_entries > OW_ZIP_MAX_ENTRIES) {
        return OW_ASSET_ERR_SECURITY;
    }
    if ((uint64_t)cd_off + (uint64_t)cd_size > r->size || cd_size > 64u * 1024u * 1024u) {
        return OW_ASSET_ERR_BAD_ARCHIVE;
    }
    if (z_mkdirs(dest_dir) != 0) {
        return OW_ASSET_ERR_IO;
    }
    if (num_entries == 0u) {
        return OW_ASSET_OK;
    }

    cd_buf = (uint8_t *)malloc((size_t)cd_size);
    if (cd_buf == NULL) {
        return OW_ASSET_ERR_IO;
    }
    if (z_read_at(r, (uint64_t)cd_off, cd_buf, (size_t)cd_size) != 0) {
        free(cd_buf);
        return OW_ASSET_ERR_IO;
    }

    /* Pass 1: Pre-validate ALL entries for security (path traversal, symlinks, zip bombs)
     * BEFORE writing a single file to disk. */
    {
        size_t scan_pos = 0u;
        uint64_t planned_total = 0u;
        for (i = 0u; i < (uint32_t)num_entries; i++) {
            uint16_t ver_made;
            uint16_t flags;
            uint16_t method;
            uint32_t comp_size;
            uint32_t uncomp_size;
            uint16_t name_len;
            uint16_t extra_len;
            uint16_t comment_len;
            uint32_t ext_attr;
            char clean_rel[OW_ZIP_MAX_PATH];
            int is_dir = 0;

            if (scan_pos + 46u > (size_t)cd_size) {
                free(cd_buf);
                return OW_ASSET_ERR_BAD_ARCHIVE;
            }
            if (z_rd32(cd_buf + scan_pos) != OW_ZIP_SIG_CENTRAL) {
                free(cd_buf);
                return OW_ASSET_ERR_BAD_ARCHIVE;
            }
            ver_made    = z_rd16(cd_buf + scan_pos + 4u);
            flags       = z_rd16(cd_buf + scan_pos + 8u);
            method      = z_rd16(cd_buf + scan_pos + 10u);
            comp_size   = z_rd32(cd_buf + scan_pos + 20u);
            uncomp_size = z_rd32(cd_buf + scan_pos + 24u);
            name_len    = z_rd16(cd_buf + scan_pos + 28u);
            extra_len   = z_rd16(cd_buf + scan_pos + 30u);
            comment_len = z_rd16(cd_buf + scan_pos + 32u);
            ext_attr    = z_rd32(cd_buf + scan_pos + 38u);

            if (scan_pos + 46u + (size_t)name_len + (size_t)extra_len + (size_t)comment_len > (size_t)cd_size) {
                free(cd_buf);
                return OW_ASSET_ERR_BAD_ARCHIVE;
            }

            /* Reject POSIX symlinks (S_IFLNK = 0xA000), special device/FIFO modes,
             * and Windows NTFS reparse points (0x0400). */
            {
                uint8_t host_os = (uint8_t)(ver_made >> 8u);
                uint32_t posix_mode = (ext_attr >> 16u) & 0xF000u;
                if (posix_mode == 0xA000u ||
                    (posix_mode != 0u && posix_mode != 0x8000u && posix_mode != 0x4000u)) {
                    free(cd_buf);
                    return OW_ASSET_ERR_SECURITY;
                }
                if ((host_os == 0u || host_os == 10u || host_os == 11u || host_os == 14u) &&
                    (ext_attr & 0x0400u) != 0u) {
                    free(cd_buf);
                    return OW_ASSET_ERR_SECURITY;
                }
            }

            if ((flags & 0x0001u) != 0u) {
                free(cd_buf);
                return OW_ASSET_ERR_UNSUPPORTED;
            }
            if (method != 0u && method != 8u) {
                free(cd_buf);
                return OW_ASSET_ERR_UNSUPPORTED;
            }

            rc = z_sanitize_entry_path((const char *)(cd_buf + scan_pos + 46u),
                                       (size_t)name_len, clean_rel, sizeof(clean_rel), &is_dir);
            if (rc != OW_ASSET_OK) {
                free(cd_buf);
                return rc;
            }

            if (!is_dir) {
                if ((uint64_t)uncomp_size > OW_ZIP_MAX_ENTRY_BYTES ||
                    (uint64_t)comp_size > OW_ZIP_MAX_ENTRY_BYTES) {
                    free(cd_buf);
                    return OW_ASSET_ERR_SECURITY;
                }
                if (method == 8u && (uint64_t)uncomp_size > (1024ULL * 1024ULL) &&
                    (comp_size == 0u || (uint64_t)uncomp_size > (uint64_t)comp_size * 100ULL)) {
                    free(cd_buf);
                    return OW_ASSET_ERR_SECURITY;
                }
                if (planned_total > OW_ZIP_MAX_TOTAL_BYTES - (uint64_t)uncomp_size) {
                    free(cd_buf);
                    return OW_ASSET_ERR_SECURITY;
                }
                planned_total += (uint64_t)uncomp_size;
            }

            scan_pos += 46u + (size_t)name_len + (size_t)extra_len + (size_t)comment_len;
        }
    }

    /* Pass 2: Extract validated entries cleanly. */
    cd_pos = 0u;
    for (i = 0u; i < (uint32_t)num_entries; i++) {
        uint16_t method;
        uint32_t expected_crc;
        uint32_t comp_size;
        uint32_t uncomp_size;
        uint16_t name_len;
        uint16_t extra_len;
        uint16_t comment_len;
        uint32_t local_off;
        char clean_rel[OW_ZIP_MAX_PATH];
        char full_out[OW_ZIP_MAX_PATH];
        int is_dir = 0;

        method       = z_rd16(cd_buf + cd_pos + 10u);
        expected_crc = z_rd32(cd_buf + cd_pos + 16u);
        comp_size    = z_rd32(cd_buf + cd_pos + 20u);
        uncomp_size  = z_rd32(cd_buf + cd_pos + 24u);
        name_len     = z_rd16(cd_buf + cd_pos + 28u);
        extra_len    = z_rd16(cd_buf + cd_pos + 30u);
        comment_len  = z_rd16(cd_buf + cd_pos + 32u);
        local_off    = z_rd32(cd_buf + cd_pos + 42u);

        rc = z_sanitize_entry_path((const char *)(cd_buf + cd_pos + 46u),
                                   (size_t)name_len, clean_rel, sizeof(clean_rel), &is_dir);
        cd_pos += 46u + (size_t)name_len + (size_t)extra_len + (size_t)comment_len;
        if (rc != OW_ASSET_OK) {
            free(cd_buf);
            return rc;
        }
        if (clean_rel[0] == '\0') {
            continue;
        }

        {
            size_t dlen = strlen(dest_dir);
            int has_sep = (dlen > 0u && (dest_dir[dlen - 1u] == '/' || dest_dir[dlen - 1u] == '\\'));
            int n = snprintf(full_out, sizeof(full_out), "%s%s%s",
                             dest_dir, has_sep ? "" : "/", clean_rel);
            if (n < 0 || (size_t)n >= sizeof(full_out)) {
                free(cd_buf);
                return OW_ASSET_ERR_SECURITY;
            }
        }

        if (is_dir) {
            if (z_mkdirs(full_out) != 0) {
                free(cd_buf);
                return OW_ASSET_ERR_IO;
            }
        } else {
            uint8_t lhdr[30];
            uint16_t l_name_len;
            uint16_t l_extra_len;
            uint64_t data_off;
            uint8_t *comp_buf = NULL;
            uint8_t *out_buf = NULL;
            uint32_t actual_crc;
            char *last_slash;
            FILE *ofp;

            if (z_read_at(r, (uint64_t)local_off, lhdr, sizeof(lhdr)) != 0 ||
                z_rd32(lhdr) != OW_ZIP_SIG_LOCAL) {
                free(cd_buf);
                return OW_ASSET_ERR_BAD_ARCHIVE;
            }
            l_name_len  = z_rd16(lhdr + 26u);
            l_extra_len = z_rd16(lhdr + 28u);
            data_off = (uint64_t)local_off + 30u + (uint64_t)l_name_len + (uint64_t)l_extra_len;
            if (data_off > r->size || (uint64_t)comp_size > r->size - data_off) {
                free(cd_buf);
                return OW_ASSET_ERR_BAD_ARCHIVE;
            }

            if (method == 0u) {
                if (comp_size != uncomp_size) {
                    free(cd_buf);
                    return OW_ASSET_ERR_BAD_ARCHIVE;
                }
                if (uncomp_size > 0u) {
                    out_buf = (uint8_t *)malloc((size_t)uncomp_size);
                    if (out_buf == NULL) {
                        free(cd_buf);
                        return OW_ASSET_ERR_IO;
                    }
                    if (z_read_at(r, data_off, out_buf, (size_t)uncomp_size) != 0) {
                        free(out_buf);
                        free(cd_buf);
                        return OW_ASSET_ERR_IO;
                    }
                }
            } else {
                size_t written = 0u;
                comp_buf = (uint8_t *)malloc((size_t)comp_size + 1u);
                out_buf  = (uint8_t *)malloc((size_t)uncomp_size + 1u);
                if (comp_buf == NULL || out_buf == NULL) {
                    free(comp_buf);
                    free(out_buf);
                    free(cd_buf);
                    return OW_ASSET_ERR_IO;
                }
                if (comp_size > 0u && z_read_at(r, data_off, comp_buf, (size_t)comp_size) != 0) {
                    free(comp_buf);
                    free(out_buf);
                    free(cd_buf);
                    return OW_ASSET_ERR_IO;
                }
                if (ow_deflate_inflate(comp_buf, (size_t)comp_size,
                                       out_buf, (size_t)uncomp_size, &written) != 0 ||
                    written != (size_t)uncomp_size) {
                    free(comp_buf);
                    free(out_buf);
                    free(cd_buf);
                    return OW_ASSET_ERR_BAD_ARCHIVE;
                }
                free(comp_buf);
                comp_buf = NULL;
            }

            actual_crc = ow_crc32_compute(out_buf, (size_t)uncomp_size);
            if (actual_crc != expected_crc) {
                free(out_buf);
                free(cd_buf);
                return OW_ASSET_ERR_BAD_ARCHIVE;
            }

            /* Ensure parent directory exists. */
            last_slash = strrchr(full_out, '/');
            if (last_slash != NULL && last_slash != full_out) {
                *last_slash = '\0';
                if (z_mkdirs(full_out) != 0) {
                    free(out_buf);
                    free(cd_buf);
                    return OW_ASSET_ERR_IO;
                }
                *last_slash = '/';
            }

            {
                int sec_err = 0;
                ofp = z_open_write_nofollow(full_out, &sec_err);
                if (ofp == NULL) {
                    free(out_buf);
                    free(cd_buf);
                    return sec_err ? OW_ASSET_ERR_SECURITY : OW_ASSET_ERR_IO;
                }
            }
            if (uncomp_size > 0u && fwrite(out_buf, 1u, (size_t)uncomp_size, ofp) != (size_t)uncomp_size) {
                fclose(ofp);
                free(out_buf);
                free(cd_buf);
                return OW_ASSET_ERR_IO;
            }
            fclose(ofp);
            free(out_buf);

            files_done++;
            bytes_done += (uint64_t)uncomp_size;
        }

        if (progress_cb != NULL) {
            progress_cb("zip", i + 1u, (uint32_t)num_entries, progress_ctx);
        }
    }

    free(cd_buf);
    if (out_files != NULL) *out_files = files_done;
    if (out_bytes != NULL) *out_bytes = bytes_done;
    return OW_ASSET_OK;
}

/* ---------------------------------------------------------------------------
 * Public API
 * --------------------------------------------------------------------------- */

int ow_zip_extract_memory(const uint8_t *zip_data, size_t zip_size,
                          const char *dest_dir,
                          ow_asset_progress_fn progress_cb, void *progress_ctx,
                          uint32_t *out_files, uint64_t *out_bytes)
{
    z_reader r;
    if (zip_data == NULL || zip_size == 0u || dest_dir == NULL || dest_dir[0] == '\0') {
        if (out_files != NULL) *out_files = 0u;
        if (out_bytes != NULL) *out_bytes = 0u;
        return OW_ASSET_ERR_INVALID;
    }
    memset(&r, 0, sizeof(r));
    r.mem = zip_data;
    r.size = (uint64_t)zip_size;
    return z_extract_from_reader(&r, dest_dir, progress_cb, progress_ctx, out_files, out_bytes);
}

int ow_zip_extract_file(const char *zip_path, const char *dest_dir,
                        ow_asset_progress_fn progress_cb, void *progress_ctx,
                        uint32_t *out_files, uint64_t *out_bytes)
{
    z_reader r;
    int rc;

    if (out_files != NULL) *out_files = 0u;
    if (out_bytes != NULL) *out_bytes = 0u;
    if (zip_path == NULL || zip_path[0] == '\0' || dest_dir == NULL || dest_dir[0] == '\0') {
        return OW_ASSET_ERR_INVALID;
    }

    memset(&r, 0, sizeof(r));
    r.fp = fopen(zip_path, "rb");
    if (r.fp == NULL) {
        return OW_ASSET_ERR_NOT_FOUND;
    }
    if (z_file_size64(r.fp, &r.size) != 0) {
        fclose(r.fp);
        return OW_ASSET_ERR_IO;
    }

    rc = z_extract_from_reader(&r, dest_dir, progress_cb, progress_ctx, out_files, out_bytes);
    fclose(r.fp);
    return rc;
}

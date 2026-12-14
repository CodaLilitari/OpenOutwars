#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#define _FILE_OFFSET_BITS 64
#endif

#include "vfs/ow_iso9660.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OW_ISO_MAX_DIR_DEPTH   32u
#define OW_ISO_MAX_ENTRIES     65536u
#define OW_ISO_MAX_DIR_BYTES   (16u * 1024u * 1024u)
#define OW_ISO_MAX_FILE_BYTES  (512u * 1024u * 1024u)
#define OW_ISO_MAX_VD_SECTORS  64u

typedef struct ow_iso_hash_slot {
    char    *key_lower;
    uint64_t hash;
    size_t   entry_index;
    int      occupied;
} ow_iso_hash_slot;

struct ow_iso9660 {
    FILE             *fp;
    const uint8_t    *mem;
    uint8_t          *mem_owned;
    uint64_t          total_bytes;

    ow_iso9660_info   info;

    ow_iso9660_entry *entries;
    size_t            entry_count;
    size_t            entry_cap;

    ow_iso_hash_slot *ht_slots;
    size_t            ht_cap;
    size_t            ht_count;
};

/* ---------------------------------------------------------------------------
 * Portable 64-bit File I/O & Endian Helpers
 * --------------------------------------------------------------------------- */

static uint16_t rd_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
}

static uint32_t rd_le32(const uint8_t *p)
{
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8u)
         | ((uint32_t)p[2] << 16u)
         | ((uint32_t)p[3] << 24u);
}

static uint8_t iso_ascii_lower(uint8_t c)
{
    if (c >= (uint8_t)'A' && c <= (uint8_t)'Z') {
        return (uint8_t)(c + 0x20u);
    }
    return c;
}

static uint64_t iso_fnv1a_64(const char *s)
{
    uint64_t h = 14695981039346656037ULL;
    while (*s != '\0') {
        h ^= (uint64_t)(uint8_t)*s++;
        h *= 1099511628211ULL;
    }
    return h;
}

static char *iso_strdup(const char *s)
{
    size_t len = strlen(s);
    char *copy = (char *)malloc(len + 1u);
    if (copy == NULL) {
        return NULL;
    }
    memcpy(copy, s, len + 1u);
    return copy;
}

static int iso_fseek64(FILE *fp, uint64_t offset)
{
#if defined(_WIN32)
    return _fseeki64(fp, (__int64)offset, SEEK_SET);
#else
    return fseeko(fp, (off_t)offset, SEEK_SET);
#endif
}

static int iso_file_size64(FILE *fp, uint64_t *out_size)
{
#if defined(_WIN32)
    __int64 pos;
    if (_fseeki64(fp, 0, SEEK_END) != 0) {
        return -1;
    }
    pos = _ftelli64(fp);
    if (pos < 0) {
        return -1;
    }
    if (_fseeki64(fp, 0, SEEK_SET) != 0) {
        return -1;
    }
    *out_size = (uint64_t)pos;
    return 0;
#else
    off_t pos;
    if (fseeko(fp, 0, SEEK_END) != 0) {
        return -1;
    }
    pos = ftello(fp);
    if (pos < 0) {
        return -1;
    }
    if (fseeko(fp, 0, SEEK_SET) != 0) {
        return -1;
    }
    *out_size = (uint64_t)pos;
    return 0;
#endif
}

static int iso_read_raw(const ow_iso9660 *iso, uint64_t offset, uint8_t *dst, size_t len)
{
    if (len == 0u) {
        return OW_ISO_OK;
    }
    if (offset > iso->total_bytes || (uint64_t)len > iso->total_bytes - offset) {
        return OW_ISO_ERR_TRUNCATED;
    }
    if (iso->mem != NULL) {
        memcpy(dst, iso->mem + (size_t)offset, len);
        return OW_ISO_OK;
    }
    if (iso->fp != NULL) {
        if (iso_fseek64(iso->fp, offset) != 0) {
            return OW_ISO_ERR_IO;
        }
        if (fread(dst, 1u, len, iso->fp) != len) {
            return OW_ISO_ERR_IO;
        }
        return OW_ISO_OK;
    }
    return OW_ISO_ERR_INVALID;
}

static int iso_read_sector(const ow_iso9660 *iso, uint64_t lba, uint8_t out_sector[OW_ISO_SECTOR_COOKED])
{
    uint64_t stride = (uint64_t)iso->info.sector_stride;
    uint64_t data_off = (uint64_t)iso->info.data_offset;
    uint64_t max_sectors;
    uint64_t byte_off;

    if (stride < OW_ISO_SECTOR_COOKED || data_off > stride - OW_ISO_SECTOR_COOKED) {
        return OW_ISO_ERR_FORMAT;
    }
    max_sectors = iso->total_bytes / stride;
    if (lba > max_sectors) {
        return OW_ISO_ERR_TRUNCATED;
    }
    byte_off = lba * stride + data_off;
    return iso_read_raw(iso, byte_off, out_sector, OW_ISO_SECTOR_COOKED);
}

/* ---------------------------------------------------------------------------
 * Path Normalization & Hash Index
 * --------------------------------------------------------------------------- */

static int iso_normalize_query(const char *in_path, char *out_buf, size_t out_cap)
{
    size_t out_len = 0u;
    const char *p = in_path;

    if (in_path == NULL || out_buf == NULL || out_cap < 2u) {
        return OW_ISO_ERR_INVALID;
    }
    while (*p == '/' || *p == '\\') {
        p++;
    }
    while (*p != '\0') {
        const char *seg_start;
        size_t seg_len;
        size_t i;

        while (*p == '/' || *p == '\\') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        seg_start = p;
        while (*p != '\0' && *p != '/' && *p != '\\') {
            if ((uint8_t)*p < 0x20u) {
                return OW_ISO_ERR_INVALID;
            }
            p++;
        }
        seg_len = (size_t)(p - seg_start);
        if (seg_len == 1u && seg_start[0] == '.') {
            continue;
        }
        if (seg_len == 2u && seg_start[0] == '.' && seg_start[1] == '.') {
            return OW_ISO_ERR_INVALID;
        }

        if (out_len > 0u) {
            if (out_len + 1u >= out_cap) {
                return OW_ISO_ERR_TRUNCATED;
            }
            out_buf[out_len++] = '/';
        }
        if (out_len + seg_len >= out_cap) {
            return OW_ISO_ERR_TRUNCATED;
        }
        for (i = 0u; i < seg_len; i++) {
            out_buf[out_len++] = (char)iso_ascii_lower((uint8_t)seg_start[i]);
        }
    }

    if (out_len == 0u) {
        return OW_ISO_ERR_INVALID;
    }
    out_buf[out_len] = '\0';
    return OW_ISO_OK;
}

static int iso_ht_grow(ow_iso9660 *iso, size_t new_cap)
{
    ow_iso_hash_slot *slots;
    size_t mask = new_cap - 1u;
    size_t i;

    slots = (ow_iso_hash_slot *)calloc(new_cap, sizeof(ow_iso_hash_slot));
    if (slots == NULL) {
        return OW_ISO_ERR_NOMEM;
    }
    if (iso->ht_slots != NULL) {
        for (i = 0u; i < iso->ht_cap; i++) {
            if (iso->ht_slots[i].occupied) {
                size_t idx = (size_t)(iso->ht_slots[i].hash & mask);
                while (slots[idx].occupied) {
                    idx = (idx + 1u) & mask;
                }
                slots[idx] = iso->ht_slots[i];
            }
        }
        free(iso->ht_slots);
    }
    iso->ht_slots = slots;
    iso->ht_cap = new_cap;
    return OW_ISO_OK;
}

static int iso_add_entry(ow_iso9660 *iso, const char *rel_path,
                         uint32_t extent_lba, uint32_t size, int is_dir)
{
    char key[OW_ISO_MAX_PATH];
    uint64_t h;
    size_t mask;
    size_t idx;
    size_t entry_idx;
    int rc;

    if (iso->entry_count >= OW_ISO_MAX_ENTRIES) {
        return OW_ISO_ERR_FORMAT;
    }
    if (strlen(rel_path) >= OW_ISO_MAX_PATH) {
        return OW_ISO_OK; /* skip overly long path safely */
    }
    rc = iso_normalize_query(rel_path, key, sizeof(key));
    if (rc != OW_ISO_OK) {
        return OW_ISO_OK;
    }

    if (iso->ht_cap == 0u) {
        rc = iso_ht_grow(iso, 256u);
        if (rc != OW_ISO_OK) return rc;
    } else if ((iso->ht_count + 1u) * 10u >= iso->ht_cap * 6u) {
        rc = iso_ht_grow(iso, iso->ht_cap * 2u);
        if (rc != OW_ISO_OK) return rc;
    }

    h = iso_fnv1a_64(key);
    mask = iso->ht_cap - 1u;
    idx = (size_t)(h & mask);
    while (iso->ht_slots[idx].occupied) {
        if (iso->ht_slots[idx].hash == h &&
            strcmp(iso->ht_slots[idx].key_lower, key) == 0) {
            /* Update existing entry deterministically (keeps highest version/last extent). */
            size_t existing = iso->ht_slots[idx].entry_index;
            iso->entries[existing].extent_lba = extent_lba;
            iso->entries[existing].size = size;
            iso->entries[existing].is_dir = is_dir ? 1 : 0;
            return OW_ISO_OK;
        }
        idx = (idx + 1u) & mask;
    }

    if (iso->entry_count == iso->entry_cap) {
        size_t new_cap = (iso->entry_cap == 0u) ? 128u : (iso->entry_cap * 2u);
        ow_iso9660_entry *grown = (ow_iso9660_entry *)realloc(
            iso->entries, new_cap * sizeof(ow_iso9660_entry));
        if (grown == NULL) {
            return OW_ISO_ERR_NOMEM;
        }
        iso->entries = grown;
        iso->entry_cap = new_cap;
    }

    entry_idx = iso->entry_count;
    memset(&iso->entries[entry_idx], 0, sizeof(ow_iso9660_entry));
    strcpy(iso->entries[entry_idx].rel_path, rel_path);
    iso->entries[entry_idx].extent_lba = extent_lba;
    iso->entries[entry_idx].size = size;
    iso->entries[entry_idx].is_dir = is_dir ? 1 : 0;

    iso->ht_slots[idx].key_lower = iso_strdup(key);
    if (iso->ht_slots[idx].key_lower == NULL) {
        return OW_ISO_ERR_NOMEM;
    }
    iso->ht_slots[idx].hash = h;
    iso->ht_slots[idx].entry_index = entry_idx;
    iso->ht_slots[idx].occupied = 1;
    iso->ht_count++;
    iso->entry_count++;

    if (is_dir) {
        iso->info.dir_count++;
    } else {
        iso->info.file_count++;
    }
    return OW_ISO_OK;
}

/* ---------------------------------------------------------------------------
 * Filename Decoding (ISO 9660 ASCII & Joliet UCS-2BE -> UTF-8)
 * --------------------------------------------------------------------------- */

static void trim_ascii_field(const uint8_t *src, size_t src_len, char *dst, size_t dst_cap)
{
    size_t len = src_len;
    size_t out = 0u;
    size_t i;

    if (dst_cap == 0u) return;
    while (len > 0u && (src[len - 1u] == ' ' || src[len - 1u] == '\0')) {
        len--;
    }
    for (i = 0u; i < len && out + 1u < dst_cap; i++) {
        uint8_t c = src[i];
        if (c >= 0x20u && c < 0x7Fu) {
            dst[out++] = (char)c;
        }
    }
    dst[out] = '\0';
}

static size_t decode_ucs2be_to_utf8(const uint8_t *src, size_t src_bytes,
                                    char *dst, size_t dst_cap)
{
    size_t pairs = src_bytes / 2u;
    size_t out = 0u;
    size_t i;

    if (dst_cap == 0u) return 0u;
    for (i = 0u; i < pairs; i++) {
        uint16_t cp = (uint16_t)(((uint16_t)src[i * 2u] << 8u) | (uint16_t)src[i * 2u + 1u]);
        if (cp == 0u) {
            break;
        }
        if (cp < 0x80u) {
            if (out + 1u >= dst_cap) break;
            dst[out++] = (char)cp;
        } else if (cp < 0x800u) {
            if (out + 2u >= dst_cap) break;
            dst[out++] = (char)(0xC0u | (cp >> 6u));
            dst[out++] = (char)(0x80u | (cp & 0x3Fu));
        } else {
            if (out + 3u >= dst_cap) break;
            dst[out++] = (char)(0xE0u | (cp >> 12u));
            dst[out++] = (char)(0x80u | ((cp >> 6u) & 0x3Fu));
            dst[out++] = (char)(0x80u | (cp & 0x3Fu));
        }
    }
    dst[out] = '\0';
    return out;
}

static int decode_dir_entry_name(const uint8_t *raw_id, size_t id_len,
                                 int is_joliet, int is_dir,
                                 char *out_name, size_t out_cap)
{
    size_t len;
    size_t i;
    char *semi;

    if (id_len == 0u || out_cap < 2u) {
        return 0;
    }
    /* Skip '.' (0x00) and '..' (0x01) special directory entries. */
    if (id_len == 1u && (raw_id[0] == 0x00u || raw_id[0] == 0x01u)) {
        return 0;
    }

    if (is_joliet) {
        len = decode_ucs2be_to_utf8(raw_id, id_len, out_name, out_cap);
    } else {
        len = (id_len < out_cap - 1u) ? id_len : (out_cap - 1u);
        memcpy(out_name, raw_id, len);
        out_name[len] = '\0';
    }

    /* Strip ISO 9660 ';1' file version suffix. */
    semi = strrchr(out_name, ';');
    if (semi != NULL) {
        *semi = '\0';
        len = (size_t)(semi - out_name);
    }

    /* Strip trailing space/NUL padding if present. */
    while (len > 0u && out_name[len - 1u] == ' ') {
        out_name[--len] = '\0';
    }

    /* ISO 9660 appends a trailing '.' when a file has no extension (e.g. "README."). */
    if (!is_dir && len > 1u && out_name[len - 1u] == '.') {
        out_name[--len] = '\0';
    }

    if (len == 0u) {
        return 0;
    }
    if ((len == 1u && out_name[0] == '.') ||
        (len == 2u && out_name[0] == '.' && out_name[1] == '.')) {
        return 0;
    }

    /* Reject unsafe path separators, drive colons, or control bytes. */
    for (i = 0u; i < len; i++) {
        uint8_t c = (uint8_t)out_name[i];
        if (c < 0x20u || c == '/' || c == '\\' || c == ':') {
            return 0;
        }
    }
    return 1;
}

/* ---------------------------------------------------------------------------
 * Directory Tree Walk (Iterative/Bounded Recursion with Cycle Guard)
 * --------------------------------------------------------------------------- */

typedef struct iso_walk_ctx {
    ow_iso9660 *iso;
    int         is_joliet;
    uint64_t   *visited_lbas;
    size_t      visited_count;
    size_t      visited_cap;
} iso_walk_ctx;

static int visited_has_or_add(iso_walk_ctx *w, uint64_t lba)
{
    size_t i;
    for (i = 0u; i < w->visited_count; i++) {
        if (w->visited_lbas[i] == lba) {
            return 1;
        }
    }
    if (w->visited_count == w->visited_cap) {
        size_t new_cap = (w->visited_cap == 0u) ? 64u : (w->visited_cap * 2u);
        uint64_t *grown = (uint64_t *)realloc(w->visited_lbas, new_cap * sizeof(uint64_t));
        if (grown == NULL) {
            return -1;
        }
        w->visited_lbas = grown;
        w->visited_cap = new_cap;
    }
    w->visited_lbas[w->visited_count++] = lba;
    return 0;
}

static int walk_directory(iso_walk_ctx *w, uint64_t dir_lba, uint32_t dir_len,
                          const char *prefix, uint32_t depth)
{
    uint32_t sectors;
    uint32_t s;
    uint8_t *dir_buf = NULL;
    int seen;
    int rc = OW_ISO_OK;

    if (depth > OW_ISO_MAX_DIR_DEPTH) {
        return OW_ISO_OK;
    }
    if (dir_len == 0u || dir_len > OW_ISO_MAX_DIR_BYTES || dir_lba > (uint64_t)UINT32_MAX) {
        return OW_ISO_ERR_FORMAT;
    }
    seen = visited_has_or_add(w, dir_lba);
    if (seen < 0) {
        return OW_ISO_ERR_NOMEM;
    }
    if (seen > 0) {
        return OW_ISO_OK; /* prevent directory cycle & varying-len amplification */
    }

    sectors = (dir_len + OW_ISO_SECTOR_COOKED - 1u) / OW_ISO_SECTOR_COOKED;
    dir_buf = (uint8_t *)malloc((size_t)sectors * OW_ISO_SECTOR_COOKED);
    if (dir_buf == NULL) {
        return OW_ISO_ERR_NOMEM;
    }

    for (s = 0u; s < sectors; s++) {
        rc = iso_read_sector(w->iso, dir_lba + (uint64_t)s, dir_buf + (size_t)s * OW_ISO_SECTOR_COOKED);
        if (rc != OW_ISO_OK) {
            free(dir_buf);
            return rc;
        }
    }

    for (s = 0u; s < sectors; s++) {
        size_t sec_base = (size_t)s * OW_ISO_SECTOR_COOKED;
        size_t sec_limit = OW_ISO_SECTOR_COOKED;
        size_t pos = 0u;

        if (sec_base >= (size_t)dir_len) {
            break;
        }
        if ((size_t)dir_len - sec_base < sec_limit) {
            sec_limit = (size_t)dir_len - sec_base;
        }

        while (pos < sec_limit) {
            const uint8_t *rec = dir_buf + sec_base + pos;
            uint8_t rec_len = rec[0];
            uint8_t ext_attr_len;
            uint64_t child_lba64;
            uint32_t child_size;
            uint8_t flags;
            uint8_t id_len;
            int is_dir;
            char name[256];
            char full_rel[OW_ISO_MAX_PATH];

            if (rec_len == 0u) {
                /* ISO 9660 padding to end of current 2048B sector. */
                break;
            }
            if (rec_len < 33u || pos + (size_t)rec_len > sec_limit) {
                break;
            }

            ext_attr_len = rec[1];
            child_lba64  = (uint64_t)rd_le32(rec + 2u) + (uint64_t)ext_attr_len;
            child_size   = rd_le32(rec + 10u);
            flags        = rec[25];
            id_len       = rec[32];
            is_dir       = ((flags & 0x02u) != 0u) ? 1 : 0;

            pos += (size_t)rec_len;

            if (child_lba64 > (uint64_t)UINT32_MAX) {
                free(dir_buf);
                return OW_ISO_ERR_FORMAT;
            }
            if (33u + (size_t)id_len > (size_t)rec_len) {
                continue;
            }
            if (!decode_dir_entry_name(rec + 33u, (size_t)id_len,
                                       w->is_joliet, is_dir, name, sizeof(name))) {
                continue;
            }

            if (prefix[0] == '\0') {
                if (strlen(name) >= sizeof(full_rel)) {
                    continue;
                }
                strcpy(full_rel, name);
            } else {
                int n = snprintf(full_rel, sizeof(full_rel), "%s/%s", prefix, name);
                if (n < 0 || (size_t)n >= sizeof(full_rel)) {
                    continue;
                }
            }

            rc = iso_add_entry(w->iso, full_rel, (uint32_t)child_lba64, child_size, is_dir);
            if (rc != OW_ISO_OK) {
                free(dir_buf);
                return rc;
            }

            if (is_dir) {
                rc = walk_directory(w, child_lba64, child_size, full_rel, depth + 1u);
                if (rc != OW_ISO_OK) {
                    free(dir_buf);
                    return rc;
                }
            }
        }
    }

    free(dir_buf);
    return OW_ISO_OK;
}

/* ---------------------------------------------------------------------------
 * Sector Stride Detection & Volume Descriptor Parsing
 * --------------------------------------------------------------------------- */

static int detect_joliet_level(const uint8_t esc[32])
{
    if (esc[0] == 0x25u && esc[1] == 0x2Fu) {
        if (esc[2] == 0x45u) return 3; /* UCS-2 Level 3 */
        if (esc[2] == 0x43u) return 2; /* UCS-2 Level 2 */
        if (esc[2] == 0x40u) return 1; /* UCS-2 Level 1 */
    }
    return 0;
}

static int probe_sector_geometry(ow_iso9660 *iso)
{
    static const uint8_t raw_cd_sync[12] = {
        0x00u, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
        0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0x00u
    };
    static const struct {
        uint32_t stride;
        uint32_t data_off;
        uint8_t  expected_mode;
    } candidates[3] = {
        { OW_ISO_SECTOR_COOKED,  0u,  0u }, /* Standard 2048B .iso */
        { OW_ISO_SECTOR_RAW2352, 16u, 1u }, /* Raw 2352B Mode 1 .bin */
        { OW_ISO_SECTOR_RAW2352, 24u, 2u }  /* Raw 2352B Mode 2 Form 1 .bin */
    };
    size_t i;

    for (i = 0u; i < 3u; i++) {
        uint8_t sec[OW_ISO_SECTOR_COOKED];
        if (candidates[i].stride == OW_ISO_SECTOR_RAW2352) {
            uint8_t raw_hdr[16];
            if (iso_read_raw(iso, 16ULL * OW_ISO_SECTOR_RAW2352, raw_hdr, sizeof(raw_hdr)) != OW_ISO_OK) {
                continue;
            }
            if (memcmp(raw_hdr, raw_cd_sync, sizeof(raw_cd_sync)) != 0 ||
                raw_hdr[15] != candidates[i].expected_mode) {
                continue;
            }
        }
        iso->info.sector_stride = candidates[i].stride;
        iso->info.data_offset   = candidates[i].data_off;
        if (iso_read_sector(iso, 16ULL, sec) == OW_ISO_OK) {
            if (memcmp(sec + 1u, "CD001", 5u) == 0 && sec[6] == 1u) {
                return OW_ISO_OK;
            }
        }
    }
    return OW_ISO_ERR_FORMAT;
}

static int parse_iso_volume(ow_iso9660 *iso)
{
    uint32_t vd_lba;
    int have_pvd = 0;
    uint64_t pvd_root_lba = 0u;
    uint32_t pvd_root_len = 0u;
    int best_joliet_lvl = 0;
    uint64_t joliet_root_lba = 0u;
    uint32_t joliet_root_len = 0u;
    char joliet_vol_id[64];
    iso_walk_ctx walk;
    int rc;

    joliet_vol_id[0] = '\0';

    rc = probe_sector_geometry(iso);
    if (rc != OW_ISO_OK) {
        return rc;
    }

    for (vd_lba = 16u; vd_lba < 16u + OW_ISO_MAX_VD_SECTORS; vd_lba++) {
        uint8_t sec[OW_ISO_SECTOR_COOKED];
        uint8_t vd_type;

        rc = iso_read_sector(iso, (uint64_t)vd_lba, sec);
        if (rc != OW_ISO_OK) {
            break;
        }
        if (memcmp(sec + 1u, "CD001", 5u) != 0) {
            break;
        }
        vd_type = sec[0];
        if (vd_type == 255u) {
            break; /* Volume Descriptor Set Terminator */
        }

        if (vd_type == 1u && !have_pvd) {
            uint16_t blk_sz = rd_le16(sec + 128u);
            if (blk_sz != OW_ISO_SECTOR_COOKED) {
                return OW_ISO_ERR_FORMAT;
            }
            iso->info.volume_blocks = rd_le32(sec + 80u);
            trim_ascii_field(sec + 40u, 32u, iso->info.volume_id, sizeof(iso->info.volume_id));
            pvd_root_lba = (uint64_t)rd_le32(sec + 156u + 2u) + (uint64_t)sec[156u + 1u];
            pvd_root_len = rd_le32(sec + 156u + 10u);
            if (pvd_root_lba > (uint64_t)UINT32_MAX) {
                return OW_ISO_ERR_FORMAT;
            }
            have_pvd = 1;
        } else if (vd_type == 2u) {
            int lvl = detect_joliet_level(sec + 88u);
            uint16_t blk_sz = rd_le16(sec + 128u);
            if (lvl > best_joliet_lvl && blk_sz == OW_ISO_SECTOR_COOKED) {
                uint64_t j_lba = (uint64_t)rd_le32(sec + 156u + 2u) + (uint64_t)sec[156u + 1u];
                if (j_lba <= (uint64_t)UINT32_MAX) {
                    best_joliet_lvl = lvl;
                    joliet_root_lba = j_lba;
                    joliet_root_len = rd_le32(sec + 156u + 10u);
                    decode_ucs2be_to_utf8(sec + 40u, 32u, joliet_vol_id, sizeof(joliet_vol_id));
                    {
                        size_t jlen = strlen(joliet_vol_id);
                        while (jlen > 0u && joliet_vol_id[jlen - 1u] == ' ') {
                            joliet_vol_id[--jlen] = '\0';
                        }
                    }
                }
            }
        }
    }

    if (!have_pvd) {
        return OW_ISO_ERR_FORMAT;
    }

    memset(&walk, 0, sizeof(walk));
    walk.iso = iso;
    if (best_joliet_lvl > 0 && joliet_root_len > 0u) {
        iso->info.has_joliet = 1;
        walk.is_joliet = 1;
        if (joliet_vol_id[0] != '\0') {
            snprintf(iso->info.volume_id, sizeof(iso->info.volume_id), "%s", joliet_vol_id);
        }
        rc = walk_directory(&walk, joliet_root_lba, joliet_root_len, "", 0u);
    } else {
        iso->info.has_joliet = 0;
        walk.is_joliet = 0;
        rc = walk_directory(&walk, pvd_root_lba, pvd_root_len, "", 0u);
    }

    free(walk.visited_lbas);
    return rc;
}

/* ---------------------------------------------------------------------------
 * Public API
 * --------------------------------------------------------------------------- */

int ow_iso9660_open_file(const char *path, ow_iso9660 **out_iso)
{
    ow_iso9660 *iso;
    int rc;

    if (out_iso == NULL || path == NULL || path[0] == '\0') {
        return OW_ISO_ERR_INVALID;
    }
    *out_iso = NULL;

    iso = (ow_iso9660 *)calloc(1u, sizeof(ow_iso9660));
    if (iso == NULL) {
        return OW_ISO_ERR_NOMEM;
    }

    iso->fp = fopen(path, "rb");
    if (iso->fp == NULL) {
        free(iso);
        return OW_ISO_ERR_IO;
    }
    if (iso_file_size64(iso->fp, &iso->total_bytes) != 0) {
        ow_iso9660_close(iso);
        return OW_ISO_ERR_IO;
    }

    rc = parse_iso_volume(iso);
    if (rc != OW_ISO_OK) {
        ow_iso9660_close(iso);
        return rc;
    }

    *out_iso = iso;
    return OW_ISO_OK;
}

int ow_iso9660_open_memory(const uint8_t *data, size_t len, int copy_data,
                           ow_iso9660 **out_iso)
{
    ow_iso9660 *iso;
    int rc;

    if (out_iso == NULL || data == NULL || len < 17u * OW_ISO_SECTOR_COOKED) {
        return (out_iso == NULL || data == NULL) ? OW_ISO_ERR_INVALID : OW_ISO_ERR_FORMAT;
    }
    *out_iso = NULL;

    iso = (ow_iso9660 *)calloc(1u, sizeof(ow_iso9660));
    if (iso == NULL) {
        return OW_ISO_ERR_NOMEM;
    }

    if (copy_data) {
        iso->mem_owned = (uint8_t *)malloc(len);
        if (iso->mem_owned == NULL) {
            free(iso);
            return OW_ISO_ERR_NOMEM;
        }
        memcpy(iso->mem_owned, data, len);
        iso->mem = iso->mem_owned;
    } else {
        iso->mem = data;
    }
    iso->total_bytes = (uint64_t)len;

    rc = parse_iso_volume(iso);
    if (rc != OW_ISO_OK) {
        ow_iso9660_close(iso);
        return rc;
    }

    *out_iso = iso;
    return OW_ISO_OK;
}

void ow_iso9660_close(ow_iso9660 *iso)
{
    size_t i;
    if (iso == NULL) {
        return;
    }
    if (iso->fp != NULL) {
        fclose(iso->fp);
    }
    free(iso->mem_owned);
    free(iso->entries);
    if (iso->ht_slots != NULL) {
        for (i = 0u; i < iso->ht_cap; i++) {
            if (iso->ht_slots[i].occupied) {
                free(iso->ht_slots[i].key_lower);
            }
        }
        free(iso->ht_slots);
    }
    free(iso);
}

int ow_iso9660_get_info(const ow_iso9660 *iso, ow_iso9660_info *out_info)
{
    if (iso == NULL || out_info == NULL) {
        return OW_ISO_ERR_INVALID;
    }
    *out_info = iso->info;
    return OW_ISO_OK;
}

int ow_iso9660_foreach(const ow_iso9660 *iso, ow_iso9660_enum_fn cb, void *ctx)
{
    size_t i;
    if (iso == NULL || cb == NULL) {
        return OW_ISO_ERR_INVALID;
    }
    for (i = 0u; i < iso->entry_count; i++) {
        int rc = cb(&iso->entries[i], ctx);
        if (rc != 0) {
            return rc;
        }
    }
    return OW_ISO_OK;
}

int ow_iso9660_find(const ow_iso9660 *iso, const char *rel_path,
                    ow_iso9660_entry *out_entry)
{
    char key[OW_ISO_MAX_PATH];
    uint64_t h;
    size_t mask;
    size_t idx;
    int rc;

    if (iso == NULL || rel_path == NULL) {
        return OW_ISO_ERR_INVALID;
    }
    if (iso->ht_slots == NULL || iso->ht_cap == 0u || iso->ht_count == 0u) {
        return 0;
    }

    rc = iso_normalize_query(rel_path, key, sizeof(key));
    if (rc != OW_ISO_OK) {
        return rc;
    }

    h = iso_fnv1a_64(key);
    mask = iso->ht_cap - 1u;
    idx = (size_t)(h & mask);
    while (iso->ht_slots[idx].occupied) {
        if (iso->ht_slots[idx].hash == h &&
            strcmp(iso->ht_slots[idx].key_lower, key) == 0) {
            if (out_entry != NULL) {
                *out_entry = iso->entries[iso->ht_slots[idx].entry_index];
            }
            return 1;
        }
        idx = (idx + 1u) & mask;
    }
    return 0;
}

int ow_iso9660_read_entry(const ow_iso9660 *iso, const ow_iso9660_entry *entry,
                          uint8_t **out_data, size_t *out_size)
{
    uint8_t *buf;
    size_t remaining;
    size_t written = 0u;
    uint64_t cur_lba;
    uint64_t stride;
    uint64_t data_off;

    if (iso == NULL || entry == NULL || out_data == NULL || out_size == NULL) {
        return OW_ISO_ERR_INVALID;
    }
    *out_data = NULL;
    *out_size = 0u;

    if (entry->is_dir) {
        return OW_ISO_ERR_INVALID;
    }
    if (entry->size > OW_ISO_MAX_FILE_BYTES) {
        return OW_ISO_ERR_NOMEM;
    }

    stride   = (uint64_t)iso->info.sector_stride;
    data_off = (uint64_t)iso->info.data_offset;
    if (stride < OW_ISO_SECTOR_COOKED || data_off > stride - OW_ISO_SECTOR_COOKED) {
        return OW_ISO_ERR_FORMAT;
    }

    if (entry->size > 0u) {
        uint64_t sectors_needed = ((uint64_t)entry->size + OW_ISO_SECTOR_COOKED - 1u) / OW_ISO_SECTOR_COOKED;
        uint64_t last_lba = (uint64_t)entry->extent_lba + (sectors_needed - 1u);
        uint32_t last_chunk = entry->size % OW_ISO_SECTOR_COOKED;
        uint64_t max_sectors = iso->total_bytes / stride;
        uint64_t end_byte;
        if (last_chunk == 0u) last_chunk = OW_ISO_SECTOR_COOKED;
        if (last_lba > (uint64_t)UINT32_MAX || last_lba > max_sectors) {
            return OW_ISO_ERR_TRUNCATED;
        }
        end_byte = last_lba * stride + data_off + (uint64_t)last_chunk;
        if (end_byte > iso->total_bytes) {
            return OW_ISO_ERR_TRUNCATED;
        }
    }

    buf = (uint8_t *)malloc((size_t)entry->size + 1u);
    if (buf == NULL) {
        return OW_ISO_ERR_NOMEM;
    }

    remaining = (size_t)entry->size;
    cur_lba = (uint64_t)entry->extent_lba;
    while (remaining > 0u) {
        size_t chunk = (remaining < OW_ISO_SECTOR_COOKED) ? remaining : OW_ISO_SECTOR_COOKED;
        uint64_t off = cur_lba * stride + data_off;
        int rc = iso_read_raw(iso, off, buf + written, chunk);
        if (rc != OW_ISO_OK) {
            free(buf);
            return rc;
        }
        written += chunk;
        remaining -= chunk;
        cur_lba++;
    }
    buf[(size_t)entry->size] = 0u;

    *out_data = buf;
    *out_size = (size_t)entry->size;
    return OW_ISO_OK;
}

int ow_iso9660_read_path(const ow_iso9660 *iso, const char *rel_path,
                         uint8_t **out_data, size_t *out_size)
{
    ow_iso9660_entry ent;
    int found;

    if (out_data != NULL) *out_data = NULL;
    if (out_size != NULL) *out_size = 0u;
    if (iso == NULL || rel_path == NULL || out_data == NULL || out_size == NULL) {
        return OW_ISO_ERR_INVALID;
    }

    found = ow_iso9660_find(iso, rel_path, &ent);
    if (found < 0) {
        return found;
    }
    if (found == 0) {
        return OW_ISO_ERR_NOT_FOUND;
    }
    return ow_iso9660_read_entry(iso, &ent, out_data, out_size);
}

void ow_iso9660_free(void *ptr)
{
    free(ptr);
}

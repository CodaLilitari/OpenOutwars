#include "vfs/ow_pe_rsrc.h"

#include <stdlib.h>
#include <string.h>

/* Adversarial safety ceilings for untrusted PE resource trees */
#define OW_PE_MAX_SECTIONS        96u
#define OW_PE_MAX_DIR_VISITS      4096u
#define OW_PE_MAX_STRING_BLOCKS   16384u
#define OW_PE_MAX_ENTRIES         131072u
#define OW_PE_MAX_ARENA_BYTES     (16u * 1024u * 1024u)
#define OW_PE_RT_STRING           6u
#define OW_PE_LANG_EN_US          0x0409u

typedef struct pe_section {
    char     name[9];
    uint32_t virtual_size;
    uint32_t virtual_addr;
    uint32_t raw_size;
    uint32_t raw_off;
} pe_section;

typedef struct pe_str_entry {
    uint32_t id;
    uint32_t offset;
    uint32_t length;
    uint32_t lang_id;
} pe_str_entry;

struct ow_pe_string_table {
    pe_str_entry *entries;
    uint32_t      count;
    uint32_t      cap;
    uint32_t      min_id;
    uint32_t      max_id;
    char         *arena;
    size_t        arena_len;
    size_t        arena_cap;
};

typedef struct pe_parse_ctx {
    const uint8_t      *data;
    size_t              size;
    pe_section          sections[OW_PE_MAX_SECTIONS];
    uint32_t            section_count;
    size_t              rsrc_off;
    size_t              rsrc_span;
    uint32_t            dir_visits;
    uint32_t            block_visits;
    uint32_t            path_stack[4];
    ow_pe_string_table *tbl;
} pe_parse_ctx;

static uint16_t rd_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
}

static uint32_t rd_le32(const uint8_t *p)
{
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) |
           ((uint32_t)p[3] << 24u);
}

static int pe_rva_to_file_off(const pe_parse_ctx *ctx, uint32_t rva,
                              size_t *out_off, size_t *out_avail)
{
    uint32_t i;
    for (i = 0u; i < ctx->section_count; i++) {
        const pe_section *s = &ctx->sections[i];
        uint32_t span = (s->virtual_size > s->raw_size) ? s->virtual_size : s->raw_size;
        if (span == 0u) {
            continue;
        }
        if (rva >= s->virtual_addr && (uint64_t)(rva - s->virtual_addr) < (uint64_t)span) {
            uint64_t delta = (uint64_t)(rva - s->virtual_addr);
            uint64_t foff;
            size_t avail_file;
            size_t avail_sec;
            if (delta >= (uint64_t)s->raw_size) {
                return -1;
            }
            foff = (uint64_t)s->raw_off + delta;
            if (foff >= (uint64_t)ctx->size) {
                return -1;
            }
            avail_file = ctx->size - (size_t)foff;
            avail_sec  = (size_t)((uint64_t)s->raw_size - delta);
            *out_off   = (size_t)foff;
            if (out_avail != NULL) {
                *out_avail = (avail_sec < avail_file) ? avail_sec : avail_file;
            }
            return 0;
        }
    }
    return -1;
}

static int tbl_arena_reserve(ow_pe_string_table *tbl, size_t add_bytes)
{
    size_t need;
    size_t ncap;
    char *na;

    if (add_bytes > OW_PE_MAX_ARENA_BYTES || tbl->arena_len > OW_PE_MAX_ARENA_BYTES - add_bytes) {
        return -1;
    }
    need = tbl->arena_len + add_bytes;
    if (need <= tbl->arena_cap) {
        return 0;
    }
    ncap = (tbl->arena_cap == 0u) ? 4096u : tbl->arena_cap;
    while (ncap < need) {
        if (ncap > OW_PE_MAX_ARENA_BYTES / 2u) {
            ncap = OW_PE_MAX_ARENA_BYTES;
            break;
        }
        ncap *= 2u;
    }
    if (ncap < need) {
        return -1;
    }
    na = (char *)realloc(tbl->arena, ncap);
    if (na == NULL) {
        return -1;
    }
    tbl->arena     = na;
    tbl->arena_cap = ncap;
    return 0;
}

static int tbl_push_utf16le(ow_pe_string_table *tbl, uint32_t id, uint32_t lang_id,
                            const uint8_t *utf16, size_t u16_units)
{
    size_t start_off;
    size_t i;
    size_t max_utf8;
    char *dst;
    size_t out_n = 0u;

    if (u16_units == 0u) {
        return 0;
    }
    if (tbl->count >= OW_PE_MAX_ENTRIES) {
        return -1;
    }
    if (u16_units > (OW_PE_MAX_ARENA_BYTES / 3u)) {
        return -1;
    }
    /* Worst-case UTF-16 -> UTF-8 expansion is 3 bytes per code unit + NUL */
    max_utf8 = u16_units * 3u + 1u;
    if (tbl_arena_reserve(tbl, max_utf8) != 0) {
        return -1;
    }

    if (tbl->count == tbl->cap) {
        uint32_t ncap = (tbl->cap == 0u) ? 256u : (tbl->cap * 2u);
        pe_str_entry *ne;
        if (ncap > OW_PE_MAX_ENTRIES) {
            ncap = OW_PE_MAX_ENTRIES;
        }
        if (ncap <= tbl->cap) {
            return -1;
        }
        ne = (pe_str_entry *)realloc(tbl->entries, (size_t)ncap * sizeof(pe_str_entry));
        if (ne == NULL) {
            return -1;
        }
        tbl->entries = ne;
        tbl->cap     = ncap;
    }

    start_off = tbl->arena_len;
    dst = tbl->arena + start_off;

    for (i = 0u; i < u16_units; i++) {
        uint32_t cp = rd_le16(utf16 + i * 2u);
        if (cp >= 0xD800u && cp <= 0xDBFFu) {
            if (i + 1u < u16_units) {
                uint32_t lo = rd_le16(utf16 + (i + 1u) * 2u);
                if (lo >= 0xDC00u && lo <= 0xDFFFu) {
                    cp = 0x10000u + (((cp - 0xD800u) << 10u) | (lo - 0xDC00u));
                    i++;
                } else {
                    cp = 0xFFFDu;
                }
            } else {
                cp = 0xFFFDu;
            }
        } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
            cp = 0xFFFDu;
        }

        if (cp < 0x80u) {
            dst[out_n++] = (char)cp;
        } else if (cp < 0x800u) {
            dst[out_n++] = (char)(0xC0u | (cp >> 6u));
            dst[out_n++] = (char)(0x80u | (cp & 0x3Fu));
        } else if (cp < 0x10000u) {
            dst[out_n++] = (char)(0xE0u | (cp >> 12u));
            dst[out_n++] = (char)(0x80u | ((cp >> 6u) & 0x3Fu));
            dst[out_n++] = (char)(0x80u | (cp & 0x3Fu));
        } else {
            dst[out_n++] = (char)(0xF0u | (cp >> 18u));
            dst[out_n++] = (char)(0x80u | ((cp >> 12u) & 0x3Fu));
            dst[out_n++] = (char)(0x80u | ((cp >> 6u) & 0x3Fu));
            dst[out_n++] = (char)(0x80u | (cp & 0x3Fu));
        }
    }
    dst[out_n] = '\0';
    tbl->arena_len = start_off + out_n + 1u;

    tbl->entries[tbl->count].id      = id;
    tbl->entries[tbl->count].offset  = (uint32_t)start_off;
    tbl->entries[tbl->count].length  = (uint32_t)out_n;
    tbl->entries[tbl->count].lang_id = lang_id;
    tbl->count++;
    return 0;
}

static int pe_parse_string_block(pe_parse_ctx *ctx, uint32_t block_id,
                                 uint32_t lang_id, uint32_t data_entry_rel)
{
    size_t entry_off;
    uint32_t data_rva;
    uint32_t data_size;
    size_t body_off = 0u;
    size_t body_avail = 0u;
    const uint8_t *body;
    size_t pos = 0u;
    uint32_t slot;

    if (block_id == 0u || block_id > 0x10000u) {
        return -1;
    }
    if (ctx->block_visits >= OW_PE_MAX_STRING_BLOCKS) {
        return -1;
    }
    ctx->block_visits++;

    if ((size_t)data_entry_rel > ctx->rsrc_span ||
        ctx->rsrc_span - (size_t)data_entry_rel < 16u) {
        return -1;
    }
    entry_off = ctx->rsrc_off + (size_t)data_entry_rel;
    if (entry_off > ctx->size || ctx->size - entry_off < 16u) {
        return -1;
    }

    data_rva  = rd_le32(ctx->data + entry_off + 0u);
    data_size = rd_le32(ctx->data + entry_off + 4u);
    if (data_size == 0u) {
        return 0;
    }
    if (pe_rva_to_file_off(ctx, data_rva, &body_off, &body_avail) != 0) {
        return -1;
    }
    if ((size_t)data_size > body_avail) {
        return -1;
    }

    body = ctx->data + body_off;
    for (slot = 0u; slot < 16u && pos < (size_t)data_size; slot++) {
        uint16_t u16_len;
        size_t bytes_needed;
        if ((size_t)data_size - pos < 2u) {
            return -1;
        }
        u16_len = rd_le16(body + pos);
        pos += 2u;
        bytes_needed = (size_t)u16_len * 2u;
        if (bytes_needed > (size_t)data_size - pos) {
            return -1;
        }
        if (u16_len > 0u) {
            uint32_t sid = (block_id - 1u) * 16u + slot;
            if (tbl_push_utf16le(ctx->tbl, sid, lang_id, body + pos, (size_t)u16_len) != 0) {
                return -1;
            }
        }
        pos += bytes_needed;
    }
    return 0;
}

static int pe_walk_dir(pe_parse_ctx *ctx, uint32_t dir_rel, uint32_t depth,
                       uint32_t block_id)
{
    size_t node_off;
    uint16_t n_named;
    uint16_t n_id;
    uint32_t total;
    uint32_t i;

    if (depth >= 3u) {
        return -1;
    }
    if (ctx->dir_visits >= OW_PE_MAX_DIR_VISITS) {
        return -1;
    }
    /* Cycle detection along the active directory ancestry chain */
    for (i = 0u; i < depth; i++) {
        if (ctx->path_stack[i] == dir_rel) {
            return -1;
        }
    }
    ctx->path_stack[depth] = dir_rel;
    ctx->dir_visits++;

    if ((size_t)dir_rel > ctx->rsrc_span || ctx->rsrc_span - (size_t)dir_rel < 16u) {
        return -1;
    }
    node_off = ctx->rsrc_off + (size_t)dir_rel;
    if (node_off > ctx->size || ctx->size - node_off < 16u) {
        return -1;
    }

    n_named = rd_le16(ctx->data + node_off + 12u);
    n_id    = rd_le16(ctx->data + node_off + 14u);
    total   = (uint32_t)n_named + (uint32_t)n_id;

    if ((uint64_t)total * 8u > (uint64_t)(ctx->rsrc_span - (size_t)dir_rel - 16u)) {
        return -1;
    }

    for (i = 0u; i < total; i++) {
        size_t eoff = node_off + 16u + (size_t)i * 8u;
        uint32_t name_field   = rd_le32(ctx->data + eoff + 0u);
        uint32_t offset_field = rd_le32(ctx->data + eoff + 4u);
        int is_named = (name_field & 0x80000000u) != 0u;
        int is_dir   = (offset_field & 0x80000000u) != 0u;
        uint32_t child_rel = offset_field & 0x7FFFFFFFu;

        if (depth == 0u) {
            /* Level 0: Resource Type — only descend into RT_STRING (6) */
            if (!is_named && name_field == OW_PE_RT_STRING) {
                if (!is_dir) {
                    return -1;
                }
                if (pe_walk_dir(ctx, child_rel, 1u, 0u) != 0) {
                    return -1;
                }
            }
        } else if (depth == 1u) {
            /* Level 1: String Table Block ID (1-based; covers 16 IDs per block) */
            if (!is_named) {
                if (!is_dir) {
                    return -1;
                }
                if (pe_walk_dir(ctx, child_rel, 2u, name_field) != 0) {
                    return -1;
                }
            }
        } else {
            /* Level 2: Language leaf -> IMAGE_RESOURCE_DATA_ENTRY */
            if (is_dir) {
                return -1;
            }
            if (pe_parse_string_block(ctx, block_id,
                                      is_named ? 0u : name_field,
                                      child_rel) != 0) {
                return -1;
            }
        }
    }
    return 0;
}

static int cmp_str_entry(const void *a, const void *b)
{
    const pe_str_entry *ea = (const pe_str_entry *)a;
    const pe_str_entry *eb = (const pe_str_entry *)b;
    if (ea->id < eb->id) return -1;
    if (ea->id > eb->id) return 1;
    /* Prefer English US (0x0409) when multiple language blocks carry the same ID */
    if (ea->lang_id == OW_PE_LANG_EN_US && eb->lang_id != OW_PE_LANG_EN_US) return -1;
    if (eb->lang_id == OW_PE_LANG_EN_US && ea->lang_id != OW_PE_LANG_EN_US) return 1;
    if (ea->lang_id < eb->lang_id) return -1;
    if (ea->lang_id > eb->lang_id) return 1;
    return 0;
}

int ow_pe_string_table_parse(const uint8_t *data, size_t size,
                             ow_pe_string_table **out_tbl)
{
    pe_parse_ctx ctx;
    uint32_t pe_off;
    uint16_t nsec;
    uint16_t optsz;
    uint64_t sec_table_off;
    uint32_t i;
    uint32_t dd_rsrc_rva = 0u;
    uint32_t dd_rsrc_size = 0u;
    int found_rsrc = 0;

    if (out_tbl == NULL) {
        return -1;
    }
    *out_tbl = NULL;

    if (data == NULL || size < 0x40u) {
        return -1;
    }
    if (data[0] != 'M' || data[1] != 'Z') {
        return -1;
    }

    pe_off = rd_le32(data + 0x3Cu);
    if ((uint64_t)pe_off > (uint64_t)size || (uint64_t)size - (uint64_t)pe_off < 24u) {
        return -1;
    }
    if (memcmp(data + pe_off, "PE\0\0", 4u) != 0) {
        return -1;
    }

    nsec  = rd_le16(data + pe_off + 6u);
    optsz = rd_le16(data + pe_off + 20u);
    if (nsec == 0u || nsec > OW_PE_MAX_SECTIONS) {
        return -1;
    }

    sec_table_off = (uint64_t)pe_off + 24u + (uint64_t)optsz;
    if (sec_table_off > (uint64_t)size ||
        (uint64_t)nsec * 40u > (uint64_t)size - sec_table_off) {
        return -1;
    }

    memset(&ctx, 0, sizeof(ctx));
    ctx.data          = data;
    ctx.size          = size;
    ctx.section_count = nsec;

    /* Read Optional Header Resource Data Directory (index 2) if present */
    if (optsz >= 2u) {
        uint16_t magic = rd_le16(data + pe_off + 24u);
        uint32_t dd_off = 0u;
        uint32_t num_rva_off = 0u;
        if (magic == 0x010Bu && optsz >= 120u) {
            num_rva_off = pe_off + 24u + 92u;
            dd_off      = pe_off + 24u + 96u + 2u * 8u;
        } else if (magic == 0x020Bu && optsz >= 136u) {
            num_rva_off = pe_off + 24u + 108u;
            dd_off      = pe_off + 24u + 112u + 2u * 8u;
        }
        if (dd_off != 0u && (uint64_t)dd_off + 8u <= (uint64_t)size) {
            uint32_t nrva = rd_le32(data + num_rva_off);
            if (nrva > 2u) {
                dd_rsrc_rva  = rd_le32(data + dd_off + 0u);
                dd_rsrc_size = rd_le32(data + dd_off + 4u);
            }
        }
    }

    for (i = 0u; i < nsec; i++) {
        size_t o = (size_t)sec_table_off + (size_t)i * 40u;
        pe_section *s = &ctx.sections[i];
        memcpy(s->name, data + o, 8u);
        s->name[8]      = '\0';
        s->virtual_size = rd_le32(data + o + 8u);
        s->virtual_addr = rd_le32(data + o + 12u);
        s->raw_size     = rd_le32(data + o + 16u);
        s->raw_off      = rd_le32(data + o + 20u);
    }

    if (dd_rsrc_rva != 0u) {
        size_t roff = 0u, ravail = 0u;
        if (pe_rva_to_file_off(&ctx, dd_rsrc_rva, &roff, &ravail) == 0) {
            ctx.rsrc_off  = roff;
            ctx.rsrc_span = (dd_rsrc_size > 0u && (size_t)dd_rsrc_size < ravail)
                          ? (size_t)dd_rsrc_size : ravail;
            found_rsrc = 1;
        } else {
            return -1;
        }
    }
    if (!found_rsrc) {
        for (i = 0u; i < nsec; i++) {
            if (strcmp(ctx.sections[i].name, ".rsrc") == 0) {
                const pe_section *s = &ctx.sections[i];
                if ((size_t)s->raw_off >= size) {
                    return -1;
                }
                ctx.rsrc_off  = (size_t)s->raw_off;
                ctx.rsrc_span = size - ctx.rsrc_off;
                if (s->raw_size > 0u && (size_t)s->raw_size < ctx.rsrc_span) {
                    ctx.rsrc_span = (size_t)s->raw_size;
                }
                found_rsrc = 1;
                break;
            }
        }
    }

    ctx.tbl = (ow_pe_string_table *)calloc(1u, sizeof(ow_pe_string_table));
    if (ctx.tbl == NULL) {
        return -1;
    }

    if (!found_rsrc) {
        /* Valid PE with no .rsrc section -> empty string table */
        *out_tbl = ctx.tbl;
        return 0;
    }

    if (pe_walk_dir(&ctx, 0u, 0u, 0u) != 0) {
        ow_pe_string_table_free(ctx.tbl);
        return -1;
    }

    if (ctx.tbl->count > 0u) {
        uint32_t out_i = 0u;
        qsort(ctx.tbl->entries, ctx.tbl->count, sizeof(pe_str_entry), cmp_str_entry);
        for (i = 0u; i < ctx.tbl->count; i++) {
            if (out_i == 0u || ctx.tbl->entries[i].id != ctx.tbl->entries[out_i - 1u].id) {
                ctx.tbl->entries[out_i++] = ctx.tbl->entries[i];
            }
        }
        ctx.tbl->count  = out_i;
        ctx.tbl->min_id = ctx.tbl->entries[0].id;
        ctx.tbl->max_id = ctx.tbl->entries[out_i - 1u].id;
    }

    *out_tbl = ctx.tbl;
    return 0;
}

int ow_pe_string_table_load_vfs(const ow_vfs *vfs, const char *rel_path,
                                ow_pe_string_table **out_tbl)
{
    uint8_t *buf = NULL;
    size_t sz = 0u;
    int rc;

    if (out_tbl == NULL) {
        return -1;
    }
    *out_tbl = NULL;
    if (vfs == NULL || rel_path == NULL || rel_path[0] == '\0') {
        return -1;
    }
    if (ow_vfs_read_all(vfs, rel_path, &buf, &sz) != OW_VFS_OK) {
        return -1;
    }
    rc = ow_pe_string_table_parse(buf, sz, out_tbl);
    ow_vfs_free(buf);
    return rc;
}

void ow_pe_string_table_free(ow_pe_string_table *tbl)
{
    if (tbl == NULL) {
        return;
    }
    free(tbl->entries);
    free(tbl->arena);
    free(tbl);
}

const char *ow_pe_string_table_get(const ow_pe_string_table *tbl, uint32_t id)
{
    uint32_t lo;
    uint32_t hi;

    if (tbl == NULL || tbl->count == 0u || tbl->entries == NULL || tbl->arena == NULL) {
        return NULL;
    }
    lo = 0u;
    hi = tbl->count;
    while (lo < hi) {
        uint32_t mid = lo + ((hi - lo) >> 1u);
        uint32_t mid_id = tbl->entries[mid].id;
        if (mid_id == id) {
            return tbl->arena + tbl->entries[mid].offset;
        }
        if (mid_id < id) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

uint32_t ow_pe_string_table_count(const ow_pe_string_table *tbl)
{
    return (tbl != NULL) ? tbl->count : 0u;
}

uint32_t ow_pe_string_table_min_id(const ow_pe_string_table *tbl)
{
    return (tbl != NULL) ? tbl->min_id : 0u;
}

uint32_t ow_pe_string_table_max_id(const ow_pe_string_table *tbl)
{
    return (tbl != NULL) ? tbl->max_id : 0u;
}

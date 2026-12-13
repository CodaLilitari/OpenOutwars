#include "vfs/ow_vfs.h"

#include <stdlib.h>
#include <string.h>

/* On-disk .ff archive entry (44 bytes), matching outwars.exe 0x4CD344 / 0x4CD5E8. */
#define OW_FF_ENTRY_DISK_SIZE 44u
#define OW_FF_NAME_FIELD_LEN  40u
#define OW_FF_MAX_ENTRIES     (1u << 20)

typedef struct ow_ff_raw_entry {
    uint32_t offset;
    char     name[OW_FF_NAME_FIELD_LEN];
} ow_ff_raw_entry;

struct ow_ff_vfs_archive {
    uint8_t         *data;
    size_t           data_size;
    ow_ff_raw_entry *entries;
    uint32_t         table_count; /* includes trailing sentinel */
};

static uint32_t rd_le32(const uint8_t *p)
{
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

/* Exact binary search matching outwars.exe 0x5057E5 and src/hook/ff.c:ow_ff_bsearch:
 * hi points at the last candidate, mid = lo + ((count >> 1) * stride), and a
 * final equality test runs when lo == hi. Preserves duplicate-entry resolution. */
static const ow_ff_raw_entry *ff_bsearch(const char *key_name,
                                         const ow_ff_raw_entry *base,
                                         uint32_t count)
{
    uint32_t lo;
    uint32_t hi;

    if (count == 0u || base == NULL) {
        return NULL;
    }
    lo = 0u;
    hi = count - 1u;
    while (lo < hi) {
        uint32_t mid = lo + ((hi - lo) >> 1);
        int32_t cmp = ow_vfs_stricmp(key_name, base[mid].name);
        if (cmp == 0) {
            return &base[mid];
        }
        if (cmp > 0) {
            lo = mid + 1u;
        } else {
            hi = mid;
        }
    }
    if (lo != hi) {
        return NULL;
    }
    return (ow_vfs_stricmp(key_name, base[lo].name) == 0) ? &base[lo] : NULL;
}

static int parse_ff_buffer(uint8_t *owned_buf, size_t size,
                           ow_ff_vfs_archive **out_arc)
{
    uint32_t count;
    uint64_t table_bytes;
    ow_ff_raw_entry *entries;
    ow_ff_vfs_archive *arc;
    uint32_t i;

    if (owned_buf == NULL || size < 4u) {
        free(owned_buf);
        return OW_VFS_ERR_BAD_FORMAT;
    }

    count = rd_le32(owned_buf);
    if (count == 0u || count > OW_FF_MAX_ENTRIES) {
        free(owned_buf);
        return OW_VFS_ERR_BAD_FORMAT;
    }

    table_bytes = 4ULL + (uint64_t)count * (uint64_t)OW_FF_ENTRY_DISK_SIZE;
    if (table_bytes > (uint64_t)size) {
        free(owned_buf);
        return OW_VFS_ERR_BAD_FORMAT;
    }

    entries = (ow_ff_raw_entry *)calloc((size_t)count, sizeof(ow_ff_raw_entry));
    if (entries == NULL) {
        free(owned_buf);
        return OW_VFS_ERR_NOMEM;
    }

    for (i = 0; i < count; i++) {
        const uint8_t *raw = owned_buf + 4u + (size_t)i * OW_FF_ENTRY_DISK_SIZE;
        entries[i].offset = rd_le32(raw);
        memcpy(entries[i].name, raw + 4u, OW_FF_NAME_FIELD_LEN);
        /* Guarantee NUL termination within the 40-byte field for safe compares. */
        entries[i].name[OW_FF_NAME_FIELD_LEN - 1u] = '\0';
    }

    /* Validate offsets stay within archive and are monotonic for real entries. */
    if ((size_t)entries[count - 1u].offset > size) {
        free(entries);
        free(owned_buf);
        return OW_VFS_ERR_BAD_FORMAT;
    }
    for (i = 0; i + 1u < count; i++) {
        if (entries[i].offset > entries[i + 1u].offset ||
            (size_t)entries[i + 1u].offset > size) {
            free(entries);
            free(owned_buf);
            return OW_VFS_ERR_BAD_FORMAT;
        }
    }

    arc = (ow_ff_vfs_archive *)calloc(1u, sizeof(ow_ff_vfs_archive));
    if (arc == NULL) {
        free(entries);
        free(owned_buf);
        return OW_VFS_ERR_NOMEM;
    }
    arc->data = owned_buf;
    arc->data_size = size;
    arc->entries = entries;
    arc->table_count = count;

    *out_arc = arc;
    return OW_VFS_OK;
}

int ow_ff_vfs_open(const ow_vfs *vfs, const char *archive_rel_path,
                   ow_ff_vfs_archive **out_arc)
{
    uint8_t *buf = NULL;
    size_t size = 0;
    int rc;

    if (vfs == NULL || archive_rel_path == NULL || out_arc == NULL) {
        return OW_VFS_ERR_INVALID;
    }
    *out_arc = NULL;

    rc = ow_vfs_read_all(vfs, archive_rel_path, &buf, &size);
    if (rc != OW_VFS_OK) {
        return rc;
    }
    return parse_ff_buffer(buf, size, out_arc);
}

int ow_ff_vfs_open_memory(const uint8_t *data, size_t size,
                          ow_ff_vfs_archive **out_arc)
{
    uint8_t *copy;

    if (data == NULL || out_arc == NULL) {
        return OW_VFS_ERR_INVALID;
    }
    *out_arc = NULL;

    copy = (uint8_t *)malloc(size > 0u ? size : 1u);
    if (copy == NULL) {
        return OW_VFS_ERR_NOMEM;
    }
    if (size > 0u) {
        memcpy(copy, data, size);
    }
    return parse_ff_buffer(copy, size, out_arc);
}

void ow_ff_vfs_close(ow_ff_vfs_archive *arc)
{
    if (arc == NULL) {
        return;
    }
    free(arc->entries);
    free(arc->data);
    free(arc);
}

uint32_t ow_ff_vfs_count(const ow_ff_vfs_archive *arc)
{
    if (arc == NULL || arc->table_count == 0u) {
        return 0u;
    }
    return arc->table_count - 1u;
}

int ow_ff_vfs_get_entry(const ow_ff_vfs_archive *arc, uint32_t index,
                        ow_ff_vfs_entry_info *out_info)
{
    uint32_t real_count;

    if (arc == NULL || out_info == NULL) {
        return OW_VFS_ERR_INVALID;
    }
    real_count = ow_ff_vfs_count(arc);
    if (index >= real_count) {
        return OW_VFS_ERR_INVALID;
    }

    memset(out_info, 0, sizeof(*out_info));
    memcpy(out_info->name, arc->entries[index].name, OW_FF_NAME_FIELD_LEN);
    out_info->name[OW_FF_NAME_FIELD_LEN] = '\0';
    out_info->offset = arc->entries[index].offset;
    out_info->size = arc->entries[index + 1u].offset - arc->entries[index].offset;
    out_info->index = index;
    return OW_VFS_OK;
}

int ow_ff_vfs_find(const ow_ff_vfs_archive *arc, const char *entry_name,
                   ow_ff_vfs_entry_info *out_info)
{
    char key[OW_FF_NAME_FIELD_LEN];
    size_t n;
    const ow_ff_raw_entry *found;
    uint32_t index;

    if (arc == NULL || entry_name == NULL) {
        return OW_VFS_ERR_INVALID;
    }
    if (entry_name[0] == '\0' || arc->table_count <= 1u) {
        return 0;
    }

    memset(key, 0, sizeof(key));
    n = strlen(entry_name);
    if (n > sizeof(key) - 1u) {
        n = sizeof(key) - 1u;
    }
    memcpy(key, entry_name, n);

    found = ff_bsearch(key, arc->entries, arc->table_count - 1u);
    if (found == NULL) {
        return 0;
    }
    index = (uint32_t)(found - arc->entries);
    if (out_info != NULL) {
        int rc = ow_ff_vfs_get_entry(arc, index, out_info);
        if (rc != OW_VFS_OK) {
            return rc;
        }
    }
    return 1;
}

int ow_ff_vfs_get_slice(const ow_ff_vfs_archive *arc, const char *entry_name,
                        const uint8_t **out_ptr, uint32_t *out_size)
{
    ow_ff_vfs_entry_info info;
    int found;

    if (arc == NULL || entry_name == NULL || out_ptr == NULL || out_size == NULL) {
        return OW_VFS_ERR_INVALID;
    }
    *out_ptr = NULL;
    *out_size = 0u;

    found = ow_ff_vfs_find(arc, entry_name, &info);
    if (found != 1) {
        return found;
    }
    *out_ptr = arc->data + info.offset;
    *out_size = info.size;
    return 1;
}

int ow_ff_vfs_read_entry(const ow_ff_vfs_archive *arc, const char *entry_name,
                         uint8_t **out_data, size_t *out_size)
{
    const uint8_t *slice = NULL;
    uint32_t slice_size = 0;
    uint8_t *copy;
    int found;

    if (arc == NULL || entry_name == NULL || out_data == NULL || out_size == NULL) {
        return OW_VFS_ERR_INVALID;
    }
    *out_data = NULL;
    *out_size = 0u;

    found = ow_ff_vfs_get_slice(arc, entry_name, &slice, &slice_size);
    if (found <= 0) {
        return found == 0 ? OW_VFS_ERR_IO : found;
    }

    copy = (uint8_t *)malloc((size_t)slice_size + 1u);
    if (copy == NULL) {
        return OW_VFS_ERR_NOMEM;
    }
    if (slice_size > 0u) {
        memcpy(copy, slice, slice_size);
    }
    copy[slice_size] = 0u;
    *out_data = copy;
    *out_size = slice_size;
    return OW_VFS_OK;
}

#ifndef OW_VFS_H
#define OW_VFS_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Return codes for VFS operations (positive/zero = hit/miss or OK; negative = error). */
enum {
    OW_VFS_OK              =  0,
    OW_VFS_ERR_INVALID     = -1,
    OW_VFS_ERR_TRAVERSAL   = -2,
    OW_VFS_ERR_NOMEM       = -3,
    OW_VFS_ERR_IO          = -4,
    OW_VFS_ERR_TRUNCATED   = -5,
    OW_VFS_ERR_NO_OVERLAY  = -6,
    OW_VFS_ERR_BAD_FORMAT  = -7
};

typedef struct ow_vfs ow_vfs;

typedef struct ow_vfs_entry_view {
    const char *key_lower;   /* normalized lowercase POSIX relative path */
    const char *rel_orig;    /* original-case POSIX relative path on disk */
    const char *os_path;     /* full OS path ready for fopen() */
    uint64_t    size;
    int         is_overlay;
} ow_vfs_entry_view;

typedef int (*ow_vfs_enum_fn)(const ow_vfs_entry_view *entry, void *ctx);

/* Pure ASCII case-folding compare (A-Z -> a-z only, unsigned bytes),
 * matching outwars.exe 0x5000FB and src/hook/ff.c:ow_ff_stricmp. */
int32_t ow_vfs_stricmp(const char *a, const char *b);

/* Normalize an Outwars relative path:
 *  - converts '\\' to '/'
 *  - collapses repeated '/' and '.' segments
 *  - folds ASCII A-Z -> a-z
 *  - rejects empty paths, leading '/' or '\\', Windows drive prefixes ('C:'),
 *    control bytes (< 0x20), and any '..' traversal segment.
 * Returns OW_VFS_OK on success, or negative OW_VFS_ERR_*. */
int ow_vfs_normalize_path(const char *in_path, char *out_buf, size_t out_cap);

/* Mount a read-only base game directory (required) and an optional writable
 * overlay directory (may be NULL). The base directory is never written to. */
int ow_vfs_mount(ow_vfs **out_vfs, const char *base_dir, const char *overlay_dir);
void ow_vfs_unmount(ow_vfs *vfs);

/* Rescan overlay_dir (if mounted) to pick up newly created files. */
int ow_vfs_refresh_overlay(ow_vfs *vfs);

/* Resolve a relative game path (case-insensitive, '\\' or '/').
 * Overlay takes precedence over base.
 * Returns:
 *   1  if found (writes full OS path into out_os_path; optional out_is_overlay set to 0/1)
 *   0  if not found
 *  <0  on invalid path, traversal attempt, or buffer truncation. */
int ow_vfs_resolve(const ow_vfs *vfs, const char *rel_path,
                   char *out_os_path, size_t out_cap, int *out_is_overlay);

/* Resolve a safe writable path strictly inside overlay_dir (preserving safe
 * filename case). Fails with OW_VFS_ERR_NO_OVERLAY if no overlay is mounted,
 * or OW_VFS_ERR_TRAVERSAL on any escape attempt. Never targets base_dir. */
int ow_vfs_resolve_write(const ow_vfs *vfs, const char *rel_path,
                         char *out_os_path, size_t out_cap);

/* Open a resolved file read-only ("rb"). Returns NULL on miss or error. */
FILE *ow_vfs_open_read(const ow_vfs *vfs, const char *rel_path);

/* Read an entire resolved file into a heap buffer (caller frees via ow_vfs_free). */
int ow_vfs_read_all(const ow_vfs *vfs, const char *rel_path,
                    uint8_t **out_data, size_t *out_size);
void ow_vfs_free(void *ptr);

/* Diagnostics / enumeration over indexed entries. */
size_t ow_vfs_base_file_count(const ow_vfs *vfs);
size_t ow_vfs_overlay_file_count(const ow_vfs *vfs);
size_t ow_vfs_dir_count(const ow_vfs *vfs);
int ow_vfs_foreach_base(const ow_vfs *vfs, ow_vfs_enum_fn cb, void *ctx);

/* ---------------------------------------------------------------------------
 * .ff Archive Reader over ow_vfs (ow_ff_vfs.c)
 * Format: u32 count, count * { u32 offset; char name[40]; }, data...
 * Last entry is sentinel with empty name and offset == archive size.
 * --------------------------------------------------------------------------- */

typedef struct ow_ff_vfs_archive ow_ff_vfs_archive;

typedef struct ow_ff_vfs_entry_info {
    char     name[41];  /* NUL-terminated copy of the 40-byte archive name */
    uint32_t offset;
    uint32_t size;
    uint32_t index;
} ow_ff_vfs_entry_info;

/* Open and validate an .ff archive via VFS (read-only). */
int ow_ff_vfs_open(const ow_vfs *vfs, const char *archive_rel_path,
                   ow_ff_vfs_archive **out_arc);

/* Open and validate an .ff archive directly from an in-memory byte buffer
 * (copies the buffer so caller may free it immediately). */
int ow_ff_vfs_open_memory(const uint8_t *data, size_t size,
                          ow_ff_vfs_archive **out_arc);

void ow_ff_vfs_close(ow_ff_vfs_archive *arc);

/* Number of real data entries (excluding trailing sentinel). */
uint32_t ow_ff_vfs_count(const ow_ff_vfs_archive *arc);

/* Fetch entry metadata by 0-based index (< ow_ff_vfs_count). */
int ow_ff_vfs_get_entry(const ow_ff_vfs_archive *arc, uint32_t index,
                        ow_ff_vfs_entry_info *out_info);

/* Case-insensitive binary search matching outwars.exe 0x5057E5 / src/hook/ff.c.
 * Returns 1 if found, 0 if not found, <0 on invalid args. */
int ow_ff_vfs_find(const ow_ff_vfs_archive *arc, const char *entry_name,
                   ow_ff_vfs_entry_info *out_info);

/* Zero-copy view into the archive's loaded bytes for an entry (valid until
 * ow_ff_vfs_close). Returns 1 if found, 0 if miss, <0 on error. */
int ow_ff_vfs_get_slice(const ow_ff_vfs_archive *arc, const char *entry_name,
                        const uint8_t **out_ptr, uint32_t *out_size);

/* Copy entry bytes into a newly allocated buffer (caller frees via ow_vfs_free). */
int ow_ff_vfs_read_entry(const ow_ff_vfs_archive *arc, const char *entry_name,
                         uint8_t **out_data, size_t *out_size);

#ifdef __cplusplus
}
#endif

#endif /* OW_VFS_H */

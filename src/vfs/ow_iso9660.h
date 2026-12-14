#ifndef OW_ISO9660_H
#define OW_ISO9660_H

/* OpenOutwars Stage 2 Frozen Contract: Pure-C11 Read-Only ISO 9660 + Joliet Reader.
 *
 * Owner of implementation: `parity-assets-android` worker
 *   - src/vfs/ow_iso9660.c
 *   - src/vfs/ow_vfs_iso_bridge.c
 *   - cmake/Stage2_Assets.cmake (defines OW_STAGE2_HAVE_ASSETS=1)
 *
 * Zero external dependencies — works identically on Windows, macOS, Linux,
 * Android, and WebAssembly (Emscripten MEMFS or memory buffer).
 * Supports:
 *   - Standard 2048-byte cooked `.iso` images
 *   - Raw 2352-byte Mode 1 / Mode 2 Form 1 `.bin` CD-ROM images (auto-detected)
 *   - Primary Volume Descriptor (PVD) and Joliet Supplementary Volume Descriptor (UCS-2BE)
 *   - Case-insensitive POSIX relative paths with ISO ';1' version suffix stripped
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_ISO_SECTOR_COOKED  2048u
#define OW_ISO_SECTOR_RAW2352 2352u
#define OW_ISO_MAX_PATH       512u

enum {
    OW_ISO_OK            =  0,
    OW_ISO_ERR_INVALID   = -1,
    OW_ISO_ERR_IO        = -2,
    OW_ISO_ERR_NOMEM     = -3,
    OW_ISO_ERR_FORMAT    = -4,
    OW_ISO_ERR_NOT_FOUND = -5,
    OW_ISO_ERR_TRUNCATED = -6
};

typedef struct ow_iso9660 ow_iso9660;

typedef struct ow_iso9660_info {
    uint32_t sector_stride; /* 2048 or 2352 */
    uint32_t data_offset;   /* byte offset to 2048B user data within sector (0, 16, or 24) */
    uint32_t volume_blocks; /* total logical blocks */
    int      has_joliet;    /* 1 if Joliet SVD directory tree is active */
    char     volume_id[64]; /* trimmed ASCII volume identifier */
    size_t   file_count;
    size_t   dir_count;
} ow_iso9660_info;

typedef struct ow_iso9660_entry {
    char     rel_path[OW_ISO_MAX_PATH]; /* POSIX relative path, ';1' stripped */
    uint32_t extent_lba;
    uint32_t size;
    int      is_dir;
} ow_iso9660_entry;

typedef int (*ow_iso9660_enum_fn)(const ow_iso9660_entry *entry, void *ctx);

/* Open a read-only ISO 9660 / Joliet .iso or raw .bin file from disk (or MEMFS). */
int  ow_iso9660_open_file(const char *path, ow_iso9660 **out_iso);

/* Open a read-only ISO 9660 / Joliet image from an in-memory buffer.
 * If copy_data != 0, copies the buffer; if 0, caller keeps `data` alive until close(). */
int  ow_iso9660_open_memory(const uint8_t *data, size_t len, int copy_data,
                            ow_iso9660 **out_iso);

void ow_iso9660_close(ow_iso9660 *iso);

/* Query volume metadata. Returns OW_ISO_OK or negative error. */
int  ow_iso9660_get_info(const ow_iso9660 *iso, ow_iso9660_info *out_info);

/* Enumerate all indexed files and directories. Non-zero callback return stops early. */
int  ow_iso9660_foreach(const ow_iso9660 *iso, ow_iso9660_enum_fn cb, void *ctx);

/* Case-insensitive path lookup (accepts '/' or '\\').
 * Returns 1 if found, 0 if not found, <0 on invalid args. */
int  ow_iso9660_find(const ow_iso9660 *iso, const char *rel_path,
                     ow_iso9660_entry *out_entry);

/* Read full file bytes into a heap buffer (NUL-terminated +1 byte, free via ow_iso9660_free). */
int  ow_iso9660_read_entry(const ow_iso9660 *iso, const ow_iso9660_entry *entry,
                           uint8_t **out_data, size_t *out_size);
int  ow_iso9660_read_path(const ow_iso9660 *iso, const char *rel_path,
                          uint8_t **out_data, size_t *out_size);

void ow_iso9660_free(void *ptr);

#ifdef __cplusplus
}
#endif

#endif /* OW_ISO9660_H */

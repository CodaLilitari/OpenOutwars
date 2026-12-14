#include "vfs/ow_iso9660.h"
#include "vfs/ow_vfs.h"

#include <stddef.h>
#include <stdint.h>

typedef struct iso_enum_bridge_ctx {
    ow_vfs_virtual_enum_cb vfs_cb;
    void                  *vfs_user_ctx;
} iso_enum_bridge_ctx;

static int map_iso_err_to_vfs(int iso_rc)
{
    switch (iso_rc) {
        case OW_ISO_OK:            return OW_VFS_OK;
        case OW_ISO_ERR_INVALID:   return OW_VFS_ERR_INVALID;
        case OW_ISO_ERR_NOMEM:     return OW_VFS_ERR_NOMEM;
        case OW_ISO_ERR_IO:        return OW_VFS_ERR_IO;
        case OW_ISO_ERR_NOT_FOUND: return OW_VFS_ERR_IO;
        case OW_ISO_ERR_TRUNCATED: return OW_VFS_ERR_TRUNCATED;
        case OW_ISO_ERR_FORMAT:
        default:                   return OW_VFS_ERR_BAD_FORMAT;
    }
}

static int iso_enum_trampoline(const ow_iso9660_entry *entry, void *ctx)
{
    iso_enum_bridge_ctx *b = (iso_enum_bridge_ctx *)ctx;
    ow_vfs_virtual_entry ve;

    ve.rel_path = entry->rel_path;
    ve.size     = (uint64_t)entry->size;
    ve.is_dir   = entry->is_dir;
    return b->vfs_cb(&ve, b->vfs_user_ctx);
}

static int iso_vfs_enumerate(void *impl, ow_vfs_virtual_enum_cb cb, void *user_ctx)
{
    const ow_iso9660 *iso = (const ow_iso9660 *)impl;
    iso_enum_bridge_ctx b;
    int rc;

    b.vfs_cb = cb;
    b.vfs_user_ctx = user_ctx;
    rc = ow_iso9660_foreach(iso, iso_enum_trampoline, &b);
    return (rc < 0) ? map_iso_err_to_vfs(rc) : OW_VFS_OK;
}

static int iso_vfs_read_all(void *impl, const char *key_lower,
                            uint8_t **out_data, size_t *out_size)
{
    const ow_iso9660 *iso = (const ow_iso9660 *)impl;
    int rc = ow_iso9660_read_path(iso, key_lower, out_data, out_size);
    return map_iso_err_to_vfs(rc);
}

static void iso_vfs_destroy(void *impl)
{
    ow_iso9660_close((ow_iso9660 *)impl);
}

static const ow_vfs_virtual_backend g_ow_iso9660_vfs_backend = {
    "iso9660",
    iso_vfs_enumerate,
    iso_vfs_read_all,
    iso_vfs_destroy
};

int ow_vfs_mount_iso(ow_vfs **out_vfs, const char *iso_path, const char *overlay_dir)
{
    ow_iso9660 *iso = NULL;
    int rc;

    if (out_vfs == NULL || iso_path == NULL || iso_path[0] == '\0') {
        return OW_VFS_ERR_INVALID;
    }
    *out_vfs = NULL;

    rc = ow_iso9660_open_file(iso_path, &iso);
    if (rc != OW_ISO_OK) {
        return map_iso_err_to_vfs(rc);
    }

    rc = ow_vfs_mount_virtual(out_vfs, &g_ow_iso9660_vfs_backend, iso, iso_path, overlay_dir);
    if (rc != OW_VFS_OK) {
        ow_iso9660_close(iso);
        return rc;
    }
    return OW_VFS_OK;
}

int ow_vfs_mount_iso_memory(ow_vfs **out_vfs, const uint8_t *data, size_t size,
                            int copy_data, const char *overlay_dir)
{
    ow_iso9660 *iso = NULL;
    int rc;

    if (out_vfs == NULL || data == NULL || size == 0u) {
        return OW_VFS_ERR_INVALID;
    }
    *out_vfs = NULL;

    rc = ow_iso9660_open_memory(data, size, copy_data, &iso);
    if (rc != OW_ISO_OK) {
        return map_iso_err_to_vfs(rc);
    }

    rc = ow_vfs_mount_virtual(out_vfs, &g_ow_iso9660_vfs_backend, iso, "<memory.iso>", overlay_dir);
    if (rc != OW_VFS_OK) {
        ow_iso9660_close(iso);
        return rc;
    }
    return OW_VFS_OK;
}

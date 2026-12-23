/* OpenOutwars Stage 2 Wave 0: VFS ISO 9660 & Asset Setup Feature-Gated Stubs.
 *
 * Replaced automatically when `cmake/Stage2_Assets.cmake` defines
 * `OW_STAGE2_HAVE_ASSETS=1` and appends `ow_iso9660.c`, `ow_zip_extract.c`,
 * `ow_asset_setup.c`, and `ow_vfs_iso_bridge.c` to `OW_STAGE2_VFS_SOURCES`.
 */

#include "vfs/ow_asset_setup.h"
#include "vfs/ow_iso9660.h"
#include "vfs/ow_vfs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ISO C11 non-empty translation unit guard when OW_STAGE2_HAVE_ASSETS=1. */
typedef int ow_vfs_iso_stub_unit_guard_t;

#if !defined(OW_STAGE2_HAVE_ASSETS) || !OW_STAGE2_HAVE_ASSETS

int ow_vfs_mount_iso(ow_vfs **out_vfs, const char *iso_path, const char *overlay_dir)
{
    (void)iso_path;
    (void)overlay_dir;
    if (out_vfs != NULL) *out_vfs = NULL;
    return OW_VFS_ERR_BAD_FORMAT;
}

int ow_vfs_mount_iso_memory(ow_vfs **out_vfs, const uint8_t *data, size_t size,
                            int copy_data, const char *overlay_dir)
{
    (void)data;
    (void)size;
    (void)copy_data;
    (void)overlay_dir;
    if (out_vfs != NULL) *out_vfs = NULL;
    return OW_VFS_ERR_BAD_FORMAT;
}

int ow_iso9660_open_file(const char *path, ow_iso9660 **out_iso)
{
    (void)path;
    if (out_iso != NULL) *out_iso = NULL;
    return OW_ISO_ERR_FORMAT;
}

int ow_iso9660_open_memory(const uint8_t *data, size_t len, int copy_data,
                           ow_iso9660 **out_iso)
{
    (void)data;
    (void)len;
    (void)copy_data;
    if (out_iso != NULL) *out_iso = NULL;
    return OW_ISO_ERR_FORMAT;
}

void ow_iso9660_close(ow_iso9660 *iso)
{
    (void)iso;
}

int ow_iso9660_get_info(const ow_iso9660 *iso, ow_iso9660_info *out_info)
{
    (void)iso;
    if (out_info != NULL) memset(out_info, 0, sizeof(*out_info));
    return OW_ISO_ERR_INVALID;
}

int ow_iso9660_foreach(const ow_iso9660 *iso, ow_iso9660_enum_fn cb, void *ctx)
{
    (void)iso;
    (void)cb;
    (void)ctx;
    return OW_ISO_ERR_INVALID;
}

int ow_iso9660_find(const ow_iso9660 *iso, const char *rel_path,
                    ow_iso9660_entry *out_entry)
{
    (void)iso;
    (void)rel_path;
    if (out_entry != NULL) memset(out_entry, 0, sizeof(*out_entry));
    return OW_ISO_ERR_INVALID;
}

int ow_iso9660_read_entry(const ow_iso9660 *iso, const ow_iso9660_entry *entry,
                          uint8_t **out_data, size_t *out_size)
{
    (void)iso;
    (void)entry;
    if (out_data != NULL) *out_data = NULL;
    if (out_size != NULL) *out_size = 0u;
    return OW_ISO_ERR_INVALID;
}

int ow_iso9660_read_path(const ow_iso9660 *iso, const char *rel_path,
                         uint8_t **out_data, size_t *out_size)
{
    (void)iso;
    (void)rel_path;
    if (out_data != NULL) *out_data = NULL;
    if (out_size != NULL) *out_size = 0u;
    return OW_ISO_ERR_INVALID;
}

void ow_iso9660_free(void *ptr)
{
    free(ptr);
}

void ow_asset_config_defaults(ow_asset_config *cfg)
{
    if (cfg == NULL) return;
    memset(cfg, 0, sizeof(*cfg));
    snprintf(cfg->callsign, sizeof(cfg->callsign), "Pilot");
    cfg->visual_mode = OW_VMODE_CLASSIC_D3D;
    cfg->mouse_x     = 5;
    cfg->mouse_y     = 5;
}

int ow_asset_default_config_dir(char *out_dir, size_t out_cap)
{
    if (out_dir != NULL && out_cap > 0u) out_dir[0] = '\0';
    return OW_ASSET_ERR_UNSUPPORTED;
}

int ow_asset_default_data_dir(char *out_dir, size_t out_cap)
{
    if (out_dir != NULL && out_cap > 0u) out_dir[0] = '\0';
    return OW_ASSET_ERR_UNSUPPORTED;
}

int ow_asset_config_load(ow_asset_config *out_cfg)
{
    if (out_cfg != NULL) ow_asset_config_defaults(out_cfg);
    return OW_ASSET_ERR_NOT_FOUND;
}

int ow_asset_config_save(const ow_asset_config *cfg)
{
    (void)cfg;
    return OW_ASSET_ERR_UNSUPPORTED;
}

ow_asset_source_kind ow_asset_detect_source(const char *path)
{
    (void)path;
    return OW_ASSET_SRC_UNKNOWN;
}

int ow_asset_validate_dir(const char *dir_path, ow_asset_validation *out_val)
{
    (void)dir_path;
    if (out_val != NULL) memset(out_val, 0, sizeof(*out_val));
    return OW_ASSET_ERR_UNSUPPORTED;
}

int ow_asset_validate_vfs(const ow_vfs *vfs, ow_asset_validation *out_val)
{
    (void)vfs;
    if (out_val != NULL) memset(out_val, 0, sizeof(*out_val));
    return OW_ASSET_ERR_UNSUPPORTED;
}

int ow_asset_autodetect(char *out_dir, size_t out_cap, ow_asset_validation *out_val)
{
    if (out_dir != NULL && out_cap > 0u) out_dir[0] = '\0';
    if (out_val != NULL) memset(out_val, 0, sizeof(*out_val));
    return OW_ASSET_ERR_NOT_FOUND;
}

int ow_asset_import(const char *src_path, const char *dest_dir,
                    ow_asset_progress_fn progress_cb, void *progress_ctx,
                    ow_asset_import_result *out_res)
{
    (void)src_path;
    (void)dest_dir;
    (void)progress_cb;
    (void)progress_ctx;
    if (out_res != NULL) {
        memset(out_res, 0, sizeof(*out_res));
        out_res->status = OW_ASSET_ERR_UNSUPPORTED;
        snprintf(out_res->message, sizeof(out_res->message),
                 "Asset importer module (OW_STAGE2_HAVE_ASSETS) is not linked in this build.");
    }
    return OW_ASSET_ERR_UNSUPPORTED;
}

int ow_zip_extract_file(const char *zip_path, const char *dest_dir,
                        ow_asset_progress_fn progress_cb, void *progress_ctx,
                        uint32_t *out_files, uint64_t *out_bytes)
{
    (void)zip_path; (void)dest_dir; (void)progress_cb; (void)progress_ctx;
    if (out_files != NULL) *out_files = 0u;
    if (out_bytes != NULL) *out_bytes = 0u;
    return OW_ASSET_ERR_UNSUPPORTED;
}

int ow_zip_extract_memory(const uint8_t *zip_data, size_t zip_size,
                          const char *dest_dir,
                          ow_asset_progress_fn progress_cb, void *progress_ctx,
                          uint32_t *out_files, uint64_t *out_bytes)
{
    (void)zip_data; (void)zip_size; (void)dest_dir;
    (void)progress_cb; (void)progress_ctx;
    if (out_files != NULL) *out_files = 0u;
    if (out_bytes != NULL) *out_bytes = 0u;
    return OW_ASSET_ERR_UNSUPPORTED;
}

int ow_asset_show_open_folder_dialog(void *sdl_window, const char *default_location,
                                     ow_asset_picker_cb cb, void *ctx)
{
    (void)sdl_window; (void)default_location; (void)cb; (void)ctx;
    return OW_ASSET_ERR_UNSUPPORTED;
}

int ow_asset_show_open_file_dialog(void *sdl_window, const char *default_location,
                                   ow_asset_picker_cb cb, void *ctx)
{
    (void)sdl_window; (void)default_location; (void)cb; (void)ctx;
    return OW_ASSET_ERR_UNSUPPORTED;
}

#endif /* !OW_STAGE2_HAVE_ASSETS */

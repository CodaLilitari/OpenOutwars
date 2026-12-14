/* OpenOutwars Stage 2: Emscripten WebAssembly Retail Asset Mounting & Importer.
 *
 * Bridges browser-supplied player files (ISO 9660/Joliet .iso/.bin CD images
 * mounted directly in memory via ow_vfs_mount_iso_memory, and .zip archives
 * extracted into MEMFS /game via pure-C11 ow_zip_extract) to web/asset_picker.js.
 */

#include "standalone/ow_game.h"
#include "vfs/ow_asset_setup.h"
#include "vfs/ow_iso9660.h"
#include "vfs/ow_vfs.h"

#include <emscripten/emscripten.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Provided by src/wasm/ow_wasm_main.c */
extern ow_game *ow_wasm_get_game(void);

static uint8_t *g_iso_staging_buf = NULL;
static size_t   g_iso_staging_cap = 0u;
static uint8_t *g_iso_active_buf  = NULL;
static char     g_missions_json[32768];
static char     g_info_json[1024];

static void json_append_escaped(char *dst, size_t cap, size_t *io_len, const char *s)
{
    size_t len = *io_len;
    if (s == NULL) return;
    while (*s != '\0' && len + 2u < cap) {
        unsigned char c = (unsigned char)*s++;
        if (c == '"' || c == '\\') {
            if (len + 2u >= cap) break;
            dst[len++] = '\\';
            dst[len++] = (char)c;
        } else if (c >= 0x20u) {
            dst[len++] = (char)c;
        }
    }
    dst[len] = '\0';
    *io_len = len;
}

static int ci_ends_with_mis(const char *s)
{
    size_t n;
    if (s == NULL) return 0;
    n = strlen(s);
    if (n < 4u) return 0;
    return (tolower((unsigned char)s[n - 4u]) == '.' &&
            tolower((unsigned char)s[n - 3u]) == 'm' &&
            tolower((unsigned char)s[n - 2u]) == 'i' &&
            tolower((unsigned char)s[n - 1u]) == 's') ? 1 : 0;
}

typedef struct wasm_mis_json_ctx {
    char  *buf;
    size_t cap;
    size_t len;
    int    count;
} wasm_mis_json_ctx;

static int wasm_mis_enum_cb(const ow_vfs_entry_view *entry, void *ctx)
{
    wasm_mis_json_ctx *mc = (wasm_mis_json_ctx *)ctx;
    const char *rel = (entry->rel_orig != NULL && entry->rel_orig[0] != '\0')
                    ? entry->rel_orig : entry->key_lower;
    const char *slash;
    const char *base;
    char stem[128];
    size_t stem_len;
    int n;

    if (!ci_ends_with_mis(entry->key_lower)) {
        return 0;
    }
    slash = strrchr(rel, '/');
    base = (slash != NULL) ? (slash + 1) : rel;
    stem_len = strlen(base);
    if (stem_len >= 4u) stem_len -= 4u;
    if (stem_len >= sizeof(stem)) stem_len = sizeof(stem) - 1u;
    memcpy(stem, base, stem_len);
    stem[stem_len] = '\0';

    if (mc->len + 256u >= mc->cap) {
        return 1; /* stop cleanly before overflow */
    }
    if (mc->count > 0) {
        mc->buf[mc->len++] = ',';
    }
    n = snprintf(mc->buf + mc->len, mc->cap - mc->len, "{\"stem\":\"");
    if (n < 0 || (size_t)n >= mc->cap - mc->len) return 1;
    mc->len += (size_t)n;
    json_append_escaped(mc->buf, mc->cap, &mc->len, stem);

    n = snprintf(mc->buf + mc->len, mc->cap - mc->len, "\",\"rel\":\"");
    if (n < 0 || (size_t)n >= mc->cap - mc->len) return 1;
    mc->len += (size_t)n;
    json_append_escaped(mc->buf, mc->cap, &mc->len, rel);

    n = snprintf(mc->buf + mc->len, mc->cap - mc->len, "\"}");
    if (n < 0 || (size_t)n >= mc->cap - mc->len) return 1;
    mc->len += (size_t)n;
    mc->count++;
    return 0;
}

/* Allocate or resize a staging WASM heap buffer for browser ISO upload.
 * Keeps g_iso_active_buf untouched so any currently mounted zero-copy ISO VFS
 * never sees a use-after-free while a new ISO is being staged! */
EMSCRIPTEN_KEEPALIVE
uintptr_t ow_wasm_alloc_iso_buffer(size_t size)
{
    uint8_t *buf;
    if (size == 0u || size > 1024u * 1024u * 1024u) {
        return 0u;
    }
    if (g_iso_staging_buf != NULL) {
        free(g_iso_staging_buf);
        g_iso_staging_buf = NULL;
        g_iso_staging_cap = 0u;
    }
    buf = (uint8_t *)malloc(size);
    if (buf == NULL) {
        return 0u;
    }
    g_iso_staging_buf = buf;
    g_iso_staging_cap = size;
    return (uintptr_t)buf;
}

/* Copy a chunk into the reusable ISO staging buffer (works even when Emscripten
 * does not export HEAPU8, using ccall ['array', 'number', 'number']). */
EMSCRIPTEN_KEEPALIVE
int ow_wasm_write_iso_chunk(const uint8_t *chunk, size_t offset, size_t len)
{
    if (g_iso_staging_buf == NULL || chunk == NULL || len == 0u) {
        return -1;
    }
    if (offset > g_iso_staging_cap || len > g_iso_staging_cap - offset) {
        return -1;
    }
    memcpy(g_iso_staging_buf + offset, chunk, len);
    return 0;
}

/* Mount the ISO image previously written into ow_wasm_alloc_iso_buffer() directly
 * in memory (copy_data=0). Safely frees the previous active buffer ONLY after
 * ow_game_mount_iso_memory() has unmounted the old VFS. */
EMSCRIPTEN_KEEPALIVE
int ow_wasm_mount_iso_buffer(size_t size)
{
    ow_game *g = ow_wasm_get_game();
    uint8_t *old_active;
    int rc;

    if (g == NULL || g_iso_staging_buf == NULL || size == 0u || size > g_iso_staging_cap) {
        return -1;
    }

    old_active = g_iso_active_buf;
    rc = ow_game_mount_iso_memory(g, g_iso_staging_buf, size, 0, NULL);
    /* ow_game_mount_iso_memory unmounts the prior VFS before mounting the new one,
     * so old_active is no longer referenced even if the new mount failed. */
    free(old_active);
    g_iso_active_buf = NULL;

    if (rc == 0) {
        g_iso_active_buf  = g_iso_staging_buf;
        g_iso_staging_buf = NULL;
        g_iso_staging_cap = 0u;
    }
    return rc;
}

/* Direct memory mount variant (copies data internally so caller may free immediately). */
EMSCRIPTEN_KEEPALIVE
int ow_wasm_mount_iso_memory(const uint8_t *data, size_t size)
{
    ow_game *g = ow_wasm_get_game();
    int rc;
    if (g == NULL || data == NULL || size == 0u) {
        return -1;
    }
    rc = ow_game_mount_iso_memory(g, data, size, 1, NULL);
    free(g_iso_active_buf);
    g_iso_active_buf = NULL;
    return rc;
}

/* Import an archive file in MEMFS (e.g. /tmp_import.zip or /tmp_import.iso)
 * into dest_dir (typically "/game"), auto-flattening any nested Outwars/ folder.
 * Returns files_imported (>= 0) on success or negative ow_asset_status on error. */
EMSCRIPTEN_KEEPALIVE
int ow_wasm_import_archive_file(const char *src_path, const char *dest_dir)
{
    ow_asset_import_result res;
    int rc;

    if (src_path == NULL || src_path[0] == '\0' || dest_dir == NULL || dest_dir[0] == '\0') {
        return OW_ASSET_ERR_INVALID;
    }
    memset(&res, 0, sizeof(res));
    rc = ow_asset_import(src_path, dest_dir, NULL, NULL, &res);
    if (rc != OW_ASSET_OK) {
        return rc;
    }
    return (int)res.files_imported;
}

/* Extract a ZIP archive directly from WASM heap bytes into dest_dir. */
EMSCRIPTEN_KEEPALIVE
int ow_wasm_import_zip_memory(const uint8_t *zip_data, size_t zip_size, const char *dest_dir)
{
    uint32_t files = 0u;
    uint64_t bytes = 0u;
    int rc;

    if (zip_data == NULL || zip_size == 0u || dest_dir == NULL || dest_dir[0] == '\0') {
        return OW_ASSET_ERR_INVALID;
    }
    rc = ow_zip_extract_memory(zip_data, zip_size, dest_dir, NULL, NULL, &files, &bytes);
    if (rc != OW_ASSET_OK) {
        return rc;
    }
    return (int)files;
}

/* Detect source kind for a file/dir in MEMFS (ow_asset_source_kind enum). */
EMSCRIPTEN_KEEPALIVE
int ow_wasm_detect_source_file(const char *memfs_path)
{
    return (int)ow_asset_detect_source(memfs_path);
}

/* Enumerate all .MIS missions in the currently mounted VFS (folder OR ISO!) as JSON. */
EMSCRIPTEN_KEEPALIVE
const char *ow_wasm_list_missions_json(void)
{
    ow_game *g = ow_wasm_get_game();
    const ow_vfs *vfs;
    wasm_mis_json_ctx mc;

    if (g == NULL || (vfs = ow_game_vfs(g)) == NULL) {
        return "[]";
    }

    mc.buf   = g_missions_json;
    mc.cap   = sizeof(g_missions_json);
    mc.len   = 0u;
    mc.count = 0;

    mc.buf[mc.len++] = '[';
    mc.buf[mc.len]   = '\0';
    (void)ow_vfs_list_dir(vfs, NULL, wasm_mis_enum_cb, &mc);
    if (mc.len + 2u <= mc.cap) {
        mc.buf[mc.len++] = ']';
        mc.buf[mc.len]   = '\0';
    }
    return g_missions_json;
}

/* Return JSON validation & mount status for the active VFS. */
EMSCRIPTEN_KEEPALIVE
const char *ow_wasm_assets_info_json(void)
{
    ow_game *g = ow_wasm_get_game();
    const ow_vfs *vfs;
    ow_asset_validation val;
    size_t len = 0u;
    int n;

    if (g == NULL || (vfs = ow_game_vfs(g)) == NULL) {
        return "{\"mounted\":false,\"virtual\":false,\"valid\":false,\"mis_count\":0,\"summary\":\"not mounted\"}";
    }

    memset(&val, 0, sizeof(val));
    (void)ow_asset_validate_vfs(vfs, &val);

    n = snprintf(g_info_json, sizeof(g_info_json),
                 "{\"mounted\":true,\"virtual\":%s,\"valid\":%s,\"mis_count\":%u,"
                 "\"has_mml\":%s,\"has_cmp\":%s,\"has_structs\":%s,"
                 "\"has_units_ff\":%s,\"has_motion_ff\":%s,\"has_shelldb\":%s,\"summary\":\"",
                 ow_vfs_is_virtual(vfs) ? "true" : "false",
                 val.valid ? "true" : "false",
                 (unsigned)val.mis_count,
                 val.has_outwars_mml ? "true" : "false",
                 val.has_outwars_cmp ? "true" : "false",
                 val.has_structs ? "true" : "false",
                 val.has_units_ff ? "true" : "false",
                 val.has_motion_ff ? "true" : "false",
                 val.has_shelldb ? "true" : "false");
    if (n < 0 || (size_t)n >= sizeof(g_info_json) - 4u) {
        return "{\"mounted\":true,\"valid\":false}";
    }
    len = (size_t)n;
    json_append_escaped(g_info_json, sizeof(g_info_json) - 3u, &len, val.summary);
    g_info_json[len++] = '"';
    g_info_json[len++] = '}';
    g_info_json[len]   = '\0';
    return g_info_json;
}

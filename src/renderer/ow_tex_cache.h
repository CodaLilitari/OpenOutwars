#ifndef OW_TEX_CACHE_H
#define OW_TEX_CACHE_H

#include "phase3/ow_phase3_abi.h"
#include "renderer/ow_renderer.h"
#include "renderer/ow_sha256.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ow_tex_slot_info {
    int      occupied;
    char     sha256_hex[OW_SHA256_HEX_SIZE];
    uint32_t orig_width;
    uint32_t orig_height;
    uint32_t active_width;
    uint32_t active_height;
    uint32_t see_through;
    uint32_t flag_40;
    uint32_t flag_80;
    int      is_hd_replacement;
} ow_tex_slot_info;

typedef struct ow_tex_cache_stats {
    uint32_t uploads;
    uint32_t dumps_written;
    uint32_t hd_hits;
    uint32_t hd_fallbacks;
} ow_tex_cache_stats;

typedef struct ow_tex_resolved {
    uint8_t *rgba;        /* heap-allocated active_width * active_height * 4; free via ow_tex_free */
    uint32_t width;
    uint32_t height;
    uint32_t orig_width;
    uint32_t orig_height;
    uint32_t see_through;
    uint32_t flag_80;
    int      is_hd_replacement;
    char     sha256_hex[OW_SHA256_HEX_SIZE];
} ow_tex_resolved;

/* Canonical palette conversion (RGB555 or RGB565 -> RGBA8888[256]), matching
 * tools/tpc_tool.py and outwars.exe 0x4E813C. */
void ow_tex_decode_palette(const uint16_t palette[256], uint32_t is_565,
                           uint32_t see_through, uint8_t out_rgba_lut[256 * 4]);

/* The dots as RGBA8888, with the holes that tex->see_through asks for: none,
 * what is black, OW_TEX_KEY_INDEX_255, or OW_TEX_CARD */
void ow_tex_rgba(const ow_p3_tex_desc *tex, uint8_t *out);

/* Deterministic archive-independent SHA-256 key over canonical
 * {u32 width, u32 height, u32 see_through, rgba_lut[256*4], indices[w*h]}. */
void ow_tex_compute_hash(const ow_p3_tex_desc *tex,
                         char out_hex[OW_SHA256_HEX_SIZE]);

/* PNG helpers backed by libpng (used for HD texture dump/replace & diagnostics). */
int  ow_png_write_rgba(const char *path, uint32_t width, uint32_t height,
                       const uint8_t *rgba);
/* Atomic symlink-safe PNG write that encodes to memory, computes SHA-256 directly
 * from the encoded PNG buffer (when out_sha256_hex != NULL, avoiding any post-write
 * path re-open TOCTOU), writes to a unique O_EXCL|O_NOFOLLOW sibling temp file,
 * fsyncs, verifies destination is not a symlink/non-regular file, and renames. */
int  ow_png_write_rgba_atomic(const char *path, uint32_t width, uint32_t height,
                              const uint8_t *rgba,
                              char out_sha256_hex[OW_SHA256_HEX_SIZE]);
int  ow_png_read_rgba(const char *path, uint8_t **out_rgba,
                      uint32_t *out_width, uint32_t *out_height);
void ow_tex_free(void *ptr);

/* Texture cache lifecycle & slot resolution. */
ow_tex_cache *ow_tex_cache_create(const char *dump_dir, const char *pack_dir,
                                  int hd_enabled);
void          ow_tex_cache_destroy(ow_tex_cache *cache);
void          ow_tex_cache_set_dirs(ow_tex_cache *cache, const char *dump_dir,
                                    const char *pack_dir);
void          ow_tex_cache_set_hd_enabled(ow_tex_cache *cache, int hd_enabled);
void          ow_tex_cache_clear(ow_tex_cache *cache);

/* Hash, optionally dump <sha256>.png, probe <pack_dir>/<sha256>.png when
 * hd_enabled != 0, and return final RGBA8888 pixels (HD or original fallback). */
int ow_tex_cache_resolve(ow_tex_cache *cache, uint32_t slot,
                         const ow_p3_tex_desc *tex, ow_tex_resolved *out_res);

/* Register a direct RGBA upload (no palette/indices, e.g. synthetic tests). */
int ow_tex_cache_register_rgba(ow_tex_cache *cache, uint32_t slot,
                               const uint8_t *rgba, uint32_t width, uint32_t height,
                               uint32_t see_through, uint32_t flag_80,
                               ow_tex_resolved *out_res);

const ow_tex_slot_info *ow_tex_cache_get_slot(const ow_tex_cache *cache, uint32_t slot);
ow_tex_cache_stats      ow_tex_cache_get_stats(const ow_tex_cache *cache);

#ifdef __cplusplus
}
#endif

#endif /* OW_TEX_CACHE_H */

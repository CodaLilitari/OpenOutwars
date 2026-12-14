/* WebAssembly Texture Cache Implementation (zero libpng/stb port download required).
 * Implements canonical RGB555/RGB565 -> RGBA8888 palette conversion and exact
 * archive-independent SHA-256 texture hashing matching src/renderer/ow_tex_cache.c.
 */

#include "renderer/ow_tex_cache.h"

#include <stdlib.h>
#include <string.h>

struct ow_tex_cache {
    int                hd_enabled;
    ow_tex_slot_info   slots[OW_RENDERER_MAX_TEXTURES];
    ow_tex_cache_stats stats;
};

static void wr_le32(uint8_t out[4], uint32_t v)
{
    out[0] = (uint8_t)(v & 0xFFu);
    out[1] = (uint8_t)((v >> 8u) & 0xFFu);
    out[2] = (uint8_t)((v >> 16u) & 0xFFu);
    out[3] = (uint8_t)((v >> 24u) & 0xFFu);
}

void ow_tex_decode_palette(const uint16_t palette[256], uint32_t is_565,
                           uint32_t see_through, uint8_t out_rgba_lut[256 * 4])
{
    unsigned int i;
    for (i = 0u; i < 256u; i++) {
        uint16_t c = palette[i];
        uint8_t r, g, b, a;
        if (is_565) {
            uint32_t r5 = (uint32_t)((c >> 11u) & 31u);
            uint32_t g6 = (uint32_t)((c >> 5u) & 63u);
            uint32_t b5 = (uint32_t)(c & 31u);
            r = (uint8_t)((r5 * 255u) / 31u);
            g = (uint8_t)((g6 * 255u) / 63u);
            b = (uint8_t)((b5 * 255u) / 31u);
        } else {
            uint32_t r5 = (uint32_t)((c >> 10u) & 31u);
            uint32_t g5 = (uint32_t)((c >> 5u) & 31u);
            uint32_t b5 = (uint32_t)(c & 31u);
            r = (uint8_t)((r5 * 255u) / 31u);
            g = (uint8_t)((g5 * 255u) / 31u);
            b = (uint8_t)((b5 * 255u) / 31u);
        }
        a = (see_through != 0u && c == 0u) ? 0u : 255u;
        out_rgba_lut[i * 4u + 0u] = r;
        out_rgba_lut[i * 4u + 1u] = g;
        out_rgba_lut[i * 4u + 2u] = b;
        out_rgba_lut[i * 4u + 3u] = a;
    }
}

void ow_tex_compute_hash(const ow_p3_tex_desc *tex, char out_hex[OW_SHA256_HEX_SIZE])
{
    ow_sha256_ctx ctx;
    uint8_t hdr[12];
    uint8_t lut[256 * 4];
    uint8_t digest[OW_SHA256_DIGEST_SIZE];

    if (tex == NULL || out_hex == NULL) return;
    ow_tex_decode_palette(tex->palette, tex->is_565, tex->see_through, lut);
    wr_le32(hdr + 0u, tex->width);
    wr_le32(hdr + 4u, tex->height);
    wr_le32(hdr + 8u, tex->see_through ? 1u : 0u);

    ow_sha256_init(&ctx);
    ow_sha256_update(&ctx, hdr, sizeof(hdr));
    ow_sha256_update(&ctx, lut, sizeof(lut));
    if (tex->pixels != NULL && tex->width > 0u && tex->height > 0u) {
        ow_sha256_update(&ctx, tex->pixels, (size_t)tex->width * (size_t)tex->height);
    }
    ow_sha256_final(&ctx, digest);
    ow_sha256_to_hex(digest, out_hex);
}

int ow_png_write_rgba(const char *path, uint32_t width, uint32_t height, const uint8_t *rgba)
{
    (void)path; (void)width; (void)height; (void)rgba;
    return -1;
}

int ow_png_write_rgba_atomic(const char *path, uint32_t width, uint32_t height,
                             const uint8_t *rgba, char out_sha256_hex[OW_SHA256_HEX_SIZE])
{
    (void)path; (void)width; (void)height; (void)rgba; (void)out_sha256_hex;
    return -1;
}

int ow_png_read_rgba(const char *path, uint8_t **out_rgba, uint32_t *out_width, uint32_t *out_height)
{
    (void)path; (void)out_rgba; (void)out_width; (void)out_height;
    return -1;
}

void ow_tex_free(void *ptr)
{
    free(ptr);
}

ow_tex_cache *ow_tex_cache_create(const char *dump_dir, const char *pack_dir, int hd_enabled)
{
    ow_tex_cache *c = (ow_tex_cache *)calloc(1u, sizeof(ow_tex_cache));
    (void)dump_dir;
    (void)pack_dir;
    if (c != NULL) {
        c->hd_enabled = hd_enabled ? 1 : 0;
    }
    return c;
}

void ow_tex_cache_destroy(ow_tex_cache *cache)
{
    free(cache);
}

void ow_tex_cache_set_dirs(ow_tex_cache *cache, const char *dump_dir, const char *pack_dir)
{
    (void)cache; (void)dump_dir; (void)pack_dir;
}

void ow_tex_cache_set_hd_enabled(ow_tex_cache *cache, int hd_enabled)
{
    if (cache != NULL) cache->hd_enabled = hd_enabled ? 1 : 0;
}

void ow_tex_cache_clear(ow_tex_cache *cache)
{
    if (cache != NULL) {
        memset(cache->slots, 0, sizeof(cache->slots));
    }
}

int ow_tex_cache_resolve(ow_tex_cache *cache, uint32_t slot,
                         const ow_p3_tex_desc *tex, ow_tex_resolved *out_res)
{
    uint8_t lut[256 * 4];
    uint8_t *rgba;
    size_t npix, i;
    ow_tex_slot_info *si;

    if (cache == NULL || slot >= OW_RENDERER_MAX_TEXTURES ||
        tex == NULL || tex->pixels == NULL || tex->palette == NULL ||
        tex->width == 0u || tex->height == 0u || out_res == NULL) {
        return -1;
    }
    memset(out_res, 0, sizeof(*out_res));
    npix = (size_t)tex->width * (size_t)tex->height;
    rgba = (uint8_t *)malloc(npix * 4u);
    if (rgba == NULL) return -1;

    ow_tex_decode_palette(tex->palette, tex->is_565, tex->see_through, lut);
    for (i = 0u; i < npix; i++) {
        uint8_t idx = tex->pixels[i];
        memcpy(rgba + i * 4u, lut + (size_t)idx * 4u, 4u);
    }

    ow_tex_compute_hash(tex, out_res->sha256_hex);
    out_res->rgba              = rgba;
    out_res->width             = tex->width;
    out_res->height            = tex->height;
    out_res->orig_width        = tex->width;
    out_res->orig_height       = tex->height;
    out_res->see_through       = tex->see_through;
    out_res->flag_80           = tex->flag_80;
    out_res->is_hd_replacement = 0;

    si = &cache->slots[slot];
    si->occupied          = 1;
    memcpy(si->sha256_hex, out_res->sha256_hex, OW_SHA256_HEX_SIZE);
    si->orig_width        = tex->width;
    si->orig_height       = tex->height;
    si->active_width      = tex->width;
    si->active_height     = tex->height;
    si->see_through       = tex->see_through;
    si->flag_40           = tex->flag_40;
    si->flag_80           = tex->flag_80;
    si->is_hd_replacement = 0;
    cache->stats.uploads++;
    return 0;
}

int ow_tex_cache_register_rgba(ow_tex_cache *cache, uint32_t slot,
                               const uint8_t *rgba, uint32_t width, uint32_t height,
                               uint32_t see_through, uint32_t flag_80,
                               ow_tex_resolved *out_res)
{
    uint8_t *copy;
    size_t bytes;
    ow_tex_slot_info *si;

    if (cache == NULL || slot >= OW_RENDERER_MAX_TEXTURES ||
        rgba == NULL || width == 0u || height == 0u || out_res == NULL) {
        return -1;
    }
    bytes = (size_t)width * (size_t)height * 4u;
    copy  = (uint8_t *)malloc(bytes);
    if (copy == NULL) return -1;
    memcpy(copy, rgba, bytes);

    memset(out_res, 0, sizeof(*out_res));
    out_res->rgba        = copy;
    out_res->width       = width;
    out_res->height      = height;
    out_res->orig_width  = width;
    out_res->orig_height = height;
    out_res->see_through = see_through;
    out_res->flag_80     = flag_80;
    ow_sha256_hex(copy, bytes, out_res->sha256_hex);

    si = &cache->slots[slot];
    si->occupied      = 1;
    memcpy(si->sha256_hex, out_res->sha256_hex, OW_SHA256_HEX_SIZE);
    si->orig_width    = width;
    si->orig_height   = height;
    si->active_width  = width;
    si->active_height = height;
    si->see_through   = see_through;
    si->flag_80       = flag_80;
    cache->stats.uploads++;
    return 0;
}

const ow_tex_slot_info *ow_tex_cache_get_slot(const ow_tex_cache *cache, uint32_t slot)
{
    if (cache == NULL || slot >= OW_RENDERER_MAX_TEXTURES || !cache->slots[slot].occupied) {
        return NULL;
    }
    return &cache->slots[slot];
}

ow_tex_cache_stats ow_tex_cache_get_stats(const ow_tex_cache *cache)
{
    ow_tex_cache_stats empty;
    memset(&empty, 0, sizeof(empty));
    return (cache != NULL) ? cache->stats : empty;
}

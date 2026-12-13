#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "renderer/ow_tex_cache.h"

#if defined(OW_HAVE_STB_IMAGE) && OW_HAVE_STB_IMAGE && (!defined(OW_HAVE_LIBPNG) || !OW_HAVE_LIBPNG)
#  define STBI_ONLY_PNG
#  include "stb_image.h"
#  include "stb_image_write.h"
#else
#  include <png.h>
#  include <setjmp.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#define ow_ensure_dir_one(p) _mkdir(p)
#else
#include <sys/stat.h>
#define ow_ensure_dir_one(p) mkdir((p), 0755)
#endif

struct ow_tex_cache {
    char               dump_dir[OW_PHASE3_PATH_CAP];
    char               pack_dir[OW_PHASE3_PATH_CAP];
    int                hd_enabled;
    ow_tex_slot_info   slots[OW_RENDERER_MAX_TEXTURES];
    ow_tex_cache_stats stats;
};

static void copy_dir_str(char dst[OW_PHASE3_PATH_CAP], const char *src)
{
    size_t n;
    if (src == NULL || src[0] == '\0') {
        dst[0] = '\0';
        return;
    }
    n = strlen(src);
    if (n >= OW_PHASE3_PATH_CAP) {
        n = OW_PHASE3_PATH_CAP - 1u;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void wr_le32_bytes(uint8_t out[4], uint32_t v)
{
    out[0] = (uint8_t)(v & 0xFFu);
    out[1] = (uint8_t)((v >> 8) & 0xFFu);
    out[2] = (uint8_t)((v >> 16) & 0xFFu);
    out[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void ensure_dir_recursive(const char *path)
{
    char tmp[OW_PHASE3_PATH_CAP];
    size_t len;
    size_t i;

    if (path == NULL || path[0] == '\0') {
        return;
    }
    copy_dir_str(tmp, path);
    len = strlen(tmp);
    for (i = 1; i < len; i++) {
        if (tmp[i] == '/' || tmp[i] == '\\') {
            char saved = tmp[i];
            tmp[i] = '\0';
            (void)ow_ensure_dir_one(tmp);
            tmp[i] = saved;
        }
    }
    (void)ow_ensure_dir_one(tmp);
}

static int file_exists_read(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (fp != NULL) {
        fclose(fp);
        return 1;
    }
    return 0;
}

void ow_tex_decode_palette(const uint16_t palette[256], uint32_t is_565,
                           uint32_t see_through, uint8_t out_rgba_lut[256 * 4])
{
    unsigned int i;
    for (i = 0; i < 256u; i++) {
        uint16_t c = palette[i];
        uint8_t r, g, b, a;
        if (is_565) {
            uint32_t r5 = (uint32_t)((c >> 11) & 31u);
            uint32_t g6 = (uint32_t)((c >> 5) & 63u);
            uint32_t b5 = (uint32_t)(c & 31u);
            r = (uint8_t)((r5 * 255u) / 31u);
            g = (uint8_t)((g6 * 255u) / 63u);
            b = (uint8_t)((b5 * 255u) / 31u);
        } else {
            uint32_t r5 = (uint32_t)((c >> 10) & 31u);
            uint32_t g5 = (uint32_t)((c >> 5) & 31u);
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

void ow_tex_compute_hash(const ow_p3_tex_desc *tex,
                         char out_hex[OW_SHA256_HEX_SIZE])
{
    ow_sha256_ctx ctx;
    uint8_t hdr[12];
    uint8_t lut[256 * 4];
    uint8_t digest[OW_SHA256_DIGEST_SIZE];
    size_t pixel_count;

    if (tex == NULL || tex->pixels == NULL || tex->palette == NULL ||
        tex->width == 0u || tex->height == 0u) {
        memset(out_hex, '0', OW_SHA256_HEX_SIZE - 1u);
        out_hex[OW_SHA256_HEX_SIZE - 1u] = '\0';
        return;
    }

    ow_tex_decode_palette(tex->palette, tex->is_565, tex->see_through, lut);
    wr_le32_bytes(hdr + 0u, tex->width);
    wr_le32_bytes(hdr + 4u, tex->height);
    wr_le32_bytes(hdr + 8u, tex->see_through ? 1u : 0u);

    pixel_count = (size_t)tex->width * (size_t)tex->height;
    ow_sha256_init(&ctx);
    ow_sha256_update(&ctx, hdr, sizeof(hdr));
    ow_sha256_update(&ctx, lut, sizeof(lut));
    ow_sha256_update(&ctx, tex->pixels, pixel_count);
    ow_sha256_final(&ctx, digest);
    ow_sha256_to_hex(digest, out_hex);
}

static void compute_rgba_hash(const uint8_t *rgba, uint32_t width, uint32_t height,
                              uint32_t see_through, char out_hex[OW_SHA256_HEX_SIZE])
{
    ow_sha256_ctx ctx;
    uint8_t hdr[12];
    uint8_t digest[OW_SHA256_DIGEST_SIZE];

    wr_le32_bytes(hdr + 0u, width);
    wr_le32_bytes(hdr + 4u, height);
    wr_le32_bytes(hdr + 8u, see_through ? 1u : 0u);

    ow_sha256_init(&ctx);
    ow_sha256_update(&ctx, "RGBA", 4u);
    ow_sha256_update(&ctx, hdr, sizeof(hdr));
    ow_sha256_update(&ctx, rgba, (size_t)width * (size_t)height * 4u);
    ow_sha256_final(&ctx, digest);
    ow_sha256_to_hex(digest, out_hex);
}

#if defined(OW_HAVE_STB_IMAGE) && OW_HAVE_STB_IMAGE && (!defined(OW_HAVE_LIBPNG) || !OW_HAVE_LIBPNG)
int ow_png_write_rgba(const char *path, uint32_t width, uint32_t height,
                      const uint8_t *rgba)
{
    if (path == NULL || rgba == NULL || width == 0u || height == 0u) {
        return -1;
    }
    return stbi_write_png(path, (int)width, (int)height, 4, rgba, (int)(width * 4u)) ? 0 : -1;
}

int ow_png_read_rgba(const char *path, uint8_t **out_rgba,
                     uint32_t *out_width, uint32_t *out_height)
{
    int w = 0, h = 0, comp = 0;
    unsigned char *stbi_px;
    uint8_t *copy;
    size_t bytes;

    if (path == NULL || out_rgba == NULL || out_width == NULL || out_height == NULL) {
        return -1;
    }
    *out_rgba = NULL;
    *out_width = 0u;
    *out_height = 0u;

    stbi_px = stbi_load(path, &w, &h, &comp, 4);
    if (stbi_px == NULL || w <= 0 || h <= 0 || w > 16384 || h > 16384) {
        if (stbi_px != NULL) {
            stbi_image_free(stbi_px);
        }
        return -1;
    }
    bytes = (size_t)w * (size_t)h * 4u;
    copy = (uint8_t *)malloc(bytes);
    if (copy == NULL) {
        stbi_image_free(stbi_px);
        return -1;
    }
    memcpy(copy, stbi_px, bytes);
    stbi_image_free(stbi_px);
    *out_rgba   = copy;
    *out_width  = (uint32_t)w;
    *out_height = (uint32_t)h;
    return 0;
}
#else
int ow_png_write_rgba(const char *path, uint32_t width, uint32_t height,
                      const uint8_t *rgba)
{
    FILE *volatile fp = NULL;
    png_structp png = NULL;
    png_infop info = NULL;
    png_bytep *volatile rows = NULL;
    uint32_t y;

    if (path == NULL || rgba == NULL || width == 0u || height == 0u) {
        return -1;
    }

    fp = fopen(path, "wb");
    if (fp == NULL) {
        return -1;
    }

    png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (png == NULL) {
        fclose(fp);
        return -1;
    }
    info = png_create_info_struct(png);
    if (info == NULL) {
        png_destroy_write_struct(&png, NULL);
        fclose(fp);
        return -1;
    }

    rows = (png_bytep *)malloc((size_t)height * sizeof(png_bytep));
    if (rows == NULL) {
        png_destroy_write_struct(&png, &info);
        fclose(fp);
        return -1;
    }
    for (y = 0; y < height; y++) {
        rows[y] = (png_bytep)(rgba + (size_t)y * (size_t)width * 4u);
    }

    if (setjmp(png_jmpbuf(png))) {
        free(rows);
        png_destroy_write_struct(&png, &info);
        fclose(fp);
        return -1;
    }

    png_init_io(png, fp);
    png_set_IHDR(png, info, width, height, 8, PNG_COLOR_TYPE_RGBA,
                 PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT,
                 PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);
    png_write_image(png, rows);
    png_write_end(png, NULL);

    free(rows);
    png_destroy_write_struct(&png, &info);
    fclose(fp);
    return 0;
}

int ow_png_read_rgba(const char *path, uint8_t **out_rgba,
                     uint32_t *out_width, uint32_t *out_height)
{
    FILE *volatile fp = NULL;
    png_structp png = NULL;
    png_infop info = NULL;
    uint8_t *volatile pixels = NULL;
    png_bytep *volatile rows = NULL;
    uint8_t sig[8];
    png_uint_32 w = 0;
    png_uint_32 h = 0;
    int bit_depth = 0;
    int color_type = 0;
    uint32_t y;

    if (path == NULL || out_rgba == NULL || out_width == NULL || out_height == NULL) {
        return -1;
    }
    *out_rgba = NULL;
    *out_width = 0u;
    *out_height = 0u;

    fp = fopen(path, "rb");
    if (fp == NULL) {
        return -1;
    }
    if (fread(sig, 1u, sizeof(sig), fp) != sizeof(sig) ||
        png_sig_cmp(sig, 0, sizeof(sig)) != 0) {
        fclose(fp);
        return -1;
    }

    png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (png == NULL) {
        fclose(fp);
        return -1;
    }
    info = png_create_info_struct(png);
    if (info == NULL) {
        png_destroy_read_struct(&png, NULL, NULL);
        fclose(fp);
        return -1;
    }

    if (setjmp(png_jmpbuf(png))) {
        free(rows);
        free(pixels);
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        return -1;
    }

    png_init_io(png, fp);
    png_set_sig_bytes(png, (int)sizeof(sig));
    png_read_info(png, info);

    w = png_get_image_width(png, info);
    h = png_get_image_height(png, info);
    bit_depth = png_get_bit_depth(png, info);
    color_type = png_get_color_type(png, info);

    if (w == 0u || h == 0u || w > 16384u || h > 16384u) {
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        return -1;
    }

    if (bit_depth == 16) {
        png_set_strip_16(png);
    }
    if (color_type == PNG_COLOR_TYPE_PALETTE) {
        png_set_palette_to_rgb(png);
    }
    if (color_type == PNG_COLOR_TYPE_GRAY && bit_depth < 8) {
        png_set_expand_gray_1_2_4_to_8(png);
    }
    if (png_get_valid(png, info, PNG_INFO_tRNS)) {
        png_set_tRNS_to_alpha(png);
    }
    if (color_type == PNG_COLOR_TYPE_RGB ||
        color_type == PNG_COLOR_TYPE_GRAY ||
        color_type == PNG_COLOR_TYPE_PALETTE) {
        png_set_filler(png, 0xFFu, PNG_FILLER_AFTER);
    }
    if (color_type == PNG_COLOR_TYPE_GRAY ||
        color_type == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png);
    }
    png_read_update_info(png, info);

    pixels = (uint8_t *)malloc((size_t)w * (size_t)h * 4u);
    rows   = (png_bytep *)malloc((size_t)h * sizeof(png_bytep));
    if (pixels == NULL || rows == NULL) {
        free(rows);
        free(pixels);
        png_destroy_read_struct(&png, &info, NULL);
        fclose(fp);
        return -1;
    }

    for (y = 0; y < (uint32_t)h; y++) {
        rows[y] = (png_bytep)(pixels + (size_t)y * (size_t)w * 4u);
    }
    png_read_image(png, rows);
    png_read_end(png, NULL);

    free(rows);
    png_destroy_read_struct(&png, &info, NULL);
    fclose(fp);

    *out_rgba   = pixels;
    *out_width  = (uint32_t)w;
    *out_height = (uint32_t)h;
    return 0;
}
#endif

void ow_tex_free(void *ptr)
{
    free(ptr);
}

ow_tex_cache *ow_tex_cache_create(const char *dump_dir, const char *pack_dir,
                                  int hd_enabled)
{
    ow_tex_cache *cache = (ow_tex_cache *)calloc(1u, sizeof(ow_tex_cache));
    if (cache == NULL) {
        return NULL;
    }
    copy_dir_str(cache->dump_dir, dump_dir);
    copy_dir_str(cache->pack_dir, pack_dir);
    cache->hd_enabled = hd_enabled ? 1 : 0;
    return cache;
}

void ow_tex_cache_destroy(ow_tex_cache *cache)
{
    free(cache);
}

void ow_tex_cache_set_dirs(ow_tex_cache *cache, const char *dump_dir,
                           const char *pack_dir)
{
    if (cache == NULL) {
        return;
    }
    copy_dir_str(cache->dump_dir, dump_dir);
    copy_dir_str(cache->pack_dir, pack_dir);
}

void ow_tex_cache_set_hd_enabled(ow_tex_cache *cache, int hd_enabled)
{
    if (cache != NULL) {
        cache->hd_enabled = hd_enabled ? 1 : 0;
    }
}

void ow_tex_cache_clear(ow_tex_cache *cache)
{
    if (cache == NULL) {
        return;
    }
    memset(cache->slots, 0, sizeof(cache->slots));
}

static int resolve_common(ow_tex_cache *cache, uint32_t slot,
                          const char hash_hex[OW_SHA256_HEX_SIZE],
                          const uint8_t *orig_rgba,
                          uint32_t orig_w, uint32_t orig_h,
                          uint32_t see_through, uint32_t flag_40, uint32_t flag_80,
                          ow_tex_resolved *out_res)
{
    uint8_t *final_rgba = NULL;
    uint32_t final_w = orig_w;
    uint32_t final_h = orig_h;
    int is_hd = 0;

    if (cache == NULL || slot >= OW_RENDERER_MAX_TEXTURES ||
        orig_rgba == NULL || out_res == NULL) {
        return -1;
    }

    cache->stats.uploads++;

    /* Dump mode: save <dump_dir>/<sha256>.png once per unique texture hash. */
    if (cache->dump_dir[0] != '\0') {
        char dump_path[OW_PHASE3_PATH_CAP + 80u];
        ensure_dir_recursive(cache->dump_dir);
        snprintf(dump_path, sizeof(dump_path), "%s/%s.png", cache->dump_dir, hash_hex);
        if (!file_exists_read(dump_path)) {
            if (ow_png_write_rgba(dump_path, orig_w, orig_h, orig_rgba) == 0) {
                cache->stats.dumps_written++;
            }
        }
    }

    /* Replacement mode: probe <pack_dir>/<sha256>.png when HD textures enabled. */
    if (cache->hd_enabled && cache->pack_dir[0] != '\0') {
        char pack_path[OW_PHASE3_PATH_CAP + 80u];
        uint8_t *hd_rgba = NULL;
        uint32_t hd_w = 0u;
        uint32_t hd_h = 0u;

        snprintf(pack_path, sizeof(pack_path), "%s/%s.png", cache->pack_dir, hash_hex);
        if (ow_png_read_rgba(pack_path, &hd_rgba, &hd_w, &hd_h) == 0) {
            final_rgba = hd_rgba;
            final_w = hd_w;
            final_h = hd_h;
            is_hd = 1;
            cache->stats.hd_hits++;
        } else {
            cache->stats.hd_fallbacks++;
        }
    }

    if (final_rgba == NULL) {
        size_t bytes = (size_t)orig_w * (size_t)orig_h * 4u;
        final_rgba = (uint8_t *)malloc(bytes);
        if (final_rgba == NULL) {
            return -1;
        }
        memcpy(final_rgba, orig_rgba, bytes);
    }

    /* Record slot metadata. */
    memset(&cache->slots[slot], 0, sizeof(cache->slots[slot]));
    cache->slots[slot].occupied          = 1;
    memcpy(cache->slots[slot].sha256_hex, hash_hex, OW_SHA256_HEX_SIZE);
    cache->slots[slot].orig_width        = orig_w;
    cache->slots[slot].orig_height       = orig_h;
    cache->slots[slot].active_width      = final_w;
    cache->slots[slot].active_height     = final_h;
    cache->slots[slot].see_through       = see_through ? 1u : 0u;
    cache->slots[slot].flag_40           = flag_40 ? 1u : 0u;
    cache->slots[slot].flag_80           = flag_80 ? 1u : 0u;
    cache->slots[slot].is_hd_replacement = is_hd;

    out_res->rgba              = final_rgba;
    out_res->width             = final_w;
    out_res->height            = final_h;
    out_res->orig_width        = orig_w;
    out_res->orig_height       = orig_h;
    out_res->see_through       = see_through ? 1u : 0u;
    out_res->flag_80           = flag_80 ? 1u : 0u;
    out_res->is_hd_replacement = is_hd;
    memcpy(out_res->sha256_hex, hash_hex, OW_SHA256_HEX_SIZE);
    return 0;
}

int ow_tex_cache_resolve(ow_tex_cache *cache, uint32_t slot,
                         const ow_p3_tex_desc *tex, ow_tex_resolved *out_res)
{
    uint8_t lut[256 * 4];
    char hash_hex[OW_SHA256_HEX_SIZE];
    uint8_t *orig_rgba;
    size_t count;
    size_t i;
    int rc;

    if (cache == NULL || tex == NULL || tex->pixels == NULL || tex->palette == NULL ||
        tex->width == 0u || tex->height == 0u || out_res == NULL) {
        return -1;
    }

    ow_tex_decode_palette(tex->palette, tex->is_565, tex->see_through, lut);
    ow_tex_compute_hash(tex, hash_hex);

    count = (size_t)tex->width * (size_t)tex->height;
    orig_rgba = (uint8_t *)malloc(count * 4u);
    if (orig_rgba == NULL) {
        return -1;
    }
    for (i = 0; i < count; i++) {
        uint8_t idx = tex->pixels[i];
        memcpy(orig_rgba + i * 4u, lut + (size_t)idx * 4u, 4u);
    }

    rc = resolve_common(cache, slot, hash_hex, orig_rgba,
                        tex->width, tex->height,
                        tex->see_through, tex->flag_40, tex->flag_80,
                        out_res);
    free(orig_rgba);
    return rc;
}

int ow_tex_cache_register_rgba(ow_tex_cache *cache, uint32_t slot,
                               const uint8_t *rgba, uint32_t width, uint32_t height,
                               uint32_t see_through, uint32_t flag_80,
                               ow_tex_resolved *out_res)
{
    char hash_hex[OW_SHA256_HEX_SIZE];
    if (cache == NULL || rgba == NULL || width == 0u || height == 0u || out_res == NULL) {
        return -1;
    }
    compute_rgba_hash(rgba, width, height, see_through, hash_hex);
    return resolve_common(cache, slot, hash_hex, rgba, width, height,
                          see_through, 0u, flag_80, out_res);
}

const ow_tex_slot_info *ow_tex_cache_get_slot(const ow_tex_cache *cache, uint32_t slot)
{
    if (cache == NULL || slot >= OW_RENDERER_MAX_TEXTURES) {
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

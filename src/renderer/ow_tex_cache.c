#if !defined(_WIN32)
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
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
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#define ow_ensure_dir_one(p) _mkdir(p)
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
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

typedef struct png_mem_buf {
    uint8_t *data;
    size_t   len;
    size_t   cap;
    int      oom;
} png_mem_buf;

static int png_mem_append(png_mem_buf *b, const void *src, size_t n)
{
    if (b == NULL || b->oom) return -1;
    if (n == 0u) return 0;
    if (n > (size_t)64u * 1024u * 1024u || b->len > (size_t)64u * 1024u * 1024u - n) {
        b->oom = 1;
        return -1;
    }
    if (b->len + n > b->cap) {
        size_t ncap = (b->cap == 0u) ? 4096u : b->cap;
        uint8_t *nbuf;
        while (ncap < b->len + n) {
            if (ncap > ((size_t)1u << 26)) {
                ncap = b->len + n;
                break;
            }
            ncap *= 2u;
        }
        nbuf = (uint8_t *)realloc(b->data, ncap);
        if (nbuf == NULL) {
            b->oom = 1;
            return -1;
        }
        b->data = nbuf;
        b->cap  = ncap;
    }
    memcpy(b->data + b->len, src, n);
    b->len += n;
    return 0;
}

static unsigned long next_png_tmp_seq(void)
{
#if defined(_WIN32)
    static volatile LONG g_seq = 0;
    return (unsigned long)InterlockedIncrement(&g_seq);
#elif defined(__GNUC__) || defined(__clang__)
    static unsigned long g_seq = 0;
    return __atomic_add_fetch(&g_seq, 1ul, __ATOMIC_RELAXED);
#else
    static unsigned long g_seq = 0;
    return ++g_seq;
#endif
}

static int write_png_bytes_atomic(const char *path, const uint8_t *bytes, size_t len)
{
    const char *sep = NULL;
    const char *p;
    char parent[OW_PHASE3_PATH_CAP + 256u];
    const char *base_name;
    size_t plen;

    if (path == NULL || path[0] == '\0' || bytes == NULL || len == 0u) {
        return -1;
    }
    for (p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') {
            sep = p;
        }
    }
    if (sep == NULL) {
        parent[0] = '.';
        parent[1] = '\0';
        base_name = path;
    } else {
        plen = (size_t)(sep - path);
        if (plen == 0u) {
            parent[0] = *sep;
            parent[1] = '\0';
        } else {
            if (plen >= sizeof(parent)) {
                return -1;
            }
            memcpy(parent, path, plen);
            parent[plen] = '\0';
        }
        base_name = sep + 1;
    }
    if (base_name[0] == '\0' || strcmp(base_name, ".") == 0 || strcmp(base_name, "..") == 0) {
        return -1;
    }

#if defined(_WIN32)
    {
        DWORD pattr = GetFileAttributesA(parent);
        DWORD dattr;
        char tmp_path[OW_PHASE3_PATH_CAP + 320u];
        HANDLE h = INVALID_HANDLE_VALUE;
        int attempt;
        size_t off = 0u;

        if (pattr == INVALID_FILE_ATTRIBUTES ||
            (pattr & FILE_ATTRIBUTE_DIRECTORY) == 0u ||
            (pattr & FILE_ATTRIBUTE_REPARSE_POINT) != 0u) {
            return -1;
        }
        dattr = GetFileAttributesA(path);
        if (dattr != INVALID_FILE_ATTRIBUTES &&
            ((dattr & FILE_ATTRIBUTE_REPARSE_POINT) != 0u ||
             (dattr & FILE_ATTRIBUTE_DIRECTORY) != 0u)) {
            return -1;
        }
        for (attempt = 0; attempt < 32; attempt++) {
            unsigned long seq = next_png_tmp_seq();
            int n = snprintf(tmp_path, sizeof(tmp_path), "%s\\.owpng.tmp.%lu.%lu",
                             parent, (unsigned long)GetCurrentProcessId(), seq);
            if (n <= 0 || (size_t)n >= sizeof(tmp_path)) {
                return -1;
            }
            h = CreateFileA(tmp_path, GENERIC_WRITE, 0u, NULL, CREATE_NEW,
                            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
            if (h != INVALID_HANDLE_VALUE) {
                break;
            }
            if (GetLastError() != ERROR_FILE_EXISTS) {
                return -1;
            }
        }
        if (h == INVALID_HANDLE_VALUE) {
            return -1;
        }
        while (off < len) {
            DWORD chunk = (len - off > 0x40000000u) ? 0x40000000u : (DWORD)(len - off);
            DWORD written = 0u;
            if (!WriteFile(h, bytes + off, chunk, &written, NULL) || written == 0u) {
                CloseHandle(h);
                DeleteFileA(tmp_path);
                return -1;
            }
            off += (size_t)written;
        }
        if (!FlushFileBuffers(h)) {
            CloseHandle(h);
            DeleteFileA(tmp_path);
            return -1;
        }
        CloseHandle(h);

        dattr = GetFileAttributesA(path);
        if (dattr != INVALID_FILE_ATTRIBUTES &&
            ((dattr & FILE_ATTRIBUTE_REPARSE_POINT) != 0u ||
             (dattr & FILE_ATTRIBUTE_DIRECTORY) != 0u)) {
            DeleteFileA(tmp_path);
            return -1;
        }
        if (!MoveFileExA(tmp_path, path, MOVEFILE_REPLACE_EXISTING)) {
            DeleteFileA(tmp_path);
            return -1;
        }
        return 0;
    }
#else
    {
        int dirfd;
        struct stat dst_st;
        char tmp_name[128];
        int fd = -1;
        int attempt;
        size_t off = 0u;

        dirfd = open(parent, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
        if (dirfd < 0) {
            return -1;
        }
        if (fstatat(dirfd, base_name, &dst_st, AT_SYMLINK_NOFOLLOW) == 0) {
            if (!S_ISREG(dst_st.st_mode)) {
                close(dirfd);
                return -1;
            }
        } else if (errno != ENOENT) {
            close(dirfd);
            return -1;
        }

        for (attempt = 0; attempt < 32; attempt++) {
            unsigned long seq = next_png_tmp_seq();
            int n = snprintf(tmp_name, sizeof(tmp_name), ".owpng.tmp.%lu.%lu",
                             (unsigned long)getpid(), seq);
            if (n <= 0 || (size_t)n >= sizeof(tmp_name)) {
                close(dirfd);
                return -1;
            }
            fd = openat(dirfd, tmp_name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
            if (fd >= 0) {
                break;
            }
            if (errno != EEXIST) {
                close(dirfd);
                return -1;
            }
        }
        if (fd < 0) {
            close(dirfd);
            return -1;
        }

        while (off < len) {
            ssize_t nw = write(fd, bytes + off, len - off);
            if (nw < 0) {
                if (errno == EINTR) continue;
                close(fd);
                (void)unlinkat(dirfd, tmp_name, 0);
                close(dirfd);
                return -1;
            }
            if (nw == 0) {
                close(fd);
                (void)unlinkat(dirfd, tmp_name, 0);
                close(dirfd);
                return -1;
            }
            off += (size_t)nw;
        }
        if (fsync(fd) != 0) {
            close(fd);
            (void)unlinkat(dirfd, tmp_name, 0);
            close(dirfd);
            return -1;
        }
        if (close(fd) != 0) {
            (void)unlinkat(dirfd, tmp_name, 0);
            close(dirfd);
            return -1;
        }

        if (fstatat(dirfd, base_name, &dst_st, AT_SYMLINK_NOFOLLOW) == 0 &&
            !S_ISREG(dst_st.st_mode)) {
            (void)unlinkat(dirfd, tmp_name, 0);
            close(dirfd);
            return -1;
        }
        if (renameat(dirfd, tmp_name, dirfd, base_name) != 0) {
            (void)unlinkat(dirfd, tmp_name, 0);
            close(dirfd);
            return -1;
        }
        close(dirfd);
        return 0;
    }
#endif
}

#if defined(OW_HAVE_STB_IMAGE) && OW_HAVE_STB_IMAGE && (!defined(OW_HAVE_LIBPNG) || !OW_HAVE_LIBPNG)
static void stb_mem_write_cb(void *context, void *data, int size)
{
    png_mem_buf *b = (png_mem_buf *)context;
    if (size <= 0) return;
    (void)png_mem_append(b, data, (size_t)size);
}

static int encode_png_rgba_mem(uint32_t width, uint32_t height,
                               const uint8_t *rgba, png_mem_buf *out_buf)
{
    if (rgba == NULL || out_buf == NULL || width == 0u || height == 0u ||
        width > 16384u || height > 16384u) {
        return -1;
    }
    if (!stbi_write_png_to_func(stb_mem_write_cb, out_buf,
                                (int)width, (int)height, 4, rgba,
                                (int)(width * 4u)) ||
        out_buf->oom || out_buf->len == 0u) {
        return -1;
    }
    return 0;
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
static void libpng_mem_write_cb(png_structp png_ptr, png_bytep data, png_size_t length)
{
    png_mem_buf *b = (png_mem_buf *)png_get_io_ptr(png_ptr);
    if (png_mem_append(b, data, (size_t)length) != 0) {
        png_error(png_ptr, "PNG memory buffer write failed");
    }
}

static void libpng_mem_flush_cb(png_structp png_ptr)
{
    (void)png_ptr;
}

static int encode_png_rgba_mem(uint32_t width, uint32_t height,
                               const uint8_t *rgba, png_mem_buf *out_buf)
{
    png_structp png = NULL;
    png_infop info = NULL;
    png_bytep *volatile rows = NULL;
    uint32_t y;

    if (rgba == NULL || out_buf == NULL || width == 0u || height == 0u ||
        width > 16384u || height > 16384u) {
        return -1;
    }

    png = png_create_write_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (png == NULL) {
        return -1;
    }
    info = png_create_info_struct(png);
    if (info == NULL) {
        png_destroy_write_struct(&png, NULL);
        return -1;
    }

    rows = (png_bytep *)malloc((size_t)height * sizeof(png_bytep));
    if (rows == NULL) {
        png_destroy_write_struct(&png, &info);
        return -1;
    }
    for (y = 0; y < height; y++) {
        rows[y] = (png_bytep)(rgba + (size_t)y * (size_t)width * 4u);
    }

    if (setjmp(png_jmpbuf(png))) {
        free(rows);
        png_destroy_write_struct(&png, &info);
        return -1;
    }

    png_set_write_fn(png, out_buf, libpng_mem_write_cb, libpng_mem_flush_cb);
    png_set_IHDR(png, info, width, height, 8, PNG_COLOR_TYPE_RGBA,
                 PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT,
                 PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);
    png_write_image(png, rows);
    png_write_end(png, NULL);

    free(rows);
    png_destroy_write_struct(&png, &info);
    return (out_buf->oom || out_buf->len == 0u) ? -1 : 0;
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

int ow_png_write_rgba_atomic(const char *path, uint32_t width, uint32_t height,
                             const uint8_t *rgba,
                             char out_sha256_hex[OW_SHA256_HEX_SIZE])
{
    png_mem_buf buf;
    int rc;

    if (path == NULL || rgba == NULL || width == 0u || height == 0u) {
        return -1;
    }
    memset(&buf, 0, sizeof(buf));
    if (encode_png_rgba_mem(width, height, rgba, &buf) != 0) {
        free(buf.data);
        return -1;
    }
    if (out_sha256_hex != NULL) {
        ow_sha256_ctx ctx;
        uint8_t digest[OW_SHA256_DIGEST_SIZE];
        ow_sha256_init(&ctx);
        ow_sha256_update(&ctx, buf.data, buf.len);
        ow_sha256_final(&ctx, digest);
        ow_sha256_to_hex(digest, out_sha256_hex);
    }
    rc = write_png_bytes_atomic(path, buf.data, buf.len);
    free(buf.data);
    return rc;
}

int ow_png_write_rgba(const char *path, uint32_t width, uint32_t height,
                      const uint8_t *rgba)
{
    return ow_png_write_rgba_atomic(path, width, height, rgba, NULL);
}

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
    /* Keep the pack identifier based on the original D3D palette. The
     * collected pictures key index 255, even if another entry is black. */
    if (tex->see_through == OW_TEX_KEY_INDEX_255) {
        for (i = 0; i < 255u; i++) lut[4u * i + 3u] = 255u;
        memset(lut + 255u * 4u, 0, 4u);
    }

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

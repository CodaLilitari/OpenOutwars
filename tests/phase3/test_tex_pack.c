#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "ow_test.h"
#include "renderer/ow_tex_cache.h"

#include <stdlib.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#define ow_mkdir(p) _mkdir(p)
#define ow_rmdir(p) _rmdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define ow_mkdir(p) mkdir((p), 0700)
#define ow_rmdir(p) rmdir(p)
#endif

static uint16_t pack_rgb555(uint8_t r5, uint8_t g5, uint8_t b5)
{
    return (uint16_t)(((uint16_t)(r5 & 31u) << 10) |
                      ((uint16_t)(g5 & 31u) << 5)  |
                      (uint16_t)(b5 & 31u));
}

static void test_deterministic_hashing(void)
{
    uint16_t pal_a[256];
    uint16_t pal_b[256];
    uint8_t  pix_a[16 * 16];
    uint8_t  pix_b[16 * 16];
    ow_p3_tex_desc ta, tb;
    char ha[OW_SHA256_HEX_SIZE];
    char hb[OW_SHA256_HEX_SIZE];
    unsigned int i;

    memset(pal_a, 0, sizeof(pal_a));
    pal_a[0] = 0u; /* transparent key when see_through=1 */
    pal_a[1] = pack_rgb555(31u, 0u, 0u);
    pal_a[2] = pack_rgb555(0u, 31u, 0u);
    pal_a[3] = pack_rgb555(0u, 0u, 31u);
    memcpy(pal_b, pal_a, sizeof(pal_a));

    for (i = 0; i < sizeof(pix_a); i++) {
        pix_a[i] = (uint8_t)(i & 3u);
        pix_b[i] = (uint8_t)(i & 3u);
    }

    memset(&ta, 0, sizeof(ta));
    ta.pixels = pix_a; ta.palette = pal_a; ta.width = 16u; ta.height = 16u;
    ta.see_through = 1u; ta.is_565 = 0u;

    tb = ta;
    tb.pixels = pix_b; tb.palette = pal_b;

    ow_tex_compute_hash(&ta, ha);
    ow_tex_compute_hash(&tb, hb);
    OW_ASSERT_STREQ(ha, hb);
    OW_ASSERT_EQ_SIZE(strlen(ha), 64u);

    /* Changing one pixel flips hash. */
    pix_b[77] = 2u;
    ow_tex_compute_hash(&tb, hb);
    OW_ASSERT(strcmp(ha, hb) != 0);
    pix_b[77] = pix_a[77];

    /* Changing see_through flips hash. */
    tb.see_through = 0u;
    ow_tex_compute_hash(&tb, hb);
    OW_ASSERT(strcmp(ha, hb) != 0);
    tb.see_through = 1u;

    /* Changing palette flips hash. */
    pal_b[1] = pack_rgb555(30u, 0u, 0u);
    ow_tex_compute_hash(&tb, hb);
    OW_ASSERT(strcmp(ha, hb) != 0);
}

static void test_dump_replace_and_fallback(void)
{
    char root[256];
    char dump_dir[320];
    char pack_dir[320];
    char dumped_png[448];
    char dumped_png2[448];
    char pack_png[448];
    char corrupt_png[448];
    uint16_t pal[256];
    uint8_t  pix1[16 * 16];
    uint8_t  pix2[16 * 16];
    ow_p3_tex_desc t1, t2;
    char h1[OW_SHA256_HEX_SIZE];
    char h2[OW_SHA256_HEX_SIZE];
    ow_tex_cache *cache;
    ow_tex_resolved res;
    ow_tex_cache_stats st;
    uint8_t *readback = NULL;
    uint32_t rw = 0u, rh = 0u;
    uint8_t hd_img[32 * 32 * 4];
    size_t i;

#if defined(_WIN32)
    snprintf(root, sizeof(root), "ow_tex_test_%lu", (unsigned long)GetCurrentProcessId());
#else
    snprintf(root, sizeof(root), "/tmp/ow_tex_test_%ld", (long)getpid());
#endif
    snprintf(dump_dir, sizeof(dump_dir), "%s/dump", root);
    snprintf(pack_dir, sizeof(pack_dir), "%s/pack", root);
    (void)ow_mkdir(root);
    (void)ow_mkdir(dump_dir);
    (void)ow_mkdir(pack_dir);

    memset(pal, 0, sizeof(pal));
    pal[0] = 0u;
    pal[1] = pack_rgb555(31u, 15u, 0u);
    pal[2] = pack_rgb555(0u, 31u, 31u);
    for (i = 0; i < sizeof(pix1); i++) {
        pix1[i] = (uint8_t)((i % 4u == 0u) ? 0u : 1u);
        pix2[i] = (uint8_t)((i % 3u == 0u) ? 2u : 1u);
    }

    memset(&t1, 0, sizeof(t1));
    t1.pixels = pix1; t1.palette = pal; t1.width = 16u; t1.height = 16u; t1.see_through = 1u;
    t2 = t1;
    t2.pixels = pix2; t2.see_through = 0u;

    ow_tex_compute_hash(&t1, h1);
    ow_tex_compute_hash(&t2, h2);
    OW_ASSERT(strcmp(h1, h2) != 0);

    /* Phase 1: Dump mode with HD disabled (Classic behavior). */
    cache = ow_tex_cache_create(dump_dir, pack_dir, 0);
    OW_ASSERT(cache != NULL);

    OW_ASSERT_EQ_INT(ow_tex_cache_resolve(cache, 0u, &t1, &res), 0);
    OW_ASSERT_EQ_U32(res.width, 16u);
    OW_ASSERT_EQ_U32(res.height, 16u);
    OW_ASSERT_EQ_INT(res.is_hd_replacement, 0);
    /* Pixel 0 has index 0 + colour 0x0000 + see_through -> alpha == 0. */
    OW_ASSERT_EQ_U32(res.rgba[3], 0u);
    /* Pixel 1 has index 1 -> alpha == 255. */
    OW_ASSERT_EQ_U32(res.rgba[7], 255u);
    ow_tex_free(res.rgba);

    /* Re-uploading identical texture should not rewrite dump file. */
    OW_ASSERT_EQ_INT(ow_tex_cache_resolve(cache, 1u, &t1, &res), 0);
    ow_tex_free(res.rgba);
    st = ow_tex_cache_get_stats(cache);
    OW_ASSERT_EQ_U32(st.dumps_written, 1u);

    /* Verify dumped PNG round-trips via libpng. */
    snprintf(dumped_png, sizeof(dumped_png), "%s/%s.png", dump_dir, h1);
    OW_ASSERT_EQ_INT(ow_png_read_rgba(dumped_png, &readback, &rw, &rh), 0);
    OW_ASSERT_EQ_U32(rw, 16u);
    OW_ASSERT_EQ_U32(rh, 16u);
    OW_ASSERT_EQ_U32(readback[3], 0u);
    OW_ASSERT_EQ_U32(readback[7], 255u);
    ow_tex_free(readback);

    /* Phase 2: Write a 2x arbitrary-resolution HD replacement PNG for h1,
     * and a corrupt non-PNG file for h2 to test graceful fallback. */
    for (i = 0; i < 32u * 32u; i++) {
        hd_img[i * 4u + 0u] = 220u;
        hd_img[i * 4u + 1u] = 40u;
        hd_img[i * 4u + 2u] = 180u;
        hd_img[i * 4u + 3u] = 255u;
    }
    snprintf(pack_png, sizeof(pack_png), "%s/%s.png", pack_dir, h1);
    OW_ASSERT_EQ_INT(ow_png_write_rgba(pack_png, 32u, 32u, hd_img), 0);

    snprintf(corrupt_png, sizeof(corrupt_png), "%s/%s.png", pack_dir, h2);
    {
        FILE *fp = fopen(corrupt_png, "wb");
        OW_ASSERT(fp != NULL);
        fwrite("NOT_A_VALID_PNG", 1u, 15u, fp);
        fclose(fp);
    }

    /* With HD still disabled, pack is ignored. */
    OW_ASSERT_EQ_INT(ow_tex_cache_resolve(cache, 2u, &t1, &res), 0);
    OW_ASSERT_EQ_INT(res.is_hd_replacement, 0);
    OW_ASSERT_EQ_U32(res.width, 16u);
    ow_tex_free(res.rgba);

    /* Enable HD: h1 loads 32x32 replacement, h2 silently falls back to 16x16 original. */
    ow_tex_cache_set_hd_enabled(cache, 1);
    OW_ASSERT_EQ_INT(ow_tex_cache_resolve(cache, 3u, &t1, &res), 0);
    OW_ASSERT_EQ_INT(res.is_hd_replacement, 1);
    OW_ASSERT_EQ_U32(res.width, 32u);
    OW_ASSERT_EQ_U32(res.height, 32u);
    OW_ASSERT_EQ_U32(res.rgba[0], 220u);
    OW_ASSERT_EQ_U32(res.rgba[1], 40u);
    OW_ASSERT_EQ_U32(res.rgba[2], 180u);
    ow_tex_free(res.rgba);

    OW_ASSERT_EQ_INT(ow_tex_cache_resolve(cache, 4u, &t2, &res), 0);
    OW_ASSERT_EQ_INT(res.is_hd_replacement, 0);
    OW_ASSERT_EQ_U32(res.width, 16u);
    OW_ASSERT_EQ_U32(res.height, 16u);
    ow_tex_free(res.rgba);

    st = ow_tex_cache_get_stats(cache);
    OW_ASSERT_EQ_U32(st.hd_hits, 1u);
    OW_ASSERT_EQ_U32(st.hd_fallbacks, 1u);
    OW_ASSERT(ow_tex_cache_get_slot(cache, 3u)->is_hd_replacement == 1);
    OW_ASSERT(ow_tex_cache_get_slot(cache, 4u)->is_hd_replacement == 0);

    ow_tex_cache_destroy(cache);

    snprintf(dumped_png2, sizeof(dumped_png2), "%s/%s.png", dump_dir, h2);
    remove(dumped_png);
    remove(dumped_png2);
    remove(pack_png);
    remove(corrupt_png);
    ow_rmdir(dump_dir);
    ow_rmdir(pack_dir);
    ow_rmdir(root);
}

int main(void)
{
    OW_RUN_TEST(test_deterministic_hashing);
    OW_RUN_TEST(test_dump_replace_and_fallback);
    OW_TEST_FINISH("test_tex_pack");
}

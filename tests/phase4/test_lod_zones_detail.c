#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

/* OpenOutwars Phase 4 — Handoff Item 6 Verification Suite:
 *   1. Exact 0x4DDE3F..0x4DDF80 LOD arithmetic (divide by detail divisor FIRST,
 *      then multiply by 4096 / << 12) across Low/Medium/High and integer
 *      boundary cases that distinguish divide-first from multiply-first.
 *   2. Synthetic binary .DPC scene-graph preservation (zero load-time
 *      flattening), scale + translation + 3-band LOD + 6-plane Zone volume
 *      exact boundary switching, and cyclic .DPC rejection.
 *   3. Detail-level fog & clip scaling across Low (0.5x) / Medium (0.75x) /
 *      High (1.0x), 0x4CDF84 clip truncation, per-channel
 *      SW fog factors & D3D mean fog end, and mis_fog_on & user_fog_enabled.
 *   4. Real GOG .DPC verification on mik01.dpc (92 LODs), anub01.dpc (33 zones,
 *      exact 58 meshes when all zones outside matching docs/data-files.md), and
 *      rag01.dpc (8 zones, 53 LODs), including live zone boundary crossing.
 *   5. Real GOG offscreen GL3 rendering across Low / Medium / High in
 *      classic_sw, classic_d3d, and enhanced modes on Mik01 & Anub01.
 */

#include "renderer/ow_visual_mode.h"
#include "standalone/ow_ai.h"
#include "standalone/ow_formats.h"
#include "standalone/ow_game.h"
#include "standalone/ow_sim.h"

#include "../phase3/ow_test.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#define ow_lzd_mkdir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define ow_lzd_mkdir(p) mkdir((p), 0755)
#endif

/* ---------------------------------------------------------------------------
 * Minimal Binary Writer for Synthetic DCPM v0x43 Fixtures
 * --------------------------------------------------------------------------- */

typedef struct lzd_buf {
    uint8_t *data;
    size_t   len;
    size_t   cap;
} lzd_buf;

static void lb_free(lzd_buf *b)
{
    free(b->data);
    b->data = NULL;
    b->len = b->cap = 0u;
}

static void lb_put(lzd_buf *b, const void *src, size_t n)
{
    if (b->len + n > b->cap) {
        size_t ncap = (b->cap == 0u) ? 512u : (b->cap * 2u);
        while (ncap < b->len + n) ncap *= 2u;
        b->data = (uint8_t *)realloc(b->data, ncap);
        b->cap  = ncap;
    }
    if (n > 0u) {
        memcpy(b->data + b->len, src, n);
        b->len += n;
    }
}

static void lb_u8(lzd_buf *b, uint8_t v) { lb_put(b, &v, 1u); }

static void lb_u16(lzd_buf *b, uint16_t v)
{
    uint8_t d[2];
    d[0] = (uint8_t)(v & 0xFFu);
    d[1] = (uint8_t)((v >> 8u) & 0xFFu);
    lb_put(b, d, 2u);
}

static void lb_i16(lzd_buf *b, int16_t v) { lb_u16(b, (uint16_t)v); }

static void lb_u32(lzd_buf *b, uint32_t v)
{
    uint8_t d[4];
    d[0] = (uint8_t)(v & 0xFFu);
    d[1] = (uint8_t)((v >> 8u) & 0xFFu);
    d[2] = (uint8_t)((v >> 16u) & 0xFFu);
    d[3] = (uint8_t)((v >> 24u) & 0xFFu);
    lb_put(b, d, 4u);
}

static void lb_i32(lzd_buf *b, int32_t v) { lb_u32(b, (uint32_t)v); }

static void lb_patch_u32(lzd_buf *b, size_t off, uint32_t v)
{
    b->data[off + 0u] = (uint8_t)(v & 0xFFu);
    b->data[off + 1u] = (uint8_t)((v >> 8u) & 0xFFu);
    b->data[off + 2u] = (uint8_t)((v >> 16u) & 0xFFu);
    b->data[off + 3u] = (uint8_t)((v >> 24u) & 0xFFu);
}

static uint32_t lb_emit_mesh(lzd_buf *b, uint32_t base, uint32_t n_tris,
                             int32_t cx, int32_t cy, int32_t cz, int32_t radius)
{
    uint32_t off_verts, off_polys, off_mesh, ti;

    off_verts = (uint32_t)b->len;
    lb_i16(b, 0);  lb_i16(b, 0);  lb_i16(b, 0); lb_i16(b, 0);
    lb_i16(b, 32); lb_i16(b, 0);  lb_i16(b, 0); lb_i16(b, 0);
    lb_i16(b, 0);  lb_i16(b, 32); lb_i16(b, 0); lb_i16(b, 0);

    off_polys = (uint32_t)b->len;
    for (ti = 0u; ti < n_tris; ti++) {
        lb_u8(b, 0u);  /* uv_count = 0 */
        lb_u8(b, 0u);
        lb_u8(b, 7u);  /* length_words = 7 (28 bytes) */
        lb_u8(b, 0u);
        lb_u16(b, 0u); lb_u16(b, 1u); lb_u16(b, 2u); lb_u16(b, 0u);
        lb_i16(b, 0);  lb_i16(b, 0);  lb_i16(b, 4096);
        lb_u8(b, 3u);  /* kind = 3 (triangle) */
        lb_u8(b, 0u);
        lb_u32(b, 0u);
        lb_u32(b, 0x0080C0FFu);
    }

    /* Opcode 0 mesh node (0x2C bytes including bounding sphere at +0x1C..+0x2B) */
    off_mesh = (uint32_t)b->len;
    lb_u8(b, 0u); lb_u8(b, 0u); lb_u16(b, 0u);
    lb_u32(b, base + off_verts);
    lb_u32(b, 3u);
    lb_u32(b, base + off_polys);
    lb_u32(b, n_tris);
    lb_u32(b, 0u); /* +0x14 */
    lb_u32(b, 0u); /* +0x18 */
    lb_i32(b, cx); /* +0x1C sphere center */
    lb_i32(b, cy);
    lb_i32(b, cz);
    lb_i32(b, radius); /* +0x28 sphere radius */
    return off_mesh;
}

/* Build a valid binary DCPM v0x43 containing:
 *   Root op=1 group:
 *     Child 0: op=12 scale (root_shift=5 -> scale_shift=3, scale=4.0)
 *       -> op=4 translate (100, 0, 0) [world X = +400]
 *         -> op=2 LOD at center (0, 0, 0), 3 bands (far-to-near order):
 *            band 0: [16384, 32768) -> 1-tri mesh
 *            band 1: [ 8192, 16384) -> 2-tri mesh
 *            band 2: [    0,  8192) -> 3-tri mesh
 *     Child 1: op=11 Zone with 6-plane AABB (-100 < x,y,z < 100):
 *       outside (+0x08) -> 1-tri mesh (radius 50)
 *       inside  (+0x0C) -> 4-tri mesh (radius 50)
 */
static void build_synthetic_lod_zone_dpc(lzd_buf *b)
{
    const uint32_t base = 0x1000u;
    uint32_t m_far, m_mid, m_near, m_zout, m_zin;
    uint32_t b0, b1, b2, off_lod, off_tr, off_sc;
    uint32_t off_zvol, off_zone, off_grp, off_roots;
    int i;

    memset(b, 0, sizeof(*b));
    /* Header (0x18 bytes) */
    lb_put(b, "DCPM", 4u);
    lb_u32(b, 0x43u);
    lb_u32(b, 1u);
    lb_u32(b, base);
    lb_u32(b, 5u); /* root_shift = 5 */
    lb_u32(b, 0u); /* roots ptr (patched) */

    m_far  = lb_emit_mesh(b, base, 1u, 0, 0, 0, 100);
    m_mid  = lb_emit_mesh(b, base, 2u, 0, 0, 0, 100);
    m_near = lb_emit_mesh(b, base, 3u, 0, 0, 0, 100);
    m_zout = lb_emit_mesh(b, base, 1u, 0, 0, 0, 50);
    m_zin  = lb_emit_mesh(b, base, 4u, 0, 0, 0, 50);

    /* 3 LOD band records (far_dist +0x00, near_dist +0x04, child_ptr +0x08) */
    b0 = (uint32_t)b->len;
    lb_u32(b, 32768u); lb_u32(b, 16384u); lb_u32(b, base + m_far);
    b1 = (uint32_t)b->len;
    lb_u32(b, 16384u); lb_u32(b,  8192u); lb_u32(b, base + m_mid);
    b2 = (uint32_t)b->len;
    lb_u32(b,  8192u); lb_u32(b,     0u); lb_u32(b, base + m_near);

    /* op=2 LOD node */
    off_lod = (uint32_t)b->len;
    lb_u8(b, 2u); lb_u8(b, 0u); lb_u16(b, 0u);
    lb_i32(b, 0); lb_i32(b, 0); lb_i32(b, 0); /* center = (0,0,0) */
    lb_u32(b, 3u);                            /* band_count = 3 */
    lb_u32(b, base + b0);
    lb_u32(b, base + b1);
    lb_u32(b, base + b2);

    /* op=4 Translation node: +(100, 0, 0) in shift-3 space */
    off_tr = (uint32_t)b->len;
    lb_u8(b, 4u); lb_u8(b, 0u); lb_u16(b, 0u);
    lb_i32(b, 100); lb_i32(b, 0); lb_i32(b, 0);
    lb_u16(b, 0u); /* +0x10 */
    lb_u8(b, 1u);  /* +0x12 child_count = 1 */
    lb_u8(b, 0u);  /* +0x13 flags */
    lb_u32(b, base + off_lod);

    /* op=12 Scale node: child_shift = 3 (diff = 5 - 3 = 2 -> scale = 4.0) */
    off_sc = (uint32_t)b->len;
    lb_u8(b, 12u); lb_u8(b, 0u); lb_u16(b, 0u);
    lb_u16(b, 3u); /* child_shift = 3 */
    lb_u16(b, 1u); /* child_count = 1 */
    lb_u32(b, base + off_tr);

    /* Zone convex volume: 6-plane box -100 < x,y,z < 100
     * Planes: (+x + 100 > 0), (+y + 100 > 0), (+z + 100 > 0),
     *         (-x + 100 > 0), (-y + 100 > 0), (-z + 100 > 0). */
    off_zvol = (uint32_t)b->len;
    lb_u8(b, 6u); lb_u8(b, 0u); lb_u16(b, 0u);
    {
        static const int32_t m0[9] = { 4096,0,0, 0,4096,0, 0,0,4096 };
        static const int32_t m1[9] = { -4096,0,0, 0,-4096,0, 0,0,-4096 };
        for (i = 0; i < 9; i++) lb_i32(b, m0[i]);
        lb_i32(b, 100); lb_i32(b, 100); lb_i32(b, 100);
        for (i = 0; i < 9; i++) lb_i32(b, m1[i]);
        lb_i32(b, 100); lb_i32(b, 100); lb_i32(b, 100);
    }

    /* op=11 Zone node */
    off_zone = (uint32_t)b->len;
    lb_u8(b, 11u); lb_u8(b, 0u); lb_u16(b, 0u);
    lb_u8(b, 0u);  /* +0x04 flags */
    lb_u8(b, 0u);  /* +0x05 */
    lb_u8(b, 1u);  /* +0x06 volume_count = 1 */
    lb_u8(b, 0u);  /* +0x07 */
    lb_u32(b, base + m_zout); /* +0x08 outside */
    lb_u32(b, base + m_zin);  /* +0x0C inside */
    lb_u32(b, base + off_zvol);

    /* op=1 Group root */
    off_grp = (uint32_t)b->len;
    lb_u8(b, 1u); lb_u8(b, 0u); lb_u16(b, 1u);
    lb_i32(b, 0); lb_i32(b, 0); lb_i32(b, 0); /* center */
    lb_i32(b, 10000);                         /* radius */
    lb_u8(b, 2u); /* +0x14 child_count = 2 */
    lb_u8(b, 0u); /* +0x15 flags */
    lb_u16(b, 0u);
    lb_u32(b, base + off_sc);
    lb_u32(b, base + off_zone);

    off_roots = (uint32_t)b->len;
    lb_u32(b, 1u);
    lb_u32(b, base + off_grp);
    lb_patch_u32(b, 0x14u, base + off_roots);
}

/* ---------------------------------------------------------------------------
 * Test 1: Exact 0x4DDE3F..0x4DDF80 LOD Arithmetic (Divide FIRST, then << 12)
 * --------------------------------------------------------------------------- */

static void test_exact_lod_arithmetic(void)
{
    int32_t zero[3] = { 0, 0, 0 };
    ow_dpc_lod_band bands[3];

    /* Original detail-level LOD divisors (0x46D7A8 / 0x46D844 / 0x46D8D8) */
    OW_ASSERT_EQ_INT(ow_dpc_lod_divisor_for_detail(OW_DETAIL_LOW),    2248);
    OW_ASSERT_EQ_INT(ow_dpc_lod_divisor_for_detail(OW_DETAIL_MEDIUM), 2248);
    OW_ASSERT_EQ_INT(ow_dpc_lod_divisor_for_detail(OW_DETAIL_HIGH),   4095);
    OW_ASSERT_EQ_INT(ow_detail_lod_divisor(99u),                      4095);

    /* Distinguish divide-first-then-*4096 (0x4DDF42 -> 0x4DDF48) from the
     * buggy multiply-first-then-divide order fixed in 9b56af6:
     *   dist = 100^2 = 10000, div = 4095:
     *     EXACT (divide first): (10000 / 4095) * 4096 = 2 * 4096 = 8192
     *     WRONG (mul first):    (10000 * 4096) / 4095 = 10002 */
    {
        int32_t work[3] = { -100, 0, 0 };
        uint32_t q_high = ow_dpc_eval_lod_metric(work, zero, 0, 4095, 0);
        uint32_t q_low  = ow_dpc_eval_lod_metric(work, zero, 0, 2248, 0);
        OW_ASSERT_EQ_U32(q_high, 8192u);
        /* dist=10000, div=2248 -> (10000 / 2248) << 12 = 4 << 12 = 16384
         * (buggy mul-first would give 18220) */
        OW_ASSERT_EQ_U32(q_low, 16384u);
    }

    /* Exact step boundaries for High divisor 4095 (3 * 4095 = 12285):
     *   99^2 + 49^2 + 9^2  = 12283 -> floor(12283/4095) << 12 = 2 << 12 = 8192
     *   106^2 + 32^2 + 5^2 = 12285 -> floor(12285/4095) << 12 = 3 << 12 = 12288 */
    {
        int32_t below[3] = { 99, 49, 9 };
        int32_t exact[3] = { 106, 32, 5 };
        OW_ASSERT_EQ_U32(ow_dpc_eval_lod_metric(below, zero, 0, 4095, 0),  8192u);
        OW_ASSERT_EQ_U32(ow_dpc_eval_lod_metric(exact, zero, 0, 4095, 0), 12288u);
    }

    /* Exact step boundaries for Low/Medium divisor 2248 (3 * 2248 = 6744):
     *   82^2 + 3^2 + 3^2 = 6742 -> floor(6742/2248) << 12 = 2 << 12 = 8192
     *   82^2 + 4^2 + 2^2 = 6744 -> floor(6744/2248) << 12 = 3 << 12 = 12288 */
    {
        int32_t below[3] = { 82, 3, 3 };
        int32_t exact[3] = { 82, 4, 2 };
        OW_ASSERT_EQ_U32(ow_dpc_eval_lod_metric(below, zero, 0, 2248, 0),  8192u);
        OW_ASSERT_EQ_U32(ow_dpc_eval_lod_metric(exact, zero, 0, 2248, 0), 12288u);
    }

    /* Non-zero shift (root_shift=5) + negative coordinate arithmetic right shift */
    {
        int32_t work[3]   = { -4200, 0, 0 };
        int32_t center[3] = {  1000, 0, 0 }; /* sum = -3200, >> 5 = -100, dist = 10000 */
        OW_ASSERT_EQ_U32(ow_dpc_eval_lod_metric(work, center, 5, 4095, 0),  8192u);
        OW_ASSERT_EQ_U32(ow_dpc_eval_lod_metric(work, center, 5, 2248, 0), 16384u);
        /* lod_shift > 0 and < 0 (matches [0x12D6A40] in 0x4DDF4B..0x4DDF68) */
        OW_ASSERT_EQ_U32(ow_dpc_eval_lod_metric(work, center, 5, 4095,  2), 32768u);
        OW_ASSERT_EQ_U32(ow_dpc_eval_lod_metric(work, center, 5, 4095, -2),  2048u);
    }

    /* Band selection: far-to-near order, [near, far) half-open, unsigned high far_dist,
     * zero-match culling (-1), and force_first_band override ([0x12D6A50]). */
    bands[0].far_dist = 0xFFFFFFFFu; bands[0].near_dist = 16384u; bands[0].child_node = 10;
    bands[1].far_dist = 16384u;      bands[1].near_dist =  8192u; bands[1].child_node = 11;
    bands[2].far_dist =  8192u;      bands[2].near_dist =     0u; bands[2].child_node = 12;

    OW_ASSERT_EQ_INT(ow_dpc_select_lod_band(bands, 3u,      0u, 0), 2);
    OW_ASSERT_EQ_INT(ow_dpc_select_lod_band(bands, 3u,   8191u, 0), 2);
    OW_ASSERT_EQ_INT(ow_dpc_select_lod_band(bands, 3u,   8192u, 0), 1);
    OW_ASSERT_EQ_INT(ow_dpc_select_lod_band(bands, 3u,  16383u, 0), 1);
    OW_ASSERT_EQ_INT(ow_dpc_select_lod_band(bands, 3u,  16384u, 0), 0);
    OW_ASSERT_EQ_INT(ow_dpc_select_lod_band(bands, 3u, 0xFFFFFFFEu, 0), 0);
    OW_ASSERT_EQ_INT(ow_dpc_select_lod_band(bands, 3u, 0xFFFFFFFFu, 0), -1);
    OW_ASSERT_EQ_INT(ow_dpc_select_lod_band(bands, 3u,      0u, 1), 0); /* force_first_band */

    printf("  PASS exact 0x4DDE3F..0x4DDF80 LOD arithmetic & boundary transitions\n");
}

/* ---------------------------------------------------------------------------
 * Test 2: Synthetic .DPC Scene Graph (Zero Flattening + Per-Frame LOD & Zone)
 * --------------------------------------------------------------------------- */

static void test_synthetic_dpc_lod_zone_scale(void)
{
    lzd_buf dpc_buf;
    ow_dpc_scene scene;
    ow_dpc_eval_options opts;
    ow_dpc_draw_instance inst[16];
    ow_dpc_eval_stats st;
    int32_t cnt;

    build_synthetic_lod_zone_dpc(&dpc_buf);
    OW_ASSERT_EQ_INT(ow_dpc_parse(dpc_buf.data, dpc_buf.len, NULL, &scene), 0);

    /* Must NOT flatten at load time! */
    OW_ASSERT_EQ_U32(scene.untextured.icount, 0u);
    OW_ASSERT(scene.sg_node_count >= 9u);
    OW_ASSERT_EQ_U32(scene.total_lod_nodes, 1u);
    OW_ASSERT_EQ_U32(scene.total_zone_nodes, 1u);

    /* Camera at (0,0,0):
     *  - Zone: inside (-100 < 0 < 100) -> 4-tri mesh
     *  - LOD: under op=12 (5->3, work >> 2 = 0) + op=4 (+100,0,0):
     *         t0 = 100 >> 3 = 12, dist = 144 -> q = 0 -> band 2 (near, 3 tris) */
    memset(&opts, 0, sizeof(opts));
    opts.cam_pos[0] = 0; opts.cam_pos[1] = 0; opts.cam_pos[2] = 0;
    opts.detail_level = OW_DETAIL_HIGH;
    opts.use_switches = 1;
    cnt = ow_dpc_eval_frame(&scene, &opts, inst, 16u, &st);
    OW_ASSERT_EQ_INT(cnt, 2);
    OW_ASSERT_EQ_U32(st.zones_inside, 1u);
    OW_ASSERT_EQ_U32(st.zones_outside, 0u);
    OW_ASSERT_EQ_U32(st.lod_band_hits[2], 1u);
    OW_ASSERT_EQ_U32(st.tris_emitted, 7u); /* 3 (near LOD) + 4 (zone inside) */

    /* Exact Zone plane boundary: x=99 -> INSIDE (100 - 99 = +1 > 0),
     * x=100 -> OUTSIDE (100 - 100 = 0, NOT > 0!), x=-100 -> OUTSIDE. */
    opts.cam_pos[0] = 99; opts.cam_pos[1] = 99; opts.cam_pos[2] = 99;
    cnt = ow_dpc_eval_frame(&scene, &opts, inst, 16u, &st);
    OW_ASSERT_EQ_INT(cnt, 2);
    OW_ASSERT_EQ_U32(st.zones_inside, 1u);
    OW_ASSERT_EQ_U32(st.zones_outside, 0u);

    opts.cam_pos[0] = 100; opts.cam_pos[1] = 0; opts.cam_pos[2] = 0;
    cnt = ow_dpc_eval_frame(&scene, &opts, inst, 16u, &st);
    OW_ASSERT_EQ_INT(cnt, 2);
    OW_ASSERT_EQ_U32(st.zones_inside, 0u);
    OW_ASSERT_EQ_U32(st.zones_outside, 1u);
    OW_ASSERT_EQ_U32(st.tris_emitted, 4u); /* 3 (near LOD) + 1 (zone outside) */

    opts.cam_pos[0] = -100; opts.cam_pos[1] = 0; opts.cam_pos[2] = 0;
    cnt = ow_dpc_eval_frame(&scene, &opts, inst, 16u, &st);
    OW_ASSERT_EQ_INT(cnt, 2);
    OW_ASSERT_EQ_U32(st.zones_inside, 0u);
    OW_ASSERT_EQ_U32(st.zones_outside, 1u);

    /* Same camera at X = 3600 (world):
     *   work_root = (-3600, 0, 0)
     *   after op=12 (5->3, >>2): work = (-900, 0, 0)
     *   after op=4 (+100, 0, 0): work = (-800, 0, 0)
     *   in op=2 (shift=3): t0 = (-800) >> 3 = -100, dist = 10000:
     *     High (div=4095): q = (10000/4095)<<12 = 8192  -> band 1 (mid, 2 tris)
     *     Low  (div=2248): q = (10000/2248)<<12 = 16384 -> band 0 (far, 1 tri) */
    opts.cam_pos[0] = 3600; opts.cam_pos[1] = 0; opts.cam_pos[2] = 0;
    opts.detail_level = OW_DETAIL_HIGH;
    cnt = ow_dpc_eval_frame(&scene, &opts, inst, 16u, &st);
    OW_ASSERT_EQ_INT(cnt, 2);
    OW_ASSERT_EQ_INT(st.lod_divisor, 4095);
    OW_ASSERT_EQ_U32(st.lod_band_hits[1], 1u);
    OW_ASSERT_EQ_U32(st.tris_emitted, 3u); /* 2 (mid LOD) + 1 (zone outside) */

    opts.detail_level = OW_DETAIL_LOW;
    cnt = ow_dpc_eval_frame(&scene, &opts, inst, 16u, &st);
    OW_ASSERT_EQ_INT(cnt, 2);
    OW_ASSERT_EQ_INT(st.lod_divisor, 2248);
    OW_ASSERT_EQ_U32(st.lod_band_hits[0], 1u);
    OW_ASSERT_EQ_U32(st.tris_emitted, 2u); /* 1 (far LOD) + 1 (zone outside) */

    /* Very far camera at X = 12000:
     *   work_scale3 = -3000 + 100 = -2900, t0 = -363, dist = 131769
     *   High: q = (131769/4095)<<12 = 32<<12 = 131072 >= 32768 -> LOD CULLED! */
    opts.cam_pos[0] = 12000; opts.cam_pos[1] = 0; opts.cam_pos[2] = 0;
    opts.detail_level = OW_DETAIL_HIGH;
    cnt = ow_dpc_eval_frame(&scene, &opts, inst, 16u, &st);
    OW_ASSERT_EQ_INT(cnt, 1); /* only zone outside mesh remains */
    OW_ASSERT_EQ_U32(st.lod_culled, 1u);
    OW_ASSERT_EQ_U32(st.tris_emitted, 1u);

    /* View-Z far-clip sphere culling (clip_range=500 with zone mesh at origin, radius 50) */
    opts.cam_pos[0] = 12000;
    opts.cam_fwd[0] = -1.0f; opts.cam_fwd[1] = 0.0f; opts.cam_fwd[2] = 0.0f;
    opts.use_cam_fwd = 1;
    opts.clip_range = 500.0f;
    cnt = ow_dpc_eval_frame(&scene, &opts, inst, 16u, &st);
    OW_ASSERT_EQ_INT(cnt, 0);
    OW_ASSERT_EQ_U32(st.meshes_sphere_culled, 1u);

    /* Verify billboard (kind 0, 0x4D6E10) and Z-vertical sprite (kind 1, 0x4D6F40) expansion */
    {
        static const float id9[9] = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f };
        const float zero3[3] = { 0.0f, 0.0f, 0.0f };
        const float eye[3]   = { 0.0f, -1000.0f, 0.0f };
        const float fwd[3]   = { 0.0f, 1.0f, 0.0f };
        ow_dpc_sprite sp;
        ow_gpu_vertex qv[4];

        memset(&sp, 0, sizeof(sp));
        sp.tex_slot    = -1;
        sp.is_vertical = 1u;
        sp.rgba[0] = sp.rgba[1] = sp.rgba[2] = sp.rgba[3] = 255u;
        sp.center[0] = 0.0f; sp.center[1] = 0.0f; sp.center[2] = 500.0f;
        sp.half_w = 80.0f; sp.half_h = 400.0f;
        OW_ASSERT_EQ_INT(ow_dpc_transform_sprite(&sp, id9, zero3, 1.0f, eye, fwd, NULL, 1, qv), 1);
        /* Top corners at Z = +900, bottom corners at Z = +100, X = +/-80 */
        OW_ASSERT(fabsf(qv[0].z - 900.0f) < 0.1f && fabsf(qv[2].z - 100.0f) < 0.1f);
        OW_ASSERT(fabsf(qv[0].x - (-80.0f)) < 0.1f && fabsf(qv[1].x - 80.0f) < 0.1f);
        OW_ASSERT(fabsf(qv[0].view_dist - 1000.0f) < 1.0f);

        sp.is_vertical = 0u;
        OW_ASSERT_EQ_INT(ow_dpc_transform_sprite(&sp, id9, zero3, 1.0f, eye, fwd, NULL, 1, qv), 1);
        OW_ASSERT(fabsf(qv[0].z - 900.0f) < 0.1f && fabsf(qv[2].z - 100.0f) < 0.1f);
        OW_ASSERT(fabsf(qv[0].x - (-80.0f)) < 0.1f && fabsf(qv[1].x - 80.0f) < 0.1f);
    }

    ow_dpc_free(&scene);
    lb_free(&dpc_buf);

    /* Valid-header cyclic DCPM must be cleanly rejected without crash or leak */
    {
        lzd_buf cyc;
        const uint32_t base = 0x1000u;
        uint32_t off_grp, off_roots;
        memset(&cyc, 0, sizeof(cyc));
        lb_put(&cyc, "DCPM", 4u);
        lb_u32(&cyc, 0x43u);
        lb_u32(&cyc, 1u);
        lb_u32(&cyc, base);
        lb_u32(&cyc, 5u);
        lb_u32(&cyc, 0u);
        off_grp = (uint32_t)cyc.len;
        lb_u8(&cyc, 1u); lb_u8(&cyc, 0u); lb_u16(&cyc, 0u);
        lb_i32(&cyc, 0); lb_i32(&cyc, 0); lb_i32(&cyc, 0); lb_i32(&cyc, 100);
        lb_u8(&cyc, 1u); lb_u8(&cyc, 0u); lb_u16(&cyc, 0u);
        lb_u32(&cyc, base + off_grp); /* self-cycle */
        off_roots = (uint32_t)cyc.len;
        lb_u32(&cyc, 1u);
        lb_u32(&cyc, base + off_grp);
        lb_patch_u32(&cyc, 0x14u, base + off_roots);
        OW_ASSERT(ow_dpc_parse(cyc.data, cyc.len, NULL, &scene) != 0);
        lb_free(&cyc);
    }

    printf("  PASS synthetic .DPC scene-graph preservation, LOD/Zone switching & cycle guard\n");
}

/* ---------------------------------------------------------------------------
 * Test 3: Detail-Level Fog & Clip Scaling (0x46D7A8 / 0x46D844 / 0x46D8D8)
 * --------------------------------------------------------------------------- */

static void test_detail_fog_clip_scaling(void)
{
    const uint8_t fog_rgb[3] = { 120u, 140u, 160u };
    const uint8_t bg_rgb[3]  = {  20u,  30u,  40u };
    const float   fp[3]      = { 0.5f, 1.0f, 1.5f }; /* 1.5 clamps to 1.0 */
    ow_p3_atmosphere a_low, a_low2, a_med, a_high, a_off;
    int32_t parsed = -1;

    /* 0x46D820 and 0x46D8B6, checked by test_gog_detail_ranges against GOG 1.0 */
    OW_ASSERT_EQ_INT(ow_detail_truncate(500.5f), 500);
    OW_ASSERT_EQ_INT(ow_detail_truncate(501.5f), 501);
    OW_ASSERT_EQ_INT(ow_detail_truncate(750.75f), 750);
    OW_ASSERT_EQ_INT(ow_detail_truncate(-2.25f), -2);

    /* .MIS file units: fog_range=800, clip_range=1001, root_shift=5 (* 32) */
    ow_atmosphere_build_mis(&a_low,  1u, 1u, OW_DETAIL_LOW,    fog_rgb, bg_rgb, 800u, 1001u, fp, 5u);
    ow_atmosphere_build_mis(&a_low2, 1u, 1u, OW_DETAIL_LOW,    fog_rgb, bg_rgb, 800u, 1003u, fp, 5u);
    ow_atmosphere_build_mis(&a_med,  1u, 1u, OW_DETAIL_MEDIUM, fog_rgb, bg_rgb, 800u, 1001u, fp, 5u);
    ow_atmosphere_build_mis(&a_high, 1u, 1u, OW_DETAIL_HIGH,   fog_rgb, bg_rgb, 800u, 1001u, fp, 5u);

    /* Low: fog = 400*32 = 12800, clip = trunc(500.5)*32 = 500*32 = 16000 */
    OW_ASSERT(fabsf(a_low.fog_range  - 12800.0f) < 0.01f);
    OW_ASSERT(fabsf(a_low.clip_range - 16000.0f) < 0.01f);
    /* Low with 1003: clip = trunc(501.5)*32 = 501*32 = 16032 */
    OW_ASSERT(fabsf(a_low2.clip_range - 16032.0f) < 0.01f);
    /* Medium: fog = 600*32 = 19200, clip = trunc(750.75)*32 = 750*32 = 24000 */
    OW_ASSERT(fabsf(a_med.fog_range  - 19200.0f) < 0.01f);
    OW_ASSERT(fabsf(a_med.clip_range - 24000.0f) < 0.01f);
    /* High: fog = 800*32 = 25600, clip = 1001*32 = 32032 */
    OW_ASSERT(fabsf(a_high.fog_range  - 25600.0f) < 0.01f);
    OW_ASSERT(fabsf(a_high.clip_range - 32032.0f) < 0.01f);

    /* Software per-channel factors 2/p and D3D scalar mean (f0+f1+f2)/6:
     * p = (0.5, 1.0, 1.0) -> sw = (4.0, 2.0, 2.0) -> mean = 8/6 = 4/3
     * d3d_fog_end = fog_range / (4/3) = 0.75 * fog_range */
    OW_ASSERT(fabsf(a_high.sw_fog_factor[0] - 4.0f) < 0.001f);
    OW_ASSERT(fabsf(a_high.sw_fog_factor[1] - 2.0f) < 0.001f);
    OW_ASSERT(fabsf(a_high.sw_fog_factor[2] - 2.0f) < 0.001f);
    OW_ASSERT(fabsf(a_high.d3d_fog_end - 19200.0f) < 0.1f);
    OW_ASSERT(fabsf(a_med.d3d_fog_end  - 14400.0f) < 0.1f);
    OW_ASSERT(fabsf(a_low.d3d_fog_end  -  9600.0f) < 0.1f);

    /* Fog AND gate: mis_fog_on & user_fog_enabled (0x46D6A5) */
    OW_ASSERT_EQ_U32(a_high.fog_enabled, 1u);
    ow_atmosphere_build_mis(&a_off, 1u, 0u, OW_DETAIL_HIGH, fog_rgb, bg_rgb, 800u, 1001u, fp, 5u);
    OW_ASSERT_EQ_U32(a_off.fog_enabled, 0u);
    ow_atmosphere_build_mis(&a_off, 0u, 1u, OW_DETAIL_HIGH, fog_rgb, bg_rgb, 800u, 1001u, fp, 5u);
    OW_ASSERT_EQ_U32(a_off.fog_enabled, 0u);

    /* CLI string parsers for detail level and visual mode aliases */
    OW_ASSERT_EQ_INT(ow_parse_detail_level_str("0", &parsed), 0);      OW_ASSERT_EQ_INT(parsed, OW_DETAIL_LOW);
    OW_ASSERT_EQ_INT(ow_parse_detail_level_str("low", &parsed), 0);    OW_ASSERT_EQ_INT(parsed, OW_DETAIL_LOW);
    OW_ASSERT_EQ_INT(ow_parse_detail_level_str("1", &parsed), 0);      OW_ASSERT_EQ_INT(parsed, OW_DETAIL_MEDIUM);
    OW_ASSERT_EQ_INT(ow_parse_detail_level_str("medium", &parsed), 0); OW_ASSERT_EQ_INT(parsed, OW_DETAIL_MEDIUM);
    OW_ASSERT_EQ_INT(ow_parse_detail_level_str("2", &parsed), 0);      OW_ASSERT_EQ_INT(parsed, OW_DETAIL_HIGH);
    OW_ASSERT_EQ_INT(ow_parse_detail_level_str("high", &parsed), 0);   OW_ASSERT_EQ_INT(parsed, OW_DETAIL_HIGH);
    OW_ASSERT(ow_parse_detail_level_str("ultra", &parsed) != 0);

    OW_ASSERT_EQ_INT(ow_parse_visual_mode_str("classic", &parsed), 0);
    OW_ASSERT_EQ_INT(parsed, OW_VMODE_CLASSIC_SW);
    OW_ASSERT_EQ_INT(ow_parse_visual_mode_str("classic_filtered", &parsed), 0);
    OW_ASSERT_EQ_INT(parsed, OW_VMODE_CLASSIC_D3D);
    OW_ASSERT_EQ_INT(ow_parse_visual_mode_str("enhanced", &parsed), 0);
    OW_ASSERT_EQ_INT(parsed, OW_VMODE_ENHANCED);

    printf("  PASS detail-level fog/clip scaling (Low/Medium/High + truncation + CLI aliases)\n");
}

/* ---------------------------------------------------------------------------
 * Test 4: Real GOG Missions — Per-Frame LOD & Zone Boundary Switching
 * --------------------------------------------------------------------------- */

static void test_real_gog_lod_and_zones(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    ow_vfs *vfs = NULL;

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("  SKIP real GOG LOD/zone checks (OW_TEST_GAME_DIR unset)\n");
        return;
    }

    OW_ASSERT_EQ_INT(ow_vfs_mount(&vfs, game_dir, NULL), OW_VFS_OK);

    /* 4a. mik01.dpc: 92 LOD nodes, zero load-time flattening, Low vs High LOD shift */
    {
        ow_dpc_scene dpc;
        ow_dpc_eval_options opts;
        ow_dpc_eval_stats st_high, st_low;
        int32_t n_high, n_low;
        ow_ray_hit rh;
        const float ro[3] = { 43200.0f, 12800.0f, 8000.0f };
        const float rd[3] = { 0.0f, 0.0f, -1.0f };

        OW_ASSERT_EQ_INT(ow_dpc_load_vfs(vfs, "structs/mik01.dpc", NULL, &dpc), 0);
        OW_ASSERT_EQ_U32(dpc.untextured.icount, 0u);
        OW_ASSERT_EQ_U32(dpc.total_lod_nodes, 92u);
        OW_ASSERT(dpc.sg_node_count > 500u);

        memset(&opts, 0, sizeof(opts));
        opts.cam_pos[0] = 43200; opts.cam_pos[1] = 12800; opts.cam_pos[2] = 4000;
        opts.use_switches = 1;
        opts.detail_level = OW_DETAIL_HIGH;
        n_high = ow_dpc_eval_frame(&dpc, &opts, NULL, 0u, &st_high);

        opts.detail_level = OW_DETAIL_LOW;
        n_low = ow_dpc_eval_frame(&dpc, &opts, NULL, 0u, &st_low);

        OW_ASSERT_EQ_INT(st_high.lod_divisor, 4095);
        OW_ASSERT_EQ_INT(st_low.lod_divisor,  2248);
        OW_ASSERT(n_high > n_low);
        OW_ASSERT(st_low.lod_culled > st_high.lod_culled);

        /* Verify raycaster still hits terrain/world with preserved scene graph */
        rh = ow_raycast_world(&dpc, NULL, ro[0], ro[1], ro[2], rd[0], rd[1], rd[2], 20000.0f);
        OW_ASSERT_EQ_INT(rh.hit, 1);
        OW_ASSERT(rh.dist > 100.0f && rh.dist < 10000.0f);

        printf("  PASS GOG mik01.dpc: 92 LODs | High=%d meshes (culled=%u) vs Low=%d meshes (culled=%u)\n",
               n_high, st_high.lod_culled, n_low, st_low.lod_culled);
        ow_dpc_free(&dpc);
    }

    /* 4b. anub01.dpc: 33 zones, 89 LODs — verify exact 55 world meshes when all zones outside
     *     and dynamic transition into interior zones. docs/data-files.md counts 58 for the
     *     OBJ export; 3 of those are the HUD sprite tables in special groups 6000, 6010 and
     *     6020, which the scene graph reads into hud_art (#18) and does not draw. */
    {
        ow_dpc_scene dpc;
        ow_dpc_eval_options opts;
        ow_dpc_eval_stats st_far, st_in, st_step;
        int32_t n_far, n_in;
        int32_t step_x;
        int saw_transition = 0;
        uint32_t prev_in = 0u;

        OW_ASSERT_EQ_INT(ow_dpc_load_vfs(vfs, "structs/anub01.dpc", NULL, &dpc), 0);
        OW_ASSERT_EQ_U32(dpc.untextured.icount, 0u);
        OW_ASSERT_EQ_U32(dpc.total_zone_nodes, 33u);
        OW_ASSERT_EQ_U32(dpc.total_lod_nodes, 89u);
        {
            uint32_t mi, total_sprites = 0u;
            for (mi = 0u; mi < dpc.sg_mesh_count; mi++) {
                total_sprites += dpc.sg_meshes[mi].sprite_count;
            }
            /* anub01.dpc LOD bands 1..2 use kind-0/1 sprites (e.g. distant pillar shafts) */
            OW_ASSERT(total_sprites >= 30u);
        }

        /* Far outside all zone volumes -> exact 55 world meshes (58 less the 3 HUD tables) */
        memset(&opts, 0, sizeof(opts));
        opts.cam_pos[0] = 200000; opts.cam_pos[1] = 200000; opts.cam_pos[2] = 50000;
        opts.detail_level = OW_DETAIL_HIGH;
        opts.use_switches = 1;
        n_far = ow_dpc_eval_frame(&dpc, &opts, NULL, 0u, &st_far);
        OW_ASSERT_EQ_U32(st_far.zones_inside, 0u);
        OW_ASSERT(st_far.zones_outside > 0u);
        OW_ASSERT_EQ_INT(n_far, 55);
        OW_ASSERT_EQ_INT(dpc.hud_art.has_panels, 1);

        /* Inside origin interior -> enters zones and draws inside child subtrees */
        opts.cam_pos[0] = 0; opts.cam_pos[1] = 0; opts.cam_pos[2] = 0;
        n_in = ow_dpc_eval_frame(&dpc, &opts, NULL, 0u, &st_in);
        OW_ASSERT(st_in.zones_inside > 0u);
        OW_ASSERT(n_in > n_far);

        /* Walk camera smoothly along +X from 0 to 120000 and verify live zone crossing */
        prev_in = st_in.zones_inside;
        for (step_x = 4000; step_x <= 120000; step_x += 4000) {
            opts.cam_pos[0] = step_x;
            (void)ow_dpc_eval_frame(&dpc, &opts, NULL, 0u, &st_step);
            if (st_step.zones_inside != prev_in) {
                saw_transition = 1;
                break;
            }
        }
        OW_ASSERT(saw_transition == 1);

        printf("  PASS GOG anub01.dpc: 33 zones | outside=%d meshes (in=%u,out=%u) vs interior=%d meshes (in=%u,out=%u)\n",
               n_far, st_far.zones_inside, st_far.zones_outside,
               n_in, st_in.zones_inside, st_in.zones_outside);
        ow_dpc_free(&dpc);
    }

    /* 4c. rag01.dpc: 8 zones, 53 LODs */
    {
        ow_dpc_scene dpc;
        ow_dpc_eval_options opts;
        ow_dpc_eval_stats st_high, st_low;
        int32_t n_high, n_low;

        OW_ASSERT_EQ_INT(ow_dpc_load_vfs(vfs, "structs/rag01.dpc", NULL, &dpc), 0);
        OW_ASSERT_EQ_U32(dpc.total_zone_nodes, 8u);
        OW_ASSERT_EQ_U32(dpc.total_lod_nodes, 53u);

        memset(&opts, 0, sizeof(opts));
        opts.cam_pos[0] = 0; opts.cam_pos[1] = 0; opts.cam_pos[2] = 6400;
        opts.use_switches = 1;
        opts.detail_level = OW_DETAIL_HIGH;
        n_high = ow_dpc_eval_frame(&dpc, &opts, NULL, 0u, &st_high);
        opts.detail_level = OW_DETAIL_LOW;
        n_low = ow_dpc_eval_frame(&dpc, &opts, NULL, 0u, &st_low);
        OW_ASSERT(n_high >= n_low);
        OW_ASSERT(st_high.lod_nodes_evaluated > 0u);
        OW_ASSERT(st_high.zones_evaluated > 0u);

        printf("  PASS GOG rag01.dpc: 8 zones, 53 LODs | High=%d vs Low=%d meshes (zones_eval=%u)\n",
               n_high, n_low, st_high.zones_evaluated);
        ow_dpc_free(&dpc);
    }

    ow_vfs_unmount(vfs);
}

/* ---------------------------------------------------------------------------
 * Test 5: Real GOG Offscreen GL3 Rendering — Detail Levels & Zone Switching
 * --------------------------------------------------------------------------- */

static void test_real_gog_offscreen_detail_and_zones(void)
{
#if !defined(OW_STANDALONE_HAVE_RENDERER) || !OW_STANDALONE_HAVE_RENDERER
    printf("  SKIP offscreen GL3 detail/zone captures (no renderer compiled)\n");
#else
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    const char *cap_dir  = getenv("OW_CAPTURE_DIR");
    ow_game_config cfg;
    ow_game *game = NULL;
    ow_capture_receipt r_low, r_med, r_high, r_d3d, r_enh;
    ow_dpc_eval_stats s_low, s_med, s_high, s_out, s_in;
    ow_p3_atmosphere a_low, a_med, a_high;
    float zfar_low = 0.0f, zfar_med = 0.0f, zfar_high = 0.0f, zfar_enh = 0.0f;
    char png_path[512];

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("  SKIP offscreen GL3 detail/zone captures (OW_TEST_GAME_DIR unset)\n");
        return;
    }
    if (cap_dir == NULL || cap_dir[0] == '\0') {
        cap_dir = ".";
    }
    (void)ow_lzd_mkdir(cap_dir);

    ow_game_config_defaults(&cfg);
    cfg.game_dir      = game_dir;
    cfg.renderer_name = "gl3";
    cfg.enable_audio  = 0;
    cfg.enable_input  = 0;
    cfg.net_backend   = "none";
    cfg.visual_mode   = OW_VMODE_CLASSIC_SW;
    cfg.detail_level  = OW_DETAIL_HIGH;
    cfg.headless      = 1;
    cfg.offscreen     = 1;
    cfg.hide_hud      = 1;

    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
    OW_ASSERT(game != NULL);
    OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Mik01", NULL, 1u), 0);

    /* Fixed Mik01 overlook camera with wide horizon so LOD + fog/clip differences show clearly */
    {
        const float eye[3]    = { 43200.0f, 12800.0f, 4300.0f };
        const float target[3] = { 43200.0f, 32800.0f, 3600.0f };
        const float up[3]     = { 0.0f, 0.0f, 1.0f };
        ow_game_set_camera_override(game, eye, target, up);
    }

    /* Classic SW across Low (0), Medium (1), High (2) */
    OW_ASSERT_EQ_INT(ow_game_set_detail_level(game, OW_DETAIL_LOW), 0);
    snprintf(png_path, sizeof(png_path), "%s/item6_mik01_sw_low.png", cap_dir);
    OW_ASSERT_EQ_INT(ow_game_capture_frame(game, png_path, OW_VMODE_CLASSIC_SW, 640, 480, &r_low), 0);
    OW_ASSERT_EQ_INT(ow_game_get_last_render_stats(game, &s_low, &a_low, &zfar_low), 1);

    OW_ASSERT_EQ_INT(ow_game_set_detail_level(game, OW_DETAIL_MEDIUM), 0);
    snprintf(png_path, sizeof(png_path), "%s/item6_mik01_sw_med.png", cap_dir);
    OW_ASSERT_EQ_INT(ow_game_capture_frame(game, png_path, OW_VMODE_CLASSIC_SW, 640, 480, &r_med), 0);
    OW_ASSERT_EQ_INT(ow_game_get_last_render_stats(game, &s_med, &a_med, &zfar_med), 1);

    OW_ASSERT_EQ_INT(ow_game_set_detail_level(game, OW_DETAIL_HIGH), 0);
    snprintf(png_path, sizeof(png_path), "%s/item6_mik01_sw_high.png", cap_dir);
    OW_ASSERT_EQ_INT(ow_game_capture_frame(game, png_path, OW_VMODE_CLASSIC_SW, 640, 480, &r_high), 0);
    OW_ASSERT_EQ_INT(ow_game_get_last_render_stats(game, &s_high, &a_high, &zfar_high), 1);

    /* Verify exact detail-level divisors, fog/clip scaling, and visible rendering change */
    OW_ASSERT_EQ_INT(s_low.lod_divisor,  2248);
    OW_ASSERT_EQ_INT(s_med.lod_divisor,  2248);
    OW_ASSERT_EQ_INT(s_high.lod_divisor, 4095);
    OW_ASSERT(a_low.fog_range  < a_med.fog_range  && a_med.fog_range  < a_high.fog_range);
    OW_ASSERT(a_low.clip_range < a_med.clip_range && a_med.clip_range < a_high.clip_range);
    OW_ASSERT(fabsf(zfar_low  - a_low.clip_range)  < 1.0f);
    OW_ASSERT(fabsf(zfar_med  - a_med.clip_range)  < 1.0f);
    OW_ASSERT(fabsf(zfar_high - a_high.clip_range) < 1.0f);
    OW_ASSERT(s_high.meshes_emitted > s_low.meshes_emitted);
    OW_ASSERT(strcmp(r_low.sha256_hex, r_high.sha256_hex) != 0);
    OW_ASSERT(r_high.non_black_pct > 25.0f);

    /* Classic D3D (classic_filtered) & Enhanced modes */
    snprintf(png_path, sizeof(png_path), "%s/item6_mik01_d3d_high.png", cap_dir);
    OW_ASSERT_EQ_INT(ow_game_capture_frame(game, png_path, OW_VMODE_CLASSIC_D3D, 640, 480, &r_d3d), 0);
    OW_ASSERT(r_d3d.non_black_pct > 25.0f);

    snprintf(png_path, sizeof(png_path), "%s/item6_mik01_enh_high.png", cap_dir);
    OW_ASSERT_EQ_INT(ow_game_capture_frame(game, png_path, OW_VMODE_ENHANCED, 800, 600, &r_enh), 0);
    OW_ASSERT_EQ_INT(ow_game_get_last_render_stats(game, NULL, NULL, &zfar_enh), 1);
    OW_ASSERT(zfar_enh >= zfar_high);
    OW_ASSERT(r_enh.non_black_pct > 50.0f);

    /* Load Anub01 and verify dynamic zone inside vs outside rendering in GL3 */
    OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Anub01", NULL, 1u), 0);
    OW_ASSERT_EQ_INT(ow_game_set_detail_level(game, OW_DETAIL_HIGH), 0);

    {
        const float eye_out[3] = { 180000.0f, 180000.0f, 40000.0f };
        const float tgt_out[3] = {      0.0f,      0.0f,     0.0f };
        const float up[3]      = { 0.0f, 0.0f, 1.0f };
        ow_capture_receipt ro_cap, ri_cap;
        const float eye_in[3]  = {      0.0f,      0.0f,   200.0f };
        const float tgt_in[3]  = {   4000.0f,   2000.0f,   200.0f };

        ow_game_set_camera_override(game, eye_out, tgt_out, up);
        snprintf(png_path, sizeof(png_path), "%s/item6_anub01_outside.png", cap_dir);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, png_path, OW_VMODE_CLASSIC_SW, 640, 480, &ro_cap), 0);
        OW_ASSERT_EQ_INT(ow_game_get_last_render_stats(game, &s_out, NULL, NULL), 1);

        ow_game_set_camera_override(game, eye_in, tgt_in, up);
        snprintf(png_path, sizeof(png_path), "%s/item6_anub01_inside.png", cap_dir);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, png_path, OW_VMODE_CLASSIC_SW, 640, 480, &ri_cap), 0);
        OW_ASSERT_EQ_INT(ow_game_get_last_render_stats(game, &s_in, NULL, NULL), 1);

        OW_ASSERT_EQ_U32(s_out.zones_inside, 0u);
        OW_ASSERT(s_out.zones_outside > 0u);
        OW_ASSERT(s_in.zones_inside > 0u);
        OW_ASSERT(strcmp(ro_cap.sha256_hex, ri_cap.sha256_hex) != 0);
    }

    ow_game_destroy(game);
    printf("  PASS GOG offscreen GL3: Mik01 Low/Med/High (meshes=%u/%u/%u, zfar=%.0f/%.0f/%.0f) + Anub01 zone switch\n",
           s_low.meshes_emitted, s_med.meshes_emitted, s_high.meshes_emitted,
           zfar_low, zfar_med, zfar_high);
#endif
}

int main(void)
{
    printf("=== OpenOutwars Phase 4: Per-Frame LOD, Zone Selection & Detail Scaling ===\n");
    OW_RUN_TEST(test_exact_lod_arithmetic);
    OW_RUN_TEST(test_synthetic_dpc_lod_zone_scale);
    OW_RUN_TEST(test_detail_fog_clip_scaling);
    OW_RUN_TEST(test_real_gog_lod_and_zones);
    OW_RUN_TEST(test_real_gog_offscreen_detail_and_zones);
    OW_TEST_FINISH("phase4_lod_zones_detail");
}

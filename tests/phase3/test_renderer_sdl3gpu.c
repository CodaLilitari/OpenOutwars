#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

/* SDL3 GPU API Backend Unit + Real Mik01 GL3-vs-SDL3GPU Parity Test Suite. */

#include "ow_test.h"
#include "ow_mik01_loader.h"
#include "renderer/ow_renderer.h"
#include "renderer/ow_sha256.h"
#include "renderer/ow_tex_cache.h"
#include "renderer/sdl3gpu/ow_sdl3gpu_backend.h"
#include "vfs/ow_vfs.h"

#include <math.h>
#include <stdlib.h>

#if defined(_WIN32)
#include <direct.h>
#define ow_test_mkdir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define ow_test_mkdir(p) mkdir((p), 0700)
#endif

static void make_quad_screen(ow_gpu_vertex v[4], uint32_t idx[6],
                             float x0, float y0, float x1, float y1,
                             float u0, float v0, float u1, float v1,
                             uint8_t r, uint8_t g, uint8_t b, uint8_t a,
                             float view_dist)
{
    uint32_t i;
    memset(v, 0, 4u * sizeof(ow_gpu_vertex));
    v[0].x = x0; v[0].y = y0; v[0].u = u0; v[0].v = v0;
    v[1].x = x1; v[1].y = y0; v[1].u = u1; v[1].v = v0;
    v[2].x = x1; v[2].y = y1; v[2].u = u1; v[2].v = v1;
    v[3].x = x0; v[3].y = y1; v[3].u = u0; v[3].v = v1;
    for (i = 0; i < 4u; i++) {
        v[i].z = 0.5f;
        v[i].w = 1.0f;
        v[i].rgba[0] = r; v[i].rgba[1] = g; v[i].rgba[2] = b; v[i].rgba[3] = a;
        v[i].view_dist = view_dist;
    }
    idx[0] = 0u; idx[1] = 1u; idx[2] = 2u;
    idx[3] = 0u; idx[4] = 2u; idx[5] = 3u;
}

static void pixel_at(const uint8_t *rgba, int32_t w, int32_t x, int32_t y, uint8_t out[4])
{
    memcpy(out, rgba + ((size_t)y * (size_t)w + (size_t)x) * 4u, 4u);
}

typedef struct parity_metrics {
    double mae;
    double psnr_db;
    int    max_diff;
    size_t exact_matches;
} parity_metrics;

static parity_metrics compute_rgb_parity(const uint8_t *a, const uint8_t *b, size_t num_pixels)
{
    parity_metrics m;
    double sum_abs = 0.0;
    double sum_sq  = 0.0;
    double mse;
    size_t i;

    memset(&m, 0, sizeof(m));
    for (i = 0; i < num_pixels; i++) {
        int dr = abs((int)a[i * 4u + 0u] - (int)b[i * 4u + 0u]);
        int dg = abs((int)a[i * 4u + 1u] - (int)b[i * 4u + 1u]);
        int db = abs((int)a[i * 4u + 2u] - (int)b[i * 4u + 2u]);
        int mx = dr;
        if (dg > mx) mx = dg;
        if (db > mx) mx = db;
        if (mx > m.max_diff) m.max_diff = mx;
        if (mx == 0) m.exact_matches++;
        sum_abs += (double)(dr + dg + db);
        sum_sq  += (double)(dr * dr + dg * dg + db * db);
    }
    m.mae = sum_abs / (double)(num_pixels * 3u);
    mse   = sum_sq  / (double)(num_pixels * 3u);
    m.psnr_db = (mse <= 1e-12) ? 99.99 : (10.0 * log10((255.0 * 255.0) / mse));
    return m;
}

static void test_sdl3gpu_availability_and_driver(void)
{
    ow_renderer_config rcfg;
    ow_renderer *ren = NULL;
    const char *drv;

    OW_ASSERT_EQ_INT(ow_renderer_sdl3gpu_is_available(), 1);

    memset(&rcfg, 0, sizeof(rcfg));
    ow_visual_preset_classic_sw(&rcfg.visual);
    rcfg.visual.width = 64; rcfg.visual.height = 64;
    rcfg.offscreen = 1;
    OW_ASSERT_EQ_INT(ow_renderer_create_sdl3gpu(&rcfg, &ren), 0);
    OW_ASSERT(ren != NULL);
    OW_ASSERT_STREQ(ren->vtbl->backend_name, "sdl3gpu");

    drv = ow_renderer_sdl3gpu_driver_name(ren);
    OW_ASSERT(drv != NULL && drv[0] != '\0');
    printf("SDL3 GPU driver: %s\n", drv);

    ow_renderer_destroy(ren);
}

static void test_sdl3gpu_fog_sw_vs_d3d(void)
{
    ow_renderer_config rcfg;
    ow_renderer *ren = NULL;
    ow_visual_switches sw_mode, d3d_mode;
    ow_p3_atmosphere atmo;
    const uint8_t fog_rgb[3] = { 0u, 0u, 0u };
    const uint8_t bg_rgb[3]  = { 10u, 10u, 10u };
    const float   fog_pwr[3] = { 1.0f, 0.5f, 0.25f };
    ow_gpu_vertex v[4];
    uint32_t idx[6];
    ow_draw_state st;
    uint8_t *buf;
    uint8_t p_sw[4], p_d3d[4];

    ow_visual_preset_classic_sw(&sw_mode);
    sw_mode.width = 64; sw_mode.height = 64; sw_mode.dither_16bit = 0;
    ow_visual_preset_classic_d3d(&d3d_mode);
    d3d_mode.width = 64; d3d_mode.height = 64;

    memset(&rcfg, 0, sizeof(rcfg));
    rcfg.visual = sw_mode;
    rcfg.offscreen = 1;
    OW_ASSERT_EQ_INT(ow_renderer_create_sdl3gpu(&rcfg, &ren), 0);

    ow_atmosphere_build(&atmo, 1u, 2u, fog_rgb, bg_rgb, 1000.0f, 1000.0f, fog_pwr);
    ow_renderer_set_atmosphere(ren, &atmo);

    make_quad_screen(v, idx, 0.0f, 0.0f, 64.0f, 64.0f, 0.0f, 0.0f, 1.0f, 1.0f,
                     255u, 255u, 255u, 255u, 400.0f);
    memset(&st, 0, sizeof(st));
    st.texture_slot = -1;
    st.blend_mode = OW_BLEND_OPAQUE;
    st.fog_enabled = 1u;
    st.is_screen_space = 1u;
    st.primitive = OW_PRIM_TRIANGLES;

    buf = (uint8_t *)malloc(64u * 64u * 4u);
    OW_ASSERT(buf != NULL);

    /* Classic: Software (per-channel RGB fog: R~153, G~51, B=0). */
    ow_renderer_begin_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_draw_primitives(ren, v, 4u, idx, 6u, &st), 0);
    ow_renderer_end_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren, buf, 64, 64), 0);
    pixel_at(buf, 64, 32, 32, p_sw);

    OW_ASSERT(p_sw[0] > 120u && p_sw[0] < 185u);
    OW_ASSERT(p_sw[1] > 30u && p_sw[1] < 75u);
    OW_ASSERT(p_sw[2] < 10u);
    OW_ASSERT((int)p_sw[0] > (int)p_sw[1] + 60);
    OW_ASSERT((int)p_sw[1] > (int)p_sw[2] + 25);

    /* Classic: Direct3D (scalar mean fog: all 3 channels identical ~17). */
    OW_ASSERT_EQ_INT(ow_renderer_set_visual_mode(ren, &d3d_mode), 0);
    ow_renderer_begin_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_draw_primitives(ren, v, 4u, idx, 6u, &st), 0);
    ow_renderer_end_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren, buf, 64, 64), 0);
    pixel_at(buf, 64, 32, 32, p_d3d);

    OW_ASSERT(abs((int)p_d3d[0] - (int)p_d3d[1]) <= 2);
    OW_ASSERT(abs((int)p_d3d[1] - (int)p_d3d[2]) <= 2);
    OW_ASSERT(p_d3d[0] < 40u);

    free(buf);
    ow_renderer_destroy(ren);
}

static void test_sdl3gpu_filter_flag80_nearest_vs_linear(void)
{
    ow_renderer_config rcfg;
    ow_renderer *ren = NULL;
    ow_visual_switches d3d_mode, sw_mode;
    const uint8_t checker[16] = {
          0u,   0u,   0u, 255u,  255u, 255u, 255u, 255u,
        255u, 255u, 255u, 255u,    0u,   0u,   0u, 255u
    };
    ow_gpu_vertex v[4];
    uint32_t idx[6];
    ow_draw_state st;
    uint8_t *buf;
    uint8_t p_filtered[4], p_flag80[4], p_sw[4];

    ow_visual_preset_classic_d3d(&d3d_mode);
    d3d_mode.width = 64; d3d_mode.height = 64;
    d3d_mode.half_texel_uv = 0;

    memset(&rcfg, 0, sizeof(rcfg));
    rcfg.visual = d3d_mode;
    rcfg.offscreen = 1;
    OW_ASSERT_EQ_INT(ow_renderer_create_sdl3gpu(&rcfg, &ren), 0);

    OW_ASSERT_EQ_INT(ow_renderer_upload_texture_rgba(ren, 0u, checker, 2u, 2u, 0u, 0u), 0);
    OW_ASSERT_EQ_INT(ow_renderer_upload_texture_rgba(ren, 1u, checker, 2u, 2u, 0u, 1u), 0);

    make_quad_screen(v, idx, 0.0f, 0.0f, 64.0f, 64.0f, 0.5f, 0.5f, 0.5f, 0.5f,
                     255u, 255u, 255u, 255u, 0.0f);
    memset(&st, 0, sizeof(st));
    st.blend_mode = OW_BLEND_OPAQUE;
    st.is_screen_space = 1u;
    st.primitive = OW_PRIM_TRIANGLES;

    buf = (uint8_t *)malloc(64u * 64u * 4u);
    OW_ASSERT(buf != NULL);

    /* Slot 0 (flag_80=0) in Classic D3D -> bilinear blend (~127). */
    st.texture_slot = 0;
    ow_renderer_begin_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_draw_primitives(ren, v, 4u, idx, 6u, &st), 0);
    ow_renderer_end_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren, buf, 64, 64), 0);
    pixel_at(buf, 64, 32, 32, p_filtered);
    OW_ASSERT(p_filtered[0] > 95u && p_filtered[0] < 160u);

    /* Slot 1 (flag_80=1) in Classic D3D -> forced nearest (0 or 255). */
    st.texture_slot = 1;
    ow_renderer_begin_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_draw_primitives(ren, v, 4u, idx, 6u, &st), 0);
    ow_renderer_end_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren, buf, 64, 64), 0);
    pixel_at(buf, 64, 32, 32, p_flag80);
    OW_ASSERT(p_flag80[0] < 15u || p_flag80[0] > 240u);

    /* Slot 0 in Classic Software -> nearest (0 or 255). */
    ow_visual_preset_classic_sw(&sw_mode);
    sw_mode.width = 64; sw_mode.height = 64; sw_mode.dither_16bit = 0;
    OW_ASSERT_EQ_INT(ow_renderer_set_visual_mode(ren, &sw_mode), 0);
    st.texture_slot = 0;
    ow_renderer_begin_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_draw_primitives(ren, v, 4u, idx, 6u, &st), 0);
    ow_renderer_end_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren, buf, 64, 64), 0);
    pixel_at(buf, 64, 32, 32, p_sw);
    OW_ASSERT(p_sw[0] < 15u || p_sw[0] > 240u);

    free(buf);
    ow_renderer_destroy(ren);
}

/* A 128 x 8 sign has a 16 x 1 mip. Downsampling past that point must
 * average the whole remaining strip, also when the sign is vertical.
 * In the second view the short axis is magnified. It must keep its stripes. */
static void test_enhanced_rectangular_mips(void)
{
    ow_renderer_config config;
    ow_draw_state state;
    ow_gpu_vertex verts[4];
    uint32_t indices[6];
    uint8_t pattern[128 * 8 * 4], frame[64 * 64 * 4], pixel[4];

    memset(&config, 0, sizeof(config));
    config.offscreen = 1;
    ow_visual_preset_enhanced(&config.visual, 640, 480);
    config.visual.width = config.visual.height = 64;
    memset(&state, 0, sizeof(state));
    state.primitive = OW_PRIM_TRIANGLES;
    state.is_screen_space = 1u;
    state.wrap_uv = 1u;
    state.blend_mode = OW_BLEND_OPAQUE;

    for (int backend = 0; backend < 2; ++backend) {
        ow_renderer *r = NULL;
        int rc = backend ? ow_renderer_create_sdl3gpu(&config, &r) : ow_renderer_create_gl3(&config, &r);
        OW_ASSERT_EQ_INT(rc, 0);
        if (!r) continue;
        for (int vertical = 0; vertical < 2; ++vertical) {
            int w = vertical ? 8 : 128, h = vertical ? 128 : 8;
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    uint8_t *p = pattern + (y * w + x) * 4;
                    p[0] = (vertical ? y : x) < 64 ? 32u : 192u;
                    p[1] = ((vertical ? x : y) & 1) ? 208u : 16u;
                    p[2] = 144u;
                    p[3] = 255u;
                }
            }
            state.texture_slot = vertical;
            OW_ASSERT_EQ_INT(ow_renderer_upload_texture_rgba(r, (uint32_t)vertical, pattern,
                                                            (uint32_t)w, (uint32_t)h, 0u, 0u), 0);
            for (int far = 0; far < 2; ++far) {
                float major = far ? 64.0f : 4.0f, minor = far ? 1024.0f : 1.0f;
                make_quad_screen(verts, indices, 0, 0, 64, 64, 0, 0,
                                 vertical ? minor : major, vertical ? major : minor,
                                 255u, 255u, 255u, 255u, 0.0f);
                ow_renderer_begin_frame(r);
                OW_ASSERT_EQ_INT(ow_renderer_draw_primitives(r, verts, 4u, indices, 6u, &state), 0);
                ow_renderer_end_frame(r);
                OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(r, frame, 64, 64), 0);
                for (int i = 0; i < 8; ++i) {
                    int pos = 4 + i * 8;
                    pixel_at(frame, 64, vertical ? pos : 25, vertical ? 25 : pos, pixel);
                    OW_ASSERT(abs((int)pixel[2] - 144) <= 2);
                    if (far) {
                        OW_ASSERT(abs((int)pixel[0] - 112) <= 2);
                        OW_ASSERT(abs((int)pixel[1] - 112) <= 2);
                    } else {
                        OW_ASSERT((i & 1) ? pixel[1] > 176u : pixel[1] < 48u);
                    }
                }
            }
        }
        ow_renderer_destroy(r);
    }
}

static void test_sdl3gpu_see_through_and_blend_modes(void)
{
    ow_renderer_config rcfg;
    ow_renderer *ren = NULL;
    ow_p3_atmosphere atmo;
    const uint8_t bg_green[3] = { 0u, 200u, 0u };
    const uint8_t keyed_tex[8] = {
        0u, 0u, 0u, 0u,
        240u, 0u, 0u, 255u
    };
    ow_gpu_vertex v[4];
    uint32_t idx[6];
    ow_draw_state st;
    uint8_t *buf;
    uint8_t p_left[4], p_right[4], p_semi[4], p_add[4];

    memset(&rcfg, 0, sizeof(rcfg));
    ow_visual_preset_classic_sw(&rcfg.visual);
    rcfg.visual.width = 64; rcfg.visual.height = 64; rcfg.visual.dither_16bit = 0;
    rcfg.offscreen = 1;
    OW_ASSERT_EQ_INT(ow_renderer_create_sdl3gpu(&rcfg, &ren), 0);

    ow_atmosphere_build(&atmo, 0u, 2u, NULL, bg_green, 1000.0f, 1000.0f, NULL);
    ow_renderer_set_atmosphere(ren, &atmo);
    OW_ASSERT_EQ_INT(ow_renderer_upload_texture_rgba(ren, 0u, keyed_tex, 2u, 1u, 1u, 1u), 0);

    buf = (uint8_t *)malloc(64u * 64u * 4u);
    OW_ASSERT(buf != NULL);

    ow_renderer_begin_frame(ren);

    /* Top strip (y=0..20): keyed texture (left discarded -> green bg, right -> red). */
    make_quad_screen(v, idx, 0.0f, 0.0f, 64.0f, 20.0f, 0.0f, 0.0f, 1.0f, 1.0f,
                     255u, 255u, 255u, 255u, 0.0f);
    memset(&st, 0, sizeof(st));
    st.texture_slot = 0;
    st.blend_mode = OW_BLEND_ALPHA_KEY;
    st.is_screen_space = 1u;
    OW_ASSERT_EQ_INT(ow_renderer_draw_primitives(ren, v, 4u, idx, 6u, &st), 0);

    /* Middle strip (y=22..42): semi-transparent blue (alpha 128) over green. */
    make_quad_screen(v, idx, 0.0f, 22.0f, 64.0f, 42.0f, 0.0f, 0.0f, 1.0f, 1.0f,
                     0u, 0u, 200u, 128u, 0.0f);
    st.texture_slot = -1;
    st.blend_mode = OW_BLEND_SEMI_TRANS;
    OW_ASSERT_EQ_INT(ow_renderer_draw_primitives(ren, v, 4u, idx, 6u, &st), 0);

    /* Bottom strip (y=44..64): additive red (150,0,0,255) over green -> (150,200,0). */
    make_quad_screen(v, idx, 0.0f, 44.0f, 64.0f, 64.0f, 0.0f, 0.0f, 1.0f, 1.0f,
                     150u, 0u, 0u, 255u, 0.0f);
    st.blend_mode = OW_BLEND_ADDITIVE;
    OW_ASSERT_EQ_INT(ow_renderer_draw_primitives(ren, v, 4u, idx, 6u, &st), 0);

    ow_renderer_end_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren, buf, 64, 64), 0);

    pixel_at(buf, 64, 10, 10, p_left);
    pixel_at(buf, 64, 54, 10, p_right);
    pixel_at(buf, 64, 32, 32, p_semi);
    pixel_at(buf, 64, 32, 54, p_add);

    OW_ASSERT(p_left[0] < 5u && p_left[1] > 190u && p_left[2] < 5u);
    OW_ASSERT(p_right[0] > 230u && p_right[1] < 5u && p_right[2] < 5u);
    OW_ASSERT(p_semi[1] > 80u && p_semi[1] < 120u && p_semi[2] > 80u && p_semi[2] < 120u);
    OW_ASSERT(p_add[0] > 140u && p_add[1] > 190u && p_add[2] < 5u);

    free(buf);
    ow_renderer_destroy(ren);
}

static void test_sdl3gpu_dither_bayer_parity_with_gl3(void)
{
    ow_renderer_config rcfg;
    ow_renderer *ren_gpu = NULL;
    ow_renderer *ren_gl3 = NULL;
    ow_visual_switches mode_nodither, mode_dither;
    ow_gpu_vertex v[4];
    uint32_t idx[6];
    ow_draw_state st;
    uint8_t *buf_nodither, *buf_gpu, *buf_gl3;
    size_t diffs = 0u, i;
    parity_metrics pm;

    ow_visual_preset_classic_sw(&mode_nodither);
    mode_nodither.width = 64; mode_nodither.height = 64; mode_nodither.dither_16bit = 0;
    mode_dither = mode_nodither;
    mode_dither.dither_16bit = 1;

    memset(&rcfg, 0, sizeof(rcfg));
    rcfg.visual = mode_nodither;
    rcfg.offscreen = 1;
    OW_ASSERT_EQ_INT(ow_renderer_create_sdl3gpu(&rcfg, &ren_gpu), 0);
    rcfg.visual = mode_dither;
    OW_ASSERT_EQ_INT(ow_renderer_create_gl3(&rcfg, &ren_gl3), 0);

    make_quad_screen(v, idx, 0.0f, 0.0f, 64.0f, 64.0f, 0.0f, 0.0f, 1.0f, 1.0f,
                     12u, 12u, 12u, 255u, 0.0f);
    v[1].rgba[0] = v[1].rgba[1] = v[1].rgba[2] = 44u;
    v[2].rgba[0] = v[2].rgba[1] = v[2].rgba[2] = 44u;

    memset(&st, 0, sizeof(st));
    st.texture_slot = -1;
    st.blend_mode = OW_BLEND_OPAQUE;
    st.is_screen_space = 1u;

    buf_nodither = (uint8_t *)malloc(64u * 64u * 4u);
    buf_gpu      = (uint8_t *)malloc(64u * 64u * 4u);
    buf_gl3      = (uint8_t *)malloc(64u * 64u * 4u);
    OW_ASSERT(buf_nodither && buf_gpu && buf_gl3);

    ow_renderer_begin_frame(ren_gpu);
    OW_ASSERT_EQ_INT(ow_renderer_draw_primitives(ren_gpu, v, 4u, idx, 6u, &st), 0);
    ow_renderer_end_frame(ren_gpu);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren_gpu, buf_nodither, 64, 64), 0);

    OW_ASSERT_EQ_INT(ow_renderer_set_visual_mode(ren_gpu, &mode_dither), 0);
    ow_renderer_begin_frame(ren_gpu);
    OW_ASSERT_EQ_INT(ow_renderer_draw_primitives(ren_gpu, v, 4u, idx, 6u, &st), 0);
    ow_renderer_end_frame(ren_gpu);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren_gpu, buf_gpu, 64, 64), 0);

    ow_renderer_begin_frame(ren_gl3);
    OW_ASSERT_EQ_INT(ow_renderer_draw_primitives(ren_gl3, v, 4u, idx, 6u, &st), 0);
    ow_renderer_end_frame(ren_gl3);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren_gl3, buf_gl3, 64, 64), 0);

    for (i = 0; i < 64u * 64u; i++) {
        if (buf_nodither[i * 4u] != buf_gpu[i * 4u]) {
            diffs++;
        }
    }
    OW_ASSERT(diffs > 500u);

    pm = compute_rgb_parity(buf_gl3, buf_gpu, 64u * 64u);
    printf("Bayer 4x4 dither parity (GL3 vs SDL3GPU): MAE=%.4f PSNR=%.2f dB max_diff=%d\n",
           pm.mae, pm.psnr_db, pm.max_diff);
    OW_ASSERT(pm.mae < 1.0);
    OW_ASSERT(pm.psnr_db > 40.0);

    free(buf_nodither);
    free(buf_gpu);
    free(buf_gl3);
    ow_renderer_destroy(ren_gpu);
    ow_renderer_destroy(ren_gl3);
}

static void wr_le16s(uint8_t *p, int16_t v)
{
    uint16_t u = (uint16_t)v;
    p[0] = (uint8_t)(u & 0xFFu);
    p[1] = (uint8_t)((u >> 8) & 0xFFu);
}

static void test_sdl3gpu_2d_overlay_and_movie_quad(void)
{
    ow_renderer_config rcfg;
    ow_renderer *ren = NULL;
    uint8_t pkt28[24];
    uint16_t hud565[64 * 64];
    uint8_t movie_rgb[16 * 16 * 3];
    uint8_t *buf;
    uint8_t p_quad[4], p_hud[4], p_mov[4];
    int x, y;

    memset(&rcfg, 0, sizeof(rcfg));
    ow_visual_preset_classic_d3d(&rcfg.visual);
    rcfg.visual.width = 64; rcfg.visual.height = 64;
    rcfg.offscreen = 1;
    OW_ASSERT_EQ_INT(ow_renderer_create_sdl3gpu(&rcfg, &ren), 0);

    /* D3D 2D flat quad packet (kind 0x28, cyan box at x=20..60, y=20..60). */
    memset(pkt28, 0, sizeof(pkt28));
    pkt28[4] = 0u; pkt28[5] = 220u; pkt28[6] = 220u; pkt28[7] = 0x28u;
    wr_le16s(pkt28 + 8,  20); wr_le16s(pkt28 + 10, 20);
    wr_le16s(pkt28 + 12, 60); wr_le16s(pkt28 + 14, 20);
    wr_le16s(pkt28 + 16, 20); wr_le16s(pkt28 + 18, 60);
    wr_le16s(pkt28 + 20, 60); wr_le16s(pkt28 + 22, 60);

    /* RGB565 HUD overlay with transparent 0x0000 and yellow box (0xFFE0) in top-left. */
    memset(hud565, 0, sizeof(hud565));
    for (y = 2; y < 14; y++) {
        for (x = 2; x < 14; x++) {
            hud565[y * 64 + x] = 0xFFE0u;
        }
    }
    ow_renderer_upload_2d_rgb565(ren, hud565, 64, 64, 64 * 2, 1);

    /* Movie RGB24 quad (magenta) placed in bottom-left (x=0..16, y=48..64). */
    for (y = 0; y < 16 * 16; y++) {
        movie_rgb[y * 3 + 0] = 230u;
        movie_rgb[y * 3 + 1] = 20u;
        movie_rgb[y * 3 + 2] = 210u;
    }
    ow_renderer_upload_movie_rgb24(ren, movie_rgb, 16, 16, 0, 48, 16, 16);

    ow_renderer_begin_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_submit_d3d_packet(ren, pkt28, sizeof(pkt28)), 0);
    ow_renderer_end_frame(ren);

    buf = (uint8_t *)malloc(64u * 64u * 4u);
    OW_ASSERT(buf != NULL);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren, buf, 64, 64), 0);

    pixel_at(buf, 64, 40, 40, p_quad);
    pixel_at(buf, 64,  8,  8, p_hud);
    pixel_at(buf, 64,  8, 56, p_mov);
    OW_ASSERT(p_quad[0] < 10u && p_quad[1] > 200u && p_quad[2] > 200u);
    OW_ASSERT(p_hud[0] > 240u && p_hud[1] > 240u && p_hud[2] < 10u);
    OW_ASSERT(p_mov[0] > 210u && p_mov[1] < 35u && p_mov[2] > 195u);

    free(buf);
    ow_renderer_destroy(ren);
}

static size_t count_non_black(const uint8_t *rgba, size_t pixels)
{
    size_t i, n = 0u;
    for (i = 0; i < pixels; i++) {
        if (rgba[i * 4u + 0u] > 4u || rgba[i * 4u + 1u] > 4u || rgba[i * 4u + 2u] > 4u) {
            n++;
        }
    }
    return n;
}

static void test_sdl3gpu_mik01_gl3_parity(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    const char *cap_dir  = getenv("OW_CAPTURE_DIR");
    ow_vfs *vfs = NULL;
    uint8_t *tpc_buf = NULL, *dpc_buf = NULL, *mis_buf = NULL;
    size_t tpc_sz = 0u, dpc_sz = 0u, mis_sz = 0u;
    ow_mik_loaded_tpc tpc;
    ow_p3_atmosphere atmo;
    ow_mik_scene_world world;
    const float eye[3]    = { 23090.0f, 22241.0f, 3179.0f + 220.0f };
    const float target[3] = { 20673.0f, 22241.0f, 2900.0f };
    float mvp[16];
    ow_renderer_config rcfg;
    ow_renderer *ren_gl3 = NULL;
    ow_renderer *ren_gpu = NULL;
    ow_visual_switches sw_mode, d3d_mode, enh_mode;
    uint8_t *gl3_640, *gpu_640, *gpu_640_b, *gl3_1280, *gpu_1280;
    char h_sw_a[OW_SHA256_HEX_SIZE], h_sw_b[OW_SHA256_HEX_SIZE], h_d3d[OW_SHA256_HEX_SIZE];
    char h_enh[OW_SHA256_HEX_SIZE];
    parity_metrics pm_sw, pm_d3d, pm_enh;
    uint32_t i;

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("SKIP test_sdl3gpu_mik01_gl3_parity (OW_TEST_GAME_DIR not set)\n");
        return;
    }

    OW_ASSERT_EQ_INT(ow_vfs_mount(&vfs, game_dir, NULL), OW_VFS_OK);
    OW_ASSERT_EQ_INT(ow_vfs_read_all(vfs, "STRUCTS\\MIK01.TPC", &tpc_buf, &tpc_sz), OW_VFS_OK);
    OW_ASSERT_EQ_INT(ow_vfs_read_all(vfs, "STRUCTS\\MIK01.DPC", &dpc_buf, &dpc_sz), OW_VFS_OK);
    OW_ASSERT_EQ_INT(ow_vfs_read_all(vfs, "MISN\\MIK01.MIS",   &mis_buf, &mis_sz), OW_VFS_OK);

    OW_ASSERT_EQ_INT(ow_mik_parse_tpc(tpc_buf, tpc_sz, &tpc), 0);
    OW_ASSERT_EQ_U32(tpc.count, 184u);
    OW_ASSERT_EQ_INT(ow_mik_parse_mis_atmosphere(mis_buf, mis_sz, &atmo), 0);
    OW_ASSERT_EQ_INT(ow_mik_build_dpc_world(dpc_buf, dpc_sz, &tpc, eye, &world), 0);
    OW_ASSERT(world.total_tris > 1000u);

    ow_visual_preset_classic_sw(&sw_mode);
    ow_visual_preset_classic_d3d(&d3d_mode);
    ow_visual_preset_enhanced(&enh_mode, 1280, 720);

    memset(&rcfg, 0, sizeof(rcfg));
    rcfg.visual    = sw_mode;
    rcfg.offscreen = 1;
    OW_ASSERT_EQ_INT(ow_renderer_create_gl3(&rcfg, &ren_gl3), 0);
    OW_ASSERT_EQ_INT(ow_renderer_create_sdl3gpu(&rcfg, &ren_gpu), 0);

    ow_renderer_set_atmosphere(ren_gl3, &atmo);
    ow_renderer_set_atmosphere(ren_gpu, &atmo);

    for (i = 0; i < tpc.count; i++) {
        OW_ASSERT_EQ_INT(ow_renderer_upload_texture(ren_gl3, i, &tpc.tex[i]), 0);
        OW_ASSERT_EQ_INT(ow_renderer_upload_texture(ren_gpu, i, &tpc.tex[i]), 0);
    }
    OW_ASSERT_EQ_U32(ow_tex_cache_get_stats(ow_renderer_get_tex_cache(ren_gpu)).uploads, 184u);

    gl3_640   = (uint8_t *)malloc(640u * 480u * 4u);
    gpu_640   = (uint8_t *)malloc(640u * 480u * 4u);
    gpu_640_b = (uint8_t *)malloc(640u * 480u * 4u);
    gl3_1280  = (uint8_t *)malloc(1280u * 720u * 4u);
    gpu_1280  = (uint8_t *)malloc(1280u * 720u * 4u);
    OW_ASSERT(gl3_640 && gpu_640 && gpu_640_b && gl3_1280 && gpu_1280);

    /* 1. Classic: Software (640x480) */
    ow_mik_build_view_proj(eye, target, 1.0471975f, 640, 480, 0, 16.0f, atmo.clip_range, mvp);
    ow_renderer_set_view_proj(ren_gl3, mvp);
    ow_renderer_set_view_proj(ren_gpu, mvp);

    ow_mik_render_world(ren_gl3, &world, &tpc);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren_gl3, gl3_640, 640, 480), 0);

    ow_mik_render_world(ren_gpu, &world, &tpc);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren_gpu, gpu_640, 640, 480), 0);
    ow_mik_render_world(ren_gpu, &world, &tpc);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren_gpu, gpu_640_b, 640, 480), 0);

    ow_sha256_hex(gpu_640,   640u * 480u * 4u, h_sw_a);
    ow_sha256_hex(gpu_640_b, 640u * 480u * 4u, h_sw_b);
    OW_ASSERT_STREQ(h_sw_a, h_sw_b);
    OW_ASSERT(count_non_black(gpu_640, 640u * 480u) > 20000u);

    pm_sw = compute_rgb_parity(gl3_640, gpu_640, 640u * 480u);
    printf("Mik01 Classic:SW  GL3 vs SDL3GPU: MAE=%.4f PSNR=%.2f dB max_diff=%d exact=%.2f%% hash=%.*s\n",
           pm_sw.mae, pm_sw.psnr_db, pm_sw.max_diff,
           100.0 * (double)pm_sw.exact_matches / (640.0 * 480.0), 16, h_sw_a);
    OW_ASSERT(pm_sw.mae < 0.25);
    OW_ASSERT(pm_sw.psnr_db > 45.0);

    if (cap_dir != NULL && cap_dir[0] != '\0') {
        char p[512];
        (void)ow_test_mkdir(cap_dir);
        snprintf(p, sizeof(p), "%s/mik01_sdl3gpu_classic_sw.png", cap_dir);
        (void)ow_png_write_rgba(p, 640u, 480u, gpu_640);
    }

    /* 2. Classic: Direct3D (640x480) */
    OW_ASSERT_EQ_INT(ow_renderer_set_visual_mode(ren_gl3, &d3d_mode), 0);
    OW_ASSERT_EQ_INT(ow_renderer_set_visual_mode(ren_gpu, &d3d_mode), 0);

    ow_mik_render_world(ren_gl3, &world, &tpc);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren_gl3, gl3_640, 640, 480), 0);

    ow_mik_render_world(ren_gpu, &world, &tpc);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren_gpu, gpu_640, 640, 480), 0);
    ow_sha256_hex(gpu_640, 640u * 480u * 4u, h_d3d);
    OW_ASSERT(strcmp(h_sw_a, h_d3d) != 0);
    OW_ASSERT(count_non_black(gpu_640, 640u * 480u) > 20000u);

    pm_d3d = compute_rgb_parity(gl3_640, gpu_640, 640u * 480u);
    printf("Mik01 Classic:D3D GL3 vs SDL3GPU: MAE=%.4f PSNR=%.2f dB max_diff=%d exact=%.2f%% hash=%.*s\n",
           pm_d3d.mae, pm_d3d.psnr_db, pm_d3d.max_diff,
           100.0 * (double)pm_d3d.exact_matches / (640.0 * 480.0), 16, h_d3d);
    OW_ASSERT(pm_d3d.mae < 0.25);
    OW_ASSERT(pm_d3d.psnr_db > 45.0);

    if (cap_dir != NULL && cap_dir[0] != '\0') {
        char p[512];
        snprintf(p, sizeof(p), "%s/mik01_sdl3gpu_classic_d3d.png", cap_dir);
        (void)ow_png_write_rgba(p, 640u, 480u, gpu_640);
    }

    /* 3. Enhanced (1280x720, Hor+ widescreen, MSAA, aniso, mipmaps, 24-bit depth) */
    OW_ASSERT_EQ_INT(ow_renderer_set_visual_mode(ren_gl3, &enh_mode), 0);
    OW_ASSERT_EQ_INT(ow_renderer_set_visual_mode(ren_gpu, &enh_mode), 0);
    ow_mik_build_view_proj(eye, target, 1.0471975f, 1280, 720, 1, 16.0f, atmo.clip_range, mvp);
    ow_renderer_set_view_proj(ren_gl3, mvp);
    ow_renderer_set_view_proj(ren_gpu, mvp);

    ow_mik_render_world(ren_gl3, &world, &tpc);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren_gl3, gl3_1280, 1280, 720), 0);

    ow_mik_render_world(ren_gpu, &world, &tpc);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren_gpu, gpu_1280, 1280, 720), 0);
    ow_sha256_hex(gpu_1280, 1280u * 720u * 4u, h_enh);
    OW_ASSERT(count_non_black(gpu_1280, 1280u * 720u) > 60000u);

    pm_enh = compute_rgb_parity(gl3_1280, gpu_1280, 1280u * 720u);
    printf("Mik01 Enhanced    GL3 vs SDL3GPU: MAE=%.4f PSNR=%.2f dB max_diff=%d exact=%.2f%% hash=%.*s\n",
           pm_enh.mae, pm_enh.psnr_db, pm_enh.max_diff,
           100.0 * (double)pm_enh.exact_matches / (1280.0 * 720.0), 16, h_enh);
    OW_ASSERT(pm_enh.mae < 0.50);
    OW_ASSERT(pm_enh.psnr_db > 40.0);

    if (cap_dir != NULL && cap_dir[0] != '\0') {
        char p[512];
        snprintf(p, sizeof(p), "%s/mik01_sdl3gpu_enhanced.png", cap_dir);
        (void)ow_png_write_rgba(p, 1280u, 720u, gpu_1280);
    }

    free(gl3_640);
    free(gpu_640);
    free(gpu_640_b);
    free(gl3_1280);
    free(gpu_1280);
    ow_renderer_destroy(ren_gl3);
    ow_renderer_destroy(ren_gpu);
    ow_mik_world_free(&world);
    ow_vfs_free(tpc_buf);
    ow_vfs_free(dpc_buf);
    ow_vfs_free(mis_buf);
    ow_vfs_unmount(vfs);
}

static void wr_le32_gpu(uint8_t *dst, uint32_t v)
{
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
    dst[2] = (uint8_t)((v >> 16) & 0xFFu);
    dst[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void wr_f32_gpu(uint8_t *dst, float f)
{
    uint32_t b = 0u;
    memcpy(&b, &f, sizeof(b));
    wr_le32_gpu(dst, b);
}

static void test_sdl3gpu_0x80_fog_and_per_draw_atmo(void)
{
    ow_renderer_config rcfg;
    ow_renderer *ren_gl3 = NULL;
    ow_renderer *ren_gpu = NULL;
    ow_p3_atmosphere atmo_red, atmo_blue;
    const uint8_t fog_red[3]  = { 240u, 20u, 20u };
    const uint8_t fog_blue[3] = { 20u, 40u, 230u };
    const uint8_t bg_rgb[3]   = { 0u, 0u, 0u };
    const float   fog_pwr[3]  = { 1.0f, 1.0f, 1.0f };
    uint8_t pkt_l[0x14 + 4 * 32], pkt_r[0x14 + 4 * 32];
    uint8_t *buf_gl3, *buf_gpu;
    uint8_t pl[4], pr[4];
    parity_metrics pm;
    uint32_t ci;

    memset(&rcfg, 0, sizeof(rcfg));
    ow_visual_preset_classic_d3d(&rcfg.visual);
    rcfg.visual.width = 64;
    rcfg.visual.height = 64;
    rcfg.offscreen = 1;
    OW_ASSERT_EQ_INT(ow_renderer_create_gl3(&rcfg, &ren_gl3), 0);
    OW_ASSERT_EQ_INT(ow_renderer_create_sdl3gpu(&rcfg, &ren_gpu), 0);

    ow_atmosphere_build(&atmo_red,  1u, 2u, fog_red,  bg_rgb, 16000.0f, 32000.0f, fog_pwr);
    ow_atmosphere_build(&atmo_blue, 1u, 2u, fog_blue, bg_rgb, 16000.0f, 32000.0f, fog_pwr);

    memset(pkt_l, 0, sizeof(pkt_l));
    memset(pkt_r, 0, sizeof(pkt_r));
    pkt_l[4] = 0x00u; pkt_l[6] = 4u; pkt_l[7] = 0x80u;
    pkt_r[4] = 0x00u; pkt_r[6] = 4u; pkt_r[7] = 0x80u;
    {
        static const float cl[4][2] = { { 4.0f, 8.0f }, { 28.0f, 8.0f }, { 28.0f, 56.0f }, { 4.0f, 56.0f } };
        static const float cr[4][2] = { { 36.0f, 8.0f }, { 60.0f, 8.0f }, { 60.0f, 56.0f }, { 36.0f, 56.0f } };
        for (ci = 0; ci < 4u; ci++) {
            uint8_t *vl = pkt_l + 0x14u + ci * 32u;
            uint8_t *vr = pkt_r + 0x14u + ci * 32u;
            wr_f32_gpu(vl + 0u, cl[ci][0]); wr_f32_gpu(vl + 4u, cl[ci][1]);
            wr_f32_gpu(vl + 8u, 0.5f);      wr_f32_gpu(vl + 12u, 1.0f);
            wr_le32_gpu(vl + 16u, 0xFFFFFFFFu); wr_le32_gpu(vl + 20u, 0x40000000u);
            wr_f32_gpu(vr + 0u, cr[ci][0]); wr_f32_gpu(vr + 4u, cr[ci][1]);
            wr_f32_gpu(vr + 8u, 0.5f);      wr_f32_gpu(vr + 12u, 1.0f);
            wr_le32_gpu(vr + 16u, 0xFFFFFFFFu); wr_le32_gpu(vr + 20u, 0x40000000u);
        }
    }

    /* Single frame changing atmosphere mid-frame: left=red fog, right=blue fog. */
    ow_renderer_set_atmosphere(ren_gl3, &atmo_red);
    ow_renderer_begin_frame(ren_gl3);
    OW_ASSERT_EQ_INT(ow_renderer_submit_d3d_packet(ren_gl3, pkt_l, (uint32_t)sizeof(pkt_l)), 0);
    ow_renderer_set_atmosphere(ren_gl3, &atmo_blue);
    OW_ASSERT_EQ_INT(ow_renderer_submit_d3d_packet(ren_gl3, pkt_r, (uint32_t)sizeof(pkt_r)), 0);
    ow_renderer_end_frame(ren_gl3);

    ow_renderer_set_atmosphere(ren_gpu, &atmo_red);
    ow_renderer_begin_frame(ren_gpu);
    OW_ASSERT_EQ_INT(ow_renderer_submit_d3d_packet(ren_gpu, pkt_l, (uint32_t)sizeof(pkt_l)), 0);
    ow_renderer_set_atmosphere(ren_gpu, &atmo_blue);
    OW_ASSERT_EQ_INT(ow_renderer_submit_d3d_packet(ren_gpu, pkt_r, (uint32_t)sizeof(pkt_r)), 0);
    ow_renderer_end_frame(ren_gpu);

    buf_gl3 = (uint8_t *)malloc(64u * 64u * 4u);
    buf_gpu = (uint8_t *)malloc(64u * 64u * 4u);
    OW_ASSERT(buf_gl3 != NULL && buf_gpu != NULL);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren_gl3, buf_gl3, 64, 64), 0);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren_gpu, buf_gpu, 64, 64), 0);

    pixel_at(buf_gpu, 64, 16, 32, pl);
    pixel_at(buf_gpu, 64, 48, 32, pr);
    OW_ASSERT(pl[0] > 220u && pl[2] < 100u); /* left quad captured red fog */
    OW_ASSERT(pr[2] > 215u && pr[0] < 100u); /* right quad captured blue fog */

    pm = compute_rgb_parity(buf_gl3, buf_gpu, 64u * 64u);
    OW_ASSERT(pm.mae < 0.25);
    OW_ASSERT(pm.psnr_db > 50.0);

    free(buf_gl3);
    free(buf_gpu);
    ow_renderer_destroy(ren_gl3);
    ow_renderer_destroy(ren_gpu);
}

int main(void)
{
    if (!ow_renderer_sdl3gpu_is_available()) {
        ow_renderer_config rcfg;
        ow_renderer *ren = NULL;
        memset(&rcfg, 0, sizeof(rcfg));
        ow_visual_preset_classic_sw(&rcfg.visual);
        rcfg.visual.width = 64;
        rcfg.visual.height = 64;
        rcfg.offscreen = 1;
        if (ow_renderer_create_sdl3gpu(&rcfg, &ren) == 0 || ren != NULL) {
            fprintf(stderr, "FAIL: ow_renderer_create_sdl3gpu succeeded while unavailable\n");
            if (ren != NULL) {
                ow_renderer_destroy(ren);
            }
            return 1;
        }
        printf("SKIP test_renderer_sdl3gpu (SDL3 GPU backend disabled or no compiled shaders)\n");
        return 77;
    }
    OW_RUN_TEST(test_sdl3gpu_availability_and_driver);
    OW_RUN_TEST(test_sdl3gpu_fog_sw_vs_d3d);
    OW_RUN_TEST(test_sdl3gpu_filter_flag80_nearest_vs_linear);
    OW_RUN_TEST(test_enhanced_rectangular_mips);
    OW_RUN_TEST(test_sdl3gpu_see_through_and_blend_modes);
    OW_RUN_TEST(test_sdl3gpu_dither_bayer_parity_with_gl3);
    OW_RUN_TEST(test_sdl3gpu_2d_overlay_and_movie_quad);
    OW_RUN_TEST(test_sdl3gpu_0x80_fog_and_per_draw_atmo);
    OW_RUN_TEST(test_sdl3gpu_mik01_gl3_parity);
    OW_TEST_FINISH("test_renderer_sdl3gpu");
}

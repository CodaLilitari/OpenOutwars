#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

#include "ow_test.h"
#include "platform/ow_platform.h"
#include "renderer/ow_renderer.h"
#include "renderer/ow_2d_layer.h"
#include "renderer/ow_movie.h"
#include "renderer/ow_tex_cache.h"
#include "renderer/gl3/ow_gl3_shaders.h"
#include "vfs/ow_vfs.h"

#include <math.h>
#include <stdlib.h>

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

static void test_shaders_gl33_and_es30(void)
{
    ow_window_config wcfg;
    ow_window *win = NULL;
    char err[512];

    /* 1. Validate under Desktop OpenGL 3.3 Core (#version 330 core). */
    memset(&wcfg, 0, sizeof(wcfg));
    wcfg.title = "gl33-validate";
    wcfg.width = 64;
    wcfg.height = 64;
    wcfg.flags = OW_WIN_FLAG_OPENGL | OW_WIN_FLAG_HIDDEN;
    wcfg.gl_major = 3;
    wcfg.gl_minor = 3;
    OW_ASSERT_EQ_INT(ow_window_create(&wcfg, &win), 0);
    OW_ASSERT_EQ_INT(ow_gl3_validate_shaders_in_current_ctx(0, err, sizeof(err)), 0);
    ow_window_destroy(win);
    win = NULL;

    /* 2. Validate identical shader bodies under OpenGL ES 3.0 (#version 300 es, WebGL 2 subset). */
    memset(&wcfg, 0, sizeof(wcfg));
    wcfg.title = "es30-validate";
    wcfg.width = 64;
    wcfg.height = 64;
    wcfg.flags = OW_WIN_FLAG_GLES3 | OW_WIN_FLAG_HIDDEN;
    wcfg.gl_major = 3;
    wcfg.gl_minor = 0;
    OW_ASSERT_EQ_INT(ow_window_create(&wcfg, &win), 0);
    OW_ASSERT_EQ_INT(ow_gl3_validate_shaders_in_current_ctx(1, err, sizeof(err)), 0);
    ow_window_destroy(win);

    /* 3. Optional offline glslc OpenGL validation when OW_GLSLC is provided. */
#if !defined(_WIN32)
    {
        const char *glslc = getenv("OW_GLSLC");
        if (glslc != NULL && glslc[0] != '\0') {
            static const struct { const char *stage; const char *body; } stages[4] = {
                { "vertex",   OW_GLSL_SCENE_VERT_BODY },
                { "fragment", OW_GLSL_SCENE_FRAG_BODY },
                { "vertex",   OW_GLSL_BLIT_VERT_BODY },
                { "fragment", OW_GLSL_BLIT_FRAG_BODY }
            };
            size_t si;
            for (si = 0; si < 4u; si++) {
                char cmd[512];
                FILE *pipe;
                int rc;
                snprintf(cmd, sizeof(cmd),
                         "%s -fauto-map-locations -fshader-stage=%s --target-env=opengl -o /dev/null -",
                         glslc, stages[si].stage);
                pipe = popen(cmd, "w");
                OW_ASSERT(pipe != NULL);
                fputs(OW_GLSL_PREAMBLE_GL33, pipe);
                if (stages[si].body == OW_GLSL_SCENE_FRAG_BODY) fputs(OW_GLSL_FOOTPRINT, pipe);
                fputs(stages[si].body, pipe);
                rc = pclose(pipe);
                OW_ASSERT_EQ_INT(rc, 0);
            }
        }
    }
#endif
}

static void test_fog_sw_vs_d3d(void)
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
    OW_ASSERT_EQ_INT(ow_renderer_create_gl3(&rcfg, &ren), 0);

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

    /* Render in Classic: Software (per-channel RGB fog: R~153, G~51, B=0). */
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

    /* Switch to Classic: Direct3D (scalar mean fog: all 3 channels identical ~17). */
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

static void test_filter_flag80_nearest_vs_linear(void)
{
    ow_renderer_config rcfg;
    ow_renderer *ren = NULL;
    ow_visual_switches d3d_mode, sw_mode;
    /* 2x2 black/white checkerboard */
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
    d3d_mode.half_texel_uv = 0; /* test raw UV 0.5 center boundary */

    memset(&rcfg, 0, sizeof(rcfg));
    rcfg.visual = d3d_mode;
    rcfg.offscreen = 1;
    OW_ASSERT_EQ_INT(ow_renderer_create_gl3(&rcfg, &ren), 0);

    OW_ASSERT_EQ_INT(ow_renderer_upload_texture_rgba(ren, 0u, checker, 2u, 2u, 0u, 0u), 0);
    OW_ASSERT_EQ_INT(ow_renderer_upload_texture_rgba(ren, 1u, checker, 2u, 2u, 0u, 1u), 0);

    /* Sample exact texel seam (u=0.5, v=0.5) across the whole quad. */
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

static void test_see_through_and_blend_modes(void)
{
    ow_renderer_config rcfg;
    ow_renderer *ren = NULL;
    ow_p3_atmosphere atmo;
    const uint8_t bg_green[3] = { 0u, 200u, 0u };
    /* 2x1 texture: left pixel alpha=0 (colour-key), right pixel opaque red */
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
    OW_ASSERT_EQ_INT(ow_renderer_create_gl3(&rcfg, &ren), 0);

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

static void test_dither_fov_and_viewport(void)
{
    ow_renderer_config rcfg;
    ow_renderer *ren = NULL;
    ow_visual_switches mode_nodither, mode_dither;
    ow_gpu_vertex v[4];
    uint32_t idx[6];
    ow_draw_state st;
    uint8_t *buf_a;
    uint8_t *buf_b;
    size_t diffs = 0u;
    size_t i;
    ow_viewport_rect vp;
    float fov_43, fov_169;

    /* Viewport integer scaling & Hor+ FOV math */
    ow_window_compute_viewport(1920, 1080, 640, 480, 1, 1, &vp);
    OW_ASSERT_EQ_INT(vp.w, 1280);
    OW_ASSERT_EQ_INT(vp.h, 960);
    OW_ASSERT_EQ_INT(vp.x, 320);
    OW_ASSERT_EQ_INT(vp.y, 60);

    ow_window_compute_viewport(1920, 1080, 1920, 1080, 0, 0, &vp);
    OW_ASSERT_EQ_INT(vp.x, 0);
    OW_ASSERT_EQ_INT(vp.y, 0);
    OW_ASSERT_EQ_INT(vp.w, 1920);
    OW_ASSERT_EQ_INT(vp.h, 1080);

    fov_43  = ow_visual_compute_fov_x(1.0471975f, 1920, 1080, 0);
    fov_169 = ow_visual_compute_fov_x(1.0471975f, 1920, 1080, 1);
    OW_ASSERT(fov_169 > fov_43 + 0.25f);

    /* 16-bit Bayer dithering check on a dark smooth gradient */
    ow_visual_preset_classic_sw(&mode_nodither);
    mode_nodither.width = 64; mode_nodither.height = 64; mode_nodither.dither_16bit = 0;
    mode_dither = mode_nodither;
    mode_dither.dither_16bit = 1;

    memset(&rcfg, 0, sizeof(rcfg));
    rcfg.visual = mode_nodither;
    rcfg.offscreen = 1;
    OW_ASSERT_EQ_INT(ow_renderer_create_gl3(&rcfg, &ren), 0);

    make_quad_screen(v, idx, 0.0f, 0.0f, 64.0f, 64.0f, 0.0f, 0.0f, 1.0f, 1.0f,
                     12u, 12u, 12u, 255u, 0.0f);
    v[1].rgba[0] = v[1].rgba[1] = v[1].rgba[2] = 44u;
    v[2].rgba[0] = v[2].rgba[1] = v[2].rgba[2] = 44u;

    memset(&st, 0, sizeof(st));
    st.texture_slot = -1;
    st.blend_mode = OW_BLEND_OPAQUE;
    st.is_screen_space = 1u;

    buf_a = (uint8_t *)malloc(64u * 64u * 4u);
    buf_b = (uint8_t *)malloc(64u * 64u * 4u);
    OW_ASSERT(buf_a != NULL && buf_b != NULL);

    ow_renderer_begin_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_draw_primitives(ren, v, 4u, idx, 6u, &st), 0);
    ow_renderer_end_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren, buf_a, 64, 64), 0);

    OW_ASSERT_EQ_INT(ow_renderer_set_visual_mode(ren, &mode_dither), 0);
    ow_renderer_begin_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_draw_primitives(ren, v, 4u, idx, 6u, &st), 0);
    ow_renderer_end_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren, buf_b, 64, 64), 0);

    for (i = 0; i < 64u * 64u; i++) {
        if (buf_a[i * 4u] != buf_b[i * 4u]) {
            diffs++;
        }
    }
    OW_ASSERT(diffs > 500u);

    free(buf_a);
    free(buf_b);
    ow_renderer_destroy(ren);
}

static void wr_le16s(uint8_t *p, int16_t v)
{
    uint16_t u = (uint16_t)v;
    p[0] = (uint8_t)(u & 0xFFu);
    p[1] = (uint8_t)((u >> 8) & 0xFFu);
}

static void test_2d_packets_rgb565_and_iv50_movie(void)
{
    ow_renderer_config rcfg;
    ow_renderer *ren = NULL;
    uint8_t pkt28[24];
    uint16_t hud565[64 * 64];
    uint8_t *buf;
    uint8_t p_quad[4], p_hud[4];
    int x, y;
    const char *game_dir = getenv("OW_TEST_GAME_DIR");

    memset(&rcfg, 0, sizeof(rcfg));
    ow_visual_preset_classic_d3d(&rcfg.visual);
    rcfg.visual.width = 64; rcfg.visual.height = 64;
    rcfg.offscreen = 1;
    OW_ASSERT_EQ_INT(ow_renderer_create_gl3(&rcfg, &ren), 0);

    /* Submit D3D 2D flat quad packet (kind 0x28, corner order 0,1,3,2, cyan). */
    memset(pkt28, 0, sizeof(pkt28));
    pkt28[4] = 0u; pkt28[5] = 220u; pkt28[6] = 220u; pkt28[7] = 0x28u;
    wr_le16s(pkt28 + 8,  20); wr_le16s(pkt28 + 10, 20);
    wr_le16s(pkt28 + 12, 60); wr_le16s(pkt28 + 14, 20);
    wr_le16s(pkt28 + 16, 20); wr_le16s(pkt28 + 18, 60);
    wr_le16s(pkt28 + 20, 60); wr_le16s(pkt28 + 22, 60);

    /* Upload RGB565 HUD overlay with transparent 0x0000 and yellow box (0xFFE0) in top-left. */
    memset(hud565, 0, sizeof(hud565));
    for (y = 2; y < 14; y++) {
        for (x = 2; x < 14; x++) {
            hud565[y * 64 + x] = 0xFFE0u;
        }
    }
    ow_renderer_upload_2d_rgb565(ren, hud565, 64, 64, 64 * 2, 1);

    ow_renderer_begin_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_submit_d3d_packet(ren, pkt28, sizeof(pkt28)), 0);
    ow_renderer_end_frame(ren);

    buf = (uint8_t *)malloc(64u * 64u * 4u);
    OW_ASSERT(buf != NULL);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren, buf, 64, 64), 0);

    pixel_at(buf, 64, 40, 40, p_quad);
    pixel_at(buf, 64, 8, 8, p_hud);
    OW_ASSERT(p_quad[0] < 10u && p_quad[1] > 200u && p_quad[2] > 200u);
    OW_ASSERT(p_hud[0] > 240u && p_hud[1] > 240u && p_hud[2] < 10u);

    /* Optional real IV50 AVI decode & composite when OW_TEST_GAME_DIR + FFmpeg present. */
    if (game_dir != NULL && game_dir[0] != '\0' && ow_movie_is_supported()) {
        ow_vfs *vfs = NULL;
        ow_movie *mov = NULL;
        ow_movie_info minfo;
        uint8_t *rgb24;
        uint64_t sum = 0u;
        size_t i;

        OW_ASSERT_EQ_INT(ow_vfs_mount(&vfs, game_dir, NULL), OW_VFS_OK);
        OW_ASSERT_EQ_INT(ow_movie_open_vfs(vfs, "MOVIES\\MIK01B.AVI", &mov), 0);
        OW_ASSERT_EQ_INT(ow_movie_get_info(mov, &minfo), 0);
        OW_ASSERT(minfo.width > 0 && minfo.height > 0);
        OW_ASSERT_STREQ(minfo.codec_name, "indeo5");

        rgb24 = (uint8_t *)malloc((size_t)minfo.width * (size_t)minfo.height * 3u);
        OW_ASSERT(rgb24 != NULL);
        OW_ASSERT_EQ_INT(ow_movie_next_frame_rgb24(mov, rgb24, (size_t)minfo.width * (size_t)minfo.height * 3u), 1);

        /* Composite decoded movie frame onto GL3 renderer and verify non-blank output. */
        ow_renderer_clear_2d_overlay(ren);
        ow_renderer_upload_movie_rgb24(ren, rgb24, minfo.width, minfo.height, 0, 0, 64, 64);
        ow_renderer_begin_frame(ren);
        ow_renderer_end_frame(ren);
        OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren, buf, 64, 64), 0);
        for (i = 0; i < 64u * 64u; i++) {
            sum += buf[i * 4u + 0u] + buf[i * 4u + 1u] + buf[i * 4u + 2u];
        }
        OW_ASSERT(sum > 0u);

        free(rgb24);
        ow_movie_close(mov);
        ow_vfs_unmount(vfs);
    } else {
        printf("SKIP IV50 MIK01B.AVI decode (OW_TEST_GAME_DIR unset or FFmpeg disabled)\n");
    }

    free(buf);
    ow_renderer_destroy(ren);
}

static void wr_le32_gl3(uint8_t *dst, uint32_t v)
{
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
    dst[2] = (uint8_t)((v >> 16) & 0xFFu);
    dst[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void wr_f32_gl3(uint8_t *dst, float f)
{
    uint32_t b = 0u;
    memcpy(&b, &f, sizeof(b));
    wr_le32_gl3(dst, b);
}

static void test_d3d_packet_0x2c_order_and_0x80_fog(void)
{
    ow_renderer_config rcfg;
    ow_renderer *ren = NULL;
    ow_p3_atmosphere atmo;
    const uint8_t fog_rgb[3] = { 20u, 40u, 220u };
    const uint8_t bg_rgb[3]  = { 0u, 0u, 0u };
    const float   fog_pwr[3] = { 1.0f, 1.0f, 1.0f };
    uint8_t white_tex[16 * 16 * 4];
    uint8_t pkt2c[0x2Cu];
    uint8_t pkt80[0x14 + 4 * 32];
    ow_decoded_packet dec;
    uint8_t *buf;
    uint8_t px[4];

    memset(white_tex, 255, sizeof(white_tex));
    memset(&rcfg, 0, sizeof(rcfg));
    ow_visual_preset_classic_d3d(&rcfg.visual);
    rcfg.visual.width = 64;
    rcfg.visual.height = 64;
    rcfg.offscreen = 1;
    OW_ASSERT_EQ_INT(ow_renderer_create_gl3(&rcfg, &ren), 0);
    OW_ASSERT_EQ_INT(ow_renderer_upload_texture_rgba(ren, 0u, white_tex, 16u, 16u, 0u, 0u), 0);

    /* 1. Kind 0x2C textured quad: vertices MUST be read sequentially 0,1,2,3
     *    (no bowtie 0,1,3,2 swap; only flat quad 0x28 swaps). Texture slot at +0x28. */
    memset(pkt2c, 0, sizeof(pkt2c));
    pkt2c[4] = 240u; pkt2c[5] = 80u; pkt2c[6] = 40u; pkt2c[7] = 0x2Cu;
    /* Clockwise quad (10,10)->(54,10)->(54,54)->(10,54) */
    wr_le16s(pkt2c + 8,  10); wr_le16s(pkt2c + 10, 10); pkt2c[12] = 0u;  pkt2c[13] = 0u;
    wr_le16s(pkt2c + 16, 54); wr_le16s(pkt2c + 18, 10); pkt2c[20] = 16u; pkt2c[21] = 0u;
    wr_le16s(pkt2c + 24, 54); wr_le16s(pkt2c + 26, 54); pkt2c[28] = 16u; pkt2c[29] = 16u;
    wr_le16s(pkt2c + 32, 10); wr_le16s(pkt2c + 34, 54); pkt2c[36] = 0u;  pkt2c[37] = 16u;
    wr_le32_gl3(pkt2c + 0x28u, 0u); /* texture slot 0 */

    OW_ASSERT_EQ_INT(ow_2d_decode_d3d_packet(pkt2c, (uint32_t)sizeof(pkt2c),
                                             ow_renderer_get_tex_cache(ren), 1, &dec), 1);
    OW_ASSERT_EQ_U32(dec.vcount, 4u);
    OW_ASSERT(fabsf(dec.verts[2].x - 54.0f) < 0.01f);
    OW_ASSERT(fabsf(dec.verts[2].y - 54.0f) < 0.01f);
    OW_ASSERT(fabsf(dec.verts[3].x - 10.0f) < 0.01f);
    OW_ASSERT(fabsf(dec.verts[3].y - 54.0f) < 0.01f);

    buf = (uint8_t *)malloc(64u * 64u * 4u);
    OW_ASSERT(buf != NULL);

    ow_renderer_begin_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_submit_d3d_packet(ren, pkt2c, (uint32_t)sizeof(pkt2c)), 0);
    ow_renderer_end_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren, buf, 64, 64), 0);

    /* All 4 interior quadrants must be solid orange (a bowtie swap leaves left/right empty). */
    pixel_at(buf, 64, 20, 32, px); OW_ASSERT(px[0] > 220u && px[1] > 60u && px[2] < 60u);
    pixel_at(buf, 64, 44, 32, px); OW_ASSERT(px[0] > 220u && px[1] > 60u && px[2] < 60u);
    pixel_at(buf, 64, 32, 20, px); OW_ASSERT(px[0] > 220u && px[1] > 60u && px[2] < 60u);
    pixel_at(buf, 64, 32, 44, px); OW_ASSERT(px[0] > 220u && px[1] > 60u && px[2] < 60u);

    /* 2. Kind 0x80 D3DTLVERTEX fog with real large d3d_fog_end (16000.0):
     *    specular alpha=0x40 => fog_frac=(255-64)/255=0.749 must NOT double-divide! */
    ow_atmosphere_build(&atmo, 1u, 2u, fog_rgb, bg_rgb, 16000.0f, 32000.0f, fog_pwr);
    ow_renderer_set_atmosphere(ren, &atmo);

    memset(pkt80, 0, sizeof(pkt80));
    pkt80[4] = 0x00u; /* untextured, bit6=0 => fog ENABLED */
    pkt80[6] = 4u;
    pkt80[7] = 0x80u;
    {
        static const float coords[4][2] = {
            { 8.0f, 8.0f }, { 56.0f, 8.0f }, { 56.0f, 56.0f }, { 8.0f, 56.0f }
        };
        uint32_t ci;
        for (ci = 0; ci < 4u; ci++) {
            uint8_t *vp = pkt80 + 0x14u + ci * 32u;
            wr_f32_gl3(vp + 0u,  coords[ci][0]);
            wr_f32_gl3(vp + 4u,  coords[ci][1]);
            wr_f32_gl3(vp + 8u,  0.5f);
            wr_f32_gl3(vp + 12u, 1.0f);
            wr_le32_gl3(vp + 16u, 0xFFFFFFFFu); /* white diffuse */
            wr_le32_gl3(vp + 20u, 0x40000000u); /* specular alpha=64 => 74.9% fog */
            wr_f32_gl3(vp + 24u, 0.0f);
            wr_f32_gl3(vp + 28u, 0.0f);
        }
    }

    ow_renderer_begin_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_submit_d3d_packet(ren, pkt80, (uint32_t)sizeof(pkt80)), 0);
    ow_renderer_end_frame(ren);
    OW_ASSERT_EQ_INT(ow_renderer_readback_rgba(ren, buf, 64, 64), 0);

    /* Expected mix(255, fog_rgb, 0.749) ~= (79, 94, 229). */
    pixel_at(buf, 64, 32, 32, px);
    OW_ASSERT(px[0] >= 65u && px[0] <= 95u);
    OW_ASSERT(px[1] >= 80u && px[1] <= 110u);
    OW_ASSERT(px[2] >= 215u && px[2] <= 245u);

    free(buf);
    ow_renderer_destroy(ren);
}

int main(void)
{
    OW_RUN_TEST(test_shaders_gl33_and_es30);
    OW_RUN_TEST(test_fog_sw_vs_d3d);
    OW_RUN_TEST(test_filter_flag80_nearest_vs_linear);
    OW_RUN_TEST(test_see_through_and_blend_modes);
    OW_RUN_TEST(test_dither_fov_and_viewport);
    OW_RUN_TEST(test_2d_packets_rgb565_and_iv50_movie);
    OW_RUN_TEST(test_d3d_packet_0x2c_order_and_0x80_fog);
    OW_TEST_FINISH("test_renderer_gl3");
}

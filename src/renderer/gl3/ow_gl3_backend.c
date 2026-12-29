#include "renderer/ow_renderer.h"
#include "renderer/ow_2d_layer.h"
#include "renderer/ow_tex_cache.h"
#include "renderer/gl3/ow_gl3_loader.h"
#include "renderer/gl3/ow_gl3_shaders.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct ow_gl3_tex_slot {
    OWGLuint gl_id;
    uint32_t orig_w;
    uint32_t orig_h;
    uint32_t active_w;
    uint32_t active_h;
    uint32_t see_through;
    uint32_t flag_80;
    int      is_hd;
    int      has_mipmaps;
} ow_gl3_tex_slot;

/* Internal GL3 vertex using pure GL_FLOAT attributes (avoids normalized
 * GL_UNSIGNED_BYTE vertex-attribute double-normalization bugs on some drivers,
 * e.g. 32-bit NVIDIA 621.40 OpenGL 3.3 Core). */
typedef struct ow_gl3_vertex {
    float x, y, z, w;
    float u, v;
    float r, g, b, a;
    float view_dist;
} ow_gl3_vertex;

typedef struct ow_gl3_draw_cmd {
    ow_draw_state    state;
    ow_p3_atmosphere atmo;
    float            mvp[16];
    uint32_t         first_index;
    uint32_t         index_count;
} ow_gl3_draw_cmd;

typedef struct ow_gl3_impl {
    ow_window         *win;
    ow_gl3_procs       gl;
    ow_tex_cache      *tex_cache;
    ow_visual_switches visual;
    ow_p3_atmosphere   atmo;
    float              mvp[16];
    int32_t            win_w;
    int32_t            win_h;
    int                offscreen;

    /* Programs & uniforms */
    OWGLuint scene_prog;
    OWGLint  u_mvp;
    OWGLint  u_viewport;
    OWGLint  u_is_screen_space;
    OWGLint  u_lamp;
    OWGLint  u_light;
    OWGLint  u_tex;
    OWGLint  u_use_tex;
    OWGLint  u_alpha_test;
    OWGLint  u_half_texel;
    OWGLint  u_tex_size;
    OWGLint  u_fog_enabled;
    OWGLint  u_fog_mode;
    OWGLint  u_fog_color;
    OWGLint  u_fog_range;
    OWGLint  u_sw_fog_factor;
    OWGLint  u_d3d_fog_end;
    OWGLint  u_dither_16bit;

    OWGLuint blit_prog;
    OWGLint  u_blit_tex;

    /* Dynamic streaming geometry VAO/VBO/EBO + per-frame staging arena */
    OWGLuint scene_vao;
    OWGLuint scene_vbo;
    OWGLuint scene_ebo;
    ow_gl3_vertex   *frame_verts;
    uint32_t         frame_vcount;
    uint32_t         frame_vcap;
    uint32_t        *frame_indices;
    uint32_t         frame_icount;
    uint32_t         frame_icap;
    ow_gl3_draw_cmd *frame_draws;
    uint32_t         frame_draw_count;
    uint32_t         frame_draw_cap;
    OWGLuint         dummy_white_tex;

    /* Quad VAO/VBO for blit/2D overlay/movie */
    OWGLuint quad_vao;
    OWGLuint quad_vbo;

    /* Internal FBO (+ optional MSAA draw FBO) */
    int32_t  fbo_w;
    int32_t  fbo_h;
    int32_t  fbo_msaa;
    int32_t  fbo_depth_bits;
    OWGLuint fbo_draw;
    OWGLuint rb_msaa_color;
    OWGLuint rb_msaa_depth;
    OWGLuint fbo_resolve;
    OWGLuint tex_resolve_color;
    OWGLuint rb_resolve_depth;

    /* Texture table (512 Outwars slots) */
    ow_gl3_tex_slot textures[OW_RENDERER_MAX_TEXTURES];

    /* 2D RGB565 HUD/menu overlay */
    OWGLuint overlay_2d_tex;
    int32_t  overlay_2d_w;
    int32_t  overlay_2d_h;
    int      overlay_2d_active;

    /* Movie RGB24 quad overlay */
    OWGLuint movie_tex;
    int32_t  movie_w;
    int32_t  movie_h;
    int32_t  movie_dst_x;
    int32_t  movie_dst_y;
    int32_t  movie_dst_w;
    int32_t  movie_dst_h;
    int      movie_active;
} ow_gl3_impl;

static void set_identity_mat4(float m[16])
{
    memset(m, 0, 16u * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

static OWGLuint compile_shader(const ow_gl3_procs *gl, OWGLenum type,
                               const char *preamble, const char *body,
                               char *err_buf, size_t err_cap)
{
    const OWGLchar *srcs[3];
    OWGLuint sh;
    OWGLint ok = 0;

    srcs[0] = preamble;
    srcs[1] = body == OW_GLSL_SCENE_FRAG_BODY ? OW_GLSL_FOOTPRINT : "";
    srcs[2] = body;

    sh = gl->CreateShader(type);
    if (sh == 0u) {
        return 0u;
    }
    gl->ShaderSource(sh, 3, srcs, NULL);
    gl->CompileShader(sh);
    gl->GetShaderiv(sh, OW_GL_COMPILE_STATUS, &ok);
    if (!ok) {
        if (err_buf != NULL && err_cap > 0u) {
            OWGLsizei out_len = 0;
            gl->GetShaderInfoLog(sh, (OWGLsizei)err_cap - 1, &out_len, err_buf);
            err_buf[(size_t)out_len < err_cap ? (size_t)out_len : err_cap - 1u] = '\0';
        }
        gl->DeleteShader(sh);
        return 0u;
    }
    return sh;
}

static OWGLuint link_program(const ow_gl3_procs *gl,
                             const char *preamble,
                             const char *vert_body, const char *frag_body,
                             char *err_buf, size_t err_cap)
{
    OWGLuint vs;
    OWGLuint fs;
    OWGLuint prog;
    OWGLint ok = 0;

    vs = compile_shader(gl, OW_GL_VERTEX_SHADER, preamble, vert_body, err_buf, err_cap);
    if (vs == 0u) {
        return 0u;
    }
    fs = compile_shader(gl, OW_GL_FRAGMENT_SHADER, preamble, frag_body, err_buf, err_cap);
    if (fs == 0u) {
        gl->DeleteShader(vs);
        return 0u;
    }

    prog = gl->CreateProgram();
    if (prog == 0u) {
        gl->DeleteShader(vs);
        gl->DeleteShader(fs);
        return 0u;
    }
    gl->AttachShader(prog, vs);
    gl->AttachShader(prog, fs);
    gl->LinkProgram(prog);
    gl->DeleteShader(vs);
    gl->DeleteShader(fs);

    gl->GetProgramiv(prog, OW_GL_LINK_STATUS, &ok);
    if (!ok) {
        if (err_buf != NULL && err_cap > 0u) {
            OWGLsizei out_len = 0;
            gl->GetProgramInfoLog(prog, (OWGLsizei)err_cap - 1, &out_len, err_buf);
            err_buf[(size_t)out_len < err_cap ? (size_t)out_len : err_cap - 1u] = '\0';
        }
        gl->DeleteProgram(prog);
        return 0u;
    }
    return prog;
}

int ow_gl3_validate_shaders_in_current_ctx(int is_es3, char *err_buf, size_t err_cap)
{
    ow_gl3_procs gl;
    const char *preamble = is_es3 ? OW_GLSL_PREAMBLE_ES30 : OW_GLSL_PREAMBLE_GL33;
    OWGLuint p_scene;
    OWGLuint p_blit;

    if (err_buf != NULL && err_cap > 0u) {
        err_buf[0] = '\0';
    }
    if (ow_gl3_load_procs(&gl) != 0) {
        if (err_buf != NULL && err_cap > 0u) {
            snprintf(err_buf, err_cap, "ow_gl3_load_procs failed");
        }
        return -1;
    }

    p_scene = link_program(&gl, preamble, OW_GLSL_SCENE_VERT_BODY, OW_GLSL_SCENE_FRAG_BODY,
                           err_buf, err_cap);
    if (p_scene == 0u) {
        return -1;
    }
    gl.DeleteProgram(p_scene);

    p_blit = link_program(&gl, preamble, OW_GLSL_BLIT_VERT_BODY, OW_GLSL_BLIT_FRAG_BODY,
                          err_buf, err_cap);
    if (p_blit == 0u) {
        return -1;
    }
    gl.DeleteProgram(p_blit);
    return 0;
}

static void destroy_fbos(ow_gl3_impl *s)
{
    if (s->fbo_draw != 0u) {
        s->gl.DeleteFramebuffers(1, &s->fbo_draw);
        s->fbo_draw = 0u;
    }
    if (s->rb_msaa_color != 0u) {
        s->gl.DeleteRenderbuffers(1, &s->rb_msaa_color);
        s->rb_msaa_color = 0u;
    }
    if (s->rb_msaa_depth != 0u) {
        s->gl.DeleteRenderbuffers(1, &s->rb_msaa_depth);
        s->rb_msaa_depth = 0u;
    }
    if (s->fbo_resolve != 0u) {
        s->gl.DeleteFramebuffers(1, &s->fbo_resolve);
        s->fbo_resolve = 0u;
    }
    if (s->tex_resolve_color != 0u) {
        s->gl.DeleteTextures(1, &s->tex_resolve_color);
        s->tex_resolve_color = 0u;
    }
    if (s->rb_resolve_depth != 0u) {
        s->gl.DeleteRenderbuffers(1, &s->rb_resolve_depth);
        s->rb_resolve_depth = 0u;
    }
    s->fbo_w = 0;
    s->fbo_h = 0;
    s->fbo_msaa = 0;
    s->fbo_depth_bits = 0;
}

static int rebuild_fbos(ow_gl3_impl *s)
{
    int32_t w = (s->visual.width > 0) ? s->visual.width : 640;
    int32_t h = (s->visual.height > 0) ? s->visual.height : 480;
    int32_t depth_bits = (s->visual.depth_bits >= 24) ? 24 : 16;
    OWGLenum depth_fmt = (depth_bits >= 24) ? OW_GL_DEPTH_COMPONENT24 : OW_GL_DEPTH_COMPONENT16;
    int32_t msaa = s->visual.msaa_samples;

    if (msaa > s->gl.max_msaa_samples) {
        msaa = s->gl.max_msaa_samples;
    }
    if (msaa < 2) {
        msaa = 0;
    }

    if (s->fbo_resolve != 0u && s->fbo_w == w && s->fbo_h == h &&
        s->fbo_msaa == msaa && s->fbo_depth_bits == depth_bits) {
        return 0;
    }

    destroy_fbos(s);

    /* Resolved single-sample RGBA8 color FBO */
    s->gl.GenFramebuffers(1, &s->fbo_resolve);
    s->gl.BindFramebuffer(OW_GL_FRAMEBUFFER, s->fbo_resolve);

    s->gl.GenTextures(1, &s->tex_resolve_color);
    s->gl.BindTexture(OW_GL_TEXTURE_2D, s->tex_resolve_color);
    s->gl.TexImage2D(OW_GL_TEXTURE_2D, 0, (OWGLint)OW_GL_RGBA8, w, h, 0,
                     OW_GL_RGBA, OW_GL_UNSIGNED_BYTE, NULL);
    s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_MIN_FILTER, (OWGLint)OW_GL_NEAREST);
    s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_MAG_FILTER, (OWGLint)OW_GL_NEAREST);
    s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_WRAP_S, (OWGLint)OW_GL_CLAMP_TO_EDGE);
    s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_WRAP_T, (OWGLint)OW_GL_CLAMP_TO_EDGE);
    s->gl.FramebufferTexture2D(OW_GL_FRAMEBUFFER, OW_GL_COLOR_ATTACHMENT0,
                               OW_GL_TEXTURE_2D, s->tex_resolve_color, 0);

    s->gl.GenRenderbuffers(1, &s->rb_resolve_depth);
    s->gl.BindRenderbuffer(OW_GL_RENDERBUFFER, s->rb_resolve_depth);
    s->gl.RenderbufferStorage(OW_GL_RENDERBUFFER, depth_fmt, w, h);
    s->gl.FramebufferRenderbuffer(OW_GL_FRAMEBUFFER, OW_GL_DEPTH_ATTACHMENT,
                                  OW_GL_RENDERBUFFER, s->rb_resolve_depth);

    if (s->gl.CheckFramebufferStatus(OW_GL_FRAMEBUFFER) != OW_GL_FRAMEBUFFER_COMPLETE) {
        destroy_fbos(s);
        return -1;
    }

    /* Optional MSAA draw FBO for Enhanced mode */
    if (msaa >= 2) {
        s->gl.GenFramebuffers(1, &s->fbo_draw);
        s->gl.BindFramebuffer(OW_GL_FRAMEBUFFER, s->fbo_draw);

        s->gl.GenRenderbuffers(1, &s->rb_msaa_color);
        s->gl.BindRenderbuffer(OW_GL_RENDERBUFFER, s->rb_msaa_color);
        s->gl.RenderbufferStorageMultisample(OW_GL_RENDERBUFFER, msaa, OW_GL_RGBA8, w, h);
        s->gl.FramebufferRenderbuffer(OW_GL_FRAMEBUFFER, OW_GL_COLOR_ATTACHMENT0,
                                      OW_GL_RENDERBUFFER, s->rb_msaa_color);

        s->gl.GenRenderbuffers(1, &s->rb_msaa_depth);
        s->gl.BindRenderbuffer(OW_GL_RENDERBUFFER, s->rb_msaa_depth);
        s->gl.RenderbufferStorageMultisample(OW_GL_RENDERBUFFER, msaa, depth_fmt, w, h);
        s->gl.FramebufferRenderbuffer(OW_GL_FRAMEBUFFER, OW_GL_DEPTH_ATTACHMENT,
                                      OW_GL_RENDERBUFFER, s->rb_msaa_depth);

        if (s->gl.CheckFramebufferStatus(OW_GL_FRAMEBUFFER) != OW_GL_FRAMEBUFFER_COMPLETE) {
            /* Graceful fallback to single-sample FBO if driver rejects MSAA config. */
            s->gl.DeleteFramebuffers(1, &s->fbo_draw);
            s->gl.DeleteRenderbuffers(1, &s->rb_msaa_color);
            s->gl.DeleteRenderbuffers(1, &s->rb_msaa_depth);
            s->fbo_draw = 0u;
            s->rb_msaa_color = 0u;
            s->rb_msaa_depth = 0u;
            msaa = 0;
        }
    }

    s->gl.BindTexture(OW_GL_TEXTURE_2D, 0u);
    s->gl.BindRenderbuffer(OW_GL_RENDERBUFFER, 0u);
    s->gl.BindFramebuffer(OW_GL_FRAMEBUFFER, 0u);
    s->fbo_w = w;
    s->fbo_h = h;
    s->fbo_msaa = msaa;
    s->fbo_depth_bits = depth_bits;
    return 0;
}

static void apply_texture_sampler(ow_gl3_impl *s, ow_gl3_tex_slot *ts, uint32_t wrap_uv)
{
    OWGLint min_f;
    OWGLint mag_f;
    OWGLint wrap = wrap_uv ? (OWGLint)OW_GL_REPEAT : (OWGLint)OW_GL_CLAMP_TO_EDGE;

    if (s->visual.filter_mode == OW_FILTER_NEAREST) {
        min_f = (OWGLint)OW_GL_NEAREST;
        mag_f = (OWGLint)OW_GL_NEAREST;
    } else if (s->visual.filter_mode == OW_FILTER_D3D_FLAG80) {
        if (ts->flag_80 != 0u) {
            min_f = (OWGLint)OW_GL_NEAREST;
            mag_f = (OWGLint)OW_GL_NEAREST;
        } else {
            min_f = (OWGLint)OW_GL_LINEAR;
            mag_f = (OWGLint)OW_GL_LINEAR;
        }
    } else {
        /* The fragment shader places the anisotropic samples. Each
         * individual lookup must be trilinear, even with explicit LOD. */
        if (!ts->has_mipmaps) {
            s->gl.GenerateMipmap(OW_GL_TEXTURE_2D);
            ts->has_mipmaps = 1;
        }
        min_f = (OWGLint)OW_GL_LINEAR_MIPMAP_LINEAR;
        mag_f = (OWGLint)OW_GL_LINEAR;
    }

    s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_MIN_FILTER, min_f);
    s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_MAG_FILTER, mag_f);
    s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_WRAP_S, wrap);
    s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_WRAP_T, wrap);
}

static int upload_resolved_texture(ow_gl3_impl *s, uint32_t slot, const ow_tex_resolved *res)
{
    ow_gl3_tex_slot *ts;

    if (slot >= OW_RENDERER_MAX_TEXTURES || res == NULL || res->rgba == NULL) {
        return -1;
    }
    (void)ow_window_make_current(s->win);

    ts = &s->textures[slot];
    if (ts->gl_id == 0u) {
        s->gl.GenTextures(1, &ts->gl_id);
    }
    s->gl.ActiveTexture(OW_GL_TEXTURE0);
    s->gl.BindTexture(OW_GL_TEXTURE_2D, ts->gl_id);
    s->gl.PixelStorei(OW_GL_UNPACK_ALIGNMENT, 1);
    s->gl.TexImage2D(OW_GL_TEXTURE_2D, 0, (OWGLint)OW_GL_RGBA8,
                     (OWGLsizei)res->width, (OWGLsizei)res->height, 0,
                     OW_GL_RGBA, OW_GL_UNSIGNED_BYTE, res->rgba);

    ts->orig_w      = res->orig_width;
    ts->orig_h      = res->orig_height;
    ts->active_w    = res->width;
    ts->active_h    = res->height;
    ts->see_through = res->see_through;
    ts->flag_80     = res->flag_80;
    ts->is_hd       = res->is_hd_replacement;
    ts->has_mipmaps = 0;

    if (s->visual.filter_mode == OW_FILTER_ANISO || ts->is_hd) {
        s->gl.GenerateMipmap(OW_GL_TEXTURE_2D);
        ts->has_mipmaps = 1;
    }
    apply_texture_sampler(s, ts, 1u);
    s->gl.BindTexture(OW_GL_TEXTURE_2D, 0u);
    return 0;
}

static void draw_textured_quad_ndc(ow_gl3_impl *s, OWGLuint tex_id,
                                   float x0, float y0, float x1, float y1,
                                   float v_top, float v_bottom,
                                   int alpha_blend)
{
    float quad[24];
    quad[0]  = x0; quad[1]  = y1; quad[2]  = 0.0f; quad[3]  = v_bottom;
    quad[4]  = x1; quad[5]  = y1; quad[6]  = 1.0f; quad[7]  = v_bottom;
    quad[8]  = x1; quad[9]  = y0; quad[10] = 1.0f; quad[11] = v_top;
    quad[12] = x0; quad[13] = y1; quad[14] = 0.0f; quad[15] = v_bottom;
    quad[16] = x1; quad[17] = y0; quad[18] = 1.0f; quad[19] = v_top;
    quad[20] = x0; quad[21] = y0; quad[22] = 0.0f; quad[23] = v_top;

    s->gl.Disable(OW_GL_DEPTH_TEST);
    s->gl.DepthMask(OW_GL_FALSE);
    if (alpha_blend) {
        s->gl.Enable(OW_GL_BLEND);
        s->gl.BlendFunc(OW_GL_SRC_ALPHA, OW_GL_ONE_MINUS_SRC_ALPHA);
    } else {
        s->gl.Disable(OW_GL_BLEND);
    }

    s->gl.UseProgram(s->blit_prog);
    s->gl.ActiveTexture(OW_GL_TEXTURE0);
    s->gl.BindTexture(OW_GL_TEXTURE_2D, tex_id);
    s->gl.Uniform1i(s->u_blit_tex, 0);

    s->gl.BindVertexArray(s->quad_vao);
    s->gl.BindBuffer(OW_GL_ARRAY_BUFFER, s->quad_vbo);
    s->gl.BufferData(OW_GL_ARRAY_BUFFER, (OWGLsizeiptr)sizeof(quad), quad, OW_GL_DYNAMIC_DRAW);
    s->gl.DrawArrays(OW_GL_TRIANGLES, 0, 6);
    s->gl.BindVertexArray(0u);
    s->gl.BindTexture(OW_GL_TEXTURE_2D, 0u);
}

/* ---------------------------------------------------------------------------
 * ow_renderer_vtbl methods
 * --------------------------------------------------------------------------- */

static void gl3_clear_textures(ow_renderer *r)
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;
    uint32_t i;

    (void)ow_window_make_current(s->win);
    for (i = 0; i < OW_RENDERER_MAX_TEXTURES; i++) {
        if (s->textures[i].gl_id != 0u) {
            s->gl.DeleteTextures(1, &s->textures[i].gl_id);
            s->textures[i].gl_id = 0u;
        }
    }
    memset(s->textures, 0, sizeof(s->textures));
    ow_tex_cache_clear(s->tex_cache);
}

static void gl3_destroy(ow_renderer *r)
{
    ow_gl3_impl *s;
    if (r == NULL) {
        return;
    }
    s = (ow_gl3_impl *)r->impl;
    if (s != NULL) {
        if (s->win != NULL) {
            (void)ow_window_make_current(s->win);
            gl3_clear_textures(r);
            if (s->overlay_2d_tex != 0u) {
                s->gl.DeleteTextures(1, &s->overlay_2d_tex);
            }
            if (s->movie_tex != 0u) {
                s->gl.DeleteTextures(1, &s->movie_tex);
            }
            if (s->dummy_white_tex != 0u) {
                s->gl.DeleteTextures(1, &s->dummy_white_tex);
            }
            destroy_fbos(s);
            if (s->scene_vao != 0u) s->gl.DeleteVertexArrays(1, &s->scene_vao);
            if (s->scene_vbo != 0u) s->gl.DeleteBuffers(1, &s->scene_vbo);
            if (s->scene_ebo != 0u) s->gl.DeleteBuffers(1, &s->scene_ebo);
            if (s->quad_vao  != 0u) s->gl.DeleteVertexArrays(1, &s->quad_vao);
            if (s->quad_vbo  != 0u) s->gl.DeleteBuffers(1, &s->quad_vbo);
            if (s->scene_prog != 0u) s->gl.DeleteProgram(s->scene_prog);
            if (s->blit_prog  != 0u) s->gl.DeleteProgram(s->blit_prog);
            ow_window_destroy(s->win);
        }
        free(s->frame_verts);
        free(s->frame_indices);
        free(s->frame_draws);
        ow_tex_cache_destroy(s->tex_cache);
        free(s);
    }
    free(r);
}

static int gl3_resize(ow_renderer *r, int32_t width, int32_t height)
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;
    if (width <= 0 || height <= 0) {
        return -1;
    }
    s->win_w = width;
    s->win_h = height;
    if (s->visual.preset == OW_VMODE_ENHANCED) {
        s->visual.width  = width;
        s->visual.height = height;
        (void)ow_window_make_current(s->win);
        return rebuild_fbos(s);
    }
    return 0;
}

static int gl3_set_visual_mode(ow_renderer *r, const ow_visual_switches *sw)
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;
    if (sw == NULL) {
        return -1;
    }
    s->visual = *sw;
    ow_tex_cache_set_hd_enabled(s->tex_cache, sw->hd_textures);
    (void)ow_window_make_current(s->win);
    return rebuild_fbos(s);
}

static void gl3_set_atmosphere(ow_renderer *r, const ow_p3_atmosphere *atmo)
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;
    if (atmo != NULL) {
        s->atmo = *atmo;
    }
}

static void gl3_set_view_proj(ow_renderer *r, const float mvp_col_major[16])
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;
    if (mvp_col_major != NULL) {
        memcpy(s->mvp, mvp_col_major, 16u * sizeof(float));
    }
}

static int gl3_upload_texture(ow_renderer *r, uint32_t slot, const ow_p3_tex_desc *tex)
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;
    ow_tex_resolved res;
    int rc;

    memset(&res, 0, sizeof(res));
    rc = ow_tex_cache_resolve(s->tex_cache, slot, tex, &res);
    if (rc != 0) {
        return rc;
    }
    rc = upload_resolved_texture(s, slot, &res);
    ow_tex_free(res.rgba);
    return rc;
}

static int gl3_upload_texture_rgba(ow_renderer *r, uint32_t slot,
                                   const uint8_t *rgba, uint32_t width, uint32_t height,
                                   uint32_t see_through, uint32_t flag_80)
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;
    ow_tex_resolved res;
    int rc;

    memset(&res, 0, sizeof(res));
    rc = ow_tex_cache_register_rgba(s->tex_cache, slot, rgba, width, height,
                                    see_through, flag_80, &res);
    if (rc != 0) {
        return rc;
    }
    rc = upload_resolved_texture(s, slot, &res);
    ow_tex_free(res.rgba);
    return rc;
}

static void gl3_begin_frame(ow_renderer *r)
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;
    OWGLuint target_fbo = (s->fbo_draw != 0u) ? s->fbo_draw : s->fbo_resolve;

    s->frame_vcount = 0u;
    s->frame_icount = 0u;
    s->frame_draw_count = 0u;

    (void)ow_window_make_current(s->win);
    s->gl.BindFramebuffer(OW_GL_FRAMEBUFFER, target_fbo);
    s->gl.Viewport(0, 0, s->fbo_w, s->fbo_h);
    s->gl.DepthMask(OW_GL_TRUE);
    s->gl.ClearColor((float)s->atmo.bg_rgb[0] / 255.0f,
                     (float)s->atmo.bg_rgb[1] / 255.0f,
                     (float)s->atmo.bg_rgb[2] / 255.0f,
                     1.0f);
    s->gl.Clear(OW_GL_COLOR_BUFFER_BIT | OW_GL_DEPTH_BUFFER_BIT);
}

static int gl3_draw_primitives(ow_renderer *r,
                               const ow_gpu_vertex *verts, uint32_t vcount,
                               const uint32_t *indices, uint32_t icount,
                               const ow_draw_state *state)
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;
    uint32_t base_v;
    uint32_t first_i;
    uint32_t k;
    ow_gl3_draw_cmd *cmd;

    if (verts == NULL || vcount == 0u || indices == NULL || icount == 0u || state == NULL) {
        return -1;
    }

    if (s->frame_vcount + vcount > s->frame_vcap) {
        uint32_t ncap = (s->frame_vcap == 0u) ? 4096u : s->frame_vcap;
        ow_gl3_vertex *nv;
        while (ncap < s->frame_vcount + vcount) {
            ncap *= 2u;
        }
        nv = (ow_gl3_vertex *)realloc(s->frame_verts, (size_t)ncap * sizeof(ow_gl3_vertex));
        if (nv == NULL) {
            return -1;
        }
        s->frame_verts = nv;
        s->frame_vcap = ncap;
    }

    if (s->frame_icount + icount > s->frame_icap) {
        uint32_t ncap = (s->frame_icap == 0u) ? 8192u : s->frame_icap;
        uint32_t *ni;
        while (ncap < s->frame_icount + icount) {
            ncap *= 2u;
        }
        ni = (uint32_t *)realloc(s->frame_indices, (size_t)ncap * sizeof(uint32_t));
        if (ni == NULL) {
            return -1;
        }
        s->frame_indices = ni;
        s->frame_icap = ncap;
    }

    if (s->frame_draw_count + 1u > s->frame_draw_cap) {
        uint32_t ncap = (s->frame_draw_cap == 0u) ? 256u : s->frame_draw_cap * 2u;
        ow_gl3_draw_cmd *nd = (ow_gl3_draw_cmd *)realloc(
            s->frame_draws, (size_t)ncap * sizeof(ow_gl3_draw_cmd));
        if (nd == NULL) {
            return -1;
        }
        s->frame_draws = nd;
        s->frame_draw_cap = ncap;
    }

    base_v = s->frame_vcount;
    first_i = s->frame_icount;

    for (k = 0; k < vcount; k++) {
        ow_gl3_vertex *dst = &s->frame_verts[base_v + k];
        const ow_gpu_vertex *src = &verts[k];
        dst->x         = src->x;
        dst->y         = src->y;
        dst->z         = src->z;
        dst->w         = src->w;
        dst->u         = src->u;
        dst->v         = src->v;
        dst->r         = (float)src->rgba[0] * (1.0f / 255.0f);
        dst->g         = (float)src->rgba[1] * (1.0f / 255.0f);
        dst->b         = (float)src->rgba[2] * (1.0f / 255.0f);
        dst->a         = (float)src->rgba[3] * (1.0f / 255.0f);
        dst->view_dist = src->view_dist;
    }
    for (k = 0; k < icount; k++) {
        s->frame_indices[first_i + k] = base_v + indices[k];
    }

    cmd = &s->frame_draws[s->frame_draw_count++];
    cmd->state = *state;
    cmd->atmo = s->atmo;
    memcpy(cmd->mvp, s->mvp, sizeof(cmd->mvp));
    cmd->first_index = first_i;
    cmd->index_count = icount;

    s->frame_vcount += vcount;
    s->frame_icount += icount;
    return 0;
}

static void gl3_flush_scene_draws(ow_gl3_impl *s)
{
    OWGLuint target_fbo;
    uint32_t i;

    if (s->frame_draw_count == 0u || s->frame_vcount == 0u || s->frame_icount == 0u) {
        return;
    }

    target_fbo = (s->fbo_draw != 0u) ? s->fbo_draw : s->fbo_resolve;
    s->gl.BindFramebuffer(OW_GL_FRAMEBUFFER, target_fbo);
    s->gl.Viewport(0, 0, s->fbo_w, s->fbo_h);

    s->gl.UseProgram(s->scene_prog);
    s->gl.Uniform2f(s->u_viewport, (float)s->fbo_w, (float)s->fbo_h);
    s->gl.Uniform1i(s->u_tex, 0);

    s->gl.BindVertexArray(s->scene_vao);
    s->gl.BindBuffer(OW_GL_ARRAY_BUFFER, s->scene_vbo);
    s->gl.BufferData(OW_GL_ARRAY_BUFFER,
                     (OWGLsizeiptr)((size_t)s->frame_vcount * sizeof(ow_gl3_vertex)),
                     s->frame_verts, OW_GL_DYNAMIC_DRAW);

    s->gl.BindBuffer(OW_GL_ELEMENT_ARRAY_BUFFER, s->scene_ebo);
    s->gl.BufferData(OW_GL_ELEMENT_ARRAY_BUFFER,
                     (OWGLsizeiptr)((size_t)s->frame_icount * sizeof(uint32_t)),
                     s->frame_indices, OW_GL_DYNAMIC_DRAW);

    for (i = 0; i < s->frame_draw_count; i++) {
        const ow_gl3_draw_cmd *cmd = &s->frame_draws[i];
        const ow_draw_state *state = &cmd->state;
        const ow_p3_atmosphere *atmo = &cmd->atmo;
        int use_tex = 0;
        int alpha_test = 0;
        int half_texel = 0;
        float tex_w = 1.0f;
        float tex_h = 1.0f;
        OWGLenum prim;

        s->gl.UniformMatrix4fv(s->u_mvp, 1, OW_GL_FALSE, cmd->mvp);
        s->gl.Uniform1i(s->u_is_screen_space, (OWGLint)state->is_screen_space);
        if (state->is_screen_space == OW_SPACE_PICTURE) {
            s->gl.Uniform3f(s->u_lamp, state->lamp[0], state->lamp[1], state->lamp[2]);
            s->gl.Uniform2f(s->u_light, state->lamp_inverse_reach, state->lamp_strength);
        }

        s->gl.ActiveTexture(OW_GL_TEXTURE0);
        if (state->texture_slot >= 0 && (uint32_t)state->texture_slot < OW_RENDERER_MAX_TEXTURES) {
            ow_gl3_tex_slot *ts = &s->textures[state->texture_slot];
            if (ts->gl_id != 0u) {
                use_tex = s->visual.filter_mode == OW_FILTER_ANISO ? 2 : 1;
                tex_w = (float)ts->active_w;
                tex_h = (float)ts->active_h;
                alpha_test = !state->mixed && (ts->see_through != 0u || state->blend_mode == OW_BLEND_ALPHA_KEY) ? 1 : 0;
                if (s->fbo_msaa > 1 && state->is_screen_space == OW_SPACE_PICTURE &&
                    state->blend_mode == OW_BLEND_ALPHA_KEY) alpha_test = ts->is_hd ? 3 : 2;
                half_texel = (s->visual.half_texel_uv != 0 && ts->flag_80 == 0u && !state->wrap_uv) ? 1 : 0;
                s->gl.BindTexture(OW_GL_TEXTURE_2D, ts->gl_id);
                apply_texture_sampler(s, ts, state->wrap_uv);
            }
        }
        if (!use_tex) {
            s->gl.BindTexture(OW_GL_TEXTURE_2D, s->dummy_white_tex);
        }

        s->gl.Uniform1i(s->u_use_tex, use_tex);
        s->gl.Uniform1i(s->u_alpha_test, alpha_test);
        s->gl.Uniform1i(s->u_half_texel, half_texel);
        s->gl.Uniform2f(s->u_tex_size, tex_w, tex_h);

        s->gl.Uniform1i(s->u_fog_enabled, (atmo->fog_enabled != 0u && state->fog_enabled != 0u) ? 1 : 0);
        s->gl.Uniform1i(s->u_fog_mode, state->is_screen_space == OW_SPACE_PICTURE ? 3 : s->visual.fog_mode);
        s->gl.Uniform3f(s->u_fog_color,
                        (float)atmo->fog_rgb[0] / 255.0f,
                        (float)atmo->fog_rgb[1] / 255.0f,
                        (float)atmo->fog_rgb[2] / 255.0f);
        s->gl.Uniform1f(s->u_fog_range, atmo->fog_range);
        s->gl.Uniform3f(s->u_sw_fog_factor,
                        atmo->sw_fog_factor[0],
                        atmo->sw_fog_factor[1],
                        atmo->sw_fog_factor[2]);
        s->gl.Uniform1f(s->u_d3d_fog_end, atmo->d3d_fog_end);
        s->gl.Uniform1i(s->u_dither_16bit, s->visual.dither_16bit ? 1 : 0);

        if (state->depth_test) {
            s->gl.Enable(OW_GL_DEPTH_TEST);
            s->gl.DepthFunc(OW_GL_LEQUAL);
        } else {
            s->gl.Disable(OW_GL_DEPTH_TEST);
        }
        s->gl.DepthMask(state->depth_write ? OW_GL_TRUE : OW_GL_FALSE);

        if (state->blend_mode == OW_BLEND_SEMI_TRANS) {
            s->gl.Enable(OW_GL_BLEND);
            s->gl.BlendFunc(OW_GL_SRC_ALPHA, OW_GL_ONE_MINUS_SRC_ALPHA);
        } else if (state->blend_mode == OW_BLEND_ADDITIVE) {
            s->gl.Enable(OW_GL_BLEND);
            s->gl.BlendFunc(OW_GL_SRC_ALPHA, OW_GL_ONE);
        } else {
            s->gl.Disable(OW_GL_BLEND);
        }

        if (alpha_test >= 2) s->gl.Enable(OW_GL_SAMPLE_ALPHA_TO_COVERAGE);
        prim = (state->primitive == OW_PRIM_LINES) ? OW_GL_LINES : OW_GL_TRIANGLES;
        s->gl.DrawElements(prim, (OWGLsizei)cmd->index_count, OW_GL_UNSIGNED_INT,
                           (const void *)(uintptr_t)((size_t)cmd->first_index * sizeof(uint32_t)));
        if (alpha_test >= 2) s->gl.Disable(OW_GL_SAMPLE_ALPHA_TO_COVERAGE);
    }

    s->gl.BindVertexArray(0u);
    s->gl.BindTexture(OW_GL_TEXTURE_2D, 0u);
    s->frame_vcount = 0u;
    s->frame_icount = 0u;
    s->frame_draw_count = 0u;
}

static int gl3_submit_d3d_packet(ow_renderer *r, const uint8_t *packet,
                                 uint32_t packet_bytes)
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;
    ow_decoded_packet dec;
    int rc = ow_2d_decode_d3d_packet(packet, packet_bytes, s->tex_cache,
                                     s->visual.half_texel_uv, &dec);
    if (rc <= 0) {
        return rc;
    }
    /* Kind 0x80 specular alpha encodes normalized [0..1] D3D fog fraction
     * (z / d3d_fog_end); rescale to world distance so scene fog shaders do not
     * divide by d3d_fog_end/fog_range a second time. */
    if (packet != NULL && packet_bytes >= 8u && (packet[7] & 0xFDu) == 0x80u) {
        float fog_scale = (s->atmo.d3d_fog_end > 0.001f)
                        ? s->atmo.d3d_fog_end
                        : ((s->atmo.fog_range > 0.001f) ? s->atmo.fog_range : 1.0f);
        uint32_t vi;
        for (vi = 0; vi < dec.vcount; vi++) {
            dec.verts[vi].view_dist *= fog_scale;
        }
    }
    return gl3_draw_primitives(r, dec.verts, dec.vcount, dec.indices, dec.icount, &dec.state);
}

static void gl3_upload_2d_rgb565(ow_renderer *r, const uint16_t *pixels,
                                 int32_t w, int32_t h, int32_t pitch_bytes,
                                 int32_t transparent_zero)
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;
    uint8_t *rgba;

    if (pixels == NULL || w <= 0 || h <= 0) {
        return;
    }
    rgba = (uint8_t *)malloc((size_t)w * (size_t)h * 4u);
    if (rgba == NULL) {
        return;
    }
    ow_2d_convert_rgb565_to_rgba(pixels, w, h, pitch_bytes, transparent_zero, rgba);

    (void)ow_window_make_current(s->win);
    if (s->overlay_2d_tex == 0u) {
        s->gl.GenTextures(1, &s->overlay_2d_tex);
    }
    s->gl.ActiveTexture(OW_GL_TEXTURE0);
    s->gl.BindTexture(OW_GL_TEXTURE_2D, s->overlay_2d_tex);
    s->gl.PixelStorei(OW_GL_UNPACK_ALIGNMENT, 1);
    s->gl.TexImage2D(OW_GL_TEXTURE_2D, 0, (OWGLint)OW_GL_RGBA8, w, h, 0,
                     OW_GL_RGBA, OW_GL_UNSIGNED_BYTE, rgba);
    {
        OWGLint filter = (s->visual.preset == OW_VMODE_ENHANCED && (s->fbo_w % w || s->fbo_h % h))
                         ? (OWGLint)OW_GL_LINEAR : (OWGLint)OW_GL_NEAREST;
        s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_MIN_FILTER, filter);
        s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_MAG_FILTER, filter);
    }
    s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_WRAP_S, (OWGLint)OW_GL_CLAMP_TO_EDGE);
    s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_WRAP_T, (OWGLint)OW_GL_CLAMP_TO_EDGE);
    s->gl.BindTexture(OW_GL_TEXTURE_2D, 0u);

    free(rgba);
    s->overlay_2d_w = w;
    s->overlay_2d_h = h;
    s->overlay_2d_active = 1;
}

static void gl3_clear_2d_overlay(ow_renderer *r)
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;
    s->overlay_2d_active = 0;
}

static void gl3_upload_movie_rgb24(ow_renderer *r, const uint8_t *rgb24,
                                   int32_t w, int32_t h,
                                   int32_t dst_x, int32_t dst_y,
                                   int32_t dst_w, int32_t dst_h)
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;
    uint8_t *rgba;

    if (rgb24 == NULL || w <= 0 || h <= 0) {
        return;
    }
    rgba = (uint8_t *)malloc((size_t)w * (size_t)h * 4u);
    if (rgba == NULL) {
        return;
    }
    ow_2d_convert_rgb24_to_rgba(rgb24, w, h, rgba);

    (void)ow_window_make_current(s->win);
    if (s->movie_tex == 0u) {
        s->gl.GenTextures(1, &s->movie_tex);
    }
    s->gl.ActiveTexture(OW_GL_TEXTURE0);
    s->gl.BindTexture(OW_GL_TEXTURE_2D, s->movie_tex);
    s->gl.PixelStorei(OW_GL_UNPACK_ALIGNMENT, 1);
    s->gl.TexImage2D(OW_GL_TEXTURE_2D, 0, (OWGLint)OW_GL_RGBA8, w, h, 0,
                     OW_GL_RGBA, OW_GL_UNSIGNED_BYTE, rgba);
    s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_MIN_FILTER, (OWGLint)OW_GL_LINEAR);
    s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_MAG_FILTER, (OWGLint)OW_GL_LINEAR);
    s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_WRAP_S, (OWGLint)OW_GL_CLAMP_TO_EDGE);
    s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_WRAP_T, (OWGLint)OW_GL_CLAMP_TO_EDGE);
    s->gl.BindTexture(OW_GL_TEXTURE_2D, 0u);

    free(rgba);
    s->movie_w = w;
    s->movie_h = h;
    s->movie_dst_x = dst_x;
    s->movie_dst_y = dst_y;
    s->movie_dst_w = (dst_w > 0) ? dst_w : s->fbo_w;
    s->movie_dst_h = (dst_h > 0) ? dst_h : s->fbo_h;
    s->movie_active = 1;
}

static void gl3_clear_movie_overlay(ow_renderer *r)
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;
    s->movie_active = 0;
}

static void gl3_end_frame(ow_renderer *r)
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;

    (void)ow_window_make_current(s->win);

    /* Flush all batched scene geometry with a single VBO/EBO upload per frame. */
    gl3_flush_scene_draws(s);

    /* Resolve MSAA FBO into single-sample resolve FBO if active. */
    if (s->fbo_draw != 0u) {
        s->gl.BindFramebuffer(OW_GL_READ_FRAMEBUFFER, s->fbo_draw);
        s->gl.BindFramebuffer(OW_GL_DRAW_FRAMEBUFFER, s->fbo_resolve);
        s->gl.BlitFramebuffer(0, 0, s->fbo_w, s->fbo_h,
                              0, 0, s->fbo_w, s->fbo_h,
                              OW_GL_COLOR_BUFFER_BIT, OW_GL_NEAREST);
    }

    /* Composite 2D RGB565 overlay & movie frames into resolved FBO. */
    s->gl.BindFramebuffer(OW_GL_FRAMEBUFFER, s->fbo_resolve);
    s->gl.Viewport(0, 0, s->fbo_w, s->fbo_h);

    if (s->overlay_2d_active && s->overlay_2d_tex != 0u) {
        /* Top-down uploaded texture: v=0 at top (y=+1), v=1 at bottom (y=-1). */
        draw_textured_quad_ndc(s, s->overlay_2d_tex, -1.0f, 1.0f, 1.0f, -1.0f, 0.0f, 1.0f, 1);
    }

    if (s->movie_active && s->movie_tex != 0u) {
        float fw = (float)s->fbo_w;
        float fh = (float)s->fbo_h;
        float x0 = ((float)s->movie_dst_x / fw) * 2.0f - 1.0f;
        float x1 = ((float)(s->movie_dst_x + s->movie_dst_w) / fw) * 2.0f - 1.0f;
        float y0 = 1.0f - ((float)s->movie_dst_y / fh) * 2.0f;
        float y1 = 1.0f - ((float)(s->movie_dst_y + s->movie_dst_h) / fh) * 2.0f;
        draw_textured_quad_ndc(s, s->movie_tex, x0, y0, x1, y1, 0.0f, 1.0f, 0);
    }

    /* Blit resolved FBO to window default framebuffer (4:3 integer scale in Classic). */
    if (!s->offscreen) {
        ow_viewport_rect vp;
        int classic = (s->visual.preset != OW_VMODE_ENHANCED);
        int32_t cur_w = s->win_w;
        int32_t cur_h = s->win_h;
        ow_window_get_size(s->win, &cur_w, &cur_h);
        ow_window_compute_viewport(cur_w, cur_h, s->fbo_w, s->fbo_h,
                                   classic, classic, &vp);

        s->gl.BindFramebuffer(OW_GL_FRAMEBUFFER, 0u);
        s->gl.Viewport(0, 0, cur_w, cur_h);
        s->gl.ClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        s->gl.Clear(OW_GL_COLOR_BUFFER_BIT);

        s->gl.Viewport(vp.x, vp.y, vp.w, vp.h);
        /* FBO color texture is GL bottom-up: v=1 at top (y=+1), v=0 at bottom (y=-1). */
        draw_textured_quad_ndc(s, s->tex_resolve_color, -1.0f, 1.0f, 1.0f, -1.0f, 1.0f, 0.0f, 0);
    }
}

static void gl3_present(ow_renderer *r)
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;
    if (!s->offscreen) {
        ow_window_swap(s->win);
    }
}

static int gl3_readback_rgba(ow_renderer *r, uint8_t *dst_rgba, int32_t w, int32_t h)
{
    ow_gl3_impl *s = (ow_gl3_impl *)r->impl;
    uint8_t *tmp;
    int32_t y;
    size_t row_bytes;

    if (dst_rgba == NULL || w != s->fbo_w || h != s->fbo_h) {
        return -1;
    }

    row_bytes = (size_t)w * 4u;
    tmp = (uint8_t *)malloc(row_bytes * (size_t)h);
    if (tmp == NULL) {
        return -1;
    }

    (void)ow_window_make_current(s->win);
    s->gl.BindFramebuffer(OW_GL_FRAMEBUFFER, s->fbo_resolve);
    s->gl.PixelStorei(OW_GL_PACK_ALIGNMENT, 1);
    s->gl.ReadPixels(0, 0, w, h, OW_GL_RGBA, OW_GL_UNSIGNED_BYTE, tmp);

    /* Flip bottom-up OpenGL FBO rows to top-down image order. */
    for (y = 0; y < h; y++) {
        memcpy(dst_rgba + (size_t)y * row_bytes,
               tmp + (size_t)(h - 1 - y) * row_bytes,
               row_bytes);
    }
    free(tmp);
    return 0;
}

static const ow_tex_cache *gl3_get_tex_cache(const ow_renderer *r)
{
    const ow_gl3_impl *s = (const ow_gl3_impl *)r->impl;
    return s->tex_cache;
}

static const ow_renderer_vtbl ow_gl3_vtbl = {
    "opengl33",
    gl3_destroy,
    gl3_resize,
    gl3_set_visual_mode,
    gl3_set_atmosphere,
    gl3_set_view_proj,
    gl3_upload_texture,
    gl3_upload_texture_rgba,
    gl3_clear_textures,
    gl3_begin_frame,
    gl3_draw_primitives,
    gl3_submit_d3d_packet,
    gl3_upload_2d_rgb565,
    gl3_clear_2d_overlay,
    gl3_upload_movie_rgb24,
    gl3_clear_movie_overlay,
    gl3_end_frame,
    gl3_present,
    gl3_readback_rgba,
    gl3_get_tex_cache
};

int ow_renderer_create_gl3(const ow_renderer_config *cfg, ow_renderer **out_ren)
{
    ow_renderer *ren;
    ow_gl3_impl *s;
    ow_window_config wcfg;
    char err_log[512];
    const char *preamble;

    if (cfg == NULL || out_ren == NULL) {
        return -1;
    }
    *out_ren = NULL;

    ren = (ow_renderer *)calloc(1u, sizeof(ow_renderer));
    s   = (ow_gl3_impl *)calloc(1u, sizeof(ow_gl3_impl));
    if (ren == NULL || s == NULL) {
        free(ren);
        free(s);
        return -1;
    }
    ren->vtbl = &ow_gl3_vtbl;
    ren->impl = s;

    s->visual    = cfg->visual;
    s->offscreen = cfg->offscreen ? 1 : 0;
    s->win_w     = (cfg->window_w > 0) ? cfg->window_w : ((cfg->visual.width > 0) ? cfg->visual.width : 640);
    s->win_h     = (cfg->window_h > 0) ? cfg->window_h : ((cfg->visual.height > 0) ? cfg->visual.height : 480);
    set_identity_mat4(s->mvp);
    ow_atmosphere_build(&s->atmo, 0u, 2u, NULL, NULL, 1000.0f, 1000.0f, NULL);

    s->tex_cache = ow_tex_cache_create(cfg->tex_dump_dir, cfg->tex_pack_dir,
                                       cfg->visual.hd_textures);
    if (s->tex_cache == NULL) {
        gl3_destroy(ren);
        return -1;
    }

    memset(&wcfg, 0, sizeof(wcfg));
    wcfg.title    = (cfg->title != NULL) ? cfg->title : "OpenOutwars (GL3)";
    wcfg.width    = s->win_w;
    wcfg.height   = s->win_h;
    wcfg.flags    = OW_WIN_FLAG_OPENGL | (s->offscreen ? OW_WIN_FLAG_HIDDEN : OW_WIN_FLAG_RESIZABLE);
    wcfg.gl_major = 3;
    wcfg.gl_minor = 3;

    if (ow_window_create(&wcfg, &s->win) != 0) {
        gl3_destroy(ren);
        return -1;
    }
    if (ow_gl3_load_procs(&s->gl) != 0) {
        gl3_destroy(ren);
        return -1;
    }

    preamble = ow_window_is_gles(s->win) ? OW_GLSL_PREAMBLE_ES30 : OW_GLSL_PREAMBLE_GL33;
    err_log[0] = '\0';
    s->scene_prog = link_program(&s->gl, preamble,
                                 OW_GLSL_SCENE_VERT_BODY, OW_GLSL_SCENE_FRAG_BODY,
                                 err_log, sizeof(err_log));
    if (s->scene_prog == 0u) {
        fprintf(stderr, "ow_gl3: scene shader link failed: %s\n", err_log);
        gl3_destroy(ren);
        return -1;
    }

    s->blit_prog = link_program(&s->gl, preamble,
                                OW_GLSL_BLIT_VERT_BODY, OW_GLSL_BLIT_FRAG_BODY,
                                err_log, sizeof(err_log));
    if (s->blit_prog == 0u) {
        fprintf(stderr, "ow_gl3: blit shader link failed: %s\n", err_log);
        gl3_destroy(ren);
        return -1;
    }

    /* Cache uniform locations. */
    s->u_mvp             = s->gl.GetUniformLocation(s->scene_prog, "u_mvp");
    s->u_viewport        = s->gl.GetUniformLocation(s->scene_prog, "u_viewport");
    s->u_is_screen_space = s->gl.GetUniformLocation(s->scene_prog, "u_is_screen_space");
    s->u_lamp = s->gl.GetUniformLocation(s->scene_prog, "u_lamp");
    s->u_light = s->gl.GetUniformLocation(s->scene_prog, "u_light");
    s->u_tex             = s->gl.GetUniformLocation(s->scene_prog, "u_tex");
    s->u_use_tex         = s->gl.GetUniformLocation(s->scene_prog, "u_use_tex");
    s->u_alpha_test      = s->gl.GetUniformLocation(s->scene_prog, "u_alpha_test");
    s->u_half_texel      = s->gl.GetUniformLocation(s->scene_prog, "u_half_texel");
    s->u_tex_size        = s->gl.GetUniformLocation(s->scene_prog, "u_tex_size");
    s->u_fog_enabled     = s->gl.GetUniformLocation(s->scene_prog, "u_fog_enabled");
    s->u_fog_mode        = s->gl.GetUniformLocation(s->scene_prog, "u_fog_mode");
    s->u_fog_color       = s->gl.GetUniformLocation(s->scene_prog, "u_fog_color");
    s->u_fog_range       = s->gl.GetUniformLocation(s->scene_prog, "u_fog_range");
    s->u_sw_fog_factor   = s->gl.GetUniformLocation(s->scene_prog, "u_sw_fog_factor");
    s->u_d3d_fog_end     = s->gl.GetUniformLocation(s->scene_prog, "u_d3d_fog_end");
    s->u_dither_16bit    = s->gl.GetUniformLocation(s->scene_prog, "u_dither_16bit");
    s->u_blit_tex        = s->gl.GetUniformLocation(s->blit_prog,  "u_tex");

    /* Scene VAO/VBO/EBO */
    s->gl.GenVertexArrays(1, &s->scene_vao);
    s->gl.GenBuffers(1, &s->scene_vbo);
    s->gl.GenBuffers(1, &s->scene_ebo);
    s->gl.BindVertexArray(s->scene_vao);
    s->gl.BindBuffer(OW_GL_ARRAY_BUFFER, s->scene_vbo);
    s->gl.BindBuffer(OW_GL_ELEMENT_ARRAY_BUFFER, s->scene_ebo);
    s->gl.EnableVertexAttribArray(0u);
    s->gl.VertexAttribPointer(0u, 4, OW_GL_FLOAT, OW_GL_FALSE,
                              (OWGLsizei)sizeof(ow_gl3_vertex),
                              (const void *)offsetof(ow_gl3_vertex, x));
    s->gl.EnableVertexAttribArray(1u);
    s->gl.VertexAttribPointer(1u, 2, OW_GL_FLOAT, OW_GL_FALSE,
                              (OWGLsizei)sizeof(ow_gl3_vertex),
                              (const void *)offsetof(ow_gl3_vertex, u));
    s->gl.EnableVertexAttribArray(2u);
    s->gl.VertexAttribPointer(2u, 4, OW_GL_FLOAT, OW_GL_FALSE,
                              (OWGLsizei)sizeof(ow_gl3_vertex),
                              (const void *)offsetof(ow_gl3_vertex, r));
    s->gl.EnableVertexAttribArray(3u);
    s->gl.VertexAttribPointer(3u, 1, OW_GL_FLOAT, OW_GL_FALSE,
                              (OWGLsizei)sizeof(ow_gl3_vertex),
                              (const void *)offsetof(ow_gl3_vertex, view_dist));
    s->gl.BindVertexArray(0u);

    /* Quad VAO/VBO */
    s->gl.GenVertexArrays(1, &s->quad_vao);
    s->gl.GenBuffers(1, &s->quad_vbo);
    s->gl.BindVertexArray(s->quad_vao);
    s->gl.BindBuffer(OW_GL_ARRAY_BUFFER, s->quad_vbo);
    s->gl.EnableVertexAttribArray(0u);
    s->gl.VertexAttribPointer(0u, 2, OW_GL_FLOAT, OW_GL_FALSE,
                              (OWGLsizei)(4u * sizeof(float)), (const void *)0);
    s->gl.EnableVertexAttribArray(1u);
    s->gl.VertexAttribPointer(1u, 2, OW_GL_FLOAT, OW_GL_FALSE,
                              (OWGLsizei)(4u * sizeof(float)),
                              (const void *)(2u * sizeof(float)));
    s->gl.BindVertexArray(0u);

    /* 1x1 white fallback texture so GL_TEXTURE0 is always bound to a complete texture. */
    {
        static const uint8_t white_px[4] = { 255u, 255u, 255u, 255u };
        s->gl.GenTextures(1, &s->dummy_white_tex);
        s->gl.ActiveTexture(OW_GL_TEXTURE0);
        s->gl.BindTexture(OW_GL_TEXTURE_2D, s->dummy_white_tex);
        s->gl.PixelStorei(OW_GL_UNPACK_ALIGNMENT, 1);
        s->gl.TexImage2D(OW_GL_TEXTURE_2D, 0, (OWGLint)OW_GL_RGBA8, 1, 1, 0,
                         OW_GL_RGBA, OW_GL_UNSIGNED_BYTE, white_px);
        s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_MIN_FILTER, (OWGLint)OW_GL_NEAREST);
        s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_MAG_FILTER, (OWGLint)OW_GL_NEAREST);
        s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_WRAP_S, (OWGLint)OW_GL_CLAMP_TO_EDGE);
        s->gl.TexParameteri(OW_GL_TEXTURE_2D, OW_GL_TEXTURE_WRAP_T, (OWGLint)OW_GL_CLAMP_TO_EDGE);
        s->gl.BindTexture(OW_GL_TEXTURE_2D, 0u);
    }

    if (rebuild_fbos(s) != 0) {
        gl3_destroy(ren);
        return -1;
    }

    /* Prime scene_prog/scene_vao pipeline state with a 1-triangle warmup draw
     * (prevents cold-start varying interpolation bugs on 32-bit NVIDIA GL 3.3
     * Core drivers when the first real frame mixes textured and untextured
     * perspective draws). */
    {
        static const ow_gpu_vertex warm_verts[3] = {
            { 0.0f, 0.0f, 0.5f, 1.0f, 0.0f, 0.0f, { 255u, 255u, 255u, 255u }, 0.0f },
            { 1.0f, 0.0f, 0.5f, 1.0f, 1.0f, 0.0f, { 255u, 255u, 255u, 255u }, 0.0f },
            { 0.0f, 1.0f, 0.5f, 1.0f, 0.0f, 1.0f, { 255u, 255u, 255u, 255u }, 0.0f }
        };
        static const uint32_t warm_idx[3] = { 0u, 1u, 2u };
        ow_draw_state warm_st;
        memset(&warm_st, 0, sizeof(warm_st));
        warm_st.texture_slot    = -1;
        warm_st.blend_mode      = OW_BLEND_OPAQUE;
        warm_st.is_screen_space = 1u;
        gl3_begin_frame(ren);
        (void)gl3_draw_primitives(ren, warm_verts, 3u, warm_idx, 3u, &warm_st);
        gl3_flush_scene_draws(s);
        s->gl.BindFramebuffer(OW_GL_FRAMEBUFFER, 0u);
    }

    *out_ren = ren;
    return 0;
}

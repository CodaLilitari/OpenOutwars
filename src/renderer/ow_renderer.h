#ifndef OW_RENDERER_H
#define OW_RENDERER_H

#include "phase3/ow_phase3_abi.h"
#include "platform/ow_platform.h"
#include "renderer/ow_visual_mode.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_RENDERER_MAX_TEXTURES 512u

typedef struct ow_renderer ow_renderer;
typedef struct ow_tex_cache ow_tex_cache;

/* Blend modes aligned with outwars.exe Direct3D blend state table (0x4F0DEC). */
typedef enum ow_blend_mode {
    OW_BLEND_SEMI_TRANS = 0, /* alpha 0x80 / 0x64 semi-transparent */
    OW_BLEND_ADDITIVE   = 1, /* src + dst additive */
    OW_BLEND_OPAQUE     = 3, /* opaque solid */
    OW_BLEND_ALPHA_KEY  = 4  /* colour-key / see-through alpha test */
} ow_blend_mode;

typedef enum ow_primitive_type {
    OW_PRIM_TRIANGLES = 0,
    OW_PRIM_LINES     = 1
} ow_primitive_type;

/* In a collected picture XYZ are the floating point camera coordinates,
 * W is the polygon's order in [0,1], and view_dist is the fraction of the
 * local fog range. The projection preserves Z as clip W for correct UVs. */
#define OW_SPACE_PICTURE 2u
#define OW_TEX_KEY_INDEX_255 2u
/* With the above or alone: the dots as the original's card has them */
#define OW_TEX_CARD 4u

/* Unified vertex submitted to both OpenGL 3.3 Core (3B) and SDL3 GPU (3E). */
typedef struct ow_gpu_vertex {
    float   x, y, z, w;   /* world XYZ1 (is_screen_space==0) or screen XY, Z, RHW */
    float   u, v;         /* normalized UVs (repeat > 1.0 permitted) */
    uint8_t rgba[4];      /* diffuse RGBA8888 */
    float   view_dist;    /* eye-space distance for SW/D3D fog evaluation */
} ow_gpu_vertex;

typedef struct ow_draw_state {
    int32_t  texture_slot;    /* -1 = untextured, else 0..511 */
    uint32_t blend_mode;      /* ow_blend_mode */
    uint32_t fog_enabled;     /* 1 = obey atmosphere fog, 0 = bypass fog */
    uint32_t is_screen_space; /* 0 = world, 1 = pixels, 2 = OW_SPACE_PICTURE */
    uint32_t primitive;       /* ow_primitive_type */
    uint32_t wrap_uv;         /* 1 = GL_REPEAT, 0 = GL_CLAMP_TO_EDGE */
    uint32_t depth_test;      /* 1 = enable depth test, 0 = disable (2D/HUD) */
    uint32_t depth_write;     /* 1 = write depth buffer */
    uint32_t mixed;           /* 1 = the alpha of a texture blends, and nothing is cut out by it */
    float    lamp[3];         /* picture space origin */
    float    lamp_inverse_reach;
    float    lamp_strength;   /* bright / 4096 */
} ow_draw_state;

typedef struct ow_renderer_config {
    ow_visual_switches visual;
    int32_t            offscreen;      /* 1 = hidden/headless FBO target */
    int32_t            window_w;       /* output window width (0 = visual.width) */
    int32_t            window_h;       /* output window height (0 = visual.height) */
    const char        *title;          /* optional window title */
    const char        *tex_dump_dir;   /* optional <sha256>.png dump dir */
    const char        *tex_pack_dir;   /* optional <sha256>.png HD replacement dir */
} ow_renderer_config;

/* Backend-agnostic vtable (shared by GL3 Core in 3B and SDL3 GPU in 3E). */
typedef struct ow_renderer_vtbl {
    const char *backend_name;

    void (*destroy)(ow_renderer *r);
    int  (*resize)(ow_renderer *r, int32_t width, int32_t height);
    int  (*set_visual_mode)(ow_renderer *r, const ow_visual_switches *sw);
    void (*set_atmosphere)(ow_renderer *r, const ow_p3_atmosphere *atmo);
    void (*set_view_proj)(ow_renderer *r, const float mvp_col_major[16]);

    int  (*upload_texture)(ow_renderer *r, uint32_t slot, const ow_p3_tex_desc *tex);
    int  (*upload_texture_rgba)(ow_renderer *r, uint32_t slot,
                                const uint8_t *rgba, uint32_t width, uint32_t height,
                                uint32_t see_through, uint32_t flag_80);
    void (*clear_textures)(ow_renderer *r);

    void (*begin_frame)(ow_renderer *r);
    int  (*draw_primitives)(ow_renderer *r,
                            const ow_gpu_vertex *verts, uint32_t vcount,
                            const uint32_t *indices, uint32_t icount,
                            const ow_draw_state *state);
    int  (*submit_d3d_packet)(ow_renderer *r, const uint8_t *packet,
                              uint32_t packet_bytes);

    void (*upload_2d_rgb565)(ow_renderer *r, const uint16_t *pixels,
                             int32_t w, int32_t h, int32_t pitch_bytes,
                             int32_t transparent_zero);
    void (*clear_2d_overlay)(ow_renderer *r);
    void (*upload_movie_rgb24)(ow_renderer *r, const uint8_t *rgb24,
                               int32_t w, int32_t h,
                               int32_t dst_x, int32_t dst_y,
                               int32_t dst_w, int32_t dst_h);
    void (*clear_movie_overlay)(ow_renderer *r);

    void (*end_frame)(ow_renderer *r);
    void (*present)(ow_renderer *r);
    int  (*readback_rgba)(ow_renderer *r, uint8_t *dst_rgba, int32_t w, int32_t h);

    const ow_tex_cache *(*get_tex_cache)(const ow_renderer *r);
} ow_renderer_vtbl;

struct ow_renderer {
    const ow_renderer_vtbl *vtbl;
    void                   *impl;
};

/* OpenGL 3.3 Core backend (strict ES 3.0 / WebGL 2 shader subset). */
int ow_renderer_create_gl3(const ow_renderer_config *cfg, ow_renderer **out_ren);

/* SDL3 GPU API backend (Vulkan SPIR-V / Direct3D 12 DXIL / Metal MSL). */
int ow_renderer_create_sdl3gpu(const ow_renderer_config *cfg, ow_renderer **out_ren);

/* Inline dispatch helpers over ow_renderer_vtbl. */
static inline void ow_renderer_destroy(ow_renderer *r)
{
    if (r != NULL && r->vtbl != NULL && r->vtbl->destroy != NULL) {
        r->vtbl->destroy(r);
    }
}

static inline int ow_renderer_resize(ow_renderer *r, int32_t w, int32_t h)
{
    return (r != NULL && r->vtbl->resize != NULL) ? r->vtbl->resize(r, w, h) : -1;
}

static inline int ow_renderer_set_visual_mode(ow_renderer *r, const ow_visual_switches *sw)
{
    return (r != NULL && r->vtbl->set_visual_mode != NULL)
           ? r->vtbl->set_visual_mode(r, sw) : -1;
}

static inline void ow_renderer_set_atmosphere(ow_renderer *r, const ow_p3_atmosphere *atmo)
{
    if (r != NULL && r->vtbl->set_atmosphere != NULL) {
        r->vtbl->set_atmosphere(r, atmo);
    }
}

static inline void ow_renderer_set_view_proj(ow_renderer *r, const float mvp[16])
{
    if (r != NULL && r->vtbl->set_view_proj != NULL) {
        r->vtbl->set_view_proj(r, mvp);
    }
}

static inline int ow_renderer_upload_texture(ow_renderer *r, uint32_t slot,
                                             const ow_p3_tex_desc *tex)
{
    return (r != NULL && r->vtbl->upload_texture != NULL)
           ? r->vtbl->upload_texture(r, slot, tex) : -1;
}

static inline int ow_renderer_upload_texture_rgba(ow_renderer *r, uint32_t slot,
                                                  const uint8_t *rgba,
                                                  uint32_t w, uint32_t h,
                                                  uint32_t see_through,
                                                  uint32_t flag_80)
{
    return (r != NULL && r->vtbl->upload_texture_rgba != NULL)
           ? r->vtbl->upload_texture_rgba(r, slot, rgba, w, h, see_through, flag_80) : -1;
}

static inline void ow_renderer_clear_textures(ow_renderer *r)
{
    if (r != NULL && r->vtbl->clear_textures != NULL) {
        r->vtbl->clear_textures(r);
    }
}

static inline void ow_renderer_begin_frame(ow_renderer *r)
{
    if (r != NULL && r->vtbl->begin_frame != NULL) {
        r->vtbl->begin_frame(r);
    }
}

static inline int ow_renderer_draw_primitives(ow_renderer *r,
                                              const ow_gpu_vertex *verts, uint32_t vcount,
                                              const uint32_t *indices, uint32_t icount,
                                              const ow_draw_state *state)
{
    return (r != NULL && r->vtbl->draw_primitives != NULL)
           ? r->vtbl->draw_primitives(r, verts, vcount, indices, icount, state) : -1;
}

static inline int ow_renderer_submit_d3d_packet(ow_renderer *r,
                                                const uint8_t *packet,
                                                uint32_t packet_bytes)
{
    return (r != NULL && r->vtbl->submit_d3d_packet != NULL)
           ? r->vtbl->submit_d3d_packet(r, packet, packet_bytes) : -1;
}

static inline void ow_renderer_upload_2d_rgb565(ow_renderer *r,
                                                const uint16_t *pixels,
                                                int32_t w, int32_t h,
                                                int32_t pitch_bytes,
                                                int32_t transparent_zero)
{
    if (r != NULL && r->vtbl->upload_2d_rgb565 != NULL) {
        r->vtbl->upload_2d_rgb565(r, pixels, w, h, pitch_bytes, transparent_zero);
    }
}

static inline void ow_renderer_clear_2d_overlay(ow_renderer *r)
{
    if (r != NULL && r->vtbl->clear_2d_overlay != NULL) {
        r->vtbl->clear_2d_overlay(r);
    }
}

static inline void ow_renderer_upload_movie_rgb24(ow_renderer *r,
                                                  const uint8_t *rgb24,
                                                  int32_t w, int32_t h,
                                                  int32_t dst_x, int32_t dst_y,
                                                  int32_t dst_w, int32_t dst_h)
{
    if (r != NULL && r->vtbl->upload_movie_rgb24 != NULL) {
        r->vtbl->upload_movie_rgb24(r, rgb24, w, h, dst_x, dst_y, dst_w, dst_h);
    }
}

static inline void ow_renderer_clear_movie_overlay(ow_renderer *r)
{
    if (r != NULL && r->vtbl->clear_movie_overlay != NULL) {
        r->vtbl->clear_movie_overlay(r);
    }
}

static inline void ow_renderer_end_frame(ow_renderer *r)
{
    if (r != NULL && r->vtbl->end_frame != NULL) {
        r->vtbl->end_frame(r);
    }
}

static inline void ow_renderer_present(ow_renderer *r)
{
    if (r != NULL && r->vtbl->present != NULL) {
        r->vtbl->present(r);
    }
}

static inline int ow_renderer_readback_rgba(ow_renderer *r,
                                            uint8_t *dst_rgba,
                                            int32_t w, int32_t h)
{
    return (r != NULL && r->vtbl->readback_rgba != NULL)
           ? r->vtbl->readback_rgba(r, dst_rgba, w, h) : -1;
}

static inline const ow_tex_cache *ow_renderer_get_tex_cache(const ow_renderer *r)
{
    return (r != NULL && r->vtbl->get_tex_cache != NULL)
           ? r->vtbl->get_tex_cache(r) : NULL;
}

#ifdef __cplusplus
}
#endif

#endif /* OW_RENDERER_H */

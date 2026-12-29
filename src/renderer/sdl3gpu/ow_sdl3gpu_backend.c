#include "renderer/sdl3gpu/ow_sdl3gpu_backend.h"
#include "renderer/ow_2d_layer.h"
#include "renderer/ow_tex_cache.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(OW_HAVE_SDL3GPU_SPIRV) && OW_HAVE_SDL3GPU_SPIRV
#include "ow_spv_scene_vert.h"
#include "ow_spv_scene_frag.h"
#include "ow_spv_blit_vert.h"
#include "ow_spv_blit_frag.h"
#endif
#if defined(OW_HAVE_SDL3GPU_DXIL) && OW_HAVE_SDL3GPU_DXIL
#include "ow_dxil_scene_vert.h"
#include "ow_dxil_scene_frag.h"
#include "ow_dxil_blit_vert.h"
#include "ow_dxil_blit_frag.h"
#endif

#define OW_GPU_PIPE_SLOTS 32u /* prim(2) * blend(4) * dtest(2) * dwrite(2) */

typedef struct ow_gpu_scene_vert_ubo {
    float   mvp[16];
    float   viewport[2];
    int32_t is_screen_space;
    int32_t pad0;
    float   lamp[4];  /* eye space XYZ */
    float   light[4]; /* inverse reach, strength */
} ow_gpu_scene_vert_ubo;

typedef struct ow_gpu_scene_frag_ubo {
    float   fog_color_range[4]; /* rgb, fog_range */
    float   sw_fog_d3d_end[4];  /* sw_fog_factor[3], d3d_fog_end */
    float   tex_viewport[4];    /* tex_w, tex_h, vp_w, vp_h */
    int32_t flags0[4];          /* use_tex, alpha_test, half_texel, fog_enabled */
    int32_t flags1[4];          /* fog_mode, dither_16bit, 0, 0 */
} ow_gpu_scene_frag_ubo;

typedef struct ow_gpu_quad_vert {
    float x, y, u, v;
} ow_gpu_quad_vert;

typedef struct ow_gpu_tex_slot {
    SDL_GPUTexture *tex;
    uint32_t        orig_w;
    uint32_t        orig_h;
    uint32_t        active_w;
    uint32_t        active_h;
    uint32_t        mip_levels;
    uint32_t        see_through;
    uint32_t        flag_80;
    int             is_hd;
} ow_gpu_tex_slot;

typedef struct ow_gpu_draw_cmd {
    uint32_t         first_vertex;
    uint32_t         vcount;
    uint32_t         first_index;
    uint32_t         icount;
    ow_draw_state    state;
    ow_p3_atmosphere atmo;
    float            mvp[16];
} ow_gpu_draw_cmd;

typedef struct ow_sdl3gpu_impl {
    SDL_GPUDevice     *dev;
    SDL_Window        *sdl_win;
    int                window_claimed;
    int                offscreen;
    int32_t            win_w;
    int32_t            win_h;
    char               driver_name[64];

    ow_tex_cache      *tex_cache;
    ow_visual_switches visual;
    ow_p3_atmosphere   atmo;
    float              mvp[16];

    /* Compiled shaders */
    SDL_GPUShader     *sh_scene_vert;
    SDL_GPUShader     *sh_scene_frag;
    SDL_GPUShader     *sh_blit_vert;
    SDL_GPUShader     *sh_blit_frag;

    /* Pipeline cache (rebuilt only if target sample_count or depth_fmt changes) */
    SDL_GPUGraphicsPipeline *scene_pipes[OW_GPU_PIPE_SLOTS];
    SDL_GPUGraphicsPipeline *blit_pipe_opaque;
    SDL_GPUGraphicsPipeline *blit_pipe_alpha;

    /* Reusable samplers */
    SDL_GPUSampler    *samp_nearest_repeat;
    SDL_GPUSampler    *samp_nearest_clamp;
    SDL_GPUSampler    *samp_linear_repeat;
    SDL_GPUSampler    *samp_linear_clamp;
    SDL_GPUSampler    *samp_mip_repeat;
    SDL_GPUSampler    *samp_mip_clamp;

    /* 1x1 white dummy texture for untextured draws */
    SDL_GPUTexture    *dummy_white_tex;

    /* Render targets */
    int32_t             rt_w;
    int32_t             rt_h;
    SDL_GPUSampleCount  rt_samples;
    SDL_GPUTextureFormat rt_depth_fmt;
    SDL_GPUTexture     *tex_resolve_color;
    SDL_GPUTexture     *tex_msaa_color;
    SDL_GPUTexture     *tex_depth;

    /* Dynamic streaming GPU buffers */
    SDL_GPUBuffer         *gpu_vbo;
    uint32_t               gpu_vbo_cap;
    SDL_GPUBuffer         *gpu_ibo;
    uint32_t               gpu_ibo_cap;
    SDL_GPUBuffer         *gpu_quad_vbo;
    SDL_GPUTransferBuffer *upload_xfer;
    uint32_t               upload_xfer_cap;
    SDL_GPUTransferBuffer *download_xfer;
    uint32_t               download_xfer_cap;

    /* CPU frame staging arenas (uploaded in one copy pass at end_frame) */
    ow_gpu_vertex     *frame_verts;
    uint32_t           frame_vcount;
    uint32_t           frame_vcap;
    uint32_t          *frame_indices;
    uint32_t           frame_icount;
    uint32_t           frame_icap;
    ow_gpu_draw_cmd   *frame_draws;
    uint32_t           frame_dcount;
    uint32_t           frame_dcap;

    /* Outwars texture table (512 slots) */
    ow_gpu_tex_slot    textures[OW_RENDERER_MAX_TEXTURES];

    /* 2D RGB565 HUD/menu overlay */
    SDL_GPUTexture    *overlay_2d_tex;
    int32_t            overlay_2d_w;
    int32_t            overlay_2d_h;
    int                overlay_2d_active;

    /* Movie RGB24 quad overlay */
    SDL_GPUTexture    *movie_tex;
    int32_t            movie_w;
    int32_t            movie_h;
    int32_t            movie_dst_x;
    int32_t            movie_dst_y;
    int32_t            movie_dst_w;
    int32_t            movie_dst_h;
    int                movie_active;
} ow_sdl3gpu_impl;

typedef struct ow_gpu_shader_bundle {
    const uint8_t     *spv;
    size_t             spv_size;
    const uint8_t     *dxil;
    size_t             dxil_size;
    SDL_GPUShaderStage stage;
    uint32_t           num_samplers;
    uint32_t           num_ubos;
} ow_gpu_shader_bundle;

static void set_identity_mat4(float m[16])
{
    memset(m, 0, 16u * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

static uint32_t calc_mip_levels(uint32_t w, uint32_t h)
{
    /* SDL GPU can shift the shorter side of a rectangular texture to
     * zero when generating the remaining levels. Stop at Nx1 or 1xN
     * and let the scene shader integrate the last strip. */
    uint32_t m = (w < h) ? w : h;
    uint32_t levels = 1u;
    while (m > 1u) {
        m >>= 1u;
        levels++;
    }
    return levels;
}

static SDL_GPUShader *create_shader_from_bundle(SDL_GPUDevice *dev,
                                                const ow_gpu_shader_bundle *b)
{
    SDL_GPUShaderFormat supported = SDL_GetGPUShaderFormats(dev);
    SDL_GPUShaderCreateInfo info;

    memset(&info, 0, sizeof(info));
    info.stage               = b->stage;
    info.entrypoint          = "main";
    info.num_samplers        = b->num_samplers;
    info.num_uniform_buffers = b->num_ubos;

    if ((supported & SDL_GPU_SHADERFORMAT_SPIRV) != 0u && b->spv != NULL && b->spv_size > 0u) {
        info.format    = SDL_GPU_SHADERFORMAT_SPIRV;
        info.code      = b->spv;
        info.code_size = b->spv_size;
        return SDL_CreateGPUShader(dev, &info);
    }
    if ((supported & SDL_GPU_SHADERFORMAT_DXIL) != 0u && b->dxil != NULL && b->dxil_size > 0u) {
        info.format    = SDL_GPU_SHADERFORMAT_DXIL;
        info.code      = b->dxil;
        info.code_size = b->dxil_size;
        return SDL_CreateGPUShader(dev, &info);
    }
    return NULL;
}

static void release_scene_pipelines(ow_sdl3gpu_impl *s)
{
    uint32_t i;
    for (i = 0; i < OW_GPU_PIPE_SLOTS; i++) {
        if (s->scene_pipes[i] != NULL) {
            SDL_ReleaseGPUGraphicsPipeline(s->dev, s->scene_pipes[i]);
            s->scene_pipes[i] = NULL;
        }
    }
}

static void release_targets(ow_sdl3gpu_impl *s)
{
    if (s->tex_msaa_color != NULL) {
        SDL_ReleaseGPUTexture(s->dev, s->tex_msaa_color);
        s->tex_msaa_color = NULL;
    }
    if (s->tex_resolve_color != NULL) {
        SDL_ReleaseGPUTexture(s->dev, s->tex_resolve_color);
        s->tex_resolve_color = NULL;
    }
    if (s->tex_depth != NULL) {
        SDL_ReleaseGPUTexture(s->dev, s->tex_depth);
        s->tex_depth = NULL;
    }
    s->rt_w = 0;
    s->rt_h = 0;
}

static SDL_GPUTextureFormat choose_depth_format(SDL_GPUDevice *dev, int32_t depth_bits)
{
    if (depth_bits <= 16) {
        if (SDL_GPUTextureSupportsFormat(dev, SDL_GPU_TEXTUREFORMAT_D16_UNORM,
                                         SDL_GPU_TEXTURETYPE_2D,
                                         SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)) {
            return SDL_GPU_TEXTUREFORMAT_D16_UNORM;
        }
    }
    if (SDL_GPUTextureSupportsFormat(dev, SDL_GPU_TEXTUREFORMAT_D24_UNORM,
                                     SDL_GPU_TEXTURETYPE_2D,
                                     SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)) {
        return SDL_GPU_TEXTUREFORMAT_D24_UNORM;
    }
    if (SDL_GPUTextureSupportsFormat(dev, SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT,
                                     SDL_GPU_TEXTURETYPE_2D,
                                     SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)) {
        return SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT;
    }
    return SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
}

static SDL_GPUSampleCount choose_sample_count(SDL_GPUDevice *dev,
                                              SDL_GPUTextureFormat depth_fmt,
                                              int32_t requested)
{
    SDL_GPUSampleCount sc = SDL_GPU_SAMPLECOUNT_1;
    if (requested >= 8) {
        sc = SDL_GPU_SAMPLECOUNT_8;
    } else if (requested >= 4) {
        sc = SDL_GPU_SAMPLECOUNT_4;
    } else if (requested >= 2) {
        sc = SDL_GPU_SAMPLECOUNT_2;
    }
    while (sc != SDL_GPU_SAMPLECOUNT_1) {
        if (SDL_GPUTextureSupportsSampleCount(dev, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, sc) &&
            SDL_GPUTextureSupportsSampleCount(dev, depth_fmt, sc)) {
            return sc;
        }
        if (sc == SDL_GPU_SAMPLECOUNT_8) sc = SDL_GPU_SAMPLECOUNT_4;
        else if (sc == SDL_GPU_SAMPLECOUNT_4) sc = SDL_GPU_SAMPLECOUNT_2;
        else sc = SDL_GPU_SAMPLECOUNT_1;
    }
    return SDL_GPU_SAMPLECOUNT_1;
}

static int rebuild_targets(ow_sdl3gpu_impl *s)
{
    int32_t w = (s->visual.width > 0) ? s->visual.width : 640;
    int32_t h = (s->visual.height > 0) ? s->visual.height : 480;
    SDL_GPUTextureFormat depth_fmt = choose_depth_format(s->dev, s->visual.depth_bits);
    SDL_GPUSampleCount samples = choose_sample_count(s->dev, depth_fmt, s->visual.msaa_samples);
    SDL_GPUTextureCreateInfo tci;

    if (s->tex_resolve_color != NULL &&
        s->rt_w == w && s->rt_h == h &&
        s->rt_samples == samples && s->rt_depth_fmt == depth_fmt) {
        return 0;
    }

    if (s->rt_samples != samples || s->rt_depth_fmt != depth_fmt) {
        release_scene_pipelines(s);
    }
    release_targets(s);

    /* Resolved single-sample RGBA8 color target (also sampled for blits/readback). */
    memset(&tci, 0, sizeof(tci));
    tci.type                 = SDL_GPU_TEXTURETYPE_2D;
    tci.format               = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    tci.usage                = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    tci.width                = (Uint32)w;
    tci.height               = (Uint32)h;
    tci.layer_count_or_depth = 1u;
    tci.num_levels           = 1u;
    tci.sample_count         = SDL_GPU_SAMPLECOUNT_1;
    s->tex_resolve_color = SDL_CreateGPUTexture(s->dev, &tci);
    if (s->tex_resolve_color == NULL) {
        return -1;
    }

    /* Optional MSAA color target */
    if (samples != SDL_GPU_SAMPLECOUNT_1) {
        memset(&tci, 0, sizeof(tci));
        tci.type                 = SDL_GPU_TEXTURETYPE_2D;
        tci.format               = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        tci.usage                = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        tci.width                = (Uint32)w;
        tci.height               = (Uint32)h;
        tci.layer_count_or_depth = 1u;
        tci.num_levels           = 1u;
        tci.sample_count         = samples;
        s->tex_msaa_color = SDL_CreateGPUTexture(s->dev, &tci);
        if (s->tex_msaa_color == NULL) {
            samples = SDL_GPU_SAMPLECOUNT_1;
        }
    }

    /* Depth target matching sample count */
    memset(&tci, 0, sizeof(tci));
    tci.type                 = SDL_GPU_TEXTURETYPE_2D;
    tci.format               = depth_fmt;
    tci.usage                = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    tci.width                = (Uint32)w;
    tci.height               = (Uint32)h;
    tci.layer_count_or_depth = 1u;
    tci.num_levels           = 1u;
    tci.sample_count         = samples;
    s->tex_depth = SDL_CreateGPUTexture(s->dev, &tci);
    if (s->tex_depth == NULL) {
        release_targets(s);
        return -1;
    }

    s->rt_w         = w;
    s->rt_h         = h;
    s->rt_samples   = samples;
    s->rt_depth_fmt = depth_fmt;
    return 0;
}

static int picture_coverage(const ow_sdl3gpu_impl *s, const ow_draw_state *st)
{
    return s->rt_samples != SDL_GPU_SAMPLECOUNT_1 && st->is_screen_space == OW_SPACE_PICTURE &&
           st->blend_mode == OW_BLEND_ALPHA_KEY;
}

static SDL_GPUGraphicsPipeline *get_scene_pipeline(ow_sdl3gpu_impl *s,
                                                   const ow_draw_state *st)
{
    uint32_t prim_i   = (st->primitive == OW_PRIM_LINES) ? 1u : 0u;
    uint32_t blend_i  = (st->blend_mode == OW_BLEND_SEMI_TRANS) ? 0u
                      : (st->blend_mode == OW_BLEND_ADDITIVE)   ? 1u
                      : picture_coverage(s, st)                ? 3u : 2u;
    uint32_t dtest_i  = st->depth_test  ? 1u : 0u;
    uint32_t dwrite_i = st->depth_write ? 1u : 0u;
    uint32_t key      = (((prim_i * 4u + blend_i) * 2u + dtest_i) * 2u) + dwrite_i;

    SDL_GPUVertexBufferDescription vb_desc;
    SDL_GPUVertexAttribute attrs[4];
    SDL_GPUColorTargetDescription ct_desc;
    SDL_GPUGraphicsPipelineCreateInfo pci;

    if (s->scene_pipes[key] != NULL) {
        return s->scene_pipes[key];
    }

    memset(&vb_desc, 0, sizeof(vb_desc));
    vb_desc.slot       = 0u;
    vb_desc.pitch      = (Uint32)sizeof(ow_gpu_vertex);
    vb_desc.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;

    memset(attrs, 0, sizeof(attrs));
    attrs[0].location    = 0u;
    attrs[0].buffer_slot = 0u;
    attrs[0].format      = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4;
    attrs[0].offset      = (Uint32)offsetof(ow_gpu_vertex, x);

    attrs[1].location    = 1u;
    attrs[1].buffer_slot = 0u;
    attrs[1].format      = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
    attrs[1].offset      = (Uint32)offsetof(ow_gpu_vertex, u);

    attrs[2].location    = 2u;
    attrs[2].buffer_slot = 0u;
    attrs[2].format      = SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM;
    attrs[2].offset      = (Uint32)offsetof(ow_gpu_vertex, rgba);

    attrs[3].location    = 3u;
    attrs[3].buffer_slot = 0u;
    attrs[3].format      = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT;
    attrs[3].offset      = (Uint32)offsetof(ow_gpu_vertex, view_dist);

    memset(&ct_desc, 0, sizeof(ct_desc));
    ct_desc.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    if (blend_i == 0u) {
        ct_desc.blend_state.enable_blend          = true;
        ct_desc.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        ct_desc.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        ct_desc.blend_state.color_blend_op        = SDL_GPU_BLENDOP_ADD;
        ct_desc.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        ct_desc.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        ct_desc.blend_state.alpha_blend_op        = SDL_GPU_BLENDOP_ADD;
    } else if (blend_i == 1u) {
        ct_desc.blend_state.enable_blend          = true;
        ct_desc.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        ct_desc.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        ct_desc.blend_state.color_blend_op        = SDL_GPU_BLENDOP_ADD;
        ct_desc.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        ct_desc.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        ct_desc.blend_state.alpha_blend_op        = SDL_GPU_BLENDOP_ADD;
    }

    memset(&pci, 0, sizeof(pci));
    pci.vertex_shader   = s->sh_scene_vert;
    pci.fragment_shader = s->sh_scene_frag;
    pci.vertex_input_state.vertex_buffer_descriptions = &vb_desc;
    pci.vertex_input_state.num_vertex_buffers         = 1u;
    pci.vertex_input_state.vertex_attributes          = attrs;
    pci.vertex_input_state.num_vertex_attributes      = 4u;
    pci.primitive_type  = (prim_i == 1u) ? SDL_GPU_PRIMITIVETYPE_LINELIST
                                         : SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pci.rasterizer_state.fill_mode         = SDL_GPU_FILLMODE_FILL;
    pci.rasterizer_state.cull_mode         = SDL_GPU_CULLMODE_NONE;
    pci.rasterizer_state.front_face        = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
    pci.rasterizer_state.enable_depth_clip = true;
    pci.multisample_state.sample_count     = s->rt_samples;
    pci.multisample_state.enable_alpha_to_coverage = blend_i == 3u;

    pci.depth_stencil_state.compare_op         = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    pci.depth_stencil_state.enable_depth_test  = (dtest_i != 0u);
    pci.depth_stencil_state.enable_depth_write = (dtest_i != 0u && dwrite_i != 0u);

    pci.target_info.color_target_descriptions = &ct_desc;
    pci.target_info.num_color_targets         = 1u;
    pci.target_info.depth_stencil_format      = s->rt_depth_fmt;
    pci.target_info.has_depth_stencil_target  = true;

    s->scene_pipes[key] = SDL_CreateGPUGraphicsPipeline(s->dev, &pci);
    return s->scene_pipes[key];
}

static SDL_GPUGraphicsPipeline *create_blit_pipeline(ow_sdl3gpu_impl *s, int alpha_blend)
{
    SDL_GPUVertexBufferDescription vb_desc;
    SDL_GPUVertexAttribute attrs[2];
    SDL_GPUColorTargetDescription ct_desc;
    SDL_GPUGraphicsPipelineCreateInfo pci;

    memset(&vb_desc, 0, sizeof(vb_desc));
    vb_desc.slot       = 0u;
    vb_desc.pitch      = (Uint32)sizeof(ow_gpu_quad_vert);
    vb_desc.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;

    memset(attrs, 0, sizeof(attrs));
    attrs[0].location    = 0u;
    attrs[0].buffer_slot = 0u;
    attrs[0].format      = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
    attrs[0].offset      = (Uint32)offsetof(ow_gpu_quad_vert, x);
    attrs[1].location    = 1u;
    attrs[1].buffer_slot = 0u;
    attrs[1].format      = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
    attrs[1].offset      = (Uint32)offsetof(ow_gpu_quad_vert, u);

    memset(&ct_desc, 0, sizeof(ct_desc));
    ct_desc.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    if (alpha_blend) {
        ct_desc.blend_state.enable_blend          = true;
        ct_desc.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        ct_desc.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        ct_desc.blend_state.color_blend_op        = SDL_GPU_BLENDOP_ADD;
        ct_desc.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        ct_desc.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        ct_desc.blend_state.alpha_blend_op        = SDL_GPU_BLENDOP_ADD;
    }

    memset(&pci, 0, sizeof(pci));
    pci.vertex_shader   = s->sh_blit_vert;
    pci.fragment_shader = s->sh_blit_frag;
    pci.vertex_input_state.vertex_buffer_descriptions = &vb_desc;
    pci.vertex_input_state.num_vertex_buffers         = 1u;
    pci.vertex_input_state.vertex_attributes          = attrs;
    pci.vertex_input_state.num_vertex_attributes      = 2u;
    pci.primitive_type  = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pci.rasterizer_state.fill_mode  = SDL_GPU_FILLMODE_FILL;
    pci.rasterizer_state.cull_mode  = SDL_GPU_CULLMODE_NONE;
    pci.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
    pci.target_info.color_target_descriptions = &ct_desc;
    pci.target_info.num_color_targets         = 1u;
    pci.target_info.has_depth_stencil_target  = false;

    return SDL_CreateGPUGraphicsPipeline(s->dev, &pci);
}

static int ensure_upload_xfer(ow_sdl3gpu_impl *s, uint32_t bytes)
{
    SDL_GPUTransferBufferCreateInfo tbi;
    if (bytes == 0u) return 0;
    if (s->upload_xfer != NULL && s->upload_xfer_cap >= bytes) {
        return 0;
    }
    if (s->upload_xfer != NULL) {
        SDL_ReleaseGPUTransferBuffer(s->dev, s->upload_xfer);
        s->upload_xfer = NULL;
    }
    memset(&tbi, 0, sizeof(tbi));
    tbi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tbi.size  = bytes;
    s->upload_xfer = SDL_CreateGPUTransferBuffer(s->dev, &tbi);
    if (s->upload_xfer == NULL) {
        s->upload_xfer_cap = 0u;
        return -1;
    }
    s->upload_xfer_cap = bytes;
    return 0;
}

static int ensure_gpu_buffer(ow_sdl3gpu_impl *s, SDL_GPUBuffer **buf,
                             uint32_t *cap, SDL_GPUBufferUsageFlags usage,
                             uint32_t bytes)
{
    SDL_GPUBufferCreateInfo bci;
    uint32_t new_cap;
    if (bytes == 0u) return 0;
    if (*buf != NULL && *cap >= bytes) {
        return 0;
    }
    if (*buf != NULL) {
        SDL_ReleaseGPUBuffer(s->dev, *buf);
        *buf = NULL;
    }
    new_cap = (*cap == 0u) ? 65536u : *cap;
    while (new_cap < bytes) {
        new_cap *= 2u;
    }
    memset(&bci, 0, sizeof(bci));
    bci.usage = usage;
    bci.size  = new_cap;
    *buf = SDL_CreateGPUBuffer(s->dev, &bci);
    if (*buf == NULL) {
        *cap = 0u;
        return -1;
    }
    *cap = new_cap;
    return 0;
}

static SDL_GPUTexture *upload_rgba_texture(ow_sdl3gpu_impl *s, const uint8_t *rgba,
                                           uint32_t width, uint32_t height,
                                           int generate_mips, uint32_t *out_levels)
{
    uint32_t levels = (generate_mips && (width > 1u || height > 1u))
                    ? calc_mip_levels(width, height) : 1u;
    uint32_t bytes = width * height * 4u;
    SDL_GPUTextureCreateInfo tci;
    SDL_GPUTexture *tex;
    void *mapped;
    SDL_GPUCommandBuffer *cmd;
    SDL_GPUCopyPass *copy;
    SDL_GPUTextureTransferInfo src_info;
    SDL_GPUTextureRegion dst_reg;

    if (ensure_upload_xfer(s, bytes) != 0) {
        return NULL;
    }

    memset(&tci, 0, sizeof(tci));
    tci.type                 = SDL_GPU_TEXTURETYPE_2D;
    tci.format               = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    tci.usage                = SDL_GPU_TEXTUREUSAGE_SAMPLER |
                               ((levels > 1u) ? SDL_GPU_TEXTUREUSAGE_COLOR_TARGET : 0u);
    tci.width                = width;
    tci.height               = height;
    tci.layer_count_or_depth = 1u;
    tci.num_levels           = levels;
    tci.sample_count         = SDL_GPU_SAMPLECOUNT_1;

    tex = SDL_CreateGPUTexture(s->dev, &tci);
    if (tex == NULL) {
        return NULL;
    }

    mapped = SDL_MapGPUTransferBuffer(s->dev, s->upload_xfer, true);
    if (mapped == NULL) {
        SDL_ReleaseGPUTexture(s->dev, tex);
        return NULL;
    }
    memcpy(mapped, rgba, bytes);
    SDL_UnmapGPUTransferBuffer(s->dev, s->upload_xfer);

    cmd = SDL_AcquireGPUCommandBuffer(s->dev);
    if (cmd == NULL) {
        SDL_ReleaseGPUTexture(s->dev, tex);
        return NULL;
    }

    copy = SDL_BeginGPUCopyPass(cmd);
    memset(&src_info, 0, sizeof(src_info));
    src_info.transfer_buffer = s->upload_xfer;
    src_info.offset          = 0u;
    src_info.pixels_per_row  = width;
    src_info.rows_per_layer  = height;

    memset(&dst_reg, 0, sizeof(dst_reg));
    dst_reg.texture = tex;
    dst_reg.w       = width;
    dst_reg.h       = height;
    dst_reg.d       = 1u;

    SDL_UploadToGPUTexture(copy, &src_info, &dst_reg, false);
    SDL_EndGPUCopyPass(copy);

    if (levels > 1u) {
        SDL_GenerateMipmapsForGPUTexture(cmd, tex);
    }
    (void)SDL_SubmitGPUCommandBuffer(cmd);

    if (out_levels != NULL) {
        *out_levels = levels;
    }
    return tex;
}

static SDL_GPUSampler *choose_sampler(ow_sdl3gpu_impl *s, const ow_gpu_tex_slot *ts,
                                      uint32_t wrap_uv)
{
    if (s->visual.filter_mode == OW_FILTER_NEAREST) {
        return wrap_uv ? s->samp_nearest_repeat : s->samp_nearest_clamp;
    }
    if (s->visual.filter_mode == OW_FILTER_D3D_FLAG80) {
        if (ts != NULL && ts->flag_80 != 0u) {
            return wrap_uv ? s->samp_nearest_repeat : s->samp_nearest_clamp;
        }
        return wrap_uv ? s->samp_linear_repeat : s->samp_linear_clamp;
    }
    /* OW_FILTER_ANISO (Enhanced) */
    return wrap_uv ? s->samp_mip_repeat : s->samp_mip_clamp;
}

/* ---------------------------------------------------------------------------
 * ow_renderer_vtbl methods
 * --------------------------------------------------------------------------- */

static void gpu_clear_textures(ow_renderer *r)
{
    ow_sdl3gpu_impl *s = (ow_sdl3gpu_impl *)r->impl;
    uint32_t i;
    for (i = 0; i < OW_RENDERER_MAX_TEXTURES; i++) {
        if (s->textures[i].tex != NULL) {
            SDL_ReleaseGPUTexture(s->dev, s->textures[i].tex);
            s->textures[i].tex = NULL;
        }
    }
    memset(s->textures, 0, sizeof(s->textures));
    ow_tex_cache_clear(s->tex_cache);
}

static void gpu_destroy(ow_renderer *r)
{
    ow_sdl3gpu_impl *s;
    if (r == NULL) return;
    s = (ow_sdl3gpu_impl *)r->impl;
    if (s != NULL) {
        if (s->dev != NULL) {
            (void)SDL_WaitForGPUIdle(s->dev);
            gpu_clear_textures(r);
            if (s->overlay_2d_tex != NULL) SDL_ReleaseGPUTexture(s->dev, s->overlay_2d_tex);
            if (s->movie_tex != NULL)      SDL_ReleaseGPUTexture(s->dev, s->movie_tex);
            if (s->dummy_white_tex != NULL) SDL_ReleaseGPUTexture(s->dev, s->dummy_white_tex);
            release_targets(s);
            release_scene_pipelines(s);
            if (s->blit_pipe_opaque != NULL) SDL_ReleaseGPUGraphicsPipeline(s->dev, s->blit_pipe_opaque);
            if (s->blit_pipe_alpha  != NULL) SDL_ReleaseGPUGraphicsPipeline(s->dev, s->blit_pipe_alpha);
            if (s->samp_nearest_repeat != NULL) SDL_ReleaseGPUSampler(s->dev, s->samp_nearest_repeat);
            if (s->samp_nearest_clamp  != NULL) SDL_ReleaseGPUSampler(s->dev, s->samp_nearest_clamp);
            if (s->samp_linear_repeat  != NULL) SDL_ReleaseGPUSampler(s->dev, s->samp_linear_repeat);
            if (s->samp_linear_clamp   != NULL) SDL_ReleaseGPUSampler(s->dev, s->samp_linear_clamp);
            if (s->samp_mip_repeat   != NULL) SDL_ReleaseGPUSampler(s->dev, s->samp_mip_repeat);
            if (s->samp_mip_clamp    != NULL) SDL_ReleaseGPUSampler(s->dev, s->samp_mip_clamp);
            if (s->gpu_vbo       != NULL) SDL_ReleaseGPUBuffer(s->dev, s->gpu_vbo);
            if (s->gpu_ibo       != NULL) SDL_ReleaseGPUBuffer(s->dev, s->gpu_ibo);
            if (s->gpu_quad_vbo  != NULL) SDL_ReleaseGPUBuffer(s->dev, s->gpu_quad_vbo);
            if (s->upload_xfer   != NULL) SDL_ReleaseGPUTransferBuffer(s->dev, s->upload_xfer);
            if (s->download_xfer != NULL) SDL_ReleaseGPUTransferBuffer(s->dev, s->download_xfer);
            if (s->sh_scene_vert != NULL) SDL_ReleaseGPUShader(s->dev, s->sh_scene_vert);
            if (s->sh_scene_frag != NULL) SDL_ReleaseGPUShader(s->dev, s->sh_scene_frag);
            if (s->sh_blit_vert  != NULL) SDL_ReleaseGPUShader(s->dev, s->sh_blit_vert);
            if (s->sh_blit_frag  != NULL) SDL_ReleaseGPUShader(s->dev, s->sh_blit_frag);
            if (s->window_claimed && s->sdl_win != NULL) {
                SDL_ReleaseWindowFromGPUDevice(s->dev, s->sdl_win);
            }
            SDL_DestroyGPUDevice(s->dev);
        }
        if (s->sdl_win != NULL) {
            SDL_DestroyWindow(s->sdl_win);
        }
        ow_platform_video_shutdown();
        ow_tex_cache_destroy(s->tex_cache);
        free(s->frame_verts);
        free(s->frame_indices);
        free(s->frame_draws);
        free(s);
    }
    free(r);
}

static int gpu_resize(ow_renderer *r, int32_t width, int32_t height)
{
    ow_sdl3gpu_impl *s = (ow_sdl3gpu_impl *)r->impl;
    if (width <= 0 || height <= 0) return -1;
    s->win_w = width;
    s->win_h = height;
    if (s->visual.preset == OW_VMODE_ENHANCED) {
        s->visual.width  = width;
        s->visual.height = height;
        return rebuild_targets(s);
    }
    return 0;
}

static int gpu_set_visual_mode(ow_renderer *r, const ow_visual_switches *sw)
{
    ow_sdl3gpu_impl *s = (ow_sdl3gpu_impl *)r->impl;
    if (sw == NULL) return -1;
    s->visual = *sw;
    ow_tex_cache_set_hd_enabled(s->tex_cache, sw->hd_textures);
    return rebuild_targets(s);
}

static void gpu_set_atmosphere(ow_renderer *r, const ow_p3_atmosphere *atmo)
{
    ow_sdl3gpu_impl *s = (ow_sdl3gpu_impl *)r->impl;
    if (atmo != NULL) {
        s->atmo = *atmo;
    }
}

static void gpu_set_view_proj(ow_renderer *r, const float mvp_col_major[16])
{
    ow_sdl3gpu_impl *s = (ow_sdl3gpu_impl *)r->impl;
    if (mvp_col_major != NULL) {
        memcpy(s->mvp, mvp_col_major, 16u * sizeof(float));
    }
}

static int upload_resolved_slot(ow_sdl3gpu_impl *s, uint32_t slot,
                                const ow_tex_resolved *res)
{
    uint32_t levels = 1u;
    SDL_GPUTexture *tex;

    if (slot >= OW_RENDERER_MAX_TEXTURES || res == NULL || res->rgba == NULL) {
        return -1;
    }
    tex = upload_rgba_texture(s, res->rgba, res->width, res->height, 1, &levels);
    if (tex == NULL) {
        return -1;
    }
    if (s->textures[slot].tex != NULL) {
        SDL_ReleaseGPUTexture(s->dev, s->textures[slot].tex);
    }
    s->textures[slot].tex         = tex;
    s->textures[slot].orig_w      = res->orig_width;
    s->textures[slot].orig_h      = res->orig_height;
    s->textures[slot].active_w    = res->width;
    s->textures[slot].active_h    = res->height;
    s->textures[slot].mip_levels  = levels;
    s->textures[slot].see_through = res->see_through;
    s->textures[slot].flag_80     = res->flag_80;
    s->textures[slot].is_hd       = res->is_hd_replacement;
    return 0;
}

static int gpu_upload_texture(ow_renderer *r, uint32_t slot, const ow_p3_tex_desc *tex)
{
    ow_sdl3gpu_impl *s = (ow_sdl3gpu_impl *)r->impl;
    ow_tex_resolved res;
    int rc;

    memset(&res, 0, sizeof(res));
    rc = ow_tex_cache_resolve(s->tex_cache, slot, tex, &res);
    if (rc != 0) return rc;
    rc = upload_resolved_slot(s, slot, &res);
    ow_tex_free(res.rgba);
    return rc;
}

static int gpu_upload_texture_rgba(ow_renderer *r, uint32_t slot,
                                   const uint8_t *rgba, uint32_t width, uint32_t height,
                                   uint32_t see_through, uint32_t flag_80)
{
    ow_sdl3gpu_impl *s = (ow_sdl3gpu_impl *)r->impl;
    ow_tex_resolved res;
    int rc;

    memset(&res, 0, sizeof(res));
    rc = ow_tex_cache_register_rgba(s->tex_cache, slot, rgba, width, height,
                                    see_through, flag_80, &res);
    if (rc != 0) return rc;
    rc = upload_resolved_slot(s, slot, &res);
    ow_tex_free(res.rgba);
    return rc;
}

static void gpu_begin_frame(ow_renderer *r)
{
    ow_sdl3gpu_impl *s = (ow_sdl3gpu_impl *)r->impl;
    s->frame_vcount = 0u;
    s->frame_icount = 0u;
    s->frame_dcount = 0u;
}

static int gpu_draw_primitives(ow_renderer *r,
                               const ow_gpu_vertex *verts, uint32_t vcount,
                               const uint32_t *indices, uint32_t icount,
                               const ow_draw_state *state)
{
    ow_sdl3gpu_impl *s = (ow_sdl3gpu_impl *)r->impl;
    uint32_t first_v = s->frame_vcount;
    uint32_t first_i = s->frame_icount;
    uint32_t i;

    if (verts == NULL || vcount == 0u || indices == NULL || icount == 0u || state == NULL) {
        return -1;
    }

    if (s->frame_vcount + vcount > s->frame_vcap) {
        uint32_t ncap = (s->frame_vcap == 0u) ? 4096u : s->frame_vcap;
        ow_gpu_vertex *nv;
        while (ncap < s->frame_vcount + vcount) ncap *= 2u;
        nv = (ow_gpu_vertex *)realloc(s->frame_verts, (size_t)ncap * sizeof(ow_gpu_vertex));
        if (nv == NULL) return -1;
        s->frame_verts = nv;
        s->frame_vcap = ncap;
    }
    if (s->frame_icount + icount > s->frame_icap) {
        uint32_t ncap = (s->frame_icap == 0u) ? 8192u : s->frame_icap;
        uint32_t *ni;
        while (ncap < s->frame_icount + icount) ncap *= 2u;
        ni = (uint32_t *)realloc(s->frame_indices, (size_t)ncap * sizeof(uint32_t));
        if (ni == NULL) return -1;
        s->frame_indices = ni;
        s->frame_icap = ncap;
    }
    if (s->frame_dcount + 1u > s->frame_dcap) {
        uint32_t ncap = (s->frame_dcap == 0u) ? 256u : s->frame_dcap * 2u;
        ow_gpu_draw_cmd *nd = (ow_gpu_draw_cmd *)realloc(s->frame_draws, (size_t)ncap * sizeof(ow_gpu_draw_cmd));
        if (nd == NULL) return -1;
        s->frame_draws = nd;
        s->frame_dcap = ncap;
    }

    memcpy(s->frame_verts + first_v, verts, (size_t)vcount * sizeof(ow_gpu_vertex));
    for (i = 0; i < icount; i++) {
        s->frame_indices[first_i + i] = indices[i] + first_v;
    }

    s->frame_draws[s->frame_dcount].first_vertex = first_v;
    s->frame_draws[s->frame_dcount].vcount       = vcount;
    s->frame_draws[s->frame_dcount].first_index  = first_i;
    s->frame_draws[s->frame_dcount].icount       = icount;
    s->frame_draws[s->frame_dcount].state        = *state;
    s->frame_draws[s->frame_dcount].atmo         = s->atmo;
    memcpy(s->frame_draws[s->frame_dcount].mvp, s->mvp, sizeof(s->mvp));

    s->frame_vcount += vcount;
    s->frame_icount += icount;
    s->frame_dcount++;
    return 0;
}

static int gpu_submit_d3d_packet(ow_renderer *r, const uint8_t *packet,
                                 uint32_t packet_bytes)
{
    ow_sdl3gpu_impl *s = (ow_sdl3gpu_impl *)r->impl;
    ow_decoded_packet dec;
    int rc = ow_2d_decode_d3d_packet(packet, packet_bytes, s->tex_cache,
                                     s->visual.half_texel_uv, &dec);
    if (rc <= 0) return rc;
    /* Kind 0x80 specular alpha encodes normalized [0..1] D3D fog fraction
     * (z / d3d_fog_end); rescale to world distance before submitting so fog
     * shaders do not divide by d3d_fog_end/fog_range a second time. */
    if (packet != NULL && packet_bytes >= 8u && (packet[7] & 0xFDu) == 0x80u) {
        float fog_scale = (s->atmo.d3d_fog_end > 0.001f)
                        ? s->atmo.d3d_fog_end
                        : ((s->atmo.fog_range > 0.001f) ? s->atmo.fog_range : 1.0f);
        uint32_t vi;
        for (vi = 0; vi < dec.vcount; vi++) {
            dec.verts[vi].view_dist *= fog_scale;
        }
    }
    return gpu_draw_primitives(r, dec.verts, dec.vcount, dec.indices, dec.icount, &dec.state);
}

static void gpu_upload_2d_rgb565(ow_renderer *r, const uint16_t *pixels,
                                 int32_t w, int32_t h, int32_t pitch_bytes,
                                 int32_t transparent_zero)
{
    ow_sdl3gpu_impl *s = (ow_sdl3gpu_impl *)r->impl;
    uint8_t *rgba;
    SDL_GPUTexture *tex;

    if (pixels == NULL || w <= 0 || h <= 0) return;
    rgba = (uint8_t *)malloc((size_t)w * (size_t)h * 4u);
    if (rgba == NULL) return;
    ow_2d_convert_rgb565_to_rgba(pixels, w, h, pitch_bytes, transparent_zero, rgba);

    tex = upload_rgba_texture(s, rgba, (uint32_t)w, (uint32_t)h, 0, NULL);
    free(rgba);
    if (tex == NULL) return;

    if (s->overlay_2d_tex != NULL) {
        SDL_ReleaseGPUTexture(s->dev, s->overlay_2d_tex);
    }
    s->overlay_2d_tex    = tex;
    s->overlay_2d_w      = w;
    s->overlay_2d_h      = h;
    s->overlay_2d_active = 1;
}

static void gpu_clear_2d_overlay(ow_renderer *r)
{
    ow_sdl3gpu_impl *s = (ow_sdl3gpu_impl *)r->impl;
    s->overlay_2d_active = 0;
}

static void gpu_upload_movie_rgb24(ow_renderer *r, const uint8_t *rgb24,
                                   int32_t w, int32_t h,
                                   int32_t dst_x, int32_t dst_y,
                                   int32_t dst_w, int32_t dst_h)
{
    ow_sdl3gpu_impl *s = (ow_sdl3gpu_impl *)r->impl;
    uint8_t *rgba;
    SDL_GPUTexture *tex;

    if (rgb24 == NULL || w <= 0 || h <= 0) return;
    rgba = (uint8_t *)malloc((size_t)w * (size_t)h * 4u);
    if (rgba == NULL) return;
    ow_2d_convert_rgb24_to_rgba(rgb24, w, h, rgba);

    tex = upload_rgba_texture(s, rgba, (uint32_t)w, (uint32_t)h, 0, NULL);
    free(rgba);
    if (tex == NULL) return;

    if (s->movie_tex != NULL) {
        SDL_ReleaseGPUTexture(s->dev, s->movie_tex);
    }
    s->movie_tex    = tex;
    s->movie_w      = w;
    s->movie_h      = h;
    s->movie_dst_x  = dst_x;
    s->movie_dst_y  = dst_y;
    s->movie_dst_w  = (dst_w > 0) ? dst_w : s->rt_w;
    s->movie_dst_h  = (dst_h > 0) ? dst_h : s->rt_h;
    s->movie_active = 1;
}

static void gpu_clear_movie_overlay(ow_renderer *r)
{
    ow_sdl3gpu_impl *s = (ow_sdl3gpu_impl *)r->impl;
    s->movie_active = 0;
}

static void build_quad_verts(ow_gpu_quad_vert out[6],
                             float x0, float y0, float x1, float y1)
{
    out[0].x = x0; out[0].y = y1; out[0].u = 0.0f; out[0].v = 1.0f;
    out[1].x = x1; out[1].y = y1; out[1].u = 1.0f; out[1].v = 1.0f;
    out[2].x = x1; out[2].y = y0; out[2].u = 1.0f; out[2].v = 0.0f;
    out[3].x = x0; out[3].y = y1; out[3].u = 0.0f; out[3].v = 1.0f;
    out[4].x = x1; out[4].y = y0; out[4].u = 1.0f; out[4].v = 0.0f;
    out[5].x = x0; out[5].y = y0; out[5].u = 0.0f; out[5].v = 0.0f;
}

static void gpu_end_frame(ow_renderer *r)
{
    ow_sdl3gpu_impl *s = (ow_sdl3gpu_impl *)r->impl;
    uint32_t vb_bytes = s->frame_vcount * (uint32_t)sizeof(ow_gpu_vertex);
    uint32_t ib_bytes = s->frame_icount * (uint32_t)sizeof(uint32_t);
    uint32_t quad_bytes = 12u * (uint32_t)sizeof(ow_gpu_quad_vert);
    uint32_t total_upload = vb_bytes + ib_bytes + quad_bytes;
    SDL_GPUCommandBuffer *cmd;
    SDL_GPUColorTargetInfo color_target;
    SDL_GPUDepthStencilTargetInfo depth_target;
    SDL_GPURenderPass *pass;
    ow_gpu_quad_vert quads[12];
    int has_overlays = (s->overlay_2d_active && s->overlay_2d_tex != NULL) ||
                       (s->movie_active && s->movie_tex != NULL);
    uint32_t i;

    if (vb_bytes > 0u) {
        if (ensure_gpu_buffer(s, &s->gpu_vbo, &s->gpu_vbo_cap,
                              SDL_GPU_BUFFERUSAGE_VERTEX, vb_bytes) != 0) {
            return;
        }
    }
    if (ib_bytes > 0u) {
        if (ensure_gpu_buffer(s, &s->gpu_ibo, &s->gpu_ibo_cap,
                              SDL_GPU_BUFFERUSAGE_INDEX, ib_bytes) != 0) {
            return;
        }
    }
    if (total_upload > 0u) {
        if (ensure_upload_xfer(s, total_upload) != 0) {
            return;
        }
    }

    /* Prepare overlay/movie quad vertices */
    build_quad_verts(quads + 0, -1.0f, 1.0f, 1.0f, -1.0f);
    if (s->movie_active) {
        float fw = (float)s->rt_w;
        float fh = (float)s->rt_h;
        float x0 = ((float)s->movie_dst_x / fw) * 2.0f - 1.0f;
        float x1 = ((float)(s->movie_dst_x + s->movie_dst_w) / fw) * 2.0f - 1.0f;
        float y0 = 1.0f - ((float)s->movie_dst_y / fh) * 2.0f;
        float y1 = 1.0f - ((float)(s->movie_dst_y + s->movie_dst_h) / fh) * 2.0f;
        build_quad_verts(quads + 6, x0, y0, x1, y1);
    } else {
        build_quad_verts(quads + 6, -1.0f, 1.0f, 1.0f, -1.0f);
    }

    cmd = SDL_AcquireGPUCommandBuffer(s->dev);
    if (cmd == NULL) {
        return;
    }

    /* 1. Single Copy Pass uploading all frame geometry + overlay quads. */
    if (total_upload > 0u) {
        uint8_t *mapped = (uint8_t *)SDL_MapGPUTransferBuffer(s->dev, s->upload_xfer, true);
        if (mapped != NULL) {
            SDL_GPUCopyPass *copy;
            if (vb_bytes > 0u) {
                memcpy(mapped, s->frame_verts, vb_bytes);
            }
            if (ib_bytes > 0u) {
                memcpy(mapped + vb_bytes, s->frame_indices, ib_bytes);
            }
            memcpy(mapped + vb_bytes + ib_bytes, quads, quad_bytes);
            SDL_UnmapGPUTransferBuffer(s->dev, s->upload_xfer);

            copy = SDL_BeginGPUCopyPass(cmd);
            if (vb_bytes > 0u) {
                SDL_GPUTransferBufferLocation loc = { s->upload_xfer, 0u };
                SDL_GPUBufferRegion dst = { s->gpu_vbo, 0u, vb_bytes };
                SDL_UploadToGPUBuffer(copy, &loc, &dst, true);
            }
            if (ib_bytes > 0u) {
                SDL_GPUTransferBufferLocation loc = { s->upload_xfer, vb_bytes };
                SDL_GPUBufferRegion dst = { s->gpu_ibo, 0u, ib_bytes };
                SDL_UploadToGPUBuffer(copy, &loc, &dst, true);
            }
            if (has_overlays && s->gpu_quad_vbo != NULL) {
                SDL_GPUTransferBufferLocation loc = { s->upload_xfer, vb_bytes + ib_bytes };
                SDL_GPUBufferRegion dst = { s->gpu_quad_vbo, 0u, quad_bytes };
                SDL_UploadToGPUBuffer(copy, &loc, &dst, true);
            }
            SDL_EndGPUCopyPass(copy);
        }
    }

    /* 2. Scene Render Pass (MSAA -> Resolve if enabled, else single-sample). */
    memset(&color_target, 0, sizeof(color_target));
    color_target.clear_color.r = (float)s->atmo.bg_rgb[0] / 255.0f;
    color_target.clear_color.g = (float)s->atmo.bg_rgb[1] / 255.0f;
    color_target.clear_color.b = (float)s->atmo.bg_rgb[2] / 255.0f;
    color_target.clear_color.a = 1.0f;
    color_target.load_op       = SDL_GPU_LOADOP_CLEAR;
    if (s->tex_msaa_color != NULL) {
        color_target.texture         = s->tex_msaa_color;
        color_target.resolve_texture = s->tex_resolve_color;
        color_target.store_op        = SDL_GPU_STOREOP_RESOLVE;
    } else {
        color_target.texture  = s->tex_resolve_color;
        color_target.store_op = SDL_GPU_STOREOP_STORE;
    }

    memset(&depth_target, 0, sizeof(depth_target));
    depth_target.texture          = s->tex_depth;
    depth_target.clear_depth      = 1.0f;
    depth_target.load_op          = SDL_GPU_LOADOP_CLEAR;
    depth_target.store_op         = SDL_GPU_STOREOP_DONT_CARE;
    depth_target.stencil_load_op  = SDL_GPU_LOADOP_DONT_CARE;
    depth_target.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;

    pass = SDL_BeginGPURenderPass(cmd, &color_target, 1u, &depth_target);
    if (pass != NULL) {
        SDL_GPUViewport vp;
        vp.x = 0.0f; vp.y = 0.0f;
        vp.w = (float)s->rt_w; vp.h = (float)s->rt_h;
        vp.min_depth = 0.0f; vp.max_depth = 1.0f;
        SDL_SetGPUViewport(pass, &vp);

        if (s->frame_dcount > 0u && s->gpu_vbo != NULL && s->gpu_ibo != NULL) {
            SDL_GPUBufferBinding vb_bind = { s->gpu_vbo, 0u };
            SDL_GPUBufferBinding ib_bind = { s->gpu_ibo, 0u };
            SDL_BindGPUVertexBuffers(pass, 0u, &vb_bind, 1u);
            SDL_BindGPUIndexBuffer(pass, &ib_bind, SDL_GPU_INDEXELEMENTSIZE_32BIT);

            for (i = 0; i < s->frame_dcount; i++) {
                const ow_gpu_draw_cmd *dc = &s->frame_draws[i];
                SDL_GPUGraphicsPipeline *pipe = get_scene_pipeline(s, &dc->state);
                ow_gpu_scene_vert_ubo vubo;
                ow_gpu_scene_frag_ubo fubo;
                SDL_GPUTexture *bound_tex = s->dummy_white_tex;
                SDL_GPUSampler *bound_samp = s->samp_nearest_clamp;
                int use_tex = 0;
                int alpha_test = 0;
                int half_texel = 0;
                float tex_w = 1.0f;
                float tex_h = 1.0f;
                SDL_GPUTextureSamplerBinding ts_bind;

                if (pipe == NULL) continue;
                SDL_BindGPUGraphicsPipeline(pass, pipe);

                if (dc->state.texture_slot >= 0 &&
                    (uint32_t)dc->state.texture_slot < OW_RENDERER_MAX_TEXTURES) {
                    const ow_gpu_tex_slot *ts = &s->textures[dc->state.texture_slot];
                    if (ts->tex != NULL) {
                        use_tex    = s->visual.filter_mode == OW_FILTER_ANISO ? 2 : 1;
                        bound_tex  = ts->tex;
                        bound_samp = choose_sampler(s, ts, dc->state.wrap_uv);
                        tex_w      = (float)ts->active_w;
                        tex_h      = (float)ts->active_h;
                        alpha_test = !dc->state.mixed &&
                                     (ts->see_through != 0u || dc->state.blend_mode == OW_BLEND_ALPHA_KEY) ? 1 : 0;
                        if (picture_coverage(s, &dc->state)) alpha_test = ts->is_hd ? 3 : 2;
                        half_texel = (s->visual.half_texel_uv != 0 && ts->flag_80 == 0u && !dc->state.wrap_uv) ? 1 : 0;
                    }
                }

                memset(&vubo, 0, sizeof(vubo));
                memcpy(vubo.mvp, dc->mvp, sizeof(vubo.mvp));
                vubo.viewport[0]     = (float)s->rt_w;
                vubo.viewport[1]     = (float)s->rt_h;
                vubo.is_screen_space = (int32_t)dc->state.is_screen_space;
                if (dc->state.is_screen_space == OW_SPACE_PICTURE) {
                    memcpy(vubo.lamp, dc->state.lamp, sizeof dc->state.lamp);
                    vubo.light[0] = dc->state.lamp_inverse_reach;
                    vubo.light[1] = dc->state.lamp_strength;
                }
                SDL_PushGPUVertexUniformData(cmd, 0u, &vubo, (Uint32)sizeof(vubo));

                memset(&fubo, 0, sizeof(fubo));
                fubo.fog_color_range[0] = (float)dc->atmo.fog_rgb[0] / 255.0f;
                fubo.fog_color_range[1] = (float)dc->atmo.fog_rgb[1] / 255.0f;
                fubo.fog_color_range[2] = (float)dc->atmo.fog_rgb[2] / 255.0f;
                fubo.fog_color_range[3] = dc->atmo.fog_range;
                fubo.sw_fog_d3d_end[0]  = dc->atmo.sw_fog_factor[0];
                fubo.sw_fog_d3d_end[1]  = dc->atmo.sw_fog_factor[1];
                fubo.sw_fog_d3d_end[2]  = dc->atmo.sw_fog_factor[2];
                fubo.sw_fog_d3d_end[3]  = dc->atmo.d3d_fog_end;
                fubo.tex_viewport[0]    = tex_w;
                fubo.tex_viewport[1]    = tex_h;
                fubo.tex_viewport[2]    = (float)s->rt_w;
                fubo.tex_viewport[3]    = (float)s->rt_h;
                fubo.flags0[0]          = use_tex;
                fubo.flags0[1]          = alpha_test;
                fubo.flags0[2]          = half_texel;
                fubo.flags0[3]          = (dc->atmo.fog_enabled != 0u && dc->state.fog_enabled != 0u) ? 1 : 0;
                fubo.flags1[0]          = dc->state.is_screen_space == OW_SPACE_PICTURE ? 3 : s->visual.fog_mode;
                fubo.flags1[1]          = s->visual.dither_16bit ? 1 : 0;
                SDL_PushGPUFragmentUniformData(cmd, 0u, &fubo, (Uint32)sizeof(fubo));

                ts_bind.texture = bound_tex;
                ts_bind.sampler = bound_samp;
                SDL_BindGPUFragmentSamplers(pass, 0u, &ts_bind, 1u);

                SDL_DrawGPUIndexedPrimitives(pass, dc->icount, 1u, dc->first_index, 0, 0u);
            }
        }
        SDL_EndGPURenderPass(pass);
    }

    /* 3. Optional 2D RGB565 Overlay & Movie Compositing Pass into tex_resolve_color. */
    if (has_overlays && s->gpu_quad_vbo != NULL) {
        SDL_GPUColorTargetInfo ov_target;
        SDL_GPURenderPass *ov_pass;

        memset(&ov_target, 0, sizeof(ov_target));
        ov_target.texture  = s->tex_resolve_color;
        ov_target.load_op  = SDL_GPU_LOADOP_LOAD;
        ov_target.store_op = SDL_GPU_STOREOP_STORE;

        ov_pass = SDL_BeginGPURenderPass(cmd, &ov_target, 1u, NULL);
        if (ov_pass != NULL) {
            SDL_GPUBufferBinding qbind = { s->gpu_quad_vbo, 0u };
            SDL_GPUViewport vp;
            vp.x = 0.0f; vp.y = 0.0f;
            vp.w = (float)s->rt_w; vp.h = (float)s->rt_h;
            vp.min_depth = 0.0f; vp.max_depth = 1.0f;
            SDL_SetGPUViewport(ov_pass, &vp);
            SDL_BindGPUVertexBuffers(ov_pass, 0u, &qbind, 1u);

            if (s->overlay_2d_active && s->overlay_2d_tex != NULL && s->blit_pipe_alpha != NULL) {
                int smooth = s->visual.preset == OW_VMODE_ENHANCED &&
                             (s->rt_w % s->overlay_2d_w || s->rt_h % s->overlay_2d_h);
                SDL_GPUTextureSamplerBinding ts = {
                    s->overlay_2d_tex, smooth ? s->samp_linear_clamp : s->samp_nearest_clamp
                };
                SDL_BindGPUGraphicsPipeline(ov_pass, s->blit_pipe_alpha);
                SDL_BindGPUFragmentSamplers(ov_pass, 0u, &ts, 1u);
                SDL_DrawGPUPrimitives(ov_pass, 6u, 1u, 0u, 0u);
            }
            if (s->movie_active && s->movie_tex != NULL && s->blit_pipe_opaque != NULL) {
                SDL_GPUTextureSamplerBinding ts = { s->movie_tex, s->samp_linear_clamp };
                SDL_BindGPUGraphicsPipeline(ov_pass, s->blit_pipe_opaque);
                SDL_BindGPUFragmentSamplers(ov_pass, 0u, &ts, 1u);
                SDL_DrawGPUPrimitives(ov_pass, 6u, 1u, 6u, 0u);
            }
            SDL_EndGPURenderPass(ov_pass);
        }
    }

    /* 4. Windowed swapchain blit (4:3 integer scale in Classic modes, full in Enhanced). */
    if (!s->offscreen && s->window_claimed && s->sdl_win != NULL) {
        SDL_GPUTexture *swap_tex = NULL;
        Uint32 sw_w = 0u, sw_h = 0u;
        if (SDL_WaitAndAcquireGPUSwapchainTexture(cmd, s->sdl_win, &swap_tex, &sw_w, &sw_h) &&
            swap_tex != NULL && sw_w > 0u && sw_h > 0u) {
            ow_viewport_rect vp;
            int classic = (s->visual.preset != OW_VMODE_ENHANCED);
            SDL_GPUBlitInfo blit;

            ow_window_compute_viewport((int32_t)sw_w, (int32_t)sw_h,
                                       s->rt_w, s->rt_h, classic, classic, &vp);
            memset(&blit, 0, sizeof(blit));
            blit.source.texture = s->tex_resolve_color;
            blit.source.w       = (Uint32)s->rt_w;
            blit.source.h       = (Uint32)s->rt_h;
            blit.destination.texture = swap_tex;
            blit.destination.x       = (Uint32)vp.x;
            blit.destination.y       = (Uint32)vp.y;
            blit.destination.w       = (Uint32)vp.w;
            blit.destination.h       = (Uint32)vp.h;
            blit.load_op             = SDL_GPU_LOADOP_CLEAR;
            blit.clear_color.a       = 1.0f;
            blit.filter              = classic ? SDL_GPU_FILTER_NEAREST : SDL_GPU_FILTER_LINEAR;
            SDL_BlitGPUTexture(cmd, &blit);
        }
    }

    (void)SDL_SubmitGPUCommandBuffer(cmd);
}

static void gpu_present(ow_renderer *r)
{
    (void)r;
    /* Presentation is submitted with swapchain acquisition inside gpu_end_frame(). */
}

static int gpu_readback_rgba(ow_renderer *r, uint8_t *dst_rgba, int32_t w, int32_t h)
{
    ow_sdl3gpu_impl *s = (ow_sdl3gpu_impl *)r->impl;
    uint32_t bytes;
    SDL_GPUCommandBuffer *cmd;
    SDL_GPUCopyPass *copy;
    SDL_GPUTextureRegion src_reg;
    SDL_GPUTextureTransferInfo dst_info;
    SDL_GPUFence *fence;
    void *mapped;

    if (dst_rgba == NULL || w != s->rt_w || h != s->rt_h || s->tex_resolve_color == NULL) {
        return -1;
    }

    bytes = (uint32_t)w * (uint32_t)h * 4u;
    if (s->download_xfer == NULL || s->download_xfer_cap < bytes) {
        SDL_GPUTransferBufferCreateInfo tbi;
        if (s->download_xfer != NULL) {
            SDL_ReleaseGPUTransferBuffer(s->dev, s->download_xfer);
            s->download_xfer = NULL;
        }
        memset(&tbi, 0, sizeof(tbi));
        tbi.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
        tbi.size  = bytes;
        s->download_xfer = SDL_CreateGPUTransferBuffer(s->dev, &tbi);
        if (s->download_xfer == NULL) {
            s->download_xfer_cap = 0u;
            return -1;
        }
        s->download_xfer_cap = bytes;
    }

    cmd = SDL_AcquireGPUCommandBuffer(s->dev);
    if (cmd == NULL) return -1;

    copy = SDL_BeginGPUCopyPass(cmd);
    memset(&src_reg, 0, sizeof(src_reg));
    src_reg.texture = s->tex_resolve_color;
    src_reg.w       = (Uint32)w;
    src_reg.h       = (Uint32)h;
    src_reg.d       = 1u;

    memset(&dst_info, 0, sizeof(dst_info));
    dst_info.transfer_buffer = s->download_xfer;
    dst_info.offset          = 0u;
    dst_info.pixels_per_row  = (Uint32)w;
    dst_info.rows_per_layer  = (Uint32)h;

    SDL_DownloadFromGPUTexture(copy, &src_reg, &dst_info);
    SDL_EndGPUCopyPass(copy);

    fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    if (fence == NULL) return -1;
    (void)SDL_WaitForGPUFences(s->dev, true, &fence, 1u);
    SDL_ReleaseGPUFence(s->dev, fence);

    mapped = SDL_MapGPUTransferBuffer(s->dev, s->download_xfer, false);
    if (mapped == NULL) return -1;
    memcpy(dst_rgba, mapped, bytes);
    SDL_UnmapGPUTransferBuffer(s->dev, s->download_xfer);
    return 0;
}

static const ow_tex_cache *gpu_get_tex_cache(const ow_renderer *r)
{
    const ow_sdl3gpu_impl *s = (const ow_sdl3gpu_impl *)r->impl;
    return s->tex_cache;
}

static const ow_renderer_vtbl ow_sdl3gpu_vtbl = {
    "sdl3gpu",
    gpu_destroy,
    gpu_resize,
    gpu_set_visual_mode,
    gpu_set_atmosphere,
    gpu_set_view_proj,
    gpu_upload_texture,
    gpu_upload_texture_rgba,
    gpu_clear_textures,
    gpu_begin_frame,
    gpu_draw_primitives,
    gpu_submit_d3d_packet,
    gpu_upload_2d_rgb565,
    gpu_clear_2d_overlay,
    gpu_upload_movie_rgb24,
    gpu_clear_movie_overlay,
    gpu_end_frame,
    gpu_present,
    gpu_readback_rgba,
    gpu_get_tex_cache
};

static SDL_GPUSampler *make_sampler(SDL_GPUDevice *dev, SDL_GPUFilter filter,
                                    SDL_GPUSamplerMipmapMode mip_mode,
                                    SDL_GPUSamplerAddressMode addr,
                                    int mipmapped)
{
    SDL_GPUSamplerCreateInfo sci;
    memset(&sci, 0, sizeof(sci));
    sci.min_filter        = filter;
    sci.mag_filter        = filter;
    sci.mipmap_mode       = mip_mode;
    sci.address_mode_u    = addr;
    sci.address_mode_v    = addr;
    sci.address_mode_w    = addr;
    sci.min_lod           = 0.0f;
    sci.max_lod           = mipmapped ? 16.0f : 0.0f;
    /* The scene shader handles anisotropy using trilinear taps. */
    sci.enable_anisotropy = false;
    sci.max_anisotropy    = 1.0f;
    return SDL_CreateGPUSampler(dev, &sci);
}

int ow_renderer_sdl3gpu_is_available(void)
{
#if (defined(OW_HAVE_SDL3GPU_SPIRV) && OW_HAVE_SDL3GPU_SPIRV) || \
    (defined(OW_HAVE_SDL3GPU_DXIL)  && OW_HAVE_SDL3GPU_DXIL)
    return 1;
#else
    return 0;
#endif
}

const char *ow_renderer_sdl3gpu_driver_name(const ow_renderer *r)
{
    const ow_sdl3gpu_impl *s;
    if (r == NULL || r->vtbl != &ow_sdl3gpu_vtbl || r->impl == NULL) {
        return "";
    }
    s = (const ow_sdl3gpu_impl *)r->impl;
    return s->driver_name;
}

int ow_renderer_create_sdl3gpu(const ow_renderer_config *cfg, ow_renderer **out_ren)
{
    ow_renderer *ren;
    ow_sdl3gpu_impl *s;
    SDL_GPUShaderFormat req_formats = 0u;
    const char *drv;
    const uint8_t white_px[4] = { 255u, 255u, 255u, 255u };
    SDL_GPUBufferCreateInfo qbci;
    ow_gpu_shader_bundle b_sv, b_sf, b_bv, b_bf;

    if (cfg == NULL || out_ren == NULL || !ow_renderer_sdl3gpu_is_available()) {
        return -1;
    }
    *out_ren = NULL;

    if (ow_platform_video_init() != 0) {
        return -1;
    }

    ren = (ow_renderer *)calloc(1u, sizeof(ow_renderer));
    s   = (ow_sdl3gpu_impl *)calloc(1u, sizeof(ow_sdl3gpu_impl));
    if (ren == NULL || s == NULL) {
        free(ren);
        free(s);
        ow_platform_video_shutdown();
        return -1;
    }
    ren->vtbl = &ow_sdl3gpu_vtbl;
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
        gpu_destroy(ren);
        return -1;
    }

#if defined(OW_HAVE_SDL3GPU_SPIRV) && OW_HAVE_SDL3GPU_SPIRV
    req_formats |= SDL_GPU_SHADERFORMAT_SPIRV;
#endif
#if defined(OW_HAVE_SDL3GPU_DXIL) && OW_HAVE_SDL3GPU_DXIL
    req_formats |= SDL_GPU_SHADERFORMAT_DXIL;
#endif

    s->dev = SDL_CreateGPUDevice(req_formats, false, NULL);
    if (s->dev == NULL) {
        fprintf(stderr, "ow_sdl3gpu: SDL_CreateGPUDevice failed: %s\n", SDL_GetError());
        gpu_destroy(ren);
        return -1;
    }

    drv = SDL_GetGPUDeviceDriver(s->dev);
    if (drv != NULL) {
        size_t n = strlen(drv);
        if (n >= sizeof(s->driver_name)) n = sizeof(s->driver_name) - 1u;
        memcpy(s->driver_name, drv, n);
        s->driver_name[n] = '\0';
    }

    if (!s->offscreen) {
        s->sdl_win = SDL_CreateWindow((cfg->title != NULL) ? cfg->title : "OpenOutwars (SDL3 GPU)",
                                      s->win_w, s->win_h, SDL_WINDOW_RESIZABLE);
        if (s->sdl_win == NULL || !SDL_ClaimWindowForGPUDevice(s->dev, s->sdl_win)) {
            gpu_destroy(ren);
            return -1;
        }
        s->window_claimed = 1;
    }

    /* Load shaders (SPIR-V on Vulkan; DXIL hook ready for Windows D3D12). */
    memset(&b_sv, 0, sizeof(b_sv));
    memset(&b_sf, 0, sizeof(b_sf));
    memset(&b_bv, 0, sizeof(b_bv));
    memset(&b_bf, 0, sizeof(b_bf));
#if defined(OW_HAVE_SDL3GPU_SPIRV) && OW_HAVE_SDL3GPU_SPIRV
    b_sv.spv = ow_spv_scene_vert; b_sv.spv_size = ow_spv_scene_vert_size;
    b_sf.spv = ow_spv_scene_frag; b_sf.spv_size = ow_spv_scene_frag_size;
    b_bv.spv = ow_spv_blit_vert;  b_bv.spv_size = ow_spv_blit_vert_size;
    b_bf.spv = ow_spv_blit_frag;  b_bf.spv_size = ow_spv_blit_frag_size;
#endif
#if defined(OW_HAVE_SDL3GPU_DXIL) && OW_HAVE_SDL3GPU_DXIL
    b_sv.dxil = ow_dxil_scene_vert; b_sv.dxil_size = ow_dxil_scene_vert_size;
    b_sf.dxil = ow_dxil_scene_frag; b_sf.dxil_size = ow_dxil_scene_frag_size;
    b_bv.dxil = ow_dxil_blit_vert;  b_bv.dxil_size = ow_dxil_blit_vert_size;
    b_bf.dxil = ow_dxil_blit_frag;  b_bf.dxil_size = ow_dxil_blit_frag_size;
#endif
    b_sv.stage = SDL_GPU_SHADERSTAGE_VERTEX;   b_sv.num_samplers = 0u; b_sv.num_ubos = 1u;
    b_sf.stage = SDL_GPU_SHADERSTAGE_FRAGMENT; b_sf.num_samplers = 1u; b_sf.num_ubos = 1u;
    b_bv.stage = SDL_GPU_SHADERSTAGE_VERTEX;   b_bv.num_samplers = 0u; b_bv.num_ubos = 0u;
    b_bf.stage = SDL_GPU_SHADERSTAGE_FRAGMENT; b_bf.num_samplers = 1u; b_bf.num_ubos = 0u;

    s->sh_scene_vert = create_shader_from_bundle(s->dev, &b_sv);
    s->sh_scene_frag = create_shader_from_bundle(s->dev, &b_sf);
    s->sh_blit_vert  = create_shader_from_bundle(s->dev, &b_bv);
    s->sh_blit_frag  = create_shader_from_bundle(s->dev, &b_bf);
    if (!s->sh_scene_vert || !s->sh_scene_frag || !s->sh_blit_vert || !s->sh_blit_frag) {
        fprintf(stderr, "ow_sdl3gpu: shader creation failed: %s\n", SDL_GetError());
        gpu_destroy(ren);
        return -1;
    }

    /* Samplers */
    s->samp_nearest_repeat = make_sampler(s->dev, SDL_GPU_FILTER_NEAREST, SDL_GPU_SAMPLERMIPMAPMODE_NEAREST, SDL_GPU_SAMPLERADDRESSMODE_REPEAT, 0);
    s->samp_nearest_clamp  = make_sampler(s->dev, SDL_GPU_FILTER_NEAREST, SDL_GPU_SAMPLERMIPMAPMODE_NEAREST, SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, 0);
    s->samp_linear_repeat  = make_sampler(s->dev, SDL_GPU_FILTER_LINEAR,  SDL_GPU_SAMPLERMIPMAPMODE_NEAREST, SDL_GPU_SAMPLERADDRESSMODE_REPEAT, 0);
    s->samp_linear_clamp   = make_sampler(s->dev, SDL_GPU_FILTER_LINEAR,  SDL_GPU_SAMPLERMIPMAPMODE_NEAREST, SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, 0);
    s->samp_mip_repeat   = make_sampler(s->dev, SDL_GPU_FILTER_LINEAR,  SDL_GPU_SAMPLERMIPMAPMODE_LINEAR,  SDL_GPU_SAMPLERADDRESSMODE_REPEAT, 1);
    s->samp_mip_clamp    = make_sampler(s->dev, SDL_GPU_FILTER_LINEAR,  SDL_GPU_SAMPLERMIPMAPMODE_LINEAR,  SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE, 1);

    s->dummy_white_tex = upload_rgba_texture(s, white_px, 1u, 1u, 0, NULL);

    memset(&qbci, 0, sizeof(qbci));
    qbci.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    qbci.size  = 12u * (Uint32)sizeof(ow_gpu_quad_vert);
    s->gpu_quad_vbo = SDL_CreateGPUBuffer(s->dev, &qbci);

    s->blit_pipe_opaque = create_blit_pipeline(s, 0);
    s->blit_pipe_alpha  = create_blit_pipeline(s, 1);

    if (!s->samp_nearest_repeat || !s->samp_linear_clamp || !s->samp_mip_repeat ||
        !s->dummy_white_tex || !s->gpu_quad_vbo ||
        !s->blit_pipe_opaque || !s->blit_pipe_alpha ||
        rebuild_targets(s) != 0) {
        gpu_destroy(ren);
        return -1;
    }

    *out_ren = ren;
    return 0;
}

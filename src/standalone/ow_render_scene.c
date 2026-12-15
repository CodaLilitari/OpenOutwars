/* OpenOutwars Stage 2: Full 3D World, Dynamic Switch, Animated Unit & FX Renderer.
 *
 * Uses the unified ow_renderer interface (works identically on OpenGL 3.3 Core,
 * SDL3 GPU Vulkan/D3D12/Metal, and Emscripten WebGL 2 across Classic: Software,
 * Classic: Direct3D, and Enhanced visual modes).
 *
 * Features:
 *   - Skybox dome / atmospheric horizon gradient + directional sun disc
 *   - Textured world geometry with live dynamic switch visibility (state & destroyed)
 *   - Animated marine/unit meshes from units.ff + motion.ff via ow_skeleton
 *   - Stylized articulated fallback meshes when units.ff is absent (synthetic tests)
 *   - Jetpack exhaust cones, deployed glider wings, cloak translucency
 *   - Projectiles, tracer ribbons, dynamic explosion spheres/sparks, napalm fire pools
 *   - Rotating glowing pickups, CTF flags (0x0AFA blue / 0x0AFB red), mines, nav beacons
 */

#include "standalone/ow_render_scene.h"

#include "standalone/ow_combat.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef OW_PI_F
#define OW_PI_F 3.14159265358979323846f
#endif

#define OW_RS_MAX_SKEL_CACHE   40u
#define OW_RS_UNIT_TEX_BASE    256u
#define OW_RS_MAX_SWITCH_STATES 4u
#define OW_RS_MAX_FX_POOL      96u
#define OW_RS_MAX_WORLD_TEX    256u

/* ---------------------------------------------------------------------------
 * Internal Types
 * --------------------------------------------------------------------------- */

typedef enum ow_rs_clip_kind {
    OW_CLIP_STAND = 0,
    OW_CLIP_WALK  = 1,
    OW_CLIP_RUN   = 2,
    OW_CLIP_GLIDE = 3,
    OW_CLIP_FIRE  = 4,
    OW_CLIP_DEATH = 5,
    OW_CLIP_COUNT = 6
} ow_rs_clip_kind;

typedef struct ow_rs_skel_entry {
    char            name[64];
    ow_dpc_skeleton skel;
    uint32_t        tex_slot_base;
    int             has_mc_bones;
    float           z_bias;
    int             loaded;
} ow_rs_skel_entry;

typedef struct ow_rs_mesh_bucket {
    int32_t      tex_slot; /* -1 untextured, else 0..255 */
    ow_dpc_batch batch;
} ow_rs_mesh_bucket;

typedef struct ow_rs_mesh_group {
    ow_rs_mesh_bucket *buckets;
    uint32_t           count;
    uint32_t           cap;
} ow_rs_mesh_group;

typedef struct ow_rs_switch_geom {
    uint32_t         node_offset;
    uint16_t         special_id;
    uint8_t          child_count;
    ow_rs_mesh_group states[OW_RS_MAX_SWITCH_STATES];
} ow_rs_switch_geom;

typedef struct ow_rs_fx_item {
    int      active;
    uint32_t kind;
    float    pos[3];
    float    end_pos[3];
    float    radius;
    float    age_s;
    float    max_age_s;
    uint8_t  rgba[4];
} ow_rs_fx_item;

typedef struct ow_rs_entity_anim {
    int32_t last_pos[3];
    float   anim_time_s;
    float   death_time_s;
    int     was_alive;
    int     initialized;
} ow_rs_entity_anim;

struct ow_render_scene {
    const ow_vfs            *vfs;
    const ow_asset_archives *archives;

    /* Dynamic world geometry split into static + per-switch states */
    int               has_split_world;
    ow_rs_mesh_group  static_world;
    uint32_t          switch_count;
    ow_rs_switch_geom switches[OW_DPC_MAX_SWITCHES];

    /* Cached unit skeletons from units.ff */
    uint32_t          skel_count;
    ow_rs_skel_entry  skels[OW_RS_MAX_SKEL_CACHE];
    uint32_t          next_unit_tex_slot;
    const ow_renderer *uploaded_ren;
    int               unit_textures_uploaded;

    /* Cached .MC motion clips (gender 0=male, 1=female) */
    ow_mc_motion      clips[2][OW_CLIP_COUNT];
    int               clip_loaded[2][OW_CLIP_COUNT];

    /* Per-entity animation clocks & FX pool */
    float             time_s;
    uint64_t          last_fx_tick;
    ow_rs_entity_anim player_anim[OW_SIM_MAX_PLAYERS];
    ow_rs_entity_anim unit_anim[OW_MIS_MAX_UNITS];
    ow_rs_fx_item     fx_pool[OW_RS_MAX_FX_POOL];

    /* Reusable scratch vertex/index staging buffer for skinned meshes */
    ow_gpu_vertex    *scratch_verts;
    uint32_t          scratch_vcap;
    uint32_t         *scratch_idx;
    uint32_t          scratch_icap;
};

/* ---------------------------------------------------------------------------
 * Small Utilities
 * --------------------------------------------------------------------------- */

static int rs_ci_eq(const char *a, const char *b)
{
    if (a == NULL || b == NULL) return 0;
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static void rs_copy_str(char *dst, size_t cap, const char *src)
{
    size_t n;
    if (dst == NULL || cap == 0u) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    n = strlen(src);
    if (n >= cap) n = cap - 1u;
    if (n > 0u) memcpy(dst, src, n);
    dst[n] = '\0';
}

static const char *rs_basename(const char *p)
{
    const char *base = p;
    if (p == NULL) return "";
    while (*p != '\0') {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
        p++;
    }
    return base;
}

static uint16_t rs_rd16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
}

static int16_t rs_rd16s(const uint8_t *p)
{
    return (int16_t)rs_rd16(p);
}

static uint32_t rs_rd32(const uint8_t *p)
{
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) |
           ((uint32_t)p[3] << 24u);
}

static int32_t rs_rd32s(const uint8_t *p)
{
    return (int32_t)rs_rd32(p);
}

static int rs_dpc_at(uint32_t ptr, uint32_t base, size_t size, uint32_t *out_off)
{
    uint32_t off;
    if (ptr < base) return -1;
    off = (ptr - base) & ~3u;
    if ((size_t)off >= size) return -1;
    *out_off = off;
    return 0;
}

static uint8_t rs_clamp_u8(float v)
{
    if (v <= 0.0f) return 0u;
    if (v >= 255.0f) return 255u;
    return (uint8_t)v;
}

static float rs_dist3(const float a[3], const float b[3])
{
    float dx = a[0] - b[0];
    float dy = a[1] - b[1];
    float dz = a[2] - b[2];
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

static void rs_mat3_mul(float a[3][3], float b[3][3], float out[3][3])
{
    int r, c, k;
    float tmp[3][3];
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            float s = 0.0f;
            for (k = 0; k < 3; k++) s += a[r][k] * b[k][c];
            tmp[r][c] = s;
        }
    }
    memcpy(out, tmp, sizeof(tmp));
}

static int rs_ensure_scratch(ow_render_scene *s, uint32_t vc, uint32_t ic)
{
    if (vc > 0x10000000u || ic > 0x10000000u) {
        return -1;
    }
    if (vc > s->scratch_vcap) {
        uint32_t ncap = (s->scratch_vcap == 0u) ? 512u : s->scratch_vcap;
        ow_gpu_vertex *nv;
        while (ncap < vc) {
            if (ncap >= 0x40000000u) { ncap = vc; break; }
            ncap *= 2u;
        }
        nv = (ow_gpu_vertex *)realloc(s->scratch_verts, (size_t)ncap * sizeof(ow_gpu_vertex));
        if (nv == NULL) return -1;
        s->scratch_verts = nv;
        s->scratch_vcap  = ncap;
    }
    if (ic > s->scratch_icap) {
        uint32_t ncap = (s->scratch_icap == 0u) ? 1024u : s->scratch_icap;
        uint32_t *ni;
        while (ncap < ic) {
            if (ncap >= 0x40000000u) { ncap = ic; break; }
            ncap *= 2u;
        }
        ni = (uint32_t *)realloc(s->scratch_idx, (size_t)ncap * sizeof(uint32_t));
        if (ni == NULL) return -1;
        s->scratch_idx  = ni;
        s->scratch_icap = ncap;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Dynamic Switch-Split World DPC Loader
 * --------------------------------------------------------------------------- */

static void rs_group_free(ow_rs_mesh_group *g)
{
    uint32_t i;
    if (g == NULL) return;
    for (i = 0u; i < g->count; i++) {
        free(g->buckets[i].batch.verts);
        free(g->buckets[i].batch.indices);
    }
    free(g->buckets);
    memset(g, 0, sizeof(*g));
}

static void rs_world_free(ow_render_scene *s)
{
    uint32_t i, st;
    if (s == NULL) return;
    rs_group_free(&s->static_world);
    for (i = 0u; i < s->switch_count && i < OW_DPC_MAX_SWITCHES; i++) {
        for (st = 0u; st < OW_RS_MAX_SWITCH_STATES; st++) {
            rs_group_free(&s->switches[i].states[st]);
        }
    }
    s->switch_count    = 0u;
    s->has_split_world = 0;
}

static int rs_batch_push_tri(ow_dpc_batch *b, const ow_gpu_vertex tri[3])
{
    uint32_t base = b->vcount;
    if (b->vcount > 0x3FFFFFFCu || b->icount > 0x3FFFFFFCu) {
        return -1;
    }
    if (b->vcount + 3u > b->vcap) {
        uint32_t ncap = (b->vcap == 0u) ? 128u : (b->vcap * 2u);
        ow_gpu_vertex *nv = (ow_gpu_vertex *)realloc(b->verts, (size_t)ncap * sizeof(ow_gpu_vertex));
        if (nv == NULL) return -1;
        b->verts = nv;
        b->vcap  = ncap;
    }
    if (b->icount + 3u > b->icap) {
        uint32_t ncap = (b->icap == 0u) ? 128u : (b->icap * 2u);
        uint32_t *ni = (uint32_t *)realloc(b->indices, (size_t)ncap * sizeof(uint32_t));
        if (ni == NULL) return -1;
        b->indices = ni;
        b->icap    = ncap;
    }
    memcpy(b->verts + base, tri, 3u * sizeof(ow_gpu_vertex));
    b->indices[b->icount++] = base + 0u;
    b->indices[b->icount++] = base + 1u;
    b->indices[b->icount++] = base + 2u;
    b->vcount += 3u;
    return 0;
}

static ow_dpc_batch *rs_group_get_batch(ow_rs_mesh_group *g, int32_t tex_slot,
                                        uint32_t blend_mode, uint32_t wrap_uv)
{
    uint32_t i;
    for (i = 0u; i < g->count; i++) {
        if (g->buckets[i].tex_slot == tex_slot &&
            g->buckets[i].batch.blend_mode == blend_mode) {
            if (wrap_uv) g->buckets[i].batch.wrap_uv = 1u;
            return &g->buckets[i].batch;
        }
    }
    if (g->count >= g->cap) {
        uint32_t ncap = (g->cap == 0u) ? 8u : (g->cap * 2u);
        ow_rs_mesh_bucket *nb = (ow_rs_mesh_bucket *)realloc(
            g->buckets, (size_t)ncap * sizeof(ow_rs_mesh_bucket));
        if (nb == NULL) return NULL;
        g->buckets = nb;
        g->cap     = ncap;
    }
    memset(&g->buckets[g->count], 0, sizeof(ow_rs_mesh_bucket));
    g->buckets[g->count].tex_slot         = tex_slot;
    g->buckets[g->count].batch.blend_mode = blend_mode;
    g->buckets[g->count].batch.wrap_uv    = wrap_uv;
    return &g->buckets[g->count++].batch;
}

static void rs_emit_world_mesh(const uint8_t *data, size_t size, uint32_t base,
                               uint32_t mesh_off, float rot[3][3],
                               const float move[3], float scale,
                               const ow_tpc_bank *tpc, ow_rs_mesh_group *target)
{
    uint32_t vbase = 0u, p = 0u, n_polys, pi;
    /* Directional sun vector (warm sunlight from upper-northeast + hemisphere fill) */
    const float sun_x = 0.44f, sun_y = 0.34f, sun_z = 0.83f;

    if (target == NULL || (size_t)mesh_off + 0x14u > size) return;
    if (rs_dpc_at(rs_rd32(data + mesh_off + 4u), base, size, &vbase) != 0) return;
    if (rs_dpc_at(rs_rd32(data + mesh_off + 0x0Cu), base, size, &p) != 0) return;
    n_polys = rs_rd32(data + mesh_off + 0x10u);

    for (pi = 0u; pi < n_polys; pi++) {
        uint8_t lw, kind, uv_count, repeat_uv;
        uint32_t colour;
        uint16_t slots[4];
        int32_t tex_slot = -1;
        uint16_t uvs[4][2];
        ow_gpu_vertex corners[4];
        int n_corners = 0, ci;
        float nx, ny, nz, wnx, wny, wnz, ndotl, hemi, shade_r, shade_g, shade_b;
        uint8_t br, bg, bb;

        if ((size_t)p + 0x1Cu > size) break;
        lw = data[p + 2u];
        if (lw == 0u) break;

        slots[0]  = rs_rd16(data + p + 4u);
        slots[1]  = rs_rd16(data + p + 6u);
        slots[2]  = rs_rd16(data + p + 8u);
        slots[3]  = rs_rd16(data + p + 10u);
        kind      = data[p + 0x12u] & 7u;
        colour    = rs_rd32(data + p + 0x18u) & 0xFFFFFFu;
        uv_count  = data[p] & 0x7Fu;
        repeat_uv = (data[p] & 0x80u) ? 1u : 0u;

        nx = (float)rs_rd16s(data + p + 12u) / 4096.0f;
        ny = (float)rs_rd16s(data + p + 14u) / 4096.0f;
        nz = (float)rs_rd16s(data + p + 16u) / 4096.0f;
        wnx = rot[0][0] * nx + rot[0][1] * ny + rot[0][2] * nz;
        wny = rot[1][0] * nx + rot[1][1] * ny + rot[1][2] * nz;
        wnz = rot[2][0] * nx + rot[2][1] * ny + rot[2][2] * nz;
        ndotl = fmaxf(0.0f, wnx * sun_x + wny * sun_y + wnz * sun_z);
        hemi  = 0.5f + 0.5f * wnz;
        shade_r = 0.42f + 0.16f * hemi + 0.46f * ndotl;
        shade_g = 0.44f + 0.16f * hemi + 0.43f * ndotl;
        shade_b = 0.48f + 0.18f * hemi + 0.36f * ndotl;
        if (shade_r > 1.0f) shade_r = 1.0f;
        if (shade_g > 1.0f) shade_g = 1.0f;
        if (shade_b > 1.0f) shade_b = 1.0f;

        br = rs_clamp_u8((float)((colour >> 16) & 0xFFu) * shade_r);
        bg = rs_clamp_u8((float)((colour >> 8) & 0xFFu) * shade_g);
        bb = rs_clamp_u8((float)(colour & 0xFFu) * shade_b);
        if (br == 0u && bg == 0u && bb == 0u) {
            br = rs_clamp_u8(196.0f * shade_r);
            bg = rs_clamp_u8(196.0f * shade_g);
            bb = rs_clamp_u8(196.0f * shade_b);
        }

        memset(uvs, 0, sizeof(uvs));
        if (tpc != NULL && uv_count >= 3u && uv_count <= 4u) {
            uint64_t uv_at64 = (uint64_t)p + 0x18u + 4u * (uint64_t)((data[p + 0x13u] >> 4) & 7u);
            if (uv_at64 + (uint64_t)uv_count * 4u + 2u <= (uint64_t)size) {
                uint32_t uv_at = (uint32_t)uv_at64;
                uint32_t ui;
                uint16_t tword;
                for (ui = 0u; ui < uv_count; ui++) {
                    uvs[ui][0] = rs_rd16(data + uv_at + ui * 4u);
                    uvs[ui][1] = rs_rd16(data + uv_at + ui * 4u + 2u);
                }
                tword = rs_rd16(data + uv_at + uv_count * 4u);
                tex_slot = (int32_t)(tword & 0x1FFu);
                if (tex_slot < 0 || (uint32_t)tex_slot >= tpc->count ||
                    (uint32_t)tex_slot >= OW_RS_MAX_WORLD_TEX) {
                    tex_slot = -1;
                }
            }
        }

        if (kind == 3u || kind == 4u) {
            static const int ord_tri[3]  = { 0, 2, 1 };
            static const int ord_quad[4] = { 0, 3, 2, 1 };
            const int *ord = (kind == 4u) ? ord_quad : ord_tri;
            float tw = (tex_slot >= 0 && tpc != NULL && tpc->tex[tex_slot].width > 0u)
                     ? (float)tpc->tex[tex_slot].width : 1.0f;
            float th = (tex_slot >= 0 && tpc != NULL && tpc->tex[tex_slot].height > 0u)
                     ? (float)tpc->tex[tex_slot].height : 1.0f;
            n_corners = (kind == 4u) ? 4 : 3;

            for (ci = 0; ci < n_corners; ci++) {
                int sidx = ord[ci];
                uint64_t voff64 = (uint64_t)vbase + (uint64_t)slots[sidx] * 8u;
                uint32_t voff;
                float vx, vy, vz;
                if (voff64 + 6u > (uint64_t)size) {
                    n_corners = 0;
                    break;
                }
                voff = (uint32_t)voff64;
                vx = (float)rs_rd16s(data + voff + 0u);
                vy = (float)rs_rd16s(data + voff + 2u);
                vz = (float)rs_rd16s(data + voff + 4u);

                corners[ci].x = (rot[0][0] * vx + rot[0][1] * vy + rot[0][2] * vz) * scale + move[0];
                corners[ci].y = (rot[1][0] * vx + rot[1][1] * vy + rot[1][2] * vz) * scale + move[1];
                corners[ci].z = (rot[2][0] * vx + rot[2][1] * vy + rot[2][2] * vz) * scale + move[2];
                corners[ci].w = 1.0f;
                corners[ci].u = (tex_slot >= 0 && (uint32_t)sidx < uv_count)
                              ? ((float)uvs[sidx][0] / tw) : 0.0f;
                corners[ci].v = (tex_slot >= 0 && (uint32_t)sidx < uv_count)
                              ? ((float)uvs[sidx][1] / th) : 0.0f;
                corners[ci].rgba[0] = (tex_slot >= 0) ? rs_clamp_u8(255.0f * shade_r) : br;
                corners[ci].rgba[1] = (tex_slot >= 0) ? rs_clamp_u8(255.0f * shade_g) : bg;
                corners[ci].rgba[2] = (tex_slot >= 0) ? rs_clamp_u8(255.0f * shade_b) : bb;
                corners[ci].rgba[3] = 255u;
                corners[ci].view_dist = 0.0f;
            }

            if (n_corners >= 3) {
                uint32_t bmode = (tex_slot >= 0 && tpc != NULL && tpc->tex[tex_slot].see_through)
                               ? (uint32_t)OW_BLEND_ALPHA_KEY
                               : (uint32_t)OW_BLEND_OPAQUE;
                ow_dpc_batch *b = rs_group_get_batch(target, tex_slot, bmode, repeat_uv);
                if (b != NULL) {
                    ow_gpu_vertex t0[3];
                    t0[0] = corners[0]; t0[1] = corners[1]; t0[2] = corners[2];
                    (void)rs_batch_push_tri(b, t0);
                    if (n_corners == 4) {
                        ow_gpu_vertex t1[3];
                        t1[0] = corners[0]; t1[1] = corners[2]; t1[2] = corners[3];
                        (void)rs_batch_push_tri(b, t1);
                    }
                }
            }
        }
        if ((size_t)p + (size_t)lw * 4u > size) {
            break;
        }
        p += (uint32_t)lw * 4u;
    }
}

typedef struct rs_dpc_frame {
    uint32_t offset;
    float    rot[3][3];
    float    move[3];
    float    scale;
    int32_t  shift;
    int32_t  sw_idx;   /* -1 = static world, else index into scene->switches[] */
    uint32_t sw_state; /* switch child state 0..OW_RS_MAX_SWITCH_STATES-1 */
} rs_dpc_frame;

static int rs_load_split_world_dpc(ow_render_scene *scene, const ow_vfs *vfs,
                                   const char *env_stem)
{
    char dpc_rel[256], tpc_rel[256];
    uint8_t *data = NULL;
    size_t size = 0u;
    ow_tpc_bank tpc;
    int has_tpc = 0;
    uint32_t base, ver, root_shift, roots_off = 0u, root_cnt, i;
    rs_dpc_frame *stack = NULL;
    size_t sp = 0u, scap = 512u;
    uint32_t visited = 0u;

    rs_world_free(scene);
    if (vfs == NULL || env_stem == NULL || env_stem[0] == '\0') {
        return -1;
    }

    snprintf(dpc_rel, sizeof(dpc_rel), "structs/%s.dpc", env_stem);
    if (ow_vfs_read_all(vfs, dpc_rel, &data, &size) != OW_VFS_OK) {
        return -1;
    }
    if (size < 0x18u || memcmp(data, "DCPM", 4u) != 0) {
        ow_vfs_free(data);
        return -1;
    }
    ver = rs_rd32(data + 4u);
    if (ver != 0x43u) {
        ow_vfs_free(data);
        return -1;
    }

    memset(&tpc, 0, sizeof(tpc));
    snprintf(tpc_rel, sizeof(tpc_rel), "structs/%s.tpc", env_stem);
    if (ow_tpc_load_vfs(vfs, tpc_rel, &tpc) == 0) {
        has_tpc = 1;
    }

    base       = rs_rd32(data + 0x0Cu);
    root_shift = rs_rd32(data + 0x10u);
    if (rs_dpc_at(rs_rd32(data + 0x14u), base, size, &roots_off) != 0 ||
        (size_t)roots_off + 4u > size) {
        if (has_tpc) ow_tpc_free(&tpc);
        ow_vfs_free(data);
        return -1;
    }
    root_cnt = rs_rd32(data + roots_off);
    if ((uint64_t)root_cnt > ((uint64_t)size - (uint64_t)roots_off - 4u) / 4u) {
        if (has_tpc) ow_tpc_free(&tpc);
        ow_vfs_free(data);
        return -1;
    }

    stack = (rs_dpc_frame *)calloc(scap, sizeof(rs_dpc_frame));
    if (stack == NULL) {
        if (has_tpc) ow_tpc_free(&tpc);
        ow_vfs_free(data);
        return -1;
    }

    for (i = 0u; i < root_cnt; i++) {
        uint32_t ridx = root_cnt - 1u - i;
        uint32_t roff = 0u;
        if (rs_dpc_at(rs_rd32(data + roots_off + 4u + ridx * 4u), base, size, &roff) == 0) {
            rs_dpc_frame fr;
            memset(&fr, 0, sizeof(fr));
            fr.offset = roff;
            fr.rot[0][0] = fr.rot[1][1] = fr.rot[2][2] = 1.0f;
            fr.scale  = 1.0f;
            fr.shift  = (int32_t)root_shift;
            fr.sw_idx = -1;
            if (sp < scap) {
                stack[sp++] = fr;
            }
        }
    }

    while (sp > 0u) {
        rs_dpc_frame cur = stack[--sp];
        uint32_t o = cur.offset;
        uint8_t op;
        uint32_t kids[256];
        int32_t kid_sw[256];
        uint32_t kid_st[256];
        uint32_t nkids = 0u;

        if ((size_t)o >= size || visited++ >= 262144u) {
            continue;
        }
        op = data[o];

        if ((op == 1u  && (size_t)o + 0x16u <= size && (data[o + 0x15u] & 2u)) ||
            (op == 4u  && (size_t)o + 0x14u <= size && (data[o + 0x13u] & 2u)) ||
            (op == 5u  && (size_t)o + 0x38u <= size && (data[o + 0x37u] & 2u)) ||
            (op == 11u && (size_t)o + 0x05u <= size && (data[o + 0x04u] & 2u))) {
            continue;
        }

        if (op == 0u) {
            ow_rs_mesh_group *dst = &scene->static_world;
            if (cur.sw_idx >= 0 && (uint32_t)cur.sw_idx < scene->switch_count &&
                cur.sw_state < OW_RS_MAX_SWITCH_STATES) {
                dst = &scene->switches[cur.sw_idx].states[cur.sw_state];
            }
            rs_emit_world_mesh(data, size, base, o, cur.rot, cur.move, cur.scale,
                               has_tpc ? &tpc : NULL, dst);
            continue;
        } else if (op == 1u) {
            if ((size_t)o + 0x18u <= size) {
                uint16_t sid = rs_rd16(data + o + 2u);
                uint32_t cnt = data[o + 0x14u];
                /* Special groups 6000/6010/6020 carry 2D HUD sprite tables, not 3D world geometry. */
                if (sid == 6000u || sid == 6010u || sid == 6020u) {
                    continue;
                }
                for (i = 0u; i < cnt && nkids < 256u; i++) {
                    uint32_t ch = 0u;
                    if ((size_t)o + 0x18u + (size_t)i * 4u + 4u <= size &&
                        rs_dpc_at(rs_rd32(data + o + 0x18u + i * 4u), base, size, &ch) == 0) {
                        kids[nkids]   = ch;
                        kid_sw[nkids] = cur.sw_idx;
                        kid_st[nkids] = cur.sw_state;
                        nkids++;
                    }
                }
            }
        } else if (op == 2u) {
            if ((size_t)o + 0x14u <= size) {
                uint32_t cnt = rs_rd32(data + o + 0x10u);
                uint32_t max_cnt = (uint32_t)(((uint64_t)size - (uint64_t)o - 0x14u) / 4u);
                uint32_t best_near = 0xFFFFFFFFu, best_ch = 0u;
                int found_zero = 0, found_any = 0;
                if (cnt > max_cnt) {
                    cnt = max_cnt;
                }
                for (i = 0u; i < cnt; i++) {
                    uint32_t rec = 0u, ch = 0u;
                    if ((uint64_t)o + 0x14u + (uint64_t)i * 4u + 4u > (uint64_t)size) {
                        break;
                    }
                    if (rs_dpc_at(rs_rd32(data + o + 0x14u + i * 4u), base, size, &rec) == 0 &&
                        (uint64_t)rec + 12u <= (uint64_t)size) {
                        uint32_t far_d  = rs_rd32(data + rec + 0u);
                        uint32_t near_d = rs_rd32(data + rec + 4u);
                        if (rs_dpc_at(rs_rd32(data + rec + 8u), base, size, &ch) == 0) {
                            if (near_d == 0u && far_d > 0u && !found_zero) {
                                best_ch    = ch;
                                found_zero = 1;
                                break;
                            }
                            if (!found_any || near_d < best_near) {
                                best_near = near_d;
                                best_ch   = ch;
                                found_any = 1;
                            }
                        }
                    }
                }
                if (found_zero || (cnt > 1u && found_any)) {
                    kids[nkids]   = best_ch;
                    kid_sw[nkids] = cur.sw_idx;
                    kid_st[nkids] = cur.sw_state;
                    nkids++;
                }
            }
        } else if (op == 3u) {
            if ((size_t)o + 0x20u <= size) {
                uint32_t cnt = data[o + 0x0Bu];
                uint32_t sel = data[o + 0x0Cu];
                if (sel < cnt && (size_t)o + 0x20u + (size_t)sel * 4u + 4u <= size) {
                    uint32_t ch = 0u;
                    if (rs_dpc_at(rs_rd32(data + o + 0x20u + sel * 4u), base, size, &ch) == 0) {
                        kids[nkids]   = ch;
                        kid_sw[nkids] = cur.sw_idx;
                        kid_st[nkids] = cur.sw_state;
                        nkids++;
                    }
                }
            }
        } else if (op == 4u) {
            if ((size_t)o + 0x14u <= size) {
                float tf[3];
                uint32_t cnt = data[o + 0x12u];
                tf[0] = (float)rs_rd32s(data + o + 4u);
                tf[1] = (float)rs_rd32s(data + o + 8u);
                tf[2] = (float)rs_rd32s(data + o + 12u);
                for (i = 0u; i < 3u; i++) {
                    cur.move[i] += cur.scale * (cur.rot[i][0] * tf[0] +
                                                cur.rot[i][1] * tf[1] +
                                                cur.rot[i][2] * tf[2]);
                }
                for (i = 0u; i < cnt && nkids < 256u; i++) {
                    uint32_t ch = 0u;
                    if ((size_t)o + 0x14u + (size_t)i * 4u + 4u <= size &&
                        rs_dpc_at(rs_rd32(data + o + 0x14u + i * 4u), base, size, &ch) == 0) {
                        kids[nkids]   = ch;
                        kid_sw[nkids] = cur.sw_idx;
                        kid_st[nkids] = cur.sw_state;
                        nkids++;
                    }
                }
            }
        } else if (op == 5u) {
            if ((size_t)o + 0x38u <= size) {
                float local[3][3], tf[3];
                uint32_t cnt = data[o + 0x36u];
                int r, c;
                for (c = 0; c < 3; c++) {
                    for (r = 0; r < 3; r++) {
                        local[r][c] = (float)rs_rd32s(data + o + 4u + (uint32_t)(c * 3 + r) * 4u) / 4096.0f;
                    }
                }
                tf[0] = (float)rs_rd32s(data + o + 0x28u);
                tf[1] = (float)rs_rd32s(data + o + 0x2Cu);
                tf[2] = (float)rs_rd32s(data + o + 0x30u);
                for (r = 0; r < 3; r++) {
                    cur.move[r] += cur.scale * (cur.rot[r][0] * tf[0] +
                                                cur.rot[r][1] * tf[1] +
                                                cur.rot[r][2] * tf[2]);
                }
                rs_mat3_mul(cur.rot, local, cur.rot);
                for (i = 0u; i < cnt && nkids < 256u; i++) {
                    uint32_t ch = 0u;
                    if ((size_t)o + 0x38u + (size_t)i * 4u + 4u <= size &&
                        rs_dpc_at(rs_rd32(data + o + 0x38u + i * 4u), base, size, &ch) == 0) {
                        kids[nkids]   = ch;
                        kid_sw[nkids] = cur.sw_idx;
                        kid_st[nkids] = cur.sw_state;
                        nkids++;
                    }
                }
            }
        } else if (op == 9u) {
            /* Switch node: extract ALL states (0..min(cnt, 4)-1) for live toggle/destroy visibility! */
            if ((size_t)o + 0x10u <= size) {
                uint16_t sid = rs_rd16(data + o + 2u);
                uint8_t  cnt = data[o + 6u];
                uint8_t  sel = data[o + 7u];
                if (cur.sw_idx < 0 && scene->switch_count < OW_DPC_MAX_SWITCHES) {
                    int32_t sw_i = (int32_t)scene->switch_count++;
                    ow_rs_switch_geom *sg = &scene->switches[sw_i];
                    uint32_t s;
                    memset(sg, 0, sizeof(*sg));
                    sg->node_offset = o;
                    sg->special_id  = sid;
                    sg->child_count = cnt;
                    for (s = 0u; s < (uint32_t)cnt && s < OW_RS_MAX_SWITCH_STATES && nkids < 256u; s++) {
                        uint32_t ch = 0u;
                        if ((size_t)o + 0x10u + (size_t)s * 4u + 4u <= size &&
                            rs_dpc_at(rs_rd32(data + o + 0x10u + s * 4u), base, size, &ch) == 0) {
                            kids[nkids]   = ch;
                            kid_sw[nkids] = sw_i;
                            kid_st[nkids] = s;
                            nkids++;
                        }
                    }
                } else if (sel < cnt && (size_t)o + 0x10u + (size_t)sel * 4u + 4u <= size) {
                    uint32_t ch = 0u;
                    if (rs_dpc_at(rs_rd32(data + o + 0x10u + (uint32_t)sel * 4u), base, size, &ch) == 0) {
                        kids[nkids]   = ch;
                        kid_sw[nkids] = cur.sw_idx;
                        kid_st[nkids] = cur.sw_state;
                        nkids++;
                    }
                }
            }
        } else if (op == 11u) {
            if ((size_t)o + 0x10u <= size) {
                uint32_t ch = 0u;
                if (rs_dpc_at(rs_rd32(data + o + 0x0Cu), base, size, &ch) == 0 ||
                    rs_dpc_at(rs_rd32(data + o + 0x08u), base, size, &ch) == 0) {
                    kids[nkids]   = ch;
                    kid_sw[nkids] = cur.sw_idx;
                    kid_st[nkids] = cur.sw_state;
                    nkids++;
                }
            }
        } else if (op == 12u) {
            if ((size_t)o + 0x08u <= size) {
                int32_t child_shift = (int32_t)rs_rd16(data + o + 4u);
                uint32_t cnt        = rs_rd16(data + o + 6u);
                int32_t diff        = cur.shift - child_shift;
                if (diff > 24) diff = 24;
                if (diff < -24) diff = -24;
                cur.scale *= powf(2.0f, (float)diff);
                cur.shift  = child_shift;
                for (i = 0u; i < cnt && nkids < 256u; i++) {
                    uint32_t ch = 0u;
                    if ((size_t)o + 0x08u + (size_t)i * 4u + 4u <= size &&
                        rs_dpc_at(rs_rd32(data + o + 0x08u + i * 4u), base, size, &ch) == 0) {
                        kids[nkids]   = ch;
                        kid_sw[nkids] = cur.sw_idx;
                        kid_st[nkids] = cur.sw_state;
                        nkids++;
                    }
                }
            }
        } else if (op == 15u) {
            if ((size_t)o + 0x0Cu <= size) {
                uint32_t cnt = data[o + 0x0Au];
                for (i = 0u; i < cnt && nkids < 256u; i++) {
                    uint32_t ch = 0u;
                    if ((size_t)o + 0x0Cu + (size_t)i * 4u + 4u <= size &&
                        rs_dpc_at(rs_rd32(data + o + 0x0Cu + i * 4u), base, size, &ch) == 0) {
                        kids[nkids]   = ch;
                        kid_sw[nkids] = cur.sw_idx;
                        kid_st[nkids] = cur.sw_state;
                        nkids++;
                    }
                }
            }
        }

        for (i = 0u; i < nkids; i++) {
            uint32_t k = nkids - 1u - i;
            rs_dpc_frame nxt = cur;
            nxt.offset   = kids[k];
            nxt.sw_idx   = kid_sw[k];
            nxt.sw_state = kid_st[k];
            if (sp >= scap) {
                size_t ncap = scap * 2u;
                rs_dpc_frame *ns;
                if (ncap > 65536u) break;
                ns = (rs_dpc_frame *)realloc(stack, ncap * sizeof(rs_dpc_frame));
                if (ns == NULL) break;
                stack = ns;
                scap  = ncap;
            }
            stack[sp++] = nxt;
        }
    }

    free(stack);
    if (has_tpc) ow_tpc_free(&tpc);
    ow_vfs_free(data);
    scene->has_split_world = 1;
    return 0;
}

/* ---------------------------------------------------------------------------
 * Skeleton & Motion Clip Cache (units.ff + motion.ff)
 * --------------------------------------------------------------------------- */

static void rs_load_motion_clips(ow_render_scene *s, const ow_asset_archives *archives)
{
    static const char *const k_clip_names[2][OW_CLIP_COUNT] = {
        { "mstand1.mc", "mwalk1.mc", "mrun1.mc", "mglide1.mc", "mrock1.mc", "mdeath1.mc" },
        { "fstand1.mc", "fwalk1.mc", "frun1.mc", "fglide1.mc", "frock1.mc", "fdeath1.mc" }
    };
    int g, c;

    if (s == NULL || archives == NULL || archives->motion_ff == NULL) {
        return;
    }
    for (g = 0; g < 2; g++) {
        for (c = 0; c < OW_CLIP_COUNT; c++) {
            if (!s->clip_loaded[g][c]) {
                if (ow_mc_load_ff(archives->motion_ff, k_clip_names[g][c], &s->clips[g][c]) == 0) {
                    s->clip_loaded[g][c] = 1;
                }
            }
        }
    }
}

static float rs_compute_skel_z_bias(const ow_dpc_skeleton *skel)
{
    float mats[OW_SKEL_MAX_BONES][16];
    uint32_t n, m, vi;
    float min_z = 1e9f;
    int any = 0;

    ow_skeleton_eval_mc(skel, NULL, 0.0f, 1, mats);
    for (n = 0u; n < skel->node_count && n < OW_SKEL_MAX_NODES; n++) {
        const ow_dpc_bone_node *bn = &skel->nodes[n];
        const float *mat;
        if (bn->bone_id >= OW_SKEL_MAX_BONES) continue;
        mat = mats[bn->bone_id];
        for (m = 0u; m < bn->mesh_count; m++) {
            const ow_dpc_batch *b = &bn->meshes[m].batch;
            for (vi = 0u; vi < b->vcount; vi++) {
                float x = b->verts[vi].x;
                float y = b->verts[vi].y;
                float z = b->verts[vi].z;
                float wz = mat[2] * x + mat[6] * y + mat[10] * z + mat[14];
                if (!any || wz < min_z) {
                    min_z = wz;
                    any = 1;
                }
            }
        }
    }
    if (!any) return 0.0f;
    /* Align feet (min_z) to -96 world units (sim feet mover offset = (0,0,-96)). */
    if (min_z < -105.0f || min_z > -10.0f) {
        return -96.0f - min_z;
    }
    return 0.0f;
}

static ow_rs_skel_entry *rs_get_or_load_skel(ow_render_scene *s, const char *dpc_name)
{
    uint32_t i;
    const char *base;
    ow_rs_skel_entry *ent;
    int has_mc = 0;

    if (s == NULL || dpc_name == NULL || dpc_name[0] == '\0') {
        return NULL;
    }
    base = rs_basename(dpc_name);
    for (i = 0u; i < s->skel_count; i++) {
        if (rs_ci_eq(s->skels[i].name, base)) {
            return s->skels[i].loaded ? &s->skels[i] : NULL;
        }
    }
    if (s->archives == NULL || s->archives->units_ff == NULL ||
        s->skel_count >= OW_RS_MAX_SKEL_CACHE) {
        return NULL;
    }

    ent = &s->skels[s->skel_count++];
    memset(ent, 0, sizeof(*ent));
    rs_copy_str(ent->name, sizeof(ent->name), base);

    if (ow_skeleton_load_ff(s->archives->units_ff, base, &ent->skel) != 0) {
        ent->loaded = 0;
        return NULL;
    }

    for (i = 1u; i < OW_SKEL_MAX_BONES; i++) {
        if (ent->skel.bone_to_node[i] >= 0) {
            has_mc = 1;
            break;
        }
    }
    ent->has_mc_bones  = has_mc;
    ent->z_bias        = rs_compute_skel_z_bias(&ent->skel);
    ent->tex_slot_base = s->next_unit_tex_slot;
    if (ent->skel.has_tpc &&
        s->next_unit_tex_slot + ent->skel.tpc.count <= OW_RENDERER_MAX_TEXTURES) {
        s->next_unit_tex_slot += ent->skel.tpc.count;
    } else {
        ent->tex_slot_base = OW_RENDERER_MAX_TEXTURES; /* no slots left -> untextured */
    }
    ent->loaded = 1;
    s->unit_textures_uploaded = 0;
    return ent;
}

static void rs_upload_unit_textures(ow_render_scene *s, ow_renderer *ren)
{
    uint32_t i, t;
    if (s == NULL || ren == NULL) return;
    for (i = 0u; i < s->skel_count; i++) {
        const ow_rs_skel_entry *ent = &s->skels[i];
        if (!ent->loaded || !ent->skel.has_tpc) continue;
        if (ent->tex_slot_base >= OW_RENDERER_MAX_TEXTURES) continue;
        for (t = 0u; t < ent->skel.tpc.count; t++) {
            uint32_t slot = ent->tex_slot_base + t;
            if (slot < OW_RENDERER_MAX_TEXTURES) {
                (void)ow_renderer_upload_texture(ren, slot, &ent->skel.tpc.tex[t]);
            }
        }
    }
    s->uploaded_ren           = ren;
    s->unit_textures_uploaded = 1;
}

static const char *rs_suit_dpc_name(int32_t suit_class, int32_t gender)
{
    static const char *const k_male[5] = {
        "inf_ma.dpc", "scout_ma.dpc", "combat_ma.dpc", "assault_ma.dpc", "dread_ma.dpc"
    };
    static const char *const k_female[5] = {
        "inf_fa.dpc", "scout_fa.dpc", "combat_fa.dpc", "assault_fa.dpc", "dread_fa.dpc"
    };
    if (suit_class < 0) suit_class = 0;
    if (suit_class > 4) suit_class = 4;
    return gender ? k_female[suit_class] : k_male[suit_class];
}

/* ---------------------------------------------------------------------------
 * 3D Primitive Drawing Helpers (Skybox, Spheres, Boxes, Cones, Ribbons, Flags)
 * --------------------------------------------------------------------------- */

static void rs_draw_skybox(ow_renderer *ren, const ow_sim *sim, const ow_camera *cam)
{
    const ow_p3_atmosphere *atmo = &sim->mission.atmosphere;
    float radius = fminf(cam->zfar * 0.70f, 26000.0f);
    uint8_t hz[3], zn[3], gnd[3];
    ow_gpu_vertex verts[32];
    uint32_t idx[96];
    uint32_t vi = 0u, ii = 0u;
    int seg;
    const int k_segs = 12;
    ow_draw_state st;

    if (radius < 4000.0f) radius = 4000.0f;

    /* Derive atmospheric zenith, horizon, and nadir colors from mission atmosphere */
    if (atmo->bg_rgb[0] == 0u && atmo->bg_rgb[1] == 0u && atmo->bg_rgb[2] == 0u &&
        atmo->fog_rgb[0] == 0u && atmo->fog_rgb[1] == 0u && atmo->fog_rgb[2] == 0u) {
        zn[0]  = 10u; zn[1]  = 16u; zn[2]  = 34u;
        hz[0]  = 34u; hz[1]  = 52u; hz[2]  = 78u;
        gnd[0] = 16u; gnd[1] = 20u; gnd[2] = 28u;
    } else {
        zn[0]  = rs_clamp_u8((float)atmo->bg_rgb[0] * 0.65f + 12.0f);
        zn[1]  = rs_clamp_u8((float)atmo->bg_rgb[1] * 0.72f + 16.0f);
        zn[2]  = rs_clamp_u8((float)atmo->bg_rgb[2] * 0.90f + 28.0f);
        hz[0]  = atmo->fog_enabled ? atmo->fog_rgb[0] : rs_clamp_u8((float)atmo->bg_rgb[0] * 1.15f + 18.0f);
        hz[1]  = atmo->fog_enabled ? atmo->fog_rgb[1] : rs_clamp_u8((float)atmo->bg_rgb[1] * 1.15f + 18.0f);
        hz[2]  = atmo->fog_enabled ? atmo->fog_rgb[2] : rs_clamp_u8((float)atmo->bg_rgb[2] * 1.10f + 22.0f);
        gnd[0] = rs_clamp_u8((float)hz[0] * 0.45f);
        gnd[1] = rs_clamp_u8((float)hz[1] * 0.45f);
        gnd[2] = rs_clamp_u8((float)hz[2] * 0.45f);
    }

    /* Vertex 0 = zenith, Vertex 1 = nadir */
    memset(verts, 0, sizeof(verts));
    verts[0].x = cam->eye[0];
    verts[0].y = cam->eye[1];
    verts[0].z = cam->eye[2] + radius;
    verts[0].w = 1.0f;
    verts[0].rgba[0] = zn[0]; verts[0].rgba[1] = zn[1]; verts[0].rgba[2] = zn[2]; verts[0].rgba[3] = 255u;

    verts[1].x = cam->eye[0];
    verts[1].y = cam->eye[1];
    verts[1].z = cam->eye[2] - radius * 0.55f;
    verts[1].w = 1.0f;
    verts[1].rgba[0] = gnd[0]; verts[1].rgba[1] = gnd[1]; verts[1].rgba[2] = gnd[2]; verts[1].rgba[3] = 255u;

    vi = 2u;
    for (seg = 0; seg < k_segs; seg++) {
        float ang = (float)seg * (2.0f * OW_PI_F / (float)k_segs);
        float ca = cosf(ang), sa = sinf(ang);
        /* Horizon ring */
        verts[vi].x = cam->eye[0] + ca * radius;
        verts[vi].y = cam->eye[1] + sa * radius;
        verts[vi].z = cam->eye[2] - radius * 0.04f;
        verts[vi].w = 1.0f;
        verts[vi].rgba[0] = hz[0]; verts[vi].rgba[1] = hz[1]; verts[vi].rgba[2] = hz[2]; verts[vi].rgba[3] = 255u;
        vi++;
    }

    for (seg = 0; seg < k_segs; seg++) {
        uint32_t a = 2u + (uint32_t)seg;
        uint32_t b = 2u + (uint32_t)((seg + 1) % k_segs);
        /* Upper dome */
        idx[ii++] = 0u; idx[ii++] = b; idx[ii++] = a;
        /* Lower horizon skirt */
        idx[ii++] = 1u; idx[ii++] = a; idx[ii++] = b;
    }

    memset(&st, 0, sizeof(st));
    st.texture_slot = -1;
    st.blend_mode   = OW_BLEND_OPAQUE;
    st.fog_enabled  = 0u;
    st.primitive    = OW_PRIM_TRIANGLES;
    st.depth_test   = 0u;
    st.depth_write  = 0u;
    (void)ow_renderer_draw_primitives(ren, verts, vi, idx, ii, &st);

    /* Subtle directional sun disc glow in the upper sky */
    {
        float sx = cam->eye[0] + 0.44f * radius * 0.85f;
        float sy = cam->eye[1] + 0.34f * radius * 0.85f;
        float sz = cam->eye[2] + 0.83f * radius * 0.85f;
        float sr = radius * 0.065f;
        ow_gpu_vertex sun[5];
        static const uint32_t sidx[12] = { 0,1,2, 0,2,3, 0,3,4, 0,4,1 };
        memset(sun, 0, sizeof(sun));
        sun[0].x = sx;      sun[0].y = sy;      sun[0].z = sz;      sun[0].w = 1.0f;
        sun[1].x = sx - sr; sun[1].y = sy + sr; sun[1].z = sz;      sun[1].w = 1.0f;
        sun[2].x = sx + sr; sun[2].y = sy - sr; sun[2].z = sz;      sun[2].w = 1.0f;
        sun[3].x = sx;      sun[3].y = sy;      sun[3].z = sz + sr; sun[3].w = 1.0f;
        sun[4].x = sx;      sun[4].y = sy;      sun[4].z = sz - sr; sun[4].w = 1.0f;
        sun[0].rgba[0] = 255u; sun[0].rgba[1] = 244u; sun[0].rgba[2] = 210u; sun[0].rgba[3] = 175u;
        for (seg = 1; seg < 5; seg++) {
            sun[seg].rgba[0] = 255u; sun[seg].rgba[1] = 210u; sun[seg].rgba[2] = 140u; sun[seg].rgba[3] = 0u;
        }
        st.blend_mode = OW_BLEND_ADDITIVE;
        (void)ow_renderer_draw_primitives(ren, sun, 5u, sidx, 12u, &st);
    }
}

static void rs_draw_box(ow_renderer *ren, const float center[3],
                        float hx, float hy, float hz, float yaw_rad,
                        const uint8_t rgba[4], uint32_t blend_mode,
                        uint32_t fog_en, const float eye[3])
{
    static const uint32_t idx[36] = {
        0,1,2, 0,2,3,  4,6,5, 4,7,6,
        0,4,5, 0,5,1,  1,5,6, 1,6,2,
        2,6,7, 2,7,3,  3,7,4, 3,4,0
    };
    ow_gpu_vertex v[8];
    ow_draw_state st;
    float cy = cosf(yaw_rad), sy = sinf(yaw_rad);
    float dist = rs_dist3(center, eye);
    int i;

    for (i = 0; i < 8; i++) {
        float lx = (i == 1 || i == 2 || i == 5 || i == 6) ? hx : -hx;
        float ly = (i == 2 || i == 3 || i == 6 || i == 7) ? hy : -hy;
        float lz = (i >= 4) ? hz : -hz;
        float shade = (i >= 4) ? 1.0f : 0.72f;
        v[i].x = center[0] + lx * cy + ly * sy;
        v[i].y = center[1] - lx * sy + ly * cy;
        v[i].z = center[2] + lz;
        v[i].w = 1.0f;
        v[i].u = 0.0f;
        v[i].v = 0.0f;
        v[i].rgba[0] = rs_clamp_u8((float)rgba[0] * shade);
        v[i].rgba[1] = rs_clamp_u8((float)rgba[1] * shade);
        v[i].rgba[2] = rs_clamp_u8((float)rgba[2] * shade);
        v[i].rgba[3] = rgba[3];
        v[i].view_dist = dist;
    }

    memset(&st, 0, sizeof(st));
    st.texture_slot = -1;
    st.blend_mode   = blend_mode;
    st.fog_enabled  = fog_en;
    st.primitive    = OW_PRIM_TRIANGLES;
    st.depth_test   = 1u;
    st.depth_write  = (blend_mode == OW_BLEND_OPAQUE) ? 1u : 0u;
    (void)ow_renderer_draw_primitives(ren, v, 8u, idx, 36u, &st);
}

static void rs_draw_octahedron(ow_renderer *ren, const float center[3],
                               float r_xy, float r_z, float yaw_rad,
                               const uint8_t rgba[4], uint32_t blend_mode,
                               const float eye[3])
{
    static const uint32_t idx[24] = {
        0,2,3, 0,3,4, 0,4,5, 0,5,2,
        1,3,2, 1,4,3, 1,5,4, 1,2,5
    };
    ow_gpu_vertex v[6];
    ow_draw_state st;
    float cy = cosf(yaw_rad), sy = sinf(yaw_rad);
    float dist = rs_dist3(center, eye);
    int i;

    memset(v, 0, sizeof(v));
    v[0].x = center[0]; v[0].y = center[1]; v[0].z = center[2] + r_z;
    v[1].x = center[0]; v[1].y = center[1]; v[1].z = center[2] - r_z;
    v[2].x = center[0] + r_xy * cy; v[2].y = center[1] - r_xy * sy; v[2].z = center[2];
    v[3].x = center[0] + r_xy * sy; v[3].y = center[1] + r_xy * cy; v[3].z = center[2];
    v[4].x = center[0] - r_xy * cy; v[4].y = center[1] + r_xy * sy; v[4].z = center[2];
    v[5].x = center[0] - r_xy * sy; v[5].y = center[1] - r_xy * cy; v[5].z = center[2];

    for (i = 0; i < 6; i++) {
        float sh = (i == 0) ? 1.0f : ((i == 1) ? 0.65f : 0.86f);
        v[i].w = 1.0f;
        v[i].rgba[0] = rs_clamp_u8((float)rgba[0] * sh);
        v[i].rgba[1] = rs_clamp_u8((float)rgba[1] * sh);
        v[i].rgba[2] = rs_clamp_u8((float)rgba[2] * sh);
        v[i].rgba[3] = rgba[3];
        v[i].view_dist = dist;
    }

    memset(&st, 0, sizeof(st));
    st.texture_slot = -1;
    st.blend_mode   = blend_mode;
    st.fog_enabled  = (blend_mode == OW_BLEND_ADDITIVE) ? 0u : 1u;
    st.primitive    = OW_PRIM_TRIANGLES;
    st.depth_test   = 1u;
    st.depth_write  = (blend_mode == OW_BLEND_OPAQUE) ? 1u : 0u;
    (void)ow_renderer_draw_primitives(ren, v, 6u, idx, 24u, &st);
}

static void rs_draw_ribbon(ow_renderer *ren, const float a[3], const float b[3],
                           float half_w, const uint8_t ca[4], const uint8_t cb[4],
                           const float eye[3])
{
    static const uint32_t idx[12] = { 0,1,2, 0,2,3, 4,5,6, 4,6,7 };
    ow_gpu_vertex v[8];
    ow_draw_state st;
    float dx = b[0] - a[0], dy = b[1] - a[1];
    float len2 = sqrtf(dx * dx + dy * dy);
    float px = (len2 > 0.001f) ? (-dy / len2 * half_w) : half_w;
    float py = (len2 > 0.001f) ? (dx / len2 * half_w) : 0.0f;
    float da = rs_dist3(a, eye), db = rs_dist3(b, eye);
    int i;

    memset(v, 0, sizeof(v));
    /* Horizontal cross-ribbon */
    v[0].x = a[0] - px; v[0].y = a[1] - py; v[0].z = a[2];
    v[1].x = a[0] + px; v[1].y = a[1] + py; v[1].z = a[2];
    v[2].x = b[0] + px; v[2].y = b[1] + py; v[2].z = b[2];
    v[3].x = b[0] - px; v[3].y = b[1] - py; v[3].z = b[2];
    /* Vertical cross-ribbon */
    v[4].x = a[0]; v[4].y = a[1]; v[4].z = a[2] - half_w;
    v[5].x = a[0]; v[5].y = a[1]; v[5].z = a[2] + half_w;
    v[6].x = b[0]; v[6].y = b[1]; v[6].z = b[2] + half_w;
    v[7].x = b[0]; v[7].y = b[1]; v[7].z = b[2] - half_w;

    for (i = 0; i < 8; i++) {
        int is_b = (i == 2 || i == 3 || i == 6 || i == 7);
        v[i].w = 1.0f;
        memcpy(v[i].rgba, is_b ? cb : ca, 4u);
        v[i].view_dist = is_b ? db : da;
    }

    memset(&st, 0, sizeof(st));
    st.texture_slot = -1;
    st.blend_mode   = OW_BLEND_ADDITIVE;
    st.fog_enabled  = 0u;
    st.primitive    = OW_PRIM_TRIANGLES;
    st.depth_test   = 1u;
    st.depth_write  = 0u;
    (void)ow_renderer_draw_primitives(ren, v, 8u, idx, 12u, &st);
}

/* Articulated stylized fallback figure when units.ff is absent (synthetic tests). */
static void rs_draw_fallback_unit(ow_renderer *ren, const float pos[3], float yaw_deg,
                                  const uint8_t body_col[4], float anim_t, int moving,
                                  int glider, int jet_on, const float eye[3])
{
    float yaw_d = isfinite(yaw_deg) ? fmodf(yaw_deg, 360.0f) : 0.0f;
    float yaw_r = yaw_d * (OW_PI_F / 180.0f);
    float cy = cosf(yaw_r), sy = sinf(yaw_r);
    float stride = moving ? sinf(anim_t * 9.0f) * 18.0f : 0.0f;
    float c[3];
    uint8_t dark[4], visor[4] = { 96u, 240u, 255u, 255u };

    dark[0] = (uint8_t)(body_col[0] / 2u);
    dark[1] = (uint8_t)(body_col[1] / 2u);
    dark[2] = (uint8_t)(body_col[2] / 2u);
    dark[3] = body_col[3];

    /* Torso */
    c[0] = pos[0]; c[1] = pos[1]; c[2] = pos[2] + 8.0f;
    rs_draw_box(ren, c, 28.0f, 18.0f, 36.0f, yaw_r, body_col, OW_BLEND_OPAQUE, 1u, eye);
    /* Helmet */
    c[2] = pos[2] + 58.0f;
    rs_draw_box(ren, c, 16.0f, 16.0f, 16.0f, yaw_r, body_col, OW_BLEND_OPAQUE, 1u, eye);
    /* Visor */
    c[0] = pos[0] + sy * 14.0f; c[1] = pos[1] + cy * 14.0f; c[2] = pos[2] + 60.0f;
    rs_draw_box(ren, c, 12.0f, 5.0f, 6.0f, yaw_r, visor, OW_BLEND_OPAQUE, 1u, eye);
    /* Left & right legs */
    c[0] = pos[0] - cy * 14.0f + sy * stride;
    c[1] = pos[1] + sy * 14.0f + cy * stride;
    c[2] = pos[2] - 54.0f;
    rs_draw_box(ren, c, 11.0f, 11.0f, 38.0f, yaw_r, dark, OW_BLEND_OPAQUE, 1u, eye);
    c[0] = pos[0] + cy * 14.0f - sy * stride;
    c[1] = pos[1] - sy * 14.0f - cy * stride;
    c[2] = pos[2] - 54.0f;
    rs_draw_box(ren, c, 11.0f, 11.0f, 38.0f, yaw_r, dark, OW_BLEND_OPAQUE, 1u, eye);
    /* Rifle barrel */
    c[0] = pos[0] + cy * 26.0f + sy * 28.0f;
    c[1] = pos[1] - sy * 26.0f + cy * 28.0f;
    c[2] = pos[2] + 12.0f;
    rs_draw_box(ren, c, 6.0f, 28.0f, 6.0f, yaw_r, dark, OW_BLEND_OPAQUE, 1u, eye);

    if (glider) {
        uint8_t wing_c[4] = { 160u, 220u, 255u, 210u };
        c[0] = pos[0] - sy * 16.0f; c[1] = pos[1] - cy * 16.0f; c[2] = pos[2] + 30.0f;
        rs_draw_box(ren, c, 130.0f, 28.0f, 4.0f, yaw_r, wing_c, OW_BLEND_SEMI_TRANS, 1u, eye);
    }
    if (jet_on) {
        uint8_t flame[4] = { 255u, 165u, 48u, 210u };
        c[0] = pos[0] - sy * 22.0f; c[1] = pos[1] - cy * 22.0f; c[2] = pos[2] - 28.0f;
        rs_draw_octahedron(ren, c, 14.0f, 44.0f, yaw_r, flame, OW_BLEND_ADDITIVE, eye);
    }
}

/* Render an evaluated ow_dpc_skeleton in world space with directional lighting & cloak support. */
static void rs_draw_skeleton(ow_render_scene *s, ow_renderer *ren,
                             const ow_rs_skel_entry *ent,
                             const ow_mc_motion *clip, float anim_time_s, int loop,
                             const float pos[3], float yaw_deg,
                             const uint8_t tint[4], int cloaked,
                             int glider, int jet_on, const float eye[3])
{
    float bone_mats[OW_SKEL_MAX_BONES][16];
    float yaw_d = isfinite(yaw_deg) ? fmodf(yaw_deg, 360.0f) : 0.0f;
    float yaw_r = yaw_d * (OW_PI_F / 180.0f);
    float cy = cosf(yaw_r), sy = sinf(yaw_r);
    uint32_t n, m, vi;
    float base_z = pos[2] + ent->z_bias;

    /* Ensure lazily-loaded unit textures are uploaded BEFORE the first draw. */
    if (!s->unit_textures_uploaded || s->uploaded_ren != ren) {
        rs_upload_unit_textures(s, ren);
    }

    ow_skeleton_eval_mc(&ent->skel, ent->has_mc_bones ? clip : NULL,
                        anim_time_s, loop, bone_mats);

    for (n = 0u; n < ent->skel.node_count && n < OW_SKEL_MAX_NODES; n++) {
        const ow_dpc_bone_node *bn = &ent->skel.nodes[n];
        const float *bm;
        if (bn->bone_id >= OW_SKEL_MAX_BONES || bn->mesh_count == 0u) {
            continue;
        }
        bm = bone_mats[bn->bone_id];

        for (m = 0u; m < bn->mesh_count; m++) {
            const ow_dpc_bone_mesh *sub = &bn->meshes[m];
            const ow_dpc_batch *b = &sub->batch;
            ow_draw_state st;
            int32_t slot = -1;

            if (b->icount == 0u || b->vcount == 0u) continue;
            if (rs_ensure_scratch(s, b->vcount, b->icount) != 0) continue;

            if (sub->texture_slot >= 0 &&
                ent->tex_slot_base + (uint32_t)sub->texture_slot < OW_RENDERER_MAX_TEXTURES) {
                slot = (int32_t)(ent->tex_slot_base + (uint32_t)sub->texture_slot);
            }

            for (vi = 0u; vi < b->vcount; vi++) {
                const ow_gpu_vertex *src = &b->verts[vi];
                ow_gpu_vertex *dst = &s->scratch_verts[vi];
                /* Bone-local -> model space */
                float mx = bm[0] * src->x + bm[4] * src->y + bm[8]  * src->z + bm[12];
                float my = bm[1] * src->x + bm[5] * src->y + bm[9]  * src->z + bm[13];
                float mz = bm[2] * src->x + bm[6] * src->y + bm[10] * src->z + bm[14];
                /* Model space -> world space:
                 * Evaluated Outwars unit skeletons face -Y (visor/rifle) with
                 * backpack at +Y and right arm at -X, while world forward is
                 * (+sin(yaw), +cos(yaw)) and world right is (+cos(yaw), -sin(yaw)).
                 * Rotate model space 180 deg around +Z before applying Rz(-yaw):
                 *   (-mx, -my) -> world ( -mx*cy - my*sy, +mx*sy - my*cy ). */
                float wx = pos[0] - mx * cy - my * sy;
                float wy = pos[1] + mx * sy - my * cy;
                float wz = base_z + mz;
                float dx = wx - eye[0];
                float dy = wy - eye[1];
                float dz = wz - eye[2];

                dst->x = wx;
                dst->y = wy;
                dst->z = wz;
                dst->w = 1.0f;
                dst->u = src->u;
                dst->v = src->v;
                if (slot >= 0) {
                    dst->rgba[0] = (uint8_t)(((uint32_t)src->rgba[0] * (uint32_t)tint[0]) / 255u);
                    dst->rgba[1] = (uint8_t)(((uint32_t)src->rgba[1] * (uint32_t)tint[1]) / 255u);
                    dst->rgba[2] = (uint8_t)(((uint32_t)src->rgba[2] * (uint32_t)tint[2]) / 255u);
                } else {
                    dst->rgba[0] = (uint8_t)(((uint32_t)src->rgba[0] * (uint32_t)tint[0]) / 255u);
                    dst->rgba[1] = (uint8_t)(((uint32_t)src->rgba[1] * (uint32_t)tint[1]) / 255u);
                    dst->rgba[2] = (uint8_t)(((uint32_t)src->rgba[2] * (uint32_t)tint[2]) / 255u);
                }
                dst->rgba[3] = cloaked ? 84u : 255u;
                dst->view_dist = sqrtf(dx * dx + dy * dy + dz * dz);
            }
            memcpy(s->scratch_idx, b->indices, (size_t)b->icount * sizeof(uint32_t));

            memset(&st, 0, sizeof(st));
            st.texture_slot = slot;
            st.blend_mode   = cloaked ? (uint32_t)OW_BLEND_SEMI_TRANS : b->blend_mode;
            st.fog_enabled  = 1u;
            st.primitive    = OW_PRIM_TRIANGLES;
            st.wrap_uv      = b->wrap_uv;
            st.depth_test   = 1u;
            st.depth_write  = cloaked ? 0u : 1u;
            (void)ow_renderer_draw_primitives(ren, s->scratch_verts, b->vcount,
                                              s->scratch_idx, b->icount, &st);
        }
    }

    /* Deployed glider wings & jetpack thruster flame cones */
    if (glider) {
        uint8_t wing_c[4] = { 170u, 224u, 255u, 210u };
        float wc[3];
        wc[0] = pos[0] - sy * 18.0f;
        wc[1] = pos[1] - cy * 18.0f;
        wc[2] = pos[2] + 34.0f;
        rs_draw_box(ren, wc, 138.0f, 30.0f, 4.0f, yaw_r, wing_c, OW_BLEND_SEMI_TRANS, 1u, eye);
    }
    if (jet_on) {
        uint8_t f_outer[4] = { 255u, 148u, 36u, 200u };
        uint8_t f_core[4]  = { 255u, 240u, 160u, 230u };
        float fc[3];
        float flicker = 0.85f + 0.30f * sinf(s->time_s * 42.0f);
        fc[0] = pos[0] - sy * 24.0f;
        fc[1] = pos[1] - cy * 24.0f;
        fc[2] = pos[2] - 26.0f;
        rs_draw_octahedron(ren, fc, 14.0f * flicker, 46.0f * flicker, yaw_r, f_outer, OW_BLEND_ADDITIVE, eye);
        rs_draw_octahedron(ren, fc, 7.0f * flicker, 26.0f * flicker, yaw_r, f_core, OW_BLEND_ADDITIVE, eye);
    }
}

static void rs_draw_mesh_group(ow_renderer *ren, ow_rs_mesh_group *g, const float eye[3])
{
    uint32_t i, vi;
    ow_draw_state st;

    memset(&st, 0, sizeof(st));
    st.fog_enabled     = 1u;
    st.is_screen_space = 0u;
    st.primitive       = OW_PRIM_TRIANGLES;
    st.depth_test      = 1u;
    st.depth_write     = 1u;

    for (i = 0u; i < g->count; i++) {
        ow_dpc_batch *b = &g->buckets[i].batch;
        if (b->icount == 0u) continue;
        for (vi = 0u; vi < b->vcount; vi++) {
            float dx = b->verts[vi].x - eye[0];
            float dy = b->verts[vi].y - eye[1];
            float dz = b->verts[vi].z - eye[2];
            b->verts[vi].view_dist = sqrtf(dx * dx + dy * dy + dz * dz);
        }
        st.texture_slot = g->buckets[i].tex_slot;
        st.blend_mode   = b->blend_mode;
        st.wrap_uv      = b->wrap_uv;
        (void)ow_renderer_draw_primitives(ren, b->verts, b->vcount, b->indices, b->icount, &st);
    }
}

/* ---------------------------------------------------------------------------
 * FX Pool Ingestion & Dynamic Visual Effects
 * --------------------------------------------------------------------------- */

static void rs_ingest_fx(ow_render_scene *s, const ow_sim *sim, uint32_t dt_ms)
{
    float dt_s = (float)dt_ms * 0.001f;
    uint32_t i;

    for (i = 0u; i < OW_RS_MAX_FX_POOL; i++) {
        if (!s->fx_pool[i].active) continue;
        s->fx_pool[i].age_s += dt_s;
        if (s->fx_pool[i].age_s >= s->fx_pool[i].max_age_s) {
            s->fx_pool[i].active = 0;
        }
    }

    if (sim->tick == s->last_fx_tick) {
        return;
    }
    s->last_fx_tick = sim->tick;

    for (i = 0u; i < sim->fx_event_count && i < OW_SIM_MAX_FX_EVENTS; i++) {
        const ow_sim_fx_event *ev = &sim->fx_events[i];
        uint32_t slot;
        if (ev->kind == OW_FX_EVT_NONE) continue;
        for (slot = 0u; slot < OW_RS_MAX_FX_POOL; slot++) {
            if (!s->fx_pool[slot].active) break;
        }
        if (slot >= OW_RS_MAX_FX_POOL) slot = i % OW_RS_MAX_FX_POOL;

        s->fx_pool[slot].active     = 1;
        s->fx_pool[slot].kind       = ev->kind;
        s->fx_pool[slot].pos[0]     = (float)ev->pos[0];
        s->fx_pool[slot].pos[1]     = (float)ev->pos[1];
        s->fx_pool[slot].pos[2]     = (float)ev->pos[2];
        s->fx_pool[slot].end_pos[0] = (float)ev->end_pos[0];
        s->fx_pool[slot].end_pos[1] = (float)ev->end_pos[1];
        s->fx_pool[slot].end_pos[2] = (float)ev->end_pos[2];
        s->fx_pool[slot].radius     = (ev->radius > 1.0f) ? ev->radius : 120.0f;
        s->fx_pool[slot].age_s      = 0.0f;
        s->fx_pool[slot].max_age_s  = (ev->ttl_ms > 0u) ? ((float)ev->ttl_ms * 0.001f) : 0.65f;
        memcpy(s->fx_pool[slot].rgba, ev->rgba, 4u);
        if (s->fx_pool[slot].rgba[3] == 0u) {
            s->fx_pool[slot].rgba[0] = 255u;
            s->fx_pool[slot].rgba[1] = 170u;
            s->fx_pool[slot].rgba[2] = 64u;
            s->fx_pool[slot].rgba[3] = 240u;
        }
    }
}

static void rs_draw_ctf_flag(ow_renderer *ren, const ow_flag_state *fl,
                             float time_s, const float eye[3])
{
    uint8_t pole_col[4] = { 200u, 210u, 224u, 255u };
    uint8_t flag_col[4];
    float c[3];
    float flutter = sinf(time_s * 6.5f) * 0.22f;

    if (!fl->active) return;

    /* 0x0AFA blue (team 0) / 0x0AFB red (team 1) */
    if (fl->team == 0) {
        flag_col[0] = 48u; flag_col[1] = 144u; flag_col[2] = 255u; flag_col[3] = 255u;
    } else {
        flag_col[0] = 255u; flag_col[1] = 56u; flag_col[2] = 48u; flag_col[3] = 255u;
    }

    /* Base pedestal at home_pos */
    c[0] = (float)fl->home_pos[0];
    c[1] = (float)fl->home_pos[1];
    c[2] = (float)fl->home_pos[2] - 80.0f;
    rs_draw_box(ren, c, 72.0f, 72.0f, 12.0f, 0.0f, flag_col, OW_BLEND_SEMI_TRANS, 1u, eye);

    /* Flag pole & fluttering pennant at live flag pos */
    c[0] = (float)fl->pos[0];
    c[1] = (float)fl->pos[1];
    c[2] = (float)fl->pos[2] + 70.0f;
    rs_draw_box(ren, c, 5.0f, 5.0f, 150.0f, 0.0f, pole_col, OW_BLEND_OPAQUE, 1u, eye);

    c[0] = (float)fl->pos[0] + 46.0f * cosf(flutter);
    c[1] = (float)fl->pos[1] + 46.0f * sinf(flutter);
    c[2] = (float)fl->pos[2] + 185.0f;
    rs_draw_box(ren, c, 46.0f, 4.0f, 34.0f, flutter, flag_col, OW_BLEND_OPAQUE, 1u, eye);
}

/* ---------------------------------------------------------------------------
 * Public Lifecycle & Frame Entrypoints
 * --------------------------------------------------------------------------- */

int ow_render_scene_init(ow_render_scene **out_scene, const ow_vfs *vfs,
                         const ow_asset_archives *archives)
{
    ow_render_scene *s;
    if (out_scene == NULL) return -1;
    *out_scene = NULL;

    s = (ow_render_scene *)calloc(1u, sizeof(ow_render_scene));
    if (s == NULL) return -1;

    s->vfs                = vfs;
    s->archives           = archives;
    s->next_unit_tex_slot = OW_RS_UNIT_TEX_BASE;
    rs_load_motion_clips(s, archives);

    *out_scene = s;
    return 0;
}

void ow_render_scene_shutdown(ow_render_scene *scene)
{
    uint32_t i;
    int g, c;
    if (scene == NULL) return;

    rs_world_free(scene);
    for (i = 0u; i < scene->skel_count; i++) {
        if (scene->skels[i].loaded) {
            ow_skeleton_free(&scene->skels[i].skel);
        }
    }
    for (g = 0; g < 2; g++) {
        for (c = 0; c < OW_CLIP_COUNT; c++) {
            if (scene->clip_loaded[g][c]) {
                ow_mc_free(&scene->clips[g][c]);
            }
        }
    }
    free(scene->scratch_verts);
    free(scene->scratch_idx);
    free(scene);
}

int ow_render_scene_load_mission(ow_render_scene *scene, const ow_sim *sim,
                                 const ow_vfs *vfs, const ow_asset_archives *archives,
                                 ow_renderer *ren)
{
    uint32_t i;
    if (scene == NULL || sim == NULL) {
        return -1;
    }

    scene->vfs                    = vfs;
    scene->archives               = archives;
    scene->time_s                 = 0.0f;
    scene->last_fx_tick           = 0u;
    scene->unit_textures_uploaded = 0;
    memset(scene->player_anim, 0, sizeof(scene->player_anim));
    memset(scene->unit_anim, 0, sizeof(scene->unit_anim));
    memset(scene->fx_pool, 0, sizeof(scene->fx_pool));

    rs_load_motion_clips(scene, archives);

    /* Split world DPC into static geometry + dynamic switch state buckets */
    if (vfs != NULL && sim->mission.environment_stem[0] != '\0') {
        (void)rs_load_split_world_dpc(scene, vfs, sim->mission.environment_stem);
    } else {
        rs_world_free(scene);
    }

    /* Pre-warm suit & mission unit skeletons from units.ff */
    if (archives != NULL && archives->units_ff != NULL) {
        (void)rs_get_or_load_skel(scene, rs_suit_dpc_name(sim->player.combat.suit_class,
                                                          sim->player.combat.gender));
        for (i = 0u; i < sim->mission.unit_count && i < OW_MIS_MAX_UNITS; i++) {
            if (sim->mission.units[i].unit_file[0] != '\0') {
                (void)rs_get_or_load_skel(scene, sim->mission.units[i].unit_file);
            }
        }
    }

    if (ren != NULL) {
        rs_upload_unit_textures(scene, ren);
    }
    return 0;
}

int ow_render_scene_draw_frame(ow_render_scene *scene, const ow_sim *sim,
                               ow_renderer *ren, const ow_camera *cam,
                               uint32_t dt_ms)
{
    uint32_t i;
    float dt_s = (float)((dt_ms > 0u) ? dt_ms : OW_SIM_DEFAULT_DT_MS) * 0.001f;

    if (scene == NULL || sim == NULL || ren == NULL || cam == NULL || !sim->loaded) {
        return 0;
    }

    if (!scene->unit_textures_uploaded || scene->uploaded_ren != ren) {
        rs_upload_unit_textures(scene, ren);
    }

    scene->time_s += dt_s;
    rs_ingest_fx(scene, sim, (dt_ms > 0u) ? dt_ms : OW_SIM_DEFAULT_DT_MS);

    /* 1. Skybox dome / atmospheric horizon gradient */
    rs_draw_skybox(ren, sim, cam);

    /* 2. World DPC geometry + live dynamic switch visibility */
    if (scene->has_split_world) {
        rs_draw_mesh_group(ren, &scene->static_world, cam->eye);
        for (i = 0u; i < scene->switch_count; i++) {
            ow_rs_switch_geom *sg = &scene->switches[i];
            uint8_t state = 0u;
            int destroyed = 0;
            uint32_t si;

            /* Find matching live switch in sim->dpc.switches[] */
            for (si = 0u; si < sim->dpc.switch_count; si++) {
                if (sim->dpc.switches[si].node_offset == sg->node_offset) {
                    state     = sim->dpc.switches[si].state;
                    destroyed = sim->dpc.switches[si].destroyed;
                    break;
                }
            }
            if (destroyed && sg->child_count <= 1u) {
                continue; /* Destroyed single-state structure hidden */
            }
            if (destroyed && state == 0u && sg->child_count > 1u) {
                state = 1u;
            }
            if (state < OW_RS_MAX_SWITCH_STATES) {
                rs_draw_mesh_group(ren, &sg->states[state], cam->eye);
            }
        }
    } else if (sim->has_dpc) {
        /* Fallback when raw DPC wasn't on VFS (synthetic in-memory DPC tests) */
        ow_draw_state st;
        memset(&st, 0, sizeof(st));
        st.fog_enabled = 1u;
        st.primitive   = OW_PRIM_TRIANGLES;
        st.depth_test  = 1u;
        st.depth_write = 1u;
        st.wrap_uv     = 1u;

        if (sim->dpc.untextured.icount > 0u) {
            uint32_t vc = sim->dpc.untextured.vcount;
            uint32_t ic = sim->dpc.untextured.icount;
            if (rs_ensure_scratch(scene, vc, ic) == 0) {
                uint32_t vi;
                memcpy(scene->scratch_verts, sim->dpc.untextured.verts, (size_t)vc * sizeof(ow_gpu_vertex));
                memcpy(scene->scratch_idx, sim->dpc.untextured.indices, (size_t)ic * sizeof(uint32_t));
                for (vi = 0u; vi < vc; vi++) {
                    float dx = scene->scratch_verts[vi].x - cam->eye[0];
                    float dy = scene->scratch_verts[vi].y - cam->eye[1];
                    float dz = scene->scratch_verts[vi].z - cam->eye[2];
                    scene->scratch_verts[vi].view_dist = sqrtf(dx * dx + dy * dy + dz * dz);
                }
                st.texture_slot = -1;
                st.blend_mode   = OW_BLEND_OPAQUE;
                (void)ow_renderer_draw_primitives(ren, scene->scratch_verts, vc,
                                                  scene->scratch_idx, ic, &st);
            }
        }
        for (i = 0u; i < OW_RENDERER_MAX_TEXTURES; i++) {
            const ow_dpc_batch *b = &sim->dpc.textured[i];
            if (b->icount == 0u) continue;
            if (rs_ensure_scratch(scene, b->vcount, b->icount) == 0) {
                uint32_t vi;
                memcpy(scene->scratch_verts, b->verts, (size_t)b->vcount * sizeof(ow_gpu_vertex));
                memcpy(scene->scratch_idx, b->indices, (size_t)b->icount * sizeof(uint32_t));
                for (vi = 0u; vi < b->vcount; vi++) {
                    float dx = scene->scratch_verts[vi].x - cam->eye[0];
                    float dy = scene->scratch_verts[vi].y - cam->eye[1];
                    float dz = scene->scratch_verts[vi].z - cam->eye[2];
                    scene->scratch_verts[vi].view_dist = sqrtf(dx * dx + dy * dy + dz * dz);
                }
                st.texture_slot = (int32_t)i;
                st.blend_mode   = b->blend_mode;
                st.wrap_uv      = b->wrap_uv;
                (void)ow_renderer_draw_primitives(ren, scene->scratch_verts, b->vcount,
                                                  scene->scratch_idx, b->icount, &st);
            }
        }
    }

    /* 3. Local player (visible in 3rd-person and Free camera modes) */
    if (sim->player.camera_mode != OW_CAM_FIRST_PERSON && sim->player.hp > 0) {
        ow_rs_entity_anim *pa = &scene->player_anim[0];
        float ppos[3] = {
            (float)sim->player.pos[0],
            (float)sim->player.pos[1],
            (float)sim->player.pos[2]
        };
        float hspd = sqrtf(sim->player.vel[0] * sim->player.vel[0] +
                           sim->player.vel[1] * sim->player.vel[1]);
        int gender = sim->player.combat.gender ? 1 : 0;
        int clip_id = OW_CLIP_STAND;
        int jet_on = (!sim->player.grounded && sim->player.jets_enabled &&
                      sim->player.jet_fuel > 0 &&
                      ((sim->input.actions & OW_SIM_ACT_JUMP) != 0u || sim->player.vel[2] > 60.0f));
        int cloaked = (sim->player.cloak_ms > 0 || sim->player.combat.cloak_ticks > 0);
        ow_rs_skel_entry *sk = rs_get_or_load_skel(scene,
            rs_suit_dpc_name(sim->player.combat.suit_class, gender));
        uint8_t white[4] = { 255u, 255u, 255u, 255u };
        uint8_t fb_col[4] = { 64u, 220u, 255u, 255u };

        if (sim->player.combat.glider_active || jet_on) {
            clip_id = OW_CLIP_GLIDE;
        } else if (sim->player.fire_cooldown_ms > 0) {
            clip_id = OW_CLIP_FIRE;
        } else if (hspd > 520.0f) {
            clip_id = OW_CLIP_RUN;
        } else if (hspd > 40.0f) {
            clip_id = OW_CLIP_WALK;
        }
        pa->anim_time_s += dt_s * ((hspd > 520.0f) ? 1.25f : 1.0f);

        if (sk != NULL) {
            const ow_mc_motion *mc = scene->clip_loaded[gender][clip_id]
                                   ? &scene->clips[gender][clip_id] : NULL;
            rs_draw_skeleton(scene, ren, sk, mc, pa->anim_time_s, 1,
                             ppos, sim->player.yaw_deg, white, cloaked,
                             sim->player.combat.glider_active, jet_on, cam->eye);
        } else {
            rs_draw_fallback_unit(ren, ppos, sim->player.yaw_deg, fb_col,
                                  pa->anim_time_s, hspd > 40.0f,
                                  sim->player.combat.glider_active, jet_on, cam->eye);
        }
    }

    /* 4. Remote MP players (slots != local_player_slot) */
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        const ow_sim_remote_player *rp = &sim->players[i];
        ow_rs_entity_anim *pa = &scene->player_anim[i];
        float rpos[3];
        float hspd;
        int gender, clip_id;
        ow_rs_skel_entry *sk;
        uint8_t tint[4];

        if (!rp->active || (int32_t)i == sim->local_player_slot) continue;
        if (!rp->alive && pa->death_time_s > 2.0f) continue;

        rpos[0] = (float)rp->pos[0];
        rpos[1] = (float)rp->pos[1];
        rpos[2] = (float)rp->pos[2];
        hspd    = sqrtf(rp->vel[0] * rp->vel[0] + rp->vel[1] * rp->vel[1]);
        gender  = rp->combat.gender ? 1 : 0;

        if (!rp->alive) {
            clip_id = OW_CLIP_DEATH;
            pa->death_time_s += dt_s;
        } else {
            pa->death_time_s = 0.0f;
            if (rp->combat.glider_active || !rp->grounded) clip_id = OW_CLIP_GLIDE;
            else if (hspd > 520.0f) clip_id = OW_CLIP_RUN;
            else if (hspd > 40.0f)  clip_id = OW_CLIP_WALK;
            else clip_id = OW_CLIP_STAND;
            pa->anim_time_s += dt_s;
        }

        if (rp->combat.team == 0) {
            tint[0] = 180u; tint[1] = 225u; tint[2] = 255u; tint[3] = 255u;
        } else {
            tint[0] = 255u; tint[1] = 175u; tint[2] = 170u; tint[3] = 255u;
        }
        sk = rs_get_or_load_skel(scene, rs_suit_dpc_name(rp->combat.suit_class, gender));
        if (sk != NULL) {
            const ow_mc_motion *mc = scene->clip_loaded[gender][clip_id]
                                   ? &scene->clips[gender][clip_id] : NULL;
            rs_draw_skeleton(scene, ren, sk, mc,
                             rp->alive ? pa->anim_time_s : pa->death_time_s,
                             rp->alive ? 1 : 0, rpos, rp->yaw_deg, tint,
                             rp->combat.cloak_ticks > 0,
                             rp->combat.glider_active, !rp->grounded, cam->eye);
        } else {
            rs_draw_fallback_unit(ren, rpos, rp->yaw_deg, tint,
                                  pa->anim_time_s, hspd > 40.0f,
                                  rp->combat.glider_active, !rp->grounded, cam->eye);
        }
    }

    /* 5. Mission AI units (friendlies, enemies, turrets, neutral craft) */
    for (i = 0u; i < sim->unit_count && i < OW_MIS_MAX_UNITS; i++) {
        const ow_sim_unit *u = &sim->units[i];
        const ow_mis_unit *mu = &sim->mission.units[i];
        ow_rs_entity_anim *ua = &scene->unit_anim[i];
        float upos[3];
        float speed = 0.0f;
        int clip_id = OW_CLIP_STAND;
        ow_rs_skel_entry *sk = NULL;
        uint8_t tint[4] = { 255u, 255u, 255u, 255u };
        uint8_t fb_col[4];

        if (!u->active) continue;
        if (u->is_player || (int32_t)i == sim->player.unit_index) continue;

        if (!u->alive) {
            if (!ua->was_alive && ua->death_time_s >= 2.0f) continue;
            ua->was_alive = 0;
            ua->death_time_s += dt_s;
            if (ua->death_time_s >= 2.0f) continue;
            clip_id = OW_CLIP_DEATH;
        } else {
            if (ua->initialized && dt_s > 0.001f) {
                float dx = (float)((int64_t)u->pos[0] - (int64_t)ua->last_pos[0]);
                float dy = (float)((int64_t)u->pos[1] - (int64_t)ua->last_pos[1]);
                speed = sqrtf(dx * dx + dy * dy) / dt_s;
            }
            ua->last_pos[0] = u->pos[0];
            ua->last_pos[1] = u->pos[1];
            ua->last_pos[2] = u->pos[2];
            ua->initialized = 1;
            ua->was_alive   = 1;
            ua->death_time_s = 0.0f;
            ua->anim_time_s += dt_s;

            if (u->fire_cd_ticks > 0) clip_id = OW_CLIP_FIRE;
            else if (speed > 450.0f)  clip_id = OW_CLIP_RUN;
            else if (speed > 30.0f)   clip_id = OW_CLIP_WALK;
            else                      clip_id = OW_CLIP_STAND;
        }

        upos[0] = (float)u->pos[0];
        upos[1] = (float)u->pos[1];
        upos[2] = (float)u->pos[2];

        if (mu->unit_file[0] != '\0') {
            sk = rs_get_or_load_skel(scene, mu->unit_file);
        }
        if (sk == NULL && u->side == 0) {
            sk = rs_get_or_load_skel(scene, "scout_ma.dpc");
        }

        if (u->side == 0) {
            fb_col[0] = 64u; fb_col[1] = 232u; fb_col[2] = 112u; fb_col[3] = 255u;
        } else if (u->side == 1) {
            fb_col[0] = 240u; fb_col[1] = 72u; fb_col[2] = 56u; fb_col[3] = 255u;
        } else {
            fb_col[0] = 240u; fb_col[1] = 216u; fb_col[2] = 64u; fb_col[3] = 255u;
        }

        if (sk != NULL) {
            const ow_mc_motion *mc = (sk->has_mc_bones && scene->clip_loaded[0][clip_id])
                                   ? &scene->clips[0][clip_id] : NULL;
            float t_use = u->alive ? ((u->anim_time_s > 0.0f) ? u->anim_time_s : ua->anim_time_s)
                                   : ua->death_time_s;
            rs_draw_skeleton(scene, ren, sk, mc, t_use, u->alive ? 1 : 0,
                             upos, u->yaw_deg, tint, 0, 0, 0, cam->eye);
        } else {
            rs_draw_fallback_unit(ren, upos, u->yaw_deg, fb_col,
                                  ua->anim_time_s, speed > 30.0f, 0, 0, cam->eye);
        }
    }

    /* 6. Glowing Pickups */
    for (i = 0u; i < sim->pickup_count; i++) {
        const ow_sim_pickup *pk = &sim->pickups[i];
        float c[3];
        uint8_t col[4];
        uint8_t glow[4];
        float bob = sinf(scene->time_s * 3.5f + (float)i) * 10.0f;
        float spin = scene->time_s * 2.0f + (float)i * 0.7f;

        if (!pk->active) continue;
        c[0] = (float)pk->pos[0];
        c[1] = (float)pk->pos[1];
        c[2] = (float)pk->pos[2] + 28.0f + bob;

        if (pk->item_id == OW_ITEM_HEALTH) {
            col[0] = 48u; col[1] = 245u; col[2] = 96u; col[3] = 255u;
        } else if (pk->item_id == OW_ITEM_ARMOR) {
            col[0] = 64u; col[1] = 200u; col[2] = 255u; col[3] = 255u;
        } else if (pk->item_id == OW_ITEM_CLOAK || pk->item_id == OW_ITEM_SENSOR_SHIELD) {
            col[0] = 200u; col[1] = 96u; col[2] = 255u; col[3] = 255u;
        } else {
            col[0] = 255u; col[1] = 208u; col[2] = 64u; col[3] = 255u;
        }
        glow[0] = col[0]; glow[1] = col[1]; glow[2] = col[2]; glow[3] = 96u;

        rs_draw_box(ren, c, 24.0f, 24.0f, 24.0f, spin, col, OW_BLEND_OPAQUE, 1u, cam->eye);
        rs_draw_octahedron(ren, c, 40.0f, 40.0f, -spin, glow, OW_BLEND_ADDITIVE, cam->eye);
    }

    /* 7. CTF Flags & Cyball / Outball */
    rs_draw_ctf_flag(ren, &sim->ctf_flags[0], scene->time_s, cam->eye);
    rs_draw_ctf_flag(ren, &sim->ctf_flags[1], scene->time_s, cam->eye);
    if (sim->cyball_active) {
        float bc[3] = {
            (float)sim->cyball_pos[0],
            (float)sim->cyball_pos[1],
            (float)sim->cyball_pos[2] + 32.0f
        };
        uint8_t orb[4] = { 255u, 224u, 72u, 230u };
        rs_draw_octahedron(ren, bc, 36.0f, 36.0f, scene->time_s * 4.0f, orb, OW_BLEND_ADDITIVE, cam->eye);
    }

    /* 8. Visible Nav Beacons */
    for (i = 0u; i < sim->mission.nav_count; i++) {
        const ow_mis_nav_point *np = &sim->mission.nav_points[i];
        float c[3];
        uint8_t col_beam[4] = { 48u, 224u, 255u, 88u };
        uint8_t col_top[4]  = { 120u, 255u, 255u, 220u };
        if ((np->flags & 1u) != 0u) continue;
        c[0] = (float)np->world_pos[0];
        c[1] = (float)np->world_pos[1];
        c[2] = (float)np->world_pos[2] + 180.0f;
        rs_draw_box(ren, c, 14.0f, 14.0f, 180.0f, scene->time_s, col_beam, OW_BLEND_ADDITIVE, 0u, cam->eye);
        c[2] = (float)np->world_pos[2] + 380.0f + sinf(scene->time_s * 4.0f) * 18.0f;
        rs_draw_octahedron(ren, c, 32.0f, 44.0f, scene->time_s * 2.5f, col_top, OW_BLEND_ADDITIVE, cam->eye);
    }

    /* 9. Active Projectiles & Tracer Ribbons */
    for (i = 0u; i < OW_SIM_MAX_PROJECTILES; i++) {
        const ow_sim_projectile *pr = &sim->projectiles[i];
        float head[3], tail[3];
        float vlen, inv;
        uint8_t c_head[4], c_tail[4];

        if (!pr->active) continue;
        head[0] = (float)pr->pos[0];
        head[1] = (float)pr->pos[1];
        head[2] = (float)pr->pos[2];
        vlen = sqrtf(pr->vel[0] * pr->vel[0] + pr->vel[1] * pr->vel[1] + pr->vel[2] * pr->vel[2]);
        inv  = (vlen > 1.0f) ? (1.0f / vlen) : 0.0f;
        tail[0] = head[0] - pr->vel[0] * inv * 140.0f;
        tail[1] = head[1] - pr->vel[1] * inv * 140.0f;
        tail[2] = head[2] - pr->vel[2] * inv * 140.0f;

        if (pr->weapon_id == OW_WEAP_PLASMA_CANNON || pr->weapon_id == OW_WEAP_PULSE_RIFLE) {
            c_head[0] = 110u; c_head[1] = 240u; c_head[2] = 255u; c_head[3] = 255u;
        } else if (pr->is_napalm || pr->weapon_id == OW_WEAP_FLAMETHROWER) {
            c_head[0] = 255u; c_head[1] = 120u; c_head[2] = 24u; c_head[3] = 255u;
        } else if (pr->weapon_id == OW_WEAP_ANTI_JUMP || pr->weapon_id == OW_WEAP_ECM_GRENADE) {
            c_head[0] = 96u; c_head[1] = 255u; c_head[2] = 128u; c_head[3] = 255u;
        } else {
            c_head[0] = 255u; c_head[1] = 224u; c_head[2] = 96u; c_head[3] = 255u;
        }
        c_tail[0] = c_head[0]; c_tail[1] = c_head[1]; c_tail[2] = c_head[2]; c_tail[3] = 24u;

        rs_draw_octahedron(ren, head, 14.0f, 14.0f, scene->time_s * 8.0f, c_head, OW_BLEND_ADDITIVE, cam->eye);
        if (vlen > 10.0f) {
            rs_draw_ribbon(ren, head, tail, 8.0f, c_head, c_tail, cam->eye);
        }
    }

    /* 10. Combat Mines & Napalm Fire Pools (when ow_combat is linked) */
    {
        const ow_combat_state *cs = ow_combat_get_state(sim);
        if (cs != NULL) {
            for (i = 0u; i < OW_COMBAT_MAX_MINES; i++) {
                const ow_mine_entity *mn = &cs->mines[i];
                float mc[3];
                uint8_t body[4] = { 96u, 108u, 118u, 255u };
                uint8_t led[4];
                if (!mn->active) continue;
                mc[0] = (float)mn->pos[0]; mc[1] = (float)mn->pos[1]; mc[2] = (float)mn->pos[2] + 6.0f;
                rs_draw_box(ren, mc, 16.0f, 16.0f, 6.0f, 0.0f, body, OW_BLEND_OPAQUE, 1u, cam->eye);
                mc[2] += 10.0f;
                led[0] = mn->armed ? 255u : 64u;
                led[1] = mn->armed ? 48u : 224u;
                led[2] = 48u;
                led[3] = (sinf(scene->time_s * 10.0f + (float)i) > 0.0f) ? 230u : 70u;
                rs_draw_octahedron(ren, mc, 8.0f, 8.0f, 0.0f, led, OW_BLEND_ADDITIVE, cam->eye);
            }
            for (i = 0u; i < OW_COMBAT_MAX_NAPALM; i++) {
                const ow_napalm_pool *np = &cs->napalm[i];
                float nc[3];
                float r;
                int k;
                if (!np->active) continue;
                r = (np->radius > 0) ? (float)np->radius : 320.0f;
                nc[0] = (float)np->pos[0]; nc[1] = (float)np->pos[1]; nc[2] = (float)np->pos[2] + 8.0f;
                {
                    uint8_t pool_col[4] = { 255u, 92u, 16u, 150u };
                    rs_draw_box(ren, nc, r * 0.72f, r * 0.72f, 8.0f, scene->time_s * 0.5f,
                                pool_col, OW_BLEND_ADDITIVE, 0u, cam->eye);
                }
                for (k = 0; k < 5; k++) {
                    float a = (float)k * (2.0f * OW_PI_F / 5.0f) + scene->time_s * 1.8f;
                    float flick = 0.75f + 0.35f * sinf(scene->time_s * 14.0f + (float)k * 1.7f);
                    float fc[3];
                    uint8_t fire[4] = { 255u, 172u, 40u, 195u };
                    fc[0] = nc[0] + cosf(a) * r * 0.35f;
                    fc[1] = nc[1] + sinf(a) * r * 0.35f;
                    fc[2] = nc[2] + 45.0f * flick;
                    rs_draw_octahedron(ren, fc, 36.0f * flick, 70.0f * flick, a, fire, OW_BLEND_ADDITIVE, cam->eye);
                }
            }
        }
    }

    /* 11. Dynamic FX Pool (Explosions, Sparks, Tracers, ECM Bursts, Collapse Smoke) */
    for (i = 0u; i < OW_RS_MAX_FX_POOL; i++) {
        const ow_rs_fx_item *fx = &scene->fx_pool[i];
        float t, inv_t;
        uint8_t c[4];

        if (!fx->active || fx->max_age_s <= 0.001f) continue;
        t = fx->age_s / fx->max_age_s;
        if (t > 1.0f) t = 1.0f;
        inv_t = 1.0f - t;

        c[0] = fx->rgba[0];
        c[1] = fx->rgba[1];
        c[2] = fx->rgba[2];
        c[3] = rs_clamp_u8((float)fx->rgba[3] * inv_t);

        if (fx->kind == OW_FX_EVT_BEAM_TRACER) {
            uint8_t c2[4] = { c[0], c[1], c[2], (uint8_t)(c[3] / 4u) };
            rs_draw_ribbon(ren, fx->pos, fx->end_pos, 10.0f * inv_t + 2.0f, c, c2, cam->eye);
        } else if (fx->kind == OW_FX_EVT_EXPLOSION || fx->kind == OW_FX_EVT_NUKE_FLASH ||
                   fx->kind == OW_FX_EVT_DESTRUCT_COLLAPSE) {
            float r = fx->radius * (0.25f + 0.85f * t);
            uint8_t core[4] = { 255u, 245u, 196u, rs_clamp_u8(230.0f * inv_t * inv_t) };
            rs_draw_octahedron(ren, fx->pos, r, r, t * 4.0f, c, OW_BLEND_ADDITIVE, cam->eye);
            rs_draw_octahedron(ren, fx->pos, r * 0.55f, r * 0.55f, -t * 6.0f, core, OW_BLEND_ADDITIVE, cam->eye);
        } else {
            float r = fx->radius * (0.4f + 0.6f * t);
            rs_draw_octahedron(ren, fx->pos, r * 0.5f, r * 0.5f, t * 5.0f, c, OW_BLEND_ADDITIVE, cam->eye);
        }
    }

    return 1;
}

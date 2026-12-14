#ifndef OW_TEST_MIK01_LOADER_H
#define OW_TEST_MIK01_LOADER_H

/* Shared read-only Mik01 (.TPC / .DPC / .MIS) test scene loader used by both
 * test_mik01_scene (GL3) and test_renderer_sdl3gpu (GL3 vs SDL3 GPU parity). */

#include "renderer/ow_renderer.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static uint16_t ow_mik_rd_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static int16_t ow_mik_rd_le16s(const uint8_t *p)
{
    return (int16_t)ow_mik_rd_le16(p);
}

static uint32_t ow_mik_rd_le32(const uint8_t *p)
{
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static int32_t ow_mik_rd_le32s(const uint8_t *p)
{
    return (int32_t)ow_mik_rd_le32(p);
}

static float ow_mik_rd_f32(const uint8_t *p)
{
    uint32_t b = ow_mik_rd_le32(p);
    float f = 0.0f;
    memcpy(&f, &b, sizeof(f));
    return f;
}

typedef struct ow_mik_loaded_tpc {
    ow_p3_tex_desc tex[OW_RENDERER_MAX_TEXTURES];
    uint32_t       owner[OW_RENDERER_MAX_TEXTURES];
    uint32_t       count;
} ow_mik_loaded_tpc;

static int ow_mik_parse_tpc(const uint8_t *data, size_t size, ow_mik_loaded_tpc *out)
{
    uint32_t ver, count, i;
    size_t o = 0x10u;

    memset(out, 0, sizeof(*out));
    if (size < 0x10u || memcmp(data, "TCPM", 4u) != 0) {
        return -1;
    }
    ver   = ow_mik_rd_le32(data + 4u);
    count = ow_mik_rd_le32(data + 12u);
    if (ver != 0x43u || count == 0u || count > OW_RENDERER_MAX_TEXTURES) {
        return -1;
    }
    out->count = count;

    for (i = 0; i < count; i++) {
        uint32_t rec_sz, tim_id, flags;
        size_t q;
        uint32_t img_len;
        uint16_t w_words, h;

        if (o + 12u > size) return -1;
        rec_sz = ow_mik_rd_le32(data + o);
        tim_id = ow_mik_rd_le32(data + o + 4u);
        flags  = ow_mik_rd_le32(data + o + 8u);
        if (tim_id != 0x10u || (flags & 3u) != 1u) return -1;

        q = o + 12u;
        if (flags & 8u) {
            uint32_t pal_len;
            if (q + 12u > size) return -1;
            pal_len = ow_mik_rd_le32(data + q);
            if (q + pal_len > size || pal_len < 12u + 512u) return -1;
            out->tex[i].palette = (const uint16_t *)(const void *)(data + q + 12u);
            out->owner[i] = i;
            q += pal_len;
        } else {
            if (q + 4u > size) return -1;
            out->owner[i] = ow_mik_rd_le32(data + q);
            out->tex[i].palette = NULL;
            q += 4u;
        }

        if (q + 12u > size) return -1;
        img_len = ow_mik_rd_le32(data + q);
        w_words = ow_mik_rd_le16(data + q + 8u);
        h       = ow_mik_rd_le16(data + q + 10u);
        if (q + img_len > size || img_len != 12u + (uint32_t)w_words * 2u * (uint32_t)h) {
            return -1;
        }
        out->tex[i].pixels      = data + q + 12u;
        out->tex[i].width       = (uint32_t)w_words * 2u;
        out->tex[i].height      = (uint32_t)h;
        out->tex[i].see_through = (flags & 0x10u) ? 1u : 0u;
        out->tex[i].flag_40     = (flags & 0x40u) ? 1u : 0u;
        out->tex[i].flag_80     = (flags & 0x80u) ? 1u : 0u;
        out->tex[i].is_565      = 0u;

        o += 4u + (size_t)(rec_sz & ~3u);
    }

    for (i = 0; i < count; i++) {
        if (out->tex[i].palette == NULL) {
            uint32_t own = out->owner[i];
            if (own >= count || out->tex[own].palette == NULL) return -1;
            out->tex[i].palette = out->tex[own].palette;
        }
    }
    return 0;
}

static int ow_mik_skip_pstring(const uint8_t *data, size_t size, size_t *pos)
{
    uint8_t n;
    if (*pos >= size) return -1;
    n = data[(*pos)++];
    if (*pos + n > size) return -1;
    *pos += n;
    return 0;
}

static int ow_mik_parse_mis_atmosphere(const uint8_t *data, size_t size,
                                       ow_p3_atmosphere *out_atmo)
{
    size_t pos = 0;
    uint32_t n_models, n_units, i;
    uint16_t fog_on;
    uint32_t fog_range, clip_range;
    uint8_t  fog_rgb[3], bg_rgb[3];
    float    fog_pwr[3];

    if (ow_mik_skip_pstring(data, size, &pos) != 0) return -1; /* version */
    if (ow_mik_skip_pstring(data, size, &pos) != 0) return -1; /* title */
    pos += 4u; /* multiplayer */
    if (ow_mik_skip_pstring(data, size, &pos) != 0) return -1; /* default_codename */
    pos += 4u + 4u + 1u + 4u; /* max_players, game_type, game_options(u8), tech_level */
    pos += 12u + 4u + 20u; /* squadmates(3*i32), suit(i32), weapons(5*i32) */
    if (ow_mik_skip_pstring(data, size, &pos) != 0) return -1; /* environment_file */
    pos += 2u + 4u + 12u; /* environment_id(u16), climate(i32), reserved_12 */
    if (pos + 4u > size) return -1;
    n_models = ow_mik_rd_le32(data + pos); pos += 4u;
    for (i = 0; i < n_models; i++) {
        if (ow_mik_skip_pstring(data, size, &pos) != 0) return -1;
        pos += 2u;
    }
    if (pos + 4u > size) return -1;
    n_units = ow_mik_rd_le32(data + pos); pos += 4u;
    for (i = 0; i < n_units; i++) {
        if (ow_mik_skip_pstring(data, size, &pos) != 0) return -1;
        pos += 2u;
    }
    pos += 4u; /* time_limit */

    /* Environment block: map_size(8), mission_start(4), bounds(6*8=48) */
    pos += 8u + 4u + 48u;
    if (pos + 48u > size) return -1;

    /* Packed 48-byte atmosphere block */
    fog_on     = ow_mik_rd_le16(data + pos + 0x00u);
    fog_range  = ow_mik_rd_le32(data + pos + 0x02u);
    memcpy(fog_rgb, data + pos + 0x06u, 3u);
    fog_pwr[0] = ow_mik_rd_f32(data + pos + 0x09u);
    fog_pwr[1] = ow_mik_rd_f32(data + pos + 0x0Du);
    fog_pwr[2] = ow_mik_rd_f32(data + pos + 0x11u);
    memcpy(bg_rgb, data + pos + 0x15u, 3u);
    clip_range = ow_mik_rd_le32(data + pos + 0x18u);

    ow_atmosphere_build(out_atmo, (fog_on & 0xFFu) != 0u ? 1u : 0u, 2u,
                        fog_rgb, bg_rgb,
                        (float)fog_range * 32.0f,
                        (float)clip_range * 32.0f,
                        fog_pwr);
    return 0;
}

typedef struct ow_mik_scene_batch {
    ow_gpu_vertex *verts;
    uint32_t      *indices;
    uint32_t       vcount;
    uint32_t       vcap;
    uint32_t       icount;
    uint32_t       icap;
} ow_mik_scene_batch;

typedef struct ow_mik_scene_world {
    ow_mik_scene_batch untextured;
    ow_mik_scene_batch textured[OW_RENDERER_MAX_TEXTURES];
    uint32_t           total_tris;
} ow_mik_scene_world;

static void ow_mik_batch_free(ow_mik_scene_batch *b)
{
    free(b->verts);
    free(b->indices);
    memset(b, 0, sizeof(*b));
}

static void ow_mik_world_free(ow_mik_scene_world *w)
{
    uint32_t i;
    ow_mik_batch_free(&w->untextured);
    for (i = 0; i < OW_RENDERER_MAX_TEXTURES; i++) {
        ow_mik_batch_free(&w->textured[i]);
    }
}

static int ow_mik_batch_push_tri(ow_mik_scene_batch *b, const ow_gpu_vertex tri[3])
{
    uint32_t base = b->vcount;
    if (b->vcount + 3u > b->vcap) {
        uint32_t ncap = (b->vcap == 0u) ? 256u : (b->vcap * 2u);
        ow_gpu_vertex *nv = (ow_gpu_vertex *)realloc(b->verts, (size_t)ncap * sizeof(ow_gpu_vertex));
        if (nv == NULL) return -1;
        b->verts = nv;
        b->vcap = ncap;
    }
    if (b->icount + 3u > b->icap) {
        uint32_t ncap = (b->icap == 0u) ? 256u : (b->icap * 2u);
        uint32_t *ni = (uint32_t *)realloc(b->indices, (size_t)ncap * sizeof(uint32_t));
        if (ni == NULL) return -1;
        b->indices = ni;
        b->icap = ncap;
    }
    memcpy(b->verts + base, tri, 3u * sizeof(ow_gpu_vertex));
    b->indices[b->icount++] = base + 0u;
    b->indices[b->icount++] = base + 1u;
    b->indices[b->icount++] = base + 2u;
    b->vcount += 3u;
    return 0;
}

typedef struct ow_mik_dpc_stack_item {
    uint32_t offset;
    float    rot[3][3];
    float    move[3];
    float    scale;
    uint32_t shift;
} ow_mik_dpc_stack_item;

static int ow_mik_dpc_at(uint32_t ptr, uint32_t base, size_t size, uint32_t *out_off)
{
    uint32_t off;
    if (ptr < base) return -1;
    off = (ptr - base) & ~3u;
    if ((size_t)off >= size) return -1;
    *out_off = off;
    return 0;
}

static void ow_mik_mat3_mul_f(float a[3][3], float b[3][3], float out[3][3])
{
    int r, c, k;
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            float sum = 0.0f;
            for (k = 0; k < 3; k++) {
                sum += a[r][k] * b[k][c];
            }
            out[r][c] = sum;
        }
    }
}

static void ow_mik_emit_dpc_mesh(const uint8_t *data, size_t size, uint32_t base,
                                 uint32_t mesh_off, float rot[3][3],
                                 const float move[3], float scale,
                                 const ow_mik_loaded_tpc *tpc, const float cam_pos[3],
                                 ow_mik_scene_world *world)
{
    uint32_t vbase = 0u, p = 0u, n_polys, pi;
    if (mesh_off + 0x14u > size) return;
    if (ow_mik_dpc_at(ow_mik_rd_le32(data + mesh_off + 4u), base, size, &vbase) != 0) return;
    if (ow_mik_dpc_at(ow_mik_rd_le32(data + mesh_off + 0x0Cu), base, size, &p) != 0) return;
    n_polys = ow_mik_rd_le32(data + mesh_off + 0x10u);

    for (pi = 0; pi < n_polys; pi++) {
        uint8_t length_words;
        uint8_t kind;
        uint8_t uv_count;
        uint32_t colour;
        uint16_t slots[4];
        int32_t tex_slot = -1;
        uint16_t uvs[4][2];
        ow_gpu_vertex corners[4];
        int n_corners = 0;
        int ci;
        uint8_t base_r, base_g, base_b;
        float nx, ny, nz, shade;

        if ((size_t)p + 0x1Cu > size) break;
        length_words = data[p + 2u];
        if (length_words == 0u) break;

        slots[0] = ow_mik_rd_le16(data + p + 4u);
        slots[1] = ow_mik_rd_le16(data + p + 6u);
        slots[2] = ow_mik_rd_le16(data + p + 8u);
        slots[3] = ow_mik_rd_le16(data + p + 10u);
        kind     = data[p + 0x12u] & 7u;
        colour   = ow_mik_rd_le32(data + p + 0x18u) & 0xFFFFFFu;
        uv_count = data[p] & 0x7Fu;

        nx = (float)ow_mik_rd_le16s(data + p + 12u) / 4096.0f;
        ny = (float)ow_mik_rd_le16s(data + p + 14u) / 4096.0f;
        nz = (float)ow_mik_rd_le16s(data + p + 16u) / 4096.0f;
        shade = 0.55f + 0.45f * fmaxf(0.0f, nx * 0.4f + ny * 0.3f + nz * 0.866f);

        base_r = (uint8_t)fminf(255.0f, (float)((colour >> 16) & 0xFFu) * shade);
        base_g = (uint8_t)fminf(255.0f, (float)((colour >> 8) & 0xFFu) * shade);
        base_b = (uint8_t)fminf(255.0f, (float)(colour & 0xFFu) * shade);
        if (base_r == 0u && base_g == 0u && base_b == 0u) {
            base_r = base_g = base_b = (uint8_t)(200.0f * shade);
        }

        memset(uvs, 0, sizeof(uvs));
        if (uv_count >= 3u && uv_count <= 4u) {
            uint32_t uv_at = p + 0x18u + 4u * (uint32_t)((data[p + 0x13u] >> 4) & 7u);
            if ((size_t)uv_at + (size_t)uv_count * 4u + 2u <= size) {
                uint32_t ui;
                uint16_t tword;
                for (ui = 0; ui < uv_count; ui++) {
                    uvs[ui][0] = ow_mik_rd_le16(data + uv_at + ui * 4u);
                    uvs[ui][1] = ow_mik_rd_le16(data + uv_at + ui * 4u + 2u);
                }
                tword = ow_mik_rd_le16(data + uv_at + uv_count * 4u);
                tex_slot = (int32_t)(tword & 0x1FFu);
                if (tex_slot < 0 || (uint32_t)tex_slot >= tpc->count) {
                    tex_slot = -1;
                }
            }
        }

        if (kind == 3u || kind == 4u) {
            static const int ord_tri[3]  = { 0, 2, 1 };
            static const int ord_quad[4] = { 0, 3, 2, 1 };
            const int *ord = (kind == 4u) ? ord_quad : ord_tri;
            float tw = (tex_slot >= 0 && tpc->tex[tex_slot].width > 0u)
                     ? (float)tpc->tex[tex_slot].width : 1.0f;
            float th = (tex_slot >= 0 && tpc->tex[tex_slot].height > 0u)
                     ? (float)tpc->tex[tex_slot].height : 1.0f;
            n_corners = (kind == 4u) ? 4 : 3;

            for (ci = 0; ci < n_corners; ci++) {
                int sidx = ord[ci];
                uint32_t voff = vbase + (uint32_t)slots[sidx] * 8u;
                float vx, vy, vz, wx, wy, wz, dx, dy, dz;
                if ((size_t)voff + 6u > size) { n_corners = 0; break; }
                vx = (float)ow_mik_rd_le16s(data + voff + 0u);
                vy = (float)ow_mik_rd_le16s(data + voff + 2u);
                vz = (float)ow_mik_rd_le16s(data + voff + 4u);

                wx = (rot[0][0] * vx + rot[0][1] * vy + rot[0][2] * vz) * scale + move[0];
                wy = (rot[1][0] * vx + rot[1][1] * vy + rot[1][2] * vz) * scale + move[1];
                wz = (rot[2][0] * vx + rot[2][1] * vy + rot[2][2] * vz) * scale + move[2];

                dx = wx - cam_pos[0];
                dy = wy - cam_pos[1];
                dz = wz - cam_pos[2];

                corners[ci].x = wx;
                corners[ci].y = wy;
                corners[ci].z = wz;
                corners[ci].w = 1.0f;
                corners[ci].u = (tex_slot >= 0 && (uint32_t)sidx < uv_count)
                              ? ((float)uvs[sidx][0] / tw) : 0.0f;
                corners[ci].v = (tex_slot >= 0 && (uint32_t)sidx < uv_count)
                              ? ((float)uvs[sidx][1] / th) : 0.0f;
                corners[ci].rgba[0] = (tex_slot >= 0) ? (uint8_t)(255.0f * shade) : base_r;
                corners[ci].rgba[1] = (tex_slot >= 0) ? (uint8_t)(255.0f * shade) : base_g;
                corners[ci].rgba[2] = (tex_slot >= 0) ? (uint8_t)(255.0f * shade) : base_b;
                corners[ci].rgba[3] = 255u;
                corners[ci].view_dist = sqrtf(dx * dx + dy * dy + dz * dz);
            }

            if (n_corners >= 3) {
                ow_mik_scene_batch *b = (tex_slot >= 0) ? &world->textured[tex_slot] : &world->untextured;
                ow_gpu_vertex t0[3];
                t0[0] = corners[0]; t0[1] = corners[1]; t0[2] = corners[2];
                if (ow_mik_batch_push_tri(b, t0) == 0) world->total_tris++;
                if (n_corners == 4) {
                    ow_gpu_vertex t1[3];
                    t1[0] = corners[0]; t1[1] = corners[2]; t1[2] = corners[3];
                    if (ow_mik_batch_push_tri(b, t1) == 0) world->total_tris++;
                }
            }
        }
        p += (uint32_t)length_words * 4u;
    }
}

static int ow_mik_build_dpc_world(const uint8_t *data, size_t size,
                                  const ow_mik_loaded_tpc *tpc, const float cam_pos[3],
                                  ow_mik_scene_world *world)
{
    uint32_t base, root_shift, roots_off = 0u, root_cnt, i;
    ow_mik_dpc_stack_item *stack;
    size_t sp = 0u, scap = 256u;

    memset(world, 0, sizeof(*world));
    if (size < 0x18u || memcmp(data, "DCPM", 4u) != 0) return -1;
    base       = ow_mik_rd_le32(data + 0x0Cu);
    root_shift = ow_mik_rd_le32(data + 0x10u);
    if (ow_mik_dpc_at(ow_mik_rd_le32(data + 0x14u), base, size, &roots_off) != 0) return -1;
    if ((size_t)roots_off + 4u > size) return -1;
    root_cnt = ow_mik_rd_le32(data + roots_off);

    stack = (ow_mik_dpc_stack_item *)calloc(scap, sizeof(ow_mik_dpc_stack_item));
    if (stack == NULL) return -1;

    for (i = 0; i < root_cnt; i++) {
        uint32_t roff = 0u;
        uint32_t ridx = root_cnt - 1u - i;
        if (ow_mik_dpc_at(ow_mik_rd_le32(data + roots_off + 4u + ridx * 4u), base, size, &roff) == 0) {
            ow_mik_dpc_stack_item it;
            memset(&it, 0, sizeof(it));
            it.offset = roff;
            it.rot[0][0] = it.rot[1][1] = it.rot[2][2] = 1.0f;
            it.scale = 1.0f;
            it.shift = root_shift;
            stack[sp++] = it;
        }
    }

    while (sp > 0u) {
        ow_mik_dpc_stack_item cur = stack[--sp];
        uint32_t o = cur.offset;
        uint8_t op;
        uint32_t kids[256];
        uint32_t nkids = 0u;

        if ((size_t)o >= size) continue;
        op = data[o];

        if ((op == 1u && (data[o + 0x15u] & 2u)) ||
            (op == 4u && (data[o + 0x13u] & 2u)) ||
            (op == 5u && (data[o + 0x37u] & 2u)) ||
            (op == 11u && (data[o + 0x04u] & 2u))) {
            continue;
        }

        if (op == 0u) {
            ow_mik_emit_dpc_mesh(data, size, base, o, cur.rot, cur.move, cur.scale, tpc, cam_pos, world);
            continue;
        }

        if (op == 1u) {
            uint32_t cnt = data[o + 0x14u];
            for (i = 0; i < cnt && nkids < 256u; i++) {
                uint32_t c = 0u;
                if (ow_mik_dpc_at(ow_mik_rd_le32(data + o + 0x18u + i * 4u), base, size, &c) == 0) kids[nkids++] = c;
            }
        } else if (op == 2u) {
            uint32_t cnt = ow_mik_rd_le32(data + o + 0x10u);
            uint32_t best_near = 0xFFFFFFFFu;
            uint32_t best_child = 0u;
            int found = 0;
            for (i = 0; i < cnt; i++) {
                uint32_t rec = 0u, child = 0u;
                if (ow_mik_dpc_at(ow_mik_rd_le32(data + o + 0x14u + i * 4u), base, size, &rec) == 0) {
                    uint32_t near_d = ow_mik_rd_le32(data + rec + 4u);
                    if (ow_mik_dpc_at(ow_mik_rd_le32(data + rec + 8u), base, size, &child) == 0) {
                        if (!found || near_d < best_near) {
                            best_near = near_d;
                            best_child = child;
                            found = 1;
                        }
                    }
                }
            }
            if (found) kids[nkids++] = best_child;
        } else if (op == 3u) {
            uint32_t cnt = data[o + 0x0Bu];
            uint32_t sel = data[o + 0x0Cu];
            if (sel < cnt) {
                uint32_t c = 0u;
                if (ow_mik_dpc_at(ow_mik_rd_le32(data + o + 0x20u + sel * 4u), base, size, &c) == 0) kids[nkids++] = c;
            }
        } else if (op == 4u) {
            float t[3];
            uint32_t cnt = data[o + 0x12u];
            t[0] = (float)ow_mik_rd_le32s(data + o + 4u);
            t[1] = (float)ow_mik_rd_le32s(data + o + 8u);
            t[2] = (float)ow_mik_rd_le32s(data + o + 12u);
            for (i = 0; i < 3u; i++) {
                cur.move[i] += cur.scale * (cur.rot[i][0] * t[0] + cur.rot[i][1] * t[1] + cur.rot[i][2] * t[2]);
            }
            for (i = 0; i < cnt && nkids < 256u; i++) {
                uint32_t c = 0u;
                if (ow_mik_dpc_at(ow_mik_rd_le32(data + o + 0x14u + i * 4u), base, size, &c) == 0) kids[nkids++] = c;
            }
        } else if (op == 5u) {
            float local[3][3], nrot[3][3], t[3];
            uint32_t cnt = data[o + 0x36u];
            int r, c;
            for (c = 0; c < 3; c++) {
                for (r = 0; r < 3; r++) {
                    local[r][c] = (float)ow_mik_rd_le32s(data + o + 4u + (uint32_t)(c * 3 + r) * 4u) / 4096.0f;
                }
            }
            t[0] = (float)ow_mik_rd_le32s(data + o + 0x28u);
            t[1] = (float)ow_mik_rd_le32s(data + o + 0x2Cu);
            t[2] = (float)ow_mik_rd_le32s(data + o + 0x30u);
            for (r = 0; r < 3; r++) {
                cur.move[r] += cur.scale * (cur.rot[r][0] * t[0] + cur.rot[r][1] * t[1] + cur.rot[r][2] * t[2]);
            }
            ow_mik_mat3_mul_f(cur.rot, local, nrot);
            memcpy(cur.rot, nrot, sizeof(nrot));
            for (i = 0; i < cnt && nkids < 256u; i++) {
                uint32_t ch = 0u;
                if (ow_mik_dpc_at(ow_mik_rd_le32(data + o + 0x38u + i * 4u), base, size, &ch) == 0) kids[nkids++] = ch;
            }
        } else if (op == 9u) {
            uint32_t cnt = data[o + 0x06u];
            uint32_t sel = data[o + 0x07u];
            if (sel < cnt) {
                uint32_t c = 0u;
                if (ow_mik_dpc_at(ow_mik_rd_le32(data + o + 0x10u + sel * 4u), base, size, &c) == 0) kids[nkids++] = c;
            }
        } else if (op == 11u) {
            uint32_t c = 0u;
            if (ow_mik_dpc_at(ow_mik_rd_le32(data + o + 0x0Cu), base, size, &c) == 0) kids[nkids++] = c;
        } else if (op == 12u) {
            uint32_t cshift = ow_mik_rd_le16(data + o + 4u);
            uint32_t cnt    = ow_mik_rd_le16(data + o + 6u);
            cur.scale *= powf(2.0f, (float)((int32_t)cur.shift - (int32_t)cshift));
            cur.shift = cshift;
            for (i = 0; i < cnt && nkids < 256u; i++) {
                uint32_t c = 0u;
                if (ow_mik_dpc_at(ow_mik_rd_le32(data + o + 0x08u + i * 4u), base, size, &c) == 0) kids[nkids++] = c;
            }
        } else if (op == 15u) {
            uint32_t cnt = data[o + 0x0Au];
            for (i = 0; i < cnt && nkids < 256u; i++) {
                uint32_t c = 0u;
                if (ow_mik_dpc_at(ow_mik_rd_le32(data + o + 0x0Cu + i * 4u), base, size, &c) == 0) kids[nkids++] = c;
            }
        }

        if (sp + nkids > scap) {
            scap = (sp + nkids) * 2u;
            stack = (ow_mik_dpc_stack_item *)realloc(stack, scap * sizeof(ow_mik_dpc_stack_item));
            if (stack == NULL) return -1;
        }
        for (i = 0; i < nkids; i++) {
            ow_mik_dpc_stack_item nxt = cur;
            nxt.offset = kids[nkids - 1u - i];
            stack[sp++] = nxt;
        }
    }

    free(stack);
    return 0;
}

static void ow_mik_mat4_mul(const float a[16], const float b[16], float out[16])
{
    int c, r, k;
    for (c = 0; c < 4; c++) {
        for (r = 0; r < 4; r++) {
            float sum = 0.0f;
            for (k = 0; k < 4; k++) {
                sum += a[k * 4 + r] * b[c * 4 + k];
            }
            out[c * 4 + r] = sum;
        }
    }
}

static void ow_mik_build_view_proj(const float eye[3], const float target[3],
                                   float fov_y_rad, int32_t w, int32_t h, int wide_fov,
                                   float znear, float zfar, float out_mvp[16])
{
    float fx = target[0] - eye[0];
    float fy = target[1] - eye[1];
    float fz = target[2] - eye[2];
    float flen = sqrtf(fx * fx + fy * fy + fz * fz);
    float rx, ry, rz, rlen;
    float ux, uy, uz;
    float view[16], proj[16];
    float aspect = wide_fov ? ((float)w / (float)h) : (4.0f / 3.0f);
    float f = 1.0f / tanf(fov_y_rad * 0.5f);

    fx /= flen; fy /= flen; fz /= flen;
    rx = fy;
    ry = -fx;
    rz = 0.0f;
    rlen = sqrtf(rx * rx + ry * ry + rz * rz);
    rx /= rlen; ry /= rlen; rz /= rlen;
    ux = ry * fz - rz * fy;
    uy = rz * fx - rx * fz;
    uz = rx * fy - ry * fx;

    memset(view, 0, sizeof(view));
    view[0]  = rx;  view[4]  = ry;  view[8]  = rz;  view[12] = -(rx * eye[0] + ry * eye[1] + rz * eye[2]);
    view[1]  = ux;  view[5]  = uy;  view[9]  = uz;  view[13] = -(ux * eye[0] + uy * eye[1] + uz * eye[2]);
    view[2]  = -fx; view[6]  = -fy; view[10] = -fz; view[14] =  (fx * eye[0] + fy * eye[1] + fz * eye[2]);
    view[15] = 1.0f;

    memset(proj, 0, sizeof(proj));
    proj[0]  = f / aspect;
    proj[5]  = f;
    proj[10] = (zfar + znear) / (znear - zfar);
    proj[11] = -1.0f;
    proj[14] = (2.0f * zfar * znear) / (znear - zfar);

    ow_mik_mat4_mul(proj, view, out_mvp);
}

static void ow_mik_render_world(ow_renderer *ren, const ow_mik_scene_world *world,
                                const ow_mik_loaded_tpc *tpc)
{
    ow_draw_state st;
    uint32_t i;

    ow_renderer_begin_frame(ren);
    memset(&st, 0, sizeof(st));
    st.fog_enabled = 1u;
    st.is_screen_space = 0u;
    st.primitive = OW_PRIM_TRIANGLES;
    st.wrap_uv = 1u;
    st.depth_test = 1u;
    st.depth_write = 1u;

    if (world->untextured.icount > 0u) {
        st.texture_slot = -1;
        st.blend_mode = OW_BLEND_OPAQUE;
        (void)ow_renderer_draw_primitives(ren, world->untextured.verts, world->untextured.vcount,
                                          world->untextured.indices, world->untextured.icount, &st);
    }
    for (i = 0; i < tpc->count; i++) {
        if (world->textured[i].icount == 0u) continue;
        st.texture_slot = (int32_t)i;
        st.blend_mode = tpc->tex[i].see_through ? OW_BLEND_ALPHA_KEY : OW_BLEND_OPAQUE;
        (void)ow_renderer_draw_primitives(ren, world->textured[i].verts, world->textured[i].vcount,
                                          world->textured[i].indices, world->textured[i].icount, &st);
    }
    ow_renderer_end_frame(ren);
}

#endif /* OW_TEST_MIK01_LOADER_H */

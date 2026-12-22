/* OpenOutwars Stage 2: DPC Op-5 Skeleton Extractor & .MC 19-Vector Evaluator.
 *
 * Parses retail Outwars .DPC unit/character models (including op-12 ancestor
 * coordinate scale shifts, bone-0 Y-up-to-Z-up fixer node, op-5 bone transform
 * nodes with bone IDs 1..18 at +0x34, and per-bone static sub-meshes) and
 * evaluates .MC 19-vector motion clips from motion.ff (matching
 * src/hook/motion.c:358-617 & src/hook/angles.c:55-77).
 *
 * Strictly pure C11, 64-bit clean, zero OS/SDL/GL dependencies.
 */

#include "standalone/ow_render_scene.h"

#include "standalone/ow_collide.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef OW_PI_F
#define OW_PI_F 3.14159265358979323846f
#endif

/* Sentinel bone_id for internal op-12 scale-carrier hierarchy nodes. */
#define OW_SKEL_BONE_SCALE 0xFFFFu

/* ---------------------------------------------------------------------------
 * Little-Endian & Matrix Helpers
 * --------------------------------------------------------------------------- */

static uint16_t sk_rd16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
}

static int16_t sk_rd16s(const uint8_t *p)
{
    return (int16_t)sk_rd16(p);
}

static uint32_t sk_rd32(const uint8_t *p)
{
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) |
           ((uint32_t)p[3] << 24u);
}

static int32_t sk_rd32s(const uint8_t *p)
{
    return (int32_t)sk_rd32(p);
}

static int sk_dpc_at(uint32_t ptr, uint32_t base, size_t size, uint32_t *out_off)
{
    uint32_t off;
    if (ptr < base) {
        return -1;
    }
    off = (ptr - base) & ~3u;
    if ((size_t)off >= size) {
        return -1;
    }
    *out_off = off;
    return 0;
}

static void sk_mat3_identity(float m[3][3])
{
    memset(m, 0, 9u * sizeof(float));
    m[0][0] = 1.0f;
    m[1][1] = 1.0f;
    m[2][2] = 1.0f;
}

static void sk_mat3_mul(float a[3][3], float b[3][3], float out[3][3])
{
    int r, c, k;
    float tmp[3][3];
    for (r = 0; r < 3; r++) {
        for (c = 0; c < 3; c++) {
            float sum = 0.0f;
            for (k = 0; k < 3; k++) {
                sum += a[r][k] * b[k][c];
            }
            tmp[r][c] = sum;
        }
    }
    memcpy(out, tmp, sizeof(tmp));
}

static void sk_mat4_identity(float m[16])
{
    memset(m, 0, 16u * sizeof(float));
    m[0]  = 1.0f;
    m[5]  = 1.0f;
    m[10] = 1.0f;
    m[15] = 1.0f;
}

static void sk_mat4_mul(const float a[16], const float b[16], float out[16])
{
    int c, r, k;
    float tmp[16];
    for (c = 0; c < 4; c++) {
        for (r = 0; r < 4; r++) {
            float sum = 0.0f;
            for (k = 0; k < 4; k++) {
                sum += a[k * 4 + r] * b[c * 4 + k];
            }
            tmp[c * 4 + r] = sum;
        }
    }
    memcpy(out, tmp, sizeof(tmp));
}

/* Exact Outwars rotation matrix matching ow_angles_to_matrix (src/hook/angles.c):
 *   R = Rz(-az) * Rx(-ax) * Ry(-ay)
 * Stored column-major in m[col*4 + row], with translation (tx, ty, tz). */
static void sk_mat4_from_euler_trs(float ax, float ay, float az,
                                   float tx, float ty, float tz,
                                   float out[16])
{
    float sx = sinf(ax), cx = cosf(ax);
    float sy = sinf(ay), cy = cosf(ay);
    float sz = sinf(az), cz = cosf(az);
    float sy_sx = sy * sx;
    float cy_sx = cy * sx;

    /* Column 0 */
    out[0]  = sy_sx * sz + cy * cz;
    out[1]  = sy_sx * cz - cy * sz;
    out[2]  = sy * cx;
    out[3]  = 0.0f;

    /* Column 1 */
    out[4]  = cx * sz;
    out[5]  = cx * cz;
    out[6]  = -sx;
    out[7]  = 0.0f;

    /* Column 2 */
    out[8]  = cy_sx * sz - sy * cz;
    out[9]  = cy_sx * cz + sy * sz;
    out[10] = cy * cx;
    out[11] = 0.0f;

    /* Column 3 (translation) */
    out[12] = tx;
    out[13] = ty;
    out[14] = tz;
    out[15] = 1.0f;
}

/* Extract (ax, ay, az) radians from a 3x3 rotation matrix R[row][col] matching
 * R = Rz(-az) * Rx(-ax) * Ry(-ay) (handles bone-0 fixer gimbal lock exact!). */
static void sk_euler_from_mat3(float r[3][3], float out_rad[3])
{
    float neg_sx = r[2][1];
    float sx;
    float ax, ay, az;

    if (neg_sx > 1.0f) neg_sx = 1.0f;
    if (neg_sx < -1.0f) neg_sx = -1.0f;
    sx = -neg_sx;
    ax = asinf(sx);

    if (fabsf(cosf(ax)) > 1e-4f) {
        ay = atan2f(r[2][0], r[2][2]);
        az = atan2f(r[0][1], r[1][1]);
    } else {
        /* Gimbal lock (e.g. bone-0 fixer [-1,0,0; 0,0,1; 0,1,0]):
         * ay = 0 gives col0 = [cos(az), -sin(az), 0]. */
        ay = 0.0f;
        az = atan2f(-r[1][0], r[0][0]);
    }

    out_rad[0] = ax;
    out_rad[1] = ay;
    out_rad[2] = az;
}

/* ---------------------------------------------------------------------------
 * Per-Bone Sub-Mesh Batch Helpers
 * --------------------------------------------------------------------------- */

static int sk_mesh_push_tri(ow_dpc_bone_mesh *mesh, const ow_gpu_vertex tri[3], const float normal[3])
{
    ow_dpc_batch *b = &mesh->batch;
    uint32_t base = b->vcount;
    if (b->vcount > 0x3FFFFFFCu || b->icount > 0x3FFFFFFCu) {
        return -1;
    }
    if (b->vcount + 3u > b->vcap) {
        uint32_t ncap = (b->vcap == 0u) ? 64u : (b->vcap * 2u);
        ow_gpu_vertex *nv = (ow_gpu_vertex *)realloc(b->verts, (size_t)ncap * sizeof(ow_gpu_vertex));
        float *nn;
        if (nv == NULL) {
            return -1;
        }
        b->verts = nv;
        nn = (float *)realloc(mesh->normals, (size_t)ncap * sizeof(float));
        if (nn == NULL) {
            return -1;
        }
        mesh->normals = nn;
        b->vcap  = ncap;
    }
    if (b->icount + 3u > b->icap) {
        uint32_t ncap = (b->icap == 0u) ? 64u : (b->icap * 2u);
        uint32_t *ni = (uint32_t *)realloc(b->indices, (size_t)ncap * sizeof(uint32_t));
        if (ni == NULL) {
            return -1;
        }
        b->indices = ni;
        b->icap    = ncap;
    }
    memcpy(b->verts + base, tri, 3u * sizeof(ow_gpu_vertex));
    memcpy(mesh->normals + base, normal, 3u * sizeof(float));
    b->indices[b->icount++] = base + 0u;
    b->indices[b->icount++] = base + 1u;
    b->indices[b->icount++] = base + 2u;
    b->vcount += 3u;
    return 0;
}

static ow_dpc_bone_mesh *sk_node_get_mesh_slot(ow_dpc_bone_node *node,
                                               int32_t tex_slot,
                                               uint32_t blend_mode,
                                               uint32_t wrap_uv)
{
    uint32_t i;
    ow_dpc_bone_mesh *nm;

    for (i = 0u; i < node->mesh_count; i++) {
        if (node->meshes[i].texture_slot == tex_slot &&
            node->meshes[i].batch.blend_mode == blend_mode) {
            if (wrap_uv) {
                node->meshes[i].batch.wrap_uv = 1u;
            }
            return &node->meshes[i];
        }
    }

    nm = (ow_dpc_bone_mesh *)realloc(node->meshes,
                                     (size_t)(node->mesh_count + 1u) * sizeof(ow_dpc_bone_mesh));
    if (nm == NULL) {
        return NULL;
    }
    node->meshes = nm;
    memset(&node->meshes[node->mesh_count], 0, sizeof(ow_dpc_bone_mesh));
    node->meshes[node->mesh_count].texture_slot     = tex_slot;
    node->meshes[node->mesh_count].batch.blend_mode = blend_mode;
    node->meshes[node->mesh_count].batch.wrap_uv    = wrap_uv;
    return &node->meshes[node->mesh_count++];
}

static void sk_emit_mesh_into_node(const uint8_t *data, size_t size, uint32_t base,
                                   uint32_t mesh_off, float rot[3][3],
                                   const float move[3], float scale,
                                   const ow_tpc_bank *tpc, ow_dpc_bone_node *node)
{
    uint32_t vbase = 0u, p = 0u, n_polys, pi;

    if (node == NULL || (size_t)mesh_off + 0x14u > size) {
        return;
    }
    if (sk_dpc_at(sk_rd32(data + mesh_off + 4u), base, size, &vbase) != 0) {
        return;
    }
    if (sk_dpc_at(sk_rd32(data + mesh_off + 0x0Cu), base, size, &p) != 0) {
        return;
    }
    n_polys = sk_rd32(data + mesh_off + 0x10u);

    for (pi = 0u; pi < n_polys; pi++) {
        uint8_t length_words, kind, uv_count, repeat_uv;
        uint32_t colour;
        uint16_t slots[4];
        int32_t tex_slot = -1;
        uint16_t uvs[4][2];
        ow_gpu_vertex corners[4];
        int n_corners = 0;
        int ci;
        uint8_t base_r, base_g, base_b;
        float nx, ny, nz, rnx, rny, rnz, shade;

        if ((size_t)p + 0x1Cu > size) {
            break;
        }
        length_words = data[p + 2u];
        if (length_words == 0u) {
            break;
        }

        slots[0]  = sk_rd16(data + p + 4u);
        slots[1]  = sk_rd16(data + p + 6u);
        slots[2]  = sk_rd16(data + p + 8u);
        slots[3]  = sk_rd16(data + p + 10u);
        kind      = data[p + 0x12u] & 7u;
        colour    = sk_rd32(data + p + 0x18u) & 0xFFFFFFu;
        uv_count  = data[p] & 0x7Fu;
        repeat_uv = (data[p] & 0x80u) ? 1u : 0u;

        /* Normal shading in bone-local space (sun direction refined per frame in scene) */
        nx = (float)sk_rd16s(data + p + 12u) / 4096.0f;
        ny = (float)sk_rd16s(data + p + 14u) / 4096.0f;
        nz = (float)sk_rd16s(data + p + 16u) / 4096.0f;
        rnx = rot[0][0] * nx + rot[0][1] * ny + rot[0][2] * nz;
        rny = rot[1][0] * nx + rot[1][1] * ny + rot[1][2] * nz;
        rnz = rot[2][0] * nx + rot[2][1] * ny + rot[2][2] * nz;
        shade = 0.78f + 0.22f * fmaxf(0.0f, rnx * 0.35f + rny * 0.65f + rnz * 0.67f);
        if (shade > 1.0f) {
            shade = 1.0f;
        }

        base_r = (uint8_t)fminf(255.0f, (float)((colour >> 16) & 0xFFu) * shade);
        base_g = (uint8_t)fminf(255.0f, (float)((colour >> 8) & 0xFFu) * shade);
        base_b = (uint8_t)fminf(255.0f, (float)(colour & 0xFFu) * shade);

        memset(uvs, 0, sizeof(uvs));
        if (tpc != NULL && uv_count >= 3u && uv_count <= 4u) {
            uint64_t uv_at64 = (uint64_t)p + 0x18u + 4u * (uint64_t)((data[p + 0x13u] >> 4) & 7u);
            if (uv_at64 + (uint64_t)uv_count * 4u + 2u <= (uint64_t)size) {
                uint32_t uv_at = (uint32_t)uv_at64;
                uint32_t ui;
                uint16_t tword;
                for (ui = 0u; ui < uv_count; ui++) {
                    uvs[ui][0] = sk_rd16(data + uv_at + ui * 4u);
                    uvs[ui][1] = sk_rd16(data + uv_at + ui * 4u + 2u);
                }
                tword = sk_rd16(data + uv_at + uv_count * 4u);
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
            float tw = (tex_slot >= 0 && tpc != NULL && tpc->tex[tex_slot].width > 0u)
                     ? (float)tpc->tex[tex_slot].width : 1.0f;
            float th = (tex_slot >= 0 && tpc != NULL && tpc->tex[tex_slot].height > 0u)
                     ? (float)tpc->tex[tex_slot].height : 1.0f;
            n_corners = (kind == 4u) ? 4 : 3;

            for (ci = 0; ci < n_corners; ci++) {
                int sidx = ord[ci];
                uint64_t voff64 = (uint64_t)vbase + (uint64_t)slots[sidx] * 8u;
                uint32_t voff;
                float vx, vy, vz, lx, ly, lz;
                if (voff64 + 6u > (uint64_t)size) {
                    n_corners = 0;
                    break;
                }
                voff = (uint32_t)voff64;
                vx = (float)sk_rd16s(data + voff + 0u);
                vy = (float)sk_rd16s(data + voff + 2u);
                vz = (float)sk_rd16s(data + voff + 4u);

                lx = (rot[0][0] * vx + rot[0][1] * vy + rot[0][2] * vz) * scale + move[0];
                ly = (rot[1][0] * vx + rot[1][1] * vy + rot[1][2] * vz) * scale + move[1];
                lz = (rot[2][0] * vx + rot[2][1] * vy + rot[2][2] * vz) * scale + move[2];

                corners[ci].x = lx;
                corners[ci].y = ly;
                corners[ci].z = lz;
                corners[ci].w = 1.0f;
                corners[ci].u = (tex_slot >= 0 && (uint32_t)sidx < uv_count)
                              ? ((float)uvs[sidx][0] / tw) : 0.0f;
                corners[ci].v = (tex_slot >= 0 && (uint32_t)sidx < uv_count)
                              ? ((float)uvs[sidx][1] / th) : 0.0f;
                corners[ci].rgba[0] = (tex_slot >= 0) ? (uint8_t)(255.0f * shade) : base_r;
                corners[ci].rgba[1] = (tex_slot >= 0) ? (uint8_t)(255.0f * shade) : base_g;
                corners[ci].rgba[2] = (tex_slot >= 0) ? (uint8_t)(255.0f * shade) : base_b;
                corners[ci].rgba[3] = 255u;
                corners[ci].view_dist = 0.0f;
            }

            if (n_corners >= 3) {
                uint32_t bmode = (tex_slot >= 0 && tpc != NULL && tpc->tex[tex_slot].see_through)
                               ? (uint32_t)OW_BLEND_ALPHA_KEY
                               : (uint32_t)OW_BLEND_OPAQUE;
                ow_dpc_bone_mesh *bm = sk_node_get_mesh_slot(node, tex_slot, bmode, repeat_uv);
                if (bm != NULL) {
                    const float normal[3] = {rnx, rny, rnz};
                    ow_gpu_vertex t0[3];
                    t0[0] = corners[0];
                    t0[1] = corners[1];
                    t0[2] = corners[2];
                    (void)sk_mesh_push_tri(bm, t0, normal);
                    if (n_corners == 4) {
                        ow_gpu_vertex t1[3];
                        t1[0] = corners[0];
                        t1[1] = corners[2];
                        t1[2] = corners[3];
                        (void)sk_mesh_push_tri(bm, t1, normal);
                    }
                }
            }
        }
        if ((size_t)p + (size_t)length_words * 4u > size) {
            break;
        }
        p += (uint32_t)length_words * 4u;
    }
}

/* ---------------------------------------------------------------------------
 * DPC Skeleton Parser (Op-5 Bones + Ancestor Op-12 Scale + Bone-0 Fixer)
 * --------------------------------------------------------------------------- */

typedef struct sk_walk_frame {
    uint32_t offset;
    int32_t  cur_node;
    float    rot[3][3];
    float    move[3];
    float    scale;
    int32_t  shift;
} sk_walk_frame;

/* What the pose does to a transform (opcode 5) of the model */
static void sk_turn_part(const ow_model_pose *pose, uint16_t id, float rot[3][3], float move[3])
{
    int32_t m[9];
    int r, c;
    if (ow_col_pose_turn(pose, id, m)) {
        for (r = 0; r < 3; r++)
            for (c = 0; c < 3; c++) rot[r][c] = (float)m[c * 3 + r] / 4096.0f;
    } else if (pose != NULL && id == pose->type + 6) {
        move[2] += (float)pose->sunk; /* what is left of a queen */
    }
}

/* The child that a switch (opcode 9) shows: the file's, unless the pose or the
 * unit's kind says otherwise */
static uint8_t sk_switch_child(uint16_t id, uint8_t set, uint8_t count, const ow_model_pose *pose)
{
    const int child = ow_col_pose_child(pose, id, count);
    /* The two flyers show nothing until their actor picks their motion: 1 is
     * the beating of their wings, 2 a glide. */
    if (set == 0u && (id == 1041u || id == 1061u) && (pose == NULL || pose->motion <= 0))
        return 1u;
    return child >= 0 ? (uint8_t)child : set;
}

static int sk_parse(const uint8_t *dpc_data, size_t dpc_size, const ow_tpc_bank *tpc_opt,
                    const ow_model_pose *pose, ow_dpc_skeleton *out_skel)
{
    uint32_t base, ver, root_shift, roots_off = 0u, root_cnt, i;
    sk_walk_frame *stack;
    size_t sp = 0u, scap = 256u;
    uint32_t visited_nodes = 0u;
    int have_bone0_fixer = 0;

    if (dpc_data == NULL || dpc_size < 0x18u || out_skel == NULL) {
        return -1;
    }

    /* Preserve any pre-loaded tpc if caller loaded it into out_skel->tpc before parsing. */
    {
        ow_tpc_bank saved_tpc = out_skel->tpc;
        int saved_has_tpc = out_skel->has_tpc;
        memset(out_skel, 0, sizeof(*out_skel));
        if (saved_has_tpc && tpc_opt == &out_skel->tpc) {
            out_skel->tpc     = saved_tpc;
            out_skel->has_tpc = 1;
        }
    }

    for (i = 0u; i < OW_SKEL_MAX_BONES; i++) {
        out_skel->bone_to_node[i] = -1;
    }

    if (memcmp(dpc_data, "DCPM", 4u) != 0) {
        return -1;
    }
    ver = sk_rd32(dpc_data + 4u);
    if (ver != 0x43u) {
        return -1;
    }

    base                 = sk_rd32(dpc_data + 0x0Cu);
    root_shift           = sk_rd32(dpc_data + 0x10u);
    out_skel->root_shift = root_shift;
    if (sk_dpc_at(sk_rd32(dpc_data + 0x14u), base, dpc_size, &roots_off) != 0) {
        return -1;
    }
    if ((size_t)roots_off + 4u > dpc_size) {
        return -1;
    }
    root_cnt = sk_rd32(dpc_data + roots_off);
    if ((uint64_t)root_cnt > ((uint64_t)dpc_size - (uint64_t)roots_off - 4u) / 4u) {
        return -1;
    }

    /* Node 0: root container (default bone 0 until an explicit bone-0 fixer node appears). */
    out_skel->node_count          = 1u;
    out_skel->nodes[0].bone_id    = 0u;
    out_skel->nodes[0].parent_node = -1;
    out_skel->bone_to_node[0]     = 0;

    stack = (sk_walk_frame *)calloc(scap, sizeof(sk_walk_frame));
    if (stack == NULL) {
        return -1;
    }

    for (i = 0u; i < root_cnt; i++) {
        uint32_t ridx = root_cnt - 1u - i;
        uint32_t roff = 0u;
        if (sk_dpc_at(sk_rd32(dpc_data + roots_off + 4u + ridx * 4u), base, dpc_size, &roff) == 0) {
            sk_walk_frame fr;
            memset(&fr, 0, sizeof(fr));
            fr.offset   = roff;
            fr.cur_node = 0;
            sk_mat3_identity(fr.rot);
            fr.scale    = 1.0f;
            fr.shift    = (int32_t)root_shift;
            if (ridx == 0u && (size_t)roff + 4u <= dpc_size) {
                out_skel->root_special_id = sk_rd16(dpc_data + roff + 2u);
            }
            if (sp >= scap) {
                size_t ncap = scap * 2u;
                sk_walk_frame *ns = (sk_walk_frame *)realloc(stack, ncap * sizeof(sk_walk_frame));
                if (ns == NULL) {
                    free(stack);
                    ow_skeleton_free(out_skel);
                    return -1;
                }
                stack = ns;
                scap  = ncap;
            }
            stack[sp++] = fr;
        }
    }

    while (sp > 0u) {
        sk_walk_frame cur = stack[--sp];
        uint32_t o = cur.offset;
        uint8_t op;
        uint32_t kids[256];
        uint32_t nkids = 0u;

        if ((size_t)o >= dpc_size) {
            continue;
        }
        if (visited_nodes++ >= 65536u) {
            free(stack);
            ow_skeleton_free(out_skel);
            return -1;
        }

        op = dpc_data[o];

        /* Skip hidden nodes */
        if ((op == 1u  && (size_t)o + 0x16u <= dpc_size && (dpc_data[o + 0x15u] & 2u)) ||
            (op == 4u  && (size_t)o + 0x14u <= dpc_size && (dpc_data[o + 0x13u] & 2u)) ||
            (op == 5u  && (size_t)o + 0x38u <= dpc_size && (dpc_data[o + 0x37u] & 2u)) ||
            (op == 11u && (size_t)o + 0x05u <= dpc_size && (dpc_data[o + 0x04u] & 2u))) {
            continue;
        }

        if (op == 0u) {
            sk_emit_mesh_into_node(dpc_data, dpc_size, base, o,
                                   cur.rot, cur.move, cur.scale, tpc_opt,
                                   &out_skel->nodes[cur.cur_node]);
            continue;
        } else if (op == 1u) {
            if ((size_t)o + 0x18u <= dpc_size) {
                uint32_t cnt = dpc_data[o + 0x14u];
                for (i = 0u; i < cnt && nkids < 256u; i++) {
                    uint32_t ch = 0u;
                    if ((size_t)o + 0x18u + (size_t)i * 4u + 4u <= dpc_size &&
                        sk_dpc_at(sk_rd32(dpc_data + o + 0x18u + i * 4u), base, dpc_size, &ch) == 0) {
                        kids[nkids++] = ch;
                    }
                }
            }
        } else if (op == 2u) {
            /* LOD node: evaluate at close range (d2 == 0), matching
             * src/hook/mission.c:22976 (d2 >= near_d && d2 < far_d).
             * Retail marine DPCs place low-detail impostors in sibling cnt=1
             * op=2 nodes with near_d > 0 (e.g. 22500/40000/250000); skipping
             * cnt==1 bands with near_d > 0 prevents double-rendering distant
             * LODs on top of articulated close-up limbs, while multi-band LODs
             * without a near==0 band fall back to the nearest band. */
            if ((size_t)o + 0x14u <= dpc_size) {
                uint32_t cnt = sk_rd32(dpc_data + o + 0x10u);
                uint32_t max_cnt = (uint32_t)(((uint64_t)dpc_size - (uint64_t)o - 0x14u) / 4u);
                uint32_t best_near = 0xFFFFFFFFu;
                uint32_t best_child = 0u;
                int found_zero = 0;
                int found_any = 0;
                if (cnt > max_cnt) {
                    cnt = max_cnt;
                }
                for (i = 0u; i < cnt; i++) {
                    uint32_t rec = 0u, child = 0u;
                    if ((uint64_t)o + 0x14u + (uint64_t)i * 4u + 4u > (uint64_t)dpc_size) {
                        break;
                    }
                    if (sk_dpc_at(sk_rd32(dpc_data + o + 0x14u + i * 4u), base, dpc_size, &rec) == 0 &&
                        (uint64_t)rec + 12u <= (uint64_t)dpc_size) {
                        uint32_t far_d  = sk_rd32(dpc_data + rec + 0u);
                        uint32_t near_d = sk_rd32(dpc_data + rec + 4u);
                        if (sk_dpc_at(sk_rd32(dpc_data + rec + 8u), base, dpc_size, &child) == 0) {
                            if (near_d == 0u && far_d > 0u && !found_zero) {
                                best_child = child;
                                found_zero = 1;
                                break;
                            }
                            if (!found_any || near_d < best_near) {
                                best_near  = near_d;
                                best_child = child;
                                found_any  = 1;
                            }
                        }
                    }
                }
                if (found_zero || (cnt > 1u && found_any)) {
                    kids[nkids++] = best_child;
                }
            }
        } else if (op == 3u) {
            if ((size_t)o + 0x20u <= dpc_size) {
                uint32_t cnt = dpc_data[o + 0x0Bu];
                uint32_t sel = dpc_data[o + 0x0Cu];
                if (pose != NULL && (pose->type == 1040 || pose->type == 1060) && (uint32_t)pose->frame < cnt)
                    sel = (uint32_t)pose->frame; /* only their wings are animated */
                if (sel < cnt && (size_t)o + 0x20u + (size_t)sel * 4u + 4u <= dpc_size) {
                    uint32_t ch = 0u;
                    if (sk_dpc_at(sk_rd32(dpc_data + o + 0x20u + sel * 4u), base, dpc_size, &ch) == 0) {
                        kids[nkids++] = ch;
                    }
                }
            }
        } else if (op == 4u) {
            if ((size_t)o + 0x14u <= dpc_size) {
                float tf[3];
                uint32_t cnt = dpc_data[o + 0x12u];
                tf[0] = (float)sk_rd32s(dpc_data + o + 4u);
                tf[1] = (float)sk_rd32s(dpc_data + o + 8u);
                tf[2] = (float)sk_rd32s(dpc_data + o + 12u);
                for (i = 0u; i < 3u; i++) {
                    cur.move[i] += cur.scale * (cur.rot[i][0] * tf[0] +
                                                cur.rot[i][1] * tf[1] +
                                                cur.rot[i][2] * tf[2]);
                }
                for (i = 0u; i < cnt && nkids < 256u; i++) {
                    uint32_t ch = 0u;
                    if ((size_t)o + 0x14u + (size_t)i * 4u + 4u <= dpc_size &&
                        sk_dpc_at(sk_rd32(dpc_data + o + 0x14u + i * 4u), base, dpc_size, &ch) == 0) {
                        kids[nkids++] = ch;
                    }
                }
            }
        } else if (op == 5u) {
            if ((size_t)o + 0x38u <= dpc_size) {
                float local[3][3], tf[3], combined[3][3];
                uint16_t bone_id = sk_rd16(dpc_data + o + 0x34u);
                uint16_t sid     = sk_rd16(dpc_data + o + 2u);
                uint32_t cnt     = dpc_data[o + 0x36u];
                int r, c;

                for (c = 0; c < 3; c++) {
                    for (r = 0; r < 3; r++) {
                        local[r][c] = (float)sk_rd32s(dpc_data + o + 4u + (uint32_t)(c * 3 + r) * 4u) / 4096.0f;
                    }
                }
                tf[0] = (float)sk_rd32s(dpc_data + o + 0x28u);
                tf[1] = (float)sk_rd32s(dpc_data + o + 0x2Cu);
                tf[2] = (float)sk_rd32s(dpc_data + o + 0x30u);
                sk_turn_part(pose, sid, local, tf);

                /* Create a skeleton bone node for:
                 *  - bone_id 1..18 (.MC motion channels), OR
                 *  - the first bone_id == 0 node (Y-up-to-Z-up fixer).
                 * Additional bone_id == 0 sub-parts fold directly into cur_node's local transform. */
                if ((bone_id >= 1u && bone_id < OW_SKEL_MAX_BONES &&
                     out_skel->node_count < OW_SKEL_MAX_NODES) ||
                    (bone_id == 0u && !have_bone0_fixer &&
                     out_skel->node_count < OW_SKEL_MAX_NODES)) {
                    int32_t new_idx = (int32_t)out_skel->node_count++;
                    ow_dpc_bone_node *bn = &out_skel->nodes[new_idx];
                    memset(bn, 0, sizeof(*bn));
                    bn->node_offset = o;
                    bn->bone_id     = bone_id;
                    bn->special_id  = sid;
                    bn->parent_node = cur.cur_node;

                    for (r = 0; r < 3; r++) {
                        bn->pivot[r] = cur.move[r] +
                                       cur.scale * (cur.rot[r][0] * tf[0] +
                                                    cur.rot[r][1] * tf[1] +
                                                    cur.rot[r][2] * tf[2]);
                    }
                    sk_mat3_mul(cur.rot, local, combined);
                    sk_euler_from_mat3(combined, bn->rest_rot);

                    if (bone_id == 0u) {
                        have_bone0_fixer = 1;
                        out_skel->bone_to_node[0] = new_idx;
                    } else if (out_skel->bone_to_node[bone_id] < 0) {
                        out_skel->bone_to_node[bone_id] = new_idx;
                    }

                    /* Children now accumulate transforms relative to this bone node. */
                    cur.cur_node = new_idx;
                    sk_mat3_identity(cur.rot);
                    cur.move[0] = cur.move[1] = cur.move[2] = 0.0f;
                    cur.scale   = 1.0f;
                } else {
                    for (r = 0; r < 3; r++) {
                        cur.move[r] += cur.scale * (cur.rot[r][0] * tf[0] +
                                                    cur.rot[r][1] * tf[1] +
                                                    cur.rot[r][2] * tf[2]);
                    }
                    sk_mat3_mul(cur.rot, local, cur.rot);
                }

                for (i = 0u; i < cnt && nkids < 256u; i++) {
                    uint32_t ch = 0u;
                    if ((size_t)o + 0x38u + (size_t)i * 4u + 4u <= dpc_size &&
                        sk_dpc_at(sk_rd32(dpc_data + o + 0x38u + i * 4u), base, dpc_size, &ch) == 0) {
                        kids[nkids++] = ch;
                    }
                }
            }
        } else if (op == 9u) {
            if ((size_t)o + 0x10u <= dpc_size) {
                uint8_t cnt = dpc_data[o + 6u];
                uint8_t sel = sk_switch_child(sk_rd16(dpc_data + o + 2u), dpc_data[o + 7u], cnt, pose);
                if (sel < cnt && (size_t)o + 0x10u + (size_t)sel * 4u + 4u <= dpc_size) {
                    uint32_t ch = 0u;
                    if (sk_dpc_at(sk_rd32(dpc_data + o + 0x10u + (uint32_t)sel * 4u),
                                  base, dpc_size, &ch) == 0) {
                        kids[nkids++] = ch;
                    }
                }
            }
        } else if (op == 11u) {
            if ((size_t)o + 0x10u <= dpc_size) {
                uint32_t ch = 0u;
                if (sk_dpc_at(sk_rd32(dpc_data + o + 0x0Cu), base, dpc_size, &ch) == 0) {
                    kids[nkids++] = ch;
                } else if (sk_dpc_at(sk_rd32(dpc_data + o + 0x08u), base, dpc_size, &ch) == 0) {
                    kids[nkids++] = ch;
                }
            }
        } else if (op == 12u) {
            /* Scale node (e.g. shift 5 -> 8 => scale 0.125 above bone-0 fixer in all marines). */
            if ((size_t)o + 0x08u <= dpc_size) {
                int32_t child_shift = (int32_t)sk_rd16(dpc_data + o + 4u);
                uint32_t cnt        = sk_rd16(dpc_data + o + 6u);
                int32_t diff        = cur.shift - child_shift;
                float step_scale;
                if (diff > 24) diff = 24;
                if (diff < -24) diff = -24;
                step_scale = powf(2.0f, (float)diff);

                if (diff != 0 && out_skel->node_count < OW_SKEL_MAX_NODES) {
                    int32_t sidx = (int32_t)out_skel->node_count++;
                    ow_dpc_bone_node *sn = &out_skel->nodes[sidx];
                    memset(sn, 0, sizeof(*sn));
                    sn->node_offset = o;
                    sn->bone_id     = OW_SKEL_BONE_SCALE;
                    sn->special_id  = (uint16_t)child_shift;
                    sn->parent_node = cur.cur_node;
                    sn->pivot[0]    = step_scale * cur.scale;
                    sn->pivot[1]    = step_scale * cur.scale;
                    sn->pivot[2]    = step_scale * cur.scale;
                    cur.cur_node    = sidx;
                    cur.scale       = 1.0f;
                } else {
                    cur.scale *= step_scale;
                }
                cur.shift = child_shift;

                for (i = 0u; i < cnt && nkids < 256u; i++) {
                    uint32_t ch = 0u;
                    if ((size_t)o + 0x08u + (size_t)i * 4u + 4u <= dpc_size &&
                        sk_dpc_at(sk_rd32(dpc_data + o + 0x08u + i * 4u), base, dpc_size, &ch) == 0) {
                        kids[nkids++] = ch;
                    }
                }
            }
        } else if (op == 15u) {
            if ((size_t)o + 0x0Cu <= dpc_size) {
                uint32_t cnt = dpc_data[o + 0x0Au];
                for (i = 0u; i < cnt && nkids < 256u; i++) {
                    uint32_t ch = 0u;
                    if ((size_t)o + 0x0Cu + (size_t)i * 4u + 4u <= dpc_size &&
                        sk_dpc_at(sk_rd32(dpc_data + o + 0x0Cu + i * 4u), base, dpc_size, &ch) == 0) {
                        kids[nkids++] = ch;
                    }
                }
            }
        }

        if (nkids > 0u) {
            for (i = 0u; i < nkids; i++) {
                uint32_t kidx = nkids - 1u - i;
                sk_walk_frame nxt = cur;
                nxt.offset = kids[kidx];
                if (sp >= scap) {
                    size_t ncap = scap * 2u;
                    sk_walk_frame *ns;
                    if (ncap > 32768u) {
                        free(stack);
                        ow_skeleton_free(out_skel);
                        return -1;
                    }
                    ns = (sk_walk_frame *)realloc(stack, ncap * sizeof(sk_walk_frame));
                    if (ns == NULL) {
                        free(stack);
                        ow_skeleton_free(out_skel);
                        return -1;
                    }
                    stack = ns;
                    scap  = ncap;
                }
                stack[sp++] = nxt;
            }
        }
    }

    free(stack);
    return 0;
}

int ow_skeleton_parse_dpc(const uint8_t *dpc_data, size_t dpc_size,
                          const ow_tpc_bank *tpc_opt, ow_dpc_skeleton *out_skel)
{
    return sk_parse(dpc_data, dpc_size, tpc_opt, NULL, out_skel);
}

int ow_skeleton_load_pose(const ow_ff_vfs_archive *units_ff, const char *dpc_name,
                          const ow_tpc_bank *tpc, const ow_model_pose *pose, ow_dpc_skeleton *out_skel)
{
    const uint8_t *data = NULL;
    uint32_t size = 0u;
    if (units_ff == NULL || dpc_name == NULL || pose == NULL || out_skel == NULL)
        return -1;
    memset(out_skel, 0, sizeof *out_skel);
    if (ow_ff_vfs_get_slice(units_ff, dpc_name, &data, &size) != 1)
        return -1;
    return sk_parse(data, (size_t)size, tpc, pose, out_skel);
}

int ow_skeleton_load_ff(const ow_ff_vfs_archive *units_ff, const char *dpc_name,
                        ow_dpc_skeleton *out_skel)
{
    const uint8_t *dpc_ptr = NULL;
    uint32_t dpc_len = 0u;
    const uint8_t *tpc_ptr = NULL;
    uint32_t tpc_len = 0u;
    char tpc_name[128];
    const char *dot;
    size_t stem_len;
    int rc;

    if (units_ff == NULL || dpc_name == NULL || dpc_name[0] == '\0' || out_skel == NULL) {
        return -1;
    }

    memset(out_skel, 0, sizeof(*out_skel));
    if (ow_ff_vfs_get_slice(units_ff, dpc_name, &dpc_ptr, &dpc_len) != 1) {
        return -1;
    }

    /* Try loading paired .tpc texture bank from the same units.ff archive */
    dot = strrchr(dpc_name, '.');
    stem_len = (dot != NULL) ? (size_t)(dot - dpc_name) : strlen(dpc_name);
    if (stem_len + 5u < sizeof(tpc_name)) {
        memcpy(tpc_name, dpc_name, stem_len);
        memcpy(tpc_name + stem_len, ".tpc", 5u);
        if (ow_ff_vfs_get_slice(units_ff, tpc_name, &tpc_ptr, &tpc_len) == 1) {
            if (ow_tpc_parse_copy(tpc_ptr, (size_t)tpc_len, &out_skel->tpc) == 0) {
                out_skel->has_tpc = 1;
            }
        }
    }

    rc = ow_skeleton_parse_dpc(dpc_ptr, (size_t)dpc_len,
                               out_skel->has_tpc ? &out_skel->tpc : NULL,
                               out_skel);
    if (rc != 0) {
        ow_skeleton_free(out_skel);
        return -1;
    }
    return 0;
}

void ow_skeleton_free(ow_dpc_skeleton *skel)
{
    uint32_t n, m;
    if (skel == NULL) {
        return;
    }
    for (n = 0u; n < skel->node_count && n < OW_SKEL_MAX_NODES; n++) {
        ow_dpc_bone_node *bn = &skel->nodes[n];
        for (m = 0u; m < bn->mesh_count; m++) {
            free(bn->meshes[m].batch.verts);
            free(bn->meshes[m].batch.indices);
            free(bn->meshes[m].normals);
        }
        free(bn->meshes);
    }
    if (skel->has_tpc) {
        ow_tpc_free(&skel->tpc);
    }
    memset(skel, 0, sizeof(*skel));
}

/* ---------------------------------------------------------------------------
 * .MC 19-Vector Skeleton Hierarchy Evaluator (30 Hz Motion Frames)
 * --------------------------------------------------------------------------- */

void ow_skeleton_eval_mc(const ow_dpc_skeleton *skel, const ow_mc_motion *clip,
                         float time_s, int loop,
                         float out_bone_mats[OW_SKEL_MAX_BONES][16])
{
    float node_mats[OW_SKEL_MAX_NODES][16];
    ow_mc_frame pose;
    int have_pose = 0;
    uint32_t i, b;

    if (out_bone_mats == NULL) {
        return;
    }
    for (b = 0u; b < OW_SKEL_MAX_BONES; b++) {
        sk_mat4_identity(out_bone_mats[b]);
    }
    if (skel == NULL || skel->node_count == 0u) {
        return;
    }

    memset(&pose, 0, sizeof(pose));
    if (clip != NULL && clip->frames != NULL && clip->frame_count > 0u) {
        /* 30 Hz retail .MC playback cadence (2 ticks per frame @ 60 Hz).
         * Guard against NaN/Inf/huge time_s so ow_mc_sample never hits float-cast-overflow. */
        double frame_d = 0.0;
        if (isfinite(time_s) && time_s > 0.0f) {
            frame_d = (double)time_s * 30.0;
            if (!isfinite(frame_d)) {
                frame_d = 0.0;
            } else if (loop) {
                double span = (double)clip->frame_count;
                frame_d = fmod(frame_d, span);
                if (frame_d < 0.0 || !isfinite(frame_d)) frame_d = 0.0;
            } else {
                double max_f = (double)(clip->frame_count - 1u);
                if (frame_d > max_f) frame_d = max_f;
            }
        }
        ow_mc_sample(clip, (float)frame_d, loop, &pose);
        have_pose = 1;
    }

    for (i = 0u; i < skel->node_count && i < OW_SKEL_MAX_NODES; i++) {
        const ow_dpc_bone_node *bn = &skel->nodes[i];
        float local[16];

        if (bn->bone_id == OW_SKEL_BONE_SCALE) {
            sk_mat4_identity(local);
            local[0]  = bn->pivot[0];
            local[5]  = bn->pivot[1];
            local[10] = bn->pivot[2];
        } else if (have_pose && bn->bone_id >= 1u && bn->bone_id < OW_SKEL_MAX_BONES) {
            /* 4096 angle steps per full turn -> radians; Rz(-az) * Rx(-ax) * Ry(-ay) */
            const float step_to_rad = (2.0f * OW_PI_F) / 4096.0f;
            float ax = (float)pose.bone_angles[bn->bone_id - 1u][0] * step_to_rad;
            float ay = (float)pose.bone_angles[bn->bone_id - 1u][1] * step_to_rad;
            float az = (float)pose.bone_angles[bn->bone_id - 1u][2] * step_to_rad;
            float tx = bn->pivot[0];
            float ty = bn->pivot[1];
            float tz = bn->pivot[2];

            if (bn->bone_id == 1u) {
                /* Root bone (bone 1): .MC vec[0] position (with -578.56 Y offset applied by ow_mc_parse). */
                tx = (float)pose.root_pos[0];
                ty = (float)pose.root_pos[1];
                tz = (float)pose.root_pos[2];
            }
            sk_mat4_from_euler_trs(ax, ay, az, tx, ty, tz, local);
        } else {
            sk_mat4_from_euler_trs(bn->rest_rot[0], bn->rest_rot[1], bn->rest_rot[2],
                                   bn->pivot[0], bn->pivot[1], bn->pivot[2], local);
        }

        if (bn->parent_node >= 0 && (uint32_t)bn->parent_node < i) {
            sk_mat4_mul(node_mats[bn->parent_node], local, node_mats[i]);
        } else {
            memcpy(node_mats[i], local, sizeof(local));
        }
    }

    for (b = 0u; b < OW_SKEL_MAX_BONES; b++) {
        int32_t nidx = skel->bone_to_node[b];
        if (nidx >= 0 && (uint32_t)nidx < skel->node_count) {
            memcpy(out_bone_mats[b], node_mats[nidx], 16u * sizeof(float));
        }
    }
}

const float *ow_skeleton_node_matrix(const ow_dpc_skeleton *skel, uint32_t node,
                                     float bone_mats[OW_SKEL_MAX_BONES][16])
{
    static const float as_it_is[16] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                       0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    if (skel == NULL || bone_mats == NULL || node >= skel->node_count || node >= OW_SKEL_MAX_NODES ||
        skel->nodes[node].bone_id >= OW_SKEL_MAX_BONES)
        return NULL;
    return node == 0u ? as_it_is : bone_mats[skel->nodes[node].bone_id];
}

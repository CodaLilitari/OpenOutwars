#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

/* OpenOutwars Stage 2 Track 3/5 Verification Suite:
 *   1. Synthetic & Real GOG units.ff:scout_ma.dpc + motion.ff:mwalk1.mc
 *      DPC op-5 skeleton extraction, ancestor scale shift, and .MC evaluation
 *   2. All 11 interactive Shell UI screen transitions (including FIRST_RUN_ASSETS
 *      when no assets configured & ESC -> PAUSE without quitting!)
 *   3. Audio bridge 3D event draining, native QMixer playback, and WebAudio JSON
 *   4. Offscreen GL3 rendering of Mik01 (animated units, dynamic switches, FX,
 *      full tactical HUD) & Shell screens across all 3 visual modes
 */

#include "platform/ow_dik_map.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_formats.h"
#include "standalone/ow_game.h"
#include "standalone/ow_render_scene.h"
#include "standalone/ow_shell.h"
#include "standalone/ow_sim.h"

#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
#include "renderer/ow_renderer.h"
#include "renderer/ow_tex_cache.h"
#endif

#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
#include "audio/ow_audio.h"
#endif

#include "../phase3/ow_test.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#define ow_rs_mkdir(p) _mkdir(p)
#define ow_rs_rmdir(p) _rmdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define ow_rs_mkdir(p) mkdir((p), 0755)
#define ow_rs_rmdir(p) rmdir(p)
#endif

static float rs_make_qnan_f(void)
{
    uint32_t bits = 0x7FC00000u;
    float f = 0.0f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}

/* ---------------------------------------------------------------------------
 * Binary Writers for Synthetic DPC Skeleton & .MC Animation Fixtures
 * --------------------------------------------------------------------------- */

typedef struct rs_bbuf {
    uint8_t *data;
    size_t   len;
    size_t   cap;
} rs_bbuf;

static void rbb_free(rs_bbuf *b)
{
    free(b->data);
    b->data = NULL;
    b->len = b->cap = 0u;
}

static void rbb_put(rs_bbuf *b, const void *src, size_t n)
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

static void rbb_u8(rs_bbuf *b, uint8_t v)  { rbb_put(b, &v, 1u); }
static void rbb_u16(rs_bbuf *b, uint16_t v)
{
    uint8_t d[2];
    d[0] = (uint8_t)(v & 0xFFu);
    d[1] = (uint8_t)((v >> 8u) & 0xFFu);
    rbb_put(b, d, 2u);
}
static void rbb_i16(rs_bbuf *b, int16_t v) { rbb_u16(b, (uint16_t)v); }
static void rbb_u32(rs_bbuf *b, uint32_t v)
{
    uint8_t d[4];
    d[0] = (uint8_t)(v & 0xFFu);
    d[1] = (uint8_t)((v >> 8u) & 0xFFu);
    d[2] = (uint8_t)((v >> 16u) & 0xFFu);
    d[3] = (uint8_t)((v >> 24u) & 0xFFu);
    rbb_put(b, d, 4u);
}
static void rbb_i32(rs_bbuf *b, int32_t v) { rbb_u32(b, (uint32_t)v); }

static void rbb_patch_u32(rs_bbuf *b, size_t off, uint32_t v)
{
    b->data[off + 0u] = (uint8_t)(v & 0xFFu);
    b->data[off + 1u] = (uint8_t)((v >> 8u) & 0xFFu);
    b->data[off + 2u] = (uint8_t)((v >> 16u) & 0xFFu);
    b->data[off + 3u] = (uint8_t)((v >> 24u) & 0xFFu);
}

/* The header of a binary DCPM model whose pointers count from base, and a mesh
 * (op=0) of one triangle. Returns where the mesh is. */
static uint32_t rbb_head_and_mesh(rs_bbuf *b, uint32_t base)
{
    uint32_t off_mesh, off_verts, off_polys;

    memset(b, 0, sizeof(*b));
    /* Header (0x18 bytes) */
    rbb_put(b, "DCPM", 4u);
    rbb_u32(b, 0x43u);      /* version */
    rbb_u32(b, 1u);         /* timestamp */
    rbb_u32(b, base);       /* base pointer */
    rbb_u32(b, 5u);         /* root_shift = 5 */
    rbb_u32(b, 0u);         /* roots ptr (patched) */

    /* Vertices (3 x 8 bytes) */
    off_verts = (uint32_t)b->len;
    rbb_i16(b, 0);   rbb_i16(b, 0);   rbb_i16(b, 0);   rbb_i16(b, 0);
    rbb_i16(b, 160); rbb_i16(b, 0);   rbb_i16(b, 0);   rbb_i16(b, 0);
    rbb_i16(b, 0);   rbb_i16(b, 200); rbb_i16(b, 0);   rbb_i16(b, 0);

    /* Polygons (1 triangle, 7 dwords = 0x1C bytes) */
    off_polys = (uint32_t)b->len;
    rbb_u8(b, 0u);          /* uv_count = 0 */
    rbb_u8(b, 0u);
    rbb_u8(b, 7u);          /* length_words = 7 (28B) */
    rbb_u8(b, 0u);
    rbb_u16(b, 0u); rbb_u16(b, 1u); rbb_u16(b, 2u); rbb_u16(b, 0u);
    rbb_i16(b, 0);  rbb_i16(b, 0);  rbb_i16(b, 4096); /* normal +Z */
    rbb_u8(b, 3u);          /* kind = 3 (tri) */
    rbb_u8(b, 0u);
    rbb_u32(b, 0u);         /* pad to 0x18 */
    rbb_u32(b, 0x40C0FFu);  /* RGB color */

    /* Mesh node (op=0, 0x14 bytes) */
    off_mesh = (uint32_t)b->len;
    rbb_u8(b, 0u); rbb_u8(b, 0u); rbb_u16(b, 0u);
    rbb_u32(b, base + off_verts);
    rbb_u32(b, 3u);
    rbb_u32(b, base + off_polys);
    rbb_u32(b, 1u);         /* n_polys = 1 */
    return off_mesh;
}

/* Build a valid binary DCPM model with op=12 (shift 5->8 => 0.125),
 * op=5 bone 0 fixer ([-1,0,0; 0,0,1; 0,1,0]), op=5 bone 1 pelvis,
 * op=5 bone 2 torso with a 1-triangle op=0 mesh attached. */
static void build_synthetic_rigged_dpc(rs_bbuf *b)
{
    const uint32_t base = 0x1000u;
    uint32_t off_roots, off_op12, off_b0, off_b1, off_b2;
    const uint32_t off_mesh = rbb_head_and_mesh(b, base);
    int i;

    /* Bone 2 (op=5, torso, pivot=(0, 102, 0), identity rot, 1 child = mesh) */
    off_b2 = (uint32_t)b->len;
    rbb_u8(b, 5u); rbb_u8(b, 0u); rbb_u16(b, 100u);
    {
        static const int32_t id3[9] = { 4096,0,0, 0,4096,0, 0,0,4096 };
        for (i = 0; i < 9; i++) rbb_i32(b, id3[i]);
    }
    rbb_i32(b, 0); rbb_i32(b, 102); rbb_i32(b, 0);
    rbb_u16(b, 2u);         /* +0x34 bone_id = 2 */
    rbb_u8(b, 1u);          /* +0x36 child_count = 1 */
    rbb_u8(b, 0u);          /* +0x37 flags */
    rbb_u32(b, base + off_mesh);

    /* Bone 1 (op=5, pelvis, pivot=(0,0,0), identity rot, 1 child = bone 2) */
    off_b1 = (uint32_t)b->len;
    rbb_u8(b, 5u); rbb_u8(b, 0u); rbb_u16(b, 100u);
    {
        static const int32_t id3[9] = { 4096,0,0, 0,4096,0, 0,0,4096 };
        for (i = 0; i < 9; i++) rbb_i32(b, id3[i]);
    }
    rbb_i32(b, 0); rbb_i32(b, 0); rbb_i32(b, 0);
    rbb_u16(b, 1u);         /* +0x34 bone_id = 1 */
    rbb_u8(b, 1u);          /* +0x36 child_count = 1 */
    rbb_u8(b, 0u);
    rbb_u32(b, base + off_b2);

    /* Bone 0 fixer (op=5, [-1,0,0; 0,0,1; 0,1,0], pivot=(0,0,0), 1 child = bone 1) */
    off_b0 = (uint32_t)b->len;
    rbb_u8(b, 5u); rbb_u8(b, 0u); rbb_u16(b, 0u);
    {
        static const int32_t fix[9] = { -4096,0,0, 0,0,4096, 0,4096,0 };
        for (i = 0; i < 9; i++) rbb_i32(b, fix[i]);
    }
    rbb_i32(b, 0); rbb_i32(b, 0); rbb_i32(b, 0);
    rbb_u16(b, 0u);         /* +0x34 bone_id = 0 */
    rbb_u8(b, 1u);          /* +0x36 child_count = 1 */
    rbb_u8(b, 0u);
    rbb_u32(b, base + off_b1);

    /* Scale node (op=12, child_shift=8 => scale 2^(5-8) = 0.125) */
    off_op12 = (uint32_t)b->len;
    rbb_u8(b, 12u); rbb_u8(b, 0u); rbb_u16(b, 0u);
    rbb_u16(b, 8u);         /* child_shift = 8 */
    rbb_u16(b, 1u);         /* child_count = 1 */
    rbb_u32(b, base + off_b0);

    /* Roots list */
    off_roots = (uint32_t)b->len;
    rbb_u32(b, 1u);
    rbb_u32(b, base + off_op12);
    rbb_patch_u32(b, 0x14u, base + off_roots);
}

/* A model as the vehicles have them: a hull (the mesh), and a turret (the mesh
 * again) on a joint without a bone, a quarter turn to the left and above it */
static void build_synthetic_tank_dpc(rs_bbuf *b)
{
    static const int32_t left[9] = { 0,4096,0, -4096,0,0, 0,0,4096 };
    const uint32_t base = 0x1000u;
    const uint32_t off_mesh = rbb_head_and_mesh(b, base);
    uint32_t off_turret, off_group, off_roots;
    int i;

    off_turret = (uint32_t)b->len;
    rbb_u8(b, 5u); rbb_u8(b, 0u); rbb_u16(b, 0u);
    for (i = 0; i < 9; i++) rbb_i32(b, left[i]);
    rbb_i32(b, 0); rbb_i32(b, -300); rbb_i32(b, 285);
    rbb_u16(b, 0u);         /* +0x34 no bone */
    rbb_u8(b, 1u);          /* +0x36 child_count = 1 */
    rbb_u8(b, 0u);
    rbb_u32(b, base + off_mesh);

    off_group = (uint32_t)b->len;
    rbb_u8(b, 1u); rbb_u8(b, 0u); rbb_u16(b, 0u);
    for (i = 0; i < 4; i++) rbb_i32(b, 0); /* its sphere */
    rbb_u8(b, 2u);          /* +0x14 child_count = 2 */
    rbb_u8(b, 0u); rbb_u16(b, 0u);
    rbb_u32(b, base + off_mesh);
    rbb_u32(b, base + off_turret);

    off_roots = (uint32_t)b->len;
    rbb_u32(b, 1u);
    rbb_u32(b, base + off_group);
    rbb_patch_u32(b, 0x14u, base + off_roots);
}

static void build_synthetic_mc(rs_bbuf *b)
{
    uint32_t f, v;
    memset(b, 0, sizeof(*b));
    rbb_u32(b, 4u); /* 4 frames */
    for (f = 0u; f < 4u; f++) {
        /* vec[0]: root pos (raw Y = 680 -> after -578.56 = 101) */
        rbb_i16(b, (int16_t)(f * 16u));
        rbb_i16(b, (int16_t)(680 + (int)f * 20));
        rbb_i16(b, 0);
        rbb_u16(b, 0xBFF7u);
        for (v = 1u; v < OW_MC_VECTORS_PER_FRAME; v++) {
            int16_t ang = (v == 2u) ? (int16_t)(f * 256u) : 0;
            rbb_i16(b, ang);
            rbb_i16(b, (int16_t)(f * 128u));
            rbb_i16(b, 0);
            rbb_u16(b, 0xBFF7u);
        }
    }
}

/* ---------------------------------------------------------------------------
 * Test 1: Synthetic Skeleton Extraction & .MC Evaluation
 * --------------------------------------------------------------------------- */

static void test_synthetic_skeleton_and_mc(void)
{
    rs_bbuf dpc_buf, mc_buf;
    ow_dpc_skeleton skel;
    ow_mc_motion clip;
    float m0[OW_SKEL_MAX_BONES][16];
    float m1[OW_SKEL_MAX_BONES][16];
    int b, k, diff = 0;

    build_synthetic_rigged_dpc(&dpc_buf);
    build_synthetic_mc(&mc_buf);

    OW_ASSERT_EQ_INT(ow_skeleton_parse_dpc(dpc_buf.data, dpc_buf.len, NULL, &skel), 0);
    OW_ASSERT_EQ_U32(skel.root_shift, 5u);
    OW_ASSERT(skel.bone_to_node[0] >= 0);
    OW_ASSERT(skel.bone_to_node[1] >= 0);
    OW_ASSERT(skel.bone_to_node[2] >= 0);
    OW_ASSERT(skel.nodes[skel.bone_to_node[2]].mesh_count == 1u);
    OW_ASSERT_EQ_U32(skel.nodes[skel.bone_to_node[2]].meshes[0].batch.icount, 3u);

    OW_ASSERT_EQ_INT(ow_mc_parse(mc_buf.data, mc_buf.len, &clip), 0);
    OW_ASSERT_EQ_U32(clip.frame_count, 4u);
    /* Verify -578.56 root Y offset: (int16_t)(680 - 578.56) == 101 */
    OW_ASSERT_EQ_INT(clip.frames[0].root_pos[1], 101);

    ow_skeleton_eval_mc(&skel, &clip, 0.0f, 1, m0);
    ow_skeleton_eval_mc(&skel, &clip, 0.066f, 1, m1);

    /* Bone 0 fixer under op-12 shift 5->8 should scale by 0.125 and map Y->+Z:
     * col0=(-0.125,0,0), col1=(0,0,0.125), col2=(0,0.125,0) */
    OW_ASSERT(fabsf(m0[0][0] - (-0.125f)) < 0.002f);
    OW_ASSERT(fabsf(m0[0][6] - ( 0.125f)) < 0.002f);
    OW_ASSERT(fabsf(m0[0][9] - ( 0.125f)) < 0.002f);

    /* Bone 1 Z translation at t=0: root_pos.y (101) * 0.125 == 12.625 */
    OW_ASSERT(fabsf(m0[1][14] - 12.625f) < 0.05f);

    for (b = 0; b < (int)OW_SKEL_MAX_BONES; b++) {
        for (k = 0; k < 16; k++) {
            OW_ASSERT(isfinite(m0[b][k]));
            OW_ASSERT(isfinite(m1[b][k]));
            if (fabsf(m0[b][k] - m1[b][k]) > 0.01f) diff = 1;
        }
    }
    OW_ASSERT(diff == 1);

    ow_mc_free(&clip);
    ow_skeleton_free(&skel);
    rbb_free(&dpc_buf);
    rbb_free(&mc_buf);
    printf("  PASS synthetic skeleton + .MC evaluation (bone0 fixer + 0.125 scale + -578.56 Y)\n");
}

/* The hull does not move with the turret. */
static void test_a_hull_and_its_turret(void)
{
    static ow_dpc_skeleton skel;
    float bones[OW_SKEL_MAX_BONES][16];
    const float *hull, *turret;
    rs_bbuf dpc;
    int k;
    build_synthetic_tank_dpc(&dpc);
    OW_ASSERT_EQ_INT(ow_skeleton_parse_dpc(dpc.data, dpc.len, NULL, &skel), 0);
    OW_ASSERT_EQ_U32(skel.node_count, 2u);
    OW_ASSERT(skel.nodes[0].mesh_count == 1u && skel.nodes[1].mesh_count == 1u);
    ow_skeleton_eval_mc(&skel, NULL, 0.0f, 1, bones);
    hull = ow_skeleton_node_matrix(&skel, 0u, bones);
    turret = ow_skeleton_node_matrix(&skel, 1u, bones);
    OW_ASSERT(hull != NULL && turret != NULL && ow_skeleton_node_matrix(&skel, 2u, bones) == NULL);
    for (k = 0; k < 16; k++) OW_ASSERT(hull[k] == (k % 5 == 0 ? 1.0f : 0.0f));
    OW_ASSERT(fabsf(turret[1] - 1.0f) < 0.001f && fabsf(turret[4] + 1.0f) < 0.001f); /* x to y, y to -x */
    OW_ASSERT(turret[12] == 0.0f && turret[13] == -300.0f && turret[14] == 285.0f);
    ow_skeleton_free(&skel);
    rbb_free(&dpc);
}

/* A face without a texture has its own colour, black too, in a unit's model
 * and in a level. */
static void test_a_face_has_its_colour(void)
{
    enum { COLOUR = 0x48 }; /* of the mesh's only triangle, in the file */
    rs_bbuf dpc;
    int black;
    for (black = 0; black < 2; black++) {
        static ow_dpc_skeleton skel;
        static ow_dpc_scene scene;
        const ow_gpu_vertex *unit, *level;
        int i, k;
        build_synthetic_tank_dpc(&dpc);
        OW_ASSERT(dpc.data[COLOUR] == 0xFFu && dpc.data[COLOUR + 1] == 0xC0u && dpc.data[COLOUR + 2] == 0x40u);
        if (black) rbb_patch_u32(&dpc, COLOUR, 0u);
        OW_ASSERT_EQ_INT(ow_skeleton_parse_dpc(dpc.data, dpc.len, NULL, &skel), 0);
        OW_ASSERT_EQ_INT(ow_dpc_parse(dpc.data, dpc.len, NULL, &scene), 0);
        OW_ASSERT(skel.nodes[0].mesh_count == 1u && skel.nodes[0].meshes[0].batch.vcount == 3u);
        OW_ASSERT(scene.sg_mesh_count == 1u && scene.sg_meshes[0].part_count == 1u);
        OW_ASSERT_EQ_U32(scene.sg_meshes[0].parts[0].vcount, 3u);
        unit = skel.nodes[0].meshes[0].batch.verts;
        level = scene.sg_meshes[0].parts[0].verts;
        for (i = 0; i < 3; i++) {
            for (k = 0; k < 3; k++) OW_ASSERT((unit[i].rgba[k] == 0u) == (black != 0));
            if (black) {
                OW_ASSERT(level[i].rgba[0] == 0u && level[i].rgba[1] == 0u && level[i].rgba[2] == 0u);
            } else {
                OW_ASSERT(level[i].rgba[0] == 0x40u && level[i].rgba[1] == 0xC0u && level[i].rgba[2] == 0xFFu);
            }
        }
        ow_dpc_free(&scene);
        ow_skeleton_free(&skel);
        rbb_free(&dpc);
    }
}

/* A face is drawn when its normal, as the file has it, points to the camera's
 * side: not from behind, nor from within its own plane. */
static void test_a_face_looks_one_way(void)
{
    enum { NORMAL = 0x40 }; /* of the mesh's only triangle, in the file: its z */
    static const float upright[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}, upside_down[9] = {1, 0, 0, 0, -1, 0, 0, 0, -1};
    static const float move[3] = {500.0f, -40.0f, 1000.0f}, north[3] = {0.0f, 1.0f, 0.0f};
    static const float above[3] = {500.0f, 0.0f, 1000.5f}, below[3] = {500.0f, 0.0f, 999.5f}, level[3] = {0.0f, 0.0f, 1000.0f};
    static ow_dpc_skeleton skel;
    static ow_dpc_scene scene;
    ow_dpc_mesh_part *part;
    ow_gpu_vertex v[3];
    rs_bbuf dpc;
    int k;
    build_synthetic_tank_dpc(&dpc);
    OW_ASSERT(dpc.data[NORMAL] == 0x00u && dpc.data[NORMAL + 1] == 0x10u);
    OW_ASSERT_EQ_INT(ow_dpc_parse(dpc.data, dpc.len, NULL, &scene), 0);
    part = &scene.sg_meshes[0].parts[0];
    part->verts[1].u = 0.25f;
    part->verts[1].v = 0.75f;
    OW_ASSERT_EQ_U32(ow_dpc_transform_mesh_part(part, upright, move, 2.0f, above, north, 1, v), 3u);
    OW_ASSERT(v[0].x == 500.0f && v[0].y == -40.0f && v[0].z == 1000.0f && v[0].w == 1.0f && v[0].view_dist == 0.0f);
    OW_ASSERT(v[1].y == 360.0f && v[1].view_dist == 360.0f && v[1].u == 0.25f && v[1].v == 0.75f && v[2].x == 820.0f);
    /* The light comes from above; a dark side has two fifths of the colour. */
    OW_ASSERT(v[2].rgba[0] == 61u && v[2].rgba[1] == 183u && v[2].rgba[2] == 244u && v[2].rgba[3] == 255u);
    OW_ASSERT_EQ_U32(ow_dpc_transform_mesh_part(part, upright, move, 2.0f, above, north, 0, v), 3u);
    OW_ASSERT(fabsf(v[0].view_dist - 40.003f) < 0.001f && v[1].view_dist > 360.0f);
    OW_ASSERT_EQ_U32(ow_dpc_transform_mesh_part(part, upright, move, 2.0f, below, north, 1, v), 0u);
    OW_ASSERT_EQ_U32(ow_dpc_transform_mesh_part(part, upright, move, 2.0f, level, north, 1, v), 0u);
    OW_ASSERT_EQ_U32(ow_dpc_transform_mesh_part(part, upside_down, move, 2.0f, above, north, 1, v), 0u);
    OW_ASSERT_EQ_U32(ow_dpc_transform_mesh_part(part, upside_down, move, 2.0f, below, north, 1, v), 3u);
    OW_ASSERT(v[2].rgba[0] == 26u && v[2].rgba[1] == 84u && v[2].rgba[2] == 122u);
    ow_dpc_free(&scene);
    /* It goes by the normal and not by the order of the corners. */
    dpc.data[NORMAL + 1] = 0xF0u;
    OW_ASSERT_EQ_INT(ow_dpc_parse(dpc.data, dpc.len, NULL, &scene), 0);
    part = &scene.sg_meshes[0].parts[0];
    OW_ASSERT_EQ_U32(ow_dpc_transform_mesh_part(part, upright, move, 2.0f, above, north, 1, v), 0u);
    OW_ASSERT_EQ_U32(ow_dpc_transform_mesh_part(part, upright, move, 2.0f, below, north, 1, v), 3u);
    ow_dpc_free(&scene);
    /* A unit's parts keep it too. */
    OW_ASSERT_EQ_INT(ow_skeleton_parse_dpc(dpc.data, dpc.len, NULL, &skel), 0);
    for (k = 0; k < 3; k++) OW_ASSERT(skel.nodes[0].meshes[0].normals[k] == (k == 2 ? -1.0f : 0.0f));
    ow_skeleton_free(&skel);
    rbb_free(&dpc);
}

/* ---------------------------------------------------------------------------
 * Test 2: Real GOG units.ff:scout_ma.dpc + motion.ff:mwalk1.mc
 * --------------------------------------------------------------------------- */

static void test_real_gog_scout_skeleton(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    ow_vfs *vfs = NULL;
    ow_asset_archives arc;
    ow_dpc_skeleton skel;
    ow_mc_motion clip;
    float m0[OW_SKEL_MAX_BONES][16], m1[OW_SKEL_MAX_BONES][16];
    uint32_t total_tris = 0u, bound_bones = 0u, n, m;
    int diff = 0;

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("  SKIP real GOG scout_ma skeleton (OW_TEST_GAME_DIR unset)\n");
        return;
    }

    OW_ASSERT_EQ_INT(ow_vfs_mount(&vfs, game_dir, NULL), OW_VFS_OK);
    OW_ASSERT_EQ_INT(ow_asset_archives_open(vfs, &arc), 0);
    OW_ASSERT(arc.units_ff != NULL);
    OW_ASSERT(arc.motion_ff != NULL);

    OW_ASSERT_EQ_INT(ow_skeleton_load_ff(arc.units_ff, "scout_ma.dpc", &skel), 0);
    OW_ASSERT_EQ_INT(skel.has_tpc, 1);
    OW_ASSERT_EQ_U32(skel.tpc.count, 6u);
    for (n = 1u; n < OW_SKEL_MAX_BONES; n++) {
        if (skel.bone_to_node[n] >= 0) bound_bones++;
    }
    OW_ASSERT_EQ_U32(bound_bones, 15u);

    for (n = 0u; n < skel.node_count; n++) {
        for (m = 0u; m < skel.nodes[n].mesh_count; m++) {
            total_tris += skel.nodes[n].meshes[m].batch.icount / 3u;
        }
    }
    OW_ASSERT_EQ_U32(total_tris, 160u);

    OW_ASSERT_EQ_INT(ow_mc_load_ff(arc.motion_ff, "mwalk1.mc", &clip), 0);
    OW_ASSERT_EQ_U32(clip.frame_count, 33u);

    ow_skeleton_eval_mc(&skel, &clip, 0.0f, 1, m0);
    ow_skeleton_eval_mc(&skel, &clip, 0.35f, 1, m1);

    for (n = 0u; n < OW_SKEL_MAX_BONES; n++) {
        for (m = 0u; m < 16u; m++) {
            OW_ASSERT(isfinite(m0[n][m]));
            OW_ASSERT(isfinite(m1[n][m]));
            if (fabsf(m0[n][m] - m1[n][m]) > 0.05f) diff = 1;
        }
    }
    OW_ASSERT(diff == 1);

    /* Verify forward orientation math: in Outwars skeleton space bone 12 (rifle)
     * sits at negative Y, so rotating model space 180 deg around +Z maps rifle
     * forward into world +Y at yaw=0. */
    OW_ASSERT(m0[12][13] < 0.0f);

    printf("  PASS GOG scout_ma.dpc + mwalk1.mc: bones=%u/18 tris=%u tpc=%u\n",
           (unsigned)bound_bones, (unsigned)total_tris, (unsigned)skel.tpc.count);

    ow_mc_free(&clip);
    ow_skeleton_free(&skel);
    ow_asset_archives_close(&arc);
    ow_vfs_unmount(vfs);
}

/* ---------------------------------------------------------------------------
 * Test 3: All 11 Shell Screen Transitions (incl. FIRST_RUN_ASSETS & ESC->PAUSE)
 * --------------------------------------------------------------------------- */

static void send_shell_key(ow_shell *sh, ow_game *game, uint8_t dik)
{
    ow_shell_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type     = OW_SHELL_EVT_KEY_DOWN;
    ev.dik_code = dik;
    (void)ow_shell_handle_event(sh, game, &ev);
}

/* Keys as they are in one frame, and what is left of them for the game */
static uint8_t g_keys[256], g_left[256];

static void read_keys(ow_game *game)
{
    memcpy(g_left, g_keys, sizeof g_left);
    ow_game_read_keys(game, g_left);
}

/* A key that a menu or the chat has taken does nothing in the game until it is
 * let go; one that was down before goes on. */
static void test_the_keys_that_a_menu_takes(void)
{
    ow_game_config cfg;
    ow_game *game = NULL;
    ow_shell *sh = NULL;
    ow_shell_chat_line chat[4];
    uint32_t n;

    ow_game_config_defaults(&cfg);
    cfg.game_dir      = NULL;
    cfg.headless      = 0;
    cfg.offscreen     = 1;
    cfg.enable_audio  = 0;
    cfg.enable_input  = 0;
    cfg.renderer_name = "none";
    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
    sh = ow_game_shell(game);
    OW_ASSERT(sh != NULL);
    ow_shell_set_screen(sh, OW_SHELL_IN_GAME);
    memset(g_keys, 0, sizeof g_keys);

    g_keys[OW_DIK_W] = 0x80u;
    read_keys(game);
    OW_ASSERT_EQ_INT(g_left[OW_DIK_W], 0x80);
    /* T opens the chat, and the keys are not the game's while he walks on. What he writes comes by itself. */
    g_keys[OW_DIK_T] = 0x80u;
    read_keys(game);
    OW_ASSERT(g_left[OW_DIK_T] == 0 && g_left[OW_DIK_W] == 0x80);
    g_keys[OW_DIK_T] = 0u;
    g_keys[OW_DIK_A] = 0x80u;
    read_keys(game);
    read_keys(game);
    OW_ASSERT(g_left[OW_DIK_A] == 0 && g_left[OW_DIK_W] == 0x80);
    ow_game_read_text(game, "Ab\b!\xE9");
    /* Return sends it, and is no key of the game's before it goes down again. */
    g_keys[OW_DIK_RETURN] = 0x80u;
    read_keys(game);
    read_keys(game);
    OW_ASSERT(g_left[OW_DIK_RETURN] == 0 && g_left[OW_DIK_A] == 0);
    n = ow_shell_get_chat(sh, chat, 4u);
    OW_ASSERT(n > 0u && strcmp(chat[n - 1u].text, "A!") == 0);
    ow_game_read_text(game, "nobody listens");
    g_keys[OW_DIK_RETURN] = g_keys[OW_DIK_A] = 0u;
    read_keys(game);
    g_keys[OW_DIK_RETURN] = g_keys[OW_DIK_A] = 0x80u;
    read_keys(game);
    OW_ASSERT(g_left[OW_DIK_RETURN] == 0x80 && g_left[OW_DIK_A] == 0x80);
    /* F10 and F11 go round the ways to draw and the levels of detail, a step
     * each time they are pressed. */
    {
        const int mode = (int)ow_game_get_visual_mode(game), detail = (int)ow_game_get_detail_level(game);
        int i;
        for (i = 1; i <= 3; i++) {
            g_keys[OW_DIK_F10] = g_keys[OW_DIK_F11] = 0x80u;
            read_keys(game);
            read_keys(game);
            OW_ASSERT_EQ_INT(ow_game_get_visual_mode(game), (mode + i) % 3);
            OW_ASSERT_EQ_INT(ow_game_get_detail_level(game), (detail + i) % 3);
            g_keys[OW_DIK_F10] = g_keys[OW_DIK_F11] = 0u;
            read_keys(game);
        }
    }
    /* Escape is the pause menu's, and so is all else there. */
    memset(g_keys, 0, sizeof g_keys);
    read_keys(game);
    g_keys[OW_DIK_ESCAPE] = 0x80u;
    read_keys(game);
    OW_ASSERT(g_left[OW_DIK_ESCAPE] == 0 && ow_shell_get_screen(sh) == OW_SHELL_PAUSE);
    g_keys[OW_DIK_DOWN] = 0x80u;
    read_keys(game);
    OW_ASSERT_EQ_INT(g_left[OW_DIK_DOWN], 0);
    OW_ASSERT_EQ_INT(ow_game_should_quit(game), 0);
    ow_game_destroy(game);

    /* Where there are no menus Escape ends the game. */
    game = NULL;
    cfg.headless = 1;
    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
    memset(g_keys, 0, sizeof g_keys);
    g_keys[OW_DIK_T] = 0x80u;
    read_keys(game);
    OW_ASSERT(g_left[OW_DIK_T] == 0x80 && ow_game_should_quit(game) == 0);
    g_keys[OW_DIK_ESCAPE] = 0x80u;
    read_keys(game);
    OW_ASSERT_EQ_INT(ow_game_should_quit(game), 1);
    ow_game_destroy(game);
}

/* The screen that there is, and the music that it wants */
static void shows(const ow_shell *sh, ow_shell_screen screen, int music)
{
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(sh), (int)screen);
    OW_ASSERT_EQ_INT(ow_shell_music(sh), music);
}

static void shell_click(ow_shell *sh, ow_game *game, int x, int y)
{
    ow_shell_event event = {0};
    event.x = x;
    event.y = y;
    event.type = OW_SHELL_EVT_MOUSE_DOWN;
    OW_ASSERT_EQ_INT(ow_shell_handle_event(sh, game, &event), 1);
    /* game_menu_mouse delivers the release only while in a menu. */
    if (ow_game_in_menu(game)) {
        event.type = OW_SHELL_EVT_MOUSE_UP;
        OW_ASSERT_EQ_INT(ow_shell_handle_event(sh, game, &event), 1);
    } else {
        OW_ASSERT_EQ_INT(ow_shell_get_screen(sh), OW_SHELL_IN_GAME);
    }
}

static void test_single_mission_armory(void)
{
    const char *dir = getenv("OW_TEST_GAME_DIR");
    const int32_t weapons[5] = {2, 5, 2, 1, 3};
    const int32_t slots[6] = {OW_WEAP_PULSE_RIFLE, OW_WEAP_PLASMA_CANNON, OW_WEAP_GUIDED_MISSILE,
                              OW_WEAP_SWARM_MISSILE, OW_WEAP_REMOTE_MINE, OW_WEAP_PROX_MINE};
    if (!dir || !*dir) {
        puts("  SKIP armory test (OW_TEST_GAME_DIR unset)");
        return;
    }
    for (int enhanced = 0; enhanced < 2; ++enhanced) {
        ow_game_config cfg;
        ow_game *game = NULL;
        ow_shell *sh;
        const ow_sim *sim;
        ow_game_config_defaults(&cfg);
        cfg.game_dir = dir;
        cfg.offline = cfg.enable_shell = cfg.offscreen = 1;
        cfg.enable_audio = cfg.enable_input = 0;
        cfg.renderer_name = "none";
        cfg.visual_mode = enhanced ? OW_VMODE_ENHANCED : OW_VMODE_CLASSIC_SW;
        OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
        sh = ow_game_shell(game);
        send_shell_key(sh, game, OW_DIK_DOWN);
        send_shell_key(sh, game, OW_DIK_RETURN);
        send_shell_key(sh, game, OW_DIK_RETURN);
        shows(sh, OW_SHELL_BRIEFING, OW_MUSIC_BRIEFING);
        send_shell_key(sh, game, OW_DIK_RETURN);
        shows(sh, OW_SHELL_LOADOUT, OW_MUSIC_SHIP);
        if (enhanced) {
            /* Default focus is Deploy. Pass Back, then use the selectors. */
            static const int delta[] = {1, 0, -1, 3, -1, 1, -1, 1, 2};
            send_shell_key(sh, game, OW_DIK_DOWN);
            for (int i = 0; i < 9; ++i) {
                send_shell_key(sh, game, OW_DIK_DOWN);
                for (int k = 0; k < abs(delta[i]); ++k)
                    send_shell_key(sh, game, delta[i] < 0 ? OW_DIK_LEFT : OW_DIK_RIGHT);
            }
            send_shell_key(sh, game, OW_DIK_DOWN);
            send_shell_key(sh, game, OW_DIK_RETURN);
        } else {
            /* Real armor.spt, weapons.spt and team.spt hotspot coordinates. */
            shell_click(sh, game, 500, 146);
            shell_click(sh, game, 156, 87);
            shell_click(sh, game, 289, 92);
            shell_click(sh, game, 490, 131);
            shell_click(sh, game, 371, 92);
            shell_click(sh, game, 490, 173);
            shell_click(sh, game, 289, 202);
            shell_click(sh, game, 490, 131);
            shell_click(sh, game, 371, 202);
            shell_click(sh, game, 490, 117);
            shell_click(sh, game, 330, 373);
            shell_click(sh, game, 490, 145);
            shell_click(sh, game, 171, 253);
            shell_click(sh, game, 340, 325);
            shell_click(sh, game, 464, 132);
            shell_click(sh, game, 340, 375);
            shell_click(sh, game, 464, 84);
            shell_click(sh, game, 154, 321);
        }
        shows(sh, OW_SHELL_IN_GAME, OW_MUSIC_NOT_YET);
        sim = ow_game_sim_const(game);
        OW_ASSERT(sim->loaded && !sim->mission.multiplayer && !strcmp(sim->mission_name, "ia01"));
        OW_ASSERT_EQ_INT(sim->player.combat.suit_class, OW_SUIT_ASSAULT);
        OW_ASSERT_EQ_INT(sim->player.combat.gender, 0);
        OW_ASSERT_EQ_INT(sim->mission.squadmates[0], 4);
        OW_ASSERT_EQ_INT(sim->mission.squadmates[1], 0);
        OW_ASSERT_EQ_INT(sim->mission.squadmates[2], -1);
        for (int i = 0; i < 5; ++i) OW_ASSERT_EQ_INT(sim->mission.weapons[i], weapons[i]);
        for (int i = 0; i < 6; ++i) OW_ASSERT_EQ_INT(sim->player.combat.weapon_ids[i], slots[i]);
        ow_game_destroy(game);
    }
}

static void test_shell_all_11_screens(void)
{
    ow_game_config cfg;
    ow_game *game = NULL;
    ow_shell *sh = NULL;
    ow_shell_chat_line chat[4];
    char jbuf[1024];
    int i;

    /* Start with NO game_dir configured -> must land on FIRST_RUN_ASSETS! */
    ow_game_config_defaults(&cfg);
    cfg.game_dir      = NULL;
    cfg.headless      = 0;
    cfg.offscreen     = 1;
    cfg.enable_audio  = 0;
    cfg.enable_input  = 0;
    cfg.renderer_name = "none";
    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);

    sh = ow_game_shell(game);
    OW_ASSERT(sh != NULL);
    OW_ASSERT_EQ_INT(ow_shell_is_active(sh), 1);
    shows(sh, OW_SHELL_FIRST_RUN_ASSETS, OW_MUSIC_SILENCE);

    /* 0 FIRST_RUN_ASSETS -> [5] Continue -> 1 MAIN_MENU, and it clicks */
    send_shell_key(sh, game, OW_DIK_5);
    OW_ASSERT(ow_game_sim(game)->audio_event_count == 1u && ow_game_sim(game)->audio_events[0].sfx_id == 0x7A);
    shows(sh, OW_SHELL_MAIN_MENU, OW_MUSIC_MENU);

    /* 1 MAIN_MENU -> [1] Solo Campaign -> 2 CAMPAIGN */
    send_shell_key(sh, game, OW_DIK_1);
    shows(sh, OW_SHELL_CAMPAIGN, OW_MUSIC_MENU);

    /* 2 CAMPAIGN -> [3] Loadout -> 3 LOADOUT */
    send_shell_key(sh, game, OW_DIK_3);
    shows(sh, OW_SHELL_LOADOUT, OW_MUSIC_SHIP);

    /* 3 LOADOUT -> cycle suit & jump to 4 BRIEFING */
    send_shell_key(sh, game, OW_DIK_RIGHT);
    ow_shell_set_screen(sh, OW_SHELL_BRIEFING);
    shows(sh, OW_SHELL_BRIEFING, OW_MUSIC_BRIEFING);

    /* 4 BRIEFING -> 5 IN_GAME -> ESC opens 6 PAUSE (MUST NOT quit!) */
    ow_shell_set_screen(sh, OW_SHELL_IN_GAME);
    shows(sh, OW_SHELL_IN_GAME, OW_MUSIC_NOT_YET);
    send_shell_key(sh, game, OW_DIK_ESCAPE);
    shows(sh, OW_SHELL_PAUSE, OW_MUSIC_NOT_YET);
    OW_ASSERT_EQ_INT(ow_game_should_quit(game), 0);

    /* 6 PAUSE -> [3] Options -> 10 OPTIONS -> ESC returns to 6 PAUSE */
    send_shell_key(sh, game, OW_DIK_3);
    shows(sh, OW_SHELL_OPTIONS, OW_MUSIC_NOT_YET);
    send_shell_key(sh, game, OW_DIK_ESCAPE);
    shows(sh, OW_SHELL_PAUSE, OW_MUSIC_NOT_YET);

    /* 6 PAUSE -> ESC resumes 5 IN_GAME */
    send_shell_key(sh, game, OW_DIK_ESCAPE);
    shows(sh, OW_SHELL_IN_GAME, OW_MUSIC_NOT_YET);

    /* 7 DEBRIEF -> [3] Main Menu -> 1 MAIN_MENU */
    ow_shell_set_screen(sh, OW_SHELL_DEBRIEF);
    shows(sh, OW_SHELL_DEBRIEF, OW_MUSIC_BRIEFING);
    send_shell_key(sh, game, OW_DIK_3);
    shows(sh, OW_SHELL_MAIN_MENU, OW_MUSIC_MENU);

    /* 1 MAIN_MENU -> [2] Skirmish -> 8 SKIRMISH -> ESC -> MAIN_MENU */
    send_shell_key(sh, game, OW_DIK_2);
    shows(sh, OW_SHELL_SKIRMISH, OW_MUSIC_MENU);
    send_shell_key(sh, game, OW_DIK_ESCAPE);
    shows(sh, OW_SHELL_MAIN_MENU, OW_MUSIC_MENU);

    /* 1 MAIN_MENU -> [5] Options -> 10 OPTIONS -> ESC returns to MAIN_MENU */
    send_shell_key(sh, game, OW_DIK_5);
    shows(sh, OW_SHELL_OPTIONS, OW_MUSIC_MENU);
    for (i = 0; i < 4; i++) send_shell_key(sh, game, OW_DIK_DOWN);
    for (i = 0; i < 3; i++) send_shell_key(sh, game, i < 2 ? OW_DIK_LEFT : OW_DIK_RIGHT);
    OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 20 && strstr(jbuf, "\"audio_vol_pct\":90,") != NULL);
    send_shell_key(sh, game, OW_DIK_ESCAPE);
    shows(sh, OW_SHELL_MAIN_MENU, OW_MUSIC_MENU);

    /* 1 MAIN_MENU -> [3] MP Browser -> 9 MP_BROWSER -> ESC -> MAIN_MENU */
    send_shell_key(sh, game, OW_DIK_3);
    shows(sh, OW_SHELL_MP_BROWSER, OW_MUSIC_SHIP);
    send_shell_key(sh, game, OW_DIK_ESCAPE);
    shows(sh, OW_SHELL_MAIN_MENU, OW_MUSIC_MENU);

    /* Chat & JSON serialization */
    ow_shell_push_chat(sh, "Vespera", "Dropzone ready!", 0);
    OW_ASSERT_EQ_U32(ow_shell_get_chat(sh, chat, 4u), 1u);
    OW_ASSERT_STREQ(chat[0].sender, "Vespera");
    OW_ASSERT_STREQ(chat[0].text, "Dropzone ready!");
    OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 20);
    OW_ASSERT(strstr(jbuf, "\"screen\":\"main_menu\"") != NULL);

    ow_game_destroy(game);
    printf("  PASS all 11 Shell UI screen transitions, ESC->PAUSE, chat & JSON\n");
}

/* ---------------------------------------------------------------------------
 * Test 4: Audio Bridge Event Draining & WebAudio JSON
 * --------------------------------------------------------------------------- */

static void test_audio_bridge_and_web_json(void)
{
    ow_sim sim;
    ow_audio_bridge *bridge = NULL;
    const int32_t shot[3] = {500, 0, 0}, burst[3] = {-400, 400, 0};
    char json[4096];
    int n;

    ow_sim_init(&sim);
    sim.loaded = 1;
    snprintf(sim.mission_name, sizeof(sim.mission_name), "Mik01");
    sim.player.pos[0] = 0; sim.player.pos[1] = 0; sim.player.pos[2] = 0;
    sim.player.yaw_deg = 0.0f;
    sim.mission.atmo_raw.cd_track = 3;
    sim.mission.atmo_raw.sound_use_special_id = 1;
    ow_music_begin(&sim);

    OW_ASSERT_EQ_INT(ow_audio_bridge_init(&bridge), 0);
    OW_ASSERT(bridge != NULL);
    OW_ASSERT_EQ_INT(ow_audio_bridge_on_mission_load(bridge, &sim, NULL), 0);

    /* The ear is the camera, not the player: this shot is on his right, and on
     * its left. */
    sim.camera.rate = 40;
    sim.camera.pos[0] = 1000;
    /* a shot, a burst, something taken and a door */
    ow_sound(&sim, 0x41, 7, 90, shot);
    ow_sound(&sim, 0x4F, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, burst);
    ow_sound(&sim, 0x63, 0, OW_SOUND_AS_IT_IS, NULL);
    ow_sound(&sim, 0x58, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, burst);

    OW_ASSERT_EQ_INT(ow_audio_bridge_sync(bridge, &sim, NULL, 33u), 1);
    OW_ASSERT_EQ_U32(sim.audio_event_count, 0u);

    n = ow_audio_bridge_drain_web_events_json(bridge, &sim, json, sizeof(json));
    OW_ASSERT(n > 40);
    OW_ASSERT(strstr(json, "\"kind\":\"music\",\"track\":6") != NULL);
    OW_ASSERT(strstr(json, "\"kind\":\"weapon\"") != NULL);
    OW_ASSERT(strstr(json, "\"kind\":\"explosion\"") != NULL);
    OW_ASSERT(strstr(json, "\"kind\":\"pickup\"") != NULL);
    OW_ASSERT(strstr(json, "\"kind\":\"mission\",\"sfx_id\":88") != NULL);
    OW_ASSERT(strstr(json, "\"pan\":-1.00") != NULL && strstr(json, "\"pan\":1.00") == NULL);

    /* Second drain returns empty JSON array */
    n = ow_audio_bridge_drain_web_events_json(bridge, &sim, json, sizeof(json));
    OW_ASSERT_EQ_INT(n, 2);
    OW_ASSERT_STREQ(json, "[]");

    /* The jets are asked for in every update. The browser hears of them again
     * when its tone is over, and nothing of what goes along or ends. */
    for (n = 0; n < 9; n++) {
        ow_sound(&sim, 0x52, 1, OW_SOUND_AS_IT_IS, shot);
        ow_sound_along(&sim, 0x41, 7, burst);
        OW_ASSERT_EQ_INT(ow_audio_bridge_sync(bridge, &sim, NULL, 33u), 1);
        (void)ow_audio_bridge_drain_web_events_json(bridge, &sim, json, sizeof(json));
        OW_ASSERT_EQ_INT(strstr(json, "\"kind\":\"jetpack\"") != NULL, n % 7 == 0);
        OW_ASSERT(strstr(json, "\"kind\":\"weapon\"") == NULL);
    }
    ow_sound_end(&sim, 0x52, 1);
    OW_ASSERT_EQ_INT(ow_audio_bridge_sync(bridge, &sim, NULL, 33u), 1);
    (void)ow_audio_bridge_drain_web_events_json(bridge, &sim, json, sizeof(json));
    OW_ASSERT_STREQ(json, "[]");

    /* Optional real GOG oc.gry offline mixer check */
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    {
        const char *game_dir = getenv("OW_TEST_GAME_DIR");
        if (game_dir != NULL && game_dir[0] != '\0') {
            ow_vfs *vfs = NULL;
            ow_audio_config acfg;
            ow_audio_ctx *audio = NULL;
            float mix_buf[256 * 2];
            double energy = 0.0;
            size_t k;

            OW_ASSERT_EQ_INT(ow_vfs_mount(&vfs, game_dir, NULL), OW_VFS_OK);
            ow_audio_config_defaults(&acfg);
            acfg.vfs         = vfs;
            acfg.open_device = 0;
            OW_ASSERT_EQ_INT(ow_audio_create(&audio, &acfg), 0);
            OW_ASSERT_EQ_INT(ow_audio_bridge_on_mission_load(bridge, &sim, audio), 0);

            ow_sound(&sim, 0x41, 7, OW_SOUND_AS_IT_IS, NULL);
            OW_ASSERT_EQ_INT(ow_audio_bridge_sync(bridge, &sim, audio, 33u), 1);

            ow_audio_mix_frames(audio, mix_buf, 256u);
            for (k = 0u; k < 512u; k++) energy += fabs((double)mix_buf[k]);
            OW_ASSERT(energy > 0.001);

            ow_audio_destroy(audio);
            ow_vfs_unmount(vfs);
            printf("  PASS GOG oc.gry offline 3D SFX mix energy=%.4f\n", energy);
        }
    }
#endif

    ow_audio_bridge_shutdown(bridge);
    ow_sim_destroy(&sim);
    printf("  PASS audio bridge sync + WebAudio JSON drain\n");
}

/* ---------------------------------------------------------------------------
 * Test 5: Offscreen GL3 Mik01 Animated Units + Switches + HUD Across 3 Visual Modes
 * --------------------------------------------------------------------------- */

#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
/* Check the actual saved frame, including the HUD and the translucent pause
 * dialog. Blending in a second application should never change these pixels. */
static int opaque_capture(const char *path, const ow_capture_receipt *receipt)
{
    uint32_t w, h;
    uint8_t *pixels = NULL;
    if (ow_png_read_rgba(path, &pixels, &w, &h) != 0 || !pixels) return 0;
    int opaque = w == (uint32_t)receipt->width && h == (uint32_t)receipt->height;
    for (size_t i = 0; opaque && i < (size_t)w * h; ++i) opaque = pixels[4u * i + 3u] == 255u;
    ow_tex_free(pixels);
    return opaque;
}
#endif

static void test_offscreen_gl3_mik01_all_modes(void)
{
#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    const char *cap_dir  = getenv("OW_CAPTURE_DIR");
    int temp_caps = 0;
    ow_game_config cfg;
    ow_game *game = NULL;
    char p_sw[512], p_d3d[512], p_enh[512], p_menu[512];
    ow_capture_receipt r_sw, r_d3d, r_enh, r_menu;
    ow_sim *sim;
    ow_sim_fx_event fx;

    memset(&r_sw, 0, sizeof(r_sw));
    memset(&r_d3d, 0, sizeof(r_d3d));
    memset(&r_enh, 0, sizeof(r_enh));
    memset(&r_menu, 0, sizeof(r_menu));

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("  SKIP offscreen GL3 Mik01 render (OW_TEST_GAME_DIR unset)\n");
        return;
    }
    if (cap_dir == NULL || cap_dir[0] == '\0') {
        cap_dir   = "/tmp";
        temp_caps = 1;
    } else {
        (void)ow_rs_mkdir(cap_dir);
    }

    ow_game_config_defaults(&cfg);
    cfg.game_dir      = game_dir;
    cfg.offline = cfg.enable_shell = 1;
    cfg.headless      = 0;
    cfg.offscreen     = 1;
    cfg.enable_audio  = 0;
    cfg.enable_input  = 0;
    cfg.renderer_name = "gl3";
    cfg.visual_mode   = OW_VMODE_CLASSIC_D3D;
    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
    /* The title and briefing must work before the first level loads. */
    {
        ow_shell *sh = ow_game_shell(game);
        ow_shell_event mouse = {0};
        char state[2048];
        ow_capture_receipt overview, orders;
        snprintf(p_menu, sizeof p_menu, "%s/s2_shell_menu.png", cap_dir);
        OW_ASSERT(sh && !ow_game_sim_const(game)->loaded);
        OW_ASSERT_EQ_INT(ow_shell_set_save_directory(sh, cap_dir), 0);
        /* Click the second hangar entry at 1x, 1.5x and 2x. The pointer
         * always uses output pixels, including after a resize. A click in
         * the gap just above the entry must leave the title open. */
        {
            static const int cases[][5] = {
                {640, 480, 160, 171, 191},
                {1280, 720, 480, 256, 285},
                {1920, 1080, 620, 402, 448}
            };
            for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
                const int *dims = cases[i];
                OW_ASSERT_EQ_INT(ow_game_set_visual_mode(game, OW_VMODE_ENHANCED, dims[0], dims[1]), 0);
                OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_menu, -1, dims[0], dims[1], &r_menu), 0);
                OW_ASSERT(r_menu.non_black_pct > 60.0f);
                mouse.type = OW_SHELL_EVT_MOUSE_DOWN;
                mouse.x = dims[2];
                mouse.y = dims[3];
                OW_ASSERT_EQ_INT(ow_shell_handle_event(sh, game, &mouse), 1);
                OW_ASSERT_EQ_INT(ow_shell_get_screen(sh), OW_SHELL_MAIN_MENU);
                mouse.y = dims[4];
                OW_ASSERT_EQ_INT(ow_shell_handle_event(sh, game, &mouse), 1);
                OW_ASSERT_EQ_INT(ow_shell_get_screen(sh), OW_SHELL_SKIRMISH);
                send_shell_key(sh, game, OW_DIK_ESCAPE);
                OW_ASSERT_EQ_INT(ow_shell_get_screen(sh), OW_SHELL_MAIN_MENU);
            }
            OW_ASSERT_EQ_INT(ow_game_set_visual_mode(game, OW_VMODE_CLASSIC_D3D, 640, 480), 0);
        }
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_menu, -1, 640, 480, &r_menu), 0);
        OW_ASSERT(r_menu.non_black_pct > 25.0f);
        send_shell_key(sh, game, OW_DIK_RETURN);
        OW_ASSERT_EQ_INT(ow_shell_get_screen(sh), OW_SHELL_CAMPAIGN);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_menu, -1, 640, 480, &r_menu), 0);
        mouse.type = OW_SHELL_EVT_MOUSE_DOWN;
        mouse.x = 58;
        mouse.y = 170;
        OW_ASSERT_EQ_INT(ow_shell_handle_event(sh, game, &mouse), 1);
        OW_ASSERT(ow_shell_serialize_state_json(sh, state, sizeof state) > 0);
        OW_ASSERT(strstr(state, "\"save_slot\":6,") != NULL);
        mouse.y = 355;
        OW_ASSERT_EQ_INT(ow_shell_handle_event(sh, game, &mouse), 1);
        OW_ASSERT_EQ_INT(ow_shell_get_screen(sh), OW_SHELL_ENLIST);
        send_shell_key(sh, game, OW_DIK_W); /* neither goes up nor writes anything by itself */
        send_shell_key(sh, game, OW_DIK_2);
        ow_game_read_text(game, "Ws\b2");
        OW_ASSERT(ow_shell_serialize_state_json(sh, state, sizeof state) > 0);
        OW_ASSERT(strstr(state, "\"pilot\":\"W2\"") != NULL);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_menu, -1, 640, 480, &r_menu), 0);
        OW_ASSERT(r_menu.non_black_pct > 25.0f);
        send_shell_key(sh, game, OW_DIK_ESCAPE);
        OW_ASSERT_EQ_INT(ow_shell_get_screen(sh), OW_SHELL_CAMPAIGN);
        /* The page for network games, in the middle of any picture: his name is at its upper left, and the way back below
         * the list at the right. */
        for (int mode = OW_VMODE_CLASSIC_D3D; mode <= OW_VMODE_ENHANCED; mode++) {
            static const int AT[2][6] = {{640, 480, 60, 63, 500, 270}, {1280, 720, 240, 94, 930, 400}};
            const int *p = AT[mode == OW_VMODE_ENHANCED];
            OW_ASSERT_EQ_INT(ow_game_set_visual_mode(game, mode, p[0], p[1]), 0);
            ow_shell_set_screen(sh, OW_SHELL_MP_ROOM);
            OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_menu, -1, p[0], p[1], &r_menu), 0);
            mouse.x = p[2];
            mouse.y = p[3];
            OW_ASSERT_EQ_INT(ow_shell_writes(sh), 0);
            OW_ASSERT_EQ_INT(ow_shell_handle_event(sh, game, &mouse), 1);
            OW_ASSERT_EQ_INT(ow_shell_writes(sh), 2);
            OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_menu, -1, p[0], p[1], &r_menu), 0);
            mouse.x = p[4];
            mouse.y = p[5];
            OW_ASSERT_EQ_INT(ow_shell_handle_event(sh, game, &mouse), 1);
            OW_ASSERT_EQ_INT(ow_shell_get_screen(sh), OW_SHELL_MAIN_MENU);
        }
        OW_ASSERT_EQ_INT(ow_game_set_visual_mode(game, OW_VMODE_CLASSIC_D3D, 640, 480), 0);
        ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
        send_shell_key(sh, game, OW_DIK_DOWN);
        send_shell_key(sh, game, OW_DIK_RETURN);
        OW_ASSERT_EQ_INT(ow_shell_get_screen(sh), OW_SHELL_SKIRMISH);
        send_shell_key(sh, game, OW_DIK_RETURN);
        OW_ASSERT_EQ_INT(ow_shell_get_screen(sh), OW_SHELL_BRIEFING);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_menu, -1, 640, 480, &overview), 0);
        {
            ow_shell_presentation clip;
#if defined(OW_HAVE_FFMPEG) && OW_HAVE_FFMPEG
            OW_ASSERT_EQ_INT(ow_shell_get_presentation(sh, &clip), 1);
            OW_ASSERT_STREQ(clip.name, "standinb.avi");
            OW_ASSERT_EQ_INT(ow_game_step(game, 200), 0);
            OW_ASSERT_EQ_INT(ow_shell_get_presentation(sh, &clip), 1);
            OW_ASSERT_EQ_INT(clip.frame, 4);
            OW_ASSERT(ow_shell_serialize_state_json(sh, state, sizeof state) > 0);
            OW_ASSERT(strstr(state, "\"presentation\":\"standinb.avi\"") &&
                      strstr(state, "\"frame\":4,") && strstr(state, "\"elapsed_ms\":200,"));
            shell_click(sh, game, 210, 94);
            OW_ASSERT_EQ_INT(ow_shell_get_presentation(sh, &clip), 1);
            OW_ASSERT_EQ_INT(clip.frame, 1);
            OW_ASSERT_EQ_INT(ow_game_step(game, 100), 0);
            send_shell_key(sh, game, OW_DIK_R);
            OW_ASSERT_EQ_INT(ow_shell_get_presentation(sh, &clip), 1);
            OW_ASSERT_EQ_INT(clip.frame, 1);
#else
            OW_ASSERT_EQ_INT(ow_shell_get_presentation(sh, &clip), 0);
#endif
        }
        mouse.x = 161;
        mouse.y = 235;
        OW_ASSERT_EQ_INT(ow_shell_handle_event(sh, game, &mouse), 1);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_menu, -1, 640, 480, &orders), 0);
        OW_ASSERT(strcmp(overview.sha256_hex, orders.sha256_hex) != 0);
        OW_ASSERT(ow_shell_serialize_state_json(sh, state, sizeof state) > 0);
        OW_ASSERT(strstr(state, "\"brief_kind\":1,") && strstr(state, "\"campaign_mission\":\"ia01\""));
        send_shell_key(sh, game, OW_DIK_ESCAPE);
        OW_ASSERT_EQ_INT(ow_shell_get_screen(sh), OW_SHELL_SKIRMISH);
        OW_ASSERT(!ow_game_sim_const(game)->loaded);
        send_shell_key(sh, game, OW_DIK_ESCAPE);
        OW_ASSERT_EQ_INT(ow_shell_get_screen(sh), OW_SHELL_MAIN_MENU);
        ow_shell_set_screen(sh, OW_SHELL_IN_GAME);
    }
    OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Mik01", NULL, 42u), 0);

    sim = ow_game_sim(game);
    /* Inject active projectile, explosion FX, CTF flag, and chat to exercise full pipeline */
    sim->projectiles[0].active    = 1;
    sim->projectiles[0].weapon_id = OW_WEAP_PLASMA_CANNON;
    sim->projectiles[0].pos[0]    = sim->player.pos[0] + 220;
    sim->projectiles[0].pos[1]    = sim->player.pos[1] - 320;
    sim->projectiles[0].pos[2]    = sim->player.pos[2] + 90;
    sim->projectiles[0].move.vel[0] = 1200.0f;
    sim->projectiles[0].move.vel[1] = -1200.0f;
    sim->projectiles[0].ttl       = 60;
    sim->projectiles[1]           = sim->projectiles[0];
    sim->projectiles[1].weapon_id = OW_WEAP_PROX_MINE;
    sim->projectiles[1].pos[0]   += 100;

    memset(&fx, 0, sizeof(fx));
    fx.kind   = OW_FX_EVT_EXPLOSION;
    fx.pos[0] = sim->player.pos[0] - 260;
    fx.pos[1] = sim->player.pos[1] - 360;
    fx.pos[2] = sim->player.pos[2] + 100;
    fx.radius = 180.0f;
    fx.ttl_ms = 600u;
    fx.rgba[0] = 255u; fx.rgba[1] = 156u; fx.rgba[2] = 48u; fx.rgba[3] = 235u;
    ow_sim_push_fx_event(sim, &fx);

    if (ow_game_shell(game) != NULL) {
        ow_shell_push_chat(ow_game_shell(game), "Vespera", "Stage 2 render check", 0);
    }

    (void)ow_game_step(game, 33u);

    snprintf(p_sw,   sizeof(p_sw),   "%s/s2_mik01_sw.png",   cap_dir);
    snprintf(p_d3d,  sizeof(p_d3d),  "%s/s2_mik01_d3d.png",  cap_dir);
    snprintf(p_enh,  sizeof(p_enh),  "%s/s2_mik01_enh.png",  cap_dir);
    snprintf(p_menu, sizeof(p_menu), "%s/s2_shell_menu.png", cap_dir);

    OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_enh, OW_VMODE_ENHANCED,    0, 0, &r_menu), 0); /* with its own textures */
    OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_sw,  OW_VMODE_CLASSIC_SW,  0, 0, &r_sw),  0);
    OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_d3d, OW_VMODE_CLASSIC_D3D, 0, 0, &r_d3d), 0);
    OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_enh, OW_VMODE_ENHANCED,    0, 0, &r_enh), 0);

    OW_ASSERT_EQ_INT(r_sw.width, 640);
    OW_ASSERT_EQ_INT(r_sw.height, 480);
    OW_ASSERT_EQ_INT(r_enh.width, 1280);
    OW_ASSERT_EQ_INT(r_enh.height, 720);
    OW_ASSERT(r_sw.non_black_pct > 15.0f);
    OW_ASSERT(r_d3d.non_black_pct > 15.0f);
    OW_ASSERT(r_enh.non_black_pct > 15.0f);
    OW_ASSERT(opaque_capture(p_enh, &r_enh));
    OW_ASSERT(opaque_capture(p_sw, &r_sw));
    OW_ASSERT(opaque_capture(p_d3d, &r_d3d));
    OW_ASSERT(strcmp(r_sw.sha256_hex, r_d3d.sha256_hex) != 0);
    OW_ASSERT(strcmp(r_d3d.sha256_hex, r_enh.sha256_hex) != 0);
    OW_ASSERT(strcmp(r_menu.sha256_hex, r_enh.sha256_hex) == 0);

    /* Repeated draws, including a trip back through the other texture table,
     * must not animate the actors, consume random numbers, or change the view. */
    {
        ow_capture_receipt again, other;
        char before[OW_SHA256_HEX_SIZE], after[OW_SHA256_HEX_SIZE];
        const uint32_t rng = sim->rng_state;
        ow_sim_compute_state_hash(sim, before);
        OW_ASSERT(r_enh.collected_faces > 0u);
        OW_ASSERT(strcmp(r_enh.backend, "opengl33") == 0 && r_enh.driver[0] == 0);
        OW_ASSERT(strcmp(r_d3d.backend, r_enh.backend) == 0);
        OW_ASSERT(strcmp(r_sw.backend, "software") == 0 && r_sw.driver[0] == 0);
        OW_ASSERT(r_d3d.collected_faces > 0u && r_sw.collected_faces == 0u);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_enh, OW_VMODE_ENHANCED, 0, 0, &again), 0);
        OW_ASSERT_EQ_U32(again.collected_faces, r_enh.collected_faces);
        OW_ASSERT(strcmp(again.sha256_hex, r_enh.sha256_hex) == 0);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_d3d, OW_VMODE_CLASSIC_D3D, 0, 0, &other), 0);
        OW_ASSERT(strcmp(other.sha256_hex, r_d3d.sha256_hex) == 0);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_enh, OW_VMODE_ENHANCED, 0, 0, &again), 0);
        OW_ASSERT(strcmp(again.sha256_hex, r_enh.sha256_hex) == 0);
        /* For a card: the same polygons at twice the size and with the other
         * instruments, and the general renderer at another shape */
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_d3d, OW_VMODE_CLASSIC_D3D, 1280, 960, &other), 0);
        OW_ASSERT_EQ_U32(other.collected_faces, r_d3d.collected_faces);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_d3d, OW_VMODE_CLASSIC_D3D, 1280, 720, &other), 0);
        OW_ASSERT_EQ_U32(other.collected_faces, 0u);
        ow_game_set_hud_style(game, OW_HUD_STYLE_ENHANCED);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_d3d, OW_VMODE_CLASSIC_D3D, 0, 0, &other), 0);
        OW_ASSERT_EQ_U32(other.collected_faces, r_d3d.collected_faces);
        OW_ASSERT(strcmp(other.sha256_hex, r_d3d.sha256_hex) != 0);
        ow_game_set_hud_style(game, OW_HUD_STYLE_AUTO);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_d3d, OW_VMODE_CLASSIC_D3D, 0, 0, &other), 0);
        OW_ASSERT(strcmp(other.sha256_hex, r_d3d.sha256_hex) == 0);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_sw, OW_VMODE_CLASSIC_SW, 0, 0, &other), 0);
        OW_ASSERT(strcmp(other.sha256_hex, r_sw.sha256_hex) == 0);
        send_shell_key(ow_game_shell(game), game, OW_DIK_ESCAPE);
        OW_ASSERT_EQ_INT(ow_shell_get_screen(ow_game_shell(game)), OW_SHELL_PAUSE);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_menu, OW_VMODE_ENHANCED, 0, 0, &other), 0);
        OW_ASSERT_EQ_U32(other.collected_faces, r_enh.collected_faces);
        OW_ASSERT(opaque_capture(p_menu, &other));
        OW_ASSERT(strcmp(other.sha256_hex, r_enh.sha256_hex) != 0);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_menu, OW_VMODE_CLASSIC_D3D, 0, 0, &other), 0);
        OW_ASSERT_EQ_U32(other.collected_faces, r_d3d.collected_faces);
        OW_ASSERT(strcmp(other.sha256_hex, r_d3d.sha256_hex) != 0);
        send_shell_key(ow_game_shell(game), game, OW_DIK_ESCAPE);
        OW_ASSERT_EQ_INT(ow_shell_get_screen(ow_game_shell(game)), OW_SHELL_IN_GAME);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_enh, OW_VMODE_ENHANCED, 0, 0, &again), 0);
        OW_ASSERT(strcmp(again.sha256_hex, r_enh.sha256_hex) == 0);
        ow_sim_compute_state_hash(sim, after);
        OW_ASSERT(strcmp(before, after) == 0);
        OW_ASSERT_EQ_U32(sim->rng_state, rng);
    }

    /* Exercise dynamic switch destruction & Shell MAIN_MENU capture */
    if (sim->has_dpc && sim->dpc.switch_count > 0u) {
        sim->dpc.switches[0].destroyed = 1;
        sim->dpc.switches[0].state     = 1u;
    }
    if (ow_game_shell(game) != NULL) {
        ow_shell_set_screen(ow_game_shell(game), OW_SHELL_MAIN_MENU);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_menu, OW_VMODE_CLASSIC_D3D, 0, 0, &r_menu), 0);
        OW_ASSERT(r_menu.non_black_pct > 25.0f);
        OW_ASSERT(strcmp(r_menu.sha256_hex, r_d3d.sha256_hex) != 0);

        /* A click on a choice takes the next one, and at its left end, where the arrow is, the one
         * before. The page is 600 by 440 in the middle, and this is its fourth line. */
        {
            static const int32_t at[4] = {190, 560, 56, 180}, style[4] = {1, 2, 1, 0};
            ow_shell *sh = ow_game_shell(game);
            ow_capture_receipt page;
            ow_shell_event ev;
            int k;
            ow_shell_set_screen(sh, OW_SHELL_CONTROLS);
            OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_menu, OW_VMODE_CLASSIC_D3D, 0, 0, &page), 0);
            for (k = 0; k < 4; k++) {
                memset(&ev, 0, sizeof ev);
                ev.type = OW_SHELL_EVT_MOUSE_DOWN;
                ev.x    = at[k];
                ev.y    = 20 + 44 + 102 + 14;
                OW_ASSERT_EQ_INT(ow_shell_handle_event(sh, game, &ev), 1);
                OW_ASSERT_EQ_INT(ow_game_get_hud_style(game), style[k]);
            }
            ev.y = 20 + 44 + 136 + 14; /* and the last line is no choice */
            OW_ASSERT_EQ_INT(ow_shell_handle_event(sh, game, &ev), 1);
            OW_ASSERT_EQ_INT((int)ow_shell_get_screen(sh), (int)OW_SHELL_OPTIONS);
        }
    }

    printf("  PASS GL3 Mik01 3-mode + Shell captures: sw=%.1f%% d3d=%.1f%% enh=%.1f%% menu=%.1f%%\n",
           (double)r_sw.non_black_pct, (double)r_d3d.non_black_pct,
           (double)r_enh.non_black_pct, (double)r_menu.non_black_pct);

    ow_game_destroy(game);
    if (temp_caps) {
        (void)remove(p_sw);
        (void)remove(p_d3d);
        (void)remove(p_enh);
        (void)remove(p_menu);
    }
#else
    printf("  SKIP offscreen GL3 Mik01 render (renderer disabled)\n");
#endif
}

/* ---------------------------------------------------------------------------
 * Test 6: Security, Bounds, Orientation, Navigation & UBSan Regressions
 * --------------------------------------------------------------------------- */

static void test_verifier_regressions(void)
{
    /* 1a. Malformed DPC op=2 LOD with cnt=0xFFFFFFFF must not hang! */
    {
        uint8_t bad_lod[64];
        ow_dpc_skeleton sk;
        memset(bad_lod, 0, sizeof(bad_lod));
        memcpy(bad_lod, "DCPM", 4u);
        bad_lod[4] = 0x43u;                      /* ver = 0x43 */
        /* base = 0x1000, root_shift = 5, roots_ptr = 0x1018 */
        bad_lod[0x0C] = 0x00u; bad_lod[0x0D] = 0x10u;
        bad_lod[0x10] = 5u;
        bad_lod[0x14] = 0x18u; bad_lod[0x15] = 0x10u;
        /* roots table at 0x18: count=1, root[0] = 0x1020 */
        bad_lod[0x18] = 1u;
        bad_lod[0x1C] = 0x20u; bad_lod[0x1D] = 0x10u;
        /* node at 0x20: op=2 (LOD), cnt at +0x10 = 0xFFFFFFFF */
        bad_lod[0x20] = 2u;
        bad_lod[0x30] = 0xFFu; bad_lod[0x31] = 0xFFu;
        bad_lod[0x32] = 0xFFu; bad_lod[0x33] = 0xFFu;

        OW_ASSERT_EQ_INT(ow_skeleton_parse_dpc(bad_lod, sizeof(bad_lod), NULL, &sk), 0);
        ow_skeleton_free(&sk);
    }

    /* 1b. Malformed DPC with 32-bit size_t-wrapping root_cnt=0x40000001 must reject cleanly */
    {
        uint8_t bad_roots[64];
        ow_dpc_skeleton sk;
        memset(bad_roots, 0, sizeof(bad_roots));
        memcpy(bad_roots, "DCPM", 4u);
        bad_roots[4] = 0x43u;
        bad_roots[0x0C] = 0x00u; bad_roots[0x0D] = 0x10u;
        bad_roots[0x14] = 0x18u; bad_roots[0x15] = 0x10u;
        bad_roots[0x18] = 0x01u; bad_roots[0x19] = 0x00u;
        bad_roots[0x1A] = 0x00u; bad_roots[0x1B] = 0x40u;

        OW_ASSERT(ow_skeleton_parse_dpc(bad_roots, sizeof(bad_roots), NULL, &sk) != 0);
    }

    /* 6a. Extreme time_s (1e20f, NAN) in ow_skeleton_eval_mc must not trigger float-cast-overflow */
    {
        rs_bbuf dpc, mc;
        ow_dpc_skeleton sk;
        ow_mc_motion clip;
        float mats[OW_SKEL_MAX_BONES][16];
        build_synthetic_rigged_dpc(&dpc);
        build_synthetic_mc(&mc);
        OW_ASSERT_EQ_INT(ow_skeleton_parse_dpc(dpc.data, dpc.len, NULL, &sk), 0);
        OW_ASSERT_EQ_INT(ow_mc_parse(mc.data, mc.len, &clip), 0);
        ow_skeleton_eval_mc(&sk, &clip, 1e20f, 1, mats);
        OW_ASSERT(isfinite(mats[1][12]) && isfinite(mats[1][13]) && isfinite(mats[1][14]));
        ow_skeleton_eval_mc(&sk, &clip, 1e20f, 0, mats);
        OW_ASSERT(isfinite(mats[1][12]));
        ow_skeleton_eval_mc(&sk, &clip, rs_make_qnan_f(), 1, mats);
        OW_ASSERT(isfinite(mats[1][12]));
        ow_mc_free(&clip);
        ow_skeleton_free(&sk);
        rbb_free(&dpc);
        rbb_free(&mc);
    }

    /* 4. The track of the disc for the browser, partial WebAudio drain, & NaN yaw safety */
    {
        ow_audio_bridge *ab = NULL;
        ow_sim sim;
        char jbuf[256];
        const char *p;
        int i, drained_total = 0;

        OW_ASSERT_EQ_INT(ow_audio_bridge_init(&ab), 0);

        memset(&sim, 0, sizeof(sim));
        sim.loaded = 1;
        /* A mission's number picks a row of the program's table, and in a network
         * game it is the track itself. */
        {
            static const struct { int16_t number, missions, track; } tracks[] = {
                {0, 1, 3}, {1, 1, 4}, {6, 1, 9}, {10, 1, 14}, {13, 1, 18}, {21, 1, 26}, {25, 1, 30}, {28, 1, 28},
                {0, 0, 2}, {2, 0, 2}, {17, 0, 17}, {31, 0, 31}, {32, 0, 2}, {-1, 1, 2}
            };
            for (i = 0; i < (int)(sizeof tracks / sizeof tracks[0]); i++) {
                sim.mission.atmo_raw.cd_track = tracks[i].number;
                sim.mission.atmo_raw.sound_use_special_id = tracks[i].missions;
                ow_music_begin(&sim);
                OW_ASSERT_EQ_INT(ow_audio_bridge_on_mission_load(ab, &sim, NULL), 0);
                OW_ASSERT(ow_audio_bridge_drain_web_events_json(ab, NULL, jbuf, sizeof(jbuf)) > 0);
                p = strstr(jbuf, "\"track\":");
                OW_ASSERT(p != NULL);
                OW_ASSERT_EQ_INT(atoi(p + 8), tracks[i].track);
                OW_ASSERT_EQ_INT(ow_audio_bridge_drain_web_events_json(ab, NULL, jbuf, sizeof(jbuf)), 2); /* once */
            }
        }

        /* Partial drain into 128-byte buffer must NOT silently drop remaining events */
        sim.player.yaw_deg = 0.0f;
        for (i = 0; i < 8; i++) {
            const int32_t at[3] = {100 * (i + 1), 0, 0};
            ow_sound(&sim, 0x34 + i, OW_SOUND_NOBODY, 90, at);
        }
        (void)ow_audio_bridge_sync(ab, &sim, NULL, 16u);
        for (i = 0; i < 12; i++) {
            char small_buf[128];
            int n = ow_audio_bridge_drain_web_events_json(ab, NULL, small_buf, sizeof(small_buf));
            OW_ASSERT(n >= 2);
            if (strstr(small_buf, "\"kind\":\"weapon\"") != NULL) {
                drained_total++;
            } else {
                break;
            }
        }
        OW_ASSERT_EQ_INT(drained_total, 8);

        /* NaN listener yaw must never emit invalid -nan/nan JSON */
        sim.player.yaw_deg = rs_make_qnan_f();
        {
            const int32_t at[3] = {500, 0, 0};
            ow_sound(&sim, 0x4F, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, at);
        }
        (void)ow_audio_bridge_sync(ab, &sim, NULL, 16u);
        OW_ASSERT(ow_audio_bridge_drain_web_events_json(ab, NULL, jbuf, sizeof(jbuf)) > 2);
        OW_ASSERT(strstr(jbuf, "nan") == NULL && strstr(jbuf, "NaN") == NULL && strstr(jbuf, "inf") == NULL);

        ow_audio_bridge_shutdown(ab);
    }

    /* 3 & 5. Non-NUL 416B .CMP escaping + Briefing DOWN focus + MAIN_MENU RIGHT no-quit */
    {
        const char *base_tmp = getenv("OW_TEST_TEMP_DIR");
        char tmp_dir[512];
        char cmp_path[640];
        uint8_t bad_cmp[416];
        FILE *f;
        ow_game_config cfg;
        ow_game *game = NULL;
        ow_shell *sh = NULL;
        char jbuf[1024];

        if (base_tmp == NULL || base_tmp[0] == '\0') base_tmp = getenv("TEMP");
        if (base_tmp == NULL || base_tmp[0] == '\0') base_tmp = getenv("TMP");
        if (base_tmp == NULL || base_tmp[0] == '\0') base_tmp = "/tmp";
        (void)ow_rs_mkdir(base_tmp);
        snprintf(tmp_dir, sizeof(tmp_dir), "%s/ow_s2_reg_cmp_%d", base_tmp, (int)4242);
        (void)ow_rs_mkdir(tmp_dir);
        snprintf(cmp_path, sizeof(cmp_path), "%s/outwars.cmp", tmp_dir);

        memset(bad_cmp, 'A', sizeof(bad_cmp));
        memcpy(bad_cmp, "Mik\"01\\bad\n", 11u);
        f = fopen(cmp_path, "wb");
        OW_ASSERT(f != NULL);
        OW_ASSERT_EQ_INT((int)fwrite(bad_cmp, 1u, sizeof(bad_cmp), f), 416);
        fclose(f);

        ow_game_config_defaults(&cfg);
        cfg.game_dir      = tmp_dir;
        cfg.headless      = 0;
        cfg.offscreen     = 1;
        cfg.enable_audio  = 0;
        cfg.enable_input  = 0;
        cfg.renderer_name = "none";
        OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
        sh = ow_game_shell(game);
        OW_ASSERT(sh != NULL);

        /* Go to MAIN_MENU -> CAMPAIGN to trigger .CMP refresh */
        ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
        send_shell_key(sh, game, OW_DIK_RETURN);
        OW_ASSERT_EQ_INT((int)ow_shell_get_screen(sh), (int)OW_SHELL_CAMPAIGN);

        /* Verify serialized JSON escapes quotes/backslashes/newlines and does not overread 416B */
        {
            int jlen = ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf));
            const char *mpos;
            OW_ASSERT(jlen > 20 && jlen < 512);
            mpos = strstr(jbuf, "\"campaign_mission\":\"");
            OW_ASSERT(mpos != NULL);
            OW_ASSERT(strstr(mpos, "Mik\\\"01\\\\bad") != NULL);
            OW_ASSERT(strchr(jbuf, '\n') == NULL);
        }

        /* Briefing keyboard DOWN must advance selected_item (0 -> 1 -> 2), never trapped on 0 */
        ow_shell_set_screen(sh, OW_SHELL_BRIEFING);
        send_shell_key(sh, game, OW_DIK_DOWN);
        OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 0);
        OW_ASSERT(strstr(jbuf, "\"selected_item\":1") != NULL);
        send_shell_key(sh, game, OW_DIK_DOWN);
        OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 0);
        OW_ASSERT(strstr(jbuf, "\"selected_item\":2") != NULL);

        /* MAIN_MENU item 5 (EXIT TO DESKTOP) + RIGHT/LEFT must NOT quit! */
        ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
        send_shell_key(sh, game, OW_DIK_UP); /* wraps 0 -> 5 (EXIT TO DESKTOP) */
        OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 0);
        OW_ASSERT(strstr(jbuf, "\"selected_item\":5") != NULL);
        send_shell_key(sh, game, OW_DIK_RIGHT);
        send_shell_key(sh, game, OW_DIK_LEFT);
        OW_ASSERT_EQ_INT(ow_game_should_quit(game), 0);

        ow_game_destroy(game);
        (void)remove(cmp_path);
        (void)ow_rs_rmdir(tmp_dir);
    }

    /* 5b & 6b. Narrow/huge FB + NaN/1e20 yaw + dry slot-0 HUD/Shell render safety */
#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    {
        ow_game_config cfg;
        ow_game *game = NULL;
        ow_shell *sh = NULL;
        ow_hud *hud = NULL;
        ow_sim *sim = NULL;
        ow_renderer_config rcfg;
        ow_renderer *ren = NULL;

        ow_game_config_defaults(&cfg);
        cfg.game_dir      = NULL;
        cfg.headless      = 0;
        cfg.offscreen     = 1;
        cfg.enable_audio  = 0;
        cfg.enable_input  = 0;
        cfg.renderer_name = "none";
        OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
        sh  = ow_game_shell(game);
        sim = ow_game_sim(game);
        OW_ASSERT(sh != NULL && sim != NULL);

        memset(&rcfg, 0, sizeof(rcfg));
        ow_visual_preset_classic_d3d(&rcfg.visual);
        rcfg.offscreen = 1;
        rcfg.window_w  = 640;
        rcfg.window_h  = 480;
        OW_ASSERT_EQ_INT(ow_renderer_create_gl3(&rcfg, &ren), 0);
        OW_ASSERT_EQ_INT(ow_hud_init(&hud, NULL), 0);

        /* Narrow FB (48x48) on BRIEFING with scroll > 0 must not hang; huge FB must return 0 */
        ow_shell_set_screen(sh, OW_SHELL_BRIEFING);
        send_shell_key(sh, game, OW_DIK_RIGHT);
        send_shell_key(sh, game, OW_DIK_RIGHT);
        OW_ASSERT_EQ_INT(ow_shell_render(sh, game, ren, 48, 48), 1);
        OW_ASSERT_EQ_INT(ow_shell_render(sh, game, ren, 100000, 100000), 0);

        /* HUD with extreme yaw (1e20f, NAN), dry slot-0 + empty slot-4, narrow & huge FB */
        sim->player.yaw_deg = 1e20f;
        sim->player.combat.weapon_ids[0]  = 0;
        sim->player.combat.weapon_ammo[0] = 0;
        sim->player.combat.weapon_ids[1]  = 1;
        sim->player.combat.weapon_ammo[1] = 12;
        sim->player.combat.weapon_ids[4]  = -1;
        sim->player.combat.weapon_ids[5]  = -1;
        OW_ASSERT_EQ_INT(ow_hud_render(hud, sim, sh, ren, 48, 48), 1);
        sim->player.yaw_deg = rs_make_qnan_f();
        OW_ASSERT_EQ_INT(ow_hud_render(hud, sim, sh, ren, 640, 480), 1);
        OW_ASSERT_EQ_INT(ow_hud_render(hud, sim, sh, ren, 100000, 100000), 0);

        ow_hud_shutdown(hud);
        ow_renderer_destroy(ren);
        ow_game_destroy(game);
    }
#endif

    printf("  PASS verifier regressions (DPC LOD DoS, 32-bit wrap, CMP NUL/JSON, music/drain/NaN, briefing/quit, HUD/MC float-cast)\n");
}

int main(void)
{
    OW_RUN_TEST(test_synthetic_skeleton_and_mc);
    OW_RUN_TEST(test_a_hull_and_its_turret);
    OW_RUN_TEST(test_a_face_has_its_colour);
    OW_RUN_TEST(test_a_face_looks_one_way);
    OW_RUN_TEST(test_real_gog_scout_skeleton);
    OW_RUN_TEST(test_the_keys_that_a_menu_takes);
    OW_RUN_TEST(test_shell_all_11_screens);
    OW_RUN_TEST(test_single_mission_armory);
    OW_RUN_TEST(test_audio_bridge_and_web_json);
    OW_RUN_TEST(test_offscreen_gl3_mik01_all_modes);
    OW_RUN_TEST(test_verifier_regressions);
    OW_TEST_FINISH("phase4_render_shell");
}

#if !defined(_WIN32)
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif

/* OpenOutwars Stage 2 Track 2/5: Comprehensive AI, Raycaster, Volumes,
 * Destructibles, Campaign (.CMP / Briefings / Saves) & 40-Mission Verification Suite.
 *
 * Synthetic tests run everywhere with zero game files (CI safe).
 * When OW_TEST_GAME_DIR is set (strictly read-only!), loads, steps (>= 60 frames),
 * and deterministically verifies ALL 26 Campaign SP + 1 Instant Action (ia01) +
 * 11 MP (netmisn/) + 2 Community Fan missions (abyss.mis, anub1-sml.mis) = 40/40!
 */

#include "standalone/ow_ai.h"
#include "standalone/ow_campaign.h"
#include "standalone/ow_collide.h"
#include "standalone/ow_formats.h"
#include "standalone/ow_game.h"
#include "standalone/ow_proj_core.h"
#include "standalone/ow_sim.h"
#include "standalone/ow_units_core.h"
#include "vfs/ow_vfs.h"

#include "../phase3/ow_test.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#define ow_ai_mkdir(p) _mkdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define ow_ai_mkdir(p) mkdir((p), 0755)
#endif

/* ---------------------------------------------------------------------------
 * Little-Endian & Fixture Builders
 * --------------------------------------------------------------------------- */

static void wr_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
}

static void wr_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
    p[2] = (uint8_t)((v >> 16u) & 0xFFu);
    p[3] = (uint8_t)((v >> 24u) & 0xFFu);
}

static void wr_le32s(uint8_t *p, int32_t v)
{
    wr_le32(p, (uint32_t)v);
}

/* Write a 6-plane axis-aligned opcode-8 convex brush [x0,x1] x [y0,y1] x [z0,z1] */
static void write_op8_aabb(uint8_t *buf, size_t off, int8_t col_type,
                           int32_t x0, int32_t x1, int32_t y0, int32_t y1, int32_t z0, int32_t z1)
{
    uint8_t *n = buf + off;
    memset(n, 0, 0x70u);
    n[0] = 8u;
    n[4] = 6u; /* 6 planes */
    n[5] = (uint8_t)col_type;
    /* m0 rows: +X (x - x0 > 0), -X (-x + x1 > 0), +Y (y - y0 > 0) */
    wr_le32s(n + 0x10u,  4096); wr_le32s(n + 0x34u, -x0);
    wr_le32s(n + 0x1Cu, -4096); wr_le32s(n + 0x38u,  x1);
    wr_le32s(n + 0x2Cu,  4096); wr_le32s(n + 0x3Cu, -y0);
    /* m1 rows: -Y (-y + y1 > 0), +Z (z - z0 > 0), -Z (-z + z1 > 0 => floor top face!) */
    wr_le32s(n + 0x44u, -4096); wr_le32s(n + 0x64u,  y1);
    wr_le32s(n + 0x54u,  4096); wr_le32s(n + 0x68u, -z0);
    wr_le32s(n + 0x60u, -4096); wr_le32s(n + 0x6Cu,  z1);
}

/* A level that is one solid slab with its top at z = 0, for squads whose
 * members run the original's rules: without a level they fall. */
#define FLAT_LEVEL_BYTES 0x100u
static void make_flat_level(uint8_t raw[FLAT_LEVEL_BYTES], ow_dpc_scene *scene)
{
    static const uint32_t base = 0x80010000u;
    memset(raw, 0, FLAT_LEVEL_BYTES);
    memcpy(raw, "DCPM", 4u);
    wr_le32(raw + 0x04u, 0x43u);
    wr_le32(raw + 0x0Cu, base);
    wr_le32(raw + 0x10u, 5u);
    wr_le32(raw + 0x14u, base + 0x20u);
    wr_le32(raw + 0x20u, 1u);
    wr_le32(raw + 0x24u, base + 0x40u);
    raw[0x40u] = 1u; /* the terrain's root, special id 1 */
    wr_le16(raw + 0x42u, 1u);
    wr_le32(raw + 0x50u, 0x10000u);
    raw[0x54u] = 1u;
    wr_le32(raw + 0x58u, base + 0x80u);
    write_op8_aabb(raw, 0x80u, -1, -30000, 30000, -30000, 30000, -1000, 0);
    OW_ASSERT_EQ_INT(ow_dpc_parse(raw, FLAT_LEVEL_BYTES, NULL, scene), 0);
}

static void init_empty_mission(ow_mis_mission *m)
{
    int i;
    memset(m, 0, sizeof(*m));
    snprintf(m->version, sizeof(m->version), "Mission Builder v1.9");
    snprintf(m->title, sizeof(m->title), "AI Synth Arena");
    m->is_v19     = 1;
    m->suit       = 1;
    m->map_size[0] = 4000;
    m->map_size[1] = 4000;
    for (i = 0; i < 6; i++) {
        m->bounds[i].value = ((i % 2) == 0) ? 32000 : -32000;
        m->bounds[i].type  = 0u;
    }
    /* Unit 0: player at origin (0, 0, 100) */
    m->unit_count = 1u;
    snprintf(m->units[0].name, sizeof(m->units[0].name), "Player0");
    m->units[0].squad_size   = 1u;
    m->units[0].formation    = 0u;
    m->units[0].type_id      = 0x0064;
    m->units[0].side         = 0;
    m->units[0].world_pos[0] = 0;
    m->units[0].world_pos[1] = 0;
    m->units[0].world_pos[2] = 100;
    m->units[0].flags        = 0x21u; /* active + player */
}

static uint32_t add_unit(ow_mis_mission *m, const char *name, int16_t type_id,
                         int32_t side, uint8_t sq_size, uint8_t formation,
                         int32_t wx, int32_t wy, int32_t wz)
{
    uint32_t idx = m->unit_count++;
    ow_mis_unit *u = &m->units[idx];
    memset(u, 0, sizeof(*u));
    snprintf(u->name, sizeof(u->name), "%s", name);
    u->squad_size   = sq_size;
    u->formation    = formation;
    u->type_id      = type_id;
    u->side         = side;
    u->world_pos[0] = wx;
    u->world_pos[1] = wy;
    u->world_pos[2] = wz;
    u->flags        = 0x01u; /* active */
    return idx;
}

static uint32_t add_nav(ow_mis_mission *m, const char *lbl, int32_t wx, int32_t wy, int32_t wz)
{
    uint32_t idx = m->nav_count++;
    ow_mis_nav_point *np = &m->nav_points[idx];
    memset(np, 0, sizeof(*np));
    snprintf(np->label, sizeof(np->label), "%s", lbl);
    np->world_pos[0]      = wx;
    np->world_pos[1]      = wy;
    np->world_pos[2]      = wz;
    np->acceptance_radius = 12;
    return idx;
}

static void add_order(ow_mis_unit *u, uint8_t cmd, uint8_t target, int32_t p0, int32_t p1, int32_t p2)
{
    ow_mis_unit_order *o = &u->orders[u->order_count++];
    memset(o, 0, sizeof(*o));
    o->trigger_index = -1;
    o->command       = cmd;
    o->target        = target;
    o->params[0]     = p0;
    o->params[1]     = p1;
    o->params[2]     = p2;
}

/* Build a synthetic 6-plane axis-aligned box volume [x0,x1] x [y0,y1] x [z0,z1] */
static void make_box_volume(ow_dpc_volume *vol, uint16_t special_id, uint16_t instance,
                            int32_t x0, int32_t x1, int32_t y0, int32_t y1, int32_t z0, int32_t z1)
{
    memset(vol, 0, sizeof(*vol));
    vol->special_id  = special_id;
    vol->instance    = instance;
    vol->plane_count = 6u;
    vol->origin[0]   = (x0 + x1) / 2;
    vol->origin[1]   = (y0 + y1) / 2;
    vol->origin[2]   = (z0 + z1) / 2;

    /* ow_dpc_volume_contains checks (n . (pos - origin) >> 12) + d > 0 */
    {
        int32_t hx = (x1 - x0) / 2;
        int32_t hy = (y1 - y0) / 2;
        int32_t hz = (z1 - z0) / 2;
        vol->planes[0][0] =  4096; vol->planes[0][3] = hx; /* rx > -hx */
        vol->planes[1][0] = -4096; vol->planes[1][3] = hx; /* rx <  hx */
        vol->planes[2][1] =  4096; vol->planes[2][3] = hy; /* ry > -hy */
        vol->planes[3][1] = -4096; vol->planes[3][3] = hy; /* ry <  hy */
        vol->planes[4][2] =  4096; vol->planes[4][3] = hz; /* rz > -hz */
        vol->planes[5][2] = -4096; vol->planes[5][3] = hz; /* rz <  hz */
    }
}

/* Build a synthetic DPC untextured mesh wall at x = wall_x, y in [y0, y1], z in [z0, z1] */
static void add_dpc_wall(ow_dpc_scene *dpc, float wall_x, float y0, float y1, float z0, float z1)
{
    ow_dpc_batch *b = &dpc->untextured;
    ow_gpu_vertex *nv;
    uint32_t *ni;
    uint32_t base_v = b->vcount;
    uint32_t base_i = b->icount;
    uint32_t k;

    nv = (ow_gpu_vertex *)realloc(b->verts, (size_t)(base_v + 4u) * sizeof(ow_gpu_vertex));
    ni = (uint32_t *)realloc(b->indices, (size_t)(base_i + 6u) * sizeof(uint32_t));
    OW_ASSERT(nv != NULL && ni != NULL);
    b->verts = nv;
    b->indices = ni;
    memset(b->verts + base_v, 0, 4u * sizeof(ow_gpu_vertex));

    b->verts[base_v + 0u].x = wall_x; b->verts[base_v + 0u].y = y0; b->verts[base_v + 0u].z = z0;
    b->verts[base_v + 1u].x = wall_x; b->verts[base_v + 1u].y = y1; b->verts[base_v + 1u].z = z0;
    b->verts[base_v + 2u].x = wall_x; b->verts[base_v + 2u].y = y1; b->verts[base_v + 2u].z = z1;
    b->verts[base_v + 3u].x = wall_x; b->verts[base_v + 3u].y = y0; b->verts[base_v + 3u].z = z1;

    b->indices[base_i + 0u] = base_v + 0u;
    b->indices[base_i + 1u] = base_v + 1u;
    b->indices[base_i + 2u] = base_v + 2u;
    b->indices[base_i + 3u] = base_v + 0u;
    b->indices[base_i + 4u] = base_v + 2u;
    b->indices[base_i + 5u] = base_v + 3u;

    b->vcount = base_v + 4u;
    b->vcap   = b->vcount;
    b->icount = base_i + 6u;
    b->icap   = b->icount;
    dpc->total_tris += 2u;

    for (k = 0u; k < 4u; k++) {
        float vx = b->verts[base_v + k].x;
        float vy = b->verts[base_v + k].y;
        float vz = b->verts[base_v + k].z;
        if (!dpc->has_bounds) {
            dpc->bounds_min[0] = dpc->bounds_max[0] = vx;
            dpc->bounds_min[1] = dpc->bounds_max[1] = vy;
            dpc->bounds_min[2] = dpc->bounds_max[2] = vz;
            dpc->has_bounds = 1;
        } else {
            if (vx < dpc->bounds_min[0]) dpc->bounds_min[0] = vx;
            if (vx > dpc->bounds_max[0]) dpc->bounds_max[0] = vx;
            if (vy < dpc->bounds_min[1]) dpc->bounds_min[1] = vy;
            if (vy > dpc->bounds_max[1]) dpc->bounds_max[1] = vy;
            if (vz < dpc->bounds_min[2]) dpc->bounds_min[2] = vz;
            if (vz > dpc->bounds_max[2]) dpc->bounds_max[2] = vz;
        }
    }
}

/* ---------------------------------------------------------------------------
 * Test 1: World & Simulation Raycaster (Heightfields, Ramps, Meshes, Sim, LOS)
 * --------------------------------------------------------------------------- */

static void test_raycast_world_and_sim(void)
{
    ow_dpc_scene *dpc = (ow_dpc_scene *)calloc(1u, sizeof(ow_dpc_scene));
    ow_ramps_world *ramps = (ow_ramps_world *)calloc(1u, sizeof(ow_ramps_world));
    ow_mis_mission *mis = (ow_mis_mission *)calloc(1u, sizeof(ow_mis_mission));
    ow_sim *sim = (ow_sim *)calloc(1u, sizeof(ow_sim));
    ow_ray_hit h;

    OW_ASSERT(dpc != NULL && ramps != NULL && mis != NULL && sim != NULL);

    /* 1a. Degenerate / invalid ray inputs safely miss */
    h = ow_raycast_world(NULL, NULL, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1000.0f);
    OW_ASSERT_EQ_INT(h.hit, 0);
    OW_ASSERT_EQ_INT(h.entity_index, -1);

    h = ow_raycast_world(dpc, ramps, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, -5.0f);
    OW_ASSERT_EQ_INT(h.hit, 0);

    {
        uint32_t qnan_bits = 0x7FC00000u;
        float qnan_f = 0.0f;
        memcpy(&qnan_f, &qnan_bits, sizeof(qnan_f));
        h = ow_raycast_world(dpc, ramps, 0.0f, 0.0f, 0.0f, qnan_f, 0.0f, 0.0f, 100.0f);
        OW_ASSERT_EQ_INT(h.hit, 0);
    }

    /* 1b. Shift-3 heightfield under root_shift=5 (shift_delta = -2 -> local = world / 4)
     * Cell covers local [0..256] x [0..256] -> world [0..1024] x [0..1024].
     * Flat plane Z_local = 50 -> (0, 0, 4096), D = -50 -> Z_world = 200! */
    {
        ow_dpc_heightfield *hf = &dpc->heightfields[0];
        uint8_t *cell = (uint8_t *)calloc(1u, 20u);
        OW_ASSERT(cell != NULL);

        dpc->root_shift        = 5u;
        dpc->heightfield_count = 1u;
        hf->special_id         = 123u;
        hf->node_shift         = 3;
        hf->root_shift         = 5;
        hf->origin[0]          = 0;
        hf->origin[1]          = 0;
        hf->origin[2]          = 0;
        hf->extent[0]          = 256;
        hf->extent[1]          = 256;
        hf->cell_shift_x       = 5u; /* total_x = 5 + 3 = 8 -> cell_w = 256 */
        hf->cell_shift_y       = 5u;
        hf->sub_shift_x        = 3u;
        hf->sub_shift_y        = 3u;
        hf->flags              = 0u;
        hf->cols               = 1u;
        hf->rows               = 1u;
        hf->stride             = 20u;
        hf->cells              = cell;
        hf->cells_bytes        = 20u;

        /* Tri 0 & Tri 1: normal (0, 0, 4096), D = -50 */
        wr_le16(cell + 4u, 4096u);
        cell[6] = 1u;
        wr_le16(cell + 0x10u, (uint16_t)(int16_t)-50);

        wr_le16(cell + 0x0Cu, 4096u);
        cell[0x0Eu] = 1u;
        wr_le16(cell + 0x12u, (uint16_t)(int16_t)-50);

        /* Ray straight down from (512, 512, 1000) hits Z = 200 at dist = 800 */
        h = ow_raycast_world(dpc, NULL, 512.0f, 512.0f, 1000.0f, 0.0f, 0.0f, -1.0f, 2000.0f);
        OW_ASSERT_EQ_INT(h.hit, 1);
        OW_ASSERT_EQ_U32(h.kind, OW_RAY_HIT_HEIGHTFIELD);
        OW_ASSERT_EQ_U32(h.special_id, 123u);
        OW_ASSERT(fabsf(h.dist - 800.0f) < 1.0f);
        OW_ASSERT(fabsf(h.pos[2] - 200.0f) < 1.0f);
        OW_ASSERT(fabsf(h.normal[2] - 1.0f) < 0.01f);

        /* Ray outside heightfield XY misses */
        h = ow_raycast_world(dpc, NULL, 2000.0f, 2000.0f, 1000.0f, 0.0f, 0.0f, -1.0f, 2000.0f);
        OW_ASSERT_EQ_INT(h.hit, 0);

        /* Regression #3: malformed heightfield (stride < 20 or extreme shift_delta) safely misses */
        {
            ow_dpc_scene bad_dpc;
            uint8_t tiny[8];
            memset(&bad_dpc, 0, sizeof(bad_dpc));
            memset(tiny, 0, sizeof(tiny));
            bad_dpc.root_shift = 5u;
            bad_dpc.heightfield_count = 1u;
            bad_dpc.heightfields[0].node_shift  = 3;
            bad_dpc.heightfields[0].root_shift  = 5;
            bad_dpc.heightfields[0].extent[0]   = 256;
            bad_dpc.heightfields[0].extent[1]   = 256;
            bad_dpc.heightfields[0].cols        = 1u;
            bad_dpc.heightfields[0].rows        = 1u;
            bad_dpc.heightfields[0].stride      = 8u; /* < 20 */
            bad_dpc.heightfields[0].cells       = tiny;
            bad_dpc.heightfields[0].cells_bytes = sizeof(tiny);
            h = ow_raycast_world(&bad_dpc, NULL, 100.0f, 100.0f, 500.0f, 0.0f, 0.0f, -1.0f, 1000.0f);
            OW_ASSERT_EQ_INT(h.hit, 0);

            bad_dpc.heightfields[0].stride = 20u;
            bad_dpc.heightfields[0].node_shift = 100; /* invalid shift_delta */
            h = ow_raycast_world(&bad_dpc, NULL, 100.0f, 100.0f, 500.0f, 0.0f, 0.0f, -1.0f, 1000.0f);
            OW_ASSERT_EQ_INT(h.hit, 0);
        }
    }

    /* Regression #5: .GPC flat group floor hit when ramp_count == 0, special_id must be 0 */
    {
        ow_ramps_world grp_only;
        uint8_t *cg;
        memset(&grp_only, 0, sizeof(grp_only));
        grp_only.loaded      = 1;
        grp_only.group_count = 1u;
        grp_only.ramp_count  = 0u;
        cg = grp_only.groups;
        wr_le32(cg + 0x00u, 100u);  /* gx */
        wr_le32(cg + 0x04u, 100u);  /* gy */
        wr_le32(cg + 0x08u, 300u);  /* gz */
        wr_le32(cg + 0x0Cu, 1000u); /* sx */
        wr_le32(cg + 0x10u, 1000u); /* sy */
        wr_le16(cg + 0x18u, 42u);   /* r_first (NOT a DPC special_id!) */
        cg[0x1Du] = 1u;             /* solid floor */
        h = ow_raycast_world(NULL, &grp_only, 500.0f, 500.0f, 800.0f, 0.0f, 0.0f, -1.0f, 1000.0f);
        OW_ASSERT_EQ_INT(h.hit, 1);
        OW_ASSERT_EQ_U32(h.kind, OW_RAY_HIT_RAMP);
        OW_ASSERT(fabsf(h.pos[2] - 300.0f) < 1.0f);
        OW_ASSERT_EQ_U32(h.special_id, 0u);
    }

    /* 1c. Ramp quad raycast: [2000..3000] x [0..1000], sloped Z from 0 at x=2000 to 500 at x=3000 */
    {
        uint8_t *rmp = ramps->ramps;
        ramps->loaded     = 1;
        ramps->ramp_count = 1u;
        rmp[0] = 0u; /* quad */
        rmp[1] = 1u; /* bilinear */
        wr_le16(rmp + 2u, 1000u);  /* span0 */
        wr_le16(rmp + 4u, 1000u);  /* span1 */
        wr_le16(rmp + 6u, 0u);     /* dir0 = sin = 0 */
        wr_le16(rmp + 8u, 4096u);  /* dir1 = cos = 1 */
        wr_le32(rmp + 0x10u, 0u);  /* h0 */
        wr_le32(rmp + 0x14u, 500u);/* h1 */
        wr_le32(rmp + 0x18u, 0u);  /* h2 */
        wr_le32(rmp + 0x1Cu, 500u);/* h3 */
        wr_le32(rmp + 0x20u, 2000u); /* rx */
        wr_le32(rmp + 0x24u, 0u);    /* ry */

        /* Midpoint (2500, 500) -> Z = 250 */
        h = ow_raycast_world(NULL, ramps, 2500.0f, 500.0f, 1000.0f, 0.0f, 0.0f, -1.0f, 2000.0f);
        OW_ASSERT_EQ_INT(h.hit, 1);
        OW_ASSERT_EQ_U32(h.kind, OW_RAY_HIT_RAMP);
        OW_ASSERT(fabsf(h.pos[2] - 250.0f) < 2.0f);
        OW_ASSERT(fabsf(h.dist - 750.0f) < 2.0f);
    }

    /* 1d. DPC static mesh wall at X = 500 blocks horizontal ray & ow_ai_has_los */
    add_dpc_wall(dpc, 500.0f, -400.0f, 400.0f, 0.0f, 600.0f);
    h = ow_raycast_world(dpc, NULL, 0.0f, 0.0f, 300.0f, 1.0f, 0.0f, 0.0f, 1000.0f);
    OW_ASSERT_EQ_INT(h.hit, 1);
    OW_ASSERT_EQ_U32(h.kind, OW_RAY_HIT_MESH);
    OW_ASSERT(fabsf(h.dist - 500.0f) < 1.0f);
    OW_ASSERT(fabsf(h.normal[0] + 1.0f) < 0.01f);

    /* Regression #4: huge finite direction (1e30f, 0, 0) normalizes cleanly without +Inf overflow */
    h = ow_raycast_world(dpc, NULL, 0.0f, 0.0f, 300.0f, 1e30f, 0.0f, 0.0f, 1000.0f);
    OW_ASSERT_EQ_INT(h.hit, 1);
    OW_ASSERT_EQ_U32(h.kind, OW_RAY_HIT_MESH);
    OW_ASSERT(fabsf(h.dist - 500.0f) < 1.0f);

    /* 1e. ow_raycast_sim & ow_ai_has_los against live unit, player, destructible, and wall */
    init_empty_mission(mis);
    add_unit(mis, "EnemyWall", 0x03FC, 1, 1u, 0u, 1000, 0, 200); /* behind wall at x=500 */
    add_unit(mis, "EnemyOpen", 0x03FC, 1, 1u, 0u, 0, 1000, 200); /* clear LOS north */
    mis->object_count = 1u;
    mis->objects[0].type_id      = 0x0FA3; /* a mission object of a structure id at (0, -800, 200) */
    mis->objects[0].world_pos[0] = 0;
    mis->objects[0].world_pos[1] = -800;
    mis->objects[0].world_pos[2] = 200;

    ow_sim_init(sim);
    OW_ASSERT_EQ_INT(ow_sim_load(sim, "rc_test", mis, dpc, ramps, 1u), 0);

    {
        int32_t p_from[3]   = { 0, 0, 300 };
        int32_t p_behind[3] = { 1000, 0, 300 };
        int32_t p_open[3]   = { 0, 1000, 300 };
        OW_ASSERT_EQ_INT(ow_ai_has_los(sim, p_from, p_behind), 0); /* occluded by x=500 wall */
        OW_ASSERT_EQ_INT(ow_ai_has_los(sim, p_from, p_open), 1);   /* clear north */
    }
    /* Regression #4: extreme int32 coords in ow_ai_has_los do not signed-overflow */
    {
        int32_t ext_a[3] = { -1500000000, 0, 300 };
        int32_t ext_b[3] = {  1500000000, 0, 300 };
        (void)ow_ai_has_los(sim, ext_a, ext_b);
    }

    /* Ray north hits unit 2; ignoring unit 2 misses */
    h = ow_raycast_sim(sim, 0.0f, 0.0f, 250.0f, 0.0f, 1.0f, 0.0f, 2000.0f, -1, 0);
    OW_ASSERT_EQ_INT(h.hit, 1);
    OW_ASSERT_EQ_U32(h.kind, OW_RAY_HIT_UNIT);
    OW_ASSERT_EQ_INT(h.entity_index, 2);

    h = ow_raycast_sim(sim, 0.0f, 0.0f, 250.0f, 0.0f, 1.0f, 0.0f, 2000.0f, 2, 0);
    OW_ASSERT_EQ_INT(h.hit, 0);

    /* Ray south passes the mission object: structures are level geometry,
     * registered from the .dpc walk, not ray targets of their own */
    h = ow_raycast_sim(sim, 0.0f, 0.0f, 200.0f, 0.0f, -1.0f, 0.0f, 2000.0f, -1, 0);
    OW_ASSERT_EQ_INT(h.hit, 0);

    /* Ray from north toward player hits player slot 0 */
    h = ow_raycast_sim(sim, 0.0f, 500.0f, 160.0f, 0.0f, -1.0f, 0.0f, 1000.0f, -1, -1);
    OW_ASSERT_EQ_INT(h.hit, 1);
    OW_ASSERT_EQ_U32(h.kind, OW_RAY_HIT_PLAYER);
    OW_ASSERT_EQ_INT(h.entity_index, 0);

    ow_sim_destroy(sim);
    free(dpc);
    free(ramps);
    free(mis);
    free(sim);
}

/* ---------------------------------------------------------------------------
 * Test 2: Exact 36-Unit-Class Stats Table
 * --------------------------------------------------------------------------- */

static void test_unit_stats_36_classes(void)
{
    static const struct {
        uint16_t tid;
        int32_t  hp;
        int32_t  arm;
        uint16_t cls;
    } k_expected[36] = {
        { 0x0064u,  50,  2, 0x14u }, { 0x0096u,  50,  2, 0x15u },
        { 0x00C8u,  50,  3, 0x16u }, { 0x00FAu,  50,  3, 0x17u },
        { 0x012Cu,  50,  3, 0x18u }, { 0x015Eu,  50,  3, 0x19u },
        { 0x0190u,  50,  4, 0x1Au }, { 0x01C2u,  50,  4, 0x1Bu },
        { 0x03E8u,  20,  2, 0x00u }, { 0x03FCu,   8,  0, 0x01u },
        { 0x0406u,  18,  1, 0x02u }, { 0x0410u,  50,  4, 0x0Cu },
        { 0x0424u,  22,  1, 0x05u }, { 0x042Eu,  35,  3, 0x03u },
        { 0x0438u,  30,  2, 0x07u }, { 0x0442u,  18,  1, 0x0Eu },
        { 0x044Cu,  20,  3, 0x0Au }, { 0x0456u,  15,  0, 0x0Fu },
        { 0x0474u, 240, 10, 0x21u }, { 0x047Eu,  80,  5, 0x0Du },
        { 0x0488u,  60,  4, 0x04u }, { 0x0492u, 120,  4, 0x06u },
        { 0x04A6u,   2,  0, 0x08u }, { 0x04B0u,  70,  8, 0x12u },
        { 0x04BAu,  25,  2, 0x07u }, { 0x04CEu,  18,  1, 0x09u },
        { 0x04D8u,  18,  1, 0x13u }, { 0x04E2u,  18,  1, 0x20u },
        { 0x04ECu, 160,  5, 0x1Cu }, { 0x04F6u, 180,  6, 0x22u },
        { 0x0514u,  40,  6, 0x23u }, { 0x1394u,  60,  9, 0x10u },
        { 0x13A4u,  50,  8, 0x11u }, { 0x13B0u,  25,  2, 0x1Eu },
        { 0x13BAu,  35,  3, 0x1Fu }, { 0x13C4u, 105,  8, 0x1Du }
    };
    uint32_t i;

    for (i = 0u; i < 36u; i++) {
        ow_unit_class_spec s = ow_unit_stats_get(k_expected[i].tid);
        OW_ASSERT_EQ_U32(s.type_id, k_expected[i].tid);
        OW_ASSERT_EQ_INT(s.max_hp, k_expected[i].hp);
        OW_ASSERT_EQ_INT(s.armor, k_expected[i].arm);
        OW_ASSERT_EQ_U32(s.class_code, k_expected[i].cls);
        OW_ASSERT(s.name != NULL && s.name[0] != '\0');
        OW_ASSERT(s.radar_sig > 0);
        OW_ASSERT(s.primary_weapon == -1 || (s.primary_weapon >= 0 && s.primary_weapon < 40));
    }

    /* Check key flags & weapons */
    OW_ASSERT((ow_unit_stats_get(0x044Cu).flags & OW_UCLASS_TURRET) != 0u);
    OW_ASSERT_EQ_INT(ow_unit_stats_get(0x044Cu).move_speed, 0);
    OW_ASSERT((ow_unit_stats_get(0x0424u).flags & OW_UCLASS_FLYING) != 0u);
    OW_ASSERT((ow_unit_stats_get(0x04F6u).flags & OW_UCLASS_BOSS) != 0u);
    OW_ASSERT((ow_unit_stats_get(0x0064u).flags & OW_UCLASS_MARINE) != 0u);
    OW_ASSERT_EQ_INT(ow_unit_stats_get(0x03FCu).primary_weapon, 20);
    OW_ASSERT_EQ_INT(ow_unit_stats_get(0x13C4u).primary_weapon, 32);

    /* Unknown type ID falls back cleanly */
    {
        ow_unit_class_spec unk = ow_unit_stats_get(0x9999u);
        OW_ASSERT_EQ_U32(unk.type_id, 0x9999u);
        OW_ASSERT(unk.max_hp > 0);
        OW_ASSERT(unk.move_speed > 0);
    }
}

/* ---------------------------------------------------------------------------
 * Test 3: All 8 Squad Formations (spacing 0x100 = 256)
 * --------------------------------------------------------------------------- */

static void test_formations_all_8(void)
{
    float off[3];
    uint8_t f;

    /* Leader (rank 0) is always (0, 0, 0) for all 8 formations */
    for (f = 0u; f < OW_AI_FORMATION_COUNT; f++) {
        ow_ai_formation_offset(f, 0u, 37.0f, off);
        OW_ASSERT(fabsf(off[0]) < 1e-4f && fabsf(off[1]) < 1e-4f && fabsf(off[2]) < 1e-4f);
    }

    /* Verify exact retail offsets at yaw = 0 deg (facing +Y North) */
    ow_ai_formation_offset(OW_FORM_LINE_LEFT, 2u, 0.0f, off);
    OW_ASSERT(fabsf(off[0] + 512.0f) < 0.5f && fabsf(off[1]) < 0.5f);

    ow_ai_formation_offset(OW_FORM_LINE_RIGHT, 2u, 0.0f, off);
    OW_ASSERT(fabsf(off[0] - 512.0f) < 0.5f && fabsf(off[1]) < 0.5f);

    ow_ai_formation_offset(OW_FORM_LINE_ASTERN, 3u, 0.0f, off);
    OW_ASSERT(fabsf(off[0]) < 0.5f && fabsf(off[1] + 768.0f) < 0.5f);

    ow_ai_formation_offset(OW_FORM_WEDGE_LEFT, 1u, 0.0f, off);
    OW_ASSERT(fabsf(off[0] + 256.0f) < 0.5f && fabsf(off[1] + 256.0f) < 0.5f);

    ow_ai_formation_offset(OW_FORM_WEDGE_RIGHT, 1u, 0.0f, off);
    OW_ASSERT(fabsf(off[0] - 256.0f) < 0.5f && fabsf(off[1] + 256.0f) < 0.5f);

    ow_ai_formation_offset(OW_FORM_VEE, 1u, 0.0f, off);
    OW_ASSERT(fabsf(off[0] - 256.0f) < 0.5f && fabsf(off[1] + 256.0f) < 0.5f);
    ow_ai_formation_offset(OW_FORM_VEE, 2u, 0.0f, off);
    OW_ASSERT(fabsf(off[0] + 256.0f) < 0.5f && fabsf(off[1] + 256.0f) < 0.5f);

    /* Star (tab6_527b80): rank 1 = (-2, -1) * 256 = (-512, -256) */
    ow_ai_formation_offset(OW_FORM_STAR, 1u, 0.0f, off);
    OW_ASSERT(fabsf(off[0] + 512.0f) < 0.5f && fabsf(off[1] + 256.0f) < 0.5f);

    /* Cross (tab7_527bc8): rank 3 = (+1, -1) * 256 = (+256, -256) */
    ow_ai_formation_offset(OW_FORM_CROSS, 3u, 0.0f, off);
    OW_ASSERT(fabsf(off[0] - 256.0f) < 0.5f && fabsf(off[1] + 256.0f) < 0.5f);

    /* Rotation check: yaw = +90 deg (+X East) -> LINE_ASTERN (0, -256) becomes (-256, 0) West */
    ow_ai_formation_offset(OW_FORM_LINE_ASTERN, 1u, 90.0f, off);
    OW_ASSERT(fabsf(off[0] + 256.0f) < 0.5f && fabsf(off[1]) < 0.5f);

    /* Regression #9: huge uint32 member_idx has zero UBSan signed overflow */
    ow_ai_formation_offset(OW_FORM_VEE, 0x7FFFFFFFu, 0.0f, off);
    OW_ASSERT(isfinite(off[0]) && isfinite(off[1]) && isfinite(off[2]));
    ow_ai_formation_offset(OW_FORM_CROSS, 0x80000000u, 0.0f, off);
    OW_ASSERT(isfinite(off[0]) && isfinite(off[1]) && isfinite(off[2]));
    ow_ai_formation_offset(OW_FORM_STAR, 0xFFFFFFFFu, 45.0f, off);
    OW_ASSERT(isfinite(off[0]) && isfinite(off[1]) && isfinite(off[2]));
}

/* ---------------------------------------------------------------------------
 * Test 4: LOD-9 Materialization, Target Scoring, All 13 Orders & Death Callbacks
 * --------------------------------------------------------------------------- */

static int32_t abstract_combat_rand15(void *ud)
{
    /* 0x4119C4 consumes a hit check per member and type then damage
     * only on hits, followed by one cooldown roll for the burst. */
    static const int32_t draws[] = {
        8, 1, 4,    /* hit, type 1, damage 5 */
        7,          /* miss */
        0, 2, 5,    /* hit, type 2, damage 1 */
        0x1AF,      /* cooldown 180 + 175 */
        0x1234      /* next draw after combat */
    };
    size_t i = (*(size_t *)ud)++;
    return i < sizeof(draws) / sizeof(draws[0]) ? draws[i] : 0;
}

static void test_abstract_combat_draw_order(void)
{
    const int32_t shooter[3] = {0, 0, 0};
    const int32_t near_pos[3] = {16000, 0, 0};
    const int32_t far_pos[3] = {16000, 0, 1};
    size_t count = 0;
    int32_t damage = -1, hits = -1, cooldown = -1;
    int pass;

    OW_ASSERT_EQ_INT(ow_units_core_abstract_combat(3, shooter, far_pos,
                     abstract_combat_rand15, &count, &damage, &hits, &cooldown), 0);
    OW_ASSERT_EQ_SIZE(count, 0);
    OW_ASSERT_EQ_INT(damage, 0);
    OW_ASSERT_EQ_INT(hits, 0);
    OW_ASSERT_EQ_INT(cooldown, 0);

    for (pass = 0; pass < 2; pass++) {
        count = 0;
        OW_ASSERT_EQ_INT(ow_units_core_abstract_combat(3, shooter, near_pos,
                         abstract_combat_rand15, &count, &damage, &hits,
                         pass == 0 ? &cooldown : NULL), 1);
        OW_ASSERT_EQ_INT(hits, 2);
        OW_ASSERT_EQ_INT(damage, 6);
        if (pass == 0) OW_ASSERT_EQ_INT(cooldown, 355);
        OW_ASSERT_EQ_SIZE(count, 8);
        OW_ASSERT_EQ_INT(abstract_combat_rand15(&count), 0x1234);
    }
}

static void test_lod9_target_scoring_and_13_orders(void)
{
    ow_mis_mission *mis = (ow_mis_mission *)calloc(1u, sizeof(ow_mis_mission));
    ow_sim *sim = (ow_sim *)calloc(1u, sizeof(ow_sim));
    uint32_t i, mat_cnt = 0u;
    int f;

    OW_ASSERT(mis != NULL && sim != NULL);

    /* 4a. LOD-9 cap with 14 squads at staggered distances */
    init_empty_mission(mis);
    add_nav(mis, "FarGoal", 0, 20000, 100);
    for (i = 0u; i < 14u; i++) {
        char nm[32];
        uint32_t uid;
        snprintf(nm, sizeof(nm), "Sq%02u", (unsigned)i);
        uid = add_unit(mis, nm, 0x03FC, 1, 2u, (uint8_t)(i % 8u),
                       (int32_t)(1000 + i * 2000), 0, 100);
        add_order(&mis->units[uid], OW_ORD_PATROL_EVADE, 2u, 0, 0, 0);
    }

    ow_sim_init(sim);
    OW_ASSERT_EQ_INT(ow_sim_load(sim, "lod9_test", mis, NULL, NULL, 77u), 0);
    ow_sim_step(sim, 33u);

    for (i = 1u; i < sim->unit_count; i++) {
        if (sim->units[i].lod_materialized) mat_cnt++;
    }
    OW_ASSERT_EQ_U32(mat_cnt, OW_AI_MAX_LOD_SQUADS);
    /* Closest 9 (indices 1..9) materialized, farthest 5 (10..14) unmaterialized */
    for (i = 1u; i <= 9u; i++)  OW_ASSERT_EQ_INT(sim->units[i].lod_materialized, 1);
    for (i = 10u; i <= 14u; i++) OW_ASSERT_EQ_INT(sim->units[i].lod_materialized, 0);

    /* Step 15 frames and confirm distant unmaterialized squad (14) moved via abstract move */
    {
        int32_t y_before = sim->units[14].pos[1];
        for (f = 0; f < 15; f++) ow_sim_step(sim, 33u);
        OW_ASSERT(sim->units[14].pos[1] > y_before);
    }

    /* Distant unmaterialized opposing squads within 0x3E80 engage in abstract combat */
    {
        uint32_t f_uid = add_unit(mis, "FarFriend", 0x0064, 0, 4u, 0u, 29000, 0, 100);
        add_order(&mis->units[f_uid], OW_ORD_HOLD, 5u, 0, 0, 0);
        add_order(&mis->units[14],    OW_ORD_HOLD, 5u, 0, 0, 0);
        OW_ASSERT_EQ_INT(ow_sim_load(sim, "abstract_combat_test", mis, NULL, NULL, 77u), 0);
        sim->units[14].active_order = 1; /* HOLD instead of patrol */
        {
            int32_t hp_enemy_before  = sim->units[14].hp;
            int32_t hp_friend_before = sim->units[f_uid].hp;
            /* Each member has a 1/8 chance to hit per burst. The cooldown
             * lasts 180..435 ticks, so allow several bursts on each side. */
            for (f = 0; f < 1200; f++) {
                ow_sim_step(sim, 33u);
                if (sim->units[14].hp < hp_enemy_before ||
                    sim->units[f_uid].hp < hp_friend_before) {
                    break;
                }
            }
            OW_ASSERT_EQ_INT(sim->units[14].lod_materialized, 0);
            OW_ASSERT_EQ_INT(sim->units[f_uid].lod_materialized, 0);
            OW_ASSERT(sim->units[14].hp < hp_enemy_before || sim->units[f_uid].hp < hp_friend_before);
        }
    }

    /* 4b. Target scoring: Order 3 (+200 bonus) overrides closer distractor,
     * and player cloak suppresses detection! */
    init_empty_mission(mis);
    {
        uint8_t level[FLAT_LEVEL_BYTES];
        ow_dpc_scene *flat = (ow_dpc_scene *)calloc(1u, sizeof(*flat));
        uint32_t atk  = add_unit(mis, "Attacker",   0x0406, 1, 1u, 0u, 0, 0, 100);
        uint32_t near = add_unit(mis, "NearFriend", 0x0064, 0, 1u, 0u, 1000, 0, 100);
        uint32_t pri  = add_unit(mis, "Priority",   0x0064, 0, 1u, 0u, 3200, 0, 100);
        add_order(&mis->units[atk],  OW_ORD_ATTACK, 0u, (int32_t)pri, 0, 0);
        add_order(&mis->units[near], OW_ORD_FREEZE, 5u, 0, 0, 0);
        add_order(&mis->units[pri],  OW_ORD_FREEZE, 5u, 0, 0, 0);
        /* Trigger: when Priority dies -> set flag 0 */
        mis->flag_count = 1u;
        mis->trigger_count = 1u;
        mis->triggers[0].kind = 1u;
        mis->triggers[0].params[0] = (int32_t)pri;
        mis->triggers[0].params[1] = 3; /* destroyed */
        mis->action_count = 1u;
        mis->actions[0].trigger_index = 0;
        mis->actions[0].kind = 3u; /* Flag */
        mis->actions[0].params[0] = 0;
        mis->actions[0].params[1] = 3; /* set */

        OW_ASSERT_EQ_INT(ow_sim_load(sim, "score_test", mis, NULL, NULL, 99u), 0);
        sim->player.cloak_ms = 60000; /* hide player so Attacker chooses between near & pri */
        for (f = 0; f < 30; f++) ow_sim_step(sim, 33u);
        /* NearFriend score: 150 - 31 = 119; Priority score: 150 - 100 + 200 = 250 -> chooses Priority! */
        OW_ASSERT_EQ_INT(sim->units[atk].target_unit, (int32_t)pri);
        OW_ASSERT_EQ_INT(sim->units[atk].target_player, -1);

        /* On solid ground the mortar carries the order out by the
         * original's rules: past NearFriend, to within 0x640 of Priority,
         * where it stands and shells it (one hit is enough here) until
         * flag 0 fires. Nobody else is there to shoot. */
        OW_ASSERT(flat != NULL);
        make_flat_level(level, flat);
        mis->squadmates[0] = mis->squadmates[1] = mis->squadmates[2] = -1;
        mis->units[0].world_pos[1] = -9000;
        OW_ASSERT_EQ_INT(ow_sim_load(sim, "scripted_attack", mis, flat, NULL, 99u), 0);
        sim->player.cloak_ms = 600000;
        sim->units[pri].hp = 4;
        for (f = 0; f < 900 && sim->units[pri].alive; f++) {
            ow_sim_step(sim, 33u);
        }
        OW_ASSERT_EQ_INT(sim->units[pri].alive, 0);
        OW_ASSERT_EQ_INT(sim->units[near].alive, 1);
        OW_ASSERT(sim->units[atk].pos[0] > 1000 && sim->units[atk].pos[0] < 3200);
        OW_ASSERT_EQ_INT((int)sim->flags[0], 1);
        free(flat);
    }

    /* Regression #7: the tactical Attack fallback must reach its nav
     * radius without stalling at 640u. Use a class still on that path:
     * the truck, whose own driving is not ported. */
    init_empty_mission(mis);
    {
        uint32_t n0 = add_nav(mis, "AtkN0", 2000, 0, 100);
        uint32_t n1 = add_nav(mis, "AtkN1", 4000, 0, 100);
        uint32_t ra = add_unit(mis, "RouteAtk", 0x13B0, 1, 1u, 0u, 0, 0, 100);
        add_order(&mis->units[ra], OW_ORD_ATTACK, 3u, 2, (int32_t)n0, (int32_t)n1);
        OW_ASSERT_EQ_INT(ow_sim_load(sim, "atk_route_test", mis, NULL, NULL, 77u), 0);
        sim->player.cloak_ms = 60000; /* ensure RouteAtk follows nav route */
        for (f = 0; f < 300 && sim->units[ra].route_step == 0; f++) {
            ow_sim_step(sim, 33u);
        }
        OW_ASSERT_EQ_INT(sim->units[ra].lod_materialized, 1);
        OW_ASSERT_EQ_INT(sim->units[ra].route_step, 1);
        OW_ASSERT(sim->units[ra].pos[0] > 1600);
    }

    /* The laborer's own Attack and Flee use member steering. Check that
     * ownership through the single member's arrival query. Flat-ground
     * tests in test_unit_actors check the steering itself. */
    init_empty_mission(mis);
    {
        uint32_t n0 = add_nav(mis, "AtkN0", 2000, 0, 100);
        uint32_t n1 = add_nav(mis, "AtkN1", 4000, 0, 100);
        uint32_t atk = add_unit(mis, "LaborerAtk", 0x03FC, 0, 1u, 0u, 0, 0, 100);
        uint32_t flee = add_unit(mis, "LaborerFlee", 0x03FC, 0, 1u, 0u, 500, 0, 100);
        int handled = 0;
        add_order(&mis->units[atk], OW_ORD_ATTACK, 3u, 2, (int32_t)n0, (int32_t)n1);
        add_order(&mis->units[flee], OW_ORD_FLEE, 5u, 0, 0, 0);
        OW_ASSERT_EQ_INT(ow_sim_load(sim, "laborer_orders", mis, NULL, NULL, 77u), 0);
        ow_sim_step(sim, 33u);
        OW_ASSERT_EQ_INT(ow_ai_squad_arrived(sim, atk, sim->units[atk].pos, 0, &handled), 1);
        OW_ASSERT_EQ_INT(handled, 1);
        OW_ASSERT_EQ_INT(ow_ai_squad_arrived(sim, flee, sim->units[flee].pos, 0, &handled), 1);
        OW_ASSERT_EQ_INT(handled, 1);
    }

    /* A member can post "unit is threatened" during Hold. The squad
     * must act on the new Exit order before this same tick finishes. */
    init_empty_mission(mis);
    {
        uint32_t guard = add_unit(mis, "Guard", 1020, 1, 1u, 0u, 0, -350, 100);
        add_order(&mis->units[guard], OW_ORD_HOLD, 5u, 0, 0, 0);
        add_order(&mis->units[guard], OW_ORD_EXIT_DB, 5u, 0, 0, 0);
        mis->units[guard].orders[1].trigger_index = 0;
        mis->trigger_count = 1;
        mis->triggers[0].kind = 1;
        mis->triggers[0].params[0] = (int32_t)guard;
        mis->triggers[0].params[1] = 1;
        OW_ASSERT_EQ_INT(ow_sim_load(sim, "guard_exit", mis, NULL, NULL, 77u), 0);
        for (f = 0; f < 12 && sim->trigger_fire_count[0] == 0; f++)
            ow_sim_step(sim, 33u);
        OW_ASSERT_EQ_INT(sim->trigger_fire_count[0], 1);
        OW_ASSERT_EQ_INT(sim->units[guard].active_order, 1);
        OW_ASSERT_EQ_INT(sim->units[guard].ai_state, OW_ORD_EXIT_DB);
        OW_ASSERT_EQ_INT(sim->units[guard].active, 0);
        OW_ASSERT_EQ_INT(sim->units[guard].lod_materialized, 0);
    }

    /* Regression #8: Order 3 target 0 gives +200 to VIP unit 0, NOT player at unit_index=1 */
    memset(mis, 0, sizeof(*mis));
    snprintf(mis->version, sizeof(mis->version), "Mission Builder v1.9");
    mis->is_v19 = 1;
    mis->suit   = 1;
    {
        int bi;
        for (bi = 0; bi < 6; bi++) {
            mis->bounds[bi].value = ((bi % 2) == 0) ? 32000 : -32000;
        }
        /* Unit 0 = VIP friendly at (3200, 0), Unit 1 = Player at (800, 0), Unit 2 = Enemy at (0,0) */
        add_unit(mis, "VIP0",   0x0064, 0, 1u, 0u, 3200, 0, 100);
        add_unit(mis, "Player", 0x0064, 0, 1u, 0u,  800, 0, 100);
        mis->units[1].flags = 0x21u; /* player is unit 1 */
        add_unit(mis, "EnAtk",  0x0406, 1, 1u, 0u,    0, 0, 100);
        add_order(&mis->units[0], OW_ORD_FREEZE, 5u, 0, 0, 0);
        add_order(&mis->units[2], OW_ORD_ATTACK, 0u, 0, 0, 0); /* attack unit 0 (VIP) */

        OW_ASSERT_EQ_INT(ow_sim_load(sim, "ord3_vip_test", mis, NULL, NULL, 77u), 0);
        OW_ASSERT_EQ_INT(sim->player.unit_index, 1);
        for (f = 0; f < 30; f++) ow_sim_step(sim, 33u);
        /* VIP0: 150 - 100 + 200 = 250 > Player: 200 - 25 = 175 -> must pick unit 0! */
        OW_ASSERT_EQ_INT(sim->units[2].target_unit, 0);
        OW_ASSERT_EQ_INT(sim->units[2].target_player, -1);

        /* A laborer attacking the same VIP follows that squad by its own
         * rules, past the player, to within 0x640 of it. Its second order
         * names the player, by a mission index that is not 0, and brings
         * it back. */
        {
            uint8_t level[FLAT_LEVEL_BYTES];
            ow_dpc_scene *flat = (ow_dpc_scene *)calloc(1u, sizeof(*flat));
            int handled = 0;
            int32_t there;
            OW_ASSERT(flat != NULL);
            make_flat_level(level, flat);
            mis->squadmates[0] = mis->squadmates[1] = mis->squadmates[2] = -1;
            mis->units[0].world_pos[0] = 9000;
            mis->units[2].type_id = 0x03FC;
            add_order(&mis->units[2], OW_ORD_ATTACK, 0u, 1, 0, 0);
            OW_ASSERT_EQ_INT(ow_sim_load(sim, "laborer_vip", mis, flat, NULL, 77u), 0);
            sim->player.hp = sim->player.max_hp = 9999;
            ow_sim_step(sim, 33u);
            OW_ASSERT_EQ_INT(sim->units[2].lod_materialized, 1);
            OW_ASSERT_EQ_INT(ow_ai_squad_arrived(sim, 2u, sim->units[2].pos, 0, &handled), 1);
            OW_ASSERT_EQ_INT(handled, 1);
            for (f = 0; f < 900; f++) ow_sim_step(sim, 33u);
            there = sim->units[2].pos[0];
            OW_ASSERT(there > 9000 - 0x640 - 200 && there < 9000);
            sim->units[2].active_order = 1;
            for (f = 0; f < 300; f++) ow_sim_step(sim, 33u);
            OW_ASSERT(sim->units[2].pos[0] < there - 1000);
            free(flat);
        }
    }

    /* 4c. Exercise ALL 13 AI orders (0..12) + friendly wingman escort. No
     * class of the original has a rule for Hide Behind, so a class that runs
     * its own rules stays put; the truck shows the tactical AI's version. */
    init_empty_mission(mis);
    {
        uint32_t n0 = add_nav(mis, "NorthNav", 0, 5000, 100);
        uint32_t n1 = add_nav(mis, "CoverNav", 2000, 2000, 100);
        uint32_t u_evade  = add_unit(mis, "O0_Evade",   0x03FC, 1, 1u, 0u,  -500, 0, 100);
        uint32_t u_pdef   = add_unit(mis, "O1_PDef",    0x03FC, 1, 1u, 1u,  -400, 0, 100);
        uint32_t u_sd     = add_unit(mis, "O2_SD",      0x03FC, 1, 1u, 2u,  -300, 0, 100);
        uint32_t u_atk    = add_unit(mis, "O3_Atk",     0x03FC, 1, 1u, 3u,  -200, 0, 100);
        uint32_t u_def    = add_unit(mis, "O4_Def",     0x03FC, 1, 1u, 4u,   200, 0, 100);
        uint32_t u_hold   = add_unit(mis, "O5_Hold",    0x044C, 1, 1u, 5u,   300, 0, 100);
        uint32_t u_freeze = add_unit(mis, "O6_Freeze",  0x03FC, 1, 1u, 6u,   400, 0, 100);
        uint32_t u_exit   = add_unit(mis, "O7_Exit",    0x03FC, 1, 1u, 7u,   500, 0, 100);
        uint32_t u_hide   = add_unit(mis, "O8_Hide",    0x13B0, 1, 1u, 0u,   600, 0, 100);
        uint32_t u_escort = add_unit(mis, "O9_Wingman", 0x0064, 0, 1u, 5u,  -800, -800, 100);
        uint32_t u_fireon = add_unit(mis, "O10_FireOn", 0x0406, 1, 1u, 0u,   700, 0, 100);
        uint32_t u_hunt   = add_unit(mis, "O11_Hunt",   0x0424, 1, 1u, 0u,  5000, 0, 400);
        uint32_t u_flee   = add_unit(mis, "O12_Flee",   0x03FC, 1, 1u, 0u,   900, 0, 100);

        add_order(&mis->units[u_evade],  OW_ORD_PATROL_EVADE,   2u, 0, (int32_t)n0, 0);
        add_order(&mis->units[u_pdef],   OW_ORD_PATROL_DEFEND,  2u, 0, (int32_t)n0, 0);
        add_order(&mis->units[u_sd],     OW_ORD_SEARCH_DESTROY, 2u, 0, (int32_t)n0, 0);
        add_order(&mis->units[u_atk],    OW_ORD_ATTACK,         2u, 0, (int32_t)n0, 0);
        add_order(&mis->units[u_def],    OW_ORD_DEFEND,         2u, 0, (int32_t)n1, 0);
        add_order(&mis->units[u_hold],   OW_ORD_HOLD,           5u, 0, 0, 0);
        add_order(&mis->units[u_freeze], OW_ORD_FREEZE,         5u, 0, 0, 0);
        add_order(&mis->units[u_exit],   OW_ORD_EXIT_DB,        5u, 0, 0, 0);
        add_order(&mis->units[u_hide],   OW_ORD_HIDE_BEHIND,    2u, 0, (int32_t)n1, 0);
        add_order(&mis->units[u_escort], OW_ORD_ESCORT,         0u, 0, 0, 0);
        add_order(&mis->units[u_fireon], OW_ORD_FIRE_ON,        2u, 0, (int32_t)n0, 0);
        add_order(&mis->units[u_hunt],   OW_ORD_HUNT,           5u, 0, 0, 0);
        add_order(&mis->units[u_flee],   OW_ORD_FLEE,           5u, 0, 0, 0);

        OW_ASSERT_EQ_INT(ow_sim_load(sim, "orders13_test", mis, NULL, NULL, 123u), 0);
        sim->player.hp = 9999; /* keep player alive during stress test */
        sim->player.max_hp = 9999;

        for (f = 0; f < 45; f++) {
            ow_sim_step(sim, 33u);
        }

        OW_ASSERT(sim->units[u_evade].pos[1] > 200);       /* O0 moved north */
        OW_ASSERT(sim->units[u_pdef].pos[1] > 200);        /* O1 moved north */
        OW_ASSERT_EQ_INT(sim->units[u_hold].pos[0], 300);  /* O5 turret stationary */
        OW_ASSERT_EQ_INT(sim->units[u_freeze].pos[0], 400);/* O6 frozen motionless */
        OW_ASSERT_EQ_INT(sim->units[u_freeze].pos[1], 0);
        OW_ASSERT_EQ_INT(sim->units[u_exit].active, 0);    /* O7 exited db */
        OW_ASSERT(sim->units[u_hide].pos[0] > 600);        /* O8 moved toward cover */
        OW_ASSERT(sim->units[u_escort].pos[0] > -800);     /* O9 wingman closed to player formation */
        /* O11 and O12 are among the squads the selector leaves
         * unmaterialized, and an unmaterialized squad on Hunt or Flee stands:
         * squad_unmaterialized_order_tick (0x411B7C) acts on commands 0 to 7
         * only */
        OW_ASSERT_EQ_INT(sim->units[u_hunt].lod_materialized, 0);
        OW_ASSERT_EQ_INT(sim->units[u_hunt].pos[0], 5000);
        OW_ASSERT_EQ_INT(sim->units[u_flee].lod_materialized, 0);
        OW_ASSERT_EQ_INT(sim->units[u_flee].pos[0], 900);
        (void)u_sd; (void)u_atk; (void)u_def; (void)u_fireon;
    }

    ow_sim_destroy(sim);
    free(mis);
    free(sim);
}

/* ---------------------------------------------------------------------------
 * The assassins' grab, from the rule (0x41B74A) to the player
 * --------------------------------------------------------------------------- */

typedef struct grab_level {
    ow_mis_mission *mis;
    ow_sim         *sim;
    ow_dpc_scene   *flat;
    uint8_t         raw[FLAT_LEVEL_BYTES];
    uint32_t        unit;
} grab_level;

/* A lone player on flat ground and one assassin ordered to attack it,
 * stepped until the assassin has the player. */
static void grab_level_init(grab_level *g, int16_t type)
{
    int f;
    int32_t hp;
    memset(g, 0, sizeof *g);
    g->mis  = (ow_mis_mission *)calloc(1u, sizeof *g->mis);
    g->sim  = (ow_sim *)calloc(1u, sizeof *g->sim);
    g->flat = (ow_dpc_scene *)calloc(1u, sizeof *g->flat);
    OW_ASSERT(g->mis != NULL && g->sim != NULL && g->flat != NULL);
    init_empty_mission(g->mis);
    make_flat_level(g->raw, g->flat);
    g->mis->squadmates[0] = g->mis->squadmates[1] = g->mis->squadmates[2] = -1;
    g->unit = add_unit(g->mis, "Assassin", type, 1, 1u, 0u, 0, 3000, 100);
    add_order(&g->mis->units[g->unit], OW_ORD_ATTACK, 0u, 0, 0, 0);
    ow_sim_init(g->sim);
    OW_ASSERT_EQ_INT(ow_sim_load(g->sim, "grab", g->mis, g->flat, NULL, 99u), 0);
    g->sim->player.hp = g->sim->player.max_hp = 500;
    g->sim->player.armor = 0;
    for (f = 0; f < 900 && !g->sim->player.combat.body.held; f++) {
        hp = g->sim->player.hp;
        ow_sim_step(g->sim, 33u);
        if (g->sim->player.combat.body.held)
            OW_ASSERT_EQ_INT(g->sim->player.hp, hp - 3);
    }
    OW_ASSERT_EQ_INT(g->sim->player.combat.body.held, 1);
}

static void grab_level_free(grab_level *g)
{
    ow_sim_destroy(g->sim);
    free(g->mis);
    free(g->flat);
    free(g->sim);
}

static uint32_t player_shots(const ow_sim *sim)
{
    uint32_t i, n = 0u;
    for (i = 0u; i < OW_SIM_MAX_PROJECTILES; i++)
        n += sim->projectiles[i].active && sim->projectiles[i].owner_player_slot == sim->local_player_slot;
    return n;
}

static void test_assassin_grab_in_a_level(void)
{
    static const int16_t types[3] = {1070, 1080, 1210};
    grab_level g, still;
    int f, i;

    for (i = 0; i < 3; i++) {
        int32_t top = 0;
        /* Carried up and ahead until it is dropped, and then it falls */
        grab_level_init(&g, types[i]);
        OW_ASSERT_EQ_INT(g.sim->player.combat.body.vel[2], 0);
        for (f = 0; f < 60 && g.sim->player.combat.body.held; f++) {
            top = g.sim->player.pos[2];
            ow_sim_step(g.sim, 33u);
        }
        OW_ASSERT_EQ_INT(g.sim->player.combat.body.held, 0);
        OW_ASSERT(f > 10 && top > 700);
        /* The assassin may seize it again on the way down */
        for (f = 0; f < 5; f++)
            ow_sim_step(g.sim, 33u);
        OW_ASSERT(g.sim->player.combat.body.held || g.sim->player.pos[2] < top);
        grab_level_free(&g);
    }

    /* In its grip neither the feet nor the mouse do anything, but the
     * trigger does: the same carry with and without them. */
    grab_level_init(&g, 1080);
    grab_level_init(&still, 1080);
    OW_ASSERT_EQ_U32(player_shots(g.sim), 0u);
    for (f = 0; f < 10; f++) {
        g.sim->input.actions = OW_SIM_ACT_FORWARD | OW_SIM_ACT_TURN_LEFT;
        g.sim->input.mouse_dx = 40.0f;
        ow_sim_step(g.sim, 33u);
        ow_sim_step(still.sim, 33u);
        OW_ASSERT_EQ_INT(g.sim->player.combat.body.held, 1);
        OW_ASSERT_MEMEQ(g.sim->player.pos, still.sim->player.pos, sizeof g.sim->player.pos);
        OW_ASSERT_EQ_INT(g.sim->player.combat.body.angles[2], still.sim->player.combat.body.angles[2]);
    }
    g.sim->input.actions = OW_SIM_ACT_FIRE_PRIMARY;
    g.sim->player.combat.body.ang_vel[2] = 300;
    ow_sim_step(g.sim, 33u);
    OW_ASSERT(player_shots(g.sim) > 0u);
    OW_ASSERT_EQ_INT(g.sim->player.combat.body.ang_vel[2], 0);
    OW_ASSERT_EQ_INT(g.sim->player.combat.body.held, 1);
    /* The jets free the player at once. */
    g.sim->input.actions = OW_SIM_ACT_JUMP;
    ow_sim_step(g.sim, 33u);
    OW_ASSERT_EQ_INT(g.sim->player.combat.body.held, 0);
    grab_level_free(&g);
    grab_level_free(&still);

    /* So does the assassin's death. While projectiles fly the player's slot
     * is the current copy, and it must not bring the grip back. */
    grab_level_init(&g, 1070);
    ow_sim_sync_local_player_to_slot(g.sim);
    OW_ASSERT_EQ_INT(g.sim->players[g.sim->local_player_slot].combat.body.held, 1);
    ow_ai_rifle_damage(g.sim, g.unit, 0, 1000, 1000);
    OW_ASSERT_EQ_INT(g.sim->units[g.unit].alive, 0);
    OW_ASSERT_EQ_INT(g.sim->player.combat.body.held, 0);
    OW_ASSERT_EQ_INT(g.sim->players[g.sim->local_player_slot].combat.body.held, 0);
    ow_sim_step(g.sim, 33u);
    OW_ASSERT_EQ_INT(g.sim->player.combat.body.held, 0);
    grab_level_free(&g);

    /* And its squad's leaving the level. */
    grab_level_init(&g, 1210);
    g.sim->units[g.unit].active = 0;
    ow_sim_step(g.sim, 33u);
    OW_ASSERT_EQ_INT(g.sim->player.combat.body.held, 0);
    grab_level_free(&g);
}

/* A small defender looses four seekers at a time, and they come after the
 * player wherever he goes. A mortar's shell does not. */
static void test_seekers_in_a_level(void)
{
    static const struct { int16_t type; int weapon, together, guided; } guns[2] = {
        {1110, 22, 4, 1}, {1030, 27, 1, 0}
    };
    int i, f, k;
    for (i = 0; i < 2; i++) {
        grab_level g;
        int volleys = 0, turned = 0;
        memset(&g, 0, sizeof g);
        g.mis  = (ow_mis_mission *)calloc(1u, sizeof *g.mis);
        g.sim  = (ow_sim *)calloc(1u, sizeof *g.sim);
        g.flat = (ow_dpc_scene *)calloc(1u, sizeof *g.flat);
        OW_ASSERT(g.mis != NULL && g.sim != NULL && g.flat != NULL);
        init_empty_mission(g.mis);
        make_flat_level(g.raw, g.flat);
        g.mis->squadmates[0] = g.mis->squadmates[1] = g.mis->squadmates[2] = -1;
        g.unit = add_unit(g.mis, "Defender", guns[i].type, 1, 1u, 0u, 0, 3000, 100);
        add_order(&g.mis->units[g.unit], OW_ORD_ATTACK, 0u, 0, 0, 0);
        ow_sim_init(g.sim);
        OW_ASSERT_EQ_INT(ow_sim_load(g.sim, "seekers", g.mis, g.flat, NULL, 7u), 0);
        for (f = 0; f < 900 && volleys < 3; f++) {
            uint8_t before[OW_SIM_MAX_PROJECTILES];
            int fresh = 0;
            g.sim->player.hp = g.sim->player.max_hp = 500;
            for (k = 0; k < (int)OW_SIM_MAX_PROJECTILES; k++)
                before[k] = g.sim->projectiles[k].active != 0;
            ow_sim_step(g.sim, 33u);
            for (k = 0; k < (int)OW_SIM_MAX_PROJECTILES; k++) {
                const ow_sim_projectile *pr = &g.sim->projectiles[k];
                if (!pr->active || before[k])
                    continue;
                fresh++;
                OW_ASSERT_EQ_INT(pr->weapon_id, guns[i].weapon);
                OW_ASSERT_EQ_INT(pr->owner_unit, (int)g.unit);
                OW_ASSERT_EQ_INT(pr->owner_type, guns[i].type);
                OW_ASSERT_EQ_INT(pr->aim.kind, guns[i].guided ? OW_AIM_PLAYER : OW_AIM_NOTHING);
            }
            OW_ASSERT(fresh == 0 || fresh == guns[i].together);
            volleys += fresh != 0;
            if (fresh == 0)
                continue;
            /* he is suddenly somewhere else */
            g.sim->player.pos[0] = 6000;
            g.sim->player.pos[1] = 1000;
            ow_sim_sync_local_player_to_slot(g.sim);
            for (k = 0; k < 20; k++)
                ow_sim_step(g.sim, 33u);
            for (k = 0; k < (int)OW_SIM_MAX_PROJECTILES; k++)
                turned += g.sim->projectiles[k].active && g.sim->projectiles[k].move.vel[0] > 600.0f;
            g.sim->player.pos[0] = 0;
            g.sim->player.pos[1] = 0;
            ow_sim_sync_local_player_to_slot(g.sim);
            memset(g.sim->projectiles, 0, sizeof g.sim->projectiles);
        }
        OW_ASSERT_EQ_INT(volleys, 3);
        OW_ASSERT(guns[i].guided ? turned >= 6 : turned == 0);
        grab_level_free(&g);
    }
}

/* ---------------------------------------------------------------------------
 * Test 5: DPC Special Volumes & Destructibles (0xFA0..0x1193)
 * --------------------------------------------------------------------------- */

static void test_special_volumes_and_destructibles(void)
{
    ow_mis_mission *mis = (ow_mis_mission *)calloc(1u, sizeof(ow_mis_mission));
    ow_dpc_scene *dpc = (ow_dpc_scene *)calloc(1u, sizeof(ow_dpc_scene));
    ow_sim *sim = (ow_sim *)calloc(1u, sizeof(ow_sim));
    int vres;

    OW_ASSERT(mis != NULL && dpc != NULL && sim != NULL);
    init_empty_mission(mis);

    /* Add triggers:
     * 0: Unit 0 touches area trigger volume 0x164E -> Counter 0 += 1
     * 1: Destructible 0x0FA3 destroyed -> Flag 0 = 1 */
    mis->flag_count    = 1u;
    mis->counter_count = 1u;
    mis->trigger_count = 2u;
    mis->action_count  = 2u;

    mis->triggers[0].kind      = 1u;
    mis->triggers[0].params[0] = 0;
    mis->triggers[0].params[1] = 5;
    mis->triggers[0].params[2] = (int32_t)OW_VOL_AREA_TRIG_0;
    mis->triggers[0].params[3] = 0;

    mis->triggers[1].kind      = 2u;
    mis->triggers[1].params[0] = 0x0FA3;
    mis->triggers[1].params[2] = 3; /* destroyed */

    mis->actions[0].trigger_index = 0;
    mis->actions[0].kind          = 4u; /* Counter += 1 */
    mis->actions[0].params[0]     = 0;
    mis->actions[0].params[1]     = 4;
    mis->actions[0].params[2]     = 1;

    mis->actions[1].trigger_index = 1;
    mis->actions[1].kind          = 3u; /* Flag 0 = 1 */
    mis->actions[1].params[0]     = 0;
    mis->actions[1].params[1]     = 3;

    /* Populate DPC volumes at distinct X bands */
    dpc->volume_count = 11u;
    make_box_volume(&dpc->volumes[0],  OW_VOL_WATER,       0u,  1000,  1200, -100, 100, -100, 100);
    make_box_volume(&dpc->volumes[1],  OW_VOL_FOG,         0u,  2000,  2200, -100, 100, -100, 100);
    make_box_volume(&dpc->volumes[2],  OW_VOL_LAVA,        0u,  3000,  3200, -100, 100, -100, 100);
    make_box_volume(&dpc->volumes[3],  OW_VOL_ACID,        0u,  4000,  4200, -100, 100, -100, 100);
    make_box_volume(&dpc->volumes[4],  OW_VOL_CURRENT_0,   0u,  5000,  5200, -100, 100, -100, 100);
    make_box_volume(&dpc->volumes[5],  OW_VOL_CURRENT_2,   0u,  6000,  6200, -100, 100, -100, 100);
    make_box_volume(&dpc->volumes[6],  OW_VOL_UPDRAFT,     0u,  7000,  7200, -100, 100, -100, 100);
    make_box_volume(&dpc->volumes[7],  OW_VOL_AREA_TRIG_0, 0u,  8000,  8200, -100, 100, -100, 100);
    make_box_volume(&dpc->volumes[8],  OW_SW_DOOR_A,       0u,  9000,  9200, -100, 100, -100, 100);
    make_box_volume(&dpc->volumes[9],  OW_VOL_KILLZONE,    0u, 10000, 10200, -100, 100, -100, 100);
    make_box_volume(&dpc->volumes[10], OW_SW_DOOR_C,       0u, 11000, 11200, -100, 100, -100, 100);

    /* Populate switches: door A (0x1B63), destructible (0x0FA3), door C (0x1B69) */
    dpc->switch_count = 3u;
    dpc->switches[0].special_id    = OW_SW_DOOR_A;
    dpc->switches[0].instance      = 0u;
    dpc->switches[0].child_count   = 2u;
    dpc->switches[0].initial_state = 0u;
    dpc->switches[0].state         = 0u;

    dpc->switches[1].special_id    = 0x0FA3u;
    dpc->switches[1].instance      = 0u;
    dpc->switches[1].child_count   = 2u;
    dpc->switches[1].initial_state = 0u;
    dpc->switches[1].state         = 0u;

    dpc->switches[2].special_id    = OW_SW_DOOR_C;
    dpc->switches[2].instance      = 0u;
    dpc->switches[2].child_count   = 2u;
    dpc->switches[2].initial_state = 0u;
    dpc->switches[2].state         = 0u;

    mis->object_count = 1u;
    mis->objects[0].type_id      = 0x0FA3;
    mis->objects[0].world_pos[0] = 15000;
    mis->objects[0].world_pos[1] = 0;
    mis->objects[0].world_pos[2] = 0;

    ow_sim_init(sim);
    OW_ASSERT_EQ_INT(ow_sim_load(sim, "vol_destr_test", mis, dpc, NULL, 55u), 0);

    /* Water (0x1644) dampens velocity */
    sim->player.pos[0] = 1100; sim->player.pos[1] = 0; sim->player.pos[2] = 0;
    sim->player.vel[0] = 500.0f;
    vres = ow_ai_check_player_volumes(sim, 0, 33u);
    OW_ASSERT_EQ_INT(vres, (int)OW_VOL_WATER);
    OW_ASSERT(sim->player.vel[0] < 500.0f);

    /* Fog (0x1645) */
    sim->player.pos[0] = 2100;
    OW_ASSERT_EQ_INT(ow_ai_check_player_volumes(sim, 0, 33u), (int)OW_VOL_FOG);

    /* Lava (0x1647) deals damage */
    {
        int32_t hp_before = sim->player.hp;
        sim->player.pos[0] = 3100;
        OW_ASSERT_EQ_INT(ow_ai_check_player_volumes(sim, 0, 33u), (int)OW_VOL_LAVA);
        OW_ASSERT(sim->player.hp < hp_before);
    }

    /* Acid (0x1648) deals damage across multiple ticks */
    {
        int32_t hp_before = sim->player.hp;
        int t;
        sim->player.pos[0] = 4100;
        for (t = 0; t < 120; t++) {
            OW_ASSERT_EQ_INT(ow_ai_check_player_volumes(sim, 0, 33u), (int)OW_VOL_ACID);
        }
        OW_ASSERT(sim->player.hp < hp_before);
    }

    /* Currents (0x1649 vs 0x164B) push vel[2] downward */
    sim->player.pos[0] = 5100;
    sim->player.vel[2] = 0.0f;
    OW_ASSERT_EQ_INT(ow_ai_check_player_volumes(sim, 0, 33u), (int)OW_VOL_CURRENT_0);
    OW_ASSERT(sim->player.vel[2] < 0.0f);

    sim->player.pos[0] = 6100;
    sim->player.vel[2] = 0.0f;
    OW_ASSERT_EQ_INT(ow_ai_check_player_volumes(sim, 0, 33u), (int)OW_VOL_CURRENT_2);
    OW_ASSERT(sim->player.vel[2] < -40.0f);

    /* Updraft (0x164C) lifts glider */
    sim->player.pos[0] = 7100;
    sim->player.vel[2] = 0.0f;
    sim->player.combat.glider_active = 1;
    OW_ASSERT_EQ_INT(ow_ai_check_player_volumes(sim, 0, 33u), (int)OW_VOL_UPDRAFT);
    OW_ASSERT(sim->player.vel[2] > 0.0f);

    /* One-shot area trigger (0x164E) fires ONCE, not twice */
    sim->player.pos[0] = 8100;
    OW_ASSERT_EQ_INT(ow_ai_check_player_volumes(sim, 0, 33u), (int)OW_VOL_AREA_TRIG_0);
    OW_ASSERT_EQ_INT(sim->counters[0], 1);
    OW_ASSERT_EQ_INT(ow_ai_check_player_volumes(sim, 0, 33u), (int)OW_VOL_AREA_TRIG_0);
    OW_ASSERT_EQ_INT(sim->counters[0], 1);

    /* Door switch (0x1B63) toggles switch state 0 -> 1 */
    sim->player.pos[0] = 9100;
    OW_ASSERT_EQ_INT(sim->dpc.switches[0].state, 0);
    OW_ASSERT_EQ_INT(ow_ai_check_player_volumes(sim, 0, 33u), (int)OW_SW_DOOR_A);
    OW_ASSERT_EQ_INT(sim->dpc.switches[0].state, 1);

    /* Regression #6: Interactive door switch (0x1B69) does NOT lock out when entering before USE */
    sim->player.pos[0] = 11100;
    sim->input.actions = 0u;
    sim->prev_actions  = 0u;
    OW_ASSERT_EQ_INT(ow_ai_check_player_volumes(sim, 0, 33u), (int)OW_SW_DOOR_C);
    OW_ASSERT_EQ_INT(sim->dpc.switches[2].state, 0);
    sim->input.actions = OW_SIM_ACT_USE_SWITCH;
    OW_ASSERT_EQ_INT(ow_ai_check_player_volumes(sim, 0, 33u), (int)OW_SW_DOOR_C);
    OW_ASSERT_EQ_INT(sim->dpc.switches[2].state, 1);
    /* Holding USE on next tick stays latched at 1 (no rapid flip-flop) */
    OW_ASSERT_EQ_INT(ow_ai_check_player_volumes(sim, 0, 33u), (int)OW_SW_DOOR_C);
    OW_ASSERT_EQ_INT(sim->dpc.switches[2].state, 1);
    sim->input.actions = 0u;

    /* Structure events (kind 2, a = special id, c = 1 attacked / 2 damaged /
     * 3 destroyed): only "destroyed" matches trigger 1. No .dpc image here,
     * so no record is registered and a splash changes nothing. */
    {
        int32_t at[3] = { 15000, 0, 0 };
        ow_struct_splash(sim, at, 200, 100);
        OW_ASSERT_EQ_INT(sim->structures.count, 0);
        OW_ASSERT_EQ_INT((int)sim->flags[0], 0);
    }
    ow_sim_broadcast_trigger_event(sim, 2u, 0x0FA3, 0, 2, 0);
    OW_ASSERT_EQ_INT((int)sim->flags[0], 0);
    ow_sim_broadcast_trigger_event(sim, 2u, 0x0FA3, 0, 3, 0);
    OW_ASSERT_EQ_INT((int)sim->flags[0], 1);

    /* Killzone (0x15E1): 500 dmg kills player immediately */
    sim->player.pos[0] = 10100;
    OW_ASSERT_EQ_INT(ow_ai_check_player_volumes(sim, 0, 33u), (int)OW_VOL_KILLZONE);
    OW_ASSERT_EQ_INT(sim->player.hp, 0);
    OW_ASSERT_EQ_INT(sim->mission_result, OW_MISSION_FAILED);

    ow_sim_destroy(sim);
    free(dpc);
    free(mis);
    free(sim);
}

/* ---------------------------------------------------------------------------
 * Test 6: Synthetic Campaign (.CMP), Progression, Atomic Save/Load & Briefings
 * --------------------------------------------------------------------------- */

static void test_campaign_cmp_saves_and_briefings(void)
{
    uint8_t cmp_buf[OW_CMP_RECORD_BYTES * 3u];
    ow_cmp_campaign cmp;
    const ow_cmp_record *rec;
    uint32_t idx = 0u;
    ow_campaign_save s1, s2;
    const char *tmp_dir = getenv("OW_TEST_TEMP_DIR");
    char save_json[512], save_ini[512], def_path[512];
    char vfs_dir[512], misn_dir[560], fpath[600];

    if (tmp_dir == NULL || tmp_dir[0] == '\0') tmp_dir = ".";
    (void)ow_ai_mkdir(tmp_dir);

    /* 6a. Build 3-record synthetic .cmp */
    memset(cmp_buf, 0, sizeof(cmp_buf));
    /* Record 0: mik01 (disc 1, tech 0, wingmen 0) */
    memcpy(cmp_buf + 0x000u, "mik01", 5u);
    wr_le32(cmp_buf + 0x040u, 1u);
    memcpy(cmp_buf + 0x084u, "tsm1.pcx", 8u);
    wr_le32(cmp_buf + 0x0D4u, 0u); /* params[4] tech = 0 */
    wr_le32(cmp_buf + 0x0D8u, 0u); /* params[5] wingmen = 0 */
    memcpy(cmp_buf + 0x0DCu, "mikhal01.avi", 12u);

    /* Record 1: oasis1 (disc 1, tech 1, wingmen 0) */
    memcpy(cmp_buf + OW_CMP_RECORD_BYTES + 0x000u, "oasis1", 6u);
    wr_le32(cmp_buf + OW_CMP_RECORD_BYTES + 0x040u, 1u);
    memcpy(cmp_buf + OW_CMP_RECORD_BYTES + 0x044u, "tso.pcx", 7u);
    wr_le32(cmp_buf + OW_CMP_RECORD_BYTES + 0x0D4u, 1u);
    wr_le32(cmp_buf + OW_CMP_RECORD_BYTES + 0x0D8u, 0u);

    /* Record 2: anub02 (disc 1, tech 2, wingmen 2) */
    memcpy(cmp_buf + 2u * OW_CMP_RECORD_BYTES + 0x000u, "anub02", 6u);
    wr_le32(cmp_buf + 2u * OW_CMP_RECORD_BYTES + 0x040u, 1u);
    wr_le32(cmp_buf + 2u * OW_CMP_RECORD_BYTES + 0x0D4u, 2u);
    wr_le32(cmp_buf + 2u * OW_CMP_RECORD_BYTES + 0x0D8u, 2u);

    OW_ASSERT_EQ_INT(ow_cmp_parse(cmp_buf, sizeof(cmp_buf), &cmp), 0);
    OW_ASSERT_EQ_U32(cmp.count, 3u);
    OW_ASSERT_STREQ(cmp.records[0].mission_name, "mik01");
    OW_ASSERT_STREQ(cmp.records[0].movies[0], "mikhal01.avi");
    OW_ASSERT_EQ_INT(cmp.records[2].params[4], 2);
    OW_ASSERT_EQ_INT(cmp.records[2].params[5], 2);

    /* Corrupt/truncated buffers rejected */
    OW_ASSERT(ow_cmp_parse(cmp_buf, 415u, &cmp) != 0);
    OW_ASSERT(ow_cmp_parse(cmp_buf, 0u, &cmp) != 0);
    OW_ASSERT_EQ_INT(ow_cmp_parse(cmp_buf, sizeof(cmp_buf), &cmp), 0);

    /* Case-insensitive & .mis-stripped lookup */
    rec = ow_cmp_find(&cmp, "MISN/ANUB02.MIS", &idx);
    OW_ASSERT(rec != NULL);
    OW_ASSERT_EQ_U32(idx, 2u);
    OW_ASSERT(ow_cmp_find(&cmp, "ia01", NULL) == NULL);

    /* 6b. Progression & atomic JSON roundtrip */
    ow_campaign_save_defaults(&s1, "Vespera");
    OW_ASSERT_STREQ(s1.profile_name, "Vespera");
    OW_ASSERT_EQ_U32(s1.current_mission, 0u);
    OW_ASSERT_EQ_U32(s1.unlocked_tech, 0u);

    OW_ASSERT_EQ_INT(ow_campaign_advance_on_victory(&s1, &cmp, 0u, 1500), 1);
    OW_ASSERT_EQ_U32(s1.current_mission, 1u);
    OW_ASSERT_EQ_U32(s1.unlocked_tech, 1u);
    OW_ASSERT_EQ_U32(s1.completed_mask, 1u);
    OW_ASSERT_EQ_INT(s1.mission_scores[0], 1500);

    OW_ASSERT_EQ_INT(ow_campaign_advance_on_victory(&s1, &cmp, 1u, 2250), 2);
    OW_ASSERT_EQ_U32(s1.current_mission, 2u);
    OW_ASSERT_EQ_U32(s1.unlocked_tech, 2u);
    OW_ASSERT_EQ_U32(s1.completed_mask, 3u);
    s1.suit_class = 3;
    s1.gender     = 1;
    s1.weapons[0] = 0; s1.weapons[1] = 17; s1.weapons[2] = 3; s1.weapons[3] = 2; s1.weapons[4] = 9;
    s1.squadmates[0] = 2; s1.squadmates[1] = 4; s1.squadmates[2] = -1;
    s1.difficulty = 2;
    s1.total_kills = 42u;
    s1.total_playtime_s = 1337u;

    snprintf(save_json, sizeof(save_json), "%s/vespera_save_test.json", tmp_dir);
    OW_ASSERT_EQ_INT(ow_campaign_save_write(save_json, &s1), 0);
    OW_ASSERT_EQ_INT(ow_campaign_save_load(save_json, &s2), 0);
    OW_ASSERT_STREQ(s2.profile_name, "Vespera");
    OW_ASSERT_EQ_U32(s2.current_mission, 2u);
    OW_ASSERT_EQ_U32(s2.unlocked_tech, 2u);
    OW_ASSERT_EQ_INT(s2.suit_class, 3);
    OW_ASSERT_EQ_INT(s2.gender, 1);
    OW_ASSERT_EQ_INT(s2.weapons[1], 17);
    OW_ASSERT_EQ_INT(s2.squadmates[1], 4);
    OW_ASSERT_EQ_INT(s2.difficulty, 2);
    OW_ASSERT_EQ_U32(s2.completed_mask, 3u);
    OW_ASSERT_EQ_INT(s2.mission_scores[1], 2250);
    OW_ASSERT_EQ_U32(s2.total_kills, 42u);
    OW_ASSERT_EQ_U32(s2.total_playtime_s, 1337u);
    (void)remove(save_json);

    /* 6c. INI save loader support */
    snprintf(save_ini, sizeof(save_ini), "%s/vespera_save_test.ini", tmp_dir);
    {
        FILE *fp = fopen(save_ini, "wb");
        OW_ASSERT(fp != NULL);
        fputs("[campaign]\nprofile_name = VesperaINI\ncurrent_mission = 5\n"
              "unlocked_tech = 3\nsuit_class = 2\nweapons = 0,4,5,6,7\n"
              "completed_mask = 31\n", fp);
        fclose(fp);
        OW_ASSERT_EQ_INT(ow_campaign_save_load(save_ini, &s2), 0);
        OW_ASSERT_STREQ(s2.profile_name, "VesperaINI");
        OW_ASSERT_EQ_U32(s2.current_mission, 5u);
        OW_ASSERT_EQ_U32(s2.unlocked_tech, 3u);
        OW_ASSERT_EQ_INT(s2.weapons[4], 7);
        OW_ASSERT_EQ_U32(s2.completed_mask, 31u);
        (void)remove(save_ini);
    }

    /* Regression #1 & #2: malformed JSON/INI, 64->32 wrap, trailing garbage & symlink security */
    {
        static const char *const k_bad_saves[] = {
            "{ \"profile_name\": \"unterminated",
            "{\"profile_name\":\"V\",\"x\":}",
            "{\"profile_name\":\"V\",\"x\":[,,,]}",
            "{\"current_mission\":1} GARBAGE",
            "{\"unlocked_tech\":4294967297}",
            "{\"current_mission\":4294967296}",
            "[campaign]\nunlocked_tech = -1\n",
            "[campaign]\ncurrent_mission = 4294967296\n"
        };
        char bad_path[512];
        size_t bi;
        for (bi = 0u; bi < sizeof(k_bad_saves) / sizeof(k_bad_saves[0]); bi++) {
            FILE *fp;
            snprintf(bad_path, sizeof(bad_path), "%s/vespera_bad_save_%u.dat", tmp_dir, (unsigned)bi);
            fp = fopen(bad_path, "wb");
            OW_ASSERT(fp != NULL);
            fputs(k_bad_saves[bi], fp);
            fclose(fp);
            OW_ASSERT(ow_campaign_save_load(bad_path, &s2) != 0);
            (void)remove(bad_path);
        }
        OW_ASSERT(ow_campaign_save_load(bad_path, &s2) != 0);

        /* Overlong path (>= OW_PHASE3_PATH_CAP) rejected cleanly */
        {
            char long_path[OW_PHASE3_PATH_CAP + 32];
            memset(long_path, 'a', sizeof(long_path) - 1u);
            long_path[sizeof(long_path) - 1u] = '\0';
            OW_ASSERT(ow_campaign_save_write(long_path, &s1) != 0);
        }

#if !defined(_WIN32)
        /* Symlink clobber tests: pre-planted .tmp symlink AND target symlink */
        {
            char victim[512], tmp_sym[528], target_sym[512], real_save[512], check[16];
            FILE *fp;
            snprintf(victim,     sizeof(victim),     "%s/vespera_victim.txt", tmp_dir);
            snprintf(real_save,  sizeof(real_save),  "%s/vespera_safe.json", tmp_dir);
            snprintf(tmp_sym,    sizeof(tmp_sym),    "%s.tmp", real_save);
            snprintf(target_sym, sizeof(target_sym), "%s/vespera_sym_target.json", tmp_dir);

            (void)remove(victim); (void)remove(tmp_sym);
            (void)remove(target_sym); (void)remove(real_save);

            fp = fopen(victim, "wb");
            OW_ASSERT(fp != NULL);
            fputs("KEEPME", fp);
            fclose(fp);

            OW_ASSERT_EQ_INT(symlink(victim, tmp_sym), 0);
            OW_ASSERT_EQ_INT(ow_campaign_save_write(real_save, &s1), 0);
            /* Victim must be untouched! */
            fp = fopen(victim, "rb");
            OW_ASSERT(fp != NULL);
            memset(check, 0, sizeof(check));
            OW_ASSERT_EQ_SIZE(fread(check, 1u, 6u, fp), 6u);
            fclose(fp);
            OW_ASSERT_STREQ(check, "KEEPME");

            /* Target symlink must be refused outright */
            OW_ASSERT_EQ_INT(symlink(victim, target_sym), 0);
            OW_ASSERT(ow_campaign_save_write(target_sym, &s1) != 0);
            fp = fopen(victim, "rb");
            OW_ASSERT(fp != NULL);
            memset(check, 0, sizeof(check));
            OW_ASSERT_EQ_SIZE(fread(check, 1u, 6u, fp), 6u);
            fclose(fp);
            OW_ASSERT_STREQ(check, "KEEPME");

            (void)remove(victim); (void)remove(tmp_sym);
            (void)remove(target_sym); (void)remove(real_save);
        }
#endif
    }

    /* 6d. Default platform save path */
    OW_ASSERT_EQ_INT(ow_campaign_default_save_path("Vespera Prime", def_path, sizeof(def_path)), 0);
    OW_ASSERT(strstr(def_path, "vespera_prime.json") != NULL);

    /* 6e. Synthetic VFS briefing/accept/debrief/fail text loader */
    snprintf(vfs_dir, sizeof(vfs_dir), "%s/synth_brief_vfs", tmp_dir);
    snprintf(misn_dir, sizeof(misn_dir), "%s/misn", vfs_dir);
    (void)ow_ai_mkdir(vfs_dir);
    (void)ow_ai_mkdir(misn_dir);
    {
        static const char *const k_files[4] = { "test01.txt", "test01a.txt", "test01d.txt", "test01f.txt" };
        static const char *const k_texts[4] = { "BRIEF_OK", "ACCEPT_OK", "DEBRIEF_OK", "FAIL_OK" };
        ow_vfs *vfs = NULL;
        char txt[128];
        int k;

        for (k = 0; k < 4; k++) {
            FILE *fp;
            snprintf(fpath, sizeof(fpath), "%s/%s", misn_dir, k_files[k]);
            fp = fopen(fpath, "wb");
            OW_ASSERT(fp != NULL);
            fputs(k_texts[k], fp);
            fclose(fp);
        }
        OW_ASSERT_EQ_INT(ow_vfs_mount(&vfs, vfs_dir, NULL), OW_VFS_OK);
        for (k = 0; k < 4; k++) {
            OW_ASSERT_EQ_INT(ow_campaign_load_briefing(vfs, "test01", k, txt, sizeof(txt)), 0);
            OW_ASSERT_STREQ(txt, k_texts[k]);
        }
        OW_ASSERT(ow_campaign_load_briefing(vfs, "nonexistent", OW_BRIEF_MISSION, txt, sizeof(txt)) != 0);
        ow_vfs_unmount(vfs);
        for (k = 0; k < 4; k++) {
            snprintf(fpath, sizeof(fpath), "%s/%s", misn_dir, k_files[k]);
            (void)remove(fpath);
        }
    }
}

/* ---------------------------------------------------------------------------
 * Test 6b: 64-bit Hierarchy Collision (0x4E82E4 / 0x4EAFF0 / 0x4C8FD0 / 0x4E32A0)
 * --------------------------------------------------------------------------- */

/* A player-flagged unit mirrors a lone player, but holds the squadmates'
 * own health when present. The volume entry point also exercises the AI
 * damage fallback when the combat module is stubbed. */
static void test_player_damage_with_and_without_wingman(void)
{
    static const uint32_t base = 0x80010000u;
    uint8_t raw[256] = {0};
    ow_dpc_scene scene;
    ow_mis_mission *mis = (ow_mis_mission *)calloc(1u, sizeof(*mis));
    ow_sim *sim = (ow_sim *)calloc(1u, sizeof(*sim));
    int mates;

    OW_ASSERT(mis != NULL && sim != NULL);
    /* A parsed DPC enables squadmate creation. One volume root holds a
     * killzone around the player's spawn, including the +96 clearance. */
    memcpy(raw, "DCPM", 4u);
    wr_le32(raw + 0x04u, 0x43u);
    wr_le32(raw + 0x0Cu, base);
    wr_le32(raw + 0x10u, 5u);
    wr_le32(raw + 0x14u, base + 0x20u);
    wr_le32(raw + 0x20u, 1u);
    wr_le32(raw + 0x24u, base + 0x40u);
    raw[0x40u] = 1u;
    wr_le16(raw + 0x42u, 6u);
    wr_le32(raw + 0x50u, 0x10000u);
    raw[0x54u] = 1u;
    wr_le32(raw + 0x58u, base + 0x80u);
    write_op8_aabb(raw, 0x80u, 0, -500, 500, -500, 500, 0, 500);
    raw[0x80u] = 13u;
    wr_le16(raw + 0x82u, OW_VOL_KILLZONE);

    init_empty_mission(mis);
    mis->squadmates[1] = mis->squadmates[2] = -1;
    ow_sim_init(sim);
    for (mates = 0; mates <= 1; mates++) {
        mis->squadmates[0] = mates ? 4 : -1;
        OW_ASSERT_EQ_INT(ow_dpc_parse(raw, sizeof(raw), NULL, &scene), 0);
        OW_ASSERT_EQ_INT(ow_sim_load(sim, "player_damage", mis, &scene, NULL, 42u), 0);
        OW_ASSERT_EQ_INT(sim->player.unit_index, 0);
        OW_ASSERT_EQ_INT(sim->units[0].wingman_count, mates);
        if (mates) {
            ow_sim_damage_unit(sim, 0u, 7);
            OW_ASSERT_EQ_INT(sim->units[0].hp, 43);
        }
        OW_ASSERT(sim->player.hp > 0 && sim->units[0].alive);
        OW_ASSERT_EQ_INT(ow_ai_check_player_volumes(sim, sim->local_player_slot, 33u),
                         OW_VOL_KILLZONE);
        OW_ASSERT_EQ_INT(sim->player.hp, 0);
        OW_ASSERT_EQ_INT(sim->mission_result, OW_MISSION_FAILED);
        OW_ASSERT_EQ_INT(sim->units[0].hp, mates ? 43 : 0);
        OW_ASSERT_EQ_INT(sim->units[0].alive, mates);
    }
    ow_sim_destroy(sim);
    free(mis);
    free(sim);
}

/* atan2_fixed (0x4C52BC) reads the i16 table at 0x52D7A4 in outwars.exe; the
 * standalone keeps that table verbatim. Rounding atan() would give 302 for
 * entry 256 and 512 for entry 512; the game's table has 301 and 511. */
static void test_atan2_fixed_matches_exe_table(void)
{
    OW_ASSERT_EQ_INT(ow_col_atan2_fixed(0, 0), 0x400);
    OW_ASSERT_EQ_INT(ow_col_atan2_fixed(5, 0), 0x400);
    OW_ASSERT_EQ_INT(ow_col_atan2_fixed(-5, 0), -0x400);
    OW_ASSERT_EQ_INT(ow_col_atan2_fixed(0, 5), 0);
    OW_ASSERT_EQ_INT(ow_col_atan2_fixed(0, -5), 0x800);
    OW_ASSERT_EQ_INT(ow_col_atan2_fixed(1, 2), 301);
    OW_ASSERT_EQ_INT(ow_col_atan2_fixed(-1, -2), 301 - 0x800);
    OW_ASSERT_EQ_INT(ow_col_atan2_fixed(1, 1), 0x400 - 511);
    OW_ASSERT_EQ_INT(ow_col_atan2_fixed(2, 1), 0x400 - 301);
}

static void test_hierarchy_probe_margin(void)
{
    const int32_t above[3] = {-32, 15, 5}, across[3] = {32, 15, 5};
    const int32_t left[3] = {-4, 5, 5}, right[3] = {32, 5, 5};
    uint8_t raw[0x20 + 0x70] = {0};
    ow_dpc_scene scene = {0};
    ow_col_ray_result ray;

    /* A type-1 sphere around the six-plane box from test_heightfield.c.
     * The root starts at offset zero and its only child starts at 0x20. */
    scene.raw_data = raw;
    scene.raw_size = sizeof(raw);
    raw[0] = 1u;
    wr_le32s(raw + 0x04u, 5);
    wr_le32s(raw + 0x08u, 5);
    wr_le32s(raw + 0x0Cu, 5);
    wr_le32s(raw + 0x10u, 9);
    raw[0x14u] = 1u;
    wr_le32(raw + 0x18u, 0x20u);
    write_op8_aabb(raw, 0x20u, -1, 0, 10, 0, 10, 0, 10);

    /* The segment clears the sphere by 1 and the box by 5. At margin 4
     * it passes the sphere test but still misses the box. */
    OW_ASSERT_EQ_INT(ow_col_hierarchy_probe(&scene, above, across, 1, 0, &ray), 0);
    OW_ASSERT_EQ_INT(ow_col_hierarchy_probe(&scene, above, across, 1, 4, &ray), 0);
    OW_ASSERT_EQ_INT(ow_col_hierarchy_probe(&scene, above, across, 1, 5, &ray), 1);
    OW_ASSERT_EQ_INT(ray.hit, 1);
    OW_ASSERT_EQ_INT(ray.hit_dist, 27);
    OW_ASSERT_EQ_INT(ray.hit_pos[0], -5);
    OW_ASSERT_EQ_INT(ray.hit_pos[1], 15);
    OW_ASSERT_EQ_INT(ray.hit_pos[2], 5);
    OW_ASSERT_EQ_INT(ray.normal[0], 4096);
    OW_ASSERT_EQ_INT(ray.normal[1], 0);
    OW_ASSERT_EQ_INT(ray.normal[2], 0);

    /* Starting inside the expanded box leaves no entry face. */
    OW_ASSERT_EQ_INT(ow_col_hierarchy_probe(&scene, left, right, 1, 0, &ray), 1);
    OW_ASSERT_EQ_INT(ray.hit_pos[0], 0);
    OW_ASSERT_EQ_INT(ray.hit_dist, 4);
    OW_ASSERT_EQ_INT(ow_col_hierarchy_probe(&scene, left, right, 1, 5, &ray), 0);
    OW_ASSERT_EQ_INT(ray.hit, 0);
}

static void test_hierarchy_collide_unit(void)
{
    /* 1. Build a raw binary DCPM (ver 0x43) containing:
     *    - root[0] (op=1, sid=1, flags=2 render-hidden ONLY -> MUST STILL COLLIDE!):
     *      - child 0: op=8 solid floor slab [-1000..1000] x [-1000..1000] x [0..1000] (type=-1)
     *      - child 1: op=8 CSG cutout (type=-2) [-200..200] x [-200..200] x [500..1200]
     *      - child 2: op=9 switch (sid=4901, cnt=2, state=1 -> active bridge at x=[2000..3000], z=[0..1000])
     *    - root[1] (op=1, sid=6 volume root):
     *      - child 0: op=13 updraft volume (0x164C) at [4000..5000] x [-500..500] x [0..2000] */
    static const uint32_t k_base = 0x80010000u;
    uint8_t raw[2048];
    ow_dpc_scene scene;
    ow_col_part part;
    ow_col_hit hits[OW_COL_MAX_PROBES];
    ow_col_ray_result ray;
    ow_col_point_query_result pq;
    int16_t zero_ang[3] = { 0, 0, 0 };
    int32_t prev_rot[9];

    const size_t off_roots   = 0x020u; /* count=2, root0, root1 */
    const size_t off_root0   = 0x040u; /* op=1, sid=1, 3 kids */
    const size_t off_hid_br  = 0x068u; /* op=1, flags=2 (render-hidden ONLY -> MUST collide!) */
    const size_t off_floor   = 0x090u; /* op=8 solid slab */
    const size_t off_cutout  = 0x110u; /* op=8 type=-2 cutout */
    const size_t off_sw      = 0x190u; /* op=9 switch (2 states) */
    const size_t off_sw_off  = 0x1C0u; /* op=1 empty disabled branch */
    const size_t off_bridge  = 0x1F0u; /* op=8 solid bridge */
    const size_t off_root1   = 0x270u; /* op=1, sid=6 volume root */
    const size_t off_vol     = 0x2A0u; /* op=13 updraft 0x164C */

    memset(raw, 0, sizeof(raw));
    memcpy(raw, "DCPM", 4u);
    wr_le32(raw + 0x04u, 0x43u);
    wr_le32(raw + 0x0Cu, k_base);
    wr_le32(raw + 0x10u, 5u); /* root_shift = 5 */
    wr_le32(raw + 0x14u, k_base + (uint32_t)off_roots);

    wr_le32(raw + off_roots + 0u, 2u);
    wr_le32(raw + off_roots + 4u, k_base + (uint32_t)off_root0);
    wr_le32(raw + off_roots + 8u, k_base + (uint32_t)off_root1);

    /* root0: op=1, sid=1, radius=0x10000 (> 0xB504 -> bypass) */
    raw[off_root0 + 0u]    = 1u;
    wr_le16(raw + off_root0 + 2u, 1u);
    wr_le32s(raw + off_root0 + 0x10u, 0x10000);
    raw[off_root0 + 0x14u] = 3u;
    raw[off_root0 + 0x15u] = 0u;
    /* LIFO stack pops last-pushed first: push hid_br(floor), bridge-switch, cutout so cutout runs BEFORE floor! */
    wr_le32(raw + off_root0 + 0x18u, k_base + (uint32_t)off_hid_br);
    wr_le32(raw + off_root0 + 0x1Cu, k_base + (uint32_t)off_sw);
    wr_le32(raw + off_root0 + 0x20u, k_base + (uint32_t)off_cutout);

    /* Render-hidden (bit 1) branch wrapping floor slab -> bit 0 is clear, so MUST still collide! */
    raw[off_hid_br + 0u]    = 1u;
    wr_le32s(raw + off_hid_br + 0x10u, 0x10000);
    raw[off_hid_br + 0x14u] = 1u;
    raw[off_hid_br + 0x15u] = 2u;
    wr_le32(raw + off_hid_br + 0x18u, k_base + (uint32_t)off_floor);

    write_op8_aabb(raw, off_floor,  -1, -1000, 1000, -1000, 1000, 0, 1000);
    write_op8_aabb(raw, off_cutout, -2,  -200,  200,  -200,  200, 500, 1200);

    /* Switch node (op=9, sid=4901, cnt=2, initial state=1 -> bridge active) */
    raw[off_sw + 0u] = 9u;
    wr_le16(raw + off_sw + 2u, 4901u);
    wr_le16(raw + off_sw + 4u, 0u);
    raw[off_sw + 6u] = 2u;
    raw[off_sw + 7u] = 1u;
    wr_le32(raw + off_sw + 0x10u, k_base + (uint32_t)off_sw_off);
    wr_le32(raw + off_sw + 0x14u, k_base + (uint32_t)off_bridge);

    raw[off_sw_off + 0u] = 1u;
    raw[off_sw_off + 0x15u] = 1u; /* bit 0 = collision disabled */
    write_op8_aabb(raw, off_bridge, -1, 2000, 3000, -500, 500, 0, 1000);

    /* Volume root (sid=6) -> op=13 updraft 0x164C */
    raw[off_root1 + 0u] = 1u;
    wr_le16(raw + off_root1 + 2u, 6u);
    wr_le32s(raw + off_root1 + 0x10u, 0x10000);
    raw[off_root1 + 0x14u] = 1u;
    wr_le32(raw + off_root1 + 0x18u, k_base + (uint32_t)off_vol);

    write_op8_aabb(raw, off_vol, 0, 4000, 5000, -500, 500, 0, 2000);
    raw[off_vol + 0u] = 13u;
    wr_le16(raw + off_vol + 2u, 0x164Cu);
    raw[off_vol + 4u] = 6u;

    OW_ASSERT_EQ_INT(ow_dpc_parse(raw, sizeof(raw), NULL, &scene), 0);
    OW_ASSERT(scene.raw_data != NULL);
    OW_ASSERT_EQ_U32(scene.root_offset, (uint32_t)off_root0);
    OW_ASSERT_EQ_U32(scene.volume_root_count, 1u);
    OW_ASSERT_EQ_U32(scene.volume_roots[0], (uint32_t)off_root1);

    ow_col_angles_to_matrix(zero_ang, prev_rot);

    /* Projectile contacts use the new endpoint first and inherit the
     * enclosing ID. A geometric ray would report the plane at 1000. */
    {
        int32_t before[3] = {500, 0, 1090}, after[3] = {500, 0, 984};
        ow_proj_world_hit hit;
        OW_ASSERT_EQ_INT(ow_proj_world_ray_test(&scene, NULL, before, after, &hit), 1);
        OW_ASSERT_EQ_INT(hit.oid, 1);
        OW_ASSERT_EQ_INT(hit.pos[2], 984);
        /* Positive X and negative Z offsets from the midpoint. The
         * 4095 diagonal takes one unit off X but leaves Z unchanged. */
        after[0] = 628;
        OW_ASSERT_EQ_INT(ow_proj_world_ray_test(&scene, NULL, before, after, &hit), 1);
        OW_ASSERT_EQ_INT(hit.pos[0], 627);
        OW_ASSERT_EQ_INT(hit.pos[2], 984);
        after[0] = before[0];
        after[2] = 1050;
        OW_ASSERT_EQ_INT(ow_proj_world_ray_test(&scene, NULL, before, after, &hit), 0);
    }

    /* 1a. Feet probe (0,0,-96) at (500, 0, 1080) -> probe Z=984 penetrates floor top Z=1000 by 16 */
    {
        int32_t cur_pos[3]  = { 500, 0, 1080 };
        int32_t prev_pos[3] = { 500, 0, 1120 };
        int32_t push[3];
        ow_col_setup_player_part(&part, cur_pos, zero_ang, 0);
        ow_col_part_collide_world(&scene, &part, prev_rot, prev_pos, 1, hits);
        OW_ASSERT_EQ_INT(hits[4].hit, 1);
        OW_ASSERT_EQ_INT(hits[4].normal[2], -4096);
        OW_ASSERT_EQ_INT(hits[4].depth, 16);
        ow_col_collide_push_vec(&hits[4], push);
        OW_ASSERT_EQ_INT(push[2], 16);
    }

    /* 1b. Same height inside cutout [-200..200] -> cutout suppresses floor hit and resets to 0! */
    {
        int32_t cur_pos[3]  = { 0, 0, 1080 };
        int32_t prev_pos[3] = { 0, 0, 1120 };
        ow_col_setup_player_part(&part, cur_pos, zero_ang, 0);
        ow_col_part_collide_world(&scene, &part, prev_rot, prev_pos, 1, hits);
        OW_ASSERT_EQ_INT(hits[4].hit, 0);
    }

    /* 1c. Downward hierarchy_raycast hits opcode-8 floor top face at Z=1000 with normal -4096 */
    {
        int32_t p_hi[3] = { 500, 0, 1200 };
        int32_t p_lo[3] = { 500, 0, 600 };
        OW_ASSERT_EQ_INT(ow_col_hierarchy_raycast(&scene, p_hi, p_lo, 0, &ray), 1);
        OW_ASSERT_EQ_INT(ray.hit, 1);
        OW_ASSERT_EQ_INT(ray.normal[2], -4096);
        OW_ASSERT(abs(ray.hit_pos[2] - 1000) <= 2);
    }

    /* 1d. Live switch toggle via ow_dpc_set_switch_state turns bridge collision OFF then ON */
    {
        int32_t p_hi[3] = { 2500, 0, 1200 };
        int32_t p_lo[3] = { 2500, 0, 600 };
        OW_ASSERT_EQ_INT(ow_col_hierarchy_raycast(&scene, p_hi, p_lo, 0, &ray), 1);
        ow_dpc_set_switch_state(&scene, 0u, 0u);
        OW_ASSERT_EQ_INT(ow_col_hierarchy_raycast(&scene, p_hi, p_lo, 0, &ray), 0);
        ow_dpc_set_switch_state(&scene, 0u, 1u);
        OW_ASSERT_EQ_INT(ow_col_hierarchy_raycast(&scene, p_hi, p_lo, 0, &ray), 1);
    }

    /* 1e. world_point_query (0x4E32A0) detects opcode-13 updraft (0x164C) under sid=6 root */
    {
        int32_t inside[3]  = { 4500, 0, 1000 };
        int32_t outside[3] = { 500, 0, 1000 };
        ow_col_world_point_query(&scene, inside, &pq);
        OW_ASSERT_EQ_U32(pq.count, 1u);
        OW_ASSERT_EQ_INT(pq.tags[0], 0x164C);
        ow_col_world_point_query(&scene, outside, &pq);
        OW_ASSERT_EQ_U32(pq.count, 0u);
    }

    /* 1f. Opcode-5 90-deg Z-rotation + Opcode-12 scale shift (5->3) + Opcode-11 zone */
    {
        uint8_t raw2[1024];
        ow_dpc_scene sc2;
        const size_t o_roots = 0x020u;
        const size_t o_r0    = 0x040u; /* op=1 sid=1 -> op=11 zone */
        const size_t o_zone  = 0x068u; /* op=11 zone -> inside op=12 scale */
        const size_t o_zvol  = 0x080u; /* zone volume box [-5000..5000]^3 */
        const size_t o_scl   = 0x0F0u; /* op=12 scale shift=3 -> op=5 rot */
        const size_t o_rot   = 0x100u; /* op=5 90-deg Z rot + translate (100,0,0) in shift-3 */
        const size_t o_wall  = 0x150u; /* op=8 wall local [-50..50] x [-50..50] x [0..100] */

        memset(raw2, 0, sizeof(raw2));
        memcpy(raw2, "DCPM", 4u);
        wr_le32(raw2 + 0x04u, 0x43u);
        wr_le32(raw2 + 0x0Cu, k_base);
        wr_le32(raw2 + 0x10u, 5u);
        wr_le32(raw2 + 0x14u, k_base + (uint32_t)o_roots);

        wr_le32(raw2 + o_roots + 0u, 1u);
        wr_le32(raw2 + o_roots + 4u, k_base + (uint32_t)o_r0);

        raw2[o_r0 + 0u] = 1u;
        wr_le16(raw2 + o_r0 + 2u, 1u);
        wr_le32s(raw2 + o_r0 + 0x10u, 0x10000);
        raw2[o_r0 + 0x14u] = 1u;
        wr_le32(raw2 + o_r0 + 0x18u, k_base + (uint32_t)o_zone);

        /* op=11 zone: 1 volume at +0x10; inside child (+0x0C) = o_scl */
        raw2[o_zone + 0u] = 11u;
        raw2[o_zone + 6u] = 1u;
        wr_le32(raw2 + o_zone + 0x0Cu, k_base + (uint32_t)o_scl);
        wr_le32(raw2 + o_zone + 0x10u, k_base + (uint32_t)o_zvol);

        /* Zone half-space volume (nplanes at +0, mat0 at +4, d0 at +0x28, mat1 at +0x34, d1 at +0x58) */
        raw2[o_zvol + 0u] = 6u;
        wr_le32s(raw2 + o_zvol + 0x04u,  4096); wr_le32s(raw2 + o_zvol + 0x28u, 5000);
        wr_le32s(raw2 + o_zvol + 0x10u, -4096); wr_le32s(raw2 + o_zvol + 0x2Cu, 5000);
        wr_le32s(raw2 + o_zvol + 0x20u,  4096); wr_le32s(raw2 + o_zvol + 0x30u, 5000);
        wr_le32s(raw2 + o_zvol + 0x38u, -4096); wr_le32s(raw2 + o_zvol + 0x58u, 5000);
        wr_le32s(raw2 + o_zvol + 0x48u,  4096); wr_le32s(raw2 + o_zvol + 0x5Cu, 5000);
        wr_le32s(raw2 + o_zvol + 0x54u, -4096); wr_le32s(raw2 + o_zvol + 0x60u, 5000);

        /* op=12 scale shift=3 (divides world coords by 4; multiplies depths by 4) */
        raw2[o_scl + 0u] = 12u;
        wr_le16(raw2 + o_scl + 4u, 3u);
        wr_le16(raw2 + o_scl + 6u, 1u);
        wr_le32(raw2 + o_scl + 8u, k_base + (uint32_t)o_rot);

        /* op=5 rotation: 90 deg about Z (row0=(0,4096,0), row1=(-4096,0,0), row2=(0,0,4096)), tx=(100,0,0) */
        raw2[o_rot + 0u] = 5u;
        wr_le32s(raw2 + o_rot + 0x08u,  4096);
        wr_le32s(raw2 + o_rot + 0x10u, -4096);
        wr_le32s(raw2 + o_rot + 0x24u,  4096);
        wr_le32s(raw2 + o_rot + 0x28u,  100); /* world X = 400 */
        raw2[o_rot + 0x36u] = 1u;
        wr_le32(raw2 + o_rot + 0x38u, k_base + (uint32_t)o_wall);

        /* Local box [-50..50] x [-50..50] x [0..100] in shift-3 => world Z=[0..400] centered at X=400 */
        write_op8_aabb(raw2, o_wall, -1, -50, 50, -50, 50, 0, 100);

        OW_ASSERT_EQ_INT(ow_dpc_parse(raw2, sizeof(raw2), NULL, &sc2), 0);
        {
            /* World probe at (400, 0, 480) -> feet probe (0,0,-96) at Z=384 -> penetrates Z=400 by 16! */
            int32_t cur_pos[3]  = { 400, 0, 480 };
            int32_t prev_pos[3] = { 400, 0, 520 };
            ow_col_setup_player_part(&part, cur_pos, zero_ang, 0);
            ow_col_part_collide_world(&sc2, &part, prev_rot, prev_pos, 1, hits);
            OW_ASSERT_EQ_INT(hits[4].hit, 1);
            OW_ASSERT_EQ_INT(hits[4].normal[2], -4096);
            OW_ASSERT_EQ_INT(hits[4].depth, 16);

            /* Raycast downward at (400, 0) hits Z=400 */
            {
                int32_t p_hi[3] = { 400, 0, 600 };
                int32_t p_lo[3] = { 400, 0, 200 };
                OW_ASSERT_EQ_INT(ow_col_hierarchy_raycast(&sc2, p_hi, p_lo, 0, &ray), 1);
                OW_ASSERT_EQ_INT(ray.normal[2], -4096);
                OW_ASSERT(abs(ray.hit_pos[2] - 400) <= 4);
            }
        }
        ow_dpc_free(&sc2);
    }

    /* 2. Ramps regression (ANUB05 -44288 bug): group[0x1D]==0 with no matching ramp MUST NOT hit */
    {
        ow_ramps_world rw;
        ow_col_ramp_ground rg;
        int32_t qpos[3] = { 500, 500, 1000 };
        int32_t dummy_z = 0;
        memset(&rw, 0, sizeof(rw));
        rw.loaded      = 1;
        rw.group_count = 1u;
        rw.ramp_count  = 1u;
        wr_le32s(rw.groups + 0x08u, -12384); /* group.z */
        wr_le32s(rw.groups + 0x0Cu, 2000);
        wr_le32s(rw.groups + 0x10u, 2000);
        rw.groups[0x1Du] = 0u; /* hollow group, no solid base floor */
        /* Ramp 0 far away at (9000, 9000) so it does not match (500, 500) */
        wr_le16(rw.ramps + 2u, 100u);
        wr_le16(rw.ramps + 4u, 100u);
        wr_le16(rw.ramps + 8u, 4096u);
        wr_le32s(rw.ramps + 0x20u, 9000);
        wr_le32s(rw.ramps + 0x24u, 9000);

        OW_ASSERT_EQ_INT(ow_col_ramps_ground_at(&rw, qpos, qpos, &rg), 0);
        OW_ASSERT_EQ_INT(rg.found, 0);
        OW_ASSERT_EQ_INT(ow_ramps_ground_at(&rw, 500, 500, 1000, &dummy_z), 0);
    }

    /* 3. mission_start == 2 ("Glider Wing", 0x482FA4/0x42EB52/0x42EDAC) deploys glider at spawn
     *    and recovers from idle stall via nose-down pitch instead of falling straight down */
    {
        ow_mis_mission *mis = (ow_mis_mission *)calloc(1u, sizeof(ow_mis_mission));
        ow_sim *sim = (ow_sim *)calloc(1u, sizeof(ow_sim));
        int f;
        OW_ASSERT(mis != NULL && sim != NULL);
        init_empty_mission(mis);
        mis->mission_start        = 2;
        mis->suit                 = 1; /* Scout (has glider) */
        mis->units[0].world_pos[2] = 50000;
        ow_sim_init(sim);
        OW_ASSERT_EQ_INT(ow_sim_load(sim, "glider_start_test", mis, NULL, NULL, 42u), 0);
        OW_ASSERT_EQ_INT(sim->player.combat.glider_active, 1);
        OW_ASSERT(fabsf(sim->player.combat.glider_speed - 752.0f) < 1.0f);
        for (f = 0; f < 450; f++) {
            ow_sim_step(sim, 33u);
        }
        OW_ASSERT_EQ_INT(sim->player.combat.glider_active, 1);
        OW_ASSERT_EQ_INT(sim->player.combat.glider_stalled, 0);
        OW_ASSERT(sim->player.pitch_deg < -10.0f);
        OW_ASSERT(sim->player.vel[2] > -1500.0f);
        /* Authentic 0x428980 + 0x42BBCC: glider decelerates from 752->176, stalls nose-down
         * (~-18 deg), recovers to > 560, and cruises > 10000 units forward by frame 450. */
        OW_ASSERT(sim->player.pos[1] > 10000);
        ow_sim_destroy(sim);
        free(mis);
        free(sim);
    }

    /* 4. Render-hidden (flags & 2) sid==6 op=13 volume: ow_dpc_parse skips flags & 2
     *    for rendering (scene.volume_count == 0, scene.volume_root_count == 1), yet BOTH
     *    ow_ai_step (hazard check) AND ow_sim trigger kind=1 param=5 MUST still detect it. */
    {
        uint8_t raw_hid[1024];
        ow_dpc_scene sc_hid;
        ow_mis_mission *mis = (ow_mis_mission *)calloc(1u, sizeof(ow_mis_mission));
        ow_sim *sim = (ow_sim *)calloc(1u, sizeof(ow_sim));
        size_t o_roots = 0x20u;
        size_t o_r_ter = 0x40u;
        size_t o_floor = 0x80u;
        size_t o_r_vol = 0x180u;
        size_t o_lava  = 0x1C0u;
        int32_t hp_before;

        OW_ASSERT(mis != NULL && sim != NULL);
        memset(raw_hid, 0, sizeof(raw_hid));
        memcpy(raw_hid, "DCPM", 4u);
        wr_le32(raw_hid + 0x04u, 0x43u);
        wr_le32(raw_hid + 0x0Cu, k_base);
        wr_le32(raw_hid + 0x10u, 5u);
        wr_le32(raw_hid + 0x14u, k_base + (uint32_t)o_roots);

        wr_le32(raw_hid + o_roots + 0u, 2u);
        wr_le32(raw_hid + o_roots + 4u, k_base + (uint32_t)o_r_ter);
        wr_le32(raw_hid + o_roots + 8u, k_base + (uint32_t)o_r_vol);

        /* Terrain root (sid=1) with solid floor slab [-1000..1000]^2, Z=[0..1000] */
        raw_hid[o_r_ter + 0u] = 1u;
        wr_le16(raw_hid + o_r_ter + 2u, 1u);
        wr_le32s(raw_hid + o_r_ter + 0x10u, 0x10000);
        raw_hid[o_r_ter + 0x14u] = 1u;
        wr_le32(raw_hid + o_r_ter + 0x18u, k_base + (uint32_t)o_floor);
        write_op8_aabb(raw_hid, o_floor, -1, -1000, 1000, -1000, 1000, 0, 1000);

        /* Render-hidden (flags & 2) volume root (sid=6) -> op=13 LAVA (0x1647, inst=3) */
        raw_hid[o_r_vol + 0u] = 1u;
        wr_le16(raw_hid + o_r_vol + 2u, 6u);
        wr_le32s(raw_hid + o_r_vol + 0x10u, 0x10000);
        raw_hid[o_r_vol + 0x14u] = 1u;
        raw_hid[o_r_vol + 0x15u] = 2u; /* bit 1: render-hidden */
        wr_le32(raw_hid + o_r_vol + 0x18u, k_base + (uint32_t)o_lava);

        write_op8_aabb(raw_hid, o_lava, 0, -500, 500, -500, 500, 800, 1600);
        raw_hid[o_lava + 0u] = 13u;
        wr_le16(raw_hid + o_lava + 2u, OW_VOL_LAVA);
        raw_hid[o_lava + 4u] = 6u;
        raw_hid[o_lava + 5u] = 3u;

        OW_ASSERT_EQ_INT(ow_dpc_parse(raw_hid, sizeof(raw_hid), NULL, &sc_hid), 0);
        OW_ASSERT_EQ_U32(sc_hid.volume_count, 0u);
        OW_ASSERT_EQ_U32(sc_hid.volume_root_count, 1u);

        init_empty_mission(mis);
        mis->units[0].world_pos[0] = 0;
        mis->units[0].world_pos[1] = 0;
        mis->units[0].world_pos[2] = 1000; /* +96 clearance -> 1096, inside lava [800..1600] */
        /* Trigger 0: Unit 0 touches volume (kind=1, param1=5, sid=OW_VOL_LAVA, inst=3) -> set flag 0 */
        mis->flag_count    = 1u;
        mis->trigger_count = 1u;
        mis->triggers[0].kind      = 1u;
        mis->triggers[0].params[0] = 0;
        mis->triggers[0].params[1] = 5;
        mis->triggers[0].params[2] = (int32_t)OW_VOL_LAVA;
        mis->triggers[0].params[3] = 3;
        mis->action_count = 1u;
        mis->actions[0].trigger_index = 0;
        mis->actions[0].kind          = 3u; /* Flag */
        mis->actions[0].params[0]     = 0;
        mis->actions[0].params[1]     = 3;  /* Set flag */

        ow_sim_init(sim);
        OW_ASSERT_EQ_INT(ow_sim_load(sim, "hidden_vol_test", mis, &sc_hid, NULL, 42u), 0);
        hp_before = sim->player.hp;
        ow_sim_step(sim, 33u);
        OW_ASSERT_EQ_INT(sim->player.combat.in_hazard_volume, (int)OW_VOL_LAVA);
        OW_ASSERT(sim->player.hp < hp_before);
        OW_ASSERT_EQ_INT(sim->trigger_fired[0], 1);
        OW_ASSERT_EQ_INT(sim->flags[0], 1);

        ow_sim_destroy(sim);
        free(mis);
        free(sim);
    }

    /* 5. Stable door_touch identity via node_offsets across overlapping & adjacent door volumes,
     *    plus Effect 1 destroying switches and live-syncing raw DPC op=9 state bytes. */
    {
        uint8_t raw_door[1536];
        ow_dpc_scene sc_door;
        ow_mis_mission *mis = (ow_mis_mission *)calloc(1u, sizeof(ow_mis_mission));
        ow_sim *sim = (ow_sim *)calloc(1u, sizeof(ow_sim));
        size_t o_roots  = 0x20u;
        size_t o_r_ter  = 0x40u;
        size_t o_sw1    = 0x80u;
        size_t o_sw2    = 0xB0u;
        size_t o_sw_off = 0xE0u;
        size_t o_sw_on  = 0x100u;
        size_t o_r_vol  = 0x140u;
        size_t o_fog    = 0x180u;
        size_t o_door1  = 0x240u;
        size_t o_door2  = 0x300u;
        uint32_t sw1_idx = 0u, sw2_idx = 1u;

        OW_ASSERT(mis != NULL && sim != NULL);
        memset(raw_door, 0, sizeof(raw_door));
        memcpy(raw_door, "DCPM", 4u);
        wr_le32(raw_door + 0x04u, 0x43u);
        wr_le32(raw_door + 0x0Cu, k_base);
        wr_le32(raw_door + 0x10u, 5u);
        wr_le32(raw_door + 0x14u, k_base + (uint32_t)o_roots);

        wr_le32(raw_door + o_roots + 0u, 2u);
        wr_le32(raw_door + o_roots + 4u, k_base + (uint32_t)o_r_ter);
        wr_le32(raw_door + o_roots + 8u, k_base + (uint32_t)o_r_vol);

        /* Terrain root (sid=1) holding two op=9 switches: DOOR_A inst=1 and inst=2 */
        raw_door[o_r_ter + 0u] = 1u;
        wr_le16(raw_door + o_r_ter + 2u, 1u);
        wr_le32s(raw_door + o_r_ter + 0x10u, 0x10000);
        raw_door[o_r_ter + 0x14u] = 2u;
        wr_le32(raw_door + o_r_ter + 0x18u, k_base + (uint32_t)o_sw1);
        wr_le32(raw_door + o_r_ter + 0x1Cu, k_base + (uint32_t)o_sw2);

        raw_door[o_sw1 + 0u] = 9u;
        wr_le16(raw_door + o_sw1 + 2u, OW_SW_DOOR_A);
        wr_le16(raw_door + o_sw1 + 4u, 1u);
        raw_door[o_sw1 + 6u] = 2u;
        raw_door[o_sw1 + 7u] = 0u;
        wr_le32(raw_door + o_sw1 + 0x10u, k_base + (uint32_t)o_sw_off);
        wr_le32(raw_door + o_sw1 + 0x14u, k_base + (uint32_t)o_sw_on);

        raw_door[o_sw2 + 0u] = 9u;
        wr_le16(raw_door + o_sw2 + 2u, OW_SW_DOOR_A);
        wr_le16(raw_door + o_sw2 + 4u, 2u);
        raw_door[o_sw2 + 6u] = 2u;
        raw_door[o_sw2 + 7u] = 0u;
        wr_le32(raw_door + o_sw2 + 0x10u, k_base + (uint32_t)o_sw_off);
        wr_le32(raw_door + o_sw2 + 0x14u, k_base + (uint32_t)o_sw_on);

        raw_door[o_sw_off + 0u] = 1u;
        raw_door[o_sw_off + 0x15u] = 1u;
        raw_door[o_sw_on + 0u] = 1u;
        raw_door[o_sw_on + 0x15u] = 1u;

        /* Volume root (sid=6): LIFO pops last-pushed first -> Fog checked BEFORE Door1 */
        raw_door[o_r_vol + 0u] = 1u;
        wr_le16(raw_door + o_r_vol + 2u, 6u);
        wr_le32s(raw_door + o_r_vol + 0x10u, 0x10000);
        raw_door[o_r_vol + 0x14u] = 3u;
        wr_le32(raw_door + o_r_vol + 0x18u, k_base + (uint32_t)o_door2);
        wr_le32(raw_door + o_r_vol + 0x1Cu, k_base + (uint32_t)o_door1);
        wr_le32(raw_door + o_r_vol + 0x20u, k_base + (uint32_t)o_fog);

        write_op8_aabb(raw_door, o_fog,   0,    0,  100, -100, 100, -100, 200);
        raw_door[o_fog + 0u] = 13u;
        wr_le16(raw_door + o_fog + 2u, OW_VOL_FOG);
        raw_door[o_fog + 4u] = 6u;

        write_op8_aabb(raw_door, o_door1, 0, -200,  100, -100, 100, -100, 200);
        raw_door[o_door1 + 0u] = 13u;
        wr_le16(raw_door + o_door1 + 2u, OW_SW_DOOR_A);
        raw_door[o_door1 + 4u] = 6u;
        raw_door[o_door1 + 5u] = 1u;

        write_op8_aabb(raw_door, o_door2, 0,  101,  300, -100, 100, -100, 200);
        raw_door[o_door2 + 0u] = 13u;
        wr_le16(raw_door + o_door2 + 2u, OW_SW_DOOR_A);
        raw_door[o_door2 + 4u] = 6u;
        raw_door[o_door2 + 5u] = 2u;

        OW_ASSERT_EQ_INT(ow_dpc_parse(raw_door, sizeof(raw_door), NULL, &sc_door), 0);
        OW_ASSERT_EQ_U32(sc_door.switch_count, 2u);

        init_empty_mission(mis);
        ow_sim_init(sim);
        OW_ASSERT_EQ_INT(ow_sim_load(sim, "door_touch_test", mis, &sc_door, NULL, 42u), 0);
        if (sim->dpc.switches[0].instance == 2u) {
            sw1_idx = 1u;
            sw2_idx = 0u;
        }

        /* Tick 1: inside Door 1 only (vi=0 -> Door 1): toggles sw1 0 -> 1 */
        sim->player.pos[0] = -150; sim->player.pos[1] = 0; sim->player.pos[2] = 50;
        (void)ow_ai_check_player_volumes(sim, sim->local_player_slot, 33u);
        OW_ASSERT_EQ_U32(sim->dpc.switches[sw1_idx].state, 1u);
        OW_ASSERT_EQ_U32(sim->dpc.switches[sw2_idx].state, 0u);

        /* Tick 2: still inside Door 1 AND now also inside Fog (vi=0 Fog, vi=1 Door 1):
         * sw1 MUST stay 1 (must not re-toggle because dynamic ordinal vi shifted!) */
        sim->player.pos[0] = 50; sim->player.pos[1] = 0; sim->player.pos[2] = 50;
        (void)ow_ai_check_player_volumes(sim, sim->local_player_slot, 33u);
        OW_ASSERT_EQ_U32(sim->dpc.switches[sw1_idx].state, 1u);
        OW_ASSERT_EQ_U32(sim->dpc.switches[sw2_idx].state, 0u);

        /* Tick 3: step directly into adjacent Door 2 with zero gap ticks (vi=0 Door 2):
         * sw2 MUST toggle 0 -> 1 while sw1 stays 1! */
        sim->player.pos[0] = 150; sim->player.pos[1] = 0; sim->player.pos[2] = 50;
        (void)ow_ai_check_player_volumes(sim, sim->local_player_slot, 33u);
        OW_ASSERT_EQ_U32(sim->dpc.switches[sw1_idx].state, 1u);
        OW_ASSERT_EQ_U32(sim->dpc.switches[sw2_idx].state, 1u);

        /* Effect 1 is destroy_all_structures (0x427FF8): it destroys the
         * structure records and fells the 0xFA5 list; door switches are
         * neither, so it leaves them as they are */
        ow_dpc_set_switch_state(&sim->dpc, sw1_idx, 0u);
        ow_dpc_set_switch_state(&sim->dpc, sw2_idx, 0u);
        sim->mission.trigger_count = 1u;
        sim->mission.triggers[0].kind      = 5u; /* Time == 0 */
        sim->mission.triggers[0].params[0] = 0;
        sim->mission.action_count = 1u;
        sim->mission.actions[0].trigger_index = 0;
        sim->mission.actions[0].kind          = 0u; /* Multi-Media Effect 1 */
        sim->mission.actions[0].params[0]     = 1;
        sim->mission.actions[0].params[1]     = 2;
        {
            int sf;
            /* 0x4843FC 1-second timer fires kind=5 Time==0 on first 1.0s pulse (31 frames @ 33ms) */
            for (sf = 0; sf < 31; sf++) {
                ow_sim_step(sim, 33u);
            }
        }
        OW_ASSERT(sim->trigger_fire_count[0] >= 1u);
        OW_ASSERT_EQ_INT(sim->structures.count, 0);
        OW_ASSERT_EQ_INT(sim->dpc.switches[sw1_idx].destroyed, 0);
        OW_ASSERT_EQ_INT(sim->dpc.switches[sw2_idx].destroyed, 0);
        OW_ASSERT_EQ_U32(sim->dpc.switches[sw1_idx].state, 0u);
        OW_ASSERT_EQ_U32(sim->dpc.switches[sw2_idx].state, 0u);
        OW_ASSERT_EQ_U32(sim->dpc.raw_data[sim->dpc.switches[sw1_idx].node_offset + 7u], 0u);
        OW_ASSERT_EQ_U32(sim->dpc.raw_data[sim->dpc.switches[sw2_idx].node_offset + 7u], 0u);

        ow_sim_destroy(sim);
        free(mis);
        free(sim);
    }

    ow_dpc_free(&scene);
}

/* ---------------------------------------------------------------------------
 * Test 7: Real GOG Campaign, Briefings & ALL 40 MISSIONS Verification Suite
 * --------------------------------------------------------------------------- */

typedef struct mission_audit_stats {
    uint32_t missions_ok;
    uint32_t idle_900_ok;
    uint32_t total_units_moved;
    uint32_t total_lod9_active;
    uint32_t total_targets_acquired;
    uint32_t total_raycast_hits;
} mission_audit_stats;

static int str_eq_ci(const char *a, const char *b)
{
    while (*a && *b) {
        char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a + 32) : *a;
        char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b + 32) : *b;
        if (ca != cb) return 0;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

static void verify_one_real_mission(ow_game *game, const char *name,
                                    const char *extra_path, uint32_t seed,
                                    int check_idle_900,
                                    mission_audit_stats *stats)
{
    const ow_sim *sim;
    int32_t init_pos[OW_MIS_MAX_UNITS][3];
    uint32_t ucnt, i;
    char hash1[OW_SHA256_HEX_SIZE], hash2[OW_SHA256_HEX_SIZE];
    int f;
    uint32_t lod_mat = 0u, moved = 0u, targeted = 0u;

    OW_ASSERT_EQ_INT(ow_game_load_mission(game, name, extra_path, seed), 0);
    sim = ow_game_sim_const(game);
    OW_ASSERT_EQ_SIZE(sim->mission.trailing_bytes, 0u);
    OW_ASSERT(sim->loaded);

    ucnt = sim->unit_count;
    if (ucnt > OW_MIS_MAX_UNITS) ucnt = OW_MIS_MAX_UNITS;
    for (i = 0u; i < ucnt; i++) {
        init_pos[i][0] = sim->units[i].pos[0];
        init_pos[i][1] = sim->units[i].pos[1];
        init_pos[i][2] = sim->units[i].pos[2];
    }

    /* Downward world raycast probe above player spawn must be finite and safe */
    {
        ow_ray_hit rh = ow_raycast_world(sim->has_dpc ? &sim->dpc : NULL,
                                         sim->ramps.loaded ? &sim->ramps : NULL,
                                         (float)sim->player.pos[0],
                                         (float)sim->player.pos[1],
                                         (float)sim->player.pos[2] + 500.0f,
                                         0.0f, 0.0f, -1.0f, 10000.0f);
        OW_ASSERT(isfinite(rh.dist));
        OW_ASSERT(isfinite(rh.pos[0]) && isfinite(rh.pos[1]) && isfinite(rh.pos[2]));
        if (rh.hit) {
            stats->total_raycast_hits++;
        }
    }

    /* Step 60 deterministic frames (dt_ms = 33) */
    for (f = 0; f < 60; f++) {
        OW_ASSERT_EQ_INT(ow_game_step(game, 33u), 0);
    }

    /* Validate zero NaNs/Infs & LOD-9 invariant */
    OW_ASSERT(isfinite(sim->player.yaw_deg) && isfinite(sim->player.pitch_deg));
    OW_ASSERT(isfinite(sim->player.vel[0]) && isfinite(sim->player.vel[1]) && isfinite(sim->player.vel[2]));
    for (i = 0u; i < ucnt; i++) {
        const ow_sim_unit *u = &sim->units[i];
        OW_ASSERT(isfinite(u->yaw_deg));
        OW_ASSERT(isfinite(u->pos_frac[0]) && isfinite(u->pos_frac[1]) && isfinite(u->pos_frac[2]));
        if (u->lod_materialized) lod_mat++;
        if (u->pos[0] != init_pos[i][0] || u->pos[1] != init_pos[i][1] || u->pos[2] != init_pos[i][2]) {
            moved++;
        }
        if (u->target_unit >= 0 || u->target_player >= 0) {
            targeted++;
        }
    }
    OW_ASSERT(lod_mat <= OW_AI_MAX_LOD_SQUADS);
    ow_sim_compute_state_hash(sim, hash1);

    /* Reset with exact same seed, step 60 frames again, assert bit-identical SHA-256! */
    ow_sim_reset(ow_game_sim(game), seed);
    for (f = 0; f < 60; f++) {
        OW_ASSERT_EQ_INT(ow_game_step(game, 33u), 0);
    }
    ow_sim_compute_state_hash(sim, hash2);
    OW_ASSERT_STREQ(hash1, hash2);

    /* Issue #9 regression guard: step ALL 38 retail GOG missions for 900 idle frames
     * (seed=42, dt_ms=33) and verify the player never falls out of the level. */
    if (check_idle_900) {
        int32_t z_bot = sim->mission.bounds[5].value * 32;
        int32_t z_top = sim->mission.bounds[4].value * 32;

        ow_sim_reset(ow_game_sim(game), 42u);
        for (f = 0; f < 900; f++) {
            OW_ASSERT_EQ_INT(ow_game_step(game, 33u), 0);
        }

        OW_ASSERT(isfinite(sim->player.vel[2]));
        /* Must stay inside .MIS Z bounds (when bounded) */
        if (z_top > z_bot) {
            OW_ASSERT(sim->player.pos[2] >= z_bot - 256);
            OW_ASSERT(sim->player.pos[2] <= z_top + 512);
        }
        /* Must stay inside DPC geometry Z bounds (with margin for glider/feet clearance) */
        if (sim->has_dpc && sim->dpc.has_bounds) {
            OW_ASSERT((float)sim->player.pos[2] >= sim->dpc.bounds_min[2] - 1024.0f);
            OW_ASSERT((float)sim->player.pos[2] <= sim->dpc.bounds_max[2] + 4096.0f);
        }
        /* Never in terminal free fall */
        OW_ASSERT(sim->player.vel[2] > -1500.0f);

        if (str_eq_ci(name, "ANUB03") || str_eq_ci(name, "DEAD03") || str_eq_ci(name, "anub3m")) {
            /* Verified mission_start == 2 ("Glider Wing": 0x482FA4 / 0x42EB52 / 0x42EDAC):
             * high-altitude glider drop gliding smoothly inside canyon at frame 900
             * (anub3m MP respawns into glider drop after hitting the canyon killplane). */
            OW_ASSERT_EQ_INT(sim->mission.mission_start, 2);
            OW_ASSERT_EQ_INT(sim->player.combat.glider_active, 1);
            OW_ASSERT(sim->player.hp > 0);
            OW_ASSERT_EQ_INT(sim->mission_result, OW_MISSION_RUNNING);
        } else if (str_eq_ci(name, "Dead04")) {
            /* Grounded on Level-1 op8 floor (~188441); exposed to nearby L1BaddieA fire */
            OW_ASSERT_EQ_INT(sim->player.grounded, 1);
            OW_ASSERT(sim->player.pos[2] >= 188000 && sim->player.pos[2] <= 189000);
        } else {
            /* All other 34 retail missions (including Jug01, oasis6, rag02, ANUB05 —
             * verified alive & running at 900f against real outwars.exe Item 4 traces —
             * plus Dead01, Dead02, JUG02, jug03, OASIS2, oasis7, RAG04, rag05, Rag06,
             * and all 11 MP maps) must be grounded, alive, and running at frame 900! */
            OW_ASSERT_EQ_INT(sim->player.grounded, 1);
            OW_ASSERT(sim->player.hp > 0);
            OW_ASSERT_EQ_INT(sim->mission_result, OW_MISSION_RUNNING);
        }

        /* Explicit regression checks for Issue #9 key missions */
        if (str_eq_ci(name, "ANUB05")) {
            OW_ASSERT(sim->player.pos[2] > -8000 && sim->player.pos[2] < -7000);
        } else if (str_eq_ci(name, "RAG04") || str_eq_ci(name, "Rag06")) {
            OW_ASSERT(sim->player.pos[2] > 62000 && sim->player.pos[2] < 63500);
        } else if (str_eq_ci(name, "Dead02")) {
            OW_ASSERT(sim->player.pos[2] > 2000 && sim->player.pos[2] < 2300);
        }

        stats->idle_900_ok++;
    }

    stats->missions_ok++;
    stats->total_units_moved      += moved;
    stats->total_lod9_active      += lod_mat;
    stats->total_targets_acquired += targeted;
}

static void test_real_gog_campaign_and_all_40_missions(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    const char *fan_dir  = getenv("OW_TEST_FAN_DIR");
    ow_game_config cfg;
    ow_game *game = NULL;
    ow_vfs *vfs = NULL;
    ow_cmp_campaign cmp;
    mission_audit_stats stats;
    uint32_t i;
    char undef_txt[4][256];

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("SKIP test_real_gog_campaign_and_all_40_missions (OW_TEST_GAME_DIR unset)\n");
        return;
    }

    /* 1. Verify exact 26-record outwars.cmp + all 27 SP briefings/accept/debrief/fail texts */
    OW_ASSERT_EQ_INT(ow_vfs_mount(&vfs, game_dir, NULL), OW_VFS_OK);
    OW_ASSERT_EQ_INT(ow_cmp_load_vfs(vfs, NULL, &cmp), 0);
    OW_ASSERT_EQ_U32(cmp.count, 26u);
    OW_ASSERT_STREQ(cmp.records[0].mission_name, "mik01");
    OW_ASSERT_EQ_INT(cmp.records[0].disc_number, 1);
    OW_ASSERT_EQ_INT(cmp.records[0].params[4], 0);
    OW_ASSERT_STREQ(cmp.records[0].movies[0], "mikhal01.avi");
    OW_ASSERT_STREQ(cmp.records[13].mission_name, "rag01");
    OW_ASSERT_EQ_INT(cmp.records[13].disc_number, 2);
    OW_ASSERT_EQ_INT(cmp.records[13].params[4], 3);
    OW_ASSERT_STREQ(cmp.records[21].mission_name, "jug03");
    OW_ASSERT_STREQ(cmp.records[21].movies[0], "jug03_a.avi");
    OW_ASSERT_STREQ(cmp.records[21].movies[1], "jug03_b.avi");
    OW_ASSERT_STREQ(cmp.records[25].mission_name, "dead04");
    OW_ASSERT_EQ_INT(cmp.records[25].params[4], 4);

    /* Load undef*.txt reference strings to ensure every SP mission loads authentic text */
    OW_ASSERT_EQ_INT(ow_campaign_load_briefing(vfs, "undef", OW_BRIEF_MISSION, undef_txt[0], sizeof(undef_txt[0])), 0);
    OW_ASSERT_EQ_INT(ow_campaign_load_briefing(vfs, "undef", OW_BRIEF_ACCEPT,  undef_txt[1], sizeof(undef_txt[1])), 0);
    OW_ASSERT_EQ_INT(ow_campaign_load_briefing(vfs, "undef", OW_BRIEF_DEBRIEF, undef_txt[2], sizeof(undef_txt[2])), 0);
    OW_ASSERT_EQ_INT(ow_campaign_load_briefing(vfs, "undef", OW_BRIEF_FAIL,    undef_txt[3], sizeof(undef_txt[3])), 0);

    for (i = 0u; i <= cmp.count; i++) {
        const char *stem = (i < cmp.count) ? cmp.records[i].mission_name : "ia01";
        int kind;
        for (kind = 0; kind < 4; kind++) {
            char btxt[4096];
            OW_ASSERT_EQ_INT(ow_campaign_load_briefing(vfs, stem, kind, btxt, sizeof(btxt)), 0);
            OW_ASSERT(strlen(btxt) > 10u);
            OW_ASSERT(strcmp(btxt, undef_txt[kind]) != 0);
        }
    }
    ow_vfs_unmount(vfs);
    vfs = NULL;

    /* 2. Boot headless game & verify all 26 campaign + ia01 + 11 MP + 2 fan = 40/40 missions! */
    ow_game_config_defaults(&cfg);
    cfg.game_dir      = game_dir;
    cfg.headless      = 1;
    cfg.offscreen     = 1;
    cfg.enable_audio  = 0;
    cfg.enable_input  = 0;
    cfg.renderer_name = "none";
    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);

    memset(&stats, 0, sizeof(stats));

    /* 26 Campaign SP missions */
    for (i = 0u; i < cmp.count; i++) {
        verify_one_real_mission(game, cmp.records[i].mission_name, NULL, 100u + i, 1, &stats);
        if (ow_test_failures > 0) { ow_game_destroy(game); return; }
    }

    /* 1 Instant Action SP mission (ia01) -> 27 SP total */
    verify_one_real_mission(game, "ia01", NULL, 200u, 1, &stats);
    if (ow_test_failures > 0) { ow_game_destroy(game); return; }

    /* 11 Retail MP missions from outwars.mml -> 38 GOG total */
    OW_ASSERT(ow_game_mml(game) != NULL);
    OW_ASSERT_EQ_U32(ow_game_mml(game)->count, 11u);
    for (i = 0u; i < ow_game_mml(game)->count; i++) {
        verify_one_real_mission(game, ow_game_mml(game)->names[i], NULL, 300u + i, 1, &stats);
        if (ow_test_failures > 0) { ow_game_destroy(game); return; }
    }
    OW_ASSERT_EQ_U32(stats.idle_900_ok, 38u);

    /* 2 Community Fan missions (abyss.mis, anub1-sml.mis) -> 40/40 total! */
    {
        const char *resolved_fan = fan_dir;
        char p_abyss[512], p_anub1[512];
        FILE *probe = NULL;

        if (resolved_fan == NULL || resolved_fan[0] == '\0') {
            static const char *const k_default_fan =
                "/mnt/c/Users/Andrei/Downloads/OpenOutwars-community/owup";
            snprintf(p_abyss, sizeof(p_abyss), "%s/netmisn/abyss.mis", k_default_fan);
            probe = fopen(p_abyss, "rb");
            if (probe != NULL) {
                fclose(probe);
                resolved_fan = k_default_fan;
            }
        }

        if (resolved_fan != NULL && resolved_fan[0] != '\0') {
            snprintf(p_abyss, sizeof(p_abyss), "%s/netmisn/abyss.mis", resolved_fan);
            snprintf(p_anub1, sizeof(p_anub1), "%s/netmisn/anub1-sml.mis", resolved_fan);
            probe = fopen(p_abyss, "rb");
            if (probe != NULL) {
                fclose(probe);
            } else {
                snprintf(p_abyss, sizeof(p_abyss), "%s/abyss.mis", resolved_fan);
                snprintf(p_anub1, sizeof(p_anub1), "%s/anub1-sml.mis", resolved_fan);
            }

            verify_one_real_mission(game, "abyss", p_abyss, 99u, 0, &stats);
            if (ow_test_failures > 0) { ow_game_destroy(game); return; }
            verify_one_real_mission(game, "anub1-sml", p_anub1, 99u, 0, &stats);
            if (ow_test_failures > 0) { ow_game_destroy(game); return; }
            OW_ASSERT_EQ_U32(stats.missions_ok, 40u);
        } else {
            OW_ASSERT_EQ_U32(stats.missions_ok, 38u);
        }
    }

    /* Prove real AI activity & world raycasting occurred across the mission suite */
    OW_ASSERT(stats.total_units_moved > 50u);
    OW_ASSERT(stats.total_lod9_active > 100u);
    OW_ASSERT(stats.total_targets_acquired > 10u);
    OW_ASSERT(stats.total_raycast_hits > 20u);

    printf("  ALL %u/40 REAL MISSIONS VERIFIED (60f replay + %u/38 900f idle sweep): "
           "units_moved=%u lod9_squads=%u targets_acquired=%u raycast_hits=%u\n",
           (unsigned)stats.missions_ok,
           (unsigned)stats.idle_900_ok,
           (unsigned)stats.total_units_moved,
           (unsigned)stats.total_lod9_active,
           (unsigned)stats.total_targets_acquired,
           (unsigned)stats.total_raycast_hits);

    ow_game_destroy(game);
}

int main(void)
{
    OW_RUN_TEST(test_raycast_world_and_sim);
    OW_RUN_TEST(test_unit_stats_36_classes);
    OW_RUN_TEST(test_formations_all_8);
    OW_RUN_TEST(test_abstract_combat_draw_order);
    OW_RUN_TEST(test_lod9_target_scoring_and_13_orders);
    OW_RUN_TEST(test_assassin_grab_in_a_level);
    OW_RUN_TEST(test_seekers_in_a_level);
    OW_RUN_TEST(test_special_volumes_and_destructibles);
    OW_RUN_TEST(test_player_damage_with_and_without_wingman);
    OW_RUN_TEST(test_campaign_cmp_saves_and_briefings);
    OW_RUN_TEST(test_atan2_fixed_matches_exe_table);
    OW_RUN_TEST(test_hierarchy_probe_margin);
    OW_RUN_TEST(test_hierarchy_collide_unit);
    OW_RUN_TEST(test_real_gog_campaign_and_all_40_missions);
    OW_TEST_FINISH("phase4_ai_campaign");
}

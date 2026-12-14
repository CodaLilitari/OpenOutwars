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
#include "standalone/ow_formats.h"
#include "standalone/ow_game.h"
#include "standalone/ow_sim.h"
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
    mis->objects[0].type_id      = 0x0FA3; /* destructible 4003 at (0, -800, 200) */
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

    /* Ray south hits destructible 0xFA3 */
    h = ow_raycast_sim(sim, 0.0f, 0.0f, 200.0f, 0.0f, -1.0f, 0.0f, 2000.0f, -1, 0);
    OW_ASSERT_EQ_INT(h.hit, 1);
    OW_ASSERT_EQ_U32(h.kind, OW_RAY_HIT_DESTRUCTIBLE);
    OW_ASSERT_EQ_U32(h.special_id, 0x0FA3u);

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
            for (f = 0; f < 300; f++) ow_sim_step(sim, 33u);
            OW_ASSERT_EQ_INT(sim->units[14].lod_materialized, 0);
            OW_ASSERT_EQ_INT(sim->units[f_uid].lod_materialized, 0);
            OW_ASSERT(sim->units[14].hp < hp_enemy_before || sim->units[f_uid].hp < hp_friend_before);
        }
    }

    /* 4b. Target scoring: Order 3 (+200 bonus) overrides closer distractor,
     * and player cloak suppresses detection! */
    init_empty_mission(mis);
    {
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

        /* Let Attacker kill Priority (we lower Priority HP so it finishes quickly) -> flag 0 fires */
        sim->units[pri].hp = 4;
        for (f = 0; f < 240 && sim->units[pri].alive; f++) {
            ow_sim_step(sim, 33u);
        }
        OW_ASSERT_EQ_INT(sim->units[pri].alive, 0);
        OW_ASSERT_EQ_INT((int)sim->flags[0], 1);
    }

    /* Regression #7: OW_ORD_ATTACK nav route advances route_step without stalling at 640u */
    init_empty_mission(mis);
    {
        uint32_t n0 = add_nav(mis, "AtkN0", 2000, 0, 100);
        uint32_t n1 = add_nav(mis, "AtkN1", 4000, 0, 100);
        uint32_t ra = add_unit(mis, "RouteAtk", 0x03FC, 1, 1u, 0u, 0, 0, 100);
        add_order(&mis->units[ra], OW_ORD_ATTACK, 3u, 2, (int32_t)n0, (int32_t)n1);
        OW_ASSERT_EQ_INT(ow_sim_load(sim, "atk_route_test", mis, NULL, NULL, 77u), 0);
        sim->player.cloak_ms = 60000; /* ensure RouteAtk follows nav route */
        for (f = 0; f < 300 && sim->units[ra].route_step == 0; f++) {
            ow_sim_step(sim, 33u);
        }
        OW_ASSERT_EQ_INT(sim->units[ra].route_step, 1);
        OW_ASSERT(sim->units[ra].pos[0] > 1600);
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
    }

    /* 4c. Exercise ALL 13 AI orders (0..12) + friendly wingman escort */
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
        uint32_t u_hide   = add_unit(mis, "O8_Hide",    0x03FC, 1, 1u, 0u,   600, 0, 100);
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
        OW_ASSERT(sim->units[u_hunt].pos[0] < 5000);       /* O11 hunter closed toward player */
        OW_ASSERT(sim->units[u_flee].pos[0] > 900);        /* O12 fled away from player at x=0 */
        (void)u_sd; (void)u_atk; (void)u_def; (void)u_fireon;
    }

    ow_sim_destroy(sim);
    free(mis);
    free(sim);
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

    /* Destructible splash: miss out of range, partial hit, then lethal collapse */
    ow_ai_destructible_splash(sim, 0.0f, 0.0f, 0.0f, 300.0f, 500);
    OW_ASSERT_EQ_INT(sim->dpc.switches[1].destroyed, 0);
    OW_ASSERT_EQ_INT((int)sim->flags[0], 0);

    ow_ai_destructible_splash(sim, 15200.0f, 0.0f, 0.0f, 200.0f, 40);
    OW_ASSERT_EQ_INT(sim->dpc.switches[1].destroyed, 0);

    ow_ai_destructible_splash(sim, 15200.0f, 0.0f, 0.0f, 200.0f, 100);
    OW_ASSERT_EQ_INT(sim->dpc.switches[1].destroyed, 1);
    OW_ASSERT_EQ_INT(sim->dpc.switches[1].state, 1);
    OW_ASSERT_EQ_INT((int)sim->flags[0], 1);
    {
        ow_sim_fx_event fx[OW_SIM_MAX_FX_EVENTS];
        uint32_t nfx = ow_sim_drain_fx_events(sim, fx, OW_SIM_MAX_FX_EVENTS);
        int saw_collapse = 0;
        uint32_t k;
        for (k = 0u; k < nfx; k++) {
            if (fx[k].kind == OW_FX_EVT_DESTRUCT_COLLAPSE) saw_collapse = 1;
        }
        OW_ASSERT_EQ_INT(saw_collapse, 1);
    }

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
 * Test 7: Real GOG Campaign, Briefings & ALL 40 MISSIONS Verification Suite
 * --------------------------------------------------------------------------- */

typedef struct mission_audit_stats {
    uint32_t missions_ok;
    uint32_t total_units_moved;
    uint32_t total_lod9_active;
    uint32_t total_targets_acquired;
    uint32_t total_raycast_hits;
} mission_audit_stats;

static void verify_one_real_mission(ow_game *game, const char *name,
                                    const char *extra_path, uint32_t seed,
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
        verify_one_real_mission(game, cmp.records[i].mission_name, NULL, 100u + i, &stats);
        if (ow_test_failures > 0) { ow_game_destroy(game); return; }
    }

    /* 1 Instant Action SP mission (ia01) -> 27 SP total */
    verify_one_real_mission(game, "ia01", NULL, 200u, &stats);
    if (ow_test_failures > 0) { ow_game_destroy(game); return; }

    /* 11 Retail MP missions from outwars.mml -> 38 GOG total */
    OW_ASSERT(ow_game_mml(game) != NULL);
    OW_ASSERT_EQ_U32(ow_game_mml(game)->count, 11u);
    for (i = 0u; i < ow_game_mml(game)->count; i++) {
        verify_one_real_mission(game, ow_game_mml(game)->names[i], NULL, 300u + i, &stats);
        if (ow_test_failures > 0) { ow_game_destroy(game); return; }
    }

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

            verify_one_real_mission(game, "abyss", p_abyss, 99u, &stats);
            if (ow_test_failures > 0) { ow_game_destroy(game); return; }
            verify_one_real_mission(game, "anub1-sml", p_anub1, 99u, &stats);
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

    printf("  ALL %u/40 REAL MISSIONS VERIFIED (60f deterministic hash replay): "
           "units_moved=%u lod9_squads=%u targets_acquired=%u raycast_hits=%u\n",
           (unsigned)stats.missions_ok,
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
    OW_RUN_TEST(test_lod9_target_scoring_and_13_orders);
    OW_RUN_TEST(test_special_volumes_and_destructibles);
    OW_RUN_TEST(test_campaign_cmp_saves_and_briefings);
    OW_RUN_TEST(test_real_gog_campaign_and_all_40_missions);
    OW_TEST_FINISH("phase4_ai_campaign");
}

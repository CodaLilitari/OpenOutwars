/* flat_level.h - missions and a level made of numbers, for tests that need no
 * game files. Include ow_test.h first. */
#ifndef OW_TEST_FLAT_LEVEL_H
#define OW_TEST_FLAT_LEVEL_H

#include "standalone/ow_formats.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static inline void wr_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
}

static inline void wr_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
    p[2] = (uint8_t)((v >> 16u) & 0xFFu);
    p[3] = (uint8_t)((v >> 24u) & 0xFFu);
}

static inline void wr_le32s(uint8_t *p, int32_t v)
{
    wr_le32(p, (uint32_t)v);
}

/* Write a 6-plane axis-aligned opcode-8 convex brush [x0,x1] x [y0,y1] x [z0,z1] */
static inline void write_op8_aabb(uint8_t *buf, size_t off, int8_t col_type,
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
static inline void make_flat_level(uint8_t raw[FLAT_LEVEL_BYTES], ow_dpc_scene *scene)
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

static inline void init_empty_mission(ow_mis_mission *m)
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

static inline uint32_t add_unit(ow_mis_mission *m, const char *name, int16_t type_id,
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

static inline uint32_t add_nav(ow_mis_mission *m, const char *lbl, int32_t wx, int32_t wy, int32_t wz)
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

static inline void add_order(ow_mis_unit *u, uint8_t cmd, uint8_t target, int32_t p0, int32_t p1, int32_t p2)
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

#endif /* OW_TEST_FLAT_LEVEL_H */

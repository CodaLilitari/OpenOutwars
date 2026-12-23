/* small_level.h - levels put together node by node, for tests of what a level
 * does: doors, zones, lifts, parts that command others. They hold numbers of
 * our own in the layout that docs/data-files.md describes, and nothing from
 * the game. Include ow_test.h first. */
#ifndef OW_TEST_SMALL_LEVEL_H
#define OW_TEST_SMALL_LEVEL_H

#include "flat_level.h"

#include <stdlib.h>

#define SMALL_BASE   0x80010000u
#define SMALL_THINGS 0x40u  /* the root of what is there (id 1) */
#define SMALL_ZONES  0xC0u  /* and of the zones (id 6) */
#define SMALL_NODES  0x140u
#define SMALL_KIDS   24u
#define SMALL_BYTES  0x3000u

typedef struct small_level {
    uint8_t  raw[SMALL_BYTES];
    uint32_t used;
} small_level;

typedef struct small_box {
    int32_t x0, x1, y0, y1, z0, z1;
} small_box;

static inline uint32_t small_ptr(uint32_t off) { return SMALL_BASE + off; }

static inline void small_check(int fine, const char *what)
{
    if (fine) return;
    fprintf(stderr, "small_level.h: %s\n", what);
    abort();
}

/* Room for a node */
static inline uint32_t small_node(small_level *l, uint32_t size)
{
    const uint32_t at = l->used;
    l->used += (size + 3u) & ~3u;
    small_check(l->used <= SMALL_BYTES, "the level is too large");
    return at;
}

/* Hangs a node from one of the two roots. */
static inline void small_hang(small_level *l, uint32_t root, uint32_t node)
{
    uint8_t *r = l->raw + root;
    small_check(r[0x14] < SMALL_KIDS, "a root has too many children");
    wr_le32(r + 0x18u + r[0x14] * 4u, small_ptr(node));
    r[0x14]++;
}

static inline void small_begin(small_level *l)
{
    memset(l, 0, sizeof *l);
    memcpy(l->raw, "DCPM", 4u);
    wr_le32(l->raw + 0x04u, 0x43u);
    wr_le32(l->raw + 0x0Cu, SMALL_BASE);
    wr_le32(l->raw + 0x10u, 5u);
    wr_le32(l->raw + 0x14u, small_ptr(0x20u));
    wr_le32(l->raw + 0x20u, 2u);
    wr_le32(l->raw + 0x24u, small_ptr(SMALL_THINGS));
    wr_le32(l->raw + 0x28u, small_ptr(SMALL_ZONES));
    l->raw[SMALL_THINGS] = l->raw[SMALL_ZONES] = 1u;
    wr_le16(l->raw + SMALL_THINGS + 2u, 1u);
    wr_le16(l->raw + SMALL_ZONES + 2u, 6u);
    wr_le32(l->raw + SMALL_THINGS + 0x10u, 0x10000u);
    wr_le32(l->raw + SMALL_ZONES + 0x10u, 0x10000u);
    l->used = SMALL_NODES;
}

/* Nothing: a group without children */
static inline uint32_t small_nothing(small_level *l)
{
    const uint32_t at = small_node(l, 0x18u);
    l->raw[at] = 1u;
    wr_le32(l->raw + at + 0x10u, 0x10000u);
    return at;
}

/* A group (opcode 1) that nobody looks into who is farther away than that */
static inline uint32_t small_group(small_level *l, int32_t x, int32_t y, int32_t z, uint32_t radius, uint32_t child)
{
    const uint32_t at = small_node(l, 0x1Cu);
    uint8_t *n = l->raw + at;
    n[0] = 1u;
    wr_le32s(n + 4u, x);
    wr_le32s(n + 8u, y);
    wr_le32s(n + 0xCu, z);
    wr_le32(n + 0x10u, radius);
    n[0x14] = 1u;
    wr_le32(n + 0x18u, small_ptr(child));
    return at;
}

/* A solid (opcode 8) with an id */
static inline uint32_t small_solid(small_level *l, uint16_t id, small_box b)
{
    const uint32_t at = small_node(l, 0x70u);
    write_op8_aabb(l->raw, at, -1, b.x0, b.x1, b.y0, b.y1, b.z0, b.z1);
    wr_le16(l->raw + at + 2u, id);
    return at;
}

/* A terrain (opcode 15) of a single cell, 4,096 units to a side: a plane by its
 * normal, of 4,096, and its distance */
static inline uint32_t small_slope(small_level *l, int32_t x, int32_t y, const int16_t normal[3], int16_t distance)
{
    const uint32_t grid = small_node(l, 0x34u), at = small_node(l, 0xCu);
    uint8_t *g = l->raw + grid;
    uint32_t half, k;
    wr_le32(g + 4u, 4096u);
    wr_le32(g + 8u, 4096u);
    wr_le32s(g + 0xCu, x);
    wr_le32s(g + 0x10u, y);
    for (k = 0u; k < 4u; k++) g[0x18u + k] = 7u; /* and 5 of the level */
    for (half = 0u; half < 2u; half++) { /* both triangles are there, and in the same plane */
        uint8_t *t = g + 0x20u + half * 8u;
        for (k = 0u; k < 3u; k++) wr_le16(t + k * 2u, (uint16_t)normal[k]);
        t[6] = 1u;
        wr_le16(g + 0x30u + half * 2u, (uint16_t)distance);
    }
    l->raw[at] = 15u;
    wr_le32(l->raw + at + 4u, small_ptr(grid));
    return at;
}

/* A zone (opcode 13), already hung. Where its door is heard (+0x70) is its
 * middle. command and to: what it does to another node; 3 and 0 for nothing. */
static inline uint32_t small_zone(small_level *l, uint16_t id, uint8_t number, small_box b, uint8_t command, uint32_t to)
{
    const uint32_t at = small_node(l, 0x80u);
    uint8_t *n = l->raw + at;
    write_op8_aabb(l->raw, at, 0, b.x0, b.x1, b.y0, b.y1, b.z0, b.z1);
    n[0] = 13u;
    wr_le16(n + 2u, id);
    n[4] = 6u;
    n[5] = number;
    n[6] = command;
    wr_le32(n + 8u, to != 0u ? small_ptr(to) : 0u);
    wr_le32s(n + 0x70u, (b.x0 + b.x1) / 2);
    wr_le32s(n + 0x74u, (b.y0 + b.y1) / 2);
    wr_le32s(n + 0x78u, (b.z0 + b.z1) / 2);
    small_hang(l, SMALL_ZONES, at);
    return at;
}

/* A switch (opcode 9): of its pictures one is there */
static inline uint32_t small_switch(small_level *l, uint16_t id, uint16_t number, uint8_t count, const uint32_t *pictures)
{
    const uint32_t at = small_node(l, 0x10u + count * 4u);
    uint8_t *n = l->raw + at;
    uint32_t k;
    n[0] = 9u;
    wr_le16(n + 2u, id);
    wr_le16(n + 4u, number);
    n[6] = count;
    for (k = 0u; k < count; k++) wr_le32(n + 0x10u + k * 4u, small_ptr(pictures[k]));
    return at;
}

/* When it comes to that picture it has a command for another node. */
static inline void small_switch_tells(small_level *l, uint32_t at, uint8_t picture, uint8_t command, uint32_t to)
{
    l->raw[at + 8u] = command;
    l->raw[at + 9u] = picture;
    wr_le32(l->raw + at + 0xCu, small_ptr(to));
}

/* A part that moves by itself (opcode 3): one picture after the other, each
 * until more than so many ticks are over */
static inline uint32_t small_moving(small_level *l, uint16_t pace, uint8_t count, const uint32_t *pictures)
{
    const uint32_t at = small_node(l, 0x20u + count * 4u);
    uint8_t *n = l->raw + at;
    uint32_t k;
    n[0] = 3u;
    wr_le16(n + 6u, pace);
    n[9] = (uint8_t)(count - 1u);
    n[0x0Bu] = count;
    for (k = 0x14u; k < 0x1Cu; k += 2u) wr_le16(n + k, pace);
    for (k = 0u; k < count; k++) wr_le32(n + 0x20u + k * 4u, small_ptr(pictures[k]));
    return at;
}

/* When that comes to a picture it has a command as well. */
static inline void small_moving_tells(small_level *l, uint32_t at, uint8_t picture, uint8_t command, uint32_t to)
{
    l->raw[at + 5u] = picture;
    l->raw[at + 0x13u] = command;
    wr_le32(l->raw + at + 0x1Cu, small_ptr(to));
}

/* A child at another place (opcode 4), with an id */
static inline uint32_t small_place(small_level *l, uint16_t id, int32_t x, int32_t y, int32_t z, uint32_t child)
{
    const uint32_t at = small_node(l, 0x18u);
    uint8_t *n = l->raw + at;
    n[0] = 4u;
    wr_le16(n + 2u, id);
    wr_le32s(n + 4u, x);
    wr_le32s(n + 8u, y);
    wr_le32s(n + 0xCu, z);
    n[0x12] = 1u;
    wr_le32(n + 0x14u, small_ptr(child));
    return at;
}

/* The same, and turned (opcode 5) */
static inline uint32_t small_turn(small_level *l, uint16_t id, int32_t x, int32_t y, int32_t z, uint32_t child)
{
    const uint32_t at = small_node(l, 0x3Cu);
    uint8_t *n = l->raw + at;
    n[0] = 5u;
    wr_le16(n + 2u, id);
    wr_le32(n + 0x04u, 0xFFFu);
    wr_le32(n + 0x14u, 0xFFFu);
    wr_le32(n + 0x24u, 0xFFFu);
    wr_le32s(n + 0x28u, x);
    wr_le32s(n + 0x2Cu, y);
    wr_le32s(n + 0x30u, z);
    n[0x36] = 1u;
    wr_le32(n + 0x38u, small_ptr(child));
    return at;
}

/* A mission in it: the player alone, at a place on foot */
static inline void small_mission(ow_mis_mission *mis, int32_t x, int32_t y, int32_t z)
{
    init_empty_mission(mis);
    mis->squadmates[0] = mis->squadmates[1] = mis->squadmates[2] = -1;
    mis->units[0].world_pos[0] = x;
    mis->units[0].world_pos[1] = y;
    mis->units[0].world_pos[2] = z;
    mis->atmo_raw.clip_range = 1000u; /* how many meters one sees */
}

static inline void small_load(small_level *l, ow_dpc_scene *scene)
{
    OW_ASSERT_EQ_INT(ow_dpc_parse(l->raw, l->used, NULL, scene), 0);
}

#endif /* OW_TEST_SMALL_LEVEL_H */

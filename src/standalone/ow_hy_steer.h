/* OpenOutwars: the Hydran ground actors' steering object (actor +0x18C).
 *
 * Ported from outwars.exe GOG 1.00 (docs/reverse-engineering.md#the-steering):
 *   - ow_hy_steer_init     <- 0x417FE8, its vtable's init (0x418138) and 0x418230
 *   - ow_hy_steer_reset    <- 0x4180C4
 *   - ow_hy_steer_set_mode <- 0x4182AC
 *   - ow_hy_steer_heading  <- vtable +8, 0x418240
 *   - ow_hy_steer_tick     <- vtable +0xC, 0x4182D8
 *
 * The rules that walk somewhere other than straight at a nav point (Hunt,
 * Search & Destroy, Attack, Flee, Hold at a point) turn the object on and
 * give it a target or a mode; each tick it casts a probe toward where the
 * actor should go, turns the probe aside while something is in the way or
 * the ground falls away, and leaves the heading of the last clear probe
 * for the rules to steer by. Some modes wander around the actor or the
 * target, picking points with rand(). */
#ifndef OW_HY_STEER_H
#define OW_HY_STEER_H

#include <stdint.h>

#include "ow_hydran.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ow_hy_steer {
    int32_t probe;        /* +0x00: the probe's length */
    int32_t probe_base;   /* +0x04 */
    int32_t avoid;        /* +0x08: how far the probe is turned aside (4096 a turn) */
    int32_t avoid_step;   /* +0x0C */
    int8_t  side;         /* +0x10: 1 or -1 */
    int16_t heading[3];   /* +0x12: the last clear probe's angles; -1s when there */
    int32_t point[3];     /* +0x1C: the last clear probe's end */
    int32_t state;        /* +0x28: 0 clear, 2 blocked */
    uint8_t active;       /* +0x2C */
    int8_t  mode;         /* +0x3C: 0 the target, 1 wander about, 2 about the target, 3 around it */
    int32_t frames;       /* +0x40 */
    int32_t duration;     /* +0x44 */
    int32_t wander[3];    /* +0x48 */
    int32_t since_check;  /* +0x58 */
    int32_t evade_frame;  /* +0x5C */
    int32_t evade_frames; /* +0x60 */
    int32_t last_dist;    /* +0x64 */
    uint8_t evading;      /* +0x68 */
    int32_t f6c;          /* +0x6C */
    int32_t f70;          /* +0x70 */
    int32_t last_pos[3];  /* +0x74 */
    int32_t stuck;        /* +0x80 */
    int32_t margin;       /* +0x84: the probe's width for bounding spheres and box planes */
    int32_t normal[3];    /* +0x88 */
    int32_t pitch_offset; /* +0x98: flight steering only, retained across 0x4180C4 */
} ow_hy_steer;

/* A ray's result as the steering reads it (world_raycast's block, 0xF8D360). */
typedef struct ow_hy_ray {
    uint8_t flags;        /* +0x00: bit 0 a hit, bit 2 on a heightfield */
    int32_t normal[3];    /* +0x14 */
    int32_t pos[3];       /* +0x24 */
} ow_hy_ray;

/* The probe (0x4C8F64): a ray from a to b that stops at the first hit. */
typedef void (*ow_hy_ray_fn)(void *user, const int32_t a[3], const int32_t b[3],
                             int32_t margin, ow_hy_ray *out);

typedef struct ow_hy_steer_env {
    ow_hy_ray_fn    ray;
    void           *ray_user;
    ow_hy_ground_fn ground;      /* ballistic_ground_test (0x437F04) */
    void           *ground_user;
    uint32_t       *seed;        /* the game's rand() state */
    int32_t        *draws;       /* counts the draws, may be NULL */
    int32_t         dt_ticks;    /* 0x4CC53C: the frame's 70 Hz ticks */
} ow_hy_steer_env;

/* The object as hydran_setup leaves it, with the margin its class sets
 * (0x60, or 0x80 for the laborer). */
void ow_hy_steer_init(ow_hy_steer *s, int32_t margin);
/* 0x4180C4: turns it off and starts over, keeping the probe's base length. */
void ow_hy_steer_reset(ow_hy_steer *s);
/* 0x4182AC: a new mode starts a new wander on the next tick. */
void ow_hy_steer_set_mode(ow_hy_steer *s, int8_t mode);
/* 0x418240: the heading to steer by; -1s once the actor (pos) is within
 * 0x80 of the probe's end. */
const int16_t *ow_hy_steer_heading(ow_hy_steer *s, const int32_t pos[3]);
/* 0x4182D8 for actor a; target is where +0x34 points (NULL for none). It
 * reads the actor's position, angles and saved position (+0x138), and may
 * set the actor's mode (+0x11C) to 0. */
void ow_hy_steer_tick(ow_hy_steer *s, ow_hy_actor *a, const int32_t *target,
                      const ow_hy_steer_env *env);

#ifdef __cplusplus
}
#endif

#endif /* OW_HY_STEER_H */

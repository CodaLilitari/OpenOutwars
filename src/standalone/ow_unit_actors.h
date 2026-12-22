/* ow_unit_actors.h - the squads' member actors
 *
 * In the original every squad's members are live actors from the mission's
 * load (unit_create, 0x412CC0). They tick only while the squad is
 * materialized: squad_materialize (0x41230C) gives each member a visual
 * from a pool of 48 and places it at the squad's position plus its
 * formation offset, and units_update_tick (0x411E78) then runs each
 * member's tick (vtable +0x28) and copies the first live member's position
 * and angles to the squad (docs/reverse-engineering.md#unit-actors).
 *
 * This module keeps those actors for the standalone: the members made at
 * load with the values their setups drew (ow_unit_setup.c), the visual
 * pool with the original's owner bytes, materializing and dematerializing
 * in the passes of the level-of-detail selector (ow_units_core.c;
 * docs/reverse-engineering.md#materializing-the-members), and the members'
 * tick. The Hydran ground classes follow the ground (ow_hydran.c).
 * Supported orders also run the members' rules and brains (ow_hy_rules.c).
 */
#ifndef OW_UNIT_ACTORS_H
#define OW_UNIT_ACTORS_H

#include <stdint.h>

#include "ow_formats.h"
#include "ow_hydran.h"
#include "ow_hy_rules.h"
#include "ow_unit_setup.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OW_UA_MAX_MEMBERS 5
#define OW_UA_VISUALS     48   /* 0x533A14 / owners 0x533AD4 */
#define OW_UA_SPACING     0x100 /* squad_materialize's formation spacing */

/* The 14 classes that move with hydran_move (0x4481A8): their height
 * (+0x154) and speed (+0x1D8) as their setups leave them. Returns 0 for
 * the other classes. */
int ow_ua_hydran_class(int32_t type, int32_t *height, int32_t *speed);

typedef enum ow_ua_mode {
    OW_UA_WALK, OW_UA_JET, OW_UA_GLIDE
} ow_ua_mode;

typedef struct ow_ua_marine {
    int32_t hold_pos[3];  /* +0x188: location at the start of Hold */
    int holding;
    int32_t aim_actor;    /* previous clear sight test, -1 for no target */
    int fire_request;
    int16_t facing[3];    /* +0x194: pre-move look angles */
    int32_t rifle;        /* +0x358: equipped slot */
    int32_t burst_wait;   /* +0x170: extra fire roll while positive */
    int32_t weapon[3];    /* slot index and weapon ID can differ */
    int32_t ammo[3], cooldown[3], recharge[3];
    int rifles_loaded;
    int32_t muzzle[3], shot_vel[4][3];
    int16_t shot_angles[3];
    int shot_count;
    int32_t idle_time;
    uint32_t clip_frames; /* current motion length from the mounted suit */
    uint8_t idle_clip;  /* motion slot at +0x4A4, including moving clips */
    int32_t goal[3];      /* +0x1B0: current movement target */
    int32_t velocity[3];  /* +0x1E4: local displacement per update */
    ow_ua_mode mode;      /* +0x248, +0x240, +0x244 */
    int32_t sweep, offset, divisor; /* +0x1D8..+0x1E0: avoidance search */
    int detour;           /* +0x1AC */
    int thrust;           /* +0x24C */
} ow_ua_marine;

typedef struct ow_ua_member {
    int32_t            exists;  /* the factory made it */
    int32_t            visual;  /* pool slot while attached (+0x04), -1 when not */
    int32_t            alive;
    int32_t            signature; /* actor +0x12, decays towards +0x160 */
    ow_hy_actor        hy;      /* pos, angles, ground state (all classes keep pos and ang
                                   here); hy.model.ang is the visual's, kept in the pool */
    ow_unit_setup_vals vals;    /* the setup's drawn values */
    int32_t            laborer; /* ground actors with implemented member rules */
    ow_hy_laborer      lab;
    ow_ua_marine       marine;
} ow_ua_member;

typedef struct ow_ua_squad {
    int32_t       mis_index;    /* -1 for a slot with no squad */
    int32_t       type;
    int           drop;         /* player squad in a glider start */
    int32_t       hydran;       /* moves with hydran_move */
    int32_t       materialized;
    uint16_t      word_e0;      /* the load's draw: the target scan timer's start */
    uint8_t       formation;
    int16_t       ang[3];       /* the squad's angles (+0x60): the .MIS's, then its first member's */
    int32_t       members;
    int32_t       first_actor;  /* member 0's index in the actor list (+0x3C) */
    int32_t       side;         /* the members' +0x18 (the squad's +0x44) */
    uint8_t       target_kind;  /* +0xDA: 0 none, 1 a unit, 2 the player */
    int16_t       target_index; /* +0xDC */
    ow_ua_member  m[OW_UA_MAX_MEMBERS];
} ow_ua_squad;

/* 0x433B54: each live impact occupies a slot for 60 ticks. */
#define OW_UA_IMPACTS 20
typedef struct ow_ua_impact {
    int32_t pos[3], vel[3];
    int32_t life, type;
} ow_ua_impact;

typedef struct ow_unit_actors {
    ow_ua_impact impacts[OW_UA_IMPACTS];
    ow_hy_shatter shatters[OW_HY_SHATTERS];
    uint32_t     squad_count;                   /* in creation order */
    ow_ua_squad  squads[OW_UNIT_LOAD_MAX_SQUADS];
    int32_t      by_mis[OW_MIS_MAX_UNITS];      /* .MIS index -> squad, -1 if none */
    /* The owner bytes (0x533AD4): the low byte of the member's actor
     * index; a slot is free while its byte is negative as a signed byte
     * (0xFF when given back). So the visual of a member whose index is 128
     * or more stays free to the next member, and is never given back. */
    uint8_t      vis_owner[OW_UA_VISUALS];
    int16_t      vis_ang[OW_UA_VISUALS][3];     /* a visual's angles outlive its owner */
    int32_t      vis_pos[OW_UA_VISUALS][3];
    uint32_t     load_draws;
    int32_t      global_74852c;
} ow_unit_actors;

/* Test each attached visual in order. On a hit, optionally return the
 * member body position for the impact midpoint. A miss leaves it alone. */
/* Whether shots meet this class's members one by one: the classes whose
 * damage slot (vtable +0x08) is ported, 0x4451A0, 0x4241A0, 0x41A588 (each
 * 0x448128 and nothing else that lasts) and the flying assassin's 0x454900. */
int ow_ua_member_hits(int32_t type);
int ow_ua_rifle_contact(const ow_ua_squad *sq, int32_t radius, int32_t extra, const ow_dpc_scene *model,
                        const int32_t start[3], const int32_t end[3], int32_t hit_pos[3]);
/* 0x454900 on the two flying classes. No ground reaction lift. */
int32_t ow_ua_flyer_damage(ow_unit_actors *ua, ow_ua_member *mb, int32_t damage,
                           uint32_t *seed);
int32_t ow_ua_defender_damage(ow_unit_actors *ua, ow_ua_member *mb, int32_t damage,
                              int32_t raw, int invulnerable, uint32_t *seed);
void ow_ua_spawn_impacts(ow_unit_actors *ua, const int32_t pos[3], int count,
                         int type, uint32_t *seed);
void ow_ua_impact_step(ow_unit_actors *ua, int32_t dt);

/* Makes every squad's members from the mission, with the load's draws
 * from *seed (ow_unit_load_draws), at their spawn positions
 * (unit_spawn_pos, 0x413E50). Returns the number of draws. */
uint32_t ow_ua_build(ow_unit_actors *ua, const ow_mis_mission *mis,
                     int32_t player_squad_size, uint32_t *seed);

/* squad_materialize (0x41230C) for squad s: each member, live or not,
 * takes the first free visual (keeping that visual's angles), and each
 * live one is placed at pos plus its formation offset (rank among the
 * live, spacing 0x100, by the squad's angles) with the squad's angles.
 * Returns 0 when a member found no visual: the members before it keep
 * theirs and the squad stays unmaterialized, as in the original. */
int ow_ua_materialize(ow_unit_actors *ua, uint32_t s, const int32_t pos[3],
                      const int16_t ang[3]);

/* Each live member inherits the squad step on attachment. Arrivals
 * accumulate across updates until the squad changes waypoint or order. */
void ow_ua_resume_route(ow_ua_squad *sq, int32_t step);
int ow_ua_waypoint_arrivals(const ow_ua_squad *sq, const int32_t nav[3],
                            int32_t radius, uint32_t *mask);

/* Places the live members as ow_ua_materialize does, without visuals. */
void ow_ua_place(ow_unit_actors *ua, uint32_t s, const int32_t pos[3],
                 const int16_t ang[3]);

/* The members give their visuals back (unit_release_link, 0x453490, and
 * every owner byte that matches the member's index as a signed byte). */
void ow_ua_dematerialize(ow_unit_actors *ua, uint32_t s);

/* The members' tick for a materialized squad, as far as it is ported. With
 * a world (w), seed and supported order, each attached live member runs
 * its rules (ow_hy_rules.c, drawing from *seed). Otherwise each live member
 * of a hydran_move class only follows the ground. Then the first live
 * member's position and angles come back in pos and ang (units_update_tick);
 * returns 0 when the squad has none. */
int ow_ua_tick(ow_unit_actors *ua, uint32_t s, ow_hy_ground_fn ground,
               void *ground_user, int32_t scale, ow_hy_world *w,
               uint32_t *seed, int32_t pos[3], int16_t ang[3]);

/* Order 9 on the player's squad. Output the active members' centroid
 * and the first live actor's angles. */
int ow_ua_escort(ow_unit_actors *ua, uint32_t s, const ow_hy_world *w,
                 const int16_t player_ang[3], ow_hy_ground_fn ground,
                 void *user, uint32_t *seed, int32_t pos[3], int16_t ang[3]);

/* Whether a squad of this class runs the original's rules on this order
 * (its command and target type). tests/phase4/test_rule_coverage.c counts
 * the orders of the retail missions that it covers. */
int ow_ua_runs_rules(int32_t type, uint8_t cmd, uint8_t target);

/* Last position of a live member by actor table index, even without a
 * visual. Returns 0 for missing or dead actors. Fits ow_hy_world.actor_pos. */
int ow_ua_actor_pos(void *ua, int32_t index, int32_t out[3]);
/* Already selected marine targets remain addressable until the next scan. */
int ow_ua_marine_target(void *ua, int32_t index, int32_t out[3]);

/* formation_offset_world (0x4335E4): formation_offset_local (0x4334B0)
 * for rank at spacing, turned by the squad's matrix. */
void ow_ua_formation_world(uint8_t formation, int32_t rank, int32_t spacing,
                           const int32_t mat[9], int32_t out[3]);

/* .MIS angles in degrees (heading, pitch, roll) to the actor's words
 * (+0x30 pitch, +0x32 roll, +0x34 heading), as mission_load_entities and
 * unit_create store them. */
void ow_ua_mis_angles(const int32_t deg[3], int16_t out[3]);

#ifdef __cplusplus
}
#endif

#endif /* OW_UNIT_ACTORS_H */

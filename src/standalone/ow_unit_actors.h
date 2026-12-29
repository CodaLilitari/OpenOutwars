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
 * The turrets and the vehicles have ticks of their own (ow_hy_vehicle_rules.c),
 * as the marines do (ow_marine.c).
 */
#ifndef OW_UNIT_ACTORS_H
#define OW_UNIT_ACTORS_H

#include <stdint.h>

#include "ow_anim.h"
#include "ow_effects.h"
#include "ow_formats.h"
#include "ow_hydran.h"
#include "ow_hy_rules.h"
#include "ow_marine.h"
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

typedef struct ow_ua_member {
    int32_t            exists;  /* the factory made it */
    int32_t            visual;  /* pool slot while attached (+0x04), -1 when not */
    int32_t            alive;
    int32_t            rank;    /* +0x150: his number among the living */
    int32_t            signature; /* actor +0x12, decays towards +0x160 */
    ow_hy_actor        hy;      /* pos, angles, ground state (all classes keep pos and ang
                                   here); hy.model.ang is the visual's, kept in the pool */
    ow_unit_setup_vals vals;    /* the setup's drawn values */
    int32_t            laborer; /* ground actors with implemented member rules */
    ow_hy_laborer      lab;
    ow_marine          marine;
} ow_ua_member;

typedef struct ow_ua_squad {
    int32_t       mis_index;    /* -1 for a slot with no squad */
    int32_t       type;
    int           escort;       /* +0xA5: the player's squad, until it turns on him */
    int           drop;         /* made in a mission that begins in the air (world +0x30B4) */
    int32_t       hydran;       /* moves with hydran_move */
    int32_t       materialized;
    uint16_t      word_e0;      /* the load's draw: the target scan timer's start */
    uint8_t       formation;
    int16_t       ang[3];       /* the squad's angles (+0x60): the .MIS's, then its first member's */
    int16_t       faced[3];     /* those of its matrix (+0x68), which its last update began with */
    int32_t       members;
    int32_t       living;       /* +0x3B: how many live, by the last count */
    int           over;         /* whoever died last was the only one in that count */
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
    int32_t age; /* how many updates it has flown: each shows its next picture */
} ow_ua_impact;

/* The wings of the flying berzerker and the flying assassin move in their
 * models, with every frame of the game and whether anybody sees them or not
 * (ow_anim.h). So all of a class beat them alike. */
typedef struct ow_ua_wings {
    int32_t beat;   /* which of its ten frames is shown */
    int32_t glide;  /* the assassin's: one of four */
} ow_ua_wings;

typedef struct ow_unit_actors {
    ow_ua_impact impacts[OW_UA_IMPACTS];
    ow_hy_shatter shatters[OW_HY_SHATTERS];
    ow_anim_pieces pieces[OW_HY_SHATTERS];      /* and of what each of them is */
    ow_effects  *effects;                       /* what smokes and glows, or NULL */
    uint32_t     squad_count;                   /* in creation order */
    ow_ua_squad  squads[OW_UNIT_LOAD_MAX_SQUADS];
    int32_t      by_mis[OW_MIS_MAX_UNITS];      /* .MIS index -> squad, -1 if none */
    /* The owner bytes (0x533AD4): the low byte of the member's actor
     * index; a slot is free while its byte is negative as a signed byte
     * (0xFF when given back). So the visual of a member whose index is 128
     * or more stays free to the next member, and is never given back. */
    uint8_t      vis_owner[OW_UA_VISUALS];
    int32_t      vis_who[OW_UA_VISUALS]; /* +0x15C of each: the actor that it was given to last, and one more.
                                            His sounds go by that number. */
    int16_t      vis_ang[OW_UA_VISUALS][3];     /* a visual's angles outlive its owner */
    int32_t      vis_pos[OW_UA_VISUALS][3];
    uint32_t     load_draws;
    ow_hy_queens queens[2];              /* 1170's and 1270's */
    int32_t      actors;                        /* the members of all squads; the player comes next */
    /* A flying berzerker can seize him under that number too, when its squad
     * is after him as one of the list. Then only what the others see of him
     * goes with it, and his body stays his own. */
    uint8_t      player_placed;                 /* his +0x14 */
    void       (*carry_player)(void *user, const int32_t pos[3], const int16_t ang[3]);
    /* Member m of squad s has broken into pieces: his model, or the part of it
     * with the id that many after the root's. pieces is told which they are. */
    void       (*broken)(void *user, uint32_t s, int32_t m, int part, ow_anim_pieces *pieces);
    /* The model that he shares with others of his kind stands as he does. The
     * next one that breaks before the picture has it like that. */
    void       (*poses)(void *user, uint32_t s, int32_t m);
    void        *user;
    ow_marine_common marines;
    ow_ua_wings  wings[2];                      /* of 1040 and 1060, as the last picture has left them */
    ow_hy_convoy convoy;
} ow_unit_actors;

/* Whether shots meet this class's members one by one: the classes with rules
 * whose damage slot (vtable +0x08) is known. The ground Hydrans' (0x4451A0,
 * 0x4241A0, 0x41A588, 0x44FE18, 0x439CEC) are 0x448128 and nothing else that
 * lasts; all who fly, the turrets and the vehicles have 0x454900, the marines
 * 0x4A1A0C. */
int ow_ua_member_hits(int32_t type);
/* Whether a shot that flew from start to end touches a member: an attached
 * one who lives. radius is his model's bound, joint a suit's pose or NULL. */
int ow_ua_member_contact(const ow_ua_member *mb, int32_t radius, int32_t extra, const ow_dpc_scene *model,
                         const ow_col_joint *joint, const int32_t start[3], const int32_t end[3]);
/* The damage slot (vtable +0x08) of member m of squad s: a hit takes damage
 * less his armour, but no less than least. The damage itself decides how far a
 * ground Hydran is thrown up, invulnerable or not. Returns what he lost. */
int32_t ow_ua_member_damage(ow_unit_actors *ua, uint32_t s, int32_t m, int32_t damage, int32_t least, int32_t armor,
                            int invulnerable, uint32_t *seed, const ow_ua_witness *told);
/* actor_die (0x453EA0), the vtable's +0x30, for any class: if the player
 * could see him, he bursts, and most Hydrans break up. When the squad is over
 * with him, its event is the caller's. A dropship of the marines (5012) stays
 * in its squad's count until the next update (0x453EED), so when two of them
 * go down in between, no event tells of the squad's end. */
void ow_ua_member_die(ow_unit_actors *ua, uint32_t s, int32_t m, uint32_t *seed);
/* unit_activate (0x4143E0): the whole squad, unhurt, back where the mission
 * put it, around pos in the direction that it had last. */
void ow_ua_revive(ow_unit_actors *ua, uint32_t s, const int32_t pos[3], int32_t hp);
void ow_ua_spawn_impacts(ow_unit_actors *ua, const int32_t pos[3], int count,
                         int type, uint32_t *seed);
void ow_ua_impact_step(ow_unit_actors *ua, int32_t dt);
/* What there is to see of the impacts (0x433CA0), and of the pieces (0x4E427C) */
void ow_ua_impacts_show(const ow_unit_actors *ua, ow_scene *scene);
void ow_ua_pieces_show(const ow_unit_actors *ua, ow_scene *scene);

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

/* 0x453D5B to 0x453DFA: how clearly a member shows on the scanners after
 * his tick: 200, up to 400 for his movement, and 300 for a shot. It sinks
 * by a point a tick. */
void ow_ua_member_signature(ow_unit_actors *ua, ow_ua_member *mb, int32_t dt);

/* Whether a squad of this class carries out its orders by the original's
 * rules. tests/phase4/test_rule_coverage.c counts the orders of the retail
 * missions that this covers. */
int ow_ua_runs_rules(int32_t type);

/* The last position of a member by his index in the actor table, without a
 * visual or dead too: a squad goes on shooting at somebody who has fallen
 * until its next scan. Returns 0 when there is no such actor. Fits
 * ow_hy_world.actor_pos. */
int ow_ua_actor_pos(void *ua, int32_t index, int32_t out[3]);
/* His angles, for ow_hy_world.actor_ang */
int ow_ua_actor_ang(void *ua, int32_t index, int16_t out[3]);
/* The grip of a flying berzerker on him, and where it takes him: for
 * ow_hy_world.grip and carry */
int ow_ua_grip(void *ua, int32_t index, int hold);
void ow_ua_carry(void *ua, int32_t index, const int32_t pos[3], const int16_t ang[3]);
/* The member himself, and his squad; NULL when there is no such actor */
const ow_ua_member *ow_ua_actor(const ow_unit_actors *ua, int32_t index, uint32_t *squad);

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

#ifndef OW_AI_H
#define OW_AI_H

/* OpenOutwars Stage 2 Frozen Contract: World Raycaster, 36-Unit AI, LOD-9 & Volumes.
 *
 * Owner of implementation: `parity-ai-campaign` worker
 *   - src/standalone/ow_raycast.c
 *   - src/standalone/ow_ai.c
 *   - cmake/Stage2_AiCampaign.cmake (defines OW_STAGE2_HAVE_AI_CAMPAIGN=1)
 *
 * Exact retail Outwars AI & world semantics (src/hook/mission.c:18250-19049,
 * 22234-22446, 23490-23543):
 *   - 36 unit types (`ow_unit_stats_init_by_type`, HP 2..240, armor 0..10, class 0..35)
 *   - 13 orders (0 Patrol & Evade .. 12 Flee), 8 formations (0..7, spacing 0x100)
 *   - LOD-9 squad materialization (9 closest active squads; distant abstract sim)
 *   - Target scoring: target_sig - max(1, oct_dist / 32) + 20(hyst) + 200(order3)
 *   - DPC special volumes (water/acid/fog/lava/currents/updraft/killzone/area triggers)
 *   - Destructible OIDs 0xFA0..0x1193 HP tracking & collapse broadcast
 */

#include "standalone/ow_sim.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 * Constants & DPC Special Volume / Destructible IDs
 * --------------------------------------------------------------------------- */

#define OW_AI_UNIT_CLASS_COUNT     36u
#define OW_AI_MAX_LOD_SQUADS       9u
#define OW_AI_FORMATION_COUNT      8u
#define OW_AI_ORDER_COUNT          13u
#define OW_AI_FORMATION_SPACING    256    /* 0x100 world units */
#define OW_AI_ABSTRACT_COMBAT_DIST 16000  /* 0x3E80 */
#define OW_AI_TARGET_HYSTERESIS    20
#define OW_AI_ORDER3_BONUS         200

/* DPC special volume IDs (mission.c:18250-19049) */
enum {
    OW_VOL_RUGBY_GOAL_0  = 0x0C1Eu,
    OW_VOL_RUGBY_GOAL_1  = 0x0C20u,
    OW_VOL_CTF_BASE_0    = 0x0C21u,
    OW_VOL_CTF_BASE_1    = 0x0C22u,
    OW_VOL_KILLZONE      = 0x15E1u, /* 500 dmg */
    OW_VOL_WATER         = 0x1644u,
    OW_VOL_FOG           = 0x1645u,
    OW_VOL_LAVA          = 0x1647u,
    OW_VOL_ACID          = 0x1648u,
    OW_VOL_CURRENT_0     = 0x1649u,
    OW_VOL_CURRENT_1     = 0x164Au,
    OW_VOL_CURRENT_2     = 0x164Bu,
    OW_VOL_UPDRAFT       = 0x164Cu,
    OW_VOL_AREA_TRIG_0   = 0x164Eu,
    OW_VOL_AREA_TRIG_1   = 0x164Fu,
    OW_VOL_DOOR          = 0x1B63u, /* before a door: it opens (ow_doors.h) */
    OW_VOL_LIFT          = 0x1B68u,
    OW_VOL_LOCKED_DOOR   = 0x1B69u, /* before one that wants the key */
    OW_VOL_DOOR_SHUTS    = 0x1B6Bu
};

/* ---------------------------------------------------------------------------
 * Orders, Formations & Unit Class Flags
 * --------------------------------------------------------------------------- */

typedef enum ow_ai_order_cmd {
    OW_ORD_PATROL_EVADE   = 0,
    OW_ORD_PATROL_DEFEND  = 1,
    OW_ORD_SEARCH_DESTROY = 2,
    OW_ORD_ATTACK         = 3,
    OW_ORD_DEFEND         = 4,
    OW_ORD_HOLD           = 5,
    OW_ORD_FREEZE         = 6,
    OW_ORD_EXIT_DB        = 7,
    OW_ORD_HIDE_BEHIND    = 8,
    OW_ORD_ESCORT         = 9,
    OW_ORD_FIRE_ON        = 10,
    OW_ORD_HUNT           = 11,
    OW_ORD_FLEE           = 12
} ow_ai_order_cmd;

/* The one of the player's commands to his squad that is no order */
#define OW_SQUAD_FIRE 8

typedef enum ow_ai_formation {
    OW_FORM_LINE_LEFT   = 0,
    OW_FORM_LINE_RIGHT  = 1,
    OW_FORM_LINE_ASTERN = 2,
    OW_FORM_WEDGE_LEFT  = 3,
    OW_FORM_WEDGE_RIGHT = 4,
    OW_FORM_VEE         = 5,
    OW_FORM_STAR        = 6,
    OW_FORM_CROSS       = 7
} ow_ai_formation;

enum {
    OW_UCLASS_MARINE  = 1u << 0,
    OW_UCLASS_TURRET  = 1u << 1,
    OW_UCLASS_FLYING  = 1u << 2,
    OW_UCLASS_VEHICLE = 1u << 3,
    OW_UCLASS_BOSS    = 1u << 4,
    OW_UCLASS_MELEE   = 1u << 5
};

typedef enum ow_ray_hit_kind {
    OW_RAY_HIT_NONE         = 0,
    OW_RAY_HIT_HEIGHTFIELD  = 1,
    OW_RAY_HIT_MESH         = 2,
    OW_RAY_HIT_RAMP         = 3,
    OW_RAY_HIT_DESTRUCTIBLE = 4,
    OW_RAY_HIT_UNIT         = 5,
    OW_RAY_HIT_PLAYER       = 6
} ow_ray_hit_kind;

/* ---------------------------------------------------------------------------
 * Raycast, Unit Spec & Destructible Structs
 * --------------------------------------------------------------------------- */

typedef struct ow_ray_hit {
    int      hit;
    uint32_t kind;         /* ow_ray_hit_kind */
    float    dist;
    float    pos[3];
    float    normal[3];
    int32_t  entity_index; /* unit index, player slot, or switch index (-1 if world) */
    uint16_t special_id;   /* DPC special_id if destructible/switch/heightfield */
} ow_ray_hit;

typedef struct ow_unit_class_spec {
    uint16_t    type_id;
    uint16_t    class_code;       /* 0..35 from 0x452244 */
    const char *name;
    int32_t     max_hp;
    int32_t     armor;
    int32_t     move_speed;       /* world units/sec */
    int32_t     radar_sig;
    int32_t     sight_range;      /* world units */
    int32_t     primary_weapon;   /* weapon ID 0..39 from uc_weapons */
    int32_t     secondary_weapon; /* weapon ID 0..39 or -1 */
    uint32_t    flags;            /* OW_UCLASS_* */
} ow_unit_class_spec;

/* ---------------------------------------------------------------------------
 * Public API
 * --------------------------------------------------------------------------- */

/* Raycast against static world geometry (DPC heightfields, triangle batches, and ramps). */
ow_ray_hit ow_raycast_world(const ow_dpc_scene *dpc, const ow_ramps_world *ramps,
                            float ox, float oy, float oz,
                            float dx, float dy, float dz, float max_dist);

/* Raycast against world + live units + players. */
ow_ray_hit ow_raycast_sim(const ow_sim *sim,
                          float ox, float oy, float oz,
                          float dx, float dy, float dz, float max_dist,
                          int ignore_unit, int ignore_player);

/* Fast line-of-sight query between two world points (1 = clear LOS, 0 = occluded). */
int ow_ai_has_los(const ow_sim *sim, const int32_t from_pos[3], const int32_t to_pos[3]);

/* Lookup exact retail unit stats for any of the 36 unit type IDs (falls back cleanly). */
ow_unit_class_spec ow_unit_stats_get(uint16_t unit_type);

/* Compute squad formation offset in world units for member_idx (0 = leader -> (0,0,0)). */
void ow_ai_formation_offset(uint8_t formation, uint32_t member_idx,
                            float leader_yaw_deg, float out_offset[3]);

/* Lifecycle attached to ow_sim->ai_ctx. */
int  ow_ai_init(ow_sim *sim);
void ow_ai_shutdown(ow_sim *sim);
void ow_ai_reset(ow_sim *sim);
/* Rebuilds the squads' members with the load's draws started from
 * rng_at_load (a trace's header), as the original makes them, and leaves
 * the generator where the load leaves it. Call before the first tick. */
void ow_ai_load_actors(ow_sim *sim, uint32_t rng_at_load);
/* The actual member build, before the tactical fallback sets its fire delays.
 * A player without a loaded single-player level contributes no squad. */
int ow_ai_actor_load_stats(const ow_sim *sim, uint32_t *begin, uint32_t *end, uint32_t *draws);
/* Shared pool for damage particles from players and other actors. */
void ow_ai_spawn_impacts(ow_sim *sim, const int32_t pos[3], int count, int type);
/* A hit makes the victim scan on its next update, including in abstract combat. */
void ow_ai_reset_target_scan(ow_sim *sim, uint32_t ui);
/* A shot against a squad's attached members: the first one that it touches
 * other than spared (its own shooter, or -1), and his live position; -1 when
 * it misses them all, or OW_AI_SQUAD_ONLY for a squad that is not tracked
 * member by member. The dead do not stop it. */
#define OW_AI_SQUAD_ONLY (-2)
int ow_ai_shot_contact(const ow_sim *sim, uint32_t ui, int spared, int32_t extra,
                       const int32_t start[3], const int32_t end[3], int32_t hit_pos[3]);
/* What hurts a member: the damage before his armour, and the least that it does */
typedef struct ow_ai_hit {
    int32_t damage, least;
    int32_t weapon;
    int     by_player;
    int32_t side;       /* of whoever shot it */
} ow_ai_hit;
/* A shot has touched him, which comes before it hurts him or goes off (the
 * vtable's +0x0C, at 0x4A9229 and 0x4A9312). A squadmate minds when it is the
 * player's. A blast that only reaches him is no insult. */
void ow_ai_touched(ow_sim *sim, uint32_t ui, int member, const ow_ai_hit *hit);
void ow_ai_hurt(ow_sim *sim, uint32_t ui, int member, const ow_ai_hit *hit);
/* Somebody has taken him there. */
void ow_ai_carry(ow_sim *sim, uint32_t ui, int member, const int32_t pos[3]);
/* A blast among them: hurts each member it reaches. Returns 0 for a squad
 * that is not tracked member by member. */
typedef enum ow_ai_blast_kind {
    OW_AI_BLAST_SHOT,
    OW_AI_BLAST_MINE,      /* climbs with each whom it reaches */
    OW_AI_BLAST_STRUCTURE  /* measures its distance as 0x4C68B8 does */
} ow_ai_blast_kind;
int ow_ai_blast(ow_sim *sim, uint32_t ui, int32_t blast[3], int32_t radius,
                ow_ai_blast_kind kind, const ow_ai_hit *hit);
/* What a mission's script does to a squad. Kill (0x414364): everybody of it
 * dies as by a hit, and the last one's death is posted; 0 for a unit without
 * a squad. Activate (0x4143E0): the members return to life and to the place
 * around the unit's, out of sight at first. Join (0x4146A0): from now on it is
 * the player's as well, La Diabla's. */
int  ow_ai_kill(ow_sim *sim, uint32_t ui);
void ow_ai_activate(ow_sim *sim, uint32_t ui);
void ow_ai_join_player(ow_sim *sim, uint32_t ui);
/* A picture is drawn (ow_picture.h): the actors' models stand as they do now,
 * and what moves by itself in those that are in view goes on. */
void ow_ai_picture(ow_sim *sim, const ow_anim_view *view, ow_anim_clock *clock);
/* Then the wings of those who have any are as their models show them. */
void ow_ai_wings(ow_sim *sim);
/* After that what flies about goes on, after everything that could need its
 * place (0x4E409C, 0x433BE8): the impacts, and the pieces of what has broken.
 * And this is what there is to see of them. */
void ow_ai_debris_step(ow_sim *sim);
void ow_ai_impacts_show(const ow_sim *sim, ow_scene *scene);
void ow_ai_pieces_show(const ow_sim *sim, ow_scene *scene);
/* What the actors have been heard with since the last time is written down.
 * Everything else that is heard waits for it (ow_sounds.c). */
void ow_ai_noises(ow_sim *sim);
/* shatter_spawn (0x4E4B08) for something of the level: what hangs from the node
 * and stands there breaks into pieces, if there is room for more. */
void ow_ai_break(ow_sim *sim, uint32_t node, const int32_t pos[3], int32_t up, int32_t life);
/* How the player's own figure stands, or NULL without units */
ow_motion_pose *ow_ai_player_pose(ow_sim *sim);
/* And in a network game anybody's, and whether he is to be seen on this machine */
ow_motion_pose *ow_ai_pilot_pose(ow_sim *sim, int slot);
int             ow_ai_pilot_shown(const ow_sim *sim, int slot);
/* Whoever comes at place k when they are drawn, or are in the way: the others, and he who sits here last */
int             ow_ai_pilot_turn(const ow_sim *sim, int k);
/* The pose of a suit's model when it was drawn last, or NULL */
const ow_col_joint *ow_ai_suit_joint(const ow_sim *sim, const ow_dpc_scene *model);
/* A member of a squad as others see him: on the screen, on the radar and in
 * the squadmates' gauges. */
typedef struct ow_ai_member_view {
    int     alive;
    int     shown;          /* his visual is in the level */
    int32_t pos[3];
    int32_t signature;      /* +0x12: from how far the radar shows him */
    int32_t visual_pos[3];  /* the visual, a step behind him */
    int16_t visual_ang[3];
    int32_t hp;
    int32_t motion, frame;  /* a ground Hydran's: which of his class's motions, and which frame of it;
                               a queen's: what is left of her, 0 to 3, and how far her shell is open */
    int16_t gun[3];         /* a queen's: where her gun points, by her own angles */
    int32_t sunk;           /* and how far the last of her is from its place, up */
    int     marine;         /* the rest is for marines */
    int     female;
    int32_t number;         /* a squadmate's place in the roster, from 0 */
    int32_t id;             /* who that is, from 0 to 8 (string 210 and up), or -1 */
    int     clip;           /* his motion, 0 to 29 */
    int32_t clip_time;      /* two of these to a frame; negative while it blends in */
    int     gliding, thrust;
} ow_ai_member_view;
/* How many members a unit's squad was made with; 0 for one that the port
 * moves as a whole. */
int ow_ai_member_count(const ow_sim *sim, uint32_t ui);
/* Whether the unit is a squad without visuals. Only the nine nearest have any
 * (0x412760), and neither the screen nor the radar shows the others. */
int ow_ai_out_of_sight(const ow_sim *sim, uint32_t ui);
/* Returns 0 for a member it does not have. */
int ow_ai_member_get(const ow_sim *sim, uint32_t ui, int member, ow_ai_member_view *out);
/* Whether the unit's squad is the player's, his own or one that has joined
 * him, and still on his side */
int ow_ai_is_mates(const ow_sim *sim, uint32_t ui);
/* The next one of all his squadmates, dead ones too, after that member of
 * that unit; begin with both at -1. Returns 0 after the last. */
int ow_ai_next_mate(const ow_sim *sim, int32_t *ui, int *member, ow_ai_member_view *out);
/* What the player tells his squad (ow_marine_command): OW_ORD_ATTACK, his
 * target, or whomever they find when he has none, OW_ORD_HUNT, OW_ORD_ESCORT,
 * OW_ORD_HOLD, OW_ORD_FLEE, or OW_SQUAD_FIRE. Returns 0 when nobody hears it. */
int ow_ai_squad_command(ow_sim *sim, int32_t command);
/* The members of all squads as a player's lock looks at them, each at his
 * place in the actor table. side: the player's. */
#define OW_AI_LOCK_ACTORS (64 * 5)
void ow_ai_lock_actors(const ow_sim *sim, int32_t side, ow_lock_actor *out, int32_t cap);
/* The unit of the actor at that place of the table, or -1 */
int32_t ow_ai_actor_unit(const ow_sim *sim, int32_t index);
/* What he wants of it now, as an order, and whether it holds its fire */
int32_t ow_ai_squad_wish(const ow_sim *sim, int *cease_fire);
/* 0x438B88 samples the individual actor, including its unraised position. */
int32_t ow_ai_actor_health(const ow_sim *sim, int32_t index, int32_t pos[3], int32_t *maximum);
/* Where the one at that place of the actor table is, alive or not. 0 when
 * there is none. */
int     ow_ai_actor_pos(const ow_sim *sim, int32_t index, int32_t out[3]);
/* The member at that place, if he is of that type, dies as he has on another machine (ow_peers.h). */
void    ow_ai_member_dies(ow_sim *sim, int32_t type, int32_t actor);
/* A player's place in that table, after all the squads' members, and whose place one is (-1 for a
 * member's) */
int32_t ow_ai_player_actor(const ow_sim *sim, int slot);
int     ow_ai_actor_player(const ow_sim *sim, int32_t index);
/* Where players have no teams, no squad is on anybody's side but its own, whatever the mission says (0x48419F). */
void    ow_ai_sides_of_nobody(ow_sim *sim);
/* The players, the flags and the ball of a network game are in everybody's way (ow_sim.crowd) where they
 * are at this moment */
void    ow_ai_crowd_of_peers(ow_sim *sim);
/* For a squad whose members the port runs (handled = 1): whether every live
 * member is within radius of nav, as squad_waypoint_tick (0x411808) asks
 * before it posts "reaches nav point". handled = 0 otherwise. */
int ow_ai_squad_arrived(const ow_sim *sim, uint32_t ui, const int32_t nav[3],
                        int32_t radius, int *handled);

/* Advance LOD-9 squad AI, 13 orders, 8 formations, turrets and LOS.
 * Returns 1 if Stage 2 AI stepped the simulation, 0 if running in stub mode. */
int  ow_ai_step(ow_sim *sim, uint32_t dt_ms);

#ifdef __cplusplus
}
#endif

#endif /* OW_AI_H */

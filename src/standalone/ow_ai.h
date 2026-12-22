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
    OW_SW_DOOR_A         = 0x1B63u,
    OW_SW_DOOR_B         = 0x1B68u,
    OW_SW_DOOR_C         = 0x1B69u,
    OW_SW_DOOR_D         = 0x1B6Bu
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
/* A shot against a squad's attached members: the member hit and optionally
 * its live position, -1 when it misses them all, or OW_AI_SQUAD_ONLY for a
 * squad that is not tracked member by member. */
#define OW_AI_SQUAD_ONLY (-2)
int ow_ai_rifle_contact(const ow_sim *sim, uint32_t ui, int32_t extra,
                        const int32_t start[3], const int32_t end[3], int32_t hit_pos[3]);
/* A blast among them: hurts each member it reaches. Returns 0 for a squad
 * that is not tracked member by member. A mine's blast climbs with each. */
int ow_ai_blast(ow_sim *sim, uint32_t ui, int32_t blast[3], int32_t radius,
                int32_t damage, int32_t raw, int mine);
void ow_ai_rifle_damage(ow_sim *sim, uint32_t ui, int member, int32_t damage, int32_t raw);
/* Where the member at that place of the actor table is, alive or not; and the
 * place of a squad's first living member. 0 and -1 when there is none. */
int     ow_ai_actor_pos(const ow_sim *sim, int32_t index, int32_t out[3]);
int32_t ow_ai_squad_actor(const ow_sim *sim, uint32_t ui);
/* For a squad whose members the port runs (handled = 1): whether every live
 * member is within radius of nav, as squad_waypoint_tick (0x411808) asks
 * before it posts "reaches nav point". handled = 0 otherwise. */
int ow_ai_squad_arrived(const ow_sim *sim, uint32_t ui, const int32_t nav[3],
                        int32_t radius, int *handled);

/* Advance LOD-9 squad AI, 13 orders, 8 formations, turrets, LOS and volume
 * hazards.
 * Returns 1 if Stage 2 AI stepped the simulation, 0 if running in stub mode. */
int  ow_ai_step(ow_sim *sim, uint32_t dt_ms);

/* Apply DPC special volume hazards & updrafts/currents to a player slot.
 * Returns active volume special_id (or 0 if none). */
int  ow_ai_check_player_volumes(ow_sim *sim, int player_slot, uint32_t dt_ms);

#ifdef __cplusplus
}
#endif

#endif /* OW_AI_H */

#ifndef OW_COMBAT_H
#define OW_COMBAT_H

/* OpenOutwars Stage 2 Frozen Contract: Weapons, Suits, Ballistics, Pickups & MP Rules.
 *
 * Owner of implementation: `parity-combat` worker
 *   - src/standalone/ow_weapons_table.c
 *   - src/standalone/ow_combat.c
 *   - cmake/Stage2_Combat.cmake (defines OW_STAGE2_HAVE_COMBAT=1)
 *
 * Exact retail Outwars constants (verified from src/hook/mission.c & outwars.exe):
 *   - 60 ticks/sec simulation quantum, 4096 angle steps/turn, world = file << 5
 *   - 5 Marine suits (Infantry, Scout, Combat, Assault, Dreadnaut), max HP = 50
 *   - 40 weapons at 0x529364 (0..19 player, 20..39 enemy/turret)
 *   - Exact armor absorption: armor_loss = (raw + 3) / 5; eff = max(min, raw - armor)
 *   - Jetpack, Glider (body[0x05]), Fall damage (air_frames > 7 && vz < -0x5E0)
 *   - All 6 MP modes: FFA, Assassin, Smear-the-Cyborg, Team War, CTF, Battlesuit Rugby
 */

#include "standalone/ow_sim.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---------------------------------------------------------------------------
 * Constants & Retail Physics Parameters
 * --------------------------------------------------------------------------- */

#define OW_COMBAT_WEAPON_COUNT       40u
#define OW_COMBAT_PLAYER_WEAPONS     20u
#define OW_COMBAT_SUIT_COUNT         5u
#define OW_COMBAT_MAX_MINES          64u
#define OW_COMBAT_MAX_NAPALM         32u

#define OW_COMBAT_TICKS_PER_SEC      60u
#define OW_COMBAT_ANGLE_STEPS        4096
#define OW_COMBAT_SUIT_MAX_HP        50

/* Movement & flight constants (0x42EF25, mission.c:24065-25370) */
#define OW_COMBAT_WALK_SPEED         0x090  /* 144 */
#define OW_COMBAT_STRAFE_SPEED       0x120  /* 288 */
#define OW_COMBAT_GLIDER_MAX_SPEED   0x8D0  /* 2256 */
#define OW_COMBAT_TERMINAL_FALL      0xEB0  /* 3760 */
#define OW_COMBAT_GRAVITY_PER_TICK   0x040  /* 64 */
#define OW_COMBAT_GLIDER_TOGGLE_PITCH 0x320 /* 800 */
#define OW_COMBAT_GLIDER_DIVE_PITCH  0x071  /* 113 */
#define OW_COMBAT_GLIDER_WARN_SPEED  0x170  /* 368 */
#define OW_COMBAT_GLIDER_STALL_SPEED 0x0B0  /* 176 */
#define OW_COMBAT_GLIDER_RECOVER_SPD 0x230  /* 560 */
#define OW_COMBAT_FALL_MIN_FRAMES    7
#define OW_COMBAT_FALL_VZ_THRESH     (-0x5E0) /* -1504 */

/* Combat, radar, timers & MP constants */
#define OW_COMBAT_FIRE_SIG_BONUS     0x15E  /* +350 radar sig while firing */
#define OW_COMBAT_HEAVY_HIT_THRESH   25
#define OW_COMBAT_HEAVY_HIT_VZ       0x230  /* +560 knockback */
#define OW_COMBAT_CLOAK_TICKS        0x1C20 /* 7200 ticks (120s) */
#define OW_COMBAT_SHIELD_TICKS       0x2A30 /* 10800 ticks (180s) */
#define OW_COMBAT_POWERUP_WARN_TICKS 0x12C  /* 300 ticks (5s) */
#define OW_COMBAT_ANTI_JUMP_TICKS    0x3C   /* 60 ticks */
#define OW_COMBAT_NAPALM_RADIUS      0x1E0  /* 480 world units */
#define OW_COMBAT_NAPALM_TTL_TICKS   1200
#define OW_COMBAT_CTF_PICKUP_RADIUS  0xAFA  /* 2810 world units */
#define OW_COMBAT_MP_RESPAWN_TICKS   10
#define OW_COMBAT_MP_RESPAWN_WAIT_MS 2000   /* 0x7D0 */
#define OW_COMBAT_SP_RESPAWN_TICKS   500

/* ---------------------------------------------------------------------------
 * Suit & Weapon Enums
 * --------------------------------------------------------------------------- */

typedef enum ow_suit_class {
    OW_SUIT_INFANTRY  = 0, /* IA-4 Infantry */
    OW_SUIT_SCOUT     = 1, /* PA-9 Scout */
    OW_SUIT_COMBAT    = 2, /* PA-11 Combat */
    OW_SUIT_ASSAULT   = 3, /* PAX-15 Assault */
    OW_SUIT_DREADNAUT = 4  /* PAX-21 Dreadnaut */
} ow_suit_class;

typedef enum ow_weapon_id {
    OW_WEAP_PULSE_RIFLE     = 0,
    OW_WEAP_AUTO_RIFLE      = 1,
    OW_WEAP_FRAG_GRENADE    = 2,
    OW_WEAP_GUIDED_MISSILE  = 3,
    OW_WEAP_FLECHETTE       = 4,
    OW_WEAP_ROCKET_POD      = 5,
    OW_WEAP_TIMED_MINE      = 6,
    OW_WEAP_PROX_MINE       = 7,
    OW_WEAP_MINE_B          = 8,
    OW_WEAP_REMOTE_MINE     = 9,
    OW_WEAP_ECM_GRENADE     = 10,
    OW_WEAP_CLUSTER_GRENADE = 11,
    OW_WEAP_ANTI_JUMP       = 12,
    OW_WEAP_SWARM_MISSILE   = 13,
    OW_WEAP_DESIGNATOR      = 14,
    OW_WEAP_FLARE           = 15,
    OW_WEAP_FLAMETHROWER    = 16,
    OW_WEAP_PLASMA_CANNON   = 17,
    OW_WEAP_NAPALM_GRENADE  = 18,
    OW_WEAP_OUTBALL         = 19,
    /* 20..39: Enemy & turret weapons from outwars.exe 0x529364 */
    OW_WEAP_ASSASSIN_BOLT   = 21,
    OW_WEAP_DEFENDER_MORTAR = 27
} ow_weapon_id;

typedef enum ow_weapon_kind {
    OW_WKIND_BULLET      = 0,
    OW_WKIND_GRENADE     = 1,
    OW_WKIND_ROCKET      = 2,
    OW_WKIND_HOMING      = 3,
    OW_WKIND_SWARM       = 4,
    OW_WKIND_MINE_TIMED  = 5,
    OW_WKIND_MINE_PROX   = 6,
    OW_WKIND_MINE_REMOTE = 7,
    OW_WKIND_ECM         = 8,
    OW_WKIND_CLUSTER     = 9,
    OW_WKIND_ANTI_JUMP   = 10,
    OW_WKIND_DESIGNATOR  = 11,
    OW_WKIND_FLARE       = 12,
    OW_WKIND_FLAME       = 13,
    OW_WKIND_PLASMA      = 14,
    OW_WKIND_NAPALM      = 15,
    OW_WKIND_OUTBALL     = 16
} ow_weapon_kind;

enum {
    OW_WFLAG_BOUNCE     = 1u << 0,
    OW_WFLAG_GRAVITY    = 1u << 1,
    OW_WFLAG_HOMING     = 1u << 2,
    OW_WFLAG_SPLASH     = 1u << 3,
    OW_WFLAG_MINE       = 1u << 4,
    OW_WFLAG_REMOTE_DET = 1u << 5,
    OW_WFLAG_REGEN      = 1u << 6,
    OW_WFLAG_FULL_AP    = 1u << 7,
    OW_WFLAG_SWARM      = 1u << 8,
    OW_WFLAG_NAPALM     = 1u << 9,
    OW_WFLAG_CLUSTER    = 1u << 10,
    OW_WFLAG_ECM        = 1u << 11,
    OW_WFLAG_ANTI_JUMP  = 1u << 12,
    OW_WFLAG_OUTBALL       = 1u << 13,
    OW_WFLAG_ENEMY_ONLY    = 1u << 14
};

/* Special hit-mode raw damage sentinel codes (mission.c:7991-8247) */
enum {
    OW_DMG_MODE_FLARE     = -1,
    OW_DMG_MODE_ECM       = -2,
    OW_DMG_MODE_OUTBALL   = -3,
    OW_DMG_MODE_ANTI_JUMP = -4
};

/* Pickup item IDs (ow_player_give_item, mission.c:2840-2945) */
enum {
    OW_ITEM_GRENADES      = 2500,
    OW_ITEM_MINES         = 2510,
    OW_ITEM_RIFLE_AMMO    = 2520,
    OW_ITEM_MISSILES      = 2530,
    OW_ITEM_MISSILES_ALT1 = 2540,
    OW_ITEM_MISSILES_ALT2 = 2550,
    OW_ITEM_HEALTH        = 2600,
    OW_ITEM_ARMOR         = 2610,
    OW_ITEM_CLOAK         = 2630,
    OW_ITEM_SENSOR_SHIELD = 2640,
    OW_ITEM_CYBALL        = 2802,
    OW_ITEM_FLAG_BLUE     = 2810,
    OW_ITEM_FLAG_RED      = 2811
};

/* ---------------------------------------------------------------------------
 * Table & Runtime Structs
 * --------------------------------------------------------------------------- */

typedef struct ow_weapon_spec {
    int32_t     id;
    const char *name;           /* OpenOutwars label, shown when owres.dll is not loaded;
                                   never the game's own text (see name_res_id) */
    uint32_t    kind;           /* ow_weapon_kind */
    uint32_t    flags;          /* OW_WFLAG_* */
    int32_t     raw_damage;     /* direct/base damage or OW_DMG_MODE_* */
    int32_t     min_damage;     /* armor-piercing damage floor */
    int32_t     splash_radius;  /* world units (0 = no splash) */
    int32_t     impulse;        /* knockback impulse */
    int32_t     cooldown_ticks; /* 60Hz ticks between shots */
    int32_t     max_ammo;       /* starting/max capacity */
    int32_t     range;          /* world units */
    int32_t     speed;          /* world units/sec */
    int32_t     ttl_ticks;      /* lifetime in 60Hz ticks */
    int32_t     arm_ticks;      /* mine arming threshold (e.g. 0xD98 for prox) */
    int32_t     regen_ticks;    /* pulse rifle recharge interval (30t) */
    int32_t     salvo_count;    /* 1 normally, 5 for Swarm Missile */
    int32_t     sfx_fire;       /* .GRY SFX id hint (-1 = default) */
    int32_t     sfx_impact;     /* .GRY SFX id hint (-1 = default) */
    int32_t     model_id;       /* DPC model/sprite hint */
    uint16_t    name_res_id;    /* owres.dll string ID of the game's name for this weapon,
                                   read from the player's copy at run time; 0 = none */
} ow_weapon_spec;

typedef struct ow_suit_spec {
    int32_t     suit_class;      /* ow_suit_class 0..4 */
    const char *name;
    int32_t     max_hp;          /* 50 (0x32) for all 5 suits */
    int32_t     max_armor;       /* 22, 28, 40, 35, 22 (0x47317A..0x4731D3) */
    int32_t     max_fuel;        /* 0, 340, 300, 280, 250 */
    int32_t     run_speed;       /* 0x410, 0x410, 0x360, 0x2A0, 0x310 */
    int32_t     walk_speed;      /* 0x90 */
    int32_t     strafe_speed;    /* 0x120 */
    int32_t     radar_sig;       /* 100, 200, 400, 300, 400 */
    int32_t     model_id_male;   /* 100, 100, 200, 300, 400 */
    int32_t     model_id_female; /* 150, 150, 250, 350, 450 */
    int32_t     has_jets;        /* 0 for Infantry, 1 for Scout..Dreadnaut */
    int32_t     has_glider;      /* 0 for Infantry, 1 for Scout..Dreadnaut */
} ow_suit_spec;

typedef struct ow_napalm_pool {
    int32_t active;
    int32_t owner_slot;
    int32_t pos[3];
    int32_t radius;
    int32_t ttl_ticks;
    int32_t tick_accum;
} ow_napalm_pool;

typedef struct ow_mine_entity {
    int32_t active;
    int32_t weapon_id;
    int32_t owner_slot;
    int32_t team;
    int32_t pos[3];
    int32_t ttl_ticks;
    int32_t arm_ticks;
    int32_t armed;
    int32_t prox_radius;
    int32_t is_remote;
} ow_mine_entity;

typedef struct ow_combat_state {
    ow_napalm_pool napalm[OW_COMBAT_MAX_NAPALM];
    ow_mine_entity mines[OW_COMBAT_MAX_MINES];
    uint32_t       active_napalm_count;
    uint32_t       active_mine_count;
    int32_t        assassin_target_slot;
    int32_t        ctf_base_pos[2][3];
    int32_t        has_ctf_bases;
    int32_t        rugby_goal_pos[2][3];
    int32_t        has_rugby_goals;
    int32_t        outball_carrier_slot;
    int32_t        outball_pos[3];
    int32_t        outball_active;
} ow_combat_state;

/* ---------------------------------------------------------------------------
 * Public API
 * --------------------------------------------------------------------------- */

/* Lookup static specs (clamped / NULL if out of range). */
const ow_weapon_spec *ow_weapon_get(int id);
/* Three selectable escort slots, in order of preference (0x412BAB). */
void ow_combat_escort_loadout(int suit, const int32_t weapons[5], int32_t slots[3]);
const ow_suit_spec   *ow_suit_get(int cls);

/* Exact model ID formula (0x473325):
 *   suit==0 ? (gender ? 150 : 100) : (100 * (suit - 1) + 100 + 50 * gender)
 * Yields 100/150 (Infantry/Scout), 200/250 (Combat), 300/350 (Assault), 400/450 (Dreadnaut). */
int32_t ow_suit_model_id(int suit_cls, int gender);

/* Lifecycle attached to ow_sim->combat_ctx. */
int  ow_combat_init(ow_sim *sim);
void ow_combat_shutdown(ow_sim *sim);
void ow_combat_reset(ow_sim *sim);

/* Step Stage 2 combat, suit movement, jetpack/glider, projectiles, mines, napalm,
 * pickups, and MP rules.
 * Returns 1 if Stage 2 combat stepped the simulation, 0 if running in stub/legacy mode. */
int  ow_combat_step(ow_sim *sim, uint32_t dt_ms);
int  ow_combat_step_exact(ow_sim *sim, uint32_t dt_ms);
/* Exact 0x433F70 split phases:
 *   Phase A (pre-player): pickups, projectiles (0x4A9888), mines, napalm
 *   Phase B+C (player):   glider toggle (0x30), player body (0x428980), weapons, MP rules */
int  ow_combat_step_world_pre(ow_sim *sim, uint32_t dt_ms);
int  ow_combat_step_players(ow_sim *sim, uint32_t dt_ms);

/* Configure a player slot's suit class (0..4), gender (0/1), and .MIS 5-int weapon loadout. */
void ow_combat_apply_suit_loadout(ow_sim *sim, int player_slot, int suit_cls,
                                  int gender, const int32_t weapons_5[5]);

/* Exact armor absorption & special hit-mode handler (mission.c:7991-8247).
 * Returns effective HP damage dealt (or 0 on special mode / invulnerable). */
int  ow_combat_apply_player_hit(ow_sim *sim, int player_slot, int raw_dmg, int min_dmg,
                                int attacker_slot, float dir_x, float dir_y, float dir_z);

/* Fire weapon currently in slot_idx (0..5) for player_slot (0..7). Returns 1 if fired. */
int  ow_combat_fire_slot(ow_sim *sim, int player_slot, int slot_idx);

/* Detonate all armed remote mines owned by player_slot. Returns number detonated. */
int  ow_combat_detonate_remote_mines(ow_sim *sim, int player_slot);

/* Spawn a typed projectile/mine/missile into sim->projectiles or combat mines.
 * Returns index >= 0 on success, or -1 if pool full/invalid. */
int  ow_combat_spawn_projectile(ow_sim *sim, int weapon_id, int owner_unit,
                                int owner_player_slot, const int32_t pos[3],
                                const float vel[3], int target_unit, int target_player);

/* Apply radial splash damage, knockback impulse, destructible splash, and FX/SFX events. */
void ow_combat_explode(ow_sim *sim, float x, float y, float z, float radius,
                       int raw_dmg, int min_dmg, float impulse, int owner_slot);

/* Evaluate pickup collision & powerup application for player_slot. Returns item_id or 0. */
int  ow_combat_pickup_check(ow_sim *sim, int player_slot);

/* Advance multiplayer mode rules (FFA, Assassin, Smear, Team War, CTF, Rugby) & respawns. */
void ow_combat_mp_rules_step(ow_sim *sim, uint32_t dt_ms);

/* Force respawn of a dead player slot at a valid spawn point. */
void ow_combat_respawn_player(ow_sim *sim, int player_slot);

/* Read-only access to active mines, napalm pools, and MP goal locations (for renderer/tests). */
const ow_combat_state *ow_combat_get_state(const ow_sim *sim);

#ifdef __cplusplus
}
#endif

#endif /* OW_COMBAT_H */

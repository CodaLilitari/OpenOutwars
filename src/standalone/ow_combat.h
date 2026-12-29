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
#define OW_COMBAT_SUIT_COUNT         OW_SIM_SUIT_CLASSES
#define OW_COMBAT_MAX_NAPALM         16u    /* 0x64A60C */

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
#define OW_COMBAT_GLIDER_SIG         0x15E  /* what the glider and a shot add to */
#define OW_COMBAT_SHOT_SIG           0x12C  /* how clearly he shows on the scanners */
#define OW_COMBAT_HEAVY_HIT_THRESH   25
#define OW_COMBAT_HEAVY_HIT_VZ       0x230  /* throws the player up */
#define OW_COMBAT_CLOAK_TICKS        0x1C20 /* 7200 ticks (120s) */
#define OW_COMBAT_SHIELD_TICKS       0x2A30 /* 10800 ticks (180s) */
#define OW_COMBAT_POWERUP_WARN_TICKS 0x12C  /* 300 ticks (5s) */
#define OW_COMBAT_ANTI_JUMP_TICKS    0x3C   /* 60 ticks */
#define OW_COMBAT_NAPALM_RADIUS      0x1E0  /* 480 world units */
#define OW_COMBAT_NAPALM_TIME        1200.0f /* 60ths of a second */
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

/* A row of the original's weapon table, as a weapon slot holds it (0x4752E8).
 * How a weapon's shots are made and fly is ow_proj_kind (ow_proj_core.h). */
typedef struct ow_weapon_spec {
    int32_t     id;
    const char *name;           /* OpenOutwars label, shown when owres.dll is not loaded;
                                   never the game's own text (see name_res_id) */
    int32_t     raw_damage;     /* what armour is taken from, or OW_DMG_MODE_* */
    int32_t     min_damage;     /* the least that armour leaves of it */
    int32_t     reach;          /* how near it must pass to touch somebody, world units */
    int32_t     blast;          /* the radius of its blast; 0: it hurts only whom it touches */
    int32_t     cooldown_ticks; /* 60Hz ticks between shots */
    int32_t     max_ammo;       /* starting/max capacity */
    int32_t     range;          /* world units */
    int32_t     speed;          /* world units/sec */
    int32_t     ttl_ticks;      /* lifetime in 60Hz ticks */
    int32_t     regen_ticks;    /* ticks to regain a shot; 0: it does not */
    int32_t     sfx_fire;       /* .GRY sound id; -1: none */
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
} ow_suit_spec;

/* A fire that a napalm grenade has lit */
typedef struct ow_napalm_pool {
    int32_t active;
    int32_t owner_slot; /* the player who threw it, or -1 */
    int32_t pos[3];
    int32_t radius;
    float   time;       /* left to burn, in 60ths of a second */
    int32_t flames;     /* +0x18: the cloud that shows it and one more (ow_effects.h), or 0 */
} ow_napalm_pool;

typedef struct ow_combat_state {
    ow_napalm_pool napalm[OW_COMBAT_MAX_NAPALM];
    uint32_t       active_napalm_count;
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
/* Translate one .MIS weapon mount and its local index to the installed weapon.
 * The two shoulders are 0/1, hips 2/3, rifle 4. -1 for absent or invalid. */
int32_t ow_combat_mount_weapon(int suit, int mount, int32_t index);
/* Three selectable escort slots, in order of preference (0x412BAB). */
void ow_combat_escort_loadout(int suit, const int32_t weapons[5], int32_t slots[3]);
const ow_suit_spec   *ow_suit_get(int cls);

/* Exact model ID formula (0x473325):
 *   suit==0 ? (gender ? 150 : 100) : (100 * (suit - 1) + 100 + 50 * gender)
 * Yields 100/150 (Infantry/Scout), 200/250 (Combat), 300/350 (Assault), 400/450 (Dreadnaut). */
int32_t ow_suit_model_id(int suit_cls, int gender);

/* Whose hit it is when a structure blows up in a network game: a slot of nobody's (ow_peers_hurt) */
#define OW_HIT_BY_A_STRUCTURE (-2)

/* Lifecycle attached to ow_sim->combat_ctx. */
int  ow_combat_init(ow_sim *sim);
void ow_combat_shutdown(ow_sim *sim);
void ow_combat_reset(ow_sim *sim);

/* Step Stage 2 combat, suit movement, jetpack/glider, projectiles, fires,
 * pickups, and MP rules.
 * Returns 1 if Stage 2 combat stepped the simulation, 0 if running in stub/legacy mode. */
int  ow_combat_step(ow_sim *sim, uint32_t dt_ms);
int  ow_combat_step_exact(ow_sim *sim, uint32_t dt_ms);
/* Exact 0x433F70 split phases:
 *   Phase A (pre-player): pickups (0x46E01C), shots and fires (0x4A9888)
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
/* In the ball's game whoever has not got it has nothing but his rifle (0x47012C) */
int  ow_combat_only_rifle(const ow_sim *sim, int slot);
/* What the panel says is left for one of his weapons (0x46FDBE to 0x46FF27): of missiles that leave five
 * at once how often that is, and nothing for whatever does not work now */
int32_t ow_combat_rounds(const ow_sim *sim, int mount);

/* The shot at that place in sim->projectiles goes off where it is
 * (proj_detonate, 0x4AB374). */
void ow_combat_detonate(ow_sim *sim, int shot);

/* Set off the remote mines of player_slot. Returns how many went off. */
int  ow_combat_detonate_remote_mines(ow_sim *sim, int player_slot);

/* A launch: what weapon_launch (0x475628, 0x475418) hands to
 * projectile_create (0x4AA084). */
typedef struct ow_combat_shot {
    int32_t weapon;
    int32_t owner_unit;        /* the squad that shoots, or -1 */
    int32_t owner_member;      /* which of its marines does, or -1 */
    int32_t owner_player_slot; /* the player who does, or -1 */
    int32_t from[3];           /* the muzzle */
    int16_t ang[3];            /* pitch (down is positive), roll, yaw */
    int32_t carry[3];          /* the launcher's own speed, for what is thrown (ow_proj_leave) */
    ow_aim  aim;               /* what a guided weapon flies at */
} ow_combat_shot;

/* Makes the weapon's shots, up to four of them, with the draws the original
 * makes. Returns the first one's place in sim->projectiles, or -1 when the
 * weapon makes none or a pool is full. */
int  ow_combat_launch(ow_sim *sim, const ow_combat_shot *shot);

/* Evaluate pickup collision & powerup application for player_slot. Returns item_id or 0. */
int  ow_combat_pickup_check(ow_sim *sim, int player_slot);

/* Give a player an item (player_give_item, 0x473B9C). Returns 1 when he can use it. */
int  ow_combat_give_item(ow_sim *sim, int player_slot, int32_t item);

/* Advance multiplayer mode rules (FFA, Assassin, Smear, Team War, CTF, Rugby) & respawns. */
void ow_combat_mp_rules_step(ow_sim *sim, uint32_t dt_ms);

/* Force respawn of a dead player slot at a valid spawn point. */
void ow_combat_respawn_player(ow_sim *sim, int player_slot);

/* Same reset with an authoritative spawn point, including on a client. */
void ow_combat_respawn_at(ow_sim *sim, int player_slot, const int32_t spawn_pos[3]);

/* ---- for a network game by the original's rules (ow_peers.h) ---- */

/* A player with his suit on begins there, turned like that, with so much armour. */
void ow_combat_place_player(ow_sim *sim, int slot, const int32_t pos[3], const int16_t ang[3], int32_t armour);
/* He is alive again, there and with everything he has put on (0x4732C0). */
void ow_combat_revive_player(ow_sim *sim, int slot, const int32_t weapons[5], const int32_t pos[3], const int16_t ang[3],
                             int32_t armour);
/* The machine of somebody else says that he has no hit points any more (0x467554). */
void ow_combat_peer_died(ow_sim *sim, int slot);
/* It has told of a shot (0x4718B8, 0x471A70). weapon: which one it was, in his slot number mount.
 * at: the sort of his target, 1 for one of the list of all, and its place there. */
void ow_combat_peer_fires(ow_sim *sim, int slot, int mount, int32_t weapon, const int16_t at[2]);

/* Whether somebody at pos stands in a fire (burn_zone_check, 0x433A14), and
 * who threw it. Every update costs him a point: a player at the end of his own
 * (0x4706C6), the members of the squads at the end of theirs (0x453E16). */
int ow_combat_in_fire(const ow_sim *sim, const int32_t pos[3], int *owner_slot);

/* Read-only access to the napalm pools and MP goal locations (for renderer/tests). */
const ow_combat_state *ow_combat_get_state(const ow_sim *sim);

#ifdef __cplusplus
}
#endif

#endif /* OW_COMBAT_H */

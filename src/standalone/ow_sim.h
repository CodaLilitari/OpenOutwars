#ifndef OW_SIM_H
#define OW_SIM_H

/* OpenOutwars Phase 4: Deterministic 64-bit Fixed-Timestep Simulation Core.
 *
 * Pure C11, zero blocking loops, zero SDL/GL/OS dependencies.
 * Shared identically by:
 *   - Interactive desktop standalone (`openoutwars`)
 *   - Headless CLI & replay regression runner (`openoutwars --headless`)
 *   - Agent MCP server (`openoutwars-mcp`)
 *   - Browser WebAssembly + WebGL 2 build (`emscripten_set_main_loop`)
 */

#include "renderer/ow_sha256.h"
#include "standalone/ow_body_core.h"
#include "standalone/ow_doors.h"
#include "standalone/ow_effects.h"
#include "standalone/ow_formats.h"
#include "standalone/ow_looks.h"
#include "standalone/ow_mission_core.h"
#include "standalone/ow_peers.h"
#include "standalone/ow_picture.h"
#include "standalone/ow_proj_core.h"
#include "standalone/ow_script_fx.h"
#include "standalone/ow_music.h"
#include "standalone/ow_sounds.h"
#include "standalone/ow_structures.h"
#include "standalone/ow_target_lock.h"
#include "vfs/ow_pe_rsrc.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_SIM_DEFAULT_DT_MS      33u
#define OW_SIM_MAX_PROJECTILES    90u /* OW_PROJ_POOL */
#define OW_SIM_TEXT_LOG_CAP       16u

/* Stage 2 additive capacity constants */
#define OW_SIM_MAX_PLAYERS        8u
#define OW_SIM_SUIT_CLASSES       5u
#define OW_SIM_PLAYER_AREAS       24u /* 0xA026A2 list cap in player_spawn_finalize (0x482940) */
#define OW_SIM_MAX_WEAPON_SLOTS   6u
#define OW_SIM_MAX_CTF_FLAGS      2u
#define OW_SIM_MAX_AUDIO_EVENTS   256u
#define OW_SIM_MAX_FX_EVENTS      64u

/* Mission result codes matching outwars.exe (1 = dead, 4 = victory, 5 = failed). */
enum {
    OW_MISSION_RUNNING     = 0,
    OW_MISSION_PLAYER_DEAD = 1,
    OW_MISSION_VICTORY     = 4,
    OW_MISSION_FAILED      = 5
};

/* What a player does, a bit for each (ow_sim_input.actions). The numbers are those of the
 * original's own actions (0x527CAC), where it has one. It has some twice, one for him on foot and
 * one for his wings, and a key can do both: only what fits him at the moment counts. */
#define OW_SIM_ACT(bit)             (UINT64_C(1) << (bit))
#define OW_SIM_ACT_FORWARD          OW_SIM_ACT(0)  /* 0x22 */
#define OW_SIM_ACT_BACK             OW_SIM_ACT(1)  /* 0x23 */
#define OW_SIM_ACT_STRAFE_LEFT      OW_SIM_ACT(2)  /* 0x26 */
#define OW_SIM_ACT_STRAFE_RIGHT     OW_SIM_ACT(3)  /* 0x27 */
#define OW_SIM_ACT_TURN_LEFT        OW_SIM_ACT(4)  /* 0x24 */
#define OW_SIM_ACT_TURN_RIGHT       OW_SIM_ACT(5)  /* 0x25 */
#define OW_SIM_ACT_JUMP             OW_SIM_ACT(6)  /* 0x2E: his jets */
#define OW_SIM_ACT_CROUCH           OW_SIM_ACT(7)  /* 0x2F: he walks instead of running */
#define OW_SIM_ACT_FIRE_PRIMARY     OW_SIM_ACT(8)  /* 0x31: the weapon in his hand */
#define OW_SIM_ACT_FIRE_SECONDARY   OW_SIM_ACT(9)  /* 0x3B: the second one, OW_SIM_ACT_FIRE_WEAPON(1) */
#define OW_SIM_ACT_CAMERA_TOGGLE    OW_SIM_ACT(10)
#define OW_SIM_ACT_GLIDER           OW_SIM_ACT(12) /* 0x30 */
#define OW_SIM_ACT_WEAP_NEXT        OW_SIM_ACT(14) /* 0x32 */
#define OW_SIM_ACT_WEAP_PREV        OW_SIM_ACT(15) /* 0x33 */
#define OW_SIM_ACT_QUICK_TURN       OW_SIM_ACT(16) /* 0x61: he turns round */
#define OW_SIM_ACT_REMOTE_DET       OW_SIM_ACT(17)
#define OW_SIM_ACT_SUIT_NEXT        OW_SIM_ACT(19)
/* The player's commands to his squad, and the menu of them (0x5B). The menu's
 * letters give the same actions while it is open (ow_sim_step). */
#define OW_SIM_ACT_SQUAD_MENU       OW_SIM_ACT(20)
#define OW_SIM_ACT_SQUAD_ATTACK     OW_SIM_ACT(21) /* his target; without one, a hunt */
#define OW_SIM_ACT_SQUAD_HUNT       OW_SIM_ACT(22)
#define OW_SIM_ACT_SQUAD_REJOIN     OW_SIM_ACT(23)
#define OW_SIM_ACT_SQUAD_HOLD       OW_SIM_ACT(24)
#define OW_SIM_ACT_SQUAD_WITHDRAW   OW_SIM_ACT(25)
#define OW_SIM_ACT_SQUAD_FIRE       OW_SIM_ACT(26) /* cease fire, and the next time fire at will */
/* His target: whoever is nearest to the middle of the view, and nobody */
#define OW_SIM_ACT_LOCK             OW_SIM_ACT(27) /* 0x40 */
#define OW_SIM_ACT_UNLOCK           OW_SIM_ACT(28) /* 0x41 */
/* With his wings out */
#define OW_SIM_ACT_NOSE_DOWN        OW_SIM_ACT(29) /* 0x28 */
#define OW_SIM_ACT_NOSE_UP          OW_SIM_ACT(30) /* 0x29 */
#define OW_SIM_ACT_BANK_LEFT        OW_SIM_ACT(31) /* 0x2A */
#define OW_SIM_ACT_BANK_RIGHT       OW_SIM_ACT(32) /* 0x2B */
#define OW_SIM_ACT_ROLL_LEFT        OW_SIM_ACT(33) /* 0x2C */
#define OW_SIM_ACT_ROLL_RIGHT       OW_SIM_ACT(34) /* 0x2D */
/* Where he aims, away from where he goes */
#define OW_SIM_ACT_AIM_UP           OW_SIM_ACT(35) /* 0x42 */
#define OW_SIM_ACT_AIM_DOWN         OW_SIM_ACT(36) /* 0x43 */
#define OW_SIM_ACT_AIM_LEFT         OW_SIM_ACT(37) /* 0x44 */
#define OW_SIM_ACT_AIM_RIGHT        OW_SIM_ACT(38) /* 0x45 */
#define OW_SIM_ACT_AIM_CENTER       OW_SIM_ACT(39) /* 0x46: straight ahead again */
#define OW_SIM_ACT_AIM_ONLY         OW_SIM_ACT(40) /* 0x47: while it is down the mouse does not turn him */
#define OW_SIM_ACT_AIM_TOGGLE       OW_SIM_ACT(41) /* 0x48: the same from one time to the next */
#define OW_SIM_ACTS_AIM             (OW_SIM_ACT(42) - OW_SIM_ACT(35)) /* all seven of these */
/* The weapon in one of his six slots, 0 to 5: he takes it in his hand (0x34 to 0x39), or
 * fires it whatever he has there (0x3A to 0x3F) */
#define OW_SIM_ACT_WEAPON(slot)     OW_SIM_ACT(42 + (slot))
#define OW_SIM_ACT_FIRE_WEAPON(slot) OW_SIM_ACT(48 + (slot))
#define OW_SIM_ACT_LIGHT            OW_SIM_ACT(54) /* 0x56: his lantern, in the two missions that give him one */

/* What a stick does, and W, S, A and D: he walks and steps aside, and on his wings he dives, pulls
 * up and banks */
#define OW_SIM_STICK_UP             (OW_SIM_ACT_FORWARD | OW_SIM_ACT_NOSE_DOWN)
#define OW_SIM_STICK_DOWN           (OW_SIM_ACT_BACK | OW_SIM_ACT_NOSE_UP)
#define OW_SIM_STICK_LEFT           (OW_SIM_ACT_STRAFE_LEFT | OW_SIM_ACT_BANK_LEFT)
#define OW_SIM_STICK_RIGHT          (OW_SIM_ACT_STRAFE_RIGHT | OW_SIM_ACT_BANK_RIGHT)

/* Simulation physics mode: LEGACY preserves Phase 4 baseline hashes;
 * PARITY enables Stage 2 outwars.exe 5-suit / 40-weapon / glider physics. */
typedef enum ow_sim_physics_mode {
    OW_SIM_PHYSICS_LEGACY = 0,
    OW_SIM_PHYSICS_PARITY = 1
} ow_sim_physics_mode;

/* Multiplayer game modes matching .MIS game_type (0..5). */
typedef enum ow_mp_mode {
    OW_MP_MODE_FFA          = 0,
    OW_MP_MODE_ASSASSIN     = 1,
    OW_MP_MODE_SMEAR_CYBORG = 2,
    OW_MP_MODE_TEAM_WAR     = 3,
    OW_MP_MODE_CTF          = 4,
    OW_MP_MODE_RUGBY        = 5
} ow_mp_mode;

/* CTF flag / carrier state */
typedef enum ow_flag_carrier_state {
    OW_FLAG_AT_BASE = 0,
    OW_FLAG_CARRIED = 1,
    OW_FLAG_DROPPED = 2
} ow_flag_carrier_state;

typedef struct ow_flag_state {
    int32_t active;
    int32_t team;          /* 0 = blue (2810 / base 0xC21), 1 = red (2811 / base 0xC22) */
    int32_t state;         /* ow_flag_carrier_state */
    int32_t carrier_slot;  /* -1 if not carried, else 0..7 */
    int32_t home_pos[3];
    int32_t pos[3];
    int32_t drop_timer_ms;
} ow_flag_state;

/* What a missile or a seeker flies at. The original has a pointer to a
 * position there, which it keeps whatever becomes of the owner. */
typedef enum ow_aim_kind {
    OW_AIM_NOTHING = 0,
    OW_AIM_PLAYER,  /* a player, by slot */
    OW_AIM_SQUAD,   /* a squad, by its number in the mission */
    OW_AIM_ACTOR,   /* a squad's member, by its place in the actor table */
    OW_AIM_SHOT,    /* a decoy grenade, by its place in the pool of shots */
    OW_AIM_PLACE    /* a place that stays */
} ow_aim_kind;

typedef struct ow_aim {
    int32_t kind;   /* ow_aim_kind */
    int32_t index;
    int32_t pos[3]; /* where it was last seen */
} ow_aim;

/* Stage 2 per-player combat, suit, glider & animation extension */
typedef struct ow_player_combat_ext {
    int32_t suit_class;          /* 0=Infantry, 1=Scout, 2=Combat, 3=Assault, 4=Dreadnaut */
    int32_t gender;              /* 0=Male, 1=Female */
    int32_t active_weapon_slot;  /* 0..5 */
    int32_t weapon_ids[OW_SIM_MAX_WEAPON_SLOTS];      /* 0..39 or -1 */
    int32_t weapon_ammo[OW_SIM_MAX_WEAPON_SLOTS];
    int32_t weapon_max_ammo[OW_SIM_MAX_WEAPON_SLOTS];
    int32_t weapon_cd_ticks[OW_SIM_MAX_WEAPON_SLOTS];
    int32_t salvo;               /* 1 while the rest of five swarm missiles are leaving (+0x460A) */
    int32_t remote_mine_out;     /* +0x4616: the next press sets the remote mine off */
    int32_t pulse_regen_ticks;
    int32_t glider_active;       /* 1 = wings deployed (body[0x05]) */
    int32_t glider_stalled;      /* 1 = speed <= 0xB0 until > 0x230 */
    float   glider_speed;        /* forward airspeed (max 0x8D0) */
    int32_t air_frames;          /* airborne ticks for fall damage (>7 && vz<-0x5E0) */
    int32_t jet_recharge_tick;   /* modulo 2 grounded / modulo 8 airborne */
    int32_t radar_sig;           /* +0x12: how clearly he shows on the scanners */
    int32_t fired;               /* +0x4608: he has shot since that was last worked out */
    int32_t flash;               /* +0x4609: his gun has flashed in this update */
    int32_t sensor_shield_ticks; /* item 2640 (0x2A30 = 10800t) */
    int32_t cloak_ticks;         /* item 2630 (0x1C20 = 7200t) */
    int32_t anti_jump_burn_ticks;/* disruptor disable timer (0x3C = 60t) */
    int32_t respawn_ticks;       /* 0 = alive; >0 = pending respawn */
    int32_t respawn_wait_ms;     /* 2000ms MP respawn lock */
    ow_lock lock;                /* whom he has as his target, by the place in combat_lock_list, */
    ow_aim  target;              /* and who and where that is, or OW_AIM_NOTHING */
    int32_t target_in_range;     /* the weapon in use reaches there: the reticle is red */
    int32_t carrying_flag_team;  /* -1 = none, 0 = blue, 1 = red, 2 = cyball/outball */
    int32_t team;                /* 0 = blue/alpha, 1 = red/beta */
    int32_t score;
    int32_t kills;
    int32_t deaths;
    float   anim_time_s;
    int32_t anim_clip_id;

    /* Verified hook player body state (0x428980 / 0x42F8E0 / 0x470EA4) */
    ow_body_state body;
    int32_t       place[3];      /* +0x24: where the other actors have him, that is after his last step. What
                                    his machine says of him moves only his body before the next one. */
    float         sync_yaw_deg;
    float         sync_pitch_deg;
    float         sync_vel[3];
    int32_t       sync_grounded;
    int32_t       sync_glider;
    int           sync_valid;
} ow_player_combat_ext;

/* Typed audio & visual FX event ring buffers (consumed by ow_audio_bridge & ow_render_scene) */
/* What is asked of the sounds (ow_sounds.h) */
typedef struct ow_sim_audio_event {
    uint32_t op;         /* ow_sound_op */
    uint32_t voice;      /* somebody speaks, and sfx_id is what he says (ow_voice_file) */
    int32_t  sfx_id;     /* the number of the sound */
    int32_t  who;        /* the number of whoever makes it, or OW_SOUND_NOBODY */
    int32_t  vol_pct;    /* 0 to 99, or OW_SOUND_AS_IT_IS */
    int32_t  positional; /* it is heard from pos, and not everywhere */
    int32_t  pos[3];
    /* What the mixer is told of a sound that begins or goes on */
    int32_t  loud;         /* vol_pct, or what the sound makes of it */
    int32_t  near_by, far; /* up to where it is as loud as that, and from where on silent (-1: as the mixer has it) */
    float    fades;        /* and how fast it gets less between them */
    int32_t  muffled;      /* it is not heard at all */
    int32_t  music;        /* it goes with the music and has the volume of that, of 65,534. 0: as the other sounds */
} ow_sim_audio_event;

typedef enum ow_sim_fx_event_kind {
    OW_FX_EVT_NONE              = 0,
    OW_FX_EVT_MUZZLE_FLASH      = 1,
    OW_FX_EVT_EXPLOSION         = 2,
    OW_FX_EVT_NAPALM_POOL       = 3,
    OW_FX_EVT_SPARK_HIT         = 4,
    OW_FX_EVT_BEAM_TRACER       = 5,
    OW_FX_EVT_FLARE             = 6,
    OW_FX_EVT_ECM_BURST         = 7,
    OW_FX_EVT_NUKE_FLASH        = 8,
    OW_FX_EVT_DESTRUCT_COLLAPSE = 9
} ow_sim_fx_event_kind;

typedef struct ow_sim_fx_event {
    uint32_t kind;        /* ow_sim_fx_event_kind */
    int32_t  pos[3];
    int32_t  end_pos[3];
    float    radius;
    uint32_t ttl_ms;
    int32_t  weapon_id;
    uint8_t  rgba[4];
} ow_sim_fx_event;

/* Effect flags triggered by Action kind 0 (Multi-Media effect 0..18) */
enum {
    OW_EFF_NUKE          = 1u << 0,
    OW_EFF_BOMBS         = 1u << 1,
    OW_EFF_LIGHTNING     = 1u << 2,
    OW_EFF_FORCE_FIELDS  = 1u << 3,
    OW_EFF_COMETS        = 1u << 4,
    OW_EFF_JETS_DISABLED = 1u << 5
};

typedef struct ow_sim_input {
    uint64_t actions;       /* OW_SIM_ACT_* */
    int32_t  mouse_dx;      /* how far the mouse has gone since the last update, to the right */
    int32_t  mouse_dy;      /* and towards him: at the original's usual sensitivity its own counts */
    uint8_t  dik_keys[256]; /* Optional raw DIK state (0x80 = down) */
    int      has_dik;       /* Non-zero if dik_keys[] should also map to actions */
    int      letters_aim;   /* W, A, S and D aim, as in the original. Else he walks with them */
    int      scripted;      /* Merged actions supplied without a live keyboard */
} ow_sim_input;

typedef struct ow_sim_player {
    int32_t unit_index;     /* Index in mission units table (-1 if synthetic) */
    int32_t pos[3];         /* World position in <<5 units (Outwars native scale) */
    float   pos_frac[3];    /* Sub-unit fractional accumulator for deterministic integration */
    float   vel[3];         /* World velocity (units per second) */
    float   yaw_deg;        /* Compass heading in degrees (0 = +Y North, +90 = +X East) */
    float   pitch_deg;      /* Pitch in degrees (-75..+75) */
    float   roll_deg;
    int32_t hp;
    int32_t max_hp;
    int32_t armor;
    int32_t max_armor;
    int32_t ammo[4];        /* rifle, grenades, mines, missiles */
    int32_t cloak_ms;
    int32_t grounded;
    int32_t jets_enabled;
    int32_t jet_fuel;       /* 0..1000 */
    int32_t fire_cooldown_ms;

    /* Last terrain contact telemetry (matching Phase 2 0x42F8E0 diagnostics) */
    int32_t last_hf_hit;
    int32_t last_hf_depth;
    int32_t last_hf_push[3];
    int32_t last_ground_z;

    /* Previous-tick pose for swept two-point opcode-8 collision (0x4E82E4) */
    int32_t prev_pos[3];
    float   prev_yaw_deg;
    float   prev_pitch_deg;

    /* Stage 2 additive combat/suit/glider state */
    ow_player_combat_ext combat;
} ow_sim_player;

typedef struct ow_sim_remote_player {
    int32_t              active;
    uint32_t             peer_id;
    char                 callsign[64];
    int32_t              alive;
    int32_t              pos[3];
    float                pos_frac[3];
    float                vel[3];
    float                yaw_deg;
    float                pitch_deg;
    float                roll_deg;
    int32_t              hp;
    int32_t              max_hp;
    int32_t              armor;
    int32_t              max_armor;
    int32_t              grounded;
    int32_t              jets_enabled;
    int32_t              jet_fuel;
    int32_t              fire_cooldown_ms;
    ow_sim_input         last_input;
    uint32_t             last_input_seq;
    ow_player_combat_ext combat;
} ow_sim_remote_player;

typedef struct ow_sim_unit {
    char    name[OW_MIS_LABEL_CAP];
    int16_t type_id;
    int32_t side;           /* 0 friend, 1 enemy, 2 neutral */
    uint8_t squad_size;
    uint8_t flags;          /* Original unit flag bits */
    int32_t active;
    int32_t alive;
    int32_t invulnerable;
    int32_t unarmed;
    int32_t is_player;
    int32_t hp;
    int32_t max_hp;
    int32_t pos[3];
    float   pos_frac[3];
    float   yaw_deg;
    int32_t active_order;   /* Index into mission.units[i].orders (-1 if none) */
    int32_t route_step;     /* Current index into target==3 point list */
    int32_t last_nav_hit;   /* Last nav index reached to avoid duplicate triggers */

    /* Stage 2 additive AI & animation fields */
    int32_t  armor;
    uint16_t class_code;
    uint8_t  formation;
    int32_t  lod_materialized;
    int32_t  target_unit;
    int32_t  target_player;
    int32_t  fire_cd_ticks;
    int32_t  radar_sig;
    int32_t  ai_state;
    float    anim_time_s;
    int32_t  anim_clip_id;
    int32_t  wingman_count;   /* s[0xA5] SP player wingman count (mission.squadmates >= 0) */
    uint32_t arrived_members; /* actor +0x46 latches for this waypoint */
    int32_t  fire_sig_ticks;  /* Firing radar signature bonus timer (+300, 0x46E974) */
} ow_sim_unit;

typedef struct ow_sim_pickup {
    int32_t item_id;
    int32_t visible_range;
    int32_t collision_range;
    int32_t pos[3];
    int32_t active;
    int32_t respawn_ms;
    int32_t hidden;   /* +0x91: set by a negative visible range (pickup_create
                       * 0x46DDA8), cleared when a structure nearby is destroyed */
} ow_sim_pickup;

/* A shot in the air or a mine on the ground: one record of the original's
 * pool (0xF85454) */
typedef struct ow_sim_projectile {
    int32_t active;
    int32_t weapon_id;
    int32_t pos[3];
    int32_t prev_pos[3];       /* +0x0C: where it was before this update */
    ow_proj_motion move;
    int32_t ttl;               /* +0x30: what is left of its life, in 60ths of a second */
    int32_t owner_unit;        /* the squad that shot it, or -1 */
    int32_t owner_member;      /* which of its marines did, or -1 */
    int32_t owner_player_slot; /* the player who did, or -1 */
    int32_t owner_type;        /* +0x32: that squad's type; 0 for a player */
    int32_t damage;            /* +0x38: raw damage, or OW_DMG_MODE_* */
    int32_t min_damage;        /* the least that armour leaves of it */
    int32_t reach;             /* +0x3A: how near it touches somebody */
    int32_t blast;             /* the radius of its blast; 0: it hurts only whom it touches */
    int32_t guided;            /* a missile with a target (+0x14) */
    int32_t sound;             /* +0x36: the number that its sound goes by */
    ow_aim  aim;
    /* The bolt of weapon 34 */
    int32_t left_at[3];        /* where it left (+0xE0 of the bolt), */
    int32_t back;              /* whether it is on its way back there (+0x02 of its mover), */
    int32_t has;               /* and brings somebody along (+0xD9, +0xDA): */
    int32_t has_player, has_squad, has_member; /* a player's slot, or -1 and a squad's member */
    int32_t ttl_ms;            /* these two only where ow_combat.c is not built in */
    float   pos_frac[3];
} ow_sim_projectile;

/* Two players may use the very same suit file at different moments
 * in a motion. Only the skeleton, never the on-disk model, is per slot. */
typedef struct ow_pilot_picture {
    const ow_dpc_scene *suit;
    ow_motion_pose      pose;
    int32_t             clip, time;
    int                 figure; /* he was to be seen in the last picture, which is what his shadow goes by */
} ow_pilot_picture;

/* An end of the mission that is still so many ticks away */
#define OW_SIM_MAX_ENDS 4
typedef struct ow_sim_end {
    int32_t ticks, result;
} ow_sim_end;

typedef struct ow_sim {
    int            loaded;
    char           mission_name[OW_MIS_LABEL_CAP];
    uint32_t       seed;
    uint32_t       rng_state;
    uint32_t       rng_updated; /* as it was when the last update was over, and nothing drawn yet */
    uint32_t       rng_pictured; /* and when its picture's moving parts had gone on */
    uint64_t       tick;
    uint64_t       sim_time_us;
    uint32_t       last_dt_ms;

    int32_t        mission_result; /* OW_MISSION_RUNNING / VICTORY(4) / FAILED(5) */
    ow_sim_end     ends[OW_SIM_MAX_ENDS]; /* 0x954A00: how it will end (ow_sim_ends) */
    int32_t        end_count;
    int32_t        script_ended;   /* 0xA03AB8 */
    int32_t        ended;          /* 0x954A24: it has, with this result, and what comes next is somebody else's */
    int32_t        bonus_count;
    int32_t        countdown_active;
    int64_t        countdown_remaining_us;
    uint32_t       active_effects; /* OW_EFF_* */

    ow_sim_input   input;
    uint64_t       prev_actions;
    int            squad_menu;     /* the menu of his commands to his squad is open (+0x462F) */
    uint8_t        squad_keys;     /* which of its letters are down, */
    uint8_t        squad_taken;    /* and which of them have chosen and do nothing else until let go */
    ow_sim_player  player;

    uint8_t        flags[OW_MIS_MAX_FLAGS];
    int32_t        counters[OW_MIS_MAX_COUNTERS];
    uint8_t        trigger_fired[OW_MIS_MAX_TRIGGERS];
    uint32_t       trigger_fire_count[OW_MIS_MAX_TRIGGERS];
    uint32_t       total_triggers_fired;
    int32_t        trigger_depth;  /* nesting of trigger actions now running */

    /* Player nav areas (0xA026A1 count, 0xA026A2 nav indices, 0xA026BA done
     * latches): the nav points of the player unit's point and point-list
     * orders (player_spawn_finalize 0x482940), tested every tick against each
     * player's position by trigger_player_area_tick (0x485EB8). */
    uint8_t        player_area_count;
    uint8_t        player_area_nav[OW_SIM_PLAYER_AREAS];
    uint8_t        player_area_done[OW_SIM_PLAYER_AREAS];

    uint32_t       unit_count;
    ow_sim_unit    units[OW_MIS_MAX_UNITS];

    uint32_t       pickup_count;
    ow_sim_pickup  pickups[OW_MIS_MAX_PICKUPS];

    ow_sim_projectile projectiles[OW_SIM_MAX_PROJECTILES];

    uint32_t       text_log_count;
    char           text_log[OW_SIM_TEXT_LOG_CAP][OW_MIS_STR_CAP];
    uint32_t       text_gone;  /* how many of these have left the screen */
    int32_t        text_ticks; /* how long the first of the rest has been on it */

    /* Mission & world collision assets (owned by ow_sim) */
    ow_mis_mission mission;
    ow_dpc_scene   dpc;
    const ow_dpc_scene *actor_model[OW_MIS_MAX_UNITS]; /* borrowed from the game */
    const ow_dpc_scene *suit_model[2]; /* the mission's suit for a man and for a woman */
    int32_t suit_radius[2]; /* and their bounds, for the shots */
    const ow_mc_motion *suit_motion[2]; /* borrowed arrays of 30 motion slots, for any suit */
    ow_col_crowd   crowd; /* where everybody's visual was at the end of the last frame */
    ow_body_camera camera; /* the local player's, after the last step */
    int32_t        ear[3]; /* 0xF8C2B8: from where the actors' sounds are heard, the camera
                              of the frame before; 0 in the first one */
    int32_t        actor_radius[OW_MIS_MAX_UNITS]; /* units.ff, indexed by MIS unit */
    ow_ramps_world ramps;
    ow_col_ramp_query ramp_query; /* 0x657278 */
    int32_t        shot_left;  /* what the shots of this update leave where the player's body looks (0x43134A), or 0 */
    int            has_dpc;
    ow_structures  structures; /* 0x647920 records and the 0xFA5 list (ow_structures.h) */
    ow_doors       doors;      /* the level's doors, lift and key */
    ow_script_fx   script_fx;  /* what the mission's script has set going */
    ow_picture     picture;    /* what moves by itself, as the last picture has left it */
    ow_effects     effects;    /* what smokes, burns and glows */
    ow_looks       looks;      /* and what the shots look like */

    /* Stage 2 additive simulation state (zero breaking changes to Phase 4 fields above) */
    int32_t              physics_mode; /* ow_sim_physics_mode */
    uint8_t              mp_mode;      /* ow_mp_mode (0..5) */
    uint8_t              mp_client;    /* host supplies remote motion and respawns */
    int32_t              local_player_slot; /* 0..7 (default 0) */
    int32_t              mp_score_limit;
    int32_t              mp_team_scores[2];
    int32_t              mp_match_over;
    int32_t              mp_winner_slot;
    ow_sim_remote_player players[OW_SIM_MAX_PLAYERS];
    ow_flag_state        ctf_flags[OW_SIM_MAX_CTF_FLAGS]; /* Note: mission flags[] is above */
    int32_t              cyball_active;
    int32_t              cyball_carrier_slot;
    int32_t              cyball_pos[3];

    uint32_t             audio_event_count;
    ow_sim_audio_event   audio_events[OW_SIM_MAX_AUDIO_EVENTS];
    ow_sounds            sounds;
    ow_music             music;
    uint32_t             fx_event_count;
    ow_sim_fx_event      fx_events[OW_SIM_MAX_FX_EVENTS];

    /* Exact outwars.exe frame clock (0x52CEC0..CC, 0xF8FFE8..F8FFF0) & 0x4843FC 1s timer */
    ow_body_clock          clock;
    int                    clock_exact;
    ow_mission_timer_state mission_timer;
    /* A recorded mission clock (a trace's " c=" token): when set, the next
     * step advances the 0x4843FC total, and the countdown with it, by
     * whatever brings the total to clock_target_us. One step uses it. */
    int                    has_clock_target;
    int64_t                clock_target_us;

    void                *combat_ctx;   /* owned by ow_combat */
    void                *ai_ctx;       /* owned by ow_ai */
    void                *net_ctx;      /* optional back-pointer to ow_net_session */
    ow_peers            *peers;        /* a network game by the original's rules, or NULL (ow_peers.h) */
    const ow_pe_string_table *res_strings; /* optional non-owning owres.dll string table */

    /* The network roster can change suit and gender during a mission.
     * Borrow the models from the game, as for the campaign's suit. */
    const ow_dpc_scene *mp_suits[OW_SIM_SUIT_CLASSES][2];
    int32_t             mp_suit_radius[OW_SIM_SUIT_CLASSES][2]; /* their bounds, for the shots */
    const ow_dpc_scene *thing_model[3]; /* the blue flag, the red one and the ball (2810, 2811, 2802) */
    ow_pilot_picture    pilot_picture[OW_SIM_MAX_PLAYERS];
} ow_sim;

/* Lifecycle */
void ow_sim_init(ow_sim *sim);
void ow_sim_destroy(ow_sim *sim);

/* Load parsed mission + optional DPC scene & GPC/RPC ramps (takes ownership of dpc). */
int  ow_sim_load(ow_sim *sim, const char *mission_name,
                 const ow_mis_mission *mis,
                 ow_dpc_scene *dpc_move_in,
                 const ow_ramps_world *ramps_opt,
                 uint32_t seed);

/* Reset simulation state back to frame 0 with the given seed (without reloading files). */
void ow_sim_reset(ow_sim *sim, uint32_t seed);

/* Input & deterministic single-frame simulation tick (zero blocking!). */
void ow_sim_set_input(ow_sim *sim, const ow_sim_input *in);
/* Merge the action mask and held scan codes, also used for agent receipts. */
uint64_t ow_sim_resolve_actions(const ow_sim_input *in);

/* How far off the radar and the lock on a target pick somebody up: so many
 * hundredths of his signature (0x748508), by the mission */
int32_t ow_sim_sensor_percent(const ow_sim *sim);
void ow_sim_step(ow_sim *sim, uint32_t dt_ms);
void ow_sim_step_us(ow_sim *sim, uint32_t dt_us);
void ow_sim_step_exact(ow_sim *sim, int32_t dt_ticks, uint32_t dt_us);

/* Direct combat/scripting event injectors (also used by projectiles and unit tests). */
/* Damage, after the armour, to a squad that is not tracked member by member. */
void ow_sim_damage_unit(ow_sim *sim, uint32_t unit_idx, int32_t damage);
/* What a member's damage slot leaves with his unit: hit points gone, perhaps
 * none (0x4547A1), and the death of the last one alive (0x453F4B). Both post
 * their event. */
void ow_sim_unit_hit(ow_sim *sim, uint32_t unit_idx, int32_t lost);
void ow_sim_unit_dies(ow_sim *sim, uint32_t unit_idx);

/* Stage 2 physics mode, multiplayer input, trigger/message & audio/FX ring buffer helpers. */
void     ow_sim_set_res_strings(ow_sim *sim, const ow_pe_string_table *tbl);
void     ow_sim_set_physics_mode(ow_sim *sim, int32_t mode);
int32_t  ow_sim_get_physics_mode(const ow_sim *sim);
void     ow_sim_set_player_input(ow_sim *sim, int32_t player_slot, const ow_sim_input *in);
void     ow_sim_sync_local_player_to_slot(ow_sim *sim);
void     ow_sim_sync_slot_to_local_player(ow_sim *sim);
void     ow_sim_broadcast_trigger_event(ow_sim *sim, uint8_t kind,
                                        int32_t ea, int32_t eb, int32_t ec, int32_t ed);
void     ow_sim_push_text_message(ow_sim *sim, const char *msg);

/* The mission ends like that in so many ticks (0x47AC6C). Until then it goes on, and another end can come
 * before this one. What has been said first is mission_result until one of them has come. No ticks:
 * a death, or he has stayed outside for too long, which ends nothing once the script has (0x4843C4). */
void     ow_sim_ends(ow_sim *sim, int32_t result, int32_t ticks);
#define OW_SIM_SCRIPT_END_TICKS 0x2D0 /* so long a mission goes on after the script has ended it (0x4858D4) */
void     ow_sim_push_text_resource(ow_sim *sim, uint32_t id); /* a string of owres.dll */
/* The areas of the script that a player stands in (0x485EB8) */
void     ow_sim_player_area_tick(ow_sim *sim, const int32_t pos[3]);
uint32_t ow_sim_drain_audio_events(ow_sim *sim, ow_sim_audio_event *out_evs, uint32_t max_evs);
void     ow_sim_push_fx_event(ow_sim *sim, const ow_sim_fx_event *ev);
uint32_t ow_sim_drain_fx_events(ow_sim *sim, ow_sim_fx_event *out_evs, uint32_t max_evs);

/* The game's rand() (0x4C65D9) on rng_state: a 15-bit value, 0..0x7FFF. */
uint32_t ow_sim_next_rand(ow_sim *sim);

/* Where the player's camera is, and its axes to the right, ahead and up, each
 * 4096 long */
void ow_sim_camera(const ow_sim *sim, int32_t pos[3], int32_t axes[9]);

/* Compute canonical SHA-256 state digest across all simulation state. */
void ow_sim_compute_state_hash(const ow_sim *sim, char out_hex[OW_SHA256_HEX_SIZE]);

/* Serialize full JSON snapshot (tick, player, mission_result, units, flags, counters,
 * fired triggers, switches, state_hash). Returns bytes written (excluding NUL) or -1. */
int  ow_sim_serialize_state_json(const ow_sim *sim, char *out_buf, size_t out_cap);

#ifdef __cplusplus
}
#endif

#endif /* OW_SIM_H */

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
#include "standalone/ow_formats.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_SIM_DEFAULT_DT_MS      33u
#define OW_SIM_MAX_PROJECTILES    64u
#define OW_SIM_TEXT_LOG_CAP       16u
#define OW_SIM_AUDIO_QUEUE_CAP    16u

/* Mission result codes matching outwars.exe (RESULT ret=4 on victory). */
enum {
    OW_MISSION_RUNNING  = 0,
    OW_MISSION_VICTORY  = 4,
    OW_MISSION_FAILED   = 5
};

/* Digital action bitmask for ow_sim_input.actions */
enum {
    OW_SIM_ACT_FORWARD        = 1u << 0,
    OW_SIM_ACT_BACK           = 1u << 1,
    OW_SIM_ACT_STRAFE_LEFT    = 1u << 2,
    OW_SIM_ACT_STRAFE_RIGHT   = 1u << 3,
    OW_SIM_ACT_TURN_LEFT      = 1u << 4,
    OW_SIM_ACT_TURN_RIGHT     = 1u << 5,
    OW_SIM_ACT_JUMP           = 1u << 6,
    OW_SIM_ACT_CROUCH         = 1u << 7,
    OW_SIM_ACT_FIRE_PRIMARY   = 1u << 8,
    OW_SIM_ACT_FIRE_SECONDARY = 1u << 9,
    OW_SIM_ACT_CAMERA_TOGGLE  = 1u << 10,
    OW_SIM_ACT_USE            = 1u << 11
};

/* Camera modes */
enum {
    OW_CAM_THIRD_PERSON = 0,
    OW_CAM_FIRST_PERSON = 1,
    OW_CAM_FREE         = 2
};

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
    uint32_t actions;       /* Bitmask of OW_ACT_* */
    float    mouse_dx;      /* Yaw turn delta (pixels / units) */
    float    mouse_dy;      /* Pitch delta (pixels / units) */
    uint8_t  dik_keys[256]; /* Optional raw DIK state (0x80 = down) */
    int      has_dik;       /* Non-zero if dik_keys[] should also map to actions */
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
    int32_t camera_mode;    /* OW_CAM_* */
    int32_t fire_cooldown_ms;

    /* Last terrain contact telemetry (matching Phase 2 0x42F8E0 diagnostics) */
    int32_t last_hf_hit;
    int32_t last_hf_depth;
    int32_t last_hf_push[3];
    int32_t last_ground_z;
} ow_sim_player;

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
} ow_sim_unit;

typedef struct ow_sim_pickup {
    int32_t item_id;
    int32_t visible_range;
    int32_t collision_range;
    int32_t pos[3];
    int32_t active;
    int32_t respawn_ms;
} ow_sim_pickup;

typedef struct ow_sim_projectile {
    int32_t active;
    int32_t owner_unit;
    int32_t pos[3];
    float   pos_frac[3];
    float   vel[3];
    int32_t damage;
    int32_t ttl_ms;
} ow_sim_projectile;

typedef struct ow_sim {
    int            loaded;
    char           mission_name[OW_MIS_LABEL_CAP];
    uint32_t       seed;
    uint32_t       rng_state;
    uint64_t       tick;
    uint64_t       sim_time_us;
    uint32_t       last_dt_ms;

    int32_t        mission_result; /* OW_MISSION_RUNNING / VICTORY(4) / FAILED(5) */
    int32_t        bonus_count;
    int32_t        countdown_active;
    int64_t        countdown_remaining_us;
    uint32_t       active_effects; /* OW_EFF_* */

    ow_sim_input   input;
    uint32_t       prev_actions;
    ow_sim_player  player;

    uint8_t        flags[OW_MIS_MAX_FLAGS];
    int32_t        counters[OW_MIS_MAX_COUNTERS];
    uint8_t        trigger_fired[OW_MIS_MAX_TRIGGERS];
    uint32_t       trigger_fire_count[OW_MIS_MAX_TRIGGERS];
    uint32_t       total_triggers_fired;

    uint32_t       unit_count;
    ow_sim_unit    units[OW_MIS_MAX_UNITS];

    uint32_t       pickup_count;
    ow_sim_pickup  pickups[OW_MIS_MAX_PICKUPS];

    ow_sim_projectile projectiles[OW_SIM_MAX_PROJECTILES];

    uint32_t       text_log_count;
    char           text_log[OW_SIM_TEXT_LOG_CAP][OW_MIS_STR_CAP];

    uint32_t       audio_queue_count;
    int32_t        audio_queue[OW_SIM_AUDIO_QUEUE_CAP];

    /* Mission & world collision assets (owned by ow_sim) */
    ow_mis_mission mission;
    ow_dpc_scene   dpc;
    ow_ramps_world ramps;
    int            has_dpc;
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
void ow_sim_step(ow_sim *sim, uint32_t dt_ms);

/* Direct combat/scripting event injectors (also used by projectiles and unit tests). */
void ow_sim_damage_unit(ow_sim *sim, uint32_t unit_idx, int32_t damage);
void ow_sim_damage_destructible(ow_sim *sim, uint16_t special_id, int32_t damage, int destroy);

/* Drain pending audio clip IDs triggered by Action kind 0 (returns count copied). */
uint32_t ow_sim_drain_audio_cues(ow_sim *sim, int32_t *out_ids, uint32_t max_ids);

/* Deterministic seeded PRNG step (exposed for tests). */
uint32_t ow_sim_next_rand(ow_sim *sim);

/* Compute camera eye, look-at target, and up vector in world coordinates. */
void ow_sim_get_camera(const ow_sim *sim, float eye[3], float target[3], float up[3]);

/* Compute canonical SHA-256 state digest across all simulation state. */
void ow_sim_compute_state_hash(const ow_sim *sim, char out_hex[OW_SHA256_HEX_SIZE]);

/* Serialize full JSON snapshot (tick, player, mission_result, units, flags, counters,
 * fired triggers, switches, state_hash). Returns bytes written (excluding NUL) or -1. */
int  ow_sim_serialize_state_json(const ow_sim *sim, char *out_buf, size_t out_cap);

#ifdef __cplusplus
}
#endif

#endif /* OW_SIM_H */

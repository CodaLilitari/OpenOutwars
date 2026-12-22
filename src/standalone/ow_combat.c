/* OpenOutwars Stage 2: Full Phase 2 Combat, Suit Physics, Ballistics,
 * Pickups, and All 6 Multiplayer Rulesets.
 *
 * Implements every function declared in `src/standalone/ow_combat.h`.
 * Pure C11, deterministic (uses ow_sim_next_rand only), zero OS/SDL/GL deps.
 */

#include "standalone/ow_combat.h"

#include "platform/ow_dik_map.h"
#include "standalone/ow_ai.h"
#include "standalone/ow_collide.h"
#include "standalone/ow_proj_core.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef OW_PI_F
#define OW_PI_F 3.14159265358979323846f
#endif

#define OW_COMBAT_CTF_TOUCH_RADIUS    320
#define OW_COMBAT_CTF_RETURN_MS       15000
#define OW_COMBAT_ECM_LURE_DIST       0x2580 /* 9600 world units (mission.c:20915) */
#define OW_COMBAT_BALLISTIC_GRAV      1152.0f /* 0x480 world units/s^2 (mission.c:20877) */
#define OW_COMBAT_BALLISTIC_TERM_VZ   (-4096.0f) /* 0xC5800000 (0x45167C) */
#define OW_COMBAT_NAPALM_DOT_TICKS    10
#define OW_COMBAT_CLUSTER_COUNT       8
#define OW_COMBAT_CLUSTER_RAW_DMG     6
#define OW_COMBAT_CLUSTER_MIN_DMG     3
#define OW_COMBAT_CLUSTER_SPLASH      0x68 /* 104 (0x4AD66E) */
#define OW_COMBAT_CLUSTER_IMPULSE     0x40 /* 64  (0x4AD687) */
#define OW_COMBAT_CLUSTER_TTL_MS      3000 /* 0xB4 = 180 ticks (0x4AD65F) */

typedef struct ow_combat_ctx {
    ow_combat_state state; /* Must stay first for clean ow_combat_get_state() */
    uint32_t        prev_actions[OW_SIM_MAX_PLAYERS];
    int32_t         crouch_toggled[OW_SIM_MAX_PLAYERS];
    int32_t         jet_tick_counter[OW_SIM_MAX_PLAYERS];
    int32_t         weapon_regen_ticks[OW_SIM_MAX_PLAYERS][OW_SIM_MAX_WEAPON_SLOTS];
    float           knock_vel[OW_SIM_MAX_PLAYERS][2];
    int32_t         prev_pos[OW_SIM_MAX_PLAYERS][3];
    float           prev_yaw_deg[OW_SIM_MAX_PLAYERS];
    float           prev_pitch_deg[OW_SIM_MAX_PLAYERS];
    int32_t         team_wipe_awarded[2];
    int32_t         in_step;
} ow_combat_ctx;

/* ---------------------------------------------------------------------------
 * Internal Math & Utility Helpers
 * --------------------------------------------------------------------------- */

static float combat_norm_deg(float d)
{
    if (!isfinite(d)) return 0.0f;
    if (fabsf(d) >= 3600.0f) {
        d = fmodf(d + 180.0f, 360.0f);
        if (d < 0.0f) d += 360.0f;
        return d - 180.0f;
    }
    while (d >= 180.0f) d -= 360.0f;
    while (d < -180.0f) d += 360.0f;
    return d;
}

static float combat_clampf(float v, float lo, float hi)
{
    if (!isfinite(v)) return (lo <= 0.0f && hi >= 0.0f) ? 0.0f : lo;
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static int32_t combat_d_to_i32(double v)
{
    if (!isfinite(v)) return 0;
    if (v >= 2147483647.0) return 2147483647;
    if (v <= -2147483647.0) return -2147483647;
    return (int32_t)v;
}

static int32_t combat_lround_i32(double v)
{
    if (!isfinite(v)) return 0;
    if (v >= 2147483647.0) return 2147483647;
    if (v <= -2147483647.0) return -2147483647;
    return (int32_t)llround(v);
}

static int32_t combat_clamp_i64_i32(int64_t v)
{
    if (v > 2147483647) return 2147483647;
    if (v < -2147483647) return -2147483647;
    return (int32_t)v;
}

static int32_t combat_sat_add_i32(int32_t a, int32_t b)
{
    return combat_clamp_i64_i32((int64_t)a + (int64_t)b);
}

static int32_t combat_dist_2d(const int32_t a[3], const int32_t b[3])
{
    double dx = (double)a[0] - (double)b[0];
    double dy = (double)a[1] - (double)b[1];
    double d  = sqrt(dx * dx + dy * dy);
    if (!isfinite(d) || d >= 2147483647.0) return 2147483647;
    return (int32_t)d;
}

static double combat_dist_3d_d(double ax, double ay, double az,
                               double bx, double by, double bz)
{
    double dx = ax - bx;
    double dy = ay - by;
    double dz = az - bz;
    double m  = fabs(dx);
    if (fabs(dy) > m) m = fabs(dy);
    if (fabs(dz) > m) m = fabs(dz);
    if (!isfinite(m)) return 1e30;
    if (m == 0.0) return 0.0;
    dx /= m;
    dy /= m;
    dz /= m;
    return m * sqrt(dx * dx + dy * dy + dz * dz);
}

static float combat_dist_3d_f(float ax, float ay, float az,
                              float bx, float by, float bz)
{
    double d = combat_dist_3d_d((double)ax, (double)ay, (double)az,
                                (double)bx, (double)by, (double)bz);
    if (!isfinite(d) || d > 1e30) return 1e30f;
    return (float)d;
}

static uint32_t combat_clamp_dt_ms(uint32_t dt_ms)
{
    if (dt_ms == 0u) return OW_SIM_DEFAULT_DT_MS;
    if (dt_ms > 60000u) return 60000u;
    return dt_ms;
}

static int32_t combat_ms_to_ticks(uint32_t dt_ms)
{
    int32_t t;
    if (dt_ms > 60000u) dt_ms = 60000u;
    t = (int32_t)((dt_ms * OW_COMBAT_TICKS_PER_SEC + 500u) / 1000u);
    return (t < 1) ? 1 : t;
}

static int combat_valid_slot(int slot)
{
    return (slot >= 0 && (uint32_t)slot < OW_SIM_MAX_PLAYERS);
}

static ow_combat_ctx *combat_ctx_get(ow_sim *sim)
{
    if (sim == NULL) return NULL;
    if (sim->combat_ctx == NULL) {
        if (ow_combat_init(sim) != 0) return NULL;
    }
    return (ow_combat_ctx *)sim->combat_ctx;
}

static void combat_push_sfx(ow_sim *sim, uint32_t kind, int32_t sfx_id,
                            int32_t param, int positional, const int32_t pos[3],
                            int32_t vol_pct, int32_t source_slot)
{
    ow_sim_audio_event ev;
    if (sim == NULL) return;
    memset(&ev, 0, sizeof(ev));
    ev.kind        = kind;
    ev.sfx_id      = sfx_id;
    ev.param       = param;
    ev.positional  = positional ? 1 : 0;
    if (pos != NULL) {
        ev.pos[0] = pos[0];
        ev.pos[1] = pos[1];
        ev.pos[2] = pos[2];
    }
    ev.vol_pct     = (vol_pct > 0) ? vol_pct : 100;
    ev.source_slot = source_slot;
    ow_sim_push_audio_event(sim, &ev);
}

static void combat_push_fx(ow_sim *sim, uint32_t kind, const int32_t pos[3],
                           const int32_t end_pos[3], float radius,
                           uint32_t ttl_ms, int32_t weapon_id,
                           uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    ow_sim_fx_event fx;
    if (sim == NULL) return;
    memset(&fx, 0, sizeof(fx));
    fx.kind      = kind;
    if (pos != NULL) {
        fx.pos[0] = pos[0];
        fx.pos[1] = pos[1];
        fx.pos[2] = pos[2];
    }
    if (end_pos != NULL) {
        fx.end_pos[0] = end_pos[0];
        fx.end_pos[1] = end_pos[1];
        fx.end_pos[2] = end_pos[2];
    }
    fx.radius    = radius;
    fx.ttl_ms    = ttl_ms;
    fx.weapon_id = weapon_id;
    fx.rgba[0]   = r;
    fx.rgba[1]   = g;
    fx.rgba[2]   = b;
    fx.rgba[3]   = a;
    ow_sim_push_fx_event(sim, &fx);
}

static void combat_sync_local_legacy_fields(ow_sim *sim)
{
    const ow_sim_remote_player *rp;
    int32_t rifle = 0, grenades = 0, mines = 0, missiles = 0;
    uint32_t s;
    int32_t slot;

    if (sim == NULL) return;
    slot = sim->local_player_slot;
    if (!combat_valid_slot(slot)) slot = 0;
    rp = &sim->players[slot];
    if (!rp->active) return;

    ow_sim_sync_slot_to_local_player(sim);

    for (s = 0u; s < OW_SIM_MAX_WEAPON_SLOTS; s++) {
        int32_t wid = rp->combat.weapon_ids[s];
        int32_t am  = rp->combat.weapon_ammo[s];
        if (wid < 0) continue;
        if (wid == 0 || wid == 1 || wid == 4 || wid == 16 || wid == 17) {
            rifle += am;
        } else if (wid == 2 || wid == 10 || wid == 11 || wid == 15 || wid == 18) {
            grenades += am;
        } else if (wid == 6 || wid == 7 || wid == 8 || wid == 9) {
            mines += am;
        } else if (wid == 3 || wid == 5 || wid == 12 || wid == 13) {
            missiles += am;
        }
    }
    sim->player.ammo[0]  = rifle;
    sim->player.ammo[1]  = grenades;
    sim->player.ammo[2]  = mines;
    sim->player.ammo[3]  = missiles;
    sim->player.cloak_ms = combat_clamp_i64_i32(
        ((int64_t)rp->combat.cloak_ticks * 1000) / (int64_t)OW_COMBAT_TICKS_PER_SEC);

    if (sim->player.unit_index >= 0 && (uint32_t)sim->player.unit_index < sim->unit_count) {
        ow_sim_unit *pu = &sim->units[sim->player.unit_index];
        if (pu->wingman_count <= 0) {
            pu->pos[0]  = sim->player.pos[0];
            pu->pos[1]  = sim->player.pos[1];
            pu->pos[2]  = sim->player.pos[2];
            pu->yaw_deg = sim->player.yaw_deg;
            pu->hp      = sim->player.hp;
            pu->max_hp  = sim->player.max_hp;
            pu->alive   = (sim->player.hp > 0) ? 1 : 0;
        }
    }
}

static uint32_t combat_resolve_actions(const ow_sim_input *in)
{
    uint32_t acts;
    if (in == NULL) return 0u;
    acts = in->actions;
    if (in->has_dik) {
        if ((in->dik_keys[OW_DIK_W] & 0x80u) || (in->dik_keys[OW_DIK_UP] & 0x80u)) {
            acts |= OW_SIM_ACT_FORWARD;
        }
        if ((in->dik_keys[OW_DIK_S] & 0x80u) || (in->dik_keys[OW_DIK_DOWN] & 0x80u)) {
            acts |= OW_SIM_ACT_BACK;
        }
        if (in->dik_keys[OW_DIK_A] & 0x80u) acts |= OW_SIM_ACT_STRAFE_LEFT;
        if (in->dik_keys[OW_DIK_D] & 0x80u) acts |= OW_SIM_ACT_STRAFE_RIGHT;
        if (in->dik_keys[OW_DIK_LEFT] & 0x80u) acts |= OW_SIM_ACT_TURN_LEFT;
        if (in->dik_keys[OW_DIK_RIGHT] & 0x80u) acts |= OW_SIM_ACT_TURN_RIGHT;
        if (in->dik_keys[OW_DIK_SPACE] & 0x80u) acts |= OW_SIM_ACT_JUMP;
        if (in->dik_keys[OW_DIK_LCONTROL] & 0x80u) acts |= OW_SIM_ACT_FIRE_PRIMARY;
        if (in->dik_keys[OW_DIK_C] & 0x80u) acts |= OW_SIM_ACT_CAMERA_TOGGLE;
        if (in->dik_keys[OW_DIK_G] & 0x80u) acts |= OW_SIM_ACT_GLIDER;
        if (in->dik_keys[OW_DIK_R] & 0x80u) acts |= OW_SIM_ACT_RELOAD;
        if (in->dik_keys[OW_DIK_E] & 0x80u) acts |= OW_SIM_ACT_WEAP_NEXT;
        if (in->dik_keys[OW_DIK_Q] & 0x80u) acts |= OW_SIM_ACT_WEAP_PREV;
        if (in->dik_keys[OW_DIK_F] & 0x80u) acts |= OW_SIM_ACT_USE_SWITCH;
        if (in->dik_keys[OW_DIK_X] & 0x80u) acts |= OW_SIM_ACT_REMOTE_DET;
    }
    return acts;
}

/* Retail .MIS loadout index -> weapon ID mapper (0x4729B4).
 * Out-of-range indices MUST return -1 (never fall through to top-tier weapons). */
static int32_t combat_map_rifle_weapon(int32_t idx)
{
    switch (idx) {
    case -1: return -1;
    case 0:  return OW_WEAP_AUTO_RIFLE;     /* 1 */
    case 1:  return OW_WEAP_FLAMETHROWER;   /* 16 */
    case 2:  return OW_WEAP_FLECHETTE;      /* 4 */
    case 3:  return OW_WEAP_PLASMA_CANNON;  /* 17 */
    default: return -1;
    }
}

static int32_t combat_map_heavy_weapon(int32_t idx)
{
    switch (idx) {
    case -1: return -1;
    case 0:  return OW_WEAP_ROCKET_POD;      /* 5 */
    case 1:  return OW_WEAP_FRAG_GRENADE;    /* 2 */
    case 2:  return OW_WEAP_GUIDED_MISSILE;  /* 3 */
    case 3:  return OW_WEAP_NAPALM_GRENADE;  /* 18 */
    case 4:  return OW_WEAP_ECM_GRENADE;     /* 10 */
    case 5:  return OW_WEAP_SWARM_MISSILE;   /* 13 */
    case 6:  return OW_WEAP_CLUSTER_GRENADE; /* 11 */
    case 7:  return OW_WEAP_ANTI_JUMP;       /* 12 */
    case 8:  return OW_WEAP_DESIGNATOR;      /* 14 */
    default: return -1;
    }
}

void ow_combat_escort_loadout(int suit, const int32_t weapons[5], int32_t slots[3])
{
    /* 0x412BAB..0x412C3A. The fourth slot requires the same suit
     * to be both 3 and 4, so it always receives -1. */
    slots[0] = OW_WEAP_PULSE_RIFLE;
    slots[1] = weapons ? combat_map_rifle_weapon(weapons[4]) : OW_WEAP_AUTO_RIFLE;
    slots[2] = weapons && suit >= 2 && suit <= 4 ? combat_map_heavy_weapon(weapons[0]) : -1;
}

static int32_t combat_map_mine_weapon(int32_t idx)
{
    switch (idx) {
    case -1: return -1;
    case 0:  return OW_WEAP_TIMED_MINE;   /* 6 */
    case 1:  return OW_WEAP_PROX_MINE;    /* 7 */
    case 2:  return OW_WEAP_REMOTE_MINE;  /* 9 */
    default: return -1;
    }
}

static int combat_in_volume(const ow_sim *sim, uint16_t special_id, const int32_t pos[3])
{
    uint32_t vi;
    if (sim == NULL || !sim->has_dpc) return 0;
    if (sim->dpc.raw_data != NULL) {
        ow_col_point_query_result pq;
        ow_col_world_point_query(&sim->dpc, pos, &pq);
        for (vi = 0u; vi < pq.count; vi++) {
            if ((uint16_t)pq.tags[vi] == special_id) {
                return 1;
            }
        }
        return 0;
    }
    for (vi = 0u; vi < sim->dpc.volume_count; vi++) {
        const ow_dpc_volume *vol = &sim->dpc.volumes[vi];
        if (vol->special_id == special_id && ow_dpc_volume_contains(vol, pos)) {
            return 1;
        }
    }
    return 0;
}

static int combat_query_ground_z(const ow_sim *sim, int32_t wx, int32_t wy, int32_t ref_wz,
                                 int32_t *out_z)
{
    int16_t surf_n[3] = { 0, 0, 4096 };
    int found = 0;
    int32_t best_z = OW_COL_NO_GROUND_Z;
    if (sim == NULL || out_z == NULL) return 0;
    if (sim->has_dpc && sim->dpc.raw_data != NULL) {
        int32_t p_hi[3], p_lo[3];
        ow_col_ray_result ray;
        p_hi[0] = wx; p_hi[1] = wy; p_hi[2] = combat_sat_add_i32(ref_wz, 0xA0);
        p_lo[0] = wx; p_lo[1] = wy; p_lo[2] = combat_sat_add_i32(ref_wz, -0x400);
        if (ow_col_hierarchy_raycast(&sim->dpc, p_hi, p_lo, 0, &ray) &&
            ray.normal[2] < OW_COL_WALKABLE_NZ) {
            best_z = ray.hit_pos[2];
            found = 1;
        }
    } else if (sim->has_dpc && sim->dpc.heightfield_count > 0u) {
        if (ow_dpc_query_heightfield_surface_z(&sim->dpc, wx, wy, ref_wz, &best_z, surf_n)) {
            found = 1;
        }
    }
    if (sim->ramps.loaded) {
        int32_t qpos[3] = { wx, wy, ref_wz };
        ow_col_ramp_ground rg;
        if (ow_col_ramps_ground_at(&sim->ramps, qpos, qpos, &rg) &&
            rg.found && (int32_t)rg.normal[2] < OW_COL_WALKABLE_NZ &&
            (!found || rg.ground_z > best_z)) {
            best_z = rg.ground_z;
            found = 1;
        }
    }
    if (found) {
        *out_z = best_z;
        return 1;
    }
    return 0;
}

/* 0x438070. The probe initialized at 0x438244 sits 320 units below
 * the projectile. Its contact is independent of the player slope limit. */
static int combat_projectile_ground(const ow_sim *sim, const int32_t pos[3],
                                    int32_t *out_z)
{
    ow_col_part part = {0};
    ow_col_hit hits[OW_COL_MAX_PROBES];
    ow_col_ramp_ground ramp;
    int found = 0;
    if (!sim->has_dpc || !sim->dpc.raw_data)
        return combat_query_ground_z(sim, pos[0], pos[1], pos[2], out_z);
    if (sim->ramps.loaded && ow_col_ramps_ground_at(&sim->ramps, pos, pos, &ramp) &&
        ramp.found) {
        *out_z = ramp.ground_z;
        found = 1;
    }
    memcpy(part.pos, pos, sizeof part.pos);
    part.rot[0] = part.rot[4] = part.rot[8] = 4096;
    part.probe_count = 1;
    part.probes[0][2] = -320;
    ow_col_part_collide_world(&sim->dpc, &part, part.rot, pos, 1, hits);
    if (hits[0].hit && !hits[0].source_type && hits[0].normal[2] < -0x400) {
        int32_t push[3], mesh;
        ow_col_collide_push_vec(hits, push);
        mesh = combat_clamp_i64_i32((int64_t)pos[2] - 320 + push[2]);
        if (!found || mesh > *out_z) *out_z = mesh;
        found = 1;
    }
    return found;
}

/* Exact 0x428980 body RNG callback and bidirectional sync helpers */
static int32_t combat_body_rand15(void *user)
{
    return (int32_t)(ow_sim_next_rand((ow_sim *)user) & 0x7FFFu);
}

static void combat_sync_body_to_player(ow_sim_remote_player *rp)
{
    const ow_body_state *b = &rp->combat.body;
    rp->yaw_deg               = (float)b->angles[2] * (360.0f / 4096.0f);
    rp->pitch_deg             = -(float)b->angles[0] * (360.0f / 4096.0f);
    rp->roll_deg              = (float)b->angles[1] * (360.0f / 4096.0f);
    rp->vel[0]                = (float)b->vel[0];
    rp->vel[1]                = (float)b->vel[1];
    rp->vel[2]                = (float)b->vel[2];
    rp->grounded              = (b->airborne == 0u) ? 1 : 0;
    rp->combat.glider_active  = (int32_t)b->glider_active;
    rp->combat.glider_stalled = (int32_t)b->glider_stalled;
    rp->combat.glider_speed   = (float)b->vel[1];
    rp->combat.air_frames     = (int32_t)b->air_frames;
    rp->combat.sync_yaw_deg   = rp->yaw_deg;
    rp->combat.sync_pitch_deg = rp->pitch_deg;
    rp->combat.sync_vel[0]    = rp->vel[0];
    rp->combat.sync_vel[1]    = rp->vel[1];
    rp->combat.sync_vel[2]    = rp->vel[2];
    rp->combat.sync_grounded  = rp->grounded;
    rp->combat.sync_glider    = rp->combat.glider_active;
    rp->combat.sync_valid     = 1;
}

static void combat_sync_player_to_body(ow_sim_remote_player *rp)
{
    ow_body_state *b = &rp->combat.body;
    if (!b->initialized) {
        int16_t ang[3];
        ang[0] = (int16_t)(-combat_lround_i32((double)rp->pitch_deg * (4096.0 / 360.0)));
        ang[1] = (int16_t)(combat_lround_i32((double)rp->roll_deg * (4096.0 / 360.0)));
        ang[2] = (int16_t)(combat_lround_i32((double)rp->yaw_deg * (4096.0 / 360.0)));
        ow_body_init_for_suit(b, rp->combat.suit_class, rp->pos, ang, rp->combat.glider_active);
        combat_sync_body_to_player(rp);
        return;
    }
    if (!rp->combat.sync_valid) {
        return;
    }
    /* Propagate direct caller/test mutations without corrupting exact integer body state */
    if (isfinite(rp->yaw_deg) && fabsf(rp->yaw_deg - rp->combat.sync_yaw_deg) > 1e-4f) {
        int16_t y = ow_body_angle_wrap_16(combat_lround_i32((double)rp->yaw_deg * (4096.0 / 360.0)));
        b->angles[2] = b->move_angles[2] = b->prev_angles[2] = y;
        b->ang_vel[2] = 0;
        ow_col_angles_to_matrix(b->prev_angles, b->obj_rot);
    }
    if (isfinite(rp->pitch_deg) && fabsf(rp->pitch_deg - rp->combat.sync_pitch_deg) > 1e-4f) {
        int16_t p = ow_body_angle_wrap_16(-combat_lround_i32((double)rp->pitch_deg * (4096.0 / 360.0)));
        b->angles[0] = b->move_angles[0] = b->prev_angles[0] = p;
        b->ang_vel[0] = 0;
        ow_col_angles_to_matrix(b->prev_angles, b->obj_rot);
    }
    if (rp->grounded != rp->combat.sync_grounded) {
        b->airborne      = (uint8_t)(rp->grounded ? 0u : 1u);
        b->prev_airborne = b->airborne;
    }
    if (rp->combat.glider_active != rp->combat.sync_glider) {
        b->glider_active = (uint8_t)(rp->combat.glider_active ? 1u : 0u);
    }
    if (isfinite(rp->vel[2]) && fabsf(rp->vel[2] - rp->combat.sync_vel[2]) > 0.5f) {
        b->vel[2] = combat_lround_i32((double)combat_clampf(rp->vel[2], -4000.0f, 4000.0f));
    }
}

/* Helper to drop any carried CTF flag, Cyball, or Outball when a player dies or switches suit */
static void combat_drop_carried_objectives(ow_sim *sim, int player_slot)
{
    ow_combat_ctx *ctx = combat_ctx_get(sim);
    ow_sim_remote_player *rp;
    int f;

    if (ctx == NULL || !combat_valid_slot(player_slot)) return;
    rp = &sim->players[player_slot];

    for (f = 0; f < 2; f++) {
        ow_flag_state *fl = &sim->ctf_flags[f];
        if (fl->active && fl->state == OW_FLAG_CARRIED && fl->carrier_slot == player_slot) {
            fl->state         = OW_FLAG_DROPPED;
            fl->carrier_slot  = -1;
            fl->pos[0]        = rp->pos[0];
            fl->pos[1]        = rp->pos[1];
            fl->pos[2]        = rp->pos[2];
            fl->drop_timer_ms = OW_COMBAT_CTF_RETURN_MS;
            combat_push_sfx(sim, OW_SFX_EVT_FLAG, 0x53, 1, 1, rp->pos, 100, player_slot);
            ow_sim_push_text_message(sim, f == 0 ? "BLUE FLAG DROPPED" : "RED FLAG DROPPED");
        }
    }
    if (sim->mp_mode == OW_MP_MODE_SMEAR_CYBORG && sim->cyball_carrier_slot == player_slot) {
        sim->cyball_carrier_slot = -1;
        sim->cyball_active       = 1;
        sim->cyball_pos[0]       = rp->pos[0];
        sim->cyball_pos[1]       = rp->pos[1];
        sim->cyball_pos[2]       = rp->pos[2];
        combat_push_sfx(sim, OW_SFX_EVT_FLAG, 0x53, 1, 1, rp->pos, 100, player_slot);
    }
    if (sim->mp_mode == OW_MP_MODE_RUGBY && ctx->state.outball_carrier_slot == player_slot) {
        ctx->state.outball_carrier_slot = -1;
        ctx->state.outball_active       = 1;
        ctx->state.outball_pos[0]       = rp->pos[0];
        ctx->state.outball_pos[1]       = rp->pos[1];
        ctx->state.outball_pos[2]       = rp->pos[2];
        rp->combat.weapon_ids[0]        = OW_WEAP_PULSE_RIFLE;
        rp->combat.weapon_max_ammo[0]   = ow_weapon_get(OW_WEAP_PULSE_RIFLE)->max_ammo;
        rp->combat.weapon_ammo[0]       = rp->combat.weapon_max_ammo[0];
        combat_push_sfx(sim, OW_SFX_EVT_FLAG, 0x53, 1, 1, rp->pos, 100, player_slot);
    }
    rp->combat.carrying_flag_team = -1;
}

static void combat_award_mp_kill(ow_sim *sim, int victim_slot, int attacker_slot)
{
    ow_combat_ctx *ctx = combat_ctx_get(sim);
    ow_sim_remote_player *vp;
    ow_sim_remote_player *ap;

    if (ctx == NULL || !sim->mission.multiplayer || !combat_valid_slot(victim_slot)) return;
    vp = &sim->players[victim_slot];

    if (!combat_valid_slot(attacker_slot) || attacker_slot == victim_slot) {
        /* Suicide / environmental death */
        if (sim->mp_mode == OW_MP_MODE_FFA || sim->mp_mode == OW_MP_MODE_ASSASSIN) {
            vp->combat.score--;
        }
        return;
    }

    ap = &sim->players[attacker_slot];
    if (!ap->active) return;

    switch (sim->mp_mode) {
    case OW_MP_MODE_FFA:
        ap->combat.kills++;
        ap->combat.score += 1;
        break;

    case OW_MP_MODE_ASSASSIN:
        ap->combat.kills++;
        if (ctx->state.assassin_target_slot == victim_slot) {
            ap->combat.score += 5;
            ctx->state.assassin_target_slot = -1; /* Reassign next tick */
            ow_sim_push_text_message(sim, "TARGET ELIMINATED (+5)");
        } else {
            ap->combat.score += 1;
        }
        break;

    case OW_MP_MODE_SMEAR_CYBORG:
        ap->combat.kills++;
        if (sim->cyball_carrier_slot == victim_slot) {
            ap->combat.score += 2;
        } else if (sim->cyball_carrier_slot == attacker_slot) {
            ap->combat.score += 1;
        } else {
            ap->combat.score += 1;
        }
        break;

    case OW_MP_MODE_TEAM_WAR:
        if (ap->combat.team != vp->combat.team) {
            int t = (ap->combat.team == 1) ? 1 : 0;
            ap->combat.kills++;
            ap->combat.score += 1;
            sim->mp_team_scores[t] += 1;
        } else {
            ap->combat.score -= 1;
        }
        break;

    case OW_MP_MODE_CTF:
    case OW_MP_MODE_RUGBY:
        if (ap->combat.team != vp->combat.team) {
            ap->combat.kills++;
            ap->combat.score += 1;
        }
        break;

    default:
        ap->combat.kills++;
        ap->combat.score += 1;
        break;
    }
}

static void combat_recount_pools(ow_combat_ctx *ctx)
{
    uint32_t i, mc = 0u, nc = 0u;
    if (ctx == NULL) return;
    for (i = 0u; i < OW_COMBAT_MAX_MINES; i++) {
        if (ctx->state.mines[i].active) mc++;
    }
    for (i = 0u; i < OW_COMBAT_MAX_NAPALM; i++) {
        if (ctx->state.napalm[i].active) nc++;
    }
    ctx->state.active_mine_count   = mc;
    ctx->state.active_napalm_count = nc;
}

static void combat_spawn_napalm_pool(ow_sim *sim, const int32_t pos[3], int owner_slot)
{
    ow_combat_ctx *ctx = combat_ctx_get(sim);
    uint32_t i, chosen = 0u;
    int32_t lowest_ttl = 0x7FFFFFFF;
    int found_free = 0;
    ow_napalm_pool *np;

    if (ctx == NULL || pos == NULL) return;
    for (i = 0u; i < OW_COMBAT_MAX_NAPALM; i++) {
        if (!ctx->state.napalm[i].active) {
            chosen = i;
            found_free = 1;
            break;
        }
        if (ctx->state.napalm[i].ttl_ticks < lowest_ttl) {
            lowest_ttl = ctx->state.napalm[i].ttl_ticks;
            chosen = i;
        }
    }
    (void)found_free;
    np = &ctx->state.napalm[chosen];
    memset(np, 0, sizeof(*np));
    np->active     = 1;
    np->owner_slot = owner_slot;
    np->pos[0]     = pos[0];
    np->pos[1]     = pos[1];
    np->pos[2]     = pos[2];
    np->radius     = OW_COMBAT_NAPALM_RADIUS;    /* 0x1E0 = 480 */
    np->ttl_ticks  = OW_COMBAT_NAPALM_TTL_TICKS; /* 1200 ticks */
    np->tick_accum = 0;
    combat_recount_pools(ctx);

    combat_push_fx(sim, OW_FX_EVT_NAPALM_POOL, pos, pos,
                   (float)OW_COMBAT_NAPALM_RADIUS, 20000u,
                   OW_WEAP_NAPALM_GRENADE, 255u, 110u, 20u, 220u);
}

static void combat_spawn_cluster_submunitions(ow_sim *sim, const ow_sim_projectile *parent)
{
    int k;
    if (sim == NULL || parent == NULL) return;
    for (k = 0; k < OW_COMBAT_CLUSTER_COUNT; k++) {
        uint32_t slot;
        for (slot = 0u; slot < OW_SIM_MAX_PROJECTILES; slot++) {
            if (!sim->projectiles[slot].active) {
                ow_sim_projectile *sub = &sim->projectiles[slot];
                uint32_t r0 = ow_sim_next_rand(sim);
                uint32_t r1 = ow_sim_next_rand(sim);
                uint32_t r2 = ow_sim_next_rand(sim);
                memset(sub, 0, sizeof(*sub));
                sub->active            = 1;
                sub->owner_unit        = parent->owner_unit;
                sub->owner_player_slot = parent->owner_player_slot;
                sub->pos[0]            = parent->pos[0];
                sub->pos[1]            = parent->pos[1];
                sub->pos[2]            = parent->pos[2] + 32;
                /* Exact scatter velocity formula from outwars.exe 0x4AD6CC..0x4AD714 */
                sub->vel[0]            = (float)(((int32_t)(r0 & 0x3Fu) - 0x20) * 30);
                sub->vel[1]            = (float)(((int32_t)(r1 & 0x3Fu) - 0x20) * 30);
                sub->vel[2]            = (float)(((int32_t)(r2 & 0x1Fu) - 2) * 30);
                if (sub->vel[2] < 120.0f) sub->vel[2] = 120.0f;
                sub->weapon_id         = OW_WEAP_FRAG_GRENADE;
                sub->damage            = OW_COMBAT_CLUSTER_RAW_DMG;
                sub->min_damage        = OW_COMBAT_CLUSTER_MIN_DMG;
                sub->splash_radius     = OW_COMBAT_CLUSTER_SPLASH;
                sub->impulse           = OW_COMBAT_CLUSTER_IMPULSE;
                sub->ttl_ms            = OW_COMBAT_CLUSTER_TTL_MS;
                sub->ttl_ticks         = 180;
                sub->prev_pos[0]       = sub->pos[0];
                sub->prev_pos[1]       = sub->pos[1];
                sub->prev_pos[2]       = sub->pos[2];
                sub->mover_kind        = OW_PROJ_MOVER_BALLISTIC;
                sub->target_unit       = -1;
                sub->target_player     = -1;
                sub->armed             = 1;
                break;
            }
        }
    }
}

/* 0x4A939B (ground), 0x4A9846 (world). The roll precedes the next
 * squad update, even with no audio device or no audible ricochet. */
static void combat_rifle_impact(ow_sim *sim, const ow_sim_projectile *pr)
{
    if (pr->weapon_id != OW_WEAP_PULSE_RIFLE && pr->weapon_id != OW_WEAP_AUTO_RIFLE) return;
    if ((ow_sim_next_rand(sim) & 15u) <= 1u)
        combat_push_sfx(sim, OW_SFX_EVT_WEAPON, 0x50, pr->weapon_id, 1, pr->pos, 100,
                        pr->owner_player_slot);
}

static void combat_explode(ow_sim *sim, float x, float y, float z, float radius,
                           int raw_dmg, int min_dmg, float impulse, int owner_slot,
                           int32_t weapon_id);

static void combat_detonate_projectile(ow_sim *sim, ow_sim_projectile *pr)
{
    const ow_weapon_spec *ws;
    ow_combat_ctx *ctx = combat_ctx_get(sim);

    if (sim == NULL || pr == NULL || !pr->active) return;
    pr->active = 0;
    ws = ow_weapon_get(pr->weapon_id);

    if (ws != NULL && (ws->flags & OW_WFLAG_OUTBALL) != 0u) {
        if (ctx != NULL) {
            ctx->state.outball_active       = 1;
            ctx->state.outball_carrier_slot = -1;
            ctx->state.outball_pos[0]       = pr->pos[0];
            ctx->state.outball_pos[1]       = pr->pos[1];
            ctx->state.outball_pos[2]       = pr->pos[2];
        }
        return;
    }

    if (ws != NULL && (ws->flags & OW_WFLAG_ECM) != 0u) {
        uint32_t j;
        combat_push_fx(sim, OW_FX_EVT_ECM_BURST, pr->pos, pr->pos,
                       512.0f, 600u, pr->weapon_id, 80u, 180u, 255u, 220u);
        combat_push_sfx(sim, OW_SFX_EVT_EXPLOSION, 0x4F, 512, 1, pr->pos, 80, pr->owner_player_slot);
        for (j = 0u; j < OW_SIM_MAX_PROJECTILES; j++) {
            ow_sim_projectile *other = &sim->projectiles[j];
            if (!other->active) continue;
            if (combat_dist_3d_f((float)pr->pos[0], (float)pr->pos[1], (float)pr->pos[2],
                                 (float)other->pos[0], (float)other->pos[1], (float)other->pos[2])
                <= (float)OW_COMBAT_ECM_LURE_DIST) {
                other->target_unit   = -1;
                other->target_player = -1;
            }
        }
        return;
    }

    if (ws != NULL && (ws->flags & OW_WFLAG_NAPALM) != 0u) {
        combat_spawn_napalm_pool(sim, pr->pos, pr->owner_player_slot);
    }

    if (ws != NULL && (ws->flags & OW_WFLAG_CLUSTER) != 0u) {
        combat_spawn_cluster_submunitions(sim, pr);
    }

    if (pr->splash_radius > 0) {
        combat_explode(sim, (float)pr->pos[0], (float)pr->pos[1], (float)pr->pos[2],
                       (float)pr->splash_radius, pr->damage, pr->min_damage,
                       (float)pr->impulse, pr->owner_player_slot, pr->weapon_id);
    } else {
        combat_push_fx(sim, OW_FX_EVT_SPARK_HIT, pr->pos, pr->pos,
                       32.0f, 200u, pr->weapon_id, 255u, 220u, 120u, 255u);
    }
}

static void combat_score_rugby_goal(ow_sim *sim, int goal_idx, int scorer_slot)
{
    ow_combat_ctx *ctx = combat_ctx_get(sim);
    /* Goal 0 (0xC1E) is Blue's goal -> Red (1) scores; Goal 1 (0xC20) is Red's goal -> Blue (0) scores */
    int scoring_team = (goal_idx == 0) ? 1 : 0;

    if (ctx == NULL) return;
    if (combat_valid_slot(scorer_slot) && sim->players[scorer_slot].active) {
        int scorer_team = (sim->players[scorer_slot].combat.team == 1) ? 1 : 0;
        if (scorer_team == scoring_team) {
            sim->players[scorer_slot].combat.score += 10;
        }
        if (sim->players[scorer_slot].combat.carrying_flag_team == 2) {
            sim->players[scorer_slot].combat.carrying_flag_team = -1;
            sim->players[scorer_slot].combat.weapon_ids[0]      = OW_WEAP_PULSE_RIFLE;
            sim->players[scorer_slot].combat.weapon_max_ammo[0] = ow_weapon_get(OW_WEAP_PULSE_RIFLE)->max_ammo;
            sim->players[scorer_slot].combat.weapon_ammo[0]     = sim->players[scorer_slot].combat.weapon_max_ammo[0];
        }
    }
    sim->mp_team_scores[scoring_team] += 10;
    ctx->state.outball_carrier_slot = -1;
    ctx->state.outball_active       = 1;
    if (ctx->state.has_rugby_goals == 3) {
        ctx->state.outball_pos[0] = (int32_t)(((int64_t)ctx->state.rugby_goal_pos[0][0] +
                                               (int64_t)ctx->state.rugby_goal_pos[1][0]) / 2);
        ctx->state.outball_pos[1] = (int32_t)(((int64_t)ctx->state.rugby_goal_pos[0][1] +
                                               (int64_t)ctx->state.rugby_goal_pos[1][1]) / 2);
        ctx->state.outball_pos[2] = (int32_t)(((int64_t)ctx->state.rugby_goal_pos[0][2] +
                                               (int64_t)ctx->state.rugby_goal_pos[1][2]) / 2);
    } else {
        ctx->state.outball_pos[0] = 0;
        ctx->state.outball_pos[1] = 0;
        ctx->state.outball_pos[2] = 0;
    }
    combat_push_sfx(sim, OW_SFX_EVT_FLAG, 0x53, 2, 0, ctx->state.outball_pos, 100, scorer_slot);
    ow_sim_push_text_message(sim, scoring_team == 0 ? "BLUE GOAL (+10)" : "RED GOAL (+10)");
}

/* ---------------------------------------------------------------------------
 * Public Lifecycle API
 * --------------------------------------------------------------------------- */

int ow_combat_init(ow_sim *sim)
{
    ow_combat_ctx *ctx;
    if (sim == NULL) return -1;
    if (sim->combat_ctx != NULL) return 0;

    ctx = (ow_combat_ctx *)calloc(1u, sizeof(*ctx));
    if (ctx == NULL) return -1;
    ctx->state.assassin_target_slot = -1;
    ctx->state.outball_carrier_slot = -1;
    sim->combat_ctx = ctx;
    return 0;
}

void ow_combat_shutdown(ow_sim *sim)
{
    if (sim == NULL) return;
    if (sim->combat_ctx != NULL) {
        free(sim->combat_ctx);
        sim->combat_ctx = NULL;
    }
}

void ow_combat_reset(ow_sim *sim)
{
    ow_combat_ctx *ctx;
    uint32_t i;

    if (sim == NULL) return;
    ctx = combat_ctx_get(sim);
    if (ctx == NULL) return;

    memset(ctx, 0, sizeof(*ctx));
    ctx->state.assassin_target_slot = -1;
    ctx->state.outball_carrier_slot = -1;

    /* Apply mission suit & 5-weapon loadout to local player slot */
    {
        int suit_cls = (sim->mission.suit >= 0 && sim->mission.suit <= 4)
                     ? sim->mission.suit : OW_SUIT_SCOUT;
        ow_combat_apply_suit_loadout(sim, sim->local_player_slot, suit_cls, 0,
                                     sim->mission.weapons);
    }

    /* Scan DPC volumes for CTF bases (0xC21/0xC22) & Rugby goals (0xC1E/0xC20) */
    if (sim->has_dpc) {
        for (i = 0u; i < sim->dpc.volume_count; i++) {
            const ow_dpc_volume *v = &sim->dpc.volumes[i];
            if (v->special_id == OW_VOL_CTF_BASE_0) {
                ctx->state.ctf_base_pos[0][0] = v->origin[0];
                ctx->state.ctf_base_pos[0][1] = v->origin[1];
                ctx->state.ctf_base_pos[0][2] = v->origin[2];
                ctx->state.has_ctf_bases |= 1;
                sim->ctf_flags[0].active       = 1;
                sim->ctf_flags[0].team         = 0;
                sim->ctf_flags[0].state        = OW_FLAG_AT_BASE;
                sim->ctf_flags[0].carrier_slot = -1;
                memcpy(sim->ctf_flags[0].home_pos, v->origin, sizeof(v->origin));
                memcpy(sim->ctf_flags[0].pos, v->origin, sizeof(v->origin));
            } else if (v->special_id == OW_VOL_CTF_BASE_1) {
                ctx->state.ctf_base_pos[1][0] = v->origin[0];
                ctx->state.ctf_base_pos[1][1] = v->origin[1];
                ctx->state.ctf_base_pos[1][2] = v->origin[2];
                ctx->state.has_ctf_bases |= 2;
                sim->ctf_flags[1].active       = 1;
                sim->ctf_flags[1].team         = 1;
                sim->ctf_flags[1].state        = OW_FLAG_AT_BASE;
                sim->ctf_flags[1].carrier_slot = -1;
                memcpy(sim->ctf_flags[1].home_pos, v->origin, sizeof(v->origin));
                memcpy(sim->ctf_flags[1].pos, v->origin, sizeof(v->origin));
            } else if (v->special_id == OW_VOL_RUGBY_GOAL_0) {
                memcpy(ctx->state.rugby_goal_pos[0], v->origin, sizeof(v->origin));
                ctx->state.has_rugby_goals |= 1;
            } else if (v->special_id == OW_VOL_RUGBY_GOAL_1) {
                memcpy(ctx->state.rugby_goal_pos[1], v->origin, sizeof(v->origin));
                ctx->state.has_rugby_goals |= 2;
            }
        }
    }

    /* Scan pickups for CTF flags (2810/2811) and Smear Cyball (2802) */
    for (i = 0u; i < sim->pickup_count; i++) {
        ow_sim_pickup *pk = &sim->pickups[i];
        if (pk->item_id == OW_ITEM_FLAG_BLUE) {
            sim->ctf_flags[0].active       = 1;
            sim->ctf_flags[0].team         = 0;
            sim->ctf_flags[0].state        = OW_FLAG_AT_BASE;
            sim->ctf_flags[0].carrier_slot = -1;
            memcpy(sim->ctf_flags[0].home_pos, pk->pos, sizeof(pk->pos));
            memcpy(sim->ctf_flags[0].pos, pk->pos, sizeof(pk->pos));
            memcpy(ctx->state.ctf_base_pos[0], pk->pos, sizeof(pk->pos));
            ctx->state.has_ctf_bases |= 1;
            pk->active = 0;
        } else if (pk->item_id == OW_ITEM_FLAG_RED) {
            sim->ctf_flags[1].active       = 1;
            sim->ctf_flags[1].team         = 1;
            sim->ctf_flags[1].state        = OW_FLAG_AT_BASE;
            sim->ctf_flags[1].carrier_slot = -1;
            memcpy(sim->ctf_flags[1].home_pos, pk->pos, sizeof(pk->pos));
            memcpy(sim->ctf_flags[1].pos, pk->pos, sizeof(pk->pos));
            memcpy(ctx->state.ctf_base_pos[1], pk->pos, sizeof(pk->pos));
            ctx->state.has_ctf_bases |= 2;
            pk->active = 0;
        } else if (pk->item_id == OW_ITEM_CYBALL) {
            if (sim->mp_mode == OW_MP_MODE_RUGBY) {
                ctx->state.outball_active       = 1;
                ctx->state.outball_carrier_slot = -1;
                memcpy(ctx->state.outball_pos, pk->pos, sizeof(pk->pos));
            } else {
                sim->cyball_active       = 1;
                sim->cyball_carrier_slot = -1;
                memcpy(sim->cyball_pos, pk->pos, sizeof(pk->pos));
            }
            pk->active = 0;
        }
    }

    /* Scan mission objects for flag markers (0xAFA/0xAFB) or rugby goals */
    for (i = 0u; i < sim->mission.object_count; i++) {
        const ow_mis_object *obj = &sim->mission.objects[i];
        if (obj->type_id == OW_ITEM_FLAG_BLUE && !sim->ctf_flags[0].active) {
            sim->ctf_flags[0].active       = 1;
            sim->ctf_flags[0].team         = 0;
            sim->ctf_flags[0].state        = OW_FLAG_AT_BASE;
            sim->ctf_flags[0].carrier_slot = -1;
            memcpy(sim->ctf_flags[0].home_pos, obj->world_pos, sizeof(obj->world_pos));
            memcpy(sim->ctf_flags[0].pos, obj->world_pos, sizeof(obj->world_pos));
            memcpy(ctx->state.ctf_base_pos[0], obj->world_pos, sizeof(obj->world_pos));
            ctx->state.has_ctf_bases |= 1;
        } else if (obj->type_id == OW_ITEM_FLAG_RED && !sim->ctf_flags[1].active) {
            sim->ctf_flags[1].active       = 1;
            sim->ctf_flags[1].team         = 1;
            sim->ctf_flags[1].state        = OW_FLAG_AT_BASE;
            sim->ctf_flags[1].carrier_slot = -1;
            memcpy(sim->ctf_flags[1].home_pos, obj->world_pos, sizeof(obj->world_pos));
            memcpy(sim->ctf_flags[1].pos, obj->world_pos, sizeof(obj->world_pos));
            memcpy(ctx->state.ctf_base_pos[1], obj->world_pos, sizeof(obj->world_pos));
            ctx->state.has_ctf_bases |= 2;
        } else if (obj->type_id == OW_ITEM_CYBALL && !sim->cyball_active &&
                   !ctx->state.outball_active) {
            if (sim->mp_mode == OW_MP_MODE_RUGBY) {
                ctx->state.outball_active       = 1;
                ctx->state.outball_carrier_slot = -1;
                memcpy(ctx->state.outball_pos, obj->world_pos, sizeof(obj->world_pos));
            } else {
                sim->cyball_active       = 1;
                sim->cyball_carrier_slot = -1;
                memcpy(sim->cyball_pos, obj->world_pos, sizeof(obj->world_pos));
            }
        }
    }

    if (sim->mission.multiplayer && sim->mp_mode == OW_MP_MODE_RUGBY && !ctx->state.outball_active) {
        ctx->state.outball_active       = 1;
        ctx->state.outball_carrier_slot = -1;
        if (ctx->state.has_rugby_goals == 3) {
            ctx->state.outball_pos[0] = (int32_t)(((int64_t)ctx->state.rugby_goal_pos[0][0] +
                                                   (int64_t)ctx->state.rugby_goal_pos[1][0]) / 2);
            ctx->state.outball_pos[1] = (int32_t)(((int64_t)ctx->state.rugby_goal_pos[0][1] +
                                                   (int64_t)ctx->state.rugby_goal_pos[1][1]) / 2);
            ctx->state.outball_pos[2] = (int32_t)(((int64_t)ctx->state.rugby_goal_pos[0][2] +
                                                   (int64_t)ctx->state.rugby_goal_pos[1][2]) / 2);
        }
    }
    if (sim->mission.multiplayer && sim->mp_mode == OW_MP_MODE_SMEAR_CYBORG && !sim->cyball_active) {
        sim->cyball_active       = 1;
        sim->cyball_carrier_slot = -1;
    }

    /* 0x482FA4 / 0x483586 -> 0x42EB52 -> 0x42EDAC / 0x472D09:
     * mission_start == 2 ("Glider Wing") deploys glider wings at spawn with
     * initial forward airspeed 0x2F0 (752 units/s). */
    if (sim->mission.mission_start == 2) {
        for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
            ow_sim_remote_player *lp = &sim->players[i];
            const ow_suit_spec *lsp = ow_suit_get(lp->combat.suit_class);
            if (lp->active && lsp != NULL && lsp->has_glider && lp->jets_enabled) {
                int16_t keep_ang[3];
                keep_ang[0] = lp->combat.body.angles[0];
                keep_ang[1] = lp->combat.body.angles[1];
                keep_ang[2] = lp->combat.body.angles[2];
                ow_body_init_for_suit(&lp->combat.body, lp->combat.suit_class,
                                      lp->pos, keep_ang, 1);
                combat_sync_body_to_player(lp);
            }
        }
    }

    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        ctx->prev_pos[i][0]   = sim->players[i].pos[0];
        ctx->prev_pos[i][1]   = sim->players[i].pos[1];
        ctx->prev_pos[i][2]   = sim->players[i].pos[2];
        ctx->prev_yaw_deg[i]  = sim->players[i].yaw_deg;
        ctx->prev_pitch_deg[i] = sim->players[i].pitch_deg;
    }
    combat_sync_local_legacy_fields(sim);
}

/* ---------------------------------------------------------------------------
 * Suit & Weapon Loadout Configuration (0x47351B..0x4738A5)
 * --------------------------------------------------------------------------- */

void ow_combat_apply_suit_loadout(ow_sim *sim, int player_slot, int suit_cls,
                                  int gender, const int32_t weapons_5[5])
{
    static const int32_t default_w[5] = { 0, 1, 0, 1, 0 };
    const int32_t *w = (weapons_5 != NULL) ? weapons_5 : default_w;
    const ow_suit_spec *sp;
    ow_sim_remote_player *rp;
    int32_t slots[OW_SIM_MAX_WEAPON_SLOTS];
    uint32_t s;

    if (sim == NULL || !combat_valid_slot(player_slot)) return;
    if (suit_cls < 0) suit_cls = 0;
    if (suit_cls > 4) suit_cls = 4;

    sp = ow_suit_get(suit_cls);
    if (sp == NULL) return;

    /* Drop any carried CTF flag / Cyball / Outball cleanly instead of orphaning it */
    combat_drop_carried_objectives(sim, player_slot);
    {
        ow_combat_ctx *lctx = combat_ctx_get(sim);
        if (lctx != NULL) {
            lctx->knock_vel[player_slot][0] = 0.0f;
            lctx->knock_vel[player_slot][1] = 0.0f;
            memset(lctx->weapon_regen_ticks[player_slot], 0,
                   sizeof(lctx->weapon_regen_ticks[player_slot]));
        }
    }

    rp = &sim->players[player_slot];
    rp->active    = 1;
    rp->alive     = 1;
    rp->hp        = sp->max_hp;
    rp->max_hp    = sp->max_hp;
    rp->armor     = sp->max_armor;
    rp->max_armor = sp->max_armor;
    rp->jets_enabled = (sp->has_jets && ((sim->active_effects & OW_EFF_JETS_DISABLED) == 0u)) ? 1 : 0;
    rp->jet_fuel     = rp->jets_enabled ? sp->max_fuel : 0;
    rp->fire_cooldown_ms = 0;

    rp->combat.suit_class           = suit_cls;
    rp->combat.gender               = gender ? 1 : 0;
    rp->combat.active_weapon_slot   = 0;
    rp->combat.pulse_regen_ticks    = 0;
    rp->combat.glider_active        = 0;
    rp->combat.glider_stalled       = 0;
    rp->combat.glider_speed         = 0.0f;
    rp->combat.air_frames           = 0;
    rp->combat.jet_recharge_tick    = 0;
    rp->combat.radar_sig            = sp->radar_sig;
    rp->combat.fire_sig_ticks       = 0;
    rp->combat.anti_jump_burn_ticks = 0;
    rp->combat.respawn_ticks        = 0;
    rp->combat.respawn_wait_ms      = 0;
    rp->combat.locked_target_unit   = -1;
    rp->combat.locked_target_player = -1;
    rp->combat.carrying_flag_team   = -1;

    /* Preserve exact .MIS spawn angles if already initialized on this slot */
    {
        int16_t init_ang[3];
        if (rp->combat.body.initialized) {
            init_ang[0] = rp->combat.body.angles[0];
            init_ang[1] = rp->combat.body.angles[1];
            init_ang[2] = rp->combat.body.angles[2];
        } else {
            init_ang[0] = (int16_t)(-combat_lround_i32((double)rp->pitch_deg * (4096.0 / 360.0)));
            init_ang[1] = (int16_t)(combat_lround_i32((double)rp->roll_deg * (4096.0 / 360.0)));
            init_ang[2] = (int16_t)(combat_lround_i32((double)rp->yaw_deg * (4096.0 / 360.0)));
        }
        ow_body_init_for_suit(&rp->combat.body, suit_cls, rp->pos, init_ang, 0);
        combat_sync_body_to_player(rp);
    }

    /* Exact retail per-suit slot population (0x47351B..0x4736C4) */
    slots[0] = OW_WEAP_PULSE_RIFLE;
    slots[1] = combat_map_rifle_weapon(w[4]);
    slots[2] = (suit_cls >= OW_SUIT_COMBAT)  ? combat_map_heavy_weapon(w[0]) : -1;
    slots[3] = (suit_cls >= OW_SUIT_ASSAULT) ? combat_map_heavy_weapon(w[1]) : -1;
    slots[4] = combat_map_mine_weapon(w[2]);
    slots[5] = (suit_cls >= OW_SUIT_ASSAULT) ? combat_map_mine_weapon(w[3])  : -1;

    for (s = 0u; s < OW_SIM_MAX_WEAPON_SLOTS; s++) {
        const ow_weapon_spec *ws = (slots[s] >= 0) ? ow_weapon_get(slots[s]) : NULL;
        rp->combat.weapon_ids[s]      = (ws != NULL) ? ws->id : -1;
        rp->combat.weapon_ammo[s]     = (ws != NULL) ? ws->max_ammo : 0;
        rp->combat.weapon_max_ammo[s] = (ws != NULL) ? ws->max_ammo : 0;
        rp->combat.weapon_cd_ticks[s] = 0;
    }

    if (player_slot == sim->local_player_slot) {
        combat_sync_local_legacy_fields(sim);
    }
}

/* ---------------------------------------------------------------------------
 * Exact Phase 2 Armor Absorption & Hit Handling (mission.c:7991-8247)
 * --------------------------------------------------------------------------- */

static int combat_player_hit(ow_sim *sim, int player_slot, int raw_dmg, int min_dmg,
                             int attacker_slot, float dir_x, float dir_y, int fall)
{
    ow_combat_ctx *ctx;
    ow_sim_remote_player *rp;
    int armor_loss, effective, new_armor;

    if (sim == NULL || !combat_valid_slot(player_slot)) return 0;
    ctx = combat_ctx_get(sim);
    if (ctx == NULL) return 0;

    rp = &sim->players[player_slot];
    if (!rp->active) return 0;

    /* Special mode -3: Outball catch / pass (0x456EA4) */
    if (raw_dmg == OW_DMG_MODE_OUTBALL) {
        if (rp->alive && rp->hp > 0) {
            ctx->state.outball_carrier_slot = player_slot;
            ctx->state.outball_active       = 1;
            ctx->state.outball_pos[0]       = rp->pos[0];
            ctx->state.outball_pos[1]       = rp->pos[1];
            ctx->state.outball_pos[2]       = rp->pos[2];
            rp->combat.carrying_flag_team   = 2;
            rp->combat.weapon_ids[0]        = OW_WEAP_OUTBALL;
            rp->combat.weapon_max_ammo[0]   = 1;
            rp->combat.weapon_ammo[0]       = 1;
            rp->combat.active_weapon_slot   = 0;
            combat_push_sfx(sim, OW_SFX_EVT_FLAG, 0x53, 0, 1, rp->pos, 100, player_slot);
            if (player_slot == sim->local_player_slot) {
                combat_sync_local_legacy_fields(sim);
            }
        }
        return 0;
    }

    if (!rp->alive || rp->hp <= 0 || rp->combat.respawn_ticks > 0) {
        return 0;
    }

    /* Special negative damage modes (mission.c:8018-8023) */
    if (raw_dmg < 0) {
        if (raw_dmg == OW_DMG_MODE_ANTI_JUMP) {
            rp->combat.anti_jump_burn_ticks = OW_COMBAT_ANTI_JUMP_TICKS; /* 0x3C = 60t */
            combat_push_fx(sim, OW_FX_EVT_SPARK_HIT, rp->pos, rp->pos,
                           64.0f, 350u, OW_WEAP_ANTI_JUMP, 100u, 180u, 255u, 255u);
            combat_push_sfx(sim, OW_SFX_EVT_HURT, 0x3B, 0, 1, rp->pos, 100, player_slot);
            if (player_slot == sim->local_player_slot) {
                combat_sync_local_legacy_fields(sim);
            }
        }
        return 0;
    }

    /* 0x471DA6 restarts the posture timer on a hit. */
    rp->combat.body.idle_time = 0;
    rp->combat.body.idle_limit = 600;
    /* Exact Phase 2 armor absorption formula (mission.c:8065-8078) */
    {
        int64_t al64  = ((int64_t)raw_dmg + 3) / 5;
        int64_t eff64 = (int64_t)raw_dmg - (int64_t)rp->armor;
        int64_t na64  = (int64_t)rp->armor - al64;
        if (na64 < 0) na64 = 0;
        if (na64 > 2147483647) na64 = 2147483647;
        armor_loss = (al64 > 2147483647) ? 2147483647 : (int)al64;
        new_armor  = (int)na64;
        if (eff64 < (int64_t)min_dmg) eff64 = (int64_t)min_dmg;
        if (eff64 > 2147483647) eff64 = 2147483647;
        effective = (int)eff64;
        (void)armor_loss;
    }
    rp->armor = new_armor;
    if (effective < 1) {
        if (player_slot == sim->local_player_slot) {
            combat_sync_local_legacy_fields(sim);
        }
        return 0;
    }

    /* 0x471E89..0x471F3D. A small hit has one chance in four to throw
     * an impact. Larger hits can spawn two. Only free slots draw velocity. */
    {
        int roll = (int)ow_sim_next_rand(sim);
        int k;
        int32_t spark[3];
        if (effective > 5 ? (roll & 15) <= effective : (roll & 3) == 0) {
            int type = (int)(ow_sim_next_rand(sim) & 1u) * 5;
            int count = effective > 5 ? 1 + (int)(ow_sim_next_rand(sim) & 1u) : 1;
            ow_ai_spawn_impacts(sim, rp->pos, count, type);
        }
        rp->hp -= effective;
        /* Source 100 (fall) suppresses the spark after computing its position. */
        for (k = 0; k < 3; ++k)
            spark[k] = combat_sat_add_i32(rp->pos[k], (int32_t)(ow_sim_next_rand(sim) & 63u) - 32);
        if (!fall)
            combat_push_fx(sim, OW_FX_EVT_SPARK_HIT, spark, spark,
                           64.0f, 250u, -1, 255u, 160u, 60u, 255u);
    }

    /* Heavy-hit knockback (mission.c:8124-8136: effective >= 25 -> vz = 0x230) */
    if (effective >= OW_COMBAT_HEAVY_HIT_THRESH) {
        rp->combat.body.vel[2]   = OW_COMBAT_HEAVY_HIT_VZ;
        rp->combat.body.airborne = 1u;
        rp->vel[2]               = (float)OW_COMBAT_HEAVY_HIT_VZ;
        rp->grounded             = 0;
        rp->combat.sync_vel[2]   = rp->vel[2];
        rp->combat.sync_grounded = 0;
        if (isfinite(dir_x) && isfinite(dir_y)) {
            double ax = fabs((double)dir_x);
            double ay = fabs((double)dir_y);
            double m  = (ax > ay) ? ax : ay;
            if (m > 1e-6) {
                double ux = (double)dir_x / m;
                double uy = (double)dir_y / m;
                double ul = sqrt(ux * ux + uy * uy);
                if (ul > 1e-6) {
                    float kx = (float)((ux / ul) * 180.0);
                    float ky = (float)((uy / ul) * 180.0);
                    ctx->knock_vel[player_slot][0] =
                        combat_clampf(ctx->knock_vel[player_slot][0] + kx, -4000.0f, 4000.0f);
                    ctx->knock_vel[player_slot][1] =
                        combat_clampf(ctx->knock_vel[player_slot][1] + ky, -4000.0f, 4000.0f);
                    rp->vel[0] = combat_clampf(rp->vel[0] + kx, -4000.0f, 4000.0f);
                    rp->vel[1] = combat_clampf(rp->vel[1] + ky, -4000.0f, 4000.0f);
                }
            }
        }
    }

    combat_push_sfx(sim, OW_SFX_EVT_HURT,
                    (rp->combat.gender == 0) ? 0x31 : 0x30,
                    effective, 1, rp->pos, 100, player_slot);

    /* Death & Respawn transition (mission.c:8143-8166) */
    if (rp->hp <= 0) {
        rp->hp                    = 0;
        rp->alive                 = 0;
        rp->combat.deaths++;
        rp->combat.glider_active  = 0;
        rp->combat.glider_stalled = 0;
        rp->combat.glider_speed   = 0.0f;
        rp->combat.body.dead          = 1u;
        rp->combat.body.dead_init     = 1u;
        rp->combat.body.glider_active = 0u;
        rp->combat.body.glider_stalled = 0u;
        ctx->knock_vel[player_slot][0] = 0.0f;
        ctx->knock_vel[player_slot][1] = 0.0f;

        combat_award_mp_kill(sim, player_slot, attacker_slot);
        combat_drop_carried_objectives(sim, player_slot);

        combat_push_fx(sim, OW_FX_EVT_EXPLOSION, rp->pos, rp->pos,
                       300.0f, 600u, -1, 255u, 90u, 20u, 255u);
        combat_push_sfx(sim, OW_SFX_EVT_EXPLOSION, 0x4E, 300, 1, rp->pos, 100, player_slot);

        if (sim->mission.multiplayer) {
            rp->combat.respawn_ticks         = OW_COMBAT_MP_RESPAWN_TICKS;   /* 10t */
            rp->combat.respawn_wait_ms       = OW_COMBAT_MP_RESPAWN_WAIT_MS; /* 2000ms */
            rp->combat.body.death_timer_4610 = OW_COMBAT_MP_RESPAWN_TICKS;
        } else {
            rp->combat.respawn_ticks         = OW_COMBAT_SP_RESPAWN_TICKS;   /* 500t */
            rp->combat.respawn_wait_ms       = 0;
            rp->combat.body.death_timer_4610 = OW_COMBAT_SP_RESPAWN_TICKS;
        }
    }

    if (player_slot == sim->local_player_slot) {
        combat_sync_local_legacy_fields(sim);
    }
    return effective;
}

int ow_combat_apply_player_hit(ow_sim *sim, int player_slot, int raw_dmg, int min_dmg,
                               int attacker_slot, float dir_x, float dir_y, float dir_z)
{
    (void)dir_z;
    return combat_player_hit(sim, player_slot, raw_dmg, min_dmg,
                             attacker_slot, dir_x, dir_y, 0);
}

static void combat_landing_hit(void *user, int slot, int raw, int minimum)
{
    (void)combat_player_hit((ow_sim *)user, slot, raw, minimum, -1, 0.0f, 0.0f, 1);
}

/* ---------------------------------------------------------------------------
 * Projectiles, Mines, Firing, Remote Detonation & Splash
 * --------------------------------------------------------------------------- */

int ow_combat_spawn_projectile(ow_sim *sim, int weapon_id, int owner_unit,
                               int owner_player_slot, const int32_t pos[3],
                               const float vel[3], int target_unit, int target_player)
{
    const ow_weapon_spec *ws;
    ow_combat_ctx *ctx;
    uint32_t i;

    if (sim == NULL || pos == NULL || vel == NULL) return -1;
    if (!isfinite(vel[0]) || !isfinite(vel[1]) || !isfinite(vel[2])) return -1;
    ws = ow_weapon_get(weapon_id);
    if (ws == NULL) return -1;
    ctx = combat_ctx_get(sim);
    if (ctx == NULL) return -1;

    /* Mines spawn into dedicated combat_state.mines[] pool */
    if ((ws->flags & OW_WFLAG_MINE) != 0u) {
        for (i = 0u; i < OW_COMBAT_MAX_MINES; i++) {
            if (!ctx->state.mines[i].active) {
                ow_mine_entity *m = &ctx->state.mines[i];
                int32_t gz = 0;
                memset(m, 0, sizeof(*m));
                m->active      = 1;
                m->weapon_id   = weapon_id;
                m->owner_slot  = owner_player_slot;
                m->team        = combat_valid_slot(owner_player_slot)
                               ? sim->players[owner_player_slot].combat.team : -1;
                m->pos[0]      = pos[0];
                m->pos[1]      = pos[1];
                m->pos[2]      = pos[2];
                if (combat_query_ground_z(sim, pos[0], pos[1], pos[2], &gz) &&
                    pos[2] >= gz - 32 && pos[2] <= gz + 160) {
                    m->pos[2] = gz;
                }
                m->ttl_ticks   = ws->ttl_ticks;
                m->arm_ticks   = ws->arm_ticks;
                m->armed       = (ws->arm_ticks > 0) ? 0 : 1;
                m->prox_radius = (ws->kind == OW_WKIND_MINE_PROX) ? ws->splash_radius : 0;
                m->is_remote   = ((ws->flags & OW_WFLAG_REMOTE_DET) != 0u) ? 1 : 0;
                combat_recount_pools(ctx);
                return (int)i;
            }
        }
        return -1;
    }

    /* Standard, ballistic, homing, swarm, cluster, napalm, outball projectiles */
    for (i = 0u; i < OW_SIM_MAX_PROJECTILES; i++) {
        if (!sim->projectiles[i].active) {
            ow_sim_projectile *pr = &sim->projectiles[i];
            int32_t ttl_ms = (ws->ttl_ticks * 1000 + 30) / (int32_t)OW_COMBAT_TICKS_PER_SEC;
            if (ttl_ms < 100) ttl_ms = 100;
            memset(pr, 0, sizeof(*pr));
            pr->active            = 1;
            pr->owner_unit        = owner_unit;
            pr->owner_player_slot = owner_player_slot;
            pr->pos[0]            = pos[0];
            pr->pos[1]            = pos[1];
            pr->pos[2]            = pos[2];
            pr->prev_pos[0]       = pos[0];
            pr->prev_pos[1]       = pos[1];
            pr->prev_pos[2]       = pos[2];
            pr->vel[0]            = combat_clampf(vel[0], -100000.0f, 100000.0f);
            pr->vel[1]            = combat_clampf(vel[1], -100000.0f, 100000.0f);
            pr->vel[2]            = combat_clampf(vel[2], -100000.0f, 100000.0f);
            pr->damage            = ws->raw_damage;
            pr->min_damage        = ws->min_damage;
            pr->splash_radius     = ws->splash_radius;
            pr->impulse           = ws->impulse;
            pr->ttl_ms            = ttl_ms;
            pr->ttl_ticks         = (ws->ttl_ticks > 0) ? ws->ttl_ticks : 60;
            pr->weapon_id         = weapon_id;
            pr->target_unit       = target_unit;
            pr->target_player     = target_player;
            pr->bounces           = 0;
            pr->armed             = 1;
            pr->is_mine           = 0;
            pr->is_remote_mine    = 0;
            pr->is_napalm         = ((ws->flags & OW_WFLAG_NAPALM) != 0u) ? 1 : 0;
            /* Classify exact 0x4A9888 mover kind & initialize steering angles */
            if ((ws->flags & OW_WFLAG_SWARM) != 0u) {
                pr->mover_kind = OW_PROJ_MOVER_SWARM;
                pr->speed_cur  = ws->speed;
                pr->speed_tgt  = ws->speed;
            } else if ((ws->flags & OW_WFLAG_HOMING) != 0u) {
                int32_t vx_i = combat_lround_i32((double)pr->vel[0]);
                int32_t vy_i = combat_lround_i32((double)pr->vel[1]);
                int32_t vz_i = combat_lround_i32((double)pr->vel[2]);
                int32_t ax = (vx_i < 0) ? -vx_i : vx_i;
                int32_t ay = (vy_i < 0) ? -vy_i : vy_i;
                int32_t hd = (ax < ay) ? ((ax >> 1) + ay) : ((ay >> 1) + ax);
                pr->mover_kind      = OW_PROJ_MOVER_HOMING;
                pr->speed_cur       = ws->speed;
                pr->speed_tgt       = ws->speed;
                pr->speed_accel     = 400;
                pr->turn_rate       = 0x480; /* ~101 deg/s */
                pr->steer_angles[2] = (int16_t)((ow_col_atan2_fixed(vx_i, vy_i != 0 ? vy_i : 1) + 0x1000) % 0x1000);
                pr->steer_angles[0] = (int16_t)((0x1000 - ow_col_atan2_fixed(vz_i, hd != 0 ? hd : 1)) % 0x1000);
                pr->steer_angles[1] = 0;
            } else if ((ws->flags & OW_WFLAG_GRAVITY) != 0u) {
                pr->mover_kind = OW_PROJ_MOVER_BALLISTIC;
            } else {
                pr->mover_kind = OW_PROJ_MOVER_LINEAR;
            }
            return (int)i;
        }
    }
    return -1;
}

static void combat_auto_acquire_target(const ow_sim *sim, int shooter_slot,
                                       int32_t max_range, int *out_unit, int *out_player)
{
    const ow_sim_remote_player *sp;
    float yaw_r, fx, fy;
    float best_score = -1.0f;
    uint32_t i;

    *out_unit   = -1;
    *out_player = -1;
    if (sim == NULL || !combat_valid_slot(shooter_slot)) return;
    sp = &sim->players[shooter_slot];
    if (sp->combat.locked_target_unit >= 0 &&
        (uint32_t)sp->combat.locked_target_unit < sim->unit_count &&
        sim->units[sp->combat.locked_target_unit].alive) {
        *out_unit = sp->combat.locked_target_unit;
        return;
    }
    if (combat_valid_slot(sp->combat.locked_target_player) &&
        sim->players[sp->combat.locked_target_player].active &&
        sim->players[sp->combat.locked_target_player].alive &&
        sim->players[sp->combat.locked_target_player].combat.cloak_ticks == 0) {
        *out_player = sp->combat.locked_target_player;
        return;
    }

    yaw_r = sp->yaw_deg * (OW_PI_F / 180.0f);
    fx    = sinf(yaw_r);
    fy    = cosf(yaw_r);

    /* Check enemy players first in MP */
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        const ow_sim_remote_player *tp = &sim->players[i];
        float dx, dy, dz, d, dot, sc;
        if ((int)i == shooter_slot || !tp->active || !tp->alive) continue;
        if (tp->combat.cloak_ticks > 0 && sp->combat.sensor_shield_ticks == 0) continue;
        if ((sim->mp_mode == OW_MP_MODE_TEAM_WAR || sim->mp_mode == OW_MP_MODE_CTF ||
             sim->mp_mode == OW_MP_MODE_RUGBY) && tp->combat.team == sp->combat.team) {
            continue;
        }
        dx = (float)((int64_t)tp->pos[0] - (int64_t)sp->pos[0]);
        dy = (float)((int64_t)tp->pos[1] - (int64_t)sp->pos[1]);
        dz = (float)((int64_t)tp->pos[2] - (int64_t)sp->pos[2]);
        d  = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d < 1.0f || d > (float)max_range) continue;
        dot = (dx * fx + dy * fy) / d;
        if (dot < 0.35f) continue;
        sc = dot * 1000.0f - d * 0.05f;
        if (sc > best_score) {
            best_score  = sc;
            *out_player = (int)i;
            *out_unit   = -1;
        }
    }

    /* Check enemy units */
    for (i = 0u; i < sim->unit_count; i++) {
        const ow_sim_unit *u = &sim->units[i];
        float dx, dy, dz, d, dot, sc;
        if (!u->active || !u->alive || u->is_player || u->side != 1) continue;
        dx = (float)((int64_t)u->pos[0] - (int64_t)sp->pos[0]);
        dy = (float)((int64_t)u->pos[1] - (int64_t)sp->pos[1]);
        dz = (float)((int64_t)u->pos[2] - (int64_t)sp->pos[2]);
        d  = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d < 1.0f || d > (float)max_range) continue;
        dot = (dx * fx + dy * fy) / d;
        if (dot < 0.35f) continue;
        sc = dot * 1000.0f - d * 0.05f;
        if (sc > best_score) {
            best_score  = sc;
            *out_unit   = (int)i;
            *out_player = -1;
        }
    }
}

int ow_combat_fire_slot(ow_sim *sim, int player_slot, int slot_idx)
{
    ow_combat_ctx *ctx;
    ow_sim_remote_player *rp;
    const ow_weapon_spec *ws;
    int32_t wid;
    int count, k, spawned = 0;
    int tgt_u = -1, tgt_p = -1;
    int owner_unit;
    float yaw_r, pitch_r, cp;
    int32_t muzzle[3];

    if (sim == NULL || !combat_valid_slot(player_slot)) return 0;
    if (slot_idx < 0 || (uint32_t)slot_idx >= OW_SIM_MAX_WEAPON_SLOTS) return 0;
    ctx = combat_ctx_get(sim);
    if (ctx == NULL) return 0;

    rp = &sim->players[player_slot];
    if (!rp->active || !rp->alive || rp->hp <= 0 || rp->combat.respawn_ticks > 0) {
        return 0;
    }

    /* Smear-the-Cyborg: non-carriers are locked to slot 0 (mission.c:25841) */
    if (sim->mission.multiplayer && sim->mp_mode == OW_MP_MODE_SMEAR_CYBORG &&
        sim->cyball_carrier_slot != player_slot && slot_idx != 0) {
        return 0;
    }

    wid = rp->combat.weapon_ids[slot_idx];
    if (wid < 0) return 0;
    ws = ow_weapon_get(wid);
    if (ws == NULL) return 0;

    if (rp->combat.weapon_cd_ticks[slot_idx] > 0) {
        return 0;
    }

    /* If Remote Mine slot has 0 ammo left, firing detonates existing remote mines */
    if (wid == OW_WEAP_REMOTE_MINE && rp->combat.weapon_ammo[slot_idx] <= 0) {
        if (ow_combat_detonate_remote_mines(sim, player_slot) > 0) {
            rp->combat.weapon_cd_ticks[slot_idx] = ws->cooldown_ticks;
            if (player_slot == sim->local_player_slot) combat_sync_local_legacy_fields(sim);
            return 1;
        }
        return 0;
    }

    if (rp->combat.weapon_ammo[slot_idx] <= 0) {
        return 0;
    }

    {
        float safe_yaw   = combat_norm_deg(rp->yaw_deg);
        float safe_pitch = combat_clampf(rp->pitch_deg, -75.0f, 75.0f);
        rp->yaw_deg   = safe_yaw;
        rp->pitch_deg = safe_pitch;
        yaw_r   = safe_yaw * (OW_PI_F / 180.0f);
        pitch_r = safe_pitch * (OW_PI_F / 180.0f);
        cp      = cosf(pitch_r);
    }
    owner_unit = (player_slot == sim->local_player_slot) ? sim->player.unit_index : -1;

    if ((ws->flags & OW_WFLAG_MINE) != 0u) {
        muzzle[0] = rp->pos[0];
        muzzle[1] = rp->pos[1];
        muzzle[2] = combat_sat_add_i32(rp->pos[2], -32);
    } else {
        muzzle[0] = combat_sat_add_i32(rp->pos[0], combat_d_to_i32((double)sinf(yaw_r) * (double)cp * 48.0));
        muzzle[1] = combat_sat_add_i32(rp->pos[1], combat_d_to_i32((double)cosf(yaw_r) * (double)cp * 48.0));
        muzzle[2] = combat_sat_add_i32(rp->pos[2], 64);
    }

    if ((ws->flags & OW_WFLAG_HOMING) != 0u) {
        combat_auto_acquire_target(sim, player_slot, ws->range, &tgt_u, &tgt_p);
    }

    count = (ws->salvo_count > 1) ? ws->salvo_count : 1;
    if (count > rp->combat.weapon_ammo[slot_idx]) {
        count = rp->combat.weapon_ammo[slot_idx];
    }

    for (k = 0; k < count; k++) {
        float spread_deg = (count > 1) ? ((float)k - 0.5f * (float)(count - 1)) * 5.0f : 0.0f;
        float syaw       = (rp->yaw_deg + spread_deg) * (OW_PI_F / 180.0f);
        float vel[3];
        int32_t spos[3];
        spos[0] = muzzle[0];
        spos[1] = muzzle[1];
        spos[2] = muzzle[2] + ((count > 1) ? (k * 8) : 0);

        if ((ws->flags & OW_WFLAG_MINE) != 0u) {
            vel[0] = 0.0f;
            vel[1] = 0.0f;
            vel[2] = -64.0f;
        } else {
            float spd = (float)ws->speed;
            vel[0] = sinf(syaw) * cp * spd;
            vel[1] = cosf(syaw) * cp * spd;
            vel[2] = sinf(pitch_r) * spd;
            if ((ws->flags & OW_WFLAG_GRAVITY) != 0u && rp->pitch_deg > -20.0f && rp->pitch_deg < 45.0f) {
                vel[2] += 280.0f;
            }
        }

        if (ow_combat_spawn_projectile(sim, wid, owner_unit, player_slot, spos, vel,
                                       tgt_u, tgt_p) >= 0) {
            spawned++;
        }
    }

    if (spawned <= 0) {
        return 0;
    }

    rp->combat.weapon_ammo[slot_idx] -= spawned;
    if (rp->combat.weapon_ammo[slot_idx] < 0) rp->combat.weapon_ammo[slot_idx] = 0;
    rp->combat.weapon_cd_ticks[slot_idx] = ws->cooldown_ticks;
    rp->combat.fire_sig_ticks            = 30;
    rp->fire_cooldown_ms                 = (ws->cooldown_ticks * 1000) / (int32_t)OW_COMBAT_TICKS_PER_SEC;

    if (wid == OW_WEAP_OUTBALL) {
        ctx->state.outball_carrier_slot = -1;
        ctx->state.outball_active       = 1;
        rp->combat.carrying_flag_team   = -1;
        rp->combat.weapon_ids[slot_idx]      = OW_WEAP_PULSE_RIFLE;
        rp->combat.weapon_max_ammo[slot_idx] = ow_weapon_get(OW_WEAP_PULSE_RIFLE)->max_ammo;
        rp->combat.weapon_ammo[slot_idx]     = rp->combat.weapon_max_ammo[slot_idx];
    }

    combat_push_sfx(sim, OW_SFX_EVT_WEAPON, ws->sfx_fire, wid, 1, muzzle, 100, player_slot);
    if (wid == OW_WEAP_FLARE) {
        combat_push_fx(sim, OW_FX_EVT_FLARE, muzzle, muzzle, 96.0f, 1200u, wid,
                       255u, 255u, 220u, 255u);
    } else {
        combat_push_fx(sim, OW_FX_EVT_MUZZLE_FLASH, muzzle, muzzle, 40.0f, 90u, wid,
                       255u, 200u, 80u, 255u);
    }

    if (player_slot == sim->local_player_slot) {
        combat_sync_local_legacy_fields(sim);
    }
    return 1;
}

int ow_combat_detonate_remote_mines(ow_sim *sim, int player_slot)
{
    ow_combat_ctx *ctx;
    uint32_t i;
    int detonated = 0;

    if (sim == NULL || !combat_valid_slot(player_slot)) return 0;
    ctx = combat_ctx_get(sim);
    if (ctx == NULL) return 0;

    for (i = 0u; i < OW_COMBAT_MAX_MINES; i++) {
        ow_mine_entity *m = &ctx->state.mines[i];
        if (m->active && m->is_remote && m->owner_slot == player_slot) {
            const ow_weapon_spec *ws = ow_weapon_get(m->weapon_id);
            int32_t mpos[3];
            mpos[0] = m->pos[0];
            mpos[1] = m->pos[1];
            mpos[2] = m->pos[2];
            m->active = 0;
            detonated++;
            if (ws != NULL) {
                ow_combat_explode(sim, (float)mpos[0], (float)mpos[1], (float)mpos[2],
                                  (float)ws->splash_radius, ws->raw_damage, ws->min_damage,
                                  (float)ws->impulse, player_slot);
            }
        }
    }
    combat_recount_pools(ctx);
    return detonated;
}

void ow_combat_explode(ow_sim *sim, float x, float y, float z, float radius,
                       int raw_dmg, int min_dmg, float impulse, int owner_slot)
{
    combat_explode(sim, x, y, z, radius, raw_dmg, min_dmg, impulse, owner_slot, -1);
}

static void combat_explode(ow_sim *sim, float x, float y, float z, float radius,
                           int raw_dmg, int min_dmg, float impulse, int owner_slot,
                           int32_t weapon_id)
{
    ow_combat_ctx *ctx;
    int32_t epos[3];
    float safe_rad, safe_imp;
    uint32_t i;

    if (sim == NULL || !isfinite(x) || !isfinite(y) || !isfinite(z) ||
        !isfinite(radius) || !isfinite(impulse)) return;
    ctx = combat_ctx_get(sim);
    epos[0]  = combat_lround_i32((double)x);
    epos[1]  = combat_lround_i32((double)y);
    epos[2]  = combat_lround_i32((double)z);
    safe_rad = combat_clampf(radius, 0.0f, 1000000.0f);
    safe_imp = combat_clampf(impulse, 0.0f, 100000.0f);

    if (weapon_id == OW_WEAP_DEFENDER_MORTAR || weapon_id == OW_WEAP_ROCKET_POD) {
        /* 0x4AB8EB (mortar) or 0x4AB67A (rocket) picks particle 2 or 3 before resolving splash, even
         * headless. Approximate their sprites with two flash colors. */
        int particle = (ow_sim_next_rand(sim) & 1u) ? 2 : 3;
        int32_t size = ((int32_t)safe_rad * 3 >> 1) + 32;
        combat_push_fx(sim, OW_FX_EVT_EXPLOSION, epos, epos, (float)size,
                       20u * 1000u / 70u, weapon_id, 255u,
                       particle == 2 ? 200u : 140u, 30u, 255u);
    } else {
        combat_push_fx(sim, OW_FX_EVT_EXPLOSION, epos, epos,
                       (safe_rad > 0.0f) ? safe_rad : 64.0f, 500u, -1,
                       255u, 140u, 30u, 255u);
    }
    combat_push_sfx(sim, OW_SFX_EVT_EXPLOSION, 0x4F, combat_d_to_i32((double)safe_rad),
                    1, epos, 100, owner_slot);

    if (safe_rad <= 0.0f) return;

    /* Splash damage + radial knockback to all active alive players (0x4AB374 Chebyshev + LOS) */
    {
        int32_t srad_i = combat_d_to_i32((double)safe_rad);
        for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
            ow_sim_remote_player *rp = &sim->players[i];
            double dx, dy, dz, dist;
            if (!rp->active || !rp->alive || rp->hp <= 0) continue;
            if (!ow_proj_splash_can_hit(sim->has_dpc ? &sim->dpc : NULL,
                                        epos, rp->pos, srad_i,
                                        OW_PROJ_PLAYER_HIT_RADIUS, 0)) {
                continue;
            }
            dx   = (double)rp->pos[0] - (double)x;
            dy   = (double)rp->pos[1] - (double)y;
            dz   = (double)rp->pos[2] - (double)z;
            dist = combat_dist_3d_d((double)rp->pos[0], (double)rp->pos[1], (double)rp->pos[2],
                                    (double)x, (double)y, (double)z);
            if (sim->dpc.raw_data == NULL && dist > (double)safe_rad) continue;

            {
                double nx = (dist > 0.001) ? (dx / dist) : 0.0;
                double ny = (dist > 0.001) ? (dy / dist) : 0.0;
                double nz = (dist > 0.001) ? (dz / dist) : 1.0;
                (void)ow_combat_apply_player_hit(sim, (int)i, raw_dmg, min_dmg,
                                                 owner_slot, (float)nx, (float)ny, (float)nz);
                if (safe_imp > 0.0f && rp->alive) {
                    double frac  = (dist < (double)safe_rad) ? (dist / (double)safe_rad) : 1.0;
                    double scale = (1.0 - 0.5 * frac) * (double)safe_imp;
                    float kx = (float)(nx * scale);
                    float ky = (float)(ny * scale);
                    float kz = (float)(((nz > 0.25) ? nz : 0.25) * scale);
                    if (ctx != NULL) {
                        ctx->knock_vel[i][0] = combat_clampf(ctx->knock_vel[i][0] + kx, -4000.0f, 4000.0f);
                        ctx->knock_vel[i][1] = combat_clampf(ctx->knock_vel[i][1] + ky, -4000.0f, 4000.0f);
                    }
                    rp->vel[0] = combat_clampf(rp->vel[0] + kx, -4000.0f, 4000.0f);
                    rp->vel[1] = combat_clampf(rp->vel[1] + ky, -4000.0f, 4000.0f);
                    rp->vel[2] = combat_clampf(rp->vel[2] + kz, -4000.0f, 4000.0f);
                    rp->grounded = 0;
                    if ((int)i == sim->local_player_slot) {
                        combat_sync_local_legacy_fields(sim);
                    }
                }
            }
        }

        /* Splash damage to live non-player units (0x4AB374 Chebyshev + LOS) */
        if (raw_dmg > 0) {
            for (i = 0u; i < sim->unit_count; i++) {
                const ow_sim_unit *u = &sim->units[i];
                int64_t eff64;
                if (!u->active || !u->alive) {
                    continue;
                }
                if ((u->is_player || (int32_t)i == sim->player.unit_index) && u->wingman_count <= 0) {
                    continue;
                }
                eff64 = (int64_t)raw_dmg - (int64_t)u->armor;
                if (eff64 < (int64_t)min_dmg) eff64 = (int64_t)min_dmg;
                if (eff64 > 2147483647) eff64 = 2147483647;
                if (eff64 > 0 && ow_ai_rocket_splash(sim, i, epos, srad_i, (int32_t)eff64, raw_dmg))
                    continue;
                if (!ow_proj_splash_can_hit(sim->has_dpc ? &sim->dpc : NULL,
                                            epos, u->pos, srad_i,
                                            OW_PROJ_UNIT_HIT_RADIUS, 0)) {
                    continue;
                }
                if (sim->dpc.raw_data == NULL &&
                    combat_dist_3d_d((double)x, (double)y, (double)z,
                                     (double)u->pos[0], (double)u->pos[1], (double)u->pos[2])
                    > (double)safe_rad) {
                    continue;
                }
                if (eff64 > 0) {
                    ow_sim_damage_unit(sim, i, (int)eff64);
                }
            }
        }
    }

    /* proj_detonate (0x4ABBB4) runs destructible_splash_loop (0x426AFC) for
     * any radius above 0, whatever the damage: armour can turn it into an
     * "attacked" event */
    ow_struct_splash(sim, epos, combat_d_to_i32((double)safe_rad), raw_dmg);
}

/* ---------------------------------------------------------------------------
 * Pickups (ow_player_give_item, mission.c:2840-2945)
 * --------------------------------------------------------------------------- */

static int combat_item_matches_weapon(int32_t item_id, int32_t wid)
{
    switch (item_id) {
    case OW_ITEM_GRENADES: /* 2500 */
        return (wid == OW_WEAP_FRAG_GRENADE || wid == OW_WEAP_ECM_GRENADE ||
                wid == OW_WEAP_CLUSTER_GRENADE || wid == OW_WEAP_FLARE ||
                wid == OW_WEAP_NAPALM_GRENADE);
    case OW_ITEM_MINES: /* 2510 */
        return (wid == OW_WEAP_TIMED_MINE || wid == OW_WEAP_PROX_MINE ||
                wid == OW_WEAP_MINE_B || wid == OW_WEAP_REMOTE_MINE);
    case OW_ITEM_RIFLE_AMMO: /* 2520 */
        return (wid == OW_WEAP_AUTO_RIFLE || wid == OW_WEAP_FLECHETTE ||
                wid == OW_WEAP_FLAMETHROWER || wid == OW_WEAP_PLASMA_CANNON);
    case OW_ITEM_MISSILES:      /* 2530 */
    case OW_ITEM_MISSILES_ALT1: /* 2540 */
    case OW_ITEM_MISSILES_ALT2: /* 2550 */
        return (wid == OW_WEAP_GUIDED_MISSILE || wid == OW_WEAP_ROCKET_POD ||
                wid == OW_WEAP_ANTI_JUMP || wid == OW_WEAP_SWARM_MISSILE);
    default:
        return 0;
    }
}

int ow_combat_pickup_check(ow_sim *sim, int player_slot)
{
    ow_sim_remote_player *rp;
    uint32_t i;

    if (sim == NULL || !combat_valid_slot(player_slot)) return 0;
    rp = &sim->players[player_slot];
    if (!rp->active || !rp->alive || rp->hp <= 0) return 0;

    for (i = 0u; i < sim->pickup_count; i++) {
        ow_sim_pickup *pk = &sim->pickups[i];
        int32_t radius;
        int consumed = 0;

        if (!pk->active) continue;
        if (pk->item_id == OW_ITEM_CYBALL || pk->item_id == OW_ITEM_FLAG_BLUE ||
            pk->item_id == OW_ITEM_FLAG_RED) {
            continue;
        }

        radius = (pk->collision_range > 0)
               ? (((pk->collision_range > 4096) ? 4096 : pk->collision_range) * 32)
               : 256;
        if (radius < 256) radius = 256;
        if (combat_dist_2d(rp->pos, pk->pos) > radius) continue;

        switch (pk->item_id) {
        case OW_ITEM_HEALTH: /* 2600: +max_hp/2, refused when full */
            if (rp->hp < rp->max_hp) {
                int32_t add = rp->max_hp / 2;
                if (add < 1) add = 1;
                rp->hp += add;
                if (rp->hp > rp->max_hp) rp->hp = rp->max_hp;
                consumed = 1;
                combat_push_sfx(sim, OW_SFX_EVT_PICKUP, 0x63, pk->item_id, 1, pk->pos, 100, player_slot);
            }
            break;

        case OW_ITEM_ARMOR: /* 2610: +max_armor/2, refused when full */
            if (rp->armor < rp->max_armor) {
                int32_t add = rp->max_armor / 2;
                if (add < 1) add = 1;
                if (rp->armor < 0) rp->armor = 0;
                rp->armor += add;
                if (rp->armor > rp->max_armor) rp->armor = rp->max_armor;
                consumed = 1;
                combat_push_sfx(sim, OW_SFX_EVT_PICKUP, 0x60, pk->item_id, 1, pk->pos, 100, player_slot);
            }
            break;

        case OW_ITEM_CLOAK: /* 2630: 7200t (0x1C20) */
            rp->combat.cloak_ticks = OW_COMBAT_CLOAK_TICKS;
            rp->combat.radar_sig   = 0;
            consumed = 1;
            combat_push_sfx(sim, OW_SFX_EVT_PICKUP, 0x68, pk->item_id, 1, pk->pos, 100, player_slot);
            break;

        case OW_ITEM_SENSOR_SHIELD: /* 2640: 10800t (0x2A30) */
            rp->combat.sensor_shield_ticks = OW_COMBAT_SHIELD_TICKS;
            consumed = 1;
            combat_push_sfx(sim, OW_SFX_EVT_PICKUP, 0x68, pk->item_id, 1, pk->pos, 100, player_slot);
            break;

        case OW_ITEM_GRENADES:
        case OW_ITEM_MINES:
        case OW_ITEM_RIFLE_AMMO:
        case OW_ITEM_MISSILES:
        case OW_ITEM_MISSILES_ALT1:
        case OW_ITEM_MISSILES_ALT2: {
            uint32_t s;
            for (s = 0u; s < OW_SIM_MAX_WEAPON_SLOTS; s++) {
                int32_t wid = rp->combat.weapon_ids[s];
                if (wid >= 0 && combat_item_matches_weapon(pk->item_id, wid) &&
                    rp->combat.weapon_ammo[s] < rp->combat.weapon_max_ammo[s]) {
                    int32_t add = rp->combat.weapon_max_ammo[s] / 2;
                    if (add < 1) add = 1;
                    rp->combat.weapon_ammo[s] += add;
                    if (rp->combat.weapon_ammo[s] > rp->combat.weapon_max_ammo[s]) {
                        rp->combat.weapon_ammo[s] = rp->combat.weapon_max_ammo[s];
                    }
                    consumed = 1;
                }
            }
            if (consumed) {
                combat_push_sfx(sim, OW_SFX_EVT_PICKUP, 0x63, pk->item_id, 1, pk->pos, 100, player_slot);
            }
            break;
        }

        default:
            break;
        }

        if (consumed) {
            pk->active     = 0;
            pk->respawn_ms = 15000;
            if (player_slot == sim->local_player_slot) {
                combat_sync_local_legacy_fields(sim);
            }
            return pk->item_id;
        }
    }

    return 0;
}

/* ---------------------------------------------------------------------------
 * Respawn & All 6 Multiplayer Rulesets
 * --------------------------------------------------------------------------- */

void ow_combat_respawn_player(ow_sim *sim, int player_slot)
{
    ow_combat_ctx *ctx;
    ow_sim_remote_player *rp;
    const ow_suit_spec *sp;
    int32_t spawn_pos[3] = { 0, 0, 128 };
    int found_spawn = 0;
    uint32_t i, s;

    if (sim == NULL || !combat_valid_slot(player_slot)) return;
    ctx = combat_ctx_get(sim);
    if (ctx == NULL) return;

    rp = &sim->players[player_slot];
    if (!rp->active) return;

    sp = ow_suit_get(rp->combat.suit_class);
    if (sp == NULL) sp = ow_suit_get(OW_SUIT_SCOUT);

    /* Choose spawn point: 0xAF1 objects, team base in CTF, or player unit spawn */
    {
        uint32_t spawn_indices[OW_MIS_MAX_OBJECTS];
        uint32_t spawn_count = 0u;
        for (i = 0u; i < sim->mission.object_count && spawn_count < OW_MIS_MAX_OBJECTS; i++) {
            if (sim->mission.objects[i].type_id == 0xAF1) {
                spawn_indices[spawn_count++] = i;
            }
        }
        if (spawn_count > 0u) {
            uint32_t pick = ((uint32_t)player_slot + (uint32_t)rp->combat.deaths) % spawn_count;
            memcpy(spawn_pos, sim->mission.objects[spawn_indices[pick]].world_pos, sizeof(spawn_pos));
            spawn_pos[2] += 96;
            found_spawn = 1;
        }
    }
    if (!found_spawn && (sim->mp_mode == OW_MP_MODE_CTF) &&
        sim->ctf_flags[(rp->combat.team == 1) ? 1 : 0].active) {
        int t = (rp->combat.team == 1) ? 1 : 0;
        memcpy(spawn_pos, sim->ctf_flags[t].home_pos, sizeof(spawn_pos));
        spawn_pos[2] += 96;
        found_spawn = 1;
    }
    if (!found_spawn && sim->player.unit_index >= 0 &&
        (uint32_t)sim->player.unit_index < sim->mission.unit_count) {
        memcpy(spawn_pos, sim->mission.units[sim->player.unit_index].world_pos, sizeof(spawn_pos));
        spawn_pos[2] += (sim->has_dpc && sim->dpc.raw_data != NULL) ? OW_COL_FEET_CLEARANCE : 0;
        found_spawn = 1;
    }

    rp->alive           = 1;
    rp->hp              = sp->max_hp;
    rp->max_hp          = sp->max_hp;
    rp->armor           = sp->max_armor;
    rp->max_armor       = sp->max_armor;
    rp->jets_enabled    = (sp->has_jets && ((sim->active_effects & OW_EFF_JETS_DISABLED) == 0u)) ? 1 : 0;
    rp->jet_fuel        = rp->jets_enabled ? sp->max_fuel : 0;
    rp->pos[0]          = spawn_pos[0];
    rp->pos[1]          = spawn_pos[1];
    rp->pos[2]          = spawn_pos[2];
    rp->pos_frac[0]     = 0.0f;
    rp->pos_frac[1]     = 0.0f;
    rp->pos_frac[2]     = 0.0f;
    rp->vel[0]          = 0.0f;
    rp->vel[1]          = 0.0f;
    rp->vel[2]          = 0.0f;
    rp->grounded        = 0;
    rp->fire_cooldown_ms = 0;

    rp->combat.respawn_ticks        = 0;
    rp->combat.respawn_wait_ms      = 0;
    rp->combat.air_frames           = 0;
    rp->combat.anti_jump_burn_ticks = 0;
    rp->combat.glider_active        = 0;
    rp->combat.glider_stalled       = 0;
    rp->combat.glider_speed         = 0.0f;
    {
        int16_t resp_ang[3] = { 0, 0, 0 };
        int start_gl = (sim->mission.mission_start == 2 && sp->has_glider && rp->jets_enabled) ? 1 : 0;
        ow_body_init_for_suit(&rp->combat.body, rp->combat.suit_class, rp->pos, resp_ang, start_gl);
        combat_sync_body_to_player(rp);
    }
    rp->combat.carrying_flag_team   = -1;
    rp->combat.radar_sig            = sp->radar_sig;
    ctx->knock_vel[player_slot][0]  = 0.0f;
    ctx->knock_vel[player_slot][1]  = 0.0f;
    ctx->prev_pos[player_slot][0]   = rp->pos[0];
    ctx->prev_pos[player_slot][1]   = rp->pos[1];
    ctx->prev_pos[player_slot][2]   = rp->pos[2];
    ctx->prev_yaw_deg[player_slot]  = rp->yaw_deg;
    ctx->prev_pitch_deg[player_slot] = rp->pitch_deg;
    memset(ctx->weapon_regen_ticks[player_slot], 0,
           sizeof(ctx->weapon_regen_ticks[player_slot]));

    if (rp->combat.weapon_ids[0] == OW_WEAP_OUTBALL) {
        rp->combat.weapon_ids[0]      = OW_WEAP_PULSE_RIFLE;
        rp->combat.weapon_max_ammo[0] = ow_weapon_get(OW_WEAP_PULSE_RIFLE)->max_ammo;
    }
    for (s = 0u; s < OW_SIM_MAX_WEAPON_SLOTS; s++) {
        rp->combat.weapon_ammo[s]     = rp->combat.weapon_max_ammo[s];
        rp->combat.weapon_cd_ticks[s] = 0;
    }

    if (player_slot == sim->local_player_slot) {
        combat_sync_local_legacy_fields(sim);
    }
}

void ow_combat_mp_rules_step(ow_sim *sim, uint32_t dt_ms)
{
    ow_combat_ctx *ctx;
    int32_t dt_ticks;
    uint32_t i;

    if (sim == NULL) return;
    ctx = combat_ctx_get(sim);
    if (ctx == NULL) return;
    dt_ms    = combat_clamp_dt_ms(dt_ms);
    dt_ticks = combat_ms_to_ticks(dt_ms);

    /* 1. Respawn & SP death countdown timers */
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        ow_sim_remote_player *rp = &sim->players[i];
        if (!rp->active || rp->alive) continue;

        if (rp->combat.respawn_ticks > 0) {
            rp->combat.respawn_ticks -= dt_ticks;
            if (rp->combat.respawn_ticks < 0) rp->combat.respawn_ticks = 0;
        }
        rp->combat.body.death_timer_4610 = (int16_t)(rp->combat.respawn_ticks > 32767 ? 32767 : rp->combat.respawn_ticks);
        if (sim->mission.multiplayer) {
            if (rp->combat.respawn_ticks == 0) {
                if (rp->combat.respawn_wait_ms > 0) {
                    rp->combat.respawn_wait_ms -= (int32_t)dt_ms;
                    if (rp->combat.respawn_wait_ms < 0) rp->combat.respawn_wait_ms = 0;
                }
                if (rp->combat.respawn_wait_ms == 0) {
                    ow_combat_respawn_player(sim, (int)i);
                }
            }
        } else {
            if (rp->combat.respawn_ticks == 0 &&
                rp->combat.body.fall_death_timer_4612 == 0 &&
                sim->mission_result == OW_MISSION_RUNNING) {
                sim->mission_result = OW_MISSION_FAILED;
                ow_sim_push_text_message(sim, "MISSION FAILED");
            }
        }
    }

    if (!sim->mission.multiplayer || sim->mp_match_over) {
        return;
    }

    /* 2. Mode-specific MP rules */
    switch (sim->mp_mode) {
    case OW_MP_MODE_FFA:
        if (sim->mp_score_limit > 0) {
            for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
                if (sim->players[i].active && sim->players[i].combat.score >= sim->mp_score_limit) {
                    sim->mp_match_over  = 1;
                    sim->mp_winner_slot = (int32_t)i;
                    break;
                }
            }
        }
        break;

    case OW_MP_MODE_ASSASSIN: {
        int cur = ctx->state.assassin_target_slot;
        if (!combat_valid_slot(cur) || !sim->players[cur].active || !sim->players[cur].alive) {
            uint32_t start = combat_valid_slot(cur) ? ((uint32_t)cur + 1u) % OW_SIM_MAX_PLAYERS : 0u;
            ctx->state.assassin_target_slot = -1;
            for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
                uint32_t cand = (start + i) % OW_SIM_MAX_PLAYERS;
                if (sim->players[cand].active && sim->players[cand].alive) {
                    ctx->state.assassin_target_slot = (int32_t)cand;
                    break;
                }
            }
        }
        if (sim->mp_score_limit > 0) {
            for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
                if (sim->players[i].active && sim->players[i].combat.score >= sim->mp_score_limit) {
                    sim->mp_match_over  = 1;
                    sim->mp_winner_slot = (int32_t)i;
                    break;
                }
            }
        }
        break;
    }

    case OW_MP_MODE_SMEAR_CYBORG:
        if (sim->cyball_active) {
            if (combat_valid_slot(sim->cyball_carrier_slot)) {
                ow_sim_remote_player *cp = &sim->players[sim->cyball_carrier_slot];
                if (cp->active && cp->alive) {
                    sim->cyball_pos[0] = cp->pos[0];
                    sim->cyball_pos[1] = cp->pos[1];
                    sim->cyball_pos[2] = cp->pos[2];
                } else {
                    sim->cyball_carrier_slot = -1;
                }
            } else {
                for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
                    ow_sim_remote_player *rp = &sim->players[i];
                    if (!rp->active || !rp->alive) continue;
                    if (combat_dist_2d(rp->pos, sim->cyball_pos) <= OW_COMBAT_CTF_TOUCH_RADIUS) {
                        sim->cyball_carrier_slot      = (int32_t)i;
                        rp->combat.carrying_flag_team = 2;
                        combat_push_sfx(sim, OW_SFX_EVT_FLAG, 0x53, 0, 1, rp->pos, 100, (int32_t)i);
                        ow_sim_push_text_message(sim, "CYBALL PICKED UP");
                        break;
                    }
                }
            }
        }
        if (sim->mp_score_limit > 0) {
            for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
                if (sim->players[i].active && sim->players[i].combat.score >= sim->mp_score_limit) {
                    sim->mp_match_over  = 1;
                    sim->mp_winner_slot = (int32_t)i;
                    break;
                }
            }
        }
        break;

    case OW_MP_MODE_TEAM_WAR: {
        int active_cnt[2] = { 0, 0 };
        int alive_cnt[2]  = { 0, 0 };
        int t;
        for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
            if (!sim->players[i].active) continue;
            t = (sim->players[i].combat.team == 1) ? 1 : 0;
            active_cnt[t]++;
            if (sim->players[i].alive) alive_cnt[t]++;
        }
        for (t = 0; t < 2; t++) {
            int opp = 1 - t;
            if (active_cnt[opp] > 0 && alive_cnt[opp] == 0 && alive_cnt[t] > 0) {
                if (!ctx->team_wipe_awarded[t]) {
                    sim->mp_team_scores[t] += 25; /* +25 team elimination bonus (mission.c:26470) */
                    ctx->team_wipe_awarded[t] = 1;
                    ow_sim_push_text_message(sim, t == 0 ? "BLUE TEAM BONUS (+25)" : "RED TEAM BONUS (+25)");
                }
            } else if (alive_cnt[opp] > 0) {
                ctx->team_wipe_awarded[t] = 0;
            }
        }
        if (sim->mp_score_limit > 0) {
            for (t = 0; t < 2; t++) {
                if (sim->mp_team_scores[t] >= sim->mp_score_limit) {
                    sim->mp_match_over  = 1;
                    sim->mp_winner_slot = t;
                    break;
                }
            }
        }
        break;
    }

    case OW_MP_MODE_CTF: {
        int f;
        /* Update carried flag positions & dropped auto-return timers */
        for (f = 0; f < 2; f++) {
            ow_flag_state *fl = &sim->ctf_flags[f];
            if (!fl->active) continue;
            if (fl->state == OW_FLAG_CARRIED) {
                if (combat_valid_slot(fl->carrier_slot) &&
                    sim->players[fl->carrier_slot].active &&
                    sim->players[fl->carrier_slot].alive) {
                    memcpy(fl->pos, sim->players[fl->carrier_slot].pos, sizeof(fl->pos));
                } else {
                    fl->state         = OW_FLAG_DROPPED;
                    fl->carrier_slot  = -1;
                    fl->drop_timer_ms = OW_COMBAT_CTF_RETURN_MS;
                }
            } else if (fl->state == OW_FLAG_DROPPED) {
                if (fl->drop_timer_ms > (int32_t)dt_ms) {
                    fl->drop_timer_ms -= (int32_t)dt_ms;
                } else {
                    fl->state         = OW_FLAG_AT_BASE;
                    fl->carrier_slot  = -1;
                    fl->drop_timer_ms = 0;
                    memcpy(fl->pos, fl->home_pos, sizeof(fl->pos));
                    combat_push_sfx(sim, OW_SFX_EVT_FLAG, 0x53, 3, 1, fl->home_pos, 100, -1);
                }
            }
        }

        /* Evaluate player interactions: take enemy flag, return own dropped flag, capture */
        for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
            ow_sim_remote_player *rp = &sim->players[i];
            int my_team, en_team;
            ow_flag_state *my_flag;
            ow_flag_state *en_flag;

            if (!rp->active || !rp->alive) continue;
            my_team = (rp->combat.team == 1) ? 1 : 0;
            en_team = 1 - my_team;
            my_flag = &sim->ctf_flags[my_team];
            en_flag = &sim->ctf_flags[en_team];

            /* Return own dropped flag on touch */
            if (my_flag->active && my_flag->state == OW_FLAG_DROPPED &&
                combat_dist_2d(rp->pos, my_flag->pos) <= OW_COMBAT_CTF_TOUCH_RADIUS) {
                my_flag->state         = OW_FLAG_AT_BASE;
                my_flag->carrier_slot  = -1;
                my_flag->drop_timer_ms = 0;
                memcpy(my_flag->pos, my_flag->home_pos, sizeof(my_flag->pos));
                combat_push_sfx(sim, OW_SFX_EVT_FLAG, 0x53, 3, 1, rp->pos, 100, (int32_t)i);
                ow_sim_push_text_message(sim, my_team == 0 ? "BLUE FLAG RETURNED" : "RED FLAG RETURNED");
            }

            /* Pick up enemy flag if at base or dropped */
            if (en_flag->active && rp->combat.carrying_flag_team < 0 &&
                (en_flag->state == OW_FLAG_AT_BASE || en_flag->state == OW_FLAG_DROPPED) &&
                combat_dist_2d(rp->pos, en_flag->pos) <= OW_COMBAT_CTF_TOUCH_RADIUS) {
                en_flag->state                = OW_FLAG_CARRIED;
                en_flag->carrier_slot         = (int32_t)i;
                en_flag->drop_timer_ms        = 0;
                rp->combat.carrying_flag_team = en_team;
                memcpy(en_flag->pos, rp->pos, sizeof(en_flag->pos));
                combat_push_sfx(sim, OW_SFX_EVT_FLAG, 0x53, 0, 1, rp->pos, 100, (int32_t)i);
                ow_sim_push_text_message(sim, en_team == 0 ? "BLUE FLAG TAKEN" : "RED FLAG TAKEN");
            }

            /* Capture enemy flag at own base (own flag must be AT_BASE) -> +10 points */
            if (rp->combat.carrying_flag_team == en_team &&
                my_flag->active && my_flag->state == OW_FLAG_AT_BASE) {
                int at_home = (combat_dist_2d(rp->pos, my_flag->home_pos) <= OW_COMBAT_CTF_TOUCH_RADIUS) ||
                              combat_in_volume(sim, (my_team == 0) ? OW_VOL_CTF_BASE_0 : OW_VOL_CTF_BASE_1, rp->pos);
                if (at_home) {
                    sim->mp_team_scores[my_team] += 10;
                    rp->combat.score             += 10;
                    rp->combat.carrying_flag_team = -1;
                    en_flag->state                = OW_FLAG_AT_BASE;
                    en_flag->carrier_slot         = -1;
                    en_flag->drop_timer_ms        = 0;
                    memcpy(en_flag->pos, en_flag->home_pos, sizeof(en_flag->pos));
                    combat_push_sfx(sim, OW_SFX_EVT_FLAG, 0x53, 2, 0, rp->pos, 100, (int32_t)i);
                    ow_sim_push_text_message(sim, my_team == 0 ? "BLUE TEAM SCORES (+10)" : "RED TEAM SCORES (+10)");
                }
            }
        }

        if (sim->mp_score_limit > 0) {
            for (f = 0; f < 2; f++) {
                if (sim->mp_team_scores[f] >= sim->mp_score_limit) {
                    sim->mp_match_over  = 1;
                    sim->mp_winner_slot = f;
                    break;
                }
            }
        }
        break;
    }

    case OW_MP_MODE_RUGBY: {
        int ball_in_flight = 0;
        for (i = 0u; i < OW_SIM_MAX_PROJECTILES; i++) {
            if (sim->projectiles[i].active && sim->projectiles[i].weapon_id == OW_WEAP_OUTBALL) {
                ball_in_flight = 1;
                break;
            }
        }
        if (ctx->state.outball_active && !ball_in_flight) {
            if (combat_valid_slot(ctx->state.outball_carrier_slot)) {
                int cs = ctx->state.outball_carrier_slot;
                ow_sim_remote_player *cp = &sim->players[cs];
                if (cp->active && cp->alive) {
                    int opp_goal = (cp->combat.team == 1) ? 0 : 1;
                    uint16_t goal_vid = (opp_goal == 0) ? OW_VOL_RUGBY_GOAL_0 : OW_VOL_RUGBY_GOAL_1;
                    memcpy(ctx->state.outball_pos, cp->pos, sizeof(cp->pos));
                    if (combat_in_volume(sim, goal_vid, cp->pos) ||
                        ((ctx->state.has_rugby_goals & (1 << opp_goal)) != 0 &&
                         combat_dist_2d(cp->pos, ctx->state.rugby_goal_pos[opp_goal]) <= OW_COMBAT_CTF_TOUCH_RADIUS)) {
                        combat_score_rugby_goal(sim, opp_goal, cs);
                    }
                } else {
                    ctx->state.outball_carrier_slot = -1;
                }
            } else {
                for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
                    ow_sim_remote_player *rp = &sim->players[i];
                    if (!rp->active || !rp->alive) continue;
                    if (combat_dist_2d(rp->pos, ctx->state.outball_pos) <= OW_COMBAT_CTF_TOUCH_RADIUS) {
                        (void)ow_combat_apply_player_hit(sim, (int)i, OW_DMG_MODE_OUTBALL, 0, -1, 0.0f, 0.0f, 0.0f);
                        break;
                    }
                }
            }
        }
        if (sim->mp_score_limit > 0) {
            int t;
            for (t = 0; t < 2; t++) {
                if (sim->mp_team_scores[t] >= sim->mp_score_limit) {
                    sim->mp_match_over  = 1;
                    sim->mp_winner_slot = t;
                    break;
                }
            }
        }
        break;
    }

    default:
        break;
    }

    if (combat_valid_slot(sim->local_player_slot) && sim->players[sim->local_player_slot].active) {
        combat_sync_local_legacy_fields(sim);
    }
}

/* ---------------------------------------------------------------------------
 * Per-Player Movement, Jetpack, Glider & Weapons Tick
 * --------------------------------------------------------------------------- */

static void combat_step_player(ow_sim *sim, ow_combat_ctx *ctx, int slot,
                               uint32_t dt_ms, int32_t dt_ticks, float dt_s)
{
    ow_sim_remote_player *rp = &sim->players[slot];
    const ow_suit_spec *sp;
    uint32_t acts = 0u, pressed = 0u;
    int is_local = (slot == sim->local_player_slot);
    ow_body_tick_events bev;
    float mdx = 0.0f, mdy = 0.0f;
    int mp_resp = 0, mp_oob = 0;
    int32_t end_res = 0;
    uint32_t s;

    if (!rp->active) return;

    sp = ow_suit_get(rp->combat.suit_class);
    if (sp == NULL) sp = ow_suit_get(OW_SUIT_SCOUT);

    /* Enforce Effect 12 TurnOffJets */
    if ((sim->active_effects & OW_EFF_JETS_DISABLED) != 0u) {
        rp->jets_enabled                = 0;
        rp->jet_fuel                    = 0;
        rp->combat.glider_active        = 0;
        rp->combat.glider_stalled       = 0;
        rp->combat.body.glider_active   = 0u;
        rp->combat.body.glider_stalled  = 0u;
    }

    /* Powerup timers */
    if (rp->combat.cloak_ticks > 0) {
        int32_t prev = rp->combat.cloak_ticks;
        rp->combat.cloak_ticks -= dt_ticks;
        if (rp->combat.cloak_ticks < 0) rp->combat.cloak_ticks = 0;
        if (prev > OW_COMBAT_POWERUP_WARN_TICKS && rp->combat.cloak_ticks <= OW_COMBAT_POWERUP_WARN_TICKS) {
            combat_push_sfx(sim, OW_SFX_EVT_UI, 0x68, OW_ITEM_CLOAK, 0, rp->pos, 80, slot);
        }
    }
    if (rp->combat.sensor_shield_ticks > 0) {
        int32_t prev = rp->combat.sensor_shield_ticks;
        rp->combat.sensor_shield_ticks -= dt_ticks;
        if (rp->combat.sensor_shield_ticks < 0) rp->combat.sensor_shield_ticks = 0;
        if (prev > OW_COMBAT_POWERUP_WARN_TICKS && rp->combat.sensor_shield_ticks <= OW_COMBAT_POWERUP_WARN_TICKS) {
            combat_push_sfx(sim, OW_SFX_EVT_UI, 0x68, OW_ITEM_SENSOR_SHIELD, 0, rp->pos, 80, slot);
        }
    }

    /* Anti-Jump disruptor burn timer: drains jet fuel by dt_ticks * 4 (mission.c:26428) */
    if (rp->combat.anti_jump_burn_ticks > 0) {
        int32_t burn_drain = dt_ticks * 4;
        rp->combat.anti_jump_burn_ticks -= dt_ticks;
        if (rp->combat.anti_jump_burn_ticks < 0) rp->combat.anti_jump_burn_ticks = 0;
        rp->jet_fuel -= burn_drain;
        if (rp->jet_fuel < 0) rp->jet_fuel = 0;
    }

    if (rp->combat.fire_sig_ticks > 0) {
        rp->combat.fire_sig_ticks -= dt_ticks;
        if (rp->combat.fire_sig_ticks < 0) rp->combat.fire_sig_ticks = 0;
    }

    /* Weapon cooldowns & per-slot recharge (0x475808 ow_weapon_cooldown_tick, mission.c:21704) */
    for (s = 0u; s < OW_SIM_MAX_WEAPON_SLOTS; s++) {
        int32_t wid = rp->combat.weapon_ids[s];
        const ow_weapon_spec *ws;
        int32_t regen_iv;
        int32_t *acc;
        if (wid < 0) continue;
        ws = ow_weapon_get(wid);
        if (ws == NULL) continue;
        regen_iv = ((ws->flags & OW_WFLAG_REGEN) != 0u) ? ws->regen_ticks : 0;
        acc      = (s == 0u) ? &rp->combat.pulse_regen_ticks
                             : &ctx->weapon_regen_ticks[slot][s];
        ow_proj_weapon_cooldown_tick(&rp->combat.weapon_cd_ticks[s],
                                     &rp->combat.weapon_ammo[s],
                                     rp->combat.weapon_max_ammo[s],
                                     regen_iv,
                                     acc,
                                     dt_ticks);
        if (s == 0u) {
            ctx->weapon_regen_ticks[slot][0] = rp->combat.pulse_regen_ticks;
        }
    }
    if (rp->combat.active_weapon_slot >= 0 &&
        (uint32_t)rp->combat.active_weapon_slot < OW_SIM_MAX_WEAPON_SLOTS) {
        rp->fire_cooldown_ms = combat_clamp_i64_i32(
            ((int64_t)rp->combat.weapon_cd_ticks[rp->combat.active_weapon_slot] * 1000) /
            (int64_t)OW_COMBAT_TICKS_PER_SEC);
    }

    /* No early return once the mission has a result: the end is only queued
     * (0x9549F0) and mission_sim_tick (0x433F70) keeps running players until
     * the queue finishes, so a player coasts to a stop after a win (the
     * original Mik01_route trace, ticks 1518-1547). Results are only set while
     * the mission is still running. */

    /* Retail 0x46E974 (mission.c:26366): while awaiting MP respawn (p[0x4630] != 0),
     * skip body_control_tick and bounds checks so the dead body does not fall through void. */
    if (sim->mission.multiplayer && !rp->alive &&
        rp->combat.respawn_ticks == 0 && rp->combat.respawn_wait_ms > 0) {
        rp->combat.anim_time_s += dt_s;
        return;
    }

    combat_sync_player_to_body(rp);

    if (rp->alive && rp->hp > 0 && rp->combat.body.dead == 0u) {
        acts    = combat_resolve_actions(&rp->last_input);
        pressed = acts & ~ctx->prev_actions[slot];
        ctx->prev_actions[slot] = acts;

        /* Weapon switching (WEAP_NEXT / WEAP_PREV) */
        {
            uint32_t cur_slot = (rp->combat.active_weapon_slot >= 0 &&
                                 (uint32_t)rp->combat.active_weapon_slot < OW_SIM_MAX_WEAPON_SLOTS)
                              ? (uint32_t)rp->combat.active_weapon_slot : 0u;
            if ((pressed & OW_SIM_ACT_WEAP_NEXT) != 0u) {
                for (s = 1u; s <= OW_SIM_MAX_WEAPON_SLOTS; s++) {
                    uint32_t next = (cur_slot + s) % OW_SIM_MAX_WEAPON_SLOTS;
                    if (rp->combat.weapon_ids[next] >= 0) {
                        rp->combat.active_weapon_slot = (int32_t)next;
                        cur_slot = next;
                        break;
                    }
                }
            }
            if ((pressed & OW_SIM_ACT_WEAP_PREV) != 0u) {
                for (s = 1u; s <= OW_SIM_MAX_WEAPON_SLOTS; s++) {
                    uint32_t prev = (cur_slot + OW_SIM_MAX_WEAPON_SLOTS - s) % OW_SIM_MAX_WEAPON_SLOTS;
                    if (rp->combat.weapon_ids[prev] >= 0) {
                        rp->combat.active_weapon_slot = (int32_t)prev;
                        break;
                    }
                }
            }
        }

        /* Crouch toggle, Suit switch, Remote Mine Detonate */
        if ((pressed & OW_SIM_ACT_CROUCH_TOGGLE) != 0u) {
            ctx->crouch_toggled[slot] = !ctx->crouch_toggled[slot];
        }
        rp->combat.crouching = ((acts & OW_SIM_ACT_CROUCH) != 0u || ctx->crouch_toggled[slot]) ? 1 : 0;

        if ((pressed & OW_SIM_ACT_SUIT_NEXT) != 0u && !sim->mission.multiplayer) {
            int cur_suit  = (rp->combat.suit_class >= 0 && rp->combat.suit_class < (int)OW_COMBAT_SUIT_COUNT)
                          ? rp->combat.suit_class : 0;
            int next_suit = (cur_suit + 1) % (int)OW_COMBAT_SUIT_COUNT;
            ow_combat_apply_suit_loadout(sim, slot, next_suit, rp->combat.gender, sim->mission.weapons);
            sp = ow_suit_get(next_suit);
        }

        if ((pressed & OW_SIM_ACT_REMOTE_DET) != 0u) {
            (void)ow_combat_detonate_remote_mines(sim, slot);
        }

#if !defined(OW_STAGE2_HAVE_AI_CAMPAIGN) || !OW_STAGE2_HAVE_AI_CAMPAIGN
        if ((pressed & OW_SIM_ACT_USE_SWITCH) != 0u && sim->has_dpc && sim->ai_ctx == NULL) {
            uint32_t vi, si;
            uint16_t hit_sid = 0u, hit_inst = 0u;
            int found_door = 0;
            if (sim->dpc.raw_data != NULL) {
                ow_col_point_query_result pq;
                ow_col_world_point_query(&sim->dpc, rp->pos, &pq);
                for (vi = 0u; vi < pq.count; vi++) {
                    uint16_t sid = (uint16_t)pq.tags[vi];
                    if (sid == OW_SW_DOOR_A || sid == OW_SW_DOOR_B ||
                        sid == OW_SW_DOOR_C || sid == OW_SW_DOOR_D) {
                        hit_sid    = sid;
                        hit_inst   = (uint16_t)pq.subs[vi];
                        found_door = 1;
                        break;
                    }
                }
            } else {
                for (vi = 0u; vi < sim->dpc.volume_count; vi++) {
                    const ow_dpc_volume *vol = &sim->dpc.volumes[vi];
                    if ((vol->special_id == OW_SW_DOOR_A || vol->special_id == OW_SW_DOOR_B ||
                         vol->special_id == OW_SW_DOOR_C || vol->special_id == OW_SW_DOOR_D) &&
                        ow_dpc_volume_contains(vol, rp->pos)) {
                        hit_sid    = vol->special_id;
                        hit_inst   = vol->instance;
                        found_door = 1;
                        break;
                    }
                }
            }
            if (found_door) {
                for (si = 0u; si < sim->dpc.switch_count; si++) {
                    ow_dpc_switch *sw = &sim->dpc.switches[si];
                    if (!sw->destroyed && sw->child_count > 1u &&
                        sw->special_id == hit_sid &&
                        (hit_inst == 0u || sw->instance == hit_inst)) {
                        ow_dpc_set_switch_state(&sim->dpc, si,
                            (uint8_t)((sw->state + 1u) % sw->child_count));
                    }
                }
            }
        }
#endif

        mdx = isfinite(rp->last_input.mouse_dx) ? rp->last_input.mouse_dx : 0.0f;
        mdy = isfinite(rp->last_input.mouse_dy) ? rp->last_input.mouse_dy : 0.0f;
        rp->last_input.mouse_dx = 0.0f;
        rp->last_input.mouse_dy = 0.0f;
        if (is_local) {
            sim->input.mouse_dx = 0.0f;
            sim->input.mouse_dy = 0.0f;
        }

        /* 0x433F70 #4: Glider deploy / retract toggle (Key 0x30) BEFORE 0x428980 */
        {
            int g_tog = ow_body_toggle_glider(&rp->combat.body,
                                              (acts & OW_SIM_ACT_GLIDER) != 0u,
                                              sp->has_glider, sp->has_glider,
                                              rp->jets_enabled);
            if (g_tog > 0) {
                combat_push_sfx(sim, OW_SFX_EVT_GLIDER, 0x52, 1, 1, rp->pos, 90, slot);
            } else if (g_tog < 0) {
                combat_push_sfx(sim, OW_SFX_EVT_GLIDER, 0x52, 0, 1, rp->pos, 80, slot);
            }
        }
    } else {
        ctx->prev_actions[slot] = 0u;
    }

    /* Save pre-step pose for compatibility telemetry */
    ctx->prev_pos[slot][0]    = rp->pos[0];
    ctx->prev_pos[slot][1]    = rp->pos[1];
    ctx->prev_pos[slot][2]    = rp->pos[2];
    ctx->prev_yaw_deg[slot]   = rp->yaw_deg;
    ctx->prev_pitch_deg[slot] = rp->pitch_deg;

    ctx->jet_tick_counter[slot] = (int32_t)sim->clock.frame_count;
    rp->combat.jet_recharge_tick = (int32_t)sim->clock.frame_count;

    /* Exact verified 0x428980 player_body_control_tick + 0x42B9D4 + 0x42BBCC + 0x42F8E0 */
    rp->combat.body.motion_female = (uint8_t)(rp->combat.gender != 0);
    ow_body_control_context body_ctx = {combat_landing_hit, sim, slot, is_local && sim->input.scripted,
                                        is_local ? &sim->escorts : NULL};
    /* In an assassin's grip the body gets no controls (0x47117C ticks it on
     * the empty input slot 1). The player can still fire. */
    const int held = rp->combat.body.held;
    ow_body_control_tick(&rp->combat.body,
                         rp->pos,
                         &rp->jet_fuel,
                         sp->max_fuel,
                         (rp->jets_enabled && sp->has_jets) ? 1 : 0,
                         (rp->combat.anti_jump_burn_ticks > 0) ? 1 : 0,
                         held ? 0u : acts,
                         held ? 0.0f : mdx,
                         held ? 0.0f : mdy,
                         is_local,
                         &sim->clock,
                         sim->has_dpc ? &sim->dpc : NULL,
                         sim->ramps.loaded ? &sim->ramps : NULL,
                         combat_body_rand15, sim, &body_ctx,
                         &bev);

    /* Apply optional knockback impulse decay from explosions/heavy hits */
    if (ctx->knock_vel[slot][0] != 0.0f || ctx->knock_vel[slot][1] != 0.0f) {
        float damp = (rp->combat.body.airborne == 0u)
                   ? combat_clampf(1.0f - 8.0f * dt_s, 0.0f, 1.0f)
                   : combat_clampf(1.0f - 1.5f * dt_s, 0.0f, 1.0f);
        rp->pos[0] = combat_sat_add_i32(rp->pos[0], combat_d_to_i32(trunc((double)ctx->knock_vel[slot][0] * (double)dt_s)));
        rp->pos[1] = combat_sat_add_i32(rp->pos[1], combat_d_to_i32(trunc((double)ctx->knock_vel[slot][1] * (double)dt_s)));
        ctx->knock_vel[slot][0] *= damp;
        ctx->knock_vel[slot][1] *= damp;
        if (fabsf(ctx->knock_vel[slot][0]) < 1.0f) ctx->knock_vel[slot][0] = 0.0f;
        if (fabsf(ctx->knock_vel[slot][1]) < 1.0f) ctx->knock_vel[slot][1] = 0.0f;
    }

    combat_sync_body_to_player(rp);

    if (is_local) {
        sim->player.last_hf_hit     = bev.hf_hit;
        sim->player.last_hf_depth   = bev.hf_depth;
        sim->player.last_hf_push[0] = bev.hf_push[0];
        sim->player.last_hf_push[1] = bev.hf_push[1];
        sim->player.last_hf_push[2] = bev.hf_push[2];
        if (rp->combat.body.ground_z != OW_COL_NO_GROUND_Z) {
            sim->player.last_ground_z = rp->combat.body.ground_z;
        }
    }

    /* Emit audio / damage events from 0x428980 & 0x42F8E0 */
    if (bev.jet_thrust_sfx) {
        combat_push_sfx(sim, OW_SFX_EVT_JETPACK, 0x52, rp->jet_fuel, 1, rp->pos,
                        rp->combat.body.glider_active ? 85 : 95, slot);
    }
    if (bev.stall_warn_sfx) {
        combat_push_sfx(sim, OW_SFX_EVT_GLIDER, 0x80, 2, 0, rp->pos, 100, slot);
    }
    if (bev.landing_thud_vol > 0) {
        combat_push_sfx(sim, OW_SFX_EVT_FALL, 0x49, -bev.landing_pre_vz, 1, rp->pos,
                        bev.landing_thud_vol, slot);
    }
    if (bev.glider_crashed && rp->alive) {
        (void)ow_combat_apply_player_hit(sim, slot, 20, 1, -1, 0.0f, 0.0f, 0.0f);
    }
    if (bev.acid_dmg && rp->alive) {
        (void)ow_combat_apply_player_hit(sim, slot, 1, 1, -1, 0.0f, 0.0f, 0.0f);
    }
    if (bev.in_killzone && rp->alive) {
        (void)ow_combat_apply_player_hit(sim, slot, 500, 500, -1, 0.0f, 0.0f, 0.0f);
    }
    rp->combat.in_hazard_volume = bev.in_water ? (int32_t)OW_VOL_WATER : 0;

    /* Exact 0x470EA4 player_world_bounds_check + 0x46E974 #10 death timers (4612/4614) */
    {
        uint32_t bfl = ow_body_world_bounds_check(&rp->combat.body, rp->pos, sim->mission.bounds);
        int16_t saved_4610 = rp->combat.body.death_timer_4610;
        if ((bfl & 1u) != 0u && sim->mission.multiplayer) {
            combat_drop_carried_objectives(sim, slot);
        }
        /* Let ow_combat_mp_rules_step own combat death_timer_4610 to avoid double-stepping */
        rp->combat.body.death_timer_4610 = 0;
        end_res = ow_body_death_timers_tick(&rp->combat.body, dt_ticks,
                                            sim->mission.multiplayer,
                                            &mp_resp, &mp_oob);
        rp->combat.body.death_timer_4610 = saved_4610;

        if (mp_oob && rp->alive) {
            rp->hp = 0;
            rp->alive = 0;
            rp->combat.deaths++;
            rp->combat.respawn_ticks         = OW_COMBAT_MP_RESPAWN_TICKS;
            rp->combat.respawn_wait_ms       = OW_COMBAT_MP_RESPAWN_WAIT_MS;
            rp->combat.body.death_timer_4610 = OW_COMBAT_MP_RESPAWN_TICKS;
            combat_drop_carried_objectives(sim, slot);
        } else if (mp_resp && rp->combat.body.dead != 0u) {
            rp->combat.deaths++;
            ow_combat_respawn_player(sim, slot);
            return;
        }
        if (!sim->mission.multiplayer && end_res != 0 &&
            sim->mission_result == OW_MISSION_RUNNING) {
            sim->mission_result = end_res;
        }
    }

    /* Update radar signature (mission.c:26224-26403) */
    {
        int32_t sig = sp->radar_sig;
        if (rp->combat.glider_active || rp->combat.fire_sig_ticks > 0) {
            sig += OW_COMBAT_FIRE_SIG_BONUS;
        }
        if (rp->combat.cloak_ticks > 0) {
            sig = 0;
        }
        rp->combat.radar_sig = sig;
    }

    /* Weapon firing inputs & pickups (only while alive and not in death fall) */
    if (rp->alive && rp->hp > 0 && rp->combat.body.dead == 0u) {
        if ((acts & OW_SIM_ACT_FIRE_PRIMARY) != 0u) {
            (void)ow_combat_fire_slot(sim, slot, rp->combat.active_weapon_slot);
        } else if ((acts & OW_SIM_ACT_FIRE_SECONDARY) != 0u) {
            int sec = rp->combat.active_weapon_slot;
            if (rp->combat.weapon_ids[2] >= 0) sec = 2;
            else if (rp->combat.weapon_ids[3] >= 0) sec = 3;
            else if (rp->combat.weapon_ids[1] >= 0) sec = 1;
            (void)ow_combat_fire_slot(sim, slot, sec);
        }

        /* Pickup check */
        (void)ow_combat_pickup_check(sim, slot);
    }

    rp->combat.anim_time_s += dt_s;
    (void)dt_ms;
}

/* ---------------------------------------------------------------------------
 * Projectiles, Mines & Napalm Simulation Step (0x4A9888, mission.c:20856-21055)
 * --------------------------------------------------------------------------- */

static void combat_step_projectiles(ow_sim *sim, ow_combat_ctx *ctx,
                                    uint32_t dt_ms, float dt_s)
{
    uint32_t i;
    float dt_frames = (sim->clock.frames_60hz > 0.0f)
                    ? sim->clock.frames_60hz
                    : ((float)dt_ms * 0.06f);
    float dt_sec    = (float)((double)dt_frames * (1.0 / 60.0));
    if (!isfinite(dt_sec) || dt_sec <= 0.0f) dt_sec = dt_s;

    /* Pass 1 (0x4A9888 lines 20865-20871): snapshot previous positions */
    for (i = 0u; i < OW_SIM_MAX_PROJECTILES; i++) {
        ow_sim_projectile *pr = &sim->projectiles[i];
        if (!pr->active) continue;
        pr->prev_pos[0] = pr->pos[0];
        pr->prev_pos[1] = pr->pos[1];
        pr->prev_pos[2] = pr->pos[2];
    }

    /* Pass 2 (0x4A9888 lines 20873-21050): movers, ECM flare lure, 0x4A8D28 collide, TTL */
    for (i = 0u; i < OW_SIM_MAX_PROJECTILES; i++) {
        ow_sim_projectile *pr = &sim->projectiles[i];
        const ow_weapon_spec *ws;
        int hit_something = 0;
        int mover;

        if (!pr->active) continue;
        ws = ow_weapon_get(pr->weapon_id);
        pr->vel[0] = combat_clampf(pr->vel[0], -100000.0f, 100000.0f);
        pr->vel[1] = combat_clampf(pr->vel[1], -100000.0f, 100000.0f);
        pr->vel[2] = combat_clampf(pr->vel[2], -100000.0f, 100000.0f);

        mover = pr->mover_kind;
        if (mover == OW_PROJ_MOVER_NONE && ws != NULL) {
            if ((ws->flags & OW_WFLAG_SWARM) != 0u)        mover = OW_PROJ_MOVER_SWARM;
            else if ((ws->flags & OW_WFLAG_HOMING) != 0u)  mover = OW_PROJ_MOVER_HOMING;
            else if ((ws->flags & OW_WFLAG_GRAVITY) != 0u) mover = OW_PROJ_MOVER_BALLISTIC;
            else                                           mover = OW_PROJ_MOVER_LINEAR;
            pr->mover_kind = mover;
        }

        /* Mover dispatch matching 0x4A9888 sub-ticks (0x451A80, 0x451624, 0x48FF48, 0x41E59C) */
        if (mover == OW_PROJ_MOVER_HOMING || mover == OW_PROJ_MOVER_SWARM) {
            int have_tgt = 0;
            int32_t tpos[3] = { 0, 0, 0 };
            uint32_t j;

            /* Mover 2 also accelerates unguided rockets. Only guided
             * movers accept a target or ECM lure (+0x14, 0x4A9888). */
            int guided = mover == OW_PROJ_MOVER_SWARM || (ws && (ws->flags & OW_WFLAG_HOMING));
            for (j = 0u; guided && j < OW_SIM_MAX_PROJECTILES; j++) {
                const ow_sim_projectile *ecm = &sim->projectiles[j];
                if (j == i || !ecm->active || ecm->weapon_id != OW_WEAP_ECM_GRENADE) continue;
                if (ow_proj_dist_approx(pr->pos, ecm->pos) <= OW_PROJ_ECM_LURE_DIST_0x2580) {
                    tpos[0]  = ecm->pos[0];
                    tpos[1]  = ecm->pos[1];
                    tpos[2]  = ecm->pos[2];
                    have_tgt = 1;
                    break;
                }
            }

            if (guided && !have_tgt && combat_valid_slot(pr->target_player) &&
                sim->players[pr->target_player].active &&
                sim->players[pr->target_player].alive &&
                sim->players[pr->target_player].combat.cloak_ticks == 0) {
                tpos[0]  = sim->players[pr->target_player].pos[0];
                tpos[1]  = sim->players[pr->target_player].pos[1];
                tpos[2]  = sim->players[pr->target_player].pos[2] + 48;
                have_tgt = 1;
            } else if (guided && !have_tgt && pr->target_unit >= 0 &&
                       (uint32_t)pr->target_unit < sim->unit_count &&
                       sim->units[pr->target_unit].active &&
                       sim->units[pr->target_unit].alive) {
                tpos[0]  = sim->units[pr->target_unit].pos[0];
                tpos[1]  = sim->units[pr->target_unit].pos[1];
                tpos[2]  = sim->units[pr->target_unit].pos[2] + 48;
                have_tgt = 1;
            }

            if (mover == OW_PROJ_MOVER_SWARM) {
                int32_t spd = (pr->speed_tgt > 0) ? pr->speed_tgt
                            : (ws != NULL ? ws->speed : 900);
                ow_proj_swarm_step(pr->pos, pr->vel, pr->steer_angles, pr->swarm_ang_vel,
                                   spd, have_tgt, tpos, dt_sec, combat_body_rand15, sim);
            } else {
                int32_t tgt_spd = (pr->speed_tgt > 0) ? pr->speed_tgt
                                : (ws != NULL ? ws->speed : 1200);
                if (pr->speed_cur <= 0) pr->speed_cur = tgt_spd;
                if (guided && pr->turn_rate <= 0) pr->turn_rate = 0x480;
                ow_proj_homing_step(pr->pos, pr->vel, pr->steer_angles,
                                    &pr->speed_cur, tgt_spd, pr->speed_accel,
                                    pr->turn_rate, have_tgt, tpos, dt_sec);
            }
        } else if (mover == OW_PROJ_MOVER_BALLISTIC) {
            ow_proj_ballistic_step(pr->pos, pr->vel, pr->ballistic_stopped, dt_sec);
        } else {
            /* Defender mortar shells drop but do not bounce. */
            ow_proj_linear_step(pr->pos, pr->vel,
                                pr->weapon_id == OW_WEAP_DEFENDER_MORTAR, dt_sec);
        }

        /* Rugby Outball tracking & goal volume scoring (0xC1E / 0xC20) */
        if (pr->weapon_id == OW_WEAP_OUTBALL) {
            memcpy(ctx->state.outball_pos, pr->pos, sizeof(pr->pos));
            if (combat_in_volume(sim, OW_VOL_RUGBY_GOAL_0, pr->pos) ||
                ((ctx->state.has_rugby_goals & 1) != 0 &&
                 combat_dist_2d(pr->pos, ctx->state.rugby_goal_pos[0]) <= OW_COMBAT_CTF_TOUCH_RADIUS)) {
                pr->active = 0;
                combat_score_rugby_goal(sim, 0, pr->owner_player_slot);
                continue;
            }
            if (combat_in_volume(sim, OW_VOL_RUGBY_GOAL_1, pr->pos) ||
                ((ctx->state.has_rugby_goals & 2) != 0 &&
                 combat_dist_2d(pr->pos, ctx->state.rugby_goal_pos[1]) <= OW_COMBAT_CTF_TOUCH_RADIUS)) {
                pr->active = 0;
                combat_score_rugby_goal(sim, 1, pr->owner_player_slot);
                continue;
            }
        }

        /* 0x4A8D28 Pass A: Swept Actor Segment Hit (0x477AA0) BEFORE ground/world ray */
        {
            uint32_t ps, ui;
            int32_t owner_side = -1;
            if (combat_valid_slot(pr->owner_player_slot)) {
                owner_side = 0;
            } else if (pr->owner_unit >= 0 && (uint32_t)pr->owner_unit < sim->unit_count) {
                owner_side = sim->units[pr->owner_unit].side;
            }

            /* Players */
            for (ps = 0u; ps < OW_SIM_MAX_PLAYERS; ps++) {
                ow_sim_remote_player *tp = &sim->players[ps];
                int32_t pcenter[3];
                if (!tp->active || !tp->alive || tp->hp <= 0) continue;
                /* 0x4A8D28 lines 20288-20318: ignore owner (except Outball after bounce/delay) */
                if ((int)ps == pr->owner_player_slot) {
                    if (!(pr->weapon_id == OW_WEAP_OUTBALL && (pr->bounces >= 2 || pr->ttl_ticks < 1800))) {
                        continue;
                    }
                }
                /* SP friendly-fire protection (0x4A8D28 lines 20293-20300) */
                if (!sim->mission.multiplayer && owner_side == 0 &&
                    pr->weapon_id != OW_WEAP_OUTBALL) {
                    continue;
                }
                pcenter[0] = tp->pos[0];
                pcenter[1] = tp->pos[1];
                pcenter[2] = tp->pos[2] + 48;
                int variant = tp->combat.gender != 0;
                int contact;
                if (pr->weapon_id == OW_WEAP_ASSASSIN_BOLT && sim->suit_radius[variant] &&
                    tp->combat.suit_class == sim->mission.suit && !tp->combat.glider_active) {
                    /* 0x477AA0 uses the attached suit bound about the visual
                     * origin. The pulse bolt has zero additional radius. */
                    contact = ow_proj_model_contact(tp->pos, tp->combat.body.obj_rot,
                                                    sim->suit_radius[variant], 0,
                                                    sim->escort_suit[variant], pr->prev_pos, pr->pos);
                } else {
                    contact = ow_proj_actor_segment_hit(pr->prev_pos, pr->pos, 12, pcenter, 64);
                }
                if (contact) {
                    ow_proj_world_hit wh;
                    if (ow_proj_world_ray_test(sim->has_dpc ? &sim->dpc : NULL,
                                               sim->ramps.loaded ? &sim->ramps : NULL,
                                               pr->prev_pos, pr->pos, &wh) &&
                        ow_proj_dist_approx(pr->prev_pos, wh.pos) <
                            ow_proj_dist_approx(pr->prev_pos, pcenter)) {
                        continue;
                    }
                    if (pr->weapon_id == OW_WEAP_ECM_GRENADE) {
                        /* Exact 0x4A8D28 lines 20339-20348 ECM actor bounce */
                        static const float k02 = 0.2f;
                        int32_t vz_i = combat_d_to_i32((double)pr->vel[2]);
                        int32_t avz  = (vz_i < 0) ? -vz_i : vz_i;
                        pr->vel[0] = (float)(((-pr->vel[0]) * 4.0f) * k02);
                        pr->vel[1] = (float)(((-pr->vel[1]) * 4.0f) * k02);
                        pr->vel[2] = (float)((avz * 4) / 5);
                        memcpy(pr->pos, pr->prev_pos, sizeof(pr->pos));
                        pr->bounces++;
                        break;
                    }
                    if (pr->weapon_id == OW_WEAP_OUTBALL) {
                        (void)ow_combat_apply_player_hit(sim, (int)ps, OW_DMG_MODE_OUTBALL, 0,
                                                         pr->owner_player_slot, 0.0f, 0.0f, 0.0f);
                        pr->active    = 0;
                        hit_something = 1;
                        break;
                    }
                    /* 0x4A8D28 lines 20353-20355: snap impact midpoint */
                    pr->pos[0] = (int32_t)(((int64_t)pr->pos[0] + (int64_t)tp->pos[0]) / 2);
                    pr->pos[1] = (int32_t)(((int64_t)pr->pos[1] + (int64_t)tp->pos[1]) / 2);
                    pr->pos[2] = (int32_t)(((int64_t)pr->pos[2] + (int64_t)tp->pos[2]) / 2);
                    if (pr->splash_radius > 0) {
                        combat_detonate_projectile(sim, pr);
                    } else {
                        (void)ow_combat_apply_player_hit(sim, (int)ps, pr->damage, pr->min_damage,
                                                         pr->owner_player_slot,
                                                         pr->vel[0], pr->vel[1], pr->vel[2]);
                        pr->active = 0;
                    }
                    hit_something = 1;
                    break;
                }
            }

            /* Units */
            if (!hit_something && pr->active) {
                for (ui = 0u; ui < sim->unit_count; ui++) {
                    const ow_sim_unit *u = &sim->units[ui];
                    /* 0x477AA0 needs an attached target. A distant squad's
                     * abstract coordinates are not a projectile collider. */
                    if (pr->owner_unit >= 0 && sim->has_dpc && !sim->mission.multiplayer &&
                        !u->lod_materialized)
                        continue;
                    if (!u->active || !u->alive || (int32_t)ui == pr->owner_unit) {
                        continue;
                    }
                    if (u->is_player && u->wingman_count <= 0) {
                        continue;
                    }
                    if (!sim->mission.multiplayer && owner_side >= 0 && u->side == owner_side) {
                        continue;
                    }
                    /* 0x477AA0 tests the attached actors before the world.
                     * Squads whose members are not tracked one by one keep
                     * the swept approximation at the squad's position. */
                    int32_t hit_pos[3];
                    int member = ow_ai_rifle_contact(sim, ui, pr->splash_radius, pr->prev_pos, pr->pos, hit_pos);
                    if (member >= 0 || (member == OW_AI_SQUAD_ONLY &&
                                        ow_proj_actor_segment_hit(pr->prev_pos, pr->pos, 12, u->pos, 96))) {
                        ow_proj_world_hit wh;
                        if (member < 0 && ow_proj_world_ray_test(sim->has_dpc ? &sim->dpc : NULL,
                                                   sim->ramps.loaded ? &sim->ramps : NULL,
                                                   pr->prev_pos, pr->pos, &wh) &&
                            ow_proj_dist_approx(pr->prev_pos, wh.pos) <
                                ow_proj_dist_approx(pr->prev_pos, u->pos)) {
                            continue;
                        }
                        if (pr->weapon_id == OW_WEAP_ECM_GRENADE) {
                            static const float k02 = 0.2f;
                            pr->vel[0] = (float)(((-pr->vel[0]) * 4.0f) * k02);
                            pr->vel[1] = (float)(((-pr->vel[1]) * 4.0f) * k02);
                            memcpy(pr->pos, pr->prev_pos, sizeof(pr->pos));
                            pr->bounces++;
                            break;
                        }
                        const int32_t *center = member >= 0 ? hit_pos : u->pos;
                        for (int k = 0; k < 3; ++k)
                            pr->pos[k] = (int32_t)(((int64_t)pr->pos[k] + center[k]) / 2);
                        if (pr->splash_radius > 0) {
                            combat_detonate_projectile(sim, pr);
                        } else {
                            if (pr->damage > 0) {
                                int64_t eff64 = (int64_t)pr->damage - (int64_t)u->armor;
                                if (eff64 < (int64_t)pr->min_damage) eff64 = (int64_t)pr->min_damage;
                                if (eff64 > 2147483647) eff64 = 2147483647;
                                if (member >= 0)
                                    ow_ai_rifle_damage(sim, ui, member, (int32_t)eff64, pr->damage);
                                else if (eff64 > 0)
                                    ow_sim_damage_unit(sim, ui, (int)eff64);
                            }
                            combat_push_fx(sim, OW_FX_EVT_SPARK_HIT, pr->pos, pr->pos,
                                           40.0f, 180u, pr->weapon_id, 255u, 220u, 100u, 255u);
                            pr->active = 0;
                        }
                        hit_something = 1;
                        break;
                    }
                }
            }
        }

        if (hit_something || !pr->active) continue;

        /* 0x4A8D28 Pass B: Ground Pass (mission.c:20406-20473) */
        {
            int32_t gz = 0;
            int ground_hit = 0;
            if (combat_projectile_ground(sim, pr->pos, &gz)) {
                int32_t eff_gz = (pr->weapon_id == OW_WEAP_OUTBALL) ? (gz + 0x18) : gz;
                if (eff_gz >= pr->pos[2]) {
                    ground_hit = 1;
                    gz         = eff_gz;
                }
            } else {
                int32_t b_bottom = combat_clamp_i64_i32((int64_t)sim->mission.bounds[5].value * 32);
                if (sim->mission.bounds[4].value > sim->mission.bounds[5].value &&
                    pr->pos[2] <= b_bottom) {
                    ground_hit = 1;
                    gz         = b_bottom;
                }
            }

            if (ground_hit) {
                if (ws != NULL && (ws->flags & OW_WFLAG_BOUNCE) != 0u) {
                    int stopped = 0;
                    int det = ow_proj_ground_bounce(pr->pos, pr->vel, gz,
                                                    pr->weapon_id == OW_WEAP_OUTBALL,
                                                    pr->weapon_id == OW_WEAP_ECM_GRENADE,
                                                    &stopped);
                    pr->pos_frac[2]       = 0.0f;
                    pr->ballistic_stopped = stopped;
                    pr->bounces++;
                    combat_push_sfx(sim, OW_SFX_EVT_WEAPON, 0x62, pr->weapon_id, 1, pr->pos, 75,
                                    pr->owner_player_slot);
                    if (det) {
                        combat_detonate_projectile(sim, pr);
                        hit_something = 1;
                    }
                } else {
                    combat_rifle_impact(sim, pr);
                    pr->pos[2] = gz;
                    combat_detonate_projectile(sim, pr);
                    hit_something = 1;
                }
            }
        }

        if (hit_something || !pr->active) continue;

        /* 0x4A8D28 Pass C: World Ray Pass (0x4A8C4C, mission.c:20475-20561) */
        if (!pr->ballistic_stopped) {
            ow_proj_world_hit wh;
            if (ow_proj_world_ray_test(sim->has_dpc ? &sim->dpc : NULL,
                                       sim->ramps.loaded ? &sim->ramps : NULL,
                                       pr->prev_pos, pr->pos, &wh)) {
                if (pr->weapon_id == OW_WEAP_OUTBALL) {
                    if (wh.oid == 0xC1E) {
                        pr->active = 0;
                        combat_score_rugby_goal(sim, 0, pr->owner_player_slot);
                        continue;
                    } else if (wh.oid == 0xC20) {
                        pr->active = 0;
                        combat_score_rugby_goal(sim, 1, pr->owner_player_slot);
                        continue;
                    }
                }
                if (ws != NULL && (ws->flags & OW_WFLAG_BOUNCE) != 0u) {
                    static const float k02 = 0.2f;
                    pr->vel[0] = (float)(((-pr->vel[0]) * 4.0f) * k02);
                    pr->vel[1] = (float)(((-pr->vel[1]) * 4.0f) * k02);
                    memcpy(pr->pos, pr->prev_pos, sizeof(pr->pos));
                    pr->bounces++;
                } else {
                    pr->pos[0] = wh.pos[0];
                    pr->pos[1] = wh.pos[1];
                    pr->pos[2] = wh.pos[2];
                    /* proj_collide_step (0x4A97FB, 0x4A9832): the 0xFA5 list,
                     * then the structure records, by the ray's id and sub id */
                    ow_struct_projectile_hit(sim, wh.oid, wh.sid, pr->damage, pr->pos);
                    if (wh.oid == 1 || (wh.oid >= 0xFA0 && wh.oid < 0x1194))
                        combat_rifle_impact(sim, pr);
                    combat_detonate_projectile(sim, pr);
                    hit_something = 1;
                }
            }
        }

        if (hit_something || !pr->active) continue;

        /* TTL expiry (0x4A9888 lines 20965-20993) */
        pr->ttl_ticks -= (sim->clock.dt_ticks > 0) ? sim->clock.dt_ticks : 2;
        pr->ttl_ms    -= (int32_t)dt_ms;
        if (pr->ttl_ms <= 0 || pr->ttl_ticks <= 0) {
            combat_detonate_projectile(sim, pr);
        }
    }
}

static void combat_step_mines(ow_sim *sim, ow_combat_ctx *ctx, int32_t dt_ticks)
{
    uint32_t i;
    for (i = 0u; i < OW_COMBAT_MAX_MINES; i++) {
        ow_mine_entity *m = &ctx->state.mines[i];
        int detonate = 0;

        if (!m->active) continue;
        m->ttl_ticks -= dt_ticks;

        /* Arming threshold (0xD98 for Prox Mine 7 & Mine B 8, mission.c:20335) */
        if (!m->armed && m->arm_ticks > 0 && m->ttl_ticks < m->arm_ticks) {
            m->armed = 1;
        }

        if (m->ttl_ticks <= 0) {
            detonate = 1;
        } else if (m->armed && m->prox_radius > 0) {
            uint32_t p, u;
            for (p = 0u; p < OW_SIM_MAX_PLAYERS; p++) {
                const ow_sim_remote_player *rp = &sim->players[p];
                if (!rp->active || !rp->alive || rp->hp <= 0) continue;
                if ((int)p == m->owner_slot) continue;
                if ((sim->mp_mode == OW_MP_MODE_TEAM_WAR || sim->mp_mode == OW_MP_MODE_CTF ||
                     sim->mp_mode == OW_MP_MODE_RUGBY) && rp->combat.team == m->team) {
                    continue;
                }
                if (combat_dist_3d_f((float)m->pos[0], (float)m->pos[1], (float)m->pos[2],
                                     (float)rp->pos[0], (float)rp->pos[1], (float)rp->pos[2])
                    <= (float)m->prox_radius) {
                    detonate = 1;
                    break;
                }
            }
            if (!detonate) {
                for (u = 0u; u < sim->unit_count; u++) {
                    const ow_sim_unit *un = &sim->units[u];
                    if (!un->active || !un->alive || un->is_player) continue;
                    if (combat_dist_3d_f((float)m->pos[0], (float)m->pos[1], (float)m->pos[2],
                                         (float)un->pos[0], (float)un->pos[1], (float)un->pos[2])
                        <= (float)m->prox_radius) {
                        detonate = 1;
                        break;
                    }
                }
            }
        }

        if (detonate) {
            const ow_weapon_spec *ws = ow_weapon_get(m->weapon_id);
            int32_t mpos[3];
            int32_t owner = m->owner_slot;
            mpos[0] = m->pos[0];
            mpos[1] = m->pos[1];
            mpos[2] = m->pos[2];
            m->active = 0;
            if (ws != NULL) {
                ow_combat_explode(sim, (float)mpos[0], (float)mpos[1], (float)mpos[2],
                                  (float)ws->splash_radius, ws->raw_damage, ws->min_damage,
                                  (float)ws->impulse, owner);
            }
        }
    }
    combat_recount_pools(ctx);
}

static void combat_step_napalm(ow_sim *sim, ow_combat_ctx *ctx, int32_t dt_ticks)
{
    uint32_t i;
    for (i = 0u; i < OW_COMBAT_MAX_NAPALM; i++) {
        ow_napalm_pool *np = &ctx->state.napalm[i];
        if (!np->active) continue;
        np->ttl_ticks -= dt_ticks;
        if (np->ttl_ticks <= 0) {
            np->active = 0;
            continue;
        }
        np->tick_accum += dt_ticks;
        while (np->tick_accum >= OW_COMBAT_NAPALM_DOT_TICKS) {
            uint32_t p, u;
            np->tick_accum -= OW_COMBAT_NAPALM_DOT_TICKS;
            for (p = 0u; p < OW_SIM_MAX_PLAYERS; p++) {
                const ow_sim_remote_player *rp = &sim->players[p];
                if (!rp->active || !rp->alive || rp->hp <= 0) continue;
                if (combat_dist_3d_f((float)np->pos[0], (float)np->pos[1], (float)np->pos[2],
                                     (float)rp->pos[0], (float)rp->pos[1], (float)rp->pos[2])
                    <= (float)np->radius) {
                    (void)ow_combat_apply_player_hit(sim, (int)p, 1, 1, np->owner_slot,
                                                     0.0f, 0.0f, 0.0f);
                }
            }
            for (u = 0u; u < sim->unit_count; u++) {
                const ow_sim_unit *un = &sim->units[u];
                if (!un->active || !un->alive || un->is_player || (int32_t)u == sim->player.unit_index) {
                    continue;
                }
                if (combat_dist_3d_f((float)np->pos[0], (float)np->pos[1], (float)np->pos[2],
                                     (float)un->pos[0], (float)un->pos[1], (float)un->pos[2])
                    <= (float)np->radius) {
                    ow_sim_damage_unit(sim, u, 1);
                }
            }
        }
    }
    combat_recount_pools(ctx);
}

/* ---------------------------------------------------------------------------
 * Top-Level Stage 2 Combat Step & Read-Only State Accessor
 * --------------------------------------------------------------------------- */

/* 0x433F70 Phase A (pre-player): pickups (0x46E01C), projectiles (0x4A9888), mines, napalm */
int ow_combat_step_world_pre(ow_sim *sim, uint32_t dt_ms)
{
    ow_combat_ctx *ctx;
    int32_t dt_ticks;
    float dt_s;
    uint32_t i;

    if (sim == NULL || !sim->loaded) return 0;
    ctx = combat_ctx_get(sim);
    if (ctx == NULL) return 0;

    dt_ms    = combat_clamp_dt_ms(dt_ms);
    dt_ticks = (sim->clock.dt_ticks > 0) ? sim->clock.dt_ticks : combat_ms_to_ticks(dt_ms);
    dt_s     = (float)((dt_ms > 1000u) ? 1000u : dt_ms) * 0.001f;

    ctx->in_step = 1;

    /* 1. Step pickup respawn timers (0x46E01C) */
    for (i = 0u; i < sim->pickup_count; i++) {
        ow_sim_pickup *pk = &sim->pickups[i];
        if (!pk->active && (sim->mission.game_options & 0x04u) != 0u && pk->respawn_ms > 0) {
            if (pk->item_id == OW_ITEM_CYBALL || pk->item_id == OW_ITEM_FLAG_BLUE ||
                pk->item_id == OW_ITEM_FLAG_RED) {
                continue;
            }
            pk->respawn_ms -= (int32_t)dt_ms;
            if (pk->respawn_ms <= 0) {
                pk->active     = 1;
                pk->respawn_ms = 0;
            }
        }
    }

    /* 2. Step projectiles (0x4A9888), mines & napalm burn pools (0x427D84) */
    combat_step_projectiles(sim, ctx, dt_ms, dt_s);
    combat_step_mines(sim, ctx, dt_ticks);
    combat_step_napalm(sim, ctx, dt_ticks);

    ctx->in_step = 0;
    return 1;
}

/* 0x433F70 Phase B+C: glider toggle (0x30), player sim (0x47117C -> 0x428980 + 0x46E974), MP rules */
int ow_combat_step_players(ow_sim *sim, uint32_t dt_ms)
{
    ow_combat_ctx *ctx;
    int32_t dt_ticks;
    float dt_s;
    uint32_t i;

    if (sim == NULL || !sim->loaded) return 0;
    ctx = combat_ctx_get(sim);
    if (ctx == NULL) return 0;

    dt_ms    = combat_clamp_dt_ms(dt_ms);
    dt_ticks = (sim->clock.dt_ticks > 0) ? sim->clock.dt_ticks : combat_ms_to_ticks(dt_ms);
    dt_s     = (float)((dt_ms > 1000u) ? 1000u : dt_ms) * 0.001f;

    ctx->in_step = 1;

    /* Preserve legacy sim->player.cloak_ms if set directly by caller/AI tests */
    if (combat_valid_slot(sim->local_player_slot) &&
        sim->player.cloak_ms > 0 &&
        sim->players[sim->local_player_slot].combat.cloak_ticks <= 0) {
        int64_t ct = ((int64_t)sim->player.cloak_ms * (int64_t)OW_COMBAT_TICKS_PER_SEC + 999) / 1000;
        if (ct > 2147483647) ct = 2147483647;
        sim->players[sim->local_player_slot].combat.cloak_ticks = (int32_t)ct;
        sim->player.combat.cloak_ticks                          = (int32_t)ct;
    }

    /* Step all active players (0x428980 body tick, jets, glider, fall damage, weapons, pickups) */
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        if (sim->players[i].active) {
            combat_step_player(sim, ctx, (int)i, dt_ms, dt_ticks, dt_s);
        }
    }

    /* Step MP rulesets & respawns */
    ow_combat_mp_rules_step(sim, dt_ms);

    /* Sync local player back to legacy mirror fields */
    combat_sync_local_legacy_fields(sim);

    ctx->in_step = 0;
    return 1;
}

int ow_combat_step_exact(ow_sim *sim, uint32_t dt_ms)
{
    if (!ow_combat_step_world_pre(sim, dt_ms)) return 0;
    return ow_combat_step_players(sim, dt_ms);
}

int ow_combat_step(ow_sim *sim, uint32_t dt_ms)
{
    return ow_combat_step_exact(sim, dt_ms);
}

const ow_combat_state *ow_combat_get_state(const ow_sim *sim)
{
    if (sim == NULL || sim->combat_ctx == NULL) return NULL;
    return &((const ow_combat_ctx *)sim->combat_ctx)->state;
}

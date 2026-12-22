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
#include "standalone/ow_hydran.h"
#include "standalone/ow_proj_core.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef OW_PI_F
#define OW_PI_F 3.14159265358979323846f
#endif

#define OW_COMBAT_CTF_TOUCH_RADIUS    320
#define OW_COMBAT_CTF_RETURN_MS       15000
#define OW_COMBAT_NAPALM_DOT_TICKS    10

typedef struct ow_combat_ctx {
    ow_combat_state state; /* Must stay first for clean ow_combat_get_state() */
    uint32_t        prev_actions[OW_SIM_MAX_PLAYERS];
    int32_t         crouch_toggled[OW_SIM_MAX_PLAYERS];
    int32_t         jet_tick_counter[OW_SIM_MAX_PLAYERS];
    int32_t         weapon_regen_ticks[OW_SIM_MAX_PLAYERS][OW_SIM_MAX_WEAPON_SLOTS];
    int32_t         prev_pos[OW_SIM_MAX_PLAYERS][3];
    float           prev_yaw_deg[OW_SIM_MAX_PLAYERS];
    float           prev_pitch_deg[OW_SIM_MAX_PLAYERS];
    int32_t         team_wipe_awarded[2];
    int32_t         in_step;
} ow_combat_ctx;

/* ---------------------------------------------------------------------------
 * Internal Math & Utility Helpers
 * --------------------------------------------------------------------------- */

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
    if (!isfinite(rp->yaw_deg)) rp->yaw_deg = rp->combat.sync_yaw_deg;
    if (!isfinite(rp->pitch_deg)) rp->pitch_deg = rp->combat.sync_pitch_deg;
    /* Propagate direct caller/test mutations without corrupting exact integer body state */
    if (fabsf(rp->yaw_deg - rp->combat.sync_yaw_deg) > 1e-4f) {
        int16_t y = ow_body_angle_wrap_16(combat_lround_i32((double)rp->yaw_deg * (4096.0 / 360.0)));
        b->angles[2] = b->move_angles[2] = b->prev_angles[2] = b->view[2] = y;
        b->ang_vel[2] = 0;
        ow_col_angles_to_matrix(b->prev_angles, b->obj_rot);
    }
    if (fabsf(rp->pitch_deg - rp->combat.sync_pitch_deg) > 1e-4f) {
        int16_t p = ow_body_angle_wrap_16(-combat_lround_i32((double)rp->pitch_deg * (4096.0 / 360.0)));
        b->angles[0] = b->move_angles[0] = b->prev_angles[0] = b->view[0] = p;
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
    uint32_t i, nc = 0u;
    if (ctx == NULL) return;
    for (i = 0u; i < OW_COMBAT_MAX_NAPALM; i++) {
        if (ctx->state.napalm[i].active) nc++;
    }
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
    rp->combat.fired                = 0;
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
                             int attacker_slot, int fall)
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

    /* A heavy hit throws the player up, and nothing pushes him sideways
     * (mission.c:8124-8136: effective >= 25 -> vz = 0x230) */
    if (effective >= OW_COMBAT_HEAVY_HIT_THRESH) {
        rp->combat.body.vel[2]    = OW_COMBAT_HEAVY_HIT_VZ;
        rp->combat.body.airborne  = 1u;
        rp->combat.body.view_jolt = -0x32;
        rp->vel[2]               = (float)OW_COMBAT_HEAVY_HIT_VZ;
        rp->grounded             = 0;
        rp->combat.sync_vel[2]   = rp->vel[2];
        rp->combat.sync_grounded = 0;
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
    /* The original leans the body away from the hit (+0x278), which only shows. */
    (void)dir_x;
    (void)dir_y;
    (void)dir_z;
    return combat_player_hit(sim, player_slot, raw_dmg, min_dmg, attacker_slot, 0);
}

static void combat_landing_hit(void *user, int slot, int raw, int minimum)
{
    (void)combat_player_hit((ow_sim *)user, slot, raw, minimum, -1, 1);
}

/* ---------------------------------------------------------------------------
 * Shots: the pool at 0xF85454, from the launch to the blast
 * --------------------------------------------------------------------------- */

static int shot_is_mine(int32_t weapon)
{
    return ow_proj_mover_of(ow_proj_kind_of(weapon)) == OW_PROJ_MOVER_MINE;
}

/* A free record for a shot of that kind, or NULL. The original looks for a
 * free place in every pool that the shot needs before it does anything.
 * place gets the first free one among the movers. */
static ow_sim_projectile *shot_record(ow_sim *sim, const ow_proj_kind *kind, int32_t *place)
{
    static const int32_t looks[] = {OW_PROJ_BULLET_LOOKS, OW_PROJ_SOLID_LOOKS, OW_PROJ_BEAM_LOOKS};
    static const int32_t movers[] = {0, OW_PROJ_LINEAR_MOVERS, OW_PROJ_MISSILES,
                                     OW_PROJ_MINE_MOVERS, OW_PROJ_SEEKERS};
    const int32_t mover = ow_proj_mover_of(kind);
    uint8_t taken[OW_PROJ_MINE_MOVERS] = {0};
    ow_sim_projectile *found = NULL;
    int32_t alike = 0, bolts = 0;
    uint32_t i;

    for (i = 0u; i < OW_SIM_MAX_PROJECTILES; i++) {
        ow_sim_projectile *pr = &sim->projectiles[i];
        const ow_proj_kind *other = ow_proj_kind_of(pr->weapon_id);
        if (!pr->active) {
            if (found == NULL) found = pr;
            continue;
        }
        if (other == NULL) continue;
        alike += other->look == kind->look;
        bolts += other->bolt != 0u;
        if (pr->move.mover == mover && pr->move.place >= 0 && pr->move.place < OW_PROJ_MINE_MOVERS)
            taken[pr->move.place] = 1u;
    }
    for (*place = 0; *place < movers[mover] && taken[*place]; ++*place) {}
    if (alike >= looks[kind->look] || *place >= movers[mover] ||
        (kind->bolt != 0u && bolts >= OW_PROJ_BOLTS))
        return NULL;
    return found;
}

int ow_combat_launch(ow_sim *sim, const ow_combat_shot *shot)
{
    const ow_weapon_spec *gun;
    const ow_proj_kind *kind;
    int32_t weapon, place;
    int first = -1, n;

    if (sim == NULL || shot == NULL) return -1;
    gun = ow_weapon_get(shot->weapon);
    if (gun == NULL) return -1;
    weapon = (shot->weapon == 36) ? 24 : shot->weapon; /* 0x4756CD: it only looks like that one */
    kind = ow_proj_kind_of(weapon);
    if (kind->form == OW_PROJ_FORM_NONE) return -1;
    n = (kind->form == OW_PROJ_FORM_PELLETS || kind->form == OW_PROJ_FORM_SEEKERS) ? 4 : 1;
    for (; n > 0; n--) {
        ow_sim_projectile *pr = shot_record(sim, kind, &place);
        if (pr == NULL) break;
        memset(pr, 0, sizeof *pr);
        pr->active            = 1;
        pr->weapon_id         = weapon;
        memcpy(pr->pos, shot->from, sizeof pr->pos);
        memcpy(pr->prev_pos, shot->from, sizeof pr->prev_pos);
        ow_proj_start(&pr->move, weapon, gun->speed, shot->ang, shot->carry, combat_body_rand15, sim);
        pr->move.place        = place;
        pr->ttl               = gun->ttl_ticks;
        pr->owner_unit        = shot->owner_unit;
        pr->owner_member      = shot->owner_member;
        pr->owner_player_slot = shot->owner_player_slot;
        if (!combat_valid_slot(shot->owner_player_slot) && shot->owner_unit >= 0 &&
            (uint32_t)shot->owner_unit < sim->unit_count)
            pr->owner_type    = sim->units[shot->owner_unit].type_id;
        pr->damage            = gun->raw_damage;
        pr->min_damage        = gun->min_damage;
        pr->reach             = gun->reach;
        pr->blast             = gun->blast;
        pr->aim               = shot->aim;
        pr->guided            = kind->form == OW_PROJ_FORM_MISSILE && shot->aim.kind != OW_AIM_NOTHING;
        if (first < 0) first = (int)(pr - sim->projectiles);
    }
    return first;
}

/* What a missile or a seeker flies at: wherever that is now, or was last. */
static const int32_t *shot_target(const ow_sim *sim, ow_sim_projectile *pr)
{
    ow_aim *aim = &pr->aim;
    const int32_t *at = NULL;

    switch (aim->kind) {
    case OW_AIM_PLAYER:
        if (combat_valid_slot(aim->index)) at = sim->players[aim->index].pos;
        break;
    case OW_AIM_SQUAD:
        if (aim->index >= 0 && (uint32_t)aim->index < sim->unit_count) at = sim->units[aim->index].pos;
        break;
    case OW_AIM_ACTOR:
        (void)ow_ai_actor_pos(sim, aim->index, aim->pos);
        break;
    case OW_AIM_SHOT:
        at = sim->projectiles[aim->index].pos;
        break;
    case OW_AIM_PLACE:
        break;
    default:
        return NULL;
    }
    if (at != NULL) memcpy(aim->pos, at, sizeof aim->pos);
    return aim->pos;
}

/* The missiles, the mines and the seekers move before the rest, each kind in
 * the order of its own pool (0x451A80, 0x451624, 0x48FF48). */
static void shots_fly(ow_sim *sim, int32_t mover, float seconds)
{
    int32_t at[OW_PROJ_MINE_MOVERS];
    int32_t i;

    for (i = 0; i < OW_PROJ_MINE_MOVERS; i++) at[i] = -1;
    for (i = 0; i < OW_PROJ_POOL; i++) {
        const ow_sim_projectile *pr = &sim->projectiles[i];
        if (pr->active && pr->move.mover == mover && pr->move.place >= 0 &&
            pr->move.place < OW_PROJ_MINE_MOVERS)
            at[pr->move.place] = i;
    }
    for (i = 0; i < OW_PROJ_MINE_MOVERS; i++) {
        ow_sim_projectile *pr;
        if (at[i] < 0) continue;
        pr = &sim->projectiles[at[i]];
        ow_proj_fly(&pr->move, pr->pos,
                    (mover == OW_PROJ_MOVER_SEEKER || pr->guided) ? shot_target(sim, pr) : NULL,
                    seconds, combat_body_rand15, sim);
    }
}

/* A decoy grenade in the air draws away the guided missiles and the seekers
 * within its reach. They follow it for good, and go on to where it ended. */
static void shot_decoys(ow_sim *sim, int32_t decoy)
{
    int32_t i;
    for (i = 0; i < OW_PROJ_POOL; i++) {
        ow_sim_projectile *pr = &sim->projectiles[i];
        if (!pr->active || (pr->move.mover != OW_PROJ_MOVER_SEEKER && !pr->guided) ||
            ow_proj_dist_approx(sim->projectiles[decoy].pos, pr->pos) > OW_PROJ_ECM_REACH)
            continue;
        pr->aim.kind = OW_AIM_SHOT;
        pr->aim.index = decoy;
    }
}

/* ---- whom it touches ------------------------------------------------------ */

typedef struct shot_touch {
    int32_t player; /* a player's slot, or -1 */
    int32_t squad;  /* or a squad's number in the mission */
    int32_t member; /* its member, or OW_AI_SQUAD_ONLY */
    int32_t pos[3]; /* and where that is */
} shot_touch;

/* A player's side is his team, and 0 when he plays alone (0x472C21). */
static ow_proj_party party_player(const ow_sim *sim, int32_t slot)
{
    ow_proj_party p = {slot, 0, sim->mission.multiplayer ? sim->players[slot].combat.team : 0, 1};
    return p;
}

/* A squad stands for each of its members. Those who shoot are set apart where
 * that matters (shot_touches). */
static ow_proj_party party_squad(const ow_sim *sim, int32_t unit)
{
    ow_proj_party p = {(int32_t)OW_SIM_MAX_PLAYERS + unit, sim->units[unit].type_id, sim->units[unit].side, 0};
    return p;
}

static ow_proj_party party_shooter(const ow_sim *sim, const ow_sim_projectile *pr)
{
    const ow_proj_party nobody = {-1, 0, -1, 0};
    if (combat_valid_slot(pr->owner_player_slot)) return party_player(sim, pr->owner_player_slot);
    if (pr->owner_unit >= 0 && (uint32_t)pr->owner_unit < sim->unit_count) return party_squad(sim, pr->owner_unit);
    return nobody;
}

static int shot_notices(const ow_sim *sim, const ow_sim_projectile *pr, const ow_proj_party *from,
                        const ow_proj_party *who)
{
    return ow_proj_notices(pr->weapon_id, pr->ttl, from, who, sim->mission.multiplayer,
                           sim->mp_mode == OW_MP_MODE_TEAM_WAR || sim->mp_mode == OW_MP_MODE_CTF);
}

/* Whether it touches somebody of squad i that it does not pass through */
static int shot_touches_squad(const ow_sim *sim, const ow_sim_projectile *pr, const ow_proj_party *from,
                              uint32_t i, shot_touch *t)
{
    const ow_sim_unit *u = &sim->units[i];
    const int own = !combat_valid_slot(pr->owner_player_slot) && pr->owner_unit == (int32_t)i;
    ow_proj_party who = party_squad(sim, (int32_t)i);

    if (!u->active || (u->is_player && u->wingman_count <= 0)) return 0;
    /* only what is attached to the level can be hit: a distant squad is
     * no more than its place on the map */
    if (sim->has_dpc && !sim->mission.multiplayer && !u->lod_materialized) return 0;
    if (!own && !shot_notices(sim, pr, from, &who)) return 0;
    t->member = ow_ai_shot_contact(sim, i, own ? pr->owner_member : -1, pr->reach, pr->prev_pos, pr->pos, t->pos);
    if (t->member >= 0) {
        /* 0x4A8E92 spares the shooter, and nobody else of a marine's squad */
        who.place = -2;
    } else {
        /* A squad without members of its own stands for them where it is. */
        if (t->member != OW_AI_SQUAD_ONLY || !u->alive ||
            !ow_proj_actor_segment_hit(pr->prev_pos, pr->pos, 12 + pr->reach, u->pos, 96))
            return 0;
        memcpy(t->pos, u->pos, sizeof t->pos);
    }
    if (own && !shot_notices(sim, pr, from, &who)) return 0;
    t->squad = (int32_t)i;
    return 1;
}

static int shot_touches_player(const ow_sim *sim, const ow_sim_projectile *pr, const ow_proj_party *from,
                               uint32_t i, shot_touch *t)
{
    const ow_sim_remote_player *rp = &sim->players[i];
    const int female = rp->combat.gender != 0;
    /* the mission suit's model, where the game's files are there for it */
    const int known = sim->suit_radius[female] > 0 && !rp->combat.glider_active &&
                      rp->combat.suit_class == sim->mission.suit;
    ow_proj_party who;
    if (!rp->active || !rp->alive || rp->hp <= 0) return 0;
    who = party_player(sim, (int32_t)i);
    if (!shot_notices(sim, pr, from, &who)) return 0;
    /* without it, half his size, inside which the original asks no model */
    if (!(known ? ow_proj_model_contact(rp->pos, rp->combat.body.obj_rot, sim->suit_radius[female], pr->reach,
                                        sim->suit_model[female], ow_ai_suit_joint(sim, sim->suit_model[female]),
                                        pr->prev_pos, pr->pos)
                : ow_proj_actor_segment_hit(pr->prev_pos, pr->pos, pr->reach, rp->pos,
                                            OW_PROJ_PLAYER_RADIUS / 2)))
        return 0;
    t->player = (int32_t)i;
    memcpy(t->pos, rp->pos, sizeof t->pos);
    return 1;
}

/* The first one it touches in the list of actors (0x64B1DC): the squads'
 * members in the order of their creation, then the players (0x4357A5). */
static int shot_touches(const ow_sim *sim, const ow_sim_projectile *pr, shot_touch *t)
{
    const ow_proj_party from = party_shooter(sim, pr);
    uint32_t i;

    t->player = t->squad = -1;
    for (i = 0u; i < sim->unit_count; i++)
        if (shot_touches_squad(sim, pr, &from, i, t)) return 1;
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++)
        if (shot_touches_player(sim, pr, &from, i, t)) return 1;
    return 0;
}

/* What armour leaves of a shot's damage. The modes below 0 do nothing to a
 * squad. */
static int32_t shot_past_armor(const ow_sim_projectile *pr, const ow_sim_unit *u)
{
    int32_t left;
    if (pr->damage <= 0) return 0;
    left = pr->damage - u->armor;
    return (left < pr->min_damage) ? pr->min_damage : left;
}

/* What it does to a squad's member, of whose armour left remains */
static ow_ai_hit shot_hit(const ow_sim *sim, const ow_sim_projectile *pr, int32_t left, int touched)
{
    ow_ai_hit hit;
    hit.damage    = left;
    hit.raw       = pr->damage;
    hit.touched   = touched;
    hit.weapon    = pr->weapon_id;
    hit.by_player = combat_valid_slot(pr->owner_player_slot);
    hit.side      = party_shooter(sim, pr).side;
    return hit;
}

/* A shot without a blast hurts whom it touched. */
static void shot_hurts(ow_sim *sim, const ow_sim_projectile *pr, const shot_touch *t)
{
    int32_t left;
    if (t->player >= 0) {
        (void)ow_combat_apply_player_hit(sim, t->player, pr->damage, pr->min_damage, pr->owner_player_slot,
                                         pr->move.vel[0], pr->move.vel[1], pr->move.vel[2]);
        return;
    }
    left = shot_past_armor(pr, &sim->units[t->squad]);
    if (left <= 0) return;
    if (t->member >= 0) {
        const ow_ai_hit hit = shot_hit(sim, pr, left, 1);
        ow_ai_hurt(sim, (uint32_t)t->squad, t->member, &hit);
    } else {
        ow_sim_damage_unit(sim, (uint32_t)t->squad, left);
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

/* proj_collide_step (0x4A8D28): whom it touches, then the ground, then the
 * level. Returns 1 when it goes off, where its last step took it: that can be
 * under the ground or behind the wall it hit. */
static int shot_meets(ow_sim *sim, ow_sim_projectile *pr)
{
    const ow_ramps_world *ramps = sim->ramps.loaded ? &sim->ramps : NULL;
    ow_proj_world_hit hit;
    ow_hy_ground under;
    shot_touch t;
    int32_t gz = 0;
    int k, off;

    if (shot_touches(sim, pr, &t)) {
        if (pr->weapon_id == OW_WEAP_ECM_GRENADE) {
            ow_proj_bounce_off(&pr->move, pr->pos, pr->prev_pos);
            return 0;
        }
        for (k = 0; k < 3; k++)
            pr->pos[k] = (int32_t)(((int64_t)pr->pos[k] + (int64_t)t.pos[k]) / 2);
        if (pr->blast <= 0) shot_hurts(sim, pr, &t);
        return 1;
    }

    if (sim->has_dpc && sim->dpc.raw_data != NULL
            ? ow_proj_ground_below(&sim->dpc, ramps, pr->pos, &gz)
            : combat_query_ground_z(sim, pr->pos[0], pr->pos[1], pr->pos[2], &gz)) {
        if (pr->weapon_id == OW_WEAP_OUTBALL) gz += 0x18;
        if (gz >= pr->pos[2]) {
            const int landed = shot_is_mine(pr->weapon_id) && !pr->move.rests;
            combat_rifle_impact(sim, pr);
            off = ow_proj_land(&pr->move, pr->weapon_id, pr->pos, gz);
            if (landed) {
                combat_push_sfx(sim, OW_SFX_EVT_WEAPON, 0x3E, pr->weapon_id, 1, pr->pos, 80,
                                pr->owner_player_slot);
            } else if (!off && !pr->move.rests) {
                /* it bounced; the harder, the louder */
                double speed = fabs((double)pr->move.vel[0]) + fabs((double)pr->move.vel[1]) +
                               fabs((double)pr->move.vel[2]);
                if (speed > 650.0)
                    combat_push_sfx(sim, OW_SFX_EVT_WEAPON, 0x62, pr->weapon_id, 1, pr->pos,
                                    (speed > 99.0 * 12.0) ? 99 : (int32_t)(speed / 12.0),
                                    pr->owner_player_slot);
            }
            return off;
        }
    }

    if (pr->move.rests ||
        !ow_proj_world_ray_test(sim->has_dpc ? &sim->dpc : NULL, ramps, pr->prev_pos, pr->pos, &hit))
        return 0;
    if (pr->weapon_id == OW_WEAP_OUTBALL && (hit.oid == 0xC1E || hit.oid == 0xC20)) {
        pr->active = 0;
        combat_score_rugby_goal(sim, hit.oid == 0xC1E ? 0 : 1, pr->owner_player_slot);
        return 0;
    }
    under.z = OW_COL_NO_GROUND_Z;
    if (shot_is_mine(pr->weapon_id)) {
        ow_hy_ground_ctx level;
        memset(&level, 0, sizeof level);
        level.scene = &sim->dpc;
        level.ramps = &sim->ramps;
        ow_hy_ground_test(&level, pr->prev_pos, 0, 20, &under);
    }
    off = ow_proj_hit_wall(&pr->move, pr->weapon_id, pr->pos, pr->prev_pos, under.z);
    if (off) {
        /* 0x4A97FB, 0x4A9832: the 0xFA5 list, then the structure records, by
         * the ray's id and sub id */
        ow_struct_projectile_hit(sim, hit.oid, hit.sid, pr->damage, pr->pos);
        if (hit.oid == 1 || (hit.oid >= 0xFA0 && hit.oid < 0x1194))
            combat_rifle_impact(sim, pr);
    }
    return off;
}

/* ---- how it ends ---------------------------------------------------------- */

/* 0x4AD57C: the eight that the cluster weapons (11 and 29) burst into. They
 * go up with the draws' speeds and fall. */
static void shot_bomblets(ow_sim *sim, const ow_sim_projectile *from)
{
    const ow_proj_kind *kind = ow_proj_kind_of(OW_PROJ_BOMBLET);
    int n, k;
    for (n = 0; n < OW_PROJ_BOMBLETS; n++) {
        int32_t place;
        ow_sim_projectile *pr = shot_record(sim, kind, &place);
        if (pr == NULL) return;
        memset(pr, 0, sizeof *pr);
        pr->active            = 1;
        pr->weapon_id         = OW_PROJ_BOMBLET;
        pr->owner_unit        = from->owner_unit;
        pr->owner_member      = from->owner_member;
        pr->owner_player_slot = from->owner_player_slot;
        pr->owner_type        = from->owner_type;
        pr->ttl               = 180;
        pr->damage            = 6;
        pr->min_damage        = 3;
        pr->reach             = 64;
        pr->blast             = 104;
        pr->move.mover        = OW_PROJ_MOVER_LINEAR;
        pr->move.place        = place;
        pr->move.falls        = 1;
        for (k = 0; k < 3; k++) {
            int32_t r = (int32_t)ow_sim_next_rand(sim);
            pr->move.vel[k]   = (float)((k < 2 ? (r & 63) - 32 : (r & 31) - 2) * 30);
            pr->prev_pos[k]   = from->pos[k];
            /* the first thirtieth of a second at once (0x5239A4) */
            pr->pos[k]        = combat_d_to_i32((double)pr->move.vel[k] * (double)(1.0f / 30.0f) +
                                                (double)from->pos[k]);
        }
    }
}

/* proj_detonate (0x4AB374) after the burst: everyone alive whom it reaches
 * takes the full damage, in the order of the list of actors. A Hydran's blast
 * spares its own type; a player's or a marine's own hurts him too. */
static void shot_blast(ow_sim *sim, ow_sim_projectile *pr)
{
    const ow_dpc_scene *scene = sim->has_dpc ? &sim->dpc : NULL;
    const int mine = shot_is_mine(pr->weapon_id);
    uint32_t i;

    if (pr->blast <= 0) return;
    for (i = 0u; i < sim->unit_count; i++) {
        const ow_sim_unit *u = &sim->units[i];
        const int32_t left = shot_past_armor(pr, u);
        const ow_ai_hit hit = shot_hit(sim, pr, left, 0);
        if (!u->active || !u->alive || left <= 0 || ow_ai_out_of_sight(sim, i)) continue;
        if ((u->is_player || (int32_t)i == sim->player.unit_index) && u->wingman_count <= 0) continue;
        if (pr->owner_type >= 1000 && u->type_id == pr->owner_type) continue;
        if (ow_ai_blast(sim, i, pr->pos, pr->blast, mine ? OW_AI_BLAST_MINE : OW_AI_BLAST_SHOT, &hit)) continue;
        if (ow_proj_splash_can_hit(scene, pr->pos, u->pos, pr->blast, OW_PROJ_PLAYER_RADIUS, mine))
            ow_sim_damage_unit(sim, i, left);
    }
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        const ow_sim_remote_player *rp = &sim->players[i];
        if (!rp->active || !rp->alive || rp->hp <= 0 ||
            !ow_proj_splash_can_hit(scene, pr->pos, rp->pos, pr->blast, OW_PROJ_PLAYER_RADIUS, mine))
            continue;
        (void)ow_combat_apply_player_hit(sim, (int)i, pr->damage, pr->min_damage, pr->owner_player_slot,
                                         (float)(pr->pos[0] - pr->prev_pos[0]),
                                         (float)(pr->pos[1] - pr->prev_pos[1]),
                                         (float)(pr->pos[2] - pr->prev_pos[2]));
    }
    /* 0x426AFC, for any radius above 0 whatever the damage: armour can turn
     * it into an "attacked" event */
    ow_struct_splash(sim, pr->pos, pr->blast, pr->damage);
}

/* proj_detonate (0x4AB374): its noise and cloud by weapon, what it scatters,
 * then its blast. Most explosions draw which of two clouds they show. */
static void shot_goes_off(ow_sim *sim, ow_sim_projectile *pr)
{
    int32_t noise = 0x4F;              /* 0: none */
    int32_t size = pr->blast * 3 / 2;  /* of the cloud; 0: none */
    int puff = 0, pick = 0;            /* a puff of smoke; the draw */

    switch (pr->weapon_id) {
    case 0:
    case 17:
        noise = 0, size = 0x40, puff = 1;
        break;
    case 1:
    case 10:
        noise = 0, size = 0x60, puff = 1;
        break;
    case 4:
    case 20:
    case 21:
    case 30:
        noise = 0, size = 0x20, puff = 1;
        break;
    case 22:
        noise = 0x4D, size = 0x30, puff = 1;
        break;
    case 32:
        noise = 0, size = 0xA0;
        break;
    case 16:
    case 19:
        noise = size = 0;
        break;
    case 6:
        size = 0x300;
        break;
    case 18:
        combat_spawn_napalm_pool(sim, pr->pos, pr->owner_player_slot);
        size = 0x280;
        break;
    case 11:
        shot_bomblets(sim, pr);
        size = 0x80, puff = 1;
        break;
    case 24:
    case 25:
    case 35:
    case 36:
    case 37:
        noise = 0x4C, size = pr->blast / 4 + 16;
        break;
    case 28:
        combat_push_sfx(sim, OW_SFX_EVT_EXPLOSION, 0x4E, size, 1, pr->pos, 100, pr->owner_player_slot);
        /* fall through */
    case 2:
    case 3:
    case 5:
    case 7:
    case 8:
    case 9:
    case 26:
    case 31:
    case 33:
    case 34:
        pick = (int)(ow_sim_next_rand(sim) & 1u);
        break;
    case 29:
        pr->pos[2] = combat_sat_add_i32(pr->pos[2], 0x60);
        shot_bomblets(sim, pr);
        /* fall through */
    default:
        pick = (int)(ow_sim_next_rand(sim) & 1u);
        size += 0x20;
        break;
    }
    if (puff)
        combat_push_fx(sim, OW_FX_EVT_SPARK_HIT, pr->pos, pr->pos, (float)size, 200u, pr->weapon_id,
                       255u, 220u, 120u, 255u);
    else if (size > 0)
        combat_push_fx(sim, OW_FX_EVT_EXPLOSION, pr->pos, pr->pos, (float)size, 20u * 1000u / 70u,
                       pr->weapon_id, 255u, pick ? 200u : 140u, 30u, 255u);
    if (noise)
        combat_push_sfx(sim, OW_SFX_EVT_EXPLOSION, noise, pr->blast, 1, pr->pos, 100,
                        pr->owner_player_slot);
    shot_blast(sim, pr);
    pr->active = 0;
}

void ow_combat_detonate(ow_sim *sim, int shot)
{
    if (sim != NULL && shot >= 0 && shot < OW_PROJ_POOL && sim->projectiles[shot].active)
        shot_goes_off(sim, &sim->projectiles[shot]);
}

/* The outball in the air: the goals, and where the rules look for it. Returns
 * 1 when it is in a goal. */
static int shot_ball(ow_sim *sim, ow_combat_ctx *ctx, ow_sim_projectile *pr)
{
    static const uint16_t goals[2] = {OW_VOL_RUGBY_GOAL_0, OW_VOL_RUGBY_GOAL_1};
    int g;
    memcpy(ctx->state.outball_pos, pr->pos, sizeof pr->pos);
    for (g = 0; g < 2; g++) {
        if (!combat_in_volume(sim, goals[g], pr->pos) &&
            !((ctx->state.has_rugby_goals & (1 << g)) != 0 &&
              combat_dist_2d(pr->pos, ctx->state.rugby_goal_pos[g]) <= OW_COMBAT_CTF_TOUCH_RADIUS))
            continue;
        pr->active = 0;
        combat_score_rugby_goal(sim, g, pr->owner_player_slot);
        return 1;
    }
    return 0;
}

/* The pool's tick (0x4A9888) */
static void combat_step_projectiles(ow_sim *sim, ow_combat_ctx *ctx, uint32_t dt_ms)
{
    const float frames  = (sim->clock.frames_60hz > 0.0f) ? sim->clock.frames_60hz : (float)dt_ms * 0.06f;
    const float seconds = (sim->clock.seconds > 0.0f) ? sim->clock.seconds : (float)dt_ms * 0.001f;
    int32_t i, k;

    for (i = 0; i < OW_PROJ_POOL; i++) {
        ow_sim_projectile *pr = &sim->projectiles[i];
        if (pr->active) memcpy(pr->prev_pos, pr->pos, sizeof pr->prev_pos);
    }
    shots_fly(sim, OW_PROJ_MOVER_MISSILE, seconds);
    shots_fly(sim, OW_PROJ_MOVER_MINE, seconds);
    shots_fly(sim, OW_PROJ_MOVER_SEEKER, seconds);
    /* The bolt behind weapon 35 moves its 15 joints by three draws each (0x4385C4). */
    for (i = 0; i < OW_PROJ_POOL; i++) {
        const ow_proj_kind *kind = ow_proj_kind_of(sim->projectiles[i].weapon_id);
        if (sim->projectiles[i].active && kind != NULL && kind->bolt == 2u)
            for (k = 0; k < 45; k++) (void)ow_sim_next_rand(sim);
    }

    for (i = 0; i < OW_PROJ_POOL; i++) {
        ow_sim_projectile *pr = &sim->projectiles[i];
        if (!pr->active) continue;
        if (pr->move.mover == OW_PROJ_MOVER_LINEAR)
            ow_proj_fly(&pr->move, pr->pos, NULL, (float)((double)frames * (1.0 / 60.0)), NULL, NULL);
        if (pr->weapon_id == OW_WEAP_ECM_GRENADE) shot_decoys(sim, i);
        if (pr->weapon_id == OW_WEAP_OUTBALL && shot_ball(sim, ctx, pr)) continue;
        if (shot_meets(sim, pr)) {
            shot_goes_off(sim, pr);
            continue;
        }
        if (!pr->active) continue;
        pr->ttl = (int32_t)((double)pr->ttl - (double)frames);
        if (pr->ttl > 0) continue;
        if (pr->blast > 0) {
            shot_goes_off(sim, pr);
            continue;
        }
        pr->active = 0;
        if (pr->weapon_id == OW_WEAP_OUTBALL) {
            ctx->state.outball_active       = 1;
            ctx->state.outball_carrier_slot = -1;
            memcpy(ctx->state.outball_pos, pr->pos, sizeof pr->pos);
        }
    }
}

/* ---- the player's weapons ------------------------------------------------- */

/* What a missile of the player's is launched at. The original's lock
 * (0x436390, 0x436554) is not ported: this takes whoever is nearest to the
 * middle of the view. */
static void combat_auto_acquire_target(const ow_sim *sim, int shooter_slot,
                                       int32_t max_range, ow_aim *aim)
{
    const ow_sim_remote_player *sp;
    float yaw_r, fx, fy;
    float best_score = -1.0f;
    uint32_t i;

    memset(aim, 0, sizeof *aim);
    if (sim == NULL || !combat_valid_slot(shooter_slot)) return;
    sp = &sim->players[shooter_slot];
    if (sp->combat.locked_target_unit >= 0 &&
        (uint32_t)sp->combat.locked_target_unit < sim->unit_count &&
        sim->units[sp->combat.locked_target_unit].alive) {
        aim->kind  = OW_AIM_SQUAD;
        aim->index = sp->combat.locked_target_unit;
        return;
    }
    if (combat_valid_slot(sp->combat.locked_target_player) &&
        sim->players[sp->combat.locked_target_player].active &&
        sim->players[sp->combat.locked_target_player].alive &&
        sim->players[sp->combat.locked_target_player].combat.cloak_ticks == 0) {
        aim->kind  = OW_AIM_PLAYER;
        aim->index = sp->combat.locked_target_player;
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
            best_score = sc;
            aim->kind  = OW_AIM_PLAYER;
            aim->index = (int32_t)i;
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
            best_score = sc;
            aim->kind  = OW_AIM_SQUAD;
            aim->index = (int32_t)i;
        }
    }
}

/* The remote mines of a player (0x4AD4C0) */
int ow_combat_detonate_remote_mines(ow_sim *sim, int player_slot)
{
    uint32_t i;
    int gone = 0;

    if (sim == NULL || !combat_valid_slot(player_slot)) return 0;
    for (i = 0u; i < OW_SIM_MAX_PROJECTILES; i++) {
        ow_sim_projectile *pr = &sim->projectiles[i];
        if (!pr->active || pr->weapon_id != OW_WEAP_REMOTE_MINE || pr->owner_player_slot != player_slot)
            continue;
        shot_goes_off(sim, pr);
        gone++;
    }
    sim->players[player_slot].combat.remote_mine_out = 0;
    return gone;
}

/* The firing part of player_local_actions_tick (0x46E974), for one slot */
int ow_combat_fire_slot(ow_sim *sim, int player_slot, int slot_idx)
{
    /* Where each slot's shots leave the body (0x4750EC, as 0x472D28 loads the
     * slots): the hands, the right and the left shoulder, and the hips. */
    static const int32_t muzzles[OW_SIM_MAX_WEAPON_SLOTS][3] = {
        {16, 128, 16}, {10, 128, 12}, {32, 16, 80}, {-32, 16, 80}, {32, -16, 0}, {-32, -16, 0}
    };
    ow_combat_ctx *ctx;
    ow_sim_remote_player *rp;
    const ow_body_state *body;
    const ow_weapon_spec *ws;
    ow_combat_shot shot;
    int32_t wid, mat[9];
    int32_t *cooldown, *ammo;
    int guided, made;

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

    rp->combat.salvo_slot = 0;
    wid = rp->combat.weapon_ids[slot_idx];
    if (wid < 0) return 0;
    ws = ow_weapon_get(wid);
    if (ws == NULL) return 0;
    cooldown = &rp->combat.weapon_cd_ticks[slot_idx];
    ammo = &rp->combat.weapon_ammo[slot_idx];

    /* One remote mine at a time: the next press sets it off. */
    if (wid == OW_WEAP_REMOTE_MINE && rp->combat.remote_mine_out) {
        if (*cooldown > 0) return 0;
        (void)ow_combat_detonate_remote_mines(sim, player_slot);
        *cooldown = ws->cooldown_ticks;
        if (player_slot == sim->local_player_slot) combat_sync_local_legacy_fields(sim);
        return 1;
    }
    guided = wid == OW_WEAP_GUIDED_MISSILE || wid == OW_WEAP_ANTI_JUMP || wid == OW_WEAP_SWARM_MISSILE;
    if (guided) rp->combat.fired = 1; /* 0x4703F0: as long as he pulls the trigger */
    if (*cooldown > 0 || *ammo <= 0) return 0;

    combat_sync_player_to_body(rp); /* a caller may have turned him */
    body = &rp->combat.body;
    memset(&shot, 0, sizeof shot);
    shot.weapon            = wid;
    shot.owner_unit        = (player_slot == sim->local_player_slot) ? sim->player.unit_index : -1;
    shot.owner_player_slot = player_slot;
    if (slot_idx < 4) memcpy(shot.ang, body->angles, sizeof shot.ang);
    if (guided || slot_idx >= 4) {
        memcpy(mat, body->obj_rot, sizeof mat);
    } else {
        /* The rest turn with the camera, which follows the aim, or for the
         * other players on the network with the aim itself (0x471992). */
        ow_col_angles_to_matrix(player_slot == sim->local_player_slot ? body->view : body->angles, mat);
    }
    ow_proj_leave(rp->pos, mat, muzzles[slot_idx], body->vel, sim->clock.scale, shot.from, shot.carry);
    if (guided) {
        combat_auto_acquire_target(sim, player_slot, ws->range, &shot.aim);
        if (shot.aim.kind == OW_AIM_SQUAD) {
            int32_t actor = ow_ai_squad_actor(sim, (uint32_t)shot.aim.index);
            if (actor >= 0) {
                shot.aim.kind  = OW_AIM_ACTOR;
                shot.aim.index = actor;
            }
        }
    }

    made = ow_combat_launch(sim, &shot) >= 0;
    if (made) {
        --*ammo;
        *cooldown = ws->cooldown_ticks;
        ctx->weapon_regen_ticks[player_slot][slot_idx] = 0;
        if (slot_idx == 0) rp->combat.pulse_regen_ticks = 0;
        /* 0x4755EC: swarm missiles leave five in a row, one an update */
        if (wid == OW_WEAP_SWARM_MISSILE && *ammo % 5 != 0) *cooldown = 0;
        if (wid == OW_WEAP_REMOTE_MINE) rp->combat.remote_mine_out = 1;
    }
    if (wid == OW_WEAP_SWARM_MISSILE && *cooldown <= 0 && *ammo > 0)
        rp->combat.salvo_slot = slot_idx + 1;
    if (!made) {
        if (player_slot == sim->local_player_slot) combat_sync_local_legacy_fields(sim);
        return 0;
    }
    if (slot_idx < 4) rp->combat.fired = 1;
    rp->fire_cooldown_ms      = (*cooldown * 1000) / (int32_t)OW_COMBAT_TICKS_PER_SEC;

    if (wid == OW_WEAP_OUTBALL) {
        ctx->state.outball_carrier_slot = -1;
        ctx->state.outball_active       = 1;
        rp->combat.carrying_flag_team   = -1;
        rp->combat.weapon_ids[slot_idx]      = OW_WEAP_PULSE_RIFLE;
        rp->combat.weapon_max_ammo[slot_idx] = ow_weapon_get(OW_WEAP_PULSE_RIFLE)->max_ammo;
        rp->combat.weapon_ammo[slot_idx]     = rp->combat.weapon_max_ammo[slot_idx];
    }

    combat_push_sfx(sim, OW_SFX_EVT_WEAPON, ws->sfx_fire, wid, 1, shot.from, 100, player_slot);
    combat_push_fx(sim, OW_FX_EVT_MUZZLE_FLASH, shot.from, shot.from, 40.0f, 90u, wid,
                   255u, 200u, 80u, 255u);

    if (player_slot == sim->local_player_slot) {
        combat_sync_local_legacy_fields(sim);
    }
    return 1;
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
    int gliding;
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

    /* Weapon cooldowns & per-slot recharge (0x475808 ow_weapon_cooldown_tick, mission.c:21704) */
    for (s = 0u; s < OW_SIM_MAX_WEAPON_SLOTS; s++) {
        int32_t wid = rp->combat.weapon_ids[s];
        const ow_weapon_spec *ws;
        int32_t *acc;
        if (wid < 0) continue;
        ws = ow_weapon_get(wid);
        if (ws == NULL) continue;
        acc      = (s == 0u) ? &rp->combat.pulse_regen_ticks
                             : &ctx->weapon_regen_ticks[slot][s];
        ow_proj_weapon_cooldown_tick(&rp->combat.weapon_cd_ticks[s],
                                     &rp->combat.weapon_ammo[s],
                                     rp->combat.weapon_max_ammo[s],
                                     ws->regen_ticks,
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
    gliding = rp->combat.body.glider_active;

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
                                        is_local ? &sim->marines : NULL};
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

    /* Weapon firing inputs & pickups (only while alive and not in death fall) */
    if (rp->alive && rp->hp > 0 && rp->combat.body.dead == 0u) {
        int slot_to_fire = -1;
        if ((acts & OW_SIM_ACT_FIRE_PRIMARY) != 0u) {
            slot_to_fire = rp->combat.active_weapon_slot;
        } else if ((acts & OW_SIM_ACT_FIRE_SECONDARY) != 0u) {
            slot_to_fire = rp->combat.active_weapon_slot;
            if (rp->combat.weapon_ids[2] >= 0) slot_to_fire = 2;
            else if (rp->combat.weapon_ids[3] >= 0) slot_to_fire = 3;
            else if (rp->combat.weapon_ids[1] >= 0) slot_to_fire = 1;
        } else if (rp->combat.salvo_slot > 0) {
            slot_to_fire = rp->combat.salvo_slot - 1; /* the rest of five swarm missiles */
        }
        if (slot_to_fire >= 0) (void)ow_combat_fire_slot(sim, slot, slot_to_fire);

        /* Pickup check */
        (void)ow_combat_pickup_check(sim, slot);
    }

    /* 0x4711EC and 0x471681: how clearly he shows on the scanners: by his
     * suit, more with the glider out, and more again for a shot. It sinks by
     * a point a tick. A cloak hides him. */
    {
        const int32_t now = sp->radar_sig + (gliding ? OW_COMBAT_GLIDER_SIG : 0) +
                            (rp->combat.fired ? OW_COMBAT_SHOT_SIG : 0);
        rp->combat.radar_sig -= sim->clock.dt_ticks > 0 ? sim->clock.dt_ticks : dt_ticks;
        if (rp->combat.radar_sig < now) rp->combat.radar_sig = now;
        if (rp->combat.cloak_ticks > 0) rp->combat.radar_sig = 0;
        rp->combat.fired = 0;
    }

    rp->combat.anim_time_s += dt_s;
    (void)dt_ms;
}

/* ---------------------------------------------------------------------------
 * The napalm's fires
 * --------------------------------------------------------------------------- */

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
    uint32_t i;

    if (sim == NULL || !sim->loaded) return 0;
    ctx = combat_ctx_get(sim);
    if (ctx == NULL) return 0;

    dt_ms    = combat_clamp_dt_ms(dt_ms);
    dt_ticks = (sim->clock.dt_ticks > 0) ? sim->clock.dt_ticks : combat_ms_to_ticks(dt_ms);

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

    /* 2. Step the shots (0x4A9888) & the napalm burn pools (0x427D84) */
    combat_step_projectiles(sim, ctx, dt_ms);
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

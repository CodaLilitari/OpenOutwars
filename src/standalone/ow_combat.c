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
#include "standalone/ow_peers.h"
#include "standalone/ow_proj_core.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef OW_PI_F
#define OW_PI_F 3.14159265358979323846f
#endif

#define OW_COMBAT_CTF_TOUCH_RADIUS    320
#define OW_COMBAT_CTF_RETURN_MS       15000

typedef struct ow_combat_ctx {
    ow_combat_state state; /* Must stay first for clean ow_combat_get_state() */
    uint64_t        prev_actions[OW_SIM_MAX_PLAYERS];
    int32_t         jet_tick_counter[OW_SIM_MAX_PLAYERS];
    int32_t         weapon_regen_ticks[OW_SIM_MAX_PLAYERS][OW_SIM_MAX_WEAPON_SLOTS];
    int32_t         prev_pos[OW_SIM_MAX_PLAYERS][3];
    float           prev_yaw_deg[OW_SIM_MAX_PLAYERS];
    float           prev_pitch_deg[OW_SIM_MAX_PLAYERS];
    int32_t         team_wipe_awarded[2];
    int32_t         in_step;
    int32_t         lost_vel[3], lost_turn[3]; /* how the part flies that somebody has lost who died (body +0xA0) */
    int32_t         lost_hits;                 /* 0x648894: how often it has hit the ground */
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

/* A sound of nobody's, as loud as it is */
static void combat_heard(ow_sim *sim, int32_t id, const int32_t pos[3])
{
    ow_sound(sim, id, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, pos);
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

int32_t ow_combat_mount_weapon(int suit, int mount, int32_t index)
{
    if (suit < OW_SUIT_INFANTRY || suit > OW_SUIT_DREADNAUT) return -1;
    switch (mount) {
    case 0: return suit >= OW_SUIT_COMBAT  ? combat_map_heavy_weapon(index) : -1;
    case 1: return suit >= OW_SUIT_ASSAULT ? combat_map_heavy_weapon(index) : -1;
    case 2: return combat_map_mine_weapon(index);
    case 3: return suit >= OW_SUIT_ASSAULT ? combat_map_mine_weapon(index) : -1;
    case 4: return combat_map_rifle_weapon(index);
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
    memcpy(rp->combat.place, rp->pos, sizeof rp->combat.place);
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

/* The body anew, turned as it was */
static void combat_body_again(ow_sim_remote_player *rp, int suit, int wings)
{
    ow_body_state *b = &rp->combat.body;
    int16_t ang[3], way[3];
    if (b->initialized) {
        memcpy(ang, b->angles, sizeof ang);
        memcpy(way, b->move_angles, sizeof way);
    } else {
        ang[0] = (int16_t)(-combat_lround_i32((double)rp->pitch_deg * (4096.0 / 360.0)));
        ang[1] = (int16_t)(combat_lround_i32((double)rp->roll_deg * (4096.0 / 360.0)));
        ang[2] = (int16_t)(combat_lround_i32((double)rp->yaw_deg * (4096.0 / 360.0)));
        memcpy(way, ang, sizeof way);
    }
    ow_body_init_for_suit(b, suit, rp->pos, ang, wings);
    memcpy(b->figure, rp->pos, sizeof b->figure);
    memcpy(b->move_angles, way, sizeof way);
    ow_col_angles_to_matrix(b->move_angles, b->move_rot);
    combat_sync_body_to_player(rp);
}

static void combat_sync_player_to_body(ow_sim_remote_player *rp)
{
    ow_body_state *b = &rp->combat.body;
    if (!b->initialized) {
        combat_body_again(rp, rp->combat.suit_class, rp->combat.glider_active);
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
            ow_sim_push_text_message(sim, f == 0 ? "BLUE FLAG DROPPED" : "RED FLAG DROPPED");
        }
    }
    if (sim->mp_mode == OW_MP_MODE_SMEAR_CYBORG && sim->cyball_carrier_slot == player_slot) {
        sim->cyball_carrier_slot = -1;
        sim->cyball_active       = 1;
        sim->cyball_pos[0]       = rp->pos[0];
        sim->cyball_pos[1]       = rp->pos[1];
        sim->cyball_pos[2]       = rp->pos[2];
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

/* ---- what napalm sets on fire --------------------------------------------- */

/* 0x433814: with all places taken there is no fire. */
static void combat_light_fire(ow_sim *sim, const int32_t pos[3], int owner_slot)
{
    ow_combat_ctx *ctx = combat_ctx_get(sim);
    ow_fx_cloud *flames;
    uint32_t i;
    if (ctx == NULL || pos == NULL) return;
    for (i = 0u; i < OW_COMBAT_MAX_NAPALM; i++) {
        ow_napalm_pool *np = &ctx->state.napalm[i];
        if (np->active) continue;
        np->active = 1;
        np->owner_slot = owner_slot;
        memcpy(np->pos, pos, sizeof np->pos);
        np->radius = OW_COMBAT_NAPALM_RADIUS;
        np->time = OW_COMBAT_NAPALM_TIME;
        flames = ow_fx_cloud_new(&sim->effects, pos, np->radius, OW_CLOUD_FLAMES);
        np->flames = flames != NULL ? (int32_t)(flames - sim->effects.clouds) + 1 : 0;
        combat_recount_pools(ctx);
        combat_push_fx(sim, OW_FX_EVT_NAPALM_POOL, pos, pos,
                       (float)OW_COMBAT_NAPALM_RADIUS, 20000u,
                       OW_WEAP_NAPALM_GRENADE, 255u, 110u, 20u, 220u);
        return;
    }
}

/* 0x433698, and 0x433874: the two that are nearest to the listener are heard */
static void combat_fires_burn_down(ow_sim *sim, ow_combat_ctx *ctx, float frames)
{
    const ow_napalm_pool *heard[2] = {NULL, NULL};
    int32_t away[2] = {0, 0}, d;
    uint32_t i;
    int k;
    for (i = 0u; i < OW_COMBAT_MAX_NAPALM; i++) {
        ow_napalm_pool *np = &ctx->state.napalm[i];
        if (!np->active) continue;
        np->time -= frames;
        if (np->time < 1.0f) np->active = 0;
        if (np->flames > 0 && np->active)
            sim->effects.clouds[np->flames - 1].again = 3u; /* they last as long as the fire */
        else if (np->flames > 0)
            sim->effects.clouds[np->flames - 1].on = 0u;
        if (!np->active) np->flames = 0;
        if (!np->active) continue;
        d = ow_proj_dist_approx(np->pos, sim->ear);
        k = heard[0] == NULL || d < away[0] ? 0 : heard[1] == NULL || d < away[1] ? 1 : 2;
        if (k == 2) continue;
        if (k == 0) {
            heard[1] = heard[0];
            away[1]  = away[0];
        }
        heard[k] = np;
        away[k]  = d;
    }
    for (k = 0; k < 2; k++) {
        if (heard[k] != NULL)
            ow_sound(sim, 0x59, k, OW_SOUND_AS_IT_IS, heard[k]->pos);
        else
            ow_sound_end(sim, 0x59, k);
    }
    combat_recount_pools(ctx);
}

int ow_combat_in_fire(const ow_sim *sim, const int32_t pos[3], int *owner_slot)
{
    const ow_combat_state *st = ow_combat_get_state(sim);
    uint32_t i;
    if (st == NULL || pos == NULL || st->active_napalm_count == 0u) return 0;
    for (i = 0u; i < OW_COMBAT_MAX_NAPALM; i++) {
        const ow_napalm_pool *np = &st->napalm[i];
        if (!np->active || ow_proj_dist_approx(pos, np->pos) > np->radius) continue;
        if (owner_slot != NULL) *owner_slot = np->owner_slot;
        return 1;
    }
    return 0;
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
    { /* 0x42ED46: where it is dark he has a light, and what that reaches has no other */
        const ow_mis_atmosphere_raw *air = &sim->mission.atmo_raw;
        const int32_t reach = (int32_t)air->lantern_range, bright = (int32_t)air->lantern_intensity;
        ow_effects *fx = &sim->effects;
        if (reach > 0 && bright > 0) fx->lantern = ow_fx_lamp_new(fx, sim->player.pos, reach, bright);
        if (fx->lantern >= 0) fx->lamps[fx->lantern].bounded = 1u;
    }

    /* Scan DPC volumes for CTF bases (0xC21/0xC22) & Rugby goals (0xC1E/0xC20) */
    if (sim->has_dpc) {
        for (i = 0u; i < sim->dpc.volume_count; i++) {
            const ow_dpc_volume *v = &sim->dpc.volumes[i];
            const int32_t *at = sim->dpc.raw_data != NULL ? v->place : v->origin;
            if (v->special_id == OW_VOL_CTF_BASE_0) {
                ctx->state.ctf_base_pos[0][0] = at[0];
                ctx->state.ctf_base_pos[0][1] = at[1];
                ctx->state.ctf_base_pos[0][2] = at[2];
                ctx->state.has_ctf_bases |= 1;
                sim->ctf_flags[0].active       = 1;
                sim->ctf_flags[0].team         = 0;
                sim->ctf_flags[0].state        = OW_FLAG_AT_BASE;
                sim->ctf_flags[0].carrier_slot = -1;
                memcpy(sim->ctf_flags[0].home_pos, at, sizeof(v->place));
                memcpy(sim->ctf_flags[0].pos, at, sizeof(v->place));
            } else if (v->special_id == OW_VOL_CTF_BASE_1) {
                ctx->state.ctf_base_pos[1][0] = at[0];
                ctx->state.ctf_base_pos[1][1] = at[1];
                ctx->state.ctf_base_pos[1][2] = at[2];
                ctx->state.has_ctf_bases |= 2;
                sim->ctf_flags[1].active       = 1;
                sim->ctf_flags[1].team         = 1;
                sim->ctf_flags[1].state        = OW_FLAG_AT_BASE;
                sim->ctf_flags[1].carrier_slot = -1;
                memcpy(sim->ctf_flags[1].home_pos, at, sizeof(v->place));
                memcpy(sim->ctf_flags[1].pos, at, sizeof(v->place));
            } else if (v->special_id == OW_VOL_RUGBY_GOAL_0) {
                memcpy(ctx->state.rugby_goal_pos[0], at, sizeof(v->place));
                ctx->state.has_rugby_goals |= 1;
            } else if (v->special_id == OW_VOL_RUGBY_GOAL_1) {
                memcpy(ctx->state.rugby_goal_pos[1], at, sizeof(v->place));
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
    if (ow_mis_has_wings(&sim->mission)) {
        for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
            ow_sim_remote_player *lp = &sim->players[i];
            if (lp->active) {
                combat_body_again(lp, lp->combat.suit_class, 1);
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

/* As every player begins (0x472C43, 0x472FF4) */
static void combat_forget_target(ow_player_combat_ext *pc)
{
    memset(&pc->target, 0, sizeof pc->target);
    pc->lock.actor      = -1;
    pc->lock.locked     = 0;
    pc->target_in_range = 0;
}

/* What his suit can carry of the five weapons, ready and loaded (0x47351B to 0x4736C4) */
static void combat_load_weapons(ow_player_combat_ext *pc, const int32_t w[5])
{
    int32_t slots[OW_SIM_MAX_WEAPON_SLOTS];
    uint32_t s;
    int mount;
    slots[0] = OW_WEAP_PULSE_RIFLE;
    slots[1] = ow_combat_mount_weapon(pc->suit_class, 4, w[4]);
    for (mount = 0; mount < 4; ++mount)
        slots[mount + 2] = ow_combat_mount_weapon(pc->suit_class, mount, w[mount]);
    for (s = 0u; s < OW_SIM_MAX_WEAPON_SLOTS; s++) {
        const ow_weapon_spec *ws = (slots[s] >= 0) ? ow_weapon_get(slots[s]) : NULL;
        pc->weapon_ids[s]      = (ws != NULL) ? ws->id : -1;
        pc->weapon_ammo[s]     = (ws != NULL) ? ws->max_ammo : 0;
        pc->weapon_max_ammo[s] = (ws != NULL) ? ws->max_ammo : 0;
        pc->weapon_cd_ticks[s] = 0;
    }
}

void ow_combat_apply_suit_loadout(ow_sim *sim, int player_slot, int suit_cls,
                                  int gender, const int32_t weapons_5[5])
{
    static const int32_t default_w[5] = { 0, 1, 0, 1, 0 };
    const int32_t *w = (weapons_5 != NULL) ? weapons_5 : default_w;
    const ow_suit_spec *sp;
    ow_sim_remote_player *rp;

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
    rp->combat.carrying_flag_team   = -1;
    combat_forget_target(&rp->combat);

    /* Preserve exact .MIS spawn angles if already initialized on this slot */
    combat_body_again(rp, suit_cls, 0);

    combat_load_weapons(&rp->combat, w);

    if (player_slot == sim->local_player_slot) {
        combat_sync_local_legacy_fields(sim);
    }
}

/* ---------------------------------------------------------------------------
 * Exact Phase 2 Armor Absorption & Hit Handling (mission.c:7991-8247)
 * --------------------------------------------------------------------------- */

/* A line of text for the player who sits here (player_hud_message_push, 0x4740E4) */
static void combat_tell(ow_sim *sim, int slot, uint32_t text)
{
    if (slot == sim->local_player_slot) ow_sim_push_text_resource(sim, text);
}

/* 0x472196: something of him flies off, to either side */
static void combat_loses(ow_sim *sim, const ow_sim_remote_player *rp)
{
    ow_combat_ctx *ctx = combat_ctx_get(sim);
    ow_fx_mark *part = &sim->effects.marks[OW_MARK_LOST];
    int k;
    memcpy(part->at, rp->pos, sizeof part->at);
    part->at[2] = combat_sat_add_i32(part->at[2], 0x60);
    memcpy(part->ang, rp->combat.body.angles, sizeof part->ang);
    for (k = 0; k < 2; k++) {
        const int side = (ow_sim_next_rand(sim) & 1u) != 0u;
        const int32_t speed = (int32_t)(ow_sim_next_rand(sim) & 0x7FFFu) >> 11;
        ctx->lost_vel[k]      = side ? speed : -speed;
        ctx->lost_turn[1 - k] = side ? 0x190 : -0x190;
    }
    ctx->lost_vel[2] = 0x4B;
}

/* 0x42F6F0: it flies as he was turned, and hits the ground a few times */
static void combat_body_loses(void *user, int slot)
{
    ow_sim *sim = (ow_sim *)user;
    ow_combat_ctx *ctx = combat_ctx_get(sim);
    const ow_body_state *b = &sim->players[slot].combat.body;
    ow_fx_mark *part = &sim->effects.marks[OW_MARK_LOST];
    int32_t way[3];
    int k;
    part->shown = 1u;
    ow_col_mat3_mul_vec_t(b->rot, ctx->lost_vel, way);
    for (k = 0; k < 3; k++) part->at[k] = combat_sat_add_i32(part->at[k], way[k]);
    if (ctx->lost_hits <= 5) {
        ctx->lost_vel[2] -= 0x10;
    } else {
        ctx->lost_vel[2] = 0;
        for (k = 0; k < 3; k++) {
            ctx->lost_vel[k]  = ow_body_approach_i32(ctx->lost_vel[k], 0, 6, sim->clock.scale);
            ctx->lost_turn[k] = ow_body_approach_i32(ctx->lost_turn[k], 0, 6, sim->clock.scale);
        }
    }
    if (part->at[2] <= b->ground_z) {
        part->at[2]      = b->ground_z;
        ctx->lost_vel[2] = 0x4B / ++ctx->lost_hits;
        if (ctx->lost_hits <= 5) (void)ow_fx_cloud_new(&sim->effects, part->at, 0x60, OW_CLOUD_BLOOD);
    }
    for (k = 0; k < 3; k++) part->ang[k] = (int16_t)(part->ang[k] + ctx->lost_turn[k]);
}

/* How he dies (0x472047 to 0x4722EF). hurt: what the last hit took from him;
 * hit: about where. */
static void combat_player_dies(ow_sim *sim, ow_sim_remote_player *rp, int hurt, const int32_t hit[3])
{
    ow_body_state *b = &rp->combat.body;
    b->dead_init = 1u;
    b->dead      = 1u;
    if (b->glider_active != 0u) { /* 0x42F494 */
        if ((int)ow_sim_next_rand(sim) < 10000) {
            /* He stops, and is not to be seen until the next update. The part of
             * his model with the id 110 would break into pieces (body +0x108),
             * but no file has one. */
            b->vel[0] = b->vel[1] = b->vel[2] = 0;
            b->hidden = 1u;
            return;
        }
        b->ang_vel[0] = 0x2C0; /* he tumbles, the way that he was turning */
        if (b->ang_vel[2] > 0x64) {
            b->ang_vel[1] = -0x2200;
            b->ang_vel[2] = 0x880;
        } else if (b->ang_vel[2] < -0x64) {
            b->ang_vel[1] = 0x2200;
            b->ang_vel[2] = -0x880;
        } else {
            b->ang_vel[1] = (ow_sim_next_rand(sim) & 1u) != 0u ? 0x1100 : -0x1100;
        }
        return;
    }
    if (b->killzone_hit != 0u) {
        if (b->airborne != 0u) (void)ow_fx_cloud_new(&sim->effects, hit, 0x140, OW_CLOUD_BLOOD);
        b->vel[0] = b->vel[1] = b->vel[2] = 0;
        b->hidden    = 1u;
        b->dead_init = 0u;
        return;
    }
    if (b->airborne != 0u) {
        b->death_posture = 14u;
        return;
    }
    b->death_posture = (uint8_t)(15u + ow_sim_next_rand(sim) % 6u);
    if (hurt >= OW_COMBAT_HEAVY_HIT_THRESH) b->death_posture = 16u;
    if (b->in_water != 0u) b->death_posture = 20u;
    if (b->death_posture == 18u) combat_loses(sim, rp);
}

static void combat_player_cry(ow_sim *sim, const ow_sim_remote_player *rp, int32_t volume)
{
    ow_sound(sim, rp->combat.gender == 0 ? 0x31 : 0x30, OW_SOUND_NOBODY, volume, rp->pos);
}

/* A hit has killed him (+0x4610): nothing can hurt him any more, and his keys
 * do nothing. Somebody who falls to his death (+0x4612) is not down yet. */
static int combat_is_down(const ow_sim_remote_player *rp)
{
    return rp->hp <= 0 || rp->combat.respawn_ticks > 0 || rp->combat.body.death_timer_4610 > 0;
}

/* at: where the others see him. In his own update that is still where the last
 * one has left him. */
static int combat_player_takes(ow_sim *sim, int player_slot, int raw_dmg, int min_dmg,
                               int attacker_slot, int source, const int32_t at[3])
{
    ow_combat_ctx *ctx;
    ow_sim_remote_player *rp;
    int32_t spark[3];
    int effective;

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
            if (player_slot == sim->local_player_slot) {
                combat_sync_local_legacy_fields(sim);
            }
        }
        return 0;
    }

    if (combat_is_down(rp)) return 0; /* 0x471C8D */

    /* Special negative damage modes (mission.c:8018-8023) */
    if (raw_dmg < 0) {
        if (raw_dmg == OW_DMG_MODE_ANTI_JUMP) {
            rp->combat.anti_jump_burn_ticks = OW_COMBAT_ANTI_JUMP_TICKS; /* 0x3C = 60t */
            combat_push_fx(sim, OW_FX_EVT_SPARK_HIT, rp->pos, rp->pos,
                           64.0f, 350u, OW_WEAP_ANTI_JUMP, 100u, 180u, 255u, 255u);
            if (player_slot == sim->local_player_slot) {
                combat_sync_local_legacy_fields(sim);
            }
        }
        return 0;
    }

    /* 0x471DA6 restarts the posture timer on a hit. */
    rp->combat.body.idle_time = 0;
    rp->combat.body.idle_limit = 600;
    if (rp->combat.body.in_water != 0u) { /* 0x471DBF: the water takes a third of it, 0.667 */
        raw_dmg = (int)((int64_t)raw_dmg * 667 / 1000);
        min_dmg = (int)((int64_t)min_dmg * 667 / 1000) + 1;
        if (min_dmg > raw_dmg) min_dmg = raw_dmg;
    }
    /* Exact Phase 2 armor absorption formula (mission.c:8065-8078) */
    {
        int64_t al64  = ((int64_t)raw_dmg + 3) / 5;
        int64_t eff64 = (int64_t)raw_dmg - (int64_t)rp->armor;
        int64_t na64  = (int64_t)rp->armor - al64;
        if (na64 < 0) na64 = 0;
        if (na64 > 2147483647) na64 = 2147483647;
        rp->armor = (int)na64;
        if (eff64 < (int64_t)min_dmg) eff64 = (int64_t)min_dmg;
        if (eff64 > 2147483647) eff64 = 2147483647;
        effective = (int)eff64;
    }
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
        if (effective > 5 ? (roll & 15) <= effective : (roll & 3) == 0) {
            int type = (int)(ow_sim_next_rand(sim) & 1u) * 5;
            int count = effective > 5 ? 1 + (int)(ow_sim_next_rand(sim) & 1u) : 1;
            ow_ai_spawn_impacts(sim, at, count, type);
        }
        rp->hp -= effective;
        /* A fall makes no spark, but its place is drawn all the same. */
        for (k = 0; k < 3; ++k)
            spark[k] = combat_sat_add_i32(rp->pos[k], (int32_t)(ow_sim_next_rand(sim) & 63u) - 32);
        if (source != OW_BODY_HURT_FALL)
            (void)ow_fx_cloud_new(&sim->effects, spark, 0x40, OW_CLOUD_BLOOD);
        if (source != OW_BODY_HURT_FALL)
            combat_push_fx(sim, OW_FX_EVT_SPARK_HIT, spark, spark,
                           64.0f, 250u, -1, 255u, 160u, 60u, 255u);
    }

    /* A heavy hit throws the player up, and nothing pushes him sideways
     * (mission.c:8124-8136: effective >= 25 -> vz = 0x230). He cries out if he
     * lives. */
    if (effective >= OW_COMBAT_HEAVY_HIT_THRESH) {
        rp->combat.body.vel[2]    = OW_COMBAT_HEAVY_HIT_VZ;
        rp->combat.body.view_jolt = -0x32;
        rp->vel[2]                = (float)OW_COMBAT_HEAVY_HIT_VZ;
        rp->combat.sync_vel[2]    = rp->vel[2];
        if (rp->hp > 0) combat_player_cry(sim, rp, OW_SOUND_AS_IT_IS);
    }

    /* Death & Respawn transition (mission.c:8143-8166) */
    if (rp->hp <= 0) { /* and it stays below 0 */
        rp->alive                 = 0;
        rp->combat.deaths++;
        if (rp->combat.body.in_water == 0u) {
            (void)ow_fx_cloud_new(&sim->effects, rp->pos, 0x300, OW_CLOUD_BLAST);
            combat_push_fx(sim, OW_FX_EVT_EXPLOSION, rp->pos, rp->pos,
                           300.0f, 600u, -1, 255u, 90u, 20u, 255u);
            combat_heard(sim, 0x4E, rp->pos);
        }
        combat_player_dies(sim, rp, effective, spark);

        if (sim->peers == NULL) {
            combat_award_mp_kill(sim, player_slot, attacker_slot);
            combat_drop_carried_objectives(sim, player_slot);
        }

        if (sim->peers != NULL) {
            rp->combat.body.death_timer_4610 = OW_COMBAT_MP_RESPAWN_TICKS;
            ow_peers_keep_view(sim);
        } else if (sim->mission.multiplayer) {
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

/* 0x472728: in a network game only his own machine hurts somebody, and tells the others whose
 * shot it was and what it has done, if anything */
static int combat_player_hit(ow_sim *sim, int slot, int raw, int minimum, int by, int source, const int32_t at[3])
{
    int32_t before;
    int taken;
    if (sim == NULL || !combat_valid_slot(slot)) return 0;
    if (sim->peers == NULL || raw == OW_DMG_MODE_OUTBALL)
        return combat_player_takes(sim, slot, raw, minimum, by, source, at);
    before = sim->players[slot].hp;
    if (ow_peers_is_other(sim, slot) || !sim->players[slot].active || before < 1) return 0;
    taken = combat_player_takes(sim, slot, raw, minimum, by, source, at);
    ow_peers_hurt(sim, by, before, sim->players[slot].hp);
    return taken;
}

/* 0x471CFA: his torso bends away from the hit, forward or back or to a side. It
 * only shows. */
static void combat_bend(ow_body_state *body, int32_t x, int32_t y)
{
    const int16_t from = (int16_t)(ow_col_atan2_fixed(-x, y != 0 ? -y : -1) - body->angles[2]);
    if (from >= -0x200 && from <= 0x200) {
        body->bent[0] = 0x200;
    } else if (from >= 0x600 || from <= -0x600) {
        body->bent[0] = -0x200;
    } else {
        body->bent[1] = from > 0 ? -0x200 : 0x200;
        body->bent[2] = from > 0 ? 0x200 : -0x200;
    }
}

int ow_combat_apply_player_hit(ow_sim *sim, int player_slot, int raw_dmg, int min_dmg,
                               int attacker_slot, float dir_x, float dir_y, float dir_z)
{
    const int32_t x = combat_d_to_i32((double)dir_x), y = combat_d_to_i32((double)dir_y);
    if (sim != NULL && combat_valid_slot(player_slot) && sim->players[player_slot].active && raw_dmg >= 0 &&
        !ow_peers_is_other(sim, player_slot) && !combat_is_down(&sim->players[player_slot]) && (x != 0 || y != 0 || dir_z != 0.0f))
        combat_bend(&sim->players[player_slot].combat.body, x, y);
    return combat_player_hit(sim, player_slot, raw_dmg, min_dmg, attacker_slot, OW_BODY_HURT_OTHER,
                             combat_valid_slot(player_slot) && sim != NULL ? sim->players[player_slot].pos : NULL);
}

/* A fall and a crash with the wings make him cry out, whatever they cost him
 * (0x42B5A8, only while he lives, and 0x431538). */
static void combat_body_hurt(void *user, int slot, int source, int raw, int minimum)
{
    ow_sim *sim = (ow_sim *)user;
    ow_sim_remote_player *rp = &sim->players[slot];
    /* In a network game it is his own doing (0x42B5A2) */
    (void)combat_player_hit(sim, slot, raw, minimum, sim->peers != NULL ? slot : -1, source, rp->combat.body.figure);
    if (source == OW_BODY_HURT_CRASH) { /* 0x4314C1 to 0x431582: his wings burst and are gone */
        (void)ow_fx_cloud_new(&sim->effects, rp->pos, 0x200, OW_CLOUD_BLAST);
        combat_push_fx(sim, OW_FX_EVT_EXPLOSION, rp->pos, rp->pos, (float)0x200, 600u, -1, 255u, 160u, 64u, 255u);
        combat_heard(sim, 0x4F, rp->pos);
        if (slot == sim->local_player_slot) ow_body_camera_wings(&sim->camera, 0);
    }
    if (source == OW_BODY_HURT_CRASH || (source == OW_BODY_HURT_FALL && rp->combat.body.dead == 0u))
        combat_player_cry(sim, rp, source == OW_BODY_HURT_FALL && ow_peers_is_other(sim, slot) /* 0x42B467 */
                                       ? 0x41 : OW_SOUND_AS_IT_IS);
}

static void combat_body_burns(void *user, int slot, const int32_t at[3], int32_t size, int smoke)
{
    ow_effects *fx = &((ow_sim *)user)->effects;
    (void)slot;
    if (smoke)
        ow_fx_cloud_up(fx, at, 32, size, OW_CLOUD_SMOKE);
    else
        (void)ow_fx_cloud_new(fx, at, size, OW_CLOUD_BLAST);
}

static void combat_body_sound(void *user, int slot, int begins, int32_t id, int32_t number, int32_t volume)
{
    ow_sim *sim = (ow_sim *)user;
    if (begins)
        ow_sound(sim, id, number, volume, sim->players[slot].pos);
    else
        ow_sound_end(sim, id, number);
}

/* What the place does in which he stands, and what he walks into */
static void combat_body_place(void *user, int slot, int what, int32_t number)
{
    ow_sim *sim = (ow_sim *)user;
    ow_sim_remote_player *rp = &sim->players[slot];
    switch (what) {
    case OW_BODY_PLACE_SPLASH: { /* 0x433E28 */
        int32_t at[3];
        memcpy(at, rp->pos, sizeof at);
        at[2] = combat_sat_add_i32(at[2], 0x40);
        combat_heard(sim, 0x5B, at);
        break;
    }
    case OW_BODY_PLACE_AREA: { /* once for each of the two */
        uint8_t *told = &sim->doors.area_told[number == OW_VOL_AREA_TRIG_1][slot];
        if (*told == 0u) {
            *told = 1u;
            ow_sim_broadcast_trigger_event(sim, 1u, sim->player.unit_index, 5, number, 0);
        }
        break;
    }
    case OW_BODY_PLACE_DOOR:
        (void)ow_door_open(sim, number);
        break;
    case OW_BODY_PLACE_LOCK:
        ow_door_ask(sim, slot, number);
        break;
    case OW_BODY_PLACE_SHUT:
        (void)ow_door_shut(sim, number);
        break;
    case OW_BODY_PLACE_LIFT:
        ow_lift_ride(sim);
        break;
    case OW_BODY_PLACE_KEY:
        ow_key_take(sim, slot);
        break;
    case OW_BODY_PLACE_ITEM:
        (void)ow_combat_give_item(sim, slot, number);
        break;
    case OW_BODY_PLACE_TELLS:
        ow_picture_zone(sim, (uint32_t)number);
        break;
    case OW_BODY_PLACE_BASE:
        if (sim->peers != NULL) ow_peers_base(sim, slot, number & 1, number >> 1);
        break;
    case OW_BODY_PLACE_THING:
        if (sim->peers != NULL) ow_peers_touches(sim, slot, number);
        break;
    default:
        break;
    }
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

/* ---- how it is heard ------------------------------------------------------- */

/* 0x4B2920 */
static int32_t shot_sound(int32_t weapon)
{
    const ow_weapon_spec *gun = ow_weapon_get(weapon);
    return weapon == OW_PROJ_COMET ? 0x9D : weapon == 14 || weapon == 15 || gun == NULL ? -1 : gun->sfx_fire;
}

/* As it is made (0x4AA0BC to 0x4AB2BB). Mines and the like keep still, so
 * nobody has their sound, and a boss's bolt is heard everywhere. */
static void shot_begins(ow_sim *sim, const ow_sim_projectile *pr)
{
    const int32_t w = pr->weapon_id, who = w >= 6 && w <= 9 ? OW_SOUND_NOBODY : pr->sound;
    if (w == 16) {
        ow_sound_flame(sim, pr->pos);
        return;
    }
    ow_sound(sim, shot_sound(w), who, OW_SOUND_AS_IT_IS, w == 34 ? NULL : pr->pos);
    if (w == 35) ow_sound(sim, 0x9B, who, OW_SOUND_AS_IT_IS, pr->pos);
}

/* As it flies (0x4A9C7A) */
static void shot_goes_on(ow_sim *sim, const ow_sim_projectile *pr)
{
    const int32_t w = pr->weapon_id;
    if (w == 35)
        ow_sound_along(sim, 0x9B, pr->sound, pr->pos);
    else if (w == 16)
        ow_sound_flame(sim, pr->pos);
    else if (w != 34 && w != OW_PROJ_BOMBLET && (w < 6 || w > 9) && shot_sound(w) >= 0)
        ow_sound_along(sim, shot_sound(w), pr->sound, pr->pos);
}

/* Some end when their shot goes off (0x4AB374), and a few however it goes
 * (0x4A8B58). */
static void shot_falls_silent(ow_sim *sim, const ow_sim_projectile *pr, int off)
{
    static const uint8_t ends[] = {2, 3, 5, 11, 12, 18, 23, 24, 25, 26, 27, 28, 29, 31, 33, 36, 37}, always[] = {10, 22, 24, 36, 37};
    const uint8_t *const list = off ? ends : always;
    const size_t n = off ? sizeof ends : sizeof always;
    size_t i;
    if (pr->weapon_id == 35 && off) ow_sound_end(sim, 0x9B, pr->sound);
    for (i = 0u; i < n; i++)
        if (pr->weapon_id == list[i]) ow_sound_end(sim, shot_sound(pr->weapon_id), pr->sound);
}

int ow_combat_launch(ow_sim *sim, const ow_combat_shot *shot)
{
    static const ow_weapon_spec comet = {.speed = 0x7D00, .ttl_ticks = 240}; /* 0x486F6E, 0x486FC8 */
    const ow_weapon_spec *gun;
    const ow_proj_kind *kind;
    int32_t weapon, place, sound;
    int first = -1, n;

    if (sim == NULL || shot == NULL) return -1;
    sound = ow_sound_number(sim);
    gun = shot->weapon == OW_PROJ_COMET ? &comet : ow_weapon_get(shot->weapon);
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
        memcpy(pr->left_at, shot->from, sizeof pr->left_at);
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
        pr->sound             = sound;
        ow_looks_begin(sim, (int32_t)(pr - sim->projectiles),
                       pr->move.mover == OW_PROJ_MOVER_MISSILE ? pr->move.ang : shot->ang);
        if (first < 0) first = (int)(pr - sim->projectiles);
    }
    if (first >= 0) shot_begins(sim, &sim->projectiles[first]);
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
    const int of_peers = sim->peers != NULL && (uint32_t)rp->combat.suit_class < OW_SIM_SUIT_CLASSES;
    /* the mission suit's model, or in a network game that of his own, where the
     * game's files are there for it. The wings change nothing: they are not solid. */
    const ow_dpc_scene *model = of_peers ? sim->mp_suits[rp->combat.suit_class][female] : sim->suit_model[female];
    const int32_t radius = of_peers ? sim->mp_suit_radius[rp->combat.suit_class][female] : sim->suit_radius[female];
    const int known = radius > 0 && (of_peers || rp->combat.suit_class == sim->mission.suit);
    /* his figure stays where his last update has left it, whoever carries him */
    const int32_t *at = rp->combat.body.carried || rp->combat.body.pulled ? rp->combat.body.figure : rp->pos;
    ow_proj_party who;
    /* 0x477B17: a dead man stops shots too, also when nothing is left of him to be seen, and so does one who has left */
    if (!rp->active && !(sim->peers != NULL && sim->peers->gone[i])) return 0;
    who = party_player(sim, (int32_t)i);
    if (!shot_notices(sim, pr, from, &who)) return 0;
    /* without it, half his size, inside which the original asks no model */
    if (!(known ? ow_proj_model_contact(at, rp->combat.body.obj_rot, radius, pr->reach,
                                        model, ow_ai_suit_joint(sim, model), NULL, pr->prev_pos, pr->pos)
                : ow_proj_actor_segment_hit(pr->prev_pos, pr->pos, pr->reach, at,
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

/* What it does to a squad's member */
static ow_ai_hit shot_hit(const ow_sim *sim, const ow_sim_projectile *pr)
{
    ow_ai_hit hit;
    hit.damage    = pr->damage;
    hit.least     = pr->min_damage;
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
                                         (float)(int16_t)(pr->pos[0] - pr->prev_pos[0]),
                                         (float)(int16_t)(pr->pos[1] - pr->prev_pos[1]),
                                         (float)(int16_t)(pr->pos[2] - pr->prev_pos[2]));
        return;
    }
    left = shot_past_armor(pr, &sim->units[t->squad]);
    if (left <= 0) return;
    if (t->member >= 0) {
        const ow_ai_hit hit = shot_hit(sim, pr);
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
        combat_heard(sim, 0x50, pr->pos);
}

/* proj_collide_step (0x4A8D28): whom it touches, then the ground, then the
 * level. Returns 1 when it goes off, where its last step took it: that can be
 * under the ground or behind the wall it hit. */
static int shot_meets(ow_sim *sim, ow_sim_projectile *pr)
{
    const ow_ramps_world *ramps = sim->ramps.loaded ? &sim->ramps : NULL;
    ow_proj_world_hit hit;
    ow_col_left left = {0};
    ow_hy_ground under;
    shot_touch t;
    int32_t gz = 0;
    int k, off;

    if (shot_touches(sim, pr, &t)) {
        const int his = t.player >= 0 && t.player == sim->local_player_slot;
        if (pr->weapon_id == 23 && his) combat_heard(sim, 0x25, pr->pos); /* 0x4A9001 */
        if (pr->weapon_id == OW_WEAP_ECM_GRENADE) {
            ow_proj_bounce_off(&pr->move, pr->pos, pr->prev_pos);
            return 0;
        }
        for (k = 0; k < 3; k++)
            pr->pos[k] = (int32_t)(((int64_t)pr->pos[k] + (int64_t)t.pos[k]) / 2);
        if (t.player < 0 && t.member >= 0) {
            const ow_ai_hit touch = shot_hit(sim, pr);
            ow_ai_touched(sim, (uint32_t)t.squad, t.member, &touch);
        }
        if (pr->blast <= 0) shot_hurts(sim, pr, &t);
        if (pr->weapon_id == 34) { /* 0x4A9284, 0x4A92B6: the bolt has got hold of somebody */
            if (!pr->has) combat_heard(sim, 0x4B, NULL);
            if (!pr->has && t.player >= 0)
                combat_heard(sim, sim->players[t.player].combat.gender == 0 ? 0x33 : 0x32, NULL);
            pr->has        = 1;
            pr->has_player = t.player;
            pr->has_squad  = t.squad;
            pr->has_member = t.member;
        }
        return 1;
    }

    k = sim->has_dpc && sim->dpc.raw_data != NULL
            ? ow_proj_ground_below(&sim->dpc, ramps, &sim->ramp_query, pr->pos, &gz, &left)
            : combat_query_ground_z(sim, pr->pos[0], pr->pos[1], pr->pos[2], &gz);
    /* The two queries reach the player's place on the stack from different
     * depths: this one with a terrain's cell, the ray with a solid. */
    if (left.cell_set) sim->shot_left = left.cell;
    if (k) {
        if (pr->weapon_id == OW_WEAP_OUTBALL) gz += 0x18;
        if (gz >= pr->pos[2]) {
            const int32_t w = pr->weapon_id;
            const int mine = shot_is_mine(w);
            combat_rifle_impact(sim, pr);
            if (mine && !pr->move.rests) ow_sound(sim, 0x3E, OW_SOUND_NOBODY, 0x50, pr->pos);
            off = ow_proj_land(&pr->move, w, pr->pos, gz);
            if (w == 2 || w == 10 || w == 11 || w == OW_WEAP_OUTBALL || w == 31) {
                /* 0x4A94C4: these bounce; the harder, the louder */
                const int32_t speed = combat_d_to_i32(fabs((double)pr->move.vel[0]) + fabs((double)pr->move.vel[1]) +
                                                      fabs((double)pr->move.vel[2]));
                if (speed > 650)
                    ow_sound(sim, 0x62, OW_SOUND_NOBODY, speed > 99 * 12 ? 99 : speed / 12, pr->pos);
            }
            return off;
        }
    }

    if (pr->move.rests) return 0;
    k = ow_proj_world_ray_test(sim->has_dpc ? &sim->dpc : NULL, ramps, pr->prev_pos, pr->pos, &hit);
    if (hit.left.set) sim->shot_left = hit.left.side;
    if (!k) return 0;
    if (pr->weapon_id == OW_WEAP_OUTBALL && (hit.oid == 0xC1E || hit.oid == 0xC20)) {
        pr->active = 0;
        ow_looks_end(sim, (int32_t)(pr - sim->projectiles));
        combat_score_rugby_goal(sim, hit.oid == 0xC1E ? 0 : 1, pr->owner_player_slot);
        return 0;
    }
    under.z = OW_COL_NO_GROUND_Z;
    if (shot_is_mine(pr->weapon_id)) {
        ow_hy_ground_ctx level;
        memset(&level, 0, sizeof level);
        level.scene = &sim->dpc;
        level.ramps = &sim->ramps;
        level.asked = &sim->ramp_query;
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

/* ---- how it moves --------------------------------------------------------- */

/* bolt_drag_victim (0x43883C): the bolt of weapon 34 goes back to where it left,
 * and whomever it has got hold of goes along. When he is there he is hurt. */
static void shot_comes_back(ow_sim *sim, ow_sim_projectile *pr, float seconds)
{
    const int32_t away = ow_proj_dist_approx(pr->left_at, pr->pos);
    const float step = (float)((double)seconds * 12800.0), far = (float)away; /* 0x520ED4 */
    int32_t to[3];
    int k;
    for (k = 0; k < 3; k++) to[k] = (int32_t)((uint32_t)pr->left_at[k] - (uint32_t)pr->pos[k]);
    if ((double)away > (double)step) {
        for (k = 0; k < 3; k++)
            pr->pos[k] = combat_d_to_i32((double)to[k] * ((double)step / (double)far) + (double)pr->pos[k]);
        pr->ttl = 15;
    } else {
        memcpy(pr->pos, pr->left_at, sizeof pr->pos);
        pr->ttl = 1;
        if (pr->has) combat_heard(sim, 0xF, NULL);
        if (pr->has && pr->has_player >= 0) {
            combat_heard(sim, sim->players[pr->has_player].combat.gender == 0 ? 0x31 : 0x30, NULL);
            (void)ow_combat_apply_player_hit(sim, pr->has_player, 20, 20, pr->owner_player_slot, (float)(int16_t)-to[0],
                                             (float)(int16_t)-to[1], (float)(int16_t)-to[2]);
        } else if (pr->has) {
            ow_ai_hit hit = shot_hit(sim, pr);
            hit.damage = hit.least = 20;
            ow_ai_hurt(sim, (uint32_t)pr->has_squad, pr->has_member, &hit);
        }
    }
    if (pr->has && pr->has_player >= 0) {
        ow_sim_remote_player *rp = &sim->players[pr->has_player];
        memcpy(rp->pos, pr->pos, sizeof rp->pos);
        rp->combat.body.pulled = 1u;
        if (rp->combat.body.carried) /* somebody else has him as well */
            memcpy(rp->combat.body.carried_to, pr->pos, sizeof rp->combat.body.carried_to);
    } else if (pr->has) {
        ow_ai_carry(sim, (uint32_t)pr->has_squad, pr->has_member, pr->pos);
    }
}

/* The missiles, the mines and the seekers move before the rest, each kind in
 * the order of its own pool (0x451A80, 0x451624, 0x48FF48). */
static void shots_fly(ow_sim *sim, int32_t mover, float seconds)
{
    int32_t at[OW_PROJ_MINE_MOVERS];
    int32_t i, k;

    for (i = 0; i < OW_PROJ_MINE_MOVERS; i++) at[i] = -1;
    for (i = 0; i < OW_PROJ_POOL; i++) {
        const ow_sim_projectile *pr = &sim->projectiles[i];
        if (pr->active && pr->move.mover == mover && pr->move.place >= 0 &&
            pr->move.place < OW_PROJ_MINE_MOVERS)
            at[pr->move.place] = i;
    }
    for (i = 0; i < OW_PROJ_MINE_MOVERS; i++) {
        ow_sim_projectile *pr;
        int32_t was[3], goes[3];
        if (at[i] < 0) continue;
        pr = &sim->projectiles[at[i]];
        memcpy(was, pr->pos, sizeof was);
        ow_proj_fly(&pr->move, pr->pos,
                    (mover == OW_PROJ_MOVER_SEEKER || pr->guided) ? shot_target(sim, pr) : NULL,
                    seconds, combat_body_rand15, sim);
        if (!pr->back) continue;
        for (k = 0; k < 3; k++) goes[k] = pr->pos[k] - was[k];
        memcpy(pr->pos, was, sizeof was); /* 0x451BED: first it is pulled, and then it flies on from there */
        shot_comes_back(sim, pr, seconds);
        for (k = 0; k < 3; k++) pr->pos[k] = combat_sat_add_i32(pr->pos[k], goes[k]);
    }
}

/* ---- how it ends ---------------------------------------------------------- */

/* 0x4AD57C: the eight that the cluster weapons (11 and 29) burst into. They
 * go up with the draws' speeds and fall. */
static void shot_bomblets(ow_sim *sim, const ow_sim_projectile *from)
{
    static const int16_t EVEN[3] = {0, 0, 0};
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
        ow_looks_begin(sim, (int32_t)(pr - sim->projectiles), EVEN);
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
        const ow_ai_hit hit = shot_hit(sim, pr);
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
                                         (float)(int16_t)(pr->pos[0] - pr->prev_pos[0]),
                                         (float)(int16_t)(pr->pos[1] - pr->prev_pos[1]),
                                         (float)(int16_t)(pr->pos[2] - pr->prev_pos[2]));
    }
    /* 0x426AFC, for any radius above 0 whatever the damage: armour can turn
     * it into an "attacked" event */
    ow_struct_splash(sim, pr->pos, pr->blast, pr->damage);
}

/* What it shows when it goes off: a cloud, or a burst with a light. kind 0 is
 * one of the two large ones, and which is drawn. A size below 0 is none. */
static void shot_bursts(ow_sim *sim, const ow_sim_projectile *pr, int32_t size, int32_t kind, int32_t bright)
{
    ow_fx_cloud *c;
    if (size < 0) return;
    if (kind == 0) kind = (ow_sim_next_rand(sim) & 1u) != 0u ? OW_CLOUD_BLAST : OW_CLOUD_BLAST_2;
    c = bright > 0 ? ow_fx_burst(&sim->effects, pr->pos, size, kind, bright)
                   : ow_fx_cloud_new(&sim->effects, pr->pos, size, kind);
    if (c != NULL && pr->weapon_id == 6) c->pos[2] = combat_sat_add_i32(c->pos[2], 0x100);
    if (c != NULL && kind == OW_CLOUD_PLASMA) c->grows = 0x10;
    if (bright > 0)
        combat_push_fx(sim, OW_FX_EVT_EXPLOSION, pr->pos, pr->pos, (float)size, 20u * 1000u / 70u,
                       pr->weapon_id, 255u, kind == OW_CLOUD_BLAST ? 200u : 140u, 30u, 255u);
    else
        combat_push_fx(sim, OW_FX_EVT_SPARK_HIT, pr->pos, pr->pos, (float)size, 200u, pr->weapon_id,
                       255u, 220u, 120u, 255u);
}

/* proj_detonate (0x4AB374): its noise and what it shows by weapon, what it
 * scatters, then its blast */
static void shot_goes_off(ow_sim *sim, ow_sim_projectile *pr)
{
    int32_t noise = 0x4F;              /* 0: none */
    int32_t size = pr->blast * 3 / 2;  /* of the cloud; -1: none */
    int32_t kind = 0, bright = 0x1B;

    switch (pr->weapon_id) {
    case 0:
    case 17:
        noise = 0, size = 0x40, kind = OW_CLOUD_PUFF, bright = 0;
        break;
    case 1:
        noise = 0, size = 0x60, kind = OW_CLOUD_SPARKS, bright = 0;
        break;
    case 10:
        noise = 0, size = 0x60, kind = OW_CLOUD_PUFF, bright = 0;
        break;
    case 4:
    case 30:
        noise = 0, size = 0x20, kind = OW_CLOUD_PUFF, bright = 0;
        break;
    case 20:
    case 21:
        noise = 0, size = 0x20, kind = OW_CLOUD_STING, bright = 0;
        break;
    case 22:
        noise = 0x4D, size = 0x30, kind = OW_CLOUD_SEEKER, bright = 0;
        break;
    case 32:
        noise = 0, size = 0xA0, kind = OW_CLOUD_BLAST_2, bright = 0x14;
        break;
    case 16:
    case 19:
        noise = 0, size = -1;
        break;
    case 6:
        size = 0x300, kind = OW_CLOUD_BLAST, bright = 0x1D;
        break;
    case 18:
        combat_light_fire(sim, pr->pos, pr->owner_player_slot);
        size = 0x280, kind = OW_CLOUD_BLAST, bright = 0x1A;
        break;
    case 11:
        shot_bursts(sim, pr, 0x80, OW_CLOUD_PUFF, 0);
        shot_bomblets(sim, pr);
        size = -1;
        break;
    case 24:
    case 25:
    case 35:
    case 36:
    case 37:
        noise = 0x4C, size = pr->blast / 4 + 16, kind = OW_CLOUD_PLASMA, bright = 0x10;
        break;
    case 2:
    case 3:
    case 5:
    case 7:
    case 8:
    case 9:
    case 26:
    case 28:
    case 31:
    case 33:
    case 34:
        break;
    case 29:
        shot_bursts(sim, pr, 0x80, OW_CLOUD_BLAST, 0x14);
        pr->pos[2] = combat_sat_add_i32(pr->pos[2], 0x60);
        shot_bomblets(sim, pr);
        /* fall through */
    default:
        size += 0x20, bright = 0x14;
        break;
    }
    shot_bursts(sim, pr, size, kind, bright);
    shot_falls_silent(sim, pr, 1);
    if (noise) combat_heard(sim, noise, pr->pos);
    if (pr->weapon_id == 28) combat_heard(sim, 0x4E, pr->pos);
    shot_blast(sim, pr);
    pr->active = 0;
    ow_looks_end(sim, (int32_t)(pr - sim->projectiles));
    shot_falls_silent(sim, pr, 0);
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
        ow_looks_end(sim, (int32_t)(pr - sim->projectiles));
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
    int32_t i;

    sim->shot_left = 0;
    for (i = 0; i < OW_PROJ_POOL; i++) {
        ow_sim_projectile *pr = &sim->projectiles[i];
        if (!pr->active) continue;
        memcpy(pr->prev_pos, pr->pos, sizeof pr->prev_pos);
        if (pr->weapon_id == OW_WEAP_OUTBALL) ow_panel_actor(sim, pr->pos, 32000, 2); /* 0x4A98EC */
    }
    ow_looks_trail(sim, (int32_t)frames);
    shots_fly(sim, OW_PROJ_MOVER_MISSILE, seconds);
    shots_fly(sim, OW_PROJ_MOVER_MINE, seconds);
    shots_fly(sim, OW_PROJ_MOVER_SEEKER, seconds);
    combat_fires_burn_down(sim, ctx, frames);
    ow_looks_sweep(sim);

    for (i = 0; i < OW_PROJ_POOL; i++) {
        ow_sim_projectile *pr = &sim->projectiles[i];
        if (!pr->active) continue;
        if (pr->move.mover == OW_PROJ_MOVER_LINEAR) {
            /* 0x41E5A2: from here on, also for a bomblet that is new in this update */
            memcpy(pr->prev_pos, pr->pos, sizeof pr->prev_pos);
            ow_proj_fly(&pr->move, pr->pos, NULL, (float)((double)frames * (1.0 / 60.0)), NULL, NULL);
        }
        if (pr->weapon_id == OW_WEAP_ECM_GRENADE) shot_decoys(sim, i);
        if (pr->weapon_id == OW_WEAP_OUTBALL && shot_ball(sim, ctx, pr)) continue;
        if (shot_meets(sim, pr)) {
            if (pr->weapon_id == 34) { /* 0x4A9AAC: whatever it meets, it comes back, and does no more harm */
                if (!pr->back) pr->ttl = 15;
                if (!pr->back) pr->damage = pr->min_damage = 0;
                pr->back = 1;
                ow_looks_follow(sim, i);
                continue;
            }
            shot_goes_off(sim, pr);
            ow_looks_dark(sim, i);
            shot_goes_on(sim, pr);
            continue;
        }
        if (!pr->active) continue;
        pr->ttl = (int32_t)((double)pr->ttl - (double)frames);
        if (pr->ttl <= 0 && pr->weapon_id == 34 && !pr->back) { /* 0x4A9B96: and so it does when it has met nobody */
            pr->ttl  = 15;
            pr->back = 1;
        }
        if (pr->ttl > 0) {
            ow_looks_follow(sim, i);
            shot_goes_on(sim, pr);
            continue;
        }
        if (pr->weapon_id == 11) ow_sound(sim, 0x74, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, pr->pos);
        if (pr->blast > 0) {
            shot_goes_off(sim, pr);
            ow_looks_dark(sim, i);
            shot_goes_on(sim, pr);
            continue;
        }
        pr->active = 0;
        ow_looks_end(sim, i);
        ow_looks_dark(sim, i);
        shot_falls_silent(sim, pr, 0);
        shot_goes_on(sim, pr);
        if (pr->weapon_id == OW_WEAP_OUTBALL) {
            ctx->state.outball_active       = 1;
            ctx->state.outball_carrier_slot = -1;
            memcpy(ctx->state.outball_pos, pr->pos, sizeof pr->pos);
        }
    }
}

/* ---- the player's weapons ------------------------------------------------- */

/* Everybody whom a player can have as his target: the members of all squads
 * in sight, the players, and units of a kind that the original does not have,
 * which are moved as a whole. Each keeps his place in this list for the whole
 * mission. The player's own side is 0 for the lock, whatever becomes of his
 * squad (0x472C21), and in a game of teams his team; where nobody has a team
 * he finds all others, or all count as one side (0x472DD3, 0x472E09). */
enum {
    LOCK_PLAYERS = OW_AI_LOCK_ACTORS,
    LOCK_UNITS   = LOCK_PLAYERS + (int)OW_SIM_MAX_PLAYERS,
    LOCK_CAP     = LOCK_UNITS + (int)OW_MIS_MAX_UNITS
};

static void combat_lock_list(const ow_sim *sim, int slot, ow_lock_actor who[LOCK_CAP])
{
    const ow_sim_remote_player *own = &sim->players[slot];
    const int teams = sim->mp_mode >= OW_MP_MODE_TEAM_WAR || sim->peers != NULL; /* there everybody has a side */
    const int one_side = sim->mp_mode == OW_MP_MODE_ASSASSIN || sim->mp_mode == OW_MP_MODE_SMEAR_CYBORG;
    const int32_t side = teams ? own->combat.team : 0;
    uint32_t i;
    memset(who, 0, LOCK_CAP * sizeof *who);
    ow_ai_lock_actors(sim, side, who, OW_AI_LOCK_ACTORS);
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        const ow_sim_remote_player *rp = &sim->players[i];
        ow_lock_actor *a = &who[LOCK_PLAYERS + i];
        a->there = (int)i != slot && rp->active && rp->alive && rp->hp > 0;
        a->friendly = teams ? rp->combat.team == side : one_side;
        a->by_key = one_side;
        a->signature = rp->combat.radar_sig;
        memcpy(a->pos, sim->peers != NULL ? rp->combat.place : rp->pos, sizeof a->pos);
    }
    for (i = 0u; i < sim->unit_count && i < OW_MIS_MAX_UNITS; i++) {
        const ow_sim_unit *u = &sim->units[i];
        ow_lock_actor *a = &who[LOCK_UNITS + i];
        a->there = u->active && u->alive && !u->is_player && (int32_t)i != sim->player.unit_index &&
                   ow_ai_member_count(sim, i) == 0 && !ow_ai_out_of_sight(sim, i);
        a->friendly = (int32_t)u->side == side;
        a->signature = 600; /* as somebody at a run */
        memcpy(a->pos, u->pos, sizeof a->pos);
    }
}

/* These rays end at the first thing in their way. They, too, leave something in the player's place on the
 * stack, for the next one in a network game: to the one whom he has a pointer to the last node, to the one
 * whom he has just found how far off the last thing with levels of detail was. */
static int combat_lock_clear(void *user, const int32_t from[3], const int32_t to[3], ow_lock_ray whose)
{
    ow_sim *sim = user;
    ow_col_ray_result ray;
    memset(&ray, 0, sizeof ray);
    if (!sim->has_dpc || sim->dpc.raw_data == NULL) return 1;
    (void)ow_col_hierarchy_raycast(&sim->dpc, from, to, 1, &ray);
    if (whose == OW_LOCK_RAY_KEPT && ray.nodes > 0) sim->shot_left = 0xF8D394;
    if (whose == OW_LOCK_RAY_FOUND && ray.levels > 0) sim->shot_left = ray.level;
    return ray.hit == 0;
}

/* The player's target, as a part of player_local_actions_tick (0x46F6AD) keeps
 * it. The original does this only for whoever sits at the computer, and hears
 * from the others whom their missiles are for. */
static void combat_mark_target(void *user, const int32_t pos[3])
{
    ow_sim *sim = user;
    ow_panel_target(&sim->picture.panel, pos);
}

/* By what number all machines know somebody: his place in the list of the actors (0x64B1DC). -1 for
 * anything else */
static int32_t combat_aim_number(const ow_sim *sim, const ow_aim *aim)
{
    return aim->kind == OW_AIM_PLAYER ? ow_ai_player_actor(sim, aim->index)
         : aim->kind == OW_AIM_ACTOR  ? aim->index : -1;
}

static void combat_step_target(ow_sim *sim, int slot, uint64_t acts)
{
    ow_lock_actor who[LOCK_CAP];
    ow_sim_remote_player *rp = &sim->players[slot];
    ow_player_combat_ext *pc = &rp->combat;
    const ow_weapon_spec *ws = pc->active_weapon_slot >= 0 && (uint32_t)pc->active_weapon_slot < OW_SIM_MAX_WEAPON_SLOTS
                             ? ow_weapon_get(pc->weapon_ids[pc->active_weapon_slot]) : NULL;
    const ow_lock_keys keys = {combat_is_down(rp), (acts & OW_SIM_ACT_LOCK) != 0u,
                               (acts & OW_SIM_ACT_UNLOCK) != 0u};
    int32_t sounds[OW_LOCK_SOUNDS];
    ow_lock_view view;
    int i, heard;
    memset(&view, 0, sizeof view);
    view.mat = pc->body.obj_rot;
    view.from = rp->pos;
    view.percent = ow_sim_sensor_percent(sim);
    view.sensors = pc->sensor_shield_ticks > 0;
    view.clear = combat_lock_clear;
    if (slot == sim->local_player_slot) view.mark = combat_mark_target;
    view.user = sim;
    combat_lock_list(sim, slot, who);
    heard = ow_lock_step(&pc->lock, &view, who, LOCK_CAP, &keys, sounds);
    memset(&pc->target, 0, sizeof pc->target);
    pc->target_in_range = 0;
    if (pc->lock.actor >= 0) {
        const int32_t at = pc->lock.actor;
        pc->target.kind = at < LOCK_PLAYERS ? OW_AIM_ACTOR : at < LOCK_UNITS ? OW_AIM_PLAYER : OW_AIM_SQUAD;
        pc->target.index = at < LOCK_PLAYERS ? at : at < LOCK_UNITS ? at - LOCK_PLAYERS : at - LOCK_UNITS;
        memcpy(pc->target.pos, who[at].pos, sizeof pc->target.pos);
        pc->target_in_range = ws != NULL && ow_lock_in_range(rp->pos, who[at].pos, ws->range);
    }
    for (i = 0; i < heard && slot == sim->local_player_slot; i++)
        combat_heard(sim, sounds[i], NULL);
    ow_peers_aims(sim, combat_aim_number(sim, &pc->target));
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

/* Where each slot's shots leave the body (0x4750EC, as 0x472D28 loads the
 * slots): the hands, the right and the left shoulder, and the hips. */
static const int32_t MUZZLES[OW_SIM_MAX_WEAPON_SLOTS][3] = {
    {16, 128, 16}, {10, 128, 12}, {32, 16, 80}, {-32, 16, 80}, {32, -16, 0}, {-32, -16, 0}
};

int ow_combat_only_rifle(const ow_sim *sim, int slot)
{
    if (!sim->mission.multiplayer || sim->mp_mode != OW_MP_MODE_SMEAR_CYBORG) return 0;
    return sim->peers != NULL ? !sim->peers->thing[OW_PEER_BALL].has[slot] : sim->cyball_carrier_slot != slot;
}

int32_t ow_combat_rounds(const ow_sim *sim, int mount)
{
    const ow_player_combat_ext *pc = &sim->player.combat;
    if (mount < 0 || (uint32_t)mount >= OW_SIM_MAX_WEAPON_SLOTS) return 0;
    if (mount > 0 && ow_combat_only_rifle(sim, sim->local_player_slot)) return 0; /* 0x46FE02 */
    return pc->weapon_ids[mount] == OW_WEAP_SWARM_MISSILE ? pc->weapon_ammo[mount] / 5 : pc->weapon_ammo[mount];
}

/* The firing part of player_local_actions_tick (0x46E974), for one slot */
static int combat_fire(ow_sim *sim, int player_slot, int slot_idx)
{
    ow_combat_ctx *ctx;
    ow_sim_remote_player *rp;
    const ow_body_state *body;
    const ow_weapon_spec *ws;
    ow_combat_shot shot;
    int32_t wid, mat[9];
    int32_t *cooldown, *ammo;
    int16_t aim[3];
    int guided, made, k;

    if (sim == NULL || !combat_valid_slot(player_slot)) return 0;
    if (slot_idx < 0 || (uint32_t)slot_idx >= OW_SIM_MAX_WEAPON_SLOTS) return 0;
    ctx = combat_ctx_get(sim);
    if (ctx == NULL) return 0;

    rp = &sim->players[player_slot];
    if (!rp->active) return 0;

    rp->combat.salvo = 0;
    if (slot_idx != 0 && ow_combat_only_rifle(sim, player_slot)) return 0;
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
        ow_peers_fires(sim, slot_idx, wid);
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
    for (k = 0; k < 3; k++) aim[k] = (int16_t)(body->angles[k] + body->aim_off[k]);
    if (slot_idx < 4) memcpy(shot.ang, aim, sizeof shot.ang);
    if (guided || slot_idx >= 4) {
        memcpy(mat, body->obj_rot, sizeof mat);
    } else {
        /* The rest turn with the camera, which follows the aim, or for the
         * other players on the network with the aim itself (0x471992). */
        ow_col_angles_to_matrix(player_slot == sim->local_player_slot ? body->view : aim, mat);
    }
    ow_proj_leave(rp->pos, mat, MUZZLES[slot_idx], body->vel, sim->clock.scale, shot.from, shot.carry);
    if (guided) shot.aim = rp->combat.target;

    made = ow_combat_launch(sim, &shot) >= 0;
    if (made) {
        ow_peers_fires(sim, slot_idx, wid);
        --*ammo;
        *cooldown = ws->cooldown_ticks;
        ctx->weapon_regen_ticks[player_slot][slot_idx] = 0;
        if (slot_idx == 0) rp->combat.pulse_regen_ticks = 0;
        /* 0x4755EC: swarm missiles leave five in a row, one an update */
        if (wid == OW_WEAP_SWARM_MISSILE && *ammo % 5 != 0) *cooldown = 0;
        if (wid == OW_WEAP_REMOTE_MINE) rp->combat.remote_mine_out = 1;
    }
    if (wid == OW_WEAP_SWARM_MISSILE && *cooldown <= 0 && *ammo > 0)
        rp->combat.salvo = 1;
    if (!made) {
        if (player_slot == sim->local_player_slot) combat_sync_local_legacy_fields(sim);
        return 0;
    }
    if (slot_idx < 4) rp->combat.fired = 1;
    if (slot_idx == 0) rp->combat.flash = 1;
    if (player_slot == sim->local_player_slot && (guided || slot_idx < 4)) /* 0x4701AE, 0x4702FF */
        rp->combat.body.bent[0] = guided || slot_idx > 1 ? 0x200 : 0x80;
    rp->fire_cooldown_ms      = (*cooldown * 1000) / (int32_t)OW_COMBAT_TICKS_PER_SEC;

    if (wid == OW_WEAP_OUTBALL) {
        ctx->state.outball_carrier_slot = -1;
        ctx->state.outball_active       = 1;
        rp->combat.carrying_flag_team   = -1;
        rp->combat.weapon_ids[slot_idx]      = OW_WEAP_PULSE_RIFLE;
        rp->combat.weapon_max_ammo[slot_idx] = ow_weapon_get(OW_WEAP_PULSE_RIFLE)->max_ammo;
        rp->combat.weapon_ammo[slot_idx]     = rp->combat.weapon_max_ammo[slot_idx];
    }

    combat_push_fx(sim, OW_FX_EVT_MUZZLE_FLASH, shot.from, shot.from, 40.0f, 90u, wid,
                   255u, 200u, 80u, 255u);

    if (player_slot == sim->local_player_slot) {
        combat_sync_local_legacy_fields(sim);
    }
    return 1;
}

int ow_combat_fire_slot(ow_sim *sim, int player_slot, int slot_idx)
{
    if (sim == NULL || !combat_valid_slot(player_slot) || combat_is_down(&sim->players[player_slot])) return 0;
    return combat_fire(sim, player_slot, slot_idx);
}

/* 0x4753F0: nothing is left in it, and nothing comes again */
static int combat_is_spent(const ow_sim_remote_player *rp, int slot_idx)
{
    const ow_weapon_spec *ws = ow_weapon_get(rp->combat.weapon_ids[slot_idx]);
    return ws == NULL || (rp->combat.weapon_ammo[slot_idx] < 1 && ws->regen_ticks < 1);
}

/* 0x470DB8: his cries and what he took go along with him */
static void combat_heard_along(ow_sim *sim, int slot)
{
    static const uint8_t with_him[] = {0x2E, 0x2F, 0x30, 0x31, 0x32, 0x33, 0x63, 0x65, 0x5E};
    size_t i;
    for (i = 0u; i < sizeof with_him; i++) ow_sound_along(sim, with_him[i], slot, sim->players[slot].pos);
}

/* 0x47130A: every now and then in the motion that he stands with */
static void combat_heard_standing(ow_sim *sim, int slot)
{
    const ow_sim_remote_player *rp = &sim->players[slot];
    const int32_t from = rp->combat.gender == 0 ? 147 : 60;
    const int32_t t = rp->combat.body.posture_time - sim->clock.dt_ticks; /* before it went on */
    if (rp->combat.body.posture != 24u) return;
    if (t >= from && t <= from + 10)
        ow_sound(sim, 0x64, 1, OW_SOUND_AS_IT_IS, rp->pos);
    else
        ow_sound_along(sim, 0x64, 1, rp->pos);
}

/* 0x46E974 #2: the keys for the next weapon and for the one before. They pass
 * over what is spent, though never over the first. Both must be up before
 * they change it again. While they are, each weapon has a key of its own
 * (0x46EBAB), and the first of those that are down counts. */
static void combat_change_weapon(ow_sim *sim, int slot, uint64_t keys, uint64_t before)
{
    const uint64_t both = OW_SIM_ACT_WEAP_NEXT | OW_SIM_ACT_WEAP_PREV;
    const int slots = (int)OW_SIM_MAX_WEAPON_SLOTS;
    ow_sim_remote_player *rp = &sim->players[slot];
    int in_hand = rp->combat.active_weapon_slot, k;
    if ((keys & both) == 0u) {
        for (k = 0; k < slots && (keys & OW_SIM_ACT_WEAPON(k)) == 0u; k++) {}
        if (k < slots && rp->combat.weapon_ids[k] < 0) { /* there is none */
            ow_sound(sim, 0x7A, OW_SOUND_NOBODY, 60, rp->pos);
        } else if (k < slots) {
            if (in_hand != k) combat_heard(sim, 0x5F, rp->pos);
            rp->combat.active_weapon_slot = k;
        }
        return;
    }
    if ((before & both) != 0u) return;
    if (in_hand < 0 || in_hand >= slots) in_hand = 0;
    do {
        in_hand = (in_hand + ((keys & OW_SIM_ACT_WEAP_NEXT) != 0u ? 1 : slots - 1)) % slots;
    } while (in_hand > 0 && combat_is_spent(rp, in_hand));
    rp->combat.active_weapon_slot = in_hand;
    combat_heard(sim, 0x5F, rp->pos);
}

/* 0x46E974 #8: the trigger, and the keys that fire one weapon each, whatever
 * he has in his hand: the first of those that are down counts. The rest of
 * five swarm missiles leave even when he is down. */
static void combat_pull_trigger(ow_sim *sim, int slot, uint64_t keys)
{
    ow_sim_remote_player *rp = &sim->players[slot];
    int gun = rp->combat.active_weapon_slot, pulled = (keys & OW_SIM_ACT_FIRE_PRIMARY) != 0u, k;
    if ((keys & OW_SIM_ACT_FIRE_SECONDARY) != 0u) keys |= OW_SIM_ACT_FIRE_WEAPON(1);
    for (k = 0; k < (int)OW_SIM_MAX_WEAPON_SLOTS; k++) {
        if ((keys & OW_SIM_ACT_FIRE_WEAPON(k)) == 0u) continue;
        gun    = k;
        pulled = 1;
        rp->combat.body.firing = 1u; /* 0x46FF54 */
        break;
    }
    if (combat_is_down(rp)) pulled = 0;
    if (gun < 0 || gun >= (int)OW_SIM_MAX_WEAPON_SLOTS) return;
    if (rp->combat.weapon_ids[gun] < 0) /* 0x47003C: nothing at all in his hand, and nobody has to pull */
        ow_sound(sim, 0x7A, OW_SOUND_NOBODY, 60, rp->pos);
    if (!pulled && rp->combat.salvo == 0) return;
    if (pulled && rp->combat.weapon_cd_ticks[gun] <= 0 && combat_is_spent(rp, gun))
        ow_sound(sim, 0x7A, OW_SOUND_NOBODY, 60, rp->pos);
    (void)combat_fire(sim, slot, gun);
}

/* ---------------------------------------------------------------------------
 * Pickups (ow_player_give_item, mission.c:2840-2945)
 * --------------------------------------------------------------------------- */

/* What ammunition a weapon takes, by the table at 0x4739B0. 2540 and 2550 fit
 * none. */
static int combat_item_matches_weapon(int32_t item_id, int32_t wid)
{
    static const int16_t FITS[19] = {
        0, OW_ITEM_RIFLE_AMMO, OW_ITEM_GRENADES, OW_ITEM_MISSILES, OW_ITEM_RIFLE_AMMO, OW_ITEM_MISSILES,
        OW_ITEM_MINES, OW_ITEM_MINES, OW_ITEM_MINES, OW_ITEM_MINES, OW_ITEM_GRENADES, OW_ITEM_GRENADES,
        OW_ITEM_MISSILES, OW_ITEM_MISSILES, 0, 0, OW_ITEM_RIFLE_AMMO, OW_ITEM_RIFLE_AMMO, OW_ITEM_GRENADES
    };
    return wid >= 1 && wid <= 18 && FITS[wid] == item_id;
}

/* 0x4739F8. One weapon that it fits is filled up. Of several that are not
 * full, the first two get half of what they hold. */
static int combat_reload(ow_sim_remote_player *rp, int32_t item)
{
    int32_t fits[2];
    int found = 0, i;
    uint32_t s;
    for (s = 0u; s < OW_SIM_MAX_WEAPON_SLOTS; s++) {
        if (rp->combat.weapon_ammo[s] >= rp->combat.weapon_max_ammo[s] ||
            !combat_item_matches_weapon(item, rp->combat.weapon_ids[s]))
            continue;
        if (found < 2) fits[found] = (int32_t)s;
        found++;
    }
    if (found == 1) rp->combat.weapon_ammo[fits[0]] = rp->combat.weapon_max_ammo[fits[0]];
    for (i = 0; found > 1 && i < 2; i++) {
        const int32_t most = rp->combat.weapon_max_ammo[fits[i]];
        rp->combat.weapon_ammo[fits[i]] += most / 2;
        if (rp->combat.weapon_ammo[fits[i]] > most) rp->combat.weapon_ammo[fits[i]] = most;
    }
    return found > 0;
}

/* player_give_item (0x473B9C). Returns 1 when he can use it. */
int ow_combat_give_item(ow_sim *sim, int player_slot, int32_t item)
{
    const int heard = !ow_peers_is_other(sim, player_slot); /* only by whoever takes it (0x473BA7) */
    ow_sim_remote_player *rp;
    uint32_t text = 0u;
    int32_t sound = 0;
    if (sim == NULL || !combat_valid_slot(player_slot)) return 0;
    rp = &sim->players[player_slot];
    switch (item) {
    case OW_ITEM_GRENADES:
    case OW_ITEM_MINES:
    case OW_ITEM_RIFLE_AMMO:
    case OW_ITEM_MISSILES:
        if (!combat_reload(rp, item)) return 0;
        text  = item == OW_ITEM_GRENADES ? 28408u : item == OW_ITEM_MINES ? 28409u
              : item == OW_ITEM_RIFLE_AMMO ? 28410u : 28411u;
        sound = 0x63;
        break;
    case OW_ITEM_HEALTH:
        if (rp->hp >= rp->max_hp) return 0;
        rp->hp += rp->max_hp / 2;
        if (rp->hp > rp->max_hp) rp->hp = rp->max_hp;
        text  = 28406u;
        sound = 0x63;
        if (heard) ow_sound(sim, rp->combat.gender == 0 ? 0x65 : 0x5E, player_slot, OW_SOUND_AS_IT_IS, rp->pos);
        break;
    case OW_ITEM_ARMOR:
        if (rp->armor >= rp->max_armor) return 0;
        if (rp->armor < 0) rp->armor = 0;
        rp->armor += rp->max_armor / 2;
        if (rp->armor > rp->max_armor) rp->armor = rp->max_armor;
        text  = 28407u;
        sound = 0x60;
        break;
    case OW_ITEM_CLOAK:
        rp->combat.cloak_ticks = OW_COMBAT_CLOAK_TICKS;
        text  = 28412u;
        sound = 0x68;
        break;
    case OW_ITEM_SENSOR_SHIELD:
        rp->combat.sensor_shield_ticks = OW_COMBAT_SHIELD_TICKS;
        text  = 28414u;
        sound = 0x68;
        break;
    default:
        return 0;
    }
    combat_tell(sim, player_slot, text);
    if (heard)
        ow_sound(sim, sound, item == OW_ITEM_HEALTH ? player_slot : OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, rp->pos);
    if (player_slot == sim->local_player_slot) combat_sync_local_legacy_fields(sim);
    return 1;
}

/* 0x46E2B0 and 0x4715A7: the first one in reach, and no other, even if he has
 * no use for it. As long as the first of the mission is hidden, he finds none
 * at all: that is the one whose byte 0x46E2E2 looks at. */
int ow_combat_pickup_check(ow_sim *sim, int player_slot)
{
    ow_sim_remote_player *rp;
    uint32_t i;

    if (sim == NULL || !combat_valid_slot(player_slot)) return 0;
    rp = &sim->players[player_slot];
    if (!rp->active || (sim->pickup_count > 0u && sim->pickups[0].hidden)) return 0;

    for (i = 0u; i < sim->pickup_count; i++) {
        ow_sim_pickup *pk = &sim->pickups[i];
        int64_t reach = pk->collision_range < 0 ? -(int64_t)pk->collision_range : (int64_t)pk->collision_range;
        if (!pk->active || pk->item_id == OW_ITEM_CYBALL || pk->item_id == OW_ITEM_FLAG_BLUE ||
            pk->item_id == OW_ITEM_FLAG_RED)
            continue;
        if ((int64_t)ow_proj_dist_approx(rp->pos, pk->pos) >= reach * 32 + 0x60) continue;
        if (!ow_combat_give_item(sim, player_slot, pk->item_id)) {
            combat_tell(sim, player_slot, 28404u); /* "Pick-up is not required." */
            return 0;
        }
        pk->active     = 0;
        pk->respawn_ms = 15000;
        ow_peers_takes(sim, (int32_t)i);
        return pk->item_id;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Respawn & All 6 Multiplayer Rulesets
 * --------------------------------------------------------------------------- */

void ow_combat_respawn_player(ow_sim *sim, int player_slot)
{
    const ow_sim_remote_player *rp;
    int32_t spawn_pos[3] = { 0, 0, 128 };
    int found_spawn = 0;
    uint32_t i;

    if (sim == NULL || !combat_valid_slot(player_slot)) return;
    rp = &sim->players[player_slot];
    if (!rp->active) return;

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

    ow_combat_respawn_at(sim, player_slot, spawn_pos);
}

void ow_combat_respawn_at(ow_sim *sim, int player_slot, const int32_t spawn_pos[3])
{
    ow_combat_ctx *ctx;
    ow_sim_remote_player *rp;
    const ow_suit_spec *sp;
    uint32_t s;

    if (sim == NULL || !combat_valid_slot(player_slot) || spawn_pos == NULL) return;
    ctx = combat_ctx_get(sim);
    if (ctx == NULL) return;
    rp = &sim->players[player_slot];
    if (!rp->active) return;
    sp = ow_suit_get(rp->combat.suit_class);
    if (sp == NULL) sp = ow_suit_get(OW_SUIT_SCOUT);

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
        const uint8_t aim_free = rp->combat.body.aim_free;
        int32_t aim_off[3];
        memcpy(aim_off, rp->combat.body.aim_off, sizeof aim_off);
        ow_body_init_for_suit(&rp->combat.body, rp->combat.suit_class, rp->pos, resp_ang,
                              ow_mis_has_wings(&sim->mission));
        rp->combat.body.aim_free = aim_free; /* he aims as he did before (0x4732C0) */
        memcpy(rp->combat.body.aim_off, aim_off, sizeof aim_off);
        combat_sync_body_to_player(rp);
    }
    rp->combat.carrying_flag_team   = -1;
    rp->combat.radar_sig            = sp->radar_sig;
    combat_forget_target(&rp->combat);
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
        ow_body_camera_spawn(&sim->camera, rp->pos);
        combat_sync_local_legacy_fields(sim);
    }
}

/* ---- whoever sits at another machine ---- */

static void combat_place(ow_sim *sim, int slot, const int32_t pos[3], const int16_t ang[3], int32_t armour, int again)
{
    ow_combat_ctx *ctx = combat_ctx_get(sim);
    ow_sim_remote_player *rp = &sim->players[slot];
    const int wings = ow_mis_has_wings(&sim->mission);
    memcpy(rp->pos, pos, sizeof rp->pos);
    rp->armor = rp->max_armor = armour;
    if (again)
        ow_body_comes_back(&rp->combat.body, rp->combat.suit_class, pos, ang, wings);
    else
        ow_body_init_for_suit(&rp->combat.body, rp->combat.suit_class, pos, ang, wings);
    rp->combat.body.motion_female = (uint8_t)(rp->combat.gender != 0);
    memcpy(rp->combat.body.figure, pos, sizeof rp->combat.body.figure);
    combat_sync_body_to_player(rp);
    memcpy(ctx->prev_pos[slot], pos, sizeof ctx->prev_pos[slot]);
    ctx->prev_yaw_deg[slot]   = rp->yaw_deg;
    ctx->prev_pitch_deg[slot] = rp->pitch_deg;
    if (slot != sim->local_player_slot) return;
    ow_body_camera_spawn(&sim->camera, pos);
    combat_sync_local_legacy_fields(sim);
}

void ow_combat_place_player(ow_sim *sim, int slot, const int32_t pos[3], const int16_t ang[3], int32_t armour)
{
    combat_place(sim, slot, pos, ang, armour, 0);
}

void ow_combat_revive_player(ow_sim *sim, int slot, const int32_t weapons[5], const int32_t pos[3], const int16_t ang[3],
                             int32_t armour)
{
    ow_combat_ctx *ctx = combat_ctx_get(sim);
    ow_sim_remote_player *rp = &sim->players[slot];
    ow_player_combat_ext *pc = &rp->combat;
    const ow_suit_spec *sp = ow_suit_get(pc->suit_class);
    if (sp == NULL) sp = ow_suit_get(OW_SUIT_SCOUT);
    rp->alive               = 1;
    rp->hp                  = rp->max_hp = sp->max_hp;
    rp->jets_enabled        = sp->has_jets;
    rp->jet_fuel            = sp->max_fuel;
    pc->active_weapon_slot  = 0;
    pc->salvo               = 0;
    pc->anti_jump_burn_ticks = 0;
    pc->cloak_ticks         = 0;
    pc->sensor_shield_ticks = 0;
    pc->pulse_regen_ticks   = 0;
    memset(ctx->weapon_regen_ticks[slot], 0, sizeof ctx->weapon_regen_ticks[slot]);
    sim->doors.has_key[slot] = 0u;
    sim->doors.area_told[0][slot] = sim->doors.area_told[1][slot] = 0u;
    combat_load_weapons(pc, weapons);
    pc->lock.locked = 0;
    combat_place(sim, slot, pos, ang, armour, 1);
}

void ow_combat_peer_died(ow_sim *sim, int slot)
{
    const int32_t *at = sim->players[slot].pos;
    combat_heard(sim, 0x4F, at);
    (void)ow_fx_cloud_new(&sim->effects, at, 0x80, OW_CLOUD_BLAST);
}

/* 0x471B0B: 1 and somebody's place in the list of the actors, whether he is there or not */
static ow_aim combat_peer_aims_at(const ow_sim *sim, const int16_t at[2])
{
    ow_aim aim;
    memset(&aim, 0, sizeof aim);
    if (at[0] != 1 || at[1] < 0) return aim;
    aim.index = ow_ai_actor_player(sim, at[1]);
    if (aim.index >= 0) {
        aim.kind = OW_AIM_PLAYER;
        memcpy(aim.pos, sim->players[aim.index].pos, sizeof aim.pos);
    } else {
        aim.index = at[1];
        if (ow_ai_actor_pos(sim, at[1], aim.pos)) aim.kind = OW_AIM_ACTOR;
    }
    return aim;
}

void ow_combat_peer_fires(ow_sim *sim, int slot, int mount, int32_t weapon, const int16_t at[2])
{
    ow_sim_remote_player *rp = &sim->players[slot];
    ow_player_combat_ext *pc = &rp->combat;
    const ow_weapon_spec *ws = ow_weapon_get(weapon);
    const int guided = weapon == OW_WEAP_GUIDED_MISSILE || weapon == OW_WEAP_ANTI_JUMP || weapon == OW_WEAP_SWARM_MISSILE;
    ow_combat_shot shot;
    int32_t mat[9];
    if (!rp->active || ws == NULL || mount < 0 || (uint32_t)mount >= OW_SIM_MAX_WEAPON_SLOTS) return;
    pc->active_weapon_slot = mount;
    if (pc->weapon_ids[mount] != weapon) {
        pc->weapon_ids[mount]  = weapon;
        pc->weapon_ammo[mount] = pc->weapon_max_ammo[mount] = ws->max_ammo;
    }
    if (weapon == OW_WEAP_REMOTE_MINE) { /* the second time it goes off */
        if (pc->remote_mine_out) {
            (void)ow_combat_detonate_remote_mines(sim, slot);
            return;
        }
        pc->remote_mine_out = 1;
    }
    memset(&shot, 0, sizeof shot);
    shot.weapon            = weapon;
    shot.owner_unit        = -1;
    shot.owner_member      = -1;
    shot.owner_player_slot = slot;
    if (mount < 4 || guided) {
        memcpy(shot.ang, pc->body.aim, sizeof shot.ang);
        ow_col_angles_to_matrix(pc->body.aim, mat);
    } else {
        memcpy(mat, pc->body.obj_rot, sizeof mat);
    }
    if (guided) shot.aim = combat_peer_aims_at(sim, at);
    ow_proj_leave(rp->pos, mat, MUZZLES[mount], pc->body.vel, sim->clock.scale, shot.from, shot.carry);
    if (ow_combat_launch(sim, &shot) >= 0 && (guided || mount >= 4 || weapon != 17)) pc->fired = 1;
    if (!guided && mount == 0) pc->flash = 1; /* 0x4719F2: also when there was no room for it */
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

    /* The host owns respawn timers. Clients receive only the outcome,
     * so their zero timers must not bring a dead slot back to life. */
    for (i = 0u; !sim->mp_client && i < OW_SIM_MAX_PLAYERS; i++) {
        ow_sim_remote_player *rp = &sim->players[i];
        if (!rp->active || rp->alive) continue;

        if (rp->combat.respawn_ticks > 0) {
            rp->combat.respawn_ticks -= dt_ticks;
            if (rp->combat.respawn_ticks < 0) rp->combat.respawn_ticks = 0;
        }
        /* 0x470CF8: in single player the body's own stays at its last tick, so what he cries goes on */
        if (sim->mission.multiplayer || rp->combat.respawn_ticks > 0)
            rp->combat.body.death_timer_4610 =
                (int16_t)(rp->combat.respawn_ticks > 32767 ? 32767 : rp->combat.respawn_ticks);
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
                ow_sim_ends(sim, OW_MISSION_FAILED, 0);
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
                combat_heard(sim, 0x68, rp->pos); /* 0x455CB0 */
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

/* The faster he goes, the better he shows (0x4713FC) */
static int32_t combat_shows(const ow_body_state *b, int32_t shows, int32_t dt_ticks)
{
    const int32_t run = b->run_speed;
    int32_t speed = 0, k;
    for (k = 0; k < 3; k++) speed += b->vel[k] < 0 ? -b->vel[k] : b->vel[k];
    speed /= dt_ticks > 0 ? dt_ticks : 1;
    if (shows < 12) shows = 12;
    if (speed > 2) shows += 100;
    if (speed >= run / 2) shows += 50;
    if (speed >= run) shows += 50;
    if (speed >= run * 3 / 2) shows += 50;
    if (speed >= run * 2) shows += 100;
    return shows;
}

/* 0x42B6E4: a key turns his light on and off, and it goes where he goes. */
static void combat_lantern(ow_sim *sim, const int32_t pos[3], int turned)
{
    ow_effects *fx = &sim->effects;
    if (turned) fx->lantern_off = !fx->lantern_off;
    if (turned) ow_fx_lamp_set(fx, fx->lantern, fx->lantern_off ? 0 : (int32_t)sim->mission.atmo_raw.lantern_intensity);
    if (!fx->lantern_off) ow_fx_lamp_move(fx, fx->lantern, pos);
}

/* 0x43448B: the key for his wings, and his camera goes further back when they come out */
static void combat_wings_key(ow_sim *sim, int slot, uint64_t keys, int has)
{
    const int wings = ow_body_toggle_glider(&sim->players[slot].combat.body, (keys & OW_SIM_ACT_GLIDER) != 0u, has);
    if (wings != 0 && slot == sim->local_player_slot) ow_body_camera_wings(&sim->camera, wings > 0);
}

/* How clearly he shows on the scanners (0x4711EC to 0x471510 and 0x471681). It sinks by a point a
 * tick. A cloak hides him. */
static void combat_shows_on(ow_player_combat_ext *pc, int32_t shows, int32_t dt_ticks)
{
    if (pc->fired) shows += OW_COMBAT_SHOT_SIG;
    pc->radar_sig -= dt_ticks;
    if (pc->radar_sig < shows) pc->radar_sig = shows;
    if (pc->cloak_ticks > 0) pc->radar_sig = 0;
    pc->fired = 0;
}

/* 0x471720: an anti-jump rocket burns his fuel, and smokes */
static void combat_burns_fuel(ow_sim *sim, ow_sim_remote_player *rp, int32_t slow_ticks)
{
    int32_t at[3], k;
    if (rp->combat.anti_jump_burn_ticks <= 0) return;
    rp->combat.anti_jump_burn_ticks -= slow_ticks;
    if (rp->combat.anti_jump_burn_ticks < 0) rp->combat.anti_jump_burn_ticks = 0;
    for (k = 0; k < 3; k++)
        at[k] = combat_sat_add_i32(rp->pos[k], (int32_t)(ow_sim_next_rand(sim) & 63u) - 32);
    (void)ow_fx_cloud_new(&sim->effects, at, 0x20, OW_CLOUD_PUFF);
    combat_push_fx(sim, OW_FX_EVT_SPARK_HIT, at, at, 32.0f, 250u, -1, 160u, 160u, 160u, 200u);
    rp->jet_fuel -= slow_ticks * 4;
    if (rp->jet_fuel < 0) rp->jet_fuel = 0;
}

/* Somebody presses anything (0x4CDC6C). The keys of a script are none. */
static int combat_any_key(const ow_sim *sim)
{
    return !sim->input.scripted && ow_sim_resolve_actions(&sim->input) != 0u;
}

/* The ticks of a clock of its own, sixty by the frame rate (0x47119B) */
static int32_t combat_slow_ticks(const ow_sim *sim)
{
    return sim->clock.scale > 0 && sim->clock.scale <= 60 ? 60 / sim->clock.scale : 1;
}

/* Whoever sits at another machine (0x47117C with +0 of his record 1): his body goes on by itself,
 * he takes what he comes across, and he is on the scanners. */
static void combat_step_other(ow_sim *sim, int slot, int32_t dt_ticks)
{
    ow_sim_remote_player *rp = &sim->players[slot];
    ow_body_state *b = &rp->combat.body;
    const ow_suit_spec *sp = ow_suit_get(rp->combat.suit_class);
    ow_body_control_context body_ctx = {combat_body_hurt, combat_body_place, combat_body_sound, combat_body_burns, combat_body_loses,
                                        sim, slot, 0, &sim->crowd, sim->shot_left, 0, 1, 0};
    ow_body_tick_events bev;
    int32_t shows;
    if (sp == NULL) sp = ow_suit_get(OW_SUIT_SCOUT);
    shows = sp->radar_sig + (b->glider_active ? OW_COMBAT_GLIDER_SIG : 0);
    ow_ai_crowd_of_peers(sim);
    ow_body_control_tick(b, rp->pos, &rp->jet_fuel, sp->max_fuel, 1, 0, 0u, 0, 0, 0, &sim->clock,
                         sim->has_dpc ? &sim->dpc : NULL, sim->ramps.loaded ? &sim->ramps : NULL,
                         combat_body_rand15, sim, &body_ctx, &bev);
    sim->shot_left = bev.left;
    if (bev.bubble) ow_fx_cloud_up(&sim->effects, bev.bubble_pos, 4, 0x20, OW_CLOUD_BUBBLES);
    ow_peers_carries(sim, slot);
    combat_sync_body_to_player(rp);
    sim->doors.asked_before[slot] = sim->doors.asked[slot];
    sim->doors.asked[slot] = 0u;
    shows = combat_shows(b, shows, dt_ticks);
    memcpy(b->figure, rp->pos, sizeof b->figure);
    b->pulled = 0u;
    (void)ow_combat_pickup_check(sim, slot);
    ow_sim_player_area_tick(sim, rp->pos);
    if (rp->hp > 0) b->hidden = 0u; /* 0x4715F0 */
    ow_peers_hunts(sim, slot);
    combat_shows_on(&rp->combat, shows, dt_ticks);
    ow_panel_actor(sim, rp->pos, rp->combat.radar_sig, rp->combat.team);
    ow_panel_name(sim, slot, rp->combat.radar_sig);
    combat_burns_fuel(sim, rp, combat_slow_ticks(sim));
    /* What keeps the key to aim with the mouse from working twice is there once for all players (0x527B40), and
     * at this one it is not down. So while somebody holds it, it works in every update. */
    sim->players[sim->peers->set.own].combat.body.aim_key = 0u;
}

/* 0x4709C6: he has stayed outside of the world for too long, and dies the way he is */
static void combat_stays_out(ow_sim *sim, ow_sim_remote_player *rp)
{
    ow_body_state *b = &rp->combat.body;
    rp->hp    = 0;
    rp->alive = 0;
    if (b->glider_active != 0u)
        combat_player_dies(sim, rp, 0, rp->pos);
    else
        b->death_posture = (uint8_t)(b->airborne != 0u ? 14u : 15u + ow_sim_next_rand(sim) % 6u);
}

/* The rest of player_local_actions_tick (0x46E974): what he does with his hands, and what he
 * dies of besides what has hit him. Returns 0 when he has been made anew. */
static int combat_local_actions(ow_sim *sim, int slot, uint64_t keys, uint64_t before, int held, int32_t dt_ticks)
{
    ow_sim_remote_player *rp = &sim->players[slot];
    const int is_local = slot == sim->local_player_slot;
    int mp_resp = 0, mp_oob = 0;
    int32_t end_res;

    if (!combat_is_down(rp)) combat_change_weapon(sim, slot, keys, before);
    combat_step_target(sim, slot, keys);
    if (is_local) memcpy(sim->picture.panel.at, rp->pos, sizeof rp->pos); /* 0x47063C */
    /* The body reads the trigger, so it does nothing in somebody's grip. The
     * key of the second weapon fires all the same. */
    combat_pull_trigger(sim, slot, held ? keys & ~OW_SIM_ACT_FIRE_PRIMARY : keys);

    if (sim->peers != NULL) ow_peers_sides(sim);

    { /* 0x4706C6: he stands in a fire. Half the time flames come off him. */
        int thrower = -1;
        if (ow_combat_in_fire(sim, rp->pos, &thrower)) {
            if (ow_sim_next_rand(sim) & 1u) {
                int32_t at[3];
                int k;
                for (k = 0; k < 3; k++)
                    at[k] = combat_sat_add_i32(rp->pos[k], (int32_t)(ow_sim_next_rand(sim) & 63u) - 32);
                ow_fx_cloud_up(&sim->effects, at, 8, 0x60, OW_CLOUD_SMOKE);
                combat_push_fx(sim, OW_FX_EVT_SPARK_HIT, at, at, 96.0f, 250u, -1, 255u, 150u, 40u, 230u);
            }
            (void)combat_player_hit(sim, slot, 1, 1, sim->mission.multiplayer ? thrower : -1, OW_BODY_HURT_OTHER, rp->pos);
        }
    }

    /* 0x46E974 #10: what he dies of besides what has hit him */
    {
        const int16_t saved_4610 = rp->combat.body.death_timer_4610;
        ow_body_last_words words;
        end_res = ow_body_death_timers_tick(&rp->combat.body, dt_ticks,
                                            sim->mission.multiplayer,
                                            combat_body_rand15, sim, &words,
                                            &mp_resp, &mp_oob);
        /* In a network game ow_combat_mp_rules_step owns the timer of a death in combat */
        if (sim->mission.multiplayer && sim->peers == NULL) {
            rp->combat.body.death_timer_4610 = saved_4610;
            mp_resp = 0;
        }
        if ((words.cry != 0 || words.voice != 0) && is_local) ow_sound_hush(sim); /* whoever speaks */
        if (words.cry != 0) ow_sound(sim, words.cry, slot, OW_SOUND_AS_IT_IS, rp->pos);
        if (words.goes != 0) ow_sound_along(sim, words.goes, slot, rp->pos);
        if (words.ends != 0) ow_sound_end(sim, words.ends, OW_SOUND_NOBODY);
        if (words.voice != 0 && is_local) ow_sound_voice(sim, words.voice);

        if (sim->peers != NULL) {
            if (mp_oob && saved_4610 == 0) ow_peers_keep_view(sim);
            if ((mp_oob && saved_4610 == 0) || mp_resp == 1) ow_peers_lost(sim);
            if (mp_oob) combat_stays_out(sim, rp);
            if (mp_resp == 2) ow_peers_drops(sim);
            if (mp_resp != 0) ow_peers_down(sim);
        } else if (mp_oob && rp->alive) {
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
            return 0;
        }
        if (!sim->mission.multiplayer && end_res != 0) ow_sim_ends(sim, end_res, 0);
    }

    combat_heard_along(sim, slot);
    return 1;
}

static void combat_step_player(ow_sim *sim, ow_combat_ctx *ctx, int slot,
                               uint32_t dt_ms, int32_t dt_ticks, float dt_s)
{
    ow_sim_remote_player *rp = &sim->players[slot];
    const ow_suit_spec *sp;
    uint64_t keys, before, pressed;
    int is_local = (slot == sim->local_player_slot);
    ow_body_tick_events bev;
    int32_t shows;
    uint32_t s;

    if (!rp->active) return;
    int glides = rp->combat.body.glider_active; /* 0x47120F: with the wings of the one who died */
    if (sim->peers != NULL) ow_peers_comes_back(sim, combat_any_key(sim));
    const int waits = sim->peers != NULL && sim->peers->waits;
    if (rp->combat.body.dead != 0u) rp->combat.body.hidden = 0u; /* 0x434010 */

    sp = ow_suit_get(rp->combat.suit_class);
    if (sp == NULL) sp = ow_suit_get(OW_SUIT_SCOUT);

    /* Enforce Effect 12 TurnOffJets: there is no fuel, and room for none */
    if ((sim->active_effects & OW_EFF_JETS_DISABLED) != 0u) {
        rp->jets_enabled = 0;
        rp->jet_fuel     = 0;
    }

    /* Powerup timers. These go by a clock of their own, sixty by the frame
     * rate (0x47119B), and so does the anti-jump rocket's burning. */
    const int32_t slow_ticks = combat_slow_ticks(sim);
    if (rp->combat.cloak_ticks > 0 && !waits) {
        int32_t prev = rp->combat.cloak_ticks;
        rp->combat.cloak_ticks -= slow_ticks;
        if (prev > OW_COMBAT_POWERUP_WARN_TICKS && rp->combat.cloak_ticks <= OW_COMBAT_POWERUP_WARN_TICKS)
            combat_tell(sim, slot, 28400u); /* "ECM CLOAK FAILING" */
        if (rp->combat.cloak_ticks < 0) rp->combat.cloak_ticks = 0;
    }
    if (rp->combat.sensor_shield_ticks > 0 && !waits) {
        int32_t prev = rp->combat.sensor_shield_ticks;
        rp->combat.sensor_shield_ticks -= slow_ticks;
        if (prev > OW_COMBAT_POWERUP_WARN_TICKS && rp->combat.sensor_shield_ticks <= OW_COMBAT_POWERUP_WARN_TICKS)
            combat_tell(sim, slot, 28401u); /* "TRACKER ENHANCEMENT FAILING" */
        if (rp->combat.sensor_shield_ticks < 0) rp->combat.sensor_shield_ticks = 0;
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
     * (0x954A00) and mission_sim_tick (0x433F70) keeps running players until
     * the queue finishes, so a player coasts to a stop after a win (the
     * original Mik01_route trace, ticks 1518-1547). Results are only set while
     * the mission is still running. */

    /* Retail 0x46E974 (mission.c:26366): while awaiting MP respawn (p[0x4630] != 0),
     * skip body_control_tick and bounds checks so the dead body does not fall through void. */
    if (sim->mission.multiplayer && sim->peers == NULL && !rp->alive &&
        rp->combat.respawn_ticks == 0 && rp->combat.respawn_wait_ms > 0) {
        rp->combat.anim_time_s += dt_s;
        return;
    }

    combat_sync_player_to_body(rp);
    if (rp->combat.body.carried != 0u) {
        rp->combat.body.carried = 0u;
        memcpy(rp->pos, rp->combat.body.carried_to, sizeof rp->pos);
        memcpy(rp->combat.body.angles, rp->combat.body.carried_ang, sizeof rp->combat.body.angles);
    }

    /* Somebody who falls to his death moves no more, but he still has his
     * hands: he aims, changes his weapon and fires until he is down. */
    keys    = ow_sim_resolve_actions(&rp->last_input);
    before  = ctx->prev_actions[slot];
    pressed = keys & ~before;
    ctx->prev_actions[slot] = combat_is_down(rp) ? 0u : keys;

    const int helpless = !rp->alive || rp->hp <= 0 || rp->combat.body.dead != 0u;
    const int32_t mouse_dx = rp->last_input.mouse_dx, mouse_dy = rp->last_input.mouse_dy;
    rp->last_input.mouse_dx = rp->last_input.mouse_dy = 0;
    if (is_local) sim->input.mouse_dx = sim->input.mouse_dy = 0;

    if (!helpless) {
        /* Another suit, and his remote mines */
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
    }
    /* The dead have them as well (0x43448B) */
    if (sim->peers == NULL) {
        combat_wings_key(sim, slot, keys, ow_mis_has_wings(&sim->mission));
        glides = rp->combat.body.glider_active;
    }
    shows = sp->radar_sig + (glides ? OW_COMBAT_GLIDER_SIG : 0);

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
    rp->combat.body.own_eyes = is_local && sim->camera.view == OW_VIEW_FIRST;
    ow_body_control_context body_ctx = {combat_body_hurt, combat_body_place, combat_body_sound, combat_body_burns, combat_body_loses,
                                        sim, slot, is_local && sim->input.scripted, &sim->crowd, sim->shot_left, helpless, 0, waits};
    const int held = rp->combat.body.held, was_wet = rp->combat.body.in_water;
    ow_ai_crowd_of_peers(sim);
    ow_body_control_tick(&rp->combat.body,
                         rp->pos,
                         &rp->jet_fuel,
                         sp->max_fuel,
                         (rp->jets_enabled && sp->has_jets) ? 1 : 0,
                         (rp->combat.anti_jump_burn_ticks > 0) ? 1 : 0,
                         keys,
                         mouse_dx,
                         mouse_dy,
                         is_local,
                         &sim->clock,
                         sim->has_dpc ? &sim->dpc : NULL,
                         sim->ramps.loaded ? &sim->ramps : NULL,
                         combat_body_rand15, sim, &body_ctx,
                         &bev);

    if (sim->peers != NULL) sim->shot_left = bev.left;
    if (is_local) combat_lantern(sim, rp->pos, (keys & ~before & OW_SIM_ACT_LIGHT) != 0u);
    if (bev.bubble) ow_fx_cloud_up(&sim->effects, bev.bubble_pos, 4, 0x20, OW_CLOUD_BUBBLES);
    if (sim->peers != NULL) ow_peers_carries(sim, slot);
    combat_sync_body_to_player(rp);
    sim->doors.asked_before[slot] = sim->doors.asked[slot];
    sim->doors.asked[slot] = 0u;
    shows = combat_shows(&rp->combat.body, shows, dt_ticks);

    if (is_local) {
        if (bev.quick_turn) sim->camera.rate = 6;
        ow_body_camera_place(&sim->camera, &rp->combat.body, bev.close_view, was_wet);
        sim->player.last_hf_hit     = bev.hf_hit;
        sim->player.last_hf_depth   = bev.hf_depth;
        sim->player.last_hf_push[0] = bev.hf_push[0];
        sim->player.last_hf_push[1] = bev.hf_push[1];
        sim->player.last_hf_push[2] = bev.hf_push[2];
        if (rp->combat.body.ground_z != OW_COL_NO_GROUND_Z) {
            sim->player.last_ground_z = rp->combat.body.ground_z;
        }
    }

    if (is_local && bev.idle_voice != 0) ow_sound_voice(sim, bev.idle_voice);
    if (is_local) combat_heard_standing(sim, slot);

    /* Exact 0x470EA4 player_world_bounds_check */
    {
        uint32_t bfl = ow_body_world_bounds_check(&rp->combat.body, rp->pos, sim->mission.bounds);
        if ((bfl & 1u) != 0u && sim->mission.multiplayer && sim->peers == NULL) {
            combat_drop_carried_objectives(sim, slot);
        }
        if ((bfl & 1u) != 0u && sim->peers != NULL) ow_peers_leaves(sim);
    }
    memcpy(rp->combat.body.figure, rp->pos, sizeof rp->combat.body.figure);
    rp->combat.body.pulled = 0u;

    /* 0x4715A7: whoever is there, dead or alive, takes what lies in reach */
    (void)ow_combat_pickup_check(sim, slot);
    ow_sim_player_area_tick(sim, rp->pos);
    if (is_local) ow_panel_route(sim);
    if (!waits && !combat_local_actions(sim, slot, keys, before, held, dt_ticks)) return; /* 0x471637 */
    if (sim->peers != NULL) ow_peers_hunts(sim, slot);

    combat_shows_on(&rp->combat, shows, dt_ticks);
    if (is_local)
        ow_panel_trail(sim, rp->combat.radar_sig);
    else if (rp->alive)
        ow_panel_actor(sim, rp->pos, rp->combat.radar_sig, rp->combat.team);

    combat_burns_fuel(sim, rp, slow_ticks);

    rp->combat.anim_time_s += dt_s;
    (void)dt_ms;
}

/* ---------------------------------------------------------------------------
 * Top-Level Stage 2 Combat Step & Read-Only State Accessor
 * --------------------------------------------------------------------------- */

/* The part of an update (0x433F70) that comes before the players: the time of
 * the pickups (0x46E01C), then the shots and the fires (0x4A9888). */
int ow_combat_step_world_pre(ow_sim *sim, uint32_t dt_ms)
{
    ow_combat_ctx *ctx;
    uint32_t i;

    if (sim == NULL || !sim->loaded) return 0;
    ctx = combat_ctx_get(sim);
    if (ctx == NULL) return 0;

    dt_ms    = combat_clamp_dt_ms(dt_ms);

    ctx->in_step = 1;

    /* 1. The pickups that come back (0x46E01C). In a mission for one they never do, whatever its file says: only a
     * network game turns that on (0x4356BD, 0x4357EC). */
    if (sim->peers != NULL) ow_peers_pickups(sim);
    for (i = 0u; i < sim->pickup_count && sim->mission.multiplayer && sim->peers == NULL; i++) {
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

    /* 2. Step the shots (0x4A9888) */
    combat_step_projectiles(sim, ctx, dt_ms);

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

    /* A client predicts its own live pilot. Other slots already follow
     * interpolated host snapshots; stepping them again also moves the
     * sound and cloud that use the last position when a pilot dies. */
    if (sim->peers != NULL) {
        const int own = sim->local_player_slot;
        combat_wings_key(sim, own, ow_sim_resolve_actions(&sim->players[own].last_input), sim->peers->set.wings);
        ow_peers_step(sim);
    }
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        if (sim->mp_client && ((int32_t)i != sim->local_player_slot || !sim->players[i].alive)) continue;
        if (sim->players[i].active) {
            sim->players[i].combat.flash = 0; /* 0x47188D */
            if (sim->peers != NULL) ow_peers_squeeze(sim, (int)i, 1);
            if (ow_peers_is_other(sim, (int)i))
                combat_step_other(sim, (int)i, dt_ticks);
            else
                combat_step_player(sim, ctx, (int)i, dt_ms, dt_ticks, dt_s);
            if (sim->peers != NULL) ow_peers_squeeze(sim, (int)i, 0);
        }
    }

    /* Step MP rulesets & respawns */
    if (sim->peers == NULL) ow_combat_mp_rules_step(sim, dt_ms);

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

#include "standalone/ow_sim.h"

#include "platform/ow_dik_map.h"
#include "standalone/ow_ai.h"
#include "standalone/ow_collide.h"
#include "standalone/ow_combat.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef OW_PI_F
#define OW_PI_F 3.14159265358979323846f
#endif

/* ---------------------------------------------------------------------------
 * Internal Helpers
 * --------------------------------------------------------------------------- */

static void copy_cstr(char *dst, size_t cap, const char *src)
{
    size_t len;
    if (dst == NULL || cap == 0u) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    len = strlen(src);
    if (len >= cap) len = cap - 1u;
    if (len > 0u) memcpy(dst, src, len);
    dst[len] = '\0';
}

static float norm_deg(float d)
{
    while (d >= 180.0f) d -= 360.0f;
    while (d < -180.0f) d += 360.0f;
    return d;
}

static void sha_u32(ow_sha256_ctx *ctx, uint32_t v)
{
    uint8_t b[4];
    b[0] = (uint8_t)(v & 0xFFu);
    b[1] = (uint8_t)((v >> 8u) & 0xFFu);
    b[2] = (uint8_t)((v >> 16u) & 0xFFu);
    b[3] = (uint8_t)((v >> 24u) & 0xFFu);
    ow_sha256_update(ctx, b, 4u);
}

static void sha_i32(ow_sha256_ctx *ctx, int32_t v)
{
    sha_u32(ctx, (uint32_t)v);
}

static void sha_u64(ow_sha256_ctx *ctx, uint64_t v)
{
    sha_u32(ctx, (uint32_t)(v & 0xFFFFFFFFu));
    sha_u32(ctx, (uint32_t)((v >> 32u) & 0xFFFFFFFFu));
}

static int32_t sim_dist_2d(const int32_t a[3], const int32_t b[3])
{
    double dx = (double)a[0] - (double)b[0];
    double dy = (double)a[1] - (double)b[1];
    return (int32_t)sqrt(dx * dx + dy * dy);
}

static int32_t sim_dist_3d(const int32_t a[3], const int32_t b[3])
{
    double dx = (double)a[0] - (double)b[0];
    double dy = (double)a[1] - (double)b[1];
    double dz = (double)a[2] - (double)b[2];
    return (int32_t)sqrt(dx * dx + dy * dy + dz * dz);
}

uint32_t ow_sim_next_rand(ow_sim *sim)
{
    uint32_t x;
    if (sim == NULL) return 0u;
    x = sim->rng_state;
    if (x == 0u) x = 0x6D2B79F5u;
    x ^= x << 13u;
    x ^= x >> 17u;
    x ^= x << 5u;
    sim->rng_state = x;
    return x;
}

static void sim_push_text(ow_sim *sim, const char *raw)
{
    char expanded[OW_MIS_STR_CAP];
    size_t out_i = 0u;
    const char *p = raw ? raw : "";

    while (*p != '\0' && out_i + 1u < sizeof(expanded)) {
        if (*p == '%' && p[1] >= '0' && p[1] <= '9') {
            uint32_t cidx = (uint32_t)(p[1] - '0');
            if (p[2] >= '0' && p[2] <= '9') {
                uint32_t two = cidx * 10u + (uint32_t)(p[2] - '0');
                if (two < OW_MIS_MAX_COUNTERS) {
                    cidx = two;
                    p++;
                }
            }
            if (cidx < OW_MIS_MAX_COUNTERS) {
                char num[24];
                int n = snprintf(num, sizeof(num), "%d", (int)sim->counters[cidx]);
                if (n > 0) {
                    size_t k;
                    for (k = 0u; k < (size_t)n && out_i + 1u < sizeof(expanded); k++) {
                        expanded[out_i++] = num[k];
                    }
                }
            }
            p += 2;
        } else {
            expanded[out_i++] = *p++;
        }
    }
    expanded[out_i] = '\0';

    if (sim->text_log_count < OW_SIM_TEXT_LOG_CAP) {
        copy_cstr(sim->text_log[sim->text_log_count++], sizeof(sim->text_log[0]), expanded);
    } else {
        uint32_t i;
        for (i = 1u; i < OW_SIM_TEXT_LOG_CAP; i++) {
            memcpy(sim->text_log[i - 1u], sim->text_log[i], sizeof(sim->text_log[0]));
        }
        copy_cstr(sim->text_log[OW_SIM_TEXT_LOG_CAP - 1u], sizeof(sim->text_log[0]), expanded);
    }
}

static void sim_push_audio(ow_sim *sim, int32_t clip_id)
{
    ow_sim_audio_event ev;
    if (sim->audio_queue_count < OW_SIM_AUDIO_QUEUE_CAP) {
        sim->audio_queue[sim->audio_queue_count++] = clip_id;
    }
    memset(&ev, 0, sizeof(ev));
    ev.kind        = OW_SFX_EVT_MISSION;
    ev.sfx_id      = clip_id;
    ev.positional  = 0;
    ev.vol_pct     = 100;
    ev.source_slot = -1;
    ow_sim_push_audio_event(sim, &ev);
}

/* ---------------------------------------------------------------------------
 * Trigger & Action Engine (exact semantics from src/hook/mission.c:1714-2139)
 * --------------------------------------------------------------------------- */

static void sim_fire_trigger(ow_sim *sim, uint32_t trig_idx, int depth);

static int sim_ev_ranged(int32_t want, int32_t got)
{
    if (want == got) return 1;
    if (want >= 1 && want <= 3 && got >= want && got <= 3) return 2;
    return 0;
}

static void sim_broadcast_event(ow_sim *sim, uint8_t kind,
                                int32_t ea, int32_t eb, int32_t ec, int32_t ed,
                                int depth)
{
    uint32_t t;
    if (depth > 8) return;

    for (t = 0u; t < sim->mission.trigger_count; t++) {
        const ow_mis_trigger *tr = &sim->mission.triggers[t];
        int match = 0;
        if (tr->kind != kind) continue;
        switch (kind) {
        case 0u: /* Model */
            if (ea == tr->params[0] && sim_ev_ranged(tr->params[1], eb)) match = 1;
            break;
        case 1u: /* Unit */
            if (ea == tr->params[0] && ec == tr->params[2] && ed == tr->params[3] &&
                sim_ev_ranged(tr->params[1], eb)) {
                match = 1;
            }
            break;
        case 2u: /* Destructible */
            if (ea == tr->params[0] && sim_ev_ranged(tr->params[2], ec)) {
                match = 1;
            }
            break;
        case 3u: /* Flag */
            if (ea == tr->params[0] && eb == tr->params[1]) match = 1;
            break;
        case 4u: /* Counter */
            if (ea == tr->params[0]) {
                if (tr->params[1] == 8 && ec == tr->params[2]) match = 1;
                else if (tr->params[1] == 9 && ec < tr->params[2]) match = 1;
                else if (tr->params[1] == 10 && ec > tr->params[2]) match = 1;
            }
            break;
        default:
            break;
        }
        if (match) {
            sim_fire_trigger(sim, t, depth + 1);
        }
    }
}

static void sim_run_action(ow_sim *sim, uint32_t act_idx, int depth)
{
    const ow_mis_action *a = &sim->mission.actions[act_idx];
    int32_t p0 = a->params[0];
    int32_t p1 = a->params[1];
    int32_t p2 = a->params[2];

    switch (a->kind) {
    case 0u: /* Multi-Media */
        if (p1 == 2) {
            /* Effect 0..18 */
            switch (p0) {
            case 0: sim->active_effects |= OW_EFF_NUKE; break;
            case 1:
                if (sim->has_dpc) {
                    uint32_t si;
                    for (si = 0u; si < sim->dpc.switch_count; si++) {
                        sim->dpc.switches[si].destroyed = 1;
                        if (sim->dpc.switches[si].child_count > 1u) {
                            ow_dpc_set_switch_state(&sim->dpc, si, 1u);
                        }
                    }
                }
                break;
            case 6: sim->active_effects |= OW_EFF_BOMBS; break;
            case 7:
                sim->active_effects |= OW_EFF_LIGHTNING;
                sim->active_effects &= ~OW_EFF_FORCE_FIELDS;
                break;
            case 8:
                sim->active_effects |= OW_EFF_FORCE_FIELDS;
                sim->active_effects &= ~OW_EFF_LIGHTNING;
                break;
            case 10:
                sim->player.ammo[2] = 0; /* take mines */
                break;
            case 11: sim->active_effects |= OW_EFF_COMETS; break;
            case 12:
                sim->active_effects |= OW_EFF_JETS_DISABLED;
                sim->player.jets_enabled = 0;
                break;
            default:
                break;
            }
        } else if (p1 == 1) {
            sim_push_audio(sim, p0);
        } else if (p0 >= 0 && p0 < (int32_t)OW_MIS_TEXT_LINE_COUNT) {
            sim_push_text(sim, sim->mission.text_lines[p0]);
        } else {
            char res_msg[64];
            snprintf(res_msg, sizeof(res_msg), "[RES#%d]", (int)(29990 + p0));
            sim_push_text(sim, res_msg);
        }
        break;

    case 1u: /* Model (ignored by original game) */
        break;

    case 2u: /* Unit */
        if (p0 >= 0 && (uint32_t)p0 < sim->unit_count) {
            ow_sim_unit *u = &sim->units[p0];
            switch (p1) {
            case 0: /* Initialize / activate */
                u->active = 1;
                u->alive  = 1;
                if (u->hp <= 0) u->hp = u->max_hp;
                sim_broadcast_event(sim, 1u, p0, 0, 0, 0, depth + 1);
                break;
            case 1: /* Eliminate / kill */
                u->alive  = 0;
                u->active = 0;
                u->hp     = 0;
                sim_broadcast_event(sim, 1u, p0, 3, 0, 0, depth + 1);
                break;
            case 2: /* Clear flag */
                if (p2 == 0) {
                    u->alive  = 0;
                    u->active = 0;
                    u->hp     = 0;
                    sim_broadcast_event(sim, 1u, p0, 3, 0, 0, depth + 1);
                } else if (p2 == 1) {
                    u->invulnerable = 0;
                } else if (p2 == 2) {
                    u->unarmed = 0;
                }
                break;
            case 3: /* Set flag */
                if (p2 == 1) u->invulnerable = 1;
                else if (p2 == 2) u->unarmed = 1;
                break;
            case 5: /* Issue supplies */
                if (u->is_player || p0 == sim->player.unit_index) {
                    if (p2 == 2600) sim->player.hp = sim->player.max_hp;
                    else if (p2 == 2610) sim->player.armor = sim->player.max_armor;
                    else if (p2 == 2500) sim->player.ammo[1] += 10;
                    else if (p2 == 2510) sim->player.ammo[2] += 10;
                    else if (p2 == 2520) sim->player.ammo[0] += 100;
                    else if (p2 == 2530) sim->player.ammo[3] += 10;
                }
                break;
            case 6: /* Unit joins player */
                u->side   = 0;
                u->active = 1;
                break;
            default:
                break;
            }
        }
        break;

    case 3u: /* Flag */
        if (p0 >= 0 && (uint32_t)p0 < OW_MIS_MAX_FLAGS) {
            if (p1 == 2) {
                sim->flags[p0] = 0u;
                sim_broadcast_event(sim, 3u, p0, 7, 0, 0, depth + 1);
            } else if (p1 == 3) {
                sim->flags[p0] = 1u;
                sim_broadcast_event(sim, 3u, p0, 6, 0, 0, depth + 1);
            }
        }
        break;

    case 4u: /* Counter */
        if (p0 >= 0 && (uint32_t)p0 < OW_MIS_MAX_COUNTERS) {
            if (p1 == 3) {
                sim->counters[p0] = p2;
            } else if (p1 == 4) {
                sim->counters[p0] += p2;
            }
            sim_broadcast_event(sim, 4u, p0, 8, sim->counters[p0], 0, depth + 1);
        }
        break;

    case 5u: /* Switch */
        if (sim->has_dpc) {
            uint32_t si;
            for (si = 0u; si < sim->dpc.switch_count; si++) {
                ow_dpc_switch *sw = &sim->dpc.switches[si];
                if ((int32_t)sw->special_id == p0 && (int32_t)sw->instance == p1) {
                    if (p2 >= 0 && p2 < (int32_t)sw->child_count) {
                        ow_dpc_set_switch_state(&sim->dpc, si, (uint8_t)p2);
                    }
                }
            }
        }
        break;

    case 6u: /* End Mission */
        if (p0 == 0) {
            if (sim->mission_result == OW_MISSION_RUNNING) {
                sim->mission_result = OW_MISSION_VICTORY;
                sim_push_text(sim, "MISSION COMPLETE");
            }
        } else if (p0 == 1) {
            if (sim->mission_result == OW_MISSION_RUNNING) {
                sim->mission_result = OW_MISSION_FAILED;
                sim_push_text(sim, "MISSION FAILED");
            }
        } else if (p0 == 2) {
            sim->bonus_count++;
        }
        break;

    case 7u: /* Start Countdown (minutes, seconds -> microseconds) */
        sim->countdown_remaining_us = ((int64_t)p0 * 60 + (int64_t)p1) * 1000000;
        sim->countdown_active = 1;
        break;

    default:
        break;
    }
}

static void sim_fire_trigger(ow_sim *sim, uint32_t trig_idx, int depth)
{
    uint32_t i;
    uint32_t ui;

    if (trig_idx >= sim->mission.trigger_count) {
        return;
    }
    sim->trigger_fired[trig_idx] = 1u;
    sim->trigger_fire_count[trig_idx]++;
    sim->total_triggers_fired++;

    for (i = 0u; i < sim->mission.action_count; i++) {
        if (sim->mission.actions[i].trigger_index == (int32_t)trig_idx) {
            sim_run_action(sim, i, depth);
        }
    }

    /* Activate unit orders waiting on this trigger (matching 0x41427C) */
    for (ui = 0u; ui < sim->unit_count; ui++) {
        const ow_mis_unit *mu = &sim->mission.units[ui];
        uint32_t oi;
        for (oi = 0u; oi < mu->order_count; oi++) {
            if (mu->orders[oi].trigger_index == (int32_t)trig_idx) {
                sim->units[ui].active_order = (int32_t)oi;
                sim->units[ui].route_step   = 0;
            }
        }
    }
}

/* ---------------------------------------------------------------------------
 * Terrain Contact & Physics
 * --------------------------------------------------------------------------- */

static void sim_apply_terrain_contact(ow_sim *sim, int32_t pos[3], float pos_frac[3],
                                      float vel[3], int32_t *grounded,
                                      int32_t *out_hf_hit, int32_t *out_hf_depth,
                                      int32_t out_hf_push[3], int32_t *out_ground_z)
{
    ow_col_player_params params;
    ow_col_player_result res;
    int32_t cur_yaw_ow   = (int32_t)llround((double)sim->player.yaw_deg * (4096.0 / 360.0));
    int32_t cur_pitch_ow = -(int32_t)llround((double)sim->player.pitch_deg * (4096.0 / 360.0));
    int32_t prev_yaw_ow  = (int32_t)llround((double)sim->player.prev_yaw_deg * (4096.0 / 360.0));
    int32_t prev_pitch_ow = -(int32_t)llround((double)sim->player.prev_pitch_deg * (4096.0 / 360.0));

    memset(&params, 0, sizeof(params));
    params.prev_pos[0]       = sim->player.prev_pos[0];
    params.prev_pos[1]       = sim->player.prev_pos[1];
    params.prev_pos[2]       = sim->player.prev_pos[2];
    params.prev_angles_ow[0] = prev_pitch_ow;
    params.prev_angles_ow[1] = 0;
    params.prev_angles_ow[2] = prev_yaw_ow;
    params.cur_angles_ow[0]  = cur_pitch_ow;
    params.cur_angles_ow[1]  = 0;
    params.cur_angles_ow[2]  = cur_yaw_ow;
    params.was_grounded      = (grounded != NULL && *grounded != 0) ? 1 : 0;
    params.glider_active     = sim->player.combat.glider_active ? 1 : 0;
    params.thrusting         = ((sim->prev_actions & OW_SIM_ACT_JUMP) != 0u) ? 1 : 0;
    params.forward_speed     = 0;
    params.max_walk_speed    = 0x200;

    ow_col_player_physics_step(sim->has_dpc ? &sim->dpc : NULL,
                               sim->ramps.loaded ? &sim->ramps : NULL,
                               pos, pos_frac, vel, &params, &res);

    if (grounded != NULL) *grounded = res.grounded;
    if (out_hf_hit != NULL) *out_hf_hit = res.hf_hit;
    if (out_hf_depth != NULL) *out_hf_depth = res.hf_depth;
    if (out_hf_push != NULL) {
        out_hf_push[0] = res.hf_push[0];
        out_hf_push[1] = res.hf_push[1];
        out_hf_push[2] = res.hf_push[2];
    }
    if (out_ground_z != NULL && res.ground_z != OW_COL_NO_GROUND_Z) {
        *out_ground_z = res.ground_z;
    }
}

static uint32_t sim_resolve_actions(const ow_sim_input *in)
{
    uint32_t acts = in->actions;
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

static void sim_spawn_player_projectile(ow_sim *sim, int secondary)
{
    uint32_t i;
    float yaw_r   = sim->player.yaw_deg * (OW_PI_F / 180.0f);
    float pitch_r = sim->player.pitch_deg * (OW_PI_F / 180.0f);
    float cp      = cosf(pitch_r);
    float speed   = secondary ? 2800.0f : 4200.0f;

    for (i = 0u; i < OW_SIM_MAX_PROJECTILES; i++) {
        if (!sim->projectiles[i].active) {
            ow_sim_projectile *pr = &sim->projectiles[i];
            memset(pr, 0, sizeof(*pr));
            pr->active     = 1;
            pr->owner_unit = sim->player.unit_index;
            pr->pos[0]     = sim->player.pos[0];
            pr->pos[1]     = sim->player.pos[1];
            pr->pos[2]     = sim->player.pos[2] + 64;
            pr->vel[0]     = sinf(yaw_r) * cp * speed;
            pr->vel[1]     = cosf(yaw_r) * cp * speed;
            pr->vel[2]     = sinf(pitch_r) * speed;
            pr->damage     = secondary ? 60 : 25;
            pr->ttl_ms     = 2500;
            sim->player.fire_cooldown_ms = secondary ? 450 : 140;
            if (secondary && sim->player.ammo[3] > 0) sim->player.ammo[3]--;
            else if (!secondary && sim->player.ammo[0] > 0) sim->player.ammo[0]--;
            break;
        }
    }
}

/* ---------------------------------------------------------------------------
 * Lifecycle & Mission Reset
 * --------------------------------------------------------------------------- */

void ow_sim_init(ow_sim *sim)
{
    if (sim == NULL) return;
    memset(sim, 0, sizeof(*sim));
    sim->player.unit_index = -1;
    sim->local_player_slot = 0;
    sim->mp_winner_slot    = -1;
    sim->cyball_carrier_slot = -1;
#if defined(OW_STAGE2_HAVE_COMBAT) && OW_STAGE2_HAVE_COMBAT
    sim->physics_mode = OW_SIM_PHYSICS_PARITY;
#else
    sim->physics_mode = OW_SIM_PHYSICS_LEGACY;
#endif
}

void ow_sim_destroy(ow_sim *sim)
{
    if (sim == NULL) return;
    ow_combat_shutdown(sim);
    ow_ai_shutdown(sim);
    if (sim->has_dpc) {
        ow_dpc_free(&sim->dpc);
        sim->has_dpc = 0;
    }
    memset(sim, 0, sizeof(*sim));
}

void ow_sim_reset(ow_sim *sim, uint32_t seed)
{
    uint32_t i;
    int player_found = 0;

    if (sim == NULL || !sim->loaded) return;

    sim->seed                   = seed;
    sim->rng_state              = (seed != 0u) ? seed : 0xA341316Cu;
    sim->tick                   = 0u;
    sim->sim_time_us            = 0u;
    sim->last_dt_ms             = OW_SIM_DEFAULT_DT_MS;
    sim->mission_result         = OW_MISSION_RUNNING;
    sim->bonus_count            = 0;
    sim->countdown_active       = (sim->mission.time_limit > 0) ? 1 : 0;
    sim->countdown_remaining_us = (int64_t)sim->mission.time_limit * 1000000;
    sim->active_effects         = 0u;
    sim->prev_actions           = 0u;
    sim->total_triggers_fired   = 0u;
    sim->text_log_count         = 0u;
    sim->audio_queue_count      = 0u;
    sim->audio_event_count      = 0u;
    sim->fx_event_count         = 0u;
    sim->mp_mode                = (uint8_t)((sim->mission.multiplayer &&
                                             sim->mission.game_type >= 0 &&
                                             sim->mission.game_type <= 5)
                                            ? sim->mission.game_type : 0);
    sim->mp_team_scores[0]      = 0;
    sim->mp_team_scores[1]      = 0;
    sim->mp_match_over          = 0;
    sim->mp_winner_slot         = -1;
    sim->cyball_active          = 0;
    sim->cyball_carrier_slot    = -1;
    memset(sim->players, 0, sizeof(sim->players));
    memset(sim->ctf_flags, 0, sizeof(sim->ctf_flags));
    sim->ctf_flags[0].team         = 0;
    sim->ctf_flags[0].carrier_slot = -1;
    sim->ctf_flags[1].team         = 1;
    sim->ctf_flags[1].carrier_slot = -1;

    memset(&sim->input, 0, sizeof(sim->input));
    memset(sim->flags, 0, sizeof(sim->flags));
    memset(sim->counters, 0, sizeof(sim->counters));
    memset(sim->trigger_fired, 0, sizeof(sim->trigger_fired));
    memset(sim->trigger_fire_count, 0, sizeof(sim->trigger_fire_count));
    memset(sim->projectiles, 0, sizeof(sim->projectiles));

    for (i = 0u; i < sim->mission.flag_count && i < OW_MIS_MAX_FLAGS; i++) {
        sim->flags[i] = sim->mission.flags[i].initial_value;
    }
    for (i = 0u; i < sim->mission.counter_count && i < OW_MIS_MAX_COUNTERS; i++) {
        sim->counters[i] = sim->mission.counters[i].initial_value;
    }

    /* Reset DPC switch states */
    if (sim->has_dpc) {
        for (i = 0u; i < sim->dpc.switch_count; i++) {
            ow_dpc_set_switch_state(&sim->dpc, i, sim->dpc.switches[i].initial_state);
            sim->dpc.switches[i].destroyed = 0;
        }
    }

    /* Initialize player defaults */
    memset(&sim->player, 0, sizeof(sim->player));
    sim->player.unit_index   = -1;
    sim->player.hp           = 100;
    sim->player.max_hp       = 100;
    sim->player.armor        = 100;
    sim->player.max_armor    = 100;
    sim->player.ammo[0]      = 300;
    sim->player.ammo[1]      = 12;
    sim->player.ammo[2]      = 8;
    sim->player.ammo[3]      = 10;
    sim->player.jets_enabled = 1;
    sim->player.jet_fuel     = 1000;
    sim->player.camera_mode  = OW_CAM_THIRD_PERSON;
    sim->player.combat.suit_class = (sim->mission.suit >= 0 && sim->mission.suit <= 4)
                                  ? sim->mission.suit : 1;
    sim->player.combat.locked_target_unit   = -1;
    sim->player.combat.locked_target_player = -1;
    sim->player.combat.carrying_flag_team   = -1;

    /* Populate units */
    sim->unit_count = sim->mission.unit_count;
    for (i = 0u; i < sim->unit_count; i++) {
        const ow_mis_unit *mu = &sim->mission.units[i];
        ow_sim_unit *u = &sim->units[i];
        uint32_t oi;
        memset(u, 0, sizeof(*u));
        copy_cstr(u->name, sizeof(u->name), mu->name);
        u->type_id      = mu->type_id;
        u->side         = mu->side;
        u->squad_size   = (mu->squad_size > 0u) ? mu->squad_size : 1u;
        u->flags        = mu->flags;
        u->active       = ((mu->flags & 0x01u) != 0u) ? 1 : 0;
        u->alive        = 1;
        u->invulnerable = ((mu->flags & 0x02u) != 0u) ? 1 : 0;
        u->unarmed      = ((mu->flags & 0x04u) != 0u) ? 1 : 0;
        u->is_player    = ((mu->flags & 0x20u) != 0u) ? 1 : 0;
        u->max_hp       = 100 * (int32_t)u->squad_size;
        u->hp           = ((mu->flags & 0x08u) != 0u) ? (u->max_hp / 3) : u->max_hp;
        u->pos[0]       = mu->world_pos[0];
        u->pos[1]       = mu->world_pos[1];
        u->pos[2]       = mu->world_pos[2];
        u->yaw_deg      = norm_deg((float)mu->angles[0]);
        u->active_order = -1;
        u->last_nav_hit = -1;
        u->formation    = mu->formation;
        u->target_unit  = -1;
        u->target_player = -1;
        for (oi = 0u; oi < mu->order_count; oi++) {
            if (mu->orders[oi].trigger_index < 0) {
                u->active_order = (int32_t)oi;
                break;
            }
        }
        if (u->is_player && !player_found) {
            player_found = 1;
            sim->player.unit_index = (int32_t)i;
            sim->player.pos[0]     = u->pos[0];
            sim->player.pos[1]     = u->pos[1];
            /* 0x472C72-0x472C7B: outwars.exe adds +0x60 (+96) feet clearance to .MIS spawn Z
             * for real DPC environments (synthetic tests with raw_data==NULL place Z directly). */
            sim->player.pos[2]     = u->pos[2] +
                ((sim->has_dpc && sim->dpc.raw_data != NULL) ? OW_COL_FEET_CLEARANCE : 0);
            sim->player.yaw_deg    = u->yaw_deg;
            /* .MIS angles[1] is Outwars pitch (+ = nose down, e.g. rag05 +30 deg);
             * standalone pitch_deg uses + = nose up. */
            sim->player.pitch_deg  = -norm_deg((float)mu->angles[1]);
        }
    }

    /* If mission had no player-flagged unit (e.g. MP maps with 0xAF1 spawns), place at first 0xAF1 */
    if (!player_found && sim->mission.object_count > 0u) {
        for (i = 0u; i < sim->mission.object_count; i++) {
            if (sim->mission.objects[i].type_id == 0xAF1) {
                sim->player.pos[0] = sim->mission.objects[i].world_pos[0];
                sim->player.pos[1] = sim->mission.objects[i].world_pos[1];
                sim->player.pos[2] = sim->mission.objects[i].world_pos[2] +
                    ((sim->has_dpc && sim->dpc.raw_data != NULL) ? OW_COL_FEET_CLEARANCE : 0);
                break;
            }
        }
    }

    /* Initialize previous-tick pose to exact spawn pose */
    sim->player.prev_pos[0]    = sim->player.pos[0];
    sim->player.prev_pos[1]    = sim->player.pos[1];
    sim->player.prev_pos[2]    = sim->player.pos[2];
    sim->player.prev_yaw_deg   = sim->player.yaw_deg;
    sim->player.prev_pitch_deg = sim->player.pitch_deg;

    /* Populate pickups */
    sim->pickup_count = sim->mission.pickup_count;
    for (i = 0u; i < sim->pickup_count; i++) {
        const ow_mis_pickup *mp = &sim->mission.pickups[i];
        ow_sim_pickup *pk = &sim->pickups[i];
        pk->item_id         = mp->item_id;
        pk->visible_range   = mp->visible_range;
        pk->collision_range = mp->collision_range;
        pk->pos[0]          = mp->world_pos[0];
        pk->pos[1]          = mp->world_pos[1];
        pk->pos[2]          = mp->world_pos[2];
        pk->active          = 1;
        pk->respawn_ms      = 0;
    }

    ow_sim_sync_local_player_to_slot(sim);
    ow_combat_reset(sim);
    ow_ai_reset(sim);
}

int ow_sim_load(ow_sim *sim, const char *mission_name,
                const ow_mis_mission *mis,
                ow_dpc_scene *dpc_move_in,
                const ow_ramps_world *ramps_opt,
                uint32_t seed)
{
    int32_t saved_physics_mode;
    if (sim == NULL || mis == NULL) {
        return -1;
    }
    saved_physics_mode = sim->physics_mode;
    ow_sim_destroy(sim);
    ow_sim_init(sim);
    sim->physics_mode = saved_physics_mode;

    sim->mission = *mis;
    copy_cstr(sim->mission_name, sizeof(sim->mission_name),
              (mission_name != NULL && mission_name[0] != '\0') ? mission_name : mis->title);

    if (dpc_move_in != NULL) {
        sim->dpc = *dpc_move_in;
        memset(dpc_move_in, 0, sizeof(*dpc_move_in));
        sim->has_dpc = 1;
    }
    if (ramps_opt != NULL) {
        sim->ramps = *ramps_opt;
    }
    sim->loaded = 1;
    (void)ow_combat_init(sim);
    (void)ow_ai_init(sim);
    ow_sim_reset(sim, seed);
    return 0;
}

void ow_sim_set_input(ow_sim *sim, const ow_sim_input *in)
{
    if (sim == NULL) return;
    if (in == NULL) {
        memset(&sim->input, 0, sizeof(sim->input));
    } else {
        sim->input = *in;
    }
}

/* ---------------------------------------------------------------------------
 * Combat / Destructible Event Helpers
 * --------------------------------------------------------------------------- */

void ow_sim_damage_unit(ow_sim *sim, uint32_t unit_idx, int32_t damage)
{
    ow_sim_unit *u;
    if (sim == NULL || !sim->loaded || unit_idx >= sim->unit_count || damage <= 0) {
        return;
    }
    u = &sim->units[unit_idx];
    if (!u->alive) {
        return;
    }
    if (u->invulnerable) {
        sim_broadcast_event(sim, 1u, (int32_t)unit_idx, 1, 0, 0, 0);
        return;
    }
    u->hp -= damage;
    if (u->hp <= 0) {
        u->hp     = 0;
        u->alive  = 0;
        u->active = 0;
        sim_broadcast_event(sim, 1u, (int32_t)unit_idx, 3, 0, 0, 0);
    } else {
        sim_broadcast_event(sim, 1u, (int32_t)unit_idx, 2, 0, 0, 0);
    }
}

void ow_sim_damage_destructible(ow_sim *sim, uint16_t special_id, int32_t damage, int destroy)
{
    int32_t ev = destroy ? 3 : ((damage > 0) ? 2 : 1);
    if (sim == NULL || !sim->loaded) {
        return;
    }
    if (sim->has_dpc && destroy) {
        uint32_t si;
        for (si = 0u; si < sim->dpc.switch_count; si++) {
            if (sim->dpc.switches[si].special_id == special_id) {
                sim->dpc.switches[si].destroyed = 1;
                if (sim->dpc.switches[si].child_count > 1u) {
                    ow_dpc_set_switch_state(&sim->dpc, si, 1u);
                }
            }
        }
    }
    sim_broadcast_event(sim, 2u, (int32_t)special_id, 0, ev, 0, 0);
}

/* ---------------------------------------------------------------------------
 * Single Fixed-Timestep Frame Tick (zero blocking loops!)
 * --------------------------------------------------------------------------- */

void ow_sim_step(ow_sim *sim, uint32_t dt_ms)
{
    float dt_s;
    uint32_t acts;
    uint32_t i;

    if (sim == NULL || !sim->loaded) {
        return;
    }
    if (dt_ms == 0u) {
        dt_ms = OW_SIM_DEFAULT_DT_MS;
    }
    if (dt_ms > 200u) {
        dt_ms = 200u;
    }
    sim->last_dt_ms = dt_ms;
    dt_s = (float)dt_ms * 0.001f;

    /* Advance deterministic mission clock */
    sim->tick++;
    sim->sim_time_us += (uint64_t)dt_ms * 1000u;
    if (sim->countdown_active) {
        sim->countdown_remaining_us -= (int64_t)dt_ms * 1000;
        if (sim->countdown_remaining_us < 0) {
            sim->countdown_remaining_us = 0;
        }
    }

    acts = sim_resolve_actions(&sim->input);

    /* Camera toggle on rising edge */
    if ((acts & OW_SIM_ACT_CAMERA_TOGGLE) != 0u && (sim->prev_actions & OW_SIM_ACT_CAMERA_TOGGLE) == 0u) {
        sim->player.camera_mode = (sim->player.camera_mode + 1) % 3;
    }
    sim->prev_actions = acts;

    /* Stage 2 thin dispatch hooks:
     * - When physics_mode == OW_SIM_PHYSICS_PARITY and Stage 2 combat is linked,
     *   ow_combat_step() returns 1 and owns player movement, weapons, projectiles,
     *   mines, napalm, pickups, and MP rules.
     * - When Stage 2 AI is linked, ow_ai_step() returns 1 and owns squad/turret AI,
     *   volume hazards, and destructibles.
     * - Any stubbed subsystem returns 0 and seamlessly falls back to legacy Phase 4 loops. */
    {
        int combat_handled = 0;
        int ai_handled = 0;

        if (sim->physics_mode == OW_SIM_PHYSICS_PARITY) {
            ow_sim_sync_local_player_to_slot(sim);
            combat_handled = ow_combat_step(sim, dt_ms);
            if (combat_handled) {
                ow_sim_sync_slot_to_local_player(sim);
            }
        }

        if (!combat_handled) {
    /* 1. Legacy Phase 4 player orientation & movement integration */
    if (sim->mission_result == OW_MISSION_RUNNING && sim->player.hp > 0) {
        float turn_speed = 110.0f; /* deg/sec for digital keys */
        float move_speed = 780.0f; /* world units/sec (~25.7/frame @ 33ms -> ~60s Mik01 walk) */
        float yaw_rad;
        float fwd_x, fwd_y, right_x, right_y;
        float wish_x = 0.0f, wish_y = 0.0f;
        int axis;

        if ((acts & OW_SIM_ACT_TURN_LEFT) != 0u)  sim->player.yaw_deg -= turn_speed * dt_s;
        if ((acts & OW_SIM_ACT_TURN_RIGHT) != 0u) sim->player.yaw_deg += turn_speed * dt_s;
        sim->player.yaw_deg   = norm_deg(sim->player.yaw_deg + sim->input.mouse_dx * 0.25f);
        sim->player.pitch_deg = sim->player.pitch_deg - sim->input.mouse_dy * 0.20f;
        if (sim->player.pitch_deg > 75.0f)  sim->player.pitch_deg = 75.0f;
        if (sim->player.pitch_deg < -75.0f) sim->player.pitch_deg = -75.0f;

        yaw_rad = sim->player.yaw_deg * (OW_PI_F / 180.0f);
        fwd_x   = sinf(yaw_rad);
        fwd_y   = cosf(yaw_rad);
        right_x = cosf(yaw_rad);
        right_y = -sinf(yaw_rad);

        if ((acts & OW_SIM_ACT_FORWARD) != 0u)      { wish_x += fwd_x;   wish_y += fwd_y; }
        if ((acts & OW_SIM_ACT_BACK) != 0u)         { wish_x -= fwd_x;   wish_y -= fwd_y; }
        if ((acts & OW_SIM_ACT_STRAFE_RIGHT) != 0u) { wish_x += right_x; wish_y += right_y; }
        if ((acts & OW_SIM_ACT_STRAFE_LEFT) != 0u)  { wish_x -= right_x; wish_y -= right_y; }

        {
            float wlen = sqrtf(wish_x * wish_x + wish_y * wish_y);
            if (wlen > 0.0001f) {
                wish_x /= wlen;
                wish_y /= wlen;
            }
        }
        sim->player.vel[0] = wish_x * move_speed;
        sim->player.vel[1] = wish_y * move_speed;

        /* Jump / Jetpack */
        if ((acts & OW_SIM_ACT_JUMP) != 0u) {
            if (sim->player.grounded) {
                sim->player.vel[2]   = 620.0f;
                sim->player.grounded = 0;
            } else if (sim->player.jets_enabled && sim->player.jet_fuel > 0) {
                sim->player.vel[2] += 1300.0f * dt_s;
                if (sim->player.vel[2] > 650.0f) sim->player.vel[2] = 650.0f;
                sim->player.jet_fuel -= (int32_t)(dt_ms / 2u);
                if (sim->player.jet_fuel < 0) sim->player.jet_fuel = 0;
            }
        } else if (sim->player.grounded && sim->player.jet_fuel < 1000) {
            sim->player.jet_fuel += (int32_t)(dt_ms / 4u);
            if (sim->player.jet_fuel > 1000) sim->player.jet_fuel = 1000;
        }

        /* Gravity */
        sim->player.vel[2] -= 1100.0f * dt_s;
        if (sim->player.vel[2] < -1600.0f) {
            sim->player.vel[2] = -1600.0f;
        }

        /* Save pre-step pose for swept two-point opcode-8 collision (0x4E82E4) */
        sim->player.prev_pos[0]    = sim->player.pos[0];
        sim->player.prev_pos[1]    = sim->player.pos[1];
        sim->player.prev_pos[2]    = sim->player.pos[2];
        sim->player.prev_yaw_deg   = sim->player.yaw_deg;
        sim->player.prev_pitch_deg = sim->player.pitch_deg;

        /* Deterministic fractional-accumulator integer world stepping */
        for (axis = 0; axis < 3; axis++) {
            float delta = sim->player.vel[axis] * dt_s + sim->player.pos_frac[axis];
            int32_t step = (int32_t)truncf(delta);
            sim->player.pos[axis]     += step;
            sim->player.pos_frac[axis] = delta - (float)step;
        }

        /* Terrain contact (exact Phase 2 hierarchy_collide + raycast + ramps) */
        sim_apply_terrain_contact(sim,
                                  sim->player.pos,
                                  sim->player.pos_frac,
                                  sim->player.vel,
                                  &sim->player.grounded,
                                  &sim->player.last_hf_hit,
                                  &sim->player.last_hf_depth,
                                  sim->player.last_hf_push,
                                  &sim->player.last_ground_z);

        /* Enforce mission bounds (N/+Y, S/-Y, E/+X, W/-X, Top/+Z, Bottom/-Z in file units * 32) */
        {
            int32_t b_north  = sim->mission.bounds[0].value * 32;
            int32_t b_south  = sim->mission.bounds[1].value * 32;
            int32_t b_east   = sim->mission.bounds[2].value * 32;
            int32_t b_west   = sim->mission.bounds[3].value * 32;
            int32_t b_top    = sim->mission.bounds[4].value * 32;
            int32_t b_bottom = sim->mission.bounds[5].value * 32;
            int killed = 0;
            if (b_north > b_south) {
                if (sim->player.pos[1] > b_north) {
                    if (sim->mission.bounds[0].type == 2u) killed = 1;
                    else sim->player.pos[1] = b_north;
                }
                if (sim->player.pos[1] < b_south) {
                    if (sim->mission.bounds[1].type == 2u) killed = 1;
                    else sim->player.pos[1] = b_south;
                }
            }
            if (b_east > b_west) {
                if (sim->player.pos[0] > b_east) {
                    if (sim->mission.bounds[2].type == 2u) killed = 1;
                    else sim->player.pos[0] = b_east;
                }
                if (sim->player.pos[0] < b_west) {
                    if (sim->mission.bounds[3].type == 2u) killed = 1;
                    else sim->player.pos[0] = b_west;
                }
            }
            if (b_top > b_bottom) {
                if (sim->player.pos[2] > b_top) sim->player.pos[2] = b_top;
                if (sim->player.pos[2] < b_bottom) {
                    if (sim->mission.bounds[5].type == 2u) killed = 1;
                    else sim->player.pos[2] = b_bottom;
                }
            }
            if (killed) {
                sim->player.hp = 0;
                if (sim->mission_result == OW_MISSION_RUNNING) {
                    sim->mission_result = OW_MISSION_FAILED;
                }
            }
        }

        /* Mirror player position back into the player's unit slot */
        if (sim->player.unit_index >= 0 && (uint32_t)sim->player.unit_index < sim->unit_count) {
            ow_sim_unit *pu = &sim->units[sim->player.unit_index];
            pu->pos[0]  = sim->player.pos[0];
            pu->pos[1]  = sim->player.pos[1];
            pu->pos[2]  = sim->player.pos[2];
            pu->yaw_deg = sim->player.yaw_deg;
            pu->hp      = sim->player.hp;
        }

        /* Weapons firing */
        if (sim->player.fire_cooldown_ms > 0) {
            sim->player.fire_cooldown_ms -= (int32_t)dt_ms;
            if (sim->player.fire_cooldown_ms < 0) sim->player.fire_cooldown_ms = 0;
        }
        if (sim->player.fire_cooldown_ms == 0) {
            if ((acts & OW_SIM_ACT_FIRE_PRIMARY) != 0u) {
                sim_spawn_player_projectile(sim, 0);
            } else if ((acts & OW_SIM_ACT_FIRE_SECONDARY) != 0u) {
                sim_spawn_player_projectile(sim, 1);
            }
        }

        /* Clear one-shot mouse deltas after consuming them */
        sim->input.mouse_dx = 0.0f;
        sim->input.mouse_dy = 0.0f;
    }
        } /* !combat_handled (player step) */

    /* 2. Step AI units (Stage 2 AI hook with legacy Phase 4 fallback) */
    ai_handled = ow_ai_step(sim, dt_ms);
    if (!ai_handled) {
    for (i = 0u; i < sim->unit_count; i++) {
        ow_sim_unit *u = &sim->units[i];
        const ow_mis_unit *mu = &sim->mission.units[i];
        const ow_mis_unit_order *ord;
        int32_t target_nav = -1;

        if (!u->active || !u->alive || u->is_player || (int32_t)i == sim->player.unit_index) {
            continue;
        }
        if (u->active_order < 0 || (uint32_t)u->active_order >= mu->order_count) {
            continue;
        }
        ord = &mu->orders[u->active_order];

        if (ord->command == 7u) { /* Exit Db */
            u->active = 0;
            continue;
        }
        if (ord->command == 5u || ord->command == 6u) { /* Hold / Freeze */
            continue;
        }
        if (ord->target == 2u) {
            target_nav = ord->params[1];
        } else if (ord->target == 3u) {
            int32_t rlen = ord->params[0];
            if (rlen > 8) rlen = 8;
            if (rlen > 0) {
                if (u->route_step >= rlen) u->route_step = 0;
                target_nav = ord->params[1 + u->route_step];
            }
        }

        if (target_nav >= 0 && (uint32_t)target_nav < sim->mission.nav_count) {
            const ow_mis_nav_point *np = &sim->mission.nav_points[target_nav];
            double dx = (double)np->world_pos[0] - (double)u->pos[0];
            double dy = (double)np->world_pos[1] - (double)u->pos[1];
            double dz = (double)np->world_pos[2] - (double)u->pos[2];
            double dist = sqrt(dx * dx + dy * dy + dz * dz);
            double acc = (double)(np->acceptance_radius > 0 ? np->acceptance_radius : 10) * 32.0;
            double ai_speed = 420.0 * (double)dt_s;

            if (dist <= acc) {
                if (ord->target == 3u) {
                    u->route_step++;
                }
            } else if (dist > 1.0) {
                u->pos[0] += (int32_t)(dx / dist * ai_speed);
                u->pos[1] += (int32_t)(dy / dist * ai_speed);
                u->pos[2] += (int32_t)(dz / dist * ai_speed);
                u->yaw_deg = (float)(atan2(dx, dy) * (180.0 / 3.14159265358979323846));
            }
        }
    }
    } /* !ai_handled */

    if (!combat_handled) {
    /* 3. Legacy Phase 4 projectiles & pickups */
    for (i = 0u; i < OW_SIM_MAX_PROJECTILES; i++) {
        ow_sim_projectile *pr = &sim->projectiles[i];
        uint32_t ui;
        int axis;
        if (!pr->active) continue;
        pr->ttl_ms -= (int32_t)dt_ms;
        if (pr->ttl_ms <= 0) {
            pr->active = 0;
            continue;
        }
        for (axis = 0; axis < 3; axis++) {
            float delta = pr->vel[axis] * dt_s + pr->pos_frac[axis];
            int32_t step = (int32_t)truncf(delta);
            pr->pos[axis]     += step;
            pr->pos_frac[axis] = delta - (float)step;
        }
        for (ui = 0u; ui < sim->unit_count; ui++) {
            ow_sim_unit *u = &sim->units[ui];
            if ((int32_t)ui == pr->owner_unit || !u->active || !u->alive) continue;
            if (sim_dist_3d(pr->pos, u->pos) < 320) {
                pr->active = 0;
                ow_sim_damage_unit(sim, ui, pr->damage);
                break;
            }
        }
    }

    /* 4. Step pickups */
    for (i = 0u; i < sim->pickup_count; i++) {
        ow_sim_pickup *pk = &sim->pickups[i];
        int32_t radius;
        if (!pk->active) {
            if ((sim->mission.game_options & 0x04u) != 0u && pk->respawn_ms > 0) {
                pk->respawn_ms -= (int32_t)dt_ms;
                if (pk->respawn_ms <= 0) {
                    pk->active = 1;
                    pk->respawn_ms = 0;
                }
            }
            continue;
        }
        radius = (pk->collision_range > 0) ? (pk->collision_range * 32) : 256;
        if (radius < 256) radius = 256;
        if (sim_dist_2d(sim->player.pos, pk->pos) <= radius) {
            pk->active = 0;
            pk->respawn_ms = 15000;
            switch (pk->item_id) {
            case 2600:
                sim->player.hp += 35;
                if (sim->player.hp > sim->player.max_hp) sim->player.hp = sim->player.max_hp;
                break;
            case 2610:
                sim->player.armor += 35;
                if (sim->player.armor > sim->player.max_armor) sim->player.armor = sim->player.max_armor;
                break;
            case 2500: sim->player.ammo[1] += 6; break;
            case 2510: sim->player.ammo[2] += 4; break;
            case 2520: sim->player.ammo[0] += 60; break;
            case 2530: sim->player.ammo[3] += 4; break;
            case 2630: sim->player.cloak_ms = 15000; break;
            default: break;
            }
        }
    }
    ow_sim_sync_local_player_to_slot(sim);
    } /* !combat_handled (projectiles + pickups) */
    } /* Stage 2 dispatch block */

    /* 5. Evaluate Time, Nav-Point, Volume, and Random triggers */
    for (i = 0u; i < sim->mission.trigger_count; i++) {
        const ow_mis_trigger *tr = &sim->mission.triggers[i];

        if (tr->kind == 5u) { /* Time trigger (fires once) */
            if (sim->trigger_fired[i]) continue;
            if (tr->params[2] == 1) {
                /* Countdown clock */
                int64_t target_us = ((int64_t)tr->params[0] * 60 + (int64_t)tr->params[1]) * 1000000;
                if (sim->countdown_active && sim->countdown_remaining_us <= target_us) {
                    sim_fire_trigger(sim, i, 0);
                }
            } else {
                /* Mission elapsed clock */
                uint64_t target_us = ((uint64_t)(tr->params[0] >= 0 ? tr->params[0] : 0) * 60u +
                                      (uint64_t)(tr->params[1] >= 0 ? tr->params[1] : 0)) * 1000000u;
                if (sim->sim_time_us >= target_us) {
                    sim_fire_trigger(sim, i, 0);
                }
            }
        } else if (tr->kind == 1u && tr->params[1] == 4) {
            /* Unit reaches nav point */
            int32_t uidx = tr->params[0];
            int32_t nidx = tr->params[2];
            if (!sim->trigger_fired[i] &&
                uidx >= 0 && (uint32_t)uidx < sim->unit_count &&
                nidx >= 0 && (uint32_t)nidx < sim->mission.nav_count) {
                const ow_sim_unit *u = &sim->units[uidx];
                const ow_mis_nav_point *np = &sim->mission.nav_points[nidx];
                if (u->active && u->alive) {
                    int32_t acc = (np->acceptance_radius > 0 ? np->acceptance_radius : 10) * 32;
                    if (acc < 320) acc = 320;
                    if (sim_dist_2d(u->pos, np->world_pos) <= acc) {
                        sim->units[uidx].last_nav_hit = nidx;
                        sim_fire_trigger(sim, i, 0);
                    }
                }
            }
        } else if (tr->kind == 1u && tr->params[1] == 5) {
            /* Unit touches volume */
            int32_t uidx = tr->params[0];
            if (!sim->trigger_fired[i] && sim->has_dpc &&
                uidx >= 0 && (uint32_t)uidx < sim->unit_count) {
                const ow_sim_unit *u = &sim->units[uidx];
                uint32_t vi;
                if (u->active && u->alive) {
                    if (sim->dpc.raw_data != NULL) {
                        ow_col_point_query_result pq;
                        ow_col_world_point_query(&sim->dpc, u->pos, &pq);
                        for (vi = 0u; vi < pq.count; vi++) {
                            if ((int32_t)(uint16_t)pq.tags[vi] == tr->params[2] &&
                                (int32_t)(uint16_t)pq.subs[vi] == tr->params[3]) {
                                sim_fire_trigger(sim, i, 0);
                                break;
                            }
                        }
                    } else {
                        for (vi = 0u; vi < sim->dpc.volume_count; vi++) {
                            const ow_dpc_volume *vol = &sim->dpc.volumes[vi];
                            if ((int32_t)vol->special_id == tr->params[2] &&
                                (int32_t)vol->instance == tr->params[3] &&
                                ow_dpc_volume_contains(vol, u->pos)) {
                                sim_fire_trigger(sim, i, 0);
                                break;
                            }
                        }
                    }
                }
            }
        } else if (tr->kind == 6u) {
            /* Random percentage chance */
            if (!sim->trigger_fired[i] && tr->params[0] > 0) {
                if ((int32_t)(ow_sim_next_rand(sim) % 100u) < tr->params[0]) {
                    sim_fire_trigger(sim, i, 0);
                }
            }
        }
    }
}

uint32_t ow_sim_drain_audio_cues(ow_sim *sim, int32_t *out_ids, uint32_t max_ids)
{
    uint32_t n;
    if (sim == NULL || out_ids == NULL || max_ids == 0u) return 0u;
    n = (sim->audio_queue_count < max_ids) ? sim->audio_queue_count : max_ids;
    if (n > 0u) {
        memcpy(out_ids, sim->audio_queue, (size_t)n * sizeof(int32_t));
        if (n < sim->audio_queue_count) {
            memmove(sim->audio_queue, sim->audio_queue + n,
                    (size_t)(sim->audio_queue_count - n) * sizeof(int32_t));
        }
        sim->audio_queue_count -= n;
    }
    return n;
}

void ow_sim_set_physics_mode(ow_sim *sim, int32_t mode)
{
    if (sim == NULL) return;
    sim->physics_mode = (mode == OW_SIM_PHYSICS_PARITY)
                      ? OW_SIM_PHYSICS_PARITY : OW_SIM_PHYSICS_LEGACY;
}

int32_t ow_sim_get_physics_mode(const ow_sim *sim)
{
    return (sim != NULL) ? sim->physics_mode : OW_SIM_PHYSICS_LEGACY;
}

void ow_sim_set_player_input(ow_sim *sim, int32_t player_slot, const ow_sim_input *in)
{
    if (sim == NULL || player_slot < 0 || (uint32_t)player_slot >= OW_SIM_MAX_PLAYERS) {
        return;
    }
    if (in == NULL) {
        memset(&sim->players[player_slot].last_input, 0, sizeof(ow_sim_input));
    } else {
        sim->players[player_slot].last_input = *in;
    }
    if (player_slot == sim->local_player_slot) {
        ow_sim_set_input(sim, in);
    }
}

void ow_sim_sync_local_player_to_slot(ow_sim *sim)
{
    ow_sim_remote_player *rp;
    int32_t slot;
    if (sim == NULL) return;
    slot = sim->local_player_slot;
    if (slot < 0 || (uint32_t)slot >= OW_SIM_MAX_PLAYERS) slot = 0;
    rp = &sim->players[slot];
    rp->active           = 1;
    rp->alive            = (sim->player.hp > 0) ? 1 : 0;
    rp->pos[0]           = sim->player.pos[0];
    rp->pos[1]           = sim->player.pos[1];
    rp->pos[2]           = sim->player.pos[2];
    rp->pos_frac[0]      = sim->player.pos_frac[0];
    rp->pos_frac[1]      = sim->player.pos_frac[1];
    rp->pos_frac[2]      = sim->player.pos_frac[2];
    rp->vel[0]           = sim->player.vel[0];
    rp->vel[1]           = sim->player.vel[1];
    rp->vel[2]           = sim->player.vel[2];
    rp->yaw_deg          = sim->player.yaw_deg;
    rp->pitch_deg        = sim->player.pitch_deg;
    rp->roll_deg         = sim->player.roll_deg;
    rp->hp               = sim->player.hp;
    rp->max_hp           = sim->player.max_hp;
    rp->armor            = sim->player.armor;
    rp->max_armor        = sim->player.max_armor;
    rp->grounded         = sim->player.grounded;
    rp->jets_enabled     = sim->player.jets_enabled;
    rp->jet_fuel         = sim->player.jet_fuel;
    rp->fire_cooldown_ms = sim->player.fire_cooldown_ms;
    rp->last_input       = sim->input;
    rp->combat           = sim->player.combat;
}

void ow_sim_sync_slot_to_local_player(ow_sim *sim)
{
    const ow_sim_remote_player *rp;
    int32_t slot;
    if (sim == NULL) return;
    slot = sim->local_player_slot;
    if (slot < 0 || (uint32_t)slot >= OW_SIM_MAX_PLAYERS) slot = 0;
    rp = &sim->players[slot];
    if (!rp->active) return;
    sim->player.pos[0]           = rp->pos[0];
    sim->player.pos[1]           = rp->pos[1];
    sim->player.pos[2]           = rp->pos[2];
    sim->player.pos_frac[0]      = rp->pos_frac[0];
    sim->player.pos_frac[1]      = rp->pos_frac[1];
    sim->player.pos_frac[2]      = rp->pos_frac[2];
    sim->player.vel[0]           = rp->vel[0];
    sim->player.vel[1]           = rp->vel[1];
    sim->player.vel[2]           = rp->vel[2];
    sim->player.yaw_deg          = rp->yaw_deg;
    sim->player.pitch_deg        = rp->pitch_deg;
    sim->player.roll_deg         = rp->roll_deg;
    sim->player.hp               = rp->hp;
    sim->player.max_hp           = rp->max_hp;
    sim->player.armor            = rp->armor;
    sim->player.max_armor        = rp->max_armor;
    sim->player.grounded         = rp->grounded;
    sim->player.jets_enabled     = rp->jets_enabled;
    sim->player.jet_fuel         = rp->jet_fuel;
    sim->player.fire_cooldown_ms = rp->fire_cooldown_ms;
    sim->player.combat           = rp->combat;
}

void ow_sim_broadcast_trigger_event(ow_sim *sim, uint8_t kind,
                                    int32_t ea, int32_t eb, int32_t ec, int32_t ed)
{
    if (sim == NULL || !sim->loaded) return;
    sim_broadcast_event(sim, kind, ea, eb, ec, ed, 0);
}

void ow_sim_push_text_message(ow_sim *sim, const char *msg)
{
    if (sim == NULL || msg == NULL) return;
    sim_push_text(sim, msg);
}

void ow_sim_push_audio_event(ow_sim *sim, const ow_sim_audio_event *ev)
{
    if (sim == NULL || ev == NULL) return;
    if (sim->audio_event_count < OW_SIM_MAX_AUDIO_EVENTS) {
        sim->audio_events[sim->audio_event_count++] = *ev;
    } else {
        memmove(&sim->audio_events[0], &sim->audio_events[1],
                (OW_SIM_MAX_AUDIO_EVENTS - 1u) * sizeof(ow_sim_audio_event));
        sim->audio_events[OW_SIM_MAX_AUDIO_EVENTS - 1u] = *ev;
    }
}

uint32_t ow_sim_drain_audio_events(ow_sim *sim, ow_sim_audio_event *out_evs, uint32_t max_evs)
{
    uint32_t n;
    if (sim == NULL || out_evs == NULL || max_evs == 0u) return 0u;
    n = (sim->audio_event_count < max_evs) ? sim->audio_event_count : max_evs;
    if (n > 0u) {
        memcpy(out_evs, sim->audio_events, (size_t)n * sizeof(ow_sim_audio_event));
        if (n < sim->audio_event_count) {
            memmove(sim->audio_events, sim->audio_events + n,
                    (size_t)(sim->audio_event_count - n) * sizeof(ow_sim_audio_event));
        }
        sim->audio_event_count -= n;
    }
    return n;
}

void ow_sim_push_fx_event(ow_sim *sim, const ow_sim_fx_event *ev)
{
    if (sim == NULL || ev == NULL) return;
    if (sim->fx_event_count < OW_SIM_MAX_FX_EVENTS) {
        sim->fx_events[sim->fx_event_count++] = *ev;
    } else {
        memmove(&sim->fx_events[0], &sim->fx_events[1],
                (OW_SIM_MAX_FX_EVENTS - 1u) * sizeof(ow_sim_fx_event));
        sim->fx_events[OW_SIM_MAX_FX_EVENTS - 1u] = *ev;
    }
}

uint32_t ow_sim_drain_fx_events(ow_sim *sim, ow_sim_fx_event *out_evs, uint32_t max_evs)
{
    uint32_t n;
    if (sim == NULL || out_evs == NULL || max_evs == 0u) return 0u;
    n = (sim->fx_event_count < max_evs) ? sim->fx_event_count : max_evs;
    if (n > 0u) {
        memcpy(out_evs, sim->fx_events, (size_t)n * sizeof(ow_sim_fx_event));
        if (n < sim->fx_event_count) {
            memmove(sim->fx_events, sim->fx_events + n,
                    (size_t)(sim->fx_event_count - n) * sizeof(ow_sim_fx_event));
        }
        sim->fx_event_count -= n;
    }
    return n;
}

/* ---------------------------------------------------------------------------
 * Camera & Deterministic State Hashing / JSON Snapshot
 * --------------------------------------------------------------------------- */

void ow_sim_get_camera(const ow_sim *sim, float eye[3], float target[3], float up[3])
{
    float yaw_r, pitch_r, cp, fx, fy, fz;
    float px, py, pz;

    up[0] = 0.0f; up[1] = 0.0f; up[2] = 1.0f;
    if (sim == NULL) {
        eye[0] = eye[1] = eye[2] = 0.0f;
        target[0] = 0.0f; target[1] = 100.0f; target[2] = 0.0f;
        return;
    }

    px = (float)sim->player.pos[0];
    py = (float)sim->player.pos[1];
    pz = (float)sim->player.pos[2];

    yaw_r   = sim->player.yaw_deg * (OW_PI_F / 180.0f);
    pitch_r = sim->player.pitch_deg * (OW_PI_F / 180.0f);
    cp      = cosf(pitch_r);
    fx      = sinf(yaw_r) * cp;
    fy      = cosf(yaw_r) * cp;
    fz      = sinf(pitch_r);

    if (sim->player.camera_mode == OW_CAM_FIRST_PERSON) {
        eye[0] = px;
        eye[1] = py;
        eye[2] = pz + 128.0f;
        target[0] = eye[0] + fx * 1000.0f;
        target[1] = eye[1] + fy * 1000.0f;
        target[2] = eye[2] + fz * 1000.0f;
    } else if (sim->player.camera_mode == OW_CAM_FREE) {
        eye[0] = px - fx * 900.0f;
        eye[1] = py - fy * 900.0f;
        eye[2] = pz + 600.0f;
        target[0] = px;
        target[1] = py;
        target[2] = pz + 96.0f;
    } else {
        /* Classic Outwars 3rd-person over-shoulder chase camera */
        eye[0] = px - fx * 380.0f;
        eye[1] = py - fy * 380.0f;
        eye[2] = pz + 210.0f - fz * 120.0f;
        target[0] = px + fx * 640.0f;
        target[1] = py + fy * 640.0f;
        target[2] = pz + 110.0f + fz * 320.0f;
    }
}

void ow_sim_compute_state_hash(const ow_sim *sim, char out_hex[OW_SHA256_HEX_SIZE])
{
    ow_sha256_ctx ctx;
    uint8_t digest[OW_SHA256_DIGEST_SIZE];
    uint32_t i;

    if (out_hex == NULL) return;
    ow_sha256_init(&ctx);
    if (sim != NULL) {
        sha_u64(&ctx, sim->tick);
        sha_u64(&ctx, sim->sim_time_us);
        sha_u32(&ctx, sim->seed);
        sha_u32(&ctx, sim->rng_state);
        sha_i32(&ctx, sim->mission_result);
        sha_i32(&ctx, sim->bonus_count);
        sha_i32(&ctx, sim->countdown_active);
        sha_u64(&ctx, (uint64_t)sim->countdown_remaining_us);
        sha_u32(&ctx, sim->active_effects);

        sha_i32(&ctx, sim->player.pos[0]);
        sha_i32(&ctx, sim->player.pos[1]);
        sha_i32(&ctx, sim->player.pos[2]);
        sha_i32(&ctx, (int32_t)lroundf(sim->player.yaw_deg * 100.0f));
        sha_i32(&ctx, (int32_t)lroundf(sim->player.pitch_deg * 100.0f));
        sha_i32(&ctx, sim->player.hp);
        sha_i32(&ctx, sim->player.armor);
        sha_i32(&ctx, sim->player.grounded);
        sha_i32(&ctx, sim->player.jets_enabled);

        ow_sha256_update(&ctx, sim->flags, OW_MIS_MAX_FLAGS);
        for (i = 0u; i < OW_MIS_MAX_COUNTERS; i++) sha_i32(&ctx, sim->counters[i]);
        ow_sha256_update(&ctx, sim->trigger_fired, OW_MIS_MAX_TRIGGERS);
        for (i = 0u; i < OW_MIS_MAX_TRIGGERS; i++) sha_u32(&ctx, sim->trigger_fire_count[i]);

        sha_u32(&ctx, sim->unit_count);
        for (i = 0u; i < sim->unit_count; i++) {
            const ow_sim_unit *u = &sim->units[i];
            sha_i32(&ctx, u->active);
            sha_i32(&ctx, u->alive);
            sha_i32(&ctx, u->hp);
            sha_i32(&ctx, u->pos[0]);
            sha_i32(&ctx, u->pos[1]);
            sha_i32(&ctx, u->pos[2]);
        }
        sha_u32(&ctx, sim->pickup_count);
        for (i = 0u; i < sim->pickup_count; i++) {
            sha_i32(&ctx, sim->pickups[i].active);
        }
        if (sim->has_dpc) {
            sha_u32(&ctx, sim->dpc.switch_count);
            for (i = 0u; i < sim->dpc.switch_count; i++) {
                sha_u32(&ctx, (uint32_t)sim->dpc.switches[i].state);
                sha_i32(&ctx, sim->dpc.switches[i].destroyed);
            }
        }
        if (sim->physics_mode == OW_SIM_PHYSICS_PARITY) {
            sha_i32(&ctx, sim->physics_mode);
            sha_u32(&ctx, (uint32_t)sim->mp_mode);
            sha_i32(&ctx, sim->player.combat.suit_class);
            sha_i32(&ctx, sim->player.combat.active_weapon_slot);
            sha_i32(&ctx, sim->player.combat.glider_active);
            sha_i32(&ctx, sim->player.jet_fuel);
            sha_i32(&ctx, sim->mp_team_scores[0]);
            sha_i32(&ctx, sim->mp_team_scores[1]);
        }
    }
    ow_sha256_final(&ctx, digest);
    ow_sha256_to_hex(digest, out_hex);
}

/* Safe bounded JSON writer helper */
typedef struct jw {
    char  *buf;
    size_t cap;
    size_t pos;
    int    overflow;
} jw;

static void jw_raw(jw *w, const char *s)
{
    size_t n = strlen(s);
    if (w->pos + n >= w->cap) {
        w->overflow = 1;
        return;
    }
    memcpy(w->buf + w->pos, s, n);
    w->pos += n;
    w->buf[w->pos] = '\0';
}

static void jw_str(jw *w, const char *s)
{
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    jw_raw(w, "\"");
    while (*p != '\0' && !w->overflow) {
        unsigned char c = *p++;
        char tmp[8];
        if (c == '"') jw_raw(w, "\\\"");
        else if (c == '\\') jw_raw(w, "\\\\");
        else if (c == '\n') jw_raw(w, "\\n");
        else if (c == '\r') jw_raw(w, "\\r");
        else if (c == '\t') jw_raw(w, "\\t");
        else if (c < 0x20u) {
            snprintf(tmp, sizeof(tmp), "\\u%04x", (unsigned)c);
            jw_raw(w, tmp);
        } else {
            tmp[0] = (char)c;
            tmp[1] = '\0';
            jw_raw(w, tmp);
        }
    }
    jw_raw(w, "\"");
}

int ow_sim_serialize_state_json(const ow_sim *sim, char *out_buf, size_t out_cap)
{
    jw w;
    char hash[OW_SHA256_HEX_SIZE];
    char tmp[512];
    uint32_t i;
    int first;

    if (sim == NULL || out_buf == NULL || out_cap < 32u) {
        return -1;
    }
    w.buf = out_buf;
    w.cap = out_cap;
    w.pos = 0u;
    w.overflow = 0;
    out_buf[0] = '\0';

    ow_sim_compute_state_hash(sim, hash);

    jw_raw(&w, "{\"loaded\":");
    jw_raw(&w, sim->loaded ? "true" : "false");
    jw_raw(&w, ",\"mission\":");
    jw_str(&w, sim->mission_name);
    snprintf(tmp, sizeof(tmp),
             ",\"tick\":%" PRIu64 ",\"sim_time_ms\":%" PRIu64 ",\"seed\":%u,\"mission_result\":%d,"
             "\"victory\":%s,\"countdown_active\":%s,\"countdown_ms\":%" PRId64 ",\"state_hash\":\"%s\",",
             sim->tick,
             sim->sim_time_us / 1000u,
             (unsigned)sim->seed,
             (int)sim->mission_result,
             (sim->mission_result == OW_MISSION_VICTORY) ? "true" : "false",
             sim->countdown_active ? "true" : "false",
             sim->countdown_remaining_us / 1000,
             hash);
    jw_raw(&w, tmp);

    /* Player */
    snprintf(tmp, sizeof(tmp),
             "\"player\":{\"unit_index\":%d,\"pos\":[%d,%d,%d],\"vel\":[%.2f,%.2f,%.2f],"
             "\"angles\":[%.2f,%.2f,%.2f],\"hp\":%d,\"armor\":%d,\"grounded\":%s,"
             "\"jets_enabled\":%s,\"camera_mode\":%d,\"last_hf_hit\":%s,\"last_hf_depth\":%d,"
             "\"last_hf_push\":[%d,%d,%d],\"last_ground_z\":%d,"
             "\"suit_class\":%d,\"active_weapon_slot\":%d,\"jet_fuel\":%d,\"glider_active\":%s},",
             (int)sim->player.unit_index,
             (int)sim->player.pos[0], (int)sim->player.pos[1], (int)sim->player.pos[2],
             (double)sim->player.vel[0], (double)sim->player.vel[1], (double)sim->player.vel[2],
             (double)sim->player.yaw_deg, (double)sim->player.pitch_deg, (double)sim->player.roll_deg,
             (int)sim->player.hp, (int)sim->player.armor,
             sim->player.grounded ? "true" : "false",
             sim->player.jets_enabled ? "true" : "false",
             (int)sim->player.camera_mode,
             sim->player.last_hf_hit ? "true" : "false",
             (int)sim->player.last_hf_depth,
             (int)sim->player.last_hf_push[0], (int)sim->player.last_hf_push[1], (int)sim->player.last_hf_push[2],
             (int)sim->player.last_ground_z,
             (int)sim->player.combat.suit_class,
             (int)sim->player.combat.active_weapon_slot,
             (int)sim->player.jet_fuel,
             sim->player.combat.glider_active ? "true" : "false");
    jw_raw(&w, tmp);

    /* Flags */
    jw_raw(&w, "\"flags\":[");
    for (i = 0u; i < sim->mission.flag_count; i++) {
        if (i > 0u) jw_raw(&w, ",");
        snprintf(tmp, sizeof(tmp), "%u", (unsigned)sim->flags[i]);
        jw_raw(&w, tmp);
    }
    jw_raw(&w, "],\"counters\":[");
    for (i = 0u; i < sim->mission.counter_count; i++) {
        if (i > 0u) jw_raw(&w, ",");
        snprintf(tmp, sizeof(tmp), "%d", (int)sim->counters[i]);
        jw_raw(&w, tmp);
    }

    /* Fired triggers */
    jw_raw(&w, "],\"fired_triggers\":[");
    first = 1;
    for (i = 0u; i < sim->mission.trigger_count; i++) {
        if (sim->trigger_fired[i]) {
            if (!first) jw_raw(&w, ",");
            first = 0;
            snprintf(tmp, sizeof(tmp), "{\"index\":%u,\"label\":", (unsigned)i);
            jw_raw(&w, tmp);
            jw_str(&w, sim->mission.triggers[i].label);
            snprintf(tmp, sizeof(tmp), ",\"count\":%u}", (unsigned)sim->trigger_fire_count[i]);
            jw_raw(&w, tmp);
        }
    }

    /* Units */
    jw_raw(&w, "],\"units\":[");
    for (i = 0u; i < sim->unit_count; i++) {
        const ow_sim_unit *u = &sim->units[i];
        if (i > 0u) jw_raw(&w, ",");
        snprintf(tmp, sizeof(tmp), "{\"index\":%u,\"name\":", (unsigned)i);
        jw_raw(&w, tmp);
        jw_str(&w, u->name);
        snprintf(tmp, sizeof(tmp),
                 ",\"side\":%d,\"active\":%s,\"alive\":%s,\"hp\":%d,\"pos\":[%d,%d,%d]}",
                 (int)u->side,
                 u->active ? "true" : "false",
                 u->alive ? "true" : "false",
                 (int)u->hp,
                 (int)u->pos[0], (int)u->pos[1], (int)u->pos[2]);
        jw_raw(&w, tmp);
    }

    /* Text log */
    jw_raw(&w, "],\"text_log\":[");
    for (i = 0u; i < sim->text_log_count; i++) {
        if (i > 0u) jw_raw(&w, ",");
        jw_str(&w, sim->text_log[i]);
    }
    jw_raw(&w, "]}");

    return w.overflow ? -1 : (int)w.pos;
}

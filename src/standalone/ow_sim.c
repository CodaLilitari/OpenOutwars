#include "standalone/ow_sim.h"

#include "platform/ow_dik_map.h"
#include "standalone/ow_ai.h"
#include "standalone/ow_collide.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_mission_core.h"
#include "standalone/ow_units_core.h"

#include <inttypes.h>
#include <limits.h>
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

static int32_t sim_sat_add_i32(int32_t a, int32_t b)
{
    int64_t sum = (int64_t)a + (int64_t)b;
    if (sum > (int64_t)INT32_MAX) return INT32_MAX;
    if (sum < (int64_t)INT32_MIN) return INT32_MIN;
    return (int32_t)sum;
}

static int32_t sim_scale_i32_x32_clamp(int32_t v)
{
    int64_t scaled = (int64_t)v * 32;
    if (scaled > (int64_t)INT32_MAX) return INT32_MAX;
    if (scaled < (int64_t)INT32_MIN) return INT32_MIN;
    return (int32_t)scaled;
}

static int32_t sim_clamp_f32_to_i32(float v)
{
    if (!isfinite(v)) return 0;
    if (v >= 2147483520.0f) return INT32_MAX;
    if (v <= -2147483648.0f) return INT32_MIN;
    return (int32_t)v;
}

static int32_t sim_dist_2d(const int32_t a[3], const int32_t b[3])
{
    double dx = (double)a[0] - (double)b[0];
    double dy = (double)a[1] - (double)b[1];
    double d  = sqrt(dx * dx + dy * dy);
    if (!isfinite(d) || d >= (double)INT32_MAX) return INT32_MAX;
    return (int32_t)d;
}

static int32_t sim_dist_3d(const int32_t a[3], const int32_t b[3])
{
    double dx = (double)a[0] - (double)b[0];
    double dy = (double)a[1] - (double)b[1];
    double dz = (double)a[2] - (double)b[2];
    double d  = sqrt(dx * dx + dy * dy + dz * dz);
    if (!isfinite(d) || d >= (double)INT32_MAX) return INT32_MAX;
    return (int32_t)d;
}

/* The game's rand() (Watcom CRT, 0x4C65D9): seed = seed * 0x41C64E6D +
 * 0x3039, result (seed >> 16) & 0x7FFF. The seed is rng_state, which a
 * trace replay sets to the recorded state at the start of each tick. */
uint32_t ow_sim_next_rand(ow_sim *sim)
{
    if (sim == NULL) return 0u;
    sim->rng_state = sim->rng_state * 0x41C64E6Du + 0x3039u;
    return (sim->rng_state >> 16) & 0x7FFFu;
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

    /* player_hud_message_push (0x4740E4) drops what would be the ninth line
     * to wait, and one that is the same as the last of them. */
    if (sim->text_log_count >= sim->text_gone + 8u ||
        (sim->text_log_count > sim->text_gone && strcmp(sim->text_log[sim->text_log_count - 1u], expanded) == 0)) {
        return;
    }
    if (sim->text_log_count < OW_SIM_TEXT_LOG_CAP) {
        copy_cstr(sim->text_log[sim->text_log_count++], sizeof(sim->text_log[0]), expanded);
    } else {
        uint32_t i;
        for (i = 1u; i < OW_SIM_TEXT_LOG_CAP; i++) {
            memcpy(sim->text_log[i - 1u], sim->text_log[i], sizeof(sim->text_log[0]));
        }
        copy_cstr(sim->text_log[OW_SIM_TEXT_LOG_CAP - 1u], sizeof(sim->text_log[0]), expanded);
        if (sim->text_gone > 0u) sim->text_gone--;
    }
}

/* local_hud_refresh (0x474354): the first line on the screen makes room for
 * the next one after 240 ticks. */
static void sim_text_tick(ow_sim *sim)
{
    if (sim->text_gone >= sim->text_log_count) return;
    sim->text_ticks += sim->clock.dt_ticks;
    if (sim->text_ticks > 240) {
        sim->text_ticks = 0;
        sim->text_gone++;
    }
}

/* ---------------------------------------------------------------------------
 * Trigger & Action Engine (exact semantics from src/hook/mission.c:1714-2139)
 * --------------------------------------------------------------------------- */

static void sim_fire_trigger(ow_sim *sim, uint32_t trig_idx, int depth);
static void sim_build_player_areas(ow_sim *sim);

static void sim_broadcast_event(ow_sim *sim, uint8_t kind,
                                int32_t ea, int32_t eb, int32_t ec, int32_t ed,
                                int depth)
{
    uint32_t t;
    ow_mission_trig_pkt ev;
    if (depth > 8) return;

    ev.kind = kind;
    ev.a    = ea;
    ev.b    = eb;
    ev.c    = ec;
    ev.d    = ed;

    for (t = 0u; t < sim->mission.trigger_count; t++) {
        const ow_mis_trigger *tr = &sim->mission.triggers[t];
        ow_mission_trig_pkt tp;
        if (tr->kind != kind) continue;
        tp.kind = tr->kind;
        tp.a    = tr->params[0];
        tp.b    = tr->params[1];
        tp.c    = tr->params[2];
        tp.d    = (tr->kind == 5u && sim->trigger_fired[t]) ? 1 : tr->params[3];
        if (ow_mission_trigger_match(&tp, &ev) != 0) {
            sim_fire_trigger(sim, t, depth + 1);
        }
    }
}

static void sim_kill_unit(ow_sim *sim, uint32_t unit_idx);

/* unit_activate (0x4143E0): the whole squad, unhurt, at the place and with
 * the order that the mission gave it. No event comes of it. A unit flagged
 * as the striker is left as it is (0x48546F), and so is a player's without a
 * squad, which has no record there. */
static void sim_activate_unit(ow_sim *sim, uint32_t unit_idx)
{
    const ow_mis_unit *mu = &sim->mission.units[unit_idx];
    ow_sim_unit *u = &sim->units[unit_idx];
    if ((mu->flags & 0x10u) != 0u) return;
    if ((u->is_player || (int32_t)unit_idx == sim->player.unit_index) && u->wingman_count <= 0) return;
    u->active = 1;
    u->alive  = 1;
    u->hp     = u->max_hp;
    memcpy(u->pos, mu->world_pos, sizeof u->pos);
    u->pos_frac[0] = u->pos_frac[1] = u->pos_frac[2] = 0.0f;
    u->active_order    = mu->order_count > 0u ? 0 : -1;
    u->route_step      = 0;
    u->arrived_members = 0;
    u->target_unit     = -1;
    u->target_player   = -1;
    ow_ai_activate(sim, unit_idx);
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
            ow_script_effect(sim, p0);
        } else if (p1 == 1) {
            ow_sound_voice(sim, p0);
        } else if (p0 >= 0 && p0 < (int32_t)OW_MIS_TEXT_LINE_COUNT) {
            sim_push_text(sim, sim->mission.text_lines[p0]);
        } else if (p0 >= (int32_t)OW_MIS_TEXT_LINE_COUNT) {
            ow_sim_push_text_resource(sim, (uint32_t)(29990 + p0));
        }
        break;

    case 1u: /* Model (ignored by original game) */
        break;

    case 2u: /* Unit */
        if (p0 >= 0 && (uint32_t)p0 < sim->unit_count) {
            ow_sim_unit *u = &sim->units[p0];
            switch (p1) {
            case 0: /* Initialize / activate */
                sim_activate_unit(sim, (uint32_t)p0);
                break;
            case 1: /* Eliminate / kill */
                sim_kill_unit(sim, (uint32_t)p0);
                break;
            case 2: /* Clear flag */
                if (p2 == 0) { /* 0x485488: no more active means dead */
                    sim_kill_unit(sim, (uint32_t)p0);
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
            case 5: { /* Issue supplies: to every player, whichever unit it names (0x474830) */
                int slot;
                for (slot = 0; slot < (int)OW_SIM_MAX_PLAYERS; slot++)
                    if (sim->players[slot].active) (void)ow_combat_give_item(sim, slot, p2);
                break;
            }
            case 6: /* Unit joins player */
                ow_ai_join_player(sim, (uint32_t)p0);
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
                sim->counters[p0] = sim_sat_add_i32(sim->counters[p0], p2);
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

    case 6u: /* End Mission (0x4857B9). The first one counts. */
        if (p0 == 2) {
            sim->bonus_count++;
        } else if ((p0 == 0 || p0 == 1) && !sim->script_ended) {
            const char *text = ow_pe_string_table_get(sim->res_strings, p0 == 0 ? 0x6E91u : 0x6E92u);
            sim->script_ended = 1;
            if (sim->peers != NULL) {
                ow_peers_script_ends(sim, p0 == 0);
                break;
            }
            sim_push_text(sim, text != NULL ? text : p0 == 0 ? "MISSION COMPLETE" : "MISSION FAILED");
            ow_sim_ends(sim, p0 == 0 ? OW_MISSION_VICTORY : OW_MISSION_FAILED, OW_SIM_SCRIPT_END_TICKS);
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

    {
        /* events posted from inside an action (a structure destroyed by
         * effect 1, say) keep counting against the depth limit */
        int32_t saved_depth = sim->trigger_depth;
        sim->trigger_depth = depth;
        for (i = 0u; i < sim->mission.action_count; i++) {
            if (sim->mission.actions[i].trigger_index == (int32_t)trig_idx) {
                sim_run_action(sim, i, depth);
            }
        }
        sim->trigger_depth = saved_depth;
    }

    /* orders_on_trigger (0x41427C): a unit with two orders or more takes
     * the last order waiting on this trigger; its step starts again only
     * when the order changes */
    for (ui = 0u; ui < sim->unit_count; ui++) {
        const ow_mis_unit *mu = &sim->mission.units[ui];
        uint32_t oi;
        if (mu->order_count < 2u) continue;
        for (oi = mu->order_count; oi-- > 0u;) {
            if (mu->orders[oi].trigger_index == (int32_t)trig_idx) {
                if (sim->units[ui].active_order != (int32_t)oi) {
                    sim->units[ui].active_order = (int32_t)oi;
                    sim->units[ui].route_step   = 0;
                    sim->units[ui].arrived_members = 0;
                }
                break;
            }
        }
    }
}

/* ---------------------------------------------------------------------------
 * Core Player Body Fallback Helper (when ow_combat is stubbed)
 * --------------------------------------------------------------------------- */

static int32_t sim_body_rand15(void *user)
{
    return (int32_t)(ow_sim_next_rand((ow_sim *)user) & 0x7FFFu);
}

typedef struct sim_key {
    uint8_t  key;
    uint64_t acts;
} sim_key;

/* The original's keys (0x527CAC). The views have theirs in sim_view_key, and the squad's menu its
 * letters in sim_squad_letters. */
static const sim_key KEYS[] = {
    {OW_DIK_UP, OW_SIM_STICK_UP},                 {OW_DIK_NUMPAD8, OW_SIM_STICK_UP},
    {OW_DIK_DOWN, OW_SIM_STICK_DOWN},             {OW_DIK_NUMPAD2, OW_SIM_STICK_DOWN},
    {OW_DIK_LEFT, OW_SIM_ACT_TURN_LEFT | OW_SIM_ACT_BANK_LEFT},
    {OW_DIK_NUMPAD4, OW_SIM_ACT_TURN_LEFT | OW_SIM_ACT_BANK_LEFT},
    {OW_DIK_RIGHT, OW_SIM_ACT_TURN_RIGHT | OW_SIM_ACT_BANK_RIGHT},
    {OW_DIK_NUMPAD6, OW_SIM_ACT_TURN_RIGHT | OW_SIM_ACT_BANK_RIGHT},
    {OW_DIK_END, OW_SIM_ACT_STRAFE_LEFT | OW_SIM_ACT_ROLL_LEFT},
    {OW_DIK_NUMPAD1, OW_SIM_ACT_STRAFE_LEFT | OW_SIM_ACT_ROLL_LEFT},
    {OW_DIK_NEXT, OW_SIM_ACT_STRAFE_RIGHT | OW_SIM_ACT_ROLL_RIGHT},
    {OW_DIK_NUMPAD3, OW_SIM_ACT_STRAFE_RIGHT | OW_SIM_ACT_ROLL_RIGHT},
    {OW_DIK_SPACE, OW_SIM_ACT_JUMP},              {OW_DIK_NUMPAD5, OW_SIM_ACT_JUMP},
    {OW_DIK_LSHIFT, OW_SIM_ACT_CROUCH},           {OW_DIK_RSHIFT, OW_SIM_ACT_CROUCH},
    {OW_DIK_G, OW_SIM_ACT_GLIDER},                {OW_DIK_SLASH, OW_SIM_ACT_QUICK_TURN},
    {OW_DIK_LCONTROL, OW_SIM_ACT_FIRE_PRIMARY},   {OW_DIK_RCONTROL, OW_SIM_ACT_FIRE_PRIMARY},
    {OW_DIK_PERIOD, OW_SIM_ACT_WEAP_NEXT},        {OW_DIK_DELETE, OW_SIM_ACT_WEAP_NEXT},
    {OW_DIK_COMMA, OW_SIM_ACT_WEAP_PREV},         {OW_DIK_INSERT, OW_SIM_ACT_WEAP_PREV},
    {OW_DIK_1, OW_SIM_ACT_WEAPON(0)},             {OW_DIK_2, OW_SIM_ACT_WEAPON(1)},
    {OW_DIK_3, OW_SIM_ACT_WEAPON(2)},             {OW_DIK_4, OW_SIM_ACT_WEAPON(3)},
    {OW_DIK_5, OW_SIM_ACT_WEAPON(4)},             {OW_DIK_6, OW_SIM_ACT_WEAPON(5)},
    {OW_DIK_7, OW_SIM_ACT_FIRE_WEAPON(0)},        {OW_DIK_8, OW_SIM_ACT_FIRE_WEAPON(1)},
    {OW_DIK_9, OW_SIM_ACT_FIRE_WEAPON(2)},        {OW_DIK_0, OW_SIM_ACT_FIRE_WEAPON(3)},
    {OW_DIK_MINUS, OW_SIM_ACT_FIRE_WEAPON(4)},    {OW_DIK_EQUALS, OW_SIM_ACT_FIRE_WEAPON(5)},
    {OW_DIK_RETURN, OW_SIM_ACT_LOCK},             {OW_DIK_NUMPADENTER, OW_SIM_ACT_LOCK},
    {OW_DIK_BACK, OW_SIM_ACT_UNLOCK},             {OW_DIK_MULTIPLY, OW_SIM_ACT_UNLOCK},
    {OW_DIK_E, OW_SIM_ACT_AIM_CENTER},            {OW_DIK_TAB, OW_SIM_ACT_AIM_ONLY},
    {OW_DIK_CAPITAL, OW_SIM_ACT_AIM_TOGGLE},      {OW_DIK_C, OW_SIM_ACT_SQUAD_MENU},
    {OW_DIK_L, OW_SIM_ACT_LIGHT},                 {OW_DIK_X, OW_SIM_ACT_REMOTE_DET} /* which is ours */
};

/* W, A, S and D are the original's to aim. With a mouse nobody needs them for that, and he walks
 * with them unless somebody wants it as it was. */
static const sim_key LETTERS[2][4] = {
    {{OW_DIK_W, OW_SIM_STICK_UP}, {OW_DIK_S, OW_SIM_STICK_DOWN}, {OW_DIK_A, OW_SIM_STICK_LEFT}, {OW_DIK_D, OW_SIM_STICK_RIGHT}},
    {{OW_DIK_W, OW_SIM_ACT_AIM_UP}, {OW_DIK_S, OW_SIM_ACT_AIM_DOWN},
     {OW_DIK_A, OW_SIM_ACT_AIM_LEFT}, {OW_DIK_D, OW_SIM_ACT_AIM_RIGHT}}};

uint64_t ow_sim_resolve_actions(const ow_sim_input *in)
{
    const sim_key *letters;
    uint64_t acts;
    size_t k;
    if (!in) return 0u;
    acts    = in->actions;
    letters = LETTERS[in->letters_aim != 0];
    for (k = 0u; k < sizeof KEYS / sizeof KEYS[0] && in->has_dik; k++)
        if (in->dik_keys[KEYS[k].key] & 0x80u) acts |= KEYS[k].acts;
    for (k = 0u; k < 4u && in->has_dik; k++)
        if (in->dik_keys[letters[k].key] & 0x80u) acts |= letters[k].acts;
    return acts;
}

int32_t ow_sim_sensor_percent(const ow_sim *sim)
{
    const int32_t percent = (int32_t)sim->mission.atmo_raw.sensor_degradation;
    return percent > 0 ? percent : 100;
}

/* The player's commands to his squad: the letter of each in the menu, as the
 * lines of the menu have it, and what the squad is told */
static const struct {
    uint64_t act;
    uint8_t  key, command;
} SQUAD_COMMANDS[6] = {
    {OW_SIM_ACT_SQUAD_ATTACK, OW_DIK_A, OW_ORD_ATTACK},     {OW_SIM_ACT_SQUAD_HUNT, OW_DIK_E, OW_ORD_HUNT},
    {OW_SIM_ACT_SQUAD_REJOIN, OW_DIK_R, OW_ORD_ESCORT},     {OW_SIM_ACT_SQUAD_HOLD, OW_DIK_H, OW_ORD_HOLD},
    {OW_SIM_ACT_SQUAD_WITHDRAW, OW_DIK_W, OW_ORD_FLEE},     {OW_SIM_ACT_SQUAD_FIRE, OW_DIK_F, OW_SQUAD_FIRE}};

/* mission_hotkeys_poll (0x46E714). While the menu is open a letter that goes
 * down chooses, and until it is let go it does nothing else. One that was down
 * before goes on with what it did, as the original's do not have to: there
 * nobody walks with these. */
static void sim_squad_letters(ow_sim *sim)
{
    ow_sim_input *in = &sim->input;
    int k;
    for (k = 0; k < 6; k++) {
        const uint8_t bit = (uint8_t)(1u << k), key = SQUAD_COMMANDS[k].key;
        const int down = in->has_dik && (in->dik_keys[key] & 0x80u) != 0u;
        if (!down) {
            sim->squad_keys &= (uint8_t)~bit;
            sim->squad_taken &= (uint8_t)~bit;
            continue;
        }
        if (sim->squad_menu && (sim->squad_keys & bit) == 0u) {
            in->actions |= SQUAD_COMMANDS[k].act;
            sim->squad_taken |= bit;
        }
        sim->squad_keys |= bit;
        if (sim->squad_taken & bit) in->dik_keys[key] = 0u;
    }
}

/* 0x46D183: along with Alt a digit is no weapon but something to shout at the others (0x4DD0DC). */
static void sim_taunt_digits(ow_sim *sim)
{
    ow_sim_input *in = &sim->input;
    const int alt = in->has_dik && ((in->dik_keys[OW_DIK_LMENU] | in->dik_keys[OW_DIK_RMENU]) & 0x80u) != 0u;
    int k;
    for (k = 0; k < OW_PEER_TAUNTS; k++) {
        uint8_t *key = &in->dik_keys[OW_DIK_1 + k];
        const uint32_t bit = 1u << k;
        if (!alt || (*key & 0x80u) == 0u || sim->peers == NULL) {
            if (!in->has_dik || (*key & 0x80u) == 0u) sim->taunt_keys &= ~bit;
            continue;
        }
        if ((sim->taunt_keys & bit) == 0u) ow_peers_taunts(sim, (k + 1) % OW_PEER_TAUNTS);
        sim->taunt_keys |= bit;
        *key = 0u;
    }
}

/* The third part of player_local_actions_tick (0x46F084): the menu opens and
 * closes, but not in a network game, and a command closes it. */
static void sim_squad_commands(ow_sim *sim, uint64_t acts, uint64_t before)
{
    const uint64_t fresh = acts & ~before;
    int k;
    if (sim->mission.multiplayer) return;
    if (fresh & OW_SIM_ACT_SQUAD_MENU) sim->squad_menu = !sim->squad_menu;
    for (k = 0; k < 6; k++)
        if (fresh & SQUAD_COMMANDS[k].act) {
            sim->squad_menu = 0;
            (void)ow_ai_squad_command(sim, SQUAD_COMMANDS[k].command);
        }
}

/* Which key for the views is down (0x49 to 0x4F), as the reference card has
 * them: F3 the next view, F4 the one before, and F5 to F9 for one each. The
 * action, of touch screens and agents, is the key of the next one, and after the
 * last one that of the first. */
static int sim_view_key(const ow_sim *sim, uint64_t acts)
{
    static const uint8_t keys[7] = {OW_DIK_F4, OW_DIK_F3, OW_DIK_F5, OW_DIK_F6, OW_DIK_F7, OW_DIK_F8, OW_DIK_F9};
    const ow_body_camera *cam = &sim->camera;
    int k;
    for (k = 0; k < 7 && sim->input.has_dik; k++)
        if (sim->input.dik_keys[keys[k]] & 0x80u) return k;
    if ((acts & OW_SIM_ACT_CAMERA_TOGGLE) == 0u) return OW_VIEW_KEY_NONE;
    k = (cam->view == OW_VIEW_CLOSE ? cam->outside : cam->view) - OW_VIEW_FIRST;
    return OW_VIEW_KEY_FIRST + (k + 1) % 5;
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
            pr->pos[2]     = sim_sat_add_i32(sim->player.pos[2], 64);
            pr->move.vel[0] = sinf(yaw_r) * cp * speed;
            pr->move.vel[1] = cosf(yaw_r) * cp * speed;
            pr->move.vel[2] = sinf(pitch_r) * speed;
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
    sim->physics_mode = OW_SIM_PHYSICS_PARITY;
    ow_body_frame_clock_reset(&sim->clock);
}

void ow_sim_destroy(ow_sim *sim)
{
    if (sim == NULL) return;
    ow_peers_end(sim);
    ow_combat_shutdown(sim);
    ow_ai_shutdown(sim);
    ow_picture_reset(sim);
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
    ow_peers_end(sim);

    sim->seed                   = seed;
    sim->rng_state              = seed; /* srand(seed) */
    sim->tick                   = 0u;
    sim->sim_time_us            = 0u;
    sim->last_dt_ms             = OW_SIM_DEFAULT_DT_MS;
    ow_body_frame_clock_reset(&sim->clock);
    sim->clock_exact            = 0;
    sim->mission_result         = OW_MISSION_RUNNING;
    sim->end_count              = 0;
    sim->script_ended           = 0;
    sim->ended                  = OW_MISSION_RUNNING;
    sim->bonus_count            = 0;
    sim->countdown_active       = (sim->mission.time_limit > 0) ? 1 : 0;
    sim->countdown_remaining_us = (int64_t)sim->mission.time_limit * 1000000;
    sim->active_effects         = 0u;
    sim->prev_actions           = 0u;
    sim->squad_menu             = 0;
    sim->squad_keys             = sim->squad_taken = 0u;
    sim->taunt_keys             = 0u;
    sim->total_triggers_fired   = 0u;
    sim->trigger_depth          = 0;
    sim->text_log_count         = 0u;
    sim->text_gone              = 0u;
    sim->text_ticks             = 0;
    sim->audio_event_count      = 0u;
    ow_sounds_reset(sim);
    ow_music_begin(sim);
    sim->fx_event_count         = 0u;
    ow_mission_timer_reset(&sim->mission_timer);
    sim->has_clock_target       = 0;
    sim->clock_target_us        = 0;
    sim->mp_mode                = (uint8_t)ow_peers_mode_of(&sim->mission);
    memset(sim->players, 0, sizeof(sim->players));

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

    /* The level as loaded (the original reloads the .dpc for each mission),
     * then the structure records: the table reset (0x4265E8, mission_start)
     * and the level walk's registrations (environment_dpc_setup 0x4209A0). */
    if (sim->has_dpc) {
        ow_dpc_restore_raw(&sim->dpc);
    }
    ow_picture_reset(sim);
    ow_effects_open(&sim->effects, sim->has_dpc ? &sim->dpc : NULL);
    ow_looks_reset(sim);
    memset(&sim->script_fx, 0, sizeof sim->script_fx);
    memset(&sim->ramp_query, 0, sizeof sim->ramp_query);
    ow_doors_level_setup(sim);
    ow_struct_reset(&sim->structures);
    (void)ow_struct_level_setup(sim);

    /* Initialize player defaults (hook suit defaults; ow_combat_reset refines by suit) */
    ow_body_camera_init(&sim->camera);
    memset(sim->ear, 0, sizeof(sim->ear));
    sim->camera.hazy         = strcmp(sim->mission.environment_stem, "anub05") == 0; /* 0x520C68 */
    memset(&sim->player, 0, sizeof(sim->player));
    sim->player.unit_index   = -1;
    sim->player.hp           = 50;
    sim->player.max_hp       = 50;
    sim->player.armor        = 28;
    sim->player.max_armor    = 28;
    sim->player.grounded     = 1;
    sim->player.ammo[0]      = 12;
    sim->player.ammo[1]      = 12;
    sim->player.ammo[2]      = 8;
    sim->player.ammo[3]      = 10;
    sim->player.jets_enabled = 1;
    sim->player.jet_fuel     = 340;
    sim->player.combat.suit_class = (sim->mission.suit >= 0 && sim->mission.suit <= 4)
                                  ? sim->mission.suit : 1;
    sim->player.combat.lock.actor           = -1;

    /* Populate units */
    sim->unit_count = sim->mission.unit_count;
    for (i = 0u; i < sim->unit_count; i++) {
        const ow_mis_unit *mu = &sim->mission.units[i];
        ow_sim_unit *u = &sim->units[i];
        memset(u, 0, sizeof(*u));
        copy_cstr(u->name, sizeof(u->name), mu->name);
        u->type_id      = mu->type_id;
        u->side         = mu->side;
        /* unit_create clamps the size byte, as a signed byte, to 1..5 */
        {
            int32_t size = (int32_t)(int8_t)mu->squad_size;
            if (size >= 5) size = 5;
            if (size < 1) size = 1;
            u->squad_size = (uint8_t)size;
        }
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
        /* unit_create (0x4133E2) starts every squad on its first order,
         * whatever that order's trigger */
        u->active_order = (mu->order_count > 0u) ? 0 : -1;
        u->last_nav_hit = -1;
        u->formation    = mu->formation;
        u->target_unit  = -1;
        u->target_player = -1;
        if (u->is_player && !player_found) {
            int16_t spawn_ang[3];
            player_found = 1;
            sim->player.unit_index = (int32_t)i;
            sim->player.pos[0]     = u->pos[0];
            sim->player.pos[1]     = u->pos[1];
            /* 0x472C72-0x472C7B: outwars.exe adds +0x60 (+96) feet clearance to .MIS spawn Z
             * for real DPC environments (synthetic tests with raw_data==NULL place Z directly). */
            sim->player.pos[2]     = u->pos[2] +
                ((sim->has_dpc && sim->dpc.raw_data != NULL) ? OW_COL_FEET_CLEARANCE : 0);
            /* Exact 0x483C1F..0x483CB6 .MIS spawn angle conversion ([pitch, roll, yaw]) */
            spawn_ang[0] = ow_body_mis_deg_to_ow(mu->angles[1]);
            spawn_ang[1] = ow_body_mis_deg_to_ow(mu->angles[2]);
            spawn_ang[2] = ow_body_mis_deg_to_ow(mu->angles[0]);
            ow_body_init_for_suit(&sim->player.combat.body,
                                  sim->player.combat.suit_class,
                                  sim->player.pos, spawn_ang,
                                  ow_mis_has_wings(&sim->mission));
            sim->player.yaw_deg   = (float)sim->player.combat.body.angles[2] * (360.0f / 4096.0f);
            sim->player.pitch_deg = -(float)sim->player.combat.body.angles[0] * (360.0f / 4096.0f);
            sim->player.roll_deg  = (float)sim->player.combat.body.angles[1] * (360.0f / 4096.0f);
            /* Exact mission.c:1304-1363 SP player wingman squad (s[0xA5]=1) */
            if (sim->has_dpc && sim->dpc.raw_data != NULL && !sim->mission.multiplayer) {
                int32_t wc = 0, sk;
                for (sk = 0; sk < 3; sk++) {
                    if (sim->mission.squadmates[sk] >= 0) wc++;
                }
                u->wingman_count = wc;
                if (wc > 0) {
                    u->squad_size = (uint8_t)wc;
                    u->type_id    = 0x00C8;
                    u->side       = 0;
                    u->active     = 1;
                    u->alive      = 1;
                    u->max_hp     = 50 * wc;
                    u->hp         = u->max_hp;
                }
            }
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
    if (!sim->player.combat.body.initialized) {
        int16_t zero_ang[3] = { 0, 0, 0 };
        ow_body_init_for_suit(&sim->player.combat.body,
                              sim->player.combat.suit_class,
                              sim->player.pos, zero_ang,
                              ow_mis_has_wings(&sim->mission));
    }

    /* player_spawn_finalize (0x482940): the player's nav areas */
    sim_build_player_areas(sim);

    ow_body_camera_spawn(&sim->camera, sim->player.pos);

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
        pk->hidden          = (mp->visible_range < 0) ? 1 : 0;
    }

    ow_sim_sync_local_player_to_slot(sim);
    ow_combat_reset(sim);
    ow_ai_reset(sim);
}

void ow_sim_set_res_strings(ow_sim *sim, const ow_pe_string_table *tbl)
{
    if (sim != NULL) {
        sim->res_strings = tbl;
    }
}

int ow_sim_load(ow_sim *sim, const char *mission_name,
                const ow_mis_mission *mis,
                ow_dpc_scene *dpc_move_in,
                const ow_ramps_world *ramps_opt,
                uint32_t seed)
{
    int32_t saved_physics_mode;
    const ow_pe_string_table *saved_res_strings;
    if (sim == NULL || mis == NULL) {
        return -1;
    }
    saved_physics_mode = sim->physics_mode;
    saved_res_strings  = sim->res_strings;
    ow_sim_destroy(sim);
    ow_sim_init(sim);
    sim->physics_mode = saved_physics_mode;
    sim->res_strings  = saved_res_strings;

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

void ow_sim_unit_hit(ow_sim *sim, uint32_t unit_idx, int32_t lost)
{
    ow_sim_unit *u = &sim->units[unit_idx];
    /* a squad keeps a point as long as somebody lives */
    u->hp = lost < u->hp ? u->hp - lost : 1;
    ow_sim_broadcast_trigger_event(sim, 1u, (int32_t)unit_idx, lost > 0 ? 2 : 1, 0, 0);
}

void ow_sim_unit_dies(ow_sim *sim, uint32_t unit_idx)
{
    ow_sim_unit *u = &sim->units[unit_idx];
    u->hp = 0;
    /* actor_die (0x453EA0) takes everybody off the squad's count but a
     * dropship of the player's side (0x453EED). That squad counts as living
     * until its next update. All stay active: to leave is something else. */
    if (u->type_id != 5012) u->alive = 0;
    ow_sim_broadcast_trigger_event(sim, 1u, (int32_t)unit_idx, 3, 0, 0);
}

/* unit_kill (0x414364) */
static void sim_kill_unit(ow_sim *sim, uint32_t unit_idx)
{
    const ow_sim_unit *u = &sim->units[unit_idx];
    if (u->alive && u->hp > 0 && !ow_ai_kill(sim, unit_idx))
        ow_sim_unit_dies(sim, unit_idx);
}

void ow_sim_damage_unit(ow_sim *sim, uint32_t unit_idx, int32_t damage)
{
    ow_sim_unit *u;
    int dead;
    if (sim == NULL || !sim->loaded || unit_idx >= sim->unit_count || damage <= 0) {
        return;
    }
    u = &sim->units[unit_idx];
    if (!u->alive || u->hp <= 0 || u->invulnerable) return; /* 0x4548DC, 0x454936: before any event */
    dead = damage >= u->hp;
    ow_sim_unit_hit(sim, unit_idx, damage);
    if (dead) sim_kill_unit(sim, unit_idx);
    ow_ai_reset_target_scan(sim, unit_idx);
}

/* player_spawn_finalize (0x482940): the player's orders are packed into the
 * scratch block at 0xA03918 by unit_orders_parse (0x4829C8, mission.c:547): a
 * point order (target 2) keeps params[1], a point list (target 3) keeps
 * params[0] entries from params[1]. Their nav bytes are appended to the area
 * list, at most 24. The scratch block holds the last player-flagged unit's
 * orders (mission.c:1340-1370), so that unit is used here. */
static void sim_build_player_areas(ow_sim *sim)
{
    uint32_t ui;
    int32_t pu = -1;
    sim->player_area_count = 0u;
    memset(sim->player_area_nav, 0, sizeof(sim->player_area_nav));
    memset(sim->player_area_done, 0, sizeof(sim->player_area_done));
    for (ui = 0u; ui < sim->mission.unit_count && ui < OW_MIS_MAX_UNITS; ui++) {
        if ((sim->mission.units[ui].flags & 0x20u) != 0u) {
            pu = (int32_t)ui;
        }
    }
    if (pu < 0) {
        return;
    }
    {
        const ow_mis_unit *mu = &sim->mission.units[pu];
        uint32_t oi;
        for (oi = 0u; oi < mu->order_count && oi < OW_MIS_MAX_UNIT_ORDERS; oi++) {
            const ow_mis_unit_order *o = &mu->orders[oi];
            uint8_t data[8];
            int32_t n, k;
            if (o->target == 2u) {
                n = 1;
                data[0] = (uint8_t)o->params[1];
            } else if (o->target == 3u) {
                n = (int32_t)(uint8_t)o->params[0];
                if (n > 8) n = 8; /* 9 data bytes per 16-byte record; params[1..8] */
                for (k = 0; k < n; k++) {
                    data[k] = (uint8_t)o->params[1 + k];
                }
            } else {
                continue;
            }
            for (k = 0; k < n; k++) {
                if (sim->player_area_count >= OW_SIM_PLAYER_AREAS) {
                    continue;
                }
                sim->player_area_nav[sim->player_area_count] = data[k];
                sim->player_area_count++;
            }
        }
    }
}

static int32_t sim_abs_wrap(int32_t v)
{
    return (v < 0) ? (int32_t)(0u - (uint32_t)v) : v;
}

/* trigger_player_area_tick (0x485EB8, mission.c:21262), called by
 * player_sim_tick (0x47117C) for each active player right after its body tick,
 * with the visual object's position (mission.c:26361): Chebyshev distance
 * against each listed nav point's acceptance radius (stored << 5 at load,
 * mission.c:1087), one-shot only when the radius is positive. Every match posts
 * "the player's unit reaches nav point n" to all triggers. */
void ow_sim_player_area_tick(ow_sim *sim, const int32_t pos[3])
{
    uint32_t i;
    for (i = 0u; i < sim->player_area_count; i++) {
        uint32_t nav;
        const ow_mis_nav_point *np;
        int32_t dx, dy, dz, m, rad;
        if (sim->player_area_done[i] != 0u) {
            continue;
        }
        nav = sim->player_area_nav[i];
        if (nav >= sim->mission.nav_count) {
            continue;
        }
        np = &sim->mission.nav_points[nav];
        dx = sim_abs_wrap((int32_t)((uint32_t)pos[0] - (uint32_t)np->world_pos[0]));
        dy = sim_abs_wrap((int32_t)((uint32_t)pos[1] - (uint32_t)np->world_pos[1]));
        dz = sim_abs_wrap((int32_t)((uint32_t)pos[2] - (uint32_t)np->world_pos[2]));
        if (!sim->has_dpc) {
            dz = 0; /* synthetic missions without terrain: the player free-falls, so test x/y only */
        }
        m = (dy >= dz) ? dy : dz;
        if (dx >= m) {
            m = dx;
        }
        rad = (int32_t)((uint32_t)np->acceptance_radius << 5);
        if (m >= sim_abs_wrap(rad)) {
            continue;
        }
        if (rad > 0) {
            sim->player_area_done[i] = 1u;
        }
        sim_broadcast_event(sim, 1u, sim->player.unit_index, 4, (int32_t)nav, 0, 0);
    }
}

/* Helper: evaluate Unit-reaches-nav (kind=1, b=4) & Unit-touches-volume (kind=1, b=5)
 * for either player (only_player==1, 0x4843FC) or non-player units (only_player==0, 0x411808). */
static void sim_eval_spatial_triggers(ow_sim *sim, int only_player)
{
    uint32_t i;
    for (i = 0u; i < sim->mission.trigger_count; i++) {
        const ow_mis_trigger *tr = &sim->mission.triggers[i];
        int32_t uidx;
        int is_pl;

        if (sim->trigger_fired[i] || tr->kind != 1u) continue;
        if (tr->params[1] != 4 && tr->params[1] != 5) continue;

        uidx = tr->params[0];
        if (uidx < 0 || (uint32_t)uidx >= sim->unit_count) continue;
        is_pl = (uidx == sim->player.unit_index) ? 1 : 0;
        if (only_player ? !is_pl : is_pl) continue;

        if (tr->params[1] == 4) {
            /* the player's nav arrivals: ow_sim_player_area_tick (0x485EB8);
             * the squads' post "reaches nav point" from their waypoint tick
             * (squad_waypoint_tick 0x411808, in ow_ai.c) */
            continue;
        }
        if (tr->params[1] == 5 && sim->has_dpc) {
            const ow_sim_unit *u = &sim->units[uidx];
            const int32_t *chk_pos = is_pl ? sim->player.pos : u->pos;
            int chk_alive = is_pl ? (sim->player.hp > 0) : (u->active && u->alive);
            uint32_t vi;
            if (chk_alive) {
                if (sim->dpc.raw_data != NULL) {
                    ow_col_point_query_result pq;
                    ow_col_world_point_query(&sim->dpc, chk_pos, &pq);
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
                            ow_dpc_volume_contains(vol, chk_pos)) {
                            sim_fire_trigger(sim, i, 0);
                            break;
                        }
                    }
                }
            }
        }
    }
}

/* 0x4843FC: World clock, countdown, player spatial, and random triggers */
static void sim_eval_world_triggers(ow_sim *sim, uint64_t clock_us,
                                    int clamp_load_spike)
{
    int32_t t_mins = 0, t_secs = 0;
    int sec_tick;
    uint32_t i;

    /* 1-second mission timer (exact retail 0x4843FC: first pulse at 1.0s, never tick 0) */
    sec_tick = ow_mission_timer_advance(&sim->mission_timer, clock_us,
                                        clamp_load_spike, &t_mins, &t_secs);

    ow_script_fx_step(sim);

    /* The countdown ends once it has run past its time, with an event of its own */
    if (sim->countdown_active) {
        sim->countdown_remaining_us -= (int64_t)clock_us;
        if (sim->countdown_remaining_us < 0) {
            sim->countdown_remaining_us = 0;
            sim->countdown_active       = 0;
            sim_broadcast_event(sim, 5u, 0, 0, 1, 0, 0);
        }
    }
    if (sec_tick) {
        sim_broadcast_event(sim, 5u, t_mins, t_secs, 0, 0, 0);
    }

    /* Random triggers (kind=6), which no shipped mission has */
    for (i = 0u; i < sim->mission.trigger_count; i++) {
        const ow_mis_trigger *tr = &sim->mission.triggers[i];
        if (tr->kind == 6u && !sim->trigger_fired[i] && tr->params[0] > 0 &&
            (int32_t)(ow_sim_next_rand(sim) % 100u) < tr->params[0]) {
            sim_fire_trigger(sim, i, 0);
        }
    }

    /* Player spatial triggers (0x485EB8 inside 0x47117C / 0x4843FC) */
    sim_eval_spatial_triggers(sim, 1);
}

/* ---------------------------------------------------------------------------
 * Single Fixed-Timestep Frame Tick matching 0x433F70 (ow_mission_sim_tick)
 * --------------------------------------------------------------------------- */

void ow_sim_ends(ow_sim *sim, int32_t result, int32_t ticks)
{
    if (ticks == 0 && sim->script_ended) return; /* 0x4843C4 */
    if (sim->end_count < OW_SIM_MAX_ENDS) {
        sim->ends[sim->end_count].ticks    = ticks;
        sim->ends[sim->end_count++].result = result;
    }
    if (sim->mission_result == OW_MISSION_RUNNING) sim->mission_result = result;
}

/* 0x479D78, before every update: of those whose time has come the last one counts */
static void sim_watch_ends(ow_sim *sim)
{
    int32_t i, found = -1;
    if (sim->ended != OW_MISSION_RUNNING) return;
    for (i = 0; i < sim->end_count; i++) {
        sim->ends[i].ticks -= sim->clock.dt_ticks;
        if (sim->ends[i].ticks < 1) found = i;
    }
    if (found >= 0) sim->ended = sim->mission_result = sim->ends[found].result;
}

static void sim_step_internal(ow_sim *sim, uint32_t dt_ms, uint64_t advance_us)
{
    float dt_s;
    uint64_t acts, before;
    int view_key;
    uint32_t i;
    /* The mission clock (0x4843FC) samples its own timer, not the frame
     * clock, so a recorded total takes precedence over the frame step. */
    uint64_t clock_us = advance_us;
    int clamp_load_spike = sim->clock_exact;

    if (sim->has_clock_target) {
        int64_t have = (int64_t)sim->mission_timer.accum_us;
        clock_us = (sim->clock_target_us > have)
                       ? (uint64_t)(sim->clock_target_us - have) : 0u;
        clamp_load_spike = 0;
        sim->has_clock_target = 0;
    }

    sim->last_dt_ms = dt_ms;
    dt_s = (float)dt_ms * 0.001f;

    /* Advance deterministic mission clock */
    sim->tick++;
    sim->sim_time_us += advance_us;
    ow_panel_begin(&sim->picture.panel);
    sim_squad_letters(sim);
    sim_taunt_digits(sim);
    acts = ow_sim_resolve_actions(&sim->input);

    before = sim->prev_actions;
    view_key = sim_view_key(sim, acts);
    sim->prev_actions = acts;

    /* Exact 0x433F70 per-tick execution order:
     *   Phase A: Pickups (0x46E01C), Shots and fires (0x4A9888), Doors (0x4235A0), the machine of OASIS2 (0x427D84)
     *   Phase B+C: Glider toggle (0x30) + Player sim (0x47117C -> 0x428980 + 0x46E974)
     *   Phase D: World & Trigger tick (0x4843FC -> 0x485B98 / 0x485E2C)
     *   Phase E: Units & AI tick (0x411E78 -> 0x411808 waypoint tail) */
    {
        int combat_handled = 0;
        int ai_handled = 0;

        ow_sim_sync_local_player_to_slot(sim);

        sim_watch_ends(sim);
        ow_peers_before(sim);

        /* Phase A: Pre-player world objects & projectiles (0x4A9888) */
        combat_handled = ow_combat_step_world_pre(sim, dt_ms);
        ow_panel_health_step(sim);
        ow_doors_step(sim);
        ow_struct_mover_step(sim);

        /* the keys for the views, unless one of those shots has killed him (0x433FE1) */
        {
            const int32_t own = sim->local_player_slot;
            const int slot = combat_handled && own >= 0 && (uint32_t)own < OW_SIM_MAX_PLAYERS && sim->players[own].active;
            ow_body_camera_key(&sim->camera, slot ? &sim->players[own].combat.body : &sim->player.combat.body, view_key);
        }

        /* Phase B+C: Player sim (0x47117C -> 0x428980 + 0x46E974) */
        if (combat_handled) {
            (void)ow_combat_step_players(sim, dt_ms);
            ow_sim_sync_slot_to_local_player(sim);
        } else {
            /* Minimal fallback when ow_combat is stubbed: still uses verified 0x428980 body core.
             * Like the combat path it keeps running after the mission has a result. */
            {
                ow_body_tick_events bev;
                int mp_resp = 0, mp_oob = 0;
                int32_t end_res;

                sim->player.prev_pos[0]    = sim->player.pos[0];
                sim->player.prev_pos[1]    = sim->player.pos[1];
                sim->player.prev_pos[2]    = sim->player.pos[2];
                sim->player.prev_yaw_deg   = sim->player.yaw_deg;
                sim->player.prev_pitch_deg = sim->player.pitch_deg;

                (void)ow_body_toggle_glider(&sim->player.combat.body, (acts & OW_SIM_ACT_GLIDER) != 0u,
                                            ow_mis_has_wings(&sim->mission));
                sim->player.combat.body.motion_female = (uint8_t)(sim->player.combat.gender != 0);
                ow_body_control_tick(&sim->player.combat.body,
                                     sim->player.pos,
                                     &sim->player.jet_fuel,
                                     340,
                                     sim->player.jets_enabled,
                                     0,
                                     acts,
                                     sim->input.mouse_dx,
                                     sim->input.mouse_dy,
                                     1,
                                     &sim->clock,
                                     sim->has_dpc ? &sim->dpc : NULL,
                                     sim->ramps.loaded ? &sim->ramps : NULL,
                                     sim_body_rand15, sim, NULL,
                                     &bev);
                sim->input.mouse_dx = sim->input.mouse_dy = 0;

                sim->player.yaw_deg   = (float)sim->player.combat.body.angles[2] * (360.0f / 4096.0f);
                sim->player.pitch_deg = -(float)sim->player.combat.body.angles[0] * (360.0f / 4096.0f);
                sim->player.roll_deg  = (float)sim->player.combat.body.angles[1] * (360.0f / 4096.0f);
                sim->player.vel[0]    = (float)sim->player.combat.body.vel[0];
                sim->player.vel[1]    = (float)sim->player.combat.body.vel[1];
                sim->player.vel[2]    = (float)sim->player.combat.body.vel[2];
                sim->player.grounded  = (sim->player.combat.body.airborne == 0u) ? 1 : 0;
                sim->player.combat.glider_active  = (int32_t)sim->player.combat.body.glider_active;
                sim->player.combat.glider_stalled = (int32_t)sim->player.combat.body.glider_stalled;
                sim->player.last_hf_hit     = bev.hf_hit;
                sim->player.last_hf_depth   = bev.hf_depth;
                sim->player.last_hf_push[0] = bev.hf_push[0];
                sim->player.last_hf_push[1] = bev.hf_push[1];
                sim->player.last_hf_push[2] = bev.hf_push[2];
                if (sim->player.combat.body.ground_z != OW_COL_NO_GROUND_Z) {
                    sim->player.last_ground_z = sim->player.combat.body.ground_z;
                }

                (void)ow_body_world_bounds_check(&sim->player.combat.body,
                                                 sim->player.pos,
                                                 sim->mission.bounds);
                end_res = ow_body_death_timers_tick(&sim->player.combat.body,
                                                    sim->clock.dt_ticks,
                                                    sim->mission.multiplayer,
                                                    sim_body_rand15, sim, NULL,
                                                    &mp_resp, &mp_oob);
                if (end_res != 0) ow_sim_ends(sim, end_res, 0);

                if (sim->player.unit_index >= 0 && (uint32_t)sim->player.unit_index < sim->unit_count) {
                    ow_sim_unit *pu = &sim->units[sim->player.unit_index];
                    if (pu->wingman_count <= 0) {
                        pu->pos[0]  = sim->player.pos[0];
                        pu->pos[1]  = sim->player.pos[1];
                        pu->pos[2]  = sim->player.pos[2];
                        pu->yaw_deg = sim->player.yaw_deg;
                        pu->hp      = sim->player.hp;
                    }
                }

                if (sim->player.fire_cooldown_ms > 0) {
                    sim->player.fire_cooldown_ms -= (int32_t)dt_ms;
                    if (sim->player.fire_cooldown_ms < 0) sim->player.fire_cooldown_ms = 0;
                }
                if (sim->player.fire_cooldown_ms == 0 && sim->player.combat.body.dead == 0u) {
                    if ((acts & OW_SIM_ACT_FIRE_PRIMARY) != 0u) {
                        sim_spawn_player_projectile(sim, 0);
                    } else if ((acts & OW_SIM_ACT_FIRE_SECONDARY) != 0u) {
                        sim_spawn_player_projectile(sim, 1);
                    }
                }
            }
        } /* !combat_handled (player step) */
        sim_squad_commands(sim, acts, before);

        /* 0x47117C runs trigger_player_area_tick (0x485EB8) for every active
         * player after its body tick, alive or dead (mission.c:26361). The
         * combat's step does it in its place. */
        if (!combat_handled) ow_sim_player_area_tick(sim, sim->player.pos);

    /* Phase D: World & Trigger tick (0x4843FC) BEFORE Units/AI (0x411E78) */
    sim_eval_world_triggers(sim, clock_us, clamp_load_spike);

    /* Phase E: Step AI units (0x411E78 via ow_ai_step, with legacy fallback) */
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
                u->pos[0] = sim_sat_add_i32(u->pos[0], sim_clamp_f32_to_i32((float)(dx / dist * ai_speed)));
                u->pos[1] = sim_sat_add_i32(u->pos[1], sim_clamp_f32_to_i32((float)(dy / dist * ai_speed)));
                u->pos[2] = sim_sat_add_i32(u->pos[2], sim_clamp_f32_to_i32((float)(dz / dist * ai_speed)));
                u->yaw_deg = (float)(atan2(dx, dy) * (180.0 / 3.14159265358979323846));
            }
        }
    }
    } /* !ai_handled */

    ow_struct_towers_step(sim);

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
            float delta = pr->move.vel[axis] * dt_s + pr->pos_frac[axis];
            int32_t step = sim_clamp_f32_to_i32(truncf(delta));
            pr->pos[axis]      = sim_sat_add_i32(pr->pos[axis], step);
            pr->pos_frac[axis] = isfinite(delta) ? (delta - (float)step) : 0.0f;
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
        if (!pk->active) continue;
        radius = (pk->collision_range > 0) ? sim_scale_i32_x32_clamp(pk->collision_range) : 256;
        if (radius < 256) radius = 256;
        if (sim_dist_2d(sim->player.pos, pk->pos) <= radius) {
            pk->active = 0;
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

    /* Phase E-tail: Non-player squad nav-point & volume triggers (0x411808) */
    sim_eval_spatial_triggers(sim, 0);

    ow_sounds_update(sim);
    ow_music_update(sim);
    memcpy(sim->picture.above, sim->camera.pos, sizeof sim->picture.above);
    ow_body_camera_step(&sim->camera, sim->player.pos, &sim->player.combat.body, sim->has_dpc ? &sim->dpc : NULL,
                        &sim->clock);
    /* The rest of the frame in mission_run (0x47916C): the picture, and what is heard */
    sim->rng_updated = sim->rng_state;
    sim->sounds.updated = sim->audio_event_count;
    ow_picture_step(sim);
    ow_sounds_frame(sim);
}

void ow_sim_step(ow_sim *sim, uint32_t dt_ms)
{
    ow_sim_step_us(sim, dt_ms > 200u ? 200000u : dt_ms * 1000u);
}

void ow_sim_step_us(ow_sim *sim, uint32_t dt_us)
{
    if (sim == NULL || !sim->loaded) {
        return;
    }
    if (dt_us == 0u) {
        dt_us = OW_SIM_DEFAULT_DT_MS * 1000u;
    }
    if (dt_us > 200000u) {
        dt_us = 200000u;
    }
    sim->clock_exact = 0;
    ow_body_frame_clock_update(&sim->clock, 0, dt_us);
    sim_step_internal(sim, dt_us < 1000u ? 1u : (dt_us + 500u) / 1000u, dt_us);
    sim_text_tick(sim);
}

void ow_sim_step_exact(ow_sim *sim, int32_t dt_ticks, uint32_t dt_us)
{
    uint32_t dt_ms;
    uint64_t adv_us;

    if (sim == NULL || !sim->loaded) {
        return;
    }
    sim->clock_exact = 1;
    ow_body_frame_clock_update(&sim->clock, dt_ticks, dt_us);
    if (dt_us > 0u) {
        dt_ms  = (dt_us + 500u) / 1000u;
        adv_us = (uint64_t)dt_us;
    } else if (dt_ticks > 0) {
        dt_ms  = ((uint32_t)dt_ticks * 1000u + 30u) / 60u;
        adv_us = 0u; /* tick 0: dt_us == 0 before first clock update */
    } else {
        dt_ms  = OW_SIM_DEFAULT_DT_MS;
        adv_us = 0u;
    }
    if (dt_ms < 1u)   dt_ms = 1u;
    if (dt_ms > 500u) dt_ms = 500u;
    sim_step_internal(sim, dt_ms, adv_us);
    sim_text_tick(sim);
}

void ow_sim_set_physics_mode(ow_sim *sim, int32_t mode)
{
    /* Legacy 780 u/s / 110 deg/s physics has been removed; all simulation uses
     * the unified hook-verified 0x428980 body core (OW_SIM_PHYSICS_PARITY). */
    (void)mode;
    if (sim == NULL) return;
    sim->physics_mode = OW_SIM_PHYSICS_PARITY;
}

int32_t ow_sim_get_physics_mode(const ow_sim *sim)
{
    return (sim != NULL) ? sim->physics_mode : OW_SIM_PHYSICS_PARITY;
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
    rp->alive            = (sim->player.hp > 0 && sim->player.combat.body.dead == 0u) ? 1 : 0;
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
    sim_broadcast_event(sim, kind, ea, eb, ec, ed, sim->trigger_depth);
}

void ow_sim_push_text_resource(ow_sim *sim, uint32_t id)
{
    const char *resolved;
    if (sim == NULL) return;
    resolved = ow_pe_string_table_get(sim->res_strings, id);
    if (resolved != NULL && resolved[0] != '\0') {
        sim_push_text(sim, resolved);
    } else {
        char res_msg[64];
        snprintf(res_msg, sizeof(res_msg), "[RES#%u]", (unsigned)id);
        sim_push_text(sim, res_msg);
    }
}

void ow_sim_push_text_message(ow_sim *sim, const char *msg)
{
    if (sim == NULL || msg == NULL) return;
    sim_push_text(sim, msg);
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

void ow_sim_camera(const ow_sim *sim, int32_t pos[3], int32_t axes[9])
{
    memcpy(pos, sim->camera.pos, sizeof sim->camera.pos);
    ow_col_angles_to_matrix(sim->player.combat.body.view, axes);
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
        sha_i32(&ctx, sim->structures.count);
        for (i = 0u; i < (uint32_t)sim->structures.count && i < (uint32_t)OW_STRUCT_SLOTS; i++) {
            sha_u32(&ctx, (uint32_t)sim->structures.slots[i].active);
            sha_i32(&ctx, sim->structures.slots[i].hp);
        }
        sha_i32(&ctx, sim->structures.fell_count);
        for (i = 0u; i < (uint32_t)sim->structures.fell_count && i < (uint32_t)OW_STRUCT_FELL_CAP; i++) {
            uint32_t off = sim->structures.fell_nodes[i];
            if (sim->has_dpc && sim->dpc.raw_data != NULL && (size_t)off + 8u <= sim->dpc.raw_size) {
                sha_u32(&ctx, (uint32_t)sim->dpc.raw_data[off + 7u]);
            }
        }
        if (sim->physics_mode == OW_SIM_PHYSICS_PARITY) {
            sha_i32(&ctx, sim->physics_mode);
            sha_u32(&ctx, (uint32_t)sim->mp_mode);
            sha_i32(&ctx, sim->player.combat.suit_class);
            sha_i32(&ctx, sim->player.combat.active_weapon_slot);
            sha_i32(&ctx, sim->player.combat.glider_active);
            sha_i32(&ctx, sim->player.jet_fuel);
            sha_i32(&ctx, sim->peers != NULL ? ow_peers_team_score(sim, 0) : 0);
            sha_i32(&ctx, sim->peers != NULL ? ow_peers_team_score(sim, 1) : 0);
        }
        for (i = 0u; i < OW_SIM_MAX_PLAYERS && sim->peers != NULL; i++) {
            const ow_sim_remote_player *rp = &sim->players[i];
            sha_i32(&ctx, rp->hp);
            sha_i32(&ctx, rp->combat.place[0]);
            sha_i32(&ctx, rp->combat.place[1]);
            sha_i32(&ctx, rp->combat.place[2]);
            sha_i32(&ctx, ow_peers_score(sim, (int)i));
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

static const char *jw_view_name(int view)
{
    static const char *const names[6] = {"first", "near", "far", "helicopter", "drop", "close"};
    return names[view < OW_VIEW_FIRST || view > OW_VIEW_CLOSE ? 1 : view - OW_VIEW_FIRST];
}

/* Whom the player has as his target, and what his squad is about */
static void jw_target_and_squad(jw *w, const ow_sim *sim)
{
    const ow_player_combat_ext *pc = &sim->player.combat;
    const int32_t unit = pc->target.kind == OW_AIM_ACTOR ? ow_ai_actor_unit(sim, pc->target.index)
                       : pc->target.kind == OW_AIM_SQUAD ? pc->target.index : -1;
    ow_ai_member_view mate;
    int32_t ui = -1;
    int member = -1, mates = 0, alive = 0, cease_fire = 0;
    const int32_t order = ow_ai_squad_wish(sim, &cease_fire);
    char tmp[256];
    while (ow_ai_next_mate(sim, &ui, &member, &mate)) {
        mates++;
        alive += mate.alive != 0;
    }
    if (pc->target.kind == OW_AIM_NOTHING) {
        jw_raw(w, "\"target\":null,");
    } else {
        snprintf(tmp, sizeof(tmp),
                 "\"target\":{\"unit\":%d,\"player\":%d,\"pos\":[%d,%d,%d],\"locked\":%s,\"in_range\":%s},",
                 (int)unit, pc->target.kind == OW_AIM_PLAYER ? (int)pc->target.index : -1,
                 (int)pc->target.pos[0], (int)pc->target.pos[1], (int)pc->target.pos[2],
                 pc->lock.locked ? "true" : "false", pc->target_in_range ? "true" : "false");
        jw_raw(w, tmp);
    }
    snprintf(tmp, sizeof(tmp),
             "\"squad\":{\"members\":%d,\"alive\":%d,\"order\":\"%s\",\"cease_fire\":%s,\"menu\":%s},",
             mates, alive,
             order == OW_ORD_ATTACK ? "attack" : order == OW_ORD_HUNT ? "hunt" : order == OW_ORD_HOLD ? "hold"
             : order == OW_ORD_FLEE ? "withdraw" : "rejoin",
             cease_fire ? "true" : "false", sim->squad_menu ? "true" : "false");
    jw_raw(w, tmp);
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
             ",\"tick\":%" PRIu64 ",\"sim_time_ms\":%" PRIu64 ",\"seed\":%u,\"rng_state\":%u,\"mission_result\":%d,"
             "\"victory\":%s,\"countdown_active\":%s,\"countdown_ms\":%" PRId64 ",\"state_hash\":\"%s\",",
             sim->tick,
             sim->sim_time_us / 1000u,
             (unsigned)sim->seed,
             (unsigned)sim->rng_state,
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
             "\"jets_enabled\":%s,\"view\":\"%s\",\"last_hf_hit\":%s,\"last_hf_depth\":%d,"
             "\"last_hf_push\":[%d,%d,%d],\"last_ground_z\":%d,"
             "\"suit_class\":%d,\"active_weapon_slot\":%d,\"jet_fuel\":%d,\"glider_active\":%s,",
             (int)sim->player.unit_index,
             (int)sim->player.pos[0], (int)sim->player.pos[1], (int)sim->player.pos[2],
             (double)sim->player.vel[0], (double)sim->player.vel[1], (double)sim->player.vel[2],
             (double)sim->player.yaw_deg, (double)sim->player.pitch_deg, (double)sim->player.roll_deg,
             (int)sim->player.hp, (int)sim->player.armor,
             sim->player.grounded ? "true" : "false",
             sim->player.jets_enabled ? "true" : "false",
             jw_view_name(sim->camera.view),
             sim->player.last_hf_hit ? "true" : "false",
             (int)sim->player.last_hf_depth,
             (int)sim->player.last_hf_push[0], (int)sim->player.last_hf_push[1], (int)sim->player.last_hf_push[2],
             (int)sim->player.last_ground_z,
             (int)sim->player.combat.suit_class,
             (int)sim->player.combat.active_weapon_slot,
             (int)sim->player.jet_fuel,
             sim->player.combat.glider_active ? "true" : "false");
    jw_raw(&w, tmp);
    jw_raw(&w, "\"lantern_on\":");
    jw_raw(&w, sim->effects.lantern < 0 ? "null" : sim->effects.lantern_off ? "false" : "true");
    jw_raw(&w, "},");
    jw_target_and_squad(&w, sim);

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
                 ",\"type_id\":%d,\"side\":%d,\"active_order\":%d,"
                 "\"is_player\":%s,\"lod_materialized\":%s,"
                 "\"active\":%s,\"alive\":%s,\"hp\":%d,\"pos\":[%d,%d,%d]}",
                 (int)u->type_id, (int)u->side, (int)u->active_order,
                 u->is_player ? "true" : "false",
                 u->lod_materialized ? "true" : "false",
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

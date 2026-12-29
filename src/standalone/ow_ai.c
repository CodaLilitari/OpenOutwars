/* OpenOutwars Stage 2: Full Enemy/Squad AI, 36-Unit Stats, 13 Orders,
 * 8 Formations, LOD-9 Materialization.
 *
 * Pure C11, deterministic (uses ow_sim_next_rand), zero OS dependencies,
 * 32-bit WASM safe.
 *
 * Retail constants verified from src/hook/mission.c & outwars.exe:
 *   - ow_unit_stats_init_by_type (0x452244, mission.c:23490-23543)
 *   - uc_weapons (mission.c:3296-3413) & 0x529364 weapon table
 *   - ow_formation_offset_local + tab6_527b80 / tab7_527bc8 (mission.c:18270-18330)
 *   - ow_units_lod_materialize (LOD-9, 0x5A cooldown, mission.c:18681-18763)
 *   - ow_squad_acquire_target (sig - max(1,oct/32) + 20 + 200, mission.c:18765-18831)
 *   - ow_squad_abstract_move / ow_squad_abstract_combat (0x3E80, (rand&0xFF)+0xB4)
 */

#include "standalone/ow_ai.h"
#include "standalone/ow_collide.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_picture.h"
#include "standalone/ow_units_core.h"
#include "standalone/ow_unit_actors.h"
#include "standalone/ow_proj_core.h"

#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef OW_PI_F
#define OW_PI_F 3.14159265358979323846f
#endif

/* ---------------------------------------------------------------------------
 * Internal Runtime State (attached to sim->ai_ctx)
 * --------------------------------------------------------------------------- */

typedef struct ow_ai_unit_rt {
    int32_t lod_cd_ticks;
    int32_t scan_cd_ticks;
    int32_t abstract_cd_ticks;
    int32_t home_pos[3];
    int32_t evade_sign;
    uint32_t shots_fired;
} ow_ai_unit_rt;


typedef struct ai_marine_pose {
    ow_motion_pose pose;
    int32_t        time;
    int            clip;
    int            valid;
} ai_marine_pose;

/* The marines who wear the same suit share one model, whose joint 1 stays
 * where the last of them to be drawn has put it (0x4159AC). */
#define OW_AI_SUIT_MODELS 12
typedef struct ai_suit {
    const ow_dpc_scene *model;
    ow_col_joint        joint;
} ai_suit;

typedef struct ow_ai_ctx {
    ow_ai_unit_rt         units[OW_MIS_MAX_UNITS];
    /* The squads' member actors (ow_unit_actors.c): made at load with the
     * original's draws; they own a materialized Hydran ground squad's
     * position on supported orders */
    ow_unit_actors        actors;
    ai_marine_pose        marine_pose[OW_UNIT_LOAD_MAX_SQUADS][OW_UA_MAX_MEMBERS];
    ow_motion_pose        player_pose;
    ow_motion_pose        pilot_pose[OW_SIM_MAX_PLAYERS]; /* and in a network game everybody's */
    ai_suit               suits[OW_AI_SUIT_MODELS];
    uint32_t              rng_at_load;
    uint32_t              rng_after_load;
    int32_t               actors_own[OW_MIS_MAX_UNITS];
    ow_hy_captive         captive;    /* the player, for the assassins of one step */
    ow_hy_order_view      players_order; /* what the player wants of his squad (world +0x30BC) */
    int                   cease_fire;    /* +0x30C8 */
    int32_t               mates_from[3]; /* +0x48 of his squad: where he was after its last tick */
    /* The order of a squad that has no use for the mission's: a copy of the
     * player's, made at the end of its tick as long as it is his, or what it
     * does after it has turned on him */
    struct { int given; ow_hy_order_view order; } own_order[OW_UNIT_LOAD_MAX_SQUADS];
    uint32_t              noises_told;   /* the actors' noises that have been passed on */
    int                   telling;       /* they are being passed on right now */
} ow_ai_ctx;

/* ---------------------------------------------------------------------------
 * Math & Utility Helpers (strict C11, zero signed overflow UB)
 * --------------------------------------------------------------------------- */

static float ai_norm_deg(float d)
{
    while (d >= 180.0f) d -= 360.0f;
    while (d < -180.0f) d += 360.0f;
    return d;
}

static int32_t ai_rand15_cb(void *ud)
{
    ow_sim *sim = (ow_sim *)ud;
    if (sim == NULL) return 0;
    return (int32_t)(ow_sim_next_rand(sim) & 0x7FFFu);
}

static float ai_dist_2d_f(const int32_t a[3], const int32_t b[3])
{
    float dx = (float)((int64_t)b[0] - (int64_t)a[0]);
    float dy = (float)((int64_t)b[1] - (int64_t)a[1]);
    return sqrtf(dx * dx + dy * dy);
}

/* ---------------------------------------------------------------------------
 * 1. Exact 36-Unit-Class Stats Table (0x452244 via ow_units_core)
 * --------------------------------------------------------------------------- */

ow_unit_class_spec ow_unit_stats_get(uint16_t unit_type)
{
    ow_units_class_info info = ow_units_core_stats_get(unit_type);
    ow_unit_class_spec out;
    out.type_id          = info.type_id;
    out.class_code       = info.class_code;
    out.name             = info.name;
    out.max_hp           = info.max_hp;
    out.armor            = info.armor;
    out.move_speed       = info.move_speed;
    out.radar_sig        = info.radar_sig;
    out.sight_range      = info.sight_range;
    out.primary_weapon   = info.primary_weapon;
    out.secondary_weapon = info.secondary_weapon;
    out.flags            = info.flags;
    return out;
}

/* Exact retail enemy weapon fallback stats (0x529364) used when ow_weapon_get() is stubbed. */
typedef struct ai_weap_fallback {
    int32_t raw_dmg;
    int32_t min_dmg;
    int32_t cd_ticks;
    int32_t range;
    int32_t speed;
} ai_weap_fallback;

static ai_weap_fallback ai_get_weapon_params(int32_t weapon_id)
{
    static const ai_weap_fallback k_enemy_tbl[20] = {
        /* 20 */ {  2,  1,  90, 12800, 4800 },
        /* 21 */ {  2,  1,  30, 12800, 4800 },
        /* 22 */ {  1,  1, 120,  9600, 1600 },
        /* 23 */ {  7,  3, 180, 22400, 3200 },
        /* 24 */ {  6,  3,  60, 19200, 3200 },
        /* 25 */ { 12,  5, 240, 32000, 2880 },
        /* 26 */ {  8,  3, 180, 32000, 3520 },
        /* 27 */ { 10,  5,  90, 32000, 6400 },
        /* 28 */ { 60, 45,  60, 48000, 6400 },
        /* 29 */ {  2,  2,  90, 32000, 6080 },
        /* 30 */ {  2,  2,  60,  7040, 9600 },
        /* 31 */ { 10,  5, 120, 25600, 3200 },
        /* 32 */ { 24, 16, 180, 16000,12800 },
        /* 33 */ { 20,  9, 120, 25600, 8000 },
        /* 34 */ {  2,  2, 120, 28800, 3200 },
        /* 35 */ { 30, 20, 120, 51200, 9600 },
        /* 36 */ {  6,  3,  45, 25600, 6400 },
        /* 37 */ { 15,  6,  60, 25600, 4800 },
        /* 38 */ { 12,  6, 120, 25600, 3200 },
        /* 39 */ {  4,  2,  30, 19200, 6400 }
    };
    const ow_weapon_spec *ws = ow_weapon_get(weapon_id);
    ai_weap_fallback out;

    if (ws != NULL) {
        out.raw_dmg  = (ws->raw_damage > 0) ? ws->raw_damage : 2;
        out.min_dmg  = (ws->min_damage > 0) ? ws->min_damage : 1;
        out.cd_ticks = (ws->cooldown_ticks > 0) ? ws->cooldown_ticks : 30;
        out.range    = (ws->range > 0) ? ws->range : 12000;
        out.speed    = (ws->speed > 0) ? ws->speed : 4800;
        return out;
    }

    if (weapon_id >= 20 && weapon_id < 40) {
        return k_enemy_tbl[weapon_id - 20];
    }

    /* Player weapons 0..19 fallback for allied AI marines */
    switch (weapon_id) {
    case 0:  out.raw_dmg =  3; out.min_dmg =  1; out.cd_ticks =  15; out.range = 11200; out.speed =  8000; break;
    case 1:  out.raw_dmg =  2; out.min_dmg =  1; out.cd_ticks =   7; out.range =  8000; out.speed =  6400; break;
    case 3:  out.raw_dmg = 16; out.min_dmg =  8; out.cd_ticks = 120; out.range = 22400; out.speed =  8000; break;
    case 4:  out.raw_dmg =  2; out.min_dmg =  1; out.cd_ticks =  30; out.range =  5760; out.speed =  9600; break;
    case 17: out.raw_dmg = 12; out.min_dmg = 12; out.cd_ticks =  60; out.range = 19200; out.speed = 12800; break;
    default: out.raw_dmg =  4; out.min_dmg =  1; out.cd_ticks =  45; out.range = 12000; out.speed =  5600; break;
    }
    return out;
}

static int32_t ai_unit_primary_weapon(const ow_sim *sim, uint32_t ui, const ow_unit_class_spec *spec)
{
    uint16_t tid = spec->type_id;
    if (tid == 0x0442u || tid == 0x0410u || tid == 0x047Eu || tid == 0x04ECu) {
        int32_t ammo = (ui < sim->mission.unit_count) ? sim->mission.units[ui].ammunition_type : 0;
        return ow_units_core_missile_weapon(ammo);
    }
    return spec->primary_weapon;
}

/* ---------------------------------------------------------------------------
 * 2. Exact 8-Formation Offset Evaluator (mission.c:18270-18330 + outwars.exe)
 * --------------------------------------------------------------------------- */

void ow_ai_formation_offset(uint8_t formation, uint32_t member_idx,
                            float leader_yaw_deg, float out_offset[3])
{
    int32_t loc[3] = { 0, 0, 0 };
    float lx, ly;
    float yaw_r, fwd_x, fwd_y, right_x, right_y;

    if (out_offset == NULL) return;
    if (member_idx == 0u) {
        out_offset[0] = 0.0f;
        out_offset[1] = 0.0f;
        out_offset[2] = 0.0f;
        return;
    }

    ow_units_core_formation_local(formation, member_idx, OW_AI_FORMATION_SPACING, loc);
    lx = (float)loc[0];
    ly = (float)loc[1];

    /* Compass heading: yaw 0 = +Y North (fwd=(0,1), right=(1,0)), +90 = +X East */
    yaw_r   = leader_yaw_deg * (OW_PI_F / 180.0f);
    fwd_x   = sinf(yaw_r);
    fwd_y   = cosf(yaw_r);
    right_x = cosf(yaw_r);
    right_y = -sinf(yaw_r);

    out_offset[0] = lx * right_x + ly * fwd_x;
    out_offset[1] = lx * right_y + ly * fwd_y;
    out_offset[2] = 0.0f;
}

/* ---------------------------------------------------------------------------
 * 3. Lifecycle
 * --------------------------------------------------------------------------- */

int ow_ai_init(ow_sim *sim)
{
    ow_ai_ctx *ctx;
    if (sim == NULL) return -1;
    if (sim->ai_ctx != NULL) {
        free(sim->ai_ctx);
        sim->ai_ctx = NULL;
    }
    ctx = (ow_ai_ctx *)calloc(1u, sizeof(ow_ai_ctx));
    if (ctx == NULL) return -1;
    sim->ai_ctx = ctx;
    return 0;
}

void ow_ai_shutdown(ow_sim *sim)
{
    if (sim == NULL) return;
    free(sim->ai_ctx);
    sim->ai_ctx = NULL;
}

static void ai_actor_scan(ow_sim *sim, ow_ai_ctx *ctx, uint32_t ui, const ow_hy_order_view *ord);
static const int32_t *ai_squad_from(const ow_sim *sim, const ow_ai_ctx *ctx, uint32_t ui);

/* 0x48435E at load and 0x486364: Escort, about the player's own unit */
static void ai_order_escort(const ow_sim *sim, ow_hy_order_view *order)
{
    memset(order, 0, sizeof *order);
    order->command = OW_ORD_ESCORT;
    order->len     = 1u;
    order->nav[0]  = (uint8_t)sim->player.unit_index;
}

/* The members, built with the load's draws from seed; the generator is left
 * where the load leaves it. The player's unit is a squad when the sim gave
 * it wingmen (0xA0462C: the squadmates in a single-player mission with a
 * level). */
static void ai_build_actors(ow_sim *sim, ow_ai_ctx *ctx, uint32_t seed)
{
    int32_t player_squad = 0;
    uint32_t i;
    for (i = 0u; i < sim->unit_count && i < OW_MIS_MAX_UNITS; i++) {
        if (sim->units[i].is_player) {
            player_squad = sim->units[i].wingman_count;
            break;
        }
    }
    ai_order_escort(sim, &ctx->players_order);
    ctx->cease_fire = 0;
    ctx->noises_told = 0u;
    ctx->telling = 0;
    if (sim->player.unit_index >= 0 && (uint32_t)sim->player.unit_index < sim->unit_count)
        memcpy(ctx->mates_from, sim->mission.units[sim->player.unit_index].world_pos, sizeof ctx->mates_from);
    sim->crowd.count = sim->crowd.members = 0;
    memset(ctx->marine_pose, 0, sizeof ctx->marine_pose);
    memset(&ctx->player_pose, 0, sizeof ctx->player_pose);
    memset(ctx->pilot_pose, 0, sizeof ctx->pilot_pose);
    memset(ctx->suits, 0, sizeof ctx->suits);
    ctx->rng_at_load = seed;
    (void)ow_ua_build(&ctx->actors, &sim->mission, player_squad, &seed);
    ctx->actors.effects = &sim->effects;
    ctx->rng_after_load = seed;
    sim->rng_state = seed;
    /* the scan timer (+0xE0) starts on the load's draw */
    for (i = 0u; i < ctx->actors.squad_count; i++) {
        const ow_ua_squad *sq = &ctx->actors.squads[i];
        if (sq->mis_index >= 0 && sq->mis_index < (int32_t)OW_MIS_MAX_UNITS)
            ctx->units[sq->mis_index].scan_cd_ticks = (int32_t)sq->word_e0;
        ctx->own_order[i].given = sq->escort;
        ctx->own_order[i].order = ctx->players_order;
    }
}

/* 0x46E4AC, whichever copy of the player is the current one */
static void ai_let_player_go(ow_sim *sim)
{
    int32_t slot = sim->local_player_slot;
    sim->player.combat.body.held = 0u;
    if (slot >= 0 && (uint32_t)slot < OW_SIM_MAX_PLAYERS)
        sim->players[slot].combat.body.held = 0u;
}

/* Whether this one, an assassin or a flying berzerker, has the player */
static int ai_has_player(const ow_hy_laborer *l)
{
    return l->holding && (!l->flyer || l->has_player);
}

/* The squad whose members shots meet one by one, or NULL */
static ow_ua_squad *ai_shot_targets(ow_ai_ctx *ctx, uint32_t ui)
{
    int32_t s;
    ow_ua_squad *sq;
    if (!ctx || ui >= OW_MIS_MAX_UNITS || !ctx->actors_own[ui]) return NULL;
    s = ctx->actors.by_mis[ui];
    if (s < 0 || (uint32_t)s >= ctx->actors.squad_count) return NULL;
    sq = &ctx->actors.squads[s];
    return ow_ua_member_hits(sq->type) ? sq : NULL;
}

const ow_col_joint *ow_ai_suit_joint(const ow_sim *sim, const ow_dpc_scene *model)
{
    const ow_ai_ctx *ctx = sim ? sim->ai_ctx : NULL;
    int i;
    if (ctx != NULL && model != NULL)
        for (i = 0; i < OW_AI_SUIT_MODELS; i++)
            if (ctx->suits[i].model == model) return &ctx->suits[i].joint;
    return NULL;
}

/* A member's model, which is that of the unit's file or, in the player's
 * squad, the mission's suit for a man or a woman. Returns its bound, 0 when
 * nobody knows it. */
static int32_t ai_member_model(const ow_sim *sim, const ow_ua_squad *sq, int32_t m, const ow_dpc_scene **model)
{
    if (sq->mis_index == sim->player.unit_index) {
        const int female = sq->m[m].marine.female;
        *model = sim->suit_model[female];
        return sim->suit_radius[female];
    }
    *model = sim->actor_model[sq->mis_index];
    return sim->actor_radius[sq->mis_index];
}

/* Whether his visual is to be seen (its +0x0C): as long as he lives. A marine
 * who fell on his feet stays to be seen, and so does a queen until she is gone. */
static int ai_shown(const ow_ua_squad *sq, const ow_ua_member *mb)
{
    return mb->visual >= 0 && mb->visual < OW_UA_VISUALS &&
           (mb->alive || mb->marine.fallen || (ow_hy_queen_type(sq->type) && mb->hy.model.dirty));
}

/* How a member's model stands, for ow_col_pose_child and ow_col_pose_turn */
static ow_model_pose ai_pose(const ow_ai_ctx *ctx, const ow_ua_squad *sq, const ow_ua_member *mb)
{
    ow_model_pose pose;
    memset(&pose, 0, sizeof pose);
    pose.type = sq->type;
    pose.motion = mb->hy.motion.shown;
    pose.frame = mb->hy.motion.shown_frame;
    if (ow_hy_queen_type(sq->type)) {
        memcpy(pose.gun, mb->lab.queen.gun, sizeof pose.gun);
        pose.sunk = ctx->actors.queens[sq->type == 1270].sunk;
    }
    return pose;
}

static const ow_ua_squad *ai_squad_of(const ow_sim *sim, uint32_t ui)
{
    const ow_ai_ctx *ctx = sim ? sim->ai_ctx : NULL;
    if (ctx == NULL || ui >= OW_MIS_MAX_UNITS || ctx->actors.by_mis[ui] < 0) return NULL;
    return &ctx->actors.squads[ctx->actors.by_mis[ui]];
}

int ow_ai_member_count(const ow_sim *sim, uint32_t ui)
{
    const ow_ua_squad *sq = ai_squad_of(sim, ui);
    if (sq == NULL || !((const ow_ai_ctx *)sim->ai_ctx)->actors_own[ui]) return 0;
    return sq->members < OW_UA_MAX_MEMBERS ? sq->members : OW_UA_MAX_MEMBERS;
}

int ow_ai_out_of_sight(const ow_sim *sim, uint32_t ui)
{
    const ow_ua_squad *sq = ai_squad_of(sim, ui);
    return sq != NULL && !sq->materialized;
}

int ow_ai_is_mates(const ow_sim *sim, uint32_t ui)
{
    const ow_ua_squad *sq = ai_squad_of(sim, ui);
    return sq != NULL && sq->escort;
}

int ow_ai_next_mate(const ow_sim *sim, int32_t *ui, int *member, ow_ai_member_view *out)
{
    for (; *ui < (int32_t)sim->unit_count; ++*ui, *member = -1) {
        if (*ui >= 0 && ow_ai_is_mates(sim, (uint32_t)*ui) && ow_ai_member_get(sim, (uint32_t)*ui, ++*member, out))
            return 1;
    }
    return 0;
}

void ow_ai_lock_actors(const ow_sim *sim, int32_t side, ow_lock_actor *out, int32_t cap)
{
    const ow_ai_ctx *ctx = (const ow_ai_ctx *)sim->ai_ctx;
    int32_t m;
    uint32_t s;
    memset(out, 0, (size_t)cap * sizeof *out);
    for (s = 0u; ctx != NULL && s < ctx->actors.squad_count; s++) {
        const ow_ua_squad *sq = &ctx->actors.squads[s];
        if (!ctx->actors_own[sq->mis_index]) continue;
        for (m = 0; sq->first_actor >= 0 && m < sq->members && m < OW_UA_MAX_MEMBERS; m++) {
            const ow_ua_member *mb = &sq->m[m];
            ow_lock_actor *a = &out[sq->first_actor + m];
            if (sq->first_actor + m >= cap) break;
            a->there = mb->alive && mb->visual >= 0;
            a->friendly = sq->side == side;
            a->turret = sq->type == 1100;
            a->signature = mb->signature;
            memcpy(a->pos, mb->hy.pos, sizeof a->pos);
        }
    }
}

int32_t ow_ai_actor_unit(const ow_sim *sim, int32_t index)
{
    const ow_ai_ctx *ctx = (const ow_ai_ctx *)sim->ai_ctx;
    uint32_t s = 0u;
    return ctx != NULL && ow_ua_actor(&ctx->actors, index, &s) != NULL ? ctx->actors.squads[s].mis_index : -1;
}

int ow_ai_squad_command(ow_sim *sim, int32_t command)
{
    ow_ai_ctx *ctx = sim ? sim->ai_ctx : NULL;
    const ow_aim *target = sim ? &sim->player.combat.target : NULL;
    int32_t unit;
    if (ctx == NULL) return 0;
    unit = target->kind == OW_AIM_ACTOR ? ow_ai_actor_unit(sim, target->index) : -1;
    if (command == OW_ORD_ATTACK && unit < 0) command = OW_ORD_HUNT; /* 0x46F129 */
    return ow_marine_command(&ctx->actors, command, unit, sim->player.unit_index, sim->player.combat.gender,
                             &ctx->players_order, &ctx->cease_fire, &sim->rng_state);
}

int32_t ow_ai_squad_wish(const ow_sim *sim, int *cease_fire)
{
    const ow_ai_ctx *ctx = (const ow_ai_ctx *)sim->ai_ctx;
    if (cease_fire != NULL) *cease_fire = ctx != NULL && ctx->cease_fire;
    return ctx != NULL ? ctx->players_order.command : OW_ORD_ESCORT;
}

int ow_ai_member_get(const ow_sim *sim, uint32_t ui, int member, ow_ai_member_view *out)
{
    const ow_ua_squad *sq = ai_squad_of(sim, ui);
    const ow_ai_ctx *ctx;
    const ow_ua_member *mb;
    ow_model_pose pose;
    if (member < 0 || member >= ow_ai_member_count(sim, ui)) return 0;
    ctx = (const ow_ai_ctx *)sim->ai_ctx;
    mb = &sq->m[member];
    pose = ai_pose(ctx, sq, mb);
    memset(out, 0, sizeof *out);
    out->id = -1;
    out->alive = mb->alive;
    out->shown = ai_shown(sq, mb);
    memcpy(out->pos, mb->hy.pos, sizeof out->pos);
    memcpy(out->visual_pos, mb->hy.model.pos, sizeof out->visual_pos);
    if (out->shown) memcpy(out->visual_ang, ctx->actors.vis_ang[mb->visual], sizeof out->visual_ang);
    out->signature = mb->signature;
    out->marine = ow_marine_type(sq->type);
    out->hp = out->marine ? mb->marine.hp : mb->lab.hp;
    out->motion = pose.motion;
    out->frame = pose.frame;
    memcpy(out->gun, pose.gun, sizeof out->gun);
    out->sunk = pose.sunk;
    if (out->marine) {
        const ai_marine_pose *root = &ctx->marine_pose[ctx->actors.by_mis[ui]][member];
        out->female = mb->marine.female;
        out->number = mb->marine.number;
        out->id = sq->escort && out->number >= 0 && out->number < 5 ? ctx->actors.marines.mates[out->number] : -1;
        out->clip = root->valid ? root->clip : !mb->alive ? OW_MARINE_CLIP_DEAD
                  : mb->marine.clip < 30 ? mb->marine.clip : 0;
        out->clip_time = root->valid ? root->time : 0;
        out->gliding = mb->marine.mode == OW_MARINE_GLIDE;
        out->thrust = mb->marine.thrust;
    }
    return 1;
}

int ow_ai_shot_contact(const ow_sim *sim, uint32_t ui, int spared, int32_t extra,
                       const int32_t start[3], const int32_t end[3], int32_t hit_pos[3])
{
    const ow_ua_squad *sq = sim ? ai_shot_targets(sim->ai_ctx, ui) : NULL;
    int32_t m;
    if (!sq || !sq->materialized) return OW_AI_SQUAD_ONLY;
    for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; m++) {
        const ow_dpc_scene *model;
        const int32_t radius = ai_member_model(sim, sq, m, &model);
        if (radius <= 0) return OW_AI_SQUAD_ONLY;
        if (m == spared || !ow_ua_member_contact(&sq->m[m], radius, extra, model, ow_ai_suit_joint(sim, model),
                                                 start, end))
            continue;
        /* 0x48257C centers the blast with the hit actor's live +0x24
         * position, even if the visual still represents its prior pose. */
        memcpy(hit_pos, sq->m[m].hy.pos, 3 * sizeof *hit_pos);
        return m;
    }
    return -1;
}

void ow_ai_spawn_impacts(ow_sim *sim, const int32_t pos[3], int count, int type)
{
    ow_ai_ctx *ctx = sim ? sim->ai_ctx : NULL;
    if (ctx) ow_ua_spawn_impacts(&ctx->actors, pos, count, type, &sim->rng_state);
}

/* 0x4548AD, after the damage event. The next actual squad update
 * calls 0x413FE0 and draws its interval at 0x411F10 or 0x4120D5. */
void ow_ai_reset_target_scan(ow_sim *sim, uint32_t ui)
{
    ow_ai_ctx *ctx = sim ? sim->ai_ctx : NULL;
    if (ctx && ui < sim->unit_count && ui < OW_MIS_MAX_UNITS)
        ctx->units[ui].scan_cd_ticks = 0;
}

/* player_squad_turns (0x414804): the player's squad is on nobody's side from
 * now on, attacks him, and looks for a target at once. */
static void ai_squad_turns(ow_sim *sim, ow_ai_ctx *ctx, uint32_t ui)
{
    ow_sim_unit *u = &sim->units[ui];
    ow_hy_order_view *order = &ctx->own_order[ctx->actors.by_mis[ui]].order;
    u->side = 2;
    memcpy(u->pos, ctx->mates_from, sizeof u->pos);
    memset(order, 0, sizeof *order);
    order->command = OW_ORD_ATTACK;
    order->nav[0] = (uint8_t)sim->player.unit_index;
    ai_actor_scan(sim, ctx, ui, order);
}

/* Somebody of a squad, and what his unit hears of him */
typedef struct ai_member_ref {
    ow_sim *sim;
    uint32_t ui;
    int member;
} ai_member_ref;

static void ai_member_target(void *user, int32_t index)
{
    const ai_member_ref *who = (const ai_member_ref *)user;
    ow_panel_note_hit(&who->sim->picture.panel, OW_HIT_ACTOR, index);
}

static void ai_member_hit(void *user, int32_t lost)
{
    const ai_member_ref *who = (const ai_member_ref *)user;
    ow_sim_unit_hit(who->sim, who->ui, lost);
}

/* Whoever dies is in nobody's way from that moment on (0x45451D): a shot comes
 * before the player's step in an update. */
static void ai_crowd_leaves(ow_col_crowd *crowd, int32_t squad, int32_t member)
{
    int i, n = 0;
    for (i = 0; i < crowd->count; i++) {
        if (crowd->visuals[i].squad == squad && crowd->visuals[i].member == member) continue;
        if (n != i) crowd->visuals[n] = crowd->visuals[i];
        n++;
    }
    crowd->members -= crowd->count - n;
    crowd->count = n;
}

static void ai_member_died(void *user)
{
    const ai_member_ref *who = (const ai_member_ref *)user;
    ow_ai_ctx *ctx = who->sim->ai_ctx;
    ow_ua_squad *sq = &ctx->actors.squads[ctx->actors.by_mis[who->ui]];
    ow_hy_laborer *l = &sq->m[who->member].lab;
    ai_crowd_leaves(&who->sim->crowd, ctx->actors.by_mis[who->ui], who->member);
    if (l->holding) {
        /* 0x41A624, the assassins' vtable +0x30. The flying berzerker has no
         * such thing: in the original, whoever it had would never move of his
         * own accord again, the player neither. A marine does all the same,
         * and only is not seized any more, which stays so here. */
        uint32_t s = 0;
        if (ai_has_player(l))
            ai_let_player_go(who->sim);
        else if (ow_ua_actor(&ctx->actors, l->captive, &s) != NULL && !ow_marine_type(ctx->actors.squads[s].type))
            (void)ow_ua_grip(&ctx->actors, l->captive, 0);
        l->holding = 0;
    }
    if (sq->over) ow_sim_unit_dies(who->sim, who->ui);
}

/* The damage slot (vtable +0x08) of a member, attached or not. Returns what
 * he lost. */
static int32_t ai_hurt_member(ow_sim *sim, uint32_t ui, int member, const ow_ai_hit *hit)
{
    ow_ai_ctx *ctx = sim->ai_ctx;
    const uint32_t s = (uint32_t)ctx->actors.by_mis[ui];
    const int invulnerable = sim->units[ui].invulnerable;
    ai_member_ref who = {sim, ui, member};
    const ow_ua_witness told = {ai_member_hit, ai_member_died, &who, ai_member_target};
    const int32_t lost = ow_ua_member_damage(&ctx->actors, s, member, hit->damage, hit->least, sim->units[ui].armor,
                               invulnerable, &sim->rng_state, &told);
    if (lost > 0 && !ctx->actors.squads[s].m[member].alive)
        ow_peers_kills(sim, ctx->actors.squads[s].type, ctx->actors.squads[s].first_actor + member);
    if (!invulnerable) ow_ai_reset_target_scan(sim, ui); /* 0x4548AD */
    return lost;
}

/* 0x4549E0: on another machine he has died, and so he does here */
void ow_ai_member_dies(ow_sim *sim, int32_t type, int32_t actor)
{
    ow_ai_ctx *ctx = sim->ai_ctx;
    uint32_t s = 0u;
    const ow_ua_member *mb = ctx != NULL ? ow_ua_actor(&ctx->actors, actor, &s) : NULL;
    ai_member_ref who;
    if (mb == NULL || !mb->alive || ctx->actors.squads[s].type != type) return;
    who.sim    = sim;
    who.ui     = (uint32_t)ctx->actors.squads[s].mis_index;
    who.member = (int)(mb - ctx->actors.squads[s].m);
    ow_ua_member_die(&ctx->actors, s, who.member, &sim->rng_state);
    ai_member_died(&who);
}

int ow_ai_kill(ow_sim *sim, uint32_t ui)
{
    ow_ai_ctx *ctx = sim ? sim->ai_ctx : NULL;
    ai_member_ref who = {sim, ui, 0};
    ow_ua_squad *sq;
    int32_t s;
    if (ctx == NULL || ui >= OW_MIS_MAX_UNITS || (s = ctx->actors.by_mis[ui]) < 0) return 0;
    sq = &ctx->actors.squads[s];
    if (!ctx->actors_own[ui]) {
        /* the port moves it as a whole: they are around the place it has come to */
        ow_ua_place(&ctx->actors, (uint32_t)s, sim->units[ui].pos, sq->ang);
        for (who.member = 0; who.member < sq->members && who.member < OW_UA_MAX_MEMBERS; who.member++) {
            ow_hy_actor *a = &sq->m[who.member].hy;
            memcpy(a->model.pos, a->pos, sizeof a->model.pos);
            a->model.dirty = a->has_model;
        }
    }
    for (who.member = 0; who.member < sq->members && who.member < OW_UA_MAX_MEMBERS; who.member++) {
        if (!sq->m[who.member].alive) continue;
        ow_ua_member_die(&ctx->actors, (uint32_t)s, who.member, &sim->rng_state);
        ai_member_died(&who);
    }
    return 1;
}

void ow_ai_activate(ow_sim *sim, uint32_t ui)
{
    ow_ai_ctx *ctx = sim ? sim->ai_ctx : NULL;
    int32_t s;
    if (ctx == NULL || ui >= OW_MIS_MAX_UNITS || (s = ctx->actors.by_mis[ui]) < 0) return;
    ow_ua_revive(&ctx->actors, (uint32_t)s, sim->units[ui].pos,
                 ow_unit_stats_get((uint16_t)sim->units[ui].type_id).max_hp);
    if (sim->units[ui].lod_materialized) ctx->units[ui].lod_cd_ticks = 90;
    sim->units[ui].lod_materialized = 0;
    ctx->units[ui].scan_cd_ticks = 0;
    ctx->units[ui].abstract_cd_ticks = 0;
}

void ow_ai_join_player(ow_sim *sim, uint32_t ui)
{
    ow_ai_ctx *ctx = sim ? sim->ai_ctx : NULL;
    if (ctx == NULL) return;
    ctx->actors.marines.mates[0] = 4; /* 0xA04650: whoever joins is La Diabla */
    if (ui < OW_MIS_MAX_UNITS && ctx->actors.by_mis[ui] >= 0)
        ctx->actors.squads[ctx->actors.by_mis[ui]].escort = 1;
}

void ow_ai_touched(ow_sim *sim, uint32_t ui, int member, const ow_ai_hit *hit)
{
    ow_ai_ctx *ctx = sim ? sim->ai_ctx : NULL;
    const ow_ua_squad *sq = ctx != NULL ? ai_shot_targets(ctx, ui) : NULL;
    uint8_t mates[OW_UNIT_LOAD_MAX_SQUADS];
    uint32_t k;
    if (sq == NULL || member < 0 || member >= sq->members || member >= OW_UA_MAX_MEMBERS || !ow_marine_type(sq->type)) return;
    for (k = 0; k < ctx->actors.squad_count; k++) mates[k] = ctx->actors.squads[k].escort != 0;
    if (ow_marine_notice(&ctx->actors, (uint32_t)ctx->actors.by_mis[ui], member, hit->weapon, hit->by_player, hit->side,
                         &sim->rng_state))
        for (k = 0; k < ctx->actors.squad_count; k++)
            if (mates[k]) ai_squad_turns(sim, ctx, (uint32_t)ctx->actors.squads[k].mis_index);
}

void ow_ai_hurt(ow_sim *sim, uint32_t ui, int member, const ow_ai_hit *hit)
{
    const ow_ua_squad *sq = sim ? ai_shot_targets(sim->ai_ctx, ui) : NULL;
    if (sq != NULL && member >= 0 && member < sq->members && member < OW_UA_MAX_MEMBERS)
        ai_hurt_member(sim, ui, member, hit);
}

void ow_ai_carry(ow_sim *sim, uint32_t ui, int member, const int32_t pos[3])
{
    ow_ua_squad *sq = sim ? ai_shot_targets(sim->ai_ctx, ui) : NULL;
    if (sq != NULL && member >= 0 && member < sq->members && member < OW_UA_MAX_MEMBERS)
        memcpy(sq->m[member].hy.pos, pos, sizeof sq->m[member].hy.pos);
}

int ow_ai_blast(ow_sim *sim, uint32_t ui, int32_t blast[3], int32_t radius,
                ow_ai_blast_kind kind, const ow_ai_hit *hit)
{
    ow_ua_squad *sq = sim ? ai_shot_targets(sim->ai_ctx, ui) : NULL;
    int32_t m;
    if (!sq || !sq->materialized) return 0;
    /* 0x4AB374 and 0x425F2C test each attached member separately. */
    for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; m++) {
        const ow_ua_member *mb = &sq->m[m];
        const ow_dpc_scene *model;
        const int32_t size = ai_member_model(sim, sq, m, &model);
        if (size <= 0) return 0;
        if (!mb->alive || mb->visual < 0 ||
            (kind == OW_AI_BLAST_STRUCTURE && ow_proj_dist_approx(mb->hy.pos, blast) > radius + size) ||
            !ow_proj_splash_can_hit(&sim->dpc, blast, mb->hy.pos, radius, size, kind == OW_AI_BLAST_MINE))
            continue;
        ow_ai_hurt(sim, ui, m, hit);
    }
    return 1;
}

int32_t ow_ai_actor_health(const ow_sim *sim, int32_t index, int32_t pos[3], int32_t *maximum)
{
    const ow_ai_ctx *ctx = sim->ai_ctx;
    uint32_t s = 0u;
    const ow_ua_member *mb = ctx ? ow_ua_actor(&ctx->actors, index, &s) : NULL;
    const int slot = sim->peers != NULL ? ow_ai_actor_player(sim, index) : -1;
    if (slot >= 0) {
        memcpy(pos, sim->players[slot].combat.place, sizeof sim->players[slot].combat.place);
        *maximum = sim->players[slot].max_hp;
        return sim->players[slot].hp;
    }
    if (mb == NULL || !mb->alive) return 0;
    memcpy(pos, mb->hy.pos, sizeof mb->hy.pos);
    if (ow_marine_type(ctx->actors.squads[s].type)) {
        *maximum = 50;
        return mb->marine.hp;
    }
    *maximum = mb->lab.max_hp;
    return mb->lab.hp;
}

/* The list of actors (0x64B1DC) has the squads' members first, and then the player. In a network
 * game all eight slots come, whoever is there (0x4356C9). */
int32_t ow_ai_player_actor(const ow_sim *sim, int slot)
{
    const ow_ai_ctx *ctx = sim ? sim->ai_ctx : NULL;
    return (ctx != NULL ? ctx->actors.actors : 0) + (sim != NULL && sim->peers != NULL ? slot : 0);
}

int ow_ai_actor_player(const ow_sim *sim, int32_t index)
{
    const int32_t at = index - ow_ai_player_actor(sim, 0);
    if (sim == NULL || sim->ai_ctx == NULL) return -1;
    if (sim->peers == NULL) return at == 0 ? sim->local_player_slot : -1;
    return at >= 0 && at < (int32_t)OW_SIM_MAX_PLAYERS ? (int)at : -1;
}

/* Whom the squads take for the player: whoever has the first slot (0x472714), on every machine */
static const ow_sim_remote_player *ai_the_player(const ow_sim *sim)
{
    return &sim->players[sim->peers != NULL ? 0 : sim->local_player_slot];
}

int ow_ai_actor_pos(const ow_sim *sim, int32_t index, int32_t out[3])
{
    const int slot = ow_ai_actor_player(sim, index);
    if (sim == NULL || sim->ai_ctx == NULL) return 0;
    if (slot < 0 || sim->peers == NULL) return ow_ua_actor_pos(&((ow_ai_ctx *)sim->ai_ctx)->actors, index, out);
    memcpy(out, sim->players[slot].pos, sizeof sim->players[slot].pos);
    return 1;
}

/* The same for ow_hy_world */
static int ai_actor_pos(void *user, int32_t index, int32_t out[3])
{
    return ow_ai_actor_pos((const ow_sim *)user, index, out);
}

static int ai_actor_ang(void *user, int32_t index, int16_t out[3])
{
    const ow_sim *sim = (const ow_sim *)user;
    const int slot = ow_ai_actor_player(sim, index);
    if (slot < 0 || sim->peers == NULL) return ow_ua_actor_ang(&((ow_ai_ctx *)sim->ai_ctx)->actors, index, out);
    memcpy(out, sim->players[slot].combat.body.angles, sizeof sim->players[slot].combat.body.angles);
    return 1;
}

static int ai_actor_grip(void *user, int32_t index, int hold)
{
    return ow_ua_grip(&((ow_ai_ctx *)((ow_sim *)user)->ai_ctx)->actors, index, hold);
}

static void ai_actor_carry(void *user, int32_t index, const int32_t pos[3], const int16_t ang[3])
{
    ow_ua_carry(&((ow_ai_ctx *)((ow_sim *)user)->ai_ctx)->actors, index, pos, ang);
}

static int ai_member_arrivals(const ow_sim *sim, uint32_t ui, const int32_t nav[3],
                              int32_t radius, int *handled, uint32_t *mask)
{
    const ow_ai_ctx *ctx;
    const ow_ua_squad *sq;
    int32_t s;
    if (handled != NULL)
        *handled = 0;
    if (sim == NULL || sim->ai_ctx == NULL || ui >= OW_MIS_MAX_UNITS)
        return 0;
    ctx = (const ow_ai_ctx *)sim->ai_ctx;
    s = ctx->actors.by_mis[ui];
    if (s < 0 || !ctx->actors_own[ui])
        return 0;
    sq = &ctx->actors.squads[s];
    if (!sq->materialized)
        return 0;
    if (handled != NULL)
        *handled = 1;
    return ow_ua_waypoint_arrivals(sq, nav, radius, mask);
}

int ow_ai_squad_arrived(const ow_sim *sim, uint32_t ui, const int32_t nav[3],
                        int32_t radius, int *handled)
{
    /* A standalone query tests current proximity without committing an
     * arrival to the squad's active order. */
    uint32_t mask = 0;
    return ai_member_arrivals(sim, ui, nav, radius, handled, &mask);
}

void ow_ai_load_actors(ow_sim *sim, uint32_t rng_at_load)
{
    ow_ai_ctx *ctx;
    if (sim == NULL || sim->ai_ctx == NULL)
        return;
    ctx = (ow_ai_ctx *)sim->ai_ctx;
    memset(ctx->actors_own, 0, sizeof ctx->actors_own);
    /* The direct mission loader has already rolled the player's model
     * (mission.c:10335). The snapshot is taken before the first unit draw. */
    if (!sim->mission.multiplayer) {
        sim->player.combat.gender = (int)((rng_at_load >> 16) & 1u);
        ow_sim_sync_local_player_to_slot(sim);
    }
    ai_build_actors(sim, ctx, rng_at_load);
}

int ow_ai_actor_load_stats(const ow_sim *sim, uint32_t *begin, uint32_t *end, uint32_t *draws)
{
    const ow_ai_ctx *ctx;
    if (sim == NULL || sim->ai_ctx == NULL || begin == NULL || end == NULL || draws == NULL)
        return -1;
    ctx = (const ow_ai_ctx *)sim->ai_ctx;
    *begin = ctx->rng_at_load;
    *end = ctx->rng_after_load;
    *draws = ctx->actors.load_draws;
    return 0;
}

void ow_ai_reset(ow_sim *sim)
{
    ow_ai_ctx *ctx;
    uint32_t i;

    if (sim == NULL) return;
    if (sim->ai_ctx == NULL) {
        if (ow_ai_init(sim) != 0) return;
    }
    ctx = (ow_ai_ctx *)sim->ai_ctx;
    memset(ctx, 0, sizeof(*ctx));

    /* The load's rand() draws and the members they made, on the sim's
     * generator, as mission_load_entities makes them before tick 0 */
    ai_build_actors(sim, ctx, sim->rng_state);

    for (i = 0u; i < sim->unit_count && i < OW_MIS_MAX_UNITS; i++) {
        ow_sim_unit *u = &sim->units[i];
        ow_unit_class_spec spec = ow_unit_stats_get((uint16_t)u->type_id);
        uint32_t sq = (u->squad_size > 0u) ? (uint32_t)u->squad_size : 1u;

        u->class_code       = spec.class_code;
        u->armor            = spec.armor;
        u->radar_sig        = spec.radar_sig;
        /* The LOD pass must attach wingmen too, assigning actual visual slots. */
        u->lod_materialized = 0;
        u->target_unit      = -1;
        u->target_player    = -1;
        u->ai_state         = 0;
        u->fire_sig_ticks   = 0;
        if (sim->has_dpc && sim->dpc.raw_data != NULL) {
            int32_t wid = ai_unit_primary_weapon(sim, i, &spec);
            int32_t base_cd = (wid >= 0) ? ai_get_weapon_params(wid).cd_ticks : 60;
            u->fire_cd_ticks = base_cd + (int32_t)(ow_sim_next_rand(sim) & 0x3Fu);
        } else {
            u->fire_cd_ticks = 15 + (int32_t)(ow_sim_next_rand(sim) & 0x1Fu);
        }

        if (!u->is_player && (int32_t)i != sim->player.unit_index) {
            u->max_hp = spec.max_hp * (int32_t)sq;
            if (u->max_hp < 1) u->max_hp = 1;
            if ((u->flags & 0x08u) != 0u) {
                u->hp = u->max_hp / 3;
                if (u->hp < 1) u->hp = 1;
            } else {
                u->hp = u->max_hp;
            }
        } else if (u->wingman_count > 0) {
            /* a man's armour and a woman's are the same in every suit */
            u->armor            = ow_unit_stats_get((uint16_t)ow_marine_mate_type(sim->mission.suit, 0)).armor;
            u->max_hp           = 50 * u->wingman_count;
            u->hp               = u->max_hp;
            u->alive            = 1;
            u->active           = 1;
            u->fire_cd_ticks    = 20;
        }

        ctx->units[i].lod_cd_ticks      = 0;
        ctx->units[i].abstract_cd_ticks = 0;
        ctx->units[i].home_pos[0]       = u->pos[0];
        ctx->units[i].home_pos[1]       = u->pos[1];
        ctx->units[i].home_pos[2]       = u->pos[2];
        ctx->units[i].evade_sign        = ((i & 1u) != 0u) ? 1 : -1;
        ctx->units[i].shots_fired       = 0u;
    }
}

/* ---------------------------------------------------------------------------
 * 4. Player Damage Bridge & DPC Special Volumes Evaluator
 * --------------------------------------------------------------------------- */

static void ai_apply_damage_to_player(ow_sim *sim, int player_slot,
                                      int32_t raw_dmg, int32_t min_dmg,
                                      float dir_x, float dir_y, float dir_z)
{
    int dealt;

    if (sim == NULL || raw_dmg <= 0) return;

#if defined(OW_STAGE2_HAVE_COMBAT) && OW_STAGE2_HAVE_COMBAT
    if (player_slot == sim->local_player_slot) {
        ow_sim_sync_local_player_to_slot(sim);
    }
#endif
    dealt = ow_combat_apply_player_hit(sim, player_slot, raw_dmg, min_dmg,
                                       -1, dir_x, dir_y, dir_z);
#if defined(OW_STAGE2_HAVE_COMBAT) && OW_STAGE2_HAVE_COMBAT
    (void)dealt;
    if (player_slot == sim->local_player_slot) {
        ow_sim_sync_slot_to_local_player(sim);
    }
#else
    /* Fallback when Stage 2 Combat is stubbed: exact retail armor absorption
     * (mission.c:7991-8247: armor_loss = (raw+3)/5; eff = max(min, raw - armor)). */
    if (dealt == 0) {
        int32_t *hp_ptr = NULL;
        int32_t *ar_ptr = NULL;
        int32_t armor_loss, eff;
        ow_sim_audio_event aev;

        if (player_slot == sim->local_player_slot) {
            hp_ptr = &sim->player.hp;
            ar_ptr = &sim->player.armor;
        } else if (player_slot >= 0 && (uint32_t)player_slot < OW_SIM_MAX_PLAYERS &&
                   sim->players[player_slot].active) {
            hp_ptr = &sim->players[player_slot].hp;
            ar_ptr = &sim->players[player_slot].armor;
        }
        if (hp_ptr == NULL || *hp_ptr <= 0) return;

        armor_loss = (raw_dmg + 3) / 5;
        eff = raw_dmg - *ar_ptr;
        if (eff < min_dmg) eff = min_dmg;
        if (eff < 0) eff = 0;

        *ar_ptr -= armor_loss;
        if (*ar_ptr < 0) *ar_ptr = 0;
        *hp_ptr -= eff;
        if (*hp_ptr < 0) *hp_ptr = 0;

        if (player_slot == sim->local_player_slot) {
            if (sim->player.unit_index >= 0 && (uint32_t)sim->player.unit_index < sim->unit_count &&
                sim->units[sim->player.unit_index].wingman_count <= 0) {
                sim->units[sim->player.unit_index].hp = sim->player.hp;
                if (sim->player.hp <= 0) {
                    sim->units[sim->player.unit_index].alive = 0;
                }
            }
            if (sim->player.hp <= 0 && !sim->mission.multiplayer &&
                sim->mission_result == OW_MISSION_RUNNING) {
                ow_sim_ends(sim, OW_MISSION_FAILED, 0);
            }
            ow_sim_sync_local_player_to_slot(sim);
        } else {
            if (*hp_ptr <= 0) sim->players[player_slot].alive = 0;
        }

        if (eff > 0) ow_sound(sim, 0x31, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, sim->players[player_slot].pos);
    }
#endif
}

/* ---------------------------------------------------------------------------
 * 5. LOD-9 Materialization, Target Scoring, Orders 0..12 & Combat
 * --------------------------------------------------------------------------- */

static int32_t ai_player_effective_sig(const ow_sim *sim, int player_slot)
{
    static const int32_t k_suit_sig[5] = { 100, 200, 400, 300, 400 };
    const ow_player_combat_ext *c;
    int32_t sig;

    if (player_slot == sim->local_player_slot) {
        c = &sim->player.combat;
        if (sim->player.cloak_ms > 0) {
            return 0;
        }
    } else if (player_slot >= 0 && (uint32_t)player_slot < OW_SIM_MAX_PLAYERS) {
        c = &sim->players[player_slot].combat;
    } else {
        return 0;
    }

    if (c->cloak_ticks > 0) {
        return 0;
    }
    if (c->radar_sig > 0) {
        sig = c->radar_sig;
    } else {
        int sc = c->suit_class;
        if (sc < 0 || sc > 4) sc = 1;
        sig = k_suit_sig[sc];
    }
    if (c->sensor_shield_ticks > 0) {
        sig /= 2;
    }
    return sig;
}

/* The selector's transitions move the member actors: they give back and
 * take visuals in the original's order (0x412760) */
typedef struct ai_lod_user {
    ow_sim    *sim;
    ow_ai_ctx *ctx;
} ai_lod_user;

static int ai_lod_materialize(void *user, uint32_t ui)
{
    ai_lod_user *lu = (ai_lod_user *)user;
    int32_t s = lu->ctx->actors.by_mis[ui];
    if (s < 0)
        return 1;
    if (!ow_ua_materialize(&lu->ctx->actors, (uint32_t)s, ai_squad_from(lu->sim, lu->ctx, ui),
                           lu->ctx->actors.squads[s].ang))
        return 0;
    /* 0x412494: each live member resumes at the abstract squad's nav. */
    ow_ua_resume_route(&lu->ctx->actors.squads[s], lu->sim->units[ui].route_step);
    lu->ctx->actors_own[ui] = 1;
    return 1;
}

static void ai_lod_dematerialize(void *user, uint32_t ui)
{
    ai_lod_user *lu = (ai_lod_user *)user;
    int32_t s = lu->ctx->actors.by_mis[ui];
    if (s < 0)
        return;
    ow_ua_dematerialize(&lu->ctx->actors, (uint32_t)s);
    lu->ctx->actors_own[ui] = 0;
}

static void ai_step_lod9(ow_sim *sim, ow_ai_ctx *ctx, int32_t dt_ticks)
{
    ai_lod_user lu;
    ow_units_lod_ops ops;
    int32_t focus_pts[OW_SIM_MAX_PLAYERS][3];
    uint32_t focus_cnt = 0u;
    ow_units_lod_entry entries[OW_MIS_MAX_UNITS];
    uint32_t i, n;

    /* Gather active player focus points. The original has one, the first player's (0x472714). */
    memcpy(focus_pts[focus_cnt], sim->peers != NULL ? ai_the_player(sim)->pos : sim->player.pos, sizeof focus_pts[0]);
    focus_cnt++;
    for (i = 0u; i < OW_SIM_MAX_PLAYERS && focus_cnt < OW_SIM_MAX_PLAYERS && sim->peers == NULL; i++) {
        if ((int32_t)i == sim->local_player_slot) continue;
        if (sim->players[i].active && sim->players[i].alive) {
            focus_pts[focus_cnt][0] = sim->players[i].pos[0];
            focus_pts[focus_cnt][1] = sim->players[i].pos[1];
            focus_pts[focus_cnt][2] = sim->players[i].pos[2];
            focus_cnt++;
        }
    }

    n = (sim->unit_count < OW_MIS_MAX_UNITS) ? sim->unit_count : OW_MIS_MAX_UNITS;
    for (i = 0u; i < n; i++) {
        const ow_sim_unit *u = &sim->units[i];
        int is_wing = ctx->actors.by_mis[i] >= 0 && ctx->actors.squads[ctx->actors.by_mis[i]].escort;
        entries[i].pos[0]          = is_wing ? sim->player.pos[0] : u->pos[0];
        entries[i].pos[1]          = is_wing ? sim->player.pos[1] : u->pos[1];
        entries[i].pos[2]          = is_wing ? sim->player.pos[2] : u->pos[2];
        entries[i].active          = u->active;
        entries[i].alive           = u->alive;
        entries[i].is_player_squad = is_wing ? 1 : 0;
        /* the squads the original's load made (not a lone player's unit) */
        entries[i].eligible        = (ctx->actors.by_mis[i] >= 0) ? 1 : 0;
        entries[i].materialized    = u->lod_materialized;
        entries[i].lod_cd_ticks    = ctx->units[i].lod_cd_ticks;
    }

    /* Exact 0x412760 LOD-9 selection via ow_units_core */
    lu.sim = sim;
    lu.ctx = ctx;
    ops.materialize = ai_lod_materialize;
    ops.dematerialize = ai_lod_dematerialize;
    ops.user = &lu;
    ow_units_core_lod9_select_ops(entries, n, &focus_pts[0][0], focus_cnt,
                                  dt_ticks, &ops);

    for (i = 0u; i < n; i++) {
        sim->units[i].lod_materialized = entries[i].materialized;
        ctx->units[i].lod_cd_ticks     = entries[i].lod_cd_ticks;
    }
}

/* squad_acquire_target (0x413FE0) scans individual actors of other sides, the
 * squads' in creation order and then the players. A detached actor keeps its
 * last position and signal. Only the squad itself travels during an abstract
 * move. 0x414025 checks the actor's life, not the squad's active bit. A flyer
 * that left the map can still be selected at its last position. Attack adds
 * 200 even for a silent actor, but only for a squad's member (0x414138). */
static void ai_actor_scan(ow_sim *sim, ow_ai_ctx *ctx, uint32_t ui, const ow_hy_order_view *ord)
{
    ow_sim_unit *u = &sim->units[ui];
    ow_ua_squad *sq = &ctx->actors.squads[ctx->actors.by_mis[ui]];
    const int32_t *origin = ai_squad_from(sim, ctx, ui);
    int32_t best = 0, index = -1, score;
    uint32_t i;
    int slot;
    u->target_unit = u->target_player = -1;
    for (i = 0; i < ctx->actors.squad_count; i++) {
        const ow_ua_squad *other = &ctx->actors.squads[i];
        int32_t m, ordered;
        if (other->side == sq->side || other->mis_index < 0 ||
            (uint32_t)other->mis_index >= sim->unit_count ||
            !sim->units[other->mis_index].alive)
            continue;
        ordered = ord->command == OW_ORD_ATTACK && ord->nav[0] == other->mis_index;
        for (m = 0; m < other->members && m < OW_UA_MAX_MEMBERS; m++) {
            const ow_ua_member *mb = &other->m[m];
            int32_t actor = other->first_actor + m;
            if (!mb->alive) continue;
            score = ow_units_core_target_score(mb->signature, origin, mb->hy.pos,
                        sq->target_kind == 1u && sq->target_index == actor, ordered);
            if (score > best) {
                best = score;
                index = actor;
                u->target_unit = other->mis_index;
            }
        }
    }
    for (slot = 0; slot < (int)OW_SIM_MAX_PLAYERS; slot++) {
        const ow_sim_remote_player *rp = &sim->players[slot];
        const int32_t actor = ow_ai_player_actor(sim, slot);
        if (sim->peers == NULL ? slot != sim->local_player_slot || sq->side == 0 || sim->player.hp <= 0
                               : !rp->active || rp->hp <= 0 || rp->combat.team == sq->side)
            continue;
        score = ow_units_core_target_score(sim->peers == NULL ? sim->player.combat.radar_sig : rp->combat.radar_sig, origin,
                    sim->peers == NULL ? sim->player.pos : rp->pos,
                    sq->target_kind == 1u && sq->target_index == actor, 0);
        if (score > best) {
            best = score;
            index = actor;
            u->target_unit = -1;
            u->target_player = slot;
        }
    }
    sq->target_kind = index >= 0 ? 1u : 0u;
    sq->target_index = (int16_t)(index >= 0 ? index : 0);
}

static void ai_acquire_target(ow_sim *sim, uint32_t ui)
{
    ow_sim_unit *u = &sim->units[ui];
    const ow_mis_unit *mu = &sim->mission.units[ui];
    const ow_mis_unit_order *ord = NULL;
    uint8_t cmd = 255u;
    int32_t best_score = 0;
    int32_t best_unit = -1;
    int32_t best_player = -1;
    uint32_t j;

    if (u->active_order >= 0 && (uint32_t)u->active_order < mu->order_count) {
        ord = &mu->orders[u->active_order];
        cmd = ord->command;
    }

    /* Neutral units do not acquire targets */
    if (u->side == 2) {
        u->target_unit   = -1;
        u->target_player = -1;
        return;
    }

    /* 1. Evaluate opposing AI units (including active SP player wingman squad) */
    for (j = 0u; j < sim->unit_count && j < OW_MIS_MAX_UNITS; j++) {
        const ow_sim_unit *cand = &sim->units[j];
        int32_t csig, score;
        int is_ord3;

        if (j == ui || !cand->active || !cand->alive) continue;
        if ((cand->is_player || (int32_t)j == sim->player.unit_index) &&
            cand->wingman_count <= 0) {
            continue;
        }
        if (cand->side == u->side || cand->side == 2) continue;

        csig = cand->radar_sig;
        if (cand->fire_sig_ticks > 0) {
            csig += OW_COMBAT_SHOT_SIG;
        }
        is_ord3 = (ord != NULL && cmd == OW_ORD_ATTACK && ord->target == 0u &&
                   ord->params[0] == (int32_t)j &&
                   (int32_t)j != sim->player.unit_index);
        score = ow_units_core_target_score(csig, u->pos, cand->pos,
                                           u->target_unit == (int32_t)j, is_ord3);

        if (score > best_score) {
            best_score  = score;
            best_unit   = (int32_t)j;
            best_player = -1;
        }
    }

    /* 2. Evaluate active players (side 0 -> hostile to side 1 enemies) */
    if (u->side == 1) {
        for (j = 0u; j < OW_SIM_MAX_PLAYERS; j++) {
            int32_t ppos[3];
            int32_t psig, score;
            int alive = 0, is_ord3;

            if ((int32_t)j == sim->local_player_slot) {
                if (sim->player.hp > 0) {
                    alive = 1;
                    ppos[0] = sim->player.pos[0];
                    ppos[1] = sim->player.pos[1];
                    ppos[2] = sim->player.pos[2];
                }
            } else if (sim->players[j].active && sim->players[j].alive && sim->players[j].hp > 0) {
                alive = 1;
                ppos[0] = sim->players[j].pos[0];
                ppos[1] = sim->players[j].pos[1];
                ppos[2] = sim->players[j].pos[2];
            }
            if (!alive) continue;

            psig = ai_player_effective_sig(sim, (int)j);
            if (psig <= 0) continue;

            is_ord3 = (ord != NULL && cmd == OW_ORD_ATTACK && ord->target == 0u &&
                       sim->player.unit_index >= 0 &&
                       ord->params[0] == sim->player.unit_index &&
                       (int32_t)j == sim->local_player_slot);
            score = ow_units_core_target_score(psig, u->pos, ppos,
                                               u->target_player == (int32_t)j, is_ord3);

            if (score > best_score) {
                best_score  = score;
                best_unit   = -1;
                best_player = (int32_t)j;
            }
        }
    }

    u->target_unit   = best_unit;
    u->target_player = best_player;
}

static int ai_get_target_pos(const ow_sim *sim, const ow_sim_unit *u, int32_t out_pos[3])
{
    if (u->target_unit >= 0 && (uint32_t)u->target_unit < sim->unit_count) {
        const ow_sim_unit *tu = &sim->units[u->target_unit];
        if (tu->active && tu->alive) {
            out_pos[0] = tu->pos[0];
            out_pos[1] = tu->pos[1];
            out_pos[2] = tu->pos[2];
            return 1;
        }
    }
    if (u->target_player >= 0 && (uint32_t)u->target_player < OW_SIM_MAX_PLAYERS) {
        if (u->target_player == sim->local_player_slot) {
            if (sim->player.hp > 0) {
                out_pos[0] = sim->player.pos[0];
                out_pos[1] = sim->player.pos[1];
                out_pos[2] = sim->player.pos[2];
                return 1;
            }
        } else if (sim->players[u->target_player].active &&
                   sim->players[u->target_player].alive &&
                   sim->players[u->target_player].hp > 0) {
            out_pos[0] = sim->players[u->target_player].pos[0];
            out_pos[1] = sim->players[u->target_player].pos[1];
            out_pos[2] = sim->players[u->target_player].pos[2];
            return 1;
        }
    }
    return 0;
}

static void ai_snap_unit_terrain(const ow_sim *sim, ow_sim_unit *u, int is_flying)
{
    int32_t surf_z = 0;
    int16_t surf_n[3] = { 0, 0, 4096 };
    int have_ground = 0;

    if (sim->has_dpc && sim->dpc.raw_data != NULL) {
        int32_t p_hi[3] = { u->pos[0], u->pos[1], u->pos[2] + 0xA0 };
        int32_t p_lo[3] = { u->pos[0], u->pos[1], u->pos[2] - 0x280 };
        ow_col_ray_result ray;
        if (ow_col_hierarchy_raycast(&sim->dpc, p_hi, p_lo, 0, &ray) &&
            ray.normal[2] < OW_COL_WALKABLE_NZ) {
            surf_z = ray.hit_pos[2];
            have_ground = 1;
        }
    } else if (sim->has_dpc && sim->dpc.heightfield_count > 0u) {
        have_ground = ow_dpc_query_heightfield_surface_z(&sim->dpc, u->pos[0], u->pos[1],
                                                         u->pos[2], &surf_z, surf_n);
    }
    if (!have_ground && sim->ramps.loaded) {
        have_ground = ow_ramps_ground_at(&sim->ramps, u->pos[0], u->pos[1], u->pos[2], &surf_z);
    }
    if (have_ground) {
        if (is_flying) {
            if (u->pos[2] < surf_z + 192) {
                u->pos[2] = surf_z + 192;
            }
        } else {
            u->pos[2] = surf_z + 96;
        }
    }
}

static void ai_move_unit_toward(const ow_sim *sim, ow_sim_unit *u,
                                const int32_t dst[3], float speed_u_s,
                                float dt_s, int is_flying)
{
    float dx = (float)((int64_t)dst[0] - (int64_t)u->pos[0]);
    float dy = (float)((int64_t)dst[1] - (int64_t)u->pos[1]);
    float dz = is_flying ? (float)((int64_t)dst[2] - (int64_t)u->pos[2]) : 0.0f;
    float dist = sqrtf(dx * dx + dy * dy + dz * dz);
    float max_step = speed_u_s * dt_s;
    float vx, vy, vz;
    int axis;
    float vel[3];

    if (speed_u_s <= 0.0f || !(dist > 1.0f)) {
        return;
    }
    if (max_step > dist) {
        max_step = dist;
    }

    vx = (dx / dist) * max_step;
    vy = (dy / dist) * max_step;
    vz = (dz / dist) * max_step;
    vel[0] = vx;
    vel[1] = vy;
    vel[2] = vz;

    for (axis = 0; axis < 3; axis++) {
        float delta = vel[axis] + u->pos_frac[axis];
        int32_t step = (int32_t)truncf(delta);
        u->pos[axis]     += step;
        u->pos_frac[axis] = delta - (float)step;
    }

    if (fabsf(dx) > 0.5f || fabsf(dy) > 0.5f) {
        u->yaw_deg = ai_norm_deg(atan2f(dx, dy) * (180.0f / OW_PI_F));
    }

    ai_snap_unit_terrain(sim, u, is_flying);
}

/* 0x411B25: the damage slot of the actor that the scan chose */
static int32_t ai_abstract_hit(void *user, int32_t raw, int32_t minimum)
{
    const ai_member_ref *target = (const ai_member_ref *)user;
    ow_ai_hit hit;
    if (!target->sim->units[target->ui].alive) return 0;
    memset(&hit, 0, sizeof hit);
    hit.damage = raw;
    hit.least = minimum;
    return ai_hurt_member(target->sim, target->ui, target->member, &hit);
}

/* Squad +0x48: where the scans and the abstract fights take it to be */
static const int32_t *ai_squad_from(const ow_sim *sim, const ow_ai_ctx *ctx, uint32_t ui)
{
    const int32_t s = ctx->actors.by_mis[ui];
    return s >= 0 && ctx->actors.squads[s].escort && ctx->own_order[s].given ? ctx->mates_from : sim->units[ui].pos;
}

/* squad_abstract_combat (0x4119C4). It does not ask whether the squad is
 * unarmed. A target that has died since is forgotten first, even by a squad
 * that is near and does not fight here; the player is no target for this. */
static void ai_abstract_combat(ow_sim *sim, ow_ai_ctx *ctx, uint32_t ui)
{
    ow_sim_unit *u = &sim->units[ui];
    const ow_sim_unit *tu;
    const int32_t from = ctx->actors.by_mis[ui];
    int32_t shooters = (u->squad_size > 0u) ? (int32_t)u->squad_size : 1;
    int32_t dmg_total = 0, hits = 0, next_cd = 0;
    ai_member_ref target = {sim, 0u, -1};

    if (ctx->units[ui].abstract_cd_ticks > 0) return;
    if (from >= 0) {
        ow_ua_squad *sq = &ctx->actors.squads[from];
        uint32_t whose = 0u;
        const ow_ua_member *aim =
            sq->target_kind == 1u ? ow_ua_actor(&ctx->actors, sq->target_index, &whose) : NULL;
        if (aim == NULL) return;
        if (!aim->alive) { /* 0x411A31 */
            sq->target_kind = 0u;
            u->target_unit = -1;
            return;
        }
        shooters = sq->living;
        u->target_unit = ctx->actors.squads[whose].mis_index;
        target.ui = (uint32_t)u->target_unit;
        if (ow_ua_member_hits(ctx->actors.squads[whose].type))
            target.member = (int32_t)(aim - ctx->actors.squads[whose].m);
    }
    if (u->target_unit < 0 || (uint32_t)u->target_unit >= sim->unit_count) return;
    tu = &sim->units[u->target_unit];
    if (from < 0 && (!tu->active || !tu->alive)) {
        u->target_unit = -1;
        return;
    }
    /* Retail mission.c:18487: abstract combat only when at least one squad is unmaterialized */
    if (tu->lod_materialized && u->lod_materialized) return;
    if (!ow_units_core_abstract_exchange(shooters, ai_squad_from(sim, ctx, ui),
                                         ai_squad_from(sim, ctx, (uint32_t)u->target_unit), ai_rand15_cb, sim,
                                         target.member >= 0 ? ai_abstract_hit : NULL, &target,
                                         &dmg_total, &hits, &next_cd))
        return;
    if (target.member < 0 && dmg_total > 0)
        ow_sim_damage_unit(sim, (uint32_t)u->target_unit, dmg_total);
    ctx->units[ui].shots_fired += (uint32_t)hits;
    if (!tu->alive)
        u->target_unit = -1;
    ctx->units[ui].abstract_cd_ticks = next_cd;
}

static void ai_shot_effects(ow_sim *sim, ow_ai_ctx *ctx, uint32_t ui, int32_t weap_id,
                            const int32_t from_eye[3], const int32_t to_eye[3])
{
    ow_sim_unit *u = &sim->units[ui];
    ow_sim_fx_event fx;
    u->fire_sig_ticks = 90; /* +300 firing signature boost (0x46E974) */
    ctx->units[ui].shots_fired++;

    memset(&fx, 0, sizeof(fx));
    fx.kind       = OW_FX_EVT_MUZZLE_FLASH;
    fx.pos[0]     = from_eye[0];
    fx.pos[1]     = from_eye[1];
    fx.pos[2]     = from_eye[2];
    fx.end_pos[0] = to_eye[0];
    fx.end_pos[1] = to_eye[1];
    fx.end_pos[2] = to_eye[2];
    fx.radius     = 32.0f;
    fx.ttl_ms     = 100u;
    fx.weapon_id  = weap_id;
    fx.rgba[0]    = 255u; fx.rgba[1] = 210u; fx.rgba[2] = 96u; fx.rgba[3] = 255u;
    ow_sim_push_fx_event(sim, &fx);
}

static void ai_fire_at_point(ow_sim *sim, ow_ai_ctx *ctx, uint32_t ui,
                             const ow_unit_class_spec *spec,
                             const int32_t aim_pos[3],
                             int target_unit, int target_player,
                             int require_los)
{
    ow_sim_unit *u = &sim->units[ui];
    int32_t weap_id;
    ai_weap_fallback wp;
    int32_t from_eye[3], to_eye[3];
    float dx, dy, dz, dist;
    ow_combat_shot shot;
    int proj_idx;

    if (u->unarmed || u->fire_cd_ticks > 0) return;

    weap_id = ai_unit_primary_weapon(sim, ui, spec);
    if (weap_id < 0) return;

    wp = ai_get_weapon_params(weap_id);

    from_eye[0] = u->pos[0];
    from_eye[1] = u->pos[1];
    from_eye[2] = u->pos[2] + 96;
    to_eye[0]   = aim_pos[0];
    to_eye[1]   = aim_pos[1];
    to_eye[2]   = aim_pos[2] + 64;

    dx = (float)((int64_t)to_eye[0] - (int64_t)from_eye[0]);
    dy = (float)((int64_t)to_eye[1] - (int64_t)from_eye[1]);
    dz = (float)((int64_t)to_eye[2] - (int64_t)from_eye[2]);
    dist = sqrtf(dx * dx + dy * dy + dz * dz);
    if (!(dist > 1.0f)) return;

    if (dist > (float)spec->sight_range || dist > (float)wp.range) {
        return;
    }

    if (require_los && !ow_ai_has_los(sim, from_eye, to_eye)) {
        return;
    }

    /* Face target */
    u->yaw_deg = ai_norm_deg(atan2f(dx, dy) * (180.0f / OW_PI_F));

    memset(&shot, 0, sizeof shot);
    shot.weapon = weap_id;
    shot.owner_unit = (int32_t)ui;
    shot.owner_member = -1;
    shot.owner_player_slot = -1;
    memcpy(shot.from, from_eye, sizeof shot.from);
    /* no spread where there is no level, as in the tests */
    ow_units_core_aim(from_eye, to_eye,
                      !sim->has_dpc || sim->dpc.raw_data == NULL ? 0.0f
                      : u->is_player && u->wingman_count > 0     ? 0.025f : 0.070f,
                      ai_rand15_cb, sim, shot.ang);
    if (ow_proj_actor_aims(weap_id)) {
        shot.aim.kind = target_player >= 0 ? OW_AIM_PLAYER : target_unit >= 0 ? OW_AIM_SQUAD : OW_AIM_PLACE;
        shot.aim.index = target_player >= 0 ? target_player : target_unit;
        memcpy(shot.aim.pos, aim_pos, sizeof shot.aim.pos);
    }
    proj_idx = ow_combat_launch(sim, &shot);
    u->fire_cd_ticks  = wp.cd_ticks;
    ai_shot_effects(sim, ctx, ui, weap_id, from_eye, to_eye);

#if !defined(OW_STAGE2_HAVE_COMBAT) || !OW_STAGE2_HAVE_COMBAT
    /* Fallback hit resolution ONLY when Stage 2 Combat is stubbed */
    if (proj_idx < 0) {
        /* Distance-scaled hit accuracy so close-range LOS fire hits reliably */
        uint32_t roll = ow_sim_next_rand(sim) % 100u;
        uint32_t hit_chance = (dist < 2400.0f) ? 75u : ((dist < 6400.0f) ? 45u : 25u);
        if (roll < hit_chance) {
            if (target_unit >= 0 && (uint32_t)target_unit < sim->unit_count) {
                ow_sim_unit *tu = &sim->units[target_unit];
                if (tu->active && tu->alive) {
                    int32_t eff = wp.raw_dmg - tu->armor;
                    if (eff < wp.min_dmg) eff = wp.min_dmg;
                    if (eff < 1) eff = 1;
                    ow_sim_damage_unit(sim, (uint32_t)target_unit, eff);
                }
            } else if (target_player >= 0 && (uint32_t)target_player < OW_SIM_MAX_PLAYERS) {
                ai_apply_damage_to_player(sim, target_player, wp.raw_dmg, wp.min_dmg,
                                          dx / dist, dy / dist, dz / dist);
            }
        }
    }
#else
    (void)proj_idx;
#endif
}

/* Resolve waypoint destination for target == 2 (single nav) or target == 3 (route) */
static int ai_resolve_order_nav(const ow_sim *sim, ow_sim_unit *u,
                                const ow_mis_unit_order *ord,
                                int32_t out_dst[3], int32_t *out_acc)
{
    int32_t nav_idx = -1;

    if (ord == NULL) return 0;
    if (ord->target == 2u) {
        nav_idx = ord->params[1];
    } else if (ord->target == 3u) {
        int32_t rlen = ord->params[0];
        if (rlen > 8) rlen = 8;
        if (rlen > 0) {
            if (u->route_step < 0 || u->route_step >= rlen) {
                u->route_step = 0;
            }
            nav_idx = ord->params[1 + u->route_step];
        }
    } else if (ord->target == 4u) {
        nav_idx = ord->params[0];
    }

    if (nav_idx >= 0 && (uint32_t)nav_idx < sim->mission.nav_count) {
        const ow_mis_nav_point *np = &sim->mission.nav_points[nav_idx];
        /* 64-bit product, clamped: the radius comes straight from the .MIS file */
        int64_t acc64 = (int64_t)(np->acceptance_radius > 0 ? np->acceptance_radius : 10) * 32;
        int32_t acc = (acc64 > (int64_t)INT32_MAX) ? INT32_MAX : (int32_t)acc64;
        if (acc < 320) acc = 320;
        out_dst[0] = np->world_pos[0];
        out_dst[1] = np->world_pos[1];
        out_dst[2] = np->world_pos[2];
        if (out_acc != NULL) *out_acc = acc;
        return 1;
    }
    return 0;
}

static int ai_resolve_order_unit_pos(const ow_sim *sim, const ow_mis_unit_order *ord,
                                     int32_t out_pos[3], float *out_yaw)
{
    int32_t tidx;
    if (ord == NULL || ord->target != 0u) return 0;
    tidx = ord->params[0];
    if (sim->player.unit_index >= 0 && tidx == sim->player.unit_index) {
        if (sim->player.hp <= 0) return 0;
        out_pos[0] = sim->player.pos[0];
        out_pos[1] = sim->player.pos[1];
        out_pos[2] = sim->player.pos[2];
        if (out_yaw != NULL) *out_yaw = sim->player.yaw_deg;
        return 1;
    }
    if (tidx >= 0 && (uint32_t)tidx < sim->unit_count) {
        const ow_sim_unit *tu = &sim->units[tidx];
        if (tu->active && tu->alive) {
            out_pos[0] = tu->pos[0];
            out_pos[1] = tu->pos[1];
            out_pos[2] = tu->pos[2];
            if (out_yaw != NULL) *out_yaw = tu->yaw_deg;
            return 1;
        }
    }
    return 0;
}

/* The orders under which a squad's members stand: Hold, Freeze and Fire On
 * (no order is Hold) */
static int ai_order_stands(uint8_t cmd)
{
    return cmd == OW_ORD_HOLD || cmd == OW_ORD_FREEZE || cmd == OW_ORD_FIRE_ON;
}

static void ai_order_record(const ow_mis_unit *mu, int32_t oi, ow_hy_order_view *v);

/* world_raycast (0x4C8F38) for the members' rules: what of the level is in the
 * way */
static int ai_ray_hit(void *user, const int32_t a[3], const int32_t b[3], int *id)
{
    const ow_sim *sim = (const ow_sim *)user;
    ow_col_ray_result ray;
    *id = 0;
    if (sim == NULL || !sim->has_dpc)
        return 0;
    memset(&ray, 0, sizeof ray);
    (void)ow_col_hierarchy_raycast(&sim->dpc, a, b, 1, &ray); /* the first thing met, not the nearest */
    *id = (int)ray.special_id;
    return (int)ray.hit;
}

static int ai_turned(void *user, const int32_t pos[3])
{
    const ow_sim *sim = (const ow_sim *)user;
    ow_col_point_query_result q;
    if (sim == NULL || !sim->has_dpc)
        return 0;
    ow_col_world_point_query(&sim->dpc, pos, &q);
    return q.turned != 0u;
}

static void ai_stands(void *user, const int32_t pos[3])
{
    ow_sim *sim = (ow_sim *)user;
    ow_col_point_query_result q;
    uint32_t i;
    ow_col_world_point_query(&sim->dpc, pos, &q);
    for (i = 0u; i < q.count; i++)
        if (q.tells >> i & 1u) ow_picture_zone(sim, q.node_offsets[i]);
}

/* 0x4C8F64 stops at the first hit of a widened probe. */
static void ai_probe(void *user, const int32_t a[3], const int32_t b[3], int32_t margin,
                     ow_hy_ray *out)
{
    const ow_sim *sim = (const ow_sim *)user;
    ow_col_ray_result ray;
    int k;
    memset(out, 0, sizeof *out);
    if (sim == NULL || !sim->has_dpc)
        return;
    memset(&ray, 0, sizeof ray);
    (void)ow_col_hierarchy_probe(&sim->dpc, a, b, 1, margin, &ray);
    out->flags = (uint8_t)ray.hit;
    for (k = 0; k < 3; k++) {
        out->normal[k] = ray.normal[k];
        out->pos[k] = ray.hit_pos[k];
    }
}

typedef struct ai_event_user {
    ow_sim  *sim;
    uint32_t ui;
} ai_event_user;

/* A member's shot, on its way to weapon_launch. */
static int ai_launch(const ow_hy_world *w, const ow_hy_shot *shot)
{
    const ai_event_user *eu = (const ai_event_user *)w->event_user;
    ow_sim *sim = eu->sim;
    ow_combat_shot s;
    memset(&s, 0, sizeof s);
    s.weapon = shot->weapon;
    s.owner_unit = (int32_t)eu->ui;
    s.owner_member = shot->member;
    s.owner_player_slot = -1;
    memcpy(s.from, shot->from, sizeof s.from);
    memcpy(s.ang, shot->ang, sizeof s.ang);
    switch (shot->target_kind) {
    case 1:
        s.aim.kind = OW_AIM_PLAYER;
        s.aim.index = sim->peers != NULL ? 0 : sim->local_player_slot;
        break;
    case 3:
        s.aim.kind = OW_AIM_ACTOR;
        s.aim.index = shot->target_actor;
        if (sim->peers != NULL && ow_ai_actor_player(sim, shot->target_actor) >= 0) {
            s.aim.kind = OW_AIM_PLAYER;
            s.aim.index = ow_ai_actor_player(sim, shot->target_actor);
        }
        break;
    case 4:
        s.aim.kind = OW_AIM_PLACE;
        break;
    case 5:
        s.aim.kind = OW_AIM_SQUAD;
        s.aim.index = shot->target_actor;
        break;
    default:
        break;
    }
    memcpy(s.aim.pos, shot->target, sizeof s.aim.pos);
    if (ow_combat_launch(sim, &s) < 0)
        return 0;
    ai_shot_effects(sim, sim->ai_ctx, eu->ui, shot->weapon, shot->from, shot->target);
    return 1;
}

/* The order that a squad has: the mission's, or one of its own */
static void ai_squad_order(const ow_sim *sim, uint32_t ui, ow_hy_order_view *v)
{
    const ow_ai_ctx *ctx = (const ow_ai_ctx *)sim->ai_ctx;
    const int32_t s = ctx != NULL ? ctx->actors.by_mis[ui] : -1;
    if (s >= 0 && ctx->own_order[s].given)
        *v = ctx->own_order[s].order;
    else
        ai_order_record(&sim->mission.units[ui], sim->units[ui].active_order, v);
}

/* The rules read the mission unit byte, which need not be zero for the
 * player. Refresh it with the order, including after a trigger. */
static void ai_member_order(const ow_sim *sim, uint32_t ui, ow_hy_world *w)
{
    const ow_ai_ctx *ctx = (const ow_ai_ctx *)sim->ai_ctx;
    uint32_t idx;
    int about;
    ai_squad_order(sim, ui, &w->order);
    idx = w->order.nav[0];
    about = w->order.target == 0u || w->order.command == OW_ORD_ESCORT; /* this one never looks at the target type */
    w->order_unit_is_player = about && (int32_t)idx == sim->player.unit_index;
    w->order_unit_pos = NULL;
    w->order_actor = -1;
    if (about && !w->order_unit_is_player && idx < sim->unit_count && ctx != NULL &&
        ctx->actors.by_mis[idx] >= 0 && sim->units[idx].alive) {
        const ow_ua_squad *sq = &ctx->actors.squads[ctx->actors.by_mis[idx]];
        int32_t m;
        w->order_unit_pos = sim->units[idx].pos;
        for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; m++)
            if (sq->m[m].rank == 0) /* 0x47D897: the first of the living, by the last count */
                w->order_actor = (int16_t)(sq->first_actor + m);
    }
}

/* trigger_event_fire (0x485E2C) from a member's tick; the squad's order may
 * change, so the world takes it again */
static void ai_post_event(ow_hy_world *w, int32_t kind, int32_t a, int32_t b,
                          int32_t c, int32_t d)
{
    ai_event_user *eu = (ai_event_user *)w->event_user;
    ow_sim *sim;
    if (eu == NULL || eu->sim == NULL)
        return;
    sim = eu->sim;
    ow_sim_broadcast_trigger_event(sim, (uint8_t)kind, a, b, c, d);
    ai_member_order(sim, eu->ui, w);
}

/* The squad is no more (0x453F23), for ow_hy_world.last_died */
static void ai_last_died(ow_hy_world *w)
{
    ai_event_user *eu = (ai_event_user *)w->event_user;
    ow_sim_unit_dies(eu->sim, eu->ui);
    ai_member_order(eu->sim, eu->ui, w);
}

static void ai_radar(ow_hy_world *w, const int32_t pos[3], int32_t signature, int32_t side)
{
    const ai_event_user *eu = (const ai_event_user *)w->event_user;
    ow_panel_actor(eu->sim, pos, signature, side);
}

/* 0x453E16, for ow_hy_world.burns: flames come off whoever stands in a fire,
 * and each update takes a point of him. */
static int32_t ai_burns(ow_hy_world *w)
{
    ai_event_user *eu = (ai_event_user *)w->event_user;
    ow_sim *sim = eu->sim;
    ow_ai_ctx *ctx = (ow_ai_ctx *)sim->ai_ctx;
    const ow_ua_squad *sq = &ctx->actors.squads[ctx->actors.by_mis[eu->ui]];
    const int32_t *pos = sq->m[w->member].hy.pos;
    ow_sim_fx_event fx;
    ow_ai_hit hit;
    int32_t lost;
    int k;
    if (!ow_combat_in_fire(sim, pos, NULL)) return 0;
    memset(&fx, 0, sizeof fx);
    fx.kind      = OW_FX_EVT_SPARK_HIT;
    for (k = 0; k < 3; k++)
        fx.pos[k] = fx.end_pos[k] = (int32_t)((uint32_t)pos[k] + (ow_unit_rand(&sim->rng_state) & 63u) - 32u);
    fx.radius    = 96.0f;
    fx.ttl_ms    = 250u;
    fx.weapon_id = -1;
    fx.rgba[0]   = 255u; fx.rgba[1] = 150u; fx.rgba[2] = 40u; fx.rgba[3] = 230u;
    ow_fx_cloud_up(&sim->effects, fx.pos, 8, 0x60, OW_CLOUD_SMOKE);
    ow_sim_push_fx_event(sim, &fx);
    memset(&hit, 0, sizeof hit);
    hit.damage = hit.least = 1;
    hit.weapon = -1;
    lost = ai_hurt_member(sim, eu->ui, (int)w->member, &hit);
    ai_member_order(sim, eu->ui, w);
    return lost;
}

/* A bite or a claw's stroke, for ow_hy_world.strike */
static void ai_strike(ow_hy_world *w, int32_t actor, int32_t damage, int32_t least)
{
    ai_event_user *eu = (ai_event_user *)w->event_user;
    ow_sim *sim = eu->sim;
    ow_ai_ctx *ctx = (ow_ai_ctx *)sim->ai_ctx;
    uint32_t s = 0;
    const ow_ua_member *mb = ow_ua_actor(&ctx->actors, actor, &s);
    if (mb != NULL) {
        const ow_ua_squad *sq = &ctx->actors.squads[s];
        const uint32_t ui = (uint32_t)sq->mis_index;
        const int32_t left = damage - sim->units[ui].armor;
        ow_ai_hit hit;
        memset(&hit, 0, sizeof hit);
        hit.damage = damage;
        hit.least = least;
        hit.weapon = -1;
        hit.side = sim->units[eu->ui].side;
        if (ai_shot_targets(ctx, ui) != NULL)
            (void)ai_hurt_member(sim, ui, (int)(mb - sq->m), &hit);
        else
            ow_sim_damage_unit(sim, ui, left < least ? least : left);
        ai_member_order(sim, eu->ui, w);
    } else if (ow_ai_actor_player(sim, actor) >= 0) {
        ai_apply_damage_to_player(sim, ow_ai_actor_player(sim, actor), damage, least, 0.0f, 0.0f, 0.0f);
    }
}

static void ai_enemy(void *user, int32_t kind, int32_t away, int32_t range, int sees)
{
    ow_music_enemy((ow_sim *)user, kind, away, range, sees);
}

static void ai_last_fight(void *user)
{
    ((ow_sim *)user)->sounds.sting = 1;
}

/* The grab's hit on the player: the damage slot of its actor, from no
 * direction. The player's body moves on in ctx->captive meanwhile. */
static int ai_captive_hurt(void *user, int32_t damage, int32_t least)
{
    ow_sim *sim = (ow_sim *)user;
    ai_apply_damage_to_player(sim, sim->local_player_slot, damage, least, 0.0f, 0.0f, 0.0f);
    return sim->player.hp <= 0;
}

/* 0x41B9E8: a cry is his own and goes along with him */
static void ai_captive_sound(void *user, int32_t id)
{
    ow_sim *sim = (ow_sim *)user;
    const ow_ai_ctx *ctx = (const ow_ai_ctx *)sim->ai_ctx;
    ow_sound(sim, id, id >= 0x2E && id < 0x34 ? sim->local_player_slot : OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, ctx->captive.pos);
}

/* Whoever has the player moves his body (+0x298), while everything else in
 * the squads' tick reads the player's actor (+0x24), which follows on the
 * player's own tick. So their changes wait here until every squad is done. */
static void ai_captive_begin(ow_sim *sim, ow_ai_ctx *ctx)
{
    ow_hy_captive *p = &ctx->captive;
    const ow_body_state *b = &sim->player.combat.body;
    p->held   = b->held;
    p->jet    = (ow_sim_resolve_actions(&sim->input) & OW_SIM_ACT_JUMP) != 0u;
    p->female = b->motion_female;
    memcpy(p->pos, sim->player.pos, sizeof p->pos);
    memcpy(p->ang, b->angles, sizeof p->ang);
    memcpy(p->vel, b->vel, sizeof p->vel);
    memcpy(p->ang_vel, b->ang_vel, sizeof p->ang_vel);
    p->hurt  = ai_captive_hurt;
    p->sound = ai_captive_sound;
    p->user  = sim;
}

/* 0x41CEAC for the player as one of the actors: his +0x24 and +0x30 go with the
 * captor, and his next update takes them back from his body. */
static void ai_carry_player(void *user, const int32_t pos[3], const int16_t ang[3])
{
    ow_sim *sim = (ow_sim *)user;
    ow_body_state *b = &sim->player.combat.body;
    if (!b->carried) {
        b->carried = 1u;
        memcpy(b->carried_to, sim->player.pos, sizeof b->carried_to);
        memcpy(b->carried_ang, b->angles, sizeof b->carried_ang);
    }
    memcpy(sim->player.pos, pos, sizeof sim->player.pos);
    memcpy(b->angles, ang, sizeof b->angles);
}

/* One of the actors has broken into pieces. */
static void ai_broken(void *user, uint32_t s, int32_t m, int part, ow_anim_pieces *pieces)
{
    ow_sim *sim = (ow_sim *)user;
    const ow_ua_squad *sq = &((const ow_ai_ctx *)sim->ai_ctx)->actors.squads[s];
    const ow_dpc_scene *model;
    (void)ai_member_model(sim, sq, m, &model);
    ow_picture_pieces(sim, model, part, sq->m[m].hy.model.pos, pieces);
}

static void ai_dress(const ow_ai_ctx *ctx, const ow_ua_squad *sq, const ow_ua_member *mb, ow_anim_model *model);

static void ai_poses(void *user, uint32_t s, int32_t m)
{
    ow_sim *sim = (ow_sim *)user;
    const ow_ai_ctx *ctx = (const ow_ai_ctx *)sim->ai_ctx;
    const ow_ua_squad *sq = &ctx->actors.squads[s];
    const ow_dpc_scene *scene;
    ow_anim_model *model;
    (void)ai_member_model(sim, sq, m, &scene);
    model = ow_picture_model(sim, scene);
    if (model != NULL) ai_dress(ctx, sq, &sq->m[m], model);
}

void ow_ai_break(ow_sim *sim, uint32_t node, const int32_t pos[3], int32_t up, int32_t life)
{
    ow_ai_ctx *ctx = (ow_ai_ctx *)sim->ai_ctx;
    const int place = ctx != NULL ? ow_hy_break(ctx->actors.shatters, pos, up, life, &sim->rng_state) : 0;
    if (place > 0) ow_picture_level_pieces(sim, node, pos, &ctx->actors.pieces[place - 1]);
}

static void ai_captive_end(ow_sim *sim, ow_ai_ctx *ctx)
{
    const ow_hy_captive *p = &ctx->captive;
    ow_body_state *b = &sim->player.combat.body;
    uint32_t s;
    int32_t m;
    if (!p->held && !b->held)
        return;
    if (p->held) {
        /* A squad that a script kills lets go as its actors die. One that
         * leaves by an Exit order lets go here too. */
        int in_grip = 0;
        for (s = 0; s < ctx->actors.squad_count && !in_grip; s++) {
            const ow_ua_squad *sq = &ctx->actors.squads[s];
            if (sq->mis_index < 0 || (uint32_t)sq->mis_index >= sim->unit_count ||
                !sim->units[sq->mis_index].alive || !sim->units[sq->mis_index].active)
                continue;
            for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; m++)
                in_grip |= sq->m[m].alive && ai_has_player(&sq->m[m].lab);
        }
        if (!in_grip) {
            ai_let_player_go(sim);
            return;
        }
    }
    b->held = p->held;
    b->carried = 1u; /* 0x41CE3E */
    memcpy(b->carried_to, p->pos, sizeof p->pos);
    memcpy(b->carried_ang, p->ang, sizeof p->ang);
    memcpy(b->vel, p->vel, sizeof p->vel);
    memcpy(b->ang_vel, p->ang_vel, sizeof p->ang_vel);
}

/* 0x41494C, 0x414A94, 0x414B0C and 0x414B84: the first of the player's
 * squadmates who lives, in whichever squad */
static void ai_first_mate(const ow_ai_ctx *ctx, ow_hy_world *w)
{
    uint32_t s;
    int32_t m;
    for (s = 0; s < ctx->actors.squad_count; s++) {
        const ow_ua_squad *sq = &ctx->actors.squads[s];
        for (m = 0; sq->escort && m < sq->members && m < OW_UA_MAX_MEMBERS; m++) {
            if (!sq->m[m].alive) continue;
            memcpy(w->mate_pos, sq->m[m].hy.pos, sizeof w->mate_pos);
            w->mate_actor = sq->first_actor + m;
            w->mate_side = sq->side;
            w->has_mate = 1;
            return;
        }
    }
}

/* unit_get(unit) + 0x48, for ow_hy_world.unit_pos */
static int ai_unit_pos(void *user, int32_t unit, int32_t out[3])
{
    const ow_sim *sim = (const ow_sim *)user;
    const ow_ai_ctx *ctx = (const ow_ai_ctx *)sim->ai_ctx;
    if (unit < 0 || (uint32_t)unit >= sim->unit_count) return 0;
    memcpy(out, unit == sim->player.unit_index ? ctx->mates_from : sim->units[unit].pos, 3 * sizeof *out);
    return 1;
}

/* unit_get(unit) + 0x60, for ow_hy_world.unit_ang */
static int ai_unit_ang(void *user, int32_t unit, int16_t out[3])
{
    const ow_ua_squad *sq = unit < 0 ? NULL : ai_squad_of((const ow_sim *)user, (uint32_t)unit);
    if (sq == NULL) return 0;
    memcpy(out, sq->ang, sizeof sq->ang);
    return 1;
}

/* A squad for the guard who defends it, for ow_hy_world.ward. No marines are
 * defended in the game; they would seem to have no target. */
static int ai_ward(void *user, int32_t unit, ow_hy_ward *out)
{
    const ow_ua_squad *sq = unit < 0 ? NULL : ai_squad_of((const ow_sim *)user, (uint32_t)unit);
    if (sq == NULL) return 0;
    out->living = sq->living;
    out->actor = sq->first_actor;
    out->target = sq->m[0].lab.target;
    out->target_actor = sq->m[0].lab.target_actor;
    out->squad_kind = sq->target_kind;
    out->squad_index = sq->target_index;
    return 1;
}

/* units_update_tick (0x411E78) for a materialized squad whose members the
 * port can run: their tick, then the first live member's position and
 * angles become the squad's. Standing Hydrans follow the ground even on
 * orders without member rules. Returns 1 when the members own movement. */
static int ai_step_members(ow_sim *sim, ow_ai_ctx *ctx, uint32_t ui, int32_t dt_ticks)
{
    static int32_t nav_pos[OW_MIS_MAX_NAV_POINTS][3];
    static int32_t nav_radius[OW_MIS_MAX_NAV_POINTS];
    static int32_t nav_deviation[OW_MIS_MAX_NAV_POINTS];
    ai_event_user eu;
    ow_sim_unit *u = &sim->units[ui];
    int32_t s = ctx->actors.by_mis[ui];
    ow_ua_squad *sq;
    ow_hy_ground_ctx gctx;
    ow_hy_world w;
    ow_hy_world *wp = NULL;
    int32_t pos[3];
    int16_t ang[3];
    int rules;

    if (s < 0 || !u->lod_materialized) return 0;
    sq = &ctx->actors.squads[s];
    memset(&w, 0, sizeof w);
    ai_member_order(sim, ui, &w);
    rules = ow_ua_runs_rules(sq->type);
    if (!sq->materialized || !(rules || (sq->hydran && ai_order_stands(w.order.command)))) {
        ctx->actors_own[ui] = 0;
        return 0;
    }
    if (!ctx->actors_own[ui]) {
        /* the squad's members take over again: they start from where it is */
        ow_ua_place(&ctx->actors, (uint32_t)s, u->pos, sq->ang);
        ctx->actors_own[ui] = 1;
    }
    memset(&gctx, 0, sizeof gctx);
    gctx.scene = &sim->dpc;
    gctx.ramps = &sim->ramps;
    gctx.asked = &sim->ramp_query;
    if (rules) {
        uint32_t i, n = sim->mission.nav_count;
        int k;
        if (n > OW_MIS_MAX_NAV_POINTS) n = OW_MIS_MAX_NAV_POINTS;
        for (i = 0; i < n; i++) {
            for (k = 0; k < 3; k++)
                nav_pos[i][k] = sim->mission.nav_points[i].world_pos[k];
            nav_radius[i] = (int32_t)((uint32_t)sim->mission.nav_points[i].acceptance_radius << 5);
            nav_deviation[i] = (int32_t)((uint32_t)sim->mission.nav_points[i].deviation_radius << 5);
        }
        w.nav_pos = (const int32_t (*)[3])nav_pos;
        w.nav_radius = nav_radius;
        w.nav_deviation = nav_deviation;
        w.nav_count = n;
        w.player_pos = sim->peers != NULL ? ai_the_player(sim)->pos : sim->player.pos;
        if (!sim->mission.multiplayer) w.captive = &ctx->captive;
        w.listener_pos = sim->ear;
        w.enemy = ai_enemy;
        w.last_fight = ai_last_fight;
        w.music_user = sim;
        {
            const ow_body_state *his = sim->peers != NULL ? &ai_the_player(sim)->combat.body : &sim->player.combat.body;
            w.player_ang = his->angles;
            w.player_mat = his->obj_rot;
            w.player_gliding = his->glider_active;
        }
        w.player_side = 0; /* 0x472C21; his squad's can change (0x414804) */
        w.player_actor = ctx->actors.actors;
        if (sim->peers != NULL)
            w.player_side = ai_the_player(sim)->combat.team;
        else if (sim->mission.multiplayer && sim->player.unit_index >= 0 &&
                 (uint32_t)sim->player.unit_index < sim->unit_count)
            w.player_side = (int32_t)sim->units[sim->player.unit_index].side;
        ai_first_mate(ctx, &w);
        w.dt_ticks = sim->clock.dt_ticks > 0 ? sim->clock.dt_ticks : dt_ticks; /* 0x4CC53C */
        w.actor_pos = ai_actor_pos;
        w.actor_ang = ai_actor_ang;
        w.grip = ai_actor_grip;
        w.carry = ai_actor_carry;
        w.actor_user = sim;
        w.unit_pos = ai_unit_pos;
        w.unit_ang = ai_unit_ang;
        w.unit_user = sim;
        w.ward = ai_ward;
        w.ward_user = sim;
        w.squad_step = u->route_step;
        w.arrived = u->arrived_members;
        w.cease_fire = ctx->cease_fire;
        w.unarmed = u->unarmed;
        w.bottom = &sim->mission.bounds[5];
        /* the frame counter (0xF8FFF0) agrees with the recordings' tick
         * index modulo 5, which the looks at the target go by; sim->tick has
         * already counted this tick. In a network game there have been pictures
         * before the first update, while it waited for the others. */
        w.frame_count = sim->peers != NULL ? sim->clock.frame_count : (uint32_t)(sim->tick - 1u);
        w.ray_hit = ai_ray_hit;
        w.ray_user = sim;
        w.turned = ai_turned;
        if (sim->has_dpc && sim->dpc.zones_tell) w.stands = ai_stands;
        w.probe = ai_probe;
        w.probe_user = sim;
        eu.sim = sim;
        eu.ui = ui;
        w.post_event = ai_post_event;
        w.last_died = ai_last_died;
        w.strike = ai_strike;
        w.launch = ai_launch;
        w.burns = ai_burns;
        w.radar = ai_radar;
        w.event_user = &eu;
        w.unit_id = (int32_t)ui;
        wp = &w;
    }
    {
        int survivor = ow_ua_tick(&ctx->actors, (uint32_t)s, ow_hy_ground_test, &gctx,
                                  sim->clock.scale, wp, &sim->rng_state, pos, ang);
        if (w.regroup)
            ai_order_escort(sim, &ctx->players_order);
        /* 0x453EA0 removes those who fall out of the world directly, whatever
         * armour they have (ai_last_died after the last one). */
        if (w.hp_lost != 0) {
            if (!survivor) return 1;
            u->hp = w.hp_lost < u->hp ? u->hp - w.hp_lost : 1;
        }
        if (!survivor) {
            /* a dropship that has blown up: its squad counts nobody any
             * more, even when no event has told of its end */
            if (sq->type == 5012) u->hp = 0;
            if (u->hp <= 0) u->alive = 0;
            return u->hp <= 0;
        }
    }
    if (sq->escort) {
        /* +0x54, the mean over as many members as live, from the first on,
         * whoever of them has died */
        int32_t m, k;
        for (k = 0; k < 3; k++) {
            uint32_t sum = 0u;
            for (m = 0; m < sq->living && m < OW_UA_MAX_MEMBERS; m++)
                sum += (uint32_t)sq->m[m].hy.pos[k];
            pos[k] = (int32_t)sum / sq->living;
        }
    }
    memcpy(u->pos, pos, sizeof u->pos);
    u->pos_frac[0] = u->pos_frac[1] = u->pos_frac[2] = 0.0f;
    u->yaw_deg = (float)((int32_t)(uint16_t)ang[2] & 0xFFF) * (360.0f / 4096.0f);
    return 1;
}

/* The 16-byte order record unit_orders_parse (0x4829C8) leaves in a squad
 * (+0xA8 + 16 * order): the command and target type, then by target type
 * the count at +0xAE and the parameter bytes from +0xAF. A unit (0) or a
 * model (1) keeps params[0]'s low byte, a point (2) params[1]'s (a nav
 * point), a point list (3) its count and nav points; an area (4) and the
 * current location (5) keep nothing. A unit without orders gets Hold at
 * its current location, count 1 (0x482B16). */
static void ai_order_record(const ow_mis_unit *mu, int32_t oi, ow_hy_order_view *v)
{
    const ow_mis_unit_order *o;
    uint32_t k, n;

    memset(v, 0, sizeof *v);
    if (mu == NULL || mu->order_count == 0u) {
        v->command = OW_ORD_HOLD;
        v->target = 5u;
        v->len = 1u;
        return;
    }
    if (oi < 0 || (uint32_t)oi >= mu->order_count)
        oi = 0; /* unit_create leaves +0xA7 at 0 */
    o = &mu->orders[oi];
    v->command = (uint8_t)o->command;
    v->target = (uint8_t)o->target;
    switch (v->target) {
    case 0u:
    case 1u:
        v->len = 1u;
        v->nav[0] = (uint8_t)o->params[0];
        break;
    case 2u:
        v->len = 1u;
        v->nav[0] = (uint8_t)o->params[1];
        break;
    case 3u:
        v->len = (uint8_t)o->params[0];
        n = (uint32_t)o->params[0];
        for (k = 0u; k < n && k < 8u; k++)
            v->nav[k] = (uint8_t)o->params[1u + k];
        break;
    default:
        break;
    }
}

/* nav_point_get (0x4843A8) of the record's byte at the squad's step
 * (+0xAF + +0x98). The original reads past the mission's navs for a bad
 * index; the port has no point there. */
static const ow_mis_nav_point *ai_order_nav(const ow_sim *sim, const ow_hy_order_view *ov,
                                            int32_t step)
{
    uint8_t idx;
    if (step < 0 || step >= (int32_t)sizeof ov->nav)
        return NULL;
    idx = ov->nav[step];
    if ((uint32_t)idx >= sim->mission.nav_count)
        return NULL;
    return &sim->mission.nav_points[idx];
}

/* squad_unmaterialized_order_tick (0x411B7C) for squad ui with the order
 * record ov: Patrol & Evade and Patrol & Defend walk to the nav of the
 * squad's step, Search & Destroy does so while it has no target, Attack
 * walks to its unit (the player, or a squad with anyone alive) or point,
 * and Exit takes the squad out. The other commands, Hunt and Flee among
 * them, stand. Every command but Patrol & Evade then fights in the
 * abstract when the cooldown has run out and the target is a unit
 * (squad_abstract_combat 0x4119C4). dt is the frame's 70 Hz ticks. */
static void ai_unmat_order_tick(ow_sim *sim, ow_ai_ctx *ctx, uint32_t ui,
                                const ow_hy_order_view *ov, int32_t dt)
{
    ow_sim_unit *u = &sim->units[ui];
    const int32_t *dst = NULL;
    const ow_mis_nav_point *np;
    /* +0xDA: squad_acquire_target (0x413FE0) sets 1 for any actor it picks,
     * and its members' rules 2 for the player */
    const int32_t own = ctx->actors.by_mis[ui];
    const int has_target = own >= 0 ? ctx->actors.squads[own].target_kind != 0u
                                    : (u->target_unit >= 0 || u->target_player >= 0);
    int fights = 1;

    switch (ov->command) {
    case OW_ORD_PATROL_EVADE:
        fights = 0;
        /* fall through */
    case OW_ORD_PATROL_DEFEND:
        np = ai_order_nav(sim, ov, u->route_step);
        if (np != NULL) dst = np->world_pos;
        break;
    case OW_ORD_SEARCH_DESTROY:
        if (!has_target) {
            np = ai_order_nav(sim, ov, u->route_step);
            if (np != NULL) dst = np->world_pos;
            fights = 0;
        }
        break;
    case OW_ORD_ATTACK:
        if (ov->target == 0u) {
            /* mission_unit_find (0x4860C4) of the record's unit */
            int32_t tidx = (int32_t)ov->nav[0];
            if (sim->player.unit_index >= 0 && tidx == sim->player.unit_index) {
                dst = sim->player.pos;
            } else if ((uint32_t)tidx < sim->unit_count &&
                       sim->units[tidx].active && sim->units[tidx].alive) {
                dst = sim->units[tidx].pos;
            }
        } else if (ov->target == 2u) {
            np = ai_order_nav(sim, ov, u->route_step);
            if (np != NULL) dst = np->world_pos;
        }
        break;
    case OW_ORD_DEFEND:
    case OW_ORD_HOLD:
        break;
    case OW_ORD_EXIT_DB:
        u->active = 0;
        u->ai_state = OW_ORD_EXIT_DB;
        return;
    default:
        return; /* Freeze, Hide Behind, 9, Fire On, Hunt, Flee: nothing */
    }
    if (dst != NULL) {
        int32_t to[3];
        to[0] = dst[0];
        to[1] = dst[1];
        to[2] = dst[2];
        ow_units_core_abstract_move(u->pos, to, (uint16_t)u->type_id, dt);
    }
    if (fights && (own >= 0 || u->target_unit >= 0))
        ai_abstract_combat(sim, ctx, ui);
}

/* squad_waypoint_tick (0x411808) for a live squad that is not the
 * player's: the nav of its step (whatever the order; a Hold keeps nav 0).
 * A materialized squad whose members the port runs has arrived when every
 * live member has entered the radius (0x454A34). Other squads use their
 * current position and the nav's radius (vec3_distance 0x4C68B8). Arriving
 * posts "unit reaches nav point" (trigger_event_fire 0x485E2C), which may
 * change the order, then moves to the next step of the order it then has,
 * wrapping at its count. */
static void ai_waypoint_tick(ow_sim *sim, ow_ai_ctx *ctx, uint32_t ui)
{
    ow_sim_unit *u = &sim->units[ui];
    const ow_mis_nav_point *np;
    ow_hy_order_view ov;
    int32_t radius, step;
    int arrived, handled = 0;
    uint8_t nav;

    (void)ctx;
    ai_squad_order(sim, ui, &ov);
    np = ai_order_nav(sim, &ov, u->route_step);
    if (np == NULL)
        return;
    nav = ov.nav[u->route_step];
    radius = (int32_t)((uint32_t)np->acceptance_radius << 5);
    arrived = ai_member_arrivals(sim, ui, np->world_pos, radius, &handled, &u->arrived_members);
    if (!handled)
        arrived = (ow_proj_dist_approx(np->world_pos, u->pos) <= radius);
    if (!arrived)
        return;
    u->last_nav_hit = (int32_t)nav;
    ow_sim_broadcast_trigger_event(sim, 1u, (int32_t)ui, 4, (int32_t)nav, 0);
    ai_squad_order(sim, ui, &ov);
    step = u->route_step + 1;
    if ((int32_t)ov.len <= step)
        step = 0;
    u->route_step = step;
    u->arrived_members = 0;
}

/* The end of units_update_tick for the player's squad (0x4121A7 to 0x412241):
 * it stands for him on the map, and learns what he wants of it. */
static void ai_mates_follow(ow_sim *sim, ow_ai_ctx *ctx, uint32_t ui)
{
    ow_ua_squad *sq = &ctx->actors.squads[ctx->actors.by_mis[ui]];
    memcpy(ctx->mates_from, sim->player.pos, sizeof ctx->mates_from);
    memcpy(sq->ang, sim->player.combat.body.angles, sizeof sq->ang);
    ctx->own_order[ctx->actors.by_mis[ui]].given = 1;
    ctx->own_order[ctx->actors.by_mis[ui]].order = ctx->players_order;
}

/* Step a single active alive non-player unit through all 13 orders */
static void ai_step_unit(ow_sim *sim, ow_ai_ctx *ctx, uint32_t ui,
                         int32_t dt_ticks, float dt_s)
{
    ow_sim_unit *u = &sim->units[ui];
    const ow_mis_unit *mu = &sim->mission.units[ui];
    const ow_mis_unit_order *ord = NULL;
    ow_unit_class_spec spec = ow_unit_stats_get((uint16_t)u->type_id);
    int is_flying = ((spec.flags & OW_UCLASS_FLYING) != 0u);
    int is_turret = ((spec.flags & OW_UCLASS_TURRET) != 0u);
    uint8_t cmd = OW_ORD_HOLD;
    int32_t tgt_pos[3] = { 0, 0, 0 };
    int have_target = 0;
    int members_own = 0;
    /* units_update_tick (0x411E78) takes the frame's 70 Hz ticks (0x4CC53C) */
    int32_t dt70 = sim->clock_exact ? sim->clock.dt_ticks : dt_ticks;
    ow_hy_order_view ov;

    /* Tick cooldowns */
    if (u->fire_cd_ticks > 0) {
        u->fire_cd_ticks -= dt_ticks;
        if (u->fire_cd_ticks < 0) u->fire_cd_ticks = 0;
    }
    if (u->fire_sig_ticks > 0) {
        u->fire_sig_ticks -= dt_ticks;
        if (u->fire_sig_ticks < 0) u->fire_sig_ticks = 0;
    }
    /* +0xE4, in the frame's 70 Hz ticks */
    if (ctx->units[ui].abstract_cd_ticks > 0) {
        ctx->units[ui].abstract_cd_ticks -= dt70;
        if (ctx->units[ui].abstract_cd_ticks < 0) ctx->units[ui].abstract_cd_ticks = 0;
    }
    u->anim_time_s += dt_s;

    ai_squad_order(sim, ui, &ov);
    cmd = ov.command;
    if (!u->is_player && u->active_order >= 0 && (uint32_t)u->active_order < mu->order_count)
        ord = &mu->orders[u->active_order];

    /* The target scan comes first, for every live squad (0x411F09,
     * 0x4120CE): the i16 timer +0xE0 counts down in 70 Hz ticks, and at 0
     * or below the squad looks for a target and draws the next wait,
     * (rand() & 0x1F) + 0x69 */
    if (ctx->units[ui].scan_cd_ticks <= 0) {
        /* Level-free tactical simulations use the class radar values.
         * In a level the initial actor signals are zero until movement
         * or a shot lights them up. Keep the player scan for a multiplayer game by our own rules. */
        int have_actors = (uint32_t)ctx->actors.by_mis[ui] < ctx->actors.squad_count;
        int use_actors = have_actors && sim->has_dpc && (!sim->mission.multiplayer || sim->peers != NULL);
        if (use_actors || (have_actors && ow_marine_type(ctx->actors.squads[ctx->actors.by_mis[ui]].type)))
            ai_actor_scan(sim, ctx, ui, &ov);
        if (!use_actors)
            ai_acquire_target(sim, ui);
        ctx->units[ui].scan_cd_ticks = ow_units_core_next_scan_cd(ai_rand15_cb, sim);
    } else {
        ctx->units[ui].scan_cd_ticks =
            (int32_t)(int16_t)(uint16_t)((uint32_t)ctx->units[ui].scan_cd_ticks - (uint32_t)dt70);
    }

    /* An unmaterialized squad follows its order as the original does
     * (0x411B7C), from its order record */
    if (!u->lod_materialized) {
        ai_unmat_order_tick(sim, ctx, ui, &ov, dt70);
        if (u->active)
            u->ai_state = (int32_t)ov.command;
        return;
    }

    /* A member may post an event that switches the order. Read the
     * command again after the members, as units_update_tick does at
     * 0x412094, before deciding Exit, Freeze or abstract combat. */
    members_own = ai_step_members(sim, ctx, ui, dt_ticks);
    if (!u->alive) return;
    if (members_own) {
        ai_squad_order(sim, ui, &ov);
        cmd = ov.command;
    }

    /* Order 7: Exit Db (immediate deactivation) */
    if (cmd == OW_ORD_EXIT_DB) {
        int32_t s = ctx->actors.by_mis[ui];
        if (s >= 0 && ctx->actors.squads[s].materialized) {
            ow_ua_dematerialize(&ctx->actors, (uint32_t)s);
            ctx->actors_own[ui] = 0;
        }
        u->active           = 0;
        u->lod_materialized = 0;
        u->ai_state         = OW_ORD_EXIT_DB;
        return;
    }

    /* Order 6: Freeze (completely immobile & silent) */
    if (cmd == OW_ORD_FREEZE) {
        u->ai_state = OW_ORD_FREEZE;
        return;
    }

    have_target = ai_get_target_pos(sim, u, tgt_pos);
    u->ai_state = (int32_t)cmd;

    /* A squad whose members the port runs does only what the original does
     * after the members' tick (0x412094): Patrol & Defend to Hold fight in
     * the abstract when the cooldown has run out and the target is a unit.
     * Hold marines already submitted individual shots in ai_step_members. */
    if (members_own) {
        if (cmd >= OW_ORD_PATROL_DEFEND && cmd <= OW_ORD_HOLD)
            ai_abstract_combat(sim, ctx, ui);
        return;
    }

    /* Materialized (LOD-9) full tactical AI: movement, formations, LOS, firing */
    {
        float spd = (float)spec.move_speed;
        int32_t dst[3], acc = 320;
        float eyaw = 0.0f;

        switch (cmd) {
        case OW_ORD_PATROL_EVADE:
            if (!is_turret && ai_resolve_order_nav(sim, u, ord, dst, &acc)) {
                if (have_target && ai_dist_2d_f(u->pos, tgt_pos) < 1600.0f) {
                    /* Evade slightly perpendicular to threat while advancing */
                    float dx = (float)((int64_t)dst[0] - (int64_t)u->pos[0]);
                    float dy = (float)((int64_t)dst[1] - (int64_t)u->pos[1]);
                    float dlen = sqrtf(dx * dx + dy * dy);
                    if (dlen > 1.0f) {
                        float s = (float)ctx->units[ui].evade_sign * 320.0f;
                        dst[0] += (int32_t)((-dy / dlen) * s);
                        dst[1] += (int32_t)((dx / dlen) * s);
                    }
                }
                ai_move_unit_toward(sim, u, dst, spd, dt_s, is_flying);
            }
            break;

        case OW_ORD_PATROL_DEFEND:
            if (!is_turret && ai_resolve_order_nav(sim, u, ord, dst, &acc)) {
                ai_move_unit_toward(sim, u, dst, spd, dt_s, is_flying);
            }
            if (have_target) {
                ai_fire_at_point(sim, ctx, ui, &spec, tgt_pos,
                                 u->target_unit, u->target_player, 1);
            }
            break;

        case OW_ORD_SEARCH_DESTROY:
            if (have_target) {
                /* Damaged non-boss ground squad evades/backs off under fire (e.g. oasis6 d1) */
                if (!is_turret && !is_flying && u->side == 1 &&
                    (spec.flags & OW_UCLASS_BOSS) == 0u &&
                    u->max_hp > 0 && u->hp * 2 <= u->max_hp &&
                    ai_dist_2d_f(u->pos, tgt_pos) < 5120.0f) {
                    float dx = (float)((int64_t)u->pos[0] - (int64_t)tgt_pos[0]);
                    float dy = (float)((int64_t)u->pos[1] - (int64_t)tgt_pos[1]);
                    float len = sqrtf(dx * dx + dy * dy);
                    if (len < 1.0f) { dx = 1.0f; dy = 0.0f; len = 1.0f; }
                    dst[0] = u->pos[0] + (int32_t)((dx / len) * 1536.0f);
                    dst[1] = u->pos[1] + (int32_t)((dy / len) * 1536.0f);
                    dst[2] = u->pos[2];
                    ai_move_unit_toward(sim, u, dst, spd, dt_s, 0);
                } else if (!is_turret && ai_dist_2d_f(u->pos, tgt_pos) > 960.0f) {
                    ai_move_unit_toward(sim, u, tgt_pos, spd, dt_s, is_flying);
                }
                ai_fire_at_point(sim, ctx, ui, &spec, tgt_pos,
                                 u->target_unit, u->target_player, 1);
            } else if (!is_turret && ai_resolve_order_nav(sim, u, ord, dst, &acc)) {
                ai_move_unit_toward(sim, u, dst, spd, dt_s, is_flying);
            }
            break;

        case OW_ORD_ATTACK:
            if (!is_turret) {
                int have_dst = 0;
                int is_nav_dst = 0;
                if (ai_resolve_order_unit_pos(sim, ord, dst, &eyaw)) {
                    have_dst = 1;
                } else if (have_target) {
                    dst[0] = tgt_pos[0]; dst[1] = tgt_pos[1]; dst[2] = tgt_pos[2];
                    have_dst = 1;
                } else if (ai_resolve_order_nav(sim, u, ord, dst, &acc)) {
                    have_dst   = 1;
                    is_nav_dst = 1;
                }
                if (have_dst) {
                    if (is_nav_dst) {
                        ai_move_unit_toward(sim, u, dst, spd, dt_s, is_flying);
                    } else if (ai_dist_2d_f(u->pos, dst) > 640.0f) {
                        ai_move_unit_toward(sim, u, dst, spd, dt_s, is_flying);
                    }
                }
            }
            if (have_target) {
                ai_fire_at_point(sim, ctx, ui, &spec, tgt_pos,
                                 u->target_unit, u->target_player, 1);
            }
            break;

        case OW_ORD_DEFEND: {
            int32_t anchor[3];
            if (ai_resolve_order_unit_pos(sim, ord, anchor, &eyaw)) {
                /* Defend target unit */
            } else if (ai_resolve_order_nav(sim, u, ord, anchor, &acc)) {
                /* Defend nav point */
            } else {
                anchor[0] = ctx->units[ui].home_pos[0];
                anchor[1] = ctx->units[ui].home_pos[1];
                anchor[2] = ctx->units[ui].home_pos[2];
            }
            if (!is_turret) {
                if (ai_dist_2d_f(u->pos, anchor) > 1280.0f) {
                    ai_move_unit_toward(sim, u, anchor, spd, dt_s, is_flying);
                } else if (have_target && ai_dist_2d_f(anchor, tgt_pos) <= 2400.0f &&
                           ai_dist_2d_f(u->pos, tgt_pos) > 768.0f) {
                    ai_move_unit_toward(sim, u, tgt_pos, spd * 0.75f, dt_s, is_flying);
                }
            }
            if (have_target) {
                ai_fire_at_point(sim, ctx, ui, &spec, tgt_pos,
                                 u->target_unit, u->target_player, 1);
            }
            break;
        }

        case OW_ORD_HOLD:
            if (have_target) {
                ai_fire_at_point(sim, ctx, ui, &spec, tgt_pos,
                                 u->target_unit, u->target_player, 1);
            }
            break;

        case OW_ORD_HIDE_BEHIND: {
            int32_t cover[3];
            int has_cover = ai_resolve_order_nav(sim, u, ord, cover, &acc);
            if (!has_cover) {
                has_cover = ai_resolve_order_unit_pos(sim, ord, cover, &eyaw);
            }
            if (has_cover && !is_turret) {
                if (have_target) {
                    float dx = (float)((int64_t)cover[0] - (int64_t)tgt_pos[0]);
                    float dy = (float)((int64_t)cover[1] - (int64_t)tgt_pos[1]);
                    float len = sqrtf(dx * dx + dy * dy);
                    if (len > 1.0f) {
                        cover[0] += (int32_t)((dx / len) * 512.0f);
                        cover[1] += (int32_t)((dy / len) * 512.0f);
                    }
                }
                if (ai_dist_2d_f(u->pos, cover) > 128.0f) {
                    ai_move_unit_toward(sim, u, cover, spd, dt_s, is_flying);
                }
            }
            if (have_target && ai_dist_2d_f(u->pos, tgt_pos) < 2048.0f) {
                ai_fire_at_point(sim, ctx, ui, &spec, tgt_pos,
                                 u->target_unit, u->target_player, 1);
            }
            break;
        }

        case OW_ORD_ESCORT: {
            int32_t epos[3];
            int has_esc = ai_resolve_order_unit_pos(sim, ord, epos, &eyaw);
            if (!has_esc && u->side == 0 && sim->player.hp > 0) {
                epos[0] = sim->player.pos[0];
                epos[1] = sim->player.pos[1];
                epos[2] = sim->player.pos[2];
                eyaw    = sim->player.yaw_deg;
                has_esc = 1;
            }
            if (has_esc && !is_turret) {
                float off[3];
                uint32_t wing_rank = (ui % 4u) + 1u;
                ow_ai_formation_offset(u->formation, wing_rank, eyaw, off);
                dst[0] = epos[0] + (int32_t)off[0];
                dst[1] = epos[1] + (int32_t)off[1];
                dst[2] = epos[2];
                if (ai_dist_2d_f(u->pos, dst) > 160.0f || is_flying) {
                    ai_move_unit_toward(sim, u, dst, spd, dt_s, is_flying);
                } else {
                    u->yaw_deg = eyaw;
                }
            }
            if (have_target) {
                ai_fire_at_point(sim, ctx, ui, &spec, tgt_pos,
                                 u->target_unit, u->target_player, 1);
            }
            break;
        }

        case OW_ORD_FIRE_ON: {
            int32_t fire_dst[3];
            int have_fire = 0;
            int fu = -1, fp = -1;

            if (ai_resolve_order_unit_pos(sim, ord, fire_dst, &eyaw)) {
                have_fire = 1;
                if (ord != NULL && ord->params[0] == sim->player.unit_index) {
                    fp = sim->local_player_slot;
                } else if (ord != NULL) {
                    fu = ord->params[0];
                }
            } else if (ai_resolve_order_nav(sim, u, ord, fire_dst, &acc)) {
                have_fire = 1;
            } else if (have_target) {
                fire_dst[0] = tgt_pos[0]; fire_dst[1] = tgt_pos[1]; fire_dst[2] = tgt_pos[2];
                have_fire = 1;
                fu = u->target_unit;
                fp = u->target_player;
            }
            if (have_fire) {
                /* Suppressive fire on nav does not require entity hit, still checks LOS */
                ai_fire_at_point(sim, ctx, ui, &spec, fire_dst, fu, fp, 1);
            }
            break;
        }

        case OW_ORD_HUNT:
            if (!have_target && u->side == 1 && sim->player.hp > 0 &&
                ai_player_effective_sig(sim, sim->local_player_slot) > 0) {
                /* Active hunt pursues player even beyond passive radar threshold */
                tgt_pos[0] = sim->player.pos[0];
                tgt_pos[1] = sim->player.pos[1];
                tgt_pos[2] = sim->player.pos[2];
                u->target_player = sim->local_player_slot;
                have_target = 1;
            }
            if (have_target) {
                if (!is_turret && ai_dist_2d_f(u->pos, tgt_pos) > 768.0f) {
                    ai_move_unit_toward(sim, u, tgt_pos, spd, dt_s, is_flying);
                }
                ai_fire_at_point(sim, ctx, ui, &spec, tgt_pos,
                                 u->target_unit, u->target_player, 1);
            }
            break;

        case OW_ORD_FLEE:
            if (!is_turret) {
                if (ai_resolve_order_nav(sim, u, ord, dst, &acc)) {
                    ai_move_unit_toward(sim, u, dst, spd * 1.15f, dt_s, is_flying);
                } else if (have_target) {
                    float dx = (float)((int64_t)u->pos[0] - (int64_t)tgt_pos[0]);
                    float dy = (float)((int64_t)u->pos[1] - (int64_t)tgt_pos[1]);
                    float len = sqrtf(dx * dx + dy * dy);
                    if (len < 1.0f) { dx = 1.0f; dy = 0.0f; len = 1.0f; }
                    dst[0] = u->pos[0] + (int32_t)((dx / len) * 2048.0f);
                    dst[1] = u->pos[1] + (int32_t)((dy / len) * 2048.0f);
                    dst[2] = u->pos[2];
                    ai_move_unit_toward(sim, u, dst, spd * 1.15f, dt_s, is_flying);
                }
            }
            break;

        default:
            break;
        }
    }
}

/* ---------------------------------------------------------------------------
 * 6. Main Per-Tick Entrypoint: ow_ai_step
 * --------------------------------------------------------------------------- */

/* motion_apply (0x4159AC) for one who is drawn: his pose stays in the model.
 * tilt: how far he leans forward besides (+0x130), which his motion does not
 * know of */
static void ai_wear_suit(ow_ai_ctx *ctx, const ow_dpc_scene *model, const ow_motion_pose *pose, int32_t tilt)
{
    int i;
    for (i = 0; i < OW_AI_SUIT_MODELS; i++) {
        ai_suit *suit = &ctx->suits[i];
        if (suit->model != NULL && suit->model != model) continue;
        suit->model = model;
        memcpy(suit->joint.pos, pose->pos, sizeof suit->joint.pos);
        memcpy(suit->joint.angles, pose->turned[0], sizeof suit->joint.angles);
        suit->joint.angles[0] = (int16_t)(suit->joint.angles[0] + tilt);
        return;
    }
}

/* Whose visuals are to be seen, by their numbers: the squad, and which of it */
_Static_assert(OW_UA_VISUALS <= OW_COL_MAX_VISUALS, "there is room for everybody");
static void ai_visuals(const ow_sim *sim, const ow_ai_ctx *ctx, const ow_ua_squad *owner[OW_UA_VISUALS],
                       int32_t who[OW_UA_VISUALS])
{
    uint32_t s;
    int32_t m;
    memset(owner, 0, OW_UA_VISUALS * sizeof *owner);
    memset(who, 0, OW_UA_VISUALS * sizeof *who);
    for (s = 0; s < ctx->actors.squad_count; s++) {
        const ow_ua_squad *sq = &ctx->actors.squads[s];
        if (!sq->materialized || sq->mis_index < 0 || (uint32_t)sq->mis_index >= sim->unit_count ||
            !sim->units[sq->mis_index].active)
            continue;
        for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; m++) {
            if (!ai_shown(sq, &sq->m[m])) continue;
            owner[sq->m[m].visual] = sq;
            who[sq->m[m].visual] = m;
        }
    }
}

/* Whether a player's figure is to be seen on this machine (+0x0C of his visual): his own only when
 * the camera is not in his eyes (0x46E974) */
int ow_ai_pilot_shown(const ow_sim *sim, int slot)
{
    const ow_sim_remote_player *rp = &sim->players[slot];
    const ow_body_state *b = &rp->combat.body;
    return rp->active && b->hidden == 0u &&
           (slot != sim->local_player_slot || b->dead != 0u || sim->camera.view != OW_VIEW_FIRST);
}

/* Whose turn it is of the players of a network game: every machine has its own player first in its
 * list, and the visual that was made last comes first */
int ow_ai_pilot_turn(const ow_sim *sim, int k)
{
    const int last = (int)OW_SIM_MAX_PLAYERS - 1, own = sim->local_player_slot, slot = last - k;
    return k == last ? own : slot > own ? slot : slot - 1;
}

/* The same for the players of a network game */
static void ai_pilot_poses(ow_sim *sim, ow_ai_ctx *ctx, int32_t dt)
{
    int k;
    for (k = 0; k < (int)OW_SIM_MAX_PLAYERS; k++) {
        const int slot = ow_ai_pilot_turn(sim, k);
        const ow_player_combat_ext *pc = &sim->players[slot].combat;
        const ow_body_state *body = &pc->body;
        const int female = pc->gender != 0;
        const ow_mc_motion *motions = sim->suit_motion[female];
        const ow_dpc_scene *suit;
        if (!ow_ai_pilot_shown(sim, slot) || (uint32_t)pc->suit_class >= OW_SIM_SUIT_CLASSES) continue;
        suit = sim->mp_suits[pc->suit_class][female];
        if (!motions || !suit || body->posture >= 30 || !motions[body->posture].frame_count || body->posture_rate <= 0)
            continue;
        (void)ow_body_motion_pose(&ctx->pilot_pose[slot], &motions[body->posture], body->posture,
                                  body->posture_time - dt, body->posture_rate);
        ai_wear_suit(ctx, suit, &ctx->pilot_pose[slot], body->pitch_tilt);
    }
}

/* The poses of the marines and of the player, for whatever meets them in the
 * next frame: a player's body (0x4EAFF0) and the shots (0x477AA0). Both find a
 * model's joint 1 as the last draw left it, for everyone who wears that suit.
 * The visual that was made last is drawn first, and the player's comes at the
 * end. One in a glider leaves his model as it is (0x49E1CB). The poses are kept
 * even when the renderer is disabled. */
static void ai_marine_poses(ow_sim *sim, ow_ai_ctx *ctx)
{
    const int32_t dt = sim->clock.dt_ticks > 0 ? sim->clock.dt_ticks : 2;
    const ow_body_state *body = &sim->player.combat.body;
    const int female = sim->player.combat.gender != 0;
    const ow_ua_squad *owner[OW_UA_VISUALS];
    int32_t who[OW_UA_VISUALS];
    const ow_mc_motion *motions;
    int k;
    ai_visuals(sim, ctx, owner, who);
    for (k = OW_UA_VISUALS - 1; k >= 0; k--) {
        const ow_dpc_scene *model;
        const ow_ua_member *mb;
        ai_marine_pose *pose;
        int clip;
        if (owner[k] == NULL || !ow_marine_type(owner[k]->type)) continue;
        mb = &owner[k]->m[who[k]];
        pose = &ctx->marine_pose[owner[k] - ctx->actors.squads][who[k]];
        clip = mb->alive ? mb->marine.clip : OW_MARINE_CLIP_DEAD; /* 0x49E232 */
        (void)ai_member_model(sim, owner[k], who[k], &model);
        motions = sim->suit_motion[mb->marine.female];
        if (!motions || !model || clip >= 30 || !motions[clip].frame_count)
            continue;
        if (!pose->valid || pose->clip != clip) {
            /* 0x49E9DD starts the new clip instead of advancing it. */
            pose->valid = 1;
            pose->clip = clip;
            pose->time = -ow_body_motion_delay(clip);
        } else {
            pose->time = ow_body_motion_pose(&pose->pose, &motions[clip], clip, pose->time, 8) + dt;
        }
        if (mb->marine.mode != OW_MARINE_GLIDE)
            ai_wear_suit(ctx, model, &pose->pose, 0);
    }
    if (sim->peers != NULL) {
        ai_pilot_poses(sim, ctx, dt);
        return;
    }
    motions = sim->suit_motion[female];
    if (motions && sim->suit_model[female] &&
        sim->player.combat.suit_class == sim->mission.suit && body->posture < 30 &&
        motions[body->posture].frame_count && body->posture_rate > 0) {
        (void)ow_body_motion_pose(&ctx->player_pose, &motions[body->posture], body->posture,
                                  body->posture_time - dt, body->posture_rate);
        ai_wear_suit(ctx, sim->suit_model[female], &ctx->player_pose, body->pitch_tilt);
    }
}

void ow_ai_sides_of_nobody(ow_sim *sim)
{
    ow_ai_ctx *ctx = sim->ai_ctx;
    uint32_t i;
    int m;
    for (i = 0u; i < sim->unit_count && i < OW_MIS_MAX_UNITS; i++)
        if (!sim->units[i].is_player) sim->units[i].side = 2;
    for (i = 0u; ctx != NULL && i < ctx->actors.squad_count; i++) {
        ctx->actors.squads[i].side = 2;
        for (m = 0; m < OW_UA_MAX_MEMBERS; m++) ctx->actors.squads[i].m[m].lab.side = 2;
    }
}

/* In a network game the players are in the way as well, and then the flags or the ball, the last of
 * the mission's list first. Whoever has moved in this update is where he is now, and the rest where
 * they were. */
void ow_ai_crowd_of_peers(ow_sim *sim)
{
    const ow_peers *ps = sim->peers;
    int i, k;
    if (ps == NULL || sim->ai_ctx == NULL) return;
    sim->crowd.count = sim->crowd.members;
    for (k = 0; k < (int)OW_SIM_MAX_PLAYERS && sim->crowd.count < OW_COL_MAX_VISUALS; k++) {
        const int slot = ow_ai_pilot_turn(sim, k);
        const ow_sim_remote_player *rp = &sim->players[slot];
        ow_col_visual *v = &sim->crowd.visuals[sim->crowd.count];
        const ow_dpc_scene *model = (uint32_t)rp->combat.suit_class < OW_SIM_SUIT_CLASSES
                                  ? sim->mp_suits[rp->combat.suit_class][rp->combat.gender != 0] : NULL;
        const ow_col_joint *joint = ow_ai_suit_joint(sim, model);
        if (model == NULL || !ow_ai_pilot_shown(sim, slot)) continue;
        memset(v, 0, sizeof *v);
        v->model  = model;
        v->squad  = v->member = -1;
        v->player = slot + 1;
        memcpy(v->pos, rp->combat.body.figure, sizeof v->pos);
        memcpy(v->mat, rp->combat.body.obj_rot, sizeof v->mat);
        v->suit = joint != NULL;
        if (joint != NULL) v->joint = *joint;
        sim->crowd.count++;
    }
    for (i = ps->thing_count - 1; i >= 0 && sim->crowd.count < OW_COL_MAX_VISUALS; i--) {
        const ow_peer_thing *t = &ps->thing[ps->things[i]];
        ow_col_visual *v = &sim->crowd.visuals[sim->crowd.count];
        if (!t->shown || !t->solid || sim->thing_model[ps->things[i]] == NULL) continue;
        memset(v, 0, sizeof *v);
        v->model = sim->thing_model[ps->things[i]];
        v->squad = v->member = -1;
        memcpy(v->pos, t->at, sizeof v->pos);
        ow_col_angles_to_matrix(t->ang, v->mat);
        sim->crowd.count++;
    }
}

/* Who will be in the way of the players' bodies in the next frame: everybody
 * who is to be seen and lives, where his visual is now. */
static void ai_crowd(ow_sim *sim, ow_ai_ctx *ctx)
{
    const ow_ua_squad *owner[OW_UA_VISUALS];
    int32_t who[OW_UA_VISUALS];
    int k;
    ai_visuals(sim, ctx, owner, who);
    sim->crowd.count = 0;
    for (k = OW_UA_VISUALS - 1; k >= 0; k--) {
        ow_col_visual *v = &sim->crowd.visuals[sim->crowd.count];
        const ow_ua_member *mb;
        const ow_dpc_scene *model;
        if (owner[k] == NULL) continue;
        (void)ai_member_model(sim, owner[k], who[k], &model);
        mb = &owner[k]->m[who[k]];
        if (model == NULL || !mb->alive) continue; /* 0x4EB22C, 0x45451D: the dead are not solid */
        memset(v, 0, sizeof *v);
        v->model  = model;
        v->squad  = (int32_t)(owner[k] - ctx->actors.squads);
        v->member = who[k];
        memcpy(v->pos, mb->hy.model.pos, sizeof v->pos);
        memcpy(v->mat, mb->hy.model.mat, sizeof v->mat);
        if (ow_marine_type(owner[k]->type)) {
            const ow_col_joint *joint = ow_ai_suit_joint(sim, model);
            v->suit = joint != NULL;
            if (joint != NULL) v->joint = *joint;
        } else {
            v->pose = ai_pose(ctx, owner[k], mb);
        }
        sim->crowd.count++;
    }
    sim->crowd.members = sim->crowd.count;
    ow_ai_crowd_of_peers(sim);
}

ow_motion_pose *ow_ai_player_pose(ow_sim *sim)
{
    return sim->ai_ctx != NULL ? &((ow_ai_ctx *)sim->ai_ctx)->player_pose : NULL;
}

ow_motion_pose *ow_ai_pilot_pose(ow_sim *sim, int slot)
{
    return sim->ai_ctx != NULL ? &((ow_ai_ctx *)sim->ai_ctx)->pilot_pose[slot] : NULL;
}

/* How his model stands for the picture: the class's slot +0x1C, 0x448730 and
 * 0x475B80, and for a marine 0x49E128 */
static void ai_dress(const ow_ai_ctx *ctx, const ow_ua_squad *sq, const ow_ua_member *mb, ow_anim_model *model)
{
    if (ow_marine_type(sq->type)) {
        const ow_motion_pose *pose = &ctx->marine_pose[sq - ctx->actors.squads][mb - sq->m].pose;
        const int glides = mb->marine.mode == OW_MARINE_GLIDE;
        if (!glides) ow_anim_model_pose(model, pose->pos, pose->turned);
        ow_anim_model_show(model, OW_SUIT_JETS, mb->marine.thrust != 0);
        ow_anim_model_show(model, OW_SUIT_FLASH, mb->marine.fired != 0);
        ow_anim_model_show(model, OW_SUIT_HURT, mb->marine.hp < 25);
        ow_anim_model_show(model, OW_SUIT_GLIDER, glides);
        ow_anim_model_show(model, OW_SUIT_WINGS, glides ? 8 : 7);
    } else {
        const ow_model_pose pose = ai_pose(ctx, sq, mb);
        const int queen = ow_hy_queen_type(sq->type);
        int32_t frames, pace;
        /* 0x416BC3: before his first motion he looks as the last one with his model did */
        if (mb->hy.motion.now == -1 && ow_hy_motion_info(sq->type, 0, &frames, &pace)) return;
        ow_anim_model_show(model, queen ? 2 : 1, pose.motion);
        if (queen) {
            ow_anim_model_show(model, 4, pose.frame);
            ow_anim_model_queen(model, &ctx->actors.queens[sq->type == 1270]);
        }
        ow_anim_model_show(model, queen ? 5 : 2 + pose.motion, pose.frame);
    }
}

/* 0x453C63 */
static int ai_in_water(const ow_sim *sim, const int32_t at[3])
{
    ow_col_point_query_result q;
    if (!sim->has_dpc) return 0;
    ow_col_world_point_query(&sim->dpc, at, &q);
    return (q.count > 0u && q.tags[0] == OW_VOL_WATER) || (q.count > 1u && q.tags[1] == OW_VOL_WATER);
}

void ow_ai_picture(ow_sim *sim, const ow_anim_view *view, ow_anim_clock *clock)
{
    ow_ai_ctx *ctx = (ow_ai_ctx *)sim->ai_ctx;
    const ow_ua_squad *owner[OW_UA_VISUALS];
    int32_t who[OW_UA_VISUALS];
    int k;
    if (ctx == NULL) return;
    ai_visuals(sim, ctx, owner, who);
    for (k = OW_UA_VISUALS - 1; k >= 0; k--) {
        const ow_dpc_scene *scene;
        const ow_ua_member *mb;
        ow_anim_model *model;
        ow_mesh_owner seen;
        ow_anim_view his;
        int32_t *beats;
        if (owner[k] == NULL) continue;
        beats = &ctx->actors.squads[owner[k] - ctx->actors.squads].m[who[k]].lab.beats;
        if (*beats) /* 0x41CD40, 0x432840 */
            ow_sound(sim, 0x6B, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, owner[k]->m[who[k]].hy.pos);
        *beats = 0;
        (void)ai_member_model(sim, owner[k], who[k], &scene);
        model = ow_picture_model(sim, scene);
        if (model == NULL) continue;
        mb = &owner[k]->m[who[k]];
        ai_dress(ctx, owner[k], mb, model);
        memset(&seen, 0, sizeof seen);
        memcpy(seen.at, mb->hy.model.pos, sizeof seen.at);
        if (view->scene != NULL && ai_in_water(sim, seen.at)) seen.fog = OW_PICTURE_HAZE;
        ow_anim_look_at(view, mb->hy.model.pos, mb->hy.model.mat, &seen, &his);
        ow_anim_walk(model, scene->root_offset, &his, clock);
    }
}

void ow_ai_debris_step(ow_sim *sim)
{
    ow_ai_ctx *ctx = (ow_ai_ctx *)sim->ai_ctx;
    if (ctx != NULL) ow_ua_impact_step(&ctx->actors, sim->clock.dt_ticks);
}

void ow_ai_impacts_show(const ow_sim *sim, ow_scene *scene)
{
    const ow_ai_ctx *ctx = (const ow_ai_ctx *)sim->ai_ctx;
    if (ctx != NULL) ow_ua_impacts_show(&ctx->actors, scene);
}

void ow_ai_pieces_show(const ow_sim *sim, ow_scene *scene)
{
    const ow_ai_ctx *ctx = (const ow_ai_ctx *)sim->ai_ctx;
    if (ctx != NULL) ow_ua_pieces_show(&ctx->actors, scene);
}

void ow_ai_wings(ow_sim *sim)
{
    ow_ai_ctx *ctx = (ow_ai_ctx *)sim->ai_ctx;
    uint32_t i;
    for (i = 0u; ctx != NULL && i < sim->unit_count; i++) {
        const int32_t type = (int32_t)sim->mission.units[i].type_id;
        const ow_anim_model *model = type == 1040 || type == 1060 ? ow_picture_model(sim, sim->actor_model[i]) : NULL;
        if (model == NULL) continue;
        ctx->actors.wings[type == 1060].beat = ow_anim_model_frame(model, 1, 1);
        ctx->actors.wings[type == 1060].glide = ow_anim_model_frame(model, 1, 2);
    }
}

/* What there is to hear and to see of the actors since the last time: the
 * wounded, the dying and their bursts, and the squadmates' lines, which can be
 * read as well (hud_broadcast_text, 0x471C2C). */
void ow_ai_noises(ow_sim *sim)
{
    ow_ai_ctx *ctx = (ow_ai_ctx *)sim->ai_ctx;
    const ow_marine_common *c;
    if (ctx == NULL || ctx->telling) return;
    ctx->telling = 1;
    c = &ctx->actors.marines;
    if (c->noises - ctx->noises_told > OW_ACTOR_NOISES) ctx->noises_told = c->noises - OW_ACTOR_NOISES;
    for (; ctx->noises_told != c->noises; ctx->noises_told++) {
        const ow_actor_noise *n = &c->noise[ctx->noises_told % OW_ACTOR_NOISES];
        if (n->burst > 0) {
            ow_sim_fx_event fx;
            memset(&fx, 0, sizeof fx);
            fx.kind = OW_FX_EVT_EXPLOSION;
            memcpy(fx.pos, n->pos, sizeof fx.pos);
            memcpy(fx.end_pos, n->pos, sizeof fx.end_pos);
            fx.radius = (float)n->burst;
            fx.ttl_ms = 20u * 1000u / 70u;
            fx.weapon_id = -1;
            fx.rgba[0] = 255u;
            fx.rgba[1] = 140u;
            fx.rgba[2] = 30u;
            fx.rgba[3] = 255u;
            ow_sim_push_fx_event(sim, &fx);
        }
        if (n->id < 0) continue;
        if (n->id < OW_MARINE_LINES) {
            if (n->voice == OW_HY_GOES)
                ow_sound_along(sim, n->id, n->who, n->pos);
            else if (n->voice == OW_HY_ENDS)
                ow_sound_end(sim, n->id, n->who);
            else if (n->voice == OW_HY_NEAR)
                ow_sound_near(sim, n->id, n->pos);
            else if (n->voice == OW_HY_LEAVES)
                ow_sound_left(sim, n->who, n->pos);
            else
                ow_sound(sim, n->id, n->who, OW_SOUND_AS_IT_IS, n->pos);
        } else {
            char file[OW_MARINE_LINE_FILE], text[OW_MIS_STR_CAP];
            int32_t id[3];
            const char *who, *colon, *line;
            if (ow_marine_line_show(n->id, file, id) && sim->res_strings != NULL &&
                (who = ow_pe_string_table_get(sim->res_strings, (uint32_t)id[0])) != NULL &&
                (colon = ow_pe_string_table_get(sim->res_strings, (uint32_t)id[1])) != NULL &&
                (line = ow_pe_string_table_get(sim->res_strings, (uint32_t)id[2])) != NULL) {
                snprintf(text, sizeof text, "%s%s%s", who, colon, line);
                ow_sim_push_text_message(sim, text);
            }
            ow_sound_voice(sim, n->id);
        }
    }
    ctx->telling = 0;
}

int ow_ai_step(ow_sim *sim, uint32_t dt_ms)
{
    ow_ai_ctx *ctx;
    int32_t dt_ticks;
    float dt_s;
    uint32_t i;

    if (sim == NULL || !sim->loaded) {
        return 0;
    }
    if (sim->ai_ctx == NULL) {
        if (ow_ai_init(sim) != 0) return 0;
        ow_ai_reset(sim);
    }
    ctx = (ow_ai_ctx *)sim->ai_ctx;

    if (dt_ms == 0u) dt_ms = OW_SIM_DEFAULT_DT_MS;
    if (dt_ms > 200u) dt_ms = 200u;
    dt_ticks = (int32_t)((dt_ms * 60u + 500u) / 1000u);
    if (dt_ticks < 1) dt_ticks = 1;
    dt_s = (float)dt_ms * 0.001f;

    ctx->actors.marines.left = sim->script_fx.left;
    ctx->actors.carry_player = ai_carry_player;
    ctx->actors.broken = ai_broken;
    ctx->actors.poses = ai_poses;
    ctx->actors.user = sim;

    /* 1. LOD-9 squad materialization */
    /* units_update_tick takes the frame's 70 Hz ticks (0x4CC53C) */
    ai_step_lod9(sim, ctx, sim->clock_exact ? sim->clock.dt_ticks : dt_ticks);

    /* 2. Step every active alive AI squad (including SP player wingman squad) */
    ai_captive_begin(sim, ctx);
    for (i = 0u; i < sim->unit_count && i < OW_MIS_MAX_UNITS; i++) {
        ow_sim_unit *u = &sim->units[i];
        if (!u->active || !u->alive) {
            continue;
        }
        if ((u->is_player || (int32_t)i == sim->player.unit_index) &&
            u->wingman_count <= 0) {
            continue;
        }
        ai_step_unit(sim, ctx, i, dt_ticks, dt_s);
        if (!u->alive)
            continue;
        if (ctx->actors.by_mis[i] >= 0 && ctx->actors.squads[ctx->actors.by_mis[i]].escort)
            ai_mates_follow(sim, ctx, i);
        else if (u->active) /* squad_waypoint_tick (0x411808) */
            ai_waypoint_tick(sim, ctx, i);
    }

    ai_captive_end(sim, ctx);

    ai_marine_poses(sim, ctx);
    ai_crowd(sim, ctx);

    ow_marine_voice_tick(&ctx->actors.marines.voice, sim->clock.dt_ticks > 0 ? sim->clock.dt_ticks : dt_ticks);
    ow_ai_noises(sim);
    return 1;
}

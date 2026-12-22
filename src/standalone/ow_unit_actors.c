/* ow_unit_actors.c - the squads' member actors (see the header). */
#include "ow_unit_actors.h"

#include "ow_collide.h"
#include "ow_combat.h"
#include "ow_proj_core.h"
#include "ow_units_core.h"

#include <string.h>

int ow_ua_hydran_class(int32_t type, int32_t *height, int32_t *speed)
{
    int32_t h, s;
    switch (type) {
    case 1000: h = 3;  s = 1; break;  /* master */
    case 1020: h = 4;  s = 6; break;  /* laborer */
    case 1030: h = 5;  s = 5; break;  /* defender mortar */
    case 1070: h = 10; s = 6; break;  /* walking assassin */
    case 1080: h = 10; s = 6; break;  /* baby assassin */
    case 1090: h = 4;  s = 5; break;  /* defender missile */
    case 1110: h = 3;  s = 3; break;  /* defender small */
    case 1150: h = 4;  s = 8; break;  /* walking berzerker */
    case 1160: h = 4;  s = 5; break;  /* small berzerker */
    case 1190: h = 2;  s = 7; break;  /* spawn */
    case 1210: h = 6;  s = 6; break;  /* micro assassin */
    case 1230: h = 5;  s = 5; break;  /* hopper */
    case 1250: h = 3;  s = 7; break;  /* shredder */
    case 1260: h = 6;  s = 9; break;  /* royal guard */
    default:
        return 0;
    }
    if (height != NULL) *height = h;
    if (speed != NULL) *speed = s;
    return 1;
}

void ow_ua_mis_angles(const int32_t deg[3], int16_t out[3])
{
    int32_t w[3];
    int k;
    for (k = 0; k < 3; k++) {
        /* the loader keeps each angle's low word */
        int32_t v = (int32_t)(int16_t)(uint16_t)(uint32_t)deg[k];
        if (v < 0) {
            v += 0x168;
        }
        w[k] = (v * 4096) / 0x168;
    }
    /* unit_create's order: {words[1], words[2], words[0]} */
    out[0] = (int16_t)(uint16_t)(uint32_t)w[1];
    out[1] = (int16_t)(uint16_t)(uint32_t)w[2];
    out[2] = (int16_t)(uint16_t)(uint32_t)w[0];
}

void ow_ua_formation_world(uint8_t formation, int32_t rank, int32_t spacing,
                           const int32_t mat[9], int32_t out[3])
{
    int32_t local[3];
    if (formation > 7u) {
        /* formation_offset_local's table has eight formations */
        out[0] = out[1] = out[2] = 0;
        return;
    }
    ow_units_core_formation_local(formation, (uint32_t)(rank < 0 ? 0 : rank), spacing, local);
    ow_col_mat3_mul_vec_t(mat, local, out);
}

/* unit_spawn_pos (0x413E50): the formation distance by the squad's type */
static int32_t ua_spawn_dist(int32_t type)
{
    if (type == 0x424 || type == 0x410)
        return 0x640;
    if (type == 0x1394 || type == 0x13A4 || type == 0x4B0 || type == 0x514)
        return 0x1900;
    return 0x3C0;
}

uint32_t ow_ua_build(ow_unit_actors *ua, const ow_mis_mission *mis,
                     int32_t player_squad_size, uint32_t *seed)
{
    static ow_unit_load L;
    uint32_t i, n;
    int k;

    if (ua == NULL)
        return 0u;
    memset(ua, 0, sizeof *ua);
    for (i = 0; i < OW_MIS_MAX_UNITS; i++)
        ua->by_mis[i] = -1;
    for (k = 0; k < OW_UA_VISUALS; k++)
        ua->vis_owner[k] = 0xFFu; /* the pool's setup (0x411764) */
    if (mis == NULL || seed == NULL)
        return 0u;

    n = ow_unit_load_draws(mis, player_squad_size, seed, &L);
    ua->load_draws = n;
    ua->global_74852c = L.global_74852c;

    for (i = 0; i < L.squad_count; i++) {
        const ow_unit_load_squad *ls = &L.squads[i];
        const ow_mis_unit *mu;
        ow_ua_squad *sq;
        int32_t height = 0, speed = 0, pos[3], mat[9];
        int16_t ang[3];
        int32_t m;

        if (!ls->created || ua->squad_count >= OW_UNIT_LOAD_MAX_SQUADS)
            continue; /* a failed squad's record is the next one's */
        if (ls->mis_index < 0 || (uint32_t)ls->mis_index >= mis->unit_count)
            continue;
        mu = &mis->units[ls->mis_index];
        sq = &ua->squads[ua->squad_count];
        ua->by_mis[ls->mis_index] = (int32_t)ua->squad_count;
        ua->squad_count++;

        sq->mis_index = ls->mis_index;
        sq->type = ls->type;
        sq->drop = ls->player && mis->mission_start == 2;
        sq->word_e0 = ls->word_e0;
        sq->formation = mu->formation;
        sq->members = ls->members;
        sq->first_actor = ls->first_actor;
        sq->side = (int32_t)(int8_t)mu->side;
        sq->hydran = ow_ua_hydran_class(ls->type, &height, &speed);
        for (k = 0; k < 3; k++)
            pos[k] = mu->world_pos[k];
        ow_ua_mis_angles(mu->angles, ang);
        ow_col_angles_to_matrix(ang, mat);
        for (k = 0; k < 3; k++)
            sq->ang[k] = ang[k];

        for (m = 0; m < ls->members && m < OW_UA_MAX_MEMBERS; m++) {
            ow_ua_member *mb = &sq->m[m];
            int32_t off[3];
            mb->exists = 1;
            mb->alive = 1;
            mb->visual = -1;
            mb->marine.aim_actor = -1;
            mb->marine.idle_clip = 0xFFu;
            mb->vals = ls->member[m];
            ow_ua_formation_world(sq->formation, m + (ls->player ? 1 : 0),
                                  ua_spawn_dist(ls->type), mat, off);
            for (k = 0; k < 3; k++) {
                mb->hy.pos[k] = pos[k] + off[k];
                mb->hy.ang[k] = ang[k];
            }
            if (ls->player || ls->type == 100) {
                /* 0x49E42C saves the formation point before materialization. */
                memcpy(mb->marine.goal, mb->hy.pos, sizeof mb->marine.goal);
                mb->marine.sweep = mb->marine.offset = 113;
                mb->marine.divisor = 1;
                mb->marine.mode = sq->drop ? OW_UA_GLIDE : OW_UA_WALK;
                ow_combat_escort_loadout(mis->suit, ls->player ? mis->weapons : NULL,
                                         mb->marine.weapon);
            }
            /* the actor as the factory leaves it */
            ow_hy_body_reset(&mb->hy.body);
            ow_hy_bind_body(&mb->hy);
            ow_hy_brain_reset(&mb->hy.brain);
            if (ls->type == 1020) {
                /* laborer_setup: its behaviors and rules */
                ow_hy_laborer_behaviors(&mb->hy.brain);
                mb->laborer = 1;
                ow_hy_laborer_init(&mb->lab, &mb->vals, sq->side,
                                   ow_units_core_stats_get(1020u).max_hp);
            } else if (ls->type == 1190 || ls->type == 1230) {
                /* Shared ground turns and drive, with class-specific stops. */
                if (ls->type == 1230) {
                    ow_hy_berzerker_behaviors(&mb->hy.brain);
                    ow_hy_brain_set_behavior(&mb->hy.brain, 9, ow_hy_beh_stop, 1);
                } else {
                    ow_hy_laborer_behaviors(&mb->hy.brain);
                    ow_hy_brain_set_behavior(&mb->hy.brain, 1, ow_hy_beh_halt, 0);
                    ow_hy_brain_set_behavior(&mb->hy.brain, 9, ow_hy_beh_stop, 6);
                    ow_hy_brain_set_behavior(&mb->hy.brain, 21, NULL, 0);
                }
                mb->laborer = 1;
                ow_hy_route_init(&mb->lab, &mb->vals, sq->side,
                                 ow_units_core_stats_get((uint16_t)ls->type).max_hp, ls->type);
            } else if (ls->type == 1030 || ls->type == 1090 || ls->type == 1110) {
                /* defender_mortar_setup: its behaviors and rules */
                ow_hy_laborer_behaviors(&mb->hy.brain);
                ow_hy_brain_set_behavior(&mb->hy.brain, 9, ow_hy_beh_stop, 5);
                ow_hy_brain_set_behavior(&mb->hy.brain, 11, ow_hy_beh_stop, 4);
                mb->laborer = 1;
                ow_hy_defender_init(&mb->lab, &mb->vals, sq->side,
                                    ow_units_core_stats_get((uint16_t)ls->type).max_hp, ls->type);
                if (ls->type == 1090) {
                    const ow_weapon_spec *gun;
                    mb->lab.primary = ow_units_core_missile_weapon(mu->ammunition_type);
                    gun = ow_weapon_get(mb->lab.primary);
                    if (gun)
                        mb->lab.magazine = mb->lab.capacity = gun->max_ammo;
                }
            } else if (ls->type == 1150 || ls->type == 1160) {
                /* walking_berzerker_setup: its behaviors and rules */
                ow_hy_berzerker_behaviors(&mb->hy.brain);
                mb->laborer = 1;
                ow_hy_berzerker_init(&mb->lab, &mb->vals, sq->side,
                                     ow_units_core_stats_get((uint16_t)ls->type).max_hp);
            } else if (ls->type == 1060 || ls->type == 5012) {
                /* 0x432470: the flight brain uses the same body binding. */
                ow_hy_flyer_behaviors(&mb->hy.brain);
                mb->hy.body.f44 = 1000;
                mb->hy.body.f48 = 341;
                mb->hy.body.f4c = 60;
                if (ls->type == 5012) {
                    height = 15;
                    ow_hy_dropship_init(&mb->lab, sq->side, ow_units_core_stats_get(5012u).max_hp);
                    mb->lab.phase = mb->vals.f1f0;
                } else {
                    height = 10;
                    ow_hy_flyer_init(&mb->lab, &mb->vals, sq->side,
                                     ow_units_core_stats_get(1060u).max_hp);
                }
            } else if (ls->type == 1070 || ls->type == 1080 || ls->type == 1210) {
                /* 0x41C8E0 and 0x4A4920 start with walking_assassin_setup
                 * (0x419A70). The micro assassin steers narrower. */
                ow_hy_assassin_behaviors(&mb->hy.brain);
                mb->laborer = 1;
                ow_hy_assassin_init(&mb->lab, &mb->vals, sq->side,
                                    ow_units_core_stats_get((uint16_t)ls->type).max_hp);
                if (ls->type == 1210)
                    mb->lab.steer.margin = 0x60;
                ow_hy_arm(&mb->lab, ow_units_core_stats_get((uint16_t)ls->type).primary_weapon,
                          ow_units_core_stats_get((uint16_t)ls->type).secondary_weapon);
            }
            mb->hy.height = (int8_t)height;
            mb->hy.speed = speed;
            mb->hy.mode = 0;
            mb->hy.neg_normal[0] = 0;
            mb->hy.neg_normal[1] = 0;
            mb->hy.neg_normal[2] = -0x1000; /* the first step probes ahead */
        }
    }
    return n;
}

void ow_ua_place(ow_unit_actors *ua, uint32_t s, const int32_t pos[3],
                 const int16_t ang[3])
{
    ow_ua_squad *sq;
    int32_t m, rank = 0, mat[9];
    int k;
    if (ua == NULL || s >= ua->squad_count)
        return;
    sq = &ua->squads[s];
    ow_col_angles_to_matrix(ang, mat);
    for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; m++) {
        ow_ua_member *mb = &sq->m[m];
        int32_t off[3];
        if (!mb->alive)
            continue;
        ow_ua_formation_world(sq->formation, rank, OW_UA_SPACING, mat, off);
        for (k = 0; k < 3; k++) {
            mb->hy.pos[k] = pos[k] + off[k];
            mb->hy.ang[k] = ang[k];
        }
        rank++;
    }
}

int ow_ua_materialize(ow_unit_actors *ua, uint32_t s, const int32_t pos[3],
                      const int16_t ang[3])
{
    ow_ua_squad *sq;
    int32_t m, rank = 0, mat[9];
    int k;

    if (ua == NULL || s >= ua->squad_count)
        return 0;
    sq = &ua->squads[s];
    ow_col_angles_to_matrix(ang, mat);
    for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; m++) {
        ow_ua_member *mb = &sq->m[m];
        int slot = -1;
        for (k = 0; k < OW_UA_VISUALS; k++) {
            if ((int8_t)ua->vis_owner[k] < 0) {
                slot = k;
                break;
            }
        }
        if (slot < 0)
            return 0; /* +0x3F and the cooldown stay as they are */
        /* live_unit_attach_visual (0x453464), then the owner byte */
        mb->visual = slot;
        mb->hy.has_model = 1;
        ua->vis_owner[slot] = (uint8_t)(sq->first_actor + m);
        if (mb->alive) {
            int32_t off[3];
            ow_ua_formation_world(sq->formation, rank, OW_UA_SPACING, mat, off);
            for (k = 0; k < 3; k++) {
                mb->hy.pos[k] = pos[k] + off[k];
                mb->hy.ang[k] = ang[k];
            }
            rank++;
        }
    }
    sq->materialized = 1;
    return 1;
}

void ow_ua_resume_route(ow_ua_squad *sq, int32_t step)
{
    int m;
    for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; ++m)
        if (sq->m[m].alive)
            sq->m[m].lab.route_step = (int8_t)step;
}

/* live_unit_arrived (0x454A34) latches +0x46 on the first contact.
 * The leader can already have left when the last member gets there. */
int ow_ua_waypoint_arrivals(const ow_ua_squad *sq, const int32_t nav[3],
                            int32_t radius, uint32_t *mask)
{
    uint32_t live = 0;
    int m;
    for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; ++m) {
        uint32_t bit = 1u << m;
        if (!sq->m[m].alive) continue;
        live |= bit;
        if (!(*mask & bit) && ow_proj_dist_approx(nav, sq->m[m].hy.pos) <= radius)
            *mask |= bit;
    }
    return live && (*mask & live) == live;
}

void ow_ua_dematerialize(ow_unit_actors *ua, uint32_t s)
{
    ow_ua_squad *sq;
    int32_t m;
    int k;
    if (ua == NULL || s >= ua->squad_count)
        return;
    sq = &ua->squads[s];
    for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; m++) {
        ow_ua_member *mb = &sq->m[m];
        mb->visual = -1;
        mb->hy.has_model = 0;
        for (k = 0; k < OW_UA_VISUALS; k++) {
            if ((int32_t)(int8_t)ua->vis_owner[k] == sq->first_actor + m)
                ua->vis_owner[k] = 0xFFu;
        }
    }
    sq->materialized = 0;
}

int ow_ua_runs_rules(int32_t type, uint8_t cmd, uint8_t target)
{
    switch (type) {
    case 1020:
    case 1030:
    case 1070:
    case 1080:
    case 1090:
    case 1110:
    case 1210:
        /* Every rule these classes register is ported. On an order they
         * have no rule for, such as a laborer's Freeze, none starts and the
         * members go on with what the last order left them. */
        return 1;
    case 100:
        return cmd == 5u && (target == 2u || target == 5u);
    case 5012:
        return cmd == 5u && target == 5u;
    case 1060:
        return (cmd == 3u && target == 0u) || ((cmd == 0u || cmd == 2u) && target == 3u);
    case 1230:
        return cmd == 0u || (cmd == 2u && target == 3u);
    case 1190:
        return cmd == 0u;
    case 1150:
    case 1160:
        /* The berzerkers use the laborer's runs that turn off their own rules. */
        return cmd == 0u || cmd == 1u || cmd == 10u;
    default:
        return 0;
    }
}

static int actor_pos(void *user, int32_t index, int32_t out[3], int selected)
{
    const ow_unit_actors *ua = (const ow_unit_actors *)user;
    uint32_t s;
    if (!ua || index < 0 || !out) return 0;
    for (s = 0; s < ua->squad_count; s++) {
        const ow_ua_squad *sq = &ua->squads[s];
        if (sq->first_actor < 0) continue;
        int32_t m = index - sq->first_actor;
        if (m < 0 || m >= sq->members || m >= OW_UA_MAX_MEMBERS)
            continue;
        /* 0x47DA6C reads the live actor via 0x436740 and 0x48257C.
         * A detached member keeps its last position while the squad moves. */
        if (!selected && !sq->m[m].alive)
            return 0;
        out[0] = sq->m[m].hy.pos[0];
        out[1] = sq->m[m].hy.pos[1];
        out[2] = sq->m[m].hy.pos[2];
        return 1;
    }
    return 0;
}

int ow_ua_actor_pos(void *user, int32_t index, int32_t out[3])
{
    return actor_pos(user, index, out, 0);
}

/* A marine retains its selected actor pointer until the next scan. Death
 * excludes it from fresh scans, but its +0x24 still drives aim and fire. */
int ow_ua_marine_target(void *user, int32_t index, int32_t out[3])
{
    return actor_pos(user, index, out, 1);
}

int ow_ua_member_hits(int32_t type)
{
    switch (type) {
    case 1020:
    case 1030:
    case 1060:
    case 1070:
    case 1080:
    case 1090:
    case 1110:
    case 1210:
        return 1;
    default:
        return 0;
    }
}

int ow_ua_rifle_contact(const ow_ua_squad *sq, int32_t radius, int32_t extra, const ow_dpc_scene *model,
                        const int32_t start[3], const int32_t end[3], int32_t hit_pos[3])
{
    int32_t m;
    if (!sq || !sq->materialized || !start || !end || radius <= 0) return -1;
    for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; ++m) {
        const ow_ua_member *mb = &sq->m[m];
        if (!mb->alive || mb->visual < 0) continue;
        if (ow_proj_model_contact(mb->hy.model.pos, mb->hy.model.mat, radius, extra,
                                  model, start, end)) {
            /* 0x48257C centers the blast with the hit actor's live +0x24
             * position, even if the visual still represents its prior pose. */
            if (hit_pos) memcpy(hit_pos, mb->hy.pos, sizeof mb->hy.pos);
            return m;
        }
    }
    return -1;
}

/* 0x433B54. The shared pool suppresses the three velocity rolls for
 * each impact it cannot allocate. */
void ow_ua_spawn_impacts(ow_unit_actors *ua, const int32_t pos[3], int count,
                         int type, uint32_t *seed)
{
    int i, k;
    if (!ua || !pos || !seed || count <= 0) return;
    for (i = 0; i < OW_UA_IMPACTS && count; ++i) {
        ow_ua_impact *p = &ua->impacts[i];
        if (p->life > 0) continue;
        p->type = type;
        p->life = 60;
        for (k = 0; k < 3; ++k) {
            p->pos[k] = pos[k];
            p->vel[k] = (ow_unit_rand(seed) & 63) + (k == 2 ? 32 : -32);
        }
        --count;
    }
}

/* 0x45498A. Actor and player hits choose different types and counts. */
static void actor_impacts(ow_unit_actors *ua, const int32_t pos[3], uint32_t *seed)
{
    int count, type;
    if (!(ow_unit_rand(seed) & 1)) return;
    type = (ow_unit_rand(seed) & 1) ? 1 : 4;
    count = (ow_unit_rand(seed) & 1) + 1;
    ow_ua_spawn_impacts(ua, pos, count, type, seed);
}

/* 0x433BE8. Motion is per update, gravity and life use clamped time. */
void ow_ua_impact_step(ow_unit_actors *ua, int32_t dt)
{
    int i, k;
    /* 0x4E5033 advances each fragment once per update. */
    for (i = 0; i < OW_HY_SHATTERS; ++i) {
        ow_hy_shatter *fx = &ua->shatters[i];
        int j;
        if (fx->life <= 0) continue;
        for (j = 0; j < 8; ++j) {
            for (k = 0; k < 3; ++k)
                fx->offset[j][k] += fx->velocity[j][k];
            fx->velocity[j][2] -= 2;
        }
        --fx->life;
    }
    if (dt < 2) dt = 2;
    for (i = 0; i < OW_UA_IMPACTS; ++i) {
        ow_ua_impact *p = &ua->impacts[i];
        if (p->life <= 0) continue;
        for (k = 0; k < 3; ++k)
            p->pos[k] = (int32_t)((uint32_t)p->pos[k] + (uint32_t)p->vel[k]);
        p->vel[2] = (int32_t)((uint32_t)p->vel[2] - 2u * (uint32_t)dt);
        if (p->pos[2] <= 0 && p->vel[2] < 0)
            p->vel[2] = -(p->vel[2] / 2);
        p->life -= dt;
    }
}

int32_t ow_ua_flyer_damage(ow_unit_actors *ua, ow_ua_member *mb, int32_t damage,
                           uint32_t *seed)
{
    if (!ua || !mb || !mb->alive || !seed || damage < 0 || mb->lab.hp <= 0) return 0;
    if (damage > mb->lab.hp) damage = mb->lab.hp;
    mb->lab.hp -= damage;
    if (!mb->lab.hp) {
        /* The flying assassin breaks up before the ordinary hit effect. */
        mb->alive = 0;
        ow_hy_shatter_actor(&mb->lab, &mb->hy, ua->shatters, seed);
        /* 0x454020: move the explosion origin after shattering the
         * attached model. The last living squad centroid stays put. */
        if (mb->hy.has_model && mb->hy.model.dirty)
            mb->hy.pos[2] = (int32_t)((uint32_t)mb->hy.pos[2] + 160u);
        mb->hy.model.dirty = 0;
    }
    actor_impacts(ua, mb->hy.pos, seed);
    return damage;
}

/* 0x4241A0 and 0x4451A0 share 0x448128. The lift uses raw damage,
 * even when the actor ignores the HP change. */
int32_t ow_ua_defender_damage(ow_unit_actors *ua, ow_ua_member *mb, int32_t damage,
                              int32_t raw, int invulnerable, uint32_t *seed)
{
    int32_t dealt = 0;
    uint32_t lift;
    if (!ua || !mb || !mb->alive || !seed || damage <= 0) return 0;
    if (!invulnerable && mb->lab.hp > 0) {
        dealt = damage < mb->lab.hp ? damage : mb->lab.hp;
        mb->lab.hp -= dealt;
        if (!mb->lab.hp) mb->alive = 0;
        actor_impacts(ua, mb->hy.pos, seed);
    }
    lift = (raw > 5 ? 160u : 64u) + 32u * (ow_unit_rand(seed) & 3u);
    mb->hy.pos[2] = (int32_t)((uint32_t)mb->hy.pos[2] + lift);
    return dealt;
}

/* Marine escort (order 9). The squad's rally point follows the player,
 * but the actor has its own position, angles and local velocity. */
static int32_t marine_wrap(int32_t d)
{
    d %= 4096;
    if (d < -2048) d += 4096;
    if (d > 2048) d -= 4096;
    return d;
}

static int32_t marine_limit(int32_t x, int32_t max)
{
    return x < -max ? -max : (x > max ? max : x);
}

/* 0x49DF20 uses the horizontal distance for pitch. */
static void marine_look(const int32_t pos[3], const int32_t goal[3], int16_t ang[3])
{
    int32_t flat[3] = { goal[0], goal[1], pos[2] };
    ang[0] = (int16_t)-ow_col_atan2_fixed(goal[2] - pos[2], ow_proj_dist_approx(flat, pos));
    ang[1] = 0;
    ang[2] = (int16_t)(ow_col_atan2_fixed(goal[0] - pos[0], goal[1] - pos[1]) & 4095);
}

/* 0x4A08B0 checks the floor 320 units along the path and, on a
 * miss, under the destination. 0x49E040 uses an integer square root.
 * 0x4CDF84 truncates the final coordinates toward zero. */
static int marine_supported(const ow_ua_member *mb, const int32_t dst[3],
                            ow_hy_ground_fn ground, void *user)
{
    const int32_t *p = mb->hy.pos;
    int32_t probe[3];
    ow_hy_ground g;
    float dir[3];
    double length2 = 0;
    uint32_t length;
    int k;
    if (mb->marine.mode != OW_UA_WALK) return 1;
    for (k = 0; k < 3; k++) {
        dir[k] = (float)((double)dst[k] - p[k]);
        length2 += (double)dir[k] * dir[k];
    }
    length = length2 < 2147483648.0 ? ow_hy_isqrt((uint32_t)length2) : 0;
    for (k = 0; k < 3; k++) {
        float unit = length ? (float)((double)dir[k] / length) : 0.0f;
        probe[k] = (int32_t)((double)p[k] + (float)(320.0f * unit));
    }
    ground(user, probe, 5, 30, &g);
    if (g.z == -320000) ground(user, dst, 0, 100, &g);
    return g.z != -320000;
}

/* 0x4A05E8, 0x4A04B8. Try the direct route, retain a reachable
 * detour until within 160 units, then sweep one candidate per tick. */
static void marine_route(ow_ua_member *mb, const int32_t dst[3],
                         const ow_hy_world *w, ow_hy_ground_fn ground, void *user)
{
    ow_ua_marine *m = &mb->marine;
    int32_t *p = mb->hy.pos;
    int32_t from[3] = {p[0], p[1], p[2] + 96};
    int32_t mat[9], forward[3] = {0, 0, 0}, alt[3];
    int16_t ang[3];
    int k;
    if (m->divisor <= 0) {
        /* A fresh pool member can be attached before a route has run. */
        m->sweep = m->offset = 113;
        m->divisor = 1;
    }
    if ((!w->ray_hit || !w->ray_hit(w->ray_user, from, dst)) &&
        marine_supported(mb, dst, ground, user)) {
        m->sweep = m->offset = 113;
        m->divisor = 1;
        m->detour = 0;
        memcpy(m->goal, dst, sizeof m->goal);
        return;
    }
    if (m->detour && marine_supported(mb, m->goal, ground, user) &&
        ow_proj_dist_approx(m->goal, p) >= 160) return;
    marine_look(p, dst, ang);
    ang[0] = (int16_t)(ang[0] - m->sweep + (m->offset < 0 ? -m->offset : m->offset));
    ang[2] = (int16_t)(ang[2] + m->offset);
    ow_col_angles_to_matrix(ang, mat);
    forward[1] = ow_proj_dist_approx(p, dst) / m->divisor;
    if (forward[1] == 0)
        for (k = 0; k < 3; k++) p[k] = (int32_t)(((int64_t)p[k] + dst[k]) / 2);
    ow_col_mat3_mul_vec_t(mat, forward, alt);
    for (k = 0; k < 3; k++) alt[k] += p[k];
    if ((!w->ray_hit || !w->ray_hit(w->ray_user, from, alt)) &&
        marine_supported(mb, alt, ground, user)) {
        memcpy(m->goal, alt, sizeof alt);
        m->sweep = m->offset = 113;
        m->divisor = m->detour = 1;
        return;
    }
    m->velocity[0] = m->velocity[1] = 0;
    m->offset -= 113;
    if (m->offset < -m->sweep) {
        m->sweep += 113;
        if (m->sweep >= 1024) {
            m->sweep = 113;
            if (m->divisor <= INT32_MAX / 2) m->divisor *= 2;
        }
        m->offset = m->sweep;
    }
    m->detour = 0;
}

/* 0x4A0CE4. On foot the movement basis precedes the turn. In a
 * glider, yaw follows the previous bank, then the new attitude is
 * used for both projections. Keep the two sequential comparisons. */
static void marine_move(ow_ua_member *mb, int32_t dt, int drop, int sight_ray, const int32_t *aim,
                        int16_t visual_ang[3])
{
    ow_ua_marine *m = &mb->marine;
    int16_t *ang = mb->hy.ang;
    int32_t *p = mb->hy.pos;
    int32_t mat[9], delta[3], local[3], step[3];
    static const int32_t zero[3] = {0, 0, 0};
    int16_t *look = m->facing;
    int32_t turn, limit, dist, rate;
    int forward, k;

    /* Glide recomputes +0x194 from the route at 0x4A1230..46,
     * overwriting any target facing prepared by 0x4A09A4. */
    marine_look(p, aim && m->mode != OW_UA_GLIDE ? aim : m->goal, look);
    turn = marine_wrap((int32_t)look[2] - ang[2]);
    if (m->mode == OW_UA_GLIDE) {
        int32_t bank = ang[1], pitch = ang[0];
        int32_t pitch_error = marine_wrap((int32_t)look[0] - pitch);
        ang[2] = (int16_t)marine_wrap(ang[2] + (-bank / 40) * dt);
        if (-bank > turn) bank += 20 * dt;
        if (-bank < turn) bank -= 20 * dt;
        ang[1] = (int16_t)marine_limit(bank, 683);
        if (pitch > pitch_error) pitch -= 20 * dt;
        if (pitch < pitch_error) pitch += 20 * dt;
        ang[0] = (int16_t)pitch;
        memcpy(visual_ang, ang, 3 * sizeof *ang);
        ow_col_angles_to_matrix(ang, mat);
    } else {
        memcpy(visual_ang, ang, 3 * sizeof *ang);
        ow_col_angles_to_matrix(ang, mat);
        if (!aim && ow_proj_dist_approx(p, m->goal) <= 320) {
            memcpy(look, ang, sizeof m->facing);
            turn = 0;
        }
        ang[2] = (int16_t)marine_wrap(ang[2] + marine_limit(turn, 24 * dt));
    }
    for (k = 0; k < 3; k++) delta[k] = m->goal[k] - p[k];
    ow_col_mat3_mul_vec(mat, delta, local);
    forward = local[1] > 0 && local[1] > local[0] && local[1] > -local[0];
    rate = forward ? 19 : 9;
    if (m->mode == OW_UA_JET) rate *= 3;
    if (m->mode == OW_UA_GLIDE)
        rate = drop ? (forward ? 48 : 9) : (forward ? 32 : 16);
    limit = dt * rate;
    dist = ow_proj_dist_approx(local, zero);
    if (limit <= 0)
        memset(local, 0, sizeof local);
    else if (dist > limit) {
        int32_t divisor = dist / limit;
        for (k = 0; k < 3; k++) local[k] /= divisor;
    } else if (m->mode == OW_UA_JET && forward) {
        /* 0x4A1087: EDI still contains actor_tick's dt (0x453C26). */
        for (k = 0; k < 3; k++) local[k] /= dt;
    } else if (m->mode == OW_UA_JET && !forward && sight_ray) {
        /* The short lateral jet step reuses [esp+0x100] at 0x4A1124.
         * With a unit target this is the sight ray's return address
         * (0x49EAB4), 52 bytes below actor_tick's call frame. Dividing
         * a short offset by it gives zero even if the ray was blocked. */
        memset(local, 0, sizeof local);
    } else if ((m->mode == OW_UA_GLIDE && forward) ||
               (m->mode == OW_UA_WALK && !forward)) {
        /* The short-step paths at 0x4A148A and 0x4A0FB8 reuse stack
         * words from preceding calls. The observed large divisors
         * zero the short vector. Model that without reading stale data. */
        memset(local, 0, sizeof local);
    }
    for (k = 0; k < 3; k++) {
        if ((k == 0 && m->mode == OW_UA_GLIDE) || (k == 2 && m->mode == OW_UA_WALK))
            continue;
        m->velocity[k] = (3 * m->velocity[k] + local[k]) / 4;
    }
    ow_col_mat3_mul_vec_t(mat, m->velocity, step);
    for (k = 0; k < 3; k++) p[k] += step[k];
}

/* 0x4A170C queries the actor then the destination. Both results
 * point to the same ground record at 0x657264, so the destination
 * supplies the height for the mode decision. 0x4A1620 then samples
 * the actor again to apply gravity and the 96-unit floor clearance. */
static void marine_ground(ow_ua_member *mb, int32_t dt, int drop,
                          ow_hy_ground_fn ground, void *user)
{
    ow_ua_marine *m = &mb->marine;
    int32_t *p = mb->hy.pos;
    int32_t down = m->mode == OW_UA_WALK ? 20 : 30;
    int32_t dz, accel;
    ow_hy_ground g;
    ground(user, p, 5, down, &g);
    ground(user, m->goal, 5, down, &g);
    dz = p[2] - 96 - g.z;
    if (m->mode == OW_UA_WALK) {
        if (g.z == -320000 || m->goal[2] - g.z > 640 || dz > 480 || dz < -96) {
            m->mode = drop && g.z == -320000 ? OW_UA_GLIDE : OW_UA_JET;
            m->thrust = 1;
        }
    } else if (g.z != -320000 && dz >= 0 && dz <= 480) {
        if (m->mode == OW_UA_GLIDE) mb->hy.ang[0] = mb->hy.ang[1] = 0;
        m->mode = OW_UA_WALK;
        m->thrust = 0;
    } else if (m->mode == OW_UA_JET && drop && g.z == -320000) {
        m->mode = OW_UA_GLIDE;
        m->thrust = 0;
    }
    ground(user, p, 5, 20, &g);
    if (m->thrust) {
        m->velocity[2] += (dt + 1) / (m->mode == OW_UA_GLIDE ? 2 : 4);
        if (m->mode == OW_UA_GLIDE && m->velocity[2] < 0)
            m->velocity[2] = (m->velocity[2] * 7) >> 3;
    } else {
        accel = dt / (m->mode == OW_UA_GLIDE ? 3 : 2);
        m->velocity[2] -= accel > 1 ? accel : 1;
    }
    if (p[2] < g.z + 96) {
        m->velocity[2] = 0;
        p[2] = g.z + 96;
    }
    m->thrust = m->mode == OW_UA_JET || m->velocity[2] < -16;
}

/* 0x453D5B measures displacement of the visual, including the first
 * update after reusing a slot. Divide before applying the factor of 25.
 * 0x453AF5 adds the shot bonus before the movement term. */
static void member_signature(ow_unit_actors *ua, ow_ua_member *mb, int32_t dt)
{
    int32_t *prev = ua->vis_pos[mb->visual];
    int64_t distance = 0;
    int32_t current, k;
    for (k = 0; k < 3; k++) {
        int64_t d = (int64_t)mb->hy.pos[k] - prev[k];
        distance += d < 0 ? -d : d;
        prev[k] = mb->hy.pos[k];
    }
    if (dt > 0) distance /= dt;
    current = 200 + (distance >= 16 ? 400 : 25 * (int32_t)distance);
    if (mb->lab.shot_signal || mb->marine.fire_request) current += 300;
    if (dt > 0) mb->signature -= dt;
    if (mb->signature < current) mb->signature = current;
}

/* 0x49EB14, 0x49F194. All slots cool without a target. A heavy weapon
 * may win the preference roll during a burst but must wait to fire. */
static void marine_rifles(ow_ua_member *mb, const int16_t visual[3],
                          const int32_t target[3], const ow_hy_world *w, uint32_t *seed)
{
    ow_ua_marine *m = &mb->marine;
    const ow_weapon_spec *slots[3];
    const ow_weapon_spec *gun;
    int i, slot;
    int32_t dt = w->dt_ticks;
    int32_t distance, yaw, wait, matrix[9], offset[3], speed[3];
    int16_t spread[3];
    m->fire_request = 0;
    for (i = 0; i < 3; ++i) {
        const ow_weapon_spec *wp = slots[i] = ow_weapon_get(m->weapon[i]);
        if (!wp) continue;
        if (!m->rifles_loaded) m->ammo[i] = wp->max_ammo;
        ow_proj_weapon_cooldown_tick(&m->cooldown[i], &m->ammo[i], wp->max_ammo,
                                     wp->regen_ticks, &m->recharge[i], dt);
    }
    m->rifles_loaded = 1;
    if (m->burst_wait > 0) m->burst_wait -= dt;
    if (!target || !seed) return;
    if (!(ow_unit_rand(seed) & 3u) && m->rifle != 1) return;
    if (w->unarmed) return;
    distance = ow_proj_dist_approx(mb->hy.pos, target);
    for (i = 0; i < 3; ++i) {
        if (slots[i] && m->ammo[i] > 0 && m->cooldown[i] <= 0 &&
            distance < slots[i]->range * 7 / 8 && (ow_unit_rand(seed) & 1u)) {
            m->rifle = i;
            break;
        }
    }
    slot = m->rifle;
    if (slot < 0 || slot >= 3 || !slots[slot]) return;
    if (m->burst_wait > 0 && (slot > 1 || (ow_unit_rand(seed) & 1u))) return;
    gun = slots[slot];
    int long_range = gun->id == OW_WEAP_PULSE_RIFLE || gun->id == OW_WEAP_ANTI_JUMP ||
                     gun->id == OW_WEAP_SWARM_MISSILE || gun->id == OW_WEAP_GUIDED_MISSILE;
    if (m->ammo[slot] <= 0 || m->cooldown[slot] > 0 ||
        distance > gun->range * (long_range ? 4 : 3) / 5) return;
    yaw = m->facing[2] - mb->hy.ang[2];
    if (yaw < 0) yaw = -yaw;
    if ((yaw > 256 && yaw < 3840) || yaw > 4352) return;

    /* 0x475628 rotates the muzzle offset with the movement matrix.
     * 0x4AC080 projects forward speed using the spread angles instead. */
    offset[0] = slot == 2 ? -32 : slot ? 10 : 16;
    offset[1] = slot == 2 ? 16 : 128;
    offset[2] = slot == 2 ? 80 : slot ? 12 : 16;
    ow_col_angles_to_matrix(visual, matrix);
    ow_col_mat3_mul_vec_t(matrix, offset, m->muzzle);
    for (i = 0; i < 3; ++i)
        m->muzzle[i] = (int32_t)((uint32_t)m->muzzle[i] + (uint32_t)mb->hy.pos[i]);
    int pitch = m->facing[0];
    if (pitch >= 500 && (gun->id == OW_WEAP_FRAG_GRENADE || gun->id == OW_WEAP_FLARE ||
        gun->id == OW_WEAP_NAPALM_GRENADE || gun->id == OW_WEAP_ECM_GRENADE ||
        gun->id == OW_WEAP_CLUSTER_GRENADE)) {
        pitch -= gun->id == OW_WEAP_CLUSTER_GRENADE ? 172 : 128;
        if (pitch < 500) pitch = 500;
    }
    spread[0] = (int16_t)(pitch + (int32_t)(ow_unit_rand(seed) & 63u) - 32);
    spread[1] = 0;
    spread[2] = (int16_t)(m->facing[2] + (int32_t)(ow_unit_rand(seed) & 127u) - 64);
    speed[0] = speed[2] = 0;
    speed[1] = gun->speed;
    memcpy(m->shot_angles, spread, sizeof spread);
    /* 0x4AC043 and 0x4AC063 scatter each flechette independently
     * around the common firing angles, before rolling the next wait. */
    m->shot_count = gun->id == OW_WEAP_FLECHETTE ? 4 : 1;
    for (i = 0; i < m->shot_count; ++i) {
        if (gun->id == OW_WEAP_FLECHETTE) {
            spread[0] = (int16_t)(m->shot_angles[0] + (int32_t)(ow_unit_rand(seed) & 31u) - 21);
            spread[2] = (int16_t)(m->shot_angles[2] + (int32_t)(ow_unit_rand(seed) & 63u) - 32);
        }
        ow_col_angles_to_matrix(spread, matrix);
        ow_col_mat3_mul_vec_t(matrix, speed, m->shot_vel[i]);
    }
    m->fire_request = 1;
    m->recharge[slot] = 0;
    m->cooldown[slot] = gun->cooldown_ticks;
    m->ammo[slot]--;
    wait = gun->ttl_ticks;
    m->burst_wait = wait + (int32_t)(ow_unit_rand(seed) % (uint32_t)(wait / 2 + 1));
}

/* Marine stationary motion selection (0x49E8A4). The motion clock
 * starts at minus the delay, the idle counter at one. At normal speed
 * the period is twice the frame count minus one. The type 100 slots
 * below use the male stand/wait lengths from motion.ff and 0x5277D0.
 * +0x4A4 also selects the pose seen by the next collision pass. */
static void marine_motion(ow_ua_marine *m, const int32_t local[3], int turn,
                          int32_t dt, uint32_t *seed)
{
    static const int frames[] = {221, 233, 114, 89, 136, 136, 133, 131, 93, 233};
    static const uint8_t choices[] = {0, 0, 0, 0, 0, 27, 28, 25, 21, 22, 22, 23, 26, 24, 21, 21};
    uint8_t clip = m->idle_clip;
    int slot = (clip >= 21 && clip <= 29) ? clip - 20 : 0;
    int delay = (clip == 0 || clip == 24) ? 15 : 30;
    int length = m->clip_frames ? (int)m->clip_frames : frames[slot];
    int limit;
    if (turn || local[0] || local[1]) {
        /* 0x49E7F4. Longitudinal motion precedes turn and strafe. */
        int32_t ticks = dt > 0 ? dt : 1;
        m->idle_time = 0;
        if (local[1] > 0) clip = local[1] > 8 * ticks ? 8 : 4;
        else if (local[1] < 0) clip = local[1] < -4 * ticks ? 9 : 5;
        /* 0x49E760 jumps directly to the positive turn for every
         * nonzero delta below 2048, including negative deltas. */
        else if (turn) clip = turn < 2048 ? 2 : 1;
        else clip = local[0] > 0 ? 7 : 6;
        m->idle_clip = m->mode == OW_UA_GLIDE ? 13 : clip;
        return;
    }
    if (!seed) return;
    limit = 600 + (int)(ow_unit_rand(seed) & 511u);
    if (m->idle_time <= 0 || m->idle_time > limit ||
        m->idle_time >= length * 2 + delay) {
        clip = 0;
        if (m->idle_clip == 0) {
            clip = choices[ow_unit_rand(seed) & 15u];
            if (clip == 28 && !(ow_unit_rand(seed) & 1u)) clip = 29;
        }
    }
    /* Running to rest first plays the stop clip (0x49E906).
     * The glide override follows the idle draw and timer at 0x49E99E. */
    if (m->idle_clip == 8) clip = 10;
    if (clip != m->idle_clip)
        m->idle_time = 1;
    else
        m->idle_time = (int32_t)((uint32_t)m->idle_time + (uint32_t)dt);
    m->idle_clip = m->mode == OW_UA_GLIDE ? 13 : clip;
}

/* 0x4A09A4 precedes actor_tick. Facing uses the live position of the
 * previously visible actor. The vtable calls in 0x453D3D..51 run sight
 * (+18), movement (+20), then weapon (+24). Thus a fresh sight line
 * can roll a weapon immediately but cannot turn this frame's movement. */
static void marine_actor_step(ow_unit_actors *ua, const ow_ua_squad *sq,
                              ow_ua_member *mb, const ow_hy_world *w,
                              ow_hy_ground_fn ground, void *user, uint32_t *seed)
{
    int32_t aim[3], target[3], eye[3], prev[3], delta[3], local[3], mat[9];
    int16_t yaw = mb->hy.ang[2];
    int aiming = mb->marine.aim_actor >= 0 && w->actor_pos &&
                 w->actor_pos(w->actor_user, mb->marine.aim_actor, aim);
    mb->marine.aim_actor = -1;
    memcpy(prev, mb->hy.pos, sizeof prev);
    memcpy(eye, prev, sizeof eye);
    eye[2] = (int32_t)((uint32_t)eye[2] + 96u);
    if (sq->target_kind == 1u && w->actor_pos &&
        w->actor_pos(w->actor_user, sq->target_index, target) &&
        (!w->ray_hit || !w->ray_hit(w->ray_user, eye, target)))
        mb->marine.aim_actor = sq->target_index;
    marine_move(mb, w->dt_ticks, sq->drop, sq->target_kind == 1u, aiming ? aim : NULL,
                ua->vis_ang[mb->visual]);
    marine_ground(mb, w->dt_ticks, sq->drop, ground, user);
    marine_rifles(mb, ua->vis_ang[mb->visual], mb->marine.aim_actor >= 0 ? target : NULL,
                  w, seed);
    /* 0x49E708 runs after the weapon slot, on Escort as well as Hold.
     * Only horizontal motion in the visual's basis or turning suppresses
     * the idle roll at 0x49E8D0. */
    for (int i = 0; i < 3; ++i)
        delta[i] = (int32_t)((uint32_t)mb->hy.pos[i] - (uint32_t)prev[i]);
    ow_col_angles_to_matrix(ua->vis_ang[mb->visual], mat);
    ow_col_mat3_mul_vec(mat, delta, local);
    marine_motion(&mb->marine, local, (int)mb->hy.ang[2] - yaw, w->dt_ticks, seed);
    member_signature(ua, mb, w->dt_ticks);
}

int ow_ua_escort(ow_unit_actors *ua, uint32_t s, const ow_hy_world *w,
                 const int16_t player_ang[3], ow_hy_ground_fn ground,
                 void *user, uint32_t *seed, int32_t pos[3], int16_t ang[3])
{
    ow_ua_squad *sq;
    int32_t mat[9], i, count = 0;
    int64_t sum[3] = {0, 0, 0};
    int k;
    if (ua == NULL || s >= ua->squad_count || !w || !w->player_pos || !player_ang ||
        !ground || !pos || !ang || w->dt_ticks < 0 || w->dt_ticks > INT16_MAX)
        return 0;
    sq = &ua->squads[s];
    if (!sq->materialized) return 0;
    ow_col_angles_to_matrix(player_ang, mat);
    for (i = 0; i < sq->members && i < OW_UA_MAX_MEMBERS; i++) {
        ow_ua_member *mb = &sq->m[i];
        int32_t dst[3];
        if (!mb->alive || mb->visual < 0 || mb->visual >= OW_UA_VISUALS) continue;
        /* 0x49F378 -> 0x413EDC. Reserve formation rank 0 for the player.
         * The rotated offset applies to X/Y only. */
        ow_ua_formation_world(sq->formation, i + 1, 640, mat, dst);
        dst[0] += w->player_pos[0];
        dst[1] += w->player_pos[1];
        dst[2] = w->player_pos[2];
        marine_route(mb, dst, w, ground, user);
        marine_actor_step(ua, sq, mb, w, ground, user, seed);
        for (k = 0; k < 3; k++) {
            if (count == 0) ang[k] = mb->hy.ang[k];
            sum[k] += mb->hy.pos[k];
        }
        count++;
    }
    if (!count) return 0;
    for (k = 0; k < 3; k++) pos[k] = (int32_t)(sum[k] / count);
    return 1;
}

int ow_ua_tick(ow_unit_actors *ua, uint32_t s, ow_hy_ground_fn ground,
               void *ground_user, int32_t scale, ow_hy_world *w,
               uint32_t *seed, int32_t pos[3], int16_t ang[3])
{
    ow_ua_squad *sq;
    ow_hy_world sw;
    int32_t m;
    int k;
    memset(&sw, 0, sizeof sw);
    if (ua == NULL || s >= ua->squad_count)
        return 0;
    sq = &ua->squads[s];
    if (w != NULL) {
        w->floor_loss = 0;
        sw = *w;
        sw.target_kind = &sq->target_kind;
        sw.target_index = &sq->target_index;
    }
    /* an event a member posts may change the squad's order: the members
     * after it read the new one (sw.order, which the callback rewrites) */
    if (sq->type == 100 && w && ground && sw.order.command == 5u &&
        (sw.order.target == 5u ||
         (sw.order.target == 2u && sw.nav_pos && sw.order.nav[0] < sw.nav_count))) {
        /* 0x49FD34 reads the assigned nav point on each update and clears
         * +0x1BC. Hold Here captures a fresh destination on entry. */
        for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; m++) {
            ow_ua_member *mb = &sq->m[m];
            if (mb->visual < 0 || mb->visual >= OW_UA_VISUALS || !mb->alive)
                continue;
            if (sw.order.target == 2u) {
                mb->marine.holding = 0;
                memcpy(mb->marine.hold_pos, sw.nav_pos[sw.order.nav[0]], sizeof mb->marine.hold_pos);
            } else if (!mb->marine.holding) {
                memcpy(mb->marine.hold_pos, mb->hy.pos, sizeof mb->marine.hold_pos);
                mb->marine.holding = 1;
                mb->marine.idle_clip = 0xFFu;
                mb->marine.idle_time = 0;
            }
            marine_route(mb, mb->marine.hold_pos, &sw, ground, ground_user);
            marine_actor_step(ua, sq, mb, &sw, ground, ground_user, seed);
        }
    } else if (sq->hydran || sq->type == 1060 || sq->type == 5012) {
        for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; m++) {
            ow_ua_member *mb = &sq->m[m];
            if (mb->visual < 0 || mb->visual >= OW_UA_VISUALS || !mb->alive)
                continue;
            /* An earlier member can switch the order to movement only. */
            mb->lab.shot_signal = mb->lab.fire_request = 0;
            /* the move reads and writes the visual's angles, which two
             * members can share (see vis_owner) */
            for (k = 0; k < 3; k++)
                mb->hy.model.ang[k] = ua->vis_ang[mb->visual][k];
            if (sq->type == 5012) {
                if (w == NULL || seed == NULL)
                    continue;
                ow_hy_dropship_tick(&mb->lab, &mb->hy, &sw, seed, ground, ground_user, scale);
            } else if (mb->lab.flyer) {
                if (w == NULL || seed == NULL)
                    continue;
                sw.broadcast_threat = 0;
                ow_hy_flyer_tick(&mb->lab, &mb->hy, &sw, seed, ground, ground_user, scale);
                if (sw.broadcast_threat) {
                    int32_t j;
                    for (j = 0; j < sq->members && j < OW_UA_MAX_MEMBERS; j++)
                        if (sq->m[j].alive)
                            sq->m[j].lab.threatened = 1;
                }
            } else if (mb->laborer && w != NULL && seed != NULL &&
                ow_ua_runs_rules(sq->type, sw.order.command, sw.order.target)) {
                int32_t hp = mb->lab.hp;
                ow_hy_laborer_tick(&mb->lab, &mb->hy, &sw, seed, ground, ground_user, scale);
                if (hp > 0 && mb->lab.hp <= 0) {
                    ow_hy_assassin_release(&mb->lab, sw.captive); /* vtable +0x30, 0x41A624 */
                    mb->alive = 0;
                    mb->signature = 0;
                    w->floor_loss += hp;
                    continue;
                }
            } else
                ow_hy_move(&mb->hy, ground, ground_user, scale);
            for (k = 0; k < 3; k++)
                ua->vis_ang[mb->visual][k] = mb->hy.model.ang[k];
            member_signature(ua, mb, sw.dt_ticks);
        }
    }
    for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; m++) {
        const ow_ua_member *mb = &sq->m[m];
        if (!mb->alive)
            continue;
        for (k = 0; k < 3; k++) {
            sq->ang[k] = mb->hy.ang[k];
            if (pos != NULL) pos[k] = mb->hy.pos[k];
            if (ang != NULL) ang[k] = mb->hy.ang[k];
        }
        return 1;
    }
    return 0;
}

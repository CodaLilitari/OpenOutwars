/* ow_unit_actors.c - the squads' member actors (see the header). */
#include "ow_unit_actors.h"

#include "ow_body_core.h"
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
    case 1140: h = 30; s = 10; break; /* rail car */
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

/* +0x154 of those who fly: how high above the ground their move keeps them,
 * in units of 32. 0 for the others. */
static int32_t ua_flyer_height(int32_t type)
{
    switch (type) {
    case 1040: case 1060: return 10;
    case 1200: case 1300: return 40;
    case 5012: return 15;
    case 5028: return 20;
    default: return 0;
    }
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

/* The two weapons that unit_create gives one of a class. The first of four of
 * them goes by the ammunition that the mission sets (0x413799, 0x4137D9,
 * 0x41383D, 0x41387D). */
static void ua_arm(ow_hy_laborer *l, int32_t type, int32_t ammo)
{
    const ow_units_class_info cls = ow_units_core_stats_get((uint16_t)type);
    const int loads = type == 1040 || type == 1090 || type == 1150 || type == 1260;
    ow_hy_arm(l, loads ? ow_units_core_missile_weapon(ammo) : cls.primary_weapon, cls.secondary_weapon);
}

/* The setup of a ground Hydran: what his brain does in each state, his rules
 * and his weapons */
static void ua_ground_member(ow_ua_member *mb, int32_t type, int32_t side, int32_t ammo)
{
    const ow_units_class_info cls = ow_units_core_stats_get((uint16_t)type);
    switch (type) {
    case 1020:
        ow_hy_laborer_init(&mb->lab, &mb->vals, side, cls.max_hp);
        break;
    case 1030: case 1090: case 1110:
        ow_hy_defender_init(&mb->lab, &mb->vals, side, cls.max_hp, type);
        if (type == 1090)
            ua_arm(&mb->lab, type, ammo);
        break;
    case 1070: case 1080: case 1210:
        /* 0x41C8E0 and 0x4A4920 start with walking_assassin_setup
         * (0x419A70). The micro assassin steers narrower. */
        ow_hy_assassin_init(&mb->lab, &mb->vals, side, cls.max_hp);
        mb->lab.type = type;
        if (type == 1210)
            mb->lab.steer.margin = 0x60;
        ua_arm(&mb->lab, type, ammo);
        break;
    case 1150: case 1160: case 1190: case 1230: case 1250: case 1260:
        ow_hy_ground_init(&mb->lab, &mb->vals, side, cls.max_hp, type);
        ua_arm(&mb->lab, type, ammo);
        break;
    case 1000: case 1140: /* whose weapons, if any, are its own */
        ow_hy_boss_init(&mb->lab, &mb->vals, side, cls.max_hp, type);
        break;
    default:
        return;
    }
    ow_hy_ground_behaviors(&mb->hy.brain, type);
    mb->laborer = 1;
}

static void ua_flying_member(ow_ua_member *mb, int32_t type, int32_t side, int32_t ammo)
{
    const ow_units_class_info cls = ow_units_core_stats_get((uint16_t)type);
    ow_hy_flyer_init(&mb->lab, &mb->vals, side, cls.max_hp, type);
    ua_arm(&mb->lab, type, ammo);
    ow_hy_flyer_behaviors(&mb->hy.brain);
    mb->hy.body.f44 = 1000;
    mb->hy.body.f48 = 341;
    mb->hy.body.f4c = 60;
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
    ua->actors = (int32_t)L.actors;
    ua->convoy.wait = 30; /* 0x52BBDC, whose count the original never begins anew */
    /* Nor does it forget that a queen has cried, burst and sunk, so that the
     * next one of her class would not cry nor burst again and go under at once. */
    ua->queens[0].cry = L.global_74852c;
    ow_marine_common_init(&ua->marines, mis->squadmates);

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
        sq->escort = ls->player;
        sq->drop = ow_mis_has_wings(mis);
        sq->word_e0 = ls->word_e0;
        sq->formation = mu->formation;
        sq->members = sq->living = ls->members;
        sq->first_actor = ls->first_actor;
        sq->side = (int32_t)(int8_t)mu->side;
        sq->hydran = ow_ua_hydran_class(ls->type, &height, &speed);
        for (k = 0; k < 3; k++)
            pos[k] = mu->world_pos[k];
        ow_ua_mis_angles(mu->angles, ang);
        ow_col_angles_to_matrix(ang, mat);
        for (k = 0; k < 3; k++)
            sq->ang[k] = sq->faced[k] = ang[k];

        for (m = 0; m < ls->members && m < OW_UA_MAX_MEMBERS; m++) {
            ow_ua_member *mb = &sq->m[m];
            int32_t off[3];
            mb->exists = 1;
            mb->alive = 1;
            mb->visual = -1;
            mb->rank = m;
            mb->vals = ls->member[m];
            ow_ua_formation_world(sq->formation, m + (ls->player ? 1 : 0),
                                  ua_spawn_dist(ls->type), mat, off);
            for (k = 0; k < 3; k++) {
                mb->hy.pos[k] = pos[k] + off[k];
                mb->hy.ang[k] = ang[k];
            }
            if (ow_marine_type(ls->type)) {
                int32_t weapons[OW_MARINE_GUNS] = {-1, -1, -1, -1};
                int32_t type = ls->type;
                if (ls->player) {
                    type = ow_marine_mate_type(mis->suit, m < 3 ? mis->squadmates[m] : -1);
                    ow_combat_escort_loadout(mis->suit, mis->weapons, weapons);
                } else {
                    ow_marine_loadout(type, ls->weapon_picks[m], weapons);
                }
                ow_marine_init(&mb->marine, type, mb->hy.pos, sq->drop && sq->escort, weapons);
                mb->marine.number = m;
                if (!ls->player && (mu->flags & 8u) != 0u)
                    mb->marine.hp /= 3; /* wounded (0x414774) */
            }
            /* the actor as the factory leaves it */
            ow_hy_body_reset(&mb->hy.body);
            ow_hy_bind_body(&mb->hy);
            ow_hy_brain_reset(&mb->hy.brain);
            ow_hy_motion_reset(&mb->hy.motion);
            if (ua_flyer_height(ls->type) != 0) {
                height = ua_flyer_height(ls->type);
                ua_flying_member(mb, ls->type, sq->side, mu->ammunition_type);
            } else if (ow_hy_vehicle_type(ls->type)) {
                ow_hy_vehicle_init(&mb->lab, mb->hy.pos, sq->side,
                                   ow_units_core_stats_get((uint16_t)ls->type).max_hp, ls->type);
                ua_arm(&mb->lab, ls->type, 0);
            } else if (ow_hy_queen_type(ls->type)) {
                ow_hy_queen_init(&mb->lab, sq->side, ow_units_core_stats_get((uint16_t)ls->type).max_hp, ls->type);
            } else {
                ua_ground_member(mb, ls->type, sq->side, mu->ammunition_type);
            }
            mb->hy.height = (int8_t)height;
            mb->hy.speed = speed;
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
    ua->marines.left = OW_MARINE_LEFT_ADDRESS; /* by the matrix (0x412340) */
    memcpy(sq->faced, ang, sizeof sq->faced);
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
        mb->hy.placed = 0;
        mb->hy.model.dirty = 0; /* not to be seen (+0x0C) before he has moved: 0x4534A0 */
        ua->vis_owner[slot] = (uint8_t)(sq->first_actor + m);
        ua->vis_who[slot] = sq->first_actor + m + 1; /* 0x453487 */
        if (mb->alive) {
            int32_t off[3];
            ow_ua_formation_world(sq->formation, rank, OW_UA_SPACING, mat, off);
            for (k = 0; k < 3; k++) {
                mb->hy.pos[k] = pos[k] + off[k];
                mb->hy.ang[k] = ang[k];
            }
            mb->rank = mb->marine.number = rank; /* the slot +0x14 */
            rank++;
            if (sq->type == 1240) {
                /* The original never places the visual of an infighting hopper
                 * nor shows it (0x4537B1, 0x453772), so nobody sees who is
                 * shooting, and no shot can hit him. Here he is seen where he
                 * stands, without a move for the radar to notice. */
                ow_hy_show(&mb->hy);
                memcpy(ua->vis_ang[slot], mb->hy.ang, sizeof ua->vis_ang[slot]);
                memcpy(ua->vis_pos[slot], mb->hy.pos, sizeof ua->vis_pos[slot]);
            }
        } else {
            mb->marine.fallen = 0; /* 0x4124A9 */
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
        mb->hy.has_model = mb->hy.placed = 0;
        for (k = 0; k < OW_UA_VISUALS; k++) {
            if ((int32_t)(int8_t)ua->vis_owner[k] == sq->first_actor + m)
                ua->vis_owner[k] = 0xFFu;
        }
    }
    sq->materialized = 0;
}

void ow_ua_revive(ow_unit_actors *ua, uint32_t s, const int32_t pos[3], int32_t hp)
{
    ow_ua_squad *sq;
    int32_t m, mat[9];
    int k;
    if (ua == NULL || s >= ua->squad_count)
        return;
    sq = &ua->squads[s];
    if (sq->materialized)
        ow_ua_dematerialize(ua, s);
    ow_col_angles_to_matrix(sq->faced, mat);
    sq->living = sq->members;
    sq->over = 0;
    sq->target_kind = 0;
    for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; m++) {
        ow_ua_member *mb = &sq->m[m];
        int32_t off[3];
        mb->alive = 1;
        mb->marine.hp = mb->lab.hp = hp;
        ow_ua_formation_world(sq->formation, m, ua_spawn_dist(sq->type), mat, off);
        for (k = 0; k < 3; k++)
            mb->hy.pos[k] = pos[k] + off[k];
        (void)ow_fx_cloud_new(ua->effects, mb->hy.pos, 0x420, OW_CLOUD_ARRIVAL);
        ow_actor_noise_add(&ua->marines, 0x61, mb->hy.pos, 0);
    }
}

/* Every rule that these classes register is ported, the marines' tick has a case
 * for each order (0x49F644), and so has the vehicles' (0x4A52DC). The turrets
 * ask for none. On an order that a class has no rule for,
 * such as a laborer's Freeze, none starts, and the members go on with what the
 * last order left them. */
int ow_ua_runs_rules(int32_t type)
{
    return ow_ua_hydran_class(type, NULL, NULL) || ua_flyer_height(type) != 0 || ow_hy_vehicle_type(type) ||
           ow_hy_queen_type(type) || ow_marine_type(type);
}

const ow_ua_member *ow_ua_actor(const ow_unit_actors *ua, int32_t index, uint32_t *squad)
{
    uint32_t s;
    if (ua == NULL || index < 0)
        return NULL;
    for (s = 0; s < ua->squad_count; s++) {
        const ow_ua_squad *sq = &ua->squads[s];
        const int32_t m = index - sq->first_actor;
        if (sq->first_actor < 0 || m < 0 || m >= sq->members || m >= OW_UA_MAX_MEMBERS)
            continue;
        if (squad != NULL)
            *squad = s;
        return &sq->m[m];
    }
    return NULL;
}

/* 0x47DA6C takes the actor from the list (0x436740) and his place (0x48257C)
 * and angles (0x4824F4), whether he lives or not */
int ow_ua_actor_pos(void *user, int32_t index, int32_t out[3])
{
    const ow_ua_member *mb = ow_ua_actor((const ow_unit_actors *)user, index, NULL);
    if (mb == NULL || out == NULL)
        return 0;
    memcpy(out, mb->hy.pos, sizeof mb->hy.pos);
    return 1;
}

int ow_ua_actor_ang(void *user, int32_t index, int16_t out[3])
{
    const ow_ua_member *mb = ow_ua_actor((const ow_unit_actors *)user, index, NULL);
    if (mb == NULL || out == NULL)
        return 0;
    memcpy(out, mb->hy.ang, sizeof mb->hy.ang);
    return 1;
}

int ow_ua_grip(void *user, int32_t index, int hold)
{
    ow_unit_actors *ua = (ow_unit_actors *)user;
    uint32_t s = 0;
    const ow_ua_member *found;
    ow_ua_member *mb;
    if (index == ua->actors) {
        if (hold >= 0) ua->player_placed = hold != 0;
        return ua->player_placed;
    }
    found = ow_ua_actor(ua, index, &s);
    if (found == NULL)
        return 0;
    mb = &ua->squads[s].m[found - ua->squads[s].m];
    if (hold >= 0)
        mb->hy.placed = hold != 0;
    return mb->hy.placed;
}

void ow_ua_carry(void *user, int32_t index, const int32_t pos[3], const int16_t ang[3])
{
    ow_unit_actors *ua = (ow_unit_actors *)user;
    uint32_t s = 0;
    const ow_ua_member *found = ow_ua_actor(ua, index, &s);
    if (index == ua->actors && ua->carry_player != NULL)
        ua->carry_player(ua->user, pos, ang);
    if (found != NULL) {
        ow_hy_actor *a = &ua->squads[s].m[found - ua->squads[s].m].hy;
        memcpy(a->pos, pos, sizeof a->pos);
        memcpy(a->ang, ang, sizeof a->ang);
    }
}

int ow_ua_member_hits(int32_t type)
{
    return ow_ua_runs_rules(type);
}

int ow_ua_member_contact(const ow_ua_member *mb, int32_t radius, int32_t extra, const ow_dpc_scene *model,
                         const ow_col_joint *joint, const int32_t start[3], const int32_t end[3])
{
    ow_model_pose pose;
    /* 0x477B06: the visual is shown (+0x0C) and solid (+0x10). Whoever dies
     * loses the second (0x45451D), even if he stays to be seen. */
    if (mb == NULL || mb->visual < 0 || !mb->alive)
        return 0;
    pose.type = mb->lab.type;
    pose.motion = mb->hy.motion.shown;
    pose.frame = mb->hy.motion.shown_frame;
    memcpy(pose.gun, mb->lab.queen.gun, sizeof pose.gun);
    pose.sunk = 0; /* nothing in what sinks stops a shot */
    return ow_proj_model_contact(mb->hy.model.pos, mb->hy.model.mat, radius, extra, model, joint,
                                 ow_hy_queen_type(pose.type) ? &pose : NULL, start, end);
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
        p->age  = 0;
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
        p->age++;
    }
}

void ow_ua_impacts_show(const ow_unit_actors *ua, ow_scene *scene)
{
    int i;
    for (i = 0; i < OW_UA_IMPACTS && ua->effects != NULL; ++i) {
        const ow_ua_impact *p = &ua->impacts[i];
        const int32_t count = ow_fx_pictures(ua->effects, OW_FX_CHIP, p->type);
        ow_mesh_sprite s;
        if (p->life <= 0) continue;
        memset(&s, 0, sizeof s);
        memcpy(s.at, p->pos, sizeof s.at);
        memcpy(s.to, p->pos, sizeof s.to);
        s.wide = s.high = 16;
        ow_fx_show(ua->effects, scene, OW_FX_CHIP, p->type, count > 0 ? p->age % count : 0, &s);
    }
}

void ow_ua_pieces_show(const ow_unit_actors *ua, ow_scene *scene)
{
    int i, k;
    for (i = 0; i < OW_HY_SHATTERS; ++i) {
        const ow_anim_pieces *p = &ua->pieces[i];
        for (k = 0; ua->shatters[i].life > 0 && k < p->count; ++k) {
            ow_mesh_broken b;
            memset(&b, 0, sizeof b);
            b.model = p->all[k].model;
            b.node  = p->all[k].node;
            b.shift = p->all[k].shift;
            memcpy(b.at, p->all[k].at, sizeof b.at);
            b.gone = ua->shatters[i].offset;
            ow_scene_broken(scene, &b);
        }
    }
}

static ow_ua_wings *ua_wings_of(ow_unit_actors *ua, int32_t type)
{
    return type == 1040 ? &ua->wings[0] : type == 1060 ? &ua->wings[1] : NULL;
}

/* The draw slots (vtable +0x1C) of the two with wings, 0x41CC04 and 0x432704.
 * They glide when they look down by 10 to 90 degrees. Each beat is heard. */
static void ua_show_wings(ow_unit_actors *ua, ow_ua_member *mb)
{
    ow_hy_laborer *l = &mb->lab;
    const ow_ua_wings *w = ua_wings_of(ua, l->type);
    const int32_t begins = l->type == 1040 ? 9 : 1;
    int16_t ang[3];
    int beats;
    if (w == NULL)
        return;
    memcpy(ang, mb->hy.ang, sizeof ang);
    ow_body_angles_wrap_i16(ang);
    beats = ang[0] < 0x71 || ang[0] > 0x400;
    if (beats && ((w->beat == begins && l->beat_frame != begins) ||
                  (l->type == 1060 && l->wing_motion == 2 && w->beat >= 1 && w->beat <= 5)))
        l->beats = 1;
    if (beats || l->type == 1060)
        l->beat_frame = w->beat;
    l->wing_motion = beats ? 1 : 2;
    mb->hy.motion.shown = l->wing_motion;
    mb->hy.motion.shown_frame = beats ? w->beat : w->glide;
}

/* What is seen and heard when one of a class dies (0x45451D, and for the
 * queens 0x4767F4 and 0x4478FC) */
typedef struct ua_end {
    int     breaks;     /* into fragments (0x4E4B08) */
    int32_t marks;      /* where he was is marked (0x433DC0, 0x433DF4) */
    int32_t rises;      /* the body, before the burst */
    int32_t burst;      /* its size, 0 for none */
    uint8_t sounds[8];  /* up to the first 0 */
} ua_end;

static ua_end ua_end_of(int32_t type)
{
    static const ua_end hydran = {1, 1, 160, 0x180, {0x4F, 0x48, 0x4F}},           /* 0x453F5A */
                        berzerker = {1, 1, 160, 0x280, {0x4F, 0x4E, 0x48, 0x4F}},  /* 0x453F9D */
                        turret = {1, 0, 0, 0x1E0, {0x6D, 0x4F, 0x4E}},             /* 0x4540BB */
                        rail_car = {1, 1, 0, 0, {0x93, 0x4E, 0x4F, 0x9A, 0x54, 0x69, 0x48}}, /* 0x45439C */
                        queen = {1, 0, 160, 0, {0}},                               /* 0x476843 */
                        dropship = {0, 0, 0, 0x780, {0x4E, 0x4F}},                 /* 0x454286 */
                        vehicle = {1, 0, 0, 0x500, {0x6D, 0x4E}},                  /* 0x454301 */
                        other = {1, 0, 0, 0, {0}};                                 /* 0x45436F */
    switch (type) {
    case 1000: case 1020: case 1030: case 1060: case 1070: case 1080:
    case 1090: case 1110: case 1150: case 1160: case 1190: case 1210:
    case 1230: case 1240: case 1250: case 1260:
        return hydran;
    case 1040:
        return berzerker;
    case 1100:
        return turret;
    case 1140:
        return rail_car;
    case 1170: case 1270:
        return queen;
    case 1200: case 5012:
        return dropship;
    case 1300: case 5028: case 5040: case 5050: case 5060:
        return vehicle;
    default:
        return other;
    }
}

/* The vtable's +0x1C, once for each frame that shows him: the motion that his
 * model shows, or how far a queen's shell is open */
static void ua_show(ow_ua_member *mb, int32_t type)
{
    if (ow_hy_queen_type(type))
        ow_hy_queen_show(&mb->lab, &mb->hy);
    else
        ow_hy_motion_step(&mb->hy, type);
}

static void ua_voice(ow_unit_actors *ua, const ow_ua_member *mb, ow_hy_voice voice, int32_t id, const int32_t pos[3])
{
    const int shown = mb->visual >= 0 && mb->visual < OW_UA_VISUALS;
    ow_actor_voice(&ua->marines, voice, id, shown ? ua->vis_who[mb->visual] : -1, pos);
}

/* The parts of a queen that break: the shell (0x4472BC, 0x4761B5), and what is
 * left of her when she dies (0x447A40, 0x476933) */
enum { UA_QUEEN_BODY = 6, UA_QUEEN_SHELL = 7 };

/* His model breaks into pieces, or only one part of it (0x4E4B08). */
static void ua_break(ow_unit_actors *ua, uint32_t s, int32_t m, int part, int32_t life, uint32_t *seed)
{
    ow_ua_member *mb = &ua->squads[s].m[m];
    const int place = mb->hy.has_model ? ow_hy_break(ua->shatters, mb->hy.model.pos, 12, life, seed) : 0;
    if (place == 0) return;
    mb->lab.draws += 12;
    ua->pieces[place - 1].count = 0;
    if (ua->broken != NULL) ua->broken(ua->user, s, m, part, &ua->pieces[place - 1]);
}

/* What there is to see and hear of a death, for somebody who was shown */
static void ua_burst(ow_unit_actors *ua, uint32_t s, int32_t m, uint32_t *seed)
{
    ow_ua_member *mb = &ua->squads[s].m[m];
    const int32_t type = ua->squads[s].type;
    const ua_end end = ua_end_of(type);
    int i, k;
    if (ow_hy_queen_type(type)) {
        int32_t low[3];
        memcpy(low, mb->hy.pos, sizeof low);
        low[2] = (int32_t)((uint32_t)low[2] - 0x1900u);
        ow_hy_queen_cried(&ua->queens[type == 1270], (uint32_t)ow_unit_rand(seed));
        ua_voice(ua, mb, OW_HY_HIS, 0xA3, mb->hy.pos);
        (void)ow_fx_cloud_new(ua->effects, low, 0x1400, OW_CLOUD_BLAST);
        ow_actor_noise_add(&ua->marines, 0x54, low, 0x1400);
        ow_actor_noise_add(&ua->marines, 0x48, mb->hy.pos, 0);
    }
    if (end.marks) {
        ow_fx_mark_put(ua->effects, OW_MARK_BURST, mb->hy.pos);
        ow_fx_mark_put(ua->effects, OW_MARK_BURST_2, mb->hy.pos);
    }
    if (end.breaks)
        ua_break(ua, s, m, ow_hy_queen_type(type) ? UA_QUEEN_BODY : 0, 40, seed);
    /* The last living member's place stays the squad's. */
    mb->hy.pos[2] = (int32_t)((uint32_t)mb->hy.pos[2] + (uint32_t)end.rises);
    mb->hy.model.dirty = ow_hy_queen_type(type); /* what is left of her stays to be seen (0x476985) */
    if (end.burst > 0)
        (void)ow_fx_burst(ua->effects, mb->hy.pos, end.burst, OW_CLOUD_BLAST, type == 1100 ? 0x1A : 0x19);
    for (i = 0; end.sounds[i] != 0; i++)
        ow_actor_noise_add(&ua->marines, end.sounds[i], mb->hy.pos, i == 0 ? end.burst : 0);
    for (i = 0; i < 6 && type == 1140; i++) { /* 0x4544AB: all around it */
        static const uint32_t spread[3] = {0xFFFu, 0xFFFu, 0x3FFu};
        int32_t at[3], size;
        for (k = 0; k < 3; k++)
            at[k] = (int32_t)((uint32_t)mb->hy.pos[k] + ((uint32_t)ow_unit_rand(seed) & spread[k]) -
                              (spread[k] + 1u) / 2u);
        size = 0x280 + 32 * (ow_unit_rand(seed) & 0x1F);
        (void)ow_fx_burst(ua->effects, at, size, OW_CLOUD_BLAST, 0x19);
        ow_actor_noise_add(&ua->marines, -1, at, size);
    }
}

void ow_ua_member_die(ow_unit_actors *ua, uint32_t s, int32_t m, uint32_t *seed)
{
    ow_ua_member *mb;
    int32_t type;
    if (ua == NULL || seed == NULL || s >= ua->squad_count || m < 0 || m >= OW_UA_MAX_MEMBERS ||
        m >= ua->squads[s].members)
        return;
    mb = &ua->squads[s].m[m];
    type = ua->squads[s].type;
    if (ow_marine_type(type)) {
        ow_marine_die(ua, s, m);
        return;
    }
    if (!mb->alive)
        return;
    mb->alive = 0;
    mb->lab.hp = 0;
    ua->squads[s].over = ua->squads[s].living == 1;
    if (type != 5012)
        ua->squads[s].living--;
    if (mb->hy.has_model && (mb->hy.model.dirty || ow_hy_queen_type(type)))
        ua_burst(ua, s, m, seed);
    ua_show(mb, type); /* 0x453F1C, one last frame */
    if (ua->poses != NULL) ua->poses(ua->user, s, m);
}

int32_t ow_ua_member_damage(ow_unit_actors *ua, uint32_t s, int32_t m, int32_t damage, int32_t least, int32_t armor,
                            int invulnerable, uint32_t *seed, const ow_ua_witness *told)
{
    ow_ua_member *mb;
    int32_t type, left, dealt = 0;
    if (ua == NULL || seed == NULL || s >= ua->squad_count || m < 0 || m >= OW_UA_MAX_MEMBERS ||
        m >= ua->squads[s].members)
        return 0;
    mb = &ua->squads[s].m[m];
    type = ua->squads[s].type;
    if (ow_hy_queen_type(type))
        ow_hy_queen_shell(&mb->lab, &damage, &least);
    left = damage - armor > least ? damage - armor : least; /* 0x454750 */
    if (left < 0)
        return 0;
    /* 0x45490C-0x454936. The player's escort is excluded. */
    if (told != NULL && told->target != NULL && !ua->squads[s].escort && ua->squads[s].first_actor >= 0 &&
        (ow_marine_type(type) ? mb->marine.hp : mb->lab.hp) > 0)
        told->target(told->user, ua->squads[s].first_actor + m);
    if (ow_marine_type(type))
        return ow_marine_damage(ua, s, m, left, invulnerable, seed, told);
    if (!invulnerable && mb->alive && mb->lab.hp > 0) { /* 0x454900 */
        dealt = left < mb->lab.hp ? left : mb->lab.hp;
        mb->lab.hp -= dealt;
        if (told != NULL)
            told->hit(told->user, dealt);
        if (mb->alive && mb->lab.hp < 1) {
            ow_ua_member_die(ua, s, m, seed);
            if (told != NULL)
                told->died(told->user);
        }
        actor_impacts(ua, mb->hy.pos, seed);
    }
    if (ow_ua_hydran_class(type, NULL, NULL)) { /* 0x448145, the dead too */
        const uint32_t lift = (damage > 5 ? 160u : 64u) + 32u * ((uint32_t)ow_unit_rand(seed) & 3u);
        mb->hy.pos[2] = (int32_t)((uint32_t)mb->hy.pos[2] + lift);
    }
    if (type == 1250) { /* 0x48EB94: it staggers for as many ticks */
        ow_hy_entry e;
        ow_hy_entry_clear(&e);
        e.duration = damage;
        ow_hy_behavior_push(&mb->hy.brain, 21, 0x78, ow_unit_rand(seed) % 0x1000, &e);
    }
    if (type == 1000) { /* 0x41E0B0: it cries out, three times in eight and the first time */
        const int again = mb->lab.hp > 0 && (ow_unit_rand(seed) & 7) < 3;
        if (again || !mb->lab.cried)
            ua_voice(ua, mb, OW_HY_HIS, 4, mb->hy.pos);
        mb->lab.cried = 1;
    }
    return dealt;
}

/* 0x453D5B measures displacement of the visual, including the first
 * update after reusing a slot. Divide before applying the factor of 25.
 * 0x453AF5 adds the shot bonus before the movement term. */
void ow_ua_member_signature(ow_unit_actors *ua, ow_ua_member *mb, int32_t dt)
{
    int64_t distance = 0;
    int32_t current, k;
    for (k = 0; k < 3 && mb->visual >= 0; k++) {
        int32_t *prev = &ua->vis_pos[mb->visual][k];
        int64_t d = (int64_t)mb->hy.model.pos[k] - *prev;
        distance += d < 0 ? -d : d;
        *prev = mb->hy.model.pos[k];
    }
    if (dt > 0) distance /= dt;
    current = 200 + (distance >= 16 ? 400 : 25 * (int32_t)distance);
    current += 300 * (mb->marine.shots ? 1 : mb->lab.shot_signal);
    if (dt > 0) mb->signature -= dt;
    if (mb->signature < current) mb->signature = current;
}

static void ua_puff(void *user, const int32_t pos[3], int32_t size, int32_t light)
{
    ow_unit_actors *ua = (ow_unit_actors *)user;
    if (light > 0)
        (void)ow_fx_burst(ua->effects, pos, size, OW_CLOUD_BLAST, light);
    else
        (void)ow_fx_cloud_new(ua->effects, pos, size, OW_CLOUD_BLAST);
    ow_actor_noise_add(&ua->marines, -1, pos, size);
}

typedef struct ua_who {
    ow_unit_actors *ua;
    uint32_t s;
    int32_t m;
    uint32_t *seed;
    ow_hy_world *w;
} ua_who;

static void ua_sound(void *user, ow_hy_voice voice, int32_t id, const int32_t pos[3])
{
    const ua_who *who = (const ua_who *)user;
    ua_voice(who->ua, &who->ua->squads[who->s].m[who->m], voice, id, pos);
}

static void ua_dies(void *user)
{
    const ua_who *who = (const ua_who *)user;
    ow_ua_member_die(who->ua, who->s, who->m, who->seed);
    if (who->ua->squads[who->s].over && who->w->last_died != NULL)
        who->w->last_died(who->w);
}

static void ua_shatters(void *user, int32_t life)
{
    const ua_who *who = (const ua_who *)user;
    ua_break(who->ua, who->s, who->m, UA_QUEEN_SHELL, life, who->seed);
}

/* How far he can be seen, and what the radar shows of him (0x453D5B to 0x453E0F) */
static void ua_shows(void *user)
{
    const ua_who *who = (const ua_who *)user;
    ow_ua_squad *sq = &who->ua->squads[who->s];
    ow_ua_member *mb = &sq->m[who->m];
    ow_ua_member_signature(who->ua, mb, who->w->dt_ticks);
    if (who->w->radar != NULL) who->w->radar(who->w, mb->hy.pos, mb->signature, sq->side);
}

/* 0x4333CF */
static void ua_alarm(void *user)
{
    const ua_who *who = (const ua_who *)user;
    ow_ua_squad *sq = &who->ua->squads[who->s];
    int32_t i;
    for (i = 0; i < sq->living && i < OW_UA_MAX_MEMBERS; i++)
        sq->m[i].lab.threatened = 1;
}

/* The place of the squad's member of that number (0x4A6277) */
static int ua_fellow(void *user, int32_t number, int32_t out[3])
{
    const ua_who *who = (const ua_who *)user;
    const ow_ua_squad *sq = &who->ua->squads[who->s];
    if (number < 0 || number >= sq->living || number >= OW_UA_MAX_MEMBERS)
        return 0;
    memcpy(out, sq->m[number].hy.pos, sizeof sq->m[number].hy.pos);
    return 1;
}

/* The end of a royal guard's tick (0x478595): somebody has to stay with the
 * ward. It is he when nobody among the first ones, as many as live, already
 * does. */
static void ua_first_guard(ow_ua_squad *sq, ow_ua_member *mb)
{
    int32_t i;
    mb->lab.promoted = 0;
    if (mb->lab.first_guard)
        return;
    for (i = 0; i < sq->living && i < OW_UA_MAX_MEMBERS; i++)
        if (i != mb->rank && sq->m[i].lab.first_guard)
            return;
    mb->lab.promoted = mb->lab.first_guard = 1;
}

static void ua_rules(ow_ua_member *mb, ow_hy_world *w, uint32_t *seed, ow_hy_ground_fn ground,
                     void *ground_user, int32_t scale)
{
    if (mb->lab.flyer)
        ow_hy_flyer_tick(&mb->lab, &mb->hy, w, seed, ground, ground_user, scale);
    else if (ow_hy_vehicle_type(mb->lab.type))
        ow_hy_vehicle_tick(&mb->lab, &mb->hy, w, seed, ground, ground_user, scale);
    else if (ow_hy_queen_type(mb->lab.type))
        ow_hy_queen_tick(&mb->lab, &mb->hy, w, seed, scale);
    else
        ow_hy_laborer_tick(&mb->lab, &mb->hy, w, seed, ground, ground_user, scale);
}

/* The classes that count for the music, and as what (0x444FC4, 0x423EA8, 0x41A2A4 and
 * so on, after what they do themselves). One without a target does not. */
static void ua_music(const ow_hy_world *w, const ow_ua_member *mb)
{
    static const struct {
        uint16_t type;
        uint8_t  kind;
    } KINDS[] = {{1000, 0},  {1020, 1},  {1030, 2},    {1090, 2},    {1110, 2}, {1040, 0xC}, {1060, 5},    {1070, 3},
                 {1080, 7},  {1210, 0xB},  {1150, 0xD},  {1160, 0xD},  {1190, 8}, {1230, 9},   {1250, 0x20}, {1260, 0x1C}};
    const ow_hy_laborer *l = &mb->lab;
    size_t i = 0u;
    if (w->enemy == NULL || w->listener_pos == NULL || l->hp < 1 || l->target == 0) return;
    while (i < sizeof KINDS / sizeof KINDS[0] && KINDS[i].type != l->type) i++;
    if (i == sizeof KINDS / sizeof KINDS[0] || (l->type == 1060 && mb->visual < 0)) return;
    w->enemy(w->music_user, KINDS[i].kind, ow_proj_dist_approx(w->listener_pos, mb->hy.pos), l->close_range,
             l->sight && !l->flyer);
}

int ow_ua_tick(ow_unit_actors *ua, uint32_t s, ow_hy_ground_fn ground,
               void *ground_user, int32_t scale, ow_hy_world *w,
               uint32_t *seed, int32_t pos[3], int16_t ang[3])
{
    ow_ua_squad *sq;
    ow_hy_world sw;
    ua_who who = {ua, s, 0, seed, &sw};
    int32_t m, rank = 0;
    int k;
    memset(&sw, 0, sizeof sw);
    if (ua == NULL || s >= ua->squad_count)
        return 0;
    sq = &ua->squads[s];
    if (sq->living > 0)
        memcpy(sq->faced, sq->ang, sizeof sq->faced); /* 0x411EF3 */
    if (w != NULL) {
        w->hp_lost = 0;
        sw = *w;
        sw.target_kind = &sq->target_kind;
        sw.target_index = &sq->target_index;
        sw.sound = ua_sound;
        sw.sound_user = &who;
        if (sw.puff == NULL) {
            sw.puff = ua_puff;
            sw.puff_user = ua;
        }
        sw.die = ua_dies;
        sw.alarm = ua_alarm;
        sw.fellow = ua_fellow;
        sw.shows = ua_shows;
        sw.die_user = &who;
        sw.convoy = &ua->convoy;
        sw.queens = &ua->queens[sq->type == 1270];
        sw.shatter = ua_shatters;
        sw.effects = ua->effects;
    }
    if (ow_marine_type(sq->type)) {
        /* the caller reads what it leaves in w */
        if (w == NULL)
            return 0;
        w->target_kind = &sq->target_kind;
        w->target_index = &sq->target_index;
        return ow_marine_squad_tick(ua, s, w, ground, ground_user, seed, pos, ang) > 0;
    }
    /* an event a member posts may change the squad's order: the members
     * after it read the new one (sw.order, which the callback rewrites) */
    if (ow_ua_runs_rules(sq->type) && sq->living > 0) {
        for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; m++) {
            ow_ua_member *mb = &sq->m[m];
            const int32_t hp = mb->lab.hp;
            const int rules = w != NULL && seed != NULL;
            if (mb->visual < 0 || mb->visual >= OW_UA_VISUALS)
                continue;
            who.m = m;
            sw.member = m;
            sw.burnt = 0;
            /* these two are plain actors (0x453C1C), whose routine lies too high for it */
            sw.left = sq->type == 1100 || sq->type == 1240 ? ua->marines.left : OW_MARINE_LEFT_ADDRESS;
            mb->lab.drive.number = mb->rank;
            mb->lab.drive.living = sq->living;
            mb->lab.drive.arrived = (uint8_t)(sw.arrived >> m & 1u);
            if (!mb->alive) { /* 0x448758: not much is left to do */
                mb->signature = 0;
                if (rules)
                    ua_rules(mb, &sw, seed, ground, ground_user, scale);
                continue;
            }
            /* An earlier member can switch the order to movement only. */
            mb->lab.shot_signal = mb->lab.fire_request = 0;
            /* the move reads and writes the visual's angles, which two
             * members can share (see vis_owner) */
            for (k = 0; k < 3; k++)
                mb->hy.model.ang[k] = ua->vis_ang[mb->visual][k];
            if (rules) {
                ua_rules(mb, &sw, seed, ground, ground_user, scale);
                ua_music(&sw, mb);
                ua->marines.left = sw.left;
                if (mb->visual >= 0)
                    memcpy(ua->vis_ang[mb->visual], mb->hy.model.ang, sizeof mb->hy.model.ang);
                if (sq->type == 1260)
                    ua_first_guard(sq, mb);
                if (!mb->alive || (hp > 0 && mb->lab.hp <= 0)) {
                    ow_hy_assassin_release(&mb->lab, sw.captive); /* vtable +0x30, 0x41A624 */
                    mb->signature = 0;
                    w->hp_lost += hp - sw.burnt;
                    continue;
                }
                w->hp_lost += hp - sw.burnt - mb->lab.hp; /* a boss's own doing */
            } else if (sq->hydran) {
                ow_hy_move(&mb->hy, ground, ground_user, scale);
            }
            if (mb->visual >= 0)
                memcpy(ua->vis_ang[mb->visual], mb->hy.model.ang, sizeof mb->hy.model.ang);
            else if (w != NULL)
                w->hp_lost = 0; /* the script has called the squad back: all are whole again */
            if (!rules)
                ua_shows(&who);
        }
    }
    /* mission_run has every model shown (0x4DF88C), so each frame moves on the
     * motion of everybody who has one: of the dead that is only a queen */
    for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; m++) {
        if (sq->m[m].visual < 0 || !sq->m[m].hy.model.dirty)
            continue;
        ua_show(&sq->m[m], sq->type);
        ua_show_wings(ua, &sq->m[m]);
    }
    /* 0x411F60: the living in their order; the first one's place is the squad's */
    for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; m++) {
        ow_ua_member *mb = &sq->m[m];
        if (!mb->alive)
            continue;
        mb->rank = rank++;
        for (k = 0; k < 3 && mb->rank == 0; k++) {
            sq->ang[k] = mb->hy.ang[k];
            if (pos != NULL) pos[k] = mb->hy.pos[k];
            if (ang != NULL) ang[k] = mb->hy.ang[k];
        }
    }
    sq->living = rank;
    return rank > 0;
}

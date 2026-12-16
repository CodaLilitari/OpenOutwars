/* ow_unit_actors.c - the squads' member actors (see the header). */
#include "ow_unit_actors.h"

#include "ow_collide.h"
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
            mb->vals = ls->member[m];
            ow_ua_formation_world(sq->formation, m + (ls->player ? 1 : 0),
                                  ua_spawn_dist(ls->type), mat, off);
            for (k = 0; k < 3; k++) {
                mb->hy.pos[k] = pos[k] + off[k];
                mb->hy.ang[k] = ang[k];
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
            } else if (ls->type == 1150 || ls->type == 1160) {
                /* walking_berzerker_setup: its behaviors and rules */
                ow_hy_berzerker_behaviors(&mb->hy.brain);
                mb->laborer = 1;
                ow_hy_berzerker_init(&mb->lab, &mb->vals, sq->side,
                                     ow_units_core_stats_get((uint16_t)ls->type).max_hp);
            } else if (ls->type == 1070) {
                /* walking_assassin_setup: its behaviors and rules */
                ow_hy_assassin_behaviors(&mb->hy.brain);
                mb->laborer = 1;
                ow_hy_assassin_init(&mb->lab, &mb->vals, sq->side,
                                    ow_units_core_stats_get(1070u).max_hp);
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

int ow_ua_runs_rules(const ow_unit_actors *ua, uint32_t s, uint8_t cmd)
{
    if (ua == NULL || s >= ua->squad_count)
        return 0;
    /* the laborer's orders: Patrol & Evade, Patrol & Defend, Search &
     * Destroy, Hold, Fire On and Hunt (Attack and Flee are ported but not
     * run here yet: the campaign test's regression #7 still expects the
     * standalone's own Attack, which follows a nav route); the berzerkers':
     * those whose runs are the laborer's and turn off the berzerkers' own
     * rules (not ported) */
    if (ua->squads[s].type == 1020)
        return cmd <= 2u || cmd == 5u || cmd == 10u || cmd == 11u;
    if (ua->squads[s].type == 1150 || ua->squads[s].type == 1160)
        return cmd == 0u || cmd == 1u || cmd == 10u;
    /* the walking assassin's: Hold at the current location (holding at a
     * point is not ported) and the laborer's runs that leave its own
     * +0x184 rule off (work in progress) */
    if (ua->squads[s].type == 1070)
        return cmd <= 2u || cmd == 5u || cmd == 10u || cmd == 12u;
    return 0;
}

int ow_ua_actor_pos(void *user, int32_t index, int32_t out[3])
{
    const ow_unit_actors *ua = (const ow_unit_actors *)user;
    uint32_t s;
    if (ua == NULL)
        return 0;
    for (s = 0; s < ua->squad_count; s++) {
        const ow_ua_squad *sq = &ua->squads[s];
        int32_t m = index - sq->first_actor;
        if (sq->first_actor < 0 || m < 0 || m >= sq->members || m >= OW_UA_MAX_MEMBERS)
            continue;
        if (sq->m[m].visual < 0)
            return 0;
        out[0] = sq->m[m].hy.pos[0];
        out[1] = sq->m[m].hy.pos[1];
        out[2] = sq->m[m].hy.pos[2];
        return 1;
    }
    return 0;
}

int ow_ua_tick(ow_unit_actors *ua, uint32_t s, ow_hy_ground_fn ground,
               void *ground_user, int32_t scale, ow_hy_world *w,
               uint32_t *seed, int32_t pos[3], int16_t ang[3])
{
    ow_ua_squad *sq;
    ow_hy_world sw;
    int32_t m;
    int k, rules;
    memset(&sw, 0, sizeof sw);
    if (ua == NULL || s >= ua->squad_count)
        return 0;
    sq = &ua->squads[s];
    rules = (w != NULL && seed != NULL && ow_ua_runs_rules(ua, s, w->order.command));
    if (rules) {
        sw = *w;
        sw.target_kind = &sq->target_kind;
        sw.target_index = &sq->target_index;
    }
    /* an event a member posts may change the squad's order: the members
     * after it read the new one (sw.order, which the callback rewrites) */
    if (sq->hydran) {
        for (m = 0; m < sq->members && m < OW_UA_MAX_MEMBERS; m++) {
            ow_ua_member *mb = &sq->m[m];
            if (mb->visual < 0 || mb->visual >= OW_UA_VISUALS || !mb->alive)
                continue;
            /* the move reads and writes the visual's angles, which two
             * members can share (see vis_owner) */
            for (k = 0; k < 3; k++)
                mb->hy.model.ang[k] = ua->vis_ang[mb->visual][k];
            if (rules && mb->laborer)
                ow_hy_laborer_tick(&mb->lab, &mb->hy, &sw, seed, ground, ground_user, scale);
            else
                ow_hy_move(&mb->hy, ground, ground_user, scale);
            for (k = 0; k < 3; k++)
                ua->vis_ang[mb->visual][k] = mb->hy.model.ang[k];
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

/* ow_hy_vehicle_rules.c - what the turrets and the vehicles do (GOG 1.0)
 *
 * These classes register no rules, so their code says what they do. The turret
 * (1100) and the infighting hopper (1240) are the actor itself (vtable
 * 0x5261F8), with actor_tick (0x453C1C) and nothing around it. The truck
 * (5040), the launcher (5050) and the tank (5060) have a tick before that one
 * (0x4A4F1C): where their order sends them, how to get there, and which way to
 * look. Their move (0x4A4E90) then drives them. */
#include "ow_hy_rules_int.h"

#include "ow_body_core.h"
#include "ow_collide.h"
#include "ow_formats.h"
#include "ow_proj_core.h"

#include <string.h>

#define EYES      0x140       /* +0x1E0: how far above its place a vehicle looks from */
#define STEP      0x71        /* of the search for a way round: 10 degrees */
#define NO_GROUND (-320000)

typedef struct vh_ctx {
    ow_hy_rule_ctx  r;
    ow_hy_ground_fn ground;
    void           *user;
} vh_ctx;

static int32_t vh_abs(int32_t v) { return v < 0 ? hyr_wsub(0, v) : v; }
static int32_t vh_limit(int32_t v, int32_t most) { return v > most ? most : v < -most ? -most : v; }

/* ---- the target ----------------------------------------------------------- */

/* The one that the squad's record names (+0xDC) */
static void vh_take(ow_hy_rule_ctx *c)
{
    const ow_hy_world *w = c->w;
    const int32_t actor = w->target_index != NULL ? *w->target_index : 0;
    c->l->target = actor > 0 && actor == w->player_actor ? 1 : 3;
    c->l->target_actor = actor;
}

static uint8_t vh_kind(const ow_hy_rule_ctx *c)
{
    return c->w->target_kind != NULL ? *c->w->target_kind : 0u;
}

/* 0x453714: the squad's is his own. Kind 2, which only the rules of other
 * classes set, leaves him the one he has. */
static void vh_think(ow_hy_rule_ctx *c)
{
    if (vh_kind(c) == 0u)
        c->l->target = 0;
    else if (vh_kind(c) == 1u)
        vh_take(c);
}

static int vh_blocked(const ow_hy_rule_ctx *c, const int32_t to[3])
{
    const int32_t *p = c->a->pos;
    const int32_t eyes[3] = {p[0], p[1], hyr_wadd(p[2], EYES)};
    int id;
    return c->w->ray_hit != NULL && c->w->ray_hit(c->w->ray_user, eyes, to, &id) != 0;
}

/* 0x4A4B2C: the same for a vehicle, but only in its sight. The truck forgets
 * the one it had first. */
static void vh_look_out(ow_hy_rule_ctx *c)
{
    int32_t t[3];
    if (c->l->type == 5040)
        c->l->target = 0;
    vh_think(c);
    if (vh_kind(c) == 1u && (!hyr_target_pos(c, t) || vh_blocked(c, t)))
        c->l->target = 0;
}

/* ---- the turret ------------------------------------------------------------ */

/* An angle that has gone past half a turn, once */
static int32_t vh_half(int32_t d)
{
    if (d > 2047) d -= 4096;
    if (d < -2048) d += 4096;
    return d;
}

/* 0x453798. It turns to its target by 8 a tick at most, and looks up or down by
 * no more than 900 (79 degrees). The infighting hopper never turns. */
static void vh_turret_move(ow_hy_rule_ctx *c)
{
    ow_hy_actor *a = c->a;
    const int32_t most = 8 * (int16_t)c->w->dt_ticks;
    int32_t t[3];
    if (c->l->type != 1100)
        return;
    if (hyr_target_pos(c, t)) {
        int32_t pitch, yaw;
        int16_t to[3];
        ow_hy_look_angles(a->pos, t, to);
        pitch = vh_limit(vh_half((int16_t)(to[0] - a->ang[0])), most);
        yaw = vh_limit(vh_half((int16_t)(to[2] - a->ang[2])), most);
        a->ang[2] = (int16_t)vh_half((int16_t)(a->ang[2] + yaw));
        a->ang[0] = (int16_t)vh_limit((int16_t)(a->ang[0] + pitch), 900);
    }
    if (a->has_model)
        ow_hy_show(a);
}

/* 0x453B08: one time in four, straight ahead, whether the target is there or
 * hidden or not */
static void vh_turret_fire(ow_hy_rule_ctx *c)
{
    static const int32_t turret[3] = {0, 0x400, 0x140}, hopper[3] = {0, 0, 96};
    const ow_hy_actor *a = c->a;
    hyr_gun guns[2];
    const hyr_gun *g = guns;
    int32_t t[3];
    uint32_t far2 = 0;
    int k;
    hyr_guns_tick(c, guns);
    if (c->w->unarmed || c->l->hp < 1 || !hyr_target_pos(c, t) || (hyr_rand(c) & 3u) != 0u)
        return;
    if (guns[1].spec != NULL)
        g = &guns[hyr_rand(c) & 1u];
    if (!hyr_gun_ready(g))
        return;
    for (k = 0; k < 3; k++) { /* a signed, wrapping sum of squares */
        const uint32_t d = (uint32_t)t[k] - (uint32_t)a->pos[k];
        far2 += d * d;
    }
    if ((int32_t)far2 < hyr_wmul(g->spec->range, g->spec->range))
        hyr_shoot(c, g, c->l->type == 1100 ? turret : hopper, a->ang[0], a->ang[2], t);
}

/* ---- the vehicles: where to ------------------------------------------------ */

static int vh_nav(const ow_hy_rule_ctx *c, int32_t step, int32_t out[3])
{
    const ow_hy_world *w = c->w;
    if (w->nav_pos == NULL || step < 0 || step >= (int32_t)sizeof w->order.nav || w->order.nav[step] >= w->nav_count)
        return 0;
    memcpy(out, w->nav_pos[w->order.nav[step]], 3 * sizeof *out);
    return 1;
}

/* Whom or what the order is about, as a target: the player, a squad with
 * anybody left, or the nav point of the squad's step. Of anything else the
 * original has no place, and an order to defend goes by its own then. */
static void vh_subject(const ow_hy_rule_ctx *c, int32_t *kind, int32_t *which)
{
    const ow_hy_world *w = c->w;
    int32_t unused[3];
    *kind = *which = 0;
    if (w->order.target == 0u) {
        *kind = w->order_unit_is_player ? 1 : w->order_unit_pos != NULL ? 5 : 0;
        *which = w->order.nav[0];
    } else if (w->order.target == 2u && vh_nav(c, w->squad_step, unused)) {
        *kind = 4;
        *which = w->order.nav[w->squad_step];
    }
}

/* It stays where it is; hold: and shoots at nobody */
static void vh_stay(ow_hy_rule_ctx *c, int hold)
{
    memcpy(c->l->drive.goal, c->a->pos, sizeof c->l->drive.goal);
    c->l->drive.hold = hold != 0;
}

/* To its target, up to 0xF00 from it */
static void vh_go_at(ow_hy_rule_ctx *c, const int32_t t[3])
{
    vh_stay(c, 0);
    if (ow_proj_dist_approx(t, c->a->pos) >= 0xF00)
        memcpy(c->l->drive.goal, t, sizeof c->l->drive.goal);
}

/* 3,200 from somebody, on the way to the target or away from it */
static void vh_beside(ow_hy_rule_ctx *c, const int32_t who[3], const int32_t t[3], int behind)
{
    int32_t way[3];
    int k;
    for (k = 0; k < 3; k++) way[k] = behind ? hyr_wsub(who[k], t[k]) : hyr_wsub(t[k], who[k]);
    ow_hy_vec3_normalize(way, way);
    for (k = 0; k < 3; k++) c->l->drive.goal[k] = hyr_wadd(who[k], hyr_wmul(way[k], 3200) / 4096);
}

/* 0x4A5379: on its way it holds its fire, but for one of them at a time, who
 * stands and shoots, and those who have got there and wait for the others.
 * Whose turn it is and how long is counted for all the vehicles together. */
static void vh_cover(ow_hy_rule_ctx *c)
{
    ow_hy_convoy *turn = c->w->convoy;
    ow_hy_drive *v = &c->l->drive;
    if (c->l->target == 0)
        return;
    if ((turn != NULL && turn->who == v->number) || v->arrived)
        vh_stay(c, 0);
    if (turn == NULL || v->living < 1)
        return;
    if (--turn->wait <= 0) {
        turn->who = (turn->who + 1) % v->living;
        turn->wait = 45 + (int32_t)(hyr_rand(c) % 30u);
    }
    if (v->living == 1)
        turn->who = 2; /* never his */
}

/* 0x4A52DC: where the order sends it (+0x188), and whether it holds its fire
 * (+0x1F8). Where a squad has nobody to go after, the original asks whether it
 * is the player's, whose are never vehicles. */
static void vh_order(ow_hy_rule_ctx *c)
{
    const ow_hy_world *w = c->w;
    ow_hy_laborer *l = c->l;
    ow_hy_drive *v = &l->drive;
    const uint8_t command = w->order.command;
    const int32_t *p = c->a->pos;
    int32_t t[3], who[3], kind, which;
    int k, about;
    switch (command) {
    case 0: /* Patrol & Evade */
    case 1: /* Patrol & Defend */
    case 2: /* Search & Destroy */
        (void)vh_nav(c, w->squad_step, v->goal);
        v->hold = command != 2;
        if (command == 1)
            vh_cover(c);
        break;
    case 3: /* Attack */
        if (w->order.target <= 2u) {
            vh_subject(c, &kind, &which);
            l->target = kind;
            l->target_actor = which;
        }
        if (hyr_target_pos(c, t))
            vh_go_at(c, t);
        else
            vh_stay(c, 1);
        break;
    case 4: /* Defend */
    case 8: /* Hide Behind */
        vh_subject(c, &kind, &which);
        about = hyr_target_pos_of(c, kind, which, who);
        if (command == 4 && w->order.target > 2u) {
            memcpy(who, p, sizeof who); /* what the original has at hand then */
            about = 1;
        }
        vh_stay(c, 1);
        if (about && hyr_target_pos(c, t)) {
            vh_beside(c, who, t, command == 8);
            v->hold = command == 8;
        }
        break;
    case 5: /* Hold */
        vh_stay(c, 0);
        if (w->order.target == 2u)
            (void)vh_nav(c, 0, v->goal);
        break;
    case 6: /* Freeze */
    case 7: /* Exit */
        vh_stay(c, 1);
        break;
    case 9: /* Escort: after a squad; the player's marines are where he was */
        if (w->order_unit_pos != NULL)
            memcpy(v->goal, w->order_unit_pos, sizeof v->goal);
        else if (w->order_unit_is_player && w->has_mate && w->unit_pos != NULL)
            (void)w->unit_pos(w->unit_user, w->order.nav[0], v->goal);
        v->hold = 0;
        break;
    case 10: /* Fire On */
        vh_stay(c, 0);
        l->target = 4;
        l->target_actor = w->order.nav[0];
        break;
    case 11: /* Hunt */
    case 12: /* Flee */
        if (vh_kind(c) == 0u) {
            l->target = 0;
            vh_stay(c, 1);
        } else if (vh_kind(c) == 1u) {
            vh_take(c);
            if (!hyr_target_pos(c, t))
                break;
            vh_go_at(c, t);
            if (command == 12) { /* 4,096 the other way, on its own level (0x4A51C4) */
                for (k = 0; k < 3; k++) who[k] = hyr_wsub(p[k], t[k]);
                ow_hy_vec3_normalize(who, who);
                for (k = 0; k < 2; k++) v->goal[k] = hyr_wadd(p[k], who[k]);
                v->goal[2] = p[2];
            }
        }
        if (command == 12)
            v->hold = 1;
        break;
    default:
        break;
    }
}

/* ---- the vehicles: the way there ------------------------------------------- */

/* 0x4A6144: there is ground 960 along the way to p */
static int vh_ground_ahead(const vh_ctx *x, const int32_t p[3])
{
    ow_hy_ground g;
    int32_t at[3];
    ow_hy_point_along(x->r.a->pos, p, 960.0f, at);
    x->ground(x->user, at, 5, 50, &g);
    return g.z != NO_GROUND;
}

static void vh_new_search(ow_hy_drive *v, const int32_t way[3], int round)
{
    v->sweep = v->turn = STEP;
    v->part = 1;
    v->round = round != 0;
    memcpy(v->way, way, sizeof v->way);
}

/* 0x4A5CD0: from one side to the other in steps, each time further round. Past
 * half a turn it looks behind instead (a negative part of the way), and then
 * only a 1,921st part of the way ahead, which is next to nothing. */
static void vh_turn_search(ow_hy_drive *v)
{
    v->turn -= STEP;
    if (v->turn >= -v->sweep)
        return;
    v->sweep += STEP;
    if (v->sweep >= 0x7FE) {
        v->part = v->part > 0 ? -v->part : 0x780 - v->part;
        v->sweep = STEP;
    }
    v->turn = v->sweep;
}

/* 0x4A5E3C: straight to the goal where nothing is in the way and the ground goes
 * on; else to the end of the way round that it has found, until it is there; else
 * it tries one more direction and stands. */
static void vh_route(const vh_ctx *x)
{
    const ow_hy_rule_ctx *c = &x->r;
    ow_hy_drive *v = &c->l->drive;
    const int32_t *p = c->a->pos;
    int32_t mat[9], ahead[3] = {0, 0, 0}, at[3];
    int16_t ang[3];
    int k;
    if (!vh_blocked(c, v->goal) && vh_ground_ahead(x, v->goal)) {
        vh_new_search(v, v->goal, 0);
        return;
    }
    if (v->round && vh_ground_ahead(x, v->way)) {
        const int32_t from[3] = {p[0], p[1], 0}, to[3] = {v->way[0], v->way[1], 0};
        if (ow_proj_dist_approx(from, to) >= 0x140)
            return;
    }
    ow_hy_look_angles(p, v->goal, ang);
    ang[2] = (int16_t)(ang[2] + v->turn);
    ow_col_angles_to_matrix(ang, mat);
    ahead[1] = ow_proj_dist_approx(p, v->goal) / v->part;
    ow_col_mat3_mul_vec_t(mat, ahead, at);
    for (k = 0; k < 3; k++) at[k] = hyr_wadd(p[k], at[k]);
    if (!vh_blocked(c, at) && vh_ground_ahead(x, at)) {
        vh_new_search(v, at, 1);
        return;
    }
    memcpy(v->way, p, sizeof v->way);
    v->vel[0] = v->vel[1] = 0;
    vh_turn_search(v);
    v->round = 0;
}

/* 0x4A623C: those of the squad within 0x280 push it away */
static void vh_keep_apart(ow_hy_rule_ctx *c)
{
    const int32_t *p = c->a->pos;
    int32_t sum[3] = {0, 0, 0}, other[3];
    int i, k;
    for (i = 0; c->w->fellow != NULL && c->w->fellow(c->w->die_user, i, other); i++) {
        const int32_t near_by = 0x280 - ow_proj_dist_approx(p, other);
        if (i == c->l->drive.number || near_by <= 0)
            continue;
        for (k = 0; k < 3; k++) sum[k] = hyr_wadd(sum[k], hyr_wmul(hyr_wsub(p[k], other[k]), near_by));
    }
    if (sum[0] != 0 || sum[1] != 0 || sum[2] != 0)
        for (k = 0; k < 3; k++) c->l->drive.way[k] = hyr_wadd(p[k], sum[k]);
}

/* ---- the vehicles: the move -------------------------------------------------- */

static int32_t vh_ease(int32_t was, int32_t to)
{
    return hyr_wadd(hyr_wmul(was, 3), to) / 4;
}

/* 0x4A635C: it turns to where it looks by 12 a tick at most, and drives ahead
 * while its way lies ahead rather than to a side. The visual keeps the angles
 * from before the turn. */
static void vh_drive(ow_hy_rule_ctx *c)
{
    static const int32_t nowhere[3] = {0, 0, 0};
    ow_hy_drive *v = &c->l->drive;
    ow_hy_actor *a = c->a;
    const int32_t dt = (int16_t)c->w->dt_ticks;
    int32_t way[3], to[3], step[3], turn;
    int k;
    for (k = 0; k < 3; k++) way[k] = hyr_wsub(v->way[k], a->pos[k]);
    memcpy(a->model.ang, a->ang, sizeof a->model.ang);
    ow_col_angles_to_matrix(a->ang, a->model.mat);
    ow_col_mat3_mul_vec(a->model.mat, way, to);
    if (vh_abs(to[0]) < 0x20 && vh_abs(to[2]) > 0)
        v->round = 0; /* the height, where the way ahead may have been meant */
    turn = vh_limit(ow_hy_turn_wrap((int32_t)v->look[2] - a->ang[2]), 12 * dt);
    if (a->ang[2] < -2048) a->ang[2] = (int16_t)(a->ang[2] + 4096);
    if (a->ang[2] > 2048) a->ang[2] = (int16_t)(a->ang[2] - 4096);
    a->ang[2] = (int16_t)(a->ang[2] + turn);
    if (vh_abs(to[1]) > vh_abs(to[0]) && to[1] > 0 && dt != 0) {
        /* no faster than 4 a tick; nearer than that, the way over the ticks */
        const int32_t far_off = ow_proj_dist_approx(nowhere, to), most = 4 * dt;
        const int32_t part = far_off > most ? far_off / most : dt;
        for (k = 0; k < 2; k++) to[k] /= part;
    } else {
        to[0] = to[1] = 0;
    }
    for (k = 0; k < 2; k++) v->vel[k] = vh_ease(v->vel[k], to[k]);
    step[0] = v->vel[0];
    step[1] = v->vel[1];
    step[2] = 0; /* +0x1C0, which nothing sets */
    ow_col_mat3_mul_vec_t(a->model.mat, step, to);
    for (k = 0; k < 3; k++) a->pos[k] = hyr_wadd(a->pos[k], to[k]);
}

/* 0x4A66FC: up onto the ground, but not down to it, and tilted as it is */
static void vh_settle(const vh_ctx *x)
{
    ow_hy_actor *a = x->r.a;
    ow_hy_ground g;
    int32_t pitch, roll;
    x->ground(x->user, a->pos, 10, 30, &g);
    if (g.rows != 0)
        x->r.w->left = g.rows; /* of the terrain (0x4CA7C7) */
    if (hyr_wadd(g.z, a->height) > a->pos[2])
        a->pos[2] = hyr_wadd(g.z, a->height);
    ow_hy_slope(a->model.mat, g.n, &pitch, &roll);
    a->ang[0] = (int16_t)ow_body_angle_approach_i16(a->ang[0], pitch, 10, x->r.scale);
    a->ang[1] = (int16_t)ow_body_angle_approach_i16(a->ang[1], roll, 10, x->r.scale);
}

/* 0x4A4E90 */
static void vh_move(vh_ctx *x)
{
    ow_hy_rule_ctx *c = &x->r;
    ow_hy_actor *a = c->a;
    if (!a->has_model)
        return;
    vh_drive(c);
    if (ow_proj_dist_approx(a->pos, c->l->drive.goal) < 0x10)
        memcpy(a->pos, c->l->drive.goal, sizeof a->pos);
    vh_settle(x);
    a->model.dirty = 1;
    memcpy(a->model.pos, a->pos, sizeof a->model.pos);
}

/* 0x4A4BE8, the marines' own (0x49EB14) for two slots. When neither slot is
 * drawn it looks at the second one, but it is the first that fires. */
static void vh_fire(ow_hy_rule_ctx *c)
{
    static const int32_t tank[2][3] = {{0, 0x280, 0x140}, {-0x40, 0xA0, 0x1E0}};
    static const int32_t launcher[3] = {-0x40, 0xA0, 0x1A0}, other[3] = {0, 0, 96};
    ow_hy_laborer *l = c->l;
    ow_hy_drive *v = &l->drive;
    const ow_weapon_spec *spec;
    hyr_gun guns[2];
    int32_t t[3], dist, range, pitch, yaw;
    int k, slot = 0, seen = 1;
    if (l->hp < 1)
        return;
    hyr_guns_tick(c, guns);
    if (guns[1].spec != NULL && guns[1].spec->id > 0)
        *guns[1].magazine = guns[1].capacity; /* it never runs out */
    if (v->wait > 0)
        v->wait -= (int16_t)c->w->dt_ticks;
    if (!hyr_target_pos(c, t) || (hyr_rand(c) & 3u) == 0u || v->hold)
        return;
    dist = ow_proj_dist_approx(t, c->a->pos);
    for (k = 0; k < 2; k++)
        if (hyr_gun_ready(&guns[k]) && dist < guns[k].spec->range && (hyr_rand(c) & 1u) != 0u) {
            slot = seen = k;
            break;
        }
    if (v->wait > 0 && (hyr_rand(c) & 1u) != 0u)
        return;
    if (!hyr_gun_ready(&guns[seen]))
        return;
    spec = guns[seen].spec;
    range = spec->range;
    if (spec->id != 0 && spec->id != 3 && spec->id != 12 && spec->id != 13)
        range = hyr_wmul(range, 4) / 5;
    if (dist > range)
        return;
    pitch = v->look[0];
    if (dist < range / 4) pitch += (int32_t)(hyr_rand(c) & 63u); /* lower, close by */
    if (dist < range / 8) pitch += (int32_t)(hyr_rand(c) & 63u);
    yaw = vh_abs((int32_t)v->look[2] - c->a->ang[2]);
    if ((yaw > 0x100 && yaw < 0xF00) || yaw > 0x1100)
        return;
    if (pitch >= 500) {
        if (spec->id == 2 || spec->id == 10 || spec->id == 15 || spec->id == 18)
            pitch = pitch - 0x80 > 500 ? pitch - 0x80 : 500;
        else if (spec->id == 11)
            pitch = pitch - 0xAC > 500 ? pitch - 0xAC : 500;
    }
    if (l->type == 5050 && pitch > -0x40)
        return; /* the launcher shoots upward */
    hyr_shoot(c, &guns[slot], l->type == 5060 ? tank[slot] : l->type == 5050 ? launcher : other,
              pitch, v->look[2], t);
    v->wait = spec->ttl_ticks + (int32_t)(hyr_rand(c) % (uint32_t)(spec->ttl_ticks / 2 + 1));
}

/* ---- the ticks --------------------------------------------------------------- */

void ow_hy_vehicle_tick(ow_hy_laborer *l, ow_hy_actor *a, ow_hy_world *w,
                        uint32_t *seed, ow_hy_ground_fn ground, void *ground_user,
                        int32_t scale)
{
    vh_ctx x;
    ow_hy_rule_ctx *c = &x.r;
    int32_t t[3];
    int drives;
    if (l == NULL || a == NULL || w == NULL || seed == NULL || ground == NULL)
        return;
    c->l = l;
    c->a = a;
    c->w = w;
    c->seed = seed;
    c->scale = scale;
    x.ground = ground;
    x.user = ground_user;
    drives = l->type != 1100 && l->type != 1240;
    l->shot_signal = l->fire_request = 0;
    if (drives) { /* 0x4A4F1C, which the dead go through as well */
        ow_hy_drive *v = &l->drive;
        hyr_voice(c, OW_HY_NEAR, 0x56, a->pos);
        vh_order(c);
        vh_route(&x);
        if (v->hold || !hyr_target_pos(c, t))
            memcpy(t, v->way, sizeof t);
        ow_hy_look_angles(a->pos, t, v->look);
        if (w->player_pos != NULL && ow_proj_dist_approx(a->pos, w->player_pos) < 0xFA00)
            vh_keep_apart(c);
    }
    if (hyr_floor_death(c) || l->hp < 1) /* actor_tick, 0x453C1C */
        return;
    if (drives) {
        vh_look_out(c);
        vh_move(&x);
        vh_fire(c);
    } else {
        vh_think(c);
        vh_turret_move(c);
        vh_turret_fire(c);
    }
    hyr_burns(c);
}

int ow_hy_vehicle_type(int32_t type)
{
    return type == 1100 || type == 1240 || type == 5040 || type == 5050 || type == 5060;
}

/* actor_setup (0x453584) and 0x4A4A24. The original leaves the goal unset, and
 * a vehicle on Escort of a squad that is gone would drive there. */
void ow_hy_vehicle_init(ow_hy_laborer *l, const int32_t pos[3], int32_t side, int32_t hp, int32_t type)
{
    if (l == NULL)
        return;
    memset(l, 0, sizeof *l);
    l->type = type;
    l->side = side;
    l->hp = l->max_hp = hp;
    vh_new_search(&l->drive, pos, 0);
    memcpy(l->drive.goal, pos, sizeof l->drive.goal);
}

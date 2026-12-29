/* ow_hy_rules.c - the AI rules of the Hydran ground actors (see the header). */
#include "ow_hy_rules.h"
#include "ow_hy_rules_int.h"

#include "ow_body_core.h"
#include "ow_combat.h"
#include "ow_collide.h"
#include "ow_marine.h"
#include "ow_proj_core.h"
#include "ow_unit_setup.h"

#include <string.h>

/* ---- the lists ---------------------------------------------------------- */

int ow_hy_prio_add(ow_hy_prio_list *l, const char *name, ow_hy_rule_fn fn, int32_t prio)
{
    int32_t at, i;
    if (l == NULL || l->count >= OW_HY_PRIO_MAX)
        return 0;
    for (at = 0; at < l->count && prio <= l->prio[at]; at++) {
    }
    for (i = l->count; i > at; i--) {
        l->fn[i] = l->fn[i - 1];
        l->prio[i] = l->prio[i - 1];
        l->name[i] = l->name[i - 1];
    }
    l->fn[at] = fn;
    l->prio[at] = prio;
    l->name[at] = name;
    l->count++;
    return 1;
}

int ow_hy_prio_tick(ow_hy_prio_list *l, ow_hy_rule_ctx *c)
{
    int32_t i;
    int r = 0;
    if (l == NULL)
        return 1;
    for (i = 0; i < l->count; i++) {
        r = (l->fn[i] != NULL) ? l->fn[i](c) : 0;
        if (r != 0)
            break;
    }
    return 1 - r;
}

int ow_hy_order_add(ow_hy_order_list *l, const char *name, ow_hy_rule_fn cond,
                    ow_hy_rule_fn run, ow_hy_rule_fn end)
{
    if (l == NULL || l->count >= OW_HY_ORDER_MAX)
        return 0;
    l->name[l->count] = name;
    l->cond[l->count] = cond;
    l->run[l->count] = run;
    l->end[l->count] = end;
    l->count++;
    return 1;
}

int ow_hy_order_tick(ow_hy_order_list *l, ow_hy_rule_ctx *c)
{
    int32_t i;
    if (l == NULL)
        return 0;
    if (!l->active) {
        for (i = 0; i < l->count; i++) {
            if (l->cond[i] != NULL && l->cond[i](c) != 0) {
                /* started: its run comes on the next tick */
                l->active = 1;
                l->frames = 0;
                l->current = i;
                return 1;
            }
        }
        return 0;
    }
    i = l->current;
    if (l->run[i] != NULL)
        (void)l->run[i](c);
    l->frames++;
    if ((l->end[i] == NULL || l->end[i](c) == 0) && l->frames < 0x7FFF)
        return 1;
    l->active = 0;
    return 0;
}

/* ---- math --------------------------------------------------------------- */

void ow_hy_vec3_normalize(const int32_t v[3], int32_t out[3])
{
    int32_t c = hyr_wadd(hyr_wadd(hyr_wmul(v[1], v[1]), hyr_wmul(v[0], v[0])), hyr_wmul(v[2], v[2]));
    uint32_t root = 0u, bit = 0x40000000u;
    int k;
    /* the bit-by-bit root with the original's signed compares */
    while (bit != 0u) {
        int32_t d = hyr_wsub(c, (int32_t)bit);
        if ((int64_t)c >= (int64_t)(int32_t)bit && (int64_t)d >= (int64_t)(int32_t)root) {
            c = hyr_wsub(d, (int32_t)root);
            root = (root >> 1) | bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    if ((int32_t)root <= 0) {
        out[0] = out[1] = out[2] = 0;
        return;
    }
    for (k = 0; k < 3; k++)
        out[k] = hyr_wsub((int32_t)((uint32_t)v[k] << 12), v[k]) / (int32_t)root;
}

void ow_hy_vec3_to_angles(const int32_t v[3], int32_t dist, int16_t out[3])
{
    int32_t y = (v[1] != 0) ? v[1] : 1;
    int32_t d = (dist != 0) ? dist : 1;
    out[2] = (int16_t)ow_col_atan2_fixed(v[0], y);
    out[1] = 0;
    out[0] = (int16_t)(-(int32_t)(int16_t)ow_col_atan2_fixed(v[2], d));
    ow_body_angles_wrap_i16(out);
}

uint32_t hyr_rand(ow_hy_rule_ctx *c)
{
    c->l->draws++;
    return (uint32_t)ow_unit_rand(c->seed);
}

int32_t hyr_sign(ow_hy_rule_ctx *c)
{
    return (hyr_rand(c) % 0x1000u) >= 0x800u ? 1 : -1;
}

int32_t hyr_hover_step(ow_hy_rule_ctx *c, ow_hy_hover_counter *h)
{
    if (h->fresh) {
        h->direction = (int8_t)hyr_sign(c);
        h->limit = (int16_t)(20u + hyr_rand(c) % 20u);
        h->fresh = h->returning = 0;
    }
    if (h->count >= h->limit) {
        h->returning = 1;
        h->direction = (int8_t)-h->direction;
    }
    h->count = (int16_t)(h->count + (h->returning ? -1 : 1));
    if (h->count < 0)
        h->fresh = 1;
    return h->direction;
}

/* ---- the target --------------------------------------------------------- */

int hyr_target_pos_of(const ow_hy_rule_ctx *c, int32_t kind, int32_t idx, int32_t out[3])
{
    const ow_hy_world *w = c->w;
    int k;
    switch (kind) {
    case 1:
        if (w->player_pos == NULL)
            return 0;
        for (k = 0; k < 3; k++)
            out[k] = w->player_pos[k];
        return 1;
    case 3:
        return (w->actor_pos != NULL) ? w->actor_pos(w->actor_user, idx, out) : 0;
    case 5:
        if (w->unit_pos != NULL)
            return w->unit_pos(w->unit_user, idx, out);
        if (!w->order_unit_pos || idx != w->order.nav[0])
            return 0;
        memcpy(out, w->order_unit_pos, 3 * sizeof *out);
        return 1;
    case 4:
        if (w->nav_pos == NULL || idx < 0 || (uint32_t)idx >= w->nav_count)
            return 0;
        for (k = 0; k < 3; k++)
            out[k] = w->nav_pos[idx][k];
        return 1;
    default:
        return 0;
    }
}

int hyr_target_pos(const ow_hy_rule_ctx *c, int32_t out[3])
{
    return hyr_target_pos_of(c, c->l->target, c->l->target_actor, out);
}

int hyr_target_ang(const ow_hy_rule_ctx *c, int16_t out[3])
{
    const ow_hy_world *w = c->w;
    const ow_hy_laborer *l = c->l;
    const int32_t kind = l->target == 4 ? l->ang_target : l->target;
    const int32_t actor = l->target == 4 ? l->ang_actor : l->target_actor;
    const int16_t *ang = NULL;
    switch (kind) {
    case 1:
        ang = w->player_ang;
        break;
    case 3:
        return w->actor_ang != NULL && w->actor_ang(w->actor_user, actor, out);
    case 5:
        return w->unit_ang != NULL && w->unit_ang(w->unit_user, actor, out);
    default:
        break;
    }
    if (ang == NULL)
        return 0;
    memcpy(out, ang, 3 * sizeof *out);
    return 1;
}

/* Where the steering's +0x34 points (0x418238): the hunt's point, read
 * as it changes, a nav point, a target as it moves, or nowhere. */
const int32_t *hyr_steer_target(const ow_hy_rule_ctx *c)
{
    const ow_hy_world *w = c->w;
    switch (c->l->steer_target) {
    case 1u:
        return c->l->hunt_point;
    case 2u:
        return (c->l->steer_nav < w->nav_count && w->nav_pos != NULL) ? w->nav_pos[c->l->steer_nav]
                                                                      : NULL;
    case 3u:
        return hyr_target_pos_of(c, c->l->steer_tkind, c->l->steer_tidx, c->l->steer_tpos)
                   ? c->l->steer_tpos : NULL;
    default:
        return NULL;
    }
}

int32_t hyr_top(const ow_hy_actor *a)
{
    return (a->brain.count > 0) ? a->brain.state[0] : -1;
}

void hyr_take_player(ow_hy_rule_ctx *c)
{
    c->l->target = 1;
    if (c->w->target_kind != NULL)
        *c->w->target_kind = 2;
    if (c->w->target_index != NULL)
        *c->w->target_index = (int16_t)c->w->player_actor;
}

/* The player's squadmate rather than the player: when there is one, within
 * range, of another side, and nearer by the factor the caller tests. */
static int r_mate_first(ow_hy_rule_ctx *c, int64_t mate_mul, int64_t player_mul)
{
    const ow_hy_world *w = c->w;
    int32_t dm, dp;
    if (!w->has_mate || w->player_pos == NULL)
        return 0;
    dm = ow_proj_dist_approx(w->mate_pos, c->a->pos);
    if (dm > c->l->range)
        return 0;
    dp = ow_proj_dist_approx(c->a->pos, w->player_pos);
    if (player_mul * (int64_t)dp <= mate_mul * (int64_t)dm)
        return 0;
    if (w->mate_side == c->l->side)
        return 0;
    /* +0x158 keeps pointing at him, also when he dies, until the next choice */
    c->l->target = 3;
    c->l->target_actor = w->mate_actor;
    if (w->target_kind != NULL)
        *w->target_kind = 1;
    return 1;
}

/* 0x47D700 "get target from script" (110): the target of an Attack order */
int hyr_script_target(ow_hy_rule_ctx *c)
{
    const ow_hy_world *w = c->w;
    if (w->order.command != 3u)
        return 0;
    if (w->order.target > 0u) {
        c->l->target = 0;
        return 0;
    }
    if (!w->order_unit_is_player) {
        /* 0x47D833 tracks the squad pose and remembers its last live actor. */
        if (w->order_unit_pos) {
            c->l->target = 5;
            c->l->target_actor = w->order.nav[0];
            if (w->target_kind)
                *w->target_kind = 1;
            if (w->target_index)
                *w->target_index = w->order_actor;
            return 1;
        }
        c->l->target = 0;
        return 0;
    }
    if (!r_mate_first(c, 8, 2))
        hyr_take_player(c);
    return c->l->target != 0;
}

/* 0x47D91C "target the closest player" (100) */
static int r_closest_player(ow_hy_rule_ctx *c)
{
    const ow_hy_world *w = c->w;
    if (r_mate_first(c, 6, 4))
        return 1;
    if (w->player_pos != NULL &&
        ow_proj_dist_approx(w->player_pos, c->a->pos) <= c->l->range &&
        c->l->side != w->player_side) {
        hyr_take_player(c);
        return 1;
    }
    c->l->target = 0;
    return 0;
}

/* 0x47DA6C "target other stuff" (80): the squad's remembered unit */
static int r_other_stuff(ow_hy_rule_ctx *c)
{
    const ow_hy_world *w = c->w;
    int32_t p[3];
    if (w->target_kind != NULL && *w->target_kind == 1u && w->target_index != NULL) {
        const int32_t actor = *w->target_index;
        const int player = actor > 0 && actor == w->player_actor && w->player_pos != NULL;
        if (player)
            memcpy(p, w->player_pos, sizeof p);
        if ((player || (w->actor_pos != NULL && w->actor_pos(w->actor_user, actor, p))) &&
            ow_proj_dist_approx(p, c->a->pos) <= c->l->range) {
            c->l->target = player ? 1 : 3;
            c->l->target_actor = actor;
            return 1;
        }
    }
    c->l->target = 0;
    return 0;
}

/* 0x41C86C, "stay with captured target", the assassins' first targeting
 * rule (priority 0x78): while it holds the player, the player is the target. */
static int r_assassin_target(ow_hy_rule_ctx *c)
{
    if (!c->l->holding || c->l->captive != -1)
        return 0;
    hyr_take_player(c);
    return 1;
}

int hyr_aim_check(ow_hy_rule_ctx *c)
{
    int32_t t[3], d[3], dist, diff;
    int16_t ang[3];
    int k;
    if (!hyr_target_pos(c, t))
        return 1;
    for (k = 0; k < 3; k++)
        d[k] = hyr_wsub(t[k], c->a->pos[k]);
    dist = ow_proj_dist_approx(t, c->a->pos);
    ow_hy_vec3_to_angles(d, dist, ang);
    diff = (int32_t)ang[2] - (int32_t)c->a->ang[2];
    if (diff < 0)
        diff = -diff;
    diff = ow_hy_angle_wrap(diff);
    c->l->facing_target = (diff >= -227 && diff <= 227) ? 1 : 0;
    return 1;
}

/* ---- the order rules ---------------------------------------------------- */

static int r_is(const ow_hy_rule_ctx *c, uint8_t cmd) { return c->w->order.command == cmd; }

/* The end functions: once the order has changed, the actor's slot +0x2C
 * (0x448B94: behavior_clear_below_120) and the rule ends. */
static int r_end_if(ow_hy_rule_ctx *c, uint8_t cmd)
{
    if (c->w->order.command == cmd)
        return 0;
    ow_hy_behavior_clear_below_120(&c->a->brain);
    return 1;
}

#define HYR_ORDER(name, cmd)                                                      \
    int hyr_##name##_cond(ow_hy_rule_ctx *c) { return r_is(c, cmd); }             \
    int hyr_##name##_end(ow_hy_rule_ctx *c) { return r_end_if(c, cmd); }
HYR_ORDER(evade, 0u)   /* 0x47D2CC, 0x47D2EC */
HYR_ORDER(defend, 1u)  /* 0x47D31C, 0x47D33C */
HYR_ORDER(search, 2u)  /* 0x47D36C, 0x47D38C */
HYR_ORDER(attack, 3u)  /* 0x47D3BC, 0x47D3DC */
HYR_ORDER(hold, 5u)    /* 0x47D45C, 0x47D47C */
HYR_ORDER(freeze, 6u)  /* 0x47D54C, 0x47D56C */
HYR_ORDER(fire, 10u)   /* 0x47D6B0, 0x47D6D0 */
HYR_ORDER(hunt, 11u)   /* 0x47D4FC, 0x47D51C */
HYR_ORDER(flee, 12u)   /* 0x47D4AC, 0x47D4CC */

/* 0x47DDCC: Patrol & Defend's run */
static int r_pd_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const ow_hy_world *w = c->w;
    ow_hy_entry e;
    int32_t v[3], dir[3], local[3], m[9], p[3], aim[3], d[3], dist, spd, diff;
    int16_t ang[3];
    uint32_t r;
    int k, have_target;
    uint8_t nav;

    l->f168 = 0;
    ow_hy_steer_reset(&l->steer);
    l->en184 = 0;
    l->en180 = 0;
    l->en17c = 1;

    /* the route: the nav of this step, the next step once within its radius */
    nav = w->order.nav[(uint8_t)l->route_step < 13u ? (uint8_t)l->route_step : 12u];
    if (nav < w->nav_count && w->nav_pos != NULL) {
        for (k = 0; k < 3; k++)
            l->nav_pos[k] = w->nav_pos[nav][k];
    }
    p[0] = a->pos[0];
    p[1] = a->pos[1];
    p[2] = l->nav_pos[2];
    if (ow_proj_dist_approx(p, l->nav_pos) <
        ((nav < w->nav_count && w->nav_radius != NULL) ? w->nav_radius[nav] : 0)) {
        l->route_step = (int8_t)(l->route_step + 1);
        if ((int32_t)l->route_step >= (int32_t)w->order.len)
            l->route_step = 0;
    }

    r = hyr_rand(c);
    if ((int32_t)(r % 0x400u) < 0x100)
        (void)hyr_aim_check(c);

    /* drive toward the nav, in the body's frame */
    for (k = 0; k < 3; k++)
        v[k] = hyr_wsub(l->nav_pos[k], a->pos[k]);
    ow_hy_vec3_normalize(v, dir);
    spd = ((int32_t)(int16_t)w->dt_ticks * (19 * l->speed)) / 100;
    for (k = 0; k < 3; k++)
        v[k] = hyr_wmul(dir[k], spd) >> 12;
    ow_col_angles_to_matrix(a->ang, m);
    ow_col_mat3_mul_vec(m, v, local);
    ow_hy_entry_clear(&e);
    for (k = 0; k < 3; k++)
        e.vel[k] = local[k];
    e.rate = 0x3C;
    r = hyr_rand(c);
    ow_hy_behavior_push_replace(&a->brain, 0, 0x69, (int32_t)(r % 0x1000u), &e);

    /* turn toward the target within 0xC80, else the nav */
    have_target = hyr_target_pos(c, aim) && ow_proj_dist_approx(aim, a->pos) <= 0xC80;
    if (!have_target) {
        for (k = 0; k < 3; k++)
            aim[k] = l->nav_pos[k];
    }
    for (k = 0; k < 3; k++)
        d[k] = hyr_wsub(aim[k], a->pos[k]);
    dist = ow_proj_dist_approx(aim, a->pos);
    ow_hy_vec3_to_angles(d, dist, ang);
    ow_body_angles_wrap_i16(ang);
    ow_body_angles_wrap_i16(a->ang);
    ow_hy_entry_clear(&e);
    e.ang[0] = a->ang[0];
    e.ang[1] = a->ang[1];
    e.ang[2] = ang[2];
    diff = (int32_t)ang[2] - (int32_t)a->ang[2];
    if (diff < 0)
        diff = -diff;
    diff = ow_hy_angle_wrap(diff);
    e.turn_rate = l->turn_rate;
    if (diff <= -227 || diff >= 227)
        ow_hy_behavior_push(&a->brain, 7, 0x69, 0x1E, &e);
    return 1;
}

int32_t hyr_dt(const ow_hy_world *w)
{
    int32_t dt = (int32_t)(int16_t)w->dt_ticks;
    return (dt != 0) ? dt : 1;
}

int32_t hyr_drive(const ow_hy_world *w, int32_t speed)
{
    return ((int32_t)(int16_t)w->dt_ticks * (19 * speed)) / 100;
}

int32_t hyr_yaw_to(const ow_hy_actor *a, const int32_t p[3], int16_t *yaw)
{
    int32_t d[3];
    int16_t ang[3];
    int k;
    for (k = 0; k < 3; k++)
        d[k] = hyr_wsub(p[k], a->pos[k]);
    ow_hy_vec3_to_angles(d, ow_proj_dist_approx(p, a->pos), ang);
    *yaw = ang[2];
    return ow_hy_angle_wrap((int32_t)ang[2] - (int32_t)a->ang[2]);
}

void hyr_go(ow_hy_rule_ctx *c, int32_t most, int32_t turn_speed, int32_t speed)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const int16_t *h = ow_hy_steer_heading(&l->steer, a->pos); /* vtable +8 */
    const int32_t top = hyr_top(a);
    ow_hy_entry e;
    int32_t diff;
    ow_hy_entry_clear(&e);
    e.ang[0] = h[0];
    e.ang[2] = h[2];
    e.turn_rate = l->turn_rate;
    e.vel[1] = hyr_drive(c->w, turn_speed);
    e.rate = 0xA;
    diff = ow_hy_angle_wrap((int32_t)e.ang[2] - (int32_t)a->ang[2]);
    if (top != 7 && top != 8) {
        if (diff < -most || diff > most)
            ow_hy_behavior_push(&a->brain, 7, 0x69, 0x32, &e);
        else if (diff != 0)
            ow_hy_behavior_push(&a->brain, 8, 0x69, 0x32, &e);
    }
    ow_hy_entry_clear(&e);
    e.vel[1] = hyr_drive(c->w, speed);
    e.rate = 0xA;
    ow_hy_behavior_push(&a->brain, 0, 0x64, 0x3C, &e);
}

/* Hold's walk (0x445446 and 0x445960, the defenders' 0x425377 and 0x4259B4,
 * the assassins' 0x41A906 and 0x41AED8) to the nav point, or to the post at
 * +0x1AC: the steering is pointed there and the actor turns to its heading
 * (stop-turn past 0x38, else drive-turn) unless already turning, and drives
 * on at 19 * (+0x1C8) * ticks / 100. Without a heading the defenders and
 * the assassins stand (0x4253F3, 0x425A37, 0x41A982, 0x41AF5B). */
static void r_hold_walk(ow_hy_rule_ctx *c, uint8_t steer_target, uint8_t nav)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const ow_hy_world *w = c->w;
    ow_hy_entry e;
    const int16_t *h;
    int32_t diff, top;

    l->steer.active = 1;               /* 0x4180BC */
    l->steer_target = steer_target;    /* 0x418238: 1 the post, 2 the nav record */
    if (steer_target == 2u)
        l->steer_nav = nav;
    ow_hy_steer_set_mode(&l->steer, 0);
    l->f168 = 1;
    l->en180 = 1;
    h = ow_hy_steer_heading(&l->steer, a->pos);
    ow_hy_entry_clear(&e);
    if ((l->mortar || l->assassin) && h[0] == -1 && h[2] == -1) {
        e.rate = 0x3C;
        ow_hy_behavior_push(&a->brain, 1, l->assassin ? 0x78 : 0x69, 0x14, &e);
        return;
    }
    e.ang[0] = h[0];
    e.ang[1] = 0;
    e.ang[2] = h[2];
    e.turn_rate = l->turn_rate;
    e.vel[1] = hyr_drive(w, l->turn_speed);
    e.rate = 0xA;
    diff = ow_hy_angle_wrap((int32_t)e.ang[2] - (int32_t)a->ang[2]);
    top = hyr_top(a);
    if (l->steer.state != 2 && top != 1 && !(l->assassin && (top == 10 || top == 11)))
        ow_hy_behavior_clear_below_120(&a->brain);
    top = hyr_top(a);
    if (top != 7 && top != 8) {
        if (diff < -0x38 || diff > 0x38)
            ow_hy_behavior_push(&a->brain, 7, 0x69, 0x32, &e);
        else if (diff != 0)
            ow_hy_behavior_push(&a->brain, 8, 0x69, 0x32, &e);
    }
    ow_hy_entry_clear(&e);
    e.vel[1] = hyr_drive(w, l->drive_speed);
    e.rate = 0xA;
    ow_hy_behavior_push(&a->brain, 0, 0x64, 0x3C, &e);
}

/* Where a Hold ends up facing its target: at the current location, inside
 * the point's radius with the target inside too, or on a post. */
enum { R_HOLD_HERE, R_HOLD_INSIDE, R_HOLD_POST };

/* Half the time the aim check, then a stand (state 1, or the idle state 9)
 * once the target is within 0xE3 of the heading, else a turn on the spot
 * (state 7). Each class draws its own times and turn rates. */
static void r_hold_face(ow_hy_rule_ctx *c, const int32_t t[3], int where)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    ow_hy_entry e;
    int32_t diff;
    int16_t yaw;

    if (hyr_rand(c) & 1u)
        (void)hyr_aim_check(c);
    diff = hyr_yaw_to(a, t, &yaw);
    ow_hy_entry_clear(&e);
    if (diff <= 0xE3 && diff >= -0xE3) {
        int current_idle = l->assassin && where == R_HOLD_HERE;
        int idle = current_idle && (hyr_rand(c) % 0x400u) < 0x40u;
        int32_t prio = (where == R_HOLD_POST || (l->mortar && where == R_HOLD_INSIDE)) ? 0x69 : 0x64;
        e.rate = current_idle ? 0x12 : 0xA;
        if (current_idle)
            e.duration = idle ? 0x17 : 0x18;
        if (l->mortar) {
            /* 0x425278, 0x4256E8 and 0x425CC8. Duration precedes the idle choice. */
            e.duration = 28 + (int32_t)(hyr_rand(c) & 1u) * 28;
            idle = (hyr_rand(c) & 1023u) <= 64u;
        }
        ow_hy_behavior_push(&a->brain, idle ? 9 : 1, prio, 0x14, &e);
    } else {
        e.ang[0] = a->ang[0];
        e.ang[1] = a->ang[1];
        e.ang[2] = yaw;
        e.turn_rate = l->turn_rate;
        if (l->assassin || l->mortar) {
            int quick = where == R_HOLD_HERE || (l->assassin && where == R_HOLD_POST);
            uint32_t spread = !quick ? 3u : l->mortar ? 10u : 5u;
            int32_t degrees = (quick ? 15 : 5) + (int32_t)(hyr_rand(c) % spread);
            e.turn_rate = (degrees << 12) / 0x168;
        }
        ow_hy_behavior_push(&a->brain, 7, where == R_HOLD_POST ? 0x69 : 0x64, 0xA, &e);
    }
}

/* Hold at a point with the target in range but outside the point's radius
 * (0x445784, the defenders' 0x4257C1, the assassins' 0x41ACFC). The actor
 * guards the point from a post on the target's side of it: three quarters
 * of the radius out, up to 89 degrees to either side of the target's
 * bearing. Standing on its post (+0x1E8 is 1) it draws another one on the
 * tick after the target has come to be 0x400 or more round the point from
 * it (+0x1FC). */
static void r_hold_guard(ow_hy_rule_ctx *c, uint8_t nav, const int32_t t[3])
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const int32_t *np = c->w->nav_pos[nav];
    int32_t to[3], diff;
    int16_t bearing[3], mine[3];
    int k;

    for (k = 0; k < 3; k++)
        to[k] = hyr_wsub(t[k], np[k]);
    ow_hy_vec3_to_angles(to, ow_proj_dist_approx(np, t), bearing);
    for (k = 0; k < 3; k++)
        to[k] = hyr_wsub(a->pos[k], np[k]);
    ow_hy_vec3_to_angles(to, ow_proj_dist_approx(np, a->pos), mine);
    diff = ow_hy_angle_wrap((int32_t)bearing[2] - (int32_t)mine[2]);
    if (l->new_post && l->hunt_kind == 1) {
        int32_t deg = (int32_t)((hyr_rand(c) % 90u) << 12) / 360;
        int32_t side = hyr_sign(c);
        int32_t mat[9], out[3], local[3] = {0, 0, 0};
        int16_t ang[3];
        ang[0] = a->ang[0];
        ang[1] = a->ang[1];
        ang[2] = (int16_t)(uint16_t)((uint32_t)(int32_t)bearing[2] + (uint32_t)(side * deg));
        local[1] = (int32_t)(((uint32_t)c->w->nav_deviation[nav] * 3u) >> 2);
        ow_col_angles_to_matrix(ang, mat);
        ow_col_mat3_mul_vec_t(mat, local, out);
        for (k = 0; k < 3; k++)
            l->hunt_point[k] = hyr_wadd(np[k], out[k]);
        l->hunt_kind = 0;
        ow_hy_behavior_clear_below_120(&a->brain);
    }
    l->new_post = (diff >= 0x400 || diff <= -0x400) && l->hunt_kind == 1;
    if (l->mortar && (hyr_rand(c) & 1u)) /* 0x425982, before it knows where it is */
        (void)hyr_aim_check(c);
    if (ow_proj_dist_approx(a->pos, l->hunt_point) >= 0x140) {
        l->hunt_kind = 0;
        r_hold_walk(c, 1u, 0u);
        return;
    }
    l->hunt_kind = 1;
    ow_hy_steer_reset(&l->steer);
    l->f168 = 0;
    l->en180 = 0;
    r_hold_face(c, t, R_HOLD_POST);
}

/* Hold (laborer 0x44523C, defenders 0x4250F4, walking assassin 0x41A680).
 * For the current location (target type 5) the actor turns to face a target
 * within its range and stands once it faces it, with its other rules off.
 * Holding at a point (any other target type) it walks there while beyond
 * the point's deviation radius. Inside, without a target in range, it
 * stands; with one inside the radius too it faces it on the spot; with one
 * outside it guards the point from a post (r_hold_guard). Only the current
 * location's branch turns the +0x184 rule off: a squad that was hunting
 * goes on hunting while it holds a point.
 * The record of the order that follows Hold is read once more this way, as
 * Hold's end only comes after its run, so the steering can already track
 * the new route when Hold's end clears the old behavior stack. */
static int r_hold_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const ow_hy_world *w = c->w;
    int32_t t[3];
    uint32_t radius;
    uint8_t nav;
    int near_target;

    l->facing_target = 0;
    l->en17c = 1;
    near_target = hyr_target_pos(c, t) && ow_proj_dist_approx(t, a->pos) <= l->range;
    if (w->order.target == 5u) {
        l->f168 = 0;
        ow_hy_steer_reset(&l->steer);
        l->en184 = 0;
        l->en180 = 0;
        if (near_target)
            r_hold_face(c, t, R_HOLD_HERE);
        return 1;
    }
    nav = w->order.nav[0];
    if (nav >= w->nav_count || w->nav_pos == NULL || w->nav_deviation == NULL)
        return 1;
    radius = (uint32_t)w->nav_deviation[nav];
    if ((uint32_t)ow_proj_dist_approx(a->pos, w->nav_pos[nav]) > radius) {
        r_hold_walk(c, 2u, nav);
    } else if (!near_target) {
        /* 0x445647, 0x4255C4: the stand goes above a drive and leaves the
         * steering and the other rules alone */
        ow_hy_entry e;
        ow_hy_entry_clear(&e);
        e.rate = 0xA;
        ow_hy_behavior_push(&a->brain, 1, 0x69, 0x14, &e);
    } else if ((uint32_t)ow_proj_dist_approx(t, w->nav_pos[nav]) <= radius) {
        ow_hy_steer_reset(&l->steer);
        l->f168 = 0;
        l->en180 = 0;
        r_hold_face(c, t, R_HOLD_INSIDE);
    } else {
        r_hold_guard(c, nav, t);
    }
    return 1;
}

/* 0x42423C, the defenders' order 6. They stand where they are for one to
 * six rounds of the pose, and one time in 64 take the idle state 9 for one
 * or two. The mortar (1030) stands in state 11, the others in state 1. The
 * other rules keep whatever the last order left them. */
static int r_freeze_run(ow_hy_rule_ctx *c)
{
    int mortar = c->l->type == 1030;
    int state = mortar ? 11 : 1;
    ow_hy_entry e;
    ow_hy_entry_clear(&e);
    e.rate = 0xA;
    if ((hyr_rand(c) % 0x400u) < 0x10u) {
        state = 9;
        e.duration = 28 + 28 * (int32_t)(hyr_rand(c) % 2u);
    } else {
        int32_t pose = mortar ? 33 : 28;
        e.duration = pose + pose * (int32_t)(hyr_rand(c) % 6u);
    }
    ow_hy_behavior_push(&c->a->brain, state, 0x64, 0xA, &e);
    return 1;
}

/* 0x47DB20: Patrol & Evade's run. No targeting: the laborer walks its
 * route, turning toward the nav (stop-turn past 0x38, else drive-turn)
 * unless it is already turning, and always driving forward. */
int hyr_evade_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const ow_hy_world *w = c->w;
    ow_hy_entry e;
    int32_t p[3], d[3], dist, diff, top;
    int16_t ang[3];
    uint8_t nav;
    int k;

    l->f168 = 0;
    ow_hy_steer_reset(&l->steer);
    l->en184 = 0;
    l->en180 = 0;
    l->facing_target = 0;

    nav = w->order.nav[(uint8_t)l->route_step < 13u ? (uint8_t)l->route_step : 12u];
    if (nav < w->nav_count && w->nav_pos != NULL) {
        for (k = 0; k < 3; k++)
            l->nav_pos[k] = w->nav_pos[nav][k];
    }
    p[0] = a->pos[0];
    p[1] = a->pos[1];
    p[2] = l->nav_pos[2];
    if (ow_proj_dist_approx(p, l->nav_pos) <
        ((nav < w->nav_count && w->nav_radius != NULL) ? w->nav_radius[nav] : 0)) {
        l->route_step = (int8_t)(l->route_step + 1);
        if ((int32_t)l->route_step >= (int32_t)w->order.len)
            l->route_step = 0;
    }

    for (k = 0; k < 3; k++)
        d[k] = hyr_wsub(l->nav_pos[k], a->pos[k]);
    dist = ow_proj_dist_approx(l->nav_pos, a->pos);
    ow_hy_vec3_to_angles(d, dist, ang);
    ow_body_angles_wrap_i16(ang);
    ow_body_angles_wrap_i16(a->ang);
    ow_hy_entry_clear(&e);
    e.ang[0] = a->ang[0];
    e.ang[1] = a->ang[1];
    e.ang[2] = ang[2];
    e.turn_rate = l->turn_rate;
    e.vel[1] = ((int32_t)(int16_t)w->dt_ticks * (19 * l->turn_speed)) / 100;
    e.rate = 0xA;
    diff = (int32_t)ang[2] - (int32_t)a->ang[2];
    if (diff < 0)
        diff = -diff;
    diff = ow_hy_angle_wrap(diff);
    top = (a->brain.count > 0) ? a->brain.state[0] : -1;
    if (top != 7 && top != 8) {
        if (diff < -0x38 || diff > 0x38)
            ow_hy_behavior_push(&a->brain, 7, 0x69, 0x32, &e);
        else if (diff != 0)
            ow_hy_behavior_push(&a->brain, 8, 0x69, 0x32, &e);
    }
    ow_hy_entry_clear(&e);
    e.vel[1] = ((int32_t)(int16_t)w->dt_ticks * (19 * l->speed)) / 100;
    e.rate = 0xA;
    ow_hy_behavior_push(&a->brain, 0, 0x64, 0x3C, &e);
    return 1;
}

/* ---- Hunt --------------------------------------------------------------- */

/* A turn toward yaw on the spot (state 7) */
static void r_turn_entry(const ow_hy_rule_ctx *c, int16_t yaw, ow_hy_entry *e)
{
    ow_hy_entry_clear(e);
    e->ang[0] = c->a->ang[0];
    e->ang[1] = c->a->ang[1];
    e->ang[2] = yaw;
    e->turn_rate = c->l->turn_rate;
}

/* 0x47E8DC: Flee's run. It clears +0x19C and turns the targeting, the
 * steering and the cliff rule on. With a target it points the steering at
 * it in mode 3 (0x418238 takes +0x158's pointer, so the steering follows
 * the target that was +0x158 then); without one it wanders (mode 1) and the
 * steering keeps what it pointed at. Unless already turning it turns to
 * the steering's heading (state 7 past 0x38, else state 8), then drives,
 * both at +0x1C8. */
int hyr_flee_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;

    l->facing_target = 0;
    l->en17c = 1;
    l->steer.active = 1;
    l->en180 = 1;
    if (l->target == 0)
        ow_hy_steer_set_mode(&l->steer, 1);
    else
        hyr_steer_at_target(c, l->target, l->target_actor, 3);
    hyr_go(c, 0x38, l->drive_speed, l->drive_speed);
    return 1;
}

/* 0x47ECE0: Hunt's run, and 0x47EAD0: Attack's, the same code but for the
 * speed it drives at (+0x1BC for Hunt, +0x1C0 for Attack). With a target the
 * "hunt" rule (+0x184) takes over; without one the laborer wanders with the
 * steering (mode 1), turning to its heading and driving on. */
static int r_wander_run(ow_hy_rule_ctx *c, int32_t speed)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3];

    l->en17c = 1;
    if (hyr_target_pos(c, t)) {
        l->f168 = 1;
        l->en184 = 1;
        l->en180 = 1;
        return 1;
    }
    l->f168 = 1;
    l->en180 = 1;
    l->en184 = 0;
    l->steer.active = 1;                        /* 0x4180BC */
    ow_hy_steer_set_mode(&l->steer, 1);
    hyr_go(c, 0xE3, l->turn_speed, speed);
    return 1;
}

static int r_hunt_run(ow_hy_rule_ctx *c) { return r_wander_run(c, c->l->turn_speed); }
int hyr_attack_run(ow_hy_rule_ctx *c) { return r_wander_run(c, c->l->speed); }

/* 0x445CBC, 0x41B2A4 and 0x4243E0: choose a hunt by target, range and sight.
 * The classes share the range checks and the point and duration math. */
static int r_hunt184_cond(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const ow_hy_world *w = c->w;
    int32_t t[3], d, radius, ang, k;

    if (!hyr_target_pos(c, t))
        return 0;
    ow_hy_behavior_clear_below_120(&a->brain);
    d = ow_proj_dist_approx(a->pos, t);
    if (d > hyr_wadd(l->range, 0xC80)) {
        l->hunt_kind = 0;
        ow_hy_steer_reset(&l->steer);
        l->en180 = 0;
        l->f168 = 0;
        return 1;
    }
    l->steer.active = 1;
    l->en180 = 1;
    l->f168 = 1;
    if (w->target_kind == NULL || *w->target_kind != 2u) {
        l->hunt_kind = (l->assassin || l->mortar) ? 5 : 3;
        return 1;
    }
    if ((l->assassin || l->mortar) && l->hp <= l->max_hp / 3) {
        l->hunt_kind = 4;
        return 1;
    }
    if (d > hyr_wadd(l->close_range, 0x640) || l->sight == 0) {
        l->hunt_kind = 1;
        return 1;
    }
    if (l->mortar && l->magazine != l->capacity) { /* 0x4244E6 */
        l->hunt_kind = 6;
        return 1;
    }
    /* 0x41B40A: the assassin can chase directly. Only a flank rolls a
     * radius and two angles. Both decisions roll a duration. */
    if (l->assassin) {
        if (hyr_rand(c) % 0x400u <= 0x100u) {
            l->hunt_kind = 2;
            l->hunt_frames = 0;
            l->hunt_wait = ((int32_t)(hyr_rand(c) % 100u) + 100) / hyr_dt(w);
            return 1;
        }
        radius = ((int32_t)(hyr_rand(c) % 100u) << 5) + 300;
        l->hunt_kind = 3;
    } else {
        radius = ((int32_t)(hyr_rand(c) % 0x14u) << 5) + 0x64;
        l->hunt_kind = l->mortar ? 3 : 2;
    }
    for (k = 0; k < 3; k++)
        l->hunt_seen_at[k] = t[k];
    ang = (int32_t)(hyr_rand(c) % 0x1000u);
    l->hunt_point[0] = hyr_wadd(t[0], hyr_wmul(radius, ow_col_cos_4c5230(ang)) / 1024);
    ang = (int32_t)(hyr_rand(c) % 0x1000u);
    l->hunt_point[1] = hyr_wadd(t[1], hyr_wmul(radius, ow_col_cos_4c5230(ang)) / 1024);
    l->hunt_frames = 0;
    l->hunt_point[2] = t[2];
    if (l->mortar)
        l->hunt_wait = ((int32_t)(hyr_rand(c) % 500u) + 500) / hyr_dt(w);
    else
        l->hunt_wait = ((int32_t)(hyr_rand(c) % 100u) + 100) / hyr_dt(w);
    return 1;
}

void hyr_steer_at_hunt_point(ow_hy_rule_ctx *c)
{
    c->l->steer_target = 1;
    ow_hy_steer_set_mode(&c->l->steer, 0);
}

void hyr_steer_at_target(ow_hy_rule_ctx *c, int32_t kind, int32_t actor, int8_t mode)
{
    c->l->steer_target = 3;
    c->l->steer_tkind = kind;
    c->l->steer_tidx = actor;
    ow_hy_steer_set_mode(&c->l->steer, mode);
}

/* 0x41C32D and 0x424D33: use the previous probe's heading. A blocked probe keeps
 * the old turn on the stack. A clear one allows a new turn each tick. */
static void r_hunt_drive(ow_hy_rule_ctx *c, int32_t speed)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const int16_t *h = ow_hy_steer_heading(&l->steer, a->pos);
    ow_hy_entry e;
    int32_t diff, top, forward;
    int32_t threshold = l->mortar ? 0xE3 : 0xAA;

    ow_hy_entry_clear(&e);
    if (h[0] == -1 && h[2] == -1) {
        e.rate = 0x3C;
        ow_hy_behavior_push(&a->brain, 1, l->mortar ? 0x69 : 0x78, 0x14, &e);
        return;
    }
    forward = hyr_drive(c->w, !l->mortar && l->steer.state ? l->turn_speed : speed);
    e.ang[0] = h[0];
    e.ang[2] = h[2];
    e.turn_rate = l->turn_rate;
    e.vel[1] = forward;
    e.rate = 0xA;
    diff = ow_hy_angle_wrap((int32_t)h[2] - (int32_t)a->ang[2]);
    top = hyr_top(a);
    if (l->steer.state != 2 && (l->mortar || (top != 11 && top != 10)) && top != 1)
        ow_hy_behavior_clear_below_120(&a->brain);
    top = hyr_top(a);
    if (top != 7 && top != 8 && (l->mortar || (top != 11 && top != 10))) {
        if (diff < -threshold || diff > threshold)
            ow_hy_behavior_push(&a->brain, 7, 0x69, 0x32, &e);
        else if (diff != 0)
            ow_hy_behavior_push(&a->brain, 8, 0x69, 0x32, &e);
    }
    ow_hy_entry_clear(&e);
    e.vel[1] = forward;
    e.rate = 0xA;
    ow_hy_behavior_push(&a->brain, 0, 0x64, 0x3C, &e);
}

/* 0x41C0F3, 0x41BDF8, 0x424879 and 0x424AE1: at the flank point or near another unit. */
static void r_hunt_face(ow_hy_rule_ctx *c, const int32_t t[3], int flank)
{
    ow_hy_entry e;
    int16_t yaw;
    int32_t diff = hyr_yaw_to(c->a, t, &yaw);
    if (diff < -0xE3 || diff > 0xE3) {
        r_turn_entry(c, yaw, &e);
        if (!flank)
            e.turn_rate = ((15 + (int32_t)(hyr_rand(c) % 5u)) << 12) / 360;
        ow_hy_behavior_push(&c->a->brain, 7, 0x69, 0xA, &e);
    } else {
        int idle = hyr_rand(c) % 0x400u < (flank ? 0x40u : 0x20u);
        ow_hy_entry_clear(&e);
        e.rate = !flank && idle ? 0xA : 0x12;
        e.duration = flank ? (idle ? 23 : 24) : 28 + 28 * (int32_t)(hyr_rand(c) & 1u);
        ow_hy_behavior_push(&c->a->brain, idle ? 9 : 1, 0x69,
                            flank ? 0x14 : (idle ? 0xA : 0x1E), &e);
    }
}

/* The original looks at whom the squad is after at that moment, not at whom
 * the assassin holds: when the squad has turned to a marine meanwhile, it
 * takes the grip from actor +0x214, which only that kind of grab sets, and the
 * player stays held for the rest of the mission. Here he is let go. */
void ow_hy_assassin_release(ow_hy_laborer *l, ow_hy_captive *p)
{
    if (l == NULL || !l->holding)
        return;
    if (p != NULL)
        p->held = 0; /* 0x46E4AC */
    l->holding = 0;
}

/* 0x41B74A to 0x41BCEB, each tick of the direct chase. The assassin seizes
 * the player once it is within reach (its height * 32 + 0xA0), unless
 * something already has it or its jetpack is on. That stops the player,
 * hurts it for 3 and makes it cry out; the assassin draws a point 0x640 to
 * 0x640 + 49 * 32 ahead of itself, 25 to 39 degrees up, and how long it
 * will hold on. From then on it carries the player toward that point, with
 * its velocities held at 0, and lets go when it gets within 0xA0 of it, the
 * time is up or the jetpack comes on. t is the player's actor, which the
 * player's own tick brings along; the grab moves the body.
 * The original has the same for a captured unit (squad +0xDA of 1), but the
 * test at 0x41B7A0 only lets a player through. */
static void r_grab(ow_hy_rule_ctx *c, const int32_t t[3])
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    ow_hy_captive *p = c->w->captive;
    const int player = c->w->target_kind != NULL && *c->w->target_kind == 2u;
    int k;

    if (p == NULL)
        return;
    if (!p->jet && player && !p->held && !l->holding &&
        ow_proj_dist_approx(t, a->pos) <= (int32_t)a->height * 32 + 0xA0) {
        int32_t local[3] = {0, 0, 0}, out[3], mat[9];
        int16_t ang[3];
        ow_hy_entry e;
        int dead = 0;
        p->held = 1; /* 0x46E46C */
        for (k = 0; k < 3; k++)
            p->vel[k] = p->ang_vel[k] = 0;
        l->holding = 1;
        local[1] = 0x640 + (int32_t)(hyr_rand(c) % 50u) * 32;
        ang[0] = (int16_t)(a->ang[0] - (int32_t)((hyr_rand(c) % 15u + 25u) << 12) / 360);
        ang[1] = 0;
        ang[2] = a->ang[2];
        ow_col_angles_to_matrix(ang, mat);
        ow_col_mat3_mul_vec_t(mat, local, out);
        for (k = 0; k < 3; k++)
            l->hold_point[k] = hyr_wadd(a->pos[k], out[k]);
        l->hold_frames = 0;
        l->hold_limit = ((int32_t)(hyr_rand(c) % 50u) + 50) / hyr_dt(c->w);
        if (p->hurt != NULL)
            dead = p->hurt(p->user, 3, 3);
        if (dead) {
            if (p->sound != NULL)
                p->sound(p->user, 0xF);
        } else {
            int second = (hyr_rand(c) & 3u) > 1u;
            if (p->sound != NULL) {
                p->sound(p->user, p->female ? (second ? 0x30 : 0x32) : (second ? 0x31 : 0x33));
                p->sound(p->user, 0x73);
            }
        }
        ow_hy_behavior_clear_below_120(&a->brain);
        ow_hy_entry_clear(&e);
        e.rate = 0xA;
        if (hyr_rand(c) & 1u) {
            e.duration = l->hold_limit * 2;
            ow_hy_behavior_push(&a->brain, 9, 0x69, 0xA, &e);
        } else {
            e.duration = l->hold_limit * 2;
            ow_hy_behavior_push(&a->brain, 1, 0x69, 0x1E, &e);
        }
    }
    if (!l->holding)
        return;
    if (!player || !p->held || p->jet || ow_proj_dist_approx(p->pos, l->hold_point) <= 0xA0 ||
        l->hold_limit <= l->hold_frames) {
        ow_hy_assassin_release(l, p);
        return;
    }
    for (k = 0; k < 3; k++) {
        p->vel[k] = p->ang_vel[k] = 0;
        p->pos[k] = ow_body_approach_i32(p->pos[k], l->hold_point[k], 10, c->scale);
    }
    l->hold_frames++;
}

/* 0x41B59C: the hunt's steering and aim, and in the direct chase the grab */
static int r_assassin_hunt_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    int32_t t[3], d, speed = l->turn_speed;
    uint32_t mask = 3u;
    ow_hy_entry e;
    int drive = 1;
    if (!hyr_target_pos(c, t))
        return 0;
    l->facing_target = 0;
    d = ow_proj_dist_approx(a->pos, t);
    switch (l->hunt_kind) {
    case 0:
        ow_hy_entry_clear(&e);
        e.rate = 0xA;
        ow_hy_behavior_push(&a->brain, 1, 0x64, 0x14, &e);
        return 1;
    case 1:
    case 2:
        memcpy(l->hunt_point, t, sizeof t);
        hyr_steer_at_hunt_point(c);
        if (l->hunt_kind == 2) {
            speed = l->drive_speed;
            l->hunt_frames++;
        }
        break;
    case 3:
        mask = 1u;
        if (ow_proj_dist_approx(a->pos, l->hunt_point) > 0x3C0)
            hyr_steer_at_hunt_point(c);
        else {
            r_hunt_face(c, t, 1);
            drive = 0;
        }
        l->hunt_frames++;
        break;
    case 4:
        if (!l->sight && d > l->range / 2) {
            ow_hy_entry_clear(&e);
            e.rate = 0xA;
            ow_hy_behavior_push(&a->brain, 1, 0x64, 0x14, &e);
            drive = 0;
        } else {
            hyr_steer_at_target(c, l->target, l->target_actor, 3);
            speed = l->drive_speed;
        }
        if ((!l->sight || d >= l->range / 2) && l->hp < l->max_hp) {
            int32_t dt = hyr_dt(c->w);
            if (dt > 0 && c->w->frame_count % (uint32_t)(200 / dt + 1) == 0u)
                l->hp++;
        }
        break;
    case 5:
        mask = 1u;
        if (d < 0x640 && l->sight) {
            r_hunt_face(c, t, 0);
            drive = 0;
        } else {
            memcpy(l->hunt_point, t, sizeof t);
            hyr_steer_at_hunt_point(c);
        }
        break;
    default:
        return 0;
    }
    if ((hyr_rand(c) & mask) != 0u)
        (void)hyr_aim_check(c);
    if (l->hunt_kind == 2)
        r_grab(c, t);
    if (drive)
        r_hunt_drive(c, speed);
    return 1;
}

/* 0x41C58C. The timeout is strict: the last frame still runs, and a player
 * in its grip keeps the chase going past it. Without a target, falling
 * (unless it retreats) or hurt to a third of its health it lets go. */
static int r_assassin_hunt_end(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    const ow_hy_actor *a = c->a;
    int32_t t[3];
    int player = c->w->target_kind != NULL && *c->w->target_kind == 2u;
    if (!hyr_target_pos(c, t) || (a->falling && l->hunt_kind != 4) ||
        (l->hunt_kind >= 1 && l->hunt_kind <= 3 && l->hp <= l->max_hp / 3)) {
        ow_hy_assassin_release(l, c->w->captive);
        return 1;
    }
    switch (l->hunt_kind) {
    case 0:
        return ow_proj_dist_approx(a->pos, t) <= hyr_wsub(l->range, 0xC80);
    case 1:
        return !player || (ow_proj_dist_approx(a->pos, t) <= hyr_wsub(l->close_range, 0x640) && l->sight);
    case 2:
        return !l->holding && (!player || l->hunt_wait < l->hunt_frames);
    case 3:
        return !player || l->hunt_wait < l->hunt_frames || l->damaged ||
               ow_proj_dist_approx(t, l->hunt_seen_at) >= 0x672 ||
               (!l->sight && ow_proj_dist_approx(a->pos, l->hunt_point) <= 0x280);
    case 4:
        return l->hp >= 3 * (int64_t)l->max_hp / 4;
    case 5:
        return player;
    default:
        return 1;
    }
}

/* 0x424690. A mortar with a visible player faces it in place. With
 * sight lost it drives to the point saved when its hunt began. */
static int r_mortar_hunt_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3];
    int drive = 1;
    if (!hyr_target_pos(c, t))
        return 0;
    l->facing_target = 0;
    switch (l->hunt_kind) {
    case 1:
        memcpy(l->hunt_point, t, sizeof t);
        hyr_steer_at_hunt_point(c);
        if ((hyr_rand(c) & 3u) != 0u)
            (void)hyr_aim_check(c);
        break;
    case 3:
        if (l->sight) {
            r_hunt_face(c, t, 0);
            drive = 0;
        } else {
            hyr_steer_at_hunt_point(c);
        }
        (void)hyr_aim_check(c);
        break;
    case 4:
    case 6:
        hyr_steer_at_target(c, l->target, l->target_actor, l->hunt_kind == 4 ? 3 : 2);
        if (l->hunt_kind == 4 && (hyr_rand(c) & 1u))
            (void)hyr_aim_check(c);
        break;
    case 5:
        if (l->sight && ow_proj_dist_approx(c->a->pos, t) < 0x640) {
            r_hunt_face(c, t, 0);
            drive = 0;
        } else {
            memcpy(l->hunt_point, t, sizeof t);
            hyr_steer_at_hunt_point(c);
        }
        if (hyr_rand(c) & 1u)
            (void)hyr_aim_check(c);
        break;
    default: {
        ow_hy_entry e;
        ow_hy_entry_clear(&e);
        e.rate = 10;
        ow_hy_behavior_push(&c->a->brain, 1, 100, 20, &e);
        return 1;
    }
    }
    if (drive)
        r_hunt_drive(c, l->drive_speed);
    return 1;
}

/* 0x424EC8. Kind 3 stores a wait but checks the clip and target
 * displacement here. Expiring it on the walking assassin timer is wrong. */
static int r_mortar_hunt_end(ow_hy_rule_ctx *c)
{
    const ow_hy_laborer *l = c->l;
    int32_t t[3];
    int player = c->w->target_kind && *c->w->target_kind == 2u;
    if (!hyr_target_pos(c, t) || (c->a->falling && l->hunt_kind != 4))
        return 1;
    if (l->hunt_kind != 0 && l->hunt_kind != 4 && l->hunt_kind != 5 && l->hp < l->max_hp / 3)
        return 1;
    switch (l->hunt_kind) {
    case 0:
        return ow_proj_dist_approx(c->a->pos, t) <= hyr_wsub(l->range, 0xC80);
    case 1:
        return !player || (ow_proj_dist_approx(c->a->pos, t) <= hyr_wsub(l->close_range, 0x640) && l->sight);
    case 3:
        return !player || ow_proj_dist_approx(t, l->hunt_seen_at) >= 0x672 ||
               (!l->sight && ow_proj_dist_approx(c->a->pos, l->hunt_point) <= 0x280) ||
               l->magazine == 0;
    case 4:
        return l->hp >= 3 * (int64_t)l->max_hp / 4;
    case 5:
        return player;
    case 6:
        return l->magazine == l->capacity;
    default:
        return 1;
    }
}

/* 0x445EE8: the hunt rule's run */
static int r_hunt184_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const ow_hy_world *w = c->w;
    ow_hy_entry e;
    int32_t t[3], d, diff, k;
    int16_t yaw;
    int drive = 0;

    if (!hyr_target_pos(c, t))
        return 0;
    l->facing_target = 0;
    switch (l->hunt_kind) {
    case 0:
        /* out of range: stand */
        ow_hy_entry_clear(&e);
        e.rate = 0xA;
        ow_hy_behavior_push(&a->brain, 1, 0x64, 0x14, &e);
        break;
    case 1:
        /* the player far or unseen: steer for it */
        for (k = 0; k < 3; k++)
            l->hunt_point[k] = t[k];
        hyr_steer_at_hunt_point(c);
        if ((hyr_rand(c) & 3u) != 0u)
            (void)hyr_aim_check(c);
        drive = 1;
        break;
    case 2:
        /* the player close and seen: steer to the point, then face it */
        if (ow_proj_dist_approx(l->hunt_point, a->pos) > 0x280) {
            hyr_steer_at_hunt_point(c);
            if ((hyr_rand(c) & 3u) != 0u)
                (void)hyr_aim_check(c);
            drive = 1;
        } else {
            diff = hyr_yaw_to(a, t, &yaw);
            if (diff >= -0xE3 && diff <= 0xE3) {
                ow_hy_entry_clear(&e);
                e.rate = 0xA;
                ow_hy_behavior_push(&a->brain, 1, 0x69, 0x14, &e);
            } else {
                r_turn_entry(c, yaw, &e);
                ow_hy_behavior_push(&a->brain, 7, 0x69, 0xA, &e);
            }
            if ((hyr_rand(c) & 1u) != 0u)
                (void)hyr_aim_check(c);
        }
        l->hunt_frames++;
        break;
    case 3:
        /* a unit: face it when close and seen, else steer for it */
        d = ow_proj_dist_approx(a->pos, t);
        if (d < 0x640 && l->sight != 0) {
            diff = hyr_yaw_to(a, t, &yaw);
            if (diff >= -0xE3 && diff <= 0xE3) {
                if ((int32_t)(hyr_rand(c) % 0x400u) < 0x20) {
                    ow_hy_entry_clear(&e);
                    e.rate = 0xA;
                    e.duration = (int32_t)(hyr_rand(c) & 1u) * 28 + 0x1C;
                    ow_hy_behavior_push(&a->brain, 9, 0x69, 0xA, &e);
                } else {
                    ow_hy_entry_clear(&e);
                    e.rate = 0x12;
                    e.duration = (int32_t)(hyr_rand(c) % 2u) * 28 + 0x1C;
                    ow_hy_behavior_push(&a->brain, 1, 0x69, 0x1E, &e);
                }
            } else {
                r_turn_entry(c, yaw, &e);
                ow_hy_behavior_push(&a->brain, 7, 0x69, 0xA, &e);
            }
        } else {
            for (k = 0; k < 3; k++)
                l->hunt_point[k] = t[k];
            hyr_steer_at_hunt_point(c);
            drive = 1;
        }
        if ((hyr_rand(c) & 1u) != 0u)
            (void)hyr_aim_check(c);
        break;
    default:
        ow_hy_entry_clear(&e);
        e.rate = 0xA;
        ow_hy_behavior_push(&a->brain, 1, 0x64, 0x14, &e);
        break;
    }

    if (drive) {
        /* drive toward the steering's point (its last clear probe's end),
         * facing the target when it is seen within close range, else the
         * point */
        int32_t v[3], n[3], m[9], local[3] = {0, 0, 0}, dv[3], dist, spd;
        int16_t ang[3];
        const int32_t *aim;
        for (k = 0; k < 3; k++)
            l->nav_pos[k] = l->steer.point[k];
        if (l->nav_pos[0] != -1 && l->nav_pos[1] != -1) {
            for (k = 0; k < 3; k++)
                v[k] = hyr_wsub(l->nav_pos[k], a->pos[k]);
            ow_hy_vec3_normalize(v, n);
            spd = (hyr_wmul(19, l->drive_speed) * (int32_t)(int16_t)w->dt_ticks) / 100;
            for (k = 0; k < 3; k++)
                v[k] = hyr_wmul(n[k], spd) >> 12;
            ow_col_angles_to_matrix(a->ang, m);
            ow_col_mat3_mul_vec(m, v, local);
        }
        aim = (l->sight != 0 && ow_proj_dist_approx(t, a->pos) <= l->close_range) ? t : l->nav_pos;
        for (k = 0; k < 3; k++)
            dv[k] = hyr_wsub(aim[k], a->pos[k]);
        dist = ow_proj_dist_approx(aim, a->pos);
        ow_hy_vec3_to_angles(dv, dist, ang);
        ow_body_angles_wrap_i16(ang);
        ow_body_angles_wrap_i16(a->ang);
        ow_hy_entry_clear(&e);
        e.ang[0] = a->ang[0];
        e.ang[1] = a->ang[1];
        e.ang[2] = ang[2];
        diff = ow_hy_angle_wrap((int32_t)ang[2] - (int32_t)a->ang[2]);
        e.turn_rate = l->turn_rate;
        e.vel[0] = local[0];
        e.vel[1] = local[1];
        e.vel[2] = 0;
        e.rate = 0x3C;
        if (diff <= -0xE3 || diff >= 0xE3)
            ow_hy_behavior_push(&a->brain, 7, 0x69, 0x1E, &e);
        else if (diff != 0)
            ow_hy_behavior_push(&a->brain, 8, 0x69, 0x1E, &e);
        else
            ow_hy_behavior_push_replace(&a->brain, 0, 0x64, (int32_t)(hyr_rand(c) % 0x1000u), &e);
    }
    if ((hyr_rand(c) & 1u) != 0u)
        (void)hyr_aim_check(c);
    return 1;
}

/* 0x47E140: Search & Destroy's run. It sets +0x168, turns the targeting,
 * the cliff rule and the steering on, and clears +0x19C. A target that has
 * the laborer threatened turns the +0x184 rule on (the hunt, for the
 * laborer) and that is all. Otherwise it walks its route with the
 * steering: the nav at its step, which it passes once within the nav's
 * radius on the ground plane, turning to the steering's heading (state 7
 * past 0x38, else state 8) unless already turning, and driving on. */
static int r_sd_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    const ow_hy_actor *a = c->a;
    const ow_hy_world *w = c->w;
    int32_t p[3];
    uint8_t nav, step;

    l->f168 = 1;
    l->facing_target = 0;
    l->en180 = 1;
    l->en17c = 1;
    l->steer.active = 1;
    if (l->target != 0 && l->threatened == 1) {
        l->en184 = 1;
        return 1;
    }
    step = (uint8_t)l->route_step;
    nav = w->order.nav[step < 13u ? step : 12u];
    if (w->nav_pos == NULL || nav >= w->nav_count) {
        /* nav_point_get (0x4843A8) reads past the mission's points for a
         * bad index; the port has no point there */
        return 1;
    }
    p[0] = a->pos[0];
    p[1] = a->pos[1];
    p[2] = w->nav_pos[nav][2];
    if (ow_proj_dist_approx(p, w->nav_pos[nav]) <
        ((w->nav_radius != NULL) ? w->nav_radius[nav] : 0)) {
        l->route_step = (int8_t)(l->route_step + 1);
        if ((int32_t)l->route_step >= (int32_t)w->order.len)
            l->route_step = 0;
    }
    l->steer_target = 2; /* the nav at the step it came in with */
    l->steer_nav = nav;
    ow_hy_steer_set_mode(&l->steer, 0);
    hyr_go(c, 0x38, l->turn_speed, l->drive_speed);
    return 1;
}

/* 0x47EEF0: Fire On's run. The targeting, the cliff rule and the hunt go
 * off, and the order's nav point becomes the target (+0x158). The laborer
 * turns on the spot until it faces the point exactly; facing it, it stands
 * (state 1), or one time in two takes state 9, for 28 or 56 frames. Then
 * it checks its aim. */
static int r_fire_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const ow_hy_world *w = c->w;
    ow_hy_entry e;
    int32_t t[3], diff, r;
    int16_t yaw;
    uint8_t nav;

    l->en17c = 0;
    l->en180 = 0;
    l->en184 = 0;
    l->f168 = 1;
    nav = w->order.nav[0];
    if (w->nav_pos == NULL || nav >= w->nav_count) {
        /* nav_point_get (0x4843A8) reads past the mission's points for a
         * bad index; the port has no point there */
        l->target = 0;
        return 1;
    }
    l->target = 4;
    l->target_actor = nav;
    (void)hyr_target_pos(c, t);
    diff = hyr_yaw_to(a, t, &yaw);
    if (diff != 0) {
        r_turn_entry(c, yaw, &e);
        ow_hy_behavior_push(&a->brain, 7, 0x64, 0xA, &e);
    } else {
        r = (int32_t)(hyr_rand(c) % 0x400u);
        ow_hy_entry_clear(&e);
        e.rate = 0xA;
        e.duration = (int32_t)(hyr_rand(c) % 2u) * 28 + 0x1C;
        ow_hy_behavior_push(&a->brain, (r > 0x200) ? 9 : 1, 0x64, 0xA, &e);
    }
    (void)hyr_aim_check(c);
    return 1;
}

/* 0x4466EC: the hunt rule's end */
static int r_hunt184_end(ow_hy_rule_ctx *c)
{
    const ow_hy_laborer *l = c->l;
    const ow_hy_actor *a = c->a;
    const ow_hy_world *w = c->w;
    int32_t t[3];
    int player = (w->target_kind != NULL && *w->target_kind == 2u);

    if (!hyr_target_pos(c, t) || a->falling)
        return 1;
    if (l->damaged && l->hunt_kind != 3u)
        return 1;
    switch (l->hunt_kind) {
    case 0:
        return ow_proj_dist_approx(a->pos, t) <= hyr_wsub(l->range, 0xC80);
    case 1:
        if (!player)
            return 1;
        return ow_proj_dist_approx(a->pos, t) <= hyr_wsub(l->close_range, 0x640) && l->sight != 0;
    case 2:
        if (!player || l->hunt_wait < l->hunt_frames)
            return 1;
        if (ow_proj_dist_approx(t, l->hunt_seen_at) >= 0x672)
            return 1;
        if (ow_proj_dist_approx(a->pos, l->hunt_point) > 0x280)
            return 0;
        return l->sight == 0;
    case 3:
        return player;
    default:
        return 1;
    }
}

/* 0x47F1BC "avoid the cliff edge" (+0x180, priority 100): while falling,
 * back up, turn round and drive on, unless it has fallen for long */
static int r_avoid_cliff(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    ow_hy_entry e;
    int32_t spd;

    if (!a->falling)
        return 0;
    ow_hy_behavior_clear_below_120(&a->brain);
    a->body.mode = 0;
    if (a->fell_long)
        return 1;
    spd = hyr_drive(c->w, l->turn_speed);
    ow_hy_entry_clear(&e);
    e.vel[1] = -spd;
    e.rate = 0x3C;
    ow_hy_behavior_push(&a->brain, 0, 0x78, 0x14, &e);
    ow_hy_entry_clear(&e);
    e.ang[0] = a->ang[0];
    e.ang[1] = a->ang[1];
    e.ang[2] = (int16_t)(uint16_t)((uint16_t)a->ang[2] + 0x800u);
    e.turn_rate = l->turn_rate;
    ow_hy_behavior_push(&a->brain, 7, 0x78, 0x14, &e);
    ow_hy_entry_clear(&e);
    e.vel[1] = spd;
    e.rate = 6;
    ow_hy_behavior_push(&a->brain, 0, 0x78, 0x46, &e);
    return 1;
}

/* ---- setup and tick ----------------------------------------------------- */

void ow_hy_arm(ow_hy_laborer *l, int primary, int secondary)
{
    const ow_weapon_spec *first = ow_weapon_get(primary), *second = ow_weapon_get(secondary);
    if (first != NULL) {
        l->primary = (uint8_t)first->id;
        l->magazine = l->capacity = first->max_ammo;
    }
    if (second != NULL) {
        l->second.weapon = (uint8_t)second->id;
        l->second.magazine = l->second.capacity = second->max_ammo;
    }
}

void hyr_targeting(ow_hy_laborer *l, const char *name, ow_hy_rule_fn first)
{
    memset(&l->targeting, 0, sizeof l->targeting);
    (void)ow_hy_prio_add(&l->targeting, name, first, 0x6E);
    (void)ow_hy_prio_add(&l->targeting, "target the closest player", r_closest_player, 0x64);
    (void)ow_hy_prio_add(&l->targeting, "target other stuff", r_other_stuff, 0x50);
}

void hyr_common_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals, int32_t side, int32_t hp, int32_t type)
{
    memset(l, 0, sizeof *l);
    l->type = type;
    if (vals != NULL) {
        l->turn_speed = vals->f1bc;
        l->speed = vals->f1c0;
        l->leap_speed = vals->f1c4;
        l->drive_speed = vals->f1c8;
        l->turn_rate = vals->f1cc;
        l->phase = vals->f1d0;
        l->growl_timer = vals->f1f4;
        l->growl_sound = vals->f1f8;
    }
    l->side = side;
    l->hp = l->max_hp = hp;
    l->last_hp = 0x19; /* the setups' over hydran_setup's 0xC */
    l->hunt_kind = 1;
    l->new_post = 1;
    l->en178 = 1;
    hyr_targeting(l, "get target from script", hyr_script_target);
    (void)ow_hy_prio_add(&l->p180, "avoid the cliff edge", r_avoid_cliff, 0x64);
}

void hyr_ground_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals, int32_t side, int32_t hp,
                     int32_t type, ow_hy_rule_fn hold, int fires)
{
    hyr_common_init(l, vals, side, hp, type);
    (void)ow_hy_order_add(&l->orders, "patrol and evade", hyr_evade_cond, hyr_evade_run, hyr_evade_end);
    (void)ow_hy_order_add(&l->orders, "patrol and defend", hyr_defend_cond, r_pd_run, hyr_defend_end);
    (void)ow_hy_order_add(&l->orders, "search and destroy", hyr_search_cond, r_sd_run, hyr_search_end);
    (void)ow_hy_order_add(&l->orders, "hold", hyr_hold_cond, hold, hyr_hold_end);
    (void)ow_hy_order_add(&l->orders, "flee", hyr_flee_cond, hyr_flee_run, hyr_flee_end);
    (void)ow_hy_order_add(&l->orders, "attack", hyr_attack_cond, hyr_attack_run, hyr_attack_end);
    (void)ow_hy_order_add(&l->orders, "hunt", hyr_hunt_cond, r_hunt_run, hyr_hunt_end);
    if (fires)
        (void)ow_hy_order_add(&l->orders, "fire", hyr_fire_cond, r_fire_run, hyr_fire_end);
}

void ow_hy_laborer_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                        int32_t side, int32_t hp)
{
    if (l == NULL)
        return;
    hyr_ground_init(l, vals, side, hp, 1020, r_hold_run, 1);
    l->is_laborer = 1;
    l->primary = 20;
    l->magazine = l->capacity = 12;
    l->growl_sound = 30;
    l->range = 0x7D00;
    l->close_range = 0x1900;
    ow_hy_steer_init(&l->steer, 0x80); /* hydran_setup's 0x60, then laborer_setup's */
    (void)ow_hy_order_add(&l->o184, "hunt", r_hunt184_cond, r_hunt184_run, r_hunt184_end);
}

/* defender_mortar_setup (0x423910), which the setups of the missile and the
 * small defender (0x451CD0, 0x451D30) call before their own changes. */
void ow_hy_defender_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                         int32_t side, int32_t hp, int32_t type)
{
    hyr_ground_init(l, vals, side, hp, type, r_hold_run, 1);
    l->mortar = 1;
    /* The 1090 missile slot is selected from the mission at build time. */
    if (type != 1090)
        ow_hy_arm(l, type == 1030 ? 27 : 22, -1);
    l->range = 0x7D00;
    l->close_range = 0x5780;
    ow_hy_steer_init(&l->steer, type == 1110 ? 128 : 224);
    l->steer.probe = l->steer.probe_base = 640;
    (void)ow_hy_order_add(&l->o184, "fixed attack", r_hunt184_cond, r_mortar_hunt_run, r_mortar_hunt_end);
    (void)ow_hy_order_add(&l->orders, "freeze", hyr_freeze_cond, r_freeze_run, hyr_freeze_end);
}

void ow_hy_assassin_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                         int32_t side, int32_t hp)
{
    if (l == NULL)
        return;
    hyr_ground_init(l, vals, side, hp, 1070, r_hold_run, 1);
    l->range = 0x7D00;
    l->close_range = 0x5780;
    l->assassin = 1;
    l->captive = -1;
    ow_hy_steer_init(&l->steer, 0xA0);
    l->steer.probe = l->steer.probe_base = 0x780; /* 0x418228 */
    (void)ow_hy_prio_add(&l->targeting, "the assassin's target", r_assassin_target, 0x78);
    (void)ow_hy_order_add(&l->o184, "the assassin's hunt", r_hunt184_cond,
                          r_assassin_hunt_run, r_assassin_hunt_end);
}

/* His update leaves something on the stack, and a marine who comes after him
 * may divide a step by that (ow_marine_common). What it is goes by how deep
 * the routine of his class lies there. First it is the radar's (0x4722FC):
 * for most the address behind a call. Then a look at his target puts a word
 * of its own there (0x4C922B, 0x4C9239, 0x4C9549), 1 or, if something is in
 * the way, 0, which comes to the same. A sound does so too (0x4D1448). */
enum { LEAVES_RADAR, LEAVES_LOOK, LEAVES_SOUND };

static void r_leaves(const ow_hy_rule_ctx *c, int what)
{
    const int32_t type = c->l->type, address = OW_MARINE_LEFT_ADDRESS;
    if (type == 1070 || type == 1080 || type == 1210)
        c->w->left = what == LEAVES_RADAR ? c->a->pos[1] : what == LEAVES_LOOK ? address : 1;
    else if (type != 1000 && type != 1230)
        c->w->left = what == LEAVES_LOOK ? 1 : address;
    else if (what != LEAVES_SOUND)
        c->w->left = what == LEAVES_RADAR ? 0 : address;
}

/* hydran_actor_tick from 0x44893D, every fifth frame (the frame counter
 * plus +0x1D0): a target within 0x7D00 that the world does not hide (a ray
 * from the actor to 0xA0 above the target) is seen; seen within 0x280, or
 * within range and within 0x200 of the heading, or seen just after damage,
 * it posts "unit is threatened" (event 1, unit, 1). Otherwise a threatened
 * laborer counts the looks since, and stops being threatened after 300. */
static void r_look(ow_hy_rule_ctx *c, ow_hy_world *w)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    int32_t t[3], to[3], d[3], dist, diff;
    int16_t ang[3];
    int id = 0, k;

    if ((w->frame_count + (uint32_t)l->phase) % 5u != 0u)
        return;
    if (!hyr_target_pos(c, t) || ow_proj_dist_approx(a->pos, t) > 0x7D00) {
        l->sees_target = 0;
        l->threatened = 0;
        l->threat_frames = 0;
        l->sight = 0;
        return;
    }
    to[0] = t[0];
    to[1] = t[1];
    to[2] = hyr_wadd(t[2], 0xA0);
    r_leaves(c, LEAVES_LOOK);
    if (w->ray_hit != NULL && w->ray_hit(w->ray_user, a->pos, to, &id) != 0) {
        if (l->threatened == 1)
            l->threat_frames++;
        l->sees_target = 0;
        l->sight = 0;
        l->target_in_cover = id >= 4000 && id < 5000; /* 0x448A04 */
    } else {
        l->sight = 1;
        l->sees_target = 1;
        for (k = 0; k < 3; k++)
            d[k] = hyr_wsub(t[k], a->pos[k]);
        dist = ow_proj_dist_approx(t, a->pos);
        ow_hy_vec3_to_angles(d, dist, ang);
        diff = ow_hy_angle_wrap((int32_t)ang[2] - (int32_t)a->ang[2]);
        if (l->damaged || dist <= 0x280 ||
            (dist <= l->range && diff >= -0x200 && diff <= 0x200)) {
            l->threat_frames = 0;
            l->threatened = 1;
            if (w->post_event != NULL)
                w->post_event(w, 1, w->unit_id, 1, 0, 0);
        } else if (l->threatened == 1) {
            l->threat_frames++;
        }
    }
    if (l->threat_frames > 300) {
        l->threatened = 0;
        l->threat_frames = 300;
    }
}

void hyr_guns_tick(ow_hy_rule_ctx *c, hyr_gun g[2])
{
    ow_hy_laborer *l = c->l;
    const hyr_gun both[2] = {
        {l->capacity ? ow_weapon_get(l->primary) : NULL, &l->magazine, &l->cooldown, &l->recharge, l->capacity},
        {l->second.capacity ? ow_weapon_get(l->second.weapon) : NULL,
         &l->second.magazine, &l->second.cooldown, &l->second.recharge, l->second.capacity}};
    int k;
    memcpy(g, both, sizeof both);
    for (k = 0; k < 2; k++)
        if (g[k].spec != NULL)
            ow_proj_weapon_cooldown_tick(g[k].cooldown, g[k].magazine, g[k].capacity,
                                         g[k].spec->regen_ticks, g[k].recharge, c->w->dt_ticks);
}

int hyr_gun_ready(const hyr_gun *g)
{
    return g->spec != NULL && *g->magazine > 0 && *g->cooldown < 1;
}

/* The assassins and the berzerkers, who have weapon slots of their own */
static int r_first_gun_first(const ow_hy_laborer *l)
{
    return l->assassin || l->type == 1150 || l->type == 1160;
}

/* Which slot the shot comes from. The assassins (0x41A12F) and the berzerkers
 * (0x44FCA3) use the first while it has rounds, then the second while that
 * has; the flyers (0x432F1B) draw one. The other ground Hydrans (0x447F42)
 * keep the one in use, and change one time in four when only the other could
 * fire. */
static void r_pick_gun(ow_hy_rule_ctx *c, const hyr_gun guns[2], int32_t dist)
{
    ow_hy_laborer *l = c->l;
    if (r_first_gun_first(l)) {
        if (*guns[0].magazine != 0)
            l->second_in_use = 0;
        else if (guns[1].spec != NULL && *guns[1].magazine != 0)
            l->second_in_use = 1;
    } else if (guns[1].spec == NULL) {
        l->second_in_use = 0;
    } else if (l->flyer) {
        l->second_in_use = (uint8_t)(hyr_rand(c) & 1u);
    } else {
        const hyr_gun *now = &guns[l->second_in_use], *other = &guns[!l->second_in_use];
        if ((!hyr_gun_ready(now) || dist > now->spec->range) &&
            hyr_gun_ready(other) && dist <= other->spec->range && (hyr_rand(c) & 3u) == 0u)
            l->second_in_use = !l->second_in_use;
    }
}

/* 0x453A81: a guided weapon flies at the squad's target when that is a unit,
 * else at the member's own. */
static void r_aim(const ow_hy_rule_ctx *c, ow_hy_shot *shot)
{
    const ow_hy_world *w = c->w;
    shot->target_kind = shot->target_actor = 0;
    if (!ow_proj_actor_aims(shot->weapon))
        return;
    shot->target_kind = c->l->target;
    shot->target_actor = c->l->target_actor;
    if (w->target_kind != NULL && *w->target_kind == 1u && w->target_index != NULL) {
        /* A squadmate for a target (0x47D9D7) leaves the index of the one
         * before it, so these shots go after that one, often the player. */
        shot->target_actor = *w->target_index;
        shot->target_kind = shot->target_actor > 0 && shot->target_actor == w->player_actor ? 1 : 3;
    }
}

void hyr_launch(ow_hy_rule_ctx *c, const hyr_gun *g, const int32_t muzzle[3],
                int32_t pitch, int32_t yaw, const int32_t to[3])
{
    ow_hy_laborer *l = c->l;
    ow_hy_shot *shot = &l->shot;
    int k;
    if (c->w->unarmed || !hyr_gun_ready(g))
        return;
    shot->weapon = g->spec->id;
    shot->ang[0] = (int16_t)pitch;
    shot->ang[1] = 0;
    shot->ang[2] = (int16_t)yaw;
    memcpy(shot->target, to, sizeof shot->target);
    r_aim(c, shot);
    memcpy(shot->from, c->a->pos, sizeof shot->from);
    if (c->a->has_model) { /* he has none when he has only just been called back */
        int32_t off[3];
        ow_col_mat3_mul_vec_t(c->a->model.mat, muzzle, off);
        for (k = 0; k < 3; k++)
            shot->from[k] = hyr_wadd(shot->from[k], off[k]);
    }
    /* 0x453AF5 adds the signal regardless of 0x4757BF's pool result. */
    l->shot_signal++;
    if (c->w->launch && !c->w->launch(c->w, shot))
        return;
    *g->recharge = 0;
    *g->cooldown = g->spec->cooldown_ticks;
    --*g->magazine;
}

void hyr_shoot(ow_hy_rule_ctx *c, const hyr_gun *g, const int32_t muzzle[3],
               int32_t pitch, int32_t yaw, const int32_t to[3])
{
    if (c->w->unarmed || !hyr_gun_ready(g))
        return;
    pitch += (int32_t)(hyr_rand(c) & 63u) - 32;
    yaw += (int32_t)(hyr_rand(c) & 127u) - 64;
    hyr_launch(c, g, muzzle, pitch, yaw, to);
}

void hyr_aim_angles(const int32_t from[3], const int32_t to[3], int32_t *pitch, int32_t *yaw)
{
    const int32_t flat[3] = {to[0], to[1], from[2]};
    *pitch = (4096 - ow_col_atan2_fixed(hyr_wsub(to[2], from[2]), ow_proj_dist_approx(flat, from))) & 4095;
    if (*pitch > 1024 && *pitch < 3072)
        *pitch = (1024 - *pitch + 4096) & 4095;
    *yaw = ow_col_atan2_fixed(hyr_wsub(to[0], from[0]), hyr_wsub(to[1], from[1])) & 4095;
}

/* The classes' vtable +0x24: 0x447EB4 for the ground Hydrans, 0x41A0A8 for
 * the assassins, 0x44FC1C for the berzerkers, 0x432EA8 for the flyers and
 * 0x4284DC for the dropship's turret. An actor that has its target in sight
 * and faces it fires on every other tick, by a roll that comes before the slot
 * and the range are looked at; the turret does without the roll. The ground
 * Hydrans on 0x447EB4 also fire at a destructible that hides the target.
 * Only a ready slot in range gets the two spread draws (0x4539A0). */
void ow_hy_fire_tick(ow_hy_rule_ctx *c)
{
    static const int32_t muzzle[3] = {0, 0, 96};
    ow_hy_laborer *l = c->l;
    hyr_gun guns[2];
    const hyr_gun *g = guns;
    int32_t to[3], dist, pitch, yaw;
    int k, turret = l->type == 5012;

    hyr_guns_tick(c, guns);
    if (turret)
        l->fire_request = l->hp > 1 && l->target && l->sight && !c->w->unarmed;
    else
        l->fire_request = l->hp > 0 && l->target && l->facing_target &&
                          (l->sight || (l->target_in_cover && !r_first_gun_first(l) && !l->flyer)) &&
                          !c->w->unarmed && !(hyr_rand(c) & 1u);
    if (!l->fire_request || !hyr_target_pos(c, to))
        return;
    dist = ow_proj_dist_approx(c->a->pos, to);
    if (!turret) {
        r_pick_gun(c, guns, dist);
        g = &guns[l->second_in_use];
    }
    if (!hyr_gun_ready(g))
        return;
    if (turret) {
        /* 0x42860A uses the signed, wrapping sum of squares. */
        uint32_t sum = 0;
        for (k = 0; k < 3; ++k) {
            uint32_t d = (uint32_t)to[k] - (uint32_t)c->a->pos[k];
            sum += d * d;
        }
        if ((int32_t)sum >= g->spec->range * g->spec->range) return;
    } else if (l->flyer ? dist > g->spec->range : dist >= g->spec->range) {
        return;
    }
    hyr_aim_angles(c->a->pos, to, &pitch, &yaw);
    hyr_shoot(c, g, muzzle, pitch, yaw, to);
}

static const int32_t *r_listener(const ow_hy_world *w)
{
    return w->listener_pos ? w->listener_pos : w->player_pos;
}

void hyr_voice(const ow_hy_rule_ctx *c, ow_hy_voice voice, int32_t id, const int32_t pos[3])
{
    if (c->w->sound != NULL)
        c->w->sound(c->w->sound_user, voice, id, pos);
}

void hyr_sound(const ow_hy_rule_ctx *c, int32_t id)
{
    r_leaves(c, LEAVES_SOUND);
    hyr_voice(c, OW_HY_HIS, id, c->a->pos);
}

void hyr_sounds_go(const ow_hy_rule_ctx *c, const uint8_t *ids, int count)
{
    int i;
    for (i = 0; i < count; i++) hyr_voice(c, OW_HY_GOES, ids[i], c->a->pos);
}

/* What the classes' ticks do after hydran_actor_tick: the music's cues, which
 * keep nothing that the simulation reads, and the growls. They come to the
 * dead as well, for as long as their squad has its models. */

int32_t hyr_listener_dist(const ow_hy_rule_ctx *c)
{
    if (c->l->hp < 1 || c->l->target == 0)
        return 0;
    return r_listener(c->w) != NULL ? ow_proj_dist_approx(r_listener(c->w), c->a->pos) : INT32_MAX;
}

/* 0x445093 */
static void r_laborer_growl(ow_hy_rule_ctx *c)
{
    static const uint8_t sounds[2] = {31, 30};
    ow_hy_laborer *l = c->l;
    if (!l->sight || hyr_listener_dist(c) >= l->close_range || l->hp < 1)
        return;
    if (l->growl_timer) {
        --l->growl_timer;
    } else {
        l->growl_sound = 30 + (int32_t)(hyr_rand(c) & 1u);
        hyr_sound(c, l->growl_sound);
        l->growl_timer = 7 + (int32_t)(hyr_rand(c) & 15u);
    }
    hyr_sounds_go(c, sounds, 2);
}

/* 0x423F6E. Each update draws the wait anew, for the dead and without a
 * target too, so what 0x42403A and 0x424041 draw for the next growl does not
 * last. The idle motion (5) has a sound of its own on its second frame. */
static void r_defender_growl(ow_hy_rule_ctx *c)
{
    static const uint8_t sounds[3] = {26, 24, 32};
    ow_hy_laborer *l = c->l;
    const int small = l->type == 1110;
    l->growl_timer = (int32_t)(hyr_rand(c) & 63u);
    if (l->sight && hyr_listener_dist(c) < l->close_range && l->hp > 0 && c->a->has_model) {
        if (l->growl_timer) {
            --l->growl_timer;
        } else {
            l->growl_sound = small ? 32 : l->growl_sound == 26 ? 24 : 26;
            hyr_sound(c, l->growl_sound);
            l->growl_timer = 70 + (int32_t)(hyr_rand(c) & 63u);
            l->growl_timer += (int32_t)(hyr_rand(c) & 63u);
        }
        hyr_sounds_go(c, small ? sounds + 2 : sounds, small ? 1 : 2);
    }
    if (c->a->motion.now != 5 || !l->sight) return;
    if (c->a->motion.frame == 1)
        hyr_sound(c, small ? 0x76 : 0x19);
    else
        hyr_voice(c, OW_HY_GOES, small ? 0x76 : 0x19, c->a->pos);
}

/* 0x41A2B6. On the idle motion (5) with the target in sight the assassins
 * take the next growl and draw the next wait, (rand() & 0x3F) + 0x50 frames,
 * at every update, but it is only heard on the second frame. Otherwise,
 * alive and closer to the listener than half its close range, or without a
 * target, one counts the wait down and growls when it runs out. */
static void r_assassin_growl(ow_hy_rule_ctx *c)
{
    static const uint8_t walking[3] = {12, 20, 106}, baby[3] = {14, 21, 106}, micro[3] = {21, 106, 13};
    ow_hy_laborer *l = c->l;
    const uint8_t *sounds = l->type == 1080 ? baby : l->type == 1210 ? micro : walking; /* 0x5279D0 */
    const int idle = c->a->motion.now == 5 && l->sight != 0, lives = l->hp >= 1 && c->a->has_model;
    const int near = !idle && lives && hyr_listener_dist(c) < l->close_range / 2;
    if (near && l->growl_timer != 0) {
        l->growl_timer--;
    } else if (idle || near) {
        l->growl_sound = (l->growl_sound < 2) ? l->growl_sound + 1 : 0;
        if (near || c->a->motion.frame == 1)
            hyr_sound(c, sounds[l->growl_sound]);
        else
            hyr_sounds_go(c, &sounds[l->growl_sound], 1);
        l->growl_timer = (int32_t)(hyr_rand(c) & 0x3Fu) + 0x50;
    }
    if (lives) hyr_sounds_go(c, sounds, 3);
}

static void r_growl(ow_hy_rule_ctx *c)
{
    if (c->l->is_laborer)
        r_laborer_growl(c);
    else if (c->l->mortar)
        r_defender_growl(c);
    else if (c->l->assassin)
        r_assassin_growl(c);
    else if (c->l->type == 1140)
        hyb_rail_car_tail(c);
    else
        hyg_tail(c);
}

/* Each set of four pieces shares the speeds to the sides, but each has its own upwards. */
int ow_hy_break(ow_hy_shatter pool[OW_HY_SHATTERS], const int32_t pos[3], int32_t up, int32_t life, uint32_t *seed)
{
    ow_hy_shatter *fx = pool;
    int i;
    while (fx < pool + OW_HY_SHATTERS && fx->life > 0) fx++;
    if (fx == pool + OW_HY_SHATTERS) return 0;
    memset(fx, 0, sizeof *fx);
    memcpy(fx->origin, pos, sizeof fx->origin);
    /* +8 starts at zero and is checked against that before increment. */
    fx->life = life + 2;
    for (i = 0; i < 8; i += 4) {
        const int32_t x = ow_unit_rand(seed) & 31, y = ow_unit_rand(seed) & 31;
        int j;
        for (j = 0; j < 4; ++j) {
            int32_t *v = fx->velocity[i + j];
            v[0] = (j & 2) ? -x : x;
            v[1] = (j & 1) ? -y : y;
            v[2] = up + (ow_unit_rand(seed) & 31);
        }
    }
    return (int)(fx - pool) + 1;
}

/* 0x453CAB uses the incoming Z, before the weapon and move slots. The flying
 * berzerker and the flying assassin (classes 12 and 5) stand on every floor.
 * Whoever was the last of his squad can be back at once, when a script calls
 * it back (ow_ua_revive): he goes on. */
int hyr_floor_death(ow_hy_rule_ctx *c)
{
    const ow_mis_bound *bottom = c->w->bottom;
    ow_hy_actor *a = c->a;
    int32_t floor_z;
    if (a->has_model && c->w->stands != NULL) c->w->stands(c->w->ray_user, a->model.pos);
    if (!bottom || !a->has_model) return 0;
    floor_z = hyr_wmul(bottom->value, 32);
    if (a->pos[2] >= floor_z) return 0;
    if (bottom->type != 2u || c->l->type == 1040 || c->l->type == 1060) {
        a->pos[2] = a->model.pos[2] = floor_z;
        return 0;
    }
    if (c->l->hp < 1)
        return 1; /* 0x453EBA: nobody dies twice */
    c->l->hp = 0;
    c->l->fire_request = 0;
    if (c->w->die != NULL)
        c->w->die(c->w->die_user);
    if (!ow_hy_queen_type(c->l->type)) /* what is left of her stays to be seen (0x476985) */
        a->model.dirty = 0;
    return c->l->hp < 1; /* 0x453D05 */
}

/* The end of the actor's own tick (0x453D5B, 0x453E16), before his class goes on */
void hyr_burns(ow_hy_rule_ctx *c)
{
    if (c->w->shows != NULL)
        c->w->shows(c->w->die_user);
    if (c->w->burns != NULL)
        c->w->burnt += c->w->burns(c->w);
}

void ow_hy_laborer_tick(ow_hy_laborer *l, ow_hy_actor *a, ow_hy_world *w,
                        uint32_t *seed, ow_hy_ground_fn ground, void *ground_user,
                        int32_t scale)
{
    ow_hy_rule_ctx c;
    uint32_t r;
    if (l == NULL || a == NULL || w == NULL || seed == NULL)
        return;
    c.l = l;
    c.a = a;
    c.w = w;
    c.seed = seed;
    c.scale = scale;
    l->shot_signal = l->fire_request = 0;
    if (l->hp < 1) { /* 0x448758; for a royal guard already 0x47834D */
        if (l->type != 1260)
            r_growl(&c);
        return;
    }
    /* hydran_actor_tick: +0x178, +0x17C, +0x184, +0x180 */
    if (l->en178)
        (void)ow_hy_order_tick(&l->orders, &c);
    if (l->en17c)
        (void)ow_hy_prio_tick(&l->targeting, &c);
    if (l->en184) {
        (void)ow_hy_prio_tick(&l->p184, &c);
        (void)ow_hy_order_tick(&l->o184, &c);
    }
    if (l->en180) {
        (void)ow_hy_prio_tick(&l->p180, &c);
        (void)ow_hy_order_tick(&l->o180, &c);
    }
    /* the steering object (+0x18C, vtable +0xC) */
    {
        ow_hy_steer_env env;
        memset(&env, 0, sizeof env);
        env.ray = w->probe;
        env.ray_user = w->probe_user;
        env.ground = ground;
        env.ground_user = ground_user;
        env.seed = seed;
        env.draws = &l->draws;
        env.dt_ticks = w->dt_ticks;
        ow_hy_steer_tick(&l->steer, a, hyr_steer_target(&c), &env);
    }
    a->body.ray_hit = w->ray_hit;
    a->body.ray_user = w->ray_user;
    a->body.seed = seed;
    if (!a->placed)
        ow_hy_brain_tick(a, scale);
    /* 0x453D47 -> 0x4481A8, then 0x453D51 -> 0x447EB4. */
    if (!hyr_floor_death(&c)) {
        if (l->type == 1140) {
            ow_hy_show(a); /* 0x47B554: it does not go by the ground */
            hyb_rail_car_fire(&c);
        } else {
            ow_hy_move(a, ground, ground_user, scale);
            /* 0x41A110 gates the assassin's roll on incoming sight and
             * current facing. The strict range check is at 0x41A26C. */
            ow_hy_fire_tick(&c);
        }
        hyr_burns(&c);
    }

    /* 0x4487CA tests for lost HP before drawing at 0x4487F9 */
    if (l->hp < l->last_hp) {
        int32_t limit = (l->last_hp - l->hp < 5) ? 0x200 : 0x380;
        l->last_hp = l->hp;
        r = hyr_rand(&c);
        l->damaged = ((int32_t)(r % 0x400u) < limit) ? 1 : 0;
    } else {
        l->damaged = 0;
    }
    if (!a->has_model)
        (void)hyr_rand(&c); /* 0x44891F: a number for the rays, else the visual's */
    r_leaves(&c, LEAVES_RADAR);
    r_look(&c, w);
    r_growl(&c);
}

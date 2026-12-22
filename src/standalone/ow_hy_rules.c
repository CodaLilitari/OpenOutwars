/* ow_hy_rules.c - the AI rules of the Hydran ground actors (see the header). */
#include "ow_hy_rules.h"

#include "ow_body_core.h"
#include "ow_combat.h"
#include "ow_collide.h"
#include "ow_fly_steer.h"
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

static int32_t r_wadd(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }
static int32_t r_wsub(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
static int32_t r_wmul(int32_t a, int32_t b) { return (int32_t)((uint32_t)a * (uint32_t)b); }

void ow_hy_vec3_normalize(const int32_t v[3], int32_t out[3])
{
    int32_t c = r_wadd(r_wadd(r_wmul(v[1], v[1]), r_wmul(v[0], v[0])), r_wmul(v[2], v[2]));
    uint32_t root = 0u, bit = 0x40000000u;
    int k;
    /* the bit-by-bit root with the original's signed compares */
    while (bit != 0u) {
        int32_t d = r_wsub(c, (int32_t)bit);
        if ((int64_t)c >= (int64_t)(int32_t)bit && (int64_t)d >= (int64_t)(int32_t)root) {
            c = r_wsub(d, (int32_t)root);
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
        out[k] = r_wsub((int32_t)((uint32_t)v[k] << 12), v[k]) / (int32_t)root;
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

static uint32_t r_rand(ow_hy_rule_ctx *c)
{
    c->l->draws++;
    return (uint32_t)ow_unit_rand(c->seed);
}

/* ---- the target --------------------------------------------------------- */

/* The position +0x158 points at, or 0 without a target. */
static int r_target_pos_of(const ow_hy_rule_ctx *c, int32_t kind, int32_t idx, int32_t out[3])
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
    case 2:
        if (!w->has_mate)
            return 0;
        for (k = 0; k < 3; k++)
            out[k] = w->mate_pos[k];
        return 1;
    case 3:
        return (w->actor_pos != NULL) ? w->actor_pos(w->actor_user, idx, out) : 0;
    case 5:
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

static int r_target_pos(const ow_hy_rule_ctx *c, int32_t out[3])
{
    return r_target_pos_of(c, c->l->target, c->l->target_actor, out);
}

/* Where the steering's +0x34 points (0x418238): the hunt's point, read
 * as it changes, a nav point, a target as it moves, or nowhere. */
static const int32_t *r_steer_target(const ow_hy_rule_ctx *c)
{
    const ow_hy_world *w = c->w;
    switch (c->l->steer_target) {
    case 1u:
        return c->l->hunt_point;
    case 2u:
        return (c->l->steer_nav < w->nav_count && w->nav_pos != NULL) ? w->nav_pos[c->l->steer_nav]
                                                                      : NULL;
    case 3u:
        return r_target_pos_of(c, c->l->steer_tkind, c->l->steer_tidx, c->l->steer_tpos)
                   ? c->l->steer_tpos : NULL;
    default:
        return NULL;
    }
}

/* The brain's top state, 0 when empty (0x417E74) */
static int32_t r_top(const ow_hy_actor *a)
{
    return (a->brain.count > 0) ? a->brain.state[0] : 0;
}

static void r_target_player(ow_hy_rule_ctx *c)
{
    c->l->target = 1;
    if (c->w->target_kind != NULL)
        *c->w->target_kind = 2;
    if (c->w->target_index != NULL)
        *c->w->target_index = c->w->player_index;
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
    c->l->target = 2;
    if (w->target_kind != NULL)
        *w->target_kind = 1;
    return 1;
}

/* 0x47D700 "get target from script" (110): the target of an Attack order */
static int r_script_target(ow_hy_rule_ctx *c)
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
        r_target_player(c);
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
        r_target_player(c);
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
    r_target_player(c);
    return 1;
}

/* 0x47F0F8: is the target within 227 (20 degrees) of the heading */
static int r_aim_check(ow_hy_rule_ctx *c)
{
    int32_t t[3], d[3], dist, diff;
    int16_t ang[3];
    int k;
    if (!r_target_pos(c, t))
        return 1;
    for (k = 0; k < 3; k++)
        d[k] = r_wsub(t[k], c->a->pos[k]);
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

#define R_ORDER(fname, cmd)                                                  \
    static int fname##_cond(ow_hy_rule_ctx *c) { return r_is(c, cmd); }      \
    static int fname##_end(ow_hy_rule_ctx *c) { return r_end_if(c, cmd); }
R_ORDER(r_pe, 0u)    /* 0x47D2CC, 0x47D2EC */
R_ORDER(r_pd, 1u)    /* 0x47D31C, 0x47D33C */
R_ORDER(r_sd, 2u)    /* 0x47D36C, 0x47D38C */
R_ORDER(r_att, 3u)   /* 0x47D3BC, 0x47D3DC */
R_ORDER(r_hold, 5u)  /* 0x47D45C, 0x47D47C */
R_ORDER(r_freeze, 6u) /* 0x47D54C, 0x47D56C */
R_ORDER(r_fire, 10u) /* 0x47D6B0, 0x47D6D0 */
R_ORDER(r_hunt, 11u) /* 0x47D4FC, 0x47D51C */
R_ORDER(r_flee, 12u) /* 0x47D4AC, 0x47D4CC */

/* The runs not ported yet */
static int r_not_ported(ow_hy_rule_ctx *c) { (void)c; return 1; }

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

    r = r_rand(c);
    if ((int32_t)(r % 0x400u) < 0x100)
        (void)r_aim_check(c);

    /* drive toward the nav, in the body's frame */
    for (k = 0; k < 3; k++)
        v[k] = r_wsub(l->nav_pos[k], a->pos[k]);
    ow_hy_vec3_normalize(v, dir);
    spd = ((int32_t)(int16_t)w->dt_ticks * (19 * l->speed)) / 100;
    for (k = 0; k < 3; k++)
        v[k] = r_wmul(dir[k], spd) >> 12;
    ow_col_angles_to_matrix(a->ang, m);
    ow_col_mat3_mul_vec(m, v, local);
    ow_hy_entry_clear(&e);
    for (k = 0; k < 3; k++)
        e.vel[k] = local[k];
    e.rate = 0x3C;
    r = r_rand(c);
    ow_hy_behavior_push_replace(&a->brain, 0, 0x69, (int32_t)(r % 0x1000u), &e);

    /* turn toward the target within 0xC80, else the nav */
    have_target = r_target_pos(c, aim) && ow_proj_dist_approx(aim, a->pos) <= 0xC80;
    if (!have_target) {
        for (k = 0; k < 3; k++)
            aim[k] = l->nav_pos[k];
    }
    for (k = 0; k < 3; k++)
        d[k] = r_wsub(aim[k], a->pos[k]);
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

/* The frame's ticks as the original divides by them (0x4CC53C, a short) */
static int32_t r_dt(const ow_hy_world *w)
{
    int32_t dt = (int32_t)(int16_t)w->dt_ticks;
    return (dt != 0) ? dt : 1;
}

/* 19 * speed * ticks / 100, the speed of the Hydran ground classes' drives */
static int32_t r_drive(const ow_hy_world *w, int32_t speed)
{
    return ((int32_t)(int16_t)w->dt_ticks * (19 * speed)) / 100;
}

/* The yaw from the actor to p, and how far it is off the actor's:
 * angle_wrap_i32 (0x4C63A4) of the difference, signed. */
static int32_t r_yaw_to(const ow_hy_actor *a, const int32_t p[3], int16_t *yaw)
{
    int32_t d[3];
    int16_t ang[3];
    int k;
    for (k = 0; k < 3; k++)
        d[k] = r_wsub(p[k], a->pos[k]);
    ow_hy_vec3_to_angles(d, ow_proj_dist_approx(p, a->pos), ang);
    *yaw = ang[2];
    return ow_hy_angle_wrap((int32_t)ang[2] - (int32_t)a->ang[2]);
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
    e.vel[1] = r_drive(w, l->turn_speed);
    e.rate = 0xA;
    diff = ow_hy_angle_wrap((int32_t)e.ang[2] - (int32_t)a->ang[2]);
    top = r_top(a);
    if (l->steer.state != 2 && top != 1 && !(l->assassin && (top == 10 || top == 11)))
        ow_hy_behavior_clear_below_120(&a->brain);
    top = r_top(a);
    if (top != 7 && top != 8) {
        if (diff < -0x38 || diff > 0x38)
            ow_hy_behavior_push(&a->brain, 7, 0x69, 0x32, &e);
        else if (diff != 0)
            ow_hy_behavior_push(&a->brain, 8, 0x69, 0x32, &e);
    }
    ow_hy_entry_clear(&e);
    e.vel[1] = r_drive(w, l->drive_speed);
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

    if (r_rand(c) & 1u)
        (void)r_aim_check(c);
    diff = r_yaw_to(a, t, &yaw);
    ow_hy_entry_clear(&e);
    if (diff <= 0xE3 && diff >= -0xE3) {
        int current_idle = l->assassin && where == R_HOLD_HERE;
        int idle = current_idle && (r_rand(c) % 0x400u) < 0x40u;
        int32_t prio = (where == R_HOLD_POST || (l->mortar && where == R_HOLD_INSIDE)) ? 0x69 : 0x64;
        e.rate = current_idle ? 0x12 : 0xA;
        if (current_idle)
            e.duration = idle ? 0x17 : 0x18;
        if (l->mortar) {
            /* 0x425278, 0x4256E8 and 0x425CC8. Duration precedes the idle choice. */
            e.duration = 28 + (int32_t)(r_rand(c) & 1u) * 28;
            idle = (r_rand(c) & 1023u) <= 64u;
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
            int32_t degrees = (quick ? 15 : 5) + (int32_t)(r_rand(c) % spread);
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
        to[k] = r_wsub(t[k], np[k]);
    ow_hy_vec3_to_angles(to, ow_proj_dist_approx(np, t), bearing);
    for (k = 0; k < 3; k++)
        to[k] = r_wsub(a->pos[k], np[k]);
    ow_hy_vec3_to_angles(to, ow_proj_dist_approx(np, a->pos), mine);
    diff = ow_hy_angle_wrap((int32_t)bearing[2] - (int32_t)mine[2]);
    if (l->new_post && l->hunt_kind == 1) {
        int32_t deg = (int32_t)((r_rand(c) % 90u) << 12) / 360;
        int32_t side = (r_rand(c) % 0x1000u) >= 0x800u ? 1 : -1; /* 0x410060 */
        int32_t mat[9], out[3], local[3] = {0, 0, 0};
        int16_t ang[3];
        ang[0] = a->ang[0];
        ang[1] = a->ang[1];
        ang[2] = (int16_t)(uint16_t)((uint32_t)(int32_t)bearing[2] + (uint32_t)(side * deg));
        local[1] = (int32_t)(((uint32_t)c->w->nav_deviation[nav] * 3u) >> 2);
        ow_col_angles_to_matrix(ang, mat);
        ow_col_mat3_mul_vec_t(mat, local, out);
        for (k = 0; k < 3; k++)
            l->hunt_point[k] = r_wadd(np[k], out[k]);
        l->hunt_kind = 0;
        ow_hy_behavior_clear_below_120(&a->brain);
    }
    l->new_post = (diff >= 0x400 || diff <= -0x400) && l->hunt_kind == 1;
    if (l->mortar && (r_rand(c) & 1u)) /* 0x425982, before it knows where it is */
        (void)r_aim_check(c);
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
    near_target = r_target_pos(c, t) && ow_proj_dist_approx(t, a->pos) <= l->range;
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
    if ((r_rand(c) % 0x400u) < 0x10u) {
        state = 9;
        e.duration = 28 + 28 * (int32_t)(r_rand(c) % 2u);
    } else {
        int32_t pose = mortar ? 33 : 28;
        e.duration = pose + pose * (int32_t)(r_rand(c) % 6u);
    }
    ow_hy_behavior_push(&c->a->brain, state, 0x64, 0xA, &e);
    return 1;
}

/* 0x47DB20: Patrol & Evade's run. No targeting: the laborer walks its
 * route, turning toward the nav (stop-turn past 0x38, else drive-turn)
 * unless it is already turning, and always driving forward. */
static int r_pe_run(ow_hy_rule_ctx *c)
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
        d[k] = r_wsub(l->nav_pos[k], a->pos[k]);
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
static int r_flee_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const ow_hy_world *w = c->w;
    ow_hy_entry e;
    const int16_t *h;
    int32_t diff, top;

    l->facing_target = 0;
    l->en17c = 1;
    l->steer.active = 1;
    l->en180 = 1;
    if (l->target == 0) {
        ow_hy_steer_set_mode(&l->steer, 1);
    } else {
        l->steer_target = 3;
        l->steer_tkind = l->target;
        l->steer_tidx = l->target_actor;
        ow_hy_steer_set_mode(&l->steer, 3);
    }
    h = ow_hy_steer_heading(&l->steer, a->pos); /* vtable +8 */
    ow_hy_entry_clear(&e);
    e.ang[0] = h[0];
    e.ang[1] = 0;
    e.ang[2] = h[2];
    e.turn_rate = l->turn_rate;
    e.vel[1] = r_drive(w, l->drive_speed);
    e.rate = 0xA;
    diff = ow_hy_angle_wrap((int32_t)e.ang[2] - (int32_t)a->ang[2]);
    top = r_top(a);
    if (top != 7 && top != 8) {
        if (diff < -0x38 || diff > 0x38)
            ow_hy_behavior_push(&a->brain, 7, 0x69, 0x32, &e);
        else if (diff != 0)
            ow_hy_behavior_push(&a->brain, 8, 0x69, 0x32, &e);
    }
    ow_hy_entry_clear(&e);
    e.vel[1] = r_drive(w, l->drive_speed);
    e.rate = 0xA;
    ow_hy_behavior_push(&a->brain, 0, 0x64, 0x3C, &e);
    return 1;
}

/* 0x47ECE0: Hunt's run, and 0x47EAD0: Attack's, the same code but for the
 * speed it drives at (+0x1BC for Hunt, +0x1C0 for Attack). With a target the
 * "hunt" rule (+0x184) takes over; without one the laborer wanders with the
 * steering (mode 1), turning to its heading and driving on. */
static int r_wander_run(ow_hy_rule_ctx *c, int32_t speed)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const ow_hy_world *w = c->w;
    ow_hy_entry e;
    const int16_t *h;
    int32_t t[3], diff, top;

    l->en17c = 1;
    if (r_target_pos(c, t)) {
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
    h = ow_hy_steer_heading(&l->steer, a->pos); /* vtable +8 */
    ow_hy_entry_clear(&e);
    e.ang[0] = h[0];
    e.ang[1] = 0;
    e.ang[2] = h[2];
    e.turn_rate = l->turn_rate;
    e.vel[1] = r_drive(w, l->turn_speed);
    e.rate = 0xA;
    diff = ow_hy_angle_wrap((int32_t)e.ang[2] - (int32_t)a->ang[2]);
    top = r_top(a);
    if (top != 7 && top != 8) {
        if (diff < -0xE3 || diff > 0xE3)
            ow_hy_behavior_push(&a->brain, 7, 0x69, 0x32, &e);
        else if (diff != 0)
            ow_hy_behavior_push(&a->brain, 8, 0x69, 0x32, &e);
    }
    ow_hy_entry_clear(&e);
    e.vel[1] = r_drive(w, speed);
    e.rate = 0xA;
    ow_hy_behavior_push(&a->brain, 0, 0x64, 0x3C, &e);
    return 1;
}

static int r_hunt_run(ow_hy_rule_ctx *c) { return r_wander_run(c, c->l->turn_speed); }
static int r_attack_run(ow_hy_rule_ctx *c) { return r_wander_run(c, c->l->speed); }

/* 0x445CBC, 0x41B2A4 and 0x4243E0: choose a hunt by target, range and sight.
 * The classes share the range checks and the point and duration math. */
static int r_hunt184_cond(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const ow_hy_world *w = c->w;
    int32_t t[3], d, radius, ang, k;

    if (!r_target_pos(c, t))
        return 0;
    ow_hy_behavior_clear_below_120(&a->brain);
    d = ow_proj_dist_approx(a->pos, t);
    if (d > r_wadd(l->range, 0xC80)) {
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
    if (d > r_wadd(l->close_range, 0x640) || l->sight == 0) {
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
        if (r_rand(c) % 0x400u <= 0x100u) {
            l->hunt_kind = 2;
            l->hunt_frames = 0;
            l->hunt_wait = ((int32_t)(r_rand(c) % 100u) + 100) / r_dt(w);
            return 1;
        }
        radius = ((int32_t)(r_rand(c) % 100u) << 5) + 300;
        l->hunt_kind = 3;
    } else {
        radius = ((int32_t)(r_rand(c) % 0x14u) << 5) + 0x64;
        l->hunt_kind = l->mortar ? 3 : 2;
    }
    for (k = 0; k < 3; k++)
        l->hunt_seen_at[k] = t[k];
    ang = (int32_t)(r_rand(c) % 0x1000u);
    l->hunt_point[0] = r_wadd(t[0], r_wmul(radius, ow_col_cos_4c5230(ang)) / 1024);
    ang = (int32_t)(r_rand(c) % 0x1000u);
    l->hunt_point[1] = r_wadd(t[1], r_wmul(radius, ow_col_cos_4c5230(ang)) / 1024);
    l->hunt_frames = 0;
    l->hunt_point[2] = t[2];
    if (l->mortar)
        l->hunt_wait = ((int32_t)(r_rand(c) % 500u) + 500) / r_dt(w);
    else
        l->hunt_wait = ((int32_t)(r_rand(c) % 100u) + 100) / r_dt(w);
    return 1;
}

/* The steering's +0x34 to the hunt's point, mode 0 (0x418238, 0x4182AC) */
static void r_steer_at_hunt_point(ow_hy_rule_ctx *c)
{
    c->l->steer_target = 1;
    ow_hy_steer_set_mode(&c->l->steer, 0);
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
    forward = r_drive(c->w, !l->mortar && l->steer.state ? l->turn_speed : speed);
    e.ang[0] = h[0];
    e.ang[2] = h[2];
    e.turn_rate = l->turn_rate;
    e.vel[1] = forward;
    e.rate = 0xA;
    diff = ow_hy_angle_wrap((int32_t)h[2] - (int32_t)a->ang[2]);
    top = r_top(a);
    if (l->steer.state != 2 && (l->mortar || (top != 11 && top != 10)) && top != 1)
        ow_hy_behavior_clear_below_120(&a->brain);
    top = r_top(a);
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
    int32_t diff = r_yaw_to(c->a, t, &yaw);
    if (diff < -0xE3 || diff > 0xE3) {
        r_turn_entry(c, yaw, &e);
        if (!flank)
            e.turn_rate = ((15 + (int32_t)(r_rand(c) % 5u)) << 12) / 360;
        ow_hy_behavior_push(&c->a->brain, 7, 0x69, 0xA, &e);
    } else {
        int idle = r_rand(c) % 0x400u < (flank ? 0x40u : 0x20u);
        ow_hy_entry_clear(&e);
        e.rate = !flank && idle ? 0xA : 0x12;
        e.duration = flank ? (idle ? 23 : 24) : 28 + 28 * (int32_t)(r_rand(c) & 1u);
        ow_hy_behavior_push(&c->a->brain, idle ? 9 : 1, 0x69,
                            flank ? 0x14 : (idle ? 0xA : 0x1E), &e);
    }
}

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
        local[1] = 0x640 + (int32_t)(r_rand(c) % 50u) * 32;
        ang[0] = (int16_t)(a->ang[0] - (int32_t)((r_rand(c) % 15u + 25u) << 12) / 360);
        ang[1] = 0;
        ang[2] = a->ang[2];
        ow_col_angles_to_matrix(ang, mat);
        ow_col_mat3_mul_vec_t(mat, local, out);
        for (k = 0; k < 3; k++)
            l->hold_point[k] = r_wadd(a->pos[k], out[k]);
        l->hold_frames = 0;
        l->hold_limit = ((int32_t)(r_rand(c) % 50u) + 50) / r_dt(c->w);
        if (p->hurt != NULL)
            dead = p->hurt(p->user, 3, 3);
        if (dead) {
            if (p->sound != NULL)
                p->sound(p->user, 0xF);
        } else {
            int second = (r_rand(c) & 3u) > 1u;
            if (p->sound != NULL) {
                p->sound(p->user, p->female ? (second ? 0x30 : 0x32) : (second ? 0x31 : 0x33));
                p->sound(p->user, 0x73);
            }
        }
        ow_hy_behavior_clear_below_120(&a->brain);
        ow_hy_entry_clear(&e);
        e.rate = 0xA;
        if (r_rand(c) & 1u) {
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
    if (!r_target_pos(c, t))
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
        r_steer_at_hunt_point(c);
        if (l->hunt_kind == 2) {
            speed = l->drive_speed;
            l->hunt_frames++;
        }
        break;
    case 3:
        mask = 1u;
        if (ow_proj_dist_approx(a->pos, l->hunt_point) > 0x3C0)
            r_steer_at_hunt_point(c);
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
            l->steer_target = 3;
            l->steer_tkind = l->target;
            l->steer_tidx = l->target_actor;
            ow_hy_steer_set_mode(&l->steer, 3);
            speed = l->drive_speed;
        }
        if ((!l->sight || d >= l->range / 2) && l->hp < l->max_hp) {
            int32_t dt = r_dt(c->w);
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
            r_steer_at_hunt_point(c);
        }
        break;
    default:
        return 0;
    }
    if ((r_rand(c) & mask) != 0u)
        (void)r_aim_check(c);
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
    if (!r_target_pos(c, t) || (a->falling && l->hunt_kind != 4) ||
        (l->hunt_kind >= 1 && l->hunt_kind <= 3 && l->hp <= l->max_hp / 3)) {
        ow_hy_assassin_release(l, c->w->captive);
        return 1;
    }
    switch (l->hunt_kind) {
    case 0:
        return ow_proj_dist_approx(a->pos, t) <= r_wsub(l->range, 0xC80);
    case 1:
        return !player || (ow_proj_dist_approx(a->pos, t) <= r_wsub(l->close_range, 0x640) && l->sight);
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
    if (!r_target_pos(c, t))
        return 0;
    l->facing_target = 0;
    switch (l->hunt_kind) {
    case 1:
        memcpy(l->hunt_point, t, sizeof t);
        r_steer_at_hunt_point(c);
        if ((r_rand(c) & 3u) != 0u)
            (void)r_aim_check(c);
        break;
    case 3:
        if (l->sight) {
            r_hunt_face(c, t, 0);
            drive = 0;
        } else {
            r_steer_at_hunt_point(c);
        }
        (void)r_aim_check(c);
        break;
    case 4:
    case 6:
        l->steer_target = 3;
        l->steer_tkind = l->target;
        l->steer_tidx = l->target_actor;
        ow_hy_steer_set_mode(&l->steer, l->hunt_kind == 4 ? 3 : 2);
        if (l->hunt_kind == 4 && (r_rand(c) & 1u))
            (void)r_aim_check(c);
        break;
    case 5:
        if (l->sight && ow_proj_dist_approx(c->a->pos, t) < 0x640) {
            r_hunt_face(c, t, 0);
            drive = 0;
        } else {
            memcpy(l->hunt_point, t, sizeof t);
            r_steer_at_hunt_point(c);
        }
        if (r_rand(c) & 1u)
            (void)r_aim_check(c);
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
    if (!r_target_pos(c, t) || (c->a->falling && l->hunt_kind != 4))
        return 1;
    if (l->hunt_kind != 0 && l->hunt_kind != 4 && l->hunt_kind != 5 && l->hp < l->max_hp / 3)
        return 1;
    switch (l->hunt_kind) {
    case 0:
        return ow_proj_dist_approx(c->a->pos, t) <= r_wsub(l->range, 0xC80);
    case 1:
        return !player || (ow_proj_dist_approx(c->a->pos, t) <= r_wsub(l->close_range, 0x640) && l->sight);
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

    if (!r_target_pos(c, t))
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
        r_steer_at_hunt_point(c);
        if ((r_rand(c) & 3u) != 0u)
            (void)r_aim_check(c);
        drive = 1;
        break;
    case 2:
        /* the player close and seen: steer to the point, then face it */
        if (ow_proj_dist_approx(l->hunt_point, a->pos) > 0x280) {
            r_steer_at_hunt_point(c);
            if ((r_rand(c) & 3u) != 0u)
                (void)r_aim_check(c);
            drive = 1;
        } else {
            diff = r_yaw_to(a, t, &yaw);
            if (diff >= -0xE3 && diff <= 0xE3) {
                ow_hy_entry_clear(&e);
                e.rate = 0xA;
                ow_hy_behavior_push(&a->brain, 1, 0x69, 0x14, &e);
            } else {
                r_turn_entry(c, yaw, &e);
                ow_hy_behavior_push(&a->brain, 7, 0x69, 0xA, &e);
            }
            if ((r_rand(c) & 1u) != 0u)
                (void)r_aim_check(c);
        }
        l->hunt_frames++;
        break;
    case 3:
        /* a unit: face it when close and seen, else steer for it */
        d = ow_proj_dist_approx(a->pos, t);
        if (d < 0x640 && l->sight != 0) {
            diff = r_yaw_to(a, t, &yaw);
            if (diff >= -0xE3 && diff <= 0xE3) {
                if ((int32_t)(r_rand(c) % 0x400u) < 0x20) {
                    ow_hy_entry_clear(&e);
                    e.rate = 0xA;
                    e.duration = (int32_t)(r_rand(c) & 1u) * 28 + 0x1C;
                    ow_hy_behavior_push(&a->brain, 9, 0x69, 0xA, &e);
                } else {
                    ow_hy_entry_clear(&e);
                    e.rate = 0x12;
                    e.duration = (int32_t)(r_rand(c) % 2u) * 28 + 0x1C;
                    ow_hy_behavior_push(&a->brain, 1, 0x69, 0x1E, &e);
                }
            } else {
                r_turn_entry(c, yaw, &e);
                ow_hy_behavior_push(&a->brain, 7, 0x69, 0xA, &e);
            }
        } else {
            for (k = 0; k < 3; k++)
                l->hunt_point[k] = t[k];
            r_steer_at_hunt_point(c);
            drive = 1;
        }
        if ((r_rand(c) & 1u) != 0u)
            (void)r_aim_check(c);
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
                v[k] = r_wsub(l->nav_pos[k], a->pos[k]);
            ow_hy_vec3_normalize(v, n);
            spd = (r_wmul(19, l->drive_speed) * (int32_t)(int16_t)w->dt_ticks) / 100;
            for (k = 0; k < 3; k++)
                v[k] = r_wmul(n[k], spd) >> 12;
            ow_col_angles_to_matrix(a->ang, m);
            ow_col_mat3_mul_vec(m, v, local);
        }
        aim = (l->sight != 0 && ow_proj_dist_approx(t, a->pos) <= l->close_range) ? t : l->nav_pos;
        for (k = 0; k < 3; k++)
            dv[k] = r_wsub(aim[k], a->pos[k]);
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
            ow_hy_behavior_push_replace(&a->brain, 0, 0x64, (int32_t)(r_rand(c) % 0x1000u), &e);
    }
    if ((r_rand(c) & 1u) != 0u)
        (void)r_aim_check(c);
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
    ow_hy_actor *a = c->a;
    const ow_hy_world *w = c->w;
    ow_hy_entry e;
    const int16_t *h;
    int32_t p[3], diff, top;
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
    h = ow_hy_steer_heading(&l->steer, a->pos);
    ow_hy_entry_clear(&e);
    e.ang[0] = h[0];
    e.ang[1] = 0;
    e.ang[2] = h[2];
    e.turn_rate = l->turn_rate;
    e.vel[1] = r_drive(w, l->turn_speed);
    e.rate = 0xA;
    diff = ow_hy_angle_wrap((int32_t)e.ang[2] - (int32_t)a->ang[2]);
    top = r_top(a);
    if (top != 7 && top != 8) {
        if (diff < -0x38 || diff > 0x38)
            ow_hy_behavior_push(&a->brain, 7, 0x69, 0x32, &e);
        else if (diff != 0)
            ow_hy_behavior_push(&a->brain, 8, 0x69, 0x32, &e);
    }
    ow_hy_entry_clear(&e);
    e.vel[1] = r_drive(w, l->drive_speed);
    e.rate = 0xA;
    ow_hy_behavior_push(&a->brain, 0, 0x64, 0x3C, &e);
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
    (void)r_target_pos(c, t);
    diff = r_yaw_to(a, t, &yaw);
    if (diff != 0) {
        r_turn_entry(c, yaw, &e);
        ow_hy_behavior_push(&a->brain, 7, 0x64, 0xA, &e);
    } else {
        r = (int32_t)(r_rand(c) % 0x400u);
        ow_hy_entry_clear(&e);
        e.rate = 0xA;
        e.duration = (int32_t)(r_rand(c) % 2u) * 28 + 0x1C;
        ow_hy_behavior_push(&a->brain, (r > 0x200) ? 9 : 1, 0x64, 0xA, &e);
    }
    (void)r_aim_check(c);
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

    if (!r_target_pos(c, t) || a->falling)
        return 1;
    if (l->damaged && l->hunt_kind != 3u)
        return 1;
    switch (l->hunt_kind) {
    case 0:
        return ow_proj_dist_approx(a->pos, t) <= r_wsub(l->range, 0xC80);
    case 1:
        if (!player)
            return 1;
        return ow_proj_dist_approx(a->pos, t) <= r_wsub(l->close_range, 0x640) && l->sight != 0;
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
    a->mode = 0;
    if (a->fell_long)
        return 1;
    spd = r_drive(c->w, l->turn_speed);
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

void ow_hy_laborer_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                        int32_t side, int32_t hp)
{
    if (l == NULL)
        return;
    memset(l, 0, sizeof *l);
    l->type = 1020;
    l->is_laborer = 1;
    l->new_post = 1;
    l->primary = 20;
    l->magazine = l->capacity = 12;
    if (vals) {
        l->growl_timer = vals->f1f4;
        l->growl_sound = vals->f1f8;
    }
    l->range = 0x7D00;
    if (vals != NULL) {
        l->speed = vals->f1c0;
        l->turn_rate = vals->f1cc;
        l->turn_speed = vals->f1bc;
        l->drive_speed = vals->f1c8;
        l->phase = vals->f1d0;
    }
    l->side = side;
    l->hp = hp;
    l->last_hp = 0x19; /* laborer_setup over hydran_setup's 0xC */
    l->close_range = 0x1900;
    l->hunt_kind = 1;  /* hydran_setup */
    ow_hy_steer_init(&l->steer, 0x80); /* hydran_setup's 0x60, then laborer_setup's */
    (void)ow_hy_prio_add(&l->targeting, "get target from script", r_script_target, 0x6E);
    (void)ow_hy_prio_add(&l->targeting, "target the closest player", r_closest_player, 0x64);
    (void)ow_hy_prio_add(&l->targeting, "target other stuff", r_other_stuff, 0x50);
    (void)ow_hy_prio_add(&l->p180, "avoid the cliff edge", r_avoid_cliff, 0x64); /* 0x47F1BC */
    (void)ow_hy_order_add(&l->o184, "hunt", r_hunt184_cond, r_hunt184_run, r_hunt184_end);
    l->en178 = 1;
    (void)ow_hy_order_add(&l->orders, "patrol and evade", r_pe_cond, r_pe_run, r_pe_end);
    (void)ow_hy_order_add(&l->orders, "patrol and defend", r_pd_cond, r_pd_run, r_pd_end);
    (void)ow_hy_order_add(&l->orders, "search and destroy", r_sd_cond, r_sd_run, r_sd_end);
    (void)ow_hy_order_add(&l->orders, "hold", r_hold_cond, r_hold_run, r_hold_end);
    (void)ow_hy_order_add(&l->orders, "flee", r_flee_cond, r_flee_run, r_flee_end);
    (void)ow_hy_order_add(&l->orders, "attack", r_att_cond, r_attack_run, r_att_end);
    (void)ow_hy_order_add(&l->orders, "hunt", r_hunt_cond, r_hunt_run, r_hunt_end);
    (void)ow_hy_order_add(&l->orders, "fire", r_fire_cond, r_fire_run, r_fire_end);
}

/* defender_mortar_setup (0x423910), which the setups of the missile and the
 * small defender (0x451CD0, 0x451D30) call before their own changes. */
void ow_hy_defender_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                         int32_t side, int32_t hp, int32_t type)
{
    memset(l, 0, sizeof *l);
    l->type = type;
    l->mortar = 1;
    l->max_hp = hp;
    /* The 1090 missile slot is selected from the mission at build time. */
    if (type != 1090) {
        const ow_weapon_spec *gun;
        l->primary = type == 1030 ? 27 : 22;
        gun = ow_weapon_get(l->primary);
        if (gun)
            l->capacity = l->magazine = gun->max_ammo;
    }
    l->range = 0x7D00;
    l->close_range = 0x5780;
    l->speed = vals->f1c0;
    l->turn_rate = vals->f1cc;
    l->turn_speed = vals->f1bc;
    l->drive_speed = vals->f1c8;
    l->phase = vals->f1d0;
    l->side = side;
    l->hp = hp;
    l->last_hp = 25;
    l->hunt_kind = 1;
    l->new_post = 1;
    l->growl_sound = vals->f1f8;
    l->growl_timer = vals->f1f4;
    ow_hy_steer_init(&l->steer, type == 1110 ? 128 : 224);
    l->steer.probe = l->steer.probe_base = 640;
    (void)ow_hy_prio_add(&l->targeting, "get target from script", r_script_target, 110);
    (void)ow_hy_prio_add(&l->targeting, "target the closest player", r_closest_player, 100);
    (void)ow_hy_prio_add(&l->targeting, "target other stuff", r_other_stuff, 80);
    (void)ow_hy_prio_add(&l->p180, "avoid the cliff edge", r_avoid_cliff, 100);
    (void)ow_hy_order_add(&l->o184, "fixed attack", r_hunt184_cond, r_mortar_hunt_run, r_mortar_hunt_end);
    l->en178 = 1;
    (void)ow_hy_order_add(&l->orders, "patrol and evade", r_pe_cond, r_pe_run, r_pe_end);
    (void)ow_hy_order_add(&l->orders, "patrol and defend", r_pd_cond, r_pd_run, r_pd_end);
    (void)ow_hy_order_add(&l->orders, "search and destroy", r_sd_cond, r_sd_run, r_sd_end);
    (void)ow_hy_order_add(&l->orders, "hold", r_hold_cond, r_hold_run, r_hold_end);
    (void)ow_hy_order_add(&l->orders, "flee", r_flee_cond, r_flee_run, r_flee_end);
    (void)ow_hy_order_add(&l->orders, "attack", r_att_cond, r_attack_run, r_att_end);
    (void)ow_hy_order_add(&l->orders, "hunt", r_hunt_cond, r_hunt_run, r_hunt_end);
    (void)ow_hy_order_add(&l->orders, "fire", r_fire_cond, r_fire_run, r_fire_end);
    (void)ow_hy_order_add(&l->orders, "freeze", r_freeze_cond, r_freeze_run, r_freeze_end);
}

/* The route handlers in spawn_setup (0x48F310) and hopper_setup (0x439540).
 * Only register the paths dispatched by ow_ua_runs_rules. These classes do
 * not run the laborer's hunt. */
void ow_hy_route_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                      int32_t side, int32_t hp, int32_t type)
{
    int spawn = type == 1190;
    memset(l, 0, sizeof *l);
    l->type = type;
    l->max_hp = hp;
    l->range = spawn ? 0xC80 : 0x6400;
    l->close_range = spawn ? 0x640 : 0x1900;
    l->speed = vals->f1c0;
    l->turn_rate = vals->f1cc;
    l->turn_speed = vals->f1bc;
    l->drive_speed = vals->f1c8;
    l->phase = vals->f1d0;
    l->side = side;
    l->hp = hp;
    l->last_hp = 25;
    l->growl_sound = vals->f1f8;
    l->growl_timer = vals->f1f4;
    ow_hy_steer_init(&l->steer, spawn ? 96 : 128);
    l->steer.probe = l->steer.probe_base = 960;
    (void)ow_hy_prio_add(&l->targeting, "get target from script", r_script_target, 110);
    (void)ow_hy_prio_add(&l->targeting, "target the closest player", r_closest_player, 100);
    (void)ow_hy_prio_add(&l->targeting, "target other stuff", r_other_stuff, 80);
    (void)ow_hy_prio_add(&l->p180, "avoid the cliff edge", r_avoid_cliff, 100);
    l->en178 = 1;
    (void)ow_hy_order_add(&l->orders, "patrol and evade", r_pe_cond, r_pe_run, r_pe_end);
    if (!spawn)
        (void)ow_hy_order_add(&l->orders, "search and destroy", r_sd_cond, r_sd_run, r_sd_end);
}

void ow_hy_berzerker_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                          int32_t side, int32_t hp)
{
    if (l == NULL)
        return;
    memset(l, 0, sizeof *l);
    l->range = 0x6400;
    if (vals != NULL) {
        l->speed = vals->f1c0;
        l->turn_rate = vals->f1cc; /* 0x155, over hydran_setup's draw */
        l->turn_speed = vals->f1bc;
        l->drive_speed = vals->f1c8;
        l->phase = vals->f1d0;
    }
    l->side = side;
    l->hp = hp;
    l->last_hp = 0x19;
    l->close_range = 0x1900;
    l->hunt_kind = 1; /* hydran_setup */
    ow_hy_steer_init(&l->steer, 0xA0);
    l->steer.probe = l->steer.probe_base = 0x780; /* 0x418228 */
    (void)ow_hy_prio_add(&l->targeting, "get target from script", r_script_target, 0x6E);
    (void)ow_hy_prio_add(&l->targeting, "target the closest player", r_closest_player, 0x64);
    (void)ow_hy_prio_add(&l->targeting, "target other stuff", r_other_stuff, 0x50);
    (void)ow_hy_prio_add(&l->p180, "avoid the cliff edge", r_avoid_cliff, 0x64);
    /* the berzerker's own +0x184, not ported: 0x4503A4, 0x4502C0 and
     * the order rule 0x4503E4 / 0x4505E8 / 0x45099C */
    (void)ow_hy_prio_add(&l->p184, "select weapon", NULL, 0x6E);
    (void)ow_hy_prio_add(&l->p184, "choose attack plan", NULL, 0x64);
    (void)ow_hy_order_add(&l->o184, "chase", NULL, NULL, NULL);
    l->en178 = 1;
    (void)ow_hy_order_add(&l->orders, "patrol and evade", r_pe_cond, r_pe_run, r_pe_end);
    (void)ow_hy_order_add(&l->orders, "patrol and defend", r_pd_cond, r_pd_run, r_pd_end);
    (void)ow_hy_order_add(&l->orders, "search and destroy", r_sd_cond, r_sd_run, r_sd_end);
    (void)ow_hy_order_add(&l->orders, "hold", r_hold_cond, r_not_ported, r_hold_end); /* 0x47E3D8 */
    (void)ow_hy_order_add(&l->orders, "flee", r_flee_cond, r_flee_run, r_flee_end);
    (void)ow_hy_order_add(&l->orders, "attack", r_att_cond, r_attack_run, r_att_end);
    (void)ow_hy_order_add(&l->orders, "hunt", r_hunt_cond, r_hunt_run, r_hunt_end);
    (void)ow_hy_order_add(&l->orders, "fire", r_fire_cond, r_fire_run, r_fire_end);
}

void ow_hy_assassin_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                         int32_t side, int32_t hp)
{
    if (l == NULL)
        return;
    memset(l, 0, sizeof *l);
    l->range = 0x7D00;
    if (vals != NULL) {
        l->speed = vals->f1c0;
        l->turn_rate = vals->f1cc; /* 0x238, over the drawn one */
        l->turn_speed = vals->f1bc;
        l->drive_speed = vals->f1c8;
        l->phase = vals->f1d0;
        l->growl_timer = vals->f1f4;
        l->growl_sound = vals->f1f8;
    }
    l->side = side;
    l->hp = hp;
    l->last_hp = 0x19;
    l->close_range = 0x5780;
    l->hunt_kind = 1;
    l->new_post = 1;
    l->assassin = 1;
    l->max_hp = hp;
    l->captive = -1;
    l->clip = -1;
    ow_hy_steer_init(&l->steer, 0xA0);
    l->steer.probe = l->steer.probe_base = 0x780; /* 0x418228 */
    (void)ow_hy_prio_add(&l->targeting, "the assassin's target", r_assassin_target, 0x78);
    (void)ow_hy_prio_add(&l->targeting, "get target from script", r_script_target, 0x6E);
    (void)ow_hy_prio_add(&l->targeting, "target the closest player", r_closest_player, 0x64);
    (void)ow_hy_prio_add(&l->targeting, "target other stuff", r_other_stuff, 0x50);
    (void)ow_hy_prio_add(&l->p180, "avoid the cliff edge", r_avoid_cliff, 0x64);
    (void)ow_hy_order_add(&l->o184, "the assassin's hunt", r_hunt184_cond,
                          r_assassin_hunt_run, r_assassin_hunt_end);
    l->en178 = 1;
    (void)ow_hy_order_add(&l->orders, "patrol and evade", r_pe_cond, r_pe_run, r_pe_end);
    (void)ow_hy_order_add(&l->orders, "patrol and defend", r_pd_cond, r_pd_run, r_pd_end);
    (void)ow_hy_order_add(&l->orders, "search and destroy", r_sd_cond, r_sd_run, r_sd_end);
    (void)ow_hy_order_add(&l->orders, "hold", r_hold_cond, r_hold_run, r_hold_end);
    (void)ow_hy_order_add(&l->orders, "flee", r_flee_cond, r_flee_run, r_flee_end);
    (void)ow_hy_order_add(&l->orders, "attack", r_att_cond, r_attack_run, r_att_end);
    (void)ow_hy_order_add(&l->orders, "hunt", r_hunt_cond, r_hunt_run, r_hunt_end);
    (void)ow_hy_order_add(&l->orders, "fire", r_fire_cond, r_fire_run, r_fire_end);
}

/* Flying assassin. The order runs before targeting, so a new Attack
 * wanders once before the target can start the hunt. State 16/17 turns
 * in yaw and 19/20 in pitch, in that order at equal priority. */
static void r_fly_drive(ow_hy_rule_ctx *c, int32_t speed, int32_t turn_rate)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    ow_hy_entry e;
    int32_t top = r_top(a);
    if (top != 16 && top != 17 && top != 19 && top != 20) {
        int32_t yaw = ow_hy_angle_wrap((int32_t)l->steer.heading[2] - a->ang[2]);
        int32_t pitch = ow_hy_angle_wrap((int32_t)l->steer.heading[0] - a->ang[0]);
        ow_hy_entry_clear(&e);
        e.ang[0] = l->steer.heading[0];
        e.ang[2] = l->steer.heading[2];
        e.turn_rate = turn_rate;
        e.vel[1] = r_drive(c->w, speed);
        e.rate = 10;
        /* 0x4811DB and 0x481227 differ on equality. */
        if (yaw)
            ow_hy_behavior_push(&a->brain, (yaw < -341 || yaw > 341) ? 16 : 17, 105, 50, &e);
        if (pitch)
            ow_hy_behavior_push(&a->brain, (pitch <= -341 || pitch >= 341) ? 19 : 20, 105, 50, &e);
    }
    ow_hy_entry_clear(&e);
    e.vel[1] = r_drive(c->w, speed);
    e.rate = 10;
    ow_hy_behavior_push(&a->brain, 13, 100, 60, &e);
}

/* 0x47FE64 and 0x48048C: the flyer measures all three components of
 * the distance to the point, and steers to it even on the arrival tick. */
static int r_fly_route_run(ow_hy_rule_ctx *c, int search)
{
    const ow_hy_world *w = c->w;
    ow_hy_laborer *l = c->l;
    uint8_t step = (uint8_t)l->route_step, nav;
    l->steer.active = 1;
    if (search) {
        l->en17c = 1;
        if (l->target && l->threatened == 1) {
            l->en180 = 1;
            return 1;
        }
    }
    l->en180 = 0;
    if (!w->nav_pos || step >= 13u)
        return 1;
    nav = w->order.nav[step];
    if (nav >= w->nav_count)
        return 1;
    memcpy(l->nav_pos, w->nav_pos[nav], sizeof l->nav_pos);
    if (w->nav_radius && ow_proj_dist_approx(c->a->pos, l->nav_pos) < w->nav_radius[nav]) {
        if (++l->route_step >= w->order.len)
            l->route_step = 0;
    }
    l->steer_target = 2;
    l->steer_nav = nav;
    ow_hy_steer_set_mode(&l->steer, 0);
    r_fly_drive(c, l->speed, l->turn_rate);
    return 1;
}

static int r_fly_pe_run(ow_hy_rule_ctx *c) { return r_fly_route_run(c, 0); }
static int r_fly_sd_run(ow_hy_rule_ctx *c) { return r_fly_route_run(c, 1); }

/* 0x4807AC */
static int r_fly_attack_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    l->en17c = 1;
    l->en180 = l->target != 0;
    if (!l->en180) {
        l->steer.active = 1;
        ow_hy_steer_set_mode(&l->steer, 1);
        r_fly_drive(c, l->speed, l->turn_rate);
    }
    return 1;
}

static void r_fly_follow(ow_hy_laborer *l, const int32_t t[3])
{
    memcpy(l->hunt_point, t, sizeof l->hunt_point);
    l->hunt_point[2] = r_wadd(t[2], 320);
}

/* 0x480E1C. Alternate a direct approach with a pass in the target's
 * coordinate frame. The first approach starts with +0x1E0 set to 1. */
static int r_fly_hunt_cond(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    const ow_hy_world *w = c->w;
    int32_t t[3];
    const int16_t *ang = l->target == 1 ? w->player_ang :
                         l->target == 2 ? w->mate_ang :
                         l->target == 5 ? w->order_unit_ang : NULL;
    if (!r_target_pos(c, t))
        return 0;
    ow_hy_behavior_clear_below_120(&c->a->brain);
    if (!l->hunt_kind && ang && ow_proj_dist_approx(t, c->a->pos) <= 3200) {
        int16_t rot[3];
        int32_t mat[9], v[3] = {0, 0, 0}, offset[3], yaw;
        int k;
        rot[0] = (int16_t)(ang[0] - (int32_t)(r_rand(c) % 25u) * 4096 / 360);
        rot[1] = ang[1];
        yaw = (int32_t)(r_rand(c) % 50u) * 4096 / 360;
        rot[2] = (int16_t)(ang[2] + ((r_rand(c) & 2048u) ? yaw : -yaw));
        ow_col_angles_to_matrix(rot, mat);
        v[1] = 8000 + 32 * (int32_t)(r_rand(c) % 50u);
        ow_col_mat3_mul_vec_t(mat, v, offset);
        for (k = 0; k < 3; k++)
            l->hunt_point[k] = r_wadd(t[k], offset[k]);
        l->hunt_kind = 1;
        l->hunt_frames = 0;
        l->hunt_wait = 120 + (int32_t)(r_rand(c) % 50u);
    } else {
        l->hunt_kind = 0;
        r_fly_follow(l, t);
    }
    return 1;
}

static void r_fly_aim(ow_hy_rule_ctx *c, const int32_t t[3])
{
    int16_t h;
    int32_t yaw = r_yaw_to(c->a, t, &h);
    c->l->facing_target = (yaw >= -284 && yaw <= 284);
}

/* 0x480FF0: aim on the old heading, then give the next probe its goal. */
static int r_fly_hunt_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3];
    if (!r_target_pos(c, t))
        return 0;
    l->steer.active = 1;
    r_fly_aim(c, t);
    if (!l->hunt_kind)
        r_fly_follow(l, t);
    else
        l->hunt_frames++;
    r_steer_at_hunt_point(c);
    if (l->steer.heading[0] == -1 && l->steer.heading[2] == -1) {
        ow_hy_entry e;
        ow_hy_entry_clear(&e);
        e.rate = 60;
        ow_hy_behavior_push(&c->a->brain, 1, 120, 20, &e);
    } else {
        r_fly_drive(c, l->speed, l->turn_rate);
    }
    return 1;
}

/* 0x4812E8 */
static int r_fly_hunt_end(ow_hy_rule_ctx *c)
{
    const ow_hy_laborer *l = c->l;
    int32_t t[3], dist;
    if (!r_target_pos(c, t))
        return 1;
    dist = ow_proj_dist_approx(c->a->pos, t);
    if (l->hunt_kind)
        return dist >= 6400 || l->hunt_frames > l->hunt_wait;
    return dist <= 960 + c->a->height * 32 || l->damaged;
}

/* 0x432A14 selects this pursuit while the player's glider is deployed.
 * The two flank entries at 0x481B18 and 0x481C3E use different yaw arcs.
 * An offset follows the target as it moves. */
static int r_air_hunt_cond(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3];
    if (!r_target_pos(c, t))
        return 0;
    ow_hy_behavior_clear_below_120(&c->a->brain);
    if (ow_proj_dist_approx(t, c->a->pos) >= l->close_range + 3200) {
        l->hunt_kind = 0;
    } else if (l->low_hp) {
        l->hunt_kind = 3;
    } else {
        int wide = l->hunt_kind == 1;
        if (!wide && (r_rand(c) & 1u)) {
            l->hunt_kind = 1;
        } else {
            int16_t angle[3] = {0};
            int32_t mat[9], local[3] = {0};
            uint32_t arc = wide ? 50u : 30u;
            int32_t pitch, yaw;
            if (c->w->player_ang)
                memcpy(angle, c->w->player_ang, sizeof angle);
            l->hunt_kind = 2;
            l->circling = 0;
            pitch = (int32_t)(r_rand(c) % 5u) * 4096 / 360;
            angle[0] = (int16_t)(angle[0] + ((r_rand(c) & 2048u) ? pitch : -pitch));
            yaw = (int32_t)(arc + r_rand(c) % arc) * 4096 / 360;
            angle[2] = (int16_t)(angle[2] + ((r_rand(c) & 2048u) ? yaw : -yaw));
            ow_col_angles_to_matrix(angle, mat);
            local[1] = 9600 + 32 * (int32_t)(r_rand(c) % 150u);
            ow_col_mat3_mul_vec_t(mat, local, l->nav_pos);
        }
        l->hunt_frames = 0;
        l->hunt_wait = (250 + (int32_t)(r_rand(c) % 50u)) * (int16_t)c->w->dt_ticks / 5;
    }
    return 1;
}

/* 0x48201B..0x482120. Keep the parameters of the retreat effect even
 * without a renderer, in the order used by explosion_particle_spawn. */
static void r_air_exhaust(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t pitch = (int32_t)(r_rand(c) % 360u) * 4096 / 360;
    int32_t yaw = (int32_t)(r_rand(c) % 180u) * 4096 / 360;
    int32_t d = (320 * ow_col_cos_4c5230(pitch)) >> 12;
    l->exhaust.pos[0] = r_wadd(c->a->pos[0], (d * ow_col_cos_4c5230(yaw)) >> 12);
    l->exhaust.pos[1] = r_wadd(c->a->pos[1], (d * ow_col_sin_4c51c4(yaw)) >> 12);
    l->exhaust.pos[2] = r_wadd(c->a->pos[2], (160 * ow_col_sin_4c51c4(pitch)) >> 12);
    l->exhaust.life = 10 + (int32_t)(r_rand(c) % 10u);
    l->exhaust.size = 64 + 32 * (int32_t)(r_rand(c) & 1u);
}

/* 0x481D80: use the frame delta twice, first to choose speed, then
 * when the common flight code computes the forward velocity. */
static int r_air_hunt_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3], speed, dt = (int16_t)c->w->dt_ticks;
    if (!r_target_pos(c, t))
        return 0;
    l->steer.active = 1;
    if (r_rand(c) & 1u)
        r_fly_aim(c, t);
    switch (l->hunt_kind) {
    case 0:
    case 1:
        memcpy(l->hunt_point, t, sizeof t);
        r_steer_at_hunt_point(c);
        speed = (l->hunt_kind == 0 ? 120 : 60) * dt;
        if (l->hunt_kind == 1)
            l->hunt_frames++;
        break;
    case 2: {
        int k;
        for (k = 0; k < 3; k++)
            l->hunt_point[k] = r_wadd(t[k], l->nav_pos[k]);
        if (!l->circling && ow_proj_dist_approx(c->a->pos, l->hunt_point) >= 4800) {
            r_steer_at_hunt_point(c);
            speed = 80 * dt;
        } else {
            l->circling = 1;
            l->steer_target = 3;
            l->steer_tkind = l->target;
            l->steer_tidx = l->target_actor;
            ow_hy_steer_set_mode(&l->steer, 2);
            speed = 60 * dt;
        }
        l->hunt_frames++;
        break;
    }
    default:
        if ((ow_proj_dist_approx(c->a->pos, t) >= l->range / 2 || !l->sight) &&
            dt > 0 && c->w->frame_count % (uint32_t)(50 / dt + 1) == 0u)
            l->hp++;
        r_air_exhaust(c);
        l->steer_target = 3;
        l->steer_tkind = l->target;
        l->steer_tidx = l->target_actor;
        ow_hy_steer_set_mode(&l->steer, 3);
        speed = 50 * dt;
        break;
    }
    r_fly_drive(c, speed, 284 * dt / 5);
    return 1;
}

/* 0x4823E0 compares with the current goal, including any offset. */
static int r_air_hunt_end(ow_hy_rule_ctx *c)
{
    const ow_hy_laborer *l = c->l;
    int32_t d;
    if (!l->target)
        return 1;
    d = ow_proj_dist_approx(c->a->pos, l->hunt_point);
    switch (l->hunt_kind) {
    case 0: return d <= l->close_range - 3200;
    case 1: return l->low_hp || d <= 4800 || l->damaged;
    case 2: return l->low_hp || l->hunt_wait < l->hunt_frames || l->damaged;
    case 3: return l->hp >= 3 * (int64_t)l->max_hp / 4;
    default: return 0;
    }
}

static void r_fly_select_hunt(ow_hy_laborer *l, int gliding)
{
    l->air_hunt = gliding != 0;
    memset(&l->o180, 0, sizeof l->o180);
    if (gliding)
        (void)ow_hy_order_add(&l->o180, "glider hunt", r_air_hunt_cond, r_air_hunt_run, r_air_hunt_end);
    else
        (void)ow_hy_order_add(&l->o180, "flyer hunt", r_fly_hunt_cond, r_fly_hunt_run, r_fly_hunt_end);
}

/* 0x410098. A return trip ends one step past zero. The next trip draws
 * its own sign and length and advances the count from -1 to zero. */
static int32_t r_hover_step(ow_hy_rule_ctx *c, ow_hy_hover_counter *h)
{
    if (h->fresh) {
        h->direction = (r_rand(c) & 0x800u) ? 1 : -1;
        h->limit = (int16_t)(20u + r_rand(c) % 20u);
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

/* 0x480A24. Check the old target, brake, then hover before integrating
 * the body's remaining velocity. Each axis draws independently. */
static int r_dropship_hold_run(ow_hy_rule_ctx *c)
{
    ow_hy_actor *a = c->a;
    ow_hy_laborer *l = c->l;
    int32_t t[3];
    l->facing_target = 0;
    if (r_target_pos(c, t))
        r_fly_aim(c, t);
    if (a->body.vel[0] || a->body.vel[1] || a->body.vel[2]) {
        ow_hy_entry e;
        ow_hy_entry_clear(&e);
        e.rate = 10;
        ow_hy_behavior_push(&a->brain, 1, 0x69, 0x1E, &e);
    }
    l->en17c = 1;
    a->ang[1] = (int16_t)ow_body_approach_i32(a->ang[1], 0, 6, c->scale);
    a->ang[0] = (int16_t)ow_body_approach_i32(a->ang[0], 0, 6, c->scale);
    a->pos[2] = r_wadd(a->pos[2], 8 * r_hover_step(c, &l->hover[0]));
    a->pos[0] = r_wadd(a->pos[0], 2 * r_hover_step(c, &l->hover[1]));
    a->pos[1] = r_wadd(a->pos[1], 2 * r_hover_step(c, &l->hover[2]));
    return 1;
}

static void r_fly_init(ow_hy_laborer *l, int32_t side, int32_t hp)
{
    memset(l, 0, sizeof *l);
    l->flyer = 1;
    l->range = 64000;
    l->close_range = 32000;
    l->side = side;
    l->hp = l->max_hp = hp;
    l->last_hp = 49;
    l->hunt_kind = 1;
    ow_fly_steer_init(&l->steer);
    (void)ow_hy_prio_add(&l->targeting, "get target from script", r_script_target, 110);
    (void)ow_hy_prio_add(&l->targeting, "target the closest player", r_closest_player, 100);
    (void)ow_hy_prio_add(&l->targeting, "target other stuff", r_other_stuff, 80);
    r_fly_select_hunt(l, 0);
    l->en178 = 1;
}

void ow_hy_dropship_init(ow_hy_laborer *l, int32_t side, int32_t hp)
{
    int i;
    r_fly_init(l, side, hp);
    l->primary = OW_WEAP_PULSE_RIFLE;
    l->magazine = l->capacity = 12;
    l->steer.margin = 0x1E0;
    for (i = 0; i < 3; i++)
        l->hover[i].fresh = 1;
    (void)ow_hy_order_add(&l->orders, "hold", r_hold_cond, r_dropship_hold_run, r_hold_end);
}

void ow_hy_flyer_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                      int32_t side, int32_t hp)
{
    r_fly_init(l, side, hp);
    l->primary = 21;
    l->magazine = l->capacity = 12;
    l->speed = vals->f1e4;
    l->turn_speed = vals->f1e8;
    l->turn_rate = vals->f1ec;
    l->phase = vals->f1f0;
    l->growl_timer = vals->f1f8;
    l->growl_sound = vals->f1fc;
    (void)ow_hy_order_add(&l->orders, "patrol and evade", r_pe_cond, r_fly_pe_run, r_pe_end);
    (void)ow_hy_order_add(&l->orders, "search and destroy", r_sd_cond, r_fly_sd_run, r_sd_end);
    (void)ow_hy_order_add(&l->orders, "attack", r_att_cond, r_fly_attack_run, r_att_end);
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
    int id, k;

    if ((w->frame_count + (uint32_t)l->phase) % 5u != 0u)
        return;
    if (!r_target_pos(c, t) || ow_proj_dist_approx(a->pos, t) > 0x7D00) {
        l->sees_target = 0;
        l->threatened = 0;
        l->threat_frames = 0;
        l->sight = 0;
        return;
    }
    to[0] = t[0];
    to[1] = t[1];
    to[2] = l->flyer ? t[2] : r_wadd(t[2], 0xA0);
    id = w->ray_hit != NULL ? w->ray_hit(w->ray_user, a->pos, to) : 0;
    if (id != 0) {
        if (l->threatened == 1)
            l->threat_frames++;
        l->sees_target = 0;
        l->sight = 0;
        l->target_in_cover = id >= 4000 && id < 5000; /* 0x448A04 */
    } else {
        l->sight = 1;
        l->sees_target = 1;
        for (k = 0; k < 3; k++)
            d[k] = r_wsub(t[k], a->pos[k]);
        dist = ow_proj_dist_approx(t, a->pos);
        ow_hy_vec3_to_angles(d, dist, ang);
        diff = ow_hy_angle_wrap((int32_t)ang[2] - (int32_t)a->ang[2]);
        if ((!l->flyer && l->damaged) || dist <= 0x280 ||
            (dist <= l->range && diff >= -0x200 && diff <= 0x200)) {
            l->threat_frames = 0;
            l->threatened = 1;
            if (l->flyer)
                w->broadcast_threat = 1;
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

/* 0x433090 copies to the visual before easing the actor above terrain.
 * The body has already integrated the local velocity. */
static void r_fly_move(ow_hy_actor *a, ow_hy_ground_fn ground, void *user)
{
    if (!a->has_model)
        return;
    memcpy(a->model.ang, a->ang, sizeof a->ang);
    ow_col_angles_to_matrix(a->ang, a->model.mat);
    a->model.dirty = 1;
    memcpy(a->model.pos, a->pos, sizeof a->pos);
    if (!a->placed && ground) {
        ow_hy_ground g;
        int32_t p[3] = {a->pos[0], a->pos[1], r_wsub(a->pos[2], 64)};
        int32_t floor_z;
        memset(&g, 0, sizeof g);
        ground(user, p, 5, 60, &g);
        floor_z = r_wadd(g.z, a->height * 32);
        if (floor_z > a->pos[2])
            a->pos[2] = r_wadd(a->pos[2], floor_z) >> 1;
    }
}

/* One of an actor's two weapon slots (+0x58 and +0x90). */
typedef struct r_gun {
    const ow_weapon_spec *spec; /* NULL: none */
    int32_t *magazine, *cooldown, *recharge;
} r_gun;

/* 0x4753BC */
static int r_gun_ready(const r_gun *g)
{
    return g->spec != NULL && *g->magazine > 0 && *g->cooldown < 1;
}

/* Which slot the shot comes from. The assassins (0x41A12F) use the first
 * while it has rounds, then the second while that has; the flyers (0x432F1B)
 * draw one. The other ground Hydrans (0x447F42) keep the one in use, and
 * change one time in four when only the other could fire. */
static void r_pick_gun(ow_hy_rule_ctx *c, const r_gun guns[2], int32_t dist)
{
    ow_hy_laborer *l = c->l;
    if (l->assassin) {
        if (*guns[0].magazine != 0)
            l->second_in_use = 0;
        else if (guns[1].spec != NULL && *guns[1].magazine != 0)
            l->second_in_use = 1;
    } else if (guns[1].spec == NULL) {
        l->second_in_use = 0;
    } else if (l->flyer) {
        l->second_in_use = (uint8_t)(r_rand(c) & 1u);
    } else {
        const r_gun *now = &guns[l->second_in_use], *other = &guns[!l->second_in_use];
        if ((!r_gun_ready(now) || dist > now->spec->range) &&
            r_gun_ready(other) && dist <= other->spec->range && (r_rand(c) & 3u) == 0u)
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
        shot->target_kind = shot->target_actor == w->player_index ||
                            (shot->target_actor > 0 && shot->target_actor == w->player_actor) ? 1 : 3;
    }
}

/* The classes' vtable +0x24: 0x447EB4 for the ground Hydrans, 0x41A0A8 for
 * the assassins, 0x432EA8 for the flyers and 0x4284DC for the dropship's
 * turret. An actor that has its target in sight and faces it fires on every
 * other tick, by a roll that comes before the slot and the range are
 * looked at; the turret does without the roll. The ground Hydrans other
 * than the assassins also fire at a destructible that hides the target.
 * Only a ready slot in range gets the two spread draws (0x4539A0). */
void ow_hy_fire_tick(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_shot *shot = &l->shot;
    const r_gun guns[2] = {
        {ow_weapon_get(l->primary), &l->magazine, &l->cooldown, &l->recharge},
        {l->second.capacity ? ow_weapon_get(l->second.weapon) : NULL,
         &l->second.magazine, &l->second.cooldown, &l->second.recharge}};
    const r_gun *g = guns;
    const int32_t capacity[2] = {l->capacity, l->second.capacity};
    int32_t to[3], flat[3], dist, pitch, yaw;
    int k, turret = l->flyer && l->primary == OW_WEAP_PULSE_RIFLE;

    for (k = 0; k < 2; k++)
        if (guns[k].spec != NULL)
            ow_proj_weapon_cooldown_tick(guns[k].cooldown, guns[k].magazine, capacity[k],
                                         guns[k].spec->regen_ticks, guns[k].recharge, c->w->dt_ticks);
    if (turret)
        l->fire_request = l->hp > 1 && l->target && l->sight && !c->w->unarmed;
    else
        l->fire_request = l->hp > 0 && l->target && l->facing_target &&
                          (l->sight || (l->target_in_cover && !l->assassin && !l->flyer)) &&
                          !c->w->unarmed && !(r_rand(c) & 1u);
    if (!l->fire_request || !r_target_pos(c, to))
        return;
    dist = ow_proj_dist_approx(c->a->pos, to);
    if (!turret) {
        r_pick_gun(c, guns, dist);
        g = &guns[l->second_in_use];
    }
    if (!r_gun_ready(g))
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
    flat[0] = to[0];
    flat[1] = to[1];
    flat[2] = c->a->pos[2];
    pitch = (4096 - ow_col_atan2_fixed(r_wsub(to[2], flat[2]),
                                       ow_proj_dist_approx(flat, c->a->pos))) & 4095;
    if (pitch > 1024 && pitch < 3072)
        pitch = (1024 - pitch + 4096) & 4095;
    yaw = ow_col_atan2_fixed(r_wsub(to[0], c->a->pos[0]),
                             r_wsub(to[1], c->a->pos[1])) & 4095;
    shot->weapon = g->spec->id;
    shot->ang[0] = (int16_t)(pitch + (int32_t)(r_rand(c) & 63u) - 32);
    shot->ang[1] = 0;
    shot->ang[2] = (int16_t)(yaw + (int32_t)(r_rand(c) & 127u) - 64);
    memcpy(shot->target, to, sizeof shot->target);
    r_aim(c, shot);
    {
        const int32_t offset[3] = {0, 0, 96};
        ow_col_mat3_mul_vec_t(c->a->model.mat, offset, shot->from);
        for (k = 0; k < 3; ++k)
            shot->from[k] = r_wadd(shot->from[k], c->a->pos[k]);
    }
    /* 0x453AF5 adds the signal regardless of 0x4757BF's pool result. */
    l->shot_signal = 1;
    if (c->w->launch && !c->w->launch(c->w, shot))
        return;
    *g->recharge = 0;
    *g->cooldown = g->spec->cooldown_ticks;
    --*g->magazine;
}

static const int32_t *r_listener(const ow_hy_world *w)
{
    return w->listener_pos ? w->listener_pos : w->player_pos;
}

/* 0x433160, shared by the flying assassin and dropship. */
static void r_fly_tick(ow_hy_laborer *l, ow_hy_actor *a, ow_hy_world *w,
                       uint32_t *seed, ow_hy_ground_fn ground, void *ground_user,
                       int32_t scale, int dropship)
{
    ow_hy_rule_ctx c = {l, a, w, seed, scale};
    if (!l || !a || !w || !seed)
        return;
    l->shot_signal = l->fire_request = 0;
    if (l->hp <= 0)
        return;
    if (l->en178)
        (void)ow_hy_order_tick(&l->orders, &c);
    if (l->en17c)
        (void)ow_hy_prio_tick(&l->targeting, &c);
    if (l->en180) {
        if (!dropship && w->target_kind && *w->target_kind == 2u && l->air_hunt != !!w->player_gliding)
            r_fly_select_hunt(l, w->player_gliding);
        (void)ow_hy_order_tick(&l->o180, &c);
    }
    ow_fly_steer_tick(&l->steer, a->pos, a->ang[2], r_steer_target(&c), w, seed, &l->draws);
    if (!a->placed)
        ow_hy_behavior_stack_tick(&a->brain, &a->body, scale);
    /* 0x453D47 updates the visual matrix before the +0x24 weapon slot. */
    r_fly_move(a, ground, ground_user);
    ow_hy_fire_tick(&c);
    l->damaged = 0;
    if (l->hp < l->last_hp) {
        uint32_t threshold = l->last_hp - l->hp < 5 ? 256u : 896u;
        l->last_hp = l->hp;
        l->damaged = (r_rand(&c) & 1023u) < threshold;
    }
    l->low_hp = l->hp < l->max_hp / 2;
    if (dropship && !a->has_model)
        (void)r_rand(&c); /* 0x433257 supplies a probe skip id without a model */
    r_look(&c, w);
    /* 0x432924, the flying assassin's growl. */
    if (!dropship && l->target && a->has_model && r_listener(w) &&
        ow_proj_dist_approx(a->pos, r_listener(w)) < l->close_range) {
        if (l->growl_timer) {
            --l->growl_timer;
        } else {
            l->growl_sound = l->growl_sound == 19 ? 18 : 19;
            l->growl_timer = 70 + (int32_t)(r_rand(&c) & 63u);
            l->growl_timer += (int32_t)(r_rand(&c) & 63u);
        }
    }
}

void ow_hy_flyer_tick(ow_hy_laborer *l, ow_hy_actor *a, ow_hy_world *w,
                      uint32_t *seed, ow_hy_ground_fn ground, void *ground_user,
                      int32_t scale)
{
    r_fly_tick(l, a, w, seed, ground, ground_user, scale, 0);
}

void ow_hy_dropship_tick(ow_hy_laborer *l, ow_hy_actor *a, ow_hy_world *w,
                         uint32_t *seed, ow_hy_ground_fn ground, void *ground_user,
                         int32_t scale)
{
    r_fly_tick(l, a, w, seed, ground, ground_user, scale, 1);
}

/* The walking assassin's tick after hydran_actor_tick (0x41A2B6): the
 * music cues and sound_play keep nothing the simulation reads, so what is
 * left is the growl's timer. On the idle clip (5) with the target in
 * sight it growls and draws the next wait, (rand() & 0x3F) + 0x50 frames.
 * Otherwise, alive and closer to the listener than half its close range,
 * or without a target (the distance is then 0), it counts the wait down
 * and growls when it runs out. */
static void r_assassin_growl(ow_hy_rule_ctx *c, const ow_hy_world *w)
{
    ow_hy_laborer *l = c->l;
    int32_t d = 0;
    if (l->hp >= 1 && l->target != 0 && r_listener(w))
        d = ow_proj_dist_approx(r_listener(w), c->a->pos);
    if (l->clip == 5 && l->sight != 0) {
        l->growl_sound = (l->growl_sound < 2) ? l->growl_sound + 1 : 0;
        l->growl_timer = (int32_t)(r_rand(c) & 0x3Fu) + 0x50;
    } else if (d < l->close_range / 2 && l->hp >= 1) {
        if (l->growl_timer == 0) {
            l->growl_sound = (l->growl_sound < 2) ? l->growl_sound + 1 : 0;
            l->growl_timer = (int32_t)(r_rand(c) & 0x3Fu) + 0x50;
        } else {
            l->growl_timer--;
        }
    }
}

/* 0x453F88 -> 0x4E4B08. Each set of four fragments shares the
 * magnitudes of X and Y, but the upward velocities are independent. */
void ow_hy_shatter_actor(ow_hy_laborer *l, ow_hy_actor *a,
                         ow_hy_shatter *pool, uint32_t *seed)
{
    int slot, i;
    ow_hy_rule_ctx c = {l, a, NULL, seed, 0};
    ow_hy_shatter *fx = pool;
    if (!fx || !l || !seed || !a || !a->has_model || !a->model.dirty) return;
    for (slot = 0; slot < OW_HY_SHATTERS; ++slot, ++fx) {
        if (fx->life > 0) continue;
        memset(fx, 0, sizeof *fx);
        memcpy(fx->origin, a->model.pos, sizeof fx->origin);
        /* +8 starts at zero and is checked against 40 before increment. */
        fx->life = 42;
        for (i = 0; i < 8; i += 4) {
            int32_t x = (int32_t)(r_rand(&c) & 31u);
            int32_t y = (int32_t)(r_rand(&c) & 31u);
            int j;
            for (j = 0; j < 4; ++j) {
                int32_t *v = fx->velocity[i + j];
                v[0] = (j & 2) ? -x : x;
                v[1] = (j & 1) ? -y : y;
                v[2] = 12 + (int32_t)(r_rand(&c) & 31u);
            }
        }
        return;
    }
}

/* 0x453CAB uses the incoming Z, before the weapon and move slots.
 * These ground Hydrans are outside the two exempt classes (5 and 12).
 * Flying actors use a separate tick. */
static int r_floor_death(ow_hy_rule_ctx *c)
{
    const ow_mis_bound *bottom = c->w->bottom;
    ow_hy_actor *a = c->a;
    int32_t floor_z;
    if (!bottom || !a->has_model) return 0;
    floor_z = r_wmul(bottom->value, 32);
    if (a->pos[2] >= floor_z) return 0;
    if (bottom->type != 2u) {
        a->pos[2] = a->model.pos[2] = floor_z;
        return 0;
    }
    c->l->hp = 0;
    c->l->fire_request = 0;
    ow_hy_shatter_actor(c->l, a, c->w->shatters, c->seed);
    a->model.dirty = 0;
    return 1;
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
        ow_hy_steer_tick(&l->steer, a, r_steer_target(&c), &env);
    }
    /* Save the active animation before the handler can pop the entry.
     * The growl at 0x41A468 still uses the previous update's clip. */
    int32_t state = r_top(a);
    int32_t clip = (uint32_t)state < OW_HY_MAX_STATES ? a->brain.anim[state] : -1;
    if (!a->placed)
        ow_hy_behavior_stack_tick(&a->brain, &a->body, scale);
    /* 0x453D47 -> 0x4481A8, then 0x453D51 -> 0x447EB4. */
    if (!r_floor_death(&c)) {
        ow_hy_move(a, ground, ground_user, scale);
        /* 0x41A110 gates the assassin's roll on incoming sight and
         * current facing. The strict range check is at 0x41A26C. */
        if (l->is_laborer || l->mortar || (l->assassin && l->capacity))
            ow_hy_fire_tick(&c);
    }

    /* 0x4487CA tests for lost HP before drawing at 0x4487F9 */
    if (l->hp < l->last_hp) {
        int32_t limit = (l->last_hp - l->hp < 5) ? 0x200 : 0x380;
        l->last_hp = l->hp;
        r = r_rand(&c);
        l->damaged = ((int32_t)(r % 0x400u) < limit) ? 1 : 0;
    } else {
        l->damaged = 0;
    }
    r_look(&c, w);
    /* 0x445093. Sound range is independent of the target position. */
    if (l->is_laborer && a->has_model && l->hp > 0 && l->sight &&
        (!l->target || (r_listener(w) &&
          ow_proj_dist_approx(a->pos, r_listener(w)) < l->close_range))) {
        if (l->growl_timer) {
            --l->growl_timer;
        } else {
            l->growl_sound = 30 + (int32_t)(r_rand(&c) & 1u);
            l->growl_timer = 7 + (int32_t)(r_rand(&c) & 15u);
        }
    }
    if (l->assassin) {
        r_assassin_growl(&c, w);
        l->clip = clip;
    }
    if (l->mortar) {
        /* 0x423F6E: roll even without a target. On a visible target in
         * range the zero roll switches sound (0x423FE5). */
        l->growl_timer = (int32_t)(r_rand(&c) & 63u);
        if (l->sight && a->has_model && l->hp > 0 &&
            (l->target == 0 || (r_listener(w) &&
             ow_proj_dist_approx(a->pos, r_listener(w)) < l->close_range))) {
            if (l->growl_timer) {
                --l->growl_timer;
            } else {
                l->growl_sound = l->growl_sound == 26 ? 24 : 26;
                /* 0x42403A and 0x424041 rearm the delay even though the
                 * next update will replace it with a fresh roll. */
                l->growl_timer = 70 + (int32_t)(r_rand(&c) & 63u);
                l->growl_timer += (int32_t)(r_rand(&c) & 63u);
            }
        }
    }
}

/* ow_hy_rules.c - the AI rules of the Hydran ground actors (see the header). */
#include "ow_hy_rules.h"

#include "ow_body_core.h"
#include "ow_collide.h"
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
        /* a squad: its position and angles while it has anyone alive
         * (not ported yet: needs the squads' records) */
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
    if (w->target_kind != NULL && *w->target_kind == 1u && w->target_index != NULL &&
        w->actor_pos != NULL && w->actor_pos(w->actor_user, *w->target_index, p) &&
        ow_proj_dist_approx(p, c->a->pos) <= c->l->range) {
        c->l->target = 3;
        c->l->target_actor = *w->target_index;
        return 1;
    }
    c->l->target = 0;
    return 0;
}

/* 0x41C86C, the walking assassin's first targeting rule (priority 0x78):
 * once +0x210 is set with +0x214 at -1, the player is the target. */
static int r_assassin_target(ow_hy_rule_ctx *c)
{
    if (!c->l->cue_armed || c->l->cue_target != -1)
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

/* Hold at a point beyond the point's deviation radius (0x445446): the
 * steering is pointed at the nav point and the laborer turns to its
 * heading (stop-turn past 0x38, else drive-turn) unless already turning,
 * and drives on at 19 * (+0x1C8) * ticks / 100. */
static void r_hold_walk(ow_hy_rule_ctx *c, uint8_t nav)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const ow_hy_world *w = c->w;
    ow_hy_entry e;
    const int16_t *h;
    int32_t diff, top;

    l->steer.active = 1;               /* 0x4180BC */
    l->steer_target = 2;               /* 0x418238, the nav record */
    l->steer_nav = nav;
    ow_hy_steer_set_mode(&l->steer, 0);
    l->f168 = 1;
    l->en180 = 1;
    h = ow_hy_steer_heading(&l->steer, a->pos);
    ow_hy_entry_clear(&e);
    e.ang[0] = h[0];
    e.ang[1] = 0;
    e.ang[2] = h[2];
    e.turn_rate = l->turn_rate;
    e.vel[1] = r_drive(w, l->turn_speed);
    e.rate = 0xA;
    diff = ow_hy_angle_wrap((int32_t)e.ang[2] - (int32_t)a->ang[2]);
    if (l->steer.state != 2 && r_top(a) != 1)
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

/* Hold (laborer 0x44523C, walking assassin 0x41A680). For the current location (target type 5), the
 * laborer turns to face a target within its range (stop-turn, state 7)
 * and stands once it faces it (state 1); half the time it also checks its
 * aim. Holding at a point (any other target type; the 0x44541D branch)
 * walks there with the steering while beyond the point's deviation
 * radius. Inside, a target also inside can be faced on the spot.
 * The record of the order that follows Hold is read once more this way, as
 * Hold's end only comes after its run. The assassin takes the same walk
 * outside the radius (0x41A8DD), so the steering can already track the
 * new route when Hold's end clears the old behavior stack. */
static int r_hold_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const ow_hy_world *w = c->w;
    ow_hy_entry e;
    int32_t t[3], d[3], dist, diff;
    int16_t ang[3];
    uint8_t nav;
    int k;

    l->facing_target = 0;
    l->en17c = 1;
    if (w->order.target != 5u) {
        uint32_t radius;
        nav = w->order.nav[0];
        if (nav >= w->nav_count || w->nav_pos == NULL || w->nav_deviation == NULL)
            return 1;
        radius = (uint32_t)w->nav_deviation[nav];
        if ((uint32_t)ow_proj_dist_approx(a->pos, w->nav_pos[nav]) > radius) {
            r_hold_walk(c, nav);
            return 1;
        }
        /* 0x445627. Without a target in range the stand goes above a
         * drive, leaving the steering and the other rules alone. */
        if (!r_target_pos(c, t) || ow_proj_dist_approx(t, a->pos) > l->range) {
            ow_hy_entry_clear(&e);
            e.rate = 0xA;
            ow_hy_behavior_push(&a->brain, 1, 0x69, 0x14, &e);
            return 1;
        }
        if ((uint32_t)ow_proj_dist_approx(t, w->nav_pos[nav]) > radius)
            return 1; /* pending: choose and pursue a point at +0x1AC */
    }
    l->f168 = 0;
    ow_hy_steer_reset(&l->steer);
    l->en184 = 0;
    l->en180 = 0;
    if (w->order.target == 5u && (!r_target_pos(c, t) || ow_proj_dist_approx(t, a->pos) > l->range))
        return 1;
    if (r_rand(c) & 1u)
        (void)r_aim_check(c);
    for (k = 0; k < 3; k++)
        d[k] = r_wsub(t[k], a->pos[k]);
    dist = ow_proj_dist_approx(t, a->pos);
    ow_hy_vec3_to_angles(d, dist, ang);
    diff = ow_hy_angle_wrap((int32_t)ang[2] - (int32_t)a->ang[2]);
    ow_hy_entry_clear(&e);
    if (diff <= 0xE3 && diff >= -0xE3) {
        int current_idle = l->assassin && w->order.target == 5u;
        int idle = current_idle && (r_rand(c) % 0x400u) < 0x40u;
        e.rate = current_idle ? 0x12 : 0xA;
        if (current_idle)
            e.duration = idle ? 0x17 : 0x18;
        ow_hy_behavior_push(&a->brain, idle ? 9 : 1, 0x64, 0x14, &e);
    } else {
        e.ang[0] = a->ang[0];
        e.ang[1] = a->ang[1];
        e.ang[2] = ang[2];
        e.turn_rate = l->turn_rate;
        if (l->assassin) {
            int32_t degrees = w->order.target == 5u ? 15 + (int32_t)(r_rand(c) % 5u)
                                                   : 5 + (int32_t)(r_rand(c) % 3u);
            e.turn_rate = (degrees << 12) / 0x168;
        }
        ow_hy_behavior_push(&a->brain, 7, 0x64, 0xA, &e);
    }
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

/* 0x41B59C: locomotion and aim. The contact attack's player attachment
 * and sound sequence are outside the walking rules. */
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
    if (drive)
        r_hunt_drive(c, speed);
    return 1;
}

/* 0x41C58C. The timeout is strict: the last frame still runs. */
static int r_assassin_hunt_end(ow_hy_rule_ctx *c)
{
    const ow_hy_laborer *l = c->l;
    const ow_hy_actor *a = c->a;
    int32_t t[3];
    int player = c->w->target_kind != NULL && *c->w->target_kind == 2u;
    if (!r_target_pos(c, t) || a->falling)
        return 1;
    if (l->hunt_kind >= 1 && l->hunt_kind <= 3 && l->hp <= l->max_hp / 3)
        return 1;
    switch (l->hunt_kind) {
    case 0:
        return ow_proj_dist_approx(a->pos, t) <= r_wsub(l->range, 0xC80);
    case 1:
        return !player || (ow_proj_dist_approx(a->pos, t) <= r_wsub(l->close_range, 0x640) && l->sight);
    case 2:
        return !l->cue_armed && (!player || l->hunt_wait < l->hunt_frames);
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

void ow_hy_laborer_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                        int32_t side, int32_t hp)
{
    if (l == NULL)
        return;
    memset(l, 0, sizeof *l);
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

/* The route handlers in mortar_setup (0x423910), spawn_setup
 * (0x48F310) and hopper_setup (0x439540). Only register the paths dispatched by ow_ua_runs_rules.
 * These classes do not run the laborer's hunt. */
void ow_hy_route_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                      int32_t side, int32_t hp, int32_t type)
{
    int mortar = type == 1030;
    int spawn = type == 1190;
    memset(l, 0, sizeof *l);
    l->mortar = mortar != 0;
    l->max_hp = hp;
    if (mortar) {
        /* Initial primary from the retail actor. Individual weapon fire
         * and reloads still need to feed the live ammunition count. */
        l->capacity = l->magazine = 3;
        (void)ow_hy_order_add(&l->o184, "mortar hunt", r_hunt184_cond,
                              r_mortar_hunt_run, r_mortar_hunt_end);
    }
    l->range = mortar ? 0x7D00 : (spawn ? 0xC80 : 0x6400);
    l->close_range = mortar ? 0x5780 : (spawn ? 0x640 : 0x1900);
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
    ow_hy_steer_init(&l->steer, mortar ? 224 : (spawn ? 96 : 128));
    l->steer.probe = l->steer.probe_base = mortar ? 640 : 960;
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
    l->assassin = 1;
    l->max_hp = hp;
    l->cue_target = -1;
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
    int k;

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
    to[2] = r_wsub(t[2], -0xA0);
    if (w->ray_hit != NULL && w->ray_hit(w->ray_user, a->pos, to)) {
        if (l->threatened == 1)
            l->threat_frames++;
        l->sees_target = 0;
        l->sight = 0;
    } else {
        l->sight = 1;
        l->sees_target = 1;
        for (k = 0; k < 3; k++)
            d[k] = r_wsub(t[k], a->pos[k]);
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

/* The walking assassin's tick after hydran_actor_tick (0x41A2B6): the
 * music cues and sound_play keep nothing the simulation reads, so what is
 * left is the growl's timer. On the idle clip (5) with the target in
 * sight it growls and draws the next wait, (rand() & 0x3F) + 0x50 frames.
 * Otherwise, alive and closer to the player than half its close range,
 * or without a target (the distance is then 0), it counts the wait down
 * and growls when it runs out. */
static void r_assassin_growl(ow_hy_rule_ctx *c, const ow_hy_world *w)
{
    ow_hy_laborer *l = c->l;
    int32_t d = 0;
    if (l->hp >= 1 && l->target != 0 && w->player_pos != NULL)
        d = ow_proj_dist_approx(w->player_pos, c->a->pos);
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
    /* the brain and the body, then actor_tick's move */
    if (!a->placed)
        ow_hy_behavior_stack_tick(&a->brain, &a->body, scale);
    ow_hy_move(a, ground, ground_user, scale);

    /* the damage roll (0x4487CA): hit points below the last seen draw */
    if (l->hp < l->last_hp) {
        int32_t limit = (l->last_hp - l->hp < 5) ? 0x200 : 0x380;
        l->last_hp = l->hp;
        r = r_rand(&c);
        l->damaged = ((int32_t)(r % 0x400u) < limit) ? 1 : 0;
    } else {
        l->damaged = 0;
    }
    r_look(&c, w);
    if (l->assassin)
        r_assassin_growl(&c, w);
    if (l->mortar) {
        /* 0x423F6E: roll even without a target. On a visible target in
         * range the zero roll switches sound (0x423FE5). */
        l->growl_timer = (int32_t)(r_rand(&c) & 63u);
        if (l->growl_timer == 0 && l->sight && a->has_model && l->hp > 0 &&
            (l->target == 0 || (w->player_pos &&
             ow_proj_dist_approx(a->pos, w->player_pos) < l->close_range)))
            l->growl_sound = l->growl_sound == 26 ? 24 : 26;
    }
}

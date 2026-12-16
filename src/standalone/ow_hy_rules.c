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
static int r_target_pos(const ow_hy_rule_ctx *c, int32_t out[3])
{
    const ow_hy_laborer *l = c->l;
    const ow_hy_world *w = c->w;
    int k;
    switch (l->target) {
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
        return (w->actor_pos != NULL) ? w->actor_pos(w->actor_user, l->target_actor, out) : 0;
    default:
        return 0;
    }
}

/* Where the steering's +0x34 points: a point it was given, or the target
 * it was given, followed as that target moves. */
static int r_steer_target(const ow_hy_rule_ctx *c, int32_t out[3])
{
    const ow_hy_laborer *l = c->l;
    const ow_hy_world *w = c->w;
    int k;
    switch (l->steer_target) {
    case 1:
        for (k = 0; k < 3; k++)
            out[k] = l->steer_point[k];
        return 1;
    case 2:
        switch (l->steer_kind) {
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
            return (w->actor_pos != NULL) ? w->actor_pos(w->actor_user, l->steer_actor, out) : 0;
        default:
            return 0;
        }
    default:
        return 0;
    }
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

/* 0x44523C: Hold's run. For the current location (target type 5), the
 * laborer turns to face a target within its range (stop-turn, state 7)
 * and stands once it faces it (state 1); half the time it also checks its
 * aim. Holding at a point (the 0x44541D branch) walks there with the +0x18C
 * object, which is not ported: only its lasting fields are kept, the
 * +0x168 flag and the cliff rule's sub-object, as when Hold runs once more
 * on the record of the order that follows it. */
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
        nav = w->order.nav[0];
        if (nav < w->nav_count && w->nav_pos != NULL && w->nav_deviation != NULL &&
            (uint32_t)ow_proj_dist_approx(a->pos, w->nav_pos[nav]) >
                (uint32_t)w->nav_deviation[nav]) {
            l->f168 = 1;
            l->en180 = 1;
        }
        return 1;
    }
    l->f168 = 0;
    ow_hy_steer_reset(&l->steer);
    l->en184 = 0;
    l->en180 = 0;
    if (!r_target_pos(c, t) || ow_proj_dist_approx(t, a->pos) > l->range)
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
        e.rate = 0xA;
        ow_hy_behavior_push(&a->brain, 1, 0x64, 0x14, &e);
    } else {
        e.ang[0] = a->ang[0];
        e.ang[1] = a->ang[1];
        e.ang[2] = ang[2];
        e.turn_rate = l->turn_rate;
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
        l->phase = vals->f1d0;
    }
    l->side = side;
    l->hp = hp;
    l->last_hp = 0x19; /* laborer_setup over hydran_setup's 0xC */
    ow_hy_steer_init(&l->steer, 0x80); /* hydran_setup's 0x60, then laborer_setup's */
    (void)ow_hy_prio_add(&l->targeting, "get target from script", r_script_target, 0x6E);
    (void)ow_hy_prio_add(&l->targeting, "target the closest player", r_closest_player, 0x64);
    (void)ow_hy_prio_add(&l->targeting, "target other stuff", r_other_stuff, 0x50);
    (void)ow_hy_prio_add(&l->p180, "avoid the cliff edge", NULL, 0x64);    /* 0x47F1BC */
    (void)ow_hy_order_add(&l->o184, "hunt", NULL, NULL, NULL);             /* 0x445CBC.. */
    l->en178 = 1;
    (void)ow_hy_order_add(&l->orders, "patrol and evade", r_pe_cond, r_pe_run, r_pe_end);
    (void)ow_hy_order_add(&l->orders, "patrol and defend", r_pd_cond, r_pd_run, r_pd_end);
    (void)ow_hy_order_add(&l->orders, "search and destroy", r_sd_cond, r_not_ported, r_sd_end);
    (void)ow_hy_order_add(&l->orders, "hold", r_hold_cond, r_hold_run, r_hold_end);
    (void)ow_hy_order_add(&l->orders, "flee", r_flee_cond, r_not_ported, r_flee_end);
    (void)ow_hy_order_add(&l->orders, "attack", r_att_cond, r_not_ported, r_att_end);
    (void)ow_hy_order_add(&l->orders, "hunt", r_hunt_cond, r_not_ported, r_hunt_end);
    (void)ow_hy_order_add(&l->orders, "fire", r_fire_cond, r_not_ported, r_fire_end);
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
        int32_t st[3];
        memset(&env, 0, sizeof env);
        env.ray = w->probe;
        env.ray_user = w->probe_user;
        env.ground = ground;
        env.ground_user = ground_user;
        env.seed = seed;
        env.draws = &l->draws;
        env.dt_ticks = w->dt_ticks;
        ow_hy_steer_tick(&l->steer, a, r_steer_target(&c, st) ? st : NULL, &env);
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
}

/* ow_hy_boss_rules.c - what the four bosses do (GOG 1.0)
 *
 * The master (1000) and the rail car (1140) are ground Hydrans like the others,
 * with hydran_actor_tick (0x448740) and rules in its lists. The master only
 * walks about. The rail car hovers, and its rules choose which of its six guns
 * may shoot.
 *
 * The queens (1170, vtable 0x526D10, and 1270, vtable 0x525A3C) stay where they
 * are. They have the targeting's rules and nothing else of a Hydran: their tick
 * (0x475D8C, 0x446E90) opens the shell when they are hurt, turns the gun in it
 * and burns, bursts and sinks as their hit points go. The two are the same but
 * for some numbers and 1270's second gun. */
#include "ow_hy_rules_int.h"

#include "ow_body_core.h"
#include "ow_collide.h"
#include "ow_proj_core.h"

#include <string.h>

static void bo_push(ow_hy_rule_ctx *c, int32_t state, int32_t prio, int32_t tag, const ow_hy_entry *e)
{
    ow_hy_behavior_push(&c->a->brain, state, prio, tag, e);
}

/* Somewhere on the upper half of a shell around it, so wide and so high */
static void bo_beside(ow_hy_rule_ctx *c, int32_t wide, int32_t high, int32_t out[3])
{
    const int32_t up = (int32_t)(hyr_rand(c) % 360u) * 4096 / 360;
    const int32_t about = (int32_t)(hyr_rand(c) % 180u) * 4096 / 360;
    const int32_t far_off = ow_col_cos_4c5230(up) * wide >> 12, *p = c->a->pos;
    out[0] = hyr_wadd(p[0], ow_col_cos_4c5230(about) * far_off >> 12);
    out[1] = hyr_wadd(p[1], ow_col_sin_4c51c4(about) * far_off >> 12);
    out[2] = hyr_wadd(p[2], ow_col_sin_4c51c4(up) * high >> 12);
}

/* A little burst there (explosion_particle_spawn, 0x431E54): one of sizes, each
 * 32 more than the one before, with a light of 10 to 19 */
static void bo_puff(ow_hy_rule_ctx *c, const int32_t at[3], int32_t size, uint32_t sizes)
{
    const int32_t light = 10 + (int32_t)(hyr_rand(c) % 10u);
    size += 32 * (int32_t)(hyr_rand(c) % sizes);
    if (c->w->puff != NULL)
        c->w->puff(c->w->puff_user, at, size, light);
}

/* A sound there, one time in four */
static void bo_maybe_heard(ow_hy_rule_ctx *c, int32_t id, const int32_t at[3])
{
    if ((hyr_rand(c) & 3u) == 1u)
        hyr_voice(c, OW_HY_THERE, id, at);
}

/* ---- the master ------------------------------------------------------------- */

/* 0x41E18C: it wanders about, whether it has a target or not */
static int ma_hold_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    l->en17c = 1;
    l->steer.active = 1;
    l->en180 = 1;
    ow_hy_steer_set_mode(&l->steer, 1);
    hyr_go(c, 0xE3, l->turn_speed, l->speed);
    return 1;
}

/* 0x41E368: it stands for a while, or one time in eight turns by up to a
 * quarter of a turn either way */
static int ma_freeze_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    const int16_t *ang = c->a->ang;
    ow_hy_entry e;
    l->en17c = l->en184 = l->en180 = 0;
    l->facing_target = 0;
    ow_hy_entry_clear(&e);
    e.rate = 10;
    if (hyr_rand(c) % 0x400u < 0x80u) {
        const int32_t turn = (int32_t)(hyr_rand(c) % 90u) * 4096 / 360;
        e.ang[0] = ang[0];
        e.ang[1] = ang[1];
        e.ang[2] = (int16_t)(ang[2] + turn * hyr_sign(c));
        e.turn_rate = l->turn_rate;
        bo_push(c, 7, 0x64, 0x32, &e);
    } else {
        e.duration = 32 + 32 * (int32_t)(hyr_rand(c) % 5u);
        bo_push(c, 1, 0x64, 0xA, &e);
    }
    return 1;
}

/* ---- the rail car: its guns ------------------------------------------------- */

/* 0x47CA10: the first gun and a pair for a target ahead of it, by up to 227 (20
 * degrees), and the other pair for one to a side. On its way (9, 12) only the
 * last one shoots, on the twelfth frame of its motion. */
static void rc_choose_guns(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    uint8_t *fires = l->rail.fires;
    const int32_t top = hyr_top(c->a);
    int32_t t[3], off;
    int16_t yaw;
    if (top == 9 || top == 12) {
        memset(fires, 0, 5);
        fires[5] = c->a->motion.frame == 11;
        return;
    }
    if (!hyr_target_pos(c, t))
        return;
    off = hyr_yaw_to(c->a, t, &yaw);
    if (off >= -0xE3 && off <= 0xE3) {
        fires[0] = (hyr_rand(c) & 7u) != 0u && l->sight;
        fires[1] = fires[2] = (hyr_rand(c) & 1u) != 0u && l->sight;
    } else {
        fires[3] = fires[4] = (hyr_rand(c) & 7u) != 0u;
    }
}

/* 0x47B5F0 and 0x47B970: every gun that may, without a spread */
void hyb_rail_car_fire(ow_hy_rule_ctx *c)
{
    static const struct {
        uint8_t weapon;
        int32_t muzzle[3];
    } guns[OW_HY_RAIL_GUNS] = {
        {23, {0, 0x320, 0xDC0}},  {37, {-0x3A0, 0x780, 0x5E0}}, {39, {0x3A0, 0x780, 0x5E0}},
        {38, {-0x160, -0x180, 0x700}}, {38, {0x160, -0x180, 0x700}}, {35, {0, 0x720, 0xE00}}};
    ow_hy_laborer *l = c->l;
    const int32_t *p = c->a->pos;
    int32_t t[3], mat[9], from[3], dist, pitch, yaw;
    hyr_gun g[OW_HY_RAIL_GUNS];
    int i, k;
    for (i = 0; i < OW_HY_RAIL_GUNS; i++) {
        g[i].spec = ow_weapon_get(guns[i].weapon);
        g[i].magazine = &l->rail.gun[i].magazine;
        g[i].cooldown = &l->rail.gun[i].cooldown;
        g[i].recharge = &l->rail.gun[i].recharge;
        g[i].capacity = l->rail.gun[i].capacity;
        ow_proj_weapon_cooldown_tick(g[i].cooldown, g[i].magazine, g[i].capacity, g[i].spec->regen_ticks,
                                     g[i].recharge, c->w->dt_ticks);
    }
    if (l->hp < 1 || c->w->unarmed || !hyr_target_pos(c, t))
        return;
    dist = ow_proj_dist_approx(t, p);
    ow_col_angles_to_matrix(c->a->ang, mat);
    for (i = 0; i < OW_HY_RAIL_GUNS; i++) {
        if (!hyr_gun_ready(&g[i]) || !l->rail.fires[i] || dist >= g[i].spec->range)
            continue;
        ow_col_mat3_mul_vec_t(mat, guns[i].muzzle, from);
        for (k = 0; k < 3; k++)
            from[k] = hyr_wadd(from[k], p[k]);
        hyr_aim_angles(from, t, &pitch, &yaw);
        hyr_launch(c, &g[i], guns[i].muzzle, pitch, yaw, t);
    }
}

/* ---- the rail car: its rules ------------------------------------------------ */

/* What it takes to get to a place at +0x1C8, by its own angles, with nothing
 * for the ground in between */
static void rc_way(ow_hy_rule_ctx *c, const int32_t to[3], int32_t out[3])
{
    const int32_t speed = hyr_drive(c->w, c->l->drive_speed), *p = c->a->pos;
    int32_t v[3], mat[9];
    int k;
    for (k = 0; k < 3; k++) v[k] = hyr_wsub(to[k], p[k]);
    ow_hy_vec3_normalize(v, v);
    for (k = 0; k < 3; k++) v[k] = hyr_wmul(v[k], speed) >> 12;
    ow_col_angles_to_matrix(c->a->ang, mat);
    ow_col_mat3_mul_vec(mat, v, out);
}

/* It moves so, whatever else it does: a drive over the one before it */
static void rc_drive(ow_hy_rule_ctx *c, int32_t state, const int32_t vel[3])
{
    ow_hy_entry e;
    ow_hy_entry_clear(&e);
    memcpy(e.vel, vel, sizeof e.vel);
    e.rate = 0x3C;
    ow_hy_behavior_push_replace(&c->a->brain, state, 0x69, (int32_t)(hyr_rand(c) % 0x1000u), &e);
}

/* It turns to a place that is 227 or more off its heading (state 4), and else
 * waits (states 9 and 13). Returns whether it waits. */
static int rc_face(ow_hy_rule_ctx *c, const int32_t at[3], int32_t wait, int32_t duration)
{
    ow_hy_actor *a = c->a;
    ow_hy_entry e;
    int16_t to[3];
    int32_t d[3], off;
    int k;
    for (k = 0; k < 3; k++) d[k] = hyr_wsub(at[k], a->pos[k]);
    ow_hy_vec3_to_angles(d, ow_proj_dist_approx(at, a->pos), to);
    ow_body_angles_wrap_i16(to);
    ow_body_angles_wrap_i16(a->ang);
    off = ow_hy_angle_wrap((int32_t)to[2] - (int32_t)a->ang[2]);
    ow_hy_entry_clear(&e);
    if (off <= -0xE3 || off >= 0xE3) {
        e.ang[0] = a->ang[0];
        e.ang[1] = a->ang[1];
        e.ang[2] = to[2];
        e.turn_rate = c->l->turn_rate;
        bo_push(c, 4, 0x69, 0x1E, &e);
        return 0;
    }
    e.rate = 10;
    e.duration = duration;
    bo_push(c, wait, 0x69, 0x14, &e);
    return 1;
}

/* From nav point to nav point */
static void rc_route(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    const ow_hy_world *w = c->w;
    const uint8_t nav = w->order.nav[(uint8_t)l->route_step < 13u ? (uint8_t)l->route_step : 12u];
    const int known = nav < w->nav_count && w->nav_pos != NULL;
    int32_t at[3], vel[3];
    l->f168 = 0;
    ow_hy_steer_reset(&l->steer);
    l->en184 = l->en180 = 0;
    l->en17c = 1;
    if (known)
        memcpy(l->nav_pos, w->nav_pos[nav], sizeof l->nav_pos);
    at[0] = c->a->pos[0];
    at[1] = c->a->pos[1];
    at[2] = l->nav_pos[2];
    if (ow_proj_dist_approx(at, l->nav_pos) < (known && w->nav_radius != NULL ? w->nav_radius[nav] : 0)) {
        l->route_step = (int8_t)(l->route_step + 1);
        if ((int32_t)l->route_step >= (int32_t)w->order.len)
            l->route_step = 0;
    }
    rc_way(c, l->nav_pos, vel);
    rc_drive(c, 12, vel);
}

/* 0x47CF74 */
static int rc_evade_run(ow_hy_rule_ctx *c)
{
    rc_route(c);
    (void)rc_face(c, c->l->nav_pos, 13, 12);
    return 1;
}

/* 0x47CBD0: it faces a target within its range on the way */
static int rc_defend_run(ow_hy_rule_ctx *c)
{
    int32_t t[3];
    rc_route(c);
    if (!hyr_target_pos(c, t) || ow_proj_dist_approx(t, c->a->pos) > c->l->range)
        memcpy(t, c->l->nav_pos, sizeof t);
    if (rc_face(c, t, 9, 12))
        rc_choose_guns(c);
    return 1;
}

/* 0x47BD3C: it stops and faces its target. What it draws for an up and down and
 * about, as those who fly do on this order, nothing uses. */
static int rc_hold_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    const int32_t *v = c->a->body.vel;
    int32_t t[3], d[3], off;
    ow_hy_entry e;
    int k;
    memset(l->rail.fires, 0, 5);
    l->en17c = 1;
    if (v[0] != 0 || v[1] != 0 || v[2] != 0) {
        ow_hy_entry_clear(&e);
        e.rate = 10;
        bo_push(c, 1, 0x69, 0x1E, &e);
    }
    if (hyr_target_pos(c, t)) {
        ow_hy_entry_clear(&e);
        for (k = 0; k < 3; k++) d[k] = hyr_wsub(t[k], c->a->pos[k]);
        ow_hy_vec3_to_angles(d, ow_proj_dist_approx(t, c->a->pos), e.ang);
        e.ang[1] = 0;
        e.turn_rate = l->turn_rate;
        off = ow_hy_angle_wrap((int32_t)e.ang[2] - (int32_t)c->a->ang[2]);
        if (off <= -0x155 || off >= 0x155)
            bo_push(c, 7, 0x69, 0x32, &e);
        else
            rc_choose_guns(c);
    }
    for (k = 0; k < 3; k++)
        (void)hyr_hover_step(c, &l->hover[k]);
    return 1;
}

/* The hunt: 0 too far off, 1 on its way there, 2 near enough, 3 about the
 * target, 4 away from it with less than a quarter of its hit points left */

/* 0x47BF44 */
static int rc_hunt_cond(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    const int32_t ticks = hyr_dt(c->w);
    int32_t t[3], dist, far_off;
    int k;
    if (!hyr_target_pos(c, t))
        return 0;
    ow_hy_behavior_clear_below_120(&c->a->brain);
    dist = ow_proj_dist_approx(c->a->pos, t);
    if (dist > hyr_wadd(l->range, 0xC80)) {
        l->hunt_kind = 0;
        ow_hy_steer_reset(&l->steer);
        l->en180 = 0;
        l->f168 = 0;
        return 1;
    }
    l->steer.active = 1;
    l->en180 = 1;
    l->f168 = 1;
    if (l->hp <= l->max_hp >> 2) {
        l->hunt_kind = 4;
    } else if (dist > hyr_wadd(l->close_range, 0xC80)) {
        l->hunt_kind = 1;
    } else if (l->hunt_kind != 2) {
        l->hunt_kind = 2;
    } else {
        l->hunt_kind = 3;
        far_off = 32 * (int32_t)(hyr_rand(c) % 150u);
        far_off = 0x7D00 + far_off * hyr_sign(c);
        memcpy(l->hunt_seen_at, t, sizeof l->hunt_seen_at);
        for (k = 0; k < 2; k++) /* two cosines, and four times as far as it would seem */
            l->hunt_point[k] = hyr_wadd(t[k], hyr_wmul(far_off, ow_col_cos_4c5230((int32_t)(hyr_rand(c) % 4096u))) / 1024);
        l->hunt_point[2] = t[2];
        l->hunt_frames = 0;
        l->hunt_wait = (300 + (int32_t)(hyr_rand(c) % 200u)) / ticks;
    }
    return 1;
}

/* 0x47C1BC */
static int rc_hunt_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    const int32_t *p = c->a->pos;
    int32_t t[3], at[3], vel[3] = {0, 0, 0}, level, climb;
    ow_hy_entry e;
    if (!hyr_target_pos(c, t))
        return 0;
    memset(l->rail.fires, 0, 5);
    switch (l->hunt_kind) {
    case 1:
    case 2:
        memcpy(l->hunt_point, t, sizeof l->hunt_point);
        hyr_steer_at_hunt_point(c);
        rc_choose_guns(c);
        break;
    case 3:
        hyr_steer_at_hunt_point(c);
        rc_choose_guns(c);
        l->hunt_frames++;
        break;
    case 4: /* it mends far from its target, and always burns */
        hyr_steer_at_target(c, l->target, l->target_actor, 3);
        rc_choose_guns(c);
        if (ow_proj_dist_approx(p, t) >= 0x7D00 && c->w->frame_count % (uint32_t)(50 / hyr_dt(c->w) + 1) == 0u)
            l->hp += 2;
        bo_beside(c, 0x500, 0x280, at);
        bo_puff(c, at, 0x100, 8);
        break;
    default:
        ow_hy_entry_clear(&e);
        e.rate = 10;
        bo_push(c, 1, 0x64, 0x14, &e);
        return 1;
    }
    memcpy(l->nav_pos, l->steer.point, sizeof l->nav_pos);
    /* it stands 960 above its target, give or take 640 */
    level = hyr_wadd(t[2], 32 * c->a->height);
    climb = hyr_drive(c->w, l->leap_speed);
    if (hyr_wsub(level, 0x280) <= p[2])
        climb = hyr_wadd(level, 0x280) <= p[2] ? hyr_wsub(0, climb) : 0;
    if (l->nav_pos[0] != -1 && l->nav_pos[1] != -1)
        rc_way(c, l->nav_pos, vel);
    vel[2] = climb;
    rc_drive(c, 0, vel);
    if (l->hunt_kind == 4 || ow_proj_dist_approx(t, p) > l->close_range)
        memcpy(t, l->nav_pos, sizeof t);
    if (rc_face(c, t, 13, 0))
        rc_choose_guns(c);
    return 1;
}

/* 0x47C8AC */
static int rc_hunt_end(ow_hy_rule_ctx *c)
{
    const ow_hy_laborer *l = c->l;
    const int32_t *p = c->a->pos;
    int32_t t[3], dist;
    if (!hyr_target_pos(c, t) || (l->hunt_kind != 4 && l->hp <= l->max_hp >> 2))
        return 1;
    dist = ow_proj_dist_approx(p, t);
    switch (l->hunt_kind) {
    case 0:
        return dist <= hyr_wsub(l->range, 0xC80);
    case 1:
        return dist <= hyr_wsub(l->close_range, 0xC80) && l->sight;
    case 2:
        return dist <= 0x1F40 && l->sight;
    case 3:
        return l->hunt_wait < l->hunt_frames || ow_proj_dist_approx(t, l->hunt_seen_at) >= 0x125C ||
               ow_proj_dist_approx(p, l->hunt_point) <= 0x12C0;
    default:
        return l->hp >= l->max_hp >> 1;
    }
}

/* 0x47BACB: it roars when it first sees its target, and then every now and
 * again. On its guns' motion (5) that may come earlier. */
void hyb_rail_car_tail(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    const ow_hy_motion *m = &c->a->motion;
    if (l->hp < 1 || !c->a->has_model)
        return;
    if (l->growl_timer == 0xE1) {
        if (c->w->last_fight != NULL)
            c->w->last_fight(c->w->music_user);
        l->growl_timer--;
    } else if (l->growl_timer == 0 || (l->sight && !l->rail.roared) ||
               (m->now == 5 && m->frame == 1 && l->growl_timer <= 0x7B)) {
        l->growl_sound = l->growl_sound == 0;
        hyr_sound(c, 0x93 + l->growl_sound); /* 0x5299DC */
        l->growl_timer = 60 + (int32_t)(hyr_rand(c) & 63u);
        l->rail.roared = 1;
    } else {
        l->growl_timer--;
    }
    if (m->now == 2 && m->frame == 1)
        hyr_sound(c, 0x96);
}

void ow_hy_boss_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals, int32_t side, int32_t hp, int32_t type)
{
    int i;
    if (l == NULL)
        return;
    hyr_common_init(l, vals, side, hp, type);
    if (type == 1000) { /* 0x41DB60 */
        l->range = 0xC80;
        l->close_range = 0x640;
        ow_hy_steer_init(&l->steer, 0x60); /* hydran_setup's */
        (void)ow_hy_order_add(&l->orders, "patrol and evade", hyr_evade_cond, hyr_evade_run, hyr_evade_end);
        (void)ow_hy_order_add(&l->orders, "hold", hyr_hold_cond, ma_hold_run, hyr_hold_end);
        (void)ow_hy_order_add(&l->orders, "flee", hyr_flee_cond, hyr_flee_run, hyr_flee_end);
        (void)ow_hy_order_add(&l->orders, "freeze", hyr_freeze_cond, ma_freeze_run, hyr_freeze_end);
        return;
    }
    l->range = 0x1F400; /* 0x47AEA0 */
    l->close_range = 0x13880;
    ow_hy_steer_init(&l->steer, 0x280);
    l->steer.probe = l->steer.probe_base = 0x1900;
    l->growl_timer = 0xE1;
    for (i = 0; i < 3; i++) l->hover[i].fresh = 1;
    for (i = 0; i < OW_HY_RAIL_GUNS; i++) {
        static const uint8_t weapon[OW_HY_RAIL_GUNS] = {23, 37, 39, 38, 38, 35};
        l->rail.gun[i].magazine = l->rail.gun[i].capacity = ow_weapon_get(weapon[i])->max_ammo;
    }
    (void)ow_hy_order_add(&l->orders, "patrol and evade", hyr_evade_cond, rc_evade_run, hyr_evade_end);
    (void)ow_hy_order_add(&l->orders, "patrol and defend", hyr_defend_cond, rc_defend_run, hyr_defend_end);
    (void)ow_hy_order_add(&l->orders, "hold", hyr_hold_cond, rc_hold_run, hyr_hold_end);
    (void)ow_hy_order_add(&l->orders, "flee", hyr_flee_cond, hyr_flee_run, hyr_flee_end);
    (void)ow_hy_order_add(&l->orders, "attack", hyr_attack_cond, hyr_attack_run, hyr_attack_end);
    (void)ow_hy_order_add(&l->o184, "hunt", rc_hunt_cond, rc_hunt_run, rc_hunt_end);
}

/* ---- the queens ------------------------------------------------------------- */

#define QN_OPENS  2           /* the shell's +0x17C, as 0x4169B8 goes by it */
#define QN_CLOSES 3
#define QN_FRAMES 10
#define QN_TURN   0x71        /* how far the gun turns in an update: 10 degrees */
#define QN_SINKS  0xA0        /* and how far what is left of her sinks, down to */
#define QN_DEPTH  (-0x1900)

static const int32_t QN_GUN[3] = {0, 0, -0x6A0};    /* where the gun is, below her place */

typedef struct qn_ctx {
    ow_hy_rule_ctx  r;
    ow_hy_queen    *q;
    ow_hy_queens   *all;
} qn_ctx;

int ow_hy_queen_type(int32_t type) { return type == 1170 || type == 1270; }

void ow_hy_queen_cried(ow_hy_queens *all, uint32_t r)
{
    if (all == NULL)
        return;
    all->wait = 20 + (int32_t)(r & 15u);
    all->cry = all->cry > 0 ? all->cry - 1 : 2;
}

static const uint8_t QN_CRIES[3] = {0xA0, 0xA2, 0xA3}; /* 0x5299A4, 0x527E48 */

static void qn_cry(qn_ctx *x)
{
    if (x->all->cry > 2)
        x->all->cry = 2;
    hyr_sound(&x->r, QN_CRIES[x->all->cry]);
    ow_hy_queen_cried(x->all, hyr_rand(&x->r));
}

/* 0x4769A0: the gun's yaw and pitch go to those by a step at most. Returns
 * whether they have been there. */
static int qn_turn(int16_t gun[3], int16_t to[3])
{
    int axis, there = 1;
    ow_body_angles_wrap_i16(gun);
    ow_body_angles_wrap_i16(to);
    for (axis = 2; axis >= 0; axis -= 2) {
        const int32_t d = ow_hy_angle_wrap((int32_t)to[axis] - (int32_t)gun[axis]);
        there &= d == 0;
        gun[axis] = (int16_t)(gun[axis] + (d > QN_TURN ? QN_TURN : d < -QN_TURN ? -QN_TURN : d));
    }
    ow_body_angles_wrap_i16(gun);
    return there;
}

/* 0x475C08, 0x446B50. The second gun of 1270 reaches as far as the two reach on
 * the mean: the product of both ranges stands where the square of its own is
 * meant. */
static void qn_fire(qn_ctx *x)
{
    ow_hy_rule_ctx *c = &x->r;
    ow_hy_laborer *l = c->l;
    hyr_gun guns[2];
    int32_t t[3], from[3], pitch, yaw;
    int i, k;
    hyr_guns_tick(c, guns);
    if (l->hp < 2 || !x->q->ready || !hyr_target_pos(c, t))
        return;
    for (i = 0; i < 2; i++) {
        uint32_t far2 = 0;
        if (!hyr_gun_ready(&guns[i]))
            continue;
        for (k = 0; k < 3; k++) { /* a signed, wrapping sum of squares */
            uint32_t d;
            from[k] = hyr_wadd(c->a->pos[k], x->q->muzzle[k]);
            d = (uint32_t)t[k] - (uint32_t)from[k];
            far2 += d * d;
        }
        if ((int32_t)far2 >= hyr_wmul(guns[0].spec->range, guns[i].spec->range))
            continue;
        hyr_aim_angles(from, t, &pitch, &yaw);
        hyr_shoot(c, &guns[i], QN_GUN, pitch, yaw, t);
    }
}

/* She cries when she is hurt for the first time, and while she is open */
static void qn_cries(qn_ctx *x)
{
    ow_hy_laborer *l = x->r.l;
    x->q->hurt = l->hp < l->last_hp;
    if (x->q->hurt) {
        l->last_hp = l->hp;
        if (!x->all->cried) {
            x->all->cried = 1;
            qn_cry(x);
        }
    }
    if (x->q->open != 0) {
        if (x->all->wait <= 0)
            qn_cry(x);
        x->all->wait--;
        if (x->r.a->has_model) hyr_sounds_go(&x->r, QN_CRIES, 3);
    }
}

/* So many updates she stays open, drawn anew each time */
static int32_t qn_patience(qn_ctx *x)
{
    return (200 + (int32_t)(hyr_rand(&x->r) % 100u)) / hyr_dt(x->r.w);
}

/* 0x476090 and 0x4767D8 (0x447194 and 0x4478DF on Jug).
 * The turn is a write through the last selected part. Switching to
 * another part leaves the earlier one in its last orientation. */
static void qn_write_turn(qn_ctx *x)
{
    const unsigned joint = x->q->joint;
    if (joint == 0 || joint >= 9) return;
    x->all->turned |= (uint16_t)(1u << joint);
    memcpy(x->all->angles[joint], x->q->gun, sizeof x->q->gun);
}

/* The shell opens when she is hurt while her gun is full, and closes again when
 * her time is up and the gun has turned back */
static void qn_shell(qn_ctx *x)
{
    static const int16_t rest[3] = {0x400, 0, 0};
    ow_hy_queen *q = x->q;
    if (q->frame == 0) {
        memcpy(q->gun, rest, sizeof q->gun);
        q->open = 0;
        q->aimed = 0;
        q->open_frames = 0;
    } else if (q->frame == QN_FRAMES - 1) {
        q->open = 1;
        q->open_frames++;
    } else {
        q->open = -1;
    }
    if (q->hurt && x->r.l->magazine == x->r.l->capacity) {
        q->mode = QN_OPENS;
    } else if (qn_patience(x) <= q->open_frames) {
        int16_t to[3] = {0x400, 0, 0};
        if (qn_turn(q->gun, to))
            q->mode = QN_CLOSES;
        qn_write_turn(x);
    }
}

/* 0x4548DC for one point, which no armour takes */
static void qn_lose_one(ow_hy_rule_ctx *c)
{
    if (c->l->hp < 1)
        return;
    c->l->hp--;
    if (c->w->post_event != NULL)
        c->w->post_event(c->w, 1, c->w->unit_id, 2, 0, 0);
    if (c->l->hp < 1 && c->w->die != NULL)
        c->w->die(c->w->die_user);
}

/* Below 30 hit points she burns, below 10 her shell is gone, and below 5 she
 * bursts. What is left then sinks for 41 updates, in which nothing can kill her
 * before it is down. */
static void qn_burn(qn_ctx *x)
{
    ow_hy_rule_ctx *c = &x->r;
    ow_hy_laborer *l = c->l;
    const int32_t *p = c->a->pos;
    int32_t at[3];
    if (l->hp >= 30) {
        x->q->stage = 0;
    } else if (l->hp >= 10) {
        bo_beside(c, 0xB20, 0x780, at);
        at[2] = hyr_wadd(at[2], 0x140);
        bo_puff(c, at, 0xA0, 5);
        bo_maybe_heard(c, 0x4F, at);
        x->q->stage = 1;
    } else if (l->hp >= 5) {
        bo_beside(c, 0xB20, 0x8C0, at);
        x->q->stage = 2;
        bo_puff(c, at, 0x280, 10);
        bo_maybe_heard(c, 0x4F, at);
        bo_maybe_heard(c, 0x54, at);
        x->q->open = 0;
    } else {
        if (!x->all->burst) {
            if (c->w->puff != NULL)
                c->w->puff(c->w->puff_user, p, 0xA00, 0);
            bo_maybe_heard(c, 0x4F, p);
            bo_maybe_heard(c, 0x4E, p);
            bo_maybe_heard(c, 0x54, p);
            if ((hyr_rand(c) & 1u) != 0u)
                hyr_voice(c, OW_HY_THERE, 0x69, p);
            if (c->w->shatter != NULL)
                c->w->shatter(c->w->die_user, 60);
            x->q->stage = 3;
            x->all->burst = 1;
        } else {
            const int deep = x->all->sunk < QN_DEPTH;
            x->q->joint = 6; /* 0x4761E4, the remaining head */
            x->all->sunk = hyr_wsub(x->all->sunk, QN_SINKS);
            if (deep)
                qn_lose_one(c);
            else
                l->hp = 3;
        }
        x->q->open = 0;
    }
}

/* While she is open the gun turns to the target, may shoot when it has pointed
 * at it once, and then sways about */
static void qn_aim(qn_ctx *x)
{
    ow_hy_rule_ctx *c = &x->r;
    ow_hy_queen *q = x->q;
    int32_t mat[9], t[3], d[3], from[3];
    int16_t to[3];
    int k;
    ow_col_angles_to_matrix(c->a->ang, mat);
    ow_col_mat3_mul_vec_t(mat, QN_GUN, q->muzzle);
    if (!hyr_target_pos(c, t) || q->open != 1 || qn_patience(x) <= q->open_frames) {
        q->ready = 0;
        return;
    }
    /* 0x476616 and 0x44771D. The selector index is the part minus one. */
    q->joint = c->l->hp < 30 ? 8 : 3;
    if (q->aimed) {
        q->gun[2] = (int16_t)(q->gun[2] + 5 * hyr_hover_step(c, &c->l->hover[0]));
        q->gun[0] = (int16_t)(q->gun[0] + 5 * hyr_hover_step(c, &c->l->hover[1]));
        ow_body_angles_wrap_i16(q->gun);
        qn_write_turn(x);
        return;
    }
    for (k = 0; k < 3; k++) {
        from[k] = hyr_wadd(c->a->pos[k], q->muzzle[k]);
        d[k] = hyr_wsub(t[k], from[k]);
    }
    ow_col_mat3_mul_vec(mat, d, d);
    ow_hy_vec3_to_angles(d, ow_proj_dist_approx(t, from), to);
    to[1] = 0;
    (void)qn_turn(q->gun, to);
    q->ready = q->aimed = to[0] == q->gun[0] && to[2] == q->gun[2];
    qn_write_turn(x);
}

void ow_hy_queen_tick(ow_hy_laborer *l, ow_hy_actor *a, ow_hy_world *w, uint32_t *seed, int32_t scale)
{
    ow_hy_queens nobody;
    qn_ctx x;
    if (l == NULL || a == NULL || w == NULL || seed == NULL)
        return;
    memset(&nobody, 0, sizeof nobody);
    x.r.l = l;
    x.r.a = a;
    x.r.w = w;
    x.r.seed = seed;
    x.r.scale = scale;
    x.q = &l->queen;
    x.all = w->queens != NULL ? w->queens : &nobody;
    l->shot_signal = l->fire_request = 0;
    if (!hyr_floor_death(&x.r) && l->hp > 0) { /* actor_tick (0x453C1C) */
        if (a->has_model)
            ow_hy_show(a);
        qn_fire(&x);
        hyr_burns(&x.r);
    }
    qn_cries(&x);
    qn_shell(&x);
    qn_burn(&x);
    (void)ow_hy_prio_tick(&l->targeting, &x.r);
    qn_aim(&x);
}

/* 0x4169B8: the model shows the frame, then the shell goes on */
void ow_hy_queen_show(ow_hy_laborer *l, ow_hy_actor *a)
{
    ow_hy_queen *q = &l->queen;
    a->motion.shown = q->stage;
    a->motion.shown_frame = q->frame;
    if (q->mode == QN_OPENS && q->frame < QN_FRAMES - 1)
        q->frame++;
    else if (q->mode == QN_CLOSES && q->frame > 0)
        q->frame--;
}

void ow_hy_queen_shell(const ow_hy_laborer *l, int32_t *damage, int32_t *least)
{
    if (l->queen.open == 1)
        return;
    *damage = *damage >> 2 > 1 ? *damage >> 2 : 1;
    *least = *least >> 2 > 1 ? *least >> 2 : 1;
}

void ow_hy_queen_init(ow_hy_laborer *l, int32_t side, int32_t hp, int32_t type)
{
    if (l == NULL)
        return;
    memset(l, 0, sizeof *l);
    l->type = type;
    l->side = side;
    l->hp = l->max_hp = hp;
    l->last_hp = type == 1270 ? 179 : 119;
    l->range = 0x3E80;
    l->en17c = 1;
    l->hover[0].fresh = l->hover[1].fresh = 1;
    l->queen.mode = QN_CLOSES;
    l->queen.gun[0] = 0x400;
    memcpy(l->queen.muzzle, QN_GUN, sizeof l->queen.muzzle);
    ow_hy_arm(l, 36, type == 1270 ? 34 : -1); /* 1170 has a second one too, but never looks at it */
    hyr_targeting(l, "get target from script", hyr_script_target);
}

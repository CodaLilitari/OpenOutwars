/* OpenOutwars Stage 1 (Item 5): Verified Hook Player Body Physics Core.
 *
 * Line-by-line 64-bit UB-free C11 port of the verified Phase 2 hook routines:
 *   - ow_approach_i32             (0x4C650C, src/hook/angles.c:84-108)
 *   - ow_angle_approach_i16       (0x4C6404, src/hook/mission.c:17023-17057)
 *   - ow_angles_wrap_i16          (0x4C6324, src/hook/vec.c:107-125)
 *   - ow_frame_clock_update       (0x4CC53C/44/5C, src/hook/mission.c:7704-7746)
 *   - ow_kbd_turn_read            (0x42C314, src/hook/mission.c:21855-21894)
 *   - ow_kbd_walk_read            (0x42CAE4, src/hook/mission.c:21897-21918)
 *   - ow_kbd_pitch_read           (0x42D094, src/hook/mission.c:21921-21944)
 *   - ow_kbd_airborne_read        (0x42DD84, src/hook/mission.c:21947-22014)
 *   - ow_player_dead_body_tick    (0x42F568, outwars.exe disassembly)
 *   - ow_player_angles_integrate  (0x42B9D4, src/hook/mission.c:22017-22057)
 *   - ow_player_pos_integrate     (0x42BBCC, src/hook/mission.c:22060-22104)
 *   - ow_player_physics_collide   (0x42F8E0, src/hook/mission.c:22204-22855)
 *   - ow_player_body_control_tick (0x428980, src/hook/mission.c:24065-25370)
 *   - ow_player_world_bounds_check(0x470EA4, src/hook/mission.c:21115-21237)
 *   - ow_player_local_actions_tick(0x46E974 #10, src/hook/mission.c:26028-26180)
 *
 * Strictly pure C11, zero OS/SDL/GL dependencies, 64-bit & WASM32 safe,
 * ASan/UBSan/float-cast-overflow clean.
 */

#include "standalone/ow_body_core.h"
#include "standalone/ow_hydran.h"

#include "standalone/ow_sim.h"

#include <limits.h>
#include <math.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * Portable UB-Free Integer Helpers
 * --------------------------------------------------------------------------- */

static int32_t b_wadd(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a + (uint32_t)b);
}

static int32_t b_wsub(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a - (uint32_t)b);
}

static int32_t b_wneg(int32_t a)
{
    return (int32_t)(0u - (uint32_t)a);
}

static uint32_t b_abs32_u(int32_t v)
{
    return (v < 0) ? (0u - (uint32_t)v) : (uint32_t)v;
}

static int32_t b_abs32(int32_t v)
{
    uint32_t u = b_abs32_u(v);
    return (u > (uint32_t)INT32_MAX) ? INT32_MAX : (int32_t)u;
}

static int32_t b_ashr32(int32_t v, uint32_t shift)
{
    uint32_t sh = shift & 31u;
    uint32_t u = (uint32_t)v;
    if (sh == 0u) return v;
    if (v >= 0) return (int32_t)(u >> sh);
    return (int32_t)((u >> sh) | (~0u << (32u - sh)));
}

static int32_t b_d_to_i32(double d)
{
    if (!isfinite(d)) return 0;
    if (d >= 2147483647.0) return INT32_MAX;
    if (d <= -2147483648.0) return INT32_MIN;
    return (int32_t)d;
}

static int32_t b_rand15(ow_body_rand15_fn rng_fn, void *rng_user)
{
    if (rng_fn != NULL) {
        return rng_fn(rng_user) & 0x7FFF;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Verified Fixed-Point Math (0x4C650C, 0x4C6404, 0x4C6324, 0x483C1F)
 * --------------------------------------------------------------------------- */

int32_t ow_body_approach_i32(int32_t cur, int32_t target, int32_t rate, int32_t scale)
{
    int32_t diff = b_wsub(target, cur);
    int32_t eff_scale = (scale > 0) ? scale : 20;
    int32_t tmp = (int32_t)((uint32_t)diff * (uint32_t)rate);
    int32_t step = (int32_t)((uint32_t)tmp * 20u) / eff_scale / 100;
    int32_t result = b_wadd(cur, step);

    if (result == cur) {
        if (result == target) return result;
        return (diff > 0) ? b_wadd(result, 1) : b_wsub(result, 1);
    }
    if (cur < target) {
        return (result <= target) ? result : target;
    }
    return (result >= target) ? result : target;
}

/* How a camera that looks at the body has to turn for that */
static void camera_aim_at(const ow_body_camera *cam, const int32_t pos[3], int32_t *pitch, int32_t *yaw)
{
    int16_t d[3], flat;
    int k;
    for (k = 0; k < 3; ++k)
        d[k] = (int16_t)b_wsub(pos[k], cam->pos[k]);
    flat = (int16_t)ow_hy_isqrt((uint32_t)((int32_t)d[1] * d[1]) + (uint32_t)((int32_t)d[0] * d[0]));
    if (d[1] == 0) d[1] = 1;
    if (flat == 0) flat = 1;
    *pitch = (int16_t)-ow_col_atan2_fixed(d[2], flat);
    *yaw = ow_col_atan2_fixed(d[0], d[1]);
}

static void camera_turn(ow_body_state *b, int k, int32_t to, int32_t rate, int32_t scale)
{
    b->view[k] = (int16_t)ow_body_angle_approach_i16(b->view[k], to, rate, scale);
}

/* camera_wall_clip (0x4A8458): when something is between the body and the
 * place where the camera wants to be, it wants to be in front of that. */
static void camera_clip(ow_body_camera *cam, const int32_t pos[3], int airborne,
                        const ow_dpc_scene *level, int32_t to[3])
{
    ow_col_ray_result ray;
    int32_t d[3], local[3];
    int k;
    if (level == NULL || !ow_col_hierarchy_raycast(level, pos, to, 0, &ray)) {
        cam->walled = 0;
        return;
    }
    cam->walled++;
    for (k = 0; k < 3; ++k)
        d[k] = b_wsub(ray.hit_pos[k], pos[k]);
    ow_col_mat3_mul_vec(cam->behind, d, local);
    local[1] = local[1] + 0x60 > -0x80 ? -0x80 : local[1] + 0x60;
    ow_col_mat3_mul_vec_t(cam->behind, local, d);
    for (k = 0; k < 3; ++k)
        to[k] = b_wadd(pos[k], d[k]);
    if (!airborne && to[2] < b_wadd(pos[2], 0x60))
        to[2] = b_wadd(pos[2], 0x60);
}

/* From behind: near, far or close. Both Q12 transforms are significant even if
 * neither clamp changes the local coordinates. */
static void camera_follow(ow_body_camera *cam, const int32_t pos[3], ow_body_state *b,
                          const ow_dpc_scene *level, const ow_body_clock *clk)
{
    /* how far behind him, how high above him and how high while it looks
     * steeply up or down, which is from which angle on, and how fast it goes from
     * one height to the other */
    static const struct { int32_t back, height, low, steep, rate; } places[3] = {
        {-0x1E0, 0xA0, 0x40, 0x355, 6}, {-0x300, 0x100, 0x20, 0x2AA, 0x0A}, {-0x140, 0x80, 0x20, 0x355, 6}
    };
    const int32_t scale = clk->scale;
    const int v = cam->view == OW_VIEW_CLOSE ? 2 : cam->view == OW_VIEW_FAR;
    const int looks_on = b->dead || b->quickturn;
    const int16_t aim[3] = {b->aim[0], 0, b->aim[2]};
    int32_t *height = &cam->height[v];
    int32_t local[3], d[3], to[3], pitch, yaw;
    int k;

    ow_col_angles_to_matrix(aim, cam->behind);
    local[0] = 0;
    if (b->dead) {
        local[1] = b->glider_active ? -0x780 : places[1].back;
        local[2] = b->glider_active ? 0x140 : cam->height[1];
    } else {
        const int steep = b->view[0] > places[v].steep || b->view[0] < -places[v].steep;
        *height = ow_body_approach_i32(*height, steep ? places[v].low : places[v].height, places[v].rate, scale);
        local[1] = places[v].back;
        local[2] = *height;
    }
    ow_col_mat3_mul_vec_t(cam->behind, local, d);
    for (k = 0; k < 3; ++k)
        to[k] = b_wadd(pos[k], d[k]);
    camera_clip(cam, pos, b->airborne != 0u, level, to);

    if (b->dead)
        cam->rate = 2;
    else if (cam->walled != 0 || b->glider_active)
        cam->rate = 0x1A;
    else if (clk->frame_count & 7u)
        cam->rate = cam->rate + 1 < 0x5A ? cam->rate + 1 : 0x5A;
    for (k = 0; k < 2; ++k)
        cam->pos[k] = ow_body_approach_i32(cam->pos[k], to[k], cam->rate, scale);
    cam->pos[2] = ow_body_approach_i32(cam->pos[2], to[2], v == 2 ? 0x12 : b->dead ? 2 : 0x1A, scale);

    if (looks_on) {
        camera_aim_at(cam, pos, &pitch, &yaw);
        camera_turn(b, 0, ow_body_angle_wrap_16(pitch), 0x1A, scale);
        camera_turn(b, 1, 0, 2, scale);
        camera_turn(b, 2, ow_body_angle_wrap_16(yaw), b->quickturn ? 0x1A : 6, scale);
    } else {
        int32_t roll = 0;
        for (k = 0; k < 3; ++k)
            d[k] = b_wsub(cam->pos[k], pos[k]);
        ow_col_mat3_mul_vec(cam->behind, d, local);
        if (v != 1 && (cam->walled != 0 || (v == 2 && b->any_collision))) {
            if (local[1] < places[0].back)
                local[1] = ow_body_approach_i32(local[1], places[v].back, 0x1A, scale);
        } else if (v != 1) {
            const int32_t below = v == 0 ? 0xA0 : 0x60, above = v == 0 ? 0x80 : 0x60;
            if (v == 2)
                local[1] = ow_body_approach_i32(local[1], places[2].back, 0x12, scale);
            else if (local[1] < places[0].back)
                local[1] = places[0].back;
            if (local[2] < *height - below) local[2] = *height - below;
            if (local[2] > *height + above) local[2] = *height + above;
        }
        ow_col_mat3_mul_vec_t(cam->behind, local, d);
        for (k = 0; k < 3; ++k)
            cam->pos[k] = b_wadd(pos[k], d[k]);

        b->view_rate = b->glider_roll_lock ? 2 : ow_body_approach_i32(b->view_rate, 0x28, 2, scale);
        if (b->airborne && b->clearance > 0x140 && !b->glider_roll_lock)
            roll = b->glider_flip || b->roll_keys ? b->angles[1] : b->angles[1] >> 1;
        camera_turn(b, 0, (int16_t)(b->aim[0] + (v == 1 ? 0x16 : 0x0B)), b->view_rate, scale);
        camera_turn(b, 1, roll, 6, scale);
        camera_turn(b, 2, ow_body_angle_wrap_16(b->aim[2]), cam->rate, scale);
    }
}

/* From high up behind him, or from where it was dropped */
static void camera_watch(ow_body_camera *cam, const int32_t pos[3], ow_body_state *b,
                         const ow_dpc_scene *level, const ow_body_clock *clk)
{
    static const int32_t high_up[3] = {0, -0xC80, 0x3C0};
    const int32_t scale = clk->scale;
    int32_t pitch, yaw;
    if (cam->view == OW_VIEW_HELICOPTER) {
        const int16_t aim[3] = {0, 0, b->aim[2]};
        int32_t m[9], d[3], to[3];
        int k;
        ow_col_angles_to_matrix(aim, m);
        ow_col_mat3_mul_vec_t(m, high_up, d);
        for (k = 0; k < 3; ++k)
            to[k] = b_wadd(pos[k], d[k]);
        camera_clip(cam, pos, b->airborne != 0u, level, to);
        cam->pos[0] = ow_body_approach_i32(cam->pos[0], to[0], 0x5A, scale);
        cam->pos[1] = ow_body_approach_i32(cam->pos[1], to[1], 0x5A, scale);
        if (!b->glider_roll_lock)
            cam->rate = ow_body_approach_i32(cam->rate, 0x5A, 2, scale);
        cam->pos[2] = ow_body_approach_i32(cam->pos[2], to[2], cam->rate, scale);
    }
    camera_aim_at(cam, pos, &pitch, &yaw);
    pitch = (int16_t)(pitch - (cam->view == OW_VIEW_HELICOPTER ? 0xAA : 0x38));
    camera_turn(b, 0, ow_body_angle_wrap_16(pitch), 0x12, scale);
    camera_turn(b, 1, 0, 2, scale);
    camera_turn(b, 2, ow_body_angle_wrap_16(yaw), 0x28, scale);
}

void ow_body_camera_init(ow_body_camera *cam)
{
    memset(cam, 0, sizeof *cam);
    cam->view = OW_VIEW_NEAR;
    cam->rate = 40;
    cam->height[0] = 160;
    cam->height[1] = 256;
    cam->height[2] = 128;
}

void ow_body_camera_spawn(ow_body_camera *cam, const int32_t pos[3])
{
    memcpy(cam->pos, pos, sizeof cam->pos);
    cam->view = OW_VIEW_NEAR;
}

void ow_body_camera_step(ow_body_camera *cam, const int32_t pos[3], ow_body_state *b,
                         const ow_dpc_scene *level, const ow_body_clock *clk)
{
    int16_t own[3];
    memcpy(own, b->angles, sizeof own);
    if (b->carried) { /* it follows the body, wherever somebody has taken that */
        pos = b->carried_to;
        memcpy(b->angles, b->carried_ang, sizeof b->angles);
    }
    if (cam->view == OW_VIEW_FIRST) {
        cam->pos[0] = pos[0];
        cam->pos[1] = pos[1];
        cam->pos[2] = b_wadd(pos[2], 0x60);
        memcpy(b->view, b->aim, sizeof b->view);
    } else {
        if (cam->view == OW_VIEW_HELICOPTER || cam->view == OW_VIEW_DROP)
            camera_watch(cam, pos, b, level, clk);
        else
            camera_follow(cam, pos, b, level, clk);
        ow_body_angles_wrap_i16(b->view);
    }
    memcpy(b->angles, own, sizeof b->angles);
    if (b->view_jolt) {
        b->view[0] = (int16_t)(b->view[0] + b->view_jolt);
        b->view_jolt = -(b->view_jolt * 2 / 3);
    }
}

void ow_body_camera_key(ow_body_camera *cam, const ow_body_state *b, int key)
{
    if (b->dead) { /* 0x434007 */
        if (cam->view == OW_VIEW_FIRST) cam->view = OW_VIEW_NEAR;
        return;
    }
    if (key != OW_VIEW_KEY_NONE && !cam->key_down) {
        if (key == OW_VIEW_KEY_PREVIOUS)
            cam->view = cam->view - 1 < OW_VIEW_FIRST ? OW_VIEW_FIRST : cam->view - 1;
        else if (key == OW_VIEW_KEY_NEXT)
            cam->view = cam->view + 1 > OW_VIEW_DROP ? OW_VIEW_DROP : cam->view + 1;
        else
            cam->view = OW_VIEW_FIRST + key - OW_VIEW_KEY_FIRST;
    }
    cam->key_down = key != OW_VIEW_KEY_NONE;
}

static void camera_haze(ow_body_camera *cam, int32_t fog, int32_t reach)
{
    if (cam->hazy) {
        cam->fog = fog;
        cam->reach = reach;
    }
}

void ow_body_camera_place(ow_body_camera *cam, const ow_body_state *b, int close, int was_wet)
{
    if (b->in_water && b->water_frames == 1)
        camera_haze(cam, 150, 200);
    else if (was_wet && !b->in_water)
        camera_haze(cam, 300, 400);
    if (close && cam->view != OW_VIEW_CLOSE && cam->view != OW_VIEW_FIRST) {
        cam->outside = cam->view;
        cam->view = OW_VIEW_CLOSE;
        cam->rate = 1;
        camera_haze(cam, 300, 400);
    } else if (!close && cam->view == OW_VIEW_CLOSE) {
        cam->view = cam->outside;
        cam->rate = 2;
        camera_haze(cam, 1400, 1500);
    }
}

void ow_body_camera_wings(ow_body_camera *cam, int open)
{
    cam->height[0] += open ? 0x20 : -0x20;
    cam->height[1] += open ? 0x40 : -0x40;
}

int32_t ow_body_angle_approach_i16(int32_t cur, int32_t tgt, int32_t rate, int32_t scale)
{
    int32_t diff = tgt - cur;
    int32_t eff_scale = (scale > 0) ? scale : 20;
    int32_t step, next;

    while (diff >= 0x7FF) diff -= 0xFFF;
    while (diff < -0x7FF) diff += 0xFFF;

    if ((cur > 0x400 && tgt < -0x400) || (cur < -0x400 && tgt > 0x400)) {
        tgt = cur + diff;
    }

    step = (int32_t)(((int64_t)diff * (int64_t)rate * 20) / (int64_t)eff_scale) / 100;
    next = cur + step;

    if (next == cur) {
        if (cur != tgt) {
            next = (diff > 0) ? (cur + 1) : (cur - 1);
        }
    } else if (cur < tgt) {
        if (next > tgt) next = tgt;
    } else {
        if (next < tgt) next = tgt;
    }

    while (next >= 0x7FF) next -= 0xFFF;
    while (next < -0x7FF) next += 0xFFF;
    return next;
}

int16_t ow_body_angle_wrap_16(int32_t a)
{
    if (a > 0x7FE || a < -0x7FF) {
        /* Bounded reduction to avoid long loops on extreme inputs */
        int32_t r = a % 0xFFF;
        if (r > 0x7FE)  r -= 0xFFF;
        if (r < -0x7FF) r += 0xFFF;
        return (int16_t)r;
    }
    return (int16_t)a;
}

void ow_body_angles_wrap_i16(int16_t a[3])
{
    int i;
    for (i = 0; i < 3; i++) {
        a[i] = ow_body_angle_wrap_16((int32_t)a[i]);
    }
}

int16_t ow_body_mis_deg_to_ow(int32_t deg)
{
    int32_t d = deg % 360;
    int32_t a;
    if (d < 0) d += 360;
    a = (int32_t)(((int64_t)d << 12) / 360);
    return (int16_t)a;
}

/* ---------------------------------------------------------------------------
 * Frame Clock (0x52CEC0..CC, 0xF8FFE8..F8FFF0, mission.c:7704-7746)
 * --------------------------------------------------------------------------- */

void ow_body_frame_clock_reset(ow_body_clock *clk)
{
    if (clk == NULL) return;
    clk->dt_ticks    = 2;
    clk->scale       = 20;
    clk->fps         = 20;
    clk->frames_60hz = 0.0f;
    clk->seconds     = 0.0f;
    clk->frame_count = 0u;
}

void ow_body_frame_clock_update(ow_body_clock *clk, int32_t explicit_dt_ticks, uint32_t dt_us)
{
    if (clk == NULL) return;
    if (dt_us == 0u) {
        /* Tick 0 before first ow_frame_clock_update: PE defaults! */
        clk->dt_ticks    = (explicit_dt_ticks > 0) ? explicit_dt_ticks : 2;
        clk->scale       = 20;
        clk->fps         = 20;
        clk->frames_60hz = 0.0f;
        clk->seconds     = 0.0f;
        return;
    }

    {
        uint32_t fps_u = 1000000u / dt_us;
        int32_t scale = (fps_u > 70u) ? 70 : (int32_t)fps_u;
        int32_t calc_dt;
        float f60;

        if (scale < 12) scale = 12;
        calc_dt = 70 / scale;
        if (calc_dt < 1) calc_dt = 1;

        f60 = (float)((double)dt_us * 0.00006);
        if (f60 == 0.0f) f60 = 0.01f;

        clk->fps         = (int32_t)fps_u;
        clk->scale       = scale;
        clk->dt_ticks    = (explicit_dt_ticks > 0) ? explicit_dt_ticks : calc_dt;
        clk->frames_60hz = f60;
        clk->seconds     = (float)((double)dt_us * 0.000001);
        if (clk->seconds == 0.0f) clk->seconds = 0.01f;
        if (clk->seconds > 0.5f) clk->seconds = 0.5f;
        clk->frame_count++;
    }
}

/* ---------------------------------------------------------------------------
 * Body Initialization & Suit Parameters (0x42EC80..0x42EFA4)
 * --------------------------------------------------------------------------- */

static void body_set_suit_params(ow_body_state *b, int suit_cls)
{
    int32_t run_spd;
    switch (suit_cls) {
    case 0: /* Infantry */
    case 1: /* Scout */
        run_spd = 0x410;
        break;
    case 2: /* Combat */
        run_spd = 0x360;
        break;
    case 3: /* Assault */
        run_spd = 0x2A0;
        break;
    case 4: /* Dreadnaut */
        run_spd = 0x310;
        break;
    default:
        run_spd = 0x410;
        break;
    }

    b->dead_glider_accel = 0x20;
    b->walk_speed        = 0x90;
    b->run_speed         = run_spd;
    b->strafe_speed      = 0x120;
    b->air_speed         = run_spd + 0x120;
    b->glider_max        = 0x8D0;
    b->terminal_fall     = 0xEB0;
    b->roll_accel        = 0xBB8;
    b->ground_yaw_rate   = 0x1C40;
    b->glider_pitch_rate = 0x1C40;
    b->glider_roll_rate  = 0x1100;
    b->air_yaw_rate      = 0x1C40;
}

void ow_body_init_for_suit(ow_body_state *b, int suit_cls,
                           const int32_t pos[3], const int16_t angles_ow[3],
                           int start_glider)
{
    int k;
    if (b == NULL) return;
    memset(b, 0, sizeof(*b));
    b->initialized  = 1;
    b->glider_latch = 1u;
    /* 0x42EE5A starts wait7 directly via 0x414E5C, with no delay.
     * Both idle counters start at zero. */
    b->posture      = 24u;
    b->posture_rate = 8;
    b->ground_z     = OW_COL_NO_GROUND_Z;
    b->clearance    = 0;
    body_set_suit_params(b, suit_cls);

    /* prev_pos stays (0, 0, 0): what he meets in his first step, he meets on the
     * way from there. */
    if (pos != NULL)
        for (k = 0; k < 3; k++) b->last_safe_pos[k] = pos[k];
    if (angles_ow != NULL) {
        for (k = 0; k < 3; k++) {
            /* 0 to 4095 as the mission has it: his first step still goes by that,
             * and one in the air goes on by it until he comes down */
            b->angles[k]      = angles_ow[k];
            b->move_angles[k] = angles_ow[k];
            b->view[k]        = angles_ow[k]; /* 0x472CE6 */
        }
    }
    b->view_rate = 2;
    ow_col_angles_to_matrix(b->angles, b->rot);
    ow_col_angles_to_matrix(b->move_angles, b->move_rot);
    /* Whatever way he faces, his first tick's probes come from angles of zero,
     * and to a visual that stands as it was made: not turned, 0xFFF for one. */
    b->obj_rot[0] = b->obj_rot[4] = b->obj_rot[8] = 0xFFF;

    if (start_glider) {
        /* 0x42EDAC / 0x472D09: ANUB03 glider start: wings deployed, vy = 0x2F0 (752).
         * That he is in the air is found out in the first step. */
        b->glider_active   = 1u;
        b->wide            = 1u;
        b->glider_anim_cnt = 6; /* 0x472D14: nearly open */
        b->vel[1]          = 0x2F0;
    }
}

void ow_body_comes_back(ow_body_state *b, int suit_cls, const int32_t pos[3], const int16_t angles_ow[3], int start_glider)
{
#define LEAVES(field) memcpy(&b->field, &was.field, sizeof b->field)
    ow_body_state was;
    if (b == NULL) return;
    was = *b;
    ow_body_init_for_suit(b, suit_cls, pos, angles_ow, start_glider);
    memcpy(b->bounce_flags + 2, was.bounce_flags + 2, sizeof b->bounce_flags - 2u); /* +0x11 to +0x16 */
    LEAVES(glider_stalled);  /* +0x22 */
    LEAVES(quickturn);       /* +0x2A */
    LEAVES(firing);          /* +0x30 */
    LEAVES(fall_dmg_raw);    /* +0x39 */
    LEAVES(quickturn_cnt);   /* +0x68 */
    LEAVES(bent);            /* +0x234 */
    LEAVES(death_posture);   /* +0x24E */
    LEAVES(aim);             /* +0x268 */
    LEAVES(move_angles);     /* +0x270 */
    LEAVES(prev_pos);        /* +0x278: so he meets on his first step what there is on the way from where he lay */
    LEAVES(prev_angles);     /* +0x284 */
    LEAVES(move_rot);        /* +0x2BC */
    LEAVES(clearance);       /* +0x2EC */
    LEAVES(ground_z);        /* +0x2F0 */
    LEAVES(last_safe_pos);   /* +0x2F4 */
    LEAVES(view_rate);       /* +0x38C */
    LEAVES(view_jolt);       /* +0x394 */
    LEAVES(ramp_query);      /* +0x398 */
    LEAVES(aim_off);         /* +0x51C */
    LEAVES(obj_rot);         /* his figure's, +0xB4: his first step's probes face the way he lay */
    /* And what there is one of, outside of his record */
    LEAVES(fidget_index);    /* 0x643260 */
    LEAVES(squeeze);         /* 0x6488DC */
    LEAVES(glider_latch);    /* 0x527C34 */
    LEAVES(aim_free);        /* 0x656DAC */
    LEAVES(aim_key);         /* 0x527B40 */
    LEAVES(nose_by_mouse);   /* 0x6488D7 */
    LEAVES(speaks);          /* 0x723658 */
    LEAVES(falls_crying);    /* 0x723659 */
#undef LEAVES
}

/* 0x43448B to 0x434722, the key 0x30 */
int ow_body_toggle_glider(ow_body_state *b, int key_down, int has_wings)
{
    const int pressed = key_down && b->glider_latch;
    b->glider_latch = key_down ? 0u : 1u;
    if (!pressed) return 0;
    if (b->glider_active) {
        /* not while he is upside down, turns over or looks steeply up or down */
        if (b->glider_inverted || b->glider_roll_lock || b->glider_flip || b_abs32((int32_t)b->angles[0]) >= 0x320)
            return 0;
        b->glider_active = 0u;
        b->roll_l = b->roll_r = 0u;
        b->airborne = 1u;
        b->air_frames = 0;
        memcpy(b->move_angles, b->angles, sizeof b->move_angles);
        return -1;
    }
    b->glider_active = has_wings != 0;
    b->glider_anim_cnt = 0;
    return has_wings != 0;
}

/* ---------------------------------------------------------------------------
 * Internal Sub-Routines Matching src/hook/mission.c
 * --------------------------------------------------------------------------- */

/* c181_glider_flip_angles (mission.c:24027-24062) */
static void body_glider_flip_angles(ow_body_state *b, int sub_roll_262)
{
    int16_t pitch = b->angles[0];
    b->ang_vel[0]      = 0;
    b->glider_roll_lock = 1u;
    if (pitch < 0) {
        b->angles[0] = (int16_t)(-0x800 - (int32_t)pitch);
    } else {
        b->angles[0] = (int16_t)(0x800 - (int32_t)pitch);
    }
    b->angles[2] = (int16_t)(uint16_t)((uint16_t)b->angles[2] + 0x800u);
    if (sub_roll_262) {
        b->angles[1] = (int16_t)(uint16_t)((uint16_t)b->angles[1] - 0x800u);
    } else {
        b->angles[1] = (int16_t)(uint16_t)((uint16_t)b->angles[1] + 0x800u);
    }
    /* and the chase camera with it, its roll the other way */
    b->view[0] = (int16_t)((b->view[0] < 0 ? -0x800 : 0x800) - (int32_t)b->view[0]);
    b->view[1] = (int16_t)(uint16_t)((uint16_t)b->view[1] + (sub_roll_262 ? 0x800u : 0xF800u));
    b->view[2] = (int16_t)(uint16_t)((uint16_t)b->view[2] + 0x800u);
}

static void body_sound(const ow_body_control_context *ctx, int begins, int32_t id, int32_t number, int32_t volume)
{
    if (ctx != NULL && ctx->sound != NULL) ctx->sound(ctx->user, ctx->slot, begins, id, number, volume);
}

/* 0x42F568: player_dead_body_tick (from outwars.exe disassembly) */
static void body_dead_tick(ow_body_state *b, const int32_t pos[3], int32_t scale, const ow_body_control_context *ctx,
                           int32_t jets)
{
    if (b->killzone_hit != 0u) b->hidden = 1u;
    if (b->hidden != 0u) return;
    if (b->glider_active != 0u) {
        int32_t vy = b_wadd(b->vel[1], b->dead_glider_accel * 2);
        int32_t lim = b->glider_max * 2;
        b->vel[1] = (vy > lim) ? lim : vy;
        return;
    }

    b->ang_vel[0] = 0;
    b->ang_vel[1] = 0;
    b->ang_vel[2] = ow_body_approach_i32(b->ang_vel[2], 0, 10, scale);
    b->angles[0]  = (int16_t)ow_body_approach_i32((int32_t)b->angles[0], 0, 10, scale);
    b->angles[1]  = (int16_t)ow_body_approach_i32((int32_t)b->angles[1], 0, 10, scale);
    b->vel[0]     = ow_body_approach_i32(b->vel[0], 0, 10, scale);
    /* Exact 0x42F64A quirk: passes updated vel[0] into approach -> vel[1] */
    b->vel[1]     = ow_body_approach_i32(b->vel[0], 0, 10, scale);

    if (b->airborne != 0u && b_wsub(pos[2], 0x60) > b->ground_z) {
        int32_t vz = b_wsub(b->vel[2], 0x40);
        int32_t vmin = b_wneg(b->terminal_fall);
        b->vel[2] = (vz < vmin) ? vmin : vz;
    } else {
        b->vel[2] = 0;
    }
    body_sound(ctx, 0, 0x52, jets, -1);
    b->jet_active = 0u;
    if (b->death_posture == 18u && ctx != NULL && ctx->loses != NULL) ctx->loses(ctx->user, ctx->slot);
}

/* 0x42B9D4: player_angles_integrate (mission.c:22017-22057) */
static void body_angles_integrate(ow_body_state *b, float frames_60hz)
{
    double dt_d = ((double)frames_60hz > 10.0) ? 10.0 : (double)frames_60hz;
    float sc = (float)(dt_d * (1.0 / 3.0));
    int k;

    if (b->in_water != 0u) {
        for (k = 0; k < 3; k++) {
            double df = (double)b->ang_vel[k] * (double)sc * (double)0.015625f;
            int16_t step = (int16_t)b_d_to_i32(df);
            b->angles[k] = (int16_t)((int32_t)b->angles[k] + b_ashr32((int32_t)step, 1u));
        }
    } else {
        for (k = 0; k < 3; k++) {
            double df = (double)b->ang_vel[k] * (double)sc * (double)0.015625f;
            b->angles[k] = (int16_t)b_d_to_i32((double)b->angles[k] + df);
        }
    }

    ow_body_angles_wrap_i16(b->angles);
    ow_col_angles_to_matrix(b->angles, b->rot);
    ow_col_angles_to_matrix(b->move_angles, b->move_rot);
}

/* 0x42BBCC: player_pos_integrate (mission.c:22060-22104) */
static void body_pos_integrate(ow_body_state *b, int32_t pos[3],
                               float frames_60hz, int32_t scale)
{
    double dt_d = ((double)frames_60hz > 10.0) ? 10.0 : (double)frames_60hz;
    float sc = (float)(dt_d * (1.0 / 3.0));
    int32_t loc_d[3], wld_d[3];
    int k;

    if (b->dead != 0u) {
        loc_d[0] = ow_body_approach_i32(b->vel[0], 0, 40, scale) / 16;
        loc_d[1] = ow_body_approach_i32(b->vel[1], 0, 40, scale) / 16;
        loc_d[2] = b_d_to_i32((double)b->vel[2] * (double)sc * (double)0.0625f);
    } else if (b->in_water != 0u) {
        for (k = 0; k < 3; k++) {
            int32_t dv = b_d_to_i32((double)b->vel[k] * (double)sc * (double)0.0625f);
            loc_d[k] = b_ashr32(dv, 1u);
        }
    } else {
        for (k = 0; k < 3; k++) {
            loc_d[k] = b_d_to_i32((double)b->vel[k] * (double)sc * (double)0.0625f);
        }
    }

    /* Exact 0x4C6684 (ow_mat3_mul_vec_t) */
    ow_col_mat3_mul_vec_t(b->move_rot, loc_d, wld_d);
    for (k = 0; k < 3; k++) {
        pos[k] = b_wadd(pos[k], wld_d[k]);
    }
}

/* p180_accum_push (mission.c:22120-22133) */
static void body_accum_push(int32_t acc[3], const int32_t push[3])
{
    int k;
    for (k = 0; k < 3; k++) {
        int32_t pv = push[k];
        int32_t av = acc[k];
        if (b_abs32_u(pv) > b_abs32_u(av)) {
            if (pv > 0 && av >= 0) acc[k] = pv;
            else if (pv < 0 && av <= 0) acc[k] = pv;
        }
    }
}

/* p180_slide_push_turn (mission.c:22135-22154) */
static void body_slide_push_turn(ow_body_state *b, const ow_col_hit *hit,
                                 int turn_l_key, int turn_r_key,
                                 int32_t scale, int32_t acc[3])
{
    int16_t slide[3];
    int32_t push[3];

    ow_col_slide_response(b->vel[1], b->angles[2],
                          (int)b->walk_flag, (int)b->run_flag,
                          (int)b->airborne, (int)b->glider_active,
                          b->walk_speed, b->run_speed, b->glider_max,
                          hit->normal, slide);
    ow_col_collide_push_vec(hit, push);
    body_accum_push(acc, push);

    if (slide[0] > 0xDAC) {
        b->glider_crash = 1u;
    }
    if (!turn_l_key && !turn_r_key && b->vel[1] >= b->walk_speed) {
        b->angles[2] = (int16_t)ow_body_angle_approach_i16(
            (int32_t)b->angles[2], (int32_t)slide[1], 10, scale);
    }
}

static void body_hurt(const ow_body_control_context *ctx, ow_body_hurt source, int raw, int minimum)
{
    if (ctx != NULL && ctx->hurt != NULL)
        ctx->hurt(ctx->user, ctx->slot, (int)source, raw, minimum);
}

static void body_place(const ow_body_control_context *ctx, ow_body_place what, int32_t number)
{
    if (ctx != NULL && ctx->place != NULL) ctx->place(ctx->user, ctx->slot, (int)what, number);
}

/* 0x42F8E0: player_physics_collide (mission.c:22204-22855) */
static void body_physics_collide(ow_body_state *b, int32_t pos[3],
                                 int turn_l_key, int turn_r_key,
                                 int32_t scale, int32_t dt_ticks,
                                 const ow_dpc_scene *scene,
                                 const ow_ramps_world *ramps,
                                 ow_body_rand15_fn rng_fn, void *rng_user,
                                 const ow_body_control_context *ctx, ow_body_tick_events *ev)
{
    ow_col_part part;
    ow_col_hit hits[OW_COL_MAX_PROBES];
    ow_col_point_query_result pq;
    int32_t prev_rot[9];
    int32_t prev_pos_lifted[3];
    int32_t acc_vec[3] = { 0, 0, 0 };
    int32_t *pinch_vec = b->squeeze;
    int pinch_fl = 0;
    int k;

    b->any_collision = 0u;
    b->glider_crash  = 0u;
    memset(hits, 0, sizeof(hits));
    memset(&pq, 0, sizeof(pq));

    /* Stage 1: world_point_query zone triggers (mission.c:22227-22469) */
    if (scene != NULL) {
        if (scene->raw_data != NULL) {
            uint32_t z;
            ow_col_world_point_query(scene, pos, &pq);
            for (z = 0u; z < pq.count; z++)
                if (pq.tells >> z & 1u) body_place(ctx, OW_BODY_PLACE_TELLS, (int32_t)pq.node_offsets[z]);
        } else if (scene->volume_count > 0u) {
            uint32_t vi;
            for (vi = 0u; vi < scene->volume_count && pq.count < OW_COL_MAX_VOL_HITS; vi++) {
                if (ow_dpc_volume_contains(&scene->volumes[vi], pos)) {
                    pq.tags[pq.count] = (int16_t)scene->volumes[vi].special_id;
                    pq.subs[pq.count] = (int16_t)scene->volumes[vi].instance;
                    pq.count++;
                }
            }
        }
        if (pq.count > 0u) {
            int32_t t0 = (int32_t)pq.tags[0];
            int32_t t1 = (pq.count > 1u) ? (int32_t)pq.tags[1] : 0;
            int32_t z;

            /* Water (0x1644) / Acid (0x1648) */
            if (t0 == 0x1644 || t1 == 0x1644 || t0 == 0x1648 || t1 == 0x1648) {
                b->in_water = 1u;
                b->water_frames = (int16_t)(b->water_frames + 1);
                ev->in_water = 1;
                if ((uint16_t)b->water_frames == 1u) body_place(ctx, OW_BODY_PLACE_SPLASH, 0);
                if (t0 == 0x1648 || t1 == 0x1648) {
                    ev->in_acid = 1;
                    if (b_rand15(rng_fn, rng_user) < 0x800) {
                        ev->acid_dmg = 1;
                        body_hurt(ctx, OW_BODY_HURT_ACID, 1, 1);
                    }
                }
            } else {
                if (b->in_water != 0u) body_place(ctx, OW_BODY_PLACE_SPLASH, 0);
                b->in_water = 0u;
                b->water_frames = 0;
            }

            /* Currents / wind (0x1649/4A/4B) & updraft (0x164C) */
            if (t0 == 0x1649 || t1 == 0x1649) b->vel[2] = b_wsub(b->vel[2], 0x10);
            if (t0 == 0x164A || t1 == 0x164A) b->vel[2] = b_wsub(b->vel[2], 0x20);
            if (t0 == 0x164B || t1 == 0x164B) b->vel[2] = b_wsub(b->vel[2], 0x30);
            if (t0 == 0x164C || t1 == 0x164C) {
                ev->in_updraft = 1;
                if (b->glider_active != 0u) {
                    b->in_updraft = 1u;
                    b->vel[2] = ow_body_approach_i32(b->vel[2], b->air_speed, 10, scale);
                }
            } else {
                b->in_updraft = 0u;
            }

            if (t0 == 0x1645 || t1 == 0x1645) ev->close_view = 1;

            /* Lava (0x1647) & Killzone (0x15E1) */
            if (t0 == 0x1647 || t1 == 0x1647) {
                ev->in_lava = 1;
                body_hurt(ctx, OW_BODY_HURT_OTHER, dt_ticks / 2 + 1, dt_ticks / 4 + 1);
            }
            if (t0 == 0x164E || t1 == 0x164E) body_place(ctx, OW_BODY_PLACE_AREA, 0x164E);
            if (t0 == 0x164F || t1 == 0x164F) body_place(ctx, OW_BODY_PLACE_AREA, 0x164F);
            if (t0 == 0x15E1 || t1 == 0x15E1) {
                b->killzone_hit = 1u;
                ev->in_killzone = 1;
                body_hurt(ctx, OW_BODY_HURT_OTHER, 500, 500);
            }
            for (z = 0; z < 2; z++) body_place(ctx, OW_BODY_PLACE_BASE, z + (t0 == 0xC21 + z || t1 == 0xC21 + z ? 2 : 0));
            /* whichever of the two places it is, the number is the first one's */
            if (t0 == 0x1B63 || t1 == 0x1B63) body_place(ctx, OW_BODY_PLACE_DOOR, pq.subs[0]);
            if (t0 == 0x1B69 || t1 == 0x1B69) body_place(ctx, OW_BODY_PLACE_LOCK, pq.subs[0]);
            if (t0 == 0x1B6B || t1 == 0x1B6B) body_place(ctx, OW_BODY_PLACE_SHUT, 3);
            if (t0 == 0x1B68 || t1 == 0x1B68) body_place(ctx, OW_BODY_PLACE_LIFT, 0);
        } else {
            if (b->in_water != 0u) body_place(ctx, OW_BODY_PLACE_SPLASH, 0);
            b->in_water     = 0u;
            b->water_frames = 0;
            b->in_updraft   = 0u;
            body_place(ctx, OW_BODY_PLACE_BASE, 0);
            body_place(ctx, OW_BODY_PLACE_BASE, 1);
        }
    }

    /* Stage 2: part_collide_world (0x4EAFF0)
     * Retail 0x42F8E0 copies pos into obj+0xEC (mission.c:22475), while obj+0xB4
     * still holds the previous tick's rotation matrix: player_sim_tick (0x47117C)
     * copies body+0x28C there after the body tick (mission.c:26336), and 0x42B9D4 built +0x28C from
     * the integrated angles before that tick's collision turned the player
     * (mission.c:22054). So the probes face last tick's integrated angles
     * (obj_rot), while the swept previous pose uses the post-collision angles. */
    ow_col_setup_player_part(&part, pos, b->prev_angles, ctx != NULL && ctx->other ? b->wide : b->glider_active);
    memcpy(part.rot, b->obj_rot, sizeof(part.rot));
    ow_col_angles_to_matrix(b->prev_angles, prev_rot);
    prev_pos_lifted[0] = b->prev_pos[0];
    prev_pos_lifted[1] = b->prev_pos[1];
    prev_pos_lifted[2] = b_wadd(b->prev_pos[2], b->airborne != 0u ? 0x40 : 0x20);
    ow_col_part_collide_world(scene, &part, prev_rot, prev_pos_lifted, 1, hits);

    ow_col_collide_crowd(ctx != NULL ? ctx->crowd : NULL, ctx != NULL ? ctx->slot : 0, &part, prev_rot, prev_pos_lifted, hits);
    if (hits[3].hit != 0) ev->left = hits[3].normal[2];

    /* Stage 3: what he has walked into, and the end of a dead glider (mission.c:22490-22559) */
    {
        static const int16_t things[3] = {0xAFA, 0xAFB, 0xAF2};
        int t;
        for (t = 0; t < 3; t++) {
            for (k = 0; k < 5 && !(hits[k].hit != 0 && hits[k].special_id == things[t]); k++) {}
            if (k < 5) body_place(ctx, OW_BODY_PLACE_THING, t);
        }
    }
    for (k = 0; k < 6; k++) {
        if (hits[k].hit == 0) continue;
        if (hits[k].special_id >= 2500 && hits[k].special_id < 3000) {
            body_place(ctx, OW_BODY_PLACE_ITEM, hits[k].special_id);
            return;
        }
        if (hits[k].special_id == 0x1B65) body_place(ctx, OW_BODY_PLACE_KEY, 0);
        if (b->dead != 0u && b->glider_active != 0u) {
            body_slide_push_turn(b, &hits[k], turn_l_key, turn_r_key, scale, acc_vec);
            b->vel[0] = b->vel[1] = b->vel[2] = 0;
            b->ang_vel[0] = b->ang_vel[1] = b->ang_vel[2] = 0;
            if (b_rand15(rng_fn, rng_user) < 0x1F40) { /* 0x430606: a burst and its smoke, near him */
                static const int32_t FAR[3] = {100, 100, 300}; /* 0x427C28 divides by them */
                const int32_t size = (b_rand15(rng_fn, rng_user) & 1) != 0 ? 0x300 : 0x480;
                int32_t at[3];
                int smoke, n;
                for (smoke = 0; smoke < 2; smoke++) {
                    for (n = 0; n < 3; n++) {
                        const int up = b_rand15(rng_fn, rng_user) & 1;
                        const int32_t off = b_rand15(rng_fn, rng_user) / FAR[n];
                        at[n] = b_wadd(pos[n], up ? off : -off);
                    }
                    if (ctx != NULL && ctx->burns != NULL)
                        ctx->burns(ctx->user, ctx->slot, at, smoke ? size / 2 : size, smoke);
                }
            }
            return;
        }
    }

    /* Stage 4: normal filtering, pinch checks, bounceback (mission.c:22563-22645) */
    if (hits[0].hit != 0 && hits[0].normal[2] <= 0) hits[0].hit = 0;
    if (b->glider_active == 0u) {
        if (hits[3].hit != 0 && hits[3].normal[2] < OW_COL_WALKABLE_NZ) hits[3].hit = 0;
        if (hits[1].hit != 0 && hits[1].normal[2] < OW_COL_WALKABLE_NZ) hits[1].hit = 0;
        if (hits[2].hit != 0 && hits[2].normal[2] < OW_COL_WALKABLE_NZ) hits[2].hit = 0;
    }
    if (hits[4].hit != 0 && hits[4].normal[2] > 0) hits[4].hit = 0;

    /* Pinch checks */
    if (hits[0].hit != 0 && hits[4].hit != 0 &&
        (b_abs32(b_wsub(hits[0].normal[0], hits[4].normal[0])) > 0xC00 ||
         b_abs32(b_wsub(hits[0].normal[1], hits[4].normal[1])) > 0xC00) &&
        hits[0].normal[2] > 0) {
        pinch_vec[0] = b_ashr32(b_wadd(hits[0].normal[0], hits[4].normal[0]), 2u);
        pinch_vec[1] = b_ashr32(b_wadd(hits[0].normal[1], hits[4].normal[1]), 2u);
        pinch_fl = 1;
    }
    if (hits[1].hit != 0 && hits[3].hit != 0 && hits[2].hit == 0 &&
        (b_abs32(b_wsub(hits[1].normal[0], hits[3].normal[0])) > 0xC00 ||
         (b_abs32(b_wsub(hits[1].normal[1], hits[3].normal[1])) > 0xC00 &&
          hits[3].normal[2] > -0x800))) {
        pinch_vec[0] = b_ashr32(b_wadd(hits[1].normal[0], hits[3].normal[0]), 2u);
        pinch_vec[1] = b_ashr32(b_wadd(hits[1].normal[1], hits[3].normal[1]), 2u);
        pinch_fl = 1;
    }
    if (hits[2].hit != 0 && hits[3].hit != 0 && hits[1].hit == 0 &&
        (b_abs32(b_wsub(hits[2].normal[0], hits[3].normal[0])) > 0xC00 ||
         (b_abs32(b_wsub(hits[2].normal[1], hits[3].normal[1])) > 0xC00 &&
          hits[3].normal[2] > -0x800))) {
        pinch_vec[0] = b_ashr32(b_wadd(hits[2].normal[0], hits[3].normal[0]), 2u);
        pinch_vec[1] = b_ashr32(b_wadd(hits[2].normal[1], hits[3].normal[1]), 2u);
        pinch_fl = 1;
    }
    if (hits[2].hit != 0 && hits[1].hit != 0) {
        pinch_vec[0] = b_ashr32(b_wadd(hits[2].normal[0], hits[1].normal[0]), 2u);
        pinch_vec[1] = b_ashr32(b_wadd(hits[2].normal[1], hits[1].normal[1]), 2u);
        pinch_fl = 1;
    }

    /* Bounceback flags: body[0x0F..0x16] -> bounce_flags[0..7] */
    if (hits[0].hit != 0 && (b->bounce_flags[5] != 0u || b->bounce_flags[7] != 0u)) {
        int32_t vy = b->vel[1];
        if (vy >= 0 && hits[0].normal[2] > 0) {
            int32_t nv = -b_ashr32(vy, 1u);
            if (nv >= -0x400) nv = -0x400;
            b->vel[1] = nv;
        }
        pinch_fl = 1;
    }
    if (hits[1].hit != 0 && (b->bounce_flags[1] != 0u || b->bounce_flags[3] != 0u)) {
        int32_t vy = b->vel[1];
        if (vy >= 0) {
            int32_t nv = -b_ashr32(vy, 1u);
            if (nv >= -0x400) nv = -0x400;
            b->vel[1] = nv;
        }
        pinch_fl = 1;
    }
    if (hits[2].hit != 0 && (b->bounce_flags[0] != 0u || b->bounce_flags[2] != 0u)) {
        int32_t vy = b->vel[1];
        if (vy >= 0) {
            int32_t nv = -b_ashr32(vy, 1u);
            if (nv >= -0x400) nv = -0x400;
            b->vel[1] = nv;
        }
        pinch_fl = 1;
    }
    b->bounce_flags[6] = b->bounce_flags[4]; b->bounce_flags[4] = 0u; /* 0x15 = 0x13 */
    b->bounce_flags[7] = b->bounce_flags[5]; b->bounce_flags[5] = 0u; /* 0x16 = 0x14 */
    b->bounce_flags[2] = b->bounce_flags[0]; b->bounce_flags[0] = 0u; /* 0x11 = 0x0F */
    b->bounce_flags[3] = b->bounce_flags[1]; b->bounce_flags[1] = 0u; /* 0x12 = 0x10 */

    /* Resolve hit 0 (head), hit 3 (front), hit 1 (left), hit 2 (right) */
    if (hits[0].hit != 0) {
        b->any_collision   = 1u;
        b->bounce_flags[4] = 1u; /* 0x13 */
        body_slide_push_turn(b, &hits[0], turn_l_key, turn_r_key, scale, acc_vec);
        if (b->airborne != 0u && b->vel[2] > 0 && hits[0].normal[2] > 0x555) {
            b->vel[2] = b_wneg(b->vel[2]);
        }
        if (b->glider_active != 0u && hits[0].normal[2] > 0x555) {
            b->ang_vel[0] = 0xB40;
            b->imp[2]     = b_wneg(b->walk_speed);
        }
    }
    if (hits[3].hit != 0) {
        b->any_collision = 1u;
        body_slide_push_turn(b, &hits[3], turn_l_key, turn_r_key, scale, acc_vec);
        if (b->glider_active != 0u) {
            int32_t nz = hits[3].normal[2];
            if (nz < -0x71)     b->ang_vel[0] = -0xB40;
            else if (nz > 0x71) b->ang_vel[0] = 0xB40;
        }
    }
    if (hits[1].hit != 0) {
        b->any_collision   = 1u;
        b->bounce_flags[0] = 1u; /* 0x0F */
        body_slide_push_turn(b, &hits[1], turn_l_key, turn_r_key, scale, acc_vec);
        if (b->airborne != 0u) {
            b->vel[0] = b->walk_speed;
        }
    }
    if (hits[2].hit != 0) {
        b->any_collision   = 1u;
        b->bounce_flags[1] = 1u; /* 0x10 */
        body_slide_push_turn(b, &hits[2], turn_l_key, turn_r_key, scale, acc_vec);
        if (b->airborne != 0u) {
            b->vel[0] = b_wneg(b->walk_speed);
        }
    }

    /* Stage 5: apply accumulated push, ground raycast & ramps, floor hit 4 (mission.c:22692-22855) */
    if (b->any_collision != 0u) {
        for (k = 0; k < 3; k++) {
            pos[k]    = b_wadd(pos[k], acc_vec[k]);
            b->imp[k] = b_ashr32(acc_vec[k], 8u);
        }
    }

    {
        int32_t p_lo[3], p_hi[3];
        int32_t lift = 0;
        ow_col_ray_result ray;
        ow_col_ramp_ground rg;

        p_lo[0] = pos[0];
        p_lo[1] = pos[1];
        p_lo[2] = b_wsub(pos[2], 0x280);

        if (b->vel[2] <= 0 && hits[0].hit == 0) {
            lift = 0x60;
            if (b->vel[2] <= -0x750) lift += 0x100;
            pos[2] = b_wadd(pos[2], lift);
        }

        p_hi[0] = pos[0];
        p_hi[1] = pos[1];
        p_hi[2] = b_wadd(pos[2], 0x40);

        if (scene != NULL && ow_col_hierarchy_raycast(scene, p_hi, p_lo, 0, &ray)) {
            if (ray.normal[2] < OW_COL_WALKABLE_NZ) {
                b->ground_z = ray.hit_pos[2];
            } else {
                b->ground_z = OW_COL_NO_GROUND_Z;
                if (hits[4].hit != 0) {
                    b->imp[0] = b_wneg(b_ashr32(ray.normal[0], 7u));
                    b->imp[1] = b_wneg(b_ashr32(ray.normal[1], 7u));
                }
            }
        } else {
            b->ground_z = OW_COL_NO_GROUND_Z;
        }

        memset(&rg, 0, sizeof(rg));
        if (ramps != NULL && ramps->loaded) {
            (void)ow_col_ramps_query(ramps, &b->ramp_query, pos, &rg);
        }

        if (lift != 0) {
            pos[2] = b_wsub(pos[2], lift);
        }

        if (rg.found != 0 && rg.ground_z > b->ground_z &&
            (int32_t)rg.normal[2] < OW_COL_WALKABLE_NZ) {
            b->ground_z = rg.ground_z;
        }
        b->clearance = b_wsub(b_wsub(pos[2], b->ground_z), OW_COL_FEET_CLEARANCE);
    }

    /* Floor hit 4 (mission.c:22765-22804) */
    if (hits[4].hit != 0) {
        int16_t slide[3];
        int32_t push4[3];
        b->any_collision   = 1u;
        b->bounce_flags[5] = 1u; /* 0x14 */
        ow_col_slide_response(b->vel[1], b->angles[2],
                              (int)b->walk_flag, (int)b->run_flag,
                              (int)b->airborne, (int)b->glider_active,
                              b->walk_speed, b->run_speed, b->glider_max,
                              hits[4].normal, slide);
        (void)slide;
        ow_col_collide_push_vec(&hits[4], push4);
        ev->hf_hit     = 1;
        ev->hf_depth   = hits[4].depth;
        ev->hf_push[0] = push4[0];
        ev->hf_push[1] = push4[1];
        ev->hf_push[2] = push4[2];

        if (hits[4].normal[2] < OW_COL_WALKABLE_NZ &&
            b->ground_z > pos[2] && b->vel[2] <= 0) {
            pos[2]       = b_wadd(b->ground_z, OW_COL_FEET_CLEARANCE);
            b->clearance = 0;
            if (b->airborne != 0u) {
                int32_t vz = b->vel[2];
                b->landed_flag = 1u;
                if (vz < -1504) {
                    b->fall_dmg_raw = (uint8_t)(-((vz * 100 / 235) / 16));
                }
            }
            b->airborne = 0u;
        } else if (b->ground_z < pos[2]) {
            for (k = 0; k < 3; k++) {
                pos[k] = b_wadd(pos[k], push4[k]);
            }
        }
        /* Original quirk at 0x43134A: reads the front probe's normal, whether
         * that has met anything or not (0x4EB05C clears the rest of it) */
        if (b->glider_active != 0u) {
            int32_t nz3 = hits[3].hit != 0 || ctx == NULL ? hits[3].normal[2] : ctx->left;
            if (nz3 < -0x71)     b->ang_vel[0] = -0xB40;
            else if (nz3 > 0x71) b->ang_vel[0] = 0xB40;
        }
    }

    if (pinch_fl != 0) {
        b->imp[0] = b_wneg(b_ashr32(pinch_vec[0], 8u));
        b->imp[1] = b_wneg(b_ashr32(pinch_vec[1], 8u));
        b->imp[2] = b_wneg(b_ashr32(pinch_vec[2], 8u));
    }

    for (k = 0; k < 3; k++) {
        pos[k] = b_wadd(pos[k], b->imp[k]);
    }
    for (k = 0; k < 3; k++) {
        b->imp[k] = ow_body_approach_i32(b->imp[k], 0, 10, scale);
    }

    /* Glider crash (mission.c:22826-22851) */
    if (b->glider_crash != 0u && b->glider_active != 0u) {
        ev->glider_crashed  = 1;
        body_hurt(ctx, OW_BODY_HURT_CRASH, 20, 1);
        b->angles[0]        = 0;
        b->angles[1]        = 0;
        b->ang_vel[0]       = 0;
        b->ang_vel[1]       = 0;
        b->ang_vel[2]       = 0;
        b->glider_roll_lock = 0u;
        b->glider_inverted  = 0u;
        b->glider_flip      = 0u;
        b->roll_l           = 0u;
        b->roll_r           = 0u;
        b->glider_active    = 0u;
        b->wide             = 0u;
        /* if they had stalled (+0x22), the next ones begin that way */
    }

    if (b->any_collision == 0u) {
        b->last_safe_pos[0] = pos[0];
        b->last_safe_pos[1] = pos[1];
        b->last_safe_pos[2] = pos[2];
    }
}

/* The suits' motions, a man's and a woman's (motion.ff, slot maps at 0x5278E0
 * and 0x527958): how many frames, two ticks each at a rate of 8. */
static const uint16_t BODY_MOTION_FRAMES[2][30] = {
    {221, 14, 14, 14, 33, 35, 18, 19, 17, 20, 61, 66, 39, 77, 26,
     36, 65, 124, 90, 55, 141, 233, 114, 89, 136, 136, 133, 131, 93, 233},
    {326, 17, 17, 17, 28, 20, 17, 17, 18, 20, 45, 115, 28, 81, 42,
     36, 49, 241, 111, 61, 189, 262, 61, 43, 60, 360, 240, 490, 311, 306}
};

int ow_body_motion_loops(int clip) /* what motion_load (0x414F30) leaves at +0x17C */
{
    return clip != 3 && clip != 10 && clip != 12 && clip < 15;
}

static int body_wrap_angle(int angle)
{
    if (angle > 2047) angle -= 4096;
    if (angle < -2048) angle += 4096;
    return angle;
}

int32_t ow_body_motion_pose(ow_motion_pose *pose, const ow_mc_motion *motion, int clip, int32_t time, int32_t rate)
{
    const int loops = ow_body_motion_loops(clip), frames = (int)motion->frame_count;
    const int32_t period = (frames * 2 - 1) * 8 / rate, ticks = 16 / rate;
    const ow_mc_frame *a = motion->frames, *b = motion->frames;
    int32_t frame, part, whole;
    double on;
    int i, k;
    if (time >= period) time = loops ? time - period : period;
    if (time < 0) { /* still on its way from the motion before (0x414FE0) */
        for (i = 0; i < OW_MOTION_JOINTS; i++)
            for (k = 0; k < 3; k++) {
                const int d = body_wrap_angle(a->bone_angles[i][k] - pose->turned[i][k]);
                pose->turned[i][k] = (int16_t)(pose->turned[i][k] + (int)((double)d * (double)0.35f));
            }
        for (k = 0; k < 3; k++) pose->pos[k] = (int16_t)((pose->pos[k] + a->root_pos[k]) / 2);
        return time;
    }
    frame = time / ticks < frames ? time / ticks : frames - 1;
    a += frame;
    if (frame + 1 < frames)
        b = a + 1;
    else if (!loops)
        b = a;
    on = (double)((float)(time % ticks) / (float)ticks);
    for (i = 0; i < OW_MOTION_JOINTS; i++)
        for (k = 0; k < 3; k++) { /* 0x415134 */
            const int d = body_wrap_angle(b->bone_angles[i][k] - a->bone_angles[i][k]);
            pose->turned[i][k] = (int16_t)body_wrap_angle(a->bone_angles[i][k] + (int)((double)d * on));
        }
    /* The place of the first (0x415578) is always half way to the next one at
     * every second tick, however fast the motion goes. From the last frame it
     * goes back to the first one, whether the motion does or not, in what the
     * period leaves. (There the original can lose a unit: a 523rd of 81 and 522
     * of them do not quite make 81 again.) */
    b     = frame + 1 < frames ? a + 1 : motion->frames;
    whole = frame + 1 < frames ? 2 : period - 2;
    part  = whole > 0 ? time % 2 : 0;
    if (whole < 1) whole = 1;
    for (k = 0; k < 3; k++)
        pose->pos[k] = (int16_t)((a->root_pos[k] * (whole - part) + b->root_pos[k] * part) / whole);
    return time;
}

static int32_t body_posture_period(const ow_body_state *b)
{
    const int32_t rate = b->posture_rate > 0 ? b->posture_rate : 8;
    return (BODY_MOTION_FRAMES[b->motion_female != 0u][b->posture] * 2 - 1) * 8 / rate;
}

/* The player checks 0x415B0C on the incoming motion before starting a
 * new one. Looping clips always qualify, one-shots must reach their end. */
static int body_posture_ready(const ow_body_state *b)
{
    return b->posture < 30u &&
           (ow_body_motion_loops(b->posture) || b->posture_time >= body_posture_period(b));
}

int32_t ow_body_motion_delay(int clip)
{
    static const uint8_t delay[30] = { /* 0x5277D0 */
        15, 0, 0, 15, 4, 4, 0, 0, 4, 4, 1, 4, 0, 30, 30,
        0, 0, 0, 0, 0, 0, 30, 30, 30, 15, 30, 30, 30, 30, 30
    };
    return clip >= 0 && clip < 30 ? delay[clip] : 0;
}

/* He has come down on his feet: slower than at a walk, or the way he goes is more than 0xAA away
 * from where he looks, and he stands (0x41666D). Returns the motion for it. */
static uint8_t body_lands(ow_body_state *b)
{
    const int32_t dyaw = b_abs32(b_abs32((int32_t)b->angles[2]) - b_abs32((int32_t)b->move_angles[2]));
    b->landed_flag = 0u;
    if (b->vel[1] >= b->walk_speed && dyaw <= 0xAA) return 10u;
    b->vel[1] = 0;
    return 12u;
}

/* 0x416434. Posture selection participates in the gameplay random stream
 * even in a headless simulation. */
static uint8_t body_posture_pick(ow_body_state *b, int32_t dt,
                                 ow_body_rand15_fn rng_fn, void *rng_user, ow_body_tick_events *ev)
{
    const uint8_t was = b->posture;
    uint8_t next = was;
    if (b->dead != 0u) {
        if (b->dead_init != 0u) {
            b->dead_init = 0u;
            next = b->death_posture;
        }
        if (b->clearance <= 0x60 && was == 14u) next = 15; /* he has come down */
        return next;
    }
    if (!b->airborne) {
        if (b->walk_flag) next = b->back_flag ? 5u : 4u;
        if (b->run_flag) next = b->back_flag ? 9u : 8u;
        if (b->strafe_l) next = 6u;
        else if (b->strafe_r) next = 7u;
        if (b->strafe_l || b->strafe_r) b->posture_rate = 11;
        if (!b->walk_flag && !b->run_flag && !b->back_flag && !b->turn_l && !b->turn_r &&
            !b->strafe_l && !b->strafe_r && !b->quickturn &&
            (body_posture_ready(b) || (b->firing && b->vel[1] == 0))) next = 0;
        if (b->stop_anim_flag && !b->quickturn && b->vel[1] > 0) {
            next = 10;
            b->stop_anim_flag = 0;
        }
        if (b->quickturn && dt >= b->quickturn_cnt) next = 3;
    }
    if (b->jet_active || (b->airborne && b->clearance > 160)) next = 11;
    if (!b->airborne && (b->turn_l || b->turn_r)) {
        if (was == 0 || was >= 21) next = 1;
        if (was == 10 && body_posture_ready(b)) next = b->turn_r ? 2u : 1u;
    }
    if (b->landed_flag) next = body_lands(b);
    if (b->glider_active) next = 13;
    if (b->fall_death_timer_4612 || b->held) next = 14;

    if (!b->glider_active && b->idle_time >= b->idle_limit && body_posture_ready(b)) {
        int pick = b_rand15(rng_fn, rng_user) & 3;
        if (b->idle_time >= 7200u) {
            pick += b->fidget_index + 1;
            if (pick > 8) pick -= 8;
        }
        b->fidget_index = (uint8_t)pick;
        /* 0x416767 adds a jittered interval. The common tail at 0x4168C9
         * replaces this tentative limit even for clips without a voice. */
        b->idle_limit = (uint16_t)(b->idle_limit + 120 + (b_rand15(rng_fn, rng_user) & 511));
        next = (uint8_t)(21 + pick);
        if (pick >= 4) {
            /* The headless path has no active QMIXER channel (0x4D32AC).
             * At 0x41686C only male wait8 chooses a second voice. */
            static const int voice[2][5] = {{34, 32, 33, 41, 0}, {32, 33, 31, 41, 34}};
            ev->idle_voice = voice[b->motion_female != 0u][pick - 4];
            if (pick == 7 && !b->motion_female && (b_rand15(rng_fn, rng_user) & 1))
                ev->idle_voice = 31;
        }
        b->idle_limit = (uint16_t)(b->idle_time + 300 + (b_rand15(rng_fn, rng_user) >> 6));
    }
    return next;
}

void ow_body_motion_begin(ow_body_state *b, int clip)
{
    b->posture      = (uint8_t)clip;
    b->posture_time = -ow_body_motion_delay(clip);
}

/* motion_advance (0x41580C) */
static void body_motion_goes_on(ow_body_state *b, int32_t dt)
{
    const int32_t period = body_posture_period(b);
    if (b->posture_time >= period)
        b->posture_time = ow_body_motion_loops(b->posture) ? b->posture_time - period : period;
    b->posture_time = b_wadd(b->posture_time, dt);
}

/* That choice, and then the motion itself, which advances at 0x47117C (0x41580C)
 * after it, unlike the independent marine idle clock. */
static void body_posture_step(ow_body_state *b, int input, int32_t dt,
                              ow_body_rand15_fn rng_fn, void *rng_user, ow_body_tick_events *ev)
{
    uint8_t next;
    if (input) {
        b->idle_time = 0;
        b->idle_limit = 600;
    } else {
        b->idle_time = (uint16_t)(b->idle_time + (uint16_t)dt);
    }
    b->posture_rate = 8;
    next = body_posture_pick(b, dt, rng_fn, rng_user, ev);
    if (next != b->posture)
        b->posture_new = 1u;
    else if (next != 0u || !b->firing) /* one who stands and fires begins again and again */
        b->posture_new = 0u;
    if (b->posture_new) ow_body_motion_begin(b, next);
    if (b->in_water && !b->dead) b->posture_rate >>= 1;
    body_motion_goes_on(b, dt);
}

/* ---------------------------------------------------------------------------
 * The mouse and the keys (0x4289AF to 0x428C1C)
 * --------------------------------------------------------------------------- */

/* What turns him one way or the other: 1 from a key, or as far as the mouse has gone, which
 * counts before the keys. One count of it alone does nothing but keep him from what he does when
 * nothing turns him. The original has a byte for it. More than 127 in an update turned him any
 * way there, and does not here. */
typedef struct body_press {
    int32_t by;
    int     mouse;
} body_press;

static body_press body_pressed(int key, int32_t mouse)
{
    const body_press p = {mouse != 0 ? mouse : key != 0, mouse != 0};
    return p;
}

static ow_body_mouse body_mouse(int32_t dx, int32_t dy)
{
    const int32_t most = 1000; /* half a turn */
    ow_body_mouse m;
    if (dx > most) dx = most;
    if (dx < -most) dx = -most;
    if (dy > most) dy = most;
    if (dy < -most) dy = -most;
    m.left  = dx < 0 ? -dx : 0;
    m.right = dx > 0 ? dx : 0;
    m.up    = dy < 0 ? -dy : 0;
    m.down  = dy > 0 ? dy : 0;
    return m;
}

/* He leans to the side to which the mouse turns him, the more the faster it goes */
static void body_lean_by_mouse(ow_body_state *b, int right, int32_t by, int32_t most, int32_t scale)
{
    const int32_t lean = ((by < most ? by : most) << 12) / 360;
    b->angles[1] = (int16_t)ow_body_approach_i32(b->angles[1], right ? -lean : lean, 10, scale);
}

/* On foot (0x42D930): two 4096ths of a turn for each count */
static void body_turn_by_mouse(ow_body_state *b, const body_press turn[2], int32_t scale)
{
    int k;
    b->angles[2]  = (int16_t)(b->angles[2] + 2 * (turn[1].by - turn[0].by));
    b->ang_vel[2] = 0;
    b->turn_l     = turn[0].by != 0;
    b->turn_r     = turn[1].by != 0;
    if (b->own_eyes || (b->airborne == 0u && b->walk_speed >= b->vel[1])) return;
    for (k = 0; k < 2; k++)
        if (turn[k].by != 0) body_lean_by_mouse(b, k, turn[k].by, b->airborne != 0u ? 85 : 42, scale);
}

/* The same by the keys (0x42DD84). In a grip the last ones go on (0x42AC1C). */
static void body_turn_by_keys(ow_body_state *b, int left, int right, int adrift, int32_t scale)
{
    /* he does not lean in the view from his eyes (0x42DDEC) */
    const int leans = (!b->own_eyes || adrift) && (b->airborne != 0u || b->vel[1] > b->walk_speed);
    const int32_t rate = b->airborne != 0u ? b->air_yaw_rate : b->ground_yaw_rate;
    int k;
    b->turn_l = left && !right;
    b->turn_r = right != 0;
    for (k = 0; k < 2; k++) {
        if (!(k ? right : left)) continue;
        b->ang_vel[2] = ow_body_approach_i32(b->ang_vel[2], k ? rate : -rate, b->airborne != 0u ? 10 : 6, scale);
        if (leans)
            b->angles[1] = (int16_t)ow_body_approach_i32((int32_t)b->angles[1], k ? -0x1DD : 0x1DD,
                                                         adrift && k && b->airborne != 0u ? 6 : 10, scale); /* 0x42ACD7 */
    }
}

/* With his wings out (0x42BF94): one for each count, and up to a third less the faster he flies */
static void body_bank_by_mouse(ow_body_state *b, int32_t bank[2], int32_t scale)
{
    int k;
    for (k = 0; k < 2; k++) bank[k] -= bank[k] * b->vel[1] / b->glider_max / 3;
    b->angles[2]  = (int16_t)(b->angles[2] + bank[1] - bank[0]);
    b->ang_vel[2] = 0;
    for (k = 0; k < 2; k++) {
        if (bank[k] == 0 || b->glider_inverted || b->glider_roll_lock || b->glider_flip) continue;
        b->ang_vel[1] = 0;
        body_lean_by_mouse(b, k, bank[k], 85, scale);
    }
}

/* And by the keys (0x42C314). Upside down neither does anything. */
static void body_bank_by_keys(ow_body_state *b, int left, int right, int32_t scale)
{
    const int16_t rate = (int16_t)(b->air_yaw_rate - ((b->air_yaw_rate * b->vel[1]) / b->glider_max) / 3);
    int k;
    for (k = 0; k < 2; k++) {
        if (!(k ? right : left)) continue;
        b->ang_vel[2] = ow_body_approach_i32(b->ang_vel[2], k ? rate : -(int32_t)rate, 10, scale);
        if (b->glider_roll_lock || b->glider_flip) continue;
        b->ang_vel[1] = 0;
        b->angles[1]  = (int16_t)ow_body_approach_i32((int32_t)b->angles[1], k ? -0x31C : 0x31C, 10, scale);
    }
}

/* Where he aims (0x46F2C5 to 0x46F658): the mouse, or how far it has gone down when nothing else
 * has taken that, and the keys take it away from where he looks, up to 88 degrees. In a grip he can
 * only bring it back. */
static void body_aims(ow_body_state *b, uint64_t keys, int32_t down, int adrift, int32_t scale)
{
    const int32_t step = 8 * (scale > 0 && scale < 60 ? 60 / scale : 1), most = 1000; /* 0x47119B */
    int k;
    if (b->death_timer_4610 != 0) {
        /* he is dead */
    } else if ((keys & OW_SIM_ACT_AIM_CENTER) != 0u) {
        memset(b->aim_off, 0, sizeof b->aim_off);
    } else if (b->aim_only || b->aim_free) {
        b->aim_off[0] += b->look.down - b->look.up;
        b->aim_off[2] += b->look.right - b->look.left;
    } else if (!adrift) {
        b->aim_off[0] += down;
        if ((keys & OW_SIM_ACT_AIM_UP) != 0u) b->aim_off[0] -= step;
        if ((keys & OW_SIM_ACT_AIM_DOWN) != 0u) b->aim_off[0] += step;
        if ((keys & OW_SIM_ACT_AIM_LEFT) != 0u) b->aim_off[2] -= step;
        if ((keys & OW_SIM_ACT_AIM_RIGHT) != 0u) b->aim_off[2] += step;
    }
    for (k = 0; k < 3; k++) {
        if (b->aim_off[k] > most) b->aim_off[k] = most;
        if (b->aim_off[k] < -most) b->aim_off[k] = -most;
        b->aim[k] = (int16_t)(b->angles[k] + b->aim_off[k]);
    }
}

/* ---------------------------------------------------------------------------
 * Main Control Tick: 0x428980 (player_body_control_tick, mission.c:24065-25370)
 * --------------------------------------------------------------------------- */

void ow_body_control_tick(ow_body_state *b,
                          int32_t pos[3],
                          int32_t *fuel_inout,
                          int32_t max_fuel,
                          int jets_enabled,
                          int anti_jump_active,
                          uint64_t actions,
                          int32_t mouse_dx,
                          int32_t mouse_dy,
                          int is_local_slot,
                          const ow_body_clock *clk,
                          const ow_dpc_scene *scene,
                          const ow_ramps_world *ramps,
                          ow_body_rand15_fn rng_fn,
                          void *rng_user,
                          const ow_body_control_context *ctx,
                          ow_body_tick_events *out_ev)
{
    ow_body_tick_events ev_local;
    ow_body_tick_events *ev = (out_ev != NULL) ? out_ev : &ev_local;
    int32_t dt_ticks = (clk != NULL && clk->dt_ticks > 0) ? clk->dt_ticks : 2;
    int32_t scale    = (clk != NULL && clk->scale > 0)    ? clk->scale    : 20;
    float   f60      = (clk != NULL)                      ? clk->frames_60hz : 0.0f;
    uint32_t fcnt    = (clk != NULL)                      ? clk->frame_count : 0u;
    int32_t fuel     = (fuel_inout != NULL) ? *fuel_inout : 0;
    const uint64_t keys = actions;
    ow_body_mouse mouse = body_mouse(mouse_dx, mouse_dy);

    /* Action byte mappings matching src/hook/trace.c:952-975 & mission.c:24087-24112 */
    int k_walk   = ((actions & OW_SIM_ACT_CROUCH) != 0u) ? 1 : 0; /* body[0x3A] */
    int k_jet    = ((actions & OW_SIM_ACT_JUMP)   != 0u && jets_enabled && !anti_jump_active) ? 1 : 0; /* body[0x3B] */
    int k_fwd    = ((actions & OW_SIM_ACT_FORWARD)      != 0u) ? 1 : 0;
    int k_back   = ((actions & OW_SIM_ACT_BACK)         != 0u) ? 1 : 0;
    int k_strf_l = ((actions & OW_SIM_ACT_STRAFE_LEFT)  != 0u) ? 1 : 0;
    int k_strf_r = ((actions & OW_SIM_ACT_STRAFE_RIGHT) != 0u) ? 1 : 0;

    int gliding, adrift, n, turned[2], turns;
    int32_t down;
    body_press turn[2], nose[2]; /* to the left and to the right, and up (+0x47) and down (+0x48) */
    /* The number under which his jets are heard (0x42AA26, 0x42F6B1). Under 1 they
     * fall silent once, under the others in every update (0x42A225, 0x42B12A). */
    int32_t slot, jets;

    memset(ev, 0, sizeof(*ev));
    ev->left = ctx != NULL ? ctx->left : 0;
    if (b == NULL || pos == NULL) return;
    gliding = b->glider_active != 0u;
    /* 0x47117C ticks somebody who is held on input slot 1, which is a player
     * on the network and in single player nobody: no key is down, but what
     * the last ones have set in motion goes on, his fuel stands still
     * (0x429C8E, 0x42A8F8), and he does not look around. */
    adrift = b->held != 0u || (ctx != NULL && ctx->other);
    slot   = ctx != NULL ? ctx->slot : 0;
    jets   = is_local_slot && !adrift ? 1 : slot + 10;

    /* While he only aims with it, the mouse does nothing else */
    if (!adrift && (keys & OW_SIM_ACT_AIM_TOGGLE) != 0u) {
        if (b->aim_key == 0u) b->aim_free = b->aim_free == 0u;
        b->aim_key = 1u;
    } else {
        b->aim_key = 0u;
    }
    b->aim_only = !adrift && (keys & OW_SIM_ACT_AIM_ONLY) != 0u;
    if (b->aim_only || b->aim_free) {
        b->look = adrift ? body_mouse(0, 0) : mouse;
        mouse   = body_mouse(0, 0);
    }
    down = gliding ? 0 : mouse.down - mouse.up; /* on foot nothing else takes that */
    /* +0x43 and +0x44 are the keys of somebody on foot. Whoever falls to his death still has them,
     * and they keep him from being turned along what he touches (0x428C1D). */
    turned[0] = !gliding && !adrift && ((keys & OW_SIM_ACT_TURN_LEFT) != 0u || mouse.left != 0);
    turned[1] = !gliding && !adrift && ((keys & OW_SIM_ACT_TURN_RIGHT) != 0u || mouse.right != 0);
    if (ctx != NULL && ctx->helpless) {
        actions = 0u;
        mouse   = body_mouse(0, 0);
        k_walk  = k_jet = k_fwd = k_back = k_strf_l = k_strf_r = 0;
    }

    turn[0] = body_pressed((actions & (gliding ? OW_SIM_ACT_BANK_LEFT : OW_SIM_ACT_TURN_LEFT)) != 0u, mouse.left);
    turn[1] = body_pressed((actions & (gliding ? OW_SIM_ACT_BANK_RIGHT : OW_SIM_ACT_TURN_RIGHT)) != 0u, mouse.right);
    nose[0] = body_pressed((actions & OW_SIM_ACT_NOSE_UP) != 0u, mouse.down);
    nose[1] = body_pressed((actions & OW_SIM_ACT_NOSE_DOWN) != 0u, mouse.up);
    if (gliding) {
        k_fwd    = nose[0].by != 0;
        k_back   = nose[1].by != 0;
        k_strf_l = (actions & OW_SIM_ACT_ROLL_LEFT) != 0u;
        k_strf_r = (actions & OW_SIM_ACT_ROLL_RIGHT) != 0u;
        if (k_back && !adrift) b->nose_by_mouse = (uint8_t)nose[1].mouse;
    }
    if (adrift) {
        turn[0]  = body_pressed(b->turn_l, 0);
        turn[1]  = body_pressed(b->turn_r && (gliding || !b->turn_l), 0);
        nose[0]  = body_pressed(b->pitch_u, 0);
        nose[1]  = body_pressed(b->pitch_d, 0);
        k_strf_l = gliding ? b->roll_l : b->strafe_l;
        k_strf_r = gliding ? b->roll_r : b->strafe_r;
        k_fwd    = gliding ? b->pitch_u : (b->walk_flag || b->run_flag) && !b->back_flag;
        k_back   = gliding ? b->pitch_d : b->back_flag;
        k_walk   = !gliding && b->walk_flag;
        k_jet    = b->jet_active;
    }
    b->roll_keys = (uint8_t)(gliding && !adrift && (k_strf_l || k_strf_r));

    /* Movement control: Glider (body[0x05] != 0) vs Walking/Jumpjet (body[0x05] == 0).
     * What reads a pair of opposite keys (0x42C314, 0x42CAE4, 0x42D094 and
     * 0x42DD84), or the mouse, takes both of them, but it is called for each that is down. */
    if (b->glider_active != 0u) {
        if (b->dead != 0u) {
            body_dead_tick(b, pos, scale, ctx, is_local_slot ? 1 : slot + 10);
        } else {
            /* To the left and to the right (0x428C53 to 0x428E35) */
            int32_t bank[2] = {turn[0].by, turn[1].by};
            if (adrift) {
                b->turn_l = b->turn_l && !b->glider_inverted;
                b->turn_r = b->turn_r && !b->glider_inverted;
                body_bank_by_keys(b, b->turn_l, b->turn_r, scale);
                turns = b->turn_l || b->turn_r;
            } else {
                for (n = 0; n < 2; n++) {
                    const int banks = bank[n] != 0 && !b->glider_inverted;
                    *(n ? &b->turn_r : &b->turn_l) = (uint8_t)banks;
                    if (banks && bank[n] > 1) {
                        body_bank_by_mouse(b, bank, scale);
                    } else if (banks && !turn[n].mouse) {
                        bank[0] = turn[0].by;
                        bank[1] = turn[1].by;
                        body_bank_by_keys(b, bank[0] != 0, bank[1] != 0, scale);
                    }
                }
                turns = turn[0].by != 0 || turn[1].by != 0;
            }

            if (!turns) {
                if (b->ang_vel[2] != 0) {
                    b->ang_vel[2] = ow_body_approach_i32(b->ang_vel[2], 0, 0x1A, scale);
                }
                if (!k_strf_l && !k_strf_r) {
                    b->angles[1] = (int16_t)ow_body_approach_i32((int32_t)b->angles[1], 0, 0x0A, scale);
                }
            }

            /* Up (0x47, the action 0x29) and down (0x48, 0x28): 0x42CAE4, mission.c:21897-21918 & 24169-24252 */
            if (b->glider_inverted == 0u) {
                b->pitch_u = k_fwd && !k_walk;
                b->pitch_d = k_back != 0;
                for (n = 0; n < 2; n++) {
                    /* with both keys down his nose goes up, and that twice as fast */
                    const int up = b->pitch_u != 0u && (n == 0 || !adrift);
                    if (!(n ? b->pitch_d : b->pitch_u)) continue;
                    if (nose[n].by > 1) {
                        b->angles[0]  = (int16_t)(b->angles[0] + nose[1].by - nose[0].by);
                        b->ang_vel[0] = ow_body_approach_i32(b->ang_vel[0], 0, 10, scale);
                    } else if (!nose[n].mouse) {
                        b->ang_vel[0] = ow_body_approach_i32(b->ang_vel[0], up ? -b->glider_pitch_rate : b->glider_pitch_rate,
                                                             10, scale);
                    }
                }
                /* Exact 0x428980 line 24228: damps vpitch when neither yaw key is held! */
                if (!turns && b->ang_vel[0] != 0 &&
                    b->glider_stalled == 0u && b->glider_inverted == 0u) {
                    b->ang_vel[0] = ow_body_approach_i32(b->ang_vel[0], 0, 0x1A, scale);
                }
            } else {
                b->ang_vel[0] = ow_body_approach_i32(b->ang_vel[0], -b->glider_pitch_rate, 2, scale);
                if (adrift) {
                    /* 0x429FD1 leaves that out */
                } else if (b->nose_by_mouse && nose[1].by <= 50) {
                    /* a small move of the mouse does not turn him over (0x429208) */
                } else if (k_strf_l || k_back) {
                    body_glider_flip_angles(b, 0);
                } else if (k_strf_r) {
                    body_glider_flip_angles(b, 1);
                }
            }

            /* Glider roll (0x42D094, mission.c:21921-21944 & 24255-24325) */
            if (b->glider_inverted == 0u && b->glider_roll_lock == 0u &&
                b->glider_stalled == 0u && !turns) {
                b->roll_l = k_strf_l != 0;
                b->roll_r = k_strf_r != 0;
                for (n = 0; n < (adrift ? 1 : b->roll_l + b->roll_r); n++) {
                    const int32_t lim = b_wneg(b->glider_roll_rate);
                    if (k_strf_l) {
                        const int32_t r = b_wadd(b->ang_vel[1], b->roll_accel);
                        b->ang_vel[1] = (r > b->glider_roll_rate) ? b->glider_roll_rate : r;
                    }
                    if (k_strf_r) {
                        const int32_t r = b_wsub(b->ang_vel[1], b->roll_accel);
                        b->ang_vel[1] = (r < lim) ? lim : r;
                    }
                }
            }

            if ((!turns && !k_strf_l && !k_strf_r && b->glider_stalled == 0u) ||
                b->glider_roll_lock != 0u) {
                b->ang_vel[1] = ow_body_approach_i32(b->ang_vel[1], 0, 0x0A, scale);
                b->angles[1]  = (int16_t)ow_body_approach_i32((int32_t)b->angles[1], 0, 0x0A, scale);
            }
            if (b_abs32((int32_t)b->angles[1]) < 0xAA && b->glider_stalled == 0u) {
                b->glider_roll_lock = 0u;
                b->glider_flip      = 0u;
            }

            /* Glider thrust / brake / stall / energy (mission.c:24327-24428) */
            if (k_jet && (fuel > 0 || b->infinite_fuel != 0u || adrift)) {
                int32_t f_new = fuel - b_ashr32(dt_ticks, 1u);
                fuel = (f_new < 0) ? 0 : f_new;
                b->jet_active = 1u;
                body_sound(ctx, 1, 0x52, jets, -1);
                b->vel[1] = ow_body_approach_i32(
                    b->vel[1], (b->airborne != 0u) ? b->glider_max : b->run_speed, 2, scale);
            } else if (k_fwd && k_walk) {
                b->vel[1] = ow_body_approach_i32(b->vel[1], 0, 2, scale);
            } else {
                int16_t pitch = b->angles[0];
                if (b->jet_active != 0u || jets != 1) body_sound(ctx, 0, 0x52, jets, -1);
                b->jet_active = 0u;
                if (pitch > 0x71) {
                    b->vel[1] = ow_body_approach_i32(b->vel[1], b->glider_max, 6, scale);
                } else if (pitch <= 0 && b->glider_inverted == 0u) {
                    int32_t step = (pitch < -0x71) ? 2 : 1;
                    int32_t spd = ow_body_approach_i32(b->vel[1], 0, step, scale);
                    b->vel[1] = spd;
                    if (spd <= 0xB0) {
                        int32_t yv = b->ang_vel[2];
                        b->glider_stalled = 1u;
                        b->vel[1] = 0xB0;
                        if (yv > 0x64) {
                            b->ang_vel[0]  = 0x580;
                            b->ang_vel[1]  = -0x1100;
                            b->ang_vel[2]  = 0x580;
                            b->glider_flip = 1u;
                        } else if (yv < -0x64) {
                            b->ang_vel[0]  = 0x580;
                            b->ang_vel[1]  = 0x1100;
                            b->ang_vel[2]  = -0x580;
                            b->glider_flip = 1u;
                        } else {
                            b->vel[1]     = 0x120;
                            b->ang_vel[0] = 0x580;
                            b->ang_vel[1] = ((b_rand15(rng_fn, rng_user) & 1) != 0)
                                          ? 0x1100 : -0x1100;
                        }
                    }
                }
                if (b->glider_stalled != 0u && b->vel[1] > 0x230) {
                    b->glider_stalled = 0u;
                }
            }

            b->vel[0] = ow_body_approach_i32(b->vel[0], 0, 0x0A, scale);
            if (b->in_updraft == 0u) {
                b->vel[2] = ow_body_approach_i32(b->vel[2], 0, 0x0A, scale);
            }
            b->pitch_tilt = ow_body_approach_i32(b->pitch_tilt, 0, 1, scale);

            if ((fcnt & 7u) == 0u && jets_enabled && !anti_jump_active) {
                fuel += dt_ticks;
                if (fuel > max_fuel) fuel = max_fuel;
            }
            if (is_local_slot && !adrift) /* 0x429D70: his wings lose their hold */
                body_sound(ctx, b->vel[1] <= 0x170 && b->glider_anim_cnt == 8, 0x80, slot, -1);
        }
    } else {
        /* Walking / jumpjet control (body[0x05] == 0, mission.c:24586-24869) */
        if (b->dead != 0u) {
            body_dead_tick(b, pos, scale, ctx, is_local_slot ? 1 : slot + 10);
        } else {
            b->ang_vel[0] = (int32_t)(int16_t)ow_body_approach_i32(b->ang_vel[0], 0, 0x1A, scale);
            b->angles[0]  = (int16_t)ow_body_approach_i32((int32_t)b->angles[0], 0, 6, scale);

            /* Turn left / right (mission.c:21947-22014 & 24596-24652) */
            if (adrift) {
                body_turn_by_keys(b, turn[0].by != 0, turn[1].by != 0, 1, scale);
            } else {
                for (n = 0; n < 2; n++) {
                    if (turn[n].by == 0)
                        *(n ? &b->turn_r : &b->turn_l) = 0u;
                    else if (turn[n].by > 1)
                        body_turn_by_mouse(b, turn, scale);
                    else if (!turn[n].mouse)
                        body_turn_by_keys(b, turn[0].by != 0, turn[1].by != 0, 0, scale);
                }
            }
            turns = turn[0].by != 0 || turn[1].by != 0;

            if (!turns || (b->strafe_l != 0u && turn[1].by == 0) || (b->strafe_r != 0u && turn[0].by == 0)) {
                if (b->ang_vel[2] != 0) {
                    b->ang_vel[2] = ow_body_approach_i32(
                        b->ang_vel[2], 0, b->airborne != 0u ? 0x1A : 0x28, scale);
                }
                if (!adrift || (b->roll_l == 0u && b->roll_r == 0u))
                    b->angles[1] = (int16_t)ow_body_approach_i32(
                        (int32_t)b->angles[1], 0, b->airborne != 0u ? 2 : 0x0A, scale);
            }
            if (b->airborne == 0u && b->walk_speed > b->vel[1]) {
                b->angles[1] = (int16_t)ow_body_approach_i32((int32_t)b->angles[1], 0, 0x1A, scale);
            }

            /* Strafe right (body[0x45]) / strafe left (body[0x46]) (mission.c:24655-24712) */
            if (k_strf_r && b->strafe_l == 0u) {
                if (b->run_flag == 0u) b->strafe_r_cnt = (int16_t)(b->strafe_r_cnt + 1);
                if (b->airborne != 0u) {
                    b->vel[0]    = ow_body_approach_i32(b->vel[0], b->air_speed, 6, scale);
                    b->angles[1] = (int16_t)ow_body_approach_i32((int32_t)b->angles[1], -0x1DD, 6, scale);
                } else {
                    b->vel[0]    = ow_body_approach_i32(b->vel[0], b->strafe_speed, 0x0A, scale);
                }
            } else {
                b->strafe_r_cnt = 0;
            }

            if (k_strf_l && b->strafe_r == 0u) {
                if (b->run_flag == 0u) b->strafe_l_cnt = (int16_t)(b->strafe_l_cnt + 1);
                if (b->airborne != 0u) {
                    b->vel[0]    = ow_body_approach_i32(b->vel[0], -b->air_speed, 6, scale);
                    b->angles[1] = (int16_t)ow_body_approach_i32((int32_t)b->angles[1], 0x1DD, 6, scale);
                } else {
                    b->vel[0]    = ow_body_approach_i32(b->vel[0], -b->strafe_speed, 0x0A, scale);
                }
            } else {
                b->strafe_l_cnt = 0;
            }

            b->strafe_l = (b->strafe_l_cnt > b->strafe_r_cnt) ? 1u : 0u;
            b->strafe_r = (b->strafe_r_cnt > b->strafe_l_cnt) ? 1u : 0u;
            if (adrift) { /* 0x42AF5B */
                k_strf_l = b->strafe_l;
                k_strf_r = b->strafe_r;
            }

            if (!k_strf_r && !k_strf_l) {
                if (b->vel[0] != 0) {
                    if (b->airborne != 0u) {
                        int32_t nv = ow_body_approach_i32(b->vel[0], 0, 2, scale);
                        b->vel[0] = (b_abs32(nv) < 3) ? 0 : nv;
                    } else {
                        b->vel[0] = ow_body_approach_i32(b->vel[0], 0, 0x28, scale);
                    }
                }
                if (b->angles[1] != 0) {
                    b->angles[1]  = (int16_t)ow_body_approach_i32((int32_t)b->angles[1], 0, 6, scale);
                    b->ang_vel[1] = ow_body_approach_i32(b->ang_vel[1], 0, 0x0A, scale);
                }
            }

            /* Forward / backward (mission.c:24714-24795) */
            if (k_fwd) {
                b->back_flag      = 0u;
                b->stop_anim_flag = 0u;
                if (b->airborne != 0u && b->clearance > 0x140) {
                    b->vel[1] = ow_body_approach_i32(b->vel[1], b->air_speed, 6, scale);
                    if (b->firing == 0u && !adrift) {
                        b->pitch_tilt = (int32_t)(int16_t)ow_body_approach_i32(b->pitch_tilt, -0x155, 6, scale);
                    }
                } else if (k_walk) {
                    b->walk_flag = 1u;
                    b->run_flag  = 0u;
                    b->vel[1]    = ow_body_approach_i32(b->vel[1], b->walk_speed, 0x1A, scale);
                } else {
                    b->walk_flag = 0u;
                    b->run_flag  = 1u;
                    b->vel[1]    = ow_body_approach_i32(b->vel[1], b->run_speed, 0x1A, scale);
                }
            } else if (k_back) {
                b->back_flag      = 1u;
                b->stop_anim_flag = 0u;
                if (b->airborne != 0u && b->clearance > 0x140) {
                    b->vel[1] = ow_body_approach_i32(b->vel[1], -b->air_speed, 6, scale);
                    if (b->firing == 0u && !adrift) {
                        b->pitch_tilt = (int32_t)(int16_t)ow_body_approach_i32(b->pitch_tilt, 0x155, 6, scale);
                    }
                } else if (k_walk) {
                    b->walk_flag = 1u;
                    b->run_flag  = 0u;
                    b->vel[1]    = ow_body_approach_i32(b->vel[1], -b->walk_speed, 0x1A, scale);
                } else {
                    b->walk_flag = 0u;
                    b->run_flag  = 1u;
                    b->vel[1]    = ow_body_approach_i32(b->vel[1], b_ashr32(-b->run_speed, 1u), 0x1A, scale);
                }
            } else {
                if (b->run_flag != 0u) b->stop_anim_flag = 1u;
                b->walk_flag = 0u;
                b->back_flag = 0u;
                b->run_flag  = 0u;
                if (b->airborne != 0u) {
                    int32_t nv = ow_body_approach_i32(b->vel[1], 0, 6, scale);
                    b->vel[1] = (b_abs32(nv) < 3) ? 0 : nv;
                } else {
                    b->vel[1] = ow_body_approach_i32(b->vel[1], 0, 0x12, scale);
                }
            }

            if (adrift) {
                b->angles[0]  = (int16_t)ow_body_approach_i32((int32_t)b->angles[0], 0, 2, scale);
                b->pitch_tilt = ow_body_approach_i32(b->pitch_tilt, 0, 2, scale);
            } else if (b->airborne != 0u && b->clearance > 0x140) {
                b->angles[0] = (int16_t)ow_body_approach_i32((int32_t)b->angles[0], 0, 1, scale);
                if (!k_fwd && !k_back) {
                    b->pitch_tilt = ow_body_approach_i32(b->pitch_tilt, 0, 1, scale);
                } else if (b->firing != 0u) {
                    b->pitch_tilt = ow_body_approach_i32(b->pitch_tilt, 0, 0x0A, scale);
                }
            } else {
                b->angles[0]  = (int16_t)ow_body_approach_i32((int32_t)b->angles[0], 0, 1, scale);
                b->pitch_tilt = ow_body_approach_i32(b->pitch_tilt, 0, 2, scale);
            }

            /* He turns round, all at once, and does so with his feet afterwards (0x42A9A5) */
            if (!adrift && (actions & OW_SIM_ACT_QUICK_TURN) != 0u && b->quickturn == 0u) {
                b->quickturn     = 1u;
                b->quickturn_cnt = 0;
                b->angles[2]     = (int16_t)(b->angles[2] + 0x800);
            }
            if (!adrift && b->quickturn != 0u) {
                b->quickturn_cnt = (int16_t)(b->quickturn_cnt + dt_ticks);
                b->view_rate     = 2;
                ev->quick_turn   = 1;
                if (b->quickturn_cnt > 100) b->quickturn = 0u;
            }

            /* Jumpjet thrust / recharge / gravity (mission.c:24814-24868) */
            if (k_jet && b->dead == 0u && (fuel > 0 || b->infinite_fuel != 0u || adrift)) {
                b->walk_flag  = 0u;
                b->run_flag   = 0u;
                fuel -= dt_ticks;
                if (fuel < 0) fuel = 0;
                body_sound(ctx, 1, 0x52, jets, -1);
                b->jet_active = 1u;
                b->vel[2] = ow_body_approach_i32(b->vel[2], b->air_speed, 6, scale);
                if (k_fwd || k_back || turns || adrift) {
                    b->move_angles[2] = (int16_t)ow_body_angle_approach_i16(
                        (int32_t)b->move_angles[2], (int32_t)b->angles[2], 0x12, scale);
                }
            } else {
                if (b->jet_active != 0u || jets != 1) body_sound(ctx, 0, 0x52, jets, -1);
                b->jet_active = 0u;
                if (jets_enabled && !anti_jump_active) {
                    if (b->clearance <= 5) {
                        if ((fcnt & 1u) != 0u) {
                            fuel += dt_ticks;
                            if (fuel > max_fuel) fuel = max_fuel;
                        }
                    } else {
                        if ((fcnt & 7u) == 0u) {
                            fuel += dt_ticks;
                            if (fuel > max_fuel) fuel = max_fuel;
                        }
                    }
                }
                if (b->airborne != 0u && b_wsub(pos[2], OW_COL_FEET_CLEARANCE) > b->ground_z) {
                    int32_t vz = b_wsub(b->vel[2], 0x40);
                    int32_t vmin = b_wneg(b->terminal_fall);
                    b->vel[2] = (vz < vmin) ? vmin : vz;
                }
            }
        }
    }

    /* Common physics integration & post-collision tail (0x42B162.., mission.c:25089-25238) */
    if (b->airborne == 0u || b->glider_active != 0u || b->dead != 0u) {
        b->move_angles[0] = b->angles[0];
        b->move_angles[1] = b->angles[1];
        b->move_angles[2] = b->angles[2];
    }

    body_angles_integrate(b, f60);
    body_pos_integrate(b, pos, f60, scale);
    body_physics_collide(b, pos, turned[0], turned[1], scale, dt_ticks, scene, ramps, rng_fn, rng_user, ctx, ev);

    /* Save post-collision pose for next tick's swept collision (mission.c:25098-25100) */
    b->prev_pos[0]    = pos[0];
    b->prev_pos[1]    = pos[1];
    b->prev_pos[2]    = pos[2];
    b->prev_angles[0] = b->angles[0];
    b->prev_angles[1] = b->angles[1];
    b->prev_angles[2] = b->angles[2];

    {
        uint32_t old_air = (uint32_t)(uint16_t)b->air_frames;
        int32_t  old_vz  = b->vel[2];

        /* Pitch / roll clamp & inversion flags (mission.c:25105-25120) */
        if (b->angles[0] < -0x400) {
            b->glider_inverted = 1u;
        }
        if (b_abs32((int32_t)b->angles[0]) < 0x400 && b->glider_inverted != 0u) {
            b->glider_inverted = 0u;
            if (!k_fwd || adrift) b->ang_vel[0] = 0;
        }
        if (b->angles[0] > 0x400 && b->glider_inverted == 0u) {
            b->ang_vel[0] = 0;
            b->angles[0]  = 0x400;
        }
        if (b_abs32((int32_t)b->angles[1]) > 0x400) {
            b->glider_flip = 1u;
        }

        /* Ground contact & landing fall damage (mission.c:25122-25153) */
        if (b_wsub(pos[2], OW_COL_FEET_CLEARANCE) <= b->ground_z) {
            if (b->airborne != 0u && (int32_t)old_air > 7 && b->vel[2] < -0x140) {
                int32_t vz = b->vel[2];
                b->landed_flag = 1u;
                if (vz < -0x5E0) {
                    int32_t dmg = -(((vz * 100) / 0xEB) / 16);
                    b->fall_dmg_raw = (uint8_t)dmg;
                }
            }
            if (b_wsub(b->ground_z, pos[2]) < 0x140) {
                pos[2] = ow_body_approach_i32(
                    pos[2], b_wadd(b->ground_z, OW_COL_FEET_CLEARANCE), 0x1A, scale);
            }
            if (b->vel[2] < 0) b->vel[2] = 0;
            b->air_frames = 0;
            b->airborne   = 0u; /* his wings stay out */
        } else if (b->airborne == 0u && b->jet_active == 0u &&
                   b->vel[2] <= 0 && b->clearance < 0xA0) {
            if (b_wsub(b->ground_z, pos[2]) < 0x140) {
                pos[2] = ow_body_approach_i32(
                    pos[2], b_wadd(b->ground_z, OW_COL_FEET_CLEARANCE), 0x1A, scale);
            }
        } else {
            b->airborne   = 1u;
            b->air_frames = (int16_t)(b->air_frames + 1);
        }

        /* 0x42B3F0: he lands. Others are heard less. */
        if (b->prev_airborne != 0u && b->airborne == 0u && (int32_t)old_air > 3) {
            int32_t vol = (-old_vz) / 0x11, least = 0x23;
            if (!is_local_slot) vol = vol * 2 / 3, least = 0x11;
            if (vol <= least) vol = least;
            if (vol > 0x63)   vol = 0x63;
            body_sound(ctx, 1, 0x49, slot, vol);
        }
        b->prev_airborne = b->airborne;
    }

    /* Fall damage computation (mission.c:25180-25229) */
    if (b->fall_dmg_raw != 0u) {
        int32_t max_d = ((b->terminal_fall * 100) / 0xEB) / 16;
        int32_t raw_d = (int32_t)(int8_t)b->fall_dmg_raw;
        if (max_d > 0 && raw_d > 0) {
            ev->fall_dmg_hi = (raw_d * 10) / max_d;
            ev->fall_dmg_lo = (raw_d * 8) / max_d;
            if (ev->fall_dmg_hi > 0) body_hurt(ctx, OW_BODY_HURT_FALL, ev->fall_dmg_hi, ev->fall_dmg_lo);
        }
        b->fall_dmg_raw = 0u;
    }

    /* The key 0x31, or 0x6E (0x42B5EB), also of a dead man. Those that fire one weapon each count
     * later (0x46FF54). */
    b->firing = !adrift && (keys & OW_SIM_ACT_FIRE_PRIMARY) != 0u;

    /* 0x416434 player_anim_posture_step (called at 0x428980 line 25251), which leaves whoever sits
     * at another machine alone (0x42B66F) */
    if (is_local_slot) {
        /* 0x4CDC6C checks device activity before testing the merged keys.
         * Scripted actions move the player without a physical key press. */
        int key_input = keys != 0u && (!ctx || !ctx->scripted);
        key_input |= b->look.left | b->look.right | b->look.up | b->look.down;
        body_posture_step(b, key_input != 0, dt_ticks, rng_fn, rng_user, ev);
    } else if (ctx != NULL && ctx->other) {
        body_motion_goes_on(b, dt_ticks);
    } else if (b->landed_flag != 0u && b->dead == 0u) {
        (void)body_lands(b);
    }

    /* 0x42B7AF rolls before checking the low bit of the water flag.
     * Even on dry ground this advances the stream shared with squad AI. */
    if ((b_rand15(rng_fn, rng_user) & 7) == 0 && (b->in_water & 1u) != 0u) {
        int k;
        ev->bubble = 1;
        for (k = 0; k < 3; ++k) {
            int32_t offset = (b_rand15(rng_fn, rng_user) & 0x1F) - 0x10;
            ev->bubble_pos[k] = b_wadd(pos[k], offset);
        }
    }

    /* player_sim_tick (0x47117C) copies the body matrix to the visual object
     * after the body tick (mission.c:26336); the next tick's probes use it. */
    memcpy(b->obj_rot, b->rot, sizeof(b->obj_rot));
    if (ctx == NULL || !(ctx->other || ctx->waits)) body_aims(b, keys, down, adrift, scale);

    /* 0x4713F1: his wings open a little more, or fold */
    if (b->glider_active != 0u) {
        if (b->glider_anim_cnt < 8) b->glider_anim_cnt++;
    } else if (b->glider_anim_cnt > 0) {
        b->glider_anim_cnt--;
    }

    if (fuel_inout != NULL && !adrift) {
        *fuel_inout = fuel;
    }
}

/* ---------------------------------------------------------------------------
 * Mission World Bounds Check: 0x470EA4 (mission.c:21115-21237)
 * --------------------------------------------------------------------------- */

uint32_t ow_body_world_bounds_check(ow_body_state *b,
                                    int32_t pos[3],
                                    const ow_mis_bound bounds[6])
{
    uint32_t flags = 0u;
    int warn = 0;
    int32_t lim;

    if (b == NULL || pos == NULL || bounds == NULL) return 0u;

    /* Check if mission actually authored non-degenerate bounds */
    {
        int32_t bn = (int32_t)((int64_t)bounds[0].value * 32);
        int32_t bs = (int32_t)((int64_t)bounds[1].value * 32);
        int32_t be = (int32_t)((int64_t)bounds[2].value * 32);
        int32_t bw = (int32_t)((int64_t)bounds[3].value * 32);
        int32_t bt = (int32_t)((int64_t)bounds[4].value * 32);
        int32_t bb = (int32_t)((int64_t)bounds[5].value * 32);

        if (bn > bs) {
            /* North: bounds[0] vs pos[1]; exact +1 quirk on clamp */
            lim = bn;
            if (pos[1] > lim) {
                if (bounds[0].type == 0u) warn = 1;
                else if (bounds[0].type == 2u) { if (b->fall_death_timer_4612 < 1) b->fall_death_timer_4612 = 1; }
                else if (bounds[0].type == 1u) pos[1] = lim + 1;
            }
            /* South: bounds[1] vs pos[1] */
            lim = bs;
            if (pos[1] < lim) {
                if (bounds[1].type == 0u) warn = 1;
                else if (bounds[1].type == 2u) { if (b->fall_death_timer_4612 < 1) b->fall_death_timer_4612 = 1; }
                else if (bounds[1].type == 1u) pos[1] = lim;
            }
        }
        if (be > bw) {
            /* East: bounds[2] vs pos[0] */
            lim = be;
            if (pos[0] > lim) {
                if (bounds[2].type == 0u) warn = 1;
                else if (bounds[2].type == 2u) { if (b->fall_death_timer_4612 < 1) b->fall_death_timer_4612 = 1; }
                else if (bounds[2].type == 1u) pos[0] = lim;
            }
            /* West: bounds[3] vs pos[0] */
            lim = bw;
            if (pos[0] < lim) {
                if (bounds[3].type == 0u) warn = 1;
                else if (bounds[3].type == 2u) { if (b->fall_death_timer_4612 < 1) b->fall_death_timer_4612 = 1; }
                else if (bounds[3].type == 1u) pos[0] = lim;
            }
        }
        if (bt > bb) {
            /* Top: bounds[4] vs pos[2] */
            lim = bt;
            if (pos[2] > lim) {
                if (bounds[4].type == 0u) warn = 1;
                else if (bounds[4].type == 2u) { if (b->fall_death_timer_4612 < 1) b->fall_death_timer_4612 = 1; }
                else if (bounds[4].type == 1u) pos[2] = lim;
            }
            /* Bottom: bounds[5] vs pos[2]; glider clamp quirk (mission.c:21193-21208) */
            lim = bb;
            if (pos[2] < lim) {
                if (bounds[5].type == 0u) warn = 1;
                else if (bounds[5].type == 2u) {
                    if (b->fall_death_timer_4612 < 1) {
                        if (b->glider_active == 0u) {
                            b->fall_death_timer_4612 = 1;
                        } else {
                            pos[2] = lim;
                        }
                    }
                } else if (bounds[5].type == 1u) {
                    pos[2] = lim;
                }
            }
        }
    }

    if (b->fall_death_timer_4612 == 1) {
        b->dead = 1u;
        flags |= 1u;
    }

    if (warn != 0 && b->oob_timer_4614 < 1) {
        b->oob_timer_4614 = 1;
        flags |= 2u;
    } else if (warn == 0 && b->oob_timer_4614 > 0) {
        b->oob_timer_4614 = 0;
        flags |= 4u;
    }

    return flags;
}

/* ---------------------------------------------------------------------------
 * Death Timers: 0x46E974 #10 (mission.c:26028-26180)
 * --------------------------------------------------------------------------- */

/* 0x4610 counts down the 500 ticks after his death. Half of the men who die cry
 * out at once, and the others have a last word ten ticks later. The cry of
 * somebody who is falling falls with him, until he lies there. */
static void body_last_words(ow_body_state *b, ow_body_rand15_fn rng_fn, void *rng_user, ow_body_last_words *w)
{
    const int man = b->motion_female == 0u;
    int r;
    if (b->death_timer_4610 == 500) {
        if ((b_rand15(rng_fn, rng_user) & 1) == 1)
            w->cry = (b->clearance > 0x60 ? 0x2E : 0x32) + man;
        else
            b->speaks = 1u;
    } else if (b->death_timer_4610 == 490 && b->speaks != 0u) {
        b->speaks = 0u;
        if (b->death_posture == 17u) {
            (void)b_rand15(rng_fn, rng_user);
            r = b_rand15(rng_fn, rng_user) & 3;
        } else if (b->death_posture == 18u || b->death_posture == 19u) {
            r = b_rand15(rng_fn, rng_user) & 1;
            r = man ? r * 2 : r + 1;
        } else {
            r = b_rand15(rng_fn, rng_user) & 3;
            if (r == 3) r -= (b_rand15(rng_fn, rng_user) & 1) + 1;
        }
        w->voice = 0x1B + r;
    } else if (b->clearance > 0x60) {
        w->goes = 0x2E + man;
        b->falls_crying = 1u;
    } else if (b->falls_crying) {
        w->ends = 0x2E + man;
        b->falls_crying = 0u;
    }
}

int32_t ow_body_death_timers_tick(ow_body_state *b,
                                  int32_t dt_ticks,
                                  int is_mp,
                                  ow_body_rand15_fn rng_fn,
                                  void *rng_user,
                                  ow_body_last_words *words,
                                  int *out_trigger_mp_respawn,
                                  int *out_oob_killed_mp)
{
    int32_t end_result = 0;
    ow_body_last_words unheard;

    if (words == NULL) words = &unheard;
    memset(words, 0, sizeof *words);
    if (out_trigger_mp_respawn != NULL) *out_trigger_mp_respawn = 0;
    if (out_oob_killed_mp != NULL)      *out_oob_killed_mp = 0;
    if (b == NULL) return 0;

    /* 1. Fall/killplane death timer (0x4612): 1..180 SP (0xB4) -> result=1; 1..10 MP */
    if (b->fall_death_timer_4612 > 0) {
        int32_t lim = is_mp ? 0x0A : 0xB4;
        b->dead_init     = 1u;
        b->dead          = 1u;
        b->death_posture = 14u;
        if (b->fall_death_timer_4612 == 1) {
            if ((b_rand15(rng_fn, rng_user) & 1) == 0) {
                words->cry = 0x2E + (b->motion_female == 0u);
            } else {
                const int r = b_rand15(rng_fn, rng_user) & 0xF;
                words->voice = r == 0 ? 0x1B : r < 8 ? 0x1C : 0x1D;
            }
        } else {
            words->goes = 0x2E + (b->motion_female == 0u);
        }
        b->fall_death_timer_4612 = (int16_t)(b->fall_death_timer_4612 + dt_ticks);
        if ((int32_t)b->fall_death_timer_4612 >= lim) {
            b->fall_death_timer_4612 = 0;
            if (is_mp) {
                if (out_trigger_mp_respawn != NULL) *out_trigger_mp_respawn = 1;
            } else {
                end_result = 1; /* 0x47AC6C(1, 0): player dead */
            }
        }
    }

    /* 2. OOB warning timer (0x4614): > 0x258 (600 ticks = 10s) -> result=5 SP / kill MP */
    if (b->oob_timer_4614 > 0) {
        b->oob_timer_4614 = (int16_t)(b->oob_timer_4614 + dt_ticks);
        if (b->oob_timer_4614 > 0x258) {
            b->oob_timer_4614 = 0;
            if (is_mp) {
                if (b->death_timer_4610 == 0) b->death_timer_4610 = 0x0A;
                b->dead_init = 1u;
                b->dead      = 1u;
                if (out_oob_killed_mp != NULL) *out_oob_killed_mp = 1;
            } else if (end_result == 0) {
                end_result = OW_MISSION_FAILED; /* 0x47AC6C(5, 0) */
            }
        }
    }

    /* 3. Combat death countdown timer (0x4610): counts down from 500 (SP) or 10 (MP) to <= 1 */
    if (b->death_timer_4610 > 0) {
        body_last_words(b, rng_fn, rng_user, words);
        b->death_timer_4610 = (int16_t)(b->death_timer_4610 - dt_ticks);
        if (b->death_timer_4610 <= 1) {
            b->death_timer_4610 = 1;
            b->falls_crying = 0u;
            if (is_mp) {
                if (out_trigger_mp_respawn != NULL) *out_trigger_mp_respawn = 2;
            } else if (end_result == 0) {
                end_result = OW_MISSION_PLAYER_DEAD;
            }
        }
    }

    return end_result;
}

/* OpenOutwars: the body and the behavior stack of the Hydran actors,
 * ported from outwars.exe (GOG 1.00). See ow_hydran.h for the map. */

#include "ow_hydran.h"

#include "ow_body_core.h"
#include "ow_collide.h"
#include "ow_proj_core.h"
#include "ow_unit_setup.h"

#include <stddef.h>
#include <string.h>

/* Wrapping arithmetic, as the original's 32- and 16-bit adds. */
static int32_t hy_add(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a + (uint32_t)b);
}

static int32_t hy_sub(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a - (uint32_t)b);
}

static int16_t hy_add16(int16_t a, int16_t b)
{
    return (int16_t)(uint16_t)((uint16_t)a + (uint16_t)b);
}

/* angle_wrap_i32 (0x4C63A4): -0xFFF while above 0x7FE, then +0xFFF while
 * below -0x7FF, so 0x7FF maps to itself (src/hook/vec.c). */
static int32_t hy_wrap(int32_t a)
{
    while (a > 0x7FE)
        a -= 0xFFF;
    while (a < -0x7FF)
        a += 0xFFF;
    return a;
}

static void hy_wrap3(int16_t a[3])
{
    int i;
    for (i = 0; i < 3; i++)
        a[i] = (int16_t)hy_wrap((int32_t)a[i]);
}

/* ---------------------------------------------------------------------------
 * Body (0x451E80, 0x451F30)
 * ------------------------------------------------------------------------- */

void ow_hy_body_reset(ow_hy_body *b)
{
    /* Zeroes everything but the previous position and angles (+0x14..+0x24). */
    if (b == NULL)
        return;
    b->vel[0] = b->vel[1] = b->vel[2] = 0;
    b->pos = NULL;
    b->ang = NULL;
    b->rate = 0;
    b->f2c = 0;
    b->world_vel[0] = b->world_vel[1] = b->world_vel[2] = 0;
    b->ang_vel[0] = b->ang_vel[1] = b->ang_vel[2] = 0;
    b->f44 = b->f48 = b->f4c = b->mode = 0;
    b->f54 = 0;
    b->ground_z = b->neg_normal[0] = b->neg_normal[1] = 0;
    b->neg_normal[2] = -0x1000;
    b->f68 = 0;
    b->saved_pos[0] = b->saved_pos[1] = b->saved_pos[2] = 0;
}

void ow_hy_body_tick(ow_hy_body *b)
{
    int32_t m[9];
    int i;
    if (b == NULL || b->pos == NULL || b->ang == NULL)
        return;
    for (i = 0; i < 3; i++) {
        b->prev_pos[i] = b->pos[i];
        b->prev_ang[i] = b->ang[i];
    }
    for (i = 0; i < 3; i++)
        b->ang[i] = hy_add16(b->ang[i], b->ang_vel[i]);
    ow_col_angles_to_matrix(b->ang, m);
    ow_col_mat3_mul_vec_t(m, b->vel, b->world_vel);
    for (i = 0; i < 3; i++)
        b->pos[i] = hy_add(b->pos[i], b->world_vel[i]);
}

/* ---------------------------------------------------------------------------
 * Behavior stack (0x451FCC, 0x417978, 0x417F98, 0x4179EC, 0x41792C, 0x417DB0)
 * ------------------------------------------------------------------------- */

void ow_hy_entry_clear(ow_hy_entry *e)
{
    if (e != NULL)
        memset(e, 0, sizeof *e);
}

/* 0x452018 copies every field (not the two padding bytes after ang). */
static void hy_entry_copy(ow_hy_entry *dst, const ow_hy_entry *src)
{
    int i;
    for (i = 0; i < 3; i++) {
        dst->vel[i] = src->vel[i];
        dst->ang[i] = src->ang[i];
    }
    dst->turn_rate = src->turn_rate;
    dst->rate = src->rate;
    dst->count = src->count;
    dst->duration = src->duration;
    dst->f24 = src->f24;
}

void ow_hy_brain_reset(ow_hy_brain *br)
{
    int i;
    if (br == NULL)
        return;
    for (i = 0; i < OW_HY_MAX_BEHAVIORS; i++) {
        br->state[i] = -1;
        br->priority[i] = -1;
        br->tag[i] = -1;
        ow_hy_entry_clear(&br->entry[i]);
    }
    for (i = 0; i < OW_HY_MAX_STATES; i++)
        br->handler[i] = NULL;
    br->count = 0;
    /* 0x417978 does not touch the animation ids (+0x2D0). */
}

void ow_hy_brain_set_behavior(ow_hy_brain *br, int32_t state, ow_hy_handler h,
                              int32_t anim)
{
    if (br == NULL || state < 0 || state >= OW_HY_MAX_STATES)
        return;
    br->handler[state] = h;
    br->anim[state] = anim;
}

void ow_hy_behavior_push(ow_hy_brain *br, int32_t state, int32_t priority,
                         int32_t tag, const ow_hy_entry *e)
{
    int32_t i, at;
    if (br == NULL || e == NULL)
        return;
    /* The same state, tag and priority already on the stack: nothing. */
    for (i = 0; i < br->count; i++) {
        if (br->state[i] == state && br->tag[i] == tag &&
            br->priority[i] == priority)
            return;
    }
    /* After every entry of equal or higher priority. */
    for (at = 0; at < br->count && priority <= br->priority[at]; at++) {
    }
    if (br->count >= OW_HY_MAX_BEHAVIORS) {
        /* Full: overwrite the entry at that place, or drop it. */
        if (at > br->count - 1)
            return;
    } else {
        for (i = br->count; i > at; i--) {
            br->state[i] = br->state[i - 1];
            br->priority[i] = br->priority[i - 1];
            br->tag[i] = br->tag[i - 1];
            hy_entry_copy(&br->entry[i], &br->entry[i - 1]);
        }
        br->count++;
    }
    br->state[at] = state;
    br->priority[at] = priority;
    br->tag[at] = tag;
    hy_entry_copy(&br->entry[at], e);
}

void ow_hy_behavior_push_replace(ow_hy_brain *br, int32_t state, int32_t priority,
                                 int32_t tag, const ow_hy_entry *e)
{
    int32_t i, at;
    if (br == NULL || e == NULL)
        return;
    /* The same state, tag and priority already on the stack: nothing. */
    for (i = 0; i < br->count; i++) {
        if (br->state[i] == state && br->tag[i] == tag &&
            br->priority[i] == priority)
            return;
    }
    /* The first entry of lower priority, or of the same priority and
     * state, is overwritten; past the last, the behavior is appended. */
    for (at = 0; at < br->count; at++) {
        if (priority > br->priority[at])
            break;
        if (priority == br->priority[at] && state == br->state[at])
            break;
    }
    if (at >= br->count) {
        if (br->count >= OW_HY_MAX_BEHAVIORS)
            return;
        br->count++;
    }
    br->state[at] = state;
    br->priority[at] = priority;
    br->tag[at] = tag;
    hy_entry_copy(&br->entry[at], e);
}

int32_t ow_hy_angle_wrap(int32_t a)
{
    return hy_wrap(a);
}

void ow_hy_behavior_clear_below_120(ow_hy_brain *br)
{
    int32_t i, n;
    if (br == NULL)
        return;
    n = br->count;
    for (i = 0; i < n; i++) {
        if (br->priority[i] < OW_HY_CLEAR_BELOW) {
            br->state[i] = -1;
            br->priority[i] = -1;
            br->tag[i] = -1;
            ow_hy_entry_clear(&br->entry[i]);
            br->count--;
        }
    }
}

void ow_hy_behavior_stack_tick(ow_hy_brain *br, ow_hy_body *b, int32_t scale)
{
    if (br == NULL || b == NULL)
        return;
    if (br->count != 0) {
        int32_t top = br->state[0];
        /* The original calls the table slot unchecked; an unset slot here
         * leaves the behavior on the stack. */
        ow_hy_handler h = (top >= 0 && top < OW_HY_MAX_STATES) ? br->handler[top] : NULL;
        if (h != NULL && h(b, &br->entry[0], scale) == 1) {
            int32_t i, last = br->count - 1;
            for (i = 0; i < last; i++) {
                br->state[i] = br->state[i + 1];
                br->priority[i] = br->priority[i + 1];
                br->tag[i] = br->tag[i + 1];
                hy_entry_copy(&br->entry[i], &br->entry[i + 1]);
            }
            br->state[last] = -1;
            br->priority[last] = -1;
            br->tag[last] = -1;
            ow_hy_entry_clear(&br->entry[last]);
            br->count--;
        }
    }
    ow_hy_body_tick(b);
}

/* ---------------------------------------------------------------------------
 * Motions (0x416A60, 0x416B54, 0x416BBC, 0x4169B8)
 * ------------------------------------------------------------------------- */

/* What the setups register with 0x416AD4: how many frames each motion has
 * and, for 1 and 2, the speed at which it skips one. 0x416DCA lets 4, 6 and
 * 7 start over for the models 2, 4, 8 and 13. The rail car's 1 and 5 stop at
 * their last frame, and its 1 and 2 never go back (0x416C46, 0x416CBD). */
static const struct hy_class_motions {
    int32_t type;
    uint8_t loops, frames[OW_HY_MOTIONS], pace[OW_HY_MOTIONS];
} CLASS_MOTIONS[] = {
    {1000, 0, {8, 20, 20, 16, 8, 8, 16, 9}, {1, 7, 7, 56, 1, 1, 1, 1}},
    {1020, 0, {4, 10, 8, 6, 8, 8, 8, 9}, {4, 18, 48, 56, 1, 1, 48, 1}},
    {1030, 1, {2, 24, 12, 12, 33, 28, 8, 9}, {4, 12, 24, 56, 1, 1, 48, 1}},
    {1070, 0, {1, 10, 10, 10, 9, 23, 10, 9}, {1, 77, 77, 56, 77, 1, 77, 1}},
    {1080, 0, {4, 10, 10, 10, 9, 23, 10, 9}, {1, 77, 77, 56, 77, 1, 77, 1}},
    {1090, 0, {2, 24, 12, 12, 33, 28, 8, 9}, {4, 12, 24, 56, 1, 1, 48, 1}},
    {1110, 0, {2, 24, 12, 12, 33, 28, 8, 9}, {4, 12, 24, 56, 1, 1, 48, 1}},
    {1140, 0, {1, 16, 16, 23, 23, 12, 8, 1}, {1, 1, 1, 1, 1, 1, 1, 1}},
    {1150, 1, {8, 16, 1, 1, 1, 1, 17, 1}, {1, 32, 1, 1, 1, 1, 1, 1}},
    {1160, 1, {8, 16, 1, 1, 1, 1, 17, 1}, {1, 32, 1, 1, 1, 1, 1, 1}},
    {1190, 1, {2, 6, 6, 6, 8, 8, 16, 9}, {1, 8, 8, 113, 1, 1, 1, 1}},
    {1210, 0, {4, 10, 10, 10, 9, 23, 10, 9}, {1, 77, 77, 56, 77, 1, 77, 1}},
    {1230, 0, {8, 16, 1, 1, 1, 10, 11, 12}, {1, 32, 1, 113, 1, 1, 1, 1}},
    {1250, 0, {6, 9, 18, 1, 1, 1, 1, 1}, {40, 40, 40, 1, 1, 1, 1, 1}},
    {1260, 0, {8, 16, 1, 1, 1, 1, 20, 1}, {1, 32, 1, 1, 1, 1, 1, 1}},
};

static const struct hy_class_motions *hy_motions_of(int32_t type)
{
    size_t i;
    for (i = 0; i < sizeof CLASS_MOTIONS / sizeof CLASS_MOTIONS[0]; i++)
        if (CLASS_MOTIONS[i].type == type)
            return &CLASS_MOTIONS[i];
    return NULL;
}

int ow_hy_motion_info(int32_t type, int32_t motion, int32_t *frames, int32_t *pace)
{
    const struct hy_class_motions *cm = hy_motions_of(type);
    if (cm == NULL || motion < 0 || motion >= OW_HY_MOTIONS)
        return 0;
    *frames = cm->frames[motion];
    *pace = cm->pace[motion];
    return 1;
}

void ow_hy_motion_reset(ow_hy_motion *m)
{
    m->now = m->next = -1;
    m->frame = m->shown = m->shown_frame = 0;
}

void ow_hy_brain_tick(ow_hy_actor *a, int32_t scale)
{
    const ow_hy_brain *br = &a->brain;
    if (br->count > 0 && br->state[0] >= 0 && br->state[0] < OW_HY_MAX_STATES) {
        const int32_t motion = br->anim[br->state[0]];
        /* 0x416B54 leaves alone what waits when the current one is meant */
        if (a->motion.now == -1)
            a->motion.now = motion;
        else if (motion != a->motion.now)
            a->motion.next = motion;
    }
    ow_hy_behavior_stack_tick(&a->brain, &a->body, scale);
}

void ow_hy_motion_step(ow_hy_actor *a, int32_t type)
{
    const struct hy_class_motions *cm = hy_motions_of(type);
    ow_hy_motion *m = &a->motion;
    const int rail_car = type == 1140;
    int32_t last, by = 1;
    int back = 0, stops;
    if (cm == NULL || m->now == -1)
        return;
    if (m->next != -1) {
        m->now = m->next;
        m->next = -1;
        m->frame = 0;
    }
    if (m->now < 0 || m->now >= OW_HY_MOTIONS)
        return;
    m->shown = m->now;
    m->shown_frame = m->frame;
    if (m->now == 1 || m->now == 2) {
        const int32_t speed = a->body.vel[1], pace = cm->pace[m->now];
        back = speed < 0 && !rail_car;
        if (speed >= pace || hy_sub(0, speed) >= pace)
            by = speed < 0 ? hy_sub(0, speed / pace) : speed / pace;
    } else if (m->now == 3) {
        back = a->body.ang_vel[2] < 0;
    }
    last = cm->frames[m->now] - 1;
    if (back) {
        m->frame = m->frame < by ? last : m->frame - by;
    } else {
        stops = m->now == 4 || m->now >= 6 ? !cm->loops : rail_car && (m->now == 1 || m->now == 5);
        m->frame = hy_add(m->frame, by);
        if (m->frame > last)
            m->frame = stops ? last : 0;
    }
}

/* ---------------------------------------------------------------------------
 * Handlers of behavior states 0 to 8 (0x4102FC .. 0x4109C0)
 * ------------------------------------------------------------------------- */

static int32_t hy_approach(int32_t cur, int32_t target, int32_t rate, int32_t scale)
{
    return ow_body_approach_i32(cur, target, rate, scale);
}

static void hy_ease_velocity(ow_hy_body *b, const int32_t target[3],
                             int32_t rate, int32_t scale)
{
    int i;
    for (i = 0; i < 3; i++)
        b->vel[i] = hy_approach(b->vel[i], target[i], rate, scale);
}

static void hy_stop_turning(ow_hy_body *b)
{
    b->ang_vel[0] = b->ang_vel[1] = b->ang_vel[2] = 0;
}

int ow_hy_beh_drive(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int done = 0;
    b->rate = hy_approach(b->rate, e->rate, 10, scale);
    if (b->vel[0] == e->vel[0] && e->vel[1] == b->vel[1] &&
        e->vel[2] == b->vel[2] &&
        (int32_t)((uint32_t)e->duration - 1u) <= e->count) {
        done = 1;
    } else {
        hy_ease_velocity(b, e->vel, b->rate, scale);
        e->count = hy_add(e->count, 1);
    }
    hy_stop_turning(b);
    return done;
}

int ow_hy_beh_stop(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    static const int32_t zero[3] = {0, 0, 0};
    b->rate = hy_approach(b->rate, e->rate, 10, scale);
    hy_ease_velocity(b, zero, b->rate, scale);
    hy_stop_turning(b);
    e->count = hy_add(e->count, 1);
    return (e->count >= e->duration && b->vel[0] == 0 && b->vel[1] == 0 &&
            b->vel[2] == 0) ? 1 : 0;
}

/* 0x4104CC, the berzerkers' states 1 and 9: done at once when the body is
 * at rest; otherwise eases toward rest at the eased rate. It stops turning
 * either way and counts no frames. */
int ow_hy_beh_halt(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    static const int32_t zero[3] = {0, 0, 0};
    int done;
    b->rate = hy_approach(b->rate, e->rate, 10, scale);
    done = (b->vel[0] == 0 && b->vel[1] == 0 && b->vel[2] == 0);
    if (!done)
        hy_ease_velocity(b, zero, b->rate, scale);
    hy_stop_turning(b);
    return done;
}

/* The turn-left body of 0x410648 and 0x410838: wraps the actor's angles and
 * the entry's in place, then eases the yaw rate toward the turn rate. */
static int hy_turn_left(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int32_t diff;
    hy_wrap3(b->ang);
    hy_wrap3(e->ang);
    diff = ((int32_t)e->ang[2] - (int32_t)b->ang[2] + 0x1000) % 0x1000;
    if (diff == 0) {
        b->ang_vel[2] = 0;
        return 1;
    }
    b->ang_vel[2] = (int16_t)hy_approach((int32_t)b->ang_vel[2], e->turn_rate, 6, scale);
    if (diff < e->turn_rate)
        b->ang_vel[2] = (int16_t)diff;
    return 0;
}

static int hy_turn_right(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int32_t diff;
    hy_wrap3(b->ang);
    hy_wrap3(e->ang);
    diff = ((int32_t)b->ang[2] - (int32_t)e->ang[2] + 0x1000) % 0x1000;
    if (diff == 0) {
        b->ang_vel[2] = 0;
        return 1;
    }
    b->ang_vel[2] = (int16_t)hy_approach((int32_t)b->ang_vel[2], -e->turn_rate, 6, scale);
    if (diff < e->turn_rate)
        b->ang_vel[2] = (int16_t)(-diff);
    return 0;
}

/* The short way to the entry's yaw (angle_wrap_i32 of the difference). */
static int32_t hy_yaw_diff(const ow_hy_body *b, const ow_hy_entry *e)
{
    return hy_wrap((int32_t)e->ang[2] - (int32_t)b->ang[2]);
}

int ow_hy_beh_turn_left(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    return hy_turn_left(b, e, scale);
}

int ow_hy_beh_turn_right(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    return hy_turn_right(b, e, scale);
}

int ow_hy_beh_turn(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int32_t d = hy_yaw_diff(b, e);
    if (d == 0) {
        b->ang_vel[2] = 0;
        return 1;
    }
    return (d > 0) ? hy_turn_left(b, e, scale) : hy_turn_right(b, e, scale);
}

int ow_hy_beh_drive_turn(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int32_t d = hy_yaw_diff(b, e);
    int done;
    if (d == 0) {
        done = 1;
        b->ang_vel[2] = 0;
    } else {
        done = (d > 0) ? hy_turn_left(b, e, scale) : hy_turn_right(b, e, scale);
    }
    b->rate = hy_approach(b->rate, e->rate, 10, scale);
    hy_ease_velocity(b, e->vel, b->rate, scale);
    return done;
}

int ow_hy_beh_stop_turn_left(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    static const int32_t zero[3] = {0, 0, 0};
    hy_ease_velocity(b, zero, 60, scale);
    return hy_turn_left(b, e, scale);
}

int ow_hy_beh_stop_turn_right(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    static const int32_t zero[3] = {0, 0, 0};
    hy_ease_velocity(b, zero, 60, scale);
    return hy_turn_right(b, e, scale);
}

int ow_hy_beh_stop_turn(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int32_t d = hy_yaw_diff(b, e);
    b->mode = 0;
    if (d == 0) {
        b->ang_vel[2] = 0;
        return 1;
    }
    return (d > 0) ? ow_hy_beh_stop_turn_left(b, e, scale)
                   : ow_hy_beh_stop_turn_right(b, e, scale);
}

/* 0x41062C, the rail car's states 9 and 13, and 0x411168, a flyer's 14: it goes
 * on as it was for some frames */
static int hy_beh_wait(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    (void)b;
    (void)scale;
    e->count = hy_add(e->count, 1);
    return e->count >= e->duration;
}

/* 0x4103A0: a dash of some frames, whatever speed it comes to (the shredder's
 * state 11; the assassins have it too and nothing pushes it) */
static int hy_beh_dash(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    const int done = hy_sub(e->duration, 1) <= e->count;
    b->rate = hy_approach(b->rate, e->rate, 10, scale);
    if (!done) {
        hy_ease_velocity(b, e->vel, b->rate, scale);
        e->count = hy_add(e->count, 1);
    }
    hy_stop_turning(b);
    return done;
}

/* 0x410E38, the hopper's state 11: it straightens up for the jump */
static int hy_beh_crouch(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    const int done = hy_sub(e->duration, 1) <= e->count;
    b->ang[0] = (int16_t)hy_approach(b->ang[0], 0, 10, scale);
    b->ang[1] = (int16_t)hy_approach(b->ang[1], 0, 10, scale);
    b->mode = 1;
    if (!done) {
        hy_ease_velocity(b, e->vel, b->rate, scale);
        e->count = hy_add(e->count, 1);
    }
    hy_stop_turning(b);
    return done;
}

/* Where local lies from the body */
static void hy_beside(const ow_hy_body *b, int32_t y, int32_t z, int32_t out[3])
{
    const int32_t local[3] = {0, y, z};
    int32_t m[9];
    int i;
    ow_col_angles_to_matrix(b->ang, m);
    ow_col_mat3_mul_vec_t(m, local, out);
    for (i = 0; i < 3; i++)
        out[i] = hy_add(out[i], b->pos[i]);
}

/* 0x410EF4, state 10: the leap. It ends at once at anything 0x140 ahead or
 * 0x280 above. The body jumps 0x280 off the ground with the entry's velocity,
 * rises more slowly each frame, and then falls faster and faster until it is
 * 0x440 above the ground. It turns and moves on with the velocity it has. */
static int hy_beh_leap(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int32_t ahead[3], above[3];
    int i;
    (void)scale;
    b->mode = 1;
    hy_beside(b, 0x140, 0, ahead);
    hy_beside(b, 0, 0x280, above);
    if (b->ray_hit != NULL && (b->ray_hit(b->ray_user, b->pos, ahead) != 0 ||
                               b->ray_hit(b->ray_user, b->pos, above) != 0)) {
        b->vel[2] = 0;
        return 1;
    }
    switch (e->f24) {
    case 0:
        b->pos[2] = hy_add(b->ground_z, 0x280);
        for (i = 0; i < 3; i++)
            b->vel[i] = e->vel[i];
        e->f24 = 1;
        return 0;
    case 1:
        b->vel[2] = hy_sub(b->vel[2], 10);
        if (b->vel[2] <= 0) {
            b->vel[2] = 0;
            e->f24 = 2;
        }
        return 0;
    case 2:
        b->vel[2] = hy_sub(b->vel[2], 15);
        if (hy_add(b->ground_z, 0x440) >= b->pos[2])
            e->f24 = 3;
        return 0;
    case 3:
        b->vel[2] = 0;
        return 1;
    default:
        return 0;
    }
}

/* 0x410420, the hopper's state 12: it lands 0x180 further on, 0xA0 above the
 * ground, and stays there for the entry's duration */
static int hy_beh_land(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    const int done = hy_sub(e->duration, 1) <= e->count;
    (void)scale;
    if (e->count == 0) {
        int32_t at[3];
        b->vel[0] = b->vel[1] = b->vel[2] = 0;
        hy_beside(b, 0x180, 0, at);
        b->pos[0] = at[0];
        b->pos[1] = at[1];
        b->pos[2] = hy_add(b->ground_z, 0xA0);
    }
    b->mode = !done;
    if (!done)
        e->count = hy_add(e->count, 1);
    hy_stop_turning(b);
    return done;
}

static uint32_t hy_rand(ow_hy_body *b)
{
    return b->seed != NULL ? (uint32_t)ow_unit_rand(b->seed) : 0u;
}

/* 0x4115EC, state 21, which only the shredder's damage slot pushes: a jolt up
 * and to the side, by the damage in the entry's duration, for one frame */
static int hy_beh_jolt(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int32_t turn, lift;
    (void)scale;
    if (e->f24 != 0) {
        b->mode = 0;
        e->f24 = 0;
        b->ang_vel[2] = 0;
        return 1;
    }
    b->mode = 1;
    (void)hy_rand(b); /* for nothing (0x41161A) */
    turn = (int32_t)(hy_rand(b) % 5u) * 4096 / 360;
    if (hy_rand(b) % 0x1000u < 0x800u)
        turn = -turn;
    lift = e->duration > 5 ? 0xA0 + 32 * (int32_t)(hy_rand(b) % 3u) : 0x20 + 32 * (int32_t)(hy_rand(b) % 2u);
    b->pos[2] = hy_add(b->pos[2], lift);
    b->ang_vel[2] = (int16_t)turn;
    e->f24 = 1;
    return 0;
}

/* What the setups register with 0x417F98 */
void ow_hy_ground_behaviors(ow_hy_brain *br, int32_t type)
{
    static const ow_hy_handler usual[10] = {
        ow_hy_beh_drive, ow_hy_beh_stop, ow_hy_beh_turn_right, ow_hy_beh_turn_left, ow_hy_beh_turn,
        ow_hy_beh_stop_turn_right, ow_hy_beh_stop_turn_left, ow_hy_beh_stop_turn, ow_hy_beh_drive_turn,
        ow_hy_beh_stop};
    int32_t walk = 1, spin = 1, idle = 0; /* their motions */
    int32_t i;
    if (br == NULL)
        return;
    if (type == 1000 || type == 1020 || type == 1030 || type == 1090 || type == 1110 || type == 1190)
        spin = 3;
    switch (type) {
    case 1000:
        idle = 1;
        break;
    case 1140:
        idle = 5;
        spin = 2;
        break;
    case 1030: case 1090: case 1110: case 1070: case 1080: case 1210:
        idle = 5;
        break;
    case 1150: case 1160: case 1190:
        idle = 6;
        break;
    case 1230:
        idle = 1;
        break;
    case 1250:
        walk = spin = 0;
        break;
    default:
        break;
    }
    for (i = 0; i < 10; i++)
        ow_hy_brain_set_behavior(br, i, usual[i], i == 1 ? 0 : i == 9 ? idle : i >= 5 && i <= 7 ? spin : walk);
    if (type != 1190)
        ow_hy_brain_set_behavior(br, 21, hy_beh_jolt, 1);
    switch (type) {
    case 1000:
        ow_hy_brain_set_behavior(br, 1, ow_hy_beh_halt, 0);
        break;
    case 1140: /* 12 is 0 on its way with a target, and 9 and 13 wait */
        ow_hy_brain_set_behavior(br, 1, ow_hy_beh_halt, 0);
        ow_hy_brain_set_behavior(br, 4, ow_hy_beh_turn, 2);
        ow_hy_brain_set_behavior(br, 9, hy_beh_wait, 5);
        ow_hy_brain_set_behavior(br, 10, ow_hy_beh_stop, 3);
        ow_hy_brain_set_behavior(br, 11, ow_hy_beh_stop, 4);
        ow_hy_brain_set_behavior(br, 12, ow_hy_beh_drive, 5);
        ow_hy_brain_set_behavior(br, 13, hy_beh_wait, 1);
        ow_hy_brain_set_behavior(br, 21, hy_beh_jolt, 2);
        break;
    case 1030: case 1090: case 1110:
        ow_hy_brain_set_behavior(br, 11, ow_hy_beh_stop, 4);
        break;
    case 1070: case 1080: case 1210:
        ow_hy_brain_set_behavior(br, 10, hy_beh_leap, 6);
        ow_hy_brain_set_behavior(br, 11, hy_beh_dash, 4);
        break;
    case 1150: case 1160:
        ow_hy_brain_set_behavior(br, 1, ow_hy_beh_halt, 0);
        ow_hy_brain_set_behavior(br, 9, ow_hy_beh_halt, idle);
        break;
    case 1190:
        ow_hy_brain_set_behavior(br, 1, ow_hy_beh_halt, 0);
        break;
    case 1230:
        ow_hy_brain_set_behavior(br, 1, ow_hy_beh_halt, 0);
        ow_hy_brain_set_behavior(br, 10, hy_beh_leap, 6);
        ow_hy_brain_set_behavior(br, 11, hy_beh_crouch, 5);
        ow_hy_brain_set_behavior(br, 12, hy_beh_land, 7);
        break;
    case 1250: /* 13, 16 and 17 are 0, 7 and 8 at a run */
        ow_hy_brain_set_behavior(br, 1, ow_hy_beh_halt, 0);
        ow_hy_brain_set_behavior(br, 11, hy_beh_dash, 1);
        ow_hy_brain_set_behavior(br, 13, ow_hy_beh_drive, 2);
        ow_hy_brain_set_behavior(br, 16, ow_hy_beh_stop_turn, 2);
        ow_hy_brain_set_behavior(br, 17, ow_hy_beh_drive_turn, 2);
        break;
    default:
        break;
    }
}

/* ---------------------------------------------------------------------------
 * Flyer (type 1060). The handlers change roll directly, leaving its angular
 * velocity for body_tick. Turns change only the selected axis's velocity.
 * ------------------------------------------------------------------------- */

static void hy_fly_level(ow_hy_body *b, int32_t rate, int32_t scale)
{
    b->ang[1] = (int16_t)hy_approach(b->ang[1], 0, rate, scale);
}

/* 0x4110B4. Test arrival before easing velocity. Both roll updates run even
 * when the target velocity has already been reached. */
static int hy_fly_drive(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int done;
    hy_fly_level(b, 10, scale);
    b->rate = hy_approach(b->rate, e->rate, 10, scale);
    done = b->vel[0] == e->vel[0] && b->vel[1] == e->vel[1] && b->vel[2] == e->vel[2];
    if (!done)
        hy_ease_velocity(b, e->vel, b->rate, scale);
    hy_fly_level(b, 6, scale);
    return done;
}

/* Yaw (0x4113A4/0x41143C, braking 0x411184/0x411268) and pitch
 * (0x410C14/0x410C8C, braking 0x410A1C/0x410AD8). The sign test wraps by
 * 4095, but the distance remaining in that direction uses a 4096 circle.
 * A short final turn skips banking and finishes on the next call. */
static int hy_fly_turn(ow_hy_body *b, ow_hy_entry *e, int32_t scale, int axis, int brake)
{
    static const int32_t zero[3] = {0, 0, 0};
    int32_t d = hy_wrap((int32_t)e->ang[axis] - (int32_t)b->ang[axis]);
    int32_t remaining, speed;
    if (axis == 0)
        hy_fly_level(b, 10, scale);
    if (d == 0) {
        b->ang_vel[axis] = 0;
        return 1;
    }
    if (brake)
        hy_ease_velocity(b, zero, 10, scale);
    hy_wrap3(b->ang);
    hy_wrap3(e->ang);
    remaining = (int32_t)e->ang[axis] - (int32_t)b->ang[axis];
    remaining = ((d > 0 ? remaining : -remaining) + 0x1000) % 0x1000;
    if (remaining == 0) {
        b->ang_vel[axis] = 0;
        return 1;
    }
    if (remaining < e->turn_rate) {
        b->ang_vel[axis] = (int16_t)(d > 0 ? remaining : -remaining);
        return 0;
    }
    speed = d > 0 ? e->turn_rate : hy_sub(0, e->turn_rate);
    b->ang_vel[axis] = (int16_t)hy_approach(b->ang_vel[axis], speed, 6, scale);
    if (axis == 2) {
        int32_t bank = hy_sub(0, hy_add(speed, speed));
        b->ang[1] = (int16_t)hy_approach(b->ang[1], bank, 6, scale);
    }
    return 0;
}

static int hy_fly_yaw(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    return hy_fly_turn(b, e, scale, 2, 0);
}

static int hy_fly_brake_yaw(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    return hy_fly_turn(b, e, scale, 2, 1);
}

static int hy_fly_drive_yaw(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int done = hy_fly_yaw(b, e, scale);
    if (done)
        hy_fly_level(b, 10, scale);
    b->rate = hy_approach(b->rate, e->rate, 10, scale);
    hy_ease_velocity(b, e->vel, b->rate, scale);
    return done;
}

static int hy_fly_pitch(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    return hy_fly_turn(b, e, scale, 0, 0);
}

static int hy_fly_brake_pitch(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    return hy_fly_turn(b, e, scale, 0, 1);
}

static int hy_fly_drive_pitch(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int done = hy_fly_pitch(b, e, scale);
    b->rate = hy_approach(b->rate, e->rate, 10, scale);
    hy_ease_velocity(b, e->vel, b->rate, scale);
    return done;
}

void ow_hy_flyer_behaviors(ow_hy_brain *br)
{
    /* 0x4324B0..0x43256D calls 0x417EFC, which writes only the handlers. */
    if (br == NULL)
        return;
    br->handler[1]  = ow_hy_beh_halt;      /* 0x4104CC */
    br->handler[13] = hy_fly_drive;        /* 0x4110B4 */
    br->handler[14] = hy_beh_wait;         /* 0x411168 */
    br->handler[15] = hy_fly_yaw;          /* 0x4114DC */
    br->handler[16] = hy_fly_brake_yaw;    /* 0x411350 */
    br->handler[17] = hy_fly_drive_yaw;    /* 0x411530 */
    br->handler[18] = hy_fly_pitch;        /* 0x410D0C */
    br->handler[19] = hy_fly_brake_pitch;  /* 0x410BA0 */
    br->handler[20] = hy_fly_drive_pitch;  /* 0x410D80 */
}

/* ---------------------------------------------------------------------------
 * Ground following (0x447E9C, 0x437F04, 0x4481A8)
 * ------------------------------------------------------------------------- */

void ow_hy_bind_body(ow_hy_actor *a)
{
    if (a == NULL)
        return;
    a->body.pos = a->pos;
    a->body.ang = a->ang;
}

void ow_hy_ground_test(void *user, const int32_t pos[3], int32_t up_tiles,
                       int32_t down_tiles, ow_hy_ground *out)
{
    ow_hy_ground_ctx *ctx = (ow_hy_ground_ctx *)user;
    ow_col_ramp_ground rg;
    ow_col_ray_result ray;
    int32_t hi[3], lo[3];
    int found = 0, i;

    if (out == NULL)
        return;
    memset(out, 0, sizeof *out);
    if (pos == NULL)
        return;
    hi[0] = lo[0] = pos[0];
    hi[1] = lo[1] = pos[1];
    hi[2] = hy_add(pos[2], (int32_t)((uint32_t)up_tiles << 5));
    lo[2] = hy_add(pos[2], -(int32_t)((uint32_t)down_tiles << 5));

    /* terrain_height_at (0x4EBFB4) on the shared query, which keeps the
     * previous point. The original keeps only its x and y when the last
     * query was swept (+0x25); that rule is not ported. */
    memset(&rg, 0, sizeof rg);
    if (ctx != NULL && ctx->ramps != NULL) {
        found = ow_col_ramps_ground_at(ctx->ramps, pos,
                                       ctx->has_query ? ctx->query_point : NULL,
                                       &rg);
    }
    if (ctx != NULL) {
        for (i = 0; i < 3; i++)
            ctx->query_point[i] = pos[i];
        ctx->has_query = 1;
    }

    /* world_raycast (0x4C8F38) straight down, filter 0x4D2 and both flags 0:
     * no search of other instances, no stop at the first hit. */
    memset(&ray, 0, sizeof ray);
    if (ctx != NULL && ctx->scene != NULL)
        (void)ow_col_hierarchy_raycast(ctx->scene, hi, lo, 0, &ray);

    out->heightfield = ((ray.hit & 5) == 5) ? 1 : 0;
    if (ray.hit != 0) {
        out->z = ray.hit_pos[2];
        for (i = 0; i < 3; i++)
            out->n[i] = (int16_t)ray.normal[i];
    } else if (found) {
        out->z = rg.ground_z;
        for (i = 0; i < 3; i++)
            out->n[i] = rg.normal[i];
        out->terrain = 1;
    } else {
        out->n[2] = -4095;
        out->z = -320000; /* 0xFFFB1E00 */
    }
}

uint32_t ow_hy_isqrt(uint32_t v)
{
    uint32_t num = v, root = 0u, bit = 0x40000000u;
    while (bit != 0u) {
        /* sub/jl twice: signed compares of num with bit, then of what is
         * left with the root */
        if ((int32_t)num >= (int32_t)bit &&
            (int32_t)(num - bit) >= (int32_t)root) {
            num = num - bit - root;
            root = (root >> 1) | bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return root;
}

static int32_t hy_mul(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a * (uint32_t)b);
}

/* sar: an arithmetic shift, whatever the compiler does with >> on
 * negative values */
static int32_t hy_sar(int32_t v, unsigned n)
{
    return (v < 0) ? (int32_t)~(~(uint32_t)v >> n) : (int32_t)((uint32_t)v >> n);
}

/* -atan2_fixed(y, isqrt(a*a + b*b) or 1), kept to 16 bits (neg, cwde) */
static int32_t hy_tilt_angle(int32_t a, int32_t b, int32_t y)
{
    uint32_t sq = (uint32_t)hy_mul(b, b) + (uint32_t)hy_mul(a, a);
    int32_t r = (int32_t)ow_hy_isqrt(sq);
    if (r == 0)
        r = 1;
    return (int32_t)(int16_t)(uint16_t)(0u - (uint32_t)ow_col_atan2_fixed(y, r));
}

void ow_hy_slope(const int32_t mat[9], const int16_t n[3], int32_t *pitch, int32_t *roll)
{
    static const int32_t ahead[3] = {0, 10, 0};
    static const int32_t side[3] = {10, 0, 0};
    const int32_t nx = n[0], ny = n[1], nz = n[2];
    int32_t f[3], r[3];
    ow_col_mat3_mul_vec_t(mat, ahead, f);
    ow_col_mat3_mul_vec_t(mat, side, r);
    *roll = hy_wrap(hy_tilt_angle(hy_sub(hy_mul(f[1], nz), hy_mul(f[2], ny)),
                                  hy_sub(hy_mul(f[0], nz), hy_mul(f[2], nx)),
                                  hy_sub(hy_mul(f[0], ny), hy_mul(f[1], nx))));
    *pitch = hy_wrap(hy_tilt_angle(hy_sub(hy_mul(r[1], nz), hy_mul(r[2], ny)),
                                   hy_sub(hy_mul(r[0], nz), hy_mul(r[2], nx)),
                                   hy_sub(hy_mul(r[0], ny), hy_mul(r[1], nx))));
}

void ow_hy_show(ow_hy_actor *a)
{
    memcpy(a->model.ang, a->ang, sizeof a->model.ang);
    ow_col_angles_to_matrix(a->model.ang, a->model.mat);
    a->model.dirty = 1;
    memcpy(a->model.pos, a->pos, sizeof a->model.pos);
}

int32_t ow_hy_turn_wrap(int32_t d)
{
    d %= 4096;
    if (d < -2048) d += 4096;
    if (d > 2048) d -= 4096;
    return d;
}

void ow_hy_look_angles(const int32_t from[3], const int32_t to[3], int16_t out[3])
{
    const int32_t flat[3] = {to[0], to[1], from[2]};
    out[0] = (int16_t)-ow_col_atan2_fixed(hy_sub(to[2], from[2]), ow_proj_dist_approx(flat, from));
    out[1] = 0;
    out[2] = (int16_t)(ow_col_atan2_fixed(hy_sub(to[0], from[0]), hy_sub(to[1], from[1])) & 4095);
}

void ow_hy_point_along(const int32_t from[3], const int32_t to[3], float dist, int32_t out[3])
{
    float dir[3];
    double length2 = 0;
    uint32_t length;
    int k;
    for (k = 0; k < 3; k++) {
        dir[k] = (float)((double)to[k] - from[k]);
        length2 += (double)dir[k] * dir[k];
    }
    length = length2 < 2147483648.0 ? ow_hy_isqrt((uint32_t)length2) : 0; /* 0x49E040 */
    for (k = 0; k < 3; k++) {
        const float unit = length ? (float)((double)dir[k] / length) : 0.0f;
        out[k] = (int32_t)((double)from[k] + (float)(dist * unit));
    }
}

void ow_hy_move(ow_hy_actor *a, ow_hy_ground_fn ground_fn, void *user, int32_t scale)
{
    ow_hy_ground gr;
    int32_t m0[9], probe[3];
    int32_t speed, down, nz_limit, drop, thresh, ground_z;
    int i;

    if (a == NULL || !a->has_model || ground_fn == NULL)
        return;
    if (a->placed) {
        ow_hy_show(a);
        return;
    }

    /* The model's angles are the last update's. */
    ow_col_angles_to_matrix(a->model.ang, m0);
    if (a->body.neg_normal[2] > -0x800) {
        for (i = 0; i < 3; i++)
            probe[i] = a->pos[i];
        speed = 0;
    } else {
        /* the last ground faced down: probe speed * 32 ahead */
        int32_t v[3], r[3];
        speed = a->speed;
        v[0] = 0;
        v[1] = (int32_t)((uint32_t)speed << 5);
        v[2] = 0;
        ow_col_mat3_mul_vec_t(m0, v, r);
        for (i = 0; i < 3; i++)
            probe[i] = hy_add(a->pos[i], r[i]);
    }
    down = (a->body.mode == 0) ? 0x14 : 0x96;
    ground_fn(user, probe, 5, down, &gr);

    nz_limit = gr.heightfield ? -0x400 : -0x60E;
    drop = hy_sub(a->pos[2], gr.z);
    thresh = hy_add((int32_t)((uint32_t)(int32_t)a->height << 5), 0x2580);
    if (drop >= thresh) {
        /* falling */
        a->body.f68 = 1;
        a->falling = 1;
        for (i = 0; i < 3; i++)
            a->body.saved_pos[i] = a->pos[i];
        a->fall_frames = hy_add(a->fall_frames, 1);
        if (speed != 0)
            ground_fn(user, a->pos, 5, down, &gr);
        ground_z = gr.z;
    } else if ((int32_t)gr.n[2] > nz_limit) {
        /* too steep: treated as level */
        a->body.f68 = 1;
        a->falling = 1;
        for (i = 0; i < 3; i++)
            a->body.saved_pos[i] = a->pos[i];
        ground_z = gr.z;
        a->fall_frames = 0;
        gr.n[0] = 0;
        gr.n[1] = 0;
        gr.n[2] = (int16_t)(uint16_t)0xF000u;
    } else {
        int32_t s = ow_col_sin_4c51c4((int32_t)a->ang[0]);
        ground_z = hy_add(gr.z, hy_sar(hy_mul(s, (int32_t)((uint32_t)speed << 5)), 12));
        a->falling = 0;
        a->body.f68 = 0;
        a->fall_frames = 0;
    }
    a->fell_long = (a->fall_frames >= 0x2D) ? 1 : 0;
    a->body.neg_normal[0] = -(int32_t)gr.n[0];
    a->body.neg_normal[1] = -(int32_t)gr.n[1];
    a->body.ground_z = ground_z;
    a->body.neg_normal[2] = -(int32_t)gr.n[2];

    for (i = 0; i < 3; i++)
        a->model.ang[i] = a->ang[i];
    ow_col_angles_to_matrix(a->model.ang, a->model.mat);

    if (a->body.mode != 1) {
        int32_t pitch, roll;
        ow_hy_slope(a->model.mat, gr.n, &pitch, &roll);
        a->ang[0] = (int16_t)ow_body_angle_approach_i16((int32_t)a->ang[0], pitch, 6, scale);
        a->ang[1] = (int16_t)ow_body_angle_approach_i16((int32_t)a->ang[1], roll, 6, scale);
    }

    if (a->body.mode == 0) {
        int32_t target = hy_add((int32_t)((uint32_t)(int32_t)a->height << 5), ground_z);
        int32_t z = a->pos[2];
        if (target > z) {
            a->pos[2] = hy_sar(hy_add(target, z), 1);  /* halfway up */
        } else if (a->falling) {
            int32_t d = hy_sar(hy_mul(a->fall_frames, a->fall_frames), 3);
            if (d >= 0x100)
                d = 0x100;
            a->pos[2] = hy_sub(a->pos[2], d);
        } else if (target < z) {
            a->pos[2] = target;                         /* down at once */
        }
    }

    a->model.dirty = 1;
    for (i = 0; i < 3; i++)
        a->model.pos[i] = a->pos[i];
}

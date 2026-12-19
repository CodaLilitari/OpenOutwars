#ifndef OW_HYDRAN_H
#define OW_HYDRAN_H

/* OpenOutwars: the body and the behavior stack of the Hydran actors,
 * ported from outwars.exe (GOG 1.00). docs/reverse-engineering.md, "Hydran
 * brain and body", describes the original.
 *
 *   - ow_hy_body_reset          <- body_reset (0x451E80)
 *   - ow_hy_body_tick           <- body_tick (0x451F30)
 *   - ow_hy_entry_clear         <- 0x451FCC
 *   - ow_hy_brain_reset         <- 0x417978
 *   - ow_hy_brain_set_behavior  <- table10c_2d0_set_417f98 (0x417F98)
 *   - ow_hy_behavior_push       <- behavior_push (0x4179EC)
 *   - ow_hy_behavior_clear_below_120 <- 0x41792C
 *   - ow_hy_behavior_stack_tick <- behavior_stack_tick (0x417DB0)
 *   - ow_hy_beh_*               <- the handlers of behavior states 0 to 8
 *                                  (beh_drive 0x4102FC .. beh_stop_turn 0x4109C0)
 *   - ow_hy_laborer_behaviors   <- the table laborer_setup (0x444A50) registers
 *   - ow_hy_flyer_behaviors     <- type 1060's handler table (0x4324B0)
 *   - ow_hy_bind_body           <- hydran_bind_body (0x447E9C)
 *   - ow_hy_move                <- hydran_move (0x4481A8): ground following
 *   - ow_hy_ground_test         <- ballistic_ground_test (0x437F04)
 *
 * The body moves its actor: each tick it adds an angular velocity to the
 * actor's angles, rotates a local velocity by them and adds that to the
 * position. Behaviors set those two velocities. The brain keeps at most five
 * behaviors in descending order of priority and runs the top one's handler;
 * a handler that returns 1 is done and its behavior is popped.
 *
 * hydran_move keeps the actor on the ground and tilted to it; it does not
 * move it across the ground. It asks the ground below through a function
 * (ow_hy_ground_fn), which is ow_hy_ground_test in the game and a synthetic
 * floor in the tests.
 *
 * "scale" is the frame scale approach_i32 (0x4C650C) divides by ([0x52CEC4]
 * in the original), as in ow_body_approach_i32. Not ported yet: state 21's
 * handler (0x4115EC) and the AI rules that push behaviors. */

#include <stdint.h>

#include "ow_collide.h"
#include "ow_formats.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OW_HY_MAX_BEHAVIORS 5
#define OW_HY_MAX_STATES    25   /* handler table +0x10C .. +0x16C */
#define OW_HY_CLEAR_BELOW   120  /* 0x41792C keeps priorities of 0x78 and up */

/* A behavior's entry (0x28 bytes in the original). */
typedef struct ow_hy_entry {
    int32_t vel[3];     /* +0x00 target local velocity */
    int32_t turn_rate;  /* +0x0C */
    int32_t rate;       /* +0x10 easing rate */
    int16_t ang[3];     /* +0x14 target angles (pitch, roll, yaw) */
    int32_t count;      /* +0x1C frames counted */
    int32_t duration;   /* +0x20 */
    int32_t f24;        /* +0x24 read by state 21 */
} ow_hy_entry;

/* The body (actor +0xCC). pos and ang point at the actor (hydran_bind_body,
 * 0x447E9C: +0x24 and +0x30). */
typedef struct ow_hy_body {
    int32_t  vel[3];       /* +0x00 local velocity */
    int32_t *pos;          /* +0x0C */
    int16_t *ang;          /* +0x10 */
    int32_t  prev_pos[3];  /* +0x14 */
    int16_t  prev_ang[3];  /* +0x20 */
    int32_t  rate;         /* +0x28 current easing rate */
    int32_t  f2c;          /* +0x2C */
    int32_t  world_vel[3]; /* +0x30 */
    int16_t  ang_vel[3];   /* +0x3C */
    int32_t  f44, f48, f4c;
    int32_t  f50;          /* +0x50: state 21 sets it, beh_stop_turn clears it */
    uint8_t  f54;
    int32_t  f58, f5c, f60;
    int32_t  f64;          /* +0x64: -0x1000 after a reset */
    uint8_t  f68;
    int32_t  f6c, f70, f74;
} ow_hy_body;

typedef int (*ow_hy_handler)(ow_hy_body *b, ow_hy_entry *e, int32_t scale);

/* The behavior stack of the brain (ground actor +0x188, flyer +0x184). */
typedef struct ow_hy_brain {
    int32_t       count;                          /* +0x04 */
    int32_t       state[OW_HY_MAX_BEHAVIORS];     /* +0x08 */
    int32_t       priority[OW_HY_MAX_BEHAVIORS];  /* +0x1C */
    int32_t       tag[OW_HY_MAX_BEHAVIORS];       /* +0x30 */
    ow_hy_entry   entry[OW_HY_MAX_BEHAVIORS];     /* +0x44 */
    ow_hy_handler handler[OW_HY_MAX_STATES];      /* +0x10C */
    int32_t       anim[OW_HY_MAX_STATES];         /* +0x2D0 */
} ow_hy_brain;

void ow_hy_body_reset(ow_hy_body *b);
void ow_hy_body_tick(ow_hy_body *b);

void ow_hy_entry_clear(ow_hy_entry *e);
void ow_hy_brain_reset(ow_hy_brain *br);
void ow_hy_brain_set_behavior(ow_hy_brain *br, int32_t state, ow_hy_handler h,
                              int32_t anim);
void ow_hy_behavior_push(ow_hy_brain *br, int32_t state, int32_t priority,
                         int32_t tag, const ow_hy_entry *e);
void ow_hy_behavior_clear_below_120(ow_hy_brain *br);
/* behavior_push_replace (0x417B64): nothing when the same state, tag and
 * priority are on the stack; otherwise overwrites the first entry of lower
 * priority, or of the same priority and state, or appends (at most 5). */
void ow_hy_behavior_push_replace(ow_hy_brain *br, int32_t state, int32_t priority,
                                 int32_t tag, const ow_hy_entry *e);

/* angle_wrap_i32 (0x4C63A4) */
int32_t ow_hy_angle_wrap(int32_t a);

void ow_hy_behavior_stack_tick(ow_hy_brain *br, ow_hy_body *b, int32_t scale);

int ow_hy_beh_drive(ow_hy_body *b, ow_hy_entry *e, int32_t scale);           /* state 0 */
int ow_hy_beh_stop(ow_hy_body *b, ow_hy_entry *e, int32_t scale);            /* states 1, 9 */
int ow_hy_beh_turn_right(ow_hy_body *b, ow_hy_entry *e, int32_t scale);      /* state 2 */
int ow_hy_beh_turn_left(ow_hy_body *b, ow_hy_entry *e, int32_t scale);       /* state 3 */
int ow_hy_beh_turn(ow_hy_body *b, ow_hy_entry *e, int32_t scale);            /* state 4 */
int ow_hy_beh_stop_turn_right(ow_hy_body *b, ow_hy_entry *e, int32_t scale); /* state 5 */
int ow_hy_beh_stop_turn_left(ow_hy_body *b, ow_hy_entry *e, int32_t scale);  /* state 6 */
int ow_hy_beh_stop_turn(ow_hy_body *b, ow_hy_entry *e, int32_t scale);       /* state 7 */
int ow_hy_beh_drive_turn(ow_hy_body *b, ow_hy_entry *e, int32_t scale);      /* state 8 */
int ow_hy_beh_halt(ow_hy_body *b, ow_hy_entry *e, int32_t scale);  /* berzerkers' 1, 9 */

/* laborer_setup's registrations, after ow_hy_brain_reset (state 21 is left
 * unset until its handler is ported). */
void ow_hy_laborer_behaviors(ow_hy_brain *br);
/* walking_berzerker_setup's (types 1150 and 1160): the laborer's, with
 * 0x4104CC (ow_hy_beh_halt) for states 1 and 9. */
void ow_hy_berzerker_behaviors(ow_hy_brain *br);
/* walking_assassin_setup's (0x419A70, type 1070): the laborer's handlers
 * with the animations 1 but 0 for state 1 and 5 for state 9 (its idle),
 * and states 10 (0x410EF4, animation 6) and 11 (0x4103A0, animation 4),
 * not ported. */
void ow_hy_assassin_behaviors(ow_hy_brain *br);
/* Type 1060 uses the same body binding (0x432E90) and stack tick. After
 * reset, register halt (1), drive and wait (13, 14), then yaw (15..17)
 * and pitch (18..20) with unchanged velocity, braking or drive. */
void ow_hy_flyer_behaviors(ow_hy_brain *br);

/* What ballistic_ground_test (0x437F04) leaves at 0x657264. */
typedef struct ow_hy_ground {
    uint8_t b0;           /* +0x00 */
    uint8_t terrain;      /* +0x01: the ramps answered and the ray did not */
    int32_t z;            /* +0x04 */
    int16_t n[3];         /* +0x08: inward normal, about (0, 0, -0x1000) on a level floor */
    int32_t heightfield;  /* +0x10 (0x657274): the ray hit a heightfield */
} ow_hy_ground;

typedef void (*ow_hy_ground_fn)(void *user, const int32_t pos[3],
                                int32_t up_tiles, int32_t down_tiles,
                                ow_hy_ground *out);

/* The ground test's world. The original's terrain query block (0x657278)
 * is shared by every caller and keeps the previous point; so is this. */
typedef struct ow_hy_ground_ctx {
    const ow_dpc_scene    *scene;
    const ow_ramps_world  *ramps;
    int32_t                query_point[3];
    int                    has_query;
} ow_hy_ground_ctx;

/* Matches ow_hy_ground_fn; user is an ow_hy_ground_ctx. */
void ow_hy_ground_test(void *user, const int32_t pos[3], int32_t up_tiles,
                       int32_t down_tiles, ow_hy_ground *out);

/* The visual at actor +4 (only the fields hydran_move writes). */
typedef struct ow_hy_model {
    int32_t dirty;      /* +0x0C */
    int32_t mat[9];     /* +0xB4 */
    int16_t ang[3];     /* +0xE4 */
    int32_t pos[3];     /* +0xEC */
} ow_hy_model;

/* A Hydran ground actor: the fields the ported routines use, named after
 * their offsets in the original's object. */
typedef struct ow_hy_actor {
    int          has_model;     /* +0x04 != NULL */
    ow_hy_model  model;
    uint8_t      placed;        /* +0x14: hydran_move only copies to the model */
    int32_t      pos[3];        /* +0x24 */
    int16_t      ang[3];        /* +0x30: pitch, roll, yaw */
    ow_hy_body   body;          /* +0xCC */
    int32_t      mode;          /* +0x11C: 0 follows the ground, 1 neither
                                   tilts nor moves in z, others tilt only */
    int32_t      ground_z;      /* +0x124 */
    int32_t      neg_normal[3]; /* +0x128 .. +0x130: the ground normal, negated */
    uint8_t      f134;          /* +0x134 */
    int32_t      saved_pos[3];  /* +0x138 */
    int8_t       height;        /* +0x154: stands height * 32 above the ground */
    uint8_t      falling;       /* +0x1B8 */
    int32_t      speed;         /* +0x1D8 */
    int32_t      fall_frames;   /* +0x1EC */
    int32_t      fell_long;     /* +0x1F0: fall_frames reached 45 */
    ow_hy_brain  brain;         /* +0x188 points at it in the original */
} ow_hy_actor;

/* hydran_bind_body (0x447E9C): the body moves pos and ang. */
void ow_hy_bind_body(ow_hy_actor *a);

/* hydran_move (0x4481A8). */
void ow_hy_move(ow_hy_actor *a, ow_hy_ground_fn ground, void *user, int32_t scale);

/* The integer square root hydran_move inlines twice, with its signed
 * compares (exposed for tests). */
uint32_t ow_hy_isqrt(uint32_t v);

#ifdef __cplusplus
}
#endif

#endif /* OW_HYDRAN_H */

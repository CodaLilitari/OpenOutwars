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
 *   - ow_hy_brain_tick          <- hydran_brain_tick (0x417FA8)
 *   - ow_hy_motion_step         <- track_update (0x416BBC) with 0x4169B8
 *   - ow_hy_beh_*               <- the handlers of behavior states 0 to 8
 *                                  (beh_drive 0x4102FC .. beh_stop_turn 0x4109C0)
 *   - ow_hy_ground_behaviors    <- the tables that the ground classes' setups
 *                                  register, with the leap (0x410EF4), the dash
 *                                  (0x4103A0), the hopper's crouch (0x410E38) and
 *                                  landing (0x410420) and the jolt (0x4115EC)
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
 * in the original), as in ow_body_approach_i32. The AI rules that push
 * behaviors are in ow_hy_rules.c and ow_hy_ground_rules.c. */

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
    int32_t f24;        /* +0x24: how far the leap (10) or the jolt (21) has come */
} ow_hy_entry;

/* The body (actor +0xCC, so its +0x50 to +0x74 are the actor's +0x11C to
 * +0x140). pos and ang point at the actor (hydran_bind_body, 0x447E9C: +0x24
 * and +0x30). */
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
    int32_t  mode;          /* +0x50: 0 follows the ground, 1 neither tilts nor moves
                               in z (the leaps are in it), others tilt only */
    uint8_t  f54;
    int32_t  ground_z;      /* +0x58 */
    int32_t  neg_normal[3]; /* +0x5C: the ground normal, negated; (0, 0, -0x1000) after a reset */
    uint8_t  f68;
    int32_t  saved_pos[3];  /* +0x6C */
    /* what the leap asks the world, as ow_hy_world has it, and the knock's
     * random numbers: the actor's tick sets them */
    int    (*ray_hit)(void *user, const int32_t a[3], const int32_t b[3], int *id);
    void    *ray_user;
    uint32_t *seed;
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

/* What a ground class's setup registers, after ow_hy_brain_reset: which
 * handler each state has and which motion shows it. */
void ow_hy_ground_behaviors(ow_hy_brain *br, int32_t type);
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
    int32_t rows;         /* ow_col_ray_result.rows */
} ow_hy_ground;

typedef void (*ow_hy_ground_fn)(void *user, const int32_t pos[3],
                                int32_t up_tiles, int32_t down_tiles,
                                ow_hy_ground *out);

/* The ground test's world. All units and shots share the last member
 * (0x657278). Without it a test knows nothing of the one before. */
typedef struct ow_hy_ground_ctx {
    const ow_dpc_scene    *scene;
    const ow_ramps_world  *ramps;
    ow_col_ramp_query     *asked;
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

/* The brain's sequencer (+0x174): which of its class's eight motions the
 * model goes through, and how far it is. A new motion begins with the next
 * frame that is drawn. */
#define OW_HY_MOTIONS 8
typedef struct ow_hy_motion {
    int32_t now;    /* +0x14C: -1 before the first */
    int32_t next;   /* +0x150: the one to begin, -1 for none */
    int32_t frame;  /* the current one's +0x10, the frame to show next */
    int32_t shown, shown_frame; /* what the model shows since the last step */
} ow_hy_motion;

/* A Hydran ground actor: the fields the ported routines use, named after
 * their offsets in the original's object. */
typedef struct ow_hy_actor {
    int          has_model;     /* +0x04 != NULL */
    ow_hy_model  model;
    uint8_t      placed;        /* +0x14: hydran_move only copies to the model */
    int32_t      pos[3];        /* +0x24 */
    int16_t      ang[3];        /* +0x30: pitch, roll, yaw */
    ow_hy_body   body;          /* +0xCC */
    int8_t       height;        /* +0x154: stands height * 32 above the ground */
    uint8_t      falling;       /* +0x1B8 */
    int32_t      speed;         /* +0x1D8 */
    int32_t      fall_frames;   /* +0x1EC */
    int32_t      fell_long;     /* +0x1F0: fall_frames reached 45 */
    ow_hy_brain  brain;         /* +0x188 points at it in the original */
    ow_hy_motion motion;        /* +0x174 of the brain */
} ow_hy_actor;

/* hydran_bind_body (0x447E9C): the body moves pos and ang. */
void ow_hy_bind_body(ow_hy_actor *a);

/* No motion yet, as the constructor leaves it (0x416A60). */
void ow_hy_motion_reset(ow_hy_motion *m);
/* hydran_brain_tick (0x417FA8): the top behavior's motion, then the stack. */
void ow_hy_brain_tick(ow_hy_actor *a, int32_t scale);
/* The class's +0x1C (0x448730), once for each frame that shows the actor:
 * begins the motion that waits and goes on by a frame. Walking and running
 * (1 and 2) follow the body's speed, forward or back, and the turn on the
 * spot (3) its direction. Falling (4) and the two that stand for a pose (6
 * and 7) end on their last frame in some classes. */
void ow_hy_motion_step(ow_hy_actor *a, int32_t type);
/* What a class's setup registers with 0x416AD4: how many frames a motion has,
 * and the speed that 1 and 2 divide by for a step. Returns 0 for a motion it
 * does not have. */
int ow_hy_motion_info(int32_t type, int32_t motion, int32_t *frames, int32_t *pace);

/* hydran_move (0x4481A8). */
void ow_hy_move(ow_hy_actor *a, ow_hy_ground_fn ground, void *user, int32_t scale);

/* The integer square root hydran_move inlines twice, with its signed
 * compares (exposed for tests). */
uint32_t ow_hy_isqrt(uint32_t v);

/* What hydran_move, the vehicles and the marines have in common */
/* The visual goes to the actor, turned as he is, and is shown. */
void ow_hy_show(ow_hy_actor *a);
/* The pitch and the roll toward a slope, by its normal, for somebody who is
 * turned as mat says (hydran_move and 0x4A66FC) */
void ow_hy_slope(const int32_t mat[9], const int16_t n[3], int32_t *pitch, int32_t *roll);
/* What is left of an angle within half a turn either way, by turns of 4096
 * (0x49E014); ow_hy_angle_wrap goes by 4095. */
int32_t ow_hy_turn_wrap(int32_t d);
/* vec3_look_angles (0x49DF20): the angles from one place to another, the pitch
 * by the level distance */
void ow_hy_look_angles(const int32_t from[3], const int32_t to[3], int16_t out[3]);
/* The point so far along the way from one place to another, in the original's
 * floating point (0x49E040, as 0x4A08B0 and 0x4A6144 use it) */
void ow_hy_point_along(const int32_t from[3], const int32_t to[3], float dist, int32_t out[3]);

#ifdef __cplusplus
}
#endif

#endif /* OW_HYDRAN_H */

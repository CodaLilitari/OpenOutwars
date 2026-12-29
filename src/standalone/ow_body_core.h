#ifndef OW_BODY_CORE_H
#define OW_BODY_CORE_H

/* OpenOutwars Stage 1 (Item 5): Verified Hook Player Body Physics Core.
 *
 * 64-bit UB-free pure-C11 port of the verified Phase 2 hook routines from
 * src/hook/angles.c, src/hook/vec.c, and src/hook/mission.c:
 *
 *   - ow_body_approach_i32         <- approach_i32              (0x4C650C)
 *   - ow_body_angle_approach_i16   <- angle_approach_i16        (0x4C6404)
 *   - ow_body_angle_wrap_16        <- angles_wrap_i16           (0x4C6324 / 0x4C63DC)
 *   - ow_body_mis_deg_to_ow        <- mis_spawn_angle_conv      (0x483C1F..0x483CB6)
 *   - ow_body_frame_clock_update   <- frame_clock_update        (0x4CC53C/44/5C)
 *   - ow_body_init_for_suit        <- player_body_init          (0x42EC80..0x42EFA4)
 *   - ow_body_toggle_glider        <- mission_sim_tick glider   (0x433F70 + 0x431A60)
 *   - ow_body_control_tick         <- player_body_control_tick  (0x428980)
 *                                     + kbd_*_read              (0x42C314/CAE4/D094/DD84)
 *                                     + player_dead_body_tick   (0x42F568)
 *                                     + player_angles_integrate (0x42B9D4)
 *                                     + player_pos_integrate    (0x42BBCC)
 *                                     + player_physics_collide  (0x42F8E0)
 *   - ow_body_world_bounds_check   <- player_world_bounds_check (0x470EA4)
 *   - ow_body_death_timers_tick    <- player_local_actions_tick (0x46E974 #10)
 *
 * Pure C11, zero OS/SDL/GL dependencies, 64-bit & WASM32 safe.
 */

#include "standalone/ow_collide.h"
#include "standalone/ow_formats.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Exact outwars.exe frame clock (0x52CEC0..CC, 0xF8FFE8..F8FFF0, mission.c:7704-7746). */
typedef struct ow_body_clock {
    int32_t  dt_ticks;     /* 0x52CEC0: initial 2 before first clock update */
    int32_t  scale;        /* 0x52CEC4: initial 20, clamped [12..70] */
    int32_t  fps;          /* 0x52CECC: initial 20 */
    float    frames_60hz;  /* 0xF8FFE8: initial 0.0f on tick 0 when dt_us == 0 */
    float    seconds;      /* 0xF8FFEC: the frame's time, at most 0.5; 0 on tick 0 */
    uint32_t frame_count;  /* 0xF8FFF0: initial 0 on tick 0, ++ when dt_us > 0 */
} ow_body_clock;

/* The views of the player (+3 of the body). All but the last have a key and a
 * name on the game's reference card. */
enum {
    OW_VIEW_FIRST      = 0x0A, /* 1st person */
    OW_VIEW_NEAR       = 0x0B, /* near 3rd person, with which every mission begins */
    OW_VIEW_FAR        = 0x0C, /* far 3rd person */
    OW_VIEW_HELICOPTER = 0x0D, /* helicopter mode: from high up behind him */
    OW_VIEW_DROP       = 0x0E, /* drop camera: it stays where it is and looks at him */
    OW_VIEW_CLOSE      = 0x0F  /* right behind him, where the level says so (0x1645) */
};

/* The keys for them, in the order in which they are looked at (0x49 to 0x4F) */
enum {
    OW_VIEW_KEY_NONE     = -1,
    OW_VIEW_KEY_PREVIOUS = 0,
    OW_VIEW_KEY_NEXT     = 1,
    OW_VIEW_KEY_FIRST    = 2   /* and on from there one for each view with a key */
};

/* The player's camera, which shows the picture (0x4E1BD0). Its angles are the
 * body's view. */
typedef struct ow_body_camera {
    int32_t pos[3];       /* +0x364 */
    int32_t rate;         /* +0x388: how fast it follows */
    int32_t height[3];    /* +0x314, +0x320, +0x344: how high above him in the near, the far
                             and the close view */
    int32_t walled;       /* +0x390: for how many ticks something has been between him and it */
    int32_t behind[9];    /* 0xF853E8: how the last chase camera was turned */
    int     view;         /* OW_VIEW_* */
    int     outside;      /* 0x6488E8: the view before the close one */
    int     key_down;     /* a key for a view is down (0x527C3C is 0) */
    int     hazy;         /* set for a level whose close view and water have a fog of their own */
    int32_t fog, reach;   /* there, how far that and the picture reach in meters (0x4E7EA8,
                             0x4D4DEC), or 0 for the mission's own */
} ow_body_camera;

/* How far the mouse has gone since the last update, each way. A game that asks for it takes
 * it (0x4F3C7C), so it does one thing only. */
typedef struct ow_body_mouse {
    int32_t left, right, up, down;
} ow_body_mouse;

/* Per-player exact body state matching outwars.exe body (player+0x44, ~0x3D0 bytes)
 * and player death/OOB timers (0x4610, 0x4612, 0x4614). */
typedef struct ow_body_state {
    int      initialized;

    /* Pose & fixed-point matrices */
    int16_t  angles[3];       /* +0x260..0x264: [pitch, roll, yaw] (4096ths, +pitch = nose down) */
    int16_t  move_angles[3];  /* +0x270..0x274: movement basis angles copied when grounded/glider */
    int16_t  aim[3];          /* +0x268: how he was turned after his own last update, whoever has turned
                                 him since, and aim_off besides. He aims that way, and his camera
                                 follows it. */
    int32_t  aim_off[3];      /* +0x51C: how far he aims away from that, up and down and to a side */
    int16_t  prev_angles[3];  /* +0x284..0x288: previous-tick angles for 0x42F8E0 */
    int32_t  rot[9];          /* +0x28C: angles_to_matrix(angles), built by 0x42B9D4 before collision */
    int32_t  obj_rot[9];      /* visual object +0xB4: copy of rot made by player_sim_tick (0x47117C)
                                 after the body tick (mission.c:26336); the next tick's 0x42F8E0
                                 probes use it */
    int32_t  move_rot[9];     /* +0x2BC: angles_to_matrix(move_angles) */

    /* The chase camera's angles (+0x35C). They follow the body's, and the
     * muzzles of the local player's guns turn with them. */
    int16_t  view[3];
    int32_t  view_rate;       /* +0x38C: how fast the pitch follows */
    int32_t  view_jolt;       /* +0x394: a heavy hit's, until it dies away */

    /* Local-frame linear velocity & angular velocity */
    int32_t  vel[3];          /* +0x70..0x78: [vx_right, vy_fwd, vz_up] (local frame!) */
    int32_t  ang_vel[3];      /* +0x7C..0x84: [vpitch, vroll, vyaw] */
    int32_t  imp[3];          /* +0x94..0x9C: collision impulse decayed at rate 10 */
    int32_t  prev_pos[3];     /* +0x278..0x280: previous post-collision world pos */
    int32_t  last_safe_pos[3];/* +0x2F4..0x2FC */
    int32_t  ground_z;        /* +0x2F0 (OW_COL_NO_GROUND_Z when none) */
    int32_t  clearance;       /* +0x2EC = pos.z - ground_z - 0x60 */
    int32_t  pitch_tilt;      /* +0x23C: he leans into his flight; joint 1 of his model takes it (+0x130 of his motion) */
    int16_t  bent[3];         /* +0x234: his own shots and those of others throw his torso about (+0x128 of his motion) */

    /* Suit-derived physics parameters (0x42EE8A..0x42EFA4) */
    int32_t  dead_glider_accel;/* +0xB8 = 0x20 */
    int32_t  walk_speed;      /* +0xBC = 0x90 */
    int32_t  run_speed;       /* +0xC0 = 0x410 / 0x360 / 0x2A0 / 0x310 */
    int32_t  strafe_speed;    /* +0xC4 = 0x120 */
    int32_t  air_speed;       /* +0xC8 = run_speed + 0x120 */
    int32_t  glider_max;      /* +0xCC = 0x8D0 */
    int32_t  terminal_fall;   /* +0xD0 = 0xEB0 */
    int32_t  roll_accel;      /* +0xD8 = 0xBB8 */
    int32_t  ground_yaw_rate; /* +0xE8 = 0x1C40 */
    int32_t  glider_pitch_rate;/* +0xEC = 0x1C40 */
    int32_t  glider_roll_rate;/* +0xF0 = 0x1100 */
    int32_t  air_yaw_rate;    /* +0xF4 = 0x1C40 */

    /* Counters (i16) */
    int16_t  strafe_l_cnt;    /* +0x5A */
    int16_t  strafe_r_cnt;    /* +0x5C */
    int16_t  glider_anim_cnt; /* +0x5E how far the wings are open: 8 is all the way */
    int16_t  air_frames;      /* +0x60 */
    int16_t  water_frames;    /* +0x62 */
    uint16_t idle_time;       /* +0x64, elapsed idle ticks */
    uint16_t idle_limit;      /* +0x66, next fidget */
    int32_t  posture_time;    /* +0x10C + 0x138, includes negative start delay */
    int32_t  posture_rate;    /* +0x10C + 0x13C: 8, eleven when he strafes, half of it in the water */
    uint8_t  posture;         /* +0x24C, motion.ff slot */
    uint8_t  posture_new;     /* +0x08: it has just begun */
    uint8_t  motion_female;   /* +0x02, second motion set */
    uint8_t  fidget_index;    /* local player's 0x643260 */
    int16_t  quickturn_cnt;   /* +0x68 */

    /* Status & control flags matching body bytes */
    uint8_t  own_eyes;        /* +0x03 is 0x0A: seen from there he does not lean when he turns */
    uint8_t  held;            /* +0x04: in an assassin's grip (0x46E46C, 0x46E4AC). The body
                                 then ticks without controls (0x47117C passes input slot 1) */
    uint8_t  carried;         /* somebody has moved him since his last update, and his body is not
                                 where he is seen (+0x24 of the player) */
    int32_t  carried_to[3];   /* but here (+0x254), turned like this */
    int16_t  carried_ang[3];
    uint8_t  pulled;          /* a bolt has taken him along since then, and only his figure is still there (0x43883C) */
    int32_t  figure[3];       /* where his last update has put his figure (+0xEC), which shots meet all the while */
    uint8_t  glider_active;   /* +0x05 */
    uint8_t  wide;            /* the points with which he meets the world are those for the wings (0x431A60). Nobody
                                 changes them for a player at another machine when his wings open or fold */
    uint8_t  in_water;        /* +0x07 */
    uint8_t  any_collision;   /* +0x0C */
    uint8_t  glider_crash;    /* +0x0E */
    uint8_t  bounce_flags[8]; /* +0x0F..0x16 */
    ow_col_ramp_query ramp_query; /* +0x398 */
    int32_t  squeeze[3];      /* 0x6488DC: which way the last two walls pressed him.
                                 It keeps its value, and pushes him again when
                                 he bounces off a single one */
    uint8_t  infinite_fuel;   /* +0x17 */
    uint8_t  jet_active;      /* +0x18 */
    uint8_t  airborne;        /* +0x19 (grounded == !airborne) */
    uint8_t  prev_airborne;   /* +0x1A */
    uint8_t  landed_flag;     /* +0x1D */
    uint8_t  stop_anim_flag;  /* +0x1E */
    uint8_t  glider_flip;     /* +0x1F */
    uint8_t  glider_inverted; /* +0x20 */
    uint8_t  glider_roll_lock;/* +0x21 */
    uint8_t  glider_stalled;  /* +0x22 */
    uint8_t  walk_flag;       /* +0x23 */
    uint8_t  run_flag;        /* +0x24 */
    uint8_t  back_flag;       /* +0x25 */
    uint8_t  strafe_l;        /* +0x26 */
    uint8_t  strafe_r;        /* +0x27 */
    uint8_t  turn_l;          /* +0x28 */
    uint8_t  turn_r;          /* +0x29 */
    uint8_t  quickturn;       /* +0x2A */
    uint8_t  roll_l;          /* +0x2B */
    uint8_t  roll_r;          /* +0x2C */
    uint8_t  roll_keys;       /* +0x4B, +0x4C: a key to roll the glider is down */
    uint8_t  pitch_u;         /* +0x2D */
    uint8_t  pitch_d;         /* +0x2E */
    uint8_t  in_updraft;      /* +0x2F */
    uint8_t  firing;          /* +0x30: he pulls a trigger */
    uint8_t  dead_init;       /* +0x31 */
    uint8_t  dead;            /* +0x32 */
    uint8_t  killzone_hit;    /* +0x33 */
    uint8_t  hidden;          /* there is nothing left of him to be seen: +0xC of his visual is 0 */
    uint8_t  death_posture;   /* +0x24E: how he falls, taken over once dead_init is seen */
    uint8_t  fall_dmg_raw;    /* +0x39 */
    uint8_t  glider_latch;    /* 0x527C34: 1 when toggle key released */
    uint8_t  aim_only;        /* +0x3C: the key is down with which the mouse only aims, */
    uint8_t  aim_free;        /* 0x656DAC: or that is so until the other key is pressed again, */
    uint8_t  aim_key;         /* 0x527B40 is 0: which is down */
    uint8_t  nose_by_mouse;   /* 0x6488D7: with what he has last put his nose down */
    ow_body_mouse look;       /* +0x3D to +0x40: how far it has gone when it only aimed */

    /* Death & OOB timers on player record (p+0x4610, p+0x4612, p+0x4614) */
    uint8_t  speaks;          /* 0x723658: he will say something when he has fallen */
    uint8_t  falls_crying;    /* 0x723659: his cry falls with him */
    int16_t  death_timer_4610;
    int16_t  fall_death_timer_4612;
    int16_t  oob_timer_4614;
} ow_body_state;

/* Per-tick event outputs reported back to ow_combat / ow_sim (for SFX, damage, telemetry). */
typedef struct ow_body_tick_events {
    int     fall_dmg_hi;       /* >0 if fall damage occurred this tick */
    int     fall_dmg_lo;
    int     glider_crashed;    /* 1 if body[0x0E] && glider_active triggered 20/1 dmg */
    int     in_water;
    int     idle_voice;       /* 0x416434 voice selection, zero if silent */
    int     quick_turn;       /* he turns round, and his camera is slow to follow (0x42B0B2) */
    int     bubble;           /* underwater particle emitted this tick */
    int32_t bubble_pos[3];
    int     in_acid;
    int     acid_dmg;          /* 1 if acid 0x1648 rolled damage */
    int     in_lava;
    int     in_updraft;
    int     in_killzone;
    int     close_view;        /* the place wants the camera close behind him (0x1645) */
    int32_t hf_hit;
    int32_t hf_depth;
    int32_t hf_push[3];
    int32_t left;              /* and he leaves this in that place of the stack for the next player (ctx.left) */
} ow_body_tick_events;

/* A mission begins (0x4A881C). */
void ow_body_camera_init(ow_body_camera *cam);

/* The player comes to life at pos (0x472C28, 0x4734C6): it starts from there,
 * inside of him, with the near view. */
void ow_body_camera_spawn(ow_body_camera *cam, const int32_t pos[3]);

/* camera_tick (0x4A690C) in the camera's view, with its angles in the body's.
 * level: what it does not look through, or NULL. The keys that turn it about
 * the body (0x50 to 0x55) are left out. */
void ow_body_camera_step(ow_body_camera *cam, const int32_t pos[3], ow_body_state *b,
                         const ow_dpc_scene *level, const ow_body_clock *clk);

/* The keys for the views (0x434022), one of OW_VIEW_KEY_* or OW_VIEW_KEY_FIRST + 1
 * and on. One that is held counts once, and none does for the dead. */
void ow_body_camera_key(ow_body_camera *cam, const ow_body_state *b, int key);

/* The place where he is after his step (0x42F984 to 0x42FBF4, 0x4301C3 to
 * 0x430291). close: it wants the close view, which leaves only the one from his
 * eyes alone. was_wet: he was in the water before the step. */
void ow_body_camera_place(ow_body_camera *cam, const ow_body_state *b, int close, int was_wet);

/* His wings have opened or folded (0x434580, 0x4346DA). */
void ow_body_camera_wings(ow_body_camera *cam, int open);

/* Verified fixed-point helpers (0x4C650C, 0x4C6404, 0x4C6324, 0x483C1F) */
int32_t ow_body_approach_i32(int32_t cur, int32_t target, int32_t rate, int32_t scale);
int32_t ow_body_angle_approach_i16(int32_t cur, int32_t tgt, int32_t rate, int32_t scale);
int16_t ow_body_angle_wrap_16(int32_t a);
void    ow_body_angles_wrap_i16(int16_t a[3]);
/* 0 to 4095, not yet within half a turn */
int16_t ow_body_mis_deg_to_ow(int32_t deg);

/* Frame clock (0x4CC53C/44/5C, ow_frame_clock_update) */
void    ow_body_frame_clock_reset(ow_body_clock *clk);
void    ow_body_frame_clock_update(ow_body_clock *clk, int32_t explicit_dt_ticks, uint32_t dt_us);

/* Body initialization & glider toggle (0x42EC80..0x42EFA4, 0x433F70) */
void    ow_body_init_for_suit(ow_body_state *b, int suit_cls,
                              const int32_t pos[3], const int16_t angles_ow[3],
                              int start_glider);
/* The same for somebody who comes back to life (0x4732C0). What 0x42EAF4 leaves alone is still as it was. */
void    ow_body_comes_back(ow_body_state *b, int suit_cls, const int32_t pos[3], const int16_t angles_ow[3],
                           int start_glider);
/* The key for the wings. A player has them, in whatever suit, in a mission that
 * begins on them. Returns 1 when they come out, -1 when they fold. */
int     ow_body_toggle_glider(ow_body_state *b, int key_down, int has_wings);

/* 0x5277D0, shared by player and marine motion slots. */
int32_t ow_body_motion_delay(int clip);
/* It begins (motion_set_start, 0x414E88). */
void    ow_body_motion_begin(ow_body_state *b, int clip);
/* Whether it begins again when it is over (+0x17C of its record). */
int     ow_body_motion_loops(int clip);
/* How the joints of a suit's model stand: where the first one is (+0x120 of its
 * motion's record), and how each is turned (+4, 16 bytes each) */
enum { OW_MOTION_JOINTS = 18 };
typedef struct ow_motion_pose {
    int16_t pos[3];
    int16_t turned[OW_MOTION_JOINTS][3];
} ow_motion_pose;

/* motion_advance (0x41580C) but for the time's own step: how they stand at that
 * time of their motion. Returns the time that this goes by, for one that is
 * over begins again or stays at its end. The faster it goes (rate, 8 as it was
 * recorded), the less ticks each of its frames has. */
int32_t ow_body_motion_pose(ow_motion_pose *pose, const ow_mc_motion *motion, int clip, int32_t time, int32_t rate);

/* Exact player_body_control_tick (0x428980) + angles/pos integrate + 0x42F8E0 collide.
 * actions uses OW_SIM_ACT_* bitmask; mouse_dx to the right and mouse_dy towards him.
 * rng_fn (optional) returns a 15-bit rand() value matching 0x4C65D9 (0..32767). */
typedef int32_t (*ow_body_rand15_fn)(void *user);

/* What hurts him in his own update (0x471C5C from 0x42B564, 0x42FAB3, 0x42FD7F,
 * 0x42FF27 and 0x4314BE), at the very place where it does. */
typedef enum ow_body_hurt {
    OW_BODY_HURT_OTHER,  /* the lava, a deadly place */
    OW_BODY_HURT_ACID,
    OW_BODY_HURT_CRASH,  /* he has hit something with his wings out */
    OW_BODY_HURT_FALL    /* 100: it makes no spark */
} ow_body_hurt;

/* What the place does in which he stands, or what he walks into, besides what
 * it does to his body (0x42F984 to 0x4301B9, 0x4303E7, 0x430465). */
typedef enum ow_body_place {
    OW_BODY_PLACE_SPLASH, /* he comes into the water or out of it */
    OW_BODY_PLACE_AREA,   /* 0x164E or 0x164F, which the script wants to know: which */
    OW_BODY_PLACE_DOOR,   /* 0x1B63: the number of a door */
    OW_BODY_PLACE_LOCK,   /* 0x1B69: the same, of one that wants the key */
    OW_BODY_PLACE_SHUT,   /* 0x1B6B */
    OW_BODY_PLACE_LIFT,   /* 0x1B68 */
    OW_BODY_PLACE_KEY,    /* 0x1B65: he has touched it */
    OW_BODY_PLACE_ITEM,   /* 2500 to 2999, the same: which */
    OW_BODY_PLACE_TELLS,  /* a zone with a command for another node: its offset */
    OW_BODY_PLACE_BASE,   /* 0xC21, the blue team's base (0), or 0xC22, the red one's (1): and 2 when he is in it */
    OW_BODY_PLACE_THING   /* 0xAFA, 0xAFB, 0xAF2: he touches the blue flag, the red one or the ball (0 to 2) */
} ow_body_place;

/* A body-only caller may omit the handlers and read the events as usual. */
typedef struct ow_body_control_context {
    void (*hurt)(void *user, int slot, int source, int raw, int minimum);
    void (*place)(void *user, int slot, int what, int32_t number);
    /* what he is heard with, from where he is at that moment: the sound id of
     * that number begins, as loud as volume says (-1: as it is), or ends */
    void (*sound)(void *user, int slot, int begins, int32_t id, int32_t number, int32_t volume);
    /* it burns there: a cloud so large (ow_effects.h), or smoke that rises */
    void (*burns)(void *user, int slot, const int32_t at[3], int32_t size, int smoke);
    /* he lies dead, and what he has lost flies on (0x42F6F0) */
    void (*loses)(void *user, int slot);
    void *user;
    int slot;
    int scripted;
    const ow_col_crowd *crowd; /* who can be in the way, or NULL */
    int32_t left;              /* what is in the place of the front probe's normal, z, when it has met
                                  nothing: what the last shot has left (ow_col_left), or 0 */
    int helpless;              /* he can do nothing any more with what he presses, but he still aims */
    int other;                 /* he sits at another machine (ow_peers.h). He goes on with what its last message has said:
                                  no key is down here, and only what comes from there turns his arms and begins a motion */
    int waits;                 /* he waits to come back to life and does not even aim */
} ow_body_control_context;

void    ow_body_control_tick(ow_body_state *b,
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
                             ow_body_tick_events *out_ev);

/* Exact player_world_bounds_check (0x470EA4, mission.c:21115-21237).
 * Returns bitmask: bit 0 = OOB kill started (4612==1), bit 1 = OOB warn started (4614==1),
 * bit 2 = OOB warn cleared. */
uint32_t ow_body_world_bounds_check(ow_body_state *b,
                                    int32_t pos[3],
                                    const ow_mis_bound bounds[6]);

/* What is heard of somebody who dies: a cry (a sound), or his last words (a
 * voice, 0x487A10), 0 for none. */
typedef struct ow_body_last_words {
    int cry, voice;
    int goes, ends; /* a cry that falls with him, and one that ends as he lands */
} ow_body_last_words;

/* Exact death timers tick from player_local_actions_tick (0x46E974 #10, mission.c:26028-26185).
 * Returns >0 mission end result code to queue (1 = player dead, 5 = OOB fail) or 0 if none.
 * For MP, sets *out_trigger_mp_respawn instead of queuing mission end: to 1 when he has fallen out
 * of the world, to 2 when he lies there. */
int32_t  ow_body_death_timers_tick(ow_body_state *b,
                                   int32_t dt_ticks,
                                   int is_mp,
                                   ow_body_rand15_fn rng_fn,
                                   void *rng_user,
                                   ow_body_last_words *words,
                                   int *out_trigger_mp_respawn,
                                   int *out_oob_killed_mp);

#ifdef __cplusplus
}
#endif

#endif /* OW_BODY_CORE_H */

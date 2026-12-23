/* OpenOutwars: the projectiles, and what the weapons share.
 *
 * C11 port of the original's projectile code, without pointers into the game
 * or Win32:
 *   - 0x475808 weapon_cooldown_tick        ow_proj_weapon_cooldown_tick
 *   - 0x475628, 0x475418 weapon_launch     ow_proj_leave
 *   - 0x4AA084 projectile_create           ow_proj_kind_of, ow_proj_start
 *   - 0x41E59C, 0x451A80, 0x451624, 0x48FF48, the four movers: ow_proj_fly
 *   - 0x4A8D28 proj_collide_step           ow_proj_notices, ow_proj_land, ow_proj_hit_wall,
 *                                          ow_proj_bounce_off
 *   - 0x477AA0 the contact with an actor   ow_proj_model_contact
 *   - 0x438070 the ground below            ow_proj_ground_below
 *   - 0x4A8C4C the contact with the world  ow_proj_world_ray_test
 *   - 0x4AB374 proj_detonate's reach       ow_proj_splash_can_hit
 *   - 0x4C68B8 vec3_distance               ow_proj_dist_approx
 * The pool itself, its tick (0x4A9888) and the damage are in ow_combat.c.
 * tests/phase4/test_projectiles.c compares the flight and the landing with
 * the original's (tools/emulate_projectiles.py).
 */

#ifndef OW_STANDALONE_PROJ_CORE_H
#define OW_STANDALONE_PROJ_CORE_H

#include <stdint.h>
#include "standalone/ow_collide.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A shot's mover (+0x43) */
#define OW_PROJ_MOVER_NONE    0
#define OW_PROJ_MOVER_LINEAR  1
#define OW_PROJ_MOVER_MISSILE 2
#define OW_PROJ_MOVER_MINE    3
#define OW_PROJ_MOVER_SEEKER  4

/* The original's pools. A shot is not made when one that it needs is full. */
#define OW_PROJ_POOL          90  /* 0xF85454, all of them */
#define OW_PROJ_BULLET_LOOKS  40  /* 0xF86DA4 */
#define OW_PROJ_SOLID_LOOKS   56  /* 0xF879AC */
#define OW_PROJ_BEAM_LOOKS    15  /* 0xF893CC */
#define OW_PROJ_LINEAR_MOVERS 40  /* 0xF875EC */
#define OW_PROJ_MISSILES      24  /* 0xF87E0C */
#define OW_PROJ_MINE_MOVERS   48  /* 0xF8900C */
#define OW_PROJ_SEEKERS       20  /* 0xF8969C */
#define OW_PROJ_BOLTS          3  /* 0xF8991C */

#define OW_PROJ_COMET         40  /* thrown by the scripts (0x486F60), by no weapon */
#define OW_PROJ_BOMBLET       41  /* what 11 and 29 burst into (0x4AD57C), eight at a time */
#define OW_PROJ_BOMBLETS       8

#define OW_PROJ_GRAVITY       1152 /* 0x480, units per second squared */
#define OW_PROJ_ECM_REACH     0x2580
#define OW_PROJ_PLAYER_RADIUS 0xA0 /* a player's or marine's size to a blast */
#define OW_PROJ_MINE_ARMED    0xD98 /* 7 and 8 notice nobody until this much of their life is left */

typedef int32_t (*ow_proj_rand15_fn)(void *user);

typedef struct ow_proj_world_hit {
    int     hit;
    int32_t pos[3];
    int32_t normal[3];
    int32_t oid;  /* special_id (e.g. 0xFA0..0x1193 destructible, 0xC1E/0xC20 goal) */
    int32_t sid;  /* instance/sub-id */
    ow_col_left left; /* by the last solid that it asked, hit or not */
} ow_proj_world_hit;

/* 0x4C68B8: exact Outwars fast 3D distance approximation */
int32_t ow_proj_dist_approx(const int32_t a[3], const int32_t b[3]);

/* 0x475808: exact weapon cooldown & recharge accumulator tick (mission.c:21704-21734) */
void ow_proj_weapon_cooldown_tick(int32_t *cd_ticks,
                                  int32_t *ammo,
                                  int32_t max_ammo,
                                  int32_t regen_interval,
                                  int32_t *regen_accum,
                                  int32_t dt_ticks);

/* How projectile_create makes a weapon's shots (jump table 0x4A9FDC) */
typedef enum ow_proj_form {
    OW_PROJ_FORM_NONE = 0, /* 14 and 15 make nothing */
    OW_PROJ_FORM_STRAIGHT, /* along the launch angles */
    OW_PROJ_FORM_PELLETS,  /* four of them, each turned by two draws of its own */
    OW_PROJ_FORM_LOBBED,   /* 0x80 above the launch angles, falls, and keeps the launcher's speed */
    OW_PROJ_FORM_SHELL,    /* the same along the launch angles */
    OW_PROJ_FORM_MISSILE,  /* from half its speed up, and after its target if it has one */
    OW_PROJ_FORM_SEEKERS,  /* four that wander toward their target */
    OW_PROJ_FORM_MINE      /* falls with the launcher's speed alone, then lies still */
} ow_proj_form;

typedef enum ow_proj_look {
    OW_PROJ_LOOK_BULLET = 0,
    OW_PROJ_LOOK_SOLID,
    OW_PROJ_LOOK_BEAM
} ow_proj_look;

typedef struct ow_proj_kind {
    uint8_t form;   /* ow_proj_form */
    uint8_t look;   /* ow_proj_look: the pool of what it is drawn with */
    uint8_t bolt;   /* 1: trails a lightning bolt; 2: one that draws 45 numbers an update */
    int16_t turn;   /* missile: its turn rate, 4096ths of a circle a second */
    int16_t wobble; /* missile: how far its aim strays, the same way */
} ow_proj_kind;

/* A shot's mover: what it flies by. */
typedef struct ow_proj_motion {
    int32_t mover;     /* OW_PROJ_MOVER_* */
    int32_t place;     /* its place in the mover's pool; missiles and seekers fly in this order */
    float   vel[3];    /* units a second. Missiles and seekers do not fly by it: it is the
                          way they went last, for drawing and for the network */
    int32_t falls;     /* linear: gravity pulls */
    int32_t rests;     /* mine: it lies where it landed */
    int16_t ang[3];    /* missile and seeker: pitch (down is positive), roll, yaw */
    int16_t spin[3];   /* seeker: what ang gains, per 60th of a second */
    int32_t speed;     /* missile and seeker */
    int32_t top_speed; /* missile, and the next three */
    int32_t accel;
    int32_t turn;
    int32_t wobble;
} ow_proj_motion;

/* NULL for a weapon projectile_create does not know */
const ow_proj_kind *ow_proj_kind_of(int weapon);
int32_t ow_proj_mover_of(const ow_proj_kind *kind); /* OW_PROJ_MOVER_* */
/* The six weapons an actor launches at its target (0x453A29). The player's
 * own three (3, 12 and 13) fly straight on when a squadmate launches them. */
int ow_proj_actor_aims(int weapon);

/* What a launch passes on: the muzzle in the world, and the launcher's own
 * velocity (vel, in its own axes) times the frame rate, both turned by mat.
 * So a throw on the run goes further on a faster machine. (The launch at a
 * target, 0x475418, divides the velocity by 60 first, but no weapon that it
 * launches keeps any of it.) */
void ow_proj_leave(const int32_t pos[3], const int32_t mat[9], const int32_t muzzle[3],
                   const int32_t vel[3], int32_t scale, int32_t from[3], int32_t carry[3]);

/* One shot of a weapon, launched along ang: its mover, with the draws the
 * original makes. The caller sets place. */
void ow_proj_start(ow_proj_motion *m, int weapon, int32_t speed, const int16_t ang[3],
                   const int32_t carry[3], ow_proj_rand15_fn rng, void *user);

/* One update of its mover over dt seconds. target is what a missile or
 * seeker flies at, or NULL. */
void ow_proj_fly(ow_proj_motion *m, int32_t pos[3], const int32_t *target, float dt,
                 ow_proj_rand15_fn rng, void *user);

/* Somebody near a shot, or whoever shot it */
typedef struct ow_proj_party {
    int32_t place;  /* a number of his own, as his place in the actor table is */
    int32_t type;   /* a squad's type; below 1000 for a human */
    int32_t side;
    int32_t player; /* 1: a player; 0: a squad's member, marines too */
} ow_proj_party;

/* proj_collide_step (0x4A8D50): whether a shot with ttl left touches somebody
 * near enough, or passes through him. team_game: Team War or CTF. */
int ow_proj_notices(int weapon, int32_t ttl, const ow_proj_party *from, const ow_proj_party *who,
                    int network, int team_game);

/* proj_collide_step where a shot meets something. Each returns 1 when the
 * shot goes off there and 0 when it flies, bounces or lies on. ow_proj_land:
 * the ground at ground_z, which pos has reached. ow_proj_hit_wall: the level,
 * between prev and pos; ground_z is the ground under prev, for the mines.
 * ow_proj_bounce_off: an actor, for the decoy grenade (10), which no actor
 * sets off. */
int  ow_proj_land(ow_proj_motion *m, int weapon, int32_t pos[3], int32_t ground_z);
int  ow_proj_hit_wall(ow_proj_motion *m, int weapon, int32_t pos[3], const int32_t prev[3],
                      int32_t ground_z);
void ow_proj_bounce_off(ow_proj_motion *m, int32_t pos[3], const int32_t prev[3]);

/* 0x477AA0: whether a shot that flew from start to end touches an actor's
 * model. extra is the shot's reach (+0x3A). joint and pose: a suit's and a
 * queen's, or NULL (ow_col_model_raycast). */
int ow_proj_model_contact(const int32_t pos[3], const int32_t mat[9],
                          int32_t bound, int32_t extra, const ow_dpc_scene *model,
                          const ow_col_joint *joint, const ow_model_pose *pose,
                          const int32_t start[3], const int32_t end[3]);

int ow_proj_actor_segment_hit(const int32_t p0[3],
                              const int32_t p1[3],
                              int32_t proj_rad,
                              const int32_t actor_pos[3],
                              int32_t actor_rad);

/* 0x438070: the ground at most 320 units below pos, whatever its slope up to
 * 75 degrees, or a ramp's. 0 without any. left: what the tests leave, or
 * NULL. */
int ow_proj_ground_below(const ow_dpc_scene *scene, const ow_ramps_world *ramps,
                         ow_col_ramp_query *asked, const int32_t pos[3], int32_t *z, ow_col_left *left);

/* 0x4A8C4C: 1..8 steps from the new position p1 back toward p0 */
int ow_proj_world_ray_test(const ow_dpc_scene *scene,
                           const ow_ramps_world *ramps,
                           const int32_t p0[3],
                           const int32_t p1[3],
                           ow_proj_world_hit *out);

/* proj_detonate (0x4AB374): whether a blast reaches an actor of that size:
 * near enough along every axis, and no wall between them. A mine's blast
 * climbs by 0x20 for every actor near enough, so blast changes. */
int ow_proj_splash_can_hit(const ow_dpc_scene *scene, int32_t blast[3],
                           const int32_t actor_pos[3], int32_t radius, int32_t actor_radius,
                           int mine);

#ifdef __cplusplus
}
#endif

#endif /* OW_STANDALONE_PROJ_CORE_H */

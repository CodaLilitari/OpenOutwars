#ifndef OW_COLLIDE_H
#define OW_COLLIDE_H

/* OpenOutwars Phase 4: 64-bit Standalone Hierarchy Collision & Physics Contact.
 *
 * Direct, pointer-clean 64-bit C11 port of the verified Phase 2 collision path
 * from outwars.exe (reimplemented in src/hook/heightfield.c, src/hook/world.c,
 * src/hook/mat3.c, src/hook/angles.c, and src/hook/mission.c):
 *
 *   - ow_col_hierarchy_collide   <- hierarchy_collide      (0x4E82E4)
 *   - ow_col_part_collide_world  <- part_collide_world     (0x4EAFF0)
 *   - ow_col_hierarchy_raycast   <- hierarchy_raycast      (0x4C8FD0 / 0x4C8F38)
 *   - ow_col_world_point_query   <- world_point_query      (0x4E32A0)
 *   - ow_col_ramps_query         <- terrain_height_at      (0x4EBFB4, 0x4EBFEC)
 *   - ow_col_player_physics_step <- player_physics_collide (0x42F8E0)
 *
 * Zero OS dependencies, strict C11 (-Wall -Wextra -Wpedantic -Werror),
 * 64-bit & Emscripten WASM32 safe, ASan/UBSan/float-cast-overflow clean.
 */

#include "standalone/ow_formats.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_COL_MAX_PROBES        9u
#define OW_COL_PLAYER_PROBES     6u
#define OW_COL_NO_GROUND_Z       (-320000) /* 0xFFFB1E00 sentinel in 0x42F8E0 */
#define OW_COL_WALKABLE_NZ       (-0x800)  /* cos(60 deg) in 4.12 fixed; floor normals point -Z */
#define OW_COL_FEET_CLEARANCE    0x60      /* +96 units above ground (0x472C78 / 0x42F8E0) */

/* Single probe hit record matching the 0x20-byte mover contact layout in 0x4E82E4 */
typedef struct ow_col_hit {
    int32_t  hit;         /* +0x04: 0 = miss, 1 = solid contact, 2 = cutout (-2) */
    int32_t  normal[3];   /* +0x08..0x10: Q12 inward surface normal (floor has normal[2] < -0x800) */
    int32_t  depth;       /* +0x14: positive penetration depth in world units */
    int32_t  source_type; /* +0x18: 0 = world terrain/hierarchy, >0 = sibling object */
    uint16_t surface;     /* +0x1C: material/surface byte (node[8] or cstate+0x25) */
    uint16_t sub_id;      /* +0x20: authored instance / sub id */
    int16_t  special_id;  /* +0x22: DPC special id (-1 if none) */
} ow_col_hit;

/* What two tests leave on the stack, where the player's body may find it
 * (0x43134A) */
typedef struct ow_col_left {
    int     set, cell_set; /* whether there was a test of the kind at all */
    int32_t side;          /* of a solid (0x4E8801): how far the probe is behind the second of its planes */
    int32_t cell;          /* of a terrain (0x50EFAB): two words, how steep the cell is and its distance */
} ow_col_left;

/* Collision part probe descriptor matching part +0xB4..+0x170 in 0x4EAFF0 / 0x431A60 */
typedef struct ow_col_part {
    int32_t  rot[9];                          /* +0xB4: 3x3 Q12 row matrix (angles_to_matrix) */
    int32_t  pos[3];                          /* +0xEC: current world position */
    int32_t  probe_count;                     /* +0xF8: 1..OW_COL_MAX_PROBES */
    int16_t  probes[OW_COL_MAX_PROBES][3];    /* +0xFC: local probe offsets (stride 8 in exe) */
    int32_t  bound_radius;                    /* +0x10 of its own model's root (+0x160), 0: 1000 */
    uint32_t z_proj_mask;                     /* +0x170: per-probe vertical Z depth bitmask */
    int32_t  ray;                             /* 0x1353748: a line of probes. The first solid volume
                                                 around one of them ends the search */
    ow_col_left *left;                        /* or NULL */
} ow_col_part;

/* Joint 1 of a suit, where its motion has put it. The suit's solid volume
 * hangs from it. */
typedef struct ow_col_joint {
    int16_t pos[3], angles[3];
} ow_col_joint;

/* A pose of a Hydran's model, which has no bones: the switch with the id
 * type + 1 picks one of its motions, type + 2 + k a frame of motion k. The
 * motions of the two with wings, 1040 and 1060, are the beat (1) and the glide
 * (2), whose frames are an animation (opcode 3) below that switch.
 * A queen's (1170, 1270) says how much is left of her instead (type + 2): she
 * is whole, burning, without her shell, or gone. The frame is her shell's
 * (type + 4, burning type + 5). Only when it is all open there is the gun
 * (type + 3, type + 8), a part that turns, and her head (type + 6) sinks. */
typedef struct ow_model_pose {
    int32_t type, motion, frame;
    int16_t gun[3];
    int32_t sunk;
} ow_model_pose;

/* What a pose makes of the model's parts. The child that a switch of so many
 * shows, or -1 where the pose has nothing to say: */
int     ow_col_pose_child(const ow_model_pose *pose, uint16_t id, uint8_t count);
/* and whether a transform turns with it, and its matrix then: */
int     ow_col_pose_turn(const ow_model_pose *pose, uint16_t id, int32_t mat[9]);

/* Somebody's visual, which can be in the way of a body: his model, where it
 * stands, which is where he was a step ago, and how. */
typedef struct ow_col_visual {
    const ow_dpc_scene *model;
    int32_t             pos[3];
    int32_t             mat[9];
    int                 suit;  /* he wears one: its solid volume hangs from joint */
    ow_col_joint        joint;
    ow_model_pose       pose;  /* a queen's. All others are as solid whatever they show. */
    int32_t             squad, member; /* whose it is */
    int32_t             player; /* or the player's whose slot is one less, and 0 for nobody's */
} ow_col_visual;

/* Everybody who is to be seen, the last of the 48 visuals first: in this order
 * the original goes through them (0xF90014) */
#define OW_COL_MAX_VISUALS 64 /* those, and in a network game the players, the flags and the ball */
typedef struct ow_col_crowd {
    ow_col_visual visuals[OW_COL_MAX_VISUALS];
    int           count, members; /* so many of them are the squads' */
} ow_col_crowd;

/* Result of hierarchy_raycast (0x4C8FD0 / 0x4C8F38) */
typedef struct ow_col_ray_result {
    int32_t  hit;         /* 0 = miss, 1 = box (op8), 5 = heightfield (op15) */
    int32_t  normal[3];   /* Q12 inward normal (floor has normal[2] < -0x800) */
    int32_t  hit_pos[3];  /* world intersection point */
    int32_t  hit_dist;    /* world distance from start along ray */
    uint16_t special_id;  /* DPC special id */
    uint16_t sub_id;      /* DPC sub id */
    int32_t  rows, row;   /* how many the last grid of terrain has that it came into, 0 without one, and
                             in which of them it ends there. The original leaves them on the stack
                             (0x4CA7C7, 0x4CA7A8) */
    int      leaves;      /* it leaves something else there, */
    int32_t  left;        /* the bits of a float: how far along x the middle of the last group is from
                             its start (0x4C8637), or how far its end lies over the second half of the
                             last cell of terrain (0x4CB67A), whichever came later */
    int32_t  nodes;       /* how many nodes it has looked at, */
    int32_t  levels, level; /* how many of them have levels of detail, and the square of the distance by
                             which the last of these has chosen one (0x4C9E4D). That stays there as well */
} ow_col_ray_result;

#define OW_COL_MAX_VOL_HITS      8u

/* Result of world_point_query (0x4E32A0) for opcode-13 hazard/trigger volumes */
typedef struct ow_col_point_query_result {
    uint32_t count;
    int16_t  tags[OW_COL_MAX_VOL_HITS];
    int16_t  subs[OW_COL_MAX_VOL_HITS];
    uint32_t node_offsets[OW_COL_MAX_VOL_HITS];
    uint32_t turned;      /* nodes on the way that turn what is under them (kind 5) */
    uint32_t tells;       /* which of them have a command for another node (ow_dpc_zone_command),
                             a bit each */
} ow_col_point_query_result;

/* Result of ramps world_ground_at (0x4EBFEC / 0x4EBFB4) */
typedef struct ow_col_ramp_ground {
    int32_t  found;       /* query[0x24]: 1 iff a ramp matched */
    int32_t  ground_z;    /* query[0x18]: ground Z */
    int16_t  normal[3];   /* query[0x26..0x2A]: negated ramp normal (floor has normal[2] < -0x800) */
    uint16_t ramp_index;
    uint16_t group_index;
} ow_col_ramp_ground;

/* What a query of the ramps remembers for the next one. The player has his own
 * (body +0x398). The units, the shots and whatever falls share one (0x657278),
 * so that a shot's answer depends on who has asked before it. */
typedef struct ow_col_ramp_query {
    int32_t  at[3];       /* +0x00: the place of the last query */
    int32_t  before[3];   /* +0x0C: the one before it */
    uint16_t ramp;        /* +0x20: the last ramp that was found */
    uint8_t  found;       /* +0x24: the last query has found one */
    uint8_t  ahead;       /* +0x25: only because it reached down to him further on */
} ow_col_ramp_query;

/* Input / output state for ow_col_player_physics_step (0x42F8E0) */
typedef struct ow_col_player_params {
    int32_t prev_pos[3];
    int32_t prev_angles_ow[3]; /* Outwars angles [pitch, roll, yaw] in 4096ths */
    int32_t cur_angles_ow[3];  /* Outwars angles [pitch, roll, yaw] in 4096ths */
    int     was_grounded;
    int     glider_active;
    int     thrusting;
    int32_t forward_speed;     /* local Y speed (body+0x74), for slide_response */
    int32_t max_walk_speed;    /* body+0xBC / 0xC0 / 0xCC */
} ow_col_player_params;

typedef struct ow_col_player_result {
    int        grounded;
    int32_t    ground_z;       /* body+0x2F0 (OW_COL_NO_GROUND_Z if none) */
    int32_t    clearance;      /* body+0x2EC = pos.z - ground_z - 0x60 */
    uint32_t   hit_mask;       /* bit k set iff hits[k].hit == 1 after filtering */
    int        any_collision;  /* body+0x0C */
    int        glider_crash;   /* body+0x0E && glider_active (0x42F8E0 line 22826) */
    int        glider_bounce;  /* glider nose/head/floor pitch bounce occurred */
    int        glider_pitch_nudge; /* +1 nose down, -1 nose up, 0 none */
    int        hit_ceiling;    /* head probe hit ceiling with nz > 0x555 */
    int        in_water;       /* 0x1644 or 0x1648 */
    int        in_acid;        /* 0x1648 */
    int        in_lava;        /* 0x1647 */
    int        in_updraft;     /* 0x164C */
    int        in_killzone;    /* 0x15E1 */
    int32_t    hf_hit;
    int32_t    hf_depth;
    int32_t    hf_push[3];
    ow_col_hit hits[OW_COL_PLAYER_PROBES];
} ow_col_player_result;

/* Fixed-point math helpers (0x4C6610, 0x4C6684, 0x4C676C, 0x4C5140, 0x4C52BC, 0x4C5DB0, 0x431734) */
void    ow_col_mat3_mul_vec(const int32_t m[9], const int32_t v[3], int32_t out[3]);
void    ow_col_mat3_mul_vec_t(const int32_t m[9], const int32_t v[3], int32_t out[3]);
void    ow_col_mat3_mul_vec_i16(const int32_t m[9], const int16_t v[3], int32_t out[3]);
void    ow_col_vec3_normalize_q12(const int32_t v[3], int32_t out[3]);
int32_t ow_col_atan2_fixed(int32_t y, int32_t x);
/* sin_4c51c4 (0x4C51C4): 4.12 sine from the quarter-wave table. A negative
 * whole turn reads table[-1] in the original; here it gives 0. */
int32_t ow_col_sin_4c51c4(int32_t angle);
/* cos_4c5230 (0x4C5230): 4.12 cosine from the same table. A negative whole
 * turn reads table[0x400] in the original; here it gives table[0x3FF]. */
int32_t ow_col_cos_4c5230(int32_t angle);
void    ow_col_angles_to_matrix(const int16_t angles[3], int32_t out[9]);
void    ow_col_collide_push_vec(const ow_col_hit *hit, int32_t out_push[3]);
void    ow_col_slide_response(int32_t local_vy, int16_t cur_yaw,
                              int walk_flag, int run_flag,
                              int airborne, int glider_active,
                              int32_t walk_speed, int32_t run_speed, int32_t glider_max,
                              const int32_t nrm[3], int16_t out[3]);

/* Setup the 6 exact player collision probes from 0x431A60 (walking vs glider).
 * Every suit's model has the same bound. */
#define OW_COL_SUIT_BOUND 373
void    ow_col_setup_player_part(ow_col_part *part,
                                 const int32_t pos[3],
                                 const int16_t angles_ow[3],
                                 int glider_active);

/* Core hierarchy collision (0x4E82E4) and world wrapper (0x4EAFF0) */
int32_t ow_col_hierarchy_collide(const ow_dpc_scene *scene,
                                 const ow_col_part *part,
                                 const int32_t prev_rot[9],
                                 const int32_t prev_pos[3],
                                 int32_t extra_r_sq,
                                 ow_col_hit hits[OW_COL_MAX_PROBES]);

/* What 0x4EAFF0 does after the level: the probes that nothing has stopped yet
 * against everybody but the player in that slot, whose they are. The first one that stops
 * a probe keeps it. */
void    ow_col_collide_crowd(const ow_col_crowd *crowd, int slot, const ow_col_part *part,
                             const int32_t prev_rot[9], const int32_t prev_pos[3],
                             ow_col_hit hits[OW_COL_MAX_PROBES]);

void    ow_col_part_collide_world(const ow_dpc_scene *scene,
                                  const ow_col_part *part,
                                  const int32_t prev_rot[9],
                                  const int32_t prev_pos[3],
                                  int test_terrain,
                                  ow_col_hit hits[OW_COL_MAX_PROBES]);

/* Hierarchy raycast (0x4C8FD0 / 0x4C8F38) over opcode 8 boxes + opcode 15 heightfields */
int     ow_col_hierarchy_raycast(const ow_dpc_scene *scene,
                                 const int32_t start[3],
                                 const int32_t end[3],
                                 int stop_on_first,
                                 ow_col_ray_result *out);

/* 0x4C8F64. Expand bounding spheres and box planes by the probe's margin.
 * Heightfield cells use the same segment as an ordinary ray. */
int     ow_col_hierarchy_probe(const ow_dpc_scene *scene,
                               const int32_t start[3],
                               const int32_t end[3],
                               int stop_on_first, int32_t margin,
                               ow_col_ray_result *out);

/* The first thing of a model that a ray meets, in the visual's coordinates.
 * joint: a suit's, or NULL where the model's own place for it will do.
 * pose: a queen's, or NULL. What stops a ray in all the other models is the
 * same whatever they show. */
int     ow_col_model_raycast(const ow_dpc_scene *model, const ow_col_joint *joint, const ow_model_pose *pose,
                             const int32_t start[3], const int32_t end[3],
                             ow_col_ray_result *out);

/* World point query (0x4E32A0) over opcode 13 hazard/trigger volumes */
void    ow_col_world_point_query(const ow_dpc_scene *scene,
                                 const int32_t pos[3],
                                 ow_col_point_query_result *out);

/* The ramp under a place, at most 160 above it. One that is higher counts too
 * if somebody who goes on like this meets it lower down, or the last query
 * found one that he meets there. */
int     ow_col_ramps_query(const ow_ramps_world *rw, ow_col_ramp_query *q,
                           const int32_t pos[3], ow_col_ramp_ground *out);
/* The same for one who was at prev_pos (NULL: here) and has asked nothing before */
int     ow_col_ramps_ground_at(const ow_ramps_world *rw,
                               const int32_t pos[3],
                               const int32_t prev_pos[3],
                               ow_col_ramp_ground *out);

/* Full player physics collision step matching 0x42F8E0 + 0x428980 ground contact */
void    ow_col_player_physics_step(const ow_dpc_scene *scene,
                                   const ow_ramps_world *ramps,
                                   int32_t pos[3],
                                   float pos_frac[3],
                                   float vel[3],
                                   const ow_col_player_params *params,
                                   ow_col_player_result *out);

#ifdef __cplusplus
}
#endif

#endif /* OW_COLLIDE_H */

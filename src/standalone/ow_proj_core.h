/* OpenOutwars 64-bit Standalone Projectile & Weapon Core (Item 5 Stage 2)
 *
 * Pure 64-bit, UB-free C11 port of the verified Phase 2 projectile & weapon
 * pool logic from src/hook/mission.c:
 *   - 0x475808 ow_weapon_cooldown_tick     (mission.c:21704-21734)
 *   - 0x4C68B8 octant distance approx      (used by 0x4A9888, 0x477AA0, 0x48FF48)
 *   - 0x41E59C ow_proj_linear_step         (mission.c:19084-19102)
 *   - 0x451624 ow_ballistic_mover_tick     (mission.c:19381-19417)
 *   - 0x451770/0x451A80 ow_homing_mover    (mission.c:19211-19379)
 *   - 0x48FF48 ow_swarm_mover_tick         (mission.c:19419-19479)
 *   - 0x477AA0 ow_actor_segment_hit        (mission.c:20106-20231)
 *   - 0x4A8C4C world ray pass              (mission.c:19946-19975)
 *   - 0x4A8D28 projectile collision/bounce (mission.c:20233-20562)
 *   - 0x4AB374 detonation splash LOS check (mission.c:20758-20848)
 *   - 0x4A9888 projectile pool tick        (mission.c:20856-21055)
 *
 * Zero x86 pointers or Win32 dependencies; compiles cleanly under GCC 15,
 * Clang 21, ASan/UBSan+float-cast-overflow, Emscripten WASM32, Android NDK,
 * and MinGW-w64.
 */

#ifndef OW_STANDALONE_PROJ_CORE_H
#define OW_STANDALONE_PROJ_CORE_H

#include <stdint.h>
#include "standalone/ow_collide.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Retail mover kinds (proj[0x43], mission.c:19129 & 20895) */
#define OW_PROJ_MOVER_NONE      0
#define OW_PROJ_MOVER_LINEAR    1
#define OW_PROJ_MOVER_HOMING    2
#define OW_PROJ_MOVER_BALLISTIC 3
#define OW_PROJ_MOVER_SWARM     4

/* Exact retail constants from 0x4A9888 (mission.c:19381-20927) */
#define OW_PROJ_GRAVITY_0x480        1152      /* 0x480 units/s^2 */
#define OW_PROJ_BALLISTIC_TERM_VZ    (-4096.0f)
#define OW_PROJ_ECM_LURE_DIST_0x2580 0x2580    /* 9600 units */
#define OW_PROJ_PLAYER_HIT_RADIUS    0xA0      /* 160 units (mission.c:20788) */
#define OW_PROJ_UNIT_HIT_RADIUS      0xA0      /* 160 units */

typedef int32_t (*ow_proj_rand15_fn)(void *user);

typedef struct ow_proj_world_hit {
    int     hit;
    int32_t pos[3];
    int32_t normal[3];
    int32_t oid;  /* special_id (e.g. 0xFA0..0x1193 destructible, 0xC1E/0xC20 goal) */
    int32_t sid;  /* instance/sub-id */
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

/* 0x41E59C: linear projectile mover step (mission.c:19084-19102) */
void ow_proj_linear_step(int32_t pos[3],
                         float vel[3],
                         int use_gravity,
                         float dt_sec);

/* 0x451624: ballistic mover step with 0x480 gravity, -4096 clamp, and 0.1*dt drag */
void ow_proj_ballistic_step(int32_t pos[3],
                            float vel[3],
                            int stopped,
                            float dt_sec);

/* 0x451770 + 0x451A80: fixed-point homing angle steering & velocity step */
void ow_proj_homing_step(int32_t pos[3],
                         float vel[3],
                         int16_t angles[3],
                         int32_t *cur_spd,
                         int32_t tgt_spd,
                         int32_t accel,
                         int32_t turn_rate,
                         int have_target,
                         const int32_t target_pos[3],
                         float dt_sec);

/* 0x48FF48: swarm missile direct-chase + random wobble step */
void ow_proj_swarm_step(int32_t pos[3],
                        float vel[3],
                        int16_t angles[3],
                        int16_t ang_vel[3],
                        int32_t speed,
                        int have_target,
                        const int32_t target_pos[3],
                        float dt_sec,
                        ow_proj_rand15_fn rng_fn,
                        void *rng_user);

/* 0x477AA0: swept segment (p0 -> p1) vs actor sphere hit test (mission.c:20106-20231) */
int ow_proj_model_contact(const int32_t pos[3], const int32_t mat[9],
                          int32_t bound, int32_t extra, const ow_dpc_scene *model,
                          const int32_t start[3], const int32_t end[3]);

int ow_proj_actor_segment_hit(const int32_t p0[3],
                              const int32_t p1[3],
                              int32_t proj_rad,
                              const int32_t actor_pos[3],
                              int32_t actor_rad);

/* 0x4A8C4C: 1..8 steps from the new position p1 back toward p0 */
int ow_proj_world_ray_test(const ow_dpc_scene *scene,
                           const ow_ramps_world *ramps,
                           const int32_t p0[3],
                           const int32_t p1[3],
                           ow_proj_world_hit *out);

/* 0x4A8D28: ground bounce math (mission.c:20426-20466)
 * Returns 1 if projectile should detonate now (vz < 1.0f), 0 if it continues/stops. */
int ow_proj_ground_bounce(int32_t pos[3],
                          float vel[3],
                          int32_t ground_z,
                          int is_outball,
                          int is_ecm,
                          int *out_stopped);

/* 0x4AB374: Chebyshev splash radius + world LOS occlusion check (mission.c:20793-20815)
 * Returns 1 if actor is within Chebyshev (rad + actor_rad) and unobstructed by world geometry. */
int ow_proj_splash_can_hit(const ow_dpc_scene *scene,
                           const int32_t exp_pos[3],
                           const int32_t actor_pos[3],
                           int32_t splash_rad,
                           int32_t actor_rad,
                           int is_mine_explosion);

#ifdef __cplusplus
}
#endif

#endif /* OW_STANDALONE_PROJ_CORE_H */

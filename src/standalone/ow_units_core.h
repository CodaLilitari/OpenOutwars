/* OpenOutwars Stage 3: Pure-C11 Units & AI Core (0x411E78 / 0x452244 / 0x412760).
 *
 * Direct 64-bit UB-free C11 port of the verified Phase 2 hook unit/squad
 * simulation routines in `src/hook/mission.c`:
 *   - 0x452244: ow_unit_stats_init_by_type (mission.c:23490-23543) + uc_weapons (3296-3413)
 *   - 0x4334B0: ow_formation_offset_local (mission.c:18270-18330)
 *   - 0x4124DC: ow_squad_abstract_move (mission.c:18508-18532)
 *   - 0x4119C4: ow_squad_abstract_combat (mission.c:18466-18506)
 *   - 0x412760: ow_units_lod_materialize (mission.c:18681-18763)
 *   - 0x413FE0: ow_squad_acquire_target (mission.c:18765-18831)
 *   - 0x411808: ow_squad_waypoint_tick (mission.c:18381-18420)
 *   - 0x411E78: ow_units_update_tick helpers (mission.c:18833-18964)
 *
 * Pure C11, deterministic, zero OS/SDL/GL deps, 32-bit WASM safe.
 */
#ifndef OW_UNITS_CORE_H
#define OW_UNITS_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_UNITS_CORE_MAX_LOD       9u
#define OW_UNITS_CORE_LOD_HYST      0x5A     /* 90 ticks (1.5s, 0x41230C/0x412760) */
#define OW_UNITS_CORE_LOD_PENALTY   0x2000000
#define OW_UNITS_CORE_SCAN_MIN      0x69     /* 105 ticks (0x411E78) */
#define OW_UNITS_CORE_SCAN_MASK     0x1Fu    /* +0..31 ticks */
#define OW_UNITS_CORE_STICKY_BONUS  0x14     /* +20 (0x413FE0) */
#define OW_UNITS_CORE_ORDER3_BONUS  0xC8     /* +200 (0x413FE0) */
#define OW_UNITS_CORE_ABSTRACT_DIST 0x3E80   /* 16000 Manhattan (0x4119C4) */
#define OW_UNITS_CORE_ABSTRACT_CD   0xB4     /* 180 ticks base (0x4119C4) */

typedef int32_t (*ow_units_rand15_fn)(void *userdata);

/* 0x452244 + uc_weapons: exact unit class record */
typedef struct ow_units_class_info {
    uint16_t    type_id;
    uint8_t     class_code;
    const char *name;
    int32_t     max_hp;
    int32_t     armor;
    int32_t     move_speed;       /* retail flat-ground speed (world u/s) */
    int32_t     radar_sig;
    int32_t     sight_range;
    int32_t     primary_weapon;
    int32_t     secondary_weapon;
    uint32_t    flags;            /* matches OW_UCLASS_* bitmask */
} ow_units_class_info;

/* Per-squad input descriptor for 0x412760 LOD-9 selection */
typedef struct ow_units_lod_entry {
    int32_t pos[3];
    int     active;
    int     alive;
    int     is_player_squad;      /* s[0xA5] != 0 (wingman squad included in top-9) */
    int     eligible;             /* the original has a squad for it (not a lone player's unit) */
    int     materialized;         /* in/out: s[0x3F] */
    int32_t lod_cd_ticks;         /* in/out: s[0x42] */
} ow_units_lod_entry;

/* 0x452244: lookup exact retail stats by .MIS type_id (36 verified classes) */
ow_units_class_info ow_units_core_stats_get(uint16_t type_id);

/* Mission ammunition selector for the missile-equipped Hydrans. */
uint8_t ow_units_core_missile_weapon(int32_t ammo);

/* 0x4124DC flyer classification */
int ow_units_core_is_fast_flyer(uint16_t type_id);

/* 0x4334B0: local formation offset (pre-rotation, exact tab6_527b80 / tab7_527bc8) */
void ow_units_core_formation_local(uint8_t formation,
                                   uint32_t rank,
                                   int32_t spacing,
                                   int32_t out_local[3]);

/* 0x413FE0: octahedral distance / 32 (clamped >= 1) */
int32_t ow_units_core_oct_dist32(const int32_t a[3], const int32_t b[3]);

/* 0x412760: LOD-9 distance metric |dx| + |dy| + (|dz| >> 2) */
int32_t ow_units_core_lod_dist(const int32_t a[3], const int32_t b[3]);

/* 0x4119C4: 3D Manhattan distance */
int32_t ow_units_core_manhattan3(const int32_t a[3], const int32_t b[3]);

/* What 0x412760 calls for a squad's transitions: dematerialize (the
 * members give their visuals back) and materialize (squad_materialize,
 * 0x41230C), which returns 0 when a member found no visual: the squad then
 * stays unmaterialized and keeps its cooldown. The index is the entry's. */
typedef struct ow_units_lod_ops {
    int  (*materialize)(void *user, uint32_t entry);
    void (*dematerialize)(void *user, uint32_t entry);
    void *user;
} ow_units_lod_ops;

/* 0x412760: the nine squads nearest the focus points (stride-3 XYZ) are
 * materialized, with the 0x5A cooldown's hysteresis. The squads are the
 * eligible entries in order. A squad that is not the player's and is
 * inactive or dead stays a candidate at a score of at least 0x2000000;
 * an unselected materialized squad is dematerialized, then a selected
 * active unmaterialized one materialized, each pass in squad order. */
void ow_units_core_lod9_select_ops(ow_units_lod_entry *entries,
                                   uint32_t count,
                                   const int32_t *focus_pts,
                                   uint32_t focus_count,
                                   int32_t dt_ticks,
                                   const ow_units_lod_ops *ops);

/* ow_units_core_lod9_select_ops without transition calls */
void ow_units_core_lod9_select(ow_units_lod_entry *entries,
                               uint32_t count,
                               const int32_t *focus_pts,
                               uint32_t focus_count,
                               int32_t dt_ticks);

/* 0x413FE0: exact target score (sig - dist32 + sticky + order3) */
int32_t ow_units_core_target_score(int32_t target_sig,
                                   const int32_t shooter_pos[3],
                                   const int32_t target_pos[3],
                                   int is_sticky,
                                   int is_order3_target);

/* 0x411E78: next target scan interval (rand & 0x1F) + 0x69 */
int32_t ow_units_core_next_scan_cd(ow_units_rand15_fn rand15_fn, void *ud);

/* 0x4124DC: exact unmaterialized abstract movement step */
void ow_units_core_abstract_move(int32_t pos[3],
                                 const int32_t dst[3],
                                 uint16_t type_id,
                                 int32_t dt_ticks);

/* 0x4119C4 calls the target's damage slot between the hit rolls and
 * the next shot or cooldown. The slot may advance the same generator. */
typedef int32_t (*ow_units_hit_fn)(void *target, int32_t raw, int32_t minimum);
int ow_units_core_abstract_exchange(int32_t alive_members,
                                    const int32_t shooter_pos[3],
                                    const int32_t target_pos[3],
                                    ow_units_rand15_fn rand15_fn, void *ud,
                                    ow_units_hit_fn hit, void *target,
                                    int32_t *out_total_dmg,
                                    int32_t *out_hits,
                                    int32_t *out_next_cd);

/* Roll only, without a target callback. Reports total raw damage. */
int ow_units_core_abstract_combat(int32_t alive_members,
                                  const int32_t shooter_pos[3],
                                  const int32_t target_pos[3],
                                  ow_units_rand15_fn rand15_fn,
                                  void *ud,
                                  int32_t *out_total_dmg,
                                  int32_t *out_hits,
                                  int32_t *out_next_cd);

/* 0x411808 / 0x4C68B8: octahedral 3D nav acceptance test */
int ow_units_core_waypoint_arrived(const int32_t pos[3],
                                   const int32_t nav_pos[3],
                                   int32_t acceptance_radius);

/* Deterministic AI aim vector with realistic angular dispersion */
void ow_units_core_aim_velocity(const int32_t from_pos[3],
                                const int32_t to_pos[3],
                                float proj_speed,
                                float max_spread_rad,
                                ow_units_rand15_fn rand15_fn,
                                void *ud,
                                float out_vel[3]);

#ifdef __cplusplus
}
#endif

#endif /* OW_UNITS_CORE_H */

#ifndef OW_QMIXER_MATH_H
#define OW_QMIXER_MATH_H

#include <stdint.h>

#include "phase3/ow_phase3_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Exact QMixer / outwars.exe audio constants from #20 & DGROUP disassembly. */
#define OW_QMIX_MAX_3D_CHANNELS 20u
#define OW_QMIX_MAX_2D_SLOTS    50u

#define OW_QMIX_POS_SCALE       (1.0 / 2400.0)   /* 0x524828, 0x524830 */
#define OW_QMIX_BASIS_SCALE     (1.0f / 4096.0f) /* 0x524824 */
#define OW_QMIX_MIN_DIST_SCALE  (1.0 / 300.0)    /* 0x524838 */
#define OW_QMIX_POLAR_SCALE     (300.0)          /* 0x524840, 0x524850 */
#define OW_QMIX_DIST_MAP_MAX    (4294967295.0f)  /* 0xFFFFFFFF -> float */

#define OW_QMIX_FLAG_NON_POSITIONAL 0x01u
#define OW_QMIX_FLAG_CULL_AT_MAX    0x20u

typedef struct ow_qmix_listener_state {
    int32_t synced;        /* Cleared on refresh, set by sync_listener (0x4D07E0) */
    int32_t master_vol;    /* [0x13FAFDC] */
    float   pos[3];        /* (-offset.x, -offset.y, -offset.z) / 2400.0 */
    /* The rows of the view's basis go to the right, down and ahead, so the first
     * vector of QSWaveMixSetListenerOrientation is its third row and the second
     * one is its second, turned round. */
    float   front[3];      /* basis row 2 / 4096.0, fallback (0, 0, 1) */
    float   up[3];         /* -basis row 1 / 4096.0, fallback (0, -1, 0) */
    float   front_unit[3]; /* Normalized, and turned until it stands on up: the library takes that one as it is */
    float   up_unit[3];    /* Normalized */
    float   right_unit[3]; /* Normalized cross(front_unit, up_unit): the library's space is right-handed */
    int32_t used_fallback; /* 1 if the row that goes down was (0,0,0) */
} ow_qmix_listener_state;

/* The ways that a sound takes to the ears: straight to the left one and to the right
 * one, and to each through its filter (ow_side_filter.h) */
enum { OW_QMIX_LEFT, OW_QMIX_RIGHT, OW_QMIX_FAR_LEFT, OW_QMIX_FAR_RIGHT, OW_QMIX_WAYS };

typedef struct ow_qmix_polar {
    float   distance; /* Euclidean distance in QMixer world meters */
    int32_t degrees;  /* around him: 0 ahead, 90 to the right, -90 to the left, 180 or -180 behind */
    float   ways[OW_QMIX_WAYS]; /* how much of the sound takes each */
} ow_qmix_polar;

typedef struct ow_qmix_volume_result {
    int32_t  culled;               /* 1 if dist >= max_dist && (flags & 0x20) */
    int32_t  volume_i32;           /* Exact QSWaveMixSetVolume integer (0..32767) */
    int32_t  use_distance_mapping; /* 1 when max_dist == -1 */
    float    dm_min_dist;          /* min_dist / 300.0f when max_dist == -1 */
    float    dm_max_dist;          /* 4294967295.0f when max_dist == -1 */
    float    dm_scale;             /* pkt->scale_f32 when max_dist == -1 */
    float    dm_atten;             /* Continuous attenuation [0..1] for distance mapping */
    float    linear_gain;          /* what is heard of it straight ahead, 0 to 1 */
    uint32_t scaled_dist_trunc;    /* trunc(polar_dist * 300.0) when max_dist != -1 */
} ow_qmix_volume_result;

/* Mirrors 0xFA373C: 20 x 16-byte physical 3D channel records {id, key, logical, sub}. */
typedef struct ow_qmix_phys_record {
    int32_t id;
    int32_t key;
    int32_t logical;
    int32_t sub;
} ow_qmix_phys_record;

typedef struct ow_qmix_voice_slot {
    int32_t occupied;
    int32_t slot_id;
    int32_t playing;
} ow_qmix_voice_slot;

typedef struct ow_qmix_pool {
    ow_qmix_phys_record    records[OW_QMIX_MAX_3D_CHANNELS];
    uint8_t                active[OW_QMIX_MAX_3D_CHANNELS];
    int32_t                available;
    ow_qmix_listener_state listener;
    ow_qmix_voice_slot     voices[OW_QMIX_MAX_2D_SLOTS];
} ow_qmix_pool;

/* Exact fixed-point transpose multiply matching outwars.exe 0x4C6684 (mat3_mul_vec_t). */
void ow_qmix_mat3_mul_vec_t(const int32_t m[9], const int32_t v[3], int32_t out[3]);

/* Exact listener sync matching outwars.exe 0x4D07E0. */
void ow_qmix_sync_listener(ow_qmix_listener_state *dst, const ow_p3_listener *src);

/* Exact source position resolution matching outwars.exe 0x4D0ACC. */
void ow_qmix_source_position(const ow_qmix_listener_state *listener,
                             const ow_p3_sound_packet *pkt,
                             float out_pos[3]);

/* How much of a sound takes which way when it comes from there: the table at 0x1801B688
 * in QMIXER.DLL, which has a place for every six degrees, and 0x180089B0, which finds it. */
void ow_qmix_ways(int32_t degrees, float ways[OW_QMIX_WAYS]);

/* How much is left of what is so far away with a distance mapping (QSWaveMixSetDistanceMapping) */
float ow_qmix_fades(float distance, float near_by, float fades);

/* How far away it is, from which side it comes, and what that makes of it. */
void ow_qmix_compute_polar(const ow_qmix_listener_state *listener,
                           const float src_pos[3],
                           ow_qmix_polar *out_polar);

/* Exact base volume + dual-mode attenuation + vol_pct/99 matching 0x4D1260.
 * Returns 1 if audible/accepted, 0 if culled (dist >= max_dist && (flags & 0x20)). */
int ow_qmix_compute_volume(int32_t master_vol,
                           int16_t base_vol,
                           int16_t entry_scale,
                           const ow_p3_sound_packet *pkt,
                           float polar_distance,
                           ow_qmix_volume_result *out_res);

/* 20-channel physical 3D allocator & 50-slot 2D voice state tracker. */
void ow_qmix_pool_init(ow_qmix_pool *pool);

/* Allocate one physical 3D channel (0..19) if available >= required_count, else -1. */
int32_t ow_qmix_pool_alloc(ow_qmix_pool *pool, int32_t id, int32_t key,
                           int32_t logical, int32_t sub);

/* Stop all physical channels matching (id, key) (or all matching id when key == -1).
 * Returns number of stopped channels and increments pool->available accordingly. */
int32_t ow_qmix_pool_stop(ow_qmix_pool *pool, int32_t id, int32_t key,
                          int32_t out_stopped_ch[OW_QMIX_MAX_3D_CHANNELS]);

/* Flush all 20 physical 3D channels (matching 0x4D1AA8, resetting available to 20). */
void ow_qmix_pool_flush_all(ow_qmix_pool *pool);

/* Per-frame refresh matching ow_sound_refresh (0x4D1DD4):
 * frees channels where done_mask[ch] != 0, rebuilds active[20] & available,
 * and clears listener.synced = 0 so next start/update syncs listener. */
void ow_qmix_pool_refresh(ow_qmix_pool *pool,
                          const uint8_t done_mask[OW_QMIX_MAX_3D_CHANNELS]);

/* 2D voice slot helpers (50 slots). */
int32_t ow_qmix_voice_alloc(ow_qmix_pool *pool, int32_t slot_id);
int32_t ow_qmix_voice_find(const ow_qmix_pool *pool, int32_t slot_id);
void    ow_qmix_voice_free(ow_qmix_pool *pool, int32_t slot_index);

#ifdef __cplusplus
}
#endif

#endif /* OW_QMIXER_MATH_H */

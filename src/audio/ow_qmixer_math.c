#include "audio/ow_qmixer_math.h"

#include <math.h>
#include <string.h>

#ifndef OW_PI_F
#define OW_PI_F 3.14159265358979323846f
#endif

/* Portable arithmetic right shift by 12 matching x86 `sar reg, 0xc`. */
static int32_t sar12_i32(int32_t x)
{
    if (x >= 0) {
        return (int32_t)((uint32_t)x >> 12);
    }
    return (int32_t)(~((~(uint32_t)x) >> 12));
}

void ow_qmix_mat3_mul_vec_t(const int32_t m[9], const int32_t v[3], int32_t out[3])
{
    int64_t r0, r1, r2;
    if (!m || !v || !out) {
        return;
    }
    /* Exact 0x4C6684 column-dot layout:
     *   out[0] = (m[0]*v[0] + m[3]*v[1] + m[6]*v[2]) >> 12
     *   out[1] = (m[1]*v[0] + m[4]*v[1] + m[7]*v[2]) >> 12
     *   out[2] = (m[2]*v[0] + m[5]*v[1] + m[8]*v[2]) >> 12 */
    r0 = (int64_t)m[0] * (int64_t)v[0] +
         (int64_t)m[3] * (int64_t)v[1] +
         (int64_t)m[6] * (int64_t)v[2];
    r1 = (int64_t)m[1] * (int64_t)v[0] +
         (int64_t)m[4] * (int64_t)v[1] +
         (int64_t)m[7] * (int64_t)v[2];
    r2 = (int64_t)m[2] * (int64_t)v[0] +
         (int64_t)m[5] * (int64_t)v[1] +
         (int64_t)m[8] * (int64_t)v[2];

    out[0] = sar12_i32((int32_t)r0);
    out[1] = sar12_i32((int32_t)r1);
    out[2] = sar12_i32((int32_t)r2);
}

static int normalize_vec3(const float in[3], float out[3])
{
    float len = sqrtf(in[0] * in[0] + in[1] * in[1] + in[2] * in[2]);
    if (len < 1e-6f) {
        return 0;
    }
    out[0] = in[0] / len;
    out[1] = in[1] / len;
    out[2] = in[2] / len;
    return 1;
}

static void cross_vec3(const float a[3], const float b[3], float out[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

void ow_qmix_sync_listener(ow_qmix_listener_state *dst, const ow_p3_listener *src)
{
    static const int32_t k_down_in[3]  = { 0, 4096, 0 }; /* 0x52D164 */
    static const int32_t k_ahead_in[3] = { 0, 0, 4096 }; /* 0x52D170 */
    int32_t down[3] = { 0, 0, 0 };
    int32_t ahead[3] = { 0, 0, 0 };
    float right_raw[3];
    int k;

    if (!dst) {
        return;
    }
    memset(dst, 0, sizeof(*dst));
    dst->synced = 1;
    if (src) {
        dst->master_vol = src->master_vol;
        for (k = 0; k < 3; k++) {
            dst->pos[k] = (float)(-((double)src->offset[k] * OW_QMIX_POS_SCALE));
        }
        ow_qmix_mat3_mul_vec_t(src->basis, k_down_in, down);
        ow_qmix_mat3_mul_vec_t(src->basis, k_ahead_in, ahead);
    }

    if (down[0] == 0 && down[1] == 0 && down[2] == 0) {
        /* 0x4D085B to 0x4D087B */
        dst->front[2] = 1.0f;
        dst->up[1] = -1.0f;
        dst->used_fallback = 1;
    } else {
        for (k = 0; k < 3; k++) {
            dst->front[k] = (float)ahead[k] * OW_QMIX_BASIS_SCALE;
            dst->up[k]    = (float)(-down[k]) * OW_QMIX_BASIS_SCALE;
        }
    }

    if (!normalize_vec3(dst->front, dst->front_unit)) {
        dst->front_unit[2] = 1.0f;
    }
    if (!normalize_vec3(dst->up, dst->up_unit)) {
        dst->up_unit[1] = -1.0f;
    }
    cross_vec3(dst->front_unit, dst->up_unit, right_raw);
    if (!normalize_vec3(right_raw, dst->right_unit)) {
        dst->right_unit[0] = 1.0f; /* front and up are parallel */
    }
    cross_vec3(dst->up_unit, dst->right_unit, dst->front_unit);
}

void ow_qmix_source_position(const ow_qmix_listener_state *listener,
                             const ow_p3_sound_packet *pkt,
                             float out_pos[3])
{
    if (!out_pos) {
        return;
    }
    if (!pkt || !pkt->has_pos || (pkt->flags & OW_QMIX_FLAG_NON_POSITIONAL)) {
        if (listener) {
            out_pos[0] = listener->pos[0];
            out_pos[1] = listener->pos[1];
            out_pos[2] = listener->pos[2];
        } else {
            out_pos[0] = 0.0f;
            out_pos[1] = 0.0f;
            out_pos[2] = 0.0f;
        }
        return;
    }
    /* Exact 0x4D0B48: (pos[0], pos[1], pos[2]) / 2400.0, no axis swap */
    out_pos[0] = (float)((double)pkt->pos[0] * OW_QMIX_POS_SCALE);
    out_pos[1] = (float)((double)pkt->pos[1] * OW_QMIX_POS_SCALE);
    out_pos[2] = (float)((double)pkt->pos[2] * OW_QMIX_POS_SCALE);
}

void ow_qmix_ways(int32_t degrees, float ways[OW_QMIX_WAYS])
{
    /* From ahead to the side, for the ear that is turned away and for the other one */
    static const float AWAY[16] = {0.7f, 0.65f, 0.6f, 0.55f, 0.5f, 0.4f, 0.3f, 0.2f, 0.1f};
    static const float TO[16]   = {0.7f, 0.8f, 0.85f, 0.85f, 0.9f, 0.9f, 0.95f, 0.95f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    /* and what goes through the filter, to the right ear and to the left one */
    static const float FAR[2][16] = {
        {0.0f, 0.0f, 0.000275f, 0.00058f, 0.001282f, 0.002625f, 0.005219f, 0.010895f,
         0.031007f, 0.141667f, 0.261422f, 0.464919f, 0.623463f, 0.746635f, 0.898068f, 1.0f},
        {0.0f, 0.0f, 0.000275f, 0.000641f, 0.001343f, 0.002747f, 0.005585f, 0.010895f,
         0.031007f, 0.144932f, 0.280129f, 0.464919f, 0.623463f, 0.746635f, 0.86877f, 1.0f}};
    /* It is rounded towards zero. So what is ahead begins nine degrees to the left and
     * ends three degrees to the right, and all that comes from the left is taken for
     * something six degrees nearer to it. */
    const int32_t place = (degrees + 3) / 6;
    const int right     = place > 0;
    const int32_t from  = right ? place : -place;
    if (from <= 15) {
        ways[right ? OW_QMIX_RIGHT : OW_QMIX_LEFT]         = TO[from];
        ways[right ? OW_QMIX_LEFT : OW_QMIX_RIGHT]         = AWAY[from];
        ways[right ? OW_QMIX_FAR_LEFT : OW_QMIX_FAR_RIGHT] = FAR[right][from];
        ways[right ? OW_QMIX_FAR_RIGHT : OW_QMIX_FAR_LEFT] = 0.0f;
    } else { /* behind him it goes round to the other side, three degrees for each six */
        const float round = (float)(from - 15) * (3.0f * OW_PI_F / 180.0f);
        ways[right ? OW_QMIX_RIGHT : OW_QMIX_LEFT] = ways[right ? OW_QMIX_FAR_LEFT : OW_QMIX_FAR_RIGHT] = cosf(round);
        ways[right ? OW_QMIX_LEFT : OW_QMIX_RIGHT] = ways[right ? OW_QMIX_FAR_RIGHT : OW_QMIX_FAR_LEFT] = sinf(round);
    }
}

float ow_qmix_fades(float distance, float near_by, float fades)
{
    const float less = near_by + fades * (distance - near_by);
    const float left = less > 0.0f ? near_by / less : 0.0f;
    return distance <= near_by || left > 1.0f ? 1.0f : left;
}

void ow_qmix_compute_polar(const ow_qmix_listener_state *listener,
                           const float src_pos[3],
                           ow_qmix_polar *out_polar)
{
    float to[3] = {0.0f, 0.0f, 0.0f}, right = 0.0f, ahead = 0.0f;
    int k;

    if (!out_polar) {
        return;
    }
    for (k = 0; listener && src_pos && k < 3; k++) {
        to[k] = src_pos[k] - listener->pos[k];
        right += to[k] * listener->right_unit[k];
        ahead += to[k] * listener->front_unit[k];
    }
    out_polar->distance = sqrtf(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
    out_polar->degrees  = (int32_t)lrintf(atan2f(right, ahead) * (180.0f / OW_PI_F));
    if (out_polar->distance == 0.0f) {
        /* What is just where he is has no side, but the library's zeros have signs. So it is behind him
         * while he looks into that quarter of the world and not down. */
        const float *const looks = listener ? listener->front_unit : to;
        out_polar->degrees = looks[0] < 0.0f && looks[1] < 0.0f && looks[2] >= 0.0f ? 180 : 0;
    }
    ow_qmix_ways(out_polar->degrees, out_polar->ways);
}

int ow_qmix_compute_volume(int32_t master_vol,
                           int16_t base_vol,
                           int16_t entry_scale,
                           const ow_p3_sound_packet *pkt,
                           float polar_distance,
                           ow_qmix_volume_result *out_res)
{
    int32_t master_half;
    int32_t v;
    float dm_atten = 1.0f;

    if (!out_res) {
        return 0;
    }
    memset(out_res, 0, sizeof(*out_res));
    out_res->dm_atten = 1.0f;

    if (!pkt) {
        return 0;
    }

    /* Exact 0x4D1285..0x4D12D9 base volume formula:
     *   v = (((master_vol / 2) * base_vol) / 32767) * entry_scale / 32767
     * with signed 16-bit narrowing at each stage matching `movsx ebx, ax`. */
    master_half = master_vol / 2;
    v = (int32_t)(int16_t)(((int64_t)master_half * (int64_t)base_vol) / 32767);
    v = (int32_t)(int16_t)(((int64_t)v * (int64_t)entry_scale) / 32767);

    if (pkt->max_dist == -1) {
        /* Mode A: QMixer distance mapping (0x4D0D09..0x4D0D84), skip manual rolloff */
        float dm_min = (float)((double)(uint32_t)pkt->min_dist * OW_QMIX_MIN_DIST_SCALE);
        float dm_scale = pkt->scale_f32;

        out_res->use_distance_mapping = 1;
        out_res->dm_min_dist          = dm_min;
        out_res->dm_max_dist          = OW_QMIX_DIST_MAP_MAX;
        out_res->dm_scale             = dm_scale;

        dm_atten          = ow_qmix_fades(polar_distance, dm_min, dm_scale);
        out_res->dm_atten = dm_atten;
    } else {
        /* Mode B: Manual linear ramp (0x4D0ECC..0x4D1377) */
        double scaled_d = (double)polar_distance * OW_QMIX_POLAR_SCALE;
        float  scaled_f = (float)scaled_d;
        uint32_t dist_u = (scaled_f <= 0.0f) ? 0u : (uint32_t)(int64_t)truncf(scaled_f);
        uint32_t min_u  = (uint32_t)pkt->min_dist;
        uint32_t max_u  = (uint32_t)pkt->max_dist;

        out_res->use_distance_mapping = 0;
        out_res->scaled_dist_trunc    = dist_u;

        if (dist_u >= max_u) {
            if (pkt->flags & OW_QMIX_FLAG_CULL_AT_MAX) {
                out_res->culled      = 1;
                out_res->volume_i32  = 0;
                out_res->linear_gain = 0.0f;
                return 0;
            }
            v = 0;
        } else if (dist_u > min_u) {
            uint32_t eff_max = max_u;
            if (min_u == eff_max) {
                eff_max++; /* Exact 0x4D132D div-by-zero guard */
            }
            /* Unsigned linear ramp matching 0x4D135A..0x4D1375 */
            v = (int32_t)(((uint64_t)(eff_max - dist_u) * (uint32_t)v) /
                          (uint64_t)(eff_max - min_u));
        }
    }

    /* Exact 0x4D1377..0x4D1392 packet volume percentage scaling */
    if (pkt->vol_pct != -1) {
        v = (int32_t)(int16_t)(((int64_t)pkt->vol_pct * (int64_t)v) / 99);
    }

    out_res->culled     = 0;
    out_res->volume_i32 = v;
    {
        float g = ((float)v / 32767.0f) * dm_atten;
        if (g < 0.0f) g = 0.0f;
        if (g > 1.0f) g = 1.0f;
        out_res->linear_gain = g;
    }
    return 1;
}

void ow_qmix_pool_init(ow_qmix_pool *pool)
{
    uint32_t i;
    if (!pool) {
        return;
    }
    memset(pool, 0, sizeof(*pool));
    for (i = 0; i < OW_QMIX_MAX_3D_CHANNELS; ++i) {
        pool->records[i].id      = -1;
        pool->records[i].key     = -1;
        pool->records[i].logical = -1;
        pool->records[i].sub     = -1;
        pool->active[i]          = 0u;
    }
    pool->available = (int32_t)OW_QMIX_MAX_3D_CHANNELS;
    ow_qmix_sync_listener(&pool->listener, NULL);
    pool->listener.synced = 0;
}

int32_t ow_qmix_pool_alloc(ow_qmix_pool *pool, int32_t id, int32_t key,
                           int32_t logical, int32_t sub)
{
    uint32_t i;
    if (!pool || pool->available <= 0) {
        return -1;
    }
    for (i = 0; i < OW_QMIX_MAX_3D_CHANNELS; ++i) {
        if (pool->records[i].id == -1) {
            pool->records[i].id      = id;
            pool->records[i].key     = key;
            pool->records[i].logical = logical;
            pool->records[i].sub     = sub;
            pool->available--;
            if (logical >= 0 && (uint32_t)logical < OW_QMIX_MAX_3D_CHANNELS) {
                pool->active[logical] = 1u;
            }
            return (int32_t)i;
        }
    }
    return -1;
}

int32_t ow_qmix_pool_stop(ow_qmix_pool *pool, int32_t id, int32_t key,
                          int32_t out_stopped_ch[OW_QMIX_MAX_3D_CHANNELS])
{
    uint32_t i;
    int32_t count = 0;

    if (!pool) {
        return 0;
    }
    for (i = 0; i < OW_QMIX_MAX_3D_CHANNELS; ++i) {
        if (pool->records[i].id != id) {
            continue;
        }
        if (key != -1 && pool->records[i].key != key) {
            continue;
        }
        pool->records[i].id      = -1;
        pool->records[i].key     = -1;
        pool->records[i].logical = -1;
        pool->records[i].sub     = -1;
        pool->available++;
        if (out_stopped_ch) {
            out_stopped_ch[count] = (int32_t)i;
        }
        count++;
    }
    /* Recompute active[] flags from remaining records */
    memset(pool->active, 0, sizeof(pool->active));
    for (i = 0; i < OW_QMIX_MAX_3D_CHANNELS; ++i) {
        int32_t logical = pool->records[i].logical;
        if (logical >= 0 && (uint32_t)logical < OW_QMIX_MAX_3D_CHANNELS) {
            pool->active[logical] = 1u;
        }
    }
    return count;
}

void ow_qmix_pool_flush_all(ow_qmix_pool *pool)
{
    uint32_t i;
    if (!pool) {
        return;
    }
    for (i = 0; i < OW_QMIX_MAX_3D_CHANNELS; ++i) {
        pool->records[i].id      = -1;
        pool->records[i].key     = -1;
        pool->records[i].logical = -1;
        pool->records[i].sub     = -1;
        pool->active[i]          = 0u;
    }
    pool->available = (int32_t)OW_QMIX_MAX_3D_CHANNELS;
}

void ow_qmix_pool_refresh(ow_qmix_pool *pool,
                          const uint8_t done_mask[OW_QMIX_MAX_3D_CHANNELS])
{
    uint32_t i;
    if (!pool) {
        return;
    }
    memset(pool->active, 0, sizeof(pool->active));
    pool->available = 0;
    for (i = 0; i < OW_QMIX_MAX_3D_CHANNELS; ++i) {
        if (done_mask && done_mask[i]) {
            pool->records[i].id      = -1;
            pool->records[i].key     = -1;
            pool->records[i].logical = -1;
            pool->records[i].sub     = -1;
        }
        if (pool->records[i].id == -1) {
            pool->available++;
        } else {
            int32_t logical = pool->records[i].logical;
            if (logical >= 0 && (uint32_t)logical < OW_QMIX_MAX_3D_CHANNELS) {
                pool->active[logical] = 1u;
            }
        }
    }
    /* Exact 0x4D1DD4: clears synced flag so first start/update next frame re-syncs */
    pool->listener.synced = 0;
}

int32_t ow_qmix_voice_alloc(ow_qmix_pool *pool, int32_t slot_id)
{
    uint32_t i;
    if (!pool) {
        return -1;
    }
    for (i = 0; i < OW_QMIX_MAX_2D_SLOTS; ++i) {
        if (pool->voices[i].occupied && pool->voices[i].slot_id == slot_id) {
            return (int32_t)i;
        }
    }
    for (i = 0; i < OW_QMIX_MAX_2D_SLOTS; ++i) {
        if (!pool->voices[i].occupied) {
            pool->voices[i].occupied = 1;
            pool->voices[i].slot_id  = slot_id;
            pool->voices[i].playing  = 0;
            return (int32_t)i;
        }
    }
    return -1;
}

int32_t ow_qmix_voice_find(const ow_qmix_pool *pool, int32_t slot_id)
{
    uint32_t i;
    if (!pool) {
        return -1;
    }
    for (i = 0; i < OW_QMIX_MAX_2D_SLOTS; ++i) {
        if (pool->voices[i].occupied && pool->voices[i].slot_id == slot_id) {
            return (int32_t)i;
        }
    }
    return -1;
}

void ow_qmix_voice_free(ow_qmix_pool *pool, int32_t slot_index)
{
    if (!pool || slot_index < 0 || (uint32_t)slot_index >= OW_QMIX_MAX_2D_SLOTS) {
        return;
    }
    pool->voices[slot_index].occupied = 0;
    pool->voices[slot_index].slot_id  = 0;
    pool->voices[slot_index].playing  = 0;
}

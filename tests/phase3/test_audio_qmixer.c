#include "ow_test.h"

#include "audio/ow_qmixer_math.h"

#include <math.h>
#include <string.h>

static int near_f(float got, float want, float eps)
{
    return fabsf(got - want) <= eps;
}

static void test_listener_sync_and_fallback(void)
{
    ow_p3_listener src;
    ow_qmix_listener_state dst;

    /* 1. Identity basis (4096 diagonal) + non-zero offset */
    memset(&src, 0, sizeof(src));
    src.offset[0] =  2400;
    src.offset[1] = -4800;
    src.offset[2] =  1200;
    src.basis[0]  =  4096;
    src.basis[4]  =  4096;
    src.basis[8]  =  4096;
    src.master_vol = 65534;

    ow_qmix_sync_listener(&dst, &src);
    OW_ASSERT_EQ_INT(dst.synced, 1);
    OW_ASSERT_EQ_INT(dst.used_fallback, 0);
    OW_ASSERT(near_f(dst.pos[0], -1.0f, 1e-6f));
    OW_ASSERT(near_f(dst.pos[1],  2.0f, 1e-6f));
    OW_ASSERT(near_f(dst.pos[2], -0.5f, 1e-6f));
    /* Identity: x goes to the right, y down and z ahead, as in the view. Under
     * emulation the program gives its library just these two vectors for it. */
    OW_ASSERT(near_f(dst.front[0],  0.0f, 1e-6f));
    OW_ASSERT(near_f(dst.front[1],  0.0f, 1e-6f));
    OW_ASSERT(near_f(dst.front[2],  1.0f, 1e-6f));
    OW_ASSERT(near_f(dst.up[0],     0.0f, 1e-6f));
    OW_ASSERT(near_f(dst.up[1],    -1.0f, 1e-6f));
    OW_ASSERT(near_f(dst.up[2],     0.0f, 1e-6f));
    OW_ASSERT(near_f(dst.right_unit[0],  1.0f, 1e-6f));
    OW_ASSERT(near_f(dst.right_unit[1],  0.0f, 1e-6f));
    OW_ASSERT(near_f(dst.right_unit[2],  0.0f, 1e-6f));

    /* 2. Zero basis -> what goes down is (0,0,0) -> the same two */
    memset(&src, 0, sizeof(src));
    src.offset[0] = 0;
    src.offset[1] = 0;
    src.offset[2] = 0;
    ow_qmix_sync_listener(&dst, &src);
    OW_ASSERT_EQ_INT(dst.used_fallback, 1);
    OW_ASSERT(near_f(dst.front[0],  0.0f, 1e-6f));
    OW_ASSERT(near_f(dst.front[1],  0.0f, 1e-6f));
    OW_ASSERT(near_f(dst.front[2],  1.0f, 1e-6f));
    OW_ASSERT(near_f(dst.up[0],     0.0f, 1e-6f));
    OW_ASSERT(near_f(dst.up[1],    -1.0f, 1e-6f));
    OW_ASSERT(near_f(dst.up[2],     0.0f, 1e-6f));
    OW_ASSERT(near_f(dst.right_unit[0],  1.0f, 1e-6f));

    /* A quarter turn to the left, with the view's rows as long as the program
     * makes them: it looks along -x, and y is on its right. */
    memset(&src, 0, sizeof(src));
    src.basis[1] = 4096;
    src.basis[5] = -9420;
    src.basis[6] = -4096;
    ow_qmix_sync_listener(&dst, &src);
    OW_ASSERT_EQ_INT(dst.used_fallback, 0);
    OW_ASSERT(near_f(dst.front_unit[0], -1.0f, 1e-6f));
    OW_ASSERT(near_f(dst.up_unit[2],     1.0f, 1e-6f));
    OW_ASSERT(near_f(dst.up[2],     2.2998047f, 1e-6f));
    OW_ASSERT(near_f(dst.right_unit[0],  0.0f, 1e-6f));
    OW_ASSERT(near_f(dst.right_unit[1],  1.0f, 1e-6f));
    OW_ASSERT(near_f(dst.right_unit[2],  0.0f, 1e-6f));

    /* 3. Negative mat3 components verify arithmetic right shift matching x86 sar 12 */
    {
        int32_t m[9] = { 0, -4096, 0,  4096, 0, 0,  0, 0, 4096 };
        int32_t v[3] = { 0, 4096, 0 };
        int32_t out[3];
        ow_qmix_mat3_mul_vec_t(m, v, out);
        OW_ASSERT_EQ_INT(out[0], 4096);
        OW_ASSERT_EQ_INT(out[1], 0);
        OW_ASSERT_EQ_INT(out[2], 0);

        /* Negative shift check: (-8192) >> 12 == -2 */
        m[3] = -2;
        v[1] = 4096;
        ow_qmix_mat3_mul_vec_t(m, v, out);
        OW_ASSERT_EQ_INT(out[0], -2);
    }
}

static void test_source_position_and_stereo_pan(void)
{
    ow_p3_listener lsrc;
    ow_qmix_listener_state l;
    ow_p3_sound_packet pkt;
    float pos[3];
    ow_qmix_polar polar;

    memset(&lsrc, 0, sizeof(lsrc));
    lsrc.offset[0] = -2400; /* listener pos = (+1, 0, 0) */
    lsrc.basis[0]  = 4096;
    lsrc.basis[4]  = 4096;
    lsrc.basis[8]  = 4096; /* front=(0,0,1), up=(0,-1,0), right=(1,0,0) */
    ow_qmix_sync_listener(&l, &lsrc);

    /* Non-positional via has_pos == 0 -> listener pos */
    memset(&pkt, 0, sizeof(pkt));
    pkt.has_pos = 0;
    pkt.pos[0]  = 99999;
    ow_qmix_source_position(&l, &pkt, pos);
    OW_ASSERT(near_f(pos[0], l.pos[0], 1e-6f));
    OW_ASSERT(near_f(pos[1], l.pos[1], 1e-6f));
    OW_ASSERT(near_f(pos[2], l.pos[2], 1e-6f));

    /* Non-positional via flags & 0x01 -> listener pos */
    pkt.has_pos = 1;
    pkt.flags   = OW_QMIX_FLAG_NON_POSITIONAL;
    ow_qmix_source_position(&l, &pkt, pos);
    OW_ASSERT(near_f(pos[0], l.pos[0], 1e-6f));

    /* Positional: (pos[0], pos[1], pos[2]) / 2400.0, no axis swap */
    pkt.flags  = 0u;
    pkt.pos[0] = 0;     /* world x=0 -> delta = (-1, 0, 0) */
    pkt.pos[1] = 0;
    pkt.pos[2] = 0;
    ow_qmix_source_position(&l, &pkt, pos);
    OW_ASSERT(near_f(pos[0], 0.0f, 1e-6f));
    ow_qmix_compute_polar(&l, pos, &polar);
    OW_ASSERT(near_f(polar.distance, 1.0f, 1e-6f));
    OW_ASSERT(near_f(polar.pan, -1.0f, 1e-5f)); /* Hard left */
    OW_ASSERT(near_f(polar.gain_l, 1.0f, 1e-5f));
    OW_ASSERT(near_f(polar.gain_r, 0.0f, 1e-5f));

    /* Source at x=+4800 (+2.0) -> delta = (+1, 0, 0) == right_unit (hard right) */
    pkt.pos[0] = 4800;
    ow_qmix_source_position(&l, &pkt, pos);
    ow_qmix_compute_polar(&l, pos, &polar);
    OW_ASSERT(near_f(polar.distance, 1.0f, 1e-6f));
    OW_ASSERT(near_f(polar.pan,  1.0f, 1e-5f));
    OW_ASSERT(near_f(polar.gain_l, 0.0f, 1e-5f));
    OW_ASSERT(near_f(polar.gain_r, 1.0f, 1e-5f));

    /* Source directly ahead -> pan=0, equal L/R */
    pkt.pos[0] = 2400;
    pkt.pos[2] = 7200;
    ow_qmix_source_position(&l, &pkt, pos);
    ow_qmix_compute_polar(&l, pos, &polar);
    OW_ASSERT(near_f(polar.distance, 3.0f, 1e-6f));
    OW_ASSERT(near_f(polar.pan, 0.0f, 1e-5f));
    OW_ASSERT(near_f(polar.gain_l, polar.gain_r, 1e-5f));
}

static void test_volume_and_dual_rolloff(void)
{
    ow_p3_sound_packet pkt;
    ow_qmix_volume_result res;

    /* 1. Exact base volume formula: (((master/2) * base) / 32767) * scale / 32767 */
    memset(&pkt, 0, sizeof(pkt));
    pkt.min_dist = 100;
    pkt.max_dist = 500;
    pkt.vol_pct  = -1;

    /* master=65534 -> master/2=32767; base=20000 -> v1=20000; scale=16384 -> (20000*16384)/32767=10000 */
    OW_ASSERT_EQ_INT(ow_qmix_compute_volume(65534, 20000, 16384, &pkt, 0.1f, &res), 1);
    OW_ASSERT_EQ_INT(res.culled, 0);
    OW_ASSERT_EQ_INT(res.use_distance_mapping, 0);
    OW_ASSERT_EQ_U32(res.scaled_dist_trunc, 30u); /* trunc(0.1 * 300) = 30 <= min_dist(100) */
    OW_ASSERT_EQ_INT(res.volume_i32, 10000);

    /* 2. Manual linear ramp: polar=1.0 -> scaled=300; (500-300)*10000 / (500-100) = 5000 */
    OW_ASSERT_EQ_INT(ow_qmix_compute_volume(65534, 20000, 16384, &pkt, 1.0f, &res), 1);
    OW_ASSERT_EQ_U32(res.scaled_dist_trunc, 300u);
    OW_ASSERT_EQ_INT(res.volume_i32, 5000);

    /* 3. Truncation check: polar = 1.003 -> 300.9 -> trunc = 300 (NOT rounded to 301!) */
    OW_ASSERT_EQ_INT(ow_qmix_compute_volume(65534, 20000, 16384, &pkt, 300.9f / 300.0f, &res), 1);
    OW_ASSERT_EQ_U32(res.scaled_dist_trunc, 300u);
    OW_ASSERT_EQ_INT(res.volume_i32, 5000);

    /* 4. dist >= max_dist WITHOUT flags&0x20 -> v = 0, returns 1 (not culled) */
    OW_ASSERT_EQ_INT(ow_qmix_compute_volume(65534, 20000, 16384, &pkt, 2.0f, &res), 1);
    OW_ASSERT_EQ_INT(res.culled, 0);
    OW_ASSERT_EQ_INT(res.volume_i32, 0);
    OW_ASSERT(near_f(res.linear_gain, 0.0f, 1e-6f));

    /* 5. dist >= max_dist WITH flags&0x20 -> CULLS returning 0! */
    pkt.flags = OW_QMIX_FLAG_CULL_AT_MAX;
    OW_ASSERT_EQ_INT(ow_qmix_compute_volume(65534, 20000, 16384, &pkt, 2.0f, &res), 0);
    OW_ASSERT_EQ_INT(res.culled, 1);

    /* 6. vol_pct scaling: (5000 * 50) / 99 = 2525 */
    pkt.flags   = 0u;
    pkt.vol_pct = 50;
    OW_ASSERT_EQ_INT(ow_qmix_compute_volume(65534, 20000, 16384, &pkt, 1.0f, &res), 1);
    OW_ASSERT_EQ_INT(res.volume_i32, 2525);

    /* 7. max_dist == -1 -> QMixer distance mapping mode, skips manual rolloff! */
    pkt.min_dist  = 600; /* 600 / 300.0 = 2.0 */
    pkt.max_dist  = -1;
    pkt.scale_f32 = 1.5f;
    pkt.vol_pct   = -1;
    pkt.flags     = OW_QMIX_FLAG_CULL_AT_MAX; /* Ignored when max_dist == -1 */
    OW_ASSERT_EQ_INT(ow_qmix_compute_volume(65534, 20000, 16384, &pkt, 4.0f, &res), 1);
    OW_ASSERT_EQ_INT(res.culled, 0);
    OW_ASSERT_EQ_INT(res.use_distance_mapping, 1);
    OW_ASSERT(near_f(res.dm_min_dist, 2.0f, 1e-5f));
    OW_ASSERT(near_f(res.dm_max_dist, 4294967295.0f, 1024.0f));
    OW_ASSERT(near_f(res.dm_scale, 1.5f, 1e-6f));
    OW_ASSERT_EQ_INT(res.volume_i32, 10000); /* Unattenuated QSWaveMixSetVolume */
    /* Continuous atten = 2 / (2 + 1.5 * (4 - 2)) = 2 / 5 = 0.4 */
    OW_ASSERT(near_f(res.dm_atten, 0.4f, 1e-5f));
    OW_ASSERT(near_f(res.linear_gain, (10000.0f / 32767.0f) * 0.4f, 1e-5f));
    /* 8. As loud everywhere when it does not fade, and heard only at the place itself when
     * nothing is near: so QMIXER.DLL does it */
    pkt.scale_f32 = 0.0f;
    OW_ASSERT_EQ_INT(ow_qmix_compute_volume(65534, 20000, 16384, &pkt, 40.0f, &res), 1);
    OW_ASSERT(near_f(res.dm_atten, 1.0f, 1e-6f));
    pkt.min_dist  = 0;
    pkt.scale_f32 = 1.0f;
    OW_ASSERT_EQ_INT(ow_qmix_compute_volume(65534, 20000, 16384, &pkt, 0.1f, &res), 1);
    OW_ASSERT(near_f(res.dm_atten, 0.0f, 1e-6f));
    OW_ASSERT_EQ_INT(ow_qmix_compute_volume(65534, 20000, 16384, &pkt, 0.0f, &res), 1);
    OW_ASSERT(near_f(res.dm_atten, 1.0f, 1e-6f));
}

/* What QMIXER.DLL itself makes of a tone, by tools/emulate_mixer.py: from ahead and
 * a little to the side, at most as near as the program has it (159), and far away.
 * Ours goes by the angle alone. The library filters the farther side of what comes
 * from beyond 30 degrees, which ours does not do yet. */
static void test_as_the_library_has_it(void)
{
    static const struct {
        int32_t place[3];
        float   fades, left, right;
    } heard[] = {
        {{0, 0, 1272}, 0.5f, 0.700f, 0.700f}, {{329, 0, 1229}, 0.5f, 0.549f, 0.850f},
        {{636, 0, 1102}, 0.5f, 0.397f, 0.900f}, {{-329, 0, 1229}, 0.5f, 0.850f, 0.600f},
        {{-636, 0, 1102}, 0.5f, 0.900f, 0.499f}, {{0, 0, 2400}, 0.25f, 0.573f, 0.573f},
        {{0, 0, 4800}, 0.25f, 0.413f, 0.413f}, {{0, 0, 12000}, 0.25f, 0.225f, 0.225f},
        {{0, 0, 48000}, 0.25f, 0.069f, 0.069f}, {{0, 0, 2400}, 0.5f, 0.485f, 0.485f},
        {{0, 0, 4800}, 0.5f, 0.293f, 0.293f}, {{0, 0, 12000}, 0.5f, 0.134f, 0.134f},
        {{0, 0, 48000}, 0.5f, 0.036f, 0.036f}, {{0, 0, 2400}, 1.35f, 0.318f, 0.318f},
        {{0, 0, 4800}, 1.35f, 0.147f, 0.147f}, {{0, 0, 12000}, 1.35f, 0.057f, 0.057f},
        {{0, 0, 48000}, 1.35f, 0.014f, 0.014f}, {{0, 0, 0}, 0.5f, 0.700f, 0.700f},
        {{0, -1272, 0}, 0.5f, 0.700f, 0.700f},
    };
    ow_p3_listener lis;
    ow_qmix_listener_state l;
    size_t i;
    memset(&lis, 0, sizeof(lis));
    lis.basis[0] = lis.basis[4] = lis.basis[8] = 4096;
    ow_qmix_sync_listener(&l, &lis);
    for (i = 0; i < sizeof(heard) / sizeof(heard[0]); i++) {
        ow_p3_sound_packet pkt;
        ow_qmix_volume_result res;
        ow_qmix_polar polar;
        float pos[3];
        memset(&pkt, 0, sizeof(pkt));
        pkt.has_pos = 1;
        memcpy(pkt.pos, heard[i].place, sizeof(pkt.pos));
        pkt.min_dist  = 159;
        pkt.max_dist  = -1;
        pkt.scale_f32 = heard[i].fades;
        pkt.vol_pct   = -1;
        ow_qmix_source_position(&l, &pkt, pos);
        ow_qmix_compute_polar(&l, pos, &polar);
        OW_ASSERT_EQ_INT(ow_qmix_compute_volume(65534, 32767, 32767, &pkt, polar.distance, &res), 1);
        OW_ASSERT(near_f(res.linear_gain * polar.gain_l, heard[i].left, heard[i].place[0] != 0 ? 0.12f : 0.008f));
        OW_ASSERT(near_f(res.linear_gain * polar.gain_r, heard[i].right, heard[i].place[0] != 0 ? 0.12f : 0.008f));
    }
}

static void test_channel_pool_20_and_50_voices(void)
{
    ow_qmix_pool pool;
    int32_t i;
    int32_t stopped[OW_QMIX_MAX_3D_CHANNELS];
    uint8_t done[OW_QMIX_MAX_3D_CHANNELS];

    ow_qmix_pool_init(&pool);
    OW_ASSERT_EQ_INT(pool.available, 20);
    OW_ASSERT_EQ_INT(pool.listener.synced, 0);

    /* Allocate all 20 physical 3D channels */
    for (i = 0; i < 20; ++i) {
        int32_t ch = ow_qmix_pool_alloc(&pool, 100 + (i / 2), i, i % 10, i & 1);
        OW_ASSERT_EQ_INT(ch, i);
    }
    OW_ASSERT_EQ_INT(pool.available, 0);
    /* 21st allocation must fail cleanly */
    OW_ASSERT_EQ_INT(ow_qmix_pool_alloc(&pool, 999, 0, 0, 0), -1);
    OW_ASSERT_EQ_U32(pool.active[0], 1u);
    OW_ASSERT_EQ_U32(pool.active[9], 1u);
    OW_ASSERT_EQ_U32(pool.active[10], 0u);

    /* Stop exact (id=100, key=1) -> frees 1 channel */
    OW_ASSERT_EQ_INT(ow_qmix_pool_stop(&pool, 100, 1, stopped), 1);
    OW_ASSERT_EQ_INT(stopped[0], 1);
    OW_ASSERT_EQ_INT(pool.available, 1);

    /* Stop wildcard (id=101, key=-1) -> frees both channels 2 & 3 */
    OW_ASSERT_EQ_INT(ow_qmix_pool_stop(&pool, 101, -1, stopped), 2);
    OW_ASSERT_EQ_INT(pool.available, 3);

    /* Refresh: mark channels 4, 5, 6 finished -> frees 3 more, clears listener.synced */
    pool.listener.synced = 1;
    memset(done, 0, sizeof(done));
    done[4] = 1u;
    done[5] = 1u;
    done[6] = 1u;
    ow_qmix_pool_refresh(&pool, done);
    OW_ASSERT_EQ_INT(pool.available, 6);
    OW_ASSERT_EQ_INT(pool.listener.synced, 0);

    /* Flush all -> restores all 20 channels and clears active[] */
    ow_qmix_pool_flush_all(&pool);
    OW_ASSERT_EQ_INT(pool.available, 20);
    for (i = 0; i < 20; ++i) {
        OW_ASSERT_EQ_INT(pool.records[i].id, -1);
        OW_ASSERT_EQ_U32(pool.active[i], 0u);
    }

    /* 50 2D voice slots */
    for (i = 0; i < 50; ++i) {
        OW_ASSERT_EQ_INT(ow_qmix_voice_alloc(&pool, 1000 + i), i);
    }
    OW_ASSERT_EQ_INT(ow_qmix_voice_alloc(&pool, 9999), -1);
    OW_ASSERT_EQ_INT(ow_qmix_voice_find(&pool, 1025), 25);
    ow_qmix_voice_free(&pool, 25);
    OW_ASSERT_EQ_INT(ow_qmix_voice_find(&pool, 1025), -1);
    OW_ASSERT_EQ_INT(ow_qmix_voice_alloc(&pool, 9999), 25);
}

int main(void)
{
    OW_RUN_TEST(test_listener_sync_and_fallback);
    OW_RUN_TEST(test_source_position_and_stereo_pan);
    OW_RUN_TEST(test_volume_and_dual_rolloff);
    OW_RUN_TEST(test_as_the_library_has_it);
    OW_RUN_TEST(test_channel_pool_20_and_50_voices);
    OW_TEST_FINISH("phase3_audio_qmixer");
}

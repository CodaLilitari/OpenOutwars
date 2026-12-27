/* test_audio_mixer.c - the mixer (ow_sdl3_audio.c, ow_side_filter.c) against the
 * original's own, QMIXER.DLL
 *
 * tools/emulate_mixer.py --golden has the library play noise from sixty directions,
 * and then up to three sounds at once that move while the listener turns and walks
 * about, and prints some frames of what it makes. This has the mixer play the same. */
#include "ow_test.h"

#include "audio/ow_audio.h"
#include "audio/ow_peak_limiter.h"
#include "audio/ow_qmixer_math.h"
#include "audio/ow_side_filter.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "mixer_golden.h"

#define RATE  22050u
#define PIECE (RATE / 10u)
enum { SOUNDS = 3, ONCE = SOUNDS, FLAT, NOISE = 12000, STEPS = 90, BANK = 9, SEED = 0x2468ACE1 };

static const uint32_t LONG[SOUNDS] = {3000u, 5000u, 7001u};

/* ---- the scenes, as in the tool ------------------------------------------- */

static uint32_t g_scenes;

static int32_t pick(int32_t n)
{
    g_scenes = g_scenes * 0x41C64E6Du + 0x3039u;
    return (int32_t)((g_scenes >> 16) & 0x7FFFu) % n;
}

static int32_t span(int32_t n) { return pick(2 * n + 1) - n; }

/* Of so many times 15 degrees, in 4,096ths */
static int32_t cosine(int32_t k)
{
    static const int32_t COSINES[7] = {4096, 3956, 3547, 2896, 2048, 1060, 0};
    k %= 24;
    if (k > 12) k = 24 - k;
    return k <= 6 ? COSINES[k] : -COSINES[12 - k];
}

/* The rows of the view, to the right, down and ahead, of somebody who has turned and looks up by so much */
static void view(int32_t turn, int32_t tilt, int32_t basis[9])
{
    const int32_t c = cosine(turn), s = cosine(turn + 18), u = cosine(tilt + 24), v = cosine(tilt + 24 + 18);
    basis[0] = c;
    basis[1] = s;
    basis[2] = 0;
    basis[3] = -s * v / 4096;
    basis[4] = c * v / 4096;
    basis[5] = -u;
    basis[6] = -s * u / 4096;
    basis[7] = c * u / 4096;
    basis[8] = v;
}

static void put16(uint8_t **p, int32_t v)
{
    *(*p)++ = (uint8_t)((uint32_t)v & 0xFFu);
    *(*p)++ = (uint8_t)((uint32_t)v >> 8 & 0xFFu);
}

static void put32(uint8_t **p, uint32_t v)
{
    put16(p, (int32_t)(v & 0xFFFFu));
    put16(p, (int32_t)(v >> 16));
}

/* A bank with the three sounds that go round and round, the first one once more that does not,
 * and one that is the same all the time */
static uint8_t *made_up_bank(size_t *size)
{
    static const int WAVE[FLAT + 1] = {0, 1, 2, 0, 3};
    const uint32_t frames[4] = {LONG[0], LONG[1], LONG[2], 5000u};
    uint8_t *bank = (uint8_t *)calloc(1u, 1000u + 2u * (LONG[0] + LONG[1] + LONG[2] + 5000u)), *p = bank;
    uint32_t i;
    int k;
    if (bank == NULL) return NULL;
    put32(&p, OW_GRY_MAGIC);
    put16(&p, BANK);
    put16(&p, FLAT + 1);
    put16(&p, 1);
    put16(&p, 4);
    for (k = 0; k <= FLAT; k++) {
        put16(&p, 32767);
        put16(&p, 0);
        put16(&p, 1);
        put16(&p, WAVE[k]);
        put16(&p, 32767);
        put16(&p, 0);
        put16(&p, 60);
        put16(&p, 0);
        put16(&p, 0);
        put16(&p, k != ONCE); /* round and round */
    }
    *p++ = 0u;
    for (k = 0; k < 4; k++) {
        p += 8;
        put16(&p, 1);
        put16(&p, 1);
        put32(&p, RATE);
        put32(&p, 2u * RATE);
        put16(&p, 2);
        put16(&p, 16);
        put32(&p, 0u);
        put32(&p, 2u * frames[k]);
        for (i = 0u; i < frames[k]; i++) put16(&p, k < SOUNDS ? span(NOISE) : 20000);
    }
    put32(&p, OW_GRY_FOOTER);
    *size = (size_t)(p - bank);
    return bank;
}

/* ---- the mixer ------------------------------------------------------------ */

typedef struct heard {
    ow_audio_ctx *audio;
    uint32_t      times; /* so many frames for each of the library's */
    float         made[2u * PIECE * 4u];
} heard;

static void makes(heard *h) { ow_audio_mix_frames(h->audio, h->made, PIECE * h->times); }

/* The library reckons with whole numbers, and the last part of its filters leaves so much over
 * each time that a slow wave of up to some hundreds is added to what it makes. Ours has none, so
 * what counts is how much there is from one frame to the next. And while a sound moves it gets
 * louder or softer in steps of eight frames there, and here with each. */
static void compare(heard *h, const int16_t *want)
{
    int i, k;
    for (i = 0; i < 8; i++)
        for (k = 0; k < 2; k++) {
            const float *const got = h->made + 2 * 264 * i * (int)h->times + k;
            const float one        = got[0] * 32768.0f - (float)want[4 * i + k];
            const float two        = got[2 * h->times] * 32768.0f - (float)want[4 * i + 2 + k];
            OW_ASSERT(fabsf(one) < 520.0f && fabsf(two) < 520.0f);
            OW_ASSERT(fabsf(two - one) < (264 * i < 728 ? 260.0f : 12.0f));
        }
}

static void listens(heard *h, const int32_t his[3], const int32_t basis[9])
{
    ow_p3_listener l;
    int k;
    memset(&l, 0, sizeof l);
    for (k = 0; k < 3; k++) l.offset[k] = -his[k];
    memcpy(l.basis, basis, sizeof l.basis);
    l.master_vol = 65534;
    ow_audio_refresh_listener(h->audio, &l);
}

static ow_p3_sound_packet packet(int which)
{
    ow_p3_sound_packet p;
    memset(&p, 0, sizeof p);
    p.bank_sfx_id = which << 16 | BANK;
    p.vol_pct     = -1;
    p.min_dist    = 159;
    p.max_dist    = -1;
    p.scale_f32   = 0.5f;
    return p;
}

static void moves(ow_p3_sound_packet *p, const int32_t his[3])
{
    static const int32_t NEAR_BY[3] = {159, 400, 1000}, PERCENT[4] = {-1, 99, 60, 30};
    static const float FADES[4] = {0.25f, 0.5f, 1.0f, 1.35f};
    int k;
    p->has_pos = pick(6) != 0;
    for (k = 0; k < 3; k++) p->pos[k] = his[k] + span(3000);
    p->min_dist  = NEAR_BY[pick(3)];
    p->scale_f32 = FADES[pick(4)];
    p->max_dist  = pick(5) == 0 ? p->min_dist + 1 + pick(1500) : -1;
    p->vol_pct   = PERCENT[pick(4)];
}

/* A sound that ends somewhere, on a channel for which nobody has told the library yet how a sound fades */
static void ends_by_itself(heard *h)
{
    ow_p3_sound_packet p = packet(FLAT);
    p.has_pos  = 1;
    p.pos[2]   = 6000;
    p.max_dist = 100000;
    OW_ASSERT_EQ_INT(ow_audio_start_packet(h->audio, &p), 1);
    makes(h);
    OW_ASSERT(fabsf(h->made[2 * 100 * (int)h->times] * 32768.0f - (float)OWN_END[0]) < 4.0f);
    ow_audio_flush_channels(h->audio, -1);
    makes(h);
}

/* Something ahead of him that gets softer, for 728 of the library's frames */
static void plays_softer(heard *h)
{
    ow_p3_sound_packet p = packet(FLAT);
    int i;
    p.has_pos = 1;
    p.pos[2]  = 1200;
    OW_ASSERT_EQ_INT(ow_audio_start_packet(h->audio, &p), 1);
    makes(h);
    p.vol_pct = 30;
    ow_audio_update_packet(h->audio, &p);
    makes(h);
    for (i = 0; i < (int)(sizeof SOFTER / sizeof SOFTER[0]); i++)
        OW_ASSERT(fabsf(h->made[2 * 8 * i * (int)h->times] * 32768.0f - (float)SOFTER[i]) < 20.0f);
    ow_audio_flush_channels(h->audio, -1);
    makes(h);
}

static void plays_as_the_library(uint32_t rate)
{
    static heard h;
    static const int32_t AS_IT_IS[9] = {4096, 0, 0, 0, 4096, 0, 0, 0, 4096};
    ow_audio_config cfg;
    int32_t his[3] = {0, 0, 0}, basis[9];
    ow_p3_sound_packet sounds[SOUNDS];
    int there[SOUNDS] = {0, 0, 0}, i, k, step;
    size_t size;
    uint8_t *bank;
    memset(&h, 0, sizeof h);
    h.times = rate / RATE;
    ow_audio_config_defaults(&cfg);
    cfg.open_device = 0;
    cfg.mix_rate    = rate;
    OW_ASSERT_EQ_INT(ow_audio_create(&h.audio, &cfg), 0);
    g_scenes = SEED;
    bank     = made_up_bank(&size);
    OW_ASSERT(bank != NULL);
    OW_ASSERT_EQ_INT(ow_audio_load_gry_bank_memory(h.audio, 0u, bank, size, "noise"), 0);
    free(bank);

    listens(&h, his, AS_IT_IS);
    ends_by_itself(&h);
    for (i = 0; i < 60; i++) {
        const double angle   = (6 * i - 180) * (3.14159265358979323846 / 180.0);
        ow_p3_sound_packet p = packet(ONCE);
        p.has_pos = 1;
        p.pos[0]  = (int32_t)lrint(1200.0 * sin(angle));
        p.pos[2]  = (int32_t)lrint(1200.0 * cos(angle));
        OW_ASSERT_EQ_INT(ow_audio_start_packet(h.audio, &p), 1);
        makes(&h);
        compare(&h, AROUND + 32 * i);
        ow_audio_flush_channels(h.audio, -1);
        makes(&h);
    }

    plays_softer(&h);

    view(0, 0, basis);
    for (step = 0; step < STEPS; step++) {
        if (pick(3))
            for (k = 0; k < 3; k++) his[k] += span(400);
        if (pick(3) == 0) {
            const int32_t turn = pick(24);
            view(turn, pick(5) - 2, basis);
        }
        listens(&h, his, basis);
        for (k = 0; k < SOUNDS; k++) {
            if (there[k] && pick(9) == 0) {
                ow_audio_stop_packet(h.audio, &sounds[k]);
                there[k] = 0;
            } else if (there[k] && pick(2)) {
                moves(&sounds[k], his);
                ow_audio_update_packet(h.audio, &sounds[k]);
            } else if (!there[k] && pick(3) == 0) {
                sounds[k] = packet(k);
                moves(&sounds[k], his);
                OW_ASSERT_EQ_INT(ow_audio_start_packet(h.audio, &sounds[k]), 1);
                there[k] = 1;
            }
        }
        makes(&h);
        compare(&h, STEPS_MADE + 32 * step);
    }
    ow_audio_destroy(h.audio);
}

static void test_the_library_rate(void) { plays_as_the_library(RATE); }
static void test_twice_as_many(void) { plays_as_the_library(2u * RATE); }
static void test_four_times_as_many(void) { plays_as_the_library(4u * RATE); }

static void test_no_other_rate(void)
{
    static const uint32_t RATES[4] = {48000u, 11025u, 9u * RATE, 32000u};
    ow_audio_config cfg;
    ow_audio_ctx *audio = NULL;
    ow_side_filter f;
    int i;
    ow_audio_config_defaults(&cfg);
    cfg.open_device = 0;
    cfg.mix_rate    = 0u; /* whatever it is made for */
    OW_ASSERT_EQ_INT(ow_audio_create(&audio, &cfg), 0);
    ow_audio_destroy(audio);
    for (i = 0; i < 4; i++) {
        audio = NULL;
        cfg.mix_rate    = RATES[i];
        OW_ASSERT_EQ_INT(ow_audio_create(&audio, &cfg), -1);
        OW_ASSERT(audio == NULL);
        OW_ASSERT_EQ_INT(ow_side_filter_init(&f, 0, RATES[i]), -1);
    }
    OW_ASSERT_EQ_INT(ow_side_filter_init(&f, 0, 8u * RATE), 0);
    OW_ASSERT_EQ_INT(ow_side_filter_init(&f, 0, 0u), -1);
    OW_ASSERT_EQ_INT(ow_side_filter_init(NULL, 0, RATE), -1);
}

/* Just where he is there is no side, but the library has an answer */
static void test_where_he_is(void)
{
    static const int32_t here[3] = {100, -200, 300};
    int turn, tilt, k;
    for (turn = 0; turn < 24; turn++)
        for (tilt = -2; tilt <= 2; tilt++) {
            ow_qmix_listener_state l;
            ow_p3_sound_packet p = packet(0);
            ow_p3_listener src;
            ow_qmix_polar polar;
            float place[3];
            memset(&src, 0, sizeof src);
            for (k = 0; k < 3; k++) src.offset[k] = -here[k];
            view(turn, tilt, src.basis);
            ow_qmix_sync_listener(&l, &src);
            ow_qmix_source_position(&l, &p, place);
            ow_qmix_compute_polar(&l, place, &polar);
            OW_ASSERT(polar.distance == 0.0f);
            OW_ASSERT_EQ_INT(polar.degrees, BEHIND[5 * turn + tilt + 2] ? 180 : 0);
        }
}

/* Same waveform regardless of callback partitioning. A quarter-rate
 * signal at pi/4 peaks between samples, below the sample ceiling yet
 * above full scale on reconstruction. It should trigger the detector. */
static void test_peak_limiter(void)
{
    enum { FRAMES = 3072 };
    float a[FRAMES * 2], b[FRAMES * 2];
    ow_peak_limiter lim;
    for (int i = 0; i < FRAMES; ++i) {
        float x = i < 512 ? 0.125f : (i < 2048 ? 0.75f : 2.5f);
        if (i & 2) x = -x;
        a[2 * i] = x;
        a[2 * i + 1] = -0.25f * x;
    }
    memcpy(b, a, sizeof a);
    ow_peak_limiter_init(&lim);
    ow_peak_limiter_process(&lim, a, FRAMES);
    ow_peak_limiter_init(&lim);
    for (uint32_t i = 0; i < FRAMES;) {
        uint32_t count = i % 193u + 1u;
        if (count > FRAMES - i) count = FRAMES - i;
        ow_peak_limiter_process(&lim, b + 2u * i, count);
        i += count;
    }
    OW_ASSERT(memcmp(a, b, sizeof a) == 0);
    for (int i = 0; i < FRAMES; ++i) {
        float x = fabsf(a[2 * i]);
        OW_ASSERT(a[2 * i + 1] == -0.25f * a[2 * i]);
        OW_ASSERT(x < 0.893f);
        if (i < OW_LIMITER_DELAY) OW_ASSERT(x == 0.0f);
        else if (i < 480) OW_ASSERT(x == 0.125f);
        if (i > 900 && i < 1900) OW_ASSERT(x > 0.59f && x < 0.65f);
        if (i > 2500) OW_ASSERT(x > 0.55f);
    }
}

static void test_overlapping_voices(void)
{
    int16_t samples[2 * 512];
    ow_pcm16 pcm = { OW_AUDIO_MIX_RATE, 2, 16, 512, samples };
    for (int i = 0; i < 512; ++i) {
        samples[2 * i] = 24576;
        samples[2 * i + 1] = -6144;
    }
    for (int use = 0; use < 2; ++use) {
        ow_audio_config cfg;
        ow_audio_ctx *ctx;
        float out[512 * 2];
        ow_audio_config_defaults(&cfg);
        OW_ASSERT(cfg.limit_mix == 0);
        cfg.open_device = 0;
        cfg.limit_mix = use;
        OW_ASSERT_EQ_INT(ow_audio_create(&ctx, &cfg), 0);
        for (int slot = 1; slot <= 2; ++slot) {
            OW_ASSERT(ow_audio_voice_load_pcm16(ctx, &pcm, "peak mix test", slot) >= 0);
            OW_ASSERT_EQ_INT(ow_audio_voice_play(ctx, slot), 0);
        }
        ow_audio_mix_frames(ctx, out, 512);
        if (use) {
            OW_ASSERT(out[0] == 0.0f && out[2 * OW_LIMITER_DELAY] > 0.7f);
            /* A full step reconstructs to 1.13026 times its plateau.
             * Its release envelope still governs frame 300. */
            OW_ASSERT(fabsf(out[600] - 0.80575f) < 0.0005f);
            OW_ASSERT(out[601] == -0.25f * out[600]);
            ow_audio_set_loud(ctx, 0.0f);
            ow_audio_mix_frames(ctx, out, 512);
            for (int k = 0; k < 1024; ++k) OW_ASSERT(out[k] == 0.0f);
        } else {
            OW_ASSERT(out[0] == 1.0f && out[600] == 1.0f);
            OW_ASSERT(out[601] == -0.375f);
        }
        ow_audio_destroy(ctx);
    }
}

int main(void)
{
    OW_RUN_TEST(test_the_library_rate);
    OW_RUN_TEST(test_twice_as_many);
    OW_RUN_TEST(test_four_times_as_many);
    OW_RUN_TEST(test_no_other_rate);
    OW_RUN_TEST(test_where_he_is);
    OW_RUN_TEST(test_peak_limiter);
    OW_RUN_TEST(test_overlapping_voices);
    OW_TEST_FINISH("phase3_audio_mixer");
}

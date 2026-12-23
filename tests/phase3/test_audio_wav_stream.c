/* test_audio_wav_stream.c - a file that is decoded as it plays (ow_wav_stream.c),
 * against the same file decoded at once, and the two that the mixer plays beside
 * the sounds. Every file is made up. */
#include "ow_test.h"

#include "audio/ow_audio.h"
#include "audio/ow_msadpcm.h"
#include "audio/ow_wav_stream.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { RATE = 22050, HEAD = 78 };

static uint32_t g_seed = 5u;

static uint32_t draw(uint32_t n)
{
    g_seed = g_seed * 0x41C64E6Du + 0x3039u;
    return (g_seed >> 16) % n;
}

static void put16(uint8_t *at, uint32_t v) { at[0] = (uint8_t)v; at[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *at, uint32_t v) { put16(at, v); put16(at + 2, v >> 16); }

/* A file with so many sides and bytes of noise. adpcm: in Microsoft's four bits, with
 * blocks of 256 bytes a side. fact: how many frames it says it has, or 0. */
static uint8_t *made_up(int sides, int adpcm, uint32_t bytes, uint32_t fact, size_t *size)
{
    const uint32_t block = adpcm ? 256u * (uint32_t)sides : 2u * (uint32_t)sides, in_block = (256u - 7u) * 2u + 2u;
    const uint32_t ext = adpcm ? 32u : 0u, chunk = fact ? 12u : 0u;
    static const int16_t PAIRS[7][2] = {{256, 0}, {512, -256}, {0, 0}, {192, 64}, {240, 0}, {460, -208}, {392, -232}};
    uint8_t *raw = (uint8_t *)calloc(1u, HEAD + 12u + bytes), *at;
    uint32_t i, k;
    if (raw == NULL) return NULL;
    *size = 36u + (adpcm ? 2u + ext : 0u) + chunk + 8u + bytes;
    memcpy(raw, "RIFF", 4u);
    put32(raw + 4, (uint32_t)*size - 8u);
    memcpy(raw + 8, "WAVEfmt ", 8u);
    put32(raw + 16, adpcm ? 18u + ext : 16u);
    put16(raw + 20, adpcm ? 2u : 1u);
    put16(raw + 22, (uint32_t)sides);
    put32(raw + 24, RATE);
    put32(raw + 28, adpcm ? RATE * block / in_block : RATE * block);
    put16(raw + 32, block);
    put16(raw + 34, adpcm ? 4u : 16u);
    at = raw + 36;
    if (adpcm) {
        put16(at, ext);
        put16(at + 2, in_block);
        put16(at + 4, 7u);
        for (i = 0u; i < 7u; i++) {
            put16(at + 6 + 4u * i, (uint16_t)PAIRS[i][0]);
            put16(at + 8 + 4u * i, (uint16_t)PAIRS[i][1]);
        }
        at += 2u + ext;
    }
    if (fact) {
        memcpy(at, "fact", 4u);
        put32(at + 4, 4u);
        put32(at + 8, fact);
        at += 12;
    }
    memcpy(at, "data", 4u);
    put32(at + 4, bytes);
    at += 8;
    for (i = 0u; i < bytes; i++) at[i] = (uint8_t)draw(256u);
    for (i = 0u; adpcm && i < bytes; i += block)
        for (k = 0u; k < (uint32_t)sides; k++) at[i + k] = (uint8_t)draw(7u); /* which of the pairs */
    return raw;
}

/* Read in pieces of any size, it is what it is when it is decoded at once. */
static void test_the_same_in_pieces(void)
{
    static const struct {
        int      sides, adpcm;
        uint32_t bytes, fact;
    } files[] = {{1, 0, 5000u, 0u}, {2, 0, 9000u, 0u}, {1, 1, 256u * 9u, 0u}, {2, 1, 512u * 7u, 0u},
                 {1, 1, 256u * 9u, 4321u}, {2, 1, 512u * 3u, 1400u}, {1, 0, 2u, 0u}};
    static float got[2 * 40000];
    size_t i;
    int loops;
    for (i = 0u; i < sizeof files / sizeof files[0]; i++)
        for (loops = 0; loops < 2; loops++) {
            ow_wav_stream *s = NULL;
            ow_pcm16 whole;
            uint32_t most = 40000u, have = 0u, f;
            float off = 0.0f;
            int k;
            size_t size = 0u;
            uint8_t *raw = made_up(files[i].sides, files[i].adpcm, files[i].bytes, files[i].fact, &size);
            OW_ASSERT(raw != NULL);
            memset(&whole, 0, sizeof whole);
            OW_ASSERT_EQ_INT(ow_wav_decode_memory_pcm16(raw, size, &whole), 0);
            if (files[i].fact) OW_ASSERT_EQ_U32(whole.frame_count, files[i].fact);
            OW_ASSERT_EQ_INT(ow_wav_stream_open(&s, raw, size, RATE, loops), 0);
            OW_ASSERT_EQ_INT(ow_wav_stream_sides(s), files[i].sides);
            while (have < most) {
                const uint32_t want = 1u + draw(1500u), step = want < most - have ? want : most - have;
                const uint32_t n = ow_wav_stream_read(s, got + 2u * have, step);
                have += n;
                if (n < step) break;
            }
            OW_ASSERT_EQ_U32(have, loops ? most : whole.frame_count);
            for (f = 0u; f < have; f++)
                for (k = 0; k < 2; k++) {
                    const int16_t *const frame = whole.samples + (size_t)(f % whole.frame_count) * whole.channels;
                    off = fmaxf(off, fabsf(got[2u * f + (uint32_t)k] - (float)frame[whole.channels == 2u ? k : 0] / 32768.0f));
                }
            OW_ASSERT(off < 1e-4f);
            if (!loops) OW_ASSERT_EQ_U32(ow_wav_stream_read(s, got, 100u), 0u); /* it is over */
            ow_pcm16_free(&whole);
            ow_wav_stream_close(s);
        }
}

/* At another rate it takes as long. */
static void test_another_rate(void)
{
    static float got[2 * 9000];
    ow_wav_stream *s = NULL;
    size_t size = 0u;
    uint8_t *raw = made_up(1, 0, 2u * 4000u, 0u, &size);
    uint32_t n;
    OW_ASSERT_EQ_INT(ow_wav_stream_open(&s, raw, size, 2u * RATE, 0), 0);
    n = ow_wav_stream_read(s, got, 9000u);
    OW_ASSERT(n > 7990u && n < 8010u);
    ow_wav_stream_close(s);
}

static void test_what_is_no_such_file(void)
{
    ow_wav_stream *s = (ow_wav_stream *)&g_seed;
    float none[2];
    size_t size = 0u, k;
    uint8_t *raw;
    OW_ASSERT(ow_wav_stream_open(&s, NULL, 0u, RATE, 0) != 0);
    OW_ASSERT(s == NULL);
    OW_ASSERT(ow_wav_stream_open(&s, (uint8_t *)calloc(1u, 100u), 100u, RATE, 0) != 0);
    OW_ASSERT(ow_wav_stream_open(&s, made_up(1, 0, 0u, 0u, &size), size, RATE, 1) != 0); /* nothing is in it */
    OW_ASSERT(ow_wav_stream_open(&s, made_up(1, 0, 64u, 0u, &size), size, 0u, 1) != 0);
    for (k = 22u; k <= 32u; k += 10u) { /* no sides, no blocks */
        raw = made_up(1, 0, 64u, 0u, &size);
        put16(raw + k, 0u);
        OW_ASSERT(ow_wav_stream_open(&s, raw, size, RATE, 1) != 0);
        OW_ASSERT(s == NULL);
    }
    OW_ASSERT(ow_wav_stream_open(NULL, (uint8_t *)calloc(1u, 100u), 100u, RATE, 0) != 0);
    OW_ASSERT_EQ_U32(ow_wav_stream_read(NULL, none, 1u), 0u);
    OW_ASSERT_EQ_INT(ow_wav_stream_sides(NULL), 0);
    ow_wav_stream_close(NULL);
}

/* ---- in the mixer ---------------------------------------------------------- */

static int folder_lists(void *none, ow_vfs_virtual_enum_cb each, void *user)
{
    static const char *const NAMES[] = {"music/one.wav", "music/two.wav", "music/no.wav"};
    size_t i;
    (void)none;
    for (i = 0u; i < sizeof NAMES / sizeof NAMES[0]; i++) {
        ow_vfs_virtual_entry e = {NAMES[i], 1u, 0};
        if (each(&e, user) != 0) return OW_VFS_ERR_INVALID;
    }
    return OW_VFS_OK;
}

/* Each sample is a quarter of all there is: on one side, and on two a quarter and an eighth. */
static int folder_reads(void *none, const char *name, uint8_t **data, size_t *size)
{
    const int sides = strstr(name, "two") != NULL ? 2 : 1;
    uint32_t i;
    (void)none;
    *data = made_up(sides, 0, 4000u, 0u, size);
    if (*data == NULL) return OW_VFS_ERR_NOMEM;
    for (i = 0u; i < 2000u; i++) put16(*data + 44u + 2u * i, sides == 2 && i % 2u ? 0x1000u : 0x2000u);
    if (strstr(name, "no") != NULL) memcpy(*data, "RAFF", 4u);
    return OW_VFS_OK;
}

static int sounds_like(ow_audio_ctx *ctx, float left, float right)
{
    static float mixed[2 * 5000];
    int i, good = 1;
    ow_audio_mix_frames(ctx, mixed, 5000u); /* longer than the file, over three pieces and more */
    for (i = 100; i < 5000; i++) good &= fabsf(mixed[2 * i] - left) < 2e-3f && fabsf(mixed[2 * i + 1] - right) < 2e-3f;
    return good;
}

static void test_beside_the_sounds(void)
{
    static const ow_vfs_virtual_backend folder = {"made up", folder_lists, folder_reads, NULL};
    ow_audio_config cfg;
    ow_audio_ctx *ctx = NULL;
    ow_vfs *vfs = NULL;
    OW_ASSERT_EQ_INT(ow_vfs_mount_virtual(&vfs, &folder, NULL, "made up", NULL), OW_VFS_OK);
    ow_audio_config_defaults(&cfg);
    cfg.vfs         = vfs;
    cfg.open_device = 0;
    OW_ASSERT_EQ_INT(ow_audio_create(&ctx, &cfg), 0);
    OW_ASSERT(sounds_like(ctx, 0.0f, 0.0f));
    OW_ASSERT_EQ_INT(ow_audio_file_is_playing(ctx, OW_AUDIO_FILE_MUSIC), 0);
    OW_ASSERT_EQ_INT(ow_audio_file_play(ctx, OW_AUDIO_FILE_MUSIC, "music/one.wav", 1), 0);
    OW_ASSERT_EQ_INT(ow_audio_file_is_playing(ctx, OW_AUDIO_FILE_MUSIC), 1);
    OW_ASSERT(sounds_like(ctx, 0.0f, 0.0f)); /* nobody has said how loud */
    ow_audio_file_loud(ctx, OW_AUDIO_FILE_MUSIC, 0.5f);
    OW_ASSERT(sounds_like(ctx, 0.0875f, 0.0875f)); /* 0.7 of it on each side, straight ahead */
    OW_ASSERT_EQ_INT(ow_audio_file_play(ctx, OW_AUDIO_FILE_AROUND, "music/two.wav", 1), 0);
    ow_audio_file_loud(ctx, OW_AUDIO_FILE_AROUND, 7.0f); /* not more than all of it */
    OW_ASSERT(sounds_like(ctx, 0.3375f, 0.2125f));
    ow_audio_file_stop(ctx, OW_AUDIO_FILE_MUSIC);
    OW_ASSERT(sounds_like(ctx, 0.25f, 0.125f));
    ow_audio_file_loud(ctx, OW_AUDIO_FILE_AROUND, -1.0f);
    OW_ASSERT(sounds_like(ctx, 0.0f, 0.0f));
    OW_ASSERT_EQ_INT(ow_audio_file_is_playing(ctx, OW_AUDIO_FILE_AROUND), 1);
    OW_ASSERT(ow_audio_file_play(ctx, OW_AUDIO_FILE_AROUND, "music/no.wav", 1) != 0); /* what was there is over */
    OW_ASSERT_EQ_INT(ow_audio_file_is_playing(ctx, OW_AUDIO_FILE_AROUND), 0);
    OW_ASSERT(ow_audio_file_play(ctx, OW_AUDIO_FILE_AROUND, "music/nowhere.wav", 1) != 0);
    OW_ASSERT(ow_audio_file_play(ctx, OW_AUDIO_FILES, "music/one.wav", 1) != 0);
    OW_ASSERT_EQ_INT(ow_audio_file_play(ctx, OW_AUDIO_FILE_AROUND, "music/two.wav", 0), 0); /* once */
    (void)sounds_like(ctx, 0.0f, 0.0f);
    OW_ASSERT_EQ_INT(ow_audio_file_is_playing(ctx, OW_AUDIO_FILE_AROUND), 0);
    ow_audio_destroy(ctx);
    ow_vfs_unmount(vfs);
}

int main(void)
{
    OW_RUN_TEST(test_the_same_in_pieces);
    OW_RUN_TEST(test_another_rate);
    OW_RUN_TEST(test_what_is_no_such_file);
    OW_RUN_TEST(test_beside_the_sounds);
    printf("phase3_audio_wav_stream: %d checks, %d failures\n", ow_test_checks, ow_test_failures);
    return ow_test_failures != 0;
}

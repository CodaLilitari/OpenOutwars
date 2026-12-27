/* test_audio_wav_stream.c - a file that is decoded as it plays (ow_wav_stream.c),
 * against the same file decoded at once, and the two that the mixer plays beside
 * the sounds. The sample data is synthetic. One optional test uses a
 * supplied track to exercise replacement selection through the decoder. */
#include "ow_test.h"

#include "audio/ow_audio.h"
#include "audio/ow_msadpcm.h"
#include "audio/ow_wav_stream.h"
#include "audio/ow_sound_pack.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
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

#if defined(_WIN32)
#  include <direct.h>
#  define OW_STREAM_MKDIR(p) _mkdir(p)
#  define OW_STREAM_RMDIR(p) _rmdir(p)
#else
#  include <sys/stat.h>
#  include <unistd.h>
#  define OW_STREAM_MKDIR(p) mkdir((p), 0700)
#  define OW_STREAM_RMDIR(p) rmdir(p)
#endif

/* Create a private test pack. Even two concurrent tests must not touch a
 * pre-existing file named for the same sound. */
static int new_stream_dir(char path[512])
{
    const char *parent = getenv("OW_TEST_TEMP_DIR");
    int i;
    if (!parent || !*parent) parent = getenv("TMPDIR");
    if (!parent || !*parent) parent = getenv("TEMP");
    if (!parent || !*parent) parent = ".";
    (void)OW_STREAM_MKDIR(parent);
    for (i = 0; i < 64; ++i) {
        int len = snprintf(path, 512u, "%s/ow-stream-%d", parent, i);
        if (len < 0 || len >= 512) return 0;
        if (OW_STREAM_MKDIR(path) == 0) return 1;
    }
    return 0;
}

/* File channels bypass the resident bank loader. Prove the selected sound
 * actually reaches both sides of the mix and keeps playing across a loop. */
static void test_stream_pack(void)
{
    static const ow_vfs_virtual_backend folder = {"made up", folder_lists, folder_reads, NULL};
    static const uint8_t disc_key[] = "encoded byte key";
    char root[512];
    ow_audio_config cfg;
    ow_audio_ctx *ctx = NULL;
    ow_vfs *vfs = NULL;
    ow_pcm16 original;
    ow_sound_pack_stats stats;
    ow_sound_pack *pack = NULL;
    ow_pack_stream rep;
    char hash[OW_SHA256_HEX_SIZE], path[768];
    uint8_t *data = NULL;
    size_t size = 0u;
    int16_t swap[2 * 2200];
    uint32_t i, frames;

    OW_ASSERT(new_stream_dir(root));
    OW_ASSERT_EQ_INT(folder_reads(NULL, "music/two.wav", &data, &size), OW_VFS_OK);
    OW_ASSERT_EQ_INT(ow_wav_decode_memory_pcm16(data, size, &original), 0);
    free(data);
    OW_ASSERT_EQ_U32(original.channels, 2u);
    OW_ASSERT_EQ_U32(original.frame_count, 1000u);
    ow_sound_pack_hash_pcm16(original.sample_rate, 2u, original.samples, original.frame_count, hash);
    frames = (1000u * 48000u + original.sample_rate / 2u) / original.sample_rate;
    ow_pcm16_free(&original);
    OW_ASSERT(frames <= 2200u);
    if (frames > 2200u) return;
    for (i = 0; i < frames; i++) {
        swap[2 * i] = 10240;
        swap[2 * i + 1] = -4096;
    }
    OW_ASSERT_EQ_INT(ow_vfs_mount_virtual(&vfs, &folder, NULL, "made up", NULL), OW_VFS_OK);
    ow_audio_config_defaults(&cfg);
    cfg.vfs = vfs;
    cfg.open_device = 0;
    cfg.sfx_pack_dir = root;
    OW_ASSERT_EQ_INT(ow_audio_create(&ctx, &cfg), 0);
    snprintf(path, sizeof path, "%s/%s.wav", root, hash);
    OW_ASSERT_EQ_INT(ow_wav_write_pcm16_file(path, 48000u, 2u, swap, frames), 0);
    ow_audio_file_loud(ctx, OW_AUDIO_FILE_AROUND, 1.0f);
    OW_ASSERT_EQ_INT(ow_audio_file_play(ctx, OW_AUDIO_FILE_AROUND, "music/two.wav", 1), 0);
    OW_ASSERT(sounds_like(ctx, 0.3125f, -0.125f));

    /* A different length, wrong channels, invalid RIFF or absent file must
     * fall back completely, even if a previous stream was replaced. */
    OW_ASSERT_EQ_INT(ow_wav_write_pcm16_file(path, 48000u, 2u, swap, frames - 20u), 0);
    OW_ASSERT_EQ_INT(ow_audio_file_play(ctx, OW_AUDIO_FILE_AROUND, "music/two.wav", 1), 0);
    OW_ASSERT(sounds_like(ctx, 0.25f, 0.125f));
    OW_ASSERT_EQ_INT(ow_wav_write_pcm16_file(path, 48000u, 1u, swap, frames), 0);
    OW_ASSERT_EQ_INT(ow_audio_file_play(ctx, OW_AUDIO_FILE_AROUND, "music/two.wav", 1), 0);
    OW_ASSERT(sounds_like(ctx, 0.25f, 0.125f));
    {
        FILE *fp = fopen(path, "wb");
        OW_ASSERT(fp != NULL);
        if (fp) {
            fputs("RIFF", fp);
            fclose(fp);
        }
    }
    OW_ASSERT_EQ_INT(ow_audio_file_play(ctx, OW_AUDIO_FILE_AROUND, "music/two.wav", 1), 0);
    OW_ASSERT(sounds_like(ctx, 0.25f, 0.125f));
    OW_ASSERT_EQ_INT(remove(path), 0);
    OW_ASSERT_EQ_INT(ow_audio_file_play(ctx, OW_AUDIO_FILE_AROUND, "music/two.wav", 1), 0);
    OW_ASSERT(sounds_like(ctx, 0.25f, 0.125f));
    ow_audio_get_pack_stats(ctx, &stats);
    OW_ASSERT_EQ_U32(stats.replaced_count, 1u);
    OW_ASSERT_EQ_U32(stats.fallback_count, 4u);
    ow_audio_destroy(ctx);
    ow_vfs_unmount(vfs);

    /* The CD key covers file bytes rather than decoder-specific PCM. */
    OW_ASSERT_EQ_INT(ow_sound_pack_create(&pack, NULL, root, 44100u), 0);
    ow_sha256_hex(disc_key, sizeof disc_key, hash);
    snprintf(path, sizeof path, "%s/%s.wav", root, hash);
    OW_ASSERT_EQ_INT(ow_wav_write_pcm16_file(path, 48000u, 2u, swap, frames), 0);
    OW_ASSERT_EQ_INT(ow_sound_pack_stream_cd(pack, disc_key, sizeof disc_key, RATE, 2u, 1000u, &rep), 1);
    OW_ASSERT_EQ_U32(rep.frames, frames);
    OW_ASSERT_EQ_U32(rep.rate, 48000u);
    OW_ASSERT_EQ_U32(rep.channels, 2u);
    free(rep.bytes);
    OW_ASSERT_EQ_INT(ow_sound_pack_stream_cd(pack, disc_key, sizeof disc_key - 1u, RATE, 2u, 1000u, &rep), 0);
    OW_ASSERT_EQ_INT(ow_sound_pack_stream_cd(pack, disc_key, sizeof disc_key, RATE, 2u, 800u, &rep), 0);
    OW_ASSERT(rep.bytes == NULL);
    OW_ASSERT_EQ_INT(remove(path), 0);
    ow_sound_pack_destroy(pack);
    OW_ASSERT_EQ_INT(OW_STREAM_RMDIR(root), 0);
}

/* The game asks for CD cues in 1/75 s intervals. A distinctive pulse at the
 * cue and a different one at each side of the wrap catch a stale decoder,
 * discarded pending audio, early starts and channel swaps. */
static void test_disc_pack(void)
{
    enum { SECTOR = 44100 / 75, CUE = 21 * SECTOR, BLOCK = 997 };
    char hash[OW_SHA256_HEX_SIZE], root[512], path[768];
    const char *dir = getenv("OW_TEST_GAME_DIR");
    ow_sound_pack_stats stats;
    ow_sound_pack *pack = NULL;
    ow_ogg_music *m = NULL;
    ow_vfs *vfs = NULL;
    uint8_t *bytes = NULL;
    size_t size = 0;
    uint32_t frames = 0, got, pos;
    float buf[2 * BLOCK], reference[2 * BLOCK];
    int16_t *pcm;

    if (!dir || !*dir) {
        puts("  SKIP disc replacement (OW_TEST_GAME_DIR unset)");
        return;
    }
    OW_ASSERT_EQ_INT(ow_vfs_mount(&vfs, dir, NULL), OW_VFS_OK);
    OW_ASSERT_EQ_INT(ow_vfs_read_all(vfs, "music/Track02.ogg", &bytes, &size), OW_VFS_OK);
    ow_sha256_hex(bytes, size, hash);
    ow_vfs_free(bytes);
    OW_ASSERT_EQ_INT(ow_ogg_music_create(&m, vfs, NULL, 44100u), 0);
    OW_ASSERT_EQ_INT(ow_ogg_music_play_track(m, 2, 0), 0);
    do {
        got = ow_ogg_music_read_f32_stereo(m, buf, BLOCK);
        if (!frames) {
            OW_ASSERT_EQ_U32(got, BLOCK);
            memcpy(reference, buf, sizeof reference);
        }
        frames += got;
        OW_ASSERT(frames < 44100u * 600u);
    } while (got > 0u);
    OW_ASSERT(frames > CUE + SECTOR);
    OW_ASSERT(new_stream_dir(root));
    OW_ASSERT_EQ_INT(ow_sound_pack_create(&pack, NULL, root, 44100u), 0);
    snprintf(path, sizeof path, "%s/%s.wav", root, hash);
    pcm = (int16_t *)calloc((size_t)frames * 2u, sizeof(*pcm));
    OW_ASSERT(pcm != NULL);
    pcm[0] = -8192;
    pcm[2 * CUE + 1] = 4096;
    pcm[2 * (CUE + SECTOR)] = 8192;
    pcm[2 * frames - 1] = 16384;
    OW_ASSERT_EQ_INT(ow_wav_write_pcm16_file(path, 44100u, 2u, pcm, frames), 0);
    free(pcm);

    ow_ogg_music_set_sound_pack(m, pack);
    OW_ASSERT_EQ_INT(ow_ogg_music_play_from(m, 2, 21u, 1u), 0);
    OW_ASSERT_EQ_U32(ow_ogg_music_read_f32_stereo(m, buf, BLOCK), SECTOR);
    OW_ASSERT(buf[0] == 0.0f && buf[1] == 0.125f);
    OW_ASSERT_EQ_U32(ow_ogg_music_read_f32_stereo(m, buf, BLOCK), 0u);
    OW_ASSERT_EQ_INT(ow_ogg_music_play_track(m, 2, 1), 0);
    for (pos = 0; pos < frames - 13u; pos += got) {
        uint32_t left = frames - 13u - pos;
        uint32_t want = left < BLOCK ? left : BLOCK;
        got = ow_ogg_music_read_f32_stereo(m, buf, want);
        OW_ASSERT_EQ_U32(got, want);
        if (pos == 0u) OW_ASSERT(buf[0] == -0.25f && buf[1] == 0.0f);
    }
    OW_ASSERT_EQ_U32(ow_ogg_music_read_f32_stereo(m, buf, BLOCK), BLOCK);
    OW_ASSERT(buf[25] == 0.5f && buf[26] == -0.25f && buf[27] == 0.0f);
    ow_sound_pack_get_stats(pack, &stats);
    OW_ASSERT_EQ_U32(stats.replaced_count, 1u);
    OW_ASSERT_EQ_U32(stats.fallback_count, 0u);

    /* On a failed replacement, the encoded stream is still at the start. */
    ow_ogg_music_set_vfs(m, vfs);
    OW_ASSERT_EQ_INT(remove(path), 0);
    OW_ASSERT_EQ_INT(ow_ogg_music_play_track(m, 2, 0), 0);
    OW_ASSERT_EQ_U32(ow_ogg_music_read_f32_stereo(m, buf, BLOCK), BLOCK);
    OW_ASSERT(memcmp(reference, buf, sizeof reference) == 0);
    ow_sound_pack_get_stats(pack, &stats);
    OW_ASSERT_EQ_U32(stats.fallback_count, 1u);
    ow_ogg_music_destroy(m);
    ow_sound_pack_destroy(pack);
    ow_vfs_unmount(vfs);
    OW_ASSERT_EQ_INT(OW_STREAM_RMDIR(root), 0);
}

int main(void)
{
    OW_RUN_TEST(test_the_same_in_pieces);
    OW_RUN_TEST(test_another_rate);
    OW_RUN_TEST(test_what_is_no_such_file);
    OW_RUN_TEST(test_beside_the_sounds);
    OW_RUN_TEST(test_stream_pack);
    OW_RUN_TEST(test_disc_pack);
    printf("phase3_audio_wav_stream: %d checks, %d failures\n", ow_test_checks, ow_test_failures);
    return ow_test_failures != 0;
}

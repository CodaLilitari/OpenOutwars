#include "ow_test.h"

#include "audio/ow_audio.h"
#include "audio/ow_gry_bank.h"
#include "audio/ow_msadpcm.h"
#include "audio/ow_ogg_music.h"
#include "audio/ow_sound_pack.h"
#include "vfs/ow_vfs.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#  define OW_TEST_MKDIR(p) _mkdir(p)
#else
#  include <sys/stat.h>
#  define OW_TEST_MKDIR(p) mkdir((p), 0755)
#endif

#ifndef OW_PI_D
#define OW_PI_D 3.14159265358979323846
#endif

static double compute_rms_i16(const int16_t *s, size_t n)
{
    double sum = 0.0;
    size_t i;
    if (!s || n == 0u) return 0.0;
    for (i = 0; i < n; ++i) {
        double v = (double)s[i] / 32768.0;
        sum += v * v;
    }
    return sqrt(sum / (double)n);
}

static double compute_rms_f32(const float *s, size_t n)
{
    double sum = 0.0;
    size_t i;
    if (!s || n == 0u) return 0.0;
    for (i = 0; i < n; ++i) {
        double v = (double)s[i];
        sum += v * v;
    }
    return sqrt(sum / (double)n);
}

static double compute_channel_rms_f32(const float *interleaved, uint32_t frames, uint32_t ch)
{
    double sum = 0.0;
    uint32_t i;
    if (!interleaved || frames == 0u) return 0.0;
    for (i = 0; i < frames; ++i) {
        double v = (double)interleaved[i * 2u + ch];
        sum += v * v;
    }
    return sqrt(sum / (double)frames);
}

static void wr_u16le(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void wr_u32le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

/* Build a minimal synthetic .gry bank in memory with 1 SFX and 1 PCM16 wave. */
static uint8_t *build_synthetic_gry(uint16_t bank_id, uint32_t sample_rate,
                                    const int16_t *pcm, uint32_t frames,
                                    size_t *out_size)
{
    uint32_t data_bytes = frames * 2u;
    size_t total = 12u + 6u + 14u + 1u + 0x18u + 8u + data_bytes + 4u;
    uint8_t *buf = (uint8_t *)calloc(1u, total);
    size_t pos = 0u;
    uint32_t i;

    if (!buf) {
        return NULL;
    }
    /* Header (12 bytes) */
    wr_u32le(buf + 0, OW_GRY_MAGIC);
    wr_u16le(buf + 4, bank_id);
    wr_u16le(buf + 6, 1u); /* num_sfx */
    wr_u16le(buf + 8, 1u);
    wr_u16le(buf + 10, 1u); /* num_waves */
    pos = 12u;

    /* SFX 0 (6 bytes) */
    wr_u16le(buf + pos + 0, 32767u); /* base_vol */
    wr_u16le(buf + pos + 2, 0u);
    wr_u16le(buf + pos + 4, 1u);     /* num_subs */
    pos += 6u;

    /* Sub 0 (14 bytes) */
    wr_u16le(buf + pos + 0, 0u);     /* wave_idx */
    wr_u16le(buf + pos + 2, 32767u); /* entry_scale */
    wr_u16le(buf + pos + 6, 60u);
    wr_u16le(buf + pos + 12, 0u);    /* one-shot */
    pos += 14u;

    /* 1-byte separator */
    buf[pos++] = 0x00u;

    /* Wave 0: 8-byte meta + 16-byte WAVEFORMAT (PCM16 mono) */
    pos += 8u;
    wr_u16le(buf + pos + 0, 1u); /* PCM */
    wr_u16le(buf + pos + 2, 1u); /* mono */
    wr_u32le(buf + pos + 4, sample_rate);
    wr_u32le(buf + pos + 8, sample_rate * 2u);
    wr_u16le(buf + pos + 12, 2u);
    wr_u16le(buf + pos + 14, 16u);
    pos += 16u;

    /* 8-byte data header */
    wr_u32le(buf + pos + 0, 0u);
    wr_u32le(buf + pos + 4, data_bytes);
    pos += 8u;

    for (i = 0; i < frames; ++i) {
        wr_u16le(buf + pos + (size_t)i * 2u, (uint16_t)pcm[i]);
    }
    pos += data_bytes;

    /* 4-byte footer */
    wr_u32le(buf + pos, OW_GRY_FOOTER);
    pos += 4u;

    *out_size = pos;
    return buf;
}

static const char *get_temp_root(void)
{
    const char *env = getenv("OW_TEST_TEMP_DIR");
    return (env && *env) ? env : "/tmp/ow_test_3c";
}

static void test_synthetic_wav_gry_pack_and_3d_mix(void)
{
    const char *tmp_root = get_temp_root();
    char dump_dir[512];
    char pack_dir[512];
    char wav_dump[640];
    char csv_path[640];
    char rep_wav[640];
    int16_t orig_sine[2205];  /* 100 ms @ 22050 Hz, amp ~0.25 */
    int16_t orig_voice[2205]; /* 100 ms @ 22050 Hz, different freq */
    int16_t rep_sine[4800];   /* 100 ms @ 48000 Hz, amp ~0.85 */
    uint8_t *gry_bytes = NULL;
    size_t gry_size = 0u;
    char sfx_sha[OW_SHA256_HEX_SIZE];
    char voice_sha[OW_SHA256_HEX_SIZE];
    ow_audio_config cfg;
    ow_audio_ctx *ctx = NULL;
    ow_pcm16 voice_pcm;
    uint32_t i;

    (void)OW_TEST_MKDIR(tmp_root);
    snprintf(dump_dir, sizeof(dump_dir), "%s/synth_dump", tmp_root);
    snprintf(pack_dir, sizeof(pack_dir), "%s/synth_pack", tmp_root);
    (void)OW_TEST_MKDIR(dump_dir);
    (void)OW_TEST_MKDIR(pack_dir);

    for (i = 0; i < 2205u; ++i) {
        orig_sine[i]  = (int16_t)(8192.0 * sin(2.0 * OW_PI_D * 440.0 * (double)i / 22050.0));
        orig_voice[i] = (int16_t)(6000.0 * sin(2.0 * OW_PI_D * 660.0 * (double)i / 22050.0));
    }
    for (i = 0; i < 4800u; ++i) {
        rep_sine[i] = (int16_t)(27852.0 * sin(2.0 * OW_PI_D * 880.0 * (double)i / 48000.0));
    }

    ow_sound_pack_hash_pcm16(22050u, 1u, orig_sine, 2205u, sfx_sha);
    ow_sound_pack_hash_pcm16(22050u, 1u, orig_voice, 2205u, voice_sha);
    OW_ASSERT(strcmp(sfx_sha, voice_sha) != 0);

    gry_bytes = build_synthetic_gry(7u, 22050u, orig_sine, 2205u, &gry_size);
    OW_ASSERT(gry_bytes != NULL);

    /* Phase 1: Dump original sounds & test 3D stereo panning under SDL_AUDIODRIVER=dummy */
    ow_audio_config_defaults(&cfg);
    cfg.sfx_dump_dir = dump_dir;
    cfg.open_device  = 1;
    cfg.start_paused = 1; /* Keep callback paused so mix_frames is 100% deterministic */
    OW_ASSERT_EQ_INT(ow_audio_create(&ctx, &cfg), 0);
    ow_audio_set_device_paused(ctx, 1); /* it is there, but it does not take the sounds away */
    OW_ASSERT_EQ_INT(ow_audio_device_is_open(ctx), 1);

    OW_ASSERT_EQ_INT(ow_audio_load_gry_bank_memory(ctx, 0u, gry_bytes, gry_size, "synth.gry"), 0);
    {
        const ow_gry_bank *b = ow_audio_get_gry_bank(ctx, 0u);
        const ow_sound_buffer *wb = ow_audio_get_gry_wave_buffer(ctx, 0u, 0u);
        OW_ASSERT(b != NULL && wb != NULL);
        OW_ASSERT_STREQ(b->waves[0].sha256, sfx_sha);
        OW_ASSERT_STREQ(wb->sha256, sfx_sha);
        OW_ASSERT_EQ_U32(wb->is_replaced, 0u);
        OW_ASSERT_EQ_U32(wb->sample_rate, OW_AUDIO_MIX_RATE);
        /* 2205 frames @ 22050 Hz -> twice as many */
        OW_ASSERT(wb->frame_count >= 4400u && wb->frame_count <= 4420u);
    }

    /* Verify dump WAV + manifest.csv exist and decode identically */
    snprintf(wav_dump, sizeof(wav_dump), "%s/%s.wav", dump_dir, sfx_sha);
    snprintf(csv_path, sizeof(csv_path), "%s/manifest.csv", dump_dir);
    {
        ow_pcm16 dumped;
        char dumped_sha[OW_SHA256_HEX_SIZE];
        FILE *fp = fopen(csv_path, "rb");
        OW_ASSERT(fp != NULL);
        if (fp) {
            char line[256];
            int found = 0;
            while (fgets(line, (int)sizeof(line), fp)) {
                if (strstr(line, sfx_sha) != NULL) {
                    found = 1;
                }
            }
            fclose(fp);
            OW_ASSERT_EQ_INT(found, 1);
        }
        OW_ASSERT_EQ_INT(ow_wav_decode_file_pcm16(wav_dump, &dumped), 0);
        ow_pcm16_sha256_hex(&dumped, dumped_sha);
        OW_ASSERT_STREQ(dumped_sha, sfx_sha);
        ow_pcm16_free(&dumped);
    }

    /* 3D spatial mix check: the listener is at the origin and x goes to the right, so (2400,0,0) = hard right! */
    {
        ow_p3_listener lis;
        ow_p3_sound_packet pkt;
        float mix_orig[2048 * 2];
        double rms_l, rms_r;

        memset(&lis, 0, sizeof(lis));
        lis.basis[0] = 4096; lis.basis[4] = 4096; lis.basis[8] = 4096;
        lis.master_vol = 65534;
        ow_audio_refresh_listener(ctx, &lis);

        memset(&pkt, 0, sizeof(pkt));
        pkt.bank_sfx_id = 7; /* bank_id=7, sfx=0 */
        pkt.key         = 1;
        pkt.logical_ch  = 0;
        pkt.vol_pct     = -1;
        pkt.min_dist    = 1000;
        pkt.max_dist    = 5000;
        pkt.has_pos     = 1;
        pkt.pos[0]      = 2400;
        OW_ASSERT_EQ_INT(ow_audio_start_packet(ctx, &pkt), 1);

        ow_audio_mix_frames(ctx, mix_orig, 2048u);
        rms_l = compute_channel_rms_f32(mix_orig, 2048u, 0u);
        rms_r = compute_channel_rms_f32(mix_orig, 2048u, 1u);
        OW_ASSERT(rms_r > 0.10);
        OW_ASSERT(fabs(rms_l / rms_r - 0.86) < 0.05); /* through the filter, for a tone like this */

        /* Dynamic update_packet: move source to (-2400, 0, 0) = hard left, where it is after 1,456 frames */
        pkt.pos[0] = -2400;
        ow_audio_update_packet(ctx, &pkt);
        {
            float mix_left[1456 * 2];
            double ll, lr;
            ow_audio_mix_frames(ctx, mix_left, 1456u);
            ow_audio_mix_frames(ctx, mix_left, 600u);
            ll = compute_channel_rms_f32(mix_left, 600u, 0u);
            lr = compute_channel_rms_f32(mix_left, 600u, 1u);
            OW_ASSERT(ll > 0.10);
            OW_ASSERT(fabs(lr / ll - 0.79) < 0.05);
        }
        /* stop_packet frees the physical channel cleanly */
        ow_audio_stop_packet(ctx, &pkt);
        OW_ASSERT_EQ_INT(ow_audio_available_channels(ctx), 20);
        pkt.pos[0] = 2400;

        ow_audio_destroy(ctx);
        ctx = NULL;

        /* Phase 2: Drop a 48 kHz loud replacement WAV for sfx_sha ONLY; leave voice_sha unreplaced */
        snprintf(rep_wav, sizeof(rep_wav), "%s/%s.wav", pack_dir, sfx_sha);
        OW_ASSERT_EQ_INT(ow_wav_write_pcm16_file(rep_wav, 48000u, 1u, rep_sine, 4800u), 0);

        ow_audio_config_defaults(&cfg);
        cfg.sfx_pack_dir = pack_dir;
        cfg.open_device  = 1;
        cfg.start_paused = 1;
        OW_ASSERT_EQ_INT(ow_audio_create(&ctx, &cfg), 0);
        ow_audio_set_device_paused(ctx, 1);

        OW_ASSERT_EQ_INT(ow_audio_load_gry_bank_memory(ctx, 0u, gry_bytes, gry_size, "synth.gry"), 0);
        OW_ASSERT_EQ_U32(ow_audio_get_gry_wave_buffer(ctx, 0u, 0u)->is_replaced, 1u);

        memset(&voice_pcm, 0, sizeof(voice_pcm));
        voice_pcm.sample_rate     = 22050u;
        voice_pcm.channels        = 1u;
        voice_pcm.bits_per_sample = 16u;
        voice_pcm.frame_count     = 2205u;
        voice_pcm.samples         = orig_voice;
        OW_ASSERT(ow_audio_voice_load_pcm16(ctx, &voice_pcm, "synth_voice", 42) >= 0);
        OW_ASSERT_EQ_U32(ow_audio_get_voice_buffer(ctx, 42)->is_replaced, 0u);

        {
            ow_sound_pack_stats st;
            float mix_rep[2048 * 2];
            double rms_r_rep;

            ow_audio_get_pack_stats(ctx, &st);
            OW_ASSERT_EQ_U32(st.replaced_count, 1u);
            OW_ASSERT_EQ_U32(st.fallback_count, 1u);

            ow_audio_refresh_listener(ctx, &lis);
            OW_ASSERT_EQ_INT(ow_audio_start_packet(ctx, &pkt), 1);
            ow_audio_mix_frames(ctx, mix_rep, 2048u);
            rms_r_rep = compute_channel_rms_f32(mix_rep, 2048u, 1u);
            /* Replacement amplitude (0.85) is >3x louder than original (0.25)! */
            OW_ASSERT(rms_r_rep > rms_r * 2.5);

            /* Fallback voice plays cleanly with non-zero energy */
            ow_audio_flush_channels(ctx, -1);
            OW_ASSERT_EQ_INT(ow_audio_voice_play(ctx, 42), 0);
            OW_ASSERT_EQ_INT(ow_audio_voice_is_done(ctx), 0);
            ow_audio_mix_frames(ctx, mix_rep, 2048u);
            OW_ASSERT(compute_rms_f32(mix_rep, 2048u * 2u) > 0.05);
        }

        ow_audio_destroy(ctx);
    }

    free(gry_bytes);
    (void)remove(wav_dump);
    (void)remove(csv_path);
    (void)remove(rep_wav);
}

static void test_real_gog_gry_msadpcm_ogg_and_hd_pack(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    const char *tmp_root = get_temp_root();
    ow_vfs *vfs = NULL;
    char dump_dir[512];
    char pack_dir[512];
    char j1_sha[OW_SHA256_HEX_SIZE];
    char jet_sha[OW_SHA256_HEX_SIZE];
    char dumped_j1_wav[640];
    char dumped_jet_wav[640];
    char manifest_csv[640];
    char rep_j1_wav[640];

    if (!game_dir || !*game_dir) {
        printf("SKIP test_real_gog_gry_msadpcm_ogg_and_hd_pack (OW_TEST_GAME_DIR not set)\n");
        return;
    }

    OW_ASSERT_EQ_INT(ow_vfs_mount(&vfs, game_dir, NULL), OW_VFS_OK);

    /* 1. Parse real gry/oc.gry (common bank), gry/j1.gry, and gry/o5.gry (PCM) */
    {
        ow_gry_bank oc, j1, o5;
        uint32_t i;

        OW_ASSERT_EQ_INT(ow_gry_bank_load_vfs(vfs, "GRY\\OC.GRY", &oc), 0);
        OW_ASSERT_EQ_U32(oc.bank_id, 0u);
        OW_ASSERT_EQ_U32(oc.num_sfx, 131u);
        OW_ASSERT_EQ_U32(oc.num_waves, 132u);
        for (i = 0; i < oc.num_waves; ++i) {
            OW_ASSERT(oc.waves[i].pcm.frame_count > 0u);
            OW_ASSERT(oc.waves[i].sha256[0] != '\0');
        }
        OW_ASSERT(compute_rms_i16(oc.waves[0].pcm.samples, oc.waves[0].pcm.frame_count) > 0.001);
        ow_gry_bank_free(&oc);

        OW_ASSERT_EQ_INT(ow_gry_bank_load_vfs(vfs, "gry/j1.gry", &j1), 0);
        OW_ASSERT_EQ_U32(j1.bank_id, 25u);
        OW_ASSERT_EQ_U32(j1.num_sfx, 1u);
        OW_ASSERT_EQ_U32(j1.num_waves, 1u);
        OW_ASSERT_EQ_U32(j1.waves[0].pcm.sample_rate, 22050u);
        OW_ASSERT_EQ_U32(j1.waves[0].pcm.channels, 1u);
        OW_ASSERT(j1.waves[0].pcm.frame_count > 7000u);
        OW_ASSERT(compute_rms_i16(j1.waves[0].pcm.samples, j1.waves[0].pcm.frame_count) > 0.01);
        memcpy(j1_sha, j1.waves[0].sha256, OW_SHA256_HEX_SIZE);
        ow_gry_bank_free(&j1);

        OW_ASSERT_EQ_INT(ow_gry_bank_load_vfs(vfs, "GRY\\O5.GRY", &o5), 0);
        OW_ASSERT_EQ_U32(o5.bank_id, 7u);
        OW_ASSERT_EQ_U32(o5.num_waves, 1u);
        OW_ASSERT_EQ_U32(o5.waves[0].format.format_tag, 1u); /* PCM */
        OW_ASSERT(o5.waves[0].pcm.frame_count > 10000u);
        ow_gry_bank_free(&o5);
    }

    /* 2. Decode real MS-ADPCM voices/jet/JetMik.WAV (mono) + music/a02.wav (stereo) */
    {
        uint8_t *raw = NULL;
        size_t sz = 0u;
        ow_pcm16 jet, stereo;

        OW_ASSERT_EQ_INT(ow_vfs_read_all(vfs, "VOICES\\JET\\jetmik.wav", &raw, &sz), OW_VFS_OK);
        OW_ASSERT_EQ_INT(ow_wav_decode_memory_pcm16(raw, sz, &jet), 0);
        ow_vfs_free(raw);
        OW_ASSERT_EQ_U32(jet.sample_rate, 22050u);
        OW_ASSERT_EQ_U32(jet.channels, 1u);
        OW_ASSERT_EQ_U32(jet.frame_count, 30428u);
        OW_ASSERT(compute_rms_i16(jet.samples, jet.frame_count) > 0.02);
        ow_pcm16_sha256_hex(&jet, jet_sha);
        ow_pcm16_free(&jet);

        /* Stereo MS-ADPCM music WAV check (music/AM2_2L.wav) */
        OW_ASSERT_EQ_INT(ow_vfs_read_all(vfs, "MUSIC\\am2_2l.wav", &raw, &sz), OW_VFS_OK);
        OW_ASSERT_EQ_INT(ow_wav_decode_memory_pcm16(raw, sz, &stereo), 0);
        ow_vfs_free(raw);
        OW_ASSERT_EQ_U32(stereo.channels, 2u);
        OW_ASSERT_EQ_U32(stereo.sample_rate, 22050u);
        OW_ASSERT(stereo.frame_count > 1000000u);
        OW_ASSERT(compute_rms_i16(stereo.samples,
                                  (size_t)stereo.frame_count * 2u) > 0.01);
        ow_pcm16_free(&stereo);
    }

    /* 3. Stream real music/Track02.ogg via ow_ogg_music + ow_cd_audio_command */
    {
        ow_ogg_music *m = NULL;
        float buf[4096 * 2];
        uint32_t got;
        double rms = 0.0;
        int iter;

        OW_ASSERT_EQ_INT(ow_ogg_music_create(&m, vfs, NULL, 48000u), 0);
        OW_ASSERT_EQ_INT(ow_ogg_music_command(m, OW_CD_CMD_OPEN, 0), 0);
        OW_ASSERT_EQ_INT(ow_ogg_music_available_track_count(m), 30);
        OW_ASSERT_EQ_INT(ow_ogg_music_command(m, OW_CD_CMD_PLAY_TRACK, 2), 0);
        OW_ASSERT_EQ_INT(ow_ogg_music_command(m, OW_CD_CMD_STATUS, 0), OW_CD_STATUS_PLAYING);

        /* Skip potential brief intro silence and measure non-zero OGG PCM energy */
        for (iter = 0; iter < 20; ++iter) {
            got = ow_ogg_music_read_f32_stereo(m, buf, 4096u);
            OW_ASSERT_EQ_U32(got, 4096u);
            rms = compute_rms_f32(buf, got * 2u);
            if (rms > 0.005) {
                break;
            }
        }
        OW_ASSERT(rms > 0.005);

        /* Pause -> 0 frames, Resume -> audio resumes, Stop -> STOPPED */
        OW_ASSERT_EQ_INT(ow_ogg_music_command(m, OW_CD_CMD_PAUSE, 0), 0);
        OW_ASSERT_EQ_INT(ow_ogg_music_command(m, OW_CD_CMD_STATUS, 0), OW_CD_STATUS_PAUSED);
        OW_ASSERT_EQ_U32(ow_ogg_music_read_f32_stereo(m, buf, 512u), 0u);

        OW_ASSERT_EQ_INT(ow_ogg_music_command(m, OW_CD_CMD_RESUME, 0), 0);
        OW_ASSERT_EQ_U32(ow_ogg_music_read_f32_stereo(m, buf, 512u), 512u);

        OW_ASSERT_EQ_INT(ow_ogg_music_command(m, OW_CD_CMD_STOP, 0), 0);
        OW_ASSERT_EQ_INT(ow_ogg_music_command(m, OW_CD_CMD_STATUS, 0), OW_CD_STATUS_STOPPED);

        /* From a place in the track on, and for so long: the same as when it comes there by itself */
        {
            enum { SECOND = 48000, FROM = 5 * SECOND, LONG = SECOND / 2 };
            float *whole = (float *)calloc(2u * (FROM + 2u * LONG), sizeof *whole);
            float *part  = (float *)calloc(2u * 2u * LONG, sizeof *part);
            int k, n;
            OW_ASSERT(whole != NULL && part != NULL);
            OW_ASSERT_EQ_INT(ow_ogg_music_play_from(m, 2, 0u, 0u), 0);
            for (n = 0; n < FROM + 2 * LONG; n += (int)got) {
                got = ow_ogg_music_read_f32_stereo(m, whole + 2 * n, (uint32_t)(FROM + 2 * LONG - n > 4096 ? 4096 : FROM + 2 * LONG - n));
                if (got == 0u) break;
            }
            OW_ASSERT_EQ_INT(n, FROM + 2 * LONG);
            for (iter = 0; iter < 2; ++iter) { /* half a second of it, or all that is left */
                float off = 0.0f;
                OW_ASSERT_EQ_INT(ow_ogg_music_play_from(m, 2, 5u * 75u, iter == 0 ? 37u : 0u), 0);
                for (n = 0; n < 2 * LONG; n += (int)got) {
                    got = ow_ogg_music_read_f32_stereo(m, part + 2 * n, (uint32_t)(2 * LONG - n > 1000 ? 1000 : 2 * LONG - n));
                    if (got == 0u) break;
                }
                if (iter == 0) {
                    OW_ASSERT(n > 37 * SECOND / 75 - 100 && n < 37 * SECOND / 75 + 100);
                    OW_ASSERT_EQ_INT(ow_ogg_music_command(m, OW_CD_CMD_STATUS, 0), OW_CD_STATUS_STOPPED);
                    OW_ASSERT_EQ_INT(ow_ogg_music_play_track(m, 2, 0), 0); /* a whole track has no end before its own */
                    OW_ASSERT_EQ_U32(ow_ogg_music_read_f32_stereo(m, buf, 512u), 512u);
                } else {
                    OW_ASSERT_EQ_INT(n, 2 * LONG);
                }
                for (k = 2 * 200; k < 2 * (n - 200); ++k) off = fmaxf(off, fabsf(part[k] - whole[2 * FROM + k]));
                OW_ASSERT(compute_rms_f32(part, (size_t)(2 * n)) > 0.005);
                OW_ASSERT(off < 1e-3f);
            }
            OW_ASSERT_EQ_INT(ow_ogg_music_play_from(m, 99, 0u, 0u), -1);
            /* No disc any more: what has played ends, and nothing else begins. */
            OW_ASSERT_EQ_INT(ow_ogg_music_play_from(m, 2, 0u, 0u), 0);
            ow_ogg_music_set_vfs(m, NULL);
            OW_ASSERT_EQ_INT(ow_ogg_music_command(m, OW_CD_CMD_STATUS, 0), OW_CD_STATUS_CLOSED);
            OW_ASSERT_EQ_U32(ow_ogg_music_read_f32_stereo(m, buf, 512u), 0u);
            OW_ASSERT_EQ_INT(ow_ogg_music_play_from(m, 2, 0u, 0u), -1);
            OW_ASSERT_EQ_INT(ow_ogg_music_available_track_count(m), 0);
            ow_ogg_music_set_vfs(m, vfs);
            OW_ASSERT_EQ_INT(ow_ogg_music_play_from(m, 2, 0u, 0u), 0);
            OW_ASSERT_EQ_INT(ow_ogg_music_available_track_count(m), 30);
            OW_ASSERT_EQ_U32(ow_ogg_music_read_f32_stereo(m, buf, 512u), 512u);
            free(whole);
            free(part);
        }

        ow_ogg_music_destroy(m);
    }

    /* 4. End-to-end HD sound pack dump + 48 kHz swap + resampled mix + silent fallback */
    (void)OW_TEST_MKDIR(tmp_root);
    snprintf(dump_dir, sizeof(dump_dir), "%s/gog_dump", tmp_root);
    snprintf(pack_dir, sizeof(pack_dir), "%s/gog_pack", tmp_root);
    (void)OW_TEST_MKDIR(dump_dir);
    (void)OW_TEST_MKDIR(pack_dir);

    {
        ow_audio_config cfg;
        ow_audio_ctx *ctx = NULL;
        ow_p3_listener lis;
        ow_p3_sound_packet pkt;
        float orig_mix[4096 * 2];
        float rep_mix[4096 * 2];
        double diff_sum = 0.0;
        uint32_t i;

        memset(&lis, 0, sizeof(lis));
        lis.basis[0] = 4096; lis.basis[4] = 4096; lis.basis[8] = 4096;
        lis.master_vol = 65534;

        memset(&pkt, 0, sizeof(pkt));
        pkt.bank_sfx_id = 25; /* j1.gry bank_id=25, sfx=0 */
        pkt.key         = 1;
        pkt.logical_ch  = 0;
        pkt.vol_pct     = -1;
        pkt.min_dist    = 1000;
        pkt.max_dist    = 5000;
        pkt.flags       = OW_QMIX_FLAG_NON_POSITIONAL;

        /* Run 1: dump mode */
        ow_audio_config_defaults(&cfg);
        cfg.vfs          = vfs;
        cfg.sfx_dump_dir = dump_dir;
        cfg.open_device  = 1;
        cfg.start_paused = 1;
        OW_ASSERT_EQ_INT(ow_audio_create(&ctx, &cfg), 0);
        ow_audio_set_device_paused(ctx, 1);
        OW_ASSERT_EQ_INT(ow_audio_load_gry_bank(ctx, 1u, "gry/j1.gry"), 0);
        OW_ASSERT(ow_audio_voice_load(ctx, "voices/jet/JetMik.WAV", 10) >= 0);

        ow_audio_refresh_listener(ctx, &lis);
        OW_ASSERT_EQ_INT(ow_audio_start_packet(ctx, &pkt), 1);
        ow_audio_mix_frames(ctx, orig_mix, 4096u);
        OW_ASSERT(compute_rms_f32(orig_mix, 4096u * 2u) > 0.005);
        ow_audio_destroy(ctx);
        ctx = NULL;

        /* Confirm dumped files + manifest.csv */
        snprintf(dumped_j1_wav,  sizeof(dumped_j1_wav),  "%s/%s.wav", dump_dir, j1_sha);
        snprintf(dumped_jet_wav, sizeof(dumped_jet_wav), "%s/%s.wav", dump_dir, jet_sha);
        snprintf(manifest_csv,   sizeof(manifest_csv),   "%s/manifest.csv", dump_dir);
        {
            FILE *f1 = fopen(dumped_j1_wav, "rb");
            FILE *f2 = fopen(dumped_jet_wav, "rb");
            FILE *fm = fopen(manifest_csv, "rb");
            OW_ASSERT(f1 != NULL);
            OW_ASSERT(f2 != NULL);
            OW_ASSERT(fm != NULL);
            if (f1) fclose(f1);
            if (f2) fclose(f2);
            if (fm) fclose(fm);
        }

        /* Write synthetic 48 kHz loud replacement WAV for j1_sha ONLY */
        {
            int16_t rep_tone[8192];
            for (i = 0; i < 8192u; ++i) {
                rep_tone[i] = (int16_t)(28000.0 * sin(2.0 * OW_PI_D * 1000.0 * (double)i / 48000.0));
            }
            snprintf(rep_j1_wav, sizeof(rep_j1_wav), "%s/%s.wav", pack_dir, j1_sha);
            OW_ASSERT_EQ_INT(ow_wav_write_pcm16_file(rep_j1_wav, 48000u, 1u, rep_tone, 8192u), 0);
        }

        /* Run 2: replace mode -> j1 replaced at 48 kHz, JetMik silently falls back to original */
        ow_audio_config_defaults(&cfg);
        cfg.vfs          = vfs;
        cfg.sfx_pack_dir = pack_dir;
        cfg.open_device  = 1;
        cfg.start_paused = 1;
        OW_ASSERT_EQ_INT(ow_audio_create(&ctx, &cfg), 0);
        ow_audio_set_device_paused(ctx, 1);
        OW_ASSERT_EQ_INT(ow_audio_load_gry_bank(ctx, 1u, "gry/j1.gry"), 0);
        OW_ASSERT(ow_audio_voice_load(ctx, "voices/jet/JetMik.WAV", 10) >= 0);

        OW_ASSERT_EQ_U32(ow_audio_get_gry_wave_buffer(ctx, 1u, 0u)->is_replaced, 1u);
        OW_ASSERT_EQ_U32(ow_audio_get_voice_buffer(ctx, 10)->is_replaced, 0u);
        {
            ow_sound_pack_stats st;
            ow_audio_get_pack_stats(ctx, &st);
            OW_ASSERT_EQ_U32(st.replaced_count, 1u);
            OW_ASSERT_EQ_U32(st.fallback_count, 1u);
        }

        ow_audio_refresh_listener(ctx, &lis);
        OW_ASSERT_EQ_INT(ow_audio_start_packet(ctx, &pkt), 1);
        ow_audio_mix_frames(ctx, rep_mix, 4096u);
        OW_ASSERT(compute_rms_f32(rep_mix, 4096u * 2u) > 0.30);

        for (i = 0; i < 4096u * 2u; ++i) {
            double d = (double)rep_mix[i] - (double)orig_mix[i];
            diff_sum += d * d;
        }
        OW_ASSERT(sqrt(diff_sum / (4096.0 * 2.0)) > 0.25);

        /* Verify unreplaced JetMik.WAV fallback plays cleanly in mixer */
        ow_audio_flush_channels(ctx, -1);
        OW_ASSERT_EQ_INT(ow_audio_voice_play(ctx, 10), 0);
        ow_audio_mix_frames(ctx, rep_mix, 4096u);
        OW_ASSERT(compute_rms_f32(rep_mix, 4096u * 2u) > 0.01);

        ow_audio_destroy(ctx);
    }

    ow_vfs_unmount(vfs);
    (void)remove(dumped_j1_wav);
    (void)remove(dumped_jet_wav);
    (void)remove(manifest_csv);
    (void)remove(rep_j1_wav);
}

static void test_wav_formats_8_24_f32_and_audio_abi(void)
{
    /* Build 8-bit PCM (11025 Hz), 24-bit PCM (96000 Hz), and 32-bit IEEE float (44100 Hz)
     * WAV payloads in memory and verify decoding + SDL_AudioStream resampling to 48 kHz. */
    uint8_t wav8[44 + 256];
    uint8_t wav24[44 + 256 * 3];
    uint8_t wavf32[44 + 256 * 4];
    ow_pcm16 p8;
    ow_pcmf32 p24, pf32;
    float *resamp = NULL;
    uint32_t resamp_frames = 0u;
    uint32_t i;

    /* 8-bit unsigned PCM mono 11025 Hz */
    memcpy(wav8 + 0, "RIFF", 4u); wr_u32le(wav8 + 4, 36u + 256u);
    memcpy(wav8 + 8, "WAVEfmt ", 8u); wr_u32le(wav8 + 16, 16u);
    wr_u16le(wav8 + 20, 1u); wr_u16le(wav8 + 22, 1u);
    wr_u32le(wav8 + 24, 11025u); wr_u32le(wav8 + 28, 11025u);
    wr_u16le(wav8 + 32, 1u); wr_u16le(wav8 + 34, 8u);
    memcpy(wav8 + 36, "data", 4u); wr_u32le(wav8 + 40, 256u);
    for (i = 0; i < 256u; ++i) {
        wav8[44u + i] = (uint8_t)(128 + (int)(100.0 * sin(2.0 * OW_PI_D * (double)i / 32.0)));
    }
    OW_ASSERT_EQ_INT(ow_wav_decode_memory_pcm16(wav8, sizeof(wav8), &p8), 0);
    OW_ASSERT_EQ_U32(p8.sample_rate, 11025u);
    OW_ASSERT_EQ_U32(p8.frame_count, 256u);
    OW_ASSERT(compute_rms_i16(p8.samples, p8.frame_count) > 0.4);
    ow_pcm16_free(&p8);

    /* 24-bit signed PCM mono 96000 Hz */
    memcpy(wav24 + 0, "RIFF", 4u); wr_u32le(wav24 + 4, 36u + 256u * 3u);
    memcpy(wav24 + 8, "WAVEfmt ", 8u); wr_u32le(wav24 + 16, 16u);
    wr_u16le(wav24 + 20, 1u); wr_u16le(wav24 + 22, 1u);
    wr_u32le(wav24 + 24, 96000u); wr_u32le(wav24 + 28, 96000u * 3u);
    wr_u16le(wav24 + 32, 3u); wr_u16le(wav24 + 34, 24u);
    memcpy(wav24 + 36, "data", 4u); wr_u32le(wav24 + 40, 256u * 3u);
    for (i = 0; i < 256u; ++i) {
        int32_t s = (int32_t)(4000000.0 * sin(2.0 * OW_PI_D * (double)i / 32.0));
        wav24[44u + i * 3u + 0u] = (uint8_t)(s & 0xFF);
        wav24[44u + i * 3u + 1u] = (uint8_t)((s >> 8) & 0xFF);
        wav24[44u + i * 3u + 2u] = (uint8_t)((s >> 16) & 0xFF);
    }
    OW_ASSERT_EQ_INT(ow_wav_decode_memory_f32(wav24, sizeof(wav24), &p24), 0);
    OW_ASSERT_EQ_U32(p24.sample_rate, 96000u);
    OW_ASSERT_EQ_U32(p24.frame_count, 256u);
    OW_ASSERT_EQ_INT(ow_audio_resample_f32(p24.samples, p24.frame_count,
                                           96000u, 1u, 48000u, 2u,
                                           &resamp, &resamp_frames), 0);
    OW_ASSERT(resamp_frames >= 120u && resamp_frames <= 140u);
    OW_ASSERT(compute_rms_f32(resamp, (size_t)resamp_frames * 2u) > 0.2);
    free(resamp);
    ow_pcmf32_free(&p24);

    /* 32-bit IEEE float mono 44100 Hz */
    memcpy(wavf32 + 0, "RIFF", 4u); wr_u32le(wavf32 + 4, 36u + 256u * 4u);
    memcpy(wavf32 + 8, "WAVEfmt ", 8u); wr_u32le(wavf32 + 16, 16u);
    wr_u16le(wavf32 + 20, 3u); wr_u16le(wavf32 + 22, 1u);
    wr_u32le(wavf32 + 24, 44100u); wr_u32le(wavf32 + 28, 44100u * 4u);
    wr_u16le(wavf32 + 32, 4u); wr_u16le(wavf32 + 34, 32u);
    memcpy(wavf32 + 36, "data", 4u); wr_u32le(wavf32 + 40, 256u * 4u);
    for (i = 0; i < 256u; ++i) {
        float f = (float)(0.75 * sin(2.0 * OW_PI_D * (double)i / 32.0));
        uint32_t bits = 0u;
        memcpy(&bits, &f, sizeof(bits));
        wr_u32le(wavf32 + 44u + i * 4u, bits);
    }
    OW_ASSERT_EQ_INT(ow_wav_decode_memory_f32(wavf32, sizeof(wavf32), &pf32), 0);
    OW_ASSERT_EQ_U32(pf32.sample_rate, 44100u);
    OW_ASSERT(compute_rms_f32(pf32.samples, pf32.frame_count) > 0.45);
    ow_pcmf32_free(&pf32);

    /* Phase 3 Audio ABI singleton smoke test (unpaused SDL_AUDIODRIVER=dummy) */
    {
        ow_audio_config cfg;
        ow_p3_audio_api api;
        ow_audio_config_defaults(&cfg);
        cfg.open_device  = 1;
        cfg.start_paused = 0;
        ow_sdl3_audio_configure_singleton(&cfg);
        memset(&api, 0, sizeof(api));
        ow_sdl3_audio_fill_api(&api);
        OW_ASSERT(api.init != NULL && api.shutdown != NULL);
        OW_ASSERT_EQ_INT(api.init(), 0);
        OW_ASSERT_EQ_INT(api.voice_is_done(), 1);
        OW_ASSERT_EQ_INT(api.cd_command(OW_CD_CMD_OPEN, 0), 0);
        api.flush_channels(-1);
        api.shutdown();
    }
}

int main(void)
{
    OW_RUN_TEST(test_synthetic_wav_gry_pack_and_3d_mix);
    OW_RUN_TEST(test_wav_formats_8_24_f32_and_audio_abi);
    OW_RUN_TEST(test_real_gog_gry_msadpcm_ogg_and_hd_pack);
    OW_TEST_FINISH("phase3_audio_packs_ogg");
}

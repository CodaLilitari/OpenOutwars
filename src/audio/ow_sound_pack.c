#include "audio/ow_sound_pack.h"
#include "audio/ow_gry_bank.h"

#include <SDL3/SDL_audio.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#  define OW_MKDIR(p) _mkdir(p)
#else
#  include <sys/stat.h>
#  include <sys/types.h>
#  define OW_MKDIR(p) mkdir((p), 0755)
#endif

struct ow_sound_pack {
    char                dump_dir[512];
    char                pack_dir[512];
    uint32_t            target_sample_rate;
    int                 manifest_header_written;
    char              (*dumped_hashes)[OW_SHA256_HEX_SIZE];
    size_t              dumped_len;
    size_t              dumped_cap;
    ow_sound_pack_stats stats;
};

void ow_sound_buffer_free(ow_sound_buffer *buf)
{
    if (!buf) {
        return;
    }
    free(buf->samples);
    memset(buf, 0, sizeof(*buf));
}

void ow_sound_pack_hash_pcm16(uint32_t sample_rate, uint16_t channels,
                              const int16_t *samples, uint32_t frame_count,
                              char out_hex[OW_SHA256_HEX_SIZE])
{
    ow_pcm16 view;
    view.sample_rate     = sample_rate;
    view.channels        = channels;
    view.bits_per_sample = 16u;
    view.frame_count     = frame_count;
    view.samples         = (int16_t *)samples;
    ow_pcm16_sha256_hex(&view, out_hex);
}

int ow_audio_resample_f32(const float *src, uint32_t src_frames,
                          uint32_t src_rate, uint16_t src_channels,
                          uint32_t dst_rate, uint16_t dst_channels,
                          float **out_dst, uint32_t *out_dst_frames)
{
    SDL_AudioSpec src_spec;
    SDL_AudioSpec dst_spec;
    SDL_AudioStream *stream;
    int avail_bytes;
    int got_bytes;
    size_t out_frames;
    float *dst_buf;

    if (!out_dst || !out_dst_frames || src_rate == 0u || dst_rate == 0u ||
        (src_channels != 1u && src_channels != 2u) ||
        (dst_channels != 1u && dst_channels != 2u)) {
        return -1;
    }
    *out_dst = NULL;
    *out_dst_frames = 0u;

    if (src_frames == 0u) {
        dst_buf = (float *)calloc(1u, sizeof(float));
        if (!dst_buf) {
            return -1;
        }
        *out_dst = dst_buf;
        *out_dst_frames = 0u;
        return 0;
    }
    if (!src) {
        return -1;
    }

    /* Fast direct copy when rate & channel layout already match */
    if (src_rate == dst_rate && src_channels == dst_channels) {
        size_t n = (size_t)src_frames * (size_t)dst_channels;
        dst_buf = (float *)malloc(n * sizeof(float));
        if (!dst_buf) {
            return -1;
        }
        memcpy(dst_buf, src, n * sizeof(float));
        *out_dst = dst_buf;
        *out_dst_frames = src_frames;
        return 0;
    }

    src_spec.format   = SDL_AUDIO_F32;
    src_spec.channels = (int)src_channels;
    src_spec.freq     = (int)src_rate;

    dst_spec.format   = SDL_AUDIO_F32;
    dst_spec.channels = (int)dst_channels;
    dst_spec.freq     = (int)dst_rate;

    stream = SDL_CreateAudioStream(&src_spec, &dst_spec);
    if (!stream) {
        return -1;
    }

    if (!SDL_PutAudioStreamData(stream, src,
                                (int)((size_t)src_frames * (size_t)src_channels * sizeof(float)))) {
        SDL_DestroyAudioStream(stream);
        return -1;
    }
    if (!SDL_FlushAudioStream(stream)) {
        SDL_DestroyAudioStream(stream);
        return -1;
    }

    avail_bytes = SDL_GetAudioStreamAvailable(stream);
    if (avail_bytes < 0) {
        SDL_DestroyAudioStream(stream);
        return -1;
    }

    out_frames = (size_t)avail_bytes / ((size_t)dst_channels * sizeof(float));
    dst_buf = (float *)malloc((out_frames > 0u ? out_frames : 1u) *
                              (size_t)dst_channels * sizeof(float));
    if (!dst_buf) {
        SDL_DestroyAudioStream(stream);
        return -1;
    }

    if (out_frames > 0u) {
        int want_bytes = (int)(out_frames * (size_t)dst_channels * sizeof(float));
        got_bytes = SDL_GetAudioStreamData(stream, dst_buf, want_bytes);
        if (got_bytes < 0) {
            free(dst_buf);
            SDL_DestroyAudioStream(stream);
            return -1;
        }
        out_frames = (size_t)got_bytes / ((size_t)dst_channels * sizeof(float));
    }

    SDL_DestroyAudioStream(stream);
    *out_dst = dst_buf;
    *out_dst_frames = (uint32_t)out_frames;
    return 0;
}

static void ensure_dir_exists(const char *path)
{
    char tmp[512];
    size_t len, i;

    if (!path || !*path) {
        return;
    }
    len = strlen(path);
    if (len >= sizeof(tmp)) {
        return;
    }
    memcpy(tmp, path, len + 1u);
    for (i = 1u; i < len; ++i) {
        if (tmp[i] == '/' || tmp[i] == '\\') {
            char saved = tmp[i];
            tmp[i] = '\0';
            (void)OW_MKDIR(tmp);
            tmp[i] = saved;
        }
    }
    (void)OW_MKDIR(tmp);
}

int ow_sound_pack_create(ow_sound_pack **out_pack,
                         const char *dump_dir,
                         const char *pack_dir,
                         uint32_t target_sample_rate)
{
    ow_sound_pack *pack;

    if (!out_pack) {
        return -1;
    }
    *out_pack = NULL;

    pack = (ow_sound_pack *)calloc(1u, sizeof(*pack));
    if (!pack) {
        return -1;
    }
    pack->target_sample_rate = (target_sample_rate > 0u) ? target_sample_rate : 48000u;
    if (dump_dir && *dump_dir) {
        snprintf(pack->dump_dir, sizeof(pack->dump_dir), "%s", dump_dir);
        ensure_dir_exists(pack->dump_dir);
    }
    if (pack_dir && *pack_dir) {
        snprintf(pack->pack_dir, sizeof(pack->pack_dir), "%s", pack_dir);
    }

    *out_pack = pack;
    return 0;
}

void ow_sound_pack_destroy(ow_sound_pack *pack)
{
    if (!pack) {
        return;
    }
    free(pack->dumped_hashes);
    free(pack);
}

static int hash_already_dumped(const ow_sound_pack *pack, const char hex[OW_SHA256_HEX_SIZE])
{
    size_t i;
    for (i = 0; i < pack->dumped_len; ++i) {
        if (strcmp(pack->dumped_hashes[i], hex) == 0) {
            return 1;
        }
    }
    return 0;
}

static int record_dumped_hash(ow_sound_pack *pack, const char hex[OW_SHA256_HEX_SIZE])
{
    if (pack->dumped_len == pack->dumped_cap) {
        size_t new_cap = (pack->dumped_cap == 0u) ? 64u : (pack->dumped_cap * 2u);
        char (*next)[OW_SHA256_HEX_SIZE] =
            (char (*)[OW_SHA256_HEX_SIZE])realloc(pack->dumped_hashes,
                                                  new_cap * OW_SHA256_HEX_SIZE);
        if (!next) {
            return -1;
        }
        pack->dumped_hashes = next;
        pack->dumped_cap = new_cap;
    }
    memcpy(pack->dumped_hashes[pack->dumped_len], hex, OW_SHA256_HEX_SIZE);
    pack->dumped_len++;
    return 0;
}

static void maybe_dump_sound(ow_sound_pack *pack,
                             const ow_pcm16 *orig_pcm,
                             const char sha_hex[OW_SHA256_HEX_SIZE],
                             const char *origin_label)
{
    char wav_path[640];
    char csv_path[640];
    FILE *fp;
    int need_header = 0;

    if (!pack || pack->dump_dir[0] == '\0' || !orig_pcm) {
        return;
    }
    if (hash_already_dumped(pack, sha_hex)) {
        return;
    }

    snprintf(wav_path, sizeof(wav_path), "%s/%s.wav", pack->dump_dir, sha_hex);
    if (ow_wav_write_pcm16_file(wav_path, orig_pcm->sample_rate,
                                orig_pcm->channels, orig_pcm->samples,
                                orig_pcm->frame_count) != 0) {
        return;
    }

    snprintf(csv_path, sizeof(csv_path), "%s/manifest.csv", pack->dump_dir);
    if (!pack->manifest_header_written) {
        FILE *probe = fopen(csv_path, "rb");
        if (!probe) {
            need_header = 1;
        } else {
            long sz = 0;
            if (fseek(probe, 0, SEEK_END) == 0) {
                sz = ftell(probe);
            }
            if (sz <= 0) {
                need_header = 1;
            }
            fclose(probe);
        }
        pack->manifest_header_written = 1;
    }

    fp = fopen(csv_path, "ab");
    if (fp) {
        if (need_header) {
            fprintf(fp, "sha256,origin,sr,ch,frames\n");
        }
        fprintf(fp, "%s,%s,%u,%u,%u\n",
                sha_hex,
                (origin_label && *origin_label) ? origin_label : "unknown",
                (unsigned)orig_pcm->sample_rate,
                (unsigned)orig_pcm->channels,
                (unsigned)orig_pcm->frame_count);
        fclose(fp);
    }

    (void)record_dumped_hash(pack, sha_hex);
    pack->stats.dumped_count++;
}

int ow_sound_pack_resolve(ow_sound_pack *pack,
                          const ow_pcm16 *orig_pcm,
                          const char *origin_label,
                          uint16_t target_channels,
                          ow_sound_buffer *out_buf)
{
    char sha_hex[OW_SHA256_HEX_SIZE];
    uint32_t target_sr;

    if (!orig_pcm || !out_buf || (target_channels != 1u && target_channels != 2u)) {
        return -1;
    }
    memset(out_buf, 0, sizeof(*out_buf));

    target_sr = (pack && pack->target_sample_rate > 0u) ? pack->target_sample_rate : 48000u;
    ow_pcm16_sha256_hex(orig_pcm, sha_hex);
    memcpy(out_buf->sha256, sha_hex, OW_SHA256_HEX_SIZE);

    if (pack) {
        maybe_dump_sound(pack, orig_pcm, sha_hex, origin_label);
    }

    /* Try HD sound pack replacement WAV at ANY sample rate / bit depth */
    if (pack && pack->pack_dir[0] != '\0') {
        char rep_path[640];
        ow_pcmf32 rep_f32;
        snprintf(rep_path, sizeof(rep_path), "%s/%s.wav", pack->pack_dir, sha_hex);
        if (ow_wav_decode_file_f32(rep_path, &rep_f32) == 0) {
            float *resampled = NULL;
            uint32_t resampled_frames = 0u;
            int rc = ow_audio_resample_f32(rep_f32.samples, rep_f32.frame_count,
                                           rep_f32.sample_rate, rep_f32.channels,
                                           target_sr, target_channels,
                                           &resampled, &resampled_frames);
            ow_pcmf32_free(&rep_f32);
            if (rc == 0) {
                out_buf->sample_rate = target_sr;
                out_buf->channels    = target_channels;
                out_buf->is_replaced = 1u;
                out_buf->frame_count = resampled_frames;
                out_buf->samples     = resampled;
                pack->stats.replaced_count++;
                return 0;
            }
        }
        /* Silent fallback to original when replacement is missing or invalid */
        pack->stats.fallback_count++;
    }

    /* Convert original int16 PCM -> float32 and resample via SDL_AudioStream */
    {
        size_t total = (size_t)orig_pcm->frame_count * (size_t)orig_pcm->channels;
        float *orig_f32 = (float *)malloc((total > 0u ? total : 1u) * sizeof(float));
        float *resampled = NULL;
        uint32_t resampled_frames = 0u;
        size_t i;
        int rc;

        if (!orig_f32) {
            return -1;
        }
        for (i = 0; i < total; ++i) {
            orig_f32[i] = (float)orig_pcm->samples[i] / 32768.0f;
        }
        rc = ow_audio_resample_f32(orig_f32, orig_pcm->frame_count,
                                   orig_pcm->sample_rate, orig_pcm->channels,
                                   target_sr, target_channels,
                                   &resampled, &resampled_frames);
        free(orig_f32);
        if (rc != 0) {
            return -1;
        }

        out_buf->sample_rate = target_sr;
        out_buf->channels    = target_channels;
        out_buf->is_replaced = 0u;
        out_buf->frame_count = resampled_frames;
        out_buf->samples     = resampled;
        return 0;
    }
}

int ow_sound_pack_enabled(const ow_sound_pack *pack)
{
    return pack && pack->pack_dir[0] != '\0';
}

static uint32_t pack_u32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int read_matching_stream(ow_sound_pack *pack, const char *hash, uint32_t rate,
                                uint16_t channels, uint64_t frames, ow_pack_stream *out)
{
    char path[640];
    FILE *fp;
    long len;
    ow_wave_format fmt;
    uint8_t *bytes = NULL;
    const uint8_t *pcm;
    size_t size, pcm_size;
    uint32_t count;
    uint64_t want;

    if (!ow_sound_pack_enabled(pack)) return 0;
    snprintf(path, sizeof path, "%s/%s.wav", pack->pack_dir, hash);
    fp = fopen(path, "rb");
    if (!fp || fseek(fp, 0L, SEEK_END) != 0) goto fallback;
    len = ftell(fp);
    if (len < 44L || len > 128L * 1024L * 1024L || fseek(fp, 0L, SEEK_SET) != 0) goto fallback;
    size = (size_t)len;
    bytes = (uint8_t *)malloc(size);
    if (!bytes || fread(bytes, 1u, size, fp) != size) goto fallback;
    fclose(fp);
    fp = NULL;

    /* The retail reader tolerates cropped RIFF chunks. A replacement with
     * a truncated payload must never shorten a loop or a CD cue. */
    if (pack_u32le(bytes + 4) != size - 8u ||
        ow_wav_parse(bytes, size, &fmt, &pcm, &pcm_size) != 0 ||
        !pcm || pcm < bytes + 8 || !pcm_size || pack_u32le(pcm - 4) != pcm_size ||
        fmt.format_tag != 1u || fmt.bits_per_sample != 16u ||
        (channels != 1u && channels != 2u) || fmt.channels != channels ||
        fmt.sample_rate < 8000u || fmt.sample_rate > 192000u ||
        fmt.block_align != 2u * channels || pcm_size % fmt.block_align != 0u ||
        !rate || !frames || frames > UINT32_MAX) goto fallback;
    count = (uint32_t)(pcm_size / fmt.block_align);
    want = (frames * fmt.sample_rate + rate / 2u) / rate;
    if (count + 1u < want || count > want + 1u ||
        (fmt.fact_samples && fmt.fact_samples != count)) goto fallback;

    out->bytes = bytes;
    out->size = size;
    out->pcm = pcm;
    out->rate = fmt.sample_rate;
    out->channels = channels;
    out->frames = count;
    pack->stats.replaced_count++;
    return 1;

fallback:
    if (fp) fclose(fp);
    free(bytes);
    pack->stats.fallback_count++;
    return 0;
}

int ow_sound_pack_stream_wav(ow_sound_pack *pack, const uint8_t *wav, size_t size,
                             const char *origin, ow_pack_stream *out)
{
    char hash[OW_SHA256_HEX_SIZE];
    ow_pcm16 pcm;
    int found;
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!pack || (!ow_sound_pack_enabled(pack) && !pack->dump_dir[0]) ||
        ow_wav_decode_memory_pcm16(wav, size, &pcm) != 0) return 0;
    ow_pcm16_sha256_hex(&pcm, hash);
    maybe_dump_sound(pack, &pcm, hash, origin);
    found = read_matching_stream(pack, hash, pcm.sample_rate, pcm.channels, pcm.frame_count, out);
    ow_pcm16_free(&pcm);
    return found;
}

int ow_sound_pack_stream_cd(ow_sound_pack *pack, const uint8_t *ogg, size_t size,
                            uint32_t rate, uint16_t channels, uint64_t frames,
                            ow_pack_stream *out)
{
    char hash[OW_SHA256_HEX_SIZE];
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    if (!ogg || !size || !ow_sound_pack_enabled(pack)) return 0;
    ow_sha256_hex(ogg, size, hash);
    return read_matching_stream(pack, hash, rate, channels, frames, out);
}

void ow_sound_pack_get_stats(const ow_sound_pack *pack,
                             ow_sound_pack_stats *out_stats)
{
    if (!out_stats) {
        return;
    }
    if (!pack) {
        memset(out_stats, 0, sizeof(*out_stats));
        return;
    }
    *out_stats = pack->stats;
}

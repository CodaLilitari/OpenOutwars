#ifndef OW_SOUND_PACK_H
#define OW_SOUND_PACK_H

#include <stddef.h>
#include <stdint.h>

#include "audio/ow_msadpcm.h"
#include "renderer/ow_sha256.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Resampled float32 audio buffer at the active mixer rate. */
typedef struct ow_sound_buffer {
    uint32_t sample_rate; /* Target mixer rate (e.g. 48000) */
    uint16_t channels;    /* 1 (mono for 3D) or 2 (stereo for 2D/music) */
    uint16_t is_replaced; /* 1 if loaded from OW_SFX_PACK_DIR, 0 if original */
    uint32_t frame_count; /* Number of frames at sample_rate */
    float   *samples;     /* frame_count * channels float32 samples */
    char     sha256[OW_SHA256_HEX_SIZE];
} ow_sound_buffer;

typedef struct ow_sound_pack_stats {
    uint32_t dumped_count;
    uint32_t replaced_count;
    uint32_t fallback_count;
} ow_sound_pack_stats;

typedef struct ow_sound_pack ow_sound_pack;

void ow_sound_buffer_free(ow_sound_buffer *buf);

/* Compute canonical content SHA-256 over {u32 sr LE, u16 ch LE, u16 bits=16 LE, int16 pcm[] LE}. */
void ow_sound_pack_hash_pcm16(uint32_t sample_rate, uint16_t channels,
                              const int16_t *samples, uint32_t frame_count,
                              char out_hex[OW_SHA256_HEX_SIZE]);

/* Resample arbitrary float32 PCM (any sample rate & 1/2ch) via SDL_AudioStream
 * into target_rate & target_channels float32. Returns 0 on success, -1 on error. */
int ow_audio_resample_f32(const float *src, uint32_t src_frames,
                          uint32_t src_rate, uint16_t src_channels,
                          uint32_t dst_rate, uint16_t dst_channels,
                          float **out_dst, uint32_t *out_dst_frames);

/* Create/destroy sound pack manager. Either dump_dir or pack_dir (or both) may be NULL/empty. */
int  ow_sound_pack_create(ow_sound_pack **out_pack,
                          const char *dump_dir,
                          const char *pack_dir,
                          uint32_t target_sample_rate);
void ow_sound_pack_destroy(ow_sound_pack *pack);

/* Resolve a canonical decoded original PCM16 sound:
 *  1. Computes content SHA-256 over {sr, ch, 16, pcm16}.
 *  2. If dump_dir is configured (and hash not yet dumped in this session),
 *     writes <dump_dir>/<sha256>.wav + appends <sha256>,<origin>,<sr>,<ch>,<frames>
 *     to <dump_dir>/manifest.csv.
 *  3. If pack_dir is configured and <pack_dir>/<sha256>.wav exists and decodes cleanly,
 *     loads it at ANY sample rate / bit depth and resamples on-the-fly via SDL_AudioStream
 *     into target_channels @ pack->target_sample_rate (out_buf->is_replaced = 1).
 *  4. Otherwise silently falls back to original PCM resampled via SDL_AudioStream
 *     (out_buf->is_replaced = 0).
 * Returns 0 on success, negative on fatal error. */
int ow_sound_pack_resolve(ow_sound_pack *pack,
                          const ow_pcm16 *orig_pcm,
                          const char *origin_label,
                          uint16_t target_channels,
                          ow_sound_buffer *out_buf);

/* Optional stream replacement. On success (1) transfer bytes to the WAVE
 * stream or free it when the CD decoder closes. pcm is a view into bytes.
 * Missing/invalid replacements return 0 and leave the retail source alone.
 * A stream must be PCM16 LE, matching the channel count and playing time
 * of the original. Resolve on the control thread, never the mixer callback. */
typedef struct ow_pack_stream {
    uint8_t       *bytes;
    size_t         size;
    const uint8_t *pcm;
    uint32_t       frames;
    uint32_t       rate;
    uint16_t       channels;
} ow_pack_stream;

int ow_sound_pack_enabled(const ow_sound_pack *pack);

/* Same decoded PCM key as other WAVE and GRY sounds. */
int ow_sound_pack_stream_wav(ow_sound_pack *pack, const uint8_t *wav, size_t size,
                             const char *origin, ow_pack_stream *out);

/* CD tracks use SHA-256 of the original OGG bytes. Decoder rounding differs
 * across Vorbis implementations. No re-encoding or full PCM decode required. */
int ow_sound_pack_stream_cd(ow_sound_pack *pack, const uint8_t *ogg, size_t size,
                            uint32_t rate, uint16_t channels, uint64_t frames,
                            ow_pack_stream *out);

void ow_sound_pack_get_stats(const ow_sound_pack *pack,
                             ow_sound_pack_stats *out_stats);

#ifdef __cplusplus
}
#endif

#endif /* OW_SOUND_PACK_H */

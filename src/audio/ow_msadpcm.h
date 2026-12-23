#ifndef OW_MSADPCM_H
#define OW_MSADPCM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Canonical decoded 16-bit signed interleaved PCM buffer. */
typedef struct ow_pcm16 {
    uint32_t sample_rate;
    uint16_t channels;
    uint16_t bits_per_sample; /* Always 16 */
    uint32_t frame_count;     /* Number of sample frames (samples / channels) */
    int16_t *samples;         /* frame_count * channels samples (caller frees via ow_pcm16_free) */
} ow_pcm16;

/* High-precision float32 interleaved PCM buffer (for HD sound pack replacement WAVs
 * at any bit depth: 8/16/24/32-int, 32-float, MS-ADPCM, any sample rate). */
typedef struct ow_pcmf32 {
    uint32_t sample_rate;
    uint16_t channels;
    uint16_t src_bits_per_sample;
    uint32_t frame_count;
    float   *samples; /* frame_count * channels samples in [-1, 1] */
} ow_pcmf32;

/* Descriptor for raw encoded wave payload (used directly by ow_gry_bank and RIFF WAV). */
typedef struct ow_wave_format {
    uint16_t format_tag;       /* 1 = PCM, 2 = MS-ADPCM, 3 = IEEE float */
    uint16_t channels;         /* 1 or 2 */
    uint32_t sample_rate;
    uint32_t avg_bytes_per_sec;
    uint16_t block_align;
    uint16_t bits_per_sample;
    uint16_t samples_per_block;/* MS-ADPCM only */
    uint16_t num_coefs;        /* MS-ADPCM only (typically 7) */
    int16_t  coefs[16][2];     /* MS-ADPCM predictor coefficient pairs */
    uint32_t fact_samples;     /* Optional 'fact' chunk sample-frame limit (0 = unused) */
} ow_wave_format;

void ow_pcm16_free(ow_pcm16 *pcm);
void ow_pcmf32_free(ow_pcmf32 *pcm);

/* Decode raw PCM (8/16/24/32-int), IEEE float32, or MS-ADPCM (mono/stereo)
 * payload described by `fmt` into canonical signed 16-bit PCM.
 * Returns 0 on success, negative on error. */
int ow_wave_decode_raw_pcm16(const ow_wave_format *fmt,
                             const uint8_t *data, size_t data_size,
                             ow_pcm16 *out_pcm);

/* What a RIFF/WAVE file has: its format, and where in it the payload is.
 * Returns 0 on success, -1 when it is no such file. */
int ow_wav_parse(const uint8_t *wav_bytes, size_t wav_size,
                 ow_wave_format *out_fmt,
                 const uint8_t **out_data, size_t *out_data_size);

/* Decode a complete RIFF/WAVE file from memory or disk into canonical int16 PCM. */
int ow_wav_decode_memory_pcm16(const uint8_t *wav_bytes, size_t wav_size,
                               ow_pcm16 *out_pcm);
int ow_wav_decode_file_pcm16(const char *path, ow_pcm16 *out_pcm);

/* Decode a complete RIFF/WAVE file from memory or disk into float32 PCM,
 * preserving full 24-bit/32-bit/float32 dynamic range for HD replacement packs. */
int ow_wav_decode_memory_f32(const uint8_t *wav_bytes, size_t wav_size,
                             ow_pcmf32 *out_pcm);
int ow_wav_decode_file_f32(const char *path, ow_pcmf32 *out_pcm);

/* Write canonical PCM16 RIFF/WAVE file to disk or memory buffer.
 * Returns 0 on success, negative on error. */
int ow_wav_write_pcm16_file(const char *path, uint32_t sample_rate,
                            uint16_t channels, const int16_t *samples,
                            uint32_t frame_count);

#ifdef __cplusplus
}
#endif

#endif /* OW_MSADPCM_H */

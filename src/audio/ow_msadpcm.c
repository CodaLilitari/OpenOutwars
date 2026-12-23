#include "audio/ow_msadpcm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const int32_t k_msadpcm_adapt[16] = {
    230, 230, 230, 230, 307, 409, 512, 614,
    768, 614, 512, 409, 307, 230, 230, 230
};

static const int16_t k_msadpcm_default_coefs[7][2] = {
    { 256,    0 },
    { 512, -256 },
    {   0,    0 },
    { 192,   64 },
    { 240,    0 },
    { 460, -208 },
    { 392, -232 }
};

static uint16_t rd_u16le(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static int16_t rd_i16le(const uint8_t *p)
{
    return (int16_t)rd_u16le(p);
}

static uint32_t rd_u32le(const uint8_t *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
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

static int16_t clamp_i16(int32_t v)
{
    if (v >  32767) return  32767;
    if (v < -32768) return -32768;
    return (int16_t)v;
}

static int16_t float_to_i16(float f)
{
    float s;
    if (f >= 1.0f)  return  32767;
    if (f <= -1.0f) return -32768;
    s = f * 32767.0f;
    return clamp_i16((int32_t)(s >= 0.0f ? (s + 0.5f) : (s - 0.5f)));
}

void ow_pcm16_free(ow_pcm16 *pcm)
{
    if (!pcm) {
        return;
    }
    free(pcm->samples);
    memset(pcm, 0, sizeof(*pcm));
}

void ow_pcmf32_free(ow_pcmf32 *pcm)
{
    if (!pcm) {
        return;
    }
    free(pcm->samples);
    memset(pcm, 0, sizeof(*pcm));
}

static int16_t msadpcm_step(uint8_t nibble, int32_t c1, int32_t c2,
                            int32_t *io_delta, int32_t *io_s1, int32_t *io_s2)
{
    int32_t snib = (nibble >= 8u) ? ((int32_t)nibble - 16) : (int32_t)nibble;
    /* Exact Microsoft MS-ADPCM / FFmpeg adpcm_ms signed truncation toward zero */
    int32_t pred = (int32_t)(((int64_t)(*io_s1) * c1 + (int64_t)(*io_s2) * c2) / 256);
    int32_t next = clamp_i16(pred + snib * (*io_delta));
    int32_t new_delta = ((*io_delta) * k_msadpcm_adapt[nibble & 0x0Fu]) / 256;
    if (new_delta < 16) {
        new_delta = 16;
    }
    if (new_delta > INT32_MAX / 768) { /* only in a broken file; the next step would not fit */
        new_delta = INT32_MAX / 768;
    }
    *io_s2    = *io_s1;
    *io_s1    = next;
    *io_delta = new_delta;
    return (int16_t)next;
}

static int decode_msadpcm_raw(const ow_wave_format *fmt,
                              const uint8_t *data, size_t data_size,
                              ow_pcm16 *out_pcm)
{
    uint16_t ch = fmt->channels;
    uint16_t block_align = fmt->block_align;
    uint16_t ncoef = fmt->num_coefs;
    const int16_t (*coefs)[2] = fmt->coefs;
    size_t hdr_bytes;
    size_t num_full_blocks;
    size_t rem_bytes;
    size_t max_frames_per_block;
    size_t cap_frames;
    int16_t *dst;
    size_t out_frames = 0;
    size_t pos = 0;

    if ((ch != 1u && ch != 2u) || block_align == 0u || data_size == 0u) {
        return -1;
    }
    hdr_bytes = (size_t)ch * 7u;
    if (block_align < hdr_bytes) {
        return -1;
    }
    if (ncoef == 0u) {
        ncoef = 7u;
        coefs = k_msadpcm_default_coefs;
    } else if (ncoef > 16u) {
        return -1;
    }

    max_frames_per_block = 2u + ((size_t)(block_align - hdr_bytes) * 2u) / (size_t)ch;
    if (fmt->samples_per_block >= 2u && (size_t)fmt->samples_per_block < max_frames_per_block) {
        max_frames_per_block = (size_t)fmt->samples_per_block;
    }
    num_full_blocks = data_size / block_align;
    rem_bytes = data_size % block_align;
    cap_frames = (num_full_blocks + (rem_bytes >= hdr_bytes ? 1u : 0u)) * max_frames_per_block;
    if (cap_frames == 0u) {
        return -1;
    }
    if (cap_frames > 0x10000000u) {
        return -1;
    }

    dst = (int16_t *)malloc(cap_frames * (size_t)ch * sizeof(int16_t));
    if (!dst) {
        return -1;
    }

    while (pos + hdr_bytes <= data_size) {
        size_t blk_len = data_size - pos;
        const uint8_t *blk = data + pos;
        size_t blk_frames = 0;

        if (blk_len > block_align) {
            blk_len = block_align;
        }
        pos += blk_len;

        if (ch == 1u) {
            uint8_t pred_idx = blk[0];
            int32_t delta = (int32_t)rd_i16le(blk + 1);
            int32_t s1    = (int32_t)rd_i16le(blk + 3);
            int32_t s2    = (int32_t)rd_i16le(blk + 5);
            int32_t c1, c2;
            size_t bi;

            if (pred_idx >= ncoef) {
                pred_idx = 0u;
            }
            c1 = coefs[pred_idx][0];
            c2 = coefs[pred_idx][1];

            dst[out_frames++] = (int16_t)s2;
            dst[out_frames++] = (int16_t)s1;
            blk_frames = 2u;

            for (bi = 7u; bi < blk_len && blk_frames < max_frames_per_block; ++bi) {
                uint8_t byte = blk[bi];
                dst[out_frames++] = msadpcm_step((uint8_t)((byte >> 4) & 0x0Fu), c1, c2, &delta, &s1, &s2);
                blk_frames++;
                if (blk_frames < max_frames_per_block) {
                    dst[out_frames++] = msadpcm_step((uint8_t)(byte & 0x0Fu), c1, c2, &delta, &s1, &s2);
                    blk_frames++;
                }
            }
        } else {
            uint8_t p0 = blk[0];
            uint8_t p1 = blk[1];
            int32_t d0 = (int32_t)rd_i16le(blk + 2);
            int32_t d1 = (int32_t)rd_i16le(blk + 4);
            int32_t s1_0 = (int32_t)rd_i16le(blk + 6);
            int32_t s1_1 = (int32_t)rd_i16le(blk + 8);
            int32_t s2_0 = (int32_t)rd_i16le(blk + 10);
            int32_t s2_1 = (int32_t)rd_i16le(blk + 12);
            int32_t c1_0, c2_0, c1_1, c2_1;
            size_t bi;

            if (p0 >= ncoef) p0 = 0u;
            if (p1 >= ncoef) p1 = 0u;
            c1_0 = coefs[p0][0]; c2_0 = coefs[p0][1];
            c1_1 = coefs[p1][0]; c2_1 = coefs[p1][1];

            dst[out_frames * 2u + 0u] = (int16_t)s2_0;
            dst[out_frames * 2u + 1u] = (int16_t)s2_1;
            out_frames++;
            dst[out_frames * 2u + 0u] = (int16_t)s1_0;
            dst[out_frames * 2u + 1u] = (int16_t)s1_1;
            out_frames++;
            blk_frames = 2u;

            for (bi = 14u; bi < blk_len && blk_frames < max_frames_per_block; ++bi) {
                uint8_t byte = blk[bi];
                dst[out_frames * 2u + 0u] = msadpcm_step((uint8_t)((byte >> 4) & 0x0Fu), c1_0, c2_0, &d0, &s1_0, &s2_0);
                dst[out_frames * 2u + 1u] = msadpcm_step((uint8_t)(byte & 0x0Fu),        c1_1, c2_1, &d1, &s1_1, &s2_1);
                out_frames++;
                blk_frames++;
            }
        }
    }

    if (fmt->fact_samples > 0u && (size_t)fmt->fact_samples < out_frames) {
        out_frames = (size_t)fmt->fact_samples;
    }

    out_pcm->sample_rate     = fmt->sample_rate;
    out_pcm->channels        = ch;
    out_pcm->bits_per_sample = 16u;
    out_pcm->frame_count     = (uint32_t)out_frames;
    out_pcm->samples         = dst;
    return 0;
}

static int decode_pcm_or_float_raw_f32(const ow_wave_format *fmt,
                                       const uint8_t *data, size_t data_size,
                                       ow_pcmf32 *out_pcm)
{
    uint16_t ch = fmt->channels;
    uint16_t bps = fmt->bits_per_sample;
    size_t bytes_per_sample;
    size_t frame_bytes;
    size_t frames;
    size_t total_samples;
    size_t i;
    float *dst;

    if ((ch != 1u && ch != 2u) || fmt->sample_rate == 0u) {
        return -1;
    }
    if (fmt->format_tag == 1u) {
        if (bps != 8u && bps != 16u && bps != 24u && bps != 32u) {
            return -1;
        }
    } else if (fmt->format_tag == 3u) {
        if (bps != 32u) {
            return -1;
        }
    } else {
        return -1;
    }

    bytes_per_sample = (size_t)(bps / 8u);
    frame_bytes = bytes_per_sample * (size_t)ch;
    if (frame_bytes == 0u) {
        return -1;
    }
    frames = data_size / frame_bytes;
    total_samples = frames * (size_t)ch;

    dst = (float *)malloc((total_samples > 0u ? total_samples : 1u) * sizeof(float));
    if (!dst) {
        return -1;
    }

    if (fmt->format_tag == 1u && bps == 8u) {
        for (i = 0; i < total_samples; ++i) {
            dst[i] = ((float)data[i] - 128.0f) / 128.0f;
        }
    } else if (fmt->format_tag == 1u && bps == 16u) {
        for (i = 0; i < total_samples; ++i) {
            int16_t s = rd_i16le(data + i * 2u);
            dst[i] = (float)s / 32768.0f;
        }
    } else if (fmt->format_tag == 1u && bps == 24u) {
        for (i = 0; i < total_samples; ++i) {
            const uint8_t *p = data + i * 3u;
            int32_t v = (int32_t)((uint32_t)p[0] |
                                  ((uint32_t)p[1] << 8) |
                                  ((uint32_t)p[2] << 16));
            if (v & 0x00800000) {
                v |= (int32_t)0xFF000000u;
            }
            dst[i] = (float)v / 8388608.0f;
        }
    } else if (fmt->format_tag == 1u && bps == 32u) {
        for (i = 0; i < total_samples; ++i) {
            int32_t v = (int32_t)rd_u32le(data + i * 4u);
            dst[i] = (float)((double)v / 2147483648.0);
        }
    } else { /* IEEE float32 */
        for (i = 0; i < total_samples; ++i) {
            uint32_t bits = rd_u32le(data + i * 4u);
            float f = 0.0f;
            memcpy(&f, &bits, sizeof(f));
            dst[i] = f;
        }
    }

    out_pcm->sample_rate         = fmt->sample_rate;
    out_pcm->channels            = ch;
    out_pcm->src_bits_per_sample = bps;
    out_pcm->frame_count         = (uint32_t)frames;
    out_pcm->samples             = dst;
    return 0;
}

int ow_wave_decode_raw_pcm16(const ow_wave_format *fmt,
                             const uint8_t *data, size_t data_size,
                             ow_pcm16 *out_pcm)
{
    if (!fmt || !data || !out_pcm) {
        return -1;
    }
    memset(out_pcm, 0, sizeof(*out_pcm));

    if (fmt->format_tag == 2u) {
        return decode_msadpcm_raw(fmt, data, data_size, out_pcm);
    }

    if (fmt->format_tag == 1u && fmt->bits_per_sample == 16u) {
        /* Fast exact path for canonical 16-bit PCM */
        size_t frame_bytes = (size_t)fmt->channels * 2u;
        size_t frames, total, i;
        int16_t *dst;
        if (fmt->channels != 1u && fmt->channels != 2u) {
            return -1;
        }
        frames = data_size / frame_bytes;
        total = frames * (size_t)fmt->channels;
        dst = (int16_t *)malloc((total > 0u ? total : 1u) * sizeof(int16_t));
        if (!dst) {
            return -1;
        }
        for (i = 0; i < total; ++i) {
            dst[i] = rd_i16le(data + i * 2u);
        }
        out_pcm->sample_rate     = fmt->sample_rate;
        out_pcm->channels        = fmt->channels;
        out_pcm->bits_per_sample = 16u;
        out_pcm->frame_count     = (uint32_t)frames;
        out_pcm->samples         = dst;
        return 0;
    }

    if (fmt->format_tag == 1u && fmt->bits_per_sample == 8u) {
        size_t frames, total, i;
        int16_t *dst;
        if (fmt->channels != 1u && fmt->channels != 2u) {
            return -1;
        }
        frames = data_size / (size_t)fmt->channels;
        total = frames * (size_t)fmt->channels;
        dst = (int16_t *)malloc((total > 0u ? total : 1u) * sizeof(int16_t));
        if (!dst) {
            return -1;
        }
        for (i = 0; i < total; ++i) {
            dst[i] = (int16_t)(((int32_t)data[i] - 128) * 256);
        }
        out_pcm->sample_rate     = fmt->sample_rate;
        out_pcm->channels        = fmt->channels;
        out_pcm->bits_per_sample = 16u;
        out_pcm->frame_count     = (uint32_t)frames;
        out_pcm->samples         = dst;
        return 0;
    }

    /* 24-bit PCM, 32-bit PCM, or IEEE float32 -> convert via float32 */
    {
        ow_pcmf32 tmp;
        size_t total, i;
        int16_t *dst;
        if (decode_pcm_or_float_raw_f32(fmt, data, data_size, &tmp) != 0) {
            return -1;
        }
        total = (size_t)tmp.frame_count * (size_t)tmp.channels;
        dst = (int16_t *)malloc((total > 0u ? total : 1u) * sizeof(int16_t));
        if (!dst) {
            ow_pcmf32_free(&tmp);
            return -1;
        }
        for (i = 0; i < total; ++i) {
            dst[i] = float_to_i16(tmp.samples[i]);
        }
        out_pcm->sample_rate     = tmp.sample_rate;
        out_pcm->channels        = tmp.channels;
        out_pcm->bits_per_sample = 16u;
        out_pcm->frame_count     = tmp.frame_count;
        out_pcm->samples         = dst;
        ow_pcmf32_free(&tmp);
        return 0;
    }
}

int ow_wav_parse(const uint8_t *wav_bytes, size_t wav_size,
                 ow_wave_format *out_fmt,
                 const uint8_t **out_data, size_t *out_data_size)
{
    size_t pos = 12u;
    int have_fmt = 0;
    int have_data = 0;

    if (!wav_bytes || wav_size < 12u || !out_fmt || !out_data || !out_data_size) {
        return -1;
    }
    if (memcmp(wav_bytes, "RIFF", 4u) != 0 || memcmp(wav_bytes + 8, "WAVE", 4u) != 0) {
        return -1;
    }

    memset(out_fmt, 0, sizeof(*out_fmt));
    *out_data = NULL;
    *out_data_size = 0u;

    while (pos + 8u <= wav_size) {
        const uint8_t *hdr = wav_bytes + pos;
        uint32_t csize = rd_u32le(hdr + 4);
        size_t payload = pos + 8u;
        size_t next;

        if (csize > wav_size - payload) {
            csize = (uint32_t)(wav_size - payload);
        }

        if (memcmp(hdr, "fmt ", 4u) == 0 && csize >= 16u) {
            const uint8_t *f = wav_bytes + payload;
            out_fmt->format_tag        = rd_u16le(f + 0);
            out_fmt->channels          = rd_u16le(f + 2);
            out_fmt->sample_rate       = rd_u32le(f + 4);
            out_fmt->avg_bytes_per_sec = rd_u32le(f + 8);
            out_fmt->block_align       = rd_u16le(f + 12);
            out_fmt->bits_per_sample   = rd_u16le(f + 14);

            if (out_fmt->format_tag == 2u && csize >= 22u) {
                uint16_t cb = rd_u16le(f + 16);
                out_fmt->samples_per_block = rd_u16le(f + 18);
                out_fmt->num_coefs         = rd_u16le(f + 20);
                if (out_fmt->num_coefs > 16u ||
                    (size_t)22u + (size_t)out_fmt->num_coefs * 4u > (size_t)csize ||
                    (size_t)cb < 4u + (size_t)out_fmt->num_coefs * 4u) {
                    return -1;
                }
                {
                    uint16_t k;
                    for (k = 0; k < out_fmt->num_coefs; ++k) {
                        out_fmt->coefs[k][0] = rd_i16le(f + 22u + (size_t)k * 4u);
                        out_fmt->coefs[k][1] = rd_i16le(f + 24u + (size_t)k * 4u);
                    }
                }
            } else if (out_fmt->format_tag == 0xFFFEu && csize >= 40u) {
                /* WAVE_FORMAT_EXTENSIBLE: low 16 bits of SubFormat GUID */
                uint16_t sub_tag = rd_u16le(f + 24);
                if (sub_tag == 1u || sub_tag == 3u) {
                    out_fmt->format_tag = sub_tag;
                }
            }
            have_fmt = 1;
        } else if (memcmp(hdr, "fact", 4u) == 0 && csize >= 4u) {
            out_fmt->fact_samples = rd_u32le(wav_bytes + payload);
        } else if (memcmp(hdr, "data", 4u) == 0) {
            *out_data      = wav_bytes + payload;
            *out_data_size = (size_t)csize;
            have_data      = 1;
        }

        next = payload + (size_t)csize + ((size_t)csize & 1u);
        if (next <= pos) {
            break;
        }
        pos = next;
    }

    return (have_fmt && have_data) ? 0 : -1;
}

int ow_wav_decode_memory_pcm16(const uint8_t *wav_bytes, size_t wav_size,
                               ow_pcm16 *out_pcm)
{
    ow_wave_format fmt;
    const uint8_t *data = NULL;
    size_t data_size = 0u;

    if (ow_wav_parse(wav_bytes, wav_size, &fmt, &data, &data_size) != 0) {
        return -1;
    }
    return ow_wave_decode_raw_pcm16(&fmt, data, data_size, out_pcm);
}

int ow_wav_decode_memory_f32(const uint8_t *wav_bytes, size_t wav_size,
                             ow_pcmf32 *out_pcm)
{
    ow_wave_format fmt;
    const uint8_t *data = NULL;
    size_t data_size = 0u;

    if (!out_pcm) {
        return -1;
    }
    memset(out_pcm, 0, sizeof(*out_pcm));
    if (ow_wav_parse(wav_bytes, wav_size, &fmt, &data, &data_size) != 0) {
        return -1;
    }

    if (fmt.format_tag == 2u) {
        ow_pcm16 p16;
        size_t total, i;
        float *dst;
        if (decode_msadpcm_raw(&fmt, data, data_size, &p16) != 0) {
            return -1;
        }
        total = (size_t)p16.frame_count * (size_t)p16.channels;
        dst = (float *)malloc((total > 0u ? total : 1u) * sizeof(float));
        if (!dst) {
            ow_pcm16_free(&p16);
            return -1;
        }
        for (i = 0; i < total; ++i) {
            dst[i] = (float)p16.samples[i] / 32768.0f;
        }
        out_pcm->sample_rate         = p16.sample_rate;
        out_pcm->channels            = p16.channels;
        out_pcm->src_bits_per_sample = 4u;
        out_pcm->frame_count         = p16.frame_count;
        out_pcm->samples             = dst;
        ow_pcm16_free(&p16);
        return 0;
    }

    return decode_pcm_or_float_raw_f32(&fmt, data, data_size, out_pcm);
}

static int read_entire_file(const char *path, uint8_t **out_buf, size_t *out_sz)
{
    FILE *fp;
    long sz;
    uint8_t *buf;

    if (!path || !*path || !out_buf || !out_sz) {
        return -1;
    }
    fp = fopen(path, "rb");
    if (!fp) {
        return -1;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return -1;
    }
    sz = ftell(fp);
    if (sz < 0 || sz > 256L * 1024L * 1024L) {
        fclose(fp);
        return -1;
    }
    rewind(fp);
    buf = (uint8_t *)malloc((size_t)(sz > 0 ? sz : 1));
    if (!buf) {
        fclose(fp);
        return -1;
    }
    if (sz > 0 && fread(buf, 1u, (size_t)sz, fp) != (size_t)sz) {
        free(buf);
        fclose(fp);
        return -1;
    }
    fclose(fp);
    *out_buf = buf;
    *out_sz  = (size_t)sz;
    return 0;
}

int ow_wav_decode_file_pcm16(const char *path, ow_pcm16 *out_pcm)
{
    uint8_t *buf = NULL;
    size_t sz = 0u;
    int rc;

    if (read_entire_file(path, &buf, &sz) != 0) {
        return -1;
    }
    rc = ow_wav_decode_memory_pcm16(buf, sz, out_pcm);
    free(buf);
    return rc;
}

int ow_wav_decode_file_f32(const char *path, ow_pcmf32 *out_pcm)
{
    uint8_t *buf = NULL;
    size_t sz = 0u;
    int rc;

    if (read_entire_file(path, &buf, &sz) != 0) {
        return -1;
    }
    rc = ow_wav_decode_memory_f32(buf, sz, out_pcm);
    free(buf);
    return rc;
}

int ow_wav_write_pcm16_file(const char *path, uint32_t sample_rate,
                            uint16_t channels, const int16_t *samples,
                            uint32_t frame_count)
{
    uint8_t hdr[44];
    uint32_t data_bytes;
    uint32_t riff_size;
    uint16_t block_align;
    uint32_t avg_bps;
    FILE *fp;
    uint32_t i, total;

    if (!path || !*path || sample_rate == 0u || (channels != 1u && channels != 2u)) {
        return -1;
    }
    if (frame_count > 0u && !samples) {
        return -1;
    }

    block_align = (uint16_t)(channels * 2u);
    avg_bps     = sample_rate * (uint32_t)block_align;
    data_bytes  = frame_count * (uint32_t)block_align;
    riff_size   = 36u + data_bytes;

    memcpy(hdr + 0,  "RIFF", 4u);
    wr_u32le(hdr + 4,  riff_size);
    memcpy(hdr + 8,  "WAVE", 4u);
    memcpy(hdr + 12, "fmt ", 4u);
    wr_u32le(hdr + 16, 16u);
    wr_u16le(hdr + 20, 1u); /* PCM */
    wr_u16le(hdr + 22, channels);
    wr_u32le(hdr + 24, sample_rate);
    wr_u32le(hdr + 28, avg_bps);
    wr_u16le(hdr + 32, block_align);
    wr_u16le(hdr + 34, 16u);
    memcpy(hdr + 36, "data", 4u);
    wr_u32le(hdr + 40, data_bytes);

    fp = fopen(path, "wb");
    if (!fp) {
        return -1;
    }
    if (fwrite(hdr, 1u, sizeof(hdr), fp) != sizeof(hdr)) {
        fclose(fp);
        return -1;
    }
    total = frame_count * (uint32_t)channels;
    for (i = 0; i < total; ++i) {
        uint8_t s[2];
        wr_u16le(s, (uint16_t)samples[i]);
        if (fwrite(s, 1u, 2u, fp) != 2u) {
            fclose(fp);
            return -1;
        }
    }
    if (fclose(fp) != 0) {
        return -1;
    }
    return 0;
}

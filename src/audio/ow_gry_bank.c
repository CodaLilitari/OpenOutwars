#include "audio/ow_gry_bank.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

void ow_pcm16_sha256_hex(const ow_pcm16 *pcm, char out_hex[OW_SHA256_HEX_SIZE])
{
    ow_sha256_ctx ctx;
    uint8_t hdr[8];
    uint8_t digest[OW_SHA256_DIGEST_SIZE];
    uint32_t sr = 0u;
    uint16_t ch = 0u;
    uint16_t bits = 16u;
    size_t total = 0u;

    if (!out_hex) {
        return;
    }
    if (pcm) {
        sr    = pcm->sample_rate;
        ch    = pcm->channels;
        total = (size_t)pcm->frame_count * (size_t)pcm->channels;
    }

    /* Canonical little-endian header: {u32 sr, u16 ch, u16 bits=16} */
    hdr[0] = (uint8_t)(sr & 0xFFu);
    hdr[1] = (uint8_t)((sr >> 8) & 0xFFu);
    hdr[2] = (uint8_t)((sr >> 16) & 0xFFu);
    hdr[3] = (uint8_t)((sr >> 24) & 0xFFu);
    hdr[4] = (uint8_t)(ch & 0xFFu);
    hdr[5] = (uint8_t)((ch >> 8) & 0xFFu);
    hdr[6] = (uint8_t)(bits & 0xFFu);
    hdr[7] = (uint8_t)((bits >> 8) & 0xFFu);

    ow_sha256_init(&ctx);
    ow_sha256_update(&ctx, hdr, sizeof(hdr));

    if (pcm && pcm->samples && total > 0u) {
        uint8_t chunk[512];
        size_t idx = 0u;
        while (idx < total) {
            size_t n = total - idx;
            size_t k;
            if (n > 256u) {
                n = 256u;
            }
            for (k = 0; k < n; ++k) {
                uint16_t u = (uint16_t)pcm->samples[idx + k];
                chunk[k * 2u + 0u] = (uint8_t)(u & 0xFFu);
                chunk[k * 2u + 1u] = (uint8_t)((u >> 8) & 0xFFu);
            }
            ow_sha256_update(&ctx, chunk, n * 2u);
            idx += n;
        }
    }

    ow_sha256_final(&ctx, digest);
    ow_sha256_to_hex(digest, out_hex);
}

void ow_gry_bank_free(ow_gry_bank *bank)
{
    uint32_t i;
    if (!bank) {
        return;
    }
    if (bank->sfx) {
        for (i = 0; i < bank->num_sfx; ++i) {
            free(bank->sfx[i].subs);
        }
        free(bank->sfx);
    }
    if (bank->waves) {
        for (i = 0; i < bank->num_waves; ++i) {
            ow_pcm16_free(&bank->waves[i].pcm);
        }
        free(bank->waves);
    }
    memset(bank, 0, sizeof(*bank));
}

int ow_gry_bank_load_memory(const uint8_t *data, size_t size,
                            const char *source_name, ow_gry_bank *out_bank)
{
    ow_gry_bank bank;
    uint32_t magic;
    int16_t num_sfx_i16;
    int16_t num_waves_i16;
    size_t pos = 0u;
    uint32_t i;

    if (!data || size < 13u || !out_bank) {
        return -1;
    }
    memset(&bank, 0, sizeof(bank));
    memset(out_bank, 0, sizeof(*out_bank));

    if (source_name && *source_name) {
        snprintf(bank.source_name, sizeof(bank.source_name), "%s", source_name);
    }

    /* Header (12 bytes):
     *   +0x00: u32 magic = 0x03067027
     *   +0x04: u16 bank_id
     *   +0x06: i16 num_sfx
     *   +0x08: u16 hdr_flags
     *   +0x0A: i16 num_waves */
    magic = rd_u32le(data + 0);
    if (magic != OW_GRY_MAGIC) {
        return -1;
    }
    bank.bank_id   = rd_u16le(data + 4);
    num_sfx_i16    = rd_i16le(data + 6);
    bank.hdr_flags = rd_u16le(data + 8);
    num_waves_i16  = rd_i16le(data + 10);
    if (num_sfx_i16 < 0 || num_waves_i16 < 0 || num_sfx_i16 > 1024 || num_waves_i16 > 1024) {
        return -1;
    }
    bank.num_sfx   = (uint32_t)num_sfx_i16;
    bank.num_waves = (uint32_t)num_waves_i16;
    pos = 12u;

    if (bank.num_sfx > 0u) {
        bank.sfx = (ow_gry_sfx *)calloc(bank.num_sfx, sizeof(ow_gry_sfx));
        if (!bank.sfx) {
            return -1;
        }
    }

    /* Parse SFX table (6-byte entry + num_subs * 14-byte sub-layer records) */
    for (i = 0; i < bank.num_sfx; ++i) {
        int16_t nsubs_i16;
        uint32_t j;
        if (pos + 6u > size) {
            ow_gry_bank_free(&bank);
            return -1;
        }
        bank.sfx[i].base_vol = rd_i16le(data + pos + 0);
        bank.sfx[i].flags    = rd_u16le(data + pos + 2);
        nsubs_i16            = rd_i16le(data + pos + 4);
        pos += 6u;

        if (nsubs_i16 < 0 || nsubs_i16 > 64) {
            ow_gry_bank_free(&bank);
            return -1;
        }
        bank.sfx[i].num_subs = (uint16_t)nsubs_i16;
        if (nsubs_i16 > 0) {
            size_t sub_bytes = (size_t)nsubs_i16 * 14u;
            if (pos + sub_bytes > size) {
                ow_gry_bank_free(&bank);
                return -1;
            }
            bank.sfx[i].subs = (ow_gry_sub_layer *)calloc((size_t)nsubs_i16,
                                                          sizeof(ow_gry_sub_layer));
            if (!bank.sfx[i].subs) {
                ow_gry_bank_free(&bank);
                return -1;
            }
            for (j = 0; j < (uint32_t)nsubs_i16; ++j) {
                const uint8_t *s = data + pos + (size_t)j * 14u;
                bank.sfx[i].subs[j].wave_idx    = rd_i16le(s + 0);
                bank.sfx[i].subs[j].entry_scale = rd_i16le(s + 2);
                bank.sfx[i].subs[j].reserved_4  = rd_i16le(s + 4);
                bank.sfx[i].subs[j].base_note   = rd_i16le(s + 6);
                bank.sfx[i].subs[j].min_note    = rd_i16le(s + 8);
                bank.sfx[i].subs[j].max_note    = rd_i16le(s + 10);
                bank.sfx[i].subs[j].loop_flag   = rd_i16le(s + 12);
            }
            pos += sub_bytes;
        }
    }

    /* Exact 0x4D2070 seek(+1, SEEK_CUR): 1-byte separator before wave block */
    if (pos + 1u > size) {
        ow_gry_bank_free(&bank);
        return -1;
    }
    pos += 1u;

    if (bank.num_waves > 0u) {
        bank.waves = (ow_gry_wave *)calloc(bank.num_waves, sizeof(ow_gry_wave));
        if (!bank.waves) {
            ow_gry_bank_free(&bank);
            return -1;
        }
    }

    /* Parse wave table (matching 0x4D20D2..0x4D2183) */
    for (i = 0; i < bank.num_waves; ++i) {
        ow_wave_format fmt;
        uint32_t data_size;

        memset(&fmt, 0, sizeof(fmt));
        /* 8-byte wave metadata + 16-byte WAVEFORMAT */
        if (pos + 0x18u > size) {
            ow_gry_bank_free(&bank);
            return -1;
        }
        {
            const uint8_t *wf = data + pos + 8u;
            fmt.format_tag        = rd_u16le(wf + 0);
            fmt.channels          = rd_u16le(wf + 2);
            fmt.sample_rate       = rd_u32le(wf + 4);
            fmt.avg_bytes_per_sec = rd_u32le(wf + 8);
            fmt.block_align       = rd_u16le(wf + 12);
            fmt.bits_per_sample   = rd_u16le(wf + 14);
        }
        pos += 0x18u;

        if (fmt.format_tag == 2u) {
            uint16_t cb_size;
            if (pos + 2u > size) {
                ow_gry_bank_free(&bank);
                return -1;
            }
            cb_size = rd_u16le(data + pos);
            pos += 2u;
            if (pos + (size_t)cb_size + 12u > size || cb_size < 4u) {
                ow_gry_bank_free(&bank);
                return -1;
            }
            fmt.samples_per_block = rd_u16le(data + pos + 0);
            fmt.num_coefs         = rd_u16le(data + pos + 2);
            if (fmt.num_coefs > 16u || (size_t)4u + (size_t)fmt.num_coefs * 4u > (size_t)cb_size) {
                ow_gry_bank_free(&bank);
                return -1;
            }
            {
                uint16_t k;
                for (k = 0; k < fmt.num_coefs; ++k) {
                    fmt.coefs[k][0] = rd_i16le(data + pos + 4u + (size_t)k * 4u);
                    fmt.coefs[k][1] = rd_i16le(data + pos + 6u + (size_t)k * 4u);
                }
            }
            pos += (size_t)cb_size;

            /* 12-byte embedded 'fact' chunk */
            if (memcmp(data + pos, "fact", 4u) != 0 || rd_u32le(data + pos + 4) != 4u) {
                ow_gry_bank_free(&bank);
                return -1;
            }
            fmt.fact_samples = rd_u32le(data + pos + 8);
            pos += 12u;
        } else if (fmt.format_tag != 1u) {
            ow_gry_bank_free(&bank);
            return -1;
        }

        /* 8-byte data header: {u32 unk_tag, u32 data_size} */
        if (pos + 8u > size) {
            ow_gry_bank_free(&bank);
            return -1;
        }
        data_size = rd_u32le(data + pos + 4);
        pos += 8u;

        if (pos + (size_t)data_size > size) {
            ow_gry_bank_free(&bank);
            return -1;
        }

        bank.waves[i].format = fmt;
        if (ow_wave_decode_raw_pcm16(&fmt, data + pos, (size_t)data_size,
                                     &bank.waves[i].pcm) != 0) {
            ow_gry_bank_free(&bank);
            return -1;
        }
        ow_pcm16_sha256_hex(&bank.waves[i].pcm, bank.waves[i].sha256);
        pos += (size_t)data_size;
    }

    *out_bank = bank;
    return 0;
}

int ow_gry_bank_load_vfs(const ow_vfs *vfs, const char *rel_path,
                         ow_gry_bank *out_bank)
{
    uint8_t *buf = NULL;
    size_t sz = 0u;
    int rc;

    if (!vfs || !rel_path || !out_bank) {
        return -1;
    }
    if (ow_vfs_read_all(vfs, rel_path, &buf, &sz) != OW_VFS_OK) {
        return -1;
    }
    rc = ow_gry_bank_load_memory(buf, sz, rel_path, out_bank);
    ow_vfs_free(buf);
    return rc;
}

int ow_gry_bank_load_file(const char *os_path, ow_gry_bank *out_bank)
{
    FILE *fp;
    long sz;
    uint8_t *buf;
    int rc;

    if (!os_path || !*os_path || !out_bank) {
        return -1;
    }
    fp = fopen(os_path, "rb");
    if (!fp) {
        return -1;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return -1;
    }
    sz = ftell(fp);
    if (sz < 0 || sz > 64L * 1024L * 1024L) {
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
    rc = ow_gry_bank_load_memory(buf, (size_t)sz, os_path, out_bank);
    free(buf);
    return rc;
}

const ow_gry_sfx *ow_gry_bank_find_sfx(const ow_gry_bank *bank, int32_t bank_sfx_id)
{
    uint16_t req_bank;
    int32_t sfx_idx;

    if (!bank || !bank->sfx) {
        return NULL;
    }
    req_bank = (uint16_t)((uint32_t)bank_sfx_id & 0xFFFFu);
    if (req_bank != bank->bank_id) {
        return NULL;
    }
    sfx_idx = (int32_t)((int16_t)((uint32_t)bank_sfx_id >> 16));
    if (sfx_idx < 0 || (uint32_t)sfx_idx >= bank->num_sfx) {
        return NULL;
    }
    return &bank->sfx[sfx_idx];
}

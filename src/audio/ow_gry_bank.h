#ifndef OW_GRY_BANK_H
#define OW_GRY_BANK_H

#include <stddef.h>
#include <stdint.h>

#include "audio/ow_msadpcm.h"
#include "renderer/ow_sha256.h"
#include "vfs/ow_vfs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OW_GRY_MAGIC  0x03067027u
#define OW_GRY_FOOTER 0x03287522u

/* 14-byte SFX sub-layer inside a .gry bank (matching outwars.exe 0x4D1EC8 / 0x4D0BAC). */
typedef struct ow_gry_sub_layer {
    int16_t wave_idx;    /* +0x00: index into bank->waves[] */
    int16_t entry_scale; /* +0x02: volume scale (0..32767), used in 0x4D1260 */
    int16_t reserved_4;  /* +0x04 */
    int16_t base_note;   /* +0x06: MIDI base pitch (usually 60) */
    int16_t min_note;    /* +0x08 */
    int16_t max_note;    /* +0x0A */
    int16_t loop_flag;   /* +0x0C: 1 = loop indefinitely, 0 = one-shot */
} ow_gry_sub_layer;

/* SFX descriptor inside a .gry bank (6-byte header + num_subs * 14B). */
typedef struct ow_gry_sfx {
    int16_t           base_vol; /* +0x00: base volume (0..32767) */
    uint16_t          flags;    /* +0x02 */
    uint16_t          num_subs; /* +0x04 */
    ow_gry_sub_layer *subs;
} ow_gry_sfx;

/* Decoded wave entry inside a .gry bank with canonical content hash. */
typedef struct ow_gry_wave {
    ow_wave_format format;
    ow_pcm16       pcm;                       /* Canonical decoded int16 PCM */
    char           sha256[OW_SHA256_HEX_SIZE];/* Content hash over canonical PCM16 */
} ow_gry_wave;

typedef struct ow_gry_bank {
    uint16_t     bank_id;
    uint16_t     hdr_flags;
    uint32_t     num_sfx;
    uint32_t     num_waves;
    ow_gry_sfx  *sfx;
    ow_gry_wave *waves;
    char         source_name[128];
} ow_gry_bank;

/* Compute canonical content SHA-256 over {u32 sr LE, u16 ch LE, u16 bits=16 LE, int16 pcm[] LE}. */
void ow_pcm16_sha256_hex(const ow_pcm16 *pcm, char out_hex[OW_SHA256_HEX_SIZE]);

/* Parse a .gry sound bank from memory, VFS, or direct OS path.
 * Decodes all embedded PCM / MS-ADPCM waves and computes canonical SHA-256 hashes.
 * Returns 0 on success, negative on error. */
int  ow_gry_bank_load_memory(const uint8_t *data, size_t size,
                             const char *source_name, ow_gry_bank *out_bank);
int  ow_gry_bank_load_vfs(const ow_vfs *vfs, const char *rel_path,
                          ow_gry_bank *out_bank);
int  ow_gry_bank_load_file(const char *os_path, ow_gry_bank *out_bank);
void ow_gry_bank_free(ow_gry_bank *bank);

/* Resolve packed bank_sfx_id (low 16 bits = bank_id, high 16 bits = signed sfx index),
 * matching outwars.exe 0x4D0BDD..0x4D0C4F. Returns NULL if bank_id or index mismatches. */
const ow_gry_sfx *ow_gry_bank_find_sfx(const ow_gry_bank *bank, int32_t bank_sfx_id);

#ifdef __cplusplus
}
#endif

#endif /* OW_GRY_BANK_H */

#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif

/* OpenOutwars Handoff Item 7 Verification Suite:
 *   1. Portable PE32/PE32+ RT_STRING parser (ow_pe_rsrc.{c,h}):
 *      - Synthetic valid PE32 (ASCII, 2/3/4-byte UTF-8, surrogate pairs, lone
 *        surrogates -> U+FFFD, empty slots skipped, 0x0409 English preference)
 *      - Synthetic PE32+ with .rsrc section fallback when DataDirectory[2]=0
 *      - Adversarial malformed/truncated/OOB/cyclic resource directories
 *      - Runtime ow_sim / ow_game fallback ([RES#<id>]) vs loaded owres.dll
 *   2. Real GOG owres.dll verification (gated by OW_TEST_GAME_DIR; ZERO retail
 *      strings copied into source — verifies count, ID range, length, SHA-256,
 *      and live Rag01 + Mik01 message resolution with zero [RES#...] remaining)
 *   3. Extended .SPT parser + .PCX decoder (synthetic normal + adversarial)
 *   4. Classic-mode .SPT menu navigation & transitions against GOG shelldb/
 *   5. Original Outwars HUD (DPC 6000/6010/6020) vs Enhanced HUD policy &
 *      offscreen GL3 rendering smoke tests across visual modes and --hud styles
 */

#include "platform/ow_dik_map.h"
#include "renderer/ow_sha256.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_formats.h"
#include "standalone/ow_game.h"
#include "standalone/ow_shell.h"
#include "standalone/ow_sim.h"
#include "standalone/ow_spt_runtime.h"
#include "vfs/ow_pe_rsrc.h"
#include "vfs/ow_vfs.h"

#include "../phase3/ow_test.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#define ow_t7_mkdir(p) _mkdir(p)
#define ow_t7_rmdir(p) _rmdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define ow_t7_mkdir(p) mkdir((p), 0755)
#define ow_t7_rmdir(p) rmdir(p)
#endif

/* ---------------------------------------------------------------------------
 * Growable Little-Endian Binary Builder for Synthetic PE32 / .MIS / .PCX
 * --------------------------------------------------------------------------- */

typedef struct t7_buf {
    uint8_t *data;
    size_t   len;
    size_t   cap;
} t7_buf;

static void t7b_free(t7_buf *b)
{
    free(b->data);
    b->data = NULL;
    b->len = b->cap = 0u;
}

static void t7b_put(t7_buf *b, const void *src, size_t n)
{
    if (b->len + n > b->cap) {
        size_t ncap = (b->cap == 0u) ? 512u : (b->cap * 2u);
        while (ncap < b->len + n) ncap *= 2u;
        b->data = (uint8_t *)realloc(b->data, ncap);
        b->cap  = ncap;
    }
    if (n > 0u) {
        memcpy(b->data + b->len, src, n);
        b->len += n;
    }
}

static void t7b_zeros(t7_buf *b, size_t n)
{
    static const uint8_t z[64] = { 0 };
    while (n > 0u) {
        size_t chunk = (n < sizeof(z)) ? n : sizeof(z);
        t7b_put(b, z, chunk);
        n -= chunk;
    }
}

static void t7b_u8(t7_buf *b, uint8_t v) { t7b_put(b, &v, 1u); }

static void t7b_u16(t7_buf *b, uint16_t v)
{
    uint8_t d[2];
    d[0] = (uint8_t)(v & 0xFFu);
    d[1] = (uint8_t)((v >> 8u) & 0xFFu);
    t7b_put(b, d, 2u);
}

static void t7b_u32(t7_buf *b, uint32_t v)
{
    uint8_t d[4];
    d[0] = (uint8_t)(v & 0xFFu);
    d[1] = (uint8_t)((v >> 8u) & 0xFFu);
    d[2] = (uint8_t)((v >> 16u) & 0xFFu);
    d[3] = (uint8_t)((v >> 24u) & 0xFFu);
    t7b_put(b, d, 4u);
}

static void t7b_i32(t7_buf *b, int32_t v) { t7b_u32(b, (uint32_t)v); }

static void t7b_patch_u32(t7_buf *b, size_t off, uint32_t v)
{
    b->data[off + 0u] = (uint8_t)(v & 0xFFu);
    b->data[off + 1u] = (uint8_t)((v >> 8u) & 0xFFu);
    b->data[off + 2u] = (uint8_t)((v >> 16u) & 0xFFu);
    b->data[off + 3u] = (uint8_t)((v >> 24u) & 0xFFu);
}

static void t7b_pstr(t7_buf *b, const char *s)
{
    size_t n = strlen(s);
    t7b_u8(b, (uint8_t)n);
    t7b_put(b, s, n);
}

static void t7b_utf16_ascii(t7_buf *b, const char *s)
{
    size_t i, n = strlen(s);
    t7b_u16(b, (uint16_t)n);
    for (i = 0u; i < n; i++) {
        t7b_u16(b, (uint16_t)(unsigned char)s[i]);
    }
}

/* Build a minimal synthetic PE32 (or PE32+ when is_pe64 != 0) with an .rsrc
 * section at RVA 0x1000 / raw offset 0x200 containing two RT_STRING blocks:
 *   - Block 1 (IDs 0..15):
 *       ID 1: "Alpha Unit"
 *       ID 2: empty (len 0 -> skipped)
 *       ID 3: "Caf" + U+00E9 ("Café")
 *       ID 4: U+2605 ("★")
 *       ID 5: U+1F680 surrogate pair (0xD83D, 0xDE80 -> 🚀)
 *       ID 6: lone high surrogate (0xD800) + 'A' -> U+FFFD + 'A'
 *       ID 7: lone low surrogate  (0xDC00) + 'B' -> U+FFFD + 'B'
 *   - Block 1879 (IDs 30048..30063), slot 2 = ID 30050:
 *       Lang 0x0407 (DE): "DE_SYNTH"
 *       Lang 0x0409 (EN): "SYNTH_MSG %0"  (0x0409 must win!)
 * When zero_data_dir != 0, sets DataDirectory[2] = {0,0} to test .rsrc fallback.
 */
static void build_synthetic_pe_rsrc(t7_buf *pe, int is_pe64, int zero_data_dir)
{
    t7_buf rsrc;
    const uint32_t rsrc_rva = 0x1000u;
    const uint32_t rsrc_raw = 0x0200u;
    size_t off_type_dir, off_b1_lang, off_b2_lang;
    size_t off_de_b1, off_de_b2_de, off_de_b2_en;
    size_t off_b1_data, off_b2_de_data, off_b2_en_data;
    size_t sz_b1, sz_b2_de, sz_b2_en;
    size_t opt_hdr_size;
    int slot;

    memset(pe, 0, sizeof(*pe));
    memset(&rsrc, 0, sizeof(rsrc));

    /* --- Build .rsrc section payload --- */
    /* Root directory (offset 0): 1 ID entry -> Type 6 (RT_STRING) */
    t7b_zeros(&rsrc, 12u);
    t7b_u16(&rsrc, 0u); t7b_u16(&rsrc, 1u);
    t7b_u32(&rsrc, 6u); /* RT_STRING */
    off_type_dir = rsrc.len;
    t7b_u32(&rsrc, 0u); /* patched */

    /* Level 2: Type 6 directory -> 2 blocks (block 1 and block 1879) */
    t7b_patch_u32(&rsrc, off_type_dir, 0x80000000u | (uint32_t)rsrc.len);
    t7b_zeros(&rsrc, 12u);
    t7b_u16(&rsrc, 0u); t7b_u16(&rsrc, 2u);
    t7b_u32(&rsrc, 1u);
    off_b1_lang = rsrc.len;
    t7b_u32(&rsrc, 0u);
    t7b_u32(&rsrc, 1879u); /* (30050 / 16) + 1 */
    off_b2_lang = rsrc.len;
    t7b_u32(&rsrc, 0u);

    /* Level 3a: Block 1 languages (0x0409) */
    t7b_patch_u32(&rsrc, off_b1_lang, 0x80000000u | (uint32_t)rsrc.len);
    t7b_zeros(&rsrc, 12u);
    t7b_u16(&rsrc, 0u); t7b_u16(&rsrc, 1u);
    t7b_u32(&rsrc, 0x0409u);
    off_de_b1 = rsrc.len;
    t7b_u32(&rsrc, 0u);

    /* Level 3b: Block 1879 languages (0x0407 then 0x0409) */
    t7b_patch_u32(&rsrc, off_b2_lang, 0x80000000u | (uint32_t)rsrc.len);
    t7b_zeros(&rsrc, 12u);
    t7b_u16(&rsrc, 0u); t7b_u16(&rsrc, 2u);
    t7b_u32(&rsrc, 0x0407u);
    off_de_b2_de = rsrc.len;
    t7b_u32(&rsrc, 0u);
    t7b_u32(&rsrc, 0x0409u);
    off_de_b2_en = rsrc.len;
    t7b_u32(&rsrc, 0u);

    /* Data entry structs (16 bytes each: RVA, Size, CodePage, Reserved) */
    {
        size_t de1 = rsrc.len;
        t7b_patch_u32(&rsrc, off_de_b1, (uint32_t)de1);
        t7b_zeros(&rsrc, 16u);

        size_t de2 = rsrc.len;
        t7b_patch_u32(&rsrc, off_de_b2_de, (uint32_t)de2);
        t7b_zeros(&rsrc, 16u);

        size_t de3 = rsrc.len;
        t7b_patch_u32(&rsrc, off_de_b2_en, (uint32_t)de3);
        t7b_zeros(&rsrc, 16u);

        /* Payload 1: Block 1 (16 slots) */
        off_b1_data = rsrc.len;
        t7b_u16(&rsrc, 0u); /* slot 0 (ID 0): empty */
        t7b_utf16_ascii(&rsrc, "Alpha Unit"); /* slot 1 (ID 1) */
        t7b_u16(&rsrc, 0u); /* slot 2 (ID 2): empty */
        /* slot 3 (ID 3): "Caf" + U+00E9 */
        t7b_u16(&rsrc, 4u);
        t7b_u16(&rsrc, 'C'); t7b_u16(&rsrc, 'a'); t7b_u16(&rsrc, 'f'); t7b_u16(&rsrc, 0x00E9u);
        /* slot 4 (ID 4): U+2605 */
        t7b_u16(&rsrc, 1u);
        t7b_u16(&rsrc, 0x2605u);
        /* slot 5 (ID 5): surrogate pair U+1F680 */
        t7b_u16(&rsrc, 2u);
        t7b_u16(&rsrc, 0xD83Du); t7b_u16(&rsrc, 0xDE80u);
        /* slot 6 (ID 6): lone high surrogate + 'A' */
        t7b_u16(&rsrc, 2u);
        t7b_u16(&rsrc, 0xD800u); t7b_u16(&rsrc, 'A');
        /* slot 7 (ID 7): lone low surrogate + 'B' */
        t7b_u16(&rsrc, 2u);
        t7b_u16(&rsrc, 0xDC00u); t7b_u16(&rsrc, 'B');
        for (slot = 8; slot < 16; slot++) t7b_u16(&rsrc, 0u);
        sz_b1 = rsrc.len - off_b1_data;
        t7b_patch_u32(&rsrc, de1 + 0u, rsrc_rva + (uint32_t)off_b1_data);
        t7b_patch_u32(&rsrc, de1 + 4u, (uint32_t)sz_b1);

        /* Payload 2: Block 1879 DE (slot 2 = ID 30050) */
        off_b2_de_data = rsrc.len;
        t7b_u16(&rsrc, 0u);
        t7b_u16(&rsrc, 0u);
        t7b_utf16_ascii(&rsrc, "DE_SYNTH");
        for (slot = 3; slot < 16; slot++) t7b_u16(&rsrc, 0u);
        sz_b2_de = rsrc.len - off_b2_de_data;
        t7b_patch_u32(&rsrc, de2 + 0u, rsrc_rva + (uint32_t)off_b2_de_data);
        t7b_patch_u32(&rsrc, de2 + 4u, (uint32_t)sz_b2_de);

        /* Payload 3: Block 1879 EN 0x0409 (slot 2 = ID 30050) */
        off_b2_en_data = rsrc.len;
        t7b_u16(&rsrc, 0u);
        t7b_u16(&rsrc, 0u);
        t7b_utf16_ascii(&rsrc, "SYNTH_MSG %0");
        for (slot = 3; slot < 16; slot++) t7b_u16(&rsrc, 0u);
        sz_b2_en = rsrc.len - off_b2_en_data;
        t7b_patch_u32(&rsrc, de3 + 0u, rsrc_rva + (uint32_t)off_b2_en_data);
        t7b_patch_u32(&rsrc, de3 + 4u, (uint32_t)sz_b2_en);
    }

    /* --- Build PE headers --- */
    /* DOS header (0x40 bytes), e_lfanew = 0x40 */
    t7b_put(pe, "MZ", 2u);
    t7b_zeros(pe, 0x3Au);
    t7b_u32(pe, 0x40u);

    /* PE signature + COFF header (24 bytes) */
    opt_hdr_size = is_pe64 ? 0xF0u : 0xE0u;
    t7b_put(pe, "PE\0\0", 4u);
    t7b_u16(pe, is_pe64 ? 0x8664u : 0x014Cu);
    t7b_u16(pe, 1u); /* NumberOfSections = 1 */
    t7b_u32(pe, 0u); t7b_u32(pe, 0u); t7b_u32(pe, 0u);
    t7b_u16(pe, (uint16_t)opt_hdr_size);
    t7b_u16(pe, 0x2102u); /* Characteristics (DLL) */

    /* Optional header */
    {
        size_t opt_start = pe->len;
        t7b_zeros(pe, opt_hdr_size);
        pe->data[opt_start + 0u] = is_pe64 ? 0x0Bu : 0x0Bu;
        pe->data[opt_start + 1u] = is_pe64 ? 0x02u : 0x01u;
        {
            size_t n_rva_off = opt_start + (is_pe64 ? 108u : 92u);
            size_t dd_off    = opt_start + (is_pe64 ? 112u : 96u);
            t7b_patch_u32(pe, n_rva_off, 16u);
            if (!zero_data_dir) {
                t7b_patch_u32(pe, dd_off + 16u, rsrc_rva);
                t7b_patch_u32(pe, dd_off + 20u, (uint32_t)rsrc.len);
            }
        }
    }

    /* Section table: 1 section ".rsrc\0\0\0" (40 bytes) */
    t7b_put(pe, ".rsrc\0\0\0", 8u);
    t7b_u32(pe, (uint32_t)rsrc.len); /* VirtualSize */
    t7b_u32(pe, rsrc_rva);           /* VirtualAddress */
    t7b_u32(pe, (uint32_t)rsrc.len); /* SizeOfRawData */
    t7b_u32(pe, rsrc_raw);           /* PointerToRawData */
    t7b_zeros(pe, 16u);

    /* Pad to rsrc_raw (0x200) and append .rsrc bytes */
    OW_ASSERT(pe->len <= rsrc_raw);
    t7b_zeros(pe, rsrc_raw - pe->len);
    t7b_put(pe, rsrc.data, rsrc.len);
    t7b_free(&rsrc);
}

/* Build a minimal synthetic .MIS whose tick-0 trigger fires 3 actions:
 *   0: kind=13 (Set Counter 0 = 7)
 *   1: kind=0  (Display Text p0=60 -> resource ID 29990 + 60 = 30050)
 *   2: kind=0  (Display Text p0=61 -> resource ID 29990 + 61 = 30051, absent)
 */
static void build_synthetic_res_mis(t7_buf *b)
{
    int i;
    memset(b, 0, sizeof(*b));
    t7b_pstr(b, "Mission Builder v1.9");
    t7b_pstr(b, "ResTest");
    t7b_i32(b, 0);
    t7b_pstr(b, "ResOp");
    t7b_i32(b, 4); t7b_i32(b, 0); t7b_u8(b, 0x1Fu); t7b_i32(b, 1);
    t7b_i32(b, -1); t7b_i32(b, -1); t7b_i32(b, -1);
    t7b_i32(b, 1);
    for (i = 0; i < 5; i++) t7b_i32(b, 0);
    t7b_pstr(b, "synth.dpc"); t7b_u16(b, 1u); t7b_i32(b, 0); t7b_zeros(b, 12u);
    t7b_i32(b, 0); t7b_i32(b, 0); t7b_i32(b, 0);
    t7b_i32(b, 2000); t7b_i32(b, 2000); t7b_i32(b, 0);
    for (i = 0; i < 6; i++) { t7b_i32(b, (i % 2 == 0) ? 32000 : -32000); t7b_i32(b, 0); }
    t7b_zeros(b, 48u);
    t7b_pstr(b, ""); t7b_pstr(b, ""); t7b_pstr(b, ""); t7b_pstr(b, "");
    t7b_zeros(b, 32u);
    t7b_i32(b, 2000); t7b_i32(b, 2000); t7b_i32(b, 0); t7b_i32(b, 0); t7b_pstr(b, "");
    t7b_zeros(b, 12u);
    t7b_pstr(b, "Res Ready"); t7b_pstr(b, ""); t7b_pstr(b, ""); t7b_pstr(b, ""); t7b_pstr(b, "");
    /* 0 flags, 1 counter (counter 0 initial value = 7) */
    t7b_i32(b, 0);
    t7b_i32(b, 1);
    t7b_pstr(b, "C0"); t7b_i32(b, 7);

    /* 1 Trigger: kind=5 (time == 0s -> fires at tick 0) */
    t7b_i32(b, 1);
    t7b_pstr(b, "StartMsg");
    t7b_i32(b, 5); t7b_i32(b, 0); t7b_i32(b, 0); t7b_i32(b, 0); t7b_i32(b, 0);

    /* 2 Actions bound to trigger 0:
     *   0: kind=0 (Text) p0=60 -> ID 30050 ("SYNTH_MSG %0" -> "SYNTH_MSG 7")
     *   1: kind=0 (Text) p0=61 -> ID 30051 (absent -> "[RES#30051]") */
    t7b_i32(b, 2);
    t7b_pstr(b, "Msg1"); t7b_i32(b, 0); t7b_i32(b, 0); t7b_i32(b, 60); t7b_i32(b, 0); t7b_i32(b, 0); t7b_i32(b, 0);
    t7b_pstr(b, "Msg2"); t7b_i32(b, 0); t7b_i32(b, 0); t7b_i32(b, 61); t7b_i32(b, 0); t7b_i32(b, 0); t7b_i32(b, 0);

    /* 0 nav points, 0 timers, 1 player unit, 0 pickups */
    t7b_i32(b, 0);
    t7b_i32(b, 0);
    t7b_i32(b, 1);
    t7b_pstr(b, "Pilot"); t7b_i32(b, 1); t7b_i32(b, 5); t7b_pstr(b, "inf_ma.dpc");
    t7b_u16(b, 100u); t7b_i32(b, 0);
    t7b_i32(b, 0); t7b_i32(b, 0); t7b_i32(b, 0); t7b_i32(b, 0); t7b_i32(b, 0); t7b_i32(b, 0);
    t7b_i32(b, 0); t7b_u8(b, 0x21u); t7b_zeros(b, 8u); t7b_i32(b, 0);
    t7b_i32(b, 0);
}

static void write_bytes_file(const char *path, const uint8_t *data, size_t len)
{
    FILE *f = fopen(path, "wb");
    OW_ASSERT(f != NULL);
    OW_ASSERT_EQ_INT((int)fwrite(data, 1u, len, f), (int)len);
    fclose(f);
}

/* ---------------------------------------------------------------------------
 * Test 1: Synthetic PE32/PE32+ RT_STRING Parser, Adversarial Fixtures & Sim
 * --------------------------------------------------------------------------- */

static void test_pe_rsrc_synthetic_and_adversarial(void)
{
    t7_buf pe;
    ow_pe_string_table *tbl = NULL;
    const char *s;

    /* 1a. Valid synthetic PE32 */
    build_synthetic_pe_rsrc(&pe, 0, 0);
    OW_ASSERT_EQ_INT(ow_pe_string_table_parse(pe.data, pe.len, &tbl), 0);
    OW_ASSERT_EQ_U32(ow_pe_string_table_count(tbl), 7u);
    OW_ASSERT_EQ_U32(ow_pe_string_table_min_id(tbl), 1u);
    OW_ASSERT_EQ_U32(ow_pe_string_table_max_id(tbl), 30050u);

    OW_ASSERT(ow_pe_string_table_get(tbl, 0u) == NULL);
    OW_ASSERT(ow_pe_string_table_get(tbl, 2u) == NULL);
    OW_ASSERT(ow_pe_string_table_get(tbl, 9999u) == NULL);

    s = ow_pe_string_table_get(tbl, 1u);
    OW_ASSERT(s != NULL);
    OW_ASSERT_STREQ(s, "Alpha Unit");

    s = ow_pe_string_table_get(tbl, 3u);
    OW_ASSERT(s != NULL);
    OW_ASSERT_STREQ(s, "Caf\xC3\xA9");

    s = ow_pe_string_table_get(tbl, 4u);
    OW_ASSERT(s != NULL);
    OW_ASSERT_STREQ(s, "\xE2\x98\x85");

    s = ow_pe_string_table_get(tbl, 5u);
    OW_ASSERT(s != NULL);
    OW_ASSERT_STREQ(s, "\xF0\x9F\x9A\x80");

    s = ow_pe_string_table_get(tbl, 6u);
    OW_ASSERT(s != NULL);
    OW_ASSERT_STREQ(s, "\xEF\xBF\xBD" "A");

    s = ow_pe_string_table_get(tbl, 7u);
    OW_ASSERT(s != NULL);
    OW_ASSERT_STREQ(s, "\xEF\xBF\xBD" "B");

    /* English 0x0409 must beat 0x0407 */
    s = ow_pe_string_table_get(tbl, 30050u);
    OW_ASSERT(s != NULL);
    OW_ASSERT_STREQ(s, "SYNTH_MSG %0");
    ow_pe_string_table_free(tbl);
    tbl = NULL;
    t7b_free(&pe);

    /* 1b. Valid PE32+ with DataDirectory[2]=0 (must fall back to .rsrc section!) */
    build_synthetic_pe_rsrc(&pe, 1, 1);
    OW_ASSERT_EQ_INT(ow_pe_string_table_parse(pe.data, pe.len, &tbl), 0);
    OW_ASSERT_EQ_U32(ow_pe_string_table_count(tbl), 7u);
    OW_ASSERT_STREQ(ow_pe_string_table_get(tbl, 30050u), "SYNTH_MSG %0");
    ow_pe_string_table_free(tbl);
    tbl = NULL;
    t7b_free(&pe);

    /* 1c. Adversarial malformed / truncated / OOB / cyclic fixtures */
    {
        uint8_t tiny[16] = { 'M', 'Z' };
        OW_ASSERT(ow_pe_string_table_parse(NULL, 0u, &tbl) < 0);
        OW_ASSERT(ow_pe_string_table_parse(tiny, sizeof(tiny), &tbl) < 0);
    }

    /* Bad DOS magic */
    build_synthetic_pe_rsrc(&pe, 0, 0);
    pe.data[0] = 'X';
    OW_ASSERT(ow_pe_string_table_parse(pe.data, pe.len, &tbl) < 0);
    t7b_free(&pe);

    /* OOB e_lfanew */
    build_synthetic_pe_rsrc(&pe, 0, 0);
    t7b_patch_u32(&pe, 0x3Cu, 0x7FFFFFF0u);
    OW_ASSERT(ow_pe_string_table_parse(pe.data, pe.len, &tbl) < 0);
    t7b_free(&pe);

    /* Bad PE signature */
    build_synthetic_pe_rsrc(&pe, 0, 0);
    pe.data[0x40] = 'Q';
    OW_ASSERT(ow_pe_string_table_parse(pe.data, pe.len, &tbl) < 0);
    t7b_free(&pe);

    /* 0 sections and 200 sections */
    build_synthetic_pe_rsrc(&pe, 0, 0);
    pe.data[0x46] = 0u; pe.data[0x47] = 0u;
    OW_ASSERT(ow_pe_string_table_parse(pe.data, pe.len, &tbl) < 0);
    pe.data[0x46] = 200u; pe.data[0x47] = 0u;
    OW_ASSERT(ow_pe_string_table_parse(pe.data, pe.len, &tbl) < 0);
    t7b_free(&pe);

    /* Truncated file inside .rsrc payload */
    build_synthetic_pe_rsrc(&pe, 0, 0);
    OW_ASSERT(ow_pe_string_table_parse(pe.data, 0x210u, &tbl) < 0 ||
              ow_pe_string_table_count(tbl) == 0u);
    ow_pe_string_table_free(tbl);
    tbl = NULL;
    t7b_free(&pe);

    /* Cyclic resource directory (Root -> Type 6 -> points back to offset 0!) */
    build_synthetic_pe_rsrc(&pe, 0, 0);
    /* Root entry[0] at 0x200 + 16: ID=6, OffsetToData at 0x200 + 20 */
    t7b_patch_u32(&pe, 0x200u + 20u, 0x80000000u | 0u);
    OW_ASSERT(ow_pe_string_table_parse(pe.data, pe.len, &tbl) < 0);
    ow_pe_string_table_free(tbl);
    tbl = NULL;
    t7b_free(&pe);

    /* OOB UTF-16LE string length inside RT_STRING block (must reject cleanly) */
    build_synthetic_pe_rsrc(&pe, 0, 0);
    {
        /* Locate "Alpha Unit" UTF-16LE length word (0x000A) and corrupt to 0x7FFF */
        size_t p;
        int patched = 0;
        for (p = 0x200u; p + 6u < pe.len; p++) {
            if (pe.data[p] == 0x0Au && pe.data[p + 1u] == 0x00u &&
                pe.data[p + 2u] == 'A' && pe.data[p + 3u] == 0x00u &&
                pe.data[p + 4u] == 'l' && pe.data[p + 5u] == 0x00u) {
                pe.data[p] = 0xFFu;
                pe.data[p + 1u] = 0x7Fu;
                patched = 1;
                break;
            }
        }
        OW_ASSERT_EQ_INT(patched, 1);
        /* Fail-closed: corrupt UTF-16LE length exceeding RT_STRING block must reject cleanly */
        OW_ASSERT(ow_pe_string_table_parse(pe.data, pe.len, &tbl) < 0);
        OW_ASSERT(tbl == NULL);
    }
    t7b_free(&pe);

    /* 1d. Sim runtime fallback [RES#30050] vs loaded synthetic owres.dll via ow_vfs */
    {
        const char *base_tmp = getenv("OW_TEST_TEMP_DIR");
        char tmp_dir[512], misn_dir[600], mis_path[640], dll_path[640];
        t7_buf mis_buf, pe_buf;
        ow_game_config cfg;
        ow_game *game = NULL;
        const ow_sim *sim;

        if (base_tmp == NULL || base_tmp[0] == '\0') base_tmp = "/tmp";
        (void)ow_t7_mkdir(base_tmp);
        snprintf(tmp_dir, sizeof(tmp_dir), "%s/ow_item7_pe_vfs", base_tmp);
        snprintf(misn_dir, sizeof(misn_dir), "%s/misn", tmp_dir);
        snprintf(mis_path, sizeof(mis_path), "%s/restest.mis", misn_dir);
        snprintf(dll_path, sizeof(dll_path), "%s/owres.dll", tmp_dir);
        (void)ow_t7_mkdir(tmp_dir);
        (void)ow_t7_mkdir(misn_dir);
        (void)remove(dll_path);

        build_synthetic_res_mis(&mis_buf);
        write_bytes_file(mis_path, mis_buf.data, mis_buf.len);
        t7b_free(&mis_buf);

        /* Pass 1: WITHOUT owres.dll -> graceful [RES#<id>] fallback */
        ow_game_config_defaults(&cfg);
        cfg.game_dir      = tmp_dir;
        cfg.headless      = 1;
        cfg.enable_audio  = 0;
        cfg.enable_input  = 0;
        cfg.renderer_name = "none";
        OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
        OW_ASSERT(ow_game_res_strings(game) == NULL);
        OW_ASSERT_EQ_INT(ow_game_load_mission(game, "restest", NULL, 1u), 0);
        /* The mission clock ported in #23 fires its first pulse after one second,
         * so step two seconds before expecting text. */
        { uint32_t st; for (st = 0u; st < 60u; st++) OW_ASSERT_EQ_INT(ow_game_step(game, 33u), 0); }
        sim = ow_game_sim_const(game);
        OW_ASSERT(sim->text_log_count >= 2u);
        OW_ASSERT_STREQ(sim->text_log[0], "[RES#30050]");
        OW_ASSERT_STREQ(sim->text_log[1], "[RES#30051]");
        ow_game_destroy(game);
        game = NULL;

        /* Pass 2: WITH synthetic owres.dll -> ID 30050 resolves + %0 -> 7; absent 30051 falls back */
        build_synthetic_pe_rsrc(&pe_buf, 0, 0);
        write_bytes_file(dll_path, pe_buf.data, pe_buf.len);
        t7b_free(&pe_buf);

        OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
        OW_ASSERT(ow_game_res_strings(game) != NULL);
        OW_ASSERT_EQ_U32(ow_pe_string_table_count(ow_game_res_strings(game)), 7u);
        OW_ASSERT_EQ_INT(ow_game_load_mission(game, "restest", NULL, 1u), 0);
        /* The mission clock ported in #23 fires its first pulse after one second,
         * so step two seconds before expecting text. */
        { uint32_t st; for (st = 0u; st < 60u; st++) OW_ASSERT_EQ_INT(ow_game_step(game, 33u), 0); }
        sim = ow_game_sim_const(game);
        OW_ASSERT(sim->text_log_count >= 2u);
        OW_ASSERT_STREQ(sim->text_log[0], "SYNTH_MSG 7");
        OW_ASSERT_STREQ(sim->text_log[1], "[RES#30051]");
        ow_game_destroy(game);

        (void)remove(dll_path);
        (void)remove(mis_path);
        (void)ow_t7_rmdir(misn_dir);
        (void)ow_t7_rmdir(tmp_dir);
    }

    printf("  PASS synthetic PE32/PE32+ RT_STRING + adversarial + VFS sim resolution\n");
}

/* ---------------------------------------------------------------------------
 * Test 2: Real GOG owres.dll + Rag01/Mik01 Resolution (Zero Retail Strings!)
 * --------------------------------------------------------------------------- */

/* ASCII case-insensitive equality (the labels are ASCII) */
static int t_str_ieq(const char *a, const char *b)
{
    for (;; a++, b++) {
        int ca = (unsigned char)*a, cb = (unsigned char)*b;
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return 0;
        if (ca == 0) return 1;
    }
}

static void test_real_gog_owres_and_missions(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    ow_vfs *vfs = NULL;
    ow_pe_string_table *tbl = NULL;
    const char *s30050;
    char hex[OW_SHA256_HEX_SIZE];
    /* Exact SHA-256 of retail owres.dll ID 30050 UTF-8 bytes (len 61) */
    static const char k_sha_30050[] =
        "f5a3118dbba9688674c7bf25979cb03c6de8f4c359ec07bbb7b2fff491b45dbf";
    static const uint32_t k_hud_weap_ids[] = {
        1301u, 120u, 101u, 102u, 122u, 100u, 110u, 111u, 112u,
        104u,  106u, 107u, 105u, 197u, 121u, 123u, 103u, 25u
    };
    size_t i;

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("  SKIP real GOG owres.dll test (OW_TEST_GAME_DIR unset)\n");
        return;
    }

    OW_ASSERT_EQ_INT(ow_vfs_mount(&vfs, game_dir, NULL), OW_VFS_OK);
    OW_ASSERT_EQ_INT(ow_pe_string_table_load_vfs(vfs, "owres.dll", &tbl), 0);
    OW_ASSERT_EQ_U32(ow_pe_string_table_count(tbl), 1698u);
    OW_ASSERT_EQ_U32(ow_pe_string_table_min_id(tbl), 1u);
    OW_ASSERT_EQ_U32(ow_pe_string_table_max_id(tbl), 31294u);

    s30050 = ow_pe_string_table_get(tbl, 30050u);
    OW_ASSERT(s30050 != NULL);
    OW_ASSERT_EQ_INT((int)strlen(s30050), 61);
    ow_sha256_hex(s30050, 61u, hex);
    OW_ASSERT_STREQ(hex, k_sha_30050);

    for (i = 0u; i < sizeof(k_hud_weap_ids) / sizeof(k_hud_weap_ids[0]); i++) {
        const char *ws = ow_pe_string_table_get(tbl, k_hud_weap_ids[i]);
        OW_ASSERT(ws != NULL && ws[0] != '\0');
    }

    /* The weapon table stores owres.dll string IDs, not the game's names: every
     * name_res_id resolves, and no label in the table is a string in owres.dll
     * (case-insensitive), so a copied name cannot creep back in. */
    if (ow_weapon_get(0) != NULL) {
        uint32_t id;
        int wid;
        for (wid = 0; wid < (int)OW_COMBAT_WEAPON_COUNT; wid++) {
            const ow_weapon_spec *w = ow_weapon_get(wid);
            OW_ASSERT(w != NULL);
            if (w->name_res_id != 0u) {
                const char *ws = ow_pe_string_table_get(tbl, w->name_res_id);
                OW_ASSERT(ws != NULL && ws[0] != '\0');
            }
        }
        for (id = ow_pe_string_table_min_id(tbl); id <= ow_pe_string_table_max_id(tbl); id++) {
            const char *rs = ow_pe_string_table_get(tbl, id);
            if (rs == NULL) {
                continue;
            }
            for (wid = 0; wid < (int)OW_COMBAT_WEAPON_COUNT; wid++) {
                OW_ASSERT(!t_str_ieq(ow_weapon_get(wid)->name, rs));
            }
        }
    } else {
        printf("  SKIP weapon-label check (combat module not built)\n");
    }

    /* Load Rag01 and Mik01 via ow_game and verify live resolution (zero [RES#...]) */
    {
        ow_game_config cfg;
        ow_game *game = NULL;
        const ow_sim *sim;
        uint32_t a, m;
        int found_30050_in_rag01 = 0;

        ow_game_config_defaults(&cfg);
        cfg.game_dir      = game_dir;
        cfg.headless      = 1;
        cfg.enable_audio  = 0;
        cfg.enable_input  = 0;
        cfg.renderer_name = "none";
        OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
        OW_ASSERT(ow_game_res_strings(game) != NULL);
        OW_ASSERT_EQ_U32(ow_pe_string_table_count(ow_game_res_strings(game)), 1698u);

        /* Rag01 */
        OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Rag01", NULL, 42u), 0);
        for (m = 0u; m < 60u; m++) OW_ASSERT_EQ_INT(ow_game_step(game, 33u), 0);
        sim = ow_game_sim_const(game);
        OW_ASSERT(sim->text_log_count >= 4u);
        for (m = 0u; m < sim->text_log_count; m++) {
            OW_ASSERT(sim->text_log[m][0] != '\0');
            OW_ASSERT(strstr(sim->text_log[m], "[RES#") == NULL);
            if (strlen(sim->text_log[m]) == 61u) {
                ow_sha256_hex(sim->text_log[m], 61u, hex);
                if (strcmp(hex, k_sha_30050) == 0) {
                    found_30050_in_rag01 = 1;
                }
            }
        }
        OW_ASSERT_EQ_INT(found_30050_in_rag01, 1);

        /* Verify every Action kind=0 text resource ID (p1 == 0 && p0 >= 5) in Rag01 resolves in owres.dll */
        for (a = 0u; a < sim->mission.action_count; a++) {
            const ow_mis_action *ac = &sim->mission.actions[a];
            if (ac->kind == 0u && ac->params[1] == 0 && ac->params[0] >= 5) {
                uint32_t rid = 29990u + (uint32_t)ac->params[0];
                const char *rs = ow_pe_string_table_get(tbl, rid);
                OW_ASSERT(rs != NULL && rs[0] != '\0');
            }
        }

        /* Mik01 */
        OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Mik01", NULL, 42u), 0);
        for (m = 0u; m < 60u; m++) OW_ASSERT_EQ_INT(ow_game_step(game, 33u), 0);
        sim = ow_game_sim_const(game);
        OW_ASSERT(sim->text_log_count >= 1u);
        for (m = 0u; m < sim->text_log_count; m++) {
            OW_ASSERT(sim->text_log[m][0] != '\0');
            OW_ASSERT(strstr(sim->text_log[m], "[RES#") == NULL);
        }
        for (a = 0u; a < sim->mission.action_count; a++) {
            const ow_mis_action *ac = &sim->mission.actions[a];
            if (ac->kind == 0u && ac->params[1] == 0 && ac->params[0] >= 5) {
                uint32_t rid = 29990u + (uint32_t)ac->params[0];
                const char *rs = ow_pe_string_table_get(tbl, rid);
                OW_ASSERT(rs != NULL && rs[0] != '\0');
            }
        }

        ow_game_destroy(game);
    }

    ow_pe_string_table_free(tbl);
    ow_vfs_unmount(vfs);
    printf("  PASS GOG owres.dll (1698 strings, 1..31294, ID 30050 SHA-256 match, Rag01/Mik01 0 [RES#])\n");
}

/* ---------------------------------------------------------------------------
 * Test 3: Synthetic .SPT Extended Parser & .PCX Decoder (Normal + Adversarial)
 * --------------------------------------------------------------------------- */

static void build_synthetic_pcx_24bit(t7_buf *b, uint16_t w, uint16_t h,
                                      uint8_t r, uint8_t g, uint8_t bl)
{
    uint16_t y, x;
    memset(b, 0, sizeof(*b));
    /* 128-byte PCX header */
    t7b_u8(b, 0x0Au); /* manufacturer */
    t7b_u8(b, 5u);    /* version */
    t7b_u8(b, 1u);    /* RLE encoding */
    t7b_u8(b, 8u);    /* bits per pixel */
    t7b_u16(b, 0u); t7b_u16(b, 0u);
    t7b_u16(b, (uint16_t)(w - 1u)); t7b_u16(b, (uint16_t)(h - 1u));
    t7b_u16(b, 72u); t7b_u16(b, 72u);
    t7b_zeros(b, 48u);
    t7b_u8(b, 0u);    /* reserved */
    t7b_u8(b, 3u);    /* nplanes = 3 (24-bit RGB) */
    t7b_u16(b, w);    /* bytes_per_line */
    t7b_u16(b, 1u);   /* palette_info */
    t7b_zeros(b, 58u);
    OW_ASSERT_EQ_INT((int)b->len, 128);

    for (y = 0u; y < h; y++) {
        uint8_t ch[3] = { r, g, bl };
        int p;
        for (p = 0; p < 3; p++) {
            for (x = 0u; x < w; x++) {
                uint8_t v = ch[p];
                if (v >= 0xC0u) t7b_u8(b, 0xC1u);
                t7b_u8(b, v);
            }
        }
    }
}

static void build_synthetic_pcx_8bit(t7_buf *b, uint16_t w, uint16_t h,
                                     uint8_t idx, uint8_t r, uint8_t g, uint8_t bl)
{
    uint16_t y;
    int c;
    memset(b, 0, sizeof(*b));
    t7b_u8(b, 0x0Au); t7b_u8(b, 5u); t7b_u8(b, 1u); t7b_u8(b, 8u);
    t7b_u16(b, 0u); t7b_u16(b, 0u);
    t7b_u16(b, (uint16_t)(w - 1u)); t7b_u16(b, (uint16_t)(h - 1u));
    t7b_u16(b, 72u); t7b_u16(b, 72u);
    t7b_zeros(b, 48u);
    t7b_u8(b, 0u);
    t7b_u8(b, 1u);    /* nplanes = 1 (8-bit indexed) */
    t7b_u16(b, w);
    t7b_u16(b, 1u);
    t7b_zeros(b, 58u);
    OW_ASSERT_EQ_INT((int)b->len, 128);

    for (y = 0u; y < h; y++) {
        /* RLE run of w pixels with value idx */
        t7b_u8(b, (uint8_t)(0xC0u | (uint8_t)w));
        t7b_u8(b, idx);
    }
    /* VGA 256-color EOF palette */
    t7b_u8(b, 0x0Cu);
    for (c = 0; c < 256; c++) {
        if (c == (int)idx) {
            t7b_u8(b, r); t7b_u8(b, g); t7b_u8(b, bl);
        } else {
            t7b_u8(b, 0u); t7b_u8(b, 0u); t7b_u8(b, 0u);
        }
    }
}

static void test_synthetic_spt_and_pcx(void)
{
    static const char k_synth_spt[] =
        "DB \"shelldb\\synth.ff\"\n"
        "BACKGROUND \"shelldb\\synth\\bg.pcx\"\n"
        "IMAGE_FILE \"shelldb\\synth\\b0.pcx\"\n"
        "IMAGE_FILE \"shelldb\\synth\\b1.pcx\"\n"
        "IMAGE_FILE \"shelldb\\synth\\bf.pcx\"\n"
        "BUTTON 100\n"
        "  LOCATION 10 20\n"
        "  PICTURE #0 #1\n"
        "  FOCUS_PICTURE #2 5 10\n"
        "  HOTSPOTRECT 10 20 100 40\n"
        "  BELOW 200\n"
        "  ABOVE 300\n"
        "END\n"
        "LISTBOX 200\n"
        "  LOCATION 150 50\n"
        "  DIMENSIONS 200 120\n"
        "  TEXT_COLOR 64 240 96\n"
        "  SCROLLBAR 201\n"
        "    LOCATION 350 50\n"
        "    DIMENSIONS 16 120\n"
        "  END\n"
        "  ABOVE 100\n"
        "  BELOW 300\n"
        "END\n"
        "TOGGLE 300\n"
        "  LOCATION 10 100\n"
        "  GROUP 1\n"
        "  SELECTED #0 #1\n"
        "  HOTSPOT 50 100 90 140 50 180 10 140\n"
        "  ABOVE 200\n"
        "  BELOW 100\n"
        "END\n"
        "ANIMATION 400 \"anim\" 6\n"
        "  LOCATION 400 20\n"
        "END\n"
        "RUNANIMATION 1 400 12\n"
        "END\n";
    ow_spt_screen scr;
    const ow_spt_control *c0, *c1, *c2, *c3;
    t7_buf pcx;
    ow_pcx_image img;

    OW_ASSERT_EQ_INT(ow_spt_parse(k_synth_spt, strlen(k_synth_spt), &scr), 0);
    OW_ASSERT_STREQ(scr.db_path, "shelldb\\synth.ff");
    OW_ASSERT_STREQ(scr.background, "shelldb\\synth\\bg.pcx");
    OW_ASSERT_EQ_U32(scr.image_count, 3u);
    OW_ASSERT_STREQ(scr.image_files[0], "shelldb\\synth\\b0.pcx");
    OW_ASSERT_STREQ(scr.image_files[2], "shelldb\\synth\\bf.pcx");
    OW_ASSERT_EQ_U32(scr.control_count, 4u);

    c0 = &scr.controls[0];
    OW_ASSERT_EQ_INT(c0->id, 100);
    OW_ASSERT_STREQ(c0->kind, "BUTTON");
    OW_ASSERT_EQ_INT(c0->pic_idx[0], 0);
    OW_ASSERT_EQ_INT(c0->pic_idx[1], 1);
    OW_ASSERT_EQ_INT(c0->focus_pic_idx, 2);
    OW_ASSERT_EQ_INT(c0->focus_x, 5);
    OW_ASSERT_EQ_INT(c0->focus_y, 10);
    OW_ASSERT_EQ_INT(c0->has_hotspot_rect, 1);
    OW_ASSERT_EQ_INT(c0->nav_below, 200);
    OW_ASSERT_EQ_INT(c0->nav_above, 300);
    OW_ASSERT_EQ_INT(ow_spt_control_hit_test(c0, 50, 40), 1);
    OW_ASSERT_EQ_INT(ow_spt_control_hit_test(c0, 200, 40), 0);

    /* LISTBOX 200 with nested SCROLLBAR must preserve ABOVE/BELOW parsed after nested END */
    c1 = &scr.controls[1];
    OW_ASSERT_EQ_INT(c1->id, 200);
    OW_ASSERT_STREQ(c1->kind, "LISTBOX");
    OW_ASSERT_EQ_INT(c1->has_text_rgb, 1);
    OW_ASSERT_EQ_INT((int)c1->text_rgb[0], 64);
    OW_ASSERT_EQ_INT((int)c1->text_rgb[1], 240);
    OW_ASSERT_EQ_INT((int)c1->text_rgb[2], 96);
    OW_ASSERT_EQ_INT(c1->nav_above, 100);
    OW_ASSERT_EQ_INT(c1->nav_below, 300);

    /* TOGGLE 300 with diamond polygon HOTSPOT */
    c2 = &scr.controls[2];
    OW_ASSERT_EQ_INT(c2->id, 300);
    OW_ASSERT_EQ_INT(c2->group_id, 1);
    OW_ASSERT_EQ_INT(c2->sel_pic_idx[0], 0);
    OW_ASSERT_EQ_INT(c2->sel_pic_idx[1], 1);
    OW_ASSERT_EQ_U32(c2->hotspot_poly_count, 4u);
    OW_ASSERT_EQ_INT(ow_spt_control_hit_test(c2, 50, 140), 1); /* diamond center */
    OW_ASSERT_EQ_INT(ow_spt_control_hit_test(c2, 12, 102), 0); /* outside corner */

    /* ANIMATION 400 + RUNANIMATION fps */
    c3 = &scr.controls[3];
    OW_ASSERT_EQ_INT(c3->id, 400);
    OW_ASSERT_STREQ(c3->kind, "ANIMATION");
    OW_ASSERT_STREQ(c3->anim_prefix, "anim");
    OW_ASSERT_EQ_INT(c3->anim_frames, 6);
    OW_ASSERT_EQ_INT(c3->anim_fps, 12);

    /* 24-bit 3-plane PCX decode */
    build_synthetic_pcx_24bit(&pcx, 4u, 3u, 0xD4u, 0x33u, 0xE2u);
    OW_ASSERT_EQ_INT(ow_pcx_decode(pcx.data, pcx.len, &img), 0);
    OW_ASSERT_EQ_INT(img.width, 4);
    OW_ASSERT_EQ_INT(img.height, 3);
    OW_ASSERT_EQ_INT((int)img.rgb24[0], 0xD4);
    OW_ASSERT_EQ_INT((int)img.rgb24[1], 0x33);
    OW_ASSERT_EQ_INT((int)img.rgb24[2], 0xE2);
    ow_pcx_free(&img);

    /* Adversarial PCX: bad magic, truncated header, truncated stream */
    pcx.data[0] = 0x00u;
    OW_ASSERT(ow_pcx_decode(pcx.data, pcx.len, &img) < 0);
    pcx.data[0] = 0x0Au;
    OW_ASSERT(ow_pcx_decode(pcx.data, 64u, &img) < 0);
    OW_ASSERT(ow_pcx_decode(pcx.data, 129u, &img) < 0);
    t7b_free(&pcx);

    /* 8-bit paletted PCX decode + missing palette marker rejection */
    build_synthetic_pcx_8bit(&pcx, 6u, 2u, 42u, 0x10u, 0x88u, 0xF0u);
    OW_ASSERT_EQ_INT(ow_pcx_decode(pcx.data, pcx.len, &img), 0);
    OW_ASSERT_EQ_INT(img.width, 6);
    OW_ASSERT_EQ_INT(img.height, 2);
    OW_ASSERT_EQ_INT((int)img.rgb24[0], 0x10);
    OW_ASSERT_EQ_INT((int)img.rgb24[1], 0x88);
    OW_ASSERT_EQ_INT((int)img.rgb24[2], 0xF0);
    ow_pcx_free(&img);

    /* Corrupt 0x0C palette marker -> must fail cleanly */
    pcx.data[pcx.len - 769u] = 0x00u;
    OW_ASSERT(ow_pcx_decode(pcx.data, pcx.len, &img) < 0);
    t7b_free(&pcx);

    printf("  PASS synthetic extended .SPT + 8-bit/24-bit .PCX + adversarial checks\n");
}

/* ---------------------------------------------------------------------------
 * Test 4: Classic .SPT Menu Navigation & Transitions (Real GOG shelldb/)
 * --------------------------------------------------------------------------- */

static void send_key(ow_shell *sh, ow_game *game, uint8_t dik)
{
    ow_shell_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = OW_SHELL_EVT_KEY_DOWN;
    ev.dik_code = dik;
    (void)ow_shell_handle_event(sh, game, &ev);
}

static void send_click(ow_shell *sh, ow_game *game, int32_t x, int32_t y)
{
    ow_shell_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = OW_SHELL_EVT_MOUSE_MOVE;
    ev.x = x;
    ev.y = y;
    (void)ow_shell_handle_event(sh, game, &ev);
    ev.type = OW_SHELL_EVT_MOUSE_DOWN;
    ev.button = 0;
    (void)ow_shell_handle_event(sh, game, &ev);
    ev.type = OW_SHELL_EVT_MOUSE_UP;
    (void)ow_shell_handle_event(sh, game, &ev);
}

static void test_real_gog_classic_spt_navigation(void)
{
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    ow_game_config cfg;
    ow_game *game = NULL;
    ow_shell *sh = NULL;
    char jbuf[1024];

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("  SKIP real GOG .SPT menu navigation (OW_TEST_GAME_DIR unset)\n");
        return;
    }

    ow_game_config_defaults(&cfg);
    cfg.game_dir      = game_dir;
    cfg.headless      = 0;
    cfg.offscreen     = 1;
    cfg.enable_audio  = 0;
    cfg.enable_input  = 0;
    cfg.renderer_name = "none";
    cfg.visual_mode   = OW_VMODE_CLASSIC_D3D;
    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
    sh = ow_game_shell(game);
    OW_ASSERT(sh != NULL);

    /* Enter MAIN_MENU and step once so .SPT runtime loads shelldb/MAIN.SPT */
    ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
    OW_ASSERT_EQ_INT(ow_shell_step(sh, game, 16u), 0);
    OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 0);
    OW_ASSERT(strstr(jbuf, "\"spt_active\":true") != NULL);
    OW_ASSERT(strstr(jbuf, "\"spt_script\":\"shelldb/MAIN.SPT\"") != NULL);
    OW_ASSERT(strstr(jbuf, "\"spt_focus_id\":100") != NULL);

    /* Follow MAIN.SPT BELOW ring: 100 -> 101 -> 102 -> 103 -> 301 -> 100 */
    send_key(sh, game, OW_DIK_DOWN);
    OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 0);
    OW_ASSERT(strstr(jbuf, "\"spt_focus_id\":101") != NULL);

    send_key(sh, game, OW_DIK_DOWN);
    OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 0);
    OW_ASSERT(strstr(jbuf, "\"spt_focus_id\":102") != NULL);

    send_key(sh, game, OW_DIK_DOWN);
    OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 0);
    OW_ASSERT(strstr(jbuf, "\"spt_focus_id\":103") != NULL);

    send_key(sh, game, OW_DIK_DOWN);
    OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 0);
    OW_ASSERT(strstr(jbuf, "\"spt_focus_id\":301") != NULL);

    /* LEFT/RIGHT on Exit (301) must never quit! */
    send_key(sh, game, OW_DIK_LEFT);
    send_key(sh, game, OW_DIK_RIGHT);
    OW_ASSERT_EQ_INT(ow_game_should_quit(game), 0);

    send_key(sh, game, OW_DIK_DOWN);
    OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 0);
    OW_ASSERT(strstr(jbuf, "\"spt_focus_id\":100") != NULL);

    /* Mouse click inside BUTTON 100 HOTSPOTRECT (51,143)+(124,52) -> CAMPAIGN (solo.spt) */
    send_click(sh, game, 110, 170);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(sh), (int)OW_SHELL_CAMPAIGN);
    OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 0);
    OW_ASSERT(strstr(jbuf, "\"spt_active\":true") != NULL);
    OW_ASSERT(strstr(jbuf, "\"spt_script\":\"shelldb/solo.spt\"") != NULL);

    /* Solo button 100 now resumes a saved pilot. A fresh pilot enters
     * training without a briefing. Visit New Game without writing a slot,
     * then use Instant Action for a guaranteed briefing and armory. */
    send_key(sh, game, OW_DIK_DOWN);
    send_key(sh, game, OW_DIK_RETURN);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(sh), (int)OW_SHELL_ENLIST);
    send_key(sh, game, OW_DIK_ESCAPE);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(sh), (int)OW_SHELL_CAMPAIGN);
    send_key(sh, game, OW_DIK_ESCAPE);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(sh), (int)OW_SHELL_MAIN_MENU);
    send_key(sh, game, OW_DIK_DOWN);
    send_key(sh, game, OW_DIK_RETURN);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(sh), (int)OW_SHELL_SKIRMISH);
    send_key(sh, game, OW_DIK_RETURN);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(sh), (int)OW_SHELL_BRIEFING);
    OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 0);
    OW_ASSERT(strstr(jbuf, "\"spt_active\":true") != NULL);
    OW_ASSERT(strstr(jbuf, "\"spt_script\":\"shelldb/BRIEFING.SPT\"") != NULL);

    /* BRIEFING.SPT button 100 offers the kit before deployment. */
    send_key(sh, game, OW_DIK_RETURN);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(sh), (int)OW_SHELL_LOADOUT);
    send_key(sh, game, OW_DIK_RETURN);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(sh), (int)OW_SHELL_IN_GAME);
    OW_ASSERT_EQ_INT(ow_game_sim_const(game)->loaded, 1);

    /* OPTIONS.SPT in classic mode */
    ow_shell_set_screen(sh, OW_SHELL_OPTIONS);
    OW_ASSERT_EQ_INT(ow_shell_step(sh, game, 16u), 0);
    OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 0);
    OW_ASSERT(strstr(jbuf, "\"spt_active\":true") != NULL);
    OW_ASSERT(strstr(jbuf, "\"spt_script\":\"shelldb/OPTIONS.SPT\"") != NULL);
    /* Its third button is the one for the keys and the mouse, which have a page of ours. */
    send_key(sh, game, OW_DIK_3);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(sh), (int)OW_SHELL_CONTROLS);
    OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 0);
    OW_ASSERT(strstr(jbuf, "\"screen\":\"controls\"") != NULL);
    OW_ASSERT(strstr(jbuf, "\"spt_active\":false") != NULL);
    send_key(sh, game, OW_DIK_ESCAPE);
    OW_ASSERT_EQ_INT((int)ow_shell_get_screen(sh), (int)OW_SHELL_OPTIONS);
    OW_ASSERT_EQ_INT(ow_shell_step(sh, game, 16u), 0);

    /* Switching to Enhanced visual mode deactivates classic .SPT screen cleanly */
    OW_ASSERT_EQ_INT(ow_game_set_visual_mode(game, OW_VMODE_ENHANCED, 1280, 720), 0);
    OW_ASSERT_EQ_INT(ow_shell_step(sh, game, 16u), 0);
    OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 0);
    OW_ASSERT(strstr(jbuf, "\"spt_active\":false") != NULL);

    /* Switching back to Classic Software re-enables classic .SPT screen */
    OW_ASSERT_EQ_INT(ow_game_set_visual_mode(game, OW_VMODE_CLASSIC_SW, 640, 480), 0);
    OW_ASSERT_EQ_INT(ow_shell_step(sh, game, 16u), 0);
    OW_ASSERT(ow_shell_serialize_state_json(sh, jbuf, sizeof(jbuf)) > 0);
    OW_ASSERT(strstr(jbuf, "\"spt_active\":true") != NULL);

    ow_game_destroy(game);
    printf("  PASS GOG classic .SPT menu navigation (MAIN, solo, IA -> BRIEFING -> LOADOUT -> IN_GAME, OPTIONS, Enhanced toggle)\n");
}

/* ---------------------------------------------------------------------------
 * Test 5: HUD Style Policy, DPC 6000/6010/6020 Art & Offscreen GL3 Captures
 * --------------------------------------------------------------------------- */

static void test_hud_style_policy_and_rendering(void)
{
    int32_t v = -1;
    const char *game_dir = getenv("OW_TEST_GAME_DIR");

    /* CLI string parsing checks */
    OW_ASSERT_EQ_INT(ow_parse_visual_mode_str("classic", &v), 0);
    OW_ASSERT_EQ_INT(v, OW_VMODE_CLASSIC_SW);
    OW_ASSERT_EQ_INT(ow_parse_visual_mode_str("classic_sw", &v), 0);
    OW_ASSERT_EQ_INT(v, OW_VMODE_CLASSIC_SW);
    OW_ASSERT_EQ_INT(ow_parse_visual_mode_str("classic_filtered", &v), 0);
    OW_ASSERT_EQ_INT(v, OW_VMODE_CLASSIC_D3D);
    OW_ASSERT_EQ_INT(ow_parse_visual_mode_str("classic_d3d", &v), 0);
    OW_ASSERT_EQ_INT(v, OW_VMODE_CLASSIC_D3D);
    OW_ASSERT_EQ_INT(ow_parse_visual_mode_str("enhanced", &v), 0);
    OW_ASSERT_EQ_INT(v, OW_VMODE_ENHANCED);
    OW_ASSERT(ow_parse_visual_mode_str("invalid_mode", &v) < 0);

    OW_ASSERT_EQ_INT(ow_parse_hud_style_str("auto", &v), 0);
    OW_ASSERT_EQ_INT(v, OW_HUD_STYLE_AUTO);
    OW_ASSERT_EQ_INT(ow_parse_hud_style_str("classic", &v), 0);
    OW_ASSERT_EQ_INT(v, OW_HUD_STYLE_CLASSIC);
    OW_ASSERT_EQ_INT(ow_parse_hud_style_str("original", &v), 0);
    OW_ASSERT_EQ_INT(v, OW_HUD_STYLE_CLASSIC);
    OW_ASSERT_EQ_INT(ow_parse_hud_style_str("enhanced", &v), 0);
    OW_ASSERT_EQ_INT(v, OW_HUD_STYLE_ENHANCED);
    OW_ASSERT(ow_parse_hud_style_str("bogus", &v) < 0);
    OW_ASSERT_STREQ(ow_hud_style_name(OW_HUD_STYLE_AUTO), "auto");
    OW_ASSERT_STREQ(ow_hud_style_name(OW_HUD_STYLE_CLASSIC), "classic");
    OW_ASSERT_STREQ(ow_hud_style_name(OW_HUD_STYLE_ENHANCED), "enhanced");

    /* Policy resolution via ow_hud */
    {
        ow_hud *hud = NULL;
        OW_ASSERT_EQ_INT(ow_hud_init(&hud, NULL), 0);
        ow_hud_set_style(hud, OW_HUD_STYLE_AUTO);
        ow_hud_set_visual_mode(hud, OW_VMODE_CLASSIC_SW);
        OW_ASSERT_EQ_INT(ow_hud_effective_style(hud), OW_HUD_STYLE_CLASSIC);
        ow_hud_set_visual_mode(hud, OW_VMODE_CLASSIC_D3D);
        OW_ASSERT_EQ_INT(ow_hud_effective_style(hud), OW_HUD_STYLE_CLASSIC);
        ow_hud_set_visual_mode(hud, OW_VMODE_ENHANCED);
        OW_ASSERT_EQ_INT(ow_hud_effective_style(hud), OW_HUD_STYLE_ENHANCED);

        ow_hud_set_style(hud, OW_HUD_STYLE_CLASSIC);
        ow_hud_set_visual_mode(hud, OW_VMODE_ENHANCED);
        OW_ASSERT_EQ_INT(ow_hud_effective_style(hud), OW_HUD_STYLE_CLASSIC);

        ow_hud_set_style(hud, OW_HUD_STYLE_ENHANCED);
        ow_hud_set_visual_mode(hud, OW_VMODE_CLASSIC_SW);
        OW_ASSERT_EQ_INT(ow_hud_effective_style(hud), OW_HUD_STYLE_ENHANCED);
        ow_hud_shutdown(hud);
    }

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("  SKIP real GOG DPC HUD art & GL3 render smoke (OW_TEST_GAME_DIR unset)\n");
        return;
    }

#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    {
        const char *cap_dir = getenv("OW_CAPTURE_DIR");
        int temp_caps = 0;
        ow_game_config cfg;
        ow_game *game = NULL;
        const ow_sim *sim;
        ow_shell *sh;
        char p_d3d_cls[512], p_d3d_enh[512], p_enh_enh[512], p_enh_cls[512];
        char p_spt_main[512], p_spt_opt[512], p_spt_brief[512], p_enh_main[512];
        ow_capture_receipt r_d3d_cls, r_d3d_enh, r_enh_enh, r_enh_cls;
        ow_capture_receipt r_spt_main, r_spt_opt, r_spt_brief, r_enh_main;
        uint32_t i;

        if (cap_dir == NULL || cap_dir[0] == '\0') {
            cap_dir = "/tmp";
            temp_caps = 1;
        } else {
            (void)ow_t7_mkdir(cap_dir);
        }

        ow_game_config_defaults(&cfg);
        cfg.game_dir      = game_dir;
        cfg.headless      = 0;
        cfg.offscreen     = 1;
        cfg.enable_audio  = 0;
        cfg.enable_input  = 0;
        cfg.renderer_name = "gl3";
        cfg.visual_mode   = OW_VMODE_CLASSIC_D3D;
        cfg.hud_style     = OW_HUD_STYLE_AUTO;
        OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
        OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Mik01", NULL, 42u), 0);

        /* Verify mik01.dpc extracted all 3 original HUD sprite tables (6000/6010/6020) */
        sim = ow_game_sim_const(game);
        OW_ASSERT_EQ_INT(sim->has_dpc, 1);
        OW_ASSERT_EQ_INT(sim->dpc.hud_art.has_panels, 1);
        OW_ASSERT_EQ_INT(sim->dpc.hud_art.has_weapons, 1);
        OW_ASSERT_EQ_INT(sim->dpc.hud_art.has_damage, 1);
        for (i = 0u; i < OW_DPC_HUD_PANEL_COUNT; i++) {
            OW_ASSERT_EQ_INT(sim->dpc.hud_art.panels[i].valid, 1);
        }
        for (i = 0u; i < OW_DPC_HUD_WEAPON_COUNT; i++) {
            OW_ASSERT_EQ_INT(sim->dpc.hud_art.weapons[i].valid, 1);
        }
        for (i = 0u; i < OW_DPC_HUD_DAMAGE_COUNT; i++) {
            OW_ASSERT_EQ_INT(sim->dpc.hud_art.damage[i].valid, 1);
        }

        (void)ow_game_step(game, 33u);

        snprintf(p_d3d_cls,   sizeof(p_d3d_cls),   "%s/i7_mik01_d3d_classic_hud.png", cap_dir);
        snprintf(p_d3d_enh,   sizeof(p_d3d_enh),   "%s/i7_mik01_d3d_enhanced_hud.png", cap_dir);
        snprintf(p_enh_enh,   sizeof(p_enh_enh),   "%s/i7_mik01_enh_enhanced_hud.png", cap_dir);
        snprintf(p_enh_cls,   sizeof(p_enh_cls),   "%s/i7_mik01_enh_classic_hud.png", cap_dir);
        snprintf(p_spt_main,  sizeof(p_spt_main),  "%s/i7_spt_main.png", cap_dir);
        snprintf(p_spt_opt,   sizeof(p_spt_opt),   "%s/i7_spt_options.png", cap_dir);
        snprintf(p_spt_brief, sizeof(p_spt_brief), "%s/i7_spt_briefing.png", cap_dir);
        snprintf(p_enh_main,  sizeof(p_enh_main),  "%s/i7_enh_main.png", cap_dir);

        /* Classic D3D: AUTO (classic HUD) vs explicit ENHANCED HUD -> must differ! */
        ow_game_set_hud_style(game, OW_HUD_STYLE_AUTO);
        OW_ASSERT_EQ_INT(ow_game_effective_hud_style(game), OW_HUD_STYLE_CLASSIC);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_d3d_cls, OW_VMODE_CLASSIC_D3D, 0, 0, &r_d3d_cls), 0);

        ow_game_set_hud_style(game, OW_HUD_STYLE_ENHANCED);
        OW_ASSERT_EQ_INT(ow_game_effective_hud_style(game), OW_HUD_STYLE_ENHANCED);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_d3d_enh, OW_VMODE_CLASSIC_D3D, 0, 0, &r_d3d_enh), 0);

        OW_ASSERT(r_d3d_cls.non_black_pct > 15.0f);
        OW_ASSERT(r_d3d_enh.non_black_pct > 15.0f);
        OW_ASSERT(strcmp(r_d3d_cls.sha256_hex, r_d3d_enh.sha256_hex) != 0);

        /* Enhanced 1280x720: AUTO (enhanced HUD) vs explicit CLASSIC HUD -> must differ! */
        ow_game_set_hud_style(game, OW_HUD_STYLE_AUTO);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_enh_enh, OW_VMODE_ENHANCED, 0, 0, &r_enh_enh), 0);
        ow_game_set_hud_style(game, OW_HUD_STYLE_CLASSIC);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_enh_cls, OW_VMODE_ENHANCED, 0, 0, &r_enh_cls), 0);

        OW_ASSERT(r_enh_enh.non_black_pct > 15.0f);
        OW_ASSERT(r_enh_cls.non_black_pct > 15.0f);
        OW_ASSERT(strcmp(r_enh_enh.sha256_hex, r_enh_cls.sha256_hex) != 0);

        /* Classic .SPT menu captures vs Enhanced menu capture */
        sh = ow_game_shell(game);
        OW_ASSERT(sh != NULL);
        ow_shell_set_screen(sh, OW_SHELL_MAIN_MENU);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_spt_main, OW_VMODE_CLASSIC_D3D, 0, 0, &r_spt_main), 0);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_enh_main, OW_VMODE_ENHANCED,    0, 0, &r_enh_main), 0);

        ow_shell_set_screen(sh, OW_SHELL_OPTIONS);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_spt_opt, OW_VMODE_CLASSIC_D3D, 0, 0, &r_spt_opt), 0);

        ow_shell_set_screen(sh, OW_SHELL_BRIEFING);
        OW_ASSERT_EQ_INT(ow_game_capture_frame(game, p_spt_brief, OW_VMODE_CLASSIC_D3D, 0, 0, &r_spt_brief), 0);

        OW_ASSERT(r_spt_main.non_black_pct > 25.0f);
        OW_ASSERT(r_spt_opt.non_black_pct > 25.0f);
        OW_ASSERT(r_spt_brief.non_black_pct > 25.0f);
        OW_ASSERT(r_enh_main.non_black_pct > 25.0f);
        OW_ASSERT(strcmp(r_spt_main.sha256_hex, r_enh_main.sha256_hex) != 0);
        OW_ASSERT(strcmp(r_spt_main.sha256_hex, r_spt_opt.sha256_hex) != 0);
        OW_ASSERT(strcmp(r_spt_main.sha256_hex, r_spt_brief.sha256_hex) != 0);

        printf("  PASS HUD & .SPT GL3 captures: d3d_cls=%.1f%% d3d_enh=%.1f%% enh_cls=%.1f%% "
               "spt_main=%.1f%% spt_opt=%.1f%% spt_brief=%.1f%%\n",
               (double)r_d3d_cls.non_black_pct, (double)r_d3d_enh.non_black_pct,
               (double)r_enh_cls.non_black_pct, (double)r_spt_main.non_black_pct,
               (double)r_spt_opt.non_black_pct, (double)r_spt_brief.non_black_pct);

        ow_game_destroy(game);
        if (temp_caps) {
            (void)remove(p_d3d_cls);
            (void)remove(p_d3d_enh);
            (void)remove(p_enh_enh);
            (void)remove(p_enh_cls);
            (void)remove(p_spt_main);
            (void)remove(p_spt_opt);
            (void)remove(p_spt_brief);
            (void)remove(p_enh_main);
        }
    }
#else
    printf("  SKIP GL3 HUD/.SPT render smoke (renderer disabled)\n");
#endif
}

int main(void)
{
    OW_RUN_TEST(test_pe_rsrc_synthetic_and_adversarial);
    OW_RUN_TEST(test_real_gog_owres_and_missions);
    OW_RUN_TEST(test_synthetic_spt_and_pcx);
    OW_RUN_TEST(test_real_gog_classic_spt_navigation);
    OW_RUN_TEST(test_hud_style_policy_and_rendering);
    OW_TEST_FINISH("phase4_owres_spt_hud");
}

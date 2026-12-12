/* tpc_load (0x4D3BE8): adds one .tpc file's textures to the global
 * table, transcribed from the GOG exe (format in tools/tpc_tool.py).
 *
 * Behaviour worth keeping exact:
 * - append==0 (the EDX argument) first frees the tracked palette
 *   allocations, zeroes the used entries and all four counters, and
 *   makes the return value the file timestamp instead of the first
 *   slot. The clearing happens before the magic/version checks, so
 *   a bad file with append==0 still empties the table.
 * - Bad "TCPM" magic or a version other than 0x43 returns -1.
 * - No table-bounds check: the original writes past slot 512 if the
 *   files say so, and the TIM id word is never looked at.
 * - The +0x18 "conversion" flag starts as !flag0x20 per texture; a
 *   first fix-up pass moves it from a palette-sharing texture to its
 *   palette owner and marks the sharer +0x14. The conversion pass
 *   (own-palette entries only, skipped entirely under Direct3D)
 *   then either replaces the palette through convert_palette (flag
 *   +0x18 set: counts a conversion, +0x14 set) or, when the display
 *   is 565, rewrites the 256 palette entries in place
 *   ((c & 0x7FE0) << 1 | (c & 0x1F)); both converted forms set the
 *   pixel mode to 9 when the display is 565. A final pass fills
 *   sharing entries' palette pointers from their (converted) owners. */
#include "owhook.h"
#include <string.h>

static uint32_t rd32(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

int32_t ow_tpc_load(ow_texture *table, int32_t *count,
                    int32_t *flag20_count, int32_t *converted_count,
                    int32_t *next_slot, const uint8_t *data,
                    int32_t append, const ow_tpc_ops *ops)
{
    uint32_t timestamp;
    int32_t file_count, first_slot, end_slot, slot;
    const uint8_t *rec;

    if (append == 0) {
        int32_t i;
        ops->free_tracked();
        for (i = 0; i < *count; i++)
            memset(&table[i], 0, sizeof table[i]);
        *flag20_count = 0;
        *converted_count = 0;
        *next_slot = 0;
        *count = 0;
    }

    if (rd32(data) != 0x4D504354u) /* "TCPM" */
        return -1;
    if (rd32(data + 4) != 0x43)
        return -1;
    timestamp = rd32(data + 8);
    file_count = (int32_t)rd32(data + 12);
    *count += file_count;
    first_slot = *next_slot;
    end_slot = first_slot + file_count;

    rec = data + 16;
    for (slot = first_slot; slot < end_slot; slot++) {
        ow_texture *t = &table[slot];
        uint32_t flags = rd32(rec + 8);
        uint32_t size = rd32(rec);
        uint32_t packed_wh;

        t->pixel_mode = flags & 3;
        if (flags & 8) {
            uint32_t pal_len = rd32(rec + 12) & ~3u;
            t->pixels = rec + 24 + pal_len;
            t->palette = (void *)(rec + 24);
            packed_wh = rd32(rec + 20 + pal_len);
            t->palette_owner = (uint32_t)slot;
            t->own_palette = 1;
        } else {
            t->pixels = rec + 28;
            t->palette = NULL;
            t->palette_owner = (uint32_t)(first_slot + (int32_t)rd32(rec + 12));
            t->own_palette = 0;
            packed_wh = rd32(rec + 24);
        }
        t->width = (uint16_t)(packed_wh * 2u);
        t->height = (packed_wh >> 16) & 0xFFFFu;
        t->see_through = (flags & 0x10) ? 1 : 0;
        if (flags & 0x20) {
            (*flag20_count)++;
            t->convert_pending = 0;
        } else {
            t->convert_pending = 1;
        }
        t->flag_40 = flags & 0x40;
        t->flag_80 = flags & 0x80;
        rec += 4 + (size & ~3u);
    }

    for (slot = first_slot; slot < end_slot; slot++) {
        ow_texture *t = &table[slot];
        t->palette_converted = 0;
        if (t->convert_pending == 1 && t->convert_pending != t->own_palette) {
            table[t->palette_owner].convert_pending = 1;
            t->convert_pending = 0;
            t->palette_converted = 1;
        }
    }

    for (slot = first_slot; slot < end_slot; slot++) {
        ow_texture *t = &table[slot];
        if (t->own_palette != 1)
            continue;
        t->palette_converted = 0;
        if (ops->d3d_enabled())
            continue;
        if (t->convert_pending == 1) {
            t->palette = ops->convert_palette(t->palette);
            *converted_count += 1;
            t->palette_converted = 1;
            if (ops->display_565() == 1)
                t->pixel_mode = 9;
        } else if (ops->display_565() == 1) {
            uint16_t *pal = (uint16_t *)t->palette;
            int32_t i;
            for (i = 0; i < 256; i++) {
                uint32_t c = pal[i];
                pal[i] = (uint16_t)(((c & 0x7FE0u) << 1) | (c & 0x1Fu));
            }
            t->pixel_mode = 9;
        }
    }

    for (slot = first_slot; slot < end_slot; slot++) {
        ow_texture *t = &table[slot];
        if (t->palette == NULL)
            t->palette = table[t->palette_owner].palette;
    }

    {
        int32_t result = append == 0 ? (int32_t)timestamp : first_slot;
        *next_slot += file_count;
        return result;
    }
}

static uint16_t rd16(const uint8_t *p)
{
    uint16_t v;
    memcpy(&v, p, 2);
    return v;
}

static void named_fatal(const ow_dpc_tpc_named_ops *ops)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = -1;
    (void)ops->call_regs(0x500B3D, &a);
}

void ow_dpc_tpc_load_named(const char *name,
                           const ow_dpc_tpc_named_globals *g,
                           const ow_dpc_tpc_named_ops *ops)
{
    char dpc_name[40], tpc_name[40];
    const uint8_t *data = g->tpc_buf;
    const uint8_t *rec;
    uint32_t timestamp;
    int32_t count, i;

    strcpy(dpc_name, name);
    strcat(dpc_name, ".DPC");
    strcpy(tpc_name, name);
    strcat(tpc_name, ".TPC");
    *g->current_data = g->dpc_buf; /* 0x4DD420 */
    (void)ops->file_read_into(g->tpc_buf, tpc_name);
    if (rd32(data) != 0x4D504354u) /* "TCPM" */
        named_fatal(ops);
    if (rd32(data + 4) != 0x43)
        named_fatal(ops);
    timestamp = rd32(data + 8);
    count = (int32_t)(int16_t)rd16(data + 12);
    rec = data + 16;
    for (i = 0; i < count; i++) {
        ow_texture *t = &g->textures[i];
        uint32_t size = rd32(rec);
        uint32_t flags = rd32(rec + 8);
        uint32_t packed;
        uint16_t *pal;
        int32_t j, has_zero = 0;
        ow_cb_args a;

        t->pixel_mode = (uint32_t)(int32_t)(int8_t)(flags & 3);
        if (flags & 8) {
            uint32_t pal_len = rd32(rec + 12) & ~3u;
            t->pixels = rec + 24 + pal_len;
            t->palette = (void *)(rec + 24);
            packed = rd32(rec + 20 + pal_len);
        } else {
            t->pixels = rec + 24;
            t->palette = NULL;
            packed = rd32(rec + 20);
        }
        t->width = (packed + packed) & 0xFFFFu;
        t->height = (packed >> 16) & 0xFFFFu;
        pal = (uint16_t *)t->palette;
        for (j = 0; j < 0x100; j++) {
            uint16_t w = pal[j];
            if (w == 0)
                has_zero = 1;
            pal[j] = w;
        }
        t->see_through = (uint32_t)has_zero;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)t->palette;
        a.edx = 0x40;
        a.ebx = 0x100;
        a.ecx = 0x3F3F3F;
        a.stack[0] = 0xFFFFFF;
        a.stack[1] = 0x3F800000;
        a.stack[2] = 0x3F800000;
        a.stack[3] = 0x3F800000;
        t->palette = (void *)(uintptr_t)(uint32_t)
            ops->call_regs(0x4FEDB8, &a);
        if (i == 0) {
            const uint8_t *src = rec + 24;
            int32_t k;
            for (k = 0; k < 0x100; k++) {
                uint32_t w = rd16(src + 2 * (size_t)k);
                g->palette_rgb[3 * k + 0] =
                    (uint8_t)((w & 0x1Fu) * 2u);
                g->palette_rgb[3 * k + 1] =
                    (uint8_t)((int32_t)(w & 0x3E0u) >> 4);
                g->palette_rgb[3 * k + 2] = (uint8_t)(
                    (int32_t)((w >> 8 & 0x7Cu) << 8) >> 9);
            }
        }
        {
            int32_t adv = (int32_t)size;
            int32_t m = adv >> 31;
            adv = adv - (m << 2) - (m != 0);
            adv = (adv >> 2) << 2;
            rec += 4 + adv;
        }
    }
    (void)ops->file_read_into(g->dpc_buf, dpc_name);
    {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)timestamp;
        (void)ops->call_regs(0x4209A0, &a);
    }
}

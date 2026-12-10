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

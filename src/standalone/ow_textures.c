/* OpenOutwars: a mission's textures for the software renderer. See
 * ow_textures.h; the file is described in docs/data-files.md. */
#include "standalone/ow_textures.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

enum { HALF = OW_TEXTURE_LISTS / 2, HOLES = 0x10, NO_FOG = 0x20, PALETTE = 8, ROUGH = 0x80 };

static uint32_t tx_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t tx_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

/* It is rounded from half a step above. */
static uint32_t tx_part(float v)
{
    return (uint32_t)lrint((double)v + 0.5);
}

static uint16_t tx_565(const float part[3])
{
    const uint32_t rgb = tx_part(part[0]) << 16 | tx_part(part[1]) << 8 | tx_part(part[2]);
    return (uint16_t)((rgb >> 8 & 0xF800u) | (rgb >> 5 & 0x7E0u) | (rgb >> 3 & 31u));
}

/* 0x4FE838: how a colour gets brighter in 16 steps, up to four times as bright,
 * and how the fog swallows it in as many. Black is a hole, and stays one. */
static void tx_lists(const ow_textures *t, const uint8_t *palette, uint16_t *lists)
{
    const float fog[3] = {(float)(t->fog_colour >> 16 & 255u), (float)(t->fog_colour >> 8 & 255u),
                          (float)(t->fog_colour & 255u)};
    int step, i, k;
    memset(lists, 0, OW_TEXTURE_LISTS * OW_TEXTURE_COLOURS * sizeof *lists);
    for (step = 0; step < HALF; step++) {
        const double on = (double)step / (HALF - 1);
        const float bright = (float)((1.0 - cos(on * 3.141592654)) * 0.5 * 3.0 + 1.0);
        uint16_t *near = lists + (HALF - step) * OW_TEXTURE_COLOURS, *far = lists + (HALF + step) * OW_TEXTURE_COLOURS;
        float gone[3];
        for (k = 0; k < 3; k++)
            gone[k] = step == HALF - 1 ? 1.0f : (float)(1.0 - (double)(float)pow(2.71828, -((double)t->thick[k] * (float)on)));
        for (i = 0; i < OW_TEXTURE_COLOURS; i++) {
            const uint16_t c = tx_u16(palette + i * 2);
            const float part[3] = {(float)(c >> 7 & 0xF8), (float)(c >> 2 & 0xF8), (float)(c << 3 & 0xF8)};
            float foggy[3], light[3];
            if (c == 0u) continue;
            for (k = 0; k < 3; k++) {
                foggy[k] = (float)(((double)fog[k] - part[k]) * gone[k] + part[k]);
                light[k] = (float)((double)part[k] * bright);
                if (light[k] > 254.0f) light[k] = 254.0f;
            }
            far[i] = tx_565(foggy);
            near[i] = tx_565(light);
        }
    }
}

/* One that nobody wants in fog has its colours once. Here it has them 32 times. */
static void tx_same(const uint8_t *palette, uint16_t *lists)
{
    int step, i;
    for (step = 0; step < OW_TEXTURE_LISTS; step++)
        for (i = 0; i < OW_TEXTURE_COLOURS; i++) {
            const uint32_t c = tx_u16(palette + i * 2);
            *lists++ = (uint16_t)((c & 0x7FE0u) << 1 | (c & 31u));
        }
}

void ow_textures_begin(ow_textures *t, uint32_t fog_colour, const float thick[3])
{
    memset(t, 0, sizeof *t);
    t->fog_colour = fog_colour;
    memcpy(t->thick, thick, sizeof t->thick);
}

void ow_textures_free(ow_textures *t)
{
    int32_t i;
    for (i = 0; i < t->count; i++) free(t->lists[i]);
    memset(t, 0, sizeof *t);
}

int32_t ow_textures_add(ow_textures *t, const uint8_t *file, size_t size)
{
    const uint8_t *record, *palettes[OW_TEXTURES];
    const int32_t first = t->count;
    int32_t owners[OW_TEXTURES], count, i;
    uint8_t foggy[OW_TEXTURES];
    if (size < 16u || tx_u32(file) != 0x4D504354u || tx_u32(file + 4) != 0x43u) return -1; /* "TCPM" */
    if (tx_u32(file + 12) > (uint32_t)(OW_TEXTURES - first)) return -1;
    count = (int32_t)tx_u32(file + 12);
    memset(foggy, 0, sizeof foggy);
    record = file + 16;
    for (i = 0; i < count; i++) {
        const size_t left = size - (size_t)(record - file);
        ow_mesh_texture *x = &t->all[first + i];
        uint32_t flags, dots, bytes;
        memset(x, 0, sizeof *x);
        if (left < 28u) return -1;
        flags = tx_u32(record + 8);
        t->flags[first + i] = (uint8_t)flags;
        palettes[i] = NULL;
        dots = 24u;
        owners[i] = (int32_t)tx_u32(record + 12);
        if ((flags & PALETTE) != 0u) {
            bytes = tx_u32(record + 12) & ~3u;
            if (bytes < OW_TEXTURE_COLOURS * 2u || bytes > left - 28u) return -1;
            palettes[i] = record + 24;
            dots = 20u + bytes;
            owners[i] = i;
        }
        x->picture.width = (uint32_t)tx_u16(record + dots) * 2u;
        x->picture.height = tx_u16(record + dots + 2u);
        x->keyed = (flags & HOLES) != 0u;
        x->rough = (flags & ROUGH) != 0u;
        if ((size_t)x->picture.width * x->picture.height > left - dots - 4u) return -1;
        x->picture.dots = record + dots + 4u;
        foggy[i] = (flags & NO_FOG) == 0u;
        bytes = 4u + (tx_u32(record) & ~3u);
        if (bytes > left) return -1;
        record += bytes;
    }
    for (i = 0; i < count; i++) { /* it is for its owner to have the lists */
        if (owners[i] < 0 || owners[i] >= count || palettes[owners[i]] == NULL) return -1;
        t->all[first + i].lit = foggy[i];
        if (foggy[i] && palettes[i] == NULL) foggy[owners[i]] |= 2u;
    }
    for (i = 0; i < count; i++) {
        if (palettes[i] == NULL) continue;
        t->lists[first + i] = malloc(OW_TEXTURE_LISTS * OW_TEXTURE_COLOURS * sizeof *t->lists[0]);
        if (t->lists[first + i] == NULL) {
            while (i-- > 0) {
                free(t->lists[first + i]);
                t->lists[first + i] = NULL;
            }
            return -1;
        }
        t->all[first + i].lit = foggy[i] != 0u;
        if (foggy[i] != 0u)
            tx_lists(t, palettes[i], t->lists[first + i]);
        else
            tx_same(palettes[i], t->lists[first + i]);
    }
    for (i = 0; i < count; i++) {
        t->all[first + i].picture.plain = t->lists[first + owners[i]] + HALF * OW_TEXTURE_COLOURS;
        t->palettes[first + i] = palettes[owners[i]];
        t->pictures[first + i] = t->all[first + i].picture;
    }
    t->count += count;
    return first;
}

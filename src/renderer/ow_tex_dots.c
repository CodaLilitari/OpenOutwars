/* The dots of a texture, as a picture of either kind wants them. Both texture
 * caches (ow_tex_cache.c and src/wasm/ow_wasm_tex_cache.c) use it. */
#include "renderer/ow_tex_cache.h"

#include <string.h>

/* 0x5081B4. The game asks its card for a format of 1, 5, 5 and 5 bits. Index
 * 255 is the only hole there, in every texture. What lies beside solid dots
 * takes their mean colour, so that the filter leaves no dark edge around a
 * hole. It goes through the dots in one line: the last one of a row has the
 * first ones of the next two beside it, and the last rows are not reached. */
static void td_card(const ow_p3_tex_desc *tex, uint8_t *out)
{
    const size_t w = tex->width, h = tex->height;
    size_t i;
    int k, c;
    for (i = 0u; i < w * h; i++) {
        const uint8_t index = tex->pixels[i];
        const uint32_t colour = tex->palette[index];
        const int wide = tex->is_565 != 0u; /* green has one bit more */
        out[4u * i + 0u] = (uint8_t)(colour >> (10 + wide) & 31u);
        out[4u * i + 1u] = (uint8_t)(colour >> (5 + wide) & 31u);
        out[4u * i + 2u] = (uint8_t)(colour & 31u);
        out[4u * i + 3u] = index == 255u ? 0u : 255u;
    }
    for (i = 0u; w > 1u && h > 1u && i < (w - 1u) * (h - 1u); i++) {
        uint8_t *const dot[4] = {out + 4u * i, out + 4u * (i + 1u), out + 4u * (i + w), out + 4u * (i + w + 1u)};
        uint32_t sum[3] = {0u, 0u, 0u}, solid = 0u;
        for (k = 0; k < 4; k++) {
            if (!dot[k][3]) continue;
            for (c = 0; c < 3; c++) sum[c] += dot[k][c];
            solid++;
        }
        for (k = 0; k < 4 && solid != 0u; k++)
            if (!dot[k][3])
                for (c = 0; c < 3; c++) dot[k][c] = (uint8_t)(sum[c] / solid);
    }
    for (i = 0u; i < w * h; i++)
        for (c = 0; c < 3; c++) out[4u * i + (size_t)c] = (uint8_t)(out[4u * i + (size_t)c] * 255u / 31u);
}

void ow_tex_rgba(const ow_p3_tex_desc *tex, uint8_t *out)
{
    const size_t count = (size_t)tex->width * (size_t)tex->height;
    uint8_t lut[256 * 4];
    size_t i;
    if (tex->see_through & OW_TEX_CARD) {
        td_card(tex, out);
        return;
    }
    ow_tex_decode_palette(tex->palette, tex->is_565, tex->see_through, lut);
    /* The collected pictures key index 255, even if another entry is black. */
    if (tex->see_through == OW_TEX_KEY_INDEX_255) {
        for (i = 0u; i < 255u; i++) lut[4u * i + 3u] = 255u;
        memset(lut + 255u * 4u, 0, 4u);
    }
    for (i = 0u; i < count; i++) memcpy(out + i * 4u, lut + (size_t)tex->pixels[i] * 4u, 4u);
}

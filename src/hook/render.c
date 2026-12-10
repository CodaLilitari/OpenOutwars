/* Renderer helpers: depth_quantize (0x4D5DD0),
 * colour_lerp (0x4D9084) and textures_clear (0x4D3F64),
 * transcribed from the disassembly. */
#include "owhook.h"
#include <string.h>

static int32_t ren_call(const ow_render_ops *ops, uint32_t va,
                        int32_t eax, int32_t edx, int32_t ebx,
                        int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    return ops->call_regs(va, &a);
}

void ow_textures_clear(const ow_tex_globals *g,
                       const ow_render_ops *ops)
{
    if ((ren_call(ops, 0x4E729C, 0, 0, 0, 0) & 0xFF) == 0)
        (void)ren_call(ops, 0x4FEE5C, 0, 0, 0, 0);
    memset(g->table, 0, 0x6000);
    {
        uint32_t zero = 0;
        memcpy(g->table + 0x6000, &zero, 4);
        memcpy(g->table + 0x600C, &zero, 4);
    }
}

static uint32_t ren_rd32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}

int32_t ow_texture_bind(int32_t index, const ow_tex_bind_globals *g,
                        const ow_render_ops *ops)
{
    int32_t i;
    if (ren_rd32(g->slots, (size_t)((uint32_t)index * 48u)) == 0)
        return 0;
    for (i = 0; i < 0x200; i++) {
        if ((int32_t)ren_rd32(g->loaded, (size_t)i * 0x18) == index)
            return ren_call(
                ops, 0x507C34,
                (int32_t)(uintptr_t)(g->srcs
                                     + (size_t)((uint32_t)index
                                                * 0x18u)),
                index,
                (int32_t)(uintptr_t)(g->loaded + (size_t)i * 0x18
                                     + 0xC),
                (int32_t)(uintptr_t)(g->loaded + (size_t)i * 0x18
                                     + 0x10));
    }
    return 0;
}

int32_t ow_depth_quantize(int32_t depth, const ow_depth_globals *g)
{
    int32_t out = depth;
    if (*g->mode != 0) {
        if (depth >= 0xFFF)
            return 0xFFE;
        if (depth >= 1)
            return depth;
        return 1;
    }
    if (depth < 0x400) {
        if (depth > 0 && (*g->flags & 0x20) == 0) {
            out = *g->bias + depth;
            if (out < 1)
                out = 1;
        }
    } else if (depth < 0x1000) {
        out = ((depth - 0x400) >> 2) + 0x400;
    } else if (depth < 0x4000) {
        out = ((depth - 0x1000) >> 3) + 0x700;
    } else {
        out = ((depth - 0x4000) >> 5) + 0xD00;
    }
    return out >= 0xFFF ? 0xFFE : out;
}

/* fistp with the default control word (round to nearest,
 * ties to even) - float_round's chop mode is restored by
 * that helper, so it does not leak into colour_lerp. */
static int32_t fist_nearest(float f)
{
    double d = (double)f;
    int64_t whole = (int64_t)d;
    double fl = d < 0 && (double)whole != d ? (double)(whole - 1)
                                             : (double)whole;
    double frac = d - fl;
    if (frac > 0.5)
        fl += 1;
    else if (frac == 0.5 && ((int64_t)fl & 1) != 0)
        fl += 1;
    return (int32_t)fl;
}

static int32_t lerp_channel(uint32_t c1, uint32_t c2, unsigned shift,
                            float t)
{
    float a = (float)((c1 >> shift) & 0xFFu);
    float b = (float)((c2 >> shift) & 0xFFu);
    return fist_nearest(a + (b - a) * t);
}

uint32_t ow_colour_lerp(float a, float b, float c, uint32_t colour1,
                        uint32_t colour2)
{
    float t = (a - b) / (c - b);
    uint32_t r = (uint32_t)lerp_channel(colour1, colour2, 16, t);
    uint32_t g = (uint32_t)lerp_channel(colour1, colour2, 8, t);
    uint32_t bl = (uint32_t)lerp_channel(colour1, colour2, 0, t);
    return ((r & 0xFFu) << 16) | ((g & 0xFFu) << 8) | (bl & 0xFFu);
}

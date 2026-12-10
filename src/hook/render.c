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

void ow_render_set_clip_range(float *clip_range, int32_t value)
{
    *clip_range = (float)value;
}

void ow_render_set_lod_divisor(int32_t *lod_divisor, int32_t value)
{
    *lod_divisor = value;
}


void ow_nuke_set_position(uint8_t *nuke, const int32_t pos[3])
{
    memcpy(nuke + 0x14, pos, 12);
}

void ow_nuke_set_level(uint8_t *nuke, int32_t level,
                       const double *scale)
{
    int32_t half = level >> 1;
    float f;
    memcpy(nuke + 0x48, &half, 4);
    f = (float)((double)half * *scale);
    memcpy(nuke + 0x70, &f, 4);
}

int32_t ow_d3d_is_enabled(const ow_render_ops *ops)
{
    return ren_call(ops, 0x4F0A24, 0, 0, 0, 0) != 0 ? 1 : 0;
}

int32_t ow_display_is_565(const uint8_t *flag)
{
    return (int32_t)*flag;
}

int32_t ow_render_mode_query(const int32_t *mode)
{
    return *mode;
}

void ow_free_tracked_allocs(const ow_tracked_globals *g,
                            const ow_render_ops *ops)
{
    int32_t i;
    if (*g->count > 0) {
        for (i = 0; i < *g->count; i++) {
            uint8_t *p = g->list[i];
            if (p != NULL) {
                (void)ren_call(ops, 0x4F4BAF,
                               (int32_t)(uintptr_t)(p - 0x2000),
                               0, 0, 0);
                g->list[i] = NULL;
            }
        }
    }
    *g->count = 0;
}

int32_t ow_convert_palette_alloc(const void *palette,
                                 const ow_palette_globals *g,
                                 const ow_render_ops *ops)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)palette;
    a.edx = 0x20;
    a.ebx = 0x100;
    a.ecx = *g->field_2ac;
    a.stack[0] = *g->field_41c;
    a.stack[1] = *g->field_428;
    a.stack[2] = *g->field_420;
    a.stack[3] = *g->field_424;
    return ops->call_regs(0x4FEDB8, &a);
}

uint32_t ow_pixel16_to_rgb(uint32_t texel, const uint8_t *is565)
{
    uint32_t b = (texel & 0x1Fu) << 3;
    uint32_t r, g;
    if (*is565 == 0) {
        r = ((texel >> 10) & 0x1Fu) << 3;
        g = ((texel >> 5) & 0x1Fu) << 3;
    } else {
        r = (texel >> 8) & 0xF8u;
        g = ((texel >> 5) & 0x3Fu) << 2;
    }
    return (r << 16) | (g << 8) | b;
}

/* dd_enum_modes_callback (0x4F0304) - see header. */
int32_t ow_dd_enum_modes_callback(const uint8_t *desc,
                                  uint32_t *ctx)
{
    uint32_t count;
    uint32_t width;
    if (ren_rd32(desc, 0x54) != 0x10)
        return 1;
    count = ctx[0];
    if ((int32_t)count >= 0x1E)
        return 1;
    width = ren_rd32(desc, 0xC);
    if (width > 0x280u)
        return 1;
    ctx[1 + count * 3] = width;
    ctx[2 + count * 3] = ren_rd32(desc, 8);
    ctx[3 + count * 3] = ren_rd32(desc, 0x54);
    ctx[0] = count + 1;
    return 1;
}

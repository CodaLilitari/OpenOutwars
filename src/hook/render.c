/* Renderer helpers: depth_quantize (0x4D5DD0),
 * colour_lerp (0x4D9084) and textures_clear (0x4D3F64),
 * transcribed from the disassembly. */
#include "owhook.h"
#include <string.h>
#include <math.h>

static void ren_wr32f(uint8_t *obj, size_t at, uint32_t v);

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

/* textures_fit_memory (0x4D4024), batch 135 - see
 * owhook.h. */
static int32_t fit_call_s(const ow_render_ops *ops, uint32_t va,
                          int32_t eax, int32_t edx, int32_t ebx,
                          int32_t ecx, const int32_t *stack,
                          int nstack)
{
    ow_cb_args a;
    int i;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    for (i = 0; i < nstack && i < 5; i++)
        a.stack[i] = stack[i];
    return ops->call_regs(va, &a);
}

static float fit_rdflt(const uint8_t *p, size_t at)
{
    float v;
    memcpy(&v, p + at, 4);
    return v;
}

static void fit_wrflt(uint8_t *p, size_t at, float v)
{
    memcpy(p + at, &v, 4);
}

/* Watcom qsort callback at 0x4D46B0. The empty slots' scales do
 * not participate. Keep both products in double until FSUBP. */
int32_t ow_texture_fit_compare(const uint8_t *a, const uint8_t *b)
{
    uint32_t fa = ren_rd32(a, 8), fb = ren_rd32(b, 8);
    double diff;
    int32_t order;
    if (!fa || !fb)
        return (fa == 0) - (fb == 0);
    diff = (double)fit_rdflt(a, 0xC) * fit_rdflt(a, 0x10)
         - (double)fit_rdflt(b, 0xC) * fit_rdflt(b, 0x10);
    /* 0x4CDF84 chops the difference. FISTP returns integer
     * indefinite for invalid or out-of-range conversions. */
    if (!(diff >= -2147483648.0 && diff < 2147483648.0))
        return (int32_t)0x80000000u;
    order = (int32_t)diff;
    return order ? order : (int32_t)(fb - fa);
}

static int32_t fit_entry_fit(const uint8_t *e)
{
    return (int32_t)((double)(int32_t)ren_rd32(e, 4)
                     / ((double)fit_rdflt(e, 0xC)
                        * (double)fit_rdflt(e, 0x10)));
}

int32_t ow_textures_fit_memory(const ow_tex_fit_globals *g,
                               const ow_render_ops *ops)
{
    uint8_t frame[0x1850];
    uint8_t *msg = frame + 0x178C;
    int32_t max_w2 = *g->max_w * 2;
    int32_t max_h2 = *g->max_h * 2;
    int32_t reserve = 0x100;
    int32_t flag7b, w, h, half_w, half_h, hr, bpp8, r;
    int32_t total = 0, count = 0, attempt, start_tick = 0;
    int32_t i;

    memset(frame, 0, sizeof frame);
    (void)ren_call(ops, 0x508E20,
                   (int32_t)(uintptr_t)frame, 0, 0, 0);
    if ((ren_call(ops, 0x4E729C, 0, 0, 0, 0) & 0xFF) != 1)
        return 0;
    flag7b = ren_call(ops, 0x4E7B1C, 0, 0, 0, 0);
    {
        int32_t st[4];
        st[0] = (int32_t)(uintptr_t)g->string_handle;
        st[1] = 0x7941;
        st[2] = (int32_t)(uintptr_t)msg;
        st[3] = 100;
        (void)fit_call_s(ops, 0x4D9BB4, 0, 0, 0, 0, st, 4);
    }
    w = ren_call(ops, 0x4E72C8, 0, 0, 0, 0);
    h = ren_call(ops, 0x4E72D4, 0, 0, 0, 0);
    half_w = (w - (w >> 31)) >> 1;
    half_h = (h - (h >> 31)) >> 1;
    if (w != *g->last_w || h != *g->last_h) {
        *g->budget = 0x8000000;
        *g->last_w = w;
        *g->last_h = h;
    }
    r = ren_call(ops, 0x508F18, (int32_t)(uintptr_t)frame, w,
                 h, w);
    r = ren_call(ops, 0x508E3C, (int32_t)(uintptr_t)frame,
                 0x1F4, h, 5);
    (void)ren_call(ops, 0x5093A8, r, 0x1F4, h, 5);
    {
        int32_t st[1];
        st[0] = 1;
        hr = fit_call_s(ops, 0x507B7C, 0x10, 5, 5, 5, st, 1);
    }
    bpp8 = ren_call(ops, 0x507BFC, 0, 0, 0, 0) / 8;

    for (i = 0; i < 0x200; i++) {
        uint8_t *e = g->loaded + (size_t)i * 0x18;
        const uint8_t *tex = g->textures + (size_t)i * 0x30;
        int32_t fit;
        ren_wr32f(e, 0, (uint32_t)i);
        ren_wr32f(e, 0x10, 0x3F800000u);
        ren_wr32f(e, 0xC, 0x3F800000u);
        if (ren_rd32(tex, 0) == 0) {
            ren_wr32f(e, 4, 0);
        } else {
            int32_t size = (int32_t)(ren_rd32(tex, 4)
                                     * ren_rd32(tex, 8));
            size = (int32_t)((uint32_t)size * (uint32_t)bpp8);
            ren_wr32f(e, 4, (uint32_t)size);
            (void)ren_call(ops, 0x5079B8, i,
                           (int32_t)(uintptr_t)(e + 0xC),
                           (int32_t)(uintptr_t)(e + 0x10),
                           i * 0x30);
            count++;
        }
        fit = fit_entry_fit(e);
        ren_wr32f(e, 8, (uint32_t)fit);
        total += fit;
    }
    if (count <= 0)
        return 0;
    {
        float step = (float)(1.0 / (double)count);
        (void)ren_call(ops, 0x509431,
                       (int32_t)(uintptr_t)g->loaded, 0x200,
                       0x18, (int32_t)(uintptr_t)g->fit_cmp);
        attempt = 1;
        for (;;) {
            int32_t prev_budget = *g->budget;
            int32_t prog_y, uploaded = 0, done = 0, off;
            float last_prog = -1.0f, prog = 0.0f;
            int32_t oom = 0;
            for (off = 0; off < 0x3000; off += 0x18) {
                if (ren_rd32(g->srcs, (size_t)off) != 0)
                    (void)ren_call(
                        ops, 0x508D84,
                        (int32_t)(uintptr_t)(g->srcs + off),
                        0, 0, 0);
            }
            if (total > *g->budget) {
                int32_t passes = 0, idx = 0;
                for (;;) {
                    uint8_t *e;
                    int32_t ti;
                    const uint8_t *tex;
                    if (passes >= 2)
                        break;
                    e = g->loaded + (size_t)idx * 0x18;
                    ti = (int32_t)ren_rd32(e, 0);
                    tex = g->textures + (size_t)ti * 0x30;
                    if (ren_rd32(tex, 0) != 0
                        && ren_rd32(tex, 0x28) == 0) {
                        float sx = fit_rdflt(e, 0xC);
                        float sy = fit_rdflt(e, 0x10);
                        int32_t fit;
                        if ((double)max_w2
                            <= (double)ren_rd32(tex, 4)
                                   / (double)sx) {
                            sx = (float)((double)sx
                                         * (double)*g->shrink);
                            fit_wrflt(e, 0xC, sx);
                        }
                        if ((double)max_h2
                            <= (double)ren_rd32(tex, 8)
                                   / (double)sy) {
                            sy = (float)((double)sy
                                         * (double)*g->shrink);
                            fit_wrflt(e, 0x10, sy);
                        }
                        total -= (int32_t)ren_rd32(e, 8);
                        fit = fit_entry_fit(e);
                        ren_wr32f(e, 8, (uint32_t)fit);
                        total += fit;
                    }
                    idx++;
                    if (idx >= 0x200) {
                        passes++;
                        idx = 0;
                    }
                    if (total <= *g->budget)
                        break;
                }
            }
            start_tick = ren_call(
                ops, 0x4ED7C0,
                (int32_t)(uintptr_t)g->bar_ctx,
                (int32_t)(uintptr_t)msg, 0, 0);
            prog_y = half_h - start_tick;
            for (off = 0;; off += 0x18) {
                uint8_t *e = g->loaded + off;
                int32_t ti = (int32_t)ren_rd32(e, 0);
                int32_t fit;
                if (ren_rd32(g->textures, (size_t)ti * 0x30)
                    != 0) {
                    (void)ren_call(ops, 0x4D98D4, 0, 0, 0, 0);
                    if ((ren_call(ops, 0x455578, 0, 0, 0, 0)
                         & 0xFF) != 0)
                        (void)ren_call(
                            ops, 0x4DC56C,
                            (int32_t)(uintptr_t)g->net_obj,
                            0, 0, 0);
                    prog = prog + step;
                    done++;
                    if ((int32_t)((double)last_prog
                                  * (double)*g->prog_scale)
                        != (int32_t)((double)prog
                                     * (double)*g->prog_scale)) {
                        int32_t st[1];
                        last_prog = prog;
                        (void)ren_call(ops, 0x4E74F4, 0, 0,
                                       0, 0);
                        r = ren_call(
                            ops, 0x508F48,
                            (int32_t)(uintptr_t)frame, 0, 0,
                            prog_y);
                        memcpy(st, &prog, 4);
                        (void)fit_call_s(ops, 0x509148, r, 0,
                                         half_w, prog_y, st,
                                         1);
                        st[0] = 1;
                        (void)fit_call_s(
                            ops, 0x4ECFC0,
                            (int32_t)(uintptr_t)g->bar_ctx,
                            (int32_t)(uintptr_t)msg, 0, 0,
                            st, 1);
                        (void)ren_call(ops, 0x4E74C0, 0, 0,
                                       0, 0);
                    }
                    hr = ren_call(
                        ops, 0x507C34,
                        (int32_t)(uintptr_t)(g->srcs
                                             + (size_t)ti
                                                   * 0x18),
                        ti,
                        (int32_t)(uintptr_t)(g->loaded
                                             + off + 0xC),
                        (int32_t)(uintptr_t)(g->loaded
                                             + off + 0x10));
                }
                fit = fit_entry_fit(e);
                ren_wr32f(e, 8, (uint32_t)fit);
                if (hr == (int32_t)0x8876017C
                    || hr == (int32_t)0x887602D1) {
                    oom = 1;
                    break;
                }
                uploaded += fit;
                if (off + 0x18 >= 0x3000) {
                    oom = (hr == (int32_t)0x8876017C
                           || hr == (int32_t)0x887602D1);
                    break;
                }
            }
            if (oom) {
                int32_t adj, base;
                done--;
                adj = (count - done) * reserve;
                base = total < uploaded ? total : uploaded;
                *g->budget = base - adj;
            }
            attempt++;
            if (prev_budget == *g->budget)
                reserve *= 2;
            if ((hr == (int32_t)0x8876017C
                 || hr == (int32_t)0x887602D1)
                && attempt < 10)
                continue;
            break;
        }
        {
            int32_t k;
            for (k = 0; k < 3; k++) {
                int32_t st[1];
                (void)ren_call(ops, 0x4E74F4, 0, 0, half_w,
                               0);
                r = ren_call(ops, 0x508F48,
                             (int32_t)(uintptr_t)frame,
                             (int32_t)(uintptr_t)msg, 0, 0);
                st[0] = 0x3F800000;
                (void)fit_call_s(ops, 0x509148, r, 0, half_w,
                                 half_h - start_tick, st, 1);
                st[0] = 1;
                (void)fit_call_s(
                    ops, 0x4ECFC0,
                    (int32_t)(uintptr_t)g->bar_ctx,
                    (int32_t)(uintptr_t)msg, 0, 0, st, 1);
                (void)ren_call(ops, 0x4E74C0, 0, 0, 0, 0);
            }
        }
        if (flag7b != 0)
            (void)ren_call(ops, 0x4E7B1C, 1, 0, 0, 0);
    }
    return 0;
}

/* render_mesh (0x4D4EA4), batch 136 - see owhook.h.
 * State offsets are from the 0x1291D20 base; the
 * 0x60-byte frame scratch is replicated in loc[]. */
static int32_t fist_nearest(float f);

static uint16_t rm_rd16(const uint8_t *p, size_t at)
{
    uint16_t v;
    memcpy(&v, p + at, 2);
    return v;
}
static void rm_wr16(uint8_t *p, size_t at, uint16_t v)
{
    memcpy(p + at, &v, 2);
}
static void *rm_rdptr(const uint8_t *p, size_t at)
{
    return (void *)(uintptr_t)ren_rd32(p, at);
}
static void rm_wrptr(uint8_t *p, size_t at, const void *v)
{
    ren_wr32f(p, at, (uint32_t)(uintptr_t)v);
}
static int32_t rm_fbits(float f)
{
    int32_t v;
    memcpy(&v, &f, 4);
    return v;
}

int32_t ow_render_mesh(uint8_t *a0, const uint8_t *meshes,
                       int32_t count, const uint8_t *tex_base,
                       int32_t stack_arg,
                       const ow_render_mesh_globals *g,
                       const ow_render_ops *ops)
{
    uint8_t loc[0x60];
    uint8_t *st = g->state;
    const uint8_t *ctx;
    int32_t saved, mesh_i;
    (void)stack_arg;
    memset(loc, 0, sizeof loc);
    rm_wrptr(loc, 0x48, a0);
    rm_wrptr(loc, 0x34, meshes);
    ren_wr32f(loc, 0x30, (uint32_t)count);
    rm_wrptr(loc, 0x2C, tex_base);

    ctx = (const uint8_t *)(uintptr_t)ren_call(
        ops, 0x4E06B0, (int32_t)(uintptr_t)a0, 0, 0, 0);
    {
        double px = (double)(int32_t)ren_rd32(ctx, 0)
            * *g->k868;
        double py = (double)(int32_t)ren_rd32(ctx, 8)
            * *g->k868;
        fit_wrflt(st, 0x18, (float)px);
        fit_wrflt(st, 0x1C, (float)py);
        fit_wrflt(st, 0x24, (float)(1.0 / px));
        fit_wrflt(st, 0x20, (float)(1.0 / py));
    }
    rm_wrptr(st, 0x14, ctx);
    ren_wr32f(loc, 0x3C, 0xFFFFFFFFu);
    {
        uint32_t t = (uint32_t)ren_call(ops, 0x4CC318, 0, 0,
                                        0, 0);
        int32_t scaled = (int32_t)((t / 0x989u) * 100u);
        ren_wr32f(st, 0x3C,
                  (uint32_t)((scaled / 0x14) % 0xFFF));
        ren_wr32f(st, 0x40,
                  (uint32_t)((scaled / 0x1D) % 0xFFF));
    }
    saved = (int32_t)ren_rd32(a0, 0x8008);
    ren_wr32f(st, 0xB4, (uint32_t)saved);
    if ((ren_call(ops, 0x4E729C, 0, 0, 0, 0) & 0xFF) == 0)
        ren_wr32f(st, 0xC0, 7);

    for (mesh_i = 0; mesh_i < count; mesh_i++) {
        const uint8_t *entry = meshes + (size_t)mesh_i * 0x20;
        const uint8_t *rec = (const uint8_t *)rm_rdptr(
            entry, 0);
        const uint8_t *obj5;
        int32_t flag50, poly_i, polycnt;
        rm_wrptr(st, 0x88, entry);
        (void)ren_call(ops, 0x4C5624,
                       (int32_t)(uintptr_t)(entry + 4),
                       (int32_t)(uintptr_t)entry, 0, 0);
        {
            int32_t texidx = (int32_t)ren_rd32(entry, 0x18);
            if (texidx != (int32_t)ren_rd32(loc, 0x3C)) {
                ren_wr32f(loc, 0x3C, (uint32_t)texidx);
                (void)ren_call(
                    ops, 0x4C5554,
                    (int32_t)(uintptr_t)(tex_base
                                         + (size_t)texidx
                                               * 0x30),
                    0, 0, 0);
            }
        }
        rm_wrptr(st, 0x04, rm_rdptr(rec, 4));
        rm_wrptr(st, 0x7C, rm_rdptr(rec, 8));
        rm_wrptr(st, 0x68, rm_rdptr(rec, 0xC));
        ren_wr32f(st, 0x58, rm_rd16(rec, 2));
        ren_wr32f(st, 0x00, ren_rd32(entry, 0x10));
        fit_wrflt(st, 0x54,
                  (float)(1.0
                          / (double)(int32_t)(
                              1u << (ren_rd32(st, 0) & 0x1F))));
        obj5 = (const uint8_t *)rm_rdptr(entry, 0x14);
        if (((int32_t)ren_rd32(obj5, 0x16A) >> 0x10)
            == *g->v_52d1ec) {
            if (*g->v_52d1f0 == 0)
                continue;
            flag50 = 1;
        } else {
            flag50 = 0;
        }
        ren_wr32f(loc, 0x50, (uint32_t)flag50);
        {
            int32_t r = ren_call(
                ops, 0x4E1AE4, 0,
                (int32_t)(uintptr_t)entry, 0, 0);
            int32_t e14 = (int32_t)ren_rd32(entry, 0x14);
            if (r == e14) {
                if (*g->v_52d1d4 == 0)
                    continue;
                ren_wr32f(st, 0x6C, (uint32_t)(r ^ e14));
                ren_wr32f(st, 0x30, 0);
            } else {
                ren_wr32f(st, 0x6C, (uint32_t)*g->v_52d410);
                ren_wr32f(st, 0x30, 1);
            }
        }
        polycnt = (int32_t)ren_rd32(rec, 0x10);
        for (poly_i = 0; poly_i < polycnt; poly_i++) {
            const uint8_t *poly = (const uint8_t *)rm_rdptr(
                st, 0x68);
            const uint8_t *vptr, *esi_w, *vend;
            uint32_t cmd;
            int32_t e3c;
            *g->flags = ren_rd32(st, 0x6C) ? 0x10 : 0x50;
            cmd = ren_rd32(poly, 0x10);
            if ((cmd & 0x70000u) > 0x20000u && !flag50) {
                const uint8_t *n = (const uint8_t *)rm_rdptr(
                    st, 0x04);
                int32_t ni = (int32_t)ren_rd32(poly, 2) >> 0x10;
                double sum;
                n += (size_t)ni * 8;
                ren_wr32f(loc, 0,
                          (uint32_t)((int32_t)ren_rd32(
                                         entry, 4)
                                     + (int16_t)rm_rd16(
                                         n, 0)));
                ren_wr32f(loc, 4,
                          (uint32_t)((int32_t)ren_rd32(
                                         entry, 8)
                                     + ((int32_t)ren_rd32(
                                            n, 0)
                                        >> 0x10)));
                ren_wr32f(loc, 8,
                          (uint32_t)((int32_t)ren_rd32(
                                         entry, 0xC)
                                     + ((int32_t)ren_rd32(
                                            n, 2)
                                        >> 0x10)));
                ren_wr32f(loc, 0x28,
                          (uint32_t)(int32_t)(int16_t)cmd);
                sum = (double)(int16_t)rm_rd16(poly, 0xE)
                        * (double)(int32_t)ren_rd32(loc, 4)
                    + (double)(int16_t)rm_rd16(poly, 0xC)
                        * (double)(int32_t)ren_rd32(loc, 0)
                    + (double)(int32_t)ren_rd32(loc, 0x28)
                        * (double)(int32_t)ren_rd32(loc, 8);
                if (sum >= 0.0)
                    goto next_poly;
            }
            *g->ping = st + 0xC4;
            *g->pong = st + 0x11C;
            vptr = poly + 0x18;
            ren_wr32f(st, 0x90, ren_rd32(vptr, 0) & 0xFFFFFFu);
            ren_wr32f(st, 0xBC, 0);
            ren_wr32f(st, 0x84, 0);
            esi_w = vptr + ((cmd >> 28) & 7) * 4;
            rm_wrptr(st, 0xA0,
                     vptr + ((cmd >> 24) & 0xF) * 4);
            ren_wr32f(st, 0x78,
                      (uint32_t)(vptr[3] & 2));
            vend = esi_w + (size_t)(poly[0] & 0x7F) * 4;
            if ((ren_call(ops, 0x4E729C, 0, 0, 0, 0) & 0xFF)
                == 1)
                ren_wr32f(st, 0xC0, 0x1F);
            ren_wr32f(st, 0x8C,
                      (uint32_t)(((int32_t)(ren_rd32(poly,
                                                      0x14)
                                            << 0x13)
                                  >> 0x1A)
                                 + (int32_t)ren_rd32(obj5, 4)));
            ren_wr32f(st, 0xAC, (cmd >> 0x13) & 7);
            e3c = (int32_t)((cmd >> 0x10) & 7);
            ren_wr32f(st, 0x11C, (uint32_t)e3c);
            if (e3c < 2) {
                int32_t k;
                for (k = 0; k < 4; k++) {
                    uint8_t *v = g->pool + (size_t)k * 0x34;
                    rm_wrptr(st, 0x120 + (size_t)k * 4, v);
                    ren_wr32f(v, 0x28, 0x3DCCCCCDu);
                    fit_wrflt(v, 0x2C, *g->clip_range);
                    fit_wrflt(v, 0xC,
                              (float)(int32_t)(
                                  ((uint32_t)rm_rd16(esi_w, 0)
                                   << 12)
                                  + 0x800u));
                    esi_w += 2;
                    fit_wrflt(v, 0x10,
                              (float)(int32_t)(
                                  ((uint32_t)rm_rd16(esi_w, 0)
                                   << 12)
                                  + 0x800u));
                    esi_w += 2;
                }
                if (e3c == 1) {
                    const uint8_t *n = (const uint8_t *)
                        rm_rdptr(st, 0x04);
                    int32_t ni = (int32_t)ren_rd32(poly, 2)
                        >> 0x10;
                    int32_t c6 = (int32_t)ren_rd32(poly, 6)
                        >> 0x10;
                    uint16_t w0, w1, w2;
                    n += (size_t)ni * 8;
                    w0 = rm_rd16(n, 0);
                    w1 = rm_rd16(n, 2);
                    w2 = rm_rd16(n, 4);
                    rm_wr16(loc, 0x1C, w0);
                    rm_wr16(loc, 0x0C, w0);
                    rm_wr16(loc, 0x1E, w1);
                    rm_wr16(loc, 0x0E, w1);
                    rm_wr16(loc, 0x20,
                            (uint16_t)((int16_t)w2 + c6));
                    rm_wr16(loc, 0x10,
                            (uint16_t)((int16_t)w2 - c6));
                    fit_wrflt(st, 0x34,
                              (float)(int16_t)rm_rd16(
                                  poly, 6));
                    if ((int32_t)ren_rd32(st, 0x58)
                        == 0x1C8D) {
                        static const struct {
                            uint8_t src, dst;
                            uint32_t st_off;
                        } wob[4] = { { 0x0E, 0x0C, 0x3C },
                                     { 0x1E, 0x1C, 0x3C },
                                     { 0x0E, 0x0E, 0x40 },
                                     { 0x1E, 0x1E, 0x40 } };
                        int32_t wi;
                        for (wi = 0; wi < 4; wi++) {
                            int32_t ang =
                                (((int32_t)ren_rd32(
                                      loc, wob[wi].src)
                                  >> 0x10)
                                 << 5)
                                + (int32_t)ren_rd32(
                                    st, wob[wi].st_off);
                            int32_t s = ren_call(
                                ops, 0x4C51C4, ang & 0xFFF,
                                0, 0, 0);
                            rm_wr16(loc, wob[wi].dst,
                                    (uint16_t)(
                                        ((int32_t)ren_rd32(
                                             loc,
                                             wob[wi].dst
                                                 - 2)
                                         >> 0x10)
                                        + (s >> 9)));
                        }
                    }
                    (void)ren_call(
                        ops, 0x4C5FF8,
                        (int32_t)(uintptr_t)(loc + 0x1C),
                        (int32_t)(uintptr_t)(g->pool + 0xD0),
                        0, 0);
                    (void)ren_call(
                        ops, 0x4C5FF8,
                        (int32_t)(uintptr_t)(loc + 0x0C),
                        (int32_t)(uintptr_t)(g->pool
                                             + 0x104),
                        0, 0);
                    if (ren_call(ops, 0x4D6F40, 0, 0, 0, 0)
                        == 0)
                        goto next_poly;
                    if ((int32_t)ren_rd32(st, 0x58)
                        == 0x1C8C) {
                        uint8_t *v0 = (uint8_t *)rm_rdptr(
                            st, 0x120);
                        uint8_t *v1 = (uint8_t *)rm_rdptr(
                            st, 0x124);
                        int32_t a1 =
                            (int16_t)rm_rd16(n, 0);
                        int32_t a2 = (int32_t)ren_rd32(n, 0)
                            >> 0x10;
                        int32_t s;
                        s = ren_call(
                            ops, 0x4C51C4,
                            ((a1 << 5)
                             + (int32_t)ren_rd32(st, 0x3C))
                                & 0xFFF,
                            0, 0, 0);
                        fit_wrflt(v0, 0,
                                  (float)((double)fit_rdflt(
                                              v0, 0)
                                          + (double)s
                                              * *g->k870));
                        s = ren_call(
                            ops, 0x4C51C4,
                            ((a2 << 5)
                             + (int32_t)ren_rd32(st, 0x40))
                                & 0xFFF,
                            0, 0, 0);
                        fit_wrflt(v1, 0,
                                  (float)((double)fit_rdflt(
                                              v1, 0)
                                          + (double)s
                                              * *g->k878));
                    }
                } else {
                    const uint8_t *n;
                    int32_t ni;
                    if (flag50)
                        goto next_poly;
                    n = (const uint8_t *)rm_rdptr(st, 0x04);
                    ni = (int32_t)ren_rd32(poly, 2) >> 0x10;
                    (void)ren_call(
                        ops, 0x4C5FF8,
                        (int32_t)(uintptr_t)(
                            n + (size_t)ni * 8),
                        (int32_t)(uintptr_t)rm_rdptr(
                            st, 0x120),
                        0, 0);
                    {
                        double d74 = (double)fit_rdflt(
                            st, 0x54);
                        fit_wrflt(
                            st, 0x34,
                            (float)((double)(int16_t)
                                        rm_rd16(poly, 6)
                                    * (double)fit_rdflt(
                                        st, 0x18)
                                    * d74));
                        fit_wrflt(
                            st, 0x74,
                            (float)((double)(int16_t)
                                        rm_rd16(poly, 8)
                                    * (double)fit_rdflt(
                                        st, 0x1C)
                                    * d74));
                    }
                    if (ren_call(ops, 0x4D6E10, 0, 0, 0, 0)
                        == 0)
                        goto next_poly;
                }
            } else if (e3c >= 3) {
                int32_t i;
                ren_wr32f(st, 0x5C, 0);
                ren_wr32f(st, 0x70, 0x46FFFE00u);
                for (i = 0; i < e3c; i++) {
                    uint8_t *v = g->pool + (size_t)i * 0x34;
                    float d74 = fit_rdflt(st, 0x54);
                    float z;
                    rm_wrptr(st, 0x120 + (size_t)i * 4, v);
                    ren_wr32f(v, 0x28, 0x3DCCCCCDu);
                    fit_wrflt(v, 0x2C, *g->clip_range);
                    fit_wrflt(v, 0xC,
                              (float)(int32_t)(
                                  ((uint32_t)rm_rd16(esi_w, 0)
                                   << 12)
                                  + 0x800u));
                    fit_wrflt(v, 0x10,
                              (float)(int32_t)(
                                  ((uint32_t)rm_rd16(esi_w, 2)
                                   << 12)
                                  + 0x800u));
                    esi_w += 4;
                    if (flag50) {
                        if (ren_call(ops, 0x4D7270, i, 0, 0,
                                     0)
                            == 0)
                            goto next_poly;
                    } else {
                        const uint8_t *n = (const uint8_t *)
                            rm_rdptr(st, 0x04);
                        int32_t ni =
                            (int32_t)ren_rd32(
                                poly, 2 + (size_t)i * 2)
                            >> 0x10;
                        (void)ren_call(
                            ops, 0x4C5FF8,
                            (int32_t)(uintptr_t)(
                                n + (size_t)ni * 8),
                            (int32_t)(uintptr_t)v, 0, 0);
                    }
                    fit_wrflt(v, 0,
                              (float)((double)fit_rdflt(v, 0)
                                      * (double)d74));
                    fit_wrflt(v, 4,
                              (float)((double)fit_rdflt(v, 4)
                                      * (double)d74));
                    fit_wrflt(v, 8,
                              (float)((double)fit_rdflt(v, 8)
                                      * (double)d74));
                    z = fit_rdflt(v, 8);
                    if (z < fit_rdflt(st, 0x70))
                        fit_wrflt(st, 0x70, z);
                    if (z > fit_rdflt(st, 0x5C))
                        fit_wrflt(st, 0x5C, z);
                }
                if ((int32_t)ren_rd32(st, 0x5C)
                    <= (int32_t)0x3F800000)
                    goto next_poly;
                if ((int32_t)ren_rd32(st, 0x58) == 0x1C84
                    || (int32_t)ren_rd32(st, 0x58) == 0x1C88)
                    (void)ren_call(ops, 0x4D77AC, 0, 0, 0,
                                   0);
                if ((int32_t)ren_rd32(st, 0x58) == 0x1C89)
                    (void)ren_call(ops, 0x4D7504, 0, 0, 0,
                                   0);
            }
            goto clip_stage;
        next_poly:
            rm_wrptr(st, 0x68,
                     poly + (size_t)poly[2] * 4);
            continue;
        clip_stage:
            (void)vend;
            /* Sprite helpers expand the command to four vertices. */
            rm_wrptr(st, 0x118,
                     g->pool + (size_t)ren_rd32(st, 0x11C) * 0x34);
            {
                static const struct {
                    uint8_t ecx;
                    int8_t stk;
                    uint8_t first; /* 1: eax=pong */
                    uint16_t gate; /* state off, <3 skips */
                } clips[5] = { { 0xA, 1, 1, 0xC4 },
                               { 0, 1, 0, 0x11C },
                               { 0, -1, 1, 0xC4 },
                               { 1, 1, 0, 0x11C },
                               { 1, -1, 1, 0xC4 } };
                int32_t ci;
                for (ci = 0; ci < 5; ci++) {
                    int32_t stk = clips[ci].stk;
                    (void)fit_call_s(
                        ops, 0x4D5BD4,
                        (int32_t)(uintptr_t)(
                            clips[ci].first ? *g->pong
                                            : *g->ping),
                        (int32_t)(uintptr_t)(
                            clips[ci].first ? *g->ping
                                            : *g->pong),
                        2, clips[ci].ecx, &stk, 1);
                    if ((int32_t)ren_rd32(st,
                                          clips[ci].gate)
                        < 3)
                        goto next_poly;
                }
                if (ren_rd32(st, 0x30) != 0) {
                    int32_t stk = 1;
                    (void)fit_call_s(
                        ops, 0x4D5BD4,
                        (int32_t)(uintptr_t)*g->ping,
                        (int32_t)(uintptr_t)*g->pong, 0xB,
                        2, &stk, 1);
                    if ((int32_t)ren_rd32(st, 0x11C) < 3)
                        goto next_poly;
                    *g->ping = *g->pong;
                }
            }
            /* depth value */
            if ((rm_rd16(rec, 0x1A) & 0x7FF8) != 0) {
                ren_wr32f(st, 0x94,
                          (ren_rd32(rec, 0x18) * 2) >> 0x14);
                ren_wr32f(st, 0x84, 1);
            } else {
                const uint8_t *o5 = (const uint8_t *)
                    rm_rdptr(entry, 0x14);
                uint32_t base = ren_rd32(o5, 0);
                if (base != 0) {
                    ren_wr32f(st, 0x94, base);
                    ren_wr32f(st, 0x84, 1);
                } else {
                    const uint8_t *pp = *g->ping;
                    int32_t cnt = (int32_t)ren_rd32(pp, 0);
                    int32_t j;
                    ren_wr32f(st, 0x5C, 0);
                    ren_wr32f(st, 0x70, 0x47000000u);
                    for (j = 0; j < cnt; j++) {
                        const uint8_t *v = (const uint8_t *)
                            rm_rdptr(pp, 4 + (size_t)j * 4);
                        float z = fit_rdflt(v, 8);
                        if (z > fit_rdflt(st, 0x5C))
                            fit_wrflt(st, 0x5C, z);
                        if (z < fit_rdflt(st, 0x70))
                            fit_wrflt(st, 0x70, z);
                    }
                    ren_wr32f(st, 0x94,
                              (uint32_t)fist_nearest(
                                  fit_rdflt(st, 0x5C)));
                }
            }
            /* texture colour or flat */
            if ((poly[0] & 0x7F) == 0) {
                ren_wr32f(st, 0xB8, 3);
                *g->flags = (*g->flags & ~0xFFu)
                    | ((uint8_t)*g->flags & 0xEE);
            } else {
                const uint8_t *tex;
                int32_t ti;
                uint32_t db0;
                rm_wr16(st, 0x170,
                        (uint16_t)(rm_rd16(esi_w, 0)
                                   & 0x1FF));
                ti = (int32_t)ren_rd32(st, 0x16E) >> 0x10;
                tex = g->textures + (size_t)ti * 0x30;
                db0 = ren_rd32(st, 0x90);
                {
                    const uint8_t *pix = (const uint8_t *)
                        rm_rdptr(tex, 0);
                    const uint8_t *pal = (const uint8_t *)
                        rm_rdptr(tex, 0xC);
                    uint32_t dl = pix[(db0 >> 0x10) & 0xFF];
                    db0 = rm_rd16(pal, (size_t)dl * 2);
                }
                db0 = (uint32_t)ren_call(ops, 0x4E813C,
                                         (int32_t)db0, 0, 0,
                                         0);
                ren_wr32f(st, 0x90, db0);
                if (*g->v_52d1dc == 0
                    || fit_rdflt(st, 0x70) < *g->f_52d1e0)
                    *g->flags = (*g->flags & ~0xFFu)
                        | ((uint8_t)*g->flags | 1);
                if (ren_rd32(tex, 0x10) != 0)
                    *g->flags = (*g->flags & ~0xFFu)
                        | ((uint8_t)*g->flags | 8);
                ren_wr32f(st, 0xB8,
                          (uint32_t)((rm_rd16(vend, 0)
                                       & 0x3000)
                                      >> 0xC));
            }
            {
                const uint8_t *pp = *g->ping;
                int32_t cnt = (int32_t)ren_rd32(pp, 0);
                int32_t j;
                for (j = 0; j < cnt; j++)
                    (void)ren_call(
                        ops, 0x4C623C,
                        (int32_t)(uintptr_t)rm_rdptr(
                            pp, 4 + (size_t)j * 4),
                        0, 0, 0);
            }
            /* fog */
            {
                uint32_t fl = *g->flags | 0x40;
                if (ren_rd32(st, 0x6C) == 0) {
                    ren_wr32f(st, 0x60, 0x49742400u);
                    *g->flags = fl;
                } else if (rm_rd16(obj5, 0x168) == 0) {
                    if ((ren_rd32(poly, 0x14) & 0x7E)
                        == 0x7E) {
                        ren_wr32f(st, 0x60, 0x49742400u);
                        *g->flags = fl;
                    } else {
                        float d80 = (float)(
                            (double)((ren_rd32(poly, 0x14)
                                       << 0x19)
                                      >> 0x1A)
                            * (double)*g->f_52d414 * *g->k880);
                        float d90;
                        fit_wrflt(st, 0x60, d80);
                        d90 = fit_rdflt(st, 0x70);
                        if (((uint8_t)*g->flags & 1) == 0) {
                            if (d90 >= d80) {
                                ren_wr32f(
                                    st, 0x90,
                                    (uint32_t)*g->fog_colour);
                            } else {
                                int32_t stk[5];
                                stk[0] = rm_fbits(d90);
                                stk[1] = 0;
                                stk[2] = rm_fbits(d80);
                                stk[3] = (int32_t)ren_rd32(
                                    st, 0x90);
                                stk[4] = *g->fog_colour;
                                ren_wr32f(
                                    st, 0x90,
                                    (uint32_t)fit_call_s(
                                        ops, 0x4D9084, 0, 0,
                                        0, 0, stk, 5));
                            }
                        } else if (d90 > d80) {
                            ren_wr32f(
                                st, 0x90,
                                (uint32_t)*g->fog_colour);
                            *g->flags = (*g->flags & ~0xFFu)
                                | ((uint8_t)*g->flags
                                   & 0xEE);
                        }
                    }
                } else {
                    fit_wrflt(st, 0x60,
                              (float)((double)*g->f_52d414
                                      / (double)(int16_t)
                                          rm_rd16(obj5,
                                                  0x168)));
                }
            }
            if ((int32_t)ren_rd32(st, 0x58) == 0x1CB6
                || flag50 == 1)
                *g->flags = (*g->flags & ~0xFFu)
                    | ((uint8_t)*g->flags | 2);
            {
                int32_t ti = (int32_t)ren_rd32(st, 0x16E)
                    >> 0x10;
                const uint8_t *tex = g->textures
                    + (size_t)ti * 0x30;
                if (*g->v_52d2a0 != 0
                    && ((uint8_t)*g->flags & 1) != 0
                    && ren_rd32(tex, 0x14) != 0) {
                    (void)ren_call(ops, 0x4D6884, 0, 0, 0,
                                   0);
                } else {
                    ren_wr32f(st, 0xB0, 0);
                    ren_wr32f(st, 0xA8, 0);
                    ren_wr32f(st, 0xA4, 0);
                }
            }
            if ((ren_call(ops, 0x4E729C, 0, 0, 0, 0) & 0xFF)
                == 0) {
                if (((uint8_t)*g->flags & 0x10) != 0)
                    (void)ren_call(ops, 0x4D5E70, 0, 0, 0,
                                   0);
                (void)ren_call(ops, 0x4D638C,
                               (int32_t)(uintptr_t)a0, 0, 0,
                               0);
            } else {
                (void)ren_call(ops, 0x4D7950,
                               (int32_t)(uintptr_t)a0, 0, 0,
                               0);
            }
            goto next_poly;
        }
    }
    ren_wr32f(a0, 0x8008, ren_rd32(st, 0xB4));
    return (int32_t)ren_rd32(st, 0xB4);
}

/* 0x4D7270. Transform the face normal without a translation. The first
 * facing test uses the still-wide products from 0x4D72F9..0x4D732C.
 * Subsequent tests and the projection reload the stored floats. */
int32_t ow_project_corner(int32_t index, const uint8_t *s,
                          const uint8_t *node, const float *view)
{
    static const int32_t forward[3] = { 0, 0, 4095 };
    const uint8_t *poly = (const uint8_t *)rm_rdptr(s, 0x68);
    const int32_t *m = (const int32_t *)(node + 0x24);
    const uint8_t *obj, *base;
    float *dst;
    float normal[3], point[3], inv[3];
    volatile float dir[3], offset[3];
    double wide[3], axis[3], h;
    int32_t in[3], tmp[3], i, vi;

    inv[0] = fit_rdflt(s, 0x24);
    inv[1] = fit_rdflt(s, 0x20);
    inv[2] = 1.0f;
    for (i = 0; i < 3; ++i)
        in[i] = (int16_t)rm_rd16(poly, 0x0C + 2 * i);
    ow_vec3_xform_f(view, in, normal);
    normal[0] *= inv[0];
    normal[1] *= inv[1];
    ow_mat3_mul_vec(m, forward, tmp);
    for (i = 0; i < 3; ++i) {
        wide[i] = (double)tmp[i] * inv[i];
        dir[i] = (float)wide[i];
    }
    if (wide[1] * normal[1] + wide[0] * normal[0]
        + wide[2] * normal[2] <= 0.0)
        return 0;

    obj = (const uint8_t *)rm_rdptr(s, 0x88);
    base = (const uint8_t *)rm_rdptr(obj, 0x14);
    for (i = 0; i < 3; ++i)
        in[i] = (int32_t)(ren_rd32(base, 0xEC + 4 * i)
                          + ren_rd32(node, 0x18 + 4 * i));
    ow_mat3_mul_vec(m, in, tmp);
    for (i = 0; i < 3; ++i) {
        offset[i] = (float)((double)tmp[i] * inv[i]);
        axis[i] = (double)dir[i] / 4096.0;
    }
    if (!((double)dir[1] * offset[1] + (double)dir[0] * offset[0]
          + (double)dir[2] * offset[2] < 0.0))
        return 0;

    vi = (int16_t)rm_rd16(poly, 4 + 2 * index);
    base = (const uint8_t *)rm_rdptr(s, 4);
    ow_vec3_xform_f16(view, (const int16_t *)(base + vi * 8), point);
    point[0] *= inv[0];
    point[1] *= inv[1];
    h = (point[1] - 8.0 * offset[1]) * axis[1]
        + (point[0] - 8.0 * offset[0]) * axis[0]
        + (point[2] - 8.0 * offset[2]) * axis[2];
    dst = (float *)rm_rdptr(s, 0x120 + 4 * index);
    for (i = 0; i < 3; ++i)
        dst[i] = (float)(point[i] - axis[i] * h);
    dst[0] *= fit_rdflt(s, 0x18);
    dst[1] *= fit_rdflt(s, 0x1C);
    return 1;
}

uint32_t ow_rgb_to_pixel16(uint32_t rgb, uint8_t layout)
{
    uint32_t blue = (rgb >> 3) & 31;
    if (layout == 0)
        return ((rgb >> 9) & 0x7C00) | ((rgb >> 6) & 0x3E0) | blue;
    if (layout == 1)
        return ((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x7E0) | blue;
    return 0;
}

static uint64_t bucket_pair(uint32_t eax, uint32_t edx)
{
    return ((uint64_t)edx << 32) | eax;
}

/* 0x4F31E8. Link toward index zero and initialize every tail.
 * Reject counts outside the allocated range instead of walking
 * off the table. The game supplies 0x1000 at 0x479E1F. */
uint64_t ow_buckets_reverse(uint8_t *owner, int32_t count, uint8_t **current)
{
    uint8_t *heads = rm_rdptr(owner, 0);
    int32_t i;
    if (count <= 0 || count > 4096)
        return bucket_pair(0, count);
    for (i = count - 1; i > 0; --i) {
        rm_wrptr(heads, 4 * i, heads + 4 * (i - 1));
        rm_wrptr(owner, 0x4004 + 4 * i, heads + 4 * i);
    }
    rm_wrptr(heads, 0, NULL);
    rm_wrptr(owner, 0x4004, heads);
    *current = owner;
    return bucket_pair(0, (uint32_t)(uintptr_t)heads);
}

/* 0x4F3244. The last head is the software sentinel. Its tail
 * remains untouched. The original queries the mode again. */
uint64_t ow_buckets_forward(uint8_t *owner, int32_t count, uint8_t **current,
                            const ow_render_ops *ops)
{
    uint8_t *heads;
    int32_t i;
    if ((uint8_t)ren_call(ops, 0x4E729C, 0, 0, 0, 0))
        return ow_buckets_reverse(owner, count, current);
    if (count <= 0 || count > 4096)
        return bucket_pair(0, count);
    heads = rm_rdptr(owner, 0);
    for (i = 0; i < count - 1; ++i) {
        rm_wrptr(heads, 4 * i, heads + 4 * (i + 1));
        rm_wrptr(owner, 0x4004 + 4 * i, heads + 4 * i);
    }
    rm_wrptr(heads, 4 * i, NULL);
    *current = owner;
    return bucket_pair((uint32_t)(uintptr_t)heads, (uint32_t)count);
}

/* 0x4F31A8 and the identical entry at 0x4F31C8. */
uint64_t ow_buckets_begin(uint8_t *owner, int32_t count, uint8_t **current,
                          const ow_render_ops *ops)
{
    if ((uint8_t)ren_call(ops, 0x4E729C, 0, 0, 0, 0))
        return ow_buckets_reverse(owner, count, current);
    return ow_buckets_forward(owner, count, current, ops);
}

/* 0x4F1564. Visit 4096 heads in descending order. Each list
 * terminates at the previous head or NULL. The next link is
 * fetched after drawing. Return incoming EDI and the final link. */
uint64_t ow_buckets_d3d(uint8_t *heads, int32_t edi, uint8_t *display,
                        const ow_render_ops *ops)
{
    int32_t i;
    uint32_t next = 0;
    for (i = 4095; i >= 0; --i) {
        uint8_t *p = heads + 4 * i;
        uint32_t stop = (uint32_t)(uintptr_t)p - 4u;
        for (;;) {
            next = ren_rd32(p, 0);
            if (!next || next == stop)
                break;
            p = (uint8_t *)(uintptr_t)next;
            (void)ren_call(ops, 0x4F15B4, (int32_t)(uintptr_t)display,
                           (int32_t)next, 0, 0);
        }
    }
    return bucket_pair((uint32_t)edi, next);
}

/* 0x4E7D20 retries the mode query on a zero result. */
int32_t ow_buckets_device(uint8_t *heads, int32_t edi, uint8_t *display,
                          const ow_render_ops *ops)
{
    int32_t mode = ren_call(ops, 0x4F0A24, 0, 0, 0, 0);
    if (mode)
        return (int32_t)ow_buckets_d3d(heads, edi, display, ops);
    mode = ren_call(ops, 0x4F0A24, 0, 0, 0, 0);
    if (mode)
        return (int32_t)(((uint32_t)mode & 0xFFFFFF00u) | 1);
    return ow_buckets_draw(heads, edi, display, ops);
}

/* 0x4F32EC. The software loop stops at head 4095. Every chain
 * ends at the next head. Lock and unlock bracket the entire pass. */
int32_t ow_buckets_draw(uint8_t *heads, int32_t edi, uint8_t *display,
                        const ow_render_ops *ops)
{
    int32_t i;
    if ((uint8_t)ren_call(ops, 0x4E729C, 0, 0, 0, 0)) {
        int32_t mode = ren_call(ops, 0x4E729C, 0, 0, 0, 0);
        return (uint8_t)mode == 1 ?
            ow_buckets_device(heads, edi, display, ops) : mode;
    }
    (void)ren_call(ops, 0x4E7B5C, 0, 0, 0, 0);
    for (i = 0; i < 4095; ++i) {
        uint8_t *p = heads + 4 * i;
        uint8_t *stop = p + 4;
        while ((p = rm_rdptr(p, 0)) != stop && p != NULL)
            (void)ren_call(ops, 0x4F9FC4, (int32_t)(uintptr_t)p, 0, 0, 0);
    }
    return ren_call(ops, 0x4E7B78, 0, 0, 0, 0);
}

static int32_t packet_draw_software(uint8_t *packet, const ow_render_ops *ops)
{
    (void)ren_call(ops, 0x4E7B5C, 0, 0, 0, 0);
    (void)ren_call(ops, 0x4F9FC4, (int32_t)(uintptr_t)packet, 0, 0, 0);
    return ren_call(ops, 0x4E7B78, 0, 0, 0, 0);
}

/* 0x4E7D54 uses the same default lock arguments as 0x4E7B5C. */
int32_t ow_packet_device(uint8_t *packet, uint8_t *display,
                         int32_t ecx_in, const ow_render_ops *ops)
{
    int32_t mode = ren_call(ops, 0x4F0A24, 0, 0, 0, 0);
    if (mode)
        return ren_call(ops, 0x4F15B4, (int32_t)(uintptr_t)display,
                        (int32_t)(uintptr_t)packet, 0, ecx_in);
    mode = ren_call(ops, 0x4F0A24, 0, 0, 0, 0);
    if (mode)
        return (int32_t)(((uint32_t)mode & 0xFFFFFF00u) | 1);
    return packet_draw_software(packet, ops);
}

int32_t ow_packet_draw(uint8_t *packet, uint8_t *display,
                       int32_t ecx_in, const ow_render_ops *ops)
{
    if ((uint8_t)ren_call(ops, 0x4E729C, 0, 0, 0, 0))
        return ow_packet_device(packet, display, ecx_in, ops);
    return packet_draw_software(packet, ops);
}

/* 0x4EEBCC and 0x4EEC98 resolve selector 1 even when it comes
 * from the display's default surface slot. */
static void *resolve_surface(const uint8_t *display, void *selected)
{
    if (!selected)
        selected = rm_rdptr(display, 0x14);
    return (uintptr_t)selected == 1 ? rm_rdptr(display, 0x0C) : selected;
}

uint64_t ow_surface_lock(uint8_t *display, void *selected, uint32_t *out_target,
                         uint32_t *out_pitch, void *rect, uint32_t *target,
                         uint32_t *pitch, const ow_bucket_surface_ops *surface,
                         const ow_render_ops *ops)
{
    uint32_t desc[27], row, ecx = (uint32_t)(uintptr_t)out_pitch;
    void *p = resolve_surface(display, selected);
    int32_t result;
    memset(desc, 0, sizeof desc);
    desc[0] = sizeof desc;
    result = surface->lock(p, rect, desc);
    if (!result) {
        *(out_target ? out_target : target) = desc[0x24 / 4];
        /* 0x4F9F7C writes the current global target back to itself. */
        row = desc[0x10 / 4];
        if (out_pitch) {
            *out_pitch = row;
        } else if (row != ren_rd32(display, 0x60)) {
            *pitch = row;
            ren_wr32f(display, 0x60, row);
            (void)ren_call(ops, 0x4F9EB0, (int32_t)row, 0, 0, 0);
        }
        /* Windowed primary offsets apply to the global target even
         * when the caller supplied both local outputs. */
        if (p == rm_rdptr(display, 0x0C) && !ren_rd32(display, 0x70)) {
            ecx = ren_rd32(display, 0x7C);
            *target += ren_rd32(display, 0x60) * ecx
                     + 2u * ren_rd32(display, 0x78);
        }
    }
    return ((uint64_t)ecx << 32) | (uint32_t)result;
}

int32_t ow_surface_unlock(const uint8_t *display, void *selected, void *address,
                          uint32_t *target, const ow_bucket_surface_ops *surface)
{
    int32_t result = surface->unlock(resolve_surface(display, selected), address);
    *target = 0;
    return result;
}

/* 0x4E7B5C and 0x4E7B78 supply no explicit surface or outputs. */
int32_t ow_backbuffer_lock(uint8_t *display, uint32_t *target, uint32_t *pitch,
                           const ow_bucket_surface_ops *surface,
                           const ow_render_ops *ops)
{
    return (int32_t)(uint32_t)ow_surface_lock(display, NULL, NULL, NULL, NULL,
                                              target, pitch, surface, ops);
}

int32_t ow_backbuffer_unlock(const uint8_t *display, uint32_t *target,
                             const ow_bucket_surface_ops *surface)
{
    return ow_surface_unlock(display, NULL, NULL, target, surface);
}

uint8_t *ow_view_slot_free(uint8_t *slots)
{
    int i;
    for (i = 0; i < 16; ++i)
        if (!ren_rd32(slots, 0x7C * i + 4))
            return slots + 0x7C * i;
    return NULL;
}

int32_t ow_view_parameters(uint32_t base, int32_t mode)
{
    return (int32_t)(base + 0x38u + 0x94u * (uint32_t)mode);
}

/* Fold the only two callers of each bucket helper into the emitters.
 * 0x4F319C prepends. 0x4F3150 normally appends with a sentinel at the
 * next slot and a tail pointer that initially points at the head. */
static uint8_t *packet_link(uint8_t *ctx, const ow_packet_globals *g,
                            uint8_t *packet, int d3d)
{
    uint8_t *s = g->state;
    ow_depth_globals depth;
    int32_t key;
    uint8_t *slot;
    depth.mode = (const int32_t *)(s + 0x84);
    depth.bias = (const int32_t *)(s + 0x8C);
    depth.flags = (const uint8_t *)g->flags + 1;
    key = ow_depth_quantize((int32_t)ren_rd32(s, 0x94), &depth);
    slot = (uint8_t *)rm_rdptr(ctx, 0) + 4 * key;
    if (d3d || g->device) {
        ren_wr32f(packet, 0, ren_rd32(slot, 0));
        rm_wrptr(slot, 0, packet);
    } else {
        uint8_t *tails = g->bucket_owner;
        uint32_t offset = (uint32_t)(uintptr_t)slot - ren_rd32(tails, 0);
        uint8_t *last = (uint8_t *)rm_rdptr(tails, 0x4004 + offset);
        if (rm_rdptr(slot, 0) == slot + 4)
            rm_wrptr(slot, 0, packet);
        rm_wrptr(last, 0, packet);
        rm_wrptr(tails, 0x4004 + offset, packet);
        rm_wrptr(packet, 0, slot + 4);
    }
    return slot;
}

/* FISTP returns the integer indefinite on a masked invalid conversion. */
static int32_t packet_round(float x)
{
    if (!(x >= -2147483648.0f && x < 2147483648.0f))
        return (int32_t)0x80000000u;
    return fist_nearest(x);
}

static int32_t packet_line(uint8_t *ctx, const ow_packet_globals *g,
                           uint8_t *p, int d3d)
{
    uint32_t rgb = ren_rd32(g->state, 0x90);
    int i;
    rm_wrptr(g->state, 0x38, p);
    p[4] = (uint8_t)(rgb >> (d3d ? 0 : 16));
    p[5] = (uint8_t)(rgb >> 8);
    p[6] = (uint8_t)(rgb >> (d3d ? 16 : 0));
    p[7] = 0x40;
    for (i = 0; i < 4; ++i) {
        const uint8_t *v = (const uint8_t *)rm_rdptr(g->ping, 4 + (i / 2) * 4);
        int32_t xy = packet_round(fit_rdflt(v, 0x14 + (i & 1) * 4));
        rm_wr16(p, 8 + 2 * i, (uint16_t)(d3d ? xy : (xy >> 5) - 16));
    }
    packet_link(ctx, g, p, d3d);
    rm_wrptr(g->state, 0xB4, p + 16);
    return (int32_t)(uintptr_t)(p + 16);
}

/* 0x4D5E70 prepares seven perspective interpolation planes in
 * the software type A0 record. Each row has U, V, light XYZ,
 * brightness and reciprocal Z. Values refer to vertex zero. */
enum gradient_component {
    GRAD_U, GRAD_V, GRAD_X, GRAD_Y, GRAD_Z, GRAD_BRIGHT, GRAD_Q
};

struct gradient_basis {
    double x0, x1, y0, y1, inv;
};

/* Force the single-precision stores seen in the x87 sequence.
 * FST followed by continued use of ST(0) leaves a wider value
 * than a subsequent FLD of that same temporary. */
static double gradient_single(double value)
{
    volatile float stored = (float)value;
    return stored;
}

static void gradient_emit(uint8_t *packet, const struct gradient_basis *b,
                          unsigned channel, double value0,
                          double value1, double value2)
{
    size_t pos = 0x14 + 4 * channel;
    double delta0, delta1, x0, y1;
    if (channel >= GRAD_X && channel <= GRAD_Z) {
        /* 4D61F6..4D6288 spill all X products, but retain Y0/Z0. */
        if (channel == GRAD_X)
            value0 = gradient_single(value0);
        value1 = gradient_single(value1);
        value2 = gradient_single(value2);
    }
    delta0 = value0 - value2;
    delta1 = value1 - value2;
    if (channel == GRAD_X)
        delta1 = gradient_single(delta1);
    /* Reload Y0-Y2 for dx at 4D62DC. For dy only, reload
     * V1-V2, Y1-Y2 and Z1-Z2 at 4D6097, 4D6317 and 4D632F. */
    x0 = channel == GRAD_Y ? gradient_single(delta0) : delta0;
    y1 = (channel == GRAD_V || channel == GRAD_Y || channel == GRAD_Z)
        ? gradient_single(delta1) : delta1;
    fit_wrflt(packet, pos, (float)((delta1 * b->y0 - x0 * b->y1) * b->inv));
    fit_wrflt(packet, pos + 0x1C,
              (float)((delta0 * b->x1 - y1 * b->x0) * b->inv));
    fit_wrflt(packet, pos + 0x38, (float)value0);
}

void ow_polygon_gradients(const ow_packet_globals *g)
{
    uint32_t flags = *g->flags;
    uint8_t *s = g->state;
    uint8_t *p;
    const uint8_t *v[3];
    struct gradient_basis basis;
    double q[3], w[3];
    unsigned i, j;
    if (!(flags & 0x4081u))
        return;
    for (i = 0; i < 3; ++i) {
        uint8_t *vertex = g->pool + 0x34 * i;
        if (ren_rd32(s, 0xBC))
            ow_vec3_project(g->view + 16, (float *)vertex);
        v[i] = vertex;
        q[i] = fit_rdflt(vertex, 0x30);
    }
    basis.x0 = gradient_single((double)fit_rdflt(v[0], 0x14)
                               - fit_rdflt(v[2], 0x14));
    basis.x1 = gradient_single((double)fit_rdflt(v[1], 0x14)
                               - fit_rdflt(v[2], 0x14));
    basis.y0 = gradient_single((double)fit_rdflt(v[0], 0x18)
                               - fit_rdflt(v[2], 0x18));
    basis.y1 = gradient_single((double)fit_rdflt(v[1], 0x18)
                               - fit_rdflt(v[2], 0x18));
    /* 4D5F27..4D5F8F store the reciprocal without a zero-area test. */
    basis.inv = gradient_single(1.0 / (basis.x1 * basis.y0
                                        - basis.x0 * basis.y1));
    p = (uint8_t *)rm_rdptr(s, 0xB4);
    gradient_emit(p, &basis, GRAD_Q, q[0], q[1], q[2]);
    fit_wrflt(p, 0x70, fit_rdflt(v[0], 0x14) - 16.0f);
    fit_wrflt(p, 0x74, fit_rdflt(v[0], 0x18) - 16.0f);
    if (flags & 1) {
        for (j = 0; j < 2; ++j) {
            for (i = 0; i < 3; ++i)
                w[i] = fit_rdflt(v[i], 0x0C + j * 4) * q[i];
            gradient_emit(p, &basis, GRAD_U + j, w[0], w[1], w[2]);
        }
    }
    if (flags & 0x80)
        gradient_emit(p, &basis, GRAD_BRIGHT, fit_rdflt(s, 0xA8) * q[0],
                      fit_rdflt(s, 0xB0) * q[1], fit_rdflt(s, 0xA4) * q[2]);
    if (flags & 0x4000) {
        uint32_t index = ren_rd32(s, 0x0C);
        const uint8_t *light = g->lights + index * 0x7C;
        rm_wr16(p, 0x0E, (uint16_t)index);
        for (j = 0; j < 3; ++j) {
            double origin = fit_rdflt(light, 0x54 + j * 4);
            for (i = 0; i < 3; ++i)
                w[i] = (fit_rdflt(v[i], j * 4) - origin) * q[i];
            gradient_emit(p, &basis, GRAD_X + j, w[0], w[1], w[2]);
        }
    }
    rm_wrptr(s, 0x50, p);
}

/* 0x4D64AA. The fixed triangle drives texture interpolation even
 * when the clipped polygon that follows it has more vertices. */
static void packet_affine(uint8_t *p, const ow_packet_globals *g)
{
    uint8_t *s = g->state;
    int32_t level, i, k;
    rm_wrptr(s, 0x44, p);
    p[7] = 0x90;
    ren_wr32f(p, 0x44, (uint32_t)(int16_t)rm_rd16(s, 0x170));
    if (ren_rd32(s, 0x6C)) {
        volatile float f = (float)((4096.0 / fit_rdflt(s, 0x60))
                                   * fit_rdflt(s, 0x70));
        if (*g->flags & 0x80)
            f -= fit_rdflt(s, 0xA8);
        level = packet_round(f);
    } else {
        level = (int32_t)ren_rd32(p, 8);
    }
    if (level < 0)
        level = 0;
    if (level > 4095)
        level = 4095;
    ren_wr32f(p, 8, (uint32_t)level & 0x1F00);
    for (i = 0; i < 3; ++i) {
        uint8_t *v = g->pool + 0x34 * i;
        if (ren_rd32(s, 0xBC))
            ow_vec3_project(g->view + 16, (float *)v);
        for (k = 0; k < 4; ++k) {
            int off = 0x0C + 8 * i + 4 * (k & 1) + (k / 2) * 24;
            ren_wr32f(p, off, (uint32_t)packet_round(fit_rdflt(v, 0x0C + k * 4)));
        }
    }
}

int32_t ow_packet_software(uint8_t *ctx, const ow_packet_globals *g)
{
    uint8_t *s = g->state;
    uint8_t *p = (uint8_t *)rm_rdptr(s, 0xB4);
    int32_t n = (int32_t)ren_rd32(g->ping, 0), i;
    uint32_t flags = *g->flags;
    uint8_t *end;

    if (n == 2)
        return packet_line(ctx, g, p, 0);
    p[6] = (uint8_t)n;
    if (flags & 1) {
        rm_wr16(p, 4, (uint16_t)flags);
        if (flags & 0x10) {
            /* Preserve gradients already written by 0x4D5E70. */
            rm_wrptr(s, 0x50, p);
            p[7] = 0xA0;
            ren_wr32f(p, 8, ren_rd32(s, 0x90));
            rm_wr16(p, 0x0C, rm_rd16(s, 0x170));
            fit_wrflt(p, 0x10, fit_rdflt(s, 0x60));
            fit_wrflt(p, 0x68, (float)(fit_rdflt(s, 0x70) * 0.8));
            fit_wrflt(p, 0x6C, (float)(fit_rdflt(s, 0x5C) * 1.2));
            end = p + 0x78;
        } else {
            packet_affine(p, g);
            end = p + 0x48;
        }
    } else {
        rm_wrptr(s, 0x64, p);
        rm_wr16(p, 4, (uint16_t)ow_rgb_to_pixel16(ren_rd32(s, 0x90),
                                                  g->pixel_layout));
        p[7] = 0xB0;
        end = p + 8;
    }
    for (i = 0; i < n; ++i) {
        const uint8_t *v = (const uint8_t *)rm_rdptr(g->ping, 4 + 4 * i);
        ren_wr32f(end, 0, (uint32_t)packet_round(fit_rdflt(v, 0x14)) | 1);
        ren_wr32f(end, 4, (uint32_t)packet_round(fit_rdflt(v, 0x18)) | 1);
        end += 8;
    }
    rm_wrptr(s, 8, end);
    packet_link(ctx, g, p, 0);
    rm_wrptr(s, 0xB4, end);
    return (int32_t)(uintptr_t)end;
}

/* 0x4D7A83. The untextured case ORs the alpha byte into the
 * existing colour, so its previous high bits can survive. */
static uint32_t packet_colour(uint32_t flags, int translucent,
                              uint32_t colour, int blend)
{
    if (flags & 2)
        return blend ? 0x64000000u : 0x3C000000u;
    if (flags & 1)
        return !translucent ? 0xFFFFFFFFu
                            : (blend ? 0x64FFFFFFu : 0xC0FFFFFFu);
    return colour | (translucent ? 0x80000000u : 0xFF000000u);
}

static uint32_t packet_fog(float z, float range)
{
    float f = (float)(255.0 - (double)z * 255.0 / range);
    if (rm_fbits(f) > 0x437F0000)
        return 0xFF000000u;
    if (!(f > 0.0f))
        return 0;
    return (uint32_t)(int32_t)f << 24;
}

/* 0x4D7950. Emit 32-byte transformed/lit vertices. The original
 * clamps the source screen coordinates in place and does not write
 * texture words for an untextured polygon. */
int32_t ow_packet_d3d(uint8_t *ctx, const ow_packet_globals *g)
{
    uint8_t *s = g->state;
    uint8_t *p = (uint8_t *)rm_rdptr(s, 0xB4);
    uint8_t *out, *slot;
    int32_t n = (int32_t)ren_rd32(g->ping, 0), i, k;
    int translucent = ren_rd32(s, 0x78) != 0, keyed = 0;
    uint32_t flags = *g->flags, colour;
    float range = fit_rdflt(s, 0x60);
    float scale[2], bias[2];

    if (n == 2)
        return packet_line(ctx, g, p, 1);
    colour = packet_colour(flags, translucent, ren_rd32(s, 0x90), g->blend);
    ren_wr32f(s, 0x90, colour);
    rm_wrptr(s, 0x48, p);
    rm_wr16(p, 4, (uint16_t)flags);
    p[6] = (uint8_t)n;
    p[7] = (uint8_t)(translucent ? 0x82 : 0x80);
    ren_wr32f(p, 0x0C, ren_rd32(s, 0xB8));
    fit_wrflt(p, 0x10, range);
    if (flags & 1) {
        int32_t id = (int16_t)rm_rd16(s, 0x170);
        const uint8_t *tex = g->textures + 0x30 * id;
        ren_wr32f(p, 8, (uint32_t)id);
        keyed = ren_rd32(tex, 0x10) != 0;
        for (k = 0; k < 2; ++k) {
            double size = (double)ren_rd32(tex, 4 + k * 4);
            if (keyed && !ren_rd32(tex, 0x2C)) {
                double inv = 1.0 / size;
                bias[k] = (float)(0.5 * inv);
                scale[k] = (float)(((size - 1.0) * inv) / (size * 4096.0));
            } else {
                bias[k] = 0.0f;
                scale[k] = (float)(1.0 / (size * 4096.0));
            }
        }
    }
    out = p + 0x14;
    for (i = 0; i < n; ++i) {
        uint8_t *v = (uint8_t *)rm_rdptr(g->ping, 4 + 4 * i);
        for (k = 0; k < 2; ++k) {
            float xy = fit_rdflt(v, 0x14 + 4 * k);
            float bound = fit_rdflt(s, 0x28 + 4 * k);
            if (xy < 0.0f)
                xy = 0.0f;
            if (xy > bound)
                xy = bound;
            fit_wrflt(v, 0x14 + 4 * k, xy);
            fit_wrflt(out, 4 * k, xy);
            if (flags & 1) {
                double uv = (double)fit_rdflt(v, 0x0C + 4 * k) * scale[k];
                if (keyed)
                    uv += bias[k];
                fit_wrflt(out, 0x18 + 4 * k, (float)uv);
            }
        }
        fit_wrflt(out, 8, fit_rdflt(v, 8));
        fit_wrflt(out, 0x0C, fit_rdflt(v, 0x30));
        ren_wr32f(out, 0x10, colour);
        ren_wr32f(out, 0x14, flags & 0x40 ? 0xFF000000u
                                         : packet_fog(fit_rdflt(v, 8), range));
        out += 0x20;
    }
    rm_wrptr(s, 0x10, out);
    slot = packet_link(ctx, g, p, 1);
    rm_wrptr(s, 0xB4, out);
    return (int32_t)(uintptr_t)slot;
}

/* 0x4D6E10. The right corners take different rounding paths.
 * At 0x4D6E9D the first addition uses the wide left edge. At
 * 0x4D6EB8 the second addition reloads its binary32 store. */
int32_t ow_sprite_point(uint8_t *s, uint32_t *flags)
{
    float *v = (float *)rm_rdptr(s, 0x120);
    float *b, *c, *d;
    double k = fit_rdflt(s, 0x54), left;
    float x = fit_rdflt(s, 0x34), y = fit_rdflt(s, 0x74);
    v[2] = (float)(v[2] * k);
    fit_wrflt(s, 0x5C, v[2]);
    if (rm_fbits(v[2]) <= 0x3F800000)
        return 0;
    b = (float *)rm_rdptr(s, 0x124);
    c = (float *)rm_rdptr(s, 0x128);
    d = (float *)rm_rdptr(s, 0x12C);
    v[0] = (float)(v[0] * k);
    v[1] = (float)(v[1] * k);
    left = (double)v[0] - x;
    fit_wrflt(s, 0x34, x + x);
    v[0] = (float)left;
    v[1] -= y;
    b[0] = (float)(left + fit_rdflt(s, 0x34));
    b[1] = v[1];
    b[2] = v[2];
    fit_wrflt(s, 0x74, y + y);
    c[0] = v[0] + fit_rdflt(s, 0x34);
    c[1] = v[1] + fit_rdflt(s, 0x74);
    c[2] = v[2];
    d[0] = v[0];
    d[1] = v[1] + fit_rdflt(s, 0x74);
    d[2] = v[2];
    fit_wrflt(s, 0x70, fit_rdflt(s, 0x5C));
    ren_wr32f(s, 0x11C, 4);
    *flags = (*flags | 0x20u) & ~0x10u;
    return 1;
}

/* 0x4D6F40 uses pool slots 4 and 5 directly. Slots 6 and 7
 * hold B-A and A cross (B-A). Keep both even for a zero width
 * direction. The length multiplies each wide cross component
 * by its single-precision store at 0x4D7024..0x4D704C. */
int32_t ow_sprite_segment(uint8_t *s, uint8_t *pool, uint32_t *flags)
{
    float *a = (float *)(pool + 4 * 0x34);
    float *b = (float *)(pool + 5 * 0x34);
    float *delta = (float *)(pool + 6 * 0x34);
    float *normal = (float *)(pool + 7 * 0x34);
    double wide[3], k = fit_rdflt(s, 0x54);
    volatile float length, factor;
    int i, j, h, reversed = a[2] > b[2];

    fit_wrflt(s, 0x70, reversed ? b[2] : a[2]);
    fit_wrflt(s, 0x5C, (float)(k * (reversed ? a[2] : b[2])));
    if ((int32_t)ren_rd32(s, 0x5C) <= 0x3F800000)
        return 0;
    for (i = 0; i < 3; ++i)
        delta[i] = b[i] - a[i];
    for (i = 0; i < 3; ++i) {
        j = (i + 1) % 3;
        h = (i + 2) % 3;
        wide[i] = (double)a[j] * delta[h] - (double)a[h] * delta[j];
        normal[i] = (float)wide[i];
    }
    length = (float)sqrt((wide[1] * normal[1] + wide[0] * normal[0])
                         + wide[2] * normal[2]);
    fit_wrflt(s, 0x70, (float)(k * fit_rdflt(s, 0x70)));
    if (!(rm_fbits(length) & 0x7FFFFFFF))
        return 0;
    factor = (float)(((double)fit_rdflt(s, 0x34) * fit_rdflt(s, 0x18)
                      / length) * k);
    for (i = 0; i < 3; ++i) {
        a[i] = (float)(a[i] * k);
        b[i] = (float)(b[i] * k);
        normal[i] *= factor;
        fit_wrflt(pool, i * 4, a[i] + normal[i]);
        fit_wrflt(pool, 0x34 + i * 4, a[i] - normal[i]);
        fit_wrflt(pool, 0x68 + i * 4, b[i] - normal[i]);
        fit_wrflt(pool, 0x9C + i * 4, b[i] + normal[i]);
    }
    ren_wr32f(s, 0x11C, 4);
    *flags |= 0x20;
    return 1;
}

static const uint8_t *uv_point(const uint8_t *s, int32_t i)
{
    const uint8_t *poly = (const uint8_t *)rm_rdptr(s, 0x68);
    int16_t index = (int16_t)rm_rd16(poly, 4 + 2 * i);
    return (const uint8_t *)rm_rdptr(s, 4) + 8 * index;
}

static double uv_wave(const int32_t *table, int32_t xy, int mult, uint32_t phase)
{
    return (double)ow_sin_4c51c4(table, (xy * mult + phase) & 0xFFFu);
}

/* 0x4D7504 selects a pair using the exact 2048.0f bit pattern.
 * The second pair is addressed even without consulting count. */
int32_t ow_uv_pair(const uint8_t *s, const int32_t *table)
{
    float *a = (float *)rm_rdptr(s, 0x120);
    float *b = (float *)rm_rdptr(s, 0x124);
    int first = rm_fbits(a[4]) == 0x45000000 || rm_fbits(b[4]) == 0x45000000;
    const uint8_t *p = uv_point(s, first ? 0 : 2);
    const uint8_t *q = uv_point(s, first ? 1 : 3);
    uint32_t phase = ren_rd32(s, 0x3C);
    if (!first) {
        a = (float *)rm_rdptr(s, 0x128);
        b = (float *)rm_rdptr(s, 0x12C);
    }
    a[3] = (float)(a[3] + (uv_wave(table, (int16_t)rm_rd16(p, 0), 17, phase) * 2.6 - 16384.0));
    b[3] = (float)(b[3] + (uv_wave(table, (int16_t)rm_rd16(q, 0), 9, phase) * 4.3 - 16384.0));
    a[4] = (float)(a[4] + (uv_wave(table, (int16_t)rm_rd16(p, 2), 7, phase) * 3.0 - 16384.0));
    b[4] = (float)(b[4] + (uv_wave(table, (int16_t)rm_rd16(q, 2), 23, phase) * 3.8 - 16384.0));
    return (int32_t)(uintptr_t)a;
}

/* 0x4D77AC stores the first adjustment to each coordinate before
 * the next addition. Combining both offsets loses one rounding. */
int32_t ow_uv_waves(const uint8_t *s, const int32_t *table, int32_t result)
{
    int32_t i, count = (int32_t)ren_rd32(s, 0x11C);
    uint32_t a = ren_rd32(s, 0x3C), b = ren_rd32(s, 0x40);
    for (i = 0; i < count; ++i) {
        const uint8_t *p = uv_point(s, i);
        int32_t x = (int16_t)rm_rd16(p, 0), y = (int16_t)rm_rd16(p, 2);
        volatile float *v = (float *)rm_rdptr(s, 0x120 + 4 * i);
        v[3] = (float)(v[3] + uv_wave(table, x, 17, a) * 2.6 * 0.5);
        v[3] = (float)(v[3] + uv_wave(table, y, 9, b) * 4.3 * 0.5);
        v[4] = (float)(v[4] + uv_wave(table, x, 7, b) * 3.0 * 0.5);
        v[4] = (float)(v[4] + uv_wave(table, y, 23, a) * 3.8 * 0.5);
        result = (int32_t)(uintptr_t)v;
    }
    return result;
}

/* render_hierarchy (0x4DDB1C), batch 137 - see
 * owhook.h. Work-record field offsets: node +0,
 * depth index +4, pos +8/+0xC/+0x10, counter +0x14,
 * shift +0x18. */
struct hier_push {
    const ow_hierarchy_globals *g;
    size_t cur;
};

static void hier_push_init(struct hier_push *p,
                           const ow_hierarchy_globals *g)
{
    p->g = g;
    p->cur = (size_t)*g->stack_n * 0x1C;
}

static void hier_push_rec(struct hier_push *p,
                          const uint8_t *node, int32_t f4,
                          const uint8_t *work, int32_t f14,
                          int32_t shift)
{
    uint8_t *w = p->g->work + p->cur;
    rm_wrptr(w, 0, node);
    ren_wr32f(w, 4, (uint32_t)f4);
    ren_wr32f(w, 8, ren_rd32(work, 8));
    ren_wr32f(w, 0xC, ren_rd32(work, 0xC));
    ren_wr32f(w, 0x10, ren_rd32(work, 0x10));
    ren_wr32f(w, 0x14, (uint32_t)f14);
    ren_wr32f(w, 0x18, (uint32_t)shift);
    if (*p->g->stack_n < 1000) {
        *p->g->stack_n += 1;
        p->cur += 0x1C;
    }
}

int32_t ow_render_hierarchy(uint8_t *obj, const uint8_t *root,
                            const ow_hierarchy_globals *g,
                            const ow_render_ops *ops)
{
    uint8_t loc[0xD0];
    uint8_t *dp;
    memset(loc, 0, sizeof loc);
    rm_wrptr(loc, 0xA8, obj);
    dp = g->depth_ptrs + (size_t)*g->depth * 0x10;
    memcpy(g->mat_a + (size_t)*g->depth * 0x30, obj + 0x24,
           0x30);
    rm_wrptr(dp, 0, obj + 0x24);
    rm_wrptr(dp, 4, g->mat_b + (size_t)*g->depth * 0x30);
    rm_wrptr(dp, 8, obj + 0x54);
    rm_wrptr(dp, 0xC, obj + 0x84);
    rm_wrptr(g->work, 0, root);
    ren_wr32f(g->work, 4, (uint32_t)*g->depth);
    ren_wr32f(g->work, 8, ren_rd32(obj, 0x18));
    ren_wr32f(g->work, 0xC, ren_rd32(obj, 0x1C));
    ren_wr32f(g->work, 0x10, ren_rd32(obj, 0x20));
    ren_wr32f(g->work, 0x14, (uint32_t)*g->counter24);
    ren_wr32f(g->work, 0x18, (uint32_t)*g->render_shift);
    *g->stack_n = 1;

    for (;;) {
        uint8_t *work;
        const uint8_t *node;
        int32_t pop_idx;
        *g->stack_n -= 1;
        pop_idx = *g->stack_n;
        if (pop_idx < 0)
            return 0;
        work = g->work + (size_t)pop_idx * 0x1C;
        rm_wrptr(loc, 0x6C, work);
        node = (const uint8_t *)rm_rdptr(work, 0);
        if (node[0] > 0xF)
            continue;
        switch (node[0]) {
        case 0: {
            int32_t stk[2];
            int32_t vis;
            stk[0] = (int32_t)(uintptr_t)rm_rdptr(
                g->depth_ptrs
                    + (size_t)(int32_t)ren_rd32(work, 4) * 0x10,
                0xC);
            stk[1] = (int32_t)ren_rd32(work, 0x18);
            vis = fit_call_s(
                ops, 0x4DE950,
                (int32_t)(uintptr_t)(node + 0x1C),
                (int32_t)ren_rd32(node, 0x28),
                (int32_t)(uintptr_t)(work + 8),
                (int32_t)(uintptr_t)rm_rdptr(
                    g->depth_ptrs
                        + (size_t)(int32_t)ren_rd32(work, 4)
                            * 0x10,
                    8),
                stk, 2);
            if (vis == 1 && *g->draw_n < 1000) {
                uint8_t *d = g->draws
                    + (size_t)*g->draw_n * 0x20;
                rm_wrptr(d, 0, node);
                ren_wr32f(d, 0x18, ren_rd32(work, 4));
                ren_wr32f(d, 0x1C, ren_rd32(work, 0x14));
                rm_wrptr(d, 0x14, obj);
                ren_wr32f(d, 0x10, ren_rd32(work, 0x18));
                ren_wr32f(d, 4, ren_rd32(work, 8));
                ren_wr32f(d, 8, ren_rd32(work, 0xC));
                *g->draw_n += 1;
                ren_wr32f(d, 0xC, ren_rd32(work, 0x10));
            }
            break;
        }
        case 1: {
            int32_t vis, cnt, j;
            const uint8_t *child = node;
            struct hier_push p;
            if ((node[0x15] & 2) != 0)
                break;
            if ((node[0x15] & 4) != 0) {
                vis = 1;
            } else {
                int32_t stk[2];
                stk[0] = (int32_t)(uintptr_t)rm_rdptr(
                    g->depth_ptrs
                        + (size_t)(int32_t)ren_rd32(work, 4)
                            * 0x10,
                    0xC);
                stk[1] = (int32_t)ren_rd32(work, 0x18);
                vis = fit_call_s(
                    ops, 0x4DE950,
                    (int32_t)(uintptr_t)(node + 4),
                    (int32_t)ren_rd32(node, 0x10),
                    (int32_t)(uintptr_t)(work + 8),
                    (int32_t)(uintptr_t)rm_rdptr(
                        g->depth_ptrs
                            + (size_t)(int32_t)ren_rd32(
                                  work, 4)
                                * 0x10,
                        8),
                    stk, 2);
            }
            if (vis != 1)
                break;
            cnt = node[0x14];
            hier_push_init(&p, g);
            for (j = 0; j < cnt; j++) {
                hier_push_rec(
                    &p,
                    (const uint8_t *)rm_rdptr(child, 0x18),
                    (int32_t)ren_rd32(work, 4), work,
                    (int32_t)ren_rd32(work, 0x14),
                    (int32_t)ren_rd32(work, 0x18));
                child += 4;
            }
            break;
        }
        case 2: {
            struct hier_push p;
            hier_push_init(&p, g);
            if (*g->mode50 != 0) {
                const uint8_t *band0 = (const uint8_t *)
                    rm_rdptr(node, 0x14);
                hier_push_rec(
                    &p, (const uint8_t *)rm_rdptr(band0, 8),
                    (int32_t)ren_rd32(work, 4), work,
                    (int32_t)ren_rd32(work, 0x14),
                    (int32_t)ren_rd32(work, 0x18));
            } else {
                int32_t cl = (uint8_t)ren_rd32(work, 0x18);
                int32_t t0 = ((int32_t)ren_rd32(work, 8)
                              + (int32_t)ren_rd32(node, 4))
                    >> (cl & 0x1F);
                int32_t t1 = ((int32_t)ren_rd32(work, 0xC)
                              + (int32_t)ren_rd32(node, 8))
                    >> (cl & 0x1F);
                int32_t t2 = ((int32_t)ren_rd32(work, 0x10)
                              + (int32_t)ren_rd32(node, 0xC))
                    >> (cl & 0x1F);
                int32_t dist = (int32_t)(
                    (uint32_t)(t0 * t0 + t1 * t1 + t2 * t2));
                int32_t q = (int32_t)(((uint32_t)(
                    dist / *g->lod_divisor)) << 0xC);
                int32_t found = 1, band_i;
                if (*g->lod_shift > 0)
                    q = (int32_t)((uint32_t)q
                                  << (*g->lod_shift & 0x1F));
                else if (*g->lod_shift < 0)
                    q >>= ((-*g->lod_shift) & 0x1F);
                for (band_i = 0;
                     band_i < (int32_t)ren_rd32(node, 0x10)
                     && found;
                     band_i++) {
                    const uint8_t *band = (const uint8_t *)
                        rm_rdptr(node + (size_t)band_i * 4,
                                 0x14);
                    if ((uint32_t)q >= ren_rd32(band, 4)
                        && (uint32_t)q < ren_rd32(band, 0)) {
                        hier_push_rec(
                            &p,
                            (const uint8_t *)rm_rdptr(
                                band, 8),
                            (int32_t)ren_rd32(work, 4),
                            work,
                            (int32_t)ren_rd32(work, 0x14),
                            (int32_t)ren_rd32(work, 0x18));
                        found = 0;
                    }
                }
            }
            break;
        }
        case 4: {
            int32_t cnt, j;
            const uint8_t *child = node;
            struct hier_push p;
            if ((node[0x13] & 2) != 0)
                break;
            ren_wr32f(work, 8,
                      ren_rd32(work, 8) + ren_rd32(node, 4));
            ren_wr32f(work, 0xC,
                      ren_rd32(work, 0xC)
                          + ren_rd32(node, 8));
            ren_wr32f(work, 0x10,
                      ren_rd32(work, 0x10)
                          + ren_rd32(node, 0xC));
            *g->counter24 += 1;
            cnt = node[0x12];
            hier_push_init(&p, g);
            for (j = 0; j < cnt; j++) {
                hier_push_rec(
                    &p,
                    (const uint8_t *)rm_rdptr(child, 0x14),
                    (int32_t)ren_rd32(work, 4), work,
                    *g->counter24,
                    (int32_t)ren_rd32(work, 0x18));
                child += 4;
            }
            break;
        }
        case 5: {
            int32_t cnt, j, di;
            const uint8_t *child = node;
            struct hier_push p;
            if ((node[0x37] & 2) != 0)
                break;
            ren_wr32f(work, 8,
                      ren_rd32(work, 8)
                          + ren_rd32(node, 0x28));
            ren_wr32f(work, 0xC,
                      ren_rd32(work, 0xC)
                          + ren_rd32(node, 0x2C));
            ren_wr32f(work, 0x10,
                      ren_rd32(work, 0x10)
                          + ren_rd32(node, 0x30));
            memcpy(loc + 0x48, work + 8, 0xC);
            (void)ren_call(ops, 0x4C6610,
                           (int32_t)(uintptr_t)(node + 4),
                           (int32_t)(uintptr_t)(loc + 0x48),
                           (int32_t)(uintptr_t)(work + 8),
                           (int32_t)(uintptr_t)(node + 4));
            if (*g->depth < 400) {
                const uint8_t *m = node + 4;
                int32_t w4 = (int32_t)ren_rd32(work, 4);
                *g->depth += 1;
                di = *g->depth;
                (void)ren_call(
                    ops, 0x4C57DC,
                    (int32_t)(uintptr_t)m,
                    (int32_t)(uintptr_t)loc, 0, 0);
                (void)ren_call(
                    ops, 0x4C5500,
                    (int32_t)(uintptr_t)rm_rdptr(
                        g->depth_ptrs + (size_t)w4 * 0x10,
                        0),
                    0, 0, 0);
                (void)ren_call(
                    ops, 0x4C5AA0,
                    (int32_t)(uintptr_t)loc,
                    (int32_t)(uintptr_t)(
                        g->mat_a + (size_t)di * 0x30),
                    0, 0);
                rm_wrptr(g->depth_ptrs + (size_t)di * 0x10,
                         0, g->mat_a + (size_t)di * 0x30);
                (void)ren_call(
                    ops, 0x4C57DC,
                    (int32_t)(uintptr_t)m,
                    (int32_t)(uintptr_t)loc, 0, 0);
                (void)ren_call(
                    ops, 0x4C5500,
                    (int32_t)(uintptr_t)rm_rdptr(
                        g->depth_ptrs + (size_t)w4 * 0x10,
                        4),
                    0, 0, 0);
                (void)ren_call(
                    ops, 0x4C5AA0,
                    (int32_t)(uintptr_t)loc,
                    (int32_t)(uintptr_t)(
                        g->mat_b + (size_t)di * 0x30),
                    0, 0);
                rm_wrptr(g->depth_ptrs + (size_t)di * 0x10,
                         4, g->mat_b + (size_t)di * 0x30);
                (void)ren_call(ops, 0x4C5500,
                               (int32_t)(uintptr_t)m, 0, 0,
                               0);
                (void)ren_call(ops, 0x4C55E8,
                               (int32_t)(uintptr_t)m, 0, 0,
                               0);
                (void)ren_call(
                    ops, 0x4C5AA0,
                    (int32_t)(uintptr_t)rm_rdptr(
                        g->depth_ptrs + (size_t)w4 * 0x10,
                        8),
                    (int32_t)(uintptr_t)(
                        g->mat_c + (size_t)di * 0x30),
                    0, 0);
                rm_wrptr(g->depth_ptrs + (size_t)di * 0x10,
                         8, g->mat_c + (size_t)di * 0x30);
                (void)ren_call(ops, 0x4C5500,
                               (int32_t)(uintptr_t)m, 0, 0,
                               0);
                (void)ren_call(ops, 0x4C55E8,
                               (int32_t)(uintptr_t)m, 0, 0,
                               0);
                (void)ren_call(
                    ops, 0x4C5AA0,
                    (int32_t)(uintptr_t)rm_rdptr(
                        g->depth_ptrs + (size_t)w4 * 0x10,
                        0xC),
                    (int32_t)(uintptr_t)(
                        g->mat_d + (size_t)di * 0x30),
                    0, 0);
                rm_wrptr(g->depth_ptrs + (size_t)di * 0x10,
                         0xC, g->mat_d + (size_t)di * 0x30);
            }
            *g->counter24 += 1;
            cnt = node[0x36];
            hier_push_init(&p, g);
            for (j = 0; j < cnt; j++) {
                hier_push_rec(
                    &p,
                    (const uint8_t *)rm_rdptr(child, 0x38),
                    *g->depth, work, *g->counter24,
                    (int32_t)ren_rd32(work, 0x18));
                child += 4;
            }
            break;
        }
        case 9: {
            struct hier_push p;
            hier_push_init(&p, g);
            hier_push_rec(
                &p,
                (const uint8_t *)rm_rdptr(
                    node, 0x10 + (size_t)node[7] * 4),
                (int32_t)ren_rd32(work, 4), work,
                (int32_t)ren_rd32(work, 0x14),
                (int32_t)ren_rd32(work, 0x18));
            break;
        }
        case 3: {
            struct hier_push p;
            uint8_t *nd = (uint8_t *)(uintptr_t)node;
            if (node[0x12] == 0) {
                nd[(size_t)*g->byte220 + 0x10] = 0;
                if (node[(size_t)*g->mode48 + 0x10] == 0) {
                    uint32_t sel = node[0x0A];
                    uint32_t va = sel == 0   ? 0x4DEF30
                        : sel == 1           ? 0x4DEFB0
                        : sel == 2           ? 0x4DF040
                        : sel == 3           ? 0x4DF0B4
                                             : 0;
                    if (va != 0)
                        (void)ren_call(
                            ops, va,
                            (int32_t)(uintptr_t)node, 0, 0,
                            0);
                    nd[(size_t)*g->mode48 + 0x10] = 1;
                }
            }
            hier_push_init(&p, g);
            hier_push_rec(
                &p,
                (const uint8_t *)rm_rdptr(
                    node, 0x20 + (size_t)node[0x0C] * 4),
                (int32_t)ren_rd32(work, 4), work,
                (int32_t)ren_rd32(work, 0x14),
                (int32_t)ren_rd32(work, 0x18));
            break;
        }
        case 0xB: {
            int32_t inside = 1, j;
            const uint8_t *zone = node;
            const uint8_t *child;
            struct hier_push p;
            if ((node[4] & 2) != 0)
                break;
            for (j = 0; inside && j < node[6]; j++) {
                const uint8_t *z = (const uint8_t *)
                    rm_rdptr(zone, 0x10);
                int32_t hit = 0;
                ren_wr32f(loc, 0x54,
                          (uint32_t)(-(int32_t)ren_rd32(
                              work, 8)));
                ren_wr32f(loc, 0x58,
                          (uint32_t)(-(int32_t)ren_rd32(
                              work, 0xC)));
                ren_wr32f(loc, 0x5C,
                          (uint32_t)(-(int32_t)ren_rd32(
                              work, 0x10)));
                (void)ren_call(
                    ops, 0x4C6610,
                    (int32_t)(uintptr_t)(z + 4),
                    (int32_t)(uintptr_t)(loc + 0x54),
                    (int32_t)(uintptr_t)(loc + 0x3C),
                    (int32_t)(uintptr_t)z);
                if ((int32_t)ren_rd32(z, 0x28)
                        + (int32_t)ren_rd32(loc, 0x3C)
                    > 0
                    && (int32_t)ren_rd32(z, 0x2C)
                            + (int32_t)ren_rd32(loc, 0x40)
                        > 0
                    && (int32_t)ren_rd32(z, 0x30)
                            + (int32_t)ren_rd32(loc, 0x44)
                        > 0) {
                    if (z[0] <= 3) {
                        hit = 1;
                    } else {
                        (void)ren_call(
                            ops, 0x4C6610,
                            (int32_t)(uintptr_t)(z + 0x34),
                            (int32_t)(uintptr_t)(loc
                                                 + 0x54),
                            (int32_t)(uintptr_t)(loc
                                                 + 0x60),
                            (int32_t)(uintptr_t)z);
                        if ((int32_t)ren_rd32(z, 0x58)
                                + (int32_t)ren_rd32(loc,
                                                     0x60)
                            > 0) {
                            if (z[0] <= 4)
                                hit = 1;
                            else if (
                                (int32_t)ren_rd32(z, 0x5C)
                                    + (int32_t)ren_rd32(
                                        loc, 0x64)
                                > 0) {
                                if (z[0] <= 5)
                                    hit = 1;
                                else if (
                                    (int32_t)ren_rd32(
                                        z, 0x60)
                                        + (int32_t)
                                            ren_rd32(
                                                loc, 0x68)
                                    > 0)
                                    hit = 1;
                            }
                        }
                    }
                }
                if (hit)
                    inside = 0;
                zone += 4;
            }
            child = (const uint8_t *)rm_rdptr(
                node, inside ? 8 : 0xC);
            if (child != NULL) {
                hier_push_init(&p, g);
                hier_push_rec(
                    &p, child,
                    (int32_t)ren_rd32(work, 4), work,
                    (int32_t)ren_rd32(work, 0x14),
                    (int32_t)ren_rd32(work, 0x18));
            }
            break;
        }
        case 0xC: {
            int32_t diff, cnt, j;
            const uint8_t *child = node;
            struct hier_push p;
            *g->counter24 += 1;
            diff = (int32_t)ren_rd32(work, 0x18)
                - (int32_t)rm_rd16(node, 4);
            if (diff < 0) {
                int32_t sh = -diff;
                ren_wr32f(work, 8,
                          ren_rd32(work, 8)
                              << (sh & 0x1F));
                ren_wr32f(work, 0xC,
                          ren_rd32(work, 0xC)
                              << (sh & 0x1F));
                ren_wr32f(work, 0x10,
                          ren_rd32(work, 0x10)
                              << (sh & 0x1F));
            } else if (diff > 0) {
                ren_wr32f(work, 8,
                          (uint32_t)((int32_t)ren_rd32(
                                         work, 8)
                                     >> (diff & 0x1F)));
                ren_wr32f(work, 0xC,
                          (uint32_t)((int32_t)ren_rd32(
                                         work, 0xC)
                                     >> (diff & 0x1F)));
                ren_wr32f(work, 0x10,
                          (uint32_t)((int32_t)ren_rd32(
                                         work, 0x10)
                                     >> (diff & 0x1F)));
            }
            cnt = rm_rd16(node, 6);
            hier_push_init(&p, g);
            for (j = 0; j < cnt; j++) {
                hier_push_rec(
                    &p,
                    (const uint8_t *)rm_rdptr(child, 8),
                    (int32_t)ren_rd32(work, 4), work,
                    *g->counter24, rm_rd16(node, 4));
                child += 4;
            }
            break;
        }
        case 0xF: {
            int32_t cnt, j;
            const uint8_t *child = node;
            struct hier_push p;
            cnt = node[0x0A];
            hier_push_init(&p, g);
            for (j = 0; j < cnt; j++) {
                hier_push_rec(
                    &p,
                    (const uint8_t *)rm_rdptr(child, 0xC),
                    (int32_t)ren_rd32(work, 4), work,
                    (int32_t)ren_rd32(work, 0x14),
                    (int32_t)ren_rd32(work, 0x18));
                child += 4;
            }
            break;
        }
        default:
            break;
        }
    }
}

static void up_wr16(uint8_t *p, size_t at, uint16_t v)
{
    memcpy(p + at, &v, 2);
}
static void *up_rdptr(const uint8_t *p, size_t at)
{
    return (void *)(uintptr_t)ren_rd32(p, at);
}
static void up_wrptr(uint8_t *p, size_t at, const void *v)
{
    uint32_t u = (uint32_t)(uintptr_t)v;
    memcpy(p + at, &u, 4);
}
static int32_t up_fbits(float f)
{
    int32_t v;
    memcpy(&v, &f, 4);
    return v;
}

/* texture_upload_507c34 (0x507C34), batch 131 - see owhook.h. */
int32_t ow_texture_upload_507c34(uint8_t *dest, int32_t index,
                                 const float *scale_bx,
                                 const float *scale_cx,
                                 const ow_tex_upload_globals *g,
                                 const ow_d3d_ops *ops)
{
    const uint8_t *tex = g->textures
        + (size_t)((uint32_t)index * 48u);
    int32_t pixels = (int32_t)ren_rd32(tex, 0);
    int32_t palette = (int32_t)ren_rd32(tex, 0x0C);
    int32_t mode = (int32_t)ren_rd32(tex, 0x20);
    int32_t see_through = (int32_t)ren_rd32(tex, 0x10);
    void *dev = up_rdptr(g->display, 0x28);
    void *objA = NULL, *objB = NULL, *objC = NULL;
    int32_t scaled_w, scaled_h, pixel_depth, hr;
    uint8_t desc1[0x6C], caps[0x198];
    void *surf1 = NULL;

    {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = index;
        a.edx = (int32_t)(uintptr_t)scale_bx;
        a.ebx = (int32_t)(uintptr_t)scale_cx;
        a.ecx = (int32_t)(uintptr_t)dev;
        (void)ops->call_regs(0x5079B8, &a);
    }
    scaled_w = (int32_t)((double)(int32_t)ren_rd32(tex, 4)
                         / (double)*scale_bx);
    scaled_h = (int32_t)((double)(int32_t)ren_rd32(tex, 8)
                         / (double)*scale_cx);
    if (dev == NULL
        || ops->dev_get_target_40(dev, &objA) != 0
        || ops->query_interface(objA, g->surf_iid, &objB) != 0)
        return 0;
    (void)ops->release(objA);
    (void)ops->surf_get_dd_90(objB, &objC);
    (void)ops->release(objB);
    (void)ops->release(objC);
    if (objC == NULL)
        return 0;

    {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)dest;
        a.ebx = 0x6C;
        a.ecx = 8;
        (void)ops->call_regs(0x508D8C, &a);
    }
    memset(desc1, 0, sizeof desc1);
    ren_wr32f(desc1, 0, 0x6C);
    memcpy(desc1 + 0x48, g->desc_template, 32);
    pixel_depth = (int32_t)ren_rd32(desc1, 0x54);
    {
        uint32_t bits = ren_rd32(desc1, 0x64);
        int32_t n = 0, i = 0;
        for (;;) {
            if ((bits & (1u << (i & 31))) != 0)
                n++;
            if (++i >= 0x20)
                break;
        }
        ren_wr32f(dest, 4, (uint32_t)n);
    }
    up_wr16(desc1, 4,
            (uint16_t)((ren_rd32(desc1, 4) | 0x1007u) & 0xFFFFu));
    ren_wr32f(desc1, 8, (uint32_t)scaled_h);
    ren_wr32f(desc1, 0xC, (uint32_t)scaled_w);
    memset(caps, 0, sizeof caps);
    ren_wr32f(caps, 0, 0xCC);
    ren_wr32f(caps, 0xCC, 0xCC);
    (void)ops->get_device_caps(dev, caps);
    ren_wr32f(desc1, 0x68, 0x1800);
    hr = ops->create_surface(objC, desc1, &surf1);
    if (hr != 0)
        goto fail;
    if (ren_rd32(caps, 8) != 0) {
        ren_wr32f(desc1, 0x68, 0x4005000);
        hr = ops->create_surface(objC, desc1, dest + 0xC);
        if (hr != 0)
            goto fail;
        ren_wr32f(dest, 0x14, 1);
    } else {
        up_wrptr(dest, 0xC, surf1);
        (void)ops->addref(surf1);
        ren_wr32f(dest, 0x14, 0);
    }
    {
        struct ow_cb_args10 a;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)dest;
        a.edx = (int32_t)(uintptr_t)surf1;
        a.ebx = pixels;
        a.ecx = palette;
        a.stack[0] = mode;
        a.stack[1] = pixel_depth;
        a.stack[2] = (int32_t)ren_rd32(desc1, 0x58);
        a.stack[3] = (int32_t)ren_rd32(desc1, 0x5C);
        a.stack[4] = (int32_t)ren_rd32(desc1, 0x60);
        a.stack[5] = (int32_t)ren_rd32(desc1, 0x64);
        a.stack[6] = scaled_w;
        a.stack[7] = scaled_h;
        a.stack[8] = up_fbits(*scale_bx);
        a.stack[9] = up_fbits(*scale_cx);
        hr = ops->call_regs10(0x5081B4, &a);
        if (hr != 0)
            goto fail;
    }
    if (pixel_depth <= 8) {
        uint32_t pal32[0x100];
        const uint16_t *src =
            (const uint16_t *)(uintptr_t)(uint32_t)palette;
        void *palh = NULL;
        int32_t i;
        for (i = 0; i < 0x100; i++) {
            uint32_t w = src[i];
            pal32[i] = ((w & 0x1Fu) << 19) | ((w & 0x3E0u) << 6)
                | ((w & 0x7C00u) >> 7)
                | ((w & 0x8000u) ? 0xFF000000u : 0);
        }
        (void)ops->create_palette(objC, 0x44, pal32, &palh);
        up_wrptr(dest, 0x10, palh);
        (void)ops->surf_set_palette(surf1, palh);
        (void)ops->surf_set_palette(up_rdptr(dest, 0xC), palh);
    }
    if (see_through != 0) {
        int32_t key[2];
        int32_t dokey = 1;
        if (ren_rd32(desc1, 0x54) <= 8u) {
            key[0] = 0xFF;
            key[1] = 0xFF;
        } else if (ren_rd32(dest, 4) == 0) {
            key[0] = 0;
            key[1] = 0;
        } else {
            dokey = 0;
        }
        if (dokey) {
            (void)ops->surf_set_colorkey(surf1, 8, key);
            (void)ops->surf_set_colorkey(up_rdptr(dest, 0xC),
                                         8, key);
        }
    }
    (void)ops->query_interface(up_rdptr(dest, 0xC), g->tex_iid,
                               dest + 8);
    hr = ops->tex_get_handle_c(up_rdptr(dest, 8), dev, dest);
    if (hr != 0)
        goto fail;
    if (ren_rd32(dest, 0x14) != 0) {
        void *temp = NULL;
        (void)ops->query_interface(surf1, g->tex_iid, &temp);
        (void)ops->tex_load_14(up_rdptr(dest, 8), temp);
        (void)ops->release(temp);
    }
    (void)ops->release(surf1);
    return 0;
fail:
    {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)dest;
        a.ecx = hr;
        (void)ops->call_regs(0x508D8C, &a);
    }
    return hr;
}

static float lt_rdf(const uint8_t *p, size_t at)
{
    float f;
    uint32_t u = ren_rd32(p, at);
    memcpy(&f, &u, 4);
    return f;
}
static int16_t lt_rdi16(const uint8_t *p, size_t at)
{
    int16_t v;
    memcpy(&v, p + at, 2);
    return v;
}
static void lt_sin_block(const ow_light_globals *g,
                         const uint8_t *light, size_t obj_at,
                         int dbl_5c, int dbl_60, float *acc)
{
    const uint8_t *obj = *g->obj_88;
    int32_t e = (int32_t)ren_rd32(obj, obj_at) >> 16;
    const uint8_t *n = g->normals + (ptrdiff_t)e * 8;
    int32_t w = lt_rdi16(n, 0);
    int32_t d = (int32_t)ren_rd32(n, 0) >> 16;
    int32_t a1 = (w * 0x11 + (dbl_5c ? 2 : 1) * *g->off_5c)
        & 0xFFF;
    int32_t a2 = (d * 9 + (dbl_60 ? 2 : 1) * *g->off_60)
        & 0xFFF;
    float sum = (float)ow_sin_4c51c4(g->sin_table, a1)
        + (float)ow_sin_4c51c4(g->sin_table, a2);
    int32_t bits;
    memcpy(&bits, &sum, 4);
    if (bits > 0x45FFF800)
        sum = 8191.0f;
    if (sum > 0.0f)
        *acc += sum * *g->f_const_a8 * lt_rdf(light, 0x70);
}
static float lt_dot(const ow_light_globals *g,
                    const uint8_t *light, const uint8_t *n)
{
    float v = (float)lt_rdi16(n, 2) * lt_rdf(light, 0x64)
        + (float)lt_rdi16(n, 0) * lt_rdf(light, 0x60);
    v += (float)lt_rdi16(n, 4) * lt_rdf(light, 0x68);
    v = (float)((double)v * *g->d_const_a0);
    v *= lt_rdf(light, 0x70);
    return -v;
}

/* light_accumulate (0x4D6884), batch 132 - see owhook.h. */
void ow_light_accumulate(const ow_light_globals *g)
{
    float best;
    uint32_t best_bits = 0x49742400u;
    int32_t li;
    memcpy(&best, &best_bits, 4);
    *g->acc0 = 0.0f;
    *g->acc2 = 0.0f;
    *g->acc1 = 0.0f;
    for (li = 0; li < 16; li++) {
        const uint8_t *L = g->lights + (size_t)li * 0x7C;
        uint8_t type;
        if (ren_rd32(L, 4) == 0 || ren_rd32(L, 8) == 0
            || (int32_t)ren_rd32(L, 0x48) <= 0)
            continue;
        type = L[0];
        if (type == 0) {
            int32_t ci, count;
            if (ren_rd32(L, 0xC) == 0)
                continue;
            count = (int32_t)ren_rd32(g->vlist, 0);
            for (ci = 0; ci < count; ci++) {
                const uint8_t *v = (const uint8_t *)(uintptr_t)
                    ren_rd32(g->vlist, 4 + (size_t)ci * 4);
                float dx = lt_rdf(v, 0) - lt_rdf(L, 0x54);
                float dy = lt_rdf(v, 4) - lt_rdf(L, 0x58);
                float dz = lt_rdf(v, 8) - lt_rdf(L, 0x5C);
                float dist2 = dx * dx + dy * dy + dz * dz;
                if ((int32_t)ren_rd32(L, 0x50) > 0) {
                    float rng = lt_rdf(L, 0x6C);
                    if (rng * rng > dist2) {
                        *g->render_flags |= 0x4000;
                        *g->chosen = li;
                        return;
                    }
                }
                if (dist2 < best) {
                    best = dist2;
                    *g->render_flags |= 0x4000;
                    *g->chosen = li;
                }
            }
            continue;
        }
        if (type != 1)
            continue;
        if (*g->poly_78 == 0x1C84 || *g->poly_78 == 0x1C85) {
            lt_sin_block(g, L, 2, 1, 0, g->acc1);
            lt_sin_block(g, L, 4, 0, 1, g->acc2);
            lt_sin_block(g, L, 6, 0, 0, g->acc0);
            continue;
        }
        if ((*g->render_flags & 0x20) != 0)
            continue;
        if (*g->mode_dcc <= 1) {
            const uint8_t *obj = *g->obj_88;
            float t = *g->f_918 / *g->f_d80;
            float dot = (float)lt_rdi16(obj, 0xC)
                    * lt_rdf(L, 0x60)
                + (float)lt_rdi16(obj, 0xE) * lt_rdf(L, 0x64)
                + (float)(int16_t)(ren_rd32(obj, 0x10) & 0xFFFF)
                    * lt_rdf(L, 0x68);
            float x = (1.0f - t)
                * (-((float)((double)dot * *g->d_const_a0)
                     * lt_rdf(L, 0x70)));
            if (x > 0.0f) {
                *g->acc1 += x;
                *g->acc2 += x;
                *g->acc0 += x;
            }
        } else {
            const float *gates[3];
            float *accs[3];
            int32_t ci;
            gates[0] = g->f_918;
            gates[1] = g->f_94c;
            gates[2] = g->f_980;
            accs[0] = g->acc1;
            accs[1] = g->acc2;
            accs[2] = g->acc0;
            for (ci = 0; ci < 3; ci++) {
                const int16_t *cur = *g->cursor;
                int pass = *gates[ci] < *g->f_d80;
                /* 0x4D6D71 is the last advance. The next light
                 * starts on this light's third normal. */
                if (ci < 2)
                    *g->cursor = cur + 1;
                if (pass) {
                    int32_t idx = *cur;
                    float v = lt_dot(
                        g, L,
                        g->normals2 + (ptrdiff_t)idx * 8);
                    if (v > 0.0f)
                        *accs[ci] += v;
                }
            }
        }
    }
    {
        uint32_t b0, b1, b2;
        memcpy(&b1, g->acc1, 4);
        memcpy(&b2, g->acc2, 4);
        memcpy(&b0, g->acc0, 4);
        if ((b1 & 0x7FFFFFFFu) != 0 || (b2 & 0x7FFFFFFFu) != 0
            || (b0 & 0x7FFFFFFFu) != 0)
            *g->render_flags |= 0x80;
    }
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
    /* 0x4FEE33 loads EDX before the push of [0x52D41C], but
     * 0x4FEE44 pushes EDX last. Slot zero is nearest the return. */
    a.stack[0] = *g->field_428;
    a.stack[1] = *g->field_41c;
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

static void *ren_field_ptr(const uint8_t *obj, size_t at)
{
    return (void *)(uintptr_t)ren_rd32(obj, at);
}

static void ren_wr32f(uint8_t *obj, size_t at, uint32_t v)
{
    memcpy(obj + at, &v, 4);
}

/* batch 109: d3d_set_texture_filter (0x4F0D8C). */
/* 0x4F0DEC. The state caches advance even on failed device calls.
 * A transition changes ALPHABLENDENABLE first. In the stippled
 * path only that transition also updates states 39 and 33. */
int32_t ow_d3d_set_blend(const uint8_t *obj, int32_t mode,
                         int32_t ecx_in, uint8_t *state,
                         int32_t stipple, const ow_d3d_ops *ops)
{
    int32_t result = ecx_in;
    int32_t enable = mode != 3;
    uint32_t source;

    /* Non-Boolean cache values do not trigger either branch. */
    if (ren_rd32(state, 0) == (uint32_t)!enable) {
        ren_wr32f(state, 0, (uint32_t)enable);
        result = ops->set_render_state(ren_field_ptr(obj, 0x28),
                                       0x1B, enable);
        if (stipple) {
            (void)ops->set_render_state(ren_field_ptr(obj, 0x28),
                                        0x27, enable);
            return ops->set_render_state(ren_field_ptr(obj, 0x28),
                                         0x21, enable);
        }
    }
    if (stipple || (uint32_t)mode > 4u)
        return result;
    /* The five jump-table arms at 0x4F0DD8 reset the return value.
     * Even disabling the blend in mode 3 returns zero. */
    if (mode == 3)
        return 0;
    result = 0;
    source = mode == 2 ? 1u : 5u;
    if (ren_rd32(state, 0x50) != source) {
        ren_wr32f(state, 0x50, source);
        result = ops->set_render_state(ren_field_ptr(obj, 0x28),
                                       0x13, (int32_t)source);
    }
    if (ren_rd32(state, 0x54) != 6) {
        ren_wr32f(state, 0x54, 6);
        result = ops->set_render_state(ren_field_ptr(obj, 0x28),
                                       0x14, 6);
    }
    return result;
}

int32_t ow_d3d_set_texture_filter(uint8_t *obj, int32_t value,
                                  int32_t *cached,
                                  const ow_d3d_ops *ops)
{
    int32_t mode;
    if (value == *cached)
        return 0;
    *cached = value;
    mode = value != 0 ? 2 : 1;
    (void)ops->set_render_state(ren_field_ptr(obj, 0x28),
                                0x11, mode);
    return ops->set_render_state(ren_field_ptr(obj, 0x28),
                                 0x12, mode);
}

/* 0x4FB868. SHL precedes sign extension for IDIV. The two short
 * paths leave the raw axis argument in EDX. */
uint64_t ow_edge_ratio(int32_t n, int32_t d, int32_t vertical)
{
    int32_t dividend;
    if (!d || d == n) {
        uint32_t q = (!d ? vertical != 0 : vertical == 0) ? 0xFFFFu : 0u;
        return ((uint64_t)(uint32_t)vertical << 32) | q;
    }
    dividend = (int32_t)((uint32_t)n << 16);
    return ((uint64_t)(uint32_t)(dividend % d) << 32)
         | (uint32_t)(dividend / d);
}

/* 0x4FB8B4. The octant tests sample bit 15 of the deltas and
 * magnitude difference. The magnitudes themselves use 32-bit NEG. */
uint64_t ow_edge_prepare(uint8_t *edge, const uint8_t *p0,
                         const uint8_t *p1, int32_t *ebx_out)
{
    uint32_t dx = ren_rd32(p1, 0) - ren_rd32(p0, 0);
    uint32_t dy = ren_rd32(p1, 4) - ren_rd32(p0, 4);
    uint32_t ax = (int32_t)dx < 0 ? 0u - dx : dx;
    uint32_t ay = (int32_t)dy < 0 ? 0u - dy : dy;
    uint32_t s = ((dx >> 15) & 1) | ((dy >> 14) & 2)
               | (((ax - ay) >> 13) & 4);
    int vertical = (s & 4) != 0, reverse = (s & 2) != 0;
    int left = (int)(s & 1) != reverse;
    const uint8_t *a = reverse ? p1 : p0, *b = reverse ? p0 : p1;
    uint32_t q = (uint32_t)ow_edge_ratio((int32_t)(vertical ? ax : ay),
                                         (int32_t)(vertical ? ay : ax),
                                         vertical);
    uint32_t step = left ? 0u - 1u : 1u;
    uint32_t x = ren_rd32(a, 0), y = ren_rd32(a, 4);
    uint32_t fx = x & 255, fy = y & 255;
    uint32_t end_x = (uint32_t)((int32_t)ren_rd32(b, 0) >> 8);
    uint32_t end_y = (uint32_t)((int32_t)ren_rd32(b, 4) >> 8);
    uint32_t acc, edx;

    ren_wr32f(edge, 0, s);
    ren_wr32f(edge, 4, q);
    ren_wr32f(edge, 8, !vertical);
    ren_wr32f(edge, 0x0C, reverse);
    ren_wr32f(edge, 0x10, vertical ? step : OW_SW_COLS);
    ren_wr32f(edge, 0x14, vertical ? OW_SW_COLS : step);
    ren_wr32f(edge, 0x18, !vertical);
    ren_wr32f(edge, 0x1C, vertical);
    ren_wr32f(edge, 0x20, (uint32_t)((int32_t)x >> 8));
    ren_wr32f(edge, 0x24, (uint32_t)((int32_t)y >> 8));
    ren_wr32f(edge, 0x28, end_x);
    ren_wr32f(edge, 0x2C, end_y);
    ren_wr32f(edge, 0x30, end_y * OW_SW_COLS + end_x);
    /* The distance to the next positive boundary is 256 on a
     * boundary. Masking that distance to a byte would lose a step. */
    if (vertical)
        acc = (256 - fy) * q + ((left ? 256 - fx : fx) << 16);
    else
        acc = (left ? fx : 256 - fx) * q + (fy << 16);
    ren_wr32f(edge, 0x34, acc);
    ren_wr32f(edge, 0x38, q << 8);

    edx = (s == 0 || s == 2) ? fy << 16 : acc;
    *ebx_out = (s == 0 || s == 6) ? (int32_t)x : (s >= 3);
    return ((uint64_t)edx << 32) | (q << 8);
}

/* 0x510790. Visit one tile at a time, accumulating masked coverage
 * and stamped row extrema. The edge retains its final accumulator. */
uint8_t *ow_edge_scan(uint8_t *edge, const ow_edge_scan_globals *g)
{
    uint32_t base = ((ren_rd32(edge, 0) << 12) & 0x7000u)
                  | ((ren_rd32(edge, 4) >> 4) & 0xFC0u);
    uint32_t x0 = ren_rd32(edge, 0x20), x1 = ren_rd32(edge, 0x28);
    uint32_t width = 1u + ((int32_t)x1 < (int32_t)x0 ? x0 - x1 : x1 - x0);
    uint32_t y = ren_rd32(edge, 0x24), n = 0;
    uint32_t tile = ren_rd32(g->offsets + (int32_t)(y << 2), 0) + x0;
    uint32_t top = ren_rd32(g->view, 8), bottom = ren_rd32(g->view, 12);
    for (;;) {
        uint32_t t = (ren_rd32(edge, 0x2C) - y) | (width - n);
        const uint8_t *bounds;
        uint32_t test, acc;
        if ((int32_t)t < 0)
            break;
        /* 0x510829 ORs the two remaining distances in EAX. That
         * same EAX survives to both SUBs at 0x510844 and 0x510846.
         * JGE at 0x51085D skips the writes when all signs are clear. */
        bounds = g->bounds + (int32_t)(y << 4);
        test = (ren_rd32(bounds, 0) - t) | (t - ren_rd32(bounds, 4))
             | (bottom - y) | (y - top);
        if ((int32_t)test < 0) {
            uint8_t *row = g->rows + (int32_t)(y << 4);
            int left = ren_rd32(edge, 0x0C) != 0;
            size_t at = left ? 0 : 4;
            int32_t prev;
            if ((int32_t)y < *g->min_y)
                *g->min_y = (int32_t)y;
            if ((int32_t)y > *g->max_y)
                *g->max_y = (int32_t)y;
            if (g->flags[(int32_t)tile]) {
                uint32_t m = base | (uint32_t)((int32_t)ren_rd32(edge, 0x34) >> 19);
                const uint8_t *mask = g->masks + (int32_t)(m << 3);
                uint8_t *cell = g->tiles + (int32_t)(tile << 6);
                uint32_t lo = ren_rd32(cell, 0x10) & ren_rd32(mask, 0);
                uint32_t hi = ren_rd32(cell, 0x14) & ren_rd32(mask, 4);
                ren_wr32f(cell, 0x10, lo);
                ren_wr32f(cell, 0x14, hi);
                *g->covered = 255;
            }
            prev = (int32_t)ren_rd32(row, at);
            if (ren_rd32(row, at + 8) != g->stamp ||
                (left ? (int32_t)tile < prev : (int32_t)tile > prev)) {
                ren_wr32f(row, at + 8, g->stamp);
                ren_wr32f(row, at, tile);
            }
        }
        if (tile == ren_rd32(edge, 0x30))
            break;
        acc = ren_rd32(edge, 0x34);
        if ((int32_t)acc > 0x1000000) {
            ren_wr32f(edge, 0x34, acc - 0x1000000);
            tile += ren_rd32(edge, 0x10);
            n += ren_rd32(edge, 0x1C);
            y += ren_rd32(edge, 0x18);
        } else {
            ren_wr32f(edge, 0x34, acc + ren_rd32(edge, 0x38));
            tile += ren_rd32(edge, 0x14);
            n += ren_rd32(edge, 0x18);
            y += ren_rd32(edge, 0x1C);
        }
    }
    if (*g->min_y < (int32_t)top)
        *g->min_y = (int32_t)top;
    if (*g->max_y > (int32_t)bottom)
        *g->max_y = (int32_t)bottom;
    return edge;
}

/* 0x4FBDE4. Return the final EAX passed through the two fill
 * routines. On an empty range this is the original first Y. */
uint32_t ow_solid_queue(const ow_solid_queue_globals *g)
{
    uint32_t next = *g->count, result = (uint32_t)g->min_y;
    int32_t y, row = g->min_y;
    for (y = g->min_y; y <= g->max_y; ++y, ++row) {
        uint8_t *span = g->rows + 16 * row;
        const uint8_t *limit = g->view + 0x44 + 16 * row;
        int32_t right = (int32_t)(ren_rd32(limit, 0) - 1u);
        int32_t left = (int32_t)(ren_rd32(limit, 4) + 1u);
        int32_t i;
        uint8_t *tile;

        if (ren_rd32(span, 12) != g->stamp || ren_rd32(span, 8) != g->stamp) {
            for (i = left; i <= right; ++i) {
                tile = g->tiles + i * OW_SW_TILE;
                ren_wr32f(tile, 0x14, ~0u);
                ren_wr32f(tile, 0x10, ~0u);
            }
            /* 4FBE59 advances both pointers here. The common tail at
             * 4FBEF9 advances them again, with only one increment of Y. */
            ++row;
        } else {
            int32_t first = (int32_t)ren_rd32(span, 0);
            int32_t last = (int32_t)ren_rd32(span, 4);
            if (right < last)
                ren_wr32f(span, 4, (uint32_t)right);
            if (left > first)
                ren_wr32f(span, 0, (uint32_t)left);
            i = (int32_t)ren_rd32(span, 0);
            last = (int32_t)ren_rd32(span, 4);
            for (; i <= last; ++i) {
                uint32_t a, b, lo, hi;
                tile = g->tiles + i * OW_SW_TILE;
                a = ren_rd32(tile, 8);
                b = ren_rd32(tile, 12);
                lo = ren_rd32(tile, 0x10);
                hi = ren_rd32(tile, 0x14);
                ren_wr32f(tile, 0x18, a & lo);
                ren_wr32f(tile, 0x1C, b & hi);
                ren_wr32f(tile, 8, a & ~lo);
                ren_wr32f(tile, 12, b & ~hi);
                ren_wr32f(tile, 0x10, ~0u);
                ren_wr32f(tile, 0x14, ~0u);
                if ((a & lo) | (b & hi))
                    g->queue[next++] = (uint32_t)(uintptr_t)tile;
            }
        }
        result = (uint32_t)(uintptr_t)g->tiles + (uint32_t)i * OW_SW_TILE;
    }
    *g->count = next;
    return result;
}

/* Each mask word covers four rows of eight 16-bit pixels. If a
 * complete half is set, the MMX arm repeats the full qword. For
 * partial masks both arms use the low dword for a pair and the low
 * word for either single pixel (0x510AC8, 0x510C56). */
void ow_solid_fill(uint8_t *target, int32_t pitch, const uint32_t *queue,
                   int32_t count, const uint8_t *pattern, int wide)
{
    uint32_t pair = ren_rd32(pattern, 0);
    uint32_t second = wide ? ren_rd32(pattern, 4) : pair;
    int32_t n;
    for (n = 0; n < count; ++n) {
        const uint8_t *tile = (const uint8_t *)(uintptr_t)queue[n];
        int32_t base = (int32_t)ren_rd32(tile, 0x24);
        int half;
        for (half = 0; half < 2; ++half) {
            uint32_t mask = ren_rd32(tile, 0x18 + 4 * half);
            int y;
            if (!mask)
                continue;
            for (y = 0; y < 4; ++y) {
                uint8_t *row = target + base + (4 * half + y) * pitch;
                if (mask == ~0u) {
                    ren_wr32f(row, 0, pair);
                    ren_wr32f(row, 4, second);
                    ren_wr32f(row, 8, pair);
                    ren_wr32f(row, 12, second);
                } else {
                    uint32_t bits = (mask >> (8 * y)) & 255;
                    int x;
                    for (x = 0; bits; x += 4, bits >>= 2) {
                        switch (bits & 3) {
                        case 1: rm_wr16(row, x, (uint16_t)pair); break;
                        case 2: rm_wr16(row, x + 2, (uint16_t)pair); break;
                        case 3: ren_wr32f(row, x, pair); break;
                        }
                    }
                }
            }
        }
    }
}

static void textured_corner(uint8_t *tile, uint32_t u, uint32_t v,
                            uint32_t stamp, uint32_t texture)
{
    ren_wr32f(tile, 0, u);
    ren_wr32f(tile, 4, v);
    ren_wr32f(tile, 0x20, stamp);
    ren_wr32f(tile, 0x38, texture);
}

/* 0x4FBF38. Intersect the tile masks and queue the surviving tiles.
 * Each draw helper reads the right and lower neighbors as well. */
int32_t ow_textured_queue(const ow_textured_queue_globals *g,
                           const ow_render_ops *ops)
{
    const uint8_t *p = g->params;
    uint32_t y = (uint32_t)g->min_y;
    uint32_t eax = y, edx = (uint32_t)g->max_y, ebx = 0, ecx = 0;

    for (; (int32_t)y <= g->max_y; ++y) {
        uint8_t *row = g->rows + (int32_t)(y << 4);
        const uint8_t *span = g->view + 0x44 + (int32_t)(y << 4);
        uint32_t first = ren_rd32(span, 4) + 1;
        uint32_t last = ren_rd32(span, 0) - 1;
        uint32_t i;

        if (ren_rd32(row, 12) != g->stamp || ren_rd32(row, 8) != g->stamp) {
            /* A missing endpoint clears the whole visible span,
             * regardless of the previous stamped limits. */
            for (i = first; (int32_t)i <= (int32_t)last; ++i) {
                uint8_t *tile = g->tiles + (int32_t)(i << 6);
                ren_wr32f(tile, 0x14, 0xFFFFFFFFu);
                ren_wr32f(tile, 0x28, 0);
                ren_wr32f(tile, 0x2C, 0);
                ren_wr32f(tile, 0x10, 0xFFFFFFFFu);
            }
            eax = (uint32_t)(uintptr_t)(row + 16);
            edx = (uint32_t)(uintptr_t)(span + 16);
        } else {
            uint32_t left = ren_rd32(row, 0), right = ren_rd32(row, 4);
            uint32_t dx, dy, u, v;
            if ((int32_t)right > (int32_t)last) {
                right = last;
                ren_wr32f(row, 4, right);
            }
            if ((int32_t)left < (int32_t)first) {
                left = first;
                ren_wr32f(row, 0, left);
            }
            /* The row begins with a pixel-space offset from the UV
             * origin. Keep all products and additions modulo 2^32. */
            dx = ((left - ren_rd32(g->offsets + (int32_t)(y << 2), 0)) << 3)
               - ren_rd32(p, 0xA0);  /* 0x13FAE74 */
            dy = (y << 3) - ren_rd32(p, 0xAC);  /* 0x13FAE80 */
            u = ren_rd32(p, 0xBC) + dx * ren_rd32(p, 12) + dy * ren_rd32(p, 8);
            v = ren_rd32(p, 0xB0) + dx * ren_rd32(p, 0) + dy * ren_rd32(p, 4);
            for (i = left; (int32_t)i <= (int32_t)right; ++i) {
                uint8_t *tile = g->tiles + (int32_t)(i << 6);
                uint32_t lo = ren_rd32(tile, 8) & ren_rd32(tile, 0x10);
                uint32_t hi = ren_rd32(tile, 12) & ren_rd32(tile, 0x14);
                uint32_t next_u = u + ren_rd32(p, 0x170); /* 0x13FAF44 */
                uint32_t next_v = v + ren_rd32(p, 0x154); /* 0x13FAF28 */
                ren_wr32f(tile, 0x18, lo);
                ren_wr32f(tile, 0x1C, hi);
                if (lo | hi) {
                    uint32_t texture = ren_rd32(p, 0x34); /* 0x13FAE08 */
                    g->queue[*g->count] = (uint32_t)(uintptr_t)tile;
                    textured_corner(tile, u, v, g->stamp, texture);
                    ++*g->count;
                    textured_corner(tile + OW_SW_COLS * OW_SW_TILE,
                                    u + ren_rd32(p, 0x16C), /* 0x13FAF40 */
                                    v + ren_rd32(p, 0x158), /* 0x13FAF2C */
                                    g->stamp, texture);
                    textured_corner(tile + OW_SW_TILE, next_u, next_v,
                                    g->stamp, texture);
                } else {
                    ren_wr32f(tile, 0x14, 0xFFFFFFFFu);
                    ren_wr32f(tile, 0x10, 0xFFFFFFFFu);
                }
                u = next_u;
                v = next_v;
            }
            eax = (uint32_t)(uintptr_t)(span + 16);
            edx = (uint32_t)(uintptr_t)g->tiles + ((i + 1) << 6);
        }
        ebx = (y + 1) << 3;
        ecx = (y + 1) << 2;
    }
    /* Dispatch even for an empty range. All four draws restore their
     * input EAX. It holds min_y or one of the two advanced cursors. */
    if (g->mmx) {
        if (g->mode)
            return ren_call(ops, 0x510D20, eax, edx, ebx, ecx);
        return ren_call(ops, 0x511980, eax, edx, ebx, ecx);
    }
    if (g->mode)
        return ren_call(ops, 0x512400, eax, edx, ebx, ecx);
    return ren_call(ops, 0x512FB0, eax, edx, ebx, ecx);
}

/* 0x4F9780 and 0x4F9730 use a fixed row table and a two-tile
 * horizontal border. Each of the eight mask bytes covers one row. */
static uint8_t *sw_line_mask(const ow_sw_line_globals *g, uint32_t x, uint32_t y)
{
    uint32_t row = ren_rd32(g->offsets + ((int32_t)y >> 3) * 4, 0);
    uint32_t tile = row + (uint32_t)((int32_t)x >> 3) + 2u;
    return g->tiles + (int32_t)(tile * OW_SW_TILE + 8u + (y & 7u));
}

static void sw_line_store(const ow_sw_line_globals *g, uint32_t stride,
                          uint32_t x, uint32_t y)
{
    int32_t offset = (int32_t)(2u * (y * stride + x));
    rm_wr16(g->target + offset, 0, rm_rd16(g->color, 0));
}

/* 0x4FDF0C and 0x4FE084 draw both endpoints. Equal deltas select
 * the Y loop. At exactly zero error the minor axis does not step. */
static uint64_t sw_line_draw(int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                             const ow_sw_line_globals *g, int masked)
{
    uint32_t x = (uint32_t)x0, y = (uint32_t)y0;
    uint32_t dx = (uint32_t)x1 - x, dy = (uint32_t)y1 - y;
    uint32_t sx = (int32_t)dx < 0 ? 0u - 1u : 1u;
    uint32_t sy = (int32_t)dy < 0 ? 0u - 1u : 1u;
    uint32_t ax = (int32_t)dx < 0 ? 0u - dx : dx;
    uint32_t ay = (int32_t)dy < 0 ? 0u - dy : dy;
    int vertical = (int32_t)ax <= (int32_t)ay;
    uint32_t major = vertical ? ay : ax, minor = vertical ? ax : ay;
    uint32_t error = minor - (uint32_t)((int32_t)major >> 1);
    uint32_t stride = (uint32_t)(g->pitch / 2);
    uint32_t eax, edx = y;

    for (;;) {
        if (!masked) {
            sw_line_store(g, stride, x, y);
            eax = x;
            edx = y;
        } else {
            eax = (uint32_t)(uintptr_t)g->view;
            if ((int32_t)x >= (int32_t)ren_rd32(g->view, 0x24) &&
                (int32_t)x <= (int32_t)ren_rd32(g->view, 0x28) &&
                (int32_t)y >= (int32_t)ren_rd32(g->view, 0x2C) &&
                (int32_t)y <= (int32_t)ren_rd32(g->view, 0x30)) {
                uint8_t *p = sw_line_mask(g, x, y);
                uint32_t bit = 1u << (x & 7u);
                edx = (uint32_t)(uintptr_t)p;
                eax = *p & bit;
                if (eax) {
                    sw_line_store(g, stride, x, y);
                    p = sw_line_mask(g, x, y);
                    edx = (uint32_t)(uintptr_t)p;
                    *p &= (uint8_t)~bit;
                    /* The clear changes AL only, retaining the rest of X. */
                    eax = (x & 0xFFFFFF00u) | (uint8_t)~bit;
                }
            }
        }
        if (vertical ? y == (uint32_t)y1 : x == (uint32_t)x1)
            return ((uint64_t)edx << 32) | eax;
        if ((int32_t)error > 0) {
            /* A clipped endpoint can leave this step in EDX. */
            edx = vertical ? sx : sy;
            error -= major;
            if (vertical) x += sx;
            else y += sy;
        }
        error += minor;
        if (vertical) y += sy;
        else x += sx;
    }
}

uint64_t ow_sw_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                    const ow_sw_line_globals *g)
{
    return sw_line_draw(x0, y0, x1, y1, g, 1);
}

uint64_t ow_sw_line_alt(int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                        const ow_sw_line_globals *g)
{
    return sw_line_draw(x0, y0, x1, y1, g, 0);
}

/* 0x4FC22C, 0x4FC9EC and 0x4FCF3C interpolate reciprocal depth,
 * U, V and optionally three light coordinates across 8x8 tiles.
 * Table entries use the low 12 bits of the 0x13FAxxx globals. */
enum perspective_mode { PERS_LIT, PERS_SIMPLE, PERS_MASK };

static const struct {
    uint16_t dy, dx, base, right, below;
} perspective_planes[] = {
    { 0xF08, 0xF54, 0xEB0, 0xEEC, 0xEF0 },
    { 0xF34, 0xF38, 0xF04, 0xEE8, 0xEE4 },
    { 0xF1C, 0xF20, 0xEA8, 0xEDC, 0xEE0 },
    { 0xED8, 0xED4, 0xE68, 0xEC0, 0xEB4 },
    { 0xEF8, 0xEF4, 0xE64, 0xEB8, 0xEBC },
    { 0xF00, 0xEFC, 0xE78, 0xEC8, 0xEC4 }
};

static float perspective_float(const uint8_t *s, unsigned addr)
{
    return fit_rdflt(s, addr - 0xDD0);
}

static float perspective_single(long double value)
{
    volatile float stored = (float)value;
    return stored;
}

/* The UV products reach FISTP directly. An intermediate float
 * would lose low bits even on ordinary texture coordinates. */
static uint32_t perspective_round(long double value)
{
    int32_t whole;
    long double frac;
    if (!(value >= -2147483648.0L && value < 2147483647.5L))
        return 0x80000000u;
    whole = (int32_t)value;
    frac = value - whole;
    if (frac > 0.5L || (frac == 0.5L && (whole & 1)))
        ++whole;
    if (frac < -0.5L || (frac == -0.5L && (whole & 1)))
        --whole;
    return (uint32_t)whole;
}

static void perspective_start(const uint8_t *s, float *plane, unsigned n,
                              int32_t x, int32_t y)
{
    long double dx = (long double)x - perspective_float(s, 0xEA4);
    long double dy = (long double)y - perspective_float(s, 0xEA0);
    unsigned k;
    for (k = 0; k < n; ++k) {
        /* Only 4FC22C spills the horizontal origin after computing
         * the depth term (FST at 4FC36D, FLD at 4FC39E). */
        if (k == 1 && n == 6)
            dx = perspective_single(dx);
        plane[k] = perspective_single(
            (dy * perspective_float(s, perspective_planes[k].dy)
           + dx * perspective_float(s, perspective_planes[k].dx))
           + perspective_float(s, perspective_planes[k].base));
    }
}

static long double perspective_component(const uint8_t *s, const float *plane,
                                         unsigned k, int below)
{
    long double value = plane[k];
    if (below)
        value += perspective_float(s, perspective_planes[k].below);
    return value;
}

static void perspective_corner(uint8_t *tile, const uint8_t *s,
                               const float *plane, int below, uint32_t stamp,
                               enum perspective_mode mode)
{
    long double z = 1.0L / perspective_component(s, plane, 0, below);
    float depth = perspective_single(z);
    uint32_t texture = ren_rd32(s, 0xE08 - 0xDD0);
    int k;

    /* The lower comparison retains ST(0), the upper reloads it. */
    if (!(z >= perspective_float(s, 0xE88)))
        depth = perspective_float(s, 0xE88);
    else if (depth > perspective_float(s, 0xE5C))
        depth = perspective_float(s, 0xE5C);
    ren_wr32f(tile, 0x20, stamp);
    for (k = 0; k < 2; ++k)
        ren_wr32f(tile, 4 * k, perspective_round(
            perspective_component(s, plane, k + 1, below) * depth));

    if (mode != PERS_MASK) {
        float light = perspective_single(
            (long double)depth * perspective_float(s, 0xDD0) + 4096.0L);
        int32_t bits, shade;
        memcpy(&bits, &light, sizeof bits);
        if (bits > 0x45FFF800)
            light = 8191.0f;
        if (mode == PERS_LIT && (s[0xE25 - 0xDD0] & 0x40)) {
            long double a = perspective_component(s, plane, 3, below) * depth;
            long double b = perspective_component(s, plane, 4, below) * depth;
            long double c = perspective_component(s, plane, 5, below) * depth;
            long double r2 = (a * a + b * b) + c * c;
            if (!(r2 >= perspective_float(s, 0xE8C))) {
                long double r = perspective_single(r2);
                light = perspective_single(light -
                    (1.0L - r * perspective_float(s, 0xE70))
                          * perspective_float(s, 0xE94));
            }
        }
        shade = packet_round(light);
        ren_wr32f(tile, 0x34, (uint32_t)shade);
        texture = texture - 0x2000u + 2 * (shade & 0x1F00);
    }
    ren_wr32f(tile, 0x38, texture);
}

static void perspective_append(uint32_t *queue, uint8_t *s, unsigned addr,
                               uint8_t *tile)
{
    uint32_t n = ren_rd32(s, addr - 0xDD0);
    queue[n] = (uint32_t)(uintptr_t)tile;
    ren_wr32f(s, addr - 0xDD0, n + 1);
}

/* Return whether the original intersection needs corners. A tile
 * assigned entirely to the overlap queue still needs its UVs. */
static int perspective_queue(const ow_sw_perspective_globals *g,
                             uint8_t *tile, enum perspective_mode mode)
{
    uint32_t lo = ren_rd32(tile, 8) & ren_rd32(tile, 0x10);
    uint32_t hi = ren_rd32(tile, 12) & ren_rd32(tile, 0x14);
    if (!(lo | hi)) {
        ren_wr32f(tile, 0x18, 0);
        ren_wr32f(tile, 0x1C, 0);
        ren_wr32f(tile, 0x10, ~0u);
        ren_wr32f(tile, 0x14, ~0u);
        return 0;
    }
    if (mode != PERS_SIMPLE) {
        uint32_t a = ren_rd32(tile, 0x28), b = ren_rd32(tile, 0x2C);
        if ((lo & a) | (hi & b))
            perspective_append(g->overlap, g->state, 0xF50, tile);
        if (mode != PERS_MASK || !(g->state[0xE24 - 0xDD0] & 2)) {
            lo &= ~a;
            hi &= ~b;
        }
    }
    ren_wr32f(tile, 0x18, lo);
    ren_wr32f(tile, 0x1C, hi);
    if (lo | hi)
        perspective_append(g->regular, g->state, 0xF18, tile);
    return 1;
}

static int32_t perspective_run(const ow_sw_perspective_globals *g,
                               const ow_render_ops *ops,
                               enum perspective_mode mode)
{
    uint8_t *s = g->state;
    const uint8_t *settings = g->settings;
    uint32_t stamp = ren_rd32(settings, 0x10);
    uint32_t y = ren_rd32(s, 0xF10 - 0xDD0);
    uint32_t end = ren_rd32(s, 0xF4C - 0xDD0);
    uint32_t eax = y, edx = end, ebx = 0, ecx = 0;
    unsigned n = mode == PERS_LIT ? 6 : 3;

    for (; (int32_t)y <= (int32_t)end; ++y) {
        uint8_t *row = g->rows + (int32_t)(y << 4);
        const uint8_t *span = g->view + 0x44 + (int32_t)(y << 4);
        uint32_t first = ren_rd32(span, 4) + 1;
        uint32_t last = ren_rd32(span, 0) - 1;
        uint32_t i;

        if (ren_rd32(row, 12) != stamp || ren_rd32(row, 8) != stamp) {
            for (i = first; (int32_t)i <= (int32_t)last; ++i) {
                uint8_t *tile = g->tiles + (int32_t)(i << 6);
                ren_wr32f(tile, 0x14, ~0u);
                if (mode != PERS_MASK) {
                    ren_wr32f(tile, 0x28, 0);
                    ren_wr32f(tile, 0x2C, 0);
                }
                ren_wr32f(tile, 0x10, ~0u);
            }
            eax = (uint32_t)(uintptr_t)g->tiles + (i << 6);
        } else {
            uint32_t left = ren_rd32(row, 0), right = ren_rd32(row, 4);
            uint32_t origin = ren_rd32(g->offsets + (int32_t)(y << 2), 0);
            float plane[6];
            if ((int32_t)right > (int32_t)last) {
                right = last;
                ren_wr32f(row, 4, right);
            }
            if ((int32_t)left < (int32_t)first) {
                left = first;
                ren_wr32f(row, 0, left);
            }
            perspective_start(s, plane, n, (int32_t)((left - origin) << 8),
                               (int32_t)(y << 8));
            for (i = left; (int32_t)i <= (int32_t)right; ++i) {
                uint8_t *tile = g->tiles + (int32_t)(i << 6);
                int active = perspective_queue(g, tile, mode);
                unsigned k;
                if (active) {
                    if (ren_rd32(tile, 0x20) != stamp)
                        perspective_corner(tile, s, plane, 0, stamp, mode);
                    /* Always overwrite the corner below. Its vertical
                     * offsets stay wide until the reciprocal or FISTP. */
                    perspective_corner(tile + OW_SW_COLS * OW_SW_TILE,
                                       s, plane, 1, stamp, mode);
                }
                for (k = 0; k < n; ++k)
                    plane[k] = perspective_single((long double)plane[k] +
                        perspective_float(s, perspective_planes[k].right));
                tile += OW_SW_TILE;
                if (active && ren_rd32(tile, 0x20) != stamp)
                    perspective_corner(tile, s, plane, 0, stamp, mode);
            }
            eax = (uint32_t)(uintptr_t)row;
        }
        edx = (uint32_t)(uintptr_t)(row + 16);
        ebx = (y + 1) << 8;
        ecx = (y + 1) << 2;
    }

    /* Carry the original EAX across passes. The assembly draws save
     * and restore it, and an empty queue performs no draw at all. */
    if (mode == PERS_MASK && (s[0xE24 - 0xDD0] & 2)
                          && ren_rd32(s, 0xF18 - 0xDD0))
        return ren_call(ops, 0x4FDCA4, eax, edx, ebx, ecx);
    if (mode != PERS_SIMPLE && ren_rd32(s, 0xF50 - 0xDD0))
        eax = ren_call(ops, 0x4FD83C, eax, edx, ebx, ecx);
    if (!ren_rd32(s, 0xF18 - 0xDD0))
        return (int32_t)eax;
    if (mode == PERS_LIT && ren_rd32(settings, 0x30))
        return ren_call(ops, 0x4FD404, eax, edx, ebx, ecx);
    if (ren_rd32(settings, 0)) {
        if (ren_rd32(settings, 0x50))
            return ren_call(ops, 0x510D20, eax, edx, ebx, ecx);
        return ren_call(ops, 0x511980, eax, edx, ebx, ecx);
    }
    if (ren_rd32(settings, 0x50))
        return ren_call(ops, 0x512400, eax, edx, ebx, ecx);
    return ren_call(ops, 0x512FB0, eax, edx, ebx, ecx);
}

int32_t ow_sw_perspective_lit(const ow_sw_perspective_globals *g,
                              const ow_render_ops *ops)
{
    return perspective_run(g, ops, PERS_LIT);
}

int32_t ow_sw_perspective_simple(const ow_sw_perspective_globals *g,
                                 const ow_render_ops *ops)
{
    return perspective_run(g, ops, PERS_SIMPLE);
}

int32_t ow_sw_perspective_mask(const ow_sw_perspective_globals *g,
                               const ow_render_ops *ops)
{
    return perspective_run(g, ops, PERS_MASK);
}

/* 0x510D20 and 0x511980 shift two signed lanes before adding.
 * 0x512400 and 0x512FB0 shift the unsigned sum. Fractional mask
 * bits and the sign of the masked coordinates can distinguish them. */
static uint32_t texel_step(const uint8_t *tile, size_t offset, uint32_t start)
{
    return (uint32_t)((int32_t)(ren_rd32(tile, offset) - start) >> 3);
}

/* With -ox Watcom still emits REP MOVS for two-byte memcpy.
 * Keep the hot loop byte-addressed, including odd destinations.
 * The common opaque MMX path needs no per-pixel coverage test. */
static void texel_opaque(const ow_sw_texel_globals *g, uint8_t *dst,
                         const uint8_t *palette, uint32_t u, uint32_t v,
                         uint32_t du, uint32_t dv)
{
    unsigned x;
    for (x = 0; x < 16; x += 2, u += du, v += dv) {
        int32_t at = ((int32_t)(u & g->u_mask) >> 12) +
                     ((int32_t)(v & g->v_mask) >> 12);
        unsigned color = 2u * g->texture[at];
        dst[x] = palette[color];
        dst[x + 1] = palette[color + 1];
    }
}

/* A partial keyed row on the scalar path tests the translated
 * colour (0x513617), even for a fully covered pair. On other
 * keyed rows an index of 255 is transparent. Return bits to keep. */
static uint32_t texel_row(const ow_sw_texel_globals *g, const uint8_t *palette,
                          uint32_t offset, uint32_t u, uint32_t v,
                          uint32_t du, uint32_t dv, uint32_t bits,
                          int mmx, int twice)
{
    uint32_t x, keep = 0;
    int zero_key = g->keyed && !mmx && bits != 255;
    uint8_t *row = g->target + (int32_t)offset;
    if (mmx && bits == 255 && !g->keyed && !twice) {
        texel_opaque(g, row, palette, u, v, du, dv);
        return 0;
    }
    for (x = 0; x < 8; ++x, u += du, v += dv) {
        uint32_t bit = 1u << x;
        if (bits & bit) {
            uint32_t a = u & g->u_mask, b = v & g->v_mask;
            int32_t at = mmx ? ((int32_t)a >> 12) + ((int32_t)b >> 12)
                             : (int32_t)((a + b) >> 12);
            unsigned index = g->texture[at];
            const uint8_t *color = palette + 2 * index;
            if (g->keyed && (zero_key ? !(color[0] | color[1]) : index == 255)) {
                uint32_t pair = 3u << (x & ~1u);
                /* A lone transparent pixel can restore both bits.
                 * Scalar: either side (0x51372B, 0x51379F).
                 * MMX: only the right side (0x5117F4, 0x512278). */
                if ((bits & pair) != pair && (!mmx || (x & 1)))
                    keep |= pair;
                else
                    keep |= bit;
            } else {
                row[2 * x] = color[0];
                row[2 * x + 1] = color[1];
                if (twice) {
                    uint8_t *other = g->target + (int32_t)(offset + g->pitch);
                    other[2 * x] = color[0];
                    other[2 * x + 1] = color[1];
                }
            }
        }
    }
    return keep;
}

void ow_sw_draw_texture(const ow_sw_texel_globals *g, int mmx, int repeat)
{
    int32_t n;
    for (n = 0; n < g->count; ++n) {
        uint8_t *t = (uint8_t *)(uintptr_t)g->queue[n];
        const uint8_t *palette = (const uint8_t *)rm_rdptr(t, 0x38);
        uint32_t u = ren_rd32(t, 0), v = ren_rd32(t, 4);
        uint32_t du = texel_step(t, OW_SW_TILE, u);
        uint32_t dv = texel_step(t, OW_SW_TILE + 4, v);
        uint32_t yu = texel_step(t, OW_SW_COLS * OW_SW_TILE, u);
        uint32_t yv = texel_step(t, OW_SW_COLS * OW_SW_TILE + 4, v);
        uint32_t offset = ren_rd32(t, 0x24);
        unsigned h;

        for (h = 0; h < 8; h += 4) {
            uint32_t mask = ren_rd32(t, 0x18 + h);
            uint32_t keep = ~ren_rd32(t, 0x10 + h);
            unsigned row;
            if (!mask) {
                offset += g->skip;
                u += yu * 4;
                v += yv * 4;
            } else {
                for (row = 0; row < 4; ++row) {
                    uint32_t bits = (mask >> (row * 8)) & 255;
                    if (bits) {
                        /* 0x510E65 and 0x51268C duplicate full even
                         * rows without consulting the next mask byte. */
                        int twice = repeat && !(row & 1) && bits == 255 &&
                                    !g->keyed;
                        keep |= texel_row(g, palette, offset, u, v, du, dv,
                                          bits, mmx, twice) << (row * 8);
                        offset += 16 + g->after;
                        if (twice) {
                            offset += g->pitch;
                            u += yu;
                            v += yv;
                            ++row;
                        }
                    } else {
                        offset += g->pitch;
                    }
                    u += yu;
                    v += yv;
                }
            }
            ren_wr32f(t, 8 + h, ren_rd32(t, 8 + h) & keep);
        }
        ren_wr32f(t, 0x10, ~0u);
        ren_wr32f(t, 0x14, ~0u);
    }
}

/* 0x4FD404, 0x4FD83C and 0x4FDCA4. Each half of a tile covers
 * four rows, LSB first. State offsets use 0x13FADD0 as the base. */
enum raster_pass { RASTER_LIT, RASTER_OVERLAP, RASTER_MASK };

struct raster_steps {
    uint32_t u, v, light;
    uint32_t ux, vx, lx;
    uint32_t uy, vy, ly;
    uint32_t u4, v4, l4;
};

/* Interpolate from the three corners with wrapping differences.
 * An empty first half skips four rows using SAR 1 of the original
 * differences. Four ordinary SAR 3 increments can land elsewhere. */
static void raster_prepare(struct raster_steps *r, uint8_t *s,
                           const uint8_t *tile, int draw)
{
    const uint8_t *right = tile + OW_SW_TILE;
    const uint8_t *below = tile + OW_SW_COLS * OW_SW_TILE;
    uint32_t ux, vx, uy, vy;
    r->u = ren_rd32(tile, 0);
    r->v = ren_rd32(tile, 4);
    ux = ren_rd32(right, 0) - r->u;
    vx = ren_rd32(right, 4) - r->v;
    uy = ren_rd32(below, 0) - r->u;
    vy = ren_rd32(below, 4) - r->v;

    /* Scratch data survives the draw, even for an empty tile. */
    ren_wr32f(s, 0xF44 - 0xDD0, ux);
    ren_wr32f(s, 0xF28 - 0xDD0, vx);
    ren_wr32f(s, 0xF40 - 0xDD0, uy);
    ren_wr32f(s, 0xF2C - 0xDD0, vy);
    r->ux = (uint32_t)((int32_t)ux >> 3);
    r->vx = (uint32_t)((int32_t)vx >> 3);
    r->uy = (uint32_t)((int32_t)uy >> 3);
    r->vy = (uint32_t)((int32_t)vy >> 3);
    r->u4 = (uint32_t)((int32_t)uy >> 1);
    r->v4 = (uint32_t)((int32_t)vy >> 1);
    ren_wr32f(s, 0xDE0 - 0xDD0, r->ux);
    ren_wr32f(s, 0xDD4 - 0xDD0, r->vx);
    ren_wr32f(s, 0xDDC - 0xDD0, r->uy);
    ren_wr32f(s, 0xDD8 - 0xDD0, r->vy);

    if (draw) {
        uint32_t lx, ly;
        r->light = ren_rd32(tile, 0x34);
        lx = ren_rd32(right, 0x34) - r->light;
        ly = ren_rd32(below, 0x34) - r->light;
        r->lx = (uint32_t)((int32_t)lx >> 3);
        r->ly = (uint32_t)((int32_t)ly >> 3);
        r->l4 = (uint32_t)((int32_t)ly >> 1);
        ren_wr32f(s, 0xDF4 - 0xDD0, r->ly);
        ren_wr32f(s, 0xDF0 - 0xDD0, r->lx);
    } else {
        r->light = r->lx = r->ly = r->l4 = 0;
    }
}

static uint32_t raster_tile(const ow_sw_raster_globals *g, uint8_t *tile,
                            enum raster_pass pass)
{
    uint8_t *s = g->state;
    int draw = pass != RASTER_MASK;
    int overlap = pass == RASTER_OVERLAP;
    int combine_or = draw && ren_rd32(g->settings, 0x34)
                      && !(s[0xE24 - 0xDD0] & 0x40);
    int dither = combine_or && ren_rd32(g->settings, 0x30);
    uint32_t bands = overlap ? 0x3F00u : 0x1F00u;
    const uint8_t *texels = rm_rdptr(s, 0xE58 - 0xDD0);
    const uint8_t *palette = draw ? rm_rdptr(tile, 0x38) : NULL;
    uint32_t umask = ren_rd32(s, 0xE0C - 0xDD0);
    uint32_t vmask = ren_rd32(s, 0xDFC - 0xDD0);
    uint32_t dst = draw ? ren_rd32(tile, 0x24) & ~1u : 0;
    uint32_t phase = dither ? ren_rd32(tile, 0x30) : 0;
    struct raster_steps r;
    uint32_t keep = 0;
    unsigned half;

    raster_prepare(&r, s, tile, draw);
    for (half = 0; half < 2; ++half) {
        unsigned h = 4 * half;
        uint32_t mask = ren_rd32(tile, 0x10 + h);
        uint32_t bits = overlap ? ren_rd32(tile, 8 + h) & mask
                                 & ren_rd32(tile, 0x28 + h)
                                : ren_rd32(tile, 0x18 + h);
        unsigned row;
        keep = ~mask;
        if (!bits) {
            r.u += r.u4;
            r.v += r.v4;
            r.light += r.l4;
            if (draw)
                dst += 2u * ren_rd32(s, 0xE4C - 0xDD0);
        }
        for (row = 0; bits && row < 4; ++row) {
            unsigned shift = row * 8;
            if (bits & (0xFFu << shift)) {
                uint32_t u = r.u, v = r.v, light = r.light;
                unsigned x;
                for (x = 0; x < 8; ++x) {
                    uint32_t bit = 1u << (shift + x);
                    if (bits & bit) {
                        uint32_t a = u & umask, b = v & vmask;
                        uint32_t index = (combine_or ? (a | b) : (a + b)) >> 12;
                        uint32_t color = texels[index];
                        if (color == 0xFF) {
                            keep |= bit;
                        } else if (draw) {
                            uint16_t pixel;
                            if (dither) {
                                uint32_t d = rm_rd16(g->dither +
                                    (int32_t)(2u * (phase + x)), 0);
                                color += (light - d) & bands;
                            }
                            pixel = rm_rd16(palette, 2u * color);
                            if (overlap)
                                pixel = (uint16_t)((pixel &
                                    rm_rd16(s, 0xF6C - 0xDD0)) >> 1);
                            rm_wr16(g->target + (int32_t)(dst + 2u * x), 0, pixel);
                        }
                    }
                    u += r.ux;
                    v += r.vx;
                    light += r.lx;
                }
                /* Skipped rows never consume dither entries. A visited
                 * row consumes eight, including masked and clear pixels. */
                phase += 8;
                if (draw)
                    dst += 16u + 2u * ren_rd32(s, 0xE00 - 0xDD0);
            } else if (draw) {
                dst += 2u * ren_rd32(s, 0xE44 - 0xDD0);
            }
            r.u += r.uy;
            r.v += r.vy;
            r.light += r.ly;
        }

        if (!draw) {
            ren_wr32f(tile, 0x10 + h, ~0u);
            ren_wr32f(tile, 0x28 + h, ren_rd32(tile, 0x28 + h) | ~keep);
        } else {
            /* 0x4FDBEA and 0x4FDC36 test BOTH halves of the regular
             * queue mask before deciding whether to retire coverage. */
            if (overlap && (ren_rd32(tile, 0x18) | ren_rd32(tile, 0x1C))) {
                ren_wr32f(tile, 0x10 + h, mask & ~keep);
            } else {
                ren_wr32f(tile, 0x10 + h, ~0u);
                ren_wr32f(tile, 8 + h, ren_rd32(tile, 8 + h) & keep);
            }
            if (overlap)
                ren_wr32f(tile, 0x28 + h, ren_rd32(tile, 0x28 + h) & keep);
        }
    }
    /* 4FDEB6 leaves the high half's newly opaque bits in EAX,
     * before the OR into +0x2C. Both color passes leave the tile. */
    return draw ? (uint32_t)(uintptr_t)tile : ~keep;
}

static uint32_t raster_draw(uint32_t eax, const ow_sw_raster_globals *g,
                            enum raster_pass pass)
{
    const uint32_t *queue = pass == RASTER_OVERLAP ? g->overlap : g->regular;
    unsigned count = (pass == RASTER_OVERLAP ? 0xF50 : 0xF18) - 0xDD0;
    int32_t i;
    for (i = 0; i < (int32_t)ren_rd32(g->state, count); ++i)
        eax = raster_tile(g, (uint8_t *)(uintptr_t)queue[i], pass);
    return eax;
}

uint32_t ow_sw_draw_lit(uint32_t eax, const ow_sw_raster_globals *g)
{
    return raster_draw(eax, g, RASTER_LIT);
}

uint32_t ow_sw_draw_overlap(uint32_t eax, const ow_sw_raster_globals *g)
{
    return raster_draw(eax, g, RASTER_OVERLAP);
}

uint32_t ow_sw_draw_mask(uint32_t eax, const ow_sw_raster_globals *g)
{
    return raster_draw(eax, g, RASTER_MASK);
}

/* 0x4F9FC4. Use the low 12 address bits for the shared packet
 * scratch area. The low half of the last word is the overlap mask,
 * the high half the current line / solid colour. */
#define SP(addr) (g->state[((addr) - 0xDC8) / 4])

static void sp_colour(const ow_sw_packet_globals *g, uint32_t colour,
                      int fill)
{
    colour &= 0xFFFFu;
    SP(0xF6C) = (SP(0xF6C) & 0xFFFFu) | (colour << 16);
    if (fill) {
        colour |= colour << 16;
        SP(0xE14) = SP(0xDC8) = SP(0xDCC) = colour;
    }
}

static uint32_t sp_rgb(const uint8_t *p, const ow_sw_packet_globals *g,
                       const ow_render_ops *ops)
{
    SP(0xF14) = ((uint32_t)p[4] << 16) | ((uint32_t)p[5] << 8) | p[6];
    return (uint32_t)ren_call(ops, 0x4E8000, SP(0xF14), 0, 0, 0) & 0xFFFFu;
}

/* No edges are scanned until the closing edge has been prepared.
 * The fixed textured formats keep the final scan result in EAX
 * on zero coverage. The variable-length formats return the count. */
static int32_t sp_edges(const ow_sw_packet_globals *g, const ow_render_ops *ops,
                        const void *points, unsigned n)
{
    const uint8_t *p = (const uint8_t *)points;
    unsigned i;
    int32_t last = 0;
    for (i = 0; i < n; ++i) {
        const uint8_t *next = i + 1 < n ? p + (i + 1) * 8 : p;
        (void)ren_call(ops, 0x4FB8B4, (int32_t)(uintptr_t)(g->edges + i * 64),
                       (int32_t)(uintptr_t)(p + i * 8), (int32_t)(uintptr_t)next, 0);
    }
    for (i = 0; i < n; ++i)
        last = ren_call(ops, 0x510790, (int32_t)(uintptr_t)(g->edges + i * 64),
                        0, 0, 0);
    return last;
}

/* Zero width denotes a shift of eight. Smaller nonzero widths
 * still have a minimum shift of three (0x4FA18B). */
static unsigned sp_texture(const ow_sw_packet_globals *g, uint32_t id)
{
    const uint8_t *t = g->textures + (id & 0xFFFu) * 48;
    uint32_t width;
    unsigned shift;
    SP(0xE58) = ren_rd32(t, 0);
    SP(0xE08) = ren_rd32(t, 12);
    width = SP(0xE9C) = ren_rd32(t, 4);
    SP(0xE98) = ren_rd32(t, 8);
    shift = width ? 3 : 8;
    for (width >>= 4; width; width >>= 1)
        ++shift;
    SP(0xE10) = shift;
    SP(0xE40) = SP(0xE9C) - 1u;
    SP(0xE38) = (SP(0xE98) - 1u) << (shift & 31);
    SP(0xE7C) = 12u - shift;
    SP(0xE0C) = SP(0xE40) << 12;
    SP(0xE28) = shift;
    SP(0xDFC) = SP(0xE38) << 12;
    return shift;
}

static void sp_tile_steps(const ow_sw_packet_globals *g)
{
    SP(0xF44) = SP(0xDE0) << 3;
    SP(0xF40) = SP(0xDDC) << 3;
    SP(0xF28) = SP(0xDD4) << 3;
    SP(0xF2C) = SP(0xDD8) << 3;
}

/* 0x4FA657. The edges use the packed list at +0x48, but these
 * gradients use three separate screen and texture coordinate pairs. */
static int32_t sp_textured(const uint8_t *p, const ow_sw_packet_globals *g,
                           const ow_render_ops *ops)
{
    uint32_t u0, u1, u2, v0, v1, v2;
    uint32_t x0, x1, x2, y0, y1, y2;
    unsigned shift;
    int64_t det;

    SP(0xE24) = rm_rd16(p, 4);
    shift = sp_texture(g, ren_rd32(p, 0x44));
    if (g->light && !(SP(0xE24) & 0x40u))
        SP(0xE08) += 2u * ren_rd32(p, 8);

    SP(0xE90) = ren_rd32(p, 0x0C);
    SP(0xE84) = ren_rd32(p, 0x10) << shift;
    SP(0xE74) = (uint32_t)((int32_t)ren_rd32(p, 0x24) >> 5);
    SP(0xE80) = (uint32_t)((int32_t)ren_rd32(p, 0x28) >> 5);

    /* Subtract before SAR. The low five bits can borrow across
     * the shift, even when the stored origin above is unchanged. */
    u2 = ren_rd32(p, 0x1C);
    v2 = ren_rd32(p, 0x20);
    u1 = ren_rd32(p, 0x14) - u2;
    u0 = ren_rd32(p, 0x0C) - u2;
    v1 = ren_rd32(p, 0x18) - v2;
    v0 = ren_rd32(p, 0x10) - v2;
    x2 = ren_rd32(p, 0x34);
    y2 = ren_rd32(p, 0x38);
    x1 = (uint32_t)((int32_t)(ren_rd32(p, 0x2C) - x2) >> 5);
    x0 = (uint32_t)((int32_t)(ren_rd32(p, 0x24) - x2) >> 5);
    y0 = (uint32_t)((int32_t)(ren_rd32(p, 0x28) - y2) >> 5);
    y1 = (uint32_t)((int32_t)(ren_rd32(p, 0x30) - y2) >> 5);

    /* 0x4FA7E8..0x4FA888. IMUL and SUB wrap before sign extension.
     * Widen only the division. V is scaled after truncation. */
    det = (int32_t)(x1 * y0 - x0 * y1);
    if (!det) {
        SP(0xDD4) = 0;
        SP(0xDDC) = 0;
        SP(0xDD8) = 0;
        SP(0xDE0) = 0;
    } else {
        SP(0xDE0) = (uint32_t)((int32_t)(u1 * y0 - u0 * y1) / det);
        SP(0xDD4) = (uint32_t)((int32_t)(v1 * y0 - v0 * y1) / det) << shift;
        SP(0xDDC) = (uint32_t)((int32_t)(u0 * x1 - u1 * x0) / det);
        SP(0xDD8) = (uint32_t)((int32_t)(v0 * x1 - v1 * x0) / det) << shift;
    }
    sp_tile_steps(g);
    return ren_call(ops, 0x4FBF38, (int32_t)SP(0xF2C), 0, 0, 0);
}

/* 4FADC4 and 4FB148 shift a 32-bit numerator before IDIV.
 * A zero triangle determinant produces zero steps in the original.
 * Malformed 7C zero extents and INT_MIN/-1 would fault there. Use
 * zero for the affected step instead of invoking undefined C. */
static uint32_t sp_poly_step(uint32_t numerator, uint32_t divisor)
{
    uint32_t dividend = numerator << 12;
    if (!divisor || (dividend == 0x80000000u && divisor == 0xFFFFFFFFu))
        return 0;
    return (uint32_t)((int32_t)dividend / (int32_t)divisor);
}

/* 0x4FAB8E..0x4FB781. Fixed-format software textures have signed
 * screen origins, unsigned UV bytes and 12 fractional texture bits.
 * The V row shift applies to the quotient after truncation. */
static int32_t sp_polygon(const uint8_t *p, unsigned kind,
                          const ow_sw_packet_globals *g, const ow_render_ops *ops)
{
    int32_t points[4][2];
    int32_t result;
    unsigned n, i, tex_at, shift, vshift;
    uint32_t u, v, ux, vx, uy, vy;

    if (kind == 0x24 || kind == 0x2C) {
        /* 4FAF35 and 4FB21C. The 2C path stages all four vertices
         * but both its determinant and its three edges use 0,1,3. */
        unsigned last = kind == 0x24 ? 2 : 3;
        const uint8_t *end = p + 8 + last * 8;
        uint32_t ax, ay, bx, by, au, av, bu, bv, det;
        n = 3;
        tex_at = kind == 0x24 ? 0x20 : 0x28;
        for (i = 0; i < n; ++i) {
            const uint8_t *q = i == 2 ? end : p + 8 + i * 8;
            points[i][0] = (int16_t)rm_rd16(q, 0);
            points[i][1] = (int16_t)rm_rd16(q, 2);
        }
        u = p[0x0C];
        v = p[0x0D];
        ax = (uint32_t)(points[0][0] - points[2][0]);
        ay = (uint32_t)(points[0][1] - points[2][1]);
        bx = (uint32_t)(points[1][0] - points[2][0]);
        by = (uint32_t)(points[1][1] - points[2][1]);
        au = u - end[4];
        av = v - end[5];
        bu = (uint32_t)p[0x14] - end[4];
        bv = (uint32_t)p[0x15] - end[5];
        det = bx * ay - ax * by;
        ux = sp_poly_step(bu * ay - au * by, det);
        vx = sp_poly_step(bv * ay - av * by, det);
        uy = sp_poly_step(au * bx - bu * ax, det);
        vy = sp_poly_step(av * bx - bv * ax, det);
    } else {
        /* 74 and 7C walk the rectangle clockwise from top left.
         * Width and height are zero-extended before the additions. */
        uint32_t w = rm_rd16(p, 0x0C), h = rm_rd16(p, 0x0E);
        int32_t x = (int16_t)rm_rd16(p, 8), y = (int16_t)rm_rd16(p, 10);
        n = 4;
        tex_at = kind == 0x74 ? 0x10 : 0x14;
        points[0][0] = points[3][0] = x;
        points[0][1] = points[1][1] = y;
        points[1][0] = points[2][0] = x + (int32_t)w;
        points[2][1] = points[3][1] = y + (int32_t)h;
        vx = uy = 0;
        if (kind == 0x74) {
            u = v = 0;
            ux = 0x1000;
            vy = 1;
        } else {
            u = p[0x10];
            v = p[0x11];
            ux = sp_poly_step(p[0x12] - u, w);
            vy = sp_poly_step(p[0x13] - v, h);
        }
    }

    SP(0xE24) = 9;
    shift = sp_texture(g, ren_rd32(p, tex_at));
    vshift = (12 + shift) & 31;
    SP(0xE90) = u << 12;
    SP(0xE84) = v << vshift;
    SP(0xE74) = (uint32_t)(points[0][0] + 16);
    SP(0xE80) = (uint32_t)(points[0][1] + 16);
    SP(0xDE0) = ux;
    SP(0xDD4) = vx << (shift & 31);
    SP(0xDDC) = uy;
    /* 4FB431 shifts the literal 1 by the combined count. */
    SP(0xDD8) = vy << (kind == 0x74 ? vshift : (shift & 31));
    sp_tile_steps(g);

    for (i = 0; i < n; ++i) {
        points[i][0] = points[i][0] * 32 + 512;
        points[i][1] = points[i][1] * 32 + 512;
    }
    result = sp_edges(g, ops, points, n);
    if (!SP(0xE60))
        return result;
    return ren_call(ops, 0x4FBF38, result, 0, 0, 0);
}

/* Preserve the single-precision FSTP boundaries in the A0 packet.
 * Integer MOV copies below retain the original dwords unchanged. */
static uint32_t sp_fst32(double x)
{
    volatile float stored = (float)x;
    return (uint32_t)rm_fbits(stored);
}

/* 0x4FA0BF..0x4FA480, after scanning the edges and testing coverage.
 * Each optional block leaves the other scratch fields intact. */
static int32_t sp_perspective(const uint8_t *p, const ow_sw_packet_globals *g,
                              const ow_render_ops *ops)
{
    uint32_t flags = rm_rd16(p, 4), rgb = ren_rd32(p, 8);
    uint32_t eax = rgb & 255;
    SP(0xE24) = flags;
    SP(0xF0C) = rgb;
    SP(0xF3C) = (rgb >> 16) & 255;
    SP(0xF48) = (rgb >> 8) & 255;
    SP(0xDEC) = sp_fst32(fit_rdflt(p, 0x10));
    SP(0xF30) = eax;
    /* FDIVR at 0x4FA11F uses 4096.0f (0x524C70). */
    SP(0xDD0) = (g->light && !(flags & 0x40))
              ? sp_fst32(4096.0 / fit_rdflt(p, 0x10)) : 0;

    if (flags & 1) {
        unsigned shift = sp_texture(g, rm_rd16(p, 0x0C));
        /* 0x4FA23F and 0x4FA248 use signed FILD. The scale and
         * 256 times that scale are exact powers of two in float. */
        float scale = (float)(int32_t)(1u << (shift & 31));
        float scale256 = (float)(256.0 * scale);

        SP(0xF04) = ren_rd32(p, 0x4C);
        SP(0xEB0) = ren_rd32(p, 0x64);
        SP(0xE88) = ren_rd32(p, 0x68);
        SP(0xE5C) = ren_rd32(p, 0x6C);
        SP(0xEA4) = ren_rd32(p, 0x70);
        SP(0xEA0) = ren_rd32(p, 0x74);
        SP(0xF38) = ren_rd32(p, 0x14);
        SP(0xF54) = ren_rd32(p, 0x2C);
        SP(0xF34) = ren_rd32(p, 0x30);
        eax = ren_rd32(p, 0x48);
        SP(0xF08) = eax;

        /* 0x524C74 is the double 256.0. */
        SP(0xEE8) = sp_fst32(256.0 * fit_rdflt(p, 0x14));
        SP(0xEEC) = sp_fst32(256.0 * fit_rdflt(p, 0x2C));
        SP(0xEE4) = sp_fst32(256.0 * fit_rdflt(p, 0x30));
        SP(0xEF0) = sp_fst32(256.0 * fit_rdflt(p, 0x48));
        SP(0xF20) = sp_fst32((double)scale * fit_rdflt(p, 0x18));
        SP(0xF1C) = sp_fst32((double)scale * fit_rdflt(p, 0x34));
        SP(0xEA8) = sp_fst32((double)scale * fit_rdflt(p, 0x50));
        SP(0xEDC) = sp_fst32((double)scale256 * fit_rdflt(p, 0x18));
        SP(0xEE0) = sp_fst32((double)scale256 * fit_rdflt(p, 0x34));
    }
    if (flags & 0x4000) {
        const uint8_t *m;
        double value;
        SP(0xE68) = ren_rd32(p, 0x54);
        SP(0xE64) = ren_rd32(p, 0x58);
        SP(0xE78) = ren_rd32(p, 0x5C);
        SP(0xED4) = ren_rd32(p, 0x1C);
        SP(0xEF4) = ren_rd32(p, 0x20);
        SP(0xEFC) = ren_rd32(p, 0x24);
        SP(0xED8) = sp_fst32(fit_rdflt(p, 0x38));
        SP(0xEF8) = sp_fst32(fit_rdflt(p, 0x3C));
        eax = 31u * rm_rd16(p, 0x0E);
        m = g->materials + eax * 4;
        SP(0xF00) = sp_fst32(fit_rdflt(p, 0x40));
        value = fit_rdflt(m, 0);
        /* 0x524C7C is the float 256.0f. */
        SP(0xEC0) = sp_fst32(256.0 * fit_rdflt(p, 0x1C));
        SP(0xEB8) = sp_fst32(256.0 * fit_rdflt(p, 0x20));
        SP(0xEC8) = sp_fst32(256.0 * fit_rdflt(p, 0x24));
        SP(0xEB4) = sp_fst32(256.0 * fit_rdflt(p, 0x38));
        SP(0xEBC) = sp_fst32(256.0 * fit_rdflt(p, 0x3C));
        SP(0xEC4) = sp_fst32(256.0 * fit_rdflt(p, 0x40));
        SP(0xE94) = ren_rd32(m, 4);
        SP(0xE70) = sp_fst32(fit_rdflt(m, 0x0C));
        SP(0xE8C) = sp_fst32(value * value);
    }
    if (flags & 0x80) {
        SP(0xE6C) = sp_fst32(fit_rdflt(p, 0x60));
        SP(0xF24) = sp_fst32(fit_rdflt(p, 0x28));
        SP(0xEAC) = sp_fst32(fit_rdflt(p, 0x44));
        SP(0xED0) = sp_fst32(256.0 * fit_rdflt(p, 0x28));
        SP(0xECC) = sp_fst32(256.0 * fit_rdflt(p, 0x44));
    }

    /* 0x4FA428. The brightness block leaves EAX alone. */
    if ((flags & 2) || ((flags & 0x40) && !(flags & 0x4080)))
        return ren_call(ops, 0x4FCF3C, (int32_t)eax, 0, 0, 0);
    if (g->mode || (flags & 0x4080))
        return ren_call(ops, 0x4FC22C, (int32_t)eax, 0, 0, 0);
    return ren_call(ops, 0x4FC9EC, (int32_t)eax, 0, 0, 0);
}

int32_t ow_packet_submit_software(const uint8_t *p,
                                  const ow_sw_packet_globals *g,
                                  const ow_render_ops *ops)
{
    unsigned kind = p[7] & 0xFDu;
    unsigned i, n;
    uint32_t colour;
    int32_t points[4][2];

    SP(0xF18) = SP(0xF50) = SP(0xE60) = 0;
    ++*g->stamp;
    switch (kind) {
    case 0x40:
    case 0xC0:
    case 0x50:
        sp_colour(g, kind == 0x50 ? 0xFEu : sp_rgb(p, g, ops), 0);
        if (kind == 0xC0)
            return ren_call(ops, 0x4FE084, (int16_t)rm_rd16(p, 8),
                            (int16_t)rm_rd16(p, 10), (int16_t)rm_rd16(p, 12),
                            (int16_t)rm_rd16(p, 14));
        i = kind == 0x50 ? 16 : 12;
        return ren_call(ops, 0x4FDF0C, (int16_t)rm_rd16(p, 8),
                        (int16_t)rm_rd16(p, 10), (int16_t)rm_rd16(p, i),
                        (int16_t)rm_rd16(p, i + 2));

    case 0x90:
    case 0xA0:
    case 0xB0:
        SP(0xF10) = 1000;
        SP(0xF4C) = 0;
        if (kind == 0xB0)
            sp_colour(g, rm_rd16(p, 4), 1);
        n = p[6];
        /* A zero-size list is malformed. Avoid the original closing
         * edge write one slot before the array in that case. */
        if (!n)
            return 0;
        i = kind == 0x90 ? 0x48 : kind == 0xA0 ? 0x78 : 8;
        (void)sp_edges(g, ops, p + i, n);
        if (!SP(0xE60))
            return n;
        if (kind == 0xB0)
            return ren_call(ops, 0x4FBDE4, n, 0, 0, 0);
        if (kind == 0x90)
            return sp_textured(p, g, ops);
        return sp_perspective(p, g, ops);

    case 0x20:
    case 0x28:
        SP(0xF10) = 1000;
        SP(0xF4C) = 0;
        n = kind == 0x28 ? 4 : 3;
        for (i = 0; i < n; ++i) {
            /* Quad winding in the packet is 0, 1, 3, 2. */
            unsigned off = 8 + 4 * (n == 4 && i >= 2 ? 5 - i : i);
            points[i][0] = (int16_t)rm_rd16(p, off) * 32 + 512;
            points[i][1] = (int16_t)rm_rd16(p, off + 2) * 32 + 512;
        }
        (void)sp_edges(g, ops, points, n);
        colour = sp_rgb(p, g, ops);
        sp_colour(g, colour, 1);
        if (!SP(0xE60))
            return (int32_t)colour;
        return ren_call(ops, 0x4FBDE4, colour, 0, 0, 0);

    case 0x24:
    case 0x2C:
    case 0x74:
    case 0x7C:
        SP(0xF10) = 1000;
        SP(0xF4C) = 0;
        return sp_polygon(p, kind, g, ops);

    default:
        return (int32_t)kind;
    }
}
#undef SP

/* 0x4F15B4. All calls use IDirect3DDevice2. A failed state change
 * still advances the cache. Only DrawPrimitive supplies the result. */
static void packet_set_state(uint8_t *display, const ow_d3d_packet_globals *g,
                             int32_t offset, int32_t which, uint32_t value)
{
    if (ren_rd32(g->state, offset) != value) {
        ren_wr32f(g->state, offset, value);
        (void)g->ops->set_render_state(ren_field_ptr(display, 0x28),
                                       which, (int32_t)value);
    }
}

/* 0x4F2163 and 0x4F2514 store both coefficients at float precision
 * before multiplying. The multiply and add have no intermediate store. */
static void packet_uv_axis(uint32_t size, int filtered, int rect,
                           uint32_t a, uint32_t b, float *first, float *last)
{
    double r = 1.0 / (double)size;
    volatile float scale = (float)(filtered ? ((size - 1.0) * r) * r : r);
    volatile float bias = (float)(filtered ? 0.5 * r : 0.0);
    *first = rect ? bias : (float)((double)a * scale + bias);
    *last = (float)((double)b * scale + bias);
}

static void packet_rectangle(ow_tl_vertex *v, const uint8_t *p,
                             const uint8_t *tex, int rect)
{
    int32_t x = lt_rdi16(p, 8), y = lt_rdi16(p, 10);
    uint32_t w = rm_rd16(p, 12), h = rm_rd16(p, 14);
    int filtered = !ren_rd32(tex, 0x2C);
    v[0].x = v[3].x = (float)x;
    v[0].y = v[1].y = (float)y;
    v[1].x = v[2].x = (float)(x + (int32_t)w);
    v[2].y = v[3].y = (float)(y + (int32_t)h);
    packet_uv_axis(ren_rd32(tex, 4), filtered, rect,
                   rect ? 0 : p[16], rect ? w : p[18], &v[0].u, &v[1].u);
    packet_uv_axis(ren_rd32(tex, 8), filtered, rect,
                   rect ? 0 : p[17], rect ? h : p[19], &v[0].v, &v[2].v);
    v[2].u = v[1].u;
    v[3].u = v[0].u;
    v[1].v = v[0].v;
    v[3].v = v[2].v;
}

static void packet_polygon(ow_tl_vertex *v, const uint8_t *p,
                           const uint8_t *tex, uint32_t count)
{
    uint32_t i;
    double du = 0, dv = 0;
    if (tex) {
        du = 1.0 / (double)ren_rd32(tex, 4);
        dv = 1.0 / (double)ren_rd32(tex, 8);
    }
    for (i = 0; i < count; ++i) {
        /* Only the flat quad changes 0,1,2,3 to 0,1,3,2. */
        uint32_t j = !tex && count == 4 && i >= 2 ? 5 - i : i;
        const uint8_t *q = p + 8 + j * (tex ? 8 : 4);
        v[i].x = (float)lt_rdi16(q, 0);
        v[i].y = (float)lt_rdi16(q, 2);
        if (tex) {
            v[i].u = (float)(q[4] * du);
            v[i].v = (float)(q[5] * dv);
        }
    }
}

int32_t ow_packet_submit_d3d(uint8_t *display, const uint8_t *packet,
                             int32_t ecx_in, const ow_d3d_packet_globals *g)
{
    uint32_t kind = packet[7] & 0xFD, flag = packet[7] & 2;
    uint32_t count = 4, primitive = 6, tex_at = 0, i, color;
    const uint8_t *tex = NULL, *slot = NULL;
    int32_t blend;
    ow_tl_vertex v[4];

    switch (kind) {
    case 0x80: tex_at = 8; break;
    case 0x20: count = 3; break;
    case 0x28: break;
    case 0x24: count = 3; tex_at = 0x20; break;
    case 0x2C: tex_at = 0x28; break;
    case 0x74: tex_at = 0x10; break;
    case 0x7C: tex_at = 0x14; break;
    case 0x40:
    case 0xC0: primitive = 3; count = 2; break;
    default: return ecx_in;
    }
    if (kind == 0x80) {
        /* The TL path tests for exactly the opposite Boolean (4F15FB).
         * The other branches clear any nonzero fog cache. */
        uint32_t fog = (packet[4] & 0x40) == 0;
        if (ren_rd32(g->state, 0x28) == !fog)
            packet_set_state(display, g, 0x28, 0x1C, fog);
    } else {
        packet_set_state(display, g, 0x28, 0x1C, 0);
    }
    if (tex_at) {
        uint32_t id = ren_rd32(packet, tex_at) & 0xFFF;
        ren_wr32f(g->state, 0x88, id);
        if (kind != 0x80 || (packet[4] & 1)) {
            slot = g->handles + 24 * id;
            tex = g->textures + 48 * id;
            packet_set_state(display, g, 0x58, 1, ren_rd32(slot, 0));
            (void)ow_d3d_set_texture_filter(display, !ren_rd32(tex, 0x2C),
                        (int32_t *)(void *)(g->state + 4), g->ops);
        }
    }
    if (!tex && primitive != 3)
        packet_set_state(display, g, 0x58, 1, 0);
    if (flag)
        blend = kind == 0x80 ? (int32_t)ren_rd32(packet, 12) : 0;
    else
        blend = tex && ren_rd32(tex, 0x10) && (int32_t)ren_rd32(slot, 4) > 0
              ? 4 : 3;
    (void)ow_d3d_set_blend(display, blend, 0, g->state,
                           (int32_t)ren_rd32(g->state, 0x78), g->ops);
    if (kind == 0x80)
        return g->draw(ren_field_ptr(display, 0x28), 6, 3,
                       packet + 0x14, packet[6], 0);

    color = !flag ? 0xFF000000u : ren_rd32(g->state, 0x78)
          ? 0x64000000u : 0x80000000u;
    color |= ((uint32_t)packet[4] << 16) | ((uint32_t)packet[5] << 8) | packet[6];
    if (primitive == 3)
        packet_set_state(display, g, 0x58, 1, 0);

    /* The game leaves specular and unused UV fields unwritten. */
    memset(v, 0, sizeof(v));
    if (kind == 0x74 || kind == 0x7C)
        packet_rectangle(v, packet, tex, kind == 0x74);
    else
        packet_polygon(v, packet, tex, count);
    for (i = 0; i < count; ++i) {
        v[i].z = 0.1f;
        v[i].rhw = 10.0f;
        v[i].diffuse = color;
    }
    return g->draw(ren_field_ptr(display, 0x28), primitive, 3, v, count, 0);
}

/* batch 109: d3d_release_device (0x4F09AC), with
 * the EAX residue threaded into 0x4D470C. */
int32_t ow_d3d_release_device(uint8_t *obj,
                              const ow_d3d_ops *ops)
{
    ow_cb_args a;
    int32_t eax = (int32_t)(uintptr_t)obj;
    void *p = ren_field_ptr(obj, 0x44);
    if (p != NULL) {
        eax = ops->release(p);
        ren_wr32f(obj, 0x44, 0);
    }
    p = ren_field_ptr(obj, 0x48);
    if (p != NULL) {
        eax = ops->release(p);
        ren_wr32f(obj, 0x48, 0);
    }
    p = ren_field_ptr(obj, 0x2C);
    if (p != NULL) {
        void *dev = ren_field_ptr(obj, 0x28);
        if (dev != NULL)
            eax = ops->delete_viewport(dev, p);
        eax = (int32_t)(uintptr_t)p;
        eax = ops->release(p);
        ren_wr32f(obj, 0x2C, 0);
    }
    memset(&a, 0, sizeof a);
    a.eax = eax;
    (void)ops->call_regs(0x4D470C, &a);
    p = ren_field_ptr(obj, 0x28);
    if (p != NULL) {
        (void)ops->release(p);
        ren_wr32f(obj, 0x28, 0);
    }
    return 0;
}

/* batch 109: ddraw_get_caps (0x4F024C). */
int32_t ow_ddraw_get_caps(uint8_t *obj, uint8_t *out,
                          const ow_d3d_ops *ops)
{
    int32_t r;
    memset(out + 0x16C, 0, 0x16C);
    ren_wr32f(out, 0x16C, 0x16C);
    memset(out + 0x2D8, 0, 0x16C);
    ren_wr32f(out, 0x2D8, 0x16C);
    r = ops->get_caps(ren_field_ptr(obj, 8), out + 0x16C,
                      out + 0x2D8);
    if (r != 0)
        return r;
    ren_wr32f(out, 0x444, (out[0x170] & 1) != 0);
    ren_wr32f(out, 0x448, (out[0x173] & 8) != 0);
    ren_wr32f(out, 0x44C, (out[0x171] & 2) != 0);
    ren_wr32f(out, 0x450, (out[0x174] & 2) != 0);
    return 0;
}

/* batch 110: ddraw_create_surface (0x4EEFC0). */
int32_t ow_ddraw_create_surface(uint8_t *obj, void *out_slot,
                                int32_t width, int32_t height,
                                int32_t caps, int32_t back_buffers,
                                int32_t *counter,
                                const ow_d3d_ops *ops)
{
    uint8_t desc[0x6C];
    int32_t r;
    memset(desc, 0, sizeof desc);
    ren_wr32f(desc, 0x68, (uint32_t)caps);
    ren_wr32f(desc, 0, 0x6C);
    ren_wr32f(desc, 0x14, (uint32_t)back_buffers);
    if (height == 0 && width == 0) {
        ren_wr32f(desc, 4, 1);
    } else {
        ren_wr32f(desc, 0x0C, (uint32_t)width);
        ren_wr32f(desc, 8, (uint32_t)height);
        ren_wr32f(desc, 4, 7);
    }
    if (back_buffers != 0)
        desc[4] = (uint8_t)(desc[4] | 0x20);
    r = ops->create_surface(ren_field_ptr(obj, 8), desc, out_slot);
    if (r == 0)
        *counter += 1;
    return r;
}

/* batch 110: the 0x4EF050 surface release. */
int32_t ow_ddraw_release_surface_4ef050(uint8_t *obj,
                                        int32_t *slot,
                                        int32_t *counter,
                                        const ow_d3d_ops *ops)
{
    int32_t r;
    if (ren_rd32(obj, 8) == 0)
        return 0;
    if (*slot != 0) {
        r = ops->release((void *)(uintptr_t)*slot);
        *counter -= 1;
        *slot = 0;
        return r;
    }
    *slot = 0;
    return 0;
}

/* batch 110: surface_attach_clipper (0x4EF354). */
int32_t ow_surface_attach_clipper(uint8_t *obj, int32_t outer,
                                  int32_t esi_in,
                                  const ow_d3d_ops *ops)
{
    int32_t hr = esi_in;
    if (ren_rd32(obj, 0x20) == 0) {
        void *dd = ren_field_ptr(obj, 8);
        if (dd != NULL) {
            hr = ops->create_clipper(dd, obj + 0x20, outer);
            if (hr != 0) {
                (void)ops->message_res(0xB, hr & 0xFFF);
                return hr;
            }
        }
        hr = ops->clipper_set_hwnd(ren_field_ptr(obj, 0x20),
                                   ren_field_ptr(obj, 0x54));
        if (hr != 0) {
            (void)ops->message_res(0xC, hr & 0xFFF);
            return hr;
        }
    }
    if (ren_rd32(obj, 0x0C) != 0)
        hr = ops->surface_set_clipper(ren_field_ptr(obj, 0x0C),
                                      ren_field_ptr(obj, 0x20));
    return hr;
}

/* batch 110: the 0x4EF3D4 clipper detach. */
int32_t ow_surface_detach_clipper_4ef3d4(uint8_t *obj,
                                         int32_t esi_in,
                                         const ow_d3d_ops *ops)
{
    int32_t hr = esi_in;
    void *surf = ren_field_ptr(obj, 0x0C);
    if (surf != NULL) {
        int32_t dummy = 0;
        hr = ops->surface_get_clipper(surf, &dummy);
        if (hr == 0)
            hr = ops->surface_set_clipper(
                ren_field_ptr(obj, 0x0C), NULL);
    }
    if (ren_rd32(obj, 0x20) != 0) {
        (void)ops->release(ren_field_ptr(obj, 0x20));
        ren_wr32f(obj, 0x20, 0);
    }
    return hr;
}

/* A windowed HAL may reject the system-memory target from 0x4EF2B8.
 * Bind the candidate before swapping surfaces. The flip chain can
 * alias +0x14 to its back buffer and must never take this path. */
static int32_t ren_retry_video_target(uint8_t *obj, int32_t *counter,
                                      const ow_d3d_ops *ops)
{
    int32_t old = (int32_t)ren_rd32(obj, 0x14);
    int32_t target = 0;
    int32_t r = ow_ddraw_create_surface(
        obj, &target, (int32_t)ren_rd32(obj, 0x58),
        (int32_t)ren_rd32(obj, 0x5C), 0x6000, 0, counter, ops);
    if (r != 0)
        return r;
    if (target == 0) {
        /* CreateSurface reported success, so undo its count. */
        *counter -= 1;
        return (int32_t)0x80004005u;
    }
    r = ops->create_device(ren_field_ptr(obj, 0x24), obj + 0x34,
                           (void *)(uintptr_t)(uint32_t)target, obj + 0x28);
    if (r != 0 || ren_rd32(obj, 0x28) == 0) {
        (void)ow_ddraw_release_surface_4ef050(obj, &target, counter, ops);
        return r != 0 ? r : (int32_t)0x80004005u;
    }
    ren_wr32f(obj, 0x14, (uint32_t)target);
    (void)ow_ddraw_release_surface_4ef050(obj, &old, counter, ops);
    return 0;
}

/* Only display_set_mode can establish that the windowed pair was
 * created successfully and supply its matching surface counter. */
static int32_t ren_create_device(uint8_t *obj,
                                 const ow_d3d_create_globals *g,
                                 const ow_d3d_ops *ops,
                                 int32_t *windowed_counter)
{
    ow_cb_args a;
    uint8_t vp[0x2C];
    float f;
    int32_t r;
    r = ops->create_device(ren_field_ptr(obj, 0x24), obj + 0x34,
                           ren_field_ptr(obj, 0x14), obj + 0x28);
    if (r == (int32_t)0x887602EBu && windowed_counter != NULL
        && ren_rd32(obj, 0x28) == 0 && ren_rd32(obj, 8) != 0
        && ren_rd32(obj, 0x14) != 0 && obj[0x74] == 0
        && ren_rd32(obj, 0x14) != ren_rd32(obj, 0x0C)
        && ren_rd32(obj, 0x14) != ren_rd32(obj, 0x10))
        r = ren_retry_video_target(obj, windowed_counter, ops);
    if (r != 0)
        return r;
    if (ren_rd32(obj, 0x28) == 0)
        return (int32_t)0x80004005u;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)obj;
    a.edx = (int32_t)(uintptr_t)g->helper_arg;
    (void)ops->call_regs(0x4F06EC, &a);
    (void)ops->create_viewport(ren_field_ptr(obj, 0x24),
                               obj + 0x2C);
    (void)ops->add_viewport(ren_field_ptr(obj, 0x28),
                            ren_field_ptr(obj, 0x2C));
    memset(vp, 0, sizeof vp);
    ren_wr32f(vp, 0, 0x2C);
    ren_wr32f(vp, 0x0C, ren_rd32(obj, 0x58));
    ren_wr32f(vp, 0x10, ren_rd32(obj, 0x5C));
    f = (float)(int32_t)ren_rd32(obj, 0x58);
    memcpy(vp + 0x1C, &f, 4);
    f = (float)(int32_t)ren_rd32(obj, 0x5C);
    memcpy(vp + 0x20, &f, 4);
    ren_wr32f(vp, 0x28, 0x3F800000u);
    r = ops->set_viewport2(ren_field_ptr(obj, 0x2C), vp);
    if (r != 0)
        return r;
    r = ops->set_current_viewport(ren_field_ptr(obj, 0x28),
                                  ren_field_ptr(obj, 0x2C));
    if (r != 0)
        return r;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)obj;
    (void)ops->call_regs(0x4F0A8C, &a);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)obj;
    return ops->call_regs(0x4F1098, &a);
}

/* batch 110: d3d_create_device (0x4F08DC). */
int32_t ow_d3d_create_device(uint8_t *obj,
                             const ow_d3d_create_globals *g,
                             const ow_d3d_ops *ops)
{
    return ren_create_device(obj, g, ops, NULL);
}

static int32_t ren_va(const ow_d3d_ops *ops, uint32_t va,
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

/* 0x4EEB28 detaches the clipper before releasing the surfaces.
 * +0x10 belongs to the flip chain. +0x14 can be that very buffer.
 * EAX and the test in EDX differ when neither release runs. */
int32_t ow_display_release_surfaces(uint8_t *obj, int32_t edx_in,
                                    int32_t esi_in, uint32_t *count,
                                    const ow_d3d_ops *ops)
{
    int32_t result = ow_surface_detach_clipper_4ef3d4(obj, esi_in, ops);
    void *target = ren_field_ptr(obj, 0x14);
    if (target && target != ren_field_ptr(obj, 0x10)) {
        edx_in = result = ops->release(target);
        --*count;
    }
    if (ren_rd32(obj, 0x0C)) {
        edx_in = result = ops->release(ren_field_ptr(obj, 0x0C));
        --*count;
    }
    if (!edx_in) {
        ren_wr32f(obj, 0x0C, 0);
        ren_wr32f(obj, 0x10, 0);
        ren_wr32f(obj, 0x14, 0);
    }
    return result;
}

/* 0x4EECBC returns the last result, even when an earlier restore
 * failed. Re-read fields after COM calls, as the original does. */
int32_t ow_display_restore(uint8_t *obj, int32_t edx_in,
                           const int32_t *d3d, const ow_d3d_ops *ops)
{
    void *target;
    if (ren_rd32(obj, 0x0C))
        edx_in = ops->surface_restore(ren_field_ptr(obj, 0x0C));
    target = ren_field_ptr(obj, 0x14);
    if (target && target != ren_field_ptr(obj, 0x10))
        edx_in = ops->surface_restore(target);
    if (*d3d)
        return ren_va(ops, 0x4D4024, 0, 0, 0, 0);
    return edx_in;
}

/* 0x4CDF84 chops before FISTP. A masked invalid conversion yields
 * integer indefinite, including when the source is NaN. */
static int32_t view_chop(double value)
{
    if (!(value >= -2147483648.0 && value < 2147483648.0))
        return (int32_t)0x80000000u;
    return (int32_t)value;
}

/* 0x4CC673 and 0x4CC7B3 test five planes. Return the basis
 * responsible for a rejection. Unlike 0x4DE950, the second
 * transformed Z is a register result only, with no range test. */
static const uint8_t *part_reject_basis(const uint8_t *part,
                                        const int32_t *point, uint32_t *edx,
                                        const ow_render_ops *ops)
{
    const uint8_t *node = rm_rdptr(part, 0x160);
    const uint8_t *parent, *basis;
    int32_t edge, v[3];
    int i;
    *edx = (uint32_t)(uintptr_t)point;
    if (node[0] != 1 || (node[0x15] & 4))
        return NULL;
    parent = rm_rdptr(part, 0x14);
    edge = (int32_t)(0u - ren_rd32(node, 0x10));
    for (i = 0; i < 2; ++i) {
        basis = parent + (i ? 0x84 : 0x54);
        (void)ren_call(ops, 0x4C6684, (int32_t)(uintptr_t)basis,
                       (int32_t)(uintptr_t)point, (int32_t)(uintptr_t)v, 0);
        *edx = (uint32_t)v[2];
        if (v[0] < edge || v[1] < edge || (!i && v[2] < edge))
            return basis;
    }
    return NULL;
}

uint64_t ow_render_part_visible(const uint8_t *part, const int32_t *point,
                                const ow_render_ops *ops)
{
    uint32_t edx;
    const uint8_t *reject = part_reject_basis(part, point, &edx, ops);
    return ((uint64_t)edx << 32) | (reject == NULL);
}

/* Bind the first factor to the shared fixed matrix at 0xF8D2E0.
 * The last binding survives the transform. */
static void part_matrix_product(const void *left, const void *right,
                                uint8_t *dest, const ow_render_ops *ops)
{
    (void)ren_call(ops, 0x4C5500, (int32_t)(uintptr_t)left, 0, 0, 0);
    (void)ren_call(ops, 0x4C5AA0, (int32_t)(uintptr_t)right,
                   (int32_t)(uintptr_t)dest, 0, 0);
}

uint64_t ow_render_part_transform(uint8_t *part, uint8_t *out, int32_t force,
                                  const ow_render_ops *ops)
{
    const uint8_t *parent = rm_rdptr(part, 0x14);
    const uint8_t *local = part + 0xB4;
    const uint8_t *reject, *view;
    int32_t point[3], transpose[9];
    uint32_t edx;
    size_t i;
    for (i = 0; i < 3; ++i)
        point[i] = (int32_t)(ren_rd32(parent, 0x18 + i * 4)
                             + ren_rd32(part, 0xEC + i * 4));
    reject = part_reject_basis(part, point, &edx, ops);
    rm_wr16(part, 0x16A, (uint16_t)(reject == NULL));
    if (force)
        rm_wr16(part, 0x16A, 1);
    else if (reject)
        return ((uint64_t)edx << 32) | (uint32_t)(uintptr_t)reject;

    (void)ren_call(ops, 0x4C6610, (int32_t)(uintptr_t)local,
                   (int32_t)(uintptr_t)point, (int32_t)(uintptr_t)(part + 0x18), 0);
    (void)ren_call(ops, 0x4C57DC, (int32_t)(uintptr_t)local,
                   (int32_t)(uintptr_t)transpose, 0, 0);
    part_matrix_product(parent + 0x24, transpose, part + 0x24, ops);
    if (force) {
        part_matrix_product(local, parent + 0x54, part + 0x54, ops);
        part_matrix_product(local, parent + 0x84, part + 0x84, ops);
    }
    (void)ren_call(ops, 0x4C57DC, (int32_t)(uintptr_t)local,
                   (int32_t)(uintptr_t)transpose, 0, 0);
    view = rm_rdptr(parent, 8);
    part_matrix_product(view + 0x3C, transpose, out, ops);
    return ((uint64_t)(uint32_t)(uintptr_t)out << 32) | (uint32_t)(uintptr_t)out;
}

int32_t ow_view_words(uint8_t *out, const uint8_t *modes, int32_t index)
{
    const uint8_t *mode = modes + 0x94 * index;
    uint16_t last;
    rm_wr16(out, 0, rm_rd16(mode, 0x10));
    rm_wr16(out, 2, rm_rd16(mode, 0x14));
    last = rm_rd16(mode, 0x0C);
    rm_wr16(out, 4, rm_rd16(mode, 8));
    rm_wr16(out, 6, last);
    return (int32_t)(uintptr_t)out;
}

/* 0x4D48A8 jumps to 0x4D4DC4. x86 masks the shift, but keeps
 * the original value at 0x52D1E8. FILD reads the result as signed. */
int32_t ow_render_scale(int32_t bits, int32_t *shift, float *scale)
{
    int32_t divisor = (int32_t)(1u << (bits & 31));
    *shift = bits;
    *scale = (float)(1.0 / divisor);
    return divisor;
}

int32_t ow_render_clip_integer(float limit)
{
    return view_chop(limit);
}

int32_t ow_render_option(int32_t value, int32_t *slot)
{
    if ((uint32_t)value <= 3)
        *slot = value;
    return value;
}

/* 0x4EFA68 and 0x4EFA7C. If the caller did not supply a surface
 * in EBX, load display +0x14. Both entries leave that value in EBX. */
uint64_t ow_surface_dc(const uint8_t *display, int32_t arg, uint32_t surface,
                        ow_surface_dc_fn call)
{
    if (!surface)
        surface = ren_rd32(display, 0x14);
    return ((uint64_t)surface << 32)
         | (uint32_t)call((void *)(uintptr_t)surface, arg);
}

/* 0x4D4E18 and 0x4D4E58. The two dword constants at 0x524860
 * and 0x524864 both have bits BDCCCCCD. Preserve the store between
 * the two display queries. */
static void sprite_bounds(uint8_t *state, const ow_render_ops *ops)
{
    int32_t n = ren_call(ops, 0x4E72C8, 0, 0, 0, 0);
    fit_wrflt(state, 0x28, (float)((double)n - (double)0.1f));
    n = ren_call(ops, 0x4E72D4, 0, 0, 0, 0);
    fit_wrflt(state, 0x2C, (float)((double)n - (double)0.1f));
}

int32_t ow_sprite_bounds(uint8_t *renderer, const uint8_t *packet, uint8_t *state,
                         const ow_render_ops *ops)
{
    sprite_bounds(state, ops);
    return ren_call(ops, 0x4D7E70, (int32_t)(uintptr_t)renderer,
                    (int32_t)(uintptr_t)packet, 0, 0);
}

int32_t ow_mesh_bounds(uint8_t *renderer, const uint8_t *meshes, int32_t count,
                       const uint8_t *tex, int32_t arg, uint8_t *state,
                       const ow_render_ops *ops)
{
    sprite_bounds(state, ops);
    return fit_call_s(ops, 0x4D4EA4, (int32_t)(uintptr_t)renderer,
                      (int32_t)(uintptr_t)meshes, count, (int32_t)(uintptr_t)tex,
                      &arg, 1);
}

static void sprite_uv(uint8_t *v, const uint8_t *uv)
{
    fit_wrflt(v, 0x0C, (float)((rm_rd16(uv, 0) << 12) + 2048));
    fit_wrflt(v, 0x10, (float)((rm_rd16(uv, 2) << 12) + 2048));
}

static void sprite_xform(const ow_render_ops *ops, const void *xyz, uint8_t *v)
{
    (void)ren_call(ops, 0x4C6084, (int32_t)(uintptr_t)xyz, (int32_t)(uintptr_t)v, 0, 0);
}

/* 0x4D7E70. Counts 0 and 1 expand a point or segment into a quad.
 * Count 2 clips as a line. Larger counts contain explicit XYZ triples.
 * The depth field at +0x38 doubles as the signed override on bit 6. */
int32_t ow_sprite_submit(uint8_t *renderer, const uint8_t *p, int32_t shift,
                         const ow_render_mesh_globals *g, const ow_render_ops *ops)
{
    static const int32_t plane[5] = { 10, 0, 0, 1, 1 };
    static const int32_t sign[5] = { 1, 1, -1, 1, -1 };
    uint8_t *s = g->state;
    uint32_t fmt = ren_rd32(p, 0x34);
    int32_t count = (fmt >> 16) & 7;
    int32_t bias = (int32_t)(ren_rd32(p, 0x38) << 19) >> 26;
    const uint8_t *uv = p + 0x3C + 4 * ((fmt >> 28) & 7);
    const uint8_t *material = uv + 4 * (p[0] & 0x7F);
    float scale = (float)(1.0 / (int32_t)(1u << (shift & 31)));
    int32_t i, index;
    uint8_t *v, *out;

    ren_wr32f(s, 0xB4, ren_rd32(renderer, 0x8008));
    ren_wr32f(s, 0xBC, 0);
    ren_wr32f(s, 0x84, 0);
    ren_wr32f(s, 0x8C, bias);
    ren_wr32f(s, 0x90, ren_rd32(p, 0x3C) & 0xFFFFFF);
    *g->flags = 16;
    *g->pong = s + 0x11C;
    *g->ping = s + 0xC4;
    ren_wr32f(s, 0x78, p[0x3F] & 2);
    ren_wr32f(s, 0x11C, count);
    fit_wrflt(s, 0x54, scale);
    if (count >= 2) {
        fit_wrflt(s, 0x5C, 0.0f);
        if (count >= 3)
            fit_wrflt(s, 0x70, 32767.0f);
    }
    for (i = 0; i < (count < 2 ? 4 : count); ++i) {
        v = g->pool + 52 * i;
        rm_wrptr(s, 0x120 + i * 4, v);
        fit_wrflt(v, 0x28, 0.1f);
        fit_wrflt(v, 0x2C, *g->clip_range);
        if (count >= 2) {
            int j;
            float depth;
            sprite_xform(ops, p + 4 + i * 12, v);
            for (j = 0; j < 12; j += 4)
                fit_wrflt(v, j, fit_rdflt(v, j) * scale);
            depth = fit_rdflt(v, 8);
            if (count >= 3 && fit_rdflt(s, 0x70) >= depth)
                fit_wrflt(s, 0x70, depth);
            if (!(fit_rdflt(s, 0x5C) >= depth))
                fit_wrflt(s, 0x5C, depth);
            ren_wr32f(s, 0x94, view_chop(fit_rdflt(s, 0x5C)));
        }
        if (count < 2 || (count >= 3 && (p[0] & 0x7F))) {
            sprite_uv(v, uv);
            uv += 4;
        }
    }
    if (!count) {
        sprite_xform(ops, p + 4, g->pool);
        fit_wrflt(s, 0x34, (float)((double)(int32_t)ren_rd32(p, 0x10)
                                  * fit_rdflt(s, 0x18) * scale));
        fit_wrflt(s, 0x74, (float)((double)(int32_t)ren_rd32(p, 0x14)
                                  * fit_rdflt(s, 0x1C) * scale));
        if (!ren_call(ops, 0x4D6E10, 0, 0, 0, 0))
            goto done;
        ren_wr32f(s, 0x94, view_chop(fit_rdflt(s, 0x5C)));
    } else if (count == 1) {
        if (p[0x38] & 1) {
            fit_wrflt(s, 0x34, (float)(int32_t)ren_rd32(p, 0x1C));
            sprite_xform(ops, p + 4, g->pool + 0xD0);
            sprite_xform(ops, p + 0x10, g->pool + 0x104);
        } else {
            uint32_t ends[2][3];
            memcpy(ends[0], p + 4, 12);
            memcpy(ends[1], p + 4, 12);
            ends[0][2] += ren_rd32(p, 0x14);
            ends[1][2] -= ren_rd32(p, 0x14);
            fit_wrflt(s, 0x34, (float)(int32_t)ren_rd32(p, 0x10));
            sprite_xform(ops, ends[0], g->pool + 0xD0);
            sprite_xform(ops, ends[1], g->pool + 0x104);
        }
        if (!ren_call(ops, 0x4D6F40, 0, 0, 0, 0))
            goto done;
        ren_wr32f(s, 0x94, view_chop(fit_rdflt(s, 0x5C)));
        fit_wrflt(s, 0x5C, (float)(fit_rdflt(s, 0x5C) * 10.0));
        fit_wrflt(s, 0x70, (float)(fit_rdflt(s, 0x70) * 0.1));
    }
    if (p[0x38] & 0x40) {
        ren_wr32f(s, 0x84, 1);
        ren_wr32f(s, 0x94, bias);
    }
    if ((int32_t)ren_rd32(s, 0x94) <= 0)
        goto done;
    ren_wr32f(s, 0xC0, (uint8_t)ren_call(ops, 0x4E729C, 0, 0, 0, 0) == 1 ? 31 : 7);
    if (p[0] & 0x7F) {
        /* The texture index follows the UVs actually read. The mode
         * uses the record's declared UV count even on the line path. */
        index = rm_rd16(uv, 0) & 0x1FF;
        rm_wr16(s, 0x170, (uint16_t)index);
        if (ren_rd32(g->textures, index * 48 + 0x10))
            *g->flags |= 8;
        *g->flags |= 1;
        ren_wr32f(s, 0xB8, (rm_rd16(material, 0) >> 12) & 3);
    } else {
        ren_wr32f(s, 0xB8, 3);
    }
    *g->flags |= 0x40;
    rm_wrptr(s, 0x118, g->pool + ren_rd32(s, 0x11C) * 52);
    for (i = 0; i < 5; ++i) {
        out = (i & 1) ? *g->pong : *g->ping;
        (void)fit_call_s(ops, 0x4D5BD4,
                         (int32_t)(uintptr_t)((i & 1) ? *g->ping : *g->pong),
                         (int32_t)(uintptr_t)out, 2, plane[i], &sign[i], 1);
        if ((int32_t)ren_rd32(out, 0) < 1)
            goto done;
    }
    if (count == 2)
        ren_wr32f(*g->ping, 0, 2);
    for (i = 0; i < (int32_t)ren_rd32(*g->ping, 0); ++i)
        (void)ren_call(ops, 0x4C623C, (int32_t)ren_rd32(*g->ping, 4 + 4 * i), 0, 0, 0);
    if (ren_call(ops, 0x4E729C, 0, 0, 0, 0) & 0xFF) {
        (void)ren_call(ops, 0x4D7950, (int32_t)(uintptr_t)renderer, 0, 0, 0);
    } else {
        if ((*g->flags & 16) && ren_rd32(*g->ping, 0) != 2)
            (void)ren_call(ops, 0x4D5E70, 0, 0, 0, 0);
        (void)ren_call(ops, 0x4D638C, (int32_t)(uintptr_t)renderer, 0, 0, 0);
    }
done:
    ren_wr32f(renderer, 0x8008, ren_rd32(s, 0xB4));
    return (int32_t)ren_rd32(s, 0xB4);
}

/* 0x4E07F8. View indices at 0x12D6CE0 select 37-dword records at
 * 0x12D6D7C. x87 retains the initial dimensions, but the mode index
 * is reloaded after each write. Right and bottom use integer origins. */
int32_t ow_view_rect(int32_t index, int32_t *rect, const uint8_t *views)
{
    uint32_t slot = 4u * (uint32_t)index;
    const uint8_t *modes;
    uint32_t mode;
    double width, height;
    if (!rect)
        return index;
    modes = views + 0x9C;
    mode = ren_rd32(views, slot);
    width = (int32_t)ren_rd32(modes, 0x94u * mode);
    height = (int32_t)ren_rd32(modes, 0x94u * mode + 4);
    rect[0] = view_chop(width * fit_rdflt(modes, 0x94u * mode + 0x18));
    mode = ren_rd32(views, slot);
    rect[1] = view_chop(height * fit_rdflt(modes, 0x94u * mode + 0x1C));
    mode = ren_rd32(views, slot);
    rect[2] = view_chop(width * fit_rdflt(modes, 0x94u * mode + 0x20)
                        + rect[0]);
    mode = ren_rd32(views, slot);
    rect[3] = view_chop(height * fit_rdflt(modes, 0x94u * mode + 0x24)
                        + rect[1]);
    return (int32_t)(37u * mode);
}

/* 0x4E1C5C. Only the low byte of each fog component is sampled. */
uint32_t ow_fog_rgb(const uint8_t *fog)
{
    return ((uint32_t)fog[0] << 16) | ((uint32_t)fog[4] << 8) | fog[8];
}

/* 0x4EF5CC. A null destination rectangle fills the whole surface
 * (0x4E750C). DDBLTFX has its fill colour at +0x50 in this ABI. */
int32_t ow_display_fill_rect(const uint8_t *obj, const int32_t *rect,
                             const uint8_t *fog, uint8_t layout,
                             const ow_d3d_ops *ops)
{
    void *target = ren_field_ptr(obj, 0x14);
    uint32_t fx[0x64 / 4];
    if (!target)
        return (int32_t)0x80004005u;
    memset(fx, 0, sizeof fx);
    fx[0] = sizeof fx;
    fx[0x50 / 4] = ow_rgb_to_pixel16(ow_fog_rgb(fog), layout);
    return ops->surface_blt(target, rect, NULL, NULL, 0x01000400, fx);
}

/* 0x4E751C. The fog components at 0x12D6D60 follow the view map. */
int32_t ow_display_fill_view(int32_t index, const uint8_t *obj,
                             const uint8_t *views, uint8_t layout,
                             const ow_d3d_ops *ops)
{
    int32_t rect[4];
    (void)ow_view_rect(index, rect, views);
    return ow_display_fill_rect(obj, rect, views + 0x80, layout, ops);
}

static uint64_t node_pair(uint32_t eax, uint32_t edx)
{
    return ((uint64_t)edx << 32) | eax;
}

/* 0x4DF154. A range only one tick wide still picks its low end
 * without a draw, leaving the high end in EAX and the low in EDX. */
uint64_t ow_node_delay(uint8_t *node, int32_t active, const ow_render_ops *ops)
{
    size_t at = active ? 0x14 : 0x18;
    int32_t low = rm_rd16(node, at);
    int32_t high = rm_rd16(node, at + 2);
    int32_t rem;
    if (high - low <= 1) {
        rm_wr16(node, 6, (uint16_t)low);
        return node_pair(high, low);
    }
    rem = ren_call(ops, 0x4C65D9, 0, 0, 0, 0) % (high + 1 - low);
    low = rm_rd16(node, at) + rem;
    rm_wr16(node, 6, (uint16_t)low);
    return node_pair(low, rem);
}

/* The four switch modes wrap the timer as a word before the unsigned
 * comparison. On a skipped update only AX has replaced part of EAX. */
static int node_due(uint8_t *node, uint16_t ticks, uint32_t *result)
{
    uint16_t elapsed = (uint16_t)(rm_rd16(node, 0xE) + ticks);
    uint16_t limit = rm_rd16(node, 6);
    rm_wr16(node, 0xE, elapsed);
    *result = ((uint32_t)(uintptr_t)node & 0xFFFF0000u) | ticks;
    return elapsed > limit;
}

static uint32_t node_trigger(uint8_t *node, uint16_t ticks,
                             const ow_render_ops *ops, uint32_t result)
{
    uint8_t *child = (uint8_t *)rm_rdptr(node, 0x1C);
    if (child && node[5] == node[0xC])
        return (uint32_t)ow_node_command(child, node[0x13], ticks, ops);
    return result;
}

/* 0x4DEF30. Trigger the link before testing for a return to frame 0. */
int32_t ow_node_cycle(uint8_t *node, uint16_t ticks, const ow_render_ops *ops)
{
    uint32_t result;
    if (!node_due(node, ticks, &result))
        return (int32_t)result;
    if (!node[0xC])
        (void)ow_node_delay(node, 1, ops);
    if (++node[0xC] > node[9])
        node[0xC] = node[8];
    (void)node_trigger(node, ticks, ops, 0);
    result = node[0xC];
    if (!result)
        result = (uint32_t)ow_node_delay(node, 0, ops);
    rm_wr16(node, 0xE, 0);
    return (int32_t)result;
}

/* 0x4DEFB0. Both endpoints can coincide. The upper one wins. */
int32_t ow_node_bounce(uint8_t *node, uint16_t ticks, const ow_render_ops *ops)
{
    uint32_t result;
    if (!node_due(node, ticks, &result))
        return (int32_t)result;
    if (!node[0xC])
        (void)ow_node_delay(node, 1, ops);
    node[0xC] = (uint8_t)(node[0xC] + node[0xD]);
    result = node[0xC];
    if (!result)
        result = (uint32_t)ow_node_delay(node, 0, ops);
    result = (result & ~255u) | node[0xC];
    if (node[0xC] == node[9])
        node[0xD] = 0xFF;
    else if (node[0xC] == node[8])
        node[0xD] = 1;
    result = node_trigger(node, ticks, ops, result);
    rm_wr16(node, 0xE, 0);
    return (int32_t)result;
}

/* 0x4DF040. The unweighted draw excludes the last frame. Consume
 * the draw even for an invalid count, using frame 0 on divisor 0. */
int32_t ow_node_random(uint8_t *node, uint16_t ticks, const ow_render_ops *ops)
{
    uint32_t result;
    int32_t n, draw;
    if (!node_due(node, ticks, &result))
        return (int32_t)result;
    n = (int32_t)node[0xB] - 1;
    draw = ren_call(ops, 0x4C65D9, 0, 0, 0, 0);
    node[0xC] = n > 0 ? (uint8_t)(draw % n) : 0;
    result = (uint32_t)ow_node_delay(node, node[0xC] != 0, ops);
    if (ren_rd32(node, 0x1C))
        result = (result & ~255u) | node[0xC];
    result = node_trigger(node, ticks, ops, result);
    rm_wr16(node, 0xE, 0);
    return (int32_t)result;
}

/* 0x4DF0B4. Frames 1..n have weights n..1. This mode neither
 * updates the delay nor resets the elapsed time after a draw. */
int32_t ow_node_weighted(uint8_t *node, uint16_t ticks, const ow_render_ops *ops)
{
    uint32_t result;
    int32_t n, draw, weight;
    if (!node_due(node, ticks, &result))
        return (int32_t)result;
    n = (int32_t)node[0xB] - 1;
    draw = ren_call(ops, 0x4C65D9, 0, 0, 0, 0);
    result = 0;
    if (n > 0) {
        draw %= n * (n + 1) / 2;
        for (weight = n; weight > 0; --weight) {
            ++result;
            if (draw < weight)
                break;
            draw -= weight;
        }
    }
    node[0xC] = (uint8_t)result;
    return (int32_t)node_trigger(node, ticks, ops, result);
}

/* 0x4DF204. Follow the tail jumps at 0x4DF2A6 and 0x4DF305 in
 * place. Command 1 on type 3 lets the mode handle its own link. */
uint64_t ow_node_command(uint8_t *node, int32_t command, uint16_t ticks,
                         const ow_render_ops *ops)
{
    for (;;) {
        uint32_t addr = (uint32_t)(uintptr_t)node;
        uint32_t result = addr;
        uint8_t *child;
        if (node[0] == 3) {
            if (command == 1) {
                rm_wr16(node, 0xE, (uint16_t)(rm_rd16(node, 6) + 1));
                switch (node[0xA]) {
                case 0: result = ow_node_cycle(node, ticks, ops); break;
                case 1: result = ow_node_bounce(node, ticks, ops); break;
                case 2: result = ow_node_random(node, ticks, ops); break;
                case 3: result = ow_node_weighted(node, ticks, ops); break;
                }
                return node_pair(result, addr);
            }
            if (command == 0 || command == 2) {
                node[0xC] = command ? (uint8_t)(node[0xB] - 1) : 0;
                rm_wr16(node, 0xE, 0);
            }
            child = (uint8_t *)rm_rdptr(node, 0x1C);
            if (!child || node[5] != node[0xC])
                return node_pair(result, addr);
            command = node[0x13];
        } else if (node[0] == 9) {
            if (command == 0) {
                node[7] = 0;
            } else if (command == 2) {
                node[7] = (uint8_t)(node[6] - 1);
                result = (addr & ~255u) | node[7];
            } else if (command == 1) {
                uint8_t next = (uint8_t)(node[7] + 1);
                result = (addr & ~0xFF00u) | ((uint32_t)next << 8);
                node[7] = next < node[6] ? next : 0;
            }
            child = (uint8_t *)rm_rdptr(node, 0xC);
            if (!child || node[9] != node[7])
                return node_pair(result, addr);
            command = node[8];
        } else {
            return node_pair(addr, node[0]);
        }
        node = child;
    }
}

/* 0x4E1444. The two stores interleave with the six stack pushes.
 * The signed upper bound leaves EAX alone for a skipped view. */
int32_t ow_view_setup(int32_t index, const int32_t args[6], uint8_t *modes,
                      const ow_screen_load_ops *ops)
{
    int32_t copy[6];
    uint8_t *mode;
    if (index >= 2)
        return index;
    mode = modes + (int32_t)(0x94u * (uint32_t)index);
    memcpy(copy + 2, args + 2, 4 * sizeof *args);
    ren_wr32f(mode, 0x7C, 0);
    copy[1] = args[1];
    ren_wr32f(mode, 0x80, 0);
    copy[0] = args[0];
    return ops->call_eax_stack6(0x4E1498, index, copy);
}

/* 0x4E409C. Eight individual records at 0x12D7374 are followed
 * by four groups at 0x12D7784. The group rotation advances once
 * per member, but its age advances only once after all eight. */
int32_t ow_part_effects(uint8_t *parts, uint8_t *groups, const ow_render_ops *ops)
{
    int i;
    size_t k, j;
    for (i = 0; i < 8; ++i) {
        uint8_t *p = parts + i * 0x24;
        uint8_t *obj;
        if (!ren_rd32(p, 0x18))
            continue;
        for (k = 0; k < 6; k += 2) {
            obj = (uint8_t *)rm_rdptr(p, 0x14);
            rm_wr16(obj, 0xE4 + k, (uint16_t)(rm_rd16(obj, 0xE4 + k)
                                            + rm_rd16(p, 0xC + k)));
        }
        obj = (uint8_t *)rm_rdptr(p, 0x14);
        (void)ren_call(ops, 0x4C5DB0, (int32_t)(uintptr_t)(obj + 0xE4),
                       (int32_t)(uintptr_t)(obj + 0xB4), (int32_t)(uintptr_t)p, i);
        for (k = 0; k < 12; k += 4) {
            obj = (uint8_t *)rm_rdptr(p, 0x14);
            ren_wr32f(obj, 0xEC + k, ren_rd32(obj, 0xEC + k) + ren_rd32(p, k));
        }
        ren_wr32f(p, 8, ren_rd32(p, 8) - 2u);
        if ((int32_t)ren_rd32(p, 0x1C) > (int32_t)ren_rd32(p, 0x20)) {
            (void)ren_call(ops, 0x4CCA30, (int32_t)ren_rd32(p, 0x14),
                           0, (int32_t)(uintptr_t)p, i);
            ren_wr32f(p, 0x18, 0);
        }
        ren_wr32f(p, 0x1C, ren_rd32(p, 0x1C) + 1u);
    }
    for (i = 0; i < 4; ++i) {
        uint8_t *g = groups + i * 0x2B0;
        if (!ren_rd32(g, 0))
            continue;
        for (j = 0; j < 0x60; j += 12) {
            uint8_t *p = g + j;
            for (k = 0; k < 12; k += 4)
                ren_wr32f(p, 0x70 + k, ren_rd32(p, 0x70 + k)
                                      + ren_rd32(p, 0x10 + k));
            ren_wr32f(p, 0x18, ren_rd32(p, 0x18) - 2u);
            for (k = 0; k < 12; k += 4)
                ren_wr32f(p, 0xD0 + k, ren_rd32(p, 0x70 + k)
                                      + ren_rd32(g, 0x174 + k));
            for (k = 0; k < 6; k += 2)
                rm_wr16(g, 0x138 + k, (uint16_t)(rm_rd16(g, 0x138 + k)
                                               + rm_rd16(g, 0x130 + k)));
            (void)ren_call(ops, 0x4C5DB0, (int32_t)(uintptr_t)(g + 0x138),
                           (int32_t)(uintptr_t)(g + 0x140),
                           (int32_t)(uintptr_t)p, (int32_t)(uintptr_t)g);
            if ((int32_t)ren_rd32(g, 8) > (int32_t)ren_rd32(g, 0xC)) {
                ren_wr32f(g, 4, 0);
                ren_wr32f(g, 0, 0);
            }
        }
        ren_wr32f(g, 8, ren_rd32(g, 8) + 1u);
    }
    return 4;
}

/* 0x4E6E88. Point lights retain both chopped camera coordinates
 * and scaled floats. The sole caller overwrites EAX at 0x47A8A8,
 * so no x87 status word is returned to it. */
void ow_prepare_lights(uint8_t *lights, int32_t *visible, const int32_t *enabled,
                       const float *scale, const ow_render_ops *ops)
{
    int i;
    *visible = 0;
    if (!*enabled)
        return;
    for (i = 0; i < 16; ++i) {
        uint8_t *p = lights + 0x7C * i;
        ren_wr32f(p, 0xC, 1);
        if (ren_rd32(p, 4) != 1 || ren_rd32(p, 8) != 1)
            continue;
        if (p[0] == 1) {
            *visible = 1;
        } else if (p[0] == 0) {
            float x, y, factor;
            volatile float reach;
            size_t k;
            (void)ren_call(ops, 0x4C6084, (int32_t)(uintptr_t)(p + 0x14),
                           (int32_t)(uintptr_t)(p + 0x54), (int32_t)(uintptr_t)p,
                           (int32_t)(uintptr_t)(p + 0x14));
            factor = *scale;
            for (k = 0; k < 12; k += 4) {
                float v = fit_rdflt(p, 0x54 + k);
                ren_wr32f(p, 0x20 + k, (uint32_t)view_chop(v));
                fit_wrflt(p, 0x54 + k, v * factor);
            }
            x = fit_rdflt(p, 0x54);
            y = fit_rdflt(p, 0x58);
            reach = fit_rdflt(p, 0x5C) + fit_rdflt(p, 0x6C);
            if (0.0f > reach || fabs(x) > reach || fabs(y) > reach)
                ren_wr32f(p, 0xC, 0);
            else
                *visible = 1;
        }
    }
}

static uint8_t *collect_next_matrix(uint8_t *state, uint8_t *mat_b)
{
    uint32_t depth = ren_rd32(state, 0x20);
    if ((int32_t)depth < 400)
        ren_wr32f(state, 0x20, ++depth);
    return mat_b + 0x30u * depth;
}

static void collect_root(uint8_t *obj, uint8_t *matrix, const uint8_t *slot,
                         const ow_render_ops *ops)
{
    const uint8_t *src = (const uint8_t *)rm_rdptr(obj, 8) + 0x3C;
    size_t i;
    for (i = 0; i < 0x30; i += 4)
        ren_wr32f(matrix, i, ren_rd32(src, i));
    (void)ren_call(ops, 0x4DDB1C, (int32_t)(uintptr_t)obj,
                   (int32_t)ren_rd32(slot, 0), 0, 0);
}

/* 0x4DF338. State is relative to 0x12D6A00 and control to 0x52D200.
 * The matrix slot advances even for parts rejected by 0x4CC630.
 * The final switch pass also marks unsupported modes as visited. */
uint64_t ow_render_collect(int32_t context, int32_t index, uint8_t *state,
                           uint8_t *control, uint8_t *draws, uint8_t *mat_a,
                           uint8_t *mat_b, const ow_render_ops *ops)
{
    uint8_t *obj, *matrix;
    ow_cb_args a;
    int32_t id, force, code;
    uint32_t i, eax, edx;
    memset(state + 0x1C, 0, 0x24);
    eax = ren_call(ops, 0x4D4E00, context, 0, 0, 0);
    ren_wr32f(control, 0x10, eax);
    obj = (uint8_t *)(uintptr_t)ren_call(ops, 0x4CC834, eax, 0, 0, 0);
    if (ren_rd32(obj, 0x160))
        collect_root(obj, mat_b + 0x30u * ren_rd32(state, 0x20),
                     obj + 0x160, ops);
    for (i = 0x5C; i < 0xAC; i += 4) {
        if (ren_rd32(state, i)) {
            obj = (uint8_t *)(uintptr_t)ren_call(ops, 0x4CC834, 0, 0, 0, 0);
            collect_root(obj, collect_next_matrix(state, mat_b), state + i, ops);
        }
    }
    id = ren_call(ops, 0x4E1AE4, index, 0, 0, 0);
    if (id) {
        obj = (uint8_t *)(uintptr_t)id;
        matrix = collect_next_matrix(state, mat_b);
        (void)ren_call(ops, 0x4CC630, id, (int32_t)(uintptr_t)matrix, 1, id);
        ren_wr32f(state, 0x24, ren_rd32(state, 0x24) + 1u);
        (void)ren_call(ops, 0x4DDB1C, id, (int32_t)ren_rd32(obj, 0x160), 0, id);
    }
    ren_wr32f(control, 0x10, ren_rd32(control, 0x14));
    force = (int32_t)ren_rd32(state, 0x54);
    if (!force)
        ren_wr32f(state, 0x4C, 1);
    id = ren_call(ops, 0x4CC82C, (int32_t)ren_rd32(control, 0x10), force, 0, 0);
    while (id) {
        obj = (uint8_t *)(uintptr_t)id;
        if (ren_rd32(obj, 0xC) && ren_rd32(obj, 0x160)) {
            matrix = collect_next_matrix(state, mat_b);
            force = (int32_t)ren_rd32(state, 0x54);
            (void)ren_call(ops, 0x4CC630, id, (int32_t)(uintptr_t)matrix, force, id);
            if (rm_rd16(obj, 0x16A)) {
                code = (int32_t)ren_rd32(obj, 0x15C);
                ren_wr32f(state, 0x24, ren_rd32(state, 0x24) + 1u);
                if (code > 0)
                    (void)ren_call(ops, 0x4CCB00, id, code, (int32_t)(uintptr_t)(obj + 0x18), id);
                if (rm_rd16(obj, 0x16C) == 101)
                    ren_wr32f(state, 0x40, 8);
                (void)ren_call(ops, 0x4DDB1C, id, (int32_t)ren_rd32(obj, 0x160), 0, id);
                ren_wr32f(state, 0x40, 0);
            }
        }
        id = (int32_t)ren_rd32(obj, 0x164);
    }

    memset(&a, 0, sizeof a);
    a.eax = context;
    a.edx = (int32_t)(uintptr_t)draws;
    a.ebx = (int32_t)ren_rd32(state, 0x1C);
    a.ecx = (int32_t)(uintptr_t)mat_a;
    a.stack[0] = (int32_t)(uintptr_t)mat_b;
    ren_wr32f(state, 0x4C, 0);
    eax = ops->call_regs(0x4D4E58, &a);
    edx = (uint32_t)context; /* 0x4D5BBC through 0x4D4E9F */
    if (ren_rd32(state, 0x240) && (int32_t)ren_rd32(state, 0x23C) > 0) {
        static const uint32_t modes[4] = { 0x4DEF30, 0x4DEFB0, 0x4DF040, 0x4DF0B4 };
        i = 0;
        do {
            obj = (uint8_t *)rm_rdptr(state, 0xAC + 4 * i);
            edx = (uint32_t)(uintptr_t)obj;
            obj[0x10 + ren_rd32(control, 0x20)] = 0;
            if (!obj[0x10 + ren_rd32(state, 0x48)]) {
                if (obj[0xA] < 4)
                    (void)ren_call(ops, modes[obj[0xA]], edx, edx, 4 * i, i);
                edx += ren_rd32(state, 0x48);
                obj[0x10 + ren_rd32(state, 0x48)] = 1;
            }
            eax = ren_rd32(state, 0x23C);
            ++i;
        } while ((int32_t)i < (int32_t)eax);
    }
    return node_pair(eax, edx);
}

/* 0x4EFAEC, also reached via the global display entry 0x4E74C0.
 * The jump tables at 0x4EFAC4 and 0x4EFAD8 both leave ESI intact
 * for mode 2 and for out-of-range modes. On the flip path mode 3
 * discards the intermediate Blt result even on failure. */
int32_t ow_display_present(uint8_t *obj, int32_t esi_in,
                           const int32_t *d3d, const ow_d3d_ops *ops)
{
    const int32_t lost = (int32_t)0x887601C2u;
    const int32_t wait = 0x01000000;
    int32_t result = esi_in;
    void *primary = ren_field_ptr(obj, 0x0C);
    uint8_t mode;
    if (!primary)
        return 0;
    if (ops->surface_is_lost(primary) == lost)
        (void)ow_display_restore(obj, 0, d3d, ops);
    mode = obj[0x74];
    if (mode == 0 || mode == 1 || mode == 3 || mode == 4) {
        if (mode >= 3 && ren_rd32(obj, 0x6C)) {
            if (mode == 3)
                (void)ops->surface_blt(ren_field_ptr(obj, 0x10), NULL,
                          ren_field_ptr(obj, 0x14), NULL, wait, NULL);
            result = ops->surface_flip(ren_field_ptr(obj, 0x0C), NULL, 1);
        } else {
            result = ops->surface_blt(ren_field_ptr(obj, 0x0C),
                         mode == 0 ? obj + 0x78 : NULL,
                         ren_field_ptr(obj, 0x14), NULL, wait, NULL);
        }
    }
    if (result == lost)
        (void)ow_display_restore(obj, 0, d3d, ops);
    return result;
}

/* 0x4E7CCC and 0x4E7CFC test the full 0x4F0A24 result.
 * On the software path EDX stays zero across 0x4F9F98. */
int32_t ow_render_begin_scene(const uint8_t *display,
                              const ow_render_ops *ops)
{
    if (!ow_d3d_is_enabled(ops)) {
        (void)ren_call(ops, 0x4F9F98, 0, 0, 0, 0);
        return 0;
    }
    return ren_call(ops, 0x4F0A58, (int32_t)(uintptr_t)display,
                    0, 0, 0);
}

int32_t ow_render_end_scene(const uint8_t *display,
                            const ow_render_ops *ops)
{
    if (!ow_d3d_is_enabled(ops))
        return 0;
    return ren_call(ops, 0x4F0A7C, (int32_t)(uintptr_t)display,
                    0, 0, 0);
}

/* 0x4C5500 and 0x4C55E8. Both routines load their final pair
 * before storing either element and return the last value. */
int32_t ow_transform_basis(const int32_t *m, int32_t *basis)
{
    int i;
    int32_t a, b;
    for (i = 0; i < 7; ++i)
        basis[i] = m[i];
    a = m[7];
    b = m[8];
    basis[7] = a;
    basis[8] = b;
    return b;
}

int32_t ow_transform_offset(const int32_t *m, int32_t *offset)
{
    int32_t y, z;
    offset[0] = m[9];
    y = m[10];
    z = m[11];
    offset[1] = y;
    offset[2] = z;
    return z;
}

/* 0x4C57DC writes in destination order. Aliased input sees prior
 * writes, so a temporary copy of the whole matrix would differ. */
int32_t ow_transform_transpose(const int32_t *m, int32_t *out)
{
    int i;
    for (i = 0; i < 9; ++i)
        out[i] = m[(i % 3) * 3 + i / 3];
    return (int32_t)(uintptr_t)out;
}

/* 0x4C5554 uses the exact double 1/4096 at 0x5246B4 before
 * rounding to binary32. 0x4C5624 converts without that scale. */
int32_t ow_transform_float_basis(const int32_t *m, float *basis)
{
    int i;
    for (i = 0; i < 9; ++i)
        basis[i] = (float)((double)m[i] * (1.0 / 4096.0));
    return (int32_t)(uintptr_t)m;
}

int32_t ow_transform_float_offset(const int32_t *v, float *offset)
{
    int i;
    for (i = 0; i < 3; ++i)
        offset[i] = (float)v[i];
    return (int32_t)(uintptr_t)v;
}

/* 0x4E1AE4 checks the upper bound with a signed compare. */
int32_t ow_mesh_slot(int32_t index, const int32_t *slots)
{
    return slots[index < 2 ? index : 0];
}

/* 0x4E74A4 folds the 0x4EFABC store into the global wrapper.
 * Data fields are 32-bit even when the caller only uses a bit. */
int32_t ow_display_flip_set(int32_t value, uint8_t *obj)
{
    ren_wr32f(obj, 0x6C, (uint32_t)value);
    return (int32_t)(uintptr_t)obj;
}

/* 0x4D94B0 updates the mode before handing control to DirectDraw
 * or ShowCursor. The old cursor state becomes the return value. */
int32_t ow_display_change(int32_t mode, int32_t *state, uint8_t *obj,
                          const ow_d3d_ops *ops, int32_t (*flip)(void *))
{
    if ((uint32_t)mode > 2u)
        return mode;
    *state = mode;
    (void)ow_display_flip_set(mode != 0, obj);
    if (!mode)
        (void)ow_display_flip_gdi(obj, flip);
    return ow_display_set_cursor_4ef1f0(obj, mode != 1, ops);
}

static float clipplane_dist(const uint8_t *v, int32_t a, int32_t b, int32_t op)
{
    long double x = fit_rdflt(v, (size_t)a * 4);
    long double y = fit_rdflt(v, (size_t)b * 4);
    /* The game spills both plane distances to binary32. */
    volatile float d = (float)(op == 1 ? x - y : x + y);
    return d;
}

static void clipplane_emit(uint8_t *dst, const uint8_t *vertex)
{
    uint32_t n = ren_rd32(dst, 0);
    rm_wrptr(dst, 4 + (size_t)n * 4, vertex);
    ren_wr32f(dst, 0, n + 1);
}

/* 0x4D5C9D. Interpolate from the inside endpoint in either
 * direction. Only the ratio spills before the final float store. */
static void clipplane_cross(uint8_t *dst, uint8_t *state,
                            const float *clip_range, const uint8_t *inside,
                            const uint8_t *outside, float di, float dout)
{
    uint8_t *v = (uint8_t *)rm_rdptr(state, 0x118);
    uint32_t mask;
    size_t at;
    volatile float ratio;
    ren_wr32f(state, 0xBC, 1);
    mask = ren_rd32(state, 0xC0);
    ratio = (float)((long double)di / ((long double)di - dout));
    for (at = 0; mask; at += 4, mask >>= 1) {
        if (mask & 1) {
            long double start = fit_rdflt(inside, at);
            long double end = fit_rdflt(outside, at);
            fit_wrflt(v, at, (float)((end - start) * ratio + start));
        }
    }
    ren_wr32f(v, 0x28, 0x3DCCCCCDu);
    memcpy(v + 0x2C, clip_range, 4);
    clipplane_emit(dst, v);
    rm_wrptr(state, 0x118, v + 0x34);
}

/* 0x4D5BD4. The first edge goes from the last point to the first.
 * Plane points survive but do not create another vertex. */
int32_t ow_clip_plane(const uint8_t *src, uint8_t *dst, int32_t a, int32_t b,
                      int32_t op, uint8_t *state, const float *clip_range)
{
    const uint8_t *prev;
    float dp;
    int32_t n, i;
    ren_wr32f(dst, 0, 0);
    n = (int32_t)ren_rd32(src, 0);
    if (n <= 0)
        return op; /* avoid the original's invalid last-vertex read */
    prev = (const uint8_t *)rm_rdptr(src, (size_t)n * 4);
    dp = clipplane_dist(prev, a, b, op);
    for (i = 0; i < n; ++i) {
        const uint8_t *cur = (const uint8_t *)rm_rdptr(src, 4 + (size_t)i * 4);
        float dc = clipplane_dist(cur, a, b, op);
        if (dp < 0 && !(dc <= 0))
            clipplane_cross(dst, state, clip_range, cur, prev, dc, dp);
        else if (dc < 0 && !(dp <= 0))
            clipplane_cross(dst, state, clip_range, prev, cur, dp, dc);
        if (!(dc < 0))
            clipplane_emit(dst, cur);
        if (n == 2) {
            if (!(dp < 0))
                clipplane_emit(dst, prev);
            return 0; /* line path leaves unused x87 status bits in AX */
        }
        prev = cur;
        dp = dc;
    }
    return (int32_t)(uintptr_t)(src + (size_t)n * 4);
}

/* 0x4E72C8 and 0x4E72D4 supply the global display to the four-byte
 * getters 0x4F03D8 and 0x4F03D4 respectively. */
int32_t ow_display_width(const uint8_t *obj)
{
    return (int32_t)ren_rd32(obj, 0x58);
}

int32_t ow_display_height(const uint8_t *obj)
{
    return (int32_t)ren_rd32(obj, 0x5C);
}

/* 0x4E7B10 tail-calls 0x4EEFA4 before the movie device opens. */
int32_t ow_display_flip_gdi(const uint8_t *obj, int32_t (*flip)(void *))
{
    void *dd = ren_field_ptr(obj, 8);
    return dd ? flip(dd) : 0;
}

/* 0x4F9914 and 0x4F9E64 are called only by 0x4F9B24. The first
 * writes *outside* the span, with the right limit at the lower
 * address. The second marks the inclusive interior. */
static void sw_view_spans(uint8_t *v)
{
    uint32_t left = ren_rd32(v, 0x10), right = ren_rd32(v, 0x14);
    unsigned row;
    for (row = 0; row < OW_SW_ROWS; ++row) {
        ren_wr32f(v, 0x48 + row * 16, left + row * OW_SW_COLS - 1);
        ren_wr32f(v, 0x44 + row * 16, right + row * OW_SW_COLS + 1);
    }
}

static int32_t sw_view_flags(uint8_t *v)
{
    int32_t top = (int32_t)ren_rd32(v, 8), bottom = (int32_t)ren_rd32(v, 12);
    int32_t left = (int32_t)ren_rd32(v, 16), right = (int32_t)ren_rd32(v, 20);
    int32_t y, x;
    uint8_t *p = v + 0x454;
    for (y = 0; y < OW_SW_ROWS; ++y)
        for (x = 0; x < OW_SW_COLS; ++x)
            *p++ = y >= top && y <= bottom && x >= left && x <= right;
    return OW_SW_COLS;
}

static uint32_t sw_tile_index(int32_t value)
{
    /* SHL 5, SAR 8, then add the two-tile border. */
    return (uint32_t)(((int32_t)((uint32_t)value << 5) >> 8) + 2);
}

static int32_t sw_view_fill(uint8_t *v, int32_t width, int32_t height,
                            int32_t left, int32_t right,
                            int32_t top, int32_t bottom)
{
    uint32_t x0 = sw_tile_index(left), x1 = sw_tile_index(right);
    uint32_t y0 = sw_tile_index(top), y1 = sw_tile_index(bottom);
    ren_wr32f(v, 0, (uint32_t)width);
    ren_wr32f(v, 4, (uint32_t)height);
    ren_wr32f(v, 8, y0);
    ren_wr32f(v, 12, y1);
    ren_wr32f(v, 16, x0);
    ren_wr32f(v, 20, x1);
    ren_wr32f(v, 24, x1 - x0 + 1);
    ren_wr32f(v, 28, y0 * OW_SW_COLS + x0);
    ren_wr32f(v, 32, y1 * OW_SW_COLS + x1);
    ren_wr32f(v, 0x24, (uint32_t)left);
    ren_wr32f(v, 0x28, (uint32_t)right);
    ren_wr32f(v, 0x2C, (uint32_t)top);
    ren_wr32f(v, 0x30, (uint32_t)bottom);
    ren_wr32f(v, 0x34, ((uint32_t)left << 5) + 512);
    ren_wr32f(v, 0x38, ((uint32_t)right << 5) + 512);
    ren_wr32f(v, 0x3C, ((uint32_t)top << 5) + 512);
    ren_wr32f(v, 0x40, ((uint32_t)bottom << 5) + 512);
    sw_view_spans(v);
    return sw_view_flags(v);
}

/* 0x4F9B24 sets the requested clip and always rebuilds slot 2.
 * The full record includes width and height as its high edges. */
int32_t ow_sw_view_setup(uint8_t *views, uint32_t index, int32_t width,
                         int32_t height, int32_t left, int32_t right,
                         int32_t top, int32_t bottom)
{
    if (index > 2)
        return 0;
    (void)sw_view_fill(views + index * OW_SW_VIEW, width, height,
                       left, right, top, bottom);
    return sw_view_fill(views + 2 * OW_SW_VIEW, width, height,
                        0, width, 0, height);
}

/* 0x4F9D30. Each pointer includes a second index displacement. */
int32_t ow_sw_view_select(uint32_t index, uint32_t base,
                          uint32_t *current, uint32_t *row_and_flag)
{
    uint32_t view = base + index * OW_SW_VIEW;
    current[0] = index;                     /* 0x13FAF58 */
    current[1] = view;
    row_and_flag[0] = view + 0x44 + index * 16; /* 0x13FAE2C */
    row_and_flag[1] = view + 0x454 + index;
    return (int32_t)(index * 16);
}

/* 0x4F98EC. Initialize three fields across the entire padded grid. */
int32_t ow_sw_tiles_init(uint8_t *tiles)
{
    unsigned i;
    for (i = 0; i < OW_SW_COUNT; ++i, tiles += OW_SW_TILE) {
        ren_wr32f(tiles, 0x14, ~0u);
        ren_wr32f(tiles, 0x20, ~0u);
        ren_wr32f(tiles, 0x10, ~0u);
    }
    return OW_SW_COUNT * OW_SW_TILE;
}

/* 0x4F9EB0. The byte offsets for the 80 by 60 interior use the
 * original lock pitch. Several later strides instead use its
 * signed, truncated half. steps starts at 0x13FADE8. */
int32_t ow_sw_tiles_pitch(int32_t pitch, uint8_t *tiles, uint8_t *steps)
{
    uint32_t half = (uint32_t)(pitch / 2);
    unsigned x, y;
    for (y = 0; y < 60; ++y) {
        uint8_t *p = tiles + ((y + 2) * OW_SW_COLS + 2) * OW_SW_TILE;
        for (x = 0; x < 80; ++x, p += OW_SW_TILE)
            ren_wr32f(p, 0x24, y * 8u * (uint32_t)pitch + x * 16u);
    }
    ren_wr32f(steps, 0x5C, half);
    ren_wr32f(steps, 0x68, half * 2);
    ren_wr32f(steps, 0x54, half * 2 - 16);
    ren_wr32f(steps, 0x4C, (uint32_t)(pitch / 4));
    ren_wr32f(steps, 0, (uint32_t)(pitch / 8));
    ren_wr32f(steps, 0x18, half - 8);
    ren_wr32f(steps, 0x64, half * 4);
    ren_wr32f(steps, 0x60, half * 8);
    return (int32_t)(half * 8);
}

/* 0x4F97D4. Two dwords represent the 8 rows of each 8x8 tile.
 * The right edge keeps low bits per byte (0x52D430), the bottom
 * keeps low bytes (0x52D438/0x52D458). Zero remainder keeps all. */
int32_t ow_sw_tiles_begin(const uint8_t *view, uint8_t *tiles)
{
    int32_t width = (int32_t)ren_rd32(view, 0);
    int32_t height = (int32_t)ren_rd32(view, 4);
    uint32_t start = ren_rd32(view, 28);
    unsigned cols = view[24], rows = (uint8_t)(view[12] - view[8] + 1);
    unsigned rx = (uint32_t)width & 7, ry = (uint32_t)height & 7;
    uint32_t right = rx ? ((1u << rx) - 1) * 0x01010101u : ~0u;
    uint32_t lo = ry && ry < 4 ? (1u << (ry * 8)) - 1 : ~0u;
    uint32_t hi = ry > 4 ? (1u << ((ry - 4) * 8)) - 1 : 0;
    unsigned x, y;
    uint8_t *p;
    uint32_t last = (lo & ~0xFF00u) | ((uint32_t)view[8] << 8);

    /* Reject out-of-grid writes and negative mask indices. */
    if (width < 0 || height < 0 || start >= OW_SW_COUNT ||
        (!cols && !start) || cols > OW_SW_COLS || rows > OW_SW_ROWS ||
        (rows && start + (rows - 1) * OW_SW_COLS + cols > OW_SW_COUNT) ||
        (!rows && ry && start < OW_SW_COLS))
        return 0;
    for (y = 0; y < rows; ++y) {
        p = tiles + start * OW_SW_TILE;
        for (x = 0; x < cols; ++x, p += OW_SW_TILE) {
            ren_wr32f(p, 12, ~0u);
            ren_wr32f(p, 0x28, 0);
            ren_wr32f(p, 0x2C, 0);
            ren_wr32f(p, 8, ~0u);
        }
        p -= OW_SW_TILE;
        ren_wr32f(p, 8, ren_rd32(p, 8) & right);
        ren_wr32f(p, 12, ren_rd32(p, 12) & right);
        last = (uint32_t)(uintptr_t)p;
        start += OW_SW_COLS;
    }
    if (ry) {
        p = tiles + (start - OW_SW_COLS) * OW_SW_TILE;
        for (x = 0; x < cols; ++x, p += OW_SW_TILE) {
            ren_wr32f(p, 12, ren_rd32(p, 12) & hi);
            ren_wr32f(p, 8, ren_rd32(p, 8) & lo);
        }
        last |= 0xFFu; /* final DEC AL */
    }
    return (int32_t)last;
}

/* 0x4F9F7C */
int32_t ow_sw_target_set(int32_t target, int32_t *slot)
{
    *slot = target;
    return target;
}

/* 0x4F9F98 compares AL to exactly one. The word at 0x13FAF6C
 * is visible to 0x4F97D4. The final NOT at 0x4F9FBA leaves
 * the helper's EAX intact for direct callers. */
int32_t ow_sw_begin_scene(uint16_t *mask, uint32_t *toggle,
                          const ow_render_ops *ops)
{
    int32_t r = ren_call(ops, 0x4E7C28, 0, 0, 0, 0);
    *mask = (uint8_t)r == 1 ? 0xF7DEu : 0x7BDEu;
    r = ren_call(ops, 0x4F97D4, r, 0, 0, 0);
    *toggle = ~*toggle; /* 0x52D404 */
    return r;
}

/* 0x4F0A58 sets the second material's handle (0x4F1098),
 * then reloads the device even if SetLightState failed. */
int32_t ow_d3d_begin_scene(const uint8_t *obj,
                           const ow_scene_ops *ops)
{
    (void)ops->set_light_state(ren_field_ptr(obj, 0x28), 1,
                                (int32_t)ren_rd32(obj, 0x4C));
    return ops->begin_scene(ren_field_ptr(obj, 0x28));
}

/* 0x4F0A7C returns EndScene's HRESULT verbatim. */
int32_t ow_d3d_end_scene(const uint8_t *obj,
                         const ow_scene_ops *ops)
{
    return ops->end_scene(ren_field_ptr(obj, 0x28));
}

/* batch 111: display_set_mode (0x4EED54). */
int32_t ow_display_set_mode(uint8_t *obj, int32_t edx_in,
                            int32_t ebx_in, int32_t ecx_in,
                            const ow_set_mode_globals *g,
                            const ow_d3d_ops *ops)
{
    ow_insert_disc_globals disc;
    ow_sound_ops sops;
    int32_t found = -1;
    int32_t edi = 0;
    int32_t eax;
    int32_t i;
    int32_t count = *g->mode_count;
    disc.armed = g->disc_armed;
    disc.jmp_buf = g->disc_jmp;
    sops.call_regs = ops->call_regs;
    (void)ren_va(ops, 0x4E7640, 0, 0, 0, 0);
    if (*g->d3d_flag != 0)
        (void)ow_d3d_release_device(obj, ops);
    (void)ren_va(ops, 0x4EEB28, (int32_t)(uintptr_t)obj, 0, 0, 0);
    if (count > 0) {
        for (i = 0; i < count; i++) {
            if (g->mode_table[i * 3] == edx_in &&
                g->mode_table[i * 3 + 1] == ebx_in &&
                g->mode_table[i * 3 + 2] == ecx_in) {
                found = i;
                break;
            }
        }
    }
    ren_wr32f(obj, 0, (uint32_t)found);
    ren_wr32f(obj, 0x64, (uint32_t)ecx_in);
    ren_wr32f(obj, 0x58, (uint32_t)edx_in);
    ren_wr32f(obj, 0x5C, (uint32_t)ebx_in);
    ren_wr32f(obj, 0x80, ren_rd32(obj, 0x78) + ren_rd32(obj, 0x58));
    ren_wr32f(obj, 0x84, ren_rd32(obj, 0x7C) + ren_rd32(obj, 0x5C));
    if (ren_rd32(obj, 0x70) != 0) {
        edi = ren_va(ops, 0x4EF420, (int32_t)(uintptr_t)obj,
                     0, 0, 0);
        if (edi == 0) {
            int32_t r = ren_va(ops, 0x4D94F8, 0, 0, 0, 0);
            if (r == 0) {
                if (ren_rd32(obj, 0x90) != 1) {
                    ren_wr32f(obj, 0x90, 1);
                    (void)ops->show_cursor(1);
                }
            } else if (ren_rd32(obj, 0x90) != 0) {
                ren_wr32f(obj, 0x90, (uint32_t)edi);
                (void)ops->show_cursor(edi);
            }
        }
        goto tail;
    }
    {
        void *hwnd = ren_field_ptr(obj, 0x54);
        int32_t style = ops->get_window_long(hwnd, -16);
        style = (style & 0x7F35FFFF) | 0x00CA0000;
        eax = ops->set_window_long(hwnd, -16, style);
        if (ren_rd32(obj, 8) != 0) {
            if (*g->coop_cache == 8) {
                eax = 0;
            } else {
                *g->coop_cache = 8;
                eax = ops->set_cooperative_level(
                    ren_field_ptr(obj, 8), hwnd, 8);
            }
        }
        if (eax != 0) {
            (void)ops->message_res(9, eax & 0xFFF);
            (void)ow_insert_disc_4d9980(eax, &disc, &sops);
        }
        (void)ren_va(ops, 0x4EEB28, (int32_t)(uintptr_t)obj,
                     0, 0, 0);
        if (ren_rd32(obj, 8) != 0)
            (void)ops->restore_display_mode(
                ren_field_ptr(obj, 8));
        edi = ren_va(ops, 0x4EF2B8, (int32_t)(uintptr_t)obj,
                     0, 0, 0);
        /* CreateClipper requires a null COM aggregation pointer. */
        (void)ow_surface_attach_clipper(obj, 0, 0, ops);
    }
tail:
    {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)obj;
        a.edx = (int32_t)ren_rd32(obj, 0x78);
        a.ebx = (int32_t)ren_rd32(obj, 0x7C);
        a.ecx = (int32_t)ren_rd32(obj, 0x58);
        a.stack[0] = (int32_t)ren_rd32(obj, 0x5C);
        eax = ops->call_regs(0x4F0458, &a);
    }
    (void)ren_va(ops, 0x4E7C30, eax, 0, 0, 0);
    (void)ren_va(ops, 0x4E7640, 0, 0, 0, 0);
    if (edi == 0) {
        (void)ren_va(ops, 0x4E1024, (int32_t)ren_rd32(obj, 0x58),
                     (int32_t)ren_rd32(obj, 0x5C), 0, 0);
        (void)ren_va(ops, 0x4E1170, 0, 0, 0, 0);
    }
    if (*g->d3d_flag != 0) {
        int32_t *counter = edi == 0 && ren_rd32(obj, 0x70) == 0
            ? g->surf_counter : NULL;
        int32_t r = ren_create_device(obj, g->create_g, ops, counter);
        if (r != 0)
            return r;
        edi = ren_va(ops, 0x4D4024, 0, 0, 0, 0);
        if (edi != 0)
            return edi;
    }
    {
        /* the GOG build NOPs the [obj+0x70] branch test:
         * 0x4F0350 runs unconditionally with a stack
         * pointer to the local frame */
        int32_t dummy = 0;
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)obj;
        a.stack[0] = (int32_t)(uintptr_t)&dummy;
        (void)ops->call_regs(0x4F0350, &a);
    }
    return edi;
}

static void ren_fatal_disc(const ow_display_globals *g,
                           const ow_d3d_ops *ops, int32_t eax)
{
    ow_insert_disc_globals disc;
    ow_sound_ops sops;
    disc.armed = g->disc_armed;
    disc.jmp_buf = g->disc_jmp;
    sops.call_regs = ops->call_regs;
    (void)ow_insert_disc_4d9980(eax, &disc, &sops);
}

/* batch 112: display_create_flip_chain (0x4EF08C). */
int32_t ow_display_create_flip_chain(uint8_t *obj,
                                     const ow_display_globals *g,
                                     const ow_d3d_ops *ops)
{
    uint8_t desc[0x6C];
    int32_t caps_word = 4;
    int32_t hr;
    int32_t base = *g->d3d_flag != 0 ? 0x2000 : 0;
    if (*g->flag_1354028 != 0 || *g->flag_1355ba4 != 0) {
        hr = (int32_t)0x80004005;
    } else {
        hr = ow_ddraw_create_surface(obj, obj + 0x0C, 0, 0,
                                     base | 0x4218, 2,
                                     g->surf_counter, ops);
    }
    if (hr != 0) {
        hr = ow_ddraw_create_surface(obj, obj + 0x0C, 0, 0,
                                     base | 0x4218, 1,
                                     g->surf_counter, ops);
        if (hr != 0) {
            hr = ow_ddraw_create_surface(obj, obj + 0x0C, 0, 0,
                                         base | 0x218, 1,
                                         g->surf_counter, ops);
            if (hr != 0) {
                (void)ren_va(ops, 0x4EEB28,
                             (int32_t)(uintptr_t)obj, 0, 0, 0);
                (void)ops->message_res(8, hr & 0xFFF);
                ren_fatal_disc(g, ops, hr);
            }
        }
    }
    hr = ops->get_attached_surface(ren_field_ptr(obj, 0x0C),
                                   &caps_word, obj + 0x10);
    if (hr != 0) {
        (void)ren_va(ops, 0x4EEB28, (int32_t)(uintptr_t)obj,
                     0, 0, 0);
        (void)ops->message_res(6, hr & 0xFFF);
        ren_fatal_disc(g, ops, hr);
    }
    ren_wr32f(obj, 0x14, ren_rd32(obj, 0x10));
    obj[0x74] = 4;
    memset(desc, 0, sizeof desc);
    (void)ops->get_surface_desc(ren_field_ptr(obj, 0x10), desc);
    if ((desc[1] & 0x40) != 0 && *g->flag_1354020 != 0) {
        if (ow_ddraw_create_surface(
                obj, obj + 0x14,
                (int32_t)ren_rd32(obj, 0x58),
                (int32_t)ren_rd32(obj, 0x5C), 0x800, 0,
                g->surf_counter, ops) == 0)
            obj[0x74] = 3;
    }
    return 0;
}

/* batch 112: display_set_fullscreen (0x4EF420). */
int32_t ow_display_set_fullscreen(uint8_t *obj,
                                  const ow_display_globals *g,
                                  const ow_d3d_ops *ops)
{
    void *hwnd = ren_field_ptr(obj, 0x54);
    void *dd;
    int32_t hr;
    int32_t r;
    ren_wr32f(obj, 0x70, 1);
    (void)ren_va(ops, 0x4EEB28, (int32_t)(uintptr_t)obj, 0, 0, 0);
    hr = ops->get_window_long(hwnd, -16);
    hr = (hr & 0x7F35FFFF) | (int32_t)0x80000000;
    (void)ops->set_window_long(hwnd, -16, hr);
    dd = ren_field_ptr(obj, 8);
    if (dd == NULL || *g->coop_cache == 0x13) {
        hr = 0;
    } else {
        *g->coop_cache = 0x13;
        hr = ops->set_cooperative_level(dd, hwnd, 0x13);
    }
    if (hr != 0 && hr != (int32_t)0x8876023B) {
        (void)ops->message_res(9, hr & 0xFFF);
        ren_fatal_disc(g, ops, hr);
    }
    hr = ops->set_display_mode(ren_field_ptr(obj, 8),
                               (int32_t)ren_rd32(obj, 0x58),
                               (int32_t)ren_rd32(obj, 0x5C),
                               (int32_t)ren_rd32(obj, 0x64));
    if (hr != 0) {
        (void)ops->message_res3(5, (int32_t)ren_rd32(obj, 0x58),
                                (int32_t)ren_rd32(obj, 0x5C),
                                (int32_t)ren_rd32(obj, 0x64));
        ren_fatal_disc(g, ops, hr);
    }
    if (*g->d3d_flag != 0 || ren_rd32(obj, 0x6C) != 0)
        r = ow_display_create_flip_chain(obj, g, ops);
    else
        r = ow_display_surface_pair_4ef2b8(obj, g, ops);
    (void)ow_surface_attach_clipper(
        obj, r, (int32_t)ren_rd32(obj, 8), ops);
    return r;
}

/* batch 112: the 0x4EF210 windowed twin. */
int32_t ow_display_set_windowed_4ef210(uint8_t *obj,
                                       const ow_display_globals *g,
                                       const ow_d3d_ops *ops)
{
    void *hwnd = ren_field_ptr(obj, 0x54);
    void *dd;
    int32_t hr = ops->get_window_long(hwnd, -16);
    int32_t r;
    ren_wr32f(obj, 0x70, 0);
    hr = (hr & 0x7F35FFFF) | 0x00CA0000;
    hr = ops->set_window_long(hwnd, -16, hr);
    dd = ren_field_ptr(obj, 8);
    if (dd == NULL || *g->coop_cache == 8) {
        hr = 0;
    } else {
        *g->coop_cache = 8;
        hr = ops->set_cooperative_level(dd, hwnd, 8);
    }
    if (hr != 0) {
        (void)ops->message_res(9, hr & 0xFFF);
        ren_fatal_disc(g, ops, hr);
    }
    (void)ren_va(ops, 0x4EEB28, (int32_t)(uintptr_t)obj, 0, 0, 0);
    if (ren_rd32(obj, 8) != 0)
        (void)ops->restore_display_mode(ren_field_ptr(obj, 8));
    r = ow_display_surface_pair_4ef2b8(obj, g, ops);
    (void)ow_surface_attach_clipper(
        obj, r, (int32_t)ren_rd32(obj, 8), ops);
    return r;
}

/* batch 112: the 0x4EF2B8 windowed surface pair. */
int32_t ow_display_surface_pair_4ef2b8(uint8_t *obj,
                                       const ow_display_globals *g,
                                       const ow_d3d_ops *ops)
{
    int32_t base = *g->d3d_flag != 0 ? 0x2000 : 0;
    int32_t hr = ow_ddraw_create_surface(obj, obj + 0x0C, 0, 0,
                                         base | 0x200, 0,
                                         g->surf_counter, ops);
    if (hr != 0) {
        (void)ops->message_res(7, hr & 0xFFF);
        ren_fatal_disc(g, ops, hr);
    }
    hr = ow_ddraw_create_surface(
        obj, obj + 0x14, (int32_t)ren_rd32(obj, 0x58),
        (int32_t)ren_rd32(obj, 0x5C), base | 0x800, 0,
        g->surf_counter, ops);
    if (hr != 0) {
        (void)ops->message_res(0xA, hr & 0xFFF);
        ren_fatal_disc(g, ops, hr);
    }
    obj[0x74] = (uint8_t)(ren_rd32(obj, 0x70) != 0);
    return hr;
}

/* batch 112: the 0x4EF1F0 ShowCursor gate. */
int32_t ow_display_set_cursor_4ef1f0(uint8_t *obj, int32_t value,
                                     const ow_d3d_ops *ops)
{
    int32_t old = (int32_t)ren_rd32(obj, 0x90);
    if (old != value) {
        ren_wr32f(obj, 0x90, (uint32_t)value);
        (void)ops->show_cursor(value);
    }
    return old;
}

/* batch 113: d3d_viewport_setup (0x4F1098). */
int32_t ow_d3d_viewport_setup(uint8_t *obj,
                              const double *byte_scale,
                              const ow_d3d_ops *ops)
{
    uint8_t mat[0x50];
    int32_t handle = 0;
    int32_t hr;
    int32_t colour;
    hr = ops->create_material(ren_field_ptr(obj, 0x24),
                              obj + 0x44);
    if (hr != 0)
        return hr;
    colour = ren_va(ops, 0x4E1C5C, 0, 0, 0, 0);
    (void)ow_d3d_set_background_colour_4f11a0(
        obj, (colour >> 16) & 0xFF, (colour >> 8) & 0xFF,
        colour & 0xFF, byte_scale, ops);
    (void)ops->material_get_handle(ren_field_ptr(obj, 0x44),
                                   ren_field_ptr(obj, 0x28),
                                   &handle);
    (void)ops->viewport_set_background(
        ren_field_ptr(obj, 0x2C), handle);
    hr = ops->create_material(ren_field_ptr(obj, 0x24),
                              obj + 0x48);
    if (hr != 0)
        return hr;
    memset(mat, 0, sizeof mat);
    ren_wr32f(mat, 0, 0x50);
    ren_wr32f(mat, 4, 0x3F800000u);
    ren_wr32f(mat, 8, 0x3F800000u);
    ren_wr32f(mat, 0x0C, 0x3F800000u);
    ren_wr32f(mat, 0x14, 0x3F800000u);
    ren_wr32f(mat, 0x18, 0x3F800000u);
    ren_wr32f(mat, 0x1C, 0x3F800000u);
    ren_wr32f(mat, 0x4C, 0x10);
    (void)ops->material_set(ren_field_ptr(obj, 0x48), mat);
    handle = 0;
    (void)ops->material_get_handle(ren_field_ptr(obj, 0x48),
                                   ren_field_ptr(obj, 0x28),
                                   &handle);
    ren_wr32f(obj, 0x4C, (uint32_t)handle);
    return 0;
}

/* batch 114: the 0x4F11A0 background-colour setter. */
int32_t ow_d3d_set_background_colour_4f11a0(
    uint8_t *obj, int32_t red, int32_t green, int32_t blue,
    const double *byte_scale, const ow_d3d_ops *ops)
{
    uint8_t mat[0x50];
    float f;
    if (ren_rd32(obj, 0x44) == 0)
        return (int32_t)0x80004005;
    if (ren_rd32(obj, 0x2C) == 0)
        return 0;
    memset(mat, 0, sizeof mat);
    ren_wr32f(mat, 0, 0x50);
    f = (float)((double)(red & 0xFF) * *byte_scale);
    memcpy(mat + 4, &f, 4);
    f = (float)((double)(green & 0xFF) * *byte_scale);
    memcpy(mat + 8, &f, 4);
    f = (float)((double)(blue & 0xFF) * *byte_scale);
    memcpy(mat + 0x0C, &f, 4);
    ren_wr32f(mat, 0x4C, 1);
    return ops->material_set(ren_field_ptr(obj, 0x44), mat);
}

/* batch 118: d3d_query (0x4F05B8). */
int32_t ow_d3d_query(uint8_t *obj, uint8_t *state,
                     const void *iid, const ow_d3d_ops *ops)
{
    uint8_t fog[12];
    ow_cb_args a;
    memset(state, 0, 0x5C);
    ren_wr32f(state, 0x14, 1);
    ren_wr32f(state, 0x28, 1);
    ren_wr32f(state, 0x0C, 0);
    ren_wr32f(state, 0x10, 0);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)(fog + 8);
    a.edx = (int32_t)(uintptr_t)fog;
    a.ebx = (int32_t)(uintptr_t)(fog + 4);
    a.ecx = (int32_t)(uintptr_t)(obj + 0x24);
    (void)ops->call_regs(0x4E7E84, &a);
    ren_wr32f(state, 0x3C, 3);
    ren_wr32f(state, 0x44, 1);
    ren_wr32f(state, 0x18, 1);
    ren_wr32f(state, 0x1C, 0);
    ren_wr32f(state, 0x04, 1);
    ren_wr32f(state, 0x2C, fog[8]);
    ren_wr32f(state, 0x48, 0x64);
    ren_wr32f(state, 0x20, 4);
    ren_wr32f(state, 0x40, 0x3B79096Cu);
    ren_wr32f(obj, 0x24, 0);
    ren_wr32f(obj, 0x28, 0);
    ren_wr32f(obj, 0x2C, 0);
    ren_wr32f(obj, 0x30, 0);
    return ops->query_interface(ren_field_ptr(obj, 8), iid,
                                 obj + 0x24);
}

/* batch 118: the 0x4F06AC release-all. */
int32_t ow_d3d_release_all_4f06ac(uint8_t *obj,
                                  const ow_d3d_ops *ops)
{
    if (ren_rd32(obj, 8) != 0) {
        (void)ow_d3d_release_device(obj, ops);
        if (ren_rd32(obj, 0x30) != 0) {
            (void)ops->release(ren_field_ptr(obj, 0x30));
            ren_wr32f(obj, 0x30, 0);
        }
        if (ren_rd32(obj, 0x24) != 0) {
            (void)ops->release(ren_field_ptr(obj, 0x24));
            ren_wr32f(obj, 0x24, 0);
        }
    }
    return 0;
}

/* batch 118: the 0x4F06EC device-caps fill. */
int32_t ow_d3d_get_device_caps_4f06ec(uint8_t *obj,
                                      uint8_t *dest,
                                      uint8_t *state,
                                      const ow_d3d_ops *ops)
{
    const uint8_t *src;
    int32_t hr;
    memset(dest, 0, 0xCC);
    ren_wr32f(dest, 0, 0xCC);
    memset(dest + 0xCC, 0, 0xCC);
    ren_wr32f(dest, 0xCC, 0xCC);
    hr = ops->get_device_caps(ren_field_ptr(obj, 0x28), dest);
    if (hr != 0)
        return hr;
    ren_wr32f(dest, 0x198, ren_rd32(dest, 8) != 0);
    src = ren_rd32(dest, 8) != 0 ? dest : dest + 0xCC;
    ren_wr32f(dest, 0x19C, (src[0x6D] & 1) != 0);
    ren_wr32f(dest, 0x1A0, (src[0x6C] & 0x80) != 0);
    ren_wr32f(dest, 0x1A8, ren_rd32(src, 0x84) & 0x20);
    ren_wr32f(dest, 0x1B4, ren_rd32(src, 0xAC));
    ren_wr32f(dest, 0x1B8, ren_rd32(src, 0xB0));
    ren_wr32f(dest, 0x1AC, ren_rd32(src, 0xB4));
    ren_wr32f(dest, 0x1B0, ren_rd32(src, 0xB8));
    if (ren_rd32(dest, 0x1B4) == 0)
        ren_wr32f(dest, 0x1B4, 0x20);
    if (ren_rd32(dest, 0x1B8) == 0)
        ren_wr32f(dest, 0x1B8, 0x20);
    if (ren_rd32(dest, 0x1AC) == 0)
        ren_wr32f(dest, 0x1AC, 0x100);
    if (ren_rd32(dest, 0x1B0) == 0)
        ren_wr32f(dest, 0x1B0, 0x100);
    ren_wr32f(dest, 0x1BC, (src[0x0D] & 0x10) != 0);
    ren_wr32f(dest, 0x1C0, (src[0x81] & 0x20) != 0);
    ren_wr32f(dest, 0x1C4, (src[0x81] & 0x10) != 0);
    ren_wr32f(dest, 0x1C8, (src[0x81] & 0x40) != 0);
    ren_wr32f(state, 0x5C, (src[0x6D] & 0x80) != 0);
    ren_wr32f(state, 0x78,
              ren_rd32(dest, 0x1C4) == 0 &&
              ren_rd32(dest, 0x1C0) == 1);
    ren_wr32f(dest, 0x1CC, (src[0x8C] & 8) != 0);
    ren_wr32f(dest, 0x1D0, (src[0x80] & 8) != 0);
    ren_wr32f(dest, 0x1D4, (src[0x48] & 8) != 0);
    return 0;
}

/* batch 127: ddraw_init (0x4EE4AC) helpers. The
 * cooperative-level cache is stamped before the
 * call and a matching level skips it with a zero
 * result, exactly as dumped. */
static int32_t dd_coop(const ow_d3d_ops *ops,
                       const ow_ddraw_init_globals *g, void *dd,
                       int32_t level, const uint8_t *obj)
{
    if (*g->coop_cache == level)
        return 0;
    *g->coop_cache = level;
    return ops->set_cooperative_level(
        dd, ren_field_ptr(obj, 0x54), level);
}

static int32_t dd_create_qi(uint8_t *obj, const void *guid,
                            const ow_ddraw_init_globals *g,
                            const ow_d3d_ops *ops)
{
    int32_t eax = ops->dd_create(guid, obj + 4, NULL);
    if (eax != 0)
        return eax;
    eax = (int32_t)ren_rd32(obj, 8);
    if (eax != 0)
        eax = dd_coop(ops, g, ren_field_ptr(obj, 8), 8, obj);
    if (eax != 0)
        return eax;
    eax = ops->query_interface(ren_field_ptr(obj, 4),
                               g->dd2_iid, obj + 8);
    if (ren_rd32(obj, 4) != 0) {
        eax = ops->release(ren_field_ptr(obj, 4));
        ren_wr32f(obj, 4, 0);
    }
    return eax;
}

static int32_t dd_message(const ow_d3d_ops *ops, int32_t which,
                          int32_t inserts, int32_t insert)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.stack[0] = which;
    if (inserts > 0)
        a.stack[1] = insert;
    return ops->call_regs(0x5023B0, &a);
}

int32_t ow_ddraw_init(uint8_t *obj, int32_t arg,
                      const ow_ddraw_init_globals *g,
                      const ow_d3d_ops *ops)
{
    uint8_t guid_bytes[16];
    int32_t cfg_slot[4];
    int32_t guid_size = 0x10;
    const void *guid_ptr;
    int32_t hr;
    int32_t zero_guid;
    int i;
    if (ren_rd32(obj, 8) == 0) {
        void *hwnd;
        void *hdc;
        ren_wr32f(obj, 0x54, ren_rd32(g->window, 0)); /* 0x50150C */
        hwnd = ren_field_ptr(obj, 0x54);
        (void)ops->get_client_rect(hwnd, obj + 0x78);
        (void)ops->client_to_screen(hwnd, obj + 0x78);
        (void)ops->client_to_screen(hwnd, obj + 0x80);
        hdc = ops->get_dc(hwnd);
        (void)ops->get_system_metrics(0);
        (void)ops->get_system_metrics(1);
        ren_wr32f(obj, 0x88,
                  (uint32_t)ops->get_device_caps_gdi(hdc, 0xC));
        (void)ops->release_dc(ren_field_ptr(obj, 0x54), hdc);
        (void)ops->dd_enumerate(g->enum_callback, NULL);
    }
    if (*g->gate_135402c == 0)
        return (int32_t)0x887600DEu;
    (void)ren_va(ops, 0x4F7620,
                 (int32_t)(uintptr_t)cfg_slot, 0, 0x10, 0);
    memset(guid_bytes, 0, sizeof guid_bytes);
    memset(obj + 0x34, 0, 0x10);
    guid_ptr = guid_bytes;
    ren_wr32f(obj, 0x50, 0);
    if (ren_va(ops, 0x4F76A0, (int32_t)(uintptr_t)cfg_slot,
               (int32_t)0x80000002u, 0, 0) == 0) {
        (void)ren_va(ops, 0x4F7870,
                     (int32_t)(uintptr_t)cfg_slot,
                     (int32_t)(uintptr_t)g->cfg_guid_name,
                     (int32_t)(uintptr_t)guid_bytes,
                     (int32_t)(uintptr_t)&guid_size);
        (void)ren_va(ops, 0x4F7848,
                     (int32_t)(uintptr_t)cfg_slot,
                     (int32_t)(uintptr_t)g->cfg_renderer_name,
                     (int32_t)(uintptr_t)(obj + 0x50), 0);
        (void)ren_va(ops, 0x4F781C,
                     (int32_t)(uintptr_t)cfg_slot, 0, 0, 0);
    }
    if (arg == 1 && ren_rd32(obj, 0x50) == 0
        && ren_rd32(obj, 8) != 0)
        return 0;
    if (*g->d3d_flag == 0 && ren_rd32(obj, 8) != 0 && arg == 0)
        return 0;
    if (ren_rd32(obj, 8) != 0) {
        (void)ow_d3d_release_device(obj, ops);
        if (ren_rd32(obj, 0x30) != 0) {
            (void)ops->release(ren_field_ptr(obj, 0x30));
            ren_wr32f(obj, 0x30, 0);
        }
        if (ren_rd32(obj, 0x24) != 0) {
            (void)ops->release(ren_field_ptr(obj, 0x24));
            ren_wr32f(obj, 0x24, 0);
        }
    }
    if (ren_rd32(obj, 8) != 0)
        (void)dd_coop(ops, g, ren_field_ptr(obj, 8), 8, obj);
    (void)ren_va(ops, 0x4EEB28, (int32_t)(uintptr_t)obj, 0, 0,
                 0);
    if (ren_rd32(obj, 8) != 0) {
        (void)ops->release(ren_field_ptr(obj, 8));
        ren_wr32f(obj, 8, 0);
    }
    if (ren_rd32(obj, 4) != 0) {
        (void)ops->release(ren_field_ptr(obj, 4));
        ren_wr32f(obj, 4, 0);
    }
    memcpy(obj + 0x34, g->hal_iid, 0x10);
    zero_guid = 1;
    for (i = 0; i < 16; i++)
        if (guid_bytes[i] != 0)
            zero_guid = 0;
    if (zero_guid)
        guid_ptr = NULL;
    if (arg == 1 && ren_rd32(obj, 0x50) == 1) {
        *g->d3d_flag = 1;
        ren_wr32f(obj, 0x70, 1);
    } else {
        *g->d3d_flag = 0;
    }
    if (*g->d3d_flag == 0)
        guid_ptr = NULL;
    hr = 0;
    if (ren_rd32(obj, 8) == 0) {
        hr = dd_create_qi(obj, guid_ptr, g, ops);
        if (hr != 0 && guid_ptr != NULL)
            hr = dd_create_qi(obj, NULL, g, ops);
        if (hr == (int32_t)0x887600DEu) {
            (void)dd_message(ops, 0xE, 0, 0);
            return hr;
        }
        if (hr == (int32_t)0x88760233u) {
            (void)dd_message(ops, 0xF, 0, 0);
            return hr;
        }
        if (hr != 0) {
            (void)dd_message(ops, 4, 1, hr & 0xFFF);
            return hr;
        }
    }
    *g->mode_count = 0;
    if (ren_rd32(obj, 8) != 0)
        (void)dd_coop(ops, g, ren_field_ptr(obj, 8), 0x17, obj);
    (void)ops->enum_display_modes(ren_field_ptr(obj, 8), 0, NULL,
                                  g->caps_out, g->modes_callback);
    if (ren_rd32(obj, 8) != 0)
        (void)dd_coop(ops, g, ren_field_ptr(obj, 8), 8, obj);
    (void)ren_va(ops, 0x509431,
                 (int32_t)(uintptr_t)(g->caps_out + 4),
                 *g->mode_count, 0xC, g->sort_key);
    (void)ow_ddraw_get_caps(obj, g->caps_out, ops);
    if (*g->d3d_flag != 0)
        (void)ow_d3d_query(obj, g->state, g->d3d_iid, ops);
    *g->flag_1355ba4 = guid_ptr != NULL;
    return 0;
}

/* batch 128: surface_present_4f2bf4 (0x4F2BF4). */
void ow_surface_present_4f2bf4(uint8_t *obj, int32_t edi_in,
                               int32_t ebx_in, int32_t ebp_in,
                               const ow_present_globals *g,
                               const ow_d3d_ops *ops)
{
    int32_t rect[4];
    int32_t point[2];
    int32_t edi = edi_in;
    int32_t ebx = ebx_in;
    int32_t ebp = ebp_in;
    if (g->rect_a[0] != 0 || g->rect_a[1] != 0
        || g->rect_a[2] != 0 || g->rect_a[3] != 0) {
        if (ren_rd32(obj, 0x9C) != 0 && *g->surf_slot != 0
            && ren_rd32(obj, 0x1C) != 0)
            (void)ops->surface_blt(
                (void *)(uintptr_t)(uint32_t)*g->surf_slot,
                g->rect_a, ren_field_ptr(obj, 0x1C), g->rect_b,
                0x1000000, NULL);
    }
    if (edi == 0)
        edi = (int32_t)ren_rd32(obj, 0xC);
    if (edi == 0)
        return;
    if (ren_rd32(obj, 0x18) == 0)
        return;
    (void)ops->set_rect(rect, 0, 0, (int32_t)ren_rd32(obj, 0x58),
                        (int32_t)ren_rd32(obj, 0x5C));
    if (edi == (int32_t)ren_rd32(obj, 0xC)) {
        point[0] = 0;
        point[1] = 0;
        (void)ops->client_to_screen(ren_field_ptr(obj, 0x54),
                                    point);
        (void)ops->offset_rect(rect, point[0], point[1]);
    }
    if (ebx == -1 && ebp == ebx) {
        (void)ops->get_cursor_pos(point);
        if (edi != (int32_t)ren_rd32(obj, 0xC))
            (void)ops->screen_to_client(
                ren_field_ptr(obj, 0x54), point);
        ebx = point[0];
        ebp = point[1];
    } else if (edi == (int32_t)ren_rd32(obj, 0xC)) {
        point[0] = ebx;
        point[1] = ebp;
        (void)ops->client_to_screen(ren_field_ptr(obj, 0x54),
                                    point);
        ebx = point[0];
        ebp = point[1];
    }
    (void)ops->set_rect(g->rect_a, ebx, ebp,
                        (int32_t)ren_rd32(obj, 0x94) + ebx,
                        (int32_t)ren_rd32(obj, 0x98) + ebp);
    (void)ops->intersect_rect(g->rect_a, g->rect_a, rect);
    if (g->rect_a[0] == 0 && g->rect_a[1] == 0
        && g->rect_a[2] == 0 && g->rect_a[3] == 0)
        return;
    (void)ops->set_rect(g->rect_b, g->rect_a[0] - ebx,
                        g->rect_a[1] - ebp, g->rect_a[2] - ebx,
                        g->rect_a[3] - ebp);
    *g->surf_slot = edi;
    if (ren_rd32(obj, 0x9C) != 0)
        (void)ops->surface_blt(ren_field_ptr(obj, 0x1C),
                               g->rect_b,
                               (void *)(uintptr_t)(uint32_t)edi,
                               g->rect_a, 0x1000000, NULL);
    (void)ops->surface_blt((void *)(uintptr_t)(uint32_t)edi,
                           g->rect_a, ren_field_ptr(obj, 0x18),
                           g->rect_b, 0x1008000, NULL);
}

int32_t ow_dd_enumerate_probe_4f2de8(
    const ow_present_globals *g, const ow_d3d_ops *ops)
{
    return ops->dd_enumerate(g->enum_callback, NULL);
}

static int32_t probe_coop(const ow_d3d_ops *ops,
                          const ow_present_globals *g,
                          int32_t level)
{
    const uint8_t *dev = g->device;
    if (ren_rd32(dev, 8) == 0)
        return 0;
    if (*g->coop_cache == level)
        return (int32_t)ren_rd32(dev, 8);
    *g->coop_cache = level;
    return ops->set_cooperative_level(
        ren_field_ptr(dev, 8), ren_field_ptr(dev, 0x54), level);
}

/* batch 128: dd_enum_probe_callback_4f2dfc (0x4F2DFC). */
int32_t ow_dd_enum_probe_callback_4f2dfc(
    const void *guid, const char *desc, const char *name,
    void *ctx, const ow_present_globals *g,
    const ow_d3d_ops *ops)
{
    int32_t dd1 = 0;
    int32_t dd2 = 0;
    int32_t d3d = 0;
    int32_t hardware = 0;
    int32_t eax = ops->dd_create(guid, &dd1, NULL);
    (void)ctx;
    if (eax == 0) {
        eax = probe_coop(ops, g, 8);
        if (eax == 0) {
            eax = ops->query_interface(
                (void *)(uintptr_t)(uint32_t)dd1, g->dd2_iid,
                &dd2);
            if (dd1 != 0) {
                eax = ops->release(
                    (void *)(uintptr_t)(uint32_t)dd1);
                dd1 = 0;
            }
        }
    }
    if (eax == (int32_t)0x887600DEu)
        return 0;
    if (eax == 0) {
        eax = ops->query_interface(
            (void *)(uintptr_t)(uint32_t)dd2, g->d3d2_iid, &d3d);
        if (eax == 0) {
            uint8_t search[0x5C];
            uint8_t out_desc[0x1AC];
            memset(search, 0, sizeof search);
            memset(out_desc, 0, sizeof out_desc);
            *(int32_t *)(search + 0) = 0x5C;
            *(int32_t *)(search + 4) = 6;
            *(int32_t *)(search + 8) = 1;
            memcpy(search + 0x10, g->hal_guid, 0x10);
            *(int32_t *)(out_desc + 0) = 0x1AC;
            if (ops->find_device(
                    (void *)(uintptr_t)(uint32_t)d3d, search,
                    out_desc) == 0
                && (out_desc[0x21] & 0x13) != 0)
                hardware = 1;
        }
        if (d3d != 0)
            (void)ops->release(
                (void *)(uintptr_t)(uint32_t)d3d);
        if (guid == NULL || hardware == 1) {
            uint8_t *record = g->devices
                + (size_t)*g->device_count * 0x508;
            int32_t *modes = (int32_t *)(record + 0xB4);
            *modes = 0;
            (void)probe_coop(ops, g, 0x17);
            (void)ops->enum_display_modes(
                (void *)(uintptr_t)(uint32_t)dd2, 0, NULL,
                modes, g->modes_callback);
            (void)probe_coop(ops, g, 8);
            {
                ow_cb_args a;
                memset(&a, 0, sizeof a);
                a.eax = (int32_t)(uintptr_t)(modes + 1);
                a.edx = *modes;
                a.ebx = 0xC;
                a.ecx = g->sort_key;
                (void)ops->call_regs(0x509431, &a);
            }
            if (*g->device_count < 5) {
                if (guid != NULL)
                    memcpy(record, guid, 0x10);
                else
                    memset(record, 0, 0x10);
                *(int32_t *)(record + 0xB0) = hardware;
                strcpy((char *)record + 0x10, name);
                strcpy((char *)record + 0x60, desc);
                *g->device_count += 1;
            }
        }
    }
    if (dd2 != 0)
        (void)ops->release((void *)(uintptr_t)(uint32_t)dd2);
    if (dd1 != 0)
        (void)ops->release((void *)(uintptr_t)(uint32_t)dd1);
    return 1;
}

/* Batch 171: display_mode_count (0x4EED00) and font_text_height (0x4ED7C0). */
int32_t ow_display_mode_count(const int32_t *count)
{
    return *count;
}

int32_t ow_font_text_height(uint8_t *display, const char *text,
                            const ow_font_height_ops *ops)
{
    ow_cb_args a;
    int32_t hdc = 0;
    int32_t size[2] = {0, 0};
    int32_t len;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)display;
    a.edx = (int32_t)(uintptr_t)&hdc;
    a.ebx = 0;
    (void)ops->call_regs(0x4EFA68u, &a);
    len = ops->strlen_a(text);
    (void)ops->text_extent(hdc, text, len, size);
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)display;
    a.edx = hdc;
    (void)ops->call_regs(0x4EFA7Cu, &a);
    return size[1];
}

/* Batch 172: text_draw (0x4ECE34) and pure view getters (0x4E0610, 0x4E0630,
 * 0x4E06D4, 0x4E1C8C). */
static uint32_t r172_rd32(const uint8_t *p, size_t off)
{
    uint32_t v;
    memcpy(&v, p + off, sizeof v);
    return v;
}

static void r172_wr32(uint8_t *p, size_t off, uint32_t v)
{
    memcpy(p + off, &v, sizeof v);
}

int32_t ow_text_draw(uint8_t *display, uint8_t *style, const char *text,
                     int32_t x, int32_t y, int32_t font_id,
                     const ow_text_draw_ops *ops)
{
    ow_cb_args a;
    int32_t hdc = 0;
    int32_t len, ret;
    uint8_t *slot;
    uint32_t bg, fg;

    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)display;
    a.edx = (int32_t)(uintptr_t)&hdc;
    a.ebx = 0;
    (void)ops->call_regs(0x4EFA68u, &a);

    len = ops->strlen_a(text);
    if (font_id == -1) {
        slot = style + 0x40;
    } else {
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(int8_t)(font_id & 0xFF);
        slot = (uint8_t *)(uintptr_t)(uint32_t)ops->call_regs(0x48D85Cu, &a);
    }

    if (slot != NULL)
        r172_wr32(style, 0x44, ops->select_object(hdc, r172_rd32(slot, 0)));

    if (r172_rd32(style, 0x38) != 0u) {
        int32_t off = (int32_t)r172_rd32(style, 0x3C);
        bg = (uint32_t)style[0x0C]
             | ((uint32_t)style[0x10] << 8)
             | ((uint32_t)style[0x14] << 16);
        fg = (uint32_t)style[0x18]
             | ((uint32_t)style[0x1C] << 8)
             | ((uint32_t)style[0x20] << 16);
        (void)ops->set_bk_color(hdc, bg);
        (void)ops->set_text_color(hdc, fg);
        (void)ops->set_bk_mode(hdc, (int32_t)r172_rd32(style, 0x24));
        (void)ops->text_out(hdc, x + off, y + off, text, len);
    }

    bg = (uint32_t)style[0x0C]
         | ((uint32_t)style[0x10] << 8)
         | ((uint32_t)style[0x14] << 16);
    fg = (uint32_t)style[0x00]
         | ((uint32_t)style[0x04] << 8)
         | ((uint32_t)style[0x08] << 16);
    (void)ops->set_bk_color(hdc, bg);
    (void)ops->set_text_color(hdc, fg);
    (void)ops->set_bk_mode(hdc, (int32_t)r172_rd32(style, 0x24));
    ret = ops->text_out(hdc, x, y, text, len);

    if (slot != NULL)
        (void)ops->select_object(hdc, r172_rd32(style, 0x44));

    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)display;
    a.edx = hdc;
    a.ebx = 0;
    (void)ops->call_regs(0x4EFA7Cu, &a);
    return ret;
}

int32_t ow_view_scale_x(int32_t index, const int32_t *slots,
                        const uint8_t *views)
{
    int32_t slot = slots[index];
    return (int32_t)r172_rd32(views + (size_t)slot * 0x94u, 0u);
}

int32_t ow_view_scale_y(int32_t index, const int32_t *slots,
                        const uint8_t *views)
{
    int32_t slot = slots[index];
    return (int32_t)r172_rd32(views + (size_t)slot * 0x94u, 4u);
}

void ow_view_dimensions(int32_t *w, int32_t *h, const int32_t *slots,
                        const uint8_t *views)
{
    int32_t slot = slots[0];
    const uint8_t *view = views + (size_t)slot * 0x94u;
    *w = (int32_t)r172_rd32(view, 8u);
    *h = (int32_t)r172_rd32(view, 0x0Cu);
}

void ow_view_center(int32_t index, int32_t *cx, int32_t *cy,
                    const int32_t *slots, const uint8_t *views)
{
    int32_t slot = slots[index];
    const uint8_t *view = views + (size_t)slot * 0x94u;
    *cx = (int32_t)r172_rd32(view, 0x10u) / 2
          + (int32_t)r172_rd32(view, 0x18u);
    slot = slots[index];
    view = views + (size_t)slot * 0x94u;
    *cy = (int32_t)r172_rd32(view, 0x14u) / 2
          + (int32_t)r172_rd32(view, 0x1Cu);
}

/* ---- Batch 173: view scale/center setters, frustum init, zoom, setup,
 * transform (0x4C576C, 0x4C56B0, 0x4E0D04, 0x4E11B0, 0x4E1498, 0x4E1750) ---- */
static float r173_rd_f32(const uint8_t *p, size_t off)
{
    float v;
    memcpy(&v, p + off, sizeof v);
    return v;
}

void ow_view_scale_set_4c576c(int32_t sx, int32_t sy,
                              const ow_view_proj_set_globals *g,
                              const ow_render_ops *ops)
{
    *g->ix = sx;
    *g->iy = sy;
    if ((ren_call(ops, 0x4E729Cu, 0, 0, 0, 0) & 0xFF) == 0) {
        int32_t sx5 = (int32_t)((uint32_t)sx << 5);
        int32_t sy5 = (int32_t)((uint32_t)sy << 5);
        *g->fx = (float)((double)sx5 - 0.5);
        *g->fy = (float)((double)sy5 - 0.5);
    } else {
        *g->fx = (float)sx;
        *g->fy = (float)sy;
    }
}

void ow_view_center_set_4c56b0(int32_t cx, int32_t cy,
                               const ow_view_proj_set_globals *g,
                               const ow_render_ops *ops)
{
    if ((ren_call(ops, 0x4E729Cu, 0, 0, 0, 0) & 0xFF) == 0) {
        int32_t fx_i = (int32_t)(((uint32_t)cx << 5) + 0x200u);
        int32_t fy_i = (int32_t)(((uint32_t)cy << 5) + 0x200u);
        *g->ix = cx + 16;
        *g->iy = cy + 16;
        *g->fx = (float)fx_i;
        *g->fy = (float)fy_i;
    } else {
        *g->ix = cx;
        *g->iy = cy;
        *g->fx = (float)cx;
        *g->fy = (float)cy;
    }
}

int32_t ow_view_frustum_init_4e0d04(int32_t index, const int32_t args6[6],
                                    const ow_view_frustum_globals *g)
{
    static const double c_rad = 0.00872661111111111;   /* 0x524A38 */
    static const double c_invpi = 0.31831116826564976; /* 0x524A58 */
    uint8_t *v = g->views + (size_t)index * 0x94u;
    int32_t W = *g->disp_w;
    int32_t H = *g->disp_h;
    int32_t px, py, vw, vh, vx, vy, sx, sy, fov_h, fov_v, da4, dac;
    int32_t c_h, s_h, c_v, s_v;
    float fx0, fy0, fw, fh, hf, r_h;
    double tan_h, r_v, ch, sh, cv, sv;

    memcpy(&fx0, &args6[0], 4);
    memcpy(&fy0, &args6[1], 4);
    memcpy(&fw, &args6[2], 4);
    memcpy(&fh, &args6[3], 4);
    fov_h = args6[4];

    r172_wr32(v, 0x10u, (uint32_t)W);
    r172_wr32(v, 0x14u, (uint32_t)H);
    r172_wr32(v, 0x28u, (uint32_t)args6[0]);
    r172_wr32(v, 0x2Cu, (uint32_t)args6[1]);
    r172_wr32(v, 0x30u, (uint32_t)args6[2]);
    r172_wr32(v, 0x34u, (uint32_t)args6[3]);
    r172_wr32(v, 0x00u, (uint32_t)fov_h);

    px = (int32_t)r172_rd32(v, 0x8Cu);
    py = (int32_t)r172_rd32(v, 0x90u);
    hf = (float)H;

    vw = (int32_t)((double)fw * (double)W + (double)(2 * px));
    vh = (int32_t)((double)fh * (double)hf + (double)(2 * py));
    vx = (int32_t)((double)fx0 * (double)W - (double)px);
    vy = (int32_t)((double)fy0 * (double)hf - (double)py);
    sx = (int32_t)((double)fw * (double)W * 0.5 - 1.0);
    sy = vh / 2;

    r172_wr32(v, 0x18u, (uint32_t)vw);
    r172_wr32(v, 0x1Cu, (uint32_t)vh);
    r172_wr32(v, 0x20u, (uint32_t)vx);
    r172_wr32(v, 0x24u, (uint32_t)vy);
    r172_wr32(v, 0x08u, (uint32_t)sx);
    r172_wr32(v, 0x0Cu, (uint32_t)sy);

    r_h = (float)((double)fov_h * c_rad);
    g->trig_f[0] = r_h;
    /* Original stores 32-bit float at 0x4E0E5E and reloads it at 0x4E0E70;
     * force the 32-bit rounding boundary before tan/cos/sin. */
    r_h = ((const volatile float *)g->trig_f)[0];
    tan_h = tan((double)r_h);
    fov_v = (int32_t)(atan(((double)vh * tan_h) / (double)vw)
                      * 360.0 * c_invpi);
    da4 = (int32_t)(4096.0 / tan_h);
    r172_wr32(v, 0x04u, (uint32_t)fov_v);
    r172_wr32(v, 0x38u, (uint32_t)da4);

    r_v = (double)fov_v * c_rad;
    g->trig_f[1] = (float)r_v;
    dac = (int32_t)(4096.0 / tan(r_v));
    r172_wr32(v, 0x3Cu, 0xFFFu);
    r172_wr32(v, 0x40u, (uint32_t)dac);

    ch = cos((double)r_h);
    sh = sin((double)r_h);
    cv = cos(r_v);
    sv = sin(r_v);
    g->trig_f[2] = (float)ch;
    g->trig_f[3] = (float)sh;
    g->trig_f[4] = (float)cv;
    g->trig_f[5] = (float)sv;

    c_h = (int32_t)(ch * 4096.0);
    s_h = (int32_t)(sh * 4096.0);
    c_v = (int32_t)(cv * 4096.0);
    s_v = (int32_t)(sv * 4096.0);
    g->trig_q12[0] = c_h;
    g->trig_q12[1] = s_h;
    g->trig_q12[2] = c_v;
    g->trig_q12[3] = s_v;

    /* Frustum matrix A (0x12D6DB0..0x12D6DD0 -> v+0x44..0x64). */
    r172_wr32(v, 0x44u, (uint32_t)(-c_h));
    r172_wr32(v, 0x48u, (uint32_t)s_h);
    r172_wr32(v, 0x4Cu, 0u);
    r172_wr32(v, 0x50u, (uint32_t)c_h);
    r172_wr32(v, 0x54u, (uint32_t)s_h);
    r172_wr32(v, 0x58u, 0u);
    r172_wr32(v, 0x5Cu, 0u);
    r172_wr32(v, 0x60u, 0xFFFu);
    r172_wr32(v, 0x64u, 0u);

    /* Frustum matrix B (0x12D6DD4..0x12D6DF4 -> v+0x68..0x88). */
    r172_wr32(v, 0x68u, 0u);
    r172_wr32(v, 0x6Cu, (uint32_t)s_v);
    r172_wr32(v, 0x70u, (uint32_t)(-c_v));
    r172_wr32(v, 0x74u, 0u);
    r172_wr32(v, 0x78u, (uint32_t)s_v);
    r172_wr32(v, 0x7Cu, (uint32_t)c_v);
    r172_wr32(v, 0x80u, 0u);
    r172_wr32(v, 0x84u, 0xFFFFF001u);
    r172_wr32(v, 0x88u, 0u);
    return c_v;
}

int32_t ow_view_zoom_4e11b0(int32_t index, int32_t delta,
                            const ow_view_zoom_globals *g,
                            const ow_render_ops *ops)
{
    uint8_t *v = g->views + (size_t)index * 0x94u;
    int32_t W = *g->disp_w;
    int32_t H = *g->disp_h;
    int32_t px, py, vw, vh, vx, vy;
    float fx0, fy0, fw, fh;
    ow_cb_args a;

    px = (delta < 0) ? delta : 0;
    if (2 * px + W < 100)
        px = (100 - W) / 2;
    px = (px / 8) * 8;
    r172_wr32(v, 0x8Cu, (uint32_t)px);

    fx0 = r173_rd_f32(v, 0x28u);
    fy0 = r173_rd_f32(v, 0x2Cu);
    fw = r173_rd_f32(v, 0x30u);
    fh = r173_rd_f32(v, 0x34u);

    py = (int32_t)((double)((px * H) / W) * (double)fh / (double)fw);
    r172_wr32(v, 0x90u, (uint32_t)py);

    vw = (int32_t)((double)fw * (double)W + (double)(2 * px));
    vx = (int32_t)((double)fx0 * (double)W - (double)px);
    vh = (int32_t)((double)fh * (double)H + (double)(2 * py));
    vy = (int32_t)((double)fy0 * (double)H - (double)py);

    r172_wr32(v, 0x18u, (uint32_t)vw);
    r172_wr32(v, 0x20u, (uint32_t)vx);
    r172_wr32(v, 0x1Cu, (uint32_t)vh);
    r172_wr32(v, 0x24u, (uint32_t)vy);
    r172_wr32(v, 0x08u, (uint32_t)(vw / 2));
    r172_wr32(v, 0x0Cu, (uint32_t)(vh / 2));

    memset(&a, 0, sizeof a);
    a.eax = index;
    a.edx = W;
    a.ebx = H;
    a.ecx = vx;
    a.stack[0] = vx + vw - 1;
    a.stack[1] = vy;
    a.stack[2] = vy + vh - 1;
    return ops->call_regs(0x4F9B24u, &a);
}

int32_t ow_view_setup_4e1498(int32_t index, const int32_t args6[6],
                             const ow_view_setup_4e1498_globals *g,
                             const ow_view_setup_4e1498_ops *ops)
{
    uint8_t *v, *cam;
    int32_t old_px, vw, vh, vx, vy;
    ow_cb_args a;

    if (index >= 2)
        return index;
    if (index > *g->max_index)
        *g->max_index = index;

    v = g->views + (size_t)index * 0x94u;
    old_px = (int32_t)r172_rd32(v, 0x8Cu);
    r172_wr32(v, 0x90u, 0u);
    r172_wr32(v, 0x8Cu, 0u);

    (void)ops->call_eax_stack6(0x4E0D04u, index, args6);

    vw = (int32_t)r172_rd32(v, 0x18u);
    vh = (int32_t)r172_rd32(v, 0x1Cu);
    vx = (int32_t)r172_rd32(v, 0x20u);
    vy = (int32_t)r172_rd32(v, 0x24u);

    memset(&a, 0, sizeof a);
    a.eax = index;
    a.edx = *g->disp_w;
    a.ebx = *g->disp_h;
    a.ecx = vx;
    a.stack[0] = vx + vw - 1;
    a.stack[1] = vy;
    a.stack[2] = vy + vh - 1;
    (void)ops->call_regs(0x4F9B24u, &a);

    memset(&a, 0, sizeof a);
    a.eax = index;
    a.edx = old_px;
    (void)ops->call_regs(0x4E11B0u, &a);

    g->slots[index] = index;
    if (*g->root_part == NULL) {
        memset(&a, 0, sizeof a);
        *g->root_part = (uint8_t *)(uintptr_t)(uint32_t)ops->call_regs(
            0x4CC988u, &a);
    }
    if (g->cam_parts[index] == NULL) {
        memset(&a, 0, sizeof a);
        g->cam_parts[index] = (uint8_t *)(uintptr_t)(uint32_t)ops->call_regs(
            0x4CC988u, &a);
    }

    cam = g->cam_parts[index];
    r172_wr32(cam, 0x14u, (uint32_t)(uintptr_t)(*g->root_part));

    /* Copy frustum matrix A (v+0x44..0x64) transposed into cam+0x54..0x74. */
    r172_wr32(cam, 0x54u, r172_rd32(v, 0x44u));
    r172_wr32(cam, 0x60u, r172_rd32(v, 0x48u));
    r172_wr32(cam, 0x6Cu, r172_rd32(v, 0x4Cu));
    r172_wr32(cam, 0x58u, r172_rd32(v, 0x50u));
    r172_wr32(cam, 0x64u, r172_rd32(v, 0x54u));
    r172_wr32(cam, 0x70u, r172_rd32(v, 0x58u));
    r172_wr32(cam, 0x5Cu, r172_rd32(v, 0x5Cu));
    r172_wr32(cam, 0x68u, r172_rd32(v, 0x60u));
    r172_wr32(cam, 0x74u, r172_rd32(v, 0x64u));
    r172_wr32(cam, 0x78u, 0u);
    r172_wr32(cam, 0x7Cu, 0u);
    r172_wr32(cam, 0x80u, 0u);

    /* Copy frustum matrix B (v+0x68..0x88) transposed into cam+0x84..0xA4. */
    r172_wr32(cam, 0x84u, r172_rd32(v, 0x68u));
    r172_wr32(cam, 0x90u, r172_rd32(v, 0x6Cu));
    r172_wr32(cam, 0x9Cu, r172_rd32(v, 0x70u));
    r172_wr32(cam, 0x88u, r172_rd32(v, 0x74u));
    r172_wr32(cam, 0x94u, r172_rd32(v, 0x78u));
    r172_wr32(cam, 0xA0u, r172_rd32(v, 0x7Cu));
    r172_wr32(cam, 0x8Cu, r172_rd32(v, 0x80u));
    r172_wr32(cam, 0x98u, r172_rd32(v, 0x84u));
    r172_wr32(cam, 0xA4u, r172_rd32(v, 0x88u));
    r172_wr32(cam, 0xA8u, 0u);
    r172_wr32(cam, 0xACu, 0u);
    r172_wr32(cam, 0xB0u, 0u);
    return (int32_t)(uintptr_t)cam;
}

void ow_view_transform_4e1750(int32_t index,
                              const ow_view_transform_globals *g,
                              const ow_render_ops *ops)
{
    uint8_t *cam, *parent, *node;
    const uint8_t *v_slot, *v_idx;
    int32_t tmp_a[12], t_cam[12], t_parent[12], t_fa[12], t_fb[12];
    int32_t neg_cam[3], rot_cam[3];
    int32_t slot, i, sx, sy, cx, cy;

    if (index >= 2)
        return;

    cam = g->cam_parts[index];
    node = (uint8_t *)(uintptr_t)(uint32_t)ren_call(ops, 0x4CC834u, 0, 0, 0, 0);
    (void)ren_call(ops, 0x4C5DB0u, (int32_t)(uintptr_t)(cam + 0xE4),
                   (int32_t)(uintptr_t)(cam + 0xB4), 0, 0);
    parent = (uint8_t *)(uintptr_t)r172_rd32(cam, 0x14u);
    (void)ren_call(ops, 0x4C5DB0u, (int32_t)(uintptr_t)(parent + 0xE4),
                   (int32_t)(uintptr_t)(parent + 0xB4), 0, 0);

    slot = g->slots[index];
    v_slot = g->views + (size_t)slot * 0x94u;
    g->scale_mat[0] = (int32_t)r172_rd32(v_slot, 0x38u);
    g->scale_mat[5] = -(int32_t)r172_rd32(v_slot, 0x40u);
    g->scale_mat[7] = (int32_t)r172_rd32(v_slot, 0x3Cu);

    memset(tmp_a, 0, sizeof tmp_a);
    (void)ren_call(ops, 0x4C5500u, (int32_t)(uintptr_t)g->scale_mat, 0, 0, 0);
    (void)ren_call(ops, 0x4C55E8u, (int32_t)(uintptr_t)g->scale_mat, 0, 0, 0);
    (void)ren_call(ops, 0x4C5AA0u, (int32_t)(uintptr_t)(cam + 0xB4),
                   (int32_t)(uintptr_t)tmp_a, 0, 0);

    (void)ren_call(ops, 0x4C5500u, (int32_t)(uintptr_t)tmp_a, 0, 0, 0);
    (void)ren_call(ops, 0x4C55E8u, (int32_t)(uintptr_t)tmp_a, 0, 0, 0);
    parent = (uint8_t *)(uintptr_t)r172_rd32(cam, 0x14u);
    (void)ren_call(ops, 0x4C5AA0u, (int32_t)(uintptr_t)(parent + 0xB4),
                   (int32_t)(uintptr_t)(node + 0x24), 0, 0);

    neg_cam[0] = -(int32_t)r172_rd32(cam, 0xECu);
    neg_cam[1] = -(int32_t)r172_rd32(cam, 0xF0u);
    neg_cam[2] = -(int32_t)r172_rd32(cam, 0xF4u);
    parent = (uint8_t *)(uintptr_t)r172_rd32(cam, 0x14u);
    (void)ren_call(ops, 0x4C6684u, (int32_t)(uintptr_t)(parent + 0xB4),
                   (int32_t)(uintptr_t)neg_cam, (int32_t)(uintptr_t)rot_cam, 0);

    parent = (uint8_t *)(uintptr_t)r172_rd32(cam, 0x14u);
    r172_wr32(node, 0x18u,
              (uint32_t)(rot_cam[0] - (int32_t)r172_rd32(parent, 0xECu)));
    r172_wr32(node, 0x1Cu,
              (uint32_t)(rot_cam[1] - (int32_t)r172_rd32(parent, 0xF0u)));
    r172_wr32(node, 0x20u,
              (uint32_t)(rot_cam[2] - (int32_t)r172_rd32(parent, 0xF4u)));
    (void)ren_call(ops, 0x4C66F8u, (int32_t)(uintptr_t)(node + 0x24),
                   (int32_t)(uintptr_t)(node + 0x18),
                   (int32_t)(uintptr_t)(node + 0x48), 0);

    for (i = 0; i < 3; i++)
        g->saved_pos[index * 3 + i] = (int32_t)r172_rd32(node, 0x18u + (size_t)i * 4u);
    for (i = 0; i < 12; i++)
        g->saved_mat[index * 12 + i] = (int32_t)r172_rd32(node, 0x24u + (size_t)i * 4u);

    memset(t_cam, 0, sizeof t_cam);
    memset(t_parent, 0, sizeof t_parent);
    memset(t_fa, 0, sizeof t_fa);
    memset(t_fb, 0, sizeof t_fb);

    (void)ren_call(ops, 0x4C57DCu, (int32_t)(uintptr_t)(cam + 0xB4),
                   (int32_t)(uintptr_t)t_cam, 0, 0);
    parent = (uint8_t *)(uintptr_t)r172_rd32(cam, 0x14u);
    (void)ren_call(ops, 0x4C57DCu, (int32_t)(uintptr_t)(parent + 0xB4),
                   (int32_t)(uintptr_t)t_parent, 0, 0);

    (void)ren_call(ops, 0x4C5500u, (int32_t)(uintptr_t)t_cam, 0, 0, 0);
    (void)ren_call(ops, 0x4C55E8u, (int32_t)(uintptr_t)t_cam, 0, 0, 0);
    (void)ren_call(ops, 0x4C5AA0u, (int32_t)(uintptr_t)(cam + 0x54),
                   (int32_t)(uintptr_t)t_fa, 0, 0);

    (void)ren_call(ops, 0x4C5500u, (int32_t)(uintptr_t)t_cam, 0, 0, 0);
    (void)ren_call(ops, 0x4C55E8u, (int32_t)(uintptr_t)t_cam, 0, 0, 0);
    (void)ren_call(ops, 0x4C5AA0u, (int32_t)(uintptr_t)(cam + 0x84),
                   (int32_t)(uintptr_t)t_fb, 0, 0);

    (void)ren_call(ops, 0x4C5500u, (int32_t)(uintptr_t)t_parent, 0, 0, 0);
    (void)ren_call(ops, 0x4C55E8u, (int32_t)(uintptr_t)t_parent, 0, 0, 0);
    (void)ren_call(ops, 0x4C5AA0u, (int32_t)(uintptr_t)t_fa,
                   (int32_t)(uintptr_t)(node + 0x54), 0, 0);

    (void)ren_call(ops, 0x4C5500u, (int32_t)(uintptr_t)t_parent, 0, 0, 0);
    (void)ren_call(ops, 0x4C55E8u, (int32_t)(uintptr_t)t_parent, 0, 0, 0);
    (void)ren_call(ops, 0x4C5AA0u, (int32_t)(uintptr_t)t_fb,
                   (int32_t)(uintptr_t)(node + 0x84), 0, 0);

    /* Uses index directly (not slot), matching 0x4E19C0..0x4E1A70. */
    v_idx = g->views + (size_t)index * 0x94u;
    sx = (int32_t)r172_rd32(v_idx, 0x08u);
    sy = (int32_t)r172_rd32(v_idx, 0x0Cu);
    (void)ren_call(ops, 0x4C576Cu, sx, sy, 0, 0);

    cx = (int32_t)r172_rd32(v_idx, 0x18u) / 2
         + (int32_t)r172_rd32(v_idx, 0x20u);
    cy = (int32_t)r172_rd32(v_idx, 0x1Cu) / 2
         + (int32_t)r172_rd32(v_idx, 0x24u);
    (void)ren_call(ops, 0x4C56B0u, cx, cy, 0, 0);
}

/* ---- Batch 174: poly_backface_cull (0x4D85C0) and sky_geometry_draw (0x4E427C) ---- */
static uint16_t r174_rd16(const uint8_t *p, size_t off)
{
    uint16_t v;
    memcpy(&v, p + off, sizeof v);
    return v;
}

static void r174_wr_f32(uint8_t *p, size_t off, float v)
{
    memcpy(p + off, &v, sizeof v);
}

int32_t ow_poly_backface_cull(const uint8_t *const *poly_slot)
{
    const uint8_t *poly = *poly_slot;
    const uint8_t *v0 = (const uint8_t *)(uintptr_t)r172_rd32(poly, 4u);
    const uint8_t *v1 = (const uint8_t *)(uintptr_t)r172_rd32(poly, 8u);
    const uint8_t *v2 = (const uint8_t *)(uintptr_t)r172_rd32(poly, 12u);
    float x0 = r173_rd_f32(v0, 0x14u), y0 = r173_rd_f32(v0, 0x18u);
    float x1 = r173_rd_f32(v1, 0x14u), y1 = r173_rd_f32(v1, 0x18u);
    float x2 = r173_rd_f32(v2, 0x14u), y2 = r173_rd_f32(v2, 0x18u);
    double a = (double)x0 * (double)y1
               + (double)x1 * (double)y2
               + (double)x2 * (double)y0
               - (double)x0 * (double)y2
               - (double)x1 * (double)y0
               - (double)x2 * (double)y1;
    return (0.0 < a) ? 1 : 0;
}

void ow_sky_geometry_draw(uint8_t *ctx, const ow_sky_geometry_globals *g,
                          const ow_render_ops *ops)
{
    static const int32_t clip_plane_id[5] = { 0xA, 0, 0, 1, 1 };
    static const int32_t clip_sign[5] = { 1, 1, -1, 1, -1 };
    size_t slot_off;

    for (slot_off = 0u; slot_off < 0xAC0u; slot_off += 0x2B0u) {
        uint8_t *slot = g->slots + slot_off;
        uint8_t *node;
        int32_t m1[12], m2[12], zero3[3];
        int32_t count, k;

        if (r172_rd32(slot, 0u) == 0u)
            continue;

        node = (uint8_t *)(uintptr_t)(uint32_t)ren_call(ops, 0x4CC834u, 0, 0, 0, 0);
        memset(m1, 0, sizeof m1);
        memset(m2, 0, sizeof m2);
        (void)ren_call(ops, 0x4C57DCu, (int32_t)(uintptr_t)(slot + 0x140u),
                       (int32_t)(uintptr_t)m1, 0, 0);
        (void)ren_call(ops, 0x4C5500u, (int32_t)(uintptr_t)(node + 0x24u), 0, 0, 0);
        (void)ren_call(ops, 0x4C5AA0u, (int32_t)(uintptr_t)m1,
                       (int32_t)(uintptr_t)m2, 0, 0);
        (void)ren_call(ops, 0x4C5554u, (int32_t)(uintptr_t)m2, 0, 0, 0);
        /* Original 0x4E48FC..0x4E4917 calls 0x4C57D8 (1-byte ret no-op) 3x. */
        zero3[0] = 0;
        zero3[1] = 0;
        zero3[2] = 0;
        (void)ren_call(ops, 0x4C5624u, (int32_t)(uintptr_t)zero3, 0, 0, 0);

        *g->dd4 = r172_rd32(ctx, 0x8008u);
        if ((ren_call(ops, 0x4E729Cu, 0, 0, 0, 0) & 0xFF) == 1) {
            *g->d98 = 0;
            *g->dd8 = 3;
            *g->de0 = 0x1F;
            *g->flags |= 0x40u;
        }

        count = (int32_t)r172_rd32(slot, 4u);
        for (k = 0; k < count; k++) {
            const uint8_t *rec = slot + (size_t)k * 0x14u;
            int32_t acc[3], local_pts[8][3];
            const uint8_t *mesh, *verts, *poly;
            uint32_t scale_shift, npolys, pi;
            float inv_scale;
            int j;

            acc[0] = (int32_t)r172_rd32(node, 0x18u)
                     + (int32_t)r172_rd32(rec, 0x174u);
            acc[1] = (int32_t)r172_rd32(node, 0x1Cu)
                     + (int32_t)r172_rd32(rec, 0x178u);
            acc[2] = (int32_t)r172_rd32(node, 0x20u)
                     + (int32_t)r172_rd32(rec, 0x17Cu);
            for (j = 0; j < 8; j++) {
                size_t o = 0x70u + (size_t)j * 12u;
                acc[0] += (int32_t)r172_rd32(slot, o);
                acc[1] += (int32_t)r172_rd32(slot, o + 4u);
                acc[2] += (int32_t)r172_rd32(slot, o + 8u);
                (void)ren_call(ops, 0x4C6610u,
                               (int32_t)(uintptr_t)(slot + 0x140u),
                               (int32_t)(uintptr_t)acc,
                               (int32_t)(uintptr_t)local_pts[j], 0);
            }

            mesh = (const uint8_t *)(uintptr_t)r172_rd32(rec, 0x170u);
            scale_shift = r172_rd32(rec, 0x180u) & 31u;
            inv_scale = 1.0f / (float)(int32_t)(1u << scale_shift);
            verts = (const uint8_t *)(uintptr_t)r172_rd32(mesh, 4u);
            poly = (const uint8_t *)(uintptr_t)r172_rd32(mesh, 0x0Cu);
            *g->far_z = *g->far_const;
            npolys = r172_rd32(mesh, 0x10u);

            for (pi = 0u; pi < npolys; pi++) {
                uint32_t p10 = r172_rd32(poly, 0x10u);
                int32_t nverts = (int32_t)((p10 << 13) >> 29);
                uint32_t step = (uint32_t)poly[2] * 4u;
                const uint8_t *col_ptr, *uv_ptr;
                int32_t v, out_cnt, i;
                int clipped_out = 0;

                r172_wr32(g->poly_in, 0u, (uint32_t)nverts);
                if (nverts < 3) {
                    poly += step;
                    continue;
                }

                *g->flags = (*g->d8c == 0) ? 0x50u : 0x10u;
                *g->poly_out_ptr = g->poly_out;
                *g->poly_in_ptr = g->poly_in;
                *g->db0 = r172_rd32(poly, 0x18u);
                *g->da4 = 0;
                *g->max_z = 0.0f;
                *g->ddc = 0;
                *g->min_z = 32767.0f; /* 0x46FFFE00 */

                col_ptr = poly + 0x18u;
                uv_ptr = col_ptr + (size_t)((p10 << 1) >> 29) * 4u;

                for (v = 0; v < nverts; v++) {
                    int16_t v_idx = (int16_t)r174_rd16(poly, 4u + (size_t)v * 2u);
                    const uint8_t *vp = verts + (ptrdiff_t)v_idx * 8;
                    uint32_t chunk = ((uint32_t)r174_rd16(poly, 0x14u) >> 13) & 7u;
                    int16_t sp[3];
                    uint8_t *vout = g->vpool + (size_t)v * 0x34u;
                    float vz;

                    sp[0] = (int16_t)((uint16_t)r174_rd16(vp, 0u)
                                      + (uint16_t)(int16_t)local_pts[chunk][0]);
                    sp[1] = (int16_t)((uint16_t)r174_rd16(vp, 2u)
                                      + (uint16_t)(int16_t)local_pts[chunk][1]);
                    sp[2] = (int16_t)((uint16_t)r174_rd16(vp, 4u)
                                      + (uint16_t)(int16_t)local_pts[chunk][2]);

                    r172_wr32(g->poly_in, 4u + (size_t)v * 4u,
                              (uint32_t)(uintptr_t)vout);
                    r172_wr32(vout, 0x28u, 0x3DCCCCCDu); /* 0.1f */
                    r174_wr_f32(vout, 0x2Cu, *g->z_clip_far);
                    (void)ren_call(ops, 0x4C5FF8u, (int32_t)(uintptr_t)sp,
                                   (int32_t)(uintptr_t)vout, 0, 0);

                    r174_wr_f32(vout, 0u, r173_rd_f32(vout, 0u) * inv_scale);
                    r174_wr_f32(vout, 4u, r173_rd_f32(vout, 4u) * inv_scale);
                    vz = r173_rd_f32(vout, 8u) * inv_scale;
                    r174_wr_f32(vout, 8u, vz);

                    if (!(*g->min_z < vz))
                        *g->min_z = vz;
                    if (*g->max_z < vz)
                        *g->max_z = vz;

                    if ((poly[0] & 0x7Fu) != 0u) {
                        uint32_t u = (uint32_t)r174_rd16(uv_ptr, 0u);
                        uint32_t tv = (uint32_t)r174_rd16(uv_ptr, 2u);
                        r174_wr_f32(vout, 0x0Cu,
                                    (float)(int32_t)((u << 12) + 0x800u));
                        r174_wr_f32(vout, 0x10u,
                                    (float)(int32_t)((tv << 12) + 0x800u));
                        uv_ptr += 4u;
                    }

                    if ((*g->flags & 0x1000u) != 0u) {
                        uint32_t col = r172_rd32(col_ptr, 0u);
                        int32_t r = (int32_t)(((col >> 16) & 0xFFu) << 8) - 0x7FFE;
                        int32_t gv = (int32_t)(((col >> 8) & 0xFFu) << 8) - 0x7FFE;
                        int32_t bv = (int32_t)((col & 0xFFu) << 8) - 0x7FFE;
                        r174_wr_f32(vout, 0x1Cu, (float)r);
                        r174_wr_f32(vout, 0x20u, (float)gv);
                        r174_wr_f32(vout, 0x24u, (float)bv);
                        col_ptr += 4u;
                    }
                }

                *g->db4 = (int32_t)(*g->max_z);
                if (*g->db4 <= 0) {
                    poly += step;
                    continue;
                }

                if ((r174_rd16(mesh, 0x1Au) & 0x7FF8u) != 0u) {
                    uint32_t m18 = r172_rd32(mesh, 0x18u);
                    *g->da4 = 1;
                    *g->db4 = (int32_t)((m18 << 1) >> 20);
                }

                if ((poly[0] & 0x7Fu) != 0u) {
                    uint16_t tex = (uint16_t)(r174_rd16(uv_ptr, 0u) & 0x1FFu);
                    *g->tex_out = tex;
                    if (r172_rd32(g->tex_flags, (size_t)tex * 0x30u) != 0u)
                        *g->flags |= 8u;
                    *g->flags |= 1u;
                }

                *g->vpool_next = g->vpool + (size_t)nverts * 0x34u;
                for (i = 0; i < 5; i++) {
                    uint8_t *src_p = (i & 1) ? *g->poly_out_ptr : *g->poly_in_ptr;
                    uint8_t *dst_p = (i & 1) ? *g->poly_in_ptr : *g->poly_out_ptr;
                    int32_t stk = clip_sign[i];
                    (void)fit_call_s(ops, 0x4D5BD4u,
                                     (int32_t)(uintptr_t)src_p,
                                     (int32_t)(uintptr_t)dst_p,
                                     2, clip_plane_id[i], &stk, 1);
                    if ((int32_t)r172_rd32((i & 1) ? g->poly_in : g->poly_out, 0u) < 3) {
                        clipped_out = 1;
                        break;
                    }
                }
                if (clipped_out) {
                    poly += step;
                    continue;
                }

                out_cnt = (int32_t)r172_rd32(*g->poly_out_ptr, 0u);
                for (i = 0; i < out_cnt; i++) {
                    uint32_t vp = r172_rd32(*g->poly_out_ptr,
                                            4u + (size_t)i * 4u);
                    (void)ren_call(ops, 0x4C623Cu, (int32_t)vp, 0, 0, 0);
                }

                if (ren_call(ops, 0x4D85C0u, 0, 0, 0, 0) != 0) {
                    if ((ren_call(ops, 0x4E729Cu, 0, 0, 0, 0) & 0xFF) == 0) {
                        if ((*g->flags & 0x10u) != 0u)
                            (void)ren_call(ops, 0x4D5E70u, 0, 0, 0, 0);
                        (void)ren_call(ops, 0x4D638Cu,
                                       (int32_t)(uintptr_t)ctx, 0, 0, 0);
                    } else {
                        (void)ren_call(ops, 0x4D7950u,
                                       (int32_t)(uintptr_t)ctx, 0, 0, 0);
                    }
                }

                poly += step;
            }
        }

        r172_wr32(ctx, 0x8008u, *g->dd4);
    }
}

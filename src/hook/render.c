/* Renderer helpers: depth_quantize (0x4D5DD0),
 * colour_lerp (0x4D9084) and textures_clear (0x4D3F64),
 * transcribed from the disassembly. */
#include "owhook.h"
#include <string.h>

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

/* batch 110: d3d_create_device (0x4F08DC). */
int32_t ow_d3d_create_device(uint8_t *obj,
                             const ow_d3d_create_globals *g,
                             const ow_d3d_ops *ops)
{
    ow_cb_args a;
    uint8_t vp[0x2C];
    float f;
    int32_t r;
    (void)ops->create_device(ren_field_ptr(obj, 0x24),
                             obj + 0x34,
                             ren_field_ptr(obj, 0x14), obj + 0x28);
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
        {
            void *dd = ren_field_ptr(obj, 8);
            int32_t outer = dd != NULL
                ? (int32_t)ren_rd32((const uint8_t *)dd, 0) : 0;
            (void)ow_surface_attach_clipper(obj, outer, 0, ops);
        }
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
        int32_t r = ow_d3d_create_device(obj, g->create_g, ops);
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
        hr = ren_va(ops, 0x50150C, g->hwnd_arg, arg,
                    (int32_t)(uintptr_t)(obj + 0x78), 0);
        ren_wr32f(obj, 0x54, (uint32_t)hr);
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

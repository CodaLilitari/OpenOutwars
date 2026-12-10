/* Parity checks for render.c (depth_quantize 0x4D5DD0,
 * colour_lerp 0x4D9084) against hand-computed cases from
 * the disassembly. Exit code is the number of failures. */
#include "owhook.h"
#include <stdio.h>
#include <string.h>

static int failures;

static void expect_i(const char *name, int32_t got, int32_t want)
{
    if (got != want) {
        printf("FAIL %-30s got %d want %d\n", name, (int)got,
               (int)want);
        failures++;
    } else {
        printf("ok   %-30s\n", name);
    }
}

static void expect_u(const char *name, uint32_t got, uint32_t want)
{
    if (got != want) {
        printf("FAIL %-30s got 0x%06X want 0x%06X\n", name,
               (unsigned)got, (unsigned)want);
        failures++;
    } else {
        printf("ok   %-30s\n", name);
    }
}

static int32_t d_mode;
static int32_t d_bias;
static uint8_t d_flags;
static int32_t tex_d3d;
static int tex_frees;
static int tex_upload_calls;
static int32_t tex_up_eax, tex_up_edx, tex_up_ebx, tex_up_ecx;

static void tex_wr32(uint8_t *p, size_t at, uint32_t v)
{
    memcpy(p + at, &v, 4);
}
static uint8_t tex_table[0x6010];
static ow_tex_globals TG;

static int32_t tex_regs(uint32_t va, ow_cb_args *a)
{
    (void)a;
    if (va == 0x4E729Cu)
        return tex_d3d;
    if (va == 0x4FEE5Cu)
        tex_frees++;
    if (va == 0x507C34u) {
        tex_upload_calls++;
        tex_up_eax = a->eax;
        tex_up_edx = a->edx;
        tex_up_ebx = a->ebx;
        tex_up_ecx = a->ecx;
        return 4242;
    }
    return 0;
}
static const ow_render_ops tex_ops = { tex_regs };

static int ren_calls;
static int32_t ren_vas[8];
static int32_t ren_mode;
static int ren_frees;
static int32_t ren_free_ptrs[8];
static int32_t ren_conv_eax, ren_conv_edx, ren_conv_ebx, ren_conv_ecx;
static int32_t ren_conv_s0, ren_conv_s1, ren_conv_s2, ren_conv_s3;

static int32_t ren_regs(uint32_t va, ow_cb_args *a)
{
    (void)a;
    if (ren_calls < 8)
        ren_vas[ren_calls] = (int32_t)va;
    ren_calls++;
    if (va == 0x4F0A24u)
        return ren_mode;
    if (va == 0x4F4BAFu) {
        if (ren_frees < 8)
            ren_free_ptrs[ren_frees] = a->eax;
        ren_frees++;
        return 0;
    }
    if (va == 0x4FEDB8u) {
        ren_conv_eax = a->eax;
        ren_conv_edx = a->edx;
        ren_conv_ebx = a->ebx;
        ren_conv_ecx = a->ecx;
        ren_conv_s0 = a->stack[0];
        ren_conv_s1 = a->stack[1];
        ren_conv_s2 = a->stack[2];
        ren_conv_s3 = a->stack[3];
        return 777;
    }
    return 0;
}
static const ow_render_ops ren_ops = { ren_regs };

static uint32_t tex_rd32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}

static ow_depth_globals DG;

static int32_t dq(int32_t mode, int32_t bias, uint8_t flags,
                  int32_t depth)
{
    d_mode = mode;
    d_bias = bias;
    d_flags = flags;
    DG.mode = &d_mode;
    DG.bias = &d_bias;
    DG.flags = &d_flags;
    return ow_depth_quantize(depth, &DG);
}

int main(void)
{
    /* mode set: clamp to [1, 0xFFE] */
    expect_i("dq mode mid", dq(1, 0, 0, 0x800), 0x800);
    expect_i("dq mode hi edge", dq(1, 0, 0, 0xFFE), 0xFFE);
    expect_i("dq mode hi", dq(1, 0, 0, 0xFFF), 0xFFE);
    expect_i("dq mode huge", dq(1, 0, 0, 0x100000), 0xFFE);
    expect_i("dq mode zero", dq(1, 0, 0, 0), 1);
    expect_i("dq mode neg", dq(1, 0, 0, -50), 1);
    expect_i("dq mode one", dq(1, 0, 0, 1), 1);

    /* mode clear, flag 0x20 suppresses the small bias */
    expect_i("dq small bias", dq(0, 100, 0, 50), 150);
    expect_i("dq small flag20", dq(0, 100, 0x20, 50), 50);
    expect_i("dq small bias floor", dq(0, -1000, 0, 50), 1);
    expect_i("dq zero passthrough", dq(0, 100, 0, 0), 0);
    expect_i("dq neg passthrough", dq(0, 100, 0, -7), -7);
    expect_i("dq bias cap", dq(0, 5000, 0, 50), 0xFFE);

    /* compressed ranges */
    expect_i("dq r1 low", dq(0, 0, 0, 0x400), 0x400);
    expect_i("dq r1 mid", dq(0, 0, 0, 0x804), 0x400 + 0x101);
    expect_i("dq r1 high", dq(0, 0, 0, 0xFFF), 0x400 + 0x2FF);
    expect_i("dq r2 low", dq(0, 0, 0, 0x1000), 0x700);
    expect_i("dq r2 mid", dq(0, 0, 0, 0x1800), 0x700 + 0x100);
    expect_i("dq r3 low", dq(0, 0, 0, 0x4000), 0xD00);
    expect_i("dq r3 mid", dq(0, 0, 0, 0x6000), 0xD00 + 0x100);
    expect_i("dq r3 cap", dq(0, 0, 0, 0x40000), 0xFFE);

    /* colour_lerp: t = (a-b)/(c-b) */
    expect_u("lerp at b", ow_colour_lerp(0.0f, 0.0f, 10.0f,
                                         0x102030u, 0xFFEEDDu),
             0x102030u);
    expect_u("lerp at c", ow_colour_lerp(10.0f, 0.0f, 10.0f,
                                         0x102030u, 0xFFEEDDu),
             0xFFEEDDu);
    /* t=0.5: R 0->100 = 50, G 0->101 = 50.5 -> 50 (ties to
     * even), B 0->103 = 51.5 -> 52 */
    expect_u("lerp ties even",
             ow_colour_lerp(5.0f, 0.0f, 10.0f, 0x000000u,
                            0x646567u),
             0x323234u);
    /* t=0.25 with offset b: R 200->0 = 150, G 100->200 = 125,
     * B 50->50 = 50 */
    expect_u("lerp quarter",
             ow_colour_lerp(12.5f, 10.0f, 20.0f, 0xC86432u,
                            0x00C832u),
             0x967D32u);
    /* extrapolation t=2: R 10->20 gives 30, channels & 0xFF */
    expect_u("lerp extrapolate",
             ow_colour_lerp(20.0f, 0.0f, 10.0f, 0x0A0000u,
                            0x140000u),
             0x1E0000u);

    /* textures_clear: d3d gate then table wipe */
    {
        TG.table = tex_table;
        tex_d3d = 0;
        tex_frees = 0;
        memset(tex_table, 0x5A, sizeof tex_table);
        ow_textures_clear(&TG, &tex_ops);
        expect_i("tex frees when sw", tex_frees, 1);
        expect_i("tex table zero", tex_table[0] == 0
                                     && tex_table[0x5FFF] == 0, 1);
        expect_i("tex tail zero",
                 (int32_t)tex_rd32(tex_table, 0x6000), 0);
        expect_i("tex tail2 zero",
                 (int32_t)tex_rd32(tex_table, 0x600C), 0);
        tex_d3d = 1;
        tex_frees = 0;
        memset(tex_table, 0x5A, sizeof tex_table);
        ow_textures_clear(&TG, &tex_ops);
        expect_i("tex no free when d3d", tex_frees, 0);
        expect_i("tex table zero d3d", tex_table[0x123] == 0, 1);
    }

    /* texture_bind: slot gate, key scan, helper call regs */
    {
        static uint8_t slots[0x6000];
        static uint8_t loaded[0x3000];
        static uint8_t srcs[0x3000];
        ow_tex_bind_globals bg;
        bg.slots = slots;
        bg.loaded = loaded;
        bg.srcs = srcs;
        memset(slots, 0, sizeof slots);
        memset(loaded, 0, sizeof loaded);
        memset(srcs, 0, sizeof srcs);
        tex_upload_calls = 0;
        expect_i("bind empty slot",
                 ow_texture_bind(2, &bg, &tex_ops), 0);
        expect_i("bind empty nocall", tex_upload_calls, 0);
        tex_wr32(slots, 2 * 48, 1);
        expect_i("bind no key", ow_texture_bind(2, &bg, &tex_ops), 0);
        expect_i("bind nokey nocall", tex_upload_calls, 0);
        tex_wr32(loaded, 3 * 0x18, 2);
        tex_wr32(loaded, 5 * 0x18, 2);
        expect_i("bind ret", ow_texture_bind(2, &bg, &tex_ops), 4242);
        expect_i("bind calls", tex_upload_calls, 1);
        expect_i("bind eax", tex_up_eax,
                 (int32_t)(uintptr_t)(srcs + 2 * 0x18));
        expect_i("bind edx", tex_up_edx, 2);
        expect_i("bind ebx first hit", tex_up_ebx,
                 (int32_t)(uintptr_t)(loaded + 3 * 0x18 + 0xC));
        expect_i("bind ecx", tex_up_ecx,
                 (int32_t)(uintptr_t)(loaded + 3 * 0x18 + 0x10));
    }

    /* renderer setters/getters + nuke pair */
    {
        float clip = 0.0f;
        int32_t lod = 0;
        static uint8_t nuke[0x80];
        static const int32_t pos[3] = {11, 22, 33};
        static const double scale = 0.5;
        uint8_t flag = 0xAB;
        int i;
        ow_render_set_clip_range(&clip, 12345);
        expect_i("clip range", clip == 12345.0f, 1);
        ow_render_set_clip_range(&clip, -7);
        expect_i("clip neg", clip == -7.0f, 1);
        ow_render_set_lod_divisor(&lod, 99);
        expect_i("lod divisor", lod, 99);
        ren_calls = 0;
        for (i = 0; i < (int)sizeof nuke; i++)
            nuke[i] = 0;
        ow_nuke_set_position(nuke, pos);
        expect_i("nuke pos x", (int32_t)tex_rd32(nuke, 0x14), 11);
        expect_i("nuke pos z", (int32_t)tex_rd32(nuke, 0x1C), 33);
        ow_nuke_set_level(nuke, 101, &scale);
        expect_i("nuke level half", (int32_t)tex_rd32(nuke, 0x48), 50);
        {
            float f;
            uint32_t bits = tex_rd32(nuke, 0x70);
            memcpy(&f, &bits, 4);
            expect_i("nuke level float", f == 25.0f, 1);
        }
        ow_nuke_set_level(nuke, -101, &scale);
        /* sar rounds toward minus infinity: -101 >> 1 = -51 */
        expect_i("nuke level neg", (int32_t)tex_rd32(nuke, 0x48), -51);
        ren_mode = 0;
        expect_i("d3d off", ow_d3d_is_enabled(&ren_ops), 0);
        ren_mode = 7;
        expect_i("d3d on", ow_d3d_is_enabled(&ren_ops), 1);
        expect_i("display 565", ow_display_is_565(&flag), 0xAB);
    }

    /* mode query / tracked allocs / palette / pixel16 */
    {
        int32_t mode = 42;
        static uint8_t blk_a[0x2100];
        static uint8_t blk_b[0x2100];
        static uint8_t *list[4];
        int32_t count = 3;
        ow_tracked_globals tg;
        int32_t f2ac = 201, f41c = 202, f420 = 203, f424 = 204,
                f428 = 205;
        ow_palette_globals pg;
        uint8_t flag565 = 0;
        expect_i("mode query", ow_render_mode_query(&mode), 42);
        tg.list = list;
        tg.count = &count;
        list[0] = blk_a + 0x2000;
        list[1] = NULL;
        list[2] = blk_b + 0x2000;
        list[3] = NULL;
        ren_frees = 0;
        ow_free_tracked_allocs(&tg, &ren_ops);
        expect_i("tracked frees", ren_frees, 2);
        expect_i("tracked free a", ren_free_ptrs[0],
                 (int32_t)(uintptr_t)blk_a);
        expect_i("tracked free b", ren_free_ptrs[1],
                 (int32_t)(uintptr_t)blk_b);
        expect_i("tracked null a", list[0] == NULL, 1);
        expect_i("tracked null b", list[2] == NULL, 1);
        expect_i("tracked count zero", count, 0);

        pg.field_2ac = &f2ac;
        pg.field_41c = &f41c;
        pg.field_420 = &f420;
        pg.field_424 = &f424;
        pg.field_428 = &f428;
        expect_i("palette ret",
                 ow_convert_palette_alloc(
                     (const void *)(uintptr_t)0x9000, &pg,
                     &ren_ops), 777);
        expect_i("palette eax", ren_conv_eax, (int32_t)0x9000);
        expect_i("palette edx", ren_conv_edx, 0x20);
        expect_i("palette ebx", ren_conv_ebx, 0x100);
        expect_i("palette ecx", ren_conv_ecx, 201);
        expect_i("palette s0", ren_conv_s0, 202);
        expect_i("palette s1", ren_conv_s1, 205);
        expect_i("palette s2", ren_conv_s2, 203);
        expect_i("palette s3", ren_conv_s3, 204);

        /* 555: R=31,G=0,B=16 -> F8 00 80 */
        expect_u("pixel 555",
                 ow_pixel16_to_rgb((31u << 10) | 16u, &flag565),
                 0xF80080u);
        flag565 = 1;
        /* 565: R=31,G=63,B=0 -> F8 FC 00 */
        expect_u("pixel 565",
                 ow_pixel16_to_rgb((31u << 11) | (63u << 5),
                                   &flag565),
                 0xF8FC00u);
    }

    {
        static uint32_t desc[32];
        static uint32_t ctx[1 + 30 * 3];
        memset(desc, 0, sizeof desc);
        memset(ctx, 0, sizeof ctx);
        desc[0x54 / 4] = 16;
        desc[0xC / 4] = 640;
        desc[8 / 4] = 480;
        expect_i("ddenum keep",
                 ow_dd_enum_modes_callback((const uint8_t *)desc,
                                           ctx), 1);
        expect_i("ddenum count", (int32_t)ctx[0], 1);
        expect_i("ddenum w", (int32_t)ctx[1], 640);
        expect_i("ddenum h", (int32_t)ctx[2], 480);
        expect_i("ddenum bpp", (int32_t)ctx[3], 16);
        desc[0x54 / 4] = 24;
        (void)ow_dd_enum_modes_callback((const uint8_t *)desc, ctx);
        expect_i("ddenum bpp skip", (int32_t)ctx[0], 1);
        desc[0x54 / 4] = 16;
        desc[0xC / 4] = 641;
        (void)ow_dd_enum_modes_callback((const uint8_t *)desc, ctx);
        expect_i("ddenum wide skip", (int32_t)ctx[0], 1);
        desc[0xC / 4] = 640;
        ctx[0] = 30;
        (void)ow_dd_enum_modes_callback((const uint8_t *)desc, ctx);
        expect_i("ddenum full skip", (int32_t)ctx[0], 30);
    }

    printf(failures ? "%d failure(s)\n" : "all cases passed\n",
           failures);
    return failures;
}

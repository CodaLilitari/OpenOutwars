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

    printf(failures ? "%d failure(s)\n" : "all cases passed\n",
           failures);
    return failures;
}

/* Parity checks for tpc_load (0x4D3BE8) over synthetic .tpc images
 * and fake renderer ops, in all d3d/565 combinations that change the
 * result. With a file argument, dumps the filled table for a real
 * .tpc (Direct3D mode, so palettes stay file pointers) for the
 * cross-check against tools/tpc_tool.py. Exit = failed checks. */
#include "owhook.h"
#include <stdio.h>
#include <string.h>

static int failures;

static void expect_i(const char *name, int32_t got, int32_t want)
{
    if (got != want) {
        printf("FAIL %-36s got %d want %d\n", name, (int)got, (int)want);
        failures++;
    } else {
        printf("ok   %-36s\n", name);
    }
}

static void expect_p(const char *name, const void *got, const void *want)
{
    if (got != want) {
        printf("FAIL %-36s got %p want %p\n", name, got, want);
        failures++;
    } else {
        printf("ok   %-36s\n", name);
    }
}

/* fake ops */
static int opt_d3d, opt_565;
static int free_calls, convert_calls;
static void *convert_arg;
#define CONVERTED_PTR ((void *)(uintptr_t)0xC001)

static void fake_free(void) { free_calls++; }
static int32_t fake_d3d(void) { return opt_d3d; }
static int32_t fake_565(void) { return opt_565; }
static void *fake_convert(void *pal)
{
    convert_calls++;
    convert_arg = pal;
    return CONVERTED_PTR;
}
static const ow_tpc_ops fake_ops = {
    fake_free, fake_d3d, fake_565, fake_convert
};

/* synthetic .tpc builder */
static uint8_t img[8192];
static size_t img_len;

static void put32(size_t at, uint32_t v) { memcpy(img + at, &v, 4); }
static void put16(size_t at, uint16_t v) { memcpy(img + at, &v, 2); }

static void img_header(uint32_t timestamp, uint32_t count)
{
    memcpy(img, "TCPM", 4);
    put32(4, 0x43);
    put32(8, timestamp);
    put32(12, count);
    img_len = 16;
}

/* appends a texture; own >= 0 = palette owner index for a shared one,
 * own == -1 = own palette (filled with pal_fn(i)) */
typedef uint16_t (*pal_fn)(int i);
static size_t rec_starts[16], pal_offs[16], pix_offs[16];
static int rec_idx;

static void img_texture(uint32_t flags, int own, uint16_t w16, uint16_t h,
                        pal_fn palfn)
{
    size_t at = img_len;
    size_t q;
    rec_starts[rec_idx] = at;
    put32(at + 4, 0x10); /* TIM id */
    put32(at + 8, flags);
    q = at + 12;
    if (own < 0) {
        int i;
        put32(q, 12 + 512);
        put16(q + 4, 0);
        put16(q + 6, 0);
        put16(q + 8, 256);
        put16(q + 10, 1);
        pal_offs[rec_idx] = q + 12;
        for (i = 0; i < 256; i++)
            put16(q + 12 + (size_t)i * 2, palfn(i));
        q += 12 + 512;
    } else {
        put32(q, (uint32_t)own);
        q += 4;
    }
    put32(q, 12u + (uint32_t)w16 * 2u * h);
    put16(q + 4, 0);
    put16(q + 6, 0);
    put16(q + 8, w16);
    put16(q + 10, h);
    pix_offs[rec_idx] = q + 12;
    memset(img + q + 12, 0x5A, (size_t)w16 * 2u * h);
    q += 12 + (size_t)w16 * 2u * h;
    put32(at, (uint32_t)(q - at - 4)); /* rest-of-record count */
    img_len = q;
    rec_idx++;
}

static uint16_t pal_seq(int i) { return (uint16_t)(i * 37 + 5); }

static ow_texture table[512];
static int32_t g_count, g_flag20, g_converted, g_next;

static void reset_state(int d3d, int m565)
{
    memset(table, 0xEE, sizeof table);
    g_count = g_flag20 = g_converted = g_next = 0;
    opt_d3d = d3d;
    opt_565 = m565;
    free_calls = convert_calls = 0;
    convert_arg = NULL;
    rec_idx = 0;
}

static void build_three(void)
{
    img_header(0x12345678u, 3);
    /* 0: own palette, see-through; 1: shared + 0x20; 2: shared plain */
    img_texture(1 | 8 | 0x10, -1, 4, 2, pal_seq);
    img_texture(1 | 0x20, 0, 2, 3, NULL);
    img_texture(1 | 0x40 | 0x80, 0, 1, 1, NULL);
}

static int dump_file(const char *path)
{
    static uint8_t data[4 << 20];
    FILE *fp = fopen(path, "rb");
    size_t n;
    int32_t r, i;
    if (fp == NULL)
        return 2;
    n = fread(data, 1, sizeof data, fp);
    fclose(fp);
    reset_state(1, 0); /* D3D: palettes stay file pointers */
    r = ow_tpc_load(table, &g_count, &g_flag20, &g_converted, &g_next,
                    data, 0, &fake_ops);
    printf("ret %d count %d next %d flag20 %d\n", (int)r, (int)g_count,
           (int)g_next, (int)g_flag20);
    for (i = 0; i < g_next; i++) {
        ow_texture *t = &table[i];
        printf("%d px %ld w %d h %d pal %ld see %d conv %d pend %d own %d "
               "mode %d owner %d f40 %d f80 %d\n",
               (int)i, (long)(t->pixels - data), (int)t->width,
               (int)t->height,
               t->palette ? (long)((const uint8_t *)t->palette - data) : -1L,
               (int)t->see_through, (int)t->palette_converted,
               (int)t->convert_pending, (int)t->own_palette,
               (int)t->pixel_mode, (int)t->palette_owner,
               (int)t->flag_40, (int)t->flag_80);
    }
    (void)n;
    return 0;
}

int main(int argc, char **argv)
{
    int32_t r;
    if (argc > 1)
        return dump_file(argv[1]);

    /* layout: the hook build talks to the game's table directly */
    expect_i("sizeof texture", (int32_t)sizeof(ow_texture), 0x30);
    expect_i("offsetof palette",
             (int32_t)((char *)&table[0].palette - (char *)&table[0]), 0x0C);
    expect_i("offsetof palette_owner",
             (int32_t)((char *)&table[0].palette_owner - (char *)&table[0]),
             0x24);
    expect_i("offsetof flag_80",
             (int32_t)((char *)&table[0].flag_80 - (char *)&table[0]), 0x2C);

    /* software renderer, 565 display: alloc-conversion path */
    reset_state(0, 1);
    build_three();
    r = ow_tpc_load(table, &g_count, &g_flag20, &g_converted, &g_next,
                    img, 0, &fake_ops);
    expect_i("clear ret is timestamp", r, 0x12345678);
    expect_i("count", g_count, 3);
    expect_i("next", g_next, 3);
    expect_i("flag20 count", g_flag20, 1);
    expect_i("converted count", g_converted, 1);
    expect_i("free tracked once", free_calls, 1);
    expect_i("t0 width px", (int32_t)table[0].width, 8);
    expect_i("t0 height", (int32_t)table[0].height, 2);
    expect_p("t0 pixels", table[0].pixels, img + pix_offs[0]);
    expect_p("t0 palette converted", table[0].palette, CONVERTED_PTR);
    expect_p("convert saw file palette", convert_arg, img + pal_offs[0]);
    expect_i("t0 see-through", (int32_t)table[0].see_through, 1);
    expect_i("t0 mode 9", (int32_t)table[0].pixel_mode, 9);
    expect_i("t0 converted flag", (int32_t)table[0].palette_converted, 1);
    expect_i("t1 owner", (int32_t)table[1].palette_owner, 0);
    expect_p("t1 palette shared", table[1].palette, CONVERTED_PTR);
    expect_i("t1 width", (int32_t)table[1].width, 4);
    expect_i("t1 pending stays 0", (int32_t)table[1].convert_pending, 0);
    expect_i("t1 converted flag 0", (int32_t)table[1].palette_converted, 0);
    expect_i("t2 pending moved off", (int32_t)table[2].convert_pending, 0);
    expect_i("t2 converted flag 1", (int32_t)table[2].palette_converted, 1);
    expect_i("t2 f40 raw", (int32_t)table[2].flag_40, 0x40);
    expect_i("t2 f80 raw", (int32_t)table[2].flag_80, 0x80);
    expect_p("t2 palette shared", table[2].palette, CONVERTED_PTR);

    /* appending the same file again: returns first slot, no clearing */
    build_three();
    r = ow_tpc_load(table, &g_count, &g_flag20, &g_converted, &g_next,
                    img, 1, &fake_ops);
    expect_i("append ret first slot", r, 3);
    expect_i("append count", g_count, 6);
    expect_i("append next", g_next, 6);
    expect_i("append no extra free", free_calls, 1);
    expect_i("append owner global", (int32_t)table[4].palette_owner, 3);
    expect_p("append shared palette", table[4].palette, CONVERTED_PTR);

    /* Direct3D: conversions skipped, palettes stay in the file image */
    reset_state(1, 1);
    build_three();
    r = ow_tpc_load(table, &g_count, &g_flag20, &g_converted, &g_next,
                    img, 0, &fake_ops);
    expect_i("d3d ret", r, 0x12345678);
    expect_i("d3d no converts", convert_calls, 0);
    expect_i("d3d converted count 0", g_converted, 0);
    expect_p("d3d palette in file", table[0].palette, img + pal_offs[0]);
    expect_i("d3d mode stays", (int32_t)table[0].pixel_mode, 1);
    expect_i("d3d own conv flag 0", (int32_t)table[0].palette_converted, 0);
    expect_i("d3d shared conv flag 1", (int32_t)table[2].palette_converted, 1);
    expect_p("d3d shared palette", table[2].palette, img + pal_offs[0]);

    /* flag-0x20 own palette under software 565: in-place conversion */
    reset_state(0, 1);
    img_header(7, 1);
    rec_idx = 0;
    img_texture(1 | 8 | 0x20, -1, 1, 1, pal_seq);
    r = ow_tpc_load(table, &g_count, &g_flag20, &g_converted, &g_next,
                    img, 0, &fake_ops);
    expect_i("inplace ret", r, 7);
    expect_i("inplace no alloc convert", convert_calls, 0);
    expect_i("inplace converted count", g_converted, 0);
    expect_i("inplace mode 9", (int32_t)table[0].pixel_mode, 9);
    {
        uint16_t want0 = (uint16_t)(((pal_seq(0) & 0x7FE0u) << 1) |
                                    (pal_seq(0) & 0x1Fu));
        uint16_t got0;
        memcpy(&got0, img + pal_offs[0], 2);
        expect_i("inplace pal[0]", got0, want0);
    }

    /* non-565 software: alloc conversion without mode 9 */
    reset_state(0, 0);
    build_three();
    ow_tpc_load(table, &g_count, &g_flag20, &g_converted, &g_next,
                img, 0, &fake_ops);
    expect_p("555 palette converted", table[0].palette, CONVERTED_PTR);
    expect_i("555 mode stays 1", (int32_t)table[0].pixel_mode, 1);

    /* bad files: -1, and the clear already happened for append==0 */
    reset_state(0, 1);
    build_three();
    ow_tpc_load(table, &g_count, &g_flag20, &g_converted, &g_next,
                img, 0, &fake_ops);
    img[0] = 'X';
    r = ow_tpc_load(table, &g_count, &g_flag20, &g_converted, &g_next,
                    img, 0, &fake_ops);
    expect_i("bad magic -1", r, -1);
    expect_i("bad magic still cleared", g_count, 0);
    expect_i("bad magic freed again", free_calls, 2);
    build_three();
    put32(4, 0x42);
    r = ow_tpc_load(table, &g_count, &g_flag20, &g_converted, &g_next,
                    img, 1, &fake_ops);
    expect_i("bad version -1", r, -1);

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

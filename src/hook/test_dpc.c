/* Parity checks for dpc_fixup (0x4DD470) and mesh_relocate_textures
 * (0x4DD9C0) over synthetic .dpc buffers in file-pointer space.
 * With file arguments (in.dpc out.bin) it fixes up a real file
 * (roots in order, texture slot 7) and writes the result, for the
 * byte-compare corpus check. Exit code is failed checks. */
#include "owhook.h"
#include <stdio.h>
#include <stdlib.h>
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

static void put32(uint8_t *p, size_t at, uint32_t v) { memcpy(p + at, &v, 4); }
static void put16(uint8_t *p, size_t at, uint16_t v) { memcpy(p + at, &v, 2); }
static uint32_t get32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}

#define FB 0x80000000u /* fake file base */

static uint8_t buf[65536];
static uint32_t queue[1024];
static uint32_t LB; /* load base = (uint32_t)buf */

static uint32_t fp(size_t off) { return FB + (uint32_t)off; } /* file ptr */
static uint32_t lp(size_t off) { return LB + (uint32_t)off; } /* loaded ptr */

/* buffer layout: group@0x100 -> [mesh@0x200, heightfield@0x300],
 * mesh points at arrays @0x400/0x500/0x600, polygons at 0x600. */
static void build_synth(void)
{
    uint8_t *g, *m, *h;
    memset(buf, 0, sizeof buf);
    LB = (uint32_t)(uintptr_t)buf;
    g = buf + 0x100;
    g[0] = 1;
    g[0x14] = 2;
    put32(g, 0x18, fp(0x200));
    put32(g, 0x1C, fp(0x300));
    m = buf + 0x200;
    m[0] = 0;
    put32(m, 4, fp(0x400));
    put32(m, 8, fp(0x500));
    put32(m, 0xC, fp(0x600));
    put32(m, 0x10, 2); /* polygon count */
    /* poly0 at 0x600: 2 texcoords, len 12 words; texword after the
     * +0x10 dword's top bits (0 colour dwords): at +0x18+2*4 */
    buf[0x600] = 2;
    buf[0x602] = 12;
    put16(buf, 0x600 + 0x18 + 8, 0xFE00 | 5);
    /* poly1 at 0x600+48: no texcoords */
    buf[0x630] = 0;
    buf[0x632] = 8;
    h = buf + 0x300;
    h[0] = 15;
    put32(h, 4, fp(0x700));
    h[0xA] = 1;
    put32(h, 0xC, fp(0x200)); /* back to the mesh: already visited */
}

static int dump_file(const char *in_path, const char *out_path)
{
    static uint8_t data[8 << 20];
    static uint32_t q[8192];
    FILE *fp = fopen(in_path, "rb");
    size_t n;
    uint32_t base, roots_at, count, i, load;
    if (fp == NULL)
        return 2;
    n = fread(data, 1, sizeof data, fp);
    fclose(fp);
    (void)n;
    base = get32(data, 0xC);
    load = (uint32_t)(uintptr_t)data;
    roots_at = (get32(data, 0x14) - base) & ~3u;
    count = get32(data, roots_at);
    for (i = 0; i < count; i++) {
        uint32_t root_file = get32(data, roots_at + 4 + (size_t)i * 4);
        uint32_t root_at = load + (uint32_t)(((int32_t)(root_file - base) >> 2) << 2);
        ow_dpc_fixup(root_at, base, load, 7, q);
    }
    fp = fopen(out_path, "wb");
    if (fp == NULL)
        return 2;
    fwrite(data, 1, n, fp);
    fclose(fp);
    /* report the load base so the checker can compare pointers */
    printf("load %u\n", (unsigned)load);
    return 0;
}

int main(int argc, char **argv)
{
    uint16_t tw;
    if (argc > 2)
        return dump_file(argv[1], argv[2]);

    build_synth();
    ow_dpc_fixup(lp(0x100), FB, LB, 7, queue);
    expect_i("group child0 fixed", (int32_t)get32(buf + 0x100, 0x18),
             (int32_t)lp(0x200));
    expect_i("group child1 fixed", (int32_t)get32(buf + 0x100, 0x1C),
             (int32_t)lp(0x300));
    expect_i("group visited", buf[0x101], 0xFE);
    expect_i("mesh vtx fixed", (int32_t)get32(buf + 0x200, 4),
             (int32_t)lp(0x400));
    expect_i("mesh nrm fixed", (int32_t)get32(buf + 0x200, 8),
             (int32_t)lp(0x500));
    expect_i("mesh poly fixed", (int32_t)get32(buf + 0x200, 0xC),
             (int32_t)lp(0x600));
    expect_i("mesh visited", buf[0x201], 0xFE);
    memcpy(&tw, buf + 0x600 + 0x18 + 8, 2);
    expect_i("texword bumped", tw, 0xFE00 | 12);
    expect_i("hf grid fixed", (int32_t)get32(buf + 0x300, 4),
             (int32_t)lp(0x700));
    expect_i("hf child fixed", (int32_t)get32(buf + 0x300, 0xC),
             (int32_t)lp(0x200));
    expect_i("hf visited", buf[0x301], 0xFE);

    /* second fixup: visited nodes skipped, no double relocation */
    ow_dpc_fixup(lp(0x100), FB, LB, 7, queue);
    expect_i("second run stable", (int32_t)get32(buf + 0x200, 4),
             (int32_t)lp(0x400));
    memcpy(&tw, buf + 0x600 + 0x18 + 8, 2);
    expect_i("texword not double-bumped", tw, 0xFE00 | 12);

    /* slot 0: no texture relocation */
    build_synth();
    ow_dpc_fixup(lp(0x100), FB, LB, 0, queue);
    memcpy(&tw, buf + 0x600 + 0x18 + 8, 2);
    expect_i("slot0 texword kept", tw, 0xFE00 | 5);

    /* relocate alone (after a slot-0 fixup): wraps within 9 bits */
    build_synth();
    ow_dpc_fixup(lp(0x100), FB, LB, 0, queue);
    put16(buf, 0x600 + 0x18 + 8, 0xFE00 | 0x1FE);
    ow_mesh_relocate_textures(buf + 0x200, 3);
    memcpy(&tw, buf + 0x600 + 0x18 + 8, 2);
    expect_i("texword wraps 9-bit", tw, (int32_t)(0xFE00 | 1));

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

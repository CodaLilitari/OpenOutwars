/* Parity checks for model_dpc_setup (0x422170) and render_set_shift
 * (0x4DF84C) over synthetic .dpc headers and fake ops. With a file
 * argument it runs the setup with recording fake ops and prints the
 * per-root decisions, for the corpus check. Exit = failed checks. */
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

#define FB 0x80000000u

/* recording fakes */
static char logbuf[2048];
static int shift_seen[8], shift_n;
static void logev(const char *s) { strcat(logbuf, s); }

static void fake_bad(void) { logev("bad;"); }
static void fake_shift(int32_t s)
{
    shift_seen[shift_n++] = s;
    logev("shift;");
}
static char part_pool[4][0x100];
static int part_i;
static void *fake_alloc(void)
{
    logev("alloc;");
    return part_pool[part_i++];
}
static void fake_link(void *p) { (void)p; logev("link;"); }
static void fake_reg(void *p) { (void)p; logev("reg;"); }
static uint32_t setnode_vals[8];
static int setnode_n;
static void fake_setnode(void *p, uint32_t node_addr)
{
    (void)p;
    setnode_vals[setnode_n++] = node_addr;
    logev("setnode;");
}
static uint32_t fixup_bases[8];
static int fixup_n;
static void fake_fixup(uint8_t *root, uint32_t base, uint16_t slot)
{
    (void)root;
    (void)slot;
    fixup_bases[fixup_n++] = base;
    logev("fixup;");
}
static void fake_walk(uint8_t *root, int32_t shift)
{
    (void)root;
    (void)shift;
    logev("walk;");
}
static const ow_model_ops fake_ops = {
    fake_bad, fake_shift, fake_alloc, fake_link,
    fake_reg, fake_setnode, fake_fixup, fake_walk
};

void shift_case(void);
void env_cases(void);

static uint8_t data[4096];

/* header + root list at 0x100, roots at 0x200 (id a) and 0x300 (id b) */
static void build_file(int id_a, int id_b, int bad_magic)
{
    memset(data, 0, sizeof data);
    memcpy(data, bad_magic ? "XXXX" : "DCPM", 4);
    put32(data, 4, 0x43);
    put32(data, 8, 999);
    put32(data, 0xC, FB);
    put32(data, 0x10, 3); /* header shift */
    put32(data, 0x14, FB + 0x100);
    put32(data, 0x100, 2);
    put32(data, 0x104, FB + 0x200);
    put32(data, 0x108, FB + 0x300);
    data[0x200] = 1;
    put16(data, 0x202, (uint16_t)id_a);
    data[0x300] = 1;
    put16(data, 0x302, (uint16_t)id_b);
    logbuf[0] = '\0';
    shift_n = part_i = setnode_n = fixup_n = 0;
}

static int dump_file(const char *path)
{
    static uint8_t file_data[8 << 20];
    FILE *fp = fopen(path, "rb");
    size_t n;
    if (fp == NULL)
        return 2;
    n = fread(file_data, 1, sizeof file_data, fp);
    fclose(fp);
    (void)n;
    logbuf[0] = '\0';
    shift_n = part_i = setnode_n = fixup_n = 0;
    ow_model_dpc_setup(file_data, 7, &fake_ops);
    printf("log %s\n", logbuf);
    {
        uint32_t base = get32(file_data, 0xC);
        uint32_t roots = (get32(file_data, 0x14) - base) & ~3u;
        uint32_t count = get32(file_data, roots);
        uint32_t i;
        printf("roots %d shift %d\n", (int)count, shift_n ? shift_seen[0] : -1);
        for (i = 0; i < count; i++)
            printf("root %d at %u\n", (int)i,
                   (unsigned)(get32(file_data, roots + 4 + (size_t)i * 4) -
                              (uint32_t)(uintptr_t)file_data));
        for (i = 0; i < (uint32_t)setnode_n; i++)
            printf("partnode %u\n",
                   (unsigned)(setnode_vals[i] -
                              (uint32_t)(uintptr_t)file_data));
    }
    return 0;
}

static void obj_cases(void);

int main(int argc, char **argv)
{
    if (argc > 1)
        return dump_file(argv[1]);

    obj_cases();

    /* ids 5 (direct) and 2810 (part): order shift, fixup+walk,
     * then alloc/link/reg/setnode + fixup+walk */
    build_file(5, 2810, 0);
    ow_model_dpc_setup(data, 7, &fake_ops);
    expect_i("setup log",
             strcmp(logbuf,
                    "shift;fixup;walk;alloc;link;reg;setnode;fixup;walk;"), 0);
    expect_i("setup shift val", shift_n ? shift_seen[0] : -1, 3);
    expect_i("root0 relocated", (int32_t)get32(data, 0x104),
             (int32_t)(uintptr_t)(data + 0x200));
    expect_i("root1 relocated", (int32_t)get32(data, 0x108),
             (int32_t)(uintptr_t)(data + 0x300));
    expect_i("part got root1", (int32_t)setnode_vals[0],
             (int32_t)(uintptr_t)(data + 0x300));
    expect_i("fixup bases", (int32_t)fixup_bases[0], (int32_t)FB);

    /* id 0 also takes the part path; id 9 does not */
    build_file(0, 9, 0);
    ow_model_dpc_setup(data, 7, &fake_ops);
    expect_i("id0 part log",
             strcmp(logbuf,
                    "shift;alloc;link;reg;setnode;fixup;walk;fixup;walk;"), 0);

    /* bad magic: dialog op runs, setup ploughs on */
    build_file(5, 5, 1);
    ow_model_dpc_setup(data, 7, &fake_ops);
    expect_i("bad magic log",
             strcmp(logbuf, "bad;shift;fixup;walk;fixup;walk;"), 0);

    /* bad version likewise */
    build_file(5, 5, 0);
    put32(data, 4, 0x42);
    logbuf[0] = '\0';
    ow_model_dpc_setup(data, 7, &fake_ops);
    expect_i("bad version log",
             strcmp(logbuf, "bad;shift;fixup;walk;fixup;walk;"), 0);

    /* zero roots */
    build_file(5, 5, 0);
    put32(data, 0x100, 0);
    logbuf[0] = '\0';
    ow_model_dpc_setup(data, 7, &fake_ops);
    expect_i("zero roots log", strcmp(logbuf, "shift;"), 0);

    shift_case();
    env_cases();

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

/* render_set_shift with distinct recorders */
static int32_t sg;
static char notify_order[8];
static void na(int32_t s) { (void)s; strcat(notify_order, "a"); }
static void nb(int32_t s) { (void)s; strcat(notify_order, "b"); }
static void nc(int32_t s) { (void)s; strcat(notify_order, "c"); }
void shift_case(void)
{
    ow_shift_ops ops;
    ops.notify_a = na;
    ops.notify_b = nb;
    ops.notify_c = nc;
    sg = -1;
    notify_order[0] = '\0';
    ow_render_set_shift(&sg, 7, &ops);
    expect_i("shift stored", sg, 7);
    expect_i("notify order", strcmp(notify_order, "abc"), 0);
}

/* environment setup fakes */
static int pre_calls;
static uint8_t *extra_seen;
static void fake_pre(void) { pre_calls++; logev("pre;"); }
static uint8_t *fake_load_env(void)
{
    logev("load;");
    return data;
}
static void fake_extra(uint8_t *extra)
{
    extra_seen = extra;
    logev("extra;");
}
static const ow_env_ops fake_env_ops = {
    fake_pre, fake_load_env, fake_extra, fake_shift, fake_alloc,
    fake_link, fake_reg, fake_setnode, fake_fixup, fake_walk
};

void env_cases(void)
{
    uint8_t *env_data = NULL;
    uint32_t env_base = 0;
    uint32_t got;

    build_file(1, 2810, 0);
    put32(data, 0x1C, FB + 0x400);
    pre_calls = 0;
    extra_seen = (uint8_t *)1;
    ow_environment_dpc_setup(0, &env_data, &env_base, &fake_env_ops);
    expect_i("env log small arg",
             strcmp(logbuf,
                    "pre;load;shift;extra;fixup;walk;"
                    "alloc;link;reg;setnode;fixup;walk;"), 0);
    expect_i("env extra null small", extra_seen == NULL, 1);
    expect_i("env data stored", env_data == data, 1);
    expect_i("env base stored", (int32_t)env_base, (int32_t)FB);
    memcpy(&got, part_pool[0] + 0xF4, 4);
    expect_i("env part f4 field", (int32_t)got, (int32_t)0xFFF06000u);

    build_file(1, 2810, 0);
    put32(data, 0x1C, FB + 0x400);
    pre_calls = 0;
    extra_seen = NULL;
    ow_environment_dpc_setup(0x40000000, &env_data, &env_base,
                             &fake_env_ops);
    expect_i("env extra relocated", extra_seen == data + 0x400, 1);

    build_file(1, 2810, 0);
    put32(data, 0x1C, 0);
    extra_seen = (uint8_t *)1;
    ow_environment_dpc_setup(0x40000000, &env_data, &env_base,
                             &fake_env_ops);
    expect_i("env extra null zero field", extra_seen == NULL, 1);
}

/* ---- object spawn cases ---- */
static uint8_t obj_recs[32 * 12];
static uint8_t obj_node[0x100];
static uint8_t obj_flags[64];
static uint8_t obj_cy[32];
static int32_t obj_count;
static int obj_allocs, obj_links, obj_mat3;
static ow_obj_globals OG;

static void *obj_fake_alloc(void)
{
    obj_allocs++;
    return obj_node;
}
static void obj_fake_link(void *part)
{
    (void)part;
    obj_links++;
}
static int32_t obj_fake_regs(uint32_t va, ow_cb_args *a)
{
    (void)a;
    if (va == 0x4C5DB0)
        obj_mat3++;
    return 0;
}
static const ow_obj_ops obj_ops = {
    obj_fake_alloc, obj_fake_link, obj_fake_regs
};
static uint32_t obj_rd32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}

static void obj_cases(void)
{
    static const int32_t pos[3] = {100, 200, 300};
    static const uint16_t ang[3] = {10, 20, 30};
    memset(obj_recs, 0, sizeof obj_recs);
    memset(obj_node, 0, sizeof obj_node);
    memset(obj_flags, 0, sizeof obj_flags);
    memset(obj_cy, 0, sizeof obj_cy);
    obj_count = 0;
    obj_allocs = obj_links = obj_mat3 = 0;
    OG.records = obj_recs;
    OG.count = &obj_count;
    OG.flag_block = obj_flags;
    OG.cyball_block = obj_cy;
    expect_i("obj create idx",
             ow_object_create(0x123, pos, ang, &OG, &obj_ops), 0);
    expect_i("obj count", obj_count, 1);
    expect_i("obj rec type", (int32_t)obj_rd32(obj_recs, 0), 0x123);
    expect_i("obj rec mid zero", (int32_t)obj_rd32(obj_recs, 4), 0);
    expect_i("obj node pos", (int32_t)obj_rd32(obj_node, 0xF0), 200);
    expect_i("obj node angle", (int16_t)obj_rd32(obj_node, 0xE4), 10);
    expect_i("obj calls", obj_allocs == 1 && obj_links == 1
             && obj_mat3 == 1, 1);
    expect_i("obj flag blue",
             ow_ctf_flag_create(0, pos, ang, &OG, &obj_ops), 1);
    expect_i("obj flag type", (int32_t)obj_rd32(obj_recs + 12, 0),
             0xAFA);
    expect_i("obj flag slot", (int32_t)obj_rd32(obj_flags, 0x28), 1);
    expect_i("obj flag pos saved", (int32_t)obj_rd32(obj_flags, 4),
             200);
    expect_i("obj cyball",
             ow_cyball_create(pos, ang, &OG, &obj_ops), 2);
    expect_i("obj cyball type", (int32_t)obj_rd32(obj_recs + 24, 0),
             0xAF2);
    expect_i("obj cyball last", (int32_t)obj_rd32(obj_cy, 0x1C), 2);
    expect_i("obj cyball word", (int16_t)obj_rd32(obj_cy, 0x14), 10);
    obj_count = 0x20;
    expect_i("obj full",
             ow_object_create(0x123, pos, ang, &OG, &obj_ops), -1);
}

/* Parity checks for file_read_into (0x4CE6C8) and world_load_ramps
 * (0x4EC994) over fake file ops and synthetic .GPC/.RPC images.
 * With two file arguments (gpc rpc) it loads the pair through the
 * real cores and prints counts plus FNV hashes of the copied
 * regions, for the corpus cross-check against tools/ramp_tool.py.
 * Exit code is the number of failed checks. */
#include "owhook.h"
#include <math.h>
#include <stdarg.h>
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

static uint32_t fnv(const uint8_t *p, size_t n)
{
    uint32_t h = 2166136261u;
    size_t i;
    for (i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

/* ---- fake file layer for file_read_into ---- */
static const uint8_t *served_data;
static uint32_t served_size;
static int open_fail, open_calls, os_reads, os_closes;
static int32_t got_prompt, got_allow5, got_stack;
static uint8_t os_scratch[256];

static uintptr_t fake_open(const char *path, uint32_t *size_out,
                           int32_t prompt, int32_t allow_type5,
                           int32_t stack_flag)
{
    (void)path;
    open_calls++;
    got_prompt = prompt;
    got_allow5 = allow_type5;
    got_stack = stack_flag;
    if (open_fail)
        return (uintptr_t)-1;
    *size_out = served_size;
    return 0x7777;
}

static uint32_t fake_read(uintptr_t handle, void *buf, uint32_t size)
{
    (void)handle;
    os_reads++;
    memcpy(buf, served_data, size <= served_size ? size : served_size);
    return size <= served_size ? size : served_size;
}

static void fake_close(uintptr_t handle)
{
    (void)handle;
    os_closes++;
}

static const ow_file_ops fake_file_ops = {
    fake_open, fake_read, fake_close
};

/* archive-branch opener: hands back a prepared slot */
static ow_ff_slot *arc_slot;
static uintptr_t fake_open_arc(const char *path, uint32_t *size_out,
                               int32_t prompt, int32_t allow_type5,
                               int32_t stack_flag)
{
    (void)path;
    (void)prompt;
    (void)allow_type5;
    (void)stack_flag;
    *size_out = 16;
    return (uintptr_t)arc_slot;
}
static const ow_file_ops fake_arc_ops = {
    fake_open_arc, fake_read, fake_close
};

/* ---- synthetic world + ramp files ---- */
static uint8_t world[0xB600];
static uint8_t filebuf[0xC000];
static uint8_t gpc_img[20 + 200 * 32];
static uint8_t rpc_img[20 + 1000 * 40];
static int fatal_which, fatal_calls;
static char read_paths[256];

static void put32(uint8_t *p, size_t at, uint32_t v) { memcpy(p + at, &v, 4); }
static void put16(uint8_t *p, size_t at, uint16_t v) { memcpy(p + at, &v, 2); }
static uint32_t get32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}

static void build_pair(uint32_t groups, uint32_t ramps)
{
    size_t i;
    memset(gpc_img, 0xA0, sizeof gpc_img);
    memcpy(gpc_img, "CPMG", 4);
    put32(gpc_img, 4, 0x43);
    put32(gpc_img, 8, 111);
    put32(gpc_img, 12, 5);
    put32(gpc_img, 16, groups);
    for (i = 0; i < 200u * 32u; i++)
        gpc_img[20 + i] = (uint8_t)(i * 7 + 1);
    memset(rpc_img, 0xB0, sizeof rpc_img);
    memcpy(rpc_img, "CPMR", 4);
    put32(rpc_img, 4, 0x43);
    put32(rpc_img, 8, 111);
    put32(rpc_img, 12, 5);
    put32(rpc_img, 16, ramps);
    for (i = 0; i < 1000u * 40u; i++)
        rpc_img[20 + i] = (uint8_t)(i * 3 + 2);
}

static int32_t fake_read_into(void *buf, const char *path)
{
    strcat(read_paths, path);
    strcat(read_paths, "|");
    if (strstr(path, ".gpc") != NULL)
        memcpy(buf, gpc_img, sizeof gpc_img);
    else
        memcpy(buf, rpc_img, sizeof rpc_img);
    return 1;
}

static void fake_fatal(int32_t which)
{
    fatal_calls++;
    fatal_which = which;
}

static const ow_world_ops fake_world_ops = {fake_read_into, fake_fatal};

static void reset_world(void)
{
    memset(world, 0xEE, sizeof world);
    memset(filebuf, 0, sizeof filebuf);
    fatal_calls = 0;
    fatal_which = -1;
    read_paths[0] = '\0';
}

/* ---- ow_file_open fakes: scripted file existence + prompts ---- */
static const char *fs_exist[6];
static int fs_create_calls;
static char fs_tried[1024];
static int prompt_script[8];
static int prompt_n, prompt_i, prompt_which[8], disc_calls;

static uintptr_t fs_create(const char *path)
{
    int i;
    fs_create_calls++;
    strcat(fs_tried, path);
    strcat(fs_tried, "|");
    for (i = 0; fs_exist[i] != NULL; i++)
        if (strcmp(path, fs_exist[i]) == 0)
            return 0x4242;
    return (uintptr_t)-1;
}
static uint32_t fs_size(uintptr_t h) { return h == (uintptr_t)-1 ? 0xFFFFFFFFu : 777; }
static int32_t fs_prompt(int32_t which, const char *path)
{
    (void)path;
    prompt_which[prompt_i] = which;
    return prompt_script[prompt_i++];
}
static void fs_disc(void) { disc_calls++; }
static const ow_open_ops fs_ops = {fs_create, fs_size, fs_prompt, fs_disc};
static struct {
    int32_t count;
    const char *dirs[4];
} fs_search = {3, {"cd0", "hd", "cd1", NULL}};
static const int32_t fs_types[3] = {5, 1, 5};

static void fs_reset(void)
{
    int i;
    for (i = 0; i < 6; i++)
        fs_exist[i] = NULL;
    fs_create_calls = 0;
    fs_tried[0] = '\0';
    prompt_n = prompt_i = 0;
    disc_calls = 0;
    for (i = 0; i < 8; i++) {
        prompt_script[i] = 0;
        prompt_which[i] = 0;
    }
}

static void open_cases(void)
{
    uint32_t size;
    uintptr_t h;
    ow_ff_archive *no_current = NULL;
    uint32_t flag = 0;
    const ow_ff_search_dirs *search =
        (const ow_ff_search_dirs *)&fs_search;

    /* direct hit */
    fs_reset();
    fs_exist[0] = "x.bin";
    size = 999;
    h = ow_file_open("x.bin", &size, 1, 1, 1, &fs_ops, no_current, &flag,
                     search, fs_types);
    expect_i("open direct handle", (int32_t)h, 0x4242);
    expect_i("open direct size", (int32_t)size, 777);
    expect_i("open direct tried", strcmp(fs_tried, "x.bin|"), 0);

    /* search dirs: type-5 skipped unless allowed */
    fs_reset();
    fs_exist[0] = "cd1\\x.bin";
    h = ow_file_open("x.bin", &size, 0, 0, 0, &fs_ops, no_current, &flag,
                     search, fs_types);
    expect_i("open type5 skipped fails", (int32_t)h, -1);
    expect_i("open type5 tried", strcmp(fs_tried, "x.bin|hd\\x.bin|"), 0);
    expect_i("open fail size 0", (int32_t)size, 0);
    fs_reset();
    fs_exist[0] = "cd1\\x.bin";
    h = ow_file_open("x.bin", &size, 0, 1, 0, &fs_ops, no_current, &flag,
                     search, fs_types);
    expect_i("open type5 allowed hits", (int32_t)h, 0x4242);
    expect_i("open type5 tried order",
             strcmp(fs_tried, "x.bin|cd0\\x.bin|hd\\x.bin|cd1\\x.bin|"), 0);

    /* give-up flow: 0x13, 0x13, then 0x14 answered 2 */
    fs_reset();
    prompt_script[0] = 0;
    prompt_script[1] = 0;
    prompt_script[2] = 2;
    size = 999;
    h = ow_file_open("gone.bin", &size, 1, 1, 0, &fs_ops, no_current, &flag,
                     search, fs_types);
    expect_i("open giveup -1", (int32_t)h, -1);
    expect_i("open giveup no disc", disc_calls, 0);
    expect_i("open prompt seq 13", prompt_which[0], 0x13);
    expect_i("open prompt seq 13b", prompt_which[1], 0x13);
    expect_i("open prompt seq 14", prompt_which[2], 0x14);
    expect_i("open giveup size 0", (int32_t)size, 0);
    /* stack_flag set: prompt ids switch to 0x15, disc dialog runs,
     * and the size is re-queried on the failed handle */
    fs_reset();
    prompt_script[0] = 0;
    prompt_script[1] = 0;
    prompt_script[2] = 2;
    size = 999;
    h = ow_file_open("gone.bin", &size, 1, 1, 1, &fs_ops, no_current, &flag,
                     search, fs_types);
    expect_i("open disc -1", (int32_t)h, -1);
    expect_i("open prompt 15", prompt_which[2], 0x15);
    expect_i("open disc dialog ran", disc_calls, 1);
    expect_i("open disc size -1", (int32_t)size, -1);
    /* silent failure: prompt word 0 never prompts */
    fs_reset();
    h = ow_file_open("gone.bin", &size, 0, 1, 0, &fs_ops, no_current, &flag,
                     search, fs_types);
    expect_i("open silent -1", (int32_t)h, -1);
    expect_i("open silent no prompts", prompt_i, 0);

    /* archive branch: basename lookup in the current archive */
    {
        static ow_ff_entry entries[2];
        static ow_ff_slot slots[2];
        ow_ff_archive arc;
        memset(&arc, 0, sizeof arc);
        memset(entries, 0, sizeof entries);
        entries[0].offset = 100;
        strcpy(entries[0].name, "c.txt");
        entries[1].offset = 140;
        arc.table = entries;
        arc.count = 2;
        arc.slots = slots;
        arc.max_slots = 2;
        memset(slots, 0, sizeof slots);
        flag = 0;
        fs_reset();
        h = ow_file_open("a\\b\\c.txt", &size, 1, 1, 1, &fs_ops, &arc,
                         &flag, search, fs_types);
        expect_i("open arc slot", h == (uintptr_t)&slots[0], 1);
        expect_i("open arc flag set", (int32_t)flag, 1);
        expect_i("open arc size", (int32_t)size, 40);
        expect_i("open arc no fs tries", fs_create_calls, 0);
        /* archive miss clears the flag and falls through to the OS */
        flag = 1;
        fs_exist[0] = "a\\b\\c.txt";
        h = ow_file_open("a\\b\\c.txt", &size, 1, 1, 1, &fs_ops, &arc,
                         &flag, search, fs_types);
        expect_i("open arc second slot used first", fs_create_calls, 0);
        slots[1].in_use = 1; /* pretend both used by other handles */
        slots[0].in_use = 1;
        h = ow_file_open("a\\b\\c.txt", &size, 1, 1, 1, &fs_ops, &arc,
                         &flag, search, fs_types);
        expect_i("open arc full falls to os", (int32_t)h, 0x4242);
        expect_i("open arc miss flag 0", (int32_t)flag, 0);
    }

    /* path_split */
    {
        char dir[64], name[64];
        ow_path_split("a\\b\\c.txt", dir, name);
        expect_i("split dir", strcmp(dir, "a\\b"), 0);
        expect_i("split name", strcmp(name, "c.txt"), 0);
        ow_path_split("c.txt", dir, name);
        expect_i("split nodir", strcmp(dir, ""), 0);
        expect_i("split nodir name", strcmp(name, "c.txt"), 0);
        ow_path_split("a\\", dir, name);
        expect_i("split trailing", strcmp(name, ""), 0);
        expect_i("split trailing dir", strcmp(dir, "a"), 0);
    }
}

static int dump_pair(const char *gpc, const char *rpc)
{
    FILE *fp;
    static uint8_t gdata[20 + 200 * 32], rdata[20 + 1000 * 40];
    fp = fopen(gpc, "rb");
    if (fp == NULL)
        return 2;
    if (fread(gdata, 1, sizeof gdata, fp) < 20) { fclose(fp); return 2; }
    fclose(fp);
    fp = fopen(rpc, "rb");
    if (fp == NULL)
        return 2;
    if (fread(rdata, 1, sizeof rdata, fp) < 20) { fclose(fp); return 2; }
    fclose(fp);
    memcpy(gpc_img, gdata, sizeof gdata);
    memcpy(rpc_img, rdata, sizeof rdata);
    reset_world();
    ow_world_load_ramps(world, world, "x.gpc", "x.rpc", filebuf,
                        &fake_world_ops);
    printf("ramps %d groups %d b544 %d fatal %d gh %08x rh %08x\n",
           (int)get32(world, 0xB540), (int)get32(world, 0xB548),
           (int)get32(world, 0xB544), fatal_calls ? fatal_which : -1,
           fnv(world + 0x9C40, 0x1900), fnv(world, 0x9C40));
    return 0;
}

static void expect_str(const char *name, const char *got,
                       const char *want)
{
    if (strcmp(got, want) != 0) {
        printf("FAIL %-36s got \"%s\" want \"%s\"\n", name, got, want);
        failures++;
    } else {
        printf("ok   %-36s\n", name);
    }
}

/* ---- fog fakes + cases ---- */
static char fog_log[2048];
static int fog_mode;
static uint8_t fog_col[8];
static float fog_mean_v, fog_range_v;
static ow_fog_globals FG;

static int32_t fog_mode_fn(void) { return fog_mode; }
static int32_t fog_regs_op(uint32_t va, ow_cb_args *a)
{
    char t[128];
    switch (va) {
    case 0x4F9A90: {
        float x, y, z;
        memcpy(&x, &a->stack[0], 4);
        memcpy(&y, &a->stack[1], 4);
        memcpy(&z, &a->stack[2], 4);
        sprintf(t, "f90:%.1f,%.1f,%.1f;", (double)x, (double)y,
                (double)z);
        break;
    }
    case 0x4F0CB4: {
        float v;
        memcpy(&v, &a->stack[0], 4);
        sprintf(t, "cb4:%.1f;", (double)v);
        break;
    }
    default:
        sprintf(t, "r:%x,%d,%d,%d;", (unsigned)va, (int)a->eax,
                (int)a->edx, (int)a->ebx);
        break;
    }
    strcat(fog_log, t);
    return 0;
}
static const ow_fog_ops fog_ops = { fog_mode_fn, fog_regs_op };

static void fog_setup(void)
{
    memset(fog_col, 0, sizeof fog_col);
    fog_mean_v = 0.0f;
    fog_range_v = 0.0f;
    fog_mode = 0;
    fog_log[0] = '\0';
    FG.fog_colour = fog_col;
    FG.fog_mean = &fog_mean_v;
    FG.fog_range = &fog_range_v;
    FG.display = 777;
}

static void fog_cases(void)
{
    uint8_t r, g, b;
    fog_setup();
    ow_fog_set_enabled(1, &FG, &fog_ops);
    ow_fog_set_colour(0x11, 0x22, 0x33, &FG, &fog_ops);
    expect_i("fog colour dword", (int32_t)ow_fog_get_colour_dword(&FG),
             0x112233);
    ow_fog_get_colour(&r, &g, &b, &FG);
    expect_i("fog colour bytes", r == 0x11 && g == 0x22 && b == 0x33, 1);
    ow_fog_set_range(100.5f, &FG, &fog_ops);
    ow_fog_set_factors(1.0f, 2.0f, 3.0f, &FG, &fog_ops);
    expect_i("fog mean", fog_mean_v == 1.0f, 1);
    expect_str("fog software log", fog_log,
               "r:4f9974,1,0,0;r:4f9a60,17,34,51;r:4f9984,100,0,0;"
               "f90:1.0,2.0,3.0;");

    fog_setup();
    fog_mode = 1;
    fog_mean_v = 2.0f;
    ow_fog_set_enabled(1, &FG, &fog_ops);
    ow_fog_set_range(101.0f, &FG, &fog_ops);
    expect_str("fog d3d log", fog_log,
               "r:4f9974,1,0,0;r:4f0ce8,777,0,0;r:4f9984,50,0,0;"
               "cb4:50.5;");
    /* 0x4E7EC6 goes through the same chop helper as the clip ranges. */
    fog_setup();
    ow_fog_set_range(2.5f, &FG, &fog_ops);
    ow_fog_set_range(3.5f, &FG, &fog_ops);
    ow_fog_set_range(750.75f, &FG, &fog_ops);
    expect_str("fog truncates", fog_log,
               "r:4f9984,2,0,0;r:4f9984,3,0,0;r:4f9984,750,0,0;");
}

/* ---- settings fakes + cases ---- */
static char set_log[4096];
static uint8_t set_world[0x5000];
static int32_t set_delta, set_detail, set_fog, set_dispfirst;
static uint8_t set_key[16];
static ow_settings_globals SG;
static int set_open_fail;

static void set_tok(const char *fmt, ...)
{
    char t[256];
    va_list ap;
    va_start(ap, fmt);
    vsprintf(t, fmt, ap);
    va_end(ap);
    strcat(set_log, t);
}
static void set_call0(uint32_t va) { set_tok("c0:%x;", (unsigned)va); }
static int32_t set_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4EED00) {
        set_tok("r:%x,%d,%d;", (unsigned)va, (int)a->eax,
                (int)a->edx);
        return 5; /* display mode count */
    }
    if (va == 0x4E1194) {
        *(int32_t *)(uintptr_t)a->edx = 314;
        set_tok("mtbl;");
        return 0;
    }
    if (va == 0x4D4D90)
        set_tok("r:%x,%d,s%x;", (unsigned)va, (int)a->eax,
                (unsigned)a->stack[0]);
    else
        set_tok("r:%x,%d,%d;", (unsigned)va, (int)a->eax, (int)a->edx);
    return 0;
}
static void set_reg_init(void *key) { (void)key; set_tok("init;"); }
static int32_t set_reg_open(void *key)
{
    (void)key;
    set_tok("open;");
    return set_open_fail;
}
static int32_t set_reg_read(void *key, const char *name, int32_t *out)
{
    (void)key;
    set_tok("rd:%s;", name);
    if (strcmp(name, "Delta Side") == 0) { *out = 7; return 0; }
    if (strcmp(name, "Detail Level") == 0) { *out = 1; return 0; }
    if (strcmp(name, "Resolution Index") == 0) return 1; /* fail */
    if (strcmp(name, "Fog Enabled") == 0) return 1;    /* fail */
    return 1;
}
static void set_reg_write(void *key, const char *name, int32_t value)
{
    (void)key;
    set_tok("wr:%s=%d;", name, (int)value);
}
static void set_reg_menu(void *key, const void *data, int32_t size)
{
    (void)key;
    set_tok("menu:%d,%d;", (int)size, (int)*(const int32_t *)data);
}
static void set_reg_close(void *key) { (void)key; set_tok("close;"); }
static void set_fog_on(int32_t on) { set_tok("fogon:%d;", (int)on); }
static void set_fog_range(float range)
{
    set_tok("fogr:%.1f;", (double)range);
}
static const ow_settings_ops set_ops = {
    set_call0, set_regs, set_reg_init, set_reg_open, set_reg_read,
    set_reg_write, set_reg_menu, set_reg_close, set_fog_on,
    set_fog_range
};

static void settings_cases(void)
{
    int32_t range_i = 1000, clip_i = 801;
    memset(set_world, 0, sizeof set_world);
    set_world[0x3BAA] = 1; /* world fog byte */
    memcpy(set_world + 0x3BB0, &range_i, 4);
    memcpy(set_world + 0x3BC4, &clip_i, 4);
    set_delta = set_detail = set_fog = 0;
    set_dispfirst = 3;
    set_open_fail = 0;
    set_log[0] = '\0';
    SG.world = set_world;
    SG.delta_side = &set_delta;
    SG.detail_level = &set_detail;
    SG.fog_enabled = &set_fog;
    SG.display = 777;
    SG.display_first = &set_dispfirst;
    SG.reg_key = set_key;
    expect_i("settings load ret", ow_settings_load(&SG, &set_ops), 0);
    expect_i("settings delta", set_delta, 7);
    expect_i("settings detail kept", set_detail, 1);
    expect_i("settings fog default", set_fog, 1);
    expect_str("settings load log", set_log,
               "init;open;rd:Delta Side;rd:Detail Level;"
               "rd:Resolution Index;r:4eed00,777,0;rd:Fog Enabled;"
               "close;r:4eed00,777,0;r:4eed0c,777,4;r:4e11b0,0,7;"
               "r:4d4d80,1,0;r:4d4d78,1,0;r:4e6e80,0,0;r:4df874,2248,0;"
               "r:4f996c,1,0;r:4d4d88,1,0;r:4d4d90,0,s45ea6000;"
               "fogon:1;fogr:750.0;r:4d4dec,600,0;fogon:1;");
    set_log[0] = '\0';
    expect_i("settings save ret", ow_settings_save(&SG, &set_ops), 0);
    expect_i("settings save delta", set_delta, 314);
    expect_str("settings save log", set_log,
               "init;mtbl;open;menu:12,314;wr:Delta Side=314;"
               "wr:Detail Level=1;wr:Resolution Index=3;"
               "wr:Fog Enabled=1;close;");
    set_open_fail = 1;
    expect_i("settings open fail", ow_settings_load(&SG, &set_ops), 1);
    set_open_fail = 0;
}

int main(int argc, char **argv)
{
    if (argc > 5) {
        /* load the pair, then answer one group query */
        int32_t pt[3];
        pt[0] = atoi(argv[3]);
        pt[1] = atoi(argv[4]);
        pt[2] = atoi(argv[5]);
        if (dump_pair(argv[1], argv[2]) != 0)
            return 2;
        printf("group %d\n", (int)ow_world_group_at(world, pt));
        return 0;
    }
    if (argc > 2)
        return dump_pair(argv[1], argv[2]);

    /* file_read_into: OS branch (no current archive) */
    {
        ow_ff_archive *current = NULL;
        uint32_t flag = 0;
        int32_t r;
        static const uint8_t payload[] = "hello world";
        served_data = payload;
        served_size = 11;
        open_fail = 0;
        open_calls = os_reads = os_closes = 0;
        memset(os_scratch, 0, sizeof os_scratch);
        r = ow_file_read_into(os_scratch, "x.bin", 1, 0, 1,
                              &fake_file_ops, &current, &flag);
        expect_i("read os bytes", r, 11);
        expect_i("read os content", memcmp(os_scratch, "hello world", 11), 0);
        expect_i("read os closes", os_closes, 1);
        expect_i("open got prompt", got_prompt, 1);
        expect_i("open got allow5", got_allow5, 0);
        expect_i("open got stack", got_stack, 1);

        open_fail = 1;
        r = ow_file_read_into(os_scratch, "x.bin", 1, 1, 1,
                              &fake_file_ops, &current, &flag);
        expect_i("read open fail 0", r, 0);
        expect_i("open fail no read", os_reads, 1);
    }

    /* file_read_into: archive branch through a fake current archive */
    {
        static ow_ff_entry entries[2];
        static ow_ff_slot slot;
        static uint8_t view_data[64];
        ow_ff_archive arc;
        ow_ff_archive *current = &arc;
        uint32_t flag = 1;
        int32_t r;
        int i;
        for (i = 0; i < 64; i++)
            view_data[i] = (uint8_t)(i + 40);
        entries[0].offset = 4;
        entries[1].offset = 20;
        memset(&arc, 0, sizeof arc);
        arc.view = view_data;
        memset(&slot, 0, sizeof slot);
        slot.in_use = 1;
        slot.cursor = 4;
        slot.size = 16;
        slot.entry = &entries[0];
        arc_slot = &slot;
        os_reads = os_closes = 0;
        memset(os_scratch, 0, sizeof os_scratch);
        r = ow_file_read_into(os_scratch, "y.bin", 1, 1, 1,
                              &fake_arc_ops, &current, &flag);
        expect_i("read arc bytes", r, 16);
        expect_i("read arc content", memcmp(os_scratch, view_data + 4, 16), 0);
        expect_i("read arc no os read", os_reads, 0);
        expect_i("read arc slot freed", slot.in_use, 0);
        expect_i("read arc no os close", os_closes, 0);
        /* current set but flag 0: OS branch with the same "handle" */
        flag = 0;
        slot.in_use = 1;
        slot.cursor = 4;
        served_data = view_data;
        served_size = 16;
        r = ow_file_read_into(os_scratch, "y.bin", 1, 1, 1,
                              &fake_arc_ops, &current, &flag);
        expect_i("flag0 os read used", os_reads, 1);
        expect_i("flag0 os close used", os_closes, 1);
        expect_i("flag0 slot untouched", slot.in_use, 1);
    }

    /* world_load_ramps happy path */
    reset_world();
    build_pair(3, 7);
    ow_world_load_ramps(world, world, "a.gpc", "b.rpc", filebuf,
                        &fake_world_ops);
    expect_i("ramps count", (int32_t)get32(world, 0xB540), 7);
    expect_i("b544 zeroed", (int32_t)get32(world, 0xB544), 0);
    expect_i("groups count", (int32_t)get32(world, 0xB548), 3);
    expect_i("no fatal", fatal_calls, 0);
    expect_i("read order", strcmp(read_paths, "a.gpc|b.rpc|"), 0);
    expect_i("group bytes copied",
             memcmp(world + 0x9C40, gpc_img + 20, 0x1900), 0);
    expect_i("ramp bytes copied", memcmp(world, rpc_img + 20, 0x9C40), 0);

    /* counts at the signed limits: 200/1000 pass, 201/1001 fatal,
     * and the group count is stored BEFORE its fatal */
    reset_world();
    build_pair(200, 1000);
    ow_world_load_ramps(world, world, "a.gpc", "b.rpc", filebuf,
                        &fake_world_ops);
    expect_i("limits pass", fatal_calls, 0);
    reset_world();
    build_pair(201, 0);
    ow_world_load_ramps(world, world, "a.gpc", "b.rpc", filebuf,
                        &fake_world_ops);
    expect_i("group 201 fatal", fatal_which, OW_RAMP_ERR_GROUP_COUNT);
    expect_i("group count stored first", (int32_t)get32(world, 0xB548), 201);
    reset_world();
    build_pair(0, 1001);
    ow_world_load_ramps(world, world, "a.gpc", "b.rpc", filebuf,
                        &fake_world_ops);
    expect_i("ramp 1001 fatal", fatal_which, OW_RAMP_ERR_RAMP_COUNT);
    expect_i("ramp count stored first", (int32_t)get32(world, 0xB540), 1001);

    /* negative counts slip through the signed compare (faithful) */
    reset_world();
    build_pair(0, 0);
    put32(gpc_img, 16, 0xFFFFFFFFu);
    ow_world_load_ramps(world, world, "a.gpc", "b.rpc", filebuf,
                        &fake_world_ops);
    expect_i("negative group count passes", fatal_calls, 0);
    expect_i("negative group stored", (int32_t)get32(world, 0xB548), -1);

    /* magic/version fatals; group half completes before ramp failure */
    reset_world();
    build_pair(1, 1);
    gpc_img[0] = 'X';
    ow_world_load_ramps(world, world, "a.gpc", "b.rpc", filebuf,
                        &fake_world_ops);
    expect_i("group magic fatal", fatal_which, OW_RAMP_ERR_GROUP_MAGIC);
    reset_world();
    build_pair(1, 1);
    put32(gpc_img, 4, 0x42);
    ow_world_load_ramps(world, world, "a.gpc", "b.rpc", filebuf,
                        &fake_world_ops);
    expect_i("group version fatal", fatal_which, OW_RAMP_ERR_GROUP_VERSION);
    reset_world();
    build_pair(2, 1);
    rpc_img[1] = 'X';
    ow_world_load_ramps(world, world, "a.gpc", "b.rpc", filebuf,
                        &fake_world_ops);
    expect_i("ramp magic fatal", fatal_which, OW_RAMP_ERR_RAMP_MAGIC);
    expect_i("groups already loaded", (int32_t)get32(world, 0xB548), 2);
    reset_world();
    build_pair(1, 1);
    put32(rpc_img, 4, 0x99);
    ow_world_load_ramps(world, world, "a.gpc", "b.rpc", filebuf,
                        &fake_world_ops);
    expect_i("ramp version fatal", fatal_which, OW_RAMP_ERR_RAMP_VERSION);

    /* ---- world_group_at / world_ground_at over a synthetic world ---- */
    {
        static int16_t atan_tab[513];
        uint8_t q[0x30];
        int i;
        int32_t pt[3];
        for (i = 0; i <= 512; i++) {
            double a = atan((double)i / 512.0) * 4096.0 / 6.283185307179586;
            atan_tab[i] = (int16_t)(a + 0.5);
        }
        memset(world, 0, sizeof world);
        /* group 0: rectangle at origin, base 5000, byte1D set */
        put32(world, 0xB548, 2);
        {
            uint8_t *g = world + 0x9C40;
            put32(g, 0, 0); put32(g, 4, 0); put32(g, 8, 5000);
            put32(g, 0xC, 1000); put32(g, 0x10, 1000);
            put16(g, 0x18, 0); put16(g, 0x1A, 0);
            g[0x1D] = 1; g[0x1E] = 0;
            g += 0x20;
            /* group 1: triangle at (2000,0), base flag clear (-32000) */
            put32(g, 0, 2000); put32(g, 4, 0); put32(g, 8, 36000);
            put32(g, 0xC, 1000); put32(g, 0x10, 1000);
            put16(g, 0x18, 1); put16(g, 0x1A, 1);
            g[0x1D] = 0; g[0x1E] = 2;
        }
        /* ramp 0: flat 6000, identity frame at origin */
        {
            uint8_t *r = world;
            r[0] = 0; r[1] = 0;
            put16(r, 2, 800); put16(r, 4, 800);
            put16(r, 6, 0); put16(r, 8, 4096);
            put16(r, 0xA, 111); put16(r, 0xC, (uint16_t)-222);
            put16(r, 0xE, 333);
            put32(r, 0x10, 6000); put32(r, 0x14, 6000);
            put32(r, 0x18, 6000); put32(r, 0x1C, 6000);
            put32(r, 0x20, 0); put32(r, 0x24, 0);
        }
        /* ramp 1: annular around (2500,500), r 100..400, flat 7000 */
        {
            uint8_t *r = world + 40;
            r[0] = 2; r[1] = 0;
            put16(r, 2, 100); put16(r, 4, 400);
            put16(r, 6, 0); put16(r, 8, 2048);
            put16(r, 0xA, 7000); put16(r, 0xC, 7000);
            put16(r, 0xE, 7000); put16(r, 0x10, 7000);
            put32(r, 0x18, 2500); put32(r, 0x1C, 500);
        }

        pt[0] = 100; pt[1] = 100; pt[2] = 100000;
        expect_i("group high z g0", ow_world_group_at(world, pt), 0);
        pt[2] = -100000;
        expect_i("group low z still g0", ow_world_group_at(world, pt), 0);
        pt[0] = 2100; pt[1] = 50; pt[2] = 0;
        expect_i("group triangle in", ow_world_group_at(world, pt), 1);
        pt[0] = 2100; pt[1] = 200;
        expect_i("group triangle out fallback",
                 ow_world_group_at(world, pt), 1);
        pt[0] = 5000; pt[1] = 5000;
        expect_i("group nowhere count-1", ow_world_group_at(world, pt), 1);
        put32(world, 0xB548, 0);
        expect_i("group empty -1", ow_world_group_at(world, pt), -1);
        put32(world, 0xB548, 2);

        /* ground: flat ramp accept */
        memset(q, 0, sizeof q);
        put32(q, 0, 100); put32(q, 4, 100); put32(q, 8, 10000);
        put32(q, 0xC, 100); put32(q, 0x10, 100); put32(q, 0x14, 10000);
        expect_i("ground flat ret", ow_world_ground_at(world, q, atan_tab),
                 6000);
        expect_i("ground flat h", (int32_t)get32(q, 0x18), 6000);
        expect_i("ground flat above", (int32_t)get32(q, 0x1C), 4000);
        expect_i("ground flat found", q[0x24], 1);
        expect_i("ground flat grp word", (int16_t)get32(q, 0x22), 0);
        {
            int16_t nx, ny;
            memcpy(&nx, q + 0x26, 2);
            memcpy(&ny, q + 0x28, 2);
            expect_i("ground normal neg x", nx, -111);
            expect_i("ground normal neg y", ny, 222);
        }
        /* too low and no sweep help: stays at group base */
        memset(q, 0, sizeof q);
        put32(q, 0, 100); put32(q, 4, 100); put32(q, 8, 5000);
        put32(q, 0xC, 100); put32(q, 0x10, 100); put32(q, 0x14, 5000);
        expect_i("ground below ramp", ow_world_ground_at(world, q, atan_tab),
                 5000);
        expect_i("ground below not found", q[0x24], 0);
        /* swept accept via previous height */
        memset(q, 0, sizeof q);
        put32(q, 0, 100); put32(q, 4, 100); put32(q, 8, 5800);
        put32(q, 0xC, 100); put32(q, 0x10, 100); put32(q, 0x14, 5900);
        expect_i("ground swept ret", ow_world_ground_at(world, q, atan_tab),
                 6000);
        expect_i("ground swept flag", q[0x25], 1);
        /* annular ramp in group 1 (effective base 4000) */
        memset(q, 0, sizeof q);
        put32(q, 0, 2700); put32(q, 4, 500); put32(q, 8, 10000);
        put32(q, 0xC, 2700); put32(q, 0x10, 500); put32(q, 0x14, 10000);
        expect_i("ground annular ret", ow_world_ground_at(world, q, atan_tab),
                 7000);
        expect_i("ground annular grp", (int16_t)get32(q, 0x22), 1);
    }

    open_cases();
    fog_cases();
    settings_cases();

    {
        static uint8_t wbuf[16];
        expect_i("world get identity",
                 (int32_t)(uintptr_t)ow_world_get(wbuf),
                 (int32_t)(uintptr_t)wbuf);
    }

    {
        static uint8_t wld[0xB550];
        memset(wld, 0xEE, sizeof wld);
        ow_world_clear_ramps(wld);
        expect_i("clear ramps B540", (int32_t)get32(wld, 0xB540), 0);
        expect_i("clear ramps B544", (int32_t)get32(wld, 0xB544), 0);
        expect_i("clear ramps B548", (int32_t)get32(wld, 0xB548), 0);
        expect_i("clear ramps neighbor kept", wld[0xB53F], 0xEE);
        expect_i("clear ramps neighbor kept2", wld[0xB54C], 0xEE);
    }

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

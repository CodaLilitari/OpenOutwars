/* Parity checks for the mission loaders: read_file path/return
 * semantics, path builders (net on/off), and load_world's MPGDI
 * handle lifetime over recording fake ops. Exit = failed checks. */
#include "owhook.h"
#include <stdarg.h>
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

static void expect_str(const char *name, const char *got, const char *want)
{
    if (strcmp(got, want) != 0) {
        printf("FAIL %-36s got \"%s\" want \"%s\"\n", name, got, want);
        failures++;
    } else {
        printf("ok   %-36s\n", name);
    }
}

static char logbuf[2048];
static uint8_t backing[256];
static int32_t read_result;
static int net_on;
static char read_path[512];

static uint8_t *fake_alloc(uint32_t size)
{
    (void)size;
    strcat(logbuf, "alloc;");
    return backing;
}
static void fake_free(void *p) { (void)p; strcat(logbuf, "free;"); }
static int32_t fake_read(void *buf, const char *path)
{
    (void)buf;
    strcpy(read_path, path);
    strcat(logbuf, "read;");
    return read_result;
}
static int32_t fake_net(void) { return net_on; }
static const ow_mission_ops fake_ops = {
    fake_alloc, fake_free, fake_read, fake_net
};

/* ---- mission_load fakes ---- */
static int reset_calls;
static char msg_seen[128];
static void fake_reset(void) { reset_calls++; strcat(logbuf, "reset;"); }
static void fake_loadstr(uint32_t id, char *buf, int32_t size)
{
    (void)id;
    (void)size;
    strcpy(buf, "BADMIS");
}
static void fake_msgbox(const char *text)
{
    strcpy(msg_seen, text);
    strcat(logbuf, "msg;");
}
static const ow_mission_load_ops fake_load_ops = {
    fake_reset, fake_loadstr, fake_msgbox
};

static char g_title[300], g_code[300], g_envf[300], g_pano[300];
static char g_models[4 * 0x12C], g_units[4 * 0x12C];
static char g_maps[4][300];
static int32_t g_i32[32];
static uint8_t atm[64];
static ow_mission_load_globals G;

void ent_cases(void);
void mstart_cases(void);
void act_cases(void);
void trigupd_cases(void);
void unit_cases(void);
void unit2_cases(void);
void give_cases(void);
void pickup_cases(void);
void fx_cases(void);
void uc_cases(void);
void units_load_cases(void);
static int dump_entities(const char *path);
static uint32_t get32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}

static void setup_globals(void)
{
    memset(g_title, 0, sizeof g_title);
    memset(g_code, 0, sizeof g_code);
    memset(g_envf, 0, sizeof g_envf);
    memset(g_pano, 0, sizeof g_pano);
    memset(g_models, 0, sizeof g_models);
    memset(g_units, 0, sizeof g_units);
    memset(g_maps, 0, sizeof g_maps);
    memset(atm, 0, sizeof atm);
    G.title = g_title;
    G.multiplayer = &g_i32[0];
    G.default_codename = g_code;
    G.max_players = &g_i32[1];
    G.game_type = &g_i32[2];
    G.game_options = (uint8_t *)&g_i32[3];
    G.tech_level = &g_i32[4];
    G.environment_file = g_envf;
    G.model_file_count = &g_i32[5];
    G.model_names = g_models;
    G.unit_file_count = &g_i32[6];
    G.unit_names = g_units;
    G.time_limit = &g_i32[7];
    G.time_zero = &g_i32[8];
    G.time_flag = (uint8_t *)&g_i32[9];
    G.mission_start = (uint8_t *)&g_i32[10];
    G.bound_values = &g_i32[11];
    G.bound_types = atm;
    G.atmosphere = atm;
    G.map_files[0] = g_maps[0];
    G.map_files[1] = g_maps[1];
    G.map_files[2] = g_maps[2];
    G.map_files[3] = g_maps[3];
    G.map_z = &g_i32[17];
    G.map_dimensions = &g_i32[25];
    G.map_offset = &g_i32[27];
    G.panorama_file = g_pano;
    reset_calls = 0;
    msg_seen[0] = '\0';
    logbuf[0] = '\0';
}

/* synthetic .mis builder */
static uint8_t mis[4096];
static size_t mis_at;
static void m8(uint32_t v) { mis[mis_at++] = (uint8_t)v; }
static void m16(uint32_t v)
{
    memcpy(mis + mis_at, &v, 2);
    mis_at += 2;
}
static void m32(uint32_t v)
{
    memcpy(mis + mis_at, &v, 4);
    mis_at += 4;
}
static void mf32(float f) { memcpy(mis + mis_at, &f, 4); mis_at += 4; }
static void mpstr(const char *s)
{
    size_t n = strlen(s);
    m8((uint32_t)n);
    memcpy(mis + mis_at, s, n);
    mis_at += n;
}

static void build_mis(int v19, int bad)
{
    int i;
    mis_at = 0;
    mpstr(bad ? "Mission Builder v1.7"
              : (v19 ? "Mission Builder v1.9" : "Mission Builder v1.8"));
    mpstr("My Mission");
    m32(1);               /* multiplayer */
    mpstr("Viper");
    m32(8);               /* max players */
    m32(4);               /* game type */
    m8(0x15);             /* options */
    m32(7);               /* tech */
    m32(2); m32((uint32_t)-1); m32(5);  /* squadmates */
    m32(3);               /* suit */
    m32(10); m32(11); m32(12); m32(13); m32(14); /* weapons */
    mpstr("rag01.dpc");
    m16(1);               /* env id */
    m32(2);               /* climate */
    for (i = 0; i < 12; i++)
        m8(0xEE);         /* reserved */
    m32(2);               /* model files */
    mpstr("alpha.dpc"); m16(100);
    mpstr("beta.dpc"); m16(200);
    m32(1);               /* unit files */
    mpstr("unit1.dpc"); m16(300);
    m32(15);              /* time limit */
    m32(1000); m32(2000); /* map size */
    m32(2);               /* mission start -> byte 1 */
    for (i = 0; i < 6; i++) {
        m32((uint32_t)(1000 + i));
        m32((uint32_t)i);
    }
    /* atmosphere record 0x30 */
    m16(0x0101);
    m32(6000);
    m8(10); m8(20); m8(30);
    mf32(1.5f); mf32(2.5f); mf32(3.5f);
    m8(40); m8(50); m8(60);
    m32(7000); m32(8000); m32(9000); m32(10000);
    m32(0x12340005u);
    m32(0x56780009u);
    mpstr("rag01m1.pcx");
    if (v19) {
        mpstr("m2.pcx");
        mpstr("m3.pcx");
        mpstr("m4.pcx");
        for (i = 0; i < 8; i++)
            m32((uint32_t)(100 + i));
    }
    m32(640); m32(480);
    m32((uint32_t)-50); m32(60);
    mpstr("pano.pcx");
}

/* world ops */
static void wlog(const char *s) { strcat(logbuf, s); }
static uint32_t fake_ctx(void) { wlog("ctx;"); return 0xC0FFEE; }
static uint32_t fake_a(uint32_t ctx, uint32_t arg)
{
    char t[64];
    sprintf(t, "a(%u,%u);", (unsigned)ctx, (unsigned)arg);
    strcat(logbuf, t);
    return 0xBEEF;
}
static uint32_t fake_b(uint32_t ctx)
{
    (void)ctx;
    wlog("b;");
    return 0xF00D;
}
static void fake_c(uint32_t h, int32_t f)
{
    char t[64];
    sprintf(t, "c(%u,%d);", (unsigned)h, (int)f);
    strcat(logbuf, t);
}
static void fake_d(uint32_t ctx, uint32_t h)
{
    char t[64];
    sprintf(t, "d(%u,%u);", (unsigned)ctx, (unsigned)h);
    strcat(logbuf, t);
}
static const ow_mission_world_ops fake_wops = {
    fake_ctx, fake_a, fake_b, fake_c, fake_d
};

static int dump_load(const char *path)
{
    static uint8_t data[1 << 20];
    FILE *fp = fopen(path, "rb");
    int32_t squad[3], suit, weapons[5], climate;
    int32_t r;
    int i;
    if (fp == NULL)
        return 2;
    if (fread(data, 1, sizeof data, fp) == 0) { fclose(fp); return 2; }
    fclose(fp);
    setup_globals();
    r = ow_mission_load(data, squad, &suit, weapons, &climate, &G,
                        &fake_load_ops);
    printf("ret %d reset %d msg [%s]\n", (int)r, reset_calls, msg_seen);
    printf("title [%s] mp %d code [%s] maxp %d type %d opt %d tech %d\n",
           g_title, (int)g_i32[0], g_code, (int)g_i32[1], (int)g_i32[2],
           (int)*(uint8_t *)&g_i32[3], (int)g_i32[4]);
    printf("squad %d %d %d suit %d weapons %d %d %d %d %d climate %d\n",
           (int)squad[0], (int)squad[1], (int)squad[2], (int)suit,
           (int)weapons[0], (int)weapons[1], (int)weapons[2],
           (int)weapons[3], (int)weapons[4], (int)climate);
    printf("env [%s] models %d units %d time %d tflag %d start %d\n",
           g_envf, (int)g_i32[5], (int)g_i32[6], (int)g_i32[7],
           (int)*(uint8_t *)&g_i32[9], (int)*(uint8_t *)&g_i32[10]);
    for (i = 0; i < g_i32[5] && i < 4; i++)
        printf("model [%s]\n", g_models + (size_t)i * 0x12C);
    for (i = 0; i < g_i32[6] && i < 4; i++)
        printf("unit [%s]\n", g_units + (size_t)i * 0x12C);
    printf("bounds");
    for (i = 0; i < 6; i++)
        printf(" %d:%d", (int)g_i32[11 + i], (int)atm[i]);
    printf("\n");
    {
        float f0, f1, f2;
        uint16_t w0, w1;
        int32_t v;
        memcpy(&w0, atm + 0x30, 2);
        memcpy(&w1, atm + 0x32, 2);
        memcpy(&f0, atm + 0x10, 4);
        memcpy(&f1, atm + 0x14, 4);
        memcpy(&f2, atm + 0x18, 4);
        memcpy(&v, atm + 0xC, 4);
        printf("atm on %d range %d rgb %d %d %d pow %.9g %.9g %.9g bg %d %d %d sound %d cd %d\n",
               (int)atm[6], (int)v, (int)atm[7], (int)atm[8], (int)atm[9],
               f0, f1, f2, (int)atm[0x1C], (int)atm[0x1D], (int)atm[0x1E],
               (int)w0, (int)w1);
        memcpy(&v, atm + 0x20, 4);
        printf("atm2 clip %d ", (int)v);
        memcpy(&v, atm + 0x24, 4);
        printf("sensor %d ", (int)v);
        memcpy(&v, atm + 0x28, 4);
        printf("lrange %d ", (int)v);
        memcpy(&v, atm + 0x2C, 4);
        printf("lint %d\n", (int)v);
    }
    printf("maps [%s] [%s] [%s] [%s] pano [%s]\n", g_maps[0], g_maps[1],
           g_maps[2], g_maps[3], g_pano);
    printf("mapz");
    for (i = 0; i < 8; i++)
        printf(" %d", (int)g_i32[17 + i]);
    printf(" dims %d %d off %d %d\n", (int)g_i32[25], (int)g_i32[26],
           (int)g_i32[27], (int)g_i32[28]);
    return 0;
}

static void psf_cases(void);
static void queue_cases(void);
static void smalls_cases(void);
static void snd84_cases(void);
static void strload_cases(void);
static void eve86_cases(void);
static void snd88_cases(void);
static void snd89_cases(void);
static void sp90_cases(void);
static void misc91_cases(void);
static void sln93_cases(void);
static void stat94_cases(void);
static void rst103_cases(void);
static void fwd104_cases(void);
static void find105_cases(void);
static void sel106_cases(void);
static void snd107_cases(void);
static void nuke108_cases(void);
static void sess115_cases(void);
static void host116_cases(void);
static void pair_cases(void);
static void init119_cases(void);
static void spawn120_cases(void);
static void hit121_cases(void);
static void lead99_cases(void);
static void assets122_cases(void);
static void snd123_cases(void);
static void snd124_cases(void);
static void lt125_cases(void);
static void pl126_cases(void);
static void addr130_cases(void);
static void probe133_cases(void);
static void run139_cases(void);
static void loadscr141_cases(void);

int main(int argc, char **argv)
{
    uint8_t *slot = NULL;
    int32_t size = -9;
    char dst[256];
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc > 2)
        return dump_entities(argv[1]);
    if (argc > 1)
        return dump_load(argv[1]);

    ow_mission_alloc_buffer(&slot, &fake_ops);
    expect_i("alloc slot backing", slot == backing, 1);
    read_result = 4321;
    {
        int32_t r = ow_mission_read_file("oasis01", 0, &slot, &size,
                                         &fake_ops);
        expect_str("read path solo", read_path, "MISN\\oasis01.mis");
        expect_i("read size stored", size, 4321);
        expect_i("read ret low byte", r, (4321 & ~0xFF) | 1);
    }
    ow_mission_read_file("oasis01", 1, &slot, &size, &fake_ops);
    expect_str("read path net", read_path, "NETMISN\\oasis01.mis");
    read_result = 0;
    expect_i("read zero ret",
             ow_mission_read_file("x", 0, &slot, &size, &fake_ops), 0);
    read_result = 256;
    expect_i("read 256 ret",
             ow_mission_read_file("x", 0, &slot, &size, &fake_ops), 257);
    ow_mission_free_buffer(&slot, &fake_ops);
    expect_str("alloc/free log", logbuf,
               "alloc;read;read;read;read;free;");

    expect_str("path gpc", ow_mission_path_gpc(dst, "rag01"),
               "STRUCTS\\rag01.GPC");
    expect_str("path rpc", ow_mission_path_rpc(dst, "rag01"),
               "STRUCTS\\rag01.RPC");
    net_on = 0;
    expect_str("path wf solo", ow_mission_path_wf(dst, "m1", &fake_ops),
               "MISN\\m1.WF");
    expect_str("path dbfg solo",
               ow_mission_path_dbfg(dst, "m1", &fake_ops), "MISN\\m1d.BFG");
    net_on = 1;
    expect_str("path wf net", ow_mission_path_wf(dst, "m1", &fake_ops),
               "NETMISN\\m1.WF");
    expect_str("path fbfg net",
               ow_mission_path_fbfg(dst, "m1", &fake_ops),
               "NETMISN\\m1f.BFG");

    /* world handle lifetime */
    {
        uint32_t handle = 0;
        char want[256];
        logbuf[0] = '\0';
        ow_mission_load_world(0, &handle, &fake_wops);
        expect_str("world create log", logbuf, "ctx;a(12648430,0);");
        expect_i("world handle made", (int32_t)handle, 0xBEEF);
        logbuf[0] = '\0';
        ow_mission_load_world(1, &handle, &fake_wops);
        sprintf(want, "ctx;a(12648430,48879);b;c(61453,1);d(12648430,61453);");
        expect_str("world rebuild log", logbuf, want);
        expect_i("world handle cleared mid", (int32_t)handle, 0);
        logbuf[0] = '\0';
        ow_mission_load_world(2, &handle, &fake_wops);
        expect_str("world arg2 ctx only", logbuf, "ctx;");
    }

    /* mission_load header/env over the synthetic file */
    {
        int32_t squad[3], suit, weapons[5], climate;
        float f;
        setup_globals();
        build_mis(1, 0);
        expect_i("load v19 ret",
                 ow_mission_load(mis, squad, &suit, weapons, &climate,
                                 &G, &fake_load_ops), 1);
        expect_i("load reset once", reset_calls, 1);
        expect_str("load title", g_title, "My Mission");
        expect_i("load mp", g_i32[0], 1);
        expect_str("load codename", g_code, "Viper");
        expect_i("load maxp", g_i32[1], 8);
        expect_i("load options", *(uint8_t *)&g_i32[3], 0x15);
        expect_i("load squad1", squad[1], -1);
        expect_i("load suit", suit, 3);
        expect_i("load weapon4", weapons[4], 14);
        expect_str("load env stripped", g_envf, "rag01");
        expect_i("load climate", climate, 2);
        expect_i("load model count", g_i32[5], 2);
        expect_str("load model0", g_models, "alpha");
        expect_str("load model1", g_models + 0x12C, "beta");
        expect_str("load unit0", g_units, "unit1");
        expect_i("load time scaled", g_i32[7], 15000000);
        expect_i("load time flag", *(uint8_t *)&g_i32[9], 1);
        expect_i("load start glider", *(uint8_t *)&g_i32[10], 1);
        expect_i("load bound2", g_i32[13], 1002);
        expect_i("load bound type2", atm[2], 2);
        expect_i("load fog on", atm[6], 1);
        memcpy(&f, atm + 0x14, 4);
        expect_i("load fog pow bits", (int32_t)(f * 2), 5);
        expect_str("load map1", g_maps[1], "m2.pcx");
        expect_i("load map_z3", g_i32[20], 103);
        expect_i("load dim0", g_i32[25], 640);
        expect_i("load off0", g_i32[27], -50);
        expect_str("load pano", g_pano, "pano.pcx");

        setup_globals();
        build_mis(1, 1);
        expect_i("load bad ret",
                 ow_mission_load(mis, squad, &suit, weapons, &climate,
                                 &G, &fake_load_ops), 0);
        expect_str("load bad msg", msg_seen, "BADMIS");
        expect_i("load bad no title", g_title[0], 0);
    }

    ent_cases();
    mstart_cases();
    act_cases();
    trigupd_cases();
    unit_cases();
    unit2_cases();
    give_cases();
    pickup_cases();
    fx_cases();
    uc_cases();
    units_load_cases();
    psf_cases();
    queue_cases();
    smalls_cases();
    snd84_cases();
    strload_cases();
    eve86_cases();
    snd89_cases();
    lead99_cases();
    rst103_cases();
    fwd104_cases();
    find105_cases();
    sel106_cases();
    snd107_cases();
    nuke108_cases();
    sess115_cases();
    host116_cases();
    pair_cases();
    init119_cases();
    spawn120_cases();
    hit121_cases();
    assets122_cases();
    snd123_cases();
    snd124_cases();
    lt125_cases();
    pl126_cases();
    addr130_cases();
    probe133_cases();
    stat94_cases();
    misc91_cases();
    sln93_cases();
    sp90_cases();
    snd88_cases();
    run139_cases();
    loadscr141_cases();

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

/* ---- entities fakes + cases ---- */
static uint8_t ent_unit[512];
static int ent_creates, ent_pickups, ent_finalize;
static int32_t ent_last_create[16];
static uint8_t *ent_fake_unit_get(int32_t index)
{
    (void)index;
    return ent_unit;
}
static int32_t ent_create_ret = 3;
static int32_t ent_fake_create(ow_cb_args *a)
{
    ent_creates++;
    ent_last_create[0] = a->eax;
    ent_last_create[1] = a->edx;
    ent_last_create[2] = a->ebx;
    ent_last_create[3] = a->ecx;
    ent_last_create[4] = a->stack[0];
    ent_last_create[5] = a->stack[1];
    ent_last_create[8] = a->stack[4];
    return ent_create_ret;
}
static void ent_fake_side_op(uint32_t va, int32_t idx)
{
    char t[32];
    sprintf(t, "side%x:%d;", (unsigned)va, (int)idx);
    strcat(logbuf, t);
}
static int ent_specials;
static uint32_t ent_last_special_va;
static int32_t ent_last_special_eax;
static void ent_fake_special(uint32_t va, int32_t eax, const void *edx_ptr,
                             const void *ebx_ptr)
{
    char t[32];
    (void)edx_ptr;
    (void)ebx_ptr;
    sprintf(t, "sp%x:%d;", (unsigned)va, (int)eax);
    strcat(logbuf, t);
    ent_specials++;
    ent_last_special_va = va;
    ent_last_special_eax = eax;
}
static int32_t ent_last_pickup[3];
static void ent_fake_pickup(int32_t item, const int32_t *pos,
                            int32_t visible_range, int32_t collision_range)
{
    char t[64];
    sprintf(t, "pick%d@%d,%d,%d;", (int)item, (int)pos[0], (int)pos[1],
            (int)pos[2]);
    strcat(logbuf, t);
    ent_last_pickup[0] = item;
    ent_last_pickup[1] = visible_range;
    ent_last_pickup[2] = collision_range;
    ent_pickups++;
}
static void ent_fake_fin(void) { ent_finalize++; }
static const ow_entities_ops ent_ops = {
    fake_reset, fake_loadstr, fake_msgbox, fake_net,
    fake_net, ent_fake_unit_get, ent_fake_create, ent_fake_side_op,
    ent_fake_special, ent_fake_pickup, ent_fake_fin
};

static uint8_t eg_bytes[65536];
static ow_entities_globals EG;
static uint8_t eg_atm[64];
static int32_t eg_i[4096];

static void ent_setup(void)
{
    memset(eg_bytes, 0, sizeof eg_bytes);
    memset(ent_unit, 0, sizeof ent_unit);
    EG.text_lines = (char *)(eg_bytes + 0);
    EG.flag_count = &eg_i[0];
    EG.flag_values = eg_bytes + 2000;
    EG.counter_count = &eg_i[1];
    EG.counter_values = &eg_i[8];
    EG.trigger_count = &eg_i[2];
    EG.triggers = eg_bytes + 2100;
    EG.action_count = &eg_i[3];
    EG.actions = eg_bytes + 3200; /* 200 x 0x18 -> ..8000 */
    EG.kind6_count = eg_bytes + 9000;
    EG.nav_count = &eg_i[4];
    EG.nav_points = eg_bytes + 9100; /* 100 x 0x18 -> ..11500 */
    EG.climate = &eg_i[5];
    EG.unit_count_word = eg_bytes + 12000;
    EG.player_count = eg_bytes + 12004;
    EG.player_pos = &eg_i[64]; /* 30 x 3 -> ..153 */
    EG.player_angles = (uint16_t *)(eg_bytes + 12100);
    EG.side_lists[0] = eg_bytes + 12400;
    EG.side_lists[1] = eg_bytes + 12432;
    EG.side_lists[2] = eg_bytes + 12464;
    EG.side_counts[0] = eg_bytes + 12500;
    EG.side_counts[1] = eg_bytes + 12501;
    EG.side_counts[2] = eg_bytes + 12502;
    EG.objective = eg_bytes + 13000;
    EG.side_flags = eg_bytes + 13100;
    EG.net_bytes = eg_bytes + 13200;
    EG.scratch_orders = eg_bytes + 13300; /* 64 orders x 0x10 + count */
    EG.side_byte_a03804 = eg_bytes + 14500;
    EG.object_pos = &eg_i[256]; /* 1000 x 3 -> ..3255 */
    EG.player_start_pos = &eg_i[3264];
    EG.player_start_flag = eg_bytes + 14600;
    ent_creates = ent_pickups = ent_finalize = 0;
    ent_specials = 0;
    ent_create_ret = 3;
    logbuf[0] = '\0';
}

static void build_body_f(uint8_t uflags, uint16_t otype)
{
    int i;
    build_mis(1, 0);
    /* mis_at sits after the head the synthetic file wrote; append
     * a body there — build_mis ends at panorama, so continue. */
    for (i = 0; i < 12; i++)
        m8(0);
    mpstr("line1"); mpstr(""); mpstr("l3"); mpstr("l4"); mpstr("l5");
    m32(2);
    mpstr("flagA"); m32(1);
    mpstr("flagB"); m32(0);
    m32(1);
    mpstr("ctr"); m32(77);
    m32(1); /* triggers */
    mpstr("trig");
    m32(33); m32(1); m32(2); m32(3); m32(4);
    m32(2); /* actions */
    mpstr("act0");
    m32(0); m32(6); m32(10); m32(11); m32(12); m32(13);
    mpstr("act1");
    m32(0); m32(1); m32(20); m32(21); m32(22); m32(23);
    m32(1); /* nav */
    mpstr("Nav1");
    m32(1); m32(2); m32(3); m32(4); m32(5);
    m8(1);
    m32(1); /* objects */
    mpstr("lbl");
    mpstr("obj1.dpc");
    m16(otype);
    m32(10); m32(20); m32(30);
    m32(10); m32(20); m32(30); /* angles as dwords (words used) */
    m32(0); m32(0);
    m32(1); /* units */
    mpstr("Unit One");
    m32(4);            /* size dword */
    m32(0x02000000);   /* formation: useful byte is the top one */
    mpstr("unit1.dpc");
    m16(0x1111);       /* type */
    m32(1);            /* side */
    m32(1); m32(2); m32(3); /* pos */
    m32(30); m32(60); m32(90); /* angles */
    m32(55);           /* ammo */
    m8(uflags);        /* flags: name + side ops 2,8 + byte bit */
    m32(0); m32(0);    /* reserved */
    m32(2);            /* order count dword (low byte used) */
    m32(100); m32(4); m32(0); /* order 0 trigger/cmd/target */
    m32(7); m32(0); m32(0); m32(0); m32(0); m32(0); m32(0); m32(0); m32(0);
    m32(101); m32(5); m32(3); /* order 1: patrol route of 2 */
    m32(2); m32(9); m32(10); m32(0); m32(0); m32(0); m32(0); m32(0); m32(0);
    m32(1); /* pickups */
    m32(42); m32(100); m32(50);
    m32(1); m32(1); m32(1);
}

void ent_cases(void)
{
    setup_globals();
    ent_setup();
    build_body_f(0x1A, 0x1234);
    net_on = 0;
    expect_i("ent ret",
             ow_mission_load_entities(mis, &G, &EG, &ent_ops), 1);
    expect_str("ent text line0", EG.text_lines, "line1");
    expect_i("ent flag count", eg_i[0], 2);
    expect_i("ent flag0 val", EG.flag_values[0], 1);
    expect_i("ent counter val", eg_i[8], 77);
    expect_i("ent trig kind", EG.triggers[0], 33);
    expect_i("ent act kind6 count", *EG.kind6_count, 1);
    expect_i("ent nav x32", (int32_t)get32(EG.nav_points, 0), 32);
    expect_i("ent obj spawns", ent_specials, 1);
    expect_i("ent obj spawn va", (int32_t)ent_last_special_va, 0x42244C);
    expect_i("ent obj spawn type", ent_last_special_eax, 0x1234);
    expect_i("ent obj pos0", EG.object_pos[0], 320);
    expect_i("ent pstart flag clear", *EG.player_start_flag, 0);
    expect_i("ent creates", ent_creates, 1);
    expect_i("ent create type edx", ent_last_create[1], 0x1111);
    expect_i("ent create size ebx", ent_last_create[2], 4);
    expect_i("ent create side stk", ent_last_create[4], 1);
    expect_i("ent create form stk", ent_last_create[5], 0);
    expect_i("ent create ammo stk", ent_last_create[8], 55);
    expect_i("ent unit flags", ent_unit[0x3A], 0x1A);
    expect_str("ent unit name", (char *)ent_unit, "Unit One");
    expect_i("ent order0 cmd", ent_unit[0xA8 + 4], 4);
    expect_i("ent order1 route0", ent_unit[0xA8 + 0x10 + 7], 9);
    expect_i("ent order1 route1", ent_unit[0xA8 + 0x10 + 8], 10);
    expect_i("ent pickups", ent_pickups, 1);
    expect_i("ent pickup item", ent_last_pickup[0], 42);
    expect_i("ent pickup vis", ent_last_pickup[1], 100);
    expect_i("ent pickup col", ent_last_pickup[2], 50);
    /* per-unit finalize (0x482940) is player-path only (flags 0x20):
     * the sole call site is 0x48400B, after the player spawn record. */
    expect_i("ent finalize solo", ent_finalize, 0);
    expect_i("ent objective byte8", EG.objective[8], 1);

    /* same body, unit flagged as a player spawn (0x20) with net on */
    setup_globals();
    ent_setup();
    eg_bytes[13203] = 1; /* net dword at +3 > 0: create the player unit */
    build_body_f(0x3A, 0x1234);
    net_on = 1;
    expect_i("ent mp ret",
             ow_mission_load_entities(mis, &G, &EG, &ent_ops), 1);
    expect_i("ent mp creates", ent_creates, 1);
    expect_i("ent mp create edx", ent_last_create[1], 100);
    expect_i("ent mp unit a5", ent_unit[0xA5], 1);
    expect_i("ent mp player count", *EG.player_count, 1);
    expect_i("ent mp finalize", ent_finalize, 1);
    setup_globals();
    ent_setup();
    eg_bytes[13203] = 1;
    build_body_f(0x3A, 0x1234);
    net_on = 1;
    ent_create_ret = -1;
    expect_i("ent mp create failed",
             ow_mission_load_entities(mis, &G, &EG, &ent_ops), 1);
    expect_i("ent mp fail no unit", ent_unit[0xA5], 0);
    expect_i("ent mp fail pickups aligned", ent_pickups, 1);
    net_on = 0;

    /* player_start object (0xAF1): recorded, not spawned */
    setup_globals();
    ent_setup();
    build_body_f(0x1A, 0xAF1);
    expect_i("ent pstart ret",
             ow_mission_load_entities(mis, &G, &EG, &ent_ops), 1);
    expect_i("ent pstart no spawn", ent_specials, 0);
    expect_i("ent pstart x", EG.player_start_pos[0], 320);
    expect_i("ent pstart y", EG.player_start_pos[1], 640);
    expect_i("ent pstart z", EG.player_start_pos[2], 960);
    expect_i("ent pstart flag", *EG.player_start_flag, 1);

    /* create failure: orders still consumed (docs/handoff.md),
     * so the pickups section stays aligned */
    setup_globals();
    ent_setup();
    build_body_f(0x1A, 0x1234);
    ent_create_ret = -1;
    expect_i("ent fail ret",
             ow_mission_load_entities(mis, &G, &EG, &ent_ops), 1);
    expect_i("ent fail creates", ent_creates, 1);
    expect_i("ent fail pickups aligned", ent_pickups, 1);
    expect_i("ent fail pickup item", ent_last_pickup[0], 42);
    expect_i("ent fail unit untouched", ent_unit[0x3A], 0);
}

static int dump_entities(const char *path)
{
    static uint8_t data[1 << 20];
    FILE *fp = fopen(path, "rb");
    int32_t r;
    int i;
    if (fp == NULL)
        return 2;
    if (fread(data, 1, sizeof data, fp) == 0) { fclose(fp); return 2; }
    fclose(fp);
    setup_globals();
    ent_setup();
    r = ow_mission_load_entities(data, &G, &EG, &ent_ops);
    printf("ret %d creates %d pickups %d\n", (int)r, ent_creates,
           ent_pickups);
    printf("counts flags %d ctrs %d trig %d act %d k6 %d nav %d\n",
           (int)*EG.flag_count, (int)*EG.counter_count,
           (int)*EG.trigger_count, (int)*EG.action_count,
           (int)*EG.kind6_count, (int)*EG.nav_count);
    printf("text0 [%s] text4 [%s]\n", EG.text_lines,
           EG.text_lines + 4 * 0x81);
    for (i = 0; i < *EG.trigger_count && i < 3; i++)
        printf("trig %d %d %d %d %d\n", (int)EG.triggers[i * 0x14],
               (int)get32(EG.triggers + (size_t)i * 0x14, 4),
               (int)get32(EG.triggers + (size_t)i * 0x14, 8),
               (int)get32(EG.triggers + (size_t)i * 0x14, 0xC),
               (int)get32(EG.triggers + (size_t)i * 0x14, 0x10));
    for (i = 0; i < *EG.action_count && i < 3; i++)
        printf("act %d %d %d %d %d %d\n",
               (int)get32(EG.actions + (size_t)i * 0x18, 0),
               (int)EG.actions[i * 0x18 + 4],
               (int)get32(EG.actions + (size_t)i * 0x18, 8),
               (int)get32(EG.actions + (size_t)i * 0x18, 0xC),
               (int)get32(EG.actions + (size_t)i * 0x18, 0x10),
               (int)get32(EG.actions + (size_t)i * 0x18, 0x14));
    for (i = 0; i < *EG.nav_count && i < 3; i++)
        printf("nav %d %d %d %d %d %d\n",
               (int)get32(EG.nav_points + (size_t)i * 0x18, 0),
               (int)get32(EG.nav_points + (size_t)i * 0x18, 4),
               (int)get32(EG.nav_points + (size_t)i * 0x18, 8),
               (int)get32(EG.nav_points + (size_t)i * 0x18, 0xC),
               (int)get32(EG.nav_points + (size_t)i * 0x18, 0x10),
               (int)get32(EG.nav_points + (size_t)i * 0x18, 0x14));
    return 0;
}

/* ---- mission_start fakes + cases ---- */
static char ms_log[4096];
static uint8_t ms_world[0x4000];
static uint8_t ms_setup_buf[0x80];
static uint8_t ms_wstruct[16];
static char ms_rpc[128], ms_gpc[128];
static uint8_t *ms_gworld;
static int32_t ms_sound = 111, ms_netst = 222;
static uint8_t ms_fbyte;
static ow_mission_start_globals MSG;

static void ms_tok(const char *fmt, ...)
{
    char t[256];
    va_list ap;
    va_start(ap, fmt);
    vsprintf(t, fmt, ap);
    va_end(ap);
    strcat(ms_log, t);
}
static void ms_call0(uint32_t va) { ms_tok("c0:%x;", (unsigned)va); }
static int32_t ms_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4EC950)
        ms_tok("r:%x,%s;", (unsigned)va,
               a->eax == (int32_t)(uintptr_t)ms_wstruct ? "W" : "?");
    else if (va == 0x4B63B4)
        ms_tok("r:%x,%d,%s;", (unsigned)va, (int)a->eax,
               (const char *)(uintptr_t)a->edx);
    else if (va == 0x4B3544 && a->ebx == (int32_t)(uintptr_t)ms_rpc)
        ms_tok("r:%x,%d,rpc;", (unsigned)va, (int)a->eax);
    else
        ms_tok("r:%x,%d,%d,%d,%d;", (unsigned)va, (int)a->eax,
               (int)a->edx, (int)a->ebx, (int)a->ecx);
    return 0;
}
static int32_t ms_net(void) { return 1; }
static void ms_alloc(void) { ms_tok("alloc;"); }
static void ms_read(const char *path, int32_t net)
{
    ms_tok("read:%s,%d;", path, (int)net);
}
static void ms_ent(void) { ms_tok("ent;"); }
static void ms_free(void) { ms_tok("free;"); }
static void ms_foge(int32_t on) { ms_tok("foge:%d;", (int)on); }
static void ms_fogc(int32_t r, int32_t g, int32_t b)
{
    ms_tok("fogc:%d,%d,%d;", (int)r, (int)g, (int)b);
}
static void ms_fogr(float range) { ms_tok("fogr:%.1f;", (double)range); }
static void ms_fogf(float x, float y, float z)
{
    ms_tok("fogf:%.2f,%.2f,%.2f;", (double)x, (double)y, (double)z);
}
static void ms_assets(const uint8_t *world)
{
    (void)world;
    ms_tok("assets;");
}
static void ms_units(void) { ms_tok("units;"); }
static void ms_ramps(const void *ws, const char *gpc, const char *rpc)
{
    ms_tok("ramps:%d|%s|%s;", ws == (const void *)ms_wstruct, gpc, rpc);
}
static int32_t ms_run(void) { ms_tok("run;"); return 0xAB; }
static const ow_mission_start_ops ms_ops = {
    ms_call0, ms_regs, ms_net, ms_alloc, ms_read, ms_ent, ms_free,
    ms_foge, ms_fogc, ms_fogr, ms_fogf, ms_assets, ms_units, ms_ramps,
    ms_run
};

static void put32(uint8_t *base, size_t off, uint32_t v)
{
    memcpy(base + off, &v, 4);
}
static void putf(uint8_t *base, size_t off, float f)
{
    memcpy(base + off, &f, 4);
}

void mstart_cases(void)
{
    memset(ms_world, 0, sizeof ms_world);
    memset(ms_setup_buf, 0, sizeof ms_setup_buf);
    ms_log[0] = '\0';
    ms_gworld = NULL;
    ms_fbyte = 0;
    strcpy((char *)ms_setup_buf + 0x40, "misn\\test");
    put32(ms_setup_buf, 0x60, 1); /* detail level 1 */
    strcpy((char *)ms_world, "oasis05");
    ms_world[0x30B4] = 0x5A;
    ms_world[0x3BAA] = 1;
    ms_world[0x3BAB] = 10;
    ms_world[0x3BAC] = 20;
    ms_world[0x3BAD] = 30;
    put32(ms_world, 0x3BB0, 777);
    putf(ms_world, 0x3BB4, 0.5f);
    putf(ms_world, 0x3BB8, 2.0f); /* clamps to 1.0 */
    putf(ms_world, 0x3BBC, 0.25f);
    put32(ms_world, 0x3BD4, (300u << 16) | 0xFFFBu); /* lo -5, hi 300 */
    MSG.world = ms_world;
    MSG.world_struct = ms_wstruct;
    MSG.g_world = &ms_gworld;
    MSG.startup_ptr = (const void *)(uintptr_t)0x444;
    MSG.display = 333;
    MSG.sound_state = &ms_sound;
    MSG.net_state = &ms_netst;
    MSG.net_struct = 444;
    MSG.byte_f8c2d0 = &ms_fbyte;
    MSG.rpc_path = ms_rpc;
    MSG.gpc_path = ms_gpc;
    ow_mission_start(ms_setup_buf, &MSG, &ms_ops);
    expect_str("mstart sequence", ms_log,
        "c0:4359dc;c0:42f098;c0:4117d4;c0:4521b4;c0:4265e8;c0:448ba0;"
        "c0:41d6e0;r:4ccaf8,1092,0,0,0;alloc;read:misn\\test,1;ent;"
        "free;foge:1;fogc:10,20,30;fogr:777.0;fogf:16.00,1.00,0.25;"
        "c0:46d844;r:4ee4ac,333,1,0,0;r:4efabc,333,1,0,0;c0:46d580;"
        "assets;units;r:4ec950,W;"
        "ramps:1|STRUCTS\\oasis05.GPC|STRUCTS\\oasis05.RPC;c0:435668;"
        "r:4f70d8,222,3,0,0;r:4da91c,444,0,0,0;r:4b3544,111,rpc;"
        "r:4b34e4,111,-5,300,0;r:4b63b4,111,oasis04;run;c0:4d3f64;"
        "c0:46d6b8;r:4ee4ac,333,0,300,16;r:4efabc,333,0,480,0;"
        "r:4eed54,333,640,480,16;r:4b3544,111,0,26,0;"
        "r:4b679c,111,1,26,0;r:4b34e4,111,1,26,0;r:4f70d8,222,1,0,0;"
        "r:4da91c,444,0,0,0;");
    expect_i("mstart suffix world ptr", ms_gworld == ms_wstruct, 1);
    expect_str("mstart rpc path", ms_rpc, "STRUCTS\\oasis05.RPC");
    expect_str("mstart gpc path", ms_gpc, "STRUCTS\\oasis05.GPC");
    expect_i("mstart float clamped", (int32_t)get32(ms_world, 0x3BB8),
             0x3F800000);
    expect_i("mstart mission result byte", ms_setup_buf[0x5D], 0xAB);
    expect_i("mstart world byte copy", ms_fbyte, 0x5A);
}

/* ---- trigger/action engine fakes + cases ---- */
static uint8_t act_state[0x1000];
static uint8_t act_flags[32];
static int32_t act_counters[32];
static uint8_t act_trigs[8 * 0x14];
static uint8_t act_acts[8 * 0x18];
static int32_t act_ntrig, act_nact;
static char act_text[10 * 0x81];
static int32_t act_fmt[256];
static int32_t act_sound = 111;
static uint8_t act_player[0x600];
static int32_t act_sndid, act_sndid2;
static void *act_sndslot;
static uint8_t act_sndpos[16];
static const uint8_t act_posa[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
static uint8_t act_fca, act_fcb;
static int act_net, act_netmode, act_local;
static ow_action_globals AG;

static void act_call0(uint32_t va) { ms_tok("c0:%x;", (unsigned)va); }
static int32_t act_regs_op(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4B631C)
        ms_tok("r:%x,%d,%s,%d;", (unsigned)va, (int)a->eax,
               (const char *)(uintptr_t)a->edx, (int)a->ebx);
    else
        ms_tok("r:%x,%d,%d,%d,%d;", (unsigned)va, (int)a->eax,
               (int)a->edx, (int)a->ebx, (int)a->ecx);
    return 0;
}
static int32_t act_net_fn(void) { return act_net; }
static int32_t act_mode_fn(void) { return act_netmode; }
static int32_t act_local_fn(void) { return act_local; }
static void act_loadstr(uint32_t id, char *buf, int32_t size)
{
    (void)size;
    sprintf(buf, "STR%u", (unsigned)id);
    ms_tok("ls:%u;", (unsigned)id);
}
static void act_hud(const char *text, int32_t edx)
{
    ms_tok("hud:%s,%d;", text, (int)edx);
}
static const ow_action_ops act_ops = {
    act_call0, act_regs_op, act_net_fn, act_mode_fn, act_local_fn,
    act_loadstr, act_hud
};

static void act_setup(void)
{
    static const char *wavs[8] = {"W0", "W1", "W2", "W3",
                                  "W4", "W5", "W6", "W7"};
    int i;
    memset(act_state, 0, sizeof act_state);
    memset(act_flags, 0, sizeof act_flags);
    memset(act_counters, 0, sizeof act_counters);
    memset(act_trigs, 0, sizeof act_trigs);
    memset(act_acts, 0, sizeof act_acts);
    memset(act_text, 0, sizeof act_text);
    memset(act_fmt, 0, sizeof act_fmt);
    memset(act_player, 0, sizeof act_player);
    act_ntrig = act_nact = 0;
    act_sndid = act_sndid2 = 0;
    act_sndslot = NULL;
    act_fca = act_fcb = 0;
    act_net = act_netmode = act_local = 0;
    ms_log[0] = '\0';
    AG.state = act_state;
    AG.flag_values = act_flags;
    AG.counter_values = act_counters;
    AG.trigger_count = &act_ntrig;
    AG.triggers = act_trigs;
    AG.action_count = &act_nact;
    AG.actions = act_acts;
    AG.text_lines = act_text;
    AG.format_values = act_fmt;
    AG.sound_state = &act_sound;
    AG.player_records = act_player;
    AG.snd_id = &act_sndid;
    AG.snd_id2 = &act_sndid2;
    AG.snd_pos_slot = &act_sndslot;
    AG.snd_pos = act_sndpos;
    AG.snd_pos_a = act_posa;
    AG.snd_pos_b = act_posa;
    AG.snd_flag_ca = &act_fca;
    AG.snd_flag_cb = &act_fcb;
    for (i = 0; i < 8; i++)
        AG.end_wavs[i] = wavs[i];
}

static void mk_trig(int i, int kind, int32_t a, int32_t b, int32_t c,
                    int32_t d)
{
    uint8_t *t = act_trigs + (size_t)i * 0x14;
    t[0] = (uint8_t)kind;
    put32(t, 4, (uint32_t)a);
    put32(t, 8, (uint32_t)b);
    put32(t, 0xC, (uint32_t)c);
    put32(t, 0x10, (uint32_t)d);
    if (i >= act_ntrig)
        act_ntrig = i + 1;
}
static void mk_act(int i, int32_t trig, int kind, int32_t p0, int32_t p1,
                   int32_t p2, int32_t p3)
{
    uint8_t *a = act_acts + (size_t)i * 0x18;
    put32(a, 0, (uint32_t)trig);
    a[4] = (uint8_t)kind;
    put32(a, 8, (uint32_t)p0);
    put32(a, 0xC, (uint32_t)p1);
    put32(a, 0x10, (uint32_t)p2);
    put32(a, 0x14, (uint32_t)p3);
    if (i >= act_nact)
        act_nact = i + 1;
}
static void mk_event(uint8_t *e, int kind, int32_t a, int32_t b,
                     int32_t c, int32_t d)
{
    memset(e, 0, 0x14);
    e[0] = (uint8_t)kind;
    put32(e, 4, (uint32_t)a);
    put32(e, 8, (uint32_t)b);
    put32(e, 0xC, (uint32_t)c);
    put32(e, 0x10, (uint32_t)d);
}

void act_cases(void)
{
    uint8_t ev[0x14];
    uint8_t sw_entry[8];

    /* trigger_match matrix */
    act_setup();
    mk_trig(0, 0, 5, 1, 0, 0);
    mk_event(ev, 1, 5, 1, 0, 0);
    expect_i("match kind mismatch", ow_trigger_match(act_trigs, ev), 0);
    mk_event(ev, 0, 5, 2, 0, 0);
    expect_i("match ranged less", ow_trigger_match(act_trigs, ev), 2);
    mk_event(ev, 0, 5, 1, 0, 0);
    expect_i("match ranged equal", ow_trigger_match(act_trigs, ev), 1);
    mk_trig(0, 0, 5, 3, 0, 0);
    mk_event(ev, 0, 5, 2, 0, 0);
    expect_i("match ranged greater", ow_trigger_match(act_trigs, ev), 0);
    mk_trig(0, 7, 0, 0, 0, 0);
    mk_event(ev, 7, 9, 9, 9, 9);
    expect_i("match kind>6", ow_trigger_match(act_trigs, ev), 1);
    mk_trig(0, 4, 2, 9, 50, 0); /* counter 2 < 50 */
    mk_event(ev, 4, 2, 8, 49, 0);
    expect_i("match counter lt", ow_trigger_match(act_trigs, ev), 1);
    mk_event(ev, 4, 2, 8, 50, 0);
    expect_i("match counter lt no", ow_trigger_match(act_trigs, ev), 0);
    mk_trig(0, 4, 2, 8, 50, 0);
    expect_i("match counter eq", ow_trigger_match(act_trigs, ev), 1);
    mk_trig(0, 5, 1, 30, 0, 1); /* time, already fired */
    mk_event(ev, 5, 2, 0, 0, 0);
    expect_i("match time spent", ow_trigger_match(act_trigs, ev), 0);
    mk_trig(0, 5, 1, 30, 0, 0);
    expect_i("match time reached", ow_trigger_match(act_trigs, ev), 0);
    mk_event(ev, 5, 1, 45, 0, 0);
    expect_i("match time in min", ow_trigger_match(act_trigs, ev), 1);
    mk_trig(0, 6, 25, 0, 0, 0);
    mk_event(ev, 6, 25, 0, 0, 0);
    expect_i("match percent hit", ow_trigger_match(act_trigs, ev), 1);
    mk_event(ev, 6, 26, 0, 0, 0);
    expect_i("match percent miss", ow_trigger_match(act_trigs, ev), 0);

    /* flag set cascades through a flag trigger into a counter set */
    act_setup();
    mk_trig(0, 3, 2, 6, 0, 0);          /* flag 2 set-event */
    mk_act(0, -1, 3, 2, 3, 0, 0);       /* set flag 2 */
    mk_act(1, 0, 4, 1, 3, 77, 0);       /* on trig0: counter1 = 77 */
    ow_action_run(0, &AG, &act_ops);
    expect_i("act flag set", act_flags[2], 1);
    expect_i("act cascade counter", act_counters[1], 77);
    expect_str("act cascade log", ms_log, "r:41427c,0,0,0,0;");

    /* counter add + equality trigger fires a voice clip */
    act_setup();
    act_counters[0] = 40;
    mk_trig(0, 4, 0, 8, 50, 0);         /* counter 0 == 50 */
    mk_act(0, -1, 4, 0, 4, 10, 0);      /* counter0 += 10 */
    mk_act(1, 0, 0, 9, 1, 0, 0);        /* on trig0: voice 9 */
    ow_action_run(0, &AG, &act_ops);
    expect_i("act counter add", act_counters[0], 50);
    expect_str("act counter log", ms_log,
               "r:487a10,9,-1,0,0;r:41427c,0,0,0,0;");

    /* kinds 7, 2, 0 effects/text, 5, 6 */
    act_setup();
    mk_act(0, -1, 7, 1, 30, 0, 0);      /* countdown 1:30 */
    mk_act(1, -1, 2, 4, 1, 0, 0);       /* kill unit 4 */
    mk_act(2, -1, 2, 4, 3, 1, 0);       /* unit 4 invulnerable on */
    mk_act(3, -1, 0, 0, 2, 0, 0);       /* effect 0: nuke flag */
    mk_act(4, -1, 0, 2, 2, 0, 0);       /* effect 2: sound event 4 */
    strcpy(act_text, "HP %1 left");
    act_fmt['1'] = 42;
    mk_act(5, -1, 0, 0, 0, 0, 0);       /* text line 0 */
    memset(sw_entry, 0, sizeof sw_entry);
    sw_entry[2] = 7;                    /* switch id 7, instance 0 */
    sw_entry[6] = 5;
    put32(act_state, 0x7C, (uint32_t)(uintptr_t)sw_entry);
    act_state[0xFC] = 1;
    mk_act(6, -1, 5, 7, 0, 3, 0);       /* switch 7 inst 0 := 3 */
    mk_act(7, -1, 6, 2, 0, 0, 0);       /* bonus reached */
    ow_action_run(0, &AG, &act_ops);
    expect_i("act countdown us", (int32_t)get32(act_state, 0x104),
             90000000);
    expect_i("act countdown flag", act_state[0x108], 1);
    ow_action_run(1, &AG, &act_ops);
    ow_action_run(2, &AG, &act_ops);
    ow_action_run(3, &AG, &act_ops);
    expect_i("act nuke flag", (int32_t)get32(act_state, 0x110), 1);
    ow_action_run(4, &AG, &act_ops);
    ow_action_run(5, &AG, &act_ops);
    ow_action_run(6, &AG, &act_ops);
    expect_i("act switch value", sw_entry[7], 3);
    ow_action_run(7, &AG, &act_ops);
    expect_i("act bonus disables", act_acts[7 * 0x18 + 4], 8);
    expect_i("act bonus count", act_state[0x7A], 1);
    expect_str("act kinds log", ms_log,
               "r:414364,4,0,0,0;r:414620,4,1,0,0;r:4aec04,111,4,0,0;"
               "hud:HP 42 left,37;ls:28307;hud:STR28307,0;");

    /* end mission completed, solo */
    act_setup();
    mk_act(0, -1, 6, 0, 0, 0, 0);
    ow_action_run(0, &AG, &act_ops);
    expect_str("act end solo log", ms_log,
               "ls:28305;hud:STR28305,720;r:47ac6c,4,720,0,0;");
    expect_i("act end solo latch", (int32_t)get32(act_state, 0x2B8), 1);
    expect_i("act end solo wins", act_state[0x78], 1);
}

/* ---- triggers_update fakes + cases ---- */
static int32_t tu_now;
static int32_t tu_rands[64];
static int tu_rand_i, tu_rand_n;
static uint8_t tu_objective[16];
static int32_t tu_curplayer;
static int32_t tu_points_a[30];
static int32_t tu_points_b[10];
static int32_t tu_heights[6];
static int32_t tu_xy[2];

static int32_t tu_time_now(void) { return tu_now; }
static int32_t tu_frame_dt(void) { return 16; }
static int32_t tu_rand(void)
{
    return tu_rand_i < tu_rand_n ? tu_rands[tu_rand_i++] : 0;
}
static void tu_vcall(const uint8_t *player, int32_t kind)
{
    (void)player;
    ms_tok("vc:%d;", (int)kind);
}
static int32_t tu_regs(uint32_t va, ow_cb_args *a)
{
    ms_tok("r:%x,%d,%d,%d,%d,%d;", (unsigned)va, (int)a->eax,
           (int)a->edx, (int)a->ebx, (int)a->ecx, (int)a->stack[0]);
    return va == 0x4E7020 ? 777 : 0;
}
static void tu_call0(uint32_t va) { ms_tok("c0:%x;", (unsigned)va); }
static const ow_trigupd_ops tu_ops = {
    tu_call0, tu_regs, tu_time_now, tu_frame_dt, tu_rand, tu_vcall
};

static void tu_setup(void)
{
    int i;
    act_setup();
    memset(tu_objective, 0, sizeof tu_objective);
    tu_curplayer = 0;
    tu_rand_i = tu_rand_n = 0;
    tu_now = 0;
    for (i = 0; i < 30; i++)
        tu_points_a[i] = i + 1;
    for (i = 0; i < 10; i++)
        tu_points_b[i] = 100 + i;
    for (i = 0; i < 6; i++)
        tu_heights[i] = 5000 - i * 1000;
    tu_xy[0] = 11;
    tu_xy[1] = 22;
    AG.objective = tu_objective;
    AG.current_player = &tu_curplayer;
    AG.points_a = tu_points_a;
    AG.points_b = tu_points_b;
    AG.heights = tu_heights;
    AG.snd_pos_xy = tu_xy;
    put32(act_player, 0x24, 3200);
    put32(act_player, 0x28, 6400);
    put32(act_player, 0x2C, 9600);
}

void trigupd_cases(void)
{
    /* gated while the objective running byte is set */
    tu_setup();
    tu_objective[8] = 1;
    tu_now = 4242;
    ow_triggers_update(&AG, &act_ops, &tu_ops);
    expect_i("tu gated last-now", (int32_t)get32(tu_objective, 0), 4242);
    expect_str("tu gated log", ms_log, "");

    /* clock advance + per-second time trigger */
    tu_setup();
    put32(tu_objective, 0, 1000);
    tu_now = 1000 + 2500000;
    mk_trig(0, 5, 0, 2, 0, 0);          /* mission time 0:02 */
    mk_act(0, 0, 0, 7, 1, 0, 0);        /* voice 7 */
    ow_triggers_update(&AG, &act_ops, &tu_ops);
    expect_i("tu seconds", (int32_t)get32(tu_objective, 0xC), 2);
    expect_str("tu second log", ms_log,
               "r:487a10,7,-1,0,0;r:41427c,0,0,0,0;");
    expect_i("tu time spent", (int32_t)get32(act_trigs, 0x10), 1);

    /* countdown display then expiry */
    tu_setup();
    act_state[0x108] = 1;
    put32(act_state, 0x100, 0);
    put32(act_state, 0x104, 90000000);
    tu_now = 1000000;
    ow_triggers_update(&AG, &act_ops, &tu_ops);
    expect_str("tu countdown show", ms_log, "r:437420,1,29,0,0,0;");
    tu_setup();
    act_state[0x108] = 1;
    put32(act_state, 0x100, 89000000);
    put32(act_state, 0x104, 90000000);
    mk_trig(0, 5, 0, 0, 1, 0);          /* countdown trigger */
    mk_act(0, 0, 0, 3, 1, 0, 0);        /* voice 3 */
    tu_now = 2000000;
    ow_triggers_update(&AG, &act_ops, &tu_ops);
    expect_str("tu countdown expiry", ms_log,
               "r:437420,0,0,0,0,0;r:487a10,3,-1,0,0;r:41427c,0,0,0,0;");
    expect_i("tu countdown cleared", act_state[0x108], 0);

    /* nuke: first frame creates the handle, timer advances */
    tu_setup();
    put32(act_state, 0x110, 1);
    tu_rands[0] = 0; tu_rands[1] = 0; tu_rands[2] = 0; /* jitter */
    tu_rands[3] = 0;                                  /* branch: else */
    tu_rands[4] = 0;                                  /* size */
    tu_rand_n = 5; /* final sound rand reads past end -> 0 */
    ow_triggers_update(&AG, &act_ops, &tu_ops);
    expect_i("tu nuke handle", (int32_t)get32(act_state, 0x114), 777);
    expect_i("tu nuke timer", (int32_t)get32(act_state, 0x110), 17);
    expect_i("tu nuke spawn logged",
             strstr(ms_log, "r:431ec8,") != NULL, 1);
    expect_i("tu nuke create logged",
             strstr(ms_log, "r:4e7020,") != NULL, 1);

    /* lightning respawn into slot 0 */
    tu_setup();
    put32(act_state, 0x1B0, 1);
    put32(act_state, 0x3BC, 0);
    tu_rands[0] = 5;    /* new timer = 0*8 + 5 */
    tu_rands[1] = 1;    /* c = 1 */
    tu_rands[2] = 7;    /* r5 = 7 % 5 = 2 */
    tu_rands[3] = 0;    /* r3 = 0 -> second = 3, flip = c */
    tu_rand_n = 4;
    ow_triggers_update(&AG, &act_ops, &tu_ops);
    expect_i("tu bolt slot timer", (int32_t)get32(act_state, 0x3C0),
             0x78);
    expect_i("tu bolt timer", (int32_t)get32(act_state, 0x3BC), 5);
    expect_i("tu bolt x", (int32_t)get32(act_state, 0x3D0),
             (6 * 3 + 3 * 1 + 0 + 1) << 5);
    expect_i("tu bolt slot cycle", (int32_t)get32(act_state, 0x890), 1);
    expect_i("tu bolt logged",
             strstr(ms_log, "r:43852c,") != NULL, 1);

    /* comets */
    tu_setup();
    put32(act_state, 0x10C, 100);
    tu_rands[0] = 0x10; /* rand & 0xF == 0 */
    tu_rand_n = 1;
    ow_triggers_update(&AG, &act_ops, &tu_ops);
    expect_i("tu comet timer", (int32_t)get32(act_state, 0x10C), 84);
    expect_str("tu comet log", ms_log, "c0:486f60;");
}

/* ---- unit helper cases ---- */
static uint8_t un_live[4 * 0xE8];
static uint8_t un_squad[3][0x180];
static uint8_t *un_table[8];
static int32_t un_count, un_tcount;
static uint8_t un_join;

static uint8_t *un_rec(int i) { return un_live + (size_t)i * 0xE8; }

static void un_setup(void)
{
    int i;
    act_setup();
    memset(un_live, 0, sizeof un_live);
    memset(un_squad, 0, sizeof un_squad);
    un_count = 3;
    un_tcount = 3;
    un_join = 0;
    for (i = 0; i < 3; i++)
        un_table[i] = un_squad[i];
    AG.live_units = un_live;
    AG.live_unit_count = &un_count;
    AG.live_table = un_table;
    AG.live_table_count = &un_tcount;
    AG.join_flag = &un_join;
    /* unit 0: mis index 4, squad first 0 count 2, 3 orders */
    un_rec(0)[0x20] = 4;
    un_rec(0)[0x39] = 2;
    un_rec(0)[0xA6] = 3;
    un_rec(0)[0xA7] = 0;
    put32(un_rec(0), 0xA8 + 0 * 0x10, 9);
    put32(un_rec(0), 0xA8 + 1 * 0x10, 7);
    put32(un_rec(0), 0xA8 + 2 * 0x10, 7);
    put32(un_rec(0), 0x98, 55);
    put32(un_rec(0), 0xA0, 66);
    /* unit 1: another index, one order (skipped by orders scan) */
    un_rec(1)[0x20] = 5;
    un_rec(1)[0xA6] = 1;
    put32(un_rec(1), 0xA8, 7);
    /* unit 2: duplicate mis index 4 (find takes the last) */
    un_rec(2)[0x20] = 4;
    un_rec(2)[0x39] = 1;
    put32(un_rec(2), 0x3C, 2); /* squad first word at +0x3C */
    un_rec(2)[0xA6] = 0;
    /* health words on squad members */
    put32(un_squad[0], 0x20, 90);
    put32(un_squad[1], 0x20, 30);
    put32(un_squad[2], 0x20, 12);
    un_squad[0][0x46] = 9;
}

void unit_cases(void)
{
    un_setup();
    expect_i("unit get stride",
             ow_unit_get(2, &AG) == un_live + 2 * 0xE8, 1);
    expect_i("live at oob", ow_live_unit_at(3, &AG) == NULL, 1);
    expect_i("live at ok", ow_live_unit_at(1, &AG) == un_squad[1], 1);

    /* orders_on_trigger: last matching order wins, wakes squad */
    ow_orders_on_trigger(7, &AG);
    expect_i("orders current", un_rec(0)[0xA7], 2);
    expect_i("orders timer a", (int32_t)get32(un_rec(0), 0x98), 0);
    expect_i("orders timer b", (int32_t)get32(un_rec(0), 0xA0), 0);
    expect_i("orders wake a", un_squad[0][0x46], 0);
    expect_i("orders wake a2", un_squad[0][0x169], 1);
    expect_i("orders wake b2", un_squad[1][0x169], 1);
    expect_i("orders squad lim", un_squad[2][0x169], 0);
    /* already current: second fire is a no-op for unit 0 */
    put32(un_rec(0), 0x98, 55);
    ow_orders_on_trigger(7, &AG);
    expect_i("orders already cur", (int32_t)get32(un_rec(0), 0x98), 55);

    /* squad byte ops use the last mis-index match (unit 2) */
    ow_unit_set_invulnerable(4, 1, &AG);
    expect_i("invuln last match", un_squad[2][0x44], 1);
    expect_i("invuln squad scope", un_squad[0][0x44], 0);
    ow_unit_set_unarmed(4, 1, &AG);
    expect_i("unarmed byte", un_squad[2][0x45], 1);
    ow_unit_set_wounded(4, &AG);
    expect_i("wounded third a", (int16_t)get32(un_squad[2], 0x20), 4);
    expect_i("wounded third b", (int16_t)(get32(un_squad[2], 0x20) >> 16),
             4);
    ow_unit_join_player(4, &AG);
    expect_i("join flag global", un_join, 4);
    expect_i("join unit a", un_rec(0)[0xA5], 1);
    expect_i("join unit b", un_rec(2)[0xA5], 1);
    expect_i("join unit other", un_rec(1)[0xA5], 0);
}

/* ---- activate/kill/give fakes + cases ---- */
static uint8_t un_slots[0x30];
static uint8_t un_players[8 * 0x48E4];
static uint8_t un_link[0x20];

static int give_gate;
static uint8_t give_bufs[8][16];
static int32_t un2_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4739F8) {
        ms_tok("gate:%d;", (int)a->edx);
        return give_gate;
    }
    if (va == 0x441754) {
        ms_tok("h:%d,%d;", (int)a->edx, (int)a->ebx);
        return 0;
    }
    if (va == 0x4740E4) {
        int i;
        int idx = -1;
        for (i = 0; i < 8; i++)
            if (a->edx == (int32_t)(uintptr_t)give_bufs[i])
                idx = i;
        ms_tok("ann:%d;", idx);
        return 0;
    }
    if (va == 0x4335E4) {
        int32_t *out = (int32_t *)(uintptr_t)a->ecx;
        out[0] = a->edx * 10 + 1;
        out[1] = 2;
        out[2] = 3;
        ms_tok("form:%d,%d,%d;", (int)a->eax, (int)a->edx,
               (int)a->ebx);
    } else if (va == 0x431EC8) {
        ms_tok("r:%x,%d,%d;", (unsigned)va, (int)a->edx, (int)a->ebx);
    } else if (va == 0x473B9C) {
        ms_tok("give:%d;", (int)a->edx);
    } else {
        ms_tok("r:%x,%d,%d;", (unsigned)va, (int)a->eax, (int)a->edx);
    }
    return 0;
}
static void un2_call0(uint32_t va) { ms_tok("c0:%x;", (unsigned)va); }
static void un2_vca(const uint8_t *live)
{
    ms_tok("vcA:%d;", (int)(live - &un_squad[0][0]) / 0x180);
}
static void un2_vck(const uint8_t *live, int32_t member,
                    const uint8_t *unit)
{
    (void)unit;
    ms_tok("vcK:%d,%d;", (int)(live - &un_squad[0][0]) / 0x180,
           (int)member);
}
static const ow_unit_ops un2_ops = {
    un2_call0, un2_regs, un2_vca, un2_vck
};

void unit2_cases(void)
{
    /* activate with parent release */
    un_setup();
    un_rec(2)[0x20] = 9; /* unit 0 is the unique mis-4 here */
    memset(un_slots, 0, sizeof un_slots);
    AG.slot_owners = un_slots;
    un_rec(0)[0x3F] = 1;
    un_rec(0)[0x30] = 2; /* parent = live unit 2 */
    un_slots[3] = 2;
    put32(un_squad[2], 4, (uint32_t)(uintptr_t)un_link);
    put32(un_link, 0xC, 9);
    put32(un_squad[0], 4, (uint32_t)(uintptr_t)un_link);
    ow_unit_activate(4, &AG, &un2_ops);
    expect_i("act2 parent link cleared", (int32_t)get32(un_link, 0xC),
             1); /* cleared by release, set by spawn below */
    expect_i("act2 slot freed", un_slots[3], 0xFF);
    expect_i("act2 parent flag", un_rec(2)[0x3F], 0);
    expect_i("act2 parent word", (int16_t)(get32(un_rec(2), 0x40) >> 16),
             0x5A);
    expect_i("act2 active byte", un_rec(0)[0x40], 1);
    expect_i("act2 order reset", un_rec(0)[0xA7], 0);
    expect_i("act2 pos x0", (int32_t)get32(un_squad[0], 0x24), 1);
    expect_i("act2 pos x1", (int32_t)get32(un_squad[1], 0x24), 11);
    expect_i("act2 snd id", act_sndid, 0x61);
    expect_str("act2 log", ms_log,
               "r:452244,0,0;vcA:0;form:0,0,960;r:431ec8,1056,21;"
               "r:4ae6b4,0,0;r:452244,1,0;vcA:1;form:0,1,960;"
               "r:431ec8,1056,21;r:4ae6b4,0,0;");

    /* kill: only living members get the vcall */
    un_setup();
    un_rec(2)[0x20] = 9;
    put32(un_squad[1], 0x20, 0);
    ow_unit_kill(4, &AG, &un2_ops);
    expect_str("kill log", ms_log, "vcK:0,0;");

    /* give item: active players only */
    un_setup();
    memset(un_players, 0, sizeof un_players);
    AG.player_records = un_players;
    un_players[1 * 0x48E4 + 0x10] = 1;
    un_players[3 * 0x48E4 + 0x10] = 1;
    {
        int i;
        for (i = 0; i < 8; i++)
            AG.item_bufs[i] = give_bufs[i];
    }
    put32(un_players + 1 * 0x48E4, 0, 1); /* remote: silent */
    put32(un_players + 3 * 0x48E4, 0, 1);
    give_gate = 1;
    ow_unit_give_item(0x9C4, &AG, &un2_ops);
    expect_str("give log", ms_log,
               "gate:2500;ann:2;gate:2500;ann:2;");
    give_gate = 0;
}

static void putw(uint8_t *base, size_t off, int v)
{
    int16_t w = (int16_t)v;
    memcpy(base + off, &w, 2);
}
static int getw(const uint8_t *base, size_t off)
{
    int16_t w;
    memcpy(&w, base + off, 2);
    return w;
}

void give_cases(void)
{
    uint8_t *rec;
    int i;
    un_setup();
    memset(un_players, 0, sizeof un_players);
    AG.player_records = un_players;
    for (i = 0; i < 8; i++)
        AG.item_bufs[i] = give_bufs[i];
    rec = un_players; /* local: dword +0 == 0 */

    putw(rec, 0x20, 100);
    putw(rec, 0x22, 100);
    expect_i("give health full",
             ow_player_give_item(rec, 0xA28, &AG, &un2_ops), 0);
    putw(rec, 0x20, 40);
    expect_i("give health ret",
             ow_player_give_item(rec, 0xA28, &AG, &un2_ops), 1);
    expect_i("give health value", getw(rec, 0x20), 90);
    expect_str("give health log", ms_log,
               "h:1,90;h:9,0;ann:0;r:4ae6b4,0,0;r:4ae6b4,0,0;");
    expect_i("give health snd", act_sndid, 0x63);
    putw(rec, 0x20, 90);
    ow_player_give_item(rec, 0xA28, &AG, &un2_ops);
    expect_i("give health clamp", getw(rec, 0x20), 100);

    ms_log[0] = '\0';
    put32(rec, 0, 1); /* remote: no sounds */
    putw(rec, 0x4604, 10);
    putw(rec, 0x4606, 40);
    expect_i("give armor ret",
             ow_player_give_item(rec, 0xA32, &AG, &un2_ops), 1);
    expect_i("give armor value", getw(rec, 0x4604), 30);
    expect_str("give armor log", ms_log, "h:1,100;h:9,30;ann:1;");

    ms_log[0] = '\0';
    put32(rec, 0, 0);
    give_gate = 0;
    expect_i("give weapon gated",
             ow_player_give_item(rec, 0x9C4, &AG, &un2_ops), 0);
    give_gate = 1;
    expect_i("give weapon ret",
             ow_player_give_item(rec, 0x9C4, &AG, &un2_ops), 1);
    expect_str("give weapon log", ms_log,
               "gate:2500;gate:2500;ann:2;r:4ae6b4,0,0;");
    expect_i("give unknown",
             ow_player_give_item(rec, 0x777, &AG, &un2_ops), 0);
    expect_i("give a50 ret",
             ow_player_give_item(rec, 0xA50, &AG, &un2_ops), 1);
    expect_i("give a50 field", (int32_t)get32(rec, 0x4624), 0x2A30);
}

/* ---- units_load fakes + cases ---- */
static uint8_t ul_world[0x5000];
static uint8_t ul_archa[0x400], ul_archb[0x400];
static uint8_t *ul_curdata;
static uint8_t ul_scratch[0x150];
static ow_units_load_globals ULG;

static void ul_call0(uint32_t va) { ms_tok("c0:%x;", (unsigned)va); }
static int32_t ul_setup6(uint32_t va, int32_t index, const int32_t vals[6])
{
    static const int32_t expected[6] = {0, 0, 0x3F800000, 0x3F800000, 0x46, 0x23};
    expect_i("units_load setup index", index, 0);
    expect_i("units_load six setup words", memcmp(vals, expected, sizeof expected), 0);
    ms_tok("s6:%x;", (unsigned)va);
    return 0;
}

static int32_t ul_regs_op(uint32_t va, ow_cb_args *a)
{
    switch (va) {
    case 0x422170:
        ms_tok("mdl:%d,%d,%d;", (int)((uint8_t *)(uintptr_t)a->eax
                                      - ul_archa),
               (int)a->edx, (int)a->ecx);
        break;
    case 0x450E78:
        ms_tok("regA:%s,%d,%d,%d;", (const char *)(uintptr_t)a->edx,
               (int)a->ebx, (int)a->ecx, (int)a->stack[0]);
        break;
    case 0x450DB8:
        ms_tok("regB:%d,%d,%d,%d;", (int)a->edx, (int)a->ebx,
               (int)a->ecx, (int)a->stack[0]);
        break;
    case 0x450E28:
        ms_tok("regX:%d;", (int)a->edx);
        break;
    case 0x47ADC0:
        ms_tok("r:%x,%d,%d;", (unsigned)va, (int)a->eax, (int)a->edx);
        return 0x12345678;
    case 0x4F31E8:
        expect_i("units_load table from getter", a->eax, 0x12345678);
        expect_i("units_load table count", a->edx, 0x1000);
        ms_tok("relocate;");
        break;
    case 0x4CD344:
        expect_i("units_load archive", a->eax, (int32_t)(uintptr_t)ul_scratch);
        expect_str("units_load filename",
                   a->edx ? (const char *)(uintptr_t)a->edx : "", "units.ff");
        expect_i("units_load slots", a->ebx, 1);
        ms_tok("open;");
        break;
    case 0x4CD2DC:
    case 0x4CE044:
    case 0x4CD534:
    case 0x4CD338:
        ms_tok("r:%x,%d;", (unsigned)va, (int)(a->eax == 0));
        break;
    default:
        ms_tok("r:%x,%d;", (unsigned)va, (int)a->eax);
        break;
    }
    return 0;
}
static void ul_probe(const char *path) { ms_tok("probe:%s;", path); }
static int32_t ul_read(void *buf, const char *path)
{
    (void)buf;
    ms_tok("read:%s;", path);
    return 100;
}
static int32_t ul_tpc(const uint8_t *data, int32_t append)
{
    (void)data;
    ms_tok("tpc:%d;", (int)append);
    return 55;
}
static const ow_units_load_ops ul_ops = {
    ul_call0, ul_regs_op, ul_probe, ul_read, ul_tpc, ul_setup6
};

void units_load_cases(void)
{
    int i;
    memset(ul_world, 0, sizeof ul_world);
    ms_log[0] = '\0';
    ul_curdata = NULL;
    strcpy((char *)ul_world, "rag01");
    put32(ul_world, 0x13C, 1);
    strcpy((char *)(ul_world + 0x144), "mod1");
    put32(ul_world, 0x140, 1);
    strcpy((char *)(ul_world + 0xAA4), "unit1");
    strcpy((char *)(ul_world + 0x3BD8), "misA");
    for (i = 0; i < 12; i++)
        put32(ul_world, 0x4088 + (size_t)i * 4, (uint32_t)(101 + i));
    ULG.world = ul_world;
    ULG.arch_a = ul_archa;
    ULG.arch_b = ul_archb;
    ULG.current_data = &ul_curdata;
    ULG.ff_scratch = ul_scratch;
    ULG.empty_str = "";
    ULG.tail_obj = 999;
    ow_units_load(0, "", &ULG, &ul_ops);
    expect_str("units_load sequence", ms_log,
        "probe:STRUCTS\\rag01.tpc;read:STRUCTS\\rag01.tpc;tpc:0;"
        "probe:STRUCTS\\rag01.dpc;read:STRUCTS\\rag01.dpc;"
        "r:47adc0,100,4096;relocate;s6:4e1444;"
        "r:4e13a0,0;r:4209a0,55;"
        "probe:STRUCTS\\mod1.tpc;read:STRUCTS\\mod1.tpc;tpc:1;"
        "probe:STRUCTS\\mod1.dpc;read:STRUCTS\\mod1.dpc;"
        "mdl:100,55,100;"
        "r:4cd2dc,0;open;r:4ce044,0;"
        "probe:UNITS\\unit1.tpc;read:UNITS\\unit1.tpc;tpc:2;"
        "probe:UNITS\\unit1.dpc;read:UNITS\\unit1.dpc;"
        "mdl:200,55,100;"
        "r:4ce044,1;r:4cd534,0;"
        "regA:MISN\\misA,1,101,102;regB:109,110,111,112;"
        "regX:2;regX:3;regX:4;c0:4d4024;r:4cd338,0;");
    expect_i("units_load curdata", ul_curdata == ul_archa + 300, 1);
}

/* ---- pickup/countdown/reset cases ---- */
static uint8_t pk_recs[65 * 148];
static int32_t pk_count;
static uint8_t pk_cats[64];
static ow_pickup_globals PKG;
static int32_t pk_cdvals[3];
static int pk_reset_calls;
static int32_t pk_reset_regs(uint32_t va, ow_cb_args *a)
{
    (void)va;
    (void)a;
    pk_reset_calls++;
    return 0;
}
static const ow_reset_ops pk_rops = { pk_reset_regs };

void pickup_cases(void)
{
    static const int32_t pos[3] = {32, 64, 96};
    uint8_t misc[0x60];
    memset(pk_recs, 0, sizeof pk_recs);
    pk_count = 0;
    PKG.records = pk_recs;
    PKG.count_word = &pk_count;
    PKG.cat_table = pk_cats;
    ow_pickup_create(0x9C4, pos, -50, 30, &PKG);
    expect_i("pk count", pk_count, 1);
    expect_i("pk pos", (int32_t)get32(pk_recs, 4), 64);
    expect_i("pk vis", (int32_t)get32(pk_recs, 0xC), 50 << 5);
    expect_i("pk hidden", pk_recs[0x91], 1);
    expect_i("pk col", (int32_t)get32(pk_recs, 0x10), 30 << 5);
    expect_i("pk item", (int32_t)get32(pk_recs, 0x14), 0x9C4);
    expect_i("pk cat ptr",
             (int32_t)get32(pk_recs, 0x8C)
                 == (int32_t)(uintptr_t)pk_cats,
             1);
    expect_i("pk live byte", pk_recs[0x90], 1);
    expect_i("pk seq byte", pk_recs[0x92], 0);
    ow_pickup_create(0x777, pos, 10, 10, &PKG);
    expect_i("pk cat6 off",
             (int32_t)get32(pk_recs + 148, 0x8C)
                 == (int32_t)(uintptr_t)(pk_cats + 48),
             1);
    pk_count = 64;
    ow_pickup_create(0x9C4, pos, 10, 10, &PKG);
    expect_i("pk full", pk_count, 64);

    ow_countdown_display(7, 42, pk_cdvals);
    expect_i("cd values",
             pk_cdvals[0] == 7 && pk_cdvals[1] == 42 && pk_cdvals[2] == 1,
             1);

    /* mission_reset_state over the act globals */
    un_setup();
    tu_setup();
    memset(misc, 0x5A, sizeof misc);
    put32(act_state, 0x114, 999); /* nuke handle */
    put32(act_state, 0x110, 5);
    act_state[0x78] = 3;
    pk_reset_calls = 0;
    ow_mission_reset_state(&EG, act_state, misc, &pk_rops);
    expect_i("reset release call", pk_reset_calls, 1);
    expect_i("reset nuke cleared", (int32_t)get32(act_state, 0x114),
             0);
    expect_i("reset timers", (int32_t)get32(act_state, 0x110), 0);
    expect_i("reset wins byte", act_state[0x78], 0);
    expect_i("reset striker", *EG.side_byte_a03804, 0xFF);
    expect_i("reset player count", *EG.player_count, 0);
    expect_i("reset trig params", (int32_t)get32(act_trigs, 8), 0);
    expect_i("reset misc byte", misc[0x30], 0);
}

/* ---- blow_tower / destroy_all cases ---- */
static uint8_t fx_state[16];
static uint16_t fx_word_v;
static int32_t fx_snd;
static uint8_t fx_recs[2 * 0x2C];
static int32_t fx_rcount;
static uint8_t fx_objs[2][16];
static uint8_t *fx_ptrs[2];
static int32_t fx_pcount;
static uint8_t fx_target[0x400];
static int fx_rand_v, fx_net_v;
static ow_fx_globals FXG;

static int32_t fx_regs(uint32_t va, ow_cb_args *a)
{
    char t[96];
    if (va == 0x4260E4)
        sprintf(t, "r:%x,%d;", (unsigned)va,
                (int)((uint8_t *)(uintptr_t)a->eax - fx_recs));
    else if (va == 0x431E0C)
        sprintf(t, "r:%x,%d,P,%d;", (unsigned)va, (int)a->eax,
                (int)a->ebx);
    else
        sprintf(t, "r:%x,%d,%d,%d;", (unsigned)va, (int)a->eax,
                (int)a->edx, (int)a->ebx);
    strcat(logbuf, t);
    if (va == 0x46E4C0)
        return (int32_t)(uintptr_t)fx_target;
    return 0;
}
static int32_t fx_rand(void) { return fx_rand_v; }
static int32_t fx_net(void) { return fx_net_v; }
static const ow_fx_ops fx_ops = { fx_regs, fx_rand, fx_net };

void fx_cases(void)
{
    memset(fx_state, 0x5A, sizeof fx_state);
    memset(fx_target, 0, sizeof fx_target);
    memset(fx_recs, 0, sizeof fx_recs);
    memset(fx_objs, 0, sizeof fx_objs);
    fx_word_v = 0;
    fx_snd = 0;
    fx_rcount = 2;
    fx_pcount = 2;
    fx_ptrs[0] = fx_objs[0];
    fx_ptrs[1] = fx_objs[1];
    logbuf[0] = '\0';
    FXG.fx = fx_state;
    FXG.fx_word = &fx_word_v;
    FXG.tower_pos = 0x648390;
    FXG.snd_id = &fx_snd;
    FXG.records = fx_recs;
    FXG.record_count = &fx_rcount;
    FXG.ptrs = fx_ptrs;
    FXG.ptr_count = &fx_pcount;
    fx_rand_v = 1; /* odd -> particle kind 2 */
    fx_net_v = 0;
    ow_blow_tower(&FXG, &fx_ops);
    expect_i("fx seed a", (int32_t)get32(fx_state, 0), 0);
    expect_i("fx seed c", (int32_t)get32(fx_state, 8), 0x60);
    expect_i("fx word", fx_word_v, 1);
    expect_i("fx snd", fx_snd, 0x69);
    expect_i("fx drop", (int32_t)get32(fx_target, 0x394), -30);
    expect_str("fx blow log", logbuf,
               "r:431e0c,6587280,P,1280;r:431ec8,6587280,3840,2;"
               "r:46e4c0,0,0,0;r:4ae6b4,0,0,0;");
    logbuf[0] = '\0';
    ow_destroy_all_structures(&FXG, &fx_ops);
    expect_str("fx destroy log", logbuf, "r:4260e4,0;r:4260e4,44;");
    expect_i("fx destroy flags",
             fx_objs[0][7] == 1 && fx_objs[1][7] == 1, 1);
    expect_i("fx destroy count kept", fx_pcount, 2);
}

/* ---- unit_create cases ---- */
static uint8_t uc_live[64 * 0xE8];
static uint8_t *uc_table[64];
static int32_t uc_count, uc_tcount;
static uint8_t uc_types[8 * 0x1C];
static ow_create_globals UCG;
static int uc_member_seq;
static int32_t uc_types_seen[8], uc_side_seen[8], uc_parent_seen[8];
static int32_t uc_pos_seen[8][3];
static uint16_t uc_angles_seen[8][3];

static int32_t uc_regs(uint32_t va, ow_cb_args *a)
{
    char t[96];
    if (va == 0x4335E4) {
        int32_t *out = (int32_t *)(uintptr_t)a->ecx;
        out[0] = a->edx * 10;
        out[1] = 1;
        out[2] = 2;
        return 0;
    }
    if (va == 0x452CAC) {
        int m = uc_member_seq++;
        if (m < 0 || m >= 8)
            return -1;
        uc_types_seen[m] = a->eax;
        uc_side_seen[m] = a->edx;
        uc_parent_seen[m] = a->ebx;
        expect_i("uc position pointer", a->ecx != 0, 1);
        expect_i("uc angles pointer", a->stack[0] != 0, 1);
        if (a->ecx && a->stack[0]) {
            memcpy(uc_pos_seen[m], (const void *)(uintptr_t)a->ecx,
                   sizeof uc_pos_seen[m]);
            memcpy(uc_angles_seen[m], (const void *)(uintptr_t)a->stack[0],
                   sizeof uc_angles_seen[m]);
        }
        return m;
    }
    if (va == 0x4C5DB0) {
        strcat(logbuf, "c:4c5db0,P,P;");
        return 0;
    }
    sprintf(t, "c:%x,%d,%d;", (unsigned)va, (int)a->ebx,
            (int)a->edx);
    strcat(logbuf, t);
    return 0;
}
static int32_t uc_rand(void) { return 0; }
static void uc_vcall(const uint8_t *live, int32_t parent, int32_t member)
{
    char t[64];
    sprintf(t, "vc:%d,%d,%d;",
            (int)((live - uc_live) / 0xE8), (int)parent, (int)member);
    strcat(logbuf, t);
}
static const ow_create_ops uc_ops = { uc_regs, uc_rand, uc_vcall };

void uc_cases(void)
{
    static const int32_t pos[3] = {10, 20, 30};
    static const uint16_t ang[3] = {1, 2, 3};
    int i;
    memset(uc_live, 0, sizeof uc_live);
    memset(uc_types, 0, sizeof uc_types);
    uc_count = 0;
    uc_tcount = 64;
    uc_member_seq = 0;
    logbuf[0] = '\0';
    for (i = 0; i < 64; i++)
        uc_table[i] = uc_live + (size_t)i * 0xE8;
    UCG.live_units = uc_live;
    UCG.live_unit_count = &uc_count;
    UCG.live_table = uc_table;
    UCG.live_table_count = &uc_tcount;
    UCG.type_table = uc_types;
    /* generic infantry type 0x123, squad of 2, solo */
    expect_i("uc ret parent byte",
             ow_unit_create(5, 2, 0, 0x123, 1, 2, pos, ang, 9,
                            &UCG, &uc_ops),
             0);
    expect_i("uc count", uc_count, 1);
    expect_i("uc type stored", (int32_t)get32(uc_live, 0x34), 0x123);
    expect_i("uc mis byte", uc_live[0x20], 5);
    expect_i("uc squad size", uc_live[0x39], 2);
    expect_i("uc first member word",
             (int16_t)get32(uc_live, 0x3C), 0);
    expect_i("uc wake byte", uc_live[0x169], 1);
    expect_str("uc weapon log", logbuf,
               "c:4c5db0,P,P;vc:0,0,0;c:453608,24,0;c:453608,-1,1;"
               "vc:1,0,1;c:453608,24,0;c:453608,-1,1;");
    expect_i("uc first type", uc_types_seen[0], 0x123);
    expect_i("uc side", uc_side_seen[1], 1);
    expect_i("uc first x", uc_pos_seen[0][0], 10);
    expect_i("uc second x", uc_pos_seen[1][0], 20);
    expect_i("uc second y", uc_pos_seen[1][1], 21);
    expect_i("uc second z", uc_pos_seen[1][2], 32);
    expect_i("uc angles", memcmp(uc_angles_seen[0], ang, sizeof ang), 0);
    /* full table refuses */
    uc_count = 0x40;
    expect_i("uc full",
             ow_unit_create(5, 2, 0, 0x123, 1, 2, pos, ang, 9,
                            &UCG, &uc_ops),
             -1);
    /* Player types use a separate setup path and one-based placement. */
    logbuf[0] = '\0';
    uc_count = 1;
    uc_types[0x1C + 2] = 2;
    uc_types[0x38 + 2] = 0xFF;
    expect_i("uc marine ret",
             ow_unit_create(0, 2, 1, 0x64, 0xFE, 2, pos, ang, 9,
                            &UCG, &uc_ops),
             1);
    expect_i("uc marine class", uc_live[0xE8 + 0x38], 20);
    expect_i("uc player type", uc_types_seen[2], 0xC8);
    expect_i("uc player fallback", uc_types_seen[3], 0x64);
    expect_i("uc signed side", uc_side_seen[2], -2);
    expect_i("uc parent", uc_parent_seen[2], 1);
    expect_i("uc player x", uc_pos_seen[2][0], 20);
    expect_i("uc player next x", uc_pos_seen[3][0], 30);
    expect_i("uc next angles", memcmp(uc_angles_seen[3], ang, sizeof ang), 0);
    expect_str("uc player setup only", logbuf,
               "c:4c5db0,P,P;vc:2,1,0;c:412b84,0,0;vc:3,1,1;c:412b84,0,1;");
    logbuf[0] = '\0';
    uc_member_seq = -1;
    expect_i("uc no live slot",
             ow_unit_create(1, 1, 0, 0x123, 0, 0, pos, ang, 9,
                            &UCG, &uc_ops), -1);
    expect_i("uc parent inactive", uc_live[2 * 0xE8 + 0x40], 0);
    expect_i("uc count unchanged", uc_count, 2);
    expect_str("uc no dispatch", logbuf, "c:4c5db0,P,P;");
}

/* ---- player_set_field / mission_end_queue cases ---- */
static uint8_t psf_table[3 * 40];
static uint8_t psf_rec[0x40];

static void psf_w16(uint8_t *p, size_t at, uint16_t v)
{
    memcpy(p + at, &v, 2);
}
static void psf_w32(uint8_t *p, size_t at, uint32_t v)
{
    memcpy(p + at, &v, 4);
}
static uint16_t psf_r16(const uint8_t *p, size_t at)
{
    uint16_t v;
    memcpy(&v, p + at, 2);
    return v;
}

static void psf_cases(void)
{
    uint8_t *e = psf_table + 2 * 40;
    memset(psf_table, 0, sizeof psf_table);
    memset(psf_rec, 0x5A, sizeof psf_rec);
    psf_w16(e, 0, 11);
    psf_w16(e, 4, 22);
    psf_w16(e, 8, 3);
    psf_w16(e, 0xC, 4);
    psf_w16(e, 0x14, 55);
    e[0x18] = 0x7F;
    psf_w16(e, 0x1C, 66);
    psf_w32(e, 0x20, 100);
    psf_w32(e, 0x24, 7);
    ow_player_set_field(psf_rec, 2, 3, psf_table);
    expect_i("psf value", (int32_t)get32(psf_rec, 0), 2);
    expect_i("psf w4", psf_r16(psf_rec, 4), 11);
    expect_i("psf w6", psf_r16(psf_rec, 6), 22);
    expect_i("psf w8", psf_r16(psf_rec, 8), 55);
    expect_i("psf byte a", psf_rec[0xA], 0x7F);
    expect_i("psf wc", psf_r16(psf_rec, 0xC), 66);
    expect_i("psf we copy", psf_r16(psf_rec, 0xE), 66);
    expect_i("psf w10 zero", psf_r16(psf_rec, 0x10), 0);
    expect_i("psf d14", (int32_t)get32(psf_rec, 0x14), 3200);
    expect_i("psf w18 zero", psf_r16(psf_rec, 0x18), 0);
    expect_i("psf w1a", psf_r16(psf_rec, 0x1A), 858);
    expect_i("psf w1c", psf_r16(psf_rec, 0x1C), 96);
    expect_i("psf w1e", psf_r16(psf_rec, 0x1E), 128);
    expect_i("psf d20", (int32_t)get32(psf_rec, 0x20), 224);
    expect_i("psf byte34 zero", psf_rec[0x34], 0);
    expect_i("psf t24", (int32_t)get32(psf_rec, 0x24), 0x20);
    expect_i("psf t28", (int32_t)get32(psf_rec, 0x28), 0x10);
    expect_i("psf t2c", (int32_t)get32(psf_rec, 0x2C), 0x50);
    /* out-of-range field id takes the zero triple */
    ow_player_set_field(psf_rec, 2, 19, psf_table);
    expect_i("psf field19 t24", (int32_t)get32(psf_rec, 0x24), 0);
    expect_i("psf field19 t28", (int32_t)get32(psf_rec, 0x28), 0);
    ow_player_set_field(psf_rec, 2, -1, psf_table);
    expect_i("psf field neg t2c", (int32_t)get32(psf_rec, 0x2C), 0);
    /* case 14 constants */
    ow_player_set_field(psf_rec, 2, 14, psf_table);
    expect_i("psf f14 t24", (int32_t)get32(psf_rec, 0x24), -0x3A0);
    expect_i("psf f14 t28", (int32_t)get32(psf_rec, 0x28), 0x780);
    /* negative value: store + zero the two words only */
    memset(psf_rec, 0x5A, sizeof psf_rec);
    ow_player_set_field(psf_rec, -3, 3, psf_table);
    expect_i("psf neg value", (int32_t)get32(psf_rec, 0), -3);
    expect_i("psf neg wc", psf_r16(psf_rec, 0xC), 0);
    expect_i("psf neg we", psf_r16(psf_rec, 0xE), 0);
    expect_i("psf neg untouched", psf_r16(psf_rec, 4), 0x5A5A);
}

static uint8_t q_entries[0x30];
static int32_t q_count;
static uint8_t q_flag;
static ow_end_queue_globals QG;

static void queue_cases(void)
{
    QG.entries = q_entries;
    QG.count = &q_count;
    QG.flag = &q_flag;
    memset(q_entries, 0, sizeof q_entries);
    q_count = 0;
    q_flag = 0x55;
    ow_mission_end_queue(0x1AB, 777, &QG);
    expect_i("queue count1", q_count, 1);
    /* first push lands in entry 1 (count bumped first) */
    expect_i("queue e1 value", (int32_t)get32(q_entries, 8), 777);
    expect_i("queue e1 kind", q_entries[8 + 4], 0xAB);
    expect_i("queue e0 untouched", (int32_t)get32(q_entries, 0), 0);
    ow_mission_end_queue(2, 888, &QG);
    ow_mission_end_queue(3, 999, &QG);
    ow_mission_end_queue(4, 111, &QG);
    expect_i("queue full count", q_count, 4);
    expect_i("queue e4 value", (int32_t)get32(q_entries, 32), 111);
    /* full: no write, count kept */
    ow_mission_end_queue(9, 222, &QG);
    expect_i("queue full kept", q_count, 4);
    expect_i("queue e4 kept", (int32_t)get32(q_entries, 32), 111);
    /* clear stamps -1/0 at slot count+1 (entry 5 area at
     * +0x28), zeroes flag and count */
    ow_mission_end_queue_clear(&QG);
    expect_i("queue cleared count", q_count, 0);
    expect_i("queue cleared flag", q_flag, 0);
    expect_i("queue clear mark", (int32_t)get32(q_entries, 0x28), -1);
    expect_i("queue clear kind", q_entries[0x2C], 0);
    /* entries themselves are not wiped */
    expect_i("queue e1 survives", (int32_t)get32(q_entries, 8), 777);
}

/* player_record + set_startup_callback (batch 82) */
static void smalls_cases(void)
{
    static uint8_t recs[0x48E4 * 3];
    void *slot = (void *)(uintptr_t)0xDEAD;
    expect_i("prec 0", (int32_t)(uintptr_t)ow_player_record(0, recs),
             (int32_t)(uintptr_t)recs);
    expect_i("prec 2", (int32_t)(uintptr_t)ow_player_record(2, recs),
             (int32_t)(uintptr_t)(recs + 2 * 0x48E4));
    /* 32-bit imul/add wrap: 0x12345 * 0x48E4 = 0x5296_2FC4 */
    expect_i("prec wrap",
             (int32_t)((uintptr_t)ow_player_record(0x12345, recs)
                       - (uintptr_t)recs),
             (int32_t)(uint32_t)(0x12345u * 0x48E4u));
    expect_i("sscb ret",
             (int32_t)(uintptr_t)ow_set_startup_callback(
                 (void *)(uintptr_t)0x4321, &slot), 0x4321);
    expect_i("sscb stored", (int32_t)(uintptr_t)slot, 0x4321);
}

/* batch 84: lightning_bolt_spawn, sound_play_named, voice_play */
static int snd_ncalls;
static uint32_t snd_va[24];
static int32_t snd_edx[24], snd_ebx[24], snd_retq[24];
static int32_t snd_eax_seen;
static int32_t snd_ecx_seen, snd_stack0, snd_stack1;
static char snd_load_path[64];
static int snd_pos;
static int32_t fake_snd_regs(uint32_t va, ow_cb_args *a)
{
    int32_t r = snd_retq[snd_pos < 23 ? snd_pos : 23];
    snd_eax_seen = a->eax;
    snd_ecx_seen = a->ecx;
    snd_stack0 = a->stack[0];
    snd_stack1 = a->stack[1];
    if (va == 0x4828A8u)
        strcpy((char *)(uintptr_t)a->eax, "oasis02");
    if (va == 0x4D1EC8u)
        strcpy(snd_load_path, (const char *)(uintptr_t)a->edx);
    if (snd_ncalls < 24) {
        snd_va[snd_ncalls] = va;
        snd_edx[snd_ncalls] = a->edx;
        snd_ebx[snd_ncalls] = a->ebx;
    }
    snd_ncalls++;
    if (snd_pos < 23)
        snd_pos++;
    return r;
}
static const ow_sound_ops snd_ops = { fake_snd_regs };
static int32_t fake_local_player(void)
{
    return 2;
}
static const ow_voice_ops voice_ops = { fake_local_player };

static void snd84_cases(void)
{
    static uint8_t slot[0x40];
    static uint8_t bolt[0x100];
    static uint8_t btable[64];
    static const int32_t startv[3] = { 11, 22, 33 };
    ow_lightning_globals lg;
    ow_sound_globals sg;
    uint32_t snd_obj = 0xABCD;
    uint8_t sflag = 0;
    int i;

    /* lightning: kind 1, threshold byte 5 -> spawn */
    memset(slot, 0, sizeof slot);
    memset(bolt, 0xEE, sizeof bolt);
    memset(btable, 0, sizeof btable);
    btable[8] = 5;
    psf_w32(slot, 0, 111);
    psf_w32(slot, 4, 222);
    psf_w32(slot, 8, 333);
    lg.bolt_table = btable;
    ow_lightning_bolt_spawn(slot, startv, bolt, 0x1234, 1, &lg);
    expect_i("bolt active", bolt[0], 1);
    expect_i("bolt len", (int32_t)(uint16_t)(bolt[0xD6]
             | (bolt[0xD7] << 8)), 0x1234);
    expect_i("bolt kind", bolt[0xD8], 1);
    expect_i("bolt d9", bolt[0xD9], 0);
    expect_i("bolt slot backlink", (int32_t)get32(slot, 0x24),
             (int32_t)(uintptr_t)bolt);
    expect_i("bolt self slot", (int32_t)get32(bolt, 0xDC),
             (int32_t)(uintptr_t)slot);
    expect_i("bolt end x", (int32_t)get32(bolt, 0xE0), 11);
    expect_i("bolt end z", (int32_t)get32(bolt, 0xE8), 33);
    expect_i("bolt pt0 x", (int32_t)get32(bolt, 4), 111);
    expect_i("bolt pt0 z", (int32_t)get32(bolt, 12), 333);
    /* 17th point lands at +0xC4.. and dword at +0xCC */
    expect_i("bolt pt16 x", (int32_t)get32(bolt, 0xC4), 111);
    expect_i("bolt pt16 z at CC", (int32_t)get32(bolt, 0xCC), 333);
    /* threshold below 1: only the leading clear happens */
    memset(bolt, 0xEE, sizeof bolt);
    btable[16] = 0;
    ow_lightning_bolt_spawn(slot, startv, bolt, 7, 2, &lg);
    expect_i("bolt refused byte0", bolt[0], 0);
    expect_i("bolt refused untouched", bolt[1], 0xEE);
    /* kind above 2 clamps to 0 */
    memset(bolt, 0xEE, sizeof bolt);
    btable[0] = 3;
    ow_lightning_bolt_spawn(slot, startv, bolt, 7, 9, &lg);
    expect_i("bolt clamped kind", bolt[0xD8], 0);
    expect_i("bolt clamped active", bolt[0], 1);

    /* sound_play_named: exists-check says yes -> play only */
    sg.snd_obj = &snd_obj;
    sg.flag_f8c1c8 = &sflag;
    sg.fallback_wav = "fallback.wav";
    for (i = 0; i < 24; i++)
        snd_retq[i] = 0;
    snd_retq[0] = 1;    /* exists: AL nonzero */
    snd_retq[1] = 77;   /* play result */
    snd_ncalls = 0;
    snd_pos = 0;
    sflag = 0;
    expect_i("spn exists ret",
             ow_sound_play_named("a.wav", 5, 0, &sg, &snd_ops), 77);
    expect_i("spn exists calls", snd_ncalls, 2);
    expect_i("spn exists then play", (int32_t)snd_va[1],
             0x4D32E0);
    /* missing + flag: load fallback, play fallback, play slot */
    for (i = 0; i < 24; i++)
        snd_retq[i] = 0;
    snd_ncalls = 0;
    snd_pos = 0;
    expect_i("spn missing ret",
             ow_sound_play_named("a.wav", 0x29E, 1, &sg,
                                 &snd_ops), 0);
    expect_i("spn missing calls", snd_ncalls, 6);
    expect_i("spn load slot", (int32_t)snd_va[1], 0x4D2F20);
    expect_i("spn load fb check id", snd_edx[2], 0x3039);
    expect_i("spn load fb", (int32_t)snd_va[3], 0x4D2F20);
    expect_i("spn play fb", (int32_t)snd_va[4], 0x4D32E0);
    expect_i("spn flag 29e", sflag, 1);
    /* load succeeds: return is the load result, no play */
    snd_retq[1] = 55;
    snd_ncalls = 0;
    snd_pos = 0;
    expect_i("spn loaded ret",
             ow_sound_play_named("a.wav", 5, 1, &sg, &snd_ops), 55);
    expect_i("spn loaded calls", snd_ncalls, 2);

    /* voice_play: selector paths pick tables + slot id+0x258 */
    {
        static const char *nm_a[4] = { "a0", "a1", "a2", "a3" };
        static const char *nm_b[4] = { "b0", "b1", "b2", "b3" };
        static const char *nm_hi[64];
        static uint32_t tab_a[4], tab_b[4], tab_hi[64];
        static uint8_t prec[0x48E4 * 3];
        ow_voice_globals vg;
        char seen_path[64];
        /* reuse the load path capture through edx? the path
         * reaches the load helper in EDX as a pointer; copy it
         * via the retq hook below instead: check slot only,
         * plus table picks via dedicated probes */
        (void)seen_path;
        for (i = 0; i < 4; i++) {
            tab_a[i] = (uint32_t)(uintptr_t)nm_a[i];
            tab_b[i] = (uint32_t)(uintptr_t)nm_b[i];
        }
        nm_hi[0] = "hi0";
        tab_hi[0x32] = (uint32_t)(uintptr_t)nm_hi[0];
        memset(prec, 0, sizeof prec);
        memset(&vg, 0, sizeof vg);
        vg.names_a = (const uint8_t *)tab_a;
        vg.names_b = (const uint8_t *)tab_b;
        vg.names_hi = (const uint8_t *)tab_hi;
        vg.fmt_local_b = "voices\\%s";
        vg.fmt_local_a = "voices\\%s";
        vg.fmt_sel0 = "voices\\%s";
        vg.fmt_sel_other = "voices\\%s";
        vg.fmt_hi = "voices\\%s";
        vg.player_records = prec;
        for (i = 0; i < 24; i++)
            snd_retq[i] = 0; /* exists-check: load happens */
        snd_ncalls = 0;
        snd_pos = 0;
        ow_voice_play(2, 0, &vg, &voice_ops, &sg, &snd_ops);
        /* slot = 2+0x258 reaches the exists-check in EDX;
         * the formatted path reaches the loader in EDX */
        expect_i("voice sel0 slot", snd_edx[0], 2 + 0x258);
        expect_i("voice sel0 path",
                 strcmp((const char *)(uintptr_t)snd_edx[1],
                        "voices\\a2"), 0);
        expect_i("voice sel0 calls", snd_ncalls, 3);
        /* selector -1 with byte +0x46 set on player 2 -> B */
        prec[2 * 0x48E4 + 0x46] = 1;
        snd_ncalls = 0;
        snd_pos = 0;
        ow_voice_play(1, -1, &vg, &voice_ops, &sg, &snd_ops);
        expect_i("voice local slot", snd_edx[0], 1 + 0x258);
        expect_i("voice local path B",
                 strcmp((const char *)(uintptr_t)snd_edx[1],
                        "voices\\b1"), 0);
        /* selector -1 with the byte clear -> A */
        prec[2 * 0x48E4 + 0x46] = 0;
        snd_ncalls = 0;
        snd_pos = 0;
        ow_voice_play(1, -1, &vg, &voice_ops, &sg, &snd_ops);
        expect_i("voice local path A",
                 strcmp((const char *)(uintptr_t)snd_edx[1],
                        "voices\\a1"), 0);
        /* id >= 0x32 goes to the hi table */
        snd_ncalls = 0;
        snd_pos = 0;
        ow_voice_play(0x32, 0, &vg, &voice_ops, &sg, &snd_ops);
        expect_i("voice hi slot", snd_edx[0], 0x32 + 0x258);
        expect_i("voice hi path",
                 strcmp((const char *)(uintptr_t)snd_edx[1],
                        "voices\\hi0"), 0);
    }
}

/* string_load (batch 85) over recording Win32 fakes */
static int sl_load_calls, sl_fmt_calls;
static int sl_load_len;
static const char *sl_canned;
static const void *sl_seen_args;
static uint32_t sl_seen_first;
static int32_t fake_load_string(void *handle, int32_t id, char *buf,
                                int32_t buf_len)
{
    (void)handle;
    (void)id;
    sl_load_calls++;
    sl_load_len = buf_len;
    if (sl_canned == NULL)
        return 0;
    strcpy(buf, sl_canned);
    return (int32_t)strlen(sl_canned);
}
static int32_t fake_format_message(const char *format, char *buf,
                                   int32_t buf_len,
                                   const void *args)
{
    const uint32_t *va_list;
    const char *ins;
    size_t n = 0;
    size_t i;
    (void)buf_len;
    sl_fmt_calls++;
    sl_seen_args = args;
    /* FormatMessage takes a va_list*: args -> slot -> va_list */
    va_list = *(const uint32_t *const *)args;
    sl_seen_first = va_list[0];
    ins = (const char *)(uintptr_t)va_list[0];
    for (i = 0; format[i] != '\0'; i++) {
        if (format[i] == '%' && format[i + 1] == '1') {
            size_t k;
            for (k = 0; ins[k] != '\0'; k++)
                buf[n++] = ins[k];
            i++; /* at '1' */
            if (format[i + 1] == '!') {
                i += 2;
                while (format[i] != '\0' && format[i] != '!')
                    i++;
            }
        } else {
            buf[n++] = format[i];
        }
    }
    buf[n] = '\0';
    return (int32_t)n;
}
static const ow_string_load_ops sl85_ops = {
    fake_load_string, fake_format_message
};

static void strload_cases(void)
{
    char out[64];
    uint32_t fake_arg = (uint32_t)(uintptr_t)"World";
    sl_canned = "Hello %1!s!";
    sl_load_calls = 0;
    sl_fmt_calls = 0;
    memset(out, 0xEE, sizeof out);
    expect_i("strload null handle",
             ow_string_load(NULL, 7, out, (int32_t)sizeof out,
                            &fake_arg, &sl85_ops), 0);
    expect_i("strload null no load", sl_load_calls, 0);
    expect_i("strload full",
             ow_string_load((void *)(uintptr_t)0x1234, 7, out,
                            (int32_t)sizeof out, &fake_arg,
                            &sl85_ops), 11);
    expect_i("strload formatted", strcmp(out, "Hello World"), 0);
    expect_i("strload load len 400", sl_load_len, 0x400);
    expect_i("strload args first is insert",
             (int32_t)sl_seen_first, (int32_t)fake_arg);
    sl_canned = NULL;
    memset(out, 0xEE, sizeof out);
    expect_i("strload load fails",
             ow_string_load((void *)(uintptr_t)0x1234, 7, out,
                            (int32_t)sizeof out, &fake_arg,
                            &sl85_ops), 0);
    expect_i("strload buf untouched on fail",
             (uint8_t)out[0], 0xEE);
    /* args variant: the arguments pointer passes straight
     * through to FormatMessage (no synthesized slot) */
    sl_canned = "TitleOnly";
    sl_load_calls = 0;
    sl_fmt_calls = 0;
    {
        const void *my_args = &fake_arg;
        expect_i("strload args ret",
                 ow_string_load_args((void *)(uintptr_t)0x1234, 9,
                                     out, (int32_t)sizeof out,
                                     my_args, &sl85_ops),
                 (int32_t)strlen("TitleOnly"));
        expect_i("strload args formatted",
                 strcmp(out, "TitleOnly"), 0);
        expect_i("strload args ptr identity",
                 (int32_t)(sl_seen_args == my_args), 1);
        expect_i("strload args fmt calls", sl_fmt_calls, 1);
    }
    expect_i("strload args null handle",
             ow_string_load_args(NULL, 9, out,
                                 (int32_t)sizeof out, &fake_arg,
                                 &sl85_ops), 0);
}

static void eve86_cases(void)
{
    /* sound_event: mode store + stamps, mode 2/5 calls */
    {
        ow_sound_event_globals g;
        int32_t mode_store = 0, snd_id = 0, fld = 99;
        uint8_t f1 = 0, f2 = 0, f3 = 0, f4 = 0, f5 = 0, f6 = 0, f7 = 0,
                f8 = 0;
        int i;
        g.mode_store = &mode_store;
        g.snd_id = &snd_id;
        g.flag_9c6f = &f1;
        g.flag_9c71 = &f2;
        g.flag_c108 = &f3;
        g.flag_c238 = &f4;
        g.flag_9c70 = &f5;
        g.flag_c1c8 = &f6;
        g.field_9c50 = &fld;
        g.flag_c1c9 = &f7;
        g.flag_9c87 = &f8;
        for (i = 0; i < 24; i++)
            snd_retq[i] = 0;
        snd_ncalls = 0;
        snd_pos = 0;
        ow_sound_event(2, &g, &snd_ops);
        expect_i("se mode stored", mode_store, 2);
        expect_i("se m2 snd_id", snd_id, 0x92);
        expect_i("se m2 play call", (int32_t)snd_va[0], 0x4AE6B4);
        expect_i("se m2 flag", f2, 1);
        ow_sound_event(3, &g, &snd_ops);
        expect_i("se m3 c108", f3, 0x7F);
        expect_i("se m3 flags", f4 + f5, 2);
        ow_sound_event(5, &g, &snd_ops);
        expect_i("se m5 calls", snd_ncalls, 3);
        expect_i("se m5 last id", snd_id, 0x4E);
        ow_sound_event(6, &g, &snd_ops);
        expect_i("se m6 zeroed", fld, 0);
        ow_sound_event(99, &g, &snd_ops);
        expect_i("se unknown stores mode only", mode_store, 99);
        expect_i("se unknown no calls", snd_ncalls, 3);
    }
    /* nearest trackers */
    {
        static const int32_t target[3] = { 0, 0, 0 };
        static const int32_t far_p[3] = { 1000, 0, 0 };
        static const int32_t near_p[3] = { 10, 0, 0 };
        static const int32_t mid_p[3] = { 100, 0, 0 };
        int32_t slot[3] = { 0, 0, 0 };
        uint8_t flag = 0;
        ow_nearest1_globals g;
        g.slot = slot;
        g.flag = &flag;
        g.target = target;
        ow_nearest_track1(far_p, &g);
        expect_i("n1 first takes", slot[0], 1000);
        expect_i("n1 flag set", flag, 1);
        ow_nearest_track1(near_p, &g);
        expect_i("n1 nearer wins", slot[0], 10);
        ow_nearest_track1(mid_p, &g);
        expect_i("n1 farther kept out", slot[0], 10);
    }
    {
        static const int32_t target[3] = { 0, 0, 0 };
        static const int32_t p1000[3] = { 1000, 0, 0 };
        static const int32_t p100[3] = { 100, 0, 0 };
        static const int32_t p500[3] = { 500, 0, 0 };
        static const int32_t p50[3] = { 50, 0, 0 };
        int32_t sa[3] = { 0, 0, 0 }, sb[3] = { 0, 0, 0 };
        uint8_t fa = 0, fb = 0;
        ow_nearest2_globals g;
        g.slot_a = sa;
        g.slot_b = sb;
        g.flag_a = &fa;
        g.flag_b = &fb;
        g.target = target;
        ow_nearest_track2(p1000, &g);
        expect_i("n2 a first", sa[0], 1000);
        ow_nearest_track2(p100, &g);
        expect_i("n2 demote a", sa[0], 100);
        expect_i("n2 demote b", sb[0], 1000);
        ow_nearest_track2(p500, &g);
        expect_i("n2 mid into b", sb[0], 500);
        ow_nearest_track2(p50, &g);
        expect_i("n2 nearest demotes chain a", sa[0], 50);
        expect_i("n2 nearest demotes chain b", sb[0], 100);
    }
    /* spawn finalize: type 2/3 entries contribute, capped */
    {
        static uint8_t entries[16 * 4];
        static uint8_t out[32];
        int32_t count = 4;
        uint8_t out_n = 0;
        ow_spawn_finalize_globals g;
        memset(entries, 0, sizeof entries);
        memset(out, 0, sizeof out);
        entries[0] = 1;                 /* skipped type */
        entries[16] = 2;                /* two bytes */
        entries[17] = 2;
        entries[18] = 0xAA;
        entries[19] = 0xBB;
        entries[32] = 3;                /* one byte */
        entries[33] = 1;
        entries[34] = 0xCC;
        entries[48] = 2;                /* zero sub-count */
        entries[49] = 0;
        g.count = &count;
        g.entries = entries;
        g.out_count = &out_n;
        g.out = out;
        ow_player_spawn_finalize(&g);
        expect_i("finalize count", out_n, 3);
        expect_i("finalize bytes", out[0] + out[1] + out[2],
                 0xAA + 0xBB + 0xCC);
        /* cap at 0x18 */
        memset(entries, 0, sizeof entries);
        entries[0] = 2;
        entries[1] = 30;
        out_n = 0x17;
        ow_player_spawn_finalize(&g);
        expect_i("finalize capped", out_n, 0x18);
        /* nonpositive count: nothing */
        count = 0;
        out_n = 0;
        ow_player_spawn_finalize(&g);
        expect_i("finalize zero count", out_n, 0);
    }
}

static void snd88_cases(void)
{
    /* sound_set_fields: helper-false path */
    {
        ow_sound_set_fields_globals g;
        uint16_t fld96 = 0;
        uint8_t fc098 = 9, fc23a = 9;
        int32_t d4 = 5, d8 = 6;
        uint32_t obj = 0x5000;
        int i;
        (void)obj;
        g.field_c096 = &fld96;
        g.flag_c098 = &fc098;
        g.snd_obj = &obj;
        g.field_c1d4 = &d4;
        g.field_c1d8 = &d8;
        g.flag_c23a = &fc23a;
        for (i = 0; i < 24; i++)
            snd_retq[i] = 0;
        snd_ncalls = 0;
        snd_pos = 0;
        ow_sound_set_fields(0x111, 0, 0x1BEEF, &g, &snd_ops);
        expect_i("ssf bx stored", fld96, 0xBEEF);
        expect_i("ssf dx zero flag", fc098, 0);
        expect_i("ssf calls", snd_ncalls, 3);
        expect_i("ssf false path helper", (int32_t)snd_va[2],
                 0x4B35FC);
        expect_i("ssf d4 kept", d4, 5);
        /* helper-true path */
        snd_retq[1] = 0x80; /* AL nonzero (sign-extended) */
        snd_ncalls = 0;
        snd_pos = 0;
        ow_sound_set_fields(0x111, 3, 0x55, &g, &snd_ops);
        expect_i("ssf dx flag", fc098, 1);
        expect_i("ssf true calls", snd_ncalls, 3);
        expect_i("ssf true helper", (int32_t)snd_va[2], 0x4D288C);
        expect_i("ssf d4 -1", d4, -1);
        expect_i("ssf d8 -1", d8, -1);
        expect_i("ssf c23a cleared", fc23a, 0);
    }
    /* stop-all: 50 stops, reset, loaded slots stopped, tail call */
    {
        ow_sound_stop_globals g;
        uint32_t obj = 0x2000;
        uint8_t fc004 = 1, f9dfc = 0x12;
        int32_t f9 = 0x34000000;
        int i;
        g.snd_obj = &obj;
        g.flag_c004 = &fc004;
        g.field_9df9 = &f9;
        g.flag_9dfc = &f9dfc;
        for (i = 0; i < 24; i++)
            snd_retq[i] = 0;
        snd_ncalls = 0;
        snd_pos = 0;
        ow_sound_event_4b679c(0x222, &g, &snd_ops);
        /* 50 stops + reset + 50 exists + final = 102 calls;
         * exists recorder caps at 24 entries but counts all */
        expect_i("stopall ncalls", snd_ncalls, 102);
        expect_i("stopall first stop va", (int32_t)snd_va[0],
                 0x4B6C1C);
        expect_i("stopall first slot", snd_edx[0], 0);
        expect_i("stopall c004", fc004, 0);
        expect_i("stopall 9dfc ff", f9dfc, 0xFF);
    }
}

static void snd89_cases(void)
{
    ow_sound_event3544_globals g;
    uint32_t obj = 0x2000;
    int32_t c094, d4, d8, f44;
    uint8_t fc23a, fc098, fc004;
    int i;
    g.snd_obj = &obj;
    g.flag_c23a = &fc23a;
    g.field_c1d4 = &d4;
    g.field_c1d8 = &d8;
    g.field_c094 = &c094;
    g.flag_c098 = &fc098;
    g.field_9c44 = &f44;
    g.flag_c004 = &fc004;
    for (i = 0; i < 24; i++)
        snd_retq[i] = 0;
    /* ordinary mode: 50 stops run */
    c094 = 0x00050000;
    d4 = d8 = 3;
    f44 = 9;
    fc23a = fc098 = fc004 = 7;
    snd_ncalls = 0;
    snd_pos = 0;
    ow_sound_event_4b3544(0x333, &g, &snd_ops);
    expect_i("se3544 calls", snd_ncalls, 104);
    expect_i("se3544 first", (int32_t)snd_va[0], 0x4B343C);
    expect_i("se3544 second", (int32_t)snd_va[1], 0x4D288C);
    expect_i("se3544 stop va", (int32_t)snd_va[2], 0x4B6C1C);
    expect_i("se3544 c094 words", c094, -1);
    expect_i("se3544 d4", d4, -1);
    expect_i("se3544 d8", d8, -1);
    expect_i("se3544 flags zero", fc23a + fc098 + fc004, 0);
    expect_i("se3544 9c44 zero", f44, 0);
    /* mode 0x1A skips the stop loop */
    c094 = 0x001A0000;
    snd_ncalls = 0;
    snd_pos = 0;
    ow_sound_event_4b3544(0x333, &g, &snd_ops);
    expect_i("se3544 1a calls", snd_ncalls, 54);
    expect_i("se3544 1a words still stamped", c094, -1);
}

static void sp90_cases(void)
{
    static uint8_t table[24 * 0xA4];
    ow_sound_play_globals g;
    uint32_t obj = 0x2000;
    int32_t snd_id_v, f2660 = 0, f52 = 0, fc092 = 0, f9c50 = 0,
            fc2cc = 0;
    int32_t o266c = 0, o2674 = 0, o2678 = 0, o267c = 0, o2668 = 0;
    uint16_t ow0 = 0, ow1 = 0;
    uint8_t fc23b = 0, f9c69 = 0, fc018 = 0;
    int i;
    memset(table, 0, sizeof table);
    /* entry 5 and entry 0x99 share stamp fields via table */
    {
        uint16_t w;
        w = 0x1111;
        memcpy(table + 5 * 24, &w, 2);
        w = 0x2222;
        memcpy(table + 5 * 24 + 2, &w, 2);
    }
    psf_w32(table, 5 * 24 + 4, 0x33333333);
    psf_w32(table, 5 * 24 + 8, 0x44);
    psf_w32(table, 5 * 24 + 12, 0x55);
    psf_w32(table, 5 * 24 + 16, 0x66);
    memset(&g, 0, sizeof g);
    g.snd_obj = &obj;
    g.snd_id = &snd_id_v;
    g.field_2660 = &f2660;
    g.table = table;
    g.out_w0 = &ow0;
    g.out_w1 = &ow1;
    g.out_266c = &o266c;
    g.out_2674 = &o2674;
    g.out_2678 = &o2678;
    g.out_267c = &o267c;
    g.out_2668 = &o2668;
    g.flag_c23b = &fc23b;
    g.flag_9c69 = &f9c69;
    g.flag_c018 = &fc018;
    g.field_52bc18 = &f52;
    g.field_c092 = &fc092;
    g.field_9c50 = &f9c50;
    g.field_c2cc = &fc2cc;
    g.str_523b1a = "oasis02";
    for (i = 0; i < 24; i++)
        snd_retq[i] = 0;
    /* device check fails: nothing else */
    snd_id_v = 5;
    snd_ncalls = 0;
    snd_pos = 0;
    ow_sound_play(1, &g, &snd_ops);
    expect_i("sp nodevice calls", snd_ncalls, 1);
    expect_i("sp nodevice nostamp", ow0, 0);
    /* plain id, flag set: table stamps + CCCD8 tail */
    snd_retq[0] = 1;
    snd_ncalls = 0;
    snd_pos = 0;
    ow_sound_play(1, &g, &snd_ops);
    expect_i("sp plain calls", snd_ncalls, 3);
    expect_i("sp w0", ow0, 0x1111);
    expect_i("sp w1", ow1, 0x2222);
    expect_i("sp d4", o266c, 0x33333333);
    expect_i("sp d8->2674", o2674, 0x44);
    expect_i("sp dC->2678", o2678, 0x55);
    expect_i("sp d10->267c", o267c, 0x66);
    expect_i("sp tail cccd8", (int32_t)snd_va[1], 0x4CCCD8);
    expect_i("sp tail cd1d4", (int32_t)snd_va[2], 0x4CD1D4);
    /* flag-id byte stamp with flag clear */
    snd_id_v = 0xA0;
    snd_pos = 0;
    ow_sound_play(0, &g, &snd_ops);
    expect_i("sp a0 c23b", fc23b, 1);
    /* 0x77 shapes */
    snd_id_v = 0x77;
    f52 = 5;
    snd_pos = 0;
    ow_sound_play(1, &g, &snd_ops);
    expect_i("sp 77 lvl5", o2678, 0x258);
    f52 = 3;
    snd_pos = 0;
    ow_sound_play(1, &g, &snd_ops);
    expect_i("sp 77 lvl3", o2678, 0x44C);
    /* 0x99 volume curve */
    snd_id_v = 0x99;
    f9c50 = 10;
    snd_pos = 0;
    ow_sound_play(1, &g, &snd_ops);
    expect_i("sp vol low", o2668, 94 * 10 / 127 + 33);
    f9c50 = 0xFF;
    snd_pos = 0;
    ow_sound_play(1, &g, &snd_ops);
    expect_i("sp vol wrap", o2668, 94 * (127 - 255) / 127 + 127);
    expect_i("sp vol reset", f9c50, 0);
    /* 0x49 gate: name fill leaves "oasis02"; low field skips */
    snd_id_v = 0x49;
    fc2cc = -0x600;
    snd_ncalls = 0;
    snd_pos = 0;
    ow_sound_play(0, &g, &snd_ops);
    expect_i("sp gate skip calls", snd_ncalls, 3);
    fc2cc = 0;
    snd_ncalls = 0;
    snd_pos = 0;
    ow_sound_play(0, &g, &snd_ops);
    expect_i("sp gate noskip calls", snd_ncalls, 4);
    expect_i("sp gate ccde0", (int32_t)snd_va[2], 0x4CCDE0);
}

static void misc91_cases(void)
{
    int i;
    for (i = 0; i < 24; i++)
        snd_retq[i] = 0;
    /* startup_callback ranges */
    snd_ncalls = 0;
    snd_pos = 0;
    ow_startup_callback(0, &snd_ops);
    expect_i("startup code0 va", (int32_t)snd_va[0], 0x452100);
    expect_i("startup code0 arg", snd_eax_seen, 0);
    snd_ncalls = 0;
    ow_startup_callback(500, &snd_ops);
    expect_i("startup code500 va", (int32_t)snd_va[0], 0x452100);
    snd_ncalls = 0;
    ow_startup_callback(0x1F5, &snd_ops);
    expect_i("startup edge hi va", (int32_t)snd_va[0], 0x474640);
    expect_i("startup edge hi arg", snd_eax_seen, 0);
    snd_ncalls = 0;
    ow_startup_callback(0x3E9, &snd_ops);
    expect_i("startup out of range", snd_ncalls, 0);
    /* input_state */
    {
        static uint8_t table[0x100];
        memset(table, 0, sizeof table);
        for (i = 0; i < 24; i++)
            snd_retq[i] = 0;
        snd_retq[0] = 0x101;
        snd_retq[1] = 0x202;
        snd_retq[2] = 0x404;
        snd_ncalls = 0;
        snd_pos = 0;
        expect_i("instate recompute ret",
                 ow_input_state(3, 0, table, &snd_ops),
                 0x400 | 0x07);
        expect_i("instate cached", table[3 * 8], 7);
        expect_i("instate read cached",
                 ow_input_state(3, 5, table, &snd_ops), 0);
        table[3 * 8 + 5] = 0xAB;
        expect_i("instate read src5",
                 ow_input_state(3, 5, table, &snd_ops), 0xAB);
        expect_i("instate src range",
                 ow_input_state(0x1FF, 8, table, &snd_ops),
                 0x100);
        /* binding 7 chain: rets feed forward */
        snd_retq[0] = 0x101;
        snd_retq[1] = 0x202;
        snd_retq[2] = 0x404;
        snd_pos = 0;
        expect_i("instate b7",
                 ow_input_state(7, 0, table, &snd_ops),
                 0x400 | 0x07);
    }
}

static void sln93_cases(void)
{
    static char cluster[0x160];
    static const struct { int off; const char *s; } strs[] = {
        { 0x000, "012345678901234" }, { 0x010, "anub01" },
        { 0x017, "anub02" }, { 0x01E, "GRY\\a2.gry" },
        { 0x029, "anub04" }, { 0x030, "anub05" },
        { 0x037, "jug02" }, { 0x03D, "jug03" },
        { 0x043, "anub05" }, { 0x04A, "anub04" },
        { 0x051, "GRY\\q.gry" }, { 0x05B, "dead03" },
        { 0x062, "dead04" }, { 0x069, "dead04" },
        { 0x070, "GRY\\d4.gry" }, { 0x07B, "jug01" },
        { 0x081, "GRY\\j1.gry" }, { 0x08C, "oasis02" },
        { 0x094, "oasis04" }, { 0x09C, "anub03" },
        { 0x0A3, "GRY\\o2.gry" }, { 0x0AE, "oasis01" },
        { 0x0B6, "oasis1m" }, { 0x0BE, "GRY\\o5.gry" },
        { 0x0C9, "oasis07" }, { 0x0D1, "oasis06" },
        { 0x0D9, "dead2m" }, { 0x0E0, "dead02" },
        { 0x0E7, "dead02" }, { 0x0EE, "GRY\\o7.gry" },
        { 0x0F9, "rag01" }, { 0x0FF, "GRY\\r1.gry" },
        { 0x10A, "rag02" }, { 0x110, "GRY\\r2.gry" },
        { 0x11B, "rag04" }, { 0x121, "rag4m" },
        { 0x127, "rag06" }, { 0x12D, "rag4m" },
        { 0x133, "GRY\\r6.gry" }, { 0x13E, "dead01" },
        { 0x145, "dead1m" }, { 0x14C, "mik01" },
        { 0x152, "012345678901234" }
    };
    ow_sound_load_globals g;
    int32_t bc18 = 0, bc14 = 0;
    uint8_t fdfc = 0, f84 = 0, f73 = 0, f86 = 0;
    int i;
    memset(cluster, 0, sizeof cluster);
    for (i = 0; i < (int)(sizeof strs / sizeof strs[0]); i++)
        strcpy(cluster + strs[i].off, strs[i].s);
    memset(&g, 0, sizeof g);
    g.str_base = cluster;
    g.field_52bc18 = &bc18;
    g.field_52bc14 = &bc14;
    g.flag_9dfc = &fdfc;
    g.flag_9c84 = &f84;
    g.flag_9c73 = &f73;
    g.flag_9c86 = &f86;
    for (i = 0; i < 24; i++)
        snd_retq[i] = 0;
    snd_ncalls = 0;
    snd_pos = 0;
    ow_sound_load_named("ANUB01", &g, &snd_ops);
    expect_i("sln anub byte", fdfc, 0x0B);
    expect_i("sln load called", snd_ncalls, 1);
    expect_i("sln load path",
             strcmp(snd_load_path, "GRY\\a2.gry"), 0);
    ow_sound_load_named("anub05", &g, &snd_ops);
    expect_i("sln bc18 five", bc18, 5);
    expect_i("sln q byte", fdfc, 0x1C);
    ow_sound_load_named("jug02", &g, &snd_ops);
    expect_i("sln jug bc18 kept", bc18, 5);
    ow_sound_load_named("dead03", &g, &snd_ops);
    expect_i("sln dead03 sete", f84, 0);
    ow_sound_load_named("dead04", &g, &snd_ops);
    expect_i("sln dead04 sete", f84, 1);
    ow_sound_load_named("rag4m", &g, &snd_ops);
    expect_i("sln rag4m bc14", bc14, 2);
    ow_sound_load_named("rag04", &g, &snd_ops);
    expect_i("sln rag04 bc14", bc14, 0);
    snd_ncalls = 0;
    ow_sound_load_named("dead01", &g, &snd_ops);
    expect_i("sln dead01 bc14 one", bc14, 1);
    expect_i("sln dead01 no load", snd_ncalls, 0);
    ow_sound_load_named("mik01", &g, &snd_ops);
    expect_i("sln mik flag", f86, 1);
    expect_i("sln mik no load", snd_ncalls, 0);
    ow_sound_load_named("unknown", &g, &snd_ops);
    expect_i("sln unknown byte", fdfc, 0xFF);
    expect_i("sln unknown no load", snd_ncalls, 0);
}

static void stat94_cases(void)
{
    static int32_t tab[64];
    int i;
    for (i = 0; i < 64; i++)
        tab[i] = 0;
    ow_stat_add_436764(3, 10, tab);
    ow_stat_add_436764(3, 5, tab);
    expect_i("stat764 add", tab[3], 15);
    ow_stat_add_436764(8, 10, tab);
    ow_stat_add_436764(-1, 10, tab);
    expect_i("stat764 bounds", tab[3], 15);
    ow_stat_add_436778(0, 7, tab);
    expect_i("stat778 add", tab[0], 7);
    ow_stat_add_43678c(2, 3, 10, tab);
    expect_i("stat78c cell", tab[2 * 8 + 3], 10);
    ow_stat_add_43678c(2, 8, 10, tab);
    ow_stat_add_43678c(-1, 3, 10, tab);
    expect_i("stat78c bounds", tab[2 * 8 + 3], 10);
    ow_stat_add_4367ac(7, 7, 4, tab);
    expect_i("stat7ac corner", tab[7 * 8 + 7], 4);
}

static int32_t lead_active[8], lead_score[8];
static int each_calls;
static uint8_t *each_recs[8];
static int32_t fake_lead_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x455704)
        return lead_active[a->eax & 7];
    if (va == 0x436BEC)
        return lead_score[a->eax & 7];
    if (va == 0x4740E4) {
        each_recs[each_calls < 8 ? each_calls : 7] =
            (uint8_t *)(uintptr_t)a->eax;
        each_calls++;
        return 0;
    }
    return 0;
}
static const ow_sound_ops lead_ops = { fake_lead_regs };

static void rst103_cases(void)
{
    static int32_t block4[0x104];
    static int32_t stats[128];
    static int32_t mats[130];
    static char strings[0x800];
    ow_reset_all_globals g;
    static const uint32_t no_ins = 0;
    ow_end_queue_globals q;
    int32_t eb5e4 = 9, eb5e8 = 9, eaf40 = 9, eaf3c = 9;
    int32_t handle = 0x1234;
    uint16_t wac34 = 9;
    int i;
    memset(&g, 0, sizeof g);
    g.zero_b5e4 = &eb5e4;
    g.zero_b5e8 = &eb5e8;
    g.zero_af40 = &eaf40;
    g.zero_af3c = &eaf3c;
    g.handle_slot = &handle;
    g.string_block = strings;
    g.word_ac34 = &wac34;
    g.block_b1d8 = block4;
    g.stat_a = stats;
    g.stat_b = stats + 64;
    g.matrix_a = mats;
    g.matrix_b = mats + 65;
    memset(block4, 0x5A, sizeof block4);
    memset(stats, 0x5A, sizeof stats);
    memset(mats, 0x5A, sizeof mats);
    memset(strings, 0, sizeof strings);
    memset(&q, 0, sizeof q);
    {
        static uint8_t qentries[0x30];
        static int32_t qcount;
        static uint8_t qflag;
        memset(qentries, 0x77, sizeof qentries);
        qcount = 2;
        qflag = 1;
        q.entries = qentries;
        q.count = &qcount;
        q.flag = &qflag;
    }
    sl_canned = "R";
    sl_load_calls = 0;
    ow_game_reset_all(&g, &snd_ops, &sl85_ops, &QG, &no_ins);
    expect_i("rst zeros", eb5e4 + eb5e8 + eaf40 + eaf3c, 0);
    expect_i("rst str loads", sl_load_calls, 15);
    expect_i("rst string block", strings[0], 'R');
    expect_i("rst word ac34", wac34, 0);
    expect_i("rst block first zeroed last", block4[0], 0);
    expect_i("rst block zeroed", block4[1], 0);
    expect_i("rst block mid", block4[0x80], 0);
    expect_i("rst stat zeroed", stats[3] + stats[64 + 3], 0);
    expect_i("rst queue cleared", q_count, 0);
    for (i = 1; i < 65; i++)
        if (mats[i] != 0 || mats[65 + i] != 0)
            break;
    expect_i("rst matrices zeroed", i, 65);
    expect_i("rst matrix idx0 kept", mats[0] != 0 && mats[65] != 0,
             1);
}

/* batch 104: small getters + net forwarders */
static uint8_t fwd_gnet[0x20];
static uint8_t fwd_obj[0x220];
static int32_t fwd_dword;
static void *lock_handle_seen;
static int32_t lock_ms_seen;
static int lock_calls, unlock_calls;
static int32_t fake_wait_single(void *h, int32_t ms)
{
    lock_handle_seen = h;
    lock_ms_seen = ms;
    lock_calls++;
    return 0;
}
static int32_t fake_release_mutex(void *h)
{
    lock_handle_seen = h;
    unlock_calls++;
    return 1;
}
static const ow_net_lock_ops fwd_lock_ops = {
    fake_wait_single, fake_release_mutex
};

static void fwd104_cases(void)
{
    ow_net_fwd_globals g;
    int32_t slot = -77;
    memset(fwd_gnet, 0, sizeof fwd_gnet);
    memset(fwd_obj, 0, sizeof fwd_obj);
    *(int32_t *)(fwd_gnet + 0x14) = 3;
    *(int32_t *)(fwd_gnet + 0x8) = -9;
    *(int32_t *)(fwd_obj + 0x48) = 111;
    *(int32_t *)(fwd_obj + 0x50) = 222;
    *(int32_t *)(fwd_obj + 0x5C) = 5;
    *(int32_t *)(fwd_obj + 0x208) = (int32_t)(uintptr_t)&slot;
    fwd_dword = 4242;
    g.g_net = fwd_gnet;
    g.net_obj = fwd_obj;
    g.dword_71eaa0 = &fwd_dword;
    expect_i("fwd display obj",
             (int32_t)(uintptr_t)ow_display_obj_47adc0(
                 (void *)(uintptr_t)0x748534), 0x748534);
    expect_i("fwd global 47adc8", ow_global_47adc8(&slot), -77);
    expect_i("fwd game active", ow_net_game_active(&g), 3);
    expect_i("fwd field8", ow_net_field8_4555d0(&g), -9);
    expect_i("fwd global bc", ow_net_global_4555bc(&g), 4242);
    expect_i("fwd field48", ow_net_field48_4555c4(&g), 111);
    expect_i("fwd cond a4 on", ow_net_cond_4555a4(&g), 222);
    snd_ncalls = 0;
    snd_pos = 0;
    snd_retq[0] = 909;
    expect_i("fwd cond 584 on",
             ow_net_cond_455584(7, &g, &snd_ops), 909);
    expect_i("fwd cond 584 va", (int32_t)snd_va[0],
             (int32_t)0x4F5C88);
    expect_i("fwd cond 584 edx", snd_edx[0], 7);
    expect_i("fwd cond 584 eax obj", snd_eax_seen,
             (int32_t)(uintptr_t)fwd_obj);
    *(int32_t *)(fwd_gnet + 0x14) = 0;
    expect_i("fwd cond a4 off", ow_net_cond_4555a4(&g), 0);
    snd_ncalls = 0;
    expect_i("fwd cond 584 off",
             ow_net_cond_455584(7, &g, &snd_ops), 0);
    expect_i("fwd cond 584 off ncalls", snd_ncalls, 0);
    snd_ncalls = 0;
    snd_pos = 0;
    snd_retq[0] = 3131;
    expect_i("fwd find98", ow_net_find98_4555dc(2, &g, &snd_ops),
             3131);
    expect_i("fwd find98 va", (int32_t)snd_va[0],
             (int32_t)0x4F5BD4);
    expect_i("fwd find98 edx", snd_edx[0], 2);
    snd_ncalls = 0;
    snd_pos = 0;
    snd_retq[0] = 1;
    expect_i("fwd role", ow_net_role_455630(4, &g, &snd_ops), 1);
    expect_i("fwd role va", (int32_t)snd_va[0],
             (int32_t)0x4F5E5C);
    snd_ncalls = 0;
    snd_pos = 0;
    snd_retq[0] = 2;
    expect_i("fwd local player",
             ow_net_local_player(&g, &snd_ops), 2);
    expect_i("fwd local edx from 5c", snd_edx[0], 5);
    ow_net_split_4f70e8(fwd_obj, (int32_t)0xABCD1234);
    expect_i("fwd split 6c", *(int32_t *)(fwd_obj + 0x6C),
             (int32_t)0xABCD1234);
    expect_i("fwd split 60", *(int32_t *)(fwd_obj + 0x60), 0x1234);
    expect_i("fwd split 5c", *(int32_t *)(fwd_obj + 0x5C), 0xABCD);
    *(int32_t *)(fwd_obj + 0x6C) = (int32_t)0xDEADBEEF;
    expect_i("fwd combine", ow_net_combine_4f7100(fwd_obj),
             (int32_t)0xABCD1234);
    expect_i("fwd combine stored", *(int32_t *)(fwd_obj + 0x6C),
             (int32_t)0xABCD1234);
    lock_calls = 0;
    unlock_calls = 0;
    expect_i("fwd lock ret",
             ow_net_lock_4f714c(fwd_obj, &fwd_lock_ops), 0);
    expect_i("fwd lock ms", lock_ms_seen, -1);
    expect_i("fwd lock handle",
             (int32_t)(uintptr_t)lock_handle_seen,
             (int32_t)(uintptr_t)&slot);
    expect_i("fwd unlock ret",
             ow_net_unlock_4f7164(fwd_obj, &fwd_lock_ops), 1);
    expect_i("fwd unlock calls", unlock_calls, 1);
}

/* batch 105: session slot finders/setters */
static uint8_t f105_obj[8 + 8 * 4];
static uint8_t f105_slots[8][0x130];

static void f105_setup(void)
{
    int i;
    memset(f105_obj, 0, sizeof f105_obj);
    memset(f105_slots, 0, sizeof f105_slots);
    for (i = 0; i < 8; i++) {
        *(int32_t *)(f105_obj + 8 + i * 4) =
            (int32_t)(uintptr_t)f105_slots[i];
        *(int32_t *)(f105_slots[i] + 0x00) = 1000 + i;
        *(int32_t *)(f105_slots[i] + 0x08) = 2000 + i;
        *(int32_t *)(f105_slots[i] + 0x0C) = 7 - i;
        *(int32_t *)(f105_slots[i] + 0x10) = 0xABCD;
        *(int32_t *)(f105_slots[i] + 0x118) = 3000 + i;
        *(int32_t *)(f105_slots[i] + 0x11C) = 3100 + i;
        *(int32_t *)(f105_slots[i] + 0x120) = 3200 + i;
        *(int32_t *)(f105_slots[i] + 0x124) = 3300 + i;
    }
    *(int32_t *)(f105_slots[7] + 0x0C) = 99; /* id 0 absent */
}

static void find105_cases(void)
{
    int32_t s3 = (int32_t)(uintptr_t)f105_slots[3];
    f105_setup();
    expect_i("f105 b44 hit",
             (int32_t)(uintptr_t)ow_net_find_slot_4f5b44(f105_obj, 4),
             s3);
    expect_i("f105 b44 miss",
             (int32_t)(uintptr_t)ow_net_find_slot_4f5b44(f105_obj, 0),
             0);
    expect_i("f105 b44 range hi",
             (int32_t)(uintptr_t)ow_net_find_slot_4f5b44(f105_obj, 8),
             0);
    expect_i("f105 b44 range neg",
             (int32_t)(uintptr_t)ow_net_find_slot_4f5b44(f105_obj, -1),
             0);
    expect_i("f105 b78 hit",
             (int32_t)(uintptr_t)ow_net_find_slot_4f5b78(f105_obj,
                                                         1003),
             s3);
    expect_i("f105 b78 miss",
             (int32_t)(uintptr_t)ow_net_find_slot_4f5b78(f105_obj,
                                                         9999),
             0);
    expect_i("f105 ba0",
             (int32_t)(uintptr_t)ow_net_find98_4f5ba0(f105_obj, 1003),
             s3 + 0x98);
    expect_i("f105 bd4",
             (int32_t)(uintptr_t)ow_net_find98_4f5bd4(f105_obj, 4),
             s3 + 0x98);
    expect_i("f105 bd4 miss",
             (int32_t)(uintptr_t)ow_net_find98_4f5bd4(f105_obj, 0),
             0);
    expect_i("f105 c14",
             (int32_t)(uintptr_t)ow_net_find18_4f5c14(f105_obj, 1003),
             s3 + 0x18);
    expect_i("f105 c48",
             (int32_t)(uintptr_t)ow_net_find18_4f5c48(f105_obj, 4),
             s3 + 0x18);
    expect_i("f105 c88", ow_net_find0_4f5c88(f105_obj, 4), 1003);
    expect_i("f105 c88 miss", ow_net_find0_4f5c88(f105_obj, 0), -1);
    expect_i("f105 cc8", ow_net_findc_4f5cc8(f105_obj, 1003), 4);
    expect_i("f105 cc8 miss", ow_net_findc_4f5cc8(f105_obj, 9999),
             -1);
    expect_i("f105 cfc", ow_net_find10_4f5cfc(f105_obj, 4), 0xABCD);
    expect_i("f105 cfc miss", ow_net_find10_4f5cfc(f105_obj, 0), 0);
    expect_i("f105 d3c", ow_net_find10_4f5d3c(f105_obj, 1003),
             0xABCD);
    expect_i("f105 d70 sel1",
             ow_net_stride_get_4f5d70(f105_obj, 4, 1), 3003);
    expect_i("f105 d70 sel4",
             ow_net_stride_get_4f5d70(f105_obj, 4, 4), 3303);
    expect_i("f105 d70 sel0",
             ow_net_stride_get_4f5d70(f105_obj, 4, 0), -1);
    expect_i("f105 d70 sel5",
             ow_net_stride_get_4f5d70(f105_obj, 4, 5), -1);
    expect_i("f105 d70 miss",
             ow_net_stride_get_4f5d70(f105_obj, 0, 1), -1);
    expect_i("f105 dec sel2",
             ow_net_stride_get_4f5dec(f105_obj, 1003, 2), 3103);
    expect_i("f105 e5c", ow_net_find8_4f5e5c(f105_obj, 4), 2003);
    expect_i("f105 e5c miss", ow_net_find8_4f5e5c(f105_obj, 0), -1);
    expect_i("f105 e9c", ow_net_find8_4f5e9c(f105_obj, 1003), 2003);
    expect_i("f105 ed0 ret",
             ow_net_set8_4f5ed0(f105_obj, 1003, 555), 9);
    expect_i("f105 ed0 store", *(int32_t *)(f105_slots[3] + 8), 555);
    expect_i("f105 ed0 miss ret",
             ow_net_set8_4f5ed0(f105_obj, 9999, 555), 8);
    expect_i("f105 f00 ret",
             ow_net_setc_4f5f00(f105_obj, 1003, 42), 9);
    expect_i("f105 f00 store", *(int32_t *)(f105_slots[3] + 0x0C),
             42);
    f105_setup();
    expect_i("f105 f30 store ret",
             ow_net_set10_4f5f30(f105_obj, 4, 0x1234, 1), 9);
    expect_i("f105 f30 store", *(int32_t *)(f105_slots[3] + 0x10),
             0x1234);
    expect_i("f105 f30 merge ret",
             ow_net_set10_4f5f30(f105_obj, 4, 0x0E0E, 0), 9);
    expect_i("f105 f30 merge", *(int32_t *)(f105_slots[3] + 0x10),
             0x1E0E);
    expect_i("f105 f30 miss ret",
             ow_net_set10_4f5f30(f105_obj, 0, 1, 1), 8);
    expect_i("f105 f30 range ret",
             ow_net_set10_4f5f30(f105_obj, 9, 1, 1),
             (int32_t)(uintptr_t)f105_obj);
    f105_setup();
    expect_i("f105 f8c merge ret",
             ow_net_set10_4f5f8c(f105_obj, 1003, 0x00F0, 0), 9);
    expect_i("f105 f8c merge", *(int32_t *)(f105_slots[3] + 0x10),
             0xA0F0);
    f105_setup();
    expect_i("f105 fdc merge ret",
             ow_net_mod10_4f5fdc(f105_obj, 4, 0x00F0, 1), 9);
    expect_i("f105 fdc merge", *(int32_t *)(f105_slots[3] + 0x10),
             0xA0F0);
    *(int32_t *)(f105_slots[3] + 0x10) = 0xFFFF;
    expect_i("f105 fdc clear ret",
             ow_net_mod10_4f5fdc(f105_obj, 4, 0x0FF0, 0), 0xF00F);
    expect_i("f105 fdc clear", *(int32_t *)(f105_slots[3] + 0x10),
             0xF00F);
    expect_i("f105 fdc miss ret",
             ow_net_mod10_4f5fdc(f105_obj, 0, 1, 0), 8);
    f105_setup();
    *(int32_t *)(f105_slots[3] + 0x10) = 0xFFFF;
    expect_i("f105 6040 clear ret",
             ow_net_mod10_4f6040(f105_obj, 1003, 0x0FF0, 0), 9);
    expect_i("f105 6040 clear", *(int32_t *)(f105_slots[3] + 0x10),
             0xF00F);
    f105_setup();
    expect_i("f105 6098 ret sel",
             ow_net_stride_set_4f6098(f105_obj, 4, 2, 777), 2);
    expect_i("f105 6098 store",
             *(int32_t *)(f105_slots[3] + 0x11C), 777);
    expect_i("f105 6098 bad sel ret",
             ow_net_stride_set_4f6098(f105_obj, 4, 9, 777), 9);
    expect_i("f105 6098 miss ret",
             ow_net_stride_set_4f6098(f105_obj, 0, 1, 777), 8);
    expect_i("f105 610c ret sel",
             ow_net_stride_set_4f610c(f105_obj, 1003, 4, 888), 4);
    expect_i("f105 610c store",
             *(int32_t *)(f105_slots[3] + 0x124), 888);
}

/* batch 106: display selector, savegame name, net bits */
static char *fake_strcpy(char *dst, const char *src)
{
    char *d = dst;
    while ((*d++ = *src++) != '\0')
        ;
    return dst;
}
static const ow_lstrcpy_ops sel_strcpy_ops = { fake_strcpy };

static void sel106_cases(void)
{
    int32_t slot = 0;
    char buf[32];
    uint8_t obj[0x120];
    ow_net_start_globals sg;
    ow_net_fwd_globals ng;
    int32_t started = 0;
    int32_t notify_slot = 0;
    expect_i("sel set nonzero",
             ow_display_select_set_47add0(1, &slot, 0x750544,
                                          0x748534), 0x750544);
    expect_i("sel slot stored", slot, 0x750544);
    expect_i("sel test eq no",
             ow_display_select_test_47ade8(&slot, 0x748534), 0);
    expect_i("sel test ne yes",
             ow_display_select_test_ne_47adfc(&slot, 0x748534), 1);
    expect_i("sel set zero",
             ow_display_select_set_47add0(0, &slot, 0x750544,
                                          0x748534), 0x748534);
    expect_i("sel test eq yes",
             ow_display_select_test_47ade8(&slot, 0x748534), 1);
    memset(buf, 'x', sizeof buf);
    expect_i("sav ret dst",
             (int32_t)(uintptr_t)ow_savegame_name_482590(
                 buf, "outwars.sav"), (int32_t)(uintptr_t)buf);
    expect_i("sav bytes", strcmp(buf, "outwars.sav"), 0);
    memset(buf, 'x', sizeof buf);
    ow_savegame_name_482590(buf, "abc");
    expect_i("sav odd len", strcmp(buf, "abc"), 0);
    expect_i("sav odd no overrun", buf[4], 'x');
    memset(fwd_gnet, 0, sizeof fwd_gnet);
    memset(fwd_obj, 0, sizeof fwd_obj);
    *(int32_t *)(fwd_gnet + 0x14) = 1;
    *(int32_t *)(fwd_obj + 0x5C) = 6;
    ng.g_net = fwd_gnet;
    ng.net_obj = fwd_obj;
    ng.dword_71eaa0 = &slot;
    expect_i("local id on", ow_net_local_id_4555f0(&ng), 6);
    *(int32_t *)(fwd_gnet + 0x14) = 0;
    expect_i("local id off", ow_net_local_id_4555f0(&ng), -1);
    memset(obj, 0, sizeof obj);
    expect_i("set e8 ret",
             (int32_t)(uintptr_t)ow_net_set_e8_4f6184(
                 obj, "NAME", &sel_strcpy_ops),
             (int32_t)(uintptr_t)(obj + 0xE8));
    expect_i("set e8 bytes", strcmp((char *)(obj + 0xE8), "NAME"),
             0);
    expect_i("get e8", (int32_t)(uintptr_t)ow_net_e8_4f6198(obj),
             (int32_t)(uintptr_t)(obj + 0xE8));
    ow_net_set_68_4f61a0(obj, "AB", &sel_strcpy_ops);
    expect_i("set 68 bytes", strcmp((char *)(obj + 0x68), "AB"), 0);
    sg.init_arg = (const void *)(uintptr_t)0x527E64;
    sg.g_net = fwd_gnet;
    sg.app_guid = (const void *)(uintptr_t)0x526734;
    sg.started = &started;
    snd_ncalls = 0;
    snd_pos = 0;
    snd_retq[0] = 11;
    snd_retq[1] = 22;
    expect_i("net_start ret", ow_net_start(&sg, &snd_ops), 22);
    expect_i("net_start va0", (int32_t)snd_va[0], (int32_t)0x4EDB2B);
    expect_i("net_start va1", (int32_t)snd_va[1], (int32_t)0x4D9CB0);
    expect_i("net_start guid edx", snd_edx[1], 0x526734);
    expect_i("net_start started", started, 1);
    snd_ncalls = 0;
    expect_i("notify empty ret",
             ow_net_notify_455288(0x1AB, &notify_slot, &snd_ops),
             0x1AB);
    expect_i("notify empty ncalls", snd_ncalls, 0);
    notify_slot = 0x1234;
    snd_pos = 0;
    snd_retq[0] = 77;
    expect_i("notify ret",
             ow_net_notify_455288(0x1AB, &notify_slot, &snd_ops),
             77);
    expect_i("notify edx byte", snd_edx[0], 0xAB);
    expect_i("notify eax slot", snd_eax_seen, 0x1234);
    expect_i("set slot ret", ow_net_set_slot_4552a4(99, &notify_slot),
             99);
    expect_i("set slot stored", notify_slot, 99);
    f105_setup();
    ng.net_obj = f105_obj;
    ng.g_net = fwd_gnet;
    snd_ncalls = 0;
    snd_pos = 0;
    snd_retq[0] = 55;
    expect_i("close ret",
             ow_net_close_455c84(4, 0xDD, 0xBB, &ng, &snd_ops), 55);
    expect_i("close va", (int32_t)snd_va[0], (int32_t)0x4DC328);
    expect_i("close edx a", snd_edx[0], 0xA);
    expect_i("close ebx in", snd_ebx[0], 4);
    expect_i("close ecx in edx", snd_ecx_seen, 0xDD);
    expect_i("close stack0 ebx", snd_stack0, 0xBB);
    expect_i("close stack1 role-1", snd_stack1, 2002);
}

/* batch 107: snd_exists_4d2ee4 with residues */
static void snd107_cases(void)
{
    static int32_t recs[100];
    ow_snd_exists_globals g;
    uint8_t muted = 0;
    int32_t on = 1;
    int i;
    for (i = 0; i < 100; i++)
        recs[i] = 0;
    recs[2 * 3] = 42;  /* record 3: id 42, handle 0 */
    recs[2 * 40] = 43; /* record 40: id 43, handle 9 */
    recs[2 * 40 + 1] = 9;
    g.muted_flag = &muted;
    g.sound_on = &on;
    g.records = recs;
    /* match at record 40: counter 0x140, mov al,1 -> 0x101 */
    expect_i("sndx hit", ow_snd_exists_4d2ee4(0x777, 43, &g), 0x101);
    /* match with handle 0 at record 3: counter 24 -> al=0 -> 0 */
    expect_i("sndx no handle", ow_snd_exists_4d2ee4(0x777, 42, &g),
             0);
    /* no match: counter 0x190 -> 0x100 */
    expect_i("sndx miss", ow_snd_exists_4d2ee4(0x777, 99, &g), 0x100);
    muted = 1;
    expect_i("sndx muted", ow_snd_exists_4d2ee4(0x777, 43, &g),
             0x700);
    muted = 0;
    on = 0;
    expect_i("sndx off", ow_snd_exists_4d2ee4(0x777, 43, &g), 0x700);
}

/* batch 108: nuke constructors + time_now_us */
static int32_t fake_query_counter(int32_t *lo, int32_t *hi)
{
    *lo = 0x10000000;
    *hi = 2;
    return 1;
}
static int32_t fake_time_get_time(void)
{
    return 12345;
}
static const ow_time_ops nuke_time_ops = {
    fake_query_counter, fake_time_get_time
};

static int f32_eq(const uint8_t *p, int32_t off, float want)
{
    float got;
    memcpy(&got, p + off, 4);
    return got == want;
}

static void nuke108_cases(void)
{
    static uint8_t obj[0x80];
    static const double k256 = 256.0;
    static const double kinv = 0.000244140625;
    static const int32_t pos[3] = { 10, 20, 30 };
    static const int32_t pos2[3] = { 4096, -8192, 2048 };
    ow_nuke_globals g;
    ow_time_globals tg;
    int32_t qpc_flag;
    double qpc_scale = 1.0;
    uint8_t *r;
    g.scale_a = &k256;
    g.pos_scale = &kinv;
    g.scale_b = &k256;
    g.scale_c = &k256;
    memset(obj, 0x5A, sizeof obj);
    snd_ncalls = 0;
    snd_pos = 0;
    snd_retq[0] = (int32_t)(uintptr_t)obj;
    r = ow_nuke_create_4e7020(pos, 7, 100, 41, 0xFF, &g, &snd_ops);
    expect_i("nuke20 ret", (int32_t)(uintptr_t)r,
             (int32_t)(uintptr_t)obj);
    expect_i("nuke20 va", (int32_t)snd_va[0], (int32_t)0x4E7258);
    expect_i("nuke20 byte0", obj[0], 0);
    expect_i("nuke20 f4", *(int32_t *)(obj + 4), 1);
    expect_i("nuke20 f8", *(int32_t *)(obj + 8), 7);
    expect_i("nuke20 f44", *(int32_t *)(obj + 0x44), 100);
    expect_i("nuke20 f48 half", *(int32_t *)(obj + 0x48), 20);
    expect_i("nuke20 f10", *(int32_t *)(obj + 0x10), 0xFF);
    expect_i("nuke20 pos0", *(int32_t *)(obj + 0x14), 10);
    expect_i("nuke20 pos2", *(int32_t *)(obj + 0x1C), 30);
    expect_i("nuke20 f50", *(int32_t *)(obj + 0x50), 0);
    expect_i("nuke20 x", f32_eq(obj, 0x6C, 100.0f), 1);
    expect_i("nuke20 halfscale", f32_eq(obj, 0x70, 5120.0f), 1);
    expect_i("nuke20 x dup", f32_eq(obj, 0x74, 100.0f), 1);
    expect_i("nuke20 x sq", f32_eq(obj, 0x78, 10000.0f), 1);
    snd_pos = 0;
    snd_retq[0] = 0;
    expect_i("nuke20 alloc fail",
             (int32_t)(uintptr_t)ow_nuke_create_4e7020(
                 pos, 7, 100, 41, 0xFF, &g, &snd_ops), 0);
    memset(obj, 0x5A, sizeof obj);
    snd_pos = 0;
    snd_retq[0] = (int32_t)(uintptr_t)obj;
    r = ow_nuke_create_4e70a0(pos2, 3, 50, 10, 9, &g, &snd_ops);
    expect_i("nukeA0 ret", (int32_t)(uintptr_t)r,
             (int32_t)(uintptr_t)obj);
    expect_i("nukeA0 byte0", obj[0], 1);
    expect_i("nukeA0 pos store", *(int32_t *)(obj + 0x30), -8192);
    expect_i("nukeA0 pscale0", f32_eq(obj, 0x60, 1.0f), 1);
    expect_i("nukeA0 pscale1", f32_eq(obj, 0x64, -2.0f), 1);
    expect_i("nukeA0 pscale2", f32_eq(obj, 0x68, 0.5f), 1);
    expect_i("nukeA0 halfscale", f32_eq(obj, 0x70, 1280.0f), 1);
    expect_i("nukeA0 x sq", f32_eq(obj, 0x78, 2500.0f), 1);
    memset(obj, 0x5A, sizeof obj);
    snd_pos = 0;
    snd_retq[0] = (int32_t)(uintptr_t)obj;
    r = ow_nuke_create_4e7138(pos, pos2, 0xB, 50, 100, 0x51, 0x52,
                              &g, &snd_ops);
    expect_i("nuke38 ret", (int32_t)(uintptr_t)r,
             (int32_t)(uintptr_t)obj);
    expect_i("nuke38 f8 ebx", *(int32_t *)(obj + 8), 0xB);
    expect_i("nuke38 f44 ecx", *(int32_t *)(obj + 0x44), 50);
    expect_i("nuke38 f48 half", *(int32_t *)(obj + 0x48), 50);
    expect_i("nuke38 f10 s1", *(int32_t *)(obj + 0x10), 0x51);
    expect_i("nuke38 f4c s2", *(int32_t *)(obj + 0x4C), 0x52);
    expect_i("nuke38 posA", *(int32_t *)(obj + 0x18), 20);
    expect_i("nuke38 posB", *(int32_t *)(obj + 0x2C), 4096);
    expect_i("nuke38 halfscale", f32_eq(obj, 0x70, 12800.0f), 1);
    expect_i("nuke38 x sq ecx", f32_eq(obj, 0x78, 2500.0f), 1);
    qpc_flag = 0;
    tg.qpc_flag = &qpc_flag;
    tg.qpc_scale = &qpc_scale;
    expect_i("time tick path", ow_time_now_us(&tg, &nuke_time_ops),
             12345000);
    qpc_flag = 1;
    expect_i("time qpc path", ow_time_now_us(&tg, &nuke_time_ops),
             0x10000000);
    expect_i("time flag rewritten", qpc_flag, 1);
}

/* batch 115: net_session_update + string accessors */
static void *sess_dp;
static const void *sess_desc;
static int32_t fake_set_session_desc(void *dp, const void *desc)
{
    sess_dp = dp;
    sess_desc = desc;
    return 0;
}
static char *fake_strcpy115(char *dst, const char *src)
{
    char *d = dst;
    while ((*d++ = *src++) != '\0')
        ;
    return dst;
}
static const ow_lstrcpy_ops sess_strcpy_ops = { fake_strcpy115 };

static int sess_frame_count;
static int32_t fake_sess_frame(uint32_t addr, ow_cb_args *a)
{
    uint8_t *frame = (uint8_t *)(uintptr_t)a->eax;
    expect_i("session error frame init", addr, 0x50C660);
    expect_i("session writable frame", frame != NULL, 1);
    if (frame != NULL) {
        memset(frame, 0, 0x84);
        ++sess_frame_count;
    }
    return 0x600D;
}

static void sess115_cases(void)
{
    static uint8_t obj[0x2C40];
    static uint8_t inner[0x1A0];
    ow_d3d_ops ops;
    memset(&ops, 0, sizeof ops);
    ops.set_session_desc = fake_set_session_desc;
    ops.call_regs = fake_sess_frame;
    sess_frame_count = 0;
    memset(obj, 0, sizeof obj);
    memset(inner, 0, sizeof inner);
    *(int32_t *)(inner + 0x54) = 0x51;
    *(int32_t *)(inner + 0x58) = 0x52;
    *(int32_t *)(inner + 0x5C) = 3;
    *(int32_t *)(inner + 0x60) = 0x1234;
    *(int32_t *)(inner + 0x64) = 0x53;
    *(int32_t *)(inner + 0x68) = 0x54;
    *(int32_t *)(inner + 0x70) = 0x55;
    *(int32_t *)(obj + 0x2BD4) = (int32_t)(uintptr_t)inner;
    *(int32_t *)(obj + 0x2BC4) = (int32_t)(uintptr_t)obj + 0x9000;
    expect_i("sess gated init ret",
             ow_net_session_update(obj, &ops), 0x600D);
    *(int32_t *)(obj + 0x14) = 1;
    expect_i("sess ret", ow_net_session_update(obj, &ops), 0);
    expect_i("session frames before and after gate", sess_frame_count, 2);
    expect_i("sess size", *(int32_t *)(obj + 0x2BD8), 0x50);
    expect_i("sess f64", *(int32_t *)(obj + 0x2C00), 0x53);
    expect_i("sess f58", *(int32_t *)(obj + 0x2BDC), 0x52);
    expect_i("sess str74", *(int32_t *)(obj + 0x2C08),
             (int32_t)(uintptr_t)(inner + 0x74));
    expect_i("sess strf4", *(int32_t *)(obj + 0x2C0C),
             (int32_t)(uintptr_t)(inner + 0xF4));
    expect_i("sess f54", *(int32_t *)(obj + 0x2C18), 0x51);
    expect_i("sess combined", *(int32_t *)(obj + 0x2C1C),
             0x31234);
    expect_i("sess f68", *(int32_t *)(obj + 0x2C20), 0x54);
    expect_i("sess f70 tail",
             *(int32_t *)(obj + 0x2BD8 + 0x4C), 0x55);
    expect_i("sess dp", (int32_t)(uintptr_t)sess_dp,
             (int32_t)(uintptr_t)obj + 0x9000);
    expect_i("sess desc ptr", (int32_t)(uintptr_t)sess_desc,
             (int32_t)(uintptr_t)(obj + 0x2BD8));
    ow_net_set_str_f4_4f7088(inner, "HELLO", &sess_strcpy_ops);
    expect_i("str f4 bytes",
             strcmp((char *)(inner + 0xF4), "HELLO"), 0);
    expect_i("str f4 get",
             (int32_t)(uintptr_t)ow_net_str_f4_4f709c(inner),
             (int32_t)(uintptr_t)(inner + 0xF4));
    ow_net_set_str_174_4f70a4(inner, "W", &sess_strcpy_ops);
    expect_i("str 174 get",
             (int32_t)(uintptr_t)ow_net_str_174_4f70b8(inner),
             (int32_t)(uintptr_t)(inner + 0x174));
}

/* batch 116: net host/join + player helpers */
static int32_t dp_open_ret, dp_flags_seen;
static int dp_close_n, dp_rel_n;
static int dp_caps_n, dp_desc_n;
static void *dp_expected, *dp_caps_expected;
static int32_t fake_dp_get_caps(void *dp, void *caps, int32_t flags)
{
    ++dp_caps_n;
    expect_i("DP caps object", dp == dp_expected, 1);
    expect_i("DP caps destination", caps == dp_caps_expected, 1);
    expect_i("DP caps flags", flags, 0);
    return (int32_t)0x80004005; /* Host deliberately ignores this result. */
}
static int32_t fake_dp_open(void *dp, const void *desc,
                            int32_t flags)
{
    (void)dp;
    (void)desc;
    dp_flags_seen = flags;
    return dp_open_ret;
}
static int32_t fake_dp_close(void *dp)
{
    (void)dp;
    dp_close_n++;
    return 0;
}
static int32_t fake_dp_release(void *com)
{
    (void)com;
    dp_rel_n++;
    return 0;
}
static uint8_t join_buf[0x60];
static int32_t fake_get_sdesc(void *dp, void *buf, int32_t *size)
{
    ++dp_desc_n;
    expect_i("DP desc object", dp == dp_expected, 1);
    expect_i("DP desc size pointer", size != NULL, 1);
    if (buf != NULL)
        memcpy(buf, join_buf, 0x50);
    if (size != NULL)
        *size = 0x50;
    return 0;
}
static uint8_t new_storage[0x20];
static uint8_t malloc_storage[0x60];
static int32_t host116_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4F4AC0) /* malloc */
        return (int32_t)(uintptr_t)malloc_storage;
    if (va == 0x4D91AC) /* operator new */
        return (int32_t)(uintptr_t)new_storage;
    if (va == 0x4F502C) /* ctor: returns this */
        return a->eax;
    return 0; /* 4DB188 and friends succeed */
}

static void host116_cases(void)
{
    static uint8_t obj[0x2C40];
    static uint8_t inner[0x300];
    static uint8_t player[0x80];
    static uint8_t recs[8][0x20];
    static const uint8_t srcdesc[0x20] = {
        0x50, 0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8,
        9, 10, 11, 12, 13, 14, 15, 16
    };
    ow_d3d_ops ops;
    int i;
    memset(&ops, 0, sizeof ops);
    ops.dp_open = fake_dp_open;
    ops.dp_close = fake_dp_close;
    ops.release = fake_dp_release;
    ops.dp_get_caps = fake_dp_get_caps;
    ops.get_session_desc = fake_get_sdesc;
    ops.call_regs = host116_regs;
    for (i = 0; i < 8; i++) {
        memset(recs[i], 0, sizeof recs[i]);
        *(int32_t *)(player + 8 + i * 4) =
            (int32_t)(uintptr_t)recs[i];
    }
    *(int32_t *)(recs[2] + 0) = 0x2A;
    *(int32_t *)(player + 0x50) = 0x2A;
    memset(obj, 0, sizeof obj);
    memset(inner, 0, sizeof inner);
    {
        static const int32_t guid[4] = {
            0x11111111, 0x22222222, 0x33333333, 0x44444444
        };
        *(int32_t *)(obj + 0x2BC8) = (int32_t)(uintptr_t)guid;
    }
    *(int32_t *)(inner + 0x58) = 0x58;
    *(int32_t *)(obj + 0x2BD4) = (int32_t)(uintptr_t)inner;
    *(int32_t *)(obj + 0x2BC4) = (int32_t)(uintptr_t)obj + 0x9000;
    *(int32_t *)(obj + 0x2C28) = (int32_t)(uintptr_t)player;
    dp_expected = (void *)(uintptr_t)*(int32_t *)(obj + 0x2BC4);
    dp_caps_expected = inner + 0x248;
    dp_caps_n = dp_desc_n = 0;
    dp_open_ret = 0;
    expect_i("host gated",
             ow_net_host(obj, "", &sess_strcpy_ops, &ops),
             (int32_t)0x80004005);
    *(int32_t *)(obj + 0x14) = 1;
    expect_i("host gated skips caps", dp_caps_n, 0);
    expect_i("host ret",
             ow_net_host(obj, "", &sess_strcpy_ops, &ops), 0);
    expect_i("host open flags", dp_flags_seen, 2);
    expect_i("host GetCaps", dp_caps_n, 1);
    expect_i("host no GetSessionDesc", dp_desc_n, 0);
    expect_i("host desc size", *(int32_t *)(obj + 0x2BD8), 0x50);
    expect_i("host guid", *(int32_t *)(obj + 0x2BF0), 0x11111111);
    expect_i("host guid tail", *(int32_t *)(obj + 0x2BF0 + 12),
             0x44444444);
    expect_i("host maxplayers", *(int32_t *)(obj + 0x2C00), 8);
    expect_i("host inner64 set", *(int32_t *)(inner + 0x64), 8);
    expect_i("host started flag", *(int32_t *)(obj + 0x0C), 1);
    expect_i("host new stored", *(int32_t *)(obj + 0x2C2C),
             (int32_t)(uintptr_t)new_storage);
    expect_i("host claim marked", *(int32_t *)(player + 0x28), 1);
    /* join */
    memset(join_buf, 0, sizeof join_buf);
    *(int32_t *)(join_buf + 4) = 0xF1;
    *(int32_t *)(join_buf + 0x28) = 0x64;
    *(int32_t *)(join_buf + 0x30) =
        (int32_t)(uintptr_t)"SESSNAME";
    *(int32_t *)(join_buf + 0x40) = 0x40;
    *(int32_t *)(join_buf + 0x44) = 0x20002;
    dp_caps_n = dp_desc_n = 0;
    expect_i("join ret",
             ow_net_join(obj, srcdesc, &sess_strcpy_ops, &ops), 0);
    expect_i("join flags", dp_flags_seen, 0x81);
    expect_i("join no GetCaps", dp_caps_n, 0);
    expect_i("join GetSessionDesc twice", dp_desc_n, 2);
    expect_i("join inst guid", *(int32_t *)(obj + 0x2BE0), 0x04030201);
    expect_i("join inner58", *(int32_t *)(inner + 0x58), 0xF1);
    expect_i("join inner54", *(int32_t *)(inner + 0x54), 0x40);
    expect_i("join split hi", *(int32_t *)(inner + 0x5C), 2);
    expect_i("join name copied",
             strcmp((char *)(inner + 0x74), "SESSNAME"), 0);
    /* batch 117: the 4DACEC host twin */
    memset(obj, 0, sizeof obj);
    memset(inner, 0, sizeof inner);
    {
        static const int32_t guid2[4] = {
            0x11111111, 0x22222222, 0x33333333, 0x44444444
        };
        *(int32_t *)(obj + 0x2BC8) = (int32_t)(uintptr_t)guid2;
    }
    *(int32_t *)(obj + 0x2BD4) = (int32_t)(uintptr_t)inner;
    *(int32_t *)(obj + 0x2BC4) = (int32_t)(uintptr_t)obj + 0x9000;
    *(int32_t *)(obj + 0x2C28) = (int32_t)(uintptr_t)player;
    *(int32_t *)(obj + 0x14) = 1;
    *(int32_t *)(inner + 0x58) = 0x58;
    dp_caps_n = dp_desc_n = 0;
    expect_i("twin ret",
             ow_net_host_4dacec(obj, 0x18, 0x1C, 0x20, 0x24,
                                "F4", "S174", &sess_strcpy_ops,
                                &ops), 0);
    expect_i("twin GetCaps", dp_caps_n, 1);
    expect_i("twin no GetSessionDesc", dp_desc_n, 0);
    expect_i("twin f18", *(int32_t *)(obj + 0x2C18), 0x18);
    expect_i("twin f1c", *(int32_t *)(obj + 0x2C1C), 0x1C);
    expect_i("twin f20", *(int32_t *)(obj + 0x2C20), 0x20);
    expect_i("twin f24", *(int32_t *)(obj + 0x2C24), 0x24);
    expect_i("twin name f4",
             strcmp((char *)(inner + 0xF4), "F4"), 0);
    expect_i("twin name 174",
             strcmp((char *)(inner + 0x174), "S174"), 0);
    /* player helpers standalone */
    memset(player, 0, sizeof player);
    /* Reusing a session must free even claims 0 and 7. */
    memset(player + 0x24, 0x5A, 0x28);
    expect_i("player reset residue", ow_net_player_reset_4f581c(player),
             (int32_t)(uintptr_t)(player + 0x20));
    expect_i("player before claims", *(int32_t *)(player + 0x24),
             0x5A5A5A5A);
    expect_i("player after claims", *(int32_t *)(player + 0x48),
             0x5A5A5A5A);
    expect_i("player reset first", *(int32_t *)(player + 0x28), 0);
    expect_i("player reset last", *(int32_t *)(player + 0x44), 0);
    expect_i("player reset f4", *(int32_t *)(player + 4), 1);
    expect_i("player reset zero", *(int32_t *)(player + 0x30), 0);
    expect_i("player claim", ow_net_player_claim_4f5844(player),
             0);
    expect_i("player claim next",
             ow_net_player_claim_4f5844(player), 1);
    expect_i("player bump old",
             ow_net_player_bump_4f587c(player), 1);
    expect_i("player bump new", *(int32_t *)(player + 4), 2);
}

/* Two separate game-side objects share one in-memory provider. Only
 * descriptor publication and retrieval carry settings between them.
 * The 0x4DB188 seam supplies IDs and mirrors membership, standing in
 * for player creation and notifications. No transport or game EXE. */
#define NP_PTR(x) ((int32_t)(uintptr_t)(x))
#define NP_FIELD(x, off) (*(int32_t *)((x) + (off)))
#define NP_ERR ((int32_t)0x80004005)
typedef struct net_endpoint {
    struct net_peer *owner;
} net_endpoint;
typedef struct net_peer {
    uint8_t obj[0x2C40], inner[0x300], player[0x180];
    uint8_t remote[7][0x12C], task[0x18];
    net_endpoint dp;
    int open, released;
    int32_t id;
} net_peer;

static const uint8_t net_app_guid[16] = {
    0x00, 0x00, 0x66, 0xAC, 0xF9, 0x8A, 0xD0, 0x11,
    0xA8, 0xBC, 0x00, 0xA0, 0xC9, 0x00, 0x8A, 0x48
};
static const uint8_t net_instance[16] = {
    3, 7, 11, 19, 23, 29, 31, 37, 41, 43, 47, 53, 59, 61, 67, 71
};
static struct {
    net_peer host, guest;
    net_peer *creator;
    uint8_t desc[0x50], readback[0xD0];
    char name[0x80], password[0x80];
    int members, creates, closes, early_closes, releases, tasks, frees;
    int probes, reads, caps, updates, deny_player;
} net_pair;

static void pair_prepare(net_peer *p, const char *password)
{
    int i;
    memset(p, 0, sizeof *p);
    NP_FIELD(p->obj, 0x14) = 1;
    p->dp.owner = p;
    NP_FIELD(p->obj, 0x2BC4) = NP_PTR(&p->dp);
    NP_FIELD(p->obj, 0x2BC8) = NP_PTR(net_app_guid);
    NP_FIELD(p->obj, 0x2BD4) = NP_PTR(p->inner);
    NP_FIELD(p->obj, 0x2C28) = NP_PTR(p->player);
    /* 0x4F5944..51 aliases slot zero to the inline local player. */
    for (i = 0; i < 8; ++i) {
        uint8_t *slot = i ? p->remote[i - 1] : p->player + 0x50;
        NP_FIELD(p->player, 8 + 4 * i) = NP_PTR(slot);
        NP_FIELD(p->player, 0x28 + 4 * i) = -1;
        NP_FIELD(slot, 0x0C) = -1;
    }
    ow_net_set_str_f4_4f7088(p->inner, password, &sess_strcpy_ops);
}

static int32_t pair_publish(void *dp, const void *desc)
{
    const uint8_t *d = (const uint8_t *)desc;
    if (dp != &net_pair.host.dp || !net_pair.host.open ||
        NP_FIELD(d, 0x30) != NP_PTR(net_pair.host.inner + 0x74) ||
        NP_FIELD(d, 0x34) != NP_PTR(net_pair.host.inner + 0xF4))
        return NP_ERR;
    expect_i("pair desc size", NP_FIELD(d, 0), 0x50);
    memcpy(net_pair.desc, d, 0x50);
    memcpy(net_pair.desc + 8, net_instance, 16);
    strcpy(net_pair.name, (const char *)(uintptr_t)NP_FIELD(d, 0x30));
    strcpy(net_pair.password, (const char *)(uintptr_t)NP_FIELD(d, 0x34));
    NP_FIELD(net_pair.desc, 0x30) = NP_PTR(net_pair.name);
    NP_FIELD(net_pair.desc, 0x34) = NP_PTR(net_pair.password);
    ++net_pair.updates;
    return 0;
}

static int32_t pair_open(void *dp, const void *desc, int32_t flags)
{
    net_peer *p = ((net_endpoint *)dp)->owner;
    const uint8_t *d = (const uint8_t *)desc;
    if (p->open || p->released || NP_FIELD(d, 0) != 0x50 ||
        memcmp(d + 0x18, net_app_guid, 16) != 0)
        return NP_ERR;
    if (p == &net_pair.host && flags == 2) {
        p->open = 1;
        return pair_publish(dp, desc);
    }
    if (p != &net_pair.guest || flags != 0x81 || !net_pair.host.open ||
        memcmp(d + 8, net_pair.desc + 8, 16) != 0 ||
        NP_FIELD(d, 0x34) != NP_PTR(p->inner + 0xF4) ||
        strcmp((const char *)(uintptr_t)NP_FIELD(d, 0x34),
               net_pair.password) != 0)
        return NP_ERR;
    p->open = 1;
    return 0;
}

static int32_t pair_caps(void *dp, void *caps, int32_t flags)
{
    expect_i("pair host caps", dp == &net_pair.host.dp &&
             net_pair.host.open && !net_pair.host.id, 1);
    expect_i("pair caps destination", caps == net_pair.host.inner + 0x248, 1);
    expect_i("pair caps flags", flags, 0);
    ++net_pair.caps;
    return 0;
}

static int32_t pair_get(void *dp, void *buf, int32_t *size)
{
    uint8_t *d = (uint8_t *)buf;
    int32_t need = 0x51 + (int32_t)strlen(net_pair.name);
    expect_i("pair read by member", dp == &net_pair.guest.dp &&
             net_pair.guest.open && net_pair.guest.id != 0, 1);
    if (!buf || *size < need) {
        ++net_pair.probes;
        *size = need;
        return (int32_t)0x8877001E;
    }
    ++net_pair.reads;
    memcpy(d, net_pair.desc, 0x50);
    strcpy((char *)(d + 0x50), net_pair.name);
    NP_FIELD(d, 0x30) = NP_PTR(d + 0x50);
    NP_FIELD(d, 0x34) = 0;
    NP_FIELD(d, 0x2C) = net_pair.members;
    return 0;
}

static void pair_members(void)
{
    int i;
    for (i = 0; i < 2; ++i) {
        net_peer *p = i ? &net_pair.guest : &net_pair.host;
        if (!p->open)
            continue;
        NP_FIELD(p->remote[0], 0) = i ? net_pair.host.id : net_pair.guest.id;
        NP_FIELD(p->player, 0x48) = net_pair.members;
    }
}

static int32_t pair_close(void *dp)
{
    net_peer *p = ((net_endpoint *)dp)->owner;
    if (p->open) {
        ++net_pair.closes;
        if (p->id)
            --net_pair.members;
        p->id = p->open = 0;
        pair_members();
    } else {
        ++net_pair.early_closes;
    }
    return 0;
}

static int32_t pair_release(void *dp)
{
    net_peer *p = ((net_endpoint *)dp)->owner;
    expect_i("pair close before release", p->open || p->released, 0);
    p->released = 1;
    ++net_pair.releases;
    return 0;
}

static int32_t pair_regs(uint32_t va, ow_cb_args *a)
{
    net_peer *p;
    switch (va) {
    case 0x50C660:
        memset((void *)(uintptr_t)a->eax, 0, 0x84);
        return 0;
    case 0x4DB188:
        p = (net_peer *)(uintptr_t)a->eax;
        if (!p->open || p->id || net_pair.deny_player)
            return NP_ERR;
        net_pair.creator = p;
        p->id = 0x101 + ++net_pair.creates;
        NP_FIELD(p->player, 0x50) = p->id;
        ++net_pair.members;
        pair_members();
        return 0;
    case 0x4D91AC:
        expect_i("pair task size", a->eax, 0x18);
        ++net_pair.tasks;
        return NP_PTR(net_pair.creator->task);
    case 0x4F4AC0:
        expect_i("pair descriptor allocation", a->eax,
                 0x51 + (int32_t)strlen(net_pair.name));
        return NP_PTR(net_pair.readback);
    case 0x4F4BAF:
        expect_i("pair descriptor free", a->eax, NP_PTR(net_pair.readback));
        memset(net_pair.readback, 0, sizeof net_pair.readback);
        ++net_pair.frees;
        return 0;
    case 0x4F502C:
    case 0x4F5058:
    case 0x4F6A28:
    case 0x4F5A0C:
        return a->eax;
    case 0x4D9220:
        return 0;
    default:
        expect_i("pair unexpected call", (int32_t)va, 0);
        return NP_ERR;
    }
}

static void pair_cases(void)
{
    ow_d3d_ops ops;
    net_peer *h = &net_pair.host, *g = &net_pair.guest;
    uint8_t listing[20] = { 0 };
    int32_t guest_id;
    memset(&net_pair, 0, sizeof net_pair);
    memset(&ops, 0, sizeof ops);
    ops.dp_open = pair_open;
    ops.dp_get_caps = pair_caps;
    ops.dp_close = pair_close;
    ops.release = pair_release;
    ops.set_session_desc = pair_publish;
    ops.get_session_desc = pair_get;
    ops.call_regs = pair_regs;
    pair_prepare(h, "key");
    ow_net_set_str_74_4f7074(h->inner, "first", &sess_strcpy_ops);
    expect_i("pair host", ow_net_host(h->obj, "test", &sess_strcpy_ops,
                                     &ops), 0);
    expect_i("pair caps once", net_pair.caps, 1);
    expect_i("pair host started", NP_FIELD(h->obj, 0x0C), 1);
    expect_i("pair host role", NP_FIELD(h->obj, 8), 1);
    expect_i("pair host flags", ow_net_find10_4f5d3c(h->player, h->id),
             0x8001);
    expect_i("pair host claim", ow_net_findc_4f5cc8(h->player, h->id), 0);
    expect_i("pair first slot", NP_FIELD(h->player, 0x58), 1);
    expect_i("pair active host task", NP_FIELD(h->obj, 0x2C2C),
             NP_PTR(h->task));
    expect_i("pair default max", NP_FIELD(net_pair.desc, 0x28), 8);
    memcpy(listing + 4, net_pair.desc + 8, 16);

    /* Failed opens and failed player creation must leave the host
     * intact. Reinitialize only the guest provider after each failure. */
    pair_prepare(g, "key");
    listing[19] ^= 1;
    expect_i("pair stale", ow_net_join(g->obj, listing, &sess_strcpy_ops,
                                      &ops), NP_ERR);
    listing[19] ^= 1;
    expect_i("pair stale cleared", NP_FIELD(g->obj, 0x2BC4), 0);
    expect_i("pair stale released", g->released, 1);
    expect_i("pair no guest", net_pair.members, 1);
    pair_prepare(g, "wrong");
    expect_i("pair wrong password", ow_net_join(g->obj, listing,
                                               &sess_strcpy_ops, &ops), NP_ERR);
    expect_i("pair bad password released", g->released, 1);
    pair_prepare(g, "key");
    net_pair.deny_player = 1;
    expect_i("pair no player", ow_net_join(g->obj, listing,
                                          &sess_strcpy_ops, &ops), NP_ERR);
    net_pair.deny_player = 0;
    expect_i("pair failed join reset", NP_FIELD(g->obj, 0x14), 0);
    expect_i("pair failed join released", g->released, 1);
    expect_i("pair no orphan task", net_pair.tasks, 1);
    expect_i("pair no premature reads", net_pair.probes, 0);
    expect_i("pair host survives", h->open && net_pair.members == 1, 1);

    ow_net_set_str_74_4f7074(h->inner, "second", &sess_strcpy_ops);
    expect_str("pair unpublished", net_pair.name, "first");
    NP_FIELD(h->inner, 0x58) = 4;
    NP_FIELD(h->inner, 0x54) = 0x123;
    NP_FIELD(h->inner, 0x64) = 6;
    NP_FIELD(h->inner, 0x68) = 0x567;
    NP_FIELD(h->inner, 0x70) = 0x89A;
    ow_net_split_4f70e8(h->inner, 0x12340007);
    expect_i("pair publish", ow_net_session_update(h->obj, &ops), 0);
    pair_prepare(g, "key");
    expect_i("pair join", ow_net_join(g->obj, listing, &sess_strcpy_ops,
                                     &ops), 0);
    guest_id = g->id;
    expect_i("pair separate IDs", g->id && g->id != h->id, 1);
    expect_i("pair connected", net_pair.members, 2);
    expect_i("pair visible guest", NP_FIELD(h->remote[0], 0), g->id);
    expect_i("pair visible host", NP_FIELD(g->remote[0], 0), h->id);
    expect_i("pair guest role", NP_FIELD(g->obj, 8), 0);
    expect_i("pair guest started", NP_FIELD(g->obj, 0x0C), 1);
    expect_i("pair guest task", NP_FIELD(g->obj, 0x2C2C), NP_PTR(g->task));
    expect_i("pair guest flags", ow_net_find10_4f5d3c(g->player, g->id), 1);
    expect_i("pair guest last claim", NP_FIELD(g->player, 0x44), 0);
    expect_i("pair guest count", NP_FIELD(g->player, 0x48), 2);
    expect_str("pair name", (char *)g->inner + 0x74, "second");
    expect_i("pair flags", NP_FIELD(g->inner, 0x58), 4);
    expect_i("pair user1", NP_FIELD(g->inner, 0x54), 0x123);
    expect_i("pair user2 hi", NP_FIELD(g->inner, 0x5C), 0x1234);
    expect_i("pair user2 lo", NP_FIELD(g->inner, 0x60), 7);
    expect_i("pair user3", NP_FIELD(g->inner, 0x68), 0x567);
    expect_i("pair user4", NP_FIELD(g->inner, 0x70), 0x89A);
    expect_i("pair max", NP_FIELD(g->inner, 0x64), 6);

    ow_net_shutdown_4d9e08(g->obj, &ops);
    expect_i("pair departed", NP_FIELD(h->remote[0], 0), 0);
    expect_i("pair host alone", NP_FIELD(h->player, 0x48), 1);
    expect_i("pair guest cleared", NP_FIELD(g->obj, 0x2BC4), 0);
    expect_i("pair old guest released", g->released, 1);
    ow_net_set_str_74_4f7074(h->inner, "third", &sess_strcpy_ops);
    expect_i("pair republish", ow_net_session_update(h->obj, &ops), 0);
    pair_prepare(g, "key");
    expect_i("pair reconnect", ow_net_join(g->obj, listing,
                                          &sess_strcpy_ops, &ops), 0);
    expect_i("pair fresh guest", g->id != guest_id && g->id != 0, 1);
    expect_str("pair fresh name", (char *)g->inner + 0x74, "third");
    expect_i("pair host still flagged",
             ow_net_find10_4f5d3c(h->player, h->id), 0x8001);
    ow_net_shutdown_4d9e08(g->obj, &ops);
    ow_net_shutdown_4d9e08(h->obj, &ops);
    expect_i("pair host cleared", NP_FIELD(h->obj, 0x2BC4), 0);
    pair_prepare(g, "key");
    expect_i("pair host gone", ow_net_join(g->obj, listing,
                                          &sess_strcpy_ops, &ops), NP_ERR);
    expect_i("pair empty", net_pair.members, 0);
    expect_i("pair publications", net_pair.updates, 3);
    expect_i("pair player creations", net_pair.creates, 3);
    expect_i("pair tasks", net_pair.tasks, 3);
    expect_i("pair size probes", net_pair.probes, 2);
    expect_i("pair readbacks", net_pair.reads, 2);
    expect_i("pair freed", net_pair.frees, 2);
    expect_i("pair pre-open and failed closes", net_pair.early_closes, 9);
    expect_i("pair closes", net_pair.closes, 4);
    expect_i("pair releases", net_pair.releases, 7);
}
#undef NP_PTR
#undef NP_FIELD
#undef NP_ERR

/* batch 119: net_init + shutdown + name */
static int32_t init119_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4D91AC) /* operator new: size in eax */
        return (int32_t)(uintptr_t)malloc_storage + a->eax;
    if (va == 0x4F7B40)
        return 0xB40;
    return a->eax; /* ctors/dtors return this */
}

static void init119_cases(void)
{
    static uint8_t obj[0x2C40];
    static int32_t tables[0x84 / 4];
    ow_net_init_globals g;
    ow_d3d_ops ops;
    int i;
    int bad = 0;
    memset(&ops, 0, sizeof ops);
    ops.call_regs = init119_regs;
    ops.dp_close = fake_dp_close;
    ops.release = fake_dp_release;
    g.name = "INITNAME";
    g.tables = tables;
    memset(obj, 0x5A, sizeof obj);
    for (i = 0; i < 0x84 / 4; i++)
        tables[i] = 0x5A5A5A5A;
    expect_i("init ret obj",
             ow_net_init(obj, 0x6A1D, &g, &sess_strcpy_ops, &ops),
             (int32_t)(uintptr_t)obj);
    expect_i("init guid kept", *(int32_t *)(obj + 0x2BC8), 0x6A1D);
    expect_i("init sub0", *(int32_t *)(obj + 0x2BD0),
             (int32_t)(uintptr_t)malloc_storage + 0x28);
    expect_i("init sub1", *(int32_t *)(obj + 0x2BD4),
             (int32_t)(uintptr_t)malloc_storage + 0x278);
    expect_i("init sub2", *(int32_t *)(obj + 0x2C28),
             (int32_t)(uintptr_t)malloc_storage + 0x17C);
    expect_i("init f18", *(int32_t *)(obj + 0x18), 0xB40);
    expect_i("init name",
             strcmp((char *)(obj + 0x2B40), "INITNAME"), 0);
    expect_i("init pattern", *(int32_t *)(obj + 0x2B00), 1);
    expect_i("init pattern w", *(uint16_t *)(obj + 0x2B04), 0);
    for (i = 0; i < 0x84 / 4; i++) {
        int untouched = (i == 0);
        if (untouched ? tables[i] != 0x5A5A5A5A : tables[i] != 0)
            bad++;
    }
    expect_i("init tables skip-first", bad, 0);
    /* shutdown releases in order and zeroes heads */
    *(int32_t *)(obj + 0x2BC4) =
        (int32_t)(uintptr_t)obj + 0x9000;
    *(int32_t *)(obj + 0x2BC0) =
        (int32_t)(uintptr_t)obj + 0xA000;
    dp_close_n = 0;
    dp_rel_n = 0;
    expect_i("shutdown ret",
             ow_net_shutdown_4d9e08(obj, &ops),
             (int32_t)(uintptr_t)obj);
    expect_i("shutdown close", dp_close_n, 1);
    expect_i("shutdown releases", dp_rel_n, 2);
    expect_i("shutdown zeroed", *(int32_t *)(obj + 0x2BC4), 0);
    expect_i("shutdown zeroed0", *(int32_t *)(obj + 0x2BC0), 0);
    /* name pair */
    ow_net_set_name_4d9f08(obj, "NM", &sess_strcpy_ops);
    expect_i("name get",
             (int32_t)(uintptr_t)ow_net_name_4d9f1c(obj),
             (int32_t)(uintptr_t)(obj + 0x2B40));
    expect_i("name bytes", strcmp((char *)(obj + 0x2B40), "NM"),
             0);
}

/* batch 120: particle_spawn + comet_spawn */
static uint8_t comet_def_seen[0x44];
static int32_t comet_rand_seq[4];
static int comet_rand_pos;
static int32_t comet_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4C65D9)
        return comet_rand_seq[comet_rand_pos++ & 3];
    if (va == 0x4B6814)
        return 0x2E2E;
    if (va == 0x4AA084) {
        memcpy(comet_def_seen, (const void *)(uintptr_t)a->eax,
               sizeof comet_def_seen);
        return 0xAA;
    }
    return 0;
}

static void spawn120_cases(void)
{
    static uint8_t pool[0x12C0];
    static uint8_t kinds[0x80];
    static const int32_t pos[3] = { 11, 22, 33 };
    ow_particle_globals g;
    ow_sound_ops ops;
    int32_t mission_global = 0;
    uint8_t *r;
    int i;
    memset(&ops, 0, sizeof ops);
    ops.call_regs = comet_regs;
    g.pool = pool;
    g.kinds = kinds;
    memset(pool, 0, sizeof pool);
    memset(kinds, 0, sizeof kinds);
    kinds[2 * 0x18 + 0x16] = 1;
    kinds[2 * 0x18 + 4] = 0x7E;
    r = ow_particle_spawn(pos, 0x12345678, 2, &g);
    expect_i("part slot0", (int32_t)(uintptr_t)r,
             (int32_t)(uintptr_t)pool);
    expect_i("part live", pool[0], 1);
    expect_i("part index byte", pool[2], 0);
    expect_i("part size word", *(uint16_t *)(pool + 4), 0x5678);
    expect_i("part kind byte", pool[8], 0x7E);
    expect_i("part kind ptr", *(int32_t *)(pool + 0x0C),
             (int32_t)(uintptr_t)(kinds + 2 * 0x18));
    expect_i("part pos y", *(int32_t *)(pool + 0x14), 22);
    r = ow_particle_spawn(pos, 5, 2, &g);
    expect_i("part slot1", (int32_t)(uintptr_t)r,
             (int32_t)(uintptr_t)(pool + 0x30));
    expect_i("part index1", pool[0x30 + 2], 1);
    r = ow_particle_spawn(pos, 5, 3, &g);
    expect_i("part bad kind", (int32_t)(uintptr_t)r, 0);
    for (i = 0; i < 100; i++)
        pool[i * 0x30] = 1;
    r = ow_particle_spawn(pos, 5, 2, &g);
    expect_i("part full", (int32_t)(uintptr_t)r, 0);
    /* comet */
    comet_rand_seq[0] = 0x100;
    comet_rand_seq[1] = 0xABC;
    comet_rand_pos = 0;
    expect_i("comet ret",
             ow_comet_spawn(&mission_global, &ops), 0xAA);
    expect_i("comet kind byte", comet_def_seen[1], 3);
    expect_i("comet f0c", *(int32_t *)(comet_def_seen + 0x0C),
             0x9880);
    expect_i("comet vel", *(int32_t *)(comet_def_seen + 0x10),
             -0x180);
    expect_i("comet rand2", *(int32_t *)(comet_def_seen + 0x18),
             0xABC);
    expect_i("comet word2c",
             *(uint16_t *)(comet_def_seen + 0x2C), 0x28);
    expect_i("comet word2e",
             *(uint16_t *)(comet_def_seen + 0x2E), 0x2E2E);
    expect_i("comet word38",
             *(uint16_t *)(comet_def_seen + 0x38), 0xF0);
    expect_i("comet word42",
             *(uint16_t *)(comet_def_seen + 0x42), 0x7D00);
}

/* batch 121: player_take_hit gates + a mid path */
static uint32_t hud_vas[24];
static int hud_n;
static int hud_net_active;
static int32_t hud_regs(uint32_t va, ow_cb_args *a)
{
    (void)a;
    if (hud_n < 24)
        hud_vas[hud_n] = va;
    hud_n++;
    if (va == 0x456EA4)
        return 0xEA4;
    if (va == 0x455578)
        return hud_net_active;
    return 0;
}
static int hud_has_va(uint32_t va)
{
    int i;
    for (i = 0; i < hud_n && i < 24; i++)
        if (hud_vas[i] == va)
            return 1;
    return 0;
}

static void hit121_cases(void)
{
    static uint8_t unit[0x4800];
    static uint8_t pool[0x12C0];
    static uint8_t kinds[(0x0C + 1) * 0x18];
    static const double k667 = 0.667;
    static const int16_t atab[513];
    ow_particle_globals pg;
    ow_hit_globals g;
    ow_sound_ops ops;
    int32_t view;
    int32_t fa265c = 0, fa2684 = 0, g748510 = 0;
    static uint8_t fa2730[12];
    memset(&ops, 0, sizeof ops);
    ops.call_regs = hud_regs;
    pg.pool = pool;
    pg.kinds = kinds;
    g.scale = &k667;
    g.atan2_table = atab;
    g.particles = &pg;
    g.g_fa265c = &fa265c;
    g.g_fa2684 = &fa2684;
    g.g_fa2730 = fa2730;
    g.g_748510 = &g748510;
    memset(unit, 0, sizeof unit);
    memset(pool, 0, sizeof pool);
    memset(kinds, 0, sizeof kinds);
    /* mode -3: direct helper */
    expect_i("hit mode -3",
             ow_player_take_hit(unit, 0, -3, 0, NULL, &g, &ops),
             0xEA4);
    /* mode -4: duration stamp (needs gates open) */
    *(int32_t *)(unit + 0x1E) = 0x00010000;
    expect_i("hit mode -4 ret",
             ow_player_take_hit(unit, 0, -4, 0, NULL, &g, &ops),
             (int32_t)(uintptr_t)unit);
    expect_i("hit mode -4 stamp", unit[0x461A], 0x3C);
    /* busy gate */
    unit[0x462B] = 1;
    expect_i("hit busy gate",
             ow_player_take_hit(unit, 0, 2, 0, NULL, &g, &ops), 2);
    unit[0x462B] = 0;
    /* mid path: mode 2, no view, quiet fields */
    hud_n = 0;
    memset(unit, 0, sizeof unit);
    *(int32_t *)(unit + 0x1E) = 0x00010000;
    *(int32_t *)(unit + 0x4602) = 0x00010000;
    (void)ow_player_take_hit(unit, 1, 2, 0, NULL, &g, &ops);
    expect_i("hit aa stamp", *(uint16_t *)(unit + 0xAA), 0x258);
    expect_i("hit tail 1754", hud_has_va(0x441754), 1);
    /* the [unit+0x20] word sub zeroes the [1E] high
     * word, so flow reaches the net_game_active tail */
    expect_i("hit net branch", hud_has_va(0x455578), 1);
    expect_i("hit word4610",
             *(uint16_t *)(unit + 0x4610), 0x1F4);
    expect_i("hit shown flag", unit[0x75], 1);

    /* 0x47206E..74 sign-extends the byte at +0x47 on a network death. */
    memset(unit, 0, sizeof unit);
    unit[0x20] = 1;
    unit[0x47] = 0xFF;
    hud_net_active = 1;
    (void)ow_player_take_hit(unit, 1, 2, 0, NULL, &g, &ops);
    hud_net_active = 0;
    expect_i("hit network delay", getw(unit, 0x4610), 10);
    expect_i("hit network signed id", g748510, -1);

    /* Keep the unit alive across all three hits to isolate the hit particle
     * from the other particles emitted on the death path. */
    memset(unit, 0, sizeof unit);
    memset(pool, 0, sizeof pool);
    putw(unit, 0x20, 8);
    expect_i("surviving hit returns remaining health",
             ow_player_take_hit(unit, 1, 2, 0, NULL, &g, &ops), 6);
    expect_i("hit disabled hit particle", pool[0], 0);

    kinds[0x0C * 0x18 + 0x16] = 1;
    kinds[0x0C * 0x18 + 4] = 0x7E;
    (void)ow_player_take_hit(unit, 1, 2, 0, NULL, &g, &ops);
    expect_i("hit hit particle active", pool[0], 1);
    expect_i("hit hit particle kind", pool[8], 0x7E);
    expect_i("hit hit particle size", getw(pool, 4), 0x40);

    (void)ow_player_take_hit(unit, 0x64, 2, 0, NULL, &g, &ops);
    expect_i("hit suppressed hit particle", pool[0x30], 0);
    expect_i("hit all three hits applied", getw(unit, 0x20), 2);

    /* At heading zero, packed (low=0, high=1) is directly behind.
     * The axis case does not depend on the contents of the angle table. */
    view = 0x00010000;
    (void)ow_player_take_hit(unit, 1, 0, 0, &view, &g, &ops);
    expect_i("hit rear direction", getw(unit, 0x278), -0x200);
    expect_i("hit rear leaves first side clear", getw(unit, 0x27A), 0);
    expect_i("hit rear leaves second side clear", getw(unit, 0x27C), 0);

    view = 0x0021;
    (void)ow_player_take_hit(unit, 1, 0, 0, &view, &g, &ops);
    expect_i("hit normalizes view high word in place", view, 0x00010021);
}

static void lead99_cases(void)
{
    static uint8_t recs[0x48E4 * 8];
    int i;
    for (i = 0; i < 8; i++) {
        lead_active[i] = 1;
        lead_score[i] = 10 * i;
    }
    expect_i("leader top", ow_net_leader_4367cc(7, &lead_ops), 1);
    expect_i("leader mid", ow_net_leader_4367cc(3, &lead_ops), 0);
    lead_score[5] = 70;
    expect_i("leader tie", ow_net_leader_4367cc(7, &lead_ops), 2);
    lead_active[7] = 0;
    expect_i("leader inactive", ow_net_leader_4367cc(7, &lead_ops),
             0);
    lead_active[7] = 1;
    lead_active[5] = 0;
    expect_i("leader tie inactive ignored",
             ow_net_leader_4367cc(7, &lead_ops), 1);

    memset(recs, 0, sizeof recs);
    recs[0x10] = 1;
    recs[2 * 0x48E4 + 0x10] = 1;
    recs[7 * 0x48E4 + 0x10] = 1;
    each_calls = 0;
    ow_hud_broadcast_text(0x1234, recs, &lead_ops);
    expect_i("each calls", each_calls, 3);
    expect_i("each rec1", (int32_t)(each_recs[1] - recs),
             2 * 0x48E4);
    expect_i("each rec2", (int32_t)(each_recs[2] - recs),
             7 * 0x48E4);
}

/* batch 122: mission_load_assets + net_player_present_455704 */
static const char *const la_tab_ma[10] = {
    "ma0", "ma1", "ma2", "ma3", "ma4", "ma5", "ma6", "ma7", "ma8", "ma9"
};
static const char *const la_tab_mj[10] = {
    "mj0", "mj1", "mj2", "mj3", "mj4", "mj5", "mj6", "mj7", "mj8", "mj9"
};
static const char *const la_tab_md[10] = {
    "md0", "md1", "md2", "md3", "md4", "md5", "md6", "md7", "md8", "md9"
};
static uint8_t la_world[0xAA4 + 12 * 0x12C];
static uint8_t la_recs[8 * 0x1C];
static uint8_t la_gnet[0x20];
static uint8_t la_slots[8][0x10];
static uint8_t la_netobj[0x30];

static void la_reset(int32_t selector)
{
    memset(la_world, 0, sizeof la_world);
    *(uint32_t *)(la_world + 0x138) = (uint32_t)selector;
    memset(la_recs, 0, sizeof la_recs);
}

static void la_rec(int i, int gender, int cls)
{
    la_recs[i * 0x1C + 5] = (uint8_t)gender;
    la_recs[i * 0x1C + 6] = (uint8_t)cls;
}

static int32_t la_count(void)
{
    return *(int32_t *)(la_world + 0x140);
}

static const char *la_entry(int i)
{
    return (const char *)(la_world + 0xAA4 + i * 0x12C);
}

static void assets122_cases(void)
{
    ow_load_assets_globals g;
    ow_net_fwd_globals net;
    int32_t setup_count = 0;
    int32_t dummy = 0;
    uint8_t clear_flag = 0;
    int i;
    g.table_ma = la_tab_ma;
    g.table_mj = la_tab_mj;
    g.table_md = la_tab_md;
    g.setup_records = la_recs;
    g.setup_count = &setup_count;
    g.clear_class = &clear_flag;
    memset(la_gnet, 0, sizeof la_gnet);
    net.g_net = la_gnet;
    net.net_obj = la_netobj;
    net.dword_71eaa0 = &dummy;
    for (i = 0; i < 8; i++) {
        *(uint8_t **)(la_netobj + 8 + 4 * i) = la_slots[i];
        *(int32_t *)(la_slots[i] + 0xC) = 99;
    }

    /* present check alone */
    *(int32_t *)(la_slots[0] + 0xC) = 1;
    *(int32_t *)(la_slots[1] + 0xC) = 3;
    expect_i("la present 1", ow_net_player_present_455704(1, &net), 1);
    expect_i("la present 3", ow_net_player_present_455704(3, &net), 1);
    expect_i("la present 2", ow_net_player_present_455704(2, &net), 0);
    expect_i("la present -1", ow_net_player_present_455704(-1, &net), 0);
    expect_i("la present 8", ow_net_player_present_455704(8, &net), 0);

    /* solo: visits setup_count+1 records, ma table at selector 2 */
    *(int32_t *)(la_gnet + 0x14) = 0;
    clear_flag = 0;
    setup_count = 1;
    la_reset(2);
    la_rec(0, 1, 2);
    la_rec(1, 0, 0);
    ow_mission_load_assets(la_world, &g, &net);
    expect_i("la solo count", la_count(), 2);
    expect_str("la solo e0", la_entry(0), "ma5.dpc");
    expect_str("la solo e1", la_entry(1), "ma0.dpc");

    /* selector mapping: 0 -> mj, 1 -> md, other -> ma */
    setup_count = 0;
    la_reset(0);
    la_rec(0, 1, 1);
    ow_mission_load_assets(la_world, &g, &net);
    expect_str("la sel0 mj", la_entry(0), "mj3.dpc");
    la_reset(1);
    la_rec(0, 1, 1);
    ow_mission_load_assets(la_world, &g, &net);
    expect_str("la sel1 md", la_entry(0), "md3.dpc");

    /* signed record bytes (sar load): 0xFF gender is -1 */
    la_reset(2);
    la_rec(0, 0xFF, 1);
    ow_mission_load_assets(la_world, &g, &net);
    expect_str("la signed idx", la_entry(0), "ma1.dpc");

    /* clear-class flag zeroes rec[6] before indexing */
    clear_flag = 1;
    la_reset(2);
    la_rec(0, 1, 3);
    ow_mission_load_assets(la_world, &g, &net);
    expect_str("la clear cls", la_entry(0), "ma1.dpc");
    expect_i("la clear byte", la_recs[6], 0);
    clear_flag = 0;
    la_reset(2);
    la_rec(0, 1, 3);
    ow_mission_load_assets(la_world, &g, &net);
    expect_str("la keep cls", la_entry(0), "ma7.dpc");

    /* low byte only gates the net path: 0x100 stays solo */
    *(int32_t *)(la_gnet + 0x14) = 0x100;
    la_reset(2);
    la_rec(0, 0, 2);
    ow_mission_load_assets(la_world, &g, &net);
    expect_str("la al gate solo", la_entry(0), "ma4.dpc");

    /* dedup: exact repeat, case-folded, and the shorter-string
     * prefix quirk all suppress the append */
    *(int32_t *)(la_gnet + 0x14) = 0;
    setup_count = 1;
    la_reset(2);
    la_rec(0, 0, 1);
    la_rec(1, 0, 1);
    ow_mission_load_assets(la_world, &g, &net);
    expect_i("la dedup exact", la_count(), 1);
    setup_count = 0;
    la_reset(2);
    strcpy((char *)la_entry(0), "MA3.DPC");
    *(int32_t *)(la_world + 0x140) = 1;
    la_rec(0, 1, 1);
    ow_mission_load_assets(la_world, &g, &net);
    expect_i("la dedup case", la_count(), 1);
    la_reset(2);
    strcpy((char *)la_entry(0), "ma3");
    *(int32_t *)(la_world + 0x140) = 1;
    la_rec(0, 1, 1);
    ow_mission_load_assets(la_world, &g, &net);
    expect_i("la dedup prefix", la_count(), 1);
    la_reset(2);
    strcpy((char *)la_entry(0), "ma4.dpc");
    *(int32_t *)(la_world + 0x140) = 1;
    la_rec(0, 1, 1);
    ow_mission_load_assets(la_world, &g, &net);
    expect_i("la append after seed", la_count(), 2);
    expect_str("la append e1", la_entry(1), "ma3.dpc");

    /* net: 8 records gated by slot presence (ids 1 and 3) */
    *(int32_t *)(la_gnet + 0x14) = 1;
    la_reset(2);
    for (i = 0; i < 8; i++)
        la_rec(i, 0, i % 5);
    ow_mission_load_assets(la_world, &g, &net);
    expect_i("la net count", la_count(), 2);
    expect_str("la net e0", la_entry(0), "ma2.dpc");
    expect_str("la net e1", la_entry(1), "ma6.dpc");
    *(int32_t *)(la_gnet + 0x14) = 0;
}

/* batch 123: QMIXER snd_load / snd_free / snd_channel_done */
static int qm_enable_calls, qm_free_calls, qm_text_calls;
static int qm_last_calls, qm_done_calls, qm_polar_calls;
static int32_t qm_enable_args[4], qm_free_args[2], qm_done_args[2];
static int32_t qm_polar_seen[3], qm_polar_session;
static int32_t qm_free_ret, qm_last_ret, qm_done_ret;
static const char *qm_text_12 = "same";
static int32_t qm_enable(int32_t s, int32_t c, int32_t a3, int32_t a4)
{
    qm_enable_calls++;
    qm_enable_args[0] = s; qm_enable_args[1] = c;
    qm_enable_args[2] = a3; qm_enable_args[3] = a4;
    return 0;
}
static int32_t qm_free(int32_t s, int32_t w)
{
    qm_free_calls++;
    qm_free_args[0] = s; qm_free_args[1] = w;
    return qm_free_ret;
}
static int32_t qm_text(int32_t err, char *buf, int32_t size)
{
    (void)size;
    qm_text_calls++;
    strcpy(buf, err == 0x12 ? qm_text_12 : "same");
    return 0;
}
static int32_t qm_last(void)
{
    qm_last_calls++;
    return qm_last_ret;
}
static int32_t qm_done(int32_t s, int32_t c)
{
    qm_done_calls++;
    qm_done_args[0] = s; qm_done_args[1] = c;
    return qm_done_ret;
}
static int32_t qm_polar(int32_t s, int32_t c, int32_t a3,
                        const int32_t *pos)
{
    (void)c; (void)a3;
    qm_polar_calls++;
    qm_polar_session = s;
    memcpy(qm_polar_seen, pos, sizeof qm_polar_seen);
    return 0;
}
static int qm_pos_calls, qm_vol_calls, qm_play_calls, qm_flush_calls;
static int32_t qm_vol_args[4], qm_play_args[5], qm_params_seen[9];
static int32_t qm_pos_ret, qm_vol_ret, qm_play_ret, qm_flush_ret;
static int32_t qm_pos_a1, qm_pos_out_b;
static int32_t qm_getpos(int32_t s, int32_t a1, int32_t *out_b,
                         int32_t *out_a, int32_t flag)
{
    (void)s; (void)flag;
    qm_pos_calls++;
    qm_pos_a1 = a1;
    *out_b = qm_pos_out_b;
    *out_a = 0xA0;
    return qm_pos_ret;
}
static int32_t qm_setvol(int32_t s, int32_t c, int32_t a3,
                         int32_t volume)
{
    qm_vol_calls++;
    qm_vol_args[0] = s; qm_vol_args[1] = c;
    qm_vol_args[2] = a3; qm_vol_args[3] = volume;
    return qm_vol_ret;
}
static int32_t qm_playex(int32_t s, int32_t c, int32_t a3,
                         int32_t wave, int32_t a5,
                         const int32_t *params)
{
    qm_play_calls++;
    qm_play_args[0] = s; qm_play_args[1] = c;
    qm_play_args[2] = a3; qm_play_args[3] = wave;
    qm_play_args[4] = a5;
    memcpy(qm_params_seen, params, sizeof qm_params_seen);
    return qm_play_ret;
}
static int32_t qm_flush(int32_t s, int32_t c, int32_t a3)
{
    (void)s; (void)c; (void)a3;
    qm_flush_calls++;
    return qm_flush_ret;
}
static const ow_qmixer_ops qm_ops = {
    qm_enable, qm_free, qm_text, qm_last, qm_done, qm_polar,
    qm_getpos, qm_setvol, qm_playex, qm_flush
};
static int32_t qm_va_stack[5];
static int qm_msg_calls;
static int32_t qm_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4D363C) {
        memcpy(qm_va_stack, a->stack, sizeof qm_va_stack);
        return 0xBEEF;
    }
    if (va == 0x5023B0) {
        qm_msg_calls++;
        expect_i("qm msg id", a->stack[0], 0x11);
        return 0;
    }
    return 0;
}
static const ow_sound_ops qm_vops = { qm_regs };
static uint8_t qm_disabled_b, qm_shown_b;
static int32_t qm_slots[0x32 * 2];
static int32_t qm_session_v, qm_channel_v;
static int32_t qm_volume_v;
static int32_t qm_polar_src[3] = { 11, 22, 33 };
static ow_qmixer_globals qm_g;

static void qm_reset(void)
{
    int i;
    qm_disabled_b = 0;
    qm_shown_b = 0;
    qm_session_v = 0x5E55;
    qm_channel_v = 0xC4;
    qm_enable_calls = qm_free_calls = qm_text_calls = 0;
    qm_last_calls = qm_done_calls = qm_polar_calls = 0;
    qm_msg_calls = 0;
    qm_free_ret = qm_last_ret = qm_done_ret = 0;
    qm_pos_calls = qm_vol_calls = qm_play_calls = qm_flush_calls = 0;
    qm_pos_ret = qm_vol_ret = qm_play_ret = qm_flush_ret = 0;
    qm_pos_out_b = 0;
    qm_volume_v = 201;
    qm_text_12 = "same";
    for (i = 0; i < 0x32; i++) {
        qm_slots[i * 2] = -1;
        qm_slots[i * 2 + 1] = 0;
    }
    qm_g.disabled = &qm_disabled_b;
    qm_g.slots = qm_slots;
    qm_g.session = &qm_session_v;
    qm_g.channel = &qm_channel_v;
    qm_g.polar_pos = qm_polar_src;
    qm_g.error_shown = &qm_shown_b;
    qm_g.volume = &qm_volume_v;
    qm_g.free_callback = (void *)(uintptr_t)0xCA11BACCu;
}

static void snd123_cases(void)
{
    int i;
    /* load gates */
    qm_reset();
    qm_disabled_b = 1;
    expect_i("qm load disabled",
             ow_snd_load_4d2f20(9, "x.wav", 7, &qm_g, &qm_ops,
                                &qm_vops), -1);
    expect_i("qm load disabled calls", qm_enable_calls, 0);
    qm_reset();
    qm_session_v = 0;
    expect_i("qm load no session",
             ow_snd_load_4d2f20(9, "x.wav", 7, &qm_g, &qm_ops,
                                &qm_vops), -1);
    /* load success into first truly-free pair */
    qm_reset();
    qm_slots[0] = 5; qm_slots[1] = 0xAA;      /* occupied */
    qm_slots[3] = 0xBB;                        /* id -1, wave set */
    expect_i("qm load ok",
             ow_snd_load_4d2f20(9, "x.wav", 7, &qm_g, &qm_ops,
                                &qm_vops), 0);
    expect_i("qm load id", qm_slots[4], 7);
    expect_i("qm load wave", qm_slots[5], 0xBEEF);
    expect_i("qm enable s", qm_enable_args[0], 0x5E55);
    expect_i("qm enable c", qm_enable_args[1], 0xC4);
    expect_i("qm enable z", qm_enable_args[2] + qm_enable_args[3], 0);
    expect_i("qm va obj", qm_va_stack[0], 9);
    expect_i("qm va session", qm_va_stack[1], 0x5E55);
    expect_str("qm va path", (const char *)(uintptr_t)qm_va_stack[2],
               "x.wav");
    expect_i("qm va a4", qm_va_stack[3], 0);
    expect_i("qm va a5", qm_va_stack[4], 0x10);
    expect_i("qm polar s", qm_polar_session, 0x5E55);
    expect_i("qm polar 0", qm_polar_seen[0], 11);
    expect_i("qm polar 2", qm_polar_seen[2], 33);
    /* id -1 quirk: pair claimed, then -1 without loading */
    qm_reset();
    expect_i("qm load id -1",
             ow_snd_load_4d2f20(9, "x.wav", -1, &qm_g, &qm_ops,
                                &qm_vops), -1);
    expect_i("qm load id -1 calls", qm_enable_calls, 0);
    expect_i("qm load id -1 slot", qm_slots[0], -1);
    /* full table */
    qm_reset();
    for (i = 0; i < 0x32; i++)
        qm_slots[i * 2] = i;
    expect_i("qm load full",
             ow_snd_load_4d2f20(9, "x.wav", 7, &qm_g, &qm_ops,
                                &qm_vops), -1);
    expect_i("qm load full calls", qm_enable_calls, 0);
    /* free gates leave the pair untouched */
    qm_reset();
    qm_slots[2] = 7; qm_slots[3] = 0xAA;
    qm_disabled_b = 1;
    ow_snd_free_4d31d4(1, &qm_g, &qm_ops, &qm_vops);
    expect_i("qm free disabled keeps", qm_slots[3], 0xAA);
    qm_reset();
    qm_slots[2] = 7;
    ow_snd_free_4d31d4(1, &qm_g, &qm_ops, &qm_vops);
    expect_i("qm free no wave calls", qm_free_calls, 0);
    expect_i("qm free no wave keeps id", qm_slots[2], 7);
    /* free success clears */
    qm_reset();
    qm_slots[2] = 7; qm_slots[3] = 0xAA;
    ow_snd_free_4d31d4(1, &qm_g, &qm_ops, &qm_vops);
    expect_i("qm free arg", qm_free_args[1], 0xAA);
    expect_i("qm free wave cleared", qm_slots[3], 0);
    expect_i("qm free id cleared", qm_slots[2], -1);
    expect_i("qm free no msg", qm_msg_calls, 0);
    /* error 0xB with matching text: message once */
    qm_reset();
    qm_slots[2] = 7; qm_slots[3] = 0xAA;
    qm_free_ret = 0xB;
    qm_last_ret = 0xB;
    ow_snd_free_4d31d4(1, &qm_g, &qm_ops, &qm_vops);
    expect_i("qm free err msg", qm_msg_calls, 1);
    expect_i("qm free err shown", qm_shown_b, 1);
    expect_i("qm free err cleared", qm_slots[3], 0);
    qm_slots[2] = 8; qm_slots[3] = 0xBB;
    ow_snd_free_4d31d4(1, &qm_g, &qm_ops, &qm_vops);
    expect_i("qm free err once", qm_msg_calls, 1);
    /* error 0xB, differing text: no message */
    qm_reset();
    qm_slots[2] = 7; qm_slots[3] = 0xAA;
    qm_free_ret = 0xB;
    qm_last_ret = 0xB;
    qm_text_12 = "diff";
    ow_snd_free_4d31d4(1, &qm_g, &qm_ops, &qm_vops);
    expect_i("qm free diff no msg", qm_msg_calls, 0);
    expect_i("qm free diff cleared", qm_slots[2], -1);
    /* other error: no message */
    qm_reset();
    qm_slots[2] = 7; qm_slots[3] = 0xAA;
    qm_free_ret = 5;
    qm_last_ret = 5;
    ow_snd_free_4d31d4(1, &qm_g, &qm_ops, &qm_vops);
    expect_i("qm free err5 no msg", qm_msg_calls, 0);
    expect_i("qm free err5 cleared", qm_slots[3], 0);
    /* channel done */
    qm_reset();
    qm_disabled_b = 1;
    expect_i("qm done disabled", ow_snd_channel_done_4d32ac(&qm_g,
             &qm_ops), 1);
    expect_i("qm done disabled calls", qm_done_calls, 0);
    qm_reset();
    qm_session_v = 0;
    expect_i("qm done no session", ow_snd_channel_done_4d32ac(&qm_g,
             &qm_ops), 1);
    qm_reset();
    qm_done_ret = 7;
    expect_i("qm done fwd", ow_snd_channel_done_4d32ac(&qm_g,
             &qm_ops), 7);
    expect_i("qm done arg s", qm_done_args[0], 0x5E55);
    expect_i("qm done arg c", qm_done_args[1], 0xC4);
}

/* batch 124: snd_play + free callback + snd_stop */
static void snd124_cases(void)
{
    /* play gates return the incoming object (EAX residue) */
    qm_reset();
    qm_disabled_b = 1;
    expect_i("pl gate ret obj",
             ow_snd_play_4d32e0(0x0B1E, 7, &qm_g, &qm_ops, &qm_vops),
             0x0B1E);
    qm_reset();
    qm_session_v = 0;
    expect_i("pl nosession ret obj",
             ow_snd_play_4d32e0(0x0B1E, 7, &qm_g, &qm_ops, &qm_vops),
             0x0B1E);
    /* waveless match returns the scan index */
    qm_reset();
    qm_slots[2 * 2] = 7;
    expect_i("pl waveless ret idx",
             ow_snd_play_4d32e0(0x0B1E, 7, &qm_g, &qm_ops, &qm_vops),
             2);
    expect_i("pl waveless no vol", qm_vol_calls, 0);
    /* no match: found stays 0, empty pair 0 returns 0 */
    qm_reset();
    expect_i("pl nomatch empty0",
             ow_snd_play_4d32e0(0x0B1E, 7, &qm_g, &qm_ops, &qm_vops),
             0);
    expect_i("pl nomatch no vol", qm_vol_calls, 0);
    /* play success: volume halved, params built, PlayEx args */
    qm_reset();
    qm_slots[1 * 2] = 7; qm_slots[1 * 2 + 1] = 0xAA;
    expect_i("pl ok ret",
             ow_snd_play_4d32e0(0x0B1E, 7, &qm_g, &qm_ops, &qm_vops),
             0);
    expect_i("pl vol half", qm_vol_args[3], 100);
    expect_i("pl play wave", qm_play_args[3], 0xAA);
    expect_i("pl params size", qm_params_seen[0], 0x24);
    expect_i("pl params cb", qm_params_seen[3],
             (int32_t)0xCA11BACC);
    expect_i("pl params idx", qm_params_seen[4], 1);
    expect_i("pl params zero1", qm_params_seen[1], 0);
    expect_i("pl params zero8", qm_params_seen[8], 0);
    /* PlayEx error 5: return is the second error-text result */
    qm_reset();
    qm_slots[1 * 2] = 7; qm_slots[1 * 2 + 1] = 0xAA;
    qm_play_ret = 5;
    qm_last_ret = 5;
    expect_i("pl err5 ret",
             ow_snd_play_4d32e0(0x0B1E, 7, &qm_g, &qm_ops, &qm_vops),
             0);
    expect_i("pl err5 no msg", qm_msg_calls, 0);
    /* SetVolume error does not stop PlayEx */
    qm_reset();
    qm_slots[1 * 2] = 7; qm_slots[1 * 2 + 1] = 0xAA;
    qm_vol_ret = 0xB;
    qm_last_ret = 0xB;
    expect_i("pl volerr still plays",
             ow_snd_play_4d32e0(0x0B1E, 7, &qm_g, &qm_ops, &qm_vops),
             0);
    expect_i("pl volerr played", qm_play_calls, 1);
    expect_i("pl volerr msg", qm_msg_calls, 1);
    /* callback: still playing at target position keeps wave */
    qm_reset();
    qm_slots[3 * 2] = 7; qm_slots[3 * 2 + 1] = 0xAA;
    qm_done_ret = 0;
    qm_pos_out_b = 0x77;
    ow_snd_free_callback_4d2ff8(0xA1, 0x77, 3, &qm_g, &qm_ops,
                                &qm_vops);
    expect_i("cb keep a1", qm_pos_a1, 0xA1);
    expect_i("cb keep no free", qm_free_calls, 0);
    expect_i("cb keep wave", qm_slots[3 * 2 + 1], 0xAA);
    /* callback: position moved past target frees + clears */
    qm_pos_out_b = 0x78;
    ow_snd_free_callback_4d2ff8(0xA1, 0x77, 3, &qm_g, &qm_ops,
                                &qm_vops);
    expect_i("cb passed free", qm_free_calls, 1);
    expect_i("cb passed cleared", qm_slots[3 * 2 + 1], 0);
    expect_i("cb passed id", qm_slots[3 * 2], -1);
    /* callback: channel done frees without a position read */
    qm_reset();
    qm_slots[3 * 2] = 7; qm_slots[3 * 2 + 1] = 0xAA;
    qm_done_ret = 1;
    ow_snd_free_callback_4d2ff8(0xA1, 0x77, 3, &qm_g, &qm_ops,
                                &qm_vops);
    expect_i("cb done no pos", qm_pos_calls, 0);
    expect_i("cb done cleared", qm_slots[3 * 2 + 1], 0);
    /* callback: out-of-range slot ignored (unsigned check) */
    qm_reset();
    qm_slots[0] = 7; qm_slots[1] = 0xAA;
    ow_snd_free_callback_4d2ff8(0, 0, -1, &qm_g, &qm_ops, &qm_vops);
    expect_i("cb neg slot no free", qm_free_calls, 0);
    /* stop: volume 0 then flush, gates first */
    qm_reset();
    ow_snd_stop_4d34f0(&qm_g, &qm_ops, &qm_vops);
    expect_i("st vol zero", qm_vol_args[3], 0);
    expect_i("st flushed", qm_flush_calls, 1);
    qm_reset();
    qm_disabled_b = 1;
    ow_snd_stop_4d34f0(&qm_g, &qm_ops, &qm_vops);
    expect_i("st disabled no vol", qm_vol_calls, 0);
    expect_i("st disabled no flush", qm_flush_calls, 0);
}

/* batch 125: lightning_sweep over a ramp sine table */
static int32_t lt_tab_store[1026];
static int32_t *lt_table;
static int32_t lt_rand_seq[3] = { 10, 20, 30 };
static int lt_rand_pos, lt_rand_calls;
static int32_t lt_regs(uint32_t va, ow_cb_args *a)
{
    (void)a;
    if (va == 0x4C65D9) {
        lt_rand_calls++;
        return lt_rand_seq[lt_rand_pos++ % 3];
    }
    return 0;
}
static const ow_sound_ops lt_vops = { lt_regs };
static uint8_t lt_recs[2 * 0xEC];
static int32_t lt_target[3];

static int32_t *lt_pt(uint8_t *rec, int i)
{
    return (int32_t *)(rec + 4 + i * 0xC);
}

static void lt_setup(int kind, int32_t phase)
{
    int i;
    memset(lt_recs, 0, sizeof lt_recs);
    lt_target[0] = 0; lt_target[1] = 0; lt_target[2] = 0;
    lt_recs[0] = 1;
    *(int32_t *)(lt_recs + 0xD0) = phase;
    lt_recs[0xD8] = (uint8_t)kind;
    *(int32_t *)(lt_recs + 0xDC) = (int32_t)(uintptr_t)lt_target;
    *(int32_t *)(lt_recs + 0xE0) = 160;
    *(int32_t *)(lt_recs + 0xE4) = 320;
    *(int32_t *)(lt_recs + 0xE8) = -160;
    lt_table = lt_tab_store + 1;
    lt_tab_store[0] = -999;
    for (i = 0; i < 1024; i++)
        lt_table[i] = i;
    lt_rand_pos = 0;
    lt_rand_calls = 0;
}

static void lt125_cases(void)
{
    ow_lightning_sweep_globals g;
    lt_setup(0, 0);
    g.sin_table = lt_table;
    /* sine branch: endpoints interpolate exactly */
    ow_lightning_sweep(lt_recs, 2, &g, &lt_vops);
    expect_i("lt phase adv", *(int32_t *)(lt_recs + 0xD0), 0x100);
    expect_i("lt p0 x", lt_pt(lt_recs, 0)[0], 160);
    expect_i("lt p0 z", lt_pt(lt_recs, 0)[2], -160);
    expect_i("lt p16 x", lt_pt(lt_recs, 16)[0], 0);
    expect_i("lt p16 y", lt_pt(lt_recs, 16)[1], 0);
    expect_i("lt p16 z", lt_pt(lt_recs, 16)[2], 0);
    /* tapered sine on z: ramp table value = angle */
    expect_i("lt p1 z", lt_pt(lt_recs, 1)[2], -142);
    expect_i("lt p1 x", lt_pt(lt_recs, 1)[0], 150);
    expect_i("lt p2 z", lt_pt(lt_recs, 2)[2], -116);
    expect_i("lt no rand sine", lt_rand_calls, 0);
    /* inactive second record untouched */
    expect_i("lt rec1 phase", *(int32_t *)(lt_recs + 0xEC + 0xD0),
             0);
    /* phase wrap past 0xFFF */
    lt_setup(0, 0xF50);
    ow_lightning_sweep(lt_recs, 1, &g, &lt_vops);
    expect_i("lt phase wrap", *(int32_t *)(lt_recs + 0xD0), 0x50);
    /* count gate */
    lt_setup(0, 0);
    ow_lightning_sweep(lt_recs, 0, &g, &lt_vops);
    expect_i("lt count0 phase", *(int32_t *)(lt_recs + 0xD0), 0);
    /* jitter branch: dist 440 -> half 13, mid 6 */
    lt_setup(1, 0);
    ow_lightning_sweep(lt_recs, 1, &g, &lt_vops);
    expect_i("lt jit calls", lt_rand_calls, 45);
    expect_i("lt jit p0 x", lt_pt(lt_recs, 0)[0], 160);
    expect_i("lt jit p1 x", lt_pt(lt_recs, 1)[0], 154);
    expect_i("lt jit p1 y", lt_pt(lt_recs, 1)[1], 301);
    expect_i("lt jit p1 z", lt_pt(lt_recs, 1)[2], -152);
    expect_i("lt jit p16 z", lt_pt(lt_recs, 16)[2], 0);
    /* D4 damp flag on the sine branch */
    lt_setup(0, 0);
    lt_recs[0xD4] = 1;
    ow_lightning_sweep(lt_recs, 1, &g, &lt_vops);
    expect_i("lt damp p1 z", lt_pt(lt_recs, 1)[2], -149);
}

/* batch 126: post-load setup over recording VA fakes */
static uint32_t pl_va_log[64];
static int32_t pl_arg_log[64][4];
static int32_t pl_stack4[64];
static int pl_calls;
static int32_t pl_ret_45577c[2];
static int pl_45577c_pos;
static int32_t pl_ret_4557c4;
static int32_t pl_regs(uint32_t va, ow_cb_args *a)
{
    int i = pl_calls++;
    if (i < 64) {
        pl_va_log[i] = va;
        pl_arg_log[i][0] = a->eax;
        pl_arg_log[i][1] = a->edx;
        pl_arg_log[i][2] = a->ebx;
        pl_arg_log[i][3] = a->ecx;
        pl_stack4[i] = a->stack[4];
    }
    if (va == 0x45577C)
        return pl_ret_45577c[pl_45577c_pos++ & 1];
    if (va == 0x4557C4)
        return pl_ret_4557c4;
    return 0;
}
static const ow_sound_ops pl_vops = { pl_regs };
static int pl_str_calls;
static int32_t pl_load_string(void *h, int32_t id, char *buf,
                              int32_t len)
{
    (void)h; (void)buf; (void)len;
    pl_str_calls++;
    expect_i("pl str id", id, 0x772);
    return 3;
}
static int32_t pl_format(const char *f, char *b, int32_t len,
                         const void *args)
{
    (void)f; (void)b; (void)len; (void)args;
    return 3;
}
static const ow_string_load_ops pl_sops = {
    pl_load_string, pl_format
};
static int pl_find(uint32_t va)
{
    int i;
    for (i = 0; i < pl_calls && i < 64; i++)
        if (pl_va_log[i] == va)
            return i;
    return -1;
}

static uint8_t pl_records[8 * 0x48E4];
static int32_t pl_table[0x102];
static int32_t pl_slot_count, pl_player_count, pl_net_flag;
static uint8_t pl_world[0x4300];
static uint8_t pl_fields[0x100];
static float pl_clip;
static uint8_t pl_gnet[0x60];
static uint8_t pl_netobj[0x60];
static int32_t pl_slots[8][4];
static int32_t pl_handle = 0x1234;
static uint8_t pl_byte;
static char pl_strbuf[0x40];
static int32_t pl_tab[1024];
static ow_post_load_globals pl_g;
static ow_net_fwd_globals pl_net;
static int32_t pl_dummy;

static void pl_setup(int active)
{
    int i;
    memset(pl_records, 0, sizeof pl_records);
    memset(pl_table, 0, sizeof pl_table);
    pl_slot_count = 0;
    pl_player_count = 0;
    pl_net_flag = -7;
    memset(pl_world, 0, sizeof pl_world);
    pl_world[0x3BC0] = 10;
    pl_world[0x3BC1] = 20;
    pl_world[0x3BC2] = 30;
    *(int32_t *)(pl_world + 0x3BC4) = 0x1234;
    memset(pl_fields, 0x5A, sizeof pl_fields);
    pl_clip = -1.0f;
    memset(pl_gnet, 0, sizeof pl_gnet);
    *(int32_t *)(pl_gnet + 0x14) = active ? 1 : 0;
    memset(pl_netobj, 0, sizeof pl_netobj);
    memset(pl_slots, 0, sizeof pl_slots);
    for (i = 0; i < 8; i++)
        *(int32_t **)(pl_netobj + 8 + 4 * i) = pl_slots[i];
    *(int32_t *)(pl_netobj + 0x50) = 0x10CA1;
    for (i = 0; i < 1024; i++)
        pl_tab[i] = 0;
    pl_tab[0x3FF] = 4096;
    pl_calls = 0;
    pl_45577c_pos = 0;
    pl_ret_45577c[0] = 3;
    pl_ret_45577c[1] = 9;
    pl_ret_4557c4 = 0;
    pl_str_calls = 0;
    pl_byte = 0xFF;
    pl_g.player_records = pl_records;
    pl_g.slot_table = pl_table;
    pl_g.slot_count = &pl_slot_count;
    pl_g.player_count = &pl_player_count;
    pl_g.net_flag = &pl_net_flag;
    pl_g.world = pl_world;
    pl_g.fields = pl_fields;
    pl_g.clip_range = &pl_clip;
    pl_g.sin_table = pl_tab;
    pl_g.arg_64adc8 = 0xADC8;
    pl_g.arg_64b090 = 0xB090;
    pl_g.byte_657130 = &pl_byte;
    pl_g.string_buf = pl_strbuf;
    pl_g.handle_slot = &pl_handle;
    pl_net.g_net = pl_gnet;
    pl_net.net_obj = pl_netobj;
    pl_net.dword_71eaa0 = &pl_dummy;
}

static void pl_run(void)
{
    static const uint32_t no_ins = 0;
    ow_mission_post_ramps_setup_435668(0xEA, 0xED, 0xEB, 0xEC,
                                       &pl_g, &pl_net,
                                       &pl_vops, &pl_sops,
                                       &no_ins);
}

static void pl126_cases(void)
{
    int k;
    /* records base alone */
    expect_i("pl base self",
             ow_player_records_base_472714(pl_records)
             == pl_records, 1);
    /* solo path */
    pl_setup(0);
    pl_run();
    expect_i("pl solo slot0", pl_table[0],
             (int32_t)(uintptr_t)pl_records);
    expect_i("pl solo slotcount", pl_slot_count, 1);
    expect_i("pl solo players", pl_player_count, 1);
    expect_i("pl solo flag untouched", pl_net_flag, -7);
    expect_i("pl first va", (int32_t)pl_va_log[0], 0x4E6FF0);
    expect_i("pl first edx", pl_arg_log[0][1], 0xED);
    k = pl_find(0x435AF8);
    expect_i("pl solo af8 eax", pl_arg_log[k][0], 0);
    expect_i("pl solo af8 edx stamp", pl_arg_log[k][1], 0);
    k = pl_find(0x46E010);
    expect_i("pl solo e010", k >= 0, 1);
    k = pl_find(0x4E1A98);
    expect_i("pl a98 eax", pl_arg_log[k][0], 0xADC8);
    k = pl_find(0x4E1C1C);
    expect_i("pl c1c eax b0", pl_arg_log[k][0], 10);
    expect_i("pl c1c edx b1", pl_arg_log[k][1], 20);
    expect_i("pl c1c ebx b2", pl_arg_log[k][2], 30);
    k = pl_find(0x438244);
    expect_i("pl 8244 stack4", pl_stack4[k], 0x800);
    expect_i("pl 8244 eax", pl_arg_log[k][0], 0);
    expect_i("pl no 4666f0 solo", pl_find(0x4666F0), -1);
    expect_i("pl str calls", pl_str_calls, 1);
    expect_i("pl byte cleared", pl_byte, 0);
    expect_i("pl field c8 cleared", pl_fields[0xC8], 0);
    expect_i("pl field 38 cleared",
             *(int32_t *)(pl_fields + 0x38), 0);
    expect_i("pl matrix diag", *(int32_t *)(pl_fields + 0),
             4096);
    expect_i("pl clip set", pl_clip == 4660.0f, 1);
    /* solo full: stamp arg is -1, nothing stored */
    pl_setup(0);
    pl_player_count = 8;
    pl_run();
    expect_i("pl full slotcount", pl_slot_count, 0);
    k = pl_find(0x435AF8);
    expect_i("pl full edx", pl_arg_log[k][1], -1);
    /* net path */
    pl_setup(1);
    pl_slots[0][0] = 0x10CA1;
    pl_slots[0][3] = 2;
    pl_slots[1][0] = 0xBEEF;
    pl_slots[1][3] = 3;
    *(int32_t *)(pl_records + 2 * 0x48E4 + 0x36) = 0x12340000;
    *(int32_t *)(pl_records + 3 * 0x48E4 + 0x36) = 0x56780000;
    pl_run();
    expect_i("pl net flag", pl_net_flag, 1);
    expect_i("pl net players", pl_player_count, 8);
    expect_i("pl net slotcount", pl_slot_count, 8);
    expect_i("pl net table3", pl_table[3],
             (int32_t)(uintptr_t)pl_records + 3 * 0x48E4);
    expect_i("pl net stamp5",
             *(int16_t *)(pl_records + 5 * 0x48E4 + 0x38), 5);
    k = pl_find(0x486EFC);
    expect_i("pl net efc", k >= 0, 1);
    expect_i("pl net no f28", pl_find(0x486F28), -1);
    /* loop B's EDX is the high word at record+0x36,
     * which loop A's stamp word at +0x38 just
     * overwrote: the preset 0x1234/0x5678 high words
     * become the stamps 2/3, exactly as in the game */
    k = pl_find(0x435AF8);
    expect_i("pl net af8 eax", pl_arg_log[k][0], 2);
    expect_i("pl net af8 edx stamp", pl_arg_log[k][1], 2);
    k = pl_find(0x435C38);
    expect_i("pl net c38 eax", pl_arg_log[k][0], 3);
    expect_i("pl net c38 edx stamp", pl_arg_log[k][1], 3);
    k = pl_find(0x46E4C0);
    expect_i("pl net e4c0 eax ebx", pl_arg_log[k][0], 2);
    expect_i("pl net 4666f0", pl_find(0x4666F0) >= 0, 1);
    /* net variant: count 0 -> f28 + flag 0; 4557c4 -> e008 */
    pl_setup(1);
    pl_ret_45577c[0] = 0;
    pl_ret_4557c4 = 1;
    pl_run();
    expect_i("pl net0 flag", pl_net_flag, 0);
    expect_i("pl net0 f28", pl_find(0x486F28) >= 0, 1);
    expect_i("pl net0 e008", pl_find(0x46E008) >= 0, 1);
}

/* ---- batch 130: net_build_address over scripted DP fakes ---- */
static void ad_wr32(uint8_t *p, size_t at, uint32_t v)
{
    memcpy(p + at, &v, 4);
}
static uint8_t ad_obj[0x2C00], ad_rec[0x100];
static uint8_t ad_buf[256];
static uint8_t ad_iid[16], ad_el[16], ad_g1[16], ad_g2[16];
static uint8_t ad_gt[16], ad_spm[16], ad_spt[16], ad_sps[16];
static const char ad_empty[] = "MODEMCFG";
static ow_net_addr_globals ad_g;
static int32_t ad_create_hr, ad_qi_hr, ad_cca_hr[2];
static int ad_qi_n, ad_rel_n, ad_cca_n, ad_assign_n, ad_measure_n;
static int ad_alloc_n, ad_lock_n, ad_handle_n, ad_unlock_n;
static int ad_free_n, ad_lock_null;
static void *ad_rel_ptrs[4];
static uint8_t ad_elems[3 * 24];
static int32_t ad_elem_count;
static void *ad_cca_out[2];
static int32_t ad_alloc_flags, ad_alloc_bytes;
#define AD_LOBBY ((void *)(uintptr_t)0x1110)
#define AD_LOBBY2 ((void *)(uintptr_t)0x2220)
#define AD_HANDLE ((void *)(uintptr_t)0x3330)

static int32_t ad_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x51D882) {
        *(void **)(uintptr_t)(uint32_t)a->stack[1] = AD_LOBBY;
        return ad_create_hr;
    }
    return 0;
}
static int32_t ad_qi(void *com, const void *iid, void *out)
{
    (void)com;
    (void)iid;
    ad_qi_n++;
    *(void **)out = AD_LOBBY2;
    return ad_qi_hr;
}
static int32_t ad_release(void *com)
{
    if (ad_rel_n < 4)
        ad_rel_ptrs[ad_rel_n] = com;
    ad_rel_n++;
    return 0;
}
static int32_t ad_cca(void *lobby, const void *elements,
                      int32_t count, void *out, int32_t *size)
{
    int i = ad_cca_n++;
    (void)lobby;
    if (i < 2)
        ad_cca_out[i] = out;
    ad_elem_count = count;
    memcpy(ad_elems, elements, (size_t)count * 24);
    if (i == 0)
        *size = 0x66;
    return ad_cca_hr[i < 2 ? i : 1];
}
static void ad_assign(void *dst, const void *src)
{
    ad_assign_n++;
    strcpy((char *)dst, (const char *)src);
}
static int32_t ad_measure(void *text)
{
    ad_measure_n++;
    return (int32_t)strlen((const char *)text);
}
static void *ad_alloc(int32_t flags, int32_t bytes)
{
    ad_alloc_n++;
    ad_alloc_flags = flags;
    ad_alloc_bytes = bytes;
    return AD_HANDLE;
}
static void *ad_lock(void *handle)
{
    (void)handle;
    ad_lock_n++;
    return ad_lock_null ? NULL : (void *)ad_buf;
}
static void *ad_handle(void *ptr)
{
    (void)ptr;
    ad_handle_n++;
    return AD_HANDLE;
}
static int32_t ad_unlock(void *handle)
{
    (void)handle;
    ad_unlock_n++;
    return 0;
}
static int32_t ad_free(void *handle)
{
    (void)handle;
    ad_free_n++;
    return 0;
}
static const ow_net_addr_ops ad_ops = {
    ad_qi, ad_release, ad_cca, ad_assign, ad_measure,
    ad_alloc, ad_lock, ad_handle, ad_unlock, ad_free, ad_regs
};

static void ad_setup(int32_t kind)
{
    int i;
    memset(ad_obj, 0, sizeof ad_obj);
    memset(ad_rec, 0, sizeof ad_rec);
    for (i = 0; i < 16; i++) {
        ad_iid[i] = (uint8_t)(0xA0 + i);
        ad_el[i] = (uint8_t)(0xB0 + i);
        ad_g1[i] = (uint8_t)(0xC0 + i);
        ad_g2[i] = (uint8_t)(0xD0 + i);
        ad_gt[i] = (uint8_t)(0xE0 + i);
        ad_spm[i] = (uint8_t)(0x30 + i);
        ad_spt[i] = (uint8_t)(0x40 + i);
        ad_sps[i] = (uint8_t)(0x50 + i);
    }
    ad_wr32(ad_rec, 0x94, (uint32_t)kind);
    ad_wr32(ad_rec, 0, 0xDEAD);
    ad_g.lobby2_iid = ad_iid;
    ad_g.elem_guid = ad_el;
    ad_g.modem_guid1 = ad_g1;
    ad_g.modem_guid2 = ad_g2;
    ad_g.tcpip_guid = ad_gt;
    ad_g.sp_modem = ad_spm;
    ad_g.sp_tcpip = ad_spt;
    ad_g.sp_serial = ad_sps;
    ad_g.empty_str = ad_empty;
    ad_create_hr = ad_qi_hr = 0;
    ad_cca_hr[0] = (int32_t)0x8877001E;
    ad_cca_hr[1] = 0;
    ad_qi_n = ad_rel_n = ad_cca_n = ad_assign_n = 0;
    ad_measure_n = ad_alloc_n = ad_lock_n = ad_handle_n = 0;
    ad_unlock_n = ad_free_n = ad_lock_null = 0;
}
static const void *ad_elem_data(int i)
{
    const void *p;
    memcpy(&p, ad_elems + i * 24 + 20, sizeof p);
    return p;
}
static int32_t ad_elem_len(int i)
{
    int32_t v;
    memcpy(&v, ad_elems + i * 24 + 16, 4);
    return v;
}
static int ad_run(void **out_addr, int32_t *out_size)
{
    *out_addr = NULL;
    *out_size = -1;
    return ow_net_build_address(ad_obj, out_addr, out_size,
                                ad_rec, &ad_g, &ad_ops);
}

static void addr130_cases(void)
{
    void *out;
    int32_t sz;
    /* TCP/IP success */
    ad_setup(4);
    strcpy((char *)ad_obj + 0x2B40, "1.2.3.4");
    expect_i("ad tcp ret", ad_run(&out, &sz), 0);
    expect_i("ad tcp out", (int32_t)(uintptr_t)out, (int32_t)(uintptr_t)ad_buf);
    expect_i("ad tcp size", sz, 0x66);
    expect_i("ad tcp count", ad_elem_count, 2);
    expect_i("ad tcp el0 guid",
             memcmp(ad_elems, ad_el, 16), 0);
    expect_i("ad tcp el0 len", ad_elem_len(0), 0x10);
    expect_i("ad tcp el0 data", (int32_t)(uintptr_t)ad_elem_data(0), (int32_t)(uintptr_t)ad_spt);
    expect_i("ad tcp el1 guid",
             memcmp(ad_elems + 24, ad_gt, 16), 0);
    expect_i("ad tcp el1 len", ad_elem_len(1), 8);
    expect_i("ad tcp el1 str",
             strcmp((const char *)ad_elem_data(1), "1.2.3.4"),
             0);
    expect_i("ad tcp cca0 null", ad_cca_out[0] == NULL, 1);
    expect_i("ad tcp cca1 buf", (int32_t)(uintptr_t)ad_cca_out[1], (int32_t)(uintptr_t)ad_buf);
    expect_i("ad tcp rel lobby only", ad_rel_n, 1);
    expect_i("ad tcp rel ptr", (int32_t)(uintptr_t)ad_rel_ptrs[0], (int32_t)(uintptr_t)AD_LOBBY);
    expect_i("ad tcp alloc flags", ad_alloc_flags, 0x42);
    expect_i("ad tcp alloc bytes", ad_alloc_bytes, 0x66);
    expect_i("ad tcp no free", ad_free_n, 0);
    /* modem: three elements, two copied strings */
    ad_setup(1);
    strcpy((char *)ad_obj + 0x2B40, "555-1");
    expect_i("ad mdm ret", ad_run(&out, &sz), 0);
    expect_i("ad mdm count", ad_elem_count, 3);
    expect_i("ad mdm el0 data", (int32_t)(uintptr_t)ad_elem_data(0), (int32_t)(uintptr_t)ad_spm);
    expect_i("ad mdm el1 guid",
             memcmp(ad_elems + 24, ad_g1, 16), 0);
    expect_i("ad mdm el1 len", ad_elem_len(1), 9);
    expect_i("ad mdm el1 str",
             strcmp((const char *)ad_elem_data(1), "MODEMCFG"),
             0);
    expect_i("ad mdm el2 guid",
             memcmp(ad_elems + 48, ad_g2, 16), 0);
    expect_i("ad mdm el2 len", ad_elem_len(2), 6);
    expect_i("ad mdm el2 str",
             strcmp((const char *)ad_elem_data(2), "555-1"), 0);
    /* serial + unknown kinds: single element, no strings */
    ad_setup(2);
    expect_i("ad ser ret", ad_run(&out, &sz), 0);
    expect_i("ad ser count", ad_elem_count, 1);
    expect_i("ad ser data", (int32_t)(uintptr_t)ad_elem_data(0), (int32_t)(uintptr_t)ad_sps);
    expect_i("ad ser no assign", ad_assign_n, 0);
    ad_setup(7);
    expect_i("ad unk ret", ad_run(&out, &sz), 0);
    expect_i("ad unk count", ad_elem_count, 1);
    expect_i("ad unk data", (int32_t)(uintptr_t)ad_elem_data(0),
             (int32_t)0xDEAD);
    /* lobby create fails: cleanup releases the set slot */
    ad_setup(4);
    ad_create_hr = (int32_t)0x80004005;
    expect_i("ad create fail", ad_run(&out, &sz),
             (int32_t)0x80004005);
    expect_i("ad create fail qi", ad_qi_n, 0);
    expect_i("ad create fail rel", ad_rel_n, 1);
    /* QI fails: both slots released in cleanup */
    ad_setup(4);
    ad_qi_hr = (int32_t)0x80004002;
    expect_i("ad qi fail", ad_run(&out, &sz),
             (int32_t)0x80004002);
    expect_i("ad qi fail rel", ad_rel_n, 2);
    /* first CCA other error: no alloc, lobby2 released */
    ad_setup(4);
    ad_cca_hr[0] = (int32_t)0x80070057;
    expect_i("ad cca1 fail", ad_run(&out, &sz),
             (int32_t)0x80070057);
    expect_i("ad cca1 no alloc", ad_alloc_n, 0);
    expect_i("ad cca1 rels", ad_rel_n, 2);
    /* lock NULL: out of memory, no global free */
    ad_setup(4);
    ad_lock_null = 1;
    expect_i("ad oom", ad_run(&out, &sz),
             (int32_t)0x8007000E);
    expect_i("ad oom no free", ad_free_n, 0);
    expect_i("ad oom rels", ad_rel_n, 2);
    /* second CCA fails: buffer freed via handle pair */
    ad_setup(4);
    ad_cca_hr[1] = (int32_t)0x80004005;
    expect_i("ad cca2 fail", ad_run(&out, &sz),
             (int32_t)0x80004005);
    expect_i("ad cca2 handles", ad_handle_n, 2);
    expect_i("ad cca2 unlock", ad_unlock_n, 1);
    expect_i("ad cca2 free", ad_free_n, 1);
    expect_i("ad cca2 rels", ad_rel_n, 2);
}

/* ---- batch 133: net_probe_providers over scripted ord1 ---- */
static uint8_t np_obj[0x20], np_n[3][0x100];
static int np_init_n, np_fmt_n, np_close_n, np_rel_n, np_cr_n;
static int32_t np_cr_hr[3], np_fmt_hr;
#define NP_DP ((void *)(uintptr_t)0xD10)

static int32_t np_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x50C660) {
        np_init_n++;
        return 0;
    }
    if (va == 0x50C6CC) {
        np_fmt_n++;
        np_fmt_hr = a->edx;
        return 0;
    }
    if (va == 0x51D87C) {
        int i = np_cr_n++;
        if (np_cr_hr[i < 3 ? i : 2] == 0)
            *(void **)(uintptr_t)(uint32_t)a->stack[1] = NP_DP;
        return np_cr_hr[i < 3 ? i : 2];
    }
    return 0;
}
static int32_t np_close(void *com)
{
    (void)com;
    np_close_n++;
    return 0;
}
static int32_t np_rel(void *com)
{
    (void)com;
    np_rel_n++;
    return 1;
}
static const ow_net_probe_ops np_ops = {
    np_close, np_rel, np_regs
};

static void np_setup(int32_t n0, int32_t field14)
{
    int i;
    memset(np_obj, 0, sizeof np_obj);
    memset(np_n, 0, sizeof np_n);
    for (i = 0; i < 3; i++) {
        ad_wr32(np_n[i], 0, (uint32_t)(0x600 + i));
        ad_wr32(np_n[i], 0x98,
                (uint32_t)(uintptr_t)(i < 2 ? np_n[i + 1] : NULL));
        ad_wr32(np_n[i], 0x8C, 0xEE);
        np_cr_hr[i] = 0;
    }
    ad_wr32(np_obj, 0, (uint32_t)(uintptr_t)np_n[0]);
    ad_wr32(np_obj, 0x10, (uint32_t)n0);
    ad_wr32(np_obj, 0x14, (uint32_t)field14);
    np_init_n = np_fmt_n = np_close_n = np_rel_n = np_cr_n = 0;
}
static int32_t np_flag(int i)
{
    int32_t v;
    memcpy(&v, np_n[i] + 0x8C, 4);
    return v;
}
static void probe133_cases(void)
{
    void *final_cur;
    /* three nodes: ok, fail, ok */
    np_setup(3, 1);
    np_cr_hr[1] = -5;
    ow_net_probe_providers(np_obj, &np_ops);
    expect_i("np init", np_init_n, 1);
    expect_i("np creates", np_cr_n, 3);
    expect_i("np flag0", np_flag(0), 1);
    expect_i("np flag1", np_flag(1), 0);
    expect_i("np flag2", np_flag(2), 1);
    expect_i("np fmt n", np_fmt_n, 1);
    expect_i("np fmt hr", np_fmt_hr, -5);
    expect_i("np closes", np_close_n, 2);
    expect_i("np rels", np_rel_n, 2);
    memcpy(&final_cur, np_obj + 8, sizeof final_cur);
    expect_i("np final cur null", final_cur == NULL, 1);
    /* field +0x14 zero: init only */
    np_setup(3, 0);
    ow_net_probe_providers(np_obj, &np_ops);
    expect_i("np off init", np_init_n, 1);
    expect_i("np off creates", np_cr_n, 0);
    /* count zero: init only */
    np_setup(0, 1);
    ow_net_probe_providers(np_obj, &np_ops);
    expect_i("np zero creates", np_cr_n, 0);
    /* count bounds the walk before the third node */
    np_setup(2, 1);
    ow_net_probe_providers(np_obj, &np_ops);
    expect_i("np two creates", np_cr_n, 2);
    expect_i("np two flag2 kept", np_flag(2), 0xEE);
}

/* batch 139: mission_run queue + setup over fakes */
static uint8_t lz9_lb[0x40], lz9_q[0x100], lz9_s29[0x20],
    lz9_s76[0x10], lz9_world[0x8010];
static int32_t lz9_frame_ctr, lz9_snd_state, lz9_eaa8,
    lz9_disp_flag, lz9_st638c;
static uint8_t *lz9_eafc_p;
static ow_mission_run_globals LZG;
static void *lz9_handle;
static int lz9_ids[16], lz9_nids, lz9_sprintfs, lz9_exists_r,
    lz9_lb_loads, lz9_dt_call, lz9_dt_script[4];
static const char *lz9_last_fmt;
static int lz9_clock, lz9_rates, lz9_views;

static int32_t lz9_fake_load(void *h, int32_t id, char *buf,
                            int32_t len)
{
    if (id == 0x7938)
        expect_i("lt139 resource handle", h == lz9_handle, 1);
    (void)len;
    if (lz9_nids < 16)
        lz9_ids[lz9_nids++] = id;
    strcpy(buf, "TXT");
    return 3;
}
static int32_t lz9_fake_fmt(const char *f, char *buf,
                           int32_t len, const void *args)
{
    (void)len;
    (void)args;
    strcpy(buf, f);
    return (int32_t)strlen(f);
}
static const ow_string_load_ops lz9_sops = { lz9_fake_load,
                                            lz9_fake_fmt };

static int32_t lz9_regs(uint32_t va, ow_cb_args *a)
{
    static uint8_t players[8 * 0x48E4];
    if (va == 0x435AF0u)
        return 3;
    if (va == 0x46E714u || va == 0x47271Cu || va == 0x474CC0u)
        expect_i("lt139 local player", a->eax, 3);
    if (va == 0x474CC0u) {
        lz9_views++;
        expect_i("lt139 view output", a->edx != 0, 1);
    }
    if (va == 0x4CC318u)
        return 100 + 25 * lz9_clock++;
    if (va == 0x4CC5DCu) {
        lz9_rates++;
        expect_i("lt139 elapsed", a->eax, 25 * lz9_rates);
        return lz9_rates == 1 ? 2 : 0;
    }
    if (va == 0x472714u)
        return (int32_t)(uintptr_t)players;
    if (va == 0x4F31A8u) {
        expect_i("lt139 frame table", a->eax, (int32_t)(uintptr_t)lz9_world);
        expect_i("lt139 frame count", a->edx, 0x1000);
    }
    if (va == 0x455578u)
        return 0; /* single player */
    if (va == 0x4EE38Au) {
        lz9_sprintfs++;
        lz9_last_fmt = (const char *)(uintptr_t)a->stack[1];
        strcpy((char *)(uintptr_t)a->stack[0], "PATH");
        return 4;
    }
    if (va == 0x4CE674u)
        return lz9_exists_r;
    if (va == 0x44B9FCu)
        lz9_lb_loads++;
    if (va == 0x4CC53Cu) {
        int32_t v = lz9_dt_call < 4
            ? lz9_dt_script[lz9_dt_call] : 0;
        lz9_dt_call++;
        return v;
    }
    if (va == 0x4E72C8u)
        return 640;
    if (va == 0x4E72D4u)
        return 480;
    if (va == 0x4F8B58u)
        return 1;
    return 0;
}
static int32_t lz9_s6(uint32_t va, int32_t eax_val,
                     const int32_t vals[6])
{
    (void)va;
    (void)eax_val;
    (void)vals;
    return 0;
}
static int32_t lz9_tick(void) { return 0; }
static const ow_mission_run_ops lz9_ops = { lz9_regs, lz9_s6,
                                         lz9_tick };

static void lz9_wr32(uint8_t *p, size_t at, uint32_t v)
{
    memcpy(p + at, &v, 4);
}
static uint32_t lz9_rd32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}

static void lz9_reset(void)
{
    int i;
    memset(lz9_lb, 0, sizeof lz9_lb);
    memset(lz9_q, 0, sizeof lz9_q);
    memset(lz9_s29, 0, sizeof lz9_s29);
    memset(lz9_s76, 0, sizeof lz9_s76);
    memset(lz9_world, 0, sizeof lz9_world);
    memset(lz9_dt_script, 0, sizeof lz9_dt_script);
    lz9_frame_ctr = lz9_snd_state = lz9_eaa8 = 0;
    lz9_disp_flag = lz9_st638c = 0;
    lz9_eafc_p = lz9_lb;
    lz9_nids = lz9_sprintfs = lz9_lb_loads = lz9_dt_call = 0;
    lz9_exists_r = 0;
    lz9_clock = lz9_rates = lz9_views = 0;
    lz9_last_fmt = NULL;
    LZG.lb = lz9_lb;
    LZG.queue = lz9_q;
    LZG.st29 = lz9_s29;
    LZG.st76 = lz9_s76;
    LZG.frame_ctr = &lz9_frame_ctr;
    lz9_handle = (void *)(uintptr_t)0x1111;
    LZG.string_handle_slot = &lz9_handle;
    LZG.fmt_misn = "MISN";
    LZG.fmt_undef = "UNDEF";
    LZG.mission_name = "NAME";
    LZG.blank = " ";
    LZG.sound_state = &lz9_snd_state;
    LZG.net_obj = 0x2222;
    LZG.net_eaa8 = &lz9_eaa8;
    LZG.net_eafc = &lz9_eafc_p;
    LZG.world_748534 = lz9_world;
    LZG.world_758554 = lz9_world;
    LZG.world_657714 = 0x3333;
    LZG.display_flag = &lz9_disp_flag;
    LZG.display_dev = 0x4444;
    LZG.joy_obj = 0x5555;
    LZG.state_135638c = &lz9_st638c;
    LZG.chat_prompt = "PROMPT";
    LZG.chat_clear = "CLEAR";
    for (i = 0; i < 18; i++)
        LZG.snd[i] = "SND";
}

static void run139_cases(void)
{
    /* queue entry already expired: fires on frame 1 */
    lz9_reset();
    lz9_wr32(lz9_q, 0x30, 1);
    lz9_wr32(lz9_q, 0x10, 0);
    lz9_q[0x14] = 0x2A;
    expect_i("lt139 fire ret",
             ow_mission_run(&LZG, &lz9_ops, &lz9_sops),
             0x2A);
    expect_i("lt139 hdr id0", lz9_ids[0], 0x7938);
    expect_i("lt139 hdr id1", lz9_ids[1], 0x75C);
    expect_i("lt139 hdr id4", lz9_ids[4], 0x75F);
    expect_i("lt139 sprintfs", lz9_sprintfs, 2);
    expect_i("lt139 undef used",
             lz9_last_fmt == LZG.fmt_undef, 1);
    expect_i("lt139 lb load", lz9_lb_loads, 1);
    expect_i("lt139 queue left",
             (int32_t)lz9_rd32(lz9_q, 0x30), 0);

    /* two entries: first expires, second shifts down */
    lz9_reset();
    lz9_dt_script[0] = 10;
    lz9_wr32(lz9_q, 0x30, 2);
    lz9_wr32(lz9_q, 0x10, 5);
    lz9_q[0x14] = 7;
    lz9_wr32(lz9_q, 0x18, 100);
    lz9_q[0x1C] = 9;
    expect_i("lt139 shift ret",
             ow_mission_run(&LZG, &lz9_ops, &lz9_sops),
             7);
    expect_i("lt139 shift left",
             (int32_t)lz9_rd32(lz9_q, 0x30), 1);
    expect_i("lt139 shift timer",
             (int32_t)lz9_rd32(lz9_q, 0x10), 100);
    expect_i("lt139 shift byte", lz9_q[0x14], 9);

    /* Leave one frame between setup and the queue exit. */
    lz9_reset();
    lz9_dt_script[1] = lz9_dt_script[2] = lz9_dt_script[3] = 10;
    lz9_wr32(lz9_q, 0x30, 1);
    lz9_wr32(lz9_q, 0x10, 5);
    lz9_q[0x14] = 12;
    lz9_wr32(lz9_world, 0x8004, 0xA55A);
    lz9_wr32(lz9_s29, 4, 1);
    expect_i("lt139 delayed exit",
             ow_mission_run(&LZG, &lz9_ops, &lz9_sops), 12);
    expect_i("lt139 frame reset", (int32_t)lz9_rd32(lz9_world, 0x8008), 0xA55A);
    expect_i("lt139 frame pacing", lz9_rates, 2);
    expect_i("lt139 view count", lz9_views, 1);
}

/* ---- batch 141: mission_loading_screen over fakes ---- */
static int32_t ls1_state_slot, ls1_disp_slot, ls1_imm, ls1_sword,
    ls1_szero, ls1_fonts[3], ls1_qmfx, ls1_avail, ls1_logo_done,
    ls1_inited, ls1_eaa8;
static uint8_t ls1_cd, ls1_fn, ls1_fg, ls1_randb, ls1_fb0;
static uint8_t ls1_world[0x3C00], ls1_wstruct[16], ls1_tpl1[300],
    ls1_tpl2[300], ls1_pcxobj[0x40];
static char ls1_mname[300], ls1_rpc[300], ls1_gpc[300], ls1_named[64];
static uint8_t *ls1_gworld;
static ow_loading_globals LSG;
static uint32_t ls1_calls[512];
static int ls1_ncalls, ls1_ids[32], ls1_nids;
static int32_t ls1_ddraw_seq[4], ls1_ddraw_i, ls1_mode_r, ls1_cf_r,
    ls1_avail_r, ls1_play_r, ls1_net_r, ls1_seed_seen, ls1_imm_arg;
static int ls1_enum_n, ls1_enum_hit, ls1_font_n, ls1_del_n, ls1_del_last,
    ls1_rel_n, ls1_play_n, ls1_wait_n, ls1_loop_n;
static int32_t ls1_font_args[3][4], ls1_play_ebx[2], ls1_wait_a,
    ls1_wait_b, ls1_room_sess, ls1_loop_last;
static char ls1_font_face[3][32], ls1_enum_face[6][32];
static float ls1_frange, ls1_ffx, ls1_ffy, ls1_ffz;
static const char *ls1_src;
static void *ls1_handle;
static uint32_t ls1_mouse[0x280 / 4];
static uint32_t ls1_buttons;
static int32_t ls1_file_buffer, ls1_file_size;

static void ls1_log(uint32_t va)
{
    if (ls1_ncalls < 512)
        ls1_calls[ls1_ncalls++] = va;
}
static int ls1_count(uint32_t va)
{
    int i, n = 0;
    for (i = 0; i < ls1_ncalls; i++)
        if (ls1_calls[i] == va)
            n++;
    return n;
}
static int32_t ls1_call_regs(uint32_t va, ow_cb_args *a)
{
    ls1_log(va);
    if (va == 0x4EE4ACu)
        return ls1_ddraw_seq[ls1_ddraw_i < 4 ? ls1_ddraw_i++ : 3];
    if (va == 0x4EED54u)
        return ls1_mode_r;
    if (va == 0x4D99A0u)
        return 0x111;
    if (va == 0x47AE18u)
        return 0x222;
    if (va == 0x4AE6B4u)
        ls1_handle = (void *)(uintptr_t)0x1111;
    if (va == 0x47AE10u)
        return 0x12340000;
    if (va == 0x4CE038u) {
        ls1_file_buffer = a->eax;
        ls1_file_size = a->edx;
    }
    if (va == 0x4CF968u)
        return ls1_cf_r;
    if (va == 0x4CC318u)
        return 777;
    if (va == 0x4C65FDu)
        ls1_seed_seen = a->eax;
    if (va == 0x4F3EA0u)
        return (int32_t)(uintptr_t)ls1_pcxobj;
    if (va == 0x4DA52Cu)
        return ls1_avail_r;
    if (va == 0x4C65D9u)
        return 5;
    if (va == 0x455578u)
        return ls1_net_r;
    if (va == 0x4B63B4u)
        strcpy(ls1_named, (const char *)(uintptr_t)a->edx);
    if (va == 0x4B678Cu) {
        ls1_loop_n++;
        ls1_loop_last = a->edx;
    }
    return 0;
}
static void ls1_call0(uint32_t va)
{
    ls1_log(va);
}
static uint8_t *ls1_world_get(void)
{
    return ls1_world;
}
static int32_t ls1_imm_fn(int32_t hwnd)
{
    ls1_imm_arg = hwnd;
    return 0x333;
}
static int32_t ls1_get_dc(void)
{
    return 99;
}
static void ls1_enum(int32_t hdc, const char *face, int32_t *found)
{
    (void)hdc;
    if (ls1_enum_n < 6)
        strcpy(ls1_enum_face[ls1_enum_n], face);
    if (ls1_enum_n == ls1_enum_hit)
        *found = 1;
    ls1_enum_n++;
}
static void ls1_rel_dc(int32_t hdc)
{
    (void)hdc;
    ls1_rel_n++;
}
static int32_t ls1_create_font(int32_t h, int32_t w, int32_t wt,
                               int32_t cs, const char *face)
{
    int i = ls1_font_n < 3 ? ls1_font_n : 2;
    ls1_font_args[i][0] = h;
    ls1_font_args[i][1] = w;
    ls1_font_args[i][2] = wt;
    ls1_font_args[i][3] = cs;
    strcpy(ls1_font_face[i], face);
    return 1000 + ls1_font_n++;
}
static void ls1_del_obj(int32_t o)
{
    ls1_del_n++;
    ls1_del_last = o;
}
static void ls1_room(int32_t s)
{
    ls1_room_sess = s;
}
static int32_t ls1_play(uint8_t *cfg, int32_t ebx)
{
    if (ls1_play_n < 2)
        ls1_play_ebx[ls1_play_n] = ebx;
    ls1_play_n++;
    (void)cfg;
    return ls1_play_r;
}
static void ls1_wait(int32_t a, int32_t b)
{
    ls1_wait_n++;
    ls1_wait_a = a;
    ls1_wait_b = b;
}
static void ls1_fog_range(float r)
{
    ls1_frange = r;
}
static void ls1_fog_factors(float x, float y, float z)
{
    ls1_ffx = x;
    ls1_ffy = y;
    ls1_ffz = z;
}
static const ow_loading_ops ls1_ops = {
    ls1_call_regs, ls1_call0, ls1_world_get, ls1_imm_fn, ls1_get_dc,
    ls1_enum, ls1_rel_dc, ls1_create_font, ls1_del_obj, ls1_room,
    ls1_play, ls1_wait, ls1_fog_range, ls1_fog_factors
};

static int32_t ls1_str_load(void *h, int32_t id, char *buf,
                            int32_t len)
{
    const char *s = "?";
    if (id == 0x7942)
        expect_i("ls1 resource handle", h == ls1_handle, 1);
    (void)len;
    if (ls1_nids < 32)
        ls1_ids[ls1_nids++] = id;
    switch (id) {
    case 0x7942: s = "2"; break;
    case 0xA3: s = "MyFace"; break;
    case 0x7943: s = "AltFace"; break;
    case 0xA4: s = "10"; break;
    case 0xA7: s = "20"; break;
    case 0xAC: s = "700"; break;
    case 0xA5: s = "11"; break;
    case 0xA8: s = "21"; break;
    case 0xAD: s = "701"; break;
    case 0xA6: s = "12"; break;
    case 0xA9: s = "22"; break;
    case 0xAE: s = "702"; break;
    default: break;
    }
    strcpy(buf, s);
    return (int32_t)strlen(s);
}
static int32_t ls1_str_fmt(const char *f, char *buf, int32_t len,
                           const void *args)
{
    (void)len;
    (void)args;
    strcpy(buf, f);
    return (int32_t)strlen(f);
}
static const ow_string_load_ops ls1_sops = { ls1_str_load,
                                             ls1_str_fmt };

static void ls1_wr32(uint8_t *p, size_t at, uint32_t v)
{
    memcpy(p + at, &v, 4);
}
static int32_t ls1_fbits(float f)
{
    int32_t v;
    memcpy(&v, &f, 4);
    return v;
}

static void ls1_reset(void)
{
    memset(ls1_world, 0, sizeof ls1_world);
    memset(ls1_pcxobj, 0, sizeof ls1_pcxobj);
    memset(ls1_ddraw_seq, 0, sizeof ls1_ddraw_seq);
    strcpy((char *)ls1_tpl1, "movies\\msopen.avi");
    strcpy((char *)ls1_tpl2, "movies\\title.avi");
    ls1_state_slot = ls1_disp_slot = ls1_imm = ls1_sword = 0;
    ls1_szero = 5;
    ls1_fonts[0] = ls1_fonts[1] = ls1_fonts[2] = 0;
    ls1_qmfx = 0x606;
    ls1_avail = ls1_logo_done = ls1_inited = ls1_eaa8 = 0;
    ls1_cd = ls1_fn = ls1_fg = ls1_randb = ls1_fb0 = 0;
    ls1_mname[0] = ls1_rpc[0] = ls1_gpc[0] = ls1_named[0] = 0;
    ls1_gworld = NULL;
    ls1_ncalls = ls1_nids = 0;
    ls1_ddraw_i = 0;
    ls1_mode_r = ls1_cf_r = ls1_avail_r = ls1_play_r = ls1_net_r = 0;
    ls1_seed_seen = ls1_imm_arg = 0;
    ls1_enum_n = ls1_font_n = ls1_del_n = ls1_rel_n = 0;
    ls1_play_n = ls1_wait_n = ls1_loop_n = 0;
    ls1_enum_hit = 0;
    ls1_src = "";
    LSG.state_slot = &ls1_state_slot;
    LSG.state_obj = 0xA8;
    LSG.state_aux = 0xAC;
    LSG.mml_obj = 0x1001;
    LSG.cmp_obj = 0x1002;
    LSG.display_slot = &ls1_disp_slot;
    LSG.display_obj = 0x1390;
    LSG.display_dev = 0x3B38;
    LSG.imm_ctx = &ls1_imm;
    memset(ls1_mouse, 0, sizeof ls1_mouse);
    ls1_mouse[0] = 0x1234;
    ls1_mouse[1] = 0x5678;
    ls1_buttons = 0;
    LSG.mouse = ls1_mouse;
    LSG.mouse_buttons = &ls1_buttons;
    LSG.cd_flag = &ls1_cd;
    LSG.gry_name = "GRY\\OC.GRY";
    LSG.sound_word = &ls1_sword;
    LSG.sound_zero = &ls1_szero;
    LSG.fonts = ls1_fonts;
    ls1_handle = NULL;
    LSG.string_handle_slot = &ls1_handle;
    LSG.qmfx_slot = &ls1_qmfx;
    LSG.name_src = ls1_src;
    LSG.name_cmp = "";
    LSG.flag_n = &ls1_fn;
    LSG.flag_g = &ls1_fg;
    LSG.net_obj = 0xBED4;
    LSG.movie_avail = &ls1_avail;
    LSG.movie1_tpl = ls1_tpl1;
    LSG.movie2_tpl = ls1_tpl2;
    LSG.pcx_vtbl = 0x6778;
    LSG.logo_pcx = "SHELLDB\\OUTLOGO.pcx";
    LSG.logo_done = &ls1_logo_done;
    LSG.mission_name = ls1_mname;
    LSG.rand_byte = &ls1_randb;
    LSG.startup_ptr = (const void *)(uintptr_t)0x425C;
    LSG.setup_obj = 0x45C8;
    LSG.world_struct = ls1_wstruct;
    LSG.g_world = &ls1_gworld;
    LSG.rpc_path = ls1_rpc;
    LSG.gpc_path = ls1_gpc;
    LSG.byte_f8c2d0 = &ls1_fb0;
    LSG.inited = &ls1_inited;
    LSG.net_eaa8 = &ls1_eaa8;
    LSG.screen_obj = 0x4C18;
}

static void loadscr141_cases(void)
{
    char *argv1[1] = { "x" };
    /* display bring-up fails: error returned, nothing else runs */
    ls1_reset();
    ls1_ddraw_seq[0] = 9;
    expect_i("ls1 err ret",
             ow_mission_loading_screen(1, argv1, &LSG, &ls1_ops,
                                       &ls1_sops), 9);
    expect_i("ls1 err state", ls1_state_slot, 0xA8);
    expect_i("ls1 err disp", ls1_disp_slot, 0x1390);
    expect_i("ls1 err no fonts", ls1_font_n, 0);
    expect_i("ls1 err calls", ls1_ncalls, 3);
    expect_i("ls1 before input init", ls1_mouse[1], 0x5678);

    /* logo path, -G suppresses the movies, font found at once */
    {
        char *argv3[3] = { "x", "-G", "foo" };
        ls1_reset();
        ls1_avail_r = 1;
        ls1_cf_r = 1;
        expect_i("ls1 logo ret",
                 ow_mission_loading_screen(3, argv3, &LSG, &ls1_ops,
                                           &ls1_sops), 0);
        expect_i("ls1 failed mouse root", ls1_mouse[0], 0);
        expect_i("ls1 failed mouse device", ls1_mouse[1], 0);
        expect_i("ls1 logo flag g", ls1_fg, 1);
        expect_i("ls1 logo flag n", ls1_fn, 0);
        expect_i("ls1 logo no play", ls1_play_n, 0);
        expect_i("ls1 logo wait", ls1_wait_n, 1);
        expect_i("ls1 logo wait b", ls1_wait_b, 0x40000000);
        expect_i("ls1 logo done", ls1_logo_done, 1);
        expect_i("ls1 logo sword", ls1_sword, 0x7B);
        expect_i("ls1 logo szero", ls1_szero, 0);
        expect_i("ls1 logo cd", ls1_cd, 1);
        expect_i("ls1 logo imm", ls1_imm, 0x333);
        expect_i("ls1 logo imm arg", ls1_imm_arg, 0x111);
        expect_i("ls1 logo seed", ls1_seed_seen, 777);
        expect_i("ls1 logo room", ls1_room_sess, 0x606);
        expect_i("ls1 logo fonts", ls1_font_n, 3);
        expect_i("ls1 logo f0 h", ls1_font_args[0][0], 10);
        expect_i("ls1 logo f0 w", ls1_font_args[0][1], 20);
        expect_i("ls1 logo f0 wt", ls1_font_args[0][2], 700);
        expect_i("ls1 logo f0 cs", ls1_font_args[0][3], 2);
        expect_i("ls1 logo f1 h", ls1_font_args[1][0], 11);
        expect_i("ls1 logo f2 wt", ls1_font_args[2][2], 702);
        expect_i("ls1 logo face",
                 strcmp(ls1_font_face[0], "MyFace") == 0, 1);
        expect_i("ls1 logo enums", ls1_enum_n, 1);
        expect_i("ls1 logo rel dc", ls1_rel_n, 1);
        expect_i("ls1 logo handles", ls1_fonts[2], 1002);
        expect_i("ls1 logo pcx vtbl",
                 (int32_t)lz9_rd32(ls1_pcxobj, 0x34), 0x6778);
        expect_i("ls1 logo pcx load", ls1_count(0x4F3EE0u), 1);
        expect_i("ls1 logo no mission", (int32_t)strlen(ls1_mname), 0);
    }

    /* logo path with both movies; Verdana fallback wins */
    ls1_reset();
    ls1_avail_r = 1;
    ls1_play_r = 1;
    ls1_enum_hit = 2;
    ls1_buttons = 3;
    expect_i("ls1 mov ret",
             ow_mission_loading_screen(1, argv1, &LSG, &ls1_ops,
                                       &ls1_sops), 0);
    expect_i("ls1 keep root with buttons", ls1_mouse[0], 0x1234);
    expect_i("ls1 keep device with buttons", ls1_mouse[1], 0x5678);
    expect_i("ls1 mov plays", ls1_play_n, 2);
    expect_i("ls1 mov ebx0", ls1_play_ebx[0], 0);
    expect_i("ls1 mov ebx1", ls1_play_ebx[1], 0x2C);
    expect_i("ls1 mov avail", ls1_avail, 1);
    expect_i("ls1 mov enums", ls1_enum_n, 3);
    expect_i("ls1 mov face2",
             strcmp(ls1_enum_face[2], "Verdana") == 0, 1);
    expect_i("ls1 mov face used",
             strcmp(ls1_font_face[0], "Verdana") == 0, 1);
    expect_i("ls1 mov id alt", ls1_ids[5], 0x7943);
    expect_i("ls1 mov logo still", ls1_logo_done, 1);
    expect_i("ls1 mov check fn", ls1_count(0x4D0488u), 2);

    /* direct mission load with oasis remap and fog clamps */
    ls1_reset();
    /* A successful device can report zero buttons. */
    ls1_mouse[0x27C / 4] = 1;
    LSG.name_src = "oasis01";
    strcpy((char *)ls1_world, "oasis05");
    ls1_world[0x3BAA] = 1;
    ls1_world[0x3BAB] = 10;
    ls1_world[0x3BAC] = 20;
    ls1_world[0x3BAD] = 30;
    ls1_wr32(ls1_world, 0x3BB0, 500);
    ls1_wr32(ls1_world, 0x3BB4, 0x40000000); /* 2.0f, clamps */
    ls1_wr32(ls1_world, 0x3BB8, 0x3F000000); /* 0.5f */
    ls1_wr32(ls1_world, 0x3BBC, 0x3E800000); /* 0.25f */
    ls1_world[0x30B4] = 0x5A;
    ls1_file_buffer = ls1_file_size = 0;
    ls1_wr32(ls1_world, 0x3BD4, 0x00020001);
    expect_i("ls1 mis ret",
             ow_mission_loading_screen(1, argv1, &LSG, &ls1_ops,
                                       &ls1_sops), 0);
    expect_i("ls1 mis name", strcmp(ls1_mname, "oasis01") == 0, 1);
    expect_i("ls1 file buffer pointer", ls1_file_buffer, 0x12340000);
    expect_i("ls1 file buffer size", ls1_file_size, 0x222);
    expect_i("ls1 mis rand", ls1_randb, 1);
    expect_i("ls1 mis clamp",
             (int32_t)lz9_rd32(ls1_world, 0x3BB4), 0x3F800000);
    expect_i("ls1 mis range", ls1_fbits(ls1_frange),
             ls1_fbits(500.0f));
    expect_i("ls1 mis fx", ls1_fbits(ls1_ffx), ls1_fbits(4.0f));
    expect_i("ls1 mis fy", ls1_fbits(ls1_ffy), ls1_fbits(0.5f));
    expect_i("ls1 mis fz", ls1_fbits(ls1_ffz), ls1_fbits(0.25f));
    expect_i("ls1 mis rpc",
             strcmp(ls1_rpc, "STRUCTS\\oasis05.RPC") == 0, 1);
    expect_i("ls1 mis gpc",
             strcmp(ls1_gpc, "STRUCTS\\oasis05.GPC") == 0, 1);
    expect_i("ls1 mis remap", strcmp(ls1_named, "oasis04") == 0, 1);
    expect_i("ls1 mis f8c2d0", ls1_fb0, 0x5A);
    expect_i("ls1 mis gworld", ls1_gworld == ls1_wstruct, 1);
    expect_i("ls1 mis inited", ls1_inited, 1);
    expect_i("ls1 mis loop n", ls1_loop_n, 29);
    expect_i("ls1 valid mouse root", ls1_mouse[0], 0x1234);
    expect_i("ls1 valid mouse device", ls1_mouse[1], 0x5678);
    expect_i("ls1 mis loop last", ls1_loop_last, 28);
    expect_i("ls1 mis fonts gone", ls1_fonts[0], 0);
    expect_i("ls1 mis dels", ls1_del_n, 3);
    expect_i("ls1 mis run call", ls1_count(0x47916Cu), 1);
    expect_i("ls1 mis no logo", ls1_logo_done, 0);

    /* /n switch suppresses movies; bare g does not set flags */
    {
        char *argv4[4] = { "x", "/n", "-x", "g" };
        ls1_reset();
        ls1_avail_r = 1;
        ls1_mouse[0x278 / 4] = 1;
        expect_i("ls1 sw ret",
                 ow_mission_loading_screen(4, argv4, &LSG, &ls1_ops,
                                           &ls1_sops), 0);
        expect_i("ls1 keep acquired root", ls1_mouse[0], 0x1234);
        expect_i("ls1 keep acquired device", ls1_mouse[1], 0x5678);
        expect_i("ls1 sw n", ls1_fn, 1);
        expect_i("ls1 sw g", ls1_fg, 0);
        expect_i("ls1 sw no play", ls1_play_n, 0);
    }
}

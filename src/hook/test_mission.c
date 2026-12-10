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
int main(int argc, char **argv)
{
    uint8_t *slot = NULL;
    int32_t size = -9;
    char dst[256];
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
static int32_t ms_text(void) { ms_tok("text;"); return 0xAB; }
static const ow_mission_start_ops ms_ops = {
    ms_call0, ms_regs, ms_net, ms_alloc, ms_read, ms_ent, ms_free,
    ms_foge, ms_fogc, ms_fogr, ms_fogf, ms_assets, ms_units, ms_ramps,
    ms_text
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
        "r:4b34e4,111,-5,300,0;r:4b63b4,111,oasis04;text;c0:4d3f64;"
        "c0:46d6b8;r:4ee4ac,333,0,300,16;r:4efabc,333,0,480,0;"
        "r:4eed54,333,640,480,16;r:4b3544,111,0,26,0;"
        "r:4b679c,111,1,26,0;r:4b34e4,111,1,26,0;r:4f70d8,222,1,0,0;"
        "r:4da91c,444,0,0,0;");
    expect_i("mstart suffix world ptr", ms_gworld == ms_wstruct, 1);
    expect_str("mstart rpc path", ms_rpc, "STRUCTS\\oasis05.RPC");
    expect_str("mstart gpc path", ms_gpc, "STRUCTS\\oasis05.GPC");
    expect_i("mstart float clamped", (int32_t)get32(ms_world, 0x3BB8),
             0x3F800000);
    expect_i("mstart setup text byte", ms_setup_buf[0x5D], 0xAB);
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
        break;
    case 0x4E1444:
        ms_tok("r:%x,s%d;", (unsigned)va, (int)a->stack[2]);
        break;
    case 0x4CD2DC:
    case 0x4CD344:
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
    ul_call0, ul_regs_op, ul_probe, ul_read, ul_tpc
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
        "r:47adc0,100,4096;c0:4f31e8;r:4e1444,s1065353216;"
        "r:4e13a0,0;r:4209a0,55;"
        "probe:STRUCTS\\mod1.tpc;read:STRUCTS\\mod1.tpc;tpc:1;"
        "probe:STRUCTS\\mod1.dpc;read:STRUCTS\\mod1.dpc;"
        "mdl:100,55,100;"
        "r:4cd2dc,0;r:4cd344,0;r:4ce044,0;"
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
    if (va == 0x452CAC)
        return uc_member_seq++;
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
static void uc_vcall(const uint8_t *live, int32_t parent)
{
    char t[64];
    sprintf(t, "vc:%d,%d;",
            (int)((live - uc_live) / 0xE8), (int)parent);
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
               "c:4c5db0,P,P;vc:0,0;c:453608,24,0;c:453608,-1,1;"
               "vc:1,0;c:453608,24,0;c:453608,-1,1;");
    /* full table refuses */
    uc_count = 0x40;
    expect_i("uc full",
             ow_unit_create(5, 2, 0, 0x123, 1, 2, pos, ang, 9,
                            &UCG, &uc_ops),
             -1);
    /* marine through the player path: class 20 + F2E0 calls */
    logbuf[0] = '\0';
    uc_count = 0;
    expect_i("uc marine ret",
             ow_unit_create(0, 1, 1, 0x64, 1, 2, pos, ang, 9,
                            &UCG, &uc_ops),
             0);
    expect_i("uc marine class", uc_live[0x38], 20);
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

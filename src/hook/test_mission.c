/* Parity checks for the mission loaders: read_file path/return
 * semantics, path builders (net on/off), and load_world's MPGDI
 * handle lifetime over recording fake ops. Exit = failed checks. */
#include "owhook.h"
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
static void ui170_cases(void);
static void rules169_cases(void);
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
static void snd171_cases(void);
static void cleanup171_cases(void);
static void mission172_cases(void);
static void mission173_cases(void);
static void mission174_cases(void);
static void mission175_cases(void);
static void mission176_cases(void);
static void mission177_cases(void);
static void mission178_cases(void);
static void mission179_cases(void);
static void mission180_cases(void);
static void mission181_cases(void);
static void lt125_cases(void);
static void pl126_cases(void);
static void addr130_cases(void);
static void probe133_cases(void);
static void run139_cases(void);
static void loadscr141_cases(void);

/* 0x4CDD80, 0x4DD090 and 0x4DD108. */
static int32_t poll_gate, poll_read, poll_toggle, poll_at_clear;
static uint32_t poll_va[11];
static int32_t poll_eax[11], poll_edx[11];
static int poll_n;

static int32_t fake_poll_regs(uint32_t va, ow_cb_args *a)
{
    if (poll_n < 11) {
        poll_va[poll_n] = va;
        poll_eax[poll_n] = a->eax;
        poll_edx[poll_n] = a->edx;
    }
    poll_n++;
    if (va == 0x4D94F8u)
        return poll_gate;
    if (va == 0x4DD090u)
        return poll_read;
    if (va == 0x4DD108u) {
        poll_at_clear = poll_toggle;
        return 0x4321;
    }
    return (int32_t)va;
}

static void input_poll_cases(void)
{
    static const ow_sound_ops ops = { fake_poll_regs };
    static const uint32_t sequence[10] = {
        0x4D94F8, 0x4DD3F4, 0x4DCFD0, 0x4F3AFC,
        0x4E5D08, 0x4F3870, 0x4F3CBC, 0x4E6994, 0x4DD090, 0x4DD108
    };
    uint8_t merged[256], raw0[256], raw1[256];
    int32_t mode, key = 0x1029;
    int i;

    memset(merged, 0, sizeof merged);
    merged[0x29] = 0x80;
    expect_i("key index and zero extension",
             ow_input_key_read(key, merged), 0x80);
    for (i = -1; i <= 4; i++) {
        mode = i;
        memset(raw0, 0x80, sizeof raw0);
        memset(raw1, 0x7F, sizeof raw1);
        expect_i("clear key EAX",
                 ow_input_key_clear(key, &mode, raw0, raw1),
                 i < 0 || i > 3 ? key : 0x29);
        expect_i("clear mode unchanged", mode, i);
        expect_i("clear first bank", raw0[0x29],
                 i == 0 || i == 3 ? 0 : 0x80);
        expect_i("clear second bank", raw1[0x29],
                 i >= 1 && i <= 3 ? 0 : 0x7F);
        expect_i("clear first neighbour", raw0[0x28], 0x80);
        expect_i("clear second neighbour", raw1[0x2A], 0x7F);
    }

    {
        uint8_t flags[] = {0xFF, 1, 0};
        uint8_t block[0x411], want[0x411];
        int32_t e;
        expect_i("status one", ow_input_device_status(1, flags), 255);
        expect_i("status two", ow_input_device_status(2, flags), 1);
        expect_i("status four", ow_input_device_status(4, flags), 0);
        expect_i("status invalid", ow_input_device_status(0xAB01, flags), 0xAB02);
        expect_i("key set low byte", ow_input_key_set(0x2029, merged), 0x29);
        expect_i("key set updates merged", merged[0x29], 1);
        expect_i("key set neighbor", merged[0x28], 0);
        for (i = -1; i < 5; ++i) {
            poll_n = 0;
            memset(block, 0xAB, sizeof block);
            memset(want, 0xAB, sizeof want);
            want[0x300] = 0;
            memset(want + 0x400, 0, 16);
            e = 0x12345678;
            if (i == 0 || i == 3) {
                memset(want, 0, i == 3 ? 512 : 256);
                e = (int32_t)(uintptr_t)block;
            } else if (i == 1 || i == 2) {
                memset(want + 256, 0, 256);
                e = (int32_t)(uintptr_t)(block + 256);
            }
            expect_i("bank reset masked return",
                     ow_input_reset_banks(0x12345678, block, i, &ops),
                     (int32_t)((uint32_t)e & ~0xFF00u));
            expect_i("bank reset byte span", memcmp(block, want, sizeof block), 0);
            expect_i("bank reset call count", poll_n, i == 2 || i == 3);
            if (i == 2 || i == 3) {
                expect_i("bank reset stage", poll_va[0], i == 2 ? 0x4D98D4 : 0x4DCBEC);
                expect_i("bank reset EAX", poll_eax[0], 0x12345678);
                expect_i("bank reset EDX", poll_edx[0], i);
            }
        }
        memset(block, 0xAB, sizeof block);
        memcpy(want, block, sizeof want);
        memset(want + 0x200, 0, 257);
        memset(want + 0x400, 0, 16);
        expect_i("merged masked return", ow_input_reset_merged(block),
                 (int32_t)((uint32_t)(uintptr_t)(block + 0x200) & ~0xFF00u));
        expect_i("merged zeroes exact span", memcmp(block, want, sizeof block), 0);
    }

    poll_n = poll_gate = 0;
    poll_read = 0x200;
    poll_toggle = 7;
    expect_i("poll zero AL retains EAX",
             ow_input_poll(&poll_toggle, &ops), 0x200);
    expect_i("poll no clear", poll_n, 10);
    expect_i("poll zero gate", poll_va[1], 0x4DD008);
    expect_i("poll reset result forwarded", poll_eax[2], 0x4DD008);
    expect_i("poll no change", poll_toggle, 7);
    for (i = 2; i < 10; ++i)
        expect_i("poll zero gate order", poll_va[i], sequence[i - 1]);

    poll_n = 0;
    poll_gate = 0x100;
    poll_read = 0x80;
    expect_i("poll clear result", ow_input_poll(&poll_toggle, &ops), 0x4321);
    expect_i("poll call count", poll_n, 10);
    for (i = 0; i < 10; i++)
        expect_i("poll call order", poll_va[i], sequence[i]);
    expect_i("poll gate EAX", poll_eax[1], 0x100);
    expect_i("poll read scan", poll_eax[8], 0x29);
    expect_i("poll clear scan", poll_eax[9], 0x29);
    expect_i("poll prior toggle in EDX", poll_edx[9], 7);
    expect_i("poll toggled before clear", poll_at_clear, -6);
    expect_i("poll full dword toggle", poll_toggle, -6);
    poll_toggle = (int32_t)0x80000000u;
    poll_n = 0;
    (void)ow_input_poll(&poll_toggle, &ops);
    expect_i("poll toggle wraps", poll_toggle, (int32_t)0x80000001u);
}

/* 0x4F3870. Replay both the game calls and the three Windows
 * key queries from one script so the ordering is checked too. */
typedef struct {
    int32_t event, eax, result;
} kbd_step;

static const kbd_step *kbd_next;
static int kbd_errors;
static uint8_t kbd_pause;

static int32_t kbd_event(int32_t event, int32_t eax)
{
    const kbd_step *step = kbd_next;
    if (!step->event) {
        kbd_errors++;
        return 0;
    }
    kbd_next++;
    if (event != step->event || eax != step->eax)
        kbd_errors++;
    return step->result;
}

static int16_t kbd_async(int32_t key)
{
    /* The Pause write precedes the Print Screen query. */
    return (int16_t)kbd_event(key, key == 0x2C ? kbd_pause : 0);
}

static int32_t kbd_regs(uint32_t va, ow_cb_args *a)
{
    int32_t result = kbd_event((int32_t)va, a->eax);
    if (va == 0x4CDC1C)
        return ow_input_keyboard_flag(a->eax, 0xAB);
    return result;
}

static void kbd_run(const char *name, const kbd_step *steps,
                    int32_t result, int pause_value)
{
    static const ow_sound_ops ops = { kbd_regs };
    kbd_next = steps;
    kbd_errors = 0;
    kbd_pause = 0xFE;
    expect_i(name, ow_input_keyboard(7, &kbd_pause, kbd_async, &ops), result);
    expect_i("keyboard order and arguments", kbd_errors || kbd_next->event, 0);
    expect_i("keyboard Pause", kbd_pause, pause_value);
}

static uint8_t kbd_block[0x301];
static int32_t kbd_mode;

static int32_t kbd_refresh(uint32_t va, ow_cb_args *a)
{
    if (a->edx != kbd_mode)
        kbd_errors++;
    if (va == 0x4DCBEC)
        kbd_block[0x1FF] = 0xAB;
    if (va == 0x4DCAA0)
        kbd_block[0] = 0xCD;
    return kbd_event((int32_t)va, a->eax);
}

static void keyboard_cases(void)
{
    static const kbd_step disabled[] = {
        {0x4D98D4, 7, 0}, {0x4CD890, 1, 0x101}, {0x4DCFA4, 0x101, 3},
        {0x4CD890, 1, 0x123402}, {0, 0, 0}
    };
    static const kbd_step print_screen[] = {
        {0x4D98D4, 7, 0}, {0x4CD890, 1, 0}, {0x4CD890, 1, 0x101},
        {0x4DCF1C, 0x101, 256}, {0x13, 0, 1}, {0x2C, 1, -32768},
        {0x4DD09C, 0x54, 0x54}, {0x79, 0, 0x4000}, {0x4CDC1C, 0x4000, 0},
        {0, 0, 0}
    };
    static const kbd_step f10[] = {
        {0x4D98D4, 7, 0}, {0x4CD890, 1, 1}, {0x4DCFA4, 1, -1},
        {0x4CD890, 1, 1}, {0x4DCF1C, 1, 256}, {0x13, 0, 2}, {0x2C, 0, 2},
        {0x79, 0, 1}, {0x4DD09C, 0x44, 0x44}, {0x4CDC1C, 0x44, 0},
        {0, 0, 0}
    };
    static const kbd_step both[] = {
        {0x4D98D4, 7, 0}, {0x4CD890, 1, 1}, {0x4DCFA4, 1, 0},
        {0x4CD890, 1, 1}, {0x4DCF1C, 1, 256}, {0x13, 0, -32768},
        {0x2C, 1, 1}, {0x4DD09C, 0x54, 0x54}, {0x79, 0, -32768},
        {0x4DD09C, 0x44, 0x44}, {0x4CDC1C, 0x44, 0}, {0, 0, 0}
    };
    static const ow_sound_ops ops = { kbd_refresh };
    /* Modes -1, 0, 1, 2, 3, 4. A failed refresh still copies. */
    static const kbd_step refresh[6][3] = {
        {{0, 0, 0}}, {{0x4DCAA0, 7, -1}}, {{0x4DCBEC, 7, 42}},
        {{0, 0, 0}}, {{0x4DCBEC, 7, 42}, {0x4DCAA0, 42, -1}},
        {{0, 0, 0}}
    };
    uint8_t expected[0x301];
    int i, m;

    kbd_run("keyboard disabled on reread", disabled, 0x123402, 0xFE);
    kbd_run("keyboard print after enable", print_screen, 0x40AB, 1);
    kbd_run("keyboard F10", f10, 0xAB, 0);
    kbd_run("keyboard both", both, 0xAB, 1);
    expect_i("keyboard flag keeps upper EAX",
             ow_input_keyboard_flag(-1, 0x80), -128);

    for (m = -1; m <= 4; m++) {
        memset(expected, 0xFE, sizeof expected);
        for (i = 0; i < 256; i++) {
            expected[i] = (uint8_t)i;
            expected[0x100 + i] = (uint8_t)(255 - i);
        }
        memcpy(kbd_block, expected, sizeof expected);
        if (m == 1 || m == 3)
            expected[0x1FF] = 0xAB;
        if (m == 0 || m == 3) {
            expected[0] = 0xCD;
            memcpy(expected + 0x200, expected, 0x100);
        } else if (m == 1 || m == 2) {
            memcpy(expected + 0x200, expected + 0x100, 0x100);
        }
        kbd_next = refresh[m + 1];
        kbd_mode = m;
        kbd_errors = 0;
        expect_i("merge return", ow_input_merge_keys(7, kbd_block, m, &ops),
                 m >= 0 && m <= 3 ? 0x100 : 7);
        expect_i("merge refresh sequence", kbd_errors || kbd_next->event, 0);
        expect_i("merge block and guard",
                 memcmp(kbd_block, expected, sizeof expected), 0);
    }
}

static uint32_t pointer_obj[0x2A0 / 4];
static int32_t pointer_hr, pointer_acquire_hr;
static int pointer_reads, pointer_acquires;

static int32_t pointer_state(uint32_t handle, uint8_t state[16])
{
    static const int32_t axes[3] = { 7, -9, 0x12345678 };
    expect_i("pointer GetDeviceState handle", handle, 42);
    ++pointer_reads;
    memcpy(state, axes, 12);
    state[12] = 0x81;
    state[13] = 0x7F;
    state[14] = 0xFE;
    state[15] = 0x55;
    return pointer_hr;
}

static int32_t pointer_acquire(uint32_t handle)
{
    expect_i("pointer Acquire handle", handle, 42);
    expect_i("pointer cleared before Acquire", pointer_obj[0x278 / 4], 0);
    ++pointer_acquires;
    return pointer_acquire_hr;
}

static void pointer_device_cases(void)
{
    static const ow_pointer_ops ops = { pointer_state, pointer_acquire };
    uint8_t *d = (uint8_t *)pointer_obj;
    memset(pointer_obj, 0, sizeof pointer_obj);
    pointer_reads = pointer_acquires = 0;
    pointer_obj[1] = 42;
    pointer_obj[0x278 / 4] = 9;
    pointer_obj[0x288 / 4] = 99;
    pointer_obj[0x294 / 4] = 77;
    pointer_obj[0x298 / 4] = 2;
    pointer_obj[0x29C / 4] = 3;
    expect_i("pointer inactive", ow_pointer_refresh(d, &ops), (int32_t)(uintptr_t)d);
    expect_i("pointer inactive no state", pointer_reads, 0);
    expect_i("pointer inactive X", ow_pointer_axis(d, 0), 0);
    expect_i("pointer inactive button 0", ow_pointer_button(d, 0, 11), 0);
    expect_i("pointer inactive button 1", ow_pointer_button(d, 1, 11), 11);
    expect_i("pointer inactive button 2", ow_pointer_button(d, 2, 11), 0);
    pointer_obj[0x27C / 4] = 1;
    pointer_hr = 1;
    expect_i("pointer other status", ow_pointer_refresh(d, &ops), 1);
    expect_i("pointer unchanged flag", get32(d, 0x278), 9);
    expect_i("pointer no Acquire", pointer_acquires, 0);
    pointer_hr = (int32_t)0x8007001Eu;
    pointer_acquire_hr = -7;
    expect_i("pointer Acquire failed", ow_pointer_refresh(d, &ops), -7);
    expect_i("pointer failed flag", get32(d, 0x278), 0);
    pointer_hr = (int32_t)0x8007000Cu;
    pointer_acquire_hr = 0;
    expect_i("pointer Acquire succeeded", ow_pointer_refresh(d, &ops), 0);
    expect_i("pointer acquired flag", get32(d, 0x278), 1);
    expect_i("pointer both Acquire paths", pointer_acquires, 2);
    expect_i("pointer no immediate retry", pointer_reads, 3);
    expect_i("pointer old X", get32(d, 0x288), 99);
    expect_i("pointer old tail", get32(d, 0x294), 77);
    pointer_hr = 0;
    expect_i("pointer success EAX", ow_pointer_refresh(d, &ops), 0x12345655);
    expect_i("pointer Z", get32(d, 0x290), 0x12345678);
    expect_i("pointer reset tail", get32(d, 0x294), 0);
    expect_i("pointer positive chop", ow_pointer_axis(d, 0), 2);
    expect_i("pointer negative chop", ow_pointer_axis(d, 1), -5);
    expect_i("pointer button 0", ow_pointer_button(d, 0, 9), 0x80);
    expect_i("pointer button 1", ow_pointer_button(d, 1, 9), 0);
    expect_i("pointer button 2", ow_pointer_button(d, 2, 9), 0x80);
    expect_i("pointer button 3 raw", d[0x287], 0x55);
    pointer_obj[0x298 / 4] = 0x7FFFFFFFu;
    expect_i("pointer FISTP overflow", ow_pointer_axis(d, 0), (int32_t)0x80000000u);
}

static uint32_t pointer_va[16];
static int32_t pointer_eax[16], pointer_edx[16], pointer_ret[16], pointer_now;
static int pointer_n, pointer_ticks;

static int32_t pointer_regs(uint32_t va, ow_cb_args *a)
{
    int i = pointer_n++;
    if (i >= 16)
        return 0;
    pointer_va[i] = va;
    pointer_eax[i] = a->eax;
    pointer_edx[i] = a->edx;
    return pointer_ret[i];
}

static int32_t pointer_tick(void)
{
    ++pointer_ticks;
    return pointer_now;
}

static void input_pointer_cases(void)
{
    static const ow_sound_ops ops = { pointer_regs };
    static const uint32_t sequence[] = {
        0x4CD890, 0x4D94F8, 0x50FF60,
        0x51001C, 0x51001C, 0x51001C, 0x510058, 0x510058, 0x510058,
        0x5100F4, 0x510134, 0x510114, 0x4D94F8
    };
    static const uint8_t want[] = { 35, 9, 9, 2, 128, 0, 128, 9 };
    uint8_t values[8];
    int32_t timing[4] = { 0, 8, 9, 0 }, delay = 10;
    ow_input_pointer_globals g;
    int i;
    pointer_device_cases();
    g.device = 71;
    g.values = values;
    g.timing = timing;
    g.delay = &delay;
    g.tick = pointer_tick;
    memset(values, 9, sizeof values);
    memset(pointer_ret, 0, sizeof pointer_ret);
    pointer_n = pointer_ticks = 0;
    pointer_ret[0] = 0x100;
    expect_i("pointer disabled", ow_input_pointer(7, &g, &ops), 0x100);
    expect_i("pointer disabled calls", pointer_n, 1);
    expect_i("pointer disabled tick", pointer_ticks, 0);

    pointer_n = 0;
    pointer_ret[0] = 0x101;
    pointer_ret[2] = -7;
    pointer_ret[3] = 1;
    pointer_ret[4] = 0x123;
    pointer_ret[7] = -1;
    pointer_ret[8] = -258;
    pointer_ret[9] = pointer_ret[11] = 128;
    pointer_now = -4;
    expect_i("pointer sample", ow_input_pointer(7, &g, &ops), -4);
    expect_i("pointer sample calls", pointer_n, 13);
    for (i = 0; i < 13; ++i)
        expect_i("pointer order", pointer_va[i], sequence[i]);
    expect_i("pointer source", pointer_eax[0], 2);
    expect_i("pointer refresh device", pointer_eax[2], 71);
    expect_i("pointer initial EDX", pointer_edx[2], 7);
    expect_i("pointer CDQ sign", pointer_edx[10], -1);
    expect_i("pointer last mode EAX", pointer_eax[12], 128);
    expect_i("pointer values", memcmp(values, want, sizeof values), 0);
    expect_i("pointer start", timing[0], -4);
    expect_i("pointer old last", timing[1], 8);
    expect_i("pointer old elapsed", timing[2], 9);
    expect_i("pointer wait", timing[3], 1);

    pointer_n = 0;
    pointer_now = 6;
    expect_i("pointer wrap equality", ow_input_pointer(0, &g, &ops), 10);
    expect_i("pointer still waiting", timing[3], 1);
    expect_i("pointer equality calls", pointer_n, 2);
    pointer_n = 0;
    pointer_now = 7;
    expect_i("pointer expiry", ow_input_pointer(0, &g, &ops), 11);
    expect_i("pointer expiry calls", pointer_n, 2);
    expect_i("pointer last", timing[1], 7);
    expect_i("pointer elapsed", timing[2], 11);
    expect_i("pointer no wait", timing[3], 0);
    pointer_n = 0;
    timing[3] = 1;
    pointer_now = -5;
    expect_i("pointer signed elapsed", ow_input_pointer(0, &g, &ops), -1);
    expect_i("pointer negative keeps wait", timing[3], 1);

    pointer_n = 0;
    pointer_ret[1] = pointer_ret[12] = 0x100;
    pointer_ret[4] = (int32_t)0x80000000u;
    expect_i("pointer mode bypass", ow_input_pointer(7, &g, &ops), 0x100);
    expect_i("pointer bypass calls", pointer_n, 13);
    expect_i("pointer bypass EDX", pointer_edx[2], 0);
    expect_i("pointer low byte INT_MIN", values[0], 0);
    expect_i("pointer bypass clears wait", timing[3], 0);
    expect_i("pointer total ticks", pointer_ticks, 4);
}

/* Synthetic device state for 0x502A58 and 0x4E6994. */
static uint8_t joy_device[0x5600], joy_out[0x68];
static int32_t joy_status, joy_mode, joy_clock;
static int32_t joy_hr, joy_acquire_hr;
static int joy_reads, joy_calls, joy_modes;
static int32_t joy_handles[3];
static unsigned joy_bytes;

static void joy_set(uint8_t *p, uint32_t value)
{
    memcpy(p, &value, 4);
}
static uint32_t joy_get(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}
static int32_t joy_poll(void *device)
{
    joy_handles[0] = (int32_t)(uintptr_t)device;
    joy_set(joy_device, 9);
    ++joy_calls;
    return -3;
}
static int32_t joy_state(void *device, int32_t bytes, void *state)
{
    joy_handles[1] = (int32_t)(uintptr_t)device;
    joy_bytes = bytes;
    ++joy_calls;
    if (state != joy_device + 0x274)
        return -2;
    return joy_hr;
}
static int32_t joy_acquire(void *device)
{
    joy_handles[2] = (int32_t)(uintptr_t)device;
    ++joy_calls;
    expect_i("joy reset before acquire", joy_get(joy_device + 0x2C4), 0);
    return joy_acquire_hr;
}
static int32_t joy_time(void) { return joy_clock; }
static int32_t joy_regs(uint32_t addr, ow_cb_args *a)
{
    if (addr == 0x4CD890 && a->eax == 4)
        return joy_status;
    if (addr == 0x4D94F8) {
        ++joy_modes;
        return joy_mode;
    }
    if (addr == 0x502A58 && a->eax == (int32_t)(uintptr_t)joy_device) {
        ++joy_reads;
        return -3;
    }
    expect_i("unexpected joy call", addr, -1);
    return 0;
}

static void joystick_cases(void)
{
    static const ow_joystick_ops hardware = {joy_poll, joy_state, joy_acquire};
    static const ow_sound_ops ops = {joy_regs};
    static const int counts[] = {-1, 4, 5, 10, 11, 18, 19, 32};
    static const int ends[] =   { 4, 4,10, 10, 18, 18, 32, 32};
    static const int values[] = {260, -3, 0, 255, -256, -255};
    static const uint8_t pairs[] = {4,0, 0,3, 0,0, 255,0, 0,0, 0,255};
    int i, j;
    int32_t delay = 10;
    uint32_t ptr = (uint32_t)(uintptr_t)joy_device;
    uint8_t *caps = joy_device + 0x314 + 0x5098;
    memset(joy_device, 0, sizeof joy_device);
    expect_i("joy disabled", ow_joystick_refresh(joy_device, &hardware), ptr);
    expect_i("joy disabled calls", joy_calls, 0);
    joy_set(joy_device, 7);
    joy_set(joy_device + 0x2C8, 1);
    joy_set(joy_device + 0x2C4, 1);
    joy_hr = (int32_t)0x8007001Eu;
    expect_i("joy reacquired", ow_joystick_refresh(joy_device, &hardware), 0);
    expect_i("joy no retry", joy_calls, 3);
    expect_i("joy initial handle", joy_handles[0], 7);
    expect_i("joy handle reload", joy_handles[1], 9);
    expect_i("joy state size", joy_bytes, 80);
    expect_i("joy acquired flag", joy_get(joy_device + 0x2C4), 1);
    joy_hr = (int32_t)0x8007000Cu;
    joy_acquire_hr = -9;
    expect_i("joy failed acquire", ow_joystick_refresh(joy_device, &hardware), -9);
    expect_i("joy inactive flag", joy_get(joy_device + 0x2C4), 0);
    joy_hr = -5;
    expect_i("joy other error", ow_joystick_refresh(joy_device, &hardware), -5);
    joy_hr = 0;
    expect_i("joy fresh sample", ow_joystick_refresh(joy_device, &hardware), 0);
    expect_i("joy total calls", joy_calls, 10);

    joy_set(joy_device + 0x2CC, 1);
    expect_i("joy selected caps", ow_joystick_caps(joy_device) == caps, 1);
    memset(joy_device + 0x2A4, 1, 32);
    expect_i("joy invalid button", ow_joystick_button(joy_device, -1), 0);
    expect_i("joy button 32", ow_joystick_button(joy_device, 32), 0);
    joy_set(joy_device + 0x294, 27000);
    joy_set(joy_device + 0x2A0, 0xFFFFFFFFu);
    expect_i("joy pov raw", ow_joystick_pov(joy_device, 0, -1), 27000);
    expect_i("joy pov 3", ow_joystick_pov(joy_device, 3, -1), -1);
    expect_i("joy pov exact", ow_joystick_pov(joy_device, 3, 65535), 0);
    expect_i("joy pov invalid", ow_joystick_pov(joy_device, 4, -1), 0);
    for (i = 0; i < 6; ++i)
        joy_set(joy_device + 0x274 + i * 4, (uint32_t)values[i]);
    expect_i("joy preserve upper 24", ow_joystick_axis(joy_device, 0),
             (ptr & ~255u) | 4u);
    expect_i("joy inactive negative AL", ow_joystick_axis(joy_device, 1),
             ptr & ~255u);
    expect_i("joy negative AX", ow_joystick_axis(joy_device, 3),
             (ptr & ~65535u) | (253u * 255u));
    expect_i("joy zero AX", ow_joystick_axis(joy_device, 5), ptr & ~65535u);

    joy_status = 0x103;
    expect_i("joy status AL", ow_input_joystick(joy_out, joy_device,
             &delay, joy_time, &ops), 0x103);
    expect_i("joy no mode query", joy_modes, 0);
    joy_status = 0x101;
    joy_mode = 0x100;
    for (i = 0; i < 8; ++i) {
        joy_set(caps + 0x214, counts[i]);
        memset(joy_out, 0xAB, sizeof joy_out);
        expect_i("joy mode", ow_input_joystick(joy_out, joy_device,
                 &delay, joy_time, &ops), 0x100);
        for (j = 1; j <= 32; ++j)
            if (joy_out[j] != (j <= ends[i] ? 1 : 0xAB))
                break;
        expect_i("joy button group", j, 33);
        expect_i("joy axis bytes", memcmp(joy_out + 33, pairs, 12), 0);
        expect_i("joy skipped POV", joy_out[45], 0xAB);
        expect_i("joy sentinel", joy_out[0], 0xAB);
    }
    joy_set(caps + 0x23C, 1);
    joy_mode = 0;
    joy_clock = -3;
    expect_i("joy arm menu", ow_input_joystick(joy_out, joy_device,
             &delay, joy_time, &ops), -3);
    expect_i("joy POV order", memcmp(joy_out + 45, "\0\0\1\0\0", 5), 0);
    expect_i("joy right bound", joy_out[50], 0xAB);
    joy_out[0x64] = 0;
    joy_clock = 7;
    expect_i("joy timer wrap", ow_input_joystick(joy_out, joy_device,
             &delay, joy_time, &ops), 10);
    expect_i("joy strict comparison", joy_get(joy_out + 0x60), 1);
    joy_clock = 8;
    expect_i("joy expiry", ow_input_joystick(joy_out, joy_device,
             &delay, joy_time, &ops), 11);
    expect_i("joy expiring no read", joy_reads, 9);
    expect_i("joy expiry clears", joy_get(joy_out + 0x60), 0);
    (void)ow_input_joystick(joy_out, joy_device, &delay, joy_time, &ops);
    joy_out[0x64] = 1;
    (void)ow_input_joystick(joy_out, joy_device, &delay, joy_time, &ops);
    expect_i("joy forced refresh", joy_reads, 11);
}

/* Synthetic nodes and a deterministic clock for 0x4D939C.
 * Only action dispatch and state transitions are checked. */
enum {
    SEQ_ROOT = 0x10000, SEQ_PREFIX = SEQ_ROOT + 0x204,
    SEQ_TERM = SEQ_PREFIX + 0x204, SEQ_ALT = SEQ_TERM + 0x204
};
static uint32_t seq_state[8], seq_nodes[4][129];
static int32_t seq_times[2];
static int seq_ticks, seq_calls, seq_bad, seq_change_root;

static int32_t seq_tick(void)
{
    if (seq_ticks >= 2) {
        seq_bad++;
        return 0;
    }
    return seq_times[seq_ticks++];
}

static void seq_notify(uint32_t callback, int32_t action)
{
    seq_calls++;
    if (callback != 0x1234u || action != 0 ||
        seq_state[6] != SEQ_TERM || !seq_state[5])
        seq_bad++;
    if (seq_change_root)
        seq_state[7] = SEQ_ALT;
}

static void seq_setup(void)
{
    memset(seq_state, 0, sizeof seq_state);
    memset(seq_nodes, 0, sizeof seq_nodes);
    seq_state[0] = 0x1234;
    seq_state[5] = 9;
    seq_state[6] = seq_state[7] = SEQ_ROOT;
    seq_nodes[0][0] = seq_nodes[1][0] = ~0u;
    seq_nodes[0][1 + 1] = SEQ_PREFIX;
    seq_nodes[0][1 + 3] = SEQ_TERM;
    seq_nodes[1][1 + 2] = SEQ_TERM;
    seq_nodes[2][0] = 0; /* zero is a terminal action */
    seq_times[0] = 100;
    seq_times[1] = 1099;
    seq_ticks = seq_calls = seq_bad = seq_change_root = 0;
}

static void sequence_cases(void)
{
    static const ow_input_sequence_globals g = {
        (uint8_t *)seq_state, (const uint8_t *)seq_nodes,
        SEQ_ROOT, sizeof seq_nodes, seq_tick, seq_notify
    };
    int32_t r;

    seq_setup();
    seq_state[6] = 0;
    r = ow_input_sequence(0x56780001, &g);
    expect_i("sequence inactive", r == 0x56780001 && !seq_ticks &&
             !seq_calls && seq_state[5] == 9, 1);

    seq_setup();
    r = ow_input_sequence(0x56780001, &g);
    expect_i("sequence prefix", r == SEQ_PREFIX && seq_ticks == 1 &&
             seq_state[6] == SEQ_PREFIX && seq_state[1] == 100 &&
             seq_state[5] == 1 && !seq_calls, 1);
    seq_change_root = 1;
    r = ow_input_sequence(2, &g);
    expect_i("sequence mean truncates", seq_state[2] == 1099 &&
             seq_state[3] == 999 && seq_state[4] == 499 &&
             seq_state[5] == 2 && seq_ticks == 2, 1);
    expect_i("sequence dispatch reloads root", r == SEQ_ALT &&
             seq_state[6] == SEQ_ALT && seq_calls == 1 && !seq_bad, 1);

    seq_setup();
    seq_times[1] = 600;
    r = ow_input_sequence(3, &g);
    expect_i("sequence exact cutoff", r == SEQ_ROOT && seq_ticks == 2 &&
             !seq_calls && seq_state[4] == 500 && seq_state[5] == 1, 1);

    seq_setup();
    seq_times[0] = -10;
    seq_times[1] = 5;
    seq_state[0] = 0;
    r = ow_input_sequence(3, &g);
    expect_i("sequence timer wrap no handler", r == SEQ_ROOT &&
             seq_state[3] == 15 && seq_state[4] == 15 && !seq_calls, 1);

    seq_setup();
    seq_times[1] = 91;
    (void)ow_input_sequence(1, &g);
    (void)ow_input_sequence(2, &g);
    expect_i("sequence signed division", (int32_t)seq_state[4] == -4 &&
             seq_calls == 1 && !seq_bad, 1);

    seq_setup();
    seq_state[6] = SEQ_PREFIX;
    r = ow_input_sequence(4, &g);
    expect_i("sequence miss keeps depth", r == SEQ_ROOT && !seq_ticks &&
             seq_state[6] == SEQ_ROOT && seq_state[5] == 9, 1);
    r = ow_input_sequence(4, &g);
    expect_i("sequence root miss resets", r == SEQ_ROOT && seq_ticks == 1 &&
             seq_state[5] == 0 && seq_state[1] == 100, 1);

    seq_setup();
    seq_state[6] = SEQ_PREFIX;
    r = ow_input_sequence(1, &g);
    expect_i("sequence restart prefix", r == 100 && !seq_calls &&
             seq_state[6] == SEQ_PREFIX && seq_state[5] == 1 &&
             seq_state[1] == 100 && seq_ticks == 1, 1);
    seq_state[4] = 900;
    seq_change_root = 1;
    r = ow_input_sequence(3, &g);
    expect_i("sequence restart skips cutoff", r == SEQ_ALT &&
             seq_state[6] == SEQ_ALT && seq_state[5] == 1 &&
             seq_state[1] == 1099 && seq_state[2] == 0 &&
             seq_state[4] == 900 && seq_ticks == 2 &&
             seq_calls == 1 && !seq_bad, 1);

    seq_setup();
    seq_times[1] = 105;
    r = ow_input_sequence(131, &g); /* reaches node 1, slot 3 */
    expect_i("sequence full byte offset", r == SEQ_ROOT &&
             seq_calls == 1 && seq_ticks == 2 && !seq_bad, 1);
    seq_setup();
    r = ow_input_sequence(128, &g); /* overlaps a negative action */
    expect_i("sequence invalid link", r == SEQ_ROOT &&
             seq_state[6] == SEQ_ROOT && !seq_calls, 1);
    seq_setup();
    seq_state[6] = seq_state[7] = SEQ_ALT;
    r = ow_input_sequence(255, &g);
    expect_i("sequence end of pool", r == SEQ_ALT &&
             seq_state[6] == SEQ_ALT && !seq_calls, 1);
}

/* No live devices. State reads and batches come from fixed fixtures. */
static uint8_t raw_keys[0x430], raw_sample[256];
static void *raw_slot;
static int32_t raw_hr, raw_acq;
static int raw_batches, raw_sequence, raw_retries;
static int32_t raw_state(void *device, int32_t size, void *keys)
{
    expect_i("raw state device", device == (void *)7, 1);
    expect_i("raw state size", size, 256);
    if (raw_hr) {
        raw_slot = (void *)8;
        return raw_hr;
    }
    memcpy(keys, raw_sample, 256);
    return 0;
}
static int32_t raw_acquire(void *device)
{
    expect_i("raw reload device", device == (void *)8, 1);
    expect_i("raw clear before acquire", get32(raw_keys, 0), 0);
    ++raw_retries;
    return raw_acq;
}
static int32_t raw_events(void *device, uint32_t *events, uint32_t *count)
{
    expect_i("raw data device", device == (void *)7, 1);
    expect_i("raw requested limit", *count, 10);
    if (raw_hr) {
        raw_slot = (void *)8;
        return raw_hr;
    }
    switch (raw_batches++) {
    case 0:
        events[0] = 0x2A; events[1] = 0x80;
        events[4] = 0x2A; events[5] = 0;
        events[8] = 0x1D; events[9] = 0;
        *count = 3;
        return 1;
    case 1:
        events[0] = 0x3A; events[1] = 0x81;
        events[4] = 256; events[5] = 0x80;
        *count = 2;
        return 0;
    default:
        *count = 0;
        return 0;
    }
}
static int32_t raw_scan(int32_t scan)
{
    expect_i("raw press order", scan, raw_sequence ? 0x3A : 0x2A);
    expect_i("raw press visible", raw_keys[0x120 + scan], 0x80);
    if (!raw_sequence) {
        expect_i("raw head wrapped", get32(raw_keys, 0x424), 1);
        expect_i("raw tail wrapped", get32(raw_keys, 0x42C), 0);
        raw_keys[0x42C] = 10;
    }
    ++raw_sequence;
    return 42;
}
static void raw_key_cases(void)
{
    static const ow_key_ops ops = {raw_state, raw_events, raw_acquire, raw_scan};
    uint32_t limit = 10;
    uint8_t *keys = raw_keys + 0x20;
    raw_slot = (void *)7;
    raw_sample[0xB8] = 0x80;
    raw_sample[0x36] = 2;
    raw_sample[0x9D] = 0xFF;
    raw_sample[0xFF] = 0xC0;
    expect_i("raw Alt result", ow_input_read_keys(raw_keys, &raw_slot, &ops), 256);
    expect_i("raw low only preserved", keys[0x36], 2);
    expect_i("raw high normalized", keys[0xFF], 1);
    expect_i("raw shift", get32(raw_keys, 8), 1);
    expect_i("raw alt", get32(raw_keys, 12), 1);
    expect_i("raw ctrl", get32(raw_keys, 16), 1);
    memset(raw_sample, 0, 256);
    raw_sample[0x3A] = 0x80;
    expect_i("raw Caps edge", ow_input_read_keys(raw_keys, &raw_slot, &ops), -1);
    expect_i("raw Caps held", ow_input_read_keys(raw_keys, &raw_slot, &ops), 0);
    raw_sample[0x3A] = 0;
    expect_i("raw Caps up", ow_input_read_keys(raw_keys, &raw_slot, &ops), 0);
    expect_i("raw release latch", get32(raw_keys, 24), 0);
    raw_hr = (int32_t)0x8007000Cu;
    expect_i("raw acquire", ow_input_read_keys(raw_keys, &raw_slot, &ops), 0);
    expect_i("raw acquired flag", get32(raw_keys, 0), 1);
    expect_i("raw one attempt", raw_retries, 1);
    raw_slot = (void *)7;
    raw_hr = 0;
    raw_keys[0x42C] = 255;
    raw_keys[0x120 + 0x1D] = 1;
    raw_keys[0x120 + 255] = 0xFE;
    expect_i("raw buffered Caps edge", ow_input_read_events(raw_keys,
             &raw_slot, &limit, &ops), 1);
    expect_i("raw batches drained", raw_batches, 3);
    expect_i("raw two presses", raw_sequence, 2);
    expect_i("raw ring last slot", raw_keys[0x41F], 0x2A);
    expect_i("raw release queued", raw_keys[0x320 + 10], 0x2A);
    expect_i("raw second press", raw_keys[0x320 + 11], 0x3A);
    expect_i("raw count incl shift release", get32(raw_keys, 0x420), 3);
    expect_i("raw sequence changed tail", get32(raw_keys, 0x42C), 12);
    expect_i("raw release on press", raw_keys[0x120 + 0x2A], 1);
    expect_i("raw normal release", raw_keys[0x120 + 0x1D], 0);
    expect_i("raw buffered high", raw_keys[0x120 + 255], 128);
    expect_i("raw merged untouched", raw_keys[0x220], 0);
    expect_i("raw overflow", get32(raw_keys, 0x1C), 1);
    expect_i("raw complemented", get32(raw_keys, 0x14), 0);
    raw_hr = (int32_t)0x8007001Eu;
    raw_acq = -1;
    expect_i("raw buffered failure tail", ow_input_read_events(raw_keys,
             &raw_slot, &limit, &ops), 256);
    expect_i("raw clear overflow", get32(raw_keys, 0x1C), 0);
    expect_i("raw no acquire", get32(raw_keys, 0), 0);
    expect_i("raw acquire attempts", raw_retries, 2);
}

static uint8_t bind_table[512], bind_merged[256];
static int32_t bind_mode, bind_status, bind_clear[2];
static int bind_reads, bind_clears, bind_reload;

static int32_t bind_call(uint32_t addr, ow_cb_args *a)
{
    switch (addr) {
    case 0x4CD890: return bind_status;
    case 0x4DD250: return ow_input_first_key(bind_merged);
    case 0x4DD090:
        ++bind_reads;
        return ow_input_key_read(a->eax, bind_merged);
    case 0x4D94F8:
        if (bind_reload)
            bind_table[4] = 9;
        return bind_mode;
    case 0x4DD108:
        if (bind_clears < 2)
            bind_clear[bind_clears] = a->eax;
        ++bind_clears;
        return a->eax;
    }
    expect_i("unexpected binding call", addr, 0);
    return 0;
}

static void binding_cases(void)
{
    static const ow_sound_ops ops = {bind_call};
    static uint8_t device[0x560];
    int i;
    static const int counts[] = {0, 4, 5, 8, 9, 20, 21};
    static const int selected[] = {2, 2, 6, 6, 11, 11, 23};
    bind_table[4] = 8;
    bind_table[5] = 7;
    bind_merged[8] = 0x80;
    bind_merged[7] = 1;
    expect_i("bind OR of two", ow_binding_keyboard(258, bind_table, &ops), 129);
    expect_i("bind read both", bind_reads, 2);
    expect_i("bind no clears", bind_clears, 0);
    bind_mode = 0x10203040;
    bind_merged[7] = 0;
    bind_reload = 1;
    expect_i("bind OR survives", ow_binding_keyboard(2, bind_table, &ops), 128);
    expect_i("bind clear both", bind_clears, 2);
    expect_i("bind post-mode scan", bind_clear[0], 9);
    expect_i("bind clear inactive second", bind_clear[1], 7);
    expect_i("bind zero skip", ow_binding_keyboard(1, bind_table, &ops), 0);
    expect_i("bind no extra reads", bind_reads, 4);
    bind_reload = 0;
    expect_i("bind consume high word",
             ow_binding_device(261, bind_table, bind_merged, &ops), 0x10200000);
    bind_merged[7] = 42;
    expect_i("bind read before clear",
             ow_binding_device(5, bind_table, bind_merged, &ops), 0x1020002A);
    expect_i("bind consumed", bind_merged[7], 0);
    bind_mode = 0;
    bind_merged[7] = 42;
    expect_i("bind retain byte", ow_binding_device(5, bind_table, bind_merged, &ops), 42);
    expect_i("bind keep sample", bind_merged[7], 42);
    bind_status = 0x302;
    expect_i("bind disabled", ow_binding_first_key(&ops), 0x300);
    bind_status = 1;
    expect_i("bind first of two", ow_binding_first_key(&ops), 263);
    expect_i("bind zero merged index", ow_input_clear_merged_key(263, bind_merged), 7);
    expect_i("bind next key", ow_binding_first_key(&ops), 264);
    bind_merged[8] = 0;
    expect_i("bind empty EAX", ow_binding_first_key(&ops), 256);
    bind_merged[255] = 1;
    expect_i("bind end key", ow_binding_first_key(&ops), 511);
    expect_i("bind inactive DL", ow_binding_first_pointer(device, 0xAB, &ops), 0);
    expect_i("bind middle residual EDX",
             ow_binding_first_pointer(device, 0x1234, &ops), 0x1206);
    device[0x27C] = 1;
    device[0x285] = device[0x286] = 0x80;
    expect_i("bind pointer second", ow_binding_first_pointer(device, 0, &ops), 6);
    device[0x284] = 0x80;
    expect_i("bind pointer first", ow_binding_first_pointer(device, 0, &ops), 5);
    device[0x550] = 1;
    joy_set(device + 0x294, 9000);
    expect_i("bind right POV", ow_binding_first_joystick(device, &ops), 48);
    device[0x2A4 + 1] = device[0x2A4 + 2] = 1;
    device[0x2A4 + 5] = device[0x2A4 + 10] = device[0x2A4 + 22] = 1;
    for (i = 0; i < 7; ++i) {
        joy_set(device + 0x528, (uint32_t)counts[i]);
        expect_i("bind last group first match",
                 ow_binding_first_joystick(device, &ops), selected[i]);
    }
}

/* 0x4D9270 and 0x41EF00. No game data or OS input required. */
static uint32_t tree_store[0x20220 / 4 + 1], tree_flags[0x108 / 4 + 2];
static int tree_calls, tree_ticks, tree_bad;

static int32_t tree_time(void)
{
    return 100 * ++tree_ticks;
}

static void tree_action(uint32_t callback, int32_t action)
{
    if (callback != 0x1234 || action != 0xFE)
        tree_bad++;
    tree_calls++;
}

static int32_t tree_register(uint32_t va, ow_cb_args *a)
{
    if (va != 0x4D9270 || a->eax != 0x2345 || a->edx != 0x140 ||
        a->ebx != 0x3456 || tree_flags[1] != ~0u ||
        tree_flags[1 + 0xF4 / 4] != ~0u)
        tree_bad++;
    tree_calls++;
    return -7;
}

static void tree_cases(void)
{
    static const ow_sound_ops ops = { tree_register };
    static const uint8_t entries[] = {
        1, 2, 0, 7, 1, 3, 0, 0, 1, 2, 0, 0xFE, 127, 0, 3
    };
    static const uint8_t limits[] = { 0, 4, 1, 0, 5 };
    static const uint8_t invalid[] = { 128, 0, 9 };
    static const uint8_t short_entry[] = { 1, 0 };
    const uint32_t base = 0x100000u;
    uint8_t *block = (uint8_t *)tree_store;
    uint32_t *used = tree_store + 0x201FC / 4;
    uint32_t *s = used + 1;
    ow_input_sequence_globals g;
    uint32_t root, i;
    int32_t r;

    memset(tree_store, 0xFF, sizeof tree_store);
    *used = 0;
    r = ow_input_tree_build(entries, sizeof entries, 0x1234, block, base);
    expect_i("tree repeated assignment", r == 4 && *used == 5, 1);
    expect_i("tree root and callback", s[0] == 0x1234 && s[6] == base &&
             s[7] == base && s[1] == ~0u && s[5] == ~0u, 1);
    expect_i("tree root cleared", tree_store[0] == ~0u &&
             tree_store[1] == 0 && tree_store[2] == base + 0x204 &&
             tree_store[127] == 0 && tree_store[128] == base + 4 * 0x204, 1);
    expect_i("tree shared prefix", tree_store[129] == ~0u &&
             tree_store[129 + 3] == base + 2 * 0x204 &&
             tree_store[129 + 4] == base + 3 * 0x204 &&
             tree_store[2 * 129] == 0xFE && tree_store[3 * 129] == 0 &&
             tree_store[4 * 129] == 3 && tree_store[5 * 129] == ~0u, 1);

    g.nodes = block;
    g.base = base;
    g.size = 0x201FC;
    g.state = (uint8_t *)s;
    g.tick = tree_time;
    g.notify = tree_action;
    tree_ticks = tree_calls = tree_bad = 0;
    (void)ow_input_sequence(1, &g);
    (void)ow_input_sequence(2, &g);
    expect_i("tree feeds interpreter", tree_ticks == 2 && tree_calls == 1 &&
             !tree_bad && s[6] == base && s[5] == 2, 1);

    root = base + 5 * 0x204;
    r = ow_input_tree_build(limits, sizeof limits, 0x3456, block, base);
    expect_i("tree appends new root", r == 2 && *used == 7 &&
             s[0] == 0x3456 && s[6] == root && s[7] == root &&
             tree_store[5 * 129] == 4 && tree_store[6 * 129] == 5 &&
             tree_store[2 * 129] == 0xFE && s[5] == 2, 1);

    *used = 253;
    root = base + 253 * 0x204;
    r = ow_input_tree_build(limits, sizeof limits, 0x1234, block, base);
    expect_i("tree stops after final link", r == 1 && *used == 255 &&
             s[6] == root && s[7] == root && tree_store[253 * 129] == 4 &&
             tree_store[253 * 129 + 2] == root + 0x204 &&
             tree_store[254 * 129] == ~0u && tree_store[255 * 129 - 1] == 0, 1);
    r = ow_input_tree_build(entries, sizeof entries, 0x1234, block, base);
    expect_i("tree exhausted guard", r == 0 && *used == 255 &&
             s[6] == root && s[7] == root && s[8] == ~0u, 1);

    *used = 0;
    r = ow_input_tree_build(invalid, sizeof invalid, 0, block, base);
    expect_i("tree high slot guard", r == 0 && *used == 1, 1);
    r = ow_input_tree_build(short_entry, sizeof short_entry, 0, block, base);
    expect_i("tree incomplete action", r == 0 && *used == 3 &&
             tree_store[2 * 129] == ~0u, 1);
    r = ow_input_tree_build(NULL, 0, 0, block, base);
    expect_i("tree empty input guard", r == 0 && *used == 4, 1);

    tree_calls = tree_bad = 0;
    memset(tree_flags, 0xFF, sizeof tree_flags);
    r = ow_input_tree_init((uint8_t *)(tree_flags + 1), 0x2345, 0x3456, &ops);
    expect_i("tree init registers first", r == 0x84 && tree_calls == 1 &&
             !tree_bad, 1);
    for (i = 0; i <= 0x108 / 4; i++) {
        uint32_t want = (i <= 0x70 / 4 ||
                         (i >= 0xF4 / 4 && i < 0x108 / 4)) ? 0 : ~0u;
        if (tree_flags[1 + i] != (i ? want : 1u))
            tree_bad++;
    }
    expect_i("tree init ranges", !tree_bad && tree_flags[0] == ~0u, 1);
}

static int32_t pump_window[15], pump_mode, pump_movie[4];
static int pump_case, pump_peeks, pump_len;
static char pump_trace[32];

static void pump_note(char c)
{
    if (pump_len < (int)sizeof pump_trace - 1) {
        pump_trace[pump_len++] = c;
        pump_trace[pump_len] = 0;
    }
}

static int32_t pump_peek(ow_pump_msg *msg)
{
    int n = ++pump_peeks;
    pump_note('P');
    if (n > 5) {
        expect_i("pump exceeded scripted peeks", n, 0);
        pump_mode = 0;
        msg->message = 0x12;
        return 1;
    }
    if (pump_case == 1 && n <= 3) {
        pump_window[0] = 999; /* HWND must retain the entry value */
        pump_window[3] = n == 3 ? 0 : n;
        msg->message = 0x100;
        msg->wparam = n * 10;
        return 1;
    }
    if (pump_case == 2 && n == 1) {
        msg->message = 0x101;
        msg->wparam = -7;
        return 1;
    }
    if (pump_case == 3) {
        pump_window[3] = 9;
        msg->message = 0x12;
        return 1;
    }
    if (pump_case == 2 && n == 3)
        pump_window[14] = 1;
    if (pump_case == 4 && n == 2)
        pump_mode = 0;
    return 0;
}

static int32_t pump_accelerate(int32_t hwnd, int32_t table, ow_pump_msg *msg)
{
    pump_note('A');
    expect_i("pump cached hwnd", hwnd, 41);
    expect_i("pump live table", table, pump_peeks);
    expect_i("pump accelerator message", msg->message, 0x100);
    return table == 1;
}

static void pump_translate(ow_pump_msg *msg)
{
    pump_note('T');
    if (pump_case == 2)
        expect_i("pump keeps inactive sample", msg->wparam, -7);
    if (pump_case == 4)
        expect_i("pump first empty message", msg->message, 0);
}

static void pump_dispatch(ow_pump_msg *msg)
{
    pump_note('D');
    if (pump_case == 1)
        expect_i("pump dispatch", msg->wparam, pump_peeks * 10);
}

static void pump_send(const char *command)
{
    expect_i("movie closed before callback", pump_movie[3], 0);
    if (!strcmp(command, "close mov")) {
        pump_note('M');
        expect_i("movie first field before mov", pump_movie[0], 42);
        expect_i("movie type before mov", pump_movie[1], 1);
    } else {
        pump_note('V');
        expect_i("movie AVI command", strcmp(command, "close avivideo"), 0);
        expect_i("movie first field reset", pump_movie[0], 0);
        expect_i("movie type reset", pump_movie[1], 0);
    }
    expect_i("movie adjacent field", pump_movie[2], 55);
}

static int32_t pump_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x50017C) {
        pump_note('C');
        expect_i("pump quit accelerator", a->eax, 9);
        return ow_movie_close(pump_movie, pump_send);
    }
    pump_note('J');
    expect_i("pump jump VA", va, 0x50BCC3);
    expect_i("pump jump buffer", a->eax, 0x12B20B8);
    expect_i("pump jump code", a->edx, 1);
    return 73; /* test stand-in for the nonreturning jump */
}

static void message_pump_cases(void)
{
    static const ow_sound_ops ops = { pump_regs };
    static const ow_pump_ops win = {
        pump_peek, pump_accelerate, pump_translate, pump_dispatch
    };
    static const char *trace[] = {
        "P", "PAPATDPTDP", "PTDPTDP", "PCMVJ", "PTDP"
    };
    static const int32_t result[] = { 0, 30, -7, 73, 0 };
    int32_t r;
    expect_i("pump MSG size", sizeof(ow_pump_msg), 28);
    expect_i("pump setter EAX", ow_pump_mode_set(-2, &pump_mode), -2);
    expect_i("pump setter store", pump_mode, -2);
    pump_movie[0] = 42;
    pump_movie[1] = 1;
    pump_movie[2] = 55;
    pump_movie[3] = 1;
    for (pump_case = 0; pump_case < 5; ++pump_case) {
        memset(pump_window, 0, sizeof pump_window);
        pump_window[0] = 41;
        pump_mode = pump_case >= 2;
        pump_len = pump_peeks = 0;
        r = ow_message_pump((const uint8_t *)pump_window, &pump_mode,
                            0x12B20B8, &win, &ops);
        expect_i("pump return", r, result[pump_case]);
        expect_i("pump event order", strcmp(pump_trace, trace[pump_case]), 0);
    }
    pump_len = 0;
    expect_i("movie already closed", ow_movie_close(pump_movie, pump_send), 0);
    expect_i("movie no second close", pump_len, 0);
    pump_movie[1] = 2;
    pump_movie[3] = 1;
    expect_i("movie only AVI", ow_movie_close(pump_movie, pump_send), 1);
    expect_i("movie skip mov", strcmp(pump_trace, "V"), 0);
}

/* 0x4CC38C. Fake clocks keep samples independent of real frame timing. */
static int32_t fc_qpc_calls, fc_tick_calls;
static int32_t fc_counter(int32_t *lo, int32_t *hi)
{
    ++fc_qpc_calls;
    *lo = (int32_t)0x80000001u;
    *hi = 1;
    return fc_qpc_calls == 1;
}

static int32_t fc_tick(void)
{
    ++fc_tick_calls;
    return 2;
}

static int32_t fc_bits(float n)
{
    int32_t bits;
    memcpy(&bits, &n, sizeof bits);
    return bits;
}

static void frameclock_cases(void)
{
    static const ow_time_ops ops = { fc_counter, fc_tick };
    ow_frame_clock_globals g;
    int32_t flag = 1;
    double factor = 0.5;
    uint32_t cap = 70, baseline = 0xC0000000u - 25000u, sample = 77;
    uint32_t ticks = 0, scale = 20, prior = 0, fps = 0;
    uint32_t count = 0xFFFFFFFFu, elapsed = 0;
    float frames = 0.0f, seconds = 0.0f;

    g.time.qpc_flag = &flag;
    g.time.qpc_scale = &factor;
    g.cap = &cap;
    g.baseline_us = &baseline;
    g.sample_us = &sample;
    g.ticks = &ticks;
    g.scale = &scale;
    g.previous_scale = &prior;
    g.fps = &fps;
    g.frames_60hz = &frames;
    g.seconds = &seconds;
    g.frame_count = &count;
    g.elapsed_us = &elapsed;
    fc_qpc_calls = fc_tick_calls = 0;

    /* (2^32 + 0x80000001) * 0.5 truncated to the low dword. */
    ow_frame_clock_update(&g, &ops);
    expect_i("clock sample", (int32_t)sample, (int32_t)0xC0000000u);
    expect_i("clock baseline", (int32_t)baseline, (int32_t)sample);
    expect_i("clock unsigned interval", elapsed, 25000);
    expect_i("clock raw rate", fps, 40);
    expect_i("clock scale", scale, 40);
    expect_i("clock prior scale", prior, 20);
    expect_i("clock ticks", ticks, 1);
    expect_i("clock count wrap", count, 0);
    expect_i("clock 60Hz units", fc_bits(frames), 0x3FC00000);
    expect_i("clock seconds", fc_bits(seconds), 0x3CCCCCCD);

    /* A false BOOL affects the next sample. The repeated timestamp
     * uses the display interval immediately, with integer truncation. */
    ow_frame_clock_update(&g, &ops);
    expect_i("clock QPC flag cleared", flag, 0);
    expect_i("clock no immediate tick", fc_tick_calls, 0);
    expect_i("clock duplicate interval", elapsed, 14285);
    expect_i("clock duplicate scale", scale, 70);
    expect_i("clock duplicate prior", prior, 40);
    expect_i("clock duplicate frames", fc_bits(frames), 0x3F5B6AE8);
    expect_i("clock duplicate seconds", fc_bits(seconds), 0x3C6A0BA2);

    baseline = 0u - 3000u;
    cap = 120;
    ow_frame_clock_update(&g, &ops);
    expect_i("clock QPC reads", fc_qpc_calls, 2);
    expect_i("clock tick reads", fc_tick_calls, 1);
    expect_i("clock tick sample", sample, 2000);
    expect_i("clock wrap interval", elapsed, 5000);
    expect_i("clock raw above cap", fps, 200);
    expect_i("clock upper cap", scale, 120);
    expect_i("clock minimum ticks", ticks, 1);
    expect_i("clock prior survived", prior, 70);

    baseline = 2001;
    ow_frame_clock_update(&g, &ops);
    expect_i("clock unsigned long interval", (int32_t)elapsed, -1);
    expect_i("clock long raw rate", fps, 0);
    expect_i("clock lower floor", scale, 12);
    expect_i("clock floor ticks", ticks, 5);
    expect_i("clock frames uncapped", fc_bits(frames), 0x487BA882);
    expect_i("clock seconds capped", fc_bits(seconds), 0x3F000000);

    baseline = 2000u - 100000u;
    cap = 8;
    ow_frame_clock_update(&g, &ops);
    expect_i("clock low display raw", fps, 10);
    expect_i("clock cap below floor", scale, 8);
    expect_i("clock low display ticks", ticks, 8);
    expect_i("clock total after wrap", count, 4);
}

static void sound_request_cases(void)
{
    uint8_t buf[54], channels[3] = { 0, 2, 0xFA };
    int i;
    memset(buf, 0xA5, sizeof buf);
    expect_i("reset request", ow_sound_request_reset(buf + 1), 0);
    for (i = -1; i <= 52; ++i) {
        int v = 0xA5;
        if ((i >= 0 && i < 24) || (i >= 0x24 && i < 0x28))
            v = 0xFF;
        if (i >= 0x28 && i <= 0x30)
            v = 0;
        expect_i("sound request byte", buf[i + 1], v);
    }
    expect_i("muted AL", ow_sound_channel_state(0x12345678, 2, 1, 1, NULL),
             0x12345600);
    expect_i("no session AL", ow_sound_channel_state(-1, 2, 0, 0, NULL), -256);
    expect_i("channel high bit", ow_sound_channel_state(0x12345678, 2, 0, -1,
             channels), 0x123456FA);
    expect_i("channel raw byte", ow_sound_channel_state(0, 1, 0, 1, channels), 2);
}

static void frame_rate_cases(void)
{
    expect_i("fps prior cap", ow_frame_rate(0, 70), 70);
    expect_i("fps cap zero", ow_frame_rate(0, 0), 1);
    expect_i("fps signed cap", ow_frame_rate(0, -7), 1);
    expect_i("fps minimum interval", ow_frame_rate(1, 35), 1000000);
    expect_i("fps truncate", ow_frame_rate(16667, 70), 59);
    expect_i("fps low end", ow_frame_rate(1000001, 35), 1);
    expect_i("fps unsigned interval", ow_frame_rate(0xFFFFFFFFu, 35), 1);
}

static void actionflags_cases(void)
{
    static const uint8_t readable[] = {
        1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 0..12 */
        0, 0, 0, 0, 0, 0, 0,                   /* 13..19 */
        1, 1, 1, 1, 1,                         /* 20..24 */
        0, 0, 0,                               /* 25..27 */
        1, 1, 1, 1, 1, 0                       /* 28..33 */
    };
    uint32_t data[68], expected[68], gate[3];
    uint8_t *flags = (uint8_t *)(data + 1);
    int32_t r;
    int i, bad = 0;

    memset(data, 0xA5, sizeof data);
    memcpy(expected, data, sizeof data);
    for (i = 1; i <= 28; i++)
        expected[i] = 0;
    expect_i("action reset return", ow_action_flags_reset(flags), 0x70);
    expect_i("action reset span", memcmp(expected, data, sizeof data), 0);
    data[1] = expected[1] = 0x1234;
    for (i = 62; i <= 66; i++)
        expected[i] = 0;
    expect_i("action extra return", ow_action_flags_reset_extra(flags), 0x84);
    expect_i("action extra span", memcmp(expected, data, sizeof data), 0);

    for (i = 0; i < (int)sizeof readable; i++)
        data[1 + i] = 0x12340000u + (uint32_t)i;
    for (i = 0; i < (int)sizeof readable; i++) {
        r = ow_action_flag_get(i, flags);
        if (r != (readable[i] ? 0x12340000 + i : 0))
            bad++;
    }
    expect_i("action read ranges", bad, 0);
    expect_i("action negative ID", ow_action_flag_get(-1, flags), 0);
    expect_i("action unmasked ID", ow_action_flag_get(0x100, flags), 0);
    r = ow_action_flag_enable(13, flags);
    expect_i("action enable retains ID",
             r == 13 && data[14] == 1 && !ow_action_flag_get(13, flags), 1);
    r = ow_action_flag_set(25, -3, flags);
    expect_i("action set hidden slot",
             r == 1 && data[26] == 1 && !ow_action_flag_get(25, flags), 1);
    r = ow_action_flag_set(28, 0x100, flags);
    expect_i("action full EDX truth", r == 1 && data[29] == 1 &&
             ow_action_flag_get(28, flags) == 1, 1);
    r = ow_action_flag_set(28, 0, flags);
    expect_i("action clear slot", !r && !data[29] &&
             data[28] == 0x1234001B && data[30] == 0x1234001D, 1);

    gate[0] = gate[2] = 0xF00D;
    r = ow_action_gate_set(-514, (uint8_t *)(gate + 1));
    expect_i("action gate exact dword", r == -514 &&
             (int32_t)gate[1] == -514 && gate[0] == 0xF00D &&
             gate[2] == 0xF00D, 1);
    r = ow_action_gate_set(0, (uint8_t *)(gate + 1));
    expect_i("action gate clear", !r && !gate[1], 1);
}

static int32_t mstart_hwnd, mstart_playing, mstart_status, mstart_scaled;
static const char *mstart_reply, *mstart_command;
static int32_t mstart_before;

static void mstart_format(char *out, const char *fmt, int32_t value)
{
    expect_i("movie volume format", strcmp(fmt, "setaudio mov volume to %i"), 0);
    mstart_scaled = value;
    sprintf(out, "setaudio mov volume to %i", (int)value);
}

static int32_t mstart_cmd(const char *command, char *reply, uint32_t size,
                          int32_t hwnd)
{
    if (reply) {
        pump_note('Q');
        expect_i("movie mode query", strcmp(command, "status mov mode"), 0);
        expect_i("movie reply size", size, 0x80);
        expect_i("movie query HWND", hwnd, 0);
        if (!mstart_status)
            strcpy(reply, mstart_reply);
        return mstart_status;
    }
    expect_i("movie no output", size, 0);
    if (!strncmp(command, "setaudio", 8)) {
        pump_note('V');
        expect_i("movie volume command", strcmp(command,
                 mstart_scaled == -10 ? "setaudio mov volume to -10"
                                       : "setaudio mov volume to 670"), 0);
        expect_i("movie volume HWND", hwnd, 0);
        mstart_hwnd = 44; /* play must still notify the original window */
        return -19;
    }
    if (!strcmp(command, "pause mov")) {
        pump_note('P');
        expect_i("movie flag before pause", mstart_playing, mstart_before);
        expect_i("movie pause HWND", hwnd, 0);
        return -21;
    }
    pump_note('C');
    expect_i("movie control command", strcmp(command, mstart_command), 0);
    if (!strncmp(command, "play ", 5)) {
        expect_i("movie cached HWND", hwnd, 33);
        expect_i("movie flag before play", mstart_playing, mstart_before);
    } else {
        expect_i("movie seek/step HWND", hwnd, 0);
        expect_i("movie paused before seek/step", mstart_playing, 0);
    }
    return -23;
}

static int32_t mstart_compare(const char *a, const char *b)
{
    pump_note('L');
    expect_i("movie compare response", strcmp(a, mstart_reply), 0);
    expect_i("movie compare target", strcmp(b, "stopped"), 0);
    return strcmp(a, b);
}

static int32_t mstart_regs(uint32_t va, ow_cb_args *a)
{
    pump_note('M');
    expect_i("movie pump VA", va, 0x4D98D4);
    expect_i("movie pump EAX", a->eax, -19);
    expect_i("movie pump EBX", a->ebx, 1);
    return 8;
}

static void movie_start_cases(void)
{
    static const ow_mci_ops mci = { mstart_cmd, mstart_format, mstart_compare };
    static const ow_sound_ops ops = { mstart_regs };
    static const struct {
        char op;
        int32_t arg, before, after, result;
        const char *trace, *command;
    } cases[] = {
        { 'p', 0,       9, 0, -21, "VP",  "" },
        { 'p', 1,       0, 1, -23, "VMC", "play mov window notify" },
        { 'p', 2,       0, 1, -23, "VC",  "play mov reverse window notify" },
        { 'p', 0x10001, 7, 7, -19, "V",   "" },
        { 's', 0x10000, 1, 0, -23, "VPC", "seek mov to start" },
        { 's', 1,       0, 0, -23, "C",   "seek mov to end" },
        { 's', -1,      3, 0, 65535, "VP", "" },
        { 't', 0x10001, 2, 0, -23, "VPC", "step mov by 1" },
        { 't', 2,       0, 0, -23, "C",   "step mov reverse by 1" }
    };
    ow_movie_control g;
    int32_t volume = 67, r;
    unsigned i;
    g.window = (const uint8_t *)&mstart_hwnd;
    g.playing = &mstart_playing;
    g.volume = &volume;
    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        pump_len = 0;
        mstart_before = mstart_playing = cases[i].before;
        mstart_command = cases[i].command;
        mstart_hwnd = 33;
        if (cases[i].op == 'p')
            r = ow_movie_start(cases[i].arg, &g, &mci, &ops);
        else if (cases[i].op == 's')
            r = ow_movie_seek(cases[i].arg, &g, &mci);
        else
            r = ow_movie_step(cases[i].arg, &g, &mci);
        expect_i("movie command order", strcmp(pump_trace, cases[i].trace), 0);
        expect_i("movie command result", r, cases[i].result);
        expect_i("movie playing after", mstart_playing, cases[i].after);
    }
    expect_i("movie volume wrap", ow_movie_volume(0x7FFFFFFF, &mci), -19);
    expect_i("movie scaled signed value", mstart_scaled, -10);
    pump_len = 0;
    mstart_reply = "stopped";
    mstart_status = 0;
    expect_i("movie stopped", ow_movie_stopped(&mci), 1);
    mstart_reply = "playing";
    expect_i("movie playing", ow_movie_stopped(&mci), 0);
    mstart_status = 0x123456;
    expect_i("movie mode error", ow_movie_stopped(&mci), 0x123456);
    expect_i("movie skips compare on error", strcmp(pump_trace, "QLQLQ"), 0);
}

/* 0x5009E8. Reuse the pump trace and its 32-bit window fixture.
 * C/P = clear/poll, W/D = wait/pump, SXE = Space/Escape/Enter,
 * LMR = left/middle/right mouse. */
static int32_t mw_playing, mw_skip_key;
static int mw_case, mw_waits, mw_pumps, mw_reads;

static int32_t mw_wait(void)
{
    pump_note('W');
    if (++mw_waits > 4) {
        expect_i("movie exceeded scripted waits", mw_waits, 0);
        mw_playing = 0;
        return 0;
    }
    if (mw_case == 1 && mw_waits <= 2)
        return mw_waits == 1 ? 0 : 2;
    if (mw_case == 5) {
        mw_playing = 2;
        return 0;
    }
    return 1;
}

static int32_t mw_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4CDC24) {
        pump_note('C');
        return 42;
    }
    if (va == 0x4CDD80) {
        pump_note('P');
        expect_i("movie poll after clear", a->eax, 42);
        return 0;
    }
    expect_i("movie pump VA", va, 0x4D98D4);
    pump_note('D');
    ++mw_pumps;
    /* A stop in the first pump cannot bypass reactivation. */
    if (mw_case == 2 || mw_case == 4)
        mw_playing = 0;
    if (mw_case == 3)
        mw_playing = 3;
    pump_window[14] = (mw_case == 1 || mw_case == 2) && mw_pumps == 1
                    ? 0 : 2;
    return 0;
}

static int16_t mw_key(int32_t key)
{
    switch (key) {
    case 0x20: pump_note('S'); break;
    case 0x1B: pump_note('X'); break;
    case 0x0D: pump_note('E'); break;
    case 1:    pump_note('L'); break;
    case 4:    pump_note('M'); break;
    case 2:    pump_note('R'); break;
    default:   pump_note('?'); break;
    }
    if (++mw_reads <= 6)
        return 1; /* pending presses must be discarded */
    if (mw_case == 2 && (key == 0x1B || key == 0x20))
        return (int16_t)0x8001u;
    if (mw_case == 1 && mw_waits == 4 && key == 4)
        return 1;
    if (mw_case == 6 && key == mw_skip_key)
        return 1;
    return (int16_t)0x8000u; /* held alone cannot skip */
}

static void mw_check(int which, int32_t allow, int32_t start,
                     int32_t result, int32_t final_state, const char *trace)
{
    static const ow_sound_ops ops = { mw_regs };
    int32_t r;
    mw_case = which;
    mw_playing = start;
    mw_waits = mw_pumps = mw_reads = pump_len = 0;
    pump_window[14] = 1;
    r = ow_movie_wait(allow, &mw_playing, (const uint8_t *)pump_window,
                      mw_wait, mw_key, &ops);
    expect_i("movie wait return", r, result);
    expect_i("movie playback state", mw_playing, final_state);
    expect_str("movie wait event order", pump_trace, trace);
}

static void movie_wait_cases(void)
{
    static const uint8_t skip[] = { 0x20, 0x0D, 1, 4, 2, 0x1B };
    unsigned i;
    mw_check(0, 1, 2, 0, 2, "CPSXELMRC");
    /* WaitMessage returns 0, 2, 1, 1. First active sample is held. */
    mw_check(1, 1, 1, 1, 0, "CPSXELMRWWWDDSELMRXWDSELMRXC");
    mw_check(2, 1, 1, 2, 0, "CPSXELMRWDDSELMRXC");
    mw_check(3, 2, 1, 0, 3, "CPSXELMRWDC");
    mw_check(4, 1, 1, 0, 0, "CPSXELMRWDSELMRXC");
    mw_check(5, 1, 1, 0, 2, "CPSXELMRWC");
    for (i = 0; i < sizeof skip; ++i) {
        mw_skip_key = skip[i];
        mw_check(6, 1, 1, mw_skip_key == 0x1B ? 2 : 1, 0,
                 "CPSXELMRWDSELMRXC");
    }
}

/* Drive the complete 0x500764 command sequence with an in-memory
 * MCI device. Record the alias state as observed by callbacks. */
static int32_t mp_state[4], mp_window, mp_volume, mp_child, mp_mode;
static int32_t mp_device_error, mp_alias_error, mp_play_error, mp_query_error;
static int32_t mp_wait, mp_allow, mp_join_error, mp_bad_reply, mp_still_playing;
static int mp_open_count, mp_flush_count;
static ow_ff_search_dirs mp_dirs;
static const ow_movie_globals mp_globals = {
    mp_state, &mp_child, &mp_volume, (const uint8_t *)&mp_window, &mp_dirs
};

static void mp_open_format(char *out, const char *path, int32_t parent)
{
    expect_i("movie cached parent", parent, 73);
    sprintf(out, "open %s", path);
}

static void mp_place_format(char *out, int32_t x, int32_t y, int32_t w, int32_t h)
{
    sprintf(out, "place %d %d %d %d", (int)x, (int)y, (int)w, (int)h);
}

static void mp_error(int32_t code, char *text, uint32_t size)
{
    pump_note('E');
    expect_i("movie status error", code, 55);
    expect_i("movie error size", size, 1);
    text[0] = 0;
}

static int32_t mp_cmd(const char *s, char *reply, uint32_t size, int32_t hwnd)
{
    if (!strcmp(s, "open avivideo")) {
        pump_note('D');
        return mp_device_error;
    }
    if (!strncmp(s, "open ", 5)) {
        pump_note('O');
        ++mp_open_count;
        expect_str("movie name", s, mp_open_count == 1 ?
                   "open demo.avi" : "open sub/demo.avi");
        if (mp_alias_error)
            mp_window = 81;
        return mp_alias_error && (mp_open_count == 1 || mp_alias_error == 2);
    }
    if (!strcmp(s, "where mov source")) {
        pump_note('R');
        expect_i("movie source size", size, 256);
        if (!mp_bad_reply)
            strcpy(reply, "   -3  0   320  200  ");
        return mp_bad_reply;
    }
    if (!strncmp(s, "place ", 6)) {
        pump_note('P');
        expect_str("movie destination", s,
                   mp_bad_reply ? "place 3 5 0 15" : "place 3 5 640 30");
        return 8; /* ignored */
    }
    if (!strcmp(s, "window mov state show")) {
        pump_note('S');
    } else if (!strcmp(s, "status mov window handle")) {
        pump_note('H');
        expect_i("movie handle size", size, 256);
        strcpy(reply, "456");
        return mp_query_error;
    } else if (!strncmp(s, "setaudio ", 9)) {
        pump_note('V');
        expect_str("movie volume", s, "setaudio mov volume to 80");
    } else if (!strcmp(s, "play mov window notify")) {
        pump_note('N');
        expect_i("movie parent at notify", hwnd, mp_alias_error ? 81 : 73);
        return mp_play_error;
    } else if (!strcmp(s, "seek mov to end")) {
        pump_note('K');
    } else if (!strcmp(s, "pause mov")) {
        pump_note('A');
    } else if (!strcmp(s, "close mov")) {
        pump_note('C');
        expect_i("movie alias still owned", mp_state[1], 1);
    } else if (!strcmp(s, "close avivideo")) {
        pump_note('X');
        expect_i("movie device flag before close", mp_state[3], 0);
        expect_i("movie flags before close", mp_state[0] | mp_state[1], 0);
    } else
        expect_i("unexpected movie command", 1, 0);
    return 0;
}

static int32_t mp_regs(uint32_t va, ow_cb_args *a);
static const ow_sound_ops mp_ops = { mp_regs };
static const ow_mci_ops mp_mci = { mp_cmd, mstart_format, mstart_compare };
static const ow_movie_format mp_fmt = { mp_open_format, mp_place_format, mp_error };

static int32_t mp_regs(uint32_t va, ow_cb_args *a)
{
    switch (va) {
    case 0x4E729C: return mp_mode;
    case 0x4E7B10: pump_note('G'); return -2;
    case 0x4CDC24: pump_note('F'); return 0;
    case 0x500340:
        return ow_movie_open((const char *)(uintptr_t)a->eax, a->edx, a->ebx,
                             a->ecx, a->stack[0], &mp_globals, &mp_fmt,
                             &mp_mci, &mp_ops);
    case 0x4CEC10:
        pump_note('J');
        expect_i("movie path size", a->edx, 300);
        if (!mp_join_error)
            sprintf((char *)(uintptr_t)a->eax, "%s/%s",
                    (const char *)(uintptr_t)a->ebx, (const char *)(uintptr_t)a->ecx);
        return mp_join_error;
    case 0x5001E4:
        return ow_movie_place(a->eax, a->edx, a->ebx, a->ecx, mp_state,
                              &mp_fmt, &mp_mci, &mp_ops);
    case 0x4E72C8: return 640;
    case 0x4E72D4: return 480;
    case 0x4F396B:
        expect_str("movie handle string", (const char *)(uintptr_t)a->eax, "456");
        return 456;
    case 0x5023B0:
        pump_note('B');
        expect_i("movie error resource", a->stack[0], 2);
        return 0;
    case 0x4D98D4: pump_note('M'); return 0;
    case 0x5009E8:
        pump_note('W');
        mp_allow = a->eax;
        expect_i("movie waiting", ow_movie_playing(mp_state), 1);
        if (!mp_still_playing)
            expect_i("movie notify result", ow_movie_finished(33, mp_state), 33);
        return mp_wait;
    default:
        expect_i("unexpected movie helper", va, 0);
        return -1;
    }
}

static int32_t mp_run(int32_t flags)
{
    return ow_movie_play("demo.avi", 3, 5, -1, 15, flags, &mp_globals,
                         &mp_mci, &mp_ops);
}

static void mp_reset(void)
{
    memset(mp_state, 0, sizeof mp_state);
    mp_volume = 8;
    mp_window = 73;
    mp_mode = 0x100;
    mp_device_error = mp_alias_error = mp_play_error = mp_query_error = 0;
    mp_wait = mp_join_error = mp_bad_reply = mp_still_playing = 0;
    mp_open_count = mp_child = pump_len = 0;
    pump_trace[0] = 0;
    mp_allow = -1;
    mp_dirs.count = 1;
    mp_dirs.dirs[0] = "sub";
    (void)ow_movie_scaling(1, mp_state);
}

static int32_t mp_flush_regs(uint32_t va, ow_cb_args *a)
{
    static const uint32_t order[] = { 0x4DCFD0, 0x4F3AFC, 0x4E5D08, 0x4DD008 };
    expect_i("movie flush order", va, order[mp_flush_count & 3]);
    expect_i("movie flush EAX", a->eax, 0x400 + mp_flush_count);
    return 0x400 + ++mp_flush_count;
}

static void movie_play_cases(void)
{
    static const ow_sound_ops flush = { mp_flush_regs };
    uint8_t records[1026];
    int i, bad = 0;
    mp_flush_count = 0;
    memset(records, 0x44, sizeof records);
    expect_i("movie flush result", ow_input_flush(records + 1, &flush), 0x404);
    for (i = 0; i < 1026; ++i)
        if (records[i] != (i < 1025 && i % 8 == 1 ? 0 : 0x44))
            ++bad;
    expect_i("movie flush stride", bad, 0);

    mp_reset();
    expect_i("movie natural end", mp_run(7), 0);
    expect_str("movie full sequence", pump_trace, "GDFORPSHVMNWKCX");
    expect_i("movie natural final", mp_child == 456 && mp_allow == 1 &&
             mp_state[2] == 1 && !mp_state[3], 1);
    mp_reset();
    mp_mode = 1;
    mp_state[3] = 1;
    expect_i("movie D3D skips all", mp_run(7) == 0 && mp_state[3] == 1, 1);
    expect_str("movie no commands", pump_trace, "");
    mp_reset();
    mp_device_error = 1;
    (void)mp_run(7);
    expect_str("movie open failure", pump_trace, "GD");
    mp_reset();
    mp_alias_error = 1;
    mp_wait = 2;
    expect_i("movie Escape", mp_run(7), 2);
    expect_str("movie directory fallback", pump_trace, "GDFOJORPSHVMNWCX");
    mp_reset();
    mp_state[1] = mp_state[3] = 1;
    mp_still_playing = 1;
    (void)mp_run(0x12);
    expect_i("movie disable skip", mp_allow, 0);
    expect_str("movie pause before seek", pump_trace, "FCORPSHVMNWVAKC");
    expect_i("movie device retained", mp_state[3], 1);
    mp_reset();
    mp_play_error = 1;
    (void)mp_run(3);
    expect_i("movie failed play retains flags", mp_state[0] && mp_state[1], 1);
    (void)mp_run(4);
    expect_str("movie separate close", pump_trace, "GDFORPSHVMNCX");
    mp_reset();
    mp_query_error = 55;
    (void)mp_run(7);
    expect_str("movie status failure", pump_trace, "GDFORPSHEBX");
    mp_reset();
    mp_alias_error = 2;
    mp_join_error = 1;
    (void)mp_run(7);
    expect_str("movie failed join", pump_trace, "GDFOJX");
    mp_reset();
    mp_bad_reply = 1;
    mp_state[2] = 2;
    (void)mp_run(7);
    expect_str("movie missing dimensions", pump_trace, "GDFORPSHVMNWKCX");
}

static void frame_state_cases(void);
static void local_hud_cases(void);
static void sound_frame_cases(void);
static void impact_cases(void);
static void track_cases(void);
static void object_frame_cases(void);
static void dispatch_cases(void);
static void sound_queue_cases(void);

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

    tree_cases();
    message_pump_cases();
    frameclock_cases();
    sound_request_cases();
    sound_queue_cases();
    frame_state_cases();
    local_hud_cases();
    sound_frame_cases();
    impact_cases();
    track_cases();
    object_frame_cases();
    dispatch_cases();
    frame_rate_cases();
    actionflags_cases();
    movie_start_cases();
    movie_wait_cases();
    movie_play_cases();
    binding_cases();
    sequence_cases();
    raw_key_cases();
    keyboard_cases();
    input_pointer_cases();
    joystick_cases();
    input_poll_cases();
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
    ui170_cases();
    rules169_cases();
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
    snd171_cases();
    cleanup171_cases();
    mission172_cases();
    mission173_cases();
    mission174_cases();
    mission175_cases();
    mission176_cases();
    mission177_cases();
    mission178_cases();
    mission179_cases();
    mission180_cases();
    mission181_cases();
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
static int32_t ms_sound = 111, ms_netst;
static uint8_t ms_display[0x74], ms_session[0x64];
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
static void ms_call0(uint32_t va)
{
    if (va == 0x46D580)
        ms_tok("display:%d;", (int)get32(ms_display, 0x6C));
    ms_tok("c0:%x;", (unsigned)va);
}
static int32_t ms_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4DA91C)
        ms_tok("session:%d;", (int)get32(ms_session, 0x5C));
    if (va == 0x4EED54)
        ms_tok("display:%d;", (int)get32(ms_display, 0x6C));
    if (va == 0x4EE4AC || va == 0x4EED54)
        ms_tok("r:%x,%s,%d,%d,%d;", (unsigned)va,
               a->eax == MSG.display ? "D" : "?",
               (int)a->edx, (int)a->ebx, (int)a->ecx);
    else if (va == 0x4EC950)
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
    memset(ms_display, 0x55, sizeof ms_display);
    memset(ms_session, 0x55, sizeof ms_session);
    MSG.display = (int32_t)(uintptr_t)ms_display;
    ms_netst = (int32_t)(uintptr_t)ms_session;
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
        "c0:46d844;r:4ee4ac,D,1,0,0;display:1;c0:46d580;"
        "assets;units;r:4ec950,W;"
        "ramps:1|STRUCTS\\oasis05.GPC|STRUCTS\\oasis05.RPC;c0:435668;"
        "session:3;r:4da91c,444,0,0,0;r:4b3544,111,rpc;"
        "r:4b34e4,111,-5,300,0;r:4b63b4,111,oasis04;run;c0:4d3f64;"
        "c0:46d6b8;r:4ee4ac,D,0,300,16;display:0;"
        "r:4eed54,D,640,480,16;r:4b3544,111,0,26,0;"
        "r:4b679c,111,1,26,0;r:4b34e4,111,1,26,0;session:1;"
        "r:4da91c,444,0,0,0;");
    expect_i("display preceding field", get32(ms_display, 0x68), 0x55555555);
    expect_i("display following field", get32(ms_display, 0x70), 0x55555555);
    expect_i("session preceding field", get32(ms_session, 0x58), 0x55555555);
    expect_i("session following field", get32(ms_session, 0x60), 0x55555555);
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
static int32_t packet_result, packet_calls, packet_device;
static uint32_t packet_va;
static ow_sound_packet packet_seen;
static int32_t test_packet(uint32_t addr, int32_t device,
                           const uint8_t *request)
{
    ++packet_calls;
    packet_va = addr;
    packet_device = device;
    memcpy(&packet_seen, request, sizeof packet_seen);
    return packet_result;
}

static int32_t mixer_calls, mixer_session;
static uint8_t mixer_disabled;
static int32_t test_done(int32_t session, int32_t index)
{
    expect_i("mixer query order", index, mixer_calls++);
    expect_i("mixer current session", session, mixer_session);
    if (index == 17)
        mixer_session = 113;
    if (index == 19)
        mixer_disabled = 1;
    return index >= 17 ? 0x100 : 0;
}

static void sound_queue_cases(void)
{
    ow_sound_packet request;
    uint8_t *r = (uint8_t *)&request;
    uint32_t *w = request.word;
    int32_t device = 0x12345678, slots[20][2], i;
    ow_sound_queue q;
    uint8_t object[112], active[20];
    int32_t records[20][4], available;
    ow_sound_channels m;
    q.request = r;
    q.slots = slots;
    q.device = &device;
    q.ops = &snd_ops;
    q.send_packet = test_packet;
    memset(slots, 0, sizeof slots);
    memset(r, 0x51, sizeof request);
    expect_i("sound copy size", sizeof request, 52);
    expect_i("sound init", ow_sound_queue_init(&q), 20);
    expect_i("reset preserves middle", w[6], 0x51515151);
    expect_i("reset preserves padding", w[12], 0x51515100);
    expect_i("count empty", ow_sound_count_id(&q, -1), 20);
    slots[0][0] = slots[4][0] = slots[6][0] = 74;
    slots[4][1] = slots[6][1] = 3;
    expect_i("empty after first", ow_sound_first_empty(&q), 1);
    w[0] = 74;
    packet_result = 0x77889900;
    expect_i("update literal minus one", ow_sound_update(&q), packet_result);
    expect_i("update device", packet_device, device);
    expect_i("update index", packet_seen.word[5], 0);
    expect_i("update padding", packet_seen.word[12], 0x51515100);
    expect_i("update reset", w[5], -1);
    w[0] = 74;
    w[1] = 99;
    expect_i("update miss", ow_sound_update(&q), 160);
    expect_i("update miss skips", packet_calls, 1);
    w[0] = 74;
    w[1] = 3;
    expect_i("submit hit before limit", ow_sound_submit(&q, 0), packet_result);
    expect_i("update address", packet_va, 0x4D1448);
    expect_i("first matching key", packet_seen.word[5], 4);
    w[0] = 74;
    w[4] = 3;
    expect_i("limit equality", ow_sound_submit(&q, 0), -1);
    w[0] = 74;
    expect_i("negative limit", ow_sound_submit(&q, 0), -1);
    expect_i("limit skips", packet_calls, 2);
    w[0] = 74;
    w[4] = 4;
    expect_i("wildcard allocation", ow_sound_submit(&q, 0), -1);
    expect_i("allocate address", packet_va, 0x4D0BAC);
    expect_i("allocate index", packet_seen.word[5], 1);
    expect_i("allocate AL zero", slots[1][0], -1);
    packet_result = 0x123401;
    w[0] = 74;
    w[1] = 81;
    w[4] = 4;
    expect_i("allocate returns minus one", ow_sound_submit(&q, 0), -1);
    expect_i("allocate id", slots[1][0], 74);
    expect_i("allocate key", slots[1][1], 81);
    w[0] = 74;
    w[1] = 3;
    w[5] = 18;
    expect_i("stop residue", ow_sound_stop_request(&q, 7), (int32_t)0xFFFF00FFu);
    expect_i("stop address", packet_va, 0x4D1870);
    expect_i("stop preserves slot", packet_seen.word[5], 18);
    expect_i("stop clears key", slots[4][1], -1);
    expect_i("stop first only", slots[6][0], 74);
    w[0] = 75;
    expect_i("stop miss", ow_sound_stop_request(&q, 7), 7);
    w[0] = 74;
    expect_i("stop all", ow_sound_stop_request(&q, 7), packet_result);
    expect_i("stop three more packets", packet_calls, 8);
    expect_i("stop all cleared", ow_sound_count_id(&q, -1), 20);
    for (i = 0; i < 20; ++i)
        slots[i][0] = 10 + i;
    w[0] = 100;
    w[4] = 5;
    expect_i("table full", ow_sound_submit(&q, 0), -1);
    expect_i("full skips", packet_calls, 8);
    ow_sound_queue_init(&q);
    slots[0][0] = 80;
    slots[8][0] = 81;
    slots[19][0] = 82;
    slots[19][1] = 2;
    w[0] = 80;
    w[4] = 3;
    r[0x30] = 8;
    snd_pos = snd_ncalls = 0;
    snd_retq[1] = 1;
    snd_retq[2] = 256;
    expect_i("stop then sweep", ow_sound_submit(&q, 0), -1);
    expect_i("stop reset prevents requeue", packet_calls, 9);
    expect_i("refresh plus occupied", snd_ncalls, 3);
    expect_i("refresh first", snd_va[0], 0x4D1DD4);
    expect_i("channel second", snd_va[1], 0x4D1BD0);
    expect_i("skip empty", snd_edx[1], 8);
    expect_i("last channel", snd_edx[2], 19);
    expect_i("active retained", slots[8][0], 81);
    expect_i("AL zero clears", slots[19][1], -1);
    w[0] = 28;
    expect_i("flush", ow_sound_flush_slots(&q, 15), 160);
    expect_i("flush channel", snd_edx[3], 15);
    expect_i("flush does not reset", w[0], 28);
    expect_i("flush all", ow_sound_count_id(&q, -1), 20);

    m.active = active;
    m.records = records;
    m.session = &mixer_session;
    m.disabled = &mixer_disabled;
    m.available = &available;
    m.done = test_done;
    memset(records, 0xFF, sizeof records);
    memset(active, 3, sizeof active);
    memset(object, 0x71, sizeof object);
    records[17][0] = 27;
    records[17][2] = 4;
    records[19][2] = 7;
    available = 44;
    expect_i("sessionless", ow_sound_refresh(object, &m), (int32_t)(uintptr_t)object);
    expect_i("sessionless count", available, 44);
    expect_i("sessionless flags", active[0], 3);
    mixer_session = 112;
    expect_i("refresh last logical", ow_sound_refresh(object, &m), 7);
    expect_i("all records", mixer_calls, 20);
    expect_i("completed until disabled", available, 2);
    expect_i("done record erased", records[17][0], -1);
    expect_i("logical released", active[4], 0);
    expect_i("logical retained", active[7], 1);
    expect_i("device reset", object[0x6B], 0);
    expect_i("device adjacent", object[0x6C], 0x71);
    ow_sound_refresh(object, &m);
    expect_i("disabled skips", mixer_calls, 20);
    snd_pos = snd_ncalls = 0;
    memset(snd_retq, 0, sizeof snd_retq);
}

static uint8_t dispatch_unit[0xE8], dispatch_records[0x1C60];
static uint8_t *dispatch_live;
static int dispatch_player_case, dispatch_n;
static uint32_t dispatch_va[12];
static ow_cb_args dispatch_args[12];

static int32_t dispatch_fake(uint32_t addr, ow_cb_args *a)
{
    if (dispatch_n < 12) {
        dispatch_va[dispatch_n] = addr;
        dispatch_args[dispatch_n] = *a;
    }
    ++dispatch_n;
    switch (addr) {
    case 0x4117F0:
        return (int32_t)(uintptr_t)dispatch_unit;
    case 0x472714:
        return (int32_t)(uintptr_t)dispatch_records;
    case 0x4CC53C:
        return 0x24FFFF;
    case 0x414E88:
        dispatch_unit[0xA5] = 1;
        dispatch_live[0x361] ^= 1;
        return 0;
    case 0x4159AC:
        if (dispatch_player_case == 1) {
            uint16_t *p = (uint16_t *)dispatch_live;
            expect_i("wrapped y before clamp", (int16_t)p[0x166 / 2], -768);
            expect_i("wrapped x before clamp", p[0x164 / 2], 768);
            p[0x166 / 2] = 81;
            p[0x164 / 2] = 23;
            p[0x560 / 2] = 7;
            p[0x568 / 2] = 8;
        }
        return 0x12345678;
    default:
        return 57;
    }
}

static uint8_t pause_sample[2], objective_pause;
static int sample_pos, pause_menu, pause_resumes;

static int32_t pause_read(uint32_t addr, ow_cb_args *a)
{
    (void)a;
    if (addr == 0x4F3858) {
        if (sample_pos >= 2) {
            expect_i("extra pause sample", sample_pos, -1);
            return 0;
        }
        return 0x123400 | pause_sample[sample_pos++];
    }
    if (addr == 0x46CFEC)
        return pause_menu;
    if (addr == 0x484E94) {
        ++pause_resumes;
        return 0;
    }
    expect_i("resume clock", addr, 0x4CC318);
    expect_i("resume first clears pause", objective_pause, 0);
    return 0x81234567u;
}

static void frame_state_cases(void)
{
    const ow_mission_run_ops poll = { pause_read, NULL, NULL };
    const ow_sound_ops clock_ops = { pause_read };
    static ow_mission_run_globals g;
    static uint8_t lb[8], st[20], session[0x297C];
    int32_t baseline, before, current = 35, ticks;
    uint32_t frame = 0xFFFFFFFEu;
    int16_t dt = -19;
    uint8_t flag = 0x81;
    uint64_t pair;
    expect_i("pause AL", ow_input_pause_key(0x76543210, &flag), 0x76543281);
    expect_i("clear AH", ow_player_setup_flag(0x76543210, &flag, 0), 0x76540010);
    expect_i("disabled flag", flag, 0);
    expect_i("keep AH", ow_player_setup_flag(0x76543210, &flag, 1), 0x76543210);
    expect_i("enabled flag", flag, 1);
    expect_i("negative player", ow_player_body(-1, 0x5000), 0x760);
    objective_pause = 1;
    expect_i("objective resume", ow_triggers_resume(&objective_pause, &baseline,
             &clock_ops), 0x81234567u);
    expect_i("new baseline", baseline, 0x81234567u);
    put32(session, 0x2978, 0xABCDEF23u);
    pair = ow_session_exchange(session, 55);
    expect_i("exchange EDX", (int32_t)(pair >> 32), 0xABCDEF23u);
    expect_i("exchange EAX", (int32_t)pair, 0xABCDEF23u);
    expect_i("exchange stored", get32(session, 0x2978), 55);
    expect_i("latch ticks", ow_render_latch_frame(&before, &current,
             &ticks, &frame, &dt), -19);
    expect_i("latched previous", before, 35);
    expect_i("latched signed", ticks, -19);
    expect_i("even index", current, 0);
    ++frame;
    ow_render_latch_frame(&before, &current, &ticks, &frame, &dt);
    expect_i("latched previous zero", before, 0);
    expect_i("odd index", current, 1);

    g.lb = lb;
    g.st29 = st;
    /* Changing the second sample independently catches a cached AL. */
    pause_sample[0] = 0;
    pause_sample[1] = 1;
    ow_mission_pause_poll(&g, &poll);
    expect_i("pause reread", sample_pos, 2);
    expect_i("second held", get32(st, 16), 0);
    sample_pos = 0;
    pause_sample[0] = 1;
    pause_sample[1] = 0;
    ow_mission_pause_poll(&g, &poll);
    expect_i("second released", get32(st, 16), 1);
    sample_pos = 0;
    pause_menu = 1;
    ow_mission_pause_poll(&g, &poll);
    expect_i("menu inhibits pause", get32(lb, 0), 0);
    expect_i("armed one read", sample_pos, 1);
    expect_i("menu consumes press", get32(st, 16), 0);
    sample_pos = pause_menu = 0;
    put32(st, 16, 1);
    ow_mission_pause_poll(&g, &poll);
    expect_i("pause stored", get32(lb, 0), 1);
    sample_pos = 0;
    put32(st, 16, 1);
    ow_mission_pause_poll(&g, &poll);
    expect_i("resume stored", get32(lb, 0), 0);
    expect_i("resume once", pause_resumes, 1);
}

static uint8_t local_players[8 * 0x48E4], local_rect[8], local_packets[64];
static uint32_t local_target;
static int local_calls;

static int32_t local_hud_call(uint32_t va, ow_cb_args *a)
{
    uint8_t *p = local_players + 7 * 0x48E4;
    if (va == 0x4CC53C)
        return 0x1234FFFD;
    if (va == 0x474354) {
        expect_i("refresh record", a->eax, (int32_t)(uintptr_t)p);
        expect_i("refresh delta", a->edx, -3);
        expect_i("refresh offset", a->ebx, 7 * 0x48E4);
        expect_i("refresh ecx", a->ecx, 50);
        putw(p, 0x2A4, -11);
        putw(p, 0x2A6, 22);
        putw(p, 0x2A8, -33);
        ++local_calls;
        return 0;
    }
    if (va == 0x4E0704)
        return (int32_t)(uintptr_t)local_rect;
    if (va == 0x4F32C4) {
        expect_i("accepted packet", a->eax, (int32_t)(uintptr_t)
                 (local_packets + (local_calls == 0 ? 0 : 48)));
        return 70 + ++local_calls;
    }
    expect_i("local HUD target", va, local_target);
    p = local_players + (local_calls ? 6 : 1) * 0x48E4;
    expect_i("HUD local record", a->edx, (int32_t)(uintptr_t)p);
    expect_i("HUD local object", a->eax, (int32_t)(uintptr_t)(p + 0x56C));
    expect_i("HUD record end", a->ebx,
             (int32_t)(uintptr_t)(local_players + sizeof local_players));
    ++local_calls;
    return 0x13579BDF;
}

static void local_hud_cases(void)
{
    static const ow_sound_ops ops = { local_hud_call };
    static const uint32_t targets[] = { 0x442030, 0x4424E0, 0x441E48 };
    uint8_t *p = local_players + 7 * 0x48E4;
    uint8_t *hud = p + 0x56C;
    uint8_t view[20];
    uint64_t ret;
    int i;

    expect_i("no local preserves high bytes",
             ow_local_hud_pass(0x123456AA, local_players, 0x442030, &ops),
             0x12345600);
    local_players[0x48E4 + 16] = 1;
    local_players[4 * 0x48E4 + 16] = 1;
    put32(local_players + 4 * 0x48E4, 0, 7);
    local_players[6 * 0x48E4 + 16] = 1;
    for (i = 0; i < 3; ++i) {
        local_target = targets[i];
        local_calls = 0;
        expect_i("inactive last masks AL",
                 ow_local_hud_pass(0, local_players, local_target, &ops), 0x13579B00);
        expect_i("only active locals", local_calls, 2);
    }
    memset(local_players, 0, sizeof local_players);
    p[16] = 1;
    put32(p, 0, 0x11223344);
    expect_i("remote last returns kind",
             ow_local_hud_refresh(0, local_players, &ops), 0x11223344);
    put32(p, 0, 0);
    put32(hud, 0x14, -1);
    expect_i("clear HUD returns pointer",
             ow_local_hud_pass(0, local_players, 0x442024, &ops),
             (int32_t)(uintptr_t)(hud + 8));
    expect_i("clear HUD field", get32(hud, 0x14), 0);
    ret = ow_hud_set_triple(hud, 1, 2, 0x12345);
    expect_i("HUD owner edx", (int32_t)(ret >> 32),
             (int32_t)(uintptr_t)(hud + 0x33AC));
    expect_i("HUD triple low word", (uint16_t)ret, 0x2345);
    local_calls = 0;
    expect_i("refresh eax", ow_local_hud_refresh(0, local_players, &ops),
             (int32_t)(((uint32_t)(uintptr_t)(hud + 0x24BC) & 0xFFFF0000u)
                       | (uint16_t)-33));
    expect_i("refresh calls", local_calls, 1);
    expect_i("refresh reads x after callback", getw(hud, 0x24BC), -11);
    expect_i("refresh y", getw(hud, 0x24BE), 22);
    expect_i("refresh z", getw(hud, 0x24C0), -33);
    expect_i("refresh mirror", memcmp(hud + 0x24BC, hud + 0x3D18, 6), 0);

    putw(local_rect, 0, -10);
    putw(local_rect, 2, -3);
    putw(local_rect, 4, 21);
    putw(local_rect, 6, 9);
    for (i = 0; i < 4; ++i) {
        uint8_t *packet = local_packets + i * 16;
        putw(packet, 8, -10);
        putw(packet, 10, -2);
        putw(packet, 12, 10);
        putw(packet, 14, 4);
    }
    putw(local_packets, 16 + 10, -3);
    putw(local_packets, 32 + 12, 11);
    local_calls = 0;
    expect_i("final packet result", ow_hud_view_packets(0, local_packets,
             view, &ops), 72);
    expect_i("horizontal inclusive vertical strict", local_calls, 2);
    expect_i("view width", getw(view, 0), 21);
    expect_i("view height", getw(view, 2), 9);
    expect_i("view center x", get32(view, 4), 0);
    expect_i("view center y", get32(view, 8), 1);
    expect_i("view left", getw(view, 12), -10);
    expect_i("view right", getw(view, 14), 10);
    expect_i("view top", getw(view, 16), -3);
    expect_i("view bottom", getw(view, 18), 5);
    local_calls = 0;
    putw(local_packets, 48 + 14, 5);
    expect_i("rejected last returns pointer",
             ow_hud_view_packets(0, local_packets, view, &ops),
             (int32_t)(uintptr_t)(local_packets + 48));
    expect_i("bottom excluded", local_calls, 1);
    putw(local_rect, 0, 32767);
    putw(local_rect, 4, 3);
    putw(local_rect, 6, -3);
    expect_i("second view signed center", ow_hud_view_packets(1, NULL, view,
             &ops), -4);
    expect_i("center wraps as word", get32(view, 4), -32768);
}

static uint8_t sf_fields[0x2690], sf_request[52], sf_position[12], sf_offset[12];
static int32_t sf_device = 42;
static int sf_enabled, sf_tick, sf_ready_calls, sf_events, sf_late;
static int sf_ids[8], sf_keys[8], sf_active[8], sf_position_x[8];

static int32_t sound_frame_call(uint32_t va, ow_cb_args *a)
{
    static const int delta[] = { 0x1234FFFE, 7, -11 };
    switch (va) {
    case 0x4D03CC:
        expect_i("frame device", a->eax, sf_device);
        ++sf_ready_calls;
        if (sf_enabled == 2)
            put32(sf_request, 0, -1);
        return sf_enabled;
    case 0x4E1D00:
        expect_i("listener slot", a->eax, 0);
        return (int32_t)(uintptr_t)sf_offset;
    case 0x4AE6B4:
    case 0x4CD044:
        if (sf_events >= 8) {
            expect_i("excess sound event", sf_events, 7);
            return 0;
        }
        sf_ids[sf_events] = (int32_t)get32(sf_request, 0);
        sf_keys[sf_events] = (int32_t)get32(sf_request, 4);
        sf_active[sf_events] = va == 0x4AE6B4;
        if (va == 0x4AE6B4) {
            expect_i("position play EAX", a->eax, 0);
            expect_i("position pointer", get32(sf_request, 0x28),
                     (int32_t)(uintptr_t)sf_position);
            sf_position_x[sf_events] = (int32_t)get32(sf_position, 0);
        } else {
            expect_i("position stop id", a->eax, sf_ids[sf_events]);
        }
        ++sf_events;
        ow_sound_request_reset(sf_request);
        return va == 0x4AE6B4 ? 0 : 77;
    case 0x4AF288:
        expect_i("frame state A", a->eax, 900);
        expect_i("38 played first", sf_events, 1);
        expect_i("38 owner cleared", get32(sf_fields, 0x23C0), -1);
        expect_i("38 flag cleared", sf_fields[0x23D0], 0);
        sf_fields[0x2604] = 1;
        return 0;
    case 0x4B3BA0:
        expect_i("frame state B", a->eax, 900);
        expect_i("all positions before B", sf_events, 8);
        sf_fields[0x25F2] = 1;
        return 0;
    case 0x4B5008:
        expect_i("late frame state", a->eax, 900);
        ++sf_late;
        return 0;
    case 0x4CC53C:
        return delta[sf_tick++ % 3];
    case 0x4CD22C:
        expect_i("sweep sees cleared flags", sf_fields[0x25F4], 0);
        expect_i("sweep after clocks", get32(sf_fields, 8), -8);
        return 0x1234;
    default:
        expect_i("unexpected sound frame callback", va, 0);
        return 0;
    }
}

static void sound_frame_cases(void)
{
    static const ow_sound_ops ops = { sound_frame_call };
    static const int ids[] = { 0x38, 0x56, 0x51, 0x75, 0x55, 0x57, 0x6F, 0x6F };
    static const int plays[] = { 1, 1, 0, 1, 0, 1, 1, 0 };
    static const int positions[] = { 100, 101, 0, 104, 0, 106, 107, 0 };
    int i;
    put32(sf_fields, 0, 1);
    put32(sf_fields, 4, 2);
    put32(sf_fields, 8, 3);
    put32(sf_request, 0, 0xAB);
    expect_i("disabled frame", ow_sound_frame(900, sf_fields, sf_request,
             sf_position, &sf_device, &ops), 0);
    expect_i("disabled keeps request", get32(sf_request, 0), 0xAB);
    expect_i("disabled keeps timer", get32(sf_fields, 0), 1);
    expect_i("disabled one probe", sf_ready_calls, 1);
    sf_enabled = 2;
    expect_i("stop rereads id", ow_sound_frame_38(sf_fields, sf_request,
             sf_position, &sf_device, &ops), -1);
    expect_i("no stop on missing id", sf_events, 0);
    sf_enabled = 1;
    put32(sf_request, 4, 17);
    expect_i("38 stop result", ow_sound_frame_38(sf_fields, sf_request,
             sf_position, &sf_device, &ops), 77);
    expect_i("38 stop retains key", sf_keys[0], 17);
    sf_ready_calls = sf_events = 0;
    put32(sf_offset, 0, 20);
    put32(sf_offset, 4, -80);
    put32(sf_offset, 8, 0x80000000u);
    put32(sf_fields, 0x23C4, 100);
    sf_fields[0x23D0] = 1;
    for (i = 0; i < 6; ++i) {
        put32(sf_fields, 0x25F8 + i * 16, 101 + i);
        sf_fields[0x2604 + i * 16] = (uint8_t)(i & 1);
    }
    /* The marked second record at +0x2608 must be skipped. */
    put32(sf_fields, 0x2658, 107);
    sf_fields[0x25F4] = 1;
    memset(sf_fields + 0x24, 0xCC, 8);
    memset(sf_fields + 0x2688, 0xCC, 8);
    sf_fields[0x25F0] = sf_fields[0x25F1] = sf_fields[0x25F3] = 1;
    put32(sf_fields, 0x38, 99);
    expect_i("frame sweep result", ow_sound_frame(900, sf_fields, sf_request,
             sf_position, &sf_device, &ops), 0x1234);
    expect_i("listener x", get32(sf_fields, 0x2670), -20);
    expect_i("listener y", get32(sf_fields, 0x2674), 80);
    expect_i("listener z wraps", get32(sf_fields, 0x2678), 0x80000000u);
    expect_i("frame probes entry and three stops", sf_ready_calls, 4);
    expect_i("conditional call after B", sf_late, 1);
    expect_i("three clock samples", sf_tick, 3);
    expect_i("timer signed AX", get32(sf_fields, 0), -1);
    expect_i("timer second sample", get32(sf_fields, 4), 9);
    expect_i("timer third sample", get32(sf_fields, 8), -8);
    for (i = 0; i < 8; ++i) {
        expect_i("frame id order", sf_ids[i], ids[i]);
        expect_i("frame key", sf_keys[i], i == 6 ? 0 : 1);
        expect_i("frame play or stop", sf_active[i], plays[i]);
        if (plays[i])
            expect_i("frame position source", sf_position_x[i], positions[i]);
    }
    for (i = 0; i < 6; ++i) {
        expect_i("frame flag cleared", sf_fields[0x2604 + 16 * i], 0);
        expect_i("late flag cleared", sf_fields[0x2689 + i], 0);
    }
    expect_i("frame flag neighbors", get32(sf_fields, 0x25F0), 0x01010000);
    expect_i("frame counter reset", get32(sf_fields, 0x38), 0);
    expect_i("frame owner reset", get32(sf_fields, 0x257C), -1);
    expect_i("narrow reset low flags", get32(sf_fields, 0x24), 0xCC000000u);
    expect_i("narrow reset other flags", get32(sf_fields, 0x28), 0xCC00CCCCu);
    expect_i("preserve before late flags", sf_fields[0x2688], 0xCC);
    expect_i("preserve after late flags", sf_fields[0x268F], 0xCC);
}

static int impact_randoms, impact_draws, impact_ticks;
static uint8_t impact_packets[2][0x74];

static int32_t impact_call(uint32_t va, ow_cb_args *a)
{
    static const int randoms[] = { 64, 127, 191, 32, 33, 64 };
    switch (va) {
    case 0x4C65D9:
        return randoms[impact_randoms++ % 6];
    case 0x4CC53C:
        return impact_ticks;
    case 0x4D4E18:
        expect_i("impact renderer", a->eax, 0x112233);
        expect_i("impact packet word index", a->ebx, 5);
        expect_i("impact height or y", a->ecx, impact_draws ? -20 : 17);
        if (impact_draws < 2)
            memcpy(impact_packets[impact_draws], (const void *)(uintptr_t)a->edx,
                   sizeof impact_packets[0]);
        return 100 + ++impact_draws;
    default:
        expect_i("unexpected impact callback", va, 0);
        return 0;
    }
}

static void impact_cases(void)
{
    static const ow_sound_ops ops = { impact_call };
    static uint8_t pool[20 * 0x24], types[8 * 8], frames[16];
    uint8_t *p = pool + 0x24, *last = pool + 19 * 0x24;
    uint8_t *q = impact_packets[0];
    uint8_t xyz[12];
    uint64_t ret;
    int i;

    memset(pool, 0x11, sizeof pool);
    put32(p, 0x1C, -7);
    put32(last, 0x1C, 0);
    expect_i("first free negative life", ow_impact_first_free(pool), 1);
    ret = ow_impact_spawn(-1, 5, NULL, pool, &ops);
    expect_i("negative count eax", (int32_t)ret, -1);
    expect_i("negative count edx", (int32_t)(ret >> 32), 5);
    put32(xyz, 0, 10);
    put32(xyz, 4, -20);
    put32(xyz, 8, 30);
    ret = ow_impact_spawn(2, 5, xyz, pool, &ops);
    expect_i("spawn final vz", (int32_t)ret, 32);
    expect_i("spawn final record", (int32_t)(ret >> 32), (int32_t)(uintptr_t)last);
    expect_i("spawn xyz", memcmp(p, xyz, 12), 0);
    expect_i("spawn second xyz", memcmp(last, xyz, 12), 0);
    expect_i("spawn vx", get32(p, 12), -32);
    expect_i("spawn vy", get32(p, 16), 31);
    expect_i("spawn vz", get32(p, 20), 95);
    expect_i("spawn frame byte only", get32(p, 24), 0x11111100);
    expect_i("spawn lifetime", get32(last, 28), 60);
    expect_i("spawn type", get32(last, 32), 5);
    expect_i("full pool", ow_impact_first_free(pool), -1);
    ret = ow_impact_spawn(1, 2, xyz, pool, &ops);
    expect_i("full offset", (int32_t)ret, 0x2D0);
    expect_i("full index", (int32_t)(ret >> 32), -1);
    expect_i("full consumes no randoms", impact_randoms, 6);

    expect_i("impact reset offset", ow_impact_reset(pool), 0x2D0);
    for (i = 0; i < 20; ++i)
        if (get32(pool + i * 0x24, 28))
            break;
    expect_i("all lifetimes cleared", i, 20);
    expect_i("reset keeps position", get32(p, 8), 30);
    expect_i("reset keeps type", get32(p, 32), 5);
    impact_ticks = -2;
    expect_i("empty step raw AX", ow_impact_step(0x76541234, pool, types, &ops),
             0x7654FFFE);
    types[5 * 8 + 4] = 3;
    put32(p, 28, 1);
    put32(p, 0, 0x80000000u);
    put32(p, 8, 4);
    put32(p, 20, -5);
    p[24] = 1;
    expect_i("frame limit eax", ow_impact_step(0, pool, types, &ops), 3);
    expect_i("wrap horizontal", get32(p, 0), 0x7FFFFFE0);
    expect_i("position steps once", get32(p, 4), 11);
    expect_i("below floor retained", get32(p, 8), -1);
    expect_i("gravity then bounce", get32(p, 20), 4);
    expect_i("clamped dt expires", get32(p, 28), -1);
    expect_i("expires but advances", p[24], 2);
    put32(p, 28, 20);
    impact_ticks = 5;
    ow_impact_step(0, pool, types, &ops);
    expect_i("above floor no bounce", get32(p, 20), -6);
    expect_i("advance exact limit", p[24], 0);
    expect_i("raw positive delta", get32(p, 28), 15);
    types[5 * 8 + 4] = 0xFF;
    put32(p, 8, 6);
    expect_i("signed frame limit", ow_impact_step(0, pool, types, &ops), -1);
    expect_i("bounce at zero", get32(p, 20), 8);
    expect_i("negative limit resets", p[24], 0);

    ow_impact_reset(pool);
    ret = ow_impact_draw(0x112233, pool, types, &ops);
    expect_i("inactive tail eax", (int32_t)ret, (int32_t)(uintptr_t)last);
    expect_i("empty impact draw", impact_draws, 0);
    put32(types, 5 * 8, (uint32_t)(uintptr_t)frames);
    types[5 * 8 + 4] = 2;
    frames[8] = 253;
    frames[9] = 245;
    frames[10] = 8;
    frames[11] = 17;
    putw(frames, 12, 0x7654);
    putw(frames, 14, 0x4321);
    put32(p, 28, 1);
    p[24] = 1;
    put32(last, 28, 60);
    put32(last, 32, 2);
    ret = ow_impact_draw(0x112233, pool, types, &ops);
    expect_i("impact submissions", impact_draws, 2);
    expect_i("active tail eax", (int32_t)ret, 102);
    expect_i("draw end edx", (int32_t)(ret >> 32),
             (int32_t)(uintptr_t)(pool + sizeof pool));
    expect_i("impact packet type", get32(q, 0), 0x0B1D0104);
    expect_i("impact draw xyz", memcmp(q + 4, p, 12), 0);
    expect_i("impact width", get32(q, 16), 16);
    expect_i("impact height", get32(q, 20), 16);
    expect_i("impact size z", get32(q, 24), 0);
    expect_i("impact mode", get32(q, 0x34), 0x17800000);
    expect_i("impact flags", q[0x3A] & 0x3F, 63);
    expect_i("impact byte 3f", q[0x3F], 0x2C);
    expect_i("impact UV top left", get32(q, 0x40), (245 << 16) | 253);
    expect_i("impact UV top right", get32(q, 0x44), (245 << 16) | 261);
    expect_i("impact UV bottom right", get32(q, 0x48), (262 << 16) | 261);
    expect_i("impact UV bottom left", get32(q, 0x4C), (262 << 16) | 253);
    expect_i("impact texture", getw(q, 0x50), 0x7654);
    expect_i("impact missing frame texture", getw(impact_packets[1], 0x50), 0);
    expect_i("missing frame keeps UVs", memcmp(q + 0x40,
             impact_packets[1] + 0x40, 16), 0);
}

static void track_cases(void)
{
    static uint8_t rows[2400], child[8], state_block[0x174 + 0x15C];
    static uint8_t owner[0x18C];
    uint8_t *s = state_block + 0x174;
    uint8_t *f = s + 8;
    static const int32_t mode[] = { 0, 1, 2, 3, -1 };
    static const int32_t value[] = { 4, 0, 4, 0, 4 };
    static const int32_t stored[] = { 0, 4, 4, 0, 0 };
    static const int32_t result[] = { 4, 1, 6, 3, 4 };
    static const int32_t normal[] = { 0, 1, 1, 1, 2, 0, 2, 2 };
    static const int32_t special[] = { 0, 2, 0, 1, 2, 2, 2, 2 };
    uint64_t ret;
    int i, j;
    child[6] = 10;
    ow_selector_bind(rows, 1, 0);
    ow_selector_attach(rows, 1, 2, (int32_t)(uintptr_t)child);
    put32(f, 4, 2);
    put32(f, 12, 5);
    put32(f, 24, 1);
    for (i = 0; i < 5; ++i) {
        put32(f, 0, mode[i]);
        put32(f, 16, value[i]);
        ret = ow_track_step(f, 2, rows);
        expect_i("publish old cursor", child[7], value[i]);
        expect_i("track cursor", get32(f, 16), stored[i]);
        expect_i("step eax", (int32_t)ret, result[i]);
        expect_i("step edx", (int32_t)(ret >> 32), i == 4 ? 6 : 10);
    }
    put32(f, 16, 0x7FFFFFFF);
    ret = ow_track_step(f, 1, rows);
    expect_i("signed overflow edx", (int32_t)(ret >> 32), 0x80000000u);
    expect_i("signed overflow cursor", get32(f, 16), 0x80000000u);

    /* The count aliases the low cursor byte. A negative selection
     * passes the signed test and changes the second byte to 03. */
    put32(f, 0, 2);
    put32(f, 16, 0xFFFFFF03u);
    put32(f, 12, 1000);
    ow_selector_attach(rows, 1, 2, (int32_t)(uintptr_t)(f + 10));
    ret = ow_track_step(f, 1, rows);
    expect_i("cursor reload", (int32_t)ret, 0xFFFF0304u);
    ow_selector_reset(rows);
    put32(owner, 0x188, (uint32_t)(uintptr_t)state_block);
    put32(s, 0x154, (uint32_t)(uintptr_t)owner);
    put32(s, 0x14C, -1);
    put32(s, 0x150, 9);
    put32(s, 0x18 + 9 * 28, 19);
    expect_i("disabled track", ow_dispatch_object_track(owner, rows),
             (int32_t)(uintptr_t)s);
    expect_i("disabled keeps pending", get32(s, 0x150), 9);
    put32(s, 0x14C, 2);
    expect_i("state outside table", ow_dispatch_object_track(owner, rows), 9);
    expect_i("pending consumed", get32(s, 0x150), -1);
    expect_i("pending resets cursor", get32(s, 0x18 + 9 * 28), 0);
    put32(owner, 4, -11);
    putw(owner, 0x40, -1);
    for (i = 0; i < 8; ++i) {
        f = s + 8 + 28 * i;
        put32(s, 0x14C, i);
        put32(s, 0x120 + 4 * i, 3);
        put32(f, 12, 12);
        for (j = 0; j < 2; ++j) {
            int m = j ? special[i] : normal[i];
            int step = i == 1 || i == 2 ? 3 : 1;
            put32(f, 16, 4);
            put32(f, 24, j ? 33 : 3);
            ow_track_update(s, rows);
            expect_i("track mode", get32(f, 0), m);
            expect_i("signed track delta", get32(f, 16),
                     m == 1 ? 4 - step : 4 + step);
        }
    }
    put32(s, 0x150, 1);
    put32(owner, 4, 0x80000000u);
    expect_i("wrapped magnitude", ow_track_update(s, rows), 1);
    expect_i("track 1 reset then step", get32(s, 0x18 + 28), 1);
    for (i = 0; i < 4; ++i) {
        static const int row[] = { 2, 8, 13, 4 };
        put32(s, 0x14C, 7);
        put32(f, 24, row[i]);
        ow_track_update(s, rows);
        expect_i("track forward group", get32(f, 0), 0);
    }
}

static uint8_t frame_obj[0x208], frame_child[24], frame_data[16];
static uint8_t frame_req[52], frame_pos[12];
static int frame_sounds;
static int32_t frame_play(uint32_t addr, ow_cb_args *a)
{
    expect_i("frame play target", addr, 0x4AE6B4);
    expect_i("frame play eax", a->eax, 0);
    expect_i("frame play edx", a->edx, (int32_t)(uintptr_t)frame_data);
    expect_i("frame play ebx", a->ebx, (int32_t)(uintptr_t)frame_child);
    expect_i("frame play ecx", a->ecx, (int32_t)(uintptr_t)frame_obj);
    expect_i("frame sound id", get32(frame_req, 0), 0x6B);
    expect_i("frame sound flags", frame_req[48], 0xA1);
    expect_i("frame sound position", get32(frame_req, 40),
             (int32_t)(uintptr_t)frame_pos);
    expect_i("frame sound vector", memcmp(frame_pos, frame_obj + 36, 12), 0);
    if (++frame_sounds == 2) {
        frame_data[12] = 0xFE;
        frame_child[7] = 0x80;
        put32(frame_child, 20, 0);
    }
    return 999;
}

static void object_frame_cases(void)
{
    static uint8_t rows[2400], other[8];
    const ow_sound_ops ops = { frame_play };
    static const int16_t angle[] = { 112, 113, 1024, 1025, 4208, -1 };
    static const int32_t selection[] = { 1, 2, 2, 1, 2, 1 };
    uint8_t *o = frame_obj;
    int i;
    putw(o, 0x20, -1);
    expect_i("frame early exit", ow_dispatch_object_frame(o, rows, NULL, NULL, NULL), 1);
    expect_i("frame word", getw(o, 0x160), 200);
    expect_i("frame byte", o[0x3A], 1);
    expect_i("frame flag", get32(o, 0x40), 1);
    putw(o, 0x20, 1);
    putw(o, 0x148, 7);
    put32(o, 0xDC, (uint32_t)(uintptr_t)(o + 0x30));
    expect_i("inactive frame row", ow_dispatch_object_frame(o, rows, NULL, NULL, NULL), 420);
    expect_i("positive retains byte", o[0x3A], 1);
    expect_i("clear frame flag", get32(o, 0x40), 0);
    ow_selector_bind(rows, 7, 0);
    ow_selector_attach(rows, 7, 1, (int32_t)(uintptr_t)other);
    other[6] = 3;
    for (i = 0; i < 6; ++i) {
        putw(o, 0x30, angle[i]);
        expect_i("frame selector pointer", ow_dispatch_object_frame(o, rows, NULL, NULL, NULL),
                 (int32_t)(uintptr_t)other);
        expect_i("frame angle", other[7], selection[i]);
        expect_i("angle source retained", (int16_t)getw(o, 0x30), angle[i]);
    }
    ow_selector_bind(rows, 5, 0);
    ow_selector_attach(rows, 5, 1, (int32_t)(uintptr_t)frame_child);
    put32(frame_child, 20, (uint32_t)(uintptr_t)frame_data);
    frame_child[6] = 2;
    frame_child[7] = 1;
    frame_data[12] = 1;
    frame_req[48] = 0x81;
    put32(o, 4, 1);
    putw(o, 0x148, 5);
    putw(o, 0x30, 113);
    for (i = 0; i < 12; ++i)
        o[36 + i] = (uint8_t)(i + 42);
    expect_i("rejected change", ow_dispatch_object_frame(o, rows, frame_req, frame_pos, &ops), 1);
    expect_i("rejection still sounds", frame_sounds, 1);
    ow_dispatch_object_frame(o, rows, frame_req, frame_pos, &ops);
    expect_i("same frame silent", frame_sounds, 1);
    putw(o, 0x148, 7);
    put32(o, 0x204, 2);
    frame_data[12] = 6;
    ow_dispatch_object_frame(o, rows, frame_req, frame_pos, &ops);
    expect_i("six silent", frame_sounds, 1);
    frame_data[12] = 5;
    put32(o, 0x204, 2);
    expect_i("reload after sound", ow_dispatch_object_frame(o, rows, frame_req, frame_pos, &ops), 128);
    expect_i("different row selected", other[7], 2);
    expect_i("sound on five", frame_sounds, 2);
    expect_i("frame history", get32(o, 0x200), 254);
    expect_i("child history", get32(o, 0x204), 128);
}

static void dispatch_cases(void)
{
    static uint8_t rows[40 * 60], child[8], obj[0x510], p[0x48E4];
    static uint32_t vt[8], payload[3];
    const ow_sound_ops ops = { dispatch_fake };
    const ow_sound_ops indirect = { fake_snd_regs };
    const int order[] = {4, 0, 1, 3, 2};
    const int values[] = {1, -128, -2, -22, -3};
    int32_t ptr = (int32_t)(uintptr_t)child, i;
    uint64_t v;
    memset(rows, 0x5A, sizeof rows);
    expect_i("reset eax", ow_selector_reset(rows), 2350);
    for (i = 0; i < (int)sizeof rows; ++i) {
        int field = i % 60;
        uint8_t want = !field || (field >= 48 && field < 58) ? 0 : 0x5A;
        if (rows[i] != want) {
            expect_i("selector reset bytes", i, -1);
            break;
        }
    }
    child[6] = 255;
    expect_i("attach scaled", ow_selector_attach(rows, 12, 1, ptr), 180);
    v = ow_selector_set(rows, 12, 1, 9);
    expect_i("disabled parent eax", (int32_t)v, 720);
    expect_i("disabled parent edx", (int32_t)(v >> 32), 1);
    expect_i("attach alone inactive", child[7], 0);
    v = ow_selector_bind(rows, 12, 111);
    expect_i("bind scaled", (int32_t)v, 180);
    expect_i("bind edx", (int32_t)(v >> 32), 1);
    ow_selector_bind(rows, 35, 111);
    ow_selector_bind(rows, 12, 222);
    expect_i("independent parent", ow_selector_parent(rows, 35), 111);
    v = ow_selector_set(rows, 12, 1, 254);
    expect_i("set child eax", (int32_t)v, ptr);
    expect_i("set count edx", (int32_t)(v >> 32), 255);
    expect_i("count unsigned", child[7], 254);
    ow_selector_set(rows, 12, 1, 255);
    expect_i("selection equality", child[7], 254);
    ow_selector_set(rows, 12, 1, -2);
    expect_i("negative selection", child[7], 254);
    ow_selector_set(rows, 12, 1, -1);
    expect_i("negative low byte", child[7], 255);
    ow_selector_reset(rows);
    expect_i("inactive parent retained", ow_selector_parent(rows, 12), 222);
    v = ow_selector_child(rows, 12, 1);
    expect_i("inactive child retained", (int32_t)v, ptr);
    expect_i("child byte offset", (int32_t)(v >> 32), 720);
    ow_selector_bind(rows, 12, 222);
    v = ow_selector_set(rows, 12, 1, 0);
    expect_i("disabled slot eax", (int32_t)v, 720);
    expect_i("disabled slot retained", child[7], 255);

    snd_ncalls = snd_pos = 0;
    expect_i("null callback", ow_dispatch_node(NULL, 1, 2, 3, 0, &indirect), 0);
    *(int32_t *)(obj + 0x15C) = 501;
    ow_dispatch_node(obj, 1, 2, 3, 0x44425C, &indirect);
    expect_i("node code", snd_eax_seen, 501);
    expect_i("node ecx", snd_ecx_seen, 3);
    expect_i("node ebx", snd_ebx[0], 2);
    expect_i("node callback count", snd_ncalls, 1);
    vt[7] = 0x456789;
    *(uint32_t *)(obj + 0x3C) = (uint32_t)(uintptr_t)vt;
    *(int32_t *)(obj + 0x40) = -99;
    for (i = 0; i <= 36; ++i) {
        *(uint16_t *)(obj + 0x148) = (uint16_t)i;
        dispatch_n = snd_ncalls = snd_pos = 0;
        ptr = ow_dispatch_object(obj, 471, 470, 92, &ops, &indirect);
        if (i == 10 || i == 16) {
            expect_i("type skips", dispatch_n + snd_ncalls, 0);
            expect_i("type returns index", ptr, 471);
        } else if (i == 11 || i == 36) {
            expect_i("default selector", dispatch_va[0], 0x4CCBC4);
            expect_i("default value", dispatch_args[0].ebx, -99);
        } else if (i >= 20 && i <= 27) {
            expect_i("actor dispatch", dispatch_va[0], 0x49E128);
            expect_i("dispatch type", dispatch_args[0].ebx, i);
        } else {
            expect_i("vtable slot 7", snd_va[0], 0x456789);
            expect_i("vtable edx", snd_edx[0], 470);
            expect_i("vtable ebx", snd_ebx[0], (int32_t)(uintptr_t)vt);
            expect_i("vtable ecx", snd_ecx_seen, 92);
        }
    }
    *(uint16_t *)(obj + 0x148) = 0xFFFF;
    dispatch_n = 0;
    ow_dispatch_object(obj, 1, 0, 0, &ops, &indirect);
    expect_i("signed default", dispatch_args[0].eax, -1);

    dispatch_live = p;
    dispatch_player_case = 1;
    *(int16_t *)(p + 0x4602) = 35;
    *(int16_t *)(p + 0x20) = -2;
    *(int16_t *)(p + 0x22) = -3;
    p[0x5C] = 0x80;
    p[0x49] = 254;
    *(int16_t *)(p + 0xA2) = -22;
    p[0x4609] = 253;
    *(uint16_t *)(p + 0x166) = 32767;
    *(uint16_t *)(p + 0x164) = 32768;
    *(uint16_t *)(p + 0x568) = 1;
    *(uint16_t *)(p + 0x560) = 1;
    dispatch_n = 0;
    expect_i("player eax", ow_dispatch_player(p, &ops), 0x12340007);
    expect_i("player calls", dispatch_n, 6);
    for (i = 0; i < 5; ++i) {
        expect_i("player row", dispatch_args[i].eax, 35);
        expect_i("player slot", dispatch_args[i].edx, order[i]);
        expect_i("player signed", dispatch_args[i].ebx, values[i]);
    }
    expect_i("player motion", dispatch_va[5], 0x4159AC);
    expect_i("adjusted x", *(uint16_t *)(p + 0x164), 30);
    expect_i("adjusted y", *(uint16_t *)(p + 0x166), 73);
    p[0x49] = 0;
    dispatch_player_case = dispatch_n = 0;
    ow_dispatch_player(p, &ops);
    expect_i("fallback negative nonzero", dispatch_args[2].ebx, 1);
    *(uint16_t *)(p + 0xA2) = 0;
    dispatch_n = 0;
    ow_dispatch_player(p, &ops);
    expect_i("fallback zero", dispatch_args[2].ebx, 0);

    dispatch_live = obj;
    *(uint16_t *)(obj + 0x148) = 20;
    obj[0x244] = 1;
    obj[0x24C] = 2;
    obj[0x254] = 27;
    dispatch_n = 0;
    expect_i("special result", ow_dispatch_actor(obj, &ops), 57);
    expect_i("special skips motion", dispatch_n, 5);
    expect_i("special on", dispatch_args[0].ebx, 1);
    expect_i("special state", dispatch_args[1].ebx, 27);
    expect_i("special last", dispatch_args[4].ebx, 8);
    obj[0x244] = 0;
    obj[0x20] = 25;
    dispatch_n = 0;
    ow_dispatch_actor(obj, &ops);
    expect_i("actor threshold", dispatch_args[2].ebx, 0);
    expect_i("actor motion", dispatch_va[5], 0x4159AC);
    obj[0x20] = 0;
    obj[0x4A5] = 19;
    dispatch_n = 0;
    ow_dispatch_actor(obj, &ops);
    expect_i("actor dt", dispatch_va[5], 0x4CC53C);
    expect_i("actor advance", dispatch_va[6], 0x41580C);
    expect_i("signed dt", dispatch_args[6].edx, -1);
    expect_i("actor apply", dispatch_va[7], 0x4159AC);
    obj[0x360] = 254;
    for (i = 0; i <= 1; ++i) {
        obj[0x4A4] = 19;
        obj[0x4A5] = 2;
        obj[0x361] = (uint8_t)i;
        dispatch_unit[0xA5] = 0;
        memset(dispatch_records, 0x56, sizeof dispatch_records);
        dispatch_n = 0;
        expect_i("transition eax", ow_dispatch_actor(obj, &ops), 0x12345678);
        expect_i("actor begin", dispatch_va[6], 0x414E88);
        expect_i("signed half", dispatch_args[6].ebx, -2);
        expect_i("previous slot", obj[0x4A5], 19);
        expect_i("actor +248", obj[0x248], 1);
        expect_i("actor +24C", obj[0x24C], 0);
        expect_i("records base", dispatch_va[7], 0x472714);
        expect_i("mode 11", *(uint16_t *)(dispatch_records + 0x1C4C), i ? 0x5656 : 0);
        expect_i("mode 12", *(uint16_t *)(dispatch_records + 0x1C1C), i ? 0 : 0x5656);
    }
    expect_i("offset index", ow_view_offset(1, 123), 135);
    expect_i("basis index", ow_view_basis(1, 123), 171);
    expect_i("offset fallback", ow_view_offset(2, 123), 123);
    expect_i("basis negative", ow_view_basis(-1, 123), 75);
    *(uint32_t *)(obj + 8) = (uint32_t)(uintptr_t)payload;
    payload[0] = 82;
    dispatch_n = 0;
    expect_i("view payload", ow_view_transform(1, obj, &ops), 82);
    expect_i("view offset", dispatch_va[0], 0x4E1D00);
    expect_i("view basis", dispatch_va[1], 0x4E1D20);
    expect_i("apply basis", dispatch_va[2], 0x4C5554);
    expect_i("apply offset", dispatch_va[3], 0x4C5624);
    snd_ncalls = snd_pos = 0;
}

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
    snd_id_v = -1;
    snd_ncalls = snd_pos = 0;
    ow_sound_play(1, &g, &snd_ops);
    expect_i("sp empty device off skips reset", snd_ncalls, 1);
    snd_retq[0] = 1;
    snd_ncalls = snd_pos = 0;
    ow_sound_play(1, &g, &snd_ops);
    expect_i("sp empty ready calls", snd_ncalls, 2);
    expect_i("sp empty resets", snd_va[1], 0x4CD1D4);
    expect_i("sp empty reset argument", snd_eax_seen, -1);
    snd_id_v = 5;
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
    ow_startup_callback(0, 96, 97, &snd_ops);
    expect_i("startup code0 va", (int32_t)snd_va[0], 0x452100);
    expect_i("startup code0 arg", snd_eax_seen, 0);
    snd_ncalls = 0;
    ow_startup_callback(500, 96, 97, &snd_ops);
    expect_i("startup caller ebx", snd_ebx[0], 96);
    expect_i("startup caller ecx", snd_ecx_seen, 97);
    expect_i("startup code500 edx", snd_edx[0], 499);
    expect_i("startup code500 va", (int32_t)snd_va[0], 0x452100);
    snd_ncalls = 0;
    ow_startup_callback(0x1F5, 96, 97, &snd_ops);
    expect_i("startup edge hi va", (int32_t)snd_va[0], 0x474640);
    expect_i("startup code501 edx", snd_edx[0], 500);
    expect_i("startup edge hi arg", snd_eax_seen, 0);
    snd_ncalls = 0;
    ow_startup_callback(0x3E9, 96, 97, &snd_ops);
    ow_startup_callback((int32_t)0x80000000u, 96, 97, &snd_ops);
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

/* 0x4556F8, 0x455730 and the packed settings accessors at
 * 0x45576C..0x455990. Only the dword at settings+0x68 may change. */
static void ui170_cases(void)
{
    static const uint32_t upper[] = { 0, 0x12345600u, 0xFFFFFF00u };
    static const struct {
        const char *name;
        uint32_t x, y, w, h, right, bottom;
    } boxes[] = {
        { "ui chat bounds", 10, 350, 300, 20, 310, 370 },
        { "ui collapsed bounds", 5, 9, 0, 0, 5, 9 },
        { "ui reversed bounds", 7, 2, 0xFFFFFFECu, 0xFFFFFFFDu,
          0xFFFFFFF3u, 0xFFFFFFFFu },
        { "ui signed overflow", 0x7FFFFFF0u, 0x8000000Bu, 53, 0xFFFFFFE8u,
          0x80000025u, 0x7FFFFFF3u },
        { "ui coordinate wrap", 0xFFFFFFF9u, 0xFFFFFFFFu, 14, 1, 7, 0 }
    };
    int32_t fonts[3] = { 0x12345678, 0, -42 };
    uint8_t record[0x90], expected[0x90];
    char source[82], out[84], want[84], forward[] = "!oasis05";
    unsigned i, j;
    int copy_errors = 0, font_errors = 0, flag_errors = 0, return_errors = 0;

    /* 4828A8 checks for NUL after each byte of a pair. Include both
     * parities, the empty name, high bytes and nonzero data after NUL. */
    for (i = 0; i < 80; ++i) {
        memset(source, 0x7D, sizeof source);
        for (j = 0; j < i; ++j)
            source[j] = (char)(0x80u + j);
        source[i] = 0;
        memset(out, 0x5A, sizeof out);
        memset(want, 0x5A, sizeof want);
        memcpy(want + 1, source, i + 1);
        if (ow_environment_name(out + 1, source) != 1 ||
            memcmp(out, want, sizeof out))
            ++copy_errors;
    }
    expect_i("ui name length and guards", copy_errors, 0);
    expect_i("ui name forward copy", ow_environment_name(forward, forward + 1), 1);
    expect_i("ui name forward bytes", memcmp(forward, "oasis05\0", sizeof forward), 0);

    /* 48D85C returns a slot address even when the current font is zero.
     * 4CDC04 examines the same low byte but accepts only 0 and 1. */
    for (i = 0; i < sizeof upper / sizeof upper[0]; ++i) {
        for (j = 0; j < 256; ++j) {
            uint8_t flag[3] = { 0x4A, 0xA7, 0x5B };
            int32_t eax = (int32_t)(upper[i] | j);
            if (ow_font_slot(eax, fonts) != (j < 3 ? fonts + j : NULL))
                ++font_errors;
            if (ow_input_set_keyboard_flag(eax, flag + 1) != eax)
                ++return_errors;
            if (flag[0] != 0x4A || flag[1] != (j < 2 ? j : 0xA7u) ||
                flag[2] != 0x5B)
                ++flag_errors;
        }
    }
    expect_i("ui font AL selection", font_errors, 0);
    expect_i("ui fonts unchanged", fonts[0] == 0x12345678 && !fonts[1] &&
             fonts[2] == -42, 1);
    expect_i("ui keyboard flag and guards", flag_errors, 0);
    expect_i("ui keyboard full EAX", return_errors, 0);

    /* 490DB0 uses the order TL, BL, BR, TR. Compare the entire
     * control record, including the gap before the +88 dword. */
    for (i = 0; i < sizeof boxes / sizeof boxes[0]; ++i) {
        memset(record, 0xA5, sizeof record);
        memcpy(expected, record, sizeof record);
        put32(expected, 0x30, 4);
        put32(expected, 0x38, boxes[i].x);
        put32(expected, 0x3C, boxes[i].y);
        put32(expected, 0x40, boxes[i].x);
        put32(expected, 0x44, boxes[i].bottom);
        put32(expected, 0x48, boxes[i].right);
        put32(expected, 0x4C, boxes[i].bottom);
        put32(expected, 0x50, boxes[i].right);
        put32(expected, 0x54, boxes[i].y);
        put32(expected, 0x88, 1);
        ow_control_rect(record, (int32_t)boxes[i].x, (int32_t)boxes[i].y,
                        (int32_t)boxes[i].w, (int32_t)boxes[i].h);
        expect_i(boxes[i].name, get32(record, 0x30) == 4 &&
                 get32(record, 0x88) == 1 && !memcmp(record, expected, sizeof record), 1);
    }
}

static void rules169_cases(void)
{
    static const struct {
        const char *name;
        int32_t input;
        uint32_t word, score;
    } scores[] = {
        { "rules score zero",         0, 0xA800B35Cu,     0 },
        { "rules score below ten",    9, 0xA800B35Cu,     0 },
        { "rules score first ten",   10, 0xA801B35Cu,    10 },
        { "rules score negative",    -9, 0xA800B35Cu,     0 },
        { "rules score minus ten",  -10, 0xAFFFB35Cu, 20470 },
        { "rules score chop",       -19, 0xAFFFB35Cu, 20470 },
        { "rules score near max", 20469, 0xAFFEB35Cu, 20460 },
        { "rules score exact max",20470, 0xAFFFB35Cu, 20470 },
        { "rules score remainder",20479, 0xAFFFB35Cu, 20470 },
        { "rules score wraps",    20480, 0xA800B35Cu,     0 },
        { "rules score next",     20490, 0xA801B35Cu,    10 },
        { "rules score neg wrap",-20479, 0xA801B35Cu,    10 },
        { "rules score INT_MAX", 2147483647, 0xACCCB35Cu, 12280 },
        { "rules score INT_MIN", (-2147483647 - 1), 0xAB34B35Cu, 8200 }
    };
    static const ow_net_rule flags[] = {
        OW_NET_BIT27, OW_NET_BIT28, OW_NET_BIT29, OW_NET_BIT30, OW_NET_BIT31
    };
    static const uint32_t masks[] = {
        0x08000000u, 0x10000000u, 0x20000000u, 0x40000000u, 0x80000000u
    };
    uint8_t settings[0x80], expected[0x80], *result;
    unsigned i;

    /* 4F5B44 scans the array for the first matching +0x0C ID.
     * The ID can be absent, and +0x10 is tested at full width. */
    f105_setup();
    expect_i("rules missing zero", ow_net_slot_status(0, f105_obj), 0);
    expect_i("rules occupied seven", ow_net_slot_status(7, f105_obj), 1);
    put32(f105_slots[3], 0x10, 0);
    expect_i("rules zero status", ow_net_slot_status(4, f105_obj), 2);
    put32(f105_slots[1], 0x0C, 4);
    put32(f105_slots[1], 0x10, 0x80000000u);
    expect_i("rules first duplicate", ow_net_slot_status(4, f105_obj), 1);
    put32(f105_slots[7], 0x0C, 0);
    put32(f105_slots[7], 0x10, 0);
    expect_i("rules last slot ID zero", ow_net_slot_status(0, f105_obj), 2);
    put32(f105_slots[0], 0x0C, ~0u);
    put32(f105_slots[1], 0x0C, 8);
    expect_i("rules reject negative", ow_net_slot_status(-1, f105_obj), 0);
    expect_i("rules reject eight", ow_net_slot_status(8, f105_obj), 0);
    f105_setup();

    memset(settings, 0xA5, sizeof settings);
    put32(settings, 0x54, 0);
    expect_i("rules mode zero", ow_net_mode(settings), 0);
    put32(settings, 0x54, 0x80000001u);
    put32(settings, 0x64, 0x12345678);
    put32(settings, 0x68, 0xAB34B35Cu);
    put32(settings, 0x6C, 0x89ABCDEFu);
    memcpy(expected, settings, sizeof settings);
    expect_i("rules mode all bits", ow_net_mode(settings), (int32_t)0x80000001u);
    expect_i("rules low byte", ow_net_rule_read(settings, OW_NET_BYTE0), 0x5C);
    expect_i("rules minutes byte", ow_net_rule_read(settings, OW_NET_MINUTES), 0xB3);
    expect_i("rules score times ten", ow_net_rule_read(settings, OW_NET_SCORE), 8200);
    for (i = 0; i < 5; ++i)
        expect_i("rules alternating flags", ow_net_rule_read(settings, flags[i]),
                 (i & 1) == 0);
    expect_i("rules reads preserve settings", memcmp(settings, expected, sizeof settings), 0);

    result = ow_net_rule_write(settings, OW_NET_BYTE0, 0x1FF);
    expect_i("rules byte return", result == settings, 1);
    expect_i("rules byte high", get32(settings, 0x68) == 0xAB34B3FFu, 1);
    result = ow_net_rule_write(settings, OW_NET_MINUTES, -3);
    expect_i("rules minutes return", result == settings, 1);
    expect_i("rules minutes negative", get32(settings, 0x68) == 0xAB34FDFFu, 1);
    (void)ow_net_rule_write(settings, OW_NET_BYTE0, -256);
    (void)ow_net_rule_write(settings, OW_NET_MINUTES, 256);
    expect_i("rules byte wrap", get32(settings, 0x68) == 0xAB340000u, 1);

    /* 45587F divides by ten with signed truncation. Mask the quotient
     * to eleven bits, preserving the low bytes and all five flags. */
    put32(settings, 0x68, 0xAFFFB35Cu);
    for (i = 0; i < sizeof scores / sizeof scores[0]; ++i) {
        result = ow_net_rule_write(settings, OW_NET_SCORE, scores[i].input);
        put32(expected, 0x68, scores[i].word);
        expect_i(scores[i].name, result == settings &&
                 !memcmp(settings, expected, sizeof settings) &&
                 ow_net_rule_read(settings, OW_NET_SCORE) == scores[i].score, 1);
    }

    /* Flag setters take the low bit, including for negative inputs.
     * Check the entire record on both set and clear for every bit. */
    for (i = 0; i < 5; ++i) {
        put32(settings, 0x68, 0xFFFE1234u & ~masks[i]);
        result = ow_net_rule_write(settings, flags[i], -3);
        put32(expected, 0x68, 0xFFFE1234u);
        expect_i("rules set odd flag", result == settings &&
                 !memcmp(settings, expected, sizeof settings) &&
                 ow_net_rule_read(settings, flags[i]) == 1, 1);
        result = ow_net_rule_write(settings, flags[i], 2);
        put32(expected, 0x68, 0xFFFE1234u & ~masks[i]);
        expect_i("rules clear even flag", result == settings &&
                 !memcmp(settings, expected, sizeof settings) &&
                 ow_net_rule_read(settings, flags[i]) == 0, 1);
    }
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
    qm_getpos, qm_setvol, qm_playex, qm_flush, NULL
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

/* Activation shares the QMIXER error path with snd_play. Use
 * distinct callback results so each EAX exit is observable. */
static int32_t qm171_state, qm171_before, qm171_result, qm171_request;
static int qm171_calls, qm171_disable;

static int32_t qm171_activate(int32_t session, int32_t active)
{
    expect_i("activate session", session, 0x5E55);
    expect_i("activate argument", active, qm171_request);
    expect_i("activate state at call", qm171_state, qm171_before);
    qm171_calls++;
    if (qm171_disable)
        qm_disabled_b = 1;
    return qm171_result;
}

static int32_t qm171_text(int32_t err, char *buf, int32_t size)
{
    expect_i("activate last error before text", qm_last_calls, 1);
    expect_i("activate text order", err, qm_text_calls ? 0x12 : 0x33);
    expect_i("activate text size", size, 0x80);
    expect_i("activate state during report", qm171_state, qm171_before);
    (void)qm_text(err, buf, size);
    return err == 0x12 ? 0x123456 : -9;
}

static int32_t qm171_message(uint32_t addr, ow_cb_args *a)
{
    expect_i("activate message address", (int32_t)addr, 0x5023B0);
    expect_i("activate message after texts", qm_text_calls, 2);
    expect_i("activate shown before message", qm_shown_b, 1);
    expect_i("activate state during message", qm171_state, qm171_before);
    (void)qm_regs(addr, a);
    return 0x1ABCDEF;
}

static int32_t qm171_run(int32_t active)
{
    static const ow_sound_ops vops = { qm171_message };
    ow_qmixer_ops ops = qm_ops;
    ops.get_error_text = qm171_text;
    qm_last_calls = qm_text_calls = qm171_calls = 0;
    qm171_request = active;
    qm171_before = qm171_state;
    return ow_sound_set_active(0x456789AB, active, &qm171_state,
                               qm171_activate, &qm_g, &ops, &vops);
}

static void snd171_cases(void)
{
    qm_reset();
    qm171_disable = 0;
    qm171_result = 0;
    qm_last_ret = 0x33;
    qm171_state = 0x12345678;
    qm_disabled_b = 0x80;
    expect_i("activate disabled EAX", qm171_run(1), 0x456789AB);
    expect_i("activate disabled state", qm171_state, 0x12345678);
    expect_i("activate disabled calls", qm171_calls, 0);
    qm_disabled_b = 0;
    qm_session_v = 0;
    expect_i("deactivate no session EAX", qm171_run(0), 0x456789AB);
    expect_i("deactivate no session state", qm171_state, 0x12345678);
    expect_i("deactivate no session calls", qm171_calls, 0);

    qm_session_v = 0x5E55;
    expect_i("activate success", qm171_run(1), 0);
    expect_i("activate state", qm171_state, 1);
    expect_i("activate success calls", qm171_calls, 1);
    expect_i("activate no report", qm_last_calls + qm_text_calls, 0);
    expect_i("activate repeated request", qm171_run(1), 0);
    expect_i("activate repeated calls", qm171_calls, 1);
    expect_i("deactivate success", qm171_run(0), 0);
    expect_i("deactivate state", qm171_state, 0);
    expect_i("deactivate success calls", qm171_calls, 1);

    qm171_result = 0xB;
    qm171_disable = 1;
    expect_i("activate disabled by mixer", qm171_run(1), 0xB);
    expect_i("activate failed still active", qm171_state, 1);
    expect_i("activate suppressed report", qm_last_calls + qm_text_calls, 0);
    qm171_disable = 0;
    qm_disabled_b = 0;
    qm171_result = -7;
    expect_i("deactivate other error EAX", qm171_run(0), 0x123456);
    expect_i("deactivate both texts", qm_text_calls, 2);
    expect_i("deactivate failed still inactive", qm171_state, 0);
    qm171_result = 0xB;
    qm_shown_b = 0xFE;
    expect_i("activate shown zero extended", qm171_run(1), 0xFE);
    expect_i("activate shown still reads texts", qm_text_calls, 2);
    qm_shown_b = 0;
    qm_text_12 = "zzz";
    expect_i("deactivate compare less", qm171_run(0), -1);
    qm_text_12 = "aaa";
    expect_i("activate compare greater", qm171_run(1), 1);
    expect_i("activate no matching message", qm_msg_calls, 0);
    expect_i("activate no shown flag", qm_shown_b, 0);
    qm_text_12 = "same";
    expect_i("deactivate message EAX", qm171_run(0), 0x1ABCDEF);
    expect_i("deactivate state after message", qm171_state, 0);
    expect_i("activate once EAX", qm171_run(1), 1);
    expect_i("activate shared message count", qm_msg_calls, 1);
    expect_i("activate state after message", qm171_state, 1);
    qm_reset();
}

/* Batch 171 tests: live_object_release, music_stop, cd_music_stop,
 * cd_audio_command, cd_has_audio_tracks, cd_music_available, and
 * mission_menu_init. */
static uint32_t lor171_slots[6];
static int32_t lor171_count;
static int lor171_calls;
static uint32_t lor171_seen_fn[6], lor171_seen_obj[6];
static int lor171_grow_once;

static int32_t lor171_dtor(uint32_t fn, uint32_t obj, uint32_t flags)
{
    int idx = lor171_calls++;
    expect_i("lor171 flags", (int32_t)flags, 2);
    /* Slot must still be non-NULL during dtor call. */
    expect_i("lor171 slot live in dtor", lor171_slots[idx] == obj || lor171_slots[idx + 1] == obj, 1);
    lor171_seen_fn[idx] = fn;
    lor171_seen_obj[idx] = obj;
    if (lor171_grow_once && idx == 0) {
        lor171_grow_once = 0;
        lor171_count = 3;
    }
    return 0x700 + idx;
}

static int cd171_term_n, cd171_mci_n, cd171_err_n, cd171_v_n;
static uint32_t cd171_term_h, cd171_mci_msgs[8], cd171_mci_flags[8], cd171_mci_devs[8];
static uint32_t cd171_mci_items[8], cd171_mci_ret[8], cd171_mci_status_val;
static uint32_t cd171_v_addrs[16];
static int32_t cd171_v_eax[16], cd171_v_edx[16], cd171_v_ebx[16], cd171_v_st0[16];
static int32_t cd171_msgbox_ret[4], cd171_msgbox_pos;
static int32_t cd171_discs_ret, cd171_tracks_out;

static void cd171_reset(void)
{
    cd171_term_n = cd171_mci_n = cd171_err_n = cd171_v_n = 0;
    cd171_term_h = 0;
    memset(cd171_mci_msgs, 0, sizeof cd171_mci_msgs);
    memset(cd171_mci_flags, 0, sizeof cd171_mci_flags);
    memset(cd171_mci_devs, 0, sizeof cd171_mci_devs);
    memset(cd171_mci_items, 0, sizeof cd171_mci_items);
    memset(cd171_mci_ret, 0, sizeof cd171_mci_ret);
    cd171_mci_status_val = 0;
    cd171_msgbox_pos = 0;
    cd171_msgbox_ret[0] = cd171_msgbox_ret[1] = 0;
    cd171_discs_ret = 0;
    cd171_tracks_out = 0;
}

static int32_t cd171_term(uint32_t handle, uint32_t code)
{
    expect_i("cd171 term code", (int32_t)code, 0);
    cd171_term_h = handle;
    cd171_term_n++;
    return 1;
}

static uint32_t cd171_mci(uint32_t dev, uint32_t msg, uint32_t flags, void *parms)
{
    int idx = cd171_mci_n++;
    uint32_t *p = (uint32_t *)parms;
    if (idx < 8) {
        cd171_mci_devs[idx] = dev;
        cd171_mci_msgs[idx] = msg;
        cd171_mci_flags[idx] = flags;
        if (msg == 0x814u) {
            cd171_mci_items[idx] = p[2];
            p[1] = cd171_mci_status_val;
        }
        return cd171_mci_ret[idx];
    }
    return 0;
}

static int32_t cd171_errstr(uint32_t err, char *buf, uint32_t len)
{
    expect_i("cd171 err len", (int32_t)len, 0x80);
    sprintf(buf, "err-%u", (unsigned)err);
    cd171_err_n++;
    return 1;
}

static int32_t cd171_vcall(uint32_t addr, ow_cb_args *a)
{
    int idx = cd171_v_n++;
    if (idx < 16) {
        cd171_v_addrs[idx] = addr;
        cd171_v_eax[idx] = a->eax;
        cd171_v_edx[idx] = a->edx;
        cd171_v_ebx[idx] = a->ebx;
        cd171_v_st0[idx] = a->stack[0];
    }
    if (addr == 0x4CE970u) return 'E';
    if (addr == 0x4F7DCCu) return 0x10;
    if (addr == 0x4F7F80u) return 0x11;
    if (addr == 0x4F804Cu) return 0x12;
    if (addr == 0x4F811Cu) return 0x13;
    if (addr == 0x4F82DCu) return 0x16;
    if (addr == 0x4F83A0u) return 0x19;
    if (addr == 0x5023B0u) return cd171_msgbox_ret[cd171_msgbox_pos++];
    if (addr == 0x4F84A8u) {
        *(int32_t *)(uintptr_t)a->edx = cd171_tracks_out;
        return 0;
    }
    if (addr == 0x4CEC78u) return cd171_discs_ret;
    if (addr == 0x4F86C4u) return 0x555;
    return 0;
}

static const ow_cd_audio_ops cd171_aops = {
    cd171_term, cd171_mci, cd171_errstr
};
static const ow_sound_ops cd171_vops = { cd171_vcall };

static int mmi171_net, mmi171_cd_avail, mmi171_modes, mmi171_height;
static char mmi171_last_text[64];

static int32_t mmi171_load_str(void *handle, int32_t id, char *buf, int32_t len)
{
    (void)handle;
    (void)len;
    if (id >= 0x7A2E && id <= 0x7A3E) {
        sprintf(buf, "%d", 40 + (id - 0x7A2E));
        return (int32_t)strlen(buf);
    }
    if (id == 0x7937) {
        strcpy(buf, "RES");
        return 3;
    }
    sprintf(buf, "S%X", (unsigned)id);
    return (int32_t)strlen(buf);
}

static int32_t mmi171_fmt_msg(const char *fmt, char *buf, int32_t len, const void *args)
{
    const int32_t *ins = *(const int32_t *const *)args;
    (void)len;
    if (strcmp(fmt, "RES") == 0 && ins != NULL)
        sprintf(buf, "%dx%d", (int)ins[0], (int)ins[1]);
    else
        strcpy(buf, fmt);
    return (int32_t)strlen(buf);
}

static int32_t mmi171_call(uint32_t addr, ow_cb_args *a)
{
    if (addr == 0x4F396Bu)
        return atoi((const char *)(uintptr_t)a->eax);
    if (addr == 0x455578u)
        return mmi171_net;
    if (addr == 0x4B629Cu)
        return mmi171_cd_avail;
    if (addr == 0x4EED00u)
        return mmi171_modes;
    if (addr == 0x4ED7C0u) {
        strcpy(mmi171_last_text, (const char *)(uintptr_t)a->edx);
        return mmi171_height;
    }
    expect_i("mmi171 unexpected va", (int32_t)addr, 0);
    return 0;
}

static void cleanup171_cases(void)
{
    /* 1. live_object_release (0x453408) */
    {
        static uint8_t obj0[0x40], obj2[0x40];
        static uint32_t vt0[2] = { 0x11110000u, 0 };
        static uint32_t vt2[2] = { 0x22220000u, 0 };
        *(uint32_t *)(obj0 + 0x3C) = (uint32_t)(uintptr_t)vt0;
        *(uint32_t *)(obj2 + 0x3C) = (uint32_t)(uintptr_t)vt2;
        lor171_count = 0;
        lor171_calls = 0;
        expect_i("lor171 count 0 preserves eax",
                 ow_live_object_release(0x13572468, lor171_slots, &lor171_count, lor171_dtor),
                 0x13572468);
        lor171_count = -2;
        expect_i("lor171 neg count preserves eax",
                 ow_live_object_release(-99, lor171_slots, &lor171_count, lor171_dtor),
                 -99);
        expect_i("lor171 no calls when <=0", lor171_calls, 0);

        memset(lor171_slots, 0, sizeof lor171_slots);
        lor171_slots[0] = (uint32_t)(uintptr_t)obj0;
        lor171_slots[1] = 0;
        lor171_slots[2] = (uint32_t)(uintptr_t)obj2;
        lor171_count = 1;
        lor171_grow_once = 1;
        lor171_calls = 0;
        expect_i("lor171 dynamic count ret",
                 ow_live_object_release(0x55, lor171_slots, &lor171_count, lor171_dtor),
                 0x701);
        expect_i("lor171 two dtors ran", lor171_calls, 2);
        expect_i("lor171 fn0", (int32_t)lor171_seen_fn[0], (int32_t)0x11110000u);
        expect_i("lor171 fn2", (int32_t)lor171_seen_fn[1], (int32_t)0x22220000u);
        expect_i("lor171 slots cleared", (int32_t)(lor171_slots[0] | lor171_slots[1] | lor171_slots[2]), 0);
        expect_i("lor171 count not zeroed", lor171_count, 3);

        lor171_slots[0] = (uint32_t)(uintptr_t)obj0;
        lor171_slots[1] = 0;
        lor171_count = 2;
        lor171_calls = 0;
        expect_i("lor171 trailing NULL returns 0",
                 ow_live_object_release(0x99, lor171_slots, &lor171_count, lor171_dtor), 0);
    }

    /* 2. music_stop (0x4B59D0) and cd_music_stop (0x4F96A0) */
    {
        int32_t s_c028 = 7, s_c1d4 = 8;
        uint8_t tracks[0x120];
        size_t off;
        memset(tracks, 0xAA, sizeof tracks);
        cd171_reset();
        expect_i("music_stop ret", ow_music_stop(&s_c028, &s_c1d4, tracks, 0xA045B8u, &cd171_vops), 0xE0);
        expect_i("music_stop c028", s_c028, -2);
        expect_i("music_stop c1d4", s_c1d4, -1);
        expect_i("music_stop called 4F96A0", (int32_t)cd171_v_addrs[0], 0x4F96A0);
        expect_i("music_stop arg eax", cd171_v_eax[0], 0xA045B8);
        expect_i("music_stop arg edx", cd171_v_edx[0], -2);
        expect_i("music_stop arg ebx", cd171_v_ebx[0], -1);
        expect_i("music_stop slot0 untouched", *(uint32_t *)tracks == 0xAAAAAAAAu, 1);
        for (off = 0x20u; off <= 0xE0u; off += 0x20u) {
            expect_i("music_stop cleared slot", *(int32_t *)(tracks + off), 0);
            expect_i("music_stop neighbor intact", *(uint32_t *)(tracks + off + 4) == 0xAAAAAAAAu, 1);
        }
        expect_i("music_stop slot 0x100 untouched", *(uint32_t *)(tracks + 0x100) == 0xAAAAAAAAu, 1);

        cd171_reset();
        expect_i("cd_music_stop ret", ow_cd_music_stop(tracks, &cd171_vops), 0x555);
        expect_i("cd_music_stop va", (int32_t)cd171_v_addrs[0], 0x4F86C4);
        expect_i("cd_music_stop obj", cd171_v_eax[0], (int32_t)(uintptr_t)tracks);
        expect_i("cd_music_stop cmd 5", cd171_v_edx[0], 5);
    }

    /* 3. cd_audio_command (0x4F86C4) */
    {
        uint8_t cd[0x30];
        memset(cd, 0, sizeof cd);
        /* Closed device skips cases 4, 5, 7, 8 without MCI or TerminateThread. */
        cd171_reset();
        expect_i("cd cmd 5 closed", ow_cd_audio_command(cd, 5, &cd171_aops, &cd171_vops), 0);
        expect_i("cd cmd 4 closed", ow_cd_audio_command(cd, 4, &cd171_aops, &cd171_vops), 0);
        expect_i("cd cmd 7 closed", ow_cd_audio_command(cd, 7, &cd171_aops, &cd171_vops), 0);
        expect_i("cd cmd 8 closed", ow_cd_audio_command(cd, 8, &cd171_aops, &cd171_vops), 0);
        expect_i("cd cmd 10 default", ow_cd_audio_command(cd, 10, &cd171_aops, &cd171_vops), 0);
        expect_i("cd closed no mci", cd171_mci_n + cd171_term_n + cd171_err_n, 0);

        /* Open device case 5: terminates thread, clears +0x1C, sends MCI_STOP. */
        *(uint32_t *)(cd + 0x00) = 0x77u;
        *(uint32_t *)(cd + 0x1C) = 0x999u;
        *(uint32_t *)(cd + 0x24) = 1u;
        cd171_reset();
        expect_i("cd cmd 5 open", ow_cd_audio_command(cd, 5, &cd171_aops, &cd171_vops), 0);
        expect_i("cd cmd 5 term", cd171_term_n, 1);
        expect_i("cd cmd 5 term handle", (int32_t)cd171_term_h, 0x999);
        expect_i("cd cmd 5 cleared thread", (int32_t)*(uint32_t *)(cd + 0x1C), 0);
        expect_i("cd cmd 5 mci msg", (int32_t)cd171_mci_msgs[0], 0x808);
        expect_i("cd cmd 5 mci dev", (int32_t)cd171_mci_devs[0], 0x77);

        /* Case 4: already paused (0x20D) skips MCI_PAUSE; playing sends MCI_PAUSE. */
        cd171_reset();
        cd171_mci_status_val = 0x20Du;
        expect_i("cd cmd 4 already paused", ow_cd_audio_command(cd, 4, &cd171_aops, &cd171_vops), 0);
        expect_i("cd cmd 4 status only", cd171_mci_n, 1);
        expect_i("cd cmd 4 status item", (int32_t)cd171_mci_items[0], 4);
        cd171_reset();
        cd171_mci_status_val = 0x20Eu;
        expect_i("cd cmd 4 pause sent", ow_cd_audio_command(cd, 4, &cd171_aops, &cd171_vops), 0);
        expect_i("cd cmd 4 two mci calls", cd171_mci_n, 2);
        expect_i("cd cmd 4 pause msg", (int32_t)cd171_mci_msgs[1], 0x809);

        /* Case 7 & 8 door open/close + 0x123 IDRETRY retry loop */
        cd171_reset();
        cd171_mci_ret[0] = 0x123u;
        cd171_mci_ret[1] = 0u;
        cd171_msgbox_ret[0] = 4; /* IDRETRY */
        expect_i("cd cmd 7 retry succeeds", ow_cd_audio_command(cd, 7, &cd171_aops, &cd171_vops), 0);
        expect_i("cd cmd 7 mci retries", cd171_mci_n, 2);
        expect_i("cd cmd 7 mci flags", (int32_t)cd171_mci_flags[0], 0x100);
        expect_i("cd cmd 7 errstr", cd171_err_n, 1);
        expect_i("cd cmd 7 msgbox st0", cd171_v_st0[0], 0);

        cd171_reset();
        cd171_mci_ret[0] = 0x123u;
        cd171_msgbox_ret[0] = 2; /* IDCANCEL */
        expect_i("cd cmd 8 cancel stops", ow_cd_audio_command(cd, 8, &cd171_aops, &cd171_vops), 0x123);
        expect_i("cd cmd 8 mci flags", (int32_t)cd171_mci_flags[0], 0x200);
        expect_i("cd cmd 8 single attempt", cd171_mci_n, 1);

        /* Cases 0, 1, 2, 3, 6, 9 helper dispatches */
        cd171_reset();
        expect_i("cd cmd 0", ow_cd_audio_command(cd, 0, &cd171_aops, &cd171_vops), 0x10);
        expect_i("cd cmd 0 drive", cd171_v_edx[1], 'E');
        expect_i("cd cmd 1", ow_cd_audio_command(cd, 1, &cd171_aops, &cd171_vops), 0x11);
        expect_i("cd cmd 2", ow_cd_audio_command(cd, 2, &cd171_aops, &cd171_vops), 0x12);
        expect_i("cd cmd 3", ow_cd_audio_command(cd, 3, &cd171_aops, &cd171_vops), 0x13);
        expect_i("cd cmd 6", ow_cd_audio_command(cd, 6, &cd171_aops, &cd171_vops), 0x16);
        expect_i("cd cmd 9", ow_cd_audio_command(cd, 9, &cd171_aops, &cd171_vops), 0x19);
    }

    /* 4. cd_has_audio_tracks (0x4F84A8) and cd_music_available (0x4B629C) */
    {
        uint8_t cd[0x30];
        int32_t out = 777;
        int32_t open_flag = 0, track_word = 0;
        uint64_t r;
        memset(cd, 0, sizeof cd);
        cd171_reset();
        r = ow_cd_has_audio_tracks(cd, &out, &cd171_aops);
        expect_i("cd_tracks closed eax", (int32_t)(uint32_t)r, 0);
        expect_i("cd_tracks closed edx", (int32_t)(uint32_t)(r >> 32), (int32_t)(uintptr_t)&out);
        expect_i("cd_tracks closed out untouched", out, 777);

        *(uint32_t *)(cd + 0x00) = 0x33u;
        *(uint32_t *)(cd + 0x24) = 1u;
        cd171_mci_status_val = 1u;
        r = ow_cd_has_audio_tracks(cd, &out, &cd171_aops);
        expect_i("cd_tracks open ok eax", (int32_t)(uint32_t)r, 0);
        expect_i("cd_tracks open ok edx", (int32_t)(uint32_t)(r >> 32), 0);
        expect_i("cd_tracks open out", out, 1);
        expect_i("cd_tracks item 5", (int32_t)cd171_mci_items[0], 5);

        cd171_reset();
        cd171_mci_ret[0] = 0x111u;
        out = 99;
        r = ow_cd_has_audio_tracks(cd, &out, &cd171_aops);
        expect_i("cd_tracks err eax", (int32_t)(uint32_t)r, 0x111);
        expect_i("cd_tracks err edx", (int32_t)(uint32_t)(r >> 32), 0x111);
        expect_i("cd_tracks err zeroes out", out, 0);

        cd171_reset();
        expect_i("cd_avail closed", ow_cd_music_available(cd, &open_flag, &track_word, &cd171_vops), 0);
        open_flag = 1;
        cd171_discs_ret = 2;
        track_word = (int32_t)0xFFFE0000u; /* tag = -2 != 0x1B */
        cd171_tracks_out = 1;
        expect_i("cd_avail wrong tag sar",
                 ow_cd_music_available(cd, &open_flag, &track_word, &cd171_vops),
                 (int32_t)0xFFFFFF00u);
        track_word = 0x001B0000;
        cd171_tracks_out = 1;
        expect_i("cd_avail tag 1B ok", ow_cd_music_available(cd, &open_flag, &track_word, &cd171_vops), 1);
        cd171_tracks_out = 0;
        expect_i("cd_avail no media", ow_cd_music_available(cd, &open_flag, &track_word, &cd171_vops), 0);
        cd171_discs_ret = 0x400; /* outside 1..3 skips tag check, preserves hi bits */
        cd171_tracks_out = 1;
        expect_i("cd_avail disc 0x400 hi bits", ow_cd_music_available(cd, &open_flag, &track_word, &cd171_vops), 0x401);
    }

    /* 5. mission_menu_init (0x46BE14) */
    {
        static uint8_t m_main[0x290], m_audio[0x290], t_cd[0x290], t_nocd[0x290];
        static uint8_t m_oth[4][0x290], t_fog[0x1A0], t_mus[0x1A0], m_res[0x1A0];
        static uint8_t keys[17], modes[12 * 12];
        static const ow_sound_ops m_ops = { mmi171_call };
        static const ow_string_load_ops m_sops = { mmi171_load_str, mmi171_fmt_msg };
        void *handle = (void *)0x1234;
        int32_t fog_v = 1, mus_v = 0, mx = 0, my = 0, mact = 9, mfc = 9, m800 = 0, m804 = 9, mh = 0;
        uint32_t audio_slot = 0xABCD, mcur = 0;
        ow_mission_menu_init_globals g;
        int i;

        memset(m_main, 0, sizeof m_main);
        memset(t_cd, 0, sizeof t_cd);
        memset(t_nocd, 0, sizeof t_nocd);
        memset(m_oth, 0, sizeof m_oth);
        *(int32_t *)(m_main + 0) = 2;
        *(int32_t *)(m_main + 4) = 77;
        *(int32_t *)(m_main + 8) = 0x101;
        *(int32_t *)(m_main + 12) = 0x102;
        *(int32_t *)(m_main + 0x38) = 0x110;
        *(int32_t *)(m_main + 0x38 + 0x3C) = 0x111;

        *(int32_t *)(t_cd + 0) = 1;
        *(int32_t *)(t_cd + 8) = 0x201;
        *(int32_t *)(t_cd + 12) = 0x202;
        *(int32_t *)(t_cd + 0x38) = 0x210;

        *(int32_t *)(t_nocd + 0) = 1;
        *(int32_t *)(t_nocd + 8) = 0x301;
        *(int32_t *)(t_nocd + 12) = 0x302;
        *(int32_t *)(t_nocd + 0x38) = 0x310;

        for (i = 0; i < 4; i++) {
            *(int32_t *)(m_oth[i] + 0) = 1;
            *(int32_t *)(m_oth[i] + 4) = 55;
            *(int32_t *)(m_oth[i] + 8) = 0x400 + i * 0x10;
            *(int32_t *)(m_oth[i] + 12) = 0x401 + i * 0x10;
            *(int32_t *)(m_oth[i] + 0x38) = 0x402 + i * 0x10;
        }
        for (i = 0; i < 12; i++) {
            *(int32_t *)(modes + i * 12) = 320 + i * 100;
            *(int32_t *)(modes + i * 12 + 4) = 240 + i * 50;
        }

        g.string_handle_slot = &handle;
        g.shortcut_keys = keys;
        g.menu_main = m_main;
        g.menu_audio = m_audio;
        g.tpl_audio_cd = t_cd;
        g.tpl_audio_nocd = t_nocd;
        g.cb_audio_cd = 0x46DA2Cu;
        g.cb_audio_nocd = 0x46DAD4u;
        for (i = 0; i < 4; i++) g.menu_other[i] = m_oth[i];
        g.toggle_fog = t_fog;
        g.fog_val = &fog_v;
        g.cb_fog = 0x46D958u;
        g.toggle_music = t_mus;
        g.music_val = &mus_v;
        g.cb_music = 0x46DBC8u;
        g.menu_res = m_res;
        g.cb_res = 0x46D540u;
        g.display_modes = modes;
        g.display_dev = 0x1353B38u;
        g.font_obj = 0x720808u;
        g.audio_obj_slot = &audio_slot;
        g.menu_x = &mx;
        g.menu_y = &my;
        g.menu_active = &mact;
        g.menu_state_fc = &mfc;
        g.menu_state_800 = &m800;
        g.menu_state_804 = &m804;
        g.menu_current = &mcur;
        g.menu_item_h = &mh;

        mmi171_net = 0;
        mmi171_cd_avail = 1;
        mmi171_modes = 12; /* caps to 10 */
        mmi171_height = 15; /* 15 * 1.5 + 52.0 = 74.5 -> 74 */
        expect_i("mmi171 ret", ow_mission_menu_init(&g, &m_ops, &m_sops), 0);
        expect_i("mmi171 key0", keys[0], 40);
        expect_i("mmi171 key16", keys[16], 56);
        expect_str("mmi171 sp main title", (const char *)(m_main + 0x10), "S102");
        expect_str("mmi171 main item0", (const char *)(m_main + 0x3C), "S110");
        expect_str("mmi171 main item1", (const char *)(m_main + 0x78), "S111");
        expect_i("mmi171 cd cb", (int32_t)*(uint32_t *)(m_main + 0x70), 0x46DA2C);
        expect_str("mmi171 cd audio title", (const char *)(m_audio + 0x10), "S202");
        expect_str("mmi171 cd audio item0", (const char *)(m_audio + 0x3C), "S210");
        expect_i("mmi171 fog count", *(int32_t *)(t_fog + 0), 2);
        expect_i("mmi171 fog cur", *(int32_t *)(t_fog + 4), 1);
        expect_i("mmi171 fog cb", (int32_t)*(uint32_t *)(t_fog + 0x198), 0x46D958);
        expect_str("mmi171 fog s0", (const char *)(t_fog + 8), "S7935");
        expect_str("mmi171 fog s1", (const char *)(t_fog + 0x30), "S7936");
        expect_str("mmi171 mus s0", (const char *)(t_mus + 8), "S7940");
        expect_str("mmi171 mus s1", (const char *)(t_mus + 0x30), "S793F");
        expect_i("mmi171 res capped 10", *(int32_t *)(m_res + 0), 10);
        expect_str("mmi171 res0", (const char *)(m_res + 8), "320x240");
        expect_str("mmi171 res9", (const char *)(m_res + 8 + 9 * 0x28), "1220x690");
        expect_i("mmi171 res cb", (int32_t)*(uint32_t *)(m_res + 0x19C), 0x46D540);
        expect_str("mmi171 font text", mmi171_last_text, "S110");
        expect_i("mmi171 item_h", mh, 15);
        expect_i("mmi171 menu_y odd chop", my, 74);
        expect_i("mmi171 menu_x", mx, 20);
        expect_i("mmi171 menu_cur", (int32_t)mcur, (int32_t)(uintptr_t)m_main);
        expect_i("mmi171 main+4 zero", *(int32_t *)(m_main + 4), 0);
        expect_i("mmi171 oth3+4 zero", *(int32_t *)(m_oth[3] + 4), 0);
        expect_i("mmi171 active/fc/800/804", (mact == 0 && mfc == 0 && m800 == 1 && m804 == 0), 1);

        /* Net + no-CD + even height + zero modes */
        mmi171_net = 1;
        mmi171_cd_avail = 0;
        mmi171_modes = 0;
        mmi171_height = 14; /* 14 * 1.5 + 52.0 = 73 */
        expect_i("mmi171 net ret", ow_mission_menu_init(&g, &m_ops, &m_sops), 0);
        expect_str("mmi171 net main title", (const char *)(m_main + 0x10), "S101");
        expect_i("mmi171 nocd cb", (int32_t)*(uint32_t *)(m_main + 0x70), 0x46DAD4);
        expect_str("mmi171 nocd audio title", (const char *)(m_audio + 0x10), "S301");
        expect_str("mmi171 net oth3 title", (const char *)(m_oth[3] + 0x10), "S430");
        expect_i("mmi171 res 0", *(int32_t *)(m_res + 0), 0);
        expect_i("mmi171 menu_y even", my, 73);
    }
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

static int lz9_net, lz9_rect_hits, lz9_chat_hits;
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
        return lz9_net;
    if ((va == 0x490DB0u || va == 0x4A4710u) &&
        a->eax != (int32_t)(uintptr_t)(lz9_lb + 0x1C)) {
        const uint8_t *loc = (const uint8_t *)(uintptr_t)a->eax;
        expect_i("chat x", a->edx, 10);
        expect_i("chat y", a->ebx, 350);
        expect_i("chat width", a->ecx, 300);
        expect_i("chat height", a->stack[0], 20);
        expect_i("chat saved x", get32(loc, 8), 10);
        expect_i("chat saved y", get32(loc, 0xC), 350);
        expect_i("chat saved width", get32(loc, 0x10), 300);
        expect_i("chat saved height", get32(loc, 0x14), 20);
        if (va == 0x490DB0u)
            ++lz9_rect_hits;
        else
            ++lz9_chat_hits;
    }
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
    static uint8_t window[0x3C];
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
    lz9_net = lz9_rect_hits = lz9_chat_hits = 0;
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
    lz9_wr32(window, 0x38, 1);
    LZG.window = window;
    LZG.state_135638c = &lz9_st638c;
    LZG.chat_prompt = "PROMPT";
    LZG.chat_clear = "CLEAR";
    for (i = 0; i < 18; i++)
        LZG.snd[i] = "SND";
}

static void run139_cases(void)
{
    /* Local multiplayer setup, stubbed session exits before the frame loop. */
    lz9_reset();
    lz9_net = 1;
    lz9_wr32(lz9_q, 0x30, 1);
    lz9_q[0x14] = 42;
    expect_i("chat exit", ow_mission_run(&LZG, &lz9_ops, &lz9_sops), 0);
    expect_i("chat rect called", lz9_rect_hits, 1);
    expect_i("chat control called", lz9_chat_hits, 1);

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
static uint8_t ls1_display[0x74];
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
    memset(ls1_display, 0x55, sizeof ls1_display);
    LSG.display_dev = (int32_t)(uintptr_t)ls1_display;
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
    expect_i("ls1 err display intact", get32(ls1_display, 0x6C), 0x55555555);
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
        expect_i("ls1 logo display", get32(ls1_display, 0x6C), 0);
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
    expect_i("ls1 mission display", get32(ls1_display, 0x6C), 1);
    expect_i("ls1 no original setter", ls1_count(0x4EFABCu), 0);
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

/* ---- Batch 172 unit tests ---- */
static uint32_t m172_t_rd32(const uint8_t *p, size_t off)
{
    uint32_t v;
    memcpy(&v, p + off, 4);
    return v;
}

static void m172_t_wr32(uint8_t *p, size_t off, uint32_t v)
{
    memcpy(p + off, &v, 4);
}

static uint16_t m172_t_rd16(const uint8_t *p, size_t off)
{
    uint16_t v;
    memcpy(&v, p + off, 2);
    return v;
}

static void m172_t_wr16(uint8_t *p, size_t off, uint16_t v)
{
    memcpy(p + off, &v, 2);
}

/* qmix_open_wave_search fake ops */
static int qm172_join_n, qm172_open_n;
static char qm172_paths[4][64];
static int32_t qm172_ret[4];
static int32_t *qm172_mut_cnt;

static int32_t qm172_call_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4CEC10u) {
        char *dst = (char *)(uintptr_t)(uint32_t)a->eax;
        const char *dir = (const char *)(uintptr_t)(uint32_t)a->ebx;
        const char *rel = (const char *)(uintptr_t)(uint32_t)a->ecx;
        qm172_join_n++;
        strcpy(dst, dir);
        strcat(dst, "\\");
        strcat(dst, rel);
    }
    return 0;
}

static int32_t qm172_open_wave(int32_t session, const char *path,
                               int32_t a3, int32_t flags)
{
    int idx = qm172_open_n++;
    (void)session;
    (void)a3;
    (void)flags;
    if (idx < 4)
        strcpy(qm172_paths[idx], path);
    if (qm172_mut_cnt != NULL && idx == 0)
        *qm172_mut_cnt = 1;
    return idx < 4 ? qm172_ret[idx] : 0;
}

static const ow_qmix_open_wave_ops qm172_ops = {
    qm172_call_regs, qm172_open_wave
};

/* Shared call recorder for mission172 functions */
static int m172_n;
static uint32_t m172_vas[64];
static ow_cb_args m172_args[64];
static uint8_t m172_node[0xC0];
static int32_t m172_voff[3];
static int32_t m172_vbasis[9];
static uint8_t m172_vw[8];
static int32_t m172_dist_ret;
static int32_t m172_t1_ret[3], m172_t2_ret[3];
static int m172_mul_idx;
static int32_t m172_disp_h;
static int32_t m172_d3d_flag;
static uint8_t m172_pkts[4][24];
static int m172_pkt_n;
static int32_t m172_view_w, m172_view_h, m172_sx, m172_sy, m172_cx, m172_cy;
static uint8_t m172_keys[128];
static uint8_t m172_binds[256 * 2];
static uint32_t m172_sub_fns[8], m172_sub_objs[8], m172_sub_vts[8];
static int m172_sub_n;
static uint8_t *m172_hud_check;
static int32_t m172_hud_22a4_at_dabc;

static void m172_reset(void)
{
    m172_n = 0;
    m172_mul_idx = 0;
    m172_pkt_n = 0;
    m172_sub_n = 0;
    m172_hud_check = NULL;
    m172_hud_22a4_at_dabc = -1;
    memset(m172_vas, 0, sizeof m172_vas);
    memset(m172_args, 0, sizeof m172_args);
    memset(m172_pkts, 0, sizeof m172_pkts);
}

static int32_t m172_call_regs(uint32_t va, ow_cb_args *a)
{
    int idx = m172_n++;
    if (idx < 64) {
        m172_vas[idx] = va;
        m172_args[idx] = *a;
    }
    if (va == 0x4CC834u)
        return (int32_t)(uintptr_t)m172_node;
    if (va == 0x4E1D00u)
        return (int32_t)(uintptr_t)m172_voff;
    if (va == 0x4E1D20u)
        return (int32_t)(uintptr_t)m172_vbasis;
    if (va == 0x4C68B8u)
        return m172_dist_ret;
    if (va == 0x4C6684u) {
        int32_t *out = (int32_t *)(uintptr_t)(uint32_t)a->ebx;
        const int32_t *src = (m172_mul_idx++ & 1) == 0 ? m172_t1_ret : m172_t2_ret;
        out[0] = src[0];
        out[1] = src[1];
        out[2] = src[2];
        return 0;
    }
    if (va == 0x4C6610u) {
        const int32_t *in = (const int32_t *)(uintptr_t)(uint32_t)a->edx;
        int32_t *out = (int32_t *)(uintptr_t)(uint32_t)a->ebx;
        out[0] = in[0] * 2;
        out[1] = in[1] * 3;
        out[2] = in[2] * 4;
        return 0;
    }
    if (va == 0x4EE38Au) {
        char *buf = (char *)(uintptr_t)(uint32_t)a->stack[0];
        const char *fmt = (const char *)(uintptr_t)(uint32_t)a->stack[1];
        const char *lbl = (const char *)(uintptr_t)(uint32_t)a->stack[2];
        sprintf(buf, fmt, lbl, (int)a->stack[3], (int)a->stack[4]);
        return (int32_t)strlen(buf);
    }
    if (va == 0x4E72C8u)
        return 640;
    if (va == 0x4E72D4u)
        return m172_disp_h;
    if (va == 0x4E0610u)
        return m172_sx;
    if (va == 0x4E0630u)
        return m172_sy;
    if (va == 0x4E0704u)
        return (int32_t)(uintptr_t)m172_vw;
    if (va == 0x4E1C8Cu) {
        int32_t *cx = (int32_t *)(uintptr_t)(uint32_t)a->edx;
        int32_t *cy = (int32_t *)(uintptr_t)(uint32_t)a->ebx;
        *cx = m172_cx;
        *cy = m172_cy;
        return 0;
    }
    if (va == 0x4E06D4u) {
        int32_t *w = (int32_t *)(uintptr_t)(uint32_t)a->eax;
        int32_t *h = (int32_t *)(uintptr_t)(uint32_t)a->edx;
        *w = m172_view_w;
        *h = m172_view_h;
        return 0;
    }
    if (va == 0x4E729Cu)
        return m172_d3d_flag;
    if (va == 0x4F32C4u) {
        if (m172_pkt_n < 4)
            memcpy(m172_pkts[m172_pkt_n], (const void *)(uintptr_t)(uint32_t)a->eax, 24);
        m172_pkt_n++;
        return 0;
    }
    if (va == 0x43DABCu) {
        if (m172_hud_check != NULL)
            m172_hud_22a4_at_dabc = (int32_t)m172_t_rd32(m172_hud_check, 0x22A4u);
        return 0;
    }
    if (va == 0x5000D6u) {
        char *dst = (char *)(uintptr_t)(uint32_t)a->eax;
        const char *src = (const char *)(uintptr_t)(uint32_t)a->edx;
        strncpy(dst, src, (size_t)a->ebx);
        return a->eax;
    }
    if (va == 0x4CEF20u) {
        const char *s1 = (const char *)(uintptr_t)(uint32_t)a->eax;
        const char *s2 = (const char *)(uintptr_t)(uint32_t)a->edx;
        return strcmp(s1, s2);
    }
    if (va == 0x4CDC84u)
        return (int32_t)m172_keys[a->eax & 0x7F];
    if (va == 0x4F36FCu)
        return (int32_t)ow_binding_key_code((uint32_t)a->eax, a->edx, m172_binds);
    return 0;
}

static const ow_sound_ops m172_ops = { m172_call_regs };

static int32_t m172_lstrcpy(char *dst, const char *src)
{
    strcpy(dst, src);
    return (int32_t)(uintptr_t)dst;
}

static void m172_sub_draw(uint32_t fn, uint32_t sub, uint32_t vt)
{
    if (m172_sub_n < 8) {
        m172_sub_fns[m172_sub_n] = fn;
        m172_sub_objs[m172_sub_n] = sub;
        m172_sub_vts[m172_sub_n] = vt;
    }
    m172_sub_n++;
}

static void mission172_cases(void)
{
    /* 1. qmix_open_wave_search (0x4D363C) */
    {
        uint8_t dis = 1;
        int32_t cnt = 3;
        const char *dirs[3] = { "A", "B", "C" };
        int32_t types[3] = { 5, 1, 2 };
        ow_qmix_open_wave_globals g;
        g.disabled = &dis;
        g.search_count = &cnt;
        g.dirs = dirs;
        g.types = types;

        qm172_join_n = qm172_open_n = 0;
        qm172_mut_cnt = NULL;
        expect_i("qm172 disabled",
                 ow_qmix_open_wave_search(1, "x.wav", 0, 0, &g, &qm172_ops), 0);
        dis = 0;
        expect_i("qm172 session0",
                 ow_qmix_open_wave_search(0, "x.wav", 0, 0, &g, &qm172_ops), 0);
        cnt = 0;
        expect_i("qm172 cnt0",
                 ow_qmix_open_wave_search(1, "x.wav", 0, 0, &g, &qm172_ops), 0);

        cnt = 3;
        qm172_ret[0] = 0;
        qm172_ret[1] = 0x777;
        expect_i("qm172 skip5 win2",
                 ow_qmix_open_wave_search(1, "hit.wav", 2, 3, &g, &qm172_ops), 0x777);
        expect_i("qm172 join count", qm172_join_n, 2);
        expect_i("qm172 path0", strcmp(qm172_paths[0], "B\\hit.wav"), 0);
        expect_i("qm172 path1", strcmp(qm172_paths[1], "C\\hit.wav"), 0);

        /* Mid-loop count mutation */
        cnt = 3;
        types[0] = 1;
        qm172_join_n = qm172_open_n = 0;
        qm172_ret[0] = 0;
        qm172_ret[1] = 0x999;
        qm172_mut_cnt = &cnt;
        expect_i("qm172 mut stop",
                 ow_qmix_open_wave_search(1, "m.wav", 0, 0, &g, &qm172_ops), 0);
        expect_i("qm172 mut calls", qm172_open_n, 1);
        qm172_mut_cnt = NULL;
    }

    /* 2. pickups_draw (0x46E184) */
    {
        static uint8_t recs[4 * 0x94];
        int16_t cnt = -1;
        uint8_t disp_obj[8];
        ow_pickups_draw_globals g;
        g.count_word = &cnt;
        g.records = recs;
        memset(recs, 0, sizeof recs);
        m172_voff[0] = 10; m172_voff[1] = 20; m172_voff[2] = 30;

        m172_reset();
        expect_i("pk172 neg cnt", ow_pickups_draw(disp_obj, &g, &m172_ops), -1);
        expect_i("pk172 neg calls", m172_n, 2);

        cnt = 3;
        /* Slot 0: inactive */
        recs[0 * 0x94 + 0x90] = 0;
        /* Slot 1: active + hidden */
        recs[1 * 0x94 + 0x90] = 1;
        recs[1 * 0x94 + 0x91] = 1;
        /* Slot 2: active + visible, boundary exact == passes */
        recs[2 * 0x94 + 0x90] = 1;
        recs[2 * 0x94 + 0x91] = 0;
        m172_t_wr32(recs + 2 * 0x94, 0x0Cu, 100u);
        m172_t_wr32(recs + 2 * 0x94, 0x10u, 50u); /* neg_r = -50 */
        m172_dist_ret = 100; /* == passes */
        m172_t1_ret[0] = -50; m172_t1_ret[1] = -50; m172_t1_ret[2] = -50;
        m172_t2_ret[0] = -50; m172_t2_ret[1] = -50; m172_t2_ret[2] = -999; /* t2.z ignored! */
        m172_reset();
        expect_i("pk172 draw ret", ow_pickups_draw(disp_obj, &g, &m172_ops), 3);
        expect_i("pk172 sprite called", m172_vas[m172_n - 1] == 0x4D4E18u, 1);
        expect_i("pk172 sprite arg", m172_args[m172_n - 1].edx,
                 (int32_t)(uintptr_t)(recs + 2 * 0x94 + 0x18));

        /* Distance > fails */
        m172_dist_ret = 101;
        m172_reset();
        (void)ow_pickups_draw(disp_obj, &g, &m172_ops);
        expect_i("pk172 dist culled", m172_vas[m172_n - 1] == 0x4D4E18u, 0);

        /* t1.z < neg_r fails */
        m172_dist_ret = 50;
        m172_t1_ret[2] = -51;
        m172_reset();
        (void)ow_pickups_draw(disp_obj, &g, &m172_ops);
        expect_i("pk172 t1 culled", m172_vas[m172_n - 1] == 0x4D4E18u, 0);
    }

    /* 3. nuke_clear (0x4E71CC) and particles_step (0x431F88) */
    {
        static uint8_t slots[100 * 0x30];
        uint8_t nuke[0x60], nuke2[0x60], kind[0x20];
        memset(nuke, 0xAA, sizeof nuke);
        expect_i("nk172 ret", ow_nuke_clear(nuke) == nuke, 1);
        expect_i("nk172 off4", (int32_t)m172_t_rd32(nuke, 4u), 0);
        expect_i("nk172 off50", (int32_t)m172_t_rd32(nuke, 0x50u), 0);
        expect_i("nk172 keep8", (int32_t)nuke[8], 0xAA);

        memset(slots, 0, sizeof slots);
        memset(kind, 0, sizeof kind);
        kind[0x0D] = 4; /* max frame */
        kind[0x0E] = 5; /* step */

        /* Slot 0: active, ramps nuke up (frame 1 -> 2 < 3, lvl 20 < 30 -> +2),
         * rem = (4 + 8) - 5 = 7 >= 4 -> clamps to 4, neg odd vel*dt truncates toward 0 */
        memset(nuke, 0, sizeof nuke);
        m172_t_wr32(nuke, 0x48u, 20u);
        slots[0] = 1;
        m172_t_wr16(slots, 4u, 10u);
        m172_t_wr16(slots, 6u, 3u);
        slots[8] = 0;
        slots[9] = 4;
        slots[0x0A] = 1;
        m172_t_wr32(slots, 0x0Cu, (uint32_t)(uintptr_t)kind);
        m172_t_wr32(slots, 0x10u, 100u);
        m172_t_wr32(slots, 0x1Cu, (uint32_t)-3); /* (-3 * 3) / 2 = -4 (not -5!) */
        m172_t_wr32(slots, 0x2Cu, (uint32_t)(uintptr_t)nuke);

        /* Slot 1: frame 3 -> 4 >= max_frame, nuke lvl 14 <= 0x0E -> cleared & zeroed,
         * p[8]==0 -> expires p[0]=0, STILL steps position */
        memset(nuke2, 0, sizeof nuke2);
        m172_t_wr32(nuke2, 0x48u, 0x0Eu);
        slots[0x30 + 0] = 1;
        slots[0x30 + 8] = 0;
        slots[0x30 + 9] = 4;
        slots[0x30 + 0x0A] = 3;
        m172_t_wr32(slots + 0x30, 0x0Cu, (uint32_t)(uintptr_t)kind);
        m172_t_wr32(slots + 0x30, 0x10u, 50u);
        m172_t_wr32(slots + 0x30, 0x1Cu, 10u);
        m172_t_wr32(slots + 0x30, 0x2Cu, (uint32_t)(uintptr_t)nuke2);

        /* Slot 2: loop counter p[8]=2 decrements instead of expiring */
        slots[0x60 + 0] = 1;
        slots[0x60 + 8] = 2;
        slots[0x60 + 9] = 5;
        slots[0x60 + 0x0A] = 3;
        m172_t_wr32(slots + 0x60, 0x0Cu, (uint32_t)(uintptr_t)kind);

        m172_reset();
        ow_particles_step(3, slots, &m172_ops);
        expect_i("pt172 s0 frame", slots[0x0A], 2);
        expect_i("pt172 s0 w4", (int32_t)m172_t_rd16(slots, 4u), 13);
        expect_i("pt172 s0 rem", slots[9], 2); /* (4+3)-5=2 < 4 */
        expect_i("pt172 s0 nuke up va", (int32_t)m172_vas[0], 0x4E723C);
        expect_i("pt172 s0 nuke up lvl", m172_args[0].edx, 22);
        expect_i("pt172 s0 neg trunc", (int32_t)m172_t_rd32(slots, 0x10u), 96);
        expect_i("pt172 s1 nuke clr va", (int32_t)m172_vas[1], 0x4E71CC);
        expect_i("pt172 s1 nuke ptr0", (int32_t)m172_t_rd32(slots + 0x30, 0x2Cu), 0);
        expect_i("pt172 s1 expired", slots[0x30], 0);
        expect_i("pt172 s1 pos stepped", (int32_t)m172_t_rd32(slots + 0x30, 0x10u), 65);
        expect_i("pt172 s2 loop reset", slots[0x60 + 0x0A], 0);
        expect_i("pt172 s2 loop dec", slots[0x60 + 8], 1);
        expect_i("pt172 s2 still live", slots[0x60], 1);

        /* Step == 0 clamps p[9] to 0xFF; nuke ramp down lvl 20 -> 18;
         * final expiry with non-NULL nuke calls 4E71CC without zeroing +0x2C */
        memset(slots, 0, sizeof slots);
        kind[0x0E] = 0;
        kind[0x0D] = 4;
        m172_t_wr32(nuke2, 0x48u, 20u);
        slots[0] = 1;
        slots[8] = 0;
        slots[9] = 0;
        slots[0x0A] = 3;
        m172_t_wr32(slots, 0x0Cu, (uint32_t)(uintptr_t)kind);
        m172_t_wr32(slots, 0x2Cu, (uint32_t)(uintptr_t)nuke2);
        m172_reset();
        ow_particles_step(1, slots, &m172_ops);
        expect_i("pt172 step0 clamp ff", slots[9], 0xFF);
        expect_i("pt172 down va", (int32_t)m172_vas[0], 0x4E723C);
        expect_i("pt172 down lvl", m172_args[0].edx, 18);
        expect_i("pt172 expire nuke va", (int32_t)m172_vas[1], 0x4E71CC);
        expect_i("pt172 expire keep ptr",
                 m172_t_rd32(slots, 0x2Cu) == (uint32_t)(uintptr_t)nuke2, 1);
    }

    /* 4. countdown_draw (0x437238) */
    {
        int32_t vis = 0, mins = 2, secs = 5;
        uint8_t sflag = 0;
        uint8_t style[0x50];
        char lines[5 * 0x80];
        ow_countdown_draw_globals g;
        memset(style, 0, sizeof style);
        memset(lines, 0, sizeof lines);
        strcpy(lines + 0 * 0x80, "L0");
        strcpy(lines + 4 * 0x80, "L4");
        g.visible = &vis;
        g.mins = &mins;
        g.secs = &secs;
        g.label = "TIME";
        g.fmt_countdown = "%s: %02d:%02d";
        g.style = style;
        g.status_flag = &sflag;
        g.status_lines = lines;
        g.status_line5_a = "WIN";
        g.status_line5_b = "LOSE";

        m172_reset();
        ow_countdown_draw(&g, &m172_ops);
        expect_i("cd172 idle calls", m172_n, 0);

        vis = 1;
        sflag = 1;
        m172_disp_h = 481; /* 481 * 0.6875 = 330.6875 -> trunc 330 */
        m172_reset();
        ow_countdown_draw(&g, &m172_ops);
        expect_i("cd172 vis cleared", vis, 0);
        expect_i("cd172 sprintf va", (int32_t)m172_vas[0], 0x4EE38A);
        expect_i("cd172 draw y", m172_args[3].ecx, 330);
        expect_i("cd172 draw s0", m172_args[3].stack[0], 1);
        expect_i("cd172 total calls", m172_n, 10);
        expect_i("cd172 line5 a",
                 strcmp((const char *)(uintptr_t)(uint32_t)m172_args[9].edx, "WIN"), 0);

        sflag = 2;
        m172_reset();
        ow_countdown_draw(&g, &m172_ops);
        expect_i("cd172 status2 calls", m172_n, 6);
        expect_i("cd172 line5 b",
                 strcmp((const char *)(uintptr_t)(uint32_t)m172_args[5].edx, "LOSE"), 0);
    }

    /* 5. hud_view_project_offset (0x4ADFF4), hud_reticle (0x4ADB58),
     *    player_camera_update (0x474CC0) */
    {
        int32_t a[3] = {10, 20, 30}, b[3] = {1, 2, 3}, mat[9], out[3], saved[2];
        uint8_t pkts[2 * 0x40], state[0x18];
        ow_hud_reticle_globals rg;
        int32_t vec[3];
        static uint8_t players[2 * 0x48E4];

        m172_reset();
        expect_i("hv172 ret",
                 ow_hud_view_project_offset(a, mat, b, out, saved, &m172_ops), 66);
        expect_i("hv172 saved0", saved[0], 22);
        expect_i("hv172 saved1", saved[1], 66);

        memset(pkts, 0x77, sizeof pkts);
        memset(state, 0, sizeof state);
        rg.packets = pkts;
        rg.state = state;
        m172_sx = 500;
        m172_sy = 400;
        m172_t_wr16(m172_vw, 0u, 0u);
        m172_t_wr16(m172_vw, 2u, 0u);
        m172_t_wr16(m172_vw, 4u, 640u);
        m172_t_wr16(m172_vw, 6u, 480u);
        m172_cx = 320;
        m172_cy = 240;

        /* vec[2] < 0 -> negated, mode == -1 leaves RGB untouched */
        vec[0] = 20; vec[1] = -10; vec[2] = -100;
        m172_reset();
        ow_hud_reticle(1, vec, -1, &rg, &m172_ops);
        expect_i("hr172 z abs", vec[2], 100);
        expect_i("hr172 proj x", vec[0], 420);
        expect_i("hr172 proj y", vec[1], 200);
        expect_i("hr172 tl x0", (int32_t)(int16_t)m172_t_rd16(pkts + 0x40, 8u), 412);
        expect_i("hr172 tl x1", (int32_t)(int16_t)m172_t_rd16(pkts + 0x40, 0x0Cu), 416);
        expect_i("hr172 br y0", (int32_t)(int16_t)m172_t_rd16(pkts + 0x40, 0x2Au), 208);
        expect_i("hr172 mode-1 rgb", pkts[0x40 + 4], 0x77);

        /* vec[2] == 0 -> 50, mode == 0 -> green (0,0xF8,0), mode == 1 -> red (0xF8,0,0) */
        vec[0] = 10; vec[1] = 5; vec[2] = 0;
        ow_hud_reticle(0, vec, 0, &rg, &m172_ops);
        expect_i("hr172 z50", vec[2], 50);
        expect_i("hr172 mode0 r", pkts[4], 0);
        expect_i("hr172 mode0 g", pkts[5], 0xF8);
        expect_i("hr172 mode0 b", pkts[6], 0);
        ow_hud_reticle(0, vec, 1, &rg, &m172_ops);
        expect_i("hr172 mode1 r", pkts[4], 0xF8);
        expect_i("hr172 mode1 g", pkts[5], 0);

        /* player_camera_update (0x474CC0) */
        memset(players, 0, sizeof players);
        m172_t_wr32(players + 0x48E4, 0x24u, 1000u);
        m172_t_wr32(players + 0x48E4, 0x28u, 2000u);
        m172_t_wr32(players + 0x48E4, 0x2Cu, 3000u);
        m172_t1_ret[0] = 1; m172_t1_ret[1] = 2; m172_t1_ret[2] = 3;
        m172_reset();
        ow_player_camera_update(1, vec, players, &m172_ops);
        expect_i("pc172 calls", m172_n, 6);
        expect_i("pc172 angles ptr", m172_args[0].eax,
                 (int32_t)(uintptr_t)(players + 0x48E4 + 0x2AC));
        expect_i("pc172 reticle va", (int32_t)m172_vas[5], 0x4ADB58);
        expect_i("pc172 reticle mode", m172_args[5].ebx, -1);
    }

    /* 6. player_hud_message_push (0x4740E4), hud_msg_set (0x441614),
     *    player_hud_message_tick (0x474354) */
    {
        static uint8_t player[0x48E4];
        static uint8_t hud[0x2400];
        ow_hud_msg_tick_globals tg;
        char long45[46];
        char long85[86];

        memset(player, 0, sizeof player);
        m172_t_wr32(player, 0x48D4u, 99u);
        m172_t_wr16(m172_vw, 4u, 640u);

        /* Push first message clears timer */
        ow_player_hud_message_push(player, "First", &m172_ops);
        expect_i("mp172 cnt1", (int32_t)m172_t_rd32(player, 0x48D8u), 1);
        expect_i("mp172 timer0", (int32_t)m172_t_rd32(player, 0x48D4u), 0);
        /* Dedup tail */
        ow_player_hud_message_push(player, "First", &m172_ops);
        expect_i("mp172 dedup", (int32_t)m172_t_rd32(player, 0x48D8u), 1);
        /* Non-tail duplicate allowed */
        m172_t_wr32(player, 0x48D4u, 55u);
        ow_player_hud_message_push(player, "Second", &m172_ops);
        expect_i("mp172 timer keep", (int32_t)m172_t_rd32(player, 0x48D4u), 55);
        ow_player_hud_message_push(player, "First", &m172_ops);
        expect_i("mp172 nontail ok", (int32_t)m172_t_rd32(player, 0x48D8u), 3);

        /* 45-char line: no wrap at width 640, wraps at width 320 */
        memset(long45, 'a', 45);
        long45[25] = ' ';
        long45[45] = '\0';
        ow_player_hud_message_push(player, long45, &m172_ops);
        expect_i("mp172 w640 nowrap", (int32_t)m172_t_rd32(player, 0x48D8u), 4);
        m172_t_wr16(m172_vw, 4u, 320u);
        long45[0] = 'b';
        ow_player_hud_message_push(player, long45, &m172_ops);
        expect_i("mp172 w320 wrap", (int32_t)m172_t_rd32(player, 0x48D8u), 6);

        /* >78 chars with no space hard-splits; at count==7 drops 2nd line;
         * write_idx wraps 7 -> 0; count==8 drops completely */
        m172_t_wr16(m172_vw, 4u, 640u);
        ow_player_hud_message_push(player, "Seven", &m172_ops);
        expect_i("mp172 cnt7", (int32_t)m172_t_rd32(player, 0x48D8u), 7);
        memset(long85, 'z', 85);
        long85[85] = '\0';
        ow_player_hud_message_push(player, long85, &m172_ops);
        expect_i("mp172 cnt7->8 drop2", (int32_t)m172_t_rd32(player, 0x48D8u), 8);
        expect_i("mp172 widx wrap0", (int32_t)m172_t_rd32(player, 0x48DCu), 0);
        ow_player_hud_message_push(player, "DropFull", &m172_ops);
        expect_i("mp172 full drop", (int32_t)m172_t_rd32(player, 0x48D8u), 8);

        /* hud_msg_set (0x441614) */
        memset(hud, 0, sizeof hud);
        expect_i("ms172 line0", ow_hud_msg_set(hud, "A", 0, m172_lstrcpy),
                 (int32_t)(uintptr_t)(hud + 0x1AC4));
        expect_i("ms172 line1", ow_hud_msg_set(hud, "B", 1, m172_lstrcpy),
                 (int32_t)(uintptr_t)(hud + 0x1CC8));
        expect_i("ms172 line2", ow_hud_msg_set(hud, "C", 2, m172_lstrcpy),
                 (int32_t)(uintptr_t)(hud + 0x1ECC));
        expect_i("ms172 null", ow_hud_msg_set(hud, NULL, 0, m172_lstrcpy), 0);
        expect_i("ms172 badline", ow_hud_msg_set(hud, "D", 3, m172_lstrcpy),
                 (int32_t)(uintptr_t)"D");
        expect_i("ms172 txt0", strcmp((char *)(hud + 0x1AC4), "A"), 0);
        expect_i("ms172 txt2", strcmp((char *)(hud + 0x1ECC), "C"), 0);

        /* player_hud_message_tick (0x474354) */
        tg.empty0 = "";
        tg.empty1 = "";
        tg.empty2 = "";
        memset(player, 0, sizeof player);
        m172_reset();
        (void)ow_player_hud_message_tick(player, 10, &tg, &m172_ops);
        expect_i("mt172 cnt0 calls", m172_n, 1);
        expect_i("mt172 cnt0 line0", m172_args[0].ebx, 0);

        m172_t_wr32(player, 0x48D8u, 1u);
        m172_t_wr32(player, 0x48D4u, 200u);
        m172_t_wr32(player, 0x4634u, (uint32_t)(uintptr_t)"M0");
        m172_t_wr32(player, 0x4638u, (uint32_t)(uintptr_t)"M1");
        m172_reset();
        (void)ow_player_hud_message_tick(player, 40, &tg, &m172_ops); /* 240: no shift */
        expect_i("mt172 t240 noshift", (int32_t)m172_t_rd32(player, 0x48D8u), 1);
        expect_i("mt172 t240 timer", (int32_t)m172_t_rd32(player, 0x48D4u), 240);
        expect_i("mt172 t240 calls", m172_n, 3);

        m172_reset();
        (void)ow_player_hud_message_tick(player, 1, &tg, &m172_ops); /* 241: shift 1->0 */
        expect_i("mt172 t241 cnt0", (int32_t)m172_t_rd32(player, 0x48D8u), 0);
        expect_i("mt172 t241 timer0", (int32_t)m172_t_rd32(player, 0x48D4u), 0);
        expect_i("mt172 t241 shifted ptr0",
                 strcmp((const char *)(uintptr_t)(uint32_t)m172_args[0].edx, "M1"), 0);
        /* Signed 16-bit dt sign-extension: 0xFFFF -> -1 */
        m172_t_wr32(player, 0x48D8u, 1u);
        m172_t_wr32(player, 0x48D4u, 10u);
        (void)ow_player_hud_message_tick(player, 0x0000FFFF, &tg, &m172_ops);
        expect_i("mt172 dt16 neg", (int32_t)m172_t_rd32(player, 0x48D4u), 9);
    }

    /* 7. hud_panel_bg_draw (0x43DABC) and hud_overlay_draw (0x442644) */
    {
        static uint8_t panel[0x210];
        static uint8_t hud[0x3400];
        static uint32_t vts[5][4];
        int i;

        memset(panel, 0, sizeof panel);
        m172_t_wr32(panel, 0x1F8u, 1u);
        m172_t_wr32(panel, 0x1FCu, 0u);
        m172_reset();
        ow_hud_panel_bg_draw(panel, &m172_ops);
        expect_i("bg172 gated skip", m172_n, 0);

        m172_t_wr32(panel, 0x1FCu, 1u);
        m172_t_wr16(panel, 0x1Eu, 64u);
        m172_t_wr16(panel, 0x20u, 48u);
        m172_t_wr16(panel, 0x24u, 320u);
        m172_t_wr16(panel, 0x26u, 240u);
        m172_view_w = 640;
        m172_view_h = 480;
        m172_d3d_flag = 0;
        m172_reset();
        ow_hud_panel_bg_draw(panel, &m172_ops);
        expect_i("bg172 sw pkts", m172_pkt_n, 2);
        expect_i("bg172 sw first 22", m172_pkts[0][5], 0x22);
        expect_i("bg172 sw second 29", m172_pkts[1][5], 0x29);
        expect_i("bg172 y0 -1", (int32_t)(int16_t)m172_t_rd16(m172_pkts[0], 0x0Au), 47);
        expect_i("bg172 pktA y2", (int32_t)(int16_t)m172_t_rd16(m172_pkts[0], 0x16u), 51);
        expect_i("bg172 pktB y1", (int32_t)(int16_t)m172_t_rd16(m172_pkts[1], 0x16u), 240);

        m172_d3d_flag = 1;
        m172_reset();
        ow_hud_panel_bg_draw(panel, &m172_ops);
        expect_i("bg172 d3d first 29", m172_pkts[0][5], 0x29);
        expect_i("bg172 d3d second 22", m172_pkts[1][5], 0x22);

        memset(hud, 0, sizeof hud);
        m172_reset();
        ow_hud_overlay_draw(hud, m172_sub_draw, &m172_ops);
        expect_i("ov172 skip when !=1", m172_sub_n + m172_n, 0);

        hud[1] = 1;
        for (i = 0; i < 5; i++) {
            vts[i][3] = 0x5000u + (uint32_t)i;
            m172_t_wr32(hud, 0x16E4u + (size_t)i * 0x40u + 0x10u,
                        (uint32_t)(uintptr_t)vts[i]);
        }
        m172_reset();
        m172_hud_check = hud;
        ow_hud_overlay_draw(hud, m172_sub_draw, &m172_ops);
        expect_i("ov172 5 vcalls", m172_sub_n, 5);
        expect_i("ov172 vcall4 fn", (int32_t)m172_sub_fns[4], 0x5004);
        expect_i("ov172 stamp a0", (int32_t)m172_t_rd32(hud, 0x2520u), 4);
        expect_i("ov172 stamp a5", (int32_t)m172_t_rd32(hud, 0x26ECu), 4);
        expect_i("ov172 stamp b0", (int32_t)m172_t_rd32(hud, 0x28ECu), 4);
        expect_i("ov172 stamp b5", (int32_t)m172_t_rd32(hud, 0x3300u), 4);
        expect_i("ov172 dabc before 22a4", m172_hud_22a4_at_dabc, 0);
        expect_i("ov172 final 22a4", (int32_t)m172_t_rd32(hud, 0x22A4u), 4);
    }

    /* 8. binding_key_code (0x4F36FC) and mission_hotkeys_poll (0x46E714) */
    {
        int32_t hk = 9, gate = 0;
        static uint8_t pflags[2 * 0x48E4];
        ow_mission_hotkeys_globals g;
        memset(m172_binds, 0, sizeof m172_binds);
        memset(m172_keys, 0, sizeof m172_keys);
        memset(pflags, 0, sizeof pflags);
        m172_binds[0x67 * 2 + 0] = 0x11;
        m172_binds[0x67 * 2 + 1] = 0x12;
        m172_binds[0x6A * 2 + 0] = 0x41;
        m172_binds[0x6A * 2 + 1] = 0x42;
        m172_binds[0x69 * 2 + 0] = 0x61;
        m172_binds[0x69 * 2 + 1] = 0x62;
        expect_i("bk172 mask hi",
                 (int32_t)ow_binding_key_code(0x12340067u, 1, m172_binds), 0x12);

        g.hotkey_slot = &hk;
        g.clear_gate = &gate;
        g.player_flag = pflags;
        m172_reset();
        ow_mission_hotkeys_poll(0, &g, &m172_ops);
        expect_i("hk172 none", hk, 0);
        expect_i("hk172 6 polls", m172_n, 6);

        /* Precedence: 0x67 (1), 0x6A (4), 0x69 (6) -> 6 wins; both gates 0 -> no clear */
        m172_keys[0x67] = 1;
        m172_keys[0x6A] = 1;
        m172_keys[0x69] = 1;
        m172_reset();
        ow_mission_hotkeys_poll(1, &g, &m172_ops);
        expect_i("hk172 prec 69 wins", hk, 6);
        expect_i("hk172 noclear", m172_n, 6);

        /* Player flag non-zero clears both slots for active binding */
        memset(m172_keys, 0, sizeof m172_keys);
        m172_keys[0x6A] = 1;
        pflags[1 * 0x48E4] = 1;
        m172_reset();
        ow_mission_hotkeys_poll(1, &g, &m172_ops);
        expect_i("hk172 slot4", hk, 4);
        expect_i("hk172 clear calls", m172_n, 10); /* 6 polls + 2 bind + 2 clear */
        expect_i("hk172 clear k0", m172_args[5].eax, 0x41);
        expect_i("hk172 clear k1", m172_args[7].eax, 0x42);

        /* clear_gate non-zero also clears even with player_flag==0 */
        pflags[1 * 0x48E4] = 0;
        gate = 1;
        m172_reset();
        ow_mission_hotkeys_poll(1, &g, &m172_ops);
        expect_i("hk172 gate clear", m172_n, 10);
    }
}

/* ---- Batch 173 unit tests ---- */
static int m173_n;
static uint32_t m173_vas[128];
static ow_cb_args m173_args[128];
static uint8_t m173_input_st[256];
static uint8_t m173_consume_st[256];
static int32_t m173_net;
static int32_t m173_cd_avail;
static int32_t m173_cd_mode_ret;
static uint32_t m173_cd_pos_ret;
static uint8_t m173_world[0x3C00];
static int m173_cb_n;
static uint32_t m173_cb_fn[8];
static uint8_t *m173_cb_arg[8];
static int m173_str_n;
static uint32_t m173_str_ids[16];
static uint8_t m173_pkts[4][0x74];
static int m173_pkt_n;

static void m173_reset(void)
{
    m173_n = 0;
    m173_cb_n = 0;
    m173_str_n = 0;
    m173_pkt_n = 0;
    memset(m173_vas, 0, sizeof m173_vas);
    memset(m173_args, 0, sizeof m173_args);
    memset(m173_input_st, 0, sizeof m173_input_st);
    memset(m173_consume_st, 0, sizeof m173_consume_st);
    memset(m173_world, 0, sizeof m173_world);
    memset(m173_pkts, 0, sizeof m173_pkts);
}

static int32_t m173_call_regs(uint32_t va, ow_cb_args *a)
{
    if (m173_n < 128) {
        m173_vas[m173_n] = va;
        m173_args[m173_n] = *a;
    }
    m173_n++;
    if (va == 0x4ED774u) {
        const char *s = (const char *)(uintptr_t)a->edx;
        return (int32_t)strlen(s) * 8;
    }
    if (va == 0x4E72C8u)
        return 640;
    if (va == 0x4CDC84u)
        return m173_input_st[a->eax & 0xFF];
    if (va == 0x4DD0DCu) {
        uint8_t k = (uint8_t)(a->eax & 0xFF);
        if (m173_consume_st[k]) {
            m173_consume_st[k] = 0;
            return 1;
        }
        return 0;
    }
    if (va == 0x4843D4u)
        return (int32_t)(uintptr_t)m173_world;
    if (va == 0x455578u)
        return m173_net;
    if (va == 0x4B629Cu)
        return m173_cd_avail;
    if (va == 0x4F8654u) {
        int32_t *out = (int32_t *)(uintptr_t)a->edx;
        *out = m173_cd_mode_ret;
        return 0;
    }
    if (va == 0x4F96B4u) {
        uint32_t *out = (uint32_t *)(uintptr_t)a->edx;
        *out = m173_cd_pos_ret;
        return 0;
    }
    if (va == 0x4D4E18u) {
        if (m173_pkt_n < 4)
            memcpy(m173_pkts[m173_pkt_n], (const void *)(uintptr_t)a->edx, 0x74);
        m173_pkt_n++;
        return 0;
    }
    return 0;
}

static int32_t m173_fmt_int(char *buf, const char *fmt, int32_t val)
{
    return (int32_t)sprintf(buf, fmt, val);
}

static void m173_load_str(uint32_t id, char *buf, int32_t size)
{
    if (m173_str_n < 16)
        m173_str_ids[m173_str_n] = id;
    m173_str_n++;
    if (size > 0)
        sprintf(buf, "S%u", (unsigned)id);
}

static void m173_cb(uint32_t fn, uint8_t *arg)
{
    if (m173_cb_n < 8) {
        m173_cb_fn[m173_cb_n] = fn;
        m173_cb_arg[m173_cb_n] = arg;
    }
    m173_cb_n++;
}

static const ow_sound_ops m173_sops = { m173_call_regs };
static const ow_mission_menu_draw_ops m173_dops = { m173_call_regs, m173_fmt_int };
static const ow_mission_menu_update_ops m173_uops = {
    m173_call_regs, m173_load_str, m173_cb
};

static void mission173_cases(void)
{
    /* 1. input_consume_key (0x4DD0DC) */
    {
        int32_t active = 0;
        uint8_t keys[256];
        memset(keys, 0, sizeof keys);
        keys[0x1E] = 1;
        expect_i("ick173 inactive", (int32_t)ow_input_consume_key(0x1E, &active, keys), 0);
        expect_i("ick173 inactive kept", keys[0x1E], 1);
        active = 1;
        expect_i("ick173 miss", (int32_t)ow_input_consume_key(0x1F, &active, keys), 0);
        expect_i("ick173 hit hi bits",
                 (int32_t)ow_input_consume_key(0xABCD001Eu, &active, keys), 1);
        expect_i("ick173 cleared", keys[0x1E], 0);
        expect_i("ick173 second miss", (int32_t)ow_input_consume_key(0x1E, &active, keys), 0);
    }

    /* 2. mission_menu_draw (0x46CC74) */
    {
        int32_t m_active = 0, mx = 20, my = 80, mh = 24;
        uint8_t style[0x50];
        uint8_t menu[0x200];
        uint8_t opt[0x1B0];
        uint8_t sl[0x20];
        uint8_t *cur = menu;
        static const char dots6[6] = { ' ', 0, '.', 0, ' ', 0 };
        ow_mission_menu_draw_globals dg;
        int i, td_cnt = 0, dot_cnt = 0, found_sel_yellow = 0, found_slider = 0;

        memset(style, 0, sizeof style);
        memset(menu, 0, sizeof menu);
        memset(opt, 0, sizeof opt);
        memset(sl, 0, sizeof sl);
        dg.menu_active = &m_active; dg.menu_current = &cur;
        dg.menu_x = &mx; dg.menu_y = &my; dg.menu_item_h = &mh;
        dg.style = style; dg.dots6 = dots6; dg.fmt_int = "%i";

        /* Closed -> 0 calls */
        m173_reset();
        ow_mission_menu_draw(&dg, &m173_dops);
        expect_i("mmd173 closed", m173_n, 0);

        /* Active but NULL cur -> 0 calls */
        m_active = 1; cur = NULL;
        ow_mission_menu_draw(&dg, &m173_dops);
        expect_i("mmd173 null cur", m173_n, 0);

        /* Open with 3 items: kind 0, kind 1 (selected), kind 2 (slider) */
        cur = menu;
        m172_t_wr32(menu, 0x00, 3u); /* count */
        m172_t_wr32(menu, 0x04, 1u); /* sel = 1 */
        strcpy((char *)(menu + 0x10), "PAUSE");
        strcpy((char *)(menu + 0x3C), "Resume");
        menu[0x64] = 0;
        strcpy((char *)(menu + 0x3C + 0x3C), "Fog");
        menu[0x3C + 0x64] = 1;
        m172_t_wr32(menu + 0x3C, 0x68, (uint32_t)(uintptr_t)opt);
        m172_t_wr32(opt, 0x00, 2u);
        m172_t_wr32(opt, 0x04, 1u);
        strcpy((char *)(opt + 8 + 0x28), "On");
        strcpy((char *)(menu + 2 * 0x3C + 0x3C), "Vol");
        menu[2 * 0x3C + 0x64] = 2;
        m172_t_wr32(menu + 2 * 0x3C, 0x68, (uint32_t)(uintptr_t)sl);
        m172_t_wr32(sl, 0x0C, 75u);

        m173_reset();
        ow_mission_menu_draw(&dg, &m173_dops);
        for (i = 0; i < m173_n; i++) {
            if (m173_vas[i] == 0x4ED8B4u && m173_args[i].edx == 0xFF
                && m173_args[i].ebx == 0xFF && m173_args[i].ecx == 0)
                found_sel_yellow = 1;
            if (m173_vas[i] == 0x4ECE34u) {
                const char *s = (const char *)(uintptr_t)m173_args[i].edx;
                td_cnt++;
                if (strcmp(s, ".") == 0)
                    dot_cnt++;
                if (strcmp(s, "75") == 0) {
                    found_slider = 1;
                    /* right-aligned: 640 - (2*8 + 20) = 604; y = 80 + 24 + 24 = 128 */
                    expect_i("mmd173 slider x", m173_args[i].ebx, 604);
                    expect_i("mmd173 slider y", m173_args[i].ecx, 128);
                }
            }
        }
        expect_i("mmd173 sel yellow", found_sel_yellow, 1);
        expect_i("mmd173 slider drawn", found_slider, 1);
        expect_i("mmd173 dot leaders", dot_cnt > 10, 1);
        expect_i("mmd173 text_draws", td_cnt > 16, 1);
    }

    /* 3. mission_menu_input (0x46CFF4) */
    {
        uint8_t nav[7], keys[17], fog_opt_buf[0x20], hk_menu[0x20];
        uint8_t *fog_opt = fog_opt_buf, *cur_menu = NULL;
        int32_t fog_latch = 1, fog_state = 0, taunts[10];
        int32_t m_active = 0, st800 = 0;
        ow_mission_menu_input_globals ig;
        int i, saw_fog = 0, saw_taunt0 = 0, saw_flush = 0;

        memset(nav, 0, sizeof nav);
        memset(fog_opt_buf, 0, sizeof fog_opt_buf);
        memset(hk_menu, 0, sizeof hk_menu);
        for (i = 0; i < 17; i++)
            keys[i] = (uint8_t)(0x10 + i);
        for (i = 0; i < 10; i++)
            taunts[i] = 1;
        ig.nav_flags = nav; ig.keys = keys; ig.fog_latch = &fog_latch;
        ig.fog_opt = &fog_opt; ig.fog_state = &fog_state;
        ig.taunt_latches = taunts; ig.menu_active = &m_active;
        ig.menu_current = &cur_menu; ig.menu_hotkey = hk_menu;
        ig.menu_state_800 = &st800;

        m173_reset();
        m173_net = 1;
        m173_world[0x3BAA] = 1;
        m173_input_st[0x14] = 1;
        m173_input_st[0x5F] = 1;
        m173_consume_st[keys[0]] = 1;  /* fog */
        m173_consume_st[keys[1]] = 1;  /* shortcut 46D458 */
        m173_consume_st[keys[16]] = 1; /* taunt 0 */
        m173_consume_st[keys[3]] = 1;  /* hotkey menu */
        m172_t_wr32(hk_menu, 4, 9u);

        expect_i("mmi173 ret", ow_mission_menu_input(&ig, &m173_sops), 0);
        expect_i("mmi173 nav0", nav[0], 1);
        expect_i("mmi173 fog toggled", fog_state, 1);
        expect_i("mmi173 fog latch0", fog_latch, 0);
        expect_i("mmi173 taunt9 latch0", taunts[9], 0);
        expect_i("mmi173 hk active", m_active, 1);
        expect_i("mmi173 hk cur", cur_menu == hk_menu, 1);
        expect_i("mmi173 hk sel0", (int32_t)m172_t_rd32(hk_menu, 4), 0);
        for (i = 0; i < m173_n; i++) {
            if (m173_vas[i] == 0x4E7DB4u && m173_args[i].eax == 1) saw_fog = 1;
            if (m173_vas[i] == 0x457488u && m173_args[i].eax == 0) saw_taunt0 = 1;
            if (m173_vas[i] == 0x4CDC24u) saw_flush = 1;
        }
        expect_i("mmi173 fog set 1", saw_fog, 1);
        expect_i("mmi173 taunt 0", saw_taunt0, 1);
        expect_i("mmi173 flush", saw_flush, 1);

        /* Fog latch resets when fog key not consumed */
        m173_reset();
        m173_net = 0;
        m_active = 0;
        (void)ow_mission_menu_input(&ig, &m173_sops);
        expect_i("mmi173 fog latch reset", fog_latch, 1);
    }

    /* 4. mission_menu_update (0x46C698) */
    {
        uint8_t nav[7];
        int32_t m_active = 0, esc_ready = 1, st800 = 1, nav_latch = 0;
        int32_t cd_was = 0, was_open = 0, need_init = 1;
        int32_t cd_mode = 0, trk_saved = 0, trk_cur = 0;
        uint32_t cb_slot = 0;
        int32_t music_mgr = 0x1111, sound_mgr = 0x2222;
        uint8_t menu_main[0x200], old_menu[0x80], sub_menu[0x80];
        uint8_t audio_menu[0x290], tpl_cd[0x290], tpl_nocd[0x290];
        uint8_t cd_b8[0x20], cd_dev[0x20];
        uint8_t opt[0x1B0], sl[0x20];
        uint8_t *cur = old_menu;
        ow_mission_menu_update_globals ug;

        memset(nav, 0, sizeof nav);
        memset(menu_main, 0, sizeof menu_main);
        memset(old_menu, 0, sizeof old_menu);
        memset(sub_menu, 0, sizeof sub_menu);
        memset(audio_menu, 0, sizeof audio_menu);
        memset(tpl_cd, 0, sizeof tpl_cd);
        memset(tpl_nocd, 0, sizeof tpl_nocd);
        memset(opt, 0, sizeof opt);
        memset(sl, 0, sizeof sl);

        m172_t_wr32(tpl_cd, 0x00, 1u);
        m172_t_wr32(tpl_cd, 0x0C, 501u);
        m172_t_wr32(tpl_cd, 0x38, 502u);
        m172_t_wr32(tpl_nocd, 0x00, 1u);
        m172_t_wr32(tpl_nocd, 0x0C, 601u);
        m172_t_wr32(tpl_nocd, 0x38, 602u);

        /* Setup menu_main with 2 items: item 0 = option, item 1 = slider + submenu/cb */
        m172_t_wr32(menu_main, 0x00, 2u);
        m172_t_wr32(menu_main, 0x04, 0u);
        menu_main[0x64] = 1;
        m172_t_wr32(menu_main, 0x68, (uint32_t)(uintptr_t)opt);
        m172_t_wr32(opt, 0x00, 3u);
        m172_t_wr32(opt, 0x04, 1u);
        m172_t_wr32(opt, 0x198, 0x12340001u);
        m172_t_wr32(opt, 0x19C, 0x12340002u);

        menu_main[0x3C + 0x64] = 2;
        m172_t_wr32(menu_main + 0x3C, 0x68, (uint32_t)(uintptr_t)sl);
        m172_t_wr32(menu_main + 0x3C, 0x6C, (uint32_t)(uintptr_t)sub_menu);
        m172_t_wr32(menu_main + 0x3C, 0x70, 0x12340004u);
        m172_t_wr32(sl, 0x00, 0u);   /* min */
        m172_t_wr32(sl, 0x04, 100u); /* max */
        m172_t_wr32(sl, 0x08, 10u);  /* step */
        m172_t_wr32(sl, 0x0C, 95u);  /* val */
        m172_t_wr32(sl, 0x10, 0x12340003u);

        ug.nav_flags = nav; ug.menu_active = &m_active; ug.esc_ready = &esc_ready;
        ug.menu_state_800 = &st800; ug.nav_latch = &nav_latch;
        ug.menu_current = &cur; ug.menu_main = menu_main;
        ug.cd_was_playing = &cd_was; ug.menu_was_open = &was_open;
        ug.menu_need_init = &need_init; ug.cd_mode_out = &cd_mode;
        ug.cd_track_saved = &trk_saved; ug.cd_track_cur = &trk_cur;
        ug.audio_cb_slot = &cb_slot; ug.audio_menu = audio_menu;
        ug.tpl_cd = tpl_cd; ug.tpl_nocd = tpl_nocd;
        ug.music_mgr = &music_mgr; ug.cd_obj_b8 = cd_b8;
        ug.cd_dev = cd_dev; ug.sound_mgr = &sound_mgr;

        /* Closed Mik01 path */
        m173_reset(); m173_net = 0; need_init = 0;
        ow_mission_menu_update(&ug, &m173_uops);
        expect_i("mmu173 closed need_init", need_init, 1);
        expect_i("mmu173 closed 1 call", m173_n, 1);

        /* ESC opens menu, zeroes old->sel, runs CD-avail init + pauses CD + deactivates sound */
        m173_reset();
        m172_t_wr32(old_menu, 4, 5u);
        m173_cd_avail = 1;
        m173_cd_mode_ret = 0x20E;
        m173_cd_pos_ret = 0x1204u;
        nav[0] = 1;
        ow_mission_menu_update(&ug, &m173_uops);
        expect_i("mmu173 opened", m_active, 1);
        expect_i("mmu173 esc latched", esc_ready, 0);
        expect_i("mmu173 old sel zeroed", (int32_t)m172_t_rd32(old_menu, 4), 0);
        expect_i("mmu173 cur main", cur == menu_main, 1);
        expect_i("mmu173 cd cb slot", (int32_t)cb_slot, 0x46DA2C);
        expect_i("mmu173 cd paused", cd_was, 1);
        expect_i("mmu173 trk saved", trk_saved, 4);
        expect_i("mmu173 str loaded", m173_str_n, 2);
        expect_i("mmu173 was_open", was_open, 1);

        /* Right on option item 0: increments opt sel 1->2, calls opt+0x198 */
        m173_reset(); nav[0] = 0; nav[4] = 1;
        ow_mission_menu_update(&ug, &m173_uops);
        expect_i("mmu173 esc released", esc_ready, 1);
        expect_i("mmu173 opt sel inc", (int32_t)m172_t_rd32(opt, 4), 2);
        expect_i("mmu173 opt change cb", (int32_t)m173_cb_fn[0], 0x12340001);
        expect_i("mmu173 nav latched", nav_latch, 1);

        /* Release nav clears latch */
        nav[4] = 0;
        ow_mission_menu_update(&ug, &m173_uops);
        expect_i("mmu173 nav unlatched", nav_latch, 0);

        /* Down moves sel 0->1 and fires opt+0x19C leave cb; simultaneous right clamps slider 95+10->100 */
        m173_reset(); nav[2] = 1; nav[4] = 1;
        ow_mission_menu_update(&ug, &m173_uops);
        expect_i("mmu173 sel down", (int32_t)m172_t_rd32(menu_main, 4), 1);
        expect_i("mmu173 slider clamped", (int32_t)m172_t_rd32(sl, 0x0C), 100);
        expect_i("mmu173 leave cb", (int32_t)m173_cb_fn[0], 0x12340002);
        expect_i("mmu173 slider cb", (int32_t)m173_cb_fn[1], 0x12340003);

        /* Release nav, then confirm switches menu_current -> sub_menu and calls item+0x70(item) */
        nav[2] = 0; nav[4] = 0;
        ow_mission_menu_update(&ug, &m173_uops);
        m173_reset(); nav[6] = 1;
        ow_mission_menu_update(&ug, &m173_uops);
        expect_i("mmu173 confirm sub", cur == sub_menu, 1);
        expect_i("mmu173 confirm cb", (int32_t)m173_cb_fn[0], 0x12340004);
        expect_i("mmu173 confirm arg", m173_cb_arg[0] == menu_main + 0x3C, 1);

        /* ESC closes menu, resumes CD (same track) and activates sound */
        m173_reset(); nav[6] = 0; nav[0] = 1;
        ow_mission_menu_update(&ug, &m173_uops);
        expect_i("mmu173 closed", m_active, 0);
        expect_i("mmu173 was_open0", was_open, 0);
        expect_i("mmu173 cd resumed", cd_was, 0);
        expect_i("mmu173 resume cmd", (int32_t)m173_vas[1], 0x4F86C4);
        expect_i("mmu173 resume arg3", m173_args[1].edx, 3);
        expect_i("mmu173 snd act", (int32_t)m173_vas[3], 0x4D03D4);
    }

    /* 5. particles_draw (0x4320C0) billboard, beam, tint, alpha>=100, parent-offset quirk */
    {
        uint8_t slots[100 * 0x30];
        uint8_t desc_bb[0x20], desc_bm[0x20];
        uint8_t frames[16];
        int32_t parent_pos[3] = { 1000, 2000, 3000 };

        memset(slots, 0, sizeof slots);
        memset(desc_bb, 0, sizeof desc_bb);
        memset(desc_bm, 0, sizeof desc_bm);
        memset(frames, 0, sizeof frames);

        /* Frame 0 (billboard): u=10, v=20, du=30, dv=40, tex=0x1234 */
        frames[0] = 10; frames[1] = 20; frames[2] = 30; frames[3] = 40;
        m172_t_wr16(frames, 4, 0x1234u);
        /* Frame 1 (beam): u=4, v=8, du=12, dv=16, tex=0x5678 */
        frames[8] = 4; frames[9] = 8; frames[10] = 12; frames[11] = 16;
        m172_t_wr16(frames + 8, 4, 0x5678u);

        /* Billboard desc: alpha=45 (<100), tint=0 -> white */
        m172_t_wr32(desc_bb, 0x00, (uint32_t)(uintptr_t)frames);
        m172_t_wr32(desc_bb, 0x08, 45u);
        desc_bb[0x0C] = 0;
        desc_bb[0x12] = 0;

        /* Beam desc: alpha=125 (>=100 -> flag=1, val=25), tint=1 (11,22,33), hscale=-16 */
        m172_t_wr32(desc_bm, 0x00, (uint32_t)(uintptr_t)frames);
        m172_t_wr32(desc_bm, 0x08, 125u);
        desc_bm[0x0C] = 1;
        desc_bm[0x0F] = 11; desc_bm[0x10] = 22; desc_bm[0x11] = 33;
        desc_bm[0x12] = 1;
        m172_t_wr16(desc_bm, 0x14, (uint16_t)(int16_t)-16);

        /* Slot 0: active billboard, p[1]=0 */
        slots[0] = 1; slots[1] = 0; slots[0x0A] = 0;
        m172_t_wr16(slots, 4, 64u);
        m172_t_wr32(slots, 0x0C, (uint32_t)(uintptr_t)desc_bb);
        m172_t_wr32(slots, 0x10, 100u);
        m172_t_wr32(slots, 0x14, 200u);
        m172_t_wr32(slots, 0x18, 300u);

        /* Slot 2: active beam, p[1]=1 (parent quirk: adds p->x=50 to all 3 parent coords!) */
        slots[2 * 0x30 + 0] = 1; slots[2 * 0x30 + 1] = 1; slots[2 * 0x30 + 0x0A] = 1;
        m172_t_wr16(slots + 2 * 0x30, 4, 32u);
        m172_t_wr32(slots + 2 * 0x30, 0x0C, (uint32_t)(uintptr_t)desc_bm);
        m172_t_wr32(slots + 2 * 0x30, 0x10, 50u);
        m172_t_wr32(slots + 2 * 0x30, 0x14, 60u);
        m172_t_wr32(slots + 2 * 0x30, 0x18, 70u);
        m172_t_wr32(slots + 2 * 0x30, 0x28, (uint32_t)(uintptr_t)parent_pos);

        m173_reset();
        ow_particles_draw(0x7777, slots, &m173_sops);
        expect_i("pd173 count", m173_pkt_n, 2);
        expect_i("pd173 ctx", m173_args[0].eax, 0x7777);

        /* Billboard checks */
        expect_i("pd173 bb hdr0", m173_pkts[0][0], 0x04);
        expect_i("pd173 bb hdr2", m173_pkts[0][2], 0x1D);
        expect_i("pd173 bb hdr3", m173_pkts[0][3], 0x0B);
        expect_i("pd173 bb 3F", m173_pkts[0][0x3F], 0x2E);
        expect_i("pd173 bb mode0 36", m173_pkts[0][0x36], 0x80);
        expect_i("pd173 bb alpha", (m172_t_rd16(m173_pkts[0], 0x38) >> 7) & 0x3F, 45);
        expect_i("pd173 bb rgb white", m173_pkts[0][0x3C] == 0xFF && m173_pkts[0][0x3E] == 0xFF, 1);
        expect_i("pd173 bb uv0", m172_t_rd16(m173_pkts[0], 0x40), 10);
        expect_i("pd173 bb uv2u", m172_t_rd16(m173_pkts[0], 0x48), 40);
        expect_i("pd173 bb uv2v", m172_t_rd16(m173_pkts[0], 0x4A), 60);
        expect_i("pd173 bb tex", m172_t_rd16(m173_pkts[0], 0x50), 0x1234);
        expect_i("pd173 bb v0x", (int32_t)m172_t_rd32(m173_pkts[0], 0x04), 100);
        expect_i("pd173 bb v1x", (int32_t)m172_t_rd32(m173_pkts[0], 0x10), 64);
        expect_i("pd173 bb v1y", (int32_t)m172_t_rd32(m173_pkts[0], 0x14), 64);

        /* Beam + parent quirk checks */
        expect_i("pd173 bm mode2 36", m173_pkts[1][0x36] & 7, 1);
        expect_i("pd173 bm mode2 38b0", m173_pkts[1][0x38] & 1, 1);
        expect_i("pd173 bm alpha flag", (m173_pkts[1][0x38] >> 6) & 1, 1);
        expect_i("pd173 bm alpha val", (m172_t_rd16(m173_pkts[1], 0x38) >> 7) & 0x3F, 25);
        expect_i("pd173 bm rgb", m173_pkts[1][0x3C] == 11 && m173_pkts[1][0x3D] == 22 && m173_pkts[1][0x3E] == 33, 1);
        /* Beam UVs: idx0=(16,24), idx1=(4,24), idx2=(4,8), idx3=(16,8) */
        expect_i("pd173 bm uv0u", m172_t_rd16(m173_pkts[1], 0x40), 16);
        expect_i("pd173 bm uv0v", m172_t_rd16(m173_pkts[1], 0x42), 24);
        expect_i("pd173 bm uv2u", m172_t_rd16(m173_pkts[1], 0x48), 4);
        expect_i("pd173 bm uv2v", m172_t_rd16(m173_pkts[1], 0x4A), 8);
        expect_i("pd173 bm tex", m172_t_rd16(m173_pkts[1], 0x50), 0x5678);
        /* Parent quirk: parent[0..2] + p->x (50) */
        expect_i("pd173 bm quirk v0x", (int32_t)m172_t_rd32(m173_pkts[1], 0x04), 1050);
        expect_i("pd173 bm quirk v0y", (int32_t)m172_t_rd32(m173_pkts[1], 0x08), 2050);
        expect_i("pd173 bm quirk v0z", (int32_t)m172_t_rd32(m173_pkts[1], 0x0C), 3050);
        /* beam_h = (-16 * 32) >> 3 = -64 -> v1z = 70 + (-64) = 6 */
        expect_i("pd173 bm v1x", (int32_t)m172_t_rd32(m173_pkts[1], 0x10), 50);
        expect_i("pd173 bm v1z", (int32_t)m172_t_rd32(m173_pkts[1], 0x18), 6);
        expect_i("pd173 bm v2x", (int32_t)m172_t_rd32(m173_pkts[1], 0x1C), 32);
    }
}

/* ---- Batch 174 unit tests: World-FX + 3D health bars / beacon reticle ---- */
static int m174_n;
static uint32_t m174_vas[128];
static ow_cb_args m174_args[128];
static uint8_t m174_pkts[32][0x74];
static int m174_pkt_n;
static uint8_t m174_draw_pkts[16][0x18];
static int m174_draw_n;
static int32_t m174_rands[32];
static int m174_rand_i;
static int32_t m174_spawn_pos[8][3];
static int m174_spawn_n;
static uint8_t m174_spawn_slots[8][0x30];
static int m174_spawn_null;
static int32_t m174_voff[3];
static int16_t m174_vw[4];
static ow_clip_rect_globals m174_cg_active;

static void m174_reset(void)
{
    m174_n = 0;
    m174_pkt_n = 0;
    m174_draw_n = 0;
    m174_rand_i = 0;
    m174_spawn_n = 0;
    m174_spawn_null = 0;
    memset(m174_vas, 0, sizeof m174_vas);
    memset(m174_args, 0, sizeof m174_args);
    memset(m174_pkts, 0, sizeof m174_pkts);
    memset(m174_draw_pkts, 0, sizeof m174_draw_pkts);
    memset(m174_spawn_pos, 0, sizeof m174_spawn_pos);
    memset(m174_spawn_slots, 0, sizeof m174_spawn_slots);
}

static int32_t m174_call_regs(uint32_t va, ow_cb_args *a)
{
    if (m174_n < 128) {
        m174_vas[m174_n] = va;
        m174_args[m174_n] = *a;
    }
    m174_n++;
    if (va == 0x4D4E18u) {
        if (m174_pkt_n < 32)
            memcpy(m174_pkts[m174_pkt_n], (const void *)(uintptr_t)a->edx, 0x74u);
        m174_pkt_n++;
        return 0;
    }
    if (va == 0x4C65D9u) {
        int32_t r = m174_rands[m174_rand_i & 31];
        m174_rand_i++;
        return r;
    }
    if (va == 0x431EC8u) {
        const int32_t *pos = (const int32_t *)(uintptr_t)a->eax;
        int idx = m174_spawn_n++;
        if (idx < 8) {
            m174_spawn_pos[idx][0] = pos[0];
            m174_spawn_pos[idx][1] = pos[1];
            m174_spawn_pos[idx][2] = pos[2];
        }
        if (m174_spawn_null)
            return 0;
        return (int32_t)(uintptr_t)m174_spawn_slots[idx & 7];
    }
    if (va == 0x4E0610u) return 320;
    if (va == 0x4E0630u) return 240;
    if (va == 0x4E06D4u) {
        *(int32_t *)(uintptr_t)a->eax = 640;
        *(int32_t *)(uintptr_t)a->edx = 480;
        return 0;
    }
    if (va == 0x4E0704u) return (int32_t)(uintptr_t)m174_vw;
    if (va == 0x4E1C8Cu) {
        *(int32_t *)(uintptr_t)a->edx = 320;
        *(int32_t *)(uintptr_t)a->ebx = 240;
        return 0;
    }
    if (va == 0x4E1D00u) return (int32_t)(uintptr_t)m174_voff;
    if (va == 0x4E1D20u) return 0x4444;
    if (va == 0x4C6610u) {
        const int32_t *in_v = (const int32_t *)(uintptr_t)a->edx;
        int32_t *out_v = (int32_t *)(uintptr_t)a->ebx;
        out_v[0] = in_v[0];
        out_v[1] = in_v[1];
        out_v[2] = in_v[2];
        return 0;
    }
    if (va == 0x4ADA44u) {
        ow_clip_rect_set(a->eax, a->edx, a->ebx, a->ecx, &m174_cg_active);
        return 0;
    }
    if (va == 0x4391C4u) {
        return ow_clip_point_to_rect((int32_t *)(uintptr_t)a->eax,
                                     a->edx, a->ebx, a->ecx,
                                     a->stack[0], a->stack[1], a->stack[2]);
    }
    if (va == 0x4AD9E0u) {
        ow_sound_ops self_ops;
        self_ops.call_regs = m174_call_regs;
        ow_line_packet_draw_clipped((uint8_t *)(uintptr_t)a->eax,
                                    &m174_cg_active, &self_ops);
        return 0;
    }
    if (va == 0x4F32C4u) {
        const uint8_t *p = (const uint8_t *)(uintptr_t)a->eax;
        size_t sz = (p[7] == 0x40u) ? 0x10u : 0x18u;
        if (m174_draw_n < 16)
            memcpy(m174_draw_pkts[m174_draw_n], p, sz);
        m174_draw_n++;
        return 0;
    }
    return 0;
}

static const ow_sound_ops m174_sops = { m174_call_regs };

static void mission174_cases(void)
{
    /* 1. fx_draw_dispatch (0x4A9F34) */
    {
        static uint8_t beams[8], flares[8], streams[8], ribbons[8], bolts[8];
        static uint8_t debris[0x17E8];
        ow_fx_dispatch_globals fg;
        int32_t ret;

        memset(debris, 0, sizeof debris);
        debris[0x41] = 1u;             /* slot 0: != 2, skip */
        debris[0x44 + 0x41] = 2u;      /* slot 1: == 2, call */
        debris[3 * 0x44 + 0x41] = 2u;  /* slot 3: == 2, call */

        fg.beams_pool = beams;
        fg.flares_pool = flares;
        fg.streams_pool = streams;
        fg.ribbons_pool = ribbons;
        fg.bolts_pool = bolts;
        fg.debris_pool = debris;

        m174_reset();
        ret = ow_fx_draw_dispatch(0x1111, 0x2222, &fg, &m174_sops);
        expect_i("fx174 dispatch ret", ret, 1);
        expect_i("fx174 dispatch calls", m174_n, 8);
        expect_i("fx174 dispatch 0 beams", (int32_t)m174_vas[0], 0x448C10);
        expect_i("fx174 dispatch 0 cnt", m174_args[0].ecx, 0x28);
        expect_i("fx174 dispatch 1 flares", (int32_t)m174_vas[1], 0x41D750);
        expect_i("fx174 dispatch 1 cnt", m174_args[1].ecx, 0x0F);
        expect_i("fx174 dispatch 2 streams", (int32_t)m174_vas[2], 0x490160);
        expect_i("fx174 dispatch 2 cnt", m174_args[2].edx, 8);
        expect_i("fx174 dispatch 3 ribbons", (int32_t)m174_vas[3], 0x417028);
        expect_i("fx174 dispatch 4 bolts", (int32_t)m174_vas[4], 0x438324);
        expect_i("fx174 dispatch 5 deb1", (int32_t)m174_vas[5], 0x437C10);
        expect_i("fx174 dispatch 5 ptr", m174_args[5].eax, (int32_t)(uintptr_t)(debris + 0x44));
        expect_i("fx174 dispatch 6 deb3", (int32_t)m174_vas[6], 0x437C10);
        expect_i("fx174 dispatch 6 ptr", m174_args[6].eax, (int32_t)(uintptr_t)(debris + 3 * 0x44));
        expect_i("fx174 dispatch 7 trig", (int32_t)m174_vas[7], 0x4879E4);
    }

    /* 2. fx_beams_draw (0x448C10): textured wrap + rotated UV & untextured RGB */
    {
        uint8_t pool[2 * 0x2C], tbl[16], frames[16];
        int32_t p0[3] = { 10, 20, 30 }, p1[3] = { 40, 50, 60 };

        memset(pool, 0, sizeof pool);
        memset(tbl, 0, sizeof tbl);
        memset(frames, 0, sizeof frames);
        frames[8] = 4; frames[9] = 8; frames[10] = 12; frames[11] = 16;
        m172_t_wr16(frames + 8, 4u, 0x1357u);
        m172_t_wr32(tbl, 0u, (uint32_t)(uintptr_t)frames);
        tbl[4] = 2; /* nf = 2 */

        /* rec 0: textured, tid=0, frame=1 -> wraps to 0 */
        pool[0] = 1u;
        m172_t_wr32(pool, 4u, (uint32_t)(uintptr_t)p0);
        m172_t_wr32(pool, 8u, (uint32_t)(uintptr_t)p1);
        pool[0x28] = 0u;
        pool[0x29] = 1u;
        pool[0x2A] = 15u;

        /* rec 1: untextured, tid=-1, rgb=(11,22,33) */
        pool[0x2C + 0] = 1u;
        m172_t_wr32(pool + 0x2C, 4u, (uint32_t)(uintptr_t)p0);
        m172_t_wr32(pool + 0x2C, 8u, (uint32_t)(uintptr_t)p1);
        pool[0x2C + 0x0C] = 11u; pool[0x2C + 0x0D] = 22u; pool[0x2C + 0x0E] = 33u;
        pool[0x2C + 0x28] = 0xFFu;
        pool[0x2C + 0x2A] = 9u;

        m174_reset();
        ow_fx_beams_draw(0x5555, 0, pool, 2, tbl, &m174_sops);
        expect_i("beams174 count", m174_pkt_n, 2);
        expect_i("beams174 wrap frame", pool[0x29], 0);
        expect_i("beams174 tex kind5", m174_pkts[0][0], 4);
        expect_i("beams174 tex id", m172_t_rd16(m174_pkts[0], 0x50u), 0x1357);
        /* Rotated UVs: idx0=(4,24), idx1=(4,8), idx2=(16,8), idx3=(16,24) */
        expect_i("beams174 uv0u", m172_t_rd16(m174_pkts[0], 0x40u), 4);
        expect_i("beams174 uv0v", m172_t_rd16(m174_pkts[0], 0x42u), 24);
        expect_i("beams174 uv2u", m172_t_rd16(m174_pkts[0], 0x48u), 16);
        expect_i("beams174 uv2v", m172_t_rd16(m174_pkts[0], 0x4Au), 8);
        expect_i("beams174 untex kind3", m174_pkts[1][0], 0);
        expect_i("beams174 untex rgb", m174_pkts[1][0x3C] == 11 && m174_pkts[1][0x3E] == 33, 1);
        expect_i("beams174 untex w", (int32_t)m172_t_rd32(m174_pkts[1], 0x1Cu), 9);
    }

    /* 3. fx_flares_draw (0x41D750): growth after vec1, rand vs seq, flag2 */
    {
        uint8_t pool[2 * 0x30], tbl[16], frames[24];
        int32_t p0[3] = { 100, 200, 300 };

        memset(pool, 0, sizeof pool);
        memset(tbl, 0, sizeof tbl);
        memset(frames, 0, sizeof frames);
        frames[0] = 2; frames[1] = 3; frames[2] = 5; frames[3] = 7;
        m172_t_wr16(frames, 4u, 0x2468u);
        m172_t_wr32(tbl, 0u, (uint32_t)(uintptr_t)frames);
        tbl[4] = 3; /* nf = 3 */

        /* rec 0: textured, growth=4 -> (12*16)>>3 = 24, random frame (rand=5 -> 5%3=2) */
        pool[0] = 1u;
        m172_t_wr32(pool, 8u, (uint32_t)(uintptr_t)p0);
        pool[0x28] = 0u;
        pool[0x29] = 0u;
        m172_t_wr16(pool, 0x2Au, 16u);
        m172_t_wr16(pool, 0x2Cu, 8u);
        pool[0x2E] = 4u;
        pool[0x2F] = 1u;

        /* rec 1: untextured, growth=0, rgb=(7,8,9) */
        pool[0x30 + 0] = 1u;
        m172_t_wr32(pool + 0x30, 8u, (uint32_t)(uintptr_t)p0);
        pool[0x30 + 0x0C] = 7u; pool[0x30 + 0x0D] = 8u; pool[0x30 + 0x0E] = 9u;
        pool[0x30 + 0x28] = 0xFFu;
        m172_t_wr16(pool + 0x30, 0x2Au, 10u);
        m172_t_wr16(pool + 0x30, 0x2Cu, 20u);

        m174_reset();
        m174_rands[0] = 5;
        ow_fx_flares_draw(0x6666, 0, pool, 2, tbl, &m174_sops);
        expect_i("flares174 count", m174_pkt_n, 2);
        expect_i("flares174 vec1 pre-growth", (int32_t)m172_t_rd32(m174_pkts[0], 0x10u), 16);
        expect_i("flares174 grown sx", (int16_t)m172_t_rd16(pool, 0x2Au), 24);
        expect_i("flares174 grown sy", (int16_t)m172_t_rd16(pool, 0x2Cu), 12);
        expect_i("flares174 rand frame", pool[0x29], 2);
        expect_i("flares174 flag2", m174_pkts[0][0x3F] & 2, 2);
        expect_i("flares174 untex flag2", m174_pkts[1][0x3F] & 2, 2);
        expect_i("flares174 untex rgb", m174_pkts[1][0x3C] == 7 && m174_pkts[1][0x3E] == 9, 1);
    }

    /* 4. fx_stream_spawn (0x490160): random vs uniform interpolation + velocity */
    {
        uint8_t pool[2 * 0x18];
        int32_t pA[3] = { 320, 640, 960 }, pB[3] = { 0, 0, 0 };

        memset(pool, 0, sizeof pool);
        /* rec 0: random (rec[1]=1), n=1, rand=8 -> w1=8, w2=24, denom=32 -> (80,160,240) */
        pool[0] = 1u; pool[1] = 1u;
        m172_t_wr32(pool, 4u, (uint32_t)(uintptr_t)pA);
        m172_t_wr32(pool, 8u, (uint32_t)(uintptr_t)pB);
        m172_t_wr32(pool, 0x0Cu, 1u);
        pool[0x10] = 5u;
        pool[0x14] = (uint8_t)(int8_t)-12;

        /* rec 1: uniform (rec[1]=0), n=2 -> j=0:(0,0,0), j=1:(160,320,480) */
        pool[0x18 + 0] = 1u; pool[0x18 + 1] = 0u;
        m172_t_wr32(pool + 0x18, 4u, (uint32_t)(uintptr_t)pA);
        m172_t_wr32(pool + 0x18, 8u, (uint32_t)(uintptr_t)pB);
        m172_t_wr32(pool + 0x18, 0x0Cu, 2u);
        pool[0x18 + 0x10] = 3u;
        pool[0x18 + 0x14] = 9u;

        m174_reset();
        m174_rands[0] = 8;
        ow_fx_stream_spawn(pool, 2, &m174_sops);
        expect_i("stream174 count", m174_spawn_n, 3);
        expect_i("stream174 rand x", m174_spawn_pos[0][0], 80);
        expect_i("stream174 rand vz", (int32_t)m172_t_rd32(m174_spawn_slots[0], 0x24u), -12);
        expect_i("stream174 uni0 x", m174_spawn_pos[1][0], 0);
        expect_i("stream174 uni1 x", m174_spawn_pos[2][0], 160);
        expect_i("stream174 uni1 vz", (int32_t)m172_t_rd32(m174_spawn_slots[2], 0x24u), 9);
    }

    /* 5. fx_ribbons_draw (0x417028): 9-pt wrap 0->8, r0>1 offset, k>=nf clamp */
    {
        uint8_t pool[0x7C], tbl[8], frames[32];

        memset(pool, 0, sizeof pool);
        memset(tbl, 0, sizeof tbl);
        memset(frames, 0, sizeof frames);
        m172_t_wr16(frames + 0, 4u, 0x100u);
        m172_t_wr16(frames + 8, 4u, 0x101u);
        m172_t_wr16(frames + 16, 4u, 0x102u);
        m172_t_wr32(tbl, 0u, (uint32_t)(uintptr_t)frames);
        tbl[4] = 1; /* nf = 1: k=0 uses base+(r0-2)*8 = frames+8, k=1 clamps to base */

        pool[0] = 3u;   /* r0=3 -> offset (3-2)*8 = +8 */
        pool[1] = 2u;   /* nseg = 2 */
        pool[3] = 0u;   /* cur = 0 -> prev = 8, then cur=8 -> prev=7 */
        m172_t_wr32(pool, 4u + 0u * 12u, 100u);
        m172_t_wr32(pool, 4u + 8u * 12u, 800u);
        m172_t_wr32(pool, 4u + 7u * 12u, 700u);
        pool[0x76] = 14u;
        pool[0x77] = 0u;

        m174_reset();
        ow_fx_ribbons_draw(0x7777, 0, pool, 1, tbl, &m174_sops);
        expect_i("rib174 count", m174_pkt_n, 2);
        expect_i("rib174 seg0 v0x", (int32_t)m172_t_rd32(m174_pkts[0], 0x04u), 100);
        expect_i("rib174 seg0 v1x wrap8", (int32_t)m172_t_rd32(m174_pkts[0], 0x10u), 800);
        expect_i("rib174 seg0 tex off", m172_t_rd16(m174_pkts[0], 0x50u), 0x101);
        expect_i("rib174 seg0 rgb AA", m174_pkts[0][0x3C], 0xAA);
        expect_i("rib174 seg0 flag2", m174_pkts[0][0x3F] & 2, 2);
        expect_i("rib174 seg1 v1x", (int32_t)m172_t_rd32(m174_pkts[1], 0x10u), 700);
        expect_i("rib174 seg1 tex clamp", m172_t_rd16(m174_pkts[1], 0x50u), 0x100);
    }

    /* 6. fx_lightning_draw (0x438324) + fx_trigger_lightning_draw (0x4879E4) */
    {
        uint8_t pool[0xEC], tbl[8], frames[16];
        int32_t f0 = 0, f1 = 0;
        int p;

        memset(pool, 0, sizeof pool);
        memset(tbl, 0, sizeof tbl);
        memset(frames, 0, sizeof frames);
        m172_t_wr16(frames + 0, 4u, 0x200u);
        m172_t_wr16(frames + 8, 4u, 0x201u);
        m172_t_wr32(tbl, 0u, (uint32_t)(uintptr_t)frames);
        tbl[4] = 2; /* nf = 2 */

        pool[0] = 1u;
        for (p = 0; p < 17; p++)
            m172_t_wr32(pool, 4u + (size_t)p * 12u, (uint32_t)(p * 10));
        m172_t_wr16(pool, 0xD6u, 22u);
        pool[0xD8] = 0u;

        m174_reset();
        m174_rands[0] = 1;
        ow_fx_lightning_draw(0x8888, 0, pool, 1, tbl, &m174_sops);
        expect_i("bolt174 16 segs", m174_pkt_n, 16);
        expect_i("bolt174 seg0 v0x pt1", (int32_t)m172_t_rd32(m174_pkts[0], 0x04u), 10);
        expect_i("bolt174 seg0 v1x pt0", (int32_t)m172_t_rd32(m174_pkts[0], 0x10u), 0);
        expect_i("bolt174 seg0 w", (int32_t)m172_t_rd32(m174_pkts[0], 0x1Cu), 22);
        expect_i("bolt174 seg0 rand tex", m172_t_rd16(m174_pkts[0], 0x50u), 0x201);
        expect_i("bolt174 seg0 no flag2", m174_pkts[0][0x3F] & 2, 0);

        m174_reset();
        ow_fx_trigger_lightning_draw(0x8888, &f0, &f1, pool, &m174_sops);
        expect_i("trig174 off", m174_n, 0);
        f1 = 1;
        ow_fx_trigger_lightning_draw(0x8888, &f0, &f1, pool, &m174_sops);
        expect_i("trig174 on calls", m174_n, 1);
        expect_i("trig174 on va", (int32_t)m174_vas[0], 0x438324);
        expect_i("trig174 on cnt4", m174_args[0].ecx, 4);
    }

    /* 7. fx_debris_sync (0x437C10) */
    {
        uint8_t rec[0x44], sub[0x18], obj[0x100];

        memset(rec, 0, sizeof rec);
        memset(sub, 0, sizeof sub);
        memset(obj, 0, sizeof obj);
        m172_t_wr32(rec, 0u, 111u);
        m172_t_wr32(rec, 4u, 222u);
        m172_t_wr32(rec, 8u, 333u);
        m172_t_wr32(rec, 0x20u, (uint32_t)(uintptr_t)sub);
        m172_t_wr32(sub, 4u, (uint32_t)(uintptr_t)obj);
        m172_t_wr16(sub, 8u, 10u);
        m172_t_wr16(sub, 0x0Cu, 20u);
        m172_t_wr16(sub, 0x10u, 30u);
        m172_t_wr16(obj, 0xE4u, 1u);
        m172_t_wr16(obj, 0xE6u, 2u);
        m172_t_wr16(obj, 0xE8u, 3u);

        m174_reset();
        ow_fx_debris_sync(rec, &m174_sops); /* rec[0x40]==0 -> skip */
        expect_i("deb174 skip0", (int32_t)m172_t_rd32(obj, 0xECu), 0);

        rec[0x40] = 1u; sub[0] = 1u; sub[1] = 0u;
        ow_fx_debris_sync(rec, &m174_sops);
        expect_i("deb174 pos x", (int32_t)m172_t_rd32(obj, 0xECu), 111);
        expect_i("deb174 ang0", m172_t_rd16(obj, 0xE4u), 11);
        expect_i("deb174 ang1", m172_t_rd16(obj, 0xE6u), 22);
        expect_i("deb174 ang2", m172_t_rd16(obj, 0xE8u), 33);
        expect_i("deb174 euler va", (int32_t)m174_vas[0], 0x4C5DB0);

        m174_reset();
        sub[1] = 1u; /* skip angle update & 4C5DB0 */
        ow_fx_debris_sync(rec, &m174_sops);
        expect_i("deb174 no euler", m174_n, 0);
    }

    /* 8. clip_point_to_rect (0x4391C4) */
    {
        int32_t pt[2];

        pt[0] = 300; pt[1] = 200;
        expect_i("cpr174 inside",
                 ow_clip_point_to_rect(pt, 2, 2, 637, 477, 320, 240), 0);
        expect_i("cpr174 inside x", pt[0], 300);

        pt[0] = 420; pt[1] = 540;
        expect_i("cpr174 bot clip",
                 ow_clip_point_to_rect(pt, 2, 2, 637, 477, 320, 240), 1);
        expect_i("cpr174 bot x", pt[0], 399);
        expect_i("cpr174 bot y", pt[1], 477);

        pt[0] = 1000; pt[1] = 600;
        expect_i("cpr174 corner clip",
                 ow_clip_point_to_rect(pt, 2, 2, 637, 477, 320, 240), 1);
        expect_i("cpr174 corner x", pt[0], 637);
        expect_i("cpr174 corner y", pt[1], 407);
    }

    /* 9. clip_rect_set (0x4ADA44) + line_packet_draw_clipped (0x4AD9E0) */
    {
        int16_t rx0, rx1, ry0, ry1, rw, rh;
        int32_t rcx, rcy;
        ow_clip_rect_globals cg;
        uint8_t lpkt[0x10];

        cg.x0 = &rx0; cg.x1 = &rx1; cg.y0 = &ry0; cg.y1 = &ry1;
        cg.w = &rw; cg.h = &rh; cg.cx = &rcx; cg.cy = &rcy;

        ow_clip_rect_set(-10, 5, 19, 24, &cg);
        expect_i("cr174 w", rw, 30);
        expect_i("cr174 h", rh, 20);
        expect_i("cr174 cx", rcx, 5);
        expect_i("cr174 cy", rcy, 15);

        memset(lpkt, 0, sizeof lpkt);
        lpkt[7] = 0x40u;
        /* x inclusive [-10,19], y strict [6,23] */
        m174_reset();
        m172_t_wr16(lpkt, 0x08u, (uint16_t)(int16_t)-10);
        m172_t_wr16(lpkt, 0x0Au, 6u);
        m172_t_wr16(lpkt, 0x0Cu, 19u);
        m172_t_wr16(lpkt, 0x0Eu, 23u);
        ow_line_packet_draw_clipped(lpkt, &cg, &m174_sops);
        expect_i("lpc174 edge ok", m174_draw_n, 1);

        m174_reset();
        m172_t_wr16(lpkt, 0x0Au, 5u); /* y0 == ry0 -> rejected! */
        ow_line_packet_draw_clipped(lpkt, &cg, &m174_sops);
        expect_i("lpc174 y0 reject", m174_draw_n, 0);

        m172_t_wr16(lpkt, 0x0Au, 6u);
        m172_t_wr16(lpkt, 0x0Eu, 24u); /* y1 == ry1 -> rejected! */
        ow_line_packet_draw_clipped(lpkt, &cg, &m174_sops);
        expect_i("lpc174 y1 reject", m174_draw_n, 0);
    }

    /* 10. health_bars_draw (0x438D54) & beacon_reticle_draw (0x4392F8) */
    {
        uint8_t enabled = 0;
        uint8_t slots[0x120];
        ow_health_bars_globals hg;
        int32_t b_active = 1, b_pos[3] = { 0, 0, 100 };
        ow_beacon_reticle_globals bg;
        int16_t rx0, rx1, ry0, ry1, rw, rh;
        int32_t rcx, rcy;

        memset(slots, 0, sizeof slots);
        hg.enabled = &enabled;
        hg.slots = slots;

        /* Disabled: still calls beacon_reticle_draw (0x4392F8), emits 0 quads */
        m174_reset();
        ow_health_bars_draw(0, &hg, &m174_sops);
        expect_i("hb174 dis beacon", (int32_t)m174_vas[2], 0x4392F8);
        expect_i("hb174 dis quads", m174_draw_n, 0);

        /* Enabled: slot 0 active at cam=(0,0,100), total_w=40, cur_w=10, yoff=0 -> green+red */
        /* Slot 1 active at py=436 -> yt=432 == 240 + 240*0.8 -> cut off by 0.8 check! */
        enabled = 1;
        m174_voff[0] = m174_voff[1] = m174_voff[2] = 0;
        m172_t_wr32(slots, 0x08u, 100u);
        m172_t_wr32(slots, 0x0Cu, 40u);
        m172_t_wr32(slots, 0x10u, 10u);
        m172_t_wr32(slots, 0x14u, 1u);

        /* Slot 1: cam_y = 81.6 -> py = (240*82)/100 + 240 = 436 -> yt = 432 >= 432.0 -> skipped */
        m172_t_wr32(slots + 0x24, 0x04u, 82u);
        m172_t_wr32(slots + 0x24, 0x08u, 100u);
        m172_t_wr32(slots + 0x24, 0x0Cu, 40u);
        m172_t_wr32(slots + 0x24, 0x10u, 20u);
        m172_t_wr32(slots + 0x24, 0x14u, 1u);

        m174_reset();
        ow_health_bars_draw(0, &hg, &m174_sops);
        expect_i("hb174 en quads", m174_draw_n, 2);
        expect_i("hb174 green", m174_draw_pkts[0][5], 0xC8);
        expect_i("hb174 green x0", (int16_t)m172_t_rd16(m174_draw_pkts[0], 0x08u), 300);
        expect_i("hb174 green x1", (int16_t)m172_t_rd16(m174_draw_pkts[0], 0x0Cu), 310);
        expect_i("hb174 red", m174_draw_pkts[1][4], 0xC8);
        expect_i("hb174 red x0", (int16_t)m172_t_rd16(m174_draw_pkts[1], 0x08u), 310);
        expect_i("hb174 red x1", (int16_t)m172_t_rd16(m174_draw_pkts[1], 0x0Cu), 340);

        /* beacon_reticle_draw: inside -> yellow (C8,C8,00), clipped -> grey (DC,DC,DC) */
        m174_cg_active.x0 = &rx0; m174_cg_active.x1 = &rx1;
        m174_cg_active.y0 = &ry0; m174_cg_active.y1 = &ry1;
        m174_cg_active.w = &rw; m174_cg_active.h = &rh;
        m174_cg_active.cx = &rcx; m174_cg_active.cy = &rcy;
        m174_vw[0] = 0; m174_vw[1] = 0; m174_vw[2] = 640; m174_vw[3] = 480;
        bg.active = &b_active;
        bg.pos = b_pos;

        m174_reset();
        ow_beacon_reticle_draw(0, &bg, &m174_sops);
        expect_i("bcn174 inside 4 segs", m174_draw_n, 4);
        expect_i("bcn174 inside yellow", m174_draw_pkts[0][4] == 0xC8 && m174_draw_pkts[0][6] == 0, 1);

        /* Far off-screen -> clipped -> grey diamond (may lose top/bottom segments to strict y clip) */
        b_pos[0] = 5000; b_pos[1] = 0; b_pos[2] = 100;
        m174_reset();
        ow_beacon_reticle_draw(0, &bg, &m174_sops);
        expect_i("bcn174 clip drew", m174_draw_n > 0, 1);
        expect_i("bcn174 clip grey", m174_draw_pkts[0][4] == 0xDC && m174_draw_pkts[0][6] == 0xDC, 1);
    }
}

/* ---- Batch 175 tests: Full HUD inner + widgets + scoreboard closure ---- */

static uint32_t m175_vas[256];
static int32_t m175_a0[256], m175_a1[256], m175_a2[256], m175_a3[256];
static int32_t m175_s0[256], m175_s1[256], m175_s2[256], m175_s3[256];
static int m175_n;
static int32_t m175_vw, m175_vh, m175_vcx, m175_vcy;
static int16_t m175_vp[4];
static int32_t m175_d3d, m175_net_active, m175_net_mode, m175_rule30, m175_rule31;
static int32_t m175_action3, m175_action12, m175_fps;
static int32_t m175_disp_w, m175_disp_h;
static int32_t m175_key_down[128];
static int32_t m175_rand_seq[16], m175_rand_i;
static int32_t m175_time_now;
static int32_t m175_net_field48;
static int32_t m175_slot_status[8], m175_slot_role[8], m175_slot_ping[8];
static int32_t m175_voff[3], m175_vbasis[9];
static uint8_t m175_player_buf[0x4640];
static int32_t m175_s6_n;
static int32_t m175_s6_idx[8], m175_s6_vals[8][6];
static uint8_t m175_draw_pkts[32][24];
static int m175_draw_n;
static uint32_t m175_vsub_fn[32], m175_vsub_obj[32];
static int m175_vsub_n;
static int32_t m175_del_obj_calls;
static uint32_t m175_del_obj_last;
static int32_t m175_dc_get_n, m175_dc_rel_n, m175_ext_n;
static char m175_text_last[64];
static int32_t m175_text_x_last, m175_text_y_last, m175_text_font_last;
static int32_t m175_text_n;
static int32_t m175_loadstr_n;
static uint32_t m175_loadstr_ids[128];

static void m175_reset(void)
{
    m175_n = 0;
    m175_vw = 640; m175_vh = 480;
    m175_vcx = 320; m175_vcy = 240;
    m175_vp[0] = 0; m175_vp[1] = 0; m175_vp[2] = 640; m175_vp[3] = 480;
    m175_d3d = 0;
    m175_net_active = 0; m175_net_mode = 0;
    m175_rule30 = 1; m175_rule31 = 1;
    m175_action3 = 0; m175_action12 = 0; m175_fps = 60;
    m175_disp_w = 640; m175_disp_h = 480;
    memset(m175_key_down, 0, sizeof m175_key_down);
    memset(m175_rand_seq, 0, sizeof m175_rand_seq);
    m175_rand_i = 0;
    m175_time_now = 1000;
    m175_net_field48 = 1;
    memset(m175_slot_status, 0, sizeof m175_slot_status);
    memset(m175_slot_role, 0, sizeof m175_slot_role);
    memset(m175_slot_ping, 0, sizeof m175_slot_ping);
    m175_voff[0] = 0; m175_voff[1] = 0; m175_voff[2] = 0;
    memset(m175_vbasis, 0, sizeof m175_vbasis);
    m175_vbasis[0] = 4096; m175_vbasis[4] = 4096; m175_vbasis[8] = 4096;
    m175_s6_n = 0;
    m175_draw_n = 0;
    m175_vsub_n = 0;
    m175_del_obj_calls = 0; m175_del_obj_last = 0;
    m175_dc_get_n = 0; m175_dc_rel_n = 0; m175_ext_n = 0;
    m175_text_last[0] = '\0';
    m175_text_x_last = 0; m175_text_y_last = 0; m175_text_font_last = -1;
    m175_text_n = 0;
    m175_loadstr_n = 0;
}

static int32_t m175_lstrcpy(char *dst, const char *src)
{
    strcpy(dst, src);
    return (int32_t)(uintptr_t)dst;
}

static void m175_del_obj(uint32_t obj)
{
    m175_del_obj_calls++;
    m175_del_obj_last = obj;
}

static void m175_call_sub(uint32_t fn, uint32_t sub, uint32_t vt)
{
    (void)vt;
    if (m175_vsub_n < 32) {
        m175_vsub_fn[m175_vsub_n] = fn;
        m175_vsub_obj[m175_vsub_n] = sub;
    }
    m175_vsub_n++;
}

static int32_t m175_time_fn(void)
{
    return m175_time_now;
}

static void m175_load_string(uint32_t id, char *buf, int32_t size)
{
    if (m175_loadstr_n < 128)
        m175_loadstr_ids[m175_loadstr_n] = id;
    m175_loadstr_n++;
    if (size > 0) {
        buf[0] = 'S';
        buf[1] = (size > 1) ? '\0' : '\0';
    }
}

static int32_t m175_strlen_a(const char *s)
{
    return (int32_t)strlen(s);
}

static int32_t m175_text_extent(int32_t hdc, const char *s, int32_t len,
                                int32_t *sz)
{
    (void)hdc;
    (void)s;
    m175_ext_n++;
    sz[0] = len * 8;
    sz[1] = 14;
    return 1;
}

static int32_t m175_call_s6(uint32_t va, int32_t idx, const int32_t vals[6])
{
    int i;
    (void)va;
    if (m175_s6_n < 8) {
        m175_s6_idx[m175_s6_n] = idx;
        for (i = 0; i < 6; i++)
            m175_s6_vals[m175_s6_n][i] = vals[i];
    }
    m175_s6_n++;
    return 1;
}

static int32_t m175_call_regs(uint32_t va, ow_cb_args *a)
{
    if (m175_n < 256) {
        m175_vas[m175_n] = va;
        m175_a0[m175_n] = a->eax;
        m175_a1[m175_n] = a->edx;
        m175_a2[m175_n] = a->ebx;
        m175_a3[m175_n] = a->ecx;
        m175_s0[m175_n] = a->stack[0];
        m175_s1[m175_n] = a->stack[1];
        m175_s2[m175_n] = a->stack[2];
        m175_s3[m175_n] = a->stack[3];
    }
    m175_n++;

    switch (va) {
    case 0x4E06D4u:
        *(int32_t *)(uintptr_t)a->eax = m175_vw;
        *(int32_t *)(uintptr_t)a->edx = m175_vh;
        return 0;
    case 0x4E1C8Cu:
        *(int32_t *)(uintptr_t)a->edx = m175_vcx;
        *(int32_t *)(uintptr_t)a->ebx = m175_vcy;
        return 0;
    case 0x4E0704u:
        return (int32_t)(uintptr_t)m175_vp;
    case 0x4E1D20u:
        return (int32_t)(uintptr_t)m175_vbasis;
    case 0x4E1D00u:
        return (int32_t)(uintptr_t)m175_voff;
    case 0x4E0610u:
        return 320;
    case 0x4E0630u:
        return 240;
    case 0x4C6610u: {
        const int32_t *m = (const int32_t *)(uintptr_t)a->eax;
        const int32_t *v = (const int32_t *)(uintptr_t)a->edx;
        int32_t *out = (int32_t *)(uintptr_t)a->ebx;
        out[0] = (m[0] * v[0] + m[1] * v[1] + m[2] * v[2]) >> 12;
        out[1] = (m[3] * v[0] + m[4] * v[1] + m[5] * v[2]) >> 12;
        out[2] = (m[6] * v[0] + m[7] * v[1] + m[8] * v[2]) >> 12;
        return 0;
    }
    case 0x4C5DB0u: {
        int32_t *out = (int32_t *)(uintptr_t)a->edx;
        memset(out, 0, 36);
        out[0] = 4096; out[4] = 4096; out[8] = 4096;
        return a->edx;
    }
    case 0x4C51C4u:
        return (a->eax & 0x400) ? 4096 : 0;
    case 0x4C5230u:
        return (a->eax & 0x400) ? 0 : 4096;
    case 0x4E729Cu:
        return m175_d3d;
    case 0x4E72C8u:
        return m175_disp_w;
    case 0x4E72D4u:
        return m175_disp_h;
    case 0x455578u:
        return m175_net_active;
    case 0x4556F8u:
        return m175_net_mode;
    case 0x4557FCu:
        return m175_rule31;
    case 0x4557ECu:
        return m175_rule30;
    case 0x420254u:
        return (a->eax == 3) ? m175_action3 : ((a->eax == 0x0C) ? m175_action12 : 0);
    case 0x4CC524u:
        return m175_fps;
    case 0x4CC53Cu:
        return 16;
    case 0x4CDC84u:
        return (a->eax >= 0 && a->eax < 128) ? m175_key_down[a->eax] : 0;
    case 0x4C65D9u:
        return m175_rand_seq[(m175_rand_i++) & 15];
    case 0x47271Cu:
        return (int32_t)(uintptr_t)m175_player_buf;
    case 0x4EFA68u:
        m175_dc_get_n++;
        *(int32_t *)(uintptr_t)a->edx = 0x1234;
        return 0;
    case 0x4EFA7Cu:
        m175_dc_rel_n++;
        return 0;
    case 0x4F32C4u:
        if (m175_draw_n < 32)
            memcpy(m175_draw_pkts[m175_draw_n],
                   (const uint8_t *)(uintptr_t)a->eax, 24);
        m175_draw_n++;
        return 0;
    case 0x4ECE34u:
    case 0x4ED364u:
        if (a->edx != 0) {
            strncpy(m175_text_last, (const char *)(uintptr_t)a->edx,
                    sizeof m175_text_last - 1);
            m175_text_last[sizeof m175_text_last - 1] = '\0';
        }
        m175_text_x_last = a->ebx;
        m175_text_y_last = a->ecx;
        m175_text_font_last = a->stack[0];
        m175_text_n++;
        return 0;
    case 0x4ED820u:
        *(int32_t *)(uintptr_t)a->ebx = 20;
        *(int32_t *)(uintptr_t)a->ecx = 10;
        return 0;
    case 0x43B270u:
        return ow_clip_line_2d((int32_t *)(uintptr_t)a->eax,
                               (int32_t *)(uintptr_t)a->edx,
                               (int32_t *)(uintptr_t)a->ebx,
                               (int32_t *)(uintptr_t)a->ecx,
                               a->stack[0], a->stack[1],
                               a->stack[2], a->stack[3]);
    case 0x4555C4u:
        return m175_net_field48;
    case 0x455730u:
        return (a->eax >= 0 && a->eax < 8) ? m175_slot_status[a->eax] : 0;
    case 0x455630u:
        return (a->eax >= 0 && a->eax < 8) ? m175_slot_role[a->eax] : 0;
    case 0x4555F0u:
        return 7;
    case 0x456FE8u:
        return 1;
    case 0x4555DCu:
        return (int32_t)(uintptr_t)"P";
    case 0x455644u:
        strcpy((char *)(uintptr_t)a->edx, (a->eax == 1) ? "Blue" : "Red");
        return 0;
    case 0x457478u:
        return (a->eax >= 0 && a->eax < 8) ? m175_slot_ping[a->eax] : 0;
    case 0x4F36FCu:
        return (a->eax + a->edx) & 0xFF;
    default:
        return 0;
    }
}

static const ow_sound_ops m175_sops = { m175_call_regs };
static const ow_font_height_ops m175_fops = {
    m175_strlen_a, m175_text_extent, m175_call_regs
};
static const ow_hud_target_brackets_ops m175_bops = {
    m175_call_regs, m175_time_fn
};
static const ow_hud_overlay_screen_ops m175_sbops = {
    m175_call_regs, m175_load_string
};
static const ow_view_setup_4e1498_ops m175_pops = {
    m175_call_regs, m175_call_s6
};

static void mission175_cases(void)
{
    /* 1. Small helpers: hud_help_close, hud_set_redraw, icon_set_frames,
     *    damage_level_set, text_set_fg/bg, text_style_ctor/dtor, text_measure */
    {
        uint8_t flag64 = 1u;
        int32_t slot9d0 = 0;
        uint8_t icon[0x60];
        uint8_t fa[8] = { 10, 20, 30, 40, 0x34, 0x12, 0, 0 };
        uint8_t fb[8] = { 5, 6, 7, 8, 0x78, 0x56, 0, 0 };
        uint8_t dmg[0xA8];
        uint8_t style[0x80];
        uint8_t disp[16];
        int32_t mw = 0, mh = 0;

        m175_reset();
        m175_player_buf[0x462F] = 1u;
        ow_hud_help_close(&flag64, &m175_sops);
        expect_i("h175 help player", m175_player_buf[0x462F], 0);
        expect_i("h175 help flag", flag64, 0);
        expect_i("h175 help clear", (int32_t)m175_vas[1], 0x472600);

        expect_i("h175 redraw ret", ow_hud_set_redraw_5299d0(3, &slot9d0), 3);
        expect_i("h175 redraw val", slot9d0, 3);

        memset(icon, 0, sizeof icon);
        expect_i("h175 icon ret",
                 ow_hud_icon_set_frames(icon, fa, fb) == icon, 1);
        expect_i("h175 icon a_u1", icon[0x36], 40);
        expect_i("h175 icon a_v1", icon[0x37], 60);
        expect_i("h175 icon a_tex", (int32_t)m172_t_rd32(icon, 0x38u), 0x1234);
        expect_i("h175 icon b_tag", icon[0x43], 0x7C);
        expect_i("h175 icon b_tex", (int32_t)m172_t_rd32(icon, 0x50u), 0x5678);

        memset(dmg, 0, sizeof dmg);
        m172_t_wr32(dmg, 0x9Cu, 0u);
        m172_t_wr32(dmg, 0xA0u, 100u); /* q=25, q2=50, q3=75 */
        ow_hud_damage_level_set(dmg, 0);
        expect_i("h175 dmg 0", (int16_t)m172_t_rd16(dmg, 0x14u), 4);
        ow_hud_damage_level_set(dmg, 24);
        expect_i("h175 dmg 24", (int16_t)m172_t_rd16(dmg, 0x14u), 3);
        ow_hud_damage_level_set(dmg, 25);
        expect_i("h175 dmg 25", (int16_t)m172_t_rd16(dmg, 0x14u), 2);
        ow_hud_damage_level_set(dmg, 50);
        expect_i("h175 dmg 50", (int16_t)m172_t_rd16(dmg, 0x14u), 1);
        ow_hud_damage_level_set(dmg, 75);
        expect_i("h175 dmg 75", (int16_t)m172_t_rd16(dmg, 0x14u), 0);

        memset(style, 0xAA, sizeof style);
        expect_i("h175 fg ret", ow_text_set_fg_rgb(style, 1, 2, 3) == style, 1);
        expect_i("h175 bg ret", ow_text_set_bg_rgb(style, 4, 5, 6) == style, 1);
        expect_i("h175 fg r", (int32_t)m172_t_rd32(style, 0u), 1);
        expect_i("h175 bg b", (int32_t)m172_t_rd32(style, 0x14u), 6);

        expect_i("h175 ctor ret",
                 ow_text_style_ctor(style, "Verdana Bold", m175_lstrcpy) == style, 1);
        expect_i("h175 ctor 24", (int32_t)m172_t_rd32(style, 0x24u), 1);
        expect_i("h175 ctor 28", (int32_t)m172_t_rd32(style, 0x28u), 0x0E);
        expect_i("h175 ctor 3c", (int32_t)m172_t_rd32(style, 0x3Cu), 2);
        expect_i("h175 ctor font", strcmp((const char *)(style + 0x48), "Verdana Bold"), 0);

        m175_reset();
        expect_i("h175 dtor null", ow_text_style_dtor(style, m175_del_obj) == style, 1);
        expect_i("h175 dtor 0", m175_del_obj_calls, 0);
        m172_t_wr32(style, 0x40u, 0xCAFEu);
        (void)ow_text_style_dtor(style, m175_del_obj);
        expect_i("h175 dtor 1", m175_del_obj_calls, 1);
        expect_i("h175 dtor obj", (int32_t)m175_del_obj_last, 0xCAFE);

        m175_reset();
        ow_text_measure_4ed820(disp, "hello", &mw, &mh, &m175_fops);
        expect_i("h175 meas w", mw, 40);
        expect_i("h175 meas h", mh, 14);
        expect_i("h175 meas dc2", m175_dc_get_n == 2 && m175_dc_rel_n == 2, 1);
        expect_i("h175 meas ext2", m175_ext_n, 2);
    }

    /* 2. clip_line_2d (0x43B270) */
    {
        int32_t x1, y1, x2, y2, rc;

        /* Both inside -> 1, unchanged */
        x1 = 10; y1 = 20; x2 = 90; y2 = 80;
        rc = ow_clip_line_2d(&x1, &y1, &x2, &y2, 0, 0, 100, 100);
        expect_i("cl175 inside", rc, 1);
        expect_i("cl175 inside x2", x2, 90);

        /* Trivial reject -> 0 */
        x1 = -10; y1 = 10; x2 = -5; y2 = 90;
        rc = ow_clip_line_2d(&x1, &y1, &x2, &y2, 0, 0, 100, 100);
        expect_i("cl175 reject", rc, 0);

        /* 1-in, 1-out right edge: (50,50)->(150,100) vs [0,0,100,100] -> (100,75) */
        x1 = 50; y1 = 50; x2 = 150; y2 = 100;
        rc = ow_clip_line_2d(&x1, &y1, &x2, &y2, 0, 0, 100, 100);
        expect_i("cl175 right rc", rc, 1);
        expect_i("cl175 right x2", x2, 100);
        expect_i("cl175 right y2", y2, 75);

        /* 2-out crossing box: (-50,25)->(150,125) vs [0,0,100,100] */
        x1 = -50; y1 = 25; x2 = 150; y2 = 125;
        rc = ow_clip_line_2d(&x1, &y1, &x2, &y2, 0, 0, 100, 100);
        expect_i("cl175 2out rc", rc, 1);
        expect_i("cl175 2out p1", x1 == 0 && y1 == 50, 1);
        expect_i("cl175 2out p2", x2 == 100 && y2 == 100, 1);

        /* Vertical (dx==0) crossing top/bottom */
        x1 = 40; y1 = -20; x2 = 40; y2 = 120;
        rc = ow_clip_line_2d(&x1, &y1, &x2, &y2, 0, 0, 100, 100);
        expect_i("cl175 vert rc", rc, 1);
        expect_i("cl175 vert y", y1 == 0 && y2 == 100 && x1 == 40 && x2 == 40, 1);
    }

    /* 3. hud_line_draw_clipped (0x43E644) & hud_blip_shape_draw (0x43E6D0) */
    {
        uint8_t lpkt[16];
        int s;

        memset(lpkt, 0, sizeof lpkt);
        lpkt[7] = 0x40u;
        m175_reset();
        m172_t_wr16(lpkt, 0x08u, 0u);
        m172_t_wr16(lpkt, 0x0Au, 1u);
        m172_t_wr16(lpkt, 0x0Cu, 640u);
        m172_t_wr16(lpkt, 0x0Eu, 479u);
        ow_hud_line_draw_clipped(lpkt, &m175_sops);
        expect_i("hl175 edge ok", m175_draw_n, 1);

        m175_reset();
        m172_t_wr16(lpkt, 0x0Au, 0u); /* y0 < 1 -> rejected */
        ow_hud_line_draw_clipped(lpkt, &m175_sops);
        expect_i("hl175 y0 rej", m175_draw_n, 0);

        for (s = 1; s <= 8; s++) {
            m175_reset();
            ow_hud_blip_shape_draw(s, 100, 100, 0x10, 0x20, 0x30, 8, 0, &m175_sops);
            /* Always 3 rand() + 4 hud_line_draw_clipped() */
            expect_i("blip175 calls", m175_n, 7);
            expect_i("blip175 rand3", m175_vas[2] == 0x4C65D9u && m175_vas[3] == 0x43E644u, 1);
        }
    }

    /* 4. Core widgets: bitmap, weapon_icon, label, centered_label, damage_icon, bar */
    {
        uint8_t w[0x220];

        /* bitmap */
        memset(w, 0, sizeof w);
        m172_t_wr16(w, 0x1Eu, 64u); m172_t_wr16(w, 0x20u, 48u);
        m172_t_wr16(w, 0x24u, 128u); m172_t_wr16(w, 0x26u, 96u);
        m175_reset(); m175_vw = 320; m175_vh = 240;
        ow_hud_bitmap_draw(w, &m175_sops);
        expect_i("bmp175 draw", m175_draw_n, 1);
        expect_i("bmp175 rect",
                 (int16_t)m172_t_rd16(w, 0x30u) == 32
                 && (int16_t)m172_t_rd16(w, 0x34u) == 33, 1);

        /* weapon_icon: -1/-1 early return, dirty gate, active pkt selection */
        memset(w, 0, sizeof w);
        m172_t_wr32(w, 0x38u, 0xFFFFFFFFu);
        m172_t_wr32(w, 0x50u, 0xFFFFFFFFu);
        m175_reset();
        ow_hud_weapon_icon_draw(w, &m175_sops);
        expect_i("wicon175 skip", m175_draw_n, 0);
        m172_t_wr32(w, 0x38u, 1u);
        m172_t_wr32(w, 0x54u, 1u); m172_t_wr32(w, 0x58u, 2u);
        m172_t_wr16(w, 0x14u, 1u);
        ow_hud_weapon_icon_draw(w, &m175_sops);
        expect_i("wicon175 rem", (int32_t)m172_t_rd32(w, 0x58u), 1);
        expect_i("wicon175 sel1", m175_a0[1], (int32_t)(uintptr_t)(w + 0x3Cu));

        /* label: dirty/skip gate */
        memset(w, 0, sizeof w);
        m172_t_wr32(w, 0x1F8u, 1u);
        m172_t_wr32(w, 0x200u, 1u);
        m172_t_wr32(w, 0x1FCu, 5u);
        m175_reset();
        ow_hud_label_draw(w, &m175_sops);
        expect_i("lbl175 skip", m175_text_n, 0);
        expect_i("lbl175 skip state",
                 m172_t_rd32(w, 0x200u) == 0u && m172_t_rd32(w, 0x1FCu) == 4u, 1);
        ow_hud_label_draw(w, &m175_sops);
        expect_i("lbl175 drew", m175_text_n, 1);
        expect_i("lbl175 dec", (int32_t)m172_t_rd32(w, 0x1FCu), 3);

        /* centered_label: ty + 1 offset */
        memset(w, 0, sizeof w);
        m172_t_wr16(w, 0x1Eu, 100u); m172_t_wr16(w, 0x20u, 100u);
        m172_t_wr16(w, 0x24u, 200u); m172_t_wr16(w, 0x26u, 140u);
        strcpy((char *)(w + 0x28), "HI");
        m175_reset();
        ow_hud_centered_label_draw(w, &m175_sops);
        /* tw=20, th=10 -> tx = 100 + (100-20)/2 = 140, ty = 100 + (40-10)/2 + 1 = 116 */
        expect_i("clbl175 pos", m175_text_x_last == 140 && m175_text_y_last == 116, 1);

        /* damage_icon: stride 24 */
        memset(w, 0, sizeof w);
        m172_t_wr16(w, 0x14u, 2u);
        m175_reset();
        ow_hud_damage_icon_draw(w, &m175_sops);
        expect_i("dicon175 pkt", m175_a0[1], (int32_t)(uintptr_t)(w + 0x24u + 48u));

        /* bar: clamp + degenerate bg swap + D3D vs SW ordering */
        memset(w, 0, sizeof w);
        w[0x15] = 0xAA; w[0x16] = 0xBB; w[0x17] = 0xCC;
        w[0x19] = 0x11; w[0x1A] = 0x22; w[0x1B] = 0x33;
        m172_t_wr16(w, 0x1Eu, 10u); m172_t_wr16(w, 0x20u, 20u);
        m172_t_wr16(w, 0x24u, 110u); m172_t_wr16(w, 0x26u, 40u);
        m172_t_wr16(w, 0x28u, 0u); m172_t_wr16(w, 0x2Au, 100u);
        m172_t_wr16(w, 0x2Cu, (uint16_t)(int16_t)-5); /* clamped to 0 -> split==x0 -> swap! */
        m175_reset(); m175_d3d = 0;
        ow_hud_bar_draw(w, &m175_sops);
        expect_i("bar175 clamped", (int16_t)m172_t_rd16(w, 0x2Cu), 0);
        expect_i("bar175 sw order", m175_draw_n == 2
                 && m175_draw_pkts[0][4] == 0x11 /* fg swapped to bg */
                 && (int16_t)m172_t_rd16(m175_draw_pkts[0], 0x0Cu) == 11, 1);
    }

    /* 5. target_brackets_draw (0x43EE14) & unit_names_draw (0x43F438) & radar_draw (0x43F878) */
    {
        static uint8_t obj[0x9A0];

        /* target_brackets: ctor/dtor, vp[3]-=10, lock-on blinker */
        memset(obj, 0, sizeof obj);
        m172_t_wr16(obj, 4u, 6u);
        m172_t_wr16(obj, 0x926u, 1u);
        m172_t_wr16(obj, 0x936u, 0u);
        m172_t_wr16(obj, 0x16u, 3u);
        m172_t_wr32(obj, 0x20u, 100u);
        m172_t_wr32(obj, 0x28u, 0x1900u); /* thresh = 500 */
        m172_t_wr32(obj, 0x948u, 400u);   /* last time = 400 -> delta = 600 >= 500 -> flash! */
        m175_reset(); m175_time_now = 1000;
        ow_hud_target_brackets_draw(obj, &m175_bops);
        expect_i("tb175 vp mut", m175_vp[3], 470);
        expect_i("tb175 flash", (int32_t)m172_t_rd32(obj, 0x944u), 1);
        expect_i("tb175 cleared", m172_t_rd16(obj, 0x926u), 0);
        expect_i("tb175 ctor/dtor",
                 m175_vas[0] == 0x4ECB40u && m175_vas[m175_n - 1] == 0x4ECBD8u, 1);

        /* unit_names: e[+0x20]+=0x80, vp mut, centered label draw */
        memset(obj, 0, sizeof obj);
        m172_t_wr16(obj, 0x924u, 1u);
        m172_t_wr32(obj, 0x20u, 100u);
        m172_t_wr32(obj, 0x28u, 500u);
        strcpy((char *)(obj + 0x2C), "Alpha");
        m175_reset();
        ow_hud_unit_names_draw(obj, m175_lstrcpy, &m175_sops);
        expect_i("un175 z mut", (int32_t)m172_t_rd32(obj, 0x20u), 228);
        expect_i("un175 vp mut", m175_vp[0] == 30 && m175_vp[1] == 20
                 && m175_vp[2] == 580 && m175_vp[3] == 440, 1);
        expect_i("un175 lbl text", strcmp((const char *)(obj + 0x928u + 0x28u), "Alpha"), 0);

        /* radar: D3D order, Y-div order (scale=150 -> 150/100=1), 3 sweep lines only */
        memset(obj, 0, sizeof obj);
        m172_t_wr16(obj, 4u, 2u);
        m172_t_wr16(obj, 0x956u, 0u); m172_t_wr16(obj, 0x958u, 0u);
        m172_t_wr16(obj, 0x95Cu, 99u); m172_t_wr16(obj, 0x95Eu, 99u); /* rw=100, rh=100 */
        m172_t_wr16(obj, 0x974u, 48u); /* scale = (48*100)/32 = 150! */
        m172_t_wr16(obj, 0x926u, 1u);
        m172_t_wr16(obj, 0x16u, 1u);
        m172_t_wr32(obj, 0x18u, 1000u); m172_t_wr32(obj, 0x1Cu, 1000u);
        m175_reset(); m175_d3d = 1;
        ow_hud_radar_draw(obj, &m175_sops);
        /* 1 bg_pkt + 3 sweep lines = 4 packet_draw calls (4th sweep never drawn!) */
        expect_i("rad175 draws", m175_draw_n, 4);
        expect_i("rad175 bg +1/+2",
                 (int16_t)m172_t_rd16(m175_draw_pkts[0], 0x0Cu) == 100
                 && (int16_t)m172_t_rd16(m175_draw_pkts[0], 0x12u) == 101, 1);
        expect_i("rad175 sweep g", m175_draw_pkts[1][5] == 0x50
                 && m175_draw_pkts[2][5] == 0x82
                 && m175_draw_pkts[3][5] == 0xB4, 1);
    }

    /* 6. hud_overlay_screen_draw (0x43B944) */
    {
        uint8_t sb[0x180];
        ow_hud_overlay_screen_globals sbg;
        int p;

        sbg.str_na_full = "N/A";
        sbg.str_na_compact = "N/A";
        for (p = 0; p < 5; p++) {
            sbg.help_hdr[p][0] = "Input Functionality:";
            sbg.help_hdr[p][1] = "Primary:";
            sbg.help_hdr[p][2] = "Secondary:";
        }

        /* Active==0 -> 0 calls */
        memset(sb, 0, sizeof sb);
        m175_reset();
        ow_hud_overlay_screen_draw(sb, &sbg, &m175_sbops);
        expect_i("sb175 off", m175_n, 0);

        /* Page 6 -> 0x47AE88 */
        m172_t_wr32(sb, 0x0Cu, 1u);
        sb[0x170] = 6u;
        m175_reset();
        ow_hud_overlay_screen_draw(sb, &sbg, &m175_sbops);
        expect_i("sb175 p6", (int32_t)m175_vas[m175_n - 1], 0x47AE88);

        /* Page 2 (p=1): 3 headers + 12*3 = 39 text draws, first sid = 0xE9 */
        sb[0x170] = 2u;
        m175_reset();
        ow_hud_overlay_screen_draw(sb, &sbg, &m175_sbops);
        expect_i("sb175 p2 vp3", m175_vp[3], 300);
        expect_i("sb175 p2 draws", m175_text_n, 39);
        expect_i("sb175 p2 sid0", (int32_t)m175_loadstr_ids[0], 0xE9);

        /* Page 0 full team mode + slot 0 active (ping 750 -> 0x9A) */
        sb[0x170] = 0u;
        m175_reset();
        m175_net_mode = 3;
        m175_slot_status[0] = 1;
        m175_slot_ping[0] = 750;
        ow_hud_overlay_screen_draw(sb, &sbg, &m175_sbops);
        expect_i("sb175 p0 ping9a",
                 (int32_t)m175_loadstr_ids[m175_loadstr_n - 1], 0x9A);
    }

    /* 7. 4 HUD inner targets: finish, draw, prepare, stat_update */
    {
        static uint8_t hud[0x4200];
        static uint32_t fake_vt[8];
        ow_hud_prepare_globals pg;
        int32_t lh = 0, lr = 0, ls = 0, lo = 0, lhlp = 0, lc = 0;
        int i;

        fake_vt[3] = 0x11112222u;
        memset(hud, 0, sizeof hud);
        hud[1] = 1u;
        m172_t_wr32(hud, 0x1824u + 0x10u, (uint32_t)(uintptr_t)fake_vt);
        m172_t_wr32(hud, 0x1864u + 0x10u, (uint32_t)(uintptr_t)fake_vt);
        m172_t_wr32(hud, 0x18A4u + 0x10u, (uint32_t)(uintptr_t)fake_vt);
        for (i = 0; i < 6; i++) {
            m172_t_wr32(hud, 0x24C8u + (size_t)i * 0x5Cu + 0x10u,
                        (uint32_t)(uintptr_t)fake_vt);
            m172_t_wr32(hud, 0x26F0u + (size_t)i * 0x204u + 0x10u,
                        (uint32_t)(uintptr_t)fake_vt);
        }

        /* hud_finish_inner: hud[1]==1 -> 9 vcalls (3 + 6) */
        m175_reset(); m175_d3d = 1;
        ow_hud_finish_inner(hud, m175_call_sub, &m175_sops);
        expect_i("fin175 vcalls", m175_vsub_n, 9);
        expect_i("fin175 d3d first", (int32_t)m175_vsub_obj[0],
                 (int32_t)(uintptr_t)(hud + 0x1824u));

        /* hud_draw_inner: FPS cheat + hud[1]==1 stamps 6 rects */
        m175_reset(); m175_action12 = 1; m175_fps = -5;
        ow_hud_draw_inner(hud, m175_call_sub, m175_lstrcpy, &m175_sops);
        expect_i("drw175 fps str", strcmp((const char *)(hud + 0x22D4), "-5"), 0);
        expect_i("drw175 vcalls", m175_vsub_n, 6);
        expect_i("drw175 x0", (int16_t)m172_t_rd16(hud + 0x26F0u, 0x1Eu), 0xB5);

        /* hud_prepare_inner: action 0x0B page 6 -> 1 -> 2 quirk + <512x384 auto-min */
        pg.latch_hud = &lh; pg.latch_radar = &lr; pg.latch_sb = &ls;
        pg.latch_obj = &lo; pg.latch_help = &lhlp; pg.latch_close = &lc;
        hud[1] = 1u; hud[8 + 0x170] = 6u;
        m175_reset(); m175_key_down[0x0B] = 1; m175_disp_w = 320;
        ow_hud_prepare_inner(hud, &pg, &m175_pops);
        expect_i("prep175 6->2", (int8_t)hud[8 + 0x170], 2);
        expect_i("prep175 lowres", (int8_t)hud[1], -1);
        expect_i("prep175 s6", m175_s6_n, 2);

        /* hud_stat_update: kind 1, kind 3 valid weapon & sel change dirtying */
        memset(hud, 0, sizeof hud);
        strcpy((char *)(hud + 0x3D38u + 40u), "Rifle");
        m175_reset();
        ow_hud_stat_update(hud, 1, 77, 0, m175_lstrcpy, &m175_sops);
        expect_i("st175 k1", (int16_t)m172_t_rd16(hud, 0x1650u), 77);
        ow_hud_stat_update(hud, 3, 1, 1, m175_lstrcpy, &m175_sops);
        expect_i("st175 k3 str", strcmp((const char *)(hud + 0x20D0u), "Rifle"), 0);
        expect_i("st175 k3 sel", (int16_t)m172_t_rd16(hud + 0x24C8u, 0x14u), 1);
        expect_i("st175 k3 dirty",
                 m172_t_rd32(hud + 0x26F0u, 0x1FCu) == 5u
                 && m172_t_rd32(hud + 0x26F0u, 0x200u) == 1u
                 && m172_t_rd32(hud + 0x20A8u, 0x1FCu) == 5u, 1);
    }
}

/* batch 176 unit tests: all 29 audio/CD/timer/mixer hooks */
static int m176_call_n;
static uint32_t m176_call_va[64];
static int32_t m176_call_a[64], m176_call_d[64], m176_call_b[64], m176_call_c[64];
static int32_t m176_call_s0[64];
static int32_t m176_snd_dev_state;
static int32_t m176_time_us;
static uint32_t m176_cd_mode_ret, m176_cd_mode_val;
static uint32_t m176_cd_pos_val;
static int32_t m176_qmix_pos_val;
static int32_t m176_combat_ret;
static int32_t m176_rand_seq[4];
static int m176_rand_idx;
static uint8_t m176_ent_table[4 * 44];

static void m176_reset(void)
{
    m176_call_n = 0;
    m176_snd_dev_state = 1;
    m176_time_us = 0;
    m176_cd_mode_ret = 0u;
    m176_cd_mode_val = 0x20Du;
    m176_cd_pos_val = 0u;
    m176_qmix_pos_val = 0;
    m176_combat_ret = 0;
    m176_rand_idx = 0;
    memset(m176_call_va, 0, sizeof m176_call_va);
}

static int32_t m176_regs(uint32_t va, ow_cb_args *a)
{
    if (m176_call_n < 64) {
        m176_call_va[m176_call_n] = va;
        m176_call_a[m176_call_n] = a->eax;
        m176_call_d[m176_call_n] = a->edx;
        m176_call_b[m176_call_n] = a->ebx;
        m176_call_c[m176_call_n] = a->ecx;
        m176_call_s0[m176_call_n] = a->stack[0];
        m176_call_n++;
    }
    if (va == 0x4D03CCu)
        return m176_snd_dev_state;
    if (va == 0x4CC318u)
        return m176_time_us;
    if (va == 0x4D2694u)
        return m176_qmix_pos_val;
    if (va == 0x4F8654u) {
        if (m176_cd_mode_ret == 0u && a->edx != 0)
            *(uint32_t *)(uintptr_t)(uint32_t)a->edx = m176_cd_mode_val;
        return (int32_t)m176_cd_mode_ret;
    }
    if (va == 0x4F96B4u) {
        if (a->edx != 0)
            *(uint32_t *)(uintptr_t)(uint32_t)a->edx = m176_cd_pos_val;
        return 0;
    }
    if (va == 0x4B4DFCu)
        return m176_combat_ret;
    if (va == 0x4C68B8u) {
        const int32_t *p1 = (const int32_t *)(uintptr_t)(uint32_t)a->eax;
        const int32_t *p2 = (const int32_t *)(uintptr_t)(uint32_t)a->edx;
        int32_t dx = p1[0] - p2[0];
        if (dx < 0)
            dx = -dx;
        return dx;
    }
    if (va == 0x426958u)
        return (int32_t)(uintptr_t)ow_entity_slot_426958(a->eax, m176_ent_table);
    if (va == 0x4C65D9u)
        return m176_rand_seq[m176_rand_idx++ & 3];
    if (va == 0x513A7Cu)
        return (int32_t)(uintptr_t)ow_crt_strstr(
            (const char *)(uintptr_t)(uint32_t)a->eax,
            (const char *)(uintptr_t)(uint32_t)a->edx);
    if (va == 0x4B24D0u) {
        const int32_t *pts = (const int32_t *)(uintptr_t)(uint32_t)a->edx;
        int32_t *out_i = (int32_t *)(uintptr_t)(uint32_t)a->ecx;
        int32_t *out_d = (int32_t *)(uintptr_t)(uint32_t)a->stack[0];
        static const int32_t zero_l[3] = {0, 0, 0};
        ow_sound_ops sops_self;
        sops_self.call_regs = m176_regs;
        ow_sound_closest2_vec3(pts, a->ebx, out_i, out_d, zero_l, &sops_self);
        return 0;
    }
    return 0;
}

static const ow_sound_ops m176_sops = { m176_regs };

/* QMixer mock with stop_channel */
static int m176_qm_stop_calls, m176_qm_flush_calls, m176_qm_setvol_calls;
static int m176_qm_playex_calls, m176_qm_getpos_calls;
static int32_t m176_qm_last_vol, m176_qm_last_wave, m176_qm_last_ch;
static int32_t m176_qm_last_flags;
static const int32_t *m176_qm_last_params;
static int32_t m176_qm_pos_a, m176_qm_pos_b;

static int32_t m176_qm_setvol(int32_t s, int32_t c, int32_t a3, int32_t v)
{
    (void)s; (void)a3;
    m176_qm_setvol_calls++;
    m176_qm_last_ch = c;
    m176_qm_last_vol = v;
    return 0;
}
static int32_t m176_qm_playex(int32_t s, int32_t c, int32_t a3, int32_t w,
                              int32_t a5, const int32_t *p)
{
    (void)s; (void)a3; (void)a5;
    m176_qm_playex_calls++;
    m176_qm_last_ch = c;
    m176_qm_last_wave = w;
    m176_qm_last_params = p;
    return 0;
}
static int32_t m176_qm_getpos(int32_t s, int32_t c, int32_t *o0, int32_t *o1,
                              int32_t fl)
{
    (void)s; (void)fl;
    m176_qm_getpos_calls++;
    m176_qm_last_ch = c;
    *o0 = m176_qm_pos_a;
    *o1 = m176_qm_pos_b;
    return 0;
}
static int32_t m176_qm_flush(int32_t s, int32_t c, int32_t fl)
{
    (void)s;
    m176_qm_flush_calls++;
    m176_qm_last_ch = c;
    m176_qm_last_flags = fl;
    return 0;
}
static int32_t m176_qm_stop(int32_t s, int32_t c, int32_t fl)
{
    (void)s;
    m176_qm_stop_calls++;
    m176_qm_last_ch = c;
    m176_qm_last_flags = fl;
    return 0;
}
static int32_t m176_qm_dummy4(int32_t a, int32_t b, int32_t c, int32_t d)
{ (void)a; (void)b; (void)c; (void)d; return 0; }
static int32_t m176_qm_dummy2(int32_t a, int32_t b)
{ (void)a; (void)b; return 0; }
static int32_t m176_qm_dummy_txt(int32_t a, char *b, int32_t c)
{ (void)a; if (c > 0) b[0] = '\0'; return 0; }
static int32_t m176_qm_dummy0(void) { return 0; }
static int32_t m176_qm_dummy_pol(int32_t a, int32_t b, int32_t c, const int32_t *d)
{ (void)a; (void)b; (void)c; (void)d; return 0; }

static const ow_qmixer_ops m176_qops = {
    m176_qm_dummy4, m176_qm_dummy2, m176_qm_dummy_txt, m176_qm_dummy0,
    m176_qm_dummy2, m176_qm_dummy_pol, m176_qm_getpos, m176_qm_setvol,
    m176_qm_playex, m176_qm_flush, m176_qm_stop
};

/* MCI mock */
static uint32_t m176_mci_err, m176_mci_ret_val, m176_mci_last_item;
static int m176_mci_calls;
static uint32_t m176_mci_send(uint32_t dev, uint32_t msg, uint32_t fl, void *p)
{
    uint32_t *s = (uint32_t *)p;
    (void)dev; (void)msg; (void)fl;
    m176_mci_calls++;
    m176_mci_last_item = s[2];
    s[1] = m176_mci_ret_val;
    return m176_mci_err;
}
static int32_t m176_mci_term(uint32_t h, uint32_t c) { (void)h; (void)c; return 1; }
static int32_t m176_mci_errstr(uint32_t e, char *b, uint32_t l)
{ (void)e; if (l > 0) b[0] = '\0'; return 1; }
static const ow_cd_audio_ops m176_cd_ops = {
    m176_mci_term, m176_mci_send, m176_mci_errstr
};

/* Time mock */
static int32_t m176_qpc_lo, m176_qpc_hi, m176_qpc_ok, m176_tgt_val;
static int32_t m176_qpc(int32_t *lo, int32_t *hi)
{ *lo = m176_qpc_lo; *hi = m176_qpc_hi; return m176_qpc_ok; }
static int32_t m176_tgt(void) { return m176_tgt_val; }
static const ow_time_ops m176_tops = { m176_qpc, m176_tgt };

/* Win32 mixer mock */
static uint32_t m176_aux_devs;
static int m176_mx_info_fail_first;
static int m176_mx_ctrl_fail_on;
static int m176_mx_info_calls, m176_mx_ctrl_calls, m176_mx_set_calls;
static uint32_t m176_mx_last_ctrl_type, m176_mx_last_val[2], m176_mx_last_line_id;
static uint32_t m176_mx_aux(void) { return m176_aux_devs; }
static uint32_t m176_mx_info(uint32_t obj, void *mxl, uint32_t fl)
{
    uint8_t *b = (uint8_t *)mxl;
    m176_mx_info_calls++;
    if (fl == 3u && m176_mx_info_fail_first)
        return 1u;
    if (fl == 0x50000000u) {
        m172_t_wr32(b, 0x0Cu, 0x100u + obj);
        m172_t_wr32(b, 0x1Cu, 2u);
        m172_t_wr32(b, 0x24u, 1u);
        strcpy((char *)(b + 0x38u), obj == 1u ? "Aux CD Audio" : "Line In");
        return 0u;
    }
    m172_t_wr32(b, 0x0Cu, 0x200u + obj);
    m172_t_wr32(b, 0x1Cu, 2u);
    m172_t_wr32(b, 0x24u, 1u);
    return 0u;
}
static uint32_t m176_mx_ctrl(uint32_t obj, void *mxlc, uint32_t fl)
{
    uint8_t *b = (uint8_t *)mxlc;
    uint8_t *mc = (uint8_t *)(uintptr_t)m172_t_rd32(b, 0x14u);
    (void)obj; (void)fl;
    m176_mx_ctrl_calls++;
    m176_mx_last_line_id = m172_t_rd32(b, 0x04u);
    m176_mx_last_ctrl_type = m172_t_rd32(b, 0x08u);
    if (m176_mx_ctrl_fail_on == m176_mx_ctrl_calls)
        return 7u;
    m172_t_wr32(mc, 0x04u, 0x555u);
    return 0u;
}
static uint32_t m176_mx_set(uint32_t obj, void *mcd, uint32_t fl)
{
    uint8_t *b = (uint8_t *)mcd;
    const uint32_t *v = (const uint32_t *)(uintptr_t)m172_t_rd32(b, 0x14u);
    (void)obj; (void)fl;
    m176_mx_set_calls++;
    m176_mx_last_val[0] = v[0];
    m176_mx_last_val[1] = v[1];
    return 0u;
}
static const ow_mixer_ops m176_mops = {
    m176_mx_aux, m176_mx_info, m176_mx_ctrl, m176_mx_set
};

static void m176_init_state(ow_audio_state *s, uint8_t *abuf, uint8_t *dbuf,
                            uint8_t *req, int32_t *dev, int32_t *vmin,
                            int32_t *vmax, int32_t *vcur, int32_t *dlim)
{
    memset(abuf, 0, 0x26A4);
    memset(dbuf, 0, 0x02A0);
    memset(req, 0, 0xE0);
    *dev = 0x1234;
    *vmin = 0;
    *vmax = 65535;
    *vcur = 65535;
    *dlim = 5000;
    s->audio_base = abuf;
    s->dgroup_52bbe0 = dbuf;
    s->dist_52c6e4 = dlim;
    s->snd_req_fa265c = req;
    s->snd_dev = dev;
    s->sfx_vol_min = vmin;
    s->sfx_vol_max = vmax;
    s->sfx_vol_cur = vcur;
    s->cd_obj_va = 0x135631Cu;
    s->mixer_obj_va = 0xA045ACu;
    s->cd_music_obj_va = 0xA045B8u;
}

static void mission176_cases(void)
{
    static uint8_t abuf[0x26A4];
    static uint8_t dbuf[0x02A0];
    static uint8_t req[0xE0];
    int32_t dev, vmin, vmax, vcur, dlim;
    ow_audio_state st;

    /* 1. music_cue_set (0x4B29F8) */
    {
        uint8_t cue[32], hdr[4];
        static const uint32_t args[12] = {
            2u, 0xEu, 1u, 2u, 3u, 0xFu, 4u, 5u, 6u, 0x11223344u, 7u, 5u
        };
        memset(cue, 0xAA, sizeof cue);
        memset(hdr, 0xBB, sizeof hdr);
        ow_music_cue_set(cue, hdr, 0x64u, args);
        expect_i("cue176 hdr0", hdr[0], 0x0E);
        expect_i("cue176 hdr1", hdr[1], 5);
        expect_i("cue176 hdr2", hdr[2], 2);
        expect_i("cue176 flag1c", cue[0x1C], 1);
        expect_i("cue176 qm9", cue[0x09], 0);
        expect_i("cue176 volbc", cue[0x0B] == 0x64 && cue[0x0C] == 0x64, 1);
        expect_i("cue176 pos4", (int32_t)m172_t_rd32(cue, 0x04u), 0x11223344);
        expect_i("cue176 d8a", cue[0x08] == 7 && cue[0x0A] == 5, 1);
        expect_i("cue176 tmsf",
                 cue[0x14] == 0xE && cue[0x15] == 1 && cue[0x16] == 2
                 && cue[0x17] == 3 && cue[0x18] == 0xF && cue[0x19] == 4
                 && cue[0x1A] == 5 && cue[0x1B] == 6, 1);
    }

    /* 2. QMixer wrappers (0x4D24E0..0x4D2D78) */
    {
        ow_qmixer_globals qg;
        uint8_t dis = 0, shown = 0;
        int32_t sess = 99, ch = 7, waves[4] = {10, 20, 30, 40};
        memset(&qg, 0, sizeof qg);
        qg.disabled = &dis; qg.session = &sess; qg.channel = &ch;
        qg.error_shown = &shown;
        m176_qm_setvol_calls = m176_qm_playex_calls = m176_qm_getpos_calls = 0;
        m176_qm_flush_calls = m176_qm_stop_calls = 0;
        m176_qm_last_params = (const int32_t *)&ch;
        ow_qmix_music_play(waves, 2, 127, 42, &qg, &m176_qops, &m176_sops);
        expect_i("qm176 play vol", m176_qm_last_vol, 32767);
        expect_i("qm176 play wave", m176_qm_last_wave, 30);
        expect_i("qm176 play null params", m176_qm_last_params == NULL, 1);
        m176_qm_pos_a = 111; m176_qm_pos_b = 222;
        expect_i("qm176 getpos b", ow_qmix_music_get_pos(&qg, &m176_qops, &m176_sops), 222);
        ow_qmix_channel_set_vol(63, &qg, &m176_qops, &m176_sops);
        expect_i("qm176 setvol", m176_qm_last_vol, (63 * 32767) / 127);
        ow_qmix_channel_stop(1u, &qg, &m176_qops, &m176_sops);
        expect_i("qm176 flush", m176_qm_flush_calls == 1 && m176_qm_last_flags == 0, 1);
        ow_qmix_channel_stop(0u, &qg, &m176_qops, &m176_sops);
        expect_i("qm176 stop 0x1000", m176_qm_stop_calls == 1 && m176_qm_last_flags == 0x1000, 1);
        ow_qmix_ambient_play(waves, 1, 100, &qg, &m176_qops, &m176_sops);
        expect_i("qm176 amb wave", m176_qm_last_wave, 20);
    }

    /* 3. CD / MCI / time_mark_us (0x4F8478..0x4F96B4, 0x4CC564) */
    {
        uint8_t cd[0x28];
        uint32_t out = 0xDEADBEEFu;
        ow_time_globals tg;
        int32_t qf = 0;
        double qsc = 1.0;
        uint32_t base_us = 0u;

        memset(cd, 0, sizeof cd);
        expect_i("cd176 range closed", ow_cd_set_play_range(cd, 10u, 20u), 0);
        m172_t_wr32(cd, 0x24u, 1u);
        expect_i("cd176 range open", ow_cd_set_play_range(cd, 10u, 20u), 1);
        expect_i("cd176 range fields",
                 m172_t_rd32(cd, 0x10u) == 10u && m172_t_rd32(cd, 0x14u) == 20u
                 && m172_t_rd32(cd, 0x04u) == 0xFFFFFFFFu, 1);

        m176_mci_err = 5u; m176_mci_ret_val = 0x1234u;
        expect_i("cd176 pos err", (int32_t)ow_cd_status_pos(cd, &out, &m176_cd_ops), 5);
        expect_i("cd176 pos always writes", (int32_t)out, 0x1234);

        out = 0xCAFEu; m176_mci_err = 5u; m176_mci_ret_val = 0x20Eu;
        expect_i("cd176 mode err", (int32_t)ow_cd_status_mode(cd, &out, &m176_cd_ops), 5);
        expect_i("cd176 mode preserves on err", (int32_t)out, 0xCAFE);
        m176_mci_err = 0u;
        expect_i("cd176 mode ok", (int32_t)ow_cd_status_mode(cd, &out, &m176_cd_ops), 0);
        expect_i("cd176 mode writes on ok", (int32_t)out, 0x20E);

        m176_reset();
        (void)ow_cd_music_play(cd, 1u, 2u, &m176_sops);
        expect_i("cd176 play calls",
                 m176_call_n == 3 && m176_call_va[0] == 0x4F8478u
                 && m176_call_va[1] == 0x4F86C4u && m176_call_d[1] == 2
                 && m176_call_va[2] == 0x4CC564u, 1);
        m176_reset();
        (void)ow_cd_music_pause(cd, &m176_sops);
        expect_i("cd176 pause", m176_call_n == 1 && m176_call_va[0] == 0x4F86C4u
                 && m176_call_d[0] == 4, 1);
        m176_reset();
        (void)ow_cd_music_pos(cd, &out, &m176_sops);
        expect_i("cd176 mpos", m176_call_n == 1 && m176_call_va[0] == 0x4F84F8u, 1);

        tg.qpc_flag = &qf; tg.qpc_scale = &qsc;
        m176_tgt_val = 77;
        expect_i("tm176 mark ret", ow_time_mark_us(&tg, &base_us, &m176_tops), 77000);
        expect_i("tm176 mark store", (int32_t)base_us, 77000);
    }

    /* 4. Win32 mixer helpers (0x4FF408, 0x4FF604, 0x4FFC50) */
    {
        uint8_t mx[16];
        uint32_t p0[10], p1[10], p2[10], p3[10];
        ow_mixer_preset_tables pt;
        int32_t dcnt = 2;

        memset(mx, 0, sizeof mx);
        m172_t_wr32(mx, 4u, 1u);
        m172_t_wr32(mx, 8u, 0u);
        memset(p2, 0, sizeof p2);
        m176_reset();
        ow_mixer_set_cd_volume(mx, 0x4321u, &dcnt, p2, &m176_sops);
        expect_i("mx176 cd vol",
                 p2[2] == 0x4321u && p2[7] == 0x4321u
                 && m176_call_n == 2 && m176_call_va[0] == 0x4FF604u
                 && m176_call_d[0] == 2, 1);

        m176_reset();
        m176_aux_devs = 3u;
        m176_mx_info_fail_first = 1;
        m176_mx_ctrl_fail_on = 0;
        m176_mx_info_calls = m176_mx_ctrl_calls = m176_mx_set_calls = 0;
        ow_mixer_set_line_volume(mx, 0x1005u, 0x7777u, "CD", &m176_mops, &m176_sops);
        expect_i("mx176 aux cd fallback",
                 m176_mx_last_line_id == 0x101u && m176_mx_last_val[0] == 0x7777u
                 && m176_mx_last_val[1] == 0x7777u, 1);

        memset(p0, 0, sizeof p0); memset(p1, 0, sizeof p1); memset(p3, 0, sizeof p3);
        p1[0] = 10u; p1[1] = 20u; p1[2] = 30u; p1[3] = 40u; p1[4] = 50u;
        pt.presets[0] = p0; pt.presets[1] = p1; pt.presets[2] = p2; pt.presets[3] = p3;
        m176_reset();
        m176_mx_info_fail_first = 0;
        m176_mx_ctrl_fail_on = 1; /* fail bass control -> clears mixer+4 and skips treble */
        m176_mx_info_calls = m176_mx_ctrl_calls = m176_mx_set_calls = 0;
        ow_mixer_apply_preset(mx, 1u, &pt, &m176_mops, &m176_sops);
        expect_i("mx176 preset lines",
                 m176_call_n == 3 && m176_call_d[0] == 4 && m176_call_b[0] == 10
                 && m176_call_d[1] == 0x1005 && m176_call_b[1] == 30
                 && m176_call_d[2] == 0x1008 && m176_call_b[2] == 20, 1);
        expect_i("mx176 tone err clears +4",
                 m172_t_rd32(mx, 4u) == 0u && m176_mx_ctrl_calls == 1
                 && m176_mx_set_calls == 0, 1);
    }

    /* 5. Group D: entity_slot_426958, sound_closest2_vec3, sound_mission7_emitter */
    {
        int32_t pts[9] = { 500, 0, 0, 100, 0, 0, 300, 0, 0 };
        int32_t listener[3] = { 0, 0, 0 };
        int32_t oi[2], od[2];
        ow_sound_mission7_globals g7;
        int32_t m7pts[6] = { 900, 0, 0, 300, 0, 0 };
        int32_t rad = 1;
        uint8_t uw = 1u;

        expect_i("ent176 stride",
                 (int32_t)(ow_entity_slot_426958(3, m176_ent_table) - m176_ent_table),
                 3 * 44);
        m176_reset();
        ow_sound_closest2_vec3(pts, 3, oi, od, listener, &m176_sops);
        expect_i("c2_176 order",
                 oi[0] == 1 && od[0] == 100 && oi[1] == 2 && od[1] == 300, 1);

        g7.pts_52bd98 = m7pts; g7.radius_52cb34 = &rad;
        g7.underwater_f8c2d1 = &uw; g7.snd_req_fa265c = req;
        g7.snd_dev_135638c = &dev; dev = 1;
        m176_reset();
        ow_sound_mission7_emitter(0, &g7, &m176_sops);
        expect_i("m7_176 boundary <=300 uw",
                 m172_t_rd32(req, 0u) == 0x87u && m172_t_rd32(req, 0x0Cu) == 0x21u
                 && m176_call_va[m176_call_n - 1] == 0x4AE6B4u, 1);
        uw = 0u; m7pts[3] = 301;
        m176_reset();
        ow_sound_mission7_emitter(0, &g7, &m176_sops);
        expect_i("m7_176 >300 stops",
                 m176_call_va[m176_call_n - 1] == 0x4CD044u, 1);
    }

    /* 6. cd_track_play_segment + music_combat_check + music_track_switch + music_state_transition */
    {
        m176_init_state(&st, abuf, dbuf, req, &dev, &vmin, &vmax, &vcur, &dlim);
        /* early exit for mission 0x12 with play count > 0 */
        m172_t_wr16(abuf + (0xF8C096u - 0xF89C3Cu), 0u, 0x12u);
        m172_t_wr32(abuf + (0xF89C44u - 0xF89C3Cu), 0u, 1u);
        m176_reset();
        ow_cd_track_play_segment(&st, &m176_sops);
        expect_i("cdseg176 m12 early", m176_call_n, 0);

        /* early exit for mission 6 && state 2 && count > 0 */
        m172_t_wr16(abuf + (0xF8C096u - 0xF89C3Cu), 0u, 6u);
        m172_t_wr32(abuf + (0xF8C1D4u - 0xF89C3Cu), 0u, 2u);
        ow_cd_track_play_segment(&st, &m176_sops);
        expect_i("cdseg176 m6s2 early", m176_call_n, 0);

        /* active TMSF packing & m*60+s calculation */
        m172_t_wr32(abuf + (0xF89C44u - 0xF89C3Cu), 0u, 0u);
        m172_t_wr32(abuf + (0xF8C1F8u - 0xF89C3Cu), 0u, 2u);
        m172_t_wr32(abuf + (0xF8C234u - 0xF89C3Cu), 0u, 0x3F01u);
        abuf[(0xF8C09Cu + 2u * 0x20u + 0x0Bu) - 0xF89C3Cu] = 10u;
        abuf[(0xF8C09Cu + 2u * 0x20u + 0x0Cu) - 0xF89C3Cu] = 5u;
        abuf[(0xF8C09Cu + 2u * 0x20u + 0x14u) - 0xF89C3Cu] = 2u; /* track */
        abuf[(0xF8C09Cu + 2u * 0x20u + 0x15u) - 0xF89C3Cu] = 1u; /* min */
        abuf[(0xF8C09Cu + 2u * 0x20u + 0x16u) - 0xF89C3Cu] = 5u; /* sec */
        abuf[(0xF8C09Cu + 2u * 0x20u + 0x18u) - 0xF89C3Cu] = 2u;
        abuf[(0xF8C09Cu + 2u * 0x20u + 0x19u) - 0xF89C3Cu] = 3u;
        abuf[(0xF8C09Cu + 2u * 0x20u + 0x1Au) - 0xF89C3Cu] = 10u;
        m176_reset();
        m176_cd_pos_val = 0x00050102u; /* t=2, m=1, s=5 */
        m176_time_us = 123456;
        ow_cd_track_play_segment(&st, &m176_sops);
        expect_i("cdseg176 vol", m176_call_va[0] == 0x4FF408u && m176_call_d[0] == 50, 1);
        expect_i("cdseg176 from_to",
                 m176_call_va[2] == 0x4F966Cu && m176_call_d[2] == 0x00050102
                 && m176_call_b[2] == 0x000A0302, 1);
        expect_i("cdseg176 secs",
                 m172_t_rd32(abuf + (0xF89C60u - 0xF89C3Cu), 0u) == 65u
                 && m172_t_rd32(abuf + (0xF89C64u - 0xF89C3Cu), 0u) == 190u
                 && m172_t_rd32(abuf + (0xF89C44u - 0xF89C3Cu), 0u) == 1u, 1);

        /* music_combat_check */
        m172_t_wr32(abuf + (0xF8C1F8u - 0xF89C3Cu), 0u, 1u);
        m172_t_wr32(abuf + (0xF8C1ECu - 0xF89C3Cu), 0u, 0x2Du);
        m172_t_wr32(abuf + (0xF8C1DCu - 0xF89C3Cu), 0u, 2u);
        expect_i("cmb176 s1 hp45 dc2", ow_music_combat_check(&st), 1);
        m172_t_wr32(abuf + (0xF8C1DCu - 0xF89C3Cu), 0u, 1u);
        expect_i("cmb176 s1 hp45 dc1", ow_music_combat_check(&st), 0);

        /* music_state_transition initial switch (cur == -1) */
        m172_t_wr32(abuf + (0xF8C1D4u - 0xF89C3Cu), 0u, 0xFFFFFFFFu);
        m176_reset();
        ow_music_state_transition(3, &st, &m176_sops);
        expect_i("mst176 init switch",
                 m176_call_n >= 1 && m176_call_va[0] == 0x4B380Cu
                 && m176_call_a[0] == 3
                 && m172_t_rd32(abuf + (0xF8C028u - 0xF89C3Cu), 0u) == 0xFFFFFFFEu, 1);

        /* music_track_switch to slot 0 stops old QMixer and clears timer */
        m172_t_wr32(abuf + (0xF8C1D4u - 0xF89C3Cu), 0u, 2u);
        m172_t_wr32(abuf + (0xF89C54u - 0xF89C3Cu), 0u, 999u);
        m176_reset();
        ow_music_track_switch(0, &st, &m176_sops);
        expect_i("mts176 slot0",
                 m172_t_rd32(abuf + (0xF8C1D4u - 0xF89C3Cu), 0u) == 0u
                 && m172_t_rd32(abuf + (0xF89C54u - 0xF89C3Cu), 0u) == 0u
                 && abuf[0xF8C02Cu - 0xF89C3Cu] == 1u, 1);
    }

    /* 7. music_mission_tick (0x4B5008) */
    {
        m176_init_state(&st, abuf, dbuf, req, &dev, &vmin, &vmax, &vcur, &dlim);
        /* gate skipped when [0x52BC1D]==0 && id!=0x1A */
        dbuf[0x52BC1Du - 0x52BBE0u] = 0u;
        m172_t_wr16(abuf + (0xF8C096u - 0xF89C3Cu), 0u, 1u);
        m172_t_wr32(abuf + (0xF8C1DCu - 0xF89C3Cu), 0u, 9u);
        m176_reset();
        ow_music_mission_tick(0, &st, &m176_sops);
        expect_i("mmt176 gate skip",
                 m176_call_n == 0
                 && m172_t_rd32(abuf + (0xF8C1DCu - 0xF89C3Cu), 0u) == 9u, 1);

        /* CD sting fires 0x5D/0x71/0x72, restores vol, resets counters & HP=100 */
        dbuf[0x52BC1Du - 0x52BBE0u] = 1u;
        dbuf[0x52BC1Cu - 0x52BBE0u] = 0xFFu; /* -1 -> uses [0xF8C234] */
        m172_t_wr16(abuf + (0xF8C096u - 0xF89C3Cu), 0u, 1u);
        m172_t_wr32(abuf + (0xF8C1D4u - 0xF89C3Cu), 0u, 2u);
        m172_t_wr32(abuf + (0xF8C1F8u - 0xF89C3Cu), 0u, 2u);
        m172_t_wr32(abuf + (0xF89C54u - 0xF89C3Cu), 0u, 1000000u);
        m172_t_wr32(abuf + (0xF89C60u - 0xF89C3Cu), 0u, 50u);
        m172_t_wr32(abuf + (0xF89C64u - 0xF89C3Cu), 0u, 60u);
        m172_t_wr32(abuf + (0xF8C234u - 0xF89C3Cu), 0u, 12000u);
        m172_t_wr32(abuf + (0xF8C1ECu - 0xF89C3Cu), 0u, 50u);
        m172_t_wr32(abuf + (0xF8C1DCu - 0xF89C3Cu), 0u, 7u);
        abuf[0xF8C098u - 0xF89C3Cu] = 1u;
        vcur = 40000; vmin = 1000;
        m176_reset();
        m176_time_us = 11000000; /* +10s -> 60 >= 59 */
        ow_music_mission_tick(0, &st, &m176_sops);
        expect_i("mmt176 sting vol restored", vcur, 40000);
        expect_i("mmt176 sting 3 plays + trans",
                 m176_call_n == 6 && m176_call_va[2] == 0x4AE6B4u
                 && m176_call_va[3] == 0x4AE6B4u && m176_call_va[4] == 0x4AE6B4u
                 && m176_call_va[5] == 0x4B4A24u && m176_call_d[5] == 3, 1);
        expect_i("mmt176 exit reset",
                 m172_t_rd32(abuf + (0xF8C1DCu - 0xF89C3Cu), 0u) == 0u
                 && m172_t_rd32(abuf + (0xF8C1ECu - 0xF89C3Cu), 0u) == 100u, 1);
    }

    /* 8. ambient_sound_tick (0x4B3BA0) */
    {
        m176_init_state(&st, abuf, dbuf, req, &dev, &vmin, &vmax, &vcur, &dlim);
        m172_t_wr32(abuf + (0xF8C1D0u - 0xF89C3Cu), 0u, 0xFFFFFFFFu);
        /* fallback when nothing active -> stop + [-1] */
        m176_reset();
        ow_ambient_sound_tick(&st, &m176_sops);
        expect_i("amb176 fallback",
                 m176_call_n == 1 && m176_call_va[0] == 0x4D2D78u
                 && m172_t_rd32(abuf + (0xF8C1D0u - 0xF89C3Cu), 0u) == 0xFFFFFFFFu, 1);

        /* slot 2 ignores [0xF8C098]==0 while slot 4 requires it */
        abuf[0xF8C098u - 0xF89C3Cu] = 0u;
        abuf[0xF8C1B4u - 0xF89C3Cu] = 1u;
        abuf[0xF8C23Bu - 0xF89C3Cu] = 1u;
        abuf[0xF8C19Cu - 0xF89C3Cu] = 1u;
        abuf[0xF8C2D1u - 0xF89C3Cu] = 1u;
        abuf[0xF8C195u - 0xF89C3Cu] = 127u;
        abuf[0xF8C196u - 0xF89C3Cu] = 127u;
        vcur = 65535;
        m176_reset();
        ow_ambient_sound_tick(&st, &m176_sops);
        expect_i("amb176 slot2 ignores 0xF8C098==0",
                 m172_t_rd32(abuf + (0xF8C1D0u - 0xF89C3Cu), 0u) == 2u
                 && m176_call_va[1] == 0x4D2B3Cu && m176_call_d[1] == 2
                 && m176_call_b[1] == 127, 1);

        /* priority 4 > 0 > 1 > 3 > 5 > 2 when [0xF8C098]==1 */
        abuf[0xF8C098u - 0xF89C3Cu] = 1u;
        abuf[0xF8C1ADu - 0xF89C3Cu] = 64u;
        abuf[0xF8C1AEu - 0xF89C3Cu] = 127u;
        m176_reset();
        ow_ambient_sound_tick(&st, &m176_sops);
        expect_i("amb176 slot4 wins + scaling",
                 m172_t_rd32(abuf + (0xF8C1D0u - 0xF89C3Cu), 0u) == 4u
                 && m176_call_va[1] == 0x4D2B3Cu && m176_call_d[1] == 4
                 && m176_call_b[1] == 64, 1);
    }

    /* 9. sound_event_loop (0x4AF288) */
    {
        m176_init_state(&st, abuf, dbuf, req, &dev, &vmin, &vmax, &vcur, &dlim);
        m172_t_wr32(dbuf + (0x52BC14u - 0x52BBE0u), 0u, 0xFFFFFFFFu);
        m172_t_wr32(dbuf + (0x52BC18u - 0x52BBE0u), 0u, 0xFFFFFFFFu);
        /* mission 7 dispatches to 0x4B2740, plus [0xF8C25C]==1 plays 0x9C */
        abuf[0xF89DFCu - 0xF89C3Cu] = 7u;
        abuf[0xF8C25Cu - 0xF89C3Cu] = 1u;
        m176_reset();
        ow_sound_event_loop(0x55, &st, &m176_sops);
        expect_i("sel176 m7 + 0x9C",
                 m176_call_n == 2 && m176_call_va[0] == 0x4B2740u
                 && m176_call_a[0] == 0x55 && m176_call_va[1] == 0x4AE6B4u
                 && m172_t_rd32(req, 0u) == 0x9Cu, 1);
    }
}

/* ---- Batch 177 tests: 35 SP sub-ticks beneath 0x433F70 ---- */
static uint32_t m177_va[128];
static int32_t m177_a[128], m177_d[128], m177_b[128], m177_c[128];
static int32_t m177_s0[128], m177_s1[128], m177_s2[128];
static int m177_n;
static int32_t m177_dev_state, m177_dt_ms, m177_fscale, m177_fcount;
static int32_t m177_net_on, m177_net_host, m177_net_lp;
static int32_t m177_rand_seq[32];
static int m177_rand_pos, m177_rand_len;
static uint8_t m177_unit_buf[0x40];
static uint8_t m177_ent_buf[0x40];
static int32_t m177_door_pos[3];
static uint8_t m177_player_rec[0x400];
static uint8_t m177_player_body[0x400];
static int32_t m177_dist_ret;
static uint8_t m177_ray_res[0x40];
static uint8_t m177_part_buf[0x40];
static int32_t m177_jitter_buf[3];
static int32_t m177_cur_node;
static uint32_t m177_input_mask;
static float m177_dt_scaled_val;
static int m177_last_snd_id;
static int m177_cam_clip_calls;

static void m177_reset(void)
{
    m177_n = 0;
    m177_dev_state = 1;
    m177_dt_ms = 20;
    m177_fscale = 20;
    m177_fcount = 1;
    m177_net_on = 0;
    m177_net_host = 0;
    m177_net_lp = 0;
    m177_rand_pos = 0;
    m177_rand_len = 0;
    m177_dist_ret = 100;
    m177_cur_node = 0x11223344;
    m177_input_mask = 0u;
    m177_last_snd_id = -1;
    m177_cam_clip_calls = 0;
}

static int32_t m177_next_rand(void)
{
    if (m177_rand_pos < m177_rand_len)
        return m177_rand_seq[m177_rand_pos++];
    return 0;
}

static float m177_get_dt_scaled(void)
{
    return m177_dt_scaled_val;
}

static int32_t m177_call(uint32_t va, ow_cb_args *a)
{
    if (m177_n < 128) {
        m177_va[m177_n] = va;
        m177_a[m177_n] = a->eax;
        m177_d[m177_n] = a->edx;
        m177_b[m177_n] = a->ebx;
        m177_c[m177_n] = a->ecx;
        m177_s0[m177_n] = a->stack[0];
        m177_s1[m177_n] = a->stack[1];
        m177_s2[m177_n] = a->stack[2];
        m177_n++;
    }
    switch (va) {
    case 0x4D03CCu: return m177_dev_state;
    case 0x4CC53Cu: return m177_dt_ms;
    case 0x4CC544u: return m177_fscale;
    case 0x4CC55Cu: return m177_fcount;
    case 0x455578u: return m177_net_on;
    case 0x4555D0u: return m177_net_host;
    case 0x4555F0u: return m177_net_lp;
    case 0x4C65D9u: return m177_next_rand();
    case 0x436740u: return (int32_t)(uintptr_t)m177_unit_buf;
    case 0x426958u: return (int32_t)(uintptr_t)m177_ent_buf;
    case 0x4AF21Cu:
    case 0x4AF264u: return (int32_t)(uintptr_t)m177_door_pos;
    case 0x4C68B8u: return m177_dist_ret;
    case 0x4C52BCu: return (a->eax >= 0 ? 100 : -100) + (a->edx >= 0 ? 20 : -20);
    case 0x435AF0u: return 0;
    case 0x47271Cu: return (int32_t)(uintptr_t)m177_player_rec;
    case 0x46E4C0u: return (int32_t)(uintptr_t)m177_player_body;
    case 0x4CC834u: return m177_cur_node;
    case 0x4C8FD0u: return 0x5A5Au;
    case 0x4C8F38u: return (int32_t)(uintptr_t)m177_ray_res;
    case 0x4CDC84u:
        if (a->eax >= 0x50 && a->eax <= 0x55)
            return (int32_t)((m177_input_mask >> (a->eax - 0x50)) & 1u);
        return 0;
    case 0x4C650Cu: return a->edx; /* approach -> jump directly to tgt */
    case 0x4C6404u: return a->edx; /* angle_approach -> jump directly to tgt */
    case 0x4C6610u:
    case 0x4C6684u: {
        const int32_t *in = (const int32_t *)(uintptr_t)(uint32_t)a->edx;
        int32_t *out = (int32_t *)(uintptr_t)(uint32_t)a->ebx;
        out[0] = in[0]; out[1] = in[1]; out[2] = in[2];
        return 0;
    }
    case 0x4A8458u:
        m177_cam_clip_calls++;
        return 0;
    case 0x431EC8u: return (int32_t)(uintptr_t)m177_part_buf;
    case 0x427C28u: return (int32_t)(uintptr_t)m177_jitter_buf;
    case 0x4AE6B4u:
        m177_last_snd_id++;
        return 0;
    default: return 0;
    }
}

static const ow_sound_ops m177_ops = { m177_call };

static int m177_count_va(uint32_t va)
{
    int i, c = 0;
    for (i = 0; i < m177_n; i++)
        if (m177_va[i] == va)
            c++;
    return c;
}

static void mission177_cases(void)
{
    /* 1. 177a tiny leaves */
    {
        static uint8_t v0[0x100], v1[0x100];
        uint8_t *views[2];
        int32_t pos[3] = { 11, -22, 33 };
        int32_t dst_pos[3] = { 0, 0, 0 };
        uint8_t pl[0x40];
        int32_t hp_g = 0;
        uint8_t uw_g = 0u;
        uint8_t sp_flag = 0u;
        uint8_t req[0xE0];
        int32_t dev = 7;
        ow_splash_globals spg;
        int32_t vtimer = 0x2B0, vid = 5;
        uint8_t vstate = 0u;
        ow_voice_timer_globals vtg;

        memset(v0, 0, sizeof v0);
        memset(v1, 0, sizeof v1);
        views[0] = v0; views[1] = v1;
        ow_camera_set_look_target(pos, 1, views);
        ow_camera_set_look_target(pos, 2, views);
        expect_i("cam177 look target",
                 m172_t_rd32(v1, 0xECu) == 11u
                 && m172_t_rd32(v1, 0xF0u) == (uint32_t)(-22)
                 && m172_t_rd32(v1, 0xF4u) == 33u
                 && m172_t_rd32(v0, 0xECu) == 0u, 1);

        ow_sound_set_player_pos(pos, dst_pos);
        expect_i("snd177 player pos",
                 dst_pos[0] == 11 && dst_pos[1] == -22 && dst_pos[2] == 33, 1);

        memset(pl, 0, sizeof pl);
        m172_t_wr16(pl, 0x20u, 37u);
        m172_t_wr16(pl, 0x22u, 150u);
        expect_i("hp177 pct trunc", ow_player_health_pct(pl), 24);

        ow_sound_set_player_hp(88, &hp_g);
        ow_sound_set_underwater(1u, &uw_g);
        expect_i("snd177 hp+uw", hp_g == 88 && uw_g == 1u, 1);

        /* sound_set_splash_state: rising (0x53), steady 1 (no-op), falling (stop 0x80 + 0x6C), steady 0 (stop 0x80 only) */
        memset(req, 0, sizeof req);
        spg.splash_f8c2d0 = &sp_flag;
        spg.player_pos_f8c2c4 = dst_pos;
        spg.snd_req_fa265c = req;
        spg.snd_dev_135638c = &dev;
        m177_reset();
        ow_sound_set_splash_state(1u, &spg, &m177_ops);
        expect_i("spl177 rising 0x53",
                 sp_flag == 1u && m172_t_rd32(req, 0u) == 0x53u
                 && m177_n == 1 && m177_va[0] == 0x4AE6B4u, 1);
        m177_reset();
        ow_sound_set_splash_state(1u, &spg, &m177_ops);
        expect_i("spl177 steady1 noop", sp_flag == 1u && m177_n == 0, 1);
        m177_reset();
        ow_sound_set_splash_state(0u, &spg, &m177_ops);
        expect_i("spl177 falling stop80+6C",
                 sp_flag == 0u && m172_t_rd32(req, 0u) == 0x6Cu
                 && m177_n == 3 && m177_va[0] == 0x4D03CCu
                 && m177_va[1] == 0x4CD044u && m177_a[1] == 0x80
                 && m177_va[2] == 0x4AE6B4u, 1);
        m177_reset();
        ow_sound_set_splash_state(0u, &spg, &m177_ops);
        expect_i("spl177 steady0 stop80 only",
                 m177_n == 2 && m177_va[1] == 0x4CD044u && m177_a[1] == 0x80, 1);

        /* mission_voice_timer_tick clamp at 0x2BC */
        vtg.timer_f852bc = &vtimer;
        vtg.state_f852b8 = &vstate;
        vtg.voice_id_52bbcc = &vid;
        m177_reset(); m177_dt_ms = 5;
        ow_mission_voice_timer_tick(&vtg, &m177_ops);
        expect_i("vt177 below clamp", vtimer == 0x2B5 && vstate == 0u && vid == 5, 1);
        m177_reset(); m177_dt_ms = 20;
        ow_mission_voice_timer_tick(&vtg, &m177_ops);
        expect_i("vt177 clamp 0x2BC", vtimer == 0x2BC && vstate == 0x13u && vid == -1, 1);
    }

    /* 2. 177a powerup_respawn_tick (0x46E01C) + net_queue_event4 (0x466F28) */
    {
        static uint8_t nbuf[0x500];
        static uint8_t pslots[3 * 0x94];
        int32_t npos = 0x10, nslot = 1;
        ow_net_event4_globals ng;
        uint8_t en = 1u;
        int16_t cnt = 3, timer = 0x4A0;
        ow_powerup_respawn_globals pg;

        memset(nbuf, 0, sizeof nbuf);
        ng.pos_7205f8 = &npos;
        ng.slot_720630 = &nslot;
        ng.buf_71f3e0 = nbuf;
        m177_reset();
        ow_net_queue_event4(0x11u, 0x02u, &ng, &m177_ops);
        expect_i("nev177 write4",
                 npos == 0x14 && nbuf[0x24C + 0x10] == 0x2Au
                 && nbuf[0x24C + 0x11] == 0x11u
                 && nbuf[0x24C + 0x12] == 0x02u
                 && nbuf[0x24C + 0x13] == 0u && m177_n == 0, 1);
        npos = 0x201;
        m177_reset();
        ow_net_queue_event4(0x11u, 0x02u, &ng, &m177_ops);
        expect_i("nev177 0x201 overflow guard",
                 npos == 0x201 && m177_n == 1 && m177_va[0] == 0x455578u, 1);

        memset(pslots, 0, sizeof pslots);
        pg.enabled_7210d2 = &en;
        pg.count_7210d0 = &cnt;
        pg.timer_7210d4 = &timer;
        pg.slots_7211e8 = pslots;
        /* occupied slot -> +0x258 retry */
        pslots[1 * 0x94] = 1u;
        m177_reset();
        m177_rand_seq[0] = 4; m177_rand_len = 1; /* 4 % 3 = 1 */
        ow_powerup_respawn_tick(0x20, &pg, &m177_ops);
        expect_i("pwr177 occupied +0x258", timer == 0x258 && m177_count_va(0x466F28u) == 0, 1);
        /* empty slot + net host -> spawn + net_queue_event4(0x11, 2) */
        timer = 0x4B0;
        m177_reset();
        m177_net_on = 1; m177_net_host = 1;
        m177_rand_seq[0] = 5; m177_rand_len = 1; /* 5 % 3 = 2 */
        ow_powerup_respawn_tick(0, &pg, &m177_ops);
        expect_i("pwr177 empty spawn+net",
                 timer == 0 && pslots[2 * 0x94] == 1u && pslots[2 * 0x94 + 1] == 0u
                 && m177_count_va(0x466F28u) == 1
                 && m177_va[m177_n - 1] == 0x466F28u
                 && m177_a[m177_n - 1] == 0x11 && m177_d[m177_n - 1] == 2, 1);
    }

    /* 3. 177a unit_slot_436740 (0x436740) + target_overlay_tick (0x438B88) */
    {
        void *utab[3] = { (void *)0x1000, (void *)0x2000, (void *)0x3000 };
        int32_t ucnt = 2;
        static uint8_t ov[8 * 0x24];
        uint8_t en = 1u;
        ow_target_overlay_globals og;

        expect_i("us177 in+oob",
                 ow_unit_slot_436740(1, &ucnt, utab) == (void *)0x2000
                 && ow_unit_slot_436740(2, &ucnt, utab) == NULL, 1);

        memset(ov, 0, sizeof ov);
        memset(m177_unit_buf, 0, sizeof m177_unit_buf);
        memset(m177_ent_buf, 0, sizeof m177_ent_buf);
        /* unit: hp=7, max=10 (<0x20 -> 16/10*7 = 11.2 -> 11) */
        m172_t_wr16(m177_unit_buf, 0x20u, 7u);
        m172_t_wr16(m177_unit_buf, 0x22u, 10u);
        m172_t_wr32(m177_unit_buf, 0x24u, 111u);
        m172_t_wr32(m177_unit_buf, 0x28u, 222u);
        m172_t_wr32(m177_unit_buf, 0x2Cu, 333u);
        /* entity: hp=150, max=200 (>0x80 -> 64/200*150 = 48) */
        m172_t_wr16(m177_ent_buf, 0x0Cu, 200u);
        m172_t_wr16(m177_ent_buf, 0x0Eu, 150u);
        m172_t_wr32(m177_ent_buf, 0x14u, 0x99u);
        m172_t_wr32(m177_ent_buf, 0x1Cu, 444u);
        /* slot 0: kind 0 (<0x20), slot 1: kind 1 (>0x80), slot 2: invalid kind 5 */
        m172_t_wr32(ov + 0 * 0x24, 0x14u, 50u); ov[0 * 0x24 + 0x18] = 0u;
        m172_t_wr32(ov + 1 * 0x24, 0x14u, 50u); ov[1 * 0x24 + 0x18] = 1u;
        m172_t_wr32(ov + 2 * 0x24, 0x14u, 50u); ov[2 * 0x24 + 0x18] = 5u;
        og.enabled_527c48 = &en;
        og.slots_6574b8 = ov;
        m177_reset(); m177_dt_ms = 10;
        ow_target_overlay_tick(&og, &m177_ops);
        expect_i("ov177 kind0 <0x20",
                 m172_t_rd32(ov, 0u) == 111u && m172_t_rd32(ov, 0x20u) == 0xC0u
                 && m172_t_rd32(ov, 0x0Cu) == 0x10u && m172_t_rd32(ov, 0x10u) == 11u, 1);
        expect_i("ov177 kind1 >0x80",
                 m172_t_rd32(ov + 0x24, 0u) == 444u && m172_t_rd32(ov + 0x24, 0x20u) == 0x99u
                 && m172_t_rd32(ov + 0x24, 0x0Cu) == 0x40u
                 && m172_t_rd32(ov + 0x24, 0x10u) == 48u, 1);
        expect_i("ov177 invalid kind clears", m172_t_rd32(ov + 2 * 0x24, 0x14u), 0);
        /* 0x20..0x80 halving */
        m172_t_wr16(m177_unit_buf, 0x20u, 0x33u);
        m172_t_wr16(m177_unit_buf, 0x22u, 0x64u);
        ow_target_overlay_tick(&og, &m177_ops);
        expect_i("ov177 mid 0x20..0x80",
                 m172_t_rd32(ov, 0x0Cu) == 0x32u && m172_t_rd32(ov, 0x10u) == 0x19u, 1);
    }

    /* 4. 177a door cluster (0x4AE940, 0x4AF21C, 0x4AF264, 0x4235A0) */
    {
        static uint8_t dtable[30 * 12];
        int32_t spec_pos[3] = { 0, 0x280, -0x65E0 };
        int32_t dev = 1, sid = 0x5C;
        static uint8_t doors[20 * 0x14];
        uint8_t dnode[16];
        uint8_t req[0xE0];
        uint32_t sobj = 0xABCDu;
        ow_door_anim_globals dg;

        m177_reset();
        ow_sound_stop_current(&dev, &sid, &m177_ops);
        expect_i("dr177 stop_current",
                 m177_n == 2 && m177_va[1] == 0x4CD044u && m177_a[1] == 0x5C, 1);
        expect_i("dr177 door_pos_get",
                 ow_sound_door_pos_get(5, dtable) == dtable + 60
                 && ow_sound_door_pos_get(0x1E, dtable) == NULL
                 && ow_sound_special_door_pos(spec_pos) == spec_pos, 1);

        memset(doors, 0, sizeof doors);
        memset(dnode, 0, sizeof dnode);
        memset(req, 0, sizeof req);
        dnode[6] = 2u; dnode[7] = 0u;
        m172_t_wr32(doors, 0u, (uint32_t)(uintptr_t)dnode);
        doors[4] = 1u; doors[0x10] = 2u; doors[0x11] = 1u;
        m172_t_wr32(doors, 0x0Cu, 0x1B69u); /* special door */
        dg.doors_647754 = doors;
        dg.sound_obj_a045a4 = &sobj;
        dg.snd_req_fa265c = req;
        /* state 2 -> frame 1 -> state 1 */
        ow_door_anim_tick(&dg, &m177_ops);
        expect_i("dr177 open step", dnode[7] == 1u && doors[0x10] == 2u, 1);
        ow_door_anim_tick(&dg, &m177_ops);
        expect_i("dr177 2->1", doors[0x10] == 1u && m172_t_rd32(doors, 8u) == 0x78u, 1);
        /* state 1 special (0, 0x280, -0x65E0) -> stop 0x5C & 1->3 */
        m177_door_pos[0] = 0; m177_door_pos[1] = 0x280; m177_door_pos[2] = -0x65E0;
        m177_reset(); m177_dt_ms = 0x78;
        ow_door_anim_tick(&dg, &m177_ops);
        expect_i("dr177 1->3 special 0x5C",
                 doors[0x10] == 3u && m172_t_rd32(req, 0u) == 0x5Cu
                 && m172_t_rd32(req, 4u) == 0x14Du
                 && m177_va[1] == 0x4AF264u && m177_va[2] == 0x4AE940u, 1);
        /* state 1 regular door -> play 0x6E */
        doors[0x10] = 1u; m172_t_wr32(doors, 8u, 5u); m172_t_wr32(doors, 0x0Cu, 0x100u);
        m177_door_pos[0] = 10; m177_door_pos[1] = 20; m177_door_pos[2] = 30;
        m177_reset(); m177_dt_ms = 5;
        ow_door_anim_tick(&dg, &m177_ops);
        expect_i("dr177 1->3 regular 0x6E",
                 doors[0x10] == 3u && m172_t_rd32(req, 0u) == 0x6Eu
                 && m177_va[1] == 0x4AF21Cu && m177_va[2] == 0x4AE6B4u, 1);
        /* state 3 -> frame 0 -> state 0 */
        ow_door_anim_tick(&dg, &m177_ops);
        expect_i("dr177 close step", dnode[7] == 0u && doors[0x10] == 3u, 1);
        ow_door_anim_tick(&dg, &m177_ops);
        expect_i("dr177 3->0", doors[0x10] == 0u, 1);
    }

    /* 5. 177a patrol mover cluster (0x49DF20, 0x4B6A94, 0x427D84) */
    {
        int16_t ang[3];
        int32_t fpos[3] = { 0, 0, 0 }, tpos[3] = { 10, 20, 30 };
        uint8_t emit[2 * 24];
        static uint8_t ents[2 * 44];
        uint8_t pnode[0x40];
        uint8_t *pnode_ptr = pnode;
        int32_t wps[12] = { 0,0,0, 100,0,0, 100,100,0, 0,100,0 };
        int32_t eidx = 0, wp_prev = 2, wp_next = 3;
        float pt = 0.96f;
        uint32_t sobj = 0x5555u;
        ow_patrol_mover_globals pmg;

        m177_reset();
        ow_vec3_look_angles(ang, fpos, tpos, &m177_ops);
        expect_i("vla177 pitch/yaw",
                 ang[0] == -120 && ang[1] == 0 && ang[2] == 120, 1);

        memset(emit, 0, sizeof emit);
        expect_i("em177 inactive 0xFF",
                 (int32_t)ow_sound_emitter_set_pos(1, tpos, emit), 0xFF);
        emit[24 + 0x14] = 1u;
        expect_i("em177 active 0",
                 (int32_t)ow_sound_emitter_set_pos(1, tpos, emit) == 0
                 && m172_t_rd32(emit + 24, 8u) == 10u
                 && m172_t_rd32(emit + 24, 16u) == 30u, 1);

        memset(ents, 0, sizeof ents);
        memset(pnode, 0, sizeof pnode);
        memset(m177_player_rec, 0, sizeof m177_player_rec);
        m172_t_wr16(ents, 0x0Eu, 50u); /* hp >= 1 */
        ents[0x19] = 2u;               /* emitter slot >= 0 */
        ents[0x28] = 1u;               /* active */
        m172_t_wr32(m177_player_rec, 0x298u, 10u);
        m172_t_wr32(m177_player_rec, 0x29Cu, 90u);
        m172_t_wr32(m177_player_rec, 0x2A0u, 0x80u); /* > pos[2]+0x60 (0+0x60) */
        pmg.ent_idx_648850 = &eidx;
        pmg.entities_647920 = ents;
        pmg.wps_648854 = wps;
        pmg.t_648884 = &pt;
        pmg.prev_648888 = &wp_prev;
        pmg.next_64888c = &wp_next;
        pmg.node_648890 = &pnode_ptr;
        pmg.sound_obj_a045a4 = &sobj;
        m177_reset();
        m177_dt_scaled_val = 1.0f; /* 0.96 + 0.05 = 1.01 >= 1.0 -> wraps 3->0 */
        m177_dist_ret = 0x100;     /* < 0x1C0 -> nudge */
        ow_patrol_mover_tick(&pmg, m177_get_dt_scaled, &m177_ops);
        expect_i("pat177 wrap 3->0",
                 wp_prev == 3 && wp_next == 0 && pt == 0.0f
                 && m172_t_rd32(pnode, 0x2Cu) == 100u
                 && m177_count_va(0x4B6A94u) == 1, 1);
        expect_i("pat177 nudge <0x1C0",
                 m172_t_rd32(m177_player_rec, 0x298u) == (uint32_t)(10 + 0x40)
                 && m172_t_rd32(m177_player_rec, 0x29Cu) == (uint32_t)(90 - 0x40)
                 && m172_t_rd32(m177_player_rec, 0x2A0u) == (uint32_t)(0x80 + 0x40), 1);
    }

    /* 6. 177b camera subsystem (0x4C6404, 0x4C8F38, 0x4E1B78, 0x4E1BD0, 0x4A8458, 0x4A690C) */
    {
        uint32_t rflag = 99u;
        static uint8_t vw[0x100];
        uint8_t *vws[2];
        int16_t vang[4] = { 10, 20, 30, 40 };
        int32_t vpos[3] = { 100, 200, 300 };
        static uint8_t pl[0x400], f8[0x200];
        int32_t ti[3], to[3], mat[9], pp[3];
        int16_t ta[3];
        ow_camera_globals cg;

        m177_reset(); m177_fscale = 20;
        expect_i("ang177 wrap +minstep",
                 ow_angle_approach_i16(0x7FA, -0x7FA, 1, &m177_ops), 0x7FB);
        expect_i("ang177 wrap overshoot",
                 ow_angle_approach_i16(0x7FA, -0x7FA, 500, &m177_ops), -0x7FA);
        expect_i("ang177 neg minstep",
                 ow_angle_approach_i16(10, 5, 1, &m177_ops), 9);

        m177_reset();
        expect_i("wray177 forward+clr",
                 ow_world_raycast(1, 2, 3, 4, 5, 6, &rflag, &m177_ops) == 0x5A5A
                 && rflag == 0u && m177_va[1] == 0x4C8FD0u
                 && m177_s0[1] == 5 && m177_s1[1] == 6 && m177_s2[1] == 0x11223344, 1);

        memset(vw, 0, sizeof vw);
        vws[0] = vw; vws[1] = NULL;
        ow_view_set_angles(vang, 0, vws);
        ow_view_set_pos(vpos, 0, vws);
        expect_i("vw177 set ang+pos",
                 m172_t_rd32(vw, 0xE4u) == (uint32_t)(10 | (20 << 16))
                 && m172_t_rd32(vw, 0xECu) == 100u && m172_t_rd32(vw, 0xF4u) == 300u, 1);

        /* camera_wall_clip hit & miss */
        memset(pl, 0, sizeof pl);
        memset(f8, 0, sizeof f8);
        memset(m177_ray_res, 0, sizeof m177_ray_res);
        m172_t_wr32(pl, 0xF8u, (uint32_t)(uintptr_t)f8);
        m172_t_wr32(pl, 0x254u, 100u); m172_t_wr32(pl, 0x258u, 200u); m172_t_wr32(pl, 0x25Cu, 300u);
        m172_t_wr32(pl, 0x390u, 5u);
        cg.tmp_in_f853c8 = ti; cg.tmp_ang_f853d4 = ta; cg.tmp_out_f853dc = to;
        cg.mat_f853e8 = mat; cg.prev_pos_f85418 = pp;
        m177_reset();
        ow_camera_wall_clip(pl, &cg, &m177_ops);
        expect_i("cwc177 miss zeroes 0x390", m172_t_rd32(pl, 0x390u), 0);
        m172_t_wr32(m177_ray_res, 0u, 1u);
        m172_t_wr32(m177_ray_res, 0x24u, 110u);
        m172_t_wr32(m177_ray_res, 0x28u, 180u); /* delta y = -20 -> +0x60=+76 > -0x80 -> clamped -0x80 */
        m172_t_wr32(m177_ray_res, 0x2Cu, 290u); /* z=290 < 300+0x60 -> clamped 396 */
        m177_reset();
        ow_camera_wall_clip(pl, &cg, &m177_ops);
        expect_i("cwc177 hit+zclamp",
                 m172_t_rd32(pl, 0x390u) == 1u
                 && m172_t_rd32(pl, 0x380u) == (uint32_t)(200 - 0x80)
                 && m172_t_rd32(pl, 0x384u) == (uint32_t)(300 + 0x60), 1);

        /* camera_tick modes 0x0A, 0x0B, 0x0D/0x0E (-0xAA/-0x38), 0x10 (/32) + recoil shake */
        memset(pl, 0, sizeof pl);
        pl[3] = 0x0Au;
        m172_t_wr32(pl, 0x254u, 10u); m172_t_wr32(pl, 0x258u, 20u); m172_t_wr32(pl, 0x25Cu, 30u);
        m172_t_wr16(pl, 0x268u, 100u); m172_t_wr16(pl, 0x26Cu, 200u);
        m172_t_wr32(pl, 0x394u, 30u); /* shake -> pitch += 30, shake = -(60/3) = -20 */
        m177_reset();
        ow_camera_tick(pl, &cg, &m177_ops);
        expect_i("cam177 mode0A+shake",
                 m172_t_rd32(pl, 0x36Cu) == (uint32_t)(30 + 0x60)
                 && (int16_t)m172_t_rd16(pl, 0x35Cu) == 130
                 && (int32_t)m172_t_rd32(pl, 0x394u) == -20
                 && m177_count_va(0x4E1B78u) == 1 && m177_count_va(0x4E1BD0u) == 1, 1);

        /* mode 0x0D pitch bias -0xAA, mode 0x0E pitch bias -0x38 */
        memset(pl, 0, sizeof pl);
        pl[3] = 0x0Du;
        m172_t_wr32(pl, 0x254u, 10u); m172_t_wr32(pl, 0x258u, 10u); m172_t_wr32(pl, 0x25Cu, 10u);
        m177_reset();
        ow_camera_tick(pl, &cg, &m177_ops);
        expect_i("cam177 mode0D -0xAA",
                 m177_cam_clip_calls == 1
                 && (int16_t)m172_t_rd16(pl, 0x35Cu) == (int16_t)(-120 - 0xAA), 1);
        memset(pl, 0, sizeof pl);
        pl[3] = 0x0Eu;
        m172_t_wr32(pl, 0x254u, 10u); m172_t_wr32(pl, 0x258u, 10u); m172_t_wr32(pl, 0x25Cu, 10u);
        m177_reset();
        ow_camera_tick(pl, &cg, &m177_ops);
        expect_i("cam177 mode0E -0x38",
                 m177_cam_clip_calls == 0
                 && (int16_t)m172_t_rd16(pl, 0x35Cu) == (int16_t)(-120 - 0x38), 1);

        /* mode 0x10 /32 round-toward-zero: -31 / 32 == 0, -64 / 32 == -2 */
        memset(pl, 0, sizeof pl);
        pl[3] = 0x10u;
        m172_t_wr32(pl, 0x37Cu, 64u); m172_t_wr32(pl, 0x380u, 31u); m172_t_wr32(pl, 0x384u, 0u);
        m172_t_wr32(pl, 0x370u, 0u);  m172_t_wr32(pl, 0x374u, 0u);  m172_t_wr32(pl, 0x378u, 0u);
        m177_reset();
        ow_camera_tick(pl, &cg, &m177_ops);
        expect_i("cam177 mode10 /32 rtz",
                 m177_count_va(0x4C52BCu) == 2
                 && m172_t_rd32(pl, 0x364u) == 64u, 1);

        /* mode 0x0B & 0x0F normal + input look */
        memset(pl, 0, sizeof pl);
        pl[3] = 0x0Bu; pl[0x3A] = 1u;
        m177_reset(); m177_input_mask = (1u << 5) | (1u << 2); /* mod + 0x52 */
        ow_camera_tick(pl, &cg, &m177_ops);
        expect_i("cam177 mode0B+look",
                 m177_cam_clip_calls == 1 && (int16_t)m172_t_rd16(pl, 0x354u) == 0x400, 1);
    }

    /* 7. 177b demolition & shatter helpers */
    {
        int32_t base[3] = { 1000, 2000, 3000 };
        int32_t jout[3] = { 77, 88, 99 };
        int32_t vel[3] = { -1, 2, -3 };
        uint8_t marker[0x100];
        uint8_t *mptr = marker;
        uint8_t sw_nodes[8][16];
        uint8_t *sws[8];
        uint8_t tgt_obj[16];
        int i;
        int32_t c1 = 9, c2 = 9, c3 = 9, fa = 0, fb = 0, xctx = 0x777, scur = 0, ssrc = 5;
        ow_shatter_collect_globals scg;
        uint8_t sh_root[0x180], sh_ctx[0x40], sh_node[0x20];
        uint8_t *sh_root_p = sh_root, *sh_ctx_p = sh_ctx, *sh_cur = NULL;
        static uint8_t sh_slots[4 * 0x2B0];
        ow_shatter_spawn_globals ssg;
        static uint8_t rec_in[18 * 0x20], rec_mats[2 * 0x30];
        static uint8_t dstate[0x108], dreq[0xE0], dnode_a0[16], part_nodes[10][0x40];
        int32_t dvel[6];
        ow_demolition_globals dg;

        /* vec3_jitter_rand quotient rand()/range quirk + range==0 preservation */
        m177_reset();
        m177_rand_seq[0] = 1; m177_rand_seq[1] = 250; /* + (250/10 = 25) */
        m177_rand_seq[2] = 0; m177_rand_seq[3] = 250; /* - (250/20 = 12) */
        m177_rand_len = 4;
        ow_vec3_jitter_rand(base, 10, 0, 20, jout, &m177_ops);
        expect_i("jit177 quot+zero",
                 jout[0] == 1025 && jout[1] == 88 && jout[2] == 2988, 1);

        /* particle_spawn_vel + collapse_marker_trigger */
        memset(m177_part_buf, 0, sizeof m177_part_buf);
        m177_reset();
        expect_i("psv177 vel write",
                 ow_particle_spawn_vel(base, vel, 0x300, 0x0D, &m177_ops) == m177_part_buf
                 && m172_t_rd32(m177_part_buf, 0x1Cu) == (uint32_t)(-1)
                 && m172_t_rd32(m177_part_buf, 0x24u) == (uint32_t)(-3), 1);

        memset(marker, 0, sizeof marker);
        m177_reset();
        ow_collapse_marker_trigger(base, &mptr, &m177_ops);
        expect_i("cmt177 pos+0xC0A",
                 m172_t_rd32(marker, 0xECu) == 1000u && m177_n == 1
                 && m177_va[0] == 0x49DE00u && m177_a[0] == 0xC0A && m177_b[0] == 1, 1);

        /* world_switch_set_state all 8 IDs + anim_node_set_frame trigger */
        {
            static const uint16_t ids[8] = {
                0x0067u, 0x0C08u, 0x0C09u, 0x0BBAu,
                0x0C0Au, 0x0BE1u, 0x1B89u, 0x1B58u
            };
            int ok8 = 1;
            for (i = 0; i < 8; i++) sws[i] = sw_nodes[i];
            m177_reset();
            for (i = 0; i < 8; i++)
                ow_world_switch_set_state(ids[i], (uint16_t)(i + 1), sws, &m177_ops);
            ow_world_switch_set_state(0x9999u, 1u, sws, &m177_ops);
            if (m177_n != 8) ok8 = 0;
            for (i = 0; i < 8; i++) {
                if (m177_va[i] != 0x4DF1CCu
                    || m177_a[i] != (int32_t)(uintptr_t)sws[i]
                    || m177_d[i] != i + 1)
                    ok8 = 0;
            }
            expect_i("wsw177 all 8 ids", ok8, 1);
        }
        memset(sw_nodes[0], 0, 16);
        sw_nodes[0][0] = 9u; sw_nodes[0][6] = 4u; sw_nodes[0][8] = 0x22u; sw_nodes[0][9] = 2u;
        m172_t_wr32(sw_nodes[0], 0x0Cu, (uint32_t)(uintptr_t)tgt_obj);
        m177_reset();
        ow_anim_node_set_frame(sw_nodes[0], 2u, &m177_ops);
        expect_i("anf177 trigger 0x4DF204",
                 sw_nodes[0][7] == 2u && m177_n == 1 && m177_va[0] == 0x4DF204u
                 && m177_a[0] == (int32_t)(uintptr_t)tgt_obj && m177_d[0] == 0x22, 1);

        /* shatter_collect_tris */
        memset(sh_root, 0, sizeof sh_root);
        m172_t_wr32(sh_root, 0x160u, 0x44332211u);
        scg.tri_count_12d6a1c = &c1; scg.batch_count_12d6a20 = &c2; scg.aux_count_12d6a24 = &c3;
        scg.flag_a_12d6a4c = &fa; scg.flag_b_12d6a50 = &fb; scg.xform_ctx_12d6a54 = &xctx;
        scg.scale_cur_52d210 = &scur; scg.scale_src_52d214 = &ssrc;
        scg.parts_buf_va = 0x12BA6D8u; scg.mats_buf_va = 0x12C23D8u; scg.scratch_va = 0x12C6ED8u;
        m177_reset();
        ow_shatter_collect_tris(sh_root, &scg, &m177_ops);
        expect_i("shc177 collect sequence",
                 c1 == 0 && c2 == 1 && fa == 0 && fb == 0 && scur == 5
                 && m177_n == 3 && m177_va[0] == 0x4CC630u && m177_b[0] == 0x777
                 && m177_va[1] == 0x4DDB1Cu && m177_d[1] == 0x44332211
                 && m177_va[2] == 0x4E5960u, 1);

        /* shatter_spawn: node[0]==4 subtraction + 4-slot exhaustion */
        memset(sh_slots, 0, sizeof sh_slots);
        memset(sh_node, 0, sizeof sh_node);
        sh_node[0] = 4u;
        m172_t_wr32(sh_node, 4u, 100u); m172_t_wr32(sh_node, 8u, 200u); m172_t_wr32(sh_node, 0x0Cu, 300u);
        ssg.root_12d7780 = &sh_root_p; ssg.ctx_12d777c = &sh_ctx_p;
        ssg.slots_12d7784 = sh_slots; ssg.cur_slot_12d8244 = &sh_cur;
        m177_reset();
        ow_shatter_spawn(sh_node, base, 0x14, 0x4B, &ssg, &m177_ops);
        expect_i("shs177 type4 sub + alloc",
                 m172_t_rd32(sh_root, 0xECu) == 900u
                 && m172_t_rd32(sh_root, 0xF0u) == 1800u
                 && m172_t_rd32(sh_root, 0xF4u) == 2700u
                 && sh_cur == sh_slots && m172_t_rd32(sh_slots, 0u) == 1u
                 && m172_t_rd32(sh_slots, 0x0Cu) == 0x4Bu, 1);
        for (i = 0; i < 4; i++) m172_t_wr32(sh_slots + i * 0x2B0, 0u, 1u);
        m177_reset();
        ow_shatter_spawn(sh_node, base, 0x14, 0x4B, &ssg, &m177_ops);
        expect_i("shs177 4-slot exhaustion", m177_n, 0);

        /* shatter_record_parts 16-part cap */
        memset(rec_in, 0, sizeof rec_in);
        memset(rec_mats, 0, sizeof rec_mats);
        m172_t_wr32(sh_slots, 4u, 0u);
        sh_cur = sh_slots;
        m177_reset();
        ow_shatter_record_parts(rec_in, 18, rec_mats, &sh_cur, &m177_ops);
        expect_i("shr177 16-part cap",
                 m172_t_rd32(sh_slots, 4u) == 16u && m177_count_va(0x4C6610u) == 16, 1);

        /* structure_collapse_reset 0x6482BC zeroing quirk */
        memset(dstate, 0, sizeof dstate);
        dg.state_648294 = dstate; dg.vel_6478ec = dvel; dg.snd_req_fa265c = dreq;
        ow_structure_collapse_reset(0x1B89, (void *)0xDEAD0001u, &dg);
        expect_i("scr177 0x6482BC zero quirk",
                 m172_t_rd32(dstate + (0x6482BCu - 0x648294u), 0u) == 0u
                 && m172_t_rd32(dstate + (0x648390u - 0x648294u), 0u) == (uint32_t)(-0x540), 1);
        ow_structure_collapse_reset(0x1B76, (void *)0xBEEF0002u, &dg);
        expect_i("scr177 0x1B76 binds 6482B8",
                 m172_t_rd32(dstate + (0x6482B8u - 0x648294u), 0u), 0xBEEF0002u);

        /* blow_tower_tick init + final */
        memset(dstate, 0, sizeof dstate);
        memset(dreq, 0, sizeof dreq);
        memset(dnode_a0, 0, sizeof dnode_a0);
        dnode_a0[6] = 5u;
        m172_t_wr16(dstate, 0u, 1u); /* active */
        m172_t_wr16(dstate, 2u, 0u); /* tick 0 */
        m172_t_wr16(dstate, 4u, 1u); /* old_prob < 2 -> clamps to 2 */
        m172_t_wr16(dstate, 6u, 1u); /* end == 1 -> final fires same tick */
        m172_t_wr32(dstate, 0x0Cu, (uint32_t)(uintptr_t)dnode_a0);
        m172_t_wr32(dstate, 0x10u, 100u); m172_t_wr32(dstate, 0x18u, 0x1000u);
        m177_reset();
        m177_rand_seq[0] = 1; m177_rand_seq[1] = 1; m177_rand_len = 2; /* skip mid blast, final kind=2 */
        ow_blow_tower_tick(&dg, &m177_ops);
        expect_i("bt177 init+final",
                 m172_t_rd16(dstate, 0u) == 0u && dnode_a0[7] == 4u
                 && m172_t_rd16(dstate, 4u) == 0x14u
                 && m177_count_va(0x4E4B08u) == 1 && m177_count_va(0x433E68u) == 2, 1);

        /* structure_collapse_tick tick0 + final */
        memset(dstate, 0, sizeof dstate);
        memset(part_nodes, 0, sizeof part_nodes);
        for (i = 0; i < 9; i++) {
            m172_t_wr32(part_nodes[i], 0x30u, 0x500u);
            m172_t_wr32(dstate + (0x6482C0u - 0x648294u) + (size_t)i * 4u, 0u,
                        (uint32_t)(uintptr_t)part_nodes[i]);
        }
        m172_t_wr16(dstate + (0x6482B0u - 0x648294u), 0u, 1u);
        m172_t_wr16(dstate + (0x6482B2u - 0x648294u), 0u, 0u);
        m172_t_wr16(dstate + (0x6482B4u - 0x648294u), 0u, 5u);
        m172_t_wr16(dstate + (0x6482B6u - 0x648294u), 0u, 10u);
        m177_reset(); m177_dt_ms = 10;
        m177_rand_seq[0] = 1; m177_rand_seq[1] = 0; m177_rand_len = 2;
        ow_structure_collapse_tick(&dg, &m177_ops);
        expect_i("sct177 tick0+final",
                 m177_count_va(0x49DE00u) == 2 && m177_count_va(0x4270C4u) == 1
                 && m172_t_rd16(dstate + (0x6482B4u - 0x648294u), 0u) == 2u, 1);
    }
}

/* Batch 178: 0x411E78 Units/AI tick and 20 sub-routines */
static uint32_t m178_va[128];
static int32_t m178_a[128], m178_d[128], m178_b[128], m178_c[128], m178_s0[128];
static int m178_n;
static int32_t m178_dt_ms;
static int32_t m178_rand_seq[32];
static int m178_rand_len, m178_rand_pos;
static uint8_t m178_squads[12 * 0xE8];
static int32_t m178_unit_cnt;
static uint8_t m178_live_buf[24][0x180];
static uint8_t *m178_live_ptrs[24];
static int32_t m178_live_cnt;
static uint8_t m178_vis_buf[48][0x170];
static uint8_t *m178_vis_ptrs[48];
static uint8_t m178_vis_own[48];
static uint8_t *m178_actors[8];
static int32_t m178_actor_cnt;
static uint8_t m178_navs[8 * 24];
static uint8_t m178_player[0x60];
static uint8_t m178_world[0x3100];
static uint8_t m178_v04_alive[24];
static int m178_v08_n, m178_v14_n, m178_v28_n;
static int32_t m178_v08_dmg[16], m178_v08_ht[16];
static void *m178_v08_dir[16];
static int32_t m178_v14_sq[16], m178_v14_rk[16];
static int32_t m178_v28_dt[16];
static int32_t m178_trig_match_mask;
static int32_t m178_dist_ret;
static int32_t m178_find_ret, m178_find_is_pl;

static void m178_reset_log(void)
{
    m178_n = 0;
    m178_rand_len = 0;
    m178_rand_pos = 0;
    m178_v08_n = 0;
    m178_v14_n = 0;
    m178_v28_n = 0;
    m178_trig_match_mask = 0;
    m178_dist_ret = 0;
}

static int m178_count_va(uint32_t va)
{
    int i, c = 0;
    for (i = 0; i < m178_n; i++) {
        if (m178_va[i] == va)
            c++;
    }
    return c;
}

static uint8_t m178_vcall04(void *actor)
{
    int i;
    for (i = 0; i < 24; i++) {
        if ((uint8_t *)actor == m178_live_buf[i])
            return m178_v04_alive[i];
    }
    return 1u;
}

static void m178_vcall08(void *actor, int32_t src, int32_t dmg,
                         int32_t hit_type, void *dir)
{
    (void)actor;
    (void)src;
    if (m178_v08_n < 16) {
        m178_v08_dmg[m178_v08_n] = dmg;
        m178_v08_ht[m178_v08_n] = hit_type;
        m178_v08_dir[m178_v08_n] = dir;
    }
    m178_v08_n++;
}

static void m178_vcall14(void *actor, int32_t squad_idx, int32_t rank)
{
    (void)actor;
    if (m178_v14_n < 16) {
        m178_v14_sq[m178_v14_n] = squad_idx;
        m178_v14_rk[m178_v14_n] = rank;
    }
    m178_v14_n++;
}

static void m178_vcall28(void *actor, int32_t dt)
{
    (void)actor;
    if (m178_v28_n < 16)
        m178_v28_dt[m178_v28_n] = dt;
    m178_v28_n++;
}

static int32_t m178_call_regs(uint32_t va, ow_cb_args *a)
{
    if (m178_n < 128) {
        m178_va[m178_n] = va;
        m178_a[m178_n] = a->eax;
        m178_d[m178_n] = a->edx;
        m178_b[m178_n] = a->ebx;
        m178_c[m178_n] = a->ecx;
        m178_s0[m178_n] = a->stack[0];
    }
    m178_n++;
    if (va == 0x4117E8u)
        return m178_unit_cnt;
    if (va == 0x4117F0u)
        return (int32_t)(uintptr_t)(m178_squads + (size_t)a->eax * 0xE8u);
    if (va == 0x436738u)
        return m178_actor_cnt;
    if (va == 0x436754u)
        return (int32_t)(uintptr_t)m178_actors;
    if (va == 0x436740u)
        return (a->eax >= 0 && a->eax < m178_actor_cnt)
            ? (int32_t)(uintptr_t)m178_actors[a->eax] : 0;
    if (va == 0x453450u)
        return (int32_t)(uintptr_t)m178_live_ptrs[a->eax];
    if (va == 0x472714u || va == 0x47271Cu)
        return (int32_t)(uintptr_t)m178_player;
    if (va == 0x4843A8u)
        return (int32_t)(uintptr_t)(m178_navs + (size_t)a->eax * 24u);
    if (va == 0x4843D4u)
        return (int32_t)(uintptr_t)m178_world;
    if (va == 0x485B98u) {
        int32_t idx = (int32_t)(((uintptr_t)a->eax - (uintptr_t)m178_navs) / 0x14u);
        (void)idx;
        return m178_trig_match_mask ? ((m178_trig_match_mask >>= 1) & 1) : 0;
    }
    if (va == 0x4860C4u) {
        if (a->edx)
            *(int32_t *)(uintptr_t)a->edx = m178_find_is_pl;
        return m178_find_ret;
    }
    if (va == 0x4C65D9u) {
        if (m178_rand_pos < m178_rand_len)
            return m178_rand_seq[m178_rand_pos++];
        return 0;
    }
    if (va == 0x4C68B8u)
        return m178_dist_ret;
    if (va == 0x4CC53Cu)
        return m178_dt_ms;
    if (va == 0x4CCB58u)
        return 0x7000 + a->eax;
    if (va == 0x454A34u)
        return (m178_v04_alive[a->eax] && m178_dist_ret <= a->ebx) ? 1 : 0;
    if (va == 0x4335E4u) {
        int32_t *out = (int32_t *)(uintptr_t)a->ecx;
        out[0] = a->edx * 10;
        out[1] = a->edx * 20;
        out[2] = 0;
        return a->ecx;
    }
    if (va == 0x4824B0u) {
        ow_actor_bind_node((uint8_t *)(uintptr_t)a->eax, (void *)(uintptr_t)a->edx);
        return 0;
    }
    if (va == 0x4824F8u) {
        ow_actor_set_pos((uint8_t *)(uintptr_t)a->eax, (const int32_t *)(uintptr_t)a->edx);
        return 0;
    }
    if (va == 0x48250Cu) {
        ow_actor_set_angles((uint8_t *)(uintptr_t)a->eax, (const int16_t *)(uintptr_t)a->edx);
        return 0;
    }
    return 0;
}

static const ow_units_ops m178_ops = {
    m178_call_regs, m178_vcall04, m178_vcall08, m178_vcall14, m178_vcall28
};

static void mission178_cases(void)
{
    static const int32_t tab6[18] = {
        0, 0, -1, 0, 1, 0, 0, -1, -1, -1, 1, -1, 0, -2, -1, -2, 1, -2
    };
    static const int32_t tab7[18] = {
        0, 0, 1, 0, 0, -1, -1, 0, 0, 1, 1, -1, -1, -1, -1, 1, 1, 1
    };
    ow_units_globals ug;
    int i;

    memset(m178_squads, 0, sizeof m178_squads);
    memset(m178_live_buf, 0, sizeof m178_live_buf);
    memset(m178_vis_buf, 0, sizeof m178_vis_buf);
    memset(m178_navs, 0, sizeof m178_navs);
    memset(m178_player, 0, sizeof m178_player);
    memset(m178_world, 0, sizeof m178_world);
    for (i = 0; i < 24; i++) {
        m178_live_ptrs[i] = m178_live_buf[i];
        m178_v04_alive[i] = 1u;
    }
    for (i = 0; i < 48; i++) {
        m178_vis_ptrs[i] = m178_vis_buf[i];
        m178_vis_own[i] = 0xFFu;
    }
    ug.unit_count_530010 = &m178_unit_cnt;
    ug.squads_530014 = m178_squads;
    ug.vis_nodes_533a14 = m178_vis_ptrs;
    ug.vis_owners_533ad4 = m178_vis_own;

    /* 1. Simple accessors & actor setters */
    m178_unit_cnt = 7;
    m178_actor_cnt = 5;
    expect_i("u178 unit_count_get", ow_unit_count_get(&m178_unit_cnt), 7);
    expect_i("u178 actor_list_count", ow_actor_list_count(&m178_actor_cnt), 5);
    expect_i("u178 actor_list_base",
             ow_actor_list_base(m178_actors) == (void *)m178_actors, 1);
    expect_i("u178 nav_point_get",
             ow_nav_point_get(3, m178_navs) == (void *)(m178_navs + 72), 1);
    {
        uint8_t act[0x40];
        int32_t pos[3];
        int16_t ang[3];
        memset(act, 0, sizeof act);
        pos[0] = 11; pos[1] = -22; pos[2] = 33;
        ang[0] = 100; ang[1] = -200; ang[2] = 300;
        ow_actor_bind_node(act, m178_vis_buf[0]);
        ow_actor_set_pos(act, pos);
        ow_actor_set_angles(act, ang);
        expect_i("u178 actor bind+pos+ang",
                 act[8] == 1u && m172_t_rd32(act, 4u) == (uint32_t)(uintptr_t)m178_vis_buf[0]
                 && (int32_t)m172_t_rd32(act, 0x24u) == 11
                 && (int32_t)m172_t_rd32(act, 0x28u) == -22
                 && (int32_t)m172_t_rd32(act, 0x2Cu) == 33
                 && (int16_t)m172_t_rd16(act, 0x30u) == 100
                 && (int16_t)m172_t_rd16(act, 0x32u) == -200
                 && (int16_t)m172_t_rd16(act, 0x34u) == 300, 1);
    }

    /* 2. live_unit_attach_visual & live_unit_arrived */
    m178_reset_log();
    expect_i("u178 attach ret",
             ow_live_unit_attach_visual(2, m178_vis_buf[1], m178_live_ptrs, &m178_ops), 1);
    expect_i("u178 attach side-effects",
             m178_live_buf[2][0x10] == 1u && m178_live_buf[2][8] == 1u
             && m172_t_rd32(m178_vis_buf[1], 0x15Cu) == 3u, 1);
    {
        int32_t navp[3];
        navp[0] = 10; navp[1] = 20; navp[2] = 30;
        m178_live_cnt = 4;
        m178_live_buf[4][0x46] = 0u;
        m178_v04_alive[4] = 1u;
        m178_dist_ret = 500;
        expect_i("u178 arrived oob neg",
                 ow_live_unit_arrived(-1, navp, 100, &m178_live_cnt, m178_live_ptrs, &m178_ops), 0);
        expect_i("u178 arrived oob hi",
                 ow_live_unit_arrived(5, navp, 100, &m178_live_cnt, m178_live_ptrs, &m178_ops), 0);
        expect_i("u178 arrived far",
                 ow_live_unit_arrived(4, navp, 100, &m178_live_cnt, m178_live_ptrs, &m178_ops), 0);
        expect_i("u178 arrived far flag", m178_live_buf[4][0x46], 0);
        m178_dist_ret = 100;
        expect_i("u178 arrived exact eq",
                 ow_live_unit_arrived(4, navp, 100, &m178_live_cnt, m178_live_ptrs, &m178_ops), 1);
        expect_i("u178 arrived latched", m178_live_buf[4][0x46], 1);
        m178_reset_log();
        m178_dist_ret = 99999;
        expect_i("u178 arrived cached",
                 ow_live_unit_arrived(4, navp, 10, &m178_live_cnt, m178_live_ptrs, &m178_ops), 1);
        expect_i("u178 arrived cached no dist", m178_n, 0);
        m178_v04_alive[4] = 0u;
        expect_i("u178 arrived dead",
                 ow_live_unit_arrived(4, navp, 100, &m178_live_cnt, m178_live_ptrs, &m178_ops), 0);
        m178_v04_alive[4] = 1u;
    }

    /* 3. formation_offset_local (all 8 cases + rank 0 + default) & world */
    {
        int32_t out[3], mat[9];
        memset(mat, 0, sizeof mat);
        ow_formation_offset_local(3, 0, 100, out, tab6, tab7);
        expect_i("u178 form rank0", out[0] == 0 && out[1] == 0 && out[2] == 0, 1);
        ow_formation_offset_local(0, 2, 100, out, tab6, tab7);
        expect_i("u178 form0", out[0] == -200 && out[1] == 0, 1);
        ow_formation_offset_local(1, 2, 100, out, tab6, tab7);
        expect_i("u178 form1", out[0] == 200 && out[1] == 0, 1);
        ow_formation_offset_local(2, 2, 100, out, tab6, tab7);
        expect_i("u178 form2", out[0] == 0 && out[1] == -200, 1);
        ow_formation_offset_local(3, 2, 100, out, tab6, tab7);
        expect_i("u178 form3", out[0] == -200 && out[1] == -200, 1);
        ow_formation_offset_local(4, 2, 100, out, tab6, tab7);
        expect_i("u178 form4", out[0] == 200 && out[1] == -200, 1);
        ow_formation_offset_local(5, 3, 100, out, tab6, tab7);
        expect_i("u178 form5 odd", out[0] == 200 && out[1] == -200, 1);
        ow_formation_offset_local(5, 4, 100, out, tab6, tab7);
        expect_i("u178 form5 even", out[0] == -200 && out[1] == -200, 1);
        ow_formation_offset_local(6, 4, 100, out, tab6, tab7);
        expect_i("u178 form6 tab", out[0] == -100 && out[1] == -100, 1);
        ow_formation_offset_local(7, 5, 100, out, tab6, tab7);
        expect_i("u178 form7 tab", out[0] == 100 && out[1] == -100, 1);
        ow_formation_offset_local(9, 2, 100, out, tab6, tab7);
        expect_i("u178 form default", out[0] == 0 && out[1] == 0 && out[2] == 0, 1);
        m178_reset_log();
        expect_i("u178 form world ret",
                 ow_formation_offset_world(2, 1, 0x100, out, mat, &m178_ops) == out, 1);
        expect_i("u178 form world calls",
                 m178_n == 2 && m178_va[0] == 0x4334B0u && m178_va[1] == 0x4C6684u
                 && m178_a[1] == (int32_t)(uintptr_t)mat, 1);
    }

    /* 4. trigger_event_fire & mission_unit_find */
    {
        uint32_t tcnt = 2u, acnt = 2u;
        uint8_t trigs[2 * 0x14], acts[2 * 0x18], ev[0x14];
        ow_trigger_fire_globals tfg;
        int16_t pl_id = 42;
        int32_t is_pl = 9;
        memset(trigs, 0, sizeof trigs);
        memset(acts, 0, sizeof acts);
        memset(ev, 0, sizeof ev);
        trigs[0] = 1u;
        trigs[0x14] = 5u; /* oneshot kind 5 */
        m172_t_wr32(acts, 0u, 1u); /* action 0 belongs to trigger 1 */
        m172_t_wr32(acts + 0x18, 0u, 0u); /* action 1 belongs to trigger 0 */
        tfg.trig_count_a026ec = &tcnt;
        tfg.trigs_a026f0 = trigs;
        tfg.act_count_a02ad8 = &acnt;
        tfg.acts_a02adc = acts;
        m178_reset_log();
        m178_trig_match_mask = 0x4; /* bit1=0 (trig0 miss), bit2=1 (trig1 hit) */
        ow_trigger_event_fire(ev, &tfg, &m178_ops);
        expect_i("u178 trigger fire + kind5 oneshot",
                 m178_count_va(0x485B98u) == 2 && m178_count_va(0x484F30u) == 1
                 && m178_count_va(0x41427Cu) == 1
                 && m172_t_rd32(trigs, 0x10u) == 0u
                 && m172_t_rd32(trigs + 0x14, 0x10u) == 1u, 1);

        m178_unit_cnt = 2;
        m178_squads[0x20] = 11u;
        m178_squads[0xE8 + 0x20] = 42u;
        expect_i("u178 find player match",
                 ow_mission_unit_find(42, &is_pl, &pl_id, &m178_ops), 1);
        expect_i("u178 find is_pl=1", is_pl, 1);
        expect_i("u178 find miss",
                 ow_mission_unit_find(99, &is_pl, &pl_id, &m178_ops), -1);
        expect_i("u178 find is_pl=0", is_pl, 0);
    }

    /* 5. squad_abstract_move (flying vs ground) */
    {
        uint8_t *s = m178_squads;
        int32_t dst[3];
        memset(s, 0, 0xE8);
        m172_t_wr32(s, 0x34u, 0x1394u); /* flying */
        dst[0] = 1000; dst[1] = 0; dst[2] = 0;
        ow_squad_abstract_move(s, dst, 2);
        expect_i("u178 move flying dt<<7", (int32_t)m172_t_rd32(s, 0x48u), 256);
        m172_t_wr32(s, 0x34u, 0x9999u); /* ground */
        m172_t_wr32(s, 0x48u, 0u);
        ow_squad_abstract_move(s, dst, 2);
        expect_i("u178 move ground (dt<<5)/2", (int32_t)m172_t_rd32(s, 0x48u), 32);
    }

    /* 6. squad_abstract_combat (rand order, vcall08 NULL dir, 0x3E80 cutoff, both-mat skip) */
    {
        uint8_t *s0 = m178_squads;
        uint8_t *s1 = m178_squads + 0xE8;
        memset(s0, 0, 2 * 0xE8);
        memset(m178_live_buf[0], 0, 0x180);
        m178_actors[0] = m178_live_buf[0];
        m178_actor_cnt = 1;
        m172_t_wr32(m178_live_buf[0], 0u, 2u);
        m172_t_wr32(m178_live_buf[0], 0x14Cu, 1u);
        s0[0x3B] = 2u; s0[0xDA] = 1u; s0[0x3F] = 1u;
        m172_t_wr16(s0, 0xDCu, 0u);
        s1[0x3F] = 1u; /* both materialized -> skip */
        m178_reset_log();
        ow_squad_abstract_combat(s0, &ug, &m178_ops);
        expect_i("u178 combat both mat skip", m178_v08_n, 0);

        s1[0x3F] = 0u;
        m172_t_wr32(s1, 0x48u, 0x3E81u); /* > 0x3E80 -> skip */
        ow_squad_abstract_combat(s0, &ug, &m178_ops);
        expect_i("u178 combat dist skip", m178_v08_n, 0);

        m172_t_wr32(s1, 0x48u, 0x3E80u); /* exact boundary -> hit */
        m178_reset_log();
        m178_rand_seq[0] = 8;  /* member 0: &7 == 0 -> hit */
        m178_rand_seq[1] = 6;  /* hit_type = 6 & 3 = 2 */
        m178_rand_seq[2] = 13; /* dmg = (13 % 5) + 1 = 4 */
        m178_rand_seq[3] = 3;  /* member 1: &7 != 0 -> miss */
        m178_rand_seq[4] = 0x110; /* cooldown = 0x10 + 0xB4 = 0xC4 */
        m178_rand_len = 5;
        ow_squad_abstract_combat(s0, &ug, &m178_ops);
        expect_i("u178 combat roll+vcall08+cd",
                 m178_v08_n == 1 && m178_v08_dmg[0] == 4 && m178_v08_ht[0] == 2
                 && m178_v08_dir[0] == NULL && m172_t_rd32(s0, 0xE4u) == 0xC4u, 1);
    }

    /* 7. squad_materialize (slot alloc, vcall14, ret 4, slot exhaustion) */
    {
        uint8_t *s0 = m178_squads;
        memset(s0, 0, 0xE8);
        for (i = 0; i < 48; i++) m178_vis_own[i] = 0xFFu;
        s0[0x30] = 3u; /* squad_idx */
        s0[0x38] = 5u; /* selector row */
        s0[0x39] = 2u; /* count */
        m172_t_wr16(s0, 0x3Cu, 10u); /* first live idx */
        s0[0x3E] = 4u; /* formation type */
        s0[0x44] = 2u; /* side */
        m172_t_wr32(s0, 0x48u, 100u);
        m172_t_wr32(s0, 0x98u, 7u);
        m178_v04_alive[10] = 1u;
        m178_v04_alive[11] = 0u;
        m178_reset_log();
        ow_squad_materialize(0, &ug, &m178_ops);
        expect_i("u178 materialize full",
                 s0[0x3F] == 1u && m172_t_rd16(s0, 0x42u) == 0x5Au
                 && m178_vis_own[0] == 10u && m178_vis_own[1] == 11u
                 && m172_t_rd32(m178_vis_buf[0], 0x10u) == 1u
                 && m172_t_rd32(m178_vis_buf[1], 0x10u) == 0u
                 && m172_t_rd32(m178_live_buf[10], 0x18u) == 2u
                 && m178_live_buf[10][0x16B] == 7u
                 && m178_v14_n == 1 && m178_v14_sq[0] == 3 && m178_v14_rk[0] == 0, 1);

        /* Slot exhaustion: returns early without setting +0x3F or +0x42 */
        s0[0x3F] = 0u; m172_t_wr16(s0, 0x42u, 0u);
        for (i = 0; i < 48; i++) m178_vis_own[i] = 1u;
        ow_squad_materialize(0, &ug, &m178_ops);
        expect_i("u178 materialize exhausted",
                 s0[0x3F] == 0u && m172_t_rd16(s0, 0x42u) == 0u, 1);
        for (i = 0; i < 48; i++) m178_vis_own[i] = 0xFFu;
        m178_v04_alive[11] = 1u;
    }

    /* 8. units_lod_materialize (top-9 cutoff, hysteresis, inactive penalty) */
    {
        int32_t focus[3];
        focus[0] = 0; focus[1] = 0; focus[2] = 0;
        memset(m178_squads, 0, sizeof m178_squads);
        m178_unit_cnt = 11;
        for (i = 0; i < 11; i++) {
            uint8_t *s = m178_squads + (size_t)i * 0xE8u;
            s[0x39] = 1u; s[0x3B] = 1u; s[0x40] = 1u;
            m172_t_wr16(s, 0x3Cu, (uint16_t)i);
            m172_t_wr32(s, 0x48u, (uint32_t)((i + 1) * 1000));
        }
        /* Squad 10 far (11000) and materialized -> evicted outside top 9 */
        m178_squads[10 * 0xE8 + 0x3F] = 1u;
        /* Squad 0 closest (1000) but inactive -> penalized >= 0x2000000 -> bumped out */
        m178_squads[0x40] = 0u;
        /* Squad 9 materialized with cooldown>0 -> score 10000>>2 = 2500 -> stays in top 9 */
        m178_squads[9 * 0xE8 + 0x3F] = 1u;
        m172_t_wr16(m178_squads + 9 * 0xE8, 0x42u, 20u);
        m178_reset_log();
        ow_units_lod_materialize(focus, 1, 5, &ug, &m178_ops);
        expect_i("u178 lod top9+hyst+pen",
                 m178_squads[10 * 0xE8 + 0x3F] == 0u
                 && m178_squads[9 * 0xE8 + 0x3F] == 1u
                 && m172_t_rd16(m178_squads + 9 * 0xE8, 0x42u) == 15u
                 && m178_count_va(0x453490u) == 1
                 && m178_count_va(0x41230Cu) == 8, 1);
    }

    /* 9. squad_acquire_target (hysteresis +0x14, order-3 +0xC8, int16 cmp) */
    {
        uint8_t *s0 = m178_squads;
        uint8_t *s1 = m178_squads + 0xE8;
        memset(s0, 0, 2 * 0xE8);
        memset(m178_live_buf[0], 0, 0x180);
        memset(m178_live_buf[1], 0, 0x180);
        m178_actors[0] = m178_live_buf[0];
        m178_actors[1] = m178_live_buf[1];
        m178_actor_cnt = 2;
        s0[0x44] = 1u; /* side 1 */
        s0[0xA7] = 0u;
        s0[0xAC] = 3u; /* order 3 target bonus */
        s0[0xAF] = 77u; /* target mis id */
        s0[0xDA] = 1u; m172_t_wr16(s0, 0xDCu, 0u); /* current target = 0 */
        s1[0x20] = 77u;
        m172_t_wr32(m178_live_buf[0], 0x18u, 2u);
        m172_t_wr16(m178_live_buf[0], 0x12u, 100u);
        m172_t_wr32(m178_live_buf[0], 0x24u, 320u); /* dist32=10 -> 100-10+20 = 110 */
        m172_t_wr32(m178_live_buf[1], 0u, 2u);
        m172_t_wr32(m178_live_buf[1], 0x18u, 2u);
        m172_t_wr16(m178_live_buf[1], 0x12u, 100u);
        m172_t_wr32(m178_live_buf[1], 0x24u, 3200u); /* dist32=100 -> 100-100+200 = 200 */
        m172_t_wr32(m178_live_buf[1], 0x14Cu, 1u);
        ow_squad_acquire_target(s0, &ug, &m178_ops);
        expect_i("u178 acquire order3 bonus",
                 s0[0xDA] == 1u && m172_t_rd16(s0, 0xDCu) == 1u
                 && m172_t_rd16(s0, 0xDEu) == 200u && s0[0xA4] == 1u, 1);
        /* Remove order-3 bonus -> hysteresis keeps actor 0 */
        s0[0xAC] = 0u; m172_t_wr16(s0, 0xDCu, 0u);
        ow_squad_acquire_target(s0, &ug, &m178_ops);
        expect_i("u178 acquire hyst +0x14",
                 m172_t_rd16(s0, 0xDCu) == 0u && m172_t_rd16(s0, 0xDEu) == 110u, 1);
    }

    /* 10. squad_waypoint_tick, squad_unmaterialized_order_tick & units_update_tick */
    {
        uint8_t *s0 = m178_squads;
        int32_t focus[3];
        focus[0] = 0; focus[1] = 0; focus[2] = 0;
        memset(s0, 0, 0xE8);
        s0[0x20] = 5u; s0[0x39] = 1u; s0[0x3B] = 1u; s0[0x3F] = 1u; s0[0x40] = 1u;
        m172_t_wr16(s0, 0x3Cu, 0u);
        s0[0xAE] = 1u; /* 1 waypoint -> triggers wrap */
        s0[0xAF] = 2u; /* nav 2 */
        m172_t_wr32(m178_navs + 48, 0x0Cu, 100u);
        m178_dist_ret = 50;
        m178_reset_log();
        ow_squad_waypoint_tick(s0, &m178_ops);
        expect_i("u178 waypoint wrap+double reset",
                 m172_t_rd32(s0, 0x98u) == 0u && m178_count_va(0x485E2Cu) == 1
                 && m178_count_va(0x453450u) == 4 && m178_live_buf[0][0x169] == 1u, 1);

        /* unmaterialized order 3 (player) + order 7 */
        s0[0xAC] = 3u; s0[0xAD] = 0u; s0[0xDA] = 1u;
        m178_find_is_pl = 1; m178_find_ret = 0;
        m178_reset_log();
        ow_squad_unmaterialized_order_tick(s0, 4, &ug, &m178_ops);
        expect_i("u178 unmat order3 player",
                 m178_count_va(0x472714u) == 1 && m178_count_va(0x4124DCu) == 1
                 && m178_count_va(0x4119C4u) == 1, 1);
        s0[0xAC] = 7u; s0[0x3F] = 1u; s0[0x40] = 1u; s0[0x30] = 0u;
        ow_squad_unmaterialized_order_tick(s0, 4, &ug, &m178_ops);
        expect_i("u178 unmat order7 demat", s0[0x3F] == 0u && s0[0x40] == 0u, 1);

        /* units_update_tick end-to-end */
        m178_unit_cnt = 1;
        s0[0x3F] = 1u; s0[0x40] = 1u; s0[0x39] = 1u; s0[0x3B] = 1u;
        s0[0xAC] = 1u; s0[0xA5] = 1u;
        m172_t_wr16(s0, 0xE0u, 0u);
        m178_live_buf[0][0x10] = 1u;
        m172_t_wr32(m178_live_buf[0], 0x24u, 777u);
        m172_t_wr32(m178_player, 0x24u, 888u);
        m178_world[0x30BC] = 9u;
        m178_dt_ms = 3;
        m178_reset_log();
        ow_units_update_tick(focus, 1, &ug, &m178_ops);
        expect_i("u178 update tick",
                 m178_count_va(0x412760u) == 1 && m178_count_va(0x413FE0u) == 1
                 && m178_v28_n == 1 && m178_v28_dt[0] == 3
                 && m172_t_rd32(s0, 0x54u) == 777u
                 && m172_t_rd32(s0, 0x48u) == 888u
                 && s0[0xAC] == 9u && m178_count_va(0x411808u) == 1, 1);
    }
}

/* Batch 179: 0x4A9888 Projectile & Env Pool Tick (29 hooks). */
static uint32_t m179_vas[128];
static int32_t m179_a0[128], m179_a1[128], m179_a2[128], m179_a3[128];
static int32_t m179_st0[128], m179_st1[128], m179_st2[128];
static int m179_n;
static float m179_dt_sec;
static int32_t m179_rand_seq[16], m179_rand_i;
static int32_t m179_dist_ret, m179_atan_ret, m179_ray_hit_ret;
static int32_t m179_collide_ret, m179_net_active, m179_net_mode, m179_local_id;
static int32_t m179_seg_hit_ret, m179_world_ray_hit_ret, m179_world_ray_oid, m179_world_ray_sid;
static int32_t m179_terr_ret, m179_vox_ret;
static int32_t m179_view_off[3];
static uint8_t m179_world[0x3C00];
static uint8_t m179_ray_res[0x40];
static uint8_t m179_hray_res[0x40];
static uint8_t m179_part_ret[0x40];
static uint8_t m179_cnode[0x170];
static uint8_t m179_rhead[0x170];
static uint8_t m179_actors_buf[4][0x80];
static uint8_t *m179_actor_ptrs[4];
static int32_t m179_actor_cnt;
static uint8_t m179_ground_ret[0x20];
static int32_t m179_hcol_set_hit;
static int m179_v04_ret, m179_v08_n, m179_v0C_n;
static int32_t m179_v08_dmg, m179_v08_ht, m179_v0C_own, m179_v0C_type;

static void m179_reset(void)
{
    m179_n = 0;
    m179_dt_sec = 0.5f;
    m179_rand_i = 0;
    m179_dist_ret = 100;
    m179_atan_ret = 0x200;
    m179_ray_hit_ret = 0;
    m179_collide_ret = 0;
    m179_net_active = 0;
    m179_net_mode = 0;
    m179_local_id = 0;
    m179_seg_hit_ret = -1;
    m179_world_ray_hit_ret = 0;
    m179_world_ray_oid = 0;
    m179_world_ray_sid = 0;
    m179_terr_ret = 0;
    m179_vox_ret = 0;
    m179_hcol_set_hit = 0;
    m179_v04_ret = 1;
    m179_v08_n = 0;
    m179_v0C_n = 0;
    memset(m179_ray_res, 0, sizeof m179_ray_res);
    memset(m179_hray_res, 0, sizeof m179_hray_res);
    memset(m179_part_ret, 0, sizeof m179_part_ret);
    memset(m179_ground_ret, 0, sizeof m179_ground_ret);
}

static int m179_count_va(uint32_t va)
{
    int i, c = 0;
    for (i = 0; i < m179_n; i++)
        if (m179_vas[i] == va)
            c++;
    return c;
}

static float m179_get_dt(void) { return m179_dt_sec; }
static uint8_t m179_v04(void *a) { (void)a; return (uint8_t)m179_v04_ret; }
static void m179_v08(void *a, int32_t a1, int32_t dmg, int32_t ht, void *dir)
{
    (void)a; (void)a1; (void)dir;
    m179_v08_n++;
    m179_v08_dmg = dmg;
    m179_v08_ht = ht;
}
static void m179_v0C(void *a, int32_t own, int32_t pt)
{
    (void)a;
    m179_v0C_n++;
    m179_v0C_own = own;
    m179_v0C_type = pt;
}

static int32_t m179_call_regs(uint32_t va, ow_cb_args *a)
{
    if (m179_n < 128) {
        m179_vas[m179_n] = va;
        m179_a0[m179_n] = a->eax;
        m179_a1[m179_n] = a->edx;
        m179_a2[m179_n] = a->ebx;
        m179_a3[m179_n] = a->ecx;
        m179_st0[m179_n] = a->stack[0];
        m179_st1[m179_n] = a->stack[1];
        m179_st2[m179_n] = a->stack[2];
        m179_n++;
    }
    switch (va) {
    case 0x4C65D9u:
        return m179_rand_seq[m179_rand_i++ & 15];
    case 0x4C68B8u:
        return m179_dist_ret;
    case 0x4C52BCu:
        return m179_atan_ret;
    case 0x4C5DB0u:
        return 0;
    case 0x4C6684u:
    case 0x4C6610u: {
        const int32_t *v = (const int32_t *)(uintptr_t)(uint32_t)a->edx;
        int32_t *out = (int32_t *)(uintptr_t)(uint32_t)a->ebx;
        out[0] = v[0]; out[1] = v[1]; out[2] = v[2];
        return 0;
    }
    case 0x4C676Cu: {
        const int16_t *v = (const int16_t *)(uintptr_t)(uint32_t)a->edx;
        int32_t *out = (int32_t *)(uintptr_t)(uint32_t)a->ebx;
        out[0] = v[0]; out[1] = v[1]; out[2] = v[2];
        return 0;
    }
    case 0x4E1D00u:
        return (int32_t)(uintptr_t)m179_view_off;
    case 0x4843D4u:
        return (int32_t)(uintptr_t)m179_world;
    case 0x4B2920u:
        return ow_proj_loop_sound_id((uint32_t)a->edx);
    case 0x4A8D28u:
        return m179_collide_ret;
    case 0x436754u:
        return (int32_t)(uintptr_t)m179_actor_ptrs;
    case 0x436738u:
        return m179_actor_cnt;
    case 0x455578u:
        return m179_net_active;
    case 0x4556F8u:
        return m179_net_mode;
    case 0x4555F0u:
        return m179_local_id;
    case 0x477AA0u:
        return m179_seg_hit_ret;
    case 0x438070u:
        return (int32_t)(uintptr_t)m179_ground_ret;
    case 0x437F04u:
        return (int32_t)(uintptr_t)m179_ground_ret;
    case 0x4A8C4Cu:
        if (a->edx != 0)
            *(int32_t *)(uintptr_t)(uint32_t)a->edx = m179_world_ray_oid;
        if (a->ebx != 0)
            *(int32_t *)(uintptr_t)(uint32_t)a->ebx = m179_world_ray_sid;
        return m179_world_ray_hit_ret;
    case 0x4EBFB4u:
    case 0x4EBFECu:
        return m179_terr_ret;
    case 0x4CC834u:
        return (int32_t)(uintptr_t)m179_cnode;
    case 0x4CC82Cu:
        return (int32_t)(uintptr_t)m179_rhead;
    case 0x4DFB18u:
        return m179_vox_ret;
    case 0x4E82E4u:
        if (m179_hcol_set_hit) {
            uint8_t *h = (uint8_t *)(uintptr_t)(uint32_t)a->ebx;
            m172_t_wr32(h, 0x04u, 1u);
            m172_t_wr16(h, 0x20u, 77u);
            m172_t_wr16(h, 0x22u, 88u);
        }
        return 0;
    case 0x4EAFF0u:
        if (m179_hcol_set_hit) {
            uint8_t *h = (uint8_t *)(uintptr_t)(uint32_t)a->edx;
            m172_t_wr32(h, 0x04u, 1u);
            m172_t_wr32(h, 0x08u, 0u);
            m172_t_wr32(h, 0x0Cu, 0u);
            m172_t_wr32(h, 0x10u, (uint32_t)-4096);
            m172_t_wr32(h, 0x14u, 0x100u);
            m172_t_wr32(h, 0x18u, (uint32_t)(uintptr_t)m179_cnode);
        } else {
            uint8_t *h = (uint8_t *)(uintptr_t)(uint32_t)a->edx;
            m172_t_wr32(h, 0x04u, 0u);
        }
        return 0;
    case 0x431734u: {
        int32_t *out = (int32_t *)(uintptr_t)(uint32_t)a->eax;
        ow_collide_push_vec(out, (const uint8_t *)(uintptr_t)(uint32_t)a->edx,
                            (int16_t)a->ebx);
        return 0;
    }
    case 0x4C5140u:
        ow_vec3_normalize_q12((const int32_t *)(uintptr_t)(uint32_t)a->eax,
                              (int32_t *)(uintptr_t)(uint32_t)a->edx);
        return 0;
    case 0x4C8F38u:
        return (int32_t)(uintptr_t)m179_ray_res;
    case 0x4C8FD0u:
        return (int32_t)(uintptr_t)m179_hray_res;
    case 0x431EC8u:
        return (int32_t)(uintptr_t)m179_part_ret;
    case 0x431E54u:
        return (int32_t)(uintptr_t)m179_part_ret;
    case 0x4E7020u:
        return 0x12345678;
    default:
        return 0;
    }
}

static const ow_proj_ops m179_ops = {
    m179_call_regs, m179_get_dt, m179_v04, m179_v08, m179_v0C
};

static uint8_t m179_projs[90 * 0x44];
static void *m179_lights[90];
static uint8_t m179_homing[24 * 0x3C];
static uint8_t m179_trails[24 * 0x7C];
static uint8_t m179_ball[48 * 0x14];
static uint8_t m179_swarm[20 * 0x20];
static uint8_t m179_lt[3 * 0xEC];
static uint8_t m179_ray_f85424[0x30];
static uint8_t m179_beam[0x20];
static uint8_t m179_snd_req[0x100];
static uint32_t m179_snd_obj;
static uint8_t m179_burns[16 * 0x20];
static int32_t m179_destr_cnt;
static uint8_t m179_destr[4 * 0x2C];
static void *m179_wptr;
static uint8_t m179_ground[0x148];
static uint8_t m179_voxel[0x30];
static int32_t m179_col_mode;
static void *m179_col_mat;
static uint8_t m179_col_blk[0x248];
static uint8_t m179_vox_shift;

static void m179_fill_g(ow_proj_globals *g)
{
    g->projs_f85454 = m179_projs;
    g->lights_f87484 = m179_lights;
    g->homing_f87e0c = m179_homing;
    g->trails_f8846c = m179_trails;
    g->ballistic_f8900c = m179_ball;
    g->swarm_f8969c = m179_swarm;
    g->lightning_f8991c = m179_lt;
    g->ray_hit_f85424 = m179_ray_f85424;
    g->beam_f8c008 = m179_beam;
    g->snd_req_fa265c = m179_snd_req;
    g->sound_obj_a045a4 = &m179_snd_obj;
    g->burns_64a60c = m179_burns;
    g->destr_count_64791c = &m179_destr_cnt;
    g->destr_647920 = m179_destr;
    g->world_656b48 = &m179_wptr;
    g->ground_657258 = m179_ground;
    g->voxel_12d6c44 = m179_voxel;
    g->col_mode_1353054 = &m179_col_mode;
    g->col_mat_1353058 = &m179_col_mat;
    g->col_block_1353698 = m179_col_blk;
    g->voxel_shift_52d2b8 = &m179_vox_shift;
}

static void mission179_cases(void)
{
    ow_proj_globals g;
    m179_fill_g(&g);
    m179_snd_obj = 0x55550000u;
    m179_vox_shift = 3u;

    /* 1. proj_loop_sound_id (0x4B2920) & slot frees (0x45161C/451760/48FEE0) */
    {
        uint8_t proj[0x44], m[0x24];
        expect_i("p179 snd lut 0/0xE/0x23/0x29/0x2A",
                 ow_proj_loop_sound_id(0u) == 0x41
                 && ow_proj_loop_sound_id(0x0Eu) == -1
                 && ow_proj_loop_sound_id(0x23u) == 0x97
                 && ow_proj_loop_sound_id(0x29u) == 0x37
                 && ow_proj_loop_sound_id(0x2Au) == -1, 1);
        memset(proj, 0, sizeof proj);
        memset(m, 0xFF, sizeof m);
        m172_t_wr32(proj, 0x28u, (uint32_t)(uintptr_t)m);
        ow_ballistic_slot_free(proj);
        expect_i("p179 ball free", m[0] == 0u && m[4] == 0xFFu, 1);
        m[0] = 1u;
        ow_homing_slot_free(proj);
        expect_i("p179 homing free", m[0] == 0u && m172_t_rd32(m, 4u) == 0u, 1);
        ow_swarm_slot_free(proj);
        expect_i("p179 swarm free", m[0x1E] == 0u, 1);
    }

    /* 2. proj_linear_step (0x41E59C) & proj_free (0x4A8B58) */
    {
        uint8_t proj[0x44], mov[0x20], vis[0x10], sub[0x14], trl[8];
        float f;
        memset(proj, 0, sizeof proj);
        memset(mov, 0, sizeof mov);
        m172_t_wr32(proj, 0u, 100u); m172_t_wr32(proj, 4u, 200u); m172_t_wr32(proj, 8u, 300u);
        m172_t_wr32(proj, 0x28u, (uint32_t)(uintptr_t)mov);
        f = 40.0f; memcpy(mov + 4, &f, 4);
        f = -20.0f; memcpy(mov + 8, &f, 4);
        f = 100.0f; memcpy(mov + 12, &f, 4);
        mov[0x14] = 1u;
        ow_proj_linear_step(proj, 0.5f, 40);
        memcpy(&f, mov + 12, 4);
        expect_i("p179 linear step grav",
                 m172_t_rd32(proj, 0x0Cu) == 100u
                 && m172_t_rd32(proj, 0u) == 120u
                 && m172_t_rd32(proj, 4u) == 190u
                 && m172_t_rd32(proj, 8u) == 340u && f == 80.0f, 1);

        memset(vis, 0xAA, sizeof vis); memset(sub, 0xAA, sizeof sub); memset(trl, 0xAA, sizeof trl);
        m172_t_wr32(vis, 4u, (uint32_t)(uintptr_t)sub);
        m172_t_wr32(proj, 0x20u, (uint32_t)(uintptr_t)vis);
        m172_t_wr32(proj, 0x24u, (uint32_t)(uintptr_t)trl);
        m172_t_wr32(proj, 0x2Cu, 0x18u);
        m172_t_wr16(proj, 0x30u, 10u);
        proj[0x40] = 1u; proj[0x41] = 2u; proj[0x42] = 2u; proj[0x43] = 3u;
        m179_reset();
        ow_proj_free(proj, &g, &m179_ops);
        expect_i("p179 proj_free",
                 m172_t_rd16(proj, 0x30u) == 0u && proj[0x40] == 0u
                 && vis[0] == 0u && m172_t_rd32(sub, 0x0Cu) == 0u
                 && trl[0] == 2u && proj[0x41] == 0u && proj[0x42] == 0u && proj[0x43] == 0u
                 && m179_count_va(0x4AE940u) == 1 && m179_count_va(0x45161Cu) == 1, 1);
    }

    /* 3. trail_ribbon_tick (0x416F0C), homing_steer_angles (0x451770), homing_mover_tick (0x451A80) */
    {
        uint8_t tr[0x7C], src_p[12], hm[0x3C], hpos[12], htgt[12], hvis[0xF0];
        memset(tr, 0, sizeof tr);
        tr[0] = 1u; tr[1] = 2u; tr[2] = 4u; tr[3] = 8u; tr[0x70] = 5u;
        m172_t_wr16(tr, 0x72u, 9u); m172_t_wr16(tr, 0x74u, 5u);
        m172_t_wr32(src_p, 0u, 11u); m172_t_wr32(src_p, 4u, 22u); m172_t_wr32(src_p, 8u, 33u);
        m172_t_wr32(tr, 0x78u, (uint32_t)(uintptr_t)src_p);
        ow_trail_ribbon_tick(tr, 1, 4);
        expect_i("p179 trail wrap+drift",
                 m172_t_rd16(tr, 0x72u) == 0u && tr[1] == 3u && tr[3] == 0u
                 && m172_t_rd32(tr, 4u) == 11u && m172_t_rd32(tr, 0x0Cu) == 33u
                 && m172_t_rd32(tr, 0x18u) == 5u, 1);

        memset(hm, 0, sizeof hm); memset(hpos, 0, sizeof hpos);
        memset(htgt, 0, sizeof htgt); memset(hvis, 0, sizeof hvis);
        m172_t_wr32(htgt, 0u, 100u); m172_t_wr32(htgt, 4u, 200u); m172_t_wr32(htgt, 8u, 50u);
        m172_t_wr32(hm, 0x10u, (uint32_t)(uintptr_t)hpos);
        m172_t_wr32(hm, 0x18u, (uint32_t)(uintptr_t)htgt);
        m172_t_wr16(hm, 0x08u, 0x100u); m172_t_wr16(hm, 0x0Cu, 0x100u);
        m172_t_wr16(hm, 0x28u, 0x400u); m172_t_wr16(hm, 0x34u, 0u);
        m179_reset();
        m179_atan_ret = 0x500;
        ow_homing_steer_angles(hm, 1.0f, &m179_ops);
        /* pitch = (0x1000 - 0x500) % 0x1000 = 0xB00 in (0x400,0xC00) -> (0x400-0xB00+0x1000)%0x1000 = 0x900 */
        expect_i("p179 steer yaw+pitch fold",
                 m172_t_rd16(hm, 0x0Cu) == 0x500u && m172_t_rd16(hm, 0x08u) == 0x500u, 1);

        hm[0] = 1u; hm[1] = 1u; hm[2] = 1u; hm[0x14] = 2u;
        m172_t_wr32(hm, 4u, (uint32_t)(uintptr_t)hvis);
        m172_t_wr16(hm, 0x2Au, 100u); m172_t_wr16(hm, 0x2Cu, 40u); m172_t_wr16(hm, 0x2Eu, 10u);
        m172_t_wr16(hm, 0x30u, 20u); m172_t_wr16(hm, 0x32u, 5u);
        m179_reset();
        m179_dt_sec = 0.5f;
        ow_homing_mover_tick(hm, 1, 20, &m179_ops);
        /* Ramp-down original bug snaps speed 100 -> 40 immediately; pos.y += trunc(40*0.5)=20 */
        expect_i("p179 homing tick ramp-down+tether",
                 m172_t_rd16(hm, 0x2Au) == 40u && m172_t_rd16(hm, 0x30u) == 0u
                 && m172_t_rd32(hpos, 4u) == 20u && m179_count_va(0x43883Cu) == 1
                 && m179_count_va(0x451770u) == 1, 1);
    }

    /* 4. ballistic_mover_tick (0x451624), swarm_mover_tick (0x48FF48), burn_slot_step/burn_pool_tick */
    {
        uint8_t bm[0x14], bpos[12], sw[0x20], spos[12], stgt[12];
        float vx, vy, vz;
        memset(bm, 0, sizeof bm); memset(bpos, 0, sizeof bpos);
        bm[0] = 1u; m172_t_wr32(bm, 0x10u, (uint32_t)(uintptr_t)bpos);
        vx = 100.0f; vy = 200.0f; vz = -4090.0f;
        memcpy(bm + 4, &vx, 4); memcpy(bm + 8, &vy, 4); memcpy(bm + 12, &vz, 4);
        m179_reset();
        m179_dt_sec = 1.0f;
        ow_ballistic_mover_tick(bm, 1, 20, &m179_ops);
        memcpy(&vx, bm + 4, 4); memcpy(&vz, bm + 12, 4);
        expect_i("p179 ballistic floor+drag",
                 vz == -4096.0f && (int32_t)m172_t_rd32(bpos, 8u) == -4096
                 && vx == 90.0f && m172_t_rd32(bpos, 0u) == 100u, 1);

        memset(sw, 0, sizeof sw); memset(spos, 0, sizeof spos); memset(stgt, 0, sizeof stgt);
        sw[0x1E] = 1u; m172_t_wr16(sw, 0x1Cu, 16u);
        m172_t_wr32(stgt, 0u, 20u);
        m172_t_wr32(sw, 0x08u, (uint32_t)(uintptr_t)stgt);
        m172_t_wr32(sw, 0x0Cu, (uint32_t)(uintptr_t)spos);
        m179_reset(); m179_dt_sec = 1.0f; m179_dist_ret = 1; /* clamped to 2 */
        m179_rand_seq[0] = 0; m179_rand_seq[1] = 0x50; m179_rand_seq[2] = 0x40; m179_rand_seq[3] = 0x30;
        ow_swarm_mover_tick(sw, 1, &m179_ops);
        expect_i("p179 swarm clamp+reroll",
                 m172_t_rd32(spos, 0u) == 160u && m172_t_rd32(spos, 4u) == 6u
                 && m172_t_rd16(sw, 0x14u) == 0x10u, 1);

        memset(m179_burns, 0, sizeof m179_burns);
        m179_burns[0x11] = 1u; m179_burns[0x10] = 0u;
        m172_t_wr32(m179_burns, 0x0Cu, 32u);
        vz = 5.0f; memcpy(m179_burns + 0x14, &vz, 4);
        m179_reset();
        ow_burn_slot_step(m179_burns, 1.0f, &m179_ops);
        expect_i("p179 burn step 2 particles",
                 m179_count_va(0x431EC8u) == 2 && m179_burns[0x11] == 1u, 1);
        ow_burn_slot_step(m179_burns, 3.5f, &m179_ops);
        expect_i("p179 burn expire <1.0f",
                 m179_burns[0x11] == 0u && m172_t_rd32(m179_burns, 0x14u) == 0u, 1);

        m179_burns[0x11] = 1u; m179_burns[0x10] = 1u;
        m179_reset();
        expect_i("p179 burn pool tick",
                 ow_burn_pool_tick(1.0f, &g, &m179_ops) == 1
                 && m179_count_va(0x433698u) == 16
                 && m179_count_va(0x4AE6B4u) == 1 && m179_count_va(0x4AE940u) == 1, 1);
    }

    /* 5. Geometry helpers: vec3_normalize_q12, voxel_grid_cell_empty, collide_push_vec, terrain_height_at */
    {
        int32_t vin[3], vout[3], zvec[3];
        uint32_t vbits[2];
        uint8_t hits[64], tq[0x30];
        vin[0] = 300; vin[1] = 400; vin[2] = 0;
        ow_vec3_normalize_q12(vin, vout);
        zvec[0] = 0; zvec[1] = 0; zvec[2] = 0;
        ow_vec3_normalize_q12(zvec, vin);
        expect_i("p179 normalize_q12",
                 vout[0] > 2400 && vout[0] < 2500 && vout[1] > 3200 && vout[1] < 3300
                 && vin[0] == 0 && vin[1] == 0 && vin[2] == 0, 1);

        memset(m179_voxel, 0, sizeof m179_voxel);
        vbits[0] = 0x2u; vbits[1] = 0u;
        m172_t_wr32(m179_voxel, 0x0Cu, 100u); m172_t_wr32(m179_voxel, 0x10u, 100u);
        m172_t_wr32(m179_voxel, 0x14u, 100u); m172_t_wr32(m179_voxel, 0x18u, 10u);
        m172_t_wr32(m179_voxel, 0x1Cu, 10u); m172_t_wr32(m179_voxel, 0x28u, 100u);
        m172_t_wr32(m179_voxel, 0x2Cu, (uint32_t)(uintptr_t)vbits);
        expect_i("p179 voxel empty bit",
                 ow_voxel_grid_cell_empty(0, 0, 0, m179_voxel) == 1
                 && ow_voxel_grid_cell_empty(10, 0, 0, m179_voxel) == 0
                 && ow_voxel_grid_cell_empty(-1, 0, 0, m179_voxel) == 0, 1);

        memset(hits, 0, sizeof hits);
        m172_t_wr32(hits + 32, 0x08u, 4096u);
        m172_t_wr32(hits + 32, 0x14u, 50u);
        ow_collide_push_vec(vout, hits, 1);
        expect_i("p179 collide_push_vec", vout[0] == -50 && vout[1] == 0, 1);

        memset(tq, 0, sizeof tq);
        m172_t_wr32(tq, 0u, 1u); m172_t_wr32(tq, 4u, 2u); m172_t_wr32(tq, 8u, 3u);
        tq[0x25] = 1u;
        vin[0] = 7; vin[1] = 8; vin[2] = 9;
        m179_reset(); m179_terr_ret = 42;
        expect_i("p179 terrain_height_at",
                 ow_terrain_height_at(tq, vin, &m179_wptr, &m179_ops) == 42
                 && m172_t_rd32(tq, 0x0Cu) == 1u && m172_t_rd32(tq, 0x14u) == 0u
                 && m172_t_rd32(tq, 8u) == 9u, 1);
    }

    /* 6. part_collide_world, world_cell_ray, world_ray_segment, proj_world_ray_hit */
    {
        uint8_t part[0x170], hits[0x60], cmd[0x10], rout[0x30], proj[0x44];
        int32_t p0[3], p1[3], oid = 0, sid = 0;
        memset(part, 0, sizeof part); memset(hits, 0, sizeof hits);
        memset(m179_col_blk, 0, sizeof m179_col_blk);
        memset(m179_cnode, 0, sizeof m179_cnode);
        memset(m179_rhead, 0, sizeof m179_rhead);
        m172_t_wr32(part, 0xF8u, 1u);
        m172_t_wr32(part, 0xECu, 100u);
        m179_col_blk[0xC0] = 1u; /* plane boundary */
        m172_t_wr16(m179_col_blk, 0xB4u, 4096u);
        m172_t_wr32(m179_col_blk, 0xBCu, 10u);
        m172_t_wr16(m179_col_blk, 0xC4u, 99u);
        m179_reset();
        ow_part_collide_world(part, hits, 0, NULL, NULL, &g, &m179_ops);
        expect_i("p179 part_collide plane",
                 m172_t_rd32(hits, 4u) == 1u && m172_t_rd32(hits, 0x14u) == 110u
                 && m172_t_rd16(hits, 0x22u) == 99u, 1);

        /* sphere boundary + queued node_command type 7 */
        memset(hits, 0, sizeof hits);
        m179_col_blk[0xC0] = 2u;
        m172_t_wr32(m179_col_blk, 0xD4u, 100u); /* r_sq=100, d2=10000 */
        memset(cmd, 0, sizeof cmd); cmd[0] = 7u; cmd[0x0B] = 3u; m172_t_wr32(cmd, 0x0Cu, 0x7777u);
        m179_reset();
        ow_part_collide_world(part, hits, 0, NULL, NULL, &g, &m179_ops);
        expect_i("p179 part_collide sphere",
                 m172_t_rd32(hits, 4u) == 1u && m172_t_rd32(hits, 0x14u) == (99 >> 1), 1);

        /* world_cell_ray + world_ray_segment + proj_world_ray_hit */
        memset(rout, 0, sizeof rout);
        m172_t_wr32(m179_cnode, 0x160u, 1u);
        m179_reset(); m179_hcol_set_hit = 1;
        ow_world_cell_ray(part, rout, 10, &g, &m179_ops);
        expect_i("p179 world_cell_ray",
                 m172_t_rd32(rout, 0u) == 1u && m172_t_rd16(rout, 0x0Au) == 88u
                 && m172_t_rd16(rout, 0x0Cu) == 77u, 1);

        p0[0] = 0; p0[1] = 0; p0[2] = 0;
        p1[0] = 80; p1[1] = 0; p1[2] = 0;
        m179_reset();
        ow_world_ray_segment(p0, p1, 20, rout, m179_col_blk, &m179_ops);
        expect_i("p179 ray_segment clamp 8",
                 m172_t_rd32(m179_col_blk, 0x1FCu) == 9u && m179_count_va(0x4EB8ECu) == 1, 1);

        memset(proj, 0, sizeof proj);
        m172_t_wr32(m179_ray_f85424, 0u, 1u);
        m172_t_wr16(m179_ray_f85424, 0x0Au, 2500u);
        m172_t_wr16(m179_ray_f85424, 0x0Cu, 7u);
        /* Note proj_world_ray_hit zeroes ray_hit_f85424 before calling 0x4EBA08, so mock returns 0;
         * test suppression by verifying call + clamp */
        m179_reset();
        expect_i("p179 world_ray_hit call",
                 ow_proj_world_ray_hit(proj, &oid, &sid, m179_ray_f85424, &m179_ops) == 0
                 && m179_count_va(0x4EBA08u) == 1 && m179_a2[0] == 1, 1);
    }

    /* 7. ground_height_query, ballistic_ground_test, actor_segment_hit */
    {
        int32_t pos[3], p0[3], p1[3];
        uint8_t *gr, avis[0x170], abnd[0x30];
        pos[0] = 0; pos[1] = 0; pos[2] = 500;
        memset(m179_ground, 0, sizeof m179_ground);
        m179_reset(); m179_hcol_set_hit = 0;
        gr = (uint8_t *)ow_ground_height_query(pos, &g, &m179_ops);
        expect_i("p179 ground sentinel",
                 m172_t_rd32(gr, 4u) == 0xFFFB1E00u && (int16_t)m172_t_rd16(gr, 0x0Cu) == -4095, 1);

        m179_hcol_set_hit = 1; m179_terr_ret = 100; m179_ground[0x44] = 1u;
        gr = (uint8_t *)ow_ground_height_query(pos, &g, &m179_ops);
        /* mz = 500 - 0x140 + 0x100 = 436 > 100 */
        expect_i("p179 ground mesh > terr",
                 m172_t_rd32(gr, 4u) == 436u && gr[1] == 0u, 1);

        m179_reset();
        m179_ray_res[0] = 5u; m172_t_wr32(m179_ray_res, 0x2Cu, 321u);
        gr = (uint8_t *)ow_ballistic_ground_test(pos, 2, 4, &g, &m179_ops);
        expect_i("p179 ballistic ground ray",
                 m172_t_rd32(gr, 4u) == 321u && m172_t_rd32(gr, 0x10u) == 1u, 1);

        memset(m179_actors_buf[0], 0, 0x80);
        memset(avis, 0, sizeof avis); memset(abnd, 0, sizeof abnd);
        m179_actor_ptrs[0] = m179_actors_buf[0];
        m172_t_wr32(m179_actors_buf[0], 4u, (uint32_t)(uintptr_t)avis);
        m172_t_wr32(avis, 0x160u, (uint32_t)(uintptr_t)abnd);
        m172_t_wr16(abnd, 2u, 1u); m172_t_wr32(abnd, 0x28u, 50u);
        p0[0] = 0; p0[1] = 0; p0[2] = 0; p1[0] = 10; p1[1] = 0; p1[2] = 0;
        m179_reset(); m179_dist_ret = 5;
        expect_i("p179 actor_seg early p1",
                 ow_actor_segment_hit(m179_actor_ptrs, 1, p0, p1, 10, 8, &m179_ops) == 0, 1);
        m179_reset(); m179_dist_ret = 999;
        m172_t_wr32(avis, 0xECu, 40u); /* d1=30 -> 625 <= 900 < 2500 -> p1 shell raycast */
        m172_t_wr32(m179_hray_res, 0u, 1u);
        expect_i("p179 actor_seg p1 raycast -1,-1",
                 ow_actor_segment_hit(m179_actor_ptrs, 1, p0, p1, 10, 0, &m179_ops) == 0
                 && m179_count_va(0x4C8FD0u) == 1 && m179_a0[1] == -1 && m179_a1[1] == -1, 1);
        m179_reset(); m179_dist_ret = 999;
        p0[0] = 200; p0[1] = 0; p0[2] = 0; p1[0] = 0; p1[1] = 0; p1[2] = 0;
        /* d0=(100,30,0), d1=(300,30,0), v=d1-d0=(200,0,0) -> t=100, perp_sq=900 in [625,2500] */
        m172_t_wr32(avis, 0xECu, 300u); m172_t_wr32(avis, 0xF0u, 30u);
        m172_t_wr32(m179_hray_res, 0u, 1u);
        expect_i("p179 actor_seg mid raycast 0,0",
                 ow_actor_segment_hit(m179_actor_ptrs, 1, p0, p1, 200, 0, &m179_ops) == 0
                 && m179_count_va(0x4C8FD0u) == 1 && m179_a0[1] == 0 && m179_a1[1] == 0, 1);
    }

    /* 8. proj_collide_step, explosion_particle_spawn, destructible_splash_loop, proj_detonate, proj_env_pool_tick */
    {
        uint8_t proj[0x44], mov[0x20], dd[8], light[0x50];
        int32_t pos[3];
        float vz;
        memset(proj, 0, sizeof proj); memset(mov, 0, sizeof mov); memset(dd, 0, sizeof dd);
        m172_t_wr32(proj, 0x2Cu, 2u);
        m172_t_wr32(proj, 0x28u, (uint32_t)(uintptr_t)mov);
        m172_t_wr32(proj, 0x1Cu, (uint32_t)(uintptr_t)dd);
        m172_t_wr32(proj, 8u, 10u);
        vz = -1000.0f; memcpy(mov + 12, &vz, 4);
        m179_reset();
        m172_t_wr32(m179_ground_ret, 4u, 16u);
        expect_i("p179 collide ground bounce",
                 ow_proj_collide_step(proj, &g, &m179_ops) == 0
                 && m172_t_rd32(proj, 8u) == 21u && m179_count_va(0x4AE6B4u) == 1, 1);

        pos[0] = 10; pos[1] = 20; pos[2] = 30;
        m179_reset();
        expect_i("p179 explosion_particle_spawn",
                 ow_explosion_particle_spawn(pos, 64, 2, 0x1Bu, &m179_ops) == m179_part_ret
                 && m179_count_va(0x4E7020u) == 1 && m179_a3[1] == 0x1B
                 && m172_t_rd32(m179_part_ret, 0x2Cu) == 0x12345678u, 1);

        memset(m179_destr, 0, sizeof m179_destr);
        m179_destr_cnt = 1; m179_destr[0x28] = 1u;
        m172_t_wr16(m179_destr, 0x0Eu, 50u);
        m172_t_wr32(m179_destr, 0x14u, 20u);
        m172_t_wr32(m179_destr, 0x1Cu, 30u); m172_t_wr32(m179_destr, 0x20u, 20u); m172_t_wr32(m179_destr, 0x24u, 30u);
        m179_reset();
        ow_destructible_splash_loop(pos, 10, 25, &g, &m179_ops);
        expect_i("p179 destructible splash", m179_count_va(0x42649Cu) == 1 && m179_a1[0] == 25, 1);

        memset(m179_projs, 0, sizeof m179_projs);
        m172_t_wr32(m179_projs, 0x1Cu, (uint32_t)(uintptr_t)dd);
        m172_t_wr16(dd, 0u, 100u); m172_t_wr16(dd, 2u, 3u);
        m172_t_wr16(m179_projs, 0x38u, 40u);
        m172_t_wr32(m179_projs, 0x2Cu, 0x1Du); /* 0x1D fallthrough -> cluster + default! */
        m179_actor_cnt = 1; m179_actors_buf[0][0x10] = 1u;
        m172_t_wr32(m179_actors_buf[0], 0u, 0u);
        m172_t_wr32(m179_actors_buf[0], 0x24u, 10u);
        m179_reset();
        expect_i("p179 detonate 0x1D fallthrough+splash",
                 ow_proj_detonate(0, &g, &m179_ops) == 1
                 && m179_count_va(0x4AD57Cu) == 1
                 && m179_count_va(0x431E54u) == 2
                 && m179_v08_n == 1 && m179_v08_dmg == 40
                 && m179_count_va(0x426AFCu) == 1 && m179_count_va(0x4A8B58u) == 1, 1);

        /* proj_env_pool_tick end-to-end: TTL expiry + light clear + post-detonation sound + 6 sub-ticks */
        memset(m179_projs, 0, sizeof m179_projs);
        memset(m179_lights, 0, sizeof m179_lights);
        memset(light, 0, sizeof light);
        m172_t_wr32(light, 0x48u, 10u);
        m172_t_wr16(m179_projs, 0x30u, 1u);
        m172_t_wr32(m179_projs, 0x2Cu, 0x23u);
        m172_t_wr32(m179_projs, 0x1Cu, (uint32_t)(uintptr_t)dd);
        m179_lights[0] = light;
        m179_reset();
        expect_i("p179 env pool tick",
                 ow_proj_env_pool_tick(2.0f, &g, &m179_ops) == 1
                 && m179_count_va(0x416F0Cu) == 1 && m179_count_va(0x451A80u) == 1
                 && m179_count_va(0x451624u) == 1 && m179_count_va(0x48FF48u) == 1
                 && m179_count_va(0x433874u) == 1 && m179_count_va(0x4385C4u) == 1
                 && m179_count_va(0x4AB374u) == 1 && m179_count_va(0x4E71CCu) == 1
                 && m179_lights[0] == NULL && m179_count_va(0x4AE6B4u) == 1, 1);
    }
}

/* ---- Batch 180 fakes & unit tests (35 hooks) ---- */
static uint32_t m180_log_va[256];
static int32_t m180_log_a0[256];
static int32_t m180_log_a1[256];
static int32_t m180_log_a2[256];
static int32_t m180_log_a3[256];
static int32_t m180_log_s0[256];
static int32_t m180_log_s2[256];
static int m180_log_n;
static float m180_dt_sec = 0.5f;
static int32_t m180_dt_ms = 20;
static uint8_t m180_world[0x4000];
static uint8_t m180_rec[0x4900];
static uint8_t m180_ray_res[0x40];
static uint8_t m180_actor_buf[4][0x180];
static uint8_t *m180_actor_ptrs[4];
static int32_t m180_actor_cnt;
static uint8_t m180_actor_alive[4];
static int m180_v08_n;
static int32_t m180_v08_dmg, m180_v08_type;
static int m180_net_on, m180_net_lid, m180_net_mode;
static int m180_action_flag3;
static int m180_mot_ended;
static int m180_snd_done;
static int m180_rand_val;
static int m180_dev_k, m180_dev_p, m180_dev_j;
static uint8_t m180_hits_fill[0x184];
static uint8_t m180_qres_fill[0x54];
static int m180_use_qres_fill;
static int32_t m180_terr_z;
static uint8_t m180_terr_found;
static int16_t m180_terr_nz;
static int32_t m180_door_pos[3];
static int m180_door_ok;
static int m180_sw_ret;
static int32_t m180_jpos[3];
static int m180_trig_hit;

static void m180_reset(void)
{
    m180_log_n = 0;
    m180_v08_n = 0;
    m180_v08_dmg = 0;
    m180_v08_type = 0;
    m180_net_on = 0;
    m180_net_lid = 0;
    m180_net_mode = 0;
    m180_action_flag3 = 0;
    m180_mot_ended = 1;
    m180_snd_done = 1;
    m180_rand_val = 0;
    m180_dev_k = 0;
    m180_dev_p = 0;
    m180_dev_j = 0;
    m180_use_qres_fill = 0;
    m180_terr_z = 0;
    m180_terr_found = 0;
    m180_terr_nz = -4096;
    m180_door_ok = 0;
    m180_sw_ret = 0;
    m180_trig_hit = 1;
    memset(m180_ray_res, 0, sizeof m180_ray_res);
    memset(m180_hits_fill, 0, sizeof m180_hits_fill);
    memset(m180_qres_fill, 0, sizeof m180_qres_fill);
}

static int m180_count_va(uint32_t va)
{
    int i, c = 0;
    for (i = 0; i < m180_log_n; i++)
        if (m180_log_va[i] == va) c++;
    return c;
}

static int m180_find_va(uint32_t va)
{
    int i;
    for (i = 0; i < m180_log_n; i++)
        if (m180_log_va[i] == va) return i;
    return -1;
}

static float m180_frame_dt_sec(void) { return m180_dt_sec; }

static uint8_t m180_vcall04(void *actor)
{
    int k;
    for (k = 0; k < 4; k++)
        if (actor == (void *)m180_actor_buf[k])
            return m180_actor_alive[k];
    return 1u;
}

static void m180_vcall08(void *actor, int32_t a1, int32_t dmg,
                         int32_t hit_type, void *dir)
{
    (void)actor; (void)a1; (void)dir;
    m180_v08_n++;
    m180_v08_dmg = dmg;
    m180_v08_type = hit_type;
}

static int32_t m180_call_regs(uint32_t va, ow_cb_args *a)
{
    if (m180_log_n < 256) {
        m180_log_va[m180_log_n] = va;
        m180_log_a0[m180_log_n] = a->eax;
        m180_log_a1[m180_log_n] = a->edx;
        m180_log_a2[m180_log_n] = a->ebx;
        m180_log_a3[m180_log_n] = a->ecx;
        m180_log_s0[m180_log_n] = a->stack[0];
        m180_log_s2[m180_log_n] = a->stack[2];
        m180_log_n++;
    }
    switch (va) {
    case 0x4843D4u: return (int32_t)(uintptr_t)m180_world;
    case 0x47271Cu: return (int32_t)(uintptr_t)m180_rec;
    case 0x455578u: return m180_net_on;
    case 0x4555F0u: return m180_net_lid;
    case 0x4556F8u: return m180_net_mode;
    case 0x420254u: return m180_action_flag3;
    case 0x435AF0u: return 0;
    case 0x435EB0u: return (int32_t)(uintptr_t)m180_actor_buf[0];
    case 0x485B98u: return m180_trig_hit;
    case 0x4CC53Cu: return m180_dt_ms;
    case 0x4C65D9u: return m180_rand_val;
    case 0x415B0Cu: return m180_mot_ended;
    case 0x4D32ACu: return m180_snd_done;
    case 0x4F380Cu: return m180_dev_k;
    case 0x4F3C7Cu: return m180_dev_p;
    case 0x4E6960u: return m180_dev_j;
    case 0x4F37F0u: return m180_dev_k;
    case 0x4F3BB0u: return m180_dev_p;
    case 0x4E6354u: return m180_dev_j;
    case 0x4DF86Cu: return 3;
    case 0x4AF264u: return m180_door_ok ? (int32_t)(uintptr_t)m180_door_pos : 0;
    case 0x4232C4u: return m180_sw_ret;
    case 0x46E4C0u: return 0x1234;
    case 0x427C28u:
        memcpy(m180_jpos, (const void *)(uintptr_t)a->eax, 12u);
        return (int32_t)(uintptr_t)m180_jpos;
    case 0x43E598u:
        return (int32_t)(uintptr_t)ow_hud_marker_init((uint8_t *)(uintptr_t)a->eax);
    case 0x44F1E0u:
        ow_target_slot_clear((uint8_t *)(uintptr_t)a->eax);
        return 0;
    case 0x4C8F38u:
        return (int32_t)(uintptr_t)m180_ray_res;
    case 0x4C68B8u: {
        const int32_t *p0 = (const int32_t *)(uintptr_t)a->eax;
        const int32_t *p1 = (const int32_t *)(uintptr_t)a->edx;
        int32_t dx = p0[0] - p1[0];
        int32_t dy = p0[1] - p1[1];
        int32_t dz = p0[2] - p1[2];
        if (dx < 0) dx = -dx;
        if (dy < 0) dy = -dy;
        if (dz < 0) dz = -dz;
        return dx + dy + dz;
    }
    case 0x4C6610u:
    case 0x4C6684u: {
        /* Identity / scale diagonal matrix: out[k] = (mat[k*4] * in[k]) >> 12 */
        const int32_t *m = (const int32_t *)(uintptr_t)a->eax;
        const int32_t *in = (const int32_t *)(uintptr_t)a->edx;
        int32_t *out = (int32_t *)(uintptr_t)a->ebx;
        int r;
        for (r = 0; r < 3; r++) {
            int32_t s = (m[r * 3 + 0] * in[0] + m[r * 3 + 1] * in[1] +
                         m[r * 3 + 2] * in[2]) >> 12;
            out[r] = s;
        }
        return 0;
    }
    case 0x4C52BCu:
        /* Simple deterministic atan2 mock: (a->eax >= 0 ? 100 : -100) + (a->edx > 0 ? 10 : 20) */
        return (a->eax >= 0 ? 100 : -100) + (a->edx > 0 ? 10 : 20);
    case 0x4C63DCu: {
        int16_t *p = (int16_t *)(uintptr_t)a->eax;
        while (*p > 0x800) *p = (int16_t)(*p - 0x1000);
        while (*p < -0x800) *p = (int16_t)(*p + 0x1000);
        return 0;
    }
    case 0x4C63A4u: {
        int32_t *p = (int32_t *)(uintptr_t)a->eax;
        while (*p > 0x800) *p -= 0x1000;
        while (*p < -0x800) *p += 0x1000;
        return 0;
    }
    case 0x4C6324u:
        return 0;
    case 0x4C650Cu:
    case 0x4C6404u: {
        int32_t cur = a->eax, tgt = a->edx, step = a->ebx;
        if (cur < tgt) { cur += step; if (cur > tgt) cur = tgt; }
        else if (cur > tgt) { cur -= step; if (cur < tgt) cur = tgt; }
        return cur;
    }
    case 0x4EAFF0u:
        memcpy((void *)(uintptr_t)a->edx, m180_hits_fill, sizeof m180_hits_fill);
        return 0;
    case 0x4E32A0u:
        if (m180_use_qres_fill)
            memcpy((void *)(uintptr_t)a->edx, m180_qres_fill, sizeof m180_qres_fill);
        return 0;
    case 0x4EBFB4u: {
        uint8_t *q = (uint8_t *)(uintptr_t)a->eax;
        q[0x24u] = m180_terr_found;
        m172_t_wr16(q, 0x2Au, (uint16_t)m180_terr_nz);
        return m180_terr_z;
    }
    case 0x4315CCu: {
        int16_t *out = (int16_t *)(uintptr_t)a->ebx;
        out[0] = 0x100; out[1] = 0x200; out[2] = 0;
        return 0;
    }
    case 0x431734u: {
        int32_t *out = (int32_t *)(uintptr_t)a->eax;
        const uint8_t *hits = (const uint8_t *)(uintptr_t)a->edx;
        int idx = a->ebx;
        out[0] = (int32_t)m172_t_rd32(hits, (size_t)idx * 0x20u + 0x08u) >> 4;
        out[1] = (int32_t)m172_t_rd32(hits, (size_t)idx * 0x20u + 0x0Cu) >> 4;
        out[2] = (int32_t)m172_t_rd32(hits, (size_t)idx * 0x20u + 0x10u) >> 4;
        return 0;
    }
    case 0x505A1Cu:
        return ow_input_dev_any_pressed(a->eax, NULL);
    default:
        return 0;
    }
}

static const ow_player_ops m180_ops = {
    m180_call_regs, m180_frame_dt_sec, m180_vcall04, m180_vcall08
};

static int32_t m180_call_regs_wrap(uint32_t va, ow_cb_args *a)
{
    if (va == 0x505A1Cu)
        return (int32_t)ow_input_dev_any_pressed(a->eax, &m180_ops);
    if (va == 0x43EBE4u) {
        ow_hud_compass_marker_push((uint8_t *)(uintptr_t)a->eax,
                                   (const uint8_t *)(uintptr_t)a->edx);
        return 0;
    }
    if (va == 0x441340u) {
        return ow_hud_marker_add((uint8_t *)(uintptr_t)a->eax,
                                 (uint8_t *)(uintptr_t)a->edx, &m180_ops);
    }
    return m180_call_regs(va, a);
}

static const ow_player_ops m180_ops_rec = {
    m180_call_regs_wrap, m180_frame_dt_sec, m180_vcall04, m180_vcall08
};

static void mission180_cases(void)
{
    static uint8_t pickups[3 * 0x94];
    static uint8_t area_idx[4], area_done[4], nav[4 * 0x18];
    static uint8_t trigs[2 * 0x14], acts[2 * 0x18];
    static uint8_t ret_buf[2 * 64], tbox[0x40], burns[16 * 0x20];
    static uint8_t inp_hist[16 * 8], kbd_scr[0x60], snd_req[0xE4];
    static uint8_t wpq_stack[205 * 0x1C], wpq_root_obj[0x180];
    static int32_t aim_orig[4], sw_pos[3] = {10, 20, 30}, deb_vel[3] = {0, 0, 32};
    static int32_t wpq_sp, wpq_scale = 3, fidget_idx;
    static int16_t pickup_cnt, player_mis = 7;
    static uint8_t area_cnt, hud_fl;
    static uint32_t trig_cnt, act_cnt, snd_obj = 0x5555u;
    static uint8_t *wpq_root_p = wpq_root_obj;
    static uint8_t *wpq_stk_p = wpq_stack;
    ow_player_globals g;

    memset(&g, 0, sizeof g);
    g.msg_oob_kill_747e7c = "OOB_KILL";
    g.msg_oob_warn_747ffc = "OOB_WARN";
    g.msg_oob_clear_747efc = "OOB_CLEAR";
    g.pickup_cnt_7210d0 = &pickup_cnt;
    g.pickups_721158 = pickups;
    g.area_cnt_a026a1 = &area_cnt;
    g.area_idx_a026a2 = area_idx;
    g.area_done_a026ba = area_done;
    g.nav_a01ac0 = nav;
    g.player_mis_a026d2 = &player_mis;
    g.trig_cnt_a026ec = &trig_cnt;
    g.trigs_a026f0 = trigs;
    g.act_cnt_a02ad8 = &act_cnt;
    g.acts_a02adc = acts;
    g.aim_origin_6575d8 = aim_orig;
    g.actors_64b1dc = m180_actor_ptrs;
    g.actor_cnt_64b5e8 = &m180_actor_cnt;
    g.reticle_f89be8 = ret_buf;
    g.target_box_657130 = tbox;
    g.burns_64a60c = burns;
    g.hud_flag_656dac = &hud_fl;
    g.input_hist_fa273c = inp_hist;
    g.kbd_scratch_648898 = kbd_scr;
    g.str_handle_12b20f8 = (void *)0x1111u;
    g.sound_obj_a045a4 = &snd_obj;
    g.snd_req_fa265c = snd_req;
    g.switch_pos_f8c2b8 = sw_pos;
    g.debris_vel_527b74 = deb_vel;
    g.world_root_12d7368 = &wpq_root_p;
    g.wpq_sp_12d736c = &wpq_sp;
    g.wpq_stack_52d28c = &wpq_stk_p;
    g.wpq_scale_52d218 = &wpq_scale;
    g.fidget_idx_643260 = &fidget_idx;

    /* 180a-1: player_world_bounds_check — North +1 clamp quirk, Bottom mode 2 p+0x49 clamp, warn edge */
    {
        static uint8_t pl[0x4700];
        memset(pl, 0, sizeof pl);
        memset(m180_world, 0, sizeof m180_world);
        m172_t_wr32(m180_world, 0x3B8Cu, 100u); m180_world[0x3BA4] = 1u; /* North clamp: (100<<5)+1 = 3201 */
        m172_t_wr32(m180_world, 0x3B90u, (uint32_t)-100); m180_world[0x3BA5] = 0u;
        m172_t_wr32(m180_world, 0x3B94u, 50u); m180_world[0x3BA6] = 0u; /* East warn */
        m172_t_wr32(m180_world, 0x3B98u, (uint32_t)-50); m180_world[0x3BA7] = 1u;
        m172_t_wr32(m180_world, 0x3B9Cu, 80u); m180_world[0x3BA8] = 1u;
        m172_t_wr32(m180_world, 0x3BA0u, 10u); m180_world[0x3BA9] = 2u; /* Bottom mode 2 */
        m172_t_wr32(pl, 0x29Cu, 4000u);
        m172_t_wr32(pl, 0x298u, 2000u); /* triggers East warn */
        m172_t_wr32(pl, 0x2A0u, 100u);  /* < 320 -> Bottom mode 2 */
        pl[0x49] = 1u; /* clamp z instead of setting 0x4612=1 */
        m180_reset();
        ow_player_world_bounds_check(pl, &g, &m180_ops);
        expect_i("p180 bounds north+1 & bottom p49 & warn enter",
                 m172_t_rd32(pl, 0x29Cu) == 3201u &&
                 m172_t_rd32(pl, 0x2A0u) == 320u &&
                 m172_t_rd16(pl, 0x4612u) == 0u &&
                 m172_t_rd16(pl, 0x4614u) == 1u &&
                 m180_count_va(0x4740E4u) == 1 &&
                 m180_log_a1[m180_find_va(0x4740E4u)] == (int32_t)(uintptr_t)g.msg_oob_warn_747ffc, 1);

        /* Warn exit & bottom kill when p+0x49==0 */
        m172_t_wr32(pl, 0x298u, 0u);
        m172_t_wr32(pl, 0x29Cu, 0u);
        m172_t_wr32(pl, 0x2A0u, 100u);
        pl[0x49] = 0u;
        m180_reset();
        ow_player_world_bounds_check(pl, &g, &m180_ops);
        expect_i("p180 bounds kill & warn clear",
                 m172_t_rd16(pl, 0x4612u) == 1u && pl[0x76] == 1u &&
                 m172_t_rd16(pl, 0x4614u) == 0u && m180_count_va(0x4740E4u) == 2, 1);
    }

    /* 180a-2: pickup_find_near fixed-address quirk (0x7211E9) */
    {
        int32_t pos[3] = {10, 0, 0};
        memset(pickups, 0, sizeof pickups);
        pickup_cnt = 2;
        pickups[0x94 + 0x90] = 1u;
        m172_t_wr32(pickups, 0x94u + 0x10u, 50u);
        pickups[0x91] = 1u; /* slot[0]+0x91 rejects slot[1]! */
        m180_reset();
        expect_i("p180 pickup quirk rejects all",
                 ow_pickup_find_near(pos, 10, &g, &m180_ops) == NULL, 1);
        pickups[0x91] = 0u;
        expect_i("p180 pickup finds slot 1",
                 ow_pickup_find_near(pos, 10, &g, &m180_ops) == (void *)(pickups + 0x94), 1);
    }

    /* 180a-3: trigger_player_area_tick one-shot (+rad) vs repeating (-rad) */
    {
        int32_t pos[3] = {100, 100, 100};
        memset(area_idx, 0, sizeof area_idx);
        memset(area_done, 0, sizeof area_done);
        memset(nav, 0, sizeof nav);
        memset(trigs, 0, sizeof trigs);
        memset(acts, 0, sizeof acts);
        area_cnt = 2u; area_idx[0] = 0u; area_idx[1] = 1u;
        m172_t_wr32(nav, 0u, 100u); m172_t_wr32(nav, 4u, 100u); m172_t_wr32(nav, 8u, 100u);
        m172_t_wr32(nav, 0x0Cu, 50u); /* positive -> one-shot */
        m172_t_wr32(nav, 0x18u, 100u); m172_t_wr32(nav, 0x1Cu, 100u); m172_t_wr32(nav, 0x20u, 100u);
        m172_t_wr32(nav, 0x24u, (uint32_t)-50); /* negative -> repeats */
        trig_cnt = 1u; trigs[0] = 5u;
        act_cnt = 1u; m172_t_wr32(acts, 0u, 0u);
        m180_reset();
        expect_i("p180 area tick oneshot+repeat",
                 ow_trigger_player_area_tick(pos, &g, &m180_ops) == 1u &&
                 area_done[0] == 1u && area_done[1] == 0u &&
                 m172_t_rd32(trigs, 0x10u) == 1u && m180_count_va(0x484F30u) == 2 &&
                 m180_count_va(0x41427Cu) == 2, 1);
    }

    /* 180a-4..8: nav_markers, trail_push, marker_init, marker_add, compass_push */
    {
        static uint8_t hud[0x4000];
        uint8_t m[0x74];
        int i;
        memset(hud, 0, sizeof hud);
        ow_player_hud_trail_push(hud, 0x77);
        m172_t_wr32(hud, 0x33ACu + 0x978u, 0x7C0u);
        ow_player_hud_trail_push(hud, 0x88);
        expect_i("p180 hud trail push & wrap",
                 m172_t_rd32(hud, 0x33ACu + 0x984u) == 0x77u &&
                 m172_t_rd32(hud, 0x33ACu + 0x988u) == 0x88u &&
                 (int32_t)m172_t_rd32(hud, 0x33ACu + 0x978u) == -0x7C0, 1);

        memset(m, 0xAA, sizeof m);
        expect_i("p180 marker init",
                 ow_hud_marker_init(m) == m && m[0x18] == '\0' && m[0x72] == 0u &&
                 m172_t_rd16(m, 2u) == 0u && m172_t_rd32(m, 0x14u) == 0u, 1);

        /* kind==1 range check + kind==3 raw dist + compass overflow rescan */
        m172_t_wr16(m, 2u, 1u);
        m172_t_wr32(m, 4u, 3200u);
        m172_t_wr32(m, 0x14u, 50u); /* 3200/32=100 > 50 -> reject */
        m180_reset();
        expect_i("p180 marker_add kind 1 range reject",
                 ow_hud_marker_add(hud, m, &m180_ops_rec) == -1, 1);

        /* Fill compass to 20 slots then overflow */
        memset(hud, 0, sizeof hud);
        for (i = 0; i < 20; i++) {
            ow_hud_marker_init(m);
            m172_t_wr16(m, 2u, (uint16_t)(i == 5 ? 3 : 1));
            m172_t_wr32(m, 0x14u, (uint32_t)(i == 5 ? 5 : (i + 1) * 10));
            ow_hud_compass_marker_push(hud, m);
        }
        expect_i("p180 compass 20 far/near3",
                 m172_t_rd16(hud, 0x926u) == 20u &&
                 m172_t_rd16(hud, 0x934u) == 19u &&
                 m172_t_rd16(hud, 0x936u) == 5u, 1);
        ow_hud_marker_init(m);
        m172_t_wr16(m, 2u, 3u);
        m172_t_wr32(m, 0x14u, 3u);
        ow_hud_compass_marker_push(hud, m);
        expect_i("p180 compass overflow rescan",
                 m172_t_rd16(hud, 0x934u) == 18u &&
                 m172_t_rd16(hud, 0x936u) == 19u, 1);

        /* player_hud_nav_markers */
        memset(m180_world, 0, sizeof m180_world);
        m180_world[0x3081] = 1u; m180_world[0x3082] = 0u;
        m172_t_wr32(m180_world, 0x24A0u, 640u);
        m180_reset();
        ow_player_hud_nav_markers(hud, &m180_ops);
        expect_i("p180 nav markers pushes kind 3",
                 m180_count_va(0x43E598u) == 1 && m180_count_va(0x441340u) == 1, 1);
    }

    /* 180a-9..15: aim_origin, auto_target_scan, slot_clear, target_validate, reticle, target_box */
    {
        int32_t orig[3] = {0, 0, 0};
        int32_t mat[9] = {4096, 0, 0, 0, 4096, 0, 0, 0, 4096};
        uint8_t slot[0x20];

        ow_player_aim_origin_set(sw_pos, aim_orig);
        expect_i("p180 aim origin",
                 aim_orig[3] == 1 && aim_orig[0] == 10 && aim_orig[2] == 30, 1);

        memset(m180_actor_buf, 0, sizeof m180_actor_buf);
        m180_actor_ptrs[0] = m180_actor_buf[0];
        m180_actor_cnt = 1; m180_actor_alive[0] = 1u;
        m180_actor_buf[0][0x10] = 1u;
        m172_t_wr32(m180_actor_buf[0], 0u, 2u);
        m172_t_wr16(m180_actor_buf[0], 0x12u, 100u);
        m172_t_wr32(m180_actor_buf[0], 0x18u, 2u);
        m172_t_wr32(m180_actor_buf[0], 0x28u, 640u); /* y=640 forward */
        m172_t_wr16(m180_actor_buf[0], 0x14Au, 0x44Cu); /* model 1100 -> +0x1E0 z */
        memset(slot, 0, sizeof slot);
        slot[0] = 1u; m172_t_wr16(slot, 6u, 50u);
        m180_reset();
        expect_i("p180 auto_target_scan lock",
                 ow_auto_target_scan(mat, orig, slot, 1.0f, &g, &m180_ops) == 1u &&
                 slot[8] == 1u && m172_t_rd32(slot, 0xCu) == (uint32_t)(uintptr_t)m180_actor_buf[0], 1);

        /* target_validate: active 0x44C adds +0x1E0 to z */
        m180_reset();
        ow_target_validate(slot, orig, 1.0f, &m180_ops);
        expect_i("p180 target_validate keeps lock + 0x44C +0x1E0",
                 slot[8] == 1u && m180_count_va(0x4C8F38u) == 1, 1);

        /* target_validate untouched when slot[8]==0 */
        slot[8] = 0u;
        m172_t_wr32(slot, 0xCu, 0xDEADBEEFu);
        ow_target_validate(slot, orig, 1.0f, &m180_ops);
        expect_i("p180 target_validate untouched when 0",
                 m172_t_rd32(slot, 0xCu) == 0xDEADBEEFu, 1);

        ow_target_slot_clear(slot);
        expect_i("p180 target_slot_clear",
                 slot[8] == 0u && m172_t_rd32(slot, 0xCu) == 0u && m172_t_rd32(slot, 0x10u) == 0u, 1);

        memset(ret_buf, 0x55, sizeof ret_buf);
        ow_reticle_state_set(1, 0u, ret_buf);
        expect_i("p180 reticle unlocked green",
                 ret_buf[64 + 4] == 0u && ret_buf[64 + 5] == 0xF8u && ret_buf[64 + 6] == 0u, 1);
        ow_reticle_state_set(1, 1u, ret_buf);
        expect_i("p180 reticle locked red",
                 ret_buf[64 + 4] == 0xF8u && ret_buf[64 + 5] == 0u && ret_buf[64 + 6] == 0u, 1);

        memset(tbox, 0, sizeof tbox);
        ow_target_box_update("GORG", 12, 34, 56, tbox);
        expect_i("p180 target_box update",
                 tbox[0] == 1u && strcmp((const char *)(tbox + 1), "GORG") == 0 &&
                 m172_t_rd16(tbox, 0x2Au) == 12u && m172_t_rd32(tbox, 0x30u) == 56u, 1);
        ow_target_box_clear(tbox);
        expect_i("p180 target_box clear", tbox[0] == 0u, 1);
    }

    /* 180a-16..19: weapon_cooldown_tick, hud_ammo_format, hud_player_pos_update, burn_zone_check */
    {
        static uint8_t hud[0x4000];
        uint8_t w[0x20];
        int32_t pos[3] = {10, 0, 0};

        memset(w, 0, sizeof w);
        m172_t_wr16(w, 0x10u, 5u);
        ow_weapon_cooldown_tick(w, 8);
        expect_i("p180 weapon cooldown clamp 0", m172_t_rd16(w, 0x10u) == 0u, 1);
        m172_t_wr16(w, 8u, 10u); m172_t_wr16(w, 0xCu, 5u); m172_t_wr16(w, 0xEu, 4u);
        ow_weapon_cooldown_tick(w, 25); /* rem=15 -> capped to 9; ammo 4->5 */
        expect_i("p180 weapon regen cap",
                 m172_t_rd16(w, 0x18u) == 9u && m172_t_rd16(w, 0xEu) == 5u, 1);

        memset(hud, 0, sizeof hud);
        ow_hud_ammo_format(hud, 3, -42);
        expect_i("p180 hud_ammo_format neg",
                 strcmp((const char *)(hud + 0x26F0 + 0x28), "-42") == 0 &&
                 m172_t_rd32(hud, 0x26F0u + 0x200u) == 1u &&
                 m172_t_rd32(hud, 0x26F0u + 0x1FCu) == 5u &&
                 m172_t_rd32(hud, 0x24C8u + 0x58u) == 4u, 1);
        m172_t_wr32(hud, 0x26F0u + 0x200u, 0u);
        ow_hud_ammo_format(hud, 3, -42); /* unchanged early-out */
        expect_i("p180 hud_ammo_format unchanged",
                 m172_t_rd32(hud, 0x26F0u + 0x200u) == 0u, 1);

        m172_t_wr32(hud, 0x24B0u, (uint32_t)-10000);
        m172_t_wr16(hud, 0x24C4u, 77u);
        ow_hud_player_pos_update(hud, 320, 0, 0, &m180_ops);
        expect_i("p180 hud_player_pos sentinel skips speed",
                 m172_t_rd16(hud, 0x24C4u) == 77u && m172_t_rd32(hud, 0x24B0u) == 320u, 1);
        ow_hud_player_pos_update(hud, 640, 0, 0, &m180_ops);
        expect_i("p180 hud_player_pos speed",
                 m172_t_rd16(hud, 0x24C4u) == 120u, 1);

        memset(burns, 0, sizeof burns);
        burns[0x11] = 1u; burns[0x10] = 1u; m172_t_wr32(burns, 0x0Cu, 100u); burns[0x1C] = 4u;
        expect_i("p180 burn_zone_check hit",
                 ow_burn_zone_check(pos, burns, &m180_ops) == 5, 1);
    }

    /* 180b-1..5: hud_flag + input readers */
    {
        ow_hud_flag_set(1u, &hud_fl);
        expect_i("p180 hud_flag", ow_hud_flag_get(&hud_fl) == 1u, 1);
        memset(inp_hist, 0, sizeof inp_hist);
        m180_reset();
        m180_dev_k = 1; m180_dev_p = 2; m180_dev_j = 4;
        expect_i("p180 input_action_read act 7 -> dev_any",
                 ow_input_action_read(7, 0, 1, inp_hist, &m180_ops_rec) == 1u &&
                 ow_input_action_read(2, 0, 2, inp_hist, &m180_ops_rec) == 2u &&
                 inp_hist[2 * 8] == 2u, 1);
        m180_reset();
        m180_dev_k = 1; m180_dev_p = 2; m180_dev_j = 4;
        expect_i("p180 input_any_move_pressed all 3 OR",
                 ow_input_any_move_pressed(&m180_ops) == 7u &&
                 m180_count_va(0x4F3BB0u) == 1 && m180_count_va(0x4E6354u) == 1 &&
                 m180_count_va(0x4F37F0u) == 1, 1);
    }

    /* 180b-6..11: 4 kbd readers + player_angles_integrate + player_pos_integrate */
    {
        static uint8_t pb[0x400];
        memset(pb, 0, sizeof pb);
        memset(kbd_scr, 0, sizeof kbd_scr);
        pb[0x49] = 1u; m172_t_wr32(pb, 0xF4u, 300u); m172_t_wr32(pb, 0x74u, 100u); m172_t_wr32(pb, 0xCCu, 100u);
        ow_kbd_turn_read(pb, kbd_scr, &m180_ops);
        expect_i("p180 kbd_turn_read",
                 kbd_scr[1] == 1u && kbd_scr[0] == 0xFFu &&
                 (int32_t)m172_t_rd32(pb, 0x84u) == -10 && m172_t_rd16(pb, 0x262u) == 10u, 1);

        pb[0x47] = 1u; m172_t_wr32(pb, 0xECu, 100u);
        ow_kbd_walk_read(pb, kbd_scr, &m180_ops);
        expect_i("p180 kbd_walk_read",
                 kbd_scr[3] == 1u && (int32_t)m172_t_rd32(pb, 0x7Cu) == -10, 1);

        pb[0x4B] = 1u; m172_t_wr32(pb, 0xD8u, 50u); m172_t_wr32(pb, 0xF0u, 40u);
        ow_kbd_pitch_read(pb, kbd_scr);
        expect_i("p180 kbd_pitch_read clamp", m172_t_rd32(pb, 0x80u) == 40u, 1);

        pb[0x43] = 1u; pb[0x19] = 1u;
        ow_kbd_airborne_read(pb, kbd_scr, &m180_ops);
        expect_i("p180 kbd_airborne_read", pb[0x28] == 1u && m172_t_rd16(pb, 0x262u) == 20u, 1);

        /* player_angles_integrate: dt > 10 clamp & float32 (10/3) rounding & underwater >> 1 */
        memset(pb, 0, sizeof pb);
        m172_t_wr32(pb, 0x7Cu, 192u); /* 192 * (float)(10/3) * (1/64) = 9.99999976 -> trunc 9 -> >>1 = 4 */
        pb[0x07] = 1u; m180_dt_sec = 20.0f;
        ow_player_angles_integrate(pb, &m180_ops);
        expect_i("p180 angles_integrate dt>10 underwater",
                 m172_t_rd16(pb, 0x260u) == 4u, 1);

        /* player_pos_integrate: dead approach_i32/16 without mutating p+0x70/74 */
        memset(pb, 0, sizeof pb);
        pb[0x32] = 1u;
        m172_t_wr32(pb, 0x70u, 200u); /* approach(200,0,40)=160 -> /16 = 10 */
        m172_t_wr32(pb, 0x2BCu, 4096u);
        m172_t_wr32(pb, 0x2BCu + 16u, 4096u);
        m172_t_wr32(pb, 0x2BCu + 32u, 4096u);
        ow_player_pos_integrate(pb, kbd_scr, &m180_ops);
        expect_i("p180 pos_integrate dead preserves vel",
                 m172_t_rd32(pb, 0x254u) == 10u && m172_t_rd32(pb, 0x70u) == 200u, 1);
    }

    /* 180b-12..15: world_point_query, world_query_scale_get, player_slide_response, player_physics_collide */
    {
        uint8_t n12[0x20], n13[0x80], n8[0x80], qout[0x40];
        int32_t pos[3] = {10, 10, 10};
        uint8_t pb[0x400], obj[0x180];
        int32_t nrm[3] = {0, 0, 4096};
        int16_t sout[3];

        expect_i("p180 wpq scale", ow_world_query_scale_get(&wpq_scale) == 3, 1);

        /* world_point_query: type 12 scale shift -> type 13 trigger leaf + node_command */
        memset(wpq_root_obj, 0, sizeof wpq_root_obj);
        memset(n12, 0, sizeof n12);
        memset(n13, 0, sizeof n13);
        n12[0] = 12u; m172_t_wr16(n12, 4u, 2u); m172_t_wr16(n12, 6u, 1u);
        m172_t_wr32(n12, 8u, (uint32_t)(uintptr_t)n13);
        n13[0] = 13u; m172_t_wr16(n13, 2u, 0x1644u); n13[4] = 3u; n13[5] = 7u; n13[6] = 2u;
        m172_t_wr32(n13, 8u, 0x2222u); m172_t_wr32(n13, 0xCu, 99u);
        m172_t_wr32(n13, 0x34u, 1u); m172_t_wr32(n13, 0x38u, 1u); m172_t_wr32(n13, 0x3Cu, 1u);
        m172_t_wr32(wpq_root_obj, 0x160u, (uint32_t)(uintptr_t)n12);
        m180_reset();
        ow_world_point_query(pos, qout, &g, &m180_ops);
        expect_i("p180 wpq type 12->13 emit+cmd",
                 m172_t_rd32(qout, 0u) == 1u && m172_t_rd16(qout, 4u) == 0x1644u &&
                 m172_t_rd16(qout, 6u) == 7u && m172_t_rd32(qout, 8u) == 99u &&
                 m180_count_va(0x4DF204u) == 1, 1);

        /* type 8 solid blocker aborts traversal */
        memset(n8, 0, sizeof n8);
        n8[0] = 8u; n8[4] = 3u; n8[5] = (uint8_t)-2; n8[7] = 0u;
        m172_t_wr32(n8, 0x34u, 1u); m172_t_wr32(n8, 0x38u, 1u); m172_t_wr32(n8, 0x3Cu, 1u);
        m172_t_wr32(wpq_root_obj, 0x160u, (uint32_t)(uintptr_t)n8);
        ow_world_point_query(pos, qout, &g, &m180_ops);
        expect_i("p180 wpq type 8 solid stop", m172_t_rd32(qout, 0u) == 0u, 1);

        /* player_slide_response: ny==0, h==0 clamped to 1 */
        memset(pb, 0, sizeof pb);
        pb[0x23] = 1u; m172_t_wr32(pb, 0x74u, 100u); m172_t_wr32(pb, 0xBCu, 100u);
        ow_player_slide_response(pb, nrm, sout, &m180_ops);
        expect_i("p180 slide_response",
                 sout[1] == (110 - 0x400) && sout[2] == -110, 1);

        /* player_physics_collide: anub05 water + floor hit 4 fall damage + hits[3].nz glider pitch quirk */
        memset(pb, 0, sizeof pb);
        memset(obj, 0, sizeof obj);
        memset(m180_world, 0, sizeof m180_world);
        memcpy(m180_world, "anub05", 7u);
        m172_t_wr32(pb, 0xF8u, (uint32_t)(uintptr_t)obj);
        pb[0x05] = 1u; pb[0x19] = 1u;
        m172_t_wr32(pb, 0x78u, (uint32_t)-2350); /* fall dmg = -((-2350*100/235)/16) = 62 */
        m172_t_wr32(pb, 0x25Cu, 500u);
        m180_reset();
        m180_use_qres_fill = 1;
        m172_t_wr32(m180_qres_fill, 0u, 1u);
        m172_t_wr16(m180_qres_fill, 4u, 0x1644u);
        m172_t_wr32(m180_hits_fill, 0x84u, 1u); /* floor hit 4 */
        m172_t_wr32(m180_hits_fill, 0x90u, (uint32_t)-4096); /* hits[4].nz < -0x800 */
        m172_t_wr32(m180_hits_fill, 0x70u, 200u); /* hits[3].nz > 0x71 quirk! */
        m180_terr_found = 1u; m180_terr_z = 600; m180_terr_nz = -4096;
        ow_player_physics_collide(pb, &g, &m180_ops);
        expect_i("p180 physics anub05+fall+hits3_nz",
                 pb[0x07] == 1u && m180_count_va(0x4E7EA8u) == 1 &&
                 m180_count_va(0x4D4DECu) == 1 &&
                 pb[0x39] == 62u && pb[0x19] == 0u &&
                 m172_t_rd32(pb, 0x7Cu) == 0xB40u, 1);
    }

    /* 180b-16: player_anim_posture_step — 0x29 prev==0xA->2 quirk, idle fidget voice, underwater >>=1 */
    {
        uint8_t pb[0x320];
        memset(pb, 0, sizeof pb);
        memset(m180_rec, 0, sizeof m180_rec);
        pb[0x24C] = 0x0Au; pb[0x29] = 1u; pb[0x07] = 1u;
        m172_t_wr16(pb, 0x66u, 500u);
        m180_reset();
        ow_player_anim_posture_step(pb, &g, &m180_ops);
        expect_i("p180 anim 0x29 prev=0xA->2 & underwater>>1",
                 pb[0x24C] == 2u && pb[0x08] == 1u &&
                 m172_t_rd32(pb, 0x248u) == 4u && m180_count_va(0x414E88u) == 1, 1);

        /* Idle fidget >= 0x1C20 -> case 4 gender 0 plays 0x22 */
        memset(pb, 0, sizeof pb);
        m172_t_wr16(pb, 0x64u, 0x1C20u); m172_t_wr16(pb, 0x66u, 0x1C00u);
        fidget_idx = 3; m180_reset(); m180_rand_val = 0; /* 3 + 0 + 1 = 4 */
        ow_player_anim_posture_step(pb, &g, &m180_ops);
        expect_i("p180 anim idle fidget voice 0x22",
                 pb[0x24C] == 0x19u && m180_count_va(0x487A10u) == 1 &&
                 m180_log_a0[m180_find_va(0x487A10u)] == 0x22, 1);
    }
}

/* ============================================================================
 * Batch 181 tests: 0x452244, 0x41EFD4, 0x428980, 0x46E974, 0x47117C, 0x433F70
 * ============================================================================ */
static uint32_t m181_va[256];
static int32_t m181_eax[256], m181_edx[256], m181_ebx[256], m181_ecx[256];
static int32_t m181_s0[256], m181_s1[256], m181_s2[256], m181_s4[256];
static int m181_n;
static int m181_vc_n;
static int32_t m181_vc_a1, m181_vc_dmg, m181_vc_ht;

static uint8_t m181_players[8 * 0x48E4];
static uint8_t m181_world[0x4400];
static uint8_t m181_pickup[0xA0];
static uint8_t m181_target_actor[0x40];
static uint8_t m181_proj_node[0x120];
static uint8_t m181_cam_obj[0x120];
static uint8_t m181_pobj[0x120];
static int32_t m181_cam_pos[3];
static int32_t m181_cam_mat[9];
static uint8_t m181_net_mgr[0x40];
static uint8_t m181_live_u[4][0x180];
static uint8_t *m181_live_ptrs[4];

static int32_t m181_d94f8_ret;
static int32_t m181_net_active;
static int32_t m181_net_host;
static int32_t m181_net_mode;
static int32_t m181_net_rule0;
static int32_t m181_net_rule1;
static int32_t m181_net_score_lim;
static int32_t m181_net_time_lim;
static int32_t m181_dt_ticks;
static float m181_dt_sec;
static uint32_t m181_time_ms;
static int32_t m181_rand_val;
static int32_t m181_rand_calls;
static const char *m181_player_name;
static int32_t m181_burn_ret;
static int32_t m181_pickup_near;
static int32_t m181_pickup_take_ret;
static int32_t m181_target_scan_ret;
static int32_t m181_target_val_ret;
static int32_t m181_hud_flag_ret;
static int32_t m181_fire_ret;
static int32_t m181_action_down[128];
static int32_t m181_action_edge[128];
static int32_t m181_team_score[8];
static int32_t m181_last_4e1af8[3];
static int32_t m181_tick_ctr;
static int32_t m181_any_key_down;
static int32_t m181_weap_empty[7];
static int32_t m181_swarm_cont_ret;
static int32_t m181_mp_glider_allow;
static int32_t m181_mp_respawns_left;
static int32_t m181_end_queued;
static int32_t m181_mp_lms_flag;
static int32_t m181_mp_wipe_flag;
static int32_t m181_mp_timer_rem;
static int32_t m181_cheat_enabled;
static int32_t m181_ffa_score[8];
static int32_t m181_dist_ret;
static int32_t m181_fps_ret;
static int32_t m181_smear_carrier;
static uint8_t m181_pobj160[0x40];
static uint8_t m181_shadow_obj[0x120];
static int32_t m181_tpos_buf[3];
static uint8_t m181_target_name_buf[32];

static void m181_reset(void)
{
    m181_n = 0;
    m181_vc_n = 0;
    m181_vc_a1 = m181_vc_dmg = m181_vc_ht = 0;
    m181_rand_calls = 0;
    memset(m181_last_4e1af8, 0, sizeof m181_last_4e1af8);
}

static int m181_count_va(uint32_t va)
{
    int i, c = 0;
    for (i = 0; i < m181_n; i++)
        if (m181_va[i] == va) c++;
    return c;
}

static int m181_find_va(uint32_t va)
{
    int i;
    for (i = 0; i < m181_n; i++)
        if (m181_va[i] == va) return i;
    return -1;
}

static float m181_frame_dt_sec(void)
{
    return m181_dt_sec;
}

static uint32_t m181_time_get_ms(void)
{
    return m181_time_ms;
}

static void m181_vcall08(void *actor, int32_t a1, int32_t dmg, int32_t hit_type,
                         void *dir)
{
    (void)actor; (void)dir;
    m181_vc_n++;
    m181_vc_a1 = a1;
    m181_vc_dmg = dmg;
    m181_vc_ht = hit_type;
}

static int32_t m181_call_regs(uint32_t addr, ow_cb_args *a)
{
    if (m181_n < 256) {
        m181_va[m181_n] = addr;
        m181_eax[m181_n] = a->eax;
        m181_edx[m181_n] = a->edx;
        m181_ebx[m181_n] = a->ebx;
        m181_ecx[m181_n] = a->ecx;
        m181_s0[m181_n] = a->stack[0];
        m181_s1[m181_n] = a->stack[1];
        m181_s2[m181_n] = a->stack[2];
        m181_s4[m181_n] = a->stack[4];
        m181_n++;
    }
    switch (addr) {
    case 0x4D94F8u: return m181_d94f8_ret;
    case 0x472714u: return (int32_t)(uintptr_t)m181_players;
    case 0x47271Cu: return (int32_t)(uintptr_t)(m181_players + (size_t)a->eax * 0x48E4u);
    case 0x46E4C0u: return (int32_t)(uintptr_t)(m181_players + (size_t)a->eax * 0x48E4u + 0x44u);
    case 0x4E1D00u: return (int32_t)(uintptr_t)m181_cam_pos;
    case 0x4E1D20u: return (int32_t)(uintptr_t)m181_cam_mat;
    case 0x4A8B10u: return (int32_t)(uintptr_t)m181_proj_node;
    case 0x455578u: return m181_net_active;
    case 0x4555D0u: return m181_net_host;
    case 0x4556F8u: return m181_net_mode;
    case 0x45576Cu: return m181_net_rule0;
    case 0x455770u: return m181_net_rule1;
    case 0x455774u:
    case 0x455790u: return m181_net_score_lim;
    case 0x455630u: return 1;
    case 0x45577Cu: return m181_net_time_lim;
    case 0x4555F0u: return 1;
    case 0x4555DCu: return (int32_t)(uintptr_t)m181_player_name;
    case 0x4843D4u: return (int32_t)(uintptr_t)m181_world;
    case 0x4CC53Cu: return m181_dt_ticks;
    case 0x4CC544u: return (m181_fps_ret > 0) ? m181_fps_ret : 30;
    case 0x4CC55Cu: return m181_tick_ctr;
    case 0x4CDC6Cu: return m181_any_key_down;
    case 0x4753F0u: {
        int32_t sidx = (int32_t)(((uintptr_t)(uint32_t)a->eax - (uintptr_t)(m181_players + 0x40Cu)) / 0x38u);
        if (sidx >= 0 && sidx < 7) return m181_weap_empty[sidx];
        return 0;
    }
    case 0x4753BCu: return m181_swarm_cont_ret;
    case 0x457000u: return m181_mp_glider_allow;
    case 0x4557B0u: return m181_mp_respawns_left;
    case 0x4843C4u: return m181_end_queued;
    case 0x455454u: return m181_mp_lms_flag;
    case 0x4554BCu: return m181_mp_wipe_flag;
    case 0x486F34u: return m181_mp_timer_rem;
    case 0x420254u: return m181_cheat_enabled;
    case 0x436BECu: return (a->eax >= 0 && a->eax < 8) ? m181_ffa_score[a->eax] : 0;
    case 0x4555C4u: return 4;
    case 0x4117E8u: return 4;
    case 0x4C68B8u: return m181_dist_ret;
    case 0x456FD8u: return m181_smear_carrier;
    case 0x4C6404u: return a->edx;
    case 0x4C6610u: {
        int32_t *dst = (int32_t *)(uintptr_t)(uint32_t)a->ebx;
        const int32_t *src = (const int32_t *)(uintptr_t)(uint32_t)a->edx;
        if (dst != NULL && src != NULL) {
            dst[0] = src[0]; dst[1] = src[1]; dst[2] = src[2];
        }
        return 0;
    }
    case 0x4E0610u: return 320;
    case 0x4E0630u: return 240;
    case 0x4C65D9u:
    case 0x506B0Cu: m181_rand_calls++; return m181_rand_val;
    case 0x4CDC84u:
        if (a->eax >= 0 && a->eax < 128) return m181_action_edge[a->eax];
        return 0;
    case 0x4CDCF8u:
        if (a->eax >= 0 && a->eax < 128) return m181_action_down[a->eax];
        return 0;
    case 0x4D9BB4u:
        if (a->stack[2] != 0) {
            char *dst = (char *)(uintptr_t)(uint32_t)a->stack[2];
            dst[0] = 'S'; dst[1] = '\0';
        }
        return 1;
    case 0x433A14u: return m181_burn_ret;
    case 0x46E2B0u: return m181_pickup_near ? (int32_t)(uintptr_t)m181_pickup : 0;
    case 0x473B9Cu: return m181_pickup_take_ret;
    case 0x436554u: return m181_target_scan_ret;
    case 0x44F21Cu: return m181_target_val_ret;
    case 0x436740u: return (int32_t)(uintptr_t)m181_target_actor;
    case 0x4371F4u: return m181_hud_flag_ret;
    case 0x475418u:
    case 0x475628u: return m181_fire_ret;
    case 0x436E08u:
        return (a->eax >= 0 && a->eax < 8) ? m181_team_score[a->eax] : 0;
    case 0x4E1AF8u:
        if (a->eax != 0) {
            const int32_t *v = (const int32_t *)(uintptr_t)(uint32_t)a->eax;
            m181_last_4e1af8[0] = v[0];
            m181_last_4e1af8[1] = v[1];
            m181_last_4e1af8[2] = v[2];
        }
        return 0;
    case 0x439344u: return (int32_t)(uintptr_t)m181_proj_node;
    case 0x4E182Cu: return (int32_t)(uintptr_t)m181_cam_obj;
    case 0x4C650Cu: {
        int32_t cur = a->eax, tgt = a->edx, step = a->ebx;
        if (cur < tgt) return (cur + step > tgt) ? tgt : cur + step;
        if (cur > tgt) return (cur - step < tgt) ? tgt : cur - step;
        return cur;
    }
    default:
        return 0;
    }
}

static const ow_close181_ops m181_ops = {
    m181_call_regs, m181_frame_dt_sec, m181_vcall08, m181_time_get_ms
};

static void mission181_cases(void)
{
    ow_close181_globals g;
    int32_t action_gate = 0, cheat_flags[66], saved_sig = 0, lobby_open = 0;
    uint8_t *players_ptr = m181_players;
    uint8_t cam_latch[4];
    int32_t hud_latch = 1, cheat31_latch = 1, cam_idx = 0, cam_mode = 0;
    uint8_t hud_vis = 1u;
    uint16_t glider_latch = 1u;
    int32_t mp_timer_on = 0, mp_timer_val = 0, mp_done[8], mp_score[8];
    uint32_t sound_obj = 0x1234u, voice_obj = 0x5678u;
    uint8_t death_flag = 0u, fall_snd = 0u;
    uint32_t respawn_t0 = 0u, respawn_now = 0u, respawn_dt = 0u;
    int32_t sig_scale = 0, saved_suit = 0, order_ack = 0, order_sel = 0, order_latch = 1;
    uint8_t snd_req[0x100], kbd_scr[0x60];
    int32_t hud_tog_latch = 1, light_latch = 1, sex_latch = 1;
    double d50 = 50.0, d001 = 0.01, d095 = 0.95;
    uint8_t str_handle[8];
    int i;

    memset(&g, 0, sizeof g);
    memset(cheat_flags, 0, sizeof cheat_flags);
    memset(cam_latch, 0, sizeof cam_latch);
    cam_latch[0] = 1u; cam_latch[1] = 1u;
    memset(mp_done, 0, sizeof mp_done);
    memset(mp_score, 0, sizeof mp_score);
    memset(snd_req, 0, sizeof snd_req);
    memset(kbd_scr, 0, sizeof kbd_scr);
    memset(str_handle, 0, sizeof str_handle);
    for (i = 0; i < 4; i++) {
        memset(m181_live_u[i], 0, sizeof m181_live_u[i]);
        m181_live_ptrs[i] = m181_live_u[i];
    }

    g.action_gate_527b34 = &action_gate;
    g.cheat_flags_647418 = cheat_flags;
    g.saved_sig_647520 = &saved_sig;
    g.players_ptr_647524 = &players_ptr;
    g.lobby_open_71f278 = &lobby_open;
    g.net_mgr_71bed4 = m181_net_mgr;
    g.str_handle_12b20f8 = str_handle;
    g.str_gizmo_on_520a00 = "GIZMO_ON";
    g.str_lynden_on_520a1f = "LYNDEN_ON";
    g.str_jon_on_520a4d = "JON_ON";
    g.str_gizmo_off_520a79 = "GIZMO_OFF";
    g.str_lynden_off_520a98 = "LYNDEN_OFF";
    g.str_jon_off_520ac6 = "JON_OFF";
    g.cam_latch_527c3c = cam_latch;
    g.hud_latch_527c38 = &hud_latch;
    g.hud_vis_64b1d8 = &hud_vis;
    g.glider_latch_527c34 = &glider_latch;
    g.cheat31_latch_527c40 = &cheat31_latch;
    g.cam_idx_64af3c = &cam_idx;
    g.cam_mode_64af40 = &cam_mode;
    g.mp_timer_on_64b5f8 = &mp_timer_on;
    g.mp_timer_val_64b5f4 = &mp_timer_val;
    g.mp_done_656d4c = mp_done;
    g.mp_score_656d6c = mp_score;
    g.sound_obj_a045a4 = &sound_obj;
    g.wav_520d44 = "w0"; g.wav_520d60 = "w1"; g.wav_520d7c = "w2";
    g.wav_520d98 = "w3"; g.wav_520db4 = "w4"; g.wav_520dd0 = "w5";
    g.wav_520dec = "w6"; g.wav_520e08 = "w7"; g.wav_520e24 = "w8";
    g.wav_520e40 = "w9"; g.wav_520e5c = "w10"; g.wav_520e78 = "w11";
    g.wav_520e94 = "w12";
    g.players_72365c = m181_players;
    g.death_flag_723658 = &death_flag;
    g.fall_snd_723659 = &fall_snd;
    g.respawn_t0_748500 = &respawn_t0;
    g.respawn_now_748504 = &respawn_now;
    g.respawn_dt_7484fc = &respawn_dt;
    g.sig_scale_748508 = &sig_scale;
    g.saved_suit_748510 = &saved_suit;
    g.order_ack_748514 = &order_ack;
    g.order_sel_748518 = &order_sel;
    g.order_latch_5292c0 = &order_latch;
    g.msg_full_747f7c = "FULL";
    g.msg_shield_747dfc = "SHLD";
    g.msg_cloak_747d7c = "CLOK";
    g.snd_req_fa265c = snd_req;
    g.voice_obj_135638c = &voice_obj;
    g.dbl_50_522074 = &d50;
    g.dbl_001_52207c = &d001;
    g.dbl_095_522084 = &d095;
    g.hud_toggle_latch_527b40 = &hud_tog_latch;
    g.light_latch_527b38 = &light_latch;
    g.sex_latch_527b3c = &sex_latch;
    g.str_sex_520c20 = "Snip,snip. OUCH! Sex Change!";
    g.kbd_scratch_648898 = kbd_scr;
    g.live_units_71b878 = m181_live_ptrs;

    /* 181-1: unit_stats_init_by_type (0x452244) */
    {
        static const int32_t sample_ids[6] = {
            0x0064, 0x03E8, 0x0456, 0x0474, 0x04BA, 0x13C4
        };
        static const uint16_t sample_hp[6] = { 50u, 20u, 15u, 240u, 25u, 105u };
        static const uint16_t sample_arm[6] = { 2u, 2u, 0u, 10u, 2u, 8u };
        static const uint16_t sample_code[6] = { 0x14u, 0x00u, 0x0Fu, 0x21u, 0x07u, 0x1Du };
        int k;
        for (k = 0; k < 6; k++) {
            memset(m181_live_u[1], 0x5Au, sizeof m181_live_u[1]);
            ow_unit_stats_init_by_type(1, sample_ids[k], m181_live_ptrs);
            expect_i("c181 unit_stats sample",
                     m172_t_rd16(m181_live_u[1], 0x20u) == sample_hp[k] &&
                     m172_t_rd16(m181_live_u[1], 0x22u) == sample_hp[k] &&
                     m172_t_rd16(m181_live_u[1], 0xC8u) == sample_arm[k] &&
                     m172_t_rd16(m181_live_u[1], 0x148u) == sample_code[k], 1);
        }
        memset(m181_live_u[2], 0x33u, sizeof m181_live_u[2]);
        ow_unit_stats_init_by_type(2, 0x0455, m181_live_ptrs);
        ow_unit_stats_init_by_type(2, 0x13C5, m181_live_ptrs);
        expect_i("c181 unit_stats unknown untouched",
                 m172_t_rd16(m181_live_u[2], 0x20u) == 0x3333u &&
                 m172_t_rd16(m181_live_u[2], 0x148u) == 0x3333u, 1);
    }

    /* 181-2: action_cheat_dispatch (0x41EFD4) */
    {
        int id;
        memset(m181_players, 0, sizeof m181_players);
        m181_players[3 * 0x48E4 + 0x10] = 1u; /* local slot = 3 */

        /* Entry gate (0, 0) -> 0 without playing sound */
        m181_d94f8_ret = 0; action_gate = 0; m181_reset();
        expect_i("c181 cheat gate closed", ow_action_cheat_dispatch(1, &g, &m181_ops), 0);
        expect_i("c181 cheat gate closed calls", m181_n, 1);

        /* Out of range -1 and 33 */
        m181_d94f8_ret = 1; action_gate = 0; m181_net_active = 0; m181_reset();
        expect_i("c181 cheat oob -1", ow_action_cheat_dispatch(-1, &g, &m181_ops), 1);
        expect_i("c181 cheat oob 33", ow_action_cheat_dispatch(33, &g, &m181_ops), 1);
        expect_i("c181 cheat oob no hud", m181_count_va(0x4740E4u), 0);

        /* Sweep all 33 IDs in SP with F[28]=1 and lobby=1, both ON and OFF */
        action_gate = 1; m181_d94f8_ret = 0; m181_net_active = 0; m181_net_host = 1;
        lobby_open = 1; m181_player_name = "Hangman";
        memset(cheat_flags, 0, sizeof cheat_flags);
        cheat_flags[28] = 1;
        for (id = 0; id <= 32; id++) {
            if (id == 28) continue;
            m181_reset();
            (void)ow_action_cheat_dispatch(id, &g, &m181_ops);
            (void)ow_action_cheat_dispatch(id, &g, &m181_ops);
        }
        /* Specific Case 14 call order: 0x4740E4 before 0x473988/0x47399C */
        cheat_flags[14] = 0; m181_reset();
        (void)ow_action_cheat_dispatch(14, &g, &m181_ops);
        expect_i("c181 cheat14 ON order",
                 cheat_flags[14] == 1 && m181_find_va(0x4740E4u) >= 0 &&
                 m181_find_va(0x473988u) > m181_find_va(0x4740E4u), 1);
        m181_reset();
        (void)ow_action_cheat_dispatch(14, &g, &m181_ops);
        expect_i("c181 cheat14 OFF order",
                 cheat_flags[14] == 0 && m181_find_va(0x47399Cu) > m181_find_va(0x4740E4u), 1);

        /* Case 16 SNIPSNIP flips +0x46 after HUD and resets F[16]=0 */
        m181_players[3 * 0x48E4 + 0x46] = 0u;
        m181_reset();
        (void)ow_action_cheat_dispatch(16, &g, &m181_ops);
        expect_i("c181 cheat16 flip+clear",
                 m181_players[3 * 0x48E4 + 0x46] == 1u && cheat_flags[16] == 0 &&
                 m181_eax[m181_find_va(0x4740E4u)] ==
                 (int32_t)(uintptr_t)(m181_players + 3 * 0x48E4), 1);

        /* Case 28 DASBAK POWER ON/OFF in MP lobby: F[61..65] cleared + 0x4DC1B0 + 0x4DC328 */
        m181_net_active = 1; m181_net_host = 1; m181_d94f8_ret = 0;
        action_gate = 1; lobby_open = 1; cheat_flags[28] = 0;
        m181_reset();
        (void)ow_action_cheat_dispatch(28, &g, &m181_ops);
        expect_i("c181 cheat28 MP ON",
                 cheat_flags[28] == 1 && m181_count_va(0x4DC1B0u) == 1 &&
                 m181_count_va(0x4DC328u) == 1 &&
                 m181_ebx[m181_find_va(0x4DC328u)] == 1, 1);
        for (i = 61; i < 66; i++) cheat_flags[i] = 9;
        m181_reset();
        (void)ow_action_cheat_dispatch(28, &g, &m181_ops);
        expect_i("c181 cheat28 MP OFF clears F[61..65]",
                 cheat_flags[28] == 0 && cheat_flags[61] == 0 && cheat_flags[65] == 0 &&
                 m181_ebx[m181_find_va(0x4DC328u)] == 0, 1);

        /* Case 30 BIGBROTHER ON/OFF string pointers & NULL name safety */
        cheat_flags[28] = 1; cheat_flags[30] = 0;
        m181_player_name = "Thrasher"; m181_reset();
        (void)ow_action_cheat_dispatch(30, &g, &m181_ops);
        expect_i("c181 cheat30 ON Thrasher",
                 cheat_flags[30] == 1 && m181_count_va(0x4740E4u) == 1 &&
                 m181_edx[m181_find_va(0x4740E4u)] == (int32_t)(uintptr_t)g.str_lynden_on_520a1f, 1);
        m181_player_name = "Kirk"; m181_reset();
        (void)ow_action_cheat_dispatch(30, &g, &m181_ops);
        expect_i("c181 cheat30 OFF Kirk",
                 cheat_flags[30] == 0 && m181_count_va(0x4740E4u) == 1 &&
                 m181_edx[m181_find_va(0x4740E4u)] == (int32_t)(uintptr_t)g.str_jon_off_520ac6, 1);
        m181_player_name = NULL; m181_reset();
        (void)ow_action_cheat_dispatch(30, &g, &m181_ops);
        expect_i("c181 cheat30 NULL safe", m181_count_va(0x4740E4u), 0);

        /* Case 32 DEREK7 ON/OFF loads 0x7BA */
        cheat_flags[32] = 0; m181_reset();
        (void)ow_action_cheat_dispatch(32, &g, &m181_ops);
        expect_i("c181 cheat32 ON",
                 cheat_flags[32] == 1 && m181_s1[m181_find_va(0x4D9BB4u)] == 0x7BA, 1);
    }

    /* 181-3: player_body_control_tick (0x428980) -- 28 targeted cases */
    {
        uint8_t *p = m181_players;
        uint8_t *body = p + 0x44u;
        memset(m181_players, 0, sizeof m181_players);
        memset(m181_pobj, 0, sizeof m181_pobj);
        memset(m181_shadow_obj, 0, sizeof m181_shadow_obj);
        memset(m181_action_down, 0, sizeof m181_action_down);
        memset(m181_action_edge, 0, sizeof m181_action_edge);
        memset(kbd_scr, 0, sizeof kbd_scr);
        m181_dt_ticks = 1; m181_dt_sec = 0.04f; m181_net_active = 0;
        m181_tick_ctr = 0; m181_any_key_down = 0;
        p[0x10] = 1u;
        body[0x23] = 1u;
        m172_t_wr32(body, 0xD0u, 0x4B0u);
        body[0x39] = 12u;
        body[0x07] = 1u;
        m181_action_down[0x26] = 1;
        m181_action_down[0x27] = 1;
        m181_rand_val = 0;
        m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #1 walk+fall+bubble+phys",
                 body[0x46] == 1u && body[0x45] == 1u &&
                 m181_vc_n == 1 && m181_vc_a1 == 0x64 &&
                 m181_count_va(0x42B9D4u) == 1 && m181_count_va(0x42BBCCu) == 1 &&
                 m181_count_va(0x42F8E0u) == 1 && m181_count_va(0x416434u) == 1 &&
                 m181_count_va(0x431E0Cu) == 1, 1);

        /* #2 Bitwise underwater bubble quirk: body[7]=2 does NOT trigger bubble */
        body[0x07] = 2u; body[0x39] = 0u;
        m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #2 underwater bit0 quirk", m181_count_va(0x431E0Cu), 0);

        /* #3 Local forward run (body[0x41]=1, body[0x3A]=0 -> approaches 0xC0) */
        memset(body, 0, 0x3A0u);
        memset(m181_action_down, 0, sizeof m181_action_down);
        memset(m181_action_edge, 0, sizeof m181_action_edge);
        m172_t_wr32(body, 0xBCu, 300u); m172_t_wr32(body, 0xC0u, 800u);
        m172_t_wr32(body, 0xC4u, 400u); m172_t_wr32(body, 0xC8u, 500u);
        m172_t_wr32(body, 0xCCu, 1200u); m172_t_wr32(body, 0xD0u, 0x4B0u);
        m181_action_down[0x22] = 1; /* forward -> body[0x41] */
        m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #3 forward run accel",
                 body[0x24] == 1u && body[0x23] == 0u && m172_t_rd32(body, 0x74u) > 0u, 1);

        /* #4 Local forward walk mode (body[0x3A]=1 -> approaches 0xBC, sets body[0x23]=1) */
        m172_t_wr32(body, 0x74u, 0u);
        m181_action_edge[0x2F] = 1; /* walk modifier -> body[0x3A] */
        m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #4 forward walk mode",
                 body[0x23] == 1u && body[0x24] == 0u && m172_t_rd32(body, 0x74u) > 0u, 1);

        /* #5 Local backward run (body[0x42]=1 -> negative vy, sets body[0x25]=1) */
        memset(m181_action_down, 0, sizeof m181_action_down);
        memset(m181_action_edge, 0, sizeof m181_action_edge);
        m172_t_wr32(body, 0x74u, 0u);
        m181_action_down[0x23] = 1; /* backward -> body[0x42] */
        m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #5 backward run",
                 body[0x25] == 1u && (int32_t)m172_t_rd32(body, 0x74u) < 0, 1);

        /* #6 Forward release triggers brake flag body[0x1E]=1 and decels vy toward 0 */
        memset(m181_action_down, 0, sizeof m181_action_down);
        memset(m181_action_edge, 0, sizeof m181_action_edge);
        body[0x24] = 1u; m172_t_wr32(body, 0x74u, 200u);
        m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #6 release brake decel",
                 body[0x1E] == 1u && body[0x24] == 0u && m172_t_rd32(body, 0x74u) < 200u, 1);

        /* #7 Airborne forward pitch tilt (body[0x19]=1, alt>0x140 -> 0x23C moves negative) */
        body[0x19] = 1u; m172_t_wr32(body, 0x2ECu, 0x200u); m172_t_wr32(body, 0x23Cu, 0u);
        m181_action_down[0x22] = 1;
        m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #7 airborne forward tilt", (int32_t)m172_t_rd32(body, 0x23Cu) < 0, 1);

        /* #8 Airborne strafe left rolls body[0x262] and increments 0x5C counter */
        memset(m181_action_down, 0, sizeof m181_action_down);
        body[0x19] = 1u; body[0x26] = 0u; body[0x27] = 0u;
        m172_t_wr16(body, 0x5Au, 0u); m172_t_wr16(body, 0x5Cu, 0u);
        m172_t_wr32(body, 0x70u, 0u); m172_t_wr16(body, 0x262u, 0u);
        m181_action_down[0x27] = 1; /* -> body[0x45] */
        m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #8 airborne strafe left",
                 body[0x27] == 1u && (int32_t)m172_t_rd32(body, 0x70u) > 0 &&
                 (int16_t)m172_t_rd16(body, 0x262u) < 0, 1);

        /* #9 Airborne strafe right rolls positive and sets body[0x26]=1 */
        memset(m181_action_down, 0, sizeof m181_action_down);
        body[0x19] = 1u; body[0x26] = 0u; body[0x27] = 0u;
        m172_t_wr16(body, 0x5Au, 0u); m172_t_wr16(body, 0x5Cu, 0u);
        m172_t_wr32(body, 0x70u, 0u); m172_t_wr16(body, 0x262u, 0u);
        m181_action_down[0x26] = 1; /* -> body[0x46] */
        m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #9 airborne strafe right",
                 body[0x26] == 1u && (int32_t)m172_t_rd32(body, 0x70u) < 0 &&
                 (int16_t)m172_t_rd16(body, 0x262u) > 0, 1);

        /* #10 Key 0x61 180-degree quick-turn activates & expires > 0x64 */
        memset(m181_action_down, 0, sizeof m181_action_down);
        body[0x2A] = 0u; body[0x265] = 0u;
        m181_action_edge[0x61] = 1; m181_dt_ticks = 2;
        m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #10 quick turn start",
                 body[0x2A] == 1u && body[0x265] == 8u && m172_t_rd16(body, 0x68u) == 2u, 1);
        m181_action_edge[0x61] = 0; m172_t_wr16(body, 0x68u, 0x64u);
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #11 quick turn expiry", body[0x2A] == 0u, 1);

        /* #12 Jetpack thrust burns dt fuel, plays 0x52, sets body[0x18]=1, accelerates vz */
        m172_t_wr16(body, 0x56u, 340u); m172_t_wr16(body, 0x58u, 100u);
        m172_t_wr32(body, 0x78u, 0u); body[0x18] = 0u; body[0x32] = 0u;
        m181_action_edge[0x2E] = 1; /* jumpjet -> body[0x3B] */
        m181_dt_ticks = 2; m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #12 jetpack thrust+fuel",
                 body[0x18] == 1u && m172_t_rd16(body, 0x58u) == 98u &&
                 (int32_t)m172_t_rd32(body, 0x78u) > 0 && m181_count_va(0x4AE6B4u) >= 1, 1);

        /* #13 Jetpack off stops sound 0x52, recharges on ground (tick&1), applies gravity airborne */
        memset(m181_action_down, 0, sizeof m181_action_down);
        memset(m181_action_edge, 0, sizeof m181_action_edge);
        body[0x18] = 1u; body[0x19] = 1u; m172_t_wr32(body, 0x2ECu, 0u);
        m172_t_wr32(body, 0x25Cu, 500u); m172_t_wr32(body, 0x2F0u, 0u);
        m172_t_wr32(body, 0x78u, 0u); m172_t_wr16(body, 0x58u, 98u);
        m181_tick_ctr = 1; m181_dt_ticks = 2; m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #13 jet off+ground recharge+grav",
                 body[0x18] == 0u && m172_t_rd16(body, 0x58u) == 100u &&
                 (int32_t)m172_t_rd32(body, 0x78u) == -0x40 && m181_count_va(0x4AE940u) >= 1, 1);

        /* #14 Jetpack infinite-fuel cheat body[0x17]=1 thrusts even when fuel==0 */
        m172_t_wr16(body, 0x58u, 0u); body[0x17] = 1u; m172_t_wr32(body, 0x78u, 0u);
        m181_action_edge[0x2E] = 1; m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #14 jet infinite fuel cheat",
                 body[0x18] == 1u && m172_t_rd16(body, 0x58u) == 0u &&
                 (int32_t)m172_t_rd32(body, 0x78u) > 0, 1);
        body[0x17] = 0u;

        /* #15 Glider thrust consumes dt>>1 fuel and accelerates toward 0xCC */
        memset(body, 0, 0x3A0u);
        memset(m181_action_down, 0, sizeof m181_action_down);
        memset(m181_action_edge, 0, sizeof m181_action_edge);
        body[0x05] = 1u; body[0x19] = 1u; m172_t_wr32(body, 0xCCu, 1200u);
        m172_t_wr32(body, 0xD0u, 0x4B0u); m172_t_wr32(body, 0xF4u, 200u);
        m172_t_wr16(body, 0x56u, 340u); m172_t_wr16(body, 0x58u, 100u);
        m172_t_wr32(body, 0x74u, 500u); m172_t_wr32(body, 0x25Cu, 5000u);
        m181_action_edge[0x2E] = 1; m181_dt_ticks = 2; m181_tick_ctr = 1; m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #15 glider thrust half-fuel",
                 body[0x18] == 1u && m172_t_rd16(body, 0x58u) == 99u &&
                 m172_t_rd32(body, 0x74u) > 500u, 1);

        /* #16 Glider dive (pitch > 0x71) accelerates without thrust */
        memset(m181_action_down, 0, sizeof m181_action_down);
        memset(m181_action_edge, 0, sizeof m181_action_edge);
        body[0x18] = 0u; m172_t_wr16(body, 0x260u, 0x100u); m172_t_wr32(body, 0x74u, 400u);
        m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #16 glider dive accel", m172_t_rd32(body, 0x74u) > 400u, 1);

        /* #17 Glider climb stall (pitch <= 0, spd <= 0xB0, yv > 0x64) triggers stall & spin */
        m172_t_wr16(body, 0x260u, (uint16_t)(int16_t)-0x100);
        m172_t_wr32(body, 0x74u, 0xB0u); m172_t_wr32(body, 0x84u, 0x80u);
        body[0x22] = 0u; body[0x1F] = 0u; m172_t_wr16(body, 0x5Eu, 8u);
        m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #17 glider stall+warn80",
                 body[0x22] == 1u && body[0x1F] == 1u &&
                 m172_t_rd32(body, 0x7Cu) == 0x580u &&
                 m172_t_rd32(body, 0x80u) == (uint32_t)-0x1100 &&
                 m181_count_va(0x4AE6B4u) >= 1, 1);

        /* #18 Glider stall recovery when speed > 0x230 */
        body[0x22] = 1u; m172_t_wr16(body, 0x260u, 0x100u); m172_t_wr32(body, 0x74u, 0x300u);
        m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #18 glider stall recovery", body[0x22] == 0u, 1);

        /* #19 Glider pitch inversion (pitch < -0x400 sets body[0x20]=1) and clamp > 0x400 */
        m172_t_wr16(body, 0x260u, (uint16_t)(int16_t)-0x450); body[0x20] = 0u;
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #19 glider pitch invert", body[0x20] == 1u, 1);
        m172_t_wr16(body, 0x260u, 0x500u); body[0x20] = 0u;
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #20 glider pitch clamp 0x400", m172_t_rd16(body, 0x260u) == 0x400u, 1);

        /* #21 Ground landing fall damage formula (-(((vz*100)/0xEB)/16)) + MP local 0x472728 */
        memset(body, 0, 0x3A0u);
        m172_t_wr32(body, 0xD0u, 0x4B0u); /* max_d = 31 */
        body[0x00] = 1u; /* matches m181_call_regs 0x4555F0 == 1 */
        body[0x19] = 1u; body[0x1A] = 1u;
        m172_t_wr16(body, 0x60u, 10u);
        m172_t_wr32(body, 0x78u, (uint32_t)-0x680); /* < -0x5E0 -> triggers fall damage */
        m172_t_wr32(body, 0x25Cu, 0x60u); m172_t_wr32(body, 0x2F0u, 0u);
        m181_net_active = 1; m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #21 hard landing MP local 472728 + thud",
                 body[0x19] == 0u && body[0x1D] == 1u && body[0x39] == 0u &&
                 m172_t_rd16(body, 0x60u) == 0u &&
                 m181_count_va(0x472728u) == 1 && m181_count_va(0x4AE6B4u) >= 1, 1);

        /* #22 Dead body calls 0x42F568 and skips walking control */
        m181_net_active = 0; body[0x32] = 1u; body[0x05] = 0u;
        m172_t_wr16(body, 0x260u, 11u); m172_t_wr16(body, 0x262u, 22u); m172_t_wr16(body, 0x264u, 33u);
        m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #22 dead body 42F568 + copy angles",
                 m181_count_va(0x42F568u) == 1 && m172_t_rd16(body, 0x274u) == 33u, 1);
        body[0x32] = 0u;

        /* #23 Remote walking (slot != 0) & remote glider (slot != 0, body[5]=1) */
        body[0x28] = 1u; body[0x19] = 1u; body[0x18] = 1u;
        m172_t_wr32(body, 0xF4u, 100u); m172_t_wr32(body, 0xC8u, 400u);
        m172_t_wr32(body, 0xCCu, 1000u); m172_t_wr32(body, 0x84u, 0u);
        m181_reset();
        ow_player_body_control_tick(body, 1, &g, &m181_ops);
        expect_i("c181 428980 #23 remote walking", (int32_t)m172_t_rd32(body, 0x84u) < 0, 1);
        body[0x05] = 1u; body[0x28] = 1u; m172_t_wr32(body, 0x84u, 0u);
        m181_reset();
        ow_player_body_control_tick(body, 1, &g, &m181_ops);
        expect_i("c181 428980 #24 remote glider", (int32_t)m172_t_rd32(body, 0x84u) < 0, 1);

        /* #25 Crouch (0x31) + idle timer increment vs key-down reset */
        body[0x05] = 0u; m181_action_edge[0x31] = 1; m181_any_key_down = 0;
        m172_t_wr16(body, 0x64u, 10u); m181_dt_ticks = 2;
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #25 crouch+idle inc",
                 body[0x30] == 1u && m172_t_rd16(body, 0x64u) == 12u, 1);
        m181_action_edge[0x31] = 0; m181_any_key_down = 1;
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #26 crouch off+idle reset",
                 body[0x30] == 0u && m172_t_rd16(body, 0x64u) == 0u &&
                 m172_t_rd16(body, 0x66u) == 0x258u, 1);

        /* #27 Flashlight toggle (0x56) + shadow sync + sex-change (0x65) + CTF attachments */
        m181_any_key_down = 0;
        m172_t_wr32(body, 0x6Cu, 0x777u); body[0x06] = 0u; light_latch = 1;
        m172_t_wr32(m181_world, 0x3BD0u, 0x1234u);
        m172_t_wr32(body, 0xF8u, (uint32_t)(uintptr_t)m181_pobj);
        m172_t_wr32(body, 0xFCu, (uint32_t)(uintptr_t)m181_shadow_obj);
        m172_t_wr32(m181_pobj, 0x0Cu, 1u);
        m172_t_wr32(body, 0x254u, 100u); m172_t_wr32(body, 0x2F0u, 50u);
        m181_action_edge[0x56] = 1; m181_action_edge[0x65] = 1; sex_latch = 1; body[0x02] = 0u;
        body[0x34] = 1u; body[0x35] = 1u; body[0x36] = 1u; m181_net_active = 1;
        m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #27 light+shadow+sex+ctf",
                 body[0x06] == 1u && body[0x02] == 1u &&
                 m172_t_rd32(m181_shadow_obj, 0x0Cu) == 1u &&
                 m172_t_rd32(m181_shadow_obj, 0xF4u) == 50u &&
                 m181_count_va(0x4E723Cu) == 1 && m181_count_va(0x4E71DCu) == 1 &&
                 m181_count_va(0x422FE4u) == 1 && m181_count_va(0x422B50u) == 2, 1);

        /* #28 MP mode 2 non-carrier clears flag indicator 0x423148(0) */
        m181_action_edge[0x56] = 0; m181_action_edge[0x65] = 0;
        body[0x34] = 0u; body[0x35] = 0u; body[0x36] = 0u; m181_net_mode = 2;
        m181_reset();
        ow_player_body_control_tick(body, 0, &g, &m181_ops);
        expect_i("c181 428980 #28 smear non-carrier 423148(0)",
                 m181_count_va(0x423148u) == 1 && m181_eax[m181_find_va(0x423148u)] == 0, 1);
        m181_net_active = 0; m181_net_mode = 0;
    }

    /* 181-4: player_local_actions_tick (0x46E974) -- 26 targeted cases */
    {
        uint8_t *p = m181_players;
        memset(m181_players, 0, sizeof m181_players);
        memset(m181_pobj, 0, sizeof m181_pobj);
        memset(m181_pobj160, 0, sizeof m181_pobj160);
        memset(m181_action_down, 0, sizeof m181_action_down);
        memset(m181_action_edge, 0, sizeof m181_action_edge);
        memset(m181_weap_empty, 0, sizeof m181_weap_empty);
        p[0x10] = 1u;
        m172_t_wr32(m181_pobj, 0x160u, (uint32_t)(uintptr_t)m181_pobj160);
        m172_t_wr16(m181_pobj160, 0x02u, 9u);
        m172_t_wr32(p, 0x04u, (uint32_t)(uintptr_t)m181_pobj);
        m172_t_wr32(p, 0x1Cu, 10u);
        m172_t_wr32(p, 0x4624u, 0x12Du); /* shield crosses <= 0x12C */
        m172_t_wr32(p, 0x4620u, 0x12Du); /* cloak crosses <= 0x12C */
        m172_t_wr16(p, 0x45F8u, 0x20u);
        p[0x55D] = 5u;
        p[0x55C] = 0u;
        m172_t_wr32(p, 0x40Cu + 0x38u, 3u); /* slot 1: Guided Missile -> 0x475418 */
        p[0x74] = 1u;
        m181_action_edge[0x32] = 1; /* cycle 0 -> 1 */
        m181_fire_ret = 1; m181_net_active = 1; m181_net_mode = 0;
        m181_target_scan_ret = 1; m181_target_val_ret = 1;
        m181_burn_ret = 0; m181_dt_ticks = 2; m181_end_queued = 0;
        m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #1 shield+cloak warn+cycle+fire+net",
                 p[0x55C] == 1u && m172_t_rd32(p, 0x1Cu) == 8u &&
                 m172_t_rd32(p, 0x4624u) == 0x12Bu && m172_t_rd32(p, 0x4620u) == 0x12Bu &&
                 m181_count_va(0x4740E4u) == 2 &&
                 m181_count_va(0x474CC0u) == 1 &&
                 m181_count_va(0x475418u) >= 1 &&
                 m181_count_va(0x46720Cu) >= 1, 1);

        /* #2 Weapon cycle next skips empty slot 2 and lands on slot 3 */
        p[0x55E] = 0u; p[0x55C] = 1u; p[0x74] = 0u;
        m181_weap_empty[2] = 1; m181_weap_empty[3] = 0;
        m181_action_edge[0x32] = 1; m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #2 cycle next skip empty", p[0x55C] == 3u, 1);

        /* #3 Weapon cycle prev (0x33) wraps 0 -> 4 */
        m181_action_edge[0x32] = 0; m181_action_edge[0x33] = 1;
        p[0x55E] = 0u; p[0x55C] = 0u; m181_weap_empty[5] = 1; m181_weap_empty[4] = 0;
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #3 cycle prev wrap", p[0x55C] == 4u, 1);

        /* #4 Direct hotkey 0x35 selects slot 1, empty hotkey 0x36 (wid=-1) clicks 0x7A */
        m181_action_edge[0x33] = 0; p[0x55C] = 0u;
        m181_action_edge[0x35] = 1; m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #4 direct hotkey valid", p[0x55C] == 1u, 1);
        m181_action_edge[0x35] = 0; m181_action_edge[0x36] = 1;
        m172_t_wr32(p, 0x40Cu + 2u * 0x38u, (uint32_t)-1);
        m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #5 direct hotkey empty keeps slot",
                 p[0x55C] == 1u && m172_t_rd32(snd_req, 0u) != 0u, 1);
        m181_action_edge[0x36] = 0; m172_t_wr32(p, 0x40Cu + 2u * 0x38u, 5u);

        /* #6 Squad order menu open (SP key 0x5B), select sel=1 locked, select sel=3 (Hold=5) */
        m181_net_active = 0; p[0x462F] = 0u; order_latch = 1; m181_world[0x30C8] = 2u;
        m181_action_edge[0x5B] = 1; m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #6 order menu open",
                 p[0x462F] == 1u && m181_count_va(0x4375ACu) == 1 &&
                 m181_eax[m181_find_va(0x437230u)] == 3, 1);
        m181_action_edge[0x5B] = 0; order_sel = 1; p[0x45F4] = 1u;
        m172_t_wr16(m181_target_actor, 0x38u, 7u);
        m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #7 order sel=1 locked attack",
                 p[0x462F] == 0u && order_ack == 1 &&
                 m181_eax[m181_find_va(0x486394u)] == 3 &&
                 m181_edx[m181_find_va(0x486394u)] == 7, 1);
        p[0x462F] = 1u; order_sel = 3; m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #8 order sel=3 hold=5",
                 p[0x462F] == 0u && m181_eax[m181_find_va(0x486394u)] == 5, 1);
        order_sel = 0;

        /* #9 Aim crosshair keys accumulate & clamp to [-1000, +1000], key 0x46 resets */
        m172_t_wr32(p, 0x560u, 995u); m172_t_wr32(p, 0x568u, (uint32_t)-995);
        m181_action_down[0x43] = 10; m181_action_down[0x44] = 10;
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #9 aim crosshair clamp +-1000",
                 (int32_t)m172_t_rd32(p, 0x560u) == 1000 &&
                 (int32_t)m172_t_rd32(p, 0x568u) == -1000, 1);
        m181_action_down[0x43] = 0; m181_action_down[0x44] = 0;
        m181_action_edge[0x46] = 1;
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #10 aim crosshair reset 0x46",
                 m172_t_rd32(p, 0x560u) == 0u && m172_t_rd32(p, 0x568u) == 0u, 1);
        m181_action_edge[0x46] = 0;

        /* #11 Target lock (0x40) & unlock (0x41) + range check 0x4ADD90 + projection 0x4373B0 */
        p[0x45F4] = 1u; p[0x460B] = 0u;
        m181_tpos_buf[0] = 10; m181_tpos_buf[1] = 20; m181_tpos_buf[2] = 500;
        m172_t_wr32(p, 0x45FCu, (uint32_t)(uintptr_t)m181_tpos_buf);
        m172_t_wr32(p, 0x40Cu + (size_t)p[0x55C] * 0x38u + 0x14u, 1000u);
        m181_dist_ret = 500;
        m172_t_wr32(m181_target_actor, 0u, 1u);
        memcpy(m181_target_name_buf, "Vespera", 8u);
        m172_t_wr32(m181_target_actor, 0x40u, (uint32_t)(uintptr_t)m181_target_name_buf);
        m181_action_edge[0x40] = 1; m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #11 target lock+marker+in-range+name",
                 p[0x460B] == 1u && m181_count_va(0x436390u) == 2 &&
                 m181_count_va(0x441340u) == 2 && m181_count_va(0x4373B0u) == 1 &&
                 m181_edx[m181_find_va(0x4ADD90u)] == 1, 1);
        m181_action_edge[0x40] = 0; m181_action_edge[0x41] = 1; m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #12 target unlock 0x41",
                 p[0x45F4] == 0u && p[0x460B] == 0u && m181_count_va(0x4373F4u) == 1, 1);
        m181_action_edge[0x41] = 0;

        /* #13 Swarm weapon (0x0D) divides HUD ammo by 5 + infinite ammo cheat 0x462C */
        m172_t_wr32(p, 0x40Cu, 0x0Du); m172_t_wr16(p, 0x40Cu + 0x0Cu, 25u);
        m172_t_wr16(p, 0x40Cu + 0x0Eu, 5u); p[0x462C] = 1u;
        m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #13 inf ammo + swarm div5",
                 m172_t_rd16(p, 0x40Cu + 0x0Eu) == 25u &&
                 m181_ebx[m181_find_va(0x441664u)] == 5, 1);
        p[0x462C] = 0u;

        /* #14 Designator (0x0E) calls 0x4143E0, Outball (0x13) calls 0x456F9C */
        p[0x55C] = 0u; p[0x74] = 1u; m172_t_wr32(p, 0x40Cu, 0x0Eu);
        m181_world[0x41E4] = 4u; m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #14 designator 4143E0",
                 m181_count_va(0x4143E0u) == 1 && m181_eax[m181_find_va(0x4143E0u)] == 4, 1);
        m172_t_wr32(p, 0x40Cu, 0x13u); m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #15 outball throw 456F9C + 467040",
                 m181_count_va(0x456F9Cu) == 1 && m181_count_va(0x467040u) == 1, 1);

        /* #16 Remote Mine (slot 4, wid=9): plant sets 0x4616=1, second fire detonates 0x4AD4C0 */
        p[0x55C] = 4u; p[0x4616] = 0u; m172_t_wr32(p, 0x40Cu + 4u * 0x38u, 9u);
        m172_t_wr16(p, 0x40Cu + 4u * 0x38u + 0x10u, 0u);
        m181_fire_ret = 1; m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #16 remote mine plant", p[0x4616] == 1u, 1);
        m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #17 remote mine detonate",
                 p[0x4616] == 0u && m181_count_va(0x4AD4C0u) == 1, 1);
        p[0x74] = 0u;

        /* #18 First-person camera hides body mesh; burn hazard SP vcall08 & MP 0x472728 */
        p[0x47] = 0x0Au; p[0x76] = 0u; m181_burn_ret = 3; m181_rand_val = 1;
        m181_net_active = 0; m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #18 1p hide + SP burn hazard",
                 m172_t_rd32(m181_pobj, 0x0Cu) == 0u && m181_vc_n == 1 &&
                 m181_count_va(0x431E0Cu) == 1, 1);
        m181_net_active = 1; m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #19 MP burn hazard 472728(haz-1)",
                 m181_count_va(0x472728u) == 1 && m181_s2[m181_find_va(0x472728u)] == 2, 1);
        m181_burn_ret = 0; m181_net_active = 0; p[0x47] = 0x0Bu;

        /* #20 Fall death timer 0x4612 (ANUB03_death): tick 1 saves suit, tick 0xB4 -> 0x47AC6C(1) */
        m172_t_wr16(p, 0x4612u, 1u); m181_dt_ticks = 2; m181_rand_val = 0; m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #20 fall death 4612 start",
                 saved_suit == 0x0B && p[0x76] == 1u && p[0x292] == 0x0Eu &&
                 m172_t_rd16(p, 0x4612u) == 3u, 1);
        m172_t_wr16(p, 0x4612u, 0xB2u); m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #21 fall death 4612 SP end(1)",
                 m172_t_rd16(p, 0x4612u) == 0u && m181_count_va(0x47AC6Cu) == 1 &&
                 m181_eax[m181_find_va(0x47AC6Cu)] == 1, 1);

        /* #22 Fall death timer 0x4612 MP with respawns left sets p[0x4630]=1 */
        m181_net_active = 1; m181_mp_respawns_left = 1; m181_time_ms = 5555u;
        m172_t_wr16(p, 0x4612u, 8u); p[0x4630] = 0u; m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #22 fall death 4612 MP respawn",
                 p[0x4630] == 1u && respawn_t0 == 5555u && m181_count_va(0x455BC4u) == 1, 1);
        p[0x4630] = 0u;

        /* #23 OOB timer 0x4614 > 0x258: SP calls 0x47AC6C(5), MP kills & sets 4610=0x0A */
        m181_net_active = 0; m172_t_wr16(p, 0x4614u, 0x258u); m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #23 oob 4614 SP end(5)",
                 m172_t_rd16(p, 0x4614u) == 0u && m181_eax[m181_find_va(0x47AC6Cu)] == 5, 1);
        m181_net_active = 1; m172_t_wr16(p, 0x4614u, 0x258u); m172_t_wr16(p, 0x4610u, 0u);
        p[0x49] = 1u; m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #24 oob 4614 MP glider crash",
                 m172_t_rd16(p, 0x4610u) == 0x0Au - 2u && m181_count_va(0x42F494u) == 1, 1);
        p[0x49] = 0u;

        /* #25 Combat death timer 0x4610: post==0x11 2x rand + expiry <= 1 -> SP end(1) */
        m181_net_active = 0; m172_t_wr16(p, 0x45F8u, 0u); p[0x44u + 0x32u] = 1u;
        p[0x292u] = 0x11u; death_flag = 1u; m172_t_wr16(p, 0x4610u, 0x1EAu);
        m181_dt_ticks = 1; m181_reset();
        ow_player_local_actions_tick(0, 1, &g, &m181_ops);
        expect_i("c181 46E974 #25 death 4610 post 0x11 2x rand",
                 m181_rand_calls >= 2 && death_flag == 0u, 1);
        m172_t_wr16(p, 0x4610u, 2u); m181_dt_ticks = 2; m181_reset();
        ow_player_local_actions_tick(0, 2, &g, &m181_ops);
        expect_i("c181 46E974 #26 death 4610 expiry SP end(1)",
                 m172_t_rd16(p, 0x4610u) == 1u && m181_count_va(0x47AC6Cu) == 1 &&
                 m181_eax[m181_find_va(0x47AC6Cu)] == 1, 1);
    }

    /* 181-5: player_sim_tick (0x47117C) -- 24 targeted cases */
    {
        uint8_t *p0 = m181_players;
        uint8_t *p1 = m181_players + 0x48E4;
        memset(m181_players, 0, sizeof m181_players);
        memset(m181_pobj, 0, sizeof m181_pobj);
        memset(m181_pickup, 0, sizeof m181_pickup);
        m181_fps_ret = 30; m181_dt_ticks = 2;
        p0[0x10] = 1u;
        m172_t_wr32(p0, 0x04u, (uint32_t)(uintptr_t)m181_pobj);
        p0[0x290] = 0x18u; p0[0x291] = 0x05u; p0[0x49] = 1u;
        m172_t_wr16(p0, 0x45F8u, 50u);
        m172_t_wr16(p0, 0x45F2u, 1000u);
        m172_t_wr32(m181_pickup, 0x14u, 0x00020007u);
        p1[0x10] = 1u;
        m172_t_wr32(p1, 0x04u, (uint32_t)(uintptr_t)m181_pobj);
        m172_t_wr32(p1, 0x00u, 1u);
        m172_t_wr16(p1, 0x45F8u, 50u);
        m181_net_active = 1; m181_pickup_near = 1; m181_pickup_take_ret = 1;
        m181_reset();
        ow_player_sim_tick(&g, &m181_ops);
        {
            int idx_3b9c = m181_find_va(0x473B9Cu);
            int idx_e13c = m181_find_va(0x46E13Cu);
            int idx_247c = m181_find_va(0x47247Cu);
            expect_i("c181 47117C #1 pickup i16/i32 + remote 47247C",
                     idx_3b9c >= 0 && m181_edx[idx_3b9c] == 7 &&
                     idx_e13c >= 0 && m181_eax[idx_e13c] == 0x00020007 &&
                     idx_247c >= 0 && m181_s0[idx_247c] == 1 &&
                     m181_count_va(0x428980u) == 2 && m181_count_va(0x46E974u) == 1, 1);
        }

        /* #2..#6 Suit base radar signatures (0=0x64, 1=0xC8, 3=0x12C, 2/4=0x190) + glider +0x15E */
        {
            static const int8_t suits[5] = { 0, 1, 2, 3, 4 };
            static const uint16_t want_sig[5] = { 0x64u, 0xC8u, 0x190u, 0x12Cu, 0x190u };
            int sk;
            p1[0x10] = 0u; m181_pickup_near = 0; m181_net_active = 0;
            for (sk = 0; sk < 5; sk++) {
                memset(p0, 0, 0x48E4u);
                p0[0x10] = 1u; m172_t_wr32(p0, 0x04u, (uint32_t)(uintptr_t)m181_pobj);
                p0[0x4600] = (uint8_t)suits[sk];
                m172_t_wr32(p0, 0x104u, 500u);
                ow_player_sim_tick(&g, &m181_ops);
                expect_i("c181 47117C suit base sig", m172_t_rd16(p0, 0x12u), (int)want_sig[sk]);
            }
            /* #7 Glider adds +0x15E to base signature and increments wing fold p+0xA2 */
            p0[0x4600] = 1u; p0[0x49] = 1u; m172_t_wr16(p0, 0xA2u, 0u); m172_t_wr16(p0, 0x12u, 0u);
            ow_player_sim_tick(&g, &m181_ops);
            expect_i("c181 47117C #7 glider sig + fold inc",
                     m172_t_rd16(p0, 0x12u) == (0xC8u + 0x15Eu) && m172_t_rd16(p0, 0xA2u) == 1u, 1);

            /* #8 Glider fold caps at 8 and retracts down toward 0 when p[0x49]=0 */
            m172_t_wr16(p0, 0xA2u, 8u);
            ow_player_sim_tick(&g, &m181_ops);
            expect_i("c181 47117C #8 glider fold cap 8", m172_t_rd16(p0, 0xA2u), 8);
            p0[0x49] = 0u;
            ow_player_sim_tick(&g, &m181_ops);
            expect_i("c181 47117C #9 glider fold dec", m172_t_rd16(p0, 0xA2u), 7);
        }

        /* #10 Speed-tier signature boosts (+0x64 +0x32 +0x32 +0x32 +0x64) + firing +0x12C */
        m172_t_wr16(p0, 0x12u, 0u); p0[0x4600] = 0u; p0[0x49] = 0u;
        m172_t_wr32(p0, 0x104u, 100u); m172_t_wr32(p0, 0xB4u, 500u); /* spd_rate=250 >= 2*100 */
        p0[0x4608] = 1u;
        ow_player_sim_tick(&g, &m181_ops);
        expect_i("c181 47117C #10 max speed+fire sig",
                 m172_t_rd16(p0, 0x12u) == (0x64u + 0x64u + 0x32u + 0x32u + 0x32u + 0x64u + 0x12Cu) &&
                 p0[0x4608] == 0u, 1);

        /* #11 Signature gradual decay by dt_ticks & cloak zeros p+0x12 */
        m172_t_wr32(p0, 0xB4u, 0u); m172_t_wr16(p0, 0x12u, 0x200u); m181_dt_ticks = 2;
        ow_player_sim_tick(&g, &m181_ops);
        expect_i("c181 47117C #11 sig decay by dt", m172_t_rd16(p0, 0x12u), 0x1FE);
        m172_t_wr32(p0, 0x4620u, 50u);
        ow_player_sim_tick(&g, &m181_ops);
        expect_i("c181 47117C #12 cloak zeros sig", m172_t_rd16(p0, 0x12u), 0);
        m172_t_wr32(p0, 0x4620u, 0u);

        /* #13 Pickup refused -> shows msg_full via 0x4740E4 */
        m181_pickup_near = 1; m181_pickup_take_ret = 0; m181_reset();
        ow_player_sim_tick(&g, &m181_ops);
        expect_i("c181 47117C #13 pickup full msg",
                 m181_count_va(0x4740E4u) == 1 &&
                 m181_edx[m181_find_va(0x4740E4u)] == (int32_t)(uintptr_t)g.msg_full_747f7c, 1);
        m181_pickup_near = 0;

        /* #14 Dead local (p[0x4630]=1) skips 0x46E974 and ticks weapon cooldowns directly */
        p0[0x4630] = 1u; p0[0x55D] = 3u; m181_net_active = 0; m181_reset();
        ow_player_sim_tick(&g, &m181_ops);
        expect_i("c181 47117C #14 dead local skips 46E974 + ticks 3 weaps",
                 m181_count_va(0x46E974u) == 0 && m181_count_va(0x475808u) == 3, 1);

        /* #15 MP local respawn wait (< 0x7D0 blocked) vs elapsed > 0x7D0 + key -> 0x4732C0 */
        m181_net_active = 1; respawn_t0 = 1000u; m181_time_ms = 2000u; m181_any_key_down = 1;
        saved_suit = 0x0Cu; m181_reset();
        ow_player_sim_tick(&g, &m181_ops);
        expect_i("c181 47117C #15 MP respawn wait blocked", m181_count_va(0x4732C0u), 0);
        m181_time_ms = 3500u; m181_reset();
        ow_player_sim_tick(&g, &m181_ops);
        expect_i("c181 47117C #16 MP local respawn fires",
                 m181_count_va(0x4732C0u) == 1 && p0[0x47] == 0x0Cu &&
                 m181_count_va(0x47AC64u) == 1, 1);
        p0[0x4630] = 0u; m181_any_key_down = 0;

        /* #17 MP remote respawn triggers immediately when p1[0x4630]=1 */
        p1[0x10] = 1u; p1[0x4630] = 1u; m172_t_wr32(p1, 0x00u, 1u);
        m172_t_wr32(p1, 0x04u, (uint32_t)(uintptr_t)m181_pobj);
        m181_reset();
        ow_player_sim_tick(&g, &m181_ops);
        expect_i("c181 47117C #17 MP remote respawn immediate",
                 m181_count_va(0x4732C0u) == 1 && m172_t_rd32(m181_pobj, 0x0Cu) == 1u, 1);
        p1[0x10] = 0u;

        /* #18 Skeleton init on p+0x150 == 0 vs skip when initialized */
        m172_t_wr32(p0, 0x150u, 0u); m181_reset();
        ow_player_sim_tick(&g, &m181_ops);
        expect_i("c181 47117C #18 skeleton init", m181_count_va(0x414D68u), 1);
        m172_t_wr32(p0, 0x150u, 1u); m181_reset();
        ow_player_sim_tick(&g, &m181_ops);
        expect_i("c181 47117C #19 skeleton already init", m181_count_va(0x414D68u), 0);

        /* #20 Footstep male/female frame window (0x93..0x9D male, 0x3C..0x46 female) */
        p0[0x290] = 0x18u; p0[0x46] = 0u; m172_t_wr32(p0, 0x288u, 0x95u); m181_reset();
        ow_player_sim_tick(&g, &m181_ops);
        expect_i("c181 47117C #20 footstep male in-window",
                 m181_eax[m181_find_va(0x4AE6B4u)] == 0, 1);
        p0[0x46] = 1u; m172_t_wr32(p0, 0x288u, 0x40u); m181_reset();
        ow_player_sim_tick(&g, &m181_ops);
        expect_i("c181 47117C #21 footstep female in-window",
                 m181_eax[m181_find_va(0x4AE6B4u)] == 0, 1);
        p0[0x290] = 0u;

        /* #22 MP Assassin mode calls 0x4744C8 */
        m181_net_active = 1; m181_net_mode = 1; m181_reset();
        ow_player_sim_tick(&g, &m181_ops);
        expect_i("c181 47117C #22 MP assassin 4744C8", m181_count_va(0x4744C8u), 1);
        m181_net_active = 0; m181_net_mode = 0;

        /* #23 Local HUD radar trail scale (0x4412D0) */
        sig_scale = 50; m172_t_wr16(p0, 0x12u, 200u); p0[0x4600] = 1u; m181_reset();
        ow_player_sim_tick(&g, &m181_ops);
        expect_i("c181 47117C #23 local radar trail",
                 m181_count_va(0x4412D0u) == 1 && m181_edx[m181_find_va(0x4412D0u)] == 100, 1);

        /* #24 Burn timer decrements by dt_ticks, spawns fire 0x431EC8, drains p+0x9C by dt<<2 */
        p0[0x461A] = 5u; m172_t_wr16(p0, 0x9Cu, 10u); m181_fps_ret = 30; m181_reset();
        ow_player_sim_tick(&g, &m181_ops);
        expect_i("c181 47117C #24 burn timer + drain clamp",
                 p0[0x461A] == 3u && m172_t_rd16(p0, 0x9Cu) == 2u &&
                 m181_count_va(0x431EC8u) == 1, 1);
    }

    /* 181-6: mission_sim_tick (0x433F70) -- 26 targeted cases */
    {
        uint8_t *p0 = m181_players;
        uint8_t *p1 = m181_players + 0x48E4;
        uint8_t *body = p0 + 0x44u;
        memset(m181_players, 0, sizeof m181_players);
        memset(m181_pobj, 0, sizeof m181_pobj);
        memset(m181_proj_node, 0, sizeof m181_proj_node);
        memset(m181_action_down, 0, sizeof m181_action_down);
        memset(m181_action_edge, 0, sizeof m181_action_edge);
        memset(mp_done, 0, sizeof mp_done);
        memset(mp_score, 0, sizeof mp_score);
        memset(m181_ffa_score, 0, sizeof m181_ffa_score);
        p0[0x10] = 1u;
        m172_t_wr32(body, 0xF8u, (uint32_t)(uintptr_t)m181_pobj);
        m172_t_wr32(body, 0x364u, 111u);
        m172_t_wr32(body, 0x368u, 222u);
        cam_idx = 0; cam_mode = 0;
        m181_dt_ticks = 2; m181_dt_sec = 0.05f;
        m181_net_active = 1; m181_net_mode = 4; m181_net_score_lim = 10;
        mp_timer_on = 0; m181_team_score[0] = 15;
        m181_mp_lms_flag = 0; m181_mp_wipe_flag = 0; m181_mp_respawns_left = 1;
        m181_reset();
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #1 cascade + 4E1AF8 + mode4 discard",
                 m181_count_va(0x46E01Cu) == 1 && m181_count_va(0x4A9888u) == 1 &&
                 m181_count_va(0x438B88u) == 1 && m181_count_va(0x4235A0u) == 1 &&
                 m181_count_va(0x427D84u) == 1 && m181_count_va(0x47117Cu) == 1 &&
                 m181_count_va(0x4843FCu) == 1 && m181_count_va(0x411E78u) == 1 &&
                 m181_count_va(0x426C94u) == 1 && m181_count_va(0x427324u) == 1 &&
                 m181_count_va(0x47AC6Cu) == 0 &&
                 m181_last_4e1af8[0] == 111 && m181_last_4e1af8[1] == 222 &&
                 m181_last_4e1af8[2] == 0 && m181_count_va(0x4B5F08u) == 1 &&
                 m181_count_va(0x4A2AECu) == 1, 1);

        /* #2 Exact call ordering: 0x4A9888 < 0x47117C < 0x4843FC < 0x411E78 */
        expect_i("c181 433F70 #2 exact tick ordering",
                 m181_find_va(0x46E01Cu) < m181_find_va(0x4A9888u) &&
                 m181_find_va(0x4A9888u) < m181_find_va(0x47117Cu) &&
                 m181_find_va(0x47117Cu) < m181_find_va(0x4843FCu) &&
                 m181_find_va(0x4843FCu) < m181_find_va(0x411E78u), 1);

        /* #3 Mode 3 score limit hits 5-arg 0x4D9BB4(0x71F, lim=10) & increments mp_done */
        m181_net_mode = 3; m181_reset();
        ow_mission_sim_tick(&g, &m181_ops);
        {
            int idx_lim = -1;
            for (i = 0; i < m181_n; i++) {
                if (m181_va[i] == 0x4D9BB4u && m181_s1[i] == 0x71F) {
                    idx_lim = i;
                    break;
                }
            }
            expect_i("c181 433F70 #3 mode3 score limit 5-arg",
                     m181_count_va(0x47AC6Cu) == 1 && idx_lim >= 0 &&
                     m181_s4[idx_lim] == 10 && mp_done[1] == 1, 1);
        }

        /* #4 Mode 3 does not re-trigger once mp_done[1] > 0 */
        m181_reset();
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #4 mp_done latch blocks repeat", m181_count_va(0x47AC6Cu), 0);

        /* #5 FFA score limit (mode 0) triggers 0x47AC6C(4, 0x1B0) */
        mp_done[1] = 0; m181_net_mode = 0; m181_ffa_score[2] = 10; m181_reset();
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #5 FFA score limit",
                 m181_count_va(0x47AC6Cu) == 1 && mp_done[1] == 1, 1);
        m181_ffa_score[2] = 0; m181_net_score_lim = 0;

        /* #6 MP timer expiry (rem <= 0) ends match */
        mp_done[1] = 0; mp_timer_on = 1; m181_mp_timer_rem = 0; m181_reset();
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #6 MP timer expiry",
                 m181_count_va(0x47AC6Cu) == 1 && mp_timer_val == 0 && mp_done[1] == 1, 1);
        mp_timer_on = 0;

        /* #7..#9 MP Last-Man-Standing (0x455454!=0, respawns=0): mode 3 (+50), mode 0 (+50), mode 1 (+20) */
        m181_mp_lms_flag = 1; m181_mp_respawns_left = 0;
        mp_done[1] = 0; mp_score[1] = 0; m181_net_mode = 3; m181_reset();
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #7 MP LMS mode3 +50",
                 mp_score[1] == 0x32 && m181_count_va(0x47AC6Cu) == 1, 1);
        mp_done[1] = 0; mp_score[1] = 0; m181_net_mode = 0; m181_reset();
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #8 MP LMS mode0 +50",
                 mp_score[1] == 0x32 && m181_count_va(0x47AC6Cu) == 1, 1);
        mp_done[1] = 0; mp_score[1] = 0; m181_net_mode = 1; m181_reset();
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #9 MP LMS mode1 +20",
                 mp_score[1] == 0x14 && m181_count_va(0x47AC6Cu) == 1, 1);
        m181_mp_lms_flag = 0;

        /* #10 MP team-wipe victory (0x4554BC!=0, mode 4) */
        mp_done[1] = 0; mp_score[1] = 0; m181_mp_wipe_flag = 1; m181_net_mode = 4; m181_reset();
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #10 MP team wipe mode4",
                 mp_score[1] == 0x32 && m181_count_va(0x47AC6Cu) == 1, 1);
        m181_mp_wipe_flag = 0; m181_net_active = 0; m181_net_mode = 0;

        /* #11 Dead body forces cam_mode=0, upgrades 0x0A->0x0B, shows obj+0x0C=1 */
        body[0x32] = 1u; body[0x03] = 0x0Au; cam_mode = 1; m172_t_wr32(m181_pobj, 0x0Cu, 0u);
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #11 dead body cam clamp",
                 cam_mode == 0 && body[0x03] == 0x0Bu && m172_t_rd32(m181_pobj, 0x0Cu) == 1u, 1);
        body[0x32] = 0u;

        /* #12..#16 Camera keys 0x49 (dec clamp >=0x0A), 0x4A (inc clamp <=0x0E), 0x4B..0x4F direct */
        body[0x03] = 0x0Au; cam_latch[0] = 1u; m181_action_edge[0x49] = 1;
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #12 cam 0x49 floor 0x0A", body[0x03] == 0x0Au && cam_latch[0] == 0u, 1);
        m181_action_edge[0x49] = 0;
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #13 cam latch reset", cam_latch[0] == 1u, 1);
        body[0x03] = 0x0Eu; m181_action_edge[0x4A] = 1;
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #14 cam 0x4A ceil 0x0E", body[0x03] == 0x0Eu, 1);
        m181_action_edge[0x4A] = 0; cam_latch[0] = 1u; m181_action_edge[0x4D] = 1;
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #15 cam 0x4D sets 0x0C", body[0x03] == 0x0Cu, 1);
        m181_action_edge[0x4D] = 0; cam_latch[0] = 1u; m181_action_edge[0x4F] = 1;
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #16 cam 0x4F sets 0x0E", body[0x03] == 0x0Eu, 1);
        m181_action_edge[0x4F] = 0;

        /* #17..#18 Spectator cam 0x63 / 0x64 (wrap) in SP & MP */
        m181_cheat_enabled = 1; cam_idx = 3; cam_mode = 0; cam_latch[0] = 1u;
        m181_action_edge[0x63] = 1; m181_reset();
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #17 spec cam 0x63 wrap SP",
                 cam_mode == 1 && cam_idx == 0 && body[0x03] == 0x10u &&
                 m181_count_va(0x414208u) == 1, 1);
        m181_action_edge[0x63] = 0; cam_latch[0] = 1u; m181_action_edge[0x64] = 1;
        m181_net_active = 1; m172_t_wr32(p1, 0x24u, 500u); m172_t_wr32(p1, 0x04u, 0u);
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #18 spec cam 0x64 wrap MP",
                 cam_mode == 1 && cam_idx == 3 && body[0x03] == 0x10u, 1);
        m181_action_edge[0x64] = 0; m181_cheat_enabled = 0; m181_net_active = 0; cam_mode = 0;

        /* #19 HUD visibility toggle 0x58 with latch */
        hud_vis = 1u; hud_latch = 1; m181_action_edge[0x58] = 1;
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #19 HUD toggle off", hud_vis == 0u && hud_latch == 0, 1);
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #20 HUD latch holds", hud_vis == 0u, 1);
        m181_action_edge[0x58] = 0;
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #21 HUD latch release", hud_latch == 1, 1);

        /* #22..#24 Glider deploy (0x30 SP allow) & retract blocked by pitch vs allowed */
        body[0x05] = 0u; glider_latch = 1u; m181_world[0x30B4] = 1u;
        m172_t_wr32(body, 0x314u, 100u); m172_t_wr32(body, 0x320u, 200u);
        m172_t_wr16(body, 0x5Eu, 8u); m181_action_edge[0x30] = 1; m181_reset();
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #22 glider deploy SP",
                 body[0x05] == 1u && m172_t_rd32(body, 0x314u) == 132u &&
                 m172_t_rd32(body, 0x320u) == 264u && m172_t_rd16(body, 0x5Eu) == 0u &&
                 m181_count_va(0x431A60u) == 1, 1);
        /* Retract blocked by steep pitch >= 0x320 */
        glider_latch = 1u; m172_t_wr16(body, 0x260u, 0x350u);
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #23 glider retract blocked pitch", body[0x05] == 1u, 1);
        /* Retract allowed when level */
        glider_latch = 1u; m172_t_wr16(body, 0x260u, 0x100u); m172_t_wr16(body, 0x264u, 0x222u);
        body[0x20] = 0u; body[0x21] = 0u; body[0x1F] = 0u; m181_reset();
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #24 glider retract SP",
                 body[0x05] == 0u && body[0x19] == 1u &&
                 m172_t_rd32(body, 0x314u) == 100u && m172_t_rd32(body, 0x320u) == 200u &&
                 m172_t_rd16(body, 0x274u) == 0x222u, 1);
        m181_action_edge[0x30] = 0;

        /* #25..#26 Weaponcam active projectile (0x462D=1, 0x460C>=0) vs expired reset */
        p0[0x462D] = 1u; m172_t_wr32(p0, 0x460Cu, 2u);
        m181_proj_node[0x40] = 1u; m172_t_wr16(m181_proj_node, 0x30u, 10u);
        m172_t_wr32(m181_proj_node, 0x0Cu, 777u); m172_t_wr32(m181_proj_node, 0x14u, 100u);
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #25 weaponcam active",
                 body[0x03] == 0x10u && m172_t_rd32(body, 0x37Cu) == 777u &&
                 m172_t_rd32(body, 0x384u) == 196u, 1);
        m172_t_wr16(m181_proj_node, 0x30u, 0u);
        ow_mission_sim_tick(&g, &m181_ops);
        expect_i("c181 433F70 #26 weaponcam expired reset",
                 m172_t_rd32(p0, 0x460Cu) == 0xFFFFFFFFu, 1);
    }
}

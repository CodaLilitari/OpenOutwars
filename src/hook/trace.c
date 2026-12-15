/* OpenOutwars Phase 2 -> Standalone Ground-Truth Trace Recorder (OWTR v1).
 *
 * Pure C89 (Open Watcom 2.0 -3r clean, zero CRT stdio dependencies, minimal
 * Win32 declarations gated by _WIN32 / __WATCOMC__).
 */
#include "trace.h"

#include <math.h>
#include <string.h>

#if defined(_WIN32) || defined(__WATCOMC__)
#define TR_STD __stdcall
typedef void *tr_handle;
typedef uint32_t tr_dword;
typedef int32_t tr_bool;
extern tr_dword TR_STD GetEnvironmentVariableA(const char *name, char *buf,
                                               tr_dword size);
extern tr_handle TR_STD CreateFileA(const char *name, tr_dword access,
                                    tr_dword share, void *sec,
                                    tr_dword creation, tr_dword flags,
                                    tr_handle tpl);
extern tr_bool TR_STD ReadFile(tr_handle file, void *buf, tr_dword bytes,
                               tr_dword *read_out, void *ovl);
extern tr_bool TR_STD WriteFile(tr_handle file, const void *buf,
                                tr_dword bytes, tr_dword *written, void *ovl);
extern tr_bool TR_STD CloseHandle(tr_handle file);
#define TR_INVALID_HANDLE ((tr_handle)(intptr_t)-1)
#endif

/* GOG 1.0 image base and verified global VAs (symbols/outwars_gog_1.00.csv). */
#define TR_IMAGE_BASE          0x00400000u
#define TR_VA_MISSION_NAME     0x00A04608u
#define TR_VA_END_QUEUE        0x009549F0u
#define TR_VA_FRAME_DT_TICKS   0x0052CEC0u
#define TR_VA_FRAME_ELAPSED_US 0x00F8FFF4u
#define TR_VA_PLAYERS          0x0072365Cu
#define TR_VA_SQUAD_COUNT      0x00530010u
#define TR_VA_SQUADS           0x00530014u
#define TR_VA_LIVE_TABLE       0x0071B878u
#define TR_VA_LIVE_TABLE_COUNT 0x0071BC60u
#define TR_VA_TRIG_COUNT       0x00A026ECu
#define TR_VA_TRIGGERS         0x00A026F0u
#define TR_VA_MERGED_KEYS      0x012B262Cu
#define TR_VA_KEY_BINDINGS     0x01355BC4u
#define TR_VA_PTR_BINDINGS     0x01355DC8u
#define TR_VA_PTR_BUTTONS      0x01355EC8u
#define TR_VA_MOUSE_STATE      0x01355EE0u
#define TR_VA_WINDOW_ACTIVE    0x01356468u
#define TR_VA_D3D_FLAG         0x01355BB4u

/* Minimal observer hook sites (all pure non-relative x86 prologues). */
#define TR_VA_LOADING_SCREEN   0x0048BAF0u
#define TR_VA_MISSION_RUN      0x0047916Cu
#define TR_VA_MISSION_SIM_TICK 0x00433F70u
#define TR_VA_TRIGGER_FIRE     0x00485B20u
#define TR_VA_TRIGGER_MATCH    0x00485B98u
#define TR_VA_MESSAGE_PUMP     0x004D98D4u
#define TR_VA_DISPLAY_SET_MODE 0x004EED54u
#define TR_VA_SETTINGS_SAVE    0x0046D6B8u
#define TR_VA_LOAD_ENTITIES    0x00483258u
#define TR_VA_OBJECTIVE        0x00A0319Cu /* +4: mission clock, microseconds */

#define TR_SCRIPT_FILE_MAX     (256u * 1024u)
#define TR_LINE_BUF_CAP        8192u

/* Static recorder configuration and runtime state. */
static int      g_enabled = 0;
static int      g_original_sim = 1;
static int      g_windowed = 1;
static int      g_force_sw = 1;
static int      g_keep_active = 1;
static int      g_driver_id = OW_TR_DRIVER_MANUAL;
static uint32_t g_max_ticks = 0u;
static uint32_t g_max_sim60 = 0u;
static uint32_t g_seed_meta = 0u;
static ow_trace_rng_fn g_rng_reader = NULL;
static uint32_t g_tick_rng = 0u;
static int32_t g_have_tick_rng = 0;
static ow_trace_load_rng g_load_rng;
static char     g_out_path[OW_TRACE_PATH_CAP];
static char     g_mission_override[OW_TRACE_MISSION_CAP];
static char     g_script_path[OW_TRACE_PATH_CAP];
static ow_trace_log_fn g_log = NULL;

/* Original trampolines (populated only when OW_TRACE_ORIGINAL_SIM=1). */
static void *g_orig_loading_screen = NULL;
static void *g_orig_mission_run = NULL;
static void *g_orig_mission_sim_tick = NULL;
static void *g_orig_trigger_fire = NULL;
static void *g_orig_trigger_match = NULL;
static void *g_orig_message_pump = NULL;
static void *g_orig_display_set_mode = NULL;
static void *g_orig_load_entities = NULL;

/* Per-mission trace state. */
static int      g_in_mission = 0;
static uint32_t g_tick_index = 0u;
static uint32_t g_cur_actions = 0u;
static int32_t  g_cur_mdx = 0;
static int32_t  g_cur_mdy = 0;
static int32_t  g_last_px = 0, g_last_py = 0, g_last_pz = 0;
static int32_t  g_last_hp = 0, g_last_armour = 0;
static int      g_end_forced = 0;
static uint32_t g_trig_count = 0u;
static int32_t  g_trigs[OW_TRACE_MAX_TRIG_TICK];
static ow_trace_route_state g_route;

/* Optional loaded CSV input script. */
static ow_trace_keyframe g_kfs[OW_TRACE_MAX_KEYFRAMES];
static uint32_t g_kf_count = 0u;
static uint32_t g_kf_cursor = 0u;
static uint32_t g_kf_held_actions = 0u;

#if defined(_WIN32) || defined(__WATCOMC__)
static tr_handle g_file = TR_INVALID_HANDLE;
static char g_script_buf[TR_SCRIPT_FILE_MAX + 1u];
#endif
static char g_line_buf[TR_LINE_BUF_CAP];

static uint8_t *tr_ptr(uint8_t *base, uint32_t addr)
{
    return base + (size_t)(addr - TR_IMAGE_BASE);
}

static int32_t tr_rd32(const uint8_t *p, size_t off)
{
    int32_t v;
    memcpy(&v, p + off, sizeof v);
    return v;
}

static uint32_t tr_rdu32(const uint8_t *p, size_t off)
{
    uint32_t v;
    memcpy(&v, p + off, sizeof v);
    return v;
}

static int16_t tr_rd16(const uint8_t *p, size_t off)
{
    int16_t v;
    memcpy(&v, p + off, sizeof v);
    return v;
}

static void tr_wr32(uint8_t *p, size_t off, int32_t v)
{
    memcpy(p + off, &v, sizeof v);
}

static int tr_tolower(int c)
{
    return (c >= 'A' && c <= 'Z') ? (c + ('a' - 'A')) : c;
}

static int tr_strieq(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0') {
        if (tr_tolower((unsigned char)*a) != tr_tolower((unsigned char)*b))
            return 0;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static void tr_copy_mission_stem(char *dst, size_t cap, const char *raw)
{
    size_t i = 0u;
    if (cap == 0u)
        return;
    if (raw != NULL) {
        while (*raw != '\0' && i + 1u < cap) {
            unsigned char c = (unsigned char)*raw++;
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-') {
                dst[i++] = (char)c;
            }
        }
    }
    if (i == 0u && cap > 1u) {
        dst[0] = '0';
        i = 1u;
    }
    dst[i] = '\0';
}

static int tr_parse_u32(const char *s, uint32_t *out, const char **endp)
{
    uint32_t v = 0u;
    int base = 10;
    int digits = 0;

    while (*s == ' ' || *s == '\t')
        s++;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16;
        s += 2;
    }
    while (*s != '\0') {
        uint32_t d;
        if (*s >= '0' && *s <= '9')
            d = (uint32_t)(*s - '0');
        else if (base == 16 && *s >= 'a' && *s <= 'f')
            d = (uint32_t)(*s - 'a' + 10);
        else if (base == 16 && *s >= 'A' && *s <= 'F')
            d = (uint32_t)(*s - 'A' + 10);
        else
            break;
        v = v * (uint32_t)base + d;
        digits = 1;
        s++;
    }
    if (endp != NULL)
        *endp = s;
    if (!digits)
        return 0;
    *out = v;
    return 1;
}

static int tr_parse_i32(const char *s, int32_t *out, const char **endp)
{
    int neg = 0;
    uint32_t mag = 0u;
    while (*s == ' ' || *s == '\t')
        s++;
    if (*s == '-') {
        neg = 1;
        s++;
    } else if (*s == '+') {
        s++;
    }
    if (!tr_parse_u32(s, &mag, endp))
        return 0;
    *out = neg ? -(int32_t)mag : (int32_t)mag;
    return 1;
}

/* Safe non-CRT append helpers for deterministic ASCII formatting. */
typedef struct tr_buf {
    char  *dst;
    size_t cap;
    size_t pos;
} tr_buf;

static void tb_putc(tr_buf *b, char c)
{
    if (b->pos + 1u < b->cap)
        b->dst[b->pos++] = c;
}

static void tb_puts(tr_buf *b, const char *s)
{
    while (*s != '\0')
        tb_putc(b, *s++);
}

static void tb_u32(tr_buf *b, uint32_t v)
{
    char tmp[16];
    size_t n = 0u;
    if (v == 0u) {
        tb_putc(b, '0');
        return;
    }
    while (v != 0u && n < sizeof tmp) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u)
        tb_putc(b, tmp[--n]);
}

static void tb_i32(tr_buf *b, int32_t v)
{
    uint32_t mag;
    if (v < 0) {
        tb_putc(b, '-');
        mag = (uint32_t)(-(v + 1)) + 1u;
    } else {
        mag = (uint32_t)v;
    }
    tb_u32(b, mag);
}

static void tb_hex(tr_buf *b, uint32_t v)
{
    static const char hx[] = "0123456789abcdef";
    char tmp[10];
    size_t n = 0u;
    tb_putc(b, '0');
    tb_putc(b, 'x');
    if (v == 0u) {
        tb_putc(b, '0');
        return;
    }
    while (v != 0u && n < sizeof tmp) {
        tmp[n++] = hx[v & 0xFu];
        v >>= 4u;
    }
    while (n > 0u)
        tb_putc(b, tmp[--n]);
}

static void tb_finish(tr_buf *b)
{
    if (b->cap > 0u)
        b->dst[b->pos < b->cap ? b->pos : (b->cap - 1u)] = '\0';
}

static int tr_bytes_eq(const uint8_t *a, const uint8_t *b, size_t n)
{
    size_t i;
    for (i = 0u; i < n; i++) {
        if (a[i] != b[i])
            return 0;
    }
    return 1;
}

static void tr_write_bytes(const char *data, size_t len)
{
#if defined(_WIN32) || defined(__WATCOMC__)
    if (g_file != TR_INVALID_HANDLE && len > 0u) {
        tr_dword wrote = 0u;
        (void)WriteFile(g_file, data, (tr_dword)len, &wrote, NULL);
    }
#else
    (void)data;
    (void)len;
#endif
}

/* -------------------------------------------------------------------------
 * Pure portable helpers (unit-tested in src/hook/test_trace.c)
 * ------------------------------------------------------------------------- */

int ow_trace_parse_script_csv(const char *text, ow_trace_keyframe *out,
                              uint32_t cap, uint32_t *out_count)
{
    const char *p;
    uint32_t n = 0u;
    uint32_t i;

    if (text == NULL || out == NULL || out_count == NULL || cap == 0u)
        return -1;
    *out_count = 0u;
    p = text;

    while (*p != '\0') {
        const char *line = p;
        const char *q;
        ow_trace_keyframe kf;
        const char *e1 = NULL, *e2 = NULL, *e3 = NULL, *e4 = NULL;

        while (*p != '\0' && *p != '\n' && *p != '\r')
            p++;
        while (*p == '\r' || *p == '\n')
            p++;

        q = line;
        while (*q == ' ' || *q == '\t')
            q++;
        if (*q == '\0' || *q == '\r' || *q == '\n' || *q == '#')
            continue;
        if (*q < '0' || *q > '9')
            continue;

        memset(&kf, 0, sizeof kf);
        if (!tr_parse_u32(q, &kf.tick, &e1))
            continue;
        while (*e1 == ' ' || *e1 == '\t')
            e1++;
        if (*e1 != ',')
            continue;
        q = e1 + 1;
        if (!tr_parse_u32(q, &kf.actions, &e2))
            continue;
        while (*e2 == ' ' || *e2 == '\t')
            e2++;
        if (*e2 == ',') {
            q = e2 + 1;
            if (tr_parse_i32(q, &kf.mouse_dx, &e3)) {
                /* Skip optional fractional part (e.g. "0.0") */
                if (*e3 == '.') {
                    e3++;
                    while (*e3 >= '0' && *e3 <= '9')
                        e3++;
                }
                while (*e3 == ' ' || *e3 == '\t')
                    e3++;
                if (*e3 == ',') {
                    q = e3 + 1;
                    (void)tr_parse_i32(q, &kf.mouse_dy, &e4);
                }
            }
        }

        if (n >= cap)
            return -1;
        out[n++] = kf;
    }

    /* Stable insertion sort ascending by tick. */
    for (i = 1u; i < n; i++) {
        ow_trace_keyframe key = out[i];
        uint32_t j = i;
        while (j > 0u && out[j - 1u].tick > key.tick) {
            out[j] = out[j - 1u];
            j--;
        }
        out[j] = key;
    }
    *out_count = n;
    return 0;
}

uint32_t ow_trace_eval_script(const ow_trace_keyframe *kfs, uint32_t count,
                              uint32_t tick, uint32_t *held_actions,
                              uint32_t *cursor, int32_t *out_mdx,
                              int32_t *out_mdy)
{
    int32_t mdx = 0, mdy = 0;
    if (kfs != NULL && cursor != NULL && held_actions != NULL) {
        while (*cursor < count && kfs[*cursor].tick <= tick) {
            *held_actions = kfs[*cursor].actions;
            if (kfs[*cursor].tick == tick) {
                mdx += kfs[*cursor].mouse_dx;
                mdy += kfs[*cursor].mouse_dy;
            }
            (*cursor)++;
        }
    }
    if (out_mdx != NULL)
        *out_mdx = mdx;
    if (out_mdy != NULL)
        *out_mdy = mdy;
    return (held_actions != NULL) ? *held_actions : 0u;
}

/* Exact Mik01 3-waypoint steering law from care_route.txt
 * (docs/handoff.md#reproducing-the-route). */
uint32_t ow_trace_mik01_route_step(ow_trace_route_state *st, uint32_t tick,
                                   int32_t px, int32_t py, int32_t yaw4096,
                                   int32_t end_queued)
{
    int32_t dx, dy, rate, target, err, steering;
    int32_t a = (int32_t)(int16_t)yaw4096;
    uint32_t mask = 0u;

    if (st == NULL)
        return 0u;
    if (st->stage == 0 && py > 47300)
        st->stage = 1;
    if (py > 65700)
        st->stage = 2;

    if (st->stage == 0) {
        dx = 36500 - px;
        dy = 48000 - py;
    } else if (st->stage == 1) {
        dx = 36400 - px;
        dy = 67200 - py;
    } else {
        dx = 44224 - px;
        dy = 62720 - py;
    }

    if (st->valid) {
        int32_t rdiff = a - st->prev_yaw + 6142;
        int32_t rmod = rdiff % 4095;
        if (rmod < 0)
            rmod += 4095;
        rate = rmod - 2047;
    } else {
        rate = 0;
    }

    target = (int32_t)(atan2((double)dx, (double)dy) * 651.8986469);
    {
        int32_t ediff = target - a + 6142;
        int32_t emod = ediff % 4095;
        if (emod < 0)
            emod += 4095;
        err = emod - 2047;
    }
    steering = err - 4 * rate;
    st->prev_yaw = a;
    st->valid = 1;

    if (tick >= 50u && end_queued == 0) {
        int32_t aerr = (err < 0) ? -err : err;
        int32_t adx = (dx < 0) ? -dx : dx;
        int32_t ady = (dy < 0) ? -dy : dy;
        if (steering > 25)
            mask |= OW_TR_ACT_TURN_RIGHT;
        if (steering < -25)
            mask |= OW_TR_ACT_TURN_LEFT;
        if (aerr < 530 && (adx > 330 || ady > 330))
            mask |= OW_TR_ACT_FORWARD;
    }
    return mask;
}

void ow_trace_sort_units(ow_trace_unit_snap *units, uint32_t count)
{
    uint32_t i;
    if (units == NULL)
        return;
    for (i = 1u; i < count; i++) {
        ow_trace_unit_snap key = units[i];
        uint32_t j = i;
        while (j > 0u && units[j - 1u].unit_id > key.unit_id) {
            units[j] = units[j - 1u];
            j--;
        }
        units[j] = key;
    }
}

void ow_trace_sort_unique_i32(int32_t *vals, uint32_t *count)
{
    uint32_t i, n, out_n;
    if (vals == NULL || count == NULL)
        return;
    n = *count;
    for (i = 1u; i < n; i++) {
        int32_t key = vals[i];
        uint32_t j = i;
        while (j > 0u && vals[j - 1u] > key) {
            vals[j] = vals[j - 1u];
            j--;
        }
        vals[j] = key;
    }
    out_n = 0u;
    for (i = 0u; i < n; i++) {
        if (out_n == 0u || vals[i] != vals[out_n - 1u])
            vals[out_n++] = vals[i];
    }
    *count = out_n;
}

size_t ow_trace_format_header(char *buf, size_t cap, const char *mission,
                              int original_sim, uint32_t tick_rate,
                              uint32_t seed, int driver_id,
                              const ow_trace_load_rng *load_rng)
{
    tr_buf b;
    char stem[OW_TRACE_MISSION_CAP];
    b.dst = buf;
    b.cap = cap;
    b.pos = 0u;
    tr_copy_mission_stem(stem, sizeof stem, mission);
    tb_puts(&b, "OWTR ");
    tb_u32(&b, OW_TRACE_SCHEMA_VERSION);
    tb_puts(&b, " mission=");
    tb_puts(&b, stem);
    tb_puts(&b, " original_sim=");
    tb_i32(&b, original_sim ? 1 : 0);
    tb_puts(&b, " tick_rate=");
    tb_u32(&b, tick_rate);
    tb_puts(&b, " seed=");
    tb_u32(&b, seed);
    tb_puts(&b, " driver=");
    tb_i32(&b, driver_id);
    if (load_rng != NULL && load_rng->have_at_load) {
        tb_puts(&b, " rng_at_load=");
        tb_hex(&b, load_rng->at_load);
    }
    if (load_rng != NULL && load_rng->have_after_load) {
        tb_puts(&b, " rng_after_load=");
        tb_hex(&b, load_rng->after_load);
    }
    tb_putc(&b, '\n');
    tb_finish(&b);
    return b.pos;
}

size_t ow_trace_format_tick(char *buf, size_t cap,
                            const ow_trace_tick_snap *snap)
{
    tr_buf b;
    uint32_t i;
    b.dst = buf;
    b.cap = cap;
    b.pos = 0u;

    tb_puts(&b, "T ");
    tb_u32(&b, snap->tick);        tb_putc(&b, ' ');
    tb_i32(&b, snap->dt_ticks);    tb_putc(&b, ' ');
    tb_u32(&b, snap->dt_us);       tb_putc(&b, ' ');
    tb_hex(&b, snap->actions);     tb_putc(&b, ' ');
    tb_i32(&b, snap->mouse_dx);    tb_putc(&b, ' ');
    tb_i32(&b, snap->mouse_dy);    tb_putc(&b, ' ');
    tb_i32(&b, snap->px);          tb_putc(&b, ' ');
    tb_i32(&b, snap->py);          tb_putc(&b, ' ');
    tb_i32(&b, snap->pz);          tb_putc(&b, ' ');
    tb_i32(&b, snap->yaw);         tb_putc(&b, ' ');
    tb_i32(&b, snap->pitch);       tb_putc(&b, ' ');
    tb_i32(&b, snap->roll);        tb_putc(&b, ' ');
    tb_i32(&b, snap->vx);          tb_putc(&b, ' ');
    tb_i32(&b, snap->vy);          tb_putc(&b, ' ');
    tb_i32(&b, snap->vz);          tb_putc(&b, ' ');
    tb_i32(&b, snap->hp);          tb_putc(&b, ' ');
    tb_i32(&b, snap->armour);      tb_putc(&b, ' ');
    tb_i32(&b, snap->fuel);        tb_putc(&b, ' ');
    tb_i32(&b, snap->weapon);      tb_putc(&b, ' ');
    tb_i32(&b, snap->grounded);    tb_putc(&b, ' ');
    tb_hex(&b, snap->mode);        tb_putc(&b, ' ');
    tb_i32(&b, snap->result);      tb_puts(&b, " | ");

    if (snap->trig_count == 0u) {
        tb_putc(&b, '-');
    } else {
        for (i = 0u; i < snap->trig_count; i++) {
            if (i > 0u)
                tb_putc(&b, ',');
            tb_i32(&b, snap->trigs[i]);
        }
    }

    tb_puts(&b, " | ");
    if (snap->unit_count == 0u) {
        tb_putc(&b, '-');
    } else {
        for (i = 0u; i < snap->unit_count; i++) {
            const ow_trace_unit_snap *u = &snap->units[i];
            if (i > 0u)
                tb_putc(&b, ';');
            tb_i32(&b, u->unit_id);     tb_putc(&b, ',');
            tb_i32(&b, u->x);           tb_putc(&b, ',');
            tb_i32(&b, u->y);           tb_putc(&b, ',');
            tb_i32(&b, u->z);           tb_putc(&b, ',');
            tb_i32(&b, u->hp);          tb_putc(&b, ',');
            tb_hex(&b, u->state_flags);
        }
    }

    if (snap->has_rng || snap->has_clock) {
        tb_puts(&b, " |");
        if (snap->has_rng) {
            tb_puts(&b, " r=");
            tb_hex(&b, snap->rng_state);
        }
        if (snap->has_clock) {
            tb_puts(&b, " c=");
            tb_i32(&b, snap->clock_us);
        }
    }

    tb_putc(&b, '\n');
    tb_finish(&b);
    return b.pos;
}

size_t ow_trace_format_footer(char *buf, size_t cap, uint32_t ticks,
                              int32_t final_result, int32_t px, int32_t py,
                              int32_t pz, int32_t hp, int32_t armour)
{
    tr_buf b;
    b.dst = buf;
    b.cap = cap;
    b.pos = 0u;
    tb_puts(&b, "E ticks=");
    tb_u32(&b, ticks);
    tb_puts(&b, " final_result=");
    tb_i32(&b, final_result);
    tb_puts(&b, " final_pos=");
    tb_i32(&b, px); tb_putc(&b, ',');
    tb_i32(&b, py); tb_putc(&b, ',');
    tb_i32(&b, pz);
    tb_puts(&b, " final_hp=");
    tb_i32(&b, hp);
    tb_puts(&b, " final_armour=");
    tb_i32(&b, armour);
    tb_putc(&b, '\n');
    tb_finish(&b);
    return b.pos;
}

void ow_trace_reset_for_test(void)
{
    g_enabled = 0;
    g_original_sim = 1;
    g_windowed = 1;
    g_force_sw = 1;
    g_keep_active = 1;
    g_driver_id = OW_TR_DRIVER_MANUAL;
    g_max_ticks = 0u;
    g_max_sim60 = 0u;
    g_seed_meta = 0u;
    g_out_path[0] = '\0';
    g_mission_override[0] = '\0';
    g_script_path[0] = '\0';
    g_log = NULL;
    g_in_mission = 0;
    g_tick_index = 0u;
    g_cur_actions = 0u;
    g_cur_mdx = 0;
    g_cur_mdy = 0;
    g_trig_count = 0u;
    g_kf_count = 0u;
    g_kf_cursor = 0u;
    g_kf_held_actions = 0u;
    g_end_forced = 0;
    memset(&g_route, 0, sizeof g_route);
    memset(&g_load_rng, 0, sizeof g_load_rng);
    g_rng_reader = NULL;
}

/* -------------------------------------------------------------------------
 * Runtime Environment Probe & Observer Installation
 * ------------------------------------------------------------------------- */

static int tr_getenv(const char *name, char *buf, size_t cap)
{
#if defined(_WIN32) || defined(__WATCOMC__)
    tr_dword n = GetEnvironmentVariableA(name, buf, (tr_dword)cap);
    if (n == 0u || n >= (tr_dword)cap) {
        buf[0] = '\0';
        return 0;
    }
    buf[n] = '\0';
    return 1;
#else
    (void)name;
    if (cap > 0u)
        buf[0] = '\0';
    return 0;
#endif
}

static void tr_load_script_file(void)
{
#if defined(_WIN32) || defined(__WATCOMC__)
    tr_handle fh;
    tr_dword got = 0u;
    if (g_script_path[0] == '\0')
        return;
    fh = CreateFileA(g_script_path, 0x80000000u /* GENERIC_READ */,
                     1u /* FILE_SHARE_READ */, NULL,
                     3u /* OPEN_EXISTING */, 0x80u, NULL);
    if (fh == TR_INVALID_HANDLE) {
        if (g_log != NULL)
            g_log("owhook: [trace] failed to open OW_TRACE_SCRIPT");
        return;
    }
    if (ReadFile(fh, g_script_buf, TR_SCRIPT_FILE_MAX, &got, NULL)) {
        g_script_buf[got] = '\0';
        (void)ow_trace_parse_script_csv(g_script_buf, g_kfs,
                                        OW_TRACE_MAX_KEYFRAMES, &g_kf_count);
    }
    CloseHandle(fh);
#endif
}

void ow_trace_probe_env(ow_trace_log_fn log_fn)
{
    char tmp[128];

    g_log = log_fn;
    g_enabled = 0;
    g_original_sim = 1;
    g_windowed = 1;
    g_force_sw = 1;
    g_keep_active = 1;
    g_driver_id = OW_TR_DRIVER_MANUAL;
    g_max_ticks = 0u;
    g_max_sim60 = 0u;
    g_seed_meta = 0u;
    g_out_path[0] = '\0';
    g_mission_override[0] = '\0';
    g_script_path[0] = '\0';
    g_kf_count = 0u;

    if (!tr_getenv("OW_TRACE_OUT", g_out_path, sizeof g_out_path) ||
        g_out_path[0] == '\0') {
        return;
    }

    g_enabled = 1;

    if (tr_getenv("OW_TRACE_ORIGINAL_SIM", tmp, sizeof tmp)) {
        if (tmp[0] == '0' && tmp[1] == '\0')
            g_original_sim = 0;
        else
            g_original_sim = 1;
    }
    if (tr_getenv("OW_TRACE_WINDOWED", tmp, sizeof tmp) && tmp[0] == '0')
        g_windowed = 0;
    if (tr_getenv("OW_TRACE_D3D", tmp, sizeof tmp) && tmp[0] == '1')
        g_force_sw = 0;
    if (tr_getenv("OW_TRACE_KEEP_ACTIVE", tmp, sizeof tmp) && tmp[0] == '0')
        g_keep_active = 0;
    if (tr_getenv("OW_TRACE_MISSION", tmp, sizeof tmp))
        tr_copy_mission_stem(g_mission_override, sizeof g_mission_override, tmp);
    if (tr_getenv("OW_TRACE_MAX_TICKS", tmp, sizeof tmp))
        (void)tr_parse_u32(tmp, &g_max_ticks, NULL);
    if (tr_getenv("OW_TRACE_MAX_SIM60", tmp, sizeof tmp))
        (void)tr_parse_u32(tmp, &g_max_sim60, NULL);
    if (tr_getenv("OW_TRACE_SEED", tmp, sizeof tmp))
        (void)tr_parse_u32(tmp, &g_seed_meta, NULL);
    if (tr_getenv("OW_TRACE_SCRIPT", g_script_path, sizeof g_script_path) &&
        g_script_path[0] != '\0') {
        g_driver_id = OW_TR_DRIVER_SCRIPT;
    }
    if (tr_getenv("OW_TRACE_DRIVER", tmp, sizeof tmp)) {
        if (tr_strieq(tmp, "idle") || tr_strieq(tmp, "0"))
            g_driver_id = OW_TR_DRIVER_IDLE;
        else if (tr_strieq(tmp, "mik01_route") || tr_strieq(tmp, "care_route") ||
                 tr_strieq(tmp, "1"))
            g_driver_id = OW_TR_DRIVER_MIK01_ROUTE;
        else if (tr_strieq(tmp, "script") || tr_strieq(tmp, "2"))
            g_driver_id = OW_TR_DRIVER_SCRIPT;
        else if (tr_strieq(tmp, "manual") || tr_strieq(tmp, "99"))
            g_driver_id = OW_TR_DRIVER_MANUAL;
    }

    if (g_log != NULL) {
        g_log(g_original_sim
                  ? "owhook: [trace] OW_TRACE_OUT set (original_sim=1 observer mode)"
                  : "owhook: [trace] OW_TRACE_OUT set (original_sim=0 replacement mode)");
    }
}

int ow_trace_enabled(void)      { return g_enabled; }
int ow_trace_original_sim(void) { return g_enabled && g_original_sim; }
int ow_trace_windowed(void)     { return g_enabled && g_windowed; }
int ow_trace_force_sw(void)     { return g_enabled && g_force_sw; }
const char *ow_trace_mission(void) { return g_mission_override; }

void *ow_trace_orig_loading_screen(void)   { return g_orig_loading_screen; }
void *ow_trace_orig_mission_run(void)      { return g_orig_mission_run; }
void *ow_trace_orig_mission_sim_tick(void) { return g_orig_mission_sim_tick; }
void *ow_trace_orig_trigger_fire(void)     { return g_orig_trigger_fire; }
void *ow_trace_orig_trigger_match(void)    { return g_orig_trigger_match; }
void *ow_trace_orig_message_pump(void)     { return g_orig_message_pump; }
void *ow_trace_orig_display_set_mode(void) { return g_orig_display_set_mode; }
void *ow_trace_orig_load_entities(void)    { return g_orig_load_entities; }

int ow_trace_install_observers(uint8_t *exe_base,
                               const ow_trace_observer_targets *targets,
                               ow_trace_tramp_fn make_tramp,
                               ow_trace_jmp_fn apply_jmp,
                               ow_trace_log_fn log_fn)
{
    static const struct {
        uint32_t addr;
        uint8_t  bytes[8];
        int      stolen;
        int      need_tramp;
    } sites[9] = {
        { TR_VA_LOADING_SCREEN,   {0x53, 0x51, 0x56, 0x57, 0x55},                   5, 1 },
        { TR_VA_MISSION_RUN,      {0x53, 0x51, 0x52, 0x56, 0x57, 0x55},             6, 1 },
        { TR_VA_MISSION_SIM_TICK, {0x53, 0x51, 0x52, 0x56, 0x57},                   5, 1 },
        { TR_VA_TRIGGER_FIRE,     {0x53, 0x51, 0x52, 0x56, 0x89, 0xC1},             6, 1 },
        { TR_VA_TRIGGER_MATCH,    {0x53, 0x51, 0x56, 0x57, 0x55},                   5, 1 },
        { TR_VA_MESSAGE_PUMP,     {0x53, 0x51, 0x52, 0x56, 0x57},                   5, 1 },
        { TR_VA_DISPLAY_SET_MODE, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x24, 0x89, 0xC6}, 8, 1 },
        { TR_VA_SETTINGS_SAVE,    {0x53, 0x51, 0x52, 0x56, 0x83, 0xEC, 0x04},       7, 0 },
        { TR_VA_LOAD_ENTITIES,    {0x53, 0x51, 0x52, 0x56, 0x57},                   5, 1 }
    };
    const void *hooks[9];
    void **tramps[9];
    int i, installed = 0;

    if (exe_base == NULL || targets == NULL || make_tramp == NULL ||
        apply_jmp == NULL) {
        return 0;
    }

    hooks[0] = targets->loading_screen;
    hooks[1] = targets->mission_run;
    hooks[2] = targets->mission_sim_tick;
    hooks[3] = targets->trigger_fire;
    hooks[4] = targets->trigger_match;
    hooks[5] = targets->message_pump;
    hooks[6] = targets->display_set_mode;
    hooks[7] = targets->settings_save;
    hooks[8] = targets->load_entities;

    tramps[0] = &g_orig_loading_screen;
    tramps[1] = &g_orig_mission_run;
    tramps[2] = &g_orig_mission_sim_tick;
    tramps[3] = &g_orig_trigger_fire;
    tramps[4] = &g_orig_trigger_match;
    tramps[5] = &g_orig_message_pump;
    tramps[6] = &g_orig_display_set_mode;
    tramps[7] = NULL;
    tramps[8] = &g_orig_load_entities;

    for (i = 0; i < 9; i++) {
        uint8_t *s = tr_ptr(exe_base, sites[i].addr);
        if (hooks[i] == NULL)
            continue;
        if (!tr_bytes_eq(s, sites[i].bytes, (size_t)sites[i].stolen)) {
            if (log_fn != NULL)
                log_fn("owhook: [trace] observer site prologue mismatch");
            continue;
        }
        if (sites[i].need_tramp && tramps[i] != NULL) {
            *tramps[i] = make_tramp(s, sites[i].stolen);
            if (*tramps[i] == NULL) {
                if (log_fn != NULL)
                    log_fn("owhook: [trace] trampoline allocation failed");
                continue;
            }
        }
        if (apply_jmp(s, hooks[i], sites[i].stolen))
            installed++;
    }

    if (log_fn != NULL) {
        char msg[128];
        tr_buf b;
        b.dst = msg;
        b.cap = sizeof msg;
        b.pos = 0u;
        tb_puts(&b, "owhook: [trace] installed ");
        tb_i32(&b, installed);
        tb_puts(&b, " observer hooks (original simulation preserved)");
        tb_finish(&b);
        log_fn(msg);
    }
    return installed;
}

/* -------------------------------------------------------------------------
 * Input Mapping & Injection (reads outwars.exe's own binding table 0x1355BC4)
 * ------------------------------------------------------------------------- */

static uint8_t tr_binding_dik(const uint8_t *table, uint32_t binding)
{
    uint8_t k0 = table[binding * 2u];
    uint8_t k1 = table[binding * 2u + 1u];
    return (k0 != 0u) ? k0 : k1;
}

static int tr_binding_is_down(const uint8_t *merged, const uint8_t *table,
                              const uint8_t *ptr_table,
                              const uint8_t *ptr_buttons,
                              uint32_t binding)
{
    uint8_t k0 = table[binding * 2u];
    uint8_t k1 = table[binding * 2u + 1u];
    uint8_t pc = ptr_table[binding];
    if (k0 != 0u && merged[k0] != 0u)
        return 1;
    if (k1 != 0u && merged[k1] != 0u)
        return 1;
    if (pc != 0u && pc < 8u && ptr_buttons[pc] != 0u)
        return 1;
    return 0;
}

static void tr_set_binding(uint8_t *merged, const uint8_t *table,
                           const uint8_t *ptr_table, uint8_t *ptr_buttons,
                           uint32_t binding)
{
    uint8_t k = tr_binding_dik(table, binding);
    if (k != 0u) {
        merged[k] = 1u;
    } else {
        uint8_t pc = ptr_table[binding];
        if (pc != 0u && pc < 8u)
            ptr_buttons[pc] = 1u;
    }
}

static void tr_inject_actions(uint8_t *exe_base, uint32_t actions,
                              int32_t mdx, int32_t mdy)
{
    uint8_t *merged = tr_ptr(exe_base, TR_VA_MERGED_KEYS);
    const uint8_t *table = tr_ptr(exe_base, TR_VA_KEY_BINDINGS);
    const uint8_t *ptr_table = tr_ptr(exe_base, TR_VA_PTR_BINDINGS);
    uint8_t *ptr_buttons = tr_ptr(exe_base, TR_VA_PTR_BUTTONS);
    const uint8_t *p0 = tr_ptr(exe_base, TR_VA_PLAYERS);
    int glider = (p0[0x49u] != 0u);

    /* Clear merged keyboard + pointer button tables so host noise never leaks. */
    memset(merged, 0, 256u);
    memset(ptr_buttons, 0, 8u);

    if (glider) {
        if (actions & OW_TR_ACT_FORWARD)      tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x29u);
        if (actions & OW_TR_ACT_BACK)         tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x28u);
        if (actions & OW_TR_ACT_TURN_LEFT)    tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x2Au);
        if (actions & OW_TR_ACT_TURN_RIGHT)   tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x2Bu);
        if (actions & OW_TR_ACT_STRAFE_LEFT)  tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x2Cu);
        if (actions & OW_TR_ACT_STRAFE_RIGHT) tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x2Du);
    } else {
        if (actions & OW_TR_ACT_FORWARD)      tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x22u);
        if (actions & OW_TR_ACT_BACK)         tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x23u);
        if (actions & OW_TR_ACT_TURN_LEFT)    tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x24u);
        if (actions & OW_TR_ACT_TURN_RIGHT)   tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x25u);
        if (actions & OW_TR_ACT_STRAFE_LEFT)  tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x26u);
        if (actions & OW_TR_ACT_STRAFE_RIGHT) tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x27u);
    }
    if (actions & OW_TR_ACT_JUMP)           tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x2Eu);
    if (actions & OW_TR_ACT_CROUCH)         tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x2Fu);
    if (actions & OW_TR_ACT_GLIDER)         tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x30u);
    if (actions & OW_TR_ACT_FIRE_PRIMARY)   tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x31u);
    if (actions & OW_TR_ACT_WEAP_NEXT)      tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x32u);
    if (actions & OW_TR_ACT_WEAP_PREV)      tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x33u);
    if (actions & OW_TR_ACT_FIRE_SECONDARY) tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x3Bu);
    if (actions & OW_TR_ACT_CAMERA_TOGGLE)  tr_set_binding(merged, table, ptr_table, ptr_buttons, 0x49u);

    if (mdx != 0 || mdy != 0) {
        uint8_t *mouse = tr_ptr(exe_base, TR_VA_MOUSE_STATE);
        tr_wr32(mouse, 0x288u, mdx);
        tr_wr32(mouse, 0x28Cu, mdy);
    }
}

static uint32_t tr_sample_actions(uint8_t *exe_base, int32_t *out_mdx,
                                  int32_t *out_mdy)
{
    const uint8_t *merged = tr_ptr(exe_base, TR_VA_MERGED_KEYS);
    const uint8_t *table = tr_ptr(exe_base, TR_VA_KEY_BINDINGS);
    const uint8_t *ptr_table = tr_ptr(exe_base, TR_VA_PTR_BINDINGS);
    const uint8_t *ptr_buttons = tr_ptr(exe_base, TR_VA_PTR_BUTTONS);
    const uint8_t *p0 = tr_ptr(exe_base, TR_VA_PLAYERS);
    const uint8_t *mouse = tr_ptr(exe_base, TR_VA_MOUSE_STATE);
    int glider = (p0[0x49u] != 0u);
    uint32_t a = 0u;

    if (glider) {
        if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x29u)) a |= OW_TR_ACT_FORWARD;
        if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x28u)) a |= OW_TR_ACT_BACK;
        if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x2Au)) a |= OW_TR_ACT_TURN_LEFT;
        if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x2Bu)) a |= OW_TR_ACT_TURN_RIGHT;
        if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x2Cu)) a |= OW_TR_ACT_STRAFE_LEFT;
        if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x2Du)) a |= OW_TR_ACT_STRAFE_RIGHT;
    } else {
        if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x22u)) a |= OW_TR_ACT_FORWARD;
        if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x23u)) a |= OW_TR_ACT_BACK;
        if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x24u)) a |= OW_TR_ACT_TURN_LEFT;
        if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x25u)) a |= OW_TR_ACT_TURN_RIGHT;
        if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x26u)) a |= OW_TR_ACT_STRAFE_LEFT;
        if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x27u)) a |= OW_TR_ACT_STRAFE_RIGHT;
    }
    if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x2Eu)) a |= OW_TR_ACT_JUMP;
    if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x2Fu)) a |= OW_TR_ACT_CROUCH;
    if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x30u)) a |= OW_TR_ACT_GLIDER;
    if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x31u)) a |= OW_TR_ACT_FIRE_PRIMARY;
    if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x32u)) a |= OW_TR_ACT_WEAP_NEXT;
    if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x33u)) a |= OW_TR_ACT_WEAP_PREV;
    if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x3Bu)) a |= OW_TR_ACT_FIRE_SECONDARY;
    if (tr_binding_is_down(merged, table, ptr_table, ptr_buttons, 0x49u)) a |= OW_TR_ACT_CAMERA_TOGGLE;

    *out_mdx = tr_rd32(mouse, 0x288u);
    *out_mdy = tr_rd32(mouse, 0x28Cu);
    return a;
}

/* -------------------------------------------------------------------------
 * Mission Lifecycle & Per-Tick Recording Hooks
 * ------------------------------------------------------------------------- */

void ow_trace_keep_window_active(uint8_t *exe_base)
{
    if (!g_enabled || !g_keep_active || exe_base == NULL)
        return;
    tr_wr32(tr_ptr(exe_base, TR_VA_WINDOW_ACTIVE), 0u, 1);
}

void ow_trace_prepare_display_mode(uint8_t *exe_base, uint8_t *display_obj)
{
    if (!g_enabled || exe_base == NULL)
        return;
    if (g_force_sw)
        tr_wr32(tr_ptr(exe_base, TR_VA_D3D_FLAG), 0u, 0);
    if (g_windowed && display_obj != NULL)
        tr_wr32(display_obj, 0x70u, 0);
}

void ow_trace_on_mission_begin(uint8_t *exe_base)
{
    const char *mname = "unknown";
    size_t len;

    if (!g_enabled || exe_base == NULL)
        return;

    g_in_mission = 1;
    g_tick_index = 0u;
    g_trig_count = 0u;
    g_kf_cursor = 0u;
    g_kf_held_actions = 0u;
    g_end_forced = 0;
    g_last_px = g_last_py = g_last_pz = 0;
    g_last_hp = g_last_armour = 0;
    memset(&g_route, 0, sizeof g_route);

    if (g_driver_id == OW_TR_DRIVER_SCRIPT && g_kf_count == 0u)
        tr_load_script_file();

    if (g_mission_override[0] != '\0') {
        mname = g_mission_override;
    } else {
        const char *live = (const char *)tr_ptr(exe_base, TR_VA_MISSION_NAME);
        if (live[0] != '\0')
            mname = live;
    }

#if defined(_WIN32) || defined(__WATCOMC__)
    if (g_file != TR_INVALID_HANDLE) {
        CloseHandle(g_file);
        g_file = TR_INVALID_HANDLE;
    }
    g_file = CreateFileA(g_out_path, 0x40000000u /* GENERIC_WRITE */,
                         1u /* FILE_SHARE_READ */, NULL,
                         2u /* CREATE_ALWAYS */, 0x80u, NULL);
    if (g_file == TR_INVALID_HANDLE && g_log != NULL)
        g_log("owhook: [trace] failed to create OW_TRACE_OUT file");
#endif

    len = ow_trace_format_header(g_line_buf, sizeof g_line_buf, mname,
                                 g_original_sim, 60u, g_seed_meta, g_driver_id,
                                 &g_load_rng);
    tr_write_bytes(g_line_buf, len);
    /* the states belong to this mission's load; a later mission notes its own */
    memset(&g_load_rng, 0, sizeof g_load_rng);
}

void ow_trace_on_mission_end(uint8_t *exe_base, int32_t mission_ret)
{
    size_t len;
    int32_t final_res = mission_ret & 0xFF;

    if (!g_enabled || !g_in_mission)
        return;

    if (exe_base != NULL) {
        const uint8_t *q = tr_ptr(exe_base, TR_VA_END_QUEUE);
        if (q[0x34u] != 0u)
            final_res = (int32_t)q[0x34u];
    }
    if (g_end_forced)
        final_res = 0;

    len = ow_trace_format_footer(g_line_buf, sizeof g_line_buf, g_tick_index,
                                 final_res, g_last_px, g_last_py, g_last_pz,
                                 g_last_hp, g_last_armour);
    tr_write_bytes(g_line_buf, len);
    g_in_mission = 0;

#if defined(_WIN32) || defined(__WATCOMC__)
    if (g_file != TR_INVALID_HANDLE) {
        CloseHandle(g_file);
        g_file = TR_INVALID_HANDLE;
    }
#endif
    (void)exe_base;
}

void ow_trace_shutdown(void)
{
#if defined(_WIN32) || defined(__WATCOMC__)
    if (g_file != TR_INVALID_HANDLE) {
        CloseHandle(g_file);
        g_file = TR_INVALID_HANDLE;
    }
#endif
    g_in_mission = 0;
}

void ow_trace_note_trigger(int32_t trigger_index)
{
    if (!g_enabled || !g_in_mission || trigger_index < 0)
        return;
    if (g_trig_count < OW_TRACE_MAX_TRIG_TICK)
        g_trigs[g_trig_count++] = trigger_index;
}

void ow_trace_note_trigger_ptr(uint8_t *exe_base, const uint8_t *trig_ptr)
{
    const uint8_t *base_trigs;
    int32_t count;
    uintptr_t diff;
    int32_t idx;

    if (!g_enabled || !g_in_mission || exe_base == NULL || trig_ptr == NULL)
        return;
    count = tr_rd32(tr_ptr(exe_base, TR_VA_TRIG_COUNT), 0u);
    base_trigs = tr_ptr(exe_base, TR_VA_TRIGGERS);
    if (trig_ptr < base_trigs)
        return;
    diff = (uintptr_t)(trig_ptr - base_trigs);
    if ((diff % 0x14u) != 0u)
        return;
    idx = (int32_t)(diff / 0x14u);
    if (idx >= 0 && idx < count)
        ow_trace_note_trigger(idx);
}

void ow_trace_set_rng_reader(ow_trace_rng_fn fn)
{
    g_rng_reader = fn;
}

void ow_trace_load_rng_note(ow_trace_load_rng *st, int at_end, uint32_t state)
{
    if (st == NULL)
        return;
    if (!at_end) {
        /* a new load: forget the states of any earlier one */
        memset(st, 0, sizeof *st);
        st->at_load = state;
        st->have_at_load = 1;
    } else {
        st->after_load = state;
        st->have_after_load = 1;
    }
}

void ow_trace_note_load_rng(int at_end)
{
    if (!g_enabled || g_rng_reader == NULL)
        return;
    ow_trace_load_rng_note(&g_load_rng, at_end, g_rng_reader());
}

void ow_trace_pre_sim_tick(uint8_t *exe_base)
{
    if (!g_enabled || !g_in_mission || exe_base == NULL)
        return;

    /* the state this tick's draws start from, before anything here runs */
    g_have_tick_rng = 0;
    if (g_rng_reader != NULL) {
        g_tick_rng = g_rng_reader();
        g_have_tick_rng = 1;
    }

    ow_trace_keep_window_active(exe_base);
    g_trig_count = 0u;
    g_cur_actions = 0u;
    g_cur_mdx = 0;
    g_cur_mdy = 0;

    if (g_driver_id == OW_TR_DRIVER_IDLE) {
        tr_inject_actions(exe_base, 0u, 0, 0);
    } else if (g_driver_id == OW_TR_DRIVER_MIK01_ROUTE) {
        const uint8_t *p0 = tr_ptr(exe_base, TR_VA_PLAYERS);
        const uint8_t *q = tr_ptr(exe_base, TR_VA_END_QUEUE);
        int32_t px = tr_rd32(p0, 0x24u);
        int32_t py = tr_rd32(p0, 0x28u);
        int32_t yaw = (int32_t)tr_rd16(p0, 0x34u);
        int32_t end_q = tr_rd32(q, 0x30u);
        g_cur_actions = ow_trace_mik01_route_step(&g_route, g_tick_index,
                                                  px, py, yaw, end_q);
        tr_inject_actions(exe_base, g_cur_actions, 0, 0);
    } else if (g_driver_id == OW_TR_DRIVER_SCRIPT) {
        g_cur_actions = ow_trace_eval_script(g_kfs, g_kf_count, g_tick_index,
                                             &g_kf_held_actions, &g_kf_cursor,
                                             &g_cur_mdx, &g_cur_mdy);
        tr_inject_actions(exe_base, g_cur_actions, g_cur_mdx, g_cur_mdy);
    } else {
        g_cur_actions = tr_sample_actions(exe_base, &g_cur_mdx, &g_cur_mdy);
    }
}

void ow_trace_post_sim_tick(uint8_t *exe_base)
{
    static ow_trace_tick_snap snap;
    const uint8_t *p0;
    uint8_t *q;
    int32_t q_cnt, elapsed60;
    int32_t wslot, wid;
    uint32_t mode = 0u;
    int32_t sq_count, live_count, i;
    const uint8_t *squads;
    uint8_t *const *live_table;
    size_t len;

    if (!g_enabled || !g_in_mission || exe_base == NULL)
        return;

    memset(&snap, 0, sizeof snap);
    p0 = tr_ptr(exe_base, TR_VA_PLAYERS);
    q = tr_ptr(exe_base, TR_VA_END_QUEUE);

    snap.tick = g_tick_index;
    snap.dt_ticks = (int32_t)tr_rd16(tr_ptr(exe_base, TR_VA_FRAME_DT_TICKS), 0u);
    snap.dt_us = tr_rdu32(tr_ptr(exe_base, TR_VA_FRAME_ELAPSED_US), 0u);
    snap.actions = g_cur_actions;
    snap.mouse_dx = g_cur_mdx;
    snap.mouse_dy = g_cur_mdy;

    snap.px = tr_rd32(p0, 0x24u);
    snap.py = tr_rd32(p0, 0x28u);
    snap.pz = tr_rd32(p0, 0x2Cu);
    snap.pitch = (int32_t)tr_rd16(p0, 0x30u);
    snap.roll  = (int32_t)tr_rd16(p0, 0x32u);
    snap.yaw   = (int32_t)tr_rd16(p0, 0x34u);

    snap.vx = tr_rd32(p0, 0xB4u);
    snap.vy = tr_rd32(p0, 0xB8u);
    snap.vz = tr_rd32(p0, 0xBCu);

    snap.hp     = (int32_t)tr_rd16(p0, 0x20u);
    snap.armour = (int32_t)tr_rd16(p0, 0x4604u);
    snap.fuel   = (int32_t)tr_rd16(p0, 0x9Cu);

    wslot = (int32_t)(int8_t)p0[0x55Cu];
    wid = -1;
    if (wslot >= 0 && wslot < 7)
        wid = tr_rd32(p0, 0x40Cu + (size_t)wslot * 0x38u);
    snap.weapon = wid;
    snap.grounded = (p0[0x5Du] == 0u) ? 1 : 0;

    if (p0[0x49u] != 0u)
        mode |= OW_TR_MODE_GLIDER;
    if (p0[0x5Cu] != 0u)
        mode |= OW_TR_MODE_JET;
    if (p0[0x4Bu] != 0u)
        mode |= OW_TR_MODE_UNDERWATER;
    if (snap.hp <= 0 || tr_rd16(p0, 0x4610u) > 0 || tr_rd16(p0, 0x4612u) > 0 ||
        p0[0x4630u] != 0u) {
        mode |= OW_TR_MODE_DEAD;
    }

    q_cnt = tr_rd32(q, 0x30u);
    if (q_cnt > 0)
        mode |= OW_TR_MODE_END_QUEUED;
    snap.mode = mode;

    if (q[0x34u] != 0u)
        snap.result = (int32_t)q[0x34u];
    else if (q_cnt > 0)
        snap.result = (int32_t)q[0x14u];
    else
        snap.result = 0;

    /* Copy and deduplicate triggers fired during this tick. */
    snap.trig_count = g_trig_count;
    for (i = 0; i < (int32_t)g_trig_count; i++)
        snap.trigs[i] = g_trigs[i];
    ow_trace_sort_unique_i32(snap.trigs, &snap.trig_count);

    /* Snapshot squads/units sorted by numeric .MIS unit_id. */
    sq_count = tr_rd32(tr_ptr(exe_base, TR_VA_SQUAD_COUNT), 0u);
    live_count = tr_rd32(tr_ptr(exe_base, TR_VA_LIVE_TABLE_COUNT), 0u);
    squads = tr_ptr(exe_base, TR_VA_SQUADS);
    live_table = (uint8_t *const *)tr_ptr(exe_base, TR_VA_LIVE_TABLE);

    if (sq_count > (int32_t)OW_TRACE_MAX_UNITS)
        sq_count = (int32_t)OW_TRACE_MAX_UNITS;

    for (i = 0; i < sq_count; i++) {
        const uint8_t *s = squads + (size_t)i * 0xE8u;
        ow_trace_unit_snap u;
        int32_t alive_cnt = (int32_t)(int8_t)s[0x3Bu];
        int32_t sq_size = (int32_t)(int8_t)s[0x39u];
        int32_t first_live = (int32_t)tr_rd16(s, 0x3Cu);
        uint32_t uflags = 0u;
        int32_t hp_sum = 0;
        int32_t m;

        if (s[0x40u] != 0u) uflags |= OW_TR_UFLAG_ACTIVE;
        if (alive_cnt > 0)  uflags |= OW_TR_UFLAG_ALIVE;
        if (s[0x3Fu] != 0u) uflags |= OW_TR_UFLAG_MATERIALIZED;
        if (s[0xA5u] != 0u) uflags |= OW_TR_UFLAG_PLAYER;

        u.unit_id = (int32_t)(int8_t)s[0x20u];
        for (m = 0; m < sq_size; m++) {
            int32_t lidx = first_live + m;
            if (lidx >= 0 && lidx < live_count && live_table[lidx] != NULL) {
                int32_t mhp = (int32_t)tr_rd16(live_table[lidx], 0x20u);
                if (mhp > 0)
                    hp_sum += mhp;
            }
        }
        if (s[0xA5u] != 0u && sq_size <= 0) {
            u.x = snap.px;
            u.y = snap.py;
            u.z = snap.pz;
            hp_sum = snap.hp;
        } else if (s[0xA5u] != 0u && alive_cnt > 0) {
            /* Wingman squads copy player pos into +0x48 as a rally anchor;
             * +0x54..+0x5C holds the actual alive member centroid. */
            u.x = tr_rd32(s, 0x54u);
            u.y = tr_rd32(s, 0x58u);
            u.z = tr_rd32(s, 0x5Cu);
        } else {
            u.x = tr_rd32(s, 0x48u);
            u.y = tr_rd32(s, 0x4Cu);
            u.z = tr_rd32(s, 0x50u);
        }
        u.hp = hp_sum;
        u.state_flags = uflags;
        if (snap.unit_count < OW_TRACE_MAX_UNITS)
            snap.units[snap.unit_count++] = u;
    }
    ow_trace_sort_units(snap.units, snap.unit_count);
    snap.has_rng = g_have_tick_rng;
    snap.rng_state = g_tick_rng;
    snap.has_clock = 1;
    snap.clock_us = tr_rd32(tr_ptr(exe_base, TR_VA_OBJECTIVE), 4u);

    len = ow_trace_format_tick(g_line_buf, sizeof g_line_buf, &snap);
    tr_write_bytes(g_line_buf, len);

    g_last_px = snap.px;
    g_last_py = snap.py;
    g_last_pz = snap.pz;
    g_last_hp = snap.hp;
    g_last_armour = snap.armour;
    g_tick_index++;

    /* Optional clean cap exit via the game's own end queue. */
    elapsed60 = tr_rd32(q, 0x38u);
    if (!g_end_forced && q_cnt == 0) {
        int hit_ticks = (g_max_ticks > 0u && g_tick_index >= g_max_ticks);
        int hit_sim60 = (g_max_sim60 > 0u && elapsed60 >= (int32_t)g_max_sim60);
        if (hit_ticks || hit_sim60) {
            tr_wr32(q, 0x10u, 0);
            q[0x14u] = 0u;
            tr_wr32(q, 0x30u, 1);
            g_end_forced = 1;
        }
    }
}

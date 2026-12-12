/* Parity checks for the motion sampling cores against hand-computed
 * expectations from the disassembly (0x414FE0, 0x415134, 0x415578).
 * Exit code is the number of failed checks. */
#include "owhook.h"
#include <stdio.h>
#ifdef __WATCOMC__
#include <float.h>
#endif
#include <string.h>

static int failures;

static void expect3(const char *name, const int16_t got[3],
                    int32_t x, int32_t y, int32_t z)
{
    if (got[0] != x || got[1] != y || got[2] != z) {
        printf("FAIL %-30s got (%d,%d,%d) want (%d,%d,%d)\n", name,
               (int)got[0], (int)got[1], (int)got[2], (int)x, (int)y, (int)z);
        failures++;
    } else {
        printf("ok   %-30s\n", name);
    }
}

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

/* one channel: 3 frames, 1 vector per frame (vector 0 is this channel) */
static int16_t pool[3 * 4];
static uint8_t rec_bytes[0x14];

static void build_record(int32_t frames, int32_t ticks_scaled, int32_t tpf_byte)
{
    int32_t *r = (int32_t *)rec_bytes;
    memset(rec_bytes, 0, sizeof rec_bytes);
    r[0] = frames;
    r[1] = (int32_t)(uintptr_t)pool;
    r[2] = 1; /* vectors per frame */
    r[3] = ticks_scaled;
    rec_bytes[0x10] = (uint8_t)tpf_byte;
    pool[0] = 0;    pool[1] = 100;  pool[2] = -2000; pool[3] = 0;
    pool[4] = 1000; pool[5] = 100;  pool[6] = 2000;  pool[7] = 0;
    pool[8] = 2000; pool[9] = -1000; pool[10] = 0;   pool[11] = 0;
}

static void channel_at(const char *name, int32_t time, int32_t loop,
                       int32_t x, int32_t y, int32_t z)
{
    int32_t slot[4];
    memset(slot, 0, sizeof slot);
    ow_motion_sample_channel(slot, rec_bytes, time, loop);
    expect3(name, (const int16_t *)((uint8_t *)slot + 4), x, y, z);
}


static void skel_cases(void)
{
    static uint8_t tab[0x49];
    static uint8_t node[0x40];
    static uint8_t actor[18 * 0x10];
    static uint8_t stab[0x48];
    int i;
    memset(tab, 0, sizeof tab);
    memset(node, 0, sizeof node);
    node[0] = 5;
    node[0x34] = 3;
    ow_skeleton_add_node(tab, node);
    expect_i("skel node slot",
             (int32_t)(uintptr_t)node
                 == (int32_t)*(const int32_t *)(tab + 8), 1);
    expect_i("skel flag", tab[0x48], 1);
    node[0] = 4;
    ow_skeleton_add_node(tab, node);
    expect_i("skel nontrans slot",
             (int32_t)*(const int32_t *)(tab + 8) != 0, 1);
    ow_skeleton_clear(tab);
    expect_i("skel cleared", tab[8] == 0 && tab[0x48] == 0, 1);
    for (i = 0; i < 18; i++)
        *(int32_t *)(stab + i * 4) = 100 + i;
    memset(actor, 0x5A, sizeof actor);
    ow_actor_set_skeleton(actor, stab);
    expect_i("actor slot0", *(const int32_t *)actor,
             (int32_t)(uintptr_t)stab);
    expect_i("actor slot17", *(const int32_t *)(actor + 17 * 0x10),
             (int32_t)(uintptr_t)(stab + 17 * 4));
    expect_i("actor slot c zero",
             *(const int32_t *)(actor + 0xC), 0);
}


/* ---- motion_read_named / skeleton / playback cases ---- */
static int32_t mr_slot;
static int mr_reads;
static int32_t mr_named_data[2 + 160];
static uint8_t mr_out[0x200];
static uint8_t mr_cursor_area[8];
static uint8_t mr_named[512];
static uint8_t mr_arc[0x150];
static const char mr_name[] = "x";
static ow_motion_read_globals MRG;
static int mr_bind_calls;
static int32_t mr_key;
static int32_t mr_open_eax;
static int32_t mr_open_edx;
static int32_t mr_read_eax;
static int32_t mr_read_sizes[4];
static int mr_close_entries;
static int32_t mr_close_edx;
static uint32_t mr_seq[260];
static int mr_seq_n;
static int mr_next_head;
static int32_t mr_handle;
static int mr_file_closes;
static int mr_freads;
static int mr_approach_calls;
static int32_t mr_approach_ebx;

static void mr_seq_push(uint32_t va)
{
    if (mr_seq_n < 260)
        mr_seq[mr_seq_n] = va;
    mr_seq_n++;
}

static int32_t mr_regs(uint32_t va, ow_cb_args *a)
{
    mr_seq_push(va);
    switch (va) {
    case 0x4CD5E8: /* ff_open_entry(archive, name) */
        mr_open_eax = a->eax;
        mr_open_edx = a->edx;
        mr_next_head = 1;
        return mr_slot;
    case 0x4CD760: /* ff_read(archive, slot, buf, size) */
        mr_read_eax = a->eax;
        if (mr_reads < 4)
            mr_read_sizes[mr_reads] = a->ecx;
        mr_reads++;
        memcpy((void *)(uintptr_t)a->ebx,
               (const uint8_t *)mr_named_data
                   + (mr_next_head ? 0 : 4),
               (size_t)a->ecx);
        mr_next_head = 0;
        return 0;
    case 0x4CD6CC: /* ff_close_entry(archive, slot) */
        mr_close_entries++;
        mr_close_edx = a->edx;
        return 1;
    case 0x4CDC84: /* set_start edge predicate */
        return mr_key;
    case 0x4CE158: /* file_open(name) */
        mr_next_head = 1;
        return mr_handle;
    case 0x4CE4D8: /* file read(handle, buf edx, size ebx) */
        mr_freads++;
        memcpy((void *)(uintptr_t)a->edx,
               (const uint8_t *)mr_named_data
                   + (mr_next_head ? 0 : 4),
               (size_t)a->ebx);
        mr_next_head = 0;
        return 0;
    case 0x4CE640: /* file close(handle) */
        mr_file_closes++;
        return 0;
    case 0x4C650C: /* approach(value, target, rate ebx) */
        mr_approach_calls++;
        mr_approach_ebx = a->ebx;
        return a->eax / 2;
    case 0x415540:
    case 0x4157A4:
        mr_bind_calls++;
        return 0;
    default:
        return 0;
    }
}
static const ow_motion_ops mr_ops = { mr_regs };

static uint32_t mr_rd32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}

static int16_t mr_rd16(const uint8_t *p, size_t at)
{
    int16_t v;
    memcpy(&v, p + at, 2);
    return v;
}

static void mr_wr32(uint8_t *p, size_t at, uint32_t v)
{
    memcpy(p + at, &v, 4);
}

static void mot_read_cases(void)
{
    static uint8_t tabs[8 * 0x4C];
    uint8_t rec[8];
    int16_t *keys = (int16_t *)(mr_named_data + 1);
    memset(mr_named_data, 0, sizeof mr_named_data);
    memset(mr_out, 0, sizeof mr_out);
    memset(mr_named, 0, sizeof mr_named);
    memset(mr_cursor_area, 0, sizeof mr_cursor_area);
    mr_named_data[0] = 2; /* count */
    keys[1] = 100;        /* frame 0 key word at pool+2 */
    keys[1 + 0x98 / 2] = -50;
    mr_slot = 7;
    mr_reads = 0;
    mr_close_entries = 0;
    mr_seq_n = 0;
    MRG.pool_cursor = mr_cursor_area;
    MRG.named_base = mr_named;
    expect_i("mr ret",
             ow_motion_read_named(mr_arc, mr_name, mr_out, &MRG,
                                  &mr_ops),
             1);
    expect_i("mr open archive", mr_open_eax,
             (int32_t)(uintptr_t)mr_arc);
    expect_i("mr open name", mr_open_edx,
             (int32_t)(uintptr_t)mr_name);
    expect_i("mr read archive", mr_read_eax,
             (int32_t)(uintptr_t)mr_arc);
    expect_i("mr head size", mr_read_sizes[0], 4);
    expect_i("mr body size", mr_read_sizes[1], 152 * 2);
    expect_i("mr close count", mr_close_entries, 1);
    expect_i("mr close slot", mr_close_edx, 7);
    expect_i("mr seq open", (int32_t)mr_seq[0], (int32_t)0x4CD5E8);
    expect_i("mr seq close", (int32_t)mr_seq[3], (int32_t)0x4CD6CC);
    expect_i("mr cursor", (int32_t)mr_rd32(mr_cursor_area, 0), 38);
    expect_i("mr frames", (int32_t)mr_rd32(mr_out, 0x168), 2);
    expect_i("mr period", (int32_t)mr_rd32(mr_out, 0x180), 3);
    expect_i("mr root ticks", (int32_t)mr_rd32(mr_out, 0x16C), 2);
    expect_i("mr root vecs", (int32_t)mr_rd32(mr_out, 0x170), 0x13);
    expect_i("mr root pool", (int32_t)mr_rd32(mr_out, 0x174),
             (int32_t)(uintptr_t)mr_named);
    expect_i("mr root byte", mr_out[0x178], 2);
    expect_i("mr loop byte", mr_out[0x17C], 1);
    /* bias -578.56 truncates toward zero (frndint chop),
     * pool not stamped: 100-578.56 -> -478, -50-578.56 -> -628 */
    expect_i("mr bias pos", mr_rd16(mr_named, 2), -478);
    expect_i("mr bias neg", mr_rd16(mr_named, 0x98 + 2), -628);
    expect_i("mr chan0 frames", (int32_t)mr_rd32(mr_out, 0), 2);
    expect_i("mr chan0 pool", (int32_t)mr_rd32(mr_out, 4),
             (int32_t)(uintptr_t)(mr_named + 8));
    expect_i("mr chan0 vecs", (int32_t)mr_rd32(mr_out, 8), 0x13);
    expect_i("mr chan0 ticks", (int32_t)mr_rd32(mr_out, 0xC), 2);
    expect_i("mr chan0 byte", mr_out[0x10], 2);
    expect_i("mr chan17 pool",
             (int32_t)mr_rd32(mr_out, 17 * 0x14 + 4),
             (int32_t)(uintptr_t)(mr_named + 144));
    /* bounds failure: returns 0 without closing the slot */
    mr_named_data[0] = 0x2000;
    mr_reads = 0;
    mr_close_entries = 0;
    expect_i("mr too big",
             ow_motion_read_named(mr_arc, mr_name, mr_out, &MRG,
                                  &mr_ops),
             0);
    expect_i("mr too big reads", mr_reads, 1);
    expect_i("mr too big no close", mr_close_entries, 0);
    mr_named_data[0] = 2;
    mr_slot = 0;
    expect_i("mr missing",
             ow_motion_read_named(mr_arc, mr_name, mr_out, &MRG,
                                  &mr_ops),
             0);
    mr_slot = 7;

    memset(rec, 0, sizeof rec);
    rec[2] = 0xC8;
    mr_bind_calls = 0;
    ow_skeleton_bind(rec, tabs, &mr_ops);
    expect_i("skel bind call", mr_bind_calls, 1);
    rec[2] = 0x55;
    mr_bind_calls = 0;
    ow_skeleton_bind(rec, tabs, &mr_ops);
    expect_i("skel bind none", mr_bind_calls, 0);
    expect_i("skel table idx",
             ow_skeleton_table_for(0xC8, tabs) == tabs + 0x4C, 1);
    expect_i("skel table dflt",
             ow_skeleton_table_for(0x55, tabs) == tabs, 1);
    {
        uint8_t recb[0x140];
        memset(recb, 0x5A, sizeof recb);
        mr_bind_calls = 0;
        ow_skeleton_bind_b(recb, 0x96, tabs, &mr_ops);
        expect_i("skel bind b slot",
                 (int32_t)mr_rd32(recb, 0),
                 (int32_t)(uintptr_t)(tabs + 4 * 0x4C));
        expect_i("skel bind b clear",
                 (int32_t)mr_rd32(recb, 0x130), 0);
    }
}

/* ---- motion playback cases ---- */
static uint8_t mp_slots[30 * 0x308];
static uint8_t mp_pool[20000];
static uint8_t mp_cursor[8];
static int8_t mp_delays[30];
static int32_t mp_counter;
static int32_t mp_flag;
static uint8_t mp_actor[0x140];
static uint8_t mp_rec[0x188];
static int16_t mp_chan_pool[2 * 76];
static int16_t mp_root_pool[2 * 76];

static void play_cases(void)
{
    ow_motion_play_globals g;
    const char *names_a[30];
    const char *names_b[30];
    int i;

    /* motion_start */
    memset(mp_actor, 0x5A, sizeof mp_actor);
    ow_motion_start(mp_actor, mp_rec, 7);
    expect_i("start record", (int32_t)mr_rd32(mp_actor, 0x134),
             (int32_t)(uintptr_t)mp_rec);
    expect_i("start divisor", (int32_t)mr_rd32(mp_actor, 0x13C), 8);
    expect_i("start time", (int32_t)mr_rd32(mp_actor, 0x138), -7);
    expect_i("start slot0 clear",
             (int32_t)mr_rd32(mp_actor, 0xC), 0);
    expect_i("start slot17 clear",
             (int32_t)mr_rd32(mp_actor, 0xC + 17 * 0x10), 0);
    expect_i("start slot kept", (int32_t)mr_rd32(mp_actor, 0),
             (int32_t)0x5A5A5A5A);
    ow_motion_start(mp_actor, mp_rec, -3);
    expect_i("start neg delay", (int32_t)mr_rd32(mp_actor, 0x138),
             -3);

    /* motion_set_start + edge counter */
    memset(mp_slots, 0, sizeof mp_slots);
    memset(mp_delays, 0, sizeof mp_delays);
    mp_delays[4] = 5;
    g.motion_slots = mp_slots;
    g.delays = mp_delays;
    g.cycle_counter = &mp_counter;
    g.cycle_flag = &mp_flag;
    mp_counter = 0;
    mp_flag = 0;
    mr_key = 0;
    ow_motion_set_start(mp_actor, 4, 1, &g, &mr_ops);
    expect_i("setstart record", (int32_t)mr_rd32(mp_actor, 0x134),
             (int32_t)(uintptr_t)(mp_slots + 4 * 0x308 + 0x184));
    expect_i("setstart time", (int32_t)mr_rd32(mp_actor, 0x138), -5);
    expect_i("setstart arm", mp_flag, 1);
    expect_i("setstart count0", mp_counter, 0);
    mr_key = 1;
    ow_motion_set_start(mp_actor, 4, 0, &g, &mr_ops);
    expect_i("setstart edge", mp_counter, 1);
    expect_i("setstart disarm", mp_flag, 0);
    ow_motion_set_start(mp_actor, 4, 0, &g, &mr_ops);
    expect_i("setstart held", mp_counter, 1);
    mp_counter = 30;
    mp_flag = 1;
    ow_motion_set_start(mp_actor, 4, 0, &g, &mr_ops);
    expect_i("setstart wrap", mp_counter, 0);
    mr_wr32(mp_actor, 0x134, 0x1234);
    mr_key = 0;
    ow_motion_set_start(mp_actor, 30, 0, &g, &mr_ops);
    expect_i("setstart none", (int32_t)mr_rd32(mp_actor, 0x134),
             0x1234);

    /* motion_load: 60 named reads between ff open and close */
    for (i = 0; i < 30; i++) {
        names_a[i] = mr_name;
        names_b[i] = mr_name;
    }
    memset(mp_slots, 0, sizeof mp_slots);
    memset(mp_pool, 0, sizeof mp_pool);
    memset(mp_cursor, 0, sizeof mp_cursor);
    mr_named_data[0] = 2;
    mr_slot = 7;
    mr_reads = 0;
    mr_seq_n = 0;
    MRG.pool_cursor = mp_cursor;
    MRG.named_base = mp_pool;
    ow_motion_load(mr_arc, "motion.ff", mp_slots, names_a, names_b,
                   &MRG, &mr_ops);
    expect_i("load seq init", (int32_t)mr_seq[0], (int32_t)0x4CD2DC);
    expect_i("load seq open", (int32_t)mr_seq[1], (int32_t)0x4CD344);
    expect_i("load seq last", (int32_t)mr_seq[mr_seq_n - 1],
             (int32_t)0x4CD338);
    expect_i("load seq close", (int32_t)mr_seq[mr_seq_n - 2],
             (int32_t)0x4CD534);
    expect_i("load seq count", mr_seq_n, 2 + 60 * 4 + 2);
    expect_i("load cursor", (int32_t)mr_rd32(mp_cursor, 0), 2280);
    expect_i("load slot0 frames",
             (int32_t)mr_rd32(mp_slots, 0x168), 2);
    expect_i("load slot0 loop", mp_slots[0x17C], 1);
    expect_i("load slot3 noloop a", mp_slots[3 * 0x308 + 0x17C], 0);
    expect_i("load slot3 noloop b",
             mp_slots[3 * 0x308 + 0x184 + 0x17C], 0);
    expect_i("load slot10 noloop", mp_slots[10 * 0x308 + 0x17C], 0);
    expect_i("load slot12 noloop", mp_slots[12 * 0x308 + 0x17C], 0);
    expect_i("load slot14 loop", mp_slots[14 * 0x308 + 0x17C], 1);
    expect_i("load slot15 noloop", mp_slots[15 * 0x308 + 0x17C], 0);
    expect_i("load slot29 noloop",
             mp_slots[29 * 0x308 + 0x184 + 0x17C], 0);
    MRG.pool_cursor = mr_cursor_area;
    MRG.named_base = mr_named;

    /* motion_advance: loop wrap, scaling, restoration quirks */
    memset(mp_rec, 0, sizeof mp_rec);
    memset(mp_actor, 0, sizeof mp_actor);
    memset(mp_chan_pool, 0, sizeof mp_chan_pool);
    memset(mp_root_pool, 0, sizeof mp_root_pool);
    mr_wr32(mp_rec, 0x180, 10); /* period (low word used) */
    mp_rec[0x17C] = 1;
    mp_rec[0x178] = 2;
    mr_wr32(mp_rec, 0x168, 2);
    mr_wr32(mp_rec, 0x16C, 2);
    mr_wr32(mp_rec, 0x170, 0x13);
    mr_wr32(mp_rec, 0x174, (uint32_t)(uintptr_t)mp_root_pool);
    mr_wr32(mp_rec, 0, 2);
    mr_wr32(mp_rec, 4, (uint32_t)(uintptr_t)mp_chan_pool);
    mr_wr32(mp_rec, 8, 0x13);
    mr_wr32(mp_rec, 0xC, 99);
    mp_rec[0x10] = 2;
    mp_root_pool[76] = 11;
    mp_root_pool[77] = 22;
    mp_root_pool[78] = 33;
    mp_chan_pool[76] = 100;
    mp_chan_pool[77] = 200;
    mp_chan_pool[78] = 300;
    mr_wr32(mp_actor, 0x134, (uint32_t)(uintptr_t)mp_rec);
    mr_wr32(mp_actor, 0x138, 12);
    mr_wr32(mp_actor, 0x13C, 8);
    ow_motion_advance(mp_actor, 3);
    expect_i("adv time", (int32_t)mr_rd32(mp_actor, 0x138), 5);
    expect_i("adv period back", (int32_t)mr_rd32(mp_rec, 0x180), 10);
    expect_i("adv ticks back", (int32_t)mr_rd32(mp_rec, 0xC), 2);
    expect_i("adv byte back", mp_rec[0x10], 2);
    expect_i("adv root byte back", mp_rec[0x178], 2);
    expect3("adv root out", (const int16_t *)(mp_actor + 0x120),
            11, 22, 33);
    expect3("adv chan out", (const int16_t *)(mp_actor + 4),
            100, 200, 300);
    /* non-looping motions clamp at the scaled period */
    mp_rec[0x17C] = 0;
    mr_wr32(mp_actor, 0x138, 12);
    ow_motion_advance(mp_actor, 0);
    expect_i("adv clamp", (int32_t)mr_rd32(mp_actor, 0x138), 10);
}

/* ---- motion_apply / ended / read_file cases ---- */
static int32_t ap_tab[1024];
static uint8_t ap_node[0x4C];
static uint8_t ap_child[0x40];

static void apply_cases(void)
{
    /* ended pair over a minimal actor/record */
    memset(mp_rec, 0, sizeof mp_rec);
    memset(mp_actor, 0, sizeof mp_actor);
    mr_wr32(mp_rec, 0x180, 10);
    mr_wr32(mp_actor, 0x134, (uint32_t)(uintptr_t)mp_rec);
    mr_wr32(mp_actor, 0x13C, 8);
    mr_wr32(mp_actor, 0x138, 5);
    expect_i("ended running", ow_motion_ended(mp_actor), 0);
    expect_i("endedloop noloop",
             ow_motion_ended_or_looping(mp_actor), 0);
    mp_rec[0x17C] = 1;
    expect_i("endedloop looping",
             ow_motion_ended_or_looping(mp_actor), 1);
    expect_i("ended looping", ow_motion_ended(mp_actor), 0);
    mr_wr32(mp_actor, 0x138, 10);
    expect_i("ended done", ow_motion_ended(mp_actor), 1);
    expect_i("endedloop done",
             ow_motion_ended_or_looping(mp_actor), 1);
    mr_wr32(mp_actor, 0x134, 0);
    expect_i("ended norec", ow_motion_ended(mp_actor), 1);
    expect_i("endedloop norec",
             ow_motion_ended_or_looping(mp_actor), 1);

    /* pool reset */
    MRG.pool_cursor = mr_cursor_area;
    MRG.named_base = mr_named;
    mr_wr32(mr_cursor_area, 0, 123);
    ow_motion_pool_reset(&MRG);
    expect_i("pool reset", (int32_t)mr_rd32(mr_cursor_area, 0), 0);

    /* read_file: the loose-file twin of read_named */
    memset(mr_out, 0, sizeof mr_out);
    memset(mr_named, 0, sizeof mr_named);
    memset(mr_cursor_area, 0, sizeof mr_cursor_area);
    mr_named_data[0] = 2;
    mr_handle = 9;
    mr_freads = 0;
    mr_file_closes = 0;
    expect_i("rf ret",
             ow_motion_read_file(mr_name, mr_out, &MRG, &mr_ops), 1);
    expect_i("rf reads", mr_freads, 2);
    expect_i("rf closes", mr_file_closes, 1);
    expect_i("rf cursor", (int32_t)mr_rd32(mr_cursor_area, 0), 38);
    expect_i("rf frames", (int32_t)mr_rd32(mr_out, 0x168), 2);
    expect_i("rf bias", mr_rd16(mr_named, 2), -478);
    expect_i("rf chan0 pool", (int32_t)mr_rd32(mr_out, 4),
             (int32_t)(uintptr_t)(mr_named + 8));
    mr_handle = -1;
    mr_freads = 0;
    expect_i("rf missing",
             ow_motion_read_file(mr_name, mr_out, &MRG, &mr_ops), 0);
    expect_i("rf missing reads", mr_freads, 0);

    /* apply: aim adds + decay, matrix + root writes, undo */
    memset(ap_tab, 0, sizeof ap_tab);
    memset(mp_actor, 0, sizeof mp_actor);
    memset(ap_node, 0, sizeof ap_node);
    memset(ap_child, 0x5A, sizeof ap_child);
    /* The actor can bind before the mesh supplies its transform node. */
    ow_actor_set_skeleton(mp_actor, ap_node);
    ap_child[0] = 5;
    ap_child[0x34] = 1;
    ap_child[0x35] = 0;
    ow_skeleton_add_node(ap_node, ap_child);
    *(int16_t *)(mp_actor + 0x120) = 111;
    *(int16_t *)(mp_actor + 0x122) = -222;
    *(int16_t *)(mp_actor + 0x124) = 333;
    *(int16_t *)(mp_actor + 0x128) = 100;
    *(int16_t *)(mp_actor + 0x12A) = -40;
    *(int16_t *)(mp_actor + 0x12C) = 7;
    *(int16_t *)(mp_actor + 0x130) = 9;
    *(int16_t *)(mp_actor + 0x14) = 1;
    *(int16_t *)(mp_actor + 0x16) = 2;
    *(int16_t *)(mp_actor + 0x18) = 3;
    mr_approach_calls = 0;
    expect_i("apply root register", ow_motion_apply(mp_actor, ap_tab, &mr_ops),
             (int32_t)(((uint32_t)(uintptr_t)ap_child & 0xFFFF0000u) | 9u));
    expect_i("apply slot1 x", *(int16_t *)(mp_actor + 0x14), 101);
    expect_i("apply slot1 y", *(int16_t *)(mp_actor + 0x16), -38);
    expect_i("apply slot1 z", *(int16_t *)(mp_actor + 0x18), 10);
    expect_i("apply decay x", *(int16_t *)(mp_actor + 0x128), 50);
    expect_i("apply decay y", *(int16_t *)(mp_actor + 0x12A), -20);
    expect_i("apply decay z", *(int16_t *)(mp_actor + 0x12C), 3);
    expect_i("apply approach calls", mr_approach_calls, 3);
    expect_i("apply approach rate", mr_approach_ebx, 0x12);
    expect_i("apply slot0 undone", *(int16_t *)(mp_actor + 4), 0);
    expect_i("apply root x", (int32_t)mr_rd32(ap_child, 0x28), 111);
    expect_i("apply root y", (int32_t)mr_rd32(ap_child, 0x2C), -222);
    expect_i("apply root z", (int32_t)mr_rd32(ap_child, 0x30), 333);
    {
        int16_t want_ang[3];
        int32_t want[9];
        want_ang[0] = 9;
        want_ang[1] = 0;
        want_ang[2] = 0;
        (void)ow_angles_to_matrix(ap_tab, want_ang, want);
        expect_i("apply matrix",
                 memcmp(ap_child + 4, want, 36) == 0, 1);
    }
    memset(mp_actor, 0, sizeof mp_actor);
    *(int16_t *)(mp_actor + 0x12C) = -34;
    *(int16_t *)(mp_actor + 0x130) = 21;
    expect_i("apply empty register", ow_motion_apply(mp_actor, ap_tab, &mr_ops),
             (int32_t)0xFFFF0015u);
    memset(ap_node, 0, sizeof ap_node);
    *(uint32_t *)(mp_actor + 0x110) = (uint32_t)(uintptr_t)ap_node;
    expect_i("apply empty node register", ow_motion_apply(mp_actor, ap_tab, &mr_ops),
             (int32_t)(((uint32_t)(uintptr_t)ap_node & 0xFFFF0000u) | 21u));
    {
        /* Force child+4 across a 64 KiB boundary so the high
         * word distinguishes the matrix destination from the child. */
        static uint8_t arena[0x10040];
        uintptr_t boundary = ((uintptr_t)(arena + 4) + 0xFFFFu) & ~(uintptr_t)0xFFFFu;
        *(uint32_t *)ap_node = (uint32_t)(boundary - 4);
        expect_i("apply non-root matrix register",
                 ow_motion_apply(mp_actor, ap_tab, &mr_ops),
                 (int32_t)((uint32_t)boundary | 21u));
    }
}

static void mot_read_cases(void);
static void skel_cases(void);
static void play_cases(void);
static void apply_cases(void);
static void bvh134_cases(void);

int main(void)
{
    /* ticks/frame = 2 (loader default), time in ticks */
    build_record(3, 2, 2);
    channel_at("frame 0 (t=0)", 0, 1, 0, 100, -2000);
    channel_at("halfway 0->1 (t=1)", 1, 1, 500, 100, -2048);
    /* z: -2000 -> 2000 over the wrap is -96 of delta, midpoint -2048 */
    channel_at("frame 1 (t=2)", 2, 1, 1000, 100, 2000);
    channel_at("halfway 1->2 (t=3)", 3, 1, 1500, -450, 1000);
    channel_at("wrap to 0 (t=5, loop)", 5, 1, 1000, -450, -1000);
    channel_at("clamp end (t=5, noloop)", 5, 0, 2000, -1000, 0);
    channel_at("past end clamp", 40, 0, 2000, -1000, 0);

    /* blend toward frame 0 at negative time, through the channel */
    {
        int32_t slot[4];
        memset(slot, 0, sizeof slot);
        ((int16_t *)((uint8_t *)slot + 4))[0] = 1000;
        ow_motion_sample_channel(slot, rec_bytes, -3, 1);
        /* 0.35f is 0.3499999..., and the game truncates: steps are
         * trunc(±delta * 0.35f) = 349, not 350 */
        expect3("blend at t<0", (const int16_t *)((uint8_t *)slot + 4),
                651, 34, -699);
    }

    /* blend helper directly */
    {
        static const int16_t cur[3] = {-2000, 0, 2000};
        static const int16_t tgt[3] = {2000, 1000, -2000};
        int16_t out[3];
        ow_angles_blend_toward(cur, tgt, out, 0.35f);
        /* deltas shortest: -96, 1000, 96 -> steps -33, 349, 33 */
        expect3("blend helper", out, -2033, 349, 2033);
    }

    /* root record: build a motion-sized buffer with the root record at
     * +0x168 and the same pool (root vector at pool, 1 vector/frame) */
    {
        static uint8_t motion_buf[0x184];
        int32_t *root = (int32_t *)(motion_buf + 0x168);
        int16_t out[3];
        memset(motion_buf, 0, sizeof motion_buf);
        root[0] = 3;
        root[1] = 2; /* ticks (divisor + threshold) */
        root[2] = 1;
        root[3] = (int32_t)(uintptr_t)pool;
        motion_buf[0x168 + 0x10] = 2;
        out[0] = out[1] = out[2] = 0;
        ow_motion_sample_root(motion_buf, out, 1, 5);
        expect3("root halfway", out, 500, 100, 0); /* plain lerp, no wrap on root */
        out[0] = 100; out[1] = 300; out[2] = -1000;
        ow_motion_sample_root(motion_buf, out, -1, 5);
        /* halfway to frame 0 (0,100,-2000): (100+0)/2, (300+100)/2, (-1000-2000)/2 */
        expect3("root blend at t<0", out, 50, 200, -1500);
        out[0] = out[1] = out[2] = 0;
        ow_motion_sample_root(motion_buf, out, 5, 5);
        /* wraps frame 2 -> frame 0 with frac (5 mod 2)/(5-2) = 1/3:
         * x 2000*2/3 = 1333, y -1000*2/3 + 100/3 = -633, z -2000/3 = -666 */
        expect3("root wrap lerp", out, 1333, -633, -666);

        /* At the last tick, a constant axis stays constant even
         * when the loop fraction (1/269) is not exact in binary. */
        {
            static int16_t flat[136 * 4];
#ifdef __WATCOMC__
            unsigned saved = _control87(0, 0);
            _control87(_RC_CHOP, _MCW_RC);
#endif
            flat[0] = flat[135 * 4] = 128;
            flat[1] = flat[135 * 4 + 1] = -128;
            root[0] = 136;
            root[3] = (int32_t)(uintptr_t)flat;
            ow_motion_sample_root(motion_buf, out, 271, 271);
#ifdef __WATCOMC__
            _control87(saved, _MCW_RC);
#endif
            expect3("root steady wrap", out, 128, -128, 0);
        }
    }

    mot_read_cases();
    bvh134_cases();
    skel_cases();
    play_cases();
    apply_cases();

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

/* ---- batch 134: motion_read_bvh over scripted stream ---- */
static const char *bv_toks[8];
static int bv_tok_n, bv_tok_i;
static int32_t bv_ints[8];
static int bv_int_n, bv_int_i;
enum { BV_WIDTH = 3 + 18 * 3 };
static double bv_dbls[1 + 2 * BV_WIDTH];
static int bv_dbl_n, bv_dbl_i;
static int bv_line_ok[8], bv_line_i, bv_line_cols, bv_column;
static uint8_t bv_heap1[0x10000], bv_heap2[0x1000];
static int bv_heap_flip;
static uint8_t bv_vt[8], bv_sobj[0x20];
static int bv_open_bad, bv_teardown_n, bv_fclose_n, bv_fw_n;
static int bv_reopens;
static int32_t bv_input_name;
static int32_t bv_fopen_ret;
static char bv_fopen_name[64];
static uint8_t bv_out[8192];
static size_t bv_out_len;
static const double bv_k794 = 1.0 / 12.0, bv_k79c = 32.0;
static const double bv_k7a4 = 8.0, bv_k7ac = 2048.0;
static const double bv_k7b4 = 1.0 / 180.0;
static const int32_t bv_mode = 0x1A4;

static int32_t bv_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4CEE94) {
        bv_input_name = a->ebx;
        if (bv_open_bad)
            *(uint32_t *)((uint8_t *)(uintptr_t)(uint32_t)
                              a->eax
                          + 0x64) = 1;
        return 0;
    }
    if (va == 0x4CF2FC) {
        bv_reopens++;
        expect_i("PRN reopen filename", a->edx, bv_input_name);
        expect_i("PRN reopen flags", a->ebx, 1);
        expect_i("PRN reopen mode", a->ecx, bv_mode);
        return 0;
    }
    if (va == 0x4CF030) {
        char *dst = (char *)(uintptr_t)(uint32_t)a->edx;
        if (bv_tok_i < bv_tok_n) {
            strcpy(dst, bv_toks[bv_tok_i++]);
        } else {
            /* exhausted: set the &4 stream bit so loops end */
            uint8_t *sub = (uint8_t *)(uintptr_t)(uint32_t)
                a->eax;
            *(uint32_t *)(sub + 0x20) |= 4;
            dst[0] = '\0';
        }
        return 0;
    }
    if (va == 0x4CF124) {
        *(int32_t *)(uintptr_t)(uint32_t)a->edx =
            bv_int_i < bv_int_n ? bv_ints[bv_int_i++] : 0;
        return 0;
    }
    if (va == 0x4CEFC4) {
        int counting = bv_line_i && !bv_reopens;
        int ok = counting ? bv_column++ < bv_line_cols
                          : bv_dbl_i < bv_dbl_n;
        double v = ok && !counting ? bv_dbls[bv_dbl_i++] : 0.0;
        memcpy((void *)(uintptr_t)(uint32_t)a->edx, &v, sizeof v);
        *(uint32_t *)(bv_sobj + 0x10) = ok ? 0 : 1;
        return (int32_t)(uintptr_t)bv_sobj;
    }
    if (va == 0x4CF180) {
        bv_heap_flip = !bv_heap_flip;
        return (int32_t)(uintptr_t)(bv_heap_flip ? bv_heap1
                                                  : bv_heap2);
    }
    if (va == 0x4CF1B8) {
        int i = bv_line_i++;
        bv_column = 0;
        strcpy((char *)(uintptr_t)(uint32_t)a->edx, "L");
        *(uint32_t *)(bv_sobj + 0x10) =
            (i < 8 && bv_line_ok[i]) ? 0 : 1;
        return (int32_t)(uintptr_t)bv_sobj;
    }
    if (va == 0x4CF513) {
        strncpy(bv_fopen_name,
                (const char *)(uintptr_t)(uint32_t)a->eax, 63);
        bv_fopen_name[63] = '\0';
        return bv_fopen_ret;
    }
    if (va == 0x4CF5FF) {
        bv_fw_n++;
        memcpy(bv_out + bv_out_len,
               (const void *)(uintptr_t)(uint32_t)a->eax,
               (size_t)a->edx);
        bv_out_len += (size_t)a->edx;
        return 0;
    }
    if (va == 0x4CF7E5) {
        bv_fclose_n++;
        return 0;
    }
    if (va == 0x4CDE64)
        bv_teardown_n++;
    return 0;
}
static const ow_bvh_ops bv_ops = { bv_regs };

static void bv_setup(void)
{
    memset(bv_heap1, 0, sizeof bv_heap1);
    memset(bv_heap2, 0, sizeof bv_heap2);
    memset(bv_out, 0, sizeof bv_out);
    memset(bv_vt, 0, sizeof bv_vt);
    memset(bv_sobj, 0, sizeof bv_sobj);
    memset(bv_dbls, 0, sizeof bv_dbls);
    bv_line_cols = BV_WIDTH;
    memset(bv_line_ok, 0, sizeof bv_line_ok);
    *(void **)bv_sobj = bv_vt;
    bv_tok_n = bv_tok_i = bv_int_n = bv_int_i = 0;
    bv_dbl_n = bv_dbl_i = bv_line_i = 0;
    bv_heap_flip = 0;
    bv_reopens = 0;
    bv_open_bad = bv_teardown_n = bv_fclose_n = bv_fw_n = 0;
    bv_out_len = 0;
    bv_fopen_ret = 0xF17E;
    bv_fopen_name[0] = '\0';
}
static void bv_run(const char *name)
{
    ow_bvh_globals g;
    g.ext_bvh = ".bvh";
    g.tok_frames = "Frames:";
    g.tok_time = "Time:";
    g.tok_channels = "CHANNELS";
    g.ext_prn = ".prn";
    g.mode_wb = "wb";
    g.stand_names[0] = "motion\\bvh30hz\\mstand2.prn";
    g.stand_names[1] = "motion\\bvh30hz\\mstand3.prn";
    g.stand_names[2] = "motion\\bvh30hz\\fstand2.prn";
    g.stand_names[3] = "motion\\bvh30hz\\fstand3.prn";
    g.open_mode = &bv_mode;
    g.k_794 = &bv_k794;
    g.k_79c = &bv_k79c;
    g.k_7a4 = &bv_k7a4;
    g.k_7ac = &bv_k7ac;
    g.k_7b4 = &bv_k7b4;
    ow_motion_read_bvh(name, &g, &bv_ops);
}
static int32_t bv_out32(size_t at)
{
    int32_t v;
    memcpy(&v, bv_out + at, 4);
    return v;
}
static int16_t bv_out16(size_t at)
{
    int16_t v;
    memcpy(&v, bv_out + at, 2);
    return v;
}

static void bvh134_cases(void)
{
    /* A: BVH happy path */
    bv_setup();
    bv_toks[0] = "CHANNELS";
    bv_toks[1] = "Frames:";
    bv_toks[2] = "Time:";
    bv_tok_n = 3;
    bv_ints[0] = BV_WIDTH;
    bv_ints[1] = 2;
    bv_int_n = 2;
    bv_dbls[0] = 0.5;
    bv_dbls[1] = 12.0;
    bv_dbls[2] = 24.0;
    bv_dbls[3] = 36.0;
    bv_dbls[4] = 48.0;
    bv_dbls[1 + BV_WIDTH] = 60.0;
    bv_dbl_n = 1 + 2 * BV_WIDTH;
    bv_run("dir\\walk.bvh");
    expect_i("bv A fopen name",
             strcmp(bv_fopen_name, "walk.mc"), 0);
    expect_i("bv A header", bv_out32(0), 2);
    expect_i("bv A fwrites", bv_fw_n, 39);
    expect_i("bv A f0 a0", bv_out16(4), 256);
    expect_i("bv A f0 a1", bv_out16(6), 512);
    expect_i("bv A f0 a2", bv_out16(8), 768);
    expect_i("bv A f0 b2", bv_out16(12 + 4), -546);
    expect_i("bv A f1 a0", bv_out16(4 + 19 * 8), 1280);
    expect_i("bv A fclose", bv_fclose_n, 1);
    expect_i("bv A teardown", bv_teardown_n, 1);
    /* B: stream state bad after open */
    bv_setup();
    bv_open_bad = 1;
    bv_run("dir\\walk.bvh");
    expect_i("bv B teardown", bv_teardown_n, 1);
    expect_i("bv B no writes", bv_fw_n, 0);
    /* C: PRN one line */
    bv_setup();
    bv_line_ok[0] = 1;
    bv_dbls[0] = 12.0;
    bv_dbls[1] = 24.0;
    bv_dbl_n = BV_WIDTH;
    bv_run("dir\\y.prn");
    expect_i("bv C reopened once", bv_reopens, 1);
    expect_i("bv C fopen name",
             strcmp(bv_fopen_name, "y.mc"), 0);
    expect_i("bv C header", bv_out32(0), 1);
    expect_i("bv C fwrites", bv_fw_n, 20);
    expect_i("bv C f0 a0", bv_out16(4), 256);
    expect_i("bv C f0 a1", bv_out16(6), 512);
    /* D: fopen fails */
    bv_setup();
    bv_toks[0] = "CHANNELS";
    bv_toks[1] = "Frames:";
    bv_toks[2] = "Time:";
    bv_tok_n = 3;
    bv_ints[0] = BV_WIDTH;
    bv_ints[1] = 1;
    bv_int_n = 2;
    bv_dbls[0] = 0.5;
    bv_dbls[1] = 9.0;
    bv_dbl_n = 1 + BV_WIDTH;
    bv_fopen_ret = 0;
    bv_run("dir\\z.bvh");
    expect_i("bv D attempted open", strcmp(bv_fopen_name, "z.mc"), 0);
    expect_i("bv D no writes", bv_fw_n, 0);
    expect_i("bv D teardown", bv_teardown_n, 1);
    expect_i("bv D no fclose", bv_fclose_n, 0);
    /* E: stand file halves count, writes every 2nd frame */
    bv_setup();
    bv_line_ok[0] = 1;
    bv_line_ok[1] = 1;
    bv_dbls[0] = 12.0;
    bv_dbls[BV_WIDTH] = 24.0;
    bv_dbl_n = 2 * BV_WIDTH;
    bv_run("motion\\bvh30hz\\mstand2.prn");
    expect_i("bv E header", bv_out32(0), 1);
    expect_i("bv E fwrites", bv_fw_n, 20);
    expect_i("bv E first frame", bv_out16(4), 256);
    /* A short row cannot supply the root and 18 rotation triples. */
    bv_setup();
    bv_line_ok[0] = 1;
    bv_line_cols = BV_WIDTH - 1;
    bv_run("dir\\short.prn");
    expect_i("short PRN no output", bv_fopen_name[0], 0);
    expect_i("short PRN teardown", bv_teardown_n, 1);
    bv_setup();
    bv_toks[0] = "CHANNELS";
    bv_toks[1] = "Frames:";
    bv_toks[2] = "Time:";
    bv_tok_n = 3;
    bv_ints[0] = 2;
    bv_ints[1] = 2;
    bv_int_n = 2;
    bv_run("dir\\short.bvh");
    expect_i("short BVH no output", bv_fopen_name[0], 0);
    expect_i("short BVH teardown", bv_teardown_n, 1);
}

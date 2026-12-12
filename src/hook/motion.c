/* Motion sampling: angles_blend_toward (0x414FE0), motion_channel_sample
 * (0x415134) and motion_root_sample (0x415578), transcribed from the
 * disassembly. The interpolation rounds by truncation: the game's
 * float_round helper (0x4CDF84) sets the x87 control word's RC field to
 * chop before frndint, whatever its name suggests.
 *
 * Records mirror the game's layouts. Channel record (0x14 bytes in the
 * motion record): +0x00 frame count, +0x04 pool pointer (this channel's
 * vector within frame 0), +0x08 vectors per frame, +0x0C ticks per frame
 * after the speed scaling motion_advance applies, +0x10 byte ticks per
 * frame before scaling. Root record (at motion +0x168): +0x00 frames,
 * +0x04 ticks (the +0x16C dword), +0x08 vectors per frame, +0x0C pool,
 * +0x10 byte ticks - the core below takes the fields it needs as a
 * struct of the same offsets from each record's own base. */
#include "owhook.h"
#include <string.h>

static int32_t ftrunc(float f)
{
    return (int32_t)f; /* C float->int truncates toward zero, like frndint+chop */
}

static int16_t wrap_delta(int16_t d)
{
    if (d > 0x7FF)
        d = (int16_t)(d - 0x1000);
    if (d < -0x800)
        d = (int16_t)(d + 0x1000);
    return d;
}

static int16_t wrap_out(int16_t a)
{
    if (a > 0x7FF)
        a = (int16_t)(a - 0x1000);
    if (a < -0x800)
        a = (int16_t)(a + 0x1000);
    return a;
}

void ow_angles_blend_toward(const int16_t cur[3], const int16_t target[3],
                            int16_t out[3], float factor)
{
    int i;
    for (i = 0; i < 3; i++) {
        int16_t d = wrap_delta((int16_t)(target[i] - cur[i]));
        out[i] = (int16_t)(cur[i] + ftrunc((float)d * factor));
    }
}

struct ow_chan {
    int32_t frames;
    const int16_t *pool;
    int32_t vectors_per_frame;
    int32_t ticks_scaled;
    int32_t ticks_byte;
};

static void sample_core(int16_t out[3], int32_t *frame_io,
                        const struct ow_chan *ch, int32_t time,
                        int32_t loop, int root_mode,
                        const int16_t *neg_target, int32_t period)
{
    const int16_t *vec;
    int32_t frame, next, tpf;

    if (ch->frames < 1)
        return;

    if (time < 0) {
        if (root_mode) {
            int i;
            for (i = 0; i < 3; i++) {
                int32_t s = (int32_t)out[i] + neg_target[i];
                out[i] = (int16_t)((s - (s >> 31)) >> 1);
            }
        } else {
            ow_angles_blend_toward(out, neg_target, out, 0.35f);
        }
        return;
    }

    tpf = (int32_t)(int8_t)ch->ticks_byte;
    if (tpf >= 1) {
        frame = time / tpf;
        if (frame >= ch->frames)
            frame = ch->frames - 1;
        next = frame + 1;
        if (next >= ch->frames)
            next = (loop || root_mode) ? 0 : frame;
        if (root_mode)
            next = frame + 1 >= ch->frames ? 0 : frame + 1;
    } else {
        /* stepping regime: advance the stored frame while time has
         * reached the (scaled) ticks-per-frame threshold */
        int32_t stored = root_mode ? 0 : *frame_io;
        int done;
        if (stored >= ch->frames)
            stored = 0;
        if (time < ch->ticks_scaled)
            stored = 0;
        done = time == ch->ticks_scaled;
        next = stored;
        while (!done) {
            next = stored + 1;
            if (next >= ch->frames) {
                next = loop ? 0 : ch->frames - 1;
                if (root_mode)
                    next = 0;
                done = 1;
            } else if (time < ch->ticks_scaled) {
                done = 1;
            } else {
                stored = next;
            }
        }
        frame = stored;
    }
    if (!root_mode)
        *frame_io = frame;

    vec = ch->pool + (size_t)frame * (size_t)ch->vectors_per_frame * 4;
    if (next >= ch->frames) {
        out[0] = vec[0];
        out[1] = vec[1];
        out[2] = vec[2];
        return;
    }
    {
        float divisor;
        float frac;
        const int16_t *nvec;
        int i;

        if (root_mode && next == 0)
            divisor = (float)(period - ch->ticks_scaled);
        else
            divisor = (float)ch->ticks_scaled;
        if (divisor < 1.0f) {
            out[0] = vec[0];
            out[1] = vec[1];
            out[2] = vec[2];
            return;
        }
        frac = (float)(time % ch->ticks_scaled) / divisor;
        nvec = ch->pool + (size_t)next * (size_t)ch->vectors_per_frame * 4;
        if (root_mode) {
            for (i = 0; i < 3; i++) {
                /* Equal endpoints need no interpolation. Rounding the
                 * weights to float can otherwise drop a unit at wrap. */
                if (nvec[i] == vec[i])
                    out[i] = vec[i];
                else
                    out[i] = (int16_t)ftrunc((float)nvec[i] * frac +
                                             (float)vec[i] * (1.0f - frac));
            }
        } else {
            for (i = 0; i < 3; i++) {
                int16_t d = wrap_delta((int16_t)(nvec[i] - vec[i]));
                out[i] = wrap_out((int16_t)(vec[i] + ftrunc((float)d * frac)));
            }
        }
    }
}

void ow_motion_sample_channel(int32_t *slot, const void *record,
                              int32_t time, int32_t loop)
{
    const int32_t *r = (const int32_t *)record;
    struct ow_chan ch;
    int16_t *angles = (int16_t *)((uint8_t *)slot + 4);

    ch.frames = r[0];
    ch.pool = (const int16_t *)(uintptr_t)r[1];
    ch.vectors_per_frame = r[2];
    ch.ticks_scaled = r[3];
    ch.ticks_byte = *(const int8_t *)((const uint8_t *)record + 0x10);
    sample_core(angles, &slot[3], &ch, time, loop, 0, ch.pool, 0);
}

void ow_motion_sample_root(const void *motion, int16_t out[3],
                           int32_t time, int32_t period)
{
    const uint8_t *base = (const uint8_t *)motion + 0x168;
    struct ow_chan ch;
    int32_t unused_frame = 0;

    ch.frames = *(const int32_t *)(base + 0x00);
    ch.ticks_scaled = *(const int32_t *)(base + 0x04);
    ch.vectors_per_frame = *(const int32_t *)(base + 0x08);
    ch.pool = (const int16_t *)(uintptr_t)*(const uint32_t *)(base + 0x0C);
    ch.ticks_byte = *(const int8_t *)(base + 0x10);
    sample_core(out, &unused_frame, &ch, time, 0, 1, ch.pool, period);
}

static int32_t mot_call(const ow_motion_ops *ops, uint32_t va,
                        int32_t eax, int32_t edx, int32_t ebx,
                        int32_t ecx, int32_t s0)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    a.stack[0] = s0;
    return ops->call_regs(va, &a);
}


static uint32_t mot_rd32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}

static void mot_wr32(uint8_t *p, size_t at, uint32_t v)
{
    memcpy(p + at, &v, 4);
}


/* motion_read_named (0x415CD8) + skeleton binders. */

/* Shared tail of the two named-motion readers: stamp the
 * root fields, advance the pool cursor, bias each frame's
 * word at +2 by -578.56 (the doubles at 0x520688/0x520690)
 * through float_round (frndint chop, so truncation), stamp
 * the 18 channel records and the period fields. */
static void mot_finish_named(uint8_t *out, uint8_t *dst, int32_t count,
                             int32_t end,
                             const ow_motion_read_globals *g)
{
    int32_t i;
    uint8_t *p;
    uint8_t *pool;
    uint8_t *q;
    mot_wr32(out, 0x170, 0x13);
    mot_wr32(out, 0x174, (uint32_t)(uintptr_t)dst);
    mot_wr32(g->pool_cursor, 0, (uint32_t)end);
    p = dst;
    for (i = 0; i < count; i++) {
        int16_t w;
        memcpy(&w, p + 2, 2);
        w = (int16_t)(int32_t)((double)w + (-578.56));
        memcpy(p + 2, &w, 2);
        p += 0x98;
    }
    pool = dst + 8;
    q = out;
    do {
        mot_wr32(q, 8, 0x13);
        mot_wr32(q, 4, (uint32_t)(uintptr_t)pool);
        q[0x10] = 2;
        mot_wr32(q, 0xC, 2);
        mot_wr32(q, 0, (uint32_t)count);
        pool += 8;
        q += 0x14;
    } while (pool != dst + 0x98);
    out[0x178] = 2;
    mot_wr32(out, 0x16C, 2);
    out[0x17C] = 1;
    mot_wr32(out, 0x168, (uint32_t)count);
    mot_wr32(out, 0x180, (uint32_t)(count * 2 - 1));
}

int32_t ow_motion_read_named(const void *archive, const char *name,
                             uint8_t *out,
                             const ow_motion_read_globals *g,
                             const ow_motion_ops *ops)
{
    int32_t arc = (int32_t)(uintptr_t)archive;
    int32_t slot;
    int32_t head[1];
    int32_t count;
    int32_t cursor;
    int32_t end;
    uint8_t *dst;
    slot = mot_call(ops, 0x4CD5E8, arc, (int32_t)(uintptr_t)name, 0,
                    0, 0);
    if (slot == 0)
        return 0;
    (void)mot_call(ops, 0x4CD760, arc, slot,
                   (int32_t)(uintptr_t)head, 4, 0);
    count = head[0];
    cursor = (int32_t)mot_rd32(g->pool_cursor, 0);
    end = (count * 4 + count) * 4 - count + cursor;
    if (end >= 0x21340)
        return 0;
    dst = g->named_base + (size_t)(cursor * 8);
    (void)mot_call(ops, 0x4CD760, arc, slot,
                   (int32_t)(uintptr_t)dst,
                   ((count * 4 + count) * 4 - count) * 8, 0);
    (void)mot_call(ops, 0x4CD6CC, arc, slot, 0, 0, 0);
    mot_finish_named(out, dst, count, end, g);
    return 1;
}

const uint8_t *ow_skeleton_table_for(int32_t type,
                                     const uint8_t *tables)
{
    switch (type) {
    case 0x64: return tables + 0 * 0x4C;
    case 0x96: return tables + 4 * 0x4C;
    case 0xC8: return tables + 1 * 0x4C;
    case 0xFA: return tables + 5 * 0x4C;
    case 0x12C: return tables + 2 * 0x4C;
    case 0x15E: return tables + 6 * 0x4C;
    case 0x190: return tables + 3 * 0x4C;
    case 0x1C2: return tables + 7 * 0x4C;
    default: return tables;
    }
}

static const uint8_t *skel_table_maybe(int32_t type,
                                       const uint8_t *tables)
{
    switch (type) {
    case 0x64:
    case 0x96:
    case 0xC8:
    case 0xFA:
    case 0x12C:
    case 0x15E:
    case 0x190:
    case 0x1C2:
        return ow_skeleton_table_for(type, tables);
    default:
        return NULL;
    }
}

void ow_skeleton_bind(uint8_t *record, const uint8_t *tables,
                      const ow_motion_ops *ops)
{
    int16_t w;
    const uint8_t *table;
    memcpy(&w, record + 2, 2);
    table = skel_table_maybe((uint16_t)w, tables);
    if (table == NULL)
        return;
    (void)mot_call(ops, 0x415540, (int32_t)(uintptr_t)table,
                   (int32_t)(uintptr_t)record, 0, 0, 0);
}

void ow_skeleton_bind_b(uint8_t *record, int32_t type,
                        const uint8_t *tables,
                        const ow_motion_ops *ops)
{
    const uint8_t *table = skel_table_maybe(type, tables);
    if (table == NULL)
        table = tables;
    ow_actor_set_skeleton(record, table);
    mot_wr32(record, 0x130, 0);
}

void ow_skeleton_add_node(uint8_t *table, uint8_t *node)
{
    if (node[0] == 5) {
        uint16_t w;
        memcpy(&w, node + 0x34, 2);
        mot_wr32(table, (size_t)w * 4 - 4,
                 (uint32_t)(uintptr_t)node);
    }
    table[0x48] = 1;
}

void ow_skeleton_clear(uint8_t *table)
{
    memset(table, 0, 0x48);
    table[0x48] = 0;
}

void ow_actor_set_skeleton(uint8_t *actor, const uint8_t *table)
{
    const uint8_t *src = table;
    uint8_t *dst = actor;
    do {
        mot_wr32(dst, 0, 0);
        mot_wr32(dst, 0xC, 0);
        /* 0x4157B7 keeps the address so a later bind is visible. */
        mot_wr32(dst, 0, (uint32_t)(uintptr_t)src);
        src += 4;
        dst += 0x10;
    } while (src != table + 0x48);
}

/* motion_load (0x414F30), motion_set_start (0x414E88),
 * motion_start (0x4157C8), motion_advance (0x41580C). */

void ow_motion_load(uint8_t *archive, const char *archive_name,
                    uint8_t *slots, const char *const *names_a,
                    const char *const *names_b,
                    const ow_motion_read_globals *rg,
                    const ow_motion_ops *ops)
{
    int32_t arc = (int32_t)(uintptr_t)archive;
    int32_t anm = (int32_t)(uintptr_t)archive_name;
    int32_t i;
    (void)mot_call(ops, 0x4CD2DC, arc, anm, 1, 0, 0);
    (void)mot_call(ops, 0x4CD344, arc, anm, 1, 0, 0);
    for (i = 0; i < 30; i++) {
        uint8_t *rec_a = slots + (size_t)i * 0x308;
        uint8_t *rec_b = rec_a + 0x184;
        (void)ow_motion_read_named(archive, names_a[i], rec_a, rg, ops);
        (void)ow_motion_read_named(archive, names_b[i], rec_b, rg, ops);
        if (i == 3 || i == 10 || i >= 15 || i == 12) {
            rec_b[0x17C] = 0;
            rec_a[0x17C] = 0;
        }
    }
    (void)mot_call(ops, 0x4CD534, arc, 0, 0, 0, 0);
    (void)mot_call(ops, 0x4CD338, arc, 0, 0, 0, 0);
}

void ow_motion_start(uint8_t *actor, uint8_t *record, int32_t delay)
{
    uint32_t mag = delay < 0 ? (uint32_t)(-(delay + 1)) + 1u
                             : (uint32_t)delay;
    int i;
    mot_wr32(actor, 0x134, (uint32_t)(uintptr_t)record);
    mot_wr32(actor, 0x13C, 8);
    mot_wr32(actor, 0x138, 0u - mag);
    for (i = 0; i < 18; i++)
        mot_wr32(actor, 0xC + (size_t)i * 0x10, 0);
}

void ow_motion_set_start(uint8_t *actor, int32_t first, int32_t second,
                         const ow_motion_play_globals *g,
                         const ow_motion_ops *ops)
{
    uint8_t cl = (uint8_t)first;
    uint8_t ch = (uint8_t)second;
    int32_t pressed = mot_call(ops, 0x4CDC84, 0x66, 0, 0, 0, 0) & 0xFF;
    int32_t first_sx, second_sx;
    uint8_t *record;
    if (pressed != 0) {
        if (*g->cycle_flag != 0) {
            *g->cycle_flag = 0;
            *g->cycle_counter += 1;
        }
    } else {
        *g->cycle_flag = 1;
    }
    if (*g->cycle_counter >= 0x1E)
        *g->cycle_counter = 0;
    if (cl == 0x1E)
        return;
    first_sx = (int32_t)(int8_t)cl;
    second_sx = (int32_t)(int8_t)ch;
    record = g->motion_slots + first_sx * 0x308 + second_sx * 0x184;
    ow_motion_start(actor, record, (int32_t)g->delays[first_sx]);
}

void ow_motion_advance(uint8_t *actor, int32_t dt)
{
    uint8_t *rec = (uint8_t *)(uintptr_t)mot_rd32(actor, 0x134);
    int32_t divisor = (int32_t)mot_rd32(actor, 0x13C);
    int16_t period_word;
    int32_t period;
    int32_t time;
    int8_t root_byte;
    size_t edi;
    int32_t slot;
    memcpy(&period_word, rec + 0x180, 2);
    period = ((int32_t)period_word << 3) / divisor;
    mot_wr32(rec, 0x180, (uint32_t)period);
    time = (int32_t)mot_rd32(actor, 0x138);
    if (time >= period) {
        if (rec[0x17C] != 0)
            mot_wr32(actor, 0x138, (uint32_t)(time - period));
        else
            mot_wr32(actor, 0x138, (uint32_t)period);
    }
    root_byte = (int8_t)rec[0x178];
    rec[0x178] = (uint8_t)(((int32_t)root_byte << 3) / divisor);
    ow_motion_sample_root(rec, (int16_t *)(actor + 0x120),
                          (int32_t)mot_rd32(actor, 0x138), period);
    rec[0x178] = (uint8_t)root_byte;
    for (edi = 0, slot = 0; edi != 0x168; edi += 0x14, slot++) {
        uint8_t *chan = rec + edi;
        int8_t ticks;
        int32_t scaled;
        if ((int32_t)mot_rd32(chan, 0) <= 0)
            continue;
        ticks = (int8_t)chan[0x10];
        scaled = ((int32_t)ticks << 3) / divisor;
        chan[0x10] = (uint8_t)scaled;
        mot_wr32(chan, 0xC, (uint32_t)scaled);
        ow_motion_sample_channel(
            (int32_t *)(actor + (size_t)slot * 0x10), chan,
            (int32_t)mot_rd32(actor, 0x138),
            (int32_t)(int8_t)rec[0x17C]);
        chan[0x10] = (uint8_t)ticks;
        mot_wr32(chan, 0xC, (uint32_t)(int32_t)ticks);
    }
    mot_wr32(rec, 0x180, (uint32_t)(int32_t)period_word);
    mot_wr32(actor, 0x138,
             (uint32_t)((int32_t)mot_rd32(actor, 0x138) + dt));
}

/* motion_apply (0x4159AC), motion_ended (0x415ACC),
 * motion_ended_or_looping (0x415B0C), motion_pool_reset
 * (0x415B68) and motion_read_file (0x415B74). */

static uint16_t mot_rd16u(const uint8_t *p, size_t at)
{
    uint16_t v;
    memcpy(&v, p + at, 2);
    return v;
}

static void mot_wr16(uint8_t *p, size_t at, uint16_t v)
{
    memcpy(p + at, &v, 2);
}

static int32_t mot_scaled_period(const uint8_t *actor,
                                 const uint8_t *rec)
{
    return ((int32_t)mot_rd32(rec, 0x180) << 3)
           / (int32_t)mot_rd32(actor, 0x13C);
}

int32_t ow_motion_ended(const uint8_t *actor)
{
    const uint8_t *rec =
        (const uint8_t *)(uintptr_t)mot_rd32(actor, 0x134);
    if (rec == NULL)
        return 1;
    return mot_scaled_period(actor, rec)
                   > (int32_t)mot_rd32(actor, 0x138)
               ? 0
               : 1;
}

int32_t ow_motion_ended_or_looping(const uint8_t *actor)
{
    const uint8_t *rec =
        (const uint8_t *)(uintptr_t)mot_rd32(actor, 0x134);
    if (rec == NULL)
        return 1;
    if (mot_scaled_period(actor, rec)
        <= (int32_t)mot_rd32(actor, 0x138))
        return 1;
    return rec[0x17C] != 0 ? 1 : 0;
}

void ow_motion_pool_reset(const ow_motion_read_globals *g)
{
    mot_wr32(g->pool_cursor, 0, 0);
}

int32_t ow_motion_apply(uint8_t *actor, const int32_t *sintab,
                        const ow_motion_ops *ops)
{
    int f;
    size_t at;
    uint8_t *node0;
    uint32_t result = 0;
    mot_wr16(actor, 0x04,
             (uint16_t)(mot_rd16u(actor, 0x04)
                        + mot_rd16u(actor, 0x130)));
    mot_wr16(actor, 0x14,
             (uint16_t)(mot_rd16u(actor, 0x14)
                        + mot_rd16u(actor, 0x128)));
    mot_wr16(actor, 0x16,
             (uint16_t)(mot_rd16u(actor, 0x16)
                        + mot_rd16u(actor, 0x12A)));
    mot_wr16(actor, 0x18,
             (uint16_t)(mot_rd16u(actor, 0x18)
                        + mot_rd16u(actor, 0x12C)));
    for (f = 0; f < 3; f++) {
        size_t off = 0x128 + (size_t)f * 2;
        int32_t v = (int32_t)(int16_t)mot_rd16u(actor, off);
        result = (uint32_t)mot_call(ops, 0x4C650C, v, 0, 0x12, 0, 0);
        mot_wr16(actor, off, (uint16_t)result);
    }
    for (at = 0; at != 0x120; at += 0x10) {
        uint8_t *node =
            (uint8_t *)(uintptr_t)mot_rd32(actor, at);
        if (node != NULL)
            result = (uint32_t)(uintptr_t)node;
        if (node != NULL && mot_rd32(node, 0) != 0) {
            uint8_t *child =
                (uint8_t *)(uintptr_t)mot_rd32(node, 0);
            result = (uint32_t)(uintptr_t)(child + 4);
            (void)ow_angles_to_matrix(
                sintab, (const int16_t *)(actor + at + 4),
                (int32_t *)(child + 4));
        }
    }
    node0 = (uint8_t *)(uintptr_t)mot_rd32(actor, 0);
    if (node0 != NULL)
        result = (uint32_t)(uintptr_t)node0;
    if (node0 != NULL && mot_rd32(node0, 0) != 0) {
        uint8_t *child =
            (uint8_t *)(uintptr_t)mot_rd32(node0, 0);
        mot_wr32(child, 0x28,
                 (uint32_t)(int32_t)(int16_t)mot_rd16u(actor,
                                                       0x120));
        mot_wr32(child, 0x2C,
                 (uint32_t)(int32_t)(int16_t)mot_rd16u(actor,
                                                       0x122));
        result = (uint32_t)(uintptr_t)child;
        mot_wr32(child, 0x30,
                 (uint32_t)(int32_t)(int16_t)mot_rd16u(actor,
                                                       0x124));
    }
    mot_wr16(actor, 0x04,
             (uint16_t)(mot_rd16u(actor, 0x04)
                        - mot_rd16u(actor, 0x130)));
    /* 0x415AB8 replaces AX only. EAX still carries the last
     * decay result, channel pointer, matrix destination or root. */
    return (int32_t)((result & 0xFFFF0000u) | mot_rd16u(actor, 0x130));
}

int32_t ow_motion_read_file(const char *name, uint8_t *out,
                            const ow_motion_read_globals *g,
                            const ow_motion_ops *ops)
{
    int32_t handle;
    int32_t head[1];
    int32_t count;
    int32_t cursor;
    int32_t end;
    uint8_t *dst;
    handle = mot_call(ops, 0x4CE158, (int32_t)(uintptr_t)name, 0,
                      1, 1, 1);
    if (handle == -1)
        return 0;
    (void)mot_call(ops, 0x4CE4D8, handle,
                   (int32_t)(uintptr_t)head, 4, 0, 0);
    count = head[0];
    cursor = (int32_t)mot_rd32(g->pool_cursor, 0);
    end = (count * 4 + count) * 4 - count + cursor;
    if (end >= 0x21340)
        return 0;
    dst = g->named_base + (size_t)(cursor * 8);
    (void)mot_call(ops, 0x4CE4D8, handle,
                   (int32_t)(uintptr_t)dst,
                   ((count * 4 + count) * 4 - count) * 8, 0, 0);
    (void)mot_call(ops, 0x4CE640, handle, 0, 0, 0, 0);
    mot_finish_named(out, dst, count, end, g);
    return 1;
}

static int32_t bv_call(const ow_bvh_ops *ops, uint32_t va,
                       int32_t eax, int32_t edx, int32_t ebx,
                       int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    return ops->call_regs(va, &a);
}
static void bv_wrf64(uint8_t *p, int32_t off, double v)
{
    memcpy(p + off, &v, 8);
}
static double bv_rdf64(const uint8_t *p, int32_t off)
{
    double v;
    memcpy(&v, p + off, 8);
    return v;
}
static void *bv_rdptr(const uint8_t *p, int32_t off)
{
    return (void *)(uintptr_t)mot_rd32(p, (size_t)off);
}
static int bv_state_ok(const uint8_t *p)
{
    const uint8_t *vt = (const uint8_t *)bv_rdptr(p, 0);
    const uint8_t *q = p + (ptrdiff_t)mot_rd32(vt, 4);
    return (mot_rd32(q, 0x10) & 3) == 0;
}
static int bv_is_stand(const ow_bvh_globals *g, const char *name)
{
    int i;
    for (i = 0; i < 4; i++)
        if (ow_strcmp(name, g->stand_names[i]) == 0)
            return 1;
    return 0;
}

/* The writer reads three translations and 18 rotation triples.
 * Keep both the byte count and the row offsets in the CRT's range. */
static int bv_valid_rows(int32_t n, int32_t width)
{
    return width >= 3 + 18 * 3 && n > 0 && n <= INT32_MAX / 8 / width;
}

/* motion_read_bvh (0x415E54), batch 134 - see owhook.h.
 * B plays ebp; the stream object starts at B-0x4E and
 * the token buffer at B-0x11D2, exactly as dumped. */
void ow_motion_read_bvh(const char *name,
                        const ow_bvh_globals *g,
                        const ow_bvh_ops *ops)
{
    static uint8_t frame[0x1300];
    uint8_t *B = frame + 0x11D2;
    uint8_t *obj = B - 0x4E;
    uint8_t *sub = B - 0xA;
    uint8_t *tok = B - 0x11D2;
    const char *ext;
    int32_t channels = 0, byteoff = 0, expected = 0;

    if (name == NULL)
        return;
    memset(frame, 0, sizeof frame);
    mot_wr32(B, 0x56, (uint32_t)(uintptr_t)name);
    mot_wr32(B, 0x4A, 0);
    {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)obj;
        a.ebx = (int32_t)(uintptr_t)name;
        a.ecx = 1;
        a.stack[0] = *g->open_mode;
        (void)ops->call_regs(0x4CEE94, &a);
    }
    if ((mot_rd32(B, 0x16) & 3) != 0)
        goto teardown;
    ext = ow_strrchr(name, '.');
    if (ext == NULL)
        goto teardown;
    if (ow_strcmp(ext, g->ext_bvh) == 0) {
        mot_wr32(B, 0x76, 0);
        mot_wr32(B, 0x72, 0);
        for (;;) {
            if ((mot_rd32(B, 0x16) & 4) != 0)
                break;
            if (mot_rd32(B, 0x72) != 0) {
                if (expected <= (int32_t)mot_rd32(B, 0x76))
                    break;
                (void)bv_call(ops, 0x4CEFC4,
                              (int32_t)(uintptr_t)sub,
                              (int32_t)(mot_rd32(B, 0x4E) + byteoff),
                              0, 0);
                mot_wr32(B, 0x76, mot_rd32(B, 0x76) + 1);
                byteoff += 8;
                continue;
            }
            (void)bv_call(ops, 0x4CF030,
                          (int32_t)(uintptr_t)sub,
                          (int32_t)(uintptr_t)tok, 0, 0);
            if (ow_strcmp((const char *)tok,
                          g->tok_frames) == 0) {
                int32_t n, step, k;
                uint8_t *data, *table;
                (void)bv_call(ops, 0x4CF124,
                              (int32_t)(uintptr_t)sub,
                              (int32_t)(uintptr_t)(B + 0x4A),
                              0, 0);
                n = (int32_t)mot_rd32(B, 0x4A);
                if (expected || !bv_valid_rows(n, channels))
                    goto teardown;
                expected = n * channels;
                data = (uint8_t *)(uintptr_t)bv_call(
                    ops, 0x4CF180, n * channels * 8, 0, 0, 0);
                mot_wr32(B, 0x66, (uint32_t)(uintptr_t)data);
                mot_wr32(B, 0x4E, (uint32_t)(uintptr_t)data);
                table = (uint8_t *)(uintptr_t)bv_call(
                    ops, 0x4CF180, n * 4, 0, 0, 0);
                if (!data || !table)
                    goto teardown;
                mot_wr32(B, 0x62, (uint32_t)(uintptr_t)table);
                step = channels * 8;
                for (k = 0; k < n; k++)
                    mot_wr32(table, (size_t)k * 4,
                             (uint32_t)(uintptr_t)(data
                                                   + k * step));
            } else if (ow_strcmp((const char *)tok,
                                 g->tok_time) == 0) {
                (void)bv_call(ops, 0x4CEFC4,
                              (int32_t)(uintptr_t)sub,
                              (int32_t)(uintptr_t)(B + 0x3A),
                              0, 0);
                mot_wr32(B, 0x72, 1);
            } else if (ow_strcmp((const char *)tok,
                                 g->tok_channels) == 0) {
                (void)bv_call(ops, 0x4CF124,
                              (int32_t)(uintptr_t)sub,
                              (int32_t)(uintptr_t)(B + 0x52),
                              0, 0);
                if (expected || mot_rd32(B, 0x52) > (uint32_t)(INT32_MAX - channels))
                    goto teardown;
                channels += (int32_t)mot_rd32(B, 0x52);
            }
        }
    } else if (ow_strcmp(ext, g->ext_prn) == 0) {
        int32_t edi = 0, esi = 0;
        (void)bv_call(ops, 0x4CF188,
                      (int32_t)(uintptr_t)sub, 0, 0, 0);
        for (;;) {
            int32_t r = bv_call(ops, 0x4CF1B8,
                                (int32_t)(uintptr_t)sub,
                                (int32_t)(uintptr_t)tok,
                                0x1000, 0xA);
            if (!bv_state_ok((const uint8_t *)(uintptr_t)
                                 (uint32_t)r))
                break;
            (void)bv_call(ops, 0x4CF1E0,
                          (int32_t)(uintptr_t)(B - 0xD2), edi,
                          (int32_t)(uintptr_t)tok, 0x1000);
            esi = edi;
            for (;;) {
                int32_t r2 = bv_call(
                    ops, 0x4CEFC4,
                    (int32_t)(uintptr_t)(B - 0x8A),
                    (int32_t)(uintptr_t)(B + 0x32), 0, 0);
                if (!bv_state_ok((const uint8_t *)(uintptr_t)
                                     (uint32_t)r2))
                    break;
                esi++;
            }
            mot_wr32(B, 0x4A, mot_rd32(B, 0x4A) + 1);
            (void)bv_call(ops, 0x4CF240,
                          (int32_t)(uintptr_t)sub,
                          (int32_t)(uintptr_t)(B + 0x7E), 0,
                          (int32_t)mot_rd32(B, 0x4A));
            (void)bv_call(ops, 0x4CDEEC,
                          (int32_t)(uintptr_t)(B - 0xD2), edi,
                          0, 0);
            if (!bv_valid_rows((int32_t)mot_rd32(B, 0x4A), esi) ||
                (channels && esi != channels))
                goto teardown;
            channels = esi;
        }
        if (!channels)
            goto teardown;
        (void)bv_call(ops, 0x4CF2C8,
                      (int32_t)(uintptr_t)obj,
                      (int32_t)mot_rd32(B, 0x56), 1,
                      *g->open_mode);
        (void)bv_call(ops, 0x4CF2FC,
                      (int32_t)(uintptr_t)obj,
                      (int32_t)mot_rd32(B, 0x56), 1,
                      *g->open_mode);
        {
            int32_t n = (int32_t)mot_rd32(B, 0x4A), k;
            uint8_t *data = (uint8_t *)(uintptr_t)bv_call(
                ops, 0x4CF180, n * esi * 8, 0, 0, 0);
            uint8_t *table = (uint8_t *)(uintptr_t)bv_call(
                ops, 0x4CF180, n * 4, 0, 0, 0);
            if (!data || !table)
                goto teardown;
            expected = n * esi;
            mot_wr32(B, 0x62, (uint32_t)(uintptr_t)table);
            for (k = 0; k < n; k++)
                mot_wr32(table, (size_t)k * 4,
                         (uint32_t)(uintptr_t)(data
                                               + k * esi * 8));
            byteoff = 0;
            channels = 0;
            for (;;) {
                if ((mot_rd32(B, 0x16) & 4) != 0)
                    break;
                if (channels >= n * esi)
                    break;
                (void)bv_call(ops, 0x4CEFC4,
                              (int32_t)(uintptr_t)sub,
                              (int32_t)(uintptr_t)(data + byteoff),
                              0, 0);
                channels++;
                byteoff += 8;
            }
        }
        {
            static const double frame_time =
                0.03333333333333333287074040639475647;
            bv_wrf64(B, 0x3A, frame_time);
        }
    }
    (void)bv_call(ops, 0x4CF2C8, (int32_t)(uintptr_t)obj,
                  0, 0, 0);
    if (!expected || byteoff != expected * 8 || (mot_rd32(B, 0x16) & 3))
        goto teardown;
    if ((int32_t)mot_rd32(B, 0x4A) > 0) {
        int32_t n = (int32_t)mot_rd32(B, 0x4A), i, j;
        for (i = 0; i < n; i++) {
            uint8_t *row = (uint8_t *)bv_rdptr(
                (const uint8_t *)(uintptr_t)mot_rd32(B, 0x62),
                i * 4);
            for (j = 0; j < 3; j++)
                bv_wrf64(row, j * 8,
                         bv_rdf64(row, j * 8) * *g->k_794);
        }
    }
    {
        const char *bs = ow_strrchr(name, '\\');
        const char *base = bs ? bs + 1 : name;
        char *out = (char *)(B - 0x1D2);
        int32_t f;
        if (ext <= base || ext - base > 0x100 - 4 || strchr(base, '/'))
            goto teardown;
        memcpy(out, base, (size_t)(ext - base));
        memcpy(out + (ext - base), ".mc", 4);
        f = bv_call(ops, 0x4CF513,
                    (int32_t)(uintptr_t)out,
                    (int32_t)(uintptr_t)g->mode_wb, 0, 0);
        mot_wr32(B, 0x6E, (uint32_t)f);
        if (f == 0)
            goto teardown;
        if (bv_is_stand(g, name)) {
            int32_t n = (int32_t)mot_rd32(B, 0x4A);
            mot_wr32(B, 0x4A,
                     (uint32_t)((n - (n >> 31)) >> 1));
            (void)bv_call(ops, 0x4CF5FF,
                          (int32_t)(uintptr_t)(B + 0x4A), 4,
                          1, f);
            mot_wr32(B, 0x4A, (uint32_t)n);
        } else {
            (void)bv_call(ops, 0x4CF5FF,
                          (int32_t)(uintptr_t)(B + 0x4A), 4,
                          1, f);
        }
        mot_wr32(B, 0x5A, 0);
        while ((int32_t)mot_rd32(B, 0x5A)
               < (int32_t)mot_rd32(B, 0x4A)) {
            uint8_t *row = (uint8_t *)bv_rdptr(
                (const uint8_t *)(uintptr_t)mot_rd32(B, 0x62),
                (int32_t)mot_rd32(B, 0x5A) * 4);
            int16_t trip[3];
            int32_t s;
            trip[0] = (int16_t)(int32_t)(bv_rdf64(row, 0)
                                         * *g->k_79c
                                         * *g->k_7a4);
            trip[1] = (int16_t)(int32_t)(bv_rdf64(row, 8)
                                         * *g->k_79c
                                         * *g->k_7a4);
            trip[2] = (int16_t)(int32_t)(bv_rdf64(row, 0x10)
                                         * *g->k_79c
                                         * *g->k_7a4);
            memcpy(B + 0x42, trip, 6);
            (void)bv_call(ops, 0x4CF5FF,
                          (int32_t)(uintptr_t)(B + 0x42), 8,
                          1, f);
            for (s = 0; s != 0x1B0; s += 0x18) {
                trip[0] = (int16_t)(int32_t)(
                    -bv_rdf64(row, s + 0x20) * *g->k_7ac
                    * *g->k_7b4);
                trip[1] = (int16_t)(int32_t)(
                    -bv_rdf64(row, s + 0x28) * *g->k_7ac
                    * *g->k_7b4);
                trip[2] = (int16_t)(int32_t)(
                    -bv_rdf64(row, s + 0x18) * *g->k_7ac
                    * *g->k_7b4);
                memcpy(B + 0x42, trip, 6);
                (void)bv_call(ops, 0x4CF5FF,
                              (int32_t)(uintptr_t)(B + 0x42),
                              8, 1, f);
            }
            if (bv_is_stand(g, name))
                mot_wr32(B, 0x5A, mot_rd32(B, 0x5A) + 1);
            mot_wr32(B, 0x5A, mot_rd32(B, 0x5A) + 1);
        }
        (void)bv_call(ops, 0x4CF7E5, f, 0, 0, 0);
    }
teardown:
    (void)bv_call(ops, 0x4CDE64, (int32_t)(uintptr_t)obj, 0,
                  0, 0);
}

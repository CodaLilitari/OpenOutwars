/* world_load_ramps (0x4EC994) and file_read_into (0x4CE6C8),
 * transcribed from the GOG exe (.GPC/.RPC format in tools/ramp_tool.py).
 *
 * world_load_ramps reads the group file then the ramp file through
 * file_read_into into the game's shared file buffer, checks magic
 * ("CPMG"/"CPMR"), version 0x43 and the record limits (200 groups,
 * 1000 ramps, signed compares so a negative count slips through),
 * and block-copies the FULL data areas (0x1900 group bytes at
 * world+0x9C40, 0x9C40 ramp bytes at world+0) whatever the counts
 * say. Failures are fatal in the original (message, then exit(-1));
 * the fatal op keeps that shape, and the returns after it here are
 * only so tests can observe. Counts go through the EAX world
 * argument, the data through *g_world - two pointers the game keeps
 * equal - and +0xB544 is zeroed on the ramp half for reasons the
 * code does not name.
 *
 * file_read_into forwards its three flag words to the unified open
 * (still original, injected): prompt-on-missing, allow-type-5
 * search dirs, and a stack word whose nonzero value lets the open
 * run its insert-disc path instead of failing silently. The read
 * and close then go through the current .ff archive when one is set
 * current, else the OS - re-checking both globals each time, as the
 * open may have changed them. */
#include "owhook.h"
#include <string.h>

static uint32_t rd32(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

static void wr32(uint8_t *p, uint32_t v)
{
    memcpy(p, &v, 4);
}

void ow_path_split(const char *path, char *dir_out, char *name_out)
{
    const char *bs = NULL;
    const char *p;
    for (p = path; *p != '\0'; p++) {
        if (*p == '\\')
            bs = p;
    }
    if (bs == NULL) {
        if (dir_out != NULL)
            dir_out[0] = '\0';
        if (name_out != NULL)
            strcpy(name_out, path);
        return;
    }
    if (dir_out != NULL) {
        size_t n = (size_t)(bs - path);
        memcpy(dir_out, path, n);
        dir_out[n] = '\0';
    }
    if (name_out != NULL)
        strcpy(name_out, bs + 1);
}

uintptr_t ow_file_open(const char *path, uint32_t *size_out,
                       int32_t prompt, int32_t allow_type5,
                       int32_t stack_flag, const ow_open_ops *ops,
                       ow_ff_archive *current, uint32_t *current_flag,
                       const ow_ff_search_dirs *search,
                       const int32_t *search_types)
{
    uintptr_t handle;
    int32_t retries = 0;
    int gave_up = 0;

    if (current != NULL) {
        char basename[0x12C];
        ow_ff_slot *slot;
        ow_path_split(path, NULL, basename);
        slot = ow_ff_open_entry(current, basename);
        if (slot != NULL) {
            *current_flag = 1;
            if (size_out != NULL)
                *size_out = slot->size;
            return (uintptr_t)slot;
        }
        *current_flag = 0;
    }

    for (;;) {
        handle = ops->create_file(path);
        if (handle == (uintptr_t)-1 && search != NULL && search->count > 0) {
            char joined[0x12C];
            int32_t i = 0;
            for (;;) {
                if (allow_type5 != 0 || search_types[i] != 5) {
                    /* unbounded join, as in the original; its
                     * lstrcpyA/lstrcatA tolerate NULL sources
                     * (the game does call with path NULL) */
                    strcpy(joined,
                           search->dirs[i] ? search->dirs[i] : "");
                    strcat(joined, "\\");
                    strcat(joined, path ? path : "");
                    handle = ops->create_file(joined);
                    if (handle != (uintptr_t)-1)
                        break;
                }
                i++;
                if (i >= search->count)
                    break;
            }
        }
        if (handle != (uintptr_t)-1)
            break;
        if (prompt == 0)
            break;
        retries++;
        if (retries < 3) {
            ops->prompt_missing(0x13, NULL);
        } else if (ops->prompt_missing(stack_flag != 0 ? 0x15 : 0x14,
                                        path) == 2) {
            gave_up = 1;
        }
        if (gave_up)
            break;
    }

    if (handle == (uintptr_t)-1) {
        if (size_out != NULL)
            *size_out = 0;
        if (stack_flag == 0)
            return (uintptr_t)-1;
        ops->insert_disc();
    }
    if (size_out != NULL)
        *size_out = ops->file_size(handle);
    return handle;
}

int32_t ow_file_read_into(void *buf, const char *path,
                          int32_t prompt, int32_t allow_type5,
                          int32_t stack_flag,
                          const ow_file_ops *ops,
                          ow_ff_archive **current, uint32_t *current_flag)
{
    uint32_t size = 0;
    uintptr_t handle;
    int32_t read_count;

    handle = ops->open_file(path, &size, prompt, allow_type5, stack_flag);
    if (handle == (uintptr_t)-1)
        return 0;

    if (*current != NULL && *current_flag == 1)
        read_count = (int32_t)ow_ff_read(*current, (ow_ff_slot *)handle,
                                          buf, (int32_t)size);
    else
        read_count = (int32_t)ops->read_file(handle, buf, size);

    if (*current != NULL && *current_flag == 1)
        ow_ff_close_entry((ow_ff_slot *)handle);
    else
        ops->close_file(handle);
    return read_count;
}

void ow_world_load_ramps(uint8_t *world, uint8_t *world_data,
                         const char *gpc_path, const char *rpc_path,
                         const uint8_t *file_buffer,
                         const ow_world_ops *ops)
{
    int32_t count;

    ops->read_into((void *)file_buffer, gpc_path);
    if (rd32(file_buffer) != 0x474D5043u) { /* "CPMG" */
        ops->fatal(OW_RAMP_ERR_GROUP_MAGIC);
        return;
    }
    if (rd32(file_buffer + 4) != 0x43) {
        ops->fatal(OW_RAMP_ERR_GROUP_VERSION);
        return;
    }
    count = (int32_t)rd32(file_buffer + 16);
    wr32(world + 0xB548, (uint32_t)count);
    if (count > 200) {
        ops->fatal(OW_RAMP_ERR_GROUP_COUNT);
        return;
    }
    memcpy(world_data + 0x9C40, file_buffer + 0x14, 0x1900);

    ops->read_into((void *)file_buffer, rpc_path);
    if (rd32(file_buffer) != 0x524D5043u) { /* "CPMR" */
        ops->fatal(OW_RAMP_ERR_RAMP_MAGIC);
        return;
    }
    if (rd32(file_buffer + 4) != 0x43) {
        ops->fatal(OW_RAMP_ERR_RAMP_VERSION);
        return;
    }
    count = (int32_t)rd32(file_buffer + 16);
    wr32(world + 0xB544, 0);
    wr32(world + 0xB540, (uint32_t)count);
    if (count > 1000) {
        ops->fatal(OW_RAMP_ERR_RAMP_COUNT);
        return;
    }
    memcpy(world_data, file_buffer + 0x14, 0x9C40);
}

/* ---- ground queries ------------------------------------------------- */

/* sign-extended i16 at byte offset `off`, read the game's way
 * (dword load at off-2 arithmetic-shifted right 16 in the original;
 * callers here pass the dword's offset). */
static int32_t sxw(const uint8_t *p, size_t dword_off)
{
    return (int32_t)rd32(p + dword_off) >> 16;
}

static int16_t rd16s(const uint8_t *p)
{
    int16_t v;
    memcpy(&v, p, 2);
    return v;
}

static int32_t idiv32(int32_t num, int32_t den)
{
    return num / den; /* C truncation == idiv */
}

int32_t ow_world_group_at(const uint8_t *world, const int32_t point[3])
{
    int32_t count = (int32_t)rd32(world + 0xB548);
    int32_t result = count - 1;
    int32_t i;

    for (i = 0; i < count; i++) {
        const uint8_t *g = world + 0x9C40 + (size_t)i * 0x20;
        int32_t lx = point[0] - (int32_t)rd32(g + 0);
        int32_t ly = point[1] - (int32_t)rd32(g + 4);
        int32_t size_x = (int32_t)rd32(g + 0xC);
        int32_t size_y = (int32_t)rd32(g + 0x10);
        int inside = 0;

        if (g[0x1C] != 0) {
            int32_t cosv = sxw(g, 0x14);
            int32_t sinv = sxw(g, 0x12);
            int32_t nx = (lx * cosv - ly * sinv) >> 12;
            int32_t ny = (cosv * ly + sinv * lx) >> 12;
            lx = nx;
            ly = ny;
        }
        if (lx >= 0 && ly >= 0 && lx <= size_x && ly <= size_y) {
            uint32_t shape = g[0x1E];
            if (shape == 0) {
                inside = 1;
            } else if (shape == 2) {
                if (!(ly > idiv32(size_y * lx, size_x)))
                    inside = 1;
            } else if (shape == 1) {
                int32_t half = size_y >> 1;
                int32_t quarter = size_x >> 2;
                int32_t dy = ly - half;
                if (lx < quarter) {
                    if (ly > half)
                        inside = lx > idiv32(dy * quarter, half);
                    else
                        inside = lx > idiv32((half - ly) * quarter, half);
                } else if (lx < size_x - quarter) {
                    inside = 1;
                } else {
                    int32_t cx2 = lx - ((size_x + size_x * 2) >> 2);
                    if (ly < half)
                        inside = cx2 < idiv32(ly * quarter, half);
                    else
                        inside = cx2 < idiv32((half - dy) * quarter, half);
                }
            }
        }
        if (inside) {
            result = i;
            if (point[2] + 0xA0 > (int32_t)rd32(g + 8))
                return result;
        }
        count = (int32_t)rd32(world + 0xB548);
    }
    return result;
}

int32_t ow_ramp_height_rect(const uint8_t *ramp, int32_t u, int32_t v)
{
    int32_t span0 = sxw(ramp, 0);
    int32_t span1 = sxw(ramp, 2);
    int32_t h0 = (int32_t)rd32(ramp + 0x10);
    int32_t h1 = (int32_t)rd32(ramp + 0x14);
    int32_t h2 = (int32_t)rd32(ramp + 0x18);
    int32_t h3 = (int32_t)rd32(ramp + 0x1C);

    if (ramp[1] != 0) {
        int32_t bottom = h0 + idiv32(u * (h1 - h0), span0);
        int32_t top = h2 + idiv32(u * (h3 - h2), span0);
        return bottom + idiv32(v * (top - bottom), span1);
    }
    if (h2 - h0 == 0)
        return h0 + idiv32(u * (h1 - h0), span0);
    return h0 + idiv32(v * (h2 - h0), span1);
}

int32_t ow_ramp_height_annular(const uint8_t *ramp, int32_t radius,
                               int32_t angle)
{
    int32_t r0 = sxw(ramp, 0);
    int32_t a0 = sxw(ramp, 4);
    int32_t ang_span = sxw(ramp, 6) - a0;
    int32_t rad_span = sxw(ramp, 2) - r0;
    int32_t rad_frac = radius - r0;
    int32_t ang = angle - a0;
    int32_t ha = sxw(ramp, 8);
    int32_t hb = sxw(ramp, 0xA);
    int32_t hc = sxw(ramp, 0xC);
    int32_t hd = sxw(ramp, 0xE);

    while (ang < 0)
        ang += 0x1000;
    while (ang > 0xB4)
        ang -= 0x1000;

    if (ramp[1] != 0) {
        int32_t left = ha + idiv32(ang * (hb - ha), ang_span);
        int32_t right = hc + idiv32(ang * (hd - hc), ang_span);
        return left + idiv32(rad_frac * (right - left), rad_span);
    }
    if (hc - ha == 0)
        return ha + idiv32(ang * (hb - ha), ang_span);
    return ha + idiv32(rad_frac * (hc - ha), rad_span);
}

static int32_t ow_isqrt(int32_t n)
{
    uint32_t root = 0;
    uint32_t bit = 0x40000000u;
    int32_t rem = n;

    while (bit != 0) {
        int32_t t = (int32_t)((uint32_t)rem - bit);
        if (t >= 0 && (int32_t)(t - (int32_t)root) >= 0) {
            rem = t - (int32_t)root;
            root = (root >> 1) | bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return (int32_t)root;
}

static void ramp_local_uv(const uint8_t *ramp, int32_t dx, int32_t dy,
                          int32_t *u, int32_t *v)
{
    int32_t dir0 = sxw(ramp, 4);
    int32_t dir1 = sxw(ramp, 6);
    *u = (dx * dir1 - dy * dir0) >> 12;
    *v = (dy * dir1 + dir0 * dx) >> 12;
}

static int32_t qi32(const uint8_t *q, size_t off)
{
    return (int32_t)rd32(q + off);
}

static int32_t ramp_test_rect(const uint8_t *world, const uint8_t *ramp,
                              uint8_t *query, int32_t *ground,
                              const int16_t *atan_table)
{
    int32_t dx = qi32(query, 0) - (int32_t)rd32(ramp + 0x20);
    int32_t dy = qi32(query, 4) - (int32_t)rd32(ramp + 0x24);
    int32_t u, v, h;

    ramp_local_uv(ramp, dx, dy, &u, &v);
    if (u < 0 || v < 0 || u > sxw(ramp, 0) || v > sxw(ramp, 2))
        return 0;
    if (ramp[0] == 1) {
        if (idiv32(sxw(ramp, 2) * u, sxw(ramp, 0)) < v)
            return 0;
    }

    h = ow_ramp_height_rect(ramp, u, v);
    if (h <= *ground)
        return 0;
    if (qi32(query, 8) + 0xA0 > h) {
        *ground = h;
        query[0x25] = 0;
        return 1;
    }

    /* swept test at the next point (current + displacement) */
    {
        int32_t dx2 = dx - (qi32(query, 0xC) - qi32(query, 0));
        int32_t dy2 = dy - (qi32(query, 0x10) - qi32(query, 4));
        int32_t u2, v2, h2;
        ramp_local_uv(ramp, dx2, dy2, &u2, &v2);
        h2 = ow_ramp_height_rect(ramp, u2, v2);
        if (h2 < qi32(query, 8) + 0xA0 || h2 < qi32(query, 0x14) + 0xA0) {
            *ground = h;
            query[0x25] = 1;
            return 1;
        }
        if (query[0x24] == 0)
            return 0;
        {
            const uint8_t *prev = world +
                (size_t)((int32_t)rd32(query + 0x1E) >> 16) * 40;
            if (prev[0] == 2) {
                int32_t relx = (qi32(query, 0) - (int32_t)rd32(prev + 0x18)) -
                               (qi32(query, 0xC) - qi32(query, 0));
                int32_t rely = (qi32(query, 4) - (int32_t)rd32(prev + 0x1C)) -
                               (qi32(query, 0x10) - qi32(query, 4));
                int32_t ang = ow_atan2_fixed(atan_table, relx, rely);
                int32_t radius = ow_isqrt(relx * relx + rely * rely);
                int32_t hprev = ow_ramp_height_annular(prev, radius, ang);
                if (hprev < qi32(query, 8) + 0xA0) {
                    *ground = h;
                    query[0x25] = 1;
                    return 1;
                }
                return 0;
            }
            if (ow_ramp_height_rect(prev, u2, v2) < qi32(query, 8) + 0xA0) {
                *ground = h;
                return 1;
            }
            return 0;
        }
    }
}

static int32_t ramp_test_annular(const uint8_t *world, const uint8_t *ramp,
                                 uint8_t *query, int32_t *ground,
                                 const int16_t *atan_table)
{
    int32_t dx = qi32(query, 0) - (int32_t)rd32(ramp + 0x18);
    int32_t dy = qi32(query, 4) - (int32_t)rd32(ramp + 0x1C);
    int32_t ang = ow_atan2_fixed(atan_table, dx, dy);
    int32_t radius, h;

    (void)world;
    if (sxw(ramp, 6) > 0x800 && ang < 0)
        ang += 0x1000;
    if (sxw(ramp, 4) > ang || sxw(ramp, 6) < ang)
        return 0;
    radius = ow_isqrt(dx * dx + dy * dy);
    if (radius < sxw(ramp, 0) || radius > sxw(ramp, 2))
        return 0;

    h = ow_ramp_height_annular(ramp, radius, ang);
    if (h <= *ground)
        return 0;
    if (h < qi32(query, 8) + 0xA0) {
        *ground = h;
        query[0x25] = 0;
        return 1;
    }

    {
        int32_t relx = dx - (qi32(query, 0xC) - qi32(query, 0));
        int32_t rely = dy - (qi32(query, 0x10) - qi32(query, 4));
        int32_t ang2 = ow_atan2_fixed(atan_table, relx, rely);
        int32_t radius2 = ow_isqrt(relx * relx + rely * rely);
        int32_t h2 = ow_ramp_height_annular(ramp, radius2, ang2);
        if (h2 < qi32(query, 8) + 0xA0 || h2 < qi32(query, 0x14) + 0xA0) {
            *ground = h;
            query[0x25] = 1;
            return 1;
        }
    }
    return 0;
}

int32_t ow_world_ground_at(uint8_t *world, uint8_t *query,
                           const int16_t *atan_table)
{
    int32_t point[3];
    int32_t ground, gi, first, last, i, hit_ramp = 0;
    const uint8_t *group;
    int found = 0;

    point[0] = qi32(query, 0);
    point[1] = qi32(query, 4);
    point[2] = qi32(query, 8);
    gi = ow_world_group_at(world, point);
    group = world + 0x9C40 + (size_t)gi * 0x20;
    ground = (int32_t)rd32(group + 8) - (group[0x1D] ? 0 : 0x7D00);
    first = sxw(group, 0x16);
    last = sxw(group, 0x18);

    for (i = first; i <= last; i++) {
        const uint8_t *ramp = world + (size_t)i * 40;
        int32_t hit = ramp[0] == 2
            ? ramp_test_annular(world, ramp, query, &ground, atan_table)
            : ramp_test_rect(world, ramp, query, &ground, atan_table);
        if (hit) {
            found = 1;
            hit_ramp = i;
        }
    }

    if (found) {
        const uint8_t *ramp = world + (size_t)hit_ramp * 40;
        int16_t nx = (int16_t)-rd16s(ramp + 0xA);
        int16_t ny = (int16_t)-rd16s(ramp + 0xC);
        int16_t nz = (int16_t)-rd16s(ramp + 0xE);
        uint16_t hit16 = (uint16_t)hit_ramp;
        memcpy(query + 0x20, &hit16, 2);
        memcpy(query + 0x26, &nx, 2);
        memcpy(query + 0x28, &ny, 2);
        memcpy(query + 0x2A, &nz, 2);
    }
    query[0x24] = (uint8_t)found;
    {
        uint16_t gi16 = (uint16_t)gi;
        memcpy(query + 0x22, &gi16, 2);
    }
    wr32(query + 0x18, (uint32_t)ground);
    wr32(query + 0x1C, (uint32_t)(qi32(query, 8) - ground));
    return ground;
}

/* Fog setters (0x4E7DB4..0x4E7F2C). */

static void fog_wr32(uint8_t *base, size_t off, uint32_t v)
{
    memcpy(base + off, &v, 4);
}

static uint32_t fog_rd32(const uint8_t *base, size_t off)
{
    uint32_t v;
    memcpy(&v, base + off, 4);
    return v;
}

static void fog_regs(const ow_fog_ops *ops, uint32_t va, int32_t eax,
                     int32_t edx, int32_t ebx, int32_t ecx)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    (void)ops->call_regs(va, &a);
}

static int fog_d3d(const ow_fog_ops *ops)
{
    return ops->render_mode() != 0;
}

/* the 0x4CDF84 rounding: nearest, ties to even */
static int32_t fog_iround(float f)
{
    double d = (double)f;
    int64_t whole = (int64_t)d; /* truncates toward zero */
    double fl = d < 0 && (double)whole != d ? (double)(whole - 1)
                                             : (double)whole;
    double frac = d - fl;
    if (frac > 0.5)
        fl += 1;
    else if (frac == 0.5 && ((int64_t)fl & 1) != 0)
        fl += 1;
    return (int32_t)fl;
}

static int32_t fog_f2i(float f)
{
    return fog_iround(f);
}

void ow_fog_set_enabled(int32_t on, const ow_fog_globals *g,
                        const ow_fog_ops *ops)
{
    if (!fog_d3d(ops)) {
        fog_regs(ops, 0x4F9974, on, 0, 0, 0);
        return;
    }
    if (fog_d3d(ops)) {
        fog_regs(ops, 0x4F9974, on, 0, 0, 0);
        fog_regs(ops, 0x4F0CE8, g->display, 0, 0, 0);
    }
}

void ow_fog_set_colour(int32_t r, int32_t gg, int32_t b,
                       const ow_fog_globals *g, const ow_fog_ops *ops)
{
    g->fog_colour[0] = (uint8_t)r;
    g->fog_colour[1] = (uint8_t)gg;
    g->fog_colour[2] = (uint8_t)b;
    fog_wr32(g->fog_colour, 4,
         (uint32_t)((r & 0xFF) << 16 | (gg & 0xFF) << 8 | (b & 0xFF)));
    if (!fog_d3d(ops)) {
        fog_regs(ops, 0x4F9A60, r & 0xFF, gg & 0xFF, b & 0xFF, 0);
        return;
    }
    if (fog_d3d(ops)) {
        fog_regs(ops, 0x4F9A60, r & 0xFF, gg & 0xFF, b & 0xFF, 0);
        fog_regs(ops, 0x4F0D0C, g->display, r & 0xFF, gg & 0xFF,
                 b & 0xFF);
    }
}

void ow_fog_get_colour(uint8_t *r, uint8_t *gg, uint8_t *b,
                       const ow_fog_globals *g)
{
    *r = g->fog_colour[0];
    *gg = g->fog_colour[1];
    *b = g->fog_colour[2];
}

uint32_t ow_fog_get_colour_dword(const ow_fog_globals *g)
{
    return fog_rd32(g->fog_colour, 4);
}

void ow_fog_set_range(float range, const ow_fog_globals *g,
                      const ow_fog_ops *ops)
{
    *g->fog_range = range;
    if (!fog_d3d(ops)) {
        fog_regs(ops, 0x4F9984, fog_f2i(range), 0, 0, 0);
        return;
    }
    if (fog_d3d(ops)) {
        ow_cb_args a;
        if (*g->fog_mean > 0.0f)
            range = range / *g->fog_mean;
        fog_regs(ops, 0x4F9984, fog_f2i(range), 0, 0, 0);
        memset(&a, 0, sizeof a);
        a.eax = g->display;
        memcpy(&a.stack[0], &range, 4);
        (void)ops->call_regs(0x4F0CB4, &a);
    }
}

void ow_fog_set_factors(float x, float y, float z,
                        const ow_fog_globals *g, const ow_fog_ops *ops)
{
    *g->fog_mean = (float)(((double)x + (double)y + (double)z)
                            * 0.1666666716337204);
    if (!fog_d3d(ops)) {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        memcpy(&a.stack[0], &x, 4);
        memcpy(&a.stack[1], &y, 4);
        memcpy(&a.stack[2], &z, 4);
        (void)ops->call_regs(0x4F9A90, &a);
        return;
    }
    if (!fog_d3d(ops))
        return;
    {
        float range = *g->fog_range;
        if (!fog_d3d(ops)) {
            fog_regs(ops, 0x4F9984, fog_f2i(range), 0, 0, 0);
            return;
        }
        if (*g->fog_mean > 0.0f)
            range = range / *g->fog_mean;
        fog_regs(ops, 0x4F9984, fog_f2i(range), 0, 0, 0);
        {
            ow_cb_args a;
            memset(&a, 0, sizeof a);
            a.eax = g->display;
            memcpy(&a.stack[0], &range, 4);
            (void)ops->call_regs(0x4F0CB4, &a);
        }
    }
}

/* Settings (0x46D580 load, 0x46D6B8 save, detail levels). */

static int32_t set_call(const ow_settings_ops *ops, uint32_t va,
                        int32_t eax, int32_t edx, int32_t ebx,
                        int32_t ecx, int32_t stack0)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    a.stack[0] = stack0;
    return ops->call_regs(va, &a);
}

static void detail_apply(int32_t store, int32_t a80, int32_t a78,
                         int32_t e80, int32_t lod, int32_t f996c,
                         int32_t d88, float far_value, double scale,
                         int scaled, const ow_settings_globals *g,
                         const ow_settings_ops *ops)
{
    uint8_t *world = g->world;
    *g->detail_level = store;
    set_call(ops, 0x4D4D80, a80, 0, 0, 0, 0);
    set_call(ops, 0x4D4D78, a78, 0, 0, 0, 0);
    set_call(ops, 0x4E6E80, e80, 0, 0, 0, 0);
    set_call(ops, 0x4DF874, lod, 0, 0, 0, 0);
    set_call(ops, 0x4F996C, f996c, 0, 0, 0, 0);
    set_call(ops, 0x4D4D88, d88, 0, 0, 0, 0);
    {
        int32_t bits;
        memcpy(&bits, &far_value, 4);
        set_call(ops, 0x4D4D90, 0, 0, 0, 0, bits);
    }
    ops->fog_set_enabled(world[0x3BAA]);
    if (scaled) {
        int32_t range_i, clip_i;
        memcpy(&range_i, world + 0x3BB0, 4);
        memcpy(&clip_i, world + 0x3BC4, 4);
        ops->fog_set_range((float)((double)range_i * scale));
        set_call(ops, 0x4D4DEC,
                 fog_iround((float)((double)clip_i * scale)), 0, 0, 0,
                 0);
    } else {
        int32_t range_i;
        memcpy(&range_i, world + 0x3BB0, 4);
        ops->fog_set_range((float)range_i);
        set_call(ops, 0x4D4DEC, (int32_t)fog_rd32(world, 0x3BC4), 0,
                 0, 0, 0);
    }
}

void ow_detail_level_0(const ow_settings_globals *g,
                       const ow_settings_ops *ops)
{
    detail_apply(2, 0, 0, 0, 2248, 1, 1, 5000.0f, 0.5, 1, g, ops);
}

void ow_detail_level_1(const ow_settings_globals *g,
                       const ow_settings_ops *ops)
{
    detail_apply(1, 1, 1, 0, 2248, 1, 1, 7500.0f, 0.75, 1, g, ops);
}

void ow_detail_level_2(const ow_settings_globals *g,
                       const ow_settings_ops *ops)
{
    detail_apply(0, 2, 1, 1, 4095, 0, 0, 10000.0f, 1.0, 0, g, ops);
}

int32_t ow_settings_load(const ow_settings_globals *g,
                         const ow_settings_ops *ops)
{
    void *key = g->reg_key;
    int32_t res_index = 0;
    int32_t count;
    ops->reg_init_key(key);
    if (ops->reg_open_hklm(key) != 0)
        return 1;
    if (ops->reg_read(key, "Delta Side", g->delta_side) != 0)
        *g->delta_side = 0;
    if (ops->reg_read(key, "Detail Level", g->detail_level) != 0)
        *g->detail_level = 0;
    if (ops->reg_read(key, "Resolution Index", &res_index) != 0)
        res_index = set_call(ops, 0x4EED00, g->display, 0, 0, 0, 0)
                    - 1;
    if (ops->reg_read(key, "Fog Enabled", g->fog_enabled) != 0)
        *g->fog_enabled = 1;
    ops->reg_close(key);
    count = set_call(ops, 0x4EED00, g->display, 0, 0, 0, 0);
    if (count <= res_index)
        res_index = set_call(ops, 0x4EED00, g->display, 0, 0, 0, 0)
                    - 1;
    set_call(ops, 0x4EED0C, g->display, res_index, 0, 0, 0);
    set_call(ops, 0x4E11B0, 0, *g->delta_side, 0, 0, 0);
    if (*g->detail_level == 2)
        ow_detail_level_0(g, ops);
    else if (*g->detail_level == 1)
        ow_detail_level_1(g, ops);
    else if (*g->detail_level == 0)
        ow_detail_level_2(g, ops);
    ops->fog_set_enabled((int32_t)g->world[0x3BAA] & *g->fog_enabled);
    return 0;
}

int32_t ow_settings_save(const ow_settings_globals *g,
                         const ow_settings_ops *ops)
{
    void *key = g->reg_key;
    ops->reg_init_key(key);
    set_call(ops, 0x4E1194, 0, (int32_t)(uintptr_t)g->delta_side, 0,
             0, 0);
    if (ops->reg_open_hklm(key) != 0)
        return 1;
    ops->reg_write_menu_options(key, g->delta_side, 0xC);
    ops->reg_write_dword(key, "Delta Side", *g->delta_side);
    ops->reg_write_dword(key, "Detail Level", *g->detail_level);
    ops->reg_write_dword(key, "Resolution Index", *g->display_first);
    ops->reg_write_dword(key, "Fog Enabled", *g->fog_enabled);
    ops->reg_close(key);
    return 0;
}

/* world_get (0x4843D4): the constant world pointer
 * (0x9FF620 in the game, supplied by the adapter). */
uint8_t *ow_world_get(uint8_t *world)
{
    return world;
}

/* world_clear_ramps (0x4EC950): zeroes the three
 * ramp/group counts at +0xB540/+0xB544/+0xB548 (the
 * game stores +0xB544, +0xB548, then +0xB540). */
void ow_world_clear_ramps(uint8_t *world)
{
    wr32(world + 0xB544, 0);
    wr32(world + 0xB548, 0);
    wr32(world + 0xB540, 0);
}

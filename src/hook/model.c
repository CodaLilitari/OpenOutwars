/* model_dpc_setup (0x422170) and render_set_shift (0x4DF84C),
 * transcribed from the GOG exe.
 *
 * model_dpc_setup checks the DCPM magic and 0x43 version (a bad
 * file only raises the 0x4D9980 dialog and the setup ploughs on),
 * publishes the header coordinate shift, then for each root in
 * the header root list: relocates the list entry in place, and
 * for roots whose special id is 0 or above 9 first allocates and
 * registers a structure part for it; every root then gets
 * dpc_fixup and a hierarchy walk with the shared 0x420B00
 * callback. The part pool helpers and the walker/fixup are
 * injected ops (the proxy binds the replacements where they
 * exist, the originals where they do not). */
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

static int32_t align4(int32_t v)
{
    return (v >> 2) << 2;
}

void ow_render_set_shift(int32_t *shift_global, int32_t shift,
                         const ow_shift_ops *ops)
{
    *shift_global = shift;
    ops->notify_a(shift);
    ops->notify_b(shift);
    ops->notify_c(shift);
}

void ow_model_dpc_setup(uint8_t *data, uint32_t texture_slot,
                        const ow_model_ops *ops)
{
    uint32_t base = rd32(data + 0xC);
    int32_t shift = (int32_t)rd32(data + 0x10);
    uint8_t *roots = data + align4((int32_t)(rd32(data + 0x14) - base));
    uint32_t count = rd32(roots);
    uint32_t i;

    if (rd32(data) != 0x4D504344u) /* "DCPM" */
        ops->bad_file();
    if (rd32(data + 4) != 0x43)
        ops->bad_file();

    ops->set_shift(shift);

    for (i = 0; i < count; i++) {
        uint8_t *entry_at = roots + 4 + (size_t)i * 4;
        uint32_t root_file = rd32(entry_at);
        uint8_t *root = data + align4((int32_t)(root_file - base));
        uint32_t root_addr = (uint32_t)(uintptr_t)root;
        uint16_t id;

        wr32(entry_at, root_addr);
        memcpy(&id, root + 2, 2);
        if (id == 0 || id > 9) {
            void *part = ops->part_alloc();
            ops->part_link(part);
            ops->part_register(part);
            ops->part_set_node(part, root_addr);
        }
        ops->fixup(root, base, (uint16_t)texture_slot);
        ops->walk(root, shift);
    }
}

void ow_environment_dpc_setup(int32_t arg, uint8_t **env_data,
                              uint32_t *env_base,
                              const ow_env_ops *ops)
{
    uint8_t *data;
    uint32_t base;
    int32_t shift;
    uint8_t *roots;
    uint32_t count, i;

    ops->pre_setup();
    data = ops->load_env();
    *env_data = data;
    base = rd32(data + 0xC);
    *env_base = base;
    shift = (int32_t)rd32(data + 0x10);
    ops->set_shift(shift);

    {
        uint8_t *extra = NULL;
        if (arg > 0x33847421) {
            uint32_t field = rd32(data + 0x1C);
            if (field != 0)
                extra = data + align4((int32_t)(field - base));
        }
        ops->extra_setup(extra);
    }

    roots = data + align4((int32_t)(rd32(data + 0x14) - base));
    count = rd32(roots);
    for (i = 0; i < count; i++) {
        uint8_t *entry_at = roots + 4 + (size_t)i * 4;
        uint8_t *root = data + align4((int32_t)(rd32(entry_at) - base));
        uint32_t root_addr = (uint32_t)(uintptr_t)root;
        uint16_t id;

        wr32(entry_at, root_addr);
        memcpy(&id, root + 2, 2);
        if (id == 0 || id > 9) {
            void *part = ops->part_alloc();
            ops->part_link(part);
            ops->part_register(part);
            ops->part_set_node(part, root_addr);
            wr32((uint8_t *)part + 0xF4, 0xFFF06000u);
        }
        ops->fixup(root, base, 0);
        ops->walk(root, shift);
    }
}

static void mwr32(uint8_t *p, size_t at, uint32_t v)
{
    memcpy(p + at, &v, 4);
}

static uint32_t mrd32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}

/* Object spawning (0x42244C / 0x422754 / 0x422CFC). */

static void obj_angles_to_matrix(const ow_obj_ops *ops, uint8_t *node)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)(node + 0xE4);
    a.edx = (int32_t)(uintptr_t)(node + 0xB4);
    (void)ops->call_regs(0x4C5DB0, &a);
}

static int32_t obj_spawn(int32_t type, const int32_t *pos,
                         const uint16_t *angles, int32_t field_c,
                         const ow_obj_globals *g,
                         const ow_obj_ops *ops)
{
    int32_t idx = *g->count;
    uint8_t *rec, *node;
    int i;
    if (idx >= 0x20)
        return -1;
    rec = g->records + (size_t)idx * 12;
    node = (uint8_t *)ops->part_alloc();
    mwr32(rec, 8, (uint32_t)(uintptr_t)node);
    if (node != NULL) {
        ops->part_link_head(node);
        node = (uint8_t *)(uintptr_t)mrd32(rec, 8);
        mwr32(rec, 0, (uint32_t)type);
        mwr32(node, 0xC, (uint32_t)field_c);
    }
    node = (uint8_t *)(uintptr_t)mrd32(rec, 8);
    if (node != NULL) {
        for (i = 0; i < 3; i++)
            mwr32(node, 0xEC + (size_t)i * 4, (uint32_t)pos[i]);
    }
    node = (uint8_t *)(uintptr_t)mrd32(rec, 8);
    if (node != NULL) {
        for (i = 0; i < 3; i++) {
            uint16_t w = angles[i];
            memcpy(node + 0xE4 + (size_t)i * 2, &w, 2);
        }
        node = (uint8_t *)(uintptr_t)mrd32(rec, 8);
        obj_angles_to_matrix(ops, node);
    }
    mwr32(rec, 4, 0);
    *g->count = idx + 1;
    return idx;
}

int32_t ow_object_create(int32_t type, const int32_t *pos,
                         const uint16_t *angles,
                         const ow_obj_globals *g,
                         const ow_obj_ops *ops)
{
    return obj_spawn(type, pos, angles, 0, g, ops);
}

int32_t ow_ctf_flag_create(int32_t index, const int32_t *pos,
                           const uint16_t *angles,
                           const ow_obj_globals *g,
                           const ow_obj_ops *ops)
{
    int32_t r;
    int i;
    if (index > 1 || index < 0)
        return 0; /* original returns the incoming EAX (pos) */
    for (i = 0; i < 3; i++) {
        mwr32(g->flag_block, (size_t)index * 12 + (size_t)i * 4,
             (uint32_t)pos[i]);
        memcpy(g->flag_block + 0x18 + (size_t)index * 8
                   + (size_t)i * 2,
               &angles[i], 2);
    }
    r = obj_spawn(index == 0 ? 0xAFA : 0xAFB, pos, angles,
                  index == 0 ? 0 : 0, g, ops);
    /* obj_spawn wrote field_c 0; blue (index 0) keeps its own
     * index there in the original (also 0); red writes 0 too,
     * but through ECX after the angles clobber -- same value. */
    mwr32(g->flag_block, 0x28 + (size_t)index * 4, (uint32_t)r);
    return r;
}

int32_t ow_cyball_create(const int32_t *pos, const uint16_t *angles,
                         const ow_obj_globals *g,
                         const ow_obj_ops *ops)
{
    int32_t r;
    int i;
    for (i = 0; i < 3; i++) {
        mwr32(g->cyball_block, (size_t)i * 4, (uint32_t)pos[i]);
        memcpy(g->cyball_block + 0xC + (size_t)i * 2, &angles[i],
               2);
    }
    r = obj_spawn(0xAF2, pos, angles, 0, g, ops);
    mwr32(g->cyball_block, 0x1C, (uint32_t)r);
    for (i = 0; i < 3; i++) {
        uint16_t w = 0xA;
        memcpy(g->cyball_block + 0x14 + (size_t)i * 2, &w, 2);
    }
    return r;
}

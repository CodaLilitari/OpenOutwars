/* Parity checks for hierarchy_walk_named (0x4DFCE4) over a synthetic
 * node tree: callback order (last-child-first DFS), group context,
 * translate/rescale position handling, mesh fixup calls. Exit code
 * is the number of failed checks. */
#include "owhook.h"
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

/* walker state with game-shaped buffers */
static ow_walk_frame stack_buf[0x500];
static int32_t matrix_buf[0x500 * 12];
static int32_t depth_v;
static int32_t root_mat[12];
static int32_t ident[12];
static int32_t global_mat[12];
static int fixed_up[16];
static int fixed_n;
static const uint8_t *registered[4];
static int registered_n;

static void fake_fixup(const uint8_t *node)
{
    fixed_up[fixed_n++] = node[2] | (node[3] << 8);
}
static void fake_register(const uint8_t *node)
{
    registered[registered_n++] = node;
}
static void fake_set_global(const int32_t *m)
{
    memcpy(global_mat, m, sizeof global_mat);
}

static ow_walk_state st;

static int cb_ids[32];
static const uint8_t *cb_ctx[32];
static int32_t cb_pos[32][3];
static int cb_n;

static void record_cb(int32_t id, const uint8_t *node,
                      const int32_t world_pos[3], const uint8_t *group_ctx)
{
    (void)node;
    cb_ids[cb_n] = id;
    cb_ctx[cb_n] = group_ctx;
    cb_pos[cb_n][0] = world_pos[0];
    cb_pos[cb_n][1] = world_pos[1];
    cb_pos[cb_n][2] = world_pos[2];
    cb_n++;
}

/* node arena */
static uint8_t arena[8192];
static size_t arena_at;

static void put32(uint8_t *p, size_t at, uint32_t v) { memcpy(p + at, &v, 4); }
static void put16(uint8_t *p, size_t at, uint16_t v) { memcpy(p + at, &v, 2); }
static void putp(uint8_t *p, size_t at, const void *v)
{
    put32(p, at, (uint32_t)(uintptr_t)v);
}

static uint8_t *mk_node(int opcode, int id, size_t size)
{
    uint8_t *n = arena + arena_at;
    arena_at += size;
    memset(n, 0, size);
    n[0] = (uint8_t)opcode;
    put16(n, 2, (uint16_t)id);
    return n;
}

static void reset_state(void)
{
    int i;
    depth_v = 0;
    for (i = 0; i < 12; i++)
        root_mat[i] = ident[i] = global_mat[i] = 0;
    root_mat[0] = 100;
    root_mat[1] = 200;
    root_mat[2] = 300;
    ident[0] = ident[4] = ident[8] = 4095;
    st.stack = stack_buf;
    st.depth = &depth_v;
    st.matrix_stack = matrix_buf;
    st.root_matrix = root_mat;
    st.identity = ident;
    st.global_matrix = global_mat;
    st.mesh_fixup = fake_fixup;
    st.register_ptr = fake_register;
    st.set_global_matrix = fake_set_global;
    cb_n = fixed_n = registered_n = 0;
    arena_at = 0;
}

int main(void)
{
    /* group(10) -> [mesh(11), group(12) -> [translate(13)->mesh(14),
     * leaf8(15)]] ; DFS last-first: 10,12,15,13,14,11 */
    reset_state();
    {
        uint8_t *root = mk_node(1, 10, 0x20);
        uint8_t *meshA = mk_node(0, 11, 0x20);
        uint8_t *grpB = mk_node(1, 12, 0x20);
        uint8_t *trans = mk_node(4, 13, 0x18);
        uint8_t *meshC = mk_node(0, 14, 0x20);
        uint8_t *leaf8 = mk_node(8, 15, 0x10);
        root[0x14] = 2;
        putp(root, 0x18, meshA);
        putp(root, 0x1C, grpB);
        grpB[0x14] = 2;
        putp(grpB, 0x18, trans);
        putp(grpB, 0x1C, leaf8);
        put32(trans, 4, 10);
        put32(trans, 8, 20);
        put32(trans, 0xC, 30);
        trans[0x12] = 1;
        putp(trans, 0x14, meshC);

        ow_hierarchy_walk_named(root, 0, record_cb, &st);
        expect_i("walk cb count", cb_n, 6);
        expect_i("walk order 0", cb_ids[0], 10);
        expect_i("walk order 1", cb_ids[1], 12);
        expect_i("walk order 2", cb_ids[2], 15);
        expect_i("walk order 3", cb_ids[3], 13);
        expect_i("walk order 4", cb_ids[4], 14);
        expect_i("walk order 5", cb_ids[5], 11);
        expect_i("fixup count", fixed_n, 2);
        expect_i("fixup first meshC", fixed_up[0], 14);
        expect_i("fixup then meshA", fixed_up[1], 11);
        expect_i("ctx root self", cb_ctx[0] == root, 1);
        expect_i("ctx leaf grpB", cb_ctx[2] == grpB, 1);
        expect_i("ctx meshA grpB (last seen)", cb_ctx[5] == grpB, 1);
        /* identity is 4095/4096: 100 -> 99 in the root callback */
        expect_i("root world x", cb_pos[0][0], 99);
        expect_i("root world y", cb_pos[0][1], 199);
        /* translate callback ran with the moved position */
        expect_i("trans world x", cb_pos[3][0], (110 * 4095) >> 12);
        expect_i("depth ends -1", depth_v, -1);
    }

    /* rescale (opcode 12): pos scaled by shift difference, no id */
    reset_state();
    {
        uint8_t *root = mk_node(12, 99, 0x10);
        uint8_t *mesh = mk_node(0, 21, 0x20);
        put16(root, 4, 1); /* node shift 1, root shift 0 -> sar 1 */
        put16(root, 6, 1);
        putp(root, 8, mesh);
        ow_hierarchy_walk_named(root, 0, record_cb, &st);
        expect_i("rescale cb count", cb_n, 1);
        expect_i("rescale cb id", cb_ids[0], 21);
        /* diff = frame shift (0) - node shift (1) = -1, so the
         * position doubles to (200,400,600) for the child, whose
         * callback rescale (shift 1 - root 0) halves it back before
         * the identity multiply */
        expect_i("rescale world x", cb_pos[0][0], (100 * 4095) >> 12);
        expect_i("rescale world y", cb_pos[0][1], (200 * 4095) >> 12);
    }

    /* rotate (opcode 5) with identity rotation: child state = the
     * frame index whose matrix slot the premultiply wrote */
    reset_state();
    {
        uint8_t *root = mk_node(5, 30, 0x40);
        uint8_t *mesh = mk_node(0, 31, 0x20);
        int k;
        for (k = 0; k < 9; k++)
            put32(root, 4 + (size_t)k * 4, 0);
        put32(root, 4, 4096);
        put32(root, 4 + 16, 4096);
        put32(root, 4 + 32, 4096);
        put32(root, 0x28, 1);
        put32(root, 0x2C, 2);
        put32(root, 0x30, 3);
        root[0x36] = 1;
        putp(root, 0x38, mesh);
        ow_hierarchy_walk_named(root, 0, record_cb, &st);
        expect_i("rotate cb count", cb_n, 2);
        expect_i("rotate first is self", cb_ids[0], 30);
        expect_i("rotate then mesh", cb_ids[1], 31);
        /* local (101,202,303) through identity global 4095 */
        expect_i("rotate self x", cb_pos[0][0], (101 * 4095) >> 12);
        expect_i("rotate global set", global_mat[0], 4095);
    }

    /* null stack: returns at once, depth preserved */
    reset_state();
    st.stack = NULL;
    depth_v = 7;
    {
        uint8_t *root = mk_node(1, 40, 0x20);
        ow_hierarchy_walk_named(root, 0, record_cb, &st);
        expect_i("null stack depth kept", depth_v, 7);
        expect_i("null stack no cb", cb_n, 0);
    }

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}

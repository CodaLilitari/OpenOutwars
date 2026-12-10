/* hierarchy_walk_named (0x4DFCE4): the generic .dpc hierarchy
 * walker, transcribed from the GOG exe. It runs an explicit stack
 * (0x18-byte frames in the buffer at 0x12D6C74, depth counter at
 * 0x12D6C78, 0x30-byte matrix entries at 0x12D6C7C), all passed in
 * through ow_walk_state so the core stays OS-free; the proxy binds
 * the game's own globals.
 *
 * The depth bookkeeping is transcribed literally: dispatch stores
 * the current frame index back into the depth (the pop), each
 * child-push loop stores the next write index at its head before
 * the count check (so the final store is the new count), pushes
 * stop advancing at index 0x44C while still overwriting that slot,
 * and children therefore process last-first. Opcode arms follow
 * the jump table at 0x4DFCAC (0..13; 15 and other opcodes take the
 * default leaf arm, so heightfield children are not walked).
 * Every node with a nonzero special id (u16 at +2) reaches the
 * callback with its world position (frame position rescaled by the
 * frame-vs-root shift difference, then through the frame's matrix)
 * and the last group node seen as context. */
#include "owhook.h"
#include <string.h>

static uint32_t rd32(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

static int32_t node_id(const uint8_t *node)
{
    uint16_t v;
    memcpy(&v, node + 2, 2);
    return v;
}

/* mat3 transpose (0x4C57DC): out = in transposed, 9 dwords */
static void mat3_transpose(const int32_t in[9], int32_t out[9])
{
    out[0] = in[0];
    out[1] = in[3];
    out[2] = in[6];
    out[3] = in[1];
    out[4] = in[4];
    out[5] = in[7];
    out[6] = in[2];
    out[7] = in[5];
    out[8] = in[8];
}

static int32_t abs32(int32_t v)
{
    return v < 0 ? (int32_t)(0u - (uint32_t)v) : v;
}

void ow_hierarchy_walk_named(const uint8_t *root, int32_t root_shift,
                             ow_walk_callback callback, ow_walk_state *st)
{
    int32_t saved_depth = *st->depth;
    int32_t mat_a[12], mat_b[12], transposed[12];
    int32_t ebp;
    const uint8_t *group_ctx = NULL;

    memcpy(mat_b, st->root_matrix, sizeof mat_b);
    memcpy(mat_a, st->identity, sizeof mat_a);

    if (st->stack == NULL) {
        *st->depth = saved_depth;
        return;
    }
    st->stack[0].state = 0;
    st->stack[0].node = root;
    st->stack[0].pos[0] = mat_b[0];
    st->stack[0].pos[1] = mat_b[1];
    st->stack[0].pos[2] = mat_b[2];
    st->stack[0].shift = root_shift;
    *st->depth = 1;
    memcpy(st->matrix_stack, mat_a, sizeof mat_a);

    for (;;) {
        ow_walk_frame frame;
        const uint8_t *node;
        int32_t id = 0;
        int32_t opcode;

        ebp = *st->depth - 1;
        if (ebp < 0) {
            *st->depth = ebp;
            return;
        }
        frame = st->stack[ebp];
        node = frame.node;

        *st->depth = ebp; /* dispatch pop store (0x4E04B6) */
        opcode = node[0];
        if (opcode > 0xD)
            opcode = -1;

        switch (opcode) {
        case 0: { /* mesh */
            st->mesh_fixup(node);
            id = node_id(node);
            break;
        }
        case 1: { /* group */
            int32_t i = 0;
            group_ctx = node;
            id = node_id(node);
            for (;;) {
                *st->depth = ebp;
                if (i >= node[0x14])
                    break;
                st->stack[ebp].node =
                    (const uint8_t *)(uintptr_t)rd32(node + 0x18 + (size_t)i * 4);
                st->stack[ebp].state = frame.state;
                st->stack[ebp].pos[0] = frame.pos[0];
                st->stack[ebp].pos[1] = frame.pos[1];
                st->stack[ebp].pos[2] = frame.pos[2];
                st->stack[ebp].shift = frame.shift;
                if (ebp < 0x44C)
                    ebp++;
                i++;
            }
            break;
        }
        case 2: { /* LOD records */
            int32_t i, count = (int32_t)rd32(node + 0x10);
            id = node_id(node);
            if (count <= 0)
                break;
            for (i = 0;; i++) {
                *st->depth = ebp;
                if (i >= count)
                    break;
                st->stack[ebp].node = (const uint8_t *)(uintptr_t)rd32(
                    (const uint8_t *)(uintptr_t)rd32(node + 0x14 + (size_t)i * 4) + 8);
                st->stack[ebp].state = frame.state;
                st->stack[ebp].pos[0] = frame.pos[0];
                st->stack[ebp].pos[1] = frame.pos[1];
                st->stack[ebp].pos[2] = frame.pos[2];
                st->stack[ebp].shift = frame.shift;
                if (ebp < 0x44C)
                    ebp++;
            }
            break;
        }
        case 3: { /* animation */
            int32_t i = 0;
            id = node_id(node);
            if (node[0xA] == 1)
                ((uint8_t *)node)[0xD] = 1;
            if (node[0x12] == 1)
                st->register_ptr(node);
            for (;;) {
                *st->depth = ebp;
                if (i >= node[0xB])
                    break;
                st->stack[ebp].node =
                    (const uint8_t *)(uintptr_t)rd32(node + 0x20 + (size_t)i * 4);
                st->stack[ebp].state = frame.state;
                st->stack[ebp].pos[0] = frame.pos[0];
                st->stack[ebp].pos[1] = frame.pos[1];
                st->stack[ebp].pos[2] = frame.pos[2];
                st->stack[ebp].shift = frame.shift;
                if (ebp < 0x44C)
                    ebp++;
                i++;
            }
            break;
        }
        case 4: { /* translate */
            int32_t i = 0;
            id = node_id(node);
            frame.pos[0] += (int32_t)rd32(node + 4);
            frame.pos[1] += (int32_t)rd32(node + 8);
            frame.pos[2] += (int32_t)rd32(node + 0xC);
            for (;;) {
                *st->depth = ebp;
                if (i >= node[0x12])
                    break;
                st->stack[ebp].node =
                    (const uint8_t *)(uintptr_t)rd32(node + 0x14 + (size_t)i * 4);
                st->stack[ebp].state = frame.state;
                st->stack[ebp].pos[0] = frame.pos[0];
                st->stack[ebp].pos[1] = frame.pos[1];
                st->stack[ebp].pos[2] = frame.pos[2];
                st->stack[ebp].shift = frame.shift;
                if (ebp < 0x44C)
                    ebp++;
                i++;
            }
            break;
        }
        case 5: { /* rotate + translate */
            int32_t i = 0;
            int32_t local[3], world_pos[3];
            id = node_id(node);
            local[0] = frame.pos[0] + (int32_t)rd32(node + 0x28);
            local[1] = frame.pos[1] + (int32_t)rd32(node + 0x2C);
            local[2] = frame.pos[2] + (int32_t)rd32(node + 0x30);
            {
                int32_t m[9];
                int k;
                for (k = 0; k < 9; k++)
                    m[k] = (int32_t)rd32(node + 4 + (size_t)k * 4);
                ow_mat3_mul_vec(m, local, world_pos);
            }
            frame.pos[0] = world_pos[0];
            frame.pos[1] = world_pos[1];
            frame.pos[2] = world_pos[2];
            {
                int32_t m[9];
                int k;
                for (k = 0; k < 9; k++)
                    m[k] = (int32_t)rd32(node + 4 + (size_t)k * 4);
                mat3_transpose(m, transposed);
            }
            st->set_global_matrix(st->matrix_stack +
                                  (size_t)frame.state * 12);
            ebp = *st->depth;
            ow_mat3_mul_global(st->global_matrix, transposed,
                               st->matrix_stack + (size_t)ebp * 12);
            ebp = *st->depth;
            for (;;) {
                *st->depth = ebp;
                if (i >= node[0x36])
                    break;
                st->stack[ebp].node =
                    (const uint8_t *)(uintptr_t)rd32(node + 0x38 + (size_t)i * 4);
                st->stack[ebp].state = ebp;
                st->stack[ebp].pos[0] = frame.pos[0];
                st->stack[ebp].pos[1] = frame.pos[1];
                st->stack[ebp].pos[2] = frame.pos[2];
                st->stack[ebp].shift = frame.shift;
                if (ebp < 0x44C)
                    ebp++;
                i++;
            }
            /* the opcode-5 callback path scales the pre-rotation
             * local vector instead of the frame position */
            {
                int32_t diff = frame.shift - root_shift;
                int32_t scaled[3];
                int k;
                for (k = 0; k < 3; k++) {
                    if (diff < 0)
                        scaled[k] = (int32_t)((uint32_t)local[k] << (abs32(diff) & 31));
                    else if (diff > 0)
                        scaled[k] = local[k] >> (diff & 31);
                    else
                        scaled[k] = local[k];
                }
                ow_mat3_mul_vec(st->matrix_stack +
                                    (size_t)frame.state * 12,
                                scaled, world_pos);
                if (id != 0 && callback != NULL)
                    callback(id, node, world_pos, group_ctx);
            }
            continue;
        }
        case 9: { /* switch */
            int32_t i = 0;
            id = node_id(node);
            for (;;) {
                *st->depth = ebp;
                if (i >= node[6])
                    break;
                st->stack[ebp].node =
                    (const uint8_t *)(uintptr_t)rd32(node + 0x10 + (size_t)i * 4);
                st->stack[ebp].state = frame.state;
                st->stack[ebp].pos[0] = frame.pos[0];
                st->stack[ebp].pos[1] = frame.pos[1];
                st->stack[ebp].pos[2] = frame.pos[2];
                st->stack[ebp].shift = frame.shift;
                if (ebp < 0x44C)
                    ebp++;
                i++;
            }
            break;
        }
        case 11: { /* zone pair */
            id = node_id(node);
            st->stack[ebp].node =
                (const uint8_t *)(uintptr_t)rd32(node + 8);
            st->stack[ebp].state = frame.state;
            st->stack[ebp].pos[0] = frame.pos[0];
            st->stack[ebp].pos[1] = frame.pos[1];
            st->stack[ebp].pos[2] = frame.pos[2];
            st->stack[ebp].shift = frame.shift;
            if (ebp < 0x44C)
                ebp++;
            st->stack[ebp].node =
                (const uint8_t *)(uintptr_t)rd32(node + 0xC);
            st->stack[ebp].state = frame.state;
            st->stack[ebp].pos[0] = frame.pos[0];
            st->stack[ebp].pos[1] = frame.pos[1];
            st->stack[ebp].pos[2] = frame.pos[2];
            *st->depth = ebp;
            st->stack[ebp].shift = frame.shift;
            if (ebp < 0x44C) {
                ebp++;
                *st->depth = ebp;
            }
            break;
        }
        case 12: { /* rescale */
            int32_t i = 0;
            int32_t new_shift;
            int32_t diff;
            uint16_t w;
            memcpy(&w, node + 4, 2);
            new_shift = w;
            diff = frame.shift - new_shift;
            if (diff < 0) {
                frame.pos[0] = (int32_t)((uint32_t)frame.pos[0] << (abs32(diff) & 31));
                frame.pos[1] = (int32_t)((uint32_t)frame.pos[1] << (abs32(diff) & 31));
                frame.pos[2] = (int32_t)((uint32_t)frame.pos[2] << (abs32(diff) & 31));
            } else if (diff > 0) {
                frame.pos[0] >>= diff & 31;
                frame.pos[1] >>= diff & 31;
                frame.pos[2] >>= diff & 31;
            }
            ebp = *st->depth;
            for (;;) {
                uint16_t count;
                *st->depth = ebp;
                memcpy(&count, node + 6, 2);
                if (i >= count)
                    break;
                st->stack[ebp].node =
                    (const uint8_t *)(uintptr_t)rd32(node + 8 + (size_t)i * 4);
                st->stack[ebp].state = frame.state;
                st->stack[ebp].pos[0] = frame.pos[0];
                st->stack[ebp].pos[1] = frame.pos[1];
                st->stack[ebp].pos[2] = frame.pos[2];
                st->stack[ebp].shift = new_shift;
                if (ebp < 0x44C)
                    ebp++;
                i++;
            }
            id = 0;
            break;
        }
        case 8:
        case 13:
            id = node_id(node);
            break;
        default: /* 6, 7, 10 and everything above 13: leaf, no id */
            id = 0;
            break;
        }

        if (id == 0)
            continue;
        {
            int32_t diff = frame.shift - root_shift;
            int32_t scaled[3], world_pos[3];
            int k;
            for (k = 0; k < 3; k++) {
                if (diff < 0)
                    scaled[k] = (int32_t)((uint32_t)frame.pos[k] << (abs32(diff) & 31));
                else if (diff > 0)
                    scaled[k] = frame.pos[k] >> (diff & 31);
                else
                    scaled[k] = frame.pos[k];
            }
            ow_mat3_mul_vec(st->matrix_stack + (size_t)frame.state * 12,
                            scaled, world_pos);
            if (callback != NULL)
                callback(id, node, world_pos, group_ctx);
        }
    }
}

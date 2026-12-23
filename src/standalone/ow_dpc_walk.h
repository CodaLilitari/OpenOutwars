#ifndef OW_DPC_WALK_H
#define OW_DPC_WALK_H

/* OpenOutwars: the level-setup hierarchy walk over a raw .dpc image.
 *
 * Offset-based C11 port of hierarchy_walk_named (0x4DFCE4, transcribed in
 * src/hook/walk.c) and of the per-root loop of environment_dpc_setup
 * (0x4209A0, src/hook/model.c). The callback receives every node with a
 * nonzero special id (u16 at +2) in the original's order, with the world
 * position the original computes: the frame position rescaled by the
 * frame-vs-root shift difference, then multiplied by the frame's matrix.
 *
 * What the port keeps from the original:
 *   - the explicit stack: children are pushed in order and processed
 *     last-first; pushes stop advancing at index 0x44C but still write it;
 *   - the matrix stack: entry 0 is the 4095-diagonal "identity" at
 *     0x52D224, an opcode-5 node stores parent x transpose(own) at its own
 *     stack index, and every child of that node takes its own push index as
 *     its matrix index. The matrix stack is one buffer for the whole level
 *     walk, as the original's 0x12D6C7C buffer is;
 *   - the start position: the first three dwords of 0x12D6C80, which no code
 *     writes (only hierarchy_walk_named reads them), so (0, 0, 0).
 *
 * What it leaves out: the side effects of opcode 3 (animation flag at +0xD,
 * pointer registration), which do not change the callback order or positions.
 * That of opcode 0 is ow_dpc_walk_numbers. Pointers are converted to offsets with the
 * header base (align4 of ptr - base, as model.c does); a pointer outside the
 * image skips that child instead of reading out of bounds.
 *
 * Zero OS dependencies, strict C11, 64-bit and WASM32 safe. */

#include "standalone/ow_formats.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_DPC_WALK_NO_GROUP 0xFFFFFFFFu

/* id: the node's special id; node_off: offset of the node in scene->raw_data;
 * world_pos: as the original passes it; group_off: the last opcode-1 node
 * seen in this root's walk (OW_DPC_WALK_NO_GROUP before the first). The
 * callback may change bytes of the image other than the walk's own links. */
typedef void (*ow_dpc_walk_fn)(void *user, int32_t id, uint32_t node_off,
                               const int32_t world_pos[3], uint32_t group_off);

typedef struct ow_dpc_walker ow_dpc_walker;

/* The walker holds the frame and matrix stacks (about 70 KB). */
ow_dpc_walker *ow_dpc_walker_create(void);
void           ow_dpc_walker_destroy(ow_dpc_walker *w);

/* hierarchy_walk_named (0x4DFCE4) for one root. */
void ow_dpc_walk_named(ow_dpc_walker *w, const ow_dpc_scene *scene,
                       uint32_t root_off, int32_t root_shift,
                       ow_dpc_walk_fn fn, void *user);

/* environment_dpc_setup's walk (0x4209A0): every root of the header list
 * (+0x14), in order, with the header shift (+0x10). Returns the number of
 * roots walked, or -1 when the image has no usable root list. */
int ow_dpc_walk_level(const ow_dpc_scene *scene, ow_dpc_walk_fn fn, void *user);

/* 0x4E59C8, for every mesh that the same walk comes to: each of its polygons
 * gets the next of eight numbers, and a mesh in more than one place gets the
 * last ones. When something breaks (0x4E427C), they say which piece a polygon
 * goes with. raw is where they are written, the scene's own bytes or a copy.
 * Returns the number after the last, with which the next file goes on. */
uint32_t ow_dpc_walk_numbers(const ow_dpc_scene *scene, uint8_t *raw, uint32_t next);

/* The node of a suit's or a unit's model that its visuals hang from becomes
 * the model's root: of the groups (opcode 1) with the id of the file's root the
 * one that the walk comes to last (0x420C29, selector_bind_by_id 0x442B00).
 * That is the root itself but for turret2.dpc, the turrets of ANUB03. There it
 * is a group with the picture alone, so nothing in that turret is solid. */
void ow_dpc_walk_actor_root(ow_dpc_scene *model);

/* Offset of the node a stored pointer refers to (align4 of ptr - base, as the
 * original's fixup does), when need bytes from it lie inside the image. */
int ow_dpc_walk_ptr(const ow_dpc_scene *scene, uint32_t ptr, uint32_t need,
                    uint32_t *out_off);

#ifdef __cplusplus
}
#endif

#endif /* OW_DPC_WALK_H */

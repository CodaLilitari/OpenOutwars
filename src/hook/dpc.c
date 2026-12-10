/* dpc_fixup (0x4DD470) and mesh_relocate_textures (0x4DD9C0),
 * transcribed from the GOG exe (.dpc layout in tools/dpc_tool.py).
 *
 * The fixup walks the hierarchy from one root over an explicit
 * queue (the game's at 0x12B2840), relocating every pointer field
 * with load_base + ((p - file_base) >> 2 << 2) - the arithmetic
 * shift pair, so sub-word alignment is dropped exactly as the
 * original drops it. Nodes carry a visited mark in byte +1
 * (0xFE); already-marked nodes are skipped wholesale. Children are
 * written over the slot being processed and counted up from it,
 * so processing is depth-first, last child first. Pointer values
 * are the game's 32-bit addresses throughout: the core converts
 * through uintptr_t, which is the identity on the 32-bit hook
 * build (the standalone will need a base-relative variant).
 *
 * Per-opcode arms follow the jump table at 0x4DD430. Meshes also
 * get their texture words bumped by the file's first texture slot
 * (mesh_relocate_textures) when the slot word is nonzero. */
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

static uint8_t *at32(uint32_t addr)
{
    return (uint8_t *)(uintptr_t)addr;
}

static uint32_t reloc(uint32_t p, uint32_t file_base, uint32_t load_base)
{
    return load_base + (uint32_t)(((int32_t)(p - file_base) >> 2) << 2);
}

void ow_mesh_relocate_textures(uint8_t *mesh, uint32_t slot)
{
    uint32_t count = rd32(mesh + 0x10);
    uint8_t *poly = at32(rd32(mesh + 0xC));
    uint32_t i;

    for (i = 0; i < count; i++) {
        uint32_t texcoords = poly[0] & 0x7F;
        if (texcoords != 0) {
            uint32_t off = ((rd32(poly + 0x10) << 1) >> 29) << 2;
            uint8_t *tw_at = poly + 0x18 + off + texcoords * 4;
            uint16_t tw;
            memcpy(&tw, tw_at, 2);
            tw = (uint16_t)((tw & ~0x1FFu) | (((tw & 0x1FFu) + slot) & 0x1FFu));
            memcpy(tw_at, &tw, 2);
        }
        poly += (uint32_t)poly[2] << 2;
    }
}

void ow_dpc_fixup(uint32_t first_node, uint32_t file_base,
                  uint32_t load_base, uint16_t texture_slot,
                  uint32_t *queue)
{
    int32_t ebx = 1;

    queue[0] = first_node;
    for (;;) {
        uint8_t *node;
        uint32_t opcode;

        ebx--;
        node = at32(queue[ebx]);
        if (node != NULL) {
            opcode = node[0];
            if (opcode <= 0xF) {
                switch (opcode) {
                case 0: /* mesh */
                    if (node[1] != 0xFE) {
                        wr32(node + 4, reloc(rd32(node + 4), file_base, load_base));
                        wr32(node + 8, reloc(rd32(node + 8), file_base, load_base));
                        wr32(node + 0xC, reloc(rd32(node + 0xC), file_base, load_base));
                        if (texture_slot != 0)
                            ow_mesh_relocate_textures(node, texture_slot);
                        node[1] = 0xFE;
                    }
                    break;
                case 1: { /* group */
                    int32_t i, count;
                    if (node[1] == 0xFE)
                        break;
                    count = node[0x14];
                    for (i = 0; i < count; i++) {
                        uint32_t child =
                            reloc(rd32(node + 0x18 + (size_t)i * 4),
                                  file_base, load_base);
                        wr32(node + 0x18 + (size_t)i * 4, child);
                        queue[ebx] = child;
                        ebx++;
                    }
                    node[1] = 0xFE;
                    break;
                }
                case 2: { /* LOD records */
                    int32_t i, count;
                    if (node[1] == 0xFE)
                        break;
                    count = (int32_t)rd32(node + 0x10);
                    for (i = 0; i < count; i++) {
                        uint8_t *rec;
                        uint32_t child;
                        wr32(node + 0x14 + (size_t)i * 4,
                             reloc(rd32(node + 0x14 + (size_t)i * 4),
                                   file_base, load_base));
                        rec = at32(rd32(node + 0x14 + (size_t)i * 4));
                        child = reloc(rd32(rec + 8), file_base, load_base);
                        wr32(rec + 8, child);
                        queue[ebx] = child;
                        ebx++;
                    }
                    node[1] = 0xFE;
                    break;
                }
                case 3: { /* animation */
                    int32_t i, count;
                    if (node[1] == 0xFE)
                        break;
                    count = node[0xB];
                    for (i = 0; i < count; i++) {
                        uint32_t child =
                            reloc(rd32(node + 0x20 + (size_t)i * 4),
                                  file_base, load_base);
                        wr32(node + 0x20 + (size_t)i * 4, child);
                        queue[ebx] = child;
                        ebx++;
                    }
                    if (rd32(node + 0x1C) != 0)
                        wr32(node + 0x1C,
                             reloc(rd32(node + 0x1C), file_base, load_base));
                    node[1] = 0xFE;
                    break;
                }
                case 4: { /* translate */
                    int32_t i, count;
                    if (node[1] == 0xFE)
                        break;
                    count = node[0x12];
                    for (i = 0; i < count; i++) {
                        uint32_t child =
                            reloc(rd32(node + 0x14 + (size_t)i * 4),
                                  file_base, load_base);
                        wr32(node + 0x14 + (size_t)i * 4, child);
                        queue[ebx] = child;
                        ebx++;
                    }
                    node[1] = 0xFE;
                    break;
                }
                case 5: { /* rotate */
                    int32_t i, count;
                    if (node[1] == 0xFE)
                        break;
                    count = node[0x36];
                    for (i = 0; i < count; i++) {
                        uint32_t child =
                            reloc(rd32(node + 0x38 + (size_t)i * 4),
                                  file_base, load_base);
                        wr32(node + 0x38 + (size_t)i * 4, child);
                        queue[ebx] = child;
                        ebx++;
                    }
                    node[1] = 0xFE;
                    break;
                }
                case 7:
                case 8:
                    if (node[1] == 0xFE)
                        break;
                    if (rd32(node + 0xC) != 0)
                        wr32(node + 0xC,
                             reloc(rd32(node + 0xC), file_base, load_base));
                    node[1] = 0xFE;
                    break;
                case 9: { /* switch */
                    int32_t i, count;
                    if (node[1] == 0xFE)
                        break;
                    count = node[6];
                    for (i = 0; i < count; i++) {
                        uint32_t child =
                            reloc(rd32(node + 0x10 + (size_t)i * 4),
                                  file_base, load_base);
                        wr32(node + 0x10 + (size_t)i * 4, child);
                        queue[ebx] = child;
                        ebx++;
                    }
                    if (rd32(node + 0xC) != 0)
                        wr32(node + 0xC,
                             reloc(rd32(node + 0xC), file_base, load_base));
                    node[1] = 0xFE;
                    break;
                }
                case 11: { /* zone pair + volumes */
                    int32_t i, count;
                    if (node[1] == 0xFE)
                        break;
                    wr32(node + 8, reloc(rd32(node + 8), file_base, load_base));
                    wr32(node + 0xC, reloc(rd32(node + 0xC), file_base, load_base));
                    count = node[6];
                    for (i = 0; i < count; i++)
                        wr32(node + 0x10 + (size_t)i * 4,
                             reloc(rd32(node + 0x10 + (size_t)i * 4),
                                   file_base, load_base));
                    queue[ebx] = rd32(node + 8);
                    ebx++;
                    queue[ebx] = rd32(node + 0xC);
                    ebx++;
                    node[1] = 0xFE;
                    break;
                }
                case 12: { /* rescale */
                    int32_t i, count;
                    uint16_t w;
                    if (node[1] == 0xFE)
                        break;
                    memcpy(&w, node + 6, 2);
                    count = w;
                    for (i = 0; i < count; i++) {
                        uint32_t child =
                            reloc(rd32(node + 8 + (size_t)i * 4),
                                  file_base, load_base);
                        wr32(node + 8 + (size_t)i * 4, child);
                        queue[ebx] = child;
                        ebx++;
                    }
                    node[1] = 0xFE;
                    break;
                }
                case 13: /* volume */
                    if (node[1] == 0xFE)
                        break;
                    if (rd32(node + 8) != 0)
                        wr32(node + 8,
                             reloc(rd32(node + 8), file_base, load_base));
                    node[1] = 0xFE;
                    break;
                case 15: { /* heightfield */
                    int32_t i, count;
                    if (node[1] == 0xFE)
                        break;
                    wr32(node + 4, reloc(rd32(node + 4), file_base, load_base));
                    count = node[0xA];
                    for (i = 0; i < count; i++) {
                        uint32_t child =
                            reloc(rd32(node + 0xC + (size_t)i * 4),
                                  file_base, load_base);
                        wr32(node + 0xC + (size_t)i * 4, child);
                        queue[ebx] = child;
                        ebx++;
                    }
                    node[1] = 0xFE;
                    break;
                }
                default: /* 6, 10, 14: nothing, not even the mark */
                    break;
                }
            }
        }
        if (ebx <= 0)
            break;
    }
}

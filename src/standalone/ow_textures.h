#ifndef OW_TEXTURES_H
#define OW_TEXTURES_H

/* OpenOutwars: a mission's textures, as the original's software renderer has
 * them.
 *
 *   - 0x4D3BE8 tpc_load                                 ow_textures_add
 *   - 0x4FEE24 convert_palette_alloc, 0x4FE838          tx_lists
 *
 * All files that belong to a mission go into one table (0x12888F8), and the
 * numbers in a model's polygons go on from where its file begins. Each palette
 * is there 32 times: brighter and brighter before the 17th, and in thicker and
 * thicker fog behind it. So a picture needs no other calculation with colours
 * than to take the right list. */

#include "standalone/ow_mesh.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { OW_TEXTURES = 512, OW_TEXTURE_LISTS = 32, OW_TEXTURE_COLOURS = 256 };

typedef struct ow_textures {
    ow_mesh_texture all[OW_TEXTURES];
    const uint8_t *palettes[OW_TEXTURES]; /* original RGB555, including shared palettes */
    uint8_t        flags[OW_TEXTURES];
    ow_tiles_texture pictures[OW_TEXTURES]; /* the same for ow_tiles.h */
    int32_t         count;
    uint16_t       *lists[OW_TEXTURES];     /* of those that have a palette of their own */
    uint32_t        fog_colour;             /* 0x52D2AC */
    float           thick[3];               /* 0x52D41C: how fast it takes red, green and blue away */
} ow_textures;

/* Nothing in it, and the mission's fog */
void    ow_textures_begin(ow_textures *t, uint32_t fog_colour, const float thick[3]);
void    ow_textures_free(ow_textures *t);

/* The textures of a file (.tpc), whose dots stay where they are. Returns the
 * number of the first one, or -1 when it is no such file, does not fit or
 * there is no memory. */
int32_t ow_textures_add(ow_textures *t, const uint8_t *file, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* OW_TEXTURES_H */

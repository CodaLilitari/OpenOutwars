#ifndef OW_2D_LAYER_H
#define OW_2D_LAYER_H

#include "renderer/ow_renderer.h"
#include "renderer/ow_tex_cache.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_2D_MAX_PACKET_VERTS   64u
#define OW_2D_MAX_PACKET_INDICES 192u

typedef struct ow_decoded_packet {
    ow_gpu_vertex verts[OW_2D_MAX_PACKET_VERTS];
    uint32_t      indices[OW_2D_MAX_PACKET_INDICES];
    uint32_t      vcount;
    uint32_t      icount;
    ow_draw_state state;
} ow_decoded_packet;

/* Decode an outwars.exe Direct3D/2D packet (0x4F15B4 kinds:
 * 0x80 TL fan, 0x20/0x28 flat tri/quad, 0x24/0x2C tex tri/quad,
 * 0x74/0x7C tex rect, 0x40/0xC0 line strip) into unified triangles/lines.
 * Returns 1 if drawable, 0 if unknown/ignored, -1 on invalid input. */
int ow_2d_decode_d3d_packet(const uint8_t *packet, uint32_t packet_bytes,
                            const ow_tex_cache *tex_cache,
                            int half_texel_inset_enabled,
                            ow_decoded_packet *out_pkt);

/* Convert a locked 16-bit RGB565 CPU backbuffer surface (HUD/menu) to RGBA8888. */
void ow_2d_convert_rgb565_to_rgba(const uint16_t *src, int32_t width, int32_t height,
                                  int32_t pitch_bytes, int32_t transparent_zero,
                                  uint8_t *dst_rgba);

/* Convert an RGB24 frame (e.g. decoded AVI movie) to RGBA8888. */
void ow_2d_convert_rgb24_to_rgba(const uint8_t *src_rgb24, int32_t width, int32_t height,
                                 uint8_t *dst_rgba);

/* Blit ASCII string using Outwars's 2048-byte vga8x8.fnt bitmap font into RGBA buffer. */
void ow_2d_draw_vga8x8_text(uint8_t *dst_rgba, int32_t dst_w, int32_t dst_h,
                            const uint8_t font_2048[2048],
                            int32_t x, int32_t y, const char *text,
                            const uint8_t rgba_color[4]);

#ifdef __cplusplus
}
#endif

#endif /* OW_2D_LAYER_H */

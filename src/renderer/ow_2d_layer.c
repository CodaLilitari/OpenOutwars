#include "renderer/ow_2d_layer.h"

#include <string.h>

static uint16_t rd_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static int16_t rd_le16s(const uint8_t *p)
{
    return (int16_t)rd_le16(p);
}

static uint32_t rd_le32(const uint8_t *p)
{
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static float rd_f32(const uint8_t *p)
{
    uint32_t bits = rd_le32(p);
    float f = 0.0f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}

static void unpack_argb_to_rgba(uint32_t argb, uint8_t out[4])
{
    out[0] = (uint8_t)((argb >> 16) & 0xFFu);
    out[1] = (uint8_t)((argb >> 8) & 0xFFu);
    out[2] = (uint8_t)(argb & 0xFFu);
    out[3] = (uint8_t)((argb >> 24) & 0xFFu);
}

int ow_2d_decode_d3d_packet(const uint8_t *packet, uint32_t packet_bytes,
                            const ow_tex_cache *tex_cache,
                            int half_texel_inset_enabled,
                            ow_decoded_packet *out_pkt)
{
    uint32_t kind;
    uint32_t flag_semi;
    uint32_t tex_at = 0u;
    int32_t  tex_slot = -1;
    const ow_tex_slot_info *tinfo = NULL;
    float tex_w = 256.0f;
    float tex_h = 256.0f;
    uint32_t i;

    if (packet == NULL || packet_bytes < 8u || out_pkt == NULL) {
        return -1;
    }

    memset(out_pkt, 0, sizeof(*out_pkt));
    kind      = (uint32_t)(packet[7] & 0xFDu);
    flag_semi = (uint32_t)(packet[7] & 0x02u);

    switch (kind) {
    case 0x80u: tex_at = 8u;    break;
    case 0x20u: break;
    case 0x28u: break;
    case 0x24u: tex_at = 0x20u; break;
    case 0x2Cu: tex_at = 0x28u; break;
    case 0x74u: tex_at = 0x10u; break;
    case 0x7Cu: tex_at = 0x14u; break;
    case 0x40u: break;
    case 0xC0u: break;
    default: return 0;
    }

    if (tex_at != 0u && (kind != 0x80u || (packet[4] & 1u) != 0u)) {
        if (tex_at + 4u > packet_bytes) {
            return -1;
        }
        tex_slot = (int32_t)(rd_le32(packet + tex_at) & 0xFFFu);
        if (tex_cache != NULL && tex_slot >= 0 && (uint32_t)tex_slot < OW_RENDERER_MAX_TEXTURES) {
            tinfo = ow_tex_cache_get_slot(tex_cache, (uint32_t)tex_slot);
            if (tinfo != NULL && tinfo->occupied && tinfo->orig_width > 0u && tinfo->orig_height > 0u) {
                tex_w = (float)tinfo->orig_width;
                tex_h = (float)tinfo->orig_height;
            }
        }
    }

    out_pkt->state.texture_slot    = tex_slot;
    out_pkt->state.is_screen_space = 1u;
    out_pkt->state.wrap_uv         = 1u;
    out_pkt->state.depth_test      = (kind == 0x80u) ? 1u : 0u;
    out_pkt->state.depth_write     = (kind == 0x80u && !flag_semi) ? 1u : 0u;
    out_pkt->state.fog_enabled     = (kind == 0x80u && (packet[4] & 0x40u) == 0u) ? 1u : 0u;

    if (flag_semi != 0u) {
        out_pkt->state.blend_mode = (kind == 0x80u && packet_bytes >= 16u)
                                  ? rd_le32(packet + 12u)
                                  : (uint32_t)OW_BLEND_SEMI_TRANS;
    } else if (tinfo != NULL && tinfo->occupied && tinfo->see_through != 0u) {
        out_pkt->state.blend_mode = (uint32_t)OW_BLEND_ALPHA_KEY;
    } else {
        out_pkt->state.blend_mode = (uint32_t)OW_BLEND_OPAQUE;
    }

    /* Kind 0x80: inline D3DTLVERTEX fan at packet + 0x14, stride 32 bytes. */
    if (kind == 0x80u) {
        uint32_t count = packet[6];
        if (count < 3u || count > OW_2D_MAX_PACKET_VERTS ||
            0x14u + count * 32u > packet_bytes) {
            return -1;
        }
        out_pkt->state.primitive = OW_PRIM_TRIANGLES;
        out_pkt->vcount = count;
        for (i = 0; i < count; i++) {
            const uint8_t *vp = packet + 0x14u + i * 32u;
            ow_gpu_vertex *v = &out_pkt->verts[i];
            uint32_t diffuse  = rd_le32(vp + 16u);
            uint32_t specular = rd_le32(vp + 20u);
            v->x = rd_f32(vp + 0u);
            v->y = rd_f32(vp + 4u);
            v->z = rd_f32(vp + 8u);
            v->w = rd_f32(vp + 12u);
            v->u = rd_f32(vp + 24u);
            v->v = rd_f32(vp + 28u);
            unpack_argb_to_rgba(diffuse, v->rgba);
            /* Specular alpha byte encodes D3D fog factor (255=clear, 0=full fog). */
            v->view_dist = (float)(255u - ((specular >> 24) & 0xFFu)) / 255.0f;
        }
        for (i = 1u; i + 1u < count; i++) {
            out_pkt->indices[out_pkt->icount++] = 0u;
            out_pkt->indices[out_pkt->icount++] = i;
            out_pkt->indices[out_pkt->icount++] = i + 1u;
        }
        return 1;
    }

    /* 2D primitives: color from packet[4..6] RGB, alpha 0xFF opaque or 0x80 semi. */
    {
        uint8_t rgba[4];
        rgba[0] = packet[4];
        rgba[1] = packet[5];
        rgba[2] = packet[6];
        rgba[3] = flag_semi ? 0x80u : 0xFFu;

        if (kind == 0x40u || kind == 0xC0u) {
            if (packet_bytes < 16u) {
                return -1;
            }
            out_pkt->state.texture_slot = -1;
            out_pkt->state.primitive = OW_PRIM_LINES;
            out_pkt->vcount = 2u;
            for (i = 0; i < 2u; i++) {
                ow_gpu_vertex *v = &out_pkt->verts[i];
                v->x = (float)rd_le16s(packet + 8u + i * 4u);
                v->y = (float)rd_le16s(packet + 10u + i * 4u);
                v->z = 0.1f;
                v->w = 10.0f;
                memcpy(v->rgba, rgba, 4u);
            }
            out_pkt->indices[0] = 0u;
            out_pkt->indices[1] = 1u;
            out_pkt->icount = 2u;
            return 1;
        }

        out_pkt->state.primitive = OW_PRIM_TRIANGLES;

        if (kind == 0x20u || kind == 0x28u) {
            uint32_t count = (kind == 0x20u) ? 3u : 4u;
            static const uint32_t quad_order[4] = { 0u, 1u, 3u, 2u };
            if (8u + count * 4u > packet_bytes) {
                return -1;
            }
            out_pkt->vcount = count;
            for (i = 0; i < count; i++) {
                uint32_t src_i = (count == 4u) ? quad_order[i] : i;
                ow_gpu_vertex *v = &out_pkt->verts[i];
                v->x = (float)rd_le16s(packet + 8u + src_i * 4u);
                v->y = (float)rd_le16s(packet + 10u + src_i * 4u);
                v->z = 0.1f;
                v->w = 10.0f;
                memcpy(v->rgba, rgba, 4u);
            }
        } else if (kind == 0x24u || kind == 0x2Cu) {
            /* Textured tri/quad read vertices sequentially (only flat quad 0x28
             * applies the 0,1,3,2 bowtie swap; see src/hook/render.c:4361). */
            uint32_t count = (kind == 0x24u) ? 3u : 4u;
            if (8u + count * 8u > packet_bytes) {
                return -1;
            }
            out_pkt->vcount = count;
            for (i = 0; i < count; i++) {
                const uint8_t *rec = packet + 8u + i * 8u;
                ow_gpu_vertex *v = &out_pkt->verts[i];
                v->x = (float)rd_le16s(rec + 0u);
                v->y = (float)rd_le16s(rec + 2u);
                v->z = 0.1f;
                v->w = 10.0f;
                v->u = (float)rec[4] / tex_w;
                v->v = (float)rec[5] / tex_h;
                memcpy(v->rgba, rgba, 4u);
            }
        } else if (kind == 0x74u || kind == 0x7Cu) {
            float x0, y0, ext_w, ext_h;
            float u0, v0, u1, v1;
            int apply_inset = half_texel_inset_enabled &&
                              (tinfo == NULL || !tinfo->occupied || tinfo->flag_80 == 0u);
            float scale_u = apply_inset ? (((tex_w - 1.0f) / tex_w) / tex_w) : (1.0f / tex_w);
            float scale_v = apply_inset ? (((tex_h - 1.0f) / tex_h) / tex_h) : (1.0f / tex_h);
            float bias_u  = apply_inset ? (0.5f / tex_w) : 0.0f;
            float bias_v  = apply_inset ? (0.5f / tex_h) : 0.0f;

            if ((kind == 0x74u && packet_bytes < 20u) ||
                (kind == 0x7Cu && packet_bytes < 24u)) {
                return -1;
            }
            x0    = (float)rd_le16s(packet + 8u);
            y0    = (float)rd_le16s(packet + 10u);
            ext_w = (float)rd_le16(packet + 12u);
            ext_h = (float)rd_le16(packet + 14u);
            if (kind == 0x74u) {
                u0 = bias_u;
                v0 = bias_v;
                u1 = ext_w * scale_u + bias_u;
                v1 = ext_h * scale_v + bias_v;
            } else {
                u0 = (float)packet[16] * scale_u + bias_u;
                v0 = (float)packet[17] * scale_v + bias_v;
                u1 = (float)packet[18] * scale_u + bias_u;
                v1 = (float)packet[19] * scale_v + bias_v;
            }
            out_pkt->vcount = 4u;
            out_pkt->verts[0].x = x0;         out_pkt->verts[0].y = y0;
            out_pkt->verts[0].u = u0;         out_pkt->verts[0].v = v0;
            out_pkt->verts[1].x = x0 + ext_w; out_pkt->verts[1].y = y0;
            out_pkt->verts[1].u = u1;         out_pkt->verts[1].v = v0;
            out_pkt->verts[2].x = x0 + ext_w; out_pkt->verts[2].y = y0 + ext_h;
            out_pkt->verts[2].u = u1;         out_pkt->verts[2].v = v1;
            out_pkt->verts[3].x = x0;         out_pkt->verts[3].y = y0 + ext_h;
            out_pkt->verts[3].u = u0;         out_pkt->verts[3].v = v1;
            for (i = 0; i < 4u; i++) {
                out_pkt->verts[i].z = 0.1f;
                out_pkt->verts[i].w = 10.0f;
                memcpy(out_pkt->verts[i].rgba, rgba, 4u);
            }
        }

        for (i = 1u; i + 1u < out_pkt->vcount; i++) {
            out_pkt->indices[out_pkt->icount++] = 0u;
            out_pkt->indices[out_pkt->icount++] = i;
            out_pkt->indices[out_pkt->icount++] = i + 1u;
        }
        return 1;
    }
}

void ow_2d_convert_rgb565_to_rgba(const uint16_t *src, int32_t width, int32_t height,
                                  int32_t pitch_bytes, int32_t transparent_zero,
                                  uint8_t *dst_rgba)
{
    int32_t y;
    int32_t x;
    const uint8_t *src_bytes = (const uint8_t *)src;

    if (src == NULL || dst_rgba == NULL || width <= 0 || height <= 0) {
        return;
    }
    if (pitch_bytes <= 0) {
        pitch_bytes = width * 2;
    }
    for (y = 0; y < height; y++) {
        const uint16_t *row = (const uint16_t *)(const void *)(src_bytes + (size_t)y * (size_t)pitch_bytes);
        uint8_t *out_row = dst_rgba + (size_t)y * (size_t)width * 4u;
        for (x = 0; x < width; x++) {
            uint16_t p = row[x];
            uint32_t r5 = (uint32_t)((p >> 11) & 31u);
            uint32_t g6 = (uint32_t)((p >> 5) & 63u);
            uint32_t b5 = (uint32_t)(p & 31u);
            out_row[x * 4 + 0] = (uint8_t)((r5 * 255u) / 31u);
            out_row[x * 4 + 1] = (uint8_t)((g6 * 255u) / 63u);
            out_row[x * 4 + 2] = (uint8_t)((b5 * 255u) / 31u);
            out_row[x * 4 + 3] = (transparent_zero != 0 && p == 0u) ? 0u : 255u;
        }
    }
}

void ow_2d_convert_rgb24_to_rgba(const uint8_t *src_rgb24, int32_t width, int32_t height,
                                 uint8_t *dst_rgba)
{
    size_t count;
    size_t i;

    if (src_rgb24 == NULL || dst_rgba == NULL || width <= 0 || height <= 0) {
        return;
    }
    count = (size_t)width * (size_t)height;
    for (i = 0; i < count; i++) {
        dst_rgba[i * 4u + 0u] = src_rgb24[i * 3u + 0u];
        dst_rgba[i * 4u + 1u] = src_rgb24[i * 3u + 1u];
        dst_rgba[i * 4u + 2u] = src_rgb24[i * 3u + 2u];
        dst_rgba[i * 4u + 3u] = 255u;
    }
}

void ow_2d_draw_vga8x8_text(uint8_t *dst_rgba, int32_t dst_w, int32_t dst_h,
                            const uint8_t font_2048[2048],
                            int32_t x, int32_t y, const char *text,
                            const uint8_t rgba_color[4])
{
    int32_t cx = x;
    if (dst_rgba == NULL || font_2048 == NULL || text == NULL || rgba_color == NULL) {
        return;
    }
    while (*text != '\0') {
        uint8_t ch = (uint8_t)*text++;
        const uint8_t *glyph = font_2048 + (size_t)ch * 8u;
        int32_t gy;
        for (gy = 0; gy < 8; gy++) {
            int32_t py = y + gy;
            uint8_t bits = glyph[gy];
            int32_t gx;
            if (py < 0 || py >= dst_h) {
                continue;
            }
            for (gx = 0; gx < 8; gx++) {
                int32_t px = cx + gx;
                if (px < 0 || px >= dst_w) {
                    continue;
                }
                if ((bits & (0x80u >> gx)) != 0u) {
                    memcpy(dst_rgba + ((size_t)py * (size_t)dst_w + (size_t)px) * 4u,
                           rgba_color, 4u);
                }
            }
        }
        cx += 8;
    }
}

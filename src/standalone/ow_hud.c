/* OpenOutwars Stage 2: Full Tactical In-Game HUD.
 *
 * Renders across GL3, SDL3 GPU, and Emscripten WebGL 2 via ow_renderer:
 *   - Translucent screen-space HUD backing panels (OW_BLEND_SEMI_TRANS)
 *   - Crisp RGB565 tactical graphics & vga8x8.fnt bitmap text (transparent key 0)
 *
 * Elements:
 *   1. Top-right 0x43F878-style heading-up tactical radar/minimap
 *      (team/signature blips, nav objectives, CTF flags, compass N/E/S/W, FOV cone)
 *   2. Bottom 6-slot weapon bar (weapon names, ammo, reload/regen progress)
 *   3. Bottom-left suit badge, HP & Armor bars, Jetpack fuel & Glider airspeed/stall gauge
 *   4. Center reticle & 3D-projected Target Lock Brackets with distance & HP bar
 *   5. Top-left mission header, nav bearing/distance, countdown & radio log
 *   6. MP Scoreboard (Tab) & Chat feed / live input overlay
 */

#include "standalone/ow_shell.h"

#include "standalone/ow_combat.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef OW_PI_F
#define OW_PI_F 3.14159265358979323846f
#endif

struct ow_hud {
    uint8_t   font_8x8[2048];
    int       has_font;
    uint16_t *fb;
    int32_t   fb_w;
    int32_t   fb_h;
};

static const char *const k_hud_suit_short[5] = {
    "INFANTRY", "SCOUT", "COMBAT", "ASSAULT", "DREADNAUT"
};

/* Short OpenOutwars HUD fallback abbreviations (project labels, not retail strings). */
static const char *const k_hud_weap_short[20] = {
    "PULSE", "AUTO", "FRAG", "GUIDE",
    "FLCH", "RCKT", "T-MIN", "P-MIN",
    "MIN-B", "R-MIN", "ECM", "CLUST",
    "A-JMP", "SWARM", "DESIG", "FLARE",
    "FLAME", "PLASM", "NAPAL", "BALL"
};

/* ---------------------------------------------------------------------------
 * Pixel / Shape / Bitmap Font Helpers (RGB565 w/ 0x0000 Transparent Key)
 * --------------------------------------------------------------------------- */

static uint16_t hud_rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    uint16_t c = (uint16_t)(((uint16_t)(r >> 3) << 11u) |
                            ((uint16_t)(g >> 2) << 5u) |
                            ((uint16_t)(b >> 3)));
    return (c == 0u) ? 1u : c;
}

static void hud_put_px(uint16_t *fb, int32_t fw, int32_t fh, int32_t x, int32_t y, uint16_t col)
{
    if (x >= 0 && x < fw && y >= 0 && y < fh) {
        fb[(size_t)y * (size_t)fw + (size_t)x] = col;
    }
}

static void hud_fill_rect(uint16_t *fb, int32_t fw, int32_t fh,
                          int32_t x, int32_t y, int32_t w, int32_t h, uint16_t col)
{
    int32_t x0 = (x < 0) ? 0 : x;
    int32_t y0 = (y < 0) ? 0 : y;
    int32_t x1 = (x + w > fw) ? fw : (x + w);
    int32_t y1 = (y + h > fh) ? fh : (y + h);
    int32_t yy, xx;
    for (yy = y0; yy < y1; yy++) {
        uint16_t *row = fb + (size_t)yy * (size_t)fw;
        for (xx = x0; xx < x1; xx++) {
            row[xx] = col;
        }
    }
}

static void hud_frame(uint16_t *fb, int32_t fw, int32_t fh,
                      int32_t x, int32_t y, int32_t w, int32_t h, uint16_t hi, uint16_t lo)
{
    hud_fill_rect(fb, fw, fh, x, y, w, 1, hi);
    hud_fill_rect(fb, fw, fh, x, y, 1, h, hi);
    hud_fill_rect(fb, fw, fh, x, y + h - 1, w, 1, lo);
    hud_fill_rect(fb, fw, fh, x + w - 1, y, 1, h, lo);
}

static void hud_line(uint16_t *fb, int32_t fw, int32_t fh,
                     int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t col)
{
    int32_t dx = abs(x1 - x0), sx = (x0 < x1) ? 1 : -1;
    int32_t dy = -abs(y1 - y0), sy = (y0 < y1) ? 1 : -1;
    int32_t err = dx + dy;
    int guard = 0;
    while (guard++ < 4096) {
        hud_put_px(fb, fw, fh, x0, y0, col);
        if (x0 == x1 && y0 == y1) break;
        {
            int32_t e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    }
}

static void hud_circle(uint16_t *fb, int32_t fw, int32_t fh,
                       int32_t cx, int32_t cy, int32_t r, uint16_t col)
{
    int32_t x = r, y = 0, err = 1 - r;
    while (x >= y) {
        hud_put_px(fb, fw, fh, cx + x, cy + y, col);
        hud_put_px(fb, fw, fh, cx + y, cy + x, col);
        hud_put_px(fb, fw, fh, cx - y, cy + x, col);
        hud_put_px(fb, fw, fh, cx - x, cy + y, col);
        hud_put_px(fb, fw, fh, cx - x, cy - y, col);
        hud_put_px(fb, fw, fh, cx - y, cy - x, col);
        hud_put_px(fb, fw, fh, cx + y, cy - x, col);
        hud_put_px(fb, fw, fh, cx + x, cy - y, col);
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
}

static void hud_draw_quad_alpha(ow_renderer *ren, float x, float y, float w, float h,
                                const uint8_t rgba[4])
{
    static const uint32_t idx[6] = { 0,1,2, 0,2,3 };
    ow_gpu_vertex v[4];
    ow_draw_state st;
    int i;

    memset(v, 0, sizeof(v));
    v[0].x = x;     v[0].y = y;
    v[1].x = x + w; v[1].y = y;
    v[2].x = x + w; v[2].y = y + h;
    v[3].x = x;     v[3].y = y + h;
    for (i = 0; i < 4; i++) {
        v[i].z = 0.0f;
        v[i].w = 1.0f;
        memcpy(v[i].rgba, rgba, 4u);
    }

    memset(&st, 0, sizeof(st));
    st.texture_slot    = -1;
    st.blend_mode      = OW_BLEND_SEMI_TRANS;
    st.fog_enabled     = 0u;
    st.is_screen_space = 1u;
    st.primitive       = OW_PRIM_TRIANGLES;
    st.depth_test      = 0u;
    st.depth_write     = 0u;
    (void)ow_renderer_draw_primitives(ren, v, 4u, idx, 6u, &st);
}

static void hud_fallback_glyph(unsigned char ch, uint8_t out_rows[8])
{
    static const struct { unsigned char c; uint8_t r[7]; } k_g[] = {
        { ' ', { 0x00,0x00,0x00,0x00,0x00,0x00,0x00 } },
        { '!', { 0x04,0x04,0x04,0x04,0x04,0x00,0x04 } },
        { '%', { 0x19,0x19,0x08,0x04,0x02,0x13,0x13 } },
        { '(', { 0x08,0x04,0x02,0x02,0x02,0x04,0x08 } },
        { ')', { 0x02,0x04,0x08,0x08,0x08,0x04,0x02 } },
        { '+', { 0x00,0x04,0x04,0x1F,0x04,0x04,0x00 } },
        { '-', { 0x00,0x00,0x00,0x1F,0x00,0x00,0x00 } },
        { '.', { 0x00,0x00,0x00,0x00,0x00,0x06,0x06 } },
        { '/', { 0x10,0x10,0x08,0x04,0x02,0x01,0x01 } },
        { '0', { 0x0E,0x11,0x19,0x15,0x13,0x11,0x0E } },
        { '1', { 0x04,0x06,0x04,0x04,0x04,0x04,0x0E } },
        { '2', { 0x0E,0x11,0x10,0x0C,0x02,0x01,0x1F } },
        { '3', { 0x1F,0x08,0x04,0x0C,0x10,0x11,0x0E } },
        { '4', { 0x08,0x0C,0x0A,0x09,0x1F,0x08,0x08 } },
        { '5', { 0x1F,0x01,0x0F,0x10,0x10,0x11,0x0E } },
        { '6', { 0x0C,0x02,0x01,0x0F,0x11,0x11,0x0E } },
        { '7', { 0x1F,0x10,0x08,0x04,0x02,0x02,0x02 } },
        { '8', { 0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E } },
        { '9', { 0x0E,0x11,0x11,0x1E,0x10,0x08,0x06 } },
        { ':', { 0x00,0x06,0x06,0x00,0x06,0x06,0x00 } },
        { 'A', { 0x0E,0x11,0x11,0x1F,0x11,0x11,0x11 } },
        { 'B', { 0x0F,0x11,0x11,0x0F,0x11,0x11,0x0F } },
        { 'C', { 0x0E,0x11,0x01,0x01,0x01,0x11,0x0E } },
        { 'D', { 0x07,0x09,0x11,0x11,0x11,0x09,0x07 } },
        { 'E', { 0x1F,0x01,0x01,0x0F,0x01,0x01,0x1F } },
        { 'F', { 0x1F,0x01,0x01,0x0F,0x01,0x01,0x01 } },
        { 'G', { 0x0E,0x11,0x01,0x1D,0x11,0x11,0x1E } },
        { 'H', { 0x11,0x11,0x11,0x1F,0x11,0x11,0x11 } },
        { 'I', { 0x0E,0x04,0x04,0x04,0x04,0x04,0x0E } },
        { 'J', { 0x1C,0x08,0x08,0x08,0x08,0x09,0x06 } },
        { 'K', { 0x11,0x09,0x05,0x03,0x05,0x09,0x11 } },
        { 'L', { 0x01,0x01,0x01,0x01,0x01,0x01,0x1F } },
        { 'M', { 0x11,0x1B,0x15,0x15,0x11,0x11,0x11 } },
        { 'N', { 0x11,0x13,0x15,0x19,0x11,0x11,0x11 } },
        { 'O', { 0x0E,0x11,0x11,0x11,0x11,0x11,0x0E } },
        { 'P', { 0x0F,0x11,0x11,0x0F,0x01,0x01,0x01 } },
        { 'Q', { 0x0E,0x11,0x11,0x11,0x15,0x09,0x16 } },
        { 'R', { 0x0F,0x11,0x11,0x0F,0x05,0x09,0x11 } },
        { 'S', { 0x1E,0x01,0x01,0x0E,0x10,0x10,0x0F } },
        { 'T', { 0x1F,0x04,0x04,0x04,0x04,0x04,0x04 } },
        { 'U', { 0x11,0x11,0x11,0x11,0x11,0x11,0x0E } },
        { 'V', { 0x11,0x11,0x11,0x11,0x11,0x0A,0x04 } },
        { 'W', { 0x11,0x11,0x11,0x15,0x15,0x1B,0x11 } },
        { 'X', { 0x11,0x11,0x0A,0x04,0x0A,0x11,0x11 } },
        { 'Y', { 0x11,0x11,0x0A,0x04,0x04,0x04,0x04 } },
        { 'Z', { 0x1F,0x10,0x08,0x04,0x02,0x01,0x1F } },
        { '[', { 0x0E,0x02,0x02,0x02,0x02,0x02,0x0E } },
        { ']', { 0x0E,0x08,0x08,0x08,0x08,0x08,0x0E } },
        { '_', { 0x00,0x00,0x00,0x00,0x00,0x00,0x1F } },
        { '|', { 0x04,0x04,0x04,0x04,0x04,0x04,0x04 } }
    };
    unsigned char uc = (unsigned char)toupper(ch);
    size_t i;
    memset(out_rows, 0, 8u);
    for (i = 0u; i < sizeof(k_g) / sizeof(k_g[0]); i++) {
        if (k_g[i].c == uc) {
            memcpy(out_rows, k_g[i].r, 7u);
            return;
        }
    }
}

static void hud_draw_text(const ow_hud *hud, int32_t x, int32_t y,
                          const char *s, uint16_t col, int32_t max_chars)
{
    int32_t cx = x, n = 0;
    if (hud == NULL || hud->fb == NULL || s == NULL || max_chars <= 0) return;
    while (*s != '\0' && n < max_chars) {
        unsigned char ch = (unsigned char)*s++;
        uint8_t fb_glyph[8];
        const uint8_t *g;
        int r, c;
        if (hud->has_font) {
            g = hud->font_8x8 + (size_t)ch * 8u;
        } else {
            hud_fallback_glyph(ch, fb_glyph);
            g = fb_glyph;
        }
        for (r = 0; r < 8; r++) {
            int32_t py = y + r;
            uint8_t bits = g[r];
            if (py < 0 || py >= hud->fb_h || bits == 0u) continue;
            for (c = 0; c < 8; c++) {
                if ((bits & (uint8_t)(1u << c)) != 0u) {
                    int32_t px = cx + c;
                    if (px >= 0 && px < hud->fb_w) {
                        hud->fb[(size_t)py * (size_t)hud->fb_w + (size_t)px] = col;
                    }
                }
            }
        }
        cx += 8;
        n++;
    }
}

/* ---------------------------------------------------------------------------
 * 3D -> 2D Target Projection for Target Lock Brackets
 * --------------------------------------------------------------------------- */

static int hud_project_world(const ow_sim *sim, const float pt[3],
                             int32_t fb_w, int32_t fb_h,
                             int32_t *out_sx, int32_t *out_sy, float *out_dist)
{
    float eye[3], target[3], up[3];
    float fx, fy, fz, flen;
    float rx, ry, rz, rlen;
    float ux, uy, uz;
    float dx, dy, dz, vz, vx, vy;
    float fov_y = 60.0f * OW_PI_F / 180.0f;
    float f = 1.0f / tanf(fov_y * 0.5f);
    float aspect = (fb_w > 0 && fb_h > 0) ? ((float)fb_w / (float)fb_h) : (4.0f / 3.0f);
    float ndc_x, ndc_y;

    ow_sim_get_camera(sim, eye, target, up);
    fx = target[0] - eye[0];
    fy = target[1] - eye[1];
    fz = target[2] - eye[2];
    flen = sqrtf(fx * fx + fy * fy + fz * fz);
    if (flen < 0.001f) return 0;
    fx /= flen; fy /= flen; fz /= flen;

    rx = fy; ry = -fx; rz = 0.0f;
    rlen = sqrtf(rx * rx + ry * ry);
    if (rlen < 0.001f) { rx = 1.0f; ry = 0.0f; } else { rx /= rlen; ry /= rlen; }
    ux = ry * fz - rz * fy;
    uy = rz * fx - rx * fz;
    uz = rx * fy - ry * fx;

    dx = pt[0] - eye[0];
    dy = pt[1] - eye[1];
    dz = pt[2] - eye[2];
    vz = dx * fx + dy * fy + dz * fz;
    if (vz < 48.0f) return 0;

    vx = dx * rx + dy * ry + dz * rz;
    vy = dx * ux + dy * uy + dz * uz;
    ndc_x = (vx / vz) * (f / aspect);
    ndc_y = (vy / vz) * f;
    if (ndc_x < -0.95f || ndc_x > 0.95f || ndc_y < -0.95f || ndc_y > 0.95f) {
        return 0;
    }

    *out_sx   = (int32_t)((ndc_x * 0.5f + 0.5f) * (float)fb_w);
    *out_sy   = (int32_t)((0.5f - ndc_y * 0.5f) * (float)fb_h);
    *out_dist = sqrtf(dx * dx + dy * dy + dz * dz);
    return 1;
}

/* ---------------------------------------------------------------------------
 * Tactical Radar (0x43F878 Heading-Up Scope)
 * --------------------------------------------------------------------------- */

static void hud_render_radar(ow_hud *hud, const ow_sim *sim, ow_renderer *ren)
{
    int32_t r  = (hud->fb_w >= 1000) ? 70 : 52;
    int32_t cx = hud->fb_w - r - 14;
    int32_t cy = r + 14;
    float yaw_d = isfinite(sim->player.yaw_deg) ? fmodf(sim->player.yaw_deg, 360.0f) : 0.0f;
    float yaw_r = yaw_d * (OW_PI_F / 180.0f);
    float cyaw = cosf(yaw_r), syaw = sinf(yaw_r);
    float radar_range = 14000.0f;
    uint8_t bg_rgba[4] = { 6u, 22u, 18u, 178u };
    uint16_t c_ring   = hud_rgb565(36, 120, 88);
    uint16_t c_outer  = hud_rgb565(88, 224, 160);
    uint16_t c_cone   = hud_rgb565(42, 148, 108);
    uint16_t c_self   = hud_rgb565(180, 255, 255);
    uint16_t c_friend = hud_rgb565(64, 248, 112);
    uint16_t c_enemy  = hud_rgb565(255, 68, 56);
    uint16_t c_nav    = hud_rgb565(64, 240, 255);
    uint16_t c_gold   = hud_rgb565(255, 212, 72);
    uint32_t i;

    hud_draw_quad_alpha(ren, (float)(cx - r - 4), (float)(cy - r - 4),
                        (float)(r * 2 + 8), (float)(r * 2 + 22), bg_rgba);
    hud_frame(hud->fb, hud->fb_w, hud->fb_h, cx - r - 4, cy - r - 4, r * 2 + 8, r * 2 + 22, c_outer, c_ring);

    /* Concentric range rings & FOV lines */
    hud_circle(hud->fb, hud->fb_w, hud->fb_h, cx, cy, r, c_outer);
    hud_circle(hud->fb, hud->fb_w, hud->fb_h, cx, cy, (r * 2) / 3, c_ring);
    hud_circle(hud->fb, hud->fb_w, hud->fb_h, cx, cy, r / 3, c_ring);
    hud_line(hud->fb, hud->fb_w, hud->fb_h, cx, cy, cx - r / 2, cy - (r * 86) / 100, c_cone);
    hud_line(hud->fb, hud->fb_w, hud->fb_h, cx, cy, cx + r / 2, cy - (r * 86) / 100, c_cone);

    /* Compass North tick rotated into heading-up frame */
    {
        float nx = -syaw * (float)(r - 6);
        float ny = -cyaw * (float)(r - 6);
        hud_draw_text(hud, cx + (int32_t)nx - 4, cy + (int32_t)ny - 4, "N", hud_rgb565(255, 224, 96), 1);
    }

    /* Nav objective beacons (clamped to radar edge if outside range) */
    for (i = 0u; i < sim->mission.nav_count; i++) {
        const ow_mis_nav_point *np = &sim->mission.nav_points[i];
        float dx, dy, lx, ly, sc;
        int32_t bx, by;
        if ((np->flags & 1u) != 0u) continue;
        dx = (float)((int64_t)np->world_pos[0] - (int64_t)sim->player.pos[0]);
        dy = (float)((int64_t)np->world_pos[1] - (int64_t)sim->player.pos[1]);
        lx = dx * cyaw - dy * syaw;
        ly = dx * syaw + dy * cyaw;
        sc = (float)(r - 5) / radar_range;
        lx *= sc; ly *= sc;
        {
            float len = sqrtf(lx * lx + ly * ly);
            float max_r = (float)(r - 4);
            if (len > max_r) { lx *= max_r / len; ly *= max_r / len; }
        }
        bx = cx + (int32_t)lx;
        by = cy - (int32_t)ly;
        hud_put_px(hud->fb, hud->fb_w, hud->fb_h, bx, by - 2, c_nav);
        hud_put_px(hud->fb, hud->fb_w, hud->fb_h, bx - 2, by, c_nav);
        hud_put_px(hud->fb, hud->fb_w, hud->fb_h, bx + 2, by, c_nav);
        hud_put_px(hud->fb, hud->fb_w, hud->fb_h, bx, by + 2, c_nav);
        hud_put_px(hud->fb, hud->fb_w, hud->fb_h, bx, by, c_nav);
    }

    /* Pickups */
    for (i = 0u; i < sim->pickup_count; i++) {
        const ow_sim_pickup *pk = &sim->pickups[i];
        float dx, dy, lx, ly, sc;
        if (!pk->active) continue;
        dx = (float)((int64_t)pk->pos[0] - (int64_t)sim->player.pos[0]);
        dy = (float)((int64_t)pk->pos[1] - (int64_t)sim->player.pos[1]);
        if (dx * dx + dy * dy > radar_range * radar_range) continue;
        lx = dx * cyaw - dy * syaw;
        ly = dx * syaw + dy * cyaw;
        sc = (float)(r - 5) / radar_range;
        hud_fill_rect(hud->fb, hud->fb_w, hud->fb_h,
                      cx + (int32_t)(lx * sc), cy - (int32_t)(ly * sc), 2, 2, c_gold);
    }

    /* AI Units colored by team & signature */
    for (i = 0u; i < sim->unit_count; i++) {
        const ow_sim_unit *u = &sim->units[i];
        float dx, dy, d2, lx, ly, sc;
        uint16_t col;
        if (!u->active || !u->alive || u->is_player || (int32_t)i == sim->player.unit_index) continue;
        dx = (float)((int64_t)u->pos[0] - (int64_t)sim->player.pos[0]);
        dy = (float)((int64_t)u->pos[1] - (int64_t)sim->player.pos[1]);
        d2 = dx * dx + dy * dy;
        if (d2 > radar_range * radar_range) continue;
        lx = dx * cyaw - dy * syaw;
        ly = dx * syaw + dy * cyaw;
        sc = (float)(r - 5) / radar_range;
        col = (u->side == 0) ? c_friend : ((u->side == 1) ? c_enemy : c_gold);
        hud_fill_rect(hud->fb, hud->fb_w, hud->fb_h,
                      cx + (int32_t)(lx * sc) - 1, cy - (int32_t)(ly * sc) - 1, 3, 3, col);
    }

    /* Remote MP players */
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        const ow_sim_remote_player *rp = &sim->players[i];
        float dx, dy, lx, ly, sc;
        uint16_t col;
        if (!rp->active || !rp->alive || (int32_t)i == sim->local_player_slot) continue;
        if (rp->combat.cloak_ticks > 0 && rp->combat.team != sim->player.combat.team) continue;
        dx = (float)((int64_t)rp->pos[0] - (int64_t)sim->player.pos[0]);
        dy = (float)((int64_t)rp->pos[1] - (int64_t)sim->player.pos[1]);
        if (dx * dx + dy * dy > radar_range * radar_range) continue;
        lx = dx * cyaw - dy * syaw;
        ly = dx * syaw + dy * cyaw;
        sc = (float)(r - 5) / radar_range;
        col = (rp->combat.team == sim->player.combat.team && sim->mp_mode >= OW_MP_MODE_TEAM_WAR)
            ? c_friend : c_enemy;
        hud_fill_rect(hud->fb, hud->fb_w, hud->fb_h,
                      cx + (int32_t)(lx * sc) - 1, cy - (int32_t)(ly * sc) - 1, 3, 3, col);
    }

    /* CTF Flags (blue 0x0AFA / red 0x0AFB) */
    for (i = 0u; i < OW_SIM_MAX_CTF_FLAGS; i++) {
        const ow_flag_state *fl = &sim->ctf_flags[i];
        float dx, dy, lx, ly, sc, len;
        uint16_t fcol;
        if (!fl->active) continue;
        dx = (float)((int64_t)fl->pos[0] - (int64_t)sim->player.pos[0]);
        dy = (float)((int64_t)fl->pos[1] - (int64_t)sim->player.pos[1]);
        lx = dx * cyaw - dy * syaw;
        ly = dx * syaw + dy * cyaw;
        sc = (float)(r - 5) / radar_range;
        lx *= sc; ly *= sc;
        len = sqrtf(lx * lx + ly * ly);
        if (len > (float)(r - 4)) { lx *= (float)(r - 4) / len; ly *= (float)(r - 4) / len; }
        fcol = (fl->team == 0) ? hud_rgb565(64, 152, 255) : hud_rgb565(255, 64, 64);
        hud_fill_rect(hud->fb, hud->fb_w, hud->fb_h,
                      cx + (int32_t)lx - 2, cy - (int32_t)ly - 2, 5, 5, fcol);
    }

    /* Center player chevron */
    hud_fill_rect(hud->fb, hud->fb_w, hud->fb_h, cx - 1, cy - 2, 3, 4, c_self);
    hud_put_px(hud->fb, hud->fb_w, hud->fb_h, cx, cy - 3, c_self);

    /* Signature readout beneath radar */
    {
        char sig_line[32];
        int32_t sig = (sim->player.combat.radar_sig > 0) ? sim->player.combat.radar_sig : 200;
        snprintf(sig_line, sizeof(sig_line), "RADAR SIG:%d", (int)sig);
        hud_draw_text(hud, cx - r + 2, cy + r + 5, sig_line, c_outer, 14);
    }
}

/* ---------------------------------------------------------------------------
 * Public Lifecycle & Main Render Entrypoint
 * --------------------------------------------------------------------------- */

int ow_hud_init(ow_hud **out_hud, const ow_vfs *vfs)
{
    ow_hud *h;
    if (out_hud == NULL) return -1;
    *out_hud = NULL;

    h = (ow_hud *)calloc(1u, sizeof(ow_hud));
    if (h == NULL) return -1;

    if (vfs != NULL) {
        uint8_t *buf = NULL;
        size_t sz = 0u;
        if (ow_vfs_read_all(vfs, "vga8x8.fnt", &buf, &sz) == OW_VFS_OK) {
            if (sz >= sizeof(h->font_8x8)) {
                memcpy(h->font_8x8, buf, sizeof(h->font_8x8));
                h->has_font = 1;
            }
            ow_vfs_free(buf);
        }
    }

    *out_hud = h;
    return 0;
}

void ow_hud_shutdown(ow_hud *hud)
{
    if (hud == NULL) return;
    free(hud->fb);
    free(hud);
}

int ow_hud_render(ow_hud *hud, const ow_sim *sim, const ow_shell *shell,
                  ow_renderer *ren, int fb_w, int fb_h)
{
    uint8_t panel_bg[4] = { 8u, 18u, 22u, 176u };
    uint16_t c_hi   = hud_rgb565(76, 208, 152);
    uint16_t c_lo   = hud_rgb565(24, 62, 54);
    uint16_t c_txt  = hud_rgb565(204, 246, 220);
    uint16_t c_gold = hud_rgb565(255, 220, 92);
    uint16_t c_hp   = hud_rgb565(64, 236, 100);
    uint16_t c_ar   = hud_rgb565(64, 192, 255);
    uint16_t c_jet  = hud_rgb565(255, 168, 48);
    uint16_t c_red  = hud_rgb565(255, 72, 64);
    char line[160];
    int scoreboard_open = 0;
    int chat_open = 0;
    char chat_draft[160];

    if (hud == NULL || sim == NULL || ren == NULL ||
        fb_w <= 0 || fb_h <= 0 || fb_w > 8192 || fb_h > 8192) {
        return 0;
    }

    if (hud->fb == NULL || hud->fb_w != fb_w || hud->fb_h != fb_h) {
        free(hud->fb);
        hud->fb = (uint16_t *)calloc((size_t)fb_w * (size_t)fb_h, sizeof(uint16_t));
        if (hud->fb == NULL) return 0;
        hud->fb_w = fb_w;
        hud->fb_h = fb_h;
    } else {
        memset(hud->fb, 0, (size_t)fb_w * (size_t)fb_h * sizeof(uint16_t));
    }

    chat_draft[0] = '\0';
    if (shell != NULL) {
        char sjson[1024];
        if (ow_shell_serialize_state_json(shell, sjson, sizeof(sjson)) > 0) {
            if (strstr(sjson, "\"scoreboard_open\":true") != NULL) scoreboard_open = 1;
            if (strstr(sjson, "\"chat_open\":true") != NULL) {
                const char *dp = strstr(sjson, "\"chat_draft\":\"");
                chat_open = 1;
                if (dp != NULL) {
                    size_t o = 0u;
                    dp += 14;
                    while (*dp != '\0' && *dp != '"' && o + 1u < sizeof(chat_draft)) {
                        if (*dp == '\\' && dp[1] != '\0') dp++;
                        chat_draft[o++] = *dp++;
                    }
                    chat_draft[o] = '\0';
                }
            }
        }
    }

    /* 1. Top-Left Mission & Active Objective Bar */
    {
        int32_t bw = (fb_w >= 900) ? 430 : (fb_w - 154);
        if (bw < 220) bw = 220;
        hud_draw_quad_alpha(ren, 8.0f, 8.0f, (float)bw, 38.0f, panel_bg);
        hud_frame(hud->fb, fb_w, fb_h, 8, 8, bw, 38, c_hi, c_lo);

        {
            int hdg = 0;
            if (isfinite(sim->player.yaw_deg)) {
                float ym = fmodf(sim->player.yaw_deg, 360.0f);
                if (ym < 0.0f) ym += 360.0f;
                hdg = ((int)ym) % 360;
            }
            snprintf(line, sizeof(line), "%s  T:%lu  HDG:%03d",
                     sim->mission_name[0] ? sim->mission_name : "MISSION",
                     (unsigned long)sim->tick,
                     hdg);
        }
        hud_draw_text(hud, 14, 14, line, c_txt, (bw - 12) / 8);

        /* Nearest visible Nav objective */
        {
            uint32_t i;
            int found_nav = 0;
            for (i = 0u; i < sim->mission.nav_count; i++) {
                const ow_mis_nav_point *np = &sim->mission.nav_points[i];
                if ((np->flags & 1u) != 0u) continue;
                {
                    float dx = (float)((int64_t)np->world_pos[0] - (int64_t)sim->player.pos[0]);
                    float dy = (float)((int64_t)np->world_pos[1] - (int64_t)sim->player.pos[1]);
                    float dist_f = sqrtf(dx * dx + dy * dy) / 32.0f;
                    int dist_m = (isfinite(dist_f) && dist_f >= 0.0f && dist_f < 1e7f)
                               ? (int)dist_f : 0;
                    snprintf(line, sizeof(line), "OBJ: %s (%dm)",
                             np->label[0] ? np->label : "NAV", dist_m);
                    found_nav = 1;
                    break;
                }
            }
            if (!found_nav) {
                if (sim->countdown_active) {
                    long sec = (long)(sim->countdown_remaining_us / 1000000);
                    snprintf(line, sizeof(line), "COUNTDOWN: %02ld:%02ld", sec / 60, sec % 60);
                } else {
                    snprintf(line, sizeof(line), "POS (%d,%d,%d)",
                             (int)sim->player.pos[0], (int)sim->player.pos[1], (int)sim->player.pos[2]);
                }
            }
            hud_draw_text(hud, 14, 29, line, c_gold, (bw - 12) / 8);
        }
    }

    /* 2. Top-Right 0x43F878 Tactical Radar */
    hud_render_radar(hud, sim, ren);

    /* 3. Bottom-Left Vitality, Suit, Jetpack & Glider Panel */
    {
        int32_t px = 8, py = fb_h - 86, pw = 216, ph = 78;
        int32_t suit = sim->player.combat.suit_class;
        int32_t hp_w, ar_w, jp_w;
        int32_t max_fuel = 1000;
        const ow_suit_spec *ss = ow_suit_get(suit);

        if (suit < 0 || suit > 4) suit = 1;
        if (ss != NULL && ss->max_fuel > 0) max_fuel = ss->max_fuel;
        if (sim->player.jet_fuel > max_fuel) max_fuel = sim->player.jet_fuel;

        hp_w = (sim->player.max_hp > 0) ? (sim->player.hp * 116 / sim->player.max_hp) : 0;
        ar_w = (sim->player.max_armor > 0) ? (sim->player.armor * 116 / sim->player.max_armor) : 0;
        jp_w = (max_fuel > 0) ? (sim->player.jet_fuel * 116 / max_fuel) : 0;
        if (hp_w < 0) hp_w = 0;
        if (hp_w > 116) hp_w = 116;
        if (ar_w < 0) ar_w = 0;
        if (ar_w > 116) ar_w = 116;
        if (jp_w < 0) jp_w = 0;
        if (jp_w > 116) jp_w = 116;

        hud_draw_quad_alpha(ren, (float)px, (float)py, (float)pw, (float)ph, panel_bg);
        hud_frame(hud->fb, fb_w, fb_h, px, py, pw, ph, c_hi, c_lo);

        snprintf(line, sizeof(line), "SUIT: %s", k_hud_suit_short[suit]);
        hud_draw_text(hud, px + 8, py + 6, line, c_gold, 24);

        /* HP bar */
        hud_draw_text(hud, px + 8, py + 20, "HP", c_hp, 2);
        hud_frame(hud->fb, fb_w, fb_h, px + 34, py + 19, 120, 10, c_lo, c_hi);
        hud_fill_rect(hud->fb, fb_w, fb_h, px + 36, py + 21, hp_w, 6,
                      (hp_w < 32) ? c_red : ((hp_w < 64) ? c_gold : c_hp));
        snprintf(line, sizeof(line), "%3d", (int)sim->player.hp);
        hud_draw_text(hud, px + 160, py + 20, line, c_txt, 5);

        /* Armor bar */
        hud_draw_text(hud, px + 8, py + 34, "AR", c_ar, 2);
        hud_frame(hud->fb, fb_w, fb_h, px + 34, py + 33, 120, 10, c_lo, c_hi);
        hud_fill_rect(hud->fb, fb_w, fb_h, px + 36, py + 35, ar_w, 6, c_ar);
        snprintf(line, sizeof(line), "%3d", (int)sim->player.armor);
        hud_draw_text(hud, px + 160, py + 34, line, c_txt, 5);

        /* Jetpack fuel */
        hud_draw_text(hud, px + 8, py + 48, "JP", c_jet, 2);
        hud_frame(hud->fb, fb_w, fb_h, px + 34, py + 47, 120, 10, c_lo, c_hi);
        if (!sim->player.jets_enabled || (sim->active_effects & OW_EFF_JETS_DISABLED)) {
            hud_draw_text(hud, px + 40, py + 48, "OFFLINE", c_red, 8);
        } else {
            hud_fill_rect(hud->fb, fb_w, fb_h, px + 36, py + 49, jp_w, 6, c_jet);
        }
        snprintf(line, sizeof(line), "%3d", (int)sim->player.jet_fuel);
        hud_draw_text(hud, px + 160, py + 48, line, c_txt, 5);

        /* Glider airspeed & stall warning / powerups */
        if (sim->player.combat.glider_active) {
            float gspd = isfinite(sim->player.combat.glider_speed) ? sim->player.combat.glider_speed : 0.0f;
            int32_t spd;
            int32_t gw;
            if (gspd < 0.0f) gspd = 0.0f;
            if (gspd > 1e6f) gspd = 1e6f;
            spd = (int32_t)gspd;
            gw = (spd * 96) / OW_COMBAT_GLIDER_MAX_SPEED;
            if (gw < 0) gw = 0;
            if (gw > 96) gw = 96;
            hud_draw_text(hud, px + 8, py + 62,
                          sim->player.combat.glider_stalled ? "STALL!" : "GLIDE",
                          sim->player.combat.glider_stalled ? c_red : c_ar, 6);
            hud_frame(hud->fb, fb_w, fb_h, px + 62, py + 61, 100, 10, c_lo, c_hi);
            hud_fill_rect(hud->fb, fb_w, fb_h, px + 64, py + 63, gw, 6,
                          sim->player.combat.glider_stalled ? c_red : c_ar);
        } else if (sim->player.combat.cloak_ticks > 0 || sim->player.cloak_ms > 0) {
            hud_draw_text(hud, px + 8, py + 62, "CLOAK ACTIVE", hud_rgb565(208, 128, 255), 20);
        } else if (sim->player.combat.sensor_shield_ticks > 0) {
            hud_draw_text(hud, px + 8, py + 62, "SENSOR SHIELD", c_ar, 20);
        } else if (sim->player.combat.anti_jump_burn_ticks > 0) {
            hud_draw_text(hud, px + 8, py + 62, "JETS DISRUPTED!", c_red, 20);
        } else {
            hud_draw_text(hud, px + 8, py + 62,
                          sim->player.grounded ? "STATUS: GROUNDED" : "STATUS: AIRBORNE",
                          c_txt, 22);
        }
    }

    /* 4. Bottom-Right / Center 6-Slot Weapon Bar */
    {
        int32_t slot_w = (fb_w >= 900) ? 78 : 66;
        int32_t bar_w  = slot_w * (int32_t)OW_SIM_MAX_WEAPON_SLOTS + 12;
        int32_t bx     = fb_w - bar_w - 8;
        int32_t by     = fb_h - 56;
        uint32_t s;

        int use_legacy_slots = 1;
        for (s = 0u; s < OW_SIM_MAX_WEAPON_SLOTS; s++) {
            if (sim->player.combat.weapon_ids[s] != 0 || sim->player.combat.weapon_ammo[s] != 0) {
                use_legacy_slots = 0;
                break;
            }
        }

        if (bx < 230) bx = 230;
        hud_draw_quad_alpha(ren, (float)bx, (float)by, (float)bar_w, 48.0f, panel_bg);
        hud_frame(hud->fb, fb_w, fb_h, bx, by, bar_w, 48, c_hi, c_lo);

        for (s = 0u; s < OW_SIM_MAX_WEAPON_SLOTS; s++) {
            int32_t sx = bx + 6 + (int32_t)s * slot_w;
            int32_t sy = by + 5;
            int active = ((int32_t)s == sim->player.combat.active_weapon_slot);
            int32_t wid = sim->player.combat.weapon_ids[s];
            int32_t ammo = sim->player.combat.weapon_ammo[s];
            int32_t cd   = sim->player.combat.weapon_cd_ticks[s];
            const char *wlabel = NULL;

            if (use_legacy_slots) {
                /* Populate readable legacy defaults only when combat slots are completely uninitialized */
                static const int32_t k_def_ids[6] = { 0, 1, 2, 5, 7, 17 };
                wid  = k_def_ids[s];
                ammo = (s < 4u) ? sim->player.ammo[s] : 0;
            }
            if (wid < 0) {
                wlabel = "---";
            } else {
                const ow_weapon_spec *ws = ow_weapon_get(wid);
                if (ws != NULL && ws->name != NULL) {
                    wlabel = ws->name;
                } else if (wid < 20) {
                    wlabel = k_hud_weap_short[wid];
                } else {
                    wlabel = "---";
                }
            }

            hud_frame(hud->fb, fb_w, fb_h, sx, sy, slot_w - 4, 38,
                      active ? c_gold : c_lo, active ? c_gold : c_hi);
            snprintf(line, sizeof(line), "%u:%s", (unsigned)(s + 1u), wlabel);
            hud_draw_text(hud, sx + 3, sy + 4, line, active ? c_gold : c_txt, (slot_w - 10) / 8);

            if (wid < 0) {
                snprintf(line, sizeof(line), "---");
                hud_draw_text(hud, sx + 3, sy + 18, line, c_lo, (slot_w - 10) / 8);
            } else {
                snprintf(line, sizeof(line), "A:%d", (int)ammo);
                hud_draw_text(hud, sx + 3, sy + 18, line, (ammo > 0) ? c_txt : c_red, (slot_w - 10) / 8);
            }

            /* Cooldown / pulse regen bar */
            {
                int32_t bar_max = slot_w - 10;
                int32_t fill = (cd > 0) ? (bar_max - (cd * bar_max) / 120) : bar_max;
                if (fill < 2) fill = 2;
                if (fill > bar_max) fill = bar_max;
                hud_fill_rect(hud->fb, fb_w, fb_h, sx + 3, sy + 30, fill, 4,
                              (cd > 0) ? c_jet : c_hi);
            }
        }
    }

    /* 5. Center Tactical Crosshair & Projected Target Lock Brackets */
    {
        int32_t cx = fb_w / 2, cy = fb_h / 2;
        uint16_t c_cross = hud_rgb565(96, 255, 136);
        int32_t lock_u = sim->player.combat.locked_target_unit;
        int32_t tx = 0, ty = 0;
        float tdist = 0.0f;
        const ow_sim_unit *tu = NULL;

        hud_fill_rect(hud->fb, fb_w, fb_h, cx - 10, cy, 7, 1, c_cross);
        hud_fill_rect(hud->fb, fb_w, fb_h, cx + 4,  cy, 7, 1, c_cross);
        hud_fill_rect(hud->fb, fb_w, fb_h, cx, cy - 10, 1, 7, c_cross);
        hud_fill_rect(hud->fb, fb_w, fb_h, cx, cy + 4,  1, 7, c_cross);
        hud_put_px(hud->fb, fb_w, fb_h, cx, cy, c_gold);

        if (lock_u >= 0 && (uint32_t)lock_u < sim->unit_count &&
            sim->units[lock_u].active && sim->units[lock_u].alive) {
            tu = &sim->units[lock_u];
        } else {
            /* Auto-highlight closest visible hostile unit near crosshair */
            float best_score = 1e9f;
            uint32_t i;
            for (i = 0u; i < sim->unit_count; i++) {
                const ow_sim_unit *u = &sim->units[i];
                float wp[3];
                int32_t sx, sy;
                float d;
                if (!u->active || !u->alive || u->side != 1) continue;
                wp[0] = (float)u->pos[0]; wp[1] = (float)u->pos[1]; wp[2] = (float)u->pos[2] + 32.0f;
                if (hud_project_world(sim, wp, fb_w, fb_h, &sx, &sy, &d) && d < 12000.0f) {
                    float err = sqrtf((float)((sx - cx) * (sx - cx) + (sy - cy) * (sy - cy)));
                    if (err < 140.0f && err < best_score) {
                        best_score = err;
                        tu = u;
                        tx = sx; ty = sy; tdist = d;
                    }
                }
            }
        }

        if (tu != NULL) {
            float wp[3] = { (float)tu->pos[0], (float)tu->pos[1], (float)tu->pos[2] + 32.0f };
            if (hud_project_world(sim, wp, fb_w, fb_h, &tx, &ty, &tdist)) {
                int32_t br = 18;
                /* Corner lock brackets [ ] */
                hud_fill_rect(hud->fb, fb_w, fb_h, tx - br, ty - br, 7, 2, c_red);
                hud_fill_rect(hud->fb, fb_w, fb_h, tx - br, ty - br, 2, 7, c_red);
                hud_fill_rect(hud->fb, fb_w, fb_h, tx + br - 6, ty - br, 7, 2, c_red);
                hud_fill_rect(hud->fb, fb_w, fb_h, tx + br - 1, ty - br, 2, 7, c_red);
                hud_fill_rect(hud->fb, fb_w, fb_h, tx - br, ty + br - 1, 7, 2, c_red);
                hud_fill_rect(hud->fb, fb_w, fb_h, tx - br, ty + br - 6, 2, 7, c_red);
                hud_fill_rect(hud->fb, fb_w, fb_h, tx + br - 6, ty + br - 1, 7, 2, c_red);
                hud_fill_rect(hud->fb, fb_w, fb_h, tx + br - 1, ty + br - 6, 2, 7, c_red);

                snprintf(line, sizeof(line), "%s %dm", tu->name[0] ? tu->name : "HOSTILE", (int)(tdist / 32.0f));
                hud_draw_text(hud, tx - br, ty - br - 12, line, c_red, 18);
                if (tu->max_hp > 0) {
                    int32_t hw = (tu->hp * (br * 2)) / tu->max_hp;
                    if (hw < 0) hw = 0;
                    if (hw > br * 2) hw = br * 2;
                    hud_fill_rect(hud->fb, fb_w, fb_h, tx - br, ty + br + 4, hw, 3, c_red);
                }
            }
        }
    }

    /* 6. Mission Radio Log & MP Chat Overlay */
    {
        int32_t y_msg = fb_h - 110;
        if (sim->text_log_count > 0u) {
            const char *msg = sim->text_log[sim->text_log_count - 1u];
            hud_draw_quad_alpha(ren, 8.0f, (float)y_msg, (float)(fb_w - 16), 18.0f, panel_bg);
            hud_draw_text(hud, 14, y_msg + 5, msg, c_gold, (fb_w - 28) / 8);
            y_msg -= 22;
        }
        if (shell != NULL) {
            ow_shell_chat_line lines[4];
            uint32_t n = ow_shell_get_chat(shell, lines, 4u);
            uint32_t i;
            for (i = 0u; i < n; i++) {
                int32_t cy = 54 + (int32_t)i * 13;
                snprintf(line, sizeof(line), "%.32s: %.110s", lines[i].sender, lines[i].text);
                hud_draw_text(hud, 12, cy, line, lines[i].is_system ? c_gold : c_txt, 48);
            }
        }
        if (chat_open) {
            hud_draw_quad_alpha(ren, 8.0f, (float)y_msg, 360.0f, 18.0f, panel_bg);
            hud_frame(hud->fb, fb_w, fb_h, 8, y_msg, 360, 18, c_gold, c_hi);
            snprintf(line, sizeof(line), "SAY: %.140s_", chat_draft);
            hud_draw_text(hud, 14, y_msg + 5, line, c_gold, 42);
        }
    }

    /* 7. Mission Complete / Failed Banner */
    if (sim->mission_result == OW_MISSION_VICTORY) {
        int32_t bx = fb_w / 2 - 110;
        hud_draw_quad_alpha(ren, (float)bx, 50.0f, 220.0f, 26.0f, panel_bg);
        hud_frame(hud->fb, fb_w, fb_h, bx, 50, 220, 26, c_gold, c_hi);
        hud_draw_text(hud, bx + 28, 59, "MISSION ACCOMPLISHED", c_gold, 22);
    } else if (sim->mission_result == OW_MISSION_FAILED) {
        int32_t bx = fb_w / 2 - 96;
        hud_draw_quad_alpha(ren, (float)bx, 50.0f, 192.0f, 26.0f, panel_bg);
        hud_frame(hud->fb, fb_w, fb_h, bx, 50, 192, 26, c_red, c_lo);
        hud_draw_text(hud, bx + 36, 59, "MISSION FAILED", c_red, 16);
    }

    /* 8. Multiplayer Scoreboard (Tab or Match Over) */
    if (scoreboard_open || sim->mp_match_over) {
        int32_t sw = (fb_w >= 720) ? 460 : (fb_w - 40);
        int32_t sh = 210;
        int32_t sx = (fb_w - sw) / 2;
        int32_t sy = (fb_h - sh) / 2;
        uint32_t i;
        int32_t row = 0;

        hud_draw_quad_alpha(ren, (float)sx, (float)sy, (float)sw, (float)sh, panel_bg);
        hud_frame(hud->fb, fb_w, fb_h, sx, sy, sw, sh, c_gold, c_hi);
        snprintf(line, sizeof(line), "SCOREBOARD // BLUE:%d  RED:%d",
                 (int)sim->mp_team_scores[0], (int)sim->mp_team_scores[1]);
        hud_draw_text(hud, sx + 12, sy + 10, line, c_gold, (sw - 24) / 8);
        hud_draw_text(hud, sx + 12, sy + 28, "SLOT  CALLSIGN          TEAM  K   D   SCORE", c_hi, (sw - 24) / 8);

        for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
            const ow_sim_remote_player *rp = &sim->players[i];
            if (!rp->active) continue;
            snprintf(line, sizeof(line), "[%u]   %-16s  %-4s %3d %3d  %5d",
                     (unsigned)i,
                     rp->callsign[0] ? rp->callsign : "Marine",
                     (rp->combat.team == 0) ? "BLUE" : "RED",
                     (int)rp->combat.kills,
                     (int)rp->combat.deaths,
                     (int)rp->combat.score);
            hud_draw_text(hud, sx + 12, sy + 44 + row * 16, line,
                          ((int32_t)i == sim->local_player_slot) ? c_gold : c_txt, (sw - 24) / 8);
            row++;
        }
    }

    ow_renderer_upload_2d_rgb565(ren, hud->fb, fb_w, fb_h, fb_w * 2, 1);
    return 1;
}

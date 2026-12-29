/* OpenOutwars Stage 2: Full Tactical In-Game HUD.
 *
 * Renders across GL3, SDL3 GPU, and Emscripten WebGL 2 via ow_renderer:
 *   - Translucent screen-space HUD backing panels (OW_BLEND_SEMI_TRANS)
 *   - Crisp RGB565 tactical graphics & vga8x8.fnt bitmap text (transparent key 0)
 *
 * Elements:
 *   1. Top-right 0x43F878-style heading-up tactical radar/minimap
 *      (team/signature blips, nav objectives, compass N/E/S/W, FOV cone)
 *   2. Bottom 6-slot weapon bar (weapon names, ammo, reload/regen progress)
 *   3. Bottom-left suit badge, HP & Armor bars, Jetpack fuel & Glider airspeed/stall gauge
 *   4. Center reticle & 3D-projected Target Lock Brackets with distance & HP bar
 *   5. Top-left mission header, nav bearing/distance, countdown & radio log
 *   6. In a network game the names of the others, what they say, and the table of points (N)
 */

#include "standalone/ow_shell.h"

#include "standalone/ow_ai.h"
#include "standalone/ow_camera.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_classic.h"
#include "standalone/ow_peers.h"
#include "standalone/ow_proj_core.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef OW_PI_F
#define OW_PI_F 3.14159265358979323846f
#endif

#define HUD_TALK_MS 12000u /* so long one can read what somebody has said */

struct ow_hud {
    uint8_t   font_8x8[2048];
    int       has_font;
    int32_t   style;       /* ow_hud_style: auto / classic / enhanced */
    int32_t   visual_mode; /* OW_VMODE_CLASSIC_SW / CLASSIC_D3D / ENHANCED */
    const ow_pe_string_table *res_strings;
    const ow_classic *software; /* borrowed only while composing the RGB565 picture */
    uint16_t *fb;
    int32_t   fb_w;
    int32_t   fb_h;
    float     scale_x, scale_y; /* from HUD pixels to output pixels */
    ow_camera camera;     /* the picture's */
    int       has_camera; /* somebody has set it for the next one */
};

/* Exact owres.dll string IDs loaded by outwars.exe HUD ctor (0x4406D4..0x440A0E)
 * for weapon slots 0..19 and empty slot 20. Zero retail strings compiled in. */
static const uint32_t k_hud_weap_res_ids[21] = {
    1301u, 120u, 101u, 102u, 122u, 100u, 110u, 111u, 111u, 112u,
    104u,  106u, 107u, 105u, 197u, 197u, 121u, 123u, 103u, 25u,
    197u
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

static void hud_draw_quad_alpha(ow_hud *hud, ow_renderer *ren, float x, float y, float w, float h,
                                const uint8_t rgba[4])
{
    static const uint32_t idx[6] = { 0,1,2, 0,2,3 };
    ow_gpu_vertex v[4];
    ow_draw_state st;
    int i;

    if (hud->software != NULL) {
        const int a = rgba[3], b = 255 - a;
        int row, col;
        for (row = (int)y; row < (int)(y + h); ++row) {
            if (row < 0 || row >= hud->fb_h) continue;
            for (col = (int)x; col < (int)(x + w); ++col) {
                uint16_t c;
                if (col < 0 || col >= hud->fb_w) continue;
                c = hud->fb[row * hud->fb_w + col];
                hud->fb[row * hud->fb_w + col] = (uint16_t)(
                    (((c >> 11) * b + (rgba[0] >> 3) * a) / 255 << 11) |
                    ((((c >> 5) & 63) * b + (rgba[1] >> 2) * a) / 255 << 5) |
                    (((c & 31) * b + (rgba[2] >> 3) * a) / 255));
            }
        }
        return;
    }

    x *= hud->scale_x;
    y *= hud->scale_y;
    w *= hud->scale_x;
    h *= hud->scale_y;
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

/* Where a point of the level is on the screen, and how far away. 0 when it is
 * not in the picture, or close to its edge. */
static int hud_project_world(const ow_hud *hud, const float pt[3], int32_t *out_sx, int32_t *out_sy, float *out_dist)
{
    const ow_camera *cam = &hud->camera;
    const float edge_x = 0.025f * (float)cam->width, edge_y = 0.025f * (float)cam->height;
    const float dx = pt[0] - cam->eye[0], dy = pt[1] - cam->eye[1], dz = pt[2] - cam->eye[2];
    float x = 0.0f, y = 0.0f;
    if (ow_camera_project(cam, pt, &x, &y) < 48.0f || x < edge_x || x > (float)cam->width - edge_x || y < edge_y ||
        y > (float)cam->height - edge_y)
        return 0;
    *out_sx = (int32_t)x;
    *out_sy = (int32_t)y;
    *out_dist = sqrtf(dx * dx + dy * dy + dz * dz);
    return 1;
}

/* player_camera_update (0x474CC0): the crosshair is where a point far ahead of
 * the player is, in the direction in which he aims. So it leaves the middle while
 * the camera comes after him. Returns 0 when that is far from the screen. */
static int hud_aim(const ow_hud *hud, const ow_sim *sim, int32_t *out_x, int32_t *out_y)
{
    static const int32_t ahead[3] = {0, 0x7D00, 0};
    int32_t m[9], d[3];
    float at[3], x, y;
    int k;
    ow_col_angles_to_matrix(sim->player.combat.body.angles, m);
    ow_col_mat3_mul_vec_t(m, ahead, d);
    for (k = 0; k < 3; k++) at[k] = (float)sim->player.pos[k] + (float)d[k];
    (void)ow_camera_project(&hud->camera, at, &x, &y);
    if (!(fabsf(x) < 32000.0f && fabsf(y) < 32000.0f)) return 0;
    *out_x = (int32_t)x;
    *out_y = (int32_t)y;
    return 1;
}

/* hud_reticle (0x4ADB58): four strokes towards that point, from a 60th of the
 * picture's height away to half of that. One that is not all in the picture is
 * left out (0x4ADDCC). It is red when the weapon reaches the target
 * (0x4ADD90). */
static void hud_reticle(const ow_hud *hud, const ow_sim *sim)
{
    static const int sides[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
    const uint16_t col = sim->player.combat.target_in_range ? hud_rgb565(248, 0, 0) : hud_rgb565(0, 248, 0);
    const int32_t h = (int32_t)lroundf((float)hud->fb_h * (1.0f - hud->camera.middle)), out = h / 60, in = h / 120;
    int32_t x, y;
    int k;
    if (!hud_aim(hud, sim, &x, &y)) return;
    for (k = 0; k < 4; k++) {
        const int32_t x0 = x + sides[k][0] * out, y0 = y + sides[k][1] * out;
        const int32_t x1 = x + sides[k][0] * in, y1 = y + sides[k][1] * in;
        if (x0 >= 0 && x0 < hud->fb_w && y0 > 0 && y0 < h - 1 && x1 >= 0 && x1 < hud->fb_w && y1 > 0 && y1 < h - 1)
            hud_line(hud->fb, hud->fb_w, hud->fb_h, x0, y0, x1, y1, col);
    }
}

/* ---------------------------------------------------------------------------
 * The squads on the radars, and the names of the player's squadmates
 * --------------------------------------------------------------------------- */

/* A radar's middle and size, and the way up */
typedef struct hud_scope {
    int32_t cx, cy, dot;
    float   scale, range; /* to the edge */
    float   cyaw, syaw;
} hud_scope;

static void hud_scope_dot(ow_hud *hud, const ow_sim *sim, const hud_scope *sc, const int32_t pos[3], uint16_t col)
{
    float dx = (float)((int64_t)pos[0] - (int64_t)sim->player.pos[0]);
    float dy = (float)((int64_t)pos[1] - (int64_t)sim->player.pos[1]);
    float lx = dx * sc->cyaw - dy * sc->syaw;
    float ly = dx * sc->syaw + dy * sc->cyaw;
    if (dx * dx + dy * dy > sc->range * sc->range) return;
    hud_fill_rect(hud->fb, hud->fb_w, hud->fb_h, sc->cx + (int32_t)(lx * sc->scale) - 1,
                  sc->cy - (int32_t)(ly * sc->scale) - 1, sc->dot, sc->dot, col);
}

/* The ball of a network game that is about it, or NULL */
static const int32_t *hud_ball(const ow_sim *sim)
{
    const ow_peers *ps = sim->peers;
    return ps != NULL && ps->set.mode == OW_MP_MODE_SMEAR_CYBORG && ps->thing[OW_PEER_BALL].exists ? ps->thing[OW_PEER_BALL].at : NULL;
}

/* A place to go to. What is farther away than the radar reaches stands at its edge. */
static void hud_scope_place(ow_hud *hud, const ow_sim *sim, const hud_scope *sc, const int32_t pos[3], uint16_t col)
{
    const float dx = (float)((int64_t)pos[0] - (int64_t)sim->player.pos[0]);
    const float dy = (float)((int64_t)pos[1] - (int64_t)sim->player.pos[1]);
    float lx = (dx * sc->cyaw - dy * sc->syaw) * sc->scale, ly = (dx * sc->syaw + dy * sc->cyaw) * sc->scale;
    const float len = sqrtf(lx * lx + ly * ly), most = sc->range * sc->scale;
    int32_t x, y;
    if (len > most) {
        lx *= most / len;
        ly *= most / len;
    }
    x = sc->cx + (int32_t)lx;
    y = sc->cy - (int32_t)ly;
    hud_put_px(hud->fb, hud->fb_w, hud->fb_h, x, y - 2, col);
    hud_put_px(hud->fb, hud->fb_w, hud->fb_h, x - 2, y, col);
    hud_put_px(hud->fb, hud->fb_w, hud->fb_h, x + 2, y, col);
    hud_put_px(hud->fb, hud->fb_w, hud->fb_h, x, y + 2, col);
    hud_put_px(hud->fb, hud->fb_w, hud->fb_h, x, y, col);
}

/* 0x4722FC: the radar picks a living actor up from as many meters away as his
 * signature, by the mission's percentage. The sensor pickup shows them all. */
static int hud_radar_sees(const ow_sim *sim, const int32_t pos[3], int32_t signature)
{
    const int32_t percent = ow_sim_sensor_percent(sim);
    const int32_t range = sim->player.combat.sensor_shield_ticks > 0 || percent == 1000 ? 32000 : signature * percent / 100;
    return ow_proj_dist_approx(pos, sim->player.pos) / 32 <= range;
}

/* col: those on the player's side, his enemies, and the others */
static void hud_scope_units(ow_hud *hud, const ow_sim *sim, const hud_scope *sc, const uint16_t col[3])
{
    uint32_t i;
    for (i = 0u; i < sim->unit_count; i++) {
        const ow_sim_unit *u = &sim->units[i];
        const uint16_t c = col[u->side == 0 ? 0 : u->side == 1 ? 1 : 2];
        const int n = ow_ai_member_count(sim, i);
        int m;
        if (!u->active || ow_ai_out_of_sight(sim, i)) continue;
        for (m = 0; m < n; m++) {
            ow_ai_member_view v;
            if (ow_ai_member_get(sim, i, m, &v) && v.alive && v.shown && hud_radar_sees(sim, v.pos, v.signature))
                hud_scope_dot(hud, sim, sc, v.pos, c);
        }
        if (n == 0 && u->alive && !u->is_player && (int32_t)i != sim->player.unit_index)
            hud_scope_dot(hud, sim, sc, u->pos, c);
    }
}

/* The others of a network game. The ball's own is where everybody goes to (0x47A322). */
static void hud_scope_players(ow_hud *hud, const ow_sim *sim, const hud_scope *sc, uint16_t friendly, uint16_t enemy, uint16_t place)
{
    const ow_peers *ps = sim->peers;
    int i;
    if (ps == NULL) return;
    for (i = 0; i < (int)OW_SIM_MAX_PLAYERS; i++) {
        const ow_sim_remote_player *rp = &sim->players[i];
        if (i == sim->local_player_slot || !rp->active || !rp->alive || !hud_radar_sees(sim, rp->pos, rp->combat.radar_sig)) continue;
        hud_scope_dot(hud, sim, sc, rp->pos, rp->combat.team == sim->player.combat.team ? friendly : enemy);
    }
    if (hud_ball(sim) != NULL) hud_scope_place(hud, sim, sc, hud_ball(sim), place);
}

static const char *hud_mate_name(const ow_hud *hud, int32_t id)
{
    const char *name = NULL;
    if (hud->res_strings != NULL && id >= 0) name = ow_pe_string_table_get(hud->res_strings, 210u + (uint32_t)id);
    return name != NULL ? name : "";
}

/* hud_unit_names_draw (0x43F438): over somebody's head, if it is not at the picture's edge */
static void hud_name_over(ow_hud *hud, const int32_t pos[3], const char *name, uint16_t col)
{
    const float over[3] = {(float)pos[0], (float)pos[1], (float)pos[2] + 128.0f};
    const int32_t h = (int32_t)lroundf((float)hud->fb_h * (1.0f - hud->camera.middle));
    const int32_t dx = 30 * hud->fb_w / 640, dy = 20 * hud->fb_h / 480, len = (int32_t)strlen(name);
    float dist;
    int32_t x, y;
    if (!hud_project_world(hud, over, &x, &y, &dist)) return;
    if (x > dx && x < hud->fb_w - dx - 1 && y > dy && y < h - dy - 1) hud_draw_text(hud, x - 4 * len, y - 3, name, col, len);
}

/* For the player's squad: each man who is in front of him, no more than 1000 meters away and in sight (0x4413F3) */
static void hud_mate_names(ow_hud *hud, const ow_sim *sim)
{
    ow_ai_member_view v;
    int32_t ui = -1;
    int m = -1;
    while (ow_ai_next_mate(sim, &ui, &m, &v)) {
        float aside;
        if (!v.alive || !v.shown ||
            ow_proj_dist_approx(v.pos, sim->player.pos) / 32 > 1000 || !ow_ai_has_los(sim, sim->player.pos, v.pos))
            continue;
        aside = atan2f((float)(v.pos[0] - sim->player.pos[0]), (float)(v.pos[1] - sim->player.pos[1])) *
                (180.0f / OW_PI_F) - sim->player.yaw_deg;
        if (fabsf(remainderf(aside, 360.0f)) > 910.0f * 360.0f / 4096.0f) continue;
        hud_name_over(hud, v.pos, hud_mate_name(hud, v.id), hud_rgb565(0, 248, 0));
    }
}

/* In a network game the colour says which team he is of, or whether he is an enemy (0x43F482 to 0x43F4BD). */
static uint16_t hud_side_colour(const ow_sim *sim, int slot)
{
    const int32_t team = sim->players[slot].combat.team;
    if (sim->peers->set.mode >= OW_MP_MODE_TEAM_WAR) return team != 0 ? hud_rgb565(248, 0, 0) : hud_rgb565(0, 0, 248);
    return team == sim->player.combat.team ? hud_rgb565(0, 248, 0) : hud_rgb565(248, 0, 0);
}

/* The names of the others over their heads. The panel has found out already whom one can see (0x47247C). */
static void hud_player_names(ow_hud *hud, const ow_sim *sim)
{
    int i;
    if (sim->peers == NULL || !ow_peers_rule(sim, OW_PEER_RULE_NAMES)) return;
    for (i = 0; i < (int)OW_SIM_MAX_PLAYERS; i++)
        if (i != sim->local_player_slot && (sim->picture.panel.named >> i & 1u) != 0u)
            hud_name_over(hud, sim->players[i].pos, sim->peers->set.name[i], hud_side_colour(sim, i));
}

/* What the player's target is called: another player by his name, if the host allows that (0x46FBBE), and nobody else has one. */
static const char *hud_target_name(const ow_sim *sim, int *friendly)
{
    const ow_aim *t = &sim->player.combat.target;
    if (t->kind != OW_AIM_PLAYER || sim->peers == NULL || t->index < 0 || t->index >= OW_PEERS ||
        !ow_peers_rule(sim, OW_PEER_RULE_NAMES)) return NULL;
    *friendly = sim->players[t->index].combat.team == sim->player.combat.team;
    return sim->peers->set.name[t->index];
}

/* 0x46FBCB, 0x4374BC: at his feet */
static void hud_target_box(ow_hud *hud, const ow_sim *sim)
{
    const ow_aim *t = &sim->player.combat.target;
    const float feet[3] = {(float)t->pos[0], (float)t->pos[1], (float)t->pos[2] - 96.0f};
    int friendly = 0;
    const char *name = hud_target_name(sim, &friendly);
    int32_t x, y;
    float dist;
    if (name == NULL || !hud_project_world(hud, feet, &x, &y, &dist)) return;
    hud_draw_text(hud, x - 4 * (int32_t)strlen(name), y, name, friendly ? hud_rgb565(0, 255, 0) : hud_rgb565(255, 0, 0),
                  OW_PEER_NAME_CAP);
}

/* What the players say, the newest last, for a while, and while he writes something himself. It is as wide as so many
 * columns. Returns how many rows that has taken. */
static int hud_talk(ow_hud *hud, const ow_shell *shell, int32_t x, int32_t y, int32_t step, int32_t columns)
{
    ow_shell_chat_line lines[5];
    const uint32_t n = shell != NULL ? ow_shell_get_chat(shell, lines, 5u) : 0u;
    const int writes = ow_shell_draft(shell, NULL) != NULL;
    uint32_t i;
    int rows = 0;
    for (i = 0u; i < n; i++) {
        const ow_shell_chat_line *l = &lines[i];
        const uint16_t col = l->kind == OW_CHAT_SYSTEM ? hud_rgb565(222, 222, 0) : l->kind == OW_CHAT_TEAM ? hud_rgb565(96, 226, 255)
                                                                                                           : hud_rgb565(240, 240, 240);
        char text[sizeof l->sender + sizeof l->text + 16];
        const char *from = text;
        if (l->age_ms > HUD_TALK_MS && !writes) continue;
        if (l->kind == OW_CHAT_SYSTEM) (void)snprintf(text, sizeof text, "%.*s", (int)sizeof l->text - 1, l->text);
        else (void)snprintf(text, sizeof text, "%.*s%s: %.*s", (int)sizeof l->sender - 1, l->sender,
                            l->kind == OW_CHAT_TEAM ? " (TEAM)" : "", (int)sizeof l->text - 1, l->text);
        while (*from != '\0') {
            const char *begins = from;
            int size;
            while (*begins == ' ') begins++;
            from = ow_text_row(begins, columns, &size);
            if (size > 0) hud_draw_text(hud, x, y + step * rows++, begins, col, size);
        }
    }
    return rows;
}

/* And what he writes: the end of it, if it is long */
static void hud_draft(ow_hud *hud, const ow_shell *shell, int32_t x, int32_t y, int32_t columns, uint16_t col)
{
    int team = 0;
    const char *text = ow_shell_draft(shell, &team), *to = team ? "TO THE TEAM: " : "SAY: ";
    char line[256];
    int32_t room, n;
    if (text == NULL) return;
    n    = (int32_t)strlen(text);
    room = columns - (int32_t)strlen(to) - 1;
    (void)snprintf(line, sizeof line, "%s%s_", to, text + (n > room && room > 0 ? n - room : 0));
    hud_draw_text(hud, x, y, line, col, columns);
}

/* ---- the table of points (0x43B944) ---- */

typedef struct hud_table {
    int32_t  x, y, column, row; /* where the names are, and how far it is to the next number and the next player */
    uint16_t head, plain, gone;
} hud_table;

static const char *hud_string(const ow_hud *hud, uint32_t id, const char *otherwise)
{
    const char *text = hud->res_strings != NULL ? ow_pe_string_table_get(hud->res_strings, id) : NULL;
    return text != NULL && text[0] != '\0' ? text : otherwise;
}

static void hud_table_row(ow_hud *hud, const hud_table *t, int row, const char *name, const ow_peer_points *his, uint16_t col)
{
    const int32_t number[4] = {his->goals, his->kills, his->damage, his->score};
    const int32_t y = t->y + row * t->row;
    char text[16];
    int k;
    hud_draw_text(hud, t->x, y, name, col, t->column / 8);
    for (k = 0; k < 4; k++) {
        (void)snprintf(text, sizeof text, "%d", (int)number[k]);
        hud_draw_text(hud, t->x + (k + 1) * t->column + 5, y, text, col, t->column / 8);
    }
}

/* The teams come first, and then the players as they sit, or the best one first. Returns how many rows there are. */
static int hud_table_draw(ow_hud *hud, const ow_sim *sim, const hud_table *t, int best_first)
{
    static const struct { uint32_t id; const char *text; } HEAD[6] = {
        {28500u, "NAME:"}, {28501u, "GOALS:"}, {28502u, "KILLS:"}, {28503u, "DAMAGE:"}, {28504u, "SCORE:"}, {28505u, "LATENCY:"}
    };
    const ow_peers *ps = sim->peers;
    const int own = ps->set.own, teams = ps->set.mode >= OW_MP_MODE_TEAM_WAR;
    int done[OW_PEERS] = {0}, row = 1, i, k;
    ow_peer_points his;
    for (k = 0; k < 6; k++)
        hud_draw_text(hud, t->x + k * t->column + (k > 0 ? 5 : 0), t->y, hud_string(hud, HEAD[k].id, HEAD[k].text), t->head, t->column / 8);
    for (i = 0; i < 2 && teams; i++, row++) {
        ow_peers_team_points(sim, i, &his);
        hud_table_row(hud, t, row, i ? hud_string(hud, 51u, "Red") : hud_string(hud, 50u, "Blue"), &his,
                      i ? hud_rgb565(255, 0, 0) : hud_rgb565(0, 0, 255));
        hud_draw_text(hud, t->x + 5 * t->column + 5, t->y + row * t->row, "N/A", t->head, 3);
    }
    for (k = 0; k < OW_PEERS; k++) {
        uint16_t col = t->plain;
        int slot = -1;
        for (i = 0; i < OW_PEERS; i++)
            if (ps->set.there[i] && !done[i] && (slot < 0 || (best_first && ow_peers_score(sim, i) > ow_peers_score(sim, slot)))) slot = i;
        if (slot < 0) break;
        done[slot] = 1;
        if (ps->gone[slot]) col = t->gone;
        else if (teams) col = sim->players[slot].combat.team != 0 ? hud_rgb565(255, 0, 0) : hud_rgb565(0, 0, 255);
        else if (ps->set.mode == OW_MP_MODE_ASSASSIN && ps->victim[own] == slot) col = hud_rgb565(255, 0, 0);
        ow_peers_points(sim, slot, &his);
        hud_table_row(hud, t, row, ps->set.name[slot], &his, col);
        { /* 0x457478 */
            const int32_t ms = ps->latency_ms[slot];
            hud_draw_text(hud, t->x + 5 * t->column + 5, t->y + row * t->row,
                          ms > 700 ? hud_string(hud, 154u, "HIGH") : ms > 400 ? hud_string(hud, 153u, "MEDIUM") : hud_string(hud, 152u, "LOW"),
                          col, t->column / 8);
        }
        row++;
    }
    return row;
}

/* Where the player's target is on the screen. 0 without one, and when he is
 * not in the picture. */
static int hud_target(const ow_hud *hud, const ow_sim *sim, int32_t *x, int32_t *y, float *dist)
{
    const ow_aim *t = &sim->player.combat.target;
    const float at[3] = {(float)t->pos[0], (float)t->pos[1], (float)t->pos[2]};
    return t->kind != OW_AIM_NOTHING && hud_project_world(hud, at, x, y, dist);
}

/* The menu of the player's commands to his squad: the last six lines of
 * countdown_draw (0x437238), the sixth by whether they hold their fire */
static void hud_squad_menu(const ow_hud *hud, const ow_sim *sim, uint16_t col)
{
    static const char *const own[7] = {
        "(A)  Attack my target", "(E)  Hunt",    "(R)  Come along", "(H)  Hold",
        "(W)  Withdraw",         "(F)  No fire", "(F)  Free fire"
    };
    int cease_fire, i;
    (void)ow_ai_squad_wish(sim, &cease_fire);
    for (i = 0; i < 6; i++) {
        const int line = i == 5 && cease_fire ? 6 : i;
        const char *text = hud->res_strings != NULL ? ow_pe_string_table_get(hud->res_strings, 30200u + (uint32_t)line)
                                                    : NULL;
        hud_draw_text(hud, 40 * hud->fb_w / 640, (60 + 20 * i) * hud->fb_h / 480, text != NULL ? text : own[line], col, 40);
    }
}

/* ---------------------------------------------------------------------------
 * Tactical Radar (0x43F878 Heading-Up Scope)
 * --------------------------------------------------------------------------- */

/* Follow the area list used by ow_panel_route. Some missions also have
 * visible waypoints intended for other actors. */
static const ow_mis_nav_point *hud_route_point(const ow_sim *sim, uint32_t i)
{
    const uint32_t n = sim->player_area_nav[i];
    if (sim->player_area_done[i] || n >= sim->mission.nav_count || (sim->mission.nav_points[n].flags & 1u))
        return NULL;
    return &sim->mission.nav_points[n];
}

static const ow_mis_nav_point *hud_waypoint(const ow_sim *sim)
{
    const ow_mis_nav_point *best = NULL;
    int32_t distance = 0;
    uint32_t i;
    for (i = 0; i < sim->player_area_count; i++) {
        const ow_mis_nav_point *np = hud_route_point(sim, i);
        if (np) {
            const int32_t d = ow_proj_dist_approx(sim->picture.panel.at, np->world_pos);
            if (!best || d < distance) {
                best = np;
                distance = d;
            }
        }
    }
    return best;
}

static void hud_waypoint_mark(const ow_hud *hud, const int32_t pos[3])
{
    const float at[3] = {(float)pos[0], (float)pos[1], (float)pos[2]};
    int32_t x, y, r;
    float d;
    if (!hud_project_world(hud, at, &x, &y, &d) || y < 54 || y > hud->fb_h - 92) return;
    for (r = 9; r >= 7; r--) {
        const uint16_t c = r == 8 ? hud_rgb565(96, 226, 255) : hud_rgb565(8, 32, 48);
        hud_line(hud->fb, hud->fb_w, hud->fb_h, x, y - r, x + r, y, c);
        hud_line(hud->fb, hud->fb_w, hud->fb_h, x + r, y, x, y + r, c);
        hud_line(hud->fb, hud->fb_w, hud->fb_h, x, y + r, x - r, y, c);
        hud_line(hud->fb, hud->fb_w, hud->fb_h, x - r, y, x, y - r, c);
    }
}

/* The simulation queues separate lines for a single transmission. Follow
 * their expiry as the classic panel does. Wrap long lines before the radar. */
static void hud_radio(ow_hud *hud, const ow_sim *sim, ow_renderer *ren, int32_t top)
{
    const uint8_t back[4] = {5u, 13u, 19u, 181u};
    const int32_t safe = hud->fb_w - (hud->fb_w >= 1000 ? 192 : 156);
    const int32_t cols = safe / 8;
    char joined[3 * (OW_MIS_STR_CAP + 1)];
    char *p = joined;
    const char *rows[12], *text;
    int32_t lens[12], count = 0, widest = 0, i;
    uint32_t n;
    if (cols < 1) return;
    for (n = sim->text_gone; n < sim->text_log_count && n - sim->text_gone < 3u; n++) {
        const char *src = sim->text_log[n];
        size_t len = strlen(src);
        if (len == 0u) continue;
        /* Retail breaks a single sentence across several fixed-width slots.
         * Keep separate calls on new lines when there is room. */
        if (p > joined) {
            int continuation = p[-1] != '.' && p[-1] != '!' && p[-1] != '?';
            *p++ = continuation ? ' ' : '\n';
        }
        memcpy(p, src, len);
        p += len;
    }
    *p = '\0';
    text = joined;
    while (*text && count < 12) {
        int32_t len = 0, space = 0;
        while (*text && isspace((unsigned char)*text)) text++;
        if (!*text) break;
        while (len < cols && text[len] && text[len] != '\n' && text[len] != '\r') {
            if (text[len] == ' ') space = len;
            len++;
        }
        if (len == cols && space && text[len] && !isspace((unsigned char)text[len])) len = space;
        rows[count] = text;
        lens[count++] = len;
        if (len > widest) widest = len;
        text += len;
    }
    if (!count) return;
    hud_draw_quad_alpha(hud, ren, 8.0f, (float)top, (float)(widest * 8 + 18), (float)(count * 13 + 7), back);
    hud_fill_rect(hud->fb, hud->fb_w, hud->fb_h, 8, top, 2, count * 13 + 7, hud_rgb565(252, 200, 80));
    for (i = 0; i < count; i++)
        hud_draw_text(hud, 17, top + 6 + i * 13, rows[i], hud_rgb565(255, 242, 206), lens[i]);
}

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
    const uint16_t c_side[3] = {c_friend, c_enemy, c_gold};
    const hud_scope sc = {cx, cy, 3, (float)(r - 5) / radar_range, radar_range, cyaw, syaw};
    uint32_t i;

    hud_draw_quad_alpha(hud, ren, (float)(cx - r - 4), (float)(cy - r - 4),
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

    if (!ow_peers_rule(sim, OW_PEER_RULE_RADAR)) { /* 0x442595: the host has switched it off */
        hud_draw_text(hud, cx - 12, cy - 4, "OFF", c_outer, 3);
        return;
    }

    /* Waypoints remaining on the player's route */
    for (i = 0u; i < sim->player_area_count; i++) {
        const ow_mis_nav_point *np = hud_route_point(sim, i);
        if (np) hud_scope_place(hud, sim, &sc, np->world_pos, c_nav);
    }

    /* Pickups */
    for (i = 0u; i < sim->pickup_count; i++) {
        const ow_sim_pickup *pk = &sim->pickups[i];
        float dx, dy, lx, ly;
        if (!pk->active) continue;
        dx = (float)((int64_t)pk->pos[0] - (int64_t)sim->player.pos[0]);
        dy = (float)((int64_t)pk->pos[1] - (int64_t)sim->player.pos[1]);
        if (dx * dx + dy * dy > radar_range * radar_range) continue;
        lx = dx * cyaw - dy * syaw;
        ly = dx * syaw + dy * cyaw;
        hud_fill_rect(hud->fb, hud->fb_w, hud->fb_h,
                      cx + (int32_t)(lx * sc.scale), cy - (int32_t)(ly * sc.scale), 2, 2, c_gold);
    }

    hud_scope_units(hud, sim, &sc, c_side);
    hud_scope_players(hud, sim, &sc, c_friend, c_enemy, c_nav);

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

/* The squadmates with their hit points, 50 to begin with */
static void hud_render_mates(ow_hud *hud, const ow_sim *sim, ow_renderer *ren)
{
    const int32_t r = (hud->fb_w >= 1000) ? 70 : 52;
    const int32_t x = hud->fb_w - r * 2 - 18, w = r * 2 + 8;
    const uint8_t bg_rgba[4] = { 6u, 22u, 18u, 178u };
    ow_ai_member_view v;
    int32_t y = r * 2 + 40, ui = -1;
    int m = -1, n = 0;
    while (ow_ai_next_mate(sim, &ui, &m, &v)) n++;
    if (n == 0) return;
    hud_draw_quad_alpha(hud, ren, (float)x, (float)(y - 4), (float)w, (float)(n * 14 + 4), bg_rgba);
    for (ui = -1, m = -1; ow_ai_next_mate(sim, &ui, &m, &v); y += 14) {
        int32_t bar;
        uint16_t col;
        bar = v.alive ? (v.hp < 50 ? v.hp : 50) * (w - 100) / 50 : 0;
        col = !v.alive ? hud_rgb565(120, 120, 120) : v.hp > 25 ? hud_rgb565(64, 248, 112)
            : v.hp > 12 ? hud_rgb565(255, 212, 72) : hud_rgb565(255, 68, 56);
        hud_draw_text(hud, x + 4, y, hud_mate_name(hud, v.id), col, 11);
        hud_fill_rect(hud->fb, hud->fb_w, hud->fb_h, x + 96, y + 1, bar, 6, col);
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
    h->style       = OW_HUD_STYLE_AUTO;
    h->visual_mode = OW_VMODE_CLASSIC_D3D;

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

void ow_hud_set_style(ow_hud *hud, int32_t hud_style)
{
    if (hud == NULL) return;
    if (hud_style < OW_HUD_STYLE_AUTO || hud_style > OW_HUD_STYLE_ENHANCED) {
        hud_style = OW_HUD_STYLE_AUTO;
    }
    hud->style = hud_style;
}

int32_t ow_hud_get_style(const ow_hud *hud)
{
    return (hud != NULL) ? hud->style : OW_HUD_STYLE_AUTO;
}

void ow_hud_set_visual_mode(ow_hud *hud, int32_t visual_mode)
{
    if (hud != NULL) {
        hud->visual_mode = visual_mode;
    }
}

int32_t ow_hud_effective_style(const ow_hud *hud)
{
    if (hud == NULL) return OW_HUD_STYLE_CLASSIC;
    if (hud->style == OW_HUD_STYLE_CLASSIC)  return OW_HUD_STYLE_CLASSIC;
    if (hud->style == OW_HUD_STYLE_ENHANCED) return OW_HUD_STYLE_ENHANCED;
    return (hud->visual_mode == OW_VMODE_ENHANCED)
         ? OW_HUD_STYLE_ENHANCED : OW_HUD_STYLE_CLASSIC;
}

void ow_hud_set_res_strings(ow_hud *hud, const ow_pe_string_table *tbl)
{
    if (hud != NULL) {
        hud->res_strings = tbl;
    }
}

void ow_hud_set_camera(ow_hud *hud, const ow_camera *cam)
{
    if (hud != NULL && cam != NULL) {
        hud->camera = *cam;
        hud->has_camera = 1;
    }
}

/* The player's own camera for a picture under this display, unless there is one
 * for it already */
static void hud_take_camera(ow_hud *hud, const ow_sim *sim)
{
    int32_t pos[3], axes[9];
    if (!hud->has_camera) {
        ow_sim_camera(sim, pos, axes);
        ow_camera_take(&hud->camera, pos, axes);
        ow_camera_lens(&hud->camera, hud->fb_w, hud->fb_h, 1,
                       ow_hud_effective_style(hud) == OW_HUD_STYLE_CLASSIC ? OW_CAMERA_ABOVE_PANEL : 1.0f);
    }
    hud->has_camera = 0;
}

/* ---------------------------------------------------------------------------
 * Original Outwars Classic HUD (outwars.exe 0x43D874..0x442644)
 *
 * Uses the game's real 2D HUD artwork extracted from the level .DPC special
 * groups 6000 (8 cockpit frames), 6010 (42 weapon icons), and 6020 (5 armor
 * damage silhouettes), exact 640x480 scaled widget coordinates, bottom-left
 * radar (0x43F878), 5 vertical bars (0x43E30C), top-3 radio messages, and
 * runtime owres.dll weapon captions.
 * --------------------------------------------------------------------------- */

static void hud_wr_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
}

static void hud_wr_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
    p[2] = (uint8_t)((v >> 16u) & 0xFFu);
    p[3] = (uint8_t)((v >> 24u) & 0xFFu);
}

static const char *hud_resolve_weapon_caption(const ow_hud *hud, int32_t wid)
{
    uint32_t idx = (wid >= 0 && wid < 20) ? (uint32_t)wid : 20u;
    if (hud != NULL && hud->res_strings != NULL) {
        const char *rs = ow_pe_string_table_get(hud->res_strings, k_hud_weap_res_ids[idx]);
        if (rs != NULL && rs[0] != '\0') {
            return rs;
        }
    }
    if (wid >= 0 && wid < 20) {
        const ow_weapon_spec *ws = ow_weapon_get(wid);
        if (ws != NULL && ws->name != NULL) return ws->name;
        return k_hud_weap_short[wid];
    }
    return "---";
}

static void hud_sprite_rect(ow_renderer *ren, const ow_dpc_hud_sprite *sp,
                            int32_t sx0, int32_t sy0, int32_t pw, int32_t ph)
{
    uint8_t pkt[24];
    uint32_t u1, v1;
    if (!sp || !sp->valid || sp->tex_slot < 0 || pw <= 0 || ph <= 0) return;

    u1 = (uint32_t)sp->u0 + (uint32_t)sp->du;
    v1 = (uint32_t)sp->v0 + (uint32_t)sp->dv;
    if (u1 > 255u) u1 = 255u;
    if (v1 > 255u) v1 = 255u;

    memset(pkt, 0, sizeof(pkt));
    pkt[4]  = 255u;
    pkt[5]  = 255u;
    pkt[6]  = 255u;
    pkt[7]  = 0x7Cu;
    hud_wr_le16(pkt + 8u,  (uint16_t)(int16_t)sx0);
    hud_wr_le16(pkt + 10u, (uint16_t)(int16_t)sy0);
    hud_wr_le16(pkt + 12u, (uint16_t)pw);
    hud_wr_le16(pkt + 14u, (uint16_t)ph);
    pkt[16] = sp->u0;
    pkt[17] = sp->v0;
    pkt[18] = (uint8_t)u1;
    pkt[19] = (uint8_t)v1;
    hud_wr_le32(pkt + 20u, (uint32_t)sp->tex_slot);
    (void)ow_renderer_submit_d3d_packet(ren, pkt, (uint32_t)sizeof(pkt));
}

static void hud_submit_sprite_7c(ow_renderer *ren, const ow_dpc_hud_sprite *sp,
                                 int32_t fb_w, int32_t fb_h,
                                 int32_t x0_640, int32_t y0_480,
                                 int32_t x1_640, int32_t y1_480)
{
    const int32_t x = (x0_640 * fb_w) / 640, y = (y0_480 * fb_h) / 480;
    hud_sprite_rect(ren, sp, x, y, ((x1_640 + 1) * fb_w) / 640 - x, ((y1_480 + 1) * fb_h) / 480 - y);
}

static void hud_submit_quad_28(ow_renderer *ren, int32_t x0, int32_t y0,
                               int32_t x1, int32_t y1,
                               uint8_t r, uint8_t g, uint8_t b)
{
    uint8_t pkt[24];
    memset(pkt, 0, sizeof(pkt));
    pkt[4] = r;
    pkt[5] = g;
    pkt[6] = b;
    pkt[7] = 0x28u;
    hud_wr_le16(pkt + 8u,  (uint16_t)(int16_t)x0);
    hud_wr_le16(pkt + 10u, (uint16_t)(int16_t)y0);
    hud_wr_le16(pkt + 12u, (uint16_t)(int16_t)x1);
    hud_wr_le16(pkt + 14u, (uint16_t)(int16_t)y0);
    hud_wr_le16(pkt + 16u, (uint16_t)(int16_t)x0);
    hud_wr_le16(pkt + 18u, (uint16_t)(int16_t)y1);
    hud_wr_le16(pkt + 20u, (uint16_t)(int16_t)x1);
    hud_wr_le16(pkt + 22u, (uint16_t)(int16_t)y1);
    (void)ow_renderer_submit_d3d_packet(ren, pkt, (uint32_t)sizeof(pkt));
}

/* Exact match to hud_bar_draw (0x43E30C): vertical bar in 640x480 space. */
static void hud_submit_classic_vbar(ow_renderer *ren, int32_t fb_w, int32_t fb_h,
                                    int32_t x0_640, int32_t y0_480,
                                    int32_t x1_640, int32_t y1_480,
                                    int32_t val, int32_t vmin, int32_t vmax,
                                    uint8_t r, uint8_t g, uint8_t b)
{
    int32_t sx0 = (x0_640 * fb_w) / 640;
    int32_t sy0 = (y0_480 * fb_h) / 480;
    int32_t sx1 = ((x1_640 + 1) * fb_w) / 640 - 1;
    int32_t sy1 = ((y1_480 + 1) * fb_h) / 480 - 1;
    int32_t split;

    if (val > vmax) val = vmax;
    if (val < vmin) val = vmin;
    if (vmax <= vmin) {
        split = sy1;
    } else {
        split = sy1 - ((sy1 - sy0) * (val - vmin)) / (vmax - vmin);
    }

    hud_submit_quad_28(ren, sx0, sy0, sx1, sy1, 0u, 0u, 0u);
    if (split < sy1) {
        hud_submit_quad_28(ren, sx0, split, sx1, sy1, r, g, b);
    }
}

/* Exact match to hud_radar_draw (0x43F878) inside bottom-left scope (39,395)..(101,455). */
static void hud_render_classic_radar(ow_hud *hud, const ow_sim *sim, ow_renderer *ren)
{
    int32_t x0 = (0x0027 * hud->fb_w) / 640;
    int32_t y0 = (0x018B * hud->fb_h) / 480;
    int32_t x1 = (0x0065 * hud->fb_w) / 640;
    int32_t y1 = (0x01C7 * hud->fb_h) / 480;
    int32_t rw = (x1 - x0) + 1;
    int32_t rh = (y1 - y0) + 1;
    int32_t cx = x0 + rw / 2;
    int32_t cy = y0 + rh / 2;
    int32_t rad = (rw < rh ? rw : rh) / 2 - 2;
    float yaw_d = isfinite(sim->player.yaw_deg) ? fmodf(sim->player.yaw_deg, 360.0f) : 0.0f;
    float yaw_r = yaw_d * (OW_PI_F / 180.0f);
    float cyaw = cosf(yaw_r), syaw = sinf(yaw_r);
    float radar_range = 14000.0f;
    uint16_t c_cross  = hud_rgb565(100, 100, 100);
    uint16_t c_friend = hud_rgb565(0, 248, 0);
    uint16_t c_enemy  = hud_rgb565(248, 0, 0);
    uint16_t c_nav    = hud_rgb565(0, 160, 248);
    const uint16_t c_side[3] = {c_friend, c_enemy, c_enemy};
    const hud_scope sc = {cx, cy, 2, (float)(rad - 3) / radar_range, radar_range, cyaw, syaw};
    uint32_t i;

    if (rw < 8 || rh < 8 || rad < 4 || !ow_peers_rule(sim, OW_PEER_RULE_RADAR)) return;

    /* Scope background fallback when DPC 6000 circular bezel art is absent;
     * when DPC 6000 panels are present, panel 0's circular bezel already provides
     * the dark radar interior without square corners clipping the bezel rim. */
    if (!sim->has_dpc || !sim->dpc.hud_art.has_panels) {
        hud_submit_quad_28(ren, x0, y0, x1 + 1, y1 + 2, 0u, 0u, 0u);
    }

    /* Center player cross & rotating 3-segment green sweep trail (0x50, 0x82, 0xB4) */
    {
        int32_t arm = rh / 3 - 1;
        if (arm < 2) arm = 2;
        hud_line(hud->fb, hud->fb_w, hud->fb_h, cx - arm, cy, cx + arm, cy, c_cross);
        hud_line(hud->fb, hud->fb_w, hud->fb_h, cx, cy - arm, cx, cy + arm, c_cross);
    }
    {
        int32_t pt_x[4], pt_y[4];
        static const uint8_t sweep_g[3] = { 0x50u, 0x82u, 0xB4u };
        int s;
        const int32_t angle = sim->picture.panel.sweep / 2;
        for (s = 0; s < 4; s++) {
            float ang = (float)((angle + s * 0x80) & 0x7FF) * (2.0f * OW_PI_F / 2048.0f);
            float rlen = (float)(rad - 2) * (0.65f + 0.10f * (float)s);
            pt_x[s] = cx + (int32_t)(sinf(ang) * rlen);
            pt_y[s] = cy - (int32_t)(cosf(ang) * rlen);
        }
        for (s = 0; s < 3; s++) {
            hud_line(hud->fb, hud->fb_w, hud->fb_h,
                     pt_x[s], pt_y[s], pt_x[s + 1], pt_y[s + 1],
                     hud_rgb565(0, sweep_g[s], 0));
        }
    }

    /* Nav objective beacons */
    for (i = 0u; i < sim->mission.nav_count; i++) {
        const ow_mis_nav_point *np = &sim->mission.nav_points[i];
        if ((np->flags & 1u) == 0u) hud_scope_place(hud, sim, &sc, np->world_pos, c_nav);
    }
    hud_scope_units(hud, sim, &sc, c_side);
    hud_scope_players(hud, sim, &sc, c_friend, c_enemy, c_nav);
}

static void hud_render_classic(ow_hud *hud, const ow_sim *sim, const ow_shell *shell,
                               ow_renderer *ren, int fb_w, int fb_h)
{
    /* Exact 640x480 panel coordinates from outwars.exe 0x440B25..0x440C09 */
    static const int32_t k_panel_rect[8][4] = {
        { 0x000, 0x194, 0x0C6, 0x1DF }, /* 0: bottom-left (0,404)-(198,479) */
        { 0x0C7, 0x194, 0x0FF, 0x1DF }, /* 1: bottom-mid-left */
        { 0x100, 0x194, 0x1AF, 0x1DF }, /* 2: bottom-center */
        { 0x1B0, 0x194, 0x1FF, 0x1DF }, /* 3: bottom-mid-right */
        { 0x200, 0x194, 0x27F, 0x1DF }, /* 4: bottom-right */
        { 0x000, 0x160, 0x0C6, 0x193 }, /* 5: upper-left overhang (0,352)-(198,403) */
        { 0x1B0, 0x160, 0x1FF, 0x193 }, /* 6: upper-mid-right overhang */
        { 0x200, 0x160, 0x27F, 0x193 }  /* 7: upper-right overhang */
    };
    /* Exact 640x480 weapon icon slots from outwars.exe 0x440F37..0x440FDF */
    static const int32_t k_wicon_rect[6][4] = {
        { 0x0B4, 0x1A5, 0x0DD, 0x1CB },
        { 0x0E5, 0x1A5, 0x10E, 0x1CB },
        { 0x115, 0x1A5, 0x13E, 0x1CB },
        { 0x145, 0x1A5, 0x16E, 0x1CB },
        { 0x175, 0x1A5, 0x19E, 0x1CB },
        { 0x1A4, 0x1A5, 0x1CD, 0x1CB }
    };
    uint16_t c_white = hud_rgb565(240, 240, 240);
    uint16_t c_yel   = hud_rgb565(222, 222, 0);
    uint16_t c_red   = hud_rgb565(248, 64, 56);
    uint16_t c_hi    = hud_rgb565(76, 188, 128);
    uint16_t c_lo    = hud_rgb565(24, 56, 40);
    uint8_t panel_bg[4] = { 8u, 18u, 14u, 192u };
    char line[160];
    const int points = ow_shell_shows_points(shell) && sim->peers != NULL;
    int use_legacy_slots = 1;
    uint32_t s, i;
    int32_t active_wid = 0;

    /* In software, ow_classic_cockpit already drew these packets from
     * front to back with the scene's own coverage and texture rules. */
    if (hud->software == NULL) {
        /* 1. Original 8 HUD Cockpit Panels (DPC special 6000) */
        if (sim->has_dpc && sim->dpc.hud_art.has_panels) {
            for (i = 0u; i < OW_DPC_HUD_PANEL_COUNT; i++) {
                hud_submit_sprite_7c(ren, &sim->dpc.hud_art.panels[i], fb_w, fb_h,
                                     k_panel_rect[i][0], k_panel_rect[i][1],
                                     k_panel_rect[i][2], k_panel_rect[i][3]);
            }
        } else {
            /* Fallback classic console silhouette when a synthetic test map lacks 6000 art */
            hud_submit_quad_28(ren, 0, (404 * fb_h) / 480, fb_w - 1, fb_h - 1, 24u, 36u, 28u);
            hud_submit_quad_28(ren, 0, (352 * fb_h) / 480, (198 * fb_w) / 640, (403 * fb_h) / 480, 20u, 30u, 24u);
            hud_submit_quad_28(ren, (512 * fb_w) / 640, (352 * fb_h) / 480, fb_w - 1, (403 * fb_h) / 480, 20u, 30u, 24u);
        }

        /* 2. Original 5-State Battlesuit Damage Silhouette (DPC special 6020, 0x43E0EC) */
        if (sim->has_dpc && sim->dpc.hud_art.has_damage) {
            int32_t max_hp = (sim->player.max_hp > 0) ? sim->player.max_hp : 100;
            int32_t hp = sim->player.hp;
            int32_t q = max_hp / 4;
            uint32_t dmg_idx;
            if (hp <= 0)          dmg_idx = 4u;
            else if (hp < q)      dmg_idx = 3u;
            else if (hp < q * 2)  dmg_idx = 2u;
            else if (hp < q * 3)  dmg_idx = 1u;
            else                  dmg_idx = 0u;
            hud_submit_sprite_7c(ren, &sim->dpc.hud_art.damage[dmg_idx], fb_w, fb_h,
                                 0x214, 0x188, 0x245, 0x1D7);
        }

        /* 3. Original 5 Vertical Status Bars (outwars.exe 0x440D21..0x440E2B) */
        {
            int32_t max_hp = (sim->player.max_hp > 0) ? sim->player.max_hp : 100;
            int32_t max_ar = (sim->player.max_armor > 0) ? sim->player.max_armor : 100;
            int32_t max_fuel = 1000;
            const ow_suit_spec *ss = ow_suit_get(sim->player.combat.suit_class);
            int32_t fuel_val = (!sim->player.jets_enabled || (sim->active_effects & OW_EFF_JETS_DISABLED))
                             ? 0 : sim->player.jet_fuel;
            int32_t sq_hp[2] = { 0, 0 };

            if (ss != NULL && ss->max_fuel > 0) max_fuel = ss->max_fuel;
            if (fuel_val > max_fuel) max_fuel = fuel_val;

            /* 0x49F11F: the first squadmate's hit points, and the second's */
            {
                ow_ai_member_view v;
                int32_t ui = -1;
                int m = -1;
                while (ow_ai_next_mate(sim, &ui, &m, &v)) sq_hp[v.number != 0] = v.hp > 0 ? v.hp : 0;
            }
            /* HP bar (0x1624): (591,401)-(603,468) green */
            hud_submit_classic_vbar(ren, fb_w, fb_h, 0x24F, 0x191, 0x25B, 0x1D4,
                                    sim->player.hp, 0, max_hp, 0x17u, 0x8Cu, 0x15u);
            /* Armor bar (0x1654): (501,415)-(511,466) green */
            hud_submit_classic_vbar(ren, fb_w, fb_h, 0x1F5, 0x19F, 0x1FF, 0x1D2,
                                    sim->player.armor, 0, max_ar, 0x17u, 0x8Cu, 0x15u);
            /* Jetpack Fuel bar (0x15F4): (474,415)-(484,466) amber */
            hud_submit_classic_vbar(ren, fb_w, fb_h, 0x1DA, 0x19F, 0x1E4, 0x1D2,
                                    fuel_val, 0, max_fuel, 0xE8u, 0x87u, 0x00u);
            /* Left Squadmate/Gauge 1 (0x1684): (132,417)-(141,468) green */
            hud_submit_classic_vbar(ren, fb_w, fb_h, 0x084, 0x1A1, 0x08D, 0x1D4,
                                    sq_hp[0], 0, 50, 0x17u, 0x8Cu, 0x15u);
            /* Left Squadmate/Gauge 2 (0x16B4): (156,416)-(165,468) green */
            hud_submit_classic_vbar(ren, fb_w, fb_h, 0x09C, 0x1A0, 0x0A5, 0x1D4,
                                    sq_hp[1], 0, 50, 0x17u, 0x8Cu, 0x15u);
        }

        /* 4. Weapon Caption Bar Background (0x20A8 / 0x43DABC): (179,467)-(458,479) */
        {
            int32_t cx0 = (0x0B3 * fb_w) / 640;
            int32_t cy0 = (0x1D3 * fb_h) / 480 - 1;
            int32_t cx1 = (0x1CA * fb_w) / 640;
            int32_t cy1 = (0x1DF * fb_h) / 480;
            int32_t cy2 = ((0x1D3 + 3) * fb_h) / 480;
            hud_submit_quad_28(ren, cx0, cy0, cx1, cy1, 0x00u, 0x29u, 0x00u);
            hud_submit_quad_28(ren, cx0, cy0, cx1, cy2, 0x00u, 0x22u, 0x00u);
        }
    }

    /* 5. Original 6 Weapon Slot Icons (DPC special 6010) & Ammo Readouts */
    for (s = 0u; s < OW_SIM_MAX_WEAPON_SLOTS; s++) {
        if (sim->player.combat.weapon_ids[s] != 0 || sim->player.combat.weapon_ammo[s] != 0) {
            use_legacy_slots = 0;
            break;
        }
    }
    for (s = 0u; s < OW_SIM_MAX_WEAPON_SLOTS; s++) {
        int active = ((int32_t)s == sim->player.combat.active_weapon_slot);
        int32_t wid = sim->player.combat.weapon_ids[s];
        int32_t ammo = ow_combat_rounds(sim, (int)s);
        int32_t sx0 = (k_wicon_rect[s][0] * fb_w) / 640;
        int32_t sy0 = (k_wicon_rect[s][1] * fb_h) / 480;
        int32_t sx1 = (k_wicon_rect[s][2] * fb_w) / 640;
        int32_t sy1 = (k_wicon_rect[s][3] * fb_h) / 480;

        if (use_legacy_slots) {
            static const int32_t k_def_ids[6] = { 0, 1, 2, 5, 7, 17 };
            wid  = k_def_ids[s];
            ammo = (s < 4u) ? sim->player.ammo[s] : 0;
        }
        if (active) {
            active_wid = wid;
        }

        if (hud->software == NULL) {
            if (sim->has_dpc && sim->dpc.hud_art.has_weapons) {
                uint32_t sp_idx = (wid >= 0 && wid < 20)
                                ? ((uint32_t)wid * 2u + (active ? 1u : 0u))
                                : (40u + (active ? 1u : 0u));
                hud_submit_sprite_7c(ren, &sim->dpc.hud_art.weapons[sp_idx], fb_w, fb_h,
                                     k_wicon_rect[s][0], k_wicon_rect[s][1],
                                     k_wicon_rect[s][2], k_wicon_rect[s][3]);
            } else {
                hud_frame(hud->fb, fb_w, fb_h, sx0, sy0, (sx1 - sx0) + 1, (sy1 - sy0) + 1,
                          active ? c_yel : c_lo, active ? c_yel : c_hi);
            }
        }

        if (wid >= 0) {
            int32_t tw, tx, ty;
            snprintf(line, sizeof(line), "%d", (int)ammo);
            tw = (int32_t)strlen(line) * 8;
            tx = sx0 + ((sx1 - sx0) - tw) / 2;
            ty = sy1 - 9;
            hud_draw_text(hud, tx, ty, line, active ? c_yel : c_white, 6);
        }
    }

    /* Selected weapon caption centered inside (179,467)-(458,479) from owres.dll */
    {
        const char *cap = hud_resolve_weapon_caption(hud, active_wid);
        int32_t cx0 = (0x0B3 * fb_w) / 640;
        int32_t cx1 = (0x1CA * fb_w) / 640;
        int32_t cy0 = (0x1D3 * fb_h) / 480;
        int32_t max_ch = (cx1 - cx0) / 8;
        int32_t len = (int32_t)strlen(cap);
        int32_t tx;
        if (len > max_ch) len = max_ch;
        tx = cx0 + ((cx1 - cx0) - len * 8) / 2;
        hud_draw_text(hud, tx, cy0 + 2, cap, c_yel, max_ch);
    }

    /* 6. Original Bottom-Left Radar Scope (0x43F878) */
    if (hud->software == NULL) hud_render_classic_radar(hud, sim, ren);

    hud_mate_names(hud, sim);
    hud_player_names(hud, sim);
    hud_target_box(hud, sim);

    /* 7. Center crosshair and target / nav diamonds for the other renderers. */
    if (hud->software == NULL) {
        int32_t tx = 0, ty = 0;
        float tdist = 0.0f;

        hud_reticle(hud, sim);

        /* Active nav beacon diamond (0x4392F8) */
        for (i = 0u; i < sim->mission.nav_count; i++) {
            const ow_mis_nav_point *np = &sim->mission.nav_points[i];
            float wp[3];
            int32_t nx, ny;
            float nd;
            if ((np->flags & 1u) != 0u) continue;
            wp[0] = (float)np->world_pos[0];
            wp[1] = (float)np->world_pos[1];
            wp[2] = (float)np->world_pos[2] + 96.0f;
            if (hud_project_world(hud, wp, &nx, &ny, &nd) && ny < (352 * fb_h) / 480) {
                hud_line(hud->fb, fb_w, fb_h, nx, ny - 8, nx + 8, ny, c_yel);
                hud_line(hud->fb, fb_w, fb_h, nx + 8, ny, nx, ny + 8, c_yel);
                hud_line(hud->fb, fb_w, fb_h, nx, ny + 8, nx - 8, ny, c_yel);
                hud_line(hud->fb, fb_w, fb_h, nx - 8, ny, nx, ny - 8, c_yel);
            }
            break;
        }

        /* the one that he has chosen with the key (0x46FAAF) */
        if (sim->player.combat.lock.locked && hud_target(hud, sim, &tx, &ty, &tdist) && ty < (352 * fb_h) / 480) {
            const int32_t br = 12;
            hud_line(hud->fb, fb_w, fb_h, tx, ty - br, tx + br, ty, c_red);
            hud_line(hud->fb, fb_w, fb_h, tx + br, ty, tx, ty + br, c_red);
            hud_line(hud->fb, fb_w, fb_h, tx, ty + br, tx - br, ty, c_red);
            hud_line(hud->fb, fb_w, fb_h, tx - br, ty, tx, ty - br, c_red);
        }
    }

    /* 8. Top 3 Mission Radio Message Lines (0x1A9C / 0x1CA0 / 0x1EA4: y=10, 26, 42) */
    if (sim->text_log_count > sim->text_gone) {
        static const int32_t k_msg_y[3] = { 10, 26, 42 };
        uint32_t start = sim->text_gone;
        uint32_t show = (sim->text_log_count - start < 3u) ? sim->text_log_count - start : 3u;
        for (i = 0u; i < show; i++) {
            hud_draw_text(hud, 6, (k_msg_y[i] * fb_h) / 480,
                          sim->text_log[start + i], c_white, (fb_w - 12) / 8);
        }
    }

    /* 9. Countdown Timer (0x437238) & Victory/Failed Banner */
    if (sim->countdown_active) {
        long sec = (long)(sim->countdown_remaining_us / 1000000);
        snprintf(line, sizeof(line), "%02ld:%02ld", sec / 60, sec % 60);
        hud_draw_text(hud, fb_w - 56, 10, line, c_yel, 6);
    }
    if (sim->squad_menu) hud_squad_menu(hud, sim, c_yel);
    if (sim->mission_result == OW_MISSION_VICTORY) {
        hud_draw_text(hud, fb_w / 2 - 80, 62, "MISSION ACCOMPLISHED", c_yel, 20);
    } else if (sim->mission_result == OW_MISSION_FAILED || sim->mission_result == OW_MISSION_PLAYER_DEAD) {
        hud_draw_text(hud, fb_w / 2 - 56, 62, "MISSION FAILED", c_red, 16);
    }

    /* 10. What the players say (T, Y), or in its place their points (N) */
    if (!points) (void)hud_talk(hud, shell, 8, (60 * fb_h) / 480, 12, (fb_w - 16) / 8);
    if (ow_shell_draft(shell, NULL) != NULL) {
        const int32_t cy = (330 * fb_h) / 480;
        hud_draw_quad_alpha(hud, ren, 8.0f, (float)cy, 400.0f, 16.0f, panel_bg);
        hud_draft(hud, shell, 12, cy + 4, 48, c_yel);
    }
    if (points) {
        const hud_table t = {fb_w / 8, (52 * fb_h) / 480, fb_w / 8, (17 * fb_h) / 480, hud_rgb565(222, 222, 0),
                             hud_rgb565(222, 222, 222), hud_rgb565(100, 100, 100)};
        (void)hud_table_draw(hud, sim, &t, 0);
    }

    if (ren != NULL) ow_renderer_upload_2d_rgb565(ren, hud->fb, fb_w, fb_h, fb_w * 2, 1);
}

static int hud_render(ow_hud *hud, const ow_sim *sim, const ow_shell *shell,
                      ow_renderer *ren, int fb_w, int fb_h, int hidden)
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
    const ow_mis_nav_point *nav;
    const int32_t *ball;
    int points;

    if (hud == NULL || sim == NULL || (ren == NULL && hud->software == NULL) ||
        fb_w <= 0 || fb_h <= 0 || fb_w > 8192 || fb_h > 8192) {
        return 0;
    }

    hud->scale_x = hud->scale_y = 1.0f;
    if (hud->software == NULL && ow_hud_effective_style(hud) == OW_HUD_STYLE_ENHANCED) {
        const float scale = ow_camera_hud_scale(fb_w, fb_h);
        const int width = fb_w < 640 ? 640 : (int)lroundf((float)fb_w / scale);
        const int height = fb_h < 400 ? 400 : (int)lroundf((float)fb_h / scale);
        hud->scale_x = (float)fb_w / (float)width;
        hud->scale_y = (float)fb_h / (float)height;
        fb_w = width;
        fb_h = height;
        if (hud->has_camera) {
            hud->camera.width = width;
            hud->camera.height = height;
        }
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
    if (hud->software != NULL) {
        const int rows = !hidden && ow_hud_effective_style(hud) == OW_HUD_STYLE_CLASSIC
                       ? OW_PANEL_HEIGHT : OW_SCENE_HEIGHT;
        memcpy(hud->fb + (fb_h - rows) / 2 * fb_w, hud->software->shown,
               (size_t)OW_SCENE_WIDTH * (size_t)rows * sizeof *hud->fb);
    }
    hud_take_camera(hud, sim);
    if (hidden) return 1;

    /* Classic visual modes (and explicit --hud classic) draw the original Outwars HUD! */
    if (ow_hud_effective_style(hud) == OW_HUD_STYLE_CLASSIC) {
        hud_render_classic(hud, sim, shell, ren, fb_w, fb_h);
        return 1;
    }

    nav    = hud_waypoint(sim);
    ball   = hud_ball(sim);
    points = ow_shell_shows_points(shell) && sim->peers != NULL;
    /* Mission, next waypoint and time. Keep the clock visible on timed routes. */
    {
        const int32_t bw = fb_w >= 800 ? 326 : 276;
        const int32_t cols = (bw - 16) / 8;
        const char *title = ow_shell_mission_label(sim->mission_name);
        const long sec = sim->countdown_active ? (long)(sim->countdown_remaining_us / 1000000)
                                               : (long)(sim->mission_timer.accum_us / 1000000u);
        int hdg = 0;
        if (isfinite(sim->player.yaw_deg)) {
            float ym = fmodf(sim->player.yaw_deg, 360.0f);
            if (ym < 0.0f) ym += 360.0f;
            hdg = ((int)ym) % 360;
        }
        hud_draw_quad_alpha(hud, ren, 8.0f, 8.0f, (float)bw, 38.0f, panel_bg);
        hud_frame(hud->fb, fb_w, fb_h, 8, 8, bw, 38, c_hi, c_lo);
        if (!title) {
            title = sim->mission.title;
            if (!title[0] || strlen(title) > (size_t)(cols - 8)) title = sim->mission_name;
        }
        hud_draw_text(hud, 16, 15, title[0] ? title : "MISSION", c_txt, cols - 8);
        snprintf(line, sizeof line, "%02ld:%02ld", sec / 60, sec % 60);
        hud_draw_text(hud, bw - (int32_t)strlen(line) * 8, 15, line,
                      sim->countdown_active ? (sec < 30 ? c_red : c_gold) : c_hi, 9);
        snprintf(line, sizeof line, "HDG %03d", hdg);
        hud_draw_text(hud, bw - 56, 29, line, c_hi, 7);
        if (nav || ball) {
            const int32_t *to = ball ? ball : nav->world_pos;
            const char *label = ball ? "THE BALL" : nav->label[0] ? nav->label : "NAV";
            const int32_t dist = ow_proj_dist_approx(sim->player.pos, to) / 32;
            snprintf(line, sizeof line, "%.*s  %dm", cols - 18, label, (int)dist);
            hud_draw_text(hud, 16, 29, line, hud_rgb565(96, 226, 255), cols - 8);
            hud_waypoint_mark(hud, to);
        } else {
            hud_draw_text(hud, 16, 29, sim->countdown_active ? "COUNTDOWN" : "MISSION TIME", c_hi, cols - 8);
        }
    }

    /* 2. Top-Right 0x43F878 Tactical Radar, and the squad below it */
    hud_render_radar(hud, sim, ren);
    hud_render_mates(hud, sim, ren);
    hud_mate_names(hud, sim);
    hud_player_names(hud, sim);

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

        hud_draw_quad_alpha(hud, ren, (float)px, (float)py, (float)pw, (float)ph, panel_bg);
        hud_frame(hud->fb, fb_w, fb_h, px, py, pw, ph, c_hi, c_lo);

        snprintf(line, sizeof(line), "SUIT: %s", k_hud_suit_short[suit]);
        hud_draw_text(hud, px + 8, py + 6, line, c_gold, 24);

        /* HP bar */
        hud_draw_text(hud, px + 8, py + 20, "HP", c_hp, 2);
        hud_frame(hud->fb, fb_w, fb_h, px + 34, py + 19, 120, 10, c_lo, c_hi);
        hud_fill_rect(hud->fb, fb_w, fb_h, px + 36, py + 21, hp_w, 6,
                      (hp_w < 32) ? c_red : ((hp_w < 64) ? c_gold : c_hp));
        snprintf(line, sizeof(line), "%3d", sim->player.hp > 0 ? (int)sim->player.hp : 0);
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

    /* The selected weapon gets the whole caption row. Its six slots retain the
     * mission's DPC 6010 icons, backed by text on maps without panel art. */
    {
        const int32_t slot_w = fb_w < 660 ? (fb_w - 252) / 6 : 68;
        const int32_t bar_w = slot_w * (int32_t)OW_SIM_MAX_WEAPON_SLOTS + 12;
        const int32_t bx = fb_w - bar_w - 8, by = fb_h - 86;
        uint32_t s;
        int use_legacy_slots = 1;
        for (s = 0u; s < OW_SIM_MAX_WEAPON_SLOTS; s++) {
            if (sim->player.combat.weapon_ids[s] != 0 || sim->player.combat.weapon_ammo[s] != 0) {
                use_legacy_slots = 0;
                break;
            }
        }
        hud_draw_quad_alpha(hud, ren, (float)bx, (float)by, (float)bar_w, 78.0f, panel_bg);
        hud_frame(hud->fb, fb_w, fb_h, bx, by, bar_w, 78, c_hi, c_lo);
        for (s = 0u; s < OW_SIM_MAX_WEAPON_SLOTS; s++) {
            const int32_t sx = bx + 8 + (int32_t)s * slot_w, sy = by + 19;
            const int32_t width = slot_w - 4;
            const int active = ((int32_t)s == sim->player.combat.active_weapon_slot);
            const int32_t cd = sim->player.combat.weapon_cd_ticks[s];
            int32_t wid = sim->player.combat.weapon_ids[s];
            int32_t ammo = ow_combat_rounds(sim, (int)s);
            uint32_t index;
            const ow_dpc_hud_sprite *icon;
            const char *caption;
            if (use_legacy_slots) {
                static const int32_t k_def_ids[6] = { 0, 1, 2, 5, 7, 17 };
                wid = k_def_ids[s];
                ammo = (s < 4u) ? sim->player.ammo[s] : 0;
            }
            caption = wid < 0 ? "---" : hud_resolve_weapon_caption(hud, wid);
            index = (wid >= 0 && wid < 20 ? (uint32_t)wid : 20u) * 2u + (active ? 1u : 0u);
            icon = &sim->dpc.hud_art.weapons[index];
            if (active) hud_draw_text(hud, bx + 9, by + 6, caption, c_gold, (bar_w - 18) / 8);
            hud_frame(hud->fb, fb_w, fb_h, sx, sy, width, 53,
                      active ? c_gold : c_lo, active ? c_gold : c_lo);
            if (wid < 0) {
                hud_draw_text(hud, sx + (width - 8) / 2, sy + 23, "-", c_lo, 1);
            } else if (ren && sim->has_dpc && sim->dpc.hud_art.has_weapons && icon->valid && icon->tex_slot >= 0) {
                hud_sprite_rect(ren, icon, (int32_t)lroundf((float)(sx + (width - 38) / 2) * hud->scale_x),
                                (int32_t)lroundf((float)(sy + 2) * hud->scale_y),
                                (int32_t)lroundf(38.0f * hud->scale_x), (int32_t)lroundf(35.0f * hud->scale_y));
            } else {
                hud_draw_text(hud, sx + 4, sy + 19, caption, active ? c_gold : c_txt, (width - 8) / 8);
            }
            snprintf(line, sizeof line, "%u", (unsigned)(s + 1u));
            hud_draw_text(hud, sx + 3, sy + 4, line, active ? c_gold : c_hi, 1);
            if (wid >= 0) {
                const int32_t meter = width - 6;
                snprintf(line, sizeof line, "%d", (int)ammo);
                hud_draw_text(hud, sx + (width - (int32_t)strlen(line) * 8) / 2, sy + 39, line,
                              (ammo > 0) ? c_txt : c_red, (width - 4) / 8);
                if (cd > 0) {
                    const int32_t fill = cd >= 120 ? 1 : meter - (cd * meter) / 120;
                    hud_fill_rect(hud->fb, fb_w, fb_h, sx + 3, sy + 49, fill, 2, c_jet);
                } else if (active) {
                    hud_fill_rect(hud->fb, fb_w, fb_h, sx + 3, sy + 49, meter, 2, c_gold);
                }
            }
        }
    }

    /* 5. The crosshair, and brackets around the player's target: red around the
     * one that he has chosen with the key */
    {
        const ow_player_combat_ext *pc = &sim->player.combat;
        uint16_t c_cross = pc->target_in_range ? c_red : hud_rgb565(96, 255, 136);
        int32_t cx = 0, cy = 0, tx = 0, ty = 0;
        float tdist = 0.0f;

        if (hud_aim(hud, sim, &cx, &cy)) {
            hud_fill_rect(hud->fb, fb_w, fb_h, cx - 10, cy, 7, 1, c_cross);
            hud_fill_rect(hud->fb, fb_w, fb_h, cx + 4,  cy, 7, 1, c_cross);
            hud_fill_rect(hud->fb, fb_w, fb_h, cx, cy - 10, 1, 7, c_cross);
            hud_fill_rect(hud->fb, fb_w, fb_h, cx, cy + 4,  1, 7, c_cross);
            hud_put_px(hud->fb, fb_w, fb_h, cx, cy, c_gold);
        }

        if (hud_target(hud, sim, &tx, &ty, &tdist)) {
            const int32_t ui = pc->target.kind == OW_AIM_ACTOR ? ow_ai_actor_unit(sim, pc->target.index)
                             : pc->target.kind == OW_AIM_SQUAD ? pc->target.index : -1;
            const ow_sim_unit *tu = ui >= 0 && (uint32_t)ui < sim->unit_count ? &sim->units[ui] : NULL;
            const uint16_t c_lock = pc->lock.locked ? c_red : c_gold;
            const int32_t br = 18;
            /* Corner lock brackets [ ] */
            hud_fill_rect(hud->fb, fb_w, fb_h, tx - br, ty - br, 7, 2, c_lock);
            hud_fill_rect(hud->fb, fb_w, fb_h, tx - br, ty - br, 2, 7, c_lock);
            hud_fill_rect(hud->fb, fb_w, fb_h, tx + br - 6, ty - br, 7, 2, c_lock);
            hud_fill_rect(hud->fb, fb_w, fb_h, tx + br - 1, ty - br, 2, 7, c_lock);
            hud_fill_rect(hud->fb, fb_w, fb_h, tx - br, ty + br - 1, 7, 2, c_lock);
            hud_fill_rect(hud->fb, fb_w, fb_h, tx - br, ty + br - 6, 2, 7, c_lock);
            hud_fill_rect(hud->fb, fb_w, fb_h, tx + br - 6, ty + br - 1, 7, 2, c_lock);
            hud_fill_rect(hud->fb, fb_w, fb_h, tx + br - 1, ty + br - 6, 2, 7, c_lock);

            int friendly = 0;
            const char *name = pc->target.kind == OW_AIM_PLAYER ? hud_target_name(sim, &friendly) : NULL;
            if (name == NULL) name = tu != NULL && tu->name[0] ? tu->name : pc->target.kind == OW_AIM_PLAYER ? "PLAYER" : "HOSTILE";

            snprintf(line, sizeof(line), "%s %dm", name, (int)(tdist / 32.0f));
            hud_draw_text(hud, tx - br, ty - br - 12, line, c_lock, 18);
            if (tu != NULL && tu->max_hp > 0) {
                int32_t hw = (tu->hp * (br * 2)) / tu->max_hp;
                if (hw < 0) hw = 0;
                if (hw > br * 2) hw = br * 2;
                hud_fill_rect(hud->fb, fb_w, fb_h, tx - br, ty + br + 4, hw, 3, c_lock);
            }
        }
    }
    if (sim->squad_menu) {
        hud_draw_quad_alpha(hud, ren, 28.0f * (float)fb_w / 640.0f, 50.0f * (float)fb_h / 480.0f, 200.0f,
                            126.0f * (float)fb_h / 480.0f, panel_bg);
        hud_squad_menu(hud, sim, c_gold);
    }

    /* 6. Mission Radio Log & MP Chat Overlay */
    {
        int32_t y_msg = fb_h - 110;
        int32_t top = sim->mission_result == OW_MISSION_VICTORY || sim->mission_result == OW_MISSION_FAILED ||
                      sim->mission_result == OW_MISSION_PLAYER_DEAD ? 82 : 52;
        if (!points) { /* they are in that place */
            top += 13 * hud_talk(hud, shell, 12, 54, 13, (fb_w - (fb_w >= 1000 ? 192 : 156)) / 8);
            hud_radio(hud, sim, ren, sim->squad_menu ? fb_h - 186 : top);
        }
        if (ow_shell_draft(shell, NULL) != NULL) {
            hud_draw_quad_alpha(hud, ren, 8.0f, (float)y_msg, 420.0f, 18.0f, panel_bg);
            hud_frame(hud->fb, fb_w, fb_h, 8, y_msg, 420, 18, c_gold, c_hi);
            hud_draft(hud, shell, 14, y_msg + 5, 50, c_gold);
        }
    }

    /* 7. Mission Complete / Failed Banner */
    if (sim->mission_result == OW_MISSION_VICTORY) {
        int32_t bx = fb_w / 2 - 110;
        hud_draw_quad_alpha(hud, ren, (float)bx, 50.0f, 220.0f, 26.0f, panel_bg);
        hud_frame(hud->fb, fb_w, fb_h, bx, 50, 220, 26, c_gold, c_hi);
        hud_draw_text(hud, bx + 28, 59, "MISSION ACCOMPLISHED", c_gold, 22);
    } else if (sim->mission_result == OW_MISSION_FAILED || sim->mission_result == OW_MISSION_PLAYER_DEAD) {
        int32_t bx = fb_w / 2 - 96;
        hud_draw_quad_alpha(hud, ren, (float)bx, 50.0f, 192.0f, 26.0f, panel_bg);
        hud_frame(hud->fb, fb_w, fb_h, bx, 50, 192, 26, c_red, c_lo);
        hud_draw_text(hud, bx + 36, 59, "MISSION FAILED", c_red, 16);
    }

    if (sim->peers != NULL && sim->peers->waits)
        hud_draw_text(hud, fb_w / 2 - 100, fb_h / 2 - 30, "PRESS A KEY TO COME BACK", c_gold, 25);

    /* 8. The points of a network game (N), the best one first */
    if (points) {
        const int32_t w = 6 * 84 + 24, x = (fb_w - w) / 2, y = 60;
        const hud_table t = {x + 12, y + 10, 84, 15, c_gold, c_txt, hud_rgb565(120, 120, 120)};
        int32_t rows = 1 + 2 * (sim->peers->set.mode >= OW_MP_MODE_TEAM_WAR);
        uint32_t i;
        for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) rows += sim->peers->set.there[i] != 0u;
        hud_draw_quad_alpha(hud, ren, (float)x, (float)y, (float)w, (float)(rows * 15 + 16), panel_bg);
        hud_frame(hud->fb, fb_w, fb_h, x, y, w, rows * 15 + 16, c_gold, c_hi);
        (void)hud_table_draw(hud, sim, &t, 1);
    }

    if (ren != NULL) ow_renderer_upload_2d_rgb565(ren, hud->fb, fb_w, fb_h, fb_w * 2, 1);
    return 1;
}

int ow_hud_render(ow_hud *hud, const ow_sim *sim, const ow_shell *shell,
                  ow_renderer *ren, int fb_w, int fb_h)
{
    return hud_render(hud, sim, shell, ren, fb_w, fb_h, 0);
}

const uint16_t *ow_hud_software(ow_hud *hud, const ow_sim *sim, const ow_shell *shell,
                                const ow_classic *software, int hidden)
{
    int ok;
    if (hud == NULL || software == NULL || software->shown == NULL) return NULL;
    hud->software = software;
    ok = hud_render(hud, sim, shell, NULL, OW_SCENE_WIDTH, 480, hidden);
    hud->software = NULL;
    return ok ? hud->fb : NULL;
}

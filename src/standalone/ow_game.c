#include "standalone/ow_game.h"

#include "platform/ow_dik_map.h"
#include "platform/ow_rebind.h"
#include "renderer/ow_visual_mode.h"
#include "standalone/ow_classic.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_dpc_walk.h"
#include "standalone/ow_net_proto.h"
#include "standalone/ow_render_scene.h"
#include "standalone/ow_shell.h"
#include "standalone/ow_campaign.h"
#include "standalone/ow_unit_actors.h"
#include "standalone/ow_updater.h"
#include "vfs/ow_asset_setup.h"

#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
#include "platform/ow_platform.h"
#include "renderer/ow_renderer.h"
#include "renderer/ow_2d_layer.h"
#include "renderer/ow_tex_cache.h"
#if defined(OW_STANDALONE_HAVE_SDL3GPU) && OW_STANDALONE_HAVE_SDL3GPU
#include "renderer/sdl3gpu/ow_sdl3gpu_backend.h"
#endif
#endif

#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
#include "audio/ow_audio.h"
#endif

#if defined(OW_STANDALONE_HAVE_INPUT) && OW_STANDALONE_HAVE_INPUT
#include "platform/ow_input.h"
#endif

#if defined(OW_STANDALONE_HAVE_NET) && OW_STANDALONE_HAVE_NET
#include "net/ow_net_transport.h"
#endif

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef OW_PI_F
#define OW_PI_F 3.14159265358979323846f
/* The game's units.ff has 59 models, and they are kept from mission to mission */
#define OW_GAME_MAX_MODELS 128u
#define OW_GAME_MAX_MODEL_FILES 8u
#endif

struct ow_game {
    ow_game_config     cfg;
    char               game_dir[OW_PHASE3_PATH_CAP];
    char               game_iso[OW_PHASE3_PATH_CAP];
    char               overlay_dir[OW_PHASE3_PATH_CAP];
    char               renderer_pref[32];
    char               net_backend[32];
    char               net_signal_url[OW_PHASE3_PATH_CAP];
    char               net_lobby_url[OW_PHASE3_PATH_CAP];
    char               net_callsign[64];
    char               tex_dump_dir[OW_PHASE3_PATH_CAP];
    char               tex_pack_dir[OW_PHASE3_PATH_CAP];
    char               sfx_dump_dir[OW_PHASE3_PATH_CAP];
    char               sfx_pack_dir[OW_PHASE3_PATH_CAP];
    char               music_dir[OW_PHASE3_PATH_CAP];
    char               input_config_path[OW_PHASE3_PATH_CAP];

    ow_vfs            *vfs;
    ow_pe_string_table *res_strings;
    ow_asset_archives  archives;
    /* One collision scene per distinct units.ff slice, shared by squads. */
    struct {
        const uint8_t *data;
        uint32_t length;
        ow_dpc_scene *model;
    } actor_cache[OW_GAME_MAX_MODELS];
    uint32_t actor_cache_count;
    /* The files of a mission that lie in structs/ by themselves, the flags and the ball */
    struct {
        char     name[OW_MIS_LABEL_CAP];
        uint8_t *data, *textures;
        size_t   length;
    } model_file[OW_GAME_MAX_MODEL_FILES];
    ow_mml_list        mml;
    int                has_mml;
    ow_spt_screen      main_menu_spt;
    int                has_main_spt;
    char               briefing_text[2048];
    uint8_t            font_8x8[2048];
    int                has_font;

    ow_sim             sim;
    ow_tpc_bank        tpc;
    int                has_tpc;
    ow_mc_motion       walk_motion;
    ow_mc_motion       suit_motion[2][30];
    int                has_walk_motion;

    ow_visual_switches visual;
    int32_t            visual_mode;
    int32_t            hud_style;
    uint32_t           detail_level;
    uint32_t           fog_enabled;
    int                hide_hud;
    int                has_camera_override;
    float              cam_override_eye[3];
    float              cam_override_target[3];
    float              cam_override_up[3];
    ow_p3_atmosphere   active_atmo;
    int                has_active_atmo;
    ow_dpc_eval_stats  last_render_stats;
    int                has_last_render_stats;
    float              last_zfar;
    int                quit_requested;
    int                audio_muted;
    int                textures_uploaded;
    uint8_t            prev_dik[256];
    uint8_t            taken_dik[256]; /* down, and taken by a menu or the chat */
    ow_game_controls   controls;
    float              mouse_rest[2];  /* less than a count of it */
    uint32_t           taken_buttons;  /* of the mouse, as with the keys */
    int32_t            wheel;          /* notches that have not taken a weapon yet */
    int                wheel_turned;   /* the last frame has had one */
    int32_t            menu_at[2];     /* where a menu has last had the pointer */
    uint32_t           menu_buttons;   /* and which of its buttons were down */
    uint32_t           rest_us;        /* less than a millisecond, for what goes by those */

    /* Stage 2 modular subsystems (NULL or no-op stubs in Wave 0) */
    ow_render_scene   *render_scene;
    ow_classic        *classic;
    ow_audio_bridge   *audio_bridge;
    ow_shell          *shell;
    ow_hud            *hud;
    ow_net_session    *net_session;
    ow_updater        *updater;

#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    ow_renderer       *renderer;
    uint16_t          *hud_rgb565;
    int32_t            hud_w;
    int32_t            hud_h;
#endif
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    ow_audio_ctx      *audio;
#endif
#if defined(OW_STANDALONE_HAVE_INPUT) && OW_STANDALONE_HAVE_INPUT
    ow_input_ctx      *input;
#endif
#if defined(OW_STANDALONE_HAVE_NET) && OW_STANDALONE_HAVE_NET
    ow_net_transport  *net;
    int                net_connected;
#endif
};

static void copy_str(char *dst, size_t cap, const char *src)
{
    size_t len;
    if (dst == NULL || cap == 0u) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    len = strlen(src);
    if (len >= cap) len = cap - 1u;
    if (len > 0u) memcpy(dst, src, len);
    dst[len] = '\0';
}

static int ci_eq(const char *a, const char *b)
{
    if (a == NULL || b == NULL) return 0;
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

int ow_parse_visual_mode_str(const char *s, int32_t *out_mode)
{
    if (s == NULL || out_mode == NULL) return -1;
    if (ci_eq(s, "classic_sw") || ci_eq(s, "classic") ||
        ci_eq(s, "sw") || ci_eq(s, "software")) {
        *out_mode = OW_VMODE_CLASSIC_SW;
        return 0;
    }
    if (ci_eq(s, "classic_d3d") || ci_eq(s, "classic_filtered") ||
        ci_eq(s, "d3d") || ci_eq(s, "direct3d")) {
        *out_mode = OW_VMODE_CLASSIC_D3D;
        return 0;
    }
    if (ci_eq(s, "enhanced") || ci_eq(s, "enh")) {
        *out_mode = OW_VMODE_ENHANCED;
        return 0;
    }
    return -1;
}

const char *ow_visual_mode_name(int32_t mode)
{
    if (mode == OW_VMODE_CLASSIC_SW) return "classic_sw";
    if (mode == OW_VMODE_ENHANCED)   return "enhanced";
    return "classic_d3d";
}

int ow_parse_hud_style_str(const char *s, int32_t *out_style)
{
    if (s == NULL || out_style == NULL) return -1;
    if (ci_eq(s, "auto") || ci_eq(s, "default")) {
        *out_style = OW_HUD_STYLE_AUTO;
        return 0;
    }
    if (ci_eq(s, "classic") || ci_eq(s, "original")) {
        *out_style = OW_HUD_STYLE_CLASSIC;
        return 0;
    }
    if (ci_eq(s, "enhanced") || ci_eq(s, "modern")) {
        *out_style = OW_HUD_STYLE_ENHANCED;
        return 0;
    }
    return -1;
}

const char *ow_hud_style_name(int32_t style)
{
    if (style == OW_HUD_STYLE_CLASSIC)  return "classic";
    if (style == OW_HUD_STYLE_ENHANCED) return "enhanced";
    return "auto";
}

int ow_parse_detail_level_str(const char *s, int32_t *out_detail)
{
    if (s == NULL || out_detail == NULL) return -1;
    if (ci_eq(s, "0") || ci_eq(s, "low")) {
        *out_detail = (int32_t)OW_DETAIL_LOW;
        return 0;
    }
    if (ci_eq(s, "1") || ci_eq(s, "med") || ci_eq(s, "medium")) {
        *out_detail = (int32_t)OW_DETAIL_MEDIUM;
        return 0;
    }
    if (ci_eq(s, "2") || ci_eq(s, "high")) {
        *out_detail = (int32_t)OW_DETAIL_HIGH;
        return 0;
    }
    return -1;
}

const char *ow_detail_level_name(int32_t detail_level)
{
    if (detail_level <= (int32_t)OW_DETAIL_LOW)    return "low";
    if (detail_level == (int32_t)OW_DETAIL_MEDIUM) return "medium";
    return "high";
}

static void game_compute_active_atmo(const ow_game *g,
                                     ow_p3_atmosphere *out_atmo,
                                     float *out_zfar)
{
    uint32_t root_shift = (g->sim.has_dpc && g->sim.dpc.root_shift <= 12u)
                        ? g->sim.dpc.root_shift : 5u;
    float zfar;

    if (g->sim.loaded) {
        /* The fog of a place is as far away at every level of detail (0x42FBA1) */
        const ow_body_camera *cam = &g->sim.camera;
        const int own = cam->reach > 0;
        ow_atmosphere_build_mis(out_atmo,
                                g->sim.mission.atmo_raw.fog_on,
                                g->fog_enabled,
                                own ? (uint32_t)OW_DETAIL_HIGH : g->detail_level,
                                g->sim.mission.atmo_raw.fog_rgb,
                                g->sim.mission.atmo_raw.background_rgb,
                                own ? (uint32_t)cam->fog : g->sim.mission.atmo_raw.fog_range,
                                own ? (uint32_t)cam->reach : g->sim.mission.atmo_raw.clip_range,
                                g->sim.mission.atmo_raw.fog_power,
                                root_shift);
        out_atmo->detail_level = g->detail_level;
        if (g->visual_mode == OW_VMODE_ENHANCED) {
            /* Enhanced mode: scale fog with detail level while extending far clip
             * cleanly for widescreen/high-res visibility. */
            zfar = out_atmo->clip_range * 2.0f;
            if (zfar < 64000.0f) zfar = 64000.0f;
        } else {
            /* Classic modes (classic_sw / classic_d3d): obey exact detail-scaled
             * .MIS clip_range matching 0x46D7A8/0x46D844/0x46D8D8 & 0x4D4DEC. */
            zfar = (g->sim.mission.atmo_raw.clip_range > 0u)
                 ? out_atmo->clip_range
                 : 32000.0f;
        }
    } else {
        ow_atmosphere_build(out_atmo, 0u, g->detail_level, NULL, NULL, 1000.0f * 32.0f, 1000.0f * 32.0f, NULL);
        zfar = 32000.0f;
    }

    if (out_zfar != NULL) {
        *out_zfar = zfar;
    }
}

void ow_game_camera(const ow_game *g, ow_camera *cam)
{
    /* The original's display leaves the picture what is above its panel. */
    const int panel = !g->hide_hud && g->hud != NULL && ow_game_effective_hud_style(g) == OW_HUD_STYLE_CLASSIC;
    ow_p3_atmosphere atmo;
    int32_t pos[3], axes[9];
    float zfar;
    memset(cam, 0, sizeof *cam);
    if (g->has_camera_override) {
        ow_camera_aim(cam, g->cam_override_eye, g->cam_override_target, g->cam_override_up);
    } else {
        ow_sim_camera(&g->sim, pos, axes);
        ow_camera_take(cam, pos, axes);
    }
    game_compute_active_atmo(g, &atmo, &zfar);
    ow_camera_lens(cam, g->visual.width > 0 ? g->visual.width : 640, g->visual.height > 0 ? g->visual.height : 480,
                   g->visual.wide_fov != 0, panel ? OW_CAMERA_ABOVE_PANEL : 1.0f);
    /* Keep the third person pilot above the tactical tray. Reticle and
     * route projection use this same lens. Leave inspection cameras alone. */
    if (!panel && !g->hide_hud && g->hud && !g->has_camera_override &&
        g->visual_mode == OW_VMODE_ENHANCED &&
        (g->sim.camera.view == OW_VIEW_NEAR || g->sim.camera.view == OW_VIEW_FAR)) {
        const float tray = 90.0f * ow_camera_hud_scale(cam->width, cam->height);
        cam->middle = fminf(0.365f, fmaxf(1.0f - OW_CAMERA_ABOVE_PANEL, 2.0f * tray / (float)cam->height));
    }
    ow_camera_matrix(cam, 16.0f, zfar);
}

static void resolve_visual_switches(int32_t mode, int32_t w, int32_t h, ow_visual_switches *out)
{
    if (mode == OW_VMODE_CLASSIC_SW) {
        ow_visual_preset_classic_sw(out);
    } else if (mode == OW_VMODE_ENHANCED) {
        ow_visual_preset_enhanced(out, w, h);
    } else {
        ow_visual_preset_classic_d3d(out);
    }
    if (w >= 320 && h >= 200) {
        out->width  = w;
        out->height = h;
    }
}

void ow_game_config_defaults(ow_game_config *cfg)
{
    if (cfg == NULL) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->renderer_name = "gl3";
    cfg->visual_mode   = OW_VMODE_CLASSIC_D3D;
    cfg->headless      = 0;
    cfg->offscreen     = 0;
    cfg->enable_audio  = 1;
    cfg->enable_input  = 1;
    cfg->net_backend   = "none";
    cfg->net_callsign  = "Pilot";
    cfg->mp_mode       = -1;
    cfg->suit_class    = -1;
    cfg->detail_level  = (int32_t)OW_DETAIL_HIGH;
    cfg->fog_enabled   = 1;
    cfg->hide_hud      = 0;
    cfg->hud_style     = OW_HUD_STYLE_AUTO;
    ow_game_get_controls(NULL, &cfg->controls);
}

/* The hierarchy needs the detail setting when the next update collects
 * the scene, before the first request to draw it. */
static void game_software_settings(ow_game *game)
{
    if (game->classic != NULL) {
        ow_mesh_frame *f = &game->classic->scene.frame;
        f->reduction = (uint8_t)((uint32_t)OW_DETAIL_HIGH - game->detail_level);
        f->fog_disabled = (uint8_t)!game->fog_enabled;
    }
}

static int game_has_scene(const ow_game *g)
{
    return g != NULL && g->classic != NULL && g->sim.picture.scene == &g->classic->scene &&
           g->sim.loaded && g->sim.has_dpc && g->sim.tick != 0u &&
           g->sim.picture.level.raw != NULL && g->classic->scene.frame.turns != NULL;
}

const uint16_t *ow_game_software_view(ow_game *g, uint64_t water_time_us, int cockpit)
{
    return game_has_scene(g) ? ow_classic_draw_frame(g->classic, &g->sim, water_time_us, cockpit) : NULL;
}

ow_classic *ow_game_hard_view(ow_game *g, uint64_t water_time_us)
{
    return game_has_scene(g) && ow_classic_hard(g->classic, &g->sim, water_time_us) ? g->classic : NULL;
}

#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER

/* ---------------------------------------------------------------------------
 * 3D Camera Math, Dynamic Markers & 2D RGB565 HUD Overlay
 * --------------------------------------------------------------------------- */

static uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((uint16_t)(r >> 3) << 11u) |
                      ((uint16_t)(g >> 2) << 5u) |
                      ((uint16_t)(b >> 3)));
}

static void hud_fill_rect(uint16_t *fb, int32_t fw, int32_t fh,
                          int32_t x, int32_t y, int32_t w, int32_t h, uint16_t col)
{
    int32_t yy, xx;
    for (yy = y; yy < y + h; yy++) {
        if (yy < 0 || yy >= fh) continue;
        for (xx = x; xx < x + w; xx++) {
            if (xx < 0 || xx >= fw) continue;
            fb[yy * fw + xx] = col;
        }
    }
}

static void hud_draw_char(const ow_game *g, uint16_t *fb, int32_t fw, int32_t fh,
                          int32_t x, int32_t y, unsigned char ch, uint16_t col)
{
    int row, col_bit;
    if (g->has_font) {
        const uint8_t *glyph = &g->font_8x8[(size_t)ch * 8u];
        for (row = 0; row < 8; row++) {
            int32_t py = y + row;
            if (py < 0 || py >= fh) continue;
            for (col_bit = 0; col_bit < 8; col_bit++) {
                if ((glyph[row] & (uint8_t)(1u << col_bit)) != 0u) {
                    int32_t px = x + col_bit;
                    if (px >= 0 && px < fw) {
                        fb[py * fw + px] = col;
                    }
                }
            }
        }
    } else if (ch != ' ') {
        /* Compact fallback block glyph when vga8x8.fnt is absent */
        hud_fill_rect(fb, fw, fh, x + 1, y + 1, 5, 6, col);
    }
}

static void hud_draw_text(const ow_game *g, uint16_t *fb, int32_t fw, int32_t fh,
                          int32_t x, int32_t y, const char *s, uint16_t col)
{
    int32_t cx = x;
    if (s == NULL) return;
    while (*s != '\0') {
        hud_draw_char(g, fb, fw, fh, cx, y, (unsigned char)*s, col);
        cx += 8;
        s++;
    }
}

static void draw_marker_box(ow_renderer *ren, const float center[3], float half_xy, float half_z,
                            const uint8_t rgba[4], const float eye[3])
{
    static const uint32_t idx[36] = {
        0,1,2, 0,2,3,  4,6,5, 4,7,6,
        0,4,5, 0,5,1,  1,5,6, 1,6,2,
        2,6,7, 2,7,3,  3,7,4, 3,4,0
    };
    ow_gpu_vertex v[8];
    ow_draw_state st;
    float dx = center[0] - eye[0];
    float dy = center[1] - eye[1];
    float dz = center[2] - eye[2];
    float dist = sqrtf(dx * dx + dy * dy + dz * dz);
    int i;

    for (i = 0; i < 8; i++) {
        v[i].x = center[0] + ((i == 1 || i == 2 || i == 5 || i == 6) ? half_xy : -half_xy);
        v[i].y = center[1] + ((i == 2 || i == 3 || i == 6 || i == 7) ? half_xy : -half_xy);
        v[i].z = center[2] + ((i >= 4) ? half_z : -half_z);
        v[i].w = 1.0f;
        v[i].u = 0.0f;
        v[i].v = 0.0f;
        memcpy(v[i].rgba, rgba, 4u);
        v[i].view_dist = dist;
    }

    memset(&st, 0, sizeof(st));
    st.texture_slot = -1;
    st.blend_mode   = OW_BLEND_OPAQUE;
    st.fog_enabled  = 1u;
    st.primitive    = OW_PRIM_TRIANGLES;
    st.depth_test   = 1u;
    st.depth_write  = 1u;
    (void)ow_renderer_draw_primitives(ren, v, 8u, idx, 36u, &st);
}

static void game_upload_textures(ow_game *g)
{
    uint32_t i;
    if (g->renderer == NULL || !g->has_tpc) return;
    ow_renderer_clear_textures(g->renderer);
    for (i = 0u; i < g->tpc.count; i++) {
        (void)ow_renderer_upload_texture(g->renderer, i, &g->tpc.tex[i]);
    }
    g->textures_uploaded = 1;
}

static void game_render_hud(ow_game *g)
{
    int32_t w = g->visual.width > 0 ? g->visual.width : 640;
    int32_t h = g->visual.height > 0 ? g->visual.height : 480;
    char line[160];
    uint16_t c_bg, c_hp, c_ar, c_txt, c_hi, c_cross;

    if (g->renderer == NULL) return;
    if (g->hud_rgb565 == NULL || g->hud_w != w || g->hud_h != h) {
        free(g->hud_rgb565);
        g->hud_rgb565 = (uint16_t *)calloc((size_t)w * (size_t)h, sizeof(uint16_t));
        if (g->hud_rgb565 == NULL) return;
        g->hud_w = w;
        g->hud_h = h;
    } else {
        memset(g->hud_rgb565, 0, (size_t)w * (size_t)h * sizeof(uint16_t));
    }

    c_bg    = rgb565(12, 24, 18);
    c_hp    = rgb565(64, 232, 96);
    c_ar    = rgb565(64, 180, 248);
    c_txt   = rgb565(180, 255, 192);
    c_hi    = rgb565(255, 224, 96);
    c_cross = rgb565(96, 255, 128);

    /* Top tactical bar */
    hud_fill_rect(g->hud_rgb565, w, h, 8, 8, w - 16, 22, c_bg);
    snprintf(line, sizeof(line), "OPENOUTWARS [%s] %s  T:%lu  POS:(%d,%d,%d)",
             ow_visual_mode_name(g->visual_mode),
             g->sim.mission_name[0] ? g->sim.mission_name : "NO MISSION",
             (unsigned long)g->sim.tick,
             (int)g->sim.player.pos[0],
             (int)g->sim.player.pos[1],
             (int)g->sim.player.pos[2]);
    hud_draw_text(g, g->hud_rgb565, w, h, 14, 15, line, c_txt);

    /* Bottom HP & Armor bars */
    hud_fill_rect(g->hud_rgb565, w, h, 8, h - 38, 220, 30, c_bg);
    {
        int32_t hp_w = (g->sim.player.max_hp > 0)
                     ? (g->sim.player.hp * 100 / g->sim.player.max_hp) : 0;
        int32_t ar_w = (g->sim.player.max_armor > 0)
                     ? (g->sim.player.armor * 100 / g->sim.player.max_armor) : 0;
        if (hp_w < 0) hp_w = 0;
        if (ar_w < 0) ar_w = 0;
        hud_draw_text(g, g->hud_rgb565, w, h, 14, h - 32, "HP", c_hp);
        hud_fill_rect(g->hud_rgb565, w, h, 38, h - 32, hp_w, 8, c_hp);
        hud_draw_text(g, g->hud_rgb565, w, h, 14, h - 20, "AR", c_ar);
        hud_fill_rect(g->hud_rgb565, w, h, 38, h - 20, ar_w, 8, c_ar);
    }

    /* Mission countdown / status */
    if (g->sim.mission_result == OW_MISSION_VICTORY) {
        hud_fill_rect(g->hud_rgb565, w, h, w / 2 - 90, 40, 180, 22, c_bg);
        hud_draw_text(g, g->hud_rgb565, w, h, w / 2 - 64, 47, "MISSION COMPLETE", c_hi);
    } else if (g->sim.mission_result == OW_MISSION_FAILED || g->sim.mission_result == OW_MISSION_PLAYER_DEAD) {
        hud_fill_rect(g->hud_rgb565, w, h, w / 2 - 80, 40, 160, 22, c_bg);
        hud_draw_text(g, g->hud_rgb565, w, h, w / 2 - 56, 47, "MISSION FAILED", rgb565(255, 80, 80));
    } else if (g->sim.countdown_active) {
        long sec = (long)(g->sim.countdown_remaining_us / 1000000);
        snprintf(line, sizeof(line), "TIMER %02ld:%02ld", sec / 60, sec % 60);
        hud_fill_rect(g->hud_rgb565, w, h, w - 132, 36, 124, 20, c_bg);
        hud_draw_text(g, g->hud_rgb565, w, h, w - 124, 42, line, c_hi);
    }

    /* Latest radio message */
    if (g->sim.text_log_count > g->sim.text_gone) {
        const char *msg = g->sim.text_log[g->sim.text_log_count - 1u];
        hud_fill_rect(g->hud_rgb565, w, h, 8, h - 62, w - 16, 18, c_bg);
        hud_draw_text(g, g->hud_rgb565, w, h, 14, h - 57, msg, c_hi);
    }

    /* Center crosshair */
    hud_fill_rect(g->hud_rgb565, w, h, w / 2 - 8, h / 2, 6, 1, c_cross);
    hud_fill_rect(g->hud_rgb565, w, h, w / 2 + 3, h / 2, 6, 1, c_cross);
    hud_fill_rect(g->hud_rgb565, w, h, w / 2, h / 2 - 8, 1, 6, c_cross);
    hud_fill_rect(g->hud_rgb565, w, h, w / 2, h / 2 + 3, 1, 6, c_cross);

    ow_renderer_upload_2d_rgb565(g->renderer, g->hud_rgb565, w, h, w * 2, 1);
}

static void update_batch_view_dist(ow_dpc_batch *b, const float eye[3])
{
    uint32_t i;
    for (i = 0u; i < b->vcount; i++) {
        float dx = b->verts[i].x - eye[0];
        float dy = b->verts[i].y - eye[1];
        float dz = b->verts[i].z - eye[2];
        b->verts[i].view_dist = sqrtf(dx * dx + dy * dy + dz * dz);
    }
}

static void game_draw_dpc_fallback(ow_game *g, const ow_camera *cam)
{
    const float *eye = cam->eye;
    ow_draw_state st;
    uint32_t i;

    memset(&st, 0, sizeof(st));
    st.fog_enabled     = 1u;
    st.is_screen_space = 0u;
    st.primitive       = OW_PRIM_TRIANGLES;
    st.wrap_uv         = 1u;
    st.depth_test      = 1u;
    st.depth_write     = 1u;

    if (g->sim.dpc.sg_node_count > 0u) {
        ow_dpc_eval_options opts;
        ow_dpc_draw_instance stack_inst[512];
        ow_dpc_draw_instance *inst = stack_inst;
        uint32_t cap = 512u;
        int32_t count, ii;
        int is_classic = (g->visual_mode != OW_VMODE_ENHANCED);
        const float *fwd = cam->front;
        ow_gpu_vertex *vbuf = NULL;
        uint32_t vcap = 0u;

        memset(&opts, 0, sizeof(opts));
        opts.cam_pos[0]   = (int32_t)lroundf(eye[0]);
        opts.cam_pos[1]   = (int32_t)lroundf(eye[1]);
        opts.cam_pos[2]   = (int32_t)lroundf(eye[2]);
        opts.cam_fwd[0]   = fwd[0];
        opts.cam_fwd[1]   = fwd[1];
        opts.cam_fwd[2]   = fwd[2];
        opts.use_cam_fwd  = 1;
        opts.detail_level = g->detail_level;
        opts.use_switches = 1;
        opts.clip_range   = is_classic ? cam->zfar : 0.0f;

        count = ow_dpc_eval_frame(&g->sim.dpc, &opts, inst, cap, &g->last_render_stats);
        g->has_last_render_stats = (count >= 0) ? 1 : 0;
        if (count > (int32_t)cap) {
            inst = (ow_dpc_draw_instance *)malloc((size_t)count * sizeof(ow_dpc_draw_instance));
            if (inst != NULL) {
                cap = (uint32_t)count;
                count = ow_dpc_eval_frame(&g->sim.dpc, &opts, inst, cap, &g->last_render_stats);
            } else {
                inst = stack_inst;
                count = (int32_t)cap;
            }
        }
        for (ii = 0; ii < count; ii++) {
            int32_t midx = inst[ii].mesh_index;
            uint32_t pi;
            if (midx < 0 || (uint32_t)midx >= g->sim.dpc.sg_mesh_count) continue;
            for (pi = 0u; pi < g->sim.dpc.sg_meshes[midx].part_count; pi++) {
                const ow_dpc_mesh_part *part = &g->sim.dpc.sg_meshes[midx].parts[pi];
                uint32_t vcount;
                if (part->vcount == 0u || part->icount == 0u) continue;
                if (part->vcount > vcap) {
                    ow_gpu_vertex *nv = (ow_gpu_vertex *)realloc(
                        vbuf, (size_t)part->vcount * sizeof(ow_gpu_vertex));
                    if (nv == NULL) continue;
                    vbuf = nv;
                    vcap = part->vcount;
                }
                vcount = ow_dpc_transform_mesh_part(part, &inst[ii].rot[0][0], inst[ii].move, inst[ii].scale,
                                                    eye, fwd, is_classic, vbuf);
                if (vcount == 0u) continue;
                st.texture_slot = part->tex_slot;
                st.blend_mode   = part->blend_mode;
                st.wrap_uv      = part->wrap_uv;
                st.fog_enabled  = part->fog_disable ? 0u : 1u;
                (void)ow_renderer_draw_primitives(g->renderer, vbuf, vcount, part->indices, vcount, &st);
            }
            for (pi = 0u; pi < g->sim.dpc.sg_meshes[midx].sprite_count; pi++) {
                static const uint32_t k_qidx[6] = { 0u, 1u, 2u, 0u, 2u, 3u };
                const ow_dpc_sprite *sp = &g->sim.dpc.sg_meshes[midx].sprites[pi];
                ow_gpu_vertex qv[4];
                if (!ow_dpc_transform_sprite(sp, &inst[ii].rot[0][0], inst[ii].move, inst[ii].scale,
                                             eye, fwd, cam->top, is_classic, qv)) {
                    continue;
                }
                st.texture_slot = sp->tex_slot;
                st.blend_mode   = sp->blend_mode;
                st.wrap_uv      = sp->wrap_uv;
                st.fog_enabled  = sp->fog_disable ? 0u : 1u;
                (void)ow_renderer_draw_primitives(g->renderer, qv, 4u, k_qidx, 6u, &st);
            }
        }
        free(vbuf);
        if (inst != stack_inst) free(inst);
        return;
    }

    if (g->sim.dpc.untextured.icount > 0u) {
        update_batch_view_dist(&g->sim.dpc.untextured, eye);
        st.texture_slot = -1;
        st.blend_mode   = OW_BLEND_OPAQUE;
        (void)ow_renderer_draw_primitives(g->renderer,
                                          g->sim.dpc.untextured.verts,
                                          g->sim.dpc.untextured.vcount,
                                          g->sim.dpc.untextured.indices,
                                          g->sim.dpc.untextured.icount, &st);
    }
    for (i = 0u; i < OW_RENDERER_MAX_TEXTURES; i++) {
        ow_dpc_batch *b = &g->sim.dpc.textured[i];
        if (b->icount == 0u) continue;
        update_batch_view_dist(b, eye);
        st.texture_slot = (int32_t)i;
        st.blend_mode   = b->blend_mode;
        st.wrap_uv      = b->wrap_uv;
        (void)ow_renderer_draw_primitives(g->renderer,
                                          b->verts, b->vcount,
                                          b->indices, b->icount, &st);
    }
}

/* ow_picture_step has already gathered the scene, including all the parts
 * that advance the simulation's random stream. Present it without another
 * update. A custom inspection camera or a map without a scene still uses
 * the general renderer. */
static const uint16_t *game_software_frame(ow_game *g, const ow_camera *cam)
{
    const uint16_t *pixels;
    if (g->visual_mode != OW_VMODE_CLASSIC_SW || g->has_camera_override || g->hud == NULL) return NULL;
    ow_hud_set_visual_mode(g->hud, g->visual_mode);
    ow_hud_set_style(g->hud, g->hud_style);
    pixels = ow_game_software_view(g, g->sim.sim_time_us,
                                   !g->hide_hud && ow_hud_effective_style(g->hud) == OW_HUD_STYLE_CLASSIC);
    if (pixels == NULL) return NULL;
    g->has_last_render_stats = 0;
    ow_hud_set_res_strings(g->hud, g->res_strings);
    ow_hud_set_camera(g->hud, cam);
    return ow_hud_software(g->hud, &g->sim, g->shell, g->classic, g->hide_hud);
}

/* The scene as the original's Direct3D path has it, and over it the cockpit of
 * the software renderer, for both have the same one. At another shape than 4 to
 * 3 the general renderer goes on, and another HUD draws itself as it does there. */
static int game_hard_panel(const ow_game *g)
{
    return !g->hide_hud && ow_hud_effective_style(g->hud) == OW_HUD_STYLE_CLASSIC;
}

static int game_hard_scene(ow_game *g, int width, int height)
{
    if (g->visual_mode != OW_VMODE_CLASSIC_D3D || g->hud == NULL || width * 3 != height * 4) return 0;
    ow_hud_set_visual_mode(g->hud, g->visual_mode);
    ow_hud_set_style(g->hud, g->hud_style);
    return ow_render_scene_draw_hard(g->render_scene, g->classic, &g->sim, g->renderer, g->active_atmo.d3d_fog_end,
                                     game_hard_panel(g) ? 0 : (OW_PANEL_HEIGHT - OW_SCENE_HEIGHT) / 2, height);
}

static int game_hard_cockpit(ow_game *g)
{
    const uint16_t *over = NULL;
    if (game_hard_panel(g) && ow_classic_over(g->classic, &g->sim) != NULL)
        over = ow_hud_software(g->hud, &g->sim, g->shell, g->classic, 0);
    if (over == NULL) return 0;
    ow_renderer_upload_2d_rgb565(g->renderer, over, OW_SCENE_WIDTH, OW_PANEL_HEIGHT, OW_SCENE_WIDTH * 2, 1);
    return 1;
}

static uint32_t game_render_frame(ow_game *g, uint32_t dt_ms)
{
    float zfar = 32000.0f;
    ow_camera cam;
    const float *eye = cam.eye;
    uint32_t i;
    int collected = 0, hard = 0;
    int shell_active = (g->shell != NULL && ow_shell_is_active(g->shell));
    int in_shell_menu = (shell_active && ow_shell_get_screen(g->shell) != OW_SHELL_IN_GAME);
    int fb_w = (g->visual.width > 0) ? g->visual.width : 640;
    int fb_h = (g->visual.height > 0) ? g->visual.height : 480;

    if (g->renderer == NULL || (!g->sim.loaded && !in_shell_menu)) {
        return 0u;
    }
    /* Movie textures persist in both graphics backends. Discard the
     * previous overlay even when the next view takes the software path. */
    ow_renderer_clear_movie_overlay(g->renderer);
    if (in_shell_menu && ow_shell_get_screen(g->shell) == OW_SHELL_CINEMATIC) {
        ow_renderer_begin_frame(g->renderer);
        (void)ow_shell_render(g->shell, g, g->renderer, fb_w, fb_h);
        ow_renderer_end_frame(g->renderer);
        ow_renderer_present(g->renderer);
        return 0u;
    }
    game_compute_active_atmo(g, &g->active_atmo, &zfar);
    g->has_active_atmo = 1;
    g->last_zfar       = zfar;
    ow_game_camera(g, &cam);

    if (!in_shell_menu && fb_w == OW_SCENE_WIDTH && fb_h == OW_PANEL_HEIGHT) {
        const uint16_t *frame = game_software_frame(g, &cam);
        if (frame != NULL) {
            ow_renderer_begin_frame(g->renderer);
            ow_renderer_upload_2d_rgb565(g->renderer, frame, fb_w, fb_h, fb_w * 2, 0);
            ow_renderer_end_frame(g->renderer);
            ow_renderer_present(g->renderer);
            return 0u;
        }
    }
    if (g->sim.loaded) {
        ow_renderer_set_atmosphere(g->renderer, &g->active_atmo);
    }
    if (g->render_scene != NULL) {
        ow_render_scene_set_detail_level(g->render_scene, g->detail_level);
        ow_render_scene_set_visual_mode(g->render_scene, g->visual_mode);
        ow_render_scene_set_atmosphere(g->render_scene, &g->active_atmo);
    }
    ow_renderer_set_view_proj(g->renderer, cam.view_proj);
    ow_renderer_begin_frame(g->renderer);

    /* Pause dims the same scene the player was looking at. Changing the
     * rendering path here made actors and lighting jump behind the menu. */
    if ((!in_shell_menu || ow_shell_get_screen(g->shell) == OW_SHELL_PAUSE) &&
        g->sim.loaded && !g->has_camera_override &&
        g->visual_mode != OW_VMODE_CLASSIC_SW && g->classic != NULL && g->sim.tick != 0u) {
        hard = game_hard_scene(g, fb_w, fb_h);
        if (hard) ow_renderer_set_view_proj(g->renderer, cam.view_proj);
        collected = hard || (g->visual_mode == OW_VMODE_ENHANCED &&
                             ow_render_scene_draw_picture(g->render_scene, g->classic, &g->sim, g->renderer, &cam));
        /* The two views use different texture tables. Restore the free
         * camera's table only on switching back. */
        g->textures_uploaded = 0;
        g->has_last_render_stats = 0;
    }
    if (g->sim.loaded && !collected) {
        if (g->has_tpc && !g->textures_uploaded) game_upload_textures(g);
        if (ow_render_scene_draw_frame(g->render_scene, &g->sim, g->renderer, &cam, dt_ms)) {
            if (ow_render_scene_get_last_stats(g->render_scene, &g->last_render_stats)) {
                g->has_last_render_stats = 1;
            }
        } else {
            /* 1. World .DPC geometry (preserved per-frame scene graph or synthetic fallback) */
            if (g->sim.has_dpc) {
                game_draw_dpc_fallback(g, &cam);
            }

            /* 2. Active units */
            for (i = 0u; i < g->sim.unit_count; i++) {
                const ow_sim_unit *u = &g->sim.units[i];
                float c[3];
                uint8_t col[4];
                if (!u->active || !u->alive) continue;
                c[0] = (float)u->pos[0];
                c[1] = (float)u->pos[1];
                c[2] = (float)u->pos[2] + 64.0f;
                if (u->is_player || (int32_t)i == g->sim.player.unit_index) {
                    col[0] = 64u; col[1] = 220u; col[2] = 255u; col[3] = 255u;
                } else if (u->side == 0) {
                    col[0] = 64u; col[1] = 232u; col[2] = 112u; col[3] = 255u;
                } else if (u->side == 1) {
                    col[0] = 240u; col[1] = 72u; col[2] = 56u; col[3] = 255u;
                } else {
                    col[0] = 240u; col[1] = 216u; col[2] = 64u; col[3] = 255u;
                }
                draw_marker_box(g->renderer, c, 48.0f, 80.0f, col, eye);
            }

            /* 3. Pickups */
            for (i = 0u; i < g->sim.pickup_count; i++) {
                const ow_sim_pickup *pk = &g->sim.pickups[i];
                float c[3];
                static const uint8_t pk_col[4] = { 48u, 255u, 112u, 255u };
                if (!pk->active || pk->hidden) continue;
                c[0] = (float)pk->pos[0];
                c[1] = (float)pk->pos[1];
                c[2] = (float)pk->pos[2] + 32.0f;
                draw_marker_box(g->renderer, c, 28.0f, 28.0f, pk_col, eye);
            }

            /* 4. Visible Nav beacons */
            for (i = 0u; i < g->sim.mission.nav_count; i++) {
                const ow_mis_nav_point *np = &g->sim.mission.nav_points[i];
                float c[3];
                static const uint8_t nav_col[4] = { 64u, 240u, 255u, 255u };
                if ((np->flags & 1u) != 0u) continue;
                c[0] = (float)np->world_pos[0];
                c[1] = (float)np->world_pos[1];
                c[2] = (float)np->world_pos[2] + 120.0f;
                draw_marker_box(g->renderer, c, 24.0f, 120.0f, nav_col, eye);
            }
        }
    }

    /* 5. Stage 2 Shell UI or Tactical HUD overlay (suppressed when hide_hud is set) */
    if (in_shell_menu) {
        (void)ow_shell_render(g->shell, g, g->renderer, fb_w, fb_h);
    } else if (g->sim.loaded) {
        if (g->hud != NULL) {
            ow_hud_set_visual_mode(g->hud, g->visual_mode);
            ow_hud_set_style(g->hud, g->hud_style);
            ow_hud_set_res_strings(g->hud, g->res_strings);
            ow_hud_set_camera(g->hud, &cam);
        }
        if (g->hide_hud) {
            ow_renderer_clear_2d_overlay(g->renderer);
        } else if (hard && game_hard_cockpit(g)) {
            /* that is all */
        } else if (!ow_hud_render(g->hud, &g->sim, g->shell, g->renderer, fb_w, fb_h)) {
            game_render_hud(g);
        }
    }

    ow_renderer_end_frame(g->renderer);
    ow_renderer_present(g->renderer);
    return collected ? g->classic->list.count : 0u;
}

static int game_create_renderer(ow_game *g, const char *backend_name, int offscreen)
{
    ow_renderer_config rcfg;
    memset(&rcfg, 0, sizeof(rcfg));
    rcfg.visual       = g->visual;
    rcfg.offscreen    = offscreen ? 1 : 0;
    rcfg.window_w     = g->visual.width;
    rcfg.window_h     = g->visual.height;
    rcfg.title        = "OpenOutwars (64-bit Standalone)";
    rcfg.tex_dump_dir = g->tex_dump_dir[0] ? g->tex_dump_dir : NULL;
    rcfg.tex_pack_dir = g->tex_pack_dir[0] ? g->tex_pack_dir : NULL;

#if defined(OW_STANDALONE_HAVE_SDL3GPU) && OW_STANDALONE_HAVE_SDL3GPU
    if (backend_name != NULL && (ci_eq(backend_name, "sdl3gpu") || ci_eq(backend_name, "gpu"))) {
        if (ow_renderer_create_sdl3gpu(&rcfg, &g->renderer) == 0) {
            return 0;
        }
    }
#else
    (void)backend_name;
#endif
    return ow_renderer_create_gl3(&rcfg, &g->renderer);
}

#endif /* OW_STANDALONE_HAVE_RENDERER */

/* ---------------------------------------------------------------------------
 * Game Lifecycle & Asset Mounting
 * --------------------------------------------------------------------------- */

static void game_free_suit_motions(ow_game *game)
{
    for (int variant = 0; variant < 2; ++variant) {
        for (int slot = 0; slot < 30; ++slot)
            ow_mc_free(&game->suit_motion[variant][slot]);
    }
}

static void game_unmount_assets(ow_game *game)
{
    ow_sim_set_res_strings(&game->sim, NULL);
    if (game->hud != NULL) {
        ow_hud_set_res_strings(game->hud, NULL);
    }
    ow_pe_string_table_free(game->res_strings);
    game->res_strings = NULL;
    ow_asset_archives_close(&game->archives);
    ow_mc_free(&game->walk_motion);
    game_free_suit_motions(game);
    game->has_walk_motion = 0;
    game->has_mml         = 0;
    game->has_main_spt    = 0;
    game->has_font        = 0;
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    if (game->audio != NULL) ow_audio_set_vfs(game->audio, NULL);
#endif
    if (game->vfs != NULL) {
        ow_vfs_unmount(game->vfs);
        game->vfs = NULL;
    }
}

static void game_load_common_catalogs(ow_game *game)
{
    uint8_t *fbuf = NULL;
    size_t fsz = 0u;

    /* Runtime owres.dll PE32 RT_STRING table (zero strings compiled into source). */
    ow_pe_string_table_free(game->res_strings);
    game->res_strings = NULL;
    (void)ow_pe_string_table_load_vfs(game->vfs, "owres.dll", &game->res_strings);
    ow_sim_set_res_strings(&game->sim, game->res_strings);
    if (game->hud != NULL) {
        ow_hud_set_res_strings(game->hud, game->res_strings);
    }

    /* Optional game-wide catalogs: .MML, units.ff + motion.ff, shelldb/MAIN.SPT, vga8x8.fnt */
    game->has_mml      = (ow_mml_load_vfs(game->vfs, "outwars.mml", &game->mml) == 0) ? 1 : 0;
    game->has_main_spt = (ow_spt_load_vfs(game->vfs, "shelldb/MAIN.SPT", &game->main_menu_spt) == 0) ? 1 : 0;
    (void)ow_asset_archives_open(game->vfs, &game->archives);
    if (game->archives.motion_ff != NULL) {
        if (ow_mc_load_ff(game->archives.motion_ff, "mwalk1.mc", &game->walk_motion) == 0) {
            game->has_walk_motion = 1;
        }
    }
    game->has_font = 0;
    if (ow_vfs_read_all(game->vfs, "vga8x8.fnt", &fbuf, &fsz) == OW_VFS_OK) {
        if (fsz >= sizeof(game->font_8x8)) {
            memcpy(game->font_8x8, fbuf, sizeof(game->font_8x8));
            game->has_font = 1;
        }
        ow_vfs_free(fbuf);
    }

#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    if (game->audio != NULL) {
        ow_audio_set_vfs(game->audio, game->vfs);
        (void)ow_audio_load_gry_bank(game->audio, 0u, "gry/oc.gry");
    }
#endif
}

int ow_game_mount_dir(ow_game *game, const char *game_dir, const char *overlay_dir)
{
    if (game == NULL || game_dir == NULL || game_dir[0] == '\0') {
        return -1;
    }

    game_unmount_assets(game);

    if (ow_vfs_mount(&game->vfs, game_dir,
                     (overlay_dir != NULL && overlay_dir[0] != '\0') ? overlay_dir : NULL) != OW_VFS_OK) {
        return -1;
    }

    copy_str(game->game_dir, sizeof(game->game_dir), game_dir);
    game->game_iso[0] = '\0';
    copy_str(game->overlay_dir, sizeof(game->overlay_dir), overlay_dir);
    game_load_common_catalogs(game);
    return 0;
}

int ow_game_mount_iso(ow_game *game, const char *iso_path, const char *overlay_dir)
{
    if (game == NULL || iso_path == NULL || iso_path[0] == '\0') {
        return -1;
    }

    game_unmount_assets(game);

    if (ow_vfs_mount_iso(&game->vfs, iso_path,
                         (overlay_dir != NULL && overlay_dir[0] != '\0') ? overlay_dir : NULL) != OW_VFS_OK) {
        return -1;
    }

    copy_str(game->game_iso, sizeof(game->game_iso), iso_path);
    copy_str(game->game_dir, sizeof(game->game_dir), iso_path);
    copy_str(game->overlay_dir, sizeof(game->overlay_dir), overlay_dir);
    game_load_common_catalogs(game);
    return 0;
}

int ow_game_mount_iso_memory(ow_game *game, const uint8_t *data, size_t size,
                             int copy_data, const char *overlay_dir)
{
    if (game == NULL || data == NULL || size == 0u) {
        return -1;
    }

    game_unmount_assets(game);

    if (ow_vfs_mount_iso_memory(&game->vfs, data, size, copy_data,
                                (overlay_dir != NULL && overlay_dir[0] != '\0') ? overlay_dir : NULL) != OW_VFS_OK) {
        return -1;
    }

    copy_str(game->game_iso, sizeof(game->game_iso), "<memory.iso>");
    copy_str(game->game_dir, sizeof(game->game_dir), "<memory.iso>");
    copy_str(game->overlay_dir, sizeof(game->overlay_dir), overlay_dir);
    game_load_common_catalogs(game);
    return 0;
}

int ow_game_create(const ow_game_config *cfg, ow_game **out_game)
{
    ow_game *g;
    ow_game_config local_cfg;

    if (out_game == NULL) return -1;
    *out_game = NULL;

    ow_game_config_defaults(&local_cfg);
    if (cfg != NULL) local_cfg = *cfg;

    g = (ow_game *)calloc(1u, sizeof(ow_game));
    if (g == NULL) return -1;

    g->cfg          = local_cfg;
    g->visual_mode  = local_cfg.visual_mode;
    g->detail_level = (local_cfg.detail_level >= 0 && local_cfg.detail_level <= 2)
                    ? (uint32_t)local_cfg.detail_level : (uint32_t)OW_DETAIL_HIGH;
    g->fog_enabled  = local_cfg.fog_enabled ? 1u : 0u;
    g->hide_hud     = local_cfg.hide_hud ? 1 : 0;
    g->hud_style    = local_cfg.hud_style;
    ow_game_set_controls(g, &local_cfg.controls);
    resolve_visual_switches(local_cfg.visual_mode, local_cfg.width, local_cfg.height, &g->visual);
    copy_str(g->renderer_pref, sizeof(g->renderer_pref), local_cfg.renderer_name ? local_cfg.renderer_name : "gl3");
    copy_str(g->net_backend, sizeof(g->net_backend), local_cfg.net_backend ? local_cfg.net_backend : "none");
    copy_str(g->net_signal_url, sizeof(g->net_signal_url), local_cfg.net_signal_url);
    copy_str(g->net_lobby_url, sizeof(g->net_lobby_url), local_cfg.mp_lobby_url);
    copy_str(g->net_callsign, sizeof(g->net_callsign), local_cfg.net_callsign ? local_cfg.net_callsign : "Pilot");
    copy_str(g->tex_dump_dir, sizeof(g->tex_dump_dir), local_cfg.tex_dump_dir);
    copy_str(g->tex_pack_dir, sizeof(g->tex_pack_dir), local_cfg.tex_pack_dir);
    copy_str(g->sfx_dump_dir, sizeof(g->sfx_dump_dir), local_cfg.sfx_dump_dir);
    copy_str(g->sfx_pack_dir, sizeof(g->sfx_pack_dir), local_cfg.sfx_pack_dir);
    copy_str(g->music_dir, sizeof(g->music_dir), local_cfg.music_dir);
    copy_str(g->input_config_path, sizeof(g->input_config_path), local_cfg.input_config_path);

    ow_sim_init(&g->sim);

    if (local_cfg.game_iso != NULL && local_cfg.game_iso[0] != '\0') {
        if (ow_game_mount_iso(g, local_cfg.game_iso, local_cfg.overlay_dir) != 0) {
            ow_game_destroy(g);
            return -1;
        }
    } else if (local_cfg.game_dir != NULL && local_cfg.game_dir[0] != '\0') {
        if (ow_game_mount_dir(g, local_cfg.game_dir, local_cfg.overlay_dir) != 0) {
            ow_game_destroy(g);
            return -1;
        }
    }

#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    if (!local_cfg.headless && !ci_eq(g->renderer_pref, "none")) {
        if (game_create_renderer(g, g->renderer_pref, local_cfg.offscreen) != 0) {
            ow_game_destroy(g);
            return -1;
        }
    }
#endif

#if defined(OW_STANDALONE_HAVE_INPUT) && OW_STANDALONE_HAVE_INPUT
    if (!local_cfg.headless && local_cfg.enable_input) {
        if (ow_input_create(&g->input, 1) == 0) {
            if (g->input_config_path[0] != '\0') {
                (void)ow_input_reload_bindings(g->input, g->input_config_path);
            }
        }
    }
#endif

#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    if (!local_cfg.headless && local_cfg.enable_audio) {
        ow_audio_config acfg;
        ow_audio_config_defaults(&acfg);
        acfg.vfs          = g->vfs;
        acfg.sfx_dump_dir = g->sfx_dump_dir[0] ? g->sfx_dump_dir : NULL;
        acfg.sfx_pack_dir = g->sfx_pack_dir[0] ? g->sfx_pack_dir : NULL;
        acfg.music_dir    = g->music_dir[0] ? g->music_dir : NULL;
        acfg.open_device  = local_cfg.offscreen ? 0 : 1;
        acfg.limit_mix    = local_cfg.limit_mix;
        acfg.start_paused = 0;
        if (ow_audio_create(&g->audio, &acfg) == 0 && g->vfs != NULL) {
            (void)ow_audio_load_gry_bank(g->audio, 0u, "gry/oc.gry");
        }
    }
#endif

#if defined(OW_STANDALONE_HAVE_NET) && OW_STANDALONE_HAVE_NET
    {
        ow_net_config ncfg;
        ow_net_config_defaults(&ncfg);
        ncfg.local_callsign = g->net_callsign;
        ncfg.signal_url     = g->net_signal_url[0] ? g->net_signal_url : NULL;

        if (ci_eq(g->net_backend, "webrtc")) {
            g->net = ow_net_create_webrtc();
        } else if (ci_eq(g->net_backend, "loopback")) {
            g->net = ow_net_create_loopback();
        } else {
            g->net = ow_net_create_none();
        }
        if (g->net != NULL) {
            (void)ow_net_init(g->net, &ncfg);
        }
    }
#endif

    /* Initialize optional Stage 2 subsystems (no-ops in Wave 0 stubs). */
    (void)ow_render_scene_init(&g->render_scene, g->vfs, &g->archives);
    (void)ow_audio_bridge_init(&g->audio_bridge);
    (void)ow_hud_init(&g->hud, g->vfs);
    if (g->hud != NULL) {
        ow_hud_set_visual_mode(g->hud, g->visual_mode);
        ow_hud_set_style(g->hud, g->hud_style);
        ow_hud_set_res_strings(g->hud, g->res_strings);
    }
    if (!local_cfg.headless) {
        (void)ow_shell_init(&g->shell, g);
        if (g->shell != NULL && ow_shell_is_active(g->shell)) {
            if (g->vfs == NULL) {
                ow_shell_set_screen(g->shell, OW_SHELL_FIRST_RUN_ASSETS);
            } else if (local_cfg.enable_shell) {
                ow_shell_set_screen(g->shell, OW_SHELL_MAIN_MENU);
            }
        }
    }
    (void)ow_net_session_create(&g->net_session);
    g->sim.net_ctx = g->net_session;

    /* Non-blocking background GitHub Release check ONLY in interactive desktop non-headless/non-offline mode.
     * Android (OutwarsActivity.java) and WebAssembly (web/app.js) drive checks via their platform HTTPS bridges. */
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
    if (!local_cfg.headless && !local_cfg.offscreen && !local_cfg.offline) {
        ow_update_channel uch = (local_cfg.update_channel == 1)
                              ? OW_UPDATE_CHANNEL_PRERELEASE
                              : OW_UPDATE_CHANNEL_STABLE;
        int auto_en = (local_cfg.enable_update_check && !ow_updater_env_disabled()) ? 1 : 0;
        if (ow_updater_create(uch, auto_en, &g->updater) == OW_UPDATE_OK && auto_en) {
            (void)ow_updater_start_check(g->updater);
        }
    }
#endif

    *out_game = g;
    return 0;
}

void ow_game_destroy(ow_game *g)
{
    if (g == NULL) return;

    if (g->updater != NULL) {
        ow_updater_destroy(g->updater);
        g->updater = NULL;
    }
    if (g->net_session != NULL) {
        ow_net_session_destroy(g->net_session);
        g->net_session = NULL;
    }
    if (g->shell != NULL) {
        ow_shell_shutdown(g->shell);
        g->shell = NULL;
    }
    if (g->classic != NULL) {
        ow_classic_leave(g->classic, &g->sim);
        ow_classic_free(g->classic);
    }
    if (g->hud != NULL) {
        ow_hud_shutdown(g->hud);
        g->hud = NULL;
    }
    if (g->audio_bridge != NULL) {
        ow_audio_bridge_shutdown(g->audio_bridge);
        g->audio_bridge = NULL;
    }
    if (g->render_scene != NULL) {
        ow_render_scene_shutdown(g->render_scene);
        g->render_scene = NULL;
    }

#if defined(OW_STANDALONE_HAVE_NET) && OW_STANDALONE_HAVE_NET
    if (g->net != NULL) {
        ow_net_shutdown(g->net);
        ow_net_destroy(g->net);
        g->net = NULL;
    }
#endif
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    if (g->audio != NULL) {
        ow_audio_destroy(g->audio);
        g->audio = NULL;
    }
#endif
#if defined(OW_STANDALONE_HAVE_INPUT) && OW_STANDALONE_HAVE_INPUT
    if (g->input != NULL) {
        ow_input_destroy(g->input);
        g->input = NULL;
    }
#endif
#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    if (g->renderer != NULL) {
        ow_renderer_destroy(g->renderer);
        g->renderer = NULL;
    }
    free(g->hud_rgb565);
    g->hud_rgb565 = NULL;
#endif

    ow_sim_destroy(&g->sim);
    ow_pe_string_table_free(g->res_strings);
    g->res_strings = NULL;
    ow_tpc_free(&g->tpc);
    ow_mc_free(&g->walk_motion);
    game_free_suit_motions(g);
    while (g->actor_cache_count > 0) {
        ow_dpc_scene *model = g->actor_cache[--g->actor_cache_count].model;
        ow_dpc_free(model);
        free(model);
    }
    for (uint32_t i = 0u; i < OW_GAME_MAX_MODEL_FILES; ++i) {
        ow_vfs_free(g->model_file[i].data);
        ow_vfs_free(g->model_file[i].textures);
    }
    ow_asset_archives_close(&g->archives);
    if (g->vfs != NULL) {
        ow_vfs_unmount(g->vfs);
        g->vfs = NULL;
    }
    free(g);
}

static ow_dpc_scene *game_actor_model(ow_game *game, const char *name, const uint8_t *data, uint32_t length)
{
    char textures[64];
    uint32_t i;
    ow_dpc_scene *model;
    for (i = 0; i < game->actor_cache_count; ++i)
        if (game->actor_cache[i].data == data && game->actor_cache[i].length == length)
            return game->actor_cache[i].model;
    if (i == OW_GAME_MAX_MODELS) return NULL;
    model = calloc(1, sizeof *model);
    if (!model) return NULL;
    if (ow_dpc_parse(data, length, NULL, model) != 0) {
        ow_dpc_free(model);
        free(model);
        return NULL;
    }
    ow_dpc_walk_actor_root(model);
    (void)snprintf(textures, sizeof textures, "%s", name);
    if (strrchr(textures, '.') != NULL) *strrchr(textures, '.') = '\0';
    if (strlen(textures) + 5u <= sizeof textures) {
        const uint8_t *tpc;
        uint32_t bytes;
        strcat(textures, ".tpc");
        if (ow_ff_vfs_get_slice(game->archives.units_ff, textures, &tpc, &bytes) == 1) {
            model->tpc = tpc;
            model->tpc_size = bytes;
        }
    }
    game->actor_cache[i].data = data;
    game->actor_cache[i].length = length;
    game->actor_cache[i].model = model;
    ++game->actor_cache_count;
    return model;
}

/* A unit's file without its folder, which units.ff has not */
static const char *game_unit_file(const char *file)
{
    const char *name = file, *p;
    for (p = file; *p; ++p)
        if (*p == '/' || *p == '\\') name = p + 1;
    return name;
}

/* A file's polygons, also as they are after ow_dpc_restore_raw */
static uint32_t game_number_file(const ow_dpc_scene *file, uint32_t next)
{
    if (file->raw_data == NULL) return next;
    if (file->raw_pristine != NULL) (void)ow_dpc_walk_numbers(file, file->raw_pristine, next);
    return ow_dpc_walk_numbers(file, file->raw_data, next);
}

/* One of the files that lie in structs/ (0x48C985), which is read only once */
static ow_dpc_scene *game_model_file(ow_game *game, const char *name)
{
    char path[OW_MIS_LABEL_CAP + 16];
    ow_dpc_scene *model;
    size_t length = 0u;
    uint32_t i;
    for (i = 0u; i < OW_GAME_MAX_MODEL_FILES && game->model_file[i].data != NULL; ++i)
        if (strcmp(game->model_file[i].name, name) == 0)
            return game_actor_model(game, name, game->model_file[i].data, (uint32_t)game->model_file[i].length);
    if (i == OW_GAME_MAX_MODEL_FILES || *name == '\0' || strlen(name) >= OW_MIS_LABEL_CAP) return NULL;
    (void)snprintf(path, sizeof path, "structs/%s", name);
    if (ow_vfs_read_all(game->vfs, path, &game->model_file[i].data, &game->model_file[i].length) != OW_VFS_OK) {
        game->model_file[i].data = NULL;
        return NULL;
    }
    (void)snprintf(game->model_file[i].name, sizeof game->model_file[i].name, "%s", name);
    model = game_actor_model(game, name, game->model_file[i].data, (uint32_t)game->model_file[i].length);
    if (model == NULL || strrchr(path, '.') == NULL || strlen(strrchr(path, '.')) != 4u) return model;
    memcpy(strrchr(path, '.'), ".tpc", 4u);
    if (ow_vfs_read_all(game->vfs, path, &game->model_file[i].textures, &length) == OW_VFS_OK) {
        model->tpc      = game->model_file[i].textures;
        model->tpc_size = length;
    }
    return model;
}

/* The polygons' numbers go on from file to file as the original loads them
 * (0x48C6A8): the level, the mission's models, and then the units' files, both in the order of its
 * lists. The suits come last, and none of them ever breaks. */
static void game_number_polygons(ow_game *game, const ow_mis_mission *mis)
{
    uint32_t next = game->sim.has_dpc ? game_number_file(&game->sim.dpc, 0u) : 0u, i;
    for (i = 0u; i < mis->model_file_count; ++i) {
        const ow_dpc_scene *model = game_model_file(game, mis->model_files[i].name);
        if (model != NULL) next = game_number_file(model, next);
    }
    for (i = 0u; i < mis->unit_file_count; ++i) {
        const char *name = game_unit_file(mis->unit_files[i].name);
        const uint8_t *data;
        uint32_t length;
        ow_dpc_scene *model;
        if (!*name || ow_ff_vfs_get_slice(game->archives.units_ff, name, &data, &length) != 1) continue;
        model = game_actor_model(game, name, data, length);
        if (model != NULL) next = game_number_file(model, next);
    }
}

/* 0x48B677 gives each roster entry the mission suit. The collision
 * hierarchy is needed in headless games too, independent of rendering. */
static void game_load_suits(ow_game *game, const ow_mis_mission *mis)
{
    /* Slot order at 0x5278E0 / 0x527958, excluding the variant prefix. */
    static const char *const clips[30] = {
        "stand1", "stand2", "stand3", "stand2", "walk1", "walk2", "walk3", "walk4",
        "run1", "run2", "run3", "rock1", "rock3", "glide1", "death1", "death2",
        "death3", "death4", "death5", "death6", "death7", "wait1", "wait3", "wait4",
        "wait7", "wait2", "wait5", "wait6", "wait8", "wait1"
    };
    if (!mis->multiplayer && (mis->suit < 0 || mis->suit >= (int)OW_SIM_SUIT_CLASSES)) return;
    for (int female = 0; female < 2; ++female) {
        int first = mis->multiplayer ? 0 : mis->suit;
        int last = mis->multiplayer ? (int)OW_SIM_SUIT_CLASSES - 1 : mis->suit;
        char key[32];
        for (int suit = first; suit <= last; ++suit) {
            const char *name = ow_mis_suit_file(mis, suit, female);
            const uint8_t *data;
            uint32_t length;
            if (ow_ff_vfs_get_slice(game->archives.units_ff, name, &data, &length) != 1) continue;
            const int16_t type = (int16_t)((suit ? suit : 1) * 100 + female * 50);
            if (mis->multiplayer) {
                game->sim.mp_suit_radius[suit][female] = ow_dpc_actor_radius(data, length, type);
                game->sim.mp_suits[suit][female] = game_actor_model(game, name, data, length);
            } else {
                game->sim.suit_radius[female] = ow_dpc_actor_radius(data, length, type);
                game->sim.suit_model[female] = game_actor_model(game, name, data, length);
            }
        }
        /* One set of motion clips per gender for every class. */
        if (!game->archives.motion_ff) continue;
        game->sim.suit_motion[female] = game->suit_motion[female];
        for (int slot = 0; slot < 30; ++slot) {
            ow_mc_motion *motion = &game->suit_motion[female][slot];
            if (motion->frames) continue;
            snprintf(key, sizeof key, "%c%s.mc", female ? 'f' : 'm',
                     female && slot == 29 ? "wait9" : clips[slot]);
            (void)ow_mc_load_ff(game->archives.motion_ff, key, motion);
        }
    }
}

/* What a network game is about (0x422754, 0x422CFC): their models are among the mission's own */
static void game_load_things(ow_game *game, const ow_mis_mission *mis)
{
    static const int32_t types[3] = {OW_ITEM_FLAG_BLUE, OW_ITEM_FLAG_RED, OW_ITEM_CYBALL};
    uint32_t i, k;
    for (i = 0u; i < mis->model_file_count; ++i)
        for (k = 0u; k < 3u; ++k)
            if (mis->model_files[i].special_id == types[k])
                game->sim.thing_model[k] = game_model_file(game, mis->model_files[i].name);
}

static int game_load_mission(ow_game *game, const char *mission_name,
                             const char *extra_mis_path, uint32_t seed,
                             const ow_campaign_save *loadout)
{
    ow_mis_mission *mis = NULL;
    ow_dpc_scene *dpc = NULL;
    ow_ramps_world *ramps = NULL;
    int have_dpc = 0;
    int have_ramps = 0;
    char stem[128];
    char rel[256];
    int rc = -1;

    if (game == NULL) return -1;
    if ((mission_name == NULL || mission_name[0] == '\0') &&
        (extra_mis_path == NULL || extra_mis_path[0] == '\0')) {
        return -1;
    }

    mis   = (ow_mis_mission *)calloc(1u, sizeof(ow_mis_mission));
    dpc   = (ow_dpc_scene *)calloc(1u, sizeof(ow_dpc_scene));
    ramps = (ow_ramps_world *)calloc(1u, sizeof(ow_ramps_world));
    if (mis == NULL || dpc == NULL || ramps == NULL) {
        free(mis);
        free(dpc);
        free(ramps);
        return -1;
    }

    if (extra_mis_path != NULL && extra_mis_path[0] != '\0') {
        if (ow_mis_load_file(extra_mis_path, mis) != 0) {
            goto done;
        }
    } else if (game->vfs != NULL) {
        /* Try direct path, misn/<name>.mis, netmisn/<name>.mis, or as-is */
        int ok = (ow_mis_load_vfs(game->vfs, mission_name, mis) == 0);
        if (!ok) {
            snprintf(rel, sizeof(rel), "misn/%s.mis", mission_name);
            ok = (ow_mis_load_vfs(game->vfs, rel, mis) == 0);
        }
        if (!ok) {
            snprintf(rel, sizeof(rel), "netmisn/%s.mis", mission_name);
            ok = (ow_mis_load_vfs(game->vfs, rel, mis) == 0);
        }
        if (!ok) {
            snprintf(rel, sizeof(rel), "misn/%s", mission_name);
            ok = (ow_mis_load_vfs(game->vfs, rel, mis) == 0);
        }
        if (!ok) {
            snprintf(rel, sizeof(rel), "netmisn/%s", mission_name);
            ok = (ow_mis_load_vfs(game->vfs, rel, mis) == 0);
        }
        if (!ok) {
            goto done;
        }
    } else {
        goto done;
    }

    /* Only the in-memory copy used for this deployment changes. Do this
     * before ow_sim_load so the starting effects run on the chosen kit. */
    if (loadout != NULL) {
        if (mis->multiplayer || loadout->suit_class < 0 || loadout->suit_class > 4) goto done;
        mis->suit = loadout->suit_class;
        memcpy(mis->weapons, loadout->weapons, sizeof mis->weapons);
        memcpy(mis->squadmates, loadout->squadmates, sizeof mis->squadmates);
    }

    /* Determine display stem */
    if (mission_name != NULL && mission_name[0] != '\0') {
        copy_str(stem, sizeof(stem), mission_name);
    } else {
        copy_str(stem, sizeof(stem), mis->title[0] ? mis->title : "custom");
    }

    /* Reset & load paired .TPC, .DPC, .GPC/.RPC from VFS if mounted */
    ow_tpc_free(&game->tpc);
    game->has_tpc = 0;
    game->textures_uploaded = 0;
    game->briefing_text[0] = '\0';

    if (game->vfs != NULL && mis->environment_stem[0] != '\0') {
        snprintf(rel, sizeof(rel), "structs/%s.tpc", mis->environment_stem);
        if (ow_tpc_load_vfs(game->vfs, rel, &game->tpc) == 0) {
            game->has_tpc = 1;
        }
        snprintf(rel, sizeof(rel), "structs/%s.dpc", mis->environment_stem);
        if (ow_dpc_load_vfs(game->vfs, rel, game->has_tpc ? &game->tpc : NULL, dpc) == 0) {
            have_dpc = 1;
            dpc->tpc = game->tpc.raw_buf;
            dpc->tpc_size = game->has_tpc ? game->tpc.raw_size : 0u;
        }
        if (ow_ramps_load_vfs(game->vfs, mis->environment_stem, ramps) == 0) {
            have_ramps = 1;
        }
        (void)ow_briefing_load_vfs(game->vfs, stem, game->briefing_text, sizeof(game->briefing_text));
    }

    if (ow_sim_load(&game->sim, stem, mis, have_dpc ? dpc : NULL,
                    have_ramps ? ramps : NULL, seed) != 0) {
        if (have_dpc) ow_dpc_free(dpc);
        goto done;
    }
    /* ow_sim_load replaces the simulation, even its mission counter. Bind
     * a fresh collector before the first update, including for a headless
     * game that may request its first software picture much later. */
    ow_classic_free(game->classic);
    game->classic = game->sim.has_dpc ? ow_classic_new() : NULL;
    if (game->classic != NULL) ow_classic_watch(game->classic, &game->sim);
    game_software_settings(game);
    game->sim.net_ctx = game->net_session;
    { /* when it is over depends on how long it is */
        const int32_t track = ow_music_whole_track(&game->sim);
        uint8_t *ogg        = NULL;
        size_t length       = 0u;
        char name[32];
        snprintf(name, sizeof name, "music/Track%02d.ogg", (int)track);
        if (track > 0 && ow_vfs_read_all(game->vfs, name, &ogg, &length) == OW_VFS_OK) {
            ow_music_track(&game->sim, track, ow_music_length(ogg, length));
            ow_vfs_free(ogg);
        }
    }
    if (game->archives.units_ff) {
        uint32_t ui;
        game_load_suits(game, mis);
        game_load_things(game, mis);
        for (ui = 0; ui < mis->unit_count && ui < OW_MIS_MAX_UNITS; ++ui) {
            const ow_mis_unit *unit = &mis->units[ui];
            const char *name = game_unit_file(unit->unit_file);
            const uint8_t *data;
            uint32_t length;
            if (*name && ow_ff_vfs_get_slice(game->archives.units_ff, name, &data, &length) == 1) {
                game->sim.actor_radius[ui] = ow_dpc_actor_radius(data, length, unit->type_id);
                if (game->sim.actor_radius[ui] && ow_ua_member_hits(unit->type_id))
                    game->sim.actor_model[ui] = game_actor_model(game, name, data, length);
            }
        }
        game_number_polygons(game, mis);
    }

    if (game->cfg.mp_mode >= 0 && game->cfg.mp_mode <= 5) {
        game->sim.mp_mode = (uint8_t)game->cfg.mp_mode;
    }
    if (loadout != NULL) {
        game->sim.players[game->sim.local_player_slot].combat.gender = loadout->gender != 0;
        game->sim.player.combat.gender = loadout->gender != 0;
    } else if (game->cfg.suit_class >= 0 && game->cfg.suit_class <= 4) {
        ow_combat_apply_suit_loadout(&game->sim, game->sim.local_player_slot,
                                     game->cfg.suit_class, 0, game->sim.mission.weapons);
    }

    game->has_last_render_stats = 0;
    memset(&game->last_render_stats, 0, sizeof(game->last_render_stats));
    game_compute_active_atmo(game, &game->active_atmo, &game->last_zfar);
    game->has_active_atmo = 1;

#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    if (game->renderer != NULL) {
        if (game->has_tpc) {
            game_upload_textures(game);
        }
        ow_renderer_set_atmosphere(game->renderer, &game->active_atmo);
    }
    if (game->render_scene != NULL) {
        (void)ow_render_scene_load_mission(game->render_scene, &game->sim,
                                           game->vfs, &game->archives, game->renderer);
        ow_render_scene_set_detail_level(game->render_scene, game->detail_level);
        ow_render_scene_set_visual_mode(game->render_scene, game->visual_mode);
        ow_render_scene_set_atmosphere(game->render_scene, &game->active_atmo);
    }
#endif

#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    if (game->audio_bridge != NULL) {
        (void)ow_audio_bridge_on_mission_load(game->audio_bridge, &game->sim, game->audio);
    }
#endif

    if (game->shell != NULL && ow_shell_is_active(game->shell) && !game->cfg.enable_shell) {
        ow_shell_set_screen(game->shell, OW_SHELL_IN_GAME);
    }

    rc = 0;

done:
    free(mis);
    free(dpc);
    free(ramps);
    return rc;
}

int ow_game_load_mission(ow_game *game, const char *mission_name,
                         const char *extra_mis_path, uint32_t seed)
{
    return game_load_mission(game, mission_name, extra_mis_path, seed, NULL);
}

int ow_game_load_sortie(ow_game *game, const char *mission_name, uint32_t seed,
                        const ow_campaign_save *loadout)
{
    return game_load_mission(game, mission_name, NULL, seed, loadout);
}

int ow_game_step(ow_game *game, uint32_t dt_ms)
{
    return ow_game_step_us(game, dt_ms > 200u ? 200000u : dt_ms * 1000u);
}

int ow_game_step_us(ow_game *game, uint32_t dt_us)
{
    int shell_active, menu;
    int shell_blocks_sim = 0;
    uint32_t dt_ms;

    if (game == NULL) return -1;
    dt_ms         = (game->rest_us + dt_us) / 1000u;
    game->rest_us = (game->rest_us + dt_us) % 1000u;
    shell_active = (game->shell != NULL && ow_shell_is_active(game->shell));

#if defined(OW_STANDALONE_HAVE_INPUT) && OW_STANDALONE_HAVE_INPUT
    if (game->input != NULL) {
        ow_sim_input sin;
        memset(&sin, 0, sizeof(sin));
        if (!ow_game_read_input(game, game->input, &sin)) return 0;
        ow_game_set_input(game, &sin);
    }
#endif

    if (shell_active) {
        /* A timer expiring on a title or movie can load a new mission.
         * The elapsed interval still belongs to the menu. */
        shell_blocks_sim = ow_shell_get_screen(game->shell) != OW_SHELL_IN_GAME;
        (void)ow_shell_step(game->shell, game, dt_ms);
        shell_blocks_sim |= ow_shell_get_screen(game->shell) != OW_SHELL_IN_GAME;
    }

    /* A mission goes on until its end has come (ow_sim_ends). */
    if (game->sim.loaded && !shell_blocks_sim &&
        (!shell_active || game->sim.ended == OW_MISSION_RUNNING)) {
        /* A mission's first update comes before the frame clock has seen any
         * time pass (0x4CC38C, at the end of a frame), with the two ticks that
         * it starts with. */
        if (game->sim.tick == 0u)
            ow_sim_step_exact(&game->sim, 2, 0u);
        else
            ow_sim_step_us(&game->sim, dt_us);
    }

    if (game->net_session != NULL &&
        ow_net_session_get_role(game->net_session) != OW_NET_ROLE_OFFLINE) {
        (void)ow_net_session_step(game->net_session, &game->sim, dt_ms);
    }

    menu = ow_shell_music(game->shell);
    if (menu != OW_MUSIC_NOT_YET) ow_music_menu(&game->sim, menu);
    if (game->audio_muted) game->sim.audio_event_count = 0u; /* nor are they heard later */
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    if (game->audio != NULL && menu != OW_MUSIC_NOT_YET) {
        ow_audio_bridge_menu(game->audio_bridge, &game->sim, game->audio, dt_ms);
        if (!game->audio_muted) ow_shell_sync_audio(game->shell, game->audio);
    } else if (game->audio != NULL && game->sim.loaded && !game->audio_muted) {
        (void)ow_audio_bridge_sync(game->audio_bridge, &game->sim, game->audio, dt_ms);
    }
#else
    if (menu != OW_MUSIC_NOT_YET) {
        ow_audio_bridge_menu(game->audio_bridge, &game->sim, NULL, dt_ms);
    } else if (game->audio_bridge != NULL && game->sim.loaded && !game->audio_muted) {
        (void)ow_audio_bridge_sync(game->audio_bridge, &game->sim, NULL, dt_ms);
    }
#endif

#if defined(OW_STANDALONE_HAVE_NET) && OW_STANDALONE_HAVE_NET
    if (game->net != NULL) {
        ow_net_event evs[8];
        uint32_t n = ow_net_poll(game->net, evs, 8u);
        uint32_t ei;
        for (ei = 0u; ei < n; ei++) {
            if (evs[ei].type == OW_NET_EVT_PEER_JOIN) {
                game->net_connected = 1;
            } else if (evs[ei].type == OW_NET_EVT_DISCONNECTED) {
                game->net_connected = 0;
            }
        }
        if (ow_net_local_peer_id(game->net) == OW_NET_PEER_NONE) {
            game->net_connected = 0;
        } else {
            game->net_connected = 1;
        }
    }
#endif

#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    /* A capture may have lazily created an offscreen renderer. Preserve
     * explicit capture-only mode between requests. */
    if (game->renderer != NULL && !ci_eq(game->renderer_pref, "none") &&
        (game->sim.loaded || shell_blocks_sim)) {
        game_render_frame(game, dt_ms);
    }
#endif

    return 0;
}

int ow_game_set_visual_mode(ow_game *game, int32_t visual_mode, int32_t width, int32_t height)
{
    if (game == NULL) return -1;
    game->visual_mode = visual_mode;
    resolve_visual_switches(visual_mode, width, height, &game->visual);
    if (game->hud != NULL) {
        ow_hud_set_visual_mode(game->hud, visual_mode);
    }
#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    if (game->renderer != NULL) {
        return ow_renderer_set_visual_mode(game->renderer, &game->visual);
    }
#endif
    return 0;
}

int32_t ow_game_get_visual_mode(const ow_game *game)
{
    return (game != NULL) ? game->visual_mode : OW_VMODE_CLASSIC_D3D;
}

int ow_game_set_detail_level(ow_game *game, int32_t detail_level)
{
    if (game == NULL || detail_level < (int32_t)OW_DETAIL_LOW ||
        detail_level > (int32_t)OW_DETAIL_HIGH) {
        return -1;
    }
    game->detail_level = (uint32_t)detail_level;
    game_software_settings(game);
    game_compute_active_atmo(game, &game->active_atmo, &game->last_zfar);
    game->has_active_atmo = 1;
    if (game->render_scene != NULL) {
        ow_render_scene_set_detail_level(game->render_scene, game->detail_level);
        ow_render_scene_set_atmosphere(game->render_scene, &game->active_atmo);
    }
#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    if (game->renderer != NULL && game->sim.loaded) {
        ow_renderer_set_atmosphere(game->renderer, &game->active_atmo);
    }
#endif
    return 0;
}

int32_t ow_game_get_detail_level(const ow_game *game)
{
    return (game != NULL) ? (int32_t)game->detail_level : (int32_t)OW_DETAIL_HIGH;
}

void ow_game_set_fog_enabled(ow_game *game, int enabled)
{
    if (game == NULL) return;
    game->fog_enabled = enabled ? 1u : 0u;
    game_software_settings(game);
    game_compute_active_atmo(game, &game->active_atmo, &game->last_zfar);
    game->has_active_atmo = 1;
    if (game->render_scene != NULL) {
        ow_render_scene_set_atmosphere(game->render_scene, &game->active_atmo);
    }
#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    if (game->renderer != NULL && game->sim.loaded) {
        ow_renderer_set_atmosphere(game->renderer, &game->active_atmo);
    }
#endif
}

int ow_game_get_fog_enabled(const ow_game *game)
{
    return (game != NULL) ? (int)game->fog_enabled : 1;
}

void ow_game_set_camera_override(ow_game *game, const float eye[3],
                                 const float target[3], const float up[3])
{
    if (game == NULL || eye == NULL || target == NULL) return;
    memcpy(game->cam_override_eye, eye, 3u * sizeof(float));
    memcpy(game->cam_override_target, target, 3u * sizeof(float));
    if (up != NULL) {
        memcpy(game->cam_override_up, up, 3u * sizeof(float));
    } else {
        game->cam_override_up[0] = 0.0f;
        game->cam_override_up[1] = 0.0f;
        game->cam_override_up[2] = 1.0f;
    }
    game->has_camera_override = 1;
}

void ow_game_clear_camera_override(ow_game *game)
{
    if (game != NULL) {
        game->has_camera_override = 0;
    }
}

void ow_game_set_hud_hidden(ow_game *game, int hidden)
{
    if (game != NULL) {
        game->hide_hud = hidden ? 1 : 0;
    }
}

int ow_game_get_last_render_stats(const ow_game *game,
                                  ow_dpc_eval_stats *out_stats,
                                  ow_p3_atmosphere *out_atmo,
                                  float *out_zfar)
{
    ow_p3_atmosphere atmo;
    float zfar = 32000.0f;

    if (game == NULL) {
        if (out_stats != NULL) memset(out_stats, 0, sizeof(*out_stats));
        if (out_atmo != NULL)  memset(out_atmo, 0, sizeof(*out_atmo));
        if (out_zfar != NULL)  *out_zfar = 0.0f;
        return 0;
    }

    game_compute_active_atmo(game, &atmo, &zfar);
    if (out_atmo != NULL) *out_atmo = atmo;
    if (out_zfar != NULL) *out_zfar = zfar;

    if (game->has_last_render_stats) {
        if (out_stats != NULL) *out_stats = game->last_render_stats;
        return 1;
    }
    if (game->sim.loaded && game->sim.has_dpc && game->sim.dpc.sg_node_count > 0u) {
        ow_camera cam;
        ow_dpc_eval_options opts;
        ow_dpc_eval_stats st;
        int is_classic = (game->visual_mode != OW_VMODE_ENHANCED);
        ow_game_camera(game, &cam);
        memset(&opts, 0, sizeof(opts));
        opts.cam_pos[0]   = (int32_t)lroundf(cam.eye[0]);
        opts.cam_pos[1]   = (int32_t)lroundf(cam.eye[1]);
        opts.cam_pos[2]   = (int32_t)lroundf(cam.eye[2]);
        opts.detail_level = game->detail_level;
        opts.use_switches = 1;
        opts.clip_range   = is_classic ? zfar : 0.0f;
        if (ow_dpc_eval_frame(&game->sim.dpc, &opts, NULL, 0u, &st) >= 0) {
            if (out_stats != NULL) *out_stats = st;
            return 1;
        }
    }
    if (out_stats != NULL) memset(out_stats, 0, sizeof(*out_stats));
    return 0;
}

void ow_game_set_hud_style(ow_game *game, int32_t hud_style)
{
    if (game == NULL) return;
    if (hud_style < OW_HUD_STYLE_AUTO || hud_style > OW_HUD_STYLE_ENHANCED) {
        hud_style = OW_HUD_STYLE_AUTO;
    }
    game->hud_style = hud_style;
    if (game->hud != NULL) {
        ow_hud_set_style(game->hud, hud_style);
    }
}

int32_t ow_game_get_hud_style(const ow_game *game)
{
    return (game != NULL) ? game->hud_style : OW_HUD_STYLE_AUTO;
}

int32_t ow_game_effective_hud_style(const ow_game *game)
{
    if (game == NULL) return OW_HUD_STYLE_CLASSIC;
    if (game->hud_style == OW_HUD_STYLE_CLASSIC)  return OW_HUD_STYLE_CLASSIC;
    if (game->hud_style == OW_HUD_STYLE_ENHANCED) return OW_HUD_STYLE_ENHANCED;
    return (game->visual_mode == OW_VMODE_ENHANCED)
         ? OW_HUD_STYLE_ENHANCED : OW_HUD_STYLE_CLASSIC;
}

void ow_game_set_input(ow_game *game, const ow_sim_input *in)
{
    if (game != NULL) {
        ow_sim_set_input(&game->sim, in);
        game->sim.input.letters_aim = game->controls.letters_aim;
    }
}

static int32_t game_speed(int32_t speed)
{
    return speed < 1 ? 1 : speed > 10 ? 10 : speed;
}

void ow_game_set_controls(ow_game *game, const ow_game_controls *controls)
{
    if (game == NULL || controls == NULL) return;
    game->controls.mouse_x     = game_speed(controls->mouse_x);
    game->controls.mouse_y     = game_speed(controls->mouse_y);
    game->controls.letters_aim = controls->letters_aim != 0;
}

void ow_game_get_controls(const ow_game *game, ow_game_controls *out)
{
    static const ow_game_controls USUAL = {5, 5, 0};
    if (out != NULL) *out = game != NULL ? game->controls : USUAL;
}

void ow_game_move_mouse(ow_game *game, float right, float down, ow_sim_input *in)
{
    const float moved[2] = {right * (float)game->controls.mouse_x / 5.0f, down * (float)game->controls.mouse_y / 5.0f};
    int32_t counts[2];
    int k;
    for (k = 0; k < 2; k++) {
        /* he does not turn, and his nose does not move, for less than two of them (0x42A408, 0x429457) */
        const int32_t least = k == 0 || game->sim.player.combat.glider_active ? 2 : 1;
        game->mouse_rest[k] += moved[k];
        if (!(fabsf(game->mouse_rest[k]) < 1.0e6f)) game->mouse_rest[k] = 0.0f;
        counts[k] = (int32_t)game->mouse_rest[k];
        if (abs(counts[k]) < least) counts[k] = 0;
        game->mouse_rest[k] -= (float)counts[k];
    }
    in->mouse_dx += counts[0];
    in->mouse_dy += counts[1];
}

int ow_game_in_menu(const ow_game *game)
{
    return game != NULL && game->shell != NULL && ow_shell_is_active(game->shell) && ow_shell_get_screen(game->shell) != OW_SHELL_IN_GAME;
}

void ow_game_press_mouse(ow_game *game, uint32_t buttons, int32_t wheel, ow_sim_input *in)
{
    const int menu = ow_game_in_menu(game);
    game->taken_buttons = menu ? buttons : game->taken_buttons & buttons;
    buttons &= ~game->taken_buttons;
    if (buttons & 1u) in->actions |= OW_SIM_ACT_FIRE_PRIMARY;
    if (buttons & 2u) in->actions |= OW_SIM_ACT_JUMP;
    if (buttons & 4u) in->actions |= OW_SIM_ACT_WEAP_NEXT;
    game->wheel = menu ? 0 : game->wheel + (wheel < -6 ? -6 : wheel > 6 ? 6 : wheel);
    if (game->wheel_turned || game->wheel == 0) { /* between two of them it is still, as a key is let go */
        game->wheel_turned = 0;
        return;
    }
    in->actions |= game->wheel < 0 ? OW_SIM_ACT_WEAP_NEXT : OW_SIM_ACT_WEAP_PREV;
    game->wheel += game->wheel > 0 ? -1 : 1;
    game->wheel_turned = 1;
}

void ow_game_read_gamepad(ow_game *game, const ow_p3_gamepad_state *pad, ow_sim_input *in)
{
    static const struct { ow_pad_btn_bit button; uint64_t acts; } BUTTONS[] = {
        {OW_PAD_BTN_SOUTH, OW_SIM_ACT_JUMP},          {OW_PAD_BTN_EAST, OW_SIM_ACT_FIRE_PRIMARY},
        {OW_PAD_BTN_WEST, OW_SIM_ACT_FIRE_SECONDARY}, {OW_PAD_BTN_NORTH, OW_SIM_ACT_GLIDER},
        {OW_PAD_BTN_LB, OW_SIM_ACT_WEAP_PREV},        {OW_PAD_BTN_RB, OW_SIM_ACT_WEAP_NEXT},
        {OW_PAD_BTN_LSTICK, OW_SIM_ACT_CROUCH},       {OW_PAD_BTN_RSTICK, OW_SIM_ACT_AIM_CENTER},
        {OW_PAD_BTN_LT_DIGITAL, OW_SIM_ACT_FIRE_SECONDARY}, {OW_PAD_BTN_RT_DIGITAL, OW_SIM_ACT_FIRE_PRIMARY}
    };
    const uint8_t *stick = pad->half_axes; /* of each stick to the right, to the left, down and up */
    size_t k;
    if (!pad->connected) return;
    if (stick[3] > 100u) in->actions |= OW_SIM_STICK_UP;
    if (stick[2] > 100u) in->actions |= OW_SIM_STICK_DOWN;
    if (stick[0] > 100u) in->actions |= OW_SIM_STICK_RIGHT;
    if (stick[1] > 100u) in->actions |= OW_SIM_STICK_LEFT;
    for (k = 0u; k < sizeof BUTTONS / sizeof BUTTONS[0]; k++)
        if (pad->buttons >> BUTTONS[k].button & 1u) in->actions |= BUTTONS[k].acts;
    /* all the way to a side is 24 counts in a frame, 130 degrees a second */
    ow_game_move_mouse(game, ((float)stick[4] - (float)stick[5]) * (24.0f / 255.0f),
                       ((float)stick[6] - (float)stick[7]) * (24.0f / 255.0f), in);
}

#if defined(OW_STANDALONE_HAVE_INPUT) && OW_STANDALONE_HAVE_INPUT
/* In the menus the pointer is free, and they get it by the place in their picture. In a mission
 * the window that has the keys keeps it, and it only tells how far it goes. */
static void game_menu_mouse(ow_game *game, ow_input_ctx *input, const ow_p3_pointer_state *ptr)
{
    const int menu = ow_game_in_menu(game);
    const int held = ow_input_hold_pointer(input, game->sim.loaded && !menu);
#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    float place[2];
    int32_t size[2];
    if (menu && !held && ow_input_pointer_place(input, place, size)) {
        const int classic = game->visual.preset != OW_VMODE_ENHANCED;
        const uint32_t pressed = ptr->buttons & ~game->menu_buttons, let_go = game->menu_buttons & ~ptr->buttons;
        ow_viewport_rect picture;
        ow_shell_event ev;
        ow_window_compute_viewport(size[0], size[1], game->visual.width, game->visual.height, classic, classic, &picture);
        memset(&ev, 0, sizeof ev);
        ev.x = (int32_t)((place[0] - (float)picture.x) * (float)game->visual.width / (float)picture.w);
        ev.y = (int32_t)((place[1] - (float)picture.y) * (float)game->visual.height / (float)picture.h);
        ev.type = OW_SHELL_EVT_MOUSE_MOVE;
        if (ev.x != game->menu_at[0] || ev.y != game->menu_at[1]) (void)ow_shell_handle_event(game->shell, game, &ev);
        game->menu_at[0] = ev.x;
        game->menu_at[1] = ev.y;
        ev.type = OW_SHELL_EVT_MOUSE_DOWN;
        if (pressed & 1u) (void)ow_shell_handle_event(game->shell, game, &ev);
        ev.type = OW_SHELL_EVT_MOUSE_UP;
        if (let_go & 1u) (void)ow_shell_handle_event(game->shell, game, &ev);
        ev.type    = OW_SHELL_EVT_MOUSE_WHEEL;
        ev.wheel_y = ptr->wheel_y;
        if (ptr->wheel_y != 0) (void)ow_shell_handle_event(game->shell, game, &ev);
    }
#else
    (void)held;
#endif
    game->menu_buttons = ptr->buttons;
}

int ow_game_read_input(ow_game *game, ow_input_ctx *input, ow_sim_input *in)
{
    ow_p3_pointer_state ptr;
    ow_p3_gamepad_state pad;
    if (!ow_input_pump_events(input)) {
        game->quit_requested = 1;
        return 0;
    }
    ow_input_read_dik_state(input, in->dik_keys);
    in->has_dik = 1;
    ow_game_read_keys(game, in->dik_keys);

    ow_input_read_pointer(input, &ptr);
    ow_game_move_mouse(game, (float)ptr.rel_x, (float)ptr.rel_y, in);
    ow_game_press_mouse(game, ptr.buttons, ptr.wheel_y, in);
    game_menu_mouse(game, input, &ptr);

    ow_input_read_gamepad(input, &pad);
    ow_game_read_gamepad(game, &pad, in);
    return 1;
}
#endif

void ow_game_read_keys(ow_game *game, uint8_t keys[256])
{
    const int shell_active = game->shell != NULL && ow_shell_is_active(game->shell);
    uint32_t k;
    for (k = 1u; k < 256u; k++) { /* Escape is the first */
        const int down = (keys[k] & 0x80u) != 0u, fresh = down && (game->prev_dik[k] & 0x80u) == 0u;
        game->prev_dik[k] = keys[k];
        if (!down) game->taken_dik[k] = 0u;
        if (fresh && shell_active) {
            ow_shell_event sev;
            memset(&sev, 0, sizeof(sev));
            sev.type     = OW_SHELL_EVT_KEY_DOWN;
            sev.dik_code = (uint8_t)k;
            if (ow_shell_handle_event(game->shell, game, &sev)) game->taken_dik[k] = 1u;
        } else if (fresh && k == OW_DIK_ESCAPE) {
            game->quit_requested = 1;
        }
        if (game->taken_dik[k]) {
            keys[k] = 0u;
        } else if (fresh && k == OW_DIK_F10) {
            (void)ow_game_set_visual_mode(game, game->visual_mode >= OW_VMODE_ENHANCED ? OW_VMODE_CLASSIC_SW
                                                                                       : game->visual_mode + 1, 0, 0);
        } else if (fresh && k == OW_DIK_F11) {
            (void)ow_game_set_detail_level(game, game->detail_level >= (uint32_t)OW_DETAIL_HIGH
                                                 ? (int32_t)OW_DETAIL_LOW : (int32_t)game->detail_level + 1);
        }
    }
}

void ow_game_set_audio_muted(ow_game *game, int muted)
{
    if (game == NULL) return;
    game->audio_muted = muted ? 1 : 0;
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    if (game->audio != NULL) {
        ow_audio_set_device_paused(game->audio, game->audio_muted);
    }
    if (muted) ow_audio_bridge_quiet(game->audio_bridge, game->audio);
#else
    if (muted) ow_audio_bridge_quiet(game->audio_bridge, NULL);
#endif
}

void ow_game_set_volume(ow_game *game, int32_t percent)
{
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    if (game != NULL && game->audio != NULL) ow_audio_set_loud(game->audio, (float)percent / 100.0f);
#else
    (void)game;
    (void)percent;
#endif
}

int ow_game_is_audio_muted(const ow_game *game)
{
    return (game != NULL) ? game->audio_muted : 1;
}

int ow_game_should_quit(const ow_game *game)
{
    return (game != NULL) ? game->quit_requested : 1;
}

void ow_game_request_quit(ow_game *game)
{
    if (game != NULL) {
        game->quit_requested = 1;
    }
}

ow_sim *ow_game_sim(ow_game *game)
{
    return (game != NULL) ? &game->sim : NULL;
}

const ow_sim *ow_game_sim_const(const ow_game *game)
{
    return (game != NULL) ? &game->sim : NULL;
}

const ow_vfs *ow_game_vfs(const ow_game *game)
{
    return (game != NULL) ? game->vfs : NULL;
}

const ow_pe_string_table *ow_game_res_strings(const ow_game *game)
{
    return (game != NULL) ? game->res_strings : NULL;
}

const char *ow_game_get_res_string(const ow_game *game, uint32_t id)
{
    return (game != NULL) ? ow_pe_string_table_get(game->res_strings, id) : NULL;
}

const ow_asset_archives *ow_game_archives(const ow_game *game)
{
    return (game != NULL) ? &game->archives : NULL;
}

const ow_mml_list *ow_game_mml(const ow_game *game)
{
    return (game != NULL && game->has_mml) ? &game->mml : NULL;
}

const ow_spt_screen *ow_game_main_menu_spt(const ow_game *game)
{
    return (game != NULL && game->has_main_spt) ? &game->main_menu_spt : NULL;
}

const char *ow_game_briefing_text(const ow_game *game)
{
    return (game != NULL) ? game->briefing_text : "";
}

const char *ow_game_renderer_name(const ow_game *game)
{
#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    if (game != NULL && game->renderer != NULL && game->renderer->vtbl != NULL) {
        return game->renderer->vtbl->backend_name;
    }
#else
    (void)game;
#endif
    return "headless";
}

const char *ow_game_game_dir(const ow_game *game)
{
    return (game != NULL) ? game->game_dir : "";
}

const uint8_t *ow_game_font_8x8(const ow_game *game, int *out_has_font)
{
    if (out_has_font != NULL) {
        *out_has_font = (game != NULL) ? game->has_font : 0;
    }
    return (game != NULL && game->has_font) ? game->font_8x8 : NULL;
}

struct ow_shell *ow_game_shell(ow_game *game)
{
    return (game != NULL) ? game->shell : NULL;
}

struct ow_net_session *ow_game_net_session(ow_game *game)
{
    return (game != NULL) ? game->net_session : NULL;
}

struct ow_audio_ctx *ow_game_audio(ow_game *game)
{
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
    return game ? game->audio : NULL;
#else
    (void)game;
    return NULL;
#endif
}

struct ow_audio_bridge *ow_game_audio_bridge(ow_game *game)
{
    return (game != NULL) ? game->audio_bridge : NULL;
}

struct ow_render_scene *ow_game_render_scene(ow_game *game)
{
    return (game != NULL) ? game->render_scene : NULL;
}

struct ow_updater *ow_game_updater(ow_game *game)
{
    return (game != NULL) ? game->updater : NULL;
}

#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
/* SHA-256 is computed directly from the in-memory encoded PNG buffer inside
 * ow_png_write_rgba_atomic() to eliminate post-write path re-open TOCTOU races. */
#endif

int ow_game_capture_frame(ow_game *game, const char *out_png,
                          int32_t visual_mode, int32_t width, int32_t height,
                          ow_capture_receipt *out_receipt)
{
#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
    int32_t prev_mode;
    ow_visual_switches prev_vis;
    int32_t target_mode;
    int32_t w, h;
    uint8_t *rgba = NULL;
    size_t npix, i, non_black = 0u;
    double sum_r = 0.0, sum_g = 0.0, sum_b = 0.0;
    int rc = -1;
    int used_renderer = 0;

    if (game == NULL || (!game->sim.loaded && !ow_game_in_menu(game)) || out_png == NULL || out_png[0] == '\0') {
        return -1;
    }
    if (width < 0 || height < 0 ||
        (width > 0 && (width < 320 || width > 4096)) ||
        (height > 0 && (height < 320 || height > 4096))) {
        return -1;
    }
    if (out_receipt != NULL) {
        memset(out_receipt, 0, sizeof(*out_receipt));
    }

    prev_mode = game->visual_mode;
    prev_vis  = game->visual;
    target_mode = (visual_mode >= 0) ? visual_mode : game->visual_mode;
    resolve_visual_switches(target_mode, width, height, &game->visual);
    game->visual_mode = target_mode;
    w = game->visual.width;
    h = game->visual.height;

    npix = (size_t)w * (size_t)h;
    rgba = (uint8_t *)malloc(npix * 4u);
    if (rgba == NULL) goto restore;

    if (target_mode == OW_VMODE_CLASSIC_SW && w == OW_SCENE_WIDTH && h == OW_PANEL_HEIGHT &&
        (!game->shell || !ow_shell_is_active(game->shell) || ow_shell_get_screen(game->shell) == OW_SHELL_IN_GAME)) {
        ow_camera cam;
        const uint16_t *frame;
        ow_game_camera(game, &cam);
        frame = game_software_frame(game, &cam);
        if (frame != NULL) {
            ow_2d_convert_rgb565_to_rgba(frame, w, h, w * 2, 0, rgba);
            goto measured;
        }
    }

    /* Lazily create an offscreen renderer for the other modes. */
    used_renderer = 1;
    if (game->renderer == NULL) {
        const char *rpref = (game->renderer_pref[0] != '\0' && !ci_eq(game->renderer_pref, "none"))
                          ? game->renderer_pref : "gl3";
        if (game_create_renderer(game, rpref, 1) != 0) goto restore;
        game->textures_uploaded = 0;
    } else {
        (void)ow_renderer_set_visual_mode(game->renderer, &game->visual);
    }
    {
        uint32_t faces = game_render_frame(game, OW_SIM_DEFAULT_DT_MS);
        if (out_receipt) out_receipt->collected_faces = faces;
    }
    if (ow_renderer_readback_rgba(game->renderer, rgba, w, h) != 0) goto restore;

measured:
    for (i = 0u; i < npix; i++) {
        uint8_t r = rgba[i * 4u + 0u];
        uint8_t gg = rgba[i * 4u + 1u];
        uint8_t b = rgba[i * 4u + 2u];
        /* RGB already includes the HUD and cutouts. The window is opaque.
         * Retaining coverage here would blend the whole frame a second time. */
        rgba[i * 4u + 3u] = 255u;
        sum_r += (double)r;
        sum_g += (double)gg;
        sum_b += (double)b;
        if (r > 4u || gg > 4u || b > 4u) {
            non_black++;
        }
    }

    if (ow_png_write_rgba_atomic(out_png, (uint32_t)w, (uint32_t)h, rgba,
                                 (out_receipt != NULL) ? out_receipt->sha256_hex : NULL) != 0) {
        goto restore;
    }

    if (out_receipt != NULL) {
        copy_str(out_receipt->out_png, sizeof(out_receipt->out_png), out_png);
        copy_str(out_receipt->backend, sizeof out_receipt->backend,
                 used_renderer ? ow_game_renderer_name(game) : "software");
#if defined(OW_STANDALONE_HAVE_SDL3GPU) && OW_STANDALONE_HAVE_SDL3GPU
        if (used_renderer)
            copy_str(out_receipt->driver, sizeof out_receipt->driver,
                     ow_renderer_sdl3gpu_driver_name(game->renderer));
#endif
        out_receipt->width         = w;
        out_receipt->height        = h;
        out_receipt->visual_mode   = target_mode;
        out_receipt->non_black_pct = (npix > 0u) ? (float)((double)non_black * 100.0 / (double)npix) : 0.0f;
        out_receipt->mean_rgb[0]   = (npix > 0u) ? (sum_r / (double)npix) : 0.0;
        out_receipt->mean_rgb[1]   = (npix > 0u) ? (sum_g / (double)npix) : 0.0;
        out_receipt->mean_rgb[2]   = (npix > 0u) ? (sum_b / (double)npix) : 0.0;
    }
    rc = 0;

restore:
    free(rgba);
    game->visual_mode = prev_mode;
    game->visual      = prev_vis;
    if (game->hud != NULL) ow_hud_set_visual_mode(game->hud, prev_mode);
    if (used_renderer && game->renderer != NULL) {
        (void)ow_renderer_set_visual_mode(game->renderer, &game->visual);
    }
    return rc;
#else
    (void)game; (void)out_png; (void)visual_mode; (void)width; (void)height; (void)out_receipt;
    return -1;
#endif
}

int ow_game_net_host(ow_game *game, const char *mission, uint8_t mp_mode,
                     const char *lobby_url, const char *session_name,
                     const char *password)
{
    ow_net_session_config scfg;
    if (game == NULL || game->net_session == NULL) {
        return -1;
    }
    ow_net_session_config_defaults(&scfg);
    scfg.backend      = (game->net_backend[0] != '\0' && !ci_eq(game->net_backend, "none"))
                      ? game->net_backend : "webrtc";
    scfg.lobby_url    = (lobby_url != NULL && lobby_url[0] != '\0')
                      ? lobby_url : (game->net_lobby_url[0] ? game->net_lobby_url : NULL);
    scfg.callsign     = game->net_callsign;
    scfg.session_name = (session_name != NULL && session_name[0] != '\0') ? session_name : "OpenOutwars Match";
    scfg.mission      = (mission != NULL && mission[0] != '\0') ? mission : game->sim.mission_name;
    scfg.password     = password;
    scfg.mp_mode      = mp_mode;
    scfg.seed         = game->sim.seed ? game->sim.seed : 1u;
    return ow_net_session_host(game->net_session, &game->sim, &scfg);
}

int ow_game_net_connect(ow_game *game, const char *signal_url, const char *callsign,
                        const char *password)
{
#if defined(OW_STAGE2_HAVE_MP_PROTO) && OW_STAGE2_HAVE_MP_PROTO
    if (game != NULL && game->net_session != NULL && signal_url != NULL && signal_url[0] != '\0') {
        ow_net_session_config scfg;
        ow_net_session_config_defaults(&scfg);
        scfg.backend    = "webrtc";
        scfg.signal_url = signal_url;
        scfg.lobby_url  = game->net_lobby_url[0] ? game->net_lobby_url : NULL;
        scfg.callsign   = (callsign != NULL && callsign[0] != '\0') ? callsign : game->net_callsign;
        scfg.password   = password;
        return ow_net_session_join(game->net_session, &game->sim, &scfg);
    }
#endif
#if defined(OW_STANDALONE_HAVE_NET) && OW_STANDALONE_HAVE_NET
    ow_net_session_desc desc;
    int rc;

    if (game == NULL || signal_url == NULL || signal_url[0] == '\0') {
        return -1;
    }
    if (game->net != NULL) {
        ow_net_shutdown(game->net);
        ow_net_destroy(game->net);
        game->net = NULL;
    }
    game->net = ow_net_create_webrtc();
    if (game->net == NULL) return -1;

    {
        ow_net_config ncfg;
        ow_net_config_defaults(&ncfg);
        ncfg.local_callsign = (callsign != NULL && callsign[0] != '\0') ? callsign : game->net_callsign;
        ncfg.signal_url     = signal_url;
        if (ow_net_init(game->net, &ncfg) != OW_NET_OK) {
            return -1;
        }
    }
    ow_net_session_desc_defaults(&desc);
    if (password != NULL) {
        copy_str(desc.password, sizeof(desc.password), password);
    }
    rc = ow_net_join(game->net, signal_url, &desc);
    if (rc == OW_NET_OK) {
        /* For async transports (e.g. browser WebRTC), local_peer_id stays
         * OW_NET_PEER_NONE until both DataChannels open and handshake completes. */
        game->net_connected = (ow_net_local_peer_id(game->net) != OW_NET_PEER_NONE) ? 1 : 0;
        return 0;
    }
    game->net_connected = 0;
    return rc;
#else
    (void)game; (void)signal_url; (void)callsign; (void)password;
    return -1;
#endif
}

void ow_game_net_disconnect(ow_game *game)
{
    if (game != NULL && game->net_session != NULL) {
        ow_net_session_disconnect(game->net_session);
        game->sim.mp_client = 0u;
    }
#if defined(OW_STANDALONE_HAVE_NET) && OW_STANDALONE_HAVE_NET
    if (game != NULL && game->net != NULL) {
        ow_net_leave(game->net);
        game->net_connected = 0;
    }
#else
    (void)game;
#endif
}

int ow_game_net_is_connected(const ow_game *game)
{
    if (game != NULL && game->net_session != NULL && ow_net_session_is_connected(game->net_session)) {
        return 1;
    }
#if defined(OW_STANDALONE_HAVE_NET) && OW_STANDALONE_HAVE_NET
    if (game == NULL || game->net == NULL) {
        return 0;
    }
    return (ow_net_local_peer_id(game->net) != OW_NET_PEER_NONE) ? 1 : 0;
#else
    (void)game;
    return 0;
#endif
}

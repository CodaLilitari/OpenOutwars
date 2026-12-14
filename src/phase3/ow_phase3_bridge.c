/* OpenOutwars Phase 3 Unified Bridge (ow_phase3_get_api).
 *
 * Exports the flat C89/C11 ow_phase3_api vtable from both:
 *   - libow_phase3.so / 32-bit ow_phase3.dll (Phase 2 runtime bridge)
 *   - ow_phase3_static (Phase 4 standalone builds)
 *
 * Wires every Phase 3 subsystem behind ow_phase3_abi.h:
 *   - VFS      : case-insensitive ow_vfs + .ff reader
 *   - Renderer : unified ow_renderer (gl3 + sdl3gpu + 3 visual modes + HD textures + 2D)
 *   - Input    : SDL3 raw mouse / keyboard DIK / gamepad / runtime rebind
 *   - Audio    : SDL3 3D QMixer math + .gry/MS-ADPCM + OGG CD music + HD sound packs
 *   - Net      : none / loopback / DirectPlay bridge / libdatachannel WebRTC + HTTP .MIS
 */

#include "phase3/ow_phase3_abi.h"
#include "vfs/ow_vfs.h"

#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
#  include "renderer/ow_renderer.h"
#  include "renderer/ow_tex_cache.h"
#  include "renderer/sdl3gpu/ow_sdl3gpu_backend.h"
#endif

#if defined(OW_BRIDGE_HAVE_INPUT) && OW_BRIDGE_HAVE_INPUT
#  include "platform/ow_input.h"
#endif

#if defined(OW_BRIDGE_HAVE_AUDIO) && OW_BRIDGE_HAVE_AUDIO
#  include "audio/ow_audio.h"
#endif

#if defined(OW_BRIDGE_HAVE_NET) && OW_BRIDGE_HAVE_NET
#  include "net/ow_net_transport.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  include <direct.h>
#  define bridge_mkdir_one(p) _mkdir(p)
#else
#  include <sys/stat.h>
#  define bridge_mkdir_one(p) mkdir((p), 0755)
#endif

static ow_phase3_config     g_cfg;
static int                  g_initialized = 0;
static ow_vfs              *g_vfs = NULL;

#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
static ow_renderer         *g_ren = NULL;
static int32_t              g_ren_w = 0;
static int32_t              g_ren_h = 0;
static int32_t              g_ren_preset = OW_VMODE_CLASSIC_D3D;
static uint32_t             g_ren_frames_presented = 0u;
static uint32_t             g_ren_scene_frames = 0u;
static uint32_t             g_ren_frames_captured = 0u;
static uint32_t             g_ren_packets_submitted = 0u;
static int                  g_ren_frame_had_packets = 0;
static uint32_t             g_ren_capture_every = 0u;
static ow_tex_cache_stats   g_ren_last_tex_stats;
#endif

#if defined(OW_BRIDGE_HAVE_INPUT) && OW_BRIDGE_HAVE_INPUT
static ow_p3_input_api      g_sdl_input_api;
#endif

#if defined(OW_BRIDGE_HAVE_NET) && OW_BRIDGE_HAVE_NET
static ow_net_transport    *g_net = NULL;
static ow_net_loopback_hub *g_loopback_hub = NULL;
#endif

static void copy_cstr_cap(char *dst, size_t cap, const char *src)
{
    size_t n;
    if (dst == NULL || cap == 0u) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    n = strlen(src);
    if (n >= cap) {
        n = cap - 1u;
    }
    if (n > 0u) {
        memcpy(dst, src, n);
    }
    dst[n] = '\0';
}

static const char *OW_P3_CALL bridge_std_getenv(const char *name, void *ctx)
{
    (void)ctx;
    return (name != NULL) ? getenv(name) : NULL;
}

static void bridge_ensure_dir(const char *path)
{
    char tmp[OW_PHASE3_PATH_CAP];
    size_t len, i;

    if (path == NULL || path[0] == '\0') {
        return;
    }
    copy_cstr_cap(tmp, sizeof(tmp), path);
    len = strlen(tmp);
    for (i = 1u; i < len; i++) {
        if (tmp[i] == '/' || tmp[i] == '\\') {
            char saved = tmp[i];
            if (i == 2u && tmp[1] == ':') {
                continue;
            }
            tmp[i] = '\0';
            (void)bridge_mkdir_one(tmp);
            tmp[i] = saved;
        }
    }
    (void)bridge_mkdir_one(tmp);
}

static void bridge_write_stats_summary(void)
{
    char stats_path[OW_PHASE3_PATH_CAP + 32];
    FILE *fp;
    uint32_t tex_uploads = 0u, tex_dumps = 0u, tex_hd_hits = 0u, tex_hd_fallbacks = 0u;
    uint32_t sfx_dumped = 0u, sfx_replaced = 0u, sfx_fallback = 0u;
    const char *backend_name = "legacy";

    if (g_cfg.capture_dir[0] == '\0') {
        return;
    }
    bridge_ensure_dir(g_cfg.capture_dir);
    snprintf(stats_path, sizeof(stats_path), "%s/p3_stats.txt", g_cfg.capture_dir);

#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
    if (g_ren != NULL) {
        const ow_tex_cache *tc = ow_renderer_get_tex_cache(g_ren);
        if (tc != NULL) {
            g_ren_last_tex_stats = ow_tex_cache_get_stats(tc);
        }
        if (g_ren->vtbl != NULL && g_ren->vtbl->backend_name != NULL) {
            backend_name = g_ren->vtbl->backend_name;
        }
    } else if (g_cfg.renderer == OW_REN_SDL3GPU) {
        backend_name = "sdl3gpu";
    } else if (g_cfg.renderer == OW_REN_GL3) {
        backend_name = "gl3";
    }
    tex_uploads      = g_ren_last_tex_stats.uploads;
    tex_dumps        = g_ren_last_tex_stats.dumps_written;
    tex_hd_hits      = g_ren_last_tex_stats.hd_hits;
    tex_hd_fallbacks = g_ren_last_tex_stats.hd_fallbacks;
#endif

#if defined(OW_BRIDGE_HAVE_AUDIO) && OW_BRIDGE_HAVE_AUDIO
    {
        ow_sound_pack_stats astats;
        memset(&astats, 0, sizeof(astats));
        ow_sdl3_audio_get_singleton_stats(&astats);
        sfx_dumped   = astats.dumped_count;
        sfx_replaced = astats.replaced_count;
        sfx_fallback = astats.fallback_count;
    }
#endif

    fp = fopen(stats_path, "wb");
    if (fp == NULL) {
        return;
    }
    fprintf(fp, "backend=%s\n", backend_name);
#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
    fprintf(fp, "visual_mode=%d\n", (int)g_ren_preset);
    fprintf(fp, "width=%d\n", (int)g_ren_w);
    fprintf(fp, "height=%d\n", (int)g_ren_h);
    fprintf(fp, "frames_presented=%u\n", (unsigned)g_ren_frames_presented);
    fprintf(fp, "scene_frames=%u\n", (unsigned)g_ren_scene_frames);
    fprintf(fp, "frames_captured=%u\n", (unsigned)g_ren_frames_captured);
    fprintf(fp, "packets_submitted=%u\n", (unsigned)g_ren_packets_submitted);
#endif
    fprintf(fp, "tex_uploads=%u\n", (unsigned)tex_uploads);
    fprintf(fp, "tex_dumps_written=%u\n", (unsigned)tex_dumps);
    fprintf(fp, "tex_hd_hits=%u\n", (unsigned)tex_hd_hits);
    fprintf(fp, "tex_hd_fallbacks=%u\n", (unsigned)tex_hd_fallbacks);
    fprintf(fp, "sfx_dumped=%u\n", (unsigned)sfx_dumped);
    fprintf(fp, "sfx_replaced=%u\n", (unsigned)sfx_replaced);
    fprintf(fp, "sfx_fallback=%u\n", (unsigned)sfx_fallback);
    fclose(fp);
}

#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
static int bridge_should_capture_frame(uint32_t total_f, uint32_t scene_f,
                                       int had_packets, int *out_is_scene)
{
    if (g_cfg.capture_dir[0] == '\0' || g_ren_frames_captured >= 32u) {
        return 0;
    }
    if (g_ren_capture_every > 0u) {
        if (had_packets && (scene_f % g_ren_capture_every) == 1u) {
            *out_is_scene = 1;
            return 1;
        }
        if (!had_packets && (total_f % g_ren_capture_every) == 1u) {
            *out_is_scene = 0;
            return 1;
        }
        return 0;
    }
    if (had_packets) {
        if (scene_f == 1u || scene_f == 5u || scene_f == 15u ||
            scene_f == 50u || scene_f == 100u || scene_f == 250u ||
            scene_f == 500u) {
            *out_is_scene = 1;
            return 1;
        }
        return 0;
    }
    if (total_f == 1u || total_f == 2u || total_f == 10u || total_f == 50u) {
        *out_is_scene = 0;
        return 1;
    }
    return 0;
}
#endif

#if defined(OW_BRIDGE_HAVE_AUDIO) && OW_BRIDGE_HAVE_AUDIO
static void bridge_sync_audio_singleton_cfg(void)
{
    ow_audio_config acfg;
    ow_audio_config_defaults(&acfg);
    acfg.vfs          = g_vfs;
    acfg.sfx_dump_dir = (g_cfg.sfx_dump_dir[0] != '\0') ? g_cfg.sfx_dump_dir : NULL;
    acfg.sfx_pack_dir = (g_cfg.sfx_pack_dir[0] != '\0') ? g_cfg.sfx_pack_dir : NULL;
    acfg.music_dir    = (g_cfg.music_dir[0]    != '\0') ? g_cfg.music_dir    : NULL;
    acfg.mix_rate     = OW_AUDIO_MIX_RATE;
    acfg.open_device  = 1;
    acfg.start_paused = 0;
    ow_sdl3_audio_configure_singleton(&acfg);
}
#endif

/* ---------------------------------------------------------------------------
 * VFS Adapter (ow_p3_vfs_api)
 * --------------------------------------------------------------------------- */

static int32_t OW_P3_CALL p3_vfs_mount(const char *base_dir, const char *overlay_dir)
{
    ow_vfs *nv = NULL;
    int rc;

    if (base_dir == NULL || base_dir[0] == '\0') {
        return OW_VFS_ERR_INVALID;
    }
    rc = ow_vfs_mount(&nv, base_dir, overlay_dir);
    if (rc != OW_VFS_OK) {
        return (int32_t)rc;
    }
    if (g_vfs != NULL) {
        ow_vfs_unmount(g_vfs);
    }
    g_vfs = nv;
#if defined(OW_BRIDGE_HAVE_AUDIO) && OW_BRIDGE_HAVE_AUDIO
    bridge_sync_audio_singleton_cfg();
#endif
    return OW_VFS_OK;
}

static void OW_P3_CALL p3_vfs_unmount(void)
{
    if (g_vfs != NULL) {
        ow_vfs_unmount(g_vfs);
        g_vfs = NULL;
#if defined(OW_BRIDGE_HAVE_AUDIO) && OW_BRIDGE_HAVE_AUDIO
        bridge_sync_audio_singleton_cfg();
#endif
    }
}

static int32_t OW_P3_CALL p3_vfs_resolve(const char *rel_path, char *out_os_path,
                                         uint32_t out_cap, int32_t *out_is_overlay)
{
    int is_ov = 0;
    int rc;
    if (g_vfs == NULL) {
        return OW_VFS_ERR_INVALID;
    }
    rc = ow_vfs_resolve(g_vfs, rel_path, out_os_path, (size_t)out_cap, &is_ov);
    if (out_is_overlay != NULL) {
        *out_is_overlay = (int32_t)is_ov;
    }
    return (int32_t)rc;
}

static int32_t OW_P3_CALL p3_vfs_resolve_write(const char *rel_path, char *out_os_path,
                                               uint32_t out_cap)
{
    if (g_vfs == NULL) {
        return OW_VFS_ERR_INVALID;
    }
    return (int32_t)ow_vfs_resolve_write(g_vfs, rel_path, out_os_path, (size_t)out_cap);
}

/* ---------------------------------------------------------------------------
 * Renderer Adapter (ow_p3_renderer_api)
 * --------------------------------------------------------------------------- */

static int32_t OW_P3_CALL p3_ren_init(void *native_hwnd, const ow_visual_switches *sw)
{
#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
    ow_renderer_config rcfg;
    ow_visual_switches resolved;
    int rc;

    if (g_ren != NULL) {
        ow_renderer_destroy(g_ren);
        g_ren = NULL;
    }

    if (sw != NULL) {
        resolved = *sw;
    } else {
        ow_phase3_resolve_visual_switches(&g_cfg, &resolved);
    }

    memset(&rcfg, 0, sizeof(rcfg));
    rcfg.visual       = resolved;
    rcfg.offscreen    = (native_hwnd == NULL) ? 1 : 0;
    rcfg.window_w     = resolved.width;
    rcfg.window_h     = resolved.height;
    rcfg.title        = "OpenOutwars Phase 3";
    rcfg.tex_dump_dir = (g_cfg.tex_dump_dir[0] != '\0') ? g_cfg.tex_dump_dir : NULL;
    rcfg.tex_pack_dir = (g_cfg.tex_pack_dir[0] != '\0') ? g_cfg.tex_pack_dir : NULL;

    if (g_cfg.renderer == OW_REN_SDL3GPU) {
        rc = ow_renderer_create_sdl3gpu(&rcfg, &g_ren);
    } else {
        rc = ow_renderer_create_gl3(&rcfg, &g_ren);
    }
    if (rc == 0) {
        const char *every_env = getenv("OW_CAPTURE_EVERY");
        g_ren_w = resolved.width;
        g_ren_h = resolved.height;
        g_ren_preset = resolved.preset;
        g_ren_frames_presented = 0u;
        g_ren_scene_frames = 0u;
        g_ren_frames_captured = 0u;
        g_ren_packets_submitted = 0u;
        g_ren_frame_had_packets = 0;
        g_ren_capture_every = (every_env != NULL && atoi(every_env) > 0)
                            ? (uint32_t)atoi(every_env) : 0u;
        memset(&g_ren_last_tex_stats, 0, sizeof(g_ren_last_tex_stats));
    }
    return (int32_t)rc;
#else
    (void)native_hwnd;
    (void)sw;
    return -1;
#endif
}

static void OW_P3_CALL p3_ren_shutdown(void)
{
#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
    if (g_ren != NULL) {
        bridge_write_stats_summary();
        ow_renderer_destroy(g_ren);
        g_ren = NULL;
    }
#endif
}

static int32_t OW_P3_CALL p3_ren_resize(int32_t width, int32_t height)
{
#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
    int rc = g_ren ? ow_renderer_resize(g_ren, width, height) : -1;
    if (rc == 0) {
        g_ren_w = width;
        g_ren_h = height;
    }
    return (int32_t)rc;
#else
    (void)width;
    (void)height;
    return -1;
#endif
}

static int32_t OW_P3_CALL p3_ren_set_visual_mode(const ow_visual_switches *sw)
{
#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
    int rc = g_ren ? ow_renderer_set_visual_mode(g_ren, sw) : -1;
    if (rc == 0 && sw != NULL) {
        g_ren_w = sw->width;
        g_ren_h = sw->height;
        g_ren_preset = sw->preset;
    }
    return (int32_t)rc;
#else
    (void)sw;
    return -1;
#endif
}

static void OW_P3_CALL p3_ren_set_atmosphere(const ow_p3_atmosphere *atmo)
{
#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
    if (g_ren != NULL) {
        ow_renderer_set_atmosphere(g_ren, atmo);
    }
#else
    (void)atmo;
#endif
}

static int32_t OW_P3_CALL p3_ren_upload_texture(uint32_t slot, const ow_p3_tex_desc *tex)
{
#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
    return g_ren ? (int32_t)ow_renderer_upload_texture(g_ren, slot, tex) : -1;
#else
    (void)slot;
    (void)tex;
    return -1;
#endif
}

static void OW_P3_CALL p3_ren_clear_textures(void)
{
#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
    if (g_ren != NULL) {
        ow_renderer_clear_textures(g_ren);
    }
#endif
}

static void OW_P3_CALL p3_ren_begin_frame(void)
{
#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
    if (g_ren != NULL) {
        g_ren_frame_had_packets = 0;
        ow_renderer_begin_frame(g_ren);
    }
#endif
}

static int32_t OW_P3_CALL p3_ren_submit_d3d_packet(const uint8_t *packet,
                                                   uint32_t packet_bytes)
{
#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
    int rc;
    if (g_ren == NULL) {
        return -1;
    }
    rc = ow_renderer_submit_d3d_packet(g_ren, packet, packet_bytes);
    if (rc >= 0) {
        g_ren_packets_submitted++;
        g_ren_frame_had_packets = 1;
    }
    return (int32_t)rc;
#else
    (void)packet;
    (void)packet_bytes;
    return -1;
#endif
}

static void OW_P3_CALL p3_ren_upload_2d_rgb565(const uint16_t *pixels, int32_t w, int32_t h,
                                               int32_t pitch_bytes, int32_t transparent_zero)
{
#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
    if (g_ren != NULL) {
        if (pixels == NULL || w <= 0 || h <= 0) {
            ow_renderer_clear_2d_overlay(g_ren);
        } else {
            ow_renderer_upload_2d_rgb565(g_ren, pixels, w, h, pitch_bytes, transparent_zero);
        }
    }
#else
    (void)pixels;
    (void)w;
    (void)h;
    (void)pitch_bytes;
    (void)transparent_zero;
#endif
}

static void OW_P3_CALL p3_ren_end_frame(void)
{
#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
    if (g_ren != NULL) {
        ow_renderer_end_frame(g_ren);
    }
#endif
}

static void OW_P3_CALL p3_ren_present(void)
{
#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
    if (g_ren != NULL) {
        int is_scene = 0;
        ow_renderer_present(g_ren);
        g_ren_frames_presented++;
        if (g_ren_frame_had_packets) {
            g_ren_scene_frames++;
        }
        if (bridge_should_capture_frame(g_ren_frames_presented, g_ren_scene_frames,
                                        g_ren_frame_had_packets, &is_scene) &&
            g_ren_w > 0 && g_ren_h > 0) {
            size_t bytes = (size_t)g_ren_w * (size_t)g_ren_h * 4u;
            uint8_t *rgba = (uint8_t *)malloc(bytes);
            if (rgba != NULL) {
                if (ow_renderer_readback_rgba(g_ren, rgba, g_ren_w, g_ren_h) == 0) {
                    char png_path[OW_PHASE3_PATH_CAP + 48];
                    bridge_ensure_dir(g_cfg.capture_dir);
                    if (is_scene) {
                        snprintf(png_path, sizeof(png_path), "%s/scene_%04u.png",
                                 g_cfg.capture_dir, (unsigned)g_ren_scene_frames);
                    } else {
                        snprintf(png_path, sizeof(png_path), "%s/frame_%04u.png",
                                 g_cfg.capture_dir, (unsigned)g_ren_frames_presented);
                    }
                    if (ow_png_write_rgba(png_path, (uint32_t)g_ren_w, (uint32_t)g_ren_h, rgba) == 0) {
                        g_ren_frames_captured++;
                        bridge_write_stats_summary();
                    }
                }
                free(rgba);
            }
        }
    }
#endif
}

static int32_t OW_P3_CALL p3_ren_readback_rgba(uint8_t *dst_rgba, int32_t w, int32_t h)
{
#if defined(OW_BRIDGE_HAVE_RENDERER) && OW_BRIDGE_HAVE_RENDERER
    return g_ren ? (int32_t)ow_renderer_readback_rgba(g_ren, dst_rgba, w, h) : -1;
#else
    (void)dst_rgba;
    (void)w;
    (void)h;
    return -1;
#endif
}

/* ---------------------------------------------------------------------------
 * Stub fallbacks when Input or Audio is compiled out
 * --------------------------------------------------------------------------- */

#if !defined(OW_BRIDGE_HAVE_INPUT) || !OW_BRIDGE_HAVE_INPUT
static int32_t  OW_P3_CALL stub_input_init(void) { return -1; }
static void     OW_P3_CALL stub_input_shutdown(void) {}
static int32_t  OW_P3_CALL stub_input_pump(void) { return 1; }
static void     OW_P3_CALL stub_input_dik(uint8_t out_keys[256]) { if (out_keys) memset(out_keys, 0, 256u); }
static uint32_t OW_P3_CALL stub_input_events(ow_p3_dik_event *e, uint32_t m) { (void)e; (void)m; return 0u; }
static void     OW_P3_CALL stub_input_ptr(ow_p3_pointer_state *p) { if (p) memset(p, 0, sizeof(*p)); }
static void     OW_P3_CALL stub_input_pad(ow_p3_gamepad_state *p) { if (p) { memset(p, 0, sizeof(*p)); p->pov_angle = -1; } }
static int32_t  OW_P3_CALL stub_input_reload(const char *p) { (void)p; return -1; }
#endif

#if !defined(OW_BRIDGE_HAVE_AUDIO) || !OW_BRIDGE_HAVE_AUDIO
static int32_t OW_P3_CALL stub_audio_init(void) { return -1; }
static void    OW_P3_CALL stub_audio_shutdown(void) {}
static int32_t OW_P3_CALL stub_audio_load_bank(uint32_t s, const char *p) { (void)s; (void)p; return -1; }
static void    OW_P3_CALL stub_audio_unload_bank(uint32_t s) { (void)s; }
static void    OW_P3_CALL stub_audio_listener(const ow_p3_listener *l) { (void)l; }
static int32_t OW_P3_CALL stub_audio_start(const ow_p3_sound_packet *p) { (void)p; return 0; }
static void    OW_P3_CALL stub_audio_update(const ow_p3_sound_packet *p) { (void)p; }
static void    OW_P3_CALL stub_audio_stop(const ow_p3_sound_packet *p) { (void)p; }
static void    OW_P3_CALL stub_audio_flush(int32_t ch) { (void)ch; }
static int32_t OW_P3_CALL stub_audio_vload(const char *p, int32_t s) { (void)p; (void)s; return -1; }
static int32_t OW_P3_CALL stub_audio_vplay(int32_t s) { (void)s; return -1; }
static void    OW_P3_CALL stub_audio_vstop(void) {}
static void    OW_P3_CALL stub_audio_vfree(int32_t s) { (void)s; }
static int32_t OW_P3_CALL stub_audio_vdone(void) { return 1; }
static int32_t OW_P3_CALL stub_audio_cd(uint32_t c, int32_t a) { (void)c; (void)a; return -1; }
#endif

/* ---------------------------------------------------------------------------
 * Networking Adapter (ow_p3_net_api)
 * --------------------------------------------------------------------------- */

#if defined(OW_BRIDGE_HAVE_NET) && OW_BRIDGE_HAVE_NET
static void p3_session_to_net(const ow_p3_net_session_desc *src, ow_net_session_desc *dst)
{
    ow_net_session_desc_defaults(dst);
    if (src == NULL) {
        return;
    }
    copy_cstr_cap(dst->name,      sizeof(dst->name),      src->name);
    copy_cstr_cap(dst->mission,   sizeof(dst->mission),   src->mission);
    copy_cstr_cap(dst->host_addr, sizeof(dst->host_addr), src->host_addr);
    dst->max_players = (src->max_players > 0u) ? src->max_players : OW_NET_MAX_PEERS;
    dst->cur_players = src->cur_players;
    dst->flags       = src->flags;
    dst->signal_port = (uint16_t)(src->port & 0xFFFFu);
}

static void net_session_to_p3(const ow_net_session_desc *src, ow_p3_net_session_desc *dst)
{
    memset(dst, 0, sizeof(*dst));
    if (src == NULL) {
        return;
    }
    copy_cstr_cap(dst->name,      sizeof(dst->name),      src->name);
    copy_cstr_cap(dst->mission,   sizeof(dst->mission),   src->mission);
    copy_cstr_cap(dst->host_addr, sizeof(dst->host_addr), src->host_addr);
    dst->max_players = src->max_players;
    dst->cur_players = src->cur_players;
    dst->flags       = src->flags;
    dst->port        = (uint32_t)src->signal_port;
}
#endif

static void OW_P3_CALL p3_net_shutdown(void)
{
#if defined(OW_BRIDGE_HAVE_NET) && OW_BRIDGE_HAVE_NET
    if (g_net != NULL) {
        ow_net_shutdown(g_net);
        ow_net_destroy(g_net);
        g_net = NULL;
    }
    if (g_loopback_hub != NULL) {
        ow_net_loopback_hub_destroy(g_loopback_hub);
        g_loopback_hub = NULL;
    }
#endif
}

static int32_t OW_P3_CALL p3_net_init(int32_t backend)
{
#if defined(OW_BRIDGE_HAVE_NET) && OW_BRIDGE_HAVE_NET
    int32_t sel = (backend != OW_NET_LEGACY) ? backend : g_cfg.net;
    ow_net_config ncfg;
    char serve_misn_dir[OW_PHASE3_PATH_CAP + 16];
    int rc;

    if (g_net != NULL) {
        ow_net_shutdown(g_net);
        ow_net_destroy(g_net);
        g_net = NULL;
    }

    if (sel == OW_NET_LEGACY) {
        sel = OW_NET_NONE;
    }

    switch (sel) {
    case OW_NET_NONE:
        g_net = ow_net_create_none();
        break;
    case OW_NET_LOOPBACK:
        if (g_loopback_hub == NULL) {
            g_loopback_hub = ow_net_loopback_hub_create();
            if (g_loopback_hub == NULL) {
                return OW_NET_ERR_NOMEM;
            }
        }
        g_net = ow_net_create_loopback();
        break;
    case OW_NET_DPLAY:
        g_net = ow_net_create_dplay_bridge();
        break;
    case OW_NET_WEBRTC:
        g_net = ow_net_create_webrtc();
        break;
    default:
        return OW_NET_ERR_INVALID;
    }

    if (g_net == NULL) {
        return OW_NET_ERR_UNSUPPORTED;
    }

    ow_net_config_defaults(&ncfg);
    ncfg.local_callsign = "Vespera";
    if (g_cfg.net_signal[0] != '\0') {
        if (strcmp(g_cfg.net_signal, "lan-ephemeral") == 0) {
            ncfg.signal_url         = "lan";
            ncfg.ephemeral_lan_port = 1;
            ncfg.signal_port        = 0u;
        } else {
            ncfg.signal_url = g_cfg.net_signal;
        }
    }
    if (g_cfg.ice_servers[0] != '\0') {
        ncfg.ice_servers = g_cfg.ice_servers;
    }
    if (g_cfg.custom_misn_dir[0] != '\0') {
        ncfg.custom_missions_dir = g_cfg.custom_misn_dir;
    }

    /* If a game directory is configured, locate its misn/ subfolder read-only for serving. */
    serve_misn_dir[0] = '\0';
    if (g_vfs != NULL) {
        char probe[OW_PHASE3_PATH_CAP];
        if (ow_vfs_resolve(g_vfs, "misn/Mik01.mis", probe, sizeof(probe), NULL) == 1) {
            char *slash = strrchr(probe, '/');
            char *bslash = strrchr(probe, '\\');
            char *sep = (bslash != NULL && (slash == NULL || bslash > slash)) ? bslash : slash;
            if (sep != NULL) {
                *sep = '\0';
                copy_cstr_cap(serve_misn_dir, sizeof(serve_misn_dir), probe);
            }
        }
    }
    if (serve_misn_dir[0] == '\0' && g_cfg.game_dir[0] != '\0') {
        snprintf(serve_misn_dir, sizeof(serve_misn_dir), "%s/misn", g_cfg.game_dir);
    }
    if (serve_misn_dir[0] != '\0') {
        ncfg.serve_missions_dir = serve_misn_dir;
    }
    if (sel == OW_NET_LOOPBACK) {
        ncfg.backend_ctx = g_loopback_hub;
    }

    rc = ow_net_init(g_net, &ncfg);
    if (rc != OW_NET_OK) {
        ow_net_destroy(g_net);
        g_net = NULL;
    }
    return (int32_t)rc;
#else
    (void)backend;
    return -1;
#endif
}

static int32_t OW_P3_CALL p3_net_host(const ow_p3_net_session_desc *desc)
{
#if defined(OW_BRIDGE_HAVE_NET) && OW_BRIDGE_HAVE_NET
    ow_net_session_desc nd;
    if (g_net == NULL) {
        return OW_NET_ERR_STATE;
    }
    p3_session_to_net(desc, &nd);
    return (int32_t)ow_net_host(g_net, &nd);
#else
    (void)desc;
    return -1;
#endif
}

static int32_t OW_P3_CALL p3_net_discover(ow_p3_net_session_desc *out_list,
                                          uint32_t max_items, uint32_t *out_count)
{
#if defined(OW_BRIDGE_HAVE_NET) && OW_BRIDGE_HAVE_NET
    ow_net_session_desc tmp[16];
    uint32_t cap = (max_items > 16u) ? 16u : max_items;
    uint32_t cnt = 0u;
    uint32_t i;
    int rc;

    if (out_count != NULL) {
        *out_count = 0u;
    }
    if (g_net == NULL) {
        return OW_NET_ERR_STATE;
    }
    rc = ow_net_discover(g_net, (cap > 0u) ? tmp : NULL, cap, &cnt, 200u);
    if (rc != OW_NET_OK) {
        return (int32_t)rc;
    }
    if (out_list != NULL) {
        for (i = 0; i < cnt && i < cap; i++) {
            net_session_to_p3(&tmp[i], &out_list[i]);
        }
    }
    if (out_count != NULL) {
        *out_count = cnt;
    }
    return OW_NET_OK;
#else
    (void)out_list;
    (void)max_items;
    if (out_count != NULL) *out_count = 0u;
    return -1;
#endif
}

static int32_t OW_P3_CALL p3_net_join(const char *address,
                                      const ow_p3_net_session_desc *desc)
{
#if defined(OW_BRIDGE_HAVE_NET) && OW_BRIDGE_HAVE_NET
    ow_net_session_desc nd;
    if (g_net == NULL) {
        return OW_NET_ERR_STATE;
    }
    p3_session_to_net(desc, &nd);
    return (int32_t)ow_net_join(g_net, address, (desc != NULL) ? &nd : NULL);
#else
    (void)address;
    (void)desc;
    return -1;
#endif
}

static void OW_P3_CALL p3_net_leave(void)
{
#if defined(OW_BRIDGE_HAVE_NET) && OW_BRIDGE_HAVE_NET
    if (g_net != NULL) {
        ow_net_leave(g_net);
    }
#endif
}

static int32_t OW_P3_CALL p3_net_send(uint32_t peer_id, const void *data,
                                      uint32_t len, uint32_t reliable)
{
#if defined(OW_BRIDGE_HAVE_NET) && OW_BRIDGE_HAVE_NET
    if (g_net == NULL) {
        return OW_NET_ERR_STATE;
    }
    return (int32_t)ow_net_send(g_net, peer_id, data, len, reliable ? 1 : 0);
#else
    (void)peer_id;
    (void)data;
    (void)len;
    (void)reliable;
    return -1;
#endif
}

static uint32_t OW_P3_CALL p3_net_poll(ow_p3_net_event *out_events, uint32_t max_events)
{
#if defined(OW_BRIDGE_HAVE_NET) && OW_BRIDGE_HAVE_NET
    ow_net_event tmp[32];
    uint32_t cap = (max_events > 32u) ? 32u : max_events;
    uint32_t n, i;

    if (g_net == NULL || out_events == NULL || cap == 0u) {
        return 0u;
    }
    n = ow_net_poll(g_net, tmp, cap);
    for (i = 0; i < n; i++) {
        out_events[i].type     = tmp[i].type;
        out_events[i].peer_id  = tmp[i].peer_id;
        out_events[i].reliable = tmp[i].reliable;
        out_events[i].data_len = tmp[i].data_len;
        /* Event payload buffer belongs to transport until next poll(). */
        out_events[i].data     = (uint8_t *)(uintptr_t)tmp[i].data;
    }
    return n;
#else
    (void)out_events;
    (void)max_events;
    return 0u;
#endif
}

static uint32_t OW_P3_CALL p3_net_local_peer_id(void)
{
#if defined(OW_BRIDGE_HAVE_NET) && OW_BRIDGE_HAVE_NET
    return g_net ? ow_net_local_peer_id(g_net) : OW_NET_PEER_NONE;
#else
    return 0u;
#endif
}

static int32_t OW_P3_CALL p3_net_download_mission(const char *url, const char *dest_name)
{
#if defined(OW_BRIDGE_HAVE_NET) && OW_BRIDGE_HAVE_NET
    char saved[OW_PHASE3_PATH_CAP];
    if (g_net == NULL) {
        return OW_NET_ERR_STATE;
    }
    return (int32_t)ow_net_download_mission(g_net, url, dest_name, saved, sizeof(saved));
#else
    (void)url;
    (void)dest_name;
    return -1;
#endif
}

/* ---------------------------------------------------------------------------
 * Top-Level Bridge Lifecycle & Exported Entrypoint
 * --------------------------------------------------------------------------- */

static ow_phase3_api g_api;
static int           g_api_populated = 0;

static void OW_P3_CALL p3_bridge_shutdown(void)
{
    bridge_write_stats_summary();
    p3_net_shutdown();
    if (g_api_populated) {
        if (g_api.audio.shutdown != NULL) {
            g_api.audio.shutdown();
        }
        if (g_api.input.shutdown != NULL) {
            g_api.input.shutdown();
        }
    }
    p3_ren_shutdown();
    p3_vfs_unmount();
    g_initialized = 0;
}

static int32_t OW_P3_CALL p3_bridge_init(const ow_phase3_config *cfg)
{
    if (cfg != NULL) {
        if (cfg->struct_size != 0u && cfg->struct_size != (uint32_t)sizeof(ow_phase3_config)) {
            return -1;
        }
        g_cfg = *cfg;
        g_cfg.struct_size = (uint32_t)sizeof(ow_phase3_config);
    } else {
        ow_phase3_config_from_env(&g_cfg, bridge_std_getenv, NULL);
    }

    if (g_cfg.game_dir[0] != '\0') {
        const char *ov = (g_cfg.custom_misn_dir[0] != '\0') ? g_cfg.custom_misn_dir : NULL;
        (void)p3_vfs_mount(g_cfg.game_dir, ov);
    }

#if defined(OW_BRIDGE_HAVE_AUDIO) && OW_BRIDGE_HAVE_AUDIO
    bridge_sync_audio_singleton_cfg();
#endif

    g_initialized = 1;
    return 0;
}

#if defined(OW_BRIDGE_HAVE_INPUT) && OW_BRIDGE_HAVE_INPUT
static int32_t OW_P3_CALL p3_input_init_bridge(void)
{
    int32_t rc = g_sdl_input_api.init();
    if (rc != 0) {
        return rc;
    }
    if (g_cfg.input_config[0] != '\0' && g_sdl_input_api.reload_bindings != NULL) {
        FILE *f = fopen(g_cfg.input_config, "rb");
        if (f != NULL) {
            fclose(f);
            if (g_sdl_input_api.reload_bindings(g_cfg.input_config) != 0) {
                g_sdl_input_api.shutdown();
                return -1;
            }
        }
    }
    return 0;
}
#endif

static void populate_api_table(void)
{
    if (g_api_populated) {
        return;
    }
    memset(&g_api, 0, sizeof(g_api));
    g_api.abi_version    = OW_PHASE3_ABI_VERSION;
    g_api.struct_size    = (uint32_t)sizeof(ow_phase3_api);
    g_api.version_string = "OpenOutwars Phase 3 (0.3.0)";
    g_api.init           = p3_bridge_init;
    g_api.shutdown       = p3_bridge_shutdown;

    g_api.vfs.mount         = p3_vfs_mount;
    g_api.vfs.unmount       = p3_vfs_unmount;
    g_api.vfs.resolve       = p3_vfs_resolve;
    g_api.vfs.resolve_write = p3_vfs_resolve_write;

    g_api.renderer.init              = p3_ren_init;
    g_api.renderer.shutdown          = p3_ren_shutdown;
    g_api.renderer.resize            = p3_ren_resize;
    g_api.renderer.set_visual_mode   = p3_ren_set_visual_mode;
    g_api.renderer.set_atmosphere    = p3_ren_set_atmosphere;
    g_api.renderer.upload_texture    = p3_ren_upload_texture;
    g_api.renderer.clear_textures    = p3_ren_clear_textures;
    g_api.renderer.begin_frame       = p3_ren_begin_frame;
    g_api.renderer.submit_d3d_packet = p3_ren_submit_d3d_packet;
    g_api.renderer.upload_2d_rgb565  = p3_ren_upload_2d_rgb565;
    g_api.renderer.end_frame         = p3_ren_end_frame;
    g_api.renderer.present           = p3_ren_present;
    g_api.renderer.readback_rgba     = p3_ren_readback_rgba;

#if defined(OW_BRIDGE_HAVE_INPUT) && OW_BRIDGE_HAVE_INPUT
    ow_sdl3_input_fill_api(&g_sdl_input_api);
    g_api.input      = g_sdl_input_api;
    g_api.input.init = p3_input_init_bridge;
#else
    g_api.input.init            = stub_input_init;
    g_api.input.shutdown        = stub_input_shutdown;
    g_api.input.pump_events     = stub_input_pump;
    g_api.input.read_dik_state  = stub_input_dik;
    g_api.input.read_dik_events = stub_input_events;
    g_api.input.read_pointer    = stub_input_ptr;
    g_api.input.read_gamepad    = stub_input_pad;
    g_api.input.reload_bindings = stub_input_reload;
#endif

#if defined(OW_BRIDGE_HAVE_AUDIO) && OW_BRIDGE_HAVE_AUDIO
    ow_sdl3_audio_fill_api(&g_api.audio);
#else
    g_api.audio.init             = stub_audio_init;
    g_api.audio.shutdown         = stub_audio_shutdown;
    g_api.audio.load_gry_bank    = stub_audio_load_bank;
    g_api.audio.unload_gry_bank  = stub_audio_unload_bank;
    g_api.audio.refresh_listener = stub_audio_listener;
    g_api.audio.start_packet     = stub_audio_start;
    g_api.audio.update_packet    = stub_audio_update;
    g_api.audio.stop_packet      = stub_audio_stop;
    g_api.audio.flush_channels   = stub_audio_flush;
    g_api.audio.voice_load       = stub_audio_vload;
    g_api.audio.voice_play       = stub_audio_vplay;
    g_api.audio.voice_stop       = stub_audio_vstop;
    g_api.audio.voice_free       = stub_audio_vfree;
    g_api.audio.voice_is_done    = stub_audio_vdone;
    g_api.audio.cd_command       = stub_audio_cd;
#endif

    g_api.net.init             = p3_net_init;
    g_api.net.shutdown         = p3_net_shutdown;
    g_api.net.host             = p3_net_host;
    g_api.net.discover         = p3_net_discover;
    g_api.net.join             = p3_net_join;
    g_api.net.leave            = p3_net_leave;
    g_api.net.send             = p3_net_send;
    g_api.net.poll             = p3_net_poll;
    g_api.net.local_peer_id    = p3_net_local_peer_id;
    g_api.net.download_mission = p3_net_download_mission;

    g_api_populated = 1;
}

OW_P3_EXPORT const ow_phase3_api *OW_P3_CALL ow_phase3_get_api(uint32_t expected_abi)
{
    if (expected_abi != OW_PHASE3_ABI_VERSION) {
        return NULL;
    }
    populate_api_table();
    (void)g_initialized;
    return &g_api;
}

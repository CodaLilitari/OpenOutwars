/* 32-bit Watcom Phase 2 <-> Phase 3 opt-in runtime bridge.
 *
 * Strict legacy default:
 *   - ow_p3_probe_env() only inspects OW_* environment variables (zero
 *     LoadLibraryA inside DllMain).
 *   - If all five backend selectors resolve to LEGACY (0), ow_phase3.dll is
 *     never loaded and every hook site stays on the exact Phase 2 path.
 *   - When opted in, ow_phase3.dll loads lazily on the first post-DllMain
 *     cut-point, binds ow_phase3_get_api(OW_PHASE3_ABI_VERSION), and routes
 *     VFS, renderer, audio, input, and networking (via a 32-bit C
 *     IDirectPlay3A COM vtable) through the flat C89 Phase 3 ABI.
 */

#include "phase3_bridge.h"

#include <string.h>

#if defined(_WIN32) || defined(__WATCOMC__)
#define P3_STD __stdcall
extern void *P3_STD LoadLibraryA(const char *name);
extern int32_t P3_STD FreeLibrary(void *module);
extern void *P3_STD GetProcAddress(void *module, const char *name);
extern uint32_t P3_STD GetEnvironmentVariableA(const char *name, char *buf,
                                               uint32_t size);
#endif

/* DirectPlay 5 / IDirectPlay3A status & flag constants */
#define OW_DP_OK                 0
#define OW_DP_E_NOTIMPL          ((int32_t)0x80004001u)
#define OW_DP_E_INVALIDARG       ((int32_t)0x80070057u)
#define OW_DP_E_FAIL             ((int32_t)0x80004005u)
#define OW_DP_ERR_BUFFERTOOSMALL ((int32_t)0x8877001Eu)
#define OW_DP_ERR_NOMESSAGES     ((int32_t)0x887700BEu)
#define OW_DP_OPEN_JOIN          0x00000001u
#define OW_DP_OPEN_CREATE        0x00000002u
#define OW_DP_SEND_GUARANTEED    0x00000001u
#define OW_DP_SESSIONDESC2_SIZE  0x50u
#define OW_DP_MAX_SLOTS          512u

typedef struct ow_p3_tex_sig {
    int32_t        valid;
    const uint8_t *pixels;
    const void    *palette;
    uint32_t       width;
    uint32_t       height;
    uint32_t       is_565;
} ow_p3_tex_sig;

/* Bridge singleton state */
static ow_p3_log_fn          g_log = NULL;
static ow_phase3_config      g_cfg;
static ow_visual_switches    g_sw;
static char                  g_exe_dir[OW_PHASE3_PATH_CAP];
static char                  g_dll_override[OW_PHASE3_PATH_CAP];
static int32_t               g_probed = 0;
static int32_t               g_want_any = 0;
static int32_t               g_load_attempted = 0;
static int32_t               g_is_mock = 0;
static uint32_t              g_dll_load_attempts = 0u;
static void                 *g_dll_module = NULL;
static const ow_phase3_api  *g_api = NULL;

static int32_t               g_vfs_ready = 0;
static int32_t               g_ren_ready = 0;
static int32_t               g_ren_init_attempted = 0;
static int32_t               g_ren_frame_open = 0;
static uint32_t              g_ren_frame_packets = 0u;
static int32_t               g_audio_ready = 0;
static int32_t               g_input_ready = 0;
static int32_t               g_net_ready = 0;
static uint32_t              g_inp_seq = 0u;

static ow_p3_tex_sig         g_tex_sigs[OW_DP_MAX_SLOTS];
static ow_p3_dp3_object      g_dp3_singleton;
static uint8_t               g_aud_slot_ttl[OW_PHASE3_MAX_CHANNELS];

/* Runtime telemetry counters logged on init/summary */
static uint32_t g_stat_vfs_hits = 0u;
static uint32_t g_stat_ren_tex_uploads = 0u;
static uint32_t g_stat_ren_packets = 0u;
static uint32_t g_stat_ren_frames = 0u;
static uint32_t g_stat_ren_backbuf = 0u;
static uint32_t g_stat_aud_starts = 0u;
static uint32_t g_stat_aud_updates = 0u;
static uint32_t g_stat_aud_stops = 0u;
static uint32_t g_stat_aud_flushes = 0u;
static uint32_t g_stat_aud_voices = 0u;
static uint32_t g_stat_aud_cd = 0u;
static uint32_t g_stat_inp_reads = 0u;
static uint32_t g_stat_net_dp3_calls = 0u;

/* ---------------------------------------------------------------------------
 * Minimal C89 string / formatting / env helpers (zero CRT/user32 bloat)
 * --------------------------------------------------------------------------- */

static uint8_t p3_tolower(uint8_t c)
{
    if (c >= (uint8_t)'A' && c <= (uint8_t)'Z') {
        return (uint8_t)(c + 0x20u);
    }
    return c;
}

static int32_t p3_streq_ci(const char *a, const char *b)
{
    if (a == NULL || b == NULL) {
        return 0;
    }
    while (*a != '\0' && *b != '\0') {
        if (p3_tolower((uint8_t)*a) != p3_tolower((uint8_t)*b)) {
            return 0;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0') ? 1 : 0;
}

static void p3_copy_str(char *dst, size_t cap, const char *src)
{
    size_t len;
    if (dst == NULL || cap == 0u) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    len = strlen(src);
    if (len >= cap) {
        len = cap - 1u;
    }
    if (len > 0u) {
        memcpy(dst, src, len);
    }
    dst[len] = '\0';
}

static size_t p3_append_str(char *buf, size_t cap, size_t pos, const char *s)
{
    if (buf == NULL || cap == 0u || s == NULL) {
        return pos;
    }
    while (*s != '\0' && pos + 1u < cap) {
        buf[pos++] = *s++;
    }
    buf[pos] = '\0';
    return pos;
}

static size_t p3_append_uint(char *buf, size_t cap, size_t pos, uint32_t v)
{
    char tmp[16];
    size_t n = 0u;
    if (v == 0u) {
        return p3_append_str(buf, cap, pos, "0");
    }
    while (v > 0u && n < sizeof(tmp)) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u && pos + 1u < cap) {
        buf[pos++] = tmp[--n];
    }
    buf[pos] = '\0';
    return pos;
}

static size_t p3_append_int(char *buf, size_t cap, size_t pos, int32_t v)
{
    uint32_t mag;
    if (v < 0) {
        pos = p3_append_str(buf, cap, pos, "-");
        mag = (uint32_t)(-(v + 1)) + 1u;
    } else {
        mag = (uint32_t)v;
    }
    return p3_append_uint(buf, cap, pos, mag);
}

static void p3_log_line(const char *msg)
{
    if (g_log != NULL && msg != NULL) {
        g_log(msg);
    }
}

static uint16_t p3_rd16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static int16_t p3_rd16s(const uint8_t *p)
{
    return (int16_t)p3_rd16(p);
}

static void p3_wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static uint32_t p3_rd32(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, sizeof(v));
    return v;
}

static void p3_wr32(uint8_t *p, uint32_t v)
{
    memcpy(p, &v, sizeof(v));
}

static float p3_rd_f32(const uint8_t *p)
{
    float v;
    memcpy(&v, p, sizeof(v));
    return v;
}

static void p3_wr_f32(uint8_t *p, float v)
{
    memcpy(p, &v, sizeof(v));
}

static int32_t p3_parse_nonneg(const char *s, int32_t *out_val)
{
    uint32_t acc = 0u;
    size_t digits = 0u;
    if (s == NULL || *s == '\0') {
        return 0;
    }
    while (*s != '\0') {
        uint32_t d;
        if (*s < '0' || *s > '9') {
            return 0;
        }
        d = (uint32_t)(*s - '0');
        if (acc > 214748364u || (acc == 214748364u && d > 7u)) {
            return 0;
        }
        acc = acc * 10u + d;
        digits++;
        s++;
    }
    if (digits == 0u) {
        return 0;
    }
    *out_val = (int32_t)acc;
    return 1;
}

static int32_t p3_parse_tristate(const char *s, int32_t *out_val)
{
    if (s == NULL) {
        return 0;
    }
    if (p3_streq_ci(s, "auto")) {
        *out_val = -1;
        return 1;
    }
    if (p3_streq_ci(s, "0") || p3_streq_ci(s, "false") ||
        p3_streq_ci(s, "off") || p3_streq_ci(s, "no")) {
        *out_val = 0;
        return 1;
    }
    if (p3_streq_ci(s, "1") || p3_streq_ci(s, "true") ||
        p3_streq_ci(s, "on") || p3_streq_ci(s, "yes")) {
        *out_val = 1;
        return 1;
    }
    return 0;
}

static int32_t p3_parse_res(const char *s, int32_t *out_w, int32_t *out_h)
{
    const char *sep;
    char wbuf[16];
    size_t wlen;
    int32_t w = 0, h = 0;

    if (s == NULL) {
        return 0;
    }
    sep = strchr(s, 'x');
    if (sep == NULL) {
        sep = strchr(s, 'X');
    }
    if (sep == NULL) {
        return 0;
    }
    wlen = (size_t)(sep - s);
    if (wlen == 0u || wlen >= sizeof(wbuf)) {
        return 0;
    }
    memcpy(wbuf, s, wlen);
    wbuf[wlen] = '\0';
    if (!p3_parse_nonneg(wbuf, &w) || !p3_parse_nonneg(sep + 1, &h)) {
        return 0;
    }
    if (w < 320 || w > 16384 || h < 200 || h > 16384) {
        return 0;
    }
    *out_w = w;
    *out_h = h;
    return 1;
}

static void p3_config_defaults_local(ow_phase3_config *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->struct_size  = (uint32_t)sizeof(*cfg);
    cfg->renderer     = OW_REN_LEGACY;
    cfg->input        = OW_INPUT_LEGACY;
    cfg->audio        = OW_AUDIO_LEGACY;
    cfg->net          = OW_NET_LEGACY;
    cfg->vfs          = OW_VFS_LEGACY;
    cfg->visual_mode  = OW_VMODE_CLASSIC_D3D;
    cfg->fog_mode     = OW_FOG_AUTO;
    cfg->filter_mode  = OW_FILTER_AUTO;
    cfg->dither_16bit = -1;
    cfg->width        = 0;
    cfg->height       = 0;
    cfg->fps_cap      = -1;
    cfg->msaa_samples = -1;
    cfg->wide_fov     = -1;
    cfg->hd_textures  = -1;
}

static void p3_resolve_switches_local(const ow_phase3_config *cfg,
                                      ow_visual_switches *out_sw)
{
    int32_t preset;
    memset(out_sw, 0, sizeof(*out_sw));
    out_sw->struct_size = (uint32_t)sizeof(*out_sw);
    preset = (cfg != NULL) ? cfg->visual_mode : OW_VMODE_CLASSIC_D3D;
    out_sw->preset = preset;

    if (preset == OW_VMODE_CLASSIC_SW) {
        out_sw->fog_mode      = OW_FOG_PER_CHANNEL;
        out_sw->filter_mode   = OW_FILTER_NEAREST;
        out_sw->dither_16bit  = 1;
        out_sw->width         = 640;
        out_sw->height        = 480;
        out_sw->fps_cap       = 30;
        out_sw->msaa_samples  = 0;
        out_sw->wide_fov      = 0;
        out_sw->hd_textures   = 0;
        out_sw->depth_bits    = 16;
        out_sw->half_texel_uv = 0;
    } else if (preset == OW_VMODE_ENHANCED) {
        out_sw->fog_mode      = OW_FOG_SCALAR;
        out_sw->filter_mode   = OW_FILTER_ANISO;
        out_sw->dither_16bit  = 0;
        out_sw->width         = 1280;
        out_sw->height        = 720;
        out_sw->fps_cap       = 0;
        out_sw->msaa_samples  = 4;
        out_sw->wide_fov      = 1;
        out_sw->hd_textures   = 1;
        out_sw->depth_bits    = 24;
        out_sw->half_texel_uv = 0;
    } else {
        out_sw->preset        = OW_VMODE_CLASSIC_D3D;
        out_sw->fog_mode      = OW_FOG_SCALAR;
        out_sw->filter_mode   = OW_FILTER_D3D_FLAG80;
        out_sw->dither_16bit  = 0;
        out_sw->width         = 640;
        out_sw->height        = 480;
        out_sw->fps_cap       = 30;
        out_sw->msaa_samples  = 0;
        out_sw->wide_fov      = 0;
        out_sw->hd_textures   = 0;
        out_sw->depth_bits    = 16;
        out_sw->half_texel_uv = 1;
    }

    if (cfg == NULL) {
        return;
    }
    if (cfg->fog_mode == OW_FOG_PER_CHANNEL || cfg->fog_mode == OW_FOG_SCALAR) {
        out_sw->fog_mode = cfg->fog_mode;
    }
    if (cfg->filter_mode == OW_FILTER_NEAREST ||
        cfg->filter_mode == OW_FILTER_D3D_FLAG80 ||
        cfg->filter_mode == OW_FILTER_ANISO) {
        out_sw->filter_mode = cfg->filter_mode;
        out_sw->half_texel_uv = (cfg->filter_mode == OW_FILTER_D3D_FLAG80) ? 1 : 0;
    }
    if (cfg->dither_16bit >= 0) {
        out_sw->dither_16bit = cfg->dither_16bit ? 1 : 0;
    }
    if (cfg->width >= 320 && cfg->height >= 200) {
        out_sw->width  = cfg->width;
        out_sw->height = cfg->height;
    }
    if (cfg->fps_cap >= 0) {
        out_sw->fps_cap = cfg->fps_cap;
    }
    if (cfg->msaa_samples >= 0) {
        out_sw->msaa_samples = cfg->msaa_samples;
    }
    if (cfg->wide_fov >= 0) {
        out_sw->wide_fov = cfg->wide_fov ? 1 : 0;
    }
    if (cfg->hd_textures >= 0) {
        out_sw->hd_textures = cfg->hd_textures ? 1 : 0;
    }
}

#if defined(_WIN32) || defined(__WATCOMC__)
static char g_win32_env_buf[OW_PHASE3_PATH_CAP];

static const char *OW_P3_CALL win32_getenv_cb(const char *name, void *ctx)
{
    uint32_t n;
    (void)ctx;
    if (name == NULL) {
        return NULL;
    }
    n = GetEnvironmentVariableA(name, g_win32_env_buf, (uint32_t)sizeof(g_win32_env_buf));
    if (n == 0u || n >= (uint32_t)sizeof(g_win32_env_buf)) {
        return NULL;
    }
    return g_win32_env_buf;
}
#else
static const char *OW_P3_CALL win32_getenv_cb(const char *name, void *ctx)
{
    (void)name;
    (void)ctx;
    return NULL;
}
#endif

static const char *p3_read_env(const char *name, ow_phase3_getenv_fn cb, void *ctx)
{
    const char *v = (cb != NULL) ? cb(name, ctx) : NULL;
    if (v == NULL || v[0] == '\0') {
        return NULL;
    }
    return v;
}

static void p3_parse_env_into_cfg(ow_phase3_config *cfg,
                                  char dll_override[OW_PHASE3_PATH_CAP],
                                  ow_phase3_getenv_fn cb, void *ctx)
{
    const char *v;

    p3_config_defaults_local(cfg);
    dll_override[0] = '\0';

    v = p3_read_env("OW_RENDERER", cb, ctx);
    if (v != NULL) {
        if (p3_streq_ci(v, "legacy")) {
            cfg->renderer = OW_REN_LEGACY;
        } else if (p3_streq_ci(v, "gl3") || p3_streq_ci(v, "opengl") ||
                   p3_streq_ci(v, "opengl33")) {
            cfg->renderer = OW_REN_GL3;
        } else if (p3_streq_ci(v, "sdl3gpu") || p3_streq_ci(v, "gpu")) {
            cfg->renderer = OW_REN_SDL3GPU;
        }
    }

    v = p3_read_env("OW_VISUAL_MODE", cb, ctx);
    if (v != NULL) {
        if (p3_streq_ci(v, "classic_sw") || p3_streq_ci(v, "classic_software") ||
            p3_streq_ci(v, "sw")) {
            cfg->visual_mode = OW_VMODE_CLASSIC_SW;
        } else if (p3_streq_ci(v, "classic_d3d") || p3_streq_ci(v, "classic_direct3d") ||
                   p3_streq_ci(v, "d3d")) {
            cfg->visual_mode = OW_VMODE_CLASSIC_D3D;
        } else if (p3_streq_ci(v, "enhanced")) {
            cfg->visual_mode = OW_VMODE_ENHANCED;
        }
    }

    v = p3_read_env("OW_FOG_MODE", cb, ctx);
    if (v != NULL) {
        if (p3_streq_ci(v, "auto")) {
            cfg->fog_mode = OW_FOG_AUTO;
        } else if (p3_streq_ci(v, "per_channel") || p3_streq_ci(v, "sw") ||
                   p3_streq_ci(v, "software")) {
            cfg->fog_mode = OW_FOG_PER_CHANNEL;
        } else if (p3_streq_ci(v, "scalar") || p3_streq_ci(v, "d3d") ||
                   p3_streq_ci(v, "direct3d")) {
            cfg->fog_mode = OW_FOG_SCALAR;
        }
    }

    v = p3_read_env("OW_FILTER_MODE", cb, ctx);
    if (v != NULL) {
        if (p3_streq_ci(v, "auto")) {
            cfg->filter_mode = OW_FILTER_AUTO;
        } else if (p3_streq_ci(v, "nearest")) {
            cfg->filter_mode = OW_FILTER_NEAREST;
        } else if (p3_streq_ci(v, "d3d_flag80") || p3_streq_ci(v, "d3d")) {
            cfg->filter_mode = OW_FILTER_D3D_FLAG80;
        } else if (p3_streq_ci(v, "aniso") || p3_streq_ci(v, "anisotropic")) {
            cfg->filter_mode = OW_FILTER_ANISO;
        }
    }

    v = p3_read_env("OW_DITHER", cb, ctx);
    if (v != NULL) {
        int32_t tri = -1;
        if (p3_parse_tristate(v, &tri)) {
            cfg->dither_16bit = tri;
        }
    }

    v = p3_read_env("OW_RES", cb, ctx);
    if (v != NULL) {
        int32_t w = 0, h = 0;
        if (p3_parse_res(v, &w, &h)) {
            cfg->width  = w;
            cfg->height = h;
        }
    }

    v = p3_read_env("OW_FPS_CAP", cb, ctx);
    if (v != NULL) {
        int32_t fps = -1;
        if (p3_streq_ci(v, "auto")) {
            cfg->fps_cap = -1;
        } else if (p3_parse_nonneg(v, &fps) && fps <= 1000) {
            cfg->fps_cap = fps;
        }
    }

    v = p3_read_env("OW_MSAA", cb, ctx);
    if (v != NULL) {
        int32_t msaa = -1;
        if (p3_streq_ci(v, "auto")) {
            cfg->msaa_samples = -1;
        } else if (p3_parse_nonneg(v, &msaa) &&
                   (msaa == 0 || msaa == 1 || msaa == 2 ||
                    msaa == 4 || msaa == 8 || msaa == 16)) {
            cfg->msaa_samples = (msaa == 1) ? 0 : msaa;
        }
    }

    v = p3_read_env("OW_WIDE_FOV", cb, ctx);
    if (v != NULL) {
        int32_t tri = -1;
        if (p3_parse_tristate(v, &tri)) {
            cfg->wide_fov = tri;
        }
    }

    v = p3_read_env("OW_HD_TEX", cb, ctx);
    if (v != NULL) {
        int32_t tri = -1;
        if (p3_parse_tristate(v, &tri)) {
            cfg->hd_textures = tri;
        }
    }

    v = p3_read_env("OW_INPUT", cb, ctx);
    if (v != NULL) {
        if (p3_streq_ci(v, "legacy")) {
            cfg->input = OW_INPUT_LEGACY;
        } else if (p3_streq_ci(v, "sdl3")) {
            cfg->input = OW_INPUT_SDL3;
        }
    }

    v = p3_read_env("OW_AUDIO", cb, ctx);
    if (v != NULL) {
        if (p3_streq_ci(v, "legacy")) {
            cfg->audio = OW_AUDIO_LEGACY;
        } else if (p3_streq_ci(v, "sdl3")) {
            cfg->audio = OW_AUDIO_SDL3;
        }
    }

    v = p3_read_env("OW_NET", cb, ctx);
    if (v != NULL) {
        if (p3_streq_ci(v, "legacy")) {
            cfg->net = OW_NET_LEGACY;
        } else if (p3_streq_ci(v, "none")) {
            cfg->net = OW_NET_NONE;
        } else if (p3_streq_ci(v, "loopback")) {
            cfg->net = OW_NET_LOOPBACK;
        } else if (p3_streq_ci(v, "dplay") || p3_streq_ci(v, "directplay")) {
            cfg->net = OW_NET_DPLAY;
        } else if (p3_streq_ci(v, "webrtc")) {
            cfg->net = OW_NET_WEBRTC;
        }
    }

    v = p3_read_env("OW_VFS", cb, ctx);
    if (v != NULL) {
        if (p3_streq_ci(v, "legacy")) {
            cfg->vfs = OW_VFS_LEGACY;
        } else if (p3_streq_ci(v, "casefold") || p3_streq_ci(v, "vfs")) {
            cfg->vfs = OW_VFS_CASEFOLD;
        }
    }

    p3_copy_str(cfg->tex_dump_dir,    sizeof(cfg->tex_dump_dir),    p3_read_env("OW_TEX_DUMP_DIR", cb, ctx));
    p3_copy_str(cfg->tex_pack_dir,    sizeof(cfg->tex_pack_dir),    p3_read_env("OW_TEX_PACK_DIR", cb, ctx));
    p3_copy_str(cfg->capture_dir,     sizeof(cfg->capture_dir),     p3_read_env("OW_CAPTURE_DIR", cb, ctx));
    p3_copy_str(cfg->input_config,    sizeof(cfg->input_config),    p3_read_env("OW_INPUT_CONFIG", cb, ctx));
    p3_copy_str(cfg->sfx_dump_dir,    sizeof(cfg->sfx_dump_dir),    p3_read_env("OW_SFX_DUMP_DIR", cb, ctx));
    p3_copy_str(cfg->sfx_pack_dir,    sizeof(cfg->sfx_pack_dir),    p3_read_env("OW_SFX_PACK_DIR", cb, ctx));
    p3_copy_str(cfg->music_dir,       sizeof(cfg->music_dir),       p3_read_env("OW_MUSIC_DIR", cb, ctx));
    p3_copy_str(cfg->net_signal,      sizeof(cfg->net_signal),      p3_read_env("OW_NET_SIGNAL", cb, ctx));
    p3_copy_str(cfg->ice_servers,     sizeof(cfg->ice_servers),     p3_read_env("OW_ICE_SERVERS", cb, ctx));
    p3_copy_str(cfg->game_dir,        sizeof(cfg->game_dir),        p3_read_env("OW_GAME_DIR", cb, ctx));
    p3_copy_str(cfg->custom_misn_dir, sizeof(cfg->custom_misn_dir), p3_read_env("OW_CUSTOM_MISN_DIR", cb, ctx));
    p3_copy_str(dll_override,         OW_PHASE3_PATH_CAP,           p3_read_env("OW_PHASE3_DLL", cb, ctx));
}

static int32_t p3_cfg_any_enabled(const ow_phase3_config *cfg)
{
    return (cfg->renderer != OW_REN_LEGACY ||
            cfg->input    != OW_INPUT_LEGACY ||
            cfg->audio    != OW_AUDIO_LEGACY ||
            cfg->net      != OW_NET_LEGACY ||
            cfg->vfs      != OW_VFS_LEGACY) ? 1 : 0;
}

/* ---------------------------------------------------------------------------
 * Subsystem startup (called post-DllMain after ow_phase3.dll is bound)
 * --------------------------------------------------------------------------- */

static void p3_start_enabled_subsystems(void)
{
    char line[320];
    size_t pos;

    if (g_api == NULL) {
        return;
    }

    if (g_cfg.vfs != OW_VFS_LEGACY && g_api->vfs.mount != NULL && g_cfg.game_dir[0] != '\0') {
        const char *ov = (g_cfg.custom_misn_dir[0] != '\0') ? g_cfg.custom_misn_dir : NULL;
        int32_t rc = g_api->vfs.mount(g_cfg.game_dir, ov);
        if (rc == 0) {
            g_vfs_ready = 1;
        }
        pos = 0u;
        pos = p3_append_str(line, sizeof(line), pos, "owhook: [p3] vfs mount rc=");
        pos = p3_append_int(line, sizeof(line), pos, rc);
        pos = p3_append_str(line, sizeof(line), pos, " base=");
        pos = p3_append_str(line, sizeof(line), pos, g_cfg.game_dir);
        p3_log_line(line);
    }

    if (g_cfg.audio != OW_AUDIO_LEGACY && g_api->audio.init != NULL) {
        int32_t rc = g_api->audio.init();
        int32_t bank_rc = -1;
        if (rc == 0) {
            g_audio_ready = 1;
            if (g_api->audio.load_gry_bank != NULL) {
                bank_rc = g_api->audio.load_gry_bank(0u, "gry/oc.gry");
            }
        }
        pos = 0u;
        pos = p3_append_str(line, sizeof(line), pos, "owhook: [p3] audio sdl3 init rc=");
        pos = p3_append_int(line, sizeof(line), pos, rc);
        pos = p3_append_str(line, sizeof(line), pos, " oc.gry rc=");
        pos = p3_append_int(line, sizeof(line), pos, bank_rc);
        p3_log_line(line);
    }

    if (g_cfg.input != OW_INPUT_LEGACY && g_api->input.init != NULL) {
        int32_t rc = g_api->input.init();
        if (rc == 0) {
            g_input_ready = 1;
        }
        pos = 0u;
        pos = p3_append_str(line, sizeof(line), pos, "owhook: [p3] input sdl3 init rc=");
        pos = p3_append_int(line, sizeof(line), pos, rc);
        p3_log_line(line);
    }

    if (g_cfg.net != OW_NET_LEGACY && g_api->net.init != NULL) {
        int32_t rc = g_api->net.init(g_cfg.net);
        uint32_t local_id = 0u;
        if (rc == 0) {
            g_net_ready = 1;
            ow_p3_dp3_init(&g_dp3_singleton, g_api);
            if (g_api->net.local_peer_id != NULL) {
                local_id = g_api->net.local_peer_id();
            }
        }
        pos = 0u;
        pos = p3_append_str(line, sizeof(line), pos, "owhook: [p3] net init backend=");
        pos = p3_append_int(line, sizeof(line), pos, g_cfg.net);
        pos = p3_append_str(line, sizeof(line), pos, " rc=");
        pos = p3_append_int(line, sizeof(line), pos, rc);
        pos = p3_append_str(line, sizeof(line), pos, " local_peer=");
        pos = p3_append_uint(line, sizeof(line), pos, local_id);
        p3_log_line(line);
    }
}

void ow_p3_reset_for_test(void)
{
    g_log = NULL;
    p3_config_defaults_local(&g_cfg);
    p3_resolve_switches_local(&g_cfg, &g_sw);
    g_exe_dir[0] = '\0';
    g_dll_override[0] = '\0';
    g_probed = 0;
    g_want_any = 0;
    g_load_attempted = 0;
    g_is_mock = 0;
    g_dll_load_attempts = 0u;
    g_dll_module = NULL;
    g_api = NULL;
    g_vfs_ready = 0;
    g_ren_ready = 0;
    g_ren_init_attempted = 0;
    g_ren_frame_open = 0;
    g_ren_frame_packets = 0u;
    g_audio_ready = 0;
    g_input_ready = 0;
    g_net_ready = 0;
    g_inp_seq = 0u;
    memset(g_tex_sigs, 0, sizeof(g_tex_sigs));
    memset(&g_dp3_singleton, 0, sizeof(g_dp3_singleton));
    memset(g_aud_slot_ttl, 0, sizeof(g_aud_slot_ttl));
    g_stat_vfs_hits = 0u;
    g_stat_ren_tex_uploads = 0u;
    g_stat_ren_packets = 0u;
    g_stat_ren_frames = 0u;
    g_stat_ren_backbuf = 0u;
    g_stat_aud_starts = 0u;
    g_stat_aud_updates = 0u;
    g_stat_aud_stops = 0u;
    g_stat_aud_flushes = 0u;
    g_stat_aud_voices = 0u;
    g_stat_aud_cd = 0u;
    g_stat_inp_reads = 0u;
    g_stat_net_dp3_calls = 0u;
}

void ow_p3_probe_env_custom(ow_p3_log_fn log_fn, const char *exe_dir,
                            ow_phase3_getenv_fn getenv_cb, void *ctx)
{
    char line[320];
    size_t pos;

    g_log = log_fn;
    p3_copy_str(g_exe_dir, sizeof(g_exe_dir), exe_dir);
    p3_parse_env_into_cfg(&g_cfg, g_dll_override, getenv_cb, ctx);
    if (g_cfg.game_dir[0] == '\0' && g_exe_dir[0] != '\0') {
        p3_copy_str(g_cfg.game_dir, sizeof(g_cfg.game_dir), g_exe_dir);
    }
    p3_resolve_switches_local(&g_cfg, &g_sw);
    g_probed = 1;
    g_want_any = p3_cfg_any_enabled(&g_cfg);

    if (!g_want_any) {
        return;
    }

    pos = 0u;
    pos = p3_append_str(line, sizeof(line), pos, "owhook: [p3] opt-in detected ren=");
    pos = p3_append_int(line, sizeof(line), pos, g_cfg.renderer);
    pos = p3_append_str(line, sizeof(line), pos, " vmode=");
    pos = p3_append_int(line, sizeof(line), pos, g_sw.preset);
    pos = p3_append_str(line, sizeof(line), pos, " res=");
    pos = p3_append_int(line, sizeof(line), pos, g_sw.width);
    pos = p3_append_str(line, sizeof(line), pos, "x");
    pos = p3_append_int(line, sizeof(line), pos, g_sw.height);
    pos = p3_append_str(line, sizeof(line), pos, " audio=");
    pos = p3_append_int(line, sizeof(line), pos, g_cfg.audio);
    pos = p3_append_str(line, sizeof(line), pos, " input=");
    pos = p3_append_int(line, sizeof(line), pos, g_cfg.input);
    pos = p3_append_str(line, sizeof(line), pos, " net=");
    pos = p3_append_int(line, sizeof(line), pos, g_cfg.net);
    pos = p3_append_str(line, sizeof(line), pos, " vfs=");
    pos = p3_append_int(line, sizeof(line), pos, g_cfg.vfs);
    p3_log_line(line);
}

void ow_p3_probe_env(ow_p3_log_fn log_fn, const char *exe_dir)
{
    ow_p3_probe_env_custom(log_fn, exe_dir, win32_getenv_cb, NULL);
}

int32_t ow_p3_attach_mock_api_for_test(const ow_phase3_api *api,
                                       const ow_phase3_config *cfg,
                                       ow_p3_log_fn log_fn)
{
    ow_p3_reset_for_test();
    if (api == NULL || cfg == NULL) {
        return -1;
    }
    if (api->abi_version != OW_PHASE3_ABI_VERSION ||
        api->struct_size < (uint32_t)sizeof(ow_phase3_api)) {
        return -1;
    }
    g_log = log_fn;
    g_cfg = *cfg;
    g_cfg.struct_size = (uint32_t)sizeof(g_cfg);
    p3_resolve_switches_local(&g_cfg, &g_sw);
    g_probed = 1;
    g_want_any = p3_cfg_any_enabled(&g_cfg);
    g_load_attempted = 1;
    g_is_mock = 1;
    g_api = api;

    if (g_api->init != NULL && g_api->init(&g_cfg) != 0) {
        g_api = NULL;
        return -1;
    }
    p3_start_enabled_subsystems();
    return 0;
}

int32_t ow_p3_ensure_loaded(void)
{
    if (!g_want_any) {
        return 0;
    }
    if (g_api != NULL) {
        return 1;
    }
    if (g_load_attempted) {
        return 0;
    }
    g_load_attempted = 1;
    g_dll_load_attempts++;

#if defined(_WIN32) || defined(__WATCOMC__)
    {
        char dll_path[OW_PHASE3_PATH_CAP + 32];
        char line[360];
        size_t pos;
        void *mod = NULL;
        ow_phase3_get_api_fn get_api = NULL;
        const ow_phase3_api *api = NULL;
        int32_t init_rc;

        dll_path[0] = '\0';
        if (g_dll_override[0] != '\0') {
            p3_copy_str(dll_path, sizeof(dll_path), g_dll_override);
        } else if (g_exe_dir[0] != '\0') {
            pos = 0u;
            pos = p3_append_str(dll_path, sizeof(dll_path), pos, g_exe_dir);
            if (pos > 0u && dll_path[pos - 1u] != '\\' && dll_path[pos - 1u] != '/') {
                pos = p3_append_str(dll_path, sizeof(dll_path), pos, "\\");
            }
            (void)p3_append_str(dll_path, sizeof(dll_path), pos, "ow_phase3.dll");
        } else {
            p3_copy_str(dll_path, sizeof(dll_path), "ow_phase3.dll");
        }

        mod = LoadLibraryA(dll_path);
        if (mod == NULL && g_dll_override[0] == '\0') {
            mod = LoadLibraryA("ow_phase3.dll");
        }
        if (mod == NULL) {
            pos = 0u;
            pos = p3_append_str(line, sizeof(line), pos,
                                "owhook: [p3] LoadLibraryA failed for ");
            (void)p3_append_str(line, sizeof(line), pos, dll_path);
            p3_log_line(line);
            return 0;
        }

        get_api = (ow_phase3_get_api_fn)GetProcAddress(mod, "ow_phase3_get_api");
        if (get_api == NULL) {
            p3_log_line("owhook: [p3] GetProcAddress(ow_phase3_get_api) failed");
            (void)FreeLibrary(mod);
            return 0;
        }

        api = get_api(OW_PHASE3_ABI_VERSION);
        if (api == NULL || api->abi_version != OW_PHASE3_ABI_VERSION ||
            api->struct_size < (uint32_t)sizeof(ow_phase3_api)) {
            p3_log_line("owhook: [p3] ow_phase3_get_api ABI mismatch");
            (void)FreeLibrary(mod);
            return 0;
        }

        init_rc = (api->init != NULL) ? api->init(&g_cfg) : 0;
        if (init_rc != 0) {
            p3_log_line("owhook: [p3] api->init failed");
            (void)FreeLibrary(mod);
            return 0;
        }

        g_dll_module = mod;
        g_api = api;

        pos = 0u;
        pos = p3_append_str(line, sizeof(line), pos, "owhook: [p3] loaded ");
        pos = p3_append_str(line, sizeof(line), pos,
                            api->version_string ? api->version_string : "ow_phase3");
        pos = p3_append_str(line, sizeof(line), pos, " abi=");
        pos = p3_append_uint(line, sizeof(line), pos, api->abi_version);
        pos = p3_append_str(line, sizeof(line), pos, " from ");
        (void)p3_append_str(line, sizeof(line), pos, dll_path);
        p3_log_line(line);

        p3_start_enabled_subsystems();
        return 1;
    }
#else
    return 0;
#endif
}

void ow_p3_shutdown(int32_t process_terminating)
{
    if (!g_want_any) {
        return;
    }
    if (g_api != NULL) {
        char line[384];
        size_t pos = 0u;
        pos = p3_append_str(line, sizeof(line), pos, "owhook: [p3] summary vfs_hits=");
        pos = p3_append_uint(line, sizeof(line), pos, g_stat_vfs_hits);
        pos = p3_append_str(line, sizeof(line), pos, " ren_frames=");
        pos = p3_append_uint(line, sizeof(line), pos, g_stat_ren_frames);
        pos = p3_append_str(line, sizeof(line), pos, " ren_pkts=");
        pos = p3_append_uint(line, sizeof(line), pos, g_stat_ren_packets);
        pos = p3_append_str(line, sizeof(line), pos, " ren_tex=");
        pos = p3_append_uint(line, sizeof(line), pos, g_stat_ren_tex_uploads);
        pos = p3_append_str(line, sizeof(line), pos, " ren_bb=");
        pos = p3_append_uint(line, sizeof(line), pos, g_stat_ren_backbuf);
        pos = p3_append_str(line, sizeof(line), pos, " aud_start=");
        pos = p3_append_uint(line, sizeof(line), pos, g_stat_aud_starts);
        pos = p3_append_str(line, sizeof(line), pos, " aud_upd=");
        pos = p3_append_uint(line, sizeof(line), pos, g_stat_aud_updates);
        pos = p3_append_str(line, sizeof(line), pos, " aud_stop=");
        pos = p3_append_uint(line, sizeof(line), pos, g_stat_aud_stops);
        pos = p3_append_str(line, sizeof(line), pos, " aud_flush=");
        pos = p3_append_uint(line, sizeof(line), pos, g_stat_aud_flushes);
        pos = p3_append_str(line, sizeof(line), pos, " aud_voice=");
        pos = p3_append_uint(line, sizeof(line), pos, g_stat_aud_voices);
        pos = p3_append_str(line, sizeof(line), pos, " aud_cd=");
        pos = p3_append_uint(line, sizeof(line), pos, g_stat_aud_cd);
        pos = p3_append_str(line, sizeof(line), pos, " inp_reads=");
        pos = p3_append_uint(line, sizeof(line), pos, g_stat_inp_reads);
        pos = p3_append_str(line, sizeof(line), pos, " net_dp3=");
        (void)p3_append_uint(line, sizeof(line), pos, g_stat_net_dp3_calls);
        p3_log_line(line);

        /* Under DLL_PROCESS_DETACH with process_terminating != 0, Win32
         * forbids FreeLibrary and GPU/driver teardown under the loader lock. */
        if (!process_terminating) {
            if (g_api->shutdown != NULL) {
                g_api->shutdown();
            }
#if defined(_WIN32) || defined(__WATCOMC__)
            if (!g_is_mock && g_dll_module != NULL) {
                (void)FreeLibrary(g_dll_module);
                g_dll_module = NULL;
            }
#endif
        }
        g_api = NULL;
    }
    g_vfs_ready = 0;
    g_ren_ready = 0;
    g_audio_ready = 0;
    g_input_ready = 0;
    g_net_ready = 0;
}

int32_t ow_p3_any_wanted(void)
{
    return g_want_any;
}

int32_t ow_p3_vfs_active(void)
{
    if (!g_want_any || g_cfg.vfs == OW_VFS_LEGACY) {
        return 0;
    }
    if (!g_vfs_ready) {
        (void)ow_p3_ensure_loaded();
    }
    return g_vfs_ready;
}

int32_t ow_p3_ren_active(void)
{
    if (!g_want_any || g_cfg.renderer == OW_REN_LEGACY) {
        return 0;
    }
    return ow_p3_ensure_loaded();
}

int32_t ow_p3_audio_active(void)
{
    if (!g_want_any || g_cfg.audio == OW_AUDIO_LEGACY) {
        return 0;
    }
    if (!g_audio_ready) {
        (void)ow_p3_ensure_loaded();
    }
    return g_audio_ready;
}

int32_t ow_p3_input_active(void)
{
    if (!g_want_any || g_cfg.input == OW_INPUT_LEGACY) {
        return 0;
    }
    if (!g_input_ready) {
        (void)ow_p3_ensure_loaded();
    }
    return g_input_ready;
}

int32_t ow_p3_net_active(void)
{
    if (!g_want_any || g_cfg.net == OW_NET_LEGACY) {
        return 0;
    }
    if (!g_net_ready) {
        (void)ow_p3_ensure_loaded();
    }
    return g_net_ready;
}

const ow_phase3_config *ow_p3_get_config(void)
{
    return &g_cfg;
}

const ow_visual_switches *ow_p3_get_visual_switches(void)
{
    return &g_sw;
}

uint32_t ow_p3_get_dll_load_attempts(void)
{
    return g_dll_load_attempts;
}

/* ---------------------------------------------------------------------------
 * Cut-Point 1: VFS (OW_VFS=casefold)
 * --------------------------------------------------------------------------- */

static const char *p3_strip_base_prefix(const char *path, const char *base)
{
    const char *p = path;
    const char *b = base;

    if (p == NULL) {
        return NULL;
    }
    /* Strip leading "./" or ".\" */
    while (p[0] == '.' && (p[1] == '/' || p[1] == '\\')) {
        p += 2;
    }
    if (b != NULL && b[0] != '\0') {
        const char *pp = p;
        const char *bb = b;
        while (*bb != '\0' && *pp != '\0') {
            uint8_t cb = (uint8_t)*bb;
            uint8_t cp = (uint8_t)*pp;
            if (cb == '\\') cb = '/';
            if (cp == '\\') cp = '/';
            if (p3_tolower(cb) != p3_tolower(cp)) {
                break;
            }
            bb++;
            pp++;
        }
        /* Ignore trailing slash on base */
        while (*bb == '/' || *bb == '\\') {
            bb++;
        }
        if (*bb == '\0' && (*pp == '/' || *pp == '\\')) {
            while (*pp == '/' || *pp == '\\') {
                pp++;
            }
            return pp;
        }
    }
    /* Reject rooted paths outside game_dir (drive letter or UNC) */
    if ((p[0] != '\0' && p[1] == ':') ||
        (p[0] == '\\' && p[1] == '\\') ||
        p[0] == '/') {
        return NULL;
    }
    return p;
}

int32_t ow_p3_vfs_resolve_path(const char *path, char *out_os_path,
                               uint32_t out_cap)
{
    const char *rel;
    int32_t is_ov = 0;
    int32_t rc;

    if (!ow_p3_vfs_active() || g_api == NULL || g_api->vfs.resolve == NULL ||
        path == NULL || out_os_path == NULL || out_cap == 0u) {
        return 0;
    }

    rel = p3_strip_base_prefix(path, g_cfg.game_dir);
    if (rel == NULL || rel[0] == '\0') {
        return 0;
    }

    rc = g_api->vfs.resolve(rel, out_os_path, out_cap, &is_ov);
    if (rc == 1 && out_os_path[0] != '\0') {
        g_stat_vfs_hits++;
        if (g_stat_vfs_hits <= 6u) {
            char line[360];
            size_t pos = 0u;
            pos = p3_append_str(line, sizeof(line), pos, "owhook: [p3] vfs resolve #");
            pos = p3_append_uint(line, sizeof(line), pos, g_stat_vfs_hits);
            pos = p3_append_str(line, sizeof(line), pos, " \"");
            pos = p3_append_str(line, sizeof(line), pos, rel);
            pos = p3_append_str(line, sizeof(line), pos, "\" -> \"");
            pos = p3_append_str(line, sizeof(line), pos, out_os_path);
            (void)p3_append_str(line, sizeof(line), pos, "\"");
            p3_log_line(line);
        }
        return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Cut-Point 2: Renderer (OW_RENDERER=gl3|sdl3gpu)
 * --------------------------------------------------------------------------- */

static int32_t p3_ren_ensure_init(void)
{
    char line[256];
    size_t pos;
    int32_t rc;

    if (!ow_p3_ren_active() || g_api == NULL || g_api->renderer.init == NULL) {
        return 0;
    }
    if (g_ren_ready) {
        return 1;
    }
    if (g_ren_init_attempted) {
        return 0;
    }
    g_ren_init_attempted = 1;

    /* Pass native_hwnd = NULL for offscreen target so Phase 3 mirrors live
     * rendering without colliding with ddraw.dll's Win32 swapchain. */
    rc = g_api->renderer.init(NULL, &g_sw);
    if (rc == 0) {
        g_ren_ready = 1;
    }
    pos = 0u;
    pos = p3_append_str(line, sizeof(line), pos, "owhook: [p3] renderer init backend=");
    pos = p3_append_int(line, sizeof(line), pos, g_cfg.renderer);
    pos = p3_append_str(line, sizeof(line), pos, " vmode=");
    pos = p3_append_int(line, sizeof(line), pos, g_sw.preset);
    pos = p3_append_str(line, sizeof(line), pos, " ");
    pos = p3_append_int(line, sizeof(line), pos, g_sw.width);
    pos = p3_append_str(line, sizeof(line), pos, "x");
    pos = p3_append_int(line, sizeof(line), pos, g_sw.height);
    pos = p3_append_str(line, sizeof(line), pos, " rc=");
    (void)p3_append_int(line, sizeof(line), pos, rc);
    p3_log_line(line);
    return g_ren_ready;
}

static void p3_ren_ensure_frame_open(void)
{
    if (!g_ren_ready || g_api == NULL || g_api->renderer.begin_frame == NULL) {
        return;
    }
    if (!g_ren_frame_open) {
        g_api->renderer.begin_frame();
        g_ren_frame_open = 1;
        g_ren_frame_packets = 0u;
    }
}

uint32_t ow_p3_d3d_packet_bytes(const uint8_t *packet)
{
    uint32_t kind;
    if (packet == NULL) {
        return 0u;
    }
    kind = (uint32_t)(packet[7] & 0xFDu);
    switch (kind) {
    case 0x80u: {
        uint32_t n = (uint32_t)packet[6];
        if (n < 3u || n > 32u) {
            return 0u;
        }
        return 0x14u + n * 32u;
    }
    case 0x40u:
    case 0xC0u:
        return 16u;
    case 0x20u:
    case 0x74u:
        return 20u;
    case 0x28u:
    case 0x7Cu:
        return 24u;
    case 0x24u:
        return 36u;
    case 0x2Cu:
        return 44u;
    default:
        return 0u;
    }
}

static int16_t p3_scale_i16(int16_t v, float scale)
{
    float r = (float)v * scale;
    if (r > 32767.0f) r = 32767.0f;
    if (r < -32768.0f) r = -32768.0f;
    return (int16_t)(r >= 0.0f ? (r + 0.5f) : (r - 0.5f));
}

static uint16_t p3_scale_u16(uint16_t v, float scale)
{
    float r = (float)v * scale;
    if (r > 65535.0f) r = 65535.0f;
    if (r < 0.0f) r = 0.0f;
    return (uint16_t)(r + 0.5f);
}

uint32_t ow_p3_scale_d3d_packet(const uint8_t *packet, uint32_t packet_bytes,
                                int32_t src_w, int32_t src_h,
                                int32_t dst_w, int32_t dst_h,
                                uint8_t *out_buf, uint32_t out_cap)
{
    uint32_t kind;
    float sx, sy;
    uint32_t i;

    if (packet == NULL || out_buf == NULL || packet_bytes < 8u || packet_bytes > out_cap) {
        return 0u;
    }
    memcpy(out_buf, packet, packet_bytes);

    if (src_w <= 0) src_w = 640;
    if (src_h <= 0) src_h = 480;
    if (dst_w <= 0 || dst_h <= 0 || (dst_w == src_w && dst_h == src_h)) {
        return packet_bytes;
    }

    sx = (float)dst_w / (float)src_w;
    sy = (float)dst_h / (float)src_h;
    kind = (uint32_t)(packet[7] & 0xFDu);

    if (kind == 0x80u) {
        uint32_t count = (uint32_t)packet[6];
        for (i = 0u; i < count; i++) {
            uint8_t *vp = out_buf + 0x14u + i * 32u;
            p3_wr_f32(vp + 0u, p3_rd_f32(vp + 0u) * sx);
            p3_wr_f32(vp + 4u, p3_rd_f32(vp + 4u) * sy);
        }
    } else if (kind == 0x40u || kind == 0xC0u) {
        for (i = 0u; i < 2u; i++) {
            uint8_t *vp = out_buf + 8u + i * 4u;
            p3_wr16(vp + 0u, (uint16_t)p3_scale_i16(p3_rd16s(vp + 0u), sx));
            p3_wr16(vp + 2u, (uint16_t)p3_scale_i16(p3_rd16s(vp + 2u), sy));
        }
    } else if (kind == 0x20u || kind == 0x28u) {
        uint32_t count = (kind == 0x20u) ? 3u : 4u;
        for (i = 0u; i < count; i++) {
            uint8_t *vp = out_buf + 8u + i * 4u;
            p3_wr16(vp + 0u, (uint16_t)p3_scale_i16(p3_rd16s(vp + 0u), sx));
            p3_wr16(vp + 2u, (uint16_t)p3_scale_i16(p3_rd16s(vp + 2u), sy));
        }
    } else if (kind == 0x24u || kind == 0x2Cu) {
        uint32_t count = (kind == 0x24u) ? 3u : 4u;
        for (i = 0u; i < count; i++) {
            uint8_t *vp = out_buf + 8u + i * 8u;
            p3_wr16(vp + 0u, (uint16_t)p3_scale_i16(p3_rd16s(vp + 0u), sx));
            p3_wr16(vp + 2u, (uint16_t)p3_scale_i16(p3_rd16s(vp + 2u), sy));
        }
    } else if (kind == 0x74u || kind == 0x7Cu) {
        uint16_t orig_w = p3_rd16(packet + 12u);
        uint16_t orig_h = p3_rd16(packet + 14u);
        p3_wr16(out_buf + 8u,  (uint16_t)p3_scale_i16(p3_rd16s(packet + 8u), sx));
        p3_wr16(out_buf + 10u, (uint16_t)p3_scale_i16(p3_rd16s(packet + 10u), sy));
        p3_wr16(out_buf + 12u, p3_scale_u16(orig_w, sx));
        p3_wr16(out_buf + 14u, p3_scale_u16(orig_h, sy));
        if (kind == 0x74u && out_cap >= 24u && orig_w <= 255u && orig_h <= 255u) {
            /* Promote 0x74 -> 0x7C so texel UVs stay locked to original
             * (orig_w, orig_h) instead of stretching by (sx, sy). */
            uint32_t tex_id = p3_rd32(packet + 16u);
            out_buf[7] = (uint8_t)(0x7Cu | (packet[7] & 2u));
            out_buf[16] = 0u;
            out_buf[17] = 0u;
            out_buf[18] = (uint8_t)orig_w;
            out_buf[19] = (uint8_t)orig_h;
            p3_wr32(out_buf + 20u, tex_id);
            return 24u;
        }
    }

    return packet_bytes;
}

static void p3_ren_upload_one_slot(const ow_texture *table, uint32_t slot)
{
    const ow_texture *t;
    ow_p3_tex_desc desc;
    ow_p3_tex_sig *sig;
    uint32_t is_565;

    if (table == NULL || slot >= OW_DP_MAX_SLOTS ||
        g_api == NULL || g_api->renderer.upload_texture == NULL) {
        return;
    }
    t = &table[slot];
    if (t->pixels == NULL || t->palette == NULL ||
        t->width == 0u || t->height == 0u ||
        t->width > 4096u || t->height > 4096u) {
        return;
    }

    is_565 = (t->pixel_mode == 9u) ? 1u : 0u;
    sig = &g_tex_sigs[slot];
    if (sig->valid &&
        sig->pixels == t->pixels &&
        sig->palette == t->palette &&
        sig->width == t->width &&
        sig->height == t->height &&
        sig->is_565 == is_565) {
        return;
    }

    memset(&desc, 0, sizeof(desc));
    desc.pixels      = t->pixels;
    desc.palette     = (const uint16_t *)t->palette;
    desc.width       = t->width;
    desc.height      = t->height;
    desc.see_through = t->see_through;
    desc.flag_40     = t->flag_40;
    desc.flag_80     = t->flag_80;
    desc.is_565      = is_565;

    if (g_api->renderer.upload_texture(slot, &desc) == 0) {
        sig->valid   = 1;
        sig->pixels  = t->pixels;
        sig->palette = t->palette;
        sig->width   = t->width;
        sig->height  = t->height;
        sig->is_565  = is_565;
        g_stat_ren_tex_uploads++;
    }
}

void ow_p3_ren_mirror_tpc(const ow_texture *table, int32_t first_slot,
                          int32_t count, int32_t append)
{
    int32_t i;
    if (!p3_ren_ensure_init() || table == NULL) {
        return;
    }
    if (append == 0) {
        if (g_api->renderer.clear_textures != NULL) {
            g_api->renderer.clear_textures();
        }
        memset(g_tex_sigs, 0, sizeof(g_tex_sigs));
    }
    if (first_slot < 0) {
        first_slot = 0;
    }
    if (count > (int32_t)OW_DP_MAX_SLOTS) {
        count = (int32_t)OW_DP_MAX_SLOTS;
    }
    for (i = first_slot; i < count; i++) {
        p3_ren_upload_one_slot(table, (uint32_t)i);
    }
}

void ow_p3_ren_mirror_slot(const ow_texture *table, int32_t slot)
{
    if (!p3_ren_ensure_init() || table == NULL ||
        slot < 0 || slot >= (int32_t)OW_DP_MAX_SLOTS) {
        return;
    }
    p3_ren_upload_one_slot(table, (uint32_t)slot);
}

void ow_p3_ren_sync_atmosphere(uint32_t fog_enabled, const uint8_t fog_rgb[3],
                               float fog_mean, float fog_range,
                               const float sw_factors[3])
{
    ow_p3_atmosphere atmo;
    int32_t i;

    if (!p3_ren_ensure_init() || g_api->renderer.set_atmosphere == NULL) {
        return;
    }

    memset(&atmo, 0, sizeof(atmo));
    atmo.fog_enabled  = fog_enabled ? 1u : 0u;
    atmo.detail_level = 2u;
    if (fog_rgb != NULL) {
        atmo.fog_rgb[0] = fog_rgb[0];
        atmo.fog_rgb[1] = fog_rgb[1];
        atmo.fog_rgb[2] = fog_rgb[2];
        if (fog_enabled) {
            atmo.bg_rgb[0] = fog_rgb[0];
            atmo.bg_rgb[1] = fog_rgb[1];
            atmo.bg_rgb[2] = fog_rgb[2];
        }
    }
    atmo.fog_range  = (fog_range > 0.0f) ? fog_range : 60000.0f;
    atmo.clip_range = atmo.fog_range;
    atmo.d3d_fog_end = (fog_mean > 0.0001f) ? (atmo.fog_range / fog_mean) : atmo.fog_range;

    for (i = 0; i < 3; i++) {
        float sf = (sw_factors != NULL) ? sw_factors[i] : 0.0f;
        if (sf <= 0.0001f) {
            sf = (fog_mean > 0.0001f) ? (2.0f * fog_mean) : 2.0f;
        }
        atmo.sw_fog_factor[i] = sf;
        atmo.fog_power[i] = (sf > 0.0001f) ? (2.0f / sf) : 1.0f;
    }

    g_api->renderer.set_atmosphere(&atmo);
}

void ow_p3_ren_begin_scene(void)
{
    if (!p3_ren_ensure_init()) {
        return;
    }
    p3_ren_ensure_frame_open();
}

void ow_p3_ren_submit_packet(const uint8_t *packet,
                             int32_t game_w, int32_t game_h)
{
    uint8_t scaled[0x14u + 32u * 32u];
    uint32_t bytes;

    if (!p3_ren_ensure_init() || packet == NULL ||
        g_api->renderer.submit_d3d_packet == NULL) {
        return;
    }
    bytes = ow_p3_d3d_packet_bytes(packet);
    if (bytes == 0u || bytes > (uint32_t)sizeof(scaled)) {
        return;
    }
    p3_ren_ensure_frame_open();

    /* Clear any lingering menu/2D overlay once 3D packets arrive for this frame. */
    if (g_ren_frame_packets == 0u && g_api->renderer.upload_2d_rgb565 != NULL) {
        g_api->renderer.upload_2d_rgb565(NULL, 0, 0, 0, 0);
    }

    bytes = ow_p3_scale_d3d_packet(packet, bytes, game_w, game_h,
                                   g_sw.width, g_sw.height,
                                   scaled, (uint32_t)sizeof(scaled));
    if (bytes > 0u) {
        if (g_api->renderer.submit_d3d_packet(scaled, bytes) >= 0) {
            g_ren_frame_packets++;
            g_stat_ren_packets++;
        }
    }
}

void ow_p3_ren_mirror_backbuffer(const uint16_t *pixels, int32_t w, int32_t h,
                                 int32_t pitch_bytes, int32_t d3d_flag)
{
    (void)d3d_flag;
    if (!p3_ren_ensure_init() || pixels == NULL ||
        w <= 0 || h <= 0 || pitch_bytes <= 0 ||
        g_api->renderer.upload_2d_rgb565 == NULL) {
        return;
    }
    /* When live D3D 3D packets were already submitted this frame, do not
     * paint the legacy DirectDraw backbuffer over the Phase 3 3D render. */
    if (g_ren_frame_packets > 0u) {
        return;
    }
    p3_ren_ensure_frame_open();
    g_api->renderer.upload_2d_rgb565(pixels, w, h, pitch_bytes, 0);
    g_stat_ren_backbuf++;
}

void ow_p3_ren_present(void)
{
    if (!g_ren_ready || !g_ren_frame_open || g_api == NULL) {
        return;
    }
    if (g_api->renderer.end_frame != NULL) {
        g_api->renderer.end_frame();
    }
    if (g_api->renderer.present != NULL) {
        g_api->renderer.present();
    }
    g_stat_ren_frames++;
    g_ren_frame_open = 0;
    g_ren_frame_packets = 0u;
}

/* ---------------------------------------------------------------------------
 * Cut-Point 3: Audio (OW_AUDIO=sdl3)
 * --------------------------------------------------------------------------- */

void ow_p3_translate_sound_request(const uint8_t *req52,
                                   ow_p3_sound_packet *out_pkt)
{
    int32_t slot_14;
    int32_t slot_08;
    const int32_t *pos_ptr = NULL;

    if (out_pkt == NULL) {
        return;
    }
    memset(out_pkt, 0, sizeof(*out_pkt));
    if (req52 == NULL) {
        return;
    }

    out_pkt->bank_sfx_id = (int32_t)p3_rd32(req52 + 0x00u);
    out_pkt->key         = (int32_t)p3_rd32(req52 + 0x04u);
    slot_08              = (int32_t)p3_rd32(req52 + 0x08u);
    out_pkt->vol_pct     = (int32_t)p3_rd32(req52 + 0x0Cu);
    out_pkt->reserved_10 = (int32_t)p3_rd32(req52 + 0x10u);
    slot_14              = (int32_t)p3_rd32(req52 + 0x14u);
    out_pkt->reserved_14 = slot_14;
    out_pkt->logical_ch  = (slot_14 >= 0) ? slot_14 : slot_08;
    out_pkt->min_dist    = (int32_t)p3_rd32(req52 + 0x18u);
    out_pkt->max_dist    = (int32_t)p3_rd32(req52 + 0x1Cu);
    out_pkt->scale_f32   = p3_rd_f32(req52 + 0x20u);
    out_pkt->reserved_24 = (int32_t)p3_rd32(req52 + 0x24u);

    memcpy(&pos_ptr, req52 + 0x28u, sizeof(pos_ptr));
    if (pos_ptr != NULL) {
        out_pkt->has_pos = 1;
        out_pkt->pos[0]  = pos_ptr[0];
        out_pkt->pos[1]  = pos_ptr[1];
        out_pkt->pos[2]  = pos_ptr[2];
    } else {
        out_pkt->has_pos = 0;
    }

    /* Request byte at +0x30 holds bit flags (0x01 non-positional, 0x20 cull);
     * bytes +0x31..+0x33 are untouched by ow_sound_request_reset. */
    out_pkt->flags = (uint32_t)req52[0x30u];
}

int32_t ow_p3_audio_send_packet(int32_t op, const uint8_t *req52)
{
    ow_p3_sound_packet pkt;
    if (!ow_p3_audio_active() || g_api == NULL || req52 == NULL) {
        return 0;
    }
    ow_p3_translate_sound_request(req52, &pkt);
    if (op == OW_P3_SND_START) {
        int32_t ok = 0;
        g_stat_aud_starts++;
        if (g_api->audio.start_packet != NULL) {
            ok = g_api->audio.start_packet(&pkt) ? 1 : 0;
        }
        if (ok && pkt.logical_ch >= 0 && (uint32_t)pkt.logical_ch < OW_PHASE3_MAX_CHANNELS) {
            g_aud_slot_ttl[pkt.logical_ch] = 15u;
        }
        return ok;
    }
    if (op == OW_P3_SND_UPDATE) {
        g_stat_aud_updates++;
        if (pkt.logical_ch >= 0 && (uint32_t)pkt.logical_ch < OW_PHASE3_MAX_CHANNELS) {
            g_aud_slot_ttl[pkt.logical_ch] = 15u;
        }
        if (g_api->audio.update_packet != NULL) {
            g_api->audio.update_packet(&pkt);
        }
        return 0;
    }
    if (op == OW_P3_SND_STOP) {
        g_stat_aud_stops++;
        if (pkt.logical_ch >= 0 && (uint32_t)pkt.logical_ch < OW_PHASE3_MAX_CHANNELS) {
            g_aud_slot_ttl[pkt.logical_ch] = 0u;
        }
        if (g_api->audio.stop_packet != NULL) {
            g_api->audio.stop_packet(&pkt);
        }
        return 0;
    }
    return 0;
}

void ow_p3_audio_flush(int32_t channel)
{
    if (!ow_p3_audio_active() || g_api == NULL || g_api->audio.flush_channels == NULL) {
        return;
    }
    g_stat_aud_flushes++;
    if (channel < 0) {
        memset(g_aud_slot_ttl, 0, sizeof(g_aud_slot_ttl));
    } else if ((uint32_t)channel < OW_PHASE3_MAX_CHANNELS) {
        g_aud_slot_ttl[channel] = 0u;
    }
    g_api->audio.flush_channels(channel);
}

void ow_p3_audio_refresh_slots(uint8_t active_20[20], int32_t *out_available)
{
    uint32_t i;
    int32_t avail = 0;
    for (i = 0u; i < OW_PHASE3_MAX_CHANNELS; i++) {
        if (g_aud_slot_ttl[i] > 0u) {
            g_aud_slot_ttl[i]--;
        }
        if (g_aud_slot_ttl[i] > 0u) {
            if (active_20 != NULL) active_20[i] = 1u;
        } else {
            if (active_20 != NULL) active_20[i] = 0u;
            avail++;
        }
    }
    if (out_available != NULL) {
        *out_available = avail;
    }
}

void ow_p3_audio_refresh_listener(const int32_t offset[3],
                                  const int32_t basis[9],
                                  int32_t master_vol)
{
    ow_p3_listener lis;
    if (!ow_p3_audio_active() || g_api == NULL || g_api->audio.refresh_listener == NULL) {
        return;
    }
    memset(&lis, 0, sizeof(lis));
    if (offset != NULL) {
        lis.offset[0] = offset[0];
        lis.offset[1] = offset[1];
        lis.offset[2] = offset[2];
    }
    if (basis != NULL) {
        memcpy(lis.basis, basis, sizeof(lis.basis));
    } else {
        lis.basis[0] = 4096;
        lis.basis[4] = 4096;
        lis.basis[8] = 4096;
    }
    lis.master_vol = master_vol;
    g_api->audio.refresh_listener(&lis);
}

int32_t ow_p3_audio_load_bank(uint32_t bank_slot, const char *rel_path)
{
    int32_t rc;
    char line[256];
    size_t pos;

    if (!ow_p3_audio_active() || g_api == NULL ||
        g_api->audio.load_gry_bank == NULL || rel_path == NULL) {
        return -1;
    }
    rc = g_api->audio.load_gry_bank(bank_slot, rel_path);
    pos = 0u;
    pos = p3_append_str(line, sizeof(line), pos, "owhook: [p3] audio load_gry_bank slot=");
    pos = p3_append_uint(line, sizeof(line), pos, bank_slot);
    pos = p3_append_str(line, sizeof(line), pos, " path=\"");
    pos = p3_append_str(line, sizeof(line), pos, rel_path);
    pos = p3_append_str(line, sizeof(line), pos, "\" rc=");
    (void)p3_append_int(line, sizeof(line), pos, rc);
    p3_log_line(line);
    return rc;
}

int32_t ow_p3_audio_voice_load(const char *rel_path, int32_t slot_id)
{
    if (!ow_p3_audio_active() || g_api == NULL || g_api->audio.voice_load == NULL) {
        return -1;
    }
    g_stat_aud_voices++;
    return g_api->audio.voice_load(rel_path, slot_id);
}

int32_t ow_p3_audio_voice_play(int32_t slot_id)
{
    if (!ow_p3_audio_active() || g_api == NULL || g_api->audio.voice_play == NULL) {
        return -1;
    }
    return g_api->audio.voice_play(slot_id);
}

void ow_p3_audio_voice_stop(void)
{
    if (!ow_p3_audio_active() || g_api == NULL || g_api->audio.voice_stop == NULL) {
        return;
    }
    g_api->audio.voice_stop();
}

void ow_p3_audio_voice_free(int32_t slot_index)
{
    if (!ow_p3_audio_active() || g_api == NULL || g_api->audio.voice_free == NULL) {
        return;
    }
    g_api->audio.voice_free(slot_index);
}

int32_t ow_p3_audio_voice_is_done(void)
{
    if (!ow_p3_audio_active() || g_api == NULL || g_api->audio.voice_is_done == NULL) {
        return 1;
    }
    return g_api->audio.voice_is_done();
}

int32_t ow_p3_audio_cd_command(uint32_t cmd, int32_t track_or_arg)
{
    if (!ow_p3_audio_active() || g_api == NULL || g_api->audio.cd_command == NULL) {
        return 0;
    }
    g_stat_aud_cd++;
    return g_api->audio.cd_command(cmd, track_or_arg);
}

int32_t ow_p3_audio_cd_command_obj(uint8_t *cd_obj, uint32_t cmd)
{
    int32_t track_or_arg = 0;
    int32_t rc;

    if ((cmd == 1u || cmd == 2u) && cd_obj != NULL) {
        track_or_arg = (int32_t)(p3_rd32(cd_obj + 0x10u) & 0xFFu);
    }
    rc = ow_p3_audio_cd_command(cmd, track_or_arg);
    if (cd_obj != NULL) {
        if (cmd == 0u && rc == 0) {
            p3_wr32(cd_obj + 0x24u, 1u);
        } else if (cmd == 8u) {
            p3_wr32(cd_obj + 0x24u, 0u);
        }
    }
    return rc;
}

/* ---------------------------------------------------------------------------
 * Cut-Point 4: Input (OW_INPUT=sdl3)
 * --------------------------------------------------------------------------- */

int32_t ow_p3_input_read_dik_state(uint8_t out_keys[256])
{
    if (!ow_p3_input_active() || g_api == NULL || out_keys == NULL) {
        return -1;
    }
    if (g_api->input.pump_events != NULL) {
        (void)g_api->input.pump_events();
    }
    if (g_api->input.read_dik_state != NULL) {
        g_api->input.read_dik_state(out_keys);
    } else {
        memset(out_keys, 0, 256u);
    }
    g_stat_inp_reads++;
    return 0;
}

int32_t ow_p3_input_read_dik_events(uint32_t *out_events_4dw,
                                    uint32_t *in_out_count)
{
    ow_p3_dik_event evs[10];
    uint32_t cap;
    uint32_t got = 0u;
    uint32_t i;

    if (!ow_p3_input_active() || g_api == NULL ||
        out_events_4dw == NULL || in_out_count == NULL) {
        return -1;
    }
    if (g_api->input.pump_events != NULL) {
        (void)g_api->input.pump_events();
    }
    cap = *in_out_count;
    if (cap > 10u) {
        cap = 10u;
    }
    if (g_api->input.read_dik_events != NULL && cap > 0u) {
        got = g_api->input.read_dik_events(evs, cap);
        if (got > cap) {
            got = cap;
        }
    }
    for (i = 0u; i < got; i++) {
        out_events_4dw[i * 4u + 0u] = evs[i].dik_code;
        out_events_4dw[i * 4u + 1u] = evs[i].pressed;
        out_events_4dw[i * 4u + 2u] = evs[i].timestamp;
        out_events_4dw[i * 4u + 3u] = ++g_inp_seq;
    }
    *in_out_count = got;
    g_stat_inp_reads++;
    return 0;
}

void ow_p3_input_sample_pointer(uint8_t values_7b[7])
{
    ow_p3_pointer_state ptr;
    int32_t v;

    if (!ow_p3_input_active() || g_api == NULL ||
        g_api->input.read_pointer == NULL || values_7b == NULL) {
        return;
    }
    memset(&ptr, 0, sizeof(ptr));
    g_api->input.read_pointer(&ptr);

    v = ptr.rel_x;
    if (v > 0) {
        values_7b[0] = (uint8_t)(v > 255 ? 255 : v);
    } else if (v < 0) {
        v = -v;
        values_7b[1] = (uint8_t)(v > 255 ? 255 : v);
    }
    v = ptr.rel_y;
    if (v > 0) {
        values_7b[2] = (uint8_t)(v > 255 ? 255 : v);
    } else if (v < 0) {
        v = -v;
        values_7b[3] = (uint8_t)(v > 255 ? 255 : v);
    }
    values_7b[4] = (uint8_t)((ptr.buttons & 1u) ? 1u : 0u);
    values_7b[5] = (uint8_t)((ptr.buttons & 2u) ? 1u : 0u);
    values_7b[6] = (uint8_t)((ptr.buttons & 4u) ? 1u : 0u);
}

void ow_p3_input_sample_gamepad(uint8_t *joy_out)
{
    static const int32_t pov_angles[5] = { 0, 18000, 27000, 9000, 65535 };
    ow_p3_gamepad_state pad;
    uint32_t i;

    if (!ow_p3_input_active() || g_api == NULL ||
        g_api->input.read_gamepad == NULL || joy_out == NULL) {
        return;
    }
    memset(&pad, 0, sizeof(pad));
    pad.pov_angle = -1;
    g_api->input.read_gamepad(&pad);

    for (i = 0u; i < 32u; i++) {
        joy_out[1u + i] = (uint8_t)((pad.buttons & (1u << i)) ? 1u : 0u);
    }
    for (i = 0u; i < 12u; i++) {
        joy_out[33u + i] = pad.half_axes[i];
    }
    for (i = 0u; i < 5u; i++) {
        int32_t match = (pad.pov_angle == -1)
                      ? (pov_angles[i] == 65535)
                      : (pad.pov_angle == pov_angles[i]);
        joy_out[45u + i] = (uint8_t)(match ? 1u : 0u);
    }
}

/* ---------------------------------------------------------------------------
 * Cut-Point 5: Networking - 32-bit C IDirectPlay3A COM vtable over p3->net
 * --------------------------------------------------------------------------- */

typedef int32_t (__stdcall *ow_dp_enum_sessions_cb)(const void *desc,
                                                    uint32_t *timeout,
                                                    uint32_t flags,
                                                    void *ctx);

static int32_t __stdcall dp3_query_interface(void *self, const void *riid, void **ppv)
{
    ow_p3_dp3_object *dp = (ow_p3_dp3_object *)self;
    (void)riid;
    g_stat_net_dp3_calls++;
    if (dp == NULL || ppv == NULL) {
        return OW_DP_E_INVALIDARG;
    }
    dp->refcount++;
    *ppv = dp;
    return OW_DP_OK;
}

static uint32_t __stdcall dp3_add_ref(void *self)
{
    ow_p3_dp3_object *dp = (ow_p3_dp3_object *)self;
    g_stat_net_dp3_calls++;
    return (dp != NULL) ? ++dp->refcount : 0u;
}

static uint32_t __stdcall dp3_release(void *self)
{
    ow_p3_dp3_object *dp = (ow_p3_dp3_object *)self;
    g_stat_net_dp3_calls++;
    if (dp == NULL) {
        return 0u;
    }
    if (dp->refcount > 0u) {
        dp->refcount--;
    }
    return dp->refcount;
}

static int32_t __stdcall dp3_not_impl_2(void *self, uint32_t a, uint32_t b)
{
    (void)self; (void)a; (void)b;
    return OW_DP_E_NOTIMPL;
}

static int32_t __stdcall dp3_not_impl_1(void *self, uint32_t a)
{
    (void)self; (void)a;
    return OW_DP_E_NOTIMPL;
}

static int32_t __stdcall dp3_not_impl_cg(void *self, void *a, void *b, void *c,
                                         uint32_t d, uint32_t e)
{
    (void)self; (void)a; (void)b; (void)c; (void)d; (void)e;
    return OW_DP_E_NOTIMPL;
}

static int32_t __stdcall dp3_not_impl_egp(void *self, uint32_t a, void *b, void *c,
                                          void *d, uint32_t e)
{
    (void)self; (void)a; (void)b; (void)c; (void)d; (void)e;
    return OW_DP_E_NOTIMPL;
}

static int32_t __stdcall dp3_not_impl_eg(void *self, void *a, void *b, void *c,
                                         uint32_t d)
{
    (void)self; (void)a; (void)b; (void)c; (void)d;
    return OW_DP_E_NOTIMPL;
}

static int32_t __stdcall dp3_not_impl_gd(void *self, uint32_t a, void *b, void *c,
                                         uint32_t d)
{
    (void)self; (void)a; (void)b; (void)c; (void)d;
    return OW_DP_E_NOTIMPL;
}

static int32_t __stdcall dp3_not_impl_gn(void *self, uint32_t a, void *b, void *c)
{
    (void)self; (void)a; (void)b; (void)c;
    return OW_DP_E_NOTIMPL;
}

static int32_t __stdcall dp3_not_impl_gpc(void *self, uint32_t a, void *b, uint32_t c)
{
    (void)self; (void)a; (void)b; (void)c;
    return OW_DP_E_NOTIMPL;
}

static int32_t __stdcall dp3_not_impl_sd(void *self, uint32_t a, void *b, uint32_t c,
                                         uint32_t d)
{
    (void)self; (void)a; (void)b; (void)c; (void)d;
    return OW_DP_E_NOTIMPL;
}

static int32_t __stdcall dp3_get_message_count(void *self, uint32_t id, uint32_t *out_cnt)
{
    ow_p3_dp3_object *dp = (ow_p3_dp3_object *)self;
    (void)id;
    g_stat_net_dp3_calls++;
    if (out_cnt != NULL) {
        *out_cnt = (dp != NULL && dp->has_pending_rx) ? 1u : 0u;
    }
    return OW_DP_OK;
}

static int32_t __stdcall dp3_close(void *self)
{
    ow_p3_dp3_object *dp = (ow_p3_dp3_object *)self;
    g_stat_net_dp3_calls++;
    if (dp == NULL) {
        return OW_DP_E_INVALIDARG;
    }
    dp->has_pending_rx = 0;
    dp->cur_players = 0u;
    if (dp->api != NULL && dp->api->net.leave != NULL) {
        dp->api->net.leave();
    }
    return OW_DP_OK;
}

static int32_t __stdcall dp3_create_player(void *self, uint32_t *out_id, void *name,
                                           void *evt, void *data, uint32_t data_len,
                                           uint32_t flags)
{
    ow_p3_dp3_object *dp = (ow_p3_dp3_object *)self;
    uint32_t id = 1u;
    (void)name; (void)evt; (void)data; (void)data_len; (void)flags;
    g_stat_net_dp3_calls++;
    if (dp == NULL || out_id == NULL) {
        return OW_DP_E_INVALIDARG;
    }
    if (dp->api != NULL && dp->api->net.local_peer_id != NULL) {
        id = dp->api->net.local_peer_id();
    }
    if (id == 0u) {
        id = 1u;
    }
    dp->local_player_id = id;
    if (dp->cur_players == 0u) {
        dp->cur_players = 1u;
    }
    *out_id = id;
    return OW_DP_OK;
}

static int32_t __stdcall dp3_destroy_player(void *self, uint32_t player_id)
{
    ow_p3_dp3_object *dp = (ow_p3_dp3_object *)self;
    g_stat_net_dp3_calls++;
    if (dp == NULL) {
        return OW_DP_E_INVALIDARG;
    }
    if (dp->local_player_id == player_id) {
        dp->local_player_id = 0u;
    }
    return OW_DP_OK;
}

static int32_t __stdcall dp3_enum_sessions(void *self, void *desc, uint32_t timeout,
                                           void *cb, void *ctx, uint32_t flags)
{
    ow_p3_dp3_object *dp = (ow_p3_dp3_object *)self;
    ow_p3_net_session_desc found[8];
    uint32_t count = 0u;
    uint32_t i;
    uint32_t to = timeout;
    ow_dp_enum_sessions_cb enum_cb = (ow_dp_enum_sessions_cb)cb;
    (void)desc;
    (void)flags;

    g_stat_net_dp3_calls++;
    if (dp == NULL || dp->api == NULL || dp->api->net.discover == NULL) {
        return OW_DP_E_FAIL;
    }
    if (dp->api->net.discover(found, 8u, &count) != 0) {
        return OW_DP_OK;
    }
    if (enum_cb != NULL) {
        for (i = 0u; i < count && i < 8u; i++) {
            uint8_t wire[OW_DP_SESSIONDESC2_SIZE];
            memset(wire, 0, sizeof(wire));
            p3_wr32(wire + 0x00u, OW_DP_SESSIONDESC2_SIZE);
            p3_wr32(wire + 0x04u, found[i].flags);
            memcpy(wire + 0x18u, dp->guid_application, 16u);
            p3_wr32(wire + 0x28u, found[i].max_players ? found[i].max_players : 8u);
            p3_wr32(wire + 0x2Cu, found[i].cur_players);
            p3_wr32(wire + 0x30u, (uint32_t)(uintptr_t)found[i].name);
            if (!enum_cb(wire, &to, 0u, ctx)) {
                break;
            }
        }
    }
    return OW_DP_OK;
}

static int32_t __stdcall dp3_get_caps(void *self, void *caps, uint32_t flags)
{
    uint8_t *c = (uint8_t *)caps;
    (void)self;
    (void)flags;
    g_stat_net_dp3_calls++;
    if (c == NULL) {
        return OW_DP_E_INVALIDARG;
    }
    /* DPCAPS (0x28 bytes): dwSize, dwFlags, dwMaxBufferSize, dwMaxQueueSize,
     * dwMaxPlayers, dwHundredBaud, dwLatency, dwMaxLocalPlayers,
     * dwHeaderLength, dwTimeout */
    p3_wr32(c + 0x00u, 0x28u);
    p3_wr32(c + 0x04u, 0x00000103u); /* DPCAPS_ISHOST | DPCAPS_GUARANTEEDSUPPORTED */
    p3_wr32(c + 0x08u, 65536u);
    p3_wr32(c + 0x0Cu, 256u);
    p3_wr32(c + 0x10u, 8u);
    p3_wr32(c + 0x14u, 10000u);
    p3_wr32(c + 0x18u, 10u);
    p3_wr32(c + 0x1Cu, 1u);
    p3_wr32(c + 0x20u, 0u);
    p3_wr32(c + 0x24u, 5000u);
    return OW_DP_OK;
}

static int32_t __stdcall dp3_get_session_desc(void *self, void *buf, uint32_t *in_out_size)
{
    ow_p3_dp3_object *dp = (ow_p3_dp3_object *)self;
    size_t name_len;
    uint32_t needed;
    uint8_t *out;

    g_stat_net_dp3_calls++;
    if (dp == NULL || in_out_size == NULL) {
        return OW_DP_E_INVALIDARG;
    }
    name_len = strlen(dp->session_name) + 1u;
    needed = OW_DP_SESSIONDESC2_SIZE + (uint32_t)name_len;
    if (buf == NULL || *in_out_size < needed) {
        *in_out_size = needed;
        return OW_DP_ERR_BUFFERTOOSMALL;
    }

    out = (uint8_t *)buf;
    memset(out, 0, needed);
    p3_wr32(out + 0x00u, OW_DP_SESSIONDESC2_SIZE);
    p3_wr32(out + 0x04u, dp->session_flags);
    memcpy(out + 0x08u, dp->guid_instance, 16u);
    memcpy(out + 0x18u, dp->guid_application, 16u);
    p3_wr32(out + 0x28u, dp->max_players ? dp->max_players : 8u);
    p3_wr32(out + 0x2Cu, dp->cur_players ? dp->cur_players : 1u);
    memcpy(out + OW_DP_SESSIONDESC2_SIZE, dp->session_name, name_len);
    p3_wr32(out + 0x30u, (uint32_t)(uintptr_t)(out + OW_DP_SESSIONDESC2_SIZE));
    p3_wr32(out + 0x40u, dp->user_fields[0]);
    p3_wr32(out + 0x44u, dp->user_fields[1]);
    p3_wr32(out + 0x48u, dp->user_fields[2]);
    p3_wr32(out + 0x4Cu, dp->user_fields[3]);
    *in_out_size = needed;
    return OW_DP_OK;
}

static int32_t __stdcall dp3_initialize(void *self, void *guid)
{
    (void)self;
    (void)guid;
    g_stat_net_dp3_calls++;
    return OW_DP_OK;
}

static int32_t __stdcall dp3_open(void *self, void *desc, uint32_t flags)
{
    ow_p3_dp3_object *dp = (ow_p3_dp3_object *)self;
    const uint8_t *d = (const uint8_t *)desc;
    ow_p3_net_session_desc p3desc;
    const char *sname = NULL;
    int32_t rc;

    g_stat_net_dp3_calls++;
    if (dp == NULL || d == NULL || dp->api == NULL) {
        return OW_DP_E_INVALIDARG;
    }

    dp->session_flags  = p3_rd32(d + 0x04u);
    memcpy(dp->guid_instance,    d + 0x08u, 16u);
    memcpy(dp->guid_application, d + 0x18u, 16u);
    dp->max_players    = p3_rd32(d + 0x28u);
    if (dp->max_players == 0u || dp->max_players > 8u) {
        dp->max_players = 8u;
    }
    dp->user_fields[0] = p3_rd32(d + 0x40u);
    dp->user_fields[1] = p3_rd32(d + 0x44u);
    dp->user_fields[2] = p3_rd32(d + 0x48u);
    dp->user_fields[3] = p3_rd32(d + 0x4Cu);

    sname = (const char *)(uintptr_t)p3_rd32(d + 0x30u);
    if (sname != NULL && sname[0] != '\0') {
        p3_copy_str(dp->session_name, sizeof(dp->session_name), sname);
    } else if (dp->session_name[0] == '\0') {
        p3_copy_str(dp->session_name, sizeof(dp->session_name), "OpenOutwars");
    }

    memset(&p3desc, 0, sizeof(p3desc));
    p3_copy_str(p3desc.name, sizeof(p3desc.name), dp->session_name);
    p3desc.max_players = dp->max_players;
    p3desc.cur_players = 1u;
    p3desc.flags       = dp->session_flags;
    p3_copy_str(p3desc.host_addr, sizeof(p3desc.host_addr), dp->host_addr);

    if ((flags & OW_DP_OPEN_CREATE) != 0u) {
        if (dp->api->net.host == NULL) {
            return OW_DP_E_FAIL;
        }
        rc = dp->api->net.host(&p3desc);
    } else {
        const char *addr = (dp->host_addr[0] != '\0') ? dp->host_addr : "127.0.0.1";
        if (dp->api->net.join == NULL) {
            return OW_DP_E_FAIL;
        }
        rc = dp->api->net.join(addr, &p3desc);
    }
    if (rc != 0) {
        return OW_DP_E_FAIL;
    }
    dp->cur_players = 1u;
    return OW_DP_OK;
}

static int32_t __stdcall dp3_receive(void *self, uint32_t *from_id, uint32_t *to_id,
                                     uint32_t flags, void *data, uint32_t *in_out_size)
{
    ow_p3_dp3_object *dp = (ow_p3_dp3_object *)self;
    ow_p3_net_event ev;
    uint32_t got;
    uint32_t cap;
    (void)flags;

    g_stat_net_dp3_calls++;
    if (dp == NULL || in_out_size == NULL) {
        return OW_DP_E_INVALIDARG;
    }
    cap = *in_out_size;

    if (dp->has_pending_rx) {
        if (data == NULL || cap < dp->pending_len) {
            *in_out_size = dp->pending_len;
            return OW_DP_ERR_BUFFERTOOSMALL;
        }
        memcpy(data, dp->pending_buf, dp->pending_len);
        *in_out_size = dp->pending_len;
        if (from_id != NULL) *from_id = dp->pending_from;
        if (to_id != NULL)   *to_id   = dp->local_player_id;
        dp->has_pending_rx = 0;
        return OW_DP_OK;
    }

    if (dp->api == NULL || dp->api->net.poll == NULL) {
        return OW_DP_ERR_NOMESSAGES;
    }

    /* Drain non-data events until a data event (type == 3) arrives or queue empties. */
    for (;;) {
        memset(&ev, 0, sizeof(ev));
        got = dp->api->net.poll(&ev, 1u);
        if (got == 0u) {
            return OW_DP_ERR_NOMESSAGES;
        }
        if (ev.type == 1u) {
            if (dp->cur_players < dp->max_players) {
                dp->cur_players++;
            }
            continue;
        }
        if (ev.type == 2u) {
            if (dp->cur_players > 1u) {
                dp->cur_players--;
            }
            continue;
        }
        if (ev.type == 3u) {
            if (data == NULL || cap < ev.data_len) {
                if (ev.data != NULL && ev.data_len <= (uint32_t)sizeof(dp->pending_buf)) {
                    memcpy(dp->pending_buf, ev.data, ev.data_len);
                    dp->pending_from   = ev.peer_id;
                    dp->pending_len    = ev.data_len;
                    dp->has_pending_rx = 1;
                }
                *in_out_size = ev.data_len;
                return OW_DP_ERR_BUFFERTOOSMALL;
            }
            if (ev.data != NULL && ev.data_len > 0u) {
                memcpy(data, ev.data, ev.data_len);
            }
            *in_out_size = ev.data_len;
            if (from_id != NULL) *from_id = ev.peer_id;
            if (to_id != NULL)   *to_id   = dp->local_player_id;
            return OW_DP_OK;
        }
    }
}

static int32_t __stdcall dp3_send(void *self, uint32_t from_id, uint32_t to_id,
                                  uint32_t flags, void *data, uint32_t data_size)
{
    ow_p3_dp3_object *dp = (ow_p3_dp3_object *)self;
    uint32_t reliable = (flags & OW_DP_SEND_GUARANTEED) ? 1u : 0u;
    int32_t rc;
    (void)from_id;

    g_stat_net_dp3_calls++;
    if (dp == NULL || dp->api == NULL || dp->api->net.send == NULL) {
        return OW_DP_E_FAIL;
    }
    rc = dp->api->net.send(to_id, data, data_size, reliable);
    return (rc == 0) ? OW_DP_OK : OW_DP_E_FAIL;
}

static int32_t __stdcall dp3_set_session_desc(void *self, void *desc, uint32_t flags)
{
    ow_p3_dp3_object *dp = (ow_p3_dp3_object *)self;
    const uint8_t *d = (const uint8_t *)desc;
    const char *sname;
    (void)flags;

    g_stat_net_dp3_calls++;
    if (dp == NULL || d == NULL) {
        return OW_DP_E_INVALIDARG;
    }
    dp->session_flags  = p3_rd32(d + 0x04u);
    dp->max_players    = p3_rd32(d + 0x28u);
    dp->user_fields[0] = p3_rd32(d + 0x40u);
    dp->user_fields[1] = p3_rd32(d + 0x44u);
    dp->user_fields[2] = p3_rd32(d + 0x48u);
    dp->user_fields[3] = p3_rd32(d + 0x4Cu);
    sname = (const char *)(uintptr_t)p3_rd32(d + 0x30u);
    if (sname != NULL && sname[0] != '\0') {
        p3_copy_str(dp->session_name, sizeof(dp->session_name), sname);
    }
    return OW_DP_OK;
}

static const ow_p3_dp3_vtbl g_p3_dp3_vtbl = {
    dp3_query_interface,   /* 0  +0x00 QueryInterface */
    dp3_add_ref,           /* 1  +0x04 AddRef */
    dp3_release,           /* 2  +0x08 Release */
    dp3_not_impl_2,        /* 3  +0x0C AddPlayerToGroup */
    dp3_close,             /* 4  +0x10 Close */
    dp3_not_impl_cg,       /* 5  +0x14 CreateGroup */
    dp3_create_player,     /* 6  +0x18 CreatePlayer */
    dp3_not_impl_2,        /* 7  +0x1C DeletePlayerFromGroup */
    dp3_not_impl_1,        /* 8  +0x20 DestroyGroup */
    dp3_destroy_player,    /* 9  +0x24 DestroyPlayer */
    dp3_not_impl_egp,      /* 10 +0x28 EnumGroupPlayers */
    dp3_not_impl_eg,       /* 11 +0x2C EnumGroups */
    dp3_not_impl_eg,       /* 12 +0x30 EnumPlayers */
    dp3_enum_sessions,     /* 13 +0x34 EnumSessions */
    dp3_get_caps,          /* 14 +0x38 GetCaps */
    dp3_not_impl_gd,       /* 15 +0x3C GetGroupData */
    dp3_not_impl_gn,       /* 16 +0x40 GetGroupName */
    dp3_get_message_count, /* 17 +0x44 GetMessageCount */
    dp3_not_impl_gn,       /* 18 +0x48 GetPlayerAddress */
    dp3_not_impl_gpc,      /* 19 +0x4C GetPlayerCaps */
    dp3_not_impl_gd,       /* 20 +0x50 GetPlayerData */
    dp3_not_impl_gn,       /* 21 +0x54 GetPlayerName */
    dp3_get_session_desc,  /* 22 +0x58 GetSessionDesc */
    dp3_initialize,        /* 23 +0x5C Initialize */
    dp3_open,              /* 24 +0x60 Open */
    dp3_receive,           /* 25 +0x64 Receive */
    dp3_send,              /* 26 +0x68 Send */
    dp3_not_impl_sd,       /* 27 +0x6C SetGroupData */
    dp3_not_impl_gpc,      /* 28 +0x70 SetGroupName */
    dp3_not_impl_sd,       /* 29 +0x74 SetPlayerData */
    dp3_not_impl_gpc,      /* 30 +0x78 SetPlayerName */
    dp3_set_session_desc   /* 31 +0x7C SetSessionDesc */
};

void ow_p3_dp3_init(ow_p3_dp3_object *obj, const ow_phase3_api *api)
{
    if (obj == NULL) {
        return;
    }
    memset(obj, 0, sizeof(*obj));
    obj->lpVtbl      = &g_p3_dp3_vtbl;
    obj->refcount    = 1u;
    obj->api         = api;
    obj->max_players = 8u;
    p3_copy_str(obj->session_name, sizeof(obj->session_name), "OpenOutwars");
}

void *ow_p3_net_get_dp3(void)
{
    if (!ow_p3_net_active()) {
        return NULL;
    }
    if (g_dp3_singleton.lpVtbl == NULL) {
        ow_p3_dp3_init(&g_dp3_singleton, g_api);
    }
    g_dp3_singleton.refcount++;
    return &g_dp3_singleton;
}

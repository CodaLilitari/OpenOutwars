#include "phase3/ow_phase3_abi.h"

#include <stdlib.h>
#include <string.h>

static uint8_t to_lower_ascii(uint8_t c)
{
    if (c >= (uint8_t)'A' && c <= (uint8_t)'Z') {
        return (uint8_t)(c + 0x20u);
    }
    return c;
}

static int streq_ci(const char *a, const char *b)
{
    if (a == NULL || b == NULL) {
        return 0;
    }
    while (*a != '\0' && *b != '\0') {
        if (to_lower_ascii((uint8_t)*a) != to_lower_ascii((uint8_t)*b)) {
            return 0;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0');
}

static const char *default_getenv_cb(const char *name, void *ctx)
{
    (void)ctx;
    return getenv(name);
}

static const char *read_env(const char *name, ow_phase3_getenv_fn cb, void *ctx)
{
    const char *v = cb(name, ctx);
    if (v == NULL || v[0] == '\0') {
        return NULL;
    }
    return v;
}

static void copy_path(char dst[OW_PHASE3_PATH_CAP], const char *src)
{
    size_t len;
    if (src == NULL) {
        return;
    }
    len = strlen(src);
    if (len >= OW_PHASE3_PATH_CAP) {
        len = OW_PHASE3_PATH_CAP - 1u;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

static int parse_nonneg_int(const char *s, int32_t *out_val)
{
    int64_t acc = 0;
    size_t digits = 0;

    if (s == NULL || *s == '\0') {
        return 0;
    }
    while (*s != '\0') {
        if (*s < '0' || *s > '9') {
            return 0;
        }
        acc = acc * 10 + (int64_t)(*s - '0');
        if (acc > 2147483647LL) {
            return 0;
        }
        digits++;
        s++;
    }
    if (digits == 0u) {
        return 0;
    }
    *out_val = (int32_t)acc;
    return 1;
}

static int parse_tristate(const char *s, int32_t *out_val)
{
    if (s == NULL) {
        return 0;
    }
    if (streq_ci(s, "auto")) {
        *out_val = -1;
        return 1;
    }
    if (streq_ci(s, "0") || streq_ci(s, "false") || streq_ci(s, "off") || streq_ci(s, "no")) {
        *out_val = 0;
        return 1;
    }
    if (streq_ci(s, "1") || streq_ci(s, "true") || streq_ci(s, "on") || streq_ci(s, "yes")) {
        *out_val = 1;
        return 1;
    }
    return 0;
}

static int parse_resolution(const char *s, int32_t *out_w, int32_t *out_h)
{
    const char *sep;
    char wbuf[16];
    size_t wlen;
    int32_t w = 0;
    int32_t h = 0;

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

    if (!parse_nonneg_int(wbuf, &w) || !parse_nonneg_int(sep + 1, &h)) {
        return 0;
    }
    if (w < 320 || w > 16384 || h < 200 || h > 16384) {
        return 0;
    }
    *out_w = w;
    *out_h = h;
    return 1;
}

void ow_phase3_config_defaults(ow_phase3_config *cfg)
{
    if (cfg == NULL) {
        return;
    }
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

void ow_phase3_config_from_env(ow_phase3_config *cfg,
                               ow_phase3_getenv_fn getenv_cb, void *ctx)
{
    ow_phase3_getenv_fn cb = (getenv_cb != NULL) ? getenv_cb : default_getenv_cb;
    const char *v;

    if (cfg == NULL) {
        return;
    }
    ow_phase3_config_defaults(cfg);

    /* Renderer backend */
    v = read_env("OW_RENDERER", cb, ctx);
    if (v != NULL) {
        if (streq_ci(v, "legacy")) {
            cfg->renderer = OW_REN_LEGACY;
        } else if (streq_ci(v, "gl3") || streq_ci(v, "opengl") || streq_ci(v, "opengl33")) {
            cfg->renderer = OW_REN_GL3;
        } else if (streq_ci(v, "sdl3gpu") || streq_ci(v, "gpu")) {
            cfg->renderer = OW_REN_SDL3GPU;
        }
    }

    /* Visual mode preset */
    v = read_env("OW_VISUAL_MODE", cb, ctx);
    if (v != NULL) {
        if (streq_ci(v, "classic_sw") || streq_ci(v, "classic_software") || streq_ci(v, "sw")) {
            cfg->visual_mode = OW_VMODE_CLASSIC_SW;
        } else if (streq_ci(v, "classic_d3d") || streq_ci(v, "classic_direct3d") || streq_ci(v, "d3d")) {
            cfg->visual_mode = OW_VMODE_CLASSIC_D3D;
        } else if (streq_ci(v, "enhanced")) {
            cfg->visual_mode = OW_VMODE_ENHANCED;
        }
    }

    /* Composable per-switch overrides */
    v = read_env("OW_FOG_MODE", cb, ctx);
    if (v != NULL) {
        if (streq_ci(v, "auto")) {
            cfg->fog_mode = OW_FOG_AUTO;
        } else if (streq_ci(v, "per_channel") || streq_ci(v, "sw") || streq_ci(v, "software")) {
            cfg->fog_mode = OW_FOG_PER_CHANNEL;
        } else if (streq_ci(v, "scalar") || streq_ci(v, "d3d") || streq_ci(v, "direct3d")) {
            cfg->fog_mode = OW_FOG_SCALAR;
        }
    }

    v = read_env("OW_FILTER_MODE", cb, ctx);
    if (v != NULL) {
        if (streq_ci(v, "auto")) {
            cfg->filter_mode = OW_FILTER_AUTO;
        } else if (streq_ci(v, "nearest")) {
            cfg->filter_mode = OW_FILTER_NEAREST;
        } else if (streq_ci(v, "d3d_flag80") || streq_ci(v, "d3d")) {
            cfg->filter_mode = OW_FILTER_D3D_FLAG80;
        } else if (streq_ci(v, "aniso") || streq_ci(v, "anisotropic")) {
            cfg->filter_mode = OW_FILTER_ANISO;
        }
    }

    v = read_env("OW_DITHER", cb, ctx);
    if (v != NULL) {
        int32_t tri = -1;
        if (parse_tristate(v, &tri)) {
            cfg->dither_16bit = tri;
        }
    }

    v = read_env("OW_RES", cb, ctx);
    if (v != NULL) {
        int32_t w = 0, h = 0;
        if (parse_resolution(v, &w, &h)) {
            cfg->width = w;
            cfg->height = h;
        }
    }

    v = read_env("OW_FPS_CAP", cb, ctx);
    if (v != NULL) {
        int32_t fps = -1;
        if (streq_ci(v, "auto")) {
            cfg->fps_cap = -1;
        } else if (parse_nonneg_int(v, &fps) && fps <= 1000) {
            cfg->fps_cap = fps;
        }
    }

    v = read_env("OW_MSAA", cb, ctx);
    if (v != NULL) {
        int32_t msaa = -1;
        if (streq_ci(v, "auto")) {
            cfg->msaa_samples = -1;
        } else if (parse_nonneg_int(v, &msaa) &&
                   (msaa == 0 || msaa == 1 || msaa == 2 ||
                    msaa == 4 || msaa == 8 || msaa == 16)) {
            cfg->msaa_samples = (msaa == 1) ? 0 : msaa;
        }
    }

    v = read_env("OW_WIDE_FOV", cb, ctx);
    if (v != NULL) {
        int32_t tri = -1;
        if (parse_tristate(v, &tri)) {
            cfg->wide_fov = tri;
        }
    }

    v = read_env("OW_HD_TEX", cb, ctx);
    if (v != NULL) {
        int32_t tri = -1;
        if (parse_tristate(v, &tri)) {
            cfg->hd_textures = tri;
        }
    }

    /* Input, Audio, Networking, VFS backends */
    v = read_env("OW_INPUT", cb, ctx);
    if (v != NULL) {
        if (streq_ci(v, "legacy")) {
            cfg->input = OW_INPUT_LEGACY;
        } else if (streq_ci(v, "sdl3")) {
            cfg->input = OW_INPUT_SDL3;
        }
    }

    v = read_env("OW_AUDIO", cb, ctx);
    if (v != NULL) {
        if (streq_ci(v, "legacy")) {
            cfg->audio = OW_AUDIO_LEGACY;
        } else if (streq_ci(v, "sdl3")) {
            cfg->audio = OW_AUDIO_SDL3;
        }
    }

    v = read_env("OW_NET", cb, ctx);
    if (v != NULL) {
        if (streq_ci(v, "legacy")) {
            cfg->net = OW_NET_LEGACY;
        } else if (streq_ci(v, "none")) {
            cfg->net = OW_NET_NONE;
        } else if (streq_ci(v, "loopback")) {
            cfg->net = OW_NET_LOOPBACK;
        } else if (streq_ci(v, "dplay") || streq_ci(v, "directplay")) {
            cfg->net = OW_NET_DPLAY;
        } else if (streq_ci(v, "webrtc")) {
            cfg->net = OW_NET_WEBRTC;
        }
    }

    v = read_env("OW_VFS", cb, ctx);
    if (v != NULL) {
        if (streq_ci(v, "legacy")) {
            cfg->vfs = OW_VFS_LEGACY;
        } else if (streq_ci(v, "casefold") || streq_ci(v, "vfs")) {
            cfg->vfs = OW_VFS_CASEFOLD;
        }
    }

    /* Optional directories & URLs */
    copy_path(cfg->tex_dump_dir,    read_env("OW_TEX_DUMP_DIR", cb, ctx));
    copy_path(cfg->tex_pack_dir,    read_env("OW_TEX_PACK_DIR", cb, ctx));
    copy_path(cfg->capture_dir,     read_env("OW_CAPTURE_DIR", cb, ctx));
    copy_path(cfg->input_config,    read_env("OW_INPUT_CONFIG", cb, ctx));
    copy_path(cfg->sfx_dump_dir,    read_env("OW_SFX_DUMP_DIR", cb, ctx));
    copy_path(cfg->sfx_pack_dir,    read_env("OW_SFX_PACK_DIR", cb, ctx));
    copy_path(cfg->music_dir,       read_env("OW_MUSIC_DIR", cb, ctx));
    copy_path(cfg->net_signal,      read_env("OW_NET_SIGNAL", cb, ctx));
    copy_path(cfg->ice_servers,     read_env("OW_ICE_SERVERS", cb, ctx));
    copy_path(cfg->game_dir,        read_env("OW_GAME_DIR", cb, ctx));
    copy_path(cfg->custom_misn_dir, read_env("OW_CUSTOM_MISN_DIR", cb, ctx));
}

int32_t ow_phase3_any_enabled(const ow_phase3_config *cfg)
{
    if (cfg == NULL) {
        return 0;
    }
    return (cfg->renderer != OW_REN_LEGACY ||
            cfg->input    != OW_INPUT_LEGACY ||
            cfg->audio    != OW_AUDIO_LEGACY ||
            cfg->net      != OW_NET_LEGACY ||
            cfg->vfs      != OW_VFS_LEGACY) ? 1 : 0;
}

void ow_phase3_resolve_visual_switches(const ow_phase3_config *cfg,
                                       ow_visual_switches *out_sw)
{
    int32_t preset;

    if (out_sw == NULL) {
        return;
    }
    memset(out_sw, 0, sizeof(*out_sw));
    out_sw->struct_size = (uint32_t)sizeof(*out_sw);

    preset = (cfg != NULL) ? cfg->visual_mode : OW_VMODE_CLASSIC_D3D;
    out_sw->preset = preset;

    /* Base preset defaults */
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
        /* OW_VMODE_CLASSIC_D3D */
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

    /* Apply individual composable overrides */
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

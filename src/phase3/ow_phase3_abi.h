#ifndef OW_PHASE3_ABI_H
#define OW_PHASE3_ABI_H

/* Pure C89/C11 flat ABI contract for the OpenOutwars Phase 2 <-> Phase 3
 * runtime bridge (32-bit ow_phase3.dll loaded by Watcom dinput.dll on demand,
 * and statically linked in Phase 4 standalone builds).
 *
 * RULES:
 *  - ZERO SDL, OpenGL, Win32, or C++ headers included here.
 *  - Strictly C89-compatible syntax so Open Watcom 2.0, GCC, Clang, MinGW,
 *    and MSVC can all include this header without warnings.
 *  - All exported functions use OW_P3_CALL (__cdecl on Win32/Watcom).
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) || defined(__WATCOMC__)
#  define OW_P3_CALL __cdecl
#  if defined(OW_PHASE3_BUILD_DLL)
#    define OW_P3_EXPORT __declspec(dllexport)
#  else
#    define OW_P3_EXPORT
#  endif
#else
#  define OW_P3_CALL
#  if defined(OW_PHASE3_BUILD_DLL) && (defined(__GNUC__) || defined(__clang__))
#    define OW_P3_EXPORT __attribute__((visibility("default")))
#  else
#    define OW_P3_EXPORT
#  endif
#endif

#define OW_PHASE3_ABI_VERSION 1u
#define OW_PHASE3_PATH_CAP    512u
#define OW_PHASE3_MAX_CHANNELS 20u

/* ---------------------------------------------------------------------------
 * Subsystem backend selectors (0 = LEGACY so Phase 2 default is untouched)
 * --------------------------------------------------------------------------- */

typedef enum ow_renderer_backend {
    OW_REN_LEGACY  = 0,
    OW_REN_GL3     = 1,
    OW_REN_SDL3GPU = 2
} ow_renderer_backend;

typedef enum ow_visual_mode_preset {
    OW_VMODE_CLASSIC_SW  = 0,
    OW_VMODE_CLASSIC_D3D = 1,
    OW_VMODE_ENHANCED    = 2
} ow_visual_mode_preset;

typedef enum ow_fog_mode {
    OW_FOG_AUTO        = 0,
    OW_FOG_PER_CHANNEL = 1, /* Classic Software: 0x52D41C..0x52D424 (2/p per channel) */
    OW_FOG_SCALAR      = 2  /* Classic Direct3D: 0x52D2B4 (mean 1/p, end = range/mean) */
} ow_fog_mode;

typedef enum ow_filter_mode {
    OW_FILTER_AUTO       = 0,
    OW_FILTER_NEAREST    = 1, /* Classic Software: all nearest */
    OW_FILTER_D3D_FLAG80 = 2, /* Classic Direct3D: linear except flag_80 != 0 (0x4F0D8C) */
    OW_FILTER_ANISO      = 3  /* Enhanced: trilinear mipmaps + anisotropic filtering */
} ow_filter_mode;

typedef enum ow_input_backend {
    OW_INPUT_LEGACY = 0,
    OW_INPUT_SDL3   = 1
} ow_input_backend;

typedef enum ow_audio_backend {
    OW_AUDIO_LEGACY = 0,
    OW_AUDIO_SDL3   = 1
} ow_audio_backend;

typedef enum ow_net_backend {
    OW_NET_LEGACY   = 0,
    OW_NET_NONE     = 1,
    OW_NET_LOOPBACK = 2,
    OW_NET_DPLAY    = 3,
    OW_NET_WEBRTC   = 4
} ow_net_backend;

typedef enum ow_vfs_backend {
    OW_VFS_LEGACY   = 0,
    OW_VFS_CASEFOLD = 1
} ow_vfs_backend;

/* ---------------------------------------------------------------------------
 * Runtime configuration populated from OW_* environment variables
 * --------------------------------------------------------------------------- */

typedef struct ow_phase3_config {
    uint32_t struct_size; /* sizeof(ow_phase3_config) */

    /* Subsystem toggles (0 = legacy Phase 2 behavior) */
    int32_t renderer;     /* ow_renderer_backend */
    int32_t input;        /* ow_input_backend */
    int32_t audio;        /* ow_audio_backend */
    int32_t net;          /* ow_net_backend */
    int32_t vfs;          /* ow_vfs_backend */

    /* Renderer visual mode preset + composable per-switch overrides
     * (-1 / *_AUTO means inherit from visual_mode preset). */
    int32_t visual_mode;  /* ow_visual_mode_preset */
    int32_t fog_mode;     /* ow_fog_mode */
    int32_t filter_mode;  /* ow_filter_mode */
    int32_t dither_16bit; /* -1=auto, 0=off, 1=on */
    int32_t width;        /* 0=preset default (640 classic / window enhanced) */
    int32_t height;       /* 0=preset default (480 classic / window enhanced) */
    int32_t fps_cap;      /* -1=auto (30 classic / 0 enhanced), 0=uncapped, >0=cap */
    int32_t msaa_samples; /* -1=auto (0 classic / 4 enhanced), 0/2/4/8/16 */
    int32_t wide_fov;     /* -1=auto (0 classic / 1 enhanced), 0=4:3, 1=Hor+ wide */
    int32_t hd_textures;  /* -1=auto (0 classic / 1 enhanced), 0=off, 1=on */

    /* Fixed-size paths (NUL-terminated; empty string = disabled) */
    char tex_dump_dir[OW_PHASE3_PATH_CAP];
    char tex_pack_dir[OW_PHASE3_PATH_CAP];
    char capture_dir[OW_PHASE3_PATH_CAP];
    char input_config[OW_PHASE3_PATH_CAP];
    char sfx_dump_dir[OW_PHASE3_PATH_CAP];
    char sfx_pack_dir[OW_PHASE3_PATH_CAP];
    char music_dir[OW_PHASE3_PATH_CAP];
    char net_signal[OW_PHASE3_PATH_CAP];
    char ice_servers[OW_PHASE3_PATH_CAP];
    char game_dir[OW_PHASE3_PATH_CAP];
    char custom_misn_dir[OW_PHASE3_PATH_CAP];
} ow_phase3_config;

/* Resolved concrete switches after applying preset defaults + individual overrides. */
typedef struct ow_visual_switches {
    uint32_t struct_size;
    int32_t  preset;         /* ow_visual_mode_preset */
    int32_t  fog_mode;       /* OW_FOG_PER_CHANNEL or OW_FOG_SCALAR */
    int32_t  filter_mode;    /* OW_FILTER_NEAREST, D3D_FLAG80, or ANISO */
    int32_t  dither_16bit;   /* 0 or 1 */
    int32_t  width;          /* >= 320 */
    int32_t  height;         /* >= 200 */
    int32_t  fps_cap;        /* 0 = uncapped, >0 = cap */
    int32_t  msaa_samples;   /* 0, 2, 4, 8, 16 */
    int32_t  wide_fov;       /* 0 = 4:3, 1 = Hor+ widescreen */
    int32_t  hd_textures;    /* 0 or 1 */
    int32_t  depth_bits;     /* 16 (classic) or 24/32 (enhanced) */
    int32_t  half_texel_uv;  /* 1 for D3D flag_80==0 rule (0x4D7BEC), 0 otherwise */
} ow_visual_switches;

/* ---------------------------------------------------------------------------
 * Fixed-width POD descriptors shared across the 32-bit DLL boundary
 * --------------------------------------------------------------------------- */

typedef struct ow_p3_atmosphere {
    uint32_t fog_enabled;
    uint32_t detail_level;   /* 0, 1, 2 (0.5x, 0.75x, 1.0x ranges) */
    uint8_t  fog_rgb[3];
    uint8_t  bg_rgb[3];
    uint8_t  pad0[2];
    float    fog_range;
    float    clip_range;
    float    fog_power[3];   /* raw .MIS power [0..1] per R,G,B */
    float    sw_fog_factor[3]; /* 2/clamp(p,0,1) matching 0x52D41C..0x52D424 */
    float    d3d_fog_end;    /* fog_range / mean(1/p) matching 0x4E7EA8 */
} ow_p3_atmosphere;

typedef struct ow_p3_tex_desc {
    const uint8_t  *pixels;      /* w*h 8-bit palette indices */
    const uint16_t *palette;     /* 256 x u16 (555 or 565 per is_565) */
    uint32_t        width;
    uint32_t        height;
    uint32_t        see_through; /* TIM flag 0x10. 1: colour 0x0000 is transparent. More in ow_renderer.h */
    uint32_t        flag_40;     /* raw flags & 0x40 */
    uint32_t        flag_80;     /* raw flags & 0x80 (unfiltered in D3D) */
    uint32_t        is_565;      /* 0 = RGB555, 1 = RGB565 */
} ow_p3_tex_desc;

typedef struct ow_p3_dik_event {
    uint32_t dik_code;   /* DirectInput scancode 0x01..0xED */
    uint32_t pressed;    /* 0x80 down, 0x00 up */
    uint32_t timestamp;  /* ms */
} ow_p3_dik_event;

typedef struct ow_p3_pointer_state {
    int32_t  rel_x;
    int32_t  rel_y;
    int32_t  wheel_y;
    uint32_t buttons;    /* bit 0=L, 1=R, 2=M, 3=X1, 4=X2 */
} ow_p3_pointer_state;

typedef struct ow_p3_gamepad_state {
    uint32_t connected;
    uint8_t  half_axes[12]; /* Outwars 12 half-axes (+X,-X,+Y,-Y,...) 0..255 */
    uint32_t buttons;       /* bitmask up to 32 buttons */
    int32_t  pov_angle;     /* -1 centered, else hundredths of degree 0..35999 */
} ow_p3_gamepad_state;

typedef struct ow_p3_listener {
    int32_t offset[3]; /* from view_offset(0) 0x4E1D00 */
    int32_t basis[9];  /* 3x3 fixed basis from view_basis(0) 0x4E1D20 */
    int32_t master_vol;/* [0x13FAFDC] */
} ow_p3_listener;

/* Mirrors the 52-byte sound request packet at 0xFA265C (13 dwords) from #20. */
typedef struct ow_p3_sound_packet {
    int32_t  bank_sfx_id; /* +0x00 */
    int32_t  key;         /* +0x04 */
    int32_t  logical_ch;  /* +0x08 */
    int32_t  vol_pct;     /* +0x0C (-1 = unused, else 0..99) */
    int32_t  reserved_10; /* +0x10 */
    int32_t  reserved_14; /* +0x14 */
    int32_t  min_dist;    /* +0x18 */
    int32_t  max_dist;    /* +0x1C (-1 = QMixer distance mapping) */
    float    scale_f32;   /* +0x20 */
    int32_t  reserved_24; /* +0x24 */
    int32_t  has_pos;     /* +0x28 != NULL */
    int32_t  pos[3];      /* dereferenced world XYZ when has_pos != 0 */
    uint32_t flags;       /* +0x30 (bit 0: non-positional, bit 5: 0x20 cull) */
} ow_p3_sound_packet;

typedef struct ow_p3_net_session_desc {
    char     name[64];
    char     mission[64];
    uint32_t max_players;
    uint32_t cur_players;
    uint32_t flags;
    uint32_t port;
    char     host_addr[128];
} ow_p3_net_session_desc;

typedef struct ow_p3_net_event {
    uint32_t type;       /* 1=peer_join, 2=peer_leave, 3=data, 4=disconnected */
    uint32_t peer_id;
    uint32_t reliable;
    uint32_t data_len;
    uint8_t *data;       /* valid until next poll() */
} ow_p3_net_event;

/* ---------------------------------------------------------------------------
 * Subsystem vtables exposed through ow_phase3_api
 * --------------------------------------------------------------------------- */

typedef struct ow_p3_vfs_api {
    int32_t (OW_P3_CALL *mount)(const char *base_dir, const char *overlay_dir);
    void    (OW_P3_CALL *unmount)(void);
    int32_t (OW_P3_CALL *resolve)(const char *rel_path, char *out_os_path,
                                  uint32_t out_cap, int32_t *out_is_overlay);
    int32_t (OW_P3_CALL *resolve_write)(const char *rel_path, char *out_os_path,
                                        uint32_t out_cap);
} ow_p3_vfs_api;

typedef struct ow_p3_renderer_api {
    int32_t (OW_P3_CALL *init)(void *native_hwnd, const ow_visual_switches *sw);
    void    (OW_P3_CALL *shutdown)(void);
    int32_t (OW_P3_CALL *resize)(int32_t width, int32_t height);
    int32_t (OW_P3_CALL *set_visual_mode)(const ow_visual_switches *sw);
    void    (OW_P3_CALL *set_atmosphere)(const ow_p3_atmosphere *atmo);
    int32_t (OW_P3_CALL *upload_texture)(uint32_t slot, const ow_p3_tex_desc *tex);
    void    (OW_P3_CALL *clear_textures)(void);
    void    (OW_P3_CALL *begin_frame)(void);
    int32_t (OW_P3_CALL *submit_d3d_packet)(const uint8_t *packet, uint32_t packet_bytes);
    void    (OW_P3_CALL *upload_2d_rgb565)(const uint16_t *pixels, int32_t w, int32_t h,
                                           int32_t pitch_bytes, int32_t transparent_zero);
    void    (OW_P3_CALL *end_frame)(void);
    void    (OW_P3_CALL *present)(void);
    int32_t (OW_P3_CALL *readback_rgba)(uint8_t *dst_rgba, int32_t w, int32_t h);
} ow_p3_renderer_api;

typedef struct ow_p3_input_api {
    int32_t (OW_P3_CALL *init)(void);
    void    (OW_P3_CALL *shutdown)(void);
    int32_t (OW_P3_CALL *pump_events)(void); /* returns 0 if quit requested */
    void    (OW_P3_CALL *read_dik_state)(uint8_t out_keys[256]);
    uint32_t(OW_P3_CALL *read_dik_events)(ow_p3_dik_event *out_events, uint32_t max_events);
    void    (OW_P3_CALL *read_pointer)(ow_p3_pointer_state *out_ptr);
    void    (OW_P3_CALL *read_gamepad)(ow_p3_gamepad_state *out_pad);
    int32_t (OW_P3_CALL *reload_bindings)(const char *config_path);
} ow_p3_input_api;

typedef struct ow_p3_audio_api {
    int32_t (OW_P3_CALL *init)(void);
    void    (OW_P3_CALL *shutdown)(void);
    int32_t (OW_P3_CALL *load_gry_bank)(uint32_t bank_slot, const char *rel_path);
    void    (OW_P3_CALL *unload_gry_bank)(uint32_t bank_slot);
    void    (OW_P3_CALL *refresh_listener)(const ow_p3_listener *listener);
    int32_t (OW_P3_CALL *start_packet)(const ow_p3_sound_packet *pkt);
    void    (OW_P3_CALL *update_packet)(const ow_p3_sound_packet *pkt);
    void    (OW_P3_CALL *stop_packet)(const ow_p3_sound_packet *pkt);
    void    (OW_P3_CALL *flush_channels)(int32_t channel);
    int32_t (OW_P3_CALL *voice_load)(const char *rel_path, int32_t slot_id);
    int32_t (OW_P3_CALL *voice_play)(int32_t slot_id);
    void    (OW_P3_CALL *voice_stop)(void);
    void    (OW_P3_CALL *voice_free)(int32_t slot_index);
    int32_t (OW_P3_CALL *voice_is_done)(void);
    int32_t (OW_P3_CALL *cd_command)(uint32_t cmd, int32_t track_or_arg);
} ow_p3_audio_api;

typedef struct ow_p3_net_api {
    int32_t  (OW_P3_CALL *init)(int32_t backend);
    void     (OW_P3_CALL *shutdown)(void);
    int32_t  (OW_P3_CALL *host)(const ow_p3_net_session_desc *desc);
    int32_t  (OW_P3_CALL *discover)(ow_p3_net_session_desc *out_list, uint32_t max_items,
                                    uint32_t *out_count);
    int32_t  (OW_P3_CALL *join)(const char *address, const ow_p3_net_session_desc *desc);
    void     (OW_P3_CALL *leave)(void);
    int32_t  (OW_P3_CALL *send)(uint32_t peer_id, const void *data, uint32_t len,
                                uint32_t reliable);
    uint32_t (OW_P3_CALL *poll)(ow_p3_net_event *out_events, uint32_t max_events);
    uint32_t (OW_P3_CALL *local_peer_id)(void);
    int32_t  (OW_P3_CALL *download_mission)(const char *url, const char *dest_name);
} ow_p3_net_api;

typedef struct ow_phase3_api {
    uint32_t           abi_version;
    uint32_t           struct_size;
    const char        *version_string;
    int32_t  (OW_P3_CALL *init)(const ow_phase3_config *cfg);
    void     (OW_P3_CALL *shutdown)(void);
    ow_p3_vfs_api      vfs;
    ow_p3_renderer_api renderer;
    ow_p3_input_api    input;
    ow_p3_audio_api    audio;
    ow_p3_net_api      net;
} ow_phase3_api;

/* Dynamic entrypoint exported by 32-bit ow_phase3.dll (and linked in Phase 4). */
typedef const ow_phase3_api *(OW_P3_CALL *ow_phase3_get_api_fn)(uint32_t expected_abi);

OW_P3_EXPORT const ow_phase3_api *OW_P3_CALL ow_phase3_get_api(uint32_t expected_abi);

/* ---------------------------------------------------------------------------
 * Configuration helpers (implemented in ow_phase3_config.c)
 * --------------------------------------------------------------------------- */

typedef const char *(OW_P3_CALL *ow_phase3_getenv_fn)(const char *name, void *ctx);

void    ow_phase3_config_defaults(ow_phase3_config *cfg);
void    ow_phase3_config_from_env(ow_phase3_config *cfg,
                                  ow_phase3_getenv_fn getenv_cb, void *ctx);
int32_t ow_phase3_any_enabled(const ow_phase3_config *cfg);
void    ow_phase3_resolve_visual_switches(const ow_phase3_config *cfg,
                                          ow_visual_switches *out_sw);

#ifdef __cplusplus
}
#endif

#endif /* OW_PHASE3_ABI_H */

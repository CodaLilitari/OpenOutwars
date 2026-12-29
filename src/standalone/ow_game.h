#ifndef OW_GAME_H
#define OW_GAME_H

/* OpenOutwars Phase 4: Unified 64-bit Standalone Engine Runtime.
 *
 * Integrates Phase 3 subsystems (ow_vfs, ow_renderer, ow_audio, ow_input, ow_net)
 * with the Phase 4 deterministic simulation core (ow_sim) and format loaders
 * (ow_formats) behind a single non-blocking frame tick: ow_game_step(game, dt_ms).
 */

#include "phase3/ow_phase3_abi.h"
#include "renderer/ow_sha256.h"
#include "standalone/ow_camera.h"
#include "standalone/ow_formats.h"
#include "standalone/ow_replay.h"
#include "standalone/ow_sim.h"
#include "vfs/ow_pe_rsrc.h"
#include "vfs/ow_vfs.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ow_game ow_game;
struct ow_shell;
struct ow_net_session;
struct ow_game_net;
struct ow_audio_bridge;
struct ow_audio_ctx;
struct ow_render_scene;
struct ow_updater;
struct ow_input_ctx;

/* How he plays: how fast the mouse turns him, how fast it goes up and down, both 1 to 10 as on the
 * original's slider, where 5 makes one of each count, and whether W, A, S and D aim as they do
 * there. Else he walks with them. */
typedef struct ow_game_controls {
    int32_t mouse_x, mouse_y;
    int     letters_aim;
} ow_game_controls;

typedef struct ow_game_config {
    const char *game_dir;          /* Read-only base Outwars data directory */
    const char *overlay_dir;       /* Optional writable overlay directory */
    const char *renderer_name;     /* "gl3" | "sdl3gpu" | "none" */
    int32_t     visual_mode;       /* OW_VMODE_CLASSIC_SW / CLASSIC_D3D / ENHANCED */
    int32_t     width;             /* 0 = visual mode default (640 / 1280) */
    int32_t     height;            /* 0 = visual mode default (480 / 720) */
    int         headless;          /* 1 = no window/audio/interactive input */
    int         offscreen;         /* 1 = hidden offscreen GL3/GPU FBO target */
    int         enable_audio;      /* 1 = initialize Phase 3 3D SDL3 audio */
    int         enable_input;      /* 1 = initialize Phase 3 SDL3 input */
    const char *net_backend;       /* how a network game's machines meet: "webrtc", also for "none", or "loopback" */
    const char *net_callsign;      /* what the others call him */
    const char *tex_dump_dir;
    const char *tex_pack_dir;
    const char *sfx_dump_dir;
    const char *sfx_pack_dir;
    const char *music_dir;
    const char *input_config_path;

    /* Stage 2 additive configuration fields */
    const char *game_iso;          /* Optional read-only ISO 9660 / Joliet .iso/.bin */
    int         enable_shell;      /* 1 = start in Shell UI / First-Run Asset Setup */
    int         mp_host;           /* 1 = open a waiting room for a network game */
    const char *mp_join_url;       /* or go into somebody else's */
    const char *mp_lobby_url;      /* the lobby through which they meet */
    const char *mp_password;
    const char *mp_missions_dir;   /* where missions from others go, and where there are some, or NULL for the usual place */
    int32_t     mp_launch;         /* ready at once, and a host launches with so many players. 0 = as he says */
    int32_t     mp_mode;           /* what a network game is about, ow_mp_mode, or -1 for what its mission says */
    int32_t     suit_class;        /* -1 = mission default, else ow_suit_class (0..4) */
    int32_t     hud_style;         /* ow_hud_style: 0=auto, 1=classic, 2=enhanced */
    ow_game_controls controls;

    /* Detail level & rendering controls (Item 6: matching 0x46D7A8/0x46D844/0x46D8D8) */
    int32_t     detail_level;      /* 0=Low, 1=Medium, 2=High (default 2) */
    int         fog_enabled;       /* 1=obey .MIS fog_on (default), 0=force fog off */
    int         hide_hud;          /* 1=suppress 2D HUD overlay for clean 3D captures */

    /* Auto-updater configuration (opt-in for interactive desktop; disabled headless/offline) */
    int         enable_update_check; /* 1 = non-blocking background GitHub Release check */
    int         update_channel;      /* 0 = stable, 1 = prerelease */
    int         offline;             /* 1 = offline mode (disables update check) */
    int         limit_mix;          /* opt-in peak control on the final stereo mix */
} ow_game_config;

typedef struct ow_capture_receipt {
    char     out_png[OW_PHASE3_PATH_CAP];
    char     sha256_hex[OW_SHA256_HEX_SIZE];
    int32_t  width;
    int32_t  height;
    int32_t  visual_mode;
    float    non_black_pct;
    double   mean_rgb[3];
    uint32_t collected_faces; /* GPU faces from the current tick, 0 on other paths */
    char     backend[24];     /* actual backend, or "software" for the direct rasterizer */
    char     driver[64];      /* active SDL GPU driver, otherwise empty */
} ow_capture_receipt;

void ow_game_config_defaults(ow_game_config *cfg);

/* Lifecycle */
int  ow_game_create(const ow_game_config *cfg, ow_game **out_game);
void ow_game_destroy(ow_game *game);

/* Mount/remount a read-only game directory (and optional writable overlay). */
int  ow_game_mount_dir(ow_game *game, const char *game_dir, const char *overlay_dir);

/* Mount/remount a read-only ISO 9660 / Joliet CD image (.iso / raw .bin). */
int  ow_game_mount_iso(ow_game *game, const char *iso_path, const char *overlay_dir);
int  ow_game_mount_iso_memory(ow_game *game, const uint8_t *data, size_t size,
                              int copy_data, const char *overlay_dir);

/* Load a mission by name ("Mik01", "Rag01", "Anub03", "mikhal1m") from VFS
 * (misn/ or netmisn/), OR from an explicit external OS .mis file path
 * (extra_mis_path != NULL, e.g. fan-made missions while still loading
 * structs .dpc/.tpc/.gpc/.rpc from game_dir via VFS). */
int  ow_game_load_mission(ow_game *game, const char *mission_name,
                          const char *extra_mis_path, uint32_t seed);

/* Apply a selected kit while constructing the player, before starting
 * effects (including a deployed glider) or choosing player model files. */
struct ow_campaign_save;
int ow_game_load_sortie(ow_game *game, const char *mission_name, uint32_t seed,
                        const struct ow_campaign_save *loadout);

/* The mission that is loaded begins again, whatever it has been loaded from. */
void ow_game_restart(ow_game *game, uint32_t seed);

/* Single non-blocking frame tick (shared by desktop loop, headless CLI, MCP, and WASM). */
int  ow_game_step(ow_game *game, uint32_t dt_ms);
int  ow_game_step_us(ow_game *game, uint32_t dt_us);

/* Live visual mode & HUD style switching (classic_sw / classic_d3d / enhanced). */
int  ow_game_set_visual_mode(ow_game *game, int32_t visual_mode, int32_t width, int32_t height);
int32_t ow_game_get_visual_mode(const ow_game *game);
void    ow_game_set_hud_style(ow_game *game, int32_t hud_style);
int32_t ow_game_get_hud_style(const ow_game *game);
int32_t ow_game_effective_hud_style(const ow_game *game);

/* Live detail level switching (0=Low, 1=Medium, 2=High: scales LOD divisor & fog/clip ranges). */
int     ow_game_set_detail_level(ow_game *game, int32_t detail_level);
int32_t ow_game_get_detail_level(const ow_game *game);
void    ow_game_set_fog_enabled(ow_game *game, int enabled);
int     ow_game_get_fog_enabled(const ow_game *game);

/* Explicit camera override & HUD visibility toggle (for reproducible camera comparisons). */
void ow_game_set_camera_override(ow_game *game, const float eye[3],
                                 const float target[3], const float up[3]);
void ow_game_clear_camera_override(ow_game *game);
void ow_game_set_hud_hidden(ow_game *game, int hidden);

/* The camera of the next picture: where it is, how it is turned, and how it
 * projects on a screen of the visual mode's size. */
void ow_game_camera(const ow_game *game, ow_camera *cam);

/* Read active scaled atmosphere, far clip, and per-frame DPC LOD/zone telemetry. */
int  ow_game_get_last_render_stats(const ow_game *game,
                                   ow_dpc_eval_stats *out_stats,
                                   ow_p3_atmosphere *out_atmo,
                                   float *out_zfar);

/* Inject input for the next simulation step (used by headless, MCP, and WASM). */
void ow_game_set_input(ow_game *game, const ow_sim_input *in);

/* Whether a menu is there, and the mission waits */
int ow_game_in_menu(const ow_game *game);

/* What the keyboard's keys do: 0x80 for each that is down. One that has just
 * gone down goes to the menus and the chat first, while there are any, and one
 * that they have taken does nothing in the game until it is let go: those are
 * cleared in keys. Without them Escape quits. F10 changes the visual mode and
 * F11 the level of detail, to the next one and from the last to the first. */
void ow_game_read_keys(ow_game *game, uint8_t keys[256]);
/* What somebody has written, for the menus and the chat (ow_shell_writes) */
void ow_game_read_text(ow_game *game, const char *text);

/* How he plays. For no game: as it is at first. */
void ow_game_set_controls(ow_game *game, const ow_game_controls *controls);
void ow_game_get_controls(const ow_game *game, ow_game_controls *out);

/* The mouse has gone so far to the right and towards him. That is added to in, as fast as he wants
 * it and in whole counts. What is less than one waits for the next time, and so does a single one
 * that the original would do nothing with. */
void ow_game_move_mouse(ow_game *game, float right, float down, ow_sim_input *in);

/* Its buttons (bit 0 the left one, 1 the right one and 2 the middle one) do what they do in the
 * original: they fire, lift him with his jets and take the next weapon. One that has gone down in a
 * menu does nothing until it is let go. The original does not know a wheel: here each notch down
 * takes the next weapon and each notch up (wheel > 0) the one before. */
void ow_game_press_mouse(ow_game *game, uint32_t buttons, int32_t wheel, ow_sim_input *in);

/* A pad: the left stick moves him, the right one does what the mouse does */
void ow_game_read_gamepad(ow_game *game, const ow_p3_gamepad_state *pad, ow_sim_input *in);

/* All that the keyboard, the mouse and a pad have done since the last time is added to in, and the
 * menus get theirs. While he plays, the window keeps the pointer. Returns 0 when the player wants
 * to end the game. A game that has them itself (enable_input) does this in each step. Only there
 * with SDL's input (OW_STANDALONE_HAVE_INPUT). */
int ow_game_read_input(ow_game *game, struct ow_input_ctx *input, ow_sim_input *in);

/* Audio mute/unmute helper. */
void ow_game_set_audio_muted(ow_game *game, int muted);
int  ow_game_is_audio_muted(const ow_game *game);

/* How loud everything is, in per cent */
void ow_game_set_volume(ow_game *game, int32_t percent);

/* Query or signal quit (from SDL_EVENT_QUIT, ESC in direct mode, or Shell Exit). */
int  ow_game_should_quit(const ow_game *game);
void ow_game_request_quit(ow_game *game);

/* Accessors */
ow_sim                  *ow_game_sim(ow_game *game);
const ow_sim            *ow_game_sim_const(const ow_game *game);
const ow_vfs            *ow_game_vfs(const ow_game *game);
const ow_pe_string_table *ow_game_res_strings(const ow_game *game);
const char              *ow_game_get_res_string(const ow_game *game, uint32_t id);
const ow_asset_archives *ow_game_archives(const ow_game *game);
const ow_mml_list       *ow_game_mml(const ow_game *game);
const ow_spt_screen     *ow_game_main_menu_spt(const ow_game *game);
const char              *ow_game_briefing_text(const ow_game *game);
const char              *ow_game_renderer_name(const ow_game *game);
const char              *ow_game_game_dir(const ow_game *game);
const uint8_t           *ow_game_font_8x8(const ow_game *game, int *out_has_font);
struct ow_shell         *ow_game_shell(ow_game *game);
struct ow_net_session   *ow_game_net_session(ow_game *game);
struct ow_game_net      *ow_game_net_of(ow_game *game); /* ow_game_net.h */
struct ow_audio_bridge  *ow_game_audio_bridge(ow_game *game);
/* Borrowed mixer, or NULL without audio. Offscreen games have no device
 * callback and can drain it deterministically with ow_audio_mix_frames. */
struct ow_audio_ctx     *ow_game_audio(ow_game *game);
struct ow_render_scene  *ow_game_render_scene(ow_game *game);
struct ow_updater       *ow_game_updater(ow_game *game);

/* The current RGB565 software view, without a graphics device. A scene
 * is 640 x 404, or 640 x 480 with the cockpit (before the text layer).
 * water_time_us controls the animated waves. The returned storage belongs
 * to the game until another draw, load or destroy. NULL before the first
 * picture or if the view is unavailable. */
const uint16_t *ow_game_software_view(ow_game *game, uint64_t water_time_us, int cockpit);

/* The polygons of the current scene as Classic: Direct3D draws them, in its
 * list (ow_classic_hard). NULL on the same conditions. */
struct ow_classic *ow_game_hard_view(ow_game *game, uint64_t water_time_us);

/* Offscreen/active frame capture to opaque PNG + SHA-256 receipt.
 * If visual_mode < 0, keeps the current visual mode.
 * If width/height <= 0, uses the visual mode's default resolution. */
int  ow_game_capture_frame(ow_game *game, const char *out_png,
                           int32_t visual_mode, int32_t width, int32_t height,
                           ow_capture_receipt *out_receipt);

/* Utility: parse visual mode ("classic_sw"|"classic", "classic_d3d"|"classic_filtered", "enhanced"),
 * detail level ("0"|"low", "1"|"medium", "2"|"high") and HUD style ("auto", "classic", "enhanced"). */
int  ow_parse_visual_mode_str(const char *s, int32_t *out_mode);
const char *ow_visual_mode_name(int32_t mode);
int  ow_parse_detail_level_str(const char *s, int32_t *out_detail);
const char *ow_detail_level_name(int32_t detail_level);
int  ow_parse_hud_style_str(const char *s, int32_t *out_style);
const char *ow_hud_style_name(int32_t style);

#ifdef __cplusplus
}
#endif

#endif /* OW_GAME_H */

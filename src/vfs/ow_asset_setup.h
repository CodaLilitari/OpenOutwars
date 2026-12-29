#ifndef OW_ASSET_SETUP_H
#define OW_ASSET_SETUP_H

/* OpenOutwars Stage 2 Frozen Contract: Retail Asset Targeting, Config, ZIP & Dialogs.
 *
 * Owner of implementation: `parity-assets-android` worker
 *   - src/vfs/ow_zip_extract.c
 *   - src/vfs/ow_asset_setup.c
 *   - src/wasm/ow_wasm_assets.c
 *   - web/asset_picker.js
 *   - cmake/Stage2_Assets.cmake (defines OW_STAGE2_HAVE_ASSETS=1)
 *
 * Zero bundled retail game data — targets player-owned assets from:
 *   1. Installed Outwars folder (retail CD install or GOG install)
 *   2. Retail CD ISO 9660 / Joliet `.iso` or raw `.bin` image (direct mount or extract)
 *   3. `.zip` archive (pure-C11 stored + DEFLATE extractor, zero external unzip binary)
 *   4. GOG Inno Setup installer (`setup_outwars_1.0_*.exe`, detected via
 *      "Inno Setup Setup Data" signature and extracted via `innoextract` when available,
 *      with clear actionable fallback instructions otherwise)
 *
 * Platform config directories:
 *   - Windows: %APPDATA%\OpenOutwars
 *   - macOS:   ~/Library/Application Support/OpenOutwars
 *   - Linux:   $XDG_CONFIG_HOME/openoutwars or ~/.config/openoutwars
 *   - Android: internal filesDir (or OW_ANDROID_DATA_DIR)
 */

#include "phase3/ow_phase3_abi.h"
#include "vfs/ow_vfs.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum ow_asset_source_kind {
    OW_ASSET_SRC_UNKNOWN  = 0,
    OW_ASSET_SRC_FOLDER   = 1,
    OW_ASSET_SRC_ISO      = 2,
    OW_ASSET_SRC_ZIP      = 3,
    OW_ASSET_SRC_INNO_GOG = 4
} ow_asset_source_kind;

typedef enum ow_asset_status {
    OW_ASSET_OK                    =  0,
    OW_ASSET_ERR_INVALID           = -1,
    OW_ASSET_ERR_NOT_FOUND         = -2,
    OW_ASSET_ERR_INCOMPLETE        = -3,
    OW_ASSET_ERR_IO                = -4,
    OW_ASSET_ERR_UNSUPPORTED       = -5,
    OW_ASSET_ERR_EXTRACTOR_MISSING = -6,
    OW_ASSET_ERR_BAD_ARCHIVE       = -7,
    OW_ASSET_ERR_SECURITY          = -8
} ow_asset_status;

typedef struct ow_asset_config {
    char    game_dir[OW_PHASE3_PATH_CAP];
    char    game_iso[OW_PHASE3_PATH_CAP];
    char    overlay_dir[OW_PHASE3_PATH_CAP];
    char    tex_pack_dir[OW_PHASE3_PATH_CAP];
    char    sfx_pack_dir[OW_PHASE3_PATH_CAP];
    char    music_dir[OW_PHASE3_PATH_CAP];
    char    callsign[64];
    char    lobby_url[256];         /* where network games are listed, or empty */
    char    net_address[256];       /* whom he has joined by his address last */
    int32_t visual_mode;
    int32_t width;
    int32_t height;
    int32_t audio_muted;
    int32_t mouse_x;                /* ow_game_controls */
    int32_t mouse_y;
    int32_t letters_aim;
    int32_t update_check_enabled;
    char    update_channel[32];
} ow_asset_config;

typedef struct ow_asset_validation {
    int      valid;           /* 1 if minimum playable retail/trial assets present */
    int      has_misn;        /* misn/ or netmisn/ contains >= 1 .mis */
    int      has_structs;     /* structs/ contains .dpc/.tpc */
    int      has_units_ff;    /* units.ff present */
    int      has_motion_ff;   /* motion.ff present */
    int      has_outwars_cmp; /* outwars.cmp present */
    int      has_outwars_mml; /* outwars.mml present */
    int      has_shelldb;     /* shelldb/ present */
    uint32_t mis_count;
    char     summary[256];
} ow_asset_validation;

typedef struct ow_asset_import_result {
    int                  status;         /* ow_asset_status */
    ow_asset_source_kind source_kind;
    uint32_t             files_imported;
    uint64_t             bytes_imported;
    char                 dest_dir[OW_PHASE3_PATH_CAP];
    char                 message[512];
} ow_asset_import_result;

typedef void (*ow_asset_progress_fn)(const char *stage, uint32_t done,
                                     uint32_t total, void *ctx);

typedef void (*ow_asset_picker_cb)(const char *selected_path, void *ctx);

/* ---------------------------------------------------------------------------
 * Persistent Platform Configuration (src/vfs/ow_asset_setup.c)
 * --------------------------------------------------------------------------- */

void ow_asset_config_defaults(ow_asset_config *cfg);

int  ow_asset_default_config_dir(char *out_dir, size_t out_cap);
int  ow_asset_default_data_dir(char *out_dir, size_t out_cap);
/* Where missions from others go in a network game, and where one puts his own for others to have */
int  ow_asset_default_missions_dir(char *out_dir, size_t out_cap);

/* Load/save persistent config.ini in the platform config directory. */
int  ow_asset_config_load(ow_asset_config *out_cfg);
int  ow_asset_config_save(const ow_asset_config *cfg);

/* ---------------------------------------------------------------------------
 * Source Detection, Validation & Import
 * --------------------------------------------------------------------------- */

ow_asset_source_kind ow_asset_detect_source(const char *path);

int  ow_asset_validate_dir(const char *dir_path, ow_asset_validation *out_val);
int  ow_asset_validate_vfs(const ow_vfs *vfs, ow_asset_validation *out_val);

/* Probe saved config, OW_GAME_DIR env, and standard GOG/retail install paths.
 * Returns OW_ASSET_OK if a valid asset directory was found and written to out_dir. */
int  ow_asset_autodetect(char *out_dir, size_t out_cap, ow_asset_validation *out_val);

/* Import assets from folder, ISO 9660/Joliet image, ZIP archive, or GOG Inno Setup .exe
 * into `dest_dir` (if NULL/empty, uses ow_asset_default_data_dir).
 * Never modifies source media. */
int  ow_asset_import(const char *src_path, const char *dest_dir,
                     ow_asset_progress_fn progress_cb, void *progress_ctx,
                     ow_asset_import_result *out_res);

/* ---------------------------------------------------------------------------
 * Pure-C11 ZIP Extractor (Stored + DEFLATE, src/vfs/ow_zip_extract.c)
 * Rejects path traversal ("..", leading '/', drive prefixes) with OW_ASSET_ERR_SECURITY.
 * --------------------------------------------------------------------------- */

int  ow_zip_extract_file(const char *zip_path, const char *dest_dir,
                         ow_asset_progress_fn progress_cb, void *progress_ctx,
                         uint32_t *out_files, uint64_t *out_bytes);

int  ow_zip_extract_memory(const uint8_t *zip_data, size_t zip_size,
                           const char *dest_dir,
                           ow_asset_progress_fn progress_cb, void *progress_ctx,
                           uint32_t *out_files, uint64_t *out_bytes);

/* ---------------------------------------------------------------------------
 * Native / SDL3 Open Folder & File Dialog Helpers
 * (SDL-free header signature: pass SDL_Window* as void*, or NULL.)
 * --------------------------------------------------------------------------- */

/* Open a web page (a release page) in the system browser. OW_ASSET_OK on
 * success; OW_ASSET_ERR_UNSUPPORTED without SDL3 or in the browser build. */
int  ow_asset_open_url(const char *url);

int  ow_asset_show_open_folder_dialog(void *sdl_window, const char *default_location,
                                      ow_asset_picker_cb cb, void *ctx);

int  ow_asset_show_open_file_dialog(void *sdl_window, const char *default_location,
                                    ow_asset_picker_cb cb, void *ctx);

#ifdef __cplusplus
}
#endif

#endif /* OW_ASSET_SETUP_H */

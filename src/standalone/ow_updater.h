#ifndef OW_UPDATER_H
#define OW_UPDATER_H

/* OpenOutwars Phase 4: Client GitHub Release Auto-Updater.
 *
 * Pure C11, zero external shell commands, zero silent auto-installs.
 *
 * Security invariants:
 *   1. HTTPS-only with strict exact-host allowlist (api.github.com, github.com,
 *      objects.githubusercontent.com, release-assets.githubusercontent.com,
 *      github-releases.githubusercontent.com), port 443 only, no userinfo,
 *      no backslashes, TLS peer+host verification enforced, and manual <= 5-hop
 *      redirect validation (CURLOPT_FOLLOWLOCATION=0 / WINHTTP_DISABLE_REDIRECTS).
 *   2. Mandatory SHA256SUMS.txt cryptographic verification (constant-time hex
 *      comparison) before touching any target directory; missing or mismatched
 *      checksum immediately deletes staged files and aborts.
 *   3. Unique private temp staging directory (mkdtemp / atomic Win32 temp dir).
 *   4. Safe bounded ZIP and pure-C11 streaming TAR.GZ extraction rejecting
 *      absolute paths, ".." traversal, backslashes, colons/ADS, symlinks,
 *      hardlinks, device/FIFO entries, Windows DOS reserved names (CON, NUL,
 *      AUX, PRN, COM1..9, LPT1..9), setuid/setgid bits, and zip/tar bombs.
 *   5. Atomic in-place executable swap with rollback on error and .old cleanup
 *      on next launch — zero system()/sh -c/cmd /c shell invocations.
 *   6. Explicit user consent required; automatically disabled in --headless,
 *      --offline, --no-update-check, OW_NO_UPDATE_CHECK=1, and test/replay runs.
 */

#include "renderer/ow_sha256.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Every build passes the version (CMakeLists.txt, docs/releasing.md); 0.0.0
 * marks one that did not. */
#ifndef OW_CLIENT_VERSION
#define OW_CLIENT_VERSION "0.0.0"
#endif

#define OW_UPDATER_REPO_OWNER         "CodaLilitari"
#define OW_UPDATER_REPO_NAME          "OpenOutwars"
#define OW_UPDATER_API_LATEST_URL     "https://api.github.com/repos/CodaLilitari/OpenOutwars/releases/latest"
#define OW_UPDATER_API_LIST_URL       "https://api.github.com/repos/CodaLilitari/OpenOutwars/releases?per_page=10"

#define OW_UPDATER_MAX_JSON_BYTES     (512u * 1024u)                 /* 512 KiB */
#define OW_UPDATER_MAX_SUMS_BYTES     (256u * 1024u)                 /* 256 KiB */
#define OW_UPDATER_MAX_SIG_BYTES      4096u                          /* SHA256SUMS.txt.minisig */
#define OW_UPDATER_MAX_ARCHIVE_BYTES  (256ULL * 1024ULL * 1024ULL)   /* 256 MiB */
#define OW_UPDATER_MAX_EXTRACT_BYTES  (512ULL * 1024ULL * 1024ULL)   /* 512 MiB */
#define OW_UPDATER_MAX_EXTRACT_FILES  4096u
#define OW_UPDATER_MAX_REDIRECTS      5u
#define OW_UPDATER_CHECK_CONNECT_MS   5000u
#define OW_UPDATER_CHECK_TIMEOUT_MS   15000u
#define OW_UPDATER_DL_CONNECT_MS      10000u
#define OW_UPDATER_DL_TIMEOUT_MS      120000u

typedef enum ow_update_status {
    OW_UPDATE_OK                    =  0,
    OW_UPDATE_UP_TO_DATE            =  1,
    OW_UPDATE_AVAILABLE             =  2,
    OW_UPDATE_ERR_INVALID           = -1,
    OW_UPDATE_ERR_NET_DISABLED      = -2,
    OW_UPDATE_ERR_NETWORK           = -3,
    OW_UPDATE_ERR_TIMEOUT           = -4,
    OW_UPDATE_ERR_HTTP              = -5,
    OW_UPDATE_ERR_SECURITY          = -6,
    OW_UPDATE_ERR_PARSE             = -7,
    OW_UPDATE_ERR_NO_ASSET          = -8,
    OW_UPDATE_ERR_CHECKSUM_MISSING  = -9,
    OW_UPDATE_ERR_CHECKSUM_MISMATCH = -10,
    OW_UPDATE_ERR_ARCHIVE           = -11,
    OW_UPDATE_ERR_IO                = -12,
    OW_UPDATE_ERR_READONLY_DIR      = -13,
    OW_UPDATE_ERR_CANCELLED         = -14,
    OW_UPDATE_ERR_UNSUPPORTED       = -15,
    OW_UPDATE_ERR_SIGNATURE         = -16  /* SHA256SUMS.txt unsigned, or not by a trusted key */
} ow_update_status;

typedef enum ow_update_channel {
    OW_UPDATE_CHANNEL_STABLE     = 0,
    OW_UPDATE_CHANNEL_PRERELEASE = 1
} ow_update_channel;

typedef enum ow_update_ui_state {
    OW_UPD_STATE_IDLE              = 0,
    OW_UPD_STATE_CHECKING          = 1,
    OW_UPD_STATE_UP_TO_DATE        = 2,
    OW_UPD_STATE_AVAILABLE         = 3,
    OW_UPD_STATE_DOWNLOADING       = 4,
    OW_UPD_STATE_VERIFYING         = 5,
    OW_UPD_STATE_INSTALLING        = 6,
    OW_UPD_STATE_INSTALLED_RESTART = 7,
    OW_UPD_STATE_MANUAL_REQUIRED   = 8,
    OW_UPD_STATE_ERROR             = 9,
    OW_UPD_STATE_DISMISSED         = 10,
    OW_UPD_STATE_DISABLED          = 11
} ow_update_ui_state;

typedef struct ow_semver {
    uint32_t major;
    uint32_t minor;
    uint32_t patch;
    int      has_prerelease;
    char     prerelease[64];
} ow_semver;

typedef struct ow_update_release_info {
    char      tag_name[64];
    char      version[64];
    char      release_name[128];
    char      html_url[512];
    char      published_at[48];
    int       prerelease;
    int       draft;
    int       has_asset;
    char      asset_name[128];
    char      asset_url[1024];
    uint64_t  asset_size;
    int       has_checksums;
    char      checksums_url[1024];
    uint64_t  checksums_size;
    int       has_signature;      /* SHA256SUMS.txt.minisig published (docs/releasing.md) */
    char      signature_url[1024];
    uint64_t  signature_size;
    ow_semver semver;
} ow_update_release_info;

typedef struct ow_update_install_result {
    int      status;
    int      installed_in_place;
    int      manual_copy_required;
    int      android_apk_ready;
    char     expected_sha256[OW_SHA256_HEX_SIZE];
    char     actual_sha256[OW_SHA256_HEX_SIZE];
    char     staged_dir[1024];
    char     archive_path[1024];
    char     install_dir[1024];
    char     message[512];
} ow_update_install_result;

typedef struct ow_update_snapshot {
    ow_update_ui_state       state;
    ow_update_channel        channel;
    int                      last_status;
    int                      has_release;
    ow_update_release_info   release;
    ow_update_install_result install_result;
    uint64_t                 progress_done;
    uint64_t                 progress_total;
    char                     status_text[256];
} ow_update_snapshot;

/* Progress callback: return non-zero to cancel active operation. */
typedef int (*ow_update_progress_fn)(ow_update_ui_state phase,
                                     uint64_t done_bytes,
                                     uint64_t total_bytes,
                                     const char *detail,
                                     void *ctx);

typedef struct ow_updater ow_updater;

/* ---------------------------------------------------------------------------
 * Version, Platform & Policy Helpers
 * --------------------------------------------------------------------------- */

const char *ow_updater_current_version(void);
const char *ow_updater_platform_id(void);
const char *ow_updater_user_agent(void);
const char *ow_updater_status_name(int status);
const char *ow_updater_ui_state_name(ow_update_ui_state state);
const char *ow_updater_channel_name(ow_update_channel ch);

/* 1 when this build installs updates: it trusts a release signing key
 * (ow_release_keys.h) and is not the browser build. With no key built in the
 * updater only reports new releases and links their page (docs/releasing.md). */
int ow_updater_can_install(void);
int         ow_updater_parse_channel(const char *s, ow_update_channel *out_ch);

/* Returns 1 if OW_NO_UPDATE_CHECK env var disables automatic update checks. */
int         ow_updater_env_disabled(void);

/* ---------------------------------------------------------------------------
 * SemVer Parser & Comparator (Strict SemVer 2.0.0 + optional leading 'v')
 * --------------------------------------------------------------------------- */

int ow_updater_semver_parse(const char *tag_or_ver, ow_semver *out_ver);
int ow_updater_semver_compare(const ow_semver *a, const ow_semver *b);

/* ---------------------------------------------------------------------------
 * Security Validation Helpers
 * --------------------------------------------------------------------------- */

/* Enforce https:// ONLY, port 443 (implicit or explicit), zero userinfo/backslashes,
 * and exact host match against the GitHub Releases allowlist. */
int ow_updater_validate_url(const char *url);

/* Match a release asset filename against expected naming for `platform_id` and `tag`.
 * Returns 1 if matched, 0 otherwise. */
int ow_updater_match_asset_name(const char *asset_name, const char *tag_name,
                                const char *platform_id);

/* Validate an archive entry path against absolute paths, ".." traversal, backslashes,
 * colons/drive prefixes/ADS, control chars, trailing dots/spaces, and Windows DOS
 * reserved names (CON, NUL, AUX, PRN, COM1..9, LPT1..9). */
int ow_updater_sanitize_archive_path(const char *raw, size_t raw_len,
                                     char *out_rel, size_t out_cap, int *out_is_dir);

/* ---------------------------------------------------------------------------
 * GitHub Releases JSON & SHA256SUMS.txt Parsers
 * --------------------------------------------------------------------------- */

/* Parse GitHub /releases/latest object OR /releases array JSON, matching assets
 * for `platform_id` (NULL => compiled host platform). */
int ow_updater_parse_release_json(const char *json, size_t json_len,
                                  ow_update_channel channel,
                                  const char *platform_id,
                                  ow_update_release_info *out_info);

/* Parse SHA256SUMS.txt (`<64-hex>  <filename>`) and extract expected lowercase
 * SHA-256 hex for `asset_name`. Rejects malformed lines and conflicting duplicates. */
int ow_updater_parse_sha256sums(const char *sums_text, size_t sums_len,
                                const char *asset_name,
                                char out_hex[OW_SHA256_HEX_SIZE]);

/* Compute SHA-256 of a local file and compare constant-time against SHA256SUMS.txt. */
int ow_updater_verify_file_sha256sums(const char *file_path,
                                      const char *sums_text, size_t sums_len,
                                      const char *asset_name,
                                      char out_expected_hex[OW_SHA256_HEX_SIZE],
                                      char out_actual_hex[OW_SHA256_HEX_SIZE]);

/* ---------------------------------------------------------------------------
 * Safe Bounded Archive Extraction (ZIP & Pure-C11 Streaming TAR.GZ)
 * --------------------------------------------------------------------------- */

int ow_updater_extract_targz_file(const char *targz_path, const char *dest_dir,
                                  uint32_t *out_files, uint64_t *out_bytes);

int ow_updater_extract_targz_memory(const uint8_t *data, size_t len,
                                    const char *dest_dir,
                                    uint32_t *out_files, uint64_t *out_bytes);

int ow_updater_extract_zip_file(const char *zip_path, const char *dest_dir,
                                uint32_t *out_files, uint64_t *out_bytes);

/* ---------------------------------------------------------------------------
 * Synchronous Check, Verified Download & Atomic Install API
 * --------------------------------------------------------------------------- */

/* Clean up leftover OpenOutwars `.old` backup binaries in `install_dir`
 * (or running executable directory when `install_dir == NULL`). */
int ow_updater_cleanup_old_backups(const char *install_dir);

/* Check GitHub Releases synchronously.
 * Returns OW_UPDATE_AVAILABLE, OW_UPDATE_UP_TO_DATE, or negative error code. */
int ow_updater_check_sync(ow_update_channel channel,
                          ow_update_release_info *out_info,
                          char *out_err, size_t out_err_cap);

/* Download `info->checksums_url` + `info->asset_url`, verify SHA-256 bit-for-bit,
 * safely extract into a unique private staging dir, and atomically swap binaries
 * (or stage verified files into user cache if install dir is read-only).
 * NEVER call without explicit user confirmation! */
int ow_updater_download_and_install_sync(const ow_update_release_info *info,
                                         ow_update_progress_fn progress_cb,
                                         void *progress_ctx,
                                         ow_update_install_result *out_res);

/* Evaluate a release JSON payload and serialize a compact JSON status summary
 * (used by WASM and Android bridges without exposing raw network logic). */
int ow_updater_evaluate_json_summary(const char *release_json, size_t release_json_len,
                                     ow_update_channel channel,
                                     const char *platform_id,
                                     char *out_buf, size_t out_cap);

/* ---------------------------------------------------------------------------
 * Background Non-Blocking Updater Controller (for Shell UI / ow_game)
 * --------------------------------------------------------------------------- */

int  ow_updater_create(ow_update_channel channel, int auto_check_enabled,
                       ow_updater **out_updater);
void ow_updater_destroy(ow_updater *u);

/* Kick off a non-blocking background update check (no-op if disabled or busy). */
int  ow_updater_start_check(ow_updater *u);

/* Kick off a non-blocking download, verify & install AFTER explicit user consent. */
int  ow_updater_start_install(ow_updater *u);

/* User chose "Later" (dismiss banner for this session). */
void ow_updater_dismiss(ow_updater *u);

/* User chose "Disable Update Checks" (sets state disabled; caller persists config). */
void ow_updater_set_enabled(ow_updater *u, int enabled);
int  ow_updater_is_enabled(const ow_updater *u);

/* Request cancellation of any active background network transfer. */
void ow_updater_request_cancel(ow_updater *u);

/* Thread-safe snapshot of current state, release info, and transfer progress. */
void ow_updater_get_snapshot(const ow_updater *u, ow_update_snapshot *out_snap);

/* ---------------------------------------------------------------------------
 * Compile-Time Test-Only Hooks (NEVER compiled into production binaries!)
 * --------------------------------------------------------------------------- */
#if defined(OW_UPDATER_ENABLE_TEST_HOOKS) && OW_UPDATER_ENABLE_TEST_HOOKS

typedef struct ow_updater_mock_response {
    uint32_t       http_status;
    char           location[1024];
    const uint8_t *body;
    size_t         body_len;
    int            transport_err; /* 0 = OK, else negative ow_update_status */
} ow_updater_mock_response;

typedef int (*ow_updater_mock_transport_fn)(const char *url,
                                            ow_updater_mock_response *out_resp,
                                            void *ctx);

void ow_updater_test_set_transport(ow_updater_mock_transport_fn fn, void *ctx);
void ow_updater_test_set_platform(const char *platform_id);
void ow_updater_test_set_current_version(const char *version);
void ow_updater_test_set_exe_path(const char *exe_path);
void ow_updater_test_set_force_readonly(int force_readonly);
void ow_updater_test_set_fail_swap_index(int fail_after_index);
void ow_updater_test_reset(void);

#endif /* OW_UPDATER_ENABLE_TEST_HOOKS */

#ifdef __cplusplus
}
#endif

#endif /* OW_UPDATER_H */

/* OpenOutwars Android Entrypoint (SDL3 SDL_main + JNI Bridge).
 *
 * Strictly zero bundled retail game assets:
 *  - Auto-loads previously configured game_dir / game_iso from Android filesDir/config.ini.
 *  - Accepts newly picked folder / .iso / .bin / .zip paths from OutwarsActivity SAF pickers
 *    via Java_org_openoutwars_app_OutwarsActivity_nativeOnAssetPathSelected.
 *  - Merges virtual touch overlay controls with native SDL3 Bluetooth/USB gamepad input.
 */

#define _POSIX_C_SOURCE 200809L

#include "platform/ow_input.h"
#include "platform/ow_platform.h"
#include "standalone/ow_game.h"
#include "standalone/ow_shell.h"
#include "standalone/ow_release_sig.h"
#include "standalone/ow_updater.h"
#include "vfs/ow_asset_setup.h"
#include "vfs/ow_vfs.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <android/log.h>
#include <jni.h>
#include <pthread.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OW_LOG_TAG "OpenOutwars"
#define OW_LOGI(...) __android_log_print(ANDROID_LOG_INFO,  OW_LOG_TAG, __VA_ARGS__)
#define OW_LOGW(...) __android_log_print(ANDROID_LOG_WARN,  OW_LOG_TAG, __VA_ARGS__)
#define OW_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, OW_LOG_TAG, __VA_ARGS__)

static pthread_mutex_t g_bridge_lock = PTHREAD_MUTEX_INITIALIZER;
static char            g_pending_asset_path[OW_PHASE3_PATH_CAP];
static int             g_has_pending_asset = 0;
static uint32_t        g_touch_actions = 0u;
static float           g_touch_look_dx = 0.0f;
static float           g_touch_look_dy = 0.0f;
static int32_t         g_pending_visual_mode = -1;

JNIEXPORT void JNICALL
Java_org_openoutwars_app_OutwarsActivity_nativeSetDataDir(JNIEnv *env, jclass cls, jstring dir)
{
    const char *utf;
    (void)cls;
    if (dir == NULL) return;
    utf = (*env)->GetStringUTFChars(env, dir, NULL);
    if (utf == NULL) return;

    setenv("OW_ANDROID_DATA_DIR", utf, 1);
    OW_LOGI("Android internal data dir set: %s", utf);
    (*env)->ReleaseStringUTFChars(env, dir, utf);
}

JNIEXPORT void JNICALL
Java_org_openoutwars_app_OutwarsActivity_nativeOnAssetPathSelected(JNIEnv *env, jclass cls, jstring path)
{
    const char *utf;
    (void)cls;
    if (path == NULL) return;
    utf = (*env)->GetStringUTFChars(env, path, NULL);
    if (utf == NULL) return;

    pthread_mutex_lock(&g_bridge_lock);
    snprintf(g_pending_asset_path, sizeof(g_pending_asset_path), "%s", utf);
    g_has_pending_asset = 1;
    pthread_mutex_unlock(&g_bridge_lock);

    OW_LOGI("SAF asset path queued: %s", utf);
    (*env)->ReleaseStringUTFChars(env, path, utf);
}

JNIEXPORT void JNICALL
Java_org_openoutwars_app_OutwarsActivity_nativeSetTouchInput(JNIEnv *env, jclass cls,
                                                             jint actions_mask,
                                                             jfloat look_dx,
                                                             jfloat look_dy)
{
    (void)env;
    (void)cls;
    pthread_mutex_lock(&g_bridge_lock);
    g_touch_actions = (uint32_t)actions_mask;
    g_touch_look_dx += (float)look_dx;
    g_touch_look_dy += (float)look_dy;
    pthread_mutex_unlock(&g_bridge_lock);
}

JNIEXPORT void JNICALL
Java_org_openoutwars_app_OutwarsActivity_nativeSelectVisualMode(JNIEnv *env, jclass cls, jint mode)
{
    (void)env;
    (void)cls;
    pthread_mutex_lock(&g_bridge_lock);
    g_pending_visual_mode = (int32_t)mode;
    pthread_mutex_unlock(&g_bridge_lock);
}

JNIEXPORT jstring JNICALL
Java_org_openoutwars_app_OutwarsActivity_nativeUpdaterGetVersion(JNIEnv *env, jclass cls)
{
    (void)cls;
    return (*env)->NewStringUTF(env, ow_updater_current_version());
}

JNIEXPORT jstring JNICALL
Java_org_openoutwars_app_OutwarsActivity_nativeUpdaterEvaluateReleaseJson(JNIEnv *env, jclass cls,
                                                                          jstring release_json,
                                                                          jboolean prerelease)
{
    const char *utf;
    char out_buf[4096];
    ow_update_channel ch = prerelease ? OW_UPDATE_CHANNEL_PRERELEASE : OW_UPDATE_CHANNEL_STABLE;
    (void)cls;
    if (release_json == NULL) {
        return (*env)->NewStringUTF(env, "{\"ok\":false,\"available\":false,\"error\":\"invalid_argument\"}");
    }
    utf = (*env)->GetStringUTFChars(env, release_json, NULL);
    if (utf == NULL) {
        return (*env)->NewStringUTF(env, "{\"ok\":false,\"available\":false,\"error\":\"io_error\"}");
    }
    if (ow_updater_evaluate_json_summary(utf, strlen(utf), ch, ow_updater_platform_id(),
                                         out_buf, sizeof(out_buf)) < 0) {
        snprintf(out_buf, sizeof(out_buf),
                 "{\"ok\":false,\"available\":false,\"error\":\"parse_error\"}");
    }
    (*env)->ReleaseStringUTFChars(env, release_json, utf);
    return (*env)->NewStringUTF(env, out_buf);
}

/* Check that SHA256SUMS.txt is signed by a release key built into this client,
 * then that the staged APK matches its line in it. Returns "" when both hold,
 * otherwise a one-sentence reason. */
JNIEXPORT jstring JNICALL
Java_org_openoutwars_app_OutwarsActivity_nativeUpdaterVerifyApkSignedSums(JNIEnv *env, jclass cls,
                                                                          jstring apk_path,
                                                                          jbyteArray sums,
                                                                          jbyteArray sig,
                                                                          jstring asset_name)
{
    const char *p_utf = NULL;
    const char *a_utf = NULL;
    jbyte *sums_b = NULL;
    jbyte *sig_b = NULL;
    jsize sums_len = 0;
    jsize sig_len = 0;
    char exp_hex[OW_SHA256_HEX_SIZE];
    char act_hex[OW_SHA256_HEX_SIZE];
    char result[320];
    int rc;
    (void)cls;

    result[0] = '\0';
    if (apk_path == NULL || sums == NULL || sig == NULL || asset_name == NULL) {
        return (*env)->NewStringUTF(env, "Missing update files.");
    }
    p_utf    = (*env)->GetStringUTFChars(env, apk_path, NULL);
    a_utf    = (*env)->GetStringUTFChars(env, asset_name, NULL);
    sums_len = (*env)->GetArrayLength(env, sums);
    sig_len  = (*env)->GetArrayLength(env, sig);
    sums_b   = (*env)->GetByteArrayElements(env, sums, NULL);
    sig_b    = (*env)->GetByteArrayElements(env, sig, NULL);

    if (p_utf == NULL || a_utf == NULL || sums_b == NULL || sig_b == NULL ||
        sums_len <= 0 || sig_len <= 0) {
        snprintf(result, sizeof(result), "Could not read the downloaded update files.");
    } else {
        char err[256];
        rc = ow_release_verify_signed_file((const uint8_t *)sums_b, (size_t)sums_len,
                                           (const char *)sig_b, (size_t)sig_len,
                                           err, sizeof(err));
        if (rc != OW_SIG_OK) {
            OW_LOGE("Release signature check FAILED (%s): %s", ow_sig_status_name(rc), err);
            snprintf(result, sizeof(result), "Signature check failed: %s", err);
        } else {
            rc = ow_updater_verify_file_sha256sums(p_utf, (const char *)sums_b, (size_t)sums_len,
                                                   a_utf, exp_hex, act_hex);
            if (rc == OW_UPDATE_OK) {
                OW_LOGI("Verified Android APK %s (signature OK, SHA-256 %.16s...)", a_utf, act_hex);
            } else {
                OW_LOGE("Android APK SHA-256 check FAILED for %s (%s)", a_utf,
                        ow_updater_status_name(rc));
                snprintf(result, sizeof(result), "SHA-256 check failed for %s.", a_utf);
            }
        }
    }

    if (sums_b != NULL) (*env)->ReleaseByteArrayElements(env, sums, sums_b, JNI_ABORT);
    if (sig_b != NULL)  (*env)->ReleaseByteArrayElements(env, sig, sig_b, JNI_ABORT);
    if (p_utf != NULL)  (*env)->ReleaseStringUTFChars(env, apk_path, p_utf);
    if (a_utf != NULL)  (*env)->ReleaseStringUTFChars(env, asset_name, a_utf);
    return (*env)->NewStringUTF(env, result);
}

static int ci_ends_with_mis(const char *s)
{
    size_t n;
    if (s == NULL) return 0;
    n = strlen(s);
    if (n < 4u) return 0;
    return (tolower((unsigned char)s[n - 4u]) == '.' &&
            tolower((unsigned char)s[n - 3u]) == 'm' &&
            tolower((unsigned char)s[n - 2u]) == 'i' &&
            tolower((unsigned char)s[n - 1u]) == 's') ? 1 : 0;
}

typedef struct first_mis_search {
    char found_rel[OW_PHASE3_PATH_CAP];
} first_mis_search;

static int find_first_mis_cb(const ow_vfs_entry_view *entry, void *ctx)
{
    first_mis_search *s = (first_mis_search *)ctx;
    if (ci_ends_with_mis(entry->key_lower)) {
        snprintf(s->found_rel, sizeof(s->found_rel), "%s",
                 entry->rel_orig ? entry->rel_orig : entry->key_lower);
        return 1;
    }
    return 0;
}

static void load_default_mission(ow_game *game)
{
    const ow_vfs *vfs;
    if (game == NULL || (vfs = ow_game_vfs(game)) == NULL) return;
    if (ow_game_load_mission(game, "Mik01", NULL, 42u) == 0) {
        OW_LOGI("Loaded mission Mik01");
        return;
    }
    {
        first_mis_search search;
        memset(&search, 0, sizeof(search));
        (void)ow_vfs_list_dir(vfs, NULL, find_first_mis_cb, &search);
        if (search.found_rel[0] != '\0') {
            if (ow_game_load_mission(game, search.found_rel, NULL, 42u) == 0) {
                OW_LOGI("Loaded fallback mission %s", search.found_rel);
            }
        }
    }
}

static void apply_selected_asset_path(ow_game *game, const char *path)
{
    ow_asset_source_kind kind;
    ow_asset_config acfg;

    if (game == NULL || path == NULL || path[0] == '\0') return;
    ow_asset_config_defaults(&acfg);
    (void)ow_asset_config_load(&acfg);

    kind = ow_asset_detect_source(path);
    if (kind == OW_ASSET_SRC_ISO) {
        if (ow_game_mount_iso(game, path, NULL) == 0) {
            snprintf(acfg.game_iso, sizeof(acfg.game_iso), "%s", path);
            acfg.game_dir[0] = '\0';
            (void)ow_asset_config_save(&acfg);
            OW_LOGI("Mounted retail ISO directly: %s", path);
            load_default_mission(game);
        } else {
            OW_LOGE("Failed to mount ISO: %s", path);
        }
    } else if (kind == OW_ASSET_SRC_ZIP) {
        ow_asset_import_result imp;
        char dest[OW_PHASE3_PATH_CAP];
        memset(&imp, 0, sizeof(imp));
        if (ow_asset_default_data_dir(dest, sizeof(dest)) == OW_ASSET_OK &&
            ow_asset_import(path, dest, NULL, NULL, &imp) == OW_ASSET_OK) {
            if (ow_game_mount_dir(game, imp.dest_dir, NULL) == 0) {
                snprintf(acfg.game_dir, sizeof(acfg.game_dir), "%s", imp.dest_dir);
                acfg.game_iso[0] = '\0';
                (void)ow_asset_config_save(&acfg);
                OW_LOGI("Imported ZIP (%u files) into %s", (unsigned)imp.files_imported, imp.dest_dir);
                load_default_mission(game);
            }
        } else {
            OW_LOGE("ZIP import failed: %s", imp.message);
        }
    } else if (kind == OW_ASSET_SRC_FOLDER) {
        ow_asset_validation val;
        const char *mount_path = path;
        char app_sub[OW_PHASE3_PATH_CAP];
        memset(&val, 0, sizeof(val));
        if (ow_asset_validate_dir(path, &val) != OW_ASSET_OK || !val.valid) {
            int n = snprintf(app_sub, sizeof(app_sub), "%s/app", path);
            if (n > 0 && (size_t)n < sizeof(app_sub) &&
                ow_asset_validate_dir(app_sub, &val) == OW_ASSET_OK && val.valid) {
                mount_path = app_sub;
            }
        }
        if (ow_game_mount_dir(game, mount_path, NULL) == 0) {
            snprintf(acfg.game_dir, sizeof(acfg.game_dir), "%s", mount_path);
            acfg.game_iso[0] = '\0';
            (void)ow_asset_config_save(&acfg);
            OW_LOGI("Mounted retail folder: %s", mount_path);
            load_default_mission(game);
        } else {
            OW_LOGE("Failed to mount folder: %s", mount_path);
        }
    } else {
        OW_LOGW("Unsupported asset source selected: %s", path);
    }
}

int main(int argc, char *argv[])
{
    ow_asset_config acfg;
    ow_game_config gcfg;
    ow_game *game = NULL;
    ow_input_ctx *android_input = NULL;
    uint8_t prev_dik[256];
    char auto_dir[OW_PHASE3_PATH_CAP];
    (void)argc;
    (void)argv;

    memset(prev_dik, 0, sizeof(prev_dik));
    OW_LOGI("OpenOutwars Android starting (SDL3 + OpenGL ES 3.0)");

    /* Ensure OW_ANDROID_DATA_DIR is set even if nativeSetDataDir wasn't called yet. */
    {
        const char *internal = SDL_GetAndroidInternalStoragePath();
        if (internal != NULL && internal[0] != '\0') {
            setenv("OW_ANDROID_DATA_DIR", internal, 0);
        }
    }

    ow_asset_config_defaults(&acfg);
    (void)ow_asset_config_load(&acfg);

    ow_game_config_defaults(&gcfg);
    gcfg.renderer_name = "gl3";
    gcfg.visual_mode   = acfg.visual_mode;
    gcfg.headless      = 0;
    gcfg.offscreen     = 0;
    gcfg.enable_audio  = 1;
    /* Keep ow_game's internal input disabled so we can merge SDL3 gamepad/keyboard
     * with the virtual TouchOverlayView cleanly without ow_game_step clobbering it. */
    gcfg.enable_input  = 0;
    gcfg.enable_shell  = 1;
    gcfg.net_backend   = "none";
    gcfg.net_callsign  = acfg.callsign[0] ? acfg.callsign : "Pilot";

    auto_dir[0] = '\0';
    if (acfg.game_iso[0] != '\0' && ow_asset_detect_source(acfg.game_iso) == OW_ASSET_SRC_ISO) {
        gcfg.game_iso = acfg.game_iso;
    } else if (acfg.game_dir[0] != '\0') {
        ow_asset_validation val;
        if (ow_asset_validate_dir(acfg.game_dir, &val) == OW_ASSET_OK && val.valid) {
            gcfg.game_dir = acfg.game_dir;
        }
    }
    if (gcfg.game_dir == NULL && gcfg.game_iso == NULL) {
        ow_asset_validation val;
        if (ow_asset_autodetect(auto_dir, sizeof(auto_dir), &val) == OW_ASSET_OK && auto_dir[0] != '\0') {
            gcfg.game_dir = auto_dir;
        }
    }

    if (ow_game_create(&gcfg, &game) != 0) {
        OW_LOGE("ow_game_create failed");
        return 1;
    }
    (void)ow_input_create(&android_input, 1);

    if (ow_game_vfs(game) != NULL) {
        load_default_mission(game);
    } else {
        OW_LOGI("No local Outwars assets found yet — waiting for user Folder / ISO / ZIP selection.");
    }

    while (!ow_game_should_quit(game)) {
        char pending_path[OW_PHASE3_PATH_CAP];
        int has_pending = 0;
        int32_t new_vmode = -1;
        ow_sim_input merged;
        uint32_t touch_acts;
        float touch_dx;
        float touch_dy;

        memset(&merged, 0, sizeof(merged));
        pending_path[0] = '\0';

        pthread_mutex_lock(&g_bridge_lock);
        if (g_has_pending_asset) {
            snprintf(pending_path, sizeof(pending_path), "%s", g_pending_asset_path);
            g_has_pending_asset = 0;
            has_pending = 1;
        }
        if (g_pending_visual_mode >= 0) {
            new_vmode = g_pending_visual_mode;
            g_pending_visual_mode = -1;
        }
        touch_acts        = g_touch_actions;
        touch_dx          = g_touch_look_dx;
        touch_dy          = g_touch_look_dy;
        g_touch_look_dx   = 0.0f;
        g_touch_look_dy   = 0.0f;
        pthread_mutex_unlock(&g_bridge_lock);

        if (has_pending) {
            apply_selected_asset_path(game, pending_path);
        }
        if (new_vmode >= 0) {
            int32_t w = (new_vmode == OW_VMODE_ENHANCED) ? 1280 : 640;
            int32_t h = (new_vmode == OW_VMODE_ENHANCED) ? 720  : 480;
            (void)ow_game_set_visual_mode(game, new_vmode, w, h);
        }

        /* Pump SDL3 events & merge Bluetooth/USB gamepad + keyboard with TouchOverlayView. */
        if (android_input != NULL) {
            ow_p3_pointer_state ptr;
            ow_p3_gamepad_state pad;
            ow_shell *sh = ow_game_shell(game);
            int shell_active = (sh != NULL && ow_shell_is_active(sh));

            if (!ow_input_pump_events(android_input)) {
                ow_game_request_quit(game);
                break;
            }
            ow_input_read_dik_state(android_input, merged.dik_keys);
            merged.has_dik = 1;
            if ((merged.dik_keys[OW_DIK_ESCAPE] & 0x80u) != 0u &&
                (prev_dik[OW_DIK_ESCAPE] & 0x80u) == 0u) {
                if (shell_active) {
                    ow_shell_event sev;
                    memset(&sev, 0, sizeof(sev));
                    sev.type     = OW_SHELL_EVT_KEY_DOWN;
                    sev.dik_code = OW_DIK_ESCAPE;
                    (void)ow_shell_handle_event(sh, game, &sev);
                } else {
                    ow_game_request_quit(game);
                }
            }
            if (shell_active) {
                uint32_t k;
                for (k = 1u; k < 256u; k++) {
                    if (k == OW_DIK_ESCAPE) continue;
                    if ((merged.dik_keys[k] & 0x80u) != 0u && (prev_dik[k] & 0x80u) == 0u) {
                        ow_shell_event sev;
                        memset(&sev, 0, sizeof(sev));
                        sev.type     = OW_SHELL_EVT_KEY_DOWN;
                        sev.dik_code = (uint8_t)k;
                        (void)ow_shell_handle_event(sh, game, &sev);
                    }
                }
            }
            memcpy(prev_dik, merged.dik_keys, sizeof(prev_dik));

            ow_input_read_pointer(android_input, &ptr);
            merged.mouse_dx = (float)ptr.rel_x;
            merged.mouse_dy = (float)ptr.rel_y;
            if (ptr.buttons & 1u) merged.actions |= OW_SIM_ACT_FIRE_PRIMARY;
            if (ptr.buttons & 2u) merged.actions |= OW_SIM_ACT_FIRE_SECONDARY;

            ow_input_read_gamepad(android_input, &pad);
            if (pad.half_axes[1] > 200u) merged.actions |= OW_SIM_ACT_FORWARD;
            if (pad.half_axes[0] > 200u) merged.actions |= OW_SIM_ACT_BACK;
            if (pad.half_axes[3] > 200u) merged.actions |= OW_SIM_ACT_STRAFE_RIGHT;
            if (pad.half_axes[2] > 200u) merged.actions |= OW_SIM_ACT_STRAFE_LEFT;
            if (pad.buttons & 1u)        merged.actions |= OW_SIM_ACT_JUMP;
            if (pad.buttons & 2u)        merged.actions |= OW_SIM_ACT_FIRE_PRIMARY;
            if (pad.buttons & 4u)        merged.actions |= OW_SIM_ACT_FIRE_SECONDARY;
            if (pad.buttons & 8u)        merged.actions |= OW_SIM_ACT_GLIDER;
        }

        merged.actions  |= touch_acts;
        merged.mouse_dx += touch_dx;
        merged.mouse_dy += touch_dy;

        /* Always push merged state every frame so touch/button releases clear promptly. */
        ow_game_set_input(game, &merged);

        (void)ow_game_step(game, OW_SIM_DEFAULT_DT_MS);
        ow_time_sleep_ns(16000000ULL);
    }

    if (android_input != NULL) {
        ow_input_destroy(android_input);
    }
    ow_game_destroy(game);
    OW_LOGI("OpenOutwars Android exiting cleanly");
    return 0;
}

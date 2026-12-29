#if !defined(_WIN32)
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif
#endif

#include "standalone/ow_frame_timer.h"
#include "standalone/ow_game.h"
#include "standalone/ow_game_net.h"
#include "standalone/ow_mcp_server.h"
#include "standalone/ow_replay.h"
#include "standalone/ow_trace_replay.h"
#include "standalone/ow_updater.h"
#include "vfs/ow_asset_setup.h"

#include <ctype.h>
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <io.h>
#  define ow_stdin_isatty() _isatty(_fileno(stdin))
#else
#  include <time.h>
#  include <unistd.h>
#  define ow_stdin_isatty() isatty(fileno(stdin))
#endif

#ifndef OW_MAIN_PI_F
#define OW_MAIN_PI_F 3.14159265358979323846f
#endif

static int cli_ci_eq(const char *a, const char *b)
{
    if (a == NULL || b == NULL) return 0;
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static void wait_ms(uint32_t ms)
{
#if defined(_WIN32)
    Sleep(ms);
#else
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)(ms % 1000u) * 1000000L;
    (void)nanosleep(&ts, NULL);
#endif
}

static int parse_mp_mode_str(const char *s, int32_t *out_mode)
{
    if (s == NULL || out_mode == NULL) return -1;
    if (cli_ci_eq(s, "0") || cli_ci_eq(s, "ffa"))      { *out_mode = OW_MP_MODE_FFA; return 0; }
    if (cli_ci_eq(s, "1") || cli_ci_eq(s, "assassin")) { *out_mode = OW_MP_MODE_ASSASSIN; return 0; }
    if (cli_ci_eq(s, "2") || cli_ci_eq(s, "smear"))    { *out_mode = OW_MP_MODE_SMEAR_CYBORG; return 0; }
    if (cli_ci_eq(s, "3") || cli_ci_eq(s, "team"))     { *out_mode = OW_MP_MODE_TEAM_WAR; return 0; }
    if (cli_ci_eq(s, "4") || cli_ci_eq(s, "ctf"))      { *out_mode = OW_MP_MODE_CTF; return 0; }
    if (cli_ci_eq(s, "5") || cli_ci_eq(s, "rugby"))    { *out_mode = OW_MP_MODE_RUGBY; return 0; }
    return -1;
}

static int parse_suit_str(const char *s, int32_t *out_suit)
{
    if (s == NULL || out_suit == NULL) return -1;
    if (cli_ci_eq(s, "0") || cli_ci_eq(s, "infantry"))  { *out_suit = 0; return 0; }
    if (cli_ci_eq(s, "1") || cli_ci_eq(s, "scout"))     { *out_suit = 1; return 0; }
    if (cli_ci_eq(s, "2") || cli_ci_eq(s, "combat"))    { *out_suit = 2; return 0; }
    if (cli_ci_eq(s, "3") || cli_ci_eq(s, "assault"))   { *out_suit = 3; return 0; }
    if (cli_ci_eq(s, "4") || cli_ci_eq(s, "dreadnaut")) { *out_suit = 4; return 0; }
    return -1;
}

static void print_usage(FILE *fp)
{
    fprintf(fp,
        "OpenOutwars 64-bit Standalone Engine\n"
        "Usage: openoutwars [options]\n"
        "  --game-dir <dir>         Read-only Outwars game directory\n"
        "  --game-iso <iso|bin>     Read-only retail CD ISO 9660 / Joliet image\n"
        "  --import-assets <src>    Import retail assets from folder/ISO/ZIP/GOG setup.exe\n"
        "  --overlay-dir <dir>      Optional writable overlay directory\n"
        "  --mission <name>         Mission stem (e.g. Mik01, Rag01, Anub03, mikhal1m)\n"
        "  --mission-file <path>    Optional external/fan-made .mis file\n"
        "  --shell                  Launch into front-end Shell UI / First-Run Asset Setup\n"
        "  --suit <0..4|name>       Override marine suit (infantry|scout|combat|assault|dreadnaut)\n"
        "  --mp-mode <0..5|name>    Override MP mode (ffa|assassin|smear|team|ctf|rugby)\n"
        "  --host                   Open a waiting room for a network game (--mission, --mp-mode)\n"
        "  --join <url>             Go into somebody else's (his address, or the lobby's for his game)\n"
        "  --lobby <url>            The lobby that shows the game, and through which they meet\n"
        "  --callsign <name>        What the others call you (default: as in the menus)\n"
        "  --password <pw>          For the waiting room\n"
        "  --launch <n>             Be ready at once, and as the host launch with n players\n"
        "  --missions-dir <dir>     Where missions from others go, and yours are that others can get\n"
        "  --renderer <name>        gl3 | sdl3gpu | none (default: gl3)\n"
        "  --visual-mode <mode>     classic_sw | classic_d3d | enhanced (default: classic_d3d)\n"
        "  --detail <0..2|name>     Detail level: low(0) | medium(1) | high(2) (default: high)\n"
        "  --no-fog                 Disable distance fog regardless of .MIS fog_on\n"
        "  --camera <ex,ey,ez,tx,ty,tz>  Override world-space camera eye and look target\n"
        "  --camera-yaw-pitch <ex,ey,ez,yaw,pitch>  Override world-space camera pose (deg)\n"
        "  --no-hud                 Hide 2D HUD overlay for clean 3D captures\n"
        "  --hud <style>            auto | classic | enhanced (default: auto; classic modes use original HUD)\n"
        "  --width <W> --height <H> Override internal render resolution\n"
        "  --headless               Run headless deterministic mode (no window/audio)\n"
        "  --seed <N>               Deterministic PRNG seed (default: 1)\n"
        "  --frames <F>             Number of fixed-timestep frames to step (headless), or of a trace to replay\n"
        "  --dt-ms <M>              Fixed timestep in ms (default: 33)\n"
        "  --replay <inputs.csv>    Execute deterministic CSV replay script\n"
        "  --replay-trace <f.owtr>  Replay OWTR trace and report first divergence tick\n"
        "  --trace-pos-tol <N>      Position tolerance for --replay-trace (default: 0)\n"
        "  --trace-angle-tol <N>    4096-step angle tolerance for --replay-trace (default: 0)\n"
        "  --trace-stat-tol <N>     HP/armour/fuel tolerance for --replay-trace (default: 0)\n"
        "  --trace-unit-tol <N>     Unit position tolerance for --replay-trace (default: 0)\n"
        "  --trace-no-vel           Ignore velocity field during --replay-trace diff\n"
        "  --trace-json             Emit structured JSON diff report for --replay-trace\n"
        "  --trace-strict           Exit code 3 if --replay-trace finds any gameplay divergence\n"
        "  --trace-continuous       Use only the first tick's RNG seed and check every next start\n"
        "  --trace-dump <f.owtr>    With --replay-trace, write the standalone's own frames as OWTR v1\n"
        "  --capture-png <out.png>  Capture final frame offscreen to PNG + print SHA-256 (also after a replay)\n"
        "  --net <backend>          How the machines of a network game meet: webrtc (default) | loopback\n"
        "  --tex-pack <dir>         HD texture pack directory (<sha256>.png)\n"
        "  --sfx-pack <dir>         HD sound pack directory (<sha256>.wav)\n"
        "  --limit-mix              Protect overlapping sounds from clipping (+3.1 ms)\n"
        "  --music-dir <dir>        OGG Vorbis TrackNN.ogg directory\n"
        "  --input-config <ini>     Runtime key/gamepad rebinding .ini\n"
        "  --json-control           Enter JSON-RPC / JSON control loop on stdin/stdout\n"
        "  --print-state            Print final JSON simulation snapshot to stdout\n"
        "  --print-render-stats     Print per-frame LOD/zone/fog/clip telemetry JSON\n");
    /* A second call: one string literal may not pass 4095 characters (C99 5.2.4.1). */
    fprintf(fp,
        "  --check-update           Check GitHub Releases for a newer OpenOutwars release\n"
        "  --install-update         Download, verify SHA256SUMS.txt, and install update (prompts [y/N])\n"
        "  --yes, -y                Confirm --install-update without interactive prompt\n"
        "  --no-update-check        Disable startup update check for this session\n"
        "  --offline                Run offline (disables update checks and defaults --net none)\n"
        "  --update-channel <ch>    Release channel: stable | prerelease (default: stable)\n"
        "  --version, -V            Print client version and platform, then exit\n"
        "  --help                   Show this help text\n");
}

static int cli_update_progress_cb(ow_update_ui_state phase, uint64_t done_bytes,
                                  uint64_t total_bytes, const char *detail, void *ctx)
{
    static uint64_t s_last_pct = 101u;
    (void)ctx;
    if (detail != NULL && detail[0] != '\0') {
        printf("  [%s] %s\n", ow_updater_ui_state_name(phase), detail);
        fflush(stdout);
        s_last_pct = 101u;
        return 0;
    }
    if (phase == OW_UPD_STATE_DOWNLOADING && total_bytes > 0u) {
        uint64_t pct = (done_bytes * 100ULL) / total_bytes;
        if (pct > 100u) pct = 100u;
        if (s_last_pct > 100u || pct == 100u || pct >= s_last_pct + 10u) {
            printf("  [downloading] %" PRIu64 "%% (%" PRIu64 " / %" PRIu64 " KB)\n",
                   pct,
                   (uint64_t)(done_bytes / UINT64_C(1024)),
                   (uint64_t)(total_bytes / UINT64_C(1024)));
            fflush(stdout);
            s_last_pct = pct;
        }
    }
    return 0;
}

static int cli_run_update_command(int do_install, int auto_yes, ow_update_channel channel)
{
    ow_update_release_info info;
    char err[256];
    int rc;

    memset(&info, 0, sizeof(info));
    err[0] = '\0';

    rc = ow_updater_check_sync(channel, &info, err, sizeof(err));
    if (rc < 0) {
        fprintf(stderr, "openoutwars: update check failed (%s): %s\n",
                ow_updater_status_name(rc), err[0] ? err : "unknown error");
        return 1;
    }

    printf("OpenOutwars %s (%s, channel=%s)\n",
           ow_updater_current_version(),
           ow_updater_platform_id(),
           ow_updater_channel_name(channel));
    if (info.tag_name[0] == '\0') {
        printf("Latest release: (none published on the %s channel)\n",
               ow_updater_channel_name(channel));
        printf("Status:         up to date.\n");
        return 0;
    }
    printf("Latest release: %s%s\n",
           info.tag_name, info.prerelease ? " [prerelease]" : "");
    if (info.html_url[0] != '\0') {
        printf("Release URL:    %s\n", info.html_url);
    }
    if (info.has_asset) {
        printf("Platform asset: %s (%" PRIu64 " bytes)\n", info.asset_name, info.asset_size);
    } else {
        printf("Platform asset: (none published for %s)\n", ow_updater_platform_id());
    }
    printf("SHA256SUMS.txt: %s\n", info.has_checksums ? "present (required)" : "MISSING");
    printf("Signature:      %s\n", info.has_signature
           ? "SHA256SUMS.txt.minisig present (required)"
           : "MISSING (this release cannot be installed by the updater)");

    if (rc == OW_UPDATE_UP_TO_DATE) {
        printf("Status:         up to date.\n");
        return 0;
    }

    printf("Status:         update available (%s -> %s).\n",
           ow_updater_current_version(), info.tag_name);

    if (!ow_updater_can_install()) {
        /* No release signing key in this build: report only (docs/releasing.md). */
        printf("This build does not install updates; download %s from\n  %s\n",
               info.tag_name, info.html_url[0] != '\0' ? info.html_url
                                                       : "https://github.com/CodaLilitari/OpenOutwars/releases");
        return do_install ? 1 : 0;
    }

    if (!do_install) {
        printf("Run `openoutwars --install-update` to download, check the signature and SHA-256, and install.\n");
        return 0;
    }

    if (!info.has_asset) {
        fprintf(stderr, "openoutwars: no release archive matches platform '%s'.\n",
                ow_updater_platform_id());
        return 1;
    }
    if (!info.has_checksums) {
        fprintf(stderr, "openoutwars: refusing to install %s because SHA256SUMS.txt is missing.\n",
                info.tag_name);
        return 1;
    }
    if (!info.has_signature) {
        fprintf(stderr, "openoutwars: refusing to install %s because it is not signed "
                        "(no SHA256SUMS.txt.minisig).\n", info.tag_name);
        return 1;
    }

    if (!auto_yes) {
        char ans[32];
        size_t alen;
        if (!ow_stdin_isatty()) {
            fprintf(stderr,
                    "openoutwars: refusing non-interactive --install-update without --yes.\n");
            return 2;
        }
        printf("Download, check the signature and SHA-256, and install OpenOutwars %s? [y/N]: ",
               info.tag_name);
        fflush(stdout);
        if (fgets(ans, (int)sizeof(ans), stdin) == NULL) {
            printf("Update cancelled.\n");
            return 0;
        }
        alen = strlen(ans);
        while (alen > 0u && (ans[alen - 1u] == '\n' || ans[alen - 1u] == '\r' ||
                             ans[alen - 1u] == ' ' || ans[alen - 1u] == '\t')) {
            ans[--alen] = '\0';
        }
        if (!cli_ci_eq(ans, "y") && !cli_ci_eq(ans, "yes")) {
            printf("Update cancelled.\n");
            return 0;
        }
    }

    {
        ow_update_install_result res;
        int irc = ow_updater_download_and_install_sync(&info, cli_update_progress_cb, NULL, &res);
        if (res.expected_sha256[0] != '\0') {
            printf("Expected SHA-256: %s\n", res.expected_sha256);
        }
        if (res.actual_sha256[0] != '\0') {
            printf("Computed SHA-256: %s\n", res.actual_sha256);
        }
        if (irc == OW_UPDATE_OK) {
            printf("SUCCESS: %s\n", res.message);
            return 0;
        }
        if (irc == OW_UPDATE_ERR_READONLY_DIR && res.manual_copy_required) {
            printf("STAGED (read-only install dir): %s\n", res.message);
            printf("  Verified archive:  %s\n", res.archive_path);
            printf("  Extracted payload: %s\n", res.staged_dir);
            return 0;
        }
        fprintf(stderr, "openoutwars: update install failed (%s): %s\n",
                ow_updater_status_name(irc), res.message);
        return 1;
    }
}

int main(int argc, char **argv)
{
    ow_game_config cfg;
    const char *mission_name  = "Mik01";
    const char *mission_file  = NULL;
    const char *replay_path   = NULL;
    const char *trace_path    = NULL;
    const char *capture_png   = NULL;
    const char *import_src    = NULL;
    char        auto_dir[OW_PHASE3_PATH_CAP];
    int         mission_explicit = 0;
    uint32_t seed            = 1u;
    uint64_t frames          = 0u;
    uint32_t dt_ms           = OW_SIM_DEFAULT_DT_MS;
    int json_control         = 0;
    int print_state          = 0;
    int print_render_stats   = 0;
    int renderer_explicit    = 0;
    int detail_explicit      = 0;
    int has_cam_override     = 0;
    float cam_eye[3]         = { 0.0f, 0.0f, 0.0f };
    float cam_target[3]      = { 0.0f, 100.0f, 0.0f };
    int trace_json           = 0;
    int trace_strict         = 0;
    ow_trace_diff_opts trace_opts;
    ow_trace_file      trace_file;
    int                trace_loaded = 0;
    int check_update         = 0;
    int install_update       = 0;
    int update_yes           = 0;
    int no_update_check      = 0;
    int channel_explicit     = 0;
    int callsign_explicit    = 0;
    static char callsign[64], lobby_url[256];
    ow_update_channel update_channel = OW_UPDATE_CHANNEL_STABLE;
    int i;
    ow_game *game = NULL;

    auto_dir[0] = '\0';
    ow_game_config_defaults(&cfg);
    ow_trace_diff_opts_defaults(&trace_opts);
    memset(&trace_file, 0, sizeof(trace_file));

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            print_usage(stdout);
            return 0;
        } else if (strcmp(a, "--version") == 0 || strcmp(a, "-V") == 0) {
            printf("OpenOutwars %s (%s)\n", ow_updater_current_version(), ow_updater_platform_id());
            return 0;
        } else if (strcmp(a, "--check-update") == 0) {
            check_update = 1;
        } else if (strcmp(a, "--install-update") == 0) {
            install_update = 1;
        } else if (strcmp(a, "--yes") == 0 || strcmp(a, "-y") == 0) {
            update_yes = 1;
        } else if (strcmp(a, "--no-update-check") == 0) {
            no_update_check = 1;
        } else if (strcmp(a, "--offline") == 0) {
            cfg.offline = 1;
            cfg.net_backend = "none";
            no_update_check = 1;
        } else if (strcmp(a, "--update-channel") == 0 && i + 1 < argc) {
            if (ow_updater_parse_channel(argv[++i], &update_channel) != OW_UPDATE_OK) {
                fprintf(stderr, "openoutwars: unknown update channel '%s' (use stable|prerelease)\n", argv[i]);
                return 2;
            }
            channel_explicit = 1;
        } else if (strcmp(a, "--game-dir") == 0 && i + 1 < argc) {
            cfg.game_dir = argv[++i];
        } else if (strcmp(a, "--game-iso") == 0 && i + 1 < argc) {
            cfg.game_iso = argv[++i];
        } else if (strcmp(a, "--import-assets") == 0 && i + 1 < argc) {
            import_src = argv[++i];
        } else if (strcmp(a, "--overlay-dir") == 0 && i + 1 < argc) {
            cfg.overlay_dir = argv[++i];
        } else if (strcmp(a, "--mission") == 0 && i + 1 < argc) {
            mission_name = argv[++i];
            mission_explicit = 1;
        } else if (strcmp(a, "--mission-file") == 0 && i + 1 < argc) {
            mission_file = argv[++i];
            mission_explicit = 1;
        } else if (strcmp(a, "--shell") == 0) {
            cfg.enable_shell = 1;
        } else if (strcmp(a, "--suit") == 0 && i + 1 < argc) {
            if (parse_suit_str(argv[++i], &cfg.suit_class) != 0) {
                fprintf(stderr, "openoutwars: unknown suit '%s'\n", argv[i]);
                return 2;
            }
        } else if (strcmp(a, "--mp-mode") == 0 && i + 1 < argc) {
            if (parse_mp_mode_str(argv[++i], &cfg.mp_mode) != 0) {
                fprintf(stderr, "openoutwars: unknown mp-mode '%s'\n", argv[i]);
                return 2;
            }
        } else if (strcmp(a, "--host") == 0) {
            cfg.mp_host = 1;
        } else if (strcmp(a, "--join") == 0 && i + 1 < argc) {
            cfg.mp_join_url = argv[++i];
        } else if (strcmp(a, "--lobby") == 0 && i + 1 < argc) {
            cfg.mp_lobby_url = argv[++i];
        } else if (strcmp(a, "--callsign") == 0 && i + 1 < argc) {
            cfg.net_callsign = argv[++i];
            callsign_explicit = 1;
        } else if (strcmp(a, "--password") == 0 && i + 1 < argc) {
            cfg.mp_password = argv[++i];
        } else if (strcmp(a, "--launch") == 0 && i + 1 < argc) {
            cfg.mp_launch = atoi(argv[++i]);
        } else if (strcmp(a, "--missions-dir") == 0 && i + 1 < argc) {
            cfg.mp_missions_dir = argv[++i];
        } else if (strcmp(a, "--renderer") == 0 && i + 1 < argc) {
            cfg.renderer_name = argv[++i];
            renderer_explicit = 1;
        } else if (strcmp(a, "--visual-mode") == 0 && i + 1 < argc) {
            if (ow_parse_visual_mode_str(argv[++i], &cfg.visual_mode) != 0) {
                fprintf(stderr, "openoutwars: unknown visual mode '%s'\n", argv[i]);
                return 2;
            }
        } else if (strcmp(a, "--detail") == 0 && i + 1 < argc) {
            if (ow_parse_detail_level_str(argv[++i], &cfg.detail_level) != 0) {
                fprintf(stderr, "openoutwars: unknown detail level '%s'\n", argv[i]);
                return 2;
            }
            detail_explicit = 1;
        } else if (strcmp(a, "--no-fog") == 0) {
            cfg.fog_enabled = 0;
        } else if (strcmp(a, "--no-hud") == 0) {
            cfg.hide_hud = 1;
        } else if (strcmp(a, "--camera") == 0 && i + 1 < argc) {
            const char *cs = argv[++i];
            if (sscanf(cs, "%f,%f,%f,%f,%f,%f",
                       &cam_eye[0], &cam_eye[1], &cam_eye[2],
                       &cam_target[0], &cam_target[1], &cam_target[2]) != 6) {
                fprintf(stderr, "openoutwars: invalid --camera '%s' (expected ex,ey,ez,tx,ty,tz)\n", cs);
                return 2;
            }
            has_cam_override = 1;
        } else if (strcmp(a, "--camera-yaw-pitch") == 0 && i + 1 < argc) {
            const char *cs = argv[++i];
            float yaw_d = 0.0f, pitch_d = 0.0f;
            if (sscanf(cs, "%f,%f,%f,%f,%f",
                       &cam_eye[0], &cam_eye[1], &cam_eye[2],
                       &yaw_d, &pitch_d) != 5) {
                fprintf(stderr, "openoutwars: invalid --camera-yaw-pitch '%s' (expected ex,ey,ez,yaw,pitch)\n", cs);
                return 2;
            }
            {
                float yr = yaw_d * (OW_MAIN_PI_F / 180.0f);
                float pr = pitch_d * (OW_MAIN_PI_F / 180.0f);
                float cp = cosf(pr);
                cam_target[0] = cam_eye[0] + sinf(yr) * cp * 1000.0f;
                cam_target[1] = cam_eye[1] + cosf(yr) * cp * 1000.0f;
                cam_target[2] = cam_eye[2] + sinf(pr) * 1000.0f;
            }
            has_cam_override = 1;
        } else if (strcmp(a, "--hud") == 0 && i + 1 < argc) {
            if (ow_parse_hud_style_str(argv[++i], &cfg.hud_style) != 0) {
                fprintf(stderr, "openoutwars: unknown hud style '%s'\n", argv[i]);
                return 2;
            }
        } else if (strcmp(a, "--width") == 0 && i + 1 < argc) {
            cfg.width = (int32_t)strtol(argv[++i], NULL, 10);
        } else if (strcmp(a, "--height") == 0 && i + 1 < argc) {
            cfg.height = (int32_t)strtol(argv[++i], NULL, 10);
        } else if (strcmp(a, "--headless") == 0) {
            cfg.headless      = 1;
            cfg.offscreen     = 1;
            cfg.enable_audio  = 0;
            cfg.enable_input  = 0;
            if (!renderer_explicit) {
                cfg.renderer_name = "none";
            }
        } else if (strcmp(a, "--seed") == 0 && i + 1 < argc) {
            seed = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(a, "--frames") == 0 && i + 1 < argc) {
            frames = (uint64_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(a, "--dt-ms") == 0 && i + 1 < argc) {
            dt_ms = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(a, "--replay") == 0 && i + 1 < argc) {
            replay_path = argv[++i];
        } else if (strcmp(a, "--replay-trace") == 0 && i + 1 < argc) {
            trace_path = argv[++i];
        } else if (strcmp(a, "--trace-pos-tol") == 0 && i + 1 < argc) {
            trace_opts.pos_tol = (int32_t)strtol(argv[++i], NULL, 10);
        } else if (strcmp(a, "--trace-angle-tol") == 0 && i + 1 < argc) {
            trace_opts.angle_tol = (int32_t)strtol(argv[++i], NULL, 10);
        } else if (strcmp(a, "--trace-stat-tol") == 0 && i + 1 < argc) {
            trace_opts.stat_tol = (int32_t)strtol(argv[++i], NULL, 10);
        } else if (strcmp(a, "--trace-unit-tol") == 0 && i + 1 < argc) {
            trace_opts.unit_pos_tol = (int32_t)strtol(argv[++i], NULL, 10);
        } else if (strcmp(a, "--trace-no-vel") == 0) {
            trace_opts.check_vel = 0;
        } else if (strcmp(a, "--trace-dump") == 0 && i + 1 < argc) {
            trace_opts.dump_path = argv[++i];
        } else if (strcmp(a, "--trace-json") == 0) {
            trace_json = 1;
        } else if (strcmp(a, "--trace-continuous") == 0) {
            trace_opts.continuous = 1;
        } else if (strcmp(a, "--trace-strict") == 0) {
            trace_strict = 1;
        } else if (strcmp(a, "--capture-png") == 0 && i + 1 < argc) {
            capture_png = argv[++i];
        } else if (strcmp(a, "--net") == 0 && i + 1 < argc) {
            cfg.net_backend = argv[++i];
        } else if (strcmp(a, "--tex-pack") == 0 && i + 1 < argc) {
            cfg.tex_pack_dir = argv[++i];
        } else if (strcmp(a, "--sfx-pack") == 0 && i + 1 < argc) {
            cfg.sfx_pack_dir = argv[++i];
        } else if (strcmp(a, "--limit-mix") == 0) {
            cfg.limit_mix = 1;
        } else if (strcmp(a, "--music-dir") == 0 && i + 1 < argc) {
            cfg.music_dir = argv[++i];
        } else if (strcmp(a, "--input-config") == 0 && i + 1 < argc) {
            cfg.input_config_path = argv[++i];
        } else if (strcmp(a, "--json-control") == 0) {
            json_control      = 1;
            cfg.headless      = 1;
            cfg.offscreen     = 1;
            cfg.enable_audio  = 0;
            cfg.enable_input  = 0;
            cfg.renderer_name = "none";
        } else if (strcmp(a, "--print-state") == 0) {
            print_state = 1;
        } else if (strcmp(a, "--print-render-stats") == 0) {
            print_render_stats = 1;
        } else {
            fprintf(stderr, "openoutwars: unrecognized argument '%s'\n", a);
            print_usage(stderr);
            return 2;
        }
    }

    /* Clean up any leftover OpenOutwars `.old` backup files from a previous update. */
    (void)ow_updater_cleanup_old_backups(NULL);

    /* Load persisted controls and update preferences (CLI flags override saved config). */
    {
        ow_asset_config acfg;
        int cfg_update_en = 1;
        ow_asset_config_defaults(&acfg);
        if (ow_asset_config_load(&acfg) == OW_ASSET_OK) {
            if (!cfg.headless) cfg.controls = (ow_game_controls){acfg.mouse_x, acfg.mouse_y, acfg.letters_aim};
            /* the names that the menus of network games have kept */
            snprintf(callsign, sizeof callsign, "%s", acfg.callsign);
            snprintf(lobby_url, sizeof lobby_url, "%s", acfg.lobby_url);
            if (!callsign_explicit) cfg.net_callsign = callsign;
            if (!cfg.headless && cfg.mp_lobby_url == NULL) cfg.mp_lobby_url = lobby_url;
            cfg_update_en = acfg.update_check_enabled ? 1 : 0;
            if (!channel_explicit && acfg.update_channel[0] != '\0') {
                (void)ow_updater_parse_channel(acfg.update_channel, &update_channel);
            }
        }
        cfg.update_channel = (int)update_channel;
        if (!cfg.headless && !cfg.offscreen && !cfg.offline &&
            !no_update_check && !json_control &&
            replay_path == NULL && frames == 0u && capture_png == NULL &&
            !ow_updater_env_disabled() && cfg_update_en) {
            cfg.enable_update_check = 1;
        } else {
            cfg.enable_update_check = 0;
        }
    }

    if (check_update || install_update) {
        return cli_run_update_command(install_update, update_yes, update_channel);
    }

    if (import_src != NULL) {
        ow_asset_import_result imp;
        const char *dest = (cfg.game_dir != NULL) ? cfg.game_dir : cfg.overlay_dir;
        memset(&imp, 0, sizeof(imp));
        if (ow_asset_import(import_src, dest, NULL, NULL, &imp) != OW_ASSET_OK) {
            fprintf(stderr, "openoutwars: --import-assets failed (%d): %s\n",
                    imp.status, imp.message[0] ? imp.message : "unsupported or invalid source");
            return 1;
        }
        {
            ow_asset_config acfg;
            ow_asset_config_defaults(&acfg);
            (void)ow_asset_config_load(&acfg);
            snprintf(acfg.game_dir, sizeof(acfg.game_dir), "%s", imp.dest_dir);
            (void)ow_asset_config_save(&acfg);
        }
        printf("IMPORTED files=%u bytes=%lu dest=%s (%s)\n",
               (unsigned)imp.files_imported,
               (unsigned long)imp.bytes_imported,
               imp.dest_dir,
               imp.message);
        return 0;
    }

    if (json_control) {
        ow_mcp_server *srv;
        if (cfg.game_dir != NULL || cfg.game_iso != NULL) {
            if ((cfg.mp_host || cfg.mp_join_url != NULL) && !cfg.headless) cfg.enable_shell = 1; /* it has the waiting room */
    if (ow_game_create(&cfg, &game) != 0) {
                fprintf(stderr, "openoutwars: failed to initialize game assets\n");
                return 1;
            }
        }
        srv = ow_mcp_server_create(game);
        if (srv == NULL) {
            ow_game_destroy(game);
            return 1;
        }
        (void)ow_mcp_server_run_stdio(srv, stdin, stdout);
        ow_mcp_server_destroy(srv);
        ow_game_destroy(game);
        return 0;
    }

    if (trace_path != NULL) {
        if (ow_trace_load_file(trace_path, &trace_file) != 0) {
            fprintf(stderr, "openoutwars: failed to parse trace '%s'\n", trace_path);
            return 1;
        }
        trace_loaded = 1;
        if (!mission_explicit && trace_file.mission[0] != '\0') {
            mission_name = trace_file.mission;
            mission_explicit = 1;
        }
        if (trace_file.has_detail && !detail_explicit) cfg.detail_level = trace_file.detail;
        if (frames > 0u && frames < trace_file.frame_count) trace_file.frame_count = (uint32_t)frames;
    }

    if (cfg.game_dir == NULL && cfg.game_iso == NULL && mission_file == NULL) {
        ow_asset_validation val;
        if (ow_asset_autodetect(auto_dir, sizeof(auto_dir), &val) == OW_ASSET_OK && auto_dir[0] != '\0') {
            cfg.game_dir = auto_dir;
        } else if (!cfg.enable_shell) {
            fprintf(stderr, "openoutwars: --game-dir, --game-iso, or --mission-file is required\n");
            print_usage(stderr);
            if (trace_loaded) ow_trace_file_free(&trace_file);
            return 2;
        }
    }

    if (ow_game_create(&cfg, &game) != 0) {
        fprintf(stderr, "openoutwars: failed to create engine (game_dir=%s, game_iso=%s, renderer=%s)\n",
                cfg.game_dir ? cfg.game_dir : "(none)",
                cfg.game_iso ? cfg.game_iso : "(none)",
                cfg.renderer_name ? cfg.renderer_name : "(none)");
        if (trace_loaded) ow_trace_file_free(&trace_file);
        return 1;
    }

    if (has_cam_override) {
        ow_game_set_camera_override(game, cam_eye, cam_target, NULL);
    }

    if (cfg.mp_host && !mission_explicit) mission_name = "rag2m"; /* Mik01 is for one */
    if (cfg.mp_host || cfg.mp_join_url != NULL) {
        /* The mission is loaded when the host launches it. */
    } else if (!cfg.enable_shell || mission_explicit || replay_path != NULL || trace_loaded || cfg.headless) {
        if (ow_game_load_mission(game, mission_name, mission_file, seed) != 0) {
            fprintf(stderr, "openoutwars: failed to load mission '%s'\n",
                    mission_file ? mission_file : mission_name);
            ow_game_destroy(game);
            if (trace_loaded) ow_trace_file_free(&trace_file);
            return 1;
        }
    }

    if (cfg.mp_host) {
        if (ow_game_net_host(game, mission_name, cfg.mp_mode, NULL, NULL, cfg.mp_password) != 0) {
            fprintf(stderr, "openoutwars: cannot host '%s' as a network game\n", mission_name);
            ow_game_destroy(game);
            return 1;
        }
        printf("HOSTING mission=%s at=%s\n", mission_name, ow_net_session_signal_url(ow_game_net_session(game)));
        fflush(stdout);
    } else if (cfg.mp_join_url != NULL) {
        if (ow_game_net_connect(game, cfg.mp_join_url, cfg.net_callsign,
                                cfg.mp_password) != 0) {
            fprintf(stderr, "openoutwars: cannot join '%s'\n", cfg.mp_join_url);
            ow_game_destroy(game);
            return 1;
        }
    }

    if (trace_loaded) {
        ow_trace_diff_report rep;
        int rc_code = 0;
        if (ow_trace_replay_diff(ow_game_sim(game), &trace_file, &trace_opts, &rep) != 0) {
            fprintf(stderr, "openoutwars: trace replay failed\n");
            ow_trace_file_free(&trace_file);
            ow_game_destroy(game);
            return 1;
        }
        if (trace_json) {
            char jbuf[4096];
            if (ow_trace_format_report_json(&trace_file, &rep, jbuf, sizeof(jbuf)) >= 0) {
                printf("%s\n", jbuf);
            } else {
                fprintf(stderr, "openoutwars: JSON report buffer overflow\n");
                ow_trace_file_free(&trace_file);
                ow_game_destroy(game);
                return 1;
            }
        } else {
            printf("TRACE_DIFF mission=%s original_sim=%d ticks=%u matched=%d "
                   "first_div_tick=%d fields=%s delta=%.2f max_pos_err=%.2f@%d "
                   "orig_final=(%d,%d,%d,hp=%d,res=%d) sa_final=(%d,%d,%d,hp=%d,res=%d)\n",
                   trace_file.mission,
                   (int)trace_file.original_sim,
                   (unsigned)rep.ticks_compared,
                   (int)rep.matched,
                   (int)rep.first_div_tick,
                   rep.first_div_fields[0] ? rep.first_div_fields : "none",
                   rep.first_div_delta,
                   rep.max_pos_err,
                   (int)rep.max_pos_err_tick,
                   (int)rep.orig_final_pos[0], (int)rep.orig_final_pos[1], (int)rep.orig_final_pos[2],
                   (int)rep.orig_final_hp, (int)rep.orig_final_result,
                   (int)rep.sa_final_pos[0], (int)rep.sa_final_pos[1], (int)rep.sa_final_pos[2],
                   (int)rep.sa_final_hp, (int)rep.sa_final_result);
            printf("FRAME_RNG continuous=%d synchronized=%u compared=%u alike=%u first_div=%d\n",
                   (int)rep.continuous, (unsigned)rep.synchronized_ticks, (unsigned)rep.frame_rng_compared,
                   (unsigned)rep.frame_rng_alike, (int)rep.frame_rng_first_div);
            if (!rep.matched && rep.first_div_detail[0] != '\0') {
                printf("FIRST_DIVERGENCE tick=%d %s\n",
                       (int)rep.first_div_tick, rep.first_div_detail);
            }
        }
        if (trace_strict && !rep.matched) {
            rc_code = 3;
        }
        ow_trace_file_free(&trace_file);
        if (capture_png == NULL || rc_code != 0) {
            ow_game_destroy(game);
            return rc_code;
        }
    } else if (replay_path != NULL) {
        ow_replay_script script;
        ow_replay_result res;
        if (ow_replay_load_csv_file(replay_path, &script) != 0) {
            fprintf(stderr, "openoutwars: failed to load replay '%s'\n", replay_path);
            ow_game_destroy(game);
            return 1;
        }
        if (ow_replay_run(ow_game_sim(game), &script, dt_ms, 1, &res) != 0) {
            fprintf(stderr, "openoutwars: replay execution failed\n");
            ow_replay_free(&script);
            ow_game_destroy(game);
            return 1;
        }
        ow_replay_free(&script);
        printf("REPLAY mission=%s seed=%u frames=%lu result=%d victory=%d pos=(%d,%d,%d) hash=%s\n",
               ow_game_sim_const(game)->mission_name,
               (unsigned)seed,
               (unsigned long)res.frames_executed,
               (int)res.mission_result,
               res.victory,
               (int)res.final_pos[0], (int)res.final_pos[1], (int)res.final_pos[2],
               res.state_hash);
    } else if (cfg.headless || frames > 0u) {
        uint64_t f;
        uint64_t limit = (frames > 0u) ? frames : 60u;
        char hash[OW_SHA256_HEX_SIZE];
        const ow_sim *sim = ow_game_sim_const(game);
        for (f = 0u; f < limit; f++) {
            (void)ow_game_step(game, dt_ms);
            if (cfg.mp_host || cfg.mp_join_url != NULL) wait_ms(dt_ms); /* the others have a clock */
        }
        if (cfg.mp_host || cfg.mp_join_url != NULL) {
            static char net[16384];
            if (ow_game_net_json(game, net, sizeof(net)) > 0) printf("NETGAME %s\n", net);
        }
        ow_sim_compute_state_hash(sim, hash);
        printf("HEADLESS mission=%s seed=%u frames=%lu result=%d pos=(%d,%d,%d) triggers=%u hash=%s\n",
               sim->mission_name,
               (unsigned)seed,
               (unsigned long)sim->tick,
               (int)sim->mission_result,
               (int)sim->player.pos[0], (int)sim->player.pos[1], (int)sim->player.pos[2],
               (unsigned)sim->total_triggers_fired,
               hash);
    } else {
#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
        ow_frame_timer timer = {0};
        uint32_t dt_us = dt_ms * 1000u, left;
        while (!ow_game_should_quit(game)) {
            ow_frame_begin(&timer, ow_time_now_ns() / 1000u);
            (void)ow_game_step_us(game, dt_us);
            while ((left = ow_frame_left(&timer, ow_time_now_ns() / 1000u)) > 0u) ow_time_sleep_ns((uint64_t)left * 1000u);
            dt_us = ow_frame_end(&timer, ow_time_now_ns() / 1000u);
        }
#else
        (void)ow_game_step(game, dt_ms); /* there is nothing to see */
#endif
    }

    if (capture_png != NULL) {
        ow_capture_receipt rec;
        if (ow_game_capture_frame(game, capture_png, cfg.visual_mode, cfg.width, cfg.height, &rec) != 0) {
            fprintf(stderr, "openoutwars: capture_frame to '%s' failed\n", capture_png);
            ow_game_destroy(game);
            return 1;
        }
        printf("CAPTURE png=%s mode=%s size=%dx%d non_black=%.2f%% sha256=%s\n",
               rec.out_png,
               ow_visual_mode_name(rec.visual_mode),
               (int)rec.width, (int)rec.height,
               (double)rec.non_black_pct,
               rec.sha256_hex);
        if (rec.collected_faces)
            printf("PICTURE collected_faces=%u backend=%s driver=%s\n", (unsigned)rec.collected_faces,
                   rec.backend, rec.driver[0] ? rec.driver : "-");
    }

    if (print_render_stats) {
        ow_dpc_eval_stats rst;
        ow_p3_atmosphere atmo;
        float zfar = 0.0f;
        (void)ow_game_get_last_render_stats(game, &rst, &atmo, &zfar);
        printf("RENDER_STATS {\"visual_mode\":\"%s\",\"detail_level\":%d,\"detail_name\":\"%s\","
               "\"lod_divisor\":%d,\"fog_enabled\":%u,\"fog_range\":%.2f,\"d3d_fog_end\":%.2f,"
               "\"clip_range\":%.2f,\"zfar\":%.2f,\"bg_rgb\":[%u,%u,%u],\"fog_rgb\":[%u,%u,%u],"
               "\"nodes_visited\":%u,\"meshes_emitted\":%u,\"meshes_sphere_culled\":%u,"
               "\"tris_emitted\":%u,\"lod_nodes\":%u,\"lod_culled\":%u,"
               "\"lod_bands\":[%u,%u,%u,%u],\"zones_eval\":%u,\"zones_in\":%u,\"zones_out\":%u}\n",
               ow_visual_mode_name(ow_game_get_visual_mode(game)),
               (int)ow_game_get_detail_level(game),
               ow_detail_level_name(ow_game_get_detail_level(game)),
               (int)rst.lod_divisor,
               (unsigned)atmo.fog_enabled,
               (double)atmo.fog_range,
               (double)atmo.d3d_fog_end,
               (double)atmo.clip_range,
               (double)zfar,
               (unsigned)atmo.bg_rgb[0], (unsigned)atmo.bg_rgb[1], (unsigned)atmo.bg_rgb[2],
               (unsigned)atmo.fog_rgb[0], (unsigned)atmo.fog_rgb[1], (unsigned)atmo.fog_rgb[2],
               (unsigned)rst.nodes_visited,
               (unsigned)rst.meshes_emitted,
               (unsigned)rst.meshes_sphere_culled,
               (unsigned)rst.tris_emitted,
               (unsigned)rst.lod_nodes_evaluated,
               (unsigned)rst.lod_culled,
               (unsigned)rst.lod_band_hits[0], (unsigned)rst.lod_band_hits[1],
               (unsigned)rst.lod_band_hits[2], (unsigned)rst.lod_band_hits[3],
               (unsigned)rst.zones_evaluated,
               (unsigned)rst.zones_inside,
               (unsigned)rst.zones_outside);
    }

    if (print_state) {
        char *jbuf = (char *)malloc(65536u);
        if (jbuf != NULL) {
            if (ow_sim_serialize_state_json(ow_game_sim_const(game), jbuf, 65536u) >= 0) {
                printf("%s\n", jbuf);
            }
            free(jbuf);
        }
    }

    ow_game_destroy(game);
    return 0;
}

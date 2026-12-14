#include "standalone/ow_game.h"
#include "standalone/ow_mcp_server.h"
#include "standalone/ow_replay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(FILE *fp)
{
    fprintf(fp,
        "OpenOutwars 64-bit Standalone Engine (Phase 4)\n"
        "Usage: openoutwars [options]\n"
        "  --game-dir <dir>         Read-only Outwars game directory (required unless --json-control)\n"
        "  --overlay-dir <dir>      Optional writable overlay directory\n"
        "  --mission <name>         Mission stem (e.g. Mik01, Rag01, Anub03, mikhal1m)\n"
        "  --mission-file <path>    Optional external/fan-made .mis file\n"
        "  --renderer <name>        gl3 | sdl3gpu | none (default: gl3)\n"
        "  --visual-mode <mode>     classic_sw | classic_d3d | enhanced (default: classic_d3d)\n"
        "  --width <W> --height <H> Override internal render resolution\n"
        "  --headless               Run headless deterministic mode (no window/audio)\n"
        "  --seed <N>               Deterministic PRNG seed (default: 1)\n"
        "  --frames <F>             Number of fixed-timestep frames to step (headless)\n"
        "  --dt-ms <M>              Fixed timestep in ms (default: 33)\n"
        "  --replay <inputs.csv>    Execute deterministic CSV replay script\n"
        "  --capture-png <out.png>  Capture final frame offscreen to PNG + print SHA-256\n"
        "  --net <backend>          none | loopback | webrtc (default: none)\n"
        "  --signal <url>           WebRTC signaling endpoint (host:port or http://...)\n"
        "  --tex-pack <dir>         HD texture pack directory (<sha256>.png)\n"
        "  --sfx-pack <dir>         HD sound pack directory (<sha256>.wav)\n"
        "  --music-dir <dir>        OGG Vorbis TrackNN.ogg directory\n"
        "  --input-config <ini>     Runtime key/gamepad rebinding .ini\n"
        "  --json-control           Enter JSON-RPC / JSON control loop on stdin/stdout\n"
        "  --print-state            Print final JSON simulation snapshot to stdout\n"
        "  --help                   Show this help text\n");
}

int main(int argc, char **argv)
{
    ow_game_config cfg;
    const char *mission_name = "Mik01";
    const char *mission_file = NULL;
    const char *replay_path  = NULL;
    const char *capture_png  = NULL;
    uint32_t seed            = 1u;
    uint64_t frames          = 0u;
    uint32_t dt_ms           = OW_SIM_DEFAULT_DT_MS;
    int json_control         = 0;
    int print_state          = 0;
    int i;
    ow_game *game = NULL;

    ow_game_config_defaults(&cfg);

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            print_usage(stdout);
            return 0;
        } else if (strcmp(a, "--game-dir") == 0 && i + 1 < argc) {
            cfg.game_dir = argv[++i];
        } else if (strcmp(a, "--overlay-dir") == 0 && i + 1 < argc) {
            cfg.overlay_dir = argv[++i];
        } else if (strcmp(a, "--mission") == 0 && i + 1 < argc) {
            mission_name = argv[++i];
        } else if (strcmp(a, "--mission-file") == 0 && i + 1 < argc) {
            mission_file = argv[++i];
        } else if (strcmp(a, "--renderer") == 0 && i + 1 < argc) {
            cfg.renderer_name = argv[++i];
        } else if (strcmp(a, "--visual-mode") == 0 && i + 1 < argc) {
            if (ow_parse_visual_mode_str(argv[++i], &cfg.visual_mode) != 0) {
                fprintf(stderr, "openoutwars: unknown visual mode '%s'\n", argv[i]);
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
            cfg.renderer_name = "none";
        } else if (strcmp(a, "--seed") == 0 && i + 1 < argc) {
            seed = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(a, "--frames") == 0 && i + 1 < argc) {
            frames = (uint64_t)strtoull(argv[++i], NULL, 10);
        } else if (strcmp(a, "--dt-ms") == 0 && i + 1 < argc) {
            dt_ms = (uint32_t)strtoul(argv[++i], NULL, 10);
        } else if (strcmp(a, "--replay") == 0 && i + 1 < argc) {
            replay_path = argv[++i];
        } else if (strcmp(a, "--capture-png") == 0 && i + 1 < argc) {
            capture_png = argv[++i];
        } else if (strcmp(a, "--net") == 0 && i + 1 < argc) {
            cfg.net_backend = argv[++i];
        } else if (strcmp(a, "--signal") == 0 && i + 1 < argc) {
            cfg.net_signal_url = argv[++i];
        } else if (strcmp(a, "--tex-pack") == 0 && i + 1 < argc) {
            cfg.tex_pack_dir = argv[++i];
        } else if (strcmp(a, "--sfx-pack") == 0 && i + 1 < argc) {
            cfg.sfx_pack_dir = argv[++i];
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
        } else {
            fprintf(stderr, "openoutwars: unrecognized argument '%s'\n", a);
            print_usage(stderr);
            return 2;
        }
    }

    if (json_control) {
        ow_mcp_server *srv;
        if (cfg.game_dir != NULL) {
            if (ow_game_create(&cfg, &game) != 0) {
                fprintf(stderr, "openoutwars: failed to initialize game dir '%s'\n", cfg.game_dir);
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

    if (cfg.game_dir == NULL && mission_file == NULL) {
        fprintf(stderr, "openoutwars: --game-dir or --mission-file is required\n");
        print_usage(stderr);
        return 2;
    }

    if (ow_game_create(&cfg, &game) != 0) {
        fprintf(stderr, "openoutwars: failed to create engine (game_dir=%s, renderer=%s)\n",
                cfg.game_dir ? cfg.game_dir : "(none)",
                cfg.renderer_name ? cfg.renderer_name : "(none)");
        return 1;
    }

    if (ow_game_load_mission(game, mission_name, mission_file, seed) != 0) {
        fprintf(stderr, "openoutwars: failed to load mission '%s'\n",
                mission_file ? mission_file : mission_name);
        ow_game_destroy(game);
        return 1;
    }

    if (replay_path != NULL) {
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
        /* Interactive windowed non-blocking step loop */
        while (!ow_game_should_quit(game)) {
            (void)ow_game_step(game, dt_ms);
#if defined(OW_STANDALONE_HAVE_RENDERER) && OW_STANDALONE_HAVE_RENDERER
            ow_time_sleep_ns((uint64_t)dt_ms * 1000000u);
#else
            break;
#endif
        }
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

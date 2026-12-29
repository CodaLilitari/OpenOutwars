# Phase 4: Emscripten WebAssembly + WebGL 2 Browser Build (`openoutwars.js` + `openoutwars.wasm`).
#
# Reuses our ES 3.0-compatible `ow_gl3_backend.c` shaders, `ow_vfs`, `ow_formats`,
# `ow_sim`, `ow_replay`, `ow_game`, and browser WebRTC DataChannel transport
# (`src/wasm/ow_net_webrtc_wasm.c`) with zero bundled game data.

option(OW_ENABLE_WASM "Build Phase 4 Emscripten WebAssembly + WebGL 2 target" ON)

if(EMSCRIPTEN AND OW_ENABLE_WASM)
    include(${CMAKE_SOURCE_DIR}/cmake/FetchMonocypher.cmake)
    if(NOT _OW_STAGE2_CONFIGS_LOADED)
        set(_OW_STAGE2_CONFIGS_LOADED TRUE)
        include(${CMAKE_SOURCE_DIR}/cmake/Stage2_Combat.cmake OPTIONAL)
        include(${CMAKE_SOURCE_DIR}/cmake/Stage2_AiCampaign.cmake OPTIONAL)
        include(${CMAKE_SOURCE_DIR}/cmake/Stage2_RenderShell.cmake OPTIONAL)
        include(${CMAKE_SOURCE_DIR}/cmake/Stage2_MpDogfood.cmake OPTIONAL)
        include(${CMAKE_SOURCE_DIR}/cmake/Stage2_Assets.cmake OPTIONAL)
    endif()

    if(OW_STAGE2_WASM_SOURCES)
        list(REMOVE_DUPLICATES OW_STAGE2_WASM_SOURCES)
    endif()
    if(OW_STAGE2_DEFS)
        list(REMOVE_DUPLICATES OW_STAGE2_DEFS)
    endif()

    add_executable(openoutwars_wasm
        src/renderer/ow_2d_layer.c
        src/renderer/gl3/ow_gl3_loader.c
        src/renderer/gl3/ow_gl3_backend.c
        src/net/ow_net_none.c
        src/net/ow_net_loopback.c
        src/standalone/ow_formats.c
        src/standalone/ow_collide.c
        src/standalone/ow_body_core.c
        src/standalone/ow_proj_core.c
        src/standalone/ow_units_core.c
        src/standalone/ow_mission_core.c
        src/standalone/ow_doors.c
        src/standalone/ow_peers.c
        src/standalone/ow_peers_rules.c
        src/standalone/ow_dpc_walk.c
        src/standalone/ow_anim.c
        src/standalone/ow_picture.c
        src/standalone/ow_panel.c
        src/standalone/ow_scene.c
        src/standalone/ow_effects.c
        src/standalone/ow_looks.c
        src/standalone/ow_classic.c
        src/standalone/ow_cockpit.c
        src/standalone/ow_mesh.c
        src/standalone/ow_tiles.c
        src/standalone/ow_textures.c
        src/standalone/ow_script_fx.c
        src/standalone/ow_music.c
        src/standalone/ow_sounds.c
        src/standalone/ow_structures.c
        src/standalone/ow_hydran.c
        src/standalone/ow_unit_setup.c
        src/standalone/ow_unit_actors.c
        src/standalone/ow_marine.c
        src/standalone/ow_hy_rules.c
        src/standalone/ow_hy_ground_rules.c
        src/standalone/ow_hy_flyer_rules.c
        src/standalone/ow_hy_boss_rules.c
        src/standalone/ow_hy_vehicle_rules.c
        src/standalone/ow_hy_steer.c
        src/standalone/ow_fly_steer.c
        src/standalone/ow_target_lock.c
        src/standalone/ow_sim.c
        src/standalone/ow_replay.c
        src/standalone/ow_updater.c
        src/standalone/ow_release_sig.c
        src/standalone/ow_game.c
        src/standalone/ow_game_net.c
        src/standalone/ow_stage2_stubs.c
        src/wasm/ow_wasm_window.c
        src/wasm/ow_wasm_tex_cache.c
        src/renderer/ow_tex_dots.c
        src/wasm/ow_net_webrtc_wasm.c
        src/wasm/ow_wasm_main.c
        ${OW_STAGE2_WASM_SOURCES}
    )

    set_target_properties(openoutwars_wasm PROPERTIES
        OUTPUT_NAME "openoutwars"
        SUFFIX ".js"
    )

    target_include_directories(openoutwars_wasm PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )

    target_compile_definitions(openoutwars_wasm PRIVATE
        OW_STANDALONE_HAVE_RENDERER=1
        OW_STANDALONE_HAVE_SDL3GPU=0
        OW_STANDALONE_HAVE_AUDIO=0
        OW_STANDALONE_HAVE_INPUT=0
        OW_STANDALONE_HAVE_NET=1
        "OW_CLIENT_VERSION=\"${OW_CLIENT_VERSION}\""
        ${OW_STAGE2_DEFS}
    )

    target_link_libraries(openoutwars_wasm PRIVATE
        ow_phase3_core
        ow_warnings
        ow_monocypher
        m
        ${OW_STAGE2_WASM_LIBS}
    )

    # Note: EM_JS inside ow_net_webrtc_wasm.c uses Emscripten JS glue macros;
    # keep strict warnings on all C logic while disabling GNU-statement-expr
    # pedantic noise inside Emscripten's EM_JS header macro only on that file.
    set_source_files_properties(src/wasm/ow_net_webrtc_wasm.c PROPERTIES
        COMPILE_OPTIONS "-Wno-dollar-in-identifier-extension;-Wno-pedantic"
    )

    set(_ow_wasm_exports_list
        _main _malloc _free
        _ow_wasm_init _ow_wasm_mount_dir _ow_wasm_mount_iso _ow_wasm_import_zip _ow_wasm_validate_dir
        _ow_wasm_load_mission _ow_wasm_load_mission_file
        _ow_wasm_step _ow_wasm_set_input _ow_wasm_set_mouse _ow_wasm_set_key _ow_wasm_set_visual_mode _ow_wasm_set_detail_level _ow_wasm_set_audio_muted
        _ow_wasm_net_connect _ow_wasm_net_disconnect _ow_wasm_net_is_connected
        _ow_wasm_mp_send_chat _ow_wasm_mp_status_json
        _ow_wasm_shell_get_state_json _ow_wasm_shell_send_key _ow_wasm_shell_send_pointer
        _ow_wasm_drain_audio_events_json _ow_wasm_set_suit _ow_wasm_select_weapon
        _ow_wasm_read_state_json _ow_wasm_get_mission_result _ow_wasm_run_replay_csv
        _ow_wasm_start_main_loop _ow_wasm_stop_main_loop _ow_wasm_shutdown
        _ow_wasm_get_version _ow_wasm_updater_evaluate_release_json
        _ow_wasm_webrtc_on_connected _ow_wasm_webrtc_on_disconnected _ow_wasm_webrtc_on_frame
    )
    if(OW_STAGE2_WASM_EXPORTS)
        list(APPEND _ow_wasm_exports_list ${OW_STAGE2_WASM_EXPORTS})
    endif()
    list(REMOVE_DUPLICATES _ow_wasm_exports_list)
    list(JOIN _ow_wasm_exports_list "," _ow_wasm_exports)

    target_link_options(openoutwars_wasm PRIVATE
        "-sUSE_WEBGL2=1"
        "-sFULL_ES3=1"
        "-sMODULARIZE=1"
        "-sEXPORT_NAME=createOpenOutwars"
        "-sALLOW_MEMORY_GROWTH=1"
        "-sINITIAL_MEMORY=67108864"
        "-sSTACK_SIZE=4194304"
        "-sFORCE_FILESYSTEM=1"
        "-sEXPORTED_RUNTIME_METHODS=FS,UTF8ToString,stringToNewUTF8,ccall,cwrap"
        "-sEXPORTED_FUNCTIONS=${_ow_wasm_exports}"
    )
endif()

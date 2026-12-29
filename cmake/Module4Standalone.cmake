# Phase 4: 64-bit Standalone OpenOutwars (`openoutwars`), Headless Agent/MCP
# Server (`openoutwars-mcp`), and Phase 4 CTest Suites.

option(OW_ENABLE_STANDALONE "Build Phase 4 64-bit standalone engine and MCP server" ON)
set(OW_TEST_FAN_DIR "" CACHE PATH "Optional read-only path to community fan missions (e.g. owup or owup/netmisn)")

if(OW_ENABLE_STANDALONE AND NOT EMSCRIPTEN)
    include(${CMAKE_SOURCE_DIR}/cmake/FetchMonocypher.cmake)
    if(NOT _OW_STAGE2_CONFIGS_LOADED)
        set(_OW_STAGE2_CONFIGS_LOADED TRUE)
        include(${CMAKE_SOURCE_DIR}/cmake/Stage2_Combat.cmake OPTIONAL)
        include(${CMAKE_SOURCE_DIR}/cmake/Stage2_AiCampaign.cmake OPTIONAL)
        include(${CMAKE_SOURCE_DIR}/cmake/Stage2_RenderShell.cmake OPTIONAL)
        include(${CMAKE_SOURCE_DIR}/cmake/Stage2_MpDogfood.cmake OPTIONAL)
        include(${CMAKE_SOURCE_DIR}/cmake/Stage2_Assets.cmake OPTIONAL)
    endif()

    if(OW_STAGE2_STANDALONE_SOURCES)
        list(REMOVE_DUPLICATES OW_STAGE2_STANDALONE_SOURCES)
    endif()
    if(OW_STAGE2_DEFS)
        list(REMOVE_DUPLICATES OW_STAGE2_DEFS)
    endif()
    if(OW_STAGE2_EXTRA_LIBS)
        list(REMOVE_DUPLICATES OW_STAGE2_EXTRA_LIBS)
    endif()

    set(_ow_p4_defs
        ${OW_STAGE2_DEFS}
        "OW_CLIENT_VERSION=\"${OW_CLIENT_VERSION}\""
    )
    set(_ow_p4_libs ow_phase3_core)

    find_package(Threads REQUIRED)
    list(APPEND _ow_p4_libs Threads::Threads)

    if(TARGET ow_renderer)
        list(APPEND _ow_p4_defs OW_STANDALONE_HAVE_RENDERER=1)
        list(APPEND _ow_p4_libs ow_renderer)
        if(OW_ENABLE_SDL3GPU)
            list(APPEND _ow_p4_defs OW_STANDALONE_HAVE_SDL3GPU=1)
        else()
            list(APPEND _ow_p4_defs OW_STANDALONE_HAVE_SDL3GPU=0)
        endif()
    else()
        list(APPEND _ow_p4_defs OW_STANDALONE_HAVE_RENDERER=0 OW_STANDALONE_HAVE_SDL3GPU=0)
    endif()

    if(TARGET ow_audio)
        list(APPEND _ow_p4_defs OW_STANDALONE_HAVE_AUDIO=1)
        list(APPEND _ow_p4_libs ow_audio)
    else()
        list(APPEND _ow_p4_defs OW_STANDALONE_HAVE_AUDIO=0)
    endif()

    if(TARGET ow_input)
        list(APPEND _ow_p4_defs OW_STANDALONE_HAVE_INPUT=1)
        list(APPEND _ow_p4_libs ow_input)
    else()
        list(APPEND _ow_p4_defs OW_STANDALONE_HAVE_INPUT=0)
    endif()

    set(_ow_p4_net_http_src "")
    if(TARGET ow_net)
        list(APPEND _ow_p4_defs OW_STANDALONE_HAVE_NET=1)
        list(APPEND _ow_p4_libs ow_net)
        if(WIN32)
            list(APPEND _ow_p4_libs winhttp)
        elseif(NOT ANDROID)
            find_package(CURL QUIET)
            if(CURL_FOUND AND TARGET CURL::libcurl)
                list(APPEND _ow_p4_defs OW_HAVE_CURL=1)
                list(APPEND _ow_p4_libs CURL::libcurl)
            endif()
        endif()
    else()
        list(APPEND _ow_p4_defs OW_STANDALONE_HAVE_NET=0)
        # ow_lobby_client.c uses the URL, origin and mission-name checks in
        # ow_net_http.c even when the transport library (ow_net) is not built.
        set(_ow_p4_net_http_src src/net/ow_net_http.c)
        if(WIN32)
            list(APPEND _ow_p4_libs winhttp ws2_32)
        endif()
    endif()

    # ow_mcp_server.c takes key names (ow_dik_from_name) in every build; the
    # input library that holds them (ow_input) is only built with SDL3 input.
    set(_ow_p4_dik_names_src "")
    if(NOT TARGET ow_input)
        set(_ow_p4_dik_names_src src/platform/ow_dik_names.c)
    endif()

    list(REMOVE_DUPLICATES _ow_p4_defs)

    add_library(ow_standalone_core STATIC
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
        src/standalone/ow_trace_replay.c
        src/standalone/ow_updater.c
        src/standalone/ow_release_sig.c
        src/standalone/ow_game.c
        src/standalone/ow_game_net.c
        src/standalone/ow_mcp_server.c
        src/standalone/ow_stage2_stubs.c
        ${OW_STAGE2_STANDALONE_SOURCES}
        ${_ow_p4_net_http_src}
        ${_ow_p4_dik_names_src}
    )
    target_include_directories(ow_standalone_core PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_compile_definitions(ow_standalone_core PUBLIC ${_ow_p4_defs})
    target_link_libraries(ow_standalone_core
        PUBLIC  ${_ow_p4_libs} ${OW_STAGE2_EXTRA_LIBS}
        PRIVATE ow_warnings ow_monocypher
    )
    if(UNIX AND NOT APPLE)
        target_link_libraries(ow_standalone_core PUBLIC m)
    endif()

    add_executable(openoutwars
        src/standalone/ow_main.c
    )
    target_link_libraries(openoutwars PRIVATE ow_standalone_core ow_warnings)
    if(MINGW AND OW_MINGW_STATIC_LINK_FLAGS)
        target_link_options(openoutwars PRIVATE ${OW_MINGW_STATIC_LINK_FLAGS})
    endif()

    # Optional offline inventory. Require the movie decoder so a successful
    # run covers the briefing and cinematic tracks too.
    if(TARGET ow_audio AND TARGET ow_renderer AND OW_HAVE_FFMPEG)
        add_executable(ow_sound_catalog EXCLUDE_FROM_ALL tools/ow_sound_catalog.c)
        target_link_libraries(ow_sound_catalog PRIVATE ow_standalone_core ow_warnings)
    endif()

    add_executable(openoutwars-mcp
        src/standalone/ow_mcp_main.c
    )
    target_link_libraries(openoutwars-mcp PRIVATE ow_standalone_core ow_warnings)
    if(MINGW AND OW_MINGW_STATIC_LINK_FLAGS)
        target_link_options(openoutwars-mcp PRIVATE ${OW_MINGW_STATIC_LINK_FLAGS})
    endif()

    if(OW_ENABLE_TESTS)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_standalone_sim.c")
            add_executable(test_standalone_sim
                tests/phase4/test_standalone_sim.c
            )
            target_link_libraries(test_standalone_sim PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_standalone_sim COMMAND test_standalone_sim)
            set(_ow_p4_test_env
                "OW_CAPTURE_DIR=${CMAKE_BINARY_DIR}/captures_p4"
                "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_p4"
            )
            if(NOT WIN32)
                list(APPEND _ow_p4_test_env
                    "SDL_VIDEODRIVER=offscreen"
                    "SDL_AUDIODRIVER=dummy"
                )
            endif()
            if(OW_TEST_GAME_DIR)
                list(APPEND _ow_p4_test_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
            endif()
            if(OW_TEST_FAN_DIR)
                list(APPEND _ow_p4_test_env "OW_TEST_FAN_DIR=${OW_TEST_FAN_DIR}")
            elseif(DEFINED ENV{OW_TEST_FAN_DIR})
                list(APPEND _ow_p4_test_env "OW_TEST_FAN_DIR=$ENV{OW_TEST_FAN_DIR}")
            endif()
            set_tests_properties(phase4_standalone_sim PROPERTIES
                ENVIRONMENT "${_ow_p4_test_env}"
            )
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_mcp_server.c")
            add_executable(test_mcp_server
                tests/phase4/test_mcp_server.c
            )
            target_link_libraries(test_mcp_server PRIVATE ow_standalone_core ow_warnings)
            target_compile_definitions(test_mcp_server PRIVATE
                OW_TEST_TRACES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/traces/original")
            add_test(NAME phase4_mcp_server COMMAND test_mcp_server)
            set(_ow_p4_mcp_env
                "OW_CAPTURE_DIR=${CMAKE_BINARY_DIR}/captures_p4"
                "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_p4"
            )
            if(NOT WIN32)
                list(APPEND _ow_p4_mcp_env
                    "SDL_VIDEODRIVER=offscreen"
                    "SDL_AUDIODRIVER=dummy"
                )
            endif()
            if(OW_TEST_GAME_DIR)
                list(APPEND _ow_p4_mcp_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
            endif()
            set_tests_properties(phase4_mcp_server PROPERTIES
                ENVIRONMENT "${_ow_p4_mcp_env}"
            )
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_lod_zones_detail.c")
            add_executable(test_lod_zones_detail
                tests/phase4/test_lod_zones_detail.c
            )
            target_link_libraries(test_lod_zones_detail PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_lod_zones_detail COMMAND test_lod_zones_detail)
            set(_ow_p4_lzd_env
                "OW_CAPTURE_DIR=${CMAKE_BINARY_DIR}/captures_p4"
                "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_p4"
            )
            if(NOT WIN32)
                list(APPEND _ow_p4_lzd_env
                    "SDL_VIDEODRIVER=offscreen"
                    "SDL_AUDIODRIVER=dummy"
                )
            endif()
            if(OW_TEST_GAME_DIR)
                list(APPEND _ow_p4_lzd_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
            endif()
            set_tests_properties(phase4_lod_zones_detail PROPERTIES
                ENVIRONMENT "${_ow_p4_lzd_env}"
            )
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_trace_replay.c")
            add_executable(test_trace_replay
                tests/phase4/test_trace_replay.c
            )
            target_link_libraries(test_trace_replay PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_trace_replay COMMAND test_trace_replay)
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_structures.c")
            add_executable(test_structures
                tests/phase4/test_structures.c
            )
            target_link_libraries(test_structures PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_structures COMMAND test_structures)
            set(_ow_p4_struct_env
                "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_p4"
            )
            if(NOT WIN32)
                list(APPEND _ow_p4_struct_env
                    "SDL_VIDEODRIVER=offscreen"
                    "SDL_AUDIODRIVER=dummy"
                )
            endif()
            if(OW_TEST_GAME_DIR)
                list(APPEND _ow_p4_struct_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
            endif()
            set_tests_properties(phase4_structures PROPERTIES
                ENVIRONMENT "${_ow_p4_struct_env}"
            )
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_hydran.c")
            add_executable(test_hydran
                tests/phase4/test_hydran.c
            )
            target_link_libraries(test_hydran PRIVATE ow_standalone_core ow_warnings)
            target_compile_definitions(test_hydran PRIVATE
                OW_TEST_TRACES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/traces/original")
            add_test(NAME phase4_hydran COMMAND test_hydran)
            set(_ow_p4_hydran_env "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_p4")
            if(NOT WIN32)
                list(APPEND _ow_p4_hydran_env "SDL_VIDEODRIVER=offscreen" "SDL_AUDIODRIVER=dummy")
            endif()
            if(OW_TEST_GAME_DIR)
                list(APPEND _ow_p4_hydran_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
            endif()
            set_tests_properties(phase4_hydran PROPERTIES ENVIRONMENT "${_ow_p4_hydran_env}")
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_unit_setup.c")
            add_executable(test_unit_setup
                tests/phase4/test_unit_setup.c
            )
            target_link_libraries(test_unit_setup PRIVATE ow_standalone_core ow_warnings)
            target_compile_definitions(test_unit_setup PRIVATE
                OW_TEST_TRACES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/traces/original")
            add_test(NAME phase4_unit_setup COMMAND test_unit_setup)
            if(OW_TEST_GAME_DIR)
                set_tests_properties(phase4_unit_setup PROPERTIES ENVIRONMENT
                    "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
            endif()
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_hy_rules.c")
            add_executable(test_hy_rules
                tests/phase4/test_hy_rules.c
            )
            target_link_libraries(test_hy_rules PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_hy_rules COMMAND test_hy_rules)
        endif()
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_rule_coverage.c")
            add_executable(test_rule_coverage
                tests/phase4/test_rule_coverage.c
            )
            target_link_libraries(test_rule_coverage PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_rule_coverage COMMAND test_rule_coverage)
            if(OW_TEST_GAME_DIR)
                set_tests_properties(phase4_rule_coverage PROPERTIES
                    ENVIRONMENT "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
            endif()
        endif()
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_hy_steer.c")
            add_executable(test_hy_steer
                tests/phase4/test_hy_steer.c
            )
            target_link_libraries(test_hy_steer PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_hy_steer COMMAND test_hy_steer)
        endif()

        add_executable(test_classic tests/phase4/test_classic.c)
        target_link_libraries(test_classic PRIVATE ow_standalone_core ow_warnings)
        add_test(NAME phase4_classic COMMAND test_classic)

        add_executable(test_polygons tests/phase4/test_polygons.c)
        target_link_libraries(test_polygons PRIVATE ow_standalone_core ow_warnings)
        add_test(NAME phase4_polygons COMMAND test_polygons)
        set_tests_properties(phase4_polygons PROPERTIES SKIP_RETURN_CODE 77)
        set_tests_properties(phase4_classic phase4_polygons PROPERTIES
            ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
        if(OW_TEST_GAME_DIR)
            set_property(TEST phase4_classic phase4_polygons APPEND PROPERTY
                ENVIRONMENT "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
        endif()

        if(TARGET ow_renderer)
            add_executable(test_card_picture tests/phase4/test_card_picture.c)
            target_link_libraries(test_card_picture PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_card_picture COMMAND test_card_picture)
            set_tests_properties(phase4_card_picture PROPERTIES SKIP_RETURN_CODE 77)
            if(NOT WIN32)
                set_property(TEST phase4_card_picture PROPERTY
                    ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy")
            endif()
            if(OW_TEST_GAME_DIR)
                set_property(TEST phase4_card_picture APPEND PROPERTY
                    ENVIRONMENT "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
            endif()
        endif()

        add_executable(test_picture_parts tests/phase4/test_picture_parts.c)
        target_link_libraries(test_picture_parts PRIVATE ow_standalone_core ow_warnings)
        add_test(NAME phase4_picture_parts COMMAND test_picture_parts)

        add_executable(test_panel tests/phase4/test_panel.c)
        target_link_libraries(test_panel PRIVATE ow_standalone_core ow_warnings)
        add_test(NAME phase4_panel COMMAND test_panel)

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_anim.c")
            add_executable(test_anim
                tests/phase4/test_anim.c
            )
            target_link_libraries(test_anim PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_anim COMMAND test_anim)
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_levels.c")
            add_executable(test_levels
                tests/phase4/test_levels.c
            )
            target_link_libraries(test_levels PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_levels COMMAND test_levels)
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_effects.c")
            add_executable(test_effects
                tests/phase4/test_effects.c
            )
            target_link_libraries(test_effects PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_effects COMMAND test_effects)
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_sounds.c")
            add_executable(test_sounds
                tests/phase4/test_sounds.c
            )
            target_link_libraries(test_sounds PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_sounds COMMAND test_sounds)
        endif()
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_music.c")
            add_executable(test_music
                tests/phase4/test_music.c
            )
            target_link_libraries(test_music PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_music COMMAND test_music)
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_player.c")
            add_executable(test_player
                tests/phase4/test_player.c
            )
            target_link_libraries(test_player PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_player COMMAND test_player)
        endif()

        add_executable(test_campaign_play tests/phase4/test_campaign_play.c)
        target_link_libraries(test_campaign_play PRIVATE ow_standalone_core ow_warnings)
        add_test(NAME phase4_campaign_play COMMAND test_campaign_play)
        add_test(NAME phase4_campaign_story COMMAND test_campaign_play --story "${CMAKE_CURRENT_BINARY_DIR}")
        add_test(NAME phase4_campaign_cinema COMMAND test_campaign_play --cinema "${CMAKE_CURRENT_BINARY_DIR}")
        set_tests_properties(phase4_campaign_play phase4_campaign_story phase4_campaign_cinema
            PROPERTIES SKIP_RETURN_CODE 77)
        if(OW_TEST_GAME_DIR)
            set_tests_properties(phase4_campaign_play phase4_campaign_story phase4_campaign_cinema PROPERTIES
                ENVIRONMENT "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_recordings.c")
            add_executable(test_recordings
                tests/phase4/test_recordings.c
            )
            target_link_libraries(test_recordings PRIVATE ow_standalone_core ow_warnings)
            target_compile_definitions(test_recordings PRIVATE
                OW_TEST_RECORDINGS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/traces/emulated")
            if(NOT TARGET ow_renderer)
                target_sources(test_recordings PRIVATE src/renderer/ow_tex_dots.c)
            endif()
            add_test(NAME phase4_recordings COMMAND test_recordings)
            if(OW_TEST_GAME_DIR)
                set_tests_properties(phase4_recordings PROPERTIES
                    ENVIRONMENT "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
            endif()
        endif()
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_peers.c")
            add_executable(test_peers
                tests/phase4/test_peers.c
            )
            target_link_libraries(test_peers PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_peers COMMAND test_peers)
            if(OW_TEST_GAME_DIR)
                set_tests_properties(phase4_peers PROPERTIES
                    ENVIRONMENT "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
            endif()
        endif()
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_network_games.c")
            add_executable(test_network_games
                tests/phase4/test_network_games.c
            )
            target_link_libraries(test_network_games PRIVATE ow_standalone_core ow_warnings)
            target_compile_definitions(test_network_games PRIVATE
                OW_TEST_RECORDINGS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/traces/emulated")
            add_test(NAME phase4_network_games COMMAND test_network_games)
            if(OW_TEST_GAME_DIR)
                set_tests_properties(phase4_network_games PROPERTIES
                    ENVIRONMENT "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
            endif()
        endif()
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_projectiles.c")
            add_executable(test_projectiles
                tests/phase4/test_projectiles.c
            )
            target_link_libraries(test_projectiles PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_projectiles COMMAND test_projectiles)
            if(OW_TEST_GAME_DIR)
                set_tests_properties(phase4_projectiles PROPERTIES
                    ENVIRONMENT "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
            endif()
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_player_body.c")
            add_executable(test_player_body
                tests/phase4/test_player_body.c
            )
            target_link_libraries(test_player_body PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_player_body COMMAND test_player_body)
            set_tests_properties(phase4_player_body PROPERTIES SKIP_RETURN_CODE 77)
            if(OW_TEST_GAME_DIR)
                set_tests_properties(phase4_player_body PROPERTIES
                    ENVIRONMENT "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
            endif()
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_camera.c")
            add_executable(test_camera
                tests/phase4/test_camera.c
            )
            target_link_libraries(test_camera PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_camera COMMAND test_camera)
            if(OW_TEST_GAME_DIR)
                set_tests_properties(phase4_camera PROPERTIES
                    ENVIRONMENT "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
            endif()
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_target_lock.c")
            add_executable(test_target_lock
                tests/phase4/test_target_lock.c
            )
            target_link_libraries(test_target_lock PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_target_lock COMMAND test_target_lock)
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_marines.c")
            add_executable(test_marines
                tests/phase4/test_marines.c
            )
            target_link_libraries(test_marines PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_marines COMMAND test_marines)
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_hydran_squads.c")
            add_executable(test_hydran_squads
                tests/phase4/test_hydran_squads.c
            )
            target_link_libraries(test_hydran_squads PRIVATE ow_standalone_core ow_warnings)
            add_test(NAME phase4_hydran_squads COMMAND test_hydran_squads)
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_unit_actors.c")
            add_executable(test_unit_actors
                tests/phase4/test_unit_actors.c
            )
            target_link_libraries(test_unit_actors PRIVATE ow_standalone_core ow_warnings)
            target_compile_definitions(test_unit_actors PRIVATE
                OW_TEST_TRACES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/traces/original")
            add_test(NAME phase4_unit_actors COMMAND test_unit_actors)
            set(_ow_p4_actors_env "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_p4")
            if(NOT WIN32)
                list(APPEND _ow_p4_actors_env "SDL_VIDEODRIVER=offscreen" "SDL_AUDIODRIVER=dummy")
            endif()
            if(OW_TEST_GAME_DIR)
                list(APPEND _ow_p4_actors_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
            endif()
            set_tests_properties(phase4_unit_actors PROPERTIES ENVIRONMENT "${_ow_p4_actors_env}")
        endif()

        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_updater.c")
            add_executable(test_updater
                tests/phase4/test_updater.c
                src/standalone/ow_updater.c
                src/standalone/ow_release_sig.c
            )
            target_include_directories(test_updater PRIVATE
                ${CMAKE_CURRENT_SOURCE_DIR}/src
            )
            target_compile_definitions(test_updater PRIVATE
                ${_ow_p4_defs}
                OW_UPDATER_ENABLE_TEST_HOOKS=1
            )
            target_link_libraries(test_updater PRIVATE
                ow_phase3_core
                Threads::Threads
                ow_warnings
                ow_monocypher
            )
            if(TARGET ow_net)
                if(WIN32)
                    target_link_libraries(test_updater PRIVATE winhttp)
                elseif(NOT ANDROID AND CURL_FOUND AND TARGET CURL::libcurl)
                    target_link_libraries(test_updater PRIVATE CURL::libcurl)
                endif()
            endif()
            if(MINGW AND OW_MINGW_STATIC_LINK_FLAGS)
                target_link_options(test_updater PRIVATE ${OW_MINGW_STATIC_LINK_FLAGS})
            endif()
            add_test(NAME phase4_updater COMMAND test_updater)
            set_tests_properties(phase4_updater PROPERTIES
                ENVIRONMENT "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_updater"
            )
        endif()

        if(OW_STAGE2_TEST_SETUP)
            list(REMOVE_DUPLICATES OW_STAGE2_TEST_SETUP)
            foreach(_ow_s2_test_hook IN LISTS OW_STAGE2_TEST_SETUP)
                if(COMMAND "${_ow_s2_test_hook}")
                    cmake_language(CALL "${_ow_s2_test_hook}")
                elseif(EXISTS "${_ow_s2_test_hook}")
                    include("${_ow_s2_test_hook}")
                endif()
            endforeach()
        endif()
    endif()
endif()

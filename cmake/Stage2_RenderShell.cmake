# Stage 2 Track 3/5: Animated DPC+.MC Skeletons, Full 3D Scene Renderer,
# 3D Positional Audio + WebAudio Bridge, Full Interactive Shell UI & Tactical HUD.

list(APPEND OW_STAGE2_STANDALONE_SOURCES
    src/standalone/ow_skeleton.c
    src/standalone/ow_render_scene.c
    src/standalone/ow_spt_runtime.c
    src/standalone/ow_hud.c
    src/standalone/ow_cinema.c
    src/standalone/ow_shell.c
    src/standalone/ow_room_menu.c
    src/standalone/ow_audio_bridge.c
)

list(APPEND OW_STAGE2_WASM_SOURCES
    src/standalone/ow_skeleton.c
    src/standalone/ow_render_scene.c
    src/standalone/ow_spt_runtime.c
    src/standalone/ow_hud.c
    src/standalone/ow_cinema.c
    src/standalone/ow_shell.c
    src/standalone/ow_room_menu.c
    src/standalone/ow_audio_bridge.c
)

list(APPEND OW_STAGE2_DEFS
    OW_STAGE2_HAVE_RENDER_SHELL=1
)

function(ow_stage2_register_render_shell_tests)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_render_shell.c")
        add_executable(test_render_shell
            tests/phase4/test_render_shell.c
        )
        target_link_libraries(test_render_shell PRIVATE ow_standalone_core ow_warnings)
        add_test(NAME phase4_render_shell COMMAND test_render_shell)

        set(_ow_s2_rs_env
            "OW_CAPTURE_DIR=${CMAKE_BINARY_DIR}/captures_s2_rs"
            "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_s2_rs"
        )
        if(NOT WIN32)
            list(APPEND _ow_s2_rs_env
                "SDL_VIDEODRIVER=offscreen"
                "SDL_AUDIODRIVER=dummy"
            )
        endif()
        if(OW_TEST_GAME_DIR)
            list(APPEND _ow_s2_rs_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
        endif()
        set_tests_properties(phase4_render_shell PROPERTIES
            ENVIRONMENT "${_ow_s2_rs_env}"
        )
    endif()

    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_owres_spt_hud.c")
        add_executable(test_owres_spt_hud
            tests/phase4/test_owres_spt_hud.c
        )
        target_link_libraries(test_owres_spt_hud PRIVATE ow_standalone_core ow_warnings)
        add_test(NAME phase4_owres_spt_hud COMMAND test_owres_spt_hud)

        set(_ow_item7_env
            "OW_CAPTURE_DIR=${CMAKE_BINARY_DIR}/captures_item7"
            "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_item7"
        )
        if(NOT WIN32)
            list(APPEND _ow_item7_env
                "SDL_VIDEODRIVER=offscreen"
                "SDL_AUDIODRIVER=dummy"
            )
        endif()
        if(OW_TEST_GAME_DIR)
            list(APPEND _ow_item7_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
        endif()
        set_tests_properties(phase4_owres_spt_hud PROPERTIES
            ENVIRONMENT "${_ow_item7_env}"
        )
    endif()

    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_controls.c")
        add_executable(test_controls tests/phase4/test_controls.c)
        target_link_libraries(test_controls PRIVATE ow_standalone_core ow_warnings)
        add_test(NAME phase4_controls COMMAND test_controls)
        # It writes the settings, but not over anybody's own.
        set(_ow_controls_env "OW_CONFIG_DIR=${CMAKE_BINARY_DIR}/test_tmp_controls")
        if(OW_TEST_GAME_DIR)
            list(APPEND _ow_controls_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
        endif()
        set_tests_properties(phase4_controls PROPERTIES ENVIRONMENT "${_ow_controls_env}")
    endif()
endfunction()

list(APPEND OW_STAGE2_TEST_SETUP ow_stage2_register_render_shell_tests)

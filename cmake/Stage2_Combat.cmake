# Stage 2 Wave 1 Track 1/5: Combat, 40 Weapons, 5 Marine Suits, Jetpack/Glider/Fall
# Physics, Pickups, and All 6 Multiplayer Rulesets.

list(APPEND OW_STAGE2_STANDALONE_SOURCES
    src/standalone/ow_weapons_table.c
    src/standalone/ow_combat.c
)

list(APPEND OW_STAGE2_WASM_SOURCES
    src/standalone/ow_weapons_table.c
    src/standalone/ow_combat.c
)

list(APPEND OW_STAGE2_DEFS
    OW_STAGE2_HAVE_COMBAT=1
)

function(ow_stage2_register_combat_tests)
    if(EXISTS "${CMAKE_SOURCE_DIR}/tests/phase4/test_combat_parity.c")
        add_executable(test_combat_parity
            tests/phase4/test_combat_parity.c
        )
        target_link_libraries(test_combat_parity PRIVATE ow_standalone_core ow_warnings)
        add_test(NAME phase4_combat_parity COMMAND test_combat_parity)
        set(_ow_combat_test_env
            "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_p4"
        )
        if(NOT WIN32)
            list(APPEND _ow_combat_test_env
                "SDL_VIDEODRIVER=offscreen"
                "SDL_AUDIODRIVER=dummy"
            )
        endif()
        if(OW_TEST_GAME_DIR)
            list(APPEND _ow_combat_test_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
        endif()
        set_tests_properties(phase4_combat_parity PROPERTIES
            ENVIRONMENT "${_ow_combat_test_env}"
        )
    endif()
endfunction()

list(APPEND OW_STAGE2_TEST_SETUP ow_stage2_register_combat_tests)

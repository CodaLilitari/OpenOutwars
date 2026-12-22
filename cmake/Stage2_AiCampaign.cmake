# OpenOutwars Stage 2 Wave 1 Track 2/5: AI, World Raycaster, Hazards/Destructibles
# & Campaign Progression (`parity-ai-campaign`).

list(APPEND OW_STAGE2_STANDALONE_SOURCES
    src/standalone/ow_raycast.c
    src/standalone/ow_ai.c
    src/standalone/ow_campaign.c
)

list(APPEND OW_STAGE2_WASM_SOURCES
    src/standalone/ow_raycast.c
    src/standalone/ow_ai.c
    src/standalone/ow_campaign.c
)

list(APPEND OW_STAGE2_DEFS
    OW_STAGE2_HAVE_AI_CAMPAIGN=1
)

function(ow_stage2_register_ai_campaign_tests)
    if(EXISTS "${CMAKE_SOURCE_DIR}/tests/phase4/test_ai_campaign_all_missions.c")
        add_executable(test_ai_campaign_all_missions
            tests/phase4/test_ai_campaign_all_missions.c
        )
        target_link_libraries(test_ai_campaign_all_missions PRIVATE
            ow_standalone_core
            ow_warnings
        )
        add_test(NAME phase4_ai_campaign COMMAND test_ai_campaign_all_missions)

        set(_ow_s2_ai_env
            "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_p4"
        )
        if(NOT WIN32)
            list(APPEND _ow_s2_ai_env
                "SDL_VIDEODRIVER=offscreen"
                "SDL_AUDIODRIVER=dummy"
            )
        endif()
        if(OW_TEST_GAME_DIR)
            list(APPEND _ow_s2_ai_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
        endif()
        if(OW_TEST_FAN_DIR)
            list(APPEND _ow_s2_ai_env "OW_TEST_FAN_DIR=${OW_TEST_FAN_DIR}")
        elseif(DEFINED ENV{OW_TEST_FAN_DIR})
            list(APPEND _ow_s2_ai_env "OW_TEST_FAN_DIR=$ENV{OW_TEST_FAN_DIR}")
        endif()
        set_tests_properties(phase4_ai_campaign PROPERTIES
            ENVIRONMENT "${_ow_s2_ai_env}"
        )

        add_executable(test_squads tests/phase4/test_squads.c)
        target_link_libraries(test_squads PRIVATE ow_standalone_core ow_warnings)
        add_test(NAME phase4_squads COMMAND test_squads)
        set_tests_properties(phase4_squads PROPERTIES
            ENVIRONMENT "${_ow_s2_ai_env}"
        )
    endif()
endfunction()

list(APPEND OW_STAGE2_TEST_SETUP ow_stage2_register_ai_campaign_tests)

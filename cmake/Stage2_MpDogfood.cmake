# OpenOutwars Stage 2 Wave 1 Track 4: Authoritative OWP2 Multiplayer Protocol,
# Dropzone Lobby Client (Native & WASM), & Automated Sync CTest Suite.

list(APPEND OW_STAGE2_STANDALONE_SOURCES
    src/standalone/ow_net_proto.c
    src/standalone/ow_net_session.c
    src/standalone/ow_lobby_client.c
)

list(APPEND OW_STAGE2_WASM_SOURCES
    src/standalone/ow_net_proto.c
    src/standalone/ow_net_session.c
    src/standalone/ow_lobby_client.c
    src/wasm/ow_wasm_mp.c
)

list(APPEND OW_STAGE2_WASM_EXPORTS
    _ow_wasm_mp_get_roster_json
    _ow_wasm_mp_get_chat_json
    _ow_wasm_mp_connect_dropzone
    _ow_wasm_mp_disconnect
    _ow_wasm_mp_load_net_mission
    _ow_wasm_mp_get_stats_json
)

list(APPEND OW_STAGE2_DEFS
    OW_STAGE2_HAVE_MP_PROTO=1
)

if(NOT EMSCRIPTEN)
    find_package(Threads QUIET)
    if(TARGET Threads::Threads)
        list(APPEND OW_STAGE2_EXTRA_LIBS Threads::Threads)
    endif()

    if(WIN32)
        list(APPEND OW_STAGE2_EXTRA_LIBS ws2_32)
    elseif(NOT ANDROID)
        find_package(CURL QUIET)
        if(CURL_FOUND AND TARGET CURL::libcurl)
            list(APPEND OW_STAGE2_DEFS OW_HAVE_CURL=1)
            list(APPEND OW_STAGE2_EXTRA_LIBS CURL::libcurl)
        endif()
    endif()
endif()

function(ow_stage2_register_mp_dogfood_tests)
    if(EXISTS "${CMAKE_SOURCE_DIR}/tests/phase4/test_mp_sync.c")
        add_executable(test_mp_sync
            tests/phase4/test_mp_sync.c
        )
        target_link_libraries(test_mp_sync PRIVATE
            ow_standalone_core
            ow_warnings
        )
        add_test(NAME phase4_mp_sync COMMAND test_mp_sync)
        set(_ow_mp_test_env
            "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_mp"
            "OW_ICE_SERVERS="
        )
        if(NOT WIN32)
            list(APPEND _ow_mp_test_env
                "SDL_VIDEODRIVER=offscreen"
                "SDL_AUDIODRIVER=dummy"
            )
        endif()
        if(OW_TEST_GAME_DIR)
            list(APPEND _ow_mp_test_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
        endif()
        set_tests_properties(phase4_mp_sync PROPERTIES
            ENVIRONMENT "${_ow_mp_test_env}"
        )
    endif()
endfunction()

list(APPEND OW_STAGE2_TEST_SETUP ow_stage2_register_mp_dogfood_tests)

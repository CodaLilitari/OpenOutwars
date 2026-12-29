# Network games: the waiting room and the session, the lobby's client (native and
# WebAssembly), and their tests. The game itself is ow_peers.c.

list(APPEND OW_STAGE2_STANDALONE_SOURCES
    src/standalone/ow_json.c
    src/standalone/ow_net_proto.c
    src/standalone/ow_net_session.c
    src/standalone/ow_lobby_client.c
    src/standalone/ow_lobby_relay.c
)

list(APPEND OW_STAGE2_WASM_SOURCES
    src/standalone/ow_json.c
    src/standalone/ow_net_proto.c
    src/standalone/ow_net_session.c
    src/standalone/ow_lobby_client.c
    src/standalone/ow_lobby_relay.c
    src/wasm/ow_wasm_mp.c
)

list(APPEND OW_STAGE2_WASM_EXPORTS
    _ow_wasm_net_connect
    _ow_wasm_net_disconnect
    _ow_wasm_net_json
    _ow_wasm_net_ready
    _ow_wasm_net_say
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
    set(_ow_net_tests lobby_client)
    if(TARGET ow_net)
        list(APPEND _ow_net_tests net_session game_net room_menu)
    endif()
    set(_ow_net_env
        "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_mp"
        "OW_CONFIG_DIR=${CMAKE_BINARY_DIR}/test_tmp_mp/config"
        "OW_ICE_SERVERS="
    )
    if(OW_TEST_GAME_DIR)
        list(APPEND _ow_net_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
    endif()
    foreach(_ow_test ${_ow_net_tests})
        add_executable(test_${_ow_test} tests/phase4/test_${_ow_test}.c)
        target_link_libraries(test_${_ow_test} PRIVATE ow_standalone_core ow_warnings)
        add_test(NAME phase4_${_ow_test} COMMAND test_${_ow_test})
        set_tests_properties(phase4_${_ow_test} PROPERTIES ENVIRONMENT "${_ow_net_env}")
    endforeach()
    # The browser's transport, with a stand-in for Emscripten's header
    if(NOT MSVC AND TARGET ow_net)
        add_executable(test_wasm_net tests/phase4/test_wasm_net.c src/net/ow_net_none.c)
        target_include_directories(test_wasm_net PRIVATE tests/phase4/no_browser src)
        target_link_libraries(test_wasm_net PRIVATE ow_warnings)
        add_test(NAME phase4_wasm_net COMMAND test_wasm_net)
    endif()
endfunction()

list(APPEND OW_STAGE2_TEST_SETUP ow_stage2_register_mp_dogfood_tests)

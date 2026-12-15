# Milestone 3E-2: Unified Phase 3 Bridge (ow_phase3_static + libow_phase3.so / ow_phase3.dll)
# and Pure-ABI End-to-End Dynamic Loader Test (test_phase3_e2e).

if(OW_ENABLE_PHASE3_SHARED)
    set(_ow_bridge_defs "")
    set(_ow_bridge_libs ow_phase3_core)

    if(TARGET ow_renderer)
        list(APPEND _ow_bridge_defs OW_BRIDGE_HAVE_RENDERER=1)
        list(APPEND _ow_bridge_libs ow_renderer)
    else()
        list(APPEND _ow_bridge_defs OW_BRIDGE_HAVE_RENDERER=0)
    endif()

    if(TARGET ow_input)
        list(APPEND _ow_bridge_defs OW_BRIDGE_HAVE_INPUT=1)
        list(APPEND _ow_bridge_libs ow_input)
    else()
        list(APPEND _ow_bridge_defs OW_BRIDGE_HAVE_INPUT=0)
    endif()

    if(TARGET ow_audio)
        list(APPEND _ow_bridge_defs OW_BRIDGE_HAVE_AUDIO=1)
        list(APPEND _ow_bridge_libs ow_audio)
    else()
        list(APPEND _ow_bridge_defs OW_BRIDGE_HAVE_AUDIO=0)
    endif()

    if(TARGET ow_net)
        list(APPEND _ow_bridge_defs OW_BRIDGE_HAVE_NET=1)
        list(APPEND _ow_bridge_libs ow_net)
    else()
        list(APPEND _ow_bridge_defs OW_BRIDGE_HAVE_NET=0)
    endif()

    # Phase 4 static bundle (all modernized subsystems + bridge).
    add_library(ow_phase3_static STATIC
        src/phase3/ow_phase3_bridge.c
    )
    target_include_directories(ow_phase3_static PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_compile_definitions(ow_phase3_static PRIVATE ${_ow_bridge_defs})
    target_link_libraries(ow_phase3_static
        PUBLIC  ${_ow_bridge_libs}
        PRIVATE ow_warnings
    )

    # Phase 2 runtime bridge shared library: libow_phase3.so (POSIX) / ow_phase3.dll (Win32).
    add_library(ow_phase3 SHARED
        src/phase3/ow_phase3_bridge.c
    )
    target_include_directories(ow_phase3 PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_compile_definitions(ow_phase3 PRIVATE
        OW_PHASE3_BUILD_DLL=1
        ${_ow_bridge_defs}
    )
    target_link_libraries(ow_phase3
        PRIVATE ${_ow_bridge_libs} ow_warnings
    )
    set_target_properties(ow_phase3 PROPERTIES
        C_VISIBILITY_PRESET   hidden
        CXX_VISIBILITY_PRESET hidden
    )
    if(UNIX AND NOT APPLE)
        target_link_options(ow_phase3 PRIVATE -Wl,--exclude-libs,ALL)
    endif()
    if(WIN32)
        # Ensure output filename is literally ow_phase3.dll on MSVC and MinGW alike.
        set_target_properties(ow_phase3 PROPERTIES PREFIX "")
    endif()

    if(OW_ENABLE_TESTS)
        # Pure-ABI consumer test: NEVER links ow_phase3; loads it dynamically via
        # dlopen / LoadLibraryA using ONLY src/phase3/ow_phase3_abi.h!
        add_executable(test_phase3_e2e
            tests/phase3/test_phase3_e2e.c
        )
        target_include_directories(test_phase3_e2e PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src
        )
        set(_ow_e2e_defs "")
        if(TARGET ow_renderer)
            list(APPEND _ow_e2e_defs OW_E2E_HAVE_RENDERER=1)
            if(OW_ENABLE_SDL3GPU AND (OW_SDL3GPU_HAVE_SPIRV OR OW_SDL3GPU_HAVE_DXIL))
                list(APPEND _ow_e2e_defs OW_E2E_HAVE_SDL3GPU=1)
            else()
                list(APPEND _ow_e2e_defs OW_E2E_HAVE_SDL3GPU=0)
            endif()
        else()
            list(APPEND _ow_e2e_defs OW_E2E_HAVE_RENDERER=0 OW_E2E_HAVE_SDL3GPU=0)
        endif()
        if(TARGET ow_input)
            list(APPEND _ow_e2e_defs OW_E2E_HAVE_INPUT=1)
        else()
            list(APPEND _ow_e2e_defs OW_E2E_HAVE_INPUT=0)
        endif()
        if(TARGET ow_audio)
            list(APPEND _ow_e2e_defs OW_E2E_HAVE_AUDIO=1)
        else()
            list(APPEND _ow_e2e_defs OW_E2E_HAVE_AUDIO=0)
        endif()
        if(TARGET ow_net)
            list(APPEND _ow_e2e_defs OW_E2E_HAVE_NET=1)
            if(OW_ENABLE_WEBRTC)
                list(APPEND _ow_e2e_defs OW_E2E_HAVE_WEBRTC=1)
            else()
                list(APPEND _ow_e2e_defs OW_E2E_HAVE_WEBRTC=0)
            endif()
        else()
            list(APPEND _ow_e2e_defs OW_E2E_HAVE_NET=0 OW_E2E_HAVE_WEBRTC=0)
        endif()
        target_compile_definitions(test_phase3_e2e PRIVATE ${_ow_e2e_defs})
        target_link_libraries(test_phase3_e2e PRIVATE ow_warnings)
        if(UNIX)
            target_link_libraries(test_phase3_e2e PRIVATE ${CMAKE_DL_LIBS} m)
        endif()
        add_dependencies(test_phase3_e2e ow_phase3)

        add_test(NAME phase3_e2e COMMAND test_phase3_e2e)
        set(_ow_3e_env
            "OW_PHASE3_LIB=$<TARGET_FILE:ow_phase3>"
            "OW_CAPTURE_DIR=${CMAKE_BINARY_DIR}/captures"
            "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_3e"
        )
        if(NOT WIN32)
            list(APPEND _ow_3e_env
                "SDL_VIDEODRIVER=offscreen"
                "SDL_AUDIODRIVER=dummy"
            )
        endif()
        if(OW_TEST_GAME_DIR)
            list(APPEND _ow_3e_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
        endif()
        set_tests_properties(phase3_e2e PROPERTIES
            ENVIRONMENT "${_ow_3e_env}"
        )
    endif()
endif()

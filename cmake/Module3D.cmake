# Milestone 3D: Layered Networking
# (`none`, `loopback`, DirectPlay bridge, `libdatachannel` WebRTC,
#  serverless LAN/HTTP signaling, and HTTP custom `.MIS` downloader).

option(OW_ENABLE_NET        "Enable Phase 3 networking subsystem (Milestone 3D)"       ON)
option(OW_ENABLE_NET_WEBRTC "Enable libdatachannel WebRTC backend by default in 3D"    ON)

if(OW_ENABLE_NET)
    # Module3D defaults OW_ENABLE_WEBRTC to ON unless explicitly disabled.
    if(NOT OW_MODULE3D_WEBRTC_INIT)
        set(OW_MODULE3D_WEBRTC_INIT ON CACHE INTERNAL "Module3D applied default OW_ENABLE_WEBRTC")
        if(OW_ENABLE_NET_WEBRTC AND NOT OW_ENABLE_WEBRTC)
            set(OW_ENABLE_WEBRTC ON CACHE BOOL "Enable libdatachannel WebRTC transport (Milestone 3D)" FORCE)
        endif()
    endif()

    if(OW_ENABLE_WEBRTC)
        if(NOT TARGET LibDataChannel::LibDataChannelStatic
           AND NOT TARGET LibDataChannel::LibDataChannel
           AND NOT TARGET datachannel-static
           AND NOT TARGET datachannel)
            include(cmake/FetchDeps.cmake)
        endif()
    endif()

    # Third-party C deps inside libdatachannel (libjuice, usrsctp) require POSIX/GNU
    # declarations when the parent project sets CMAKE_C_EXTENSIONS=OFF (-std=c11).
    foreach(_ldc_c_target juice-static juice usrsctp)
        if(TARGET ${_ldc_c_target})
            set_target_properties(${_ldc_c_target} PROPERTIES C_EXTENSIONS ON)
            if(UNIX AND NOT APPLE)
                target_compile_definitions(${_ldc_c_target} PRIVATE _GNU_SOURCE)
            endif()
        endif()
    endforeach()

    find_package(Threads REQUIRED)
    if(NOT WIN32)
        find_package(CURL REQUIRED)
    endif()

    add_library(ow_net STATIC
        src/net/ow_net_none.c
        src/net/ow_net_loopback.c
        src/net/ow_net_dplay_bridge.c
        src/net/ow_net_lan_signal.c
        src/net/ow_net_http.c
        src/net/ow_net_webrtc.cpp
    )
    target_include_directories(ow_net PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(ow_net PUBLIC
        ow_sha256
        Threads::Threads
    )
    target_link_libraries(ow_net PRIVATE
        ow_warnings
    )

    if(WIN32)
        target_link_libraries(ow_net PRIVATE ws2_32 winhttp)
    else()
        target_link_libraries(ow_net PRIVATE CURL::libcurl)
    endif()

    if(OW_ENABLE_WEBRTC)
        set(_ow_ldc_target "")
        if(TARGET LibDataChannel::LibDataChannelStatic)
            set(_ow_ldc_target LibDataChannel::LibDataChannelStatic)
        elseif(TARGET datachannel-static)
            set(_ow_ldc_target datachannel-static)
        elseif(TARGET LibDataChannel::LibDataChannel)
            set(_ow_ldc_target LibDataChannel::LibDataChannel)
        elseif(TARGET datachannel)
            set(_ow_ldc_target datachannel)
        else()
            message(FATAL_ERROR "OW_ENABLE_WEBRTC=ON but no libdatachannel target was found")
        endif()
        target_compile_definitions(ow_net PUBLIC OW_HAVE_WEBRTC=1)
        target_link_libraries(ow_net PRIVATE ${_ow_ldc_target})
    else()
        target_compile_definitions(ow_net PUBLIC OW_HAVE_WEBRTC=0)
    endif()

    if(OW_ENABLE_TESTS)
        add_executable(test_net_transports
            tests/phase3/test_net_transports.c
        )
        target_link_libraries(test_net_transports PRIVATE
            ow_net
            ow_phase3_core
            ow_warnings
        )
        add_test(NAME phase3_net_transports COMMAND test_net_transports)
        if(OW_TEST_GAME_DIR)
            set_tests_properties(phase3_net_transports PROPERTIES
                ENVIRONMENT "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}"
            )
        endif()
    endif()
endif()

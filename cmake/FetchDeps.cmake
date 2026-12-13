# Pinned upstream dependencies for OpenOutwars Phase 3.
#
# All FetchContent downloads stay strictly inside CMAKE_BINARY_DIR/_deps
# (never inside the git worktree) and system libraries are preferred on Linux.

include_guard(GLOBAL)
include(FetchContent)

# Pinned tags/commits verified against upstream repositories (2026-12-13).
set(OW_SDL3_GIT_REPO            "https://github.com/libsdl-org/SDL.git"                   CACHE STRING "")
set(OW_SDL3_GIT_TAG             "release-3.4.22"                                          CACHE STRING "")

set(OW_LIBDATACHANNEL_GIT_REPO  "https://github.com/paullouisageneau/libdatachannel.git"  CACHE STRING "")
set(OW_LIBDATACHANNEL_GIT_TAG   "v0.25.0"                                                 CACHE STRING "")

set(OW_MBEDTLS_URL              "https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.5/mbedtls-3.6.5.tar.bz2" CACHE STRING "")

set(OW_STB_GIT_REPO             "https://github.com/nothings/stb.git"                     CACHE STRING "")
set(OW_STB_GIT_TAG              "21866938dc8288aec83f31bb02e655a0d3847cd7"                CACHE STRING "")

set(OW_GLAD_GIT_REPO            "https://github.com/Dav1dde/glad.git"                     CACHE STRING "")
set(OW_GLAD_GIT_TAG             "v2.0.8"                                                  CACHE STRING "")

set(OW_SHADERCROSS_GIT_REPO     "https://github.com/libsdl-org/SDL_shadercross.git"       CACHE STRING "")
set(OW_SHADERCROSS_GIT_TAG      "2397ead46af80e99ee859d07738b06075d93f930"                CACHE STRING "")

option(OW_FETCH_SDL3            "Fetch SDL3 from GitHub if system SDL3 is not found"      ON)
option(OW_FETCH_STB             "Fetch stb headers when system libpng/vorbis is absent"   OFF)
option(OW_FETCH_GLAD            "Fetch glad GL loader when renderer is enabled"           OFF)
option(OW_FETCH_SHADERCROSS     "Fetch SDL_shadercross when SDL3 GPU backend is enabled"  OFF)

# ---------------------------------------------------------------------------
# 1. SDL3 (system package first, static FetchContent fallback on Windows)
# ---------------------------------------------------------------------------
set(OW_SDL3_TARGET "")
if(OW_ENABLE_RENDERER OR OW_ENABLE_SDL3GPU OR OW_ENABLE_INPUT OR OW_ENABLE_AUDIO)
    find_package(SDL3 QUIET)
    if(TARGET SDL3::SDL3)
        set(OW_SDL3_TARGET SDL3::SDL3)
    elseif(TARGET SDL3::SDL3-static)
        set(OW_SDL3_TARGET SDL3::SDL3-static)
    else()
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(SDL3_PKG QUIET IMPORTED_TARGET sdl3)
            if(TARGET PkgConfig::SDL3_PKG)
                set(OW_SDL3_TARGET PkgConfig::SDL3_PKG)
            endif()
        endif()
    endif()

    if(NOT OW_SDL3_TARGET)
        if(OW_FETCH_SDL3)
            set(SDL_SHARED       OFF CACHE BOOL "" FORCE)
            set(SDL_STATIC       ON  CACHE BOOL "" FORCE)
            set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
            set(SDL_TESTS        OFF CACHE BOOL "" FORCE)
            set(SDL_EXAMPLES     OFF CACHE BOOL "" FORCE)
            FetchContent_Declare(SDL3
                GIT_REPOSITORY ${OW_SDL3_GIT_REPO}
                GIT_TAG        ${OW_SDL3_GIT_TAG}
                GIT_SHALLOW    TRUE
            )
            FetchContent_MakeAvailable(SDL3)
            if(TARGET SDL3::SDL3-static)
                set(OW_SDL3_TARGET SDL3::SDL3-static)
            elseif(TARGET SDL3::SDL3)
                set(OW_SDL3_TARGET SDL3::SDL3)
            endif()
        else()
            message(FATAL_ERROR "SDL3 not found and OW_FETCH_SDL3=OFF")
        endif()
    endif()
endif()

# ---------------------------------------------------------------------------
# 2. PNG & Vorbis detection + automatic stb fallback (for self-contained Win32)
# ---------------------------------------------------------------------------
set(OW_USE_SYSTEM_PNG 0)
set(OW_USE_SYSTEM_VORBISFILE 0)
set(OW_NEED_STB_IMAGE 0)
set(OW_NEED_STB_VORBIS 0)
set(OW_VORBISFILE_TARGET "")
set(OW_VORBISFILE_INC_DIR "")

if(OW_ENABLE_RENDERER)
    find_package(PNG QUIET)
    if(PNG_FOUND AND TARGET PNG::PNG)
        set(OW_USE_SYSTEM_PNG 1)
    else()
        set(OW_NEED_STB_IMAGE 1)
    endif()
endif()

if(OW_ENABLE_AUDIO)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(OW_VORBISFILE QUIET IMPORTED_TARGET vorbisfile)
    endif()
    if(TARGET PkgConfig::OW_VORBISFILE)
        set(OW_USE_SYSTEM_VORBISFILE 1)
        set(OW_VORBISFILE_TARGET PkgConfig::OW_VORBISFILE)
    else()
        find_library(OW_VORBISFILE_LIB vorbisfile)
        find_path(OW_VORBISFILE_INC vorbis/vorbisfile.h)
        if(OW_VORBISFILE_LIB AND OW_VORBISFILE_INC)
            set(OW_USE_SYSTEM_VORBISFILE 1)
            set(OW_VORBISFILE_TARGET ${OW_VORBISFILE_LIB})
            set(OW_VORBISFILE_INC_DIR ${OW_VORBISFILE_INC})
        else()
            set(OW_NEED_STB_VORBIS 1)
        endif()
    endif()
endif()

if(OW_FETCH_STB OR OW_NEED_STB_IMAGE OR OW_NEED_STB_VORBIS)
    FetchContent_Declare(ow_stb
        GIT_REPOSITORY ${OW_STB_GIT_REPO}
        GIT_TAG        ${OW_STB_GIT_TAG}
    )
    FetchContent_MakeAvailable(ow_stb)

    if(NOT TARGET ow_stb_impl)
        add_library(ow_stb_impl STATIC
            ${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/ow_stb_impl.c
        )
        target_include_directories(ow_stb_impl PUBLIC
            ${ow_stb_SOURCE_DIR}
        )
        target_compile_definitions(ow_stb_impl PRIVATE
            OW_HAVE_STB_IMAGE=${OW_NEED_STB_IMAGE}
            OW_HAVE_STB_VORBIS=${OW_NEED_STB_VORBIS}
        )
        if(MSVC)
            target_compile_definitions(ow_stb_impl PRIVATE _CRT_SECURE_NO_WARNINGS)
        endif()
    endif()
endif()

if(OW_FETCH_GLAD AND OW_ENABLE_RENDERER)
    FetchContent_Declare(ow_glad
        GIT_REPOSITORY ${OW_GLAD_GIT_REPO}
        GIT_TAG        ${OW_GLAD_GIT_TAG}
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(ow_glad)
endif()

# ---------------------------------------------------------------------------
# 3. libdatachannel WebRTC (system OpenSSL if found, else self-contained MbedTLS)
# ---------------------------------------------------------------------------
if(OW_ENABLE_NET AND OW_ENABLE_WEBRTC)
    find_package(LibDataChannel QUIET)
    if(NOT LibDataChannel_FOUND)
        find_package(OpenSSL QUIET)
        if(NOT OpenSSL_FOUND)
            # Self-contained pure-C TLS backend for Windows/CI without OpenSSL.
            set(ENABLE_TESTING              OFF CACHE BOOL "" FORCE)
            set(ENABLE_PROGRAMS             OFF CACHE BOOL "" FORCE)
            set(USE_SHARED_MBEDTLS_LIBRARY  OFF CACHE BOOL "" FORCE)
            set(USE_STATIC_MBEDTLS_LIBRARY  ON  CACHE BOOL "" FORCE)
            set(MBEDTLS_FATAL_WARNINGS      OFF CACHE BOOL "" FORCE)
            FetchContent_Declare(mbedtls
                URL ${OW_MBEDTLS_URL}
                DOWNLOAD_EXTRACT_TIMESTAMP TRUE
            )
            FetchContent_MakeAvailable(mbedtls)

            foreach(_mt mbedtls mbedx509 mbedcrypto)
                if(TARGET ${_mt})
                    target_compile_definitions(${_mt} PUBLIC MBEDTLS_SSL_DTLS_SRTP=1)
                endif()
            endforeach()

            if(NOT TARGET MbedTLS::MbedTLS)
                add_library(MbedTLS::MbedTLS INTERFACE IMPORTED GLOBAL)
                set(_ow_mbed_libs mbedtls mbedx509 mbedcrypto)
                if(WIN32)
                    list(APPEND _ow_mbed_libs bcrypt)
                endif()
                set_target_properties(MbedTLS::MbedTLS PROPERTIES
                    INTERFACE_LINK_LIBRARIES "$<BUILD_INTERFACE:${_ow_mbed_libs}>"
                )
            endif()
            set(USE_MBEDTLS ON CACHE BOOL "" FORCE)
        endif()

        set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
        set(NO_EXAMPLES       ON  CACHE BOOL "" FORCE)
        set(NO_TESTS          ON  CACHE BOOL "" FORCE)
        set(NO_MEDIA          ON  CACHE BOOL "" FORCE)
        set(NO_WEBSOCKET      OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(libdatachannel
            GIT_REPOSITORY ${OW_LIBDATACHANNEL_GIT_REPO}
            GIT_TAG        ${OW_LIBDATACHANNEL_GIT_TAG}
            GIT_SHALLOW    TRUE
        )
        FetchContent_MakeAvailable(libdatachannel)
    endif()
endif()

if(OW_FETCH_SHADERCROSS AND OW_ENABLE_SDL3GPU)
    FetchContent_Declare(ow_shadercross
        GIT_REPOSITORY ${OW_SHADERCROSS_GIT_REPO}
        GIT_TAG        ${OW_SHADERCROSS_GIT_TAG}
    )
    FetchContent_MakeAvailable(ow_shadercross)
endif()

# Pinned upstream dependencies for OpenOutwars Phase 3.
#
# All FetchContent downloads stay strictly inside CMAKE_BINARY_DIR/_deps
# (never inside the git worktree) and are gated behind subsystem options so
# Milestone 3A builds completely offline without network access.

include(FetchContent)

# Pinned tags/commits verified against upstream repositories (2026-12-13).
set(OW_SDL3_GIT_REPO            "https://github.com/libsdl-org/SDL.git"                   CACHE STRING "")
set(OW_SDL3_GIT_TAG             "release-3.4.22"                                          CACHE STRING "")

set(OW_LIBDATACHANNEL_GIT_REPO  "https://github.com/paullouisageneau/libdatachannel.git"  CACHE STRING "")
set(OW_LIBDATACHANNEL_GIT_TAG   "v0.25.0"                                                 CACHE STRING "")

set(OW_STB_GIT_REPO             "https://github.com/nothings/stb.git"                     CACHE STRING "")
set(OW_STB_GIT_TAG              "21866938dc8288aec83f31bb02e655a0d3847cd7"                CACHE STRING "")

set(OW_GLAD_GIT_REPO            "https://github.com/Dav1dde/glad.git"                     CACHE STRING "")
set(OW_GLAD_GIT_TAG             "v2.0.8"                                                  CACHE STRING "")

set(OW_SHADERCROSS_GIT_REPO     "https://github.com/libsdl-org/SDL_shadercross.git"       CACHE STRING "")
set(OW_SHADERCROSS_GIT_TAG      "2397ead46af80e99ee859d07738b06075d93f930"                CACHE STRING "")

option(OW_FETCH_SDL3            "Fetch SDL3 from GitHub if system SDL3 is not found"      ON)
option(OW_FETCH_STB             "Fetch stb headers when renderer/audio is enabled"        OFF)
option(OW_FETCH_GLAD            "Fetch glad GL loader when renderer is enabled"           OFF)
option(OW_FETCH_SHADERCROSS     "Fetch SDL_shadercross when SDL3 GPU backend is enabled"  OFF)

# Helper: locate system SDL3 first, else FetchContent when any SDL3 consumer is enabled.
if(OW_ENABLE_RENDERER OR OW_ENABLE_SDL3GPU OR OW_ENABLE_INPUT OR OW_ENABLE_AUDIO)
    find_package(SDL3 QUIET)
    if(NOT SDL3_FOUND)
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(SDL3_PKG QUIET IMPORTED_TARGET sdl3)
        endif()
    endif()
    if(NOT SDL3_FOUND AND NOT TARGET PkgConfig::SDL3_PKG)
        if(OW_FETCH_SDL3)
            set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
            set(SDL_TESTS OFF CACHE BOOL "" FORCE)
            set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
            FetchContent_Declare(SDL3
                GIT_REPOSITORY ${OW_SDL3_GIT_REPO}
                GIT_TAG        ${OW_SDL3_GIT_TAG}
                GIT_SHALLOW    TRUE
            )
            FetchContent_MakeAvailable(SDL3)
        else()
            message(FATAL_ERROR "SDL3 not found and OW_FETCH_SDL3=OFF")
        endif()
    endif()
endif()

if(OW_FETCH_STB AND (OW_ENABLE_RENDERER OR OW_ENABLE_AUDIO))
    FetchContent_Declare(ow_stb
        GIT_REPOSITORY ${OW_STB_GIT_REPO}
        GIT_TAG        ${OW_STB_GIT_TAG}
    )
    FetchContent_MakeAvailable(ow_stb)
endif()

if(OW_FETCH_GLAD AND OW_ENABLE_RENDERER)
    FetchContent_Declare(ow_glad
        GIT_REPOSITORY ${OW_GLAD_GIT_REPO}
        GIT_TAG        ${OW_GLAD_GIT_TAG}
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(ow_glad)
endif()

if(OW_ENABLE_WEBRTC)
    find_package(LibDataChannel QUIET)
    if(NOT LibDataChannel_FOUND)
        set(NO_EXAMPLES ON CACHE BOOL "" FORCE)
        set(NO_TESTS ON CACHE BOOL "" FORCE)
        set(NO_MEDIA ON CACHE BOOL "" FORCE)
        set(NO_WEBSOCKET OFF CACHE BOOL "" FORCE)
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

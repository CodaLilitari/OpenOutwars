cmake_minimum_required(VERSION 3.22)

project(OpenOutwarsAndroid
    DESCRIPTION "OpenOutwars Android SDL3 + OpenGL ES 3.0 NDK build"
    LANGUAGES C CXX
)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(OW_REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../../../../.." ABSOLUTE)

# The client's version, from Gradle's owVersionName (android/app/build.gradle).
set(OW_CLIENT_VERSION "" CACHE STRING "OpenOutwars client release version (SemVer)")
if(OW_CLIENT_VERSION STREQUAL "")
    message(FATAL_ERROR "Pass -DOW_CLIENT_VERSION=<version>, as android/app/build.gradle does.")
endif()

# Warning helper for our own C11 code (never applied to SDL3 or stb).
add_library(ow_android_warnings INTERFACE)
target_compile_options(ow_android_warnings INTERFACE
    -Wall -Wextra -Wpedantic -Werror
)

# ---------------------------------------------------------------------------
# 1. Pinned SDL3 (shared libSDL3.so loaded by SDLActivity) & stb headers
# ---------------------------------------------------------------------------
include(FetchContent)

set(OW_SDL3_SOURCE_DIR "" CACHE PATH "Pre-cloned SDL3 source tree")
set(OW_STB_SOURCE_DIR  "" CACHE PATH "Pre-cloned stb source tree")

set(SDL_SHARED       ON  CACHE BOOL "" FORCE)
set(SDL_STATIC       OFF CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS        OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES     OFF CACHE BOOL "" FORCE)

if(OW_SDL3_SOURCE_DIR AND EXISTS "${OW_SDL3_SOURCE_DIR}/CMakeLists.txt")
    add_subdirectory("${OW_SDL3_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/sdl3-build" EXCLUDE_FROM_ALL)
else()
    FetchContent_Declare(SDL3
        GIT_REPOSITORY "https://github.com/libsdl-org/SDL.git"
        GIT_TAG        "release-3.4.22"
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(SDL3)
endif()

if(TARGET SDL3::SDL3-shared)
    set(OW_SDL3_TARGET SDL3::SDL3-shared)
elseif(TARGET SDL3::SDL3)
    set(OW_SDL3_TARGET SDL3::SDL3)
else()
    message(FATAL_ERROR "SDL3 shared target not available for Android build")
endif()

if(NOT (OW_STB_SOURCE_DIR AND EXISTS "${OW_STB_SOURCE_DIR}/stb_image.h"))
    FetchContent_Declare(ow_stb
        GIT_REPOSITORY "https://github.com/nothings/stb.git"
        GIT_TAG        "21866938dc8288aec83f31bb02e655a0d3847cd7"
    )
    FetchContent_MakeAvailable(ow_stb)
    set(OW_STB_SOURCE_DIR "${ow_stb_SOURCE_DIR}")
endif()

add_library(ow_stb_impl STATIC
    "${OW_REPO_ROOT}/src/renderer/ow_stb_impl.c"
)
target_include_directories(ow_stb_impl SYSTEM PUBLIC
    "${OW_STB_SOURCE_DIR}"
)
target_compile_definitions(ow_stb_impl PRIVATE
    OW_HAVE_STB_IMAGE=1
    OW_HAVE_STB_VORBIS=1
)

# ---------------------------------------------------------------------------
# 2. Optional Stage 2 Pure-C Module Hooks (Wave 1 & Wave 2 compatible)
# ---------------------------------------------------------------------------
set(OW_STAGE2_VFS_SOURCES "")
set(OW_STAGE2_VFS_LIBS "")
set(OW_STAGE2_STANDALONE_SOURCES "")
set(OW_STAGE2_WASM_SOURCES "")
set(OW_STAGE2_WASM_EXPORTS "")
set(OW_STAGE2_WASM_LIBS "")
set(OW_STAGE2_DEFS "")
set(OW_STAGE2_EXTRA_LIBS "")
set(OW_STAGE2_TEST_SETUP "")

include("${OW_REPO_ROOT}/cmake/Stage2_Combat.cmake" OPTIONAL)
include("${OW_REPO_ROOT}/cmake/Stage2_AiCampaign.cmake" OPTIONAL)
include("${OW_REPO_ROOT}/cmake/Stage2_RenderShell.cmake" OPTIONAL)
include("${OW_REPO_ROOT}/cmake/Stage2_MpDogfood.cmake" OPTIONAL)
include("${OW_REPO_ROOT}/cmake/Stage2_Assets.cmake" OPTIONAL)

set(_ow_android_vfs_extra "")
foreach(_s IN LISTS OW_STAGE2_VFS_SOURCES)
    if(IS_ABSOLUTE "${_s}")
        list(APPEND _ow_android_vfs_extra "${_s}")
    else()
        list(APPEND _ow_android_vfs_extra "${OW_REPO_ROOT}/${_s}")
    endif()
endforeach()

set(_ow_android_standalone_extra "")
foreach(_s IN LISTS OW_STAGE2_STANDALONE_SOURCES)
    if(IS_ABSOLUTE "${_s}")
        list(APPEND _ow_android_standalone_extra "${_s}")
    else()
        list(APPEND _ow_android_standalone_extra "${OW_REPO_ROOT}/${_s}")
    endif()
endforeach()

if(OW_STAGE2_DEFS)
    list(REMOVE_DUPLICATES OW_STAGE2_DEFS)
endif()
if(OW_STAGE2_EXTRA_LIBS)
    list(REMOVE_DUPLICATES OW_STAGE2_EXTRA_LIBS)
endif()

# Monocypher, for the release signature check in the updater (pinned; see the file).
include("${OW_REPO_ROOT}/cmake/FetchMonocypher.cmake")

# ---------------------------------------------------------------------------
# 3. Core Subsystems (VFS + ISO 9660 + ZIP + ES 3.0 Renderer + Audio + Input)
# ---------------------------------------------------------------------------
add_library(ow_android_core STATIC
    # Core SHA-256, Phase 3 config, VFS & Stage 2 Asset Importer
    "${OW_REPO_ROOT}/src/renderer/ow_sha256.c"
    "${OW_REPO_ROOT}/src/phase3/ow_phase3_config.c"
    "${OW_REPO_ROOT}/src/vfs/ow_vfs.c"
    "${OW_REPO_ROOT}/src/vfs/ow_ff_vfs.c"
    "${OW_REPO_ROOT}/src/vfs/ow_pe_rsrc.c"
    "${OW_REPO_ROOT}/src/vfs/ow_vfs_iso_stub.c"
    ${_ow_android_vfs_extra}

    # OpenGL ES 3.0 Renderer (uses ow_android_window.c so ow_window_is_gles()==1)
    "${CMAKE_CURRENT_LIST_DIR}/ow_android_window.c"
    "${OW_REPO_ROOT}/src/renderer/ow_tex_cache.c"
    "${OW_REPO_ROOT}/src/renderer/ow_tex_dots.c"
    "${OW_REPO_ROOT}/src/renderer/ow_2d_layer.c"
    "${OW_REPO_ROOT}/src/renderer/ow_movie_ffmpeg.c"
    "${OW_REPO_ROOT}/src/renderer/gl3/ow_gl3_loader.c"
    "${OW_REPO_ROOT}/src/renderer/gl3/ow_gl3_backend.c"

    # SDL3 Input & Gamepad
    "${OW_REPO_ROOT}/src/platform/ow_dik_map.c"
    "${OW_REPO_ROOT}/src/platform/ow_dik_names.c"
    "${OW_REPO_ROOT}/src/platform/ow_rebind.c"
    "${OW_REPO_ROOT}/src/platform/ow_sdl3_input.c"

    # SDL3 3D Audio + MS-ADPCM/.gry + OGG Vorbis (stb_vorbis)
    "${OW_REPO_ROOT}/src/audio/ow_qmixer_math.c"
    "${OW_REPO_ROOT}/src/audio/ow_side_filter.c"
    "${OW_REPO_ROOT}/src/audio/ow_msadpcm.c"
    "${OW_REPO_ROOT}/src/audio/ow_gry_bank.c"
    "${OW_REPO_ROOT}/src/audio/ow_sound_pack.c"
    "${OW_REPO_ROOT}/src/audio/ow_ogg_music.c"
    "${OW_REPO_ROOT}/src/audio/ow_wav_stream.c"
    "${OW_REPO_ROOT}/src/audio/ow_peak_limiter.c"
    "${OW_REPO_ROOT}/src/audio/ow_sdl3_audio.c"

    # Networking transports. WebRTC is compiled off on the NDK, so nobody can go to a room from there yet.
    "${OW_REPO_ROOT}/src/net/ow_net_none.c"
    "${OW_REPO_ROOT}/src/net/ow_net_loopback.c"
    "${OW_REPO_ROOT}/src/net/ow_net_dplay_bridge.c"
    "${OW_REPO_ROOT}/src/net/ow_net_http.c"
    "${OW_REPO_ROOT}/src/net/ow_net_webrtc.cpp"

    # Standalone 64-bit / ARM Simulation & Engine Core
    "${OW_REPO_ROOT}/src/standalone/ow_formats.c"
    "${OW_REPO_ROOT}/src/standalone/ow_collide.c"
    "${OW_REPO_ROOT}/src/standalone/ow_body_core.c"
    "${OW_REPO_ROOT}/src/standalone/ow_proj_core.c"
    "${OW_REPO_ROOT}/src/standalone/ow_units_core.c"
    "${OW_REPO_ROOT}/src/standalone/ow_mission_core.c"
    "${OW_REPO_ROOT}/src/standalone/ow_doors.c"
    "${OW_REPO_ROOT}/src/standalone/ow_peers.c"
    "${OW_REPO_ROOT}/src/standalone/ow_peers_rules.c"
    "${OW_REPO_ROOT}/src/standalone/ow_dpc_walk.c"
    "${OW_REPO_ROOT}/src/standalone/ow_anim.c"
    "${OW_REPO_ROOT}/src/standalone/ow_picture.c"
    "${OW_REPO_ROOT}/src/standalone/ow_panel.c"
    "${OW_REPO_ROOT}/src/standalone/ow_scene.c"
    "${OW_REPO_ROOT}/src/standalone/ow_effects.c"
    "${OW_REPO_ROOT}/src/standalone/ow_looks.c"
    "${OW_REPO_ROOT}/src/standalone/ow_classic.c"
    "${OW_REPO_ROOT}/src/standalone/ow_cockpit.c"
    "${OW_REPO_ROOT}/src/standalone/ow_mesh.c"
    "${OW_REPO_ROOT}/src/standalone/ow_tiles.c"
    "${OW_REPO_ROOT}/src/standalone/ow_textures.c"
    "${OW_REPO_ROOT}/src/standalone/ow_script_fx.c"
    "${OW_REPO_ROOT}/src/standalone/ow_music.c"
    "${OW_REPO_ROOT}/src/standalone/ow_sounds.c"
    "${OW_REPO_ROOT}/src/standalone/ow_structures.c"
    "${OW_REPO_ROOT}/src/standalone/ow_hydran.c"
    "${OW_REPO_ROOT}/src/standalone/ow_unit_setup.c"
    "${OW_REPO_ROOT}/src/standalone/ow_unit_actors.c"
    "${OW_REPO_ROOT}/src/standalone/ow_marine.c"
    "${OW_REPO_ROOT}/src/standalone/ow_hy_rules.c"
    "${OW_REPO_ROOT}/src/standalone/ow_hy_ground_rules.c"
    "${OW_REPO_ROOT}/src/standalone/ow_hy_flyer_rules.c"
    "${OW_REPO_ROOT}/src/standalone/ow_hy_boss_rules.c"
    "${OW_REPO_ROOT}/src/standalone/ow_target_lock.c"
    "${OW_REPO_ROOT}/src/standalone/ow_hy_vehicle_rules.c"
    "${OW_REPO_ROOT}/src/standalone/ow_hy_steer.c"
    "${OW_REPO_ROOT}/src/standalone/ow_fly_steer.c"
    "${OW_REPO_ROOT}/src/standalone/ow_sim.c"
    "${OW_REPO_ROOT}/src/standalone/ow_replay.c"
    "${OW_REPO_ROOT}/src/standalone/ow_updater.c"
    "${OW_REPO_ROOT}/src/standalone/ow_release_sig.c"
    "${OW_REPO_ROOT}/src/standalone/ow_game.c"
    "${OW_REPO_ROOT}/src/standalone/ow_game_net.c"
    "${OW_REPO_ROOT}/src/standalone/ow_stage2_stubs.c"
    ${_ow_android_standalone_extra}
)

target_include_directories(ow_android_core PUBLIC
    "${OW_REPO_ROOT}/src"
)

target_compile_definitions(ow_android_core PUBLIC
    OW_STANDALONE_HAVE_RENDERER=1
    OW_STANDALONE_HAVE_SDL3GPU=0
    OW_STANDALONE_HAVE_AUDIO=1
    OW_STANDALONE_HAVE_INPUT=1
    OW_STANDALONE_HAVE_NET=1
    OW_HAVE_WEBRTC=0
    OW_HAVE_LIBPNG=0
    OW_HAVE_STB_IMAGE=1
    OW_HAVE_STB_VORBIS=1
    OW_HAVE_FFMPEG=0
    OW_GL3_GLES3=1
    "OW_CLIENT_VERSION=\"${OW_CLIENT_VERSION}\""
    ${OW_STAGE2_DEFS}
)

target_link_libraries(ow_android_core
    PUBLIC  ${OW_SDL3_TARGET} ow_stb_impl ${OW_STAGE2_EXTRA_LIBS} GLESv3 EGL android log m
    PRIVATE ow_android_warnings ow_monocypher
)

# ---------------------------------------------------------------------------
# 4. Native Activity Shared Library (`libmain.so` loaded by SDLActivity)
# ---------------------------------------------------------------------------
add_library(main SHARED
    "${CMAKE_CURRENT_LIST_DIR}/ow_android_main.c"
)

target_link_libraries(main
    PRIVATE ow_android_core ${OW_SDL3_TARGET} ow_android_warnings
)

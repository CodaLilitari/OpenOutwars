cmake_minimum_required(VERSION 3.20)

project(OpenOutwarsPhase3
    VERSION 0.3.0
    DESCRIPTION "OpenOutwars Phase 3 modernized cross-platform subsystems"
    LANGUAGES C CXX
)

# Strictly C11 (no GNU extensions) for portable C cores; C++20 for optional
# libdatachannel WebRTC wrapper in Milestone 3D.
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Ensure all static subsystem libraries can be linked into libow_phase3.so / ow_phase3.dll.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Guard against accidental in-source builds inside the git worktree.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_BINARY_DIR)
    message(FATAL_ERROR
        "In-source builds are disabled. Configure an out-of-tree build directory, "
        "e.g.: cmake -S . -B /root/openoutwars-build/linux-gcc -G Ninja")
endif()

# Unified Phase 3 subsystem options (all individually toggleable).
option(OW_ENABLE_RENDERER      "Enable Phase 3 renderer subsystem (Milestone 3B)"       ON)
option(OW_ENABLE_SDL3GPU       "Enable SDL3 GPU API backend (Milestone 3E-1)"           ON)
option(OW_ENABLE_INPUT         "Enable Phase 3 SDL3 input subsystem (Milestone 3C)"     ON)
option(OW_ENABLE_AUDIO         "Enable Phase 3 SDL3 audio subsystem (Milestone 3C)"     ON)
option(OW_ENABLE_NET           "Enable Phase 3 networking subsystem (Milestone 3D)"     ON)
option(OW_ENABLE_WEBRTC        "Enable libdatachannel WebRTC transport (Milestone 3D)"  ON)
option(OW_ENABLE_PHASE3_SHARED "Build unified ow_phase3 shared/static bridge (3E-2)"    ON)
option(OW_ENABLE_TESTS         "Build and register Phase 3 CTest suites"                ON)
option(OW_STRICT_WARNINGS      "Treat compiler warnings as errors"                      ON)

set(OW_TEST_GAME_DIR "" CACHE PATH
    "Optional read-only path to an Outwars install (e.g. outwars-gog) for VFS/asset tests")

# Warning flags helper applied to all Phase 3 targets (never third-party deps).
add_library(ow_warnings INTERFACE)
if(MSVC)
    target_compile_options(ow_warnings INTERFACE /W4)
    target_compile_definitions(ow_warnings INTERFACE _CRT_SECURE_NO_WARNINGS)
    if(OW_STRICT_WARNINGS)
        target_compile_options(ow_warnings INTERFACE /WX)
    endif()
else()
    target_compile_options(ow_warnings INTERFACE -Wall -Wextra -Wpedantic)
    if(OW_STRICT_WARNINGS)
        target_compile_options(ow_warnings INTERFACE -Werror)
    endif()
endif()

# Optional pinned external dependencies (system libs preferred, FetchContent fallback).
include(cmake/FetchDeps.cmake)

# ---------------------------------------------------------------------------
# Milestone 3A Core Libraries (zero collisions with src/hook/)
# ---------------------------------------------------------------------------

add_library(ow_sha256 STATIC
    src/renderer/ow_sha256.c
)
target_include_directories(ow_sha256 PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(ow_sha256 PRIVATE ow_warnings)

add_library(ow_vfs STATIC
    src/vfs/ow_vfs.c
    src/vfs/ow_ff_vfs.c
)
target_include_directories(ow_vfs PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(ow_vfs PRIVATE ow_warnings)

add_library(ow_phase3_config STATIC
    src/phase3/ow_phase3_config.c
)
target_include_directories(ow_phase3_config PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(ow_phase3_config PRIVATE ow_warnings)

add_library(ow_phase3_core INTERFACE)
target_link_libraries(ow_phase3_core INTERFACE
    ow_sha256
    ow_vfs
    ow_phase3_config
)
target_include_directories(ow_phase3_core INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# ---------------------------------------------------------------------------
# Tests (Milestone 3A+)
# ---------------------------------------------------------------------------
if(OW_ENABLE_TESTS)
    include(CTest)

    add_executable(test_vfs
        tests/phase3/test_vfs.c
    )
    target_link_libraries(test_vfs PRIVATE ow_phase3_core ow_warnings)
    add_test(NAME phase3_vfs COMMAND test_vfs)

    add_executable(test_bridge_abi
        tests/phase3/test_bridge_abi.c
    )
    target_link_libraries(test_bridge_abi PRIVATE ow_phase3_core ow_warnings)
    add_test(NAME phase3_bridge_abi COMMAND test_bridge_abi)

    if(OW_TEST_GAME_DIR)
        set_tests_properties(phase3_vfs PROPERTIES
            ENVIRONMENT "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}"
        )
    endif()
endif()

include(cmake/Module3B.cmake)
include(cmake/Module3C.cmake)
include(cmake/Module3D.cmake)
include(cmake/Module3E.cmake)
include(cmake/Module4Standalone.cmake)
include(cmake/Module4Wasm.cmake)

# Monocypher (Ed25519 + BLAKE2b), used to check the minisign signature on a
# release's SHA256SUMS.txt before the client updater trusts any checksum
# (src/standalone/ow_release_sig.c, docs/releasing.md).
#
# Fetched at configure time into the build tree and pinned to a commit, like
# the other dependencies in FetchDeps.cmake; never committed to this
# repository. Monocypher is dual-licensed BSD-2-Clause or CC0-1.0; OpenOutwars
# uses it under CC0-1.0. Set OW_MONOCYPHER_SOURCE_DIR to a checkout of the
# same commit for offline builds.

include_guard(GLOBAL)

set(OW_MONOCYPHER_GIT_REPO   "https://github.com/LoupVaillant/Monocypher.git" CACHE STRING "")
# Tag 4.0.3 (2026-06-15).
set(OW_MONOCYPHER_GIT_TAG    "ab2b16dd619ad5f6979a4fbe69cfa324a6fcc35f"         CACHE STRING "")
set(OW_MONOCYPHER_SOURCE_DIR ""                                                 CACHE PATH
    "Pre-fetched Monocypher source tree (same commit as OW_MONOCYPHER_GIT_TAG)")

if(NOT TARGET ow_monocypher)
    if(OW_MONOCYPHER_SOURCE_DIR AND EXISTS "${OW_MONOCYPHER_SOURCE_DIR}/src/monocypher.c")
        set(_ow_monocypher_dir "${OW_MONOCYPHER_SOURCE_DIR}")
    else()
        include(FetchContent)
        FetchContent_Declare(ow_monocypher_src
            GIT_REPOSITORY ${OW_MONOCYPHER_GIT_REPO}
            GIT_TAG        ${OW_MONOCYPHER_GIT_TAG}
        )
        # The repository has no CMakeLists.txt, so this only downloads it.
        FetchContent_MakeAvailable(ow_monocypher_src)
        set(_ow_monocypher_dir "${ow_monocypher_src_SOURCE_DIR}")
    endif()

    add_library(ow_monocypher STATIC
        "${_ow_monocypher_dir}/src/monocypher.c"
        "${_ow_monocypher_dir}/src/optional/monocypher-ed25519.c"
    )
    target_include_directories(ow_monocypher SYSTEM PUBLIC
        "${_ow_monocypher_dir}/src"
        "${_ow_monocypher_dir}/src/optional"
    )
    set_target_properties(ow_monocypher PROPERTIES
        C_STANDARD 99
        C_STANDARD_REQUIRED ON
        POSITION_INDEPENDENT_CODE ON
    )
    if(MSVC)
        # Third-party code: build it without our /W4 /WX policy.
        target_compile_options(ow_monocypher PRIVATE /W0)
    else()
        target_compile_options(ow_monocypher PRIVATE -w)
    endif()
endif()

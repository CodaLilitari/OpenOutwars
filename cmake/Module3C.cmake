# Milestone 3C: SDL3 Raw Input / Gamepad / Runtime Rebinding +
# SDL3 3D Audio (Exact QMixer Math) + MS-ADPCM/.gry + OGG CD Music + HD Sound Packs.

set(_ow_3c_sdl3_target "")
if(OW_ENABLE_INPUT OR OW_ENABLE_AUDIO)
    if(TARGET SDL3::SDL3)
        set(_ow_3c_sdl3_target SDL3::SDL3)
    elseif(TARGET PkgConfig::SDL3_PKG)
        set(_ow_3c_sdl3_target PkgConfig::SDL3_PKG)
    else()
        message(FATAL_ERROR "Module3C requires SDL3 (enable OW_FETCH_SDL3 or install libsdl3-dev)")
    endif()
endif()

# ---------------------------------------------------------------------------
# Input Subsystem (OW_ENABLE_INPUT)
# ---------------------------------------------------------------------------
if(OW_ENABLE_INPUT)
    add_library(ow_input STATIC
        src/platform/ow_dik_map.c
        src/platform/ow_rebind.c
        src/platform/ow_sdl3_input.c
    )
    target_include_directories(ow_input PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(ow_input
        PUBLIC  ow_phase3_core
        PRIVATE ${_ow_3c_sdl3_target} ow_warnings
    )
    if(UNIX)
        target_link_libraries(ow_input PRIVATE m)
    endif()

    if(OW_ENABLE_TESTS)
        add_executable(test_input
            tests/phase3/test_input.c
        )
        target_link_libraries(test_input PRIVATE ow_input ${_ow_3c_sdl3_target} ow_warnings)
        if(UNIX)
            target_link_libraries(test_input PRIVATE m)
        endif()
        add_test(NAME phase3_input COMMAND test_input)
        set_tests_properties(phase3_input PROPERTIES
            ENVIRONMENT "SDL_VIDEODRIVER=dummy;OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_3c"
        )
    endif()
endif()

# ---------------------------------------------------------------------------
# Audio Subsystem (OW_ENABLE_AUDIO)
# ---------------------------------------------------------------------------
if(OW_ENABLE_AUDIO)
    # Pure-C deterministic QMixer math core (zero SDL dependency).
    add_library(ow_qmixer_math STATIC
        src/audio/ow_qmixer_math.c
    )
    target_include_directories(ow_qmixer_math PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(ow_qmixer_math
        PUBLIC  ow_phase3_core
        PRIVATE ow_warnings
    )
    if(UNIX)
        target_link_libraries(ow_qmixer_math PRIVATE m)
    endif()

    # Locate libvorbisfile (system Linux/macOS) or fallback stb_vorbis (Windows).
    set(_ow_3c_ogg_target "")
    set(_ow_3c_ogg_def "")
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(OW_VORBISFILE QUIET IMPORTED_TARGET vorbisfile)
    endif()
    if(TARGET PkgConfig::OW_VORBISFILE)
        set(_ow_3c_ogg_target PkgConfig::OW_VORBISFILE)
        set(_ow_3c_ogg_def OW_HAVE_VORBISFILE=1)
    else()
        find_library(OW_VORBISFILE_LIB vorbisfile)
        find_path(OW_VORBISFILE_INC vorbis/vorbisfile.h)
        if(OW_VORBISFILE_LIB AND OW_VORBISFILE_INC)
            set(_ow_3c_ogg_target ${OW_VORBISFILE_LIB})
            set(_ow_3c_ogg_def OW_HAVE_VORBISFILE=1)
        elseif(DEFINED ow_stb_SOURCE_DIR)
            set(_ow_3c_ogg_def OW_HAVE_STB_VORBIS=1)
        else()
            message(FATAL_ERROR "Module3C audio requires libvorbisfile (libvorbis-dev) or OW_FETCH_STB=ON")
        endif()
    endif()

    add_library(ow_audio STATIC
        src/audio/ow_msadpcm.c
        src/audio/ow_gry_bank.c
        src/audio/ow_sound_pack.c
        src/audio/ow_ogg_music.c
        src/audio/ow_sdl3_audio.c
    )
    target_include_directories(ow_audio PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    if(OW_VORBISFILE_INC AND NOT TARGET PkgConfig::OW_VORBISFILE)
        target_include_directories(ow_audio PRIVATE ${OW_VORBISFILE_INC})
    elseif(DEFINED ow_stb_SOURCE_DIR AND _ow_3c_ogg_def STREQUAL "OW_HAVE_STB_VORBIS=1")
        target_include_directories(ow_audio PRIVATE ${ow_stb_SOURCE_DIR})
    endif()
    target_compile_definitions(ow_audio PRIVATE ${_ow_3c_ogg_def})
    target_link_libraries(ow_audio
        PUBLIC  ow_qmixer_math ow_phase3_core
        PRIVATE ${_ow_3c_sdl3_target} ${_ow_3c_ogg_target} ow_warnings
    )
    if(UNIX)
        target_link_libraries(ow_audio PRIVATE m)
    endif()

    if(OW_ENABLE_TESTS)
        add_executable(test_audio_qmixer
            tests/phase3/test_audio_qmixer.c
        )
        target_link_libraries(test_audio_qmixer PRIVATE ow_qmixer_math ow_warnings)
        if(UNIX)
            target_link_libraries(test_audio_qmixer PRIVATE m)
        endif()
        add_test(NAME phase3_audio_qmixer COMMAND test_audio_qmixer)

        add_executable(test_audio_packs_ogg
            tests/phase3/test_audio_packs_ogg.c
        )
        target_link_libraries(test_audio_packs_ogg PRIVATE ow_audio ow_warnings)
        if(UNIX)
            target_link_libraries(test_audio_packs_ogg PRIVATE m)
        endif()
        add_test(NAME phase3_audio_packs_ogg COMMAND test_audio_packs_ogg)

        set(_ow_3c_audio_env
            "SDL_AUDIODRIVER=dummy"
            "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_3c"
        )
        if(OW_TEST_GAME_DIR)
            list(APPEND _ow_3c_audio_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
        endif()
        set_tests_properties(phase3_audio_packs_ogg PROPERTIES
            ENVIRONMENT "${_ow_3c_audio_env}"
        )
    endif()
endif()

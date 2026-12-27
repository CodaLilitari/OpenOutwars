# Milestone 3C: SDL3 Raw Input / Gamepad / Runtime Rebinding +
# SDL3 3D Audio (Exact QMixer Math) + MS-ADPCM/.gry + OGG CD Music + HD Sound Packs.

set(_ow_3c_sdl3_target "${OW_SDL3_TARGET}")
if(OW_ENABLE_INPUT OR OW_ENABLE_AUDIO)
    if(NOT _ow_3c_sdl3_target)
        message(FATAL_ERROR "Module3C requires SDL3 (enable OW_FETCH_SDL3 or install libsdl3-dev)")
    endif()
endif()

# ---------------------------------------------------------------------------
# Input Subsystem (OW_ENABLE_INPUT)
# ---------------------------------------------------------------------------
if(OW_ENABLE_INPUT)
    add_library(ow_input STATIC
        src/platform/ow_dik_map.c
        src/platform/ow_dik_names.c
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
        set(_ow_3c_in_env "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_3c")
        if(NOT WIN32)
            list(APPEND _ow_3c_in_env "SDL_VIDEODRIVER=dummy")
        endif()
        set_tests_properties(phase3_input PROPERTIES
            ENVIRONMENT "${_ow_3c_in_env}"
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
        src/audio/ow_side_filter.c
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

    add_library(ow_audio STATIC
        src/audio/ow_msadpcm.c
        src/audio/ow_gry_bank.c
        src/audio/ow_sound_pack.c
        src/audio/ow_ogg_music.c
        src/audio/ow_wav_stream.c
        src/audio/ow_peak_limiter.c
        src/audio/ow_sdl3_audio.c
    )
    target_include_directories(ow_audio PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    if(OW_USE_SYSTEM_VORBISFILE)
        target_compile_definitions(ow_audio PRIVATE OW_HAVE_VORBISFILE=1)
        if(OW_VORBISFILE_INC_DIR)
            target_include_directories(ow_audio PRIVATE ${OW_VORBISFILE_INC_DIR})
        endif()
        target_link_libraries(ow_audio PRIVATE ${OW_VORBISFILE_TARGET})
    elseif(TARGET ow_stb_impl)
        target_compile_definitions(ow_audio PRIVATE OW_HAVE_STB_VORBIS=1)
        target_link_libraries(ow_audio PRIVATE ow_stb_impl)
    else()
        message(FATAL_ERROR "Module3C audio requires libvorbisfile or ow_stb_impl")
    endif()

    target_link_libraries(ow_audio
        PUBLIC  ow_qmixer_math ow_phase3_core
        PRIVATE ${_ow_3c_sdl3_target} ow_warnings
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

        add_executable(test_audio_wav_stream
            tests/phase3/test_audio_wav_stream.c
        )
        target_link_libraries(test_audio_wav_stream PRIVATE ow_audio ow_warnings)
        if(UNIX)
            target_link_libraries(test_audio_wav_stream PRIVATE m)
        endif()
        add_test(NAME phase3_audio_wav_stream COMMAND test_audio_wav_stream)

        add_executable(test_audio_mixer
            tests/phase3/test_audio_mixer.c
        )
        target_link_libraries(test_audio_mixer PRIVATE ow_audio ow_warnings)
        if(UNIX)
            target_link_libraries(test_audio_mixer PRIVATE m)
        endif()
        add_test(NAME phase3_audio_mixer COMMAND test_audio_mixer)

        set(_ow_3c_audio_env
            "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_3c"
        )
        if(NOT WIN32)
            list(APPEND _ow_3c_audio_env "SDL_AUDIODRIVER=dummy")
        endif()
        if(OW_TEST_GAME_DIR)
            list(APPEND _ow_3c_audio_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
        endif()
        set_tests_properties(phase3_audio_packs_ogg phase3_audio_wav_stream PROPERTIES
            ENVIRONMENT "${_ow_3c_audio_env}"
        )
    endif()
endif()

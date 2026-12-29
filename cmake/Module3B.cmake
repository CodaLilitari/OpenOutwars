# Milestone 3B + 3E-1: Unified Renderer (OpenGL 3.3 Core + SDL3 GPU API) +
# 3 Visual Modes + HD Texture Cache + 2D/Movie Layer.

if(OW_ENABLE_RENDERER)
    if(NOT OW_SDL3_TARGET)
        message(FATAL_ERROR
            "Module3B requires SDL3 (install libsdl3-dev or enable OW_FETCH_SDL3=ON).")
    endif()

    # Optional FFmpeg dev libraries for IV50 Indeo 5 AVI movie decoding.
    set(OW_FFMPEG_ROOT "" CACHE PATH "FFmpeg SDK prefix with include/ and lib/ (optional)")
    set(OW_HAVE_FFMPEG 0)
    if(OW_FFMPEG_ROOT)
        # Support native SDKs without pkg-config. Do not silently mix headers
        # or import libraries from a second installation.
        add_library(ow_ffmpeg INTERFACE)
        target_include_directories(ow_ffmpeg SYSTEM INTERFACE "${OW_FFMPEG_ROOT}/include")
        foreach(component IN ITEMS avformat avcodec swscale avutil)
            if(NOT EXISTS "${OW_FFMPEG_ROOT}/include/lib${component}/${component}.h")
                message(FATAL_ERROR "Missing ${component} headers under OW_FFMPEG_ROOT")
            endif()
            unset(_ow_ffmpeg_lib CACHE)
            find_library(_ow_ffmpeg_lib NAMES ${component}
                PATHS "${OW_FFMPEG_ROOT}/lib" NO_DEFAULT_PATH REQUIRED)
            target_link_libraries(ow_ffmpeg INTERFACE "${_ow_ffmpeg_lib}")
        endforeach()
        unset(_ow_ffmpeg_lib CACHE)
        set(OW_FFMPEG_TARGET ow_ffmpeg)
        set(OW_HAVE_FFMPEG 1)
    else()
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(OW_FFMPEG QUIET IMPORTED_TARGET
                libavformat libavcodec libavutil libswscale)
            if(TARGET PkgConfig::OW_FFMPEG)
                set(OW_FFMPEG_TARGET PkgConfig::OW_FFMPEG)
                set(OW_HAVE_FFMPEG 1)
            endif()
        endif()
    endif()

    # Locate glslc (SPIR-V) and dxc (Windows DXIL SM 6.0).
    find_program(OW_GLSLC_EXECUTABLE NAMES glslc)
    set(_ow_dxc_hints "")
    if(WIN32)
        file(GLOB _ow_winkits_bins
            "C:/Program Files (x86)/Windows Kits/10/bin/*/x64"
            "C:/Program Files (x86)/Windows Kits/10/bin/*/x86"
        )
        list(REVERSE _ow_winkits_bins)
        set(_ow_dxc_hints ${_ow_winkits_bins})
    endif()
    find_program(OW_DXC_EXECUTABLE NAMES dxc HINTS ${_ow_dxc_hints})

    # Optional prebuilt SPIR-V directory (e.g. for Windows builds without glslc on PATH).
    set(OW_SDL3GPU_PREBUILT_SPV_DIR "" CACHE PATH
        "Optional directory containing precompiled ow_spv_*.spv blobs for SDL3 GPU Vulkan")

    # -----------------------------------------------------------------------
    # Build-time SPIR-V & DXIL shader compilation and C embedding
    # (output stays strictly inside CMAKE_CURRENT_BINARY_DIR/generated/shaders)
    # -----------------------------------------------------------------------
    set(OW_SDL3GPU_HAVE_SPIRV 0)
    set(OW_SDL3GPU_HAVE_DXIL  0)
    set(OW_SDL3GPU_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/shaders")
    set(OW_SDL3GPU_GEN_HEADERS "")

    if(OW_ENABLE_SDL3GPU)
        if(OW_GLSLC_EXECUTABLE)
            file(MAKE_DIRECTORY "${OW_SDL3GPU_GEN_DIR}")
            set(_ow_spv_specs
                "ow_scene.vert.glsl:vertex:ow_spv_scene_vert"
                "ow_scene.frag.glsl:fragment:ow_spv_scene_frag"
                "ow_blit.vert.glsl:vertex:ow_spv_blit_vert"
                "ow_blit.frag.glsl:fragment:ow_spv_blit_frag"
            )
            foreach(_spec ${_ow_spv_specs})
                string(REPLACE ":" ";" _parts "${_spec}")
                list(GET _parts 0 _src_name)
                list(GET _parts 1 _stage)
                list(GET _parts 2 _sym)

                set(_src_path "${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/sdl3gpu/shaders/${_src_name}")
                set(_spv_path "${OW_SDL3GPU_GEN_DIR}/${_sym}.spv")
                set(_hdr_path "${OW_SDL3GPU_GEN_DIR}/${_sym}.h")

                add_custom_command(
                    OUTPUT  "${_spv_path}"
                    COMMAND "${OW_GLSLC_EXECUTABLE}"
                            -fshader-stage=${_stage}
                            --target-env=vulkan1.0
                            -O
                            -o "${_spv_path}"
                            "${_src_path}"
                    DEPENDS "${_src_path}"
                    COMMENT "Compiling SDL3 GPU SPIR-V shader ${_src_name}"
                    VERBATIM
                )
                add_custom_command(
                    OUTPUT  "${_hdr_path}"
                    COMMAND "${CMAKE_COMMAND}"
                            -DINPUT_FILE=${_spv_path}
                            -DOUTPUT_FILE=${_hdr_path}
                            -DSYMBOL_NAME=${_sym}
                            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedShader.cmake"
                    DEPENDS "${_spv_path}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedShader.cmake"
                    COMMENT "Embedding SPIR-V header ${_sym}.h"
                    VERBATIM
                )
                list(APPEND OW_SDL3GPU_GEN_HEADERS "${_hdr_path}")
            endforeach()
            set(OW_SDL3GPU_HAVE_SPIRV 1)
        elseif(OW_SDL3GPU_PREBUILT_SPV_DIR AND EXISTS "${OW_SDL3GPU_PREBUILT_SPV_DIR}/ow_spv_scene_vert.spv")
            file(MAKE_DIRECTORY "${OW_SDL3GPU_GEN_DIR}")
            foreach(_sym ow_spv_scene_vert ow_spv_scene_frag ow_spv_blit_vert ow_spv_blit_frag)
                set(_spv_path "${OW_SDL3GPU_PREBUILT_SPV_DIR}/${_sym}.spv")
                set(_hdr_path "${OW_SDL3GPU_GEN_DIR}/${_sym}.h")
                add_custom_command(
                    OUTPUT  "${_hdr_path}"
                    COMMAND "${CMAKE_COMMAND}"
                            -DINPUT_FILE=${_spv_path}
                            -DOUTPUT_FILE=${_hdr_path}
                            -DSYMBOL_NAME=${_sym}
                            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedShader.cmake"
                    DEPENDS "${_spv_path}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedShader.cmake"
                    COMMENT "Embedding prebuilt SPIR-V header ${_sym}.h"
                    VERBATIM
                )
                list(APPEND OW_SDL3GPU_GEN_HEADERS "${_hdr_path}")
            endforeach()
            set(OW_SDL3GPU_HAVE_SPIRV 1)
        endif()

        if(OW_DXC_EXECUTABLE)
            file(MAKE_DIRECTORY "${OW_SDL3GPU_GEN_DIR}")
            set(_ow_dxil_specs
                "ow_scene.vert.hlsl:vs_6_0:ow_dxil_scene_vert"
                "ow_scene.frag.hlsl:ps_6_0:ow_dxil_scene_frag"
                "ow_blit.vert.hlsl:vs_6_0:ow_dxil_blit_vert"
                "ow_blit.frag.hlsl:ps_6_0:ow_dxil_blit_frag"
            )
            foreach(_spec ${_ow_dxil_specs})
                string(REPLACE ":" ";" _parts "${_spec}")
                list(GET _parts 0 _src_name)
                list(GET _parts 1 _profile)
                list(GET _parts 2 _sym)

                set(_src_path  "${CMAKE_CURRENT_SOURCE_DIR}/src/renderer/sdl3gpu/shaders/${_src_name}")
                set(_dxil_path "${OW_SDL3GPU_GEN_DIR}/${_sym}.dxil")
                set(_hdr_path  "${OW_SDL3GPU_GEN_DIR}/${_sym}.h")

                add_custom_command(
                    OUTPUT  "${_dxil_path}"
                    COMMAND "${OW_DXC_EXECUTABLE}"
                            -T ${_profile}
                            -E main
                            -O3
                            -Fo "${_dxil_path}"
                            "${_src_path}"
                    DEPENDS "${_src_path}"
                    COMMENT "Compiling SDL3 GPU DXIL shader ${_src_name} (${_profile})"
                    VERBATIM
                )
                add_custom_command(
                    OUTPUT  "${_hdr_path}"
                    COMMAND "${CMAKE_COMMAND}"
                            -DINPUT_FILE=${_dxil_path}
                            -DOUTPUT_FILE=${_hdr_path}
                            -DSYMBOL_NAME=${_sym}
                            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedShader.cmake"
                    DEPENDS "${_dxil_path}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedShader.cmake"
                    COMMENT "Embedding DXIL header ${_sym}.h"
                    VERBATIM
                )
                list(APPEND OW_SDL3GPU_GEN_HEADERS "${_hdr_path}")
            endforeach()
            set(OW_SDL3GPU_HAVE_DXIL 1)
        endif()

        if(OW_SDL3GPU_GEN_HEADERS)
            add_custom_target(ow_sdl3gpu_shaders DEPENDS ${OW_SDL3GPU_GEN_HEADERS})
        endif()
    endif()

    # Platform windowing library.
    add_library(ow_platform_window STATIC
        src/platform/ow_sdl3_window.c
    )
    target_include_directories(ow_platform_window PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(ow_platform_window
        PUBLIC  ${OW_SDL3_TARGET}
        PRIVATE ow_warnings
    )

    # Unified renderer + texture cache + 2D/movie + GL3 Core + SDL3 GPU backends.
    add_library(ow_renderer STATIC
        src/renderer/ow_tex_cache.c
        src/renderer/ow_tex_dots.c
        src/renderer/ow_2d_layer.c
        src/renderer/ow_movie_ffmpeg.c
        src/renderer/gl3/ow_gl3_loader.c
        src/renderer/gl3/ow_gl3_backend.c
        src/renderer/sdl3gpu/ow_sdl3gpu_backend.c
    )
    target_include_directories(ow_renderer PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    if(TARGET ow_sdl3gpu_shaders)
        add_dependencies(ow_renderer ow_sdl3gpu_shaders)
        target_include_directories(ow_renderer PRIVATE "${OW_SDL3GPU_GEN_DIR}")
    endif()
    target_compile_definitions(ow_renderer PUBLIC
        OW_HAVE_SDL3GPU_SPIRV=${OW_SDL3GPU_HAVE_SPIRV}
        OW_HAVE_SDL3GPU_DXIL=${OW_SDL3GPU_HAVE_DXIL}
    )

    target_link_libraries(ow_renderer
        PUBLIC  ow_phase3_core ow_platform_window
        PRIVATE ow_warnings
    )
    if(OW_USE_SYSTEM_PNG)
        target_compile_definitions(ow_renderer PRIVATE OW_HAVE_LIBPNG=1 OW_HAVE_STB_IMAGE=0)
        target_link_libraries(ow_renderer PRIVATE PNG::PNG)
    elseif(TARGET ow_stb_impl)
        target_compile_definitions(ow_renderer PRIVATE OW_HAVE_LIBPNG=0 OW_HAVE_STB_IMAGE=1)
        target_link_libraries(ow_renderer PRIVATE ow_stb_impl)
    else()
        message(FATAL_ERROR "Module3B requires libpng or ow_stb_impl")
    endif()

    if(UNIX AND NOT APPLE)
        target_link_libraries(ow_renderer PRIVATE m)
    endif()
    if(OW_HAVE_FFMPEG)
        target_compile_definitions(ow_renderer PUBLIC OW_HAVE_FFMPEG=1)
        target_link_libraries(ow_renderer PRIVATE ${OW_FFMPEG_TARGET})
    else()
        target_compile_definitions(ow_renderer PUBLIC OW_HAVE_FFMPEG=0)
    endif()

    if(OW_ENABLE_TESTS)
        add_executable(test_tex_pack
            tests/phase3/test_tex_pack.c
        )
        target_link_libraries(test_tex_pack PRIVATE ow_renderer ow_warnings)
        add_test(NAME phase3_tex_pack COMMAND test_tex_pack)

        add_executable(test_movies tests/phase3/test_movies.c)
        target_link_libraries(test_movies PRIVATE ow_renderer ow_warnings)
        add_test(NAME phase3_movies COMMAND test_movies)
        set_tests_properties(phase3_movies PROPERTIES SKIP_RETURN_CODE 77)

        add_executable(test_renderer_gl3
            tests/phase3/test_renderer_gl3.c
        )
        target_link_libraries(test_renderer_gl3 PRIVATE ow_renderer ow_warnings)
        if(UNIX AND NOT APPLE)
            target_link_libraries(test_renderer_gl3 PRIVATE m)
        endif()
        add_test(NAME phase3_renderer_gl3 COMMAND test_renderer_gl3)

        add_executable(test_mik01_scene
            tests/phase3/test_mik01_scene.c
        )
        target_link_libraries(test_mik01_scene PRIVATE ow_renderer ow_warnings)
        if(UNIX AND NOT APPLE)
            target_link_libraries(test_mik01_scene PRIVATE m)
        endif()
        add_test(NAME phase3_mik01_scene COMMAND test_mik01_scene)

        add_executable(test_renderer_sdl3gpu
            tests/phase3/test_renderer_sdl3gpu.c
        )
        target_link_libraries(test_renderer_sdl3gpu PRIVATE ow_renderer ow_warnings)
        if(UNIX AND NOT APPLE)
            target_link_libraries(test_renderer_sdl3gpu PRIVATE m)
        endif()
        add_test(NAME phase3_renderer_sdl3gpu COMMAND test_renderer_sdl3gpu)

        set(_ow_3b_env
            "OW_CAPTURE_DIR=${CMAKE_BINARY_DIR}/captures"
        )
        if(NOT WIN32)
            list(APPEND _ow_3b_env
                "SDL_VIDEODRIVER=offscreen"
                "SDL_AUDIODRIVER=dummy"
            )
        endif()
        if(OW_TEST_GAME_DIR)
            list(APPEND _ow_3b_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
        endif()
        if(OW_GLSLC_EXECUTABLE)
            list(APPEND _ow_3b_env "OW_GLSLC=${OW_GLSLC_EXECUTABLE}")
        endif()

        set_tests_properties(
            phase3_renderer_gl3
            phase3_movies
            phase3_mik01_scene
            phase3_renderer_sdl3gpu
            PROPERTIES ENVIRONMENT "${_ow_3b_env}"
        )
        set_tests_properties(phase3_renderer_sdl3gpu PROPERTIES
            SKIP_RETURN_CODE 77
        )
    endif()
endif()

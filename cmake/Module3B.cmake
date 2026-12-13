# Milestone 3B + 3E-1: Unified Renderer (OpenGL 3.3 Core + SDL3 GPU API) +
# 3 Visual Modes + HD Texture Cache + 2D/Movie Layer.
#
# Included via a single line in CMakeLists.txt so Milestones 3B/3E-1, 3C, and 3D
# merge with zero conflicts.

option(OW_BUILD_3B_RENDERER "Build Phase 3B/3E-1 SDL3/GL3/SDL3GPU renderer module" ON)

if(OW_BUILD_3B_RENDERER)
    find_package(PkgConfig QUIET)

    # Locate SDL3 (system package first, pkg-config fallback).
    set(OW_SDL3_TARGET "")
    find_package(SDL3 QUIET)
    if(TARGET SDL3::SDL3)
        set(OW_SDL3_TARGET SDL3::SDL3)
    elseif(PkgConfig_FOUND)
        pkg_check_modules(OW_SDL3_PKG QUIET IMPORTED_TARGET sdl3)
        if(TARGET PkgConfig::OW_SDL3_PKG)
            set(OW_SDL3_TARGET PkgConfig::OW_SDL3_PKG)
        endif()
    endif()

    if(NOT OW_SDL3_TARGET)
        message(FATAL_ERROR
            "Milestone 3B/3E-1 requires SDL3 (system libsdl3-dev or SDL3_DIR).")
    endif()

    # Locate libpng (required for HD texture dump/replacement PNGs).
    find_package(PNG REQUIRED)

    # Optional FFmpeg dev libraries for IV50 Indeo 5 AVI movie decoding.
    set(OW_HAVE_FFMPEG 0)
    if(PkgConfig_FOUND)
        pkg_check_modules(OW_FFMPEG QUIET IMPORTED_TARGET
            libavformat libavcodec libavutil libswscale)
        if(TARGET PkgConfig::OW_FFMPEG)
            set(OW_HAVE_FFMPEG 1)
        endif()
    endif()

    # Locate glslc (for SPIR-V build-time compilation) and optional dxc (Windows DXIL).
    find_program(OW_GLSLC_EXECUTABLE NAMES glslc)
    find_program(OW_DXC_EXECUTABLE   NAMES dxc)

    # -----------------------------------------------------------------------
    # Build-time SPIR-V shader compilation & C embedding for SDL3 GPU backend
    # (output stays strictly inside CMAKE_CURRENT_BINARY_DIR/generated/shaders)
    # -----------------------------------------------------------------------
    set(OW_SDL3GPU_HAVE_SPIRV 0)
    set(OW_SDL3GPU_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/shaders")
    set(OW_SDL3GPU_GEN_HEADERS "")

    if(OW_GLSLC_EXECUTABLE)
        file(MAKE_DIRECTORY "${OW_SDL3GPU_GEN_DIR}")
        set(_ow_shader_specs
            "ow_scene.vert.glsl:vertex:ow_spv_scene_vert"
            "ow_scene.frag.glsl:fragment:ow_spv_scene_frag"
            "ow_blit.vert.glsl:vertex:ow_spv_blit_vert"
            "ow_blit.frag.glsl:fragment:ow_spv_blit_frag"
        )
        foreach(_spec ${_ow_shader_specs})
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
        add_custom_target(ow_sdl3gpu_shaders DEPENDS ${OW_SDL3GPU_GEN_HEADERS})
        set(OW_SDL3GPU_HAVE_SPIRV 1)
    endif()

    # Platform windowing library (3B-owned subset of src/platform/).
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
        src/renderer/ow_2d_layer.c
        src/renderer/ow_movie_ffmpeg.c
        src/renderer/gl3/ow_gl3_loader.c
        src/renderer/gl3/ow_gl3_backend.c
        src/renderer/sdl3gpu/ow_sdl3gpu_backend.c
    )
    target_include_directories(ow_renderer PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    if(OW_SDL3GPU_HAVE_SPIRV)
        add_dependencies(ow_renderer ow_sdl3gpu_shaders)
        target_include_directories(ow_renderer PRIVATE "${OW_SDL3GPU_GEN_DIR}")
        target_compile_definitions(ow_renderer PUBLIC OW_HAVE_SDL3GPU_SPIRV=1)
    else()
        target_compile_definitions(ow_renderer PUBLIC OW_HAVE_SDL3GPU_SPIRV=0)
    endif()
    target_compile_definitions(ow_renderer PUBLIC OW_HAVE_SDL3GPU_DXIL=0)

    target_link_libraries(ow_renderer
        PUBLIC  ow_phase3_core ow_platform_window PNG::PNG
        PRIVATE ow_warnings
    )
    if(UNIX AND NOT APPLE)
        target_link_libraries(ow_renderer PRIVATE m)
    endif()
    if(OW_HAVE_FFMPEG)
        target_compile_definitions(ow_renderer PUBLIC OW_HAVE_FFMPEG=1)
        target_link_libraries(ow_renderer PRIVATE PkgConfig::OW_FFMPEG)
    else()
        target_compile_definitions(ow_renderer PUBLIC OW_HAVE_FFMPEG=0)
    endif()

    if(OW_ENABLE_TESTS)
        add_executable(test_tex_pack
            tests/phase3/test_tex_pack.c
        )
        target_link_libraries(test_tex_pack PRIVATE ow_renderer ow_warnings)
        add_test(NAME phase3_tex_pack COMMAND test_tex_pack)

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

        # Ensure GL3/SDL3GPU/Mik01 tests run cleanly headless under Mesa
        # llvmpipe/Lavapipe, keeping diagnostic PNGs strictly in CMAKE_BINARY_DIR.
        set(_ow_3b_env
            "SDL_VIDEODRIVER=offscreen"
            "SDL_AUDIODRIVER=dummy"
            "OW_CAPTURE_DIR=${CMAKE_BINARY_DIR}/captures"
        )
        if(OW_TEST_GAME_DIR)
            list(APPEND _ow_3b_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
        endif()
        if(OW_GLSLC_EXECUTABLE)
            list(APPEND _ow_3b_env "OW_GLSLC=${OW_GLSLC_EXECUTABLE}")
        endif()

        set_tests_properties(
            phase3_renderer_gl3
            phase3_mik01_scene
            phase3_renderer_sdl3gpu
            PROPERTIES ENVIRONMENT "${_ow_3b_env}"
        )
    endif()
endif()

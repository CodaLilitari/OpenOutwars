# OpenOutwars Stage 2 Track 5/5: Retail Asset Targeting, ISO 9660 + Joliet VFS,
# Pure-C11 ZIP Extractor, Persistent Platform Config, & WASM Asset Picker.

include_guard(GLOBAL)

list(APPEND OW_STAGE2_VFS_SOURCES
    src/vfs/ow_iso9660.c
    src/vfs/ow_zip_extract.c
    src/vfs/ow_asset_setup.c
    src/vfs/ow_vfs_iso_bridge.c
)

list(APPEND OW_STAGE2_DEFS
    OW_STAGE2_HAVE_ASSETS=1
)

if(NOT EMSCRIPTEN AND OW_SDL3_TARGET)
    list(APPEND OW_STAGE2_VFS_LIBS ${OW_SDL3_TARGET})
    list(APPEND OW_STAGE2_DEFS OW_HAVE_SDL3=1)
endif()

list(APPEND OW_STAGE2_WASM_SOURCES
    src/wasm/ow_wasm_assets.c
)

list(APPEND OW_STAGE2_WASM_EXPORTS
    _ow_wasm_alloc_iso_buffer
    _ow_wasm_write_iso_chunk
    _ow_wasm_mount_iso_buffer
    _ow_wasm_mount_iso_memory
    _ow_wasm_import_archive_file
    _ow_wasm_import_zip_memory
    _ow_wasm_detect_source_file
    _ow_wasm_list_missions_json
    _ow_wasm_assets_info_json
)

function(ow_stage2_register_assets_tests)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/phase4/test_iso_and_assets.c")
        add_executable(test_iso_and_assets
            tests/phase4/test_iso_and_assets.c
        )
        target_link_libraries(test_iso_and_assets PRIVATE
            ow_standalone_core
            ow_warnings
        )
        add_test(NAME phase4_iso_and_assets COMMAND test_iso_and_assets)

        set(_ow_s2_assets_env
            "OW_TEST_TEMP_DIR=${CMAKE_BINARY_DIR}/test_tmp_assets"
        )
        if(NOT WIN32)
            list(APPEND _ow_s2_assets_env
                "SDL_VIDEODRIVER=offscreen"
                "SDL_AUDIODRIVER=dummy"
            )
        endif()
        if(OW_TEST_GAME_DIR)
            list(APPEND _ow_s2_assets_env "OW_TEST_GAME_DIR=${OW_TEST_GAME_DIR}")
        endif()
        set_tests_properties(phase4_iso_and_assets PROPERTIES
            ENVIRONMENT "${_ow_s2_assets_env}"
        )
    endif()
endfunction()

list(APPEND OW_STAGE2_TEST_SETUP ow_stage2_register_assets_tests)

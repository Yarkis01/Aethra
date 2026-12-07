# Unit tests of the code that needs neither the screen nor the console.
# Each test is a program that returns 0 when all its checks pass; run them with ctest.

# The tests only use SDL for the log: keep their own main() and their console on Windows
set(TEST_LDFLAGS ${SDL_LDFLAGS} ${ZSTD_LDFLAGS})
list(REMOVE_ITEM TEST_LDFLAGS -mwindows)

# Adds a test program made of tests/<name>.c and the given sources of the application.
function(aethra_add_test name)
    list(TRANSFORM ARGN PREPEND "${PROJECT_SOURCE_DIR}/")
    add_executable(${name} ${name}.c ${ARGN})
    target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_compile_options(${name} PRIVATE ${AETHRA_WARNING_FLAGS} ${SDL_CFLAGS} ${ZSTD_CFLAGS})
    target_compile_definitions(${name} PRIVATE
        SDL_MAIN_HANDLED
        TEST_DATA_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/data"
    )
    target_link_libraries(${name} PRIVATE ${TEST_LDFLAGS})
    if(WIN32)
        target_link_libraries(${name} PRIVATE ws2_32)
    else()
        target_link_libraries(${name} PRIVATE m)
    endif()

    add_test(NAME ${name} COMMAND ${name} WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
endfunction()

aethra_add_test(test_dsp_adpcm src/shared/audio/dsp_adpcm.c)
aethra_add_test(test_sound_archive src/shared/audio/sound_archive.c src/shared/audio/dsp_adpcm.c)
aethra_add_test(test_ini src/shared/ini.c)
aethra_add_test(test_format
    src/shared/format.c
    src/shared/i18n/i18n.c
    src/shared/i18n/lang_en.c
    src/shared/i18n/lang_fr.c
)
aethra_add_test(test_settings src/app/settings.c src/shared/ini.c src/shared/file_utils.c)
aethra_add_test(test_sha256 src/shared/sha256.c)
aethra_add_test(test_aes128_ctr src/shared/aes128_ctr.c)
aethra_add_test(test_ncz src/features/install/ncz_reader.c src/shared/aes128_ctr.c)
aethra_add_test(test_hekate_boot_entries src/features/system/hekate_boot_entries.c src/shared/file_utils.c)
aethra_add_test(test_forwarder
    src/features/forwarder/forwarder_builder.c
    src/features/forwarder/nca.c
    src/features/forwarder/pfs0.c
    src/features/forwarder/romfs.c
    src/features/forwarder/title_files.c
    src/shared/byte_buffer.c
    src/shared/sha256.c
)
aethra_add_test(test_ftp
    src/features/install/content_meta.c
    src/features/install/installer.c
    src/features/install/ncz_reader.c
    src/features/install/package_reader.c
    src/features/transfers/album_index.c
    src/features/transfers/file_reader.c
    src/features/transfers/file_writer.c
    src/features/transfers/ftp_path.c
    src/features/transfers/ftp_server.c
    src/platform/desktop/install_desktop.c
    src/platform/network.c
    src/shared/file_utils.c
    src/shared/aes128_ctr.c
    src/shared/sha256.c
)
aethra_add_test(test_install
    src/features/install/content_meta.c
    src/features/install/installer.c
    src/features/install/ncz_reader.c
    src/features/install/package_reader.c
    src/platform/desktop/install_desktop.c
    src/shared/file_utils.c
    src/shared/aes128_ctr.c
    src/shared/sha256.c
)
aethra_add_test(test_mtp
    src/features/install/content_meta.c
    src/features/install/installer.c
    src/features/install/ncz_reader.c
    src/features/install/package_reader.c
    src/features/transfers/album_index.c
    src/features/transfers/file_reader.c
    src/features/transfers/file_writer.c
    src/features/transfers/mtp_session.c
    src/platform/desktop/install_desktop.c
    src/shared/byte_buffer.c
    src/shared/file_utils.c
    src/shared/aes128_ctr.c
    src/shared/sha256.c
)
aethra_add_test(test_file_reader src/features/transfers/file_reader.c)

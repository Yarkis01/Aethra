cmake_minimum_required(VERSION 3.16)

# version.txt is the only place the version is written: release-please bumps it on each release
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/version.txt" AETHRA_VERSION LIMIT_COUNT 1)
project(Aethra VERSION ${AETHRA_VERSION} LANGUAGES C)

option(AETHRA_WARNINGS_AS_ERRORS "Fail the build on any compiler warning (the CI turns it on)" OFF)
option(AETHRA_BUILD_TESTS "Build the unit tests, on desktop only" ON)

set(AETHRA_WARNING_FLAGS -Wall -Wextra)
if(AETHRA_WARNINGS_AS_ERRORS)
    list(APPEND AETHRA_WARNING_FLAGS -Werror)
endif()

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
# libnx relies on GNU extensions, so we use gnu17 rather than strict c17
set(CMAKE_C_EXTENSIONS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL REQUIRED sdl2 SDL2_ttf SDL2_image)
# zstd decompresses the NCAs of NSZ and XCZ files: switch-libzstd on the Switch, libzstd on desktop
pkg_check_modules(ZSTD REQUIRED libzstd)

set(COMMON_SOURCES
    src/main.c
    src/platform/network.c
    src/app/app.c
    src/app/settings.c
    src/features/forwarder/forwarder_builder.c
    src/features/forwarder/nca.c
    src/features/forwarder/pfs0.c
    src/features/forwarder/romfs.c
    src/features/forwarder/title_files.c
    src/features/homebrew/forwarder_page.c
    src/features/homebrew/homebrew_library.c
    src/features/homebrew/icon_picker.c
    src/features/homebrew/homebrew_tab.c
    src/features/install/content_meta.c
    src/features/install/installer.c
    src/features/install/ncz_reader.c
    src/features/install/package_reader.c
    src/features/settings/settings_tab.c
    src/features/system/hekate_boot_entries.c
    src/features/system/system_tab.c
    src/features/transfers/album_index.c
    src/features/transfers/file_reader.c
    src/features/transfers/file_writer.c
    src/features/transfers/ftp_page.c
    src/features/transfers/ftp_path.c
    src/features/transfers/ftp_server.c
    src/features/transfers/install_texts.c
    src/features/transfers/mtp_page.c
    src/features/transfers/mtp_server.c
    src/features/transfers/mtp_session.c
    src/features/transfers/transfer_speed.c
    src/features/transfers/transfers_tab.c
    src/shared/audio/dsp_adpcm.c
    src/shared/audio/sound_archive.c
    src/shared/byte_buffer.c
    src/shared/file_utils.c
    src/shared/format.c
    src/shared/i18n/i18n.c
    src/shared/i18n/lang_en.c
    src/shared/i18n/lang_fr.c
    src/shared/ini.c
    src/shared/logger.c
    src/ui/components/controls.c
    src/ui/components/dialog.c
    src/ui/components/footer.c
    src/ui/components/header.c
    src/ui/components/tab_bar.c
    src/ui/dissolve.c
    src/ui/draw.c
    src/ui/icons.c
    src/ui/navigation.c
    src/ui/nine_slice.c
    src/ui/skin.c
    src/ui/sound.c
    src/ui/text_texture.c
    src/ui/theme.c
)

if(NINTENDO_SWITCH)
    set(PLATFORM_SOURCES
        src/platform/switch/aes128_ctr_switch.c
        src/platform/switch/album_switch.c
        src/platform/switch/forwarder_switch.c
        src/platform/switch/sha256_switch.c
        src/platform/switch/install_switch.c
        src/platform/switch/platform_switch.c
        src/platform/switch/system_switch.c
        src/platform/switch/usb_switch.c
    )
else()
    set(PLATFORM_SOURCES
        src/platform/desktop/album_desktop.c
        src/platform/desktop/input_script.c
        src/platform/desktop/install_desktop.c
        src/platform/desktop/platform_desktop.c
        # SHA-256 and AES in C: the Switch uses the instructions of its processor instead
        src/shared/aes128_ctr.c
        src/shared/sha256.c
        src/platform/desktop/system_desktop.c
        src/platform/desktop/usb_desktop.c
    )
endif()

add_executable(aethra ${COMMON_SOURCES} ${PLATFORM_SOURCES})
target_include_directories(aethra PRIVATE src)
target_compile_options(aethra PRIVATE ${AETHRA_WARNING_FLAGS})
target_compile_definitions(aethra PRIVATE AETHRA_VERSION="${PROJECT_VERSION}")

if(NINTENDO_SWITCH)
    # The Switch only has static libraries, their private dependencies must be linked too
    target_compile_options(aethra PRIVATE ${SDL_STATIC_CFLAGS} ${ZSTD_STATIC_CFLAGS})
    target_link_libraries(aethra PRIVATE ${ZSTD_STATIC_LDFLAGS} ${SDL_STATIC_LDFLAGS})

    # The loader of the forwarders is built first, then embedded in Aethra
    include(loader/loader.cmake)
    target_link_libraries(aethra PRIVATE aethra_loader_binaries)

    # Startup logo of the forwarders, made by tools/forwarder-logo
    dkp_add_embedded_binary_library(aethra_logo_binaries
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/forwarder/logo.png"
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/forwarder/startup.gif"
    )
    target_link_libraries(aethra PRIVATE aethra_logo_binaries)

    nx_generate_nacp(
        OUTPUT aethra.nacp
        NAME "Aethra"
        AUTHOR "Yarkis01"
        VERSION "${PROJECT_VERSION}"
    )
    nx_create_nro(aethra
        NACP aethra.nacp
        ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.jpg"
    )
else()
    target_compile_options(aethra PRIVATE ${SDL_CFLAGS} ${ZSTD_CFLAGS})

    set(DESKTOP_LDFLAGS ${SDL_LDFLAGS} ${ZSTD_LDFLAGS})
    # Keep the console in debug builds so that SDL_Log output stays visible
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        list(REMOVE_ITEM DESKTOP_LDFLAGS -mwindows)
    endif()
    target_link_libraries(aethra PRIVATE ${DESKTOP_LDFLAGS})

    if(WIN32)
        target_link_libraries(aethra PRIVATE ws2_32)
    else()
        target_link_libraries(aethra PRIVATE m)
    endif()

    if(WIN32)
        # The DLLs live next to the compiler in MSYS2: copy them so that the simulator starts from Explorer
        get_filename_component(TOOLCHAIN_BIN_DIRECTORY "${CMAKE_C_COMPILER}" DIRECTORY)
        add_custom_command(TARGET aethra POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                -DEXECUTABLE=$<TARGET_FILE:aethra>
                -DSEARCH_DIRECTORY=${TOOLCHAIN_BIN_DIRECTORY}
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/copy_runtime_dlls.cmake"
            VERBATIM
        )
    endif()
endif()

if(AETHRA_BUILD_TESTS AND NOT NINTENDO_SWITCH)
    enable_testing()
    add_subdirectory(tests)
endif()

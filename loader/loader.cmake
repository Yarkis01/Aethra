# Loader of the forwarders: nx-hbloader, made to open the NRO named in its romfs. Included by the main CMakeLists.txt.
# Its program (main) and its config (main.npdm) are embedded in Aethra, which installs them in each forwarder.

# Version of nx-hbloader this copy is based on
set(LOADER_UPSTREAM_VERSION "2.4.5")

# The trampoline is written in assembly
enable_language(ASM)

add_executable(aethra_loader "${CMAKE_CURRENT_LIST_DIR}/source/main.c" "${CMAKE_CURRENT_LIST_DIR}/source/trampoline.s")
target_compile_options(aethra_loader PRIVATE -O2 -ffunction-sections)
target_compile_definitions(aethra_loader PRIVATE VERSION="v${LOADER_UPSTREAM_VERSION}-aethra")
# exit() must never run in the loader: main.c replaces it
target_link_options(aethra_loader PRIVATE -Wl,-wrap,exit)
target_link_libraries(aethra_loader PRIVATE nx)

nx_create_exefs(aethra_loader CONFIG "${CMAKE_CURRENT_LIST_DIR}/hbl.json")

# nx_create_exefs names its files main and main.npdm: copy them under names that make valid C symbols
set(LOADER_EXEFS_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/.dkp-generated/aethra_loader_nsp")
set(LOADER_NSO "${CMAKE_CURRENT_BINARY_DIR}/loader/loader.nso")
set(LOADER_NPDM "${CMAKE_CURRENT_BINARY_DIR}/loader/loader.npdm")
add_custom_command(
    OUTPUT "${LOADER_NSO}" "${LOADER_NPDM}"
    COMMAND ${CMAKE_COMMAND} -E copy "${LOADER_EXEFS_DIRECTORY}/main" "${LOADER_NSO}"
    COMMAND ${CMAKE_COMMAND} -E copy "${LOADER_EXEFS_DIRECTORY}/main.npdm" "${LOADER_NPDM}"
    # The files, not only the target, so that a new build of the loader is copied again
    DEPENDS aethra_loader_nsp "${LOADER_EXEFS_DIRECTORY}/main" "${LOADER_EXEFS_DIRECTORY}/main.npdm"
    COMMENT "Preparing the loader for embedding"
    VERBATIM
)
add_custom_target(aethra_loader_files DEPENDS "${LOADER_NSO}" "${LOADER_NPDM}")
dkp_set_target_file(aethra_loader_files "${LOADER_NSO}" "${LOADER_NPDM}")

# Gives loader_nso, loader_nso_size, loader_npdm and loader_npdm_size, declared in loader_nso.h and loader_npdm.h
dkp_add_embedded_binary_library(aethra_loader_binaries aethra_loader_files)

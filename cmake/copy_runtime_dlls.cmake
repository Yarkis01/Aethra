# Copies the DLLs the desktop executable needs next to it, so that it starts from Explorer
# without the MSYS2 bin folder in the PATH.
#
# Run in script mode: cmake -DEXECUTABLE=<exe> -DSEARCH_DIRECTORY=<msys2 bin folder> -P copy_runtime_dlls.cmake

# Match the excluded paths with '/' separators whatever Windows returns
if(POLICY CMP0207)
    cmake_policy(SET CMP0207 NEW)
endif()

# MSYS2 ships sdl2-compat: its SDL2.dll loads SDL3.dll at runtime, so no import table lists it
set(dynamically_loaded_libraries "")
if(EXISTS "${SEARCH_DIRECTORY}/SDL3.dll")
    list(APPEND dynamically_loaded_libraries "${SEARCH_DIRECTORY}/SDL3.dll")
endif()

file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${EXECUTABLE}"
    LIBRARIES ${dynamically_loaded_libraries}
    RESOLVED_DEPENDENCIES_VAR resolved_dependencies
    UNRESOLVED_DEPENDENCIES_VAR unresolved_dependencies
    # Copies from a previous build sit next to the executable: those are resolved below
    CONFLICTING_DEPENDENCIES_PREFIX conflicting
    DIRECTORIES "${SEARCH_DIRECTORY}"
    # Windows API sets and system libraries are always available
    PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-"
    POST_EXCLUDE_REGEXES "^[A-Za-z]:/[Ww][Ii][Nn][Dd][Oo][Ww][Ss]/"
)

# Prefer the MSYS2 copy over the one already next to the executable, so that updates are picked up
foreach(file_name IN LISTS conflicting_FILENAMES)
    list(APPEND resolved_dependencies "${SEARCH_DIRECTORY}/${file_name}")
endforeach()

get_filename_component(executable_directory "${EXECUTABLE}" DIRECTORY)
foreach(dependency IN LISTS resolved_dependencies dynamically_loaded_libraries)
    file(COPY "${dependency}" DESTINATION "${executable_directory}")
endforeach()

foreach(dependency IN LISTS unresolved_dependencies)
    message(WARNING "Runtime dependency not found: ${dependency}")
endforeach()

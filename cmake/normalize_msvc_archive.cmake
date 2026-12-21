# Rebuild a static archive from basenames while the working directory is the
# object directory.  MSVC's librarian embeds the spelling of each input path;
# absolute object paths otherwise make archives depend on the build directory.
# Invoked only for the reproducible, static MSVC library target.

foreach(variable IN ITEMS VIBRA_LIB_EXE VIBRA_ARCHIVE VIBRA_OBJECT_DIR VIBRA_CMAKE)
    if(NOT DEFINED ${variable} OR "${${variable}}" STREQUAL "")
        message(FATAL_ERROR "normalize_msvc_archive.cmake: ${variable} is required")
    endif()
endforeach()

file(GLOB object_paths LIST_DIRECTORIES false "${VIBRA_OBJECT_DIR}/*.obj")
if(NOT object_paths)
    message(FATAL_ERROR "No object files found in ${VIBRA_OBJECT_DIR}")
endif()
set(object_names "")
foreach(object_path IN LISTS object_paths)
    get_filename_component(object_name "${object_path}" NAME)
    list(APPEND object_names "${object_name}")
endforeach()
list(SORT object_names)

set(normalized_archive "${VIBRA_OBJECT_DIR}/vibra_portable.reproducible.lib")
execute_process(
    COMMAND "${VIBRA_LIB_EXE}" /nologo /Brepro "/out:${normalized_archive}" ${object_names}
    WORKING_DIRECTORY "${VIBRA_OBJECT_DIR}"
    RESULT_VARIABLE lib_result
    OUTPUT_VARIABLE lib_stdout
    ERROR_VARIABLE lib_stderr)
if(NOT lib_result EQUAL 0)
    message(FATAL_ERROR "Reproducible archive rebuild failed (${lib_result}): ${lib_stdout}${lib_stderr}")
endif()
execute_process(
    COMMAND "${VIBRA_CMAKE}" -E copy_if_different "${normalized_archive}" "${VIBRA_ARCHIVE}"
    RESULT_VARIABLE copy_result
    ERROR_VARIABLE copy_stderr)
if(NOT copy_result EQUAL 0)
    message(FATAL_ERROR "Could not replace archive ${VIBRA_ARCHIVE}: ${copy_stderr}")
endif()
file(REMOVE "${normalized_archive}")
list(LENGTH object_names object_count)
message(STATUS "Normalized reproducible archive: ${object_count} objects")

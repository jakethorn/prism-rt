# The $ORIGIN-relative RUNPATH of an installed Linux binary (cmake/PrismRelocatableInstall.cmake).
# In: PRISM_RPATH_DESTINATION (the binary's directory, relative to the prefix), PRISM_RPATH_LIBDIR (the
# prism libraries' directory, relative to the prefix), PRISM_RPATH_DEPENDENCY_DIRS (the dependencies'
# library directories, absolute), PRISM_RPATH_EXTRA (entries kept as they are).
# - At configure time (PRISM_RPATH_PREFIX set): PRISM_RUNPATH, the entries for that prefix.
# - At install time (install(CODE), PRISM_RPATH_FILE set to the binary's file name): the installed
#   binary's RUNPATH is set to the entries for the prefix being installed to (CMAKE_INSTALL_PREFIX as
#   cmake --install --prefix sets it; DESTDIR is not part of the final location).
if(DEFINED PRISM_RPATH_PREFIX)
    set(_prism_rpath_prefix "${PRISM_RPATH_PREFIX}")
else()
    set(_prism_rpath_prefix "${CMAKE_INSTALL_PREFIX}")
endif()
get_filename_component(_prism_rpath_prefix "${_prism_rpath_prefix}" ABSOLUTE)
set(_prism_rpath_origin "${_prism_rpath_prefix}/${PRISM_RPATH_DESTINATION}")
set(PRISM_RUNPATH "")
foreach(_prism_rpath_dir "${_prism_rpath_prefix}/${PRISM_RPATH_LIBDIR}" ${PRISM_RPATH_DEPENDENCY_DIRS})
    file(RELATIVE_PATH _prism_rpath_relative "${_prism_rpath_origin}" "${_prism_rpath_dir}")
    if(_prism_rpath_relative STREQUAL "")
        list(APPEND PRISM_RUNPATH "$ORIGIN")
    else()
        list(APPEND PRISM_RUNPATH "$ORIGIN/${_prism_rpath_relative}")
    endif()
endforeach()
list(APPEND PRISM_RUNPATH ${PRISM_RPATH_EXTRA})
list(REMOVE_DUPLICATES PRISM_RUNPATH)

if(NOT DEFINED PRISM_RPATH_PREFIX AND DEFINED PRISM_RPATH_FILE)
    set(_prism_rpath_file "$ENV{DESTDIR}${_prism_rpath_prefix}/${PRISM_RPATH_DESTINATION}/${PRISM_RPATH_FILE}")
    if(EXISTS "${_prism_rpath_file}" AND NOT IS_SYMLINK "${_prism_rpath_file}")
        list(JOIN PRISM_RUNPATH ":" _prism_rpath_value)
        file(RPATH_SET FILE "${_prism_rpath_file}" NEW_RPATH "${_prism_rpath_value}")
    endif()
endif()

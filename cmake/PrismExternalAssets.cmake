# Tests over assets that are not in the repository (large scene suites, material libraries).
# PRISM_TEST_ASSET_ROOTS: a list of folders, set in the git-ignored
# cmake/PrismLocalDependencies.cmake or on the command line (-DPRISM_TEST_ASSET_ROOTS=a;b).
# A test that needs an external asset asks prism_find_external_asset for it: the first root
# that holds the relative path wins. A missing asset registers no test and prints one configure
# status line; tests over found assets carry the label `external`.

set(PRISM_TEST_ASSET_ROOTS "${PRISM_TEST_ASSET_ROOTS}" CACHE STRING
    "Folders holding external test assets (a list); tests over assets found there are labelled external")

# prism_find_external_asset(<out var> <path relative to an asset root>): the absolute path, or
# empty (with a status line) when no root holds it.
function(prism_find_external_asset out relative)
    foreach(_root IN LISTS PRISM_TEST_ASSET_ROOTS)
        if(EXISTS "${_root}/${relative}")
            set(${out} "${_root}/${relative}" PARENT_SCOPE)
            return()
        endif()
    endforeach()
    if(PRISM_TEST_ASSET_ROOTS)
        message(STATUS "PrismRT: external asset ${relative} is in none of PRISM_TEST_ASSET_ROOTS: its tests are not registered")
    else()
        message(STATUS "PrismRT: external asset ${relative} not registered (PRISM_TEST_ASSET_ROOTS is empty)")
    endif()
    set(${out} "" PARENT_SCOPE)
endfunction()

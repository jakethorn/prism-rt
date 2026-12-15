# Tests of textures served from memory by memtex (docs/in_memory_textures.md):
# its Ar resolver ("memtex:" URIs) and Hio image plugin, which PrismRT reads at
# run time without linking them. Registered only when a memtex package is found
# (memtex_DIR, a cache or environment variable naming its lib/cmake/memtex);
# without it nothing here is registered.
#
# prism_memtex_test publishes raw pixels in its own process and renders them
# through the SDK (prism::usd::Load) and through hdPrism in a Hydra host of the
# same process:
# - render: memtex and file textures render bit-identically in each front end,
#   and the SDK image matches the Hydra one (the CLI-vs-Hydra parity check:
#   the CLI cannot see another process's textures);
# - republish material|dome: a republished texture reaches a new renderer, and
#   an open Hydra session after ReloadResource or a versioned URI edit.
if(NOT TARGET hdPrism OR NOT TARGET prism_compare_images)
    return()
endif()
if(CMAKE_VERSION VERSION_LESS 3.22)
    message(STATUS "PrismRT: memtex tests need CMake 3.22 (ENVIRONMENT_MODIFICATION); skipped")
    return()
endif()
if(NOT memtex_DIR AND DEFINED ENV{memtex_DIR})
    set(memtex_DIR "$ENV{memtex_DIR}")
endif()
find_package(memtex CONFIG QUIET)
if(NOT memtex_FOUND OR NOT TARGET memtex::memtex OR NOT MEMTEX_PLUGIN_DIR)
    message(STATUS "PrismRT: memtex not found (memtex_DIR); no in-memory texture tests")
    return()
endif()
message(STATUS "PrismRT: in-memory texture tests with memtex ${memtex_VERSION} (${MEMTEX_PLUGIN_DIR})")

add_executable(prism_memtex_test tests/hydra/memtex_test.cpp)
prism_enable_long_paths(prism_memtex_test)
target_include_directories(prism_memtex_test PRIVATE ${PXR_INCLUDE_DIRS})
target_link_libraries(prism_memtex_test PRIVATE
    PrismRT::core hd hdx usdImaging ${PXR_LIBRARIES} OpenImageIO::OpenImageIO memtex::memtex)
set_target_properties(prism_memtex_test PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_BINARY_DIR}/hydra/plugin>")
add_dependencies(prism_memtex_test hdPrism)

get_target_property(_prism_memtex_dll memtex::memtex IMPORTED_LOCATION_RELWITHDEBINFO)
if(NOT _prism_memtex_dll)
    get_target_property(_prism_memtex_dll memtex::memtex IMPORTED_LOCATION_RELEASE)
endif()
set(_prism_memtex_bin "")
if(_prism_memtex_dll)
    get_filename_component(_prism_memtex_bin "${_prism_memtex_dll}" DIRECTORY)
endif()

set(_dir "${CMAKE_BINARY_DIR}/memtex")
set(_tests prism_memtex_render prism_memtex_formats prism_memtex_republish_material
    prism_memtex_republish_dome prism_memtex_watch)
add_test(NAME prism_memtex_render COMMAND prism_memtex_test render "${_dir}/render")
add_test(NAME prism_memtex_formats COMMAND prism_memtex_test formats "${_dir}/formats")
add_test(NAME prism_memtex_republish_material COMMAND prism_memtex_test republish "${_dir}/material" material)
add_test(NAME prism_memtex_republish_dome COMMAND prism_memtex_test republish "${_dir}/dome" dome)
add_test(NAME prism_memtex_watch COMMAND prism_memtex_test watch "${_dir}/watch")
set_tests_properties(${_tests} PROPERTIES
    ENVIRONMENT "${_prism_test_environment};PRISM_DISABLE_VULKAN=1;PRISM_DEVICE=cpu"
    TIMEOUT 900)
# A cache of their own (the republish tests check that nothing of the
# textures reaches its persistent folders).
foreach(_test IN LISTS _tests)
    string(REPLACE "prism_memtex_" "" _name "${_test}")
    set_property(TEST ${_test} APPEND PROPERTY ENVIRONMENT "PRISM_TEST_CACHE_DIR=${_dir}/cache_${_name}")
endforeach()
set_tests_properties(prism_memtex_render PROPERTIES FIXTURES_SETUP prism_memtex_render)
foreach(_test IN LISTS _tests)
    set_property(TEST ${_test} APPEND PROPERTY ENVIRONMENT_MODIFICATION
        "PXR_PLUGINPATH_NAME=path_list_append:${MEMTEX_PLUGIN_DIR}")
    if(WIN32 AND _prism_memtex_bin)
        set_property(TEST ${_test} APPEND PROPERTY ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${_prism_memtex_bin}")
    endif()
endforeach()

# The parity of the two front ends, with the tolerances of the CLI-vs-Hydra
# fixtures (prism_add_parity_fixture), for memtex and file textures.
foreach(_source IN ITEMS memtex file)
    add_test(NAME prism_memtex_parity_${_source}_match
        COMMAND prism_compare_images "${_dir}/render/sdk_${_source}.exr" "${_dir}/render/hydra_${_source}.exr"
            --tolerance 0.01 --mean-tolerance 0.01)
    set_tests_properties(prism_memtex_parity_${_source}_match PROPERTIES FIXTURES_REQUIRED prism_memtex_render)
endforeach()

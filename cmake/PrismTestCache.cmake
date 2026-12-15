# The cache directory of every test: tests never read, fill or trim the user's
# own cache.

# Gives each test of the current directory that names no cache directory in its
# ENVIRONMENT the build tree's shared one. A test that names its own (to run
# cold, or to test the cache itself) keeps it. Call it after the directory's
# last add_test: tests of other directories are not seen.
function(prism_isolate_test_caches)
    get_property(_tests DIRECTORY PROPERTY TESTS)
    foreach(_test IN LISTS _tests)
        get_test_property(${_test} ENVIRONMENT _env)
        if(NOT "${_env}" MATCHES "(^|;)PRISM_CACHE_DIR=")
            set_property(TEST ${_test} APPEND PROPERTY ENVIRONMENT
                "PRISM_CACHE_DIR=${CMAKE_BINARY_DIR}/test-cache")
        endif()
    endforeach()
endfunction()

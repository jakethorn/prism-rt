# A texture cache that cannot take the prepared files must not change the
# image: the textures are served from memory and a warning names the cache.
# Renders the scene with a writable cache, then with prepared files that
# fail to write (a full disk, injected) and with a cache folder that is
# read-only, and compares the images.
# -DRENDER=<PrismRT> -DCOMPARE=<prism_compare_images> -DSCENE=<scene>
# -DWORK=<scratch directory>
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

set(args --scene "${SCENE}" --camera /World/Camera --width 64 --height 32 --spp 64
    --adaptive-threshold 0 --seed 0 --device cpu)

function(render name cache)
    set(ENV{PRISM_CACHE_DIR} "${cache}")
    execute_process(COMMAND "${RENDER}" ${args} --output "${WORK}/${name}.exr"
        RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE err)
    set(${name}_rc ${rc} PARENT_SCOPE)
    set(${name}_log "${out}${err}" PARENT_SCOPE)
endfunction()

# Reference: everything writable.
file(MAKE_DIRECTORY "${WORK}/cache_ref")
render(ref "${WORK}/cache_ref")
if(NOT ref_rc EQUAL 0)
    message(FATAL_ERROR "the reference render failed (${ref_rc}):\n${ref_log}")
endif()

# Prepared files that fail to write.
file(MAKE_DIRECTORY "${WORK}/cache_full")
set(ENV{PRISM_TEST_TEXTURE_WRITE_FAIL_AFTER} 100)
render(full "${WORK}/cache_full")
unset(ENV{PRISM_TEST_TEXTURE_WRITE_FAIL_AFTER})
if(NOT full_rc EQUAL 0)
    message(FATAL_ERROR "the render with failing cache writes failed (${full_rc}):\n${full_log}")
endif()
if(NOT full_log MATCHES "cannot write the texture cache")
    message(FATAL_ERROR "no warning about the texture cache:\n${full_log}")
endif()
if(full_log MATCHES "magenta|lookup failed")
    message(FATAL_ERROR "texture lookups failed:\n${full_log}")
endif()
string(REGEX MATCHALL "cannot write the texture cache" warnings "${full_log}")
list(LENGTH warnings warning_count)
if(NOT warning_count EQUAL 1)
    message(FATAL_ERROR "the cache problem was reported ${warning_count} times:\n${full_log}")
endif()
execute_process(COMMAND "${COMPARE}" "${WORK}/ref.exr" "${WORK}/full.exr" --exact
    RESULT_VARIABLE same OUTPUT_VARIABLE same_out ERROR_VARIABLE same_err)
if(NOT same EQUAL 0)
    message(FATAL_ERROR "the image with failing cache writes differs:\n${same_out}${same_err}")
endif()

# A read-only cache (folders and files) holding what the first run made
# except the prepared textures.
file(COPY "${WORK}/cache_ref/" DESTINATION "${WORK}/cache_ro")
file(GLOB prepared "${WORK}/cache_ro/v2/*.tx.exr" "${WORK}/cache_ro/v2/*.gpu")
if(prepared)
    file(REMOVE ${prepared})
endif()
# On Windows the deny goes on every folder and file (/T): folders made by an
# elevated administrator carry an explicit Administrators allow, which wins
# over an inherited deny.
if(WIN32)
    execute_process(COMMAND icacls "${WORK}/cache_ro" /deny "*S-1-1-0:(OI)(CI)(WD,AD)" /T
        RESULT_VARIABLE denied OUTPUT_QUIET)
    if(NOT denied EQUAL 0)
        message(FATAL_ERROR "icacls could not make the cache read-only (${denied})")
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E touch "${WORK}/cache_ro/v2/probe.txt"
        RESULT_VARIABLE touched OUTPUT_QUIET ERROR_QUIET)
    if(touched EQUAL 0)
        message(FATAL_ERROR "the read-only cache still takes new files")
    endif()
else()
    execute_process(COMMAND chmod -R a-w "${WORK}/cache_ro")
endif()
render(ro "${WORK}/cache_ro")
if(WIN32)
    execute_process(COMMAND icacls "${WORK}/cache_ro" /remove:d "*S-1-1-0" /T OUTPUT_QUIET)
else()
    execute_process(COMMAND chmod -R u+w "${WORK}/cache_ro")
endif()
if(NOT ro_rc EQUAL 0)
    message(FATAL_ERROR "the render with a read-only cache failed (${ro_rc}):\n${ro_log}")
endif()
if(NOT ro_log MATCHES "cannot write the texture cache")
    message(FATAL_ERROR "no warning about the read-only texture cache:
${ro_log}")
endif()
execute_process(COMMAND "${COMPARE}" "${WORK}/ref.exr" "${WORK}/ro.exr" --exact
    RESULT_VARIABLE same OUTPUT_VARIABLE same_out ERROR_VARIABLE same_err)
if(NOT same EQUAL 0)
    message(FATAL_ERROR "the image with a read-only cache differs:\n${same_out}${same_err}")
endif()
file(REMOVE_RECURSE "${WORK}")

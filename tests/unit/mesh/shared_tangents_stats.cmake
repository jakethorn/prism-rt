# prism:geometry:sharedTangents auto never holds more vertices, triangles or meshes than
# off, and merges the geometry whose materials are free of the tangent frame
# (tests/hydra/fixtures/shared_tangents_groups.usda). Run as
#   cmake -DRENDER=<prism_hydra_render> -DSCENE=<usda> -DOUT=<dir> -P shared_tangents_stats.cmake
file(MAKE_DIRECTORY "${OUT}")
foreach(mode off auto on)
    execute_process(
        COMMAND "${RENDER}" "${SCENE}" /World/Camera "${OUT}/${mode}.exr"
            32 32 1 --adaptive-threshold 0 --shared-tangents ${mode}
        OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE code)
    if(NOT code EQUAL 0)
        message(FATAL_ERROR "prism_hydra_render --shared-tangents ${mode} failed (${code}): ${err}")
    endif()
    foreach(stat vertexCount triangleCount meshCount)
        if(NOT out MATCHES "Render stat ${stat}: ([0-9]+)")
            message(FATAL_ERROR "no ${stat} stat for ${mode}: ${out}")
        endif()
        set(${stat}_${mode} ${CMAKE_MATCH_1})
    endforeach()
    message(STATUS "${mode}: vertices ${vertexCount_${mode}} triangles ${triangleCount_${mode}} meshes ${meshCount_${mode}}")
endforeach()
foreach(stat vertexCount triangleCount meshCount)
    if(${stat}_auto GREATER ${stat}_off)
        message(FATAL_ERROR "auto holds more ${stat} than off: ${${stat}_auto} > ${${stat}_off}")
    endif()
endforeach()
# Other merges (its material is free); Plain and Mapped share geometry with different materials: unmerged.
if(NOT vertexCount_auto LESS vertexCount_off)
    message(FATAL_ERROR "auto merged nothing: ${vertexCount_auto} vs ${vertexCount_off}")
endif()
if(NOT vertexCount_on LESS vertexCount_auto)
    message(FATAL_ERROR "on should merge more than auto: ${vertexCount_on} vs ${vertexCount_auto}")
endif()

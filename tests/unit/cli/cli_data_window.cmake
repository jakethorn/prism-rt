# --data-window (docs/hydra.md): the flag renders only a window of the image
# (NDC, y up) and takes precedence over a product's authored dataWindowNDC.
# The fixture's second product authors another window; with the flag its EXR
# must hold the flag's window (columns 24-71, rows 6-50 of 96x64), whose
# normals equal the full frame's pixels exactly and whose colour matches
# (prism_render_settings_test --check-crop; the colour's samples are seeded
# per data window, so it is compared within noise, not bit for bit).
# -DPRISMRT=<exe> -DSCENE=<scene> -DCHECK=<prism_render_settings_test> -DOUTPUT=<dir>
set(common --scene "${SCENE}" --render-settings /Render/Settings --spp 16 --adaptive-threshold 0
           --seed 1 --device cpu --no-progress)
file(REMOVE_RECURSE "${OUTPUT}")
foreach(run full window)
    set(extra)
    if(run STREQUAL "window")
        set(extra --data-window 0.25,0.2,0.75,0.9)
    endif()
    execute_process(COMMAND "${PRISMRT}" ${common} ${extra} --output-dir "${OUTPUT}/${run}"
        RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "the ${run} run exited ${result}:\n${out}\n${err}")
    endif()
endforeach()
execute_process(COMMAND "${CHECK}" --check-crop "${OUTPUT}/full/window_full.exr" "${OUTPUT}/window/window_flag.exr"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
message(STATUS "${out}")
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the flag's window is not the full frame's region (${result}):\n${out}\n${err}")
endif()
# Both products of the flagged run hold the flag's window, not the authored one.
execute_process(COMMAND "${CHECK}" --check-crop "${OUTPUT}/full/window_full.exr" "${OUTPUT}/window/window_full.exr"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the unauthored product did not take the flag's window (${result}):\n${out}\n${err}")
endif()
# A window reaching outside the image (overscan) renders the part inside, with a warning.
execute_process(COMMAND "${PRISMRT}" ${common} --data-window -0.1,-0.1,1.1,1.1 --output-dir "${OUTPUT}/overscan"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT result EQUAL 0 OR NOT err MATCHES "overscan is not supported")
    message(FATAL_ERROR "an overscan --data-window must render the image with a warning (${result}):\n${out}\n${err}")
endif()
# An empty window is an error.
execute_process(COMMAND "${PRISMRT}" ${common} --data-window 0.5,0.5,0.5,0.6 --output-dir "${OUTPUT}/bad"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(result EQUAL 0)
    message(FATAL_ERROR "an empty --data-window must fail")
endif()

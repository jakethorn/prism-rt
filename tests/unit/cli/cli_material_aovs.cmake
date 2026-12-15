# --material-aov (docs/hydra.md): material outputs written as EXR layers.
# USD (tests/hydra/fixtures/material_aovs.usda): the layers' values, the colour
# bit-identical with and without them, the same template sharing (the loader's
# "template bindings" count), an output that fails (a warning, exit 0) and the
# same under --strict (exit 1, no image). glTF and OBJ: a base_color layer.
# -DPRISMRT=<exe> -DCHECK=<prism_material_aovs_usd_test> -DFIXTURES=<dir>
# -DSTRICT_DIR=<tests/strict> -DOUTPUT=<prefix>
# The checks expect the authored colours as the layers' values: untagged
# colours are read as working-space values (--untagged-colors working).
set(usd --scene "${FIXTURES}/material_aovs.usda" --camera /World/Camera --width 20 --height 8 --spp 4
        --adaptive-threshold 0 --device cpu --no-progress --untagged-colors working)
set(aovs --material-aov rough=specular_roughness --material-aov base_color --material-aov coat
         --material-aov half=NG/Mul/in2)
file(REMOVE "${OUTPUT}.plain.exr" "${OUTPUT}.aovs.exr" "${OUTPUT}.failing.exr" "${OUTPUT}.strict.exr")

function(run name)
    execute_process(COMMAND "${PRISMRT}" ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    set(${name}_result "${result}" PARENT_SCOPE)
    set(${name}_out "${out}" PARENT_SCOPE)
    set(${name}_err "${err}" PARENT_SCOPE)
endfunction()

function(templates text variable)
    string(REGEX MATCH "[0-9]+ compiled \\([0-9]+ folded\\), [0-9]+ template bindings" line "${text}")
    set(${variable} "${line}" PARENT_SCOPE)
endfunction()

# The loader's counts depend on the material cache: a first run on an empty
# cache reports one template binding less than a run that finds the published
# programs. The test owns its cache, starts it empty and warms it with one
# render, so the two runs it compares see the same cache state.
set(ENV{PRISM_CACHE_DIR} "${OUTPUT}.cache")
file(REMOVE_RECURSE "${OUTPUT}.cache")
run(warmup ${usd} --output "${OUTPUT}.plain.exr")
if(NOT warmup_result EQUAL 0)
    message(FATAL_ERROR "the warm-up render exited ${warmup_result}:\n${warmup_out}\n${warmup_err}")
endif()
run(plain ${usd} --output "${OUTPUT}.plain.exr")
if(NOT plain_result EQUAL 0)
    message(FATAL_ERROR "the plain render exited ${plain_result}:\n${plain_out}\n${plain_err}")
endif()
run(aovs ${usd} ${aovs} --output "${OUTPUT}.aovs.exr")
if(NOT aovs_result EQUAL 0)
    message(FATAL_ERROR "the render with material AOVs exited ${aovs_result}:\n${aovs_out}\n${aovs_err}")
endif()
templates("${plain_out}" plain_templates)
templates("${aovs_out}" aovs_templates)
if(plain_templates STREQUAL "" OR NOT plain_templates STREQUAL aovs_templates)
    message(FATAL_ERROR "material AOVs changed the materials' compiles and sharing: '${plain_templates}' vs '${aovs_templates}'")
endif()
if(plain_templates MATCHES ", 0 template bindings")
    message(FATAL_ERROR "B and C should share one program (a template binding): '${plain_templates}'")
endif()
execute_process(COMMAND "${CHECK}" --check-exr "${OUTPUT}.plain.exr" "${OUTPUT}.aovs.exr"
    RESULT_VARIABLE checked OUTPUT_VARIABLE check_out ERROR_VARIABLE check_err)
if(NOT checked EQUAL 0)
    message(FATAL_ERROR "the EXR check failed:\n${check_out}\n${check_err}")
endif()

# A source that resolves but is not a value: a warning naming the material
# and the output; the run still succeeds.
run(failing ${usd} --material-aov file=NG/Mul --output "${OUTPUT}.failing.exr")
if(NOT failing_result EQUAL 0 OR NOT EXISTS "${OUTPUT}.failing.exr")
    message(FATAL_ERROR "a failed output must not fail the run (${failing_result}):\n${failing_out}\n${failing_err}")
endif()
if(NOT failing_err MATCHES "/World/Looks/B: output 'file'")
    message(FATAL_ERROR "no warning names the failed output:\n${failing_err}")
endif()
run(strict ${usd} --strict --material-aov file=NG/Mul --output "${OUTPUT}.strict.exr")
if(strict_result EQUAL 0 OR EXISTS "${OUTPUT}.strict.exr")
    message(FATAL_ERROR "--strict must fail on a failed output (${strict_result}):\n${strict_out}\n${strict_err}")
endif()
if(NOT strict_err MATCHES "strict mode: [0-9]+ material problem" OR NOT strict_err MATCHES "output 'file'")
    message(FATAL_ERROR "the strict message must name the output:\n${strict_err}")
endif()

# glTF and OBJ materials: their converted documents have base_color.
foreach(scene strict_gltf_ok.gltf strict_obj_ok.obj)
    set(out "${OUTPUT}.${scene}.exr")
    file(REMOVE "${out}")
    run(other --scene "${STRICT_DIR}/${scene}" --camera-position 0,0,4 --camera-target 0,0,0 --env-color 1,1,1
        --width 32 --height 32 --spp 2 --adaptive-threshold 0 --device cpu --no-progress
        --material-aov base_color --output "${out}")
    if(NOT other_result EQUAL 0)
        message(FATAL_ERROR "${scene} with --material-aov exited ${other_result}:\n${other_out}\n${other_err}")
    endif()
    execute_process(COMMAND "${CHECK}" --check-layer "${out}" base_color
        RESULT_VARIABLE checked OUTPUT_VARIABLE check_out ERROR_VARIABLE check_err)
    if(NOT checked EQUAL 0)
        message(FATAL_ERROR "${scene}: the base_color layer check failed:\n${check_out}\n${check_err}")
    endif()
endforeach()

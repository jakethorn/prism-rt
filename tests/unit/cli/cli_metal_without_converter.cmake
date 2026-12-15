# Without Apple's Metal shader converter library, a build with SPIRV-Cross
# still renders on the Metal device: PRISM_METAL_SHADER_PATH unset chooses the
# SPIRV-Cross path when the converter cannot be loaded.
# -DPRISMRT=<exe> -DSCENE=<usda> -DOUTPUT=<image> -DCACHE=<dir>
file(REMOVE_RECURSE "${CACHE}")
file(REMOVE "${OUTPUT}")
set(ENV{PRISM_CACHE_DIR} "${CACHE}")
set(ENV{PRISM_METAL_IR_CONVERTER} "${CACHE}/missing/libmetalirconverter.dylib")
unset(ENV{PRISM_METAL_SHADER_PATH})
unset(ENV{PRISM_DEVICE})
execute_process(COMMAND "${PRISMRT}" --scene "${SCENE}" --camera /World/Camera --width 32 --height 32 --spp 4
        --adaptive-threshold 0 --seed 1 --denoise none --no-progress --device metal --output "${OUTPUT}"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the Metal render failed without the shader converter (${result}):\n${out}\n${err}")
endif()
if(NOT err MATCHES "Metal shader converter not found; using the SPIRV-Cross path")
    message(FATAL_ERROR "the device did not say it uses the SPIRV-Cross path:\n${err}")
endif()
if(NOT EXISTS "${OUTPUT}")
    message(FATAL_ERROR "the render wrote no image")
endif()

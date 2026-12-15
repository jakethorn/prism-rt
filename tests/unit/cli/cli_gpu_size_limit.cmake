# An image that does not fit the GPU's buffer limits must stop the CLI with a
# descriptive error and write no image. The limit is lowered with
# PRISM_GPU_MAX_BUFFER_BYTES so a small image hits it.
# -DPRISMRT=<exe> -DSCENE=<usda> -DOUTPUT=<png>
file(REMOVE "${OUTPUT}")
set(ENV{PRISM_GPU_MAX_BUFFER_BYTES} 1000)
execute_process(
    COMMAND "${PRISMRT}" --scene "${SCENE}" --camera /World/Camera --width 32 --height 32 --spp 4 --adaptive-threshold 0
            --device vulkan --output "${OUTPUT}"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(result EQUAL 0)
    message(FATAL_ERROR "PrismRT exited 0 for an image over the GPU buffer limit:\n${out}\n${err}")
endif()
if(NOT err MATCHES "a 32x32 image does not fit the GPU: the accumulation buffer needs 32768 bytes and the device allows 1000 bytes")
    message(FATAL_ERROR "missing the descriptive size-limit message:\n${err}")
endif()
if(EXISTS "${OUTPUT}")
    message(FATAL_ERROR "PrismRT wrote ${OUTPUT} for an image over the GPU buffer limit")
endif()

# The same render without the hook succeeds.
unset(ENV{PRISM_GPU_MAX_BUFFER_BYTES})
execute_process(
    COMMAND "${PRISMRT}" --scene "${SCENE}" --camera /World/Camera --width 32 --height 32 --spp 4 --adaptive-threshold 0
            --device vulkan --output "${OUTPUT}"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT result EQUAL 0 OR NOT EXISTS "${OUTPUT}")
    message(FATAL_ERROR "the render without the limit hook failed (${result}):\n${out}\n${err}")
endif()

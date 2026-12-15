# The CLI offers a scene file to the USD loader when OpenUSD has a file format for its
# extension: here a test-only format plugin for ".prismtest" found through
# PXR_PLUGINPATH_NAME. An extension no format claims keeps the "Unsupported scene format" error.
# -DPRISMRT=<exe> -DPLUGIN_DIR=<dir with plugInfo.json> -DWORK_DIR=<dir>
file(MAKE_DIRECTORY "${WORK_DIR}")
file(WRITE "${WORK_DIR}/scene.prismtest" "ignored\n")
file(WRITE "${WORK_DIR}/scene.unknownext" "ignored\n")
file(REMOVE "${WORK_DIR}/plugin_format.png")

if(WIN32)
    set(_sep ";")
else()
    set(_sep ":")
endif()
if(DEFINED ENV{PXR_PLUGINPATH_NAME} AND NOT "$ENV{PXR_PLUGINPATH_NAME}" STREQUAL "")
    set(ENV{PXR_PLUGINPATH_NAME} "${PLUGIN_DIR}${_sep}$ENV{PXR_PLUGINPATH_NAME}")
else()
    set(ENV{PXR_PLUGINPATH_NAME} "${PLUGIN_DIR}")
endif()

execute_process(
    COMMAND "${PRISMRT}" --scene "${WORK_DIR}/scene.prismtest" --camera /World/Camera --width 32 --height 32
            --spp 2 --adaptive-threshold 0 --device cpu --output "${WORK_DIR}/plugin_format.png"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT result EQUAL 0 OR NOT EXISTS "${WORK_DIR}/plugin_format.png")
    message(FATAL_ERROR "the plugin-format scene did not render (${result}):\n${out}\n${err}")
endif()

execute_process(
    COMMAND "${PRISMRT}" --scene "${WORK_DIR}/scene.unknownext" --camera-position 0,0,4 --camera-target 0,0,0 --width 32 --height 32
            --spp 2 --adaptive-threshold 0 --device cpu --output "${WORK_DIR}/unknown.png"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(result EQUAL 0)
    message(FATAL_ERROR "PrismRT exited 0 for an unknown scene extension:\n${out}\n${err}")
endif()
if(NOT err MATCHES "Unsupported scene format: '.unknownext'" OR NOT err MATCHES "file-format")
    message(FATAL_ERROR "missing the unsupported-format message:\n${out}\n${err}")
endif()

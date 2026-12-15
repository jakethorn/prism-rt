# The internal include root: sources include paths relative to src/ or shaders/
# ("device/gpu/gpu_scene.h", "integrator/path_tracer.h"), and the public headers as
# "prism/...". Linked PRIVATE by every target that compiles repository sources;
# the SDK interface stays include/ only.
if(NOT TARGET prism_internal_headers)
    get_filename_component(_prism_repo_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
    add_library(prism_internal_headers INTERFACE)
    target_include_directories(prism_internal_headers INTERFACE
        "$<BUILD_INTERFACE:${_prism_repo_root}/src>"
        "$<BUILD_INTERFACE:${_prism_repo_root}/shaders>"
        "$<BUILD_INTERFACE:${_prism_repo_root}/include>")
endif()

# Links the include root into every compiled target defined in `directory`.
function(prism_link_internal_headers directory)
    get_property(_targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
    foreach(_target IN LISTS _targets)
        get_target_property(_type ${_target} TYPE)
        if(_type MATCHES "^(EXECUTABLE|STATIC_LIBRARY|SHARED_LIBRARY|MODULE_LIBRARY|OBJECT_LIBRARY)$")
            # A static library's private links are part of its exported interface ($<LINK_ONLY:>);
            # the include root is not installed (cmake/PrismPackage.cmake).
            target_link_libraries(${_target} PRIVATE $<BUILD_INTERFACE:prism_internal_headers>)
        endif()
    endforeach()
endfunction()

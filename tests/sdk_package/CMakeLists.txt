# A program built against an installed SDK through its CMake package (prism_sdk_package_test,
# run_package_test.cmake): find_package(Prism CONFIG) and every component's imported target.
cmake_minimum_required(VERSION 3.20)
# As the main project: a user-wide 'vcpkg integrate install' would copy its own libraries beside the programs.
if(CMAKE_GENERATOR MATCHES "^Visual Studio")
    list(APPEND CMAKE_VS_GLOBALS "VcpkgEnabled=false")
endif()
project(PrismSdkPackage LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Prism 1.0 CONFIG REQUIRED)
if(NOT Prism_VERSION VERSION_GREATER_EQUAL 1.0)
    message(FATAL_ERROR "Prism_VERSION is '${Prism_VERSION}'")
endif()

# The core alone: no other package (found first, without components, as a user of it would).
add_executable(prism_package_core core.cpp)
target_link_libraries(prism_package_core PRIVATE Prism::prism)

# One program per component, linking its target only: a dependency that its interface lacks is not
# provided by another component's.
find_package(Prism CONFIG REQUIRED COMPONENTS usd io gltf obj)
foreach(_component IN ITEMS usd io gltf obj)
    string(TOUPPER "${_component}" _upper)
    add_executable(prism_package_${_component} modules.cpp)
    target_compile_definitions(prism_package_${_component} PRIVATE PACKAGE_TEST_${_upper}=1)
    target_link_libraries(prism_package_${_component} PRIVATE Prism::prism_${_component})
endforeach()

# A USD render through the public API (render.cpp): prism_sdk_render_match compares it with the CLI's.
add_executable(prism_package_render render.cpp)
target_link_libraries(prism_package_render PRIVATE Prism::prism_usd Prism::prism_io)

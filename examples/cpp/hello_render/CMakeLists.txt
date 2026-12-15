# Minimal programs against the PrismRT SDK:
#
#   cmake -S . -B build -DCMAKE_PREFIX_PATH=<PrismRT install prefix>
#   cmake --build build --config RelWithDebInfo
#
# hello_render builds a scene in memory and needs only the prism library
# (Prism::prism). hello_usd (-DHELLO_RENDER_USD=ON) loads a USD file through
# prism_usd (the component usd, Prism::prism_usd), which finds OpenUSD too.
cmake_minimum_required(VERSION 3.20)
project(HelloRender LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(HELLO_RENDER_USD "Also build hello_usd (needs OpenUSD and prism_usd)" OFF)

find_package(Prism CONFIG REQUIRED)

add_executable(hello_render main.cpp write_ppm.h)
target_link_libraries(hello_render PRIVATE Prism::prism)

if(HELLO_RENDER_USD)
    find_package(Prism CONFIG REQUIRED COMPONENTS usd)
    add_executable(hello_usd load_usd.cpp write_ppm.h)
    target_link_libraries(hello_usd PRIVATE Prism::prism_usd)
endif()

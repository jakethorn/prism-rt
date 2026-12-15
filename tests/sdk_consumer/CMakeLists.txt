# A program built against an installed include/ only (prism_sdk_consumer_test,
# run_consumer_test.cmake): the public headers must not need src/.
cmake_minimum_required(VERSION 3.20)
project(PrismSdkConsumer LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(PRISM_INCLUDE_DIR "" CACHE PATH "include/ of a PrismRT install")
set(PRISM_LIBRARY "" CACHE FILEPATH "The prism (import) library")
add_executable(prism_sdk_consumer consumer.cpp)
target_include_directories(prism_sdk_consumer PRIVATE "${PRISM_INCLUDE_DIR}")
target_link_libraries(prism_sdk_consumer PRIVATE "${PRISM_LIBRARY}")

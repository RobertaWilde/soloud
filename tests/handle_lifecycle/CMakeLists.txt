cmake_minimum_required(VERSION 3.10)

project(soloud_handle_lifecycle_tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Threads REQUIRED)

set(HANDLE_LIFECYCLE_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../include")

add_executable(handle_lifecycle_test test_handle_lifecycle.cpp)
target_include_directories(handle_lifecycle_test PRIVATE "${HANDLE_LIFECYCLE_INCLUDE_DIR}")
target_link_libraries(handle_lifecycle_test PRIVATE Threads::Threads)

add_executable(handle_lifecycle_bench bench_handle_lifecycle.cpp)
target_include_directories(handle_lifecycle_bench PRIVATE "${HANDLE_LIFECYCLE_INCLUDE_DIR}")
target_link_libraries(handle_lifecycle_bench PRIVATE Threads::Threads)

add_executable(handle_lifecycle_example example_audio_layer.cpp)
target_include_directories(handle_lifecycle_example PRIVATE "${HANDLE_LIFECYCLE_INCLUDE_DIR}")
target_link_libraries(handle_lifecycle_example PRIVATE Threads::Threads)

enable_testing()
add_test(NAME handle_lifecycle_test COMMAND handle_lifecycle_test)

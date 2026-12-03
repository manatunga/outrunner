cmake_minimum_required(VERSION 3.20)

project(Outrunner
    VERSION 0.1.0
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

function(outrunner_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

# OR-M1 reference kernels (validation baseline only)
add_library(outrunner_m1_ref STATIC
    src/ref/vector_add.cpp
    src/ref/matmul.cpp
)
target_include_directories(outrunner_m1_ref PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
outrunner_set_warnings(outrunner_m1_ref)

# OR-M2 core skeleton
add_library(outrunner_core STATIC
    src/core/placeholder.cpp
)
target_include_directories(outrunner_core
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
outrunner_set_warnings(outrunner_core)

# OR-M2 CPU backend skeleton (Vulkan stays isolated in src/backends/vulkan/)
add_library(outrunner_backend_cpu STATIC
    src/backends/cpu/placeholder.cpp
)
target_link_libraries(outrunner_backend_cpu PUBLIC outrunner_core)
outrunner_set_warnings(outrunner_backend_cpu)

option(OUTRUNNER_BUILD_TESTS "Build Outrunner tests" ON)
if(OUTRUNNER_BUILD_TESTS)
    enable_testing()

    add_executable(test_vector_add tests/ref/test_vector_add.cpp)
    target_link_libraries(test_vector_add PRIVATE outrunner_m1_ref)
    outrunner_set_warnings(test_vector_add)
    add_test(NAME vector_add COMMAND test_vector_add)

    add_executable(test_matmul tests/ref/test_matmul.cpp)
    target_link_libraries(test_matmul PRIVATE outrunner_m1_ref)
    outrunner_set_warnings(test_matmul)
    add_test(NAME matmul COMMAND test_matmul)

    add_executable(outrunner_smoke_test tests/smoke_test.cpp)
    target_link_libraries(outrunner_smoke_test PRIVATE outrunner_backend_cpu)
    outrunner_set_warnings(outrunner_smoke_test)
    add_test(NAME m2_skeleton COMMAND outrunner_smoke_test)
endif()
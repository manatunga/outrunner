cmake_minimum_required(VERSION 3.20)
project(s3_asmjit LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

# AsmJit is Zlib-licensed (CLEAN_ROOM section 6). Pinned to an exact commit because the
# project has no tagged releases; the commit and date are recorded in README.md and
# THIRD_PARTY_LICENSES.
set(ASMJIT_STATIC TRUE CACHE BOOL "Build AsmJit as a static library" FORCE)
FetchContent_Declare(
  asmjit
  GIT_REPOSITORY https://github.com/asmjit/asmjit.git
  GIT_TAG        c5e044a02494a0f01c2399940b7cd50e59880d67
)
FetchContent_MakeAvailable(asmjit)

add_executable(s3_asmjit main.cpp)
target_link_libraries(s3_asmjit PRIVATE asmjit::asmjit)

if(MSVC)
  target_compile_options(s3_asmjit PRIVATE /W4)
else()
  target_compile_options(s3_asmjit PRIVATE -Wall -Wextra -Wpedantic)
endif()
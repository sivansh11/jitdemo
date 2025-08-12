cmake_minimum_required(VERSION 3.10)

project(jitdemo)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD 23)

include(FetchContent)
set(FETCHCONTENT_QUIET FALSE)

FetchContent_Declare(
  asmjit
  GIT_REPOSITORY https://github.com/asmjit/asmjit.git
  GIT_TAG master
)
FetchContent_MakeAvailable(asmjit)

file(GLOB_RECURSE SRC_FILES src/*.cpp)

add_executable(jitdemo ${SRC_FILES})

target_include_directories(jitdemo
  PUBLIC src/
)

target_link_libraries(jitdemo
  PUBLIC asmjit
)

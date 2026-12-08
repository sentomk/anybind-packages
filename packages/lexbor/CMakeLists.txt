cmake_minimum_required(VERSION 3.21)
project(anybind_lexbor LANGUAGES C CXX)

include(FetchContent)

execute_process(
  COMMAND node -p "require('anybind').cmakeModule"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  OUTPUT_VARIABLE ANYBIND_CMAKE
  OUTPUT_STRIP_TRAILING_WHITESPACE
  RESULT_VARIABLE ANYBIND_CMAKE_RC
)
if(NOT ANYBIND_CMAKE_RC EQUAL 0)
  message(FATAL_ERROR "Failed to locate anybind via require('anybind').cmakeModule")
endif()
include("${ANYBIND_CMAKE}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(LEXBOR_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(LEXBOR_BUILD_STATIC ON CACHE BOOL "" FORCE)
set(LEXBOR_BUILD_SEPARATELY OFF CACHE BOOL "" FORCE)
set(LEXBOR_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(LEXBOR_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LEXBOR_BUILD_TESTS_CPP OFF CACHE BOOL "" FORCE)
set(LEXBOR_INSTALL_HEADERS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
  lexbor
  URL https://github.com/lexbor/lexbor/archive/refs/tags/v3.0.1.tar.gz
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  SYSTEM
)
FetchContent_MakeAvailable(lexbor)

set_target_properties(lexbor_static PROPERTIES
  POSITION_INDEPENDENT_CODE ON
  C_VISIBILITY_PRESET hidden
)

anybind_add_module(lexbor_addon src/lexbor_binding.cpp)
set_target_properties(lexbor_addon PROPERTIES
  OUTPUT_NAME lexbor
  LIBRARY_OUTPUT_DIRECTORY "$<1:${CMAKE_BINARY_DIR}>"
)
target_link_libraries(lexbor_addon PRIVATE lexbor_static)
anybind_generate_dts(lexbor_addon OUTPUT "${CMAKE_BINARY_DIR}/lexbor.d.ts")

target_compile_options(lexbor_addon PRIVATE
  $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall -Wextra -Wpedantic -Werror>
  $<$<CXX_COMPILER_ID:MSVC>:/W4 /WX /utf-8>
)

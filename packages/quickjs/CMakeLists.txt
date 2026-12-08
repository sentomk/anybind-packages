cmake_minimum_required(VERSION 3.21)
project(anybind_quickjs LANGUAGES C CXX)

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

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(QJS_BUILD_LIBC OFF CACHE BOOL "" FORCE)
set(QJS_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(QJS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(QJS_BUILD_CLI_STATIC OFF CACHE BOOL "" FORCE)
set(QJS_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
  quickjs_ng
  URL https://github.com/quickjs-ng/quickjs/archive/refs/tags/v0.13.0.tar.gz
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  SYSTEM
)
FetchContent_MakeAvailable(quickjs_ng)

set_target_properties(qjs PROPERTIES
  POSITION_INDEPENDENT_CODE ON
  C_VISIBILITY_PRESET hidden
)

anybind_add_module(quickjs_addon src/quickjs_binding.cpp)
set_target_properties(quickjs_addon PROPERTIES
  OUTPUT_NAME quickjs
  LIBRARY_OUTPUT_DIRECTORY "$<1:${CMAKE_BINARY_DIR}>"
)
target_link_libraries(quickjs_addon PRIVATE qjs)
anybind_generate_dts(quickjs_addon OUTPUT "${CMAKE_BINARY_DIR}/quickjs.d.ts")

target_compile_options(quickjs_addon PRIVATE
  $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall -Wextra -Wpedantic -Werror>
  $<$<CXX_COMPILER_ID:MSVC>:/W4 /WX /utf-8>
)

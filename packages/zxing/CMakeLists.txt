cmake_minimum_required(VERSION 3.21)
project(anybind_zxing LANGUAGES C CXX)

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

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(ZXING_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ZXING_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(ZXING_C_API OFF CACHE BOOL "" FORCE)
set(ZXING_READERS ON CACHE BOOL "" FORCE)
set(ZXING_WRITERS "NEW" CACHE STRING "" FORCE)
set(ZXING_USE_BUNDLED_ZINT "ON" CACHE STRING "" FORCE)

FetchContent_Declare(
  zxing_cpp
  GIT_REPOSITORY https://github.com/zxing-cpp/zxing-cpp.git
  GIT_TAG v3.2.1
  GIT_SHALLOW TRUE
  GIT_SUBMODULES "zint"
  SYSTEM
)
FetchContent_MakeAvailable(zxing_cpp)

set_target_properties(ZXing PROPERTIES
  POSITION_INDEPENDENT_CODE ON
  CXX_VISIBILITY_PRESET hidden
  C_VISIBILITY_PRESET hidden
)

anybind_add_module(zxing_addon src/zxing_binding.cpp)
set_target_properties(zxing_addon PROPERTIES
  OUTPUT_NAME zxing
  LIBRARY_OUTPUT_DIRECTORY "$<1:${CMAKE_BINARY_DIR}>"
)
target_link_libraries(zxing_addon PRIVATE ZXing::ZXing)
anybind_generate_dts(zxing_addon OUTPUT "${CMAKE_BINARY_DIR}/zxing.d.ts")

target_compile_options(zxing_addon PRIVATE
  $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall -Wextra -Wpedantic -Werror>
  $<$<CXX_COMPILER_ID:MSVC>:/W4 /WX /utf-8>
)

# bx_core: everything except the CLI front end, shared by the CLI, tests and the wasm
# module. Sources include each other relative to src/ ("fileio/compression.h").
add_library(bx_core STATIC
  base/byte_buffer.h
  base/status.cc
  base/status.h
  fileio/compression.cc
  fileio/compression.h
  fileio/file_bytes.cc
  fileio/file_bytes.h
)
target_include_directories(bx_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(bx_core PUBLIC util platform PRIVATE bx_zstd bx_miniz)
target_compile_features(bx_core PUBLIC cxx_std_20)
if(WIN32)
  target_compile_definitions(bx_core PUBLIC _CRT_SECURE_NO_WARNINGS)
endif()
# clang-cl's -Wall means -Weverything, so it gets /W4 instead.
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  target_compile_options(bx_core PRIVATE /W4)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
  target_compile_options(bx_core PRIVATE -Wall -Wextra)
endif()

if(NOT BLENDEX_WASM)
  add_executable(blendex cli/main.cc)
  target_link_libraries(blendex PRIVATE bx_core)
  target_compile_definitions(blendex PRIVATE BLENDEX_VERSION="${PROJECT_VERSION}")
endif()

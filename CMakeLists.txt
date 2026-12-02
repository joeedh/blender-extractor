cmake_minimum_required(VERSION 3.25)
project(blendex VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# The project builds RelWithDebInfo only (CLAUDE.md).
if(NOT CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
  message(FATAL_ERROR "blendex builds RelWithDebInfo only; got '${CMAKE_BUILD_TYPE}'. "
                      "Use a preset from CMakePresets.json.")
endif()

# No exceptions and no RTTI anywhere, litestl included, so native and wasm builds
# behave the same and _HAS_EXCEPTIONS agrees across every translation unit.
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  string(REGEX REPLACE "/EHsc|/EHs|/GR( |$)" " " CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
  add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/GR-> $<$<COMPILE_LANGUAGE:CXX>:/EHs-c->)
  add_compile_definitions(_HAS_EXCEPTIONS=0)
else()
  add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>
                      $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>)
endif()

if(BUILD_WASM)
  set(BLENDEX_WASM ON)
else()
  set(BLENDEX_WASM OFF)
endif()

# litestl lives in extern/: it publishes its parent directory as an include root, so
# its headers are included as "litestl/util/vector.h".
set(LITESTL_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(extern/litestl EXCLUDE_FROM_ALL SYSTEM)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  target_compile_options(binding PRIVATE -Wno-invalid-offsetof -Wno-deprecated-declarations)
endif()

add_subdirectory(extern)
add_subdirectory(src)

if(NOT BLENDEX_WASM)
  enable_testing()
  add_subdirectory(tests)
endif()

# `cmake --build <dir> --target format` runs clang-format over our own sources.
find_program(BLENDEX_CLANG_FORMAT NAMES clang-format
             HINTS "$ENV{VCINSTALLDIR}/Tools/Llvm/x64/bin")
if(BLENDEX_CLANG_FORMAT)
  file(GLOB_RECURSE _bx_format_files CONFIGURE_DEPENDS
       "${CMAKE_SOURCE_DIR}/src/*.h" "${CMAKE_SOURCE_DIR}/src/*.cc"
       "${CMAKE_SOURCE_DIR}/tests/*.h" "${CMAKE_SOURCE_DIR}/tests/*.cc")
  # Generated test vectors are not formatted.
  list(FILTER _bx_format_files EXCLUDE REGEX "/tests/data/")
  add_custom_target(format
                    COMMAND "${BLENDEX_CLANG_FORMAT}" -i --style=file ${_bx_format_files}
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                    COMMENT "clang-format src/ and tests/")
  add_custom_target(format-check
                    COMMAND "${BLENDEX_CLANG_FORMAT}" --dry-run --Werror --style=file
                            ${_bx_format_files}
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
                    COMMENT "check clang-format on src/ and tests/")
endif()

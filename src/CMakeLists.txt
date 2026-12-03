# bx_core: everything except the CLI front end, shared by the CLI, tests and the wasm
# module. Sources include each other relative to src/ ("fileio/compression.h").
add_library(bx_core STATIC
  base/byte_buffer.h
  base/status.cc
  base/status.h
  blend/blend_file.cc
  blend/blend_file.h
  blend/view.cc
  blend/view.h
  fileio/compression.cc
  fileio/compression.h
  fileio/file_bytes.cc
  fileio/endian_reader.h
  fileio/file_bytes.h
  export/mesh/adapt.h
  export/mesh/adapt_deform.cc
  export/mesh/adapt_generic.cc
  export/mesh/adapt_legacy.cc
  export/mesh/adapt_face_maps.cc
  export/mesh/adapt_metadata.cc
  export/mesh/adapt_storage.cc
  export/mesh/build.cc
  export/mesh/build.h
  export/mesh/model.cc
  export/mesh/model.h
  export/mesh/model_json.cc
  export/mesh/model_json.h
  export/mesh/read.cc
  export/mesh/read.h
  export/mesh/rules/rules.cc
  export/mesh/rules/rules.h
  format/aliases.cc
  format/aliases.h
  format/blocks.cc
  format/blocks.h
  format/cd_types.cc
  format/cd_types.h
  format/header.cc
  format/header.h
  format/sdna.cc
  format/sdna.h
  query/ast.h
  query/eval.cc
  query/eval.h
  query/functions.cc
  query/id_types.cc
  query/id_types.h
  query/lexer.cc
  query/lexer.h
  query/parser.cc
  query/parser.h
  query/write.cc
  value/json_writer.cc
  value/json_writer.h
  value/materialize.cc
  value/materialize.h
  value/schema.cc
  value/schema.h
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
  add_executable(blendex cli/main.cc cli/commands.h cli/common.cc cli/dna.cc cli/export.cc cli/info.cc cli/query.cc)
  target_link_libraries(blendex PRIVATE bx_core)
  target_compile_definitions(blendex PRIVATE BLENDEX_VERSION="${PROJECT_VERSION}")
endif()

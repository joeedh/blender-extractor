# bx_core: everything except the CLI front end, shared by the CLI, tests and the wasm
# module. Sources include each other relative to src/ ("fileio/compression.h").
add_library(bx_core STATIC
  base/byte_buffer.h
  base/byte_sink.h
  base/status.cc
  base/status.h
  blend/blend_file.cc
  blend/blend_file.h
  blend/info.cc
  blend/info.h
  blend/lib_path.cc
  blend/lib_path.h
  blend/libraries.cc
  blend/libraries.h
  blend/links.cc
  blend/links.h
  blend/view.cc
  blend/view.h
  fileio/compression.cc
  fileio/compression.h
  fileio/file_bytes.cc
  fileio/endian_reader.h
  fileio/file_bytes.h
  export/document.cc
  export/document.h
  export/fields.cc
  export/idprops.cc
  export/material/build.cc
  export/material/decls.cc
  export/material/edit.cc
  export/material/interface.cc
  export/material/json.cc
  export/material/props.cc
  export/material/read.cc
  export/material/settings.cc
  export/material/rules/eevee.cc
  export/material/rules/legacy_nodes.cc
  export/material/rules/noise.cc
  export/material/rules/out_of_scope.cc
  export/material/rules/principled.cc
  export/material/rules/rules.cc
  export/material/rules/use_nodes.cc
  export/material/sync.cc
  export/fields.h
  export/kinds.cc
  export/kinds.h
  export/names.cc
  export/names.h
  export/enum_names.inc
  export/transform.cc
  export/transform.h
  export/armature/bones.cc
  export/armature/build.cc
  export/armature/build.h
  export/armature/json.cc
  export/armature/json.h
  export/armature/model.h
  export/armature/bones.h
  export/object/build.cc
  export/object/build.h
  export/object/json.cc
  export/object/json.h
  export/object/model.h
  export/object/rules.cc
  export/object/rules.h
  export/mesh/adapt.h
  export/mesh/adapt_deform.cc
  export/mesh/adapt_generic.cc
  export/mesh/adapt_legacy.cc
  export/mesh/adapt_face_maps.cc
  export/mesh/adapt_mface.cc
  export/mesh/adapt_metadata.cc
  export/mesh/adapt_multires.cc
  export/mesh/adapt_storage.cc
  export/mesh/build.cc
  export/mesh/build.h
  export/mesh/document.cc
  export/mesh/document.h
  export/mesh/model.cc
  export/mesh/normals.cc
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

# The TypeScript API's C++ side (docs/typescript.md): bindings, the wasm module, and the
# native generator that writes the bindings' TypeScript.
add_library(bx_bind STATIC bind/api.cc bind/api.h)
target_link_libraries(bx_bind PUBLIC bx_core binding)
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
  # offsetof on non-standard-layout types is how the binding system describes structs.
  target_compile_options(bx_bind PRIVATE -Wno-invalid-offsetof)
endif()

if(NOT BLENDEX_WASM)
  add_executable(blendex_gen_ts bind/gen_ts.cc)
  target_link_libraries(blendex_gen_ts PRIVATE bx_bind binding_generators)
elseif(LITESTL_WASM_CLANG_TOOLCHAIN)
  add_executable(blendex_wasm bind/wasm_entry.cc)
  set_target_properties(blendex_wasm PROPERTIES
    OUTPUT_NAME blendex SUFFIX ".wasm"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bind")
  target_link_libraries(blendex_wasm PRIVATE bx_bind binding_generators)
  get_target_property(_bx_syms binding INTERFACE_WASM_SYMBOLS)
  string(REGEX REPLACE "[ \t\r\n]+" ";" _bx_syms "${_bx_syms}")
  list(APPEND _bx_syms BX_GetManager)
  foreach(sym IN LISTS _bx_syms)
    if(sym)
      target_link_options(blendex_wasm PRIVATE "LINKER:--export=${sym}")
    endif()
  endforeach()
endif()

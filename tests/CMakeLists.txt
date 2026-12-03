# Native tests, using litestl's header-only harness (litestl/tests/test_util.h).
# Each test is one executable; the ctest name is the file name without extension.

set(_bx_litestl_tests "${CMAKE_SOURCE_DIR}/extern/litestl/tests")

# On Windows a failed assert or abort() exits with code 3 instead of opening a dialog.
set(_bx_test_support "")
if(WIN32)
  set(_bx_test_support "${_bx_litestl_tests}/no_dialogs.cc")
endif()

function(bx_test name)
  add_executable(${name} ${name}.cc ${_bx_test_support})
  target_link_libraries(${name} PRIVATE bx_core)
  target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME ${name} COMMAND ${name})
  # Exit code 77 means "skipped" (for example, when the private corpus is absent).
  set_tests_properties(${name} PROPERTIES SKIP_RETURN_CODE 77)
endfunction()

bx_test(test_compression)
bx_test(test_corpus_decompress)
set_tests_properties(test_corpus_decompress PROPERTIES LABELS corpus)
bx_test(test_format)
bx_test(test_views)
bx_test(test_corpus_open)
set_tests_properties(test_corpus_open PROPERTIES LABELS corpus)
bx_test(test_corpus_materialize)
set_tests_properties(test_corpus_materialize PROPERTIES LABELS corpus)
bx_test(test_query)
bx_test(test_libraries)
bx_test(test_corpus_query)
set_tests_properties(test_corpus_query PROPERTIES LABELS corpus)
bx_test(test_transform)
bx_test(test_export_mesh)
bx_test(test_export_object)
bx_test(test_export_material)
bx_test(test_export_mesh_extras)
bx_test(test_corpus_export)
set_tests_properties(test_corpus_export PROPERTIES LABELS corpus)

# The TypeScript API (ts/run.mjs): generates the bindings with blendex_gen_ts, type-checks
# them, and runs the node tests against the wasm module from the wasm preset. Needs
# node and `npm ci` in ts/. Skipped (77) until the wasm module has been built.
find_program(BLENDEX_NODE node)
set(BLENDEX_WASM_MODULE "${CMAKE_SOURCE_DIR}/build/wasm/src/bind/blendex.wasm"
    CACHE FILEPATH "blendex.wasm for the ts_api test")
if(BLENDEX_NODE AND EXISTS "${CMAKE_SOURCE_DIR}/ts/node_modules")
  add_test(NAME ts_api
           COMMAND "${BLENDEX_NODE}" "${CMAKE_SOURCE_DIR}/ts/run.mjs"
                   --gen-exe $<TARGET_FILE:blendex_gen_ts>
                   --exe $<TARGET_FILE:blendex>
                   --wasm "${BLENDEX_WASM_MODULE}")
  set_tests_properties(ts_api PROPERTIES SKIP_RETURN_CODE 77 LABELS "wasm;corpus")
else()
  message(STATUS "blendex: ts_api needs node and `npm ci` in ts/")
endif()

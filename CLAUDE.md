# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project rules

- **What this is:** a C++ CLI tool (and wasm-backed TypeScript library) that reads Blender
  `.blend` files without linking any Blender code.
  - It parses the SDNA schema embedded in each file and uses it to decode blocks into a
    lightweight structured form.
  - Data blocks (IDs such as meshes and objects, and their DATA blocks) are parsed lazily,
    on first access. Opening a file only indexes the block headers and reads the schema.
  - A small query language selects data from a file.
  - Exporters turn the raw DNA-shaped data into a normalized data model, documented in
    `docs/`.
- **Containers:** use litestl (`C:/dev/litestl`) and its small-buffer-optimized (SBO)
  containers in place of `std::vector`/`std::string`/`std::unordered_map` and similar.
  - When litestl is missing something or has a bug, fix it upstream with a PR to litestl
    rather than working around it here. The user has approved this.
- **TypeScript API:** expose it through litestl's binding API, compiled to wasm. Don't
  hand-write a separate JS binding layer.
- **Build type:** RelWithDebInfo only. Don't add Debug or Release presets or configurations.
- **Formatting:** clang-format, using the `.clang-format` at the repo root (copied from
  litestl). Format every C++ file you touch.
- **License:** MIT (see `LICENSE`). New source files carry no GPL code.
- **Using Blender's source as a reference:** checkouts are in `C:/dev/blender`.
  - The `.blend` format and DNA struct layouts are facts about data and may be mirrored.
    Files that users create are not covered by the GPL.
  - Versioning/migration logic must be reimplemented independently, in a design that is
    different from Blender's, not translated line by line. Read Blender's code to learn
    *what* changed between versions. Don't copy *how* Blender converts it.
- **MVP:** the `query` command, plus exporting a mesh with all of its attribute layers.
- **Migration test corpus:** migrations must work on the 10 oldest files in
  `C:/blender/characters`, ranked by the version in the file header. Ties (17 files carry
  `v282`) are broken by file modification time.
  - Blender 2.80: `pipe fox.blend`, `CharacterBleh.blend`, `GISphereTestRoom.blend`,
    `MarbleTest.blend`
  - Blender 2.82: `cycles test.blend`, `Worm.blend`, `BaseMesh2.blend`, `HandModel.blend`,
    `Body3C.blend`, `NormalMapExample.blend` (gzip-compressed)
  - These are the user's own files. Read them in place; don't copy them into the repo.

## Status and plan

- The implementation plan is `docs/plans/implementation-plan.md`. It records verified facts
  about the `.blend` format, litestl's limits and the corpus, and it lists the milestones.
  Read it before writing code.
- Milestones 1 to 11 are done: scaffold, container layer, views and output, query, mesh
  export (the MVP), coverage (shape key settings, face maps), the wasm/TypeScript API,
  object and armature export, material export, mesh extras (MFace meshes, corner
  normals, multires grids), and following linked libraries.
  - `blendex info`, `dna`, `query` and `export mesh|object|armature|material` work. The
    query language is described in `docs/query.md`; the export model in
    `docs/data-model.md` (meshes), `docs/data-model-scene.md` (objects, collections,
    scenes, armatures) and `docs/data-model-material.md` (materials, shader node
    groups); linked libraries in `docs/libraries.md`; the TypeScript API in
    `docs/typescript.md`. Design records are in
    `docs/plans/m4-query.md`, `docs/plans/m5-mesh-export.md`, `docs/plans/m6-coverage.md`,
    `docs/plans/m7-wasm.md`, `docs/plans/m8-objects-armatures.md`,
    `docs/plans/m9-materials.md`, `docs/plans/m10-mesh-extras.md` and
    `docs/plans/m11-libraries.md`.
  - Nothing further is planned. Milestone 12 (seek tables, mmap) is optional and was
    not requested.
  - **Mesh oracle:** `python tests/oracle/run.py` checks `export mesh` against Blender 5.3
    (installed at `C:/Program Files/Blender Foundation/Blender 5.3`). It runs the 10 MVP
    files by default; pass file names or `--list FILE` for others. Not part of ctest.
    - `--normals` compares `corner_normals` for every mesh, not only custom-normal ones.
    - `--old` adds Blender's little-endian pre-2.80 test files (`tests/oracle/old_files.txt`,
      relative to `$BLENDER_TESTS`, default `C:/dev/blender/main/tests/files`). They are
      the only MFace meshes available.
  - **Multires oracle:** `python tests/oracle/multires/run.py [--list FILE|FILE...]` has
    Blender save each multires mesh's grids to a `.btx` file and compares them with
    `export mesh`.
  - **Face-map oracle:** `python tests/oracle/face_maps/run.py` patches copies of corpus
    files to add face maps (no corpus file has any) and runs the mesh oracle on them.
  - **Scene oracle:** `python tests/oracle/scene/run.py [--coverage|--all]` checks
    `export object` and `export armature` against Blender 5.3.
  - **Material oracle:** `python tests/oracle/material/run.py [--all|FILE...]` checks
    `export material` against Blender 5.3 (`--verbose` prints every problem).
  - **Library oracle:** `python tests/oracle/libraries/run.py [FILE...] [--verbose]` checks
    `export KIND --linked` on the 16 corpus files that link libraries: the same linked
    IDs as Blender 5.3 loads, each equal to its library's direct export.

## Build and test

- **Toolchain.** cmake, ninja and clang are not on PATH. Run every build command through
  litestl's environment wrapper, which applies vcvars64 from the newest Visual Studio:
  `node extern/litestl/configureEnv.mjs <command>`.
- **After cloning:** `git submodule update --init`.
- **Native (Windows, clang-cl):**
  - Configure: `node extern/litestl/configureEnv.mjs cmake --preset windows`
  - Build: `node extern/litestl/configureEnv.mjs cmake --build build/windows`
  - All tests: `node extern/litestl/configureEnv.mjs ctest --preset windows`
  - One test: `node extern/litestl/configureEnv.mjs ctest --preset windows -R test_compression`
  - Skip the private-corpus tests: add `-LE corpus`.
  - CLI: `build/windows/src/blendex.exe`
- **wasm:**
  - One-time setup, which fetches the wasi sysroot into `extern/litestl/build/deps`:
    `node extern/litestl/configureEnv.mjs --fetch-deps`
  - Configure: `node extern/litestl/configureEnv.mjs cmake --preset wasm`
  - Build: `node extern/litestl/configureEnv.mjs cmake --build build/wasm`
  - Output: `build/wasm/src/bind/blendex.wasm`, the TypeScript API's module.
- **TypeScript (`ts/`):**
  - Once: `npm ci` in `ts/` (pinned typescript, esbuild-wasm, @types/node).
  - Test: `node ts/run.mjs`. It generates the bindings with the native
    `blendex_gen_ts` into `ts/generated/` (not committed), type-checks, bundles and runs
    the node tests against the wasm module and `blendex.exe`. ctest runs it as `ts_api`
    (label `wasm`), skipped until the wasm preset has been built.
- **Formatting:**
  - Format: `node extern/litestl/configureEnv.mjs cmake --build build/windows --target format`
  - Check only: `--target format-check`
  - Generated files under `tests/data/` are excluded.
- A `linux` preset (clang) exists but has not been run.

## Architecture

- **`src/`** is the include root (`#include "fileio/compression.h"`). litestl is included
  as `"litestl/util/vector.h"`.
  - Don't name a directory under `src/` after a litestl module (`util`, `io`, `path`,
    `math`, `attr`, `binding`, `platform`). litestl publishes its own root as an include
    path, so those names would collide.
- **`bx_core`** is a static library holding everything except the CLI. The `blendex`
  executable is `src/cli/main.cc`. Namespace `bx`, CMake targets `bx_*`.
  - `src/base/`: `Status`/`Result<T>` (no exceptions anywhere, and no RTTI) and
    `ByteBuffer`.
    - `ByteBuffer` is an exactly-sized owned byte block for whole files. `util::Vector`
      over-allocates by about 1.5×, which matters for files of 200 MB or more.
  - `src/fileio/`: file loading (native only; `WASM` builds take bytes from JS),
    gzip/zstd detection and inflation, and `EndianReader`. Every primitive read goes
    through `EndianReader`, which swaps bytes for big-endian files.
  - `src/format/`: the file header, the block scan (`BlockInfo` with owner and library
    indices) and the SDNA parser (`Sdna`, `StructDef`, `Member` with offsets).
  - `src/format/aliases.*`: old and current struct and member names. The table
    `dna_aliases.inc` is generated: `python tools/gen_dna_aliases.py C:/dev/blender/main`.
  - `src/format/cd_types.*`: CustomData layer types by number, file version and block
    struct. The numbers are not in the SDNA and some have been reused.
  - `src/blend/blend_file.*`: an opened file, with ID names, library paths,
    `FileGlobal` versions and pointer resolution (`resolve`, scoped per owning ID).
  - `src/blend/view.*`: zero-copy `StructView`/`FieldView`, pointer `Target`s and
    `ListIter`. Views borrow the `BlendFile`; moving it invalidates them. A `Target` and
    a `FieldView` know their file, which may be a library file.
  - `src/blend/lib_path.*`: library path rules (`//`, `\`, `..`, case on Windows) and
    display labels.
  - `src/blend/libraries.*`: `Libraries`, the set of a main file and the library files
    it opens lazily through a `LibraryLoader` (`DiskLoader`, or `ProvidedLoader` for JS
    and tests). `follow` turns a placeholder into the ID in its library. Each opened
    file holds a back-pointer to the set, so `id_library` can label any block.
  - `src/blend/links.*`: `collect_linked`, the IDs Blender would load from the libraries
    (pointer walk with Blender's skips), behind `$linked`, `$libraries` and `--linked`.
  - `src/value/json_writer.*`: the single JSON output path.
  - `src/value/materialize.*`: views to JSON, following `docs/output-format.md`.
  - `src/query/`: the query language: `lexer`, `parser` (AST in `ast.h`), `eval` (the
    stream, steps, selectors, predicates), `functions`, `write` (`run_query`), and
    `id_types` (source words).
  - `src/value/schema.*`: a struct's DNA definition as JSON (`dna` and `$dna.X`).
  - `src/export/`: shared by the exporters: `document` (choosing IDs, `linked`,
    IdRefs), `fields` (member readers), `names` (enum words; `enum_names.inc` is
    generated by `python tools/gen_enum_names.py C:/dev/blender/main`), `transform`
    (matrices), `kinds` (export kinds, used by the CLI, queries and bindings).
  - `src/export/object/`: objects, collections, scenes; `rules.cc` holds the modifiers
    Blender adds on load.
  - `src/export/armature/`: bones in Blender's order (`bones.cc`), bone collections
    from layers and groups or from the 4.0+ list, bone colors.
  - `src/export/material/`: materials and shader node groups.
    - `node_decls.inc` is generated: every 5.3 shader node's sockets, defaults and
      enums. Regenerate with `"C:/Program Files/Blender Foundation/Blender 5.3/blender.exe"
      --background --factory-startup --python tools/gen_shader_nodes.py`.
    - `read` (the tree as stored), `props` (node settings by Python name), `sync` (sockets
      to the 5.3 declarations), `settings`, `interface`, `edit` (helpers for rules).
    - `rules/`: Blender's load-time changes, before and after the sync, in its order.
      `link_into` answers as Blender's `socket->link` does during loading, which is not
      the same as "a link exists" (`docs/debugging.md`).
  - `src/export/idprops.*`: ID property lookups (armature colors, Cycles settings).
  - `src/export/mesh/`: mesh export.
    - `model.*`, `model_json.*`: the normalized model and its JSON.
    - `read.*`: struct-member columns and CustomData layer lists.
    - `adapt_*.cc`: one source adapter per storage shape (legacy structs, MFace faces
      from before 2.63, generic layers, 5.x attribute storage, multires grids, deform and
      shape keys, metadata), run in order by `build.cc`.
    - `normals.*`: `corner_normals` as Blender 5.3 computes them (face, vertex or fan
      normals, and custom-normal decoding). It runs last, on the finished model.
    - `rules/`: the changes in meaning that the schema does not show. Each is checked
      against the oracle.
  - `src/cli/`: one file per subcommand. The documents themselves are written in
    `bx_core` (`blend/info.*`, `export/mesh/document.*`, `query/write.cc`), so the CLI and
    the TypeScript API share them.
  - `src/base/byte_sink.h`: where output goes, in chunks. `JsonWriter` writes to a
    `FILE *` or a `ByteSink`; buffer-mode exports send bulk arrays to its binary stream.
  - `src/bind/`: the TypeScript API's C++ side (`bx_bind`): litestl bindings under
    `blendex::`, the wasm entry, and `blendex_gen_ts`. Output reaches JS through foreign
    dispatch (a JS `Output` object), never as one string.
- **`ts/`:** `src/index.ts` (the API over the generated bindings), `test/`, `run.mjs`.
  - The format as blendex reads it is described in `docs/format.md`.
- **`extern/`:**
  - `litestl` is a submodule from `github.com/joeedh/litestl`. Local `C:/dev/litestl` also
    has an old `circuitly` remote; don't use it.
  - `zstd` (decompress only) and `miniz` (inflate only) are vendored. Versions and
    upgrade notes are in `extern/README.md`.
- **Tests:**
  - `tests/test_*.cc` use litestl's harness (`test_init`, `test_assert`, `test_end`), which
    also fails on leaked litestl allocations. Register them with `bx_test()` in
    `tests/CMakeLists.txt`.
  - Exit code 77 means skipped.
  - `test_corpus_materialize` writes every ID as JSON; set `$BLENDEX_DUMP_DIR` to a
    scratch folder (never the repo) to keep the output for inspection.
  - Corpus tests read `$BLENDEX_CORPUS` (default `C:/blender/characters`) and carry the
    label `corpus`.
  - `tests/support/blend_builder.h` builds synthetic .blend files in any byte order,
    pointer size and header style. Use it for format-level tests instead of corpus files.
  - Regenerate `tests/data/compression_vectors.h` with
    `python tests/data/gen_compression_vectors.py` (Python 3.14+).

<!-- default-rules:start (generated by the create-claude-md skill; edit Project rules instead) -->
## Default rules

### Code comments

- Ordinary code comments (not doc comments) are at most 5 lines.
  - Exception: about one longer comment per 200 lines of code is allowed, for things like a
    section overview or an explanation of a tricky algorithm.
- Doc comments (docstrings, JSDoc, Doxygen, `///`, and the like) have no length limit.
- Math-heavy comments (derivations, formulas, numerical reasoning) have no length limit.
- Temporary comments have no length limit, but must start with `CLAUDENOTE:` so they can be
  found and stripped later (`grep -rn "CLAUDENOTE:"`).

### Documentation and plans

- Documentation goes in `docs/`.
- Plans go in `docs/plans/` and must be committed to the repo, not left in a scratch folder
  or only in the conversation.
- Pressure-test every plan before implementing it, which means trying to falsify it. Always
  do this in a fresh subagent: give it the plan and the code, but not your reasoning, so its
  attempt is not anchored on the author's view. Tell it to:
  - List the claims the plan depends on (about the code, the data, performance, APIs) and
    try to prove each one false: read the code, run a quick experiment, or find a
    counterexample.
  - Construct concrete inputs or scenarios that would make the plan fail.
- Record in the plan file which claims survived, which broke, and how the plan changed.
- Keep a running debugging guide in `docs/debugging.md`. When a bug takes real effort to
  track down, add an entry: symptom, cause, fix, and how to spot it next time.

### File size

- When a source file grows past 35 KB, split it into smaller files.
- Split along real boundaries of responsibility, and give the pieces a subdirectory structure
  that reflects them (for example `parser/lexer.ts`, `parser/ast.ts`), not `foo1.ts` and
  `foo2.ts`.
- Generated files, vendored code, lockfiles, and data files are exempt.
<!-- default-rules:end -->

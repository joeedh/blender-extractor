# Debugging guide

Running notes on how to diagnose problems in this project. Add an entry whenever a bug
took real effort to find, or when you learn a diagnostic technique worth reusing.

## Entry format

- **Symptom:** what you saw
- **Cause:** what was actually wrong
- **Fix:** what changed (commit hash if useful)
- **How to spot it next time:** the check, log, or tool that reveals it

## Entries

### clang-cl floods the build with C++98-compat warnings

- **Symptom:** thousands of `-Wc++98-compat` warnings, which hide the real error.
- **Cause:** under clang-cl, `-Wall` means `-Weverything`.
- **Fix:** use `/W4` when `CMAKE_CXX_COMPILER_FRONTEND_VARIANT` is `MSVC`, and keep
  `-Wall -Wextra` for clang and gcc (`src/CMakeLists.txt`).
- **How to spot it next time:** if a clang-cl build shows "incompatible with C++98"
  warnings, a gcc-style warning flag has reached clang-cl.

### The oracle reports tiny floats as 0.0

- **Symptom:** `compare.py` reports values like `1e-45 vs 0.0` or `4.9e-39 vs 0.0` in
  `.sculpt_mask` or `position`.
- **Cause:** the values are float32 denormals. Blender keeps their bits, but it runs with
  denormals-are-zero enabled, so any float conversion inside Blender's Python flushes them
  to zero. That includes `foreach_get` into a list and `numpy` `tolist()`.
- **Fix:** `dump_mesh.py` reads floats into float32 numpy buffers and writes their bit
  patterns (`{"f32bits": [...]}`), and `compare.py` decodes them outside Blender.
- **How to spot it next time:** if Blender says 0.0 and blendex says something below
  1.2e-38, the value is a denormal. Read it with `numpy` and `.view(numpy.uint32)`.

### A negative zero compares unequal after a JSON round trip

- **Symptom:** a bit-exact compare reports `0 vs -0.0`.
- **Cause:** JSON `-0` is valid, but Python's `json` (and most parsers) read it as the
  integer 0 and lose the sign.
- **Fix:** `JsonWriter` writes negative zero as `-0.0`.
- **How to spot it next time:** check the raw text of the output for `-0` followed by a
  `,` or `]`.

### The linker cannot write blendex.exe ("permission denied")

- **Symptom:** `lld-link: error: failed to write output 'src\blendex.exe': permission
  denied`. No running `blendex.exe` shows up in the process list.
- **Cause:** something still holds the executable open, such as a long query run from
  another shell, or an antivirus scan.
- **Fix:** rename the old file (`mv blendex.exe blendex.old.exe`; Windows allows renaming
  a file that is in use), then build again.
- **How to spot it next time:** if the build's last line is this error, the code compiled
  and only the final copy failed.

### Literal newlines appear inside C string literals after a scripted edit

- **Symptom:** a build error such as `expected expression` on a line that ends in the
  middle of a `"...` string.
- **Cause:** in this environment a bash heredoc collapses `\\` to `\`, even with a quoted
  delimiter (`<<'EOF'`). So in a Python edit script, `\n` became a real newline, `\\file`
  in a Doxygen comment became a form feed plus `ile`, and `\r` became a carriage return.
  The same collapse makes an `old` string containing a backslash fail to match at all.
- **Fix:** use the Edit or Write tool for any text containing backslashes. Keep heredoc
  scripts to backslash-free edits.
- **How to spot it next time:** `grep -n '"[^"]*$' file.cc` finds lines with an unclosed
  string.

### A synthetic file from blend_builder fails to open, or a layer comes out unsupported

- **Symptom:** `BlendFile::from_bytes` fails on a fixture (`f.is_ok() failed`, often
  followed by a crash in the test). Or a layer in the fixture shows up in `unsupported`
  with its type name.
- **Cause:**
  - **Open failure:** `BlendBuilder::add_struct` requires every member type to be
    declared before it. A pointer to a struct declared later (`Key *key`) or to the
    struct itself (`KeyBlock *next`) breaks the SDNA.
  - **Unsupported layer:** a CustomData layer's type is matched by its data block's struct
    name. Raw layers (face maps, paint masks) must be written as Blender writes them, with
    SDNA index 0. A block typed as some other struct does not match.
- **Fix:** declare such pointers as `void *`, since the target block's own SDNA index
  decides what it holds. Write raw layer data with SDNA index 0.
- **How to spot it next time:** check the fixture's `add_struct` order. For a layer, run
  `blendex query FILE '$blocks'` on the built bytes and compare the data block's `struct`
  with the layer type's entry in `src/format/cd_types.cc`.

### The wasm module hangs (or traps) on a large file

- **Symptom:** an export of a large file prints `allocation error of size N`, then node
  sits at 0% CPU forever, or throws `RuntimeError: memory access out of bounds`.
- **Cause:** before litestl PR #24, `alloc::alloc` returned null when wasm memory (1 GB)
  ran out, and no container checks for null. In wasm, address 0 is ordinary memory, so
  the writes that followed corrupted the heap, including the allocator's lock. The
  trigger was building a whole 259 MB JSON document in memory.
- **Fix:** output now streams to JS in chunks (`ByteSink`), so no document is held whole.
  `alloc` aborts on failure, so a real out-of-memory traps at once and the API reports
  code `trap`. Sizes from untrusted input go through `ByteBuffer::allocate()`
  (`tryAlloc`), which returns an error instead.
- **How to spot it next time:** `allocation error` on stderr. Watch
  `Blendex.memorySize()`: wasm memory never shrinks, so a module that ran a big export
  keeps that memory until it is reloaded.

### A ListBase shows only its first item (modifiers, constraints...)

- **Symptom:** `object["Belt"].modifiers[*].name` lists one modifier where Blender shows
  five. Predicates through such lists (`object[modifiers.type == 8]`) miss later items.
- **Cause:** `ListIter` read the `next` pointer only when an item's first member was a
  pointer. Items such as `SubsurfModifierData` start with an embedded `ModifierData
  modifier`, whose own first member is `next`, so iteration stopped after one item.
- **Fix:** `ListIter::next` descends through leading embedded structs at offset 0 to
  find `next`. Regression test: `test_embedded_next` in `tests/test_views.cc`.
- **How to spot it next time:** compare a list's length in blendex
  (`... .modifiers | len`) with Blender's, on a file where the list holds subclasses.

### Every TypeScript call fails with "unknown struct blendex::InputBuffer"

- **Symptom:** after unrelated C++ changes, every TS test fails at `open()` with
  `constructWith: unknown struct ...`. The bindings generate fine, and the native tests pass.
- **Cause:** a litestl TS runtime bug. `createWasmHelpers` reads the binding-info offsets
  through a `HEAP32` view made before calling `LSTL_GetBindingInfo()`. That call
  allocates. Once the module's static data grew enough, the allocation grew memory and
  detached the view, so every offset read as `undefined` and every descriptor loaded
  with type 0.
- **Fix:** refresh the views right after the call (litestl PR #26).
- **How to spot it next time:** load the module and print `bindingInfo.Offsets.Base.type`.
  If it is `undefined` while the descriptor words in memory look right, a view was stale.
  Suspect stale views whenever a failure appears only after the wasm binary grows.

### Material export crashes on old files (segfault, no message)

- **Symptom:** `blendex export material` exits with a segfault on some 2.8x/2.9x files
  (Ace, AnimeGirl, Scene1). Exporting one material at a time shows which one.
- **Cause:** a Map Range node from before 3.0 has no storage. `get_ptr` gives a null
  target, `storage_view` an invalid `StructView`, and `StructView::field` dereferenced the
  view's null file pointer.
- **Fix:** `StructView::field` returns nothing for an invalid view, so every `get_*`
  reader falls back as it does for a missing member.
- **How to spot it next time:** lldb from Visual Studio fails to start here (it wants
  `python311.dll`). Bisect with `fputs` + `fflush(stderr)` trace points (tagged
  `CLAUDENOTE:`), first around the export stages, then per node.

### A versioning rule links a socket that Blender leaves unlinked

- **Symptom:** the 4.0 Specular Tint conversion in ToonBrdf (AnimeGirl) added a link from
  the Base Color source into its first Mix node. Blender 5.3 has no such link.
- **Cause:** during loading, Blender asks `socket->link` whether an input is linked. That
  pointer is the one stored in the file. `node_remove_link` clears it, but
  `node_add_link` never sets it. The 4.0 subsurface step had re-linked Base Color through
  a new Mix, so to the later Specular Tint step, Base Color looked unlinked.
- **Fix:** `Link::socket_ptr` records whether the target socket's pointer names the link
  (from the file; false for links added on load; cleared on removal). `link_into` asks
  it, as Blender's code does. `any_link_into` is for code that walks the link list.
- **How to spot it next time:** when a rule's links differ from Blender's only for nodes
  that an earlier rule touched, check whether Blender reads `sock->link` or walks
  `ntree->links`.

### An old group's vector interface range differs from the file

- **Symptom:** a 2.83 group's vector socket stores min -1, max 1, but Blender 5.3 shows
  min 0, max -1.
- **Cause:** for files before 3.0, Blender reads socket values as raw buffers in the 4.4
  layout (`value[3]`). A typed block, though, has already been converted to the 5.3
  layout (`value[4]`) by then. The zero-filled fourth component lands in `min`, and
  `min` in `max`. Raw (untyped) blocks from older 2.83 builds read correctly.
- **Fix:** `read_value_member` applies the same shift for typed vector values before 3.0.
- **How to spot it next time:** a range that is "shifted by one float" against the
  stored struct. Compare the file's `$dna.bNodeSocketValueVector` with the 5.3 struct.

### Nodes inserted on load get names like "Principled BSDF.001"

- **Symptom:** the 5.0 "Use Nodes" frame came out with `Material Output.001` and
  `Principled BSDF.001` where Blender has the plain names.
- **Cause:** `tools/gen_shader_nodes.py` added each node to a new material's default tree,
  which already holds a Principled BSDF and a Material Output. The generated default
  names took a `.001` suffix, and `is_active_output` was recorded as true.
- **Fix:** the generator clears the tree before adding each node type. New output nodes
  start inactive, and the after-load rule picks one active output per type.
- **How to spot it next time:** grep `node_decls.inc` for `BX_NODE_BEGIN(` names ending
  in a digit.

### A big-endian file lists no IDs

- **Symptom:** `blendex info` on a file saved on a big-endian machine (PowerPC Mac, SGI)
  shows blocks but no meshes, objects or other IDs.
- **Cause:** big-endian Blender stored a two-character ID code as an int, so the code
  bytes read `\0\0OB`, not `OB\0\0`. Nothing matched the ID codes.
- **Fix:** `read_bhead` (`src/format/blocks.cc`) turns `\0\0XY` into `XY\0\0`.
- **How to spot it next time:** `blendex query FILE '$blocks[*].code'`; codes starting
  with two NULs mean this.

### Only the low byte of a uint32 survives in big-endian files

- **Symptom:** the multires `hidden` bitmap lost every bit above bit 7, only in
  big-endian files.
- **Cause:** `read_column` converts through `store()`, which had no `U32` case and wrote a
  single byte. Little-endian reads of the same type take the `memcpy` fast path, so they
  were fine.
- **Fix:** `store()` handles `U32`.
- **How to spot it next time:** a synthetic test in both byte orders
  (`tests/test_export_mesh_extras.cc` does this). Any destination `Prim` that `store()`
  does not list falls into its one-byte default.

### MFace UV maps or colors are active in blendex but not in Blender

- **Symptom:** the mesh oracle reported `uv_maps.active` (or `color_attributes.active`)
  as the converted layer for blendex and `None` for Blender, on 2.57 files.
- **Cause:** in 5.3 the MFace conversion runs after the attributes have moved into
  attribute storage, so setting the old CustomData active flags has no effect. Converted
  layers are never active.
- **Fix:** `adapt_mface.cc` sets no active, render or default names.
- **How to spot it next time:** a rule that copies CustomData active indices is only
  right if it runs, in Blender, before `mesh_convert_customdata_to_storage`. Check where
  the versioning code sits (`do_versions` or after linking).

### A library path points at a folder that does not exist

- **Symptom:** library files resolve to a folder that does not exist, though they sit
  next to the linking file. (Found by the m11 pressure test, before any code read it.)
- **Cause:** `Library.filepath` (and `filepath_abs` in newer files) is the absolute path
  as it was when the file was saved, possibly on another machine or before a move. Blender resolves the
  library from `Library.name`, the path relative to the file that stores it.
- **Fix:** `BlendFile::library_path` reads `name`; `lib_path::resolve` applies `//`
  against the storing file, which for a library of a library is that library.
- **How to spot it next time:** `$libraries[*].resolved` names a folder from someone
  else's machine.

### The linked closure holds far more IDs than Blender loads

- **Symptom:** a walk of the linked IDs listed nearly every ID of a library file, while
  Blender loaded only the ones the main file uses. (Found by the m11 pressure test's
  prototype walk.)
- **Cause:** the walk followed `ID.next` and `ID.prev`. They are `void *` in DNA, so they
  look like any other pointer, but they chain every ID of the type in file order.
- **Fix:** `links.cc` skips the ID header's `next`, `prev`, `newid`, `lib`, `orig_id` and
  `py_instance`, every `owner_id`, and the loopback and weak members Blender's expand
  code leaves alone (`Key.from`, `Base.object`, ...).
- **How to spot it next time:** compare `$linked` with `bpy.data` after Blender opens the
  file (`tests/oracle/libraries/dump.py`). A run of IDs in file order, with no pointer
  from a used ID to each one, means a list link was followed.

### Blender crashes iterating bpy.data after open_mainfile

- **Symptom:** an oracle script crashed Blender (`EXCEPTION_ACCESS_VIOLATION` in
  `rna_ID_refine`, from `BlendData_meshes_begin`) on every file it opened.
- **Cause:** the script stored `bpy.data.meshes` and the like in a module-level dict
  before calling `bpy.ops.wm.open_mainfile`. Opening a file frees the old data, and those
  collection objects then point into freed memory.
- **Fix:** look the collections up after opening (`getattr(bpy.data, kind)`).
- **How to spot it next time:** the crash log's stack starts in a `BlendData_*_begin`
  under `pyrna_prop_collection_iter`. Never keep a `bpy.data` collection across a file
  load.

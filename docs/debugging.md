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

# Milestone 4 plan: `blendex query`

This refines the "Query language" section of `implementation-plan.md` into exact semantics.
The grammar is unchanged except where noted.

## Command

- `blendex query FILE QUERY [--depth N] [--max-items N] [--full] [--compact]`
- Exit code 3 on a query error. The error JSON gives the column (1-based) and, for an
  unknown member, the struct's member names.

## Model

- A query is evaluated as a **stream of items**, like jq.
- An item is one of:
  - a struct view;
  - a field view (a primitive, a fixed array, or a string);
  - a pointer target (an array behind a pointer, `Null`, `Dangling`, or raw bytes);
  - a list (`ListBase`);
  - an element of a primitive array;
  - a scalar produced by a function (number, string, bool, null);
  - a meta item: block, DNA struct, or file summary.
- **Normalization.** After every step, items are normalized:
  - A pointer field is dereferenced.
  - A target holding exactly one struct becomes that struct view.
  - A nested struct field becomes a struct view.
  - A `ListBase` field becomes a list.
  - A function pointer stays a field.
- **Singular vs. plural.** A query is singular when its source has a name or index
  selector (or is `$file`, or `$dna.X`) and no step explodes (`[*]`, slices, predicates, or
  mapping over an array). A singular result is written as one JSON value. A plural result
  is written as a JSON array, elided past `--max-items` with a trailing
  `{"$elided": <count>}`. Aggregating functions (`count`, `first`) make the result singular.

## Sources

- **ID types:**
  - Accepted as lower-case names (`mesh`, `object`, `material`, `light`/`lamp`,
    `collection`/`group`, ...) or as 2-letter codes (`ME`, `OB`).
  - They yield every ID with that code in file order, local and linked placeholders alike.
  - Codes come from the ID name, so screens (`SN` blocks) are `SR`/`screen`.
- `$file`: a summary like `blendex info`, without the ID lists.
- `$blocks`: one meta item per block. Each has the virtual fields `index`, `code`, `struct`,
  `count`, `length`, `old` and `owner`, which predicates can test.
- `$dna`: one meta item per struct (`name`, `size`). `$dna.Mesh` is that struct's schema;
  old and current names are both accepted.
- `$libraries` is reserved for milestone 9. Until then it is a query error.

## Steps

- **`.member` on a struct item:**
  - The member is found by its stored name or its current name.
  - An ID-like struct with no `name` member gets a virtual `name`: the ID name without its
    2-letter prefix.
  - An unknown member is an error that lists the struct's members.
- **`.member` on an array-like item** (a fixed array of structs, an array target, or a
  list) maps over the elements. The result is plural.
- **`.member` on null or dangling** yields null.
- **`.member` on a primitive** is an error.
- **`[selector]` on an array-like item:**

  | Selector | Selects |
  |---|---|
  | `INT` | one element; negative counts from the end; out of range yields nothing |
  | `A:B` | a half-open slice; either bound may be omitted; negatives count from the end |
  | `*` | every element |
  | `"name"` | the elements whose name equals the string: the ID name without prefix for IDs, otherwise the struct's `name` member |
  | predicate | the elements for which the predicate holds |

  - On the source, `"name"` matches **local** IDs only.
  - `lib:"path":"name"` matches a linked ID by its library path as stored and its name.
  - A predicate matches both local and linked IDs.
- **`[selector]` on a struct item** is an error, except that `[*]` on a struct yields its
  member values.

## Predicates

- `path op literal`, combined with `and`, `or`, `not` and parentheses.
- A path is one or more member names relative to the element, with auto-dereferencing:
  `data.totvert`.
- Operators: `== != < <= > >=` and `~`. `~` is a case-sensitive **substring** test,
  because no regex engine is available without exceptions.
- **Literals:** integers, floats, `"strings"` (escapes `\"`, `\\`), `true`, `false`,
  `null`.
- **How values compare:**
  - Numbers compare as doubles.
  - Strings compare bytewise.
  - `x == null` holds for null pointers and missing values.
  - Any other comparison between mismatched kinds is false, never an error.
  - A path through a missing member is an error, so typos are caught.
  - A path through a null pointer yields null.

## Functions (after `|`, applied in order)

| Function | Result |
|---|---|
| `count` | the number of items in the stream; singular |
| `first` | the first item; singular |
| `len` | per item: element count of an array, list or target; byte length of a string; 1 otherwise |
| `keys` | per struct item: its member names (stored names) |
| `schema` | per struct item: its DNA definition, as `blendex dna FILE STRUCT` prints it |
| `raw` | per item: `{"offset", "size", "block", "hex"}`, with the hex elided past 4 × `--max-items` bytes |
| `as(Struct)` | per item: reinterprets a raw target, or the bytes at a struct's offset, as `Struct` (an array when the bytes hold more than one) |
| `export(mesh)` | milestone 5; a query error until then |

## Implementation

- `src/query/lexer.*`: tokens with columns.
- `src/query/ast.h` and `src/query/parser.*`: recursive descent. Nodes live in vectors and
  refer to each other by index. Decoded strings live in a char pool.
- `src/query/eval.*`: the item stream and steps.
- `src/query/functions.*`: the functions.
- `src/query/write.*`: writing items through the `Materializer`.
- `src/cli/query.cc`: the command.
- Tests:
  - `tests/test_query.cc` covers parsing (including error columns) and evaluation on the
    synthetic file used by `test_views`, moved into `tests/support/`.
  - The corpus test runs a fixed list of queries on every corpus file and checks that they
    succeed.

## Pressure test (2026-12-02)

A fresh subagent was given this plan and the code, and asked to falsify it against the
corpus.

**Claims that survived:**
- ID codes come from ID names.
- `$dna.X` accepts both old and current names.
- `$blocks` performs acceptably. Measured afterwards on the largest file, Teak.blend
  (185 MB, 276k blocks): `$blocks | count` takes 0.2 s with a 280 MB peak, and expanding
  all 553k vertices takes 0.4 s with a 403 MB peak.
- Keywords can stay contextual: no DNA member is named `and`, `or`, `not`, `true`,
  `false` or `null`.

**Claims that broke, and how the design changed:**
1. **"One struct becomes a struct view" made `layers[*]` fail on single-layer meshes**,
   which are all of `pipe fox`'s meshes.
   - The collapse stays, but a struct now selects like a one-element array.
   - `[*]` on a struct is the struct itself; a new `values` function lists member values.
2. **The virtual `name` didn't cover linked placeholders** (bare `ID`, whose `name`
   carries the prefix), or IDs whose struct has its own `name` (Image, Library, VFont,
   bSound, MovieClip, Text).
   - `.name` on any ID root is now the ID name without its prefix.
3. **"A missing member is an error" broke on mixed streams**: objects of different types,
   modifier subtypes, linked placeholders.
   - A value lacking the member is now dropped, and a predicate on it is false.
   - It is an error only when no value has the member. Placeholders never count, because
     AceScene's meshes are all linked.
4. **Base-struct lookup was missing.** Modifiers have no `name`; it lives in the
   `modifier` member.
   - Members are now looked up in the leading base struct too, for steps, predicates and
     name selectors.
5. **CD layer data and `char *` names weren't typed in steps.**
   - CD typing moved into the view layer (`cd_layer_data`), which the materializer and
     evaluator share.
   - `char *` into a raw block normalizes to a string.
6. **Comparing numbers as doubles broke 5.x stable ids**, which are above 2^53.
   - Integers now compare as int64.
   - Hex literals and `"0x…"` strings are accepted, and `old` prints as hex.
7. **Shell quoting broke:** PowerShell 5.1 strips double quotes, and bash expands `$`.
   - The query language accepts single-quoted strings.
   - Added `--query-file PATH|-`.
   - The pitfalls are documented in `docs/query.md`.
8. **Predicate paths were underspecified.**
   - They now take `[INT]` indexes and use any-match semantics through arrays.
   - A missing member never matches, not even `== null`.
9. **Empty singular results were unspecified.**
   - A source name miss is an error that lists candidates, and points to `lib:` when a
     linked ID has the name.
   - Other empty singular results print `null`.
10. **Unknown escapes were unspecified.** Only `\"`, `\'` and `\` are escapes; any other
    backslash is literal, so Windows library paths survive.
11. **Sources lacked aliases.**
    - DNA struct names (`Mesh`) and `SN` are now accepted as sources.
    - `lib:` matches the library's file name too.
    - `contains` was added as a word form of `~`.

**Not adopted:**
- **Purely syntactic output shape.** `.member` over an array that holds more than one
  value still prints an array, even when the source was singular. Writing `[*]` makes the
  shape explicit, and the docs say so.
- **Rejecting regex metacharacters in `~`.** It is documented as a substring test.
- **Reaching `ListBase.first` and `last`.** Use `| raw` on the list's owner instead.
- **Aliases in `$blocks[struct == …]`.** It compares stored struct names.

# Queries

```
blendex query FILE 'QUERY' [--depth N] [--max-items N] [--full] [--compact] [--no-libraries]
blendex query FILE --query-file PATH      # or --query-file - to read stdin
```

A query picks data out of a .blend file and prints it as JSON, following
[output-format.md](output-format.md). Errors exit with code 3 and say which column of the
query is at fault. Where it helps, the error also lists the alternatives (the struct's
members, or the IDs that do exist).

Linked IDs are followed into their library files unless `--no-libraries` is given; see
[libraries.md](libraries.md).

## Examples

```
mesh | count                                  how many meshes (local and linked)
object[*].name                                every object's name
object["Cube"].data.totvert                   follow a pointer, read a member
object[type == 1 and not (name ~ "WGT")].name  filter
mesh["Body"].vdata.layers[*].name             CustomData layer names
mesh["Body"].vdata.layers["UVMap"].data[0:4]  the first four elements of a layer
mesh["Body"].mvert | len                      element count of an array
object["Rig"].modifiers[*].name               list items, base-struct members
mesh[lib:"rig.blend":"Body"]                  a linked ID, read from its library
$libraries[*].status                          the library files, and whether they opened
$linked[*].name                               every ID Blender would load from them
$blocks[code == "ME"]                         block headers
$blocks[old == 0x1a2b]                        find a block by address
$dna.Mesh                                     the file's definition of a struct
mesh["Body"] | keys                           member names
```

## Shell quoting

- Quote the whole query in single quotes in bash, so `$file` and `"` survive.
- **Windows PowerShell 5.1 strips double quotes** from arguments passed to programs. Use
  single-quoted strings inside the query (`object['Cube']`), or `--query-file`.
- Strings may use `"…"` or `'…'`. Only `\"`, `\'` and `\\` are escapes; any other
  backslash is kept as written, so Windows paths such as `'//..\rig.blend'` work.

## Grammar

```
query     := source ('[' selector ']')? step* ('|' func)*
source    := idtype | '$file' | '$blocks' | '$dna' ('.' StructName)? | '$libraries' | '$linked'
step      := '.' member | '[' selector ']'
selector  := INT | INT? ':' INT? | '*' | STRING | 'lib' ':' STRING ':' STRING | predicate
predicate := conj ('or' conj)*
conj      := atom ('and' atom)*
atom      := 'not' atom | '(' predicate ')' | path cmp literal
path      := member ('[' INT ']')? ('.' member ('[' INT ']')?)*
cmp       := '==' | '!=' | '<' | '<=' | '>' | '>=' | '~' | 'contains'
literal   := INT | 0xHEX | FLOAT | STRING | 'true' | 'false' | 'null'
func      := count | first | len | keys | values | schema | raw | as(StructName)
           | export(KIND) | export(mesh, normals)
```

- `and`, `or`, `not`, `lib` and the function names are only keywords where the grammar
  expects them. A member named `count` or `lib` can still be used with `.count` or
  `lib == …`.

## Sources

| Source | Yields |
|---|---|
| `mesh`, `object`, `material`, ... | every ID of that type, local and linked, in file order |
| `ME`, `OB`, ... | the same, by 2-letter code (`SN` is accepted for screens) |
| `Mesh`, `Object`, `bArmature`, ... | the same, by DNA struct name |
| `$file` | a summary: version, layout, compression, ID counts |
| `$blocks` | one entry per block: `index`, `code`, `struct`, `count`, `length`, `old`, `owner` |
| `$dna` | one entry per struct: `name`, `size`, `members` |
| `$dna.Mesh` | that struct's definition (stored or current name) |
| `$libraries` | one entry per library file Blender would open: `path`, `resolved`, `status`, `message` ([libraries.md](libraries.md)) |
| `$linked` | every ID Blender would load from the libraries, read from its library file |

ID type words: scene, library, object, mesh, curve, metaball, material, texture, image,
lattice, light (lamp), camera, shapekey (key), world, screen, font, text, speaker, sound,
collection (group), armature, action, nodetree, brush, particle, gpencil, windowmanager,
movieclip, mask, linestyle, palette, paintcurve, cachefile, workspace, lightprobe, curves,
pointcloud, volume, greasepencil.

## How evaluation works

A query produces a **stream of values**, like jq. Each step applies to every value in the
stream.

- **Selector right after the source:** it picks from the source's list.
  - `mesh[0]` is the first mesh.
  - `mesh["Body"]` is the *local* mesh named Body. Use `lib:"path":"name"` for a linked one.
    The path may be the library path as stored or just its file name.
  - A predicate, such as `[name == "Body"]`, matches local and linked IDs alike.
- **`.member`:**
  - **Names:** a member is found by its stored name (`totvert`) or its current name
    (`verts_num`).
  - **Base structs:** a member missing from a struct is looked up in its leading base struct,
    the way DNA structs embed `ID id` or `ModifierData modifier`. So `.name` works on any
    modifier, and `.us` works on any ID.
  - **IDs:** `.name` on an ID is the name without its 2-letter prefix (`"Cube"`, not
    `"MECube"`), even for linked placeholders and for IDs whose struct has its own `name`
    member (Image, Library). Use `.id.name` for the stored name, and `.filepath` for a
    library or image path.
  - **Pointers** are followed automatically. A pointer to exactly one struct becomes that
    struct.
  - **Arrays and lists:** `.member` on an array or a `ListBase` applies to every element.
  - **Missing members:** values that lack the member are dropped, such as cameras when
    asking `object[*].data.totvert`. It is an error only when *no* value has it, which is
    usually a typo, and the error lists the members that exist. A linked ID reads as the ID
    in its library file. A placeholder that cannot be followed (its library is missing,
    say) holds no data and is always dropped silently.
- **`[selector]` after a step:** it applies to each value.
  - **Index and slice:** `[i]` (negative counts from the end) and `[a:b]` (half-open, either
    bound optional) index arrays and lists.
  - **All:** `[*]` yields every element.
  - **Name:** `["name"]` keeps elements whose name matches: the ID name for IDs, otherwise
    the struct's `name` member.
  - **One struct:** a single struct acts as a one-element array, so `layers[*]` and
    `layers[0]` work whether a mesh has one layer or several.
  - **The first match of a filter:** `object[type == 1][0]` is *not* the first mesh object.
    The second selector applies to each object on its own, so every one is kept. Use
    `object[type == 1] | first`.
- **Typed data:** CustomData layer `data` is typed from the layer type, so `data[0]` is a
  number or a vector. A `char *` is a string.
- **Not typed:** 5.x `AttributeArray.data` is raw bytes, because its type is stored in the
  `Attribute` that points to it. Use `| export(mesh)` for typed values, or `| raw`.

## Predicates

- A condition compares a path against a literal.
- **Paths** are relative to the element being tested. They follow pointers and accept
  indexes: `data.totvert > 100`, `loc[2] > 0`.
- **Through arrays or lists,** a condition holds if it holds for any value:
  `object[modifiers.type == 8]` is "has a modifier of type 8".
- **Comparing values:**
  - Integers compare exactly, so 64-bit addresses are safe.
  - Integer literals may be hex (`0x1a2b`), and an integer also compares equal to a
    `"0x1a2b"` string.
  - Floats compare as doubles. Strings compare bytewise.
  - `~` and `contains` are a case-sensitive **substring** test. They are not regular
    expressions.
- **Null:** `x == null` holds for null pointers, and also when the path runs into one.
- **Missing members:** a member missing from an element never matches, not even with
  `== null`. It is an error only if no element has it.
- **Mismatched kinds:** comparing values of different kinds (a string with a number) is
  false, and `!=` is true.

## Functions

| Function | Result |
|---|---|
| `count` | the number of values in the stream |
| `first` | the first value |
| `len` | for each value: the element count of an array, list or pointer target; a string's length; 1 for anything else |
| `keys` | for each struct: its member names, as stored |
| `values` | for each struct: its member values |
| `schema` | for each struct: its DNA definition |
| `raw` | for each value: `{offset, size, block, hex}`, the bytes as stored (hex elided past 4 × `--max-items` bytes) |
| `as(Struct)` | for each value: the same bytes read as `Struct`. A raw pointer target becomes an array of them |
| `export(mesh)` | for each mesh ID: the mesh in the normalized model of `data-model.md` (`object[type == 1].data \| export(mesh)`) |
| `export(mesh, normals)` | the same, with `corner_normals` for every mesh with faces, not only those with custom normals |
| `export(object)`, `export(armature)` | for each object or armature ID: the model of `data-model-scene.md` (`object[type == 25] \| export(object)`) |
| `export(material)` | for each material ID: the Material of `data-model-material.md`, without the node groups it uses (`material["Skin"] \| export(material)`) |

- **`count` vs `len`:** `mesh["Body"].mvert | count` is 1, because the stream holds one
  array. `mesh["Body"].mvert | len` is the vertex count, and so is
  `mesh["Body"].mvert[*] | count`.

## Output shape

- **One value:** a query whose source is selected by index, name or `lib:`, or is `$file`
  or `$dna.X`, prints one value. If nothing matched, it prints `null`.
- **An array:** every other query prints an array, as does a single-value query that
  applied `.member` to an array.
- **Long results:** an array longer than `--max-items` ends with `{"$elided": n}`.
- **Depth:** `--depth` (default 2) controls how deep each value is written.

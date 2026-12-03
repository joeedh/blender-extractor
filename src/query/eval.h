#pragma once

/** \file
 * Query evaluation: items, the stream, steps, selectors and predicates.
 *
 * A query is evaluated as a stream of items (see docs/query.md). Items are views into
 * the file, or small scalars, so a stream of a million elements costs a million small
 * structs and decodes nothing until it is written.
 */

#include "blend/view.h"
#include "query/ast.h"
#include "value/materialize.h"

#include <optional>
#include <string_view>

namespace bx::query {

/** Set in an Export item's `i` when the query asked for `export(mesh, normals)`. */
inline constexpr int64_t k_export_normals = int64_t(1) << 16;

struct Item {
  enum class Kind : uint8_t {
    Struct,   ///< `s`
    Field,    ///< `f`: a primitive, fixed array, string or opaque value
    Target,   ///< `t`: an array behind a pointer, raw bytes, null or dangling
    List,     ///< `s` is the ListBase
    PrimElem, ///< `offset`, `prim`, `comps`: one element of a primitive array
    Int,      ///< `i`
    Float,    ///< `d`
    String,   ///< `str` (a view into the file or the query)
    Bool,     ///< `i`
    Null,
    Block,     ///< `index`: a block summary
    DnaStruct, ///< `index`: a struct name and size
    Schema,    ///< `index`: a struct definition
    Keys,      ///< `s`: member names of a struct
    Raw,       ///< `offset`, `size`, `index` (block or -1): bytes as hex
    File,      ///< the file summary
    Export,  ///< `index`: an ID block; `i`: its `exporter::Kind`, plus `k_export_normals`
    Library, ///< `index`: an entry of the main file's `Libraries`
  };
  Kind kind = Kind::Null;
  StructView s;
  FieldView f;
  Target t;
  int64_t i = 0;
  double d = 0;
  std::string_view str;
  int32_t index = -1;
  size_t offset = 0;
  int64_t size = 0;
  Prim prim = Prim::None;
  int comps = 1;
  /** For Int: written as a "0x…" string (addresses). */
  bool hex = false;
  /** The file `index` or `offset` refer to, for kinds without a view; null for the main
   * file. */
  const BlendFile *file = nullptr;
};

using ItemList = util::Vector<Item, 4>;

/** The result of evaluating a query: the stream, and whether it is written as one value
 * (singular) or as an array (plural). */
struct Stream {
  ItemList items;
  bool plural = true;
};

class Evaluator {
public:
  Evaluator(const BlendFile &file, const Query &q) : file_(file), q_(q)
  {
  }

  /** Source, steps and functions. */
  Status run(Stream &out);

  /* Shared with functions.cc and write.cc. */
  const BlendFile &file() const
  {
    return file_;
  }
  Item normalize(Item it) const;
  bool is_id_root(const StructView &s) const;
  std::string_view id_display_name(const BlendFile &f, int32_t block) const;
  /** The file an item's data lives in. */
  const BlendFile &file_of(const Item &it) const;
  /** A link placeholder, followed into its library when following is on. */
  Item follow(Item it) const;

private:
  Status source(Stream &out);
  Status step(const Step &st, Stream &io);
  /* With `found` null, a missing member is an error. Otherwise items lacking it are
   * skipped, and `*found` is set whenever some item has it. */
  Status member(const Item &it,
                std::string_view name,
                int col,
                ItemList &out,
                bool &plural,
                bool *found);
  Status select(const Item &it, const Selector &sel, ItemList &out, bool &plural);
  Status
  select_from(const ItemList &elems, const Selector &sel, bool source, ItemList &out);
  Status source_miss(const ItemList &all) const;
  Status functions(Stream &io);

  std::optional<FieldView> find_field(const StructView &s, std::string_view name) const;
  bool is_array_like(const Item &it) const;
  /** A linked ID's placeholder: a bare `ID` struct with no data of its type. */
  bool is_placeholder(const Item &it) const;
  Status library_member(const Item &it, std::string_view name, int col, Item &out) const;
  void elements(const Item &it, ItemList &out) const;
  int64_t element_count(const Item &it) const;
  Item element_at(const Item &it, int64_t i) const;
  bool element_name(const Item &it, std::string_view &out) const;
  double read_prim_double(const Item &it) const;

  /* Predicates. `found` is cleared when a path member exists on no value of the path. */
  Status test(int pred, const Item &elem, bool &result, bool &found);
  Status path_values(
      const PredNode &n, const Item &elem, ItemList &out, bool &found, bool strict);
  Status test_strict(int pred, const Item &elem);

  Status error(int col, const char *fmt, ...) const;

  const BlendFile &file_;
  const Query &q_;
};

/** Writes one item through `m`. */
void write_item(const Evaluator &ev,
                Materializer &m,
                JsonWriter &w,
                const Item &it,
                const MaterializeOptions &opts);

/** Parses, evaluates and writes `text` against `file`. */
Status run_query(const BlendFile &file,
                 std::string_view text,
                 const MaterializeOptions &opts,
                 JsonWriter &w);

} // namespace bx::query

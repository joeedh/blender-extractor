#pragma once

/** \file
 * The parsed form of a query (see docs/query.md for the language).
 *
 * Nodes refer to each other by index into the vectors of `Query`, and every string
 * (identifiers and decoded literals) lives in `Query::chars`, so a `Query` owns all of
 * its data and does not borrow the query text.
 */

#include "format/blocks.h"
#include "litestl/util/vector.h"

#include <cstdint>
#include <string_view>

namespace bx::query {

namespace util = litestl::util;

/** A string in `Query::chars`. */
struct StrRef {
  uint32_t off = 0;
  uint32_t len = 0;
};

enum class CmpOp : uint8_t { Eq, Ne, Lt, Le, Gt, Ge, Contains };

struct Literal {
  enum class Kind : uint8_t { Int, Float, String, Bool, Null };
  Kind kind = Kind::Null;
  int64_t i = 0;
  double f = 0;
  bool b = false;
  StrRef s;
};

/** One segment of a predicate path: `name` or `name[index]`. */
struct PathSeg {
  StrRef name;
  bool has_index = false;
  int64_t index = 0;
};

/** A predicate node. `Cmp` compares the path `path_first .. +path_count` (indices into
 * `Query::path`) against `lit`. */
struct PredNode {
  enum class Kind : uint8_t { Or, And, Not, Cmp };
  Kind kind = Kind::Cmp;
  int a = -1;
  int b = -1;
  int path_first = 0;
  int path_count = 0;
  CmpOp op = CmpOp::Eq;
  Literal lit;
  int col = 0;
};

struct Selector {
  enum class Kind : uint8_t {
    Index, ///< `[3]`, `[-1]`
    Slice, ///< `[a:b]`, either bound optional
    All,   ///< `[*]`
    Name,  ///< `["Cube"]`
    Lib,   ///< `[lib:"//rig.blend":"Rig"]`
    Pred,  ///< `[type == 1 and ...]`
  };
  Kind kind = Kind::All;
  int64_t a = 0;
  int64_t b = 0;
  bool has_a = false;
  bool has_b = false;
  StrRef s1;
  StrRef s2;
  int pred = -1;
  int col = 0;
};

struct Step {
  enum class Kind : uint8_t { Member, Select };
  Kind kind = Kind::Member;
  StrRef name;
  Selector sel;
  int col = 0;
};

struct Func {
  StrRef name;
  StrRef arg;
  bool has_arg = false;
  StrRef arg2; ///< an option after a comma: `export(mesh, normals)`
  bool has_arg2 = false;
  int col = 0;
};

struct Source {
  enum class Kind : uint8_t { Ids, File, Blocks, Dna, Libraries, Linked };
  Kind kind = Kind::Ids;
  BlockCode code{};  ///< for Ids
  StrRef type_name;  ///< the word the query used, for messages
  StrRef dna_struct; ///< for `$dna.X`
  bool has_dna_struct = false;
  bool has_sel = false;
  Selector sel; ///< applies to the source's collection
  int col = 0;
};

struct Query {
  Source source;
  util::Vector<Step, 8> steps;
  util::Vector<Func, 4> funcs;
  util::Vector<PredNode, 8> preds;
  util::Vector<PathSeg, 8> path;
  util::Vector<char, 128> chars;

  std::string_view str(StrRef r) const
  {
    return std::string_view(chars.data() + r.off, r.len);
  }
};

} // namespace bx::query

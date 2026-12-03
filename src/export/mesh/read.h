#pragma once

/** \file
 * Reading helpers shared by the mesh adapters: struct-member columns read straight from
 * the file's bytes, and CustomData layer lists.
 */

#include "blend/blend_file.h"
#include "blend/view.h"
#include "export/mesh/model.h"
#include "format/cd_types.h"

namespace bx::mesh {

/**
 * `count` elements spaced `stride` bytes apart from `base`, each `comps` contiguous
 * values of `prim`. A struct member over an array of structs, or a plain primitive array.
 */
struct Column {
  size_t base = 0;
  int64_t stride = 0;
  int64_t count = 0;
  Prim prim = Prim::None;
  int comps = 1;
  bool ok = false;
};

/** Member `name` (stored or current) of each struct in a `Structs` target. */
Column member_column(const BlendFile &f, const Target &t, std::string_view name);

/** The whole of each element of a `Prims` target, or of a `Structs` target whose members
 * all share one primitive type and fill the struct exactly (vec3f, MLoopCol, ...). */
Column element_column(const BlendFile &f, const Target &t);

/** Reads `min(col.count, count)` elements into `out` (`count * comps` values of `dst`),
 * converting each value. Returns how many were read. */
int64_t
read_column(const BlendFile &f, const Column &col, Prim dst, int64_t count, void *out);

/** One value of a column as a double / an integer. */
double column_double(const BlendFile &f, const Column &col, int64_t i, int comp = 0);
int64_t column_int(const BlendFile &f, const Column &col, int64_t i, int comp = 0);

/** One `CustomDataLayer` of a mesh. */
struct CdLayer {
  StructView view;
  const char *source = ""; ///< "vdata", "edata", "pdata", "ldata", "fdata"
  Domain domain = Domain::Point;
  int type = -1;
  std::string_view name;
  const CdTypeInfo *info = nullptr; ///< nullptr for an unknown type or null data
  Target data;
  int active = 0;     ///< index of the active layer among layers of this type
  int active_rnd = 0; ///< same, for render
  int index_in_type = 0;
  int flag = 0;
  bool claimed = false;
};

/** The layers of CustomData member `member` ("vdata", ...) of mesh `me`. */
void collect_layers(const BlendFile &f,
                    const StructView &me,
                    const char *member,
                    Domain d,
                    util::Vector<CdLayer, 16> &out);

/** An integer member of `s`, or `fallback` when the member does not exist. */
int64_t get_int(const StructView &s, std::string_view name, int64_t fallback = 0);
/** A char-array member of `s` as a string, or "". */
std::string_view get_str(const StructView &s, std::string_view name);
/** The target of pointer member `name`, or a null target. */
Target get_ptr(const StructView &s, std::string_view name);

/** A CD type's name for `unsupported`: the table name, or "CD_<n>" when unknown. */
util::string cd_type_label(const CdLayer &l);
/** Records `l` as unsupported. */
void add_unsupported(Mesh &m, const CdLayer &l);

} // namespace bx::mesh

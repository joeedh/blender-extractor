#pragma once

/** \file
 * SDNA: the schema embedded in every .blend file (the `DNA1` block).
 *
 * The block holds four tables: member names (`NAME`), type names (`TYPE`), type sizes
 * (`TLEN`) and structs (`STRC`, each a type index plus (type, name) member pairs).
 * Member names carry the C declarator: `*next`, `**mat`, `name[66]`, `*tex[18]`,
 * `(*func)()`, `mat[4][4]`.
 *
 * Structs have no implicit padding (Blender's makesdna enforces this), so member offsets
 * are running sums of member sizes. Names are the file's own: older files use the old
 * "static" names (`totvert`, `Lamp`); mapping them to current names is a later layer.
 *
 * Strings returned by Sdna point into the file's bytes, which must outlive it.
 */

#include "base/status.h"
#include "fileio/endian_reader.h"

#include "litestl/util/map.h"
#include "litestl/util/vector.h"

#include <cstdint>
#include <span>
#include <string_view>

namespace bx {

/** A member declarator, parsed from an SDNA name such as `*mat[4]` or `(*func)()`. */
struct MemberDecl {
  std::string_view decl; ///< the full name as stored, e.g. `*mat[4]`
  std::string_view id;   ///< the bare identifier, e.g. `mat`
  /** Number of `*` before the identifier (0 for a value member). */
  uint8_t pointer_depth = 0;
  /**
   * The parenthesized form `(*name)...`: a function pointer `(*func)()` or a pointer to
   * an array `(*co)[3]`. Either way the member is one pointer; `dims` (if any) then
   * describe the pointee, not the member.
   */
  bool paren_pointer = false;
  uint8_t ndims = 0;
  int32_t dims[4] = {0, 0, 0, 0};

  bool is_pointer() const
  {
    return pointer_depth > 0 || paren_pointer;
  }
  /** Number of elements in the member itself (1 unless it is an array). */
  int64_t array_len() const;
};

/** Parses an SDNA member name. Returns false for a name blendex cannot interpret. */
bool parse_member_decl(std::string_view name, MemberDecl &out);

/** How a primitive type is stored. Chosen by type name, never by type index. */
enum class Prim : uint8_t {
  None, ///< not a primitive (a struct, or an opaque runtime type)
  Char, ///< `char`: text or a small signed integer
  I8,
  U8,
  I16,
  U16,
  I32,
  U32,
  I64,
  U64,
  F32,
  F64,
  Bool,
  Void,
};

const char *prim_name(Prim p);

enum class MemberKind : uint8_t {
  Primitive, ///< a primitive value or fixed array of them
  Struct,    ///< a nested struct value or fixed array of them
  Pointer,   ///< a pointer, pointer array, or `(*x)...` pointer
  Opaque,    ///< a value of a type that is neither a struct nor a known primitive
};

const char *member_kind_name(MemberKind k);

struct Member {
  MemberDecl decl;
  int32_t type_index = -1;
  MemberKind kind = MemberKind::Opaque;
  Prim prim = Prim::None;
  /** For MemberKind::Struct: the struct index of the value type. */
  int32_t struct_index = -1;
  int64_t offset = 0;
  int64_t size = 0;
  /** Size of one element: the type size, or the pointer size for pointers. */
  int64_t elem_size = 0;
};

struct StructDef {
  int32_t type_index = -1;
  std::string_view name;
  /** Size from the TLEN table. */
  int64_t size = 0;
  /** Sum of member sizes. Equal to `size` in every file Blender writes. */
  int64_t computed_size = 0;
  int32_t first_member = 0;
  int32_t member_count = 0;
};

class Sdna {
public:
  /** Parses a DNA1 block payload. `pointer_size` comes from the file header. */
  static Result<Sdna>
  parse(std::span<const uint8_t> payload, Endian endian, int pointer_size);

  int pointer_size() const
  {
    return pointer_size_;
  }

  int type_count() const
  {
    return int(type_names_.size());
  }
  std::string_view type_name(int type_index) const
  {
    return type_names_[type_index];
  }
  int64_t type_size(int type_index) const
  {
    return type_sizes_[type_index];
  }
  Prim type_prim(int type_index) const
  {
    return type_prims_[type_index];
  }
  /** The struct index for a type, or -1 if the type is not a struct. */
  int struct_for_type(int type_index) const
  {
    return type_struct_[type_index];
  }

  int name_count() const
  {
    return name_count_;
  }

  int struct_count() const
  {
    return int(structs_.size());
  }
  const StructDef &struct_at(int struct_index) const
  {
    return structs_[struct_index];
  }
  std::span<const Member> members(int struct_index) const;

  /** The struct named `name`, or -1. */
  int find_struct(std::string_view name) const;
  /** The member of `struct_index` whose bare identifier is `id`, or nullptr. */
  const Member *find_member(int struct_index, std::string_view id) const;

  /** Number of structs whose TLEN size differs from the sum of their members. */
  int size_mismatch_count() const
  {
    return size_mismatches_;
  }

private:
  int pointer_size_ = 8;
  int name_count_ = 0;
  util::Vector<std::string_view, 4> type_names_;
  util::Vector<int64_t, 4> type_sizes_;
  util::Vector<Prim, 4> type_prims_;
  util::Vector<int32_t, 4> type_struct_;
  util::Vector<StructDef, 4> structs_;
  util::Vector<Member, 4> members_;
  /** FNV-1a hash of a struct name -> struct index. Collisions fall back to a scan. */
  util::Map<uint64_t, int32_t> struct_by_hash_;
  bool hash_collision_ = false;
  int size_mismatches_ = 0;
};

/** 64-bit FNV-1a, used for name lookups. */
uint64_t fnv1a64(std::string_view s);

} // namespace bx

#pragma once

/** \file
 * Zero-copy views into struct data.
 *
 * A `StructView` is one struct value at a file offset. A `FieldView` is one member of it,
 * or one element of an array member. Pointers dereference to a `Target`, which describes
 * the block a pointer leads to and how to read it. Nothing is decoded until a view reads
 * it.
 *
 * Views borrow the `BlendFile` and the `Member` records inside its `Sdna`: moving or
 * destroying the file invalidates them.
 */

#include "blend/blend_file.h"

#include <optional>
#include <string_view>

namespace bx {

class FieldView;
struct Target;

/** A block counts as raw (untyped) when its SDNA index is 0: `raw_data` in 5.x files,
 * and in older files the index Blender's raw writes used, whatever struct sits there. */
inline bool block_is_raw(const BlockInfo &b)
{
  return b.sdna_index == 0;
}

class StructView {
public:
  StructView() = default;
  StructView(const BlendFile *file, int struct_index, size_t offset, int32_t owner)
      : file_(file), struct_index_(struct_index), offset_(offset), owner_(owner)
  {
  }

  bool valid() const
  {
    return file_ != nullptr && struct_index_ >= 0;
  }
  const BlendFile &file() const
  {
    return *file_;
  }
  int struct_index() const
  {
    return struct_index_;
  }
  const StructDef &def() const
  {
    return file_->sdna().struct_at(struct_index_);
  }
  std::string_view type_name() const
  {
    return def().name;
  }
  /** Absolute file offset of the struct's first byte. */
  size_t offset() const
  {
    return offset_;
  }
  /** The ID block whose scope pointers inside this struct resolve in (-1 for none). */
  int32_t owner() const
  {
    return owner_;
  }
  std::span<const Member> members() const
  {
    return file_->sdna().members(struct_index_);
  }

  /** A member by its stored or current name. */
  std::optional<FieldView> field(std::string_view name) const;
  FieldView field_at(const Member &m) const;

private:
  const BlendFile *file_ = nullptr;
  int struct_index_ = -1;
  size_t offset_ = 0;
  int32_t owner_ = -1;
};

/** What a dereferenced pointer leads to. */
struct Target {
  enum class Shape : uint8_t {
    Null,     ///< the pointer was 0
    Dangling, ///< nothing in scope has this address
    Structs,  ///< `count` structs of `struct_index`
    Prims,    ///< `count` values of `prim`, `components` each (e.g. a `(*co)[3]` pointer)
    Pointers, ///< `count` pointers (a `**x` member)
    Bytes,    ///< raw bytes of unknown type
  };
  Shape shape = Shape::Null;
  /** The file holding the target (and the pointer); null for a default Target. */
  const BlendFile *file = nullptr;
  uint64_t old = 0;
  int32_t block = -1;
  int32_t owner = -1; ///< scope for pointers inside the target
  size_t offset = 0;  ///< absolute file offset of the payload
  int64_t count = 0;  ///< elements (bytes for `Bytes`)
  int struct_index = -1;
  Prim prim = Prim::None;
  int components = 1;
  /** For `Pointers`: the declared struct of each element pointer, or -1. */
  int element_struct = -1;

  bool found() const
  {
    return shape != Shape::Null && shape != Shape::Dangling;
  }
};

/** One member (or one element of an array member) of a struct value. */
class FieldView {
public:
  FieldView() = default;
  FieldView(
      const BlendFile *file, const Member *m, size_t offset, int32_t owner, int dim = 0)
      : file_(file), member_(m), offset_(offset), owner_(owner), dim_(dim)
  {
  }

  const Member &member() const
  {
    return *member_;
  }
  MemberKind kind() const
  {
    return member_->kind;
  }
  std::string_view name() const
  {
    return member_->decl.id;
  }
  size_t offset() const
  {
    return offset_;
  }
  const BlendFile &file() const
  {
    return *file_;
  }
  int32_t owner() const
  {
    return owner_;
  }

  /** True while array dimensions remain; `count()` elements of `element(i)`. */
  bool is_array() const
  {
    return dim_ < member_->decl.ndims && !member_->decl.paren_pointer;
  }
  int64_t count() const
  {
    return is_array() ? member_->decl.dims[dim_] : 1;
  }
  FieldView element(int64_t i) const;
  /** True for a `char` array whose last dimension is the only one left: a string. */
  bool is_string() const;
  std::string_view as_string() const;

  /** Reads a scalar primitive. Integers widen; floats convert. */
  int64_t as_int() const;
  uint64_t as_uint() const;
  double as_double() const;
  /** A scalar nested struct. */
  StructView as_struct() const;

  bool is_function_pointer() const
  {
    return member_->kind == MemberKind::Pointer && member_->decl.paren_pointer &&
           member_->decl.ndims == 0;
  }
  /** The stored pointer value of a scalar pointer. */
  uint64_t pointer_value() const;
  Target deref() const;

  /** Bytes covered by this view: the whole remaining array, or one value. */
  int64_t byte_size() const
  {
    return is_array() ? count() * element_size() : element_size();
  }

private:
  int64_t element_size() const;

  const BlendFile *file_ = nullptr;
  const Member *member_ = nullptr;
  size_t offset_ = 0;
  int32_t owner_ = -1;
  int dim_ = 0;
};

/** Element `i` of a `Structs` target. */
StructView target_struct(const BlendFile &file, const Target &t, int64_t i);

/** Resolves pointer `old` in `owner`'s scope, read as `count` of `declared` structs or
 * primitives when the block is raw. Shared by FieldView::deref and pointer arrays. */
Target resolve_target(const BlendFile &file,
                      uint64_t old,
                      int32_t owner,
                      int declared_struct,
                      Prim declared_prim,
                      int components,
                      int pointer_depth);

/** The first-to-last items of a `ListBase` (via each item's leading `next` pointer). */
class ListIter {
public:
  ListIter(const BlendFile &file, const StructView &listbase);
  /** The next item, or an invalid view at the end. Stops after `blocks().size()` items.
   */
  StructView next();
  /** Set when the list ended on a pointer that did not resolve. */
  uint64_t dangling() const
  {
    return dangling_;
  }

private:
  const BlendFile &file_;
  uint64_t cur_ = 0;
  int32_t owner_ = -1;
  size_t guard_ = 0;
  uint64_t dangling_ = 0;
};

/** True if `s` is a `ListBase` struct. */
bool is_listbase(const BlendFile &file, int struct_index);

struct CdTypeInfo;

/**
 * The `data` of a `CustomDataLayer`, typed from the CD type table: a raw block becomes a
 * primitive array of the layer's element type. `info` receives the layer type's meaning
 * (nullptr when the number is unknown or the data is null).
 */
Target cd_layer_data(const BlendFile &file,
                     const StructView &layer,
                     const CdTypeInfo **info = nullptr);

/** A view of ID block `block` (element 0). */
StructView id_view(const BlendFile &file, int32_t block);

} // namespace bx

#pragma once

/** \file Builds the normalized object model from the objects of a file. */

#include "blend/blend_file.h"
#include "export/document.h"
#include "export/object/model.h"

#include "litestl/util/map.h"

namespace bx::object {

inline constexpr exporter::IdKind OBJECT_KIND = {{'O', 'B'}, "Object", "object"};

/**
 * Exports objects on demand and keeps them, so that world matrices can follow parent
 * chains through objects that were not asked for. Nothing here fails: whatever cannot be
 * read becomes a warning.
 */
class Builder {
public:
  explicit Builder(const BlendFile &f);
  ~Builder();
  Builder(const Builder &) = delete;
  Builder &operator=(const Builder &) = delete;

  /** The object in `block`, with its world matrix. */
  const Object &get(int32_t block);

private:
  struct Entry;
  Entry &entry(int32_t block);
  void solve_world(int32_t block);
  bool bone_parent_matrix(Object &o, Mat4 &parent_mat);

  const BlendFile &f_;
  util::Map<int32_t, Entry *> entries_;
};

} // namespace bx::object

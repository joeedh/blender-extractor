#pragma once

/** \file
 * The normalized mesh model (docs/data-model.md): what `export mesh` produces, whatever
 * Blender version wrote the file.
 *
 * Bulk data lives in exact-size byte buffers in host byte order, so it can later be
 * handed to JavaScript as typed arrays without conversion.
 */

#include "base/byte_buffer.h"
#include "base/status.h"
#include "format/sdna.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

#include <cstdint>
#include <cstring>
#include <string_view>

namespace bx::mesh {

enum class Domain : uint8_t { Point, Edge, Face, Corner };
const char *domain_name(Domain d);

enum class AttrType : uint8_t {
  Bool, ///< one byte, 0 or 1
  Int8,
  Int32,
  Int32x2,
  Int16x2,
  Float,
  Float2,
  Float3,
  Float4,
  ColorFloat, ///< float4, linear RGBA
  ColorByte,  ///< uint8x4, sRGB RGBA
  Quaternion, ///< float4, w x y z
  Float4x4,   ///< 16 floats, column-major
  String,
};

struct AttrTypeInfo {
  const char *name; ///< as written in `type` and `$t`
  Prim prim;        ///< component type
  int comps;        ///< components per element
};
const AttrTypeInfo &attr_type_info(AttrType t);
int prim_bytes(Prim p);
inline int attr_type_bytes(AttrType t)
{
  const AttrTypeInfo &i = attr_type_info(t);
  return prim_bytes(i.prim) * i.comps;
}

/** A util::string from a view (litestl strings take only NUL-terminated input). */
util::string make_string(std::string_view s);
inline std::string_view view(const util::string &s)
{
  return std::string_view(s.c_str(), s.size());
}

struct Attribute {
  util::string name;
  Domain domain = Domain::Point;
  AttrType type = AttrType::Float;
  util::string encoding;     ///< e.g. "loop_space_int16x2"; empty if plain
  util::string duplicate_of; ///< set when renamed by the duplicate-name rule
  util::string source;       ///< where it came from, for diagnostics
  int64_t count = 0;
  ByteBuffer data; ///< count * attr_type_bytes(type)

  template <typename T> T *as()
  {
    return reinterpret_cast<T *>(data.data());
  }
  template <typename T> const T *as() const
  {
    return reinterpret_cast<const T *>(data.data());
  }
  bool internal() const
  {
    return name.size() > 0 && name.c_str()[0] == '.';
  }
};

struct ShapeKey {
  util::string name;
  util::string relative_to;
  util::string vertex_group;
  float value = 0;
  float slider_min = 0;
  float slider_max = 1;
  float frame = 0;       ///< time of an absolute key: `KeyBlock.pos * 100`
  bool mute = false;     ///< `KeyBlock.flag` bit 0
  int interpolation = 0; ///< `KeyBlock.type`: linear, cardinal, bspline, catmull_rom
  int64_t count = 0;
  ByteBuffer positions; ///< float3 * count
};

struct Unsupported {
  util::string source; ///< e.g. "vdata", "attribute_storage", "Mesh.mface"
  util::string type;   ///< e.g. "MDISPS", "CD_52"
  util::string struct_name;
  util::string name;
  Domain domain = Domain::Point;
  bool has_domain = true;
  int64_t count = 0;
};

/** Multires displacement grids, one per corner (`MDisps`, `GridPaintMask`). */
struct Multires {
  int64_t grid_size = 0;    ///< grid side; each corner has grid_size² elements
  ByteBuffer displacements; ///< float3 * corners * grid_size², corner by corner
  bool has_hidden = false;  ///< some corner stores a hidden bitmap
  ByteBuffer hidden;        ///< bool, same layout as `displacements`
  bool has_mask = false;    ///< a `GridPaintMask` layer exists
  int64_t mask_grid_size = 0;
  ByteBuffer mask; ///< float * corners * mask_grid_size²
};

struct Warning {
  util::string code;
  util::string message;
};

struct Mesh {
  util::string name;
  util::string library; ///< empty for local meshes
  int32_t block = -1;

  int64_t points = 0;
  int64_t edges = 0;
  int64_t faces = 0;
  int64_t corners = 0;

  bool has_topology = false;
  ByteBuffer edge_verts;   ///< int32x2 * edges
  ByteBuffer face_offsets; ///< int32 * (faces + 1)
  ByteBuffer corner_verts; ///< int32 * corners
  ByteBuffer corner_edges; ///< int32 * corners

  util::Vector<Attribute, 8> attributes;

  util::Vector<util::string, 4> uv_names;
  util::string uv_active;
  util::string uv_render;

  util::Vector<util::string, 4> color_names;
  util::string color_active;
  util::string color_default;

  util::Vector<util::string, 8> group_names;
  util::string group_active;
  bool has_weights = false;
  ByteBuffer weight_offsets; ///< int32 * (points + 1)
  ByteBuffer weight_group;   ///< int32 * total
  ByteBuffer weight_value;   ///< float * total

  bool has_key = false;     ///< the mesh has a `Key`, even one without blocks
  bool key_relative = true; ///< `Key.type` bit 0
  float key_eval_time = 0;  ///< `Key.ctime`
  util::Vector<ShapeKey, 2> shape_keys;

  bool has_multires = false;
  Multires multires;

  /** Blender's `Mesh.corner_normals`, when computed (`normals.h`). */
  bool has_corner_normals = false;
  ByteBuffer corner_normals; ///< float3 * corners

  util::Vector<util::string, 4> materials; ///< empty string with material_null set = null
  util::Vector<uint8_t, 4> material_null;

  util::Vector<Unsupported, 4> unsupported;
  util::Vector<Warning, 2> warnings;

  int64_t domain_size(Domain d) const
  {
    switch (d) {
    case Domain::Point:
      return points;
    case Domain::Edge:
      return edges;
    case Domain::Face:
      return faces;
    case Domain::Corner:
      return corners;
    }
    return 0;
  }
  /** Adds an attribute with zeroed data of `count` elements; returns it. */
  Attribute &
  add(std::string_view name, Domain d, AttrType t, int64_t count, const char *source);
  Attribute *find(std::string_view name, Domain d);
  void warn(const char *code, const char *fmt, ...);
};

} // namespace bx::mesh

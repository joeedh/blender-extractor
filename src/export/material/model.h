#pragma once

/** \file
 * The normalized material model (docs/data-model-material.md): materials, shader node
 * trees and node groups, as Blender 5.3 shows them after loading the file.
 *
 * The reader fills it from the file as stored; the rules then change it the way Blender
 * changes the data on load, working in the model's own vocabulary (Python names for
 * settings, socket identifiers for links).
 */

#include "blend/view.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

#include <cstdint>
#include <string_view>

namespace bx::material {

inline std::string_view sv(const util::string &s)
{
  return std::string_view(s.c_str(), s.size());
}

inline util::string ustr(std::string_view v)
{
  util::string out;
  for (char c : v) {
    out += c;
  }
  return out;
}

/** A value of a node setting or a material setting. */
struct Value {
  enum class Kind : uint8_t {
    Null,
    Bool,
    Int,
    Float,
    Floats, ///< a vector or color, `floats`
    String, ///< also enum words
    IdRef,  ///< `i` is the ID's block, or -1 for none
    Ramp,   ///< `i` indexes Tree::ramps
    Curve,  ///< `i` indexes Tree::curves
  };
  Kind kind = Kind::Null;
  int64_t i = 0;
  double d = 0;
  util::Vector<float, 4> floats;
  util::string s;

  static Value boolean(bool b)
  {
    Value v;
    v.kind = Kind::Bool;
    v.i = b;
    return v;
  }
  static Value integer(int64_t i)
  {
    Value v;
    v.kind = Kind::Int;
    v.i = i;
    return v;
  }
  static Value real(double d)
  {
    Value v;
    v.kind = Kind::Float;
    v.d = d;
    return v;
  }
  static Value vec(const float *f, int n)
  {
    Value v;
    v.kind = Kind::Floats;
    for (int k = 0; k < n; k++) {
      v.floats.append(f[k]);
    }
    return v;
  }
  static Value str(std::string_view s)
  {
    Value v;
    v.kind = Kind::String;
    v.s = ustr(s);
    return v;
  }
  static Value id(int32_t block)
  {
    Value v;
    v.kind = Kind::IdRef;
    v.i = block;
    return v;
  }
  bool is(std::string_view word) const
  {
    return kind == Kind::String && sv(s) == word;
  }
};

/** A named node or material setting. */
struct Setting {
  util::string name;
  Value value;
};

struct RampElement {
  float position = 0;
  float color[4] = {0, 0, 0, 1};
};

struct ColorRamp {
  const char *color_mode = "rgb";
  const char *interpolation = "linear";
  const char *hue_interpolation = "near";
  util::Vector<RampElement, 4> elements;
};

struct CurvePoint {
  float location[2] = {0, 0};
  const char *handle_type = "auto";
};

struct CurveMapping {
  bool use_clip = true;
  float clip_min[2] = {0, 0};
  float clip_max[2] = {1, 1};
  const char *extend = "extrapolated";
  float black_level[3] = {0, 0, 0};
  float white_level[3] = {1, 1, 1};
  util::Vector<util::Vector<CurvePoint, 4>, 4> curves;
};

/** A socket's value, typed by the socket. */
struct SocketValue {
  enum class Kind : uint8_t { None, Float, Int, Bool, Floats, String };
  Kind kind = Kind::None;
  float v[4] = {0, 0, 0, 0};
  int n = 0; ///< components, for Floats
  int64_t i = 0;
  util::string s;
};

struct Socket {
  util::string identifier;
  util::string name;
  util::string idname; ///< the socket type, with its subtype: "NodeSocketFloatFactor"
  bool hide = false;
  SocketValue value; ///< inputs only
};

struct Node {
  util::string name;
  util::string idname; ///< "ShaderNodeBsdfPrincipled"
  util::string label;
  int parent = -1; ///< index in Tree::nodes
  /** As stored: relative to the parent before 4.4, then absolute. Absolute once the
   * layout rule has run. */
  float location[2] = {0, 0};
  float offset[2] = {0, 0}; ///< `offsetx/offsety`, before 4.4
  float width = 140;
  bool mute = false;
  bool hide = false;
  util::Vector<Socket, 4> inputs;
  util::Vector<Socket, 4> outputs;
  util::Vector<Setting, 4> settings;
  int32_t group = -1; ///< the node tree ID of a group node
  StructView stored;  ///< the stored bNode; invalid for nodes added on load
  bool known = true;  ///< false for a type blendex has no settings table for
};

struct Link {
  int from_node = -1;
  util::string from_socket; ///< identifier
  int to_node = -1;
  util::string to_socket;
  bool muted = false;
  /**
   * The target socket's `link` pointer names this link. Blender's load-time versioning
   * reads that pointer to ask whether an input is linked, and it is not kept up to date
   * during loading: it is the stored pointer, cleared when a link into the socket is
   * removed and never set for links added on load.
   */
  bool socket_ptr = false;
};

struct Warning {
  util::string code;
  util::string message;
};

struct Tree {
  util::Vector<Node, 8> nodes;
  util::Vector<Link, 8> links;
  util::Vector<ColorRamp, 1> ramps;
  util::Vector<CurveMapping, 1> curves;
};

/** One item of a node group's interface. */
struct InterfaceItem {
  bool panel = false;
  util::string name;
  int parent = -1; ///< index of the panel holding it, or -1 for the root
  bool is_output = false;
  util::string identifier;
  util::string socket_type; ///< "NodeSocketFloat", without subtype
  util::string description;
  bool hide_value = false;
  SocketValue default_value;
  bool has_range = false;
  float min_value = 0;
  float max_value = 0;
};

struct NodeGroup {
  int32_t block = -1;
  util::string name;
  util::Vector<InterfaceItem, 4> interface;
  Tree tree;
  util::Vector<Warning, 1> warnings;
};

struct Material {
  int32_t block = -1;
  util::string name;
  bool grease_pencil = false;
  util::Vector<Setting, 32> settings;
  bool has_tree = false;
  Tree tree;
  util::Vector<Warning, 1> warnings;
};

} // namespace bx::material

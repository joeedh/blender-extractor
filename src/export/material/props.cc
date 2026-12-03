#include "export/material/props.h"

#include "export/fields.h"
#include "export/material/decls.h"
#include "export/material/read.h"

#include <cstring>

namespace bx::material {

using namespace exporter;

namespace {

enum class From : uint8_t { Custom1, Custom2, Flag, Storage, Id };
enum class As : uint8_t { Enum, Bool, Int, Float, String, IdRef, Ramp, Curve };

/* One setting of a node type. `mask` picks bits for Bool (0: any non-zero value). An
 * Enum is named from `enum_owner`'s table, or the node type's own. */
struct Def {
  const char *node;
  const char *name;
  From from;
  const char *member;
  int64_t mask;
  As as;
  const char *enum_owner = nullptr;
};

constexpr int64_t NODE_DO_OUTPUT = 1 << 6;

/* clang-format off */
const Def DEFS[] = {
  {"NodeFrame", "text", From::Id, nullptr, 0, As::IdRef},
  {"NodeFrame", "shrink", From::Storage, "flag", 1, As::Bool},
  {"NodeFrame", "label_size", From::Storage, "label_size", 0, As::Int},
  {"NodeReroute", "socket_idname", From::Storage, "type_idname", 0, As::String},
  {"NodeGroupOutput", "is_active_output", From::Flag, nullptr, NODE_DO_OUTPUT, As::Bool},
  {"ShaderNodeOutputMaterial", "is_active_output", From::Flag, nullptr, NODE_DO_OUTPUT, As::Bool},
  {"ShaderNodeOutputMaterial", "target", From::Custom1, nullptr, 0, As::Enum},
  {"ShaderNodeAmbientOcclusion", "samples", From::Custom1, nullptr, 0, As::Int},
  {"ShaderNodeAmbientOcclusion", "inside", From::Custom2, nullptr, 1, As::Bool},
  {"ShaderNodeAmbientOcclusion", "only_local", From::Custom2, nullptr, 2, As::Bool},
  {"ShaderNodeAttribute", "attribute_type", From::Storage, "type", 0, As::Enum},
  {"ShaderNodeAttribute", "attribute_name", From::Storage, "name", 0, As::String},
  {"ShaderNodeBsdfAnisotropic", "distribution", From::Custom1, nullptr, 0, As::Enum},
  {"ShaderNodeBsdfGlossy", "distribution", From::Custom1, nullptr, 0, As::Enum, "ShaderNodeBsdfAnisotropic"},
  {"ShaderNodeBsdfGlass", "distribution", From::Custom1, nullptr, 0, As::Enum},
  {"ShaderNodeBsdfRefraction", "distribution", From::Custom1, nullptr, 0, As::Enum},
  {"ShaderNodeBsdfPrincipled", "distribution", From::Custom1, nullptr, 0, As::Enum},
  {"ShaderNodeBsdfPrincipled", "subsurface_method", From::Custom2, nullptr, 0, As::Enum},
  {"ShaderNodeBsdfSheen", "distribution", From::Custom1, nullptr, 0, As::Enum},
  {"ShaderNodeSubsurfaceScattering", "falloff", From::Custom1, nullptr, 0, As::Enum},
  {"ShaderNodeBump", "invert", From::Custom1, nullptr, 1, As::Bool},
  {"ShaderNodeCombineColor", "mode", From::Storage, "mode", 0, As::Enum},
  {"ShaderNodeSeparateColor", "mode", From::Storage, "mode", 0, As::Enum},
  {"ShaderNodeDisplacement", "space", From::Custom1, nullptr, 0, As::Enum},
  {"ShaderNodeVectorDisplacement", "space", From::Custom1, nullptr, 0, As::Enum},
  {"ShaderNodeGroup", "node_tree", From::Id, nullptr, 0, As::IdRef},
  {"ShaderNodeMapRange", "clamp", From::Storage, "clamp", 1, As::Bool},
  {"ShaderNodeMapRange", "interpolation_type", From::Storage, "interpolation_type", 0, As::Enum},
  {"ShaderNodeMapRange", "data_type", From::Storage, "data_type", 0, As::Enum},
  {"ShaderNodeMapping", "vector_type", From::Custom1, nullptr, 0, As::Enum},
  {"ShaderNodeClamp", "clamp_type", From::Custom1, nullptr, 0, As::Enum},
  {"ShaderNodeMath", "operation", From::Custom1, nullptr, 0, As::Enum},
  {"ShaderNodeMath", "use_clamp", From::Custom2, nullptr, 1, As::Bool},
  {"ShaderNodeVectorMath", "operation", From::Custom1, nullptr, 0, As::Enum},
  {"ShaderNodeMix", "data_type", From::Storage, "data_type", 0, As::Enum},
  {"ShaderNodeMix", "factor_mode", From::Storage, "factor_mode", 0, As::Enum},
  {"ShaderNodeMix", "blend_type", From::Storage, "blend_type", 0, As::Enum},
  {"ShaderNodeMix", "clamp_factor", From::Storage, "clamp_factor", 0, As::Bool},
  {"ShaderNodeMix", "clamp_result", From::Storage, "clamp_result", 0, As::Bool},
  {"ShaderNodeMixRGB", "blend_type", From::Custom1, nullptr, 0, As::Enum, "ShaderNodeMix"},
  {"ShaderNodeMixRGB", "use_alpha", From::Custom2, nullptr, 1, As::Bool},
  {"ShaderNodeMixRGB", "use_clamp", From::Custom2, nullptr, 2, As::Bool},
  {"ShaderNodeNormalMap", "space", From::Storage, "space", 0, As::Enum},
  {"ShaderNodeNormalMap", "uv_map", From::Storage, "uv_map", 0, As::String},
  {"ShaderNodeNormalMap", "convention", From::Storage, "convention", 0, As::Enum},
  {"ShaderNodeNormalMap", "base", From::Storage, "base", 0, As::Enum},
  {"ShaderNodeScript", "script", From::Id, nullptr, 0, As::IdRef},
  {"ShaderNodeScript", "mode", From::Storage, "mode", 0, As::Enum},
  {"ShaderNodeScript", "filepath", From::Storage, "filepath", 0, As::String},
  {"ShaderNodeScript", "use_auto_update", From::Storage, "flag", 1, As::Bool},
  {"ShaderNodeTangent", "direction_type", From::Storage, "direction_type", 0, As::Enum},
  {"ShaderNodeTangent", "axis", From::Storage, "axis", 0, As::Enum},
  {"ShaderNodeTangent", "uv_map", From::Storage, "uv_map", 0, As::String},
  {"ShaderNodeTexCoord", "object", From::Id, nullptr, 0, As::IdRef},
  {"ShaderNodeTexCoord", "from_instancer", From::Custom1, nullptr, 1, As::Bool},
  {"ShaderNodeUVMap", "from_instancer", From::Custom1, nullptr, 1, As::Bool},
  {"ShaderNodeUVMap", "uv_map", From::Storage, "uv_map", 0, As::String},
  {"ShaderNodeTexGradient", "gradient_type", From::Storage, "gradient_type", 0, As::Enum},
  {"ShaderNodeTexImage", "image", From::Id, nullptr, 0, As::IdRef},
  {"ShaderNodeTexImage", "projection", From::Storage, "projection", 0, As::Enum},
  {"ShaderNodeTexImage", "interpolation", From::Storage, "interpolation", 0, As::Enum},
  {"ShaderNodeTexImage", "projection_blend", From::Storage, "projection_blend", 0, As::Float},
  {"ShaderNodeTexImage", "extension", From::Storage, "extension", 0, As::Enum},
  {"ShaderNodeTexMagic", "turbulence_depth", From::Storage, "depth", 0, As::Int},
  {"ShaderNodeTexNoise", "noise_dimensions", From::Storage, "dimensions", 0, As::Enum},
  {"ShaderNodeTexNoise", "noise_type", From::Storage, "type", 0, As::Enum},
  {"ShaderNodeTexNoise", "normalize", From::Storage, "normalize", 0, As::Bool},
  /* Musgrave became Noise in 4.1, with the same enum values. */
  {"ShaderNodeTexMusgrave", "noise_dimensions", From::Storage, "dimensions", 0, As::Enum, "ShaderNodeTexNoise"},
  {"ShaderNodeTexMusgrave", "noise_type", From::Storage, "musgrave_type", 0, As::Enum, "ShaderNodeTexNoise"},
  {"ShaderNodeTexVoronoi", "voronoi_dimensions", From::Storage, "dimensions", 0, As::Enum},
  {"ShaderNodeTexVoronoi", "distance", From::Storage, "distance", 0, As::Enum},
  {"ShaderNodeTexVoronoi", "feature", From::Storage, "feature", 0, As::Enum},
  {"ShaderNodeTexVoronoi", "normalize", From::Storage, "normalize", 0, As::Bool},
  {"ShaderNodeValToRGB", "color_ramp", From::Storage, nullptr, 0, As::Ramp},
  {"ShaderNodeRGBCurve", "mapping", From::Storage, nullptr, 0, As::Curve},
  {"ShaderNodeVectorCurve", "mapping", From::Storage, nullptr, 0, As::Curve},
  {"ShaderNodeFloatCurve", "mapping", From::Storage, nullptr, 0, As::Curve},
  {"ShaderNodeVectorTransform", "vector_type", From::Storage, "type", 0, As::Enum},
  {"ShaderNodeVectorTransform", "convert_from", From::Storage, "convert_from", 0, As::Enum},
  {"ShaderNodeVectorTransform", "convert_to", From::Storage, "convert_to", 0, As::Enum},
  {"ShaderNodeVertexColor", "layer_name", From::Storage, "layer_name", 0, As::String},
};
/* clang-format on */

/* Legacy types with no settings, or whose settings 5.3 drops. */
const char *const LEGACY_NO_SETTINGS[] = {
    "ShaderNodeSeparateRGB",
    "ShaderNodeCombineRGB",
    "ShaderNodeSeparateHSV",
    "ShaderNodeCombineHSV",
    "ShaderNodeBsdfVelvet",
};

bool has_def(std::string_view idname)
{
  for (const Def &d : DEFS) {
    if (idname == d.node) {
      return true;
    }
  }
  return false;
}

StructView storage_view(const BlendFile &f, const StructView &bnode)
{
  const Target t = get_ptr(bnode, "storage");
  return t.shape == Target::Shape::Structs ? target_struct(f, t, 0) : StructView();
}

void read_ramp(const BlendFile &f, const StructView &band, ColorRamp &out)
{
  const int64_t tot = get_int(band, "tot");
  out.interpolation = enum_word("ColorRamp", "interpolation", get_int(band, "ipotype"));
  out.hue_interpolation =
      enum_word("ColorRamp", "hue_interpolation", get_int(band, "ipotype_hue"));
  out.color_mode = enum_word("ColorRamp", "color_mode", get_int(band, "color_mode"));
  if (!out.interpolation) {
    out.interpolation = "linear";
  }
  if (!out.hue_interpolation) {
    out.hue_interpolation = "near";
  }
  if (!out.color_mode) {
    out.color_mode = "rgb";
  }
  std::optional<FieldView> data = band.field("data");
  if (!data) {
    return;
  }
  for (int64_t i = 0; i < tot && i < data->count(); i++) {
    const StructView cb = data->element(i).as_struct();
    RampElement e;
    e.position = float(get_double(cb, "pos"));
    e.color[0] = float(get_double(cb, "r"));
    e.color[1] = float(get_double(cb, "g"));
    e.color[2] = float(get_double(cb, "b"));
    e.color[3] = float(get_double(cb, "a"));
    out.elements.append(e);
  }
  (void)f;
}

constexpr int64_t CUMA_DO_CLIP = 1;
constexpr int64_t CUMA_EXTEND_EXTRAPOLATE = 1 << 4;
constexpr int64_t CUMA_EXTEND_EXTRAPOLATE_OLD = 1; /* per curve, before 282.2 */
constexpr int64_t HANDLE_BITS = (1 << 1) | (1 << 2);

void read_curve(const BlendFile &f, const StructView &cm, CurveMapping &out)
{
  const int64_t flag = get_int(cm, "flag");
  out.use_clip = (flag & CUMA_DO_CLIP) != 0;
  const StructView clip = get_struct(cm, "clipr");
  out.clip_min[0] = float(get_double(clip, "xmin"));
  out.clip_min[1] = float(get_double(clip, "ymin"));
  out.clip_max[0] = float(get_double(clip, "xmax"));
  out.clip_max[1] = float(get_double(clip, "ymax"));
  get_floats(cm, "black", out.black_level, 3);
  get_floats(cm, "white", out.white_level, 3);
  bool extrapolate = (flag & CUMA_EXTEND_EXTRAPOLATE) != 0;
  std::optional<FieldView> maps = cm.field("cm");
  const bool old_extend = before(f, 282, 2);
  for (int64_t c = 0; maps && c < maps->count(); c++) {
    const StructView map = maps->element(c).as_struct();
    if (old_extend && (get_int(map, "flag") & CUMA_EXTEND_EXTRAPOLATE_OLD)) {
      extrapolate = true;
    }
    util::Vector<CurvePoint, 4> points;
    const int64_t n = get_int(map, "totpoint");
    const Target t = get_ptr(map, "curve");
    for (int64_t i = 0; i < n && t.shape == Target::Shape::Structs && i < t.count; i++) {
      const StructView p = target_struct(f, t, i);
      CurvePoint cp;
      cp.location[0] = float(get_double(p, "x"));
      cp.location[1] = float(get_double(p, "y"));
      const char *h =
          enum_word("CurveMapPoint", "handle_type", get_int(p, "flag") & HANDLE_BITS);
      cp.handle_type = h ? h : "auto";
      points.append(cp);
    }
    out.curves.append(points);
  }
  out.extend = extrapolate ? "extrapolated" : "horizontal";
}

Value enum_value_of(const Def &d, int64_t v)
{
  const char *w = enum_word(d.enum_owner ? d.enum_owner : d.node, d.name, v);
  return w ? Value::str(w) : Value::integer(v);
}

} // namespace

bool knows_settings(std::string_view idname)
{
  if (has_def(idname)) {
    return true;
  }
  for (const char *n : LEGACY_NO_SETTINGS) {
    if (idname == n) {
      return true;
    }
  }
  const NodeDecl *d = find_decl(idname);
  return d && d->settings.empty();
}

void read_settings(const BlendFile &f, const StructView &bnode, Node &node, Tree &tree)
{
  const std::string_view idname = sv(node.idname);
  const StructView storage = storage_view(f, bnode);
  for (const Def &d : DEFS) {
    if (idname != d.node) {
      continue;
    }
    int64_t raw = 0;
    switch (d.from) {
    case From::Custom1:
      raw = get_int(bnode, "custom1");
      break;
    case From::Custom2:
      raw = get_int(bnode, "custom2");
      break;
    case From::Flag:
      raw = get_int(bnode, "flag");
      break;
    case From::Id:
      set_setting(node, d.name, Value::id(get_id(bnode, "id")));
      continue;
    case From::Storage:
      if (d.as == As::Ramp || d.as == As::Curve) {
        if (!storage.valid()) {
          continue;
        }
        Value v;
        if (d.as == As::Ramp) {
          v.kind = Value::Kind::Ramp;
          v.i = int64_t(tree.ramps.size());
          tree.ramps.append(ColorRamp());
          read_ramp(f, storage, tree.ramps.last());
        } else {
          v.kind = Value::Kind::Curve;
          v.i = int64_t(tree.curves.size());
          tree.curves.append(CurveMapping());
          read_curve(f, storage, tree.curves.last());
        }
        set_setting(node, d.name, v);
        continue;
      }
      if (d.as == As::String) {
        set_setting(node, d.name, Value::str(get_str(storage, d.member)));
        continue;
      }
      if (d.as == As::Float) {
        set_setting(node, d.name, Value::real(get_double(storage, d.member)));
        continue;
      }
      /* A member the file's DNA lacks reads as zero. */
      raw = get_int(storage, d.member);
      break;
    }
    switch (d.as) {
    case As::Enum:
      set_setting(node, d.name, enum_value_of(d, raw));
      break;
    case As::Bool:
      set_setting(node, d.name, Value::boolean(d.mask ? (raw & d.mask) != 0 : raw != 0));
      break;
    case As::Int:
      set_setting(node, d.name, Value::integer(raw));
      break;
    default:
      break;
    }
  }
}

Value *find_setting(Node &node, std::string_view name)
{
  for (Setting &s : node.settings) {
    if (sv(s.name) == name) {
      return &s.value;
    }
  }
  return nullptr;
}

const Value *find_setting(const Node &node, std::string_view name)
{
  for (const Setting &s : node.settings) {
    if (sv(s.name) == name) {
      return &s.value;
    }
  }
  return nullptr;
}

void set_setting(Node &node, std::string_view name, Value value)
{
  if (Value *v = find_setting(node, name)) {
    *v = value;
    return;
  }
  Setting s;
  s.name = ustr(name);
  s.value = value;
  node.settings.append(s);
}

void remove_setting(Node &node, std::string_view name)
{
  for (int64_t i = 0; i < int64_t(node.settings.size()); i++) {
    if (sv(node.settings[i].name) == name) {
      node.settings.remove_at(int(i));
      return;
    }
  }
}

void default_settings(Node &node)
{
  node.settings.clear();
  const NodeDecl *d = find_decl(sv(node.idname));
  if (!d) {
    return;
  }
  for (const DeclSetting &s : d->settings) {
    Value v;
    switch (s.value.kind) {
    case DeclValue::Kind::Bool:
      v = Value::boolean(s.value.i != 0);
      break;
    case DeclValue::Kind::Int:
      v = Value::integer(s.value.i);
      break;
    case DeclValue::Kind::Float:
      v = Value::real(s.value.v[0]);
      break;
    case DeclValue::Kind::Floats:
      v = Value::vec(s.value.v, s.value.n);
      break;
    case DeclValue::Kind::String:
      v = Value::str(s.value.s);
      break;
    case DeclValue::Kind::None:
      break;
    }
    set_setting(node, s.name, v);
  }
  /* Settings that are IDs default to none. */
  for (const Def &def : DEFS) {
    if (sv(node.idname) == def.node && def.as == As::IdRef) {
      set_setting(node, def.name, Value::id(-1));
    }
  }
}

} // namespace bx::material

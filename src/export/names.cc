#include "export/names.h"

#include <cstdio>
#include <span>

namespace bx::exporter {

namespace {

struct EnumName {
  int value;
  const char *name;
};

#define BX_ENUM_TABLE_BEGIN(table) constexpr EnumName table[] = {
#define BX_ENUM_TABLE_END                                                                \
  }                                                                                      \
  ;
#include "export/enum_names.inc"
#undef BX_ENUM_TABLE_BEGIN
#undef BX_ENUM_TABLE_END

const char *lookup(std::span<const EnumName> table, int value)
{
  for (const EnumName &e : table) {
    if (e.value == value) {
      return e.name;
    }
  }
  return nullptr;
}

} // namespace

const char *object_type_name(int type)
{
  return lookup(OBJECT_TYPES, type);
}

const char *modifier_type_name(int type)
{
  return lookup(MODIFIER_TYPES, type);
}

const char *constraint_type_name(int type)
{
  return lookup(CONSTRAINT_TYPES, type);
}

const char *rotation_mode_name(int mode)
{
  static constexpr const char *eulers[] = {"xyz", "xzy", "yxz", "yzx", "zxy", "zyx"};
  if (mode == 0) {
    return "quaternion";
  }
  if (mode == -1) {
    return "axis_angle";
  }
  return mode >= 1 && mode <= 6 ? eulers[mode - 1] : nullptr;
}

const char *parent_type_name(int partype, int parent_object_type)
{
  switch (partype) {
  case 0:
    return "object";
  case 4:
    return parent_object_type == 22 ? "lattice" : "armature";
  case 5:
    return "vertex";
  case 6:
    return "vertex_3";
  case 7:
    return "bone";
  }
  return nullptr;
}

const char *bone_palette_name(int index)
{
  static constexpr const char *themes[] = {
      "theme01", "theme02", "theme03", "theme04", "theme05", "theme06", "theme07",
      "theme08", "theme09", "theme10", "theme11", "theme12", "theme13", "theme14",
      "theme15", "theme16", "theme17", "theme18", "theme19", "theme20"};
  if (index == 0) {
    return "default";
  }
  if (index == -1) {
    return "custom";
  }
  return index >= 1 && index <= 20 ? themes[index - 1] : nullptr;
}

const char *inherit_scale_name(int mode)
{
  static constexpr const char *modes[] = {
      "full", "fix_shear", "average", "none", "none_legacy", "aligned"};
  return mode >= 0 && mode <= 5 ? modes[mode] : nullptr;
}

} // namespace bx::exporter

#include "export/idprops.h"

#include "export/fields.h"

namespace bx::exporter {

namespace {

/* `IDProperty.type` values. */
constexpr int IDP_STRING = 0;
constexpr int IDP_INT = 1;
constexpr int IDP_GROUP = 6;
constexpr int IDP_BOOLEAN = 10;

} // namespace

StructView id_properties(const BlendFile &f, const StructView &id_owner)
{
  const StructView id = get_struct(id_owner, "id");
  const Target props = id.valid() ? get_ptr(id, "properties") : Target();
  if (props.shape != Target::Shape::Structs) {
    return {};
  }
  return target_struct(f, props, 0);
}

StructView
idprop_child(const BlendFile &f, const StructView &group, std::string_view name)
{
  if (!group.valid() || get_int(group, "type", -1) != IDP_GROUP) {
    return {};
  }
  const StructView data = get_struct(group, "data");
  util::Vector<StructView, 16> children;
  list_items(f, data.valid() ? get_struct(data, "group") : StructView(), children);
  for (const StructView &p : children) {
    if (get_str(p, "name") == name) {
      return p;
    }
  }
  return {};
}

StructView idprop_path(const BlendFile &f,
                       const StructView &id_owner,
                       std::initializer_list<std::string_view> path)
{
  StructView p = id_properties(f, id_owner);
  for (std::string_view name : path) {
    p = idprop_child(f, p, name);
  }
  return p;
}

std::optional<int64_t> idprop_int(const StructView &prop)
{
  if (!prop.valid()) {
    return std::nullopt;
  }
  const int64_t type = get_int(prop, "type", -1);
  if (type != IDP_INT && type != IDP_BOOLEAN) {
    return std::nullopt;
  }
  const StructView data = get_struct(prop, "data");
  if (!data.valid()) {
    return std::nullopt;
  }
  return get_int(data, "val");
}

std::string_view idprop_string(const BlendFile &f, const StructView &prop)
{
  (void)f;
  if (!prop.valid() || get_int(prop, "type", -1) != IDP_STRING) {
    return {};
  }
  const StructView data = get_struct(prop, "data");
  return data.valid() ? get_str(data, "pointer") : std::string_view();
}

} // namespace bx::exporter

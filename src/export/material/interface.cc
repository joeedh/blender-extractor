#include "export/material/interface.h"

#include "export/fields.h"
#include "export/material/read.h"

namespace bx::material {

using namespace exporter;

namespace {

constexpr int64_t SOCK_HIDE_VALUE = 1 << 7;
constexpr int64_t NODE_INTERFACE_SOCKET_OUTPUT = 1 << 1;
constexpr int64_t NODE_INTERFACE_SOCKET_HIDE_VALUE = 1 << 2;
constexpr int64_t ITEM_PANEL = 0, ITEM_SOCKET = 1;

/* The socket type without its subtype, as 4.0 (and the 4.1 fix for trees converted
 * before it) leaves it. */
std::string_view base_socket_type(std::string_view idname)
{
  static const char *const BASES[] = {
      "NodeSocketFloat", "NodeSocketInt", "NodeSocketVector"};
  for (const char *b : BASES) {
    const std::string_view base(b);
    if (idname.size() > base.size() && idname.substr(0, base.size()) == base &&
        idname != "NodeSocketVector2D")
    {
      return base;
    }
  }
  return idname;
}

/* A string member that 5.x renamed with a trailing underscore (`name_`). */
std::string_view get_str_any(const StructView &s, const char *current, const char *old)
{
  return has_member(s, current) ? get_str(s, current) : get_str(s, old);
}

void add_socket(const BlendFile &f,
                const StructView &s,
                bool is_output,
                bool hide_value,
                std::string_view idname,
                std::string_view value_member,
                std::string_view name,
                std::string_view description,
                int parent,
                util::Vector<InterfaceItem, 4> &out)
{
  InterfaceItem it;
  it.name = ustr(name);
  it.parent = parent;
  it.is_output = is_output;
  it.identifier = ustr(get_str(s, "identifier"));
  it.socket_type = ustr(base_socket_type(idname));
  it.description = ustr(description);
  it.hide_value = hide_value;
  ValueRange range;
  it.default_value = read_value_member(f, s, value_member, idname, &range);
  it.has_range = range.found;
  it.min_value = range.min;
  it.max_value = range.max;
  out.append(it);
}

void read_legacy(const BlendFile &f,
                 const StructView &ntree,
                 util::Vector<InterfaceItem, 4> &out)
{
  for (int side = 1; side >= 0; side--) {
    util::Vector<StructView, 16> socks;
    list_items(f, get_struct(ntree, side == 1 ? "outputs" : "inputs"), socks);
    for (const StructView &s : socks) {
      add_socket(f,
                 s,
                 side == 1,
                 (get_int(s, "flag") & SOCK_HIDE_VALUE) != 0,
                 get_str(s, "idname"),
                 "default_value",
                 get_str(s, "name"),
                 get_str(s, "description"),
                 -1,
                 out);
    }
  }
}

void read_panel(const BlendFile &f,
                const StructView &panel,
                int parent,
                int depth,
                util::Vector<InterfaceItem, 4> &out)
{
  const int64_t n = get_int(panel, "items_num");
  for (int64_t i = 0; i < n && depth < 64; i++) {
    const StructView item = pointer_array_struct(panel, "items_array", i);
    if (!item.valid()) {
      continue;
    }
    const int64_t type = get_int(get_struct(item, "item"), "item_type", -1);
    const std::string_view name = get_str_any(item, "name_", "name");
    const std::string_view description = get_str_any(item, "description_", "description");
    if (type == ITEM_SOCKET) {
      const int64_t flag = get_int(item, "flag");
      add_socket(f,
                 item,
                 (flag & NODE_INTERFACE_SOCKET_OUTPUT) != 0,
                 (flag & NODE_INTERFACE_SOCKET_HIDE_VALUE) != 0,
                 get_str(item, "socket_type"),
                 "socket_data",
                 name,
                 description,
                 parent,
                 out);
    } else if (type == ITEM_PANEL) {
      InterfaceItem it;
      it.panel = true;
      it.name = ustr(name);
      it.parent = parent;
      out.append(it);
      read_panel(f, item, int(out.size()) - 1, depth + 1, out);
    }
  }
}

} // namespace

void read_interface(const BlendFile &f,
                    const StructView &ntree,
                    util::Vector<InterfaceItem, 4> &out)
{
  if (before(f, 400, 20)) {
    read_legacy(f, ntree, out);
    return;
  }
  read_panel(
      f, get_struct(get_struct(ntree, "tree_interface"), "root_panel"), -1, 0, out);
}

} // namespace bx::material

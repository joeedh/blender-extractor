#include "export/material/read.h"

#include "export/fields.h"
#include "export/material/decls.h"
#include "export/material/props.h"
#include "format/aliases.h"

namespace bx::material {

using namespace exporter;

namespace {

constexpr int64_t NODE_COLLAPSED = 1 << 3;
constexpr int64_t NODE_DO_OUTPUT = 1 << 6;
constexpr int64_t NODE_MUTED = 1 << 9;
constexpr int64_t SOCK_HIDDEN = 1 << 1;
constexpr int64_t NODE_LINK_MUTED = 1 << 4;

bool starts_with(std::string_view s, std::string_view prefix)
{
  return s.substr(0, prefix.size()) == prefix;
}

/* The struct a socket of this type keeps its value in, and how many floats it has. */
const char *value_struct(std::string_view idname, SocketValue::Kind &kind, int &n)
{
  n = 0;
  if (starts_with(idname, "NodeSocketFloat")) {
    kind = SocketValue::Kind::Float;
    return "bNodeSocketValueFloat";
  }
  if (starts_with(idname, "NodeSocketInt")) {
    kind = SocketValue::Kind::Int;
    return "bNodeSocketValueInt";
  }
  if (idname == "NodeSocketBool") {
    kind = SocketValue::Kind::Bool;
    return "bNodeSocketValueBoolean";
  }
  if (starts_with(idname, "NodeSocketVector")) {
    kind = SocketValue::Kind::Floats;
    n = idname == "NodeSocketVector2D" ? 2 : 3;
    return "bNodeSocketValueVector";
  }
  if (idname == "NodeSocketColor") {
    kind = SocketValue::Kind::Floats;
    n = 4;
    return "bNodeSocketValueRGBA";
  }
  if (idname == "NodeSocketRotation") {
    kind = SocketValue::Kind::Floats;
    n = 3;
    return "bNodeSocketValueRotation";
  }
  if (starts_with(idname, "NodeSocketString")) {
    kind = SocketValue::Kind::String;
    return "bNodeSocketValueString";
  }
  if (idname == "NodeSocketMenu") {
    kind = SocketValue::Kind::Int;
    return "bNodeSocketValueMenu";
  }
  kind = SocketValue::Kind::None;
  return nullptr;
}

/* The value struct a socket points to: typed when the file wrote it typed, otherwise
 * the raw block read as `name`. */
StructView value_view(const BlendFile &f,
                      const StructView &sock,
                      std::string_view member,
                      const char *name)
{
  const Target t = get_ptr(sock, member);
  if (t.shape == Target::Shape::Structs) {
    return target_struct(f, t, 0);
  }
  if (t.shape != Target::Shape::Bytes) {
    return {};
  }
  const int s = find_struct_any(f.sdna(), name);
  if (s < 0 || int64_t(f.sdna().struct_at(s).size) > t.count) {
    return {};
  }
  return StructView(&f, s, t.offset, t.owner);
}

int find_by_offset(const util::Vector<size_t, 16> &offsets, size_t off)
{
  for (int i = 0; i < int(offsets.size()); i++) {
    if (offsets[i] == off) {
      return i;
    }
  }
  return -1;
}

} // namespace

int file_version(const BlendFile &f)
{
  return f.header().version * 1000 + f.global().subversion;
}

bool before(const BlendFile &f, int version, int subversion)
{
  return file_version(f) < version * 1000 + subversion;
}

SocketValue read_socket_value(const BlendFile &f, const StructView &sock)
{
  return read_value_member(f, sock, "default_value", get_str(sock, "idname"), nullptr);
}

SocketValue read_value_member(const BlendFile &f,
                              const StructView &owner,
                              std::string_view member,
                              std::string_view socket_idname,
                              ValueRange *range)
{
  SocketValue out;
  int n = 0;
  const char *name = value_struct(socket_idname, out.kind, n);
  if (!name) {
    return out;
  }
  const StructView v = value_view(f, owner, member, name);
  if (range && v.valid() && has_member(v, "min") && has_member(v, "max")) {
    range->found = true;
    range->min = float(get_double(v, "min"));
    range->max = float(get_double(v, "max"));
    /* Before 3.0 Blender reads the value in its 4.4 layout (`value[3]`), but a typed
     * block has already been converted to the 5.3 one (`value[4]`): the zero-filled
     * fourth component reads as `min`, and `min` as `max`. */
    const bool typed = get_ptr(owner, member).shape == Target::Shape::Structs;
    if (before(f, 300, 0) && typed && std::string_view(name) == "bNodeSocketValueVector")
    {
      range->max = range->min;
      range->min = 0.0f;
    }
  }
  if (!v.valid()) {
    /* No stored value: the reader of the socket sync gives it the declared one. */
    out.kind = SocketValue::Kind::None;
    return out;
  }
  switch (out.kind) {
  case SocketValue::Kind::Float:
    out.v[0] = float(get_double(v, "value"));
    break;
  case SocketValue::Kind::Int:
  case SocketValue::Kind::Bool:
    out.i = get_int(v, "value");
    break;
  case SocketValue::Kind::Floats: {
    out.n = n;
    const char *member = has_member(v, "value_euler") ? "value_euler" : "value";
    get_floats(v, member, out.v, n);
    break;
  }
  case SocketValue::Kind::String:
    out.s = ustr(get_str(v, "value"));
    break;
  case SocketValue::Kind::None:
    break;
  }
  return out;
}

SocketValue to_socket_value(const DeclValue &d)
{
  SocketValue out;
  switch (d.kind) {
  case DeclValue::Kind::None:
    break;
  case DeclValue::Kind::Bool:
    out.kind = SocketValue::Kind::Bool;
    out.i = d.i;
    break;
  case DeclValue::Kind::Int:
    out.kind = SocketValue::Kind::Int;
    out.i = d.i;
    break;
  case DeclValue::Kind::Float:
    out.kind = SocketValue::Kind::Float;
    out.v[0] = d.v[0];
    break;
  case DeclValue::Kind::Floats:
    out.kind = SocketValue::Kind::Floats;
    out.n = d.n;
    for (int i = 0; i < d.n; i++) {
      out.v[i] = d.v[i];
    }
    break;
  case DeclValue::Kind::String:
    out.kind = SocketValue::Kind::String;
    out.s = ustr(d.s ? d.s : "");
    break;
  }
  return out;
}

void read_tree(const BlendFile &f, const StructView &ntree, Tree &out)
{
  util::Vector<StructView, 16> nodes;
  list_items(f, get_struct(ntree, "nodes"), nodes);
  util::Vector<size_t, 16> node_offsets;
  /* Per node, the offsets of its sockets, to name the sockets links point to. */
  util::Vector<util::Vector<size_t, 16>, 16> in_offsets, out_offsets;
  /* Per node, the link each input's stored `link` pointer names (0 for none). */
  util::Vector<util::Vector<size_t, 16>, 16> in_link_ptrs;
  const bool absolute = !before(f, 404, 12);

  for (const StructView &bn : nodes) {
    Node n;
    n.stored = bn;
    n.name = ustr(get_str(bn, "name"));
    n.idname = ustr(get_str(bn, "idname"));
    n.label = ustr(get_str(bn, "label"));
    const int64_t flag = get_int(bn, "flag");
    n.mute = (flag & NODE_MUTED) != 0;
    n.hide = (flag & NODE_COLLAPSED) != 0;
    n.width = float(get_double(bn, "width"));
    if (absolute && get_floats(bn, "location", n.location, 2) == 2) {
      /* Stored absolute from 4.4. */
    } else {
      n.location[0] = float(get_double(bn, "locx"));
      n.location[1] = float(get_double(bn, "locy"));
      n.offset[0] = float(get_double(bn, "offsetx"));
      n.offset[1] = float(get_double(bn, "offsety"));
    }
    if (sv(n.idname) == "ShaderNodeGroup") {
      n.group = get_id(bn, "id");
    }

    util::Vector<size_t, 16> ins, outs, in_links;
    for (int side = 0; side < 2; side++) {
      util::Vector<StructView, 16> socks;
      list_items(f, get_struct(bn, side == 0 ? "inputs" : "outputs"), socks);
      for (const StructView &s : socks) {
        Socket sock;
        sock.identifier = ustr(get_str(s, "identifier"));
        sock.name = ustr(get_str(s, "name"));
        sock.idname = ustr(get_str(s, "idname"));
        sock.hide = (get_int(s, "flag") & SOCK_HIDDEN) != 0;
        sock.value = read_socket_value(f, s);
        if (side == 0) {
          n.inputs.append(sock);
          ins.append(s.offset());
          const Target lp = get_ptr(s, "link");
          in_links.append(lp.found() ? lp.offset : 0);
        } else {
          n.outputs.append(sock);
          outs.append(s.offset());
        }
      }
    }
    n.known = knows_settings(sv(n.idname));
    read_settings(f, bn, n, out);
    node_offsets.append(bn.offset());
    in_offsets.append(ins);
    in_link_ptrs.append(in_links);
    out_offsets.append(outs);
    out.nodes.append(n);
  }

  /* Parents, now that every node has an index. */
  for (int i = 0; i < int(nodes.size()); i++) {
    const Target p = get_ptr(nodes[i], "parent");
    if (p.shape == Target::Shape::Structs) {
      out.nodes[i].parent = find_by_offset(node_offsets, p.offset);
    }
  }

  util::Vector<StructView, 16> links;
  list_items(f, get_struct(ntree, "links"), links);
  for (const StructView &l : links) {
    const Target fn = get_ptr(l, "fromnode"), tn = get_ptr(l, "tonode");
    const Target fs = get_ptr(l, "fromsock"), ts = get_ptr(l, "tosock");
    if (!fn.found() || !tn.found() || !fs.found() || !ts.found()) {
      continue;
    }
    Link link;
    link.from_node = find_by_offset(node_offsets, fn.offset);
    link.to_node = find_by_offset(node_offsets, tn.offset);
    if (link.from_node < 0 || link.to_node < 0) {
      continue;
    }
    const int fsi = find_by_offset(out_offsets[link.from_node], fs.offset);
    const int tsi = find_by_offset(in_offsets[link.to_node], ts.offset);
    if (fsi < 0 || tsi < 0) {
      continue;
    }
    link.from_socket = out.nodes[link.from_node].outputs[fsi].identifier;
    link.to_socket = out.nodes[link.to_node].inputs[tsi].identifier;
    link.muted = (get_int(l, "flag") & NODE_LINK_MUTED) != 0;
    link.socket_ptr = in_link_ptrs[link.to_node][tsi] == l.offset();
    out.links.append(link);
  }
}

} // namespace bx::material

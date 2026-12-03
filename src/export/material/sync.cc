#include "export/material/sync.h"

#include "export/material/decls.h"
#include "export/material/read.h"

namespace bx::material {

namespace {

const char *const BASE_TYPES[] = {"Float",
                                  "Int",
                                  "Bool",
                                  "Vector",
                                  "Color",
                                  "Rotation",
                                  "Shader",
                                  "String",
                                  "Menu",
                                  "Matrix",
                                  "Virtual"};

void sync_side(Tree &tree,
               int node_index,
               bool output,
               util::Vector<Socket, 4> &stored,
               std::span<const DeclSocket> decl)
{
  util::Vector<Socket, 4> result;
  util::Vector<bool, 16> used;
  const int64_t n = int64_t(stored.size());
  for (int64_t i = 0; i < n; i++) {
    used.append(false);
  }
  for (const DeclSocket &d : decl) {
    int match = -1;
    for (int64_t i = 0; i < n; i++) {
      const Socket &s = stored[i];
      if (!used[i] && sv(s.identifier) == d.identifier) {
        match = int(i);
        break;
      }
    }
    Socket s;
    if (match >= 0) {
      used[match] = true;
      const Socket &old = stored[match];
      s.hide = old.hide;
      const bool same = socket_base_type(sv(old.idname)) == socket_base_type(d.idname);
      if (same && old.value.kind != SocketValue::Kind::None) {
        s.value = old.value;
        /* Vectors keep their stored components, sized to the declaration. */
        if (s.value.kind == SocketValue::Kind::Floats &&
            d.value.kind == DeclValue::Kind::Floats)
        {
          s.value.n = d.value.n;
        }
      } else {
        s.value = to_socket_value(d.value);
      }
    } else {
      s.value = to_socket_value(d.value);
    }
    s.identifier = ustr(d.identifier);
    s.name = ustr(d.name);
    s.idname = ustr(d.idname);
    result.append(s);
  }
  for (int64_t i = 0; i < n; i++) {
    if (!used[i]) {
      const Socket &s = stored[i];
      remove_links(tree, node_index, output, sv(s.identifier));
    }
  }
  stored = result;
}

} // namespace

std::string_view socket_base_type(std::string_view idname)
{
  constexpr std::string_view prefix = "NodeSocket";
  if (idname.substr(0, prefix.size()) != prefix) {
    return idname;
  }
  const std::string_view rest = idname.substr(prefix.size());
  for (const char *b : BASE_TYPES) {
    const std::string_view base(b);
    if (rest.substr(0, base.size()) == base) {
      return base;
    }
  }
  return rest;
}

void remove_links(Tree &tree, int node, bool output, std::string_view identifier)
{
  for (int64_t i = int64_t(tree.links.size()) - 1; i >= 0; i--) {
    const Link &l = tree.links[i];
    const bool hit = output ? (l.from_node == node && sv(l.from_socket) == identifier)
                            : (l.to_node == node && sv(l.to_socket) == identifier);
    if (hit) {
      tree.links.remove_at(int(i));
    }
  }
}

void sync_sockets(Tree &tree)
{
  for (int i = 0; i < int(tree.nodes.size()); i++) {
    Node &node = tree.nodes[i];
    if (sv(node.idname) == "ShaderNodeGroup" && node.group < 0) {
      /* A group node without a group declares no sockets. */
      sync_side(tree, i, false, node.inputs, {});
      sync_side(tree, i, true, node.outputs, {});
      continue;
    }
    const NodeDecl *d = find_decl(sv(node.idname));
    if (!d || !d->has_sockets) {
      continue;
    }
    sync_side(tree, i, false, node.inputs, d->inputs);
    sync_side(tree, i, true, node.outputs, d->outputs);
  }
}

} // namespace bx::material

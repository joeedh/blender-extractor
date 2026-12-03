#include "export/material/edit.h"

#include "export/material/decls.h"
#include "export/material/props.h"
#include "export/material/read.h"
#include "export/unique_name.h"

#include <cstdarg>
#include <cstdio>

namespace bx::material {

int add_node(Tree &tree, std::string_view idname, float x, float y)
{
  Node n;
  n.idname = ustr(idname);
  const NodeDecl *d = find_decl(idname);
  const std::string_view base = d && d->name ? std::string_view(d->name) : idname;
  n.name = exporter::unique_name(base, [&](std::string_view name) {
    for (const Node &other : tree.nodes) {
      if (sv(other.name) == name) {
        return true;
      }
    }
    return false;
  });
  n.location[0] = x;
  n.location[1] = y;
  if (d) {
    n.width = d->width;
    for (int side = 0; side < 2; side++) {
      for (const DeclSocket &ds : side == 0 ? d->inputs : d->outputs) {
        Socket s;
        s.identifier = ustr(ds.identifier);
        s.name = ustr(ds.name);
        s.idname = ustr(ds.idname);
        s.value = to_socket_value(ds.value);
        (side == 0 ? n.inputs : n.outputs).append(s);
      }
    }
  }
  default_settings(n);
  /* The declaration was taken from a tree of its own, where it was the active output. */
  if (find_setting(n, "is_active_output")) {
    set_active_output(n, false);
  }
  tree.nodes.append(n);
  return int(tree.nodes.size()) - 1;
}

bool is_active_output(const Node &node)
{
  const Value *v = find_setting(node, "is_active_output");
  return v && v->i != 0;
}

void set_active_output(Node &node, bool active)
{
  set_setting(node, "is_active_output", Value::boolean(active));
}

Socket *input(Node &node, std::string_view identifier)
{
  for (Socket &s : node.inputs) {
    if (sv(s.identifier) == identifier) {
      return &s;
    }
  }
  return nullptr;
}

Socket *output(Node &node, std::string_view identifier)
{
  for (Socket &s : node.outputs) {
    if (sv(s.identifier) == identifier) {
      return &s;
    }
  }
  return nullptr;
}

void add_link(Tree &tree,
              int from,
              std::string_view from_socket,
              int to,
              std::string_view to_socket)
{
  Link l;
  l.from_node = from;
  l.from_socket = ustr(from_socket);
  l.to_node = to;
  l.to_socket = ustr(to_socket);
  tree.links.append(l);
}

int link_into(const Tree &tree, int node, std::string_view identifier)
{
  for (int i = 0; i < int(tree.links.size()); i++) {
    const Link &l = tree.links[i];
    if (l.socket_ptr && l.to_node == node && sv(l.to_socket) == identifier) {
      return i;
    }
  }
  return -1;
}

int any_link_into(const Tree &tree, int node, std::string_view identifier)
{
  for (int i = 0; i < int(tree.links.size()); i++) {
    const Link &l = tree.links[i];
    if (l.to_node == node && sv(l.to_socket) == identifier) {
      return i;
    }
  }
  return -1;
}

void remove_link(Tree &tree, int index)
{
  if (index < 0) {
    return;
  }
  const Link gone = tree.links[index];
  tree.links.remove_at(index);
  for (Link &l : tree.links) {
    if (l.to_node == gone.to_node && l.to_socket == gone.to_socket) {
      l.socket_ptr = false;
    }
  }
}

bool output_used(const Tree &tree, int node, std::string_view identifier)
{
  for (const Link &l : tree.links) {
    if (l.from_node == node && sv(l.from_socket) == identifier) {
      return true;
    }
  }
  return false;
}

void rename_socket(Tree &tree,
                   int node,
                   bool is_output,
                   std::string_view old_identifier,
                   std::string_view new_identifier,
                   std::string_view new_name)
{
  Node &n = tree.nodes[node];
  Socket *s = is_output ? output(n, old_identifier) : input(n, old_identifier);
  if (!s) {
    return;
  }
  s->identifier = ustr(new_identifier);
  s->name = ustr(new_name);
  for (Link &l : tree.links) {
    if (is_output && l.from_node == node && sv(l.from_socket) == old_identifier) {
      l.from_socket = ustr(new_identifier);
    }
    if (!is_output && l.to_node == node && sv(l.to_socket) == old_identifier) {
      l.to_socket = ustr(new_identifier);
    }
  }
}

void set_float(Socket &s, float v)
{
  s.value.kind = SocketValue::Kind::Float;
  s.value.v[0] = v;
}

void set_floats(Socket &s, const float *v, int n)
{
  s.value.kind = SocketValue::Kind::Floats;
  s.value.n = n;
  for (int i = 0; i < n && i < 4; i++) {
    s.value.v[i] = v[i];
  }
}

void warn(util::Vector<Warning, 1> &w, const char *code, const char *fmt, ...)
{
  char buf[512];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);
  Warning out;
  out.code = ustr(code);
  out.message = ustr(buf);
  w.append(out);
}

} // namespace bx::material
